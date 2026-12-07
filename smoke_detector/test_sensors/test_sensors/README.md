# MSPM0G5187 Sensor and Board Test Firmware

Firmware reference: **1.2.0**  
Board profile: **LP-MSPM0G5187, LQFP-64 (PM)**  
Documentation checked against the supplied source and generated configuration on November 5, 2026.

This project tests three external sensor modules from the MSPM0G5187 LaunchPad:

- SPEC Sensors 110-109 CO sensor through its analog front-end.
- TI HDC2021/HDC2022 temperature and humidity sensor over I2C.
- Optical sensor front-end with separately controlled IR and blue illumination.

The firmware provides serial test commands, individual readings, timed CSV
streaming, calibration controls, error flags, and an optional CC3220MODA UART
link. It records measurements; alarm outputs and alarm decisions are not implemented.

## 1. Quick start

1. Connect the external modules using the GPIO assignments in Section 3. Use a
   common ground and the intended 3.3 V supply. Connect analog front-end outputs
   to ADC inputs; the bare CO sensor and photodiode require their front-ends.
2. Build and flash the CCS project using the onboard XDS110 debugger.
3. Open the XDS110 backchannel COM port at **115200 baud, 8 data bits, no parity,
   1 stop bit, no flow control**. Use the debugger USB connector, USB1, with the
   J101 UART jumpers fitted for the onboard console path.
4. Reset the target if the terminal was opened after the startup banner.
5. Enter each command below on its own line:

```text
help
status
hdc
co
pulse ir
pulse blue
opt on
sample
period 1000
stream on
```

Stop repeated acquisition with:

```text
stream off
```

`co` can show valid raw ADC readings while calibrated ppm remains unavailable.
See Section 7 before using CO ppm values. The `pulse` commands work independently
of the automatic optical-enable setting.

### Expected state after reset

| Item | Initial state |
| --- | --- |
| PC console | Enabled at 115200 baud |
| Repeated sampling | Off until `stream on` |
| Stream period | 1000 ms |
| Optical enable outputs | Both LOW/off |
| Optical measurements within `sample`/streaming | Off until `opt on` |
| ADC voltage scaling | Assumes 3300 mV VDDA until changed |
| CO calibration | Disabled; ppm prints `NA` |
| HDC discovery | Attempted when a temperature/humidity measurement is requested |
| CC3220MODA UART | Inactive until `wifi on` |

Runtime command settings are **RAM-only**. Reset reloads the compiled defaults.

## 2. Project files and responsibilities

| Project file | Responsibility |
| --- | --- |
| `main.c` | Console commands, CSV formatting, stream scheduling and UART bridge |
| `board.c` | Hardware access, interrupt handlers, UART queues, ADC reads, I2C transfers and recovery |
| `board.h` | Public hardware function declarations and board-level types |
| `board_config.h` | Connects `BOARD_` aliases to generated peripheral/pin definitions; defines the optional module UART |
| `sensors.c` | HDC protocol, ADC averaging, optical measurements and CO conversion |
| `sensors.h` | Sensor types, validity flags and sensor function declarations |
| `settings.h` | Default periods, averaging counts, delays, timeouts and calibration settings |
| `test.syscfg` | Editable SysConfig source for the current peripheral configuration |
| `ti_msp_dl_config.c/.h` | Generated initialization functions and peripheral/pin macros |
| CCS startup, linker and target files | Device startup, memory layout and debugger selection |

Uploaded filenames can contain suffixes such as `(2)`. Inside the project, use
the names expected by the includes: for example, `board_config.h`, `sensors.h`
and `ti_msp_dl_config.h`. Keep only one compiled copy of each source file and
one application `main()`.

Read the code in this order: `main()` → `command()`/`sample()` →
`sensors_sample()` → the relevant sensor routine → the `board_` routine it calls.

## 3. Connections and pin assignments

