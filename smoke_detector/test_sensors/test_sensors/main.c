/* Application layer: serial commands, CSV output, and sample scheduling.
 * Read main() first, then command(), sensors_sample(), and board_init().
 * Every sensor result carries validity; unavailable measurements print NA.
 */
#include "board.h"
#include "sensors.h"
#include "settings.h"
#include "sensor_graph.h"
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* Runtime settings and sensor discovery state. Configuration is RAM-only:
 * reset reloads settings.h, including disabled calibration and optical sweep. */
static test_config_t config;
static hdc_t hdc;
static bool streaming, bridging;
static uint32_t next_sample, wifi_baud = WIFI_BAUD_DEFAULT;
/* A command is accepted only after a full line arrives. Overlong lines are
 * discarded through the next newline so their suffix cannot become a command. */
static char line[128];
static size_t used;
static bool discard_line;

/* Identify say() as a printf-style function for the compiler. */
static void say(const char *format, ...)
    __attribute__((format(printf, 1, 2)));

/**
 * Function: say
 * Format and print a message to the PC console.
 *
 * Accepts printf-style arguments. Uses vsnprintf into a 256-byte stack buffer,
 * which limits output to 255 characters plus a terminator, then sends it
 * through board_console_write. Longer messages are truncated; this helper does
 * not allocate heap memory.
 */
static void say(const char *format, ...)
{
    char buffer[256];
    va_list args;
    va_start(args, format);
    (void)vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    board_console_write(buffer);
}
/**
 * Function: number
 * Print one CSV value or the unavailable marker.
 *
 * valid chooses whether to print the signed integer value or NA. This prevents
 * a failed sensor reading from appearing as a legitimate numerical zero.
 */
static void number(bool valid, int32_t value)
{ if (valid) say("%ld", (long)value); else board_console_write("NA"); }
/**
 * Function: header
 * Print the 17-column CSV field names.
 *
 * The column order exactly matches sample(). The header identifies units such
 * as centi-degrees, centi-percent RH, millivolts, centi-ppm, and the ratio
 * scaled by 1000.
 */
static void header(void)
{
    board_console_write("ms,acquire_ms,temp_cC,rh_cPct,co_raw,co_min,co_max,co_mV,co_cppm,"
        "dark_ir_raw,ir_raw,ir_delta_raw,dark_blue_raw,blue_raw,blue_delta_raw,"
        "blue_ir_x1000,flags_hex\r\n");
}
/**
 * Function: sample
 * Acquire one record and print it as CSV.
 *
 * Calls sensors_sample and prints its values in header order. Checks validity
 * separately for HDC, ADC statistics, calibrated CO, each optical difference,
 * and the combined ratio. Appends hexadecimal flags; this function does not
 * decide whether smoke or fire is present.
 */
static void sample(void)
{
    sample_t s;
    sensors_sample(&hdc, &config, &s);
    say("%lu,%lu,", (unsigned long)s.time_ms, (unsigned long)s.duration_ms);
    number(s.hdc_valid, s.temp_centi_c); board_console_write(",");
    number(s.hdc_valid, s.rh_centi_pct); board_console_write(",");
    number(s.co.valid, s.co.mean); board_console_write(",");
    number(s.co.valid, s.co.min); board_console_write(",");
    number(s.co.valid, s.co.max); board_console_write(",");
    number(s.co.valid, (int32_t)adc_millivolts(s.co.mean, config.vdda_mv)); board_console_write(",");
    number(s.co_ppm_valid, s.co_centi_ppm); board_console_write(",");
    number(s.dark_ir.valid, s.dark_ir.mean); board_console_write(",");
    number(s.ir.valid, s.ir.mean); board_console_write(",");
    number(s.dark_ir.valid && s.ir.valid, s.ir_delta); board_console_write(",");
    number(s.dark_blue.valid, s.dark_blue.mean); board_console_write(",");
    number(s.blue.valid, s.blue.mean); board_console_write(",");
    number(s.dark_blue.valid && s.blue.valid, s.blue_delta); board_console_write(",");
    number(s.ratio_valid, s.ratio_milli);
    say(",0x%03lX\r\n", (unsigned long)s.flags);
}
/**
 * Function: help
 * Display the command list and operating notes.
 *
 * Prints the accepted console commands, Ctrl+] bridge-exit key, initial LED
 * state, and RAM-only settings behavior. Call from the help command or once at
 * boot.
 */
