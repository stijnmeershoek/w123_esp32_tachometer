# W123 ESP32 Tachometer

A DIY digital tachometer for a Mercedes-Benz W123 250 (M123 inline-six, electronic transistorized ignition). An ESP32-C3 Super Mini reads the ignition module's tach signal through a 4N35 optocoupler, reconstructs clean firing intervals in software, and displays engine speed on a 4-digit 7-segment display. It also streams CSV telemetry over USB serial at 10 Hz so you can capture runs with CoolTerm and plot engine behavior on a laptop while tuning carburetors and ignition timing.

It is built to be easy to copy: a handful of cheap parts on a breadboard, a single Arduino sketch, and a small Python plotting script.

![Breadboard layout](images/tachometer_breadboard.png)

## Features

* **Optically isolated input:** Reads a 12 V tach signal safely through a 4N35 optocoupler with 3.3 V logic on the ESP32. Driven directly through a single series resistor (`R1 = 2.2 kΩ`) so the optocoupler LED saturates cleanly without chattering in its linear region.
* **Interrupt-driven timing:** Measures spark intervals in microseconds using a lightweight falling-edge hardware interrupt—no polling.
* **Stateless software noise & misfire handling (no input capacitors or `R2` divider needed):**
  * **Hardware debounce floor (`minPulseUs`):** Ignores high-frequency switching glitches arriving closer than `2,500 µs` (8,000 RPM ceiling).
  * **Stateless Interval Coalescing:** Uses the 75th percentile of the last 12 raw intervals as a reference firing period, stitching split sub-intervals (caused by secondary ignition ringing/dwell edges) back into whole cylinder firing periods without maintaining any lock-on state that could false-lock onto half-RPM.
  * **Trimmed-mean cycle averaging:** Drops the shortest and longest reconstructed firing cycles and averages the remaining cycles across the 12-interval window, canceling cylinder-to-cylinder distributor cam-lobe variance with zero systematic offset.
* **Smooth 4-digit readout:** Refreshed at 4 Hz with a display-only exponential moving average (EMA) and rounded to the nearest 5 RPM to keep idle readings steady without adding lag to the CSV log. Shows `- - - -` while filling the initial 12-interval buffer and `0` with a blinking colon when the engine is stopped.
* **10 Hz CSV telemetry & plotting:** Logs unsmoothed RPM, raw instantaneous RPM, rejected sub-debounce glitch counts, and min/max raw intervals at 115200 baud (captured via CoolTerm) and visualizes runs with `plot_rpm.py`, while running completely standalone with no computer attached.
* **Configurable:** Every pin, timing, smoothing, and filter threshold is a constant at the top of the sketch.

## How it works

1. **Ignition signal:** The W123 ignition module outputs one 12 V square-wave pulse per spark on its tach pin. A six-cylinder, four-stroke engine sparks three times per crank revolution, so `RPM = (frequency × 60) ÷ 3 = frequency × 20`.
2. **Optocoupler input stage:** Each pulse drives the LED inside the 4N35 directly through `R1` (`2.2 kΩ`), delivering \~5–6 mA on 12–14.4 V pulses so the phototransistor saturates cleanly. `D1` (`1N4007`) across pins 1 and 2 protects the LED against reverse-voltage spikes. *(No parallel `R2` resistor is used, as dividing the input puts the 4N35 LED near its conduction threshold and causes high-frequency oscillation.)*
3. **3.3 V logic:** The 4N35's phototransistor pulls GPIO 3 to GND on every pulse, and `R3` (`4.7 kΩ`) pulls it back up to 3.3 V.
4. **Stateless ISR & interval coalescing:**
   * **Capture:** A falling-edge interrupt records raw microsecond deltas (`dt`) into a 16-entry ring buffer, rejecting only glitches shorter than `minPulseUs` (`2,500 µs`).
   * **Reference period:** At each `10 Hz` sample, the sketch sorts a copy of the latest `12` intervals and picks the 75th percentile (`sorted[9]`), which is immune to split intervals (short) and up to 3 missed sparks (long).
   * **Coalescing & trimming:** Adjacent sub-intervals whose sum matches the reference period better than a single piece are merged back into a single firing period. The reconstructed firing periods are then sorted, the lowest and highest outliers are trimmed, and the remaining periods are averaged.
5. **Output:** Ten times a second (`10 Hz`) the sketch computes the coalesced RPM and prints a CSV row over USB Serial. Four times a second (`4 Hz`) it applies the display-only EMA filter, rounds to the nearest 5 RPM, and updates the HT16K33 display.

## Parts