These assignments come from the supplied **64-pin LaunchPad configuration**.
Use the GPIO labels below to find the matching board connections. GPIO numbers,
ADC channel numbers, MCU package pin numbers and header positions are different
identifiers. Recheck the package and pin routing when moving to a custom PCB.

| Signal | MSPM0 GPIO | Peripheral/function | Direction at MSPM0 | Connect to |
| --- | --- | --- | --- | --- |
| PC console TX | PA10 | UC0 TX | Output | PC UART receiver/backchannel |
| PC console RX | PA11 | UC0 RX | Input | PC UART transmitter/backchannel |
| HDC SDA | PA8 | UC1 SDA | Bidirectional | HDC SDA |
| HDC SCL | PA9 | UC1 SCL | Bidirectional bus clock | HDC SCL |
| CO_ADC | PA25 | ADC0 channel 2, Memory 1 | Analog input | CO front-end output |
| OP_ADC | PB24 | ADC0 channel 5, Memory 0 | Analog input | Optical front-end output |
| IR_EN | PB4 | GPIO output | Output | IR LED driver enable/gate input |
| BLUE_EN | PB5 | GPIO output | Output | Blue LED driver enable/gate input |
| Optional module TX | PB2 | UC3 TX | Output | CC3220MODA UART0_RX, module pin 47 |
| Optional module RX | PB3 | UC3 RX | Input | CC3220MODA UART0_TX, module pin 46 |
| Debug SWDIO | PA19 | SWD | Debug | XDS110 SWDIO |
| Debug SWCLK | PA20 | SWD | Debug | XDS110 SWCLK |

The LED GPIOs control the external driver circuits. They do not supply LED
current directly. The current firmware assumes **HIGH enables illumination**.
Each optical operation finishes by driving both enables LOW.

For an external USB-to-UART adapter, cross TX/RX and connect ground. Use 3.3 V
logic. Isolate the corresponding XDS110 UART path if connecting another
transmitter to the target's RX line, so two transmitters do not drive it.

The firmware does not use a sample button or heartbeat LED in this profile.
`board_button_pressed()` returns false; `board_heartbeat()` performs no action.
Status RGB outputs, buzzer/alarm outputs, USB detection and HDC external INT
handling are not configured as application features.

## 4. CCS build and SysConfig setup

Use an MSPM0G5187 DriverLib CCS project that already contains the correct
startup code, linker command file and target configuration. If starting from
an SDK empty example, replace its example application source with this project's
application source, keeping a single `main()`.

The supplied `.syscfg` records MSPM0 SDK **2.11.00.07**, SysConfig
**1.26.2+4477**, and package **LQFP-64 (PM)**. Use an SDK-compatible SysConfig
installation and inspect the generated settings after regeneration.

### Settings to confirm

| Module | Required configuration for this source |
| --- | --- |
| Clock/SYSCTL | 32 MHz internal SYSOSC; clock assumptions in `board_config.h` must agree |
| GPIO group `OP_CTRL` | `IR_EN` = PB4, `BLUE_EN` = PB5; outputs, initial LOW/cleared |
| I2C instance `HDC_I2C` | UC1 controller, 100 kHz, SDA PA8, SCL PA9 |
| I2C pins | No internal pull resistors; external pull-ups to the intended 3.3 V bus supply; high-impedance/open-drain peripheral behavior |
| UART instance `CONSOLE` | UC0, TX PA10, RX PA11, 115200 baud, 8N1, 16× oversampling, no flow control |
| Console reception | FIFO enabled; RX threshold one entry; RX and UART error interrupts enabled |
| ADC instance `ADC12_0` | ADC0; 12-bit unsigned; software-triggered sequence; repeat disabled; start Memory 0, end Memory 1 |
| ADC Memory 0 | Channel 5 / PB24 / optical input |
| ADC Memory 1 | Channel 2 / PA25 / CO input |
| ADC reference | VDDA/VSSA for both memories |
| ADC sample timer | Sampling Timer 0; configured acquisition time 32 µs for this setup |
| SysTick | Initialize period 32000 MCLK cycles at 32 MHz; interrupt enabled; counter enabled and started |

