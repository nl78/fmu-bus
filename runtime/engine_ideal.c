#include "bus.h"
#include "engine.h"

/*
 * Ideal bus: every operation received from a Bus Terminal is delivered at the same time to every other one, whatever
 * its type. It checks the plumbing of the runtime, without simulating any protocol.
 */

static engine_status_t ideal_create(bus_t *bus, void **state) {
    (void)bus;
    *state = NULL;
    return ENGINE_OK;
}


static void ideal_destroy(void *state) {
    (void)state;
}


static engine_status_t ideal_receive(bus_t *bus, void *state, size_t node, const unsigned char *operation,
                                     size_t size) {
    (void)state;
    for (size_t i = 0; i < bus_nb_nodes(bus); i += 1) {
        if (i != node && bus_deliver(bus, i, bus_time(bus), operation, size))
            return ENGINE_ERROR;
    }
    return ENGINE_OK;
}


static engine_status_t ideal_timer(bus_t *bus, void *state, size_t node, int id) {
    (void)bus; (void)state; (void)node; (void)id;
    return ENGINE_OK;
}


const engine_t engine_ideal = {
    "IDEAL",
    ideal_create,
    ideal_destroy,
    ideal_receive,
    ideal_timer,
};
