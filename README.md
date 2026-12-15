# HydroSentry

Autonomous, edge-AI enhanced flash-flood early warning system powered by micro-renewables (solar and hydro) for remote recreational rivers.

## Project structure

- `.github/workflows/` — CI workflows for linting, builds, and tests.
- `firmware/` — ESP32-S3 Arduino IDE sketches and reusable firmware modules.
- `ai-model/` — audio dataset, training utilities, and exported model files.
- `hardware-cad/` — mechanical/electrical design files, schematics, and bill of materials.
- `docs/` — project documentation, wiring guides, and pin safety rules.

Firmware development is standardized on the Arduino IDE. Open a sketch from its matching folder under `firmware/` (for example, `firmware/ultrasonic_driver/ultrasonic_driver.ino`). The ultrasonic driver reads a real JSN-SR04T (TRIG GPIO5, ECHO GPIO6); confirm the board's pin assignments before wiring, and see `firmware/ultrasonic_driver/README.md`.