**Memory 0 is not the same thing as ADC channel 0.** Here, Memory 0 stores
channel 5, and Memory 1 stores channel 2. Only those two conversion memories are
needed. Confirm the generated sequence ends at Memory 1.

### Initialization ownership

`main()` calls `board_init()` once. `board_init()` temporarily masks interrupts,
calls `SYSCFG_DL_init()`, configures the console's NVIC interrupt handling, and
then enables CPU interrupts. SysConfig initializes clocks, GPIO, UART, I2C, ADC
and SysTick.

Keep `SysTick_Handler()` in `board.c`. Do not add a second SysTick initializer
or a second call to `SYSCFG_DL_init()` in `main.c`.

The optional CC3220MODA UART is configured manually when requested. Peripheral
recovery helpers also remain in `board.c`: ADC recovery reapplies the generated
ADC initialization, and I2C recovery reapplies the generated controller setup.

### Changing pins later

1. Select a pin that supports the required peripheral on the selected package.
2. Change the assignment in the `.syscfg` editor and resolve resource conflicts.
3. Regenerate `ti_msp_dl_config.c/.h`.
4. Check `board_config.h`. Optical GPIO and ADC aliases follow generated
   definitions, while console mux aliases, I2C recovery pin aliases, and the
   optional module UART contain explicit assignments that also need updating.
5. Update diagnostic pin text in `main.c`, update wiring and rebuild.

If moving the two LED enables onto different GPIO ports, split their GPIO
groups/aliases accordingly; the current `OP_CTRL_PORT` alias is shared by both.

Do not hand-edit generated files as the permanent way to change the hardware
configuration. If changing the clock or ADC reference, update the corresponding
timing or voltage assumptions in the handwritten code as well.

## 5. Console command reference

Commands are case-sensitive. Press Enter after each command. CR, LF and CRLF
line endings are accepted. Overlong input lines are discarded through the next
newline; the input buffer allows 127 characters plus its terminator.

| Command | Action |
| --- | --- |
| `help` | Print supported commands |
| `status` | Show configuration, discovery state, calibration and error counters |
| `sample` | Acquire and print one complete record with the CSV header |
| `stream on` | Print the header and begin periodic records immediately |
| `stream off` | Stop repeated records and turn illumination off |
| `period <ms>` | Set streaming interval, from 100 to 60000 ms |
| `hdc` | Discover/read the HDC sensor and print IDs, temperature and humidity |
| `co` | Print CO ADC statistics and calibrated ppm when available |
| `opt on` | Include IR/blue optical measurements in subsequent complete records |
| `opt off` | Disable those optical measurements and turn both LEDs off |
| `pulse ir` | Take one dark/IR pair and print statistics and signed difference |
| `pulse blue` | Take one dark/blue pair and print statistics and signed difference |
| `i2c recover` | Attempt bus recovery and restore the controller configuration |
| `vdda <mV>` | Set ADC voltage scaling, from 1800 to 3600 mV; clears CO calibration |
| `cozero <mV>` | Set the measured zero-CO front-end voltage, from 0 to configured VDDA |
| `cogain <uV_per_ppm>` | Set signed front-end sensitivity; nonzero integer from -1000000 to 1000000 |
| `cal off` | Disable CO ppm conversion and clear entered-calibration tracking |
| `wifi on` | Enable the MSPM0-side CC3220MODA UART |
| `wifi off` | Disable that UART and disconnect its pin mux functions |
| `wifi baud 115200` | Select 115200 baud for the optional module link |
| `wifi baud 1000000` | Select 1000000 baud for the optional module link |
| `wifi loop` | Perform an exact UART echo test with a 500 ms response deadline |
| `wifi send <text>` | Send text plus CRLF to the enabled module UART |
| `wifi read` | Print up to 255 queued module bytes in hexadecimal |
| `wifi bridge` | Stop streaming and forward bytes between console and module UART |

