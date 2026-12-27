#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "config.h"

/*
 * Fuzzing of the reader of resources/fmu_bus.txt: any content is read without crash nor leak, and freed.
 */

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);


int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static char path[256];
    config_t config;
    FILE *fp;

    if (!path[0]) {
        const char *directory = getenv("TMPDIR");
        snprintf(path, sizeof(path), "%s/fmu_bus_fuzz_config_%ld.txt", directory ? directory : "/tmp",
                 (long)(uintptr_t)&config % 100000);
    }
    fp = fopen(path, "wb");
    if (!fp)
        return 0;
    if (size)
        fwrite(data, 1, size, fp);
    fclose(fp);

    if (config_read(&config, NULL, path) == 0) {
        double value;
        for (size_t i = 0; i < config.nb_parameters; i += 1)
            (void)config_parse_double(config.parameters[i].value, &value);
        config_free(&config);
    }
    remove(path);
    return 0;
}
