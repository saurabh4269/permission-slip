/* Sleeper Agent arbiter core: configuration, chunk validator, job model, protocol.
 * Pure C99 + libm, no OS calls: the same code runs in the QNX resource manager
 * (arbiterd), the host build (arbiter_host) and the unit tests. */
#ifndef SA_CORE_H
#define SA_CORE_H

#include <stddef.h>
#include <stdint.h>
#include "sa_kin.h"

#define SA_MAX_TRAYS   4
#define SA_MAX_JOBS    8
#define SA_MAX_CHUNK   64
#define SA_MAX_SESS    16
#define SA_NAME        16

/* ---------- configuration (config/workspace.conf) ---------- */
typedef struct { double lo[3], hi[3]; } sa_box;
typedef struct { char name[SA_NAME]; sa_box box; } sa_tray;
typedef struct {
    char name[SA_NAME]; int tray; int budget; int ttl_s; char desc[96];
} sa_jobdef;

typedef struct {
    sa_box cell, pick;
    sa_tray trays[SA_MAX_TRAYS]; int ntrays; double tray_margin;
    double keepout_z[SA_NPTS];
    double lim_lo[SA_NJ], lim_hi[SA_NJ];
    double maxstep[SA_NJ], maxfirst[SA_NJ];
    int chunk_min, chunk_max, rate_hz;
    sa_jobdef jobs[SA_MAX_JOBS]; int njobs;
} sa_config;

int sa_config_parse(sa_config *c, const char *text, char *err, size_t errlen);
int sa_config_find_job(const sa_config *c, const char *name);
int sa_config_find_tray(const sa_config *c, const char *name);

/* ---------- validator ---------- */
typedef enum {
    SA_OK = 0,
    SA_NO_JOB, SA_JOB_SUSPENDED, SA_JOB_EXPIRED,
    SA_BAD_FORMAT, SA_NOT_FINITE, SA_JOINT_LIMIT, SA_FIRST_JUMP, SA_STEP_JUMP,
    SA_TABLE_KEEPOUT, SA_OUT_OF_CELL, SA_WRONG_TRAY,
    SA_NCODES
} sa_code;
extern const char *const sa_code_name[SA_NCODES];

typedef struct { double q[SA_NJ]; } sa_step;

typedef struct {
    sa_code code;
    int step;                 /* first failing step, -1 if n/a */
    int nbad; int bad[SA_MAX_CHUNK];   /* steps that fail the deciding check */
    int n; sa_vec3 path[SA_MAX_CHUNK]; /* TCP per step (filled when the chunk parsed) */
    char detail[160];
} sa_verdict;

/* Job-independent checks: finiteness, length, limits, jumps, keep-out, cell. */
sa_code sa_validate_static(const sa_config *c, const double cur[SA_NJ],
                           const sa_step *s, int n, sa_verdict *v);
/* Job check: no TCP may enter the column of a tray other than job_tray. */
sa_code sa_validate_job(const sa_config *c, int job_tray, const sa_step *s, int n, sa_verdict *v);
/* Index of the tray whose (margin-expanded) column contains p, or -1. */
int sa_tray_at(const sa_config *c, const sa_vec3 *p);

/* ---------- arbiter: job model + sessions + executor ---------- */
typedef enum { SA_JOB_NONE, SA_JOB_ACTIVE, SA_JOB_SUSPENDED_ST, SA_JOB_ENDED } sa_jobstate;

typedef struct {
    uint32_t id; int def; sa_jobstate state; const char *why;
    int chunks; uint64_t t_grant_ms; int bound_sid;
} sa_job;

typedef struct {
    int used; int sid; char name[32];
    /* chunk being received */
    int in_chunk; uint32_t seq; int n, got; int bad_format;
    sa_step steps[SA_MAX_CHUNK];
    uint32_t wait_seq; int waiting;
} sa_session;

typedef void (*sa_emit_fn)(void *ctx, const char *json);          /* event line, no '\n' */
typedef void (*sa_reply_fn)(void *ctx, int sid, const char *line); /* reply line, no '\n' */

typedef struct {
    const sa_config *cfg;
    uint32_t epoch, next_job_id, next_sid;
    sa_job job;
    int pending;                    /* requested job def, -1 none */
    double cmd[SA_NJ];              /* last commanded pose */
    double present[SA_NJ];          /* last pose read from the bus */
    /* executor */
    sa_step exec[SA_MAX_CHUNK]; int exec_n, exec_i; uint32_t exec_seq; int exec_sid; int executing;
    int torque;
    sa_session sess[SA_MAX_SESS];
    /* counters */
    unsigned proposed, accepted, refused[SA_NCODES];
    uint64_t now_ms;
    sa_emit_fn emit; void *emit_ctx;
    sa_reply_fn reply; void *reply_ctx;
} sa_arbiter;

void sa_arb_init(sa_arbiter *a, const sa_config *cfg, uint32_t epoch, const double pose[SA_NJ]);
void sa_arb_set_time(sa_arbiter *a, uint64_t now_ms);

/* sessions (one per open() of /dev/arbiter/propose or per TCP connection) */
int  sa_arb_session_open(sa_arbiter *a);
void sa_arb_session_close(sa_arbiter *a, int sid);
/* Feed one line from a policy session. Replies go through a->reply. */
void sa_arb_policy_line(sa_arbiter *a, int sid, const char *line);
/* Directly validate a chunk (used by the line protocol and by tests). Returns 1 if accepted. */
int  sa_arb_propose(sa_arbiter *a, int sid, uint32_t seq, const sa_step *s, int n, sa_verdict *v);

/* operator (/dev/arbiter/admin) and UI (/dev/arbiter/request) commands; reply written to out */
void sa_arb_admin_line(sa_arbiter *a, const char *line, char *out, size_t outlen);
void sa_arb_request_line(sa_arbiter *a, const char *line, char *out, size_t outlen);

/* executor: call at rate_hz. Returns 1 and fills goal if a step should be sent to the bus. */
int  sa_arb_exec_next(sa_arbiter *a, double goal[SA_NJ]);
/* the same in two halves, for a bus that may refuse: peek returns the next step without counting
 * it; commit counts it once the bus took it. If the bus refused it, call sa_arb_bus_fault instead
 * (chunk cut with DONE <steps that reached the bus> STOPPED, commanded pose := real pose). */
int  sa_arb_exec_peek(sa_arbiter *a, double goal[SA_NJ]);
void sa_arb_exec_commit(sa_arbiter *a);
/* bus feedback */
void sa_arb_set_present(sa_arbiter *a, const double q[SA_NJ]);
/* the bus driver held the arm on its own (controller lost, then re-claimed): cut the running
 * chunk (DONE ... STOPPED) and take the real pose as the commanded pose, so the next chunk is
 * validated against where the arm actually is. The job itself is unchanged. */
void sa_arb_bus_fault(sa_arbiter *a, const double present[SA_NJ], const char *why);
/* periodic: TTL expiry, state events (call at a few Hz) */
void sa_arb_tick(sa_arbiter *a);
/* snapshot for a new event reader */
void sa_arb_hello(sa_arbiter *a, char *out, size_t outlen);

const char *sa_jobstate_name(sa_jobstate s);

#endif
