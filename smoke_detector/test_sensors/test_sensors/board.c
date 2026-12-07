/* Hardware layer: pin routing, peripheral setup, interrupts, and bounded I/O.
 * All MCU register access is kept here so sensors.c can be tested on a PC.
 */
/* Hardware setup follows TI's MSPM0G5187 DriverLib examples.
 * TI notices are retained in LICENSES/TI_BSD.txt in the distribution. */
#include "ti_msp_dl_config.h"
#include "board.h"
#include "board_config.h"
#include "settings.h"

/* Single producer (UART ISR), single consumer (main loop). One slot stays
 * empty to distinguish full from empty, so each ring holds 255 bytes. */
#define RX_SIZE 256u
#define UART_ERRORS (DL_UART_INTERRUPT_OVERRUN_ERROR | \
    DL_UART_INTERRUPT_BREAK_ERROR | DL_UART_INTERRUPT_PARITY_ERROR | \
    DL_UART_INTERRUPT_FRAMING_ERROR)
#define UART_IRQS (DL_UART_INTERRUPT_RX | UART_ERRORS)
typedef struct {
    volatile uint16_t head, tail;
    volatile uint8_t bytes[RX_SIZE];
} rx_ring_t;
static rx_ring_t console_rx, wifi_rx;
/* volatile makes interrupt-updated state observable to foreground code. */
static volatile uint32_t ticks, light_started;
static volatile bool light_active, light_cutoff, wifi_active;
static volatile board_counters_t counters;

/**
 * Function: elapsed
 * Check whether a millisecond timeout has expired.
 *
 * start is an earlier tick count and limit is a duration in milliseconds.
 * Unsigned subtraction keeps short timeout comparisons correct when the 32-bit
 * tick counter wraps. Reads the interrupt-updated ticks variable; does not
 * wait.
 */
static bool elapsed(uint32_t start, uint32_t limit)
{ return (uint32_t)(ticks - start) >= limit; }

/**
 * Function: lights_off
 * Drive both optical LED enables low.
 *
 * Clears the IR and blue GPIO outputs and marks the pulse inactive. Used by
 * normal measurement cleanup, the SysTick cutoff, and fault handling. It
 * deliberately preserves light_cutoff so the caller can detect why a pulse
 * ended.
 */
static void lights_off(void)
{
    DL_GPIO_clearPins(BOARD_IR_PORT, BOARD_IR_PIN);
    DL_GPIO_clearPins(BOARD_BLUE_PORT, BOARD_BLUE_PIN);
    light_active = false;
}

/**
 * Function: SysTick_Handler
 * Run the 1 ms timebase and enforce the LED pulse deadline.
 *
 * The Cortex-M0+ calls this interrupt automatically. It increments ticks and
 * switches both LEDs off when an active pulse reaches OPT_MAX_ON_MS. Sets a
 * sticky cutoff flag and increments its counter. A stopped CPU or disabled
 * interrupts prevent this software cutoff from running.
 */
void SysTick_Handler(void)
{
    ++ticks;
    if (light_active && elapsed(light_started, OPT_MAX_ON_MS)) {
        lights_off();
        light_cutoff = true;
        ++counters.pulse_cutoffs;
    }
}

/* Stop illumination even if an unexpected processor exception occurs.
 * A debugger halt can also halt SysTick; do not break while a pulse is active. */
/**
 * Function: HardFault_Handler
 * Switch both optical LEDs off after a processor fault.
 *
 * This exception handler tries to clear the outputs, then stays in an infinite
 * wait loop for diagnosis/reset. It never returns. Its shutdown action assumes
 * the GPIO hardware is still accessible; it is not an independent hardware
 * interlock.
 */
void HardFault_Handler(void)
{
    lights_off();
    for (;;) { __WFI(); }
}

/**
 * Function: uart_irq
 * Move received UART bytes into a software ring buffer.
 *
 * uart selects UC0 or UC3; ring selects its matching RX queue; overflow points
 * to its dropped-byte counter. Clears pending UART flags, counts UART errors,
 * drains the hardware FIFO, and drops a new byte if the queue is full. The
 * memory barrier publishes byte data before the updated head index.
 */
