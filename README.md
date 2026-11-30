# W123 ESP32 Tachometer

A DIY tachometer for a Mercedes-Benz W123 250 (inline-six, electronic ignition). An ESP32-C3 Super Mini reads the ignition module's tach signal through a 4N35 optocoupler, filters it, and shows engine speed on a 4-digit display. It also prints frequency and RPM over USB serial, so you can log it on a laptop while tuning.

It is built to be easy to copy: a handful of cheap parts on a breadboard and one Arduino sketch.

![Breadboard layout](images/tachometer_breadboard.png)

## Features

- Reads a 12 V tach signal safely: optocoupler input stage, 3.3 V logic on the ESP32.
- Interrupt-driven timing in microseconds, no polling.
- Noise tolerant: a trimmed mean over the last 12 pulse intervals ignores stray pulses but still averages out cylinder-to-cylinder differences.
- 4-digit display with RPM rounded to the nearest 5. It shows dashes while collecting the first readings and a blinking colon when no pulses arrive.
- Serial output at 115200 baud, and it keeps running with no computer attached.
- Every filter setting is a constant at the top of the sketch.

## How it works

1. The ignition module outputs one pulse per spark, a 12 V square wave on its tach pin. A six-cylinder four-stroke engine sparks three times per crank revolution, so **RPM = frequency × 60 ÷ 3 = frequency × 20**.
2. The pulse drives the LED inside the 4N35 through R1 (about 5 mA). D1 protects that LED against reverse voltage.
3. The 4N35's phototransistor pulls GPIO 3 to ground on every pulse, and R3 pulls it back up to 3.3 V.
4. A falling-edge interrupt stores the time between pulses. A pulse closer than 3 ms to the previous one is ignored as noise.
5. Four times a second the sketch takes the last 12 intervals, sorts them, drops the shortest 3 and longest 3, and averages the middle 6. For a six-cylinder engine that is one full engine cycle. The result is converted to RPM.

## Parts

| Qty | Part | Notes |
|---|---|---|
| 1 | ESP32-C3 Super Mini | Any ESP32 works if you change the pin numbers in the sketch |
| 1 | 4N35 optocoupler | DIP-6 |
| 1 | R1, 2.2 kΩ resistor | 1/4 W. About 5 mA into the 4N35 LED at 12 V. 2 kΩ works too |
| 1 | R3, 4.7 kΩ resistor | Pull-up from GPIO 3 to 3V3. 5.1 kΩ works too |
| 1 | D1, 1N4007 diode | Any general-purpose diode will do |
| 1 | 4-digit display on an HT16K33 I2C backpack | Address 0x70 (the default, with the A0–A2 pads open) |
| 1 | 2-pin screw terminal | Optional, for the two car wires |
| – | Breadboard and jumper wires | |

## Wiring

![Schematic](images/tachometer_schematic.png)

| From | To |
|---|---|
| Car TACH signal | R1 (2.2 kΩ), then 4N35 pin 1 |
| Car ground | 4N35 pin 2 |
| D1 | Across 4N35 pins 1 and 2, band (cathode) on the pin 1 side |
| 4N35 pin 5 (collector) | ESP32 GPIO 3, and R3 (4.7 kΩ) to ESP32 3V3 |
| 4N35 pin 4 (emitter) | ESP32 GND |
| 4N35 pins 3 and 6 | Not connected |
| Display + (VDD) | ESP32 3V3 |
| Display − (GND) | ESP32 GND |
| Display SDA (D) | ESP32 GPIO 6 |
| Display SCL (C) | ESP32 GPIO 7 |

4N35 pinout, seen from above with the notch or dot at the top:

```
        ┌──╰╯──┐
 1  A   │●     │  6  B  (not used)
 2  K   │      │  5  C
 3  NC  │      │  4  E
        └──────┘
```

Notes:

- The car side (TACH, car ground, R1, D1, pins 1 and 2) shares no wire with the ESP32 side. Do not connect car ground to the ESP32's GND.
- On the breadboard drawing the lower rails carry the car side (TACH on the + rail, car ground on the − rail). The upper rails are the ESP32's 3V3 and GND. Do not mix them up.
- The display is powered from 3.3 V. If you want it brighter, `display.setBrightness()` goes from 0 to 15 (the sketch uses 15).
- The drawings show Adafruit's 14-segment alphanumeric backpack as the display symbol. The sketch itself is written for a 4-digit 7-segment HT16K33 display.

## Software setup

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. In Boards Manager, install **esp32 by Espressif Systems**.
3. In Library Manager, install **HT16K33** by Rob Tillaart.
4. Select Tools → Board → **ESP32C3 Dev Module**, and set Tools → **USB CDC On Boot: Enabled**. Without that setting nothing appears in the Serial Monitor.
5. Open `w123_esp32_tachometer/w123_esp32_tachometer.ino` and upload it.
6. Open the Serial Monitor at **115200 baud**.

If the board is not detected for upload, hold the BOOT button while plugging in the USB cable, then release it and select the new port.

## Test it on the bench first

Test the whole chain before connecting anything to the car. The ESP32 can generate its own test pulses.

