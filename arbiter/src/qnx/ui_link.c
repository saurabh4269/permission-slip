/* ui_link: streams /dev/arbiter/events to the operator UI and forwards UI job REQUESTs
 * to /dev/arbiter/request. It has no access to /dev/arbiter/admin: the UI can ask, never grant. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "link_common.h"

static int g_rfd = -1, g_efd = -1, g_resnap;
static const char *g_events = "/dev/arbiter/events";
static link_t g_link;

static void json_text(char *out, size_t len, const char *s)
{
    size_t o = 0;
    for (; *s && o + 3 < len; s++) {
        if (*s == '"' || *s == '\\') out[o++] = '\\';
        out[o++] = (*s >= 32 && *s < 127) ? *s : '?';
    }
    out[o] = 0;
}

static void from_ui(void *ctx, const char *line)
{
    (void)ctx;
    char reply[256] = "", msg[600], esc[300];
    if (!strcmp(line, "SNAPSHOT")) { g_resnap = 1; return; }   /* UI (re)connected over serial: send a fresh hello */
    if (strncmp(line, "REQUEST ", 8) && strcmp(line, "CANCEL")) {
        snprintf(reply, sizeof reply, "ERR ui_link only forwards REQUEST <job> | CANCEL");
    } else {
        char buf[300];
        int n = snprintf(buf, sizeof buf, "%s\n", line);
        if (link_write(g_rfd, buf, (size_t)n) == 0) {
            ssize_t r = read(g_rfd, reply, sizeof reply - 1);
            reply[r > 0 ? r : 0] = 0;
            char *nl = strchr(reply, '\n');
            if (nl) *nl = 0;
        } else snprintf(reply, sizeof reply, "ERR %s", strerror(errno));
    }
    json_text(esc, sizeof esc, reply);
    int n = snprintf(msg, sizeof msg, "{\"ev\":\"ui_reply\",\"text\":\"%s\"}\n", esc);
    link_write(g_link.fd, msg, (size_t)n);
}

int main(int argc, char **argv)
{
    const char *dev = NULL, *request = "/dev/arbiter/request";
    int port = 0, c;
    while ((c = getopt(argc, argv, "d:t:")) != -1) {
        switch (c) {
        case 'd': dev = optarg; break;
        case 't': port = atoi(optarg); break;
        default: fprintf(stderr, "usage: ui_link (-d /dev/serN | -t port)\n"); return 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    if (dev ? link_open_serial(&g_link, dev) : port ? link_open_tcp(&g_link, port) : (errno = EINVAL, -1)) {
        fprintf(stderr, "ui_link: transport: %s\n", strerror(errno));
        return 1;
    }
    if ((g_rfd = open(request, O_RDWR)) < 0) { fprintf(stderr, "ui_link: open %s: %s\n", request, strerror(errno)); return 1; }
    fprintf(stderr, "ui_link: up uid=%d\n", (int)getuid());
    for (;;) {
        if (link_accept(&g_link)) return 1;
        int efd = g_efd = open(g_events, O_RDONLY | O_NONBLOCK);   /* fresh hello snapshot per client */
        if (efd < 0) { fprintf(stderr, "ui_link: open %s: %s\n", g_events, strerror(errno)); return 1; }
        char buf[8192];
        for (;;) {
            struct pollfd p[2] = { { g_link.fd, POLLIN, 0 }, { efd, POLLIN, 0 } };
            if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; return 1; }
            if (p[0].revents & (POLLIN | POLLHUP | POLLERR))
                if (link_read_lines(g_link.fd, g_link.in, sizeof g_link.in, &g_link.inlen, from_ui, NULL)) break;
            if (g_resnap) {
                g_resnap = 0;
                close(efd);
                if ((efd = g_efd = open(g_events, O_RDONLY | O_NONBLOCK)) < 0) return 1;
                continue;
            }
            if (p[1].revents & POLLIN) {
                ssize_t r = read(efd, buf, sizeof buf);
                if (r > 0 && link_write(g_link.fd, buf, (size_t)r)) break;
            }
        }
        close(efd);
        if (g_link.listen_fd >= 0) { close(g_link.fd); g_link.fd = -1; }
    }
}
