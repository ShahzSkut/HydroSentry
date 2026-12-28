# HydroSentry

Autonomous, edge-AI enhanced flash-flood early warning system powered by micro-renewables (solar and hydro) for remote recreational rivers.

## Project structure

- `.github/workflows/` — CI workflows for linting, builds, and tests.
- `firmware/` — ESP32-S3 Arduino IDE sketches and reusable firmware modules.
- `ai-model/` — audio dataset, training utilities, and exported model files.
- `hardware-cad/` — mechanical/electrical design files, schematics, and bill of materials.
- `docs/` — wiring guides and pin safety rules.

## Firmware: Arduino IDE

Use the Arduino IDE with **esp32 by Espressif Systems** installed from Boards
Manager. Select **ESP32S3 Dev Module** and **115200 baud** for Serial Monitor.
Each sketch is separate: open its `.ino` file directly and upload it with the
other `.cpp` and `.h` files in that same sketch folder.

### Offline audio AI

The repo already contains an Edge Impulse Arduino export at
`ai-model/model_output/ei-hydrosentry-arduino-1.0.2-impulse-#2.zip`. Install it
in Arduino IDE using **Sketch → Include Library → Add .ZIP Library**. The
classifier and signal-processing code are compiled into the firmware and run
on the ESP32-S3; network access is not needed while it is classifying. Model
training/export happens separately on a computer.

1. Open `firmware/model_mic_test/model_mic_test.ino` and upload it first. Check
   that the Serial Monitor prints the three scores
   (`abnormal_water`, `ambient_noise`, `normal_river`) and that mic peak values
   respond to sound.
2. Then open `firmware/integration_test/integration_test.ino` and upload it
   to test mic inference with the ultrasonic sensor and siren safety logic.
   The detailed bench sequence is in
   `firmware/integration_test/BENCH_TEST.md`.
3. Use `firmware/ultrasonic_driver/ultrasonic_driver.ino` and
   `firmware/i2s_audio_capture/i2s_audio_capture/i2s_audio_capture.ino` only
   as separate sensor/audio diagnostics.

The bundled model expects 16 kHz audio in one-second windows and has those
three labels. The training/test dataset folders currently contain placeholders;
before relying on the classifier, gather representative river, ambient, and
abnormal-water recordings and validate against held-out recordings. Check the
Edge Impulse license included with the exported library for applicable use
terms.

### Integration wiring and safety

Current code uses INMP441 BCLK GPIO42, WS GPIO40, and data GPIO41; JSN-SR04T
TRIG GPIO5 and ECHO GPIO6; siren MOSFET control GPIO14; and status LED GPIO16.
These assignments are provisional until checked against the actual board and
final wiring. **GPIO14 is also assigned to LoRa reset** in the shared pin map,
so resolve that conflict before combining the alarm with LoRa. ESP32-S3 pins
are not 5 V tolerant: put a divider or level shifter on a 5 V ECHO signal.
Drive the siren through its MOSFET, use a 10 kOhm gate pull-down, and keep the
siren on its own supply.

The integration sketch checks water level independently of AI: critical level
triggers immediately, while AI anomalies require three consecutive inference
windows. Bad sensor readings fault after five consecutive failures and do not
clear the last valid alarm decision. The siren has a 5-second minimum latch
and clears only below 0.70 m. Boot drives the siren output LOW, logs the reset
reason, and configures the task watchdog for 8 seconds. Confirm thresholds,
pins, brownout behavior, watchdog reset, mic failure behavior, and AI accuracy
on the actual hardware before field use.
