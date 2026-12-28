#include <Arduino.h>
#include "driver/i2s.h"

// Adjust pins once your ESP32-S3 pinout audit is finalized
#define I2S_PORT        I2S_NUM_0
#define I2S_SCK_PIN     42   // BCLK
#define I2S_WS_PIN      40   // LRCLK / WS
#define I2S_SD_PIN      41   // SD (Data out from INMP441)

#define SAMPLE_RATE_HZ  16000
#define DMA_BUF_COUNT   8
#define DMA_BUF_LEN     256  // samples per DMA buffer

static int32_t sampleBuffer[DMA_BUF_LEN];
static volatile uint32_t overrunCount = 0;

bool initI2SMic() {
  i2s_config_t i2s_config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE_HZ,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT, // L/R pin tied to GND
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

  if (i2s_driver_install(I2S_PORT, &i2s_config, 0, nullptr) != ESP_OK) {
    return false;
  }
  if (i2s_set_pin(I2S_PORT, &pin_config) != ESP_OK) {
    return false;
  }
  i2s_zero_dma_buffer(I2S_PORT);
  return true;
}

void setup() {
  Serial.begin(115200);
  if (!initI2SMic()) {
    Serial.println("I2S init failed");
  }
}

void loop() {
  size_t bytesRead = 0;
  // Short timeout helps catch stalls/overruns instead of blocking forever
  esp_err_t err = i2s_read(
    I2S_PORT,
    sampleBuffer,
    sizeof(sampleBuffer),
    &bytesRead,
    pdMS_TO_TICKS(50)
  );

  if (err != ESP_OK) {
    overrunCount++;
  } else if (bytesRead < sizeof(sampleBuffer)) {
    overrunCount++;
  }

  int samplesRead = bytesRead / sizeof(int32_t);
  for (int i = 0; i < samplesRead; i++) {
    int32_t sample24 = sampleBuffer[i] >> 8; // INMP441 24-bit left-aligned in 32-bit slot
    (void)sample24;
  }
}