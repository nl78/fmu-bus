/* SPDX-License-Identifier: GPL-3.0-only AND LicenseRef-fmu-bus-runtime-exception (LICENSE.md, RUNTIME-EXCEPTION.md) */
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#   include <windows.h>
#endif

#include "config.h"

/*
 * Reading of resources/fmu_bus.txt. The lines starting with '#' are comments, but the first one: "# Version <N>".
 *
 *   # Version 1
 *   <instantiationToken>
 *   <bus type>
 *   <VR of the error input, or -1>
 *   <VR of the independent variable (time), or -1>
 *   <bus notifications: 0 or 1>
 *   <NB parameters>
 *   <NAME> <VALUE>                                                     (NB lines)
 *   <NB Boolean constants>
 *   <VR> <0|1>                                                         (NB lines)
 *   <NB Bus Terminals>
 *   <VR Rx_Data> <VR Rx_Clock> <VR Tx_Data> <VR Tx_Clock> <VR BusNotifications, or -1> <maxSize Rx_Data>
 *       <maxSize Tx_Data> <NAME>                                       (NB lines)
 */

typedef struct {
    const logger_t      *logger;
    FILE                *fp;
    char                *line;
    size_t              line_size;
    unsigned int        line_number;
    size_t              file_size;      /* bytes: bounds the numbers of entries */
} reader_t;


/* fopen() of a UTF-8 path (FMI 3.0 strings are UTF-8): on Windows, fopen() takes the code page of the process. */
FILE *config_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t wmode[8];
    wchar_t *wpath;
    FILE *fp;
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);

    if (length <= 0 || !MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, (int)(sizeof(wmode) / sizeof(wmode[0]))))
        return NULL;
    wpath = malloc((size_t)length * sizeof(*wpath));
    if (!wpath)
        return NULL;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, length);
    fp = _wfopen(wpath, wmode);
    free(wpath);
    return fp;
#else
    return fopen(path, mode);
#endif
}


static char *string_copy(const char *text) {
    const size_t size = strlen(text) + 1;
    char *copy = malloc(size);

    if (copy)
        memcpy(copy, text, size);
    return copy;
}


/* Next line, whatever its length, without its end of line. Return 0, or -1 at the end of the file or on error. */
static int read_raw_line(reader_t *reader) {
    size_t len = 0;

    reader->line[0] = '\0';
    while (fgets(reader->line + len, (int)(reader->line_size - len), reader->fp)) {
        const size_t added = strlen(reader->line + len);

        if (added == 0)
            return -1;                          /* a NUL character: not a text file */
        len += added;
        if (reader->line[len - 1] == '\n')
            break;
        if (len + 1 < reader->line_size)     /* last line, without '\n' */
            break;

        char *line = realloc(reader->line, 2 * reader->line_size);
        if (!line)
            return -1;
        reader->line = line;
        reader->line_size *= 2;
    }
    if (len == 0)
        return -1;
    reader->line_number += 1;

    if (reader->line[len - 1] == '\n')
        reader->line[--len] = '\0';
    if (len > 0 && reader->line[len - 1] == '\r')    /* file written on Windows */
        reader->line[--len] = '\0';

    return 0;
}


static int read_line(reader_t *reader) {
    do {
        if (read_raw_line(reader))
            return -1;
    } while (reader->line[0] == '#');

    return 0;
}


static int reader_error(reader_t *reader, const char *message) {
    const logger_t *logger = reader->logger;

    if (reader->line_number)
        LOGGER_ERROR("%s: line #%u: %s", CONFIG_FILENAME, reader->line_number, message);
    else
        LOGGER_ERROR("%s: %s", CONFIG_FILENAME, message);
    return -1;
}


static int parse_vr(const char *text, fmi3ValueReference *vr, char **end) {
    long long value;

    errno = 0;
    value = strtoll(text, end, 10);
    if (errno || *end == text)
        return -1;
    if (value == -1) {
        *vr = CONFIG_NO_VR;
        return 0;
    }
    if (value < 0 || value > 0xFFFFFFFFLL)
        return -1;
    *vr = (fmi3ValueReference)value;
    return 0;
}


static int parse_size(const char *text, size_t *size, char **end) {
    unsigned long long value;

    while (*text == ' ')
        text += 1;
    if (*text == '-')
        return -1;
    errno = 0;
    value = strtoull(text, end, 10);
    if (errno || *end == text)
        return -1;
    *size = (size_t)value;
    return 0;
}


