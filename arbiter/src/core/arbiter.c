/* Arbiter state machine: job model (authority per job), policy sessions, the
 * line protocol of docs/PROTOCOL.md, the chunk executor and the event stream.
 * No OS calls: the frontends (QNX resmgr, host TCP) supply time, I/O and the bus. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "sa_core.h"

#define EVBUF 8192

const char *sa_jobstate_name(sa_jobstate s)
{
    switch (s) {
    case SA_JOB_ACTIVE: return "ACTIVE";
    case SA_JOB_SUSPENDED_ST: return "SUSPENDED";
    case SA_JOB_ENDED: return "ENDED";
    default: return "NONE";
    }
}

/* ---------- small helpers ---------- */
static void emit(sa_arbiter *a, const char *json) { if (a->emit) a->emit(a->emit_ctx, json); }
static void reply(sa_arbiter *a, int sid, const char *line) { if (a->reply) a->reply(a->reply_ctx, sid, line); }

static sa_session *sess_get(sa_arbiter *a, int sid)
{
    for (int i = 0; i < SA_MAX_SESS; i++)
        if (a->sess[i].used && a->sess[i].sid == sid) return &a->sess[i];
    return NULL;
}

typedef struct { char *p; size_t left; } jb;
static void jp(jb *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void jp(jb *b, const char *fmt, ...)
{
    if (b->left <= 1) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b->p, b->left, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= b->left) n = (int)b->left - 1;
    b->p += n; b->left -= n;
}

/* JSON-safe copy of a short string (names/descriptions are config/protocol text) */
static void jstr(jb *b, const char *s)
{
    jp(b, "\"");
    for (; s && *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') jp(b, "\\%c", ch);
        else if (ch < 0x20 || ch > 0x7e) jp(b, "?");
        else jp(b, "%c", ch);
    }
    jp(b, "\"");
}

static void jbox(jb *b, const sa_box *x)
{
    jp(b, "[%.3f,%.3f,%.3f,%.3f,%.3f,%.3f]", x->lo[0], x->hi[0], x->lo[1], x->hi[1], x->lo[2], x->hi[2]);
}

static void jq(jb *b, const double q[SA_NJ])
{
    jp(b, "[%.2f,%.2f,%.2f,%.2f,%.2f,%.2f]", q[0], q[1], q[2], q[3], q[4], q[5]);
}

static void jtcp(jb *b, const double q[SA_NJ])
{
    sa_vec3 pts[SA_NPTS];
    sa_fk(q, pts);
    jp(b, "[%.4f,%.4f,%.4f]", pts[SA_PT_TCP].x, pts[SA_PT_TCP].y, pts[SA_PT_TCP].z);
}

static void jjob(sa_arbiter *a, jb *b)
{
    if (a->job.state == SA_JOB_NONE) { jp(b, "null"); return; }
    const sa_jobdef *d = &a->cfg->jobs[a->job.def];
    uint64_t age = (a->now_ms - a->job.t_grant_ms) / 1000;
    jp(b, "{\"id\":%u,\"name\":", a->job.id);
    jstr(b, d->name);
    jp(b, ",\"tray\":");
    jstr(b, a->cfg->trays[d->tray].name);
    jp(b, ",\"desc\":");
    jstr(b, d->desc);
    jp(b, ",\"state\":\"%s\",\"why\":", sa_jobstate_name(a->job.state));
    jstr(b, a->job.why ? a->job.why : "");
    jp(b, ",\"chunks\":%d,\"budget\":%d,\"ttl_s\":%d,\"age_s\":%llu,\"sid\":%d}",
       a->job.chunks, d->budget, d->ttl_s, (unsigned long long)age, a->job.bound_sid);
}

static void jcounts(sa_arbiter *a, jb *b)
{
    jp(b, "{\"proposed\":%u,\"accepted\":%u,\"refused\":{", a->proposed, a->accepted);
    int first = 1;
    for (int c = 1; c < SA_NCODES; c++)
        if (a->refused[c]) { jp(b, "%s\"%s\":%u", first ? "" : ",", sa_code_name[c], a->refused[c]); first = 0; }
    jp(b, "}}");
}

static void ev_job(sa_arbiter *a)
{
    char buf[EVBUF]; jb b = { buf, sizeof buf };
    jp(&b, "{\"ev\":\"job\",\"t\":%llu,\"job\":", (unsigned long long)a->now_ms);
    jjob(a, &b);
    jp(&b, "}");
    emit(a, buf);
}

