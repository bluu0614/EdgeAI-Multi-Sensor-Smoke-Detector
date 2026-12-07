/* Bench-only 10-second sensor plots on the existing UART console.
 * The main loop services one scheduled reading at a time. SysTick remains
 * the timebase and the existing sensor drivers handle hardware and timeouts.
 */
#include "sensor_graph.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>

#define GRAPH_SECONDS    10u
#define GRAPH_STEP_MS    250u
#define GRAPH_WINDOW_MS  (GRAPH_SECONDS * 1000u)
#define GRAPH_SLOTS      (GRAPH_WINDOW_MS / GRAPH_STEP_MS)
#define GRAPH_COLUMNS    (GRAPH_SLOTS + 2u) /* Space for the final '10' label. */
#define GRAPH_ROWS       9u
#define VALUE_TEXT_SIZE  16u

typedef enum {
    FIELD_NONE,
    FIELD_CO_RAW, FIELD_CO_MIN, FIELD_CO_MAX, FIELD_CO_MV, FIELD_CO_PPM,
    FIELD_TEMP_C, FIELD_TEMP_F, FIELD_RH,
    FIELD_DARK_IR, FIELD_IR_RAW, FIELD_IR_DELTA,
    FIELD_DARK_BLUE, FIELD_BLUE_RAW, FIELD_BLUE_DELTA, FIELD_BLUE_IR,
    FIELD_COUNT
} graph_field_t;

/* A displayed value is an integer, or an integer scaled by 100 or 1000.
 * Using fixed point means the graph does not need floating-point printf. */
typedef struct {
    const char *name;
    const char *unit;
    unsigned decimals;
} graph_label_t;

static const graph_label_t labels[FIELD_COUNT] = {
    [FIELD_CO_RAW]     = { "co_raw",         "ADC counts", 0 },
    [FIELD_CO_MIN]     = { "co_min",         "ADC counts", 0 },
    [FIELD_CO_MAX]     = { "co_max",         "ADC counts", 0 },
    [FIELD_CO_MV]      = { "co_mv",          "mV",         0 },
    [FIELD_CO_PPM]     = { "co_ppm",         "ppm",        2 },
    [FIELD_TEMP_C]     = { "temp_c",         "deg C",      2 },
    [FIELD_TEMP_F]     = { "temp_f",         "deg F",      2 },
    [FIELD_RH]         = { "rh",             "% RH",       2 },
    [FIELD_DARK_IR]    = { "dark_ir_raw",    "ADC counts", 0 },
    [FIELD_IR_RAW]     = { "ir_raw",         "ADC counts", 0 },
    [FIELD_IR_DELTA]   = { "ir_delta_raw",   "ADC counts", 0 },
    [FIELD_DARK_BLUE]  = { "dark_blue_raw",  "ADC counts", 0 },
    [FIELD_BLUE_RAW]   = { "blue_raw",       "ADC counts", 0 },
    [FIELD_BLUE_DELTA] = { "blue_delta_raw", "ADC counts", 0 },
    [FIELD_BLUE_IR]    = { "blue_ir",        "ratio",      3 }
};

/* One point per time slot. The separate validity array distinguishes a real
 * zero from a conversion failure or a slot the main loop could not service. */
static struct {
    graph_field_t field;
    uint32_t started_ms;
    unsigned next_slot;
    int32_t values[GRAPH_SLOTS];
    bool valid[GRAPH_SLOTS];
} capture;

