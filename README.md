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
Each sketch is separate: open its `.ino` file directly, upload that sketch,
and do not combine all three sketches into one Arduino project.

- Safety and alarm logic: `firmware/safety_state_machine/safety_state_machine/safety_state_machine.ino`
- JSN-SR04T bench reader: `firmware/ultrasonic_driver/ultrasonic_driver.ino`
- INMP441 I2S capture example: `firmware/i2s_audio_capture/i2s_audio_capture/i2s_audio_capture.ino`

### Safety sketch wiring and behavior

- JSN-SR04T: TRIG GPIO5, ECHO GPIO6. ESP32-S3 pins are **not 5 V tolerant**;
  use a divider or level shifter if ECHO is 5 V. The sketch uses a 30 ms echo
  timeout, accepts 25-400 cm, and filters three echoes by median.
- Status LED: GPIO16. Five consecutive invalid water readings log
  `SENSOR_FAULT` and blink the LED. The last valid alarm decision is retained
  through invalid readings.
- Siren control: active-HIGH GPIO14 to a MOSFET gate, with a 10 kOhm
  gate-to-ground pull-down. The siren latches for at least 5 seconds and only
  clears after water falls below 0.70 m. **GPIO14 is also assigned to LoRa
  reset** in the shared pin map; resolve this conflict before combining the
  safety sketch with LoRa hardware.
- The ultrasonic critical threshold is 0.80 m and operates independently of
  audio. Audio anomaly scores are range/finite-checked and require three
  consecutive anomalous windows, but Edge Impulse inference is not yet
  integrated; the current adapter reports audio unavailable.
- On boot the siren output is driven LOW before other initialization. Serial
  prints the reset reason. The task watchdog is configured for 8 seconds for
  supported ESP-IDF 4.x and 5.x Arduino cores.

### Four quick bench checks

1. **Echo fault:** unplug ECHO. Confirm the sketch keeps running, logs
   `SENSOR_FAULT` after five failed readings, blinks GPIO16, and does not
   activate the siren because of invalid sensor data.
2. **Water override:** leave the mic disconnected and move a target into the
   critical level range. Confirm Serial logs `SIREN_ON` and the siren activates.
3. **Siren load:** operate the siren from its intended 12 V supply while
   monitoring Serial. Confirm the ESP32 stays running. A reboot will print
   `RESET_REASON=BROWNOUT` at the next boot if brownout caused it.
4. **Watchdog:** in a test-only edit, put `delay(10000);` in `loop()`. Confirm
   the watchdog reboots the board and the siren output is LOW during startup.

Capture a Serial Monitor screenshot or short clip for each test. Use a
current-limited supply and keep the siren load on its MOSFET/power circuit;
do not connect the siren directly to an ESP32 GPIO.