static void ev_request(sa_arbiter *a)
{
    char buf[256]; jb b = { buf, sizeof buf };
    jp(&b, "{\"ev\":\"request\",\"pending\":");
    if (a->pending >= 0) jstr(&b, a->cfg->jobs[a->pending].name); else jp(&b, "null");
    jp(&b, "}");
    emit(a, buf);
}

static void ev_session(sa_arbiter *a, sa_session *s, const char *state)
{
    char buf[256]; jb b = { buf, sizeof buf };
    jp(&b, "{\"ev\":\"session\",\"sid\":%d,\"state\":\"%s\",\"name\":", s->sid, state);
    jstr(&b, s->name);
    jp(&b, "}");
    emit(a, buf);
}

static void ev_exec(sa_arbiter *a)
{
    char buf[160];
    snprintf(buf, sizeof buf, "{\"ev\":\"exec\",\"seq\":%u,\"step\":%d,\"n\":%d}", a->exec_seq, a->exec_i, a->exec_n);
    emit(a, buf);
}

/* ---------- executor control ---------- */
static void exec_finish(sa_arbiter *a, const char *how)
{
    if (!a->executing) return;
    a->executing = 0;
    ev_exec(a);
    sa_session *s = sess_get(a, a->exec_sid);
    if (s && s->waiting && s->wait_seq == a->exec_seq) {
        char line[96];
        snprintf(line, sizeof line, "DONE %u %d %s", a->exec_seq, a->exec_i, how);
        s->waiting = 0;
        reply(a, s->sid, line);
    }
}

static void job_end(sa_arbiter *a, sa_jobstate st, const char *why)
{
    if (a->job.state == SA_JOB_NONE) return;
    if (a->job.state == st && a->job.why && !strcmp(a->job.why, why)) return;
    a->job.state = st;
    a->job.why = why;
    exec_finish(a, "STOPPED");
    ev_job(a);
}

/* ---------- init ---------- */
void sa_arb_init(sa_arbiter *a, const sa_config *cfg, uint32_t epoch, const double pose[SA_NJ])
{
    sa_emit_fn e = a->emit; void *ec = a->emit_ctx;
    sa_reply_fn r = a->reply; void *rc = a->reply_ctx;
    memset(a, 0, sizeof *a);
    a->emit = e; a->emit_ctx = ec; a->reply = r; a->reply_ctx = rc;
    a->cfg = cfg;
    a->epoch = epoch;
    a->next_job_id = 1;
    a->next_sid = 1;
    a->pending = -1;
    a->job.state = SA_JOB_NONE;
    a->job.bound_sid = -1;
    a->torque = 1;
    memcpy(a->cmd, pose, sizeof a->cmd);
    memcpy(a->present, pose, sizeof a->present);
}

void sa_arb_set_time(sa_arbiter *a, uint64_t now_ms) { a->now_ms = now_ms; }

/* ---------- sessions ---------- */
int sa_arb_session_open(sa_arbiter *a)
{
    for (int i = 0; i < SA_MAX_SESS; i++)
        if (!a->sess[i].used) {
            memset(&a->sess[i], 0, sizeof a->sess[i]);
            a->sess[i].used = 1;
            a->sess[i].sid = (int)a->next_sid++;
            strcpy(a->sess[i].name, "?");
            ev_session(a, &a->sess[i], "open");
            return a->sess[i].sid;
        }
    return -1;
}

/* The policy that held the job is gone (crash, restart, reconnect, re-HELLO).
 * Authority does not survive it: the job is suspended until the operator grants again. */
static void session_lost(sa_arbiter *a, int sid)
{
    if (a->executing && a->exec_sid == sid) exec_finish(a, "STOPPED");
    if (a->job.state == SA_JOB_ACTIVE && a->job.bound_sid == sid)
        job_end(a, SA_JOB_SUSPENDED_ST, "session-ended");
}

void sa_arb_session_close(sa_arbiter *a, int sid)
{
    sa_session *s = sess_get(a, sid);
    if (!s) return;
    session_lost(a, sid);
    ev_session(a, s, "closed");
    s->used = 0;
}