| Qty | Part | Notes |
| --- | --- | --- |
| 1 | ESP32-C3 Super Mini | Any ESP32 works if you adjust the pin constants in the sketch |
| 1 | 4N35 optocoupler | DIP-6 |
| 1 | R1, 2.2 kΩ resistor | 1/4 W series current-limiting resistor (\~5–6 mA into LED at 12–14.4 V) |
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

* **Keep grounds isolated:** The car side (TACH, car ground, R1, D1, 4N35 pins 1–2) shares **no wire** with the ESP32 side. Do not connect car ground to ESP32 GND, or you defeat the optocoupler isolation.
* **Breadboard rails:** On the breadboard diagram, the lower rails carry the car side (`TACH` on `+`, car ground on `−`), and the upper rails carry the ESP32's `3V3` and `GND`. Do not mix them up.
* **No parallel input resistor or filter capacitors:** Leave 4N35 pins 1–2 with only `D1` across them (no `1 kΩ` shunt resistor), and do not add a capacitor across GPIO 3—capacitive loading slows the 4N35 edges, while the stateless interval-coalescing filter handles secondary ignition ringing cleanly in software.
* **Display brightness:** Powered from 3.3 V. Brightness is set to maximum (`15`, range `0–15`) via `display.setBrightness(15)` in `setup()`.
* **Diagram symbol:** The Fritzing drawings depict Adafruit's 14-segment alphanumeric backpack as the display part, while the sketch is written for a standard 4-digit 7-segment HT16K33 display.