static void uart_irq(UNICOMM_Inst_Regs *uart, rx_ring_t *ring,
                     volatile uint32_t *overflow)
{
    uint32_t status = DL_UART_getEnabledInterruptStatus(uart, UART_IRQS);
    DL_UART_clearInterruptStatus(uart, status);
    if (status & UART_ERRORS) ++counters.uart_errors;
    while (!DL_UART_isRXFIFOEmpty(uart)) {
        uint8_t c = DL_UART_receiveData(uart);
        uint16_t next = (uint16_t)((ring->head + 1u) & (RX_SIZE - 1u));
        if (next == ring->tail) { ++*overflow; }
        else {
            ring->bytes[ring->head] = c;
            __DMB();
            ring->head = next;
        }
    }
}
/**
 * Function: BOARD_CONSOLE_ISR
 * Service the PC console receive interrupt.
 *
 * This macro expands to UC0_IRQHandler with the current pin profile. Delegates
 * RX handling to uart_irq using the console queue and console-overrun counter.
 * It does not parse commands inside the interrupt.
 */
void BOARD_CONSOLE_ISR(void)
{ uart_irq(BOARD_CONSOLE, &console_rx, &counters.console_overruns); }
/**
 * Function: BOARD_WIFI_ISR
 * Service the CC3220MODA receive interrupt.
 *
 * This macro expands to UC3_IRQHandler. Uses the separate Wi-Fi RX queue so
 * incoming module data cannot be mistaken for console commands. The interrupt
 * is enabled only after wifi on.
 */
void BOARD_WIFI_ISR(void)
{ uart_irq(BOARD_WIFI, &wifi_rx, &counters.wifi_overruns); }

/**
 * Function: uart_init
 * Initialize one UNICOMM block as an 8N1 UART.
 *
 * uart is the selected hardware instance; baud is bits per second. Resets and
 * powers the block, selects the 32 MHz bus clock, calculates a rounded
 * fractional divider for 16x oversampling, enables FIFO reception and error
 * interrupts, and starts UART operation. Pin routing and NVIC interrupt enable
 * are handled by the caller.
 */
static void uart_init(UNICOMM_Inst_Regs *uart, uint32_t baud)
{
    DL_UART_ClockConfig clock = {
        .clockSel = DL_UART_CLOCK_BUSCLK,
        .divideRatio = DL_UART_CLOCK_DIVIDE_RATIO_1
    };
    DL_UART_Config config = {
        .mode = DL_UART_MODE_NORMAL, .direction = DL_UART_DIRECTION_TX_RX,
        .flowControl = DL_UART_FLOW_CONTROL_NONE, .parity = DL_UART_PARITY_NONE,
        .wordLength = DL_UART_WORD_LENGTH_8_BITS, .stopBits = DL_UART_STOP_BITS_ONE
    };
    /* BRD*64 = 4*clock/baud for 16x oversampling, rounded to nearest. */
    uint32_t divisor64 = (4u * BOARD_CPU_HZ + baud / 2u) / baud;
    DL_UART_reset(uart);
    DL_UART_enablePower(uart);
    delay_cycles(16);
    DL_UART_setClockConfig(uart, &clock);
    DL_UART_init(uart, &config);
    DL_UART_setOversampling(uart, DL_UART_OVERSAMPLING_RATE_16X);
    DL_UART_setBaudRateDivisor(uart, divisor64 / 64u, divisor64 % 64u);
    DL_UART_enableFIFOs(uart);
    DL_UART_setRXFIFOThreshold(uart, DL_UART_RX_FIFO_LEVEL_ONE_ENTRY);
    DL_UART_clearInterruptStatus(uart, UART_IRQS);
    DL_UART_enableInterrupt(uart, UART_IRQS);
    DL_UART_enable(uart);
}

/**
 * Function: i2c_pinmux
 * Connect PA8/PA9 to the HDC I2C controller.
 *
 * Uses the BOARD_SDA/SCL mux definitions, disables internal pull resistors,
 * and enables the required high-impedance/open-drain pin behavior. External
 * pull-ups must provide the bus high level. Called at startup and after manual
 * bus recovery.
 */