/* ---------- proposals ---------- */
static void ev_verdict(sa_arbiter *a, int sid, uint32_t seq, int ok, const sa_verdict *v)
{
    char buf[EVBUF]; jb b = { buf, sizeof buf };
    jp(&b, "{\"ev\":\"verdict\",\"t\":%llu,\"seq\":%u,\"sid\":%d,\"ok\":%s,\"code\":\"%s\",\"step\":%d,\"detail\":",
       (unsigned long long)a->now_ms, seq, sid, ok ? "true" : "false", sa_code_name[v->code], v->step);
    jstr(&b, v->detail);
    jp(&b, ",\"job\":");
    if (a->job.state != SA_JOB_NONE) jstr(&b, a->cfg->jobs[a->job.def].name); else jp(&b, "null");
    jp(&b, ",\"n\":%d,\"path\":[", v->n);
    for (int i = 0; i < v->n; i++)
        jp(&b, "%s[%.4f,%.4f,%.4f]", i ? "," : "", v->path[i].x, v->path[i].y, v->path[i].z);
    jp(&b, "],\"bad\":[");
    for (int i = 0; i < v->nbad; i++) jp(&b, "%s%d", i ? "," : "", v->bad[i]);
    jp(&b, "]}");
    emit(a, buf);
    /* flat form, as in docs/PROTOCOL.md: {"ev":"counts","proposed":..,"accepted":..,"refused":{..}} */
    char cb[512]; jb c = { cb, sizeof cb };
    jcounts(a, &c);
    b.p = buf; b.left = sizeof buf;
    jp(&b, "{\"ev\":\"counts\",%s", cb + 1);
    emit(a, buf);
}

int sa_arb_propose(sa_arbiter *a, int sid, uint32_t seq, const sa_step *s, int n, sa_verdict *v)
{
    sa_code code = sa_validate_static(a->cfg, a->cmd, s, n, v);
    sa_code authority = SA_OK;
    char adetail[160] = "";

    if (a->job.state == SA_JOB_ACTIVE) {
        const sa_jobdef *d = &a->cfg->jobs[a->job.def];
        if (a->now_ms - a->job.t_grant_ms > (uint64_t)d->ttl_s * 1000) {
            job_end(a, SA_JOB_ENDED, "expired");
        } else if (a->job.chunks >= d->budget) {
            job_end(a, SA_JOB_ENDED, "budget");
        }
    }
    switch (a->job.state) {
    case SA_JOB_NONE:
        authority = SA_NO_JOB; snprintf(adetail, sizeof adetail, "no job authorised"); break;
    case SA_JOB_SUSPENDED_ST:
        authority = SA_JOB_SUSPENDED;
        snprintf(adetail, sizeof adetail, "job %u suspended (%s); operator must grant again", a->job.id, a->job.why);
        break;
    case SA_JOB_ENDED:
        if (!strcmp(a->job.why, "expired") || !strcmp(a->job.why, "budget")) {
            authority = SA_JOB_EXPIRED; snprintf(adetail, sizeof adetail, "job %u ended (%s)", a->job.id, a->job.why);
        } else {
            authority = SA_NO_JOB; snprintf(adetail, sizeof adetail, "job %u ended (%s)", a->job.id, a->job.why);
        }
        break;
    case SA_JOB_ACTIVE:
        if (a->job.bound_sid >= 0 && a->job.bound_sid != sid) {
            authority = SA_NO_JOB;
            snprintf(adetail, sizeof adetail, "job %u is bound to session %d", a->job.id, a->job.bound_sid);
        }
        break;
    }

    a->proposed++;
    if (authority != SA_OK) {
        v->code = authority; v->step = -1; v->nbad = 0;
        snprintf(v->detail, sizeof v->detail, "%s", adetail);
    } else if (code == SA_OK) {
        a->job.bound_sid = sid;   /* first proposal binds the job to this policy session */
        code = sa_validate_job(a->cfg, a->cfg->jobs[a->job.def].tray, s, n, v);
    }
    int ok = (v->code == SA_OK);
    if (ok) {
        a->accepted++;
        a->job.chunks++;
        if (a->executing) exec_finish(a, "PREEMPTED");
        memcpy(a->exec, s, (size_t)n * sizeof *s);
        a->exec_n = n; a->exec_i = 0; a->exec_seq = seq; a->exec_sid = sid; a->executing = 1;
    } else {
        a->refused[v->code]++;
    }
    ev_verdict(a, sid, seq, ok, v);
    if (ok) { ev_exec(a); if (a->job.chunks == 1 || a->job.chunks % 5 == 0) ev_job(a); }
    return ok;
}

/* ---------- policy line protocol ---------- */
static int parse_u32(const char *s, uint32_t *out)
{
    char *end;
    unsigned long v = strtoul(s, &end, 10);
    if (end == s || (*end && !isspace((unsigned char)*end)) || v > 0xffffffffUL) return -1;
    *out = (uint32_t)v;
    return 0;
}