1. Disconnect the car wires. Replace R1 with a 330 Ω resistor from **GPIO 5** to 4N35 pin 1, and connect 4N35 pin 2 to the ESP32's GND.
2. Add this to the end of `setup()`. Use the core 3.x version if your Espressif core is 3.0 or newer, otherwise the 2.x version:

   ```cpp
   // core 3.x
   ledcAttach(5, 50, 12);   // pin, 50 Hz, 12-bit
   ledcWrite(5, 2048);      // 50 % duty

   // core 2.x
   ledcSetup(0, 50, 12);
   ledcAttachPin(5, 0);
   ledcWrite(0, 2048);
   ```

3. You should read about **50.0 Hz and 1000 RPM**. Change the frequency to 100 and it should read 2000 RPM. Then remove the test lines and restore R1.

## Installing it in the car

- **Signal source:** use the tach output of the ignition control module (the TD or TACH terminal on a W123), not the raw coil terminal. The module's tach output is a conditioned 12 V pulse. The coil's primary side can spike to hundreds of volts, which this input stage is not designed for.
- **Check the signal first.** With the engine running, a multimeter in Hz mode on the tach wire should read roughly RPM ÷ 20 on a six-cylinder engine (about 25–45 Hz at a normal idle). In DC mode the reading depends on the duty cycle, so it will not be a clean 12 V.
- **Wires to the car:** only the TACH wire and a chassis ground.
- **Power:** the schematic does not include a supply. The simplest option is a decent 12 V to 5 V USB car adapter into the board's USB-C port. Do not feed 12 V to the board.

## What the display shows

| Display | Meaning |
|---|---|
| `- - - -` | Collecting the first 12 pulse intervals (about half a second at idle) |
| Number | RPM, rounded to the nearest 5 |
| `0` with a blinking colon | No pulses for 0.5 s: engine off or no signal |

The Serial Monitor prints a line four times a second:

```
Frequency: 31.2 Hz | RPM: 625
```

## Configuration

These constants are at the top of the sketch.

| Setting | Default | What it does |
|---|---|---|
| `pulsesPerRev` | `3.0` | Ignition pulses per crank revolution, which is cylinders ÷ 2 for a four-stroke engine with one pulse per spark (4-cyl: 2, 6-cyl: 3, 8-cyl: 4) |
| `useTrimmedMean` | `true` | `false` shows the newest interval only, with no filtering |
| `numSamples` | `12` | Number of recent intervals in the window. More is steadier but slower |
| `trimDivisor` | `4` | Fraction dropped from each end: 4 is a quarter, 3 is a third, 0 is a plain average. 1 and 2 are not allowed |
| `displayStep` | `5` | Round the displayed RPM to this step. Use 1 for exact values |
| `debounceUs` | `3000` | Ignore pulses closer together than this many microseconds |
| `timeoutUs` | `500000` | No pulse for this long means the engine has stopped |
| `sdaPin`, `sclPin` | `6`, `7` | I2C pins for the display |

For other engines, keep `debounceUs` below the shortest real interval, which is `60,000,000 ÷ (max RPM × pulsesPerRev)` microseconds. For example, an eight-cylinder engine at 6000 RPM has 2500 µs between pulses, so 3000 would reject real pulses.

## Troubleshooting

| Symptom | Check |
|---|---|
| Nothing in the Serial Monitor | USB CDC On Boot is Enabled, baud is 115200, press the board's reset button after opening the monitor, and use a data USB cable |
| Always `0` | 4N35 pins 2, 4 and 5 (they are easy to swap), D1 orientation, and that the TACH wire actually carries a signal |
| Reading far too high | Noise or a bad ground. Check the 4N35 wiring and the pull-up. A 100 nF capacitor on GPIO 3 made the reading **worse** in testing, so the final build has none |
| Occasional jumps of a few hundred RPM | Raise `numSamples` (for example 16) with `trimDivisor` 4, or check for loose wires |
| Display blank, and `Display not found` in the Serial Monitor | Wiring of SDA (GPIO 6) and SCL (GPIO 7), power, and the I2C address (0x70) |

## Accuracy

The timing uses the ESP32's `micros()` clock, which is accurate to a few ppm, so the reading is limited by the `pulsesPerRev` value being right for your engine. It has not been checked against a reference tachometer; at idle it matched the expected engine speed. If you can, compare it with a timing light or an optical tach at idle and at 2,000–3,000 RPM. A fixed ratio between the two means the pulses-per-revolution value is wrong.

## Repository layout

```
w123_esp32_tachometer/   Arduino sketch
images/                  Schematic and breadboard wiring images
```

## Disclaimer

This project connects to a car's electrical system. Build and install it at your own risk. Check the signal with a multimeter before connecting anything, and disconnect the battery before working on the car's wiring.

## Credits

- [HT16K33 library](https://github.com/RobTillaart/HT16K33) by Rob Tillaart.
- The wiring images were made with [Fritzing](https://fritzing.org). The ESP32-C3 Super Mini graphic in them comes from a Fritzing part by Peter Van Epp.
