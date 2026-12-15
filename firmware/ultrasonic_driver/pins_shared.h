#pragma once

// Pins wired the same way on BOTH boards (ESP32-S3-DevKitC-1).
// Provisional - agree with the electrical team before anyone solders.
//
// Pins deliberately avoided on both boards:
//   0, 3, 45, 46  strapping pins (affect boot)
//   19, 20        native USB
//   26-37         flash / PSRAM on most S3 modules
//   43, 44        UART0 (USB serial bridge on some boards)

// LoRa module (SX1276 / RFM95 type, AS923 band) on SPI.
constexpr int PIN_LORA_SCK  = 7;
constexpr int PIN_LORA_MISO = 8;
constexpr int PIN_LORA_MOSI = 9;
constexpr int PIN_LORA_NSS  = 10;  // chip select
constexpr int PIN_LORA_RST  = 14;
constexpr int PIN_LORA_DIO0 = 21;  // "packet done" interrupt line

// Battery voltage through a resistor divider (ADC1 channel).
constexpr int PIN_BATTERY_ADC = 4;
