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

### Staged ESP32-S3 firmware: PlatformIO

The staged application is in `firmware/src/main.cpp`. Install PlatformIO Core,
then build, upload, or open the serial monitor from the repository root:

```text
pio run -d firmware -e hydrosentry-esp32s3
pio run -d firmware -e hydrosentry-esp32s3 -t upload
pio device monitor -d firmware -b 115200
```

Select one stage by changing the single `TEST_STAGE` definition at the top of
`firmware/src/main.cpp`:

- `STAGE_JSN_ONLY`: one JSN-SR04T reading every 500 ms; prints raw/filtered
  distance and water-level rise rate.
- `STAGE_MIC_AI`: captures INMP441 audio and runs an offline energy stub.
- `STAGE_FULL_SLEEP_ALARM`: waits 2 seconds on a power-on boot, periodically
  wakes to check water, sleeps when safe, and stays awake to debounce/latch an
  alarm when the raw reading crosses the threshold. Inference is diagnostic;
  Path A's water threshold controls the alarm independently.

`firmware/src/audio_classifier.cpp` contains the Edge Impulse hook. To use the
exported model, copy the complete exported Arduino library into
`firmware/lib/` (not only its header), set `HYDROSENTRY_USE_EDGE_IMPULSE` to
`1`, and confirm the model's `abnormal_water` label. The default energy score
is a wiring/demo signal, not a trained or field-safe classifier. Confirm the
sensor geometry, threshold, GPIO8 MOSFET placeholder, board pin routing, and
3.3-V-safe ECHO level before connecting or relying on the alarm.

### Offline audio AI

The repo already contains an Edge Impulse Arduino export at
`ai-model/model_output/ei-hydrosentry-arduino-1.0.2-impulse-#2.zip`. Install it
in Arduino IDE using **Sketch → Include Library → Add .ZIP Library**. The
classifier and signal-processing code are compiled into the firmware and run
on the ESP32-S3; network access is not needed while it is classifying. Model
training/export happens separately on a computer.

1. For a raw mic check without the AI library, open
   `firmware/i2s_audio_capture/i2s_audio_capture/i2s_audio_capture.ino`.
   Set **Tools → USB CDC On Boot → Enabled** for the ESP32-S3 board, then open
   Serial Monitor at 115200 baud. You should see boot/I2S status and repeated
   `peak`/`rms` readings; clap or speak near the mic and check that they
   increase. This diagnostic uses SD GPIO1, L/R GPIO4 (driven LOW), WS GPIO5,
   and SCK GPIO6. Use
   `firmware/ultrasonic_driver/ultrasonic_driver.ino` as the separate sensor
   diagnostic; it uses TRIG GPIO11 and ECHO GPIO10. Put a divider or level
   shifter on ECHO if it outputs 5 V. GPIO10 is also assigned to LoRa NSS in
   the shared pin map, so this is for standalone sensor testing, not combined
   LoRa operation. The diagnostic buzzer signal is GPIO12; it is an active
   buzzer and shares the upstream microphone SCK pin, so do not use both
   together. Use a GPIO-compatible buzzer module or a transistor driver.
   It beeps briefly every 2 seconds only after repeated TOO_CLOSE readings;
   NO_ECHO does not trigger the buzzer.
2. Open `firmware/model_mic_test/model_mic_test.ino` and upload it. Check that
   the Serial Monitor prints the three scores (`abnormal_water`,
   `ambient_noise`, `normal_river`) and that mic peak values respond to sound.
   It uses the same mic wiring as the raw diagnostic.
3. Then open `firmware/integration_test/integration_test.ino` and upload it
   to test mic inference with the ultrasonic sensor and siren safety logic.
   Its audio wiring is GPIO41 (SD), GPIO40 (WS), GPIO42 (SCK), with L/R tied
   to GND; this differs from the standalone mic test. The detailed bench
   sequence is in `firmware/integration_test/BENCH_TEST.md`.

The bundled model expects 16 kHz audio in one-second windows and has those
three labels. The training/test dataset folders currently contain placeholders;
before relying on the classifier, gather representative river, ambient, and
abnormal-water recordings and validate against held-out recordings. Check the
Edge Impulse license included with the exported library for applicable use
terms.

### Integration wiring and safety

The standalone mic tests use INMP441 SD GPIO1, L/R GPIO4 (driven LOW), WS
GPIO5, and SCK/BCLK GPIO6. The integration sketch uses SD GPIO41, WS GPIO40,
and SCK/BCLK GPIO42 so its I2S pins do not overlap the ultrasonic sensor's
TRIG GPIO5 and ECHO GPIO6. The integration sketch also uses siren MOSFET
control GPIO14 and status LED GPIO16. These assignments are provisional until
checked against the actual board and final wiring. **GPIO14 is also assigned
to LoRa reset** in the shared pin map,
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