static void help(void)
{
    board_console_write(
        "# Commands (Enter after each; CR, LF, or CRLF):\r\n"
        "# help | status | sample | stream on | stream off | period 100..60000\r\n"
        "# hdc | co | opt on | opt off | pulse ir | pulse blue | i2c recover\r\n"
        "# vdda 1800..3600 | cozero <mV> | cogain <signed_uV_per_ppm> | cal off\r\n"
        "# wifi on | wifi off | wifi baud 115200|1000000\r\n"
        "# wifi loop | wifi send <text> | wifi read | wifi bridge\r\n"
        "# Bridge exits with Ctrl+] (0x1D). Use 'sample' for one reading.\r\n"
        "# LEDs start OFF. Settings are RAM-only. Values NA are invalid/unavailable.\r\n");
}
/**
 * Function: status
 * Display the current configuration and accumulated errors.
 *
 * Takes an interrupt-safe counter snapshot and prints firmware version,
 * period, optical enable, reference voltage, HDC address, CO calibration, UART
 * state/rate, and error totals. Reported Wi-Fi state means local UART enabled,
 * not wireless association.
 */
static void status(void)
{
    board_counters_t c;
    board_counters(&c);
    say("# FW=%s clock=32000000 console=115200,8N1 period_ms=%lu opt=%u vdda_mV=%lu\r\n",
        FW_VERSION, (unsigned long)config.period_ms, config.optical_enabled, (unsigned long)config.vdda_mv);
    say("# hdc_found=%u addr=0x%02X CO_calibrated=%u zero_mV=%ld gain_uV_ppm=%ld\r\n",
        hdc.found, hdc.address, config.co_calibrated, (long)config.co_zero_mv, (long)config.co_gain_uv_ppm);
    say("# hdc_conversion_timeouts=%lu last_drdy=0x%02X\r\n",
        (unsigned long)hdc.conversion_timeouts,
        (unsigned)hdc.last_status);
    say("# wifi_uart=%u baud=%lu rx_overruns_pc=%lu rx_overruns_wifi=%lu uart_errors=%lu\r\n",
        board_wifi_enabled(), (unsigned long)wifi_baud, (unsigned long)c.console_overruns,
        (unsigned long)c.wifi_overruns, (unsigned long)c.uart_errors);
    say("# tx_timeouts=%lu i2c_errors=%lu adc_errors=%lu pulse_cutoffs=%lu\r\n",
        (unsigned long)c.tx_timeouts, (unsigned long)c.i2c_errors,
        (unsigned long)c.adc_errors, (unsigned long)c.pulse_cutoffs);
}
/**
 * Function: parse_number
 * Validate a decimal command argument and its bounds.
 *
 * s is a NUL-terminated number string; min/max are allowed inclusive limits;
 * out receives the parsed long on success. Rejects empty input, trailing
 * characters, out-of-range values, and LONG_MIN/LONG_MAX overflow sentinels.
 * strtol permits leading whitespace and a sign.
 */
static bool parse_number(const char *s, long min, long max, long *out)
{
    char *end;
    long value;
    if (!*s) return false;
    value = strtol(s, &end, 10);
    if (*end || value < min || value > max || value == LONG_MIN || value == LONG_MAX) return false;
    *out = value; return true;
}
/**
 * Function: show_adc
 * Print an ADC measurement in a readable diagnostic line.
 *
 * label names the measurement and s supplies mean/min/max/valid. Invalid
 * batches print ADC failed. Valid batches also show nominal millivolts and
 * NEAR_ADC_RAIL when extrema approach the 12-bit range limits.
 */
