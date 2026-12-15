/* arbiterd: the Sleeper Agent arbiter as a QNX resource manager.
 *
 *   /dev/arbiter/propose  policy sessions: CHUNK/END, STATE?, WAIT (one session per open)
 *   /dev/arbiter/admin    operator: GRANT / CONFIRM / REVOKE / ESTOP / STATUS
 *   /dev/arbiter/request  UI: REQUEST <job> / CANCEL (cannot grant)
 *   /dev/arbiter/events   read-only JSON event stream (hello snapshot first)
 *
 * Each path has its own owner/group/mode, and, when a security policy is loaded,
 * a custom secpol permission (class "arbiter": propose admin request events).
 * arbiterd is the only process that opens the servo bus (sa_bus.h).
 * Single-threaded: one dispatch loop + a 30 Hz timer pulse for the executor. */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/neutrino.h>

struct sa_attr;
struct sa_ocb;
#define IOFUNC_ATTR_T   struct sa_attr
#define IOFUNC_OCB_T    struct sa_ocb
#define RESMGR_HANDLE_T struct sa_attr
#define RESMGR_OCB_T    struct sa_ocb
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <secpol/secpol.h>

#include "sa_core.h"
#include "sa_bus.h"
#include "sa_tick.h"

enum { K_PROPOSE, K_ADMIN, K_REQUEST, K_EVENTS, K_N };
static const char *const kind_path[K_N] = {
    "/dev/arbiter/propose", "/dev/arbiter/admin", "/dev/arbiter/request", "/dev/arbiter/events" };
static const char *const kind_perm[K_N] = { "propose", "admin", "request", "events" };

struct sa_attr { iofunc_attr_t hdr; int kind; };

struct sa_ocb {
    iofunc_ocb_t hdr;
    int kind, sid;
    char in[4096]; size_t inlen; int overlong;
    char *out; size_t cap, len;
    int rcvid; size_t want;
    unsigned dropped;
    iofunc_notify_t notify[3];
    struct sa_ocb *next;
};

static sa_config g_cfg;
static sa_arbiter g_arb;
static sa_bus *g_bus;
static struct sa_ocb *g_ocbs;
static struct sa_attr g_attr[K_N];
static int g_verbose;
static secpol_file_t *g_sp;
static secpol_permission_t *g_perm[K_N];
static unsigned g_ticks;

