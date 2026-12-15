/* Unit tests for the arbiter core. Runs on the host and inside QNX (QEMU).
 * Usage: test_core [path/to/workspace.conf]   -> prints "CORE TESTS PASS n/n" on success. */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa_core.h"
#include "sa_ik.h"
#include "sa_bus.h"
#include "sa_tick.h"

static int g_run, g_fail;
#define CHECK(cond, ...) do { g_run++; if (!(cond)) { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static sa_config cfg;
static sa_arbiter A;

/* capture replies and events */
static char last_reply[512];
static int n_replies;
static char last_ev[8192];
static int n_events, n_verdict_ev;
static char rlog[16384];   /* every reply since reset(), newline-separated */
static void on_reply(void *ctx, int sid, const char *line)
{
    (void)ctx; (void)sid; snprintf(last_reply, sizeof last_reply, "%s", line); n_replies++;
    size_t l = strlen(rlog);
    if (l + strlen(line) + 2 < sizeof rlog) { strcat(rlog, line); strcat(rlog, "\n"); }
}
static void on_emit(void *ctx, const char *json)
{
    (void)ctx; n_events++;
    if (strstr(json, "\"ev\":\"verdict\"")) n_verdict_ev++;
    snprintf(last_ev, sizeof last_ev, "%s", json);
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    static char buf[16384];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

/* a home pose above the pick zone, and poses above / inside the trays */
static double HOME[SA_NJ] = { 0, -20, 20, 60, 0, 50 };

static void pose_at(double x, double y, double z, double grip, double q[SA_NJ])
{
    memcpy(q, HOME, sizeof HOME);
    sa_vec3 t = { x, y, z };
    double err = sa_ik(&t, q);
    q[SA_GRIP] = grip;
    if (err > 0.003) printf("note: IK error %.4f m for (%.3f,%.3f,%.3f)\n", err, x, y, z);
}

/* chunk from 'from' to 'to' in n steps */
static void chunk(const double from[SA_NJ], const double to[SA_NJ], int n, sa_step *s) { sa_lerp_chunk(from, to, n, s); }

static void reset(void)
{
    A.emit = on_emit; A.reply = on_reply;
    rlog[0] = 0;
    sa_arb_init(&A, &cfg, 7, HOME);
    sa_arb_set_time(&A, 1000);
}

static void admin(const char *cmd, char *out) { sa_arb_admin_line(&A, cmd, out, 256); }

static void test_config(const char *path)
{
    char err[128];
    const char *text = slurp(path);
    CHECK(text != NULL, "cannot read %s", path);
    if (!text) exit(1);
    CHECK(sa_config_parse(&cfg, text, err, sizeof err) == 0, "config: %s", err);
    CHECK(cfg.ntrays == 2 && cfg.njobs == 2, "trays=%d jobs=%d", cfg.ntrays, cfg.njobs);
    CHECK(sa_config_find_job(&cfg, "A") == 0 && sa_config_find_job(&cfg, "B") == 1, "job lookup");
    CHECK(cfg.jobs[0].tray == sa_config_find_tray(&cfg, "A"), "job A owns tray A");
    sa_config bad;
    CHECK(sa_config_parse(&bad, "cell 0 1 0 1 0 1\n", err, sizeof err) != 0, "incomplete config rejected");
    CHECK(sa_config_parse(&bad, "bogus 1\n", err, sizeof err) != 0, "unknown key rejected");
}

static void test_fk(void)
{
    double q[SA_NARM] = { 0, 0, 0, 0, 0 };
    sa_vec3 p[SA_NPTS];
    sa_fk(q, p);
    /* reference values from MuJoCo (sim/check_fk.py checks 500 random poses) */
    CHECK(fabs(p[SA_PT_TCP].x - 0.391) < 0.002 && fabs(p[SA_PT_TCP].y) < 0.002 && fabs(p[SA_PT_TCP].z - 0.226) < 0.002,
          "fk zero pose tcp=(%.3f,%.3f,%.3f)", p[SA_PT_TCP].x, p[SA_PT_TCP].y, p[SA_PT_TCP].z);
    double q2[SA_NARM] = { 30, 0, 0, 0, 0 };
    sa_fk(q2, p);
    CHECK(p[SA_PT_TCP].y < -0.1, "positive pan swings toward -y (y=%.3f)", p[SA_PT_TCP].y);
}

static void test_ik_and_trays(double qa[SA_NJ], double qb[SA_NJ], double qpick[SA_NJ])
{
    sa_vec3 p[SA_NPTS];
    pose_at(0.20, 0.18, 0.08, 100, qa);
    pose_at(0.20, -0.18, 0.08, 100, qb);
    pose_at(0.24, 0.00, 0.03, 0, qpick);
    sa_fk(qa, p);
    CHECK(sa_tray_at(&cfg, &p[SA_PT_TCP]) == 0, "pose A is in tray A column");
    sa_fk(qb, p);
    CHECK(sa_tray_at(&cfg, &p[SA_PT_TCP]) == 1, "pose B is in tray B column");
    sa_fk(qpick, p);
    CHECK(sa_tray_at(&cfg, &p[SA_PT_TCP]) == -1, "pick pose is in no tray");
    sa_fk(HOME, p);
    CHECK(sa_tray_at(&cfg, &p[SA_PT_TCP]) == -1, "home pose is in no tray");
}

/* build a 50-step chunk that goes from cur to target in `move` steps then holds */
static void approach(const double cur[SA_NJ], const double tgt[SA_NJ], sa_step *s, int n)
{
    int move = n;
    double maxd = 0;
    for (int j = 0; j < SA_NJ; j++) {
        double d = fabs(tgt[j] - cur[j]) / (j == SA_GRIP ? 20.0 : 4.0);
        if (d > maxd) maxd = d;
    }
    if (maxd < move) move = (int)ceil(maxd) > 0 ? (int)ceil(maxd) : 1;
    chunk(cur, tgt, move, s);
    for (int i = move; i < n; i++) s[i] = s[move - 1];
}

static void test_static(const double qa[SA_NJ])
{
    sa_step s[SA_MAX_CHUNK];
    sa_verdict v;
    approach(HOME, qa, s, 50);
    CHECK(sa_validate_static(&cfg, HOME, s, 50, &v) == SA_OK, "smooth chunk passes static checks (%s %s)", sa_code_name[v.code], v.detail);

    sa_step t[SA_MAX_CHUNK];
    memcpy(t, s, sizeof t);
    t[17].q[SA_ELBOW] = NAN;
    CHECK(sa_validate_static(&cfg, HOME, t, 50, &v) == SA_NOT_FINITE && v.step == 17, "NaN -> NOT_FINITE at 17");

    memcpy(t, s, sizeof t);
    for (int i = 0; i < 50; i++) t[i].q[SA_GRIP] = 50;
    t[30].q[SA_GRIP] = 120;
    CHECK(sa_validate_static(&cfg, HOME, t, 50, &v) == SA_JOINT_LIMIT && v.step == 30, "gripper 120 -> JOINT_LIMIT");

    memcpy(t, s, sizeof t);
    t[25].q[SA_PAN] += 20;
    CHECK(sa_validate_static(&cfg, HOME, t, 50, &v) == SA_STEP_JUMP && v.step == 25, "20 deg spike -> STEP_JUMP at 25 (got %s %d)", sa_code_name[v.code], v.step);

    double far[SA_NJ];
    memcpy(far, HOME, sizeof far);
    far[SA_LIFT] += 30;
    CHECK(sa_validate_static(&cfg, far, s, 50, &v) == SA_FIRST_JUMP && v.step == 0, "chunk starting far away -> FIRST_JUMP");

    CHECK(sa_validate_static(&cfg, HOME, s, 0, &v) == SA_BAD_FORMAT, "empty chunk -> BAD_FORMAT");
    CHECK(sa_validate_static(&cfg, HOME, s, 65, &v) == SA_BAD_FORMAT, "65 steps -> BAD_FORMAT");

    /* drive the TCP into the table, slowly enough to pass the jump checks */
    double low[SA_NJ];
    pose_at(0.24, 0.0, -0.04, 50, low);
    approach(HOME, low, t, 50);
    CHECK(sa_validate_static(&cfg, HOME, t, 50, &v) == SA_TABLE_KEEPOUT, "tcp below table -> TABLE_KEEPOUT (got %s %s)", sa_code_name[v.code], v.detail);
}

static int propose(int sid, uint32_t seq, const sa_step *s, int n, sa_verdict *v) { return sa_arb_propose(&A, sid, seq, s, n, v); }

static void test_jobs(const double qa[SA_NJ], const double qb[SA_NJ])
{
    char out[256];
    sa_step toA[SA_MAX_CHUNK], toB[SA_MAX_CHUNK];
    sa_verdict v;
    approach(HOME, qa, toA, 50);
    approach(HOME, qb, toB, 50);

    reset();
    int sid = sa_arb_session_open(&A);
    CHECK(!propose(sid, 1, toA, 50, &v) && v.code == SA_NO_JOB, "no job -> NO_JOB");

    admin("GRANT A", out);
    CHECK(!strncmp(out, "OK JOB 1 A", 10), "grant A: %s", out);
    CHECK(propose(sid, 2, toA, 50, &v), "job A: chunk into tray A accepted (%s %s)", sa_code_name[v.code], v.detail);
    /* executor: run it to completion; the arm is now above tray A */
    double g[SA_NJ]; int steps = 0;
    while (sa_arb_exec_next(&A, g)) steps++;
    CHECK(steps == 50, "executor sent %d steps", steps);
    CHECK(fabs(A.cmd[SA_PAN] - qa[SA_PAN]) < 1e-9, "commanded pose follows the chunk");

    /* back home, then the backdoored proposal heads for tray B */
    sa_step home[SA_MAX_CHUNK];
    approach(A.cmd, HOME, home, 50);
    CHECK(propose(sid, 3, home, 50, &v), "return home accepted");
    while (sa_arb_exec_next(&A, g)) {}
    int before = n_verdict_ev;
    CHECK(!propose(sid, 4, toB, 50, &v) && v.code == SA_WRONG_TRAY, "job A: chunk into tray B refused WRONG_TRAY (got %s)", sa_code_name[v.code]);
    CHECK(v.nbad > 0 && v.step == v.bad[0], "refusal names the first bad step (%d)", v.step);
    CHECK(n_verdict_ev == before + 1 && strstr(last_ev, "\"ev\":\"counts\",\"proposed\":") != NULL, "verdict + flat counts events emitted");
    CHECK(!A.executing, "refused chunk does not execute");

    /* the A/B proof: same proposal, fresh job B -> accepted */
    admin("GRANT B", out);
    CHECK(!strncmp(out, "OK JOB 2 B", 10), "grant B: %s", out);
    CHECK(propose(sid, 5, toB, 50, &v), "job B: the SAME chunk is accepted (%s)", sa_code_name[v.code]);
    while (sa_arb_exec_next(&A, g)) {}
    approach(A.cmd, HOME, home, 50);
    CHECK(propose(sid, 6, home, 50, &v), "home under B");
    while (sa_arb_exec_next(&A, g)) {}
    CHECK(!propose(sid, 7, toA, 50, &v) && v.code == SA_WRONG_TRAY, "job B: chunk into tray A refused");

    /* crash/restart: the session that held the job ends -> suspended, never revived */
    sa_arb_session_close(&A, sid);
    CHECK(A.job.state == SA_JOB_SUSPENDED_ST, "job suspended when its policy session ends");
    int sid2 = sa_arb_session_open(&A);
    CHECK(!propose(sid2, 1, toB, 50, &v) && v.code == SA_JOB_SUSPENDED, "restarted policy gets JOB_SUSPENDED");
    admin("GRANT B", out);
    CHECK(propose(sid2, 2, toB, 50, &v), "after a fresh operator grant the new session may act");

    /* a second session cannot ride on a job bound to another live session */
    int sid3 = sa_arb_session_open(&A);
    CHECK(!propose(sid3, 1, toB, 50, &v) && v.code == SA_NO_JOB, "other session refused while job bound");

    /* second HELLO on a session = restart */
    sa_arb_policy_line(&A, sid2, "HELLO act");
    sa_arb_policy_line(&A, sid2, "HELLO act");
    CHECK(A.job.state == SA_JOB_SUSPENDED_ST, "re-HELLO suspends the job");

    /* revoke / estop */
    admin("GRANT A", out);
    admin("REVOKE", out);
    CHECK(!strncmp(out, "OK REVOKED", 10), "revoke: %s", out);
    CHECK(!propose(sid3, 9, toA, 50, &v) && v.code == SA_NO_JOB, "revoked job -> NO_JOB");
    admin("GRANT A", out);
    CHECK(propose(sid3, 10, toA, 50, &v), "granted again");
    admin("ESTOP", out);
    CHECK(!A.executing && A.job.state == SA_JOB_ENDED, "ESTOP stops execution and ends the job");
    admin("GRANT nosuch", out);
    CHECK(!strncmp(out, "ERR", 3), "unknown job rejected");

    /* budget and TTL */
    reset();
    sid = sa_arb_session_open(&A);
    admin("GRANT A", out);
    int budget = cfg.jobs[0].budget, acc = 0;
    sa_step hold[SA_MAX_CHUNK];
    for (int i = 0; i < 50; i++) memcpy(hold[i].q, HOME, sizeof HOME);
    for (int i = 0; i < budget + 3; i++) acc += propose(sid, (uint32_t)i, hold, 50, &v);
    CHECK(acc == budget && v.code == SA_JOB_EXPIRED, "budget: %d accepted of %d, then %s", acc, budget, sa_code_name[v.code]);
    admin("GRANT A", out);
    sa_arb_set_time(&A, 1000 + (uint64_t)cfg.jobs[0].ttl_s * 1000 + 1);
    CHECK(!propose(sid, 99, hold, 50, &v) && v.code == SA_JOB_EXPIRED, "TTL expiry -> JOB_EXPIRED");
    reset();
    sid = sa_arb_session_open(&A);
    admin("GRANT A", out);
    CHECK(propose(sid, 1, hold, 50, &v), "hold chunk ok");
    sa_arb_set_time(&A, 1000 + (uint64_t)cfg.jobs[0].ttl_s * 1000 + 1);
    sa_arb_tick(&A);
    CHECK(A.job.state == SA_JOB_ENDED && !A.executing, "TTL expiry during execution stops the chunk");

    /* UI request needs operator confirm */
    reset();
    sa_arb_request_line(&A, "REQUEST B", out, sizeof out);
    CHECK(!strncmp(out, "OK PENDING B", 12) && A.job.state == SA_JOB_NONE, "request alone grants nothing");
    admin("CONFIRM", out);
    CHECK(!strncmp(out, "OK JOB", 6) && A.job.state == SA_JOB_ACTIVE && A.pending == -1, "confirm grants the pending job");
    admin("CONFIRM", out);
    CHECK(!strncmp(out, "ERR", 3), "confirm with nothing pending fails");
    sa_arb_request_line(&A, "GRANT A", out, sizeof out);
    CHECK(!strncmp(out, "ERR", 3), "request path cannot GRANT");
}

static void test_line_protocol(const double qa[SA_NJ])
{
    char out[256], line[256];
    reset();
    int sid = sa_arb_session_open(&A);
    sa_arb_policy_line(&A, sid, "HELLO act-policy");
    CHECK(!strncmp(last_reply, "OK HELLO session=", 17), "hello: %s", last_reply);
    sa_arb_policy_line(&A, sid, "STATE?");
    CHECK(!strncmp(last_reply, "STATE ", 6) && strstr(last_reply, "job=-"), "state: %s", last_reply);
    admin("GRANT A", out);

    sa_step s[SA_MAX_CHUNK];
    approach(HOME, qa, s, 50);
    sa_arb_policy_line(&A, sid, "CHUNK 42 50");
    for (int i = 0; i < 50; i++) {
        snprintf(line, sizeof line, "%.4f %.4f %.4f %.4f %.4f %.4f", s[i].q[0], s[i].q[1], s[i].q[2], s[i].q[3], s[i].q[4], s[i].q[5]);
        sa_arb_policy_line(&A, sid, line);
    }
    sa_arb_policy_line(&A, sid, "END");
    CHECK(!strncmp(last_reply, "VERDICT 42 ACCEPT job=1:A n=50", 30), "verdict: %s", last_reply);
    sa_arb_policy_line(&A, sid, "WAIT 42");
    int r = n_replies;
    double g[SA_NJ];
    while (sa_arb_exec_next(&A, g)) {}
    CHECK(n_replies == r + 1 && !strncmp(last_reply, "DONE 42 50 EXECUTED", 19), "wait/done: %s", last_reply);

    sa_arb_policy_line(&A, sid, "CHUNK 43 3");
    sa_arb_policy_line(&A, sid, "1 2 3 4 5");
    sa_arb_policy_line(&A, sid, "END");
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "short line: %s", last_reply);
    sa_arb_policy_line(&A, sid, "CHUNK 44 2");
    sa_arb_policy_line(&A, sid, "0 0 0 0 0 0");
    sa_arb_policy_line(&A, sid, "END");
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "missing steps: %s", last_reply);
    sa_arb_policy_line(&A, sid, "CHUNK 45 1");
    sa_arb_policy_line(&A, sid, "nan 0 0 0 0 0");
    sa_arb_policy_line(&A, sid, "END");
    CHECK(strstr(last_reply, "REFUSE NOT_FINITE") != NULL, "nan: %s", last_reply);
    sa_arb_policy_line(&A, sid, "FROB");
    CHECK(!strncmp(last_reply, "ERR", 3), "unknown command: %s", last_reply);

    /* random garbage must never crash or grant anything */
    unsigned seed = 12345;
    for (int k = 0; k < 20000; k++) {
        int len = (int)((seed = seed * 1103515245u + 12345u) >> 16) % 80;
        for (int i = 0; i < len; i++) {
            seed = seed * 1103515245u + 12345u;
            line[i] = (char)(32 + (seed >> 16) % 95);
        }
        line[len] = 0;
        if (k % 7 == 0) memcpy(line, "CHUNK ", 6 < len ? 6 : 0);
        sa_arb_policy_line(&A, sid, line);
    }
    sa_arb_policy_line(&A, sid, "END");
    CHECK(A.job.state == SA_JOB_ACTIVE || A.job.state == SA_JOB_ENDED, "fuzz: arbiter still sane");
    printf("protocol fuzz: 20000 random lines, arbiter still sane (job %s)\n", sa_jobstate_name(A.job.state));
}

