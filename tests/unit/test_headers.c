#include <string.h>

#include "fmi3Functions.h"
#include "fmi3LsBusUtilCan.h"
#include "fmi3LsBusUtilLin.h"
#include "fmi3LsBusUtilEthernet.h"
#include "fmi3LsBusUtilFlexRay.h"

#include "test.h"

/*
 * The copied headers compile together, and the runtime reports the FMI version.
 */

int test_headers_version(void) {
    TEST_ASSERT(strcmp(fmi3GetVersion(), "3.0") == 0);
    return 0;
}


int test_headers_ls_bus(void) {
    /* Every operation starts with the 4 bytes of the OP Code and the 4 bytes of its total length. */
    TEST_ASSERT_EQUAL_INT(8, sizeof(fmi3LsBusOperationHeader));
    return 0;
}