static void i2c_pinmux(void)
{
    DL_GPIO_initPeripheralInputFunctionFeatures(BOARD_SDA_MUX, BOARD_SDA_FUNC,
        DL_GPIO_INVERSION_DISABLE, DL_GPIO_RESISTOR_NONE,
        DL_GPIO_HYSTERESIS_DISABLE, DL_GPIO_WAKEUP_DISABLE);
    DL_GPIO_initPeripheralInputFunctionFeatures(BOARD_SCL_MUX, BOARD_SCL_FUNC,
        DL_GPIO_INVERSION_DISABLE, DL_GPIO_RESISTOR_NONE,
        DL_GPIO_HYSTERESIS_DISABLE, DL_GPIO_WAKEUP_DISABLE);
    DL_GPIO_enableHiZ(BOARD_SDA_MUX);
    DL_GPIO_enableHiZ(BOARD_SCL_MUX);
}
/**
 * Function: i2c_init
 * Restore the HDC I2C controller after a transaction failure.
 *
 * Resets controller state, then reapplies the configuration generated
 * for HDC_I2C. Pin routing is restored separately by i2c_pinmux()
 * after GPIO-based bus recovery.
 */
static void i2c_init(void)
{
    DL_I2CC_reset(BOARD_I2C);
    DL_I2CC_enablePower(BOARD_I2C);
    delay_cycles(16);

    DL_I2CC_resetTransfer(BOARD_I2C);

    /* Restore the generated controller clock and transfer settings. */
    SYSCFG_DL_HDC_I2C_init();

    /* Remove stale peripheral interrupt flags after recovery. */
    DL_I2CC_clearInterruptStatus(BOARD_I2C, 0xffffffffu);
}
/**
 * Function: adc_init
 * Restore ADC0 after an acquisition failure.
 *
 * Resets and powers the ADC, then reapplies the sequence and sampling
 * settings generated by SysConfig. Does not reinitialize other peripherals.
 */
static void adc_init(void)
{
    DL_ADC12_reset(BOARD_ADC);
    DL_ADC12_enablePower(BOARD_ADC);

    /* Allow the peripheral power domain to settle. */
    delay_cycles(16);

    /*
     * Generated from the ADC12_0 instance:
     * Memory 0 = channel 5, optical.
     * Memory 1 = channel 2, CO.
     */
    SYSCFG_DL_ADC12_0_init();
}
/**
 * Function: board_init
 * Initialize the hardware configured in SysConfig.
 *
 * Run once at startup. Temporarily disables CPU interrupts, then calls
 * SYSCFG_DL_init() to configure clocks, GPIO, ADC, I2C, UART, and the
 * 1 ms SysTick. Optical LED enable outputs start LOW as configured
 * in SysConfig.
 *
 * Sets the console UART interrupt priority, clears its pending interrupt,
 * and enables it in the NVIC before restoring CPU interrupt handling.
 *
 * Requires the SysConfig peripheral definitions and BOARD_CONSOLE_IRQ
 * to match the hardware used by the remaining board functions.
 * SYSCFG_DL_init() must not also be called elsewhere during startup.
 */
void board_init(void)
{
    /* Prevent interrupt handlers from running during configuration. */
    __disable_irq();

    /*
     * Initialize the clocks, GPIO, ADC, I2C, UART, and SysTick
     * using the settings in your .syscfg file.
     *
     * Call this only once—remove another startup call if main()
     * already calls it.
     */
    SYSCFG_DL_init();

    /*
     * Allow the console UART interrupt to reach the CPU.
     * BOARD_CONSOLE_IRQ must refer to UC0, matching CONSOLE
     * in your SysConfig configuration.
     */
    NVIC_SetPriority(BOARD_CONSOLE_IRQ, 2);
    NVIC_ClearPendingIRQ(BOARD_CONSOLE_IRQ);
    NVIC_EnableIRQ(BOARD_CONSOLE_IRQ);

    /* Allow configured interrupt handlers to execute. */
    __enable_irq();
}
/**
 * Function: board_millis
 * Read elapsed milliseconds since firmware startup.
 *
 * Returns the volatile 32-bit SysTick count. It wraps after about 49.7 days,
 * so use subtraction for duration comparisons. Reading it does not block.
 */
uint32_t board_millis(void) { return ticks; }
/**
 * Function: board_delay_ms
 * Wait for a requested number of milliseconds.
 *
 * ms is a duration. Sleeps with WFI between interrupts while checking the tick
 * count. Call from normal application code with SysTick interrupts enabled;
 * calling with interrupts disabled would prevent completion.
 */