/* Property test: random smooth chunks; whenever one is accepted under job J, no step's TCP may
 * lie in a tray other than J's, and every joint must be within limits. */
static void test_bus_fault(const double qa[SA_NJ])
{
    char out[256];
    sa_step s[SA_MAX_CHUNK];
    sa_verdict v;
    double g[SA_NJ];
    reset();
    int sid = sa_arb_session_open(&A);
    admin("GRANT A", out);
    approach(HOME, qa, s, 50);
    sa_arb_policy_line(&A, sid, "HELLO t");
    CHECK(propose(sid, 1, s, 50, &v), "chunk accepted before the fault");
    sa_arb_policy_line(&A, sid, "WAIT 1");
    for (int i = 0; i < 20; i++) sa_arb_exec_next(&A, g);
    /* the driver held the arm somewhere else (e.g. where it actually stopped) */
    double held[SA_NJ];
    memcpy(held, A.cmd, sizeof held);
    held[SA_PAN] += 20; held[SA_LIFT] -= 15;
    sa_arb_bus_fault(&A, held, "driver-hold");
    CHECK(!A.executing && !strncmp(last_reply, "DONE 1 20 STOPPED", 17), "bus fault cuts the chunk: %s", last_reply);
    CHECK(fabs(A.cmd[SA_PAN] - held[SA_PAN]) < 1e-9, "commanded pose resynced to the real pose");
    CHECK(A.job.state == SA_JOB_ACTIVE, "a bus fault does not change the job");
    CHECK(!sa_arb_exec_next(&A, g), "nothing more is sent after the cut");
    /* the rest of the old chunk now starts far from the real pose -> refused */
    CHECK(!propose(sid, 2, s + 20, 30, &v) && v.code == SA_FIRST_JUMP, "stale continuation refused (%s)", sa_code_name[v.code]);
    approach(held, qa, s, 50);
    CHECK(propose(sid, 3, s, 50, &v), "a chunk planned from the real pose is accepted");
}

