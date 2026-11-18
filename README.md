# HydroSentry

Autonomous, edge-AI enhanced flash-flood early warning system powered by micro-renewables (solar and hydro) for remote recreational rivers.

## Project structure

- `.github/workflows/` — CI workflows for linting, builds, and tests.
- `firmware/` — ESP32-S3 firmware and PlatformIO configuration.
- `ai-model/` — audio dataset, training utilities, and exported model files.
- `hardware-cad/` — mechanical/electrical design files, schematics, and bill of materials.
- `docs/` — project documentation, wiring guides, and pin safety rules.

The PlatformIO configuration currently uses the generic `esp32-s3-devkitc-1` board with the Arduino framework as a starting point. Update it to match the actual board and framework before building.
