#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include "sa_bus.h"
#ifdef __QNX__
#include "sts3215.h"
#endif

enum { BUS_STUB, BUS_SIMLINK, BUS_STS3215 };

struct sa_bus {
    int kind; int fd;
    char name[96];
    double q[SA_NJ]; int fresh;
    char in[512]; size_t inlen;
    int lost;                  /* driver took control away and we re-claimed (sa_bus_lost) */
    int refuse_n, refuse_errno, goals_taken;   /* stub only: test fault injection */
#ifdef __QNX__
    struct sts_state st;       /* last driver snapshot: calibrated min/max per joint */
    double sign[SA_NJ];        /* URDF-vs-LeRobot direction per arm joint (+1/-1) */
    uint32_t last_seq;
#endif
};

static int open_serial(const char *path)
{
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return -1;
    struct termios t;
    if (tcgetattr(fd, &t) == 0) {
        cfmakeraw(&t);
        cfsetispeed(&t, B115200); cfsetospeed(&t, B115200);
        tcsetattr(fd, TCSANOW, &t);
    }
    return fd;
}

sa_bus *sa_bus_open(const char *spec, char *err, int errlen)
{
    sa_bus *b = calloc(1, sizeof *b);
    if (!b) { snprintf(err, errlen, "oom"); return NULL; }
    b->fd = -1;
    snprintf(b->name, sizeof b->name, "%s", spec);
    if (!strcmp(spec, "stub")) {
        b->kind = BUS_STUB;
        double home[SA_NJ] = { 0, -20, 20, 60, 0, 50 };
        memcpy(b->q, home, sizeof home);
        b->fresh = 1;
        return b;
    }
    if (!strncmp(spec, "simlink:", 8)) {
        b->kind = BUS_SIMLINK;
        if ((b->fd = open_serial(spec + 8)) < 0) {
            snprintf(err, errlen, "open %s: %s", spec + 8, strerror(errno));
            free(b);
            return NULL;
        }
        return b;
    }
    if (!strncmp(spec, "sts3215:", 8)) {
#ifdef __QNX__
        /* sts3215:<path>[:signs=s0,s1,s2,s3,s4] ; path is ignored by the client lib (STS_PATH_ARM) */
        b->kind = BUS_STS3215;
        for (int j = 0; j < SA_NJ; j++) b->sign[j] = 1;
        const char *sg = strstr(spec, ":signs=");
        if (sg) sscanf(sg + 7, "%lf,%lf,%lf,%lf,%lf", &b->sign[0], &b->sign[1], &b->sign[2], &b->sign[3], &b->sign[4]);
        if ((b->fd = sts_open()) < 0) { snprintf(err, errlen, "open %s: %s", STS_PATH_ARM, strerror(errno)); free(b); return NULL; }
        /* arbiterd is the single controller; if it dies the driver HOLDs the arm (goal := present) */
        if (sts_claim(b->fd, 500, STS_LOSS_HOLD) || sts_get_state(b->fd, &b->st)) {
            snprintf(err, errlen, "sts3215 claim: %s", strerror(errno)); sts_close(b->fd); free(b); return NULL;
        }
        if (!(b->st.bus_flags & STS_BUS_READY)) { snprintf(err, errlen, "sts3215 not ready"); sts_close(b->fd); free(b); return NULL; }
        b->last_seq = b->st.seq - 1;
        return b;
#else
        snprintf(err, errlen, "sts3215 backend is QNX-only");
        free(b);
        return NULL;
#endif
    }
    snprintf(err, errlen, "unknown bus spec '%s'", spec);
    free(b);
    return NULL;
}

static int write_all(int fd, const char *s, size_t n)
{
    while (n) {
        ssize_t w = write(fd, s, n);
        if (w < 0) { if (errno == EINTR) continue; if (errno == EAGAIN) { usleep(200); continue; } return -1; }
        s += w; n -= (size_t)w;
    }
    return 0;
}

#ifdef __QNX__
static void sts_log_refusal(sa_bus *b, const char *what)
{
    struct sts_refusal r;
    if (sts_last_refusal(b->fd, &r) == 0)
        fprintf(stderr, "arbiterd: bus %s refused by /dev/sts3215: %s %s\n", what, sts_reason_name(r.reason), r.text);
}
#endif

