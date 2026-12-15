#include <stdio.h>
#include <stdlib.h>
#include "sa_kin.h"
int main(int argc, char **argv) {
    double q[5]; sa_vec3 p[SA_NPTS];
    while (scanf("%lf %lf %lf %lf %lf", &q[0], &q[1], &q[2], &q[3], &q[4]) == 5) {
        sa_fk(q, p);
        for (int i = 0; i < SA_NPTS; i++) printf("%.6f %.6f %.6f ", p[i].x, p[i].y, p[i].z);
        printf("\n");
    }
    return 0;
}
