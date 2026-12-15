/* jobctl: the operator's console tool. Writes one command to /dev/arbiter/admin and prints
 * the reply. Only the operator group (and secpol type jobctl_t) can open the admin path.
 *   jobctl GRANT A | CONFIRM | REVOKE | ESTOP | STATUS */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *path = getenv("ARBITER_ADMIN") ? getenv("ARBITER_ADMIN") : "/dev/arbiter/admin";
    if (argc < 2) { fprintf(stderr, "usage: jobctl GRANT <job> | CONFIRM | REVOKE | ESTOP | STATUS\n"); return 2; }
    char cmd[256] = "";
    for (int i = 1; i < argc; i++) {
        strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 2);
        if (i + 1 < argc) strncat(cmd, " ", sizeof cmd - strlen(cmd) - 2);
    }
    strcat(cmd, "\n");
    int fd = open(path, O_RDWR);
    if (fd < 0) { printf("jobctl: open %s: %s\n", path, strerror(errno)); return 1; }
    if (write(fd, cmd, strlen(cmd)) < 0) { printf("jobctl: write: %s\n", strerror(errno)); return 1; }
    char reply[512];
    ssize_t r = read(fd, reply, sizeof reply - 1);
    if (r < 0) { printf("jobctl: read: %s\n", strerror(errno)); return 1; }
    reply[r] = 0;
    fputs(reply, stdout);
    close(fd);
    return strncmp(reply, "OK", 2) ? 1 : 0;
}
