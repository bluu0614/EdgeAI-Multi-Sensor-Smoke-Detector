#ifndef SENSORS_H
#define SENSORS_H
#include "board.h"

/* Bit flags combine with OR; a zero reading alone never signals validity. */
enum {
    FLAG_HDC_FAIL = 1u << 0,
    FLAG_CO_FAIL = 1u << 1,
    FLAG_OPT_FAIL = 1u << 2,
    FLAG_CO_RAIL = 1u << 3,
    FLAG_OPT_RAIL = 1u << 4,
    FLAG_CO_UNCAL = 1u << 5,
    FLAG_OPT_DISABLED = 1u << 6,
    FLAG_RATIO_INVALID = 1u << 7,
    FLAG_PULSE_CUTOFF = 1u << 8
};
typedef struct {
    uint16_t mean, min, max; /* 12-bit ADC counts, 0..4095. */
    bool valid; /* All requested conversions completed successfully. */
} adc_stats_t;
typedef struct {
    uint8_t address;
    uint16_t manufacturer, device;
    bool found;

    uint32_t conversion_timeouts;
    uint8_t last_status;
} hdc_t;
typedef struct {
    uint32_t vdda_mv, period_ms; /* Measured reference mV; streaming interval ms. */
    int32_t co_zero_mv, co_gain_uv_ppm; /* Measured zero mV and signed uV/ppm. */
    bool co_calibrated, optical_enabled;
} test_config_t;
typedef struct {
    uint32_t time_ms, duration_ms, flags;
    bool hdc_valid, co_ppm_valid, ratio_valid;
    int32_t temp_centi_c, rh_centi_pct, co_centi_ppm; /* Value x 100. */
    adc_stats_t co, dark_ir, ir, dark_blue, blue;
    int32_t ir_delta, blue_delta, ratio_milli; /* Lit-dark counts; blue/IR x 1000. */
} sample_t;

/* Load the editable defaults into the runtime configuration. */
void sensors_default_config(test_config_t *config);
/* Convert HDC temperature to hundredths of a degree Celsius. */
int32_t hdc_temperature_centi(uint16_t raw);
/* Convert HDC humidity to hundredths of percent RH. */
int32_t hdc_humidity_centi(uint16_t raw);
/* Convert a 12-bit ADC count to nominal millivolts. */
uint32_t adc_millivolts(uint16_t raw, uint32_t vdda_mv);
/* Convert CO front-end ADC data into hundredths of ppm. */
bool co_convert(const adc_stats_t *value, const test_config_t *config, int32_t *centi_ppm);
/* Calculate the blue-to-IR response ratio scaled by 1000. */
bool optical_ratio(int32_t ir, int32_t blue, int32_t *ratio_milli);
/* Find and initialize a supported HDC sensor. */
bool hdc_probe(hdc_t *hdc);
/* Trigger and read a fresh temperature/humidity conversion. */
bool hdc_measure(hdc_t *hdc, int32_t *temperature, int32_t *humidity);
/* Collect ADC statistics from several conversions. */
bool adc_measure(adc_input_t input, unsigned count, uint32_t gap_us, adc_stats_t *out);
/* Measure a dark baseline and one illuminated response. */
bool optical_measure(light_t light, adc_stats_t *dark, adc_stats_t *lit);
/* Acquire one complete sensor record and its validity flags. */
void sensors_sample(hdc_t *hdc, const test_config_t *config, sample_t *out);
#endif
