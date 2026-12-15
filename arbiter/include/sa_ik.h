/* Position-only inverse kinematics and joint-space chunk builder for the SO-101.
 * NOT used by the arbiter's decisions; used by tests and by policy_sim (a scripted
 * stand-in policy for QEMU runs). */
#ifndef SA_IK_H
#define SA_IK_H
#include "sa_core.h"
/* Solve for the 4 positioning joints (pan, lift, elbow, wrist_flex) so the TCP reaches
 * target with the gripper pointing roughly down; q holds the seed and the answer.
 * Returns the remaining position error in metres. */
double sa_ik(const sa_vec3 *target, double q[SA_NJ]);
/* Linear joint-space interpolation from a to b in n steps (step i = a + (b-a)*(i+1)/n). */
void sa_lerp_chunk(const double a[SA_NJ], const double b[SA_NJ], int n, sa_step *out);
#endif
