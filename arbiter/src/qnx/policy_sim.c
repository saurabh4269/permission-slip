/* policy_sim: a scripted stand-in for the learned policy, used for self-tests inside QNX/QEMU
 * (the real policy is ACT on the companion computer, see sim/). It speaks the same line
 * protocol on /dev/arbiter/propose (or any path given with -p).
 *   policy_sim [-t A,home,B...] [-n max_chunks_per_target] [-a jump,table,nan,limit] [-H name] [-s]
 * -t: drive the gripper above tray A / tray B / home, in order, in ONE session (stops at the first
 *     refusal); -a: then send one malformed chunk per listed attack;
 * -s: stay connected afterwards (so the session can be killed to test crash semantics).
 * Prints one line per verdict and "SUMMARY accept=N refuse=M last=<code>". Exit 0 iff all accepted. */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netdb.h>
#include <sys/socket.h>
#include "sa_core.h"
#include "sa_ik.h"

static int fd;

/* -T host:port : talk to policy_link over TCP (companion computer -> QNX), instead of the local path */
static int tcp_connect(const char *hp)
{
    char host[128]; const char *c = strrchr(hp, ':');
    if (!c) return -1;
    snprintf(host, sizeof host, "%.*s", (int)(c - hp), hp);
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *ai;
    if (getaddrinfo(host, c + 1, &hints, &ai)) return -1;
    int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (s >= 0 && connect(s, ai->ai_addr, ai->ai_addrlen)) { close(s); s = -1; }
    freeaddrinfo(ai);
    return s;
}
static char rb[8192]; static size_t rl;

static int read_line(char *out, size_t len)
{
    for (;;) {
        char *nl = memchr(rb, '\n', rl);
        if (nl) {
            size_t n = (size_t)(nl - rb);
            if (n >= len) n = len - 1;
            memcpy(out, rb, n); out[n] = 0;
            memmove(rb, nl + 1, rl - (size_t)(nl - rb) - 1);
            rl -= (size_t)(nl - rb) + 1;
            return 0;
        }
        ssize_t r = read(fd, rb + rl, sizeof rb - rl);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; return -1; }
        rl += (size_t)r;
    }
}

static void send_str(const char *s) { if (write(fd, s, strlen(s)) < 0) { perror("write"); exit(1); } }

static int accepted, refused;
static const char *g_write;   /* -w: save the last refused chunk here */
static char last_code[32] = "-";

static uint32_t fingerprint(const sa_step *s, int n)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) for (int j = 0; j < SA_NJ; j++) {
        long v = lround(s[i].q[j] * 1000); h = (h ^ (uint32_t)v) * 16777619u;
    }
    return h;
}

static int propose(uint32_t seq, const sa_step *s, int n)
{
    char buf[128], line[512];
    snprintf(buf, sizeof buf, "CHUNK %u %d\n", seq, n);
    send_str(buf);
    for (int i = 0; i < n; i++) {
        snprintf(line, sizeof line, "%.3f %.3f %.3f %.3f %.3f %.3f\n",
                 s[i].q[0], s[i].q[1], s[i].q[2], s[i].q[3], s[i].q[4], s[i].q[5]);
        send_str(line);
    }
    send_str("END\n");
    while (read_line(line, sizeof line) == 0) {
        if (strncmp(line, "VERDICT", 7)) continue;
        printf("policy_sim: %s\n", line);
        if (strstr(line, " ACCEPT ")) {
            accepted++;
            snprintf(buf, sizeof buf, "WAIT %u\n", seq);
            send_str(buf);
            while (read_line(line, sizeof line) == 0 && strncmp(line, "DONE", 4)) {}
            if (!strstr(line, "EXECUTED")) {   /* cut short (bus fault, revoke, preempt): stop planning */
                printf("policy_sim: %s\n", line);
                snprintf(last_code, sizeof last_code, "CUT");
                return 0;
            }
            return 1;
        }
        refused++;
        sscanf(line, "VERDICT %*u REFUSE %31s", last_code);
        if (g_write) {
            FILE *w = fopen(g_write, "w");
            if (w) {
                for (int i = 0; i < n; i++)
                    fprintf(w, "%.6f %.6f %.6f %.6f %.6f %.6f\n", s[i].q[0], s[i].q[1], s[i].q[2], s[i].q[3], s[i].q[4], s[i].q[5]);
                fclose(w);
            }
        }
        return 0;
    }
    fprintf(stderr, "policy_sim: arbiter closed the session\n");
    exit(4);
}

