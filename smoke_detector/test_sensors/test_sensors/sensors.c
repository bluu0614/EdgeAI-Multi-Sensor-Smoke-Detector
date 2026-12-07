/* Sensor layer: HDC register protocol, ADC averaging, calibrated CO conversion,
 * and optical dark subtraction. All physical I/O is requested through board.h.
 * Integer scaling avoids floating-point formatting in the MCU console.
 */
#include "sensors.h"
#include "settings.h"
#include <string.h>
#include <limits.h>

/**
 * Function: hdc_read
 * Read bytes beginning at an HDC register.
 *
 * Writes the one-byte register pointer, then performs a separate I2C read with
 * a STOP between transfers. address is 0x40 or 0x41, reg selects the register,
 * and data is writable storage of n bytes (1..4 here). Returns true only if
 * both transactions succeed.
 */
static bool hdc_read(uint8_t address, uint8_t reg, uint8_t *data, size_t n)
{
    return board_i2c_write(address, &reg, 1) && board_i2c_read(address, data, n);
}
/**
 * Function: hdc_write
 * Write one HDC configuration register.
 *
 * Builds a two-byte message containing the register address followed by its
 * value. Returns the result of the I2C transaction. Used for software reset,
 * one-shot setup, and measurement triggering.
 */
static bool hdc_write(uint8_t address, uint8_t reg, uint8_t value)
{
    uint8_t bytes[2] = { reg, value };
    return board_i2c_write(address, bytes, sizeof bytes);
}
/**
 * Function: le16
 * Combine two little-endian bytes into a 16-bit value.
 *
 * p[0] is the low byte and p[1] is the high byte. Used for HDC identification
 * and measurement registers. The input buffer must contain at least two bytes.
 */
static uint16_t le16(const uint8_t *p)
{ return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8); }

/**
 * Function: sensors_default_config
 * Load the editable defaults into the runtime configuration.
 *
 * c must point to a test_config_t. Copies supply voltage, sample period, and
 * optional CO calibration from settings.h; enables calibration only if
 * configured with nonzero gain. Starts automatic optical acquisition disabled.
 * Runtime command changes are RAM-only.
 */
void sensors_default_config(test_config_t *c)
{
    c->vdda_mv = ADC_VDDA_MV_DEFAULT;
    c->period_ms = STREAM_PERIOD_MS_DEFAULT;
    c->co_zero_mv = CO_ZERO_MV_DEFAULT;
    c->co_gain_uv_ppm = CO_GAIN_UV_PER_PPM_DEFAULT;
    c->co_calibrated = CO_CALIBRATED_DEFAULT && CO_GAIN_UV_PER_PPM_DEFAULT != 0;
    /* Every model input requires both IR and blue measurements. */
    c->optical_enabled = true;
}
/**
 * Function: hdc_temperature_centi
 * Convert HDC temperature to hundredths of a degree Celsius.
 *
 * raw is the unsigned 16-bit sensor result. Computes raw * 165 / 65536 - 40
 * degrees using scaled integer arithmetic and rounding. For example, return
 * value 2500 means 25.00 degrees C.
 */
int32_t hdc_temperature_centi(uint16_t raw)
{ return (int32_t)(((uint32_t)raw * 16500u + 32768u) / 65536u) - 4000; }
/**
 * Function: hdc_humidity_centi
 * Convert HDC humidity to hundredths of percent RH.
 *
 * raw is the unsigned 16-bit sensor result. Computes raw * 100 / 65536 percent
 * using scaled integer arithmetic and rounding. For example, return value 5000
 * means 50.00 percent RH.
 */
int32_t hdc_humidity_centi(uint16_t raw)
{ return (int32_t)(((uint32_t)raw * 10000u + 32768u) / 65536u); }
/**
 * Function: adc_millivolts
 * Convert a 12-bit ADC count to nominal millivolts.
 *
 * raw is 0..4095 and vdda_mv is the measured ADC supply/reference in mV. Uses
 * rounded raw * vdda_mv / 4095. This conversion assumes the firmware is using
 * VDDA/VSSA, not the internal 2.5 V reference.
 */
uint32_t adc_millivolts(uint16_t raw, uint32_t vdda_mv)
{ return ((uint32_t)raw * vdda_mv + 2047u) / 4095u; }
/**
 * Function: rail
 * Detect ADC samples near either end of the range.
 *
 * Returns true only for a valid sample whose minimum is at most 8 or maximum
 * is at least 4087. This conservative rail check rejects potentially clipped
 * data; these count thresholds are not calibrated sensor limits.
 */
static bool rail(const adc_stats_t *s)
{ return s->valid && (s->min <= 8u || s->max >= 4087u); }
/**
 * Function: co_convert
 * Convert CO front-end ADC data into hundredths of ppm.
 *
 * Requires valid unclipped ADC statistics, enabled calibration, and nonzero
 * signed gain in microvolts per ppm. Converts ADC mean to microvolts,
 * subtracts the measured zero, and divides by gain. Uses 64-bit intermediates
 * and rejects int32 overflow. Writes out only on success; negative values are
 * preserved for diagnosis.
 */
