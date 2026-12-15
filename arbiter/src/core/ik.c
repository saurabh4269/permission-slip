#include <math.h>
#include <string.h>
#include "sa_ik.h"

/* error vector: TCP position error (3) + "gripper points down" term (1):
 * the wrist->tcp direction should be close to -z. */
static void err_vec(const sa_vec3 *t, const double q[SA_NJ], double e[4])
{
    sa_vec3 p[SA_NPTS];
    sa_fk(q, p);
    e[0] = t->x - p[SA_PT_TCP].x; e[1] = t->y - p[SA_PT_TCP].y; e[2] = t->z - p[SA_PT_TCP].z;
    double dx = p[SA_PT_TCP].x - p[SA_PT_GRIPPER].x, dy = p[SA_PT_TCP].y - p[SA_PT_GRIPPER].y,
           dz = p[SA_PT_TCP].z - p[SA_PT_GRIPPER].z;
    double len = sqrt(dx * dx + dy * dy + dz * dz);
    e[3] = 0.05 * (-1.0 - dz / (len > 1e-9 ? len : 1e-9));
}

static int solve4(double A[4][4], double b[4], double x[4])
{
    double M[4][5];
    for (int i = 0; i < 4; i++) { memcpy(M[i], A[i], sizeof A[i]); M[i][4] = b[i]; }
    for (int c = 0; c < 4; c++) {
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (fabs(M[r][c]) > fabs(M[piv][c])) piv = r;
        if (fabs(M[piv][c]) < 1e-15) return -1;
        if (piv != c) for (int k = 0; k < 5; k++) { double t = M[c][k]; M[c][k] = M[piv][k]; M[piv][k] = t; }
        for (int r = 0; r < 4; r++) if (r != c) {
            double f = M[r][c] / M[c][c];
            for (int k = c; k < 5; k++) M[r][k] -= f * M[c][k];
        }
    }
    for (int i = 0; i < 4; i++) x[i] = M[i][4] / M[i][i];
    return 0;
}

double sa_ik(const sa_vec3 *t, double q[SA_NJ])
{
    const double h = 1e-3, lambda = 0.02;
    double e[4];
    for (int it = 0; it < 300; it++) {
        err_vec(t, q, e);
        double J[4][4];
        for (int j = 0; j < 4; j++) {
            double qq[SA_NJ], e2[4];
            memcpy(qq, q, sizeof qq);
            qq[j] += h * 180.0 / M_PI;
            err_vec(t, qq, e2);
            for (int i = 0; i < 4; i++) J[i][j] = -(e2[i] - e[i]) / h;   /* d(position)/d(rad) */
        }
        double JJt[4][4], x[4];
        for (int i = 0; i < 4; i++)
            for (int k = 0; k < 4; k++) {
                double s = 0;
                for (int j = 0; j < 4; j++) s += J[i][j] * J[k][j];
                JJt[i][k] = s + (i == k ? lambda * lambda : 0);
            }
        if (solve4(JJt, e, x)) break;
        for (int j = 0; j < 4; j++) {
            double dq = 0;
            for (int i = 0; i < 4; i++) dq += J[i][j] * x[i];
            if (dq > 0.2) dq = 0.2;
            if (dq < -0.2) dq = -0.2;
            q[j] += dq * 180.0 / M_PI;
            /* stay inside the URDF ranges with margin, so IK goals pass the arbiter's limit check */
            static const double lim[4] = { 105.0, 95.0, 92.0, 90.0 };
            if (q[j] > lim[j]) q[j] = lim[j];
            if (q[j] < -lim[j]) q[j] = -lim[j];
        }
    }
    err_vec(t, q, e);
    return sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
}

void sa_lerp_chunk(const double a[SA_NJ], const double b[SA_NJ], int n, sa_step *out)
{
    for (int i = 0; i < n; i++)
        for (int j = 0; j < SA_NJ; j++)
            out[i].q[j] = a[j] + (b[j] - a[j]) * (double)(i + 1) / n;
}