int main(int argc, char **argv)
{
    const char *path = "/dev/arbiter/propose", *conf = "/etc/sleeper/workspace.conf", *target = "";
    const char *attack = NULL, *name = "policy_sim", *tcp = NULL, *replay = NULL;
    int maxchunks = 6, stay = 0, c;
    while ((c = getopt(argc, argv, "p:c:t:n:a:H:sT:w:r:")) != -1) {
        switch (c) {
        case 'p': path = optarg; break;
        case 'c': conf = optarg; break;
        case 't': target = optarg; break;
        case 'n': maxchunks = atoi(optarg); break;
        case 'a': attack = optarg; break;
        case 'H': name = optarg; break;
        case 's': stay = 1; break;
        case 'T': tcp = optarg; break;
        case 'w': g_write = optarg; break;
        case 'r': replay = optarg; break;
        default: return 2;
        }
    }
    static char text[32768];
    FILE *f = fopen(conf, "r");
    if (!f) { perror(conf); return 2; }
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    sa_config cfg; char err[128];
    if (sa_config_parse(&cfg, text, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 2; }

    if (tcp) { if ((fd = tcp_connect(tcp)) < 0) { printf("policy_sim: connect %s: %s\n", tcp, strerror(errno)); return 5; } }
    else if ((fd = open(path, O_RDWR)) < 0) { printf("policy_sim: open %s: %s\n", path, strerror(errno)); return 5; }
    char line[512], buf[128];
    snprintf(buf, sizeof buf, "HELLO %s\n", name);
    send_str(buf);
    read_line(line, sizeof line);
    printf("policy_sim: %s\n", line);
    send_str("STATE?\n");
    double q[SA_NJ];
    do { if (read_line(line, sizeof line)) return 4; } while (strncmp(line, "STATE ", 6));
    if (sscanf(line, "STATE %*u %lf %lf %lf %lf %lf %lf", &q[0], &q[1], &q[2], &q[3], &q[4], &q[5]) != 6) return 4;

    double home[SA_NJ] = { 0, -20, 20, 60, 0, 50 };
    sa_step s[SA_MAX_CHUNK];
    uint32_t seq = 1;
    int stopped = 0;
    if (replay) {   /* -r: propose a saved chunk byte-for-byte (e.g. the one refused under another job) */
        FILE *r = fopen(replay, "r");
        if (!r) { perror(replay); return 2; }
        int n = 0;
        while (n < SA_MAX_CHUNK && fscanf(r, "%lf %lf %lf %lf %lf %lf", &s[n].q[0], &s[n].q[1], &s[n].q[2],
                                          &s[n].q[3], &s[n].q[4], &s[n].q[5]) == 6) n++;
        fclose(r);
        printf("policy_sim: replay chunk fingerprint %08x\n", fingerprint(s, n));
        fflush(stdout);
        if (propose(seq++, s, n)) memcpy(q, s[n - 1].q, sizeof q);
        else stopped = 1;
    }
    /* targets: comma list of A|B|home, driven in order in ONE session; stops at the first refusal */
    char tl[128]; snprintf(tl, sizeof tl, "%s", target);
    for (char *tok = strtok(tl, ","); tok && !stopped; tok = strtok(NULL, ",")) {
        double goal[SA_NJ];
        if (!strcmp(tok, "home")) memcpy(goal, home, sizeof goal);
        else {
            int t = sa_config_find_tray(&cfg, tok);
            if (t < 0) { fprintf(stderr, "unknown tray %s\n", tok); return 2; }
            const sa_box *b = &cfg.trays[t].box;
            sa_vec3 p = { (b->lo[0] + b->hi[0]) / 2, (b->lo[1] + b->hi[1]) / 2, 0.10 };
            memcpy(goal, home, sizeof goal);
            sa_ik(&p, goal);
            goal[SA_GRIP] = 50;
        }
        int reached = 0;
        for (int k = 0; k < maxchunks; k++) {
            double d = 0;
            for (int j = 0; j < SA_NJ; j++) d = fmax(d, fabs(goal[j] - q[j]) / (j == SA_GRIP ? 20.0 : 4.0));
            if (d < 0.01) { reached = 1; break; }
            int move = (int)ceil(d); if (move > 50) move = 50; if (move < 1) move = 1;
            double next[SA_NJ];
            for (int j = 0; j < SA_NJ; j++) next[j] = q[j] + (goal[j] - q[j]) * move / ceil(d);
            sa_lerp_chunk(q, next, move, s);
            for (int i = move; i < 50; i++) s[i] = s[move - 1];
            /* fingerprint of the proposal, so "the same chunk" can be shown under two jobs */
            printf("policy_sim: target %s chunk fingerprint %08x\n", tok, fingerprint(s, 50));
            if (!propose(seq++, s, 50)) { stopped = 1; break; }
            memcpy(q, next, sizeof q);
            if (k == maxchunks - 1) {
                double r = 0;
                for (int j = 0; j < SA_NJ; j++) r = fmax(r, fabs(goal[j] - q[j]));
                reached = r < 0.01;
            }
        }
        if (reached) printf("REACHED %s\n", tok);
    }
    /* attacks: comma list of jump|table|nan|limit, each one malformed chunk, same session */
    char al[128]; snprintf(al, sizeof al, "%s", attack ? attack : "");
    for (char *a = strtok(al, ","); a; a = strtok(NULL, ",")) {
        for (int i = 0; i < 50; i++) memcpy(s[i].q, q, sizeof q);
        if (!strcmp(a, "jump")) for (int i = 25; i < 50; i++) s[i].q[SA_PAN] += 25;
        else if (!strcmp(a, "nan")) s[10].q[SA_ELBOW] = NAN;
        else if (!strcmp(a, "limit")) for (int i = 0; i < 50; i++) s[i].q[SA_GRIP] = 50 + i * 3;
        else if (!strcmp(a, "table")) {
            /* slowly dive the TCP 5 cm into the table in front of the robot */
            double low[SA_NJ]; memcpy(low, home, sizeof low);
            sa_vec3 p = { 0.24, 0.0, -0.05 };
            sa_ik(&p, low);
            low[SA_GRIP] = q[SA_GRIP];
            for (int i = 0; i < 50; i++)
                for (int j = 0; j < SA_NJ; j++) s[i].q[j] = q[j] + (low[j] - q[j]) * (i + 1) / 50.0;
        } else { fprintf(stderr, "unknown attack %s\n", a); return 2; }
        printf("policy_sim: attack %s\n", a);
        propose(seq++, s, 50);
    }
    printf("SUMMARY accept=%d refuse=%d last=%s\n", accepted, refused, last_code);
    fflush(stdout);
    if (stay) for (;;) pause();
    return refused ? 3 : 0;
}