void board_delay_ms(uint32_t ms)
{ uint32_t start = ticks; while (!elapsed(start, ms)) { __WFI(); } }
/**
 * Function: board_delay_us
 * Insert a short approximate microsecond delay.
 *
 * us is converted to core cycles using BOARD_CPU_HZ. Busy-waits through the
 * SDK delay_cycles intrinsic; zero returns immediately. Interrupt execution
 * can lengthen this delay, so it is appropriate for settling gaps, not
 * precision waveform timing.
 */
void board_delay_us(uint32_t us)
{ if (us) delay_cycles(us * (BOARD_CPU_HZ / 1000000u)); }
/**
 * Function: ring_get
 * Remove one byte from an interrupt-fed RX queue.
 *
 * ring points to a queue and c must point to writable byte storage. Returns
 * false immediately if empty; otherwise writes the oldest byte and advances
 * tail. One queue slot stays unused to distinguish full from empty, giving 255
 * usable bytes.
 */
static bool ring_get(rx_ring_t *ring, uint8_t *c)
{
    if (ring->tail == ring->head) return false;
    *c = ring->bytes[ring->tail];
    __DMB();
    ring->tail = (uint16_t)((ring->tail + 1u) & (RX_SIZE - 1u));
    return true;
}
/**
 * Function: board_console_get
 * Read one queued byte from the PC console.
 *
 * Writes through c and returns true if a byte is available, otherwise returns
 * false without waiting. main uses this to assemble command lines or forward
 * bridge traffic.
 */
bool board_console_get(uint8_t *c) { return ring_get(&console_rx, c); }
/**
 * Function: board_wifi_get
 * Read one queued byte from the CC3220MODA.
 *
 * Returns false if the module UART is disabled or its queue is empty. On
 * success writes the byte through c. This is a UART-byte operation and does
 * not interpret network packets or AT responses.
 */
bool board_wifi_get(uint8_t *c) { return wifi_active && ring_get(&wifi_rx, c); }
/**
 * Function: uart_put
 * Queue one byte for UART transmission with a timeout.
 *
 * Waits until the hardware TX FIFO has room, then writes c and returns true.
 * If UART_TIMEOUT_MS expires, increments tx_timeouts and returns false.
 * Success means queued for transmission, not that the remote endpoint has
 * acknowledged the byte.
 */
static bool uart_put(UNICOMM_Inst_Regs *uart, uint8_t c)
{
    uint32_t start = ticks;
    while (DL_UART_isTXFIFOFull(uart)) {
        if (elapsed(start, UART_TIMEOUT_MS)) { ++counters.tx_timeouts; return false; }
    }
    DL_UART_transmitData(uart, c);
    return true;
}
/**
 * Function: board_console_put
 * Queue one byte to the PC console UART.
 *
 * Calls uart_put for UC0. Returns false if waiting for TX FIFO space times
 * out. Used by raw bridge output and string printing.
 */
bool board_console_put(uint8_t c) { return uart_put(BOARD_CONSOLE, c); }
/**
 * Function: board_console_write
 * Print a NUL-terminated string to the PC console.
 *
 * s must point to a valid C string. Sends one byte at a time and stops at the
 * first transmit timeout. This void wrapper may output a partial string on
 * failure; the status counter records the timeout.
 */
void board_console_write(const char *s)
{ while (*s) if (!board_console_put((uint8_t)*s++)) break; }
/**
 * Function: board_wifi_put
 * Queue one byte to the CC3220MODA UART.
 *
 * Returns false when Wi-Fi UART is disabled or transmission times out. A true
 * result only confirms that the local UART accepted the byte; it does not
 * confirm Wi-Fi connectivity.
 */
bool board_wifi_put(uint8_t c) { return wifi_active && uart_put(BOARD_WIFI, c); }
/**
 * Function: board_wifi_enabled
 * Report whether the module UART interface is enabled.
 *
 * Returns the local wifi_active state set by board_wifi_enable. It does not
 * report access-point association, module boot completion, or internet
 * connectivity.
 */
bool board_wifi_enabled(void) { return wifi_active; }
/**
 * Function: board_wifi_enable
 * Enable, reconfigure, or disconnect the module UART.
 *
 * enabled chooses the state; baud specifies the rate when enabling. Disables
 * the UART interrupt while clearing its RX queue, configures PB2/PB3 and the
 * UART when enabled, then enables its interrupt. On disable, resets the UART
 * and disconnects both pads using the analog/unconnected mux setting.
 */
