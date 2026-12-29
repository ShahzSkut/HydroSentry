#pragma once

#include "pins_shared.h"

// Upstream sensing node - extra pins. See pins_shared.h for LoRa and battery.

// JSN-SR04T ultrasonic water-level sensor
constexpr int PIN_US_TRIG = 11;  // output to sensor TRIG
constexpr int PIN_US_ECHO = 10;  // input from sensor ECHO - through a voltage divider
                                 // or level shifter if ECHO is 5 V. ESP32-S3 pins are
                                 // NOT 5 V tolerant.

// Active buzzer signal for the standalone bench test. GPIO12 is also the
// upstream microphone SCK assignment, so do not use both at the same time.
constexpr int PIN_BUZZER = 12;

// External status LED (with series resistor).
constexpr int PIN_STATUS_LED = 16;

// INMP441 I2S microphone (only used once audio AI is added).
constexpr int PIN_I2S_SCK = 12;  // bit clock
constexpr int PIN_I2S_WS  = 13;  // word select
constexpr int PIN_I2S_SD  = 11;  // data in
