/* Thin servo-bus adapter. arbiterd is the only process that opens the bus.
 * Backends (selected by spec string):
 *   "stub"               in-process fake arm: present pose follows the goal (unit tests, QEMU self-test)
 *   "simlink:<device>"   line protocol to the host simulator (docs/PROTOCOL.md §5), e.g. simlink:/dev/ser4
 *   "sts3215:<path>[:signs=+1,-1,...]"  the /dev/sts3215 driver (sts3215 repo, docs/API.md, API v1):
 *                        arbiterd CLAIMs it (HOLD on loss); degrees <-> ticks via the driver calibration
 * All poses are degrees (URDF new-calib) + gripper 0..100. */
#ifndef SA_BUS_H
#define SA_BUS_H
#include "sa_kin.h"

typedef struct sa_bus sa_bus;

sa_bus *sa_bus_open(const char *spec, char *err, int errlen);
/* send one goal pose */
int  sa_bus_goal(sa_bus *b, const double q[SA_NJ]);
/* non-blocking: process input; returns 1 and fills q if a new present pose arrived */
int  sa_bus_poll(sa_bus *b, double q[SA_NJ]);
/* torque on/off (servos hold vs. go limp) */
int  sa_bus_torque(sa_bus *b, int on);
/* 1 (once) if the driver took control away since the last call (e.g. missed heartbeat ->
 * driver HOLD) and the adapter has re-claimed it; the next sa_bus_poll pose is the real one */
int  sa_bus_lost(sa_bus *b);
const char *sa_bus_name(sa_bus *b);
/* tests only, "stub" backend (no-op on others): refuse the next refuse_goals goals with errno err
 * (like the driver's EIO BUS_ERROR / EBUSY NOT_CONTROLLER); if held != NULL, act as if the driver
 * HOLDed the arm at `held` and we re-claimed it (the next poll reports held, sa_bus_lost fires). */
void sa_bus_stub_inject(sa_bus *b, int refuse_goals, int err, const double *held);
int  sa_bus_stub_goals(sa_bus *b);   /* goals the stub accepted so far */
void sa_bus_close(sa_bus *b);
#endif
