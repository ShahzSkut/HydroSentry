#include <Arduino.h>
#include <math.h>
#include "driver/i2s.h"
#include "esp_err.h"

#define I2S_PORT        I2S_NUM_0
#define I2S_SD_PIN      1
#define I2S_LR_PIN      4
#define I2S_WS_PIN      5
#define I2S_SCK_PIN     6

#define SAMPLE_RATE_HZ  16000
#define DMA_BUF_COUNT   8
#define DMA_BUF_LEN     256  // samples per DMA buffer

static int32_t sampleBuffer[DMA_BUF_LEN];
static bool micReady = false;

bool initI2SMic() {
  digitalWrite(I2S_LR_PIN, LOW);
  pinMode(I2S_LR_PIN, OUTPUT);

  i2s_config_t i2s_config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE_HZ,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = DMA_BUF_COUNT,
    .dma_buf_len = DMA_BUF_LEN,
    .use_apll = false,
    .tx_desc_auto_clear = false,
    .fixed_mclk = 0
  };

  i2s_pin_config_t pin_config = {
    .bck_io_num = I2S_SCK_PIN,
    .ws_io_num = I2S_WS_PIN,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S_SD_PIN
  };

  esp_err_t err = i2s_driver_install(I2S_PORT, &i2s_config, 0, nullptr);
  if (err != ESP_OK) {
    Serial.printf("I2S driver install failed: %s\n", esp_err_to_name(err));
    return false;
  }
  err = i2s_set_pin(I2S_PORT, &pin_config);
  if (err != ESP_OK) {
    Serial.printf("I2S pin setup failed: %s\n", esp_err_to_name(err));
    return false;
  }
  i2s_zero_dma_buffer(I2S_PORT);
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("INMP441 raw mic test: SD=GPIO1 L/R=GPIO4 (LOW) WS=GPIO5 SCK=GPIO6");
  Serial.println("Clap or speak near the mic; peak and RMS should respond.");
  micReady = initI2SMic();
  if (micReady) Serial.println("I2S ready");
}

void loop() {
  if (!micReady) {
    delay(1000);
    return;
  }

  size_t bytesRead = 0;
  esp_err_t err = i2s_read(
    I2S_PORT,
    sampleBuffer,
    sizeof(sampleBuffer),
    &bytesRead,
    pdMS_TO_TICKS(50)
  );

  if (err != ESP_OK) {
    Serial.printf("I2S read failed: %s\n", esp_err_to_name(err));
    delay(250);
    return;
  }

  size_t samplesRead = bytesRead / sizeof(int32_t);
  if (samplesRead == 0) {
    Serial.println("I2S returned no samples; check mic power and wiring.");
    delay(250);
    return;
  }

  static uint64_t sumSquares = 0;
  static uint32_t sampleCount = 0;
  static int32_t peak = 0;
  static uint32_t lastReport = 0;

  for (size_t i = 0; i < samplesRead; i++) {
    int32_t sample = sampleBuffer[i] >> 8;
    int32_t magnitude = sample < 0 ? -sample : sample;
    if (magnitude > peak) peak = magnitude;
    sumSquares += (uint64_t)((int64_t)sample * sample);
    sampleCount++;
  }

  uint32_t now = millis();
  if (now - lastReport >= 250) {
    double rms = sampleCount ? sqrt((double)sumSquares / sampleCount) : 0.0;
    Serial.printf("peak=%ld rms=%.1f samples=%lu\n", (long)peak, rms,
                  (unsigned long)sampleCount);
    peak = 0;
    sumSquares = 0;
    sampleCount = 0;
    lastReport = now;
  }
}