Exit bridge mode with **Ctrl+]**, byte `0x1D`. Bridge operation is best used
with both links at 115200 baud; the PC console remains 115200 even if UC3 is
changed to 1000000, so sustained faster traffic can overflow receive queues.
Streaming remains off after leaving the bridge; use `stream on` to restart it.

The `vdda` command changes conversion arithmetic. It does **not** change the
physical supply voltage or select a different ADC reference.

## 6. HDC temperature and humidity measurements

The sensor layer tries 7-bit addresses `0x40` and `0x41` and checks manufacturer
ID `0x5449` and device ID `0x07D0`. The IDs checked by the driver do not distinguish
HDC2021 from HDC2022. The driver resets a matching device, uses one-shot
temperature/humidity acquisition, and leaves the heater off.

For HDC2021, ADDR wiring selects:

| ADDR connection | 7-bit address |
| --- | --- |
| GND or floating | `0x40` |
| VDD | `0x41` |

The external INT pin is not needed by this polling implementation. Firmware
checks the sensor's ready-status register and reads the temperature/humidity
data registers. A failed measurement clears discovery state so a later read
can try discovery again. No generic address scan writes to other bus devices.

I2C needs external pull-ups. Having pull-up resistors already fitted on a test
module can satisfy that requirement; check the assembled bus and its combined
pull-up resistance before adding another pair.

The output uses scaled integers:

- `temp_cC = 2500` means **25.00 °C**.
- `rh_cPct = 5000` means **50.00 %RH**.

An initial `hdc_found=0` in `status` can simply mean no HDC measurement has been
requested yet. Run `hdc` to perform discovery and acquisition.
Probing an address that does not respond can increment the I2C error counter
before the other address succeeds. Interpret that counter together with the
actual measurement result, rather than treating every probe NACK as a failed bus.

## 7. CO measurement and calibration

The SPEC 110-109 is read through the analog front-end connected to PA25.
Firmware measures ADC counts; it does not communicate digitally with the
electrochemical sensing element.

Each CO batch retains 16 conversions by default and reports mean/min/max.
ADC voltage scaling assumes the current VDDA/VSSA reference:

```text
ADC voltage, mV ≈ raw_mean × measured_VDDA_mV / 4095
```

The front-end needs two measured calibration quantities:

| Quantity | Firmware setting | Meaning |
| --- | --- | --- |
| Zero | `cozero` | Front-end output in mV under a verified zero-CO reference condition |
| Gain | `cogain` | Signed change at CO_ADC in microvolts per ppm |

For two reference points:

```text
gain_uV_per_ppm = 1000 × (V2_mV - V1_mV) / (C2_ppm - C1_ppm)
```

If one point is zero CO, its voltage is the zero setting. For two nonzero points,
calculate the zero intercept from the fitted line. The gain includes the actual
sensor sensitivity and assembled front-end gain, rather than just a resistor value.
If voltage decreases as concentration increases, the gain must be negative.

Conversion then follows:

```text
CO_ppm = (ADC_voltage_uV - zero_mV × 1000) / gain_uV_per_ppm
co_cppm = CO_ppm × 100
```

The implementation uses integer microvolt arithmetic and 64-bit intermediates,
so the displayed rounded `co_mV` can differ slightly from a calculation based on
that displayed value alone. Negative converted values are preserved for diagnosis.

Enter the **measured values**, in this order:

```text
vdda <measured_reference_mV>
cozero <measured_zero_mV>
cogain <measured_signed_uV_per_ppm>
status
co
```

Angle-bracket fields are instructions to replace with decimal numbers, not
literal console input. For arithmetic illustration only: 250 mV at 0 ppm and
300 mV at 50 ppm correspond to `cozero 250` and `cogain 1000`. These numbers are
not calibration values for your hardware.

Both zero and gain must have been supplied, the ADC must be valid and unclipped,
and gain must be nonzero before ppm is valid. Changing `vdda` clears calibration,
so enter both values again afterward. `cal off` also requires both values to be
entered again before conversion is enabled.