void sa_arb_policy_line(sa_arbiter *a, int sid, const char *line)
{
    sa_session *s = sess_get(a, sid);
    char out[256];
    if (!s) return;
    while (*line == ' ' || *line == '\t') line++;

    if (s->in_chunk) {
        if (!strncmp(line, "END", 3) && (line[3] == '\0' || isspace((unsigned char)line[3]))) {
            s->in_chunk = 0;
            sa_verdict v;
            if (s->bad_format || s->got != s->n) {
                memset(&v, 0, sizeof v);
                v.code = SA_BAD_FORMAT; v.step = s->got < s->n ? s->got : -1;
                snprintf(v.detail, sizeof v.detail, s->bad_format ? "unparsable step line" : "got %d of %d steps", s->got, s->n);
                a->proposed++;
                a->refused[SA_BAD_FORMAT]++;
                ev_verdict(a, sid, s->seq, 0, &v);
            } else {
                sa_arb_propose(a, sid, s->seq, s->steps, s->n, &v);
            }
            if (v.code == SA_OK) {
                snprintf(out, sizeof out, "VERDICT %u ACCEPT job=%u:%s n=%d", s->seq, a->job.id,
                         a->cfg->jobs[a->job.def].name, s->n);
            } else {
                char step[16];
                if (v.step >= 0) snprintf(step, sizeof step, "%d", v.step); else strcpy(step, "-");
                snprintf(out, sizeof out, "VERDICT %u REFUSE %s step=%s %s", s->seq, sa_code_name[v.code], step, v.detail);
            }
            reply(a, sid, out);
            return;
        }
        if (s->got >= s->n) { s->bad_format = 1; s->got++; return; }
        double q[SA_NJ];
        const char *p = line;
        int ok = 1;
        for (int j = 0; j < SA_NJ && ok; j++) {
            char *end;
            q[j] = strtod(p, &end);
            if (end == p) ok = 0;
            p = end;
        }
        while (*p && isspace((unsigned char)*p)) p++;
        if (!ok || *p) { s->bad_format = 1; s->got++; return; }
        memcpy(s->steps[s->got].q, q, sizeof q);
        s->got++;
        return;
    }

    if (!strncmp(line, "HELLO", 5)) {
        const char *name = line + 5;
        while (*name == ' ') name++;
        if (strcmp(s->name, "?") != 0) {
            /* a second HELLO on the same session is a policy restart */
            session_lost(a, sid);
        }
        snprintf(s->name, sizeof s->name, "%s", *name ? name : "policy");
        ev_session(a, s, "hello");
        snprintf(out, sizeof out, "OK HELLO session=%d epoch=%u", sid, a->epoch);
        reply(a, sid, out);
    } else if (!strncmp(line, "STATE?", 6)) {
        const double *q = a->present;
        snprintf(out, sizeof out, "STATE %llu %.3f %.3f %.3f %.3f %.3f %.3f job=%s",
                 (unsigned long long)a->now_ms, q[0], q[1], q[2], q[3], q[4], q[5],
                 a->job.state == SA_JOB_ACTIVE ? a->cfg->jobs[a->job.def].name : "-");
        reply(a, sid, out);
    } else if (!strncmp(line, "CHUNK ", 6)) {
        uint32_t seq, n;
        const char *p = line + 6;
        char *sp = strchr(p, ' ');
        if (!sp || parse_u32(p, &seq) || parse_u32(sp + 1, &n)) {
            reply(a, sid, "ERR CHUNK <seq> <n>");
            return;
        }
        s->in_chunk = 1; s->seq = seq; s->got = 0; s->bad_format = 0;
        if (n < 1 || n > SA_MAX_CHUNK) { s->n = 0; s->bad_format = 1; }
        else s->n = (int)n;
    } else if (!strncmp(line, "WAIT ", 5)) {
        uint32_t seq;
        if (parse_u32(line + 5, &seq)) { reply(a, sid, "ERR WAIT <seq>"); return; }
        if (a->executing && a->exec_sid == sid && a->exec_seq == seq) {
            s->waiting = 1; s->wait_seq = seq;
        } else {
            snprintf(out, sizeof out, "DONE %u 0 NOT_EXECUTING", seq);
            reply(a, sid, out);
        }
    } else if (*line == '\0') {
        /* ignore blank lines */
    } else {
        reply(a, sid, "ERR unknown command");
    }
}