static int read_parameter(reader_t *reader, config_parameter_t *parameter) {
    char *separator;

    if (read_line(reader))
        return reader_error(reader, "missing parameter.");
    separator = strchr(reader->line, ' ');
    if (!separator || separator == reader->line || separator[1] == '\0')
        return reader_error(reader, "expected '<NAME> <VALUE>'.");
    *separator = '\0';

    parameter->name = string_copy(reader->line);
    parameter->value = string_copy(separator + 1);
    if (!parameter->name || !parameter->value)
        return reader_error(reader, "cannot allocate memory.");
    return 0;
}


static int read_node(reader_t *reader, config_node_t *node) {
    char *text;

    if (read_line(reader))
        return reader_error(reader, "missing Bus Terminal.");
    text = reader->line;
    if (parse_vr(text, &node->vr_rx_data, &text) ||
        parse_vr(text, &node->vr_rx_clock, &text) ||
        parse_vr(text, &node->vr_tx_data, &text) ||
        parse_vr(text, &node->vr_tx_clock, &text) ||
        parse_vr(text, &node->vr_bus_notifications, &text) ||
        parse_size(text, &node->max_size_rx, &text) ||
        parse_size(text, &node->max_size_tx, &text) ||
        *text != ' ' || text[1] == '\0')
        return reader_error(reader, "expected '<VR Rx_Data> <VR Rx_Clock> <VR Tx_Data> <VR Tx_Clock> "
                                    "<VR BusNotifications> <maxSize Rx_Data> <maxSize Tx_Data> <NAME>'.");
    if (node->vr_rx_data == CONFIG_NO_VR || node->vr_rx_clock == CONFIG_NO_VR ||
        node->vr_tx_data == CONFIG_NO_VR || node->vr_tx_clock == CONFIG_NO_VR)
        return reader_error(reader, "every variable of a Bus Terminal needs a value reference.");

    node->name = string_copy(text + 1);
    if (!node->name)
        return reader_error(reader, "cannot allocate memory.");
    return 0;
}


static int read_count(reader_t *reader, size_t *count, const char *what) {
    char *end;

    if (read_line(reader) || parse_size(reader->line, count, &end) || *end != '\0') {
        char message[128];
        snprintf(message, sizeof(message), "expected the number of %s.", what);
        return reader_error(reader, message);
    }
    /* Each entry takes a line of 2 bytes at least: a larger number is not allocated. */
    if (*count > reader->file_size / 2) {
        char message[160];
        snprintf(message, sizeof(message), "%zu %s: more than the file can hold.", *count, what);
        *count = 0;
        return reader_error(reader, message);
    }
    return 0;
}


static int read_config(reader_t *reader, config_t *config) {
    static const char prefix[] = "# Version ";
    long version;
    char *end;

    if (read_raw_line(reader) || strncmp(reader->line, prefix, sizeof(prefix) - 1) != 0)
        return reader_error(reader, "missing '# Version <N>'.");
    errno = 0;
    version = strtol(reader->line + sizeof(prefix) - 1, &end, 10);
    if (errno || end == reader->line + sizeof(prefix) - 1 || *end != '\0')
        return reader_error(reader, "missing '# Version <N>'.");
    if (version != CONFIG_VERSION) {
        char message[128];
        snprintf(message, sizeof(message), "version %ld is not supported (expected %d).", version, CONFIG_VERSION);
        return reader_error(reader, message);
    }

    if (read_line(reader) || !(config->token = string_copy(reader->line)))
        return reader_error(reader, "missing instantiation token.");
    if (read_line(reader) || reader->line[0] == '\0' || !(config->bus_type = string_copy(reader->line)))
        return reader_error(reader, "missing bus type.");
    if (read_line(reader) || parse_vr(reader->line, &config->vr_error, &end) || *end != '\0')
        return reader_error(reader, "expected the value reference of the error input, or -1.");
    if (read_line(reader) || parse_vr(reader->line, &config->vr_time, &end) || *end != '\0')
        return reader_error(reader, "expected the value reference of the independent variable, or -1.");
    if (read_line(reader) || (strcmp(reader->line, "0") != 0 && strcmp(reader->line, "1") != 0))
        return reader_error(reader, "expected the bus notifications: 0 or 1.");
    config->bus_notifications = (reader->line[0] == '1');

    if (read_count(reader, &config->nb_parameters, "parameters"))
        return -1;
    if (config->nb_parameters) {
        config->parameters = calloc(config->nb_parameters, sizeof(*config->parameters));
        if (!config->parameters)
            return reader_error(reader, "cannot allocate memory.");
        for (size_t i = 0; i < config->nb_parameters; i += 1) {
            if (read_parameter(reader, &config->parameters[i]))
                return -1;
        }
    }

    if (read_count(reader, &config->nb_constants, "Boolean constants"))
        return -1;
    if (config->nb_constants) {
        config->constants = calloc(config->nb_constants, sizeof(*config->constants));
        if (!config->constants)
            return reader_error(reader, "cannot allocate memory.");
        for (size_t i = 0; i < config->nb_constants; i += 1) {
            if (read_line(reader) || parse_vr(reader->line, &config->constants[i].vr, &end) ||
                config->constants[i].vr == CONFIG_NO_VR || (strcmp(end, " 0") != 0 && strcmp(end, " 1") != 0))
                return reader_error(reader, "expected '<VR> <0|1>'.");
            config->constants[i].value = (end[1] == '1') ? fmi3True : fmi3False;
        }
    }

    if (read_count(reader, &config->nb_nodes, "Bus Terminals"))
        return -1;
    if (config->nb_nodes == 0)
        return reader_error(reader, "a bus needs at least one Bus Terminal.");
    config->nodes = calloc(config->nb_nodes, sizeof(*config->nodes));
    if (!config->nodes)
        return reader_error(reader, "cannot allocate memory.");
    for (size_t i = 0; i < config->nb_nodes; i += 1) {
        if (read_node(reader, &config->nodes[i]))
            return -1;
    }

    return 0;
}


