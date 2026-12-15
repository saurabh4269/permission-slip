#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "link_common.h"

int link_open_serial(link_t *l, const char *dev)
{
    memset(l, 0, sizeof *l);
    l->listen_fd = -1;
    l->fd = l->serial_fd = open(dev, O_RDWR | O_NOCTTY);
    if (l->fd < 0) return -1;
    struct termios t;
    if (tcgetattr(l->fd, &t) == 0) {
        cfmakeraw(&t);
        cfsetispeed(&t, B115200); cfsetospeed(&t, B115200);
        tcsetattr(l->fd, TCSANOW, &t);
    }
    return 0;
}

int link_open_tcp(link_t *l, int port)
{
    memset(l, 0, sizeof *l);
    l->serial_fd = -1;
    l->fd = -1;
    l->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (l->listen_fd < 0) return -1;
    int one = 1;
    setsockopt(l->listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(l->listen_fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(l->listen_fd, 1) < 0) return -1;
    return 0;
}

int link_accept(link_t *l)
{
    if (l->serial_fd >= 0) { l->fd = l->serial_fd; return 0; }
    l->fd = accept(l->listen_fd, NULL, NULL);
    l->inlen = 0;
    return l->fd < 0 ? -1 : 0;
}

int link_write(int fd, const char *buf, size_t n)
{
    while (n) {
        ssize_t w = write(fd, buf, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN) { usleep(1000); continue; }
            return -1;
        }
        buf += w; n -= (size_t)w;
    }
    return 0;
}

int link_read_lines(int fd, char *in, size_t cap, size_t *inlen, void (*fn)(void *, const char *), void *ctx)
{
    ssize_t r = read(fd, in + *inlen, cap - 1 - *inlen);
    if (r == 0) return -1;
    if (r < 0) return (errno == EAGAIN || errno == EINTR) ? 0 : -1;
    *inlen += (size_t)r;
    char *start = in, *nl;
    while ((nl = memchr(start, '\n', *inlen - (size_t)(start - in)))) {
        *nl = 0;
        if (nl > start && nl[-1] == '\r') nl[-1] = 0;
        fn(ctx, start);
        start = nl + 1;
    }
    size_t rest = *inlen - (size_t)(start - in);
    memmove(in, start, rest);
    *inlen = rest;
    if (*inlen >= cap - 1) *inlen = 0;   /* overlong garbage */
    return 0;
}
