#include "audio_classifier.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "driver/i2s.h"
#include "esp_err.h"

// Set to 1 after copying the Edge Impulse export into firmware/lib.
#ifndef HYDROSENTRY_USE_EDGE_IMPULSE
#define HYDROSENTRY_USE_EDGE_IMPULSE 0
#endif

#if HYDROSENTRY_USE_EDGE_IMPULSE
#include <HydroSentry_inferencing.h>
#endif

namespace {

constexpr i2s_port_t I2S_PORT = I2S_NUM_0;
constexpr int MIC_SD_PIN = 4;
constexpr int MIC_LR_PIN = 5;
constexpr int MIC_WS_PIN = 6;
constexpr int MIC_SCK_PIN = 7;
constexpr size_t I2S_CHUNK_SAMPLES = 256;
constexpr int AUDIO_SHIFT = 14;

#if HYDROSENTRY_USE_EDGE_IMPULSE
constexpr size_t AUDIO_FRAME_SAMPLES = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
#else
// Short energy-analysis frame for the offline stub; this is not a trained
// water-event model. Replace it with the exported model by enabling EI above.
constexpr size_t AUDIO_FRAME_SAMPLES = 1024;
#endif

int16_t audioFrame[AUDIO_FRAME_SAMPLES];
int32_t i2sChunk[I2S_CHUNK_SAMPLES];
bool micReady = false;
bool debugDiagnostics = true;
uint8_t consecutiveSilentFrames = 0;
bool silentMicHintPrinted = false;

bool installI2sMic() {
  digitalWrite(MIC_LR_PIN, LOW);
  pinMode(MIC_LR_PIN, OUTPUT);

  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX);
#if HYDROSENTRY_USE_EDGE_IMPULSE
  config.sample_rate = EI_CLASSIFIER_FREQUENCY;
#else
  config.sample_rate = 16000;
#endif
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = I2S_CHUNK_SAMPLES;
  config.use_apll = false;
  config.tx_desc_auto_clear = false;
  config.fixed_mclk = 0;

  i2s_pin_config_t pins = {};
  pins.bck_io_num = MIC_SCK_PIN;
  pins.ws_io_num = MIC_WS_PIN;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = MIC_SD_PIN;

  esp_err_t error = i2s_driver_install(I2S_PORT, &config, 0, nullptr);
  if (error != ESP_OK) {
    Serial.printf("I2S driver install failed: %s\n", esp_err_to_name(error));
    return false;
  }
  error = i2s_set_pin(I2S_PORT, &pins);
  if (error != ESP_OK) {
    Serial.printf("I2S pin setup failed: %s\n", esp_err_to_name(error));
    i2s_driver_uninstall(I2S_PORT);
    return false;
  }
  i2s_zero_dma_buffer(I2S_PORT);
  return true;
}

bool captureFrame(float& rms, int32_t& peak) {
  size_t captured = 0;
  double sumSquares = 0.0;
  peak = 0;

  while (captured < AUDIO_FRAME_SAMPLES) {
    size_t bytesRead = 0;
    const esp_err_t error = i2s_read(I2S_PORT, i2sChunk, sizeof(i2sChunk),
                                     &bytesRead, pdMS_TO_TICKS(100));
    if (error != ESP_OK) {
      Serial.printf("I2S frame read failed: %s\n", esp_err_to_name(error));
      return false;
    }
    if (bytesRead == 0) {
      Serial.println("I2S returned 0 bytes.");
      if (debugDiagnostics) {
        Serial.println("DIAG:INMP441 check 3.3V/GND, LR/SEL LOW, and BCLK/WS/SD wiring.");
      }
      return false;
    }

    const size_t count = bytesRead / sizeof(i2sChunk[0]);
    for (size_t i = 0; i < count && captured < AUDIO_FRAME_SAMPLES; ++i) {
      int32_t sample = i2sChunk[i] >> AUDIO_SHIFT;
      sample = constrain(sample, static_cast<int32_t>(INT16_MIN),
                         static_cast<int32_t>(INT16_MAX));
      audioFrame[captured++] = static_cast<int16_t>(sample);
      const int32_t magnitude = sample < 0 ? -sample : sample;
      if (magnitude > peak) peak = magnitude;
      sumSquares += static_cast<double>(sample) * sample;
    }
  }

  rms = sqrt(sumSquares / AUDIO_FRAME_SAMPLES);
  return true;
}

#if HYDROSENTRY_USE_EDGE_IMPULSE
int getSignalData(size_t offset, size_t length, float* output) {
  numpy::int16_to_float(&audioFrame[offset], output, length);
  return 0;
}
#endif

}  // namespace

bool audioClassifierBegin() {
  if (micReady) return true;
  micReady = installI2sMic();
  return micReady;
}

void audioClassifierSetDebugDiagnostics(bool enabled) {
  debugDiagnostics = enabled;
}

AudioClassification audioClassifierRun() {
  AudioClassification result = {false, NAN, NAN, 0, "unavailable"};
  if (!micReady && !audioClassifierBegin()) return result;
  if (!captureFrame(result.rms, result.peak)) return result;
  if (result.peak == 0 && result.rms == 0.0f) {
    if (consecutiveSilentFrames < UINT8_MAX) ++consecutiveSilentFrames;
    if (debugDiagnostics && consecutiveSilentFrames >= 3 && !silentMicHintPrinted) {
      silentMicHintPrinted = true;
      Serial.println("DIAG:INMP441 peak/RMS flat at zero: check 3.3V rail, LR/SEL LOW, and BCLK/WS/SD wiring.");
    }
  } else {
    consecutiveSilentFrames = 0;
    silentMicHintPrinted = false;
  }

#if HYDROSENTRY_USE_EDGE_IMPULSE
  signal_t signal;
  signal.total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
  signal.get_data = getSignalData;
  ei_impulse_result_t inference = {};
  const EI_IMPULSE_ERROR error = run_classifier(&signal, &inference, false);
  if (error != EI_IMPULSE_OK) {
    Serial.printf("Edge Impulse inference failed: %d\n", static_cast<int>(error));
    return result;
  }

  int abnormalIndex = -1;
  for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; ++i) {
    if (strcmp(ei_classifier_inferencing_categories[i], "abnormal_water") == 0) {
      abnormalIndex = static_cast<int>(i);
      break;
    }
  }
  if (abnormalIndex < 0) {
    Serial.println("Edge Impulse model has no abnormal_water label");
    return result;
  }

  result.valid = true;
  result.abnormalScore = inference.classification[abnormalIndex].value;
  result.source = "edge_impulse";
#else
  // Energy-only demonstration value; it is not evidence of abnormal water.
  result.valid = true;
  result.abnormalScore = constrain((result.rms - 250.0f) / 2000.0f, 0.0f, 1.0f);
  result.source = "stub_energy";
#endif

  return result;
}
