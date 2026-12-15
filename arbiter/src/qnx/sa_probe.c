/* sa_probe: run it under the same type/uid as policy_link to show what a compromised policy
 * process can and cannot do. Each argument is a path to open read/write; "spawn" tries to
 * start /proc/boot/ksh. Prints ALLOWED/DENIED per attempt. */
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
extern char **environ;
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "spawn")) {
            pid_t pid;
            char *av[] = { "ksh", "-c", "exit 0", NULL };
            int rc = posix_spawn(&pid, "/proc/boot/ksh", NULL, NULL, av, environ);
            if (rc == 0) { waitpid(pid, NULL, 0); printf("probe uid=%d spawn ksh: ALLOWED\n", (int)getuid()); }
            else printf("probe uid=%d spawn ksh: DENIED (%s)\n", (int)getuid(), strerror(rc));
            continue;
        }
        int fd = open(argv[i], O_RDWR);
        if (fd >= 0) { printf("probe uid=%d open %s: ALLOWED\n", (int)getuid(), argv[i]); close(fd); }
        else printf("probe uid=%d open %s: DENIED (%s)\n", (int)getuid(), argv[i], strerror(errno));
    }
    return 0;
}