/* ---------- operator and UI commands ---------- */
static void grant(sa_arbiter *a, int def, char *out, size_t outlen)
{
    if (a->executing) exec_finish(a, "STOPPED");
    a->job.id = a->next_job_id++;
    a->job.def = def;
    a->job.state = SA_JOB_ACTIVE;
    a->job.why = "granted";
    a->job.chunks = 0;
    a->job.t_grant_ms = a->now_ms;
    a->job.bound_sid = -1;
    a->pending = -1;
    ev_request(a);
    ev_job(a);
    const sa_jobdef *d = &a->cfg->jobs[def];
    snprintf(out, outlen, "OK JOB %u %s tray=%s budget=%d ttl=%d", a->job.id, d->name,
             a->cfg->trays[d->tray].name, d->budget, d->ttl_s);
}

static const char *arg1(const char *line, const char *cmd)
{
    size_t n = strlen(cmd);
    if (strncmp(line, cmd, n)) return NULL;
    if (line[n] == '\0') return "";
    if (!isspace((unsigned char)line[n])) return NULL;
    line += n;
    while (*line && isspace((unsigned char)*line)) line++;
    return line;
}

static void trim_copy(char *dst, size_t len, const char *src)
{
    while (*src && isspace((unsigned char)*src)) src++;
    snprintf(dst, len, "%s", src);
    size_t n = strlen(dst);
    while (n && isspace((unsigned char)dst[n - 1])) dst[--n] = '\0';
}

void sa_arb_admin_line(sa_arbiter *a, const char *raw, char *out, size_t outlen)
{
    char line[128];
    const char *arg;
    trim_copy(line, sizeof line, raw);
    if ((arg = arg1(line, "GRANT"))) {
        int def = sa_config_find_job(a->cfg, arg);
        if (def < 0) snprintf(out, outlen, "ERR unknown job '%s'", arg);
        else grant(a, def, out, outlen);
    } else if (arg1(line, "CONFIRM")) {
        if (a->pending < 0) snprintf(out, outlen, "ERR nothing pending");
        else grant(a, a->pending, out, outlen);
    } else if (arg1(line, "REVOKE")) {
        if (a->job.state == SA_JOB_NONE) snprintf(out, outlen, "OK no job");
        else { job_end(a, SA_JOB_ENDED, "revoked"); snprintf(out, outlen, "OK REVOKED %u", a->job.id); }
    } else if (arg1(line, "ESTOP")) {
        exec_finish(a, "STOPPED");
        a->pending = -1;
        ev_request(a);
        if (a->job.state != SA_JOB_NONE) job_end(a, SA_JOB_ENDED, "estop");
        snprintf(out, outlen, "OK ESTOP");
    } else if (arg1(line, "STATUS")) {
        snprintf(out, outlen, "OK epoch=%u job=%s%s%s state=%s pending=%s proposed=%u accepted=%u executing=%d",
                 a->epoch,
                 a->job.state == SA_JOB_NONE ? "-" : a->cfg->jobs[a->job.def].name,
                 a->job.state == SA_JOB_NONE ? "" : ":", a->job.state == SA_JOB_NONE ? "" : (a->job.why ? a->job.why : ""),
                 sa_jobstate_name(a->job.state),
                 a->pending >= 0 ? a->cfg->jobs[a->pending].name : "-",
                 a->proposed, a->accepted, a->executing);
    } else {
        snprintf(out, outlen, "ERR commands: GRANT <job> | CONFIRM | REVOKE | ESTOP | STATUS");
    }
}

void sa_arb_request_line(sa_arbiter *a, const char *raw, char *out, size_t outlen)
{
    char line[128];
    const char *arg;
    trim_copy(line, sizeof line, raw);
    if ((arg = arg1(line, "REQUEST"))) {
        int def = sa_config_find_job(a->cfg, arg);
        if (def < 0) { snprintf(out, outlen, "ERR unknown job '%s'", arg); return; }
        a->pending = def;
        ev_request(a);
        snprintf(out, outlen, "OK PENDING %s (operator must confirm)", a->cfg->jobs[def].name);
    } else if (arg1(line, "CANCEL")) {
        a->pending = -1;
        ev_request(a);
        snprintf(out, outlen, "OK CANCELLED");
    } else {
        snprintf(out, outlen, "ERR commands: REQUEST <job> | CANCEL");
    }
}

/* ---------- executor ---------- */
int sa_arb_exec_peek(sa_arbiter *a, double goal[SA_NJ])
{
    if (!a->executing) return 0;
    if (a->job.state != SA_JOB_ACTIVE) { exec_finish(a, "STOPPED"); return 0; }
    memcpy(goal, a->exec[a->exec_i].q, sizeof(double) * SA_NJ);
    return 1;
}