static void show_adc(const char *label, const adc_stats_t *s)
{
    if (!s->valid) { say("# %s ADC failed\r\n", label); return; }
    say("# %s raw=%u min=%u max=%u mV=%lu%s\r\n", label, s->mean, s->min, s->max,
        (unsigned long)adc_millivolts(s->mean, config.vdda_mv),
        s->min <= 8 || s->max >= 4087 ? " NEAR_ADC_RAIL" : "");
}
/**
 * Function: wifi_loop
 * Test exact UART echo with a known token.
 *
 * Discards old RX bytes, transmits the test string, and checks its exact
 * return within 500 ms. Reports mismatch, timeout, or pass. Requires a
 * physical PB2-PB3 loopback with the module disconnected, or module firmware
 * that echoes every byte. It is not a radio test.
 */
static void wifi_loop(void)
{
    static const char token[] = "MSPM0_LINK_TEST_5187\r\n";
    uint8_t c;
    size_t matched = 0;
    uint32_t start;
    while (board_wifi_get(&c)) { }
    for (size_t i = 0; i < sizeof token - 1; ++i)
        if (!board_wifi_put((uint8_t)token[i])) { say("# UART TX failed\r\n"); return; }
    start = board_millis();
    while ((uint32_t)(board_millis() - start) < 500u) {
        if (board_wifi_get(&c)) {
            if (c != (uint8_t)token[matched]) { say("# LOOP FAIL: received mismatch\r\n"); return; }
            if (++matched == sizeof token - 1) { say("# LOOP PASS: exact UART echo\r\n"); return; }
        }
    }
    say("# LOOP TIMEOUT: %u/%u bytes. Requires PB2-PB3 loopback OR module echo firmware.\r\n",
        (unsigned)matched, (unsigned)(sizeof token - 1));
}
static bool zero_entered = CO_CALIBRATED_DEFAULT != 0;
static bool gain_entered = CO_CALIBRATED_DEFAULT != 0 && CO_GAIN_UV_PER_PPM_DEFAULT != 0;
/**
 * Function: command
 * Interpret and execute one complete console command.
 *
 * cmd is the NUL-terminated line assembled by main. Routes sensor tests,
 * streaming, pulse controls, calibration, I2C recovery, and Wi-Fi UART
 * operations. Validates numeric ranges, clears calibration when reference
 * voltage changes, and tracks whether both zero and gain were supplied.
 * Unknown commands produce a help hint.
 */