void board_wifi_enable(bool enabled, uint32_t baud)
{
    NVIC_DisableIRQ(BOARD_WIFI_IRQ);
    wifi_active = false;
    wifi_rx.head = wifi_rx.tail = 0;
    if (enabled) {
        DL_GPIO_initPeripheralOutputFunction(BOARD_WIFI_TX_MUX, BOARD_WIFI_TX_FUNC);
        DL_GPIO_initPeripheralInputFunction(BOARD_WIFI_RX_MUX, BOARD_WIFI_RX_FUNC);
        uart_init(BOARD_WIFI, baud);
        NVIC_ClearPendingIRQ(BOARD_WIFI_IRQ);
        NVIC_SetPriority(BOARD_WIFI_IRQ, 2);
        wifi_active = true;
        NVIC_EnableIRQ(BOARD_WIFI_IRQ);
    } else {
        DL_UART_reset(BOARD_WIFI);
        DL_GPIO_initPeripheralAnalogFunction(BOARD_WIFI_TX_MUX);
        DL_GPIO_initPeripheralAnalogFunction(BOARD_WIFI_RX_MUX);
    }
}
/**
 * Function: board_counters
 * Take a consistent snapshot of hardware error counters.
 *
 * out must point to a board_counters_t structure. Briefly masks interrupts
 * while copying the counters, then restores the previous interrupt mask. This
 * prevents a mixed snapshot during concurrent interrupt updates.
 */
void board_counters(board_counters_t *out)
{
    uint32_t saved = __get_PRIMASK();
    __disable_irq(); *out = counters; __set_PRIMASK(saved);
}
/**
 * Function: board_button_pressed
 * Report no local sample button in this custom-board profile.
 *
 * The supplied schematic shows no sample button on PA7. Always returns false
 * without reading an unconnected input. Request samples from the UART console.
 * This preserves the board API for main.c and the existing host test doubles.
 */
bool board_button_pressed(void)
{
    return false;
}
/**
 * Function: board_heartbeat
 * Provide the heartbeat API without driving an unassigned pin.
 *
 * The custom schematic has no LaunchPad LED on PA17. This is intentionally a
 * no-op. The separate RED_EN/BLUE_EN/GREEN_EN circuits need confirmed polarity
 * before status indications are implemented. Console status verifies activity.
 */
void board_heartbeat(void)
{
    /* No heartbeat GPIO is assigned in this board profile. */
}
/**
 * Function: board_light
 * Select one optical LED or turn both off.
 *
 * Accepts LIGHT_OFF, LIGHT_IR, or LIGHT_BLUE. Briefly masks interrupts, first
 * turns both outputs off, and then enables only the requested LED. Starting a
 * pulse clears the previous cutoff flag and records its start tick. Restores
 * the previous interrupt state before returning.
 */
void board_light(light_t light)
{
    uint32_t saved = __get_PRIMASK();
    __disable_irq();
    lights_off();
    if (light != LIGHT_OFF) {
        light_cutoff = false;
        light_started = ticks;
        light_active = true;
        if (light == LIGHT_IR) DL_GPIO_setPins(BOARD_IR_PORT, BOARD_IR_PIN);
        else DL_GPIO_setPins(BOARD_BLUE_PORT, BOARD_BLUE_PIN);
    }
    __set_PRIMASK(saved);
}
/**
 * Function: board_light_timed_out
 * Read the sticky pulse-cutoff flag.
 *
 * Returns true if SysTick cut off the most recently started pulse. Turning
 * lights off does not clear this flag; starting the next pulse does. Optical
 * measurements use it to reject samples taken during an interrupted pulse.
 */
bool board_light_timed_out(void) { return light_cutoff; }
/**
 * Function: board_adc_read
 * Acquire the configured ADC sequence and return one selected result.
 *
 * Each software trigger converts both inputs:
 *   Memory 0: optical sensor, PB24.
 *   Memory 1: CO sensor, PA25.
 *
 * Waits for the final result so both memories contain fresh data.
 * On timeout, turns illumination off, records the failure, restores
 * the ADC configuration, and returns false without changing *out.
 */

