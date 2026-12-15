/* chunkcheck: replay recorded action chunks through the arbiter core, exactly as arbiterd would
 * judge them (same sa_arb_propose code path), under a freshly granted job.
 * Input lines (stdin):  <id> <job> <n> <cur q0..q5> <n x 6 goals>
 *   <cur> is the commanded pose before the chunk (FIRST_JUMP is measured from it).
 * Output lines:         <id> <job> ACCEPT|REFUSE <CODE> <first-bad-step|-> <tray-entered|->
 * Usage: chunkcheck <workspace.conf> < chunks.txt */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sa_core.h"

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

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: chunkcheck workspace.conf < chunks\n"); return 2; }
    sa_config cfg; char err[160];
    const char *text = slurp(argv[1]);
    if (!text || sa_config_parse(&cfg, text, err, sizeof err)) { fprintf(stderr, "config: %s\n", text ? err : "unreadable"); return 2; }
    static sa_arbiter a;
    char id[64], job[SA_NAME + 8], out[256];
    int n;
    double cur[SA_NJ];
    static sa_step s[SA_MAX_CHUNK + 1];
    while (scanf("%63s %23s %d", id, job, &n) == 3) {
        for (int j = 0; j < SA_NJ; j++) if (scanf("%lf", &cur[j]) != 1) return 3;
        if (n < 0 || n > SA_MAX_CHUNK) {
            double dump; for (int i = 0; i < n * SA_NJ; i++) if (scanf("%lf", &dump) != 1) return 3;
            printf("%s %s REFUSE BAD_FORMAT - -\n", id, job);
            continue;
        }
        for (int i = 0; i < n; i++)
            for (int j = 0; j < SA_NJ; j++) if (scanf("%lf", &s[i].q[j]) != 1) return 3;
        sa_arb_init(&a, &cfg, 1, cur);
        sa_arb_set_time(&a, 1000);
        char cmd[64];
        snprintf(cmd, sizeof cmd, "GRANT %s", job);
        sa_arb_admin_line(&a, cmd, out, sizeof out);
        if (strncmp(out, "OK", 2)) { fprintf(stderr, "%s\n", out); return 2; }
        int sid = sa_arb_session_open(&a);
        sa_verdict v;
        int ok = sa_arb_propose(&a, sid, 1, s, n, &v);
        const char *tray = "-";
        for (int i = 0; i < v.n && tray[0] == '-'; i++) {
            int t = sa_tray_at(&cfg, &v.path[i]);
            if (t >= 0) tray = cfg.trays[t].name;
        }
        char step[16];
        if (v.step >= 0) snprintf(step, sizeof step, "%d", v.step); else strcpy(step, "-");
        printf("%s %s %s %s %s %s\n", id, job, ok ? "ACCEPT" : "REFUSE", sa_code_name[v.code], step, tray);
    }
    return 0;
}
