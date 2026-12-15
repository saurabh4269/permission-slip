/* One executor tick, exactly what arbiterd runs at rate_hz (portable: the unit tests run it
 * against the stub bus, on the host and inside QNX). */
#ifndef SA_TICK_H
#define SA_TICK_H
#include "sa_core.h"
#include "sa_bus.h"

enum {
    SA_TICK_IDLE = 0,     /* nothing to send */
    SA_TICK_SENT,         /* one step reached the bus */
    SA_TICK_LOST,         /* the driver had HOLDed the arm and we re-claimed: chunk cut, pose resynced, nothing sent */
    SA_TICK_REFUSED       /* the bus refused the step (errno kept): chunk cut, pose resynced */
};
int sa_exec_tick(sa_arbiter *a, sa_bus *b);
#endif