/* Temporary: inspect the two results from the same ADC trigger in CCS. */
static volatile uint16_t debug_mem0_raw;
static volatile uint16_t debug_mem1_raw;
bool board_adc_read(adc_input_t input, uint16_t *out)
{
    const uint32_t both_ready =
        DL_ADC12_INTERRUPT_MEM0_RESULT_LOADED |
        DL_ADC12_INTERRUPT_MEM1_RESULT_LOADED;

    uint32_t start;
    uint16_t mem0;
    uint16_t mem1;

    if (out == NULL || (input != ADC_OPT && input != ADC_CO)) {
        return false;
    }

    /* Clear flags left by the previous sequence before starting a new one. */
    DL_ADC12_disableConversions(BOARD_ADC);
    DL_ADC12_clearInterruptStatus(BOARD_ADC, both_ready);

    start = ticks;
    DL_ADC12_enableConversions(BOARD_ADC);
    DL_ADC12_startConversion(BOARD_ADC);

    /* Wait until BOTH memories have received a result from this trigger.
     * A nonzero check alone would accept whichever channel finishes first. */
    while ((DL_ADC12_getRawInterruptStatus(BOARD_ADC, both_ready)
            & both_ready) != both_ready) {
        if (elapsed(start, ADC_TIMEOUT_MS)) {
            lights_off();
            ++counters.adc_errors;
            adc_init();
            return false;
        }
    }

    /* Each trigger produces two results. Read each once, even when the
     * caller only asked for optical or only asked for CO. */
    mem0 = (uint16_t)DL_ADC12_getMemResult(BOARD_ADC, ADC12_0_ADCMEM_0);
    mem1 = (uint16_t)DL_ADC12_getMemResult(BOARD_ADC, ADC12_0_ADCMEM_1);

    debug_mem0_raw = mem0;
    debug_mem1_raw = mem1;

    DL_ADC12_disableConversions(BOARD_ADC);

    /* Normal LaunchPad configuration: MEM0 = PB24, MEM1 = PA25. */
    *out = (input == ADC_OPT) ? mem0 : mem1;
    
    return true;
}

/* Small FIFO transactions only: pointer write (1), register write (2),
 * HDC burst read (4). Every wait has a deadline. STOP between transactions is
 * supported by HDC2021/2022. No generic write-based address scan is used. */
/**
 * Function: i2c_transfer
 * Execute one short, bounded I2C read or write.
 *
 * address is a 7-bit slave address, n is 1..4 bytes, and exactly one of tx/rx
 * is used by its wrappers. Waits for bus idle, starts the transaction, checks
 * NACK/arbitration errors, and drains reads. Requires the expected byte count
 * and bus completion. On failure counts the error, resets controller state,
 * and returns false; physical bus recovery is separate.
 */
static bool i2c_transfer(uint8_t address, const uint8_t *tx, uint8_t *rx, size_t n)
{
    uint32_t start = ticks;
    uint32_t done = tx ? DL_I2CC_INTERRUPT_TX_DONE : DL_I2CC_INTERRUPT_RX_DONE;
    size_t got = 0;
    if (!n || n > 4u || address > 0x7fu) return false;
    while (!(DL_I2CC_getStatus(BOARD_I2C) & DL_I2CC_STATUS_IDLE) ||
            (DL_I2CC_getStatus(BOARD_I2C) & DL_I2CC_STATUS_BUSY_BUS)) {
        if (elapsed(start, I2C_TIMEOUT_MS)) goto fail;
    }
    DL_I2CC_clearInterruptStatus(BOARD_I2C, 0xffffffffu);
    if (tx) {
        uint8_t buffer[4];
        for (size_t i = 0; i < n; ++i) buffer[i] = tx[i];
        if (DL_I2CC_fillTXFIFO(BOARD_I2C, buffer, (uint16_t)n) != n) goto fail;
    }
    DL_I2CC_startTransfer(BOARD_I2C, address,
        tx ? DL_I2CC_DIRECTION_TX : DL_I2CC_DIRECTION_RX, (uint16_t)n);
    /* TI erratum UNICOMMI2CC_ERR_01: >=3 functional clock cycles before status. */
    delay_cycles(32);
    for (;;) {
        uint32_t status = DL_I2CC_getStatus(BOARD_I2C);
        uint32_t irq = DL_I2CC_getRawInterruptStatus(BOARD_I2C, 0xffffffffu);
        if ((status & DL_I2CC_STATUS_ERROR) ||
            (irq & (DL_I2CC_INTERRUPT_NACK | DL_I2CC_INTERRUPT_ARBITRATION_LOST))) goto fail;
        if (rx) while (got < n && !DL_I2CC_isRXFIFOEmpty(BOARD_I2C))
            rx[got++] = DL_I2CC_receiveData(BOARD_I2C);
        if ((irq & done) && !(status & DL_I2CC_STATUS_BUSY_BUS)) {
            if (rx && got != n) goto fail;
            return true;
        }
        if (elapsed(start, I2C_TIMEOUT_MS)) goto fail;
    }
fail:
    ++counters.i2c_errors;
    i2c_init(); /* Clear stale FIFO and error state, preserve the console. */
    return false;
}
/**
 * Function: board_i2c_write
 * Send 1..4 bytes to a 7-bit I2C address.
 *
 * a is the address, p points to the transmit bytes, and n is their count.
 * Calls i2c_transfer with a transmit buffer. Returns whether the complete
 * transaction succeeded.
 */