For defaults that survive reset, edit the measured values in `settings.h`, set
`CO_CALIBRATED_DEFAULT` to 1 with nonzero gain, and rebuild. CLI changes are not
written to nonvolatile memory.

## 8. Optical measurement sequence

The IR and blue channels share the same optical ADC input and are measured at
different times. For each selected LED, `optical_measure()` performs:

1. Turn both LEDs off.
2. Wait `OPT_SETTLE_US`.
3. Average a dark measurement.
4. Enable the selected LED.
5. Wait `OPT_SETTLE_US`.
6. Average an illuminated measurement.
7. Turn both LEDs off on both success and ADC failure.

The dark baseline is measured separately before each color. Differences are:

```text
ir_delta_raw   = ir_raw   - dark_ir_raw
blue_delta_raw = blue_raw - dark_blue_raw
```

Differences remain signed. Their sign depends on the analog front-end polarity.
The CSV ratio is specifically **blue divided by IR**:

```text
blue_ir_x1000 = blue_delta_raw × 1000 / ir_delta_raw
```

A value of 1500 means a ratio of approximately 1.500. Both differences must have
the same sign and magnitudes of at least five ADC counts, and the optical ADC
readings must not be near the rails. Otherwise the ratio is `NA`. The five-count
rule is a numerical guard, not a measured optical noise specification.

`opt on` enables this sequence inside `sample` and streaming. It does not hold
an LED on continuously. `pulse ir` and `pulse blue` request individual tests
without changing the automatic optical setting.

Default optical averaging is 8 retained samples per dark/lit batch, with 50 µs
between retained samples and a 200 µs settling delay. Verify settling on the
assembled front-end before treating these bench defaults as characterized timing.

SysTick attempts to turn illumination off when an active pulse reaches the
5 ms cutoff. A cutoff invalidates that illuminated reading. This is a software
cutoff: it depends on a running CPU and enabled interrupts. Avoid halting the
debugger while illumination is active. The HardFault handler also attempts to
turn illumination off before waiting for reset.

## 9. ADC behavior and timing

Each software trigger acquires **both** ADC sequence entries: optical in
Memory 0, then CO in Memory 1. `board_adc_read()` waits for Memory 1 to finish
and returns the requested memory. It does not rewrite ADC channel assignments
between readings.

`adc_measure()` discards an initial sequence before retaining its requested
samples, then calculates a rounded mean and observed min/max. A batch is valid
only when all required reads succeed. ADC failure turns illumination off,
increments the ADC error counter and restores the generated ADC configuration.

Readings at or below 8 counts, or at or above 4087 counts, are flagged as near
the 12-bit ADC rails. This guard identifies possible clipping. It is not a
calibrated sensor threshold. Raw values can still be printed; always inspect
the flags as well as the numbers.

SysTick provides the 1 ms application clock. Streaming is scheduled by the main
loop, rather than a hardware-triggered sampling timer. The loop skips missed
slots instead of generating a burst of catch-up samples. Use `ms` and
`acquire_ms` to assess actual timing. The 32-bit millisecond counter wraps after
approximately 49.7 days; firmware timeout comparisons use unsigned subtraction.

## 10. CSV format

`sample` and `stream on` print this 17-column header:

```csv
ms,acquire_ms,temp_cC,rh_cPct,co_raw,co_min,co_max,co_mV,co_cppm,dark_ir_raw,ir_raw,ir_delta_raw,dark_blue_raw,blue_raw,blue_delta_raw,blue_ir_x1000,flags_hex
```