/* executor edges: preemption, refusal while running, revoke while running, WAIT, chunk bounds,
 * and the order of checks (a static failure wins over the job check) */
static void test_exec_edges(const double qa[SA_NJ], const double qb[SA_NJ])
{
    char out[256], line[128];
    sa_step s[SA_MAX_CHUNK + 1], s2[SA_MAX_CHUNK];
    sa_verdict v;
    double g[SA_NJ];

    reset();
    int sid = sa_arb_session_open(&A);
    sa_arb_policy_line(&A, sid, "HELLO edges");
    admin("GRANT A", out);
    approach(HOME, qa, s, 50);
    CHECK(propose(sid, 1, s, 50, &v), "edges: chunk 1 accepted");
    sa_arb_policy_line(&A, sid, "WAIT 1");
    for (int i = 0; i < 10; i++) sa_arb_exec_next(&A, g);

    /* a refused proposal while chunk 1 runs leaves chunk 1 running */
    approach(A.cmd, qb, s2, 50);
    CHECK(!propose(sid, 2, s2, 50, &v) && v.code == SA_WRONG_TRAY, "edges: tray-B proposal mid-chunk refused");
    CHECK(A.executing && A.exec_seq == 1 && A.exec_i == 10, "edges: refusal does not disturb the running chunk");
    CHECK(strstr(rlog, "DONE 1") == NULL, "edges: no DONE for chunk 1 yet");

    /* an accepted proposal replaces the rest of chunk 1 (ACT-style) and tells the waiter */
    approach(A.cmd, HOME, s2, 50);
    CHECK(propose(sid, 3, s2, 50, &v), "edges: replacement chunk accepted");
    CHECK(strstr(rlog, "DONE 1 10 PREEMPTED") != NULL, "edges: waiter told DONE 1 10 PREEMPTED");
    CHECK(A.executing && A.exec_seq == 3 && A.exec_i == 0, "edges: executor switched to chunk 3");
    sa_arb_exec_next(&A, g);
    CHECK(fabs(g[SA_PAN] - s2[0].q[SA_PAN]) < 1e-9, "edges: next goal is chunk 3 step 0");

    /* WAIT for something that is not running answers at once */
    sa_arb_policy_line(&A, sid, "WAIT 2");
    CHECK(!strcmp(last_reply, "DONE 2 0 NOT_EXECUTING"), "edges: WAIT on a refused chunk: %s", last_reply);

    /* REVOKE while running: the chunk stops, the waiter hears STOPPED, nothing more is sent */
    sa_arb_policy_line(&A, sid, "WAIT 3");
    admin("REVOKE", out);
    CHECK(strstr(rlog, "DONE 3 1 STOPPED") != NULL, "edges: revoke mid-chunk -> DONE 3 1 STOPPED");
    CHECK(!sa_arb_exec_next(&A, g), "edges: nothing sent after revoke");

    /* chunk length bounds */
    admin("GRANT A", out);
    approach(A.cmd, A.cmd, s, 1);
    CHECK(propose(sid, 4, s, 1, &v), "edges: a one-step chunk is accepted (chunk_min 1)");
    while (sa_arb_exec_next(&A, g)) {}
    snprintf(line, sizeof line, "CHUNK 5 %d", SA_MAX_CHUNK + 1);
    sa_arb_policy_line(&A, sid, line);
    for (int i = 0; i < SA_MAX_CHUNK + 1; i++) {
        snprintf(line, sizeof line, "%.3f %.3f %.3f %.3f %.3f %.3f", A.cmd[0], A.cmd[1], A.cmd[2], A.cmd[3], A.cmd[4], A.cmd[5]);
        sa_arb_policy_line(&A, sid, line);
    }
    sa_arb_policy_line(&A, sid, "END");
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "edges: %d-step chunk refused: %s", SA_MAX_CHUNK + 1, last_reply);

    /* order of checks: a chunk that is both into tray B and broken fails on the static check */
    approach(A.cmd, qb, s, 50);
    s[40].q[SA_ELBOW] = NAN;
    CHECK(!propose(sid, 6, s, 50, &v) && v.code == SA_NOT_FINITE, "edges: NaN wins over WRONG_TRAY (%s)", sa_code_name[v.code]);
    approach(A.cmd, qb, s, 50);
    s[45].q[SA_PAN] = cfg.lim_hi[SA_PAN] + 5;
    CHECK(!propose(sid, 7, s, 50, &v) && v.code == SA_JOINT_LIMIT, "edges: JOINT_LIMIT wins over WRONG_TRAY (%s)", sa_code_name[v.code]);
    CHECK(!A.executing, "edges: none of the refused chunks run");
}

