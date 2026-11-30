# W123 ESP32 Tachometer

A DIY digital tachometer for a Mercedes-Benz W123 250 (M123 inline-six, electronic transistorized ignition). An ESP32-C3 Super Mini reads the ignition module's tach signal through a 4N35 optocoupler, filters ignition noise in software, and displays engine speed on a 4-digit 7-segment display. It also streams CSV telemetry over USB serial at 10 Hz so you can log and analyze engine behavior on a laptop while tuning.

It is built to be easy to copy: a handful of cheap parts on a breadboard and a single Arduino sketch.

![Breadboard layout](images/tachometer_breadboard.png)

## Features

* **Optically isolated input:** Reads a 12 V tach signal safely through a 4N35 optocoupler with 3.3 V logic on the ESP32, using an input voltage divider (`R1` + `R2`) to block low-voltage switching transients before they trigger the LED.
* **Interrupt-driven timing:** Measures pulse timestamps in microseconds using hardware interrupts—no polling.
* **Software noise & misfire handling (no input capacitors needed):**
  * **Adaptive blanking gate (78%):** Ignores coil dwell-start transients and ignition ringing arriving closer than 78% of the expected spark period.
  * **Startup lock validation:** Requires two consecutive intervals within ±25% before locking on, preventing key-on switch bounce from poisoning the baseline.
  * **Missed-pulse recovery:** Interpolates dropped pulses (up to 4× the expected period) so occasional misfires don't cause false RPM dips.
  * **6-pulse firing-cycle window:** Averages across one full engine cycle (every cylinder once) so cylinder-to-cylinder firing differences cancel out cleanly.
* **Smooth 4-digit readout:** Refreshed at 4 Hz with a display-only exponential moving average (EMA) and rounded to the nearest 5 RPM to keep idle readings steady without adding lag to the CSV log. Shows `- - - -` while locking onto the signal and `0` with a blinking colon when the engine is stopped.
* **10 Hz CSV telemetry:** Logs unsmoothed 6-pulse RPM, raw interval RPM, rejected noise counts, and recovered pulses at 115200 baud, while running completely standalone with no computer attached.
* **Configurable:** Every pin, timing, smoothing, and filter threshold is a constant at the top of the sketch.

## How it works

1. **Ignition signal:** The W123 ignition module outputs one 12 V square-wave pulse per spark on its tach pin. A six-cylinder, four-stroke engine sparks three times per crank revolution, so `RPM = (frequency × 60) ÷ 3 = frequency × 20`.
2. **Optocoupler input divider:** Each pulse drives the LED inside the 4N35 through `R1` (`2.2 kΩ`), while `R2` (`1 kΩ`) across pins 1 and 2 forms a divider that raises the LED turn-on threshold to ~3.8 V—shunting ground bounce and low-voltage switching transients while still delivering ~3.7–4.8 mA on real 12–14 V pulses. `D1` protects the LED against reverse-voltage spikes.
3. **3.3 V logic:** The 4N35's phototransistor pulls GPIO 3 to GND on every pulse, and `R3` pulls it back up to 3.3 V.
4. **ISR pulse tracker:** A falling-edge interrupt records timestamps in microseconds:
   * **Lock-on:** At startup, it waits for two consecutive intervals that match within ±25% (ignoring anything shorter than `gateFloorUs`, default 3,000 µs).
   * **Blanking gate:** Once locked, any pulse arriving sooner than 78% of the expected period is rejected as dwell-start noise or coil ringing.
   * **Gap recovery:** If a pulse arrives ~2× to 4× late, evenly spaced synthetic timestamps are inserted so the rolling window stays accurate.
   * **Cycle averaging:** Each valid pulse updates the expected period across up to 6 intervals (one complete firing cycle).
5. **Output:** Ten times a second (`10 Hz`) the sketch computes the 6-pulse-span RPM and prints a CSV row over USB Serial. Four times a second (`4 Hz`) it applies the display-only EMA filter, rounds to the nearest 5 RPM, and updates the HT16K33 display.

## Parts

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | ESP32-C3 Super Mini | Any ESP32 works if you adjust the pin constants in the sketch |
| 1 | 4N35 optocoupler | DIP-6 |
| 1 | R1, 2.2 kΩ resistor | 1/4 W series current-limiting resistor (~3.7–4.8 mA into LED at 12–14.4 V) |
| 1 | R2, 1 kΩ resistor | 1/4 W parallel shunt across 4N35 pins 1–2 (raises turn-on threshold to ~3.8 V) |
| 1 | R3, 4.7 kΩ resistor | Pull-up from GPIO 3 to 3V3 (5.1 kΩ also works) |
| 1 | D1, 1N4007 diode | Reverse-polarity protection across the 4N35 LED |
| 1 | 4-digit 7-segment display with HT16K33 I2C backpack | Default address `0x70` (A0–A2 pads open) |
| 1 | 2-pin screw terminal | Optional, for the two car wires |
| – | Breadboard and jumper wires | |

## Wiring

![Schematic](images/tachometer_schematic.png)

