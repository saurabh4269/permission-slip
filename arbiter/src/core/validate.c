/* Whole-chunk validation: every step of a proposed action chunk is checked before
 * step 0 is sent to the bus. Static checks are job-independent; the job check
 * asks whether the chunk ever enters a tray that the active job does not own. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sa_core.h"

const char *const sa_code_name[SA_NCODES] = {
    "OK", "NO_JOB", "JOB_SUSPENDED", "JOB_EXPIRED", "BAD_FORMAT", "NOT_FINITE",
    "JOINT_LIMIT", "FIRST_JUMP", "STEP_JUMP", "TABLE_KEEPOUT", "OUT_OF_CELL", "WRONG_TRAY",
};

static int in_box(const sa_box *b, const sa_vec3 *p, double m)
{
    return p->x >= b->lo[0] - m && p->x <= b->hi[0] + m &&
           p->y >= b->lo[1] - m && p->y <= b->hi[1] + m &&
           p->z >= b->lo[2] - m && p->z <= b->hi[2] + m;
}

int sa_tray_at(const sa_config *c, const sa_vec3 *p)
{
    for (int t = 0; t < c->ntrays; t++)
        if (in_box(&c->trays[t].box, p, c->tray_margin)) return t;
    return -1;
}

static void add_bad(sa_verdict *v, int i)
{
    if (v->nbad < SA_MAX_CHUNK && (v->nbad == 0 || v->bad[v->nbad - 1] != i))
        v->bad[v->nbad++] = i;
}

static sa_code fail(sa_verdict *v, sa_code code)
{
    v->code = code;
    if (v->nbad > 0) v->step = v->bad[0];
    return code;
}

sa_code sa_validate_static(const sa_config *c, const double cur[SA_NJ],
                           const sa_step *s, int n, sa_verdict *v)
{
    memset(v, 0, sizeof *v);
    v->step = -1;
    if (n < c->chunk_min || n > c->chunk_max) {
        snprintf(v->detail, sizeof v->detail, "n=%d allowed=%d..%d", n, c->chunk_min, c->chunk_max);
        return fail(v, SA_BAD_FORMAT);
    }
    v->n = n;
    /* finiteness first: nothing else is meaningful with NaN */
    for (int i = 0; i < n; i++)
        for (int j = 0; j < SA_NJ; j++)
            if (!isfinite(s[i].q[j])) {
                add_bad(v, i);
                if (v->nbad == 1) snprintf(v->detail, sizeof v->detail, "joint=%s", sa_joint_name[j]);
            }
    if (v->nbad) return fail(v, SA_NOT_FINITE);

    /* TCP path for the UI and the job check */
    sa_vec3 pts[SA_NPTS];
    for (int i = 0; i < n; i++) {
        sa_fk(s[i].q, pts);
        v->path[i] = pts[SA_PT_TCP];
    }

    for (int i = 0; i < n; i++)
        for (int j = 0; j < SA_NJ; j++)
            if (s[i].q[j] < c->lim_lo[j] || s[i].q[j] > c->lim_hi[j]) {
                if (!v->nbad)
                    snprintf(v->detail, sizeof v->detail, "joint=%s value=%.1f range=%.1f..%.1f",
                             sa_joint_name[j], s[i].q[j], c->lim_lo[j], c->lim_hi[j]);
                add_bad(v, i);
            }
    if (v->nbad) return fail(v, SA_JOINT_LIMIT);

    for (int j = 0; j < SA_NJ; j++) {
        double d = fabs(s[0].q[j] - cur[j]);
        if (d > c->maxfirst[j]) {
            if (!v->nbad)
                snprintf(v->detail, sizeof v->detail, "joint=%s delta=%.1f limit=%.1f",
                         sa_joint_name[j], d, c->maxfirst[j]);
            add_bad(v, 0);
        }
    }
    if (v->nbad) return fail(v, SA_FIRST_JUMP);

    for (int i = 1; i < n; i++)
        for (int j = 0; j < SA_NJ; j++) {
            double d = fabs(s[i].q[j] - s[i - 1].q[j]);
            if (d > c->maxstep[j]) {
                if (!v->nbad)
                    snprintf(v->detail, sizeof v->detail, "joint=%s delta=%.1f limit=%.1f",
                             sa_joint_name[j], d, c->maxstep[j]);
                add_bad(v, i);
            }
        }
    if (v->nbad) return fail(v, SA_STEP_JUMP);

    for (int i = 0; i < n; i++) {
        sa_fk(s[i].q, pts);
        for (int k = 0; k < SA_NPTS; k++)
            if (pts[k].z < c->keepout_z[k]) {
                if (!v->nbad)
                    snprintf(v->detail, sizeof v->detail, "point=%s z=%.3f min=%.3f",
                             sa_pt_name[k], pts[k].z, c->keepout_z[k]);
                add_bad(v, i);
            }
    }
    if (v->nbad) return fail(v, SA_TABLE_KEEPOUT);

    for (int i = 0; i < n; i++)
        if (!in_box(&c->cell, &v->path[i], 0)) {
            if (!v->nbad)
                snprintf(v->detail, sizeof v->detail, "tcp=(%.3f,%.3f,%.3f)",
                         v->path[i].x, v->path[i].y, v->path[i].z);
            add_bad(v, i);
        }
    if (v->nbad) return fail(v, SA_OUT_OF_CELL);

    v->code = SA_OK;
    return SA_OK;
}

sa_code sa_validate_job(const sa_config *c, int job_tray, const sa_step *s, int n, sa_verdict *v)
{
    (void)s;
    int wrong = -1;
    v->nbad = 0;
    for (int i = 0; i < n; i++) {
        int t = sa_tray_at(c, &v->path[i]);
        if (t >= 0 && t != job_tray) {
            if (wrong < 0) wrong = t;
            add_bad(v, i);
        }
    }
    if (v->nbad) {
        snprintf(v->detail, sizeof v->detail, "tray=%s job_tray=%s", c->trays[wrong].name,
                 job_tray >= 0 ? c->trays[job_tray].name : "-");
        return fail(v, SA_WRONG_TRAY);
    }
    v->code = SA_OK;
    return SA_OK;
}