int config_read(config_t *config, const logger_t *logger, const char *path) {
    reader_t reader;
    int status;

    memset(config, 0, sizeof(*config));
    memset(&reader, 0, sizeof(reader));
    reader.logger = logger;

    reader.fp = config_fopen(path, "rt");
    if (!reader.fp) {
        LOGGER_ERROR("Cannot open '%s'.", path);
        return -1;
    }
    if (fseek(reader.fp, 0, SEEK_END) == 0) {
        const long size = ftell(reader.fp);
        reader.file_size = (size > 0) ? (size_t)size : 0;
    }
    if (fseek(reader.fp, 0, SEEK_SET) != 0) {
        LOGGER_ERROR("Cannot read '%s'.", path);
        fclose(reader.fp);
        return -1;
    }
    reader.line_size = 256;
    reader.line = malloc(reader.line_size);
    if (!reader.line) {
        fclose(reader.fp);
        return reader_error(&reader, "cannot allocate memory.");
    }

    status = read_config(&reader, config);

    free(reader.line);
    fclose(reader.fp);
    if (status)
        config_free(config);
    return status;
}


int config_read_file(config_t *config, const logger_t *logger, const char *dirname) {
    const size_t len = strlen(dirname);
    const size_t size = len + sizeof(CONFIG_FILENAME) + 1;
    const char *separator = (len > 0 && dirname[len - 1] != '/' && dirname[len - 1] != '\\') ? "/" : "";
    char *path = malloc(size);
    int status;

    if (!path) {
        LOGGER_ERROR("Cannot allocate memory.");
        return -1;
    }
    snprintf(path, size, "%s%s%s", dirname, separator, CONFIG_FILENAME);

    status = config_read(config, logger, path);
    free(path);
    return status;
}


void config_free(config_t *config) {
    free(config->token);
    free(config->bus_type);
    for (size_t i = 0; config->parameters && i < config->nb_parameters; i += 1) {
        free(config->parameters[i].name);
        free(config->parameters[i].value);
    }
    free(config->parameters);
    free(config->constants);
    for (size_t i = 0; config->nodes && i < config->nb_nodes; i += 1)
        free(config->nodes[i].name);
    free(config->nodes);
    memset(config, 0, sizeof(*config));
}


const char *config_parameter(const config_t *config, const char *name) {
    for (size_t i = 0; i < config->nb_parameters; i += 1) {
        if (strcmp(config->parameters[i].name, name) == 0)
            return config->parameters[i].value;
    }
    return NULL;
}


/* The file uses a decimal dot, whereas strtod() uses the decimal point of the locale of the host, which an FMU must
   not change (FMI-3 §2.2.1): the text is converted on its way to it. */
int config_parse_double(const char *text, double *value) {
    const char point = localeconv()->decimal_point[0];
    char buffer[64];
    char *end;
    size_t len = strlen(text);

    if (len == 0 || len >= sizeof(buffer))
        return -1;
    for (size_t i = 0; i <= len; i += 1)
        buffer[i] = (text[i] == '.') ? point : text[i];

    errno = 0;
    *value = strtod(buffer, &end);
    if (errno || *end != '\0')
        return -1;
    return 0;
}