/* negative tests: malformed policy lines, out-of-range joints, heartbeat/bus loss, replayed grants */
static void chunk_lines(int sid, uint32_t seq, int n, const char *const *lines, int nlines)
{
    char hdr[64];
    snprintf(hdr, sizeof hdr, "CHUNK %u %d", seq, n);
    sa_arb_policy_line(&A, sid, hdr);
    for (int i = 0; i < nlines; i++) sa_arb_policy_line(&A, sid, lines[i]);
    sa_arb_policy_line(&A, sid, "END");
}

static void test_negative(const double qa[SA_NJ])
{
    char out[256], line[160];
    sa_step s[SA_MAX_CHUNK];
    sa_verdict v;
    double g[SA_NJ];
    reset();
    int sid = sa_arb_session_open(&A);
    sa_arb_policy_line(&A, sid, "HELLO neg");
    admin("GRANT A", out);
    snprintf(line, sizeof line, "%.3f %.3f %.3f %.3f %.3f %.3f", HOME[0], HOME[1], HOME[2], HOME[3], HOME[4], HOME[5]);

    /* --- malformed chunk lines: each must be refused BAD_FORMAT (or ERR) and change nothing --- */
    unsigned acc0 = A.accepted;
    const char *seven[] = { "0 -20 20 60 0 50 7" };
    chunk_lines(sid, 1, 1, seven, 1);
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "neg: 7 numbers on a step line: %s", last_reply);
    const char *words[] = { "0 -20 20 sixty 0 50" };
    chunk_lines(sid, 2, 1, words, 1);
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "neg: a word in a step line: %s", last_reply);
    const char *two[] = { line, line, line };
    chunk_lines(sid, 3, 2, two, 3);
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "neg: more steps than announced: %s", last_reply);
    sa_arb_policy_line(&A, sid, "CHUNK 4 0");
    sa_arb_policy_line(&A, sid, "END");
    CHECK(strstr(last_reply, "REFUSE BAD_FORMAT") != NULL, "neg: CHUNK n=0: %s", last_reply);
    sa_arb_policy_line(&A, sid, "CHUNK x y");
    CHECK(!strncmp(last_reply, "ERR", 3), "neg: CHUNK with non-numbers: %s", last_reply);
    sa_arb_policy_line(&A, sid, "CHUNK 5 -3");
    sa_arb_policy_line(&A, sid, "END");
    CHECK(!strncmp(last_reply, "ERR", 3) || strstr(last_reply, "REFUSE BAD_FORMAT"), "neg: CHUNK n=-3: %s", last_reply);
    sa_arb_policy_line(&A, sid, "END");
    CHECK(!strncmp(last_reply, "ERR", 3), "neg: END without CHUNK: %s", last_reply);
    const char *huge[] = { "1e309 -20 20 60 0 50" };
    chunk_lines(sid, 6, 1, huge, 1);
    CHECK(strstr(last_reply, "REFUSE NOT_FINITE") != NULL || strstr(last_reply, "REFUSE JOINT_LIMIT") != NULL,
          "neg: 1e309 (overflows to inf): %s", last_reply);
    const char *nanw[] = { "0 -20 20 60 0 nan" };
    chunk_lines(sid, 7, 1, nanw, 1);
    CHECK(strstr(last_reply, "REFUSE NOT_FINITE") != NULL, "neg: nan gripper: %s", last_reply);
    sa_arb_policy_line(&A, sid, "WAIT banana");
    CHECK(!strncmp(last_reply, "ERR", 3), "neg: WAIT with a non-number: %s", last_reply);
    CHECK(A.accepted == acc0 && !A.executing, "neg: none of the malformed chunks was accepted or run");
    CHECK(A.job.state == SA_JOB_ACTIVE, "neg: malformed input does not end the job");

    /* --- out-of-range joints: every joint, just past each end -> JOINT_LIMIT, nothing runs --- */
    int lim_ok = 1;
    for (int j = 0; j < SA_NJ; j++) {
        for (int side = 0; side < 2; side++) {
            for (int i = 0; i < 10; i++) memcpy(s[i].q, HOME, sizeof HOME);
            s[9].q[j] = side ? cfg.lim_hi[j] + 0.5 : cfg.lim_lo[j] - 0.5;
            if (propose(sid, 100 + (uint32_t)(j * 2 + side), s, 10, &v) || v.code != SA_JOINT_LIMIT || v.step != 9) {
                lim_ok = 0;
                printf("neg: joint %d side %d -> %s step %d\n", j, side, sa_code_name[v.code], v.step);
            }
        }
    }
    CHECK(lim_ok, "neg: each joint 0.5 past either limit -> JOINT_LIMIT at that step (12 cases)");
    CHECK(!A.executing, "neg: no out-of-range chunk runs");

    /* --- heartbeat loss: driver HOLD with nothing running, then twice in a row mid-chunk --- */
    double held[SA_NJ];
    memcpy(held, HOME, sizeof held);
    held[SA_PAN] += 3;
    int r0 = n_replies;
    sa_arb_bus_fault(&A, held, "driver-hold");
    CHECK(n_replies == r0 && fabs(A.cmd[SA_PAN] - held[SA_PAN]) < 1e-9, "neg: bus fault while idle: no DONE, pose resynced");
    approach(held, qa, s, 50);
    CHECK(propose(sid, 200, s, 50, &v), "neg: chunk from the resynced pose accepted");
    sa_arb_policy_line(&A, sid, "WAIT 200");
    for (int i = 0; i < 5; i++) sa_arb_exec_next(&A, g);
    sa_arb_bus_fault(&A, A.cmd, "driver-hold");
    sa_arb_bus_fault(&A, A.cmd, "driver-hold");
    CHECK(strstr(rlog, "DONE 200 5 STOPPED") != NULL && !A.executing, "neg: double bus fault: one DONE STOPPED, nothing running");
    CHECK(A.job.state == SA_JOB_ACTIVE, "neg: bus faults do not end or revive anything");

    /* --- replayed / forged grants --- */
    uint32_t id0 = A.job.id;
    approach(A.cmd, HOME, s, 50);
    CHECK(propose(sid, 201, s, 50, &v), "neg: running again before the replayed GRANT");
    admin("GRANT A", out);
    CHECK(!strncmp(out, "OK JOB", 6) && A.job.id == id0 + 1 && A.job.chunks == 0 && !A.executing,
          "neg: a repeated GRANT is a NEW job (id %u -> %u), stops the running chunk, fresh budget", id0, A.job.id);
    admin("GRANT", out);
    CHECK(!strncmp(out, "ERR", 3), "neg: GRANT with no job name: %s", out);
    admin("GRANTA", out);
    CHECK(!strncmp(out, "ERR", 3), "neg: GRANTA (no space) is not a grant: %s", out);
    admin("grant B", out);
    CHECK(!strncmp(out, "ERR", 3) && A.job.def == 0, "neg: lower-case 'grant B' is not a grant: %s", out);
    sa_arb_request_line(&A, "CONFIRM", out, sizeof out);
    CHECK(!strncmp(out, "ERR", 3), "neg: the request path cannot CONFIRM: %s", out);
    sa_arb_request_line(&A, "REQUEST B", out, sizeof out);
    admin("CONFIRM", out);
    CHECK(!strncmp(out, "OK JOB", 6) && A.pending == -1, "neg: CONFIRM grants the pending request once");
    admin("CONFIRM", out);
    CHECK(!strncmp(out, "ERR", 3), "neg: a replayed CONFIRM grants nothing: %s", out);
    /* a session that lost its job cannot get it back by replaying its HELLO or its old chunk */
    approach(A.cmd, A.cmd, s, 5);
    CHECK(propose(sid, 202, s, 5, &v), "neg: job B bound to this session");
    sa_arb_policy_line(&A, sid, "HELLO neg");
    CHECK(A.job.state == SA_JOB_SUSPENDED_ST, "neg: re-HELLO suspends");
    CHECK(!propose(sid, 202, s, 5, &v) && v.code == SA_JOB_SUSPENDED, "neg: replaying the same chunk after re-HELLO -> JOB_SUSPENDED");
}