| From | To |
| --- | --- |
| Car TACH signal | R1 (2.2 kΩ), then 4N35 pin 1 (Anode) |
| Car ground | 4N35 pin 2 (Cathode) |
| R2 (1 kΩ) | Across 4N35 pins 1 and 2 (in parallel with D1) |
| D1 (1N4007) | Across 4N35 pins 1 and 2, band (cathode) on the pin 1 side |
| 4N35 pin 5 (Collector) | ESP32 GPIO 3, and R3 (4.7 kΩ) to ESP32 3V3 |
| 4N35 pin 4 (Emitter) | ESP32 GND |
| 4N35 pins 3 and 6 | Not connected |
| Display `+` (VDD) | ESP32 3V3 |
| Display `−` (GND) | ESP32 GND |
| Display `SDA` (D) | ESP32 GPIO 6 |
| Display `SCL` (C) | ESP32 GPIO 7 |

4N35 pinout, seen from above with the notch or dot at the top:

```text
        ┌──╰╯──┐
 1  A   │●     │  6  B  (not used)
 2  K   │      │  5  C
 3  NC  │      │  4  E
        └──────┘
```

### Important wiring notes

* **Keep grounds isolated:** The car side (TACH, car ground, R1, R2, D1, 4N35 pins 1–2) shares **no wire** with the ESP32 side. Do not connect car ground to ESP32 GND, or you defeat the optocoupler isolation.
* **Breadboard rails:** On the breadboard diagram, the lower rails carry the car side (`TACH` on `+`, car ground on `−`), and the upper rails carry the ESP32's `3V3` and `GND`. Do not mix them up. *(Note: `R2` was added across 4N35 pins 1 and 2 after the initial Fritzing diagram was drawn.)*
* **No filter capacitors:** Do not add a debounce capacitor across GPIO 3—the input divider and software adaptive gate handle transients cleanly, and capacitive loading slows the 4N35 edges.
* **Display brightness:** Powered from 3.3 V. Brightness is set to maximum (`15`, range `0–15`) via `display.setBrightness(15)` in `setup()`.
* **Diagram symbol:** The Fritzing drawings depict Adafruit's 14-segment alphanumeric backpack as the display part, while the sketch is written for a standard 4-digit 7-segment HT16K33 display.

## Software setup

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. In **Boards Manager**, install **esp32 by Espressif Systems**.
3. In **Library Manager**, install **HT16K33** by Rob Tillaart.
4. Select **Tools → Board → ESP32C3 Dev Module**, and set **Tools → USB CDC On Boot: Enabled** (required for Serial Monitor output over native USB).
5. Open `w123_esp32_tachometer/w123_esp32_tachometer.ino` and upload it.
6. Open the Serial Monitor at **115200 baud**.

> **Tip:** If the ESP32-C3 does not show up as a serial port, hold the **BOOT** button while plugging in the USB cable, release it, and select the newly detected port.

## Bench test before installing

You can verify the entire circuit and firmware on your desk using the ESP32's built-in PWM generator before connecting anything to the car:

1. Disconnect the car wires. Temporarily replace R1 with a **330 Ω** resistor from **GPIO 5** to 4N35 pin 1, and connect 4N35 pin 2 to **ESP32 GND** (you can leave R2 and D1 in place).
2. Add the following snippet at the end of `setup()` (use the 3.x version for Espressif ESP32 core 3.0+, or 2.x for older cores):

```cpp
// ESP32 Arduino core 3.x
ledcAttach(5, 50, 12);   // GPIO 5, 50 Hz, 12-bit resolution
ledcWrite(5, 2048);      // 50% duty cycle

// ESP32 Arduino core 2.x
ledcSetup(0, 50, 12);
ledcAttachPin(5, 0);
ledcWrite(0, 2048);
```

3. Upload and check the output: 50 Hz × 20 = **1000 RPM** on the display and `1000.0` in the Serial Monitor CSV log. Changing `50` to `100` should read **2000 RPM**.
4. Remove the test lines and restore the 2.2 kΩ resistor (R1) before installing in the car.

## Installing in the car

* **Signal source:** Connect to the tach output of the ignition control module (the `TD` or `TACH` diagnostic terminal on a W123), **never** the ignition coil primary (`-` / `1`) terminal. The module outputs a conditioned 12 V square wave, whereas the coil primary spikes to hundreds of volts.
* **Verify with a multimeter first:** With the engine idling, a multimeter in `Hz` mode between the tach terminal and chassis ground should read roughly **RPM ÷ 20** (~35–45 Hz at normal idle). In DC volts mode, the reading depends on dwell/duty cycle and will read lower than 12 V.
* **Car connections:** Only two wires go to the car—`TACH` and chassis ground.
* **Powering the ESP32:** Feed 5 V into the Super Mini's USB-C port using a quality 12 V-to-5 V automotive USB adapter. Do not feed 12 V directly to any pin on the board.

## Display states

| Display | Meaning |
| --- | --- |
| `- - - -` | Waiting to lock onto two consistent spark intervals |
| Number (e.g. `800`) | Engine RPM, smoothed with the display EMA and rounded to the nearest `5` |
| `0` + blinking colon | No pulses received for `0.8 s` (engine stopped or no signal) |