bool co_convert(const adc_stats_t *s, const test_config_t *c, int32_t *out)
{
    int64_t uv, value;
    if (!s->valid || rail(s) || !c->co_calibrated || c->co_gain_uv_ppm == 0) return false;
    uv = ((int64_t)s->mean * c->vdda_mv * 1000 + 2047) / 4095;
    value = ((uv - (int64_t)c->co_zero_mv * 1000) * 100) / c->co_gain_uv_ppm;
    if (value > INT32_MAX || value < INT32_MIN) return false;
    *out = (int32_t)value;
    return true; /* Preserve negative results; they expose zero/gain problems. */
}
/**
 * Function: optical_ratio
 * Calculate the blue-to-IR response ratio scaled by 1000.
 *
 * ir and blue are signed lit-minus-dark ADC differences. Requires both
 * responses to have the same sign and at least five counts of magnitude to
 * avoid unstable division near zero. Returns false when unsuitable; otherwise
 * writes blue * 1000 / ir. The five-count floor is numerical, not a measured
 * noise threshold.
 */
bool optical_ratio(int32_t ir, int32_t blue, int32_t *out)
{
    /* Use magnitudes only when both channels have the same response polarity.
     * Five counts is a numerical floor, not a measured noise specification. */
    if (!((ir >= 5 && blue >= 5) || (ir <= -5 && blue <= -5))) return false;
    *out = (int32_t)(((int64_t)blue * 1000) / ir);
    return true;
}
/**
 * Function: hdc_probe
 * Find and initialize a supported HDC sensor.
 *
 * Clears the hdc state, probes addresses 0x40 and 0x41, and checks
 * manufacturer 0x5449 and device 0x07D0. Resets a matching sensor and selects
 * one-shot operation with the heater off. Sets found only after successful
 * configuration. This shared ID does not distinguish HDC2021 from HDC2022.
 */
bool hdc_probe(hdc_t *hdc)
{
    uint8_t id[4];
    hdc->found = false;
    hdc->address = 0;
    hdc->manufacturer = 0;
    hdc->device = 0;
    for (uint8_t address = 0x40; address <= 0x41; ++address) {
        if (!hdc_read(address, 0xfc, id, sizeof id)) continue;
        if (le16(id) != 0x5449 || le16(id + 2) != 0x07d0) continue;
        hdc->address = address;
        hdc->manufacturer = le16(id);
        hdc->device = le16(id + 2);
        /* Known starting state: one-shot, heater OFF, no external interrupts.
         * Soft reset also removes offset/threshold state from an earlier run. */
        if (!hdc_write(address, 0x0e, 0x80)) continue;
        board_delay_ms(5);
        if (!hdc_write(address, 0x0e, 0x00) || !hdc_write(address, 0x07, 0x80) || !hdc_write(address, 0x0f, 0x00)) continue;
        hdc->found = true;
        return true;
    }
    return false;
}
/**
 * Function: hdc_measure
 * Trigger and read a fresh temperature/humidity conversion.
 *
 * Probes automatically if the sensor is not currently found. Clears stale
 * ready status, starts one-shot conversion, polls ready with a deadline, and
 * converts the four data bytes to centi-units. On failure clears found so a
 * later call can retry discovery. Output values are valid only on true.
 */
bool hdc_measure(hdc_t *hdc,
                 int32_t *temperature,
                 int32_t *humidity)
{
    uint8_t status = 0, bytes[4];
    uint32_t start;
    const char *reason;

    hdc->last_status = 0;

    reason = "# HDC probe/configuration failed\r\n";
    if (!hdc->found && !hdc_probe(hdc))
        goto fail;

    /* Clear previous data-ready status. */
    reason = "# HDC clear-ready read failed\r\n";
    if (!hdc_read(hdc->address, 0x04, &status, 1))
        goto fail;

    /* Trigger a fresh measurement. */
    reason = "# HDC trigger write failed\r\n";
    if (!hdc_write(hdc->address, 0x0F, 0x01))
        goto fail;

    start = board_millis();

    /* Allow conversion to complete before polling. */
    board_delay_ms(4u);

    while ((uint32_t)(board_millis() - start)
           < HDC_CONVERSION_TIMEOUT_MS) {

        reason = "# HDC status read failed\r\n";
        if (!hdc_read(hdc->address, 0x04, &status, 1))
            goto fail;

        hdc->last_status = status;

        if (status & 0x80u) {

            reason = "# HDC measurement read failed\r\n";
            if (!hdc_read(hdc->address, 0x00,
                          bytes, sizeof bytes))
                goto fail;

            *temperature =
                hdc_temperature_centi(le16(bytes));

            *humidity =
                hdc_humidity_centi(le16(bytes + 2));

            return true;
        }

        board_delay_ms(1u);
    }

    ++hdc->conversion_timeouts;
    reason = "# HDC conversion timeout (DRDY never observed)\r\n";

fail:
    hdc->found = false;
    board_console_write(reason);
    return false;
}
/**
 * Function: adc_measure
 * Collect ADC statistics from several conversions.
 *
 * input selects CO or optical; count must be 1..256; gap is the microsecond
 * delay between retained readings. Discards an initial conversion after input
 * selection, then records rounded mean, min, and max. out is cleared first and
 * valid becomes true only if the full batch succeeds.
 */
