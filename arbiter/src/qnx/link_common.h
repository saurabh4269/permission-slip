/* Shared bits for the link daemons (policy_link, ui_link): a byte-stream transport
 * that is either a serial device (QEMU /dev/serN, Pi USB serial) or a TCP listener. */
#ifndef LINK_COMMON_H
#define LINK_COMMON_H
#include <stddef.h>
typedef struct {
    int serial_fd;      /* serial: always connected */
    int listen_fd;      /* tcp: listening socket */
    int fd;             /* current stream (serial_fd or accepted client), -1 if none */
    char in[8192]; size_t inlen;
} link_t;
int  link_open_serial(link_t *l, const char *dev);
int  link_open_tcp(link_t *l, int port);
int  link_accept(link_t *l);                 /* tcp: block for a client */
int  link_write(int fd, const char *buf, size_t n);
/* read available bytes; call fn for each complete line. Returns 0, or -1 on EOF/error. */
int  link_read_lines(int fd, char *in, size_t cap, size_t *inlen, void (*fn)(void *, const char *), void *ctx);
#endif