static void command(char *cmd)
{
    long value;
    if (sensor_graph_command(cmd, &config)) return;
    // Keep sensor settings fixed during the capture.
    if (sensor_graph_active() && strcmp(cmd, "status") != 0 &&
        strcmp(cmd, "help") != 0) {
        board_console_write(
            "# Graph in progress. Type graph cancel before running this command.\r\n");
        return;
    }
    if (!strcmp(cmd, "help")) help();
    else if (!strcmp(cmd, "status")) status();
    else if (!strcmp(cmd, "sample")) { header(); sample(); }
    else if (!strcmp(cmd, "stream on")) { header(); streaming = true; next_sample = board_millis(); }
    else if (!strcmp(cmd, "stream off")) { streaming = false; board_light(LIGHT_OFF); say("# stream off\r\n"); }
    else if (!strncmp(cmd, "period ", 7) && parse_number(cmd + 7, 100, 60000, &value)) {
        config.period_ms = (uint32_t)value; next_sample = board_millis() + config.period_ms;
        say("# period_ms=%ld\r\n", value);
    } else if (!strcmp(cmd, "hdc")) {
        int32_t t, r;
        if (hdc_measure(&hdc, &t, &r)) {
        /* t is Celsius × 100. Convert to Fahrenheit × 100. */
        int32_t temp_cF = (t * 9 + (t >= 0 ? 2 : -2)) / 5 + 3200;

        say("# HDC addr=0x%02X manufacturer=0x%04X device=0x%04X "
            "temp_cF=%ld rh_cPct=%ld\r\n",
            (unsigned)hdc.address,
            (unsigned)hdc.manufacturer,
            (unsigned)hdc.device,
            (long)temp_cF,
            (long)r);
        }
        else say("# HDC FAIL: check 3V3/GND, PA8 SDA, PA9 SCL, pullups, ADDR 0x40/0x41\r\n");
    } else if (!strcmp(cmd, "co")) {
        adc_stats_t s; int32_t ppm;
        (void)adc_measure(ADC_CO, ADC_AVERAGE_SAMPLES, 0, &s);
        show_adc("CO", &s);
        if (co_convert(&s, &config, &ppm)) say("# CO_cppm=%ld\r\n", (long)ppm);
        else say("# CO_cppm=NA; requires valid, unsaturated ADC and measured zero/gain\r\n");
    } else if (!strcmp(cmd, "opt on")) { config.optical_enabled = true; say("# optical enabled for samples\r\n"); }
    else if (!strcmp(cmd, "opt off")) { config.optical_enabled = false; board_light(LIGHT_OFF); say("# optical disabled\r\n"); }
    else if (!strcmp(cmd, "pulse ir") || !strcmp(cmd, "pulse blue")) {
        adc_stats_t dark, lit;
        bool ok = optical_measure(!strcmp(cmd, "pulse ir") ? LIGHT_IR : LIGHT_BLUE, &dark, &lit);
        show_adc("dark", &dark); show_adc("lit", &lit);
        if (ok) say("# signed_delta_raw=%ld\r\n", (long)((int32_t)lit.mean - dark.mean));
        else say("# optical sample failed or pulse cutoff occurred\r\n");
    } else if (!strcmp(cmd, "i2c recover")) {
        hdc.found = false;
        say("# I2C bus recovery %s\r\n", board_i2c_recover() ? "OK" : "FAILED (line remains low)");
    } else if (!strncmp(cmd, "vdda ", 5) && parse_number(cmd + 5, 1800, 3600, &value)) {
        config.vdda_mv = (uint32_t)value; config.co_calibrated = false;
        zero_entered = gain_entered = false;
        say("# vdda_mV=%ld; CO calibration cleared: re-enter zero and gain\r\n", value);
    } else if (!strncmp(cmd, "cozero ", 7) && parse_number(cmd + 7, 0, (long)config.vdda_mv, &value)) {
        config.co_zero_mv = (int32_t)value; zero_entered = true;
        config.co_calibrated = zero_entered && gain_entered;
        say("# zero_mV=%ld calibrated=%u (RAM only)\r\n", value, config.co_calibrated);
    } else if (!strncmp(cmd, "cogain ", 7) && parse_number(cmd + 7, -1000000, 1000000, &value) && value != 0) {
        config.co_gain_uv_ppm = (int32_t)value; gain_entered = true;
        config.co_calibrated = zero_entered && gain_entered;
        say("# signed_gain_uV_per_ppm=%ld calibrated=%u (RAM only)\r\n", value, config.co_calibrated);
    } else if (!strcmp(cmd, "cal off")) {
        config.co_calibrated = false; zero_entered = gain_entered = false; say("# CO calibration disabled\r\n");
    } else if (!strcmp(cmd, "wifi on")) {
        board_wifi_enable(true, wifi_baud); say("# CC3220 UART enabled; no Wi-Fi connection implied\r\n");
    } else if (!strcmp(cmd, "wifi off")) {
        board_wifi_enable(false, wifi_baud); say("# CC3220 UART pins disconnected\r\n");
    } else if (!strncmp(cmd, "wifi baud ", 10) && parse_number(cmd + 10, 115200, 1000000, &value)
                && (value == 115200 || value == 1000000)) {
        wifi_baud = (uint32_t)value;
        if (board_wifi_enabled()) board_wifi_enable(true, wifi_baud);
        say("# wifi_baud=%lu\r\n", (unsigned long)wifi_baud);
    } else if (!strncmp(cmd, "wifi ", 5) && !board_wifi_enabled()) say("# Run wifi on after powering and wiring module\r\n");
    else if (!strcmp(cmd, "wifi loop")) wifi_loop();
    else if (!strncmp(cmd, "wifi send ", 10)) {
        const char *p = cmd + 10; bool ok = true;
        while (*p && ok) ok = board_wifi_put((uint8_t)*p++);
        if (ok) ok = board_wifi_put('\r') && board_wifi_put('\n');
        say("# UART send %s\r\n", ok ? "queued" : "failed");
    } else if (!strcmp(cmd, "wifi read")) {
        uint8_t c; unsigned n = 0;
        board_console_write("# WIFI_RX_HEX:");
        while (n < 255u && board_wifi_get(&c)) { say(" %02X", c); ++n; }
        say(" (%u bytes)\r\n", n);
    } else if (!strcmp(cmd, "wifi bridge")) {
        streaming = false; board_light(LIGHT_OFF); bridging = true;
        say("# UART bridge; Ctrl+] exits. Use 115200 for sustained traffic.\r\n");
    } else say("# Invalid command/value. Type help.\r\n");
}

