#ifndef BOARD_H
#define BOARD_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { ADC_CO, ADC_OPT } adc_input_t;
typedef enum { LIGHT_OFF, LIGHT_IR, LIGHT_BLUE } light_t;
typedef struct {
    uint32_t console_overruns, wifi_overruns, uart_errors, tx_timeouts;
    uint32_t i2c_errors, adc_errors, pulse_cutoffs;
} board_counters_t;

/* Bring up the MCU hardware used by the test firmware. */
void board_init(void);
/* Read elapsed milliseconds since firmware startup. */
uint32_t board_millis(void);
/* Wait for a requested number of milliseconds. */
void board_delay_ms(uint32_t ms);
/* Insert a short approximate microsecond delay. */
void board_delay_us(uint32_t us);
/* Read one queued byte from the PC console. */
bool board_console_get(uint8_t *c);
/* Queue one byte to the PC console UART. */
bool board_console_put(uint8_t c);
/* Print a NUL-terminated string to the PC console. */
void board_console_write(const char *s);
/* Read one queued byte from the CC3220MODA. */
bool board_wifi_get(uint8_t *c);
/* Queue one byte to the CC3220MODA UART. */
bool board_wifi_put(uint8_t c);
/* Enable, reconfigure, or disconnect the module UART. */
void board_wifi_enable(bool enabled, uint32_t baud);
/* Report whether the module UART interface is enabled. */
bool board_wifi_enabled(void);
/* Take a consistent snapshot of hardware error counters. */
void board_counters(board_counters_t *out);
/* Return false: no local sample button is assigned on the custom board. */
bool board_button_pressed(void);
/* No-op: no heartbeat output is assigned on the custom board. */
void board_heartbeat(void);
/* Select one optical LED or turn both off. */
void board_light(light_t light);
/* Read the sticky pulse-cutoff flag. */
bool board_light_timed_out(void);
/* Perform one conversion on the selected analog input. */
bool board_adc_read(adc_input_t input, uint16_t *out);
/* Send 1..4 bytes to a 7-bit I2C address. */
bool board_i2c_write(uint8_t address, const uint8_t *data, size_t n);
/* Read 1..4 bytes from a 7-bit I2C address. */
bool board_i2c_read(uint8_t address, uint8_t *data, size_t n);
/* Attempt to release a stuck I2C slave. */
bool board_i2c_recover(void);
#endif
