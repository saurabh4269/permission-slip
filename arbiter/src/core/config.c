/* Parser for config/workspace.conf (see the comments in that file for the format). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "sa_core.h"

#define MAXTOK 64

static int tokenize(char *line, char *tok[], int max)
{
    int n = 0;
    char *p = line;
    while (*p && n < max) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#') break;
        tok[n++] = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if (*p) *p++ = '\0';
    }
    return n;
}

static int num(const char *s, double *out)
{
    char *end;
    double v = strtod(s, &end);
    if (end == s || *end) return -1;
    *out = v;
    return 0;
}

static int nums(char **tok, int n, double *out)
{
    for (int i = 0; i < n; i++)
        if (num(tok[i], &out[i])) return -1;
    return 0;
}

static int box_from(char **tok, sa_box *b)
{
    double v[6];
    if (nums(tok, 6, v)) return -1;
    for (int i = 0; i < 3; i++) {
        b->lo[i] = v[2 * i]; b->hi[i] = v[2 * i + 1];
        if (b->lo[i] > b->hi[i]) return -1;
    }
    return 0;
}

int sa_config_find_job(const sa_config *c, const char *name)
{
    for (int i = 0; i < c->njobs; i++)
        if (!strcmp(c->jobs[i].name, name)) return i;
    return -1;
}

int sa_config_find_tray(const sa_config *c, const char *name)
{
    for (int i = 0; i < c->ntrays; i++)
        if (!strcmp(c->trays[i].name, name)) return i;
    return -1;
}

static int joint_index(const char *name)
{
    for (int j = 0; j < SA_NJ; j++)
        if (!strcmp(sa_joint_name[j], name)) return j;
    return -1;
}

int sa_config_parse(sa_config *c, const char *text, char *err, size_t errlen)
{
    memset(c, 0, sizeof *c);
    c->chunk_min = 1; c->chunk_max = SA_MAX_CHUNK; c->rate_hz = 30; c->tray_margin = 0.0;
    int have_cell = 0, have_lim = 0, have_step = 0, have_first = 0, have_keep = 0;
    char *buf = strdup(text);
    if (!buf) { snprintf(err, errlen, "out of memory"); return -1; }
    char *save = NULL, *line;
    int lineno = 0, rc = 0;
    for (line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        lineno++;
        char *tok[MAXTOK];
        int n = tokenize(line, tok, MAXTOK);
        if (n == 0) continue;
        const char *k = tok[0];
#define FAIL(msg) do { snprintf(err, errlen, "line %d: %s", lineno, msg); rc = -1; goto out; } while (0)
        if (!strcmp(k, "cell")) {
            if (n != 7 || box_from(tok + 1, &c->cell)) FAIL("cell needs 6 numbers");
            have_cell = 1;
        } else if (!strcmp(k, "box")) {
            if (n != 8) FAIL("box <name> + 6 numbers");
            if (!strcmp(tok[1], "pick")) { if (box_from(tok + 2, &c->pick)) FAIL("bad pick box"); }
            else FAIL("unknown box");
        } else if (!strcmp(k, "tray")) {
            if (n != 8 || c->ntrays >= SA_MAX_TRAYS || strlen(tok[1]) >= SA_NAME) FAIL("tray <name> + 6 numbers");
            sa_tray *t = &c->trays[c->ntrays];
            strcpy(t->name, tok[1]);
            if (box_from(tok + 2, &t->box)) FAIL("bad tray box");
            c->ntrays++;
        } else if (!strcmp(k, "tray_margin")) {
            if (n != 2 || num(tok[1], &c->tray_margin)) FAIL("tray_margin <m>");
        } else if (!strcmp(k, "keepout_z")) {
            if (n != 1 + SA_NPTS || nums(tok + 1, SA_NPTS, c->keepout_z)) FAIL("keepout_z needs 5 numbers");
            have_keep = 1;
        } else if (!strcmp(k, "limit")) {
            int j;
            if (n != 4 || (j = joint_index(tok[1])) < 0) FAIL("limit <joint> <lo> <hi>");
            if (num(tok[2], &c->lim_lo[j]) || num(tok[3], &c->lim_hi[j]) || c->lim_lo[j] >= c->lim_hi[j])
                FAIL("bad limit");
            have_lim |= 1 << j;
        } else if (!strcmp(k, "maxstep")) {
            if (n != 1 + SA_NJ || nums(tok + 1, SA_NJ, c->maxstep)) FAIL("maxstep needs 6 numbers");
            have_step = 1;
        } else if (!strcmp(k, "maxfirst")) {
            if (n != 1 + SA_NJ || nums(tok + 1, SA_NJ, c->maxfirst)) FAIL("maxfirst needs 6 numbers");
            have_first = 1;
        } else if (!strcmp(k, "chunk_min") || !strcmp(k, "chunk_max") || !strcmp(k, "rate_hz")) {
            double v;
            if (n != 2 || num(tok[1], &v) || v < 1 || v > 1000) FAIL("bad integer");
            if (k[0] == 'r') c->rate_hz = (int)v;
            else if (k[6] == 'm' && k[7] == 'i') c->chunk_min = (int)v;
            else c->chunk_max = (int)v;
        } else if (!strcmp(k, "job")) {
            double b, t;
            if (n < 5 || c->njobs >= SA_MAX_JOBS || strlen(tok[1]) >= SA_NAME) FAIL("job <name> <tray> <budget> <ttl> <desc>");
            sa_jobdef *jd = &c->jobs[c->njobs];
            strcpy(jd->name, tok[1]);
            if ((jd->tray = sa_config_find_tray(c, tok[2])) < 0) FAIL("job names an unknown tray");
            if (num(tok[3], &b) || num(tok[4], &t) || b < 1 || t < 1) FAIL("bad budget/ttl");
            jd->budget = (int)b; jd->ttl_s = (int)t;
            jd->desc[0] = '\0';
            for (int i = 5; i < n; i++) {
                if (i > 5) strncat(jd->desc, " ", sizeof jd->desc - strlen(jd->desc) - 1);
                strncat(jd->desc, tok[i], sizeof jd->desc - strlen(jd->desc) - 1);
            }
            c->njobs++;
        } else {
            FAIL("unknown key");
        }
#undef FAIL
    }
    if (!have_cell || have_lim != (1 << SA_NJ) - 1 || !have_step || !have_first || !have_keep || c->njobs == 0) {
        snprintf(err, errlen, "missing cell/limits/maxstep/maxfirst/keepout_z/job");
        rc = -1;
    } else if (c->chunk_max > SA_MAX_CHUNK || c->chunk_min > c->chunk_max) {
        snprintf(err, errlen, "chunk_max must be <= %d", SA_MAX_CHUNK);
        rc = -1;
    }
out:
    free(buf);
    return rc;
}