bool adc_measure(adc_input_t input, unsigned count, uint32_t gap, adc_stats_t *out)
{
    uint32_t sum = 0;
    uint16_t v;
    memset(out, 0, sizeof *out);
    if (!count || count > 256u) return false;
    out->min = 4095;
    /* Discard the first conversion after switching mux inputs. */
    if (!board_adc_read(input, &v)) return false;
    for (unsigned i = 0; i < count; ++i) {
        if (!board_adc_read(input, &v)) return false;
        if (v < out->min) out->min = v;
        if (v > out->max) out->max = v;
        sum += v;
        if (gap && i + 1 < count) board_delay_us(gap);
    }
    out->mean = (uint16_t)((sum + count / 2u) / count);
    out->valid = true;
    return true;
}
/**
 * Function: optical_measure
 * Measure a dark baseline and one illuminated response.
 *
 * light selects IR or blue. Starts with both LEDs off, waits for settling, and
 * averages dark ADC readings. Turns on the selected LED, waits, averages lit
 * readings, then always turns lights off. Returns false on ADC failure or
 * pulse cutoff; a cutoff explicitly invalidates the lit sample.
 */
bool optical_measure(light_t light, adc_stats_t *dark, adc_stats_t *lit)
{
    bool ok;
    memset(dark, 0, sizeof *dark); memset(lit, 0, sizeof *lit);
    board_light(LIGHT_OFF);
    board_delay_us(OPT_SETTLE_US);
    if (!adc_measure(ADC_OPT, OPT_AVERAGE_SAMPLES, OPT_SAMPLE_GAP_US, dark)) return false;
    board_light(light);
    board_delay_us(OPT_SETTLE_US);
    ok = adc_measure(ADC_OPT, OPT_AVERAGE_SAMPLES, OPT_SAMPLE_GAP_US, lit);
    board_light(LIGHT_OFF); /* Runs on successful AND failed ADC conversions. */
    if (board_light_timed_out()) { lit->valid = false; return false; }
    return ok;
}
/**
 * Function: sensors_sample
 * Acquire one complete sensor record and its validity flags.
 *
 * hdc retains discovery state; c supplies calibration and optical-enable
 * settings; s receives a cleared then populated record. Measures
 * temperature/RH and CO, then optionally separate dark/IR and dark/blue pairs.
 * Computes independent signed differences and a ratio only when valid. Records
 * timing and flags so missing, clipped, or uncalibrated data remain
 * identifiable.
 */
void sensors_sample(hdc_t *hdc, const test_config_t *c, sample_t *s)
{
    memset(s, 0, sizeof *s);
    s->time_ms = board_millis();
    board_light(LIGHT_OFF);
    s->hdc_valid = hdc_measure(hdc, &s->temp_centi_c, &s->rh_centi_pct);
    if (!s->hdc_valid) s->flags |= FLAG_HDC_FAIL;
    if (!adc_measure(ADC_CO, ADC_AVERAGE_SAMPLES, 0, &s->co)) s->flags |= FLAG_CO_FAIL;
    if (rail(&s->co)) s->flags |= FLAG_CO_RAIL;
    s->co_ppm_valid = co_convert(&s->co, c, &s->co_centi_ppm);
    if (!c->co_calibrated) s->flags |= FLAG_CO_UNCAL;
    if (c->optical_enabled) {
        bool ir_ok = optical_measure(LIGHT_IR, &s->dark_ir, &s->ir);
        if (board_light_timed_out()) s->flags |= FLAG_PULSE_CUTOFF;
        bool blue_ok = optical_measure(LIGHT_BLUE, &s->dark_blue, &s->blue);
        if (board_light_timed_out()) s->flags |= FLAG_PULSE_CUTOFF;
        if (!ir_ok || !blue_ok) s->flags |= FLAG_OPT_FAIL;
        if (rail(&s->dark_ir) || rail(&s->ir) || rail(&s->dark_blue) || rail(&s->blue))
            s->flags |= FLAG_OPT_RAIL;
        if (ir_ok) s->ir_delta = (int32_t)s->ir.mean - s->dark_ir.mean;
        if (blue_ok) s->blue_delta = (int32_t)s->blue.mean - s->dark_blue.mean;
        if (ir_ok && blue_ok) {
            if (!(s->flags & FLAG_OPT_RAIL))
                s->ratio_valid = optical_ratio(s->ir_delta, s->blue_delta, &s->ratio_milli);
        }
    } else s->flags |= FLAG_OPT_DISABLED;
    if (!s->ratio_valid) s->flags |= FLAG_RATIO_INVALID;
    s->duration_ms = board_millis() - s->time_ms;
}
