#include <errno.h>
#include "sa_tick.h"

int sa_exec_tick(sa_arbiter *a, sa_bus *b)
{
    double q[SA_NJ];
    if (sa_bus_poll(b, q)) sa_arb_set_present(a, q);
    /* re-claimed inside this poll: cut before sending anything, so no goal of the old chunk goes
     * out while (or right after) control changed hands */
    if (sa_bus_lost(b)) { sa_arb_bus_fault(a, a->present, "driver-hold"); return SA_TICK_LOST; }
    if (!sa_arb_exec_peek(a, q)) return SA_TICK_IDLE;
    if (sa_bus_goal(b, q) == 0) { sa_arb_exec_commit(a); return SA_TICK_SENT; }
    /* the driver refused this step (servo not answering, not the controller, step too big...):
     * the rest of the chunk assumed it happened, so stop here and resync to the real pose */
    int e = errno;
    sa_arb_bus_fault(a, a->present, "goal-refused");
    errno = e;
    return SA_TICK_REFUSED;
}