| Column | Meaning |
| --- | --- |
| `ms` | Acquisition start time in milliseconds since startup |
| `acquire_ms` | Elapsed time to acquire the complete record, in ms |
| `temp_cC` | Temperature in hundredths of °C; divide by 100 |
| `rh_cPct` | Relative humidity in hundredths of percent; divide by 100 |
| `co_raw` | CO batch mean, 12-bit ADC counts |
| `co_min` | Minimum retained CO ADC reading |
| `co_max` | Maximum retained CO ADC reading |
| `co_mV` | CO ADC mean converted to nominal millivolts |
| `co_cppm` | Calibrated CO in hundredths of ppm; divide by 100 |
| `dark_ir_raw` | Optical ADC mean with both LEDs off before IR |
| `ir_raw` | Optical ADC mean while IR is enabled |
| `ir_delta_raw` | Signed IR illuminated-minus-dark ADC difference |
| `dark_blue_raw` | Optical ADC mean with both LEDs off before blue |
| `blue_raw` | Optical ADC mean while blue is enabled |
| `blue_delta_raw` | Signed blue illuminated-minus-dark ADC difference |
| `blue_ir_x1000` | Blue/IR response ratio multiplied by 1000 |
| `flags_hex` | Combined hexadecimal validity/status flags |

`NA` means invalid, disabled or unavailable; it must not be interpreted as zero.
Lines beginning with `#` are diagnostic text. Save terminal output to a PC log
file and retain the timestamps, units and validity flags with the readings.
Repeated manual `sample` commands each print another header; account for those
headers when importing a saved log into a spreadsheet or script.

### Flag values

Flags combine with bitwise OR; several conditions can be present in one record.

| Hex mask | Name | Meaning |
| --- | --- | --- |
| `0x001` | `FLAG_HDC_FAIL` | Temperature/humidity measurement failed |
| `0x002` | `FLAG_CO_FAIL` | CO ADC batch failed |
| `0x004` | `FLAG_OPT_FAIL` | At least one requested optical measurement failed |
| `0x008` | `FLAG_CO_RAIL` | CO batch was near an ADC rail |
| `0x010` | `FLAG_OPT_RAIL` | At least one optical batch was near an ADC rail |
| `0x020` | `FLAG_CO_UNCAL` | CO calibration is disabled |
| `0x040` | `FLAG_OPT_DISABLED` | Optical measurements were disabled for this record |
| `0x080` | `FLAG_RATIO_INVALID` | Optical ratio could not be calculated |
| `0x100` | `FLAG_PULSE_CUTOFF` | SysTick cut off an optical pulse |

Optical-disabled and uncalibrated flags are expected with the original startup
defaults. A flag describes a specific condition; inspect the associated validity
and measurements before deciding which portions of a record can be used.

## 11. Optional CC3220MODA UART tests

The connection is to the **CC3220MODA module with integrated antenna**, using
module pin numbers 46/47, not a bare CC3220 chip's package numbering.

| MSPM0 connection | CC3220MODA connection |
| --- | --- |
| PB2 / UC3 TX | Pin 47 / GPIO2 configured as UART0_RX |
| PB3 / UC3 RX | Pin 46 / GPIO1 configured as UART0_TX |
| Ground | Module-board ground |

The CC3220 application must configure those UART functions and use the same
baud rate. The default link rate is 115200, 8N1, without hardware flow control.
The module needs its own correctly powered and programmed board.

```text
wifi on
wifi send hello
wifi read
```

`wifi on` enables the MSPM0 UART only. It does not associate with an access point,
install firmware on the module, or imply that AT commands are available. The
module's running application determines what it does with received bytes.

For `wifi loop`, either disconnect/isolate the module and join the MSPM0 PB2/PB3
UART test points, or run an application on the module that echoes the exact
received bytes. A pass verifies that UART echo path, not wireless connectivity.
Restore normal TX-to-RX wiring afterward.

UC0 and UC3 each use a 256-byte receive ring with 255 usable byte positions.
The UART interrupt handler queues bytes; the main loop consumes them. Error
and overflow counters are available through `status`.

## 12. Editable defaults