int sa_bus_goal(sa_bus *b, const double q[SA_NJ])
{
    if (b->kind == BUS_STUB) {
        if (b->refuse_n > 0) { b->refuse_n--; errno = b->refuse_errno; return -1; }
        memcpy(b->q, q, sizeof b->q); b->fresh = 1; b->goals_taken++; return 0;
    }
#ifdef __QNX__
    if (b->kind == BUS_STS3215) {
        struct sts_goals g = { .mask = (1u << STS_NJOINTS) - 1 };
        for (int j = 0; j < SA_NJ; j++) {
            const struct sts_joint_state *js = &b->st.j[j];
            if (j == SA_GRIP) g.goal[j] = js->min + (int32_t)((js->max - js->min) * q[j] / 100.0 + 0.5);
            else g.goal[j] = sts_deg_to_ticks(b->sign[j] * q[j], js->min, js->max);
        }
        if (sts_goals(b->fd, &g)) { int e = errno; sts_log_refusal(b, "goal"); errno = e; return -1; }
        return 0;
    }
#endif
    char line[160];
    int n = snprintf(line, sizeof line, "G %.3f %.3f %.3f %.3f %.3f %.3f\n", q[0], q[1], q[2], q[3], q[4], q[5]);
    return write_all(b->fd, line, (size_t)n);
}

int sa_bus_torque(sa_bus *b, int on)
{
    if (b->kind == BUS_STUB) return 0;
#ifdef __QNX__
    if (b->kind == BUS_STS3215) {
        if (sts_torque(b->fd, (1u << STS_NJOINTS) - 1, on)) { int e = errno; sts_log_refusal(b, "torque"); errno = e; return -1; }
        return 0;
    }
#endif
    return write_all(b->fd, on ? "T 1\n" : "T 0\n", 4);
}

int sa_bus_poll(sa_bus *b, double q[SA_NJ])
{
    if (b->kind == BUS_STUB) {
        if (!b->fresh) return 0;
        b->fresh = 0;
        memcpy(q, b->q, sizeof b->q);
        return 1;
    }
#ifdef __QNX__
    if (b->kind == BUS_STS3215) {
        /* keep the claim alive while no chunk is executing; if the driver already dropped us
         * (missed heartbeat -> it HOLDs the arm), claim again and resync to the real pose */
        if (sts_heartbeat(b->fd) && (errno == ETIMEDOUT || errno == EBUSY || errno == EPERM)) {
            sts_log_refusal(b, "heartbeat");
            if (sts_claim(b->fd, 500, STS_LOSS_HOLD) == 0 && sts_torque(b->fd, (1u << STS_NJOINTS) - 1, 1) == 0) {
                b->lost = 1;
                b->last_seq = b->st.seq - 1;   /* force a fresh pose below */
                fprintf(stderr, "arbiterd: bus control re-claimed after driver HOLD\n");
            }
        }
        if (sts_get_state(b->fd, &b->st) || b->st.seq == b->last_seq) return 0;
        b->last_seq = b->st.seq;
        for (int j = 0; j < SA_NJ; j++) {
            const struct sts_joint_state *js = &b->st.j[j];
            if (j == SA_GRIP) q[j] = js->max > js->min ? 100.0 * (js->present - js->min) / (js->max - js->min) : 0;
            else q[j] = b->sign[j] * sts_ticks_to_deg(js->present, js->min, js->max);
        }
        return 1;
    }
#endif
    int got = 0;
    for (;;) {
        ssize_t r = read(b->fd, b->in + b->inlen, sizeof b->in - 1 - b->inlen);
        if (r <= 0) break;
        b->inlen += (size_t)r;
        b->in[b->inlen] = 0;
        char *nl;
        while ((nl = memchr(b->in, '\n', b->inlen))) {
            *nl = 0;
            double v[SA_NJ];
            if (b->in[0] == 'P' &&
                sscanf(b->in + 1, "%lf %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
                memcpy(b->q, v, sizeof v);
                got = 1;
            }
            size_t used = (size_t)(nl - b->in) + 1;
            memmove(b->in, nl + 1, b->inlen - used);
            b->inlen -= used;
        }
        if (b->inlen >= sizeof b->in - 1) b->inlen = 0;   /* garbage without newline: drop */
    }
    if (got) memcpy(q, b->q, sizeof b->q);
    return got;
}

int sa_bus_lost(sa_bus *b)
{
    if (b->lost) { b->lost = 0; return 1; }
    return 0;
}

void sa_bus_stub_inject(sa_bus *b, int refuse_goals, int err, const double *held)
{
    if (b->kind != BUS_STUB) return;
    b->refuse_n = refuse_goals;
    b->refuse_errno = err;
    if (held) { memcpy(b->q, held, sizeof b->q); b->fresh = 1; b->lost = 1; }
}

int sa_bus_stub_goals(sa_bus *b) { return b->goals_taken; }

const char *sa_bus_name(sa_bus *b) { return b->name; }

void sa_bus_close(sa_bus *b)
{
    if (!b) return;
#ifdef __QNX__
    if (b->kind == BUS_STS3215 && b->fd >= 0) { sts_release(b->fd); sts_close(b->fd); free(b); return; }
#endif
    if (b->fd >= 0) close(b->fd);
    free(b);
}
