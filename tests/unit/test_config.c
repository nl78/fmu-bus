#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#   include <windows.h>
#endif

#include "config.h"

#include "test.h"

/*
 * Reading of resources/fmu_bus.txt.
 */

static int write_file(const char *path, const char *content) {
    FILE *fp = fopen(path, "wt");

    if (!fp)
        return -1;
    fputs(content, fp);
    fclose(fp);
    return 0;
}


int test_config_read(void) {
    config_t config;
    double value;

    TEST_ASSERT_EQUAL_INT(0, config_read_file(&config, NULL, TEST_DATA_DIR "/ideal"));
    TEST_ASSERT(strcmp(config.token, "{test-ideal}") == 0);
    TEST_ASSERT(strcmp(config.bus_type, "IDEAL") == 0);
    TEST_ASSERT_EQUAL_INT(100, config.vr_error);
    TEST_ASSERT_EQUAL_INT(99, config.vr_time);
    TEST_ASSERT_EQUAL_INT(3, config.nb_nodes);
    TEST_ASSERT(strcmp(config.nodes[0].name, "Node 1") == 0);     /* the name ends the line: it may hold spaces */
    TEST_ASSERT_EQUAL_INT(11, config.nodes[2].vr_tx_clock);
    TEST_ASSERT_EQUAL_INT(16, config.nodes[2].max_size_tx);
    TEST_ASSERT(config_parameter(&config, "MISSING") == NULL);
    TEST_ASSERT_EQUAL_INT(0, config_parse_double(config_parameter(&config, "SOME_PARAMETER"), &value));
    TEST_ASSERT(value == 1.5);

    config_free(&config);
    return 0;
}


int test_config_malformed(void) {
    static const char *const contents[] = {
        "",                                                                     /* empty */
        "# Version 2\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n1\n0 1 2 3 -1 8 8 N\n",          /* unknown version */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n1\nNOVALUE\n0\n1\n0 1 2 3 -1 8 8 N\n", /* parameter without value */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n0\n",                           /* no Bus Terminal */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n2\n0 1 2 3 -1 8 8 N\n",          /* missing Bus Terminal */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n1\n0 1 2 3 -1 8 N\n",            /* missing maxSize */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n1\n0 -1 2 3 -1 8 8 N\n",         /* missing value reference */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n1\n0 1 2 3 -1 -8 8 N\n",         /* negative maxSize */
        "# Version 1\n{t}\nIDEAL\nX\n-1\n1\n0\n0\n1\n0 1 2 3 -1 8 8 N\n",           /* error input */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n1\n5 2\n1\n0 1 2 3 -1 8 8 N\n",    /* constant neither 0 nor 1 */
        };
    const char *path = TEST_BINARY_DIR "/malformed_fmu_bus.txt";

    for (size_t i = 0; i < sizeof(contents) / sizeof(contents[0]); i += 1) {
        config_t config;

        TEST_ASSERT_EQUAL_INT(0, write_file(path, contents[i]));
        if (config_read(&config, NULL, path) != -1) {
            fprintf(stderr, "content #%zu was accepted\n", i);
            config_free(&config);
            return 1;
        }
    }

    /* Windows end of lines and comments between the lines */
    {
        config_t config;

        TEST_ASSERT_EQUAL_INT(0, write_file(path, "# Version 1\r\n# token\r\n{t}\r\nIDEAL\r\n-1\r\n-1\r\n0\r\n0\r\n0\r\n1\r\n"
                                                  "# nodes\r\n0 1 2 3 -1 8 8 N\r\n"));
        TEST_ASSERT_EQUAL_INT(0, config_read(&config, NULL, path));
        TEST_ASSERT(strcmp(config.nodes[0].name, "N") == 0);
        TEST_ASSERT(config.vr_error == CONFIG_NO_VR);
        config_free(&config);
    }
    return 0;
}


/* A resource path with non-ASCII characters, in UTF-8 as FMI 3.0 gives it. The file is written with the wide API of
   Windows, independently of config_fopen(). */
int test_config_utf8_path(void) {
    static const char content[] = "# Version 1\n{t}\nIDEAL\n-1\n-1\n0\n0\n0\n1\n0 1 2 3 -1 8 8 N\n";
    const char *path = TEST_BINARY_DIR "/config-\xC3\xA9t\xC3\xA9-\xE2\x82\xAC.txt";    /* "config-été-€.txt" */
    config_t config;
    FILE *fp;

#ifdef _WIN32
    wchar_t wpath[1024];
    TEST_ASSERT(MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024) > 0);
    fp = _wfopen(wpath, L"wt");
#else
    fp = fopen(path, "wt");
#endif
    TEST_ASSERT(fp != NULL);
    fputs(content, fp);
    fclose(fp);

    TEST_ASSERT_EQUAL_INT(0, config_read(&config, NULL, path));
    TEST_ASSERT(strcmp(config.token, "{t}") == 0);
    config_free(&config);
    return 0;
}


/* A NUL character at the start of a line (found by tests/fuzz/fuzz_config.c): an error, not a read before the line. */
int test_config_nul_character(void) {
    static const char content[] = "# Version 1\n\0{t}\nIDEAL\n";
    const char *path = TEST_BINARY_DIR "/nul_fmu_bus.txt";
    config_t config;
    FILE *fp = fopen(path, "wb");

    TEST_ASSERT(fp != NULL);
    fwrite(content, 1, sizeof(content) - 1, fp);
    fclose(fp);
    TEST_ASSERT_EQUAL_INT(-1, config_read(&config, NULL, path));
    return 0;
}


/* A number of entries larger than the file can hold (found by the libFuzzer target fuzz_config): an error, before
   any allocation of that size. */
int test_config_huge_count(void) {
    static const char *const contents[] = {
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n99999999999999\n",                                   /* parameters */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n99999999999999\n",                                /* constants */
        "# Version 1\n{t}\nIDEAL\n-1\n-1\n1\n0\n0\n18446744073709551615\n0 1 2 3 -1 8 8 N\n",     /* Bus Terminals */
    };
    const char *path = TEST_BINARY_DIR "/huge_fmu_bus.txt";

    for (size_t i = 0; i < sizeof(contents) / sizeof(contents[0]); i += 1) {
        config_t config;

        TEST_ASSERT_EQUAL_INT(0, write_file(path, contents[i]));
        TEST_ASSERT_EQUAL_INT(-1, config_read(&config, NULL, path));
    }
    return 0;
}