/** Match a trimmed argument to a lower-case name, ignoring ASCII case. */
static bool matches(const char *arg, size_t length, const char *name)
{
    if (length != strlen(name)) return false;
    for (size_t i = 0; i < length; ++i) {
        char ch = arg[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (ch != name[i]) return false;
    }
    return true;
}

/** Resolve a graph name or an equivalent CSV/console name to its field. */
static graph_field_t lookup_field(const char *arg, size_t length)
{
    static const struct { const char *name; graph_field_t field; } aliases[] = {
        { "co", FIELD_CO_RAW }, { "co_cppm", FIELD_CO_PPM },
        { "temp", FIELD_TEMP_C }, { "temp_cc", FIELD_TEMP_C },
        { "temperature", FIELD_TEMP_C }, { "temp_cf", FIELD_TEMP_F },
        { "humidity", FIELD_RH }, { "rh_cpct", FIELD_RH },
        { "ir_delta", FIELD_IR_DELTA }, { "blue_delta", FIELD_BLUE_DELTA },
        { "blue_ir_x1000", FIELD_BLUE_IR }
    };
    for (graph_field_t field = FIELD_CO_RAW; field < FIELD_COUNT; ++field) {
        if (matches(arg, length, labels[field].name)) return field;
    }
    for (size_t i = 0; i < sizeof aliases / sizeof aliases[0]; ++i) {
        if (matches(arg, length, aliases[i].name)) return aliases[i].field;
    }
    return FIELD_NONE;
}

/** Print graph usage without starting a capture or changing sensor settings. */
static void graph_help(void)
{
    board_console_write(
        "# graph <reading> | graph cancel\r\n"
        "# CO: co_raw, co_min, co_max, co_mv, co_ppm (needs calibration)\r\n"
        "# HDC: temp_c, temp_f, rh\r\n"
        "# Optical (run opt on first): dark_ir_raw, ir_raw, ir_delta_raw,\r\n"
        "#   dark_blue_raw, blue_raw, blue_delta_raw, blue_ir\r\n"
        "# Example: graph co_raw  (40 readings over 10 s)\r\n");
}

bool sensor_graph_active(void)
{
    return capture.field != FIELD_NONE;
}

/** Start a capture, print help, or cancel. Accept only the 'graph' namespace. */
bool sensor_graph_command(const char *cmd, const test_config_t *config)
{
    if (strncmp(cmd, "graph", 5) != 0 || (cmd[5] != '\0' && cmd[5] != ' '))
        return false;

    const char *arg = cmd + 5;
    while (*arg == ' ') ++arg;
    size_t length = strlen(arg);
    while (length && arg[length - 1u] == ' ') --length;

    if (!length || matches(arg, length, "help")) {
        graph_help();
        return true;
    }
    if (matches(arg, length, "cancel")) {
        if (sensor_graph_active()) {
            capture.field = FIELD_NONE;
            board_console_write("# Graph canceled.\r\n");
        } else {
            board_console_write("# No graph capture is running.\r\n");
        }
        return true;
    }
    if (sensor_graph_active()) {
        board_console_write("# Graph in progress. Type graph cancel to stop.\r\n");
        return true;
    }

    const graph_field_t field = lookup_field(arg, length);
    if (field == FIELD_NONE) {
        board_console_write("# Unknown reading. Type graph help.\r\n");
        return true;
    }
    if (field >= FIELD_DARK_IR && !config->optical_enabled) {
        board_console_write("# Optical graph requires opt on first.\r\n");
        return true;
    }
    if (field == FIELD_CO_PPM && (!config->co_calibrated || !config->co_gain_uv_ppm)) {
        board_console_write("# CO ppm requires measured zero and gain. Try graph co_raw or graph co_mv.\r\n");
        return true;
    }

    char message[112];
    (void)snprintf(message, sizeof message,
        "# Capturing %s for %lu s. Type graph cancel to stop.\r\n",
        labels[field].name, (unsigned long)GRAPH_SECONDS);
    board_console_write(message);
    memset(capture.valid, 0, sizeof capture.valid);
    capture.next_slot = 0;
    capture.started_ms = board_millis();
    capture.field = field;
    return true;
}

/** Acquire the same CO ADC batch used by the existing 'co' command. */
static bool read_co(graph_field_t field, const test_config_t *config, int32_t *out)
{
    adc_stats_t co;
    if (!adc_measure(ADC_CO, ADC_AVERAGE_SAMPLES, 0, &co)) return false;
    switch (field) {
    case FIELD_CO_MIN: *out = co.min; return true;
    case FIELD_CO_MAX: *out = co.max; return true;
    case FIELD_CO_MV:  *out = (int32_t)adc_millivolts(co.mean, config->vdda_mv); return true;
    case FIELD_CO_PPM: return co_convert(&co, config, out);
    default:           *out = co.mean; return true;
    }
}

/** Trigger one fresh HDC reading and return the requested component. */
static bool read_hdc(graph_field_t field, hdc_t *hdc, int32_t *out)
{
    int32_t temperature, humidity;
    if (!hdc_measure(hdc, &temperature, &humidity)) return false;
    if (field == FIELD_RH) *out = humidity;
    else if (field == FIELD_TEMP_F) {
        /* C x 100 to F x 100, rounding the signed C * 9 / 5 term. */
        *out = (temperature * 9 + (temperature < 0 ? -2 : 2)) / 5 + 3200;
    } else *out = temperature;
    return true;
}

/** Keep the same near-rail exclusion that the CSV ratio uses. */
static bool ratio_input_valid(const adc_stats_t *stats)
{
    return stats->valid && stats->min > 8u && stats->max < 4087u;
}

/** Measure optical dark, lit, lit-minus-dark, or the two-color ratio.
 * For a dark-only plot the LEDs stay off. Lit plots use the existing driver,
 * including its settling delays and LED cutoff checks. */
static bool read_optical(graph_field_t field, int32_t *out)
{
    adc_stats_t dark, lit;
    if (field == FIELD_DARK_IR || field == FIELD_DARK_BLUE) {
        board_light(LIGHT_OFF);
        board_delay_us(OPT_SETTLE_US);
        if (!adc_measure(ADC_OPT, OPT_AVERAGE_SAMPLES, OPT_SAMPLE_GAP_US, &dark)) return false;
        *out = dark.mean;
        return true;
    }
    if (field == FIELD_BLUE_IR) {
        adc_stats_t blue_dark, blue;
        if (!optical_measure(LIGHT_IR, &dark, &lit) ||
            !optical_measure(LIGHT_BLUE, &blue_dark, &blue) ||
            !ratio_input_valid(&dark) || !ratio_input_valid(&lit) ||
            !ratio_input_valid(&blue_dark) || !ratio_input_valid(&blue)) return false;
        return optical_ratio((int32_t)lit.mean - dark.mean,
                             (int32_t)blue.mean - blue_dark.mean, out);
    }
    const light_t light = field == FIELD_IR_RAW || field == FIELD_IR_DELTA ? LIGHT_IR : LIGHT_BLUE;
    if (!optical_measure(light, &dark, &lit)) return false;
    *out = field == FIELD_IR_RAW || field == FIELD_BLUE_RAW ?
        (int32_t)lit.mean : (int32_t)lit.mean - dark.mean;
    return true;
}

/** Read only the sensor needed for the selected plot. */
static bool read_value(graph_field_t field, hdc_t *hdc, const test_config_t *config, int32_t *out)
{
    if (field <= FIELD_CO_PPM) return read_co(field, config, out);
    if (field <= FIELD_RH) return read_hdc(field, hdc, out);
    return config->optical_enabled && read_optical(field, out);
}

/** Format signed integer or fixed-point sensor values for axis labels. */
static void format_value(char text[VALUE_TEXT_SIZE], int32_t value, unsigned decimals)
{
    if (!decimals) {
        (void)snprintf(text, VALUE_TEXT_SIZE, "%ld", (long)value);
        return;
    }
    const uint32_t magnitude = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
    const uint32_t scale = decimals == 2u ? 100u : 1000u;
    (void)snprintf(text, VALUE_TEXT_SIZE, decimals == 2u ? "%s%lu.%02lu" : "%s%lu.%03lu",
        value < 0 ? "-" : "", (unsigned long)(magnitude / scale), (unsigned long)(magnitude % scale));
}

/** Send an aligned plot row. '# ' keeps it distinct from regular CSV data. */
static void write_row(const char *label, char edge, const char *columns)
{
    char line[GRAPH_COLUMNS + 20u];
    (void)snprintf(line, sizeof line, "# %11s %c%s\r\n", label, edge, columns);
    board_console_write(line);
}

/** Draw a 0..10 second axis and show where any readings were missed. */
static void draw_time_axis(char columns[GRAPH_COLUMNS + 1u], unsigned valid_count)
{
    if (valid_count != GRAPH_SLOTS) {
        memset(columns, ' ', GRAPH_COLUMNS);
        for (unsigned i = 0; i < GRAPH_SLOTS; ++i) {
            if (!capture.valid[i]) columns[i] = 'x';
        }
        write_row("missing", '|', columns);
    }

    memset(columns, '-', GRAPH_SLOTS + 1u);
    columns[GRAPH_SLOTS + 1u] = ' ';
    for (unsigned sec = 0; sec <= GRAPH_SECONDS; sec += 2u)
        columns[sec * 1000u / GRAPH_STEP_MS] = '+';
    write_row("", ' ', columns);

    memset(columns, ' ', GRAPH_COLUMNS);
    for (unsigned sec = 0; sec <= GRAPH_SECONDS; sec += 2u) {
        unsigned col = sec * 1000u / GRAPH_STEP_MS;
        if (sec >= 10u) columns[col++] = (char)('0' + sec / 10u);
        columns[col] = (char)('0' + sec % 10u);
    }
    write_row("time (s)", ' ', columns);
}

/** Auto-scale to the observed min/max and plot one column per time slot. */
static void render_graph(graph_field_t field)
{
    const graph_label_t *label = &labels[field];
    int32_t low = INT32_MAX, high = INT32_MIN;
    unsigned valid_count = 0;
    for (unsigned i = 0; i < GRAPH_SLOTS; ++i) {
        if (!capture.valid[i]) continue;
        if (capture.values[i] < low) low = capture.values[i];
        if (capture.values[i] > high) high = capture.values[i];
        ++valid_count;
    }

    char message[112];
    if (!valid_count) {
        (void)snprintf(message, sizeof message,
            "# %s: no valid readings (0/%lu). Check the sensor and status.\r\n",
            label->name, (unsigned long)GRAPH_SLOTS);
        board_console_write(message);
        return;
    }

    char min_text[VALUE_TEXT_SIZE], max_text[VALUE_TEXT_SIZE];
    format_value(min_text, low, label->decimals);
    format_value(max_text, high, label->decimals);
    (void)snprintf(message, sizeof message, "# %s [%s] | min=%s max=%s | %lu/%lu valid\r\n",
        label->name, label->unit, min_text, max_text, (unsigned long)valid_count, (unsigned long)GRAPH_SLOTS);
    board_console_write(message);

    const int64_t span = (int64_t)high - low;
    /* For a span of a few counts, use exactly one row per possible value. */
    const unsigned rows = span < GRAPH_ROWS ? (unsigned)span + 1u : GRAPH_ROWS;
    unsigned char point_rows[GRAPH_SLOTS];
    for (unsigned i = 0; i < GRAPH_SLOTS; ++i) {
        point_rows[i] = (unsigned char)rows; /* Outside the plot: no valid point. */
        if (!capture.valid[i]) continue;
        if (!span) point_rows[i] = 0;
        else {
            /* Use wide intermediates so extreme signed values also fit. */
            const int64_t distance = (int64_t)high - capture.values[i];
            point_rows[i] = (unsigned char)((distance * (rows - 1u) + span / 2) / span);
        }
    }

    char columns[GRAPH_COLUMNS + 1u], tick[VALUE_TEXT_SIZE];
    columns[GRAPH_COLUMNS] = '\0';
    for (unsigned row = 0; row < rows; ++row) {
        memset(columns, ' ', GRAPH_COLUMNS);
        for (unsigned i = 0; i < GRAPH_SLOTS; ++i) {
            if (point_rows[i] == row) columns[i] = '*';
        }
        const char *row_label = "";
        if (row == 0u) row_label = max_text;
        else if (row == rows - 1u) row_label = min_text;
        else if (span < GRAPH_ROWS) {
            format_value(tick, (int32_t)((int64_t)high - row), label->decimals);
            row_label = tick;
        } else if (row == rows / 2u && span % 2 == 0) {
            format_value(tick, (int32_t)((int64_t)low + span / 2), label->decimals);
            row_label = tick;
        }
        write_row(row_label, '|', columns);
    }
    draw_time_axis(columns, valid_count);
}

/** Service the current time slot or show the graph once the window ends.
 * No 10-second blocking delay: the caller can still handle UART input between
 * samples. Unsigned elapsed time also works when SysTick wraps at 2^32 ms. */
bool sensor_graph_poll(hdc_t *hdc, const test_config_t *config)
{
    const graph_field_t field = capture.field;
    if (field == FIELD_NONE) return false;

    const uint32_t elapsed = board_millis() - capture.started_ms;
    if (elapsed >= GRAPH_WINDOW_MS) {
        capture.field = FIELD_NONE;
        render_graph(field);
        return true;
    }

    const unsigned slot = (unsigned)(elapsed / GRAPH_STEP_MS);
    if (slot >= capture.next_slot) {
        int32_t value;
        /* Skip any expired slots. Do not back-fill them with late readings. */
        capture.next_slot = slot + 1u;
        if (read_value(field, hdc, config, &value) &&
            (uint32_t)(board_millis() - capture.started_ms) < GRAPH_WINDOW_MS) {
            capture.values[slot] = value;
            capture.valid[slot] = true;
        }
    }
    return true;
}