## Software setup

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. In **Boards Manager**, install **esp32 by Espressif Systems**.
3. In **Library Manager**, install **HT16K33** by Rob Tillaart.
4. Select **Tools → Board → ESP32C3 Dev Module**, and set **Tools → USB CDC On Boot: Enabled** (required for Serial Monitor output over native USB).
5. Open `w123_esp32_tachometer/w123_esp32_tachometer.ino` and upload it.
6. Open the Serial Monitor (or [CoolTerm](https://freeware.the-meiers.org/)) at **115200 baud**.

> **Tip:** If the ESP32-C3 does not show up as a serial port, hold the **BOOT** button while plugging in the USB cable, release it, and select the newly detected port.

## Bench test before installing

You can verify the entire circuit and firmware on your desk using the ESP32's built-in PWM generator before connecting anything to the car:

1. Disconnect the car wires. Temporarily replace R1 with a **330 Ω** resistor from **GPIO 5** to 4N35 pin 1, and connect 4N35 pin 2 to **ESP32 GND** (you can leave D1 in place).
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
* **Verify with a multimeter first:** With the engine idling, a multimeter in `Hz` mode between the tach terminal and chassis ground should read roughly **RPM ÷ 20** (\~28–45 Hz at normal idle). In DC volts mode, the reading depends on dwell/duty cycle and will read lower than 12 V.
* **Car connections:** Only two wires go to the car—`TACH` and chassis ground.
* **Powering the ESP32:** Feed 5 V into the Super Mini's USB-C port using a quality 12 V-to-5 V automotive USB adapter. Do not feed 12 V directly to any pin on the board.

## Display states

| Display | Meaning |
| --- | --- |
| `- - - -` | Collecting the initial 12 spark intervals (\~0.4 s at idle) |
| Number (e.g. `580`) | Engine RPM, smoothed with the display EMA and rounded to the nearest `5` |
| `0` + blinking colon | No pulses received for `0.8 s` (engine stopped or no signal) |

## Serial CSV telemetry & plotting

The microcontroller outputs unsmoothed CSV rows at **10 Hz** (`115200` baud) so you can capture runs directly to a `.csv` file:

```text
ms,rpm,raw_rpm,rejected,min_us,max_us
1420,812.4,815.2,0,24530,24710
```

| Column | Description |
| --- | --- |
| `ms` | Milliseconds since boot |
| `rpm` | Coalesced & trimmed-mean RPM (`0.1` resolution; blank while collecting the first 12 intervals) |
| `raw_rpm` | Instantaneous RPM from the single newest interval (shows uncoalesced spark/ringing intervals for comparison) |
| `rejected` | Sub-debounce glitches (`< minPulseUs`) blocked in the ISR since the previous row |
| `min_us`, `max_us` | Shortest and longest raw intervals (µs) within the current 12-interval window |

### Capturing data with CoolTerm

1. Open [CoolTerm](https://freeware.the-meiers.org/), select the ESP32 serial port, and set the baud rate to **115200**.
2. Click **Connect**, then choose **Connection → Capture to Text/Binary File → Start...** and save the log with a `.csv` extension (e.g., `data_new_2.csv`).
3. When finished, stop the capture and remove the `# Mercedes W123 250 Tachometer Ready...` banner line at the top if present so the CSV header (`ms,rpm,raw_rpm,rejected,min_us,max_us`) is on line 1.

### Plotting logs with `plot_rpm.py`

A Python plotting script (`plot_rpm.py`) is included in the repository root to inspect filtered `rpm` against `raw_rpm` and zoom into specific sections of a run with an interactive time-range slider:

```bash
pip install matplotlib
python plot_rpm.py                  # reads data_new_2.csv by default
python plot_rpm.py your_log.csv     # reads a custom CSV file
```

![Sample RPM plot](images/rpm_graph.png)

## Configuration

All tunable parameters are grouped under `SETTINGS` at the top of the sketch:

| Constant | Default | Description |
| --- | --- | --- |
| `pulsesPerRev` | `3.0f` | Sparks per crank revolution (`cylinders ÷ 2` for 4-stroke: `2.0` for 4-cyl, `3.0` for 6-cyl, `4.0` for 8-cyl) |
| `minPulseUs` | `2500` | Minimum pulse spacing in µs (`2500 µs` = 8,000 RPM ceiling on a 6-cylinder) |
| `timeoutUs` | `800000` | Timeout in µs (`0.8 s` ≈ 25 RPM) before declaring the engine stopped |
| `winIntervals` | `12` | Number of recent raw intervals analyzed per sample (\~414 ms span at idle, \~60 ms at 4,000 RPM) |
| `sampleMs` | `100` | RPM calculation and CSV log interval (`100 ms` = 10 Hz) |
| `displayMs` | `250` | Display refresh interval (`250 ms` = 4 Hz) |
| `displayStep` | `5` | Rounding step for the 7-segment display (`1` = unrounded) |
| `displayEmaAlpha` | `0.35f` | Display-only EMA smoothing factor (`0.0–1.0`; lower = calmer readout, higher = faster response; does not affect CSV log) |
| `sdaPin`, `sclPin` | `6`, `7` | I2C pins for the HT16K33 display |
| `tachPin` | `3` | GPIO connected to 4N35 pin 5 (Collector) |

> **Using on other engines:** Keep `minPulseUs` below the shortest real spark interval at redline:
>
> `minPulseUs < 60,000,000 ÷ (max RPM × pulsesPerRev)`
>
> For example, a V8 (`pulsesPerRev = 4.0`) at 6,000 RPM has 2,500 µs between sparks, so lower `minPulseUs` to `2000`.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Nothing in Serial Monitor | Ensure **USB CDC On Boot: Enabled** is selected, baud rate is `115200`, press Reset after opening the monitor, and verify you are using a data-capable USB cable |
| Stuck on `0` with blinking colon | Check 4N35 pinout (pins 2, 4, and 5 are easy to swap), D1 polarity, confirm R1 is `2.2 kΩ` (with no parallel R2 resistor), and verify the TACH wire has a pulsing signal |
| High `rejected` counts (`>100` per row) | Confirm no parallel shunt resistor (`R2`) is fitted across 4N35 pins 1–2 and no filter capacitor is fitted on GPIO 3 |
| Display blank (`Display not found` in Serial) | Check SDA (`GPIO 6`), SCL (`GPIO 7`), 3V3/GND power, and confirm the HT16K33 I2C address is `0x70` |

## Calibration & accuracy

Timing relies on the ESP32's crystal-controlled `micros()` clock (accurate to a few tens of ppm), and the stateless interval-coalescing + trimmed-mean algorithm introduces **zero systematic offset** across the RPM range (validated within `0.2 RPM` of steady-state firing speed). If you compare the readout against a timing light or optical tachometer at idle and at 2,500–3,000 RPM, any constant percentage offset indicates `pulsesPerRev` needs adjustment.

## Repository layout

```text
w123_esp32_tachometer/   Arduino sketch (.ino)
images/                  Fritzing schematic, breadboard diagram, and sample RPM plot (rpm_graph.png)
plot_rpm.py              Interactive Matplotlib CSV plotter with time-range slider
README.md                Project documentation
```

## Disclaimer

This project connects to a vehicle's electrical system. Build and install it at your own risk. Always verify signals with a multimeter before connecting hardware, and disconnect the battery before modifying vehicle wiring.

## Credits

* [HT16K33 library](https://github.com/RobTillaart/HT16K33) by Rob Tillaart.
* Wiring diagrams created with [Fritzing](https://fritzing.org), using the ESP32-C3 Super Mini part by Peter Van Epp.