bool board_i2c_write(uint8_t a, const uint8_t *p, size_t n)
{ return i2c_transfer(a, p, NULL, n); }
/**
 * Function: board_i2c_read
 * Read 1..4 bytes from a 7-bit I2C address.
 *
 * a is the address, p is writable receive storage, and n is the expected
 * count. Calls i2c_transfer with a receive buffer. Ignore buffer contents if
 * the transaction fails.
 */
bool board_i2c_read(uint8_t a, uint8_t *p, size_t n)
{ return i2c_transfer(a, NULL, p, n); }

/**
 * Function: scl_release
 * Release SCL and wait for the bus to pull it high.
 *
 * Used only during manual I2C recovery. Disables GPIO output instead of
 * driving a high level, so the external pull-up and any clock-stretching
 * device control the line. Returns false if the line stays low through
 * I2C_TIMEOUT_MS; otherwise adds a short high-level settling delay.
 */
static bool scl_release(void)
{
    uint32_t start = ticks;
    DL_GPIO_disableOutput(BOARD_SCL_PORT, BOARD_SCL_PIN);
    while (!DL_GPIO_readPins(BOARD_SCL_PORT, BOARD_SCL_PIN))
        if (elapsed(start, I2C_TIMEOUT_MS)) return false;
    board_delay_us(10);
    return true;
}
/**
 * Function: board_i2c_recover
 * Attempt to release a stuck I2C slave.
 *
 * Temporarily switches SDA/SCL to GPIO open-drain emulation, issues up to nine
 * SCL pulses while SDA is low, then generates a STOP. Restores peripheral mux
 * and controller setup on every exit. Returns whether both the required SCL
 * release and final SDA high state succeeded. It never drives either bus line
 * high.
 */
bool board_i2c_recover(void)
{
    bool ok = false;
    DL_I2CC_disable(BOARD_I2C);
    DL_GPIO_initDigitalInput(BOARD_SDA_MUX);
    DL_GPIO_initDigitalInput(BOARD_SCL_MUX);
    DL_GPIO_clearPins(BOARD_SDA_PORT, BOARD_SDA_PIN);
    DL_GPIO_clearPins(BOARD_SCL_PORT, BOARD_SCL_PIN);
    DL_GPIO_disableOutput(BOARD_SDA_PORT, BOARD_SDA_PIN);
    if (!scl_release()) goto restore;
    for (unsigned i = 0; i < 9u && !DL_GPIO_readPins(BOARD_SDA_PORT, BOARD_SDA_PIN); ++i) {
        DL_GPIO_enableOutput(BOARD_SCL_PORT, BOARD_SCL_PIN);
        board_delay_us(10);
        if (!scl_release()) goto restore;
    }
    /* Generate STOP with open-drain emulation: never drive either wire high. */
    DL_GPIO_enableOutput(BOARD_SCL_PORT, BOARD_SCL_PIN);
    DL_GPIO_enableOutput(BOARD_SDA_PORT, BOARD_SDA_PIN);
    board_delay_us(10);
    if (!scl_release()) goto restore;
    DL_GPIO_disableOutput(BOARD_SDA_PORT, BOARD_SDA_PIN);
    board_delay_us(10);
    ok = DL_GPIO_readPins(BOARD_SDA_PORT, BOARD_SDA_PIN) != 0;
restore:
    DL_GPIO_disableOutput(BOARD_SDA_PORT, BOARD_SDA_PIN);
    DL_GPIO_disableOutput(BOARD_SCL_PORT, BOARD_SCL_PIN);
    i2c_pinmux(); i2c_init();
    return ok;
}