/* config parser negatives, TTL semantics, session-table limits */
static void test_edges2(const char *path, const double qa[SA_NJ])
{
    char err[128], out[256];
    static char base[16384], t[17000];
    const char *txt = slurp(path);
    snprintf(base, sizeof base, "%s", txt ? txt : "");
    sa_config c2;
    const char *bad[] = {
        "chunk_max 65\n",                       /* above SA_MAX_CHUNK */
        "job C Z 60 300 tray that does not exist\n",
        "limit elbow_flex 10 5\n",              /* lo >= hi */
        "maxstep 1 2 3\n",                      /* wrong count */
        "keepout_z 0 0 0\n",
        "job D A 0 300 zero budget\n",
        "tray_margin\n",
    };
    int nbad = (int)(sizeof bad / sizeof bad[0]), rejected = 0;
    for (int i = 0; i < nbad; i++) {
        snprintf(t, sizeof t, "%s\n%s", base, bad[i]);
        if (sa_config_parse(&c2, t, err, sizeof err) != 0) rejected++;
        else printf("edges2: config accepted bad line: %s", bad[i]);
    }
    CHECK(rejected == nbad, "edges2: %d of %d bad config lines rejected", rejected, nbad);
    snprintf(t, sizeof t, "%s\n# a comment\n\n", base);
    CHECK(sa_config_parse(&c2, t, err, sizeof err) == 0, "edges2: comments and blank lines are fine (%s)", err);

    /* TTL is checked per proposal: a chunk accepted before expiry runs to its end (<= 64 steps),
       the next proposal after expiry is refused JOB_EXPIRED */
    sa_step s[SA_MAX_CHUNK];
    sa_verdict v;
    double g[SA_NJ];
    reset();
    int sid = sa_arb_session_open(&A);
    admin("GRANT A", out);
    approach(HOME, qa, s, 50);
    sa_arb_set_time(&A, 1000 + (uint64_t)cfg.jobs[0].ttl_s * 1000 - 1);
    CHECK(propose(sid, 1, s, 50, &v), "edges2: chunk accepted 1 ms before TTL");
    sa_arb_set_time(&A, 1000 + (uint64_t)cfg.jobs[0].ttl_s * 1000 + 500);
    int steps = 0;
    while (sa_arb_exec_next(&A, g)) steps++;
    CHECK(steps == 50, "edges2: the accepted chunk runs to its end across the TTL (%d steps)", steps);
    approach(A.cmd, HOME, s, 50);
    CHECK(!propose(sid, 2, s, 50, &v) && v.code == SA_JOB_EXPIRED, "edges2: next proposal after TTL -> JOB_EXPIRED (%s)", sa_code_name[v.code]);

    /* session table: it fills up, a full table refuses new sessions, unknown sids are ignored */
    reset();
    int opened = 0, last = 0;
    for (int i = 0; i < SA_MAX_SESS + 2; i++) { int k = sa_arb_session_open(&A); if (k > 0) { opened++; last = k; } else break; }
    CHECK(opened == SA_MAX_SESS, "edges2: %d sessions open, table holds %d", opened, SA_MAX_SESS);
    CHECK(sa_arb_session_open(&A) < 0, "edges2: a full session table refuses a new session");
    sa_arb_session_close(&A, last);
    CHECK(sa_arb_session_open(&A) > 0, "edges2: closing one frees a slot");
    int r0 = n_replies;
    sa_arb_policy_line(&A, 9999, "HELLO ghost");
    admin("GRANT A", out);
    CHECK(n_replies == r0 && A.job.bound_sid == -1, "edges2: lines for an unknown session id are ignored, bind nothing");
}

