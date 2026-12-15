/* SO-101 forward kinematics: a fixed chain of URDF joint origins (xyz + rpy)
 * followed by a rotation about the joint's z axis. Values copied verbatim from
 * so101_new_calib.urdf (upstream commit 141aea7b); see tests/test_core.c and
 * sim/check_fk.py for the independent check against MuJoCo. */
#include <math.h>
#include <string.h>
#include "sa_kin.h"

const char *const sa_pt_name[SA_NPTS] = { "shoulder", "elbow", "wrist", "gripper", "tcp" };
const char *const sa_joint_name[SA_NJ] = {
    "shoulder_pan", "shoulder_lift", "elbow_flex", "wrist_flex", "wrist_roll", "gripper" };

typedef struct { double r[3][3]; double p[3]; } tf_t;

static void tf_mul(const tf_t *a, const tf_t *b, tf_t *o)
{
    tf_t t;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++)
            t.r[i][j] = a->r[i][0] * b->r[0][j] + a->r[i][1] * b->r[1][j] + a->r[i][2] * b->r[2][j];
        t.p[i] = a->r[i][0] * b->p[0] + a->r[i][1] * b->p[1] + a->r[i][2] * b->p[2] + a->p[i];
    }
    *o = t;
}

/* URDF origin: R = Rz(yaw) * Ry(pitch) * Rx(roll), then translation xyz. */
static void tf_origin(tf_t *t, double x, double y, double z, double roll, double pitch, double yaw)
{
    double cr = cos(roll), sr = sin(roll), cp = cos(pitch), sp = sin(pitch), cy = cos(yaw), sy = sin(yaw);
    t->r[0][0] = cy * cp; t->r[0][1] = cy * sp * sr - sy * cr; t->r[0][2] = cy * sp * cr + sy * sr;
    t->r[1][0] = sy * cp; t->r[1][1] = sy * sp * sr + cy * cr; t->r[1][2] = sy * sp * cr - cy * sr;
    t->r[2][0] = -sp;     t->r[2][1] = cp * sr;                t->r[2][2] = cp * cr;
    t->p[0] = x; t->p[1] = y; t->p[2] = z;
}

static void tf_rotz(tf_t *t, double a)
{
    memset(t, 0, sizeof *t);
    t->r[0][0] = cos(a); t->r[0][1] = -sin(a);
    t->r[1][0] = sin(a); t->r[1][1] = cos(a);
    t->r[2][2] = 1.0;
}

struct joint_origin { double x, y, z, roll, pitch, yaw; };

/* parent -> child joint origins, in chain order */
static const struct joint_origin chain[SA_NARM] = {
    /* shoulder_pan  base_link -> shoulder_link */
    { 0.0388353, -8.97657e-09, 0.0624, 3.14159, 4.18253e-17, -3.14159 },
    /* shoulder_lift shoulder_link -> upper_arm_link */
    { -0.0303992, -0.0182778, -0.0542, -1.5708, -1.5708, 0 },
    /* elbow_flex    upper_arm_link -> lower_arm_link */
    { -0.11257, -0.028, 1.73763e-16, -3.63608e-16, 8.74301e-16, 1.5708 },
    /* wrist_flex    lower_arm_link -> wrist_link */
    { -0.1349, 0.0052, 3.62355e-17, 4.02456e-15, 8.67362e-16, -1.5708 },
    /* wrist_roll    wrist_link -> gripper_link */
    { 5.55112e-17, -0.0611, 0.0181, 1.5708, 0.0486795, 3.14159 },
};
/* gripper_frame_joint (fixed) gripper_link -> gripper_frame_link: the TCP */
static const struct joint_origin tcp_origin = { -0.0079, -0.000218121, -0.0981274, 0, 3.14159, 0 };

void sa_fk(const double q_deg[SA_NARM], sa_vec3 pts[SA_NPTS])
{
    tf_t t, o, rz;
    memset(&t, 0, sizeof t);
    t.r[0][0] = t.r[1][1] = t.r[2][2] = 1.0;
    sa_vec3 frames[SA_NARM + 1];
    for (int j = 0; j < SA_NARM; j++) {
        const struct joint_origin *c = &chain[j];
        tf_origin(&o, c->x, c->y, c->z, c->roll, c->pitch, c->yaw);
        tf_mul(&t, &o, &t);
        frames[j] = (sa_vec3){ t.p[0], t.p[1], t.p[2] };
        tf_rotz(&rz, q_deg[j] * M_PI / 180.0);
        tf_mul(&t, &rz, &t);
    }
    tf_origin(&o, tcp_origin.x, tcp_origin.y, tcp_origin.z, tcp_origin.roll, tcp_origin.pitch, tcp_origin.yaw);
    tf_mul(&t, &o, &t);
    frames[SA_NARM] = (sa_vec3){ t.p[0], t.p[1], t.p[2] };
    /* frames[j] = origin of joint j's child frame */
    pts[SA_PT_SHOULDER] = frames[1];  /* shoulder_lift axis */
    pts[SA_PT_ELBOW]    = frames[2];  /* elbow_flex axis */
    pts[SA_PT_WRIST]    = frames[3];  /* wrist_flex axis */
    pts[SA_PT_GRIPPER]  = frames[4];  /* wrist_roll / gripper_link origin */
    pts[SA_PT_TCP]      = frames[5];  /* gripper_frame_link */
}
