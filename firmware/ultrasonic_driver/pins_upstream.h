#pragma once

#include "pins_shared.h"

// Upstream sensing node - extra pins. See pins_shared.h for LoRa and battery.

// JSN-SR04T ultrasonic water-level sensor
// Auto mode: the sensor pings by itself, so there is no TRIG wire (-1).
// GPIO9 now drives the siren MOSFET on the bench board.
constexpr int PIN_US_TRIG = -1;
constexpr int PIN_US_ECHO = 10;  // input from sensor TX/ECHO - through a voltage divider
                                 // or level shifter if ECHO is 5 V. ESP32-S3 pins are
                                 // NOT 5 V tolerant.

// Active buzzer signal for the standalone bench test. GPIO12 is also the
// upstream microphone SCK assignment, so do not use both at the same time.
constexpr int PIN_BUZZER = 12;

// External status LED (with series resistor).
constexpr int PIN_STATUS_LED = 16;

// INMP441 I2S microphone (only used once audio AI is added).
constexpr int PIN_I2S_SCK = 7;   // bit clock
constexpr int PIN_I2S_WS  = 6;   // word select
constexpr int PIN_I2S_SD  = 4;   // data in