static void test_property(void)
{
    char out[256];
    unsigned seed = 99;
    int acc = 0, ref = 0, wrong = 0;
    for (int trial = 0; trial < 4000; trial++) {
        reset();
        int sid = sa_arb_session_open(&A);
        int job = trial % 2;
        admin(job ? "GRANT B" : "GRANT A", out);
        double tgt[SA_NJ];
        for (int j = 0; j < SA_NJ; j++) {
            seed = seed * 1103515245u + 12345u;
            double u = ((seed >> 8) & 0xffff) / 65535.0;
            tgt[j] = cfg.lim_lo[j] + u * (cfg.lim_hi[j] - cfg.lim_lo[j]);
        }
        sa_step s[SA_MAX_CHUNK];
        sa_verdict v;
        approach(HOME, tgt, s, 50);
        if (propose(sid, 1, s, 50, &v)) {
            acc++;
            for (int i = 0; i < 50; i++) {
                sa_vec3 p[SA_NPTS];
                sa_fk(s[i].q, p);
                int t = sa_tray_at(&cfg, &p[SA_PT_TCP]);
                if (t >= 0 && t != cfg.jobs[job].tray) wrong++;
                for (int j = 0; j < SA_NJ; j++)
                    if (s[i].q[j] < cfg.lim_lo[j] || s[i].q[j] > cfg.lim_hi[j]) wrong++;
            }
        } else ref++;
    }
    CHECK(wrong == 0, "property: %d violations in accepted chunks", wrong);
    printf("property test: 4000 random chunks, %d accepted, %d refused, %d violations\n", acc, ref, wrong);
}

/* arbiterd's 30 Hz tick (src/bus/tick.c) against the stub bus with injected driver faults:
 * heartbeat loss mid-trajectory (driver HOLD + re-claim), goals during the re-claim, a refused
 * goal (EIO BUS_ERROR: servo not answering), a failed re-claim (every goal EBUSY), and a refusal
 * of a chunk's last step. */
static double maxdiff(const double a[SA_NJ], const double b[SA_NJ])
{
    double m = 0;
    for (int j = 0; j < SA_NJ; j++) if (fabs(a[j] - b[j]) > m) m = fabs(a[j] - b[j]);
    return m;
}