| Setting | Supplied value | Purpose |
| --- | --- | --- |
| `ADC_VDDA_MV_DEFAULT` | 3300 mV | Voltage used for ADC scaling; replace with the measured reference |
| `STREAM_PERIOD_MS_DEFAULT` | 1000 ms | Initial stream interval |
| `ADC_AVERAGE_SAMPLES` | 16 | Retained samples per CO batch |
| `OPT_AVERAGE_SAMPLES` | 8 | Retained samples per optical dark/lit batch |
| `OPT_SETTLE_US` | 200 µs | Delay after illumination changes |
| `OPT_SAMPLE_GAP_US` | 50 µs | Gap between retained optical readings |
| `OPT_MAX_ON_MS` | 5 ms | Software illumination cutoff |
| `ADC_TIMEOUT_MS` | 2 ms | Maximum wait for an ADC sequence read |
| `I2C_TIMEOUT_MS` | 10 ms | I2C transfer/recovery timing limit used by board routines |
| `UART_TIMEOUT_MS` | 20 ms | Wait limit for UART transmit FIFO space |
| `HDC_CONVERSION_TIMEOUT_MS` | 25 ms | HDC ready-polling deadline |
| `CONSOLE_BAUD` | 115200 | Console-rate definition; the generated `CONSOLE` setup must agree |
| `WIFI_BAUD_DEFAULT` | 115200 | Initial optional UART rate |
| `CO_CALIBRATED_DEFAULT` | 0 | Start with calibrated CO conversion disabled |
| `CO_ZERO_MV_DEFAULT` | 0 | Placeholder, not a measured CO zero |
| `CO_GAIN_UV_PER_PPM_DEFAULT` | 0 | Placeholder; zero gain cannot enable conversion |

Optical enable is set in `sensors_default_config()`. Its supplied value is false.
Changes to compiled defaults require rebuilding and reflashing.
The console's actual UART setup is generated by SysConfig: changing only
`CONSOLE_BAUD` in `settings.h` does not reconfigure UC0 in this version.

## 13. Board and sensor API reference

### Board functions

| Function | Role |
| --- | --- |
| `board_init()` | Run the generated hardware setup once and enable console interrupt handling |
| `board_millis()` | Read the millisecond counter |
| `board_delay_ms()` | Wait using SysTick; requires working interrupts |
| `board_delay_us()` | Approximate short cycle-based delay |
| `board_console_get()` / `board_wifi_get()` | Remove one queued receive byte, if available |
| `board_console_put()` / `board_wifi_put()` | Transmit one byte with bounded FIFO wait |
| `board_console_write()` | Send a NUL-terminated console string |
| `board_wifi_enable()` / `board_wifi_enabled()` | Control/query the local optional UART state |
| `board_counters()` | Take an interrupt-safe snapshot of hardware error counters |
| `board_button_pressed()` | Return false in this profile |
| `board_heartbeat()` | Perform no action in this profile |
| `board_light()` | Turn illumination off or select one LED; both are cleared before selection |
| `board_light_timed_out()` | Read the sticky cutoff state for the latest pulse |
| `board_adc_read()` | Trigger the two-entry ADC sequence and return the requested result |
| `board_i2c_write()` / `board_i2c_read()` | Perform short 1–4 byte I2C transactions with a 7-bit address |
| `board_i2c_recover()` | Release bus lines, attempt up to nine SCL pulses and a STOP, then restore controller routing/setup |

`SysTick_Handler()` maintains time and the pulse cutoff. The console and module
UART handlers drain hardware receive FIFOs into their separate software rings.
`HardFault_Handler()` attempts illumination shutdown and waits for reset.

### Sensor functions

