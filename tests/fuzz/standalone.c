#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * Driver of a fuzz target without libFuzzer (compilers without -fsanitize=fuzzer, CTest): the files given on the
 * command line, or <N> random inputs (default 2000) of a fixed seed.
 */

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);


int main(int argc, char *argv[]) {
    static uint8_t buffer[4096];
    unsigned long long state = 0x9E3779B97F4A7C15ull;
    long runs = 2000;

    if (argc > 1 && argv[1][0] != '-') {
        for (int i = 1; i < argc; i += 1) {
            FILE *fp = fopen(argv[i], "rb");
            size_t size;
            if (!fp)
                return 1;
            size = fread(buffer, 1, sizeof(buffer), fp);
            fclose(fp);
            LLVMFuzzerTestOneInput(buffer, size);
        }
        return 0;
    }
    if (argc > 2)
        runs = atol(argv[2]);       /* -runs <N> */
    for (long run = 0; run < runs; run += 1) {
        size_t size;
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        size = (size_t)(state % sizeof(buffer));
        for (size_t i = 0; i < size; i += 1) {
            state ^= state << 13; state ^= state >> 7; state ^= state << 17;
            buffer[i] = (uint8_t)(state >> 32);
        }
        LLVMFuzzerTestOneInput(buffer, size);
    }
    printf("%ld runs\n", runs);
    return 0;
}
