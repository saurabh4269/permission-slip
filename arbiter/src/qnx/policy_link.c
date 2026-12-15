/* policy_link: the ONLY door from the untrusted policy (companion computer) into QNX.
 * Relays the line protocol between a transport (serial or TCP) and /dev/arbiter/propose.
 * Runs as an unprivileged, typed process (secpol policy_link_t, uid policy): it cannot open
 * the servo bus, the admin path, or spawn programs. A new HELLO from the companion, or a
 * dropped TCP connection, closes the arbiter session: authority does not carry over. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "link_common.h"

static const char *g_path = "/dev/arbiter/propose";
static int g_pfd = -1, g_hello_seen, g_verbose;
static link_t g_link;

static int open_propose(void)
{
    g_pfd = open(g_path, O_RDWR | O_NONBLOCK);
    if (g_pfd < 0) { fprintf(stderr, "policy_link: open %s: %s\n", g_path, strerror(errno)); return -1; }
    g_hello_seen = 0;
    return 0;
}

static void from_companion(void *ctx, const char *line)
{
    (void)ctx;
    if (!strncmp(line, "HELLO", 5)) {
        if (g_hello_seen) {   /* companion restarted: fresh session, no inherited authority */
            close(g_pfd);
            if (open_propose()) exit(1);
            if (g_verbose) fprintf(stderr, "policy_link: new HELLO, new session\n");
        }
        g_hello_seen = 1;
    }
    char buf[512];
    int n = snprintf(buf, sizeof buf, "%s\n", line);
    if (n >= (int)sizeof buf) { buf[sizeof buf - 2] = '\n'; buf[sizeof buf - 1] = 0; n = sizeof buf - 1; }
    if (link_write(g_pfd, buf, (size_t)n)) { fprintf(stderr, "policy_link: write arbiter: %s\n", strerror(errno)); exit(1); }
}

int main(int argc, char **argv)
{
    const char *dev = NULL;
    int port = 0, c;
    while ((c = getopt(argc, argv, "d:t:p:v")) != -1) {
        switch (c) {
        case 'd': dev = optarg; break;
        case 't': port = atoi(optarg); break;
        case 'p': g_path = optarg; break;
        case 'v': g_verbose++; break;
        default: fprintf(stderr, "usage: policy_link (-d /dev/serN | -t port) [-p /dev/arbiter/propose] [-v]\n"); return 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    if (dev ? link_open_serial(&g_link, dev) : port ? link_open_tcp(&g_link, port) : (errno = EINVAL, -1)) {
        fprintf(stderr, "policy_link: transport: %s\n", strerror(errno));
        return 1;
    }
    fprintf(stderr, "policy_link: up uid=%d transport=%s%s\n", (int)getuid(), dev ? dev : "tcp", dev ? "" : "");
    for (;;) {
        if (link_accept(&g_link)) { fprintf(stderr, "policy_link: accept: %s\n", strerror(errno)); return 1; }
        if (open_propose()) return 1;
        char rbuf[4096];
        for (;;) {
            struct pollfd p[2] = { { g_link.fd, POLLIN, 0 }, { g_pfd, POLLIN, 0 } };
            if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; return 1; }
            if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
                if (link_read_lines(g_link.fd, g_link.in, sizeof g_link.in, &g_link.inlen, from_companion, NULL)) break;
            }
            if (p[1].revents & POLLIN) {
                ssize_t r = read(g_pfd, rbuf, sizeof rbuf);
                if (r > 0 && link_write(g_link.fd, rbuf, (size_t)r)) break;
            }
        }
        /* tcp client gone: end the arbiter session (suspends a job bound to it) */
        close(g_pfd);
        if (g_link.listen_fd >= 0) { close(g_link.fd); g_link.fd = -1; }
        fprintf(stderr, "policy_link: companion disconnected, session closed\n");
    }
}
