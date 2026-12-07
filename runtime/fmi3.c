#include "fmi3Functions.h"

/*
 * FMI 3.0 entry points of the Bus Simulation FMU.
 */

const char *fmi3GetVersion(void) {
    return fmi3Version;
}
