#include <stdio.h>
#include <string.h>

#include "test.h"

/*
 * Runner of the native tests: runs every test, or only the one named on the command line.
 */

static const struct {
    const char          *name;
    test_function_t     function;
} tests[] = {
    { "headers_version",    test_headers_version },
    { "headers_ls_bus",     test_headers_ls_bus },
    { "scheduler_order",    test_scheduler_order },
    { "scheduler_overflow", test_scheduler_overflow },
    { "scheduler_timers",   test_scheduler_timers },
    { "config_read",        test_config_read },
    { "config_malformed",   test_config_malformed },
    { "bus_instantiate",    test_bus_instantiate },
    { "bus_ideal_delivery", test_bus_ideal_delivery },
    { "bus_format_error",   test_bus_format_error },
    { "bus_tx_overflow",    test_bus_tx_overflow },
    { "bus_reset",          test_bus_reset },
};


int main(int argc, char *argv[]) {
    const char *only = (argc > 1) ? argv[1] : NULL;
    int failures = 0;
    int runs = 0;

    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i += 1) {
        if (only && strcmp(only, tests[i].name) != 0)
            continue;
        runs += 1;
        if (tests[i].function()) {
            fprintf(stderr, "FAILED: %s\n", tests[i].name);
            failures += 1;
        } else
            printf("passed: %s\n", tests[i].name);
    }

    if (only && runs == 0) {
        fprintf(stderr, "Unknown test: %s\n", only);
        return 2;
    }
    printf("%d test(s), %d failure(s)\n", runs, failures);
    return failures ? 1 : 0;
}