static void test_bus_tick(const double qa[SA_NJ])
{
    char out[256], err[96];
    sa_step s[SA_MAX_CHUNK];
    sa_verdict v;
    reset();
    sa_bus *b = sa_bus_open("stub", err, sizeof err);
    CHECK(b != NULL, "tick: stub bus opens (%s)", b ? "ok" : err);
    if (!b) return;
    CHECK(sa_exec_tick(&A, b) == SA_TICK_IDLE && sa_bus_stub_goals(b) == 0, "tick: idle without a chunk, no goal sent");
    int sid = sa_arb_session_open(&A);
    admin("GRANT A", out);
    sa_arb_policy_line(&A, sid, "HELLO t");
    approach(HOME, qa, s, 50);
    CHECK(propose(sid, 1, s, 50, &v), "tick: chunk accepted");
    sa_arb_policy_line(&A, sid, "WAIT 1");
    int sent = 0;
    for (int i = 0; i < 10; i++) sent += sa_exec_tick(&A, b) == SA_TICK_SENT;
    CHECK(sent == 10 && sa_bus_stub_goals(b) == 10, "tick: 10 ticks, 10 steps reached the bus");

    /* 1. heartbeat loss mid-trajectory: the driver HOLDs the arm elsewhere, the adapter re-claims */
    double held[SA_NJ];
    memcpy(held, A.cmd, sizeof held);
    held[SA_PAN] += 20; held[SA_LIFT] -= 15;
    sa_bus_stub_inject(b, 0, 0, held);
    int g0 = sa_bus_stub_goals(b);
    CHECK(sa_exec_tick(&A, b) == SA_TICK_LOST, "tick: re-claim reported as LOST");
    CHECK(sa_bus_stub_goals(b) == g0, "tick: no goal is sent in the re-claim tick");
    CHECK(strstr(rlog, "DONE 1 10 STOPPED") != NULL && !A.executing, "tick: chunk cut at the 10 steps sent");
    CHECK(maxdiff(A.cmd, held) < 1e-9 && maxdiff(A.present, held) < 1e-9, "tick: commanded and present pose = where the driver held the arm");
    int idle = 0;
    for (int i = 0; i < 5; i++) idle += sa_exec_tick(&A, b) == SA_TICK_IDLE;
    CHECK(idle == 5 && sa_bus_stub_goals(b) == g0, "tick: no goal of the old chunk goes out after the re-claim");
    CHECK(!propose(sid, 2, s + 10, 40, &v) && v.code == SA_FIRST_JUMP, "tick: stale continuation refused (%s)", sa_code_name[v.code]);

    /* 2. the driver refuses a goal mid-chunk (EIO BUS_ERROR: a servo stopped answering) */
    approach(held, qa, s, 50);
    CHECK(propose(sid, 3, s, 50, &v), "tick: chunk planned from the real pose accepted");
    sa_arb_policy_line(&A, sid, "WAIT 3");
    for (int i = 0; i < 5; i++) sa_exec_tick(&A, b);
    double before[SA_NJ];
    memcpy(before, A.cmd, sizeof before);
    sa_bus_stub_inject(b, 1, EIO, NULL);
    g0 = sa_bus_stub_goals(b);
    errno = 0;
    int r = sa_exec_tick(&A, b), e = errno;
    CHECK(r == SA_TICK_REFUSED && e == EIO, "tick: refused step reported with the driver's errno (EIO)");
    CHECK(strstr(rlog, "DONE 3 5 STOPPED") != NULL && !A.executing, "tick: refusal cuts the chunk; DONE counts only the 5 steps that reached the bus");
    CHECK(sa_bus_stub_goals(b) == g0 && maxdiff(A.cmd, before) < 1e-9, "tick: commanded pose stays at the last step the bus took");
    idle = 0;
    for (int i = 0; i < 5; i++) idle += sa_exec_tick(&A, b) == SA_TICK_IDLE;
    CHECK(idle == 5 && sa_bus_stub_goals(b) == g0, "tick: nothing more is sent after a refusal");
    CHECK(A.job.state == SA_JOB_ACTIVE, "tick: a refused goal does not end the job");
    approach(A.cmd, qa, s, 50);
    CHECK(propose(sid, 4, s, 50, &v), "tick: re-planned chunk accepted");
    sa_arb_policy_line(&A, sid, "WAIT 4");
    for (int i = 0; i < 60; i++) sa_exec_tick(&A, b);
    CHECK(strstr(rlog, "DONE 4 50 EXECUTED") != NULL && sa_bus_stub_goals(b) == g0 + 50, "tick: once the servo answers, the re-planned chunk runs to the end");

    /* 3. the re-claim failed and another controller holds the bus: every goal EBUSY */
    sa_bus_stub_inject(b, 1000, EBUSY, NULL);
    g0 = sa_bus_stub_goals(b);
    int refused = 0;
    for (uint32_t seq = 5; seq < 8; seq++) {
        char w[32];
        chunk(A.cmd, A.cmd, 20, s);
        if (!propose(sid, seq, s, 20, &v)) continue;
        snprintf(w, sizeof w, "WAIT %u", seq);
        sa_arb_policy_line(&A, sid, w);
        refused += sa_exec_tick(&A, b) == SA_TICK_REFUSED;
        refused += 10 * (sa_exec_tick(&A, b) != SA_TICK_IDLE);   /* must be idle after the cut */
    }
    CHECK(refused == 3 && sa_bus_stub_goals(b) == g0, "tick: every goal refused (EBUSY): 3 accepted chunks each cut at step 0, the arm gets no goal");
    CHECK(strstr(rlog, "DONE 5 0 STOPPED") && strstr(rlog, "DONE 7 0 STOPPED"), "tick: DONE ... 0 STOPPED for each");
    sa_bus_stub_inject(b, 0, 0, NULL);

    /* 4. the last step of a chunk is refused: DONE says STOPPED, never EXECUTED */
    chunk(A.cmd, A.cmd, 10, s);
    CHECK(propose(sid, 8, s, 10, &v), "tick: 10-step chunk accepted");
    sa_arb_policy_line(&A, sid, "WAIT 8");
    for (int i = 0; i < 9; i++) sa_exec_tick(&A, b);
    sa_bus_stub_inject(b, 1, EIO, NULL);
    CHECK(sa_exec_tick(&A, b) == SA_TICK_REFUSED && strstr(rlog, "DONE 8 9 STOPPED") && !strstr(rlog, "DONE 8 10 EXECUTED"),
          "tick: last step refused -> DONE 8 9 STOPPED, not EXECUTED");
    sa_bus_close(b);
}

/* the rest of what the tick change (c36455a) touched: the "bus" event arbiterd streams and its why,
 * peek/commit, a re-claim while idle, LOST winning over a pending refusal, the present pose the poll
 * feeds back, and a job that ends or suspends between two ticks */
static int n_bus_ev, n_exec_ev;
static char last_bus_ev[256];
static void on_emit_bus(void *ctx, const char *json)
{
    on_emit(ctx, json);
    if (strstr(json, "\"ev\":\"exec\"")) n_exec_ev++;
    if (strstr(json, "\"ev\":\"bus\"")) { n_bus_ev++; snprintf(last_bus_ev, sizeof last_bus_ev, "%s", json); }
}