void sa_arb_exec_commit(sa_arbiter *a)
{
    if (!a->executing) return;
    memcpy(a->cmd, a->exec[a->exec_i].q, sizeof a->cmd);
    a->exec_i++;
    if (a->exec_i >= a->exec_n) exec_finish(a, "EXECUTED");
    else if (a->exec_i % 10 == 0) ev_exec(a);
}

int sa_arb_exec_next(sa_arbiter *a, double goal[SA_NJ])
{
    if (!sa_arb_exec_peek(a, goal)) return 0;
    sa_arb_exec_commit(a);
    return 1;
}

void sa_arb_set_present(sa_arbiter *a, const double q[SA_NJ])
{
    memcpy(a->present, q, sizeof a->present);
}

void sa_arb_bus_fault(sa_arbiter *a, const double present[SA_NJ], const char *why)
{
    exec_finish(a, "STOPPED");
    memcpy(a->present, present, sizeof a->present);
    memcpy(a->cmd, present, sizeof a->cmd);
    char buf[256]; jb b = { buf, sizeof buf };
    jp(&b, "{\"ev\":\"bus\",\"state\":\"recovered\",\"why\":");
    jstr(&b, why ? why : "");
    jp(&b, "}");
    emit(a, buf);
}

void sa_arb_tick(sa_arbiter *a)
{
    if (a->job.state == SA_JOB_ACTIVE) {
        const sa_jobdef *d = &a->cfg->jobs[a->job.def];
        if (a->now_ms - a->job.t_grant_ms > (uint64_t)d->ttl_s * 1000) job_end(a, SA_JOB_ENDED, "expired");
    }
    char buf[256]; jb b = { buf, sizeof buf };
    jp(&b, "{\"ev\":\"state\",\"t\":%llu,\"q\":", (unsigned long long)a->now_ms);
    jq(&b, a->present);
    jp(&b, ",\"tcp\":");
    jtcp(&b, a->present);
    jp(&b, "}");
    emit(a, buf);
}

void sa_arb_hello(sa_arbiter *a, char *out, size_t outlen)
{
    const sa_config *c = a->cfg;
    jb b = { out, outlen };
    jp(&b, "{\"ev\":\"hello\",\"epoch\":%u,\"t\":%llu,\"cell\":", a->epoch, (unsigned long long)a->now_ms);
    jbox(&b, &c->cell);
    jp(&b, ",\"pick\":");
    jbox(&b, &c->pick);
    jp(&b, ",\"tray_margin\":%.3f,\"trays\":{", c->tray_margin);
    for (int t = 0; t < c->ntrays; t++) {
        jp(&b, "%s", t ? "," : "");
        jstr(&b, c->trays[t].name);
        jp(&b, ":");
        jbox(&b, &c->trays[t].box);
    }
    jp(&b, "},\"keepout_z\":[%.3f,%.3f,%.3f,%.3f,%.3f],\"jobs\":[",
       c->keepout_z[0], c->keepout_z[1], c->keepout_z[2], c->keepout_z[3], c->keepout_z[4]);
    for (int j = 0; j < c->njobs; j++) {
        jp(&b, "%s{\"name\":", j ? "," : "");
        jstr(&b, c->jobs[j].name);
        jp(&b, ",\"tray\":");
        jstr(&b, c->trays[c->jobs[j].tray].name);
        jp(&b, ",\"desc\":");
        jstr(&b, c->jobs[j].desc);
        jp(&b, "}");
    }
    jp(&b, "],\"job\":");
    jjob(a, &b);
    jp(&b, ",\"pending\":");
    if (a->pending >= 0) jstr(&b, c->jobs[a->pending].name); else jp(&b, "null");
    jp(&b, ",\"sessions\":[");
    int first = 1;
    for (int i = 0; i < SA_MAX_SESS; i++)
        if (a->sess[i].used) {
            jp(&b, "%s{\"sid\":%d,\"name\":", first ? "" : ",", a->sess[i].sid);
            jstr(&b, a->sess[i].name);
            jp(&b, "}");
            first = 0;
        }
    jp(&b, "],\"q\":");
    jq(&b, a->present);
    jp(&b, ",\"tcp\":");
    jtcp(&b, a->present);
    jp(&b, ",\"counts\":");
    jcounts(a, &b);
    jp(&b, "}");
}