/**
 * Function: main
 * Initialize the application and run its cooperative control loop.
 *
 * Starts hardware, loads sensor defaults, and prints a banner. Continuously
 * processes bounded chunks of RX bytes, handles bridge mode or line editing,
 * discards damaged/overlong commands, retains optional button scheduling, schedules samples, and
 * calls the optional heartbeat API (inactive on this board). Interrupts keep time and receive UART data. This
 * firmware never returns from main.
 */
int main(void)
{
    uint32_t heartbeat_at = 0, button_changed = 0;
    bool button_raw = false, button_stable = false;
    uint32_t seen_console_overruns = 0, seen_uart_errors = 0;
    board_init(); sensors_default_config(&config);
    /* Direct call exposes the required integer formats to TI's tools. */
    char format_test[96];

    snprintf(format_test, sizeof format_test,
             "# FORMAT_TEST u=%u l=%lu x=%02X\r\n",
             123u, 456ul, 0x2Au);

    board_console_write(format_test);
    board_delay_ms(20);
    
    say("\r\n# MSPM0G5187 test modules FW %s\r\n", FW_VERSION);
    say("# PC_TX=PA10 PC_RX=PA11 HDC=PA8/9 CO=PA25 "
    "OPT=PB24 IR=PB4 BLUE=PB5\r\n");
    say("# LP-MSPM0G5187; hardware initialized through SysConfig.\r\n");
    say("# Bench acquisition firmware; no fire/CO alarm decisions or ML model.\r\n");
    help();
    for (;;) {
        uint8_t c;
        uint32_t now = board_millis();
        board_counters_t counts;
        board_counters(&counts);
        if (counts.console_overruns != seen_console_overruns || counts.uart_errors != seen_uart_errors) {
            seen_console_overruns = counts.console_overruns; seen_uart_errors = counts.uart_errors;
            discard_line = true; used = 0;
            if (!bridging) say("# UART RX error/overflow: discard input through next Enter\r\n");
        }
        /* Bound work per pass even with a continuously transmitting peer. */
        for (unsigned n = 0; n < 64u && board_console_get(&c); ++n) {
            if (bridging) {
                if (c == 0x1d) { bridging = false; used = 0; discard_line = false; say("\r\n# bridge ended\r\n"); }
                else (void)board_wifi_put(c);
            } else if (c == '\r' || c == '\n') {
                if (discard_line) { discard_line = false; used = 0; }
                else if (used) { line[used] = '\0'; command(line); used = 0; }
            } else if (!discard_line && (c == 8 || c == 127)) {
                if (used) --used;
            } else if (!discard_line && c >= 32 && c <= 126) {
                if (used < sizeof line - 1) line[used++] = (char)c;
                else { used = 0; discard_line = true; say("# command too long; discard through Enter\r\n"); }
            }
        }
        if (bridging) {
            for (unsigned n = 0; n < 64u && board_wifi_get(&c); ++n) (void)board_console_put(c);
        } else if (!sensor_graph_poll(&hdc, &config)) {
            bool pressed = board_button_pressed();
            if (pressed != button_raw) { button_raw = pressed; button_changed = now; }
            if (button_stable != button_raw && (uint32_t)(now - button_changed) >= 30u) {
                button_stable = button_raw;
                if (button_stable) { if (!streaming) header(); sample(); }
            }
            if (streaming && (int32_t)(now - next_sample) >= 0) {
                sample(); next_sample += config.period_ms;
                if ((int32_t)(board_millis() - next_sample) >= 0)
                    next_sample = board_millis() + config.period_ms; /* skip missed slots */
            }
        }
        if ((uint32_t)(now - heartbeat_at) >= 500u) { heartbeat_at = now; board_heartbeat(); }
        /* Do not sleep here: a queued RX byte must not wait for another IRQ. */
    }
}