| Function | Role |
| --- | --- |
| `sensors_default_config()` | Load runtime settings from compiled defaults |
| `hdc_probe()` | Find a supported HDC address/ID and initialize one-shot operation |
| `hdc_measure()` | Request fresh temperature/humidity data and convert it to scaled integers |
| `hdc_temperature_centi()` | Convert raw HDC temperature to hundredths of °C |
| `hdc_humidity_centi()` | Convert raw HDC humidity to hundredths of %RH |
| `adc_measure()` | Collect retained ADC readings and calculate mean/min/max |
| `adc_millivolts()` | Convert raw ADC counts using the configured VDDA scaling |
| `co_convert()` | Apply valid signed CO zero/gain calibration and return hundredths of ppm |
| `optical_measure()` | Acquire one dark/lit pair and finish with both LEDs off |
| `optical_ratio()` | Calculate guarded blue/IR × 1000 from signed differences |
| `sensors_sample()` | Acquire one full record, calculate available derived values and set flags/timing |

`adc_stats_t` stores mean/min/max/valid. `hdc_t` stores discovery state and IDs.
`test_config_t` stores runtime settings. `sample_t` contains one complete record
and its validity information. Check each function's success/validity before
using its output.

## 14. Troubleshooting

| Symptom | Checks |
| --- | --- |
| No console text | Correct USB1/debugger connection and COM port, UART jumpers, 115200 8N1, target running, and PA10/PA11 configuration; reset after opening terminal |
| Garbled text | Baud/framing agreement, common ground, signal levels and clock setup |
| `hdc` fails | Module power, SDA/SCL routing, pull-ups and ADDR wiring; then try `i2c recover` and `hdc` |
| I2C bus remains low | Check wiring and devices holding the bus; controller reset alone cannot release an external short or held line |
| CO raw is present but ppm is `NA` | Calibration disabled/incomplete, zero gain or ADC rail condition; inspect `status` and the flags |
| CO ppm has the wrong sign | Check the measured zero and signed gain; do not hide a polarity error with an absolute value |
| Optical columns are `NA` | Run `opt on` for complete records; use `pulse ir`/`pulse blue` to isolate driver/ADC issues |
| Optical ratio alone is `NA` | Weak differences, opposite polarities, clipping or a failed pulse; inspect both dark/lit pairs |
| ADC is near 0 or 4095 | Check analog wiring, front-end supply/output range, ground and ADC reference scaling |
| Pulse cutoff counter rises | Verify ADC operation and scope the measurement duration; avoid debugger halts during active illumination |
| Timeouts never end or millisecond delay stalls | Confirm SysTick counter and interrupt are running and initialization happens once |
| UART overflow/error counters rise | Reduce incoming traffic, check rate/framing and service the queues; use matched 115200 links for bridge tests |
| `wifi loop` times out | Confirm the isolated local loopback or an exact-echo module application; normal module firmware may not echo |
| Calibration/settings disappear | RAM-only behavior is expected; use compiled measured defaults for persistence |
| Button or heartbeat appears inactive | Both APIs are intentionally inactive in this firmware profile |

## 15. Documentation basis and verification limits

This README describes the supplied sensor/board acquisition sources:
`main(2).c`, `board(2).c/.h`, `board_config(2).h`, `sensors(1).c`,
`sensors(2).h`, `settings(2).h`, `test(3).syscfg`, and the supplied generated
`ti_msp_dl_config(1).c/.h`. Parenthesized suffixes identify uploaded copies,
not the intended names of files compiled in CCS.

Documentation was checked against those files. Creating this README did not
build or flash the target, validate assembled hardware, establish optical
settling times, or perform CO calibration. Confirm wiring and generated settings
on the actual board before relying on measurements.

Hardware references:

- [TI LP-MSPM0G5187 user's guide, SLAU967](https://www.ti.com/lit/ug/slau967/slau967.pdf) — debugger, console path and board schematics.
- [TI HDC2021 datasheet](https://www.ti.com/lit/ds/symlink/hdc2021.pdf) — address pin, register interface and sensor operation.
- [TI CC3220MOD/CC3220MODA datasheet](https://www.ti.com/lit/ds/symlink/cc3220moda.pdf) — module pin numbering and UART0 pin functions.

For firmware behavior, the current source and generated configuration are the
reference. Hardware datasheets describe the devices; they do not guarantee that
a particular assembled test module is wired or calibrated correctly.