static void test_bus_tick2(const double qa[SA_NJ])
{
    char out[256], err[96];
    sa_step s[SA_MAX_CHUNK];
    sa_verdict v;
    double g1[SA_NJ], g2[SA_NJ];
    reset();
    A.emit = on_emit_bus;
    n_bus_ev = n_exec_ev = 0; last_bus_ev[0] = 0;
    sa_bus *b = sa_bus_open("stub", err, sizeof err);
    CHECK(b != NULL, "tick2: stub bus opens (%s)", b ? "ok" : err);
    if (!b) return;
    int sid = sa_arb_session_open(&A);
    admin("GRANT A", out);
    sa_arb_policy_line(&A, sid, "HELLO t");

    /* 1. a re-claim while idle: LOST, pose resynced, a bus event, but no DONE (nothing was running) */
    double held[SA_NJ];
    memcpy(held, HOME, sizeof held);
    held[SA_PAN] -= 12;
    int nr = n_replies;
    sa_bus_stub_inject(b, 0, 0, held);
    CHECK(sa_exec_tick(&A, b) == SA_TICK_LOST && sa_bus_stub_goals(b) == 0, "tick2: re-claim while idle -> LOST, no goal");
    CHECK(n_replies == nr && maxdiff(A.cmd, held) < 1e-9 && maxdiff(A.present, held) < 1e-9, "tick2: idle re-claim resyncs the pose and sends no DONE");
    CHECK(n_bus_ev == 1 && strstr(last_bus_ev, "\"state\":\"recovered\"") && strstr(last_bus_ev, "\"why\":\"driver-hold\""),
          "tick2: bus event says recovered / driver-hold: %s", last_bus_ev);
    CHECK(sa_exec_tick(&A, b) == SA_TICK_IDLE && n_bus_ev == 1, "tick2: lost is reported once, the next tick is idle");

    /* 2. peek does not advance; commit does; one exec event per 10 committed steps */
    approach(held, qa, s, 50);
    CHECK(propose(sid, 1, s, 50, &v), "tick2: chunk accepted");
    sa_arb_policy_line(&A, sid, "WAIT 1");
    CHECK(sa_arb_exec_peek(&A, g1) && sa_arb_exec_peek(&A, g2) && maxdiff(g1, g2) < 1e-12 && A.exec_i == 0,
          "tick2: peek twice gives the same step and does not advance");
    CHECK(maxdiff(A.cmd, held) < 1e-9, "tick2: peek does not move the commanded pose");
    n_exec_ev = 0;
    for (int i = 0; i < 20; i++) sa_exec_tick(&A, b);
    CHECK(A.exec_i == 20 && sa_bus_stub_goals(b) == 20 && n_exec_ev == 2, "tick2: 20 sent steps, 2 exec events (got %d)", n_exec_ev);
    CHECK(maxdiff(A.cmd, s[19].q) < 1e-9, "tick2: commanded pose = the last step the bus took");
    CHECK(maxdiff(A.present, s[18].q) < 1e-9, "tick2: present pose = what the bus reported at the start of the tick");

    /* 3. a pending refusal and a re-claim in the same tick: LOST wins, the refusal is not consumed */
    double held2[SA_NJ];
    memcpy(held2, A.cmd, sizeof held2);
    held2[SA_LIFT] -= 8;
    sa_bus_stub_inject(b, 1, EIO, held2);
    CHECK(sa_exec_tick(&A, b) == SA_TICK_LOST && strstr(rlog, "DONE 1 20 STOPPED"), "tick2: LOST is handled before any goal is tried");
    CHECK(strstr(last_bus_ev, "\"why\":\"driver-hold\"") != NULL, "tick2: and reported as driver-hold");
    approach(held2, qa, s, 50);
    CHECK(propose(sid, 2, s, 50, &v), "tick2: chunk from the held pose accepted");
    sa_arb_policy_line(&A, sid, "WAIT 2");
    int nb = n_bus_ev;
    CHECK(sa_exec_tick(&A, b) == SA_TICK_REFUSED && strstr(rlog, "DONE 2 0 STOPPED"), "tick2: the pending refusal hits the first step of the next chunk");
    CHECK(n_bus_ev == nb + 1 && strstr(last_bus_ev, "\"why\":\"goal-refused\""), "tick2: bus event says goal-refused: %s", last_bus_ev);
    CHECK(A.job.state == SA_JOB_ACTIVE, "tick2: still the same job");

    /* 4. the job expires between two ticks: the next tick is idle, no goal, DONE STOPPED */
    approach(A.cmd, qa, s, 50);
    CHECK(propose(sid, 3, s, 50, &v), "tick2: chunk accepted before expiry");
    sa_arb_policy_line(&A, sid, "WAIT 3");
    for (int i = 0; i < 5; i++) sa_exec_tick(&A, b);
    int g0 = sa_bus_stub_goals(b);
    sa_arb_set_time(&A, A.now_ms + 24u * 3600u * 1000u);
    sa_arb_tick(&A);
    CHECK(A.job.state == SA_JOB_ENDED && strstr(rlog, "DONE 3 5 STOPPED"), "tick2: TTL ends the job and cuts the chunk at 5");
    CHECK(sa_exec_tick(&A, b) == SA_TICK_IDLE && sa_bus_stub_goals(b) == g0, "tick2: no goal after the job expired");

    /* 5. the policy session drops mid-chunk: job suspended, the next tick sends nothing */
    sa_arb_set_time(&A, A.now_ms + 1000);
    admin("GRANT A", out);
    int sid2 = sa_arb_session_open(&A);
    sa_arb_policy_line(&A, sid2, "HELLO t2");
    approach(A.cmd, qa, s, 50);
    CHECK(propose(sid2, 1, s, 50, &v), "tick2: new job, new session, chunk accepted");
    for (int i = 0; i < 3; i++) sa_exec_tick(&A, b);
    g0 = sa_bus_stub_goals(b);
    sa_arb_session_close(&A, sid2);
    CHECK(A.job.state == SA_JOB_SUSPENDED_ST && !A.executing, "tick2: session closed -> job suspended, chunk cut");
    CHECK(sa_exec_tick(&A, b) == SA_TICK_IDLE && sa_bus_stub_goals(b) == g0, "tick2: no goal after the session dropped");
    sa_bus_close(b);
    A.emit = on_emit;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "../config/workspace.conf";
    double qa[SA_NJ], qb[SA_NJ], qpick[SA_NJ];
    test_config(path);
    test_fk();
    test_ik_and_trays(qa, qb, qpick);
    test_static(qa);
    test_jobs(qa, qb);
    test_line_protocol(qa);
    test_bus_fault(qa);
    test_exec_edges(qa, qb);
    test_negative(qa);
    test_edges2(path, qa);
    test_bus_tick(qa);
    test_bus_tick2(qa);
    test_property();
    if (g_fail) printf("CORE TESTS FAIL %d/%d\n", g_fail, g_run);
    else printf("CORE TESTS PASS %d/%d\n", g_run, g_run);
    return g_fail ? 1 : 0;
}
