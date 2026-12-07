#ifndef SETTINGS_H
#define SETTINGS_H

/* Start with the supplied bench settings. Rebuild after editing. */
#define FW_VERSION                  "1.2.0"
/* ADC reference is VDDA/VSSA; this firmware does not enable a 2 V reference. */
#define ADC_VDDA_MV_DEFAULT          2500u /* Replace with measured MCU VDDA. */
/* Interval between streamed frames; CLI period command changes RAM copy. */
#define STREAM_PERIOD_MS_DEFAULT    1000u
/* Retained conversions for each CO mean/min/max measurement. */
#define ADC_AVERAGE_SAMPLES          16u
/* Retained conversions for each optical dark or illuminated group. */
#define OPT_AVERAGE_SAMPLES          8u
/* Delay after selecting illumination; verify AFE settling on a scope. */
#define OPT_SETTLE_US                200u
/* Extra gap between optical conversions; not a timer-triggered sample rate. */
#define OPT_SAMPLE_GAP_US            50u
/* SysTick LED cutoff; requires running CPU and enabled interrupts. */
#define OPT_MAX_ON_MS                5u
/* Maximum wait for one ADC conversion before reporting failure. */
#define ADC_TIMEOUT_MS              2u
/* Bounded wait per I2C transfer phase; missing sensors must not hang CLI. */
#define I2C_TIMEOUT_MS               10u
/* Bounded transmit wait; timed-out output may be dropped and counted. */
#define UART_TIMEOUT_MS             20u
/* Maximum wait for fresh HDC data-ready after one-shot trigger. */
#define HDC_CONVERSION_TIMEOUT_MS    50u
/* PC terminal baud on UC0 PA10/PA11, 8N1 without flow control. */
#define CONSOLE_BAUD                115200u
/* UC3 baud when enabled; CC3220MODA application must use the same rate. */
#define WIFI_BAUD_DEFAULT           115200u

/* No guessed CO sensitivity or clean-air offset. Both are required for ppm.
 * Gain is SIGNED microvolts/ppm at CO_ADC; zero is the measured ADC millivolts.
 * Leave these disabled until calibration is performed on this assembled AFE. */
#define CO_CALIBRATED_DEFAULT        0
#define CO_ZERO_MV_DEFAULT           0
#define CO_GAIN_UV_PER_PPM_DEFAULT    0
#endif