## Serial CSV telemetry

The Serial Monitor outputs unsmoothed CSV rows at **10 Hz** (`115200` baud) so you can log runs directly to a `.csv` file:

```text
ms,rpm,raw_rpm,rejected,filled,min_us,max_us
1420,812.4,815.2,0,0,24530,24710
```

| Column | Description |
| --- | --- |
| `ms` | Milliseconds since boot |
| `rpm` | 6-pulse firing-cycle RPM (`0.1` resolution; blank while collecting the first 6 intervals) |
| `raw_rpm` | Instantaneous RPM from the single newest interval (useful for comparing against the 6-pulse average) |
| `rejected` | Noise/ringing pulses blocked by the adaptive gate since the previous row |
| `filled` | Missed pulses interpolated since the previous row |
| `min_us`, `max_us` | Shortest and longest spark intervals (µs) within the current 6-pulse window |

## Configuration

All tunable parameters are grouped under `SETTINGS` at the top of the sketch:

| Constant | Default | Description |
| --- | --- | --- |
| `pulsesPerRev` | `3.0f` | Sparks per crank revolution (`cylinders ÷ 2` for 4-stroke: `2.0` for 4-cyl, `3.0` for 6-cyl, `4.0` for 8-cyl) |
| `windowPulses` | `6` | Intervals averaged per reading (`6` = one complete firing cycle on a 6-cylinder engine) |
| `gateFloorUs` | `3000` | Absolute minimum pulse spacing in µs (`3000 µs` = 6,666 RPM ceiling), also used as the blanking floor before lock-on |
| `maxFill` | `4` | Maximum consecutive missed pulses to interpolate before treating a gap as a restart |
| `relockRejects` | `8` | Consecutive gate rejections before resetting and relocking onto the signal |
| `timeoutUs` | `800000` | Timeout in µs (`0.8 s` ≈ 25 RPM) before declaring the engine stopped |
| `sampleMs` | `100` | RPM calculation and CSV log interval (`100 ms` = 10 Hz) |
| `displayMs` | `250` | Display refresh interval (`250 ms` = 4 Hz) |
| `displayStep` | `5` | Rounding step for the 7-segment display (`1` = unrounded) |
| `displayEmaAlpha` | `0.35f` | Display-only EMA smoothing factor (`0.0–1.0`; lower = calmer readout, higher = faster response; does not affect CSV log) |
| `sdaPin`, `sclPin` | `6`, `7` | I2C pins for the HT16K33 display |
| `tachPin` | `3` | GPIO connected to 4N35 pin 5 (Collector) |

> **Using on other engines:** Keep `gateFloorUs` below the shortest real spark interval at redline:
>
> `gateFloorUs < 60,000,000 ÷ (max RPM × pulsesPerRev)`
>
> For example, a V8 (`pulsesPerRev = 4.0`) at 6,000 RPM has 2,500 µs between sparks, so `3000` would reject real high-RPM pulses.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Nothing in Serial Monitor | Ensure **USB CDC On Boot: Enabled** is selected, baud rate is `115200`, press Reset after opening the monitor, and verify you are using a data-capable USB cable |
| Stuck on `0` with blinking colon | Check 4N35 pinout (pins 2, 4, and 5 are easy to swap), D1 polarity, confirm R2 is `1 kΩ` (not too low), and verify the TACH wire has a pulsing signal |
| Stuck on `- - - -` or erratic readings | Check the `rejected` column in the Serial Monitor. Verify car ground is connected to 4N35 pin 2, R2 (`1 kΩ`) is fitted across pins 1–2, R3 (`4.7 kΩ`) is pulling GPIO 3 to 3V3, and no capacitor is fitted on GPIO 3 |
| Non-zero `filled` counts at steady cruise | Weak optocoupler LED drive or loose tach connection—check R1/R2 values and terminal connections |
| Display blank (`Display not found` in Serial) | Check SDA (`GPIO 6`), SCL (`GPIO 7`), 3V3/GND power, and confirm the HT16K33 I2C address is `0x70` |

## Calibration & accuracy

Timing relies on the ESP32's crystal-controlled `micros()` clock (accurate to a few tens of ppm), so reading accuracy depends only on `pulsesPerRev` matching your ignition system. If you compare the readout against a timing light or optical tachometer at idle and at 2,500–3,000 RPM, any constant percentage offset indicates `pulsesPerRev` needs adjustment.

## Repository layout

```text
w123_esp32_tachometer/   Arduino sketch (.ino)
images/                  Fritzing schematic and breadboard wiring diagrams
README.md                Project documentation
```

## Disclaimer

This project connects to a vehicle's electrical system. Build and install it at your own risk. Always verify signals with a multimeter before connecting hardware, and disconnect the battery before modifying vehicle wiring.

## Credits

* [HT16K33 library](https://github.com/RobTillaart/HT16K33) by Rob Tillaart.
* Wiring diagrams created with [Fritzing](https://fritzing.org), using the ESP32-C3 Super Mini part by Peter Van Epp.