static void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void logf_(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "arbiterd: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* ---------- output queues ---------- */
static void flush(struct sa_ocb *o)
{
    if (o->len && o->rcvid != -1) {
        size_t n = o->len < o->want ? o->len : o->want;
        MsgReply(o->rcvid, (long)n, o->out, n);
        memmove(o->out, o->out + n, o->len - n);
        o->len -= n;
        o->rcvid = -1;
    }
    if (o->len) iofunc_notify_trigger(o->notify, (int)o->len, IOFUNC_NOTIFY_INPUT);
}

static void push_line(struct sa_ocb *o, const char *line)
{
    size_t n = strlen(line);
    if (o->len + n + 1 > o->cap) { o->dropped++; return; }
    memcpy(o->out + o->len, line, n);
    o->out[o->len + n] = '\n';
    o->len += n + 1;
    flush(o);
}

static void on_emit(void *ctx, const char *json)
{
    (void)ctx;
    for (struct sa_ocb *o = g_ocbs; o; o = o->next)
        if (o->kind == K_EVENTS) push_line(o, json);
    if (g_verbose > 1) logf_("event %s", json);
}

static void on_reply(void *ctx, int sid, const char *line)
{
    (void)ctx;
    for (struct sa_ocb *o = g_ocbs; o; o = o->next)
        if (o->kind == K_PROPOSE && o->sid == sid) { push_line(o, line); break; }
    if (g_verbose && !strncmp(line, "VERDICT", 7)) logf_("session %d: %s", sid, line);
}

/* ---------- ocb lifecycle ---------- */
static struct sa_ocb *ocb_calloc(resmgr_context_t *ctp, struct sa_attr *attr)
{
    (void)ctp;
    struct sa_ocb *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    o->kind = attr->kind;
    o->rcvid = -1;
    o->sid = -1;
    o->cap = o->kind == K_EVENTS ? 256 * 1024 : 16 * 1024;
    o->out = malloc(o->cap);
    if (!o->out) { free(o); return NULL; }
    IOFUNC_NOTIFY_INIT(o->notify);
    sa_arb_set_time(&g_arb, now_ms());
    if (o->kind == K_PROPOSE) {
        o->sid = sa_arb_session_open(&g_arb);
        if (o->sid < 0) { free(o->out); free(o); errno = EAGAIN; return NULL; }
    }
    o->next = g_ocbs;
    g_ocbs = o;
    if (o->kind == K_EVENTS) {
        static char hello[16384];
        sa_arb_hello(&g_arb, hello, sizeof hello);
        push_line(o, hello);
    }
    return o;
}

static void ocb_free(struct sa_ocb *o)
{
    for (struct sa_ocb **pp = &g_ocbs; *pp; pp = &(*pp)->next)
        if (*pp == o) { *pp = o->next; break; }
    if (o->kind == K_PROPOSE && o->sid >= 0) {
        sa_arb_set_time(&g_arb, now_ms());
        sa_arb_session_close(&g_arb, o->sid);
        if (g_verbose) logf_("session %d closed", o->sid);
    }
    free(o->out);
    free(o);
}

static iofunc_funcs_t g_ocb_funcs = { .nfuncs = _IOFUNC_NFUNCS, .ocb_calloc = ocb_calloc, .ocb_free = ocb_free };
static iofunc_mount_t g_mount = { .funcs = &g_ocb_funcs };

/* ---------- handlers ---------- */
static int h_open(resmgr_context_t *ctp, io_open_t *msg, struct sa_attr *attr, void *extra)
{
    if (g_sp) {
        /* mandatory per-path check on top of the POSIX mode bits */
        if (!g_perm[attr->kind] ||
            secpol_check_permission(&ctp->info, secpol_type_id(), g_perm[attr->kind]) != 0) {
            static int last_pid = -1; static int last_kind = -1;
            if (g_verbose && (ctp->info.pid != last_pid || attr->kind != last_kind))   /* once per pid+path */
                logf_("secpol: denied %s to pid %d", kind_path[attr->kind], ctp->info.pid);
            last_pid = ctp->info.pid; last_kind = attr->kind;
            return EPERM;
        }
    }
    return iofunc_open_default(ctp, msg, &attr->hdr, extra);
}

static int h_read(resmgr_context_t *ctp, io_read_t *msg, struct sa_ocb *o)
{
    int st = iofunc_read_verify(ctp, msg, &o->hdr, NULL);
    if (st != EOK) return st;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    size_t want = _IO_READ_GET_NBYTES(msg);
    if (want == 0) { _IO_SET_READ_NBYTES(ctp, 0); return EOK; }
    if (o->len == 0) {
        if (o->hdr.ioflag & O_NONBLOCK) return EAGAIN;
        if (o->rcvid != -1) return EBUSY;
        o->rcvid = ctp->rcvid;
        o->want = want;
        return _RESMGR_NOREPLY;
    }
    size_t n = o->len < want ? o->len : want;
    MsgReply(ctp->rcvid, (long)n, o->out, n);
    memmove(o->out, o->out + n, o->len - n);
    o->len -= n;
    return _RESMGR_NOREPLY;
}

static void handle_line(struct sa_ocb *o, const char *line)
{
    char out[512];
    sa_arb_set_time(&g_arb, now_ms());
    switch (o->kind) {
    case K_PROPOSE:
        sa_arb_policy_line(&g_arb, o->sid, line);
        break;
    case K_ADMIN:
        sa_arb_admin_line(&g_arb, line, out, sizeof out);
        logf_("admin: %s -> %s", line, out);
        push_line(o, out);
        break;
    case K_REQUEST:
        sa_arb_request_line(&g_arb, line, out, sizeof out);
        if (g_verbose) logf_("request: %s -> %s", line, out);
        push_line(o, out);
        break;
    }
}

static int h_write(resmgr_context_t *ctp, io_write_t *msg, struct sa_ocb *o)
{
    int st = iofunc_write_verify(ctp, msg, &o->hdr, NULL);
    if (st != EOK) return st;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    if (o->kind == K_EVENTS) return EBADF;
    size_t nbytes = _IO_WRITE_GET_NBYTES(msg), off = 0;
    char buf[1024];
    while (off < nbytes) {
        size_t chunk = nbytes - off < sizeof buf ? nbytes - off : sizeof buf;
        ssize_t got = resmgr_msgget(ctp, buf, chunk, sizeof(msg->i) + off);
        if (got <= 0) return errno ? errno : EIO;
        for (ssize_t i = 0; i < got; i++) {
            char ch = buf[i];
            if (ch == '\r') continue;
            if (ch == '\n') {
                o->in[o->inlen] = 0;
                if (o->overlong) handle_line(o, "\x01overlong");
                else handle_line(o, o->in);
                o->inlen = 0; o->overlong = 0;
            } else if (o->inlen < sizeof o->in - 1) {
                o->in[o->inlen++] = ch;
            } else {
                o->overlong = 1;
            }
        }
        off += (size_t)got;
    }
    _IO_SET_WRITE_NBYTES(ctp, nbytes);
    return EOK;
}

static int h_notify(resmgr_context_t *ctp, io_notify_t *msg, struct sa_ocb *o)
{
    int trig = _NOTIFY_COND_OUTPUT;
    if (o->len) trig |= _NOTIFY_COND_INPUT;
    return iofunc_notify(ctp, msg, o->notify, trig, NULL, NULL);
}

static int h_unblock(resmgr_context_t *ctp, io_pulse_t *msg, struct sa_ocb *o)
{
    if (o && o->rcvid == ctp->rcvid) {
        MsgError(o->rcvid, EINTR);
        o->rcvid = -1;
        return _RESMGR_NOREPLY;
    }
    return iofunc_unblock_default(ctp, msg, &o->hdr);
}

static int h_close_ocb(resmgr_context_t *ctp, void *reserved, struct sa_ocb *o)
{
    iofunc_notify_remove(ctp, o->notify);
    if (o->rcvid != -1) { MsgError(o->rcvid, EBADF); o->rcvid = -1; }
    return iofunc_close_ocb_default(ctp, reserved, &o->hdr);
}

/* ---------- 30 Hz executor tick ---------- */
static int on_tick(message_context_t *ctp, int code, unsigned flags, void *handle)
{
    (void)ctp; (void)code; (void)flags; (void)handle;
    sa_arb_set_time(&g_arb, now_ms());
    switch (sa_exec_tick(&g_arb, g_bus)) {   /* src/bus/tick.c; unit-tested against the stub bus */
    case SA_TICK_LOST:
        logf_("bus: driver held the arm; chunk cut, commanded pose resynced");
        break;
    case SA_TICK_REFUSED:
        logf_("bus: goal not sent (%s); chunk cut, commanded pose resynced", strerror(errno));
        break;
    }
    if (++g_ticks % (unsigned)(g_cfg.rate_hz / 5 > 0 ? g_cfg.rate_hz / 5 : 1) == 0) sa_arb_tick(&g_arb);
    return 0;
}

static uint32_t next_epoch(void)
{
    /* survives arbiterd restarts within one boot (RAM only), so restarts are visible */
    const char *path = "/dev/shmem/arbiterd.epoch";
    unsigned e = 0;
    FILE *f = fopen(path, "r");
    if (f) { if (fscanf(f, "%u", &e) != 1) e = 0; fclose(f); }
    e++;
    if ((f = fopen(path, "w"))) { fprintf(f, "%u\n", e); fclose(f); }
    return e;
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    static char buf[32768];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

static void usage(void)
{
    fprintf(stderr,
        "usage: arbiterd [-c workspace.conf] [-b stub|simlink:/dev/serN|sts3215:/dev/sts3215]\n"
        "                [-U uid:gid] [-g policy_gid:ui_gid:operator_gid] [-v]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    const char *conf = "/etc/sleeper/workspace.conf", *bus = "stub";
    int run_uid = -1, run_gid = -1;
    int gid_policy = 1001, gid_ui = 1002, gid_op = 1003;
    int c;
    while ((c = getopt(argc, argv, "c:b:U:g:v")) != -1) {
        switch (c) {
        case 'c': conf = optarg; break;
        case 'b': bus = optarg; break;
        case 'U': if (sscanf(optarg, "%d:%d", &run_uid, &run_gid) != 2) usage(); break;
        case 'g': if (sscanf(optarg, "%d:%d:%d", &gid_policy, &gid_ui, &gid_op) != 3) usage(); break;
        case 'v': g_verbose++; break;
        default: usage();
        }
    }
    char err[256];
    const char *text = slurp(conf);
    if (!text) { logf_("cannot read %s: %s", conf, strerror(errno)); return 1; }
    if (sa_config_parse(&g_cfg, text, err, sizeof err)) { logf_("%s: %s", conf, err); return 1; }

    if (!(g_bus = sa_bus_open(bus, err, sizeof err))) { logf_("bus: %s", err); return 1; }
    /* wait for the first present pose so FIRST_JUMP is measured against reality */
    double q[SA_NJ];
    int have = 0;
    for (int i = 0; i < 200 && !have; i++) {
        if (sa_bus_poll(g_bus, q)) have = 1;
        else usleep(50000);
    }
    if (!have) { logf_("bus %s: no present pose after 10 s", bus); return 1; }
    /* torque on, then hold the present pose: the arm keeps still until an accepted chunk moves it.
     * (Order matters: /dev/sts3215 refuses goals while torque is off, lerobot #3585.) */
    if (sa_bus_torque(g_bus, 1) || sa_bus_goal(g_bus, q)) { logf_("bus %s: cannot enable torque", bus); return 1; }

    g_arb.emit = on_emit;
    g_arb.reply = on_reply;
    sa_arb_init(&g_arb, &g_cfg, next_epoch(), q);
    sa_arb_set_time(&g_arb, now_ms());

    /* security policy: optional, but when present every path is checked */
    g_sp = secpol_open(NULL, 0);
    if (g_sp) {
        for (int k = 0; k < K_N; k++) {
            g_perm[k] = secpol_get_permission(g_sp, "arbiter", kind_perm[k], 0);
            if (!g_perm[k]) logf_("secpol: no permission arbiter:%s in policy, path closed", kind_perm[k]);
        }
        logf_("secpol: policy loaded, per-path permissions enforced");
    } else {
        logf_("secpol: no policy loaded, POSIX permissions only");
    }

    dispatch_t *dpp = dispatch_create();
    if (!dpp) { logf_("dispatch_create: %s", strerror(errno)); return 1; }
    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof rattr);
    rattr.nparts_max = 1;
    rattr.msg_max_size = 2048;
    static resmgr_connect_funcs_t cfuncs;
    static resmgr_io_funcs_t iofuncs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cfuncs, _RESMGR_IO_NFUNCS, &iofuncs);
    cfuncs.open = h_open;
    iofuncs.read = h_read;
    iofuncs.write = h_write;
    iofuncs.notify = h_notify;
    iofuncs.unblock = h_unblock;
    iofuncs.close_ocb = h_close_ocb;

    uid_t owner = run_uid >= 0 ? (uid_t)run_uid : 0;
    const struct { mode_t mode; gid_t gid; } perms[K_N] = {
        { 0660, (gid_t)gid_policy },   /* propose: policy group */
        { 0660, (gid_t)gid_op },       /* admin: operator group only */
        { 0660, (gid_t)gid_ui },       /* request: UI group */
        { 0444, (gid_t)gid_ui },       /* events: read-only */
    };
    for (int k = 0; k < K_N; k++) {
        iofunc_attr_init(&g_attr[k].hdr, S_IFCHR | perms[k].mode, NULL, NULL);
        g_attr[k].hdr.uid = owner;
        g_attr[k].hdr.gid = perms[k].gid;
        g_attr[k].hdr.mount = &g_mount;
        g_attr[k].kind = k;
        if (resmgr_attach(dpp, &rattr, kind_path[k], _FTYPE_ANY, 0, &cfuncs, &iofuncs, &g_attr[k]) == -1) {
            logf_("resmgr_attach %s: %s", kind_path[k], strerror(errno));
            return 1;
        }
    }

    int code = pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, on_tick, NULL);
    int coid = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (code < 0 || coid < 0) { logf_("pulse setup: %s", strerror(errno)); return 1; }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, code, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) { logf_("timer_create: %s", strerror(errno)); return 1; }
    struct itimerspec its = { { 0, 1000000000L / g_cfg.rate_hz }, { 0, 1000000000L / g_cfg.rate_hz } };
    timer_settime(tid, 0, &its, NULL);

    if (run_gid >= 0) {
        if (setgroups(0, NULL) == -1 || setgid((gid_t)run_gid) == -1) { logf_("setgid: %s", strerror(errno)); return 1; }
    }
    if (run_uid >= 0 && setuid((uid_t)run_uid) == -1) { logf_("setuid: %s", strerror(errno)); return 1; }

    logf_("up: epoch=%u bus=%s jobs=%d uid=%d chunk=%d..%d @%dHz", g_arb.epoch, sa_bus_name(g_bus),
          g_cfg.njobs, (int)getuid(), g_cfg.chunk_min, g_cfg.chunk_max, g_cfg.rate_hz);

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    for (;;) {
        dispatch_context_t *n = dispatch_block(ctp);
        if (!n) {
            if (errno == EINTR) continue;
            logf_("dispatch_block: %s", strerror(errno));
            return 1;
        }
        ctp = n;
        dispatch_handler(ctp);
    }
}
