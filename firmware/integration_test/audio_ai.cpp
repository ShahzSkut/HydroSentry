#include "audio_ai.h"
#include <HydroSentry_inferencing.h>
#include <string.h>
#include "driver/i2s.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// INMP441 bench wiring: SD 4, L/R 5 (held LOW), WS 6, SCK 7.
#define I2S_PORT        I2S_NUM_0
#define I2S_SCK_PIN     7    // BCLK
#define I2S_WS_PIN      6    // LRCLK / WS
#define I2S_SD_PIN      4    // SD (Data out from INMP441)
#define I2S_LR_PIN      5    // L/R, driven LOW = left channel

// INMP441 sends 24-bit audio left-aligned in a 32-bit slot. A shift of 16 keeps
// the top 16 bits; 15 adds 2x gain (14 clipped on the bench). Lower it if the mic sounds too quiet.
constexpr int AUDIO_SHIFT = 15;
constexpr size_t I2S_CHUNK_SAMPLES = 256;
constexpr uint32_t AUDIO_TASK_STACK = 24 * 1024;

static int16_t windowBuf[EI_CLASSIFIER_RAW_SAMPLE_COUNT];
static int32_t i2sChunk[I2S_CHUNK_SAMPLES];
static int debrisIndex = -1;
static int rainIndex = -1;

static portMUX_TYPE resultLock = portMUX_INITIALIZER_UNLOCKED;
static AudioAiResult latest = {};
static bool hasNew = false;
static uint32_t lastDebrisMs = 0;
static uint32_t lastRainMs = 0;

static bool initI2SMic() {
  pinMode(I2S_LR_PIN, OUTPUT);
  digitalWrite(I2S_LR_PIN, LOW);

  i2s_config_t i2s_config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = EI_CLASSIFIER_FREQUENCY,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT, // L/R held LOW
    .communication_format = I2S_COMM_FORMAT_STAND_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 8,
    .dma_buf_len = I2S_CHUNK_SAMPLES,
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

  if (i2s_driver_install(I2S_PORT, &i2s_config, 0, nullptr) != ESP_OK) return false;
  if (i2s_set_pin(I2S_PORT, &pin_config) != ESP_OK) return false;
  i2s_zero_dma_buffer(I2S_PORT);
  return true;
}

static bool recordWindow(int32_t& peak, int32_t& rms) {
  size_t filled = 0;
  int64_t sumSquares = 0;
  peak = 0;
  rms = 0;
  while (filled < EI_CLASSIFIER_RAW_SAMPLE_COUNT) {
    size_t bytesRead = 0;
    esp_err_t err = i2s_read(I2S_PORT, i2sChunk, sizeof(i2sChunk), &bytesRead,
                             pdMS_TO_TICKS(100));
    if (err != ESP_OK || bytesRead == 0) return false;

    size_t n = bytesRead / sizeof(int32_t);
    for (size_t i = 0; i < n && filled < EI_CLASSIFIER_RAW_SAMPLE_COUNT; ++i) {
      int32_t s = i2sChunk[i] >> AUDIO_SHIFT;
      if (s > INT16_MAX) s = INT16_MAX;
      if (s < INT16_MIN) s = INT16_MIN;
      if (abs(s) > peak) peak = abs(s);
      sumSquares += (int64_t)s * s;
      windowBuf[filled++] = (int16_t)s;
    }
  }
  rms = (int32_t)sqrt((double)sumSquares / EI_CLASSIFIER_RAW_SAMPLE_COUNT);
  return true;
}

static int getSignalData(size_t offset, size_t length, float* out) {
  numpy::int16_to_float(&windowBuf[offset], out, length);
  return 0;
}

// Rain is steady, so it only counts once most recent windows agree; one odd
// window of mic hiss scoring as rain is ignored. Bit 0 = newest window.
static uint8_t rainHistory = 0;

static void publish(const AudioAiResult& r) {
  uint32_t nowMs = millis();
  bool rainWindow = r.ok && r.rainScore >= AUDIO_AI_HEARD_SCORE;
  rainHistory = (uint8_t)((rainHistory << 1) | (rainWindow ? 1 : 0)) &
                ((1 << AUDIO_AI_RAIN_WINDOWS) - 1);
  bool rainSteady = __builtin_popcount(rainHistory) >= AUDIO_AI_RAIN_MIN_WINDOWS;

  portENTER_CRITICAL(&resultLock);
  latest = r;
  hasNew = true;
  if (r.ok && r.debrisScore >= AUDIO_AI_HEARD_SCORE) lastDebrisMs = nowMs;
  if (rainSteady) lastRainMs = nowMs;
  portEXIT_CRITICAL(&resultLock);
}

static void audioTask(void*) {
  for (;;) {
    AudioAiResult r = {};
    if (!recordWindow(r.peak, r.rms)) {
      publish(r);
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    signal_t signal;
    signal.total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
    signal.get_data = &getSignalData;
    ei_impulse_result_t result = {0};
    if (run_classifier(&signal, &result, false) != EI_IMPULSE_OK) {
      publish(r);
      continue;
    }

    r.ok = true;
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT && i < AUDIO_AI_MAX_LABELS; ++i) {
      r.scores[i] = result.classification[i].value;
    }
    r.debrisScore = r.scores[debrisIndex];
    r.rainScore = r.scores[rainIndex];
    r.dspMs = result.timing.dsp;
    r.classifyMs = result.timing.classification;
    publish(r);
  }
}

bool audioAiBegin() {
  for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; ++i) {
    if (strcmp(ei_classifier_inferencing_categories[i], "debris") == 0) debrisIndex = (int)i;
    if (strcmp(ei_classifier_inferencing_categories[i], "rain") == 0) rainIndex = (int)i;
  }
  if (debrisIndex < 0 || rainIndex < 0) {
    Serial.println("AUDIO_AI: model needs both debris and rain labels");
    return false;
  }
  if (!initI2SMic()) {
    Serial.println("AUDIO_AI: I2S init failed");
    return false;
  }
  // Core 0 keeps audio work away from loop(), which runs on core 1.
  return xTaskCreatePinnedToCore(audioTask, "audio_ai", AUDIO_TASK_STACK, nullptr, 2,
                                 nullptr, 0) == pdPASS;
}

bool audioAiTakeResult(AudioAiResult& out) {
  bool got = false;
  portENTER_CRITICAL(&resultLock);
  if (hasNew) {
    out = latest;
    hasNew = false;
    got = true;
  }
  portEXIT_CRITICAL(&resultLock);
  return got;
}

void audioAiClearHeard() {
  portENTER_CRITICAL(&resultLock);
  lastDebrisMs = 0;
  lastRainMs = 0;
  portEXIT_CRITICAL(&resultLock);
}

void audioAiLastHeard(uint32_t& debrisMs, uint32_t& rainMs) {
  portENTER_CRITICAL(&resultLock);
  debrisMs = lastDebrisMs;
  rainMs = lastRainMs;
  portEXIT_CRITICAL(&resultLock);
}

size_t audioAiLabelCount() {
  return EI_CLASSIFIER_LABEL_COUNT;
}

const char* audioAiLabel(size_t index) {
  return index < EI_CLASSIFIER_LABEL_COUNT ? ei_classifier_inferencing_categories[index] : "";
}
