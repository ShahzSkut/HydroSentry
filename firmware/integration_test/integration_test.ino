#include <Arduino.h>
#include <math.h>
#include <esp_idf_version.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include "audio_ai.h"

// First integration bench test: safety_state_machine plus Edge Impulse audio
// from the INMP441 (see audio_ai.cpp for mic pins).

#define SIMULATE_INPUTS 0

// Standalone bench pinout; GPIO14 conflicts with LoRa reset in pins_shared.h.
#define SIREN_CTRL_PIN 14
#define STATUS_LED_PIN 16
#define US_TRIG_PIN 1   // the INMP441 uses 4-7 on the bench board
#define US_ECHO_PIN 2

constexpr float SENSOR_HEIGHT_M = 3.00f;
constexpr float DANGER_WATER_LEVEL_M = 0.80f;
constexpr float CLEAR_WATER_LEVEL_M = 0.70f;
constexpr float MAX_RISE_RATE_MPS = 0.03f;
constexpr float MIN_DISTANCE_CM = 25.0f;
constexpr float MAX_DISTANCE_CM = 400.0f;
constexpr float ANOMALY_SCORE_THRESHOLD = 0.70f;
constexpr uint32_t ECHO_TIMEOUT_US = 30000;
constexpr uint32_t PING_GAP_MS = 60;
constexpr uint32_t READ_INTERVAL_MS = 2000;
constexpr uint32_t SIREN_MIN_ON_MS = 5000;
constexpr uint8_t CONFIRM_RISE_SAMPLES = 2;
constexpr uint8_t CONFIRM_AUDIO_WINDOWS = 3;
constexpr uint8_t FAULT_AFTER_BAD_READINGS = 5;

enum SystemState {
  STATE_NORMAL,
  STATE_ADVISORY,
  STATE_WARNING,
  STATE_SENSOR_FAULT
};

struct SensorSample {
  bool valid;
  float waterLevelM;
  unsigned long timestampMs;
  float audioAnomalyScore;
  bool audioResultValid;
};

struct AudioResult {
  bool valid;
  float anomalyScore;
};

SystemState currentState = STATE_NORMAL;
bool sirenActive = false;
bool sensorFault = false;
uint8_t dangerStreak = 0;
uint8_t audioAnomalyStreak = 0;
uint8_t badReadingStreak = 0;
bool hasPrev = false;
float prevWaterLevelM = 0.0f;
unsigned long prevTimestampMs = 0;
unsigned long sirenOnAtMs = 0;
unsigned long lastReadMs = 0;
unsigned long lastLedToggleMs = 0;
bool ledOn = false;
int32_t lastMicPeak = 0;

void setSirenOutput(bool enable) {
  if (sirenActive == enable) return;
  sirenActive = enable;
  if (enable) sirenOnAtMs = millis();
  digitalWrite(SIREN_CTRL_PIN, enable ? HIGH : LOW);
  Serial.printf("SIREN_%s\n", enable ? "ON" : "OFF");
}

const char* stateToString(SystemState state) {
  switch (state) {
    case STATE_NORMAL: return "NORMAL";
    case STATE_ADVISORY: return "ADVISORY";
    case STATE_WARNING: return "WARNING";
    case STATE_SENSOR_FAULT: return "SENSOR_FAULT";
    default: return "UNKNOWN";
  }
}

const char* resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "POWERON";
    case ESP_RST_EXT: return "EXT";
    case ESP_RST_SW: return "SOFTWARE";
    case ESP_RST_PANIC: return "PANIC";
    case ESP_RST_INT_WDT: return "INT_WDT";
    case ESP_RST_TASK_WDT: return "TASK_WDT";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SDIO: return "SDIO";
    default: return "OTHER";
  }
}

void beginWatchdog() {
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t config = {};
  config.timeout_ms = 8000;
  config.idle_core_mask = 0;
  config.trigger_panic = true;
  esp_err_t result = esp_task_wdt_init(&config);
  if (result == ESP_ERR_INVALID_STATE) {
    result = esp_task_wdt_reconfigure(&config);
  }
#else
  esp_err_t result = esp_task_wdt_init(8, true);
  if (result == ESP_ERR_INVALID_STATE) {
    Serial.println("WDT_ALREADY_INITIALIZED; using existing task watchdog");
  }
#endif
  if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) {
    Serial.printf("WDT_INIT_FAILED: %s\n", esp_err_to_name(result));
    return;
  }

  result = esp_task_wdt_add(nullptr);
  if (result != ESP_OK && result != ESP_ERR_INVALID_STATE) {
    Serial.printf("WDT_ADD_FAILED: %s\n", esp_err_to_name(result));
  }
}

float medianValidDistances(const float* values, uint8_t count, uint8_t goodCount) {
  if (goodCount < 2) return NAN;
  float sorted[3];
  uint8_t n = 0;
  for (uint8_t i = 0; i < count; ++i) {
    if (!isnan(values[i])) sorted[n++] = values[i];
  }
  for (uint8_t i = 1; i < n; ++i) {
    float value = sorted[i];
    uint8_t j = i;
    while (j > 0 && sorted[j - 1] > value) {
      sorted[j] = sorted[j - 1];
      --j;
    }
    sorted[j] = value;
  }
  return n == 3 ? sorted[1] : (sorted[0] + sorted[1]) / 2.0f;
}

SensorSample readWaterAndAudio(unsigned long nowMs) {
#if SIMULATE_INPUTS
  static uint32_t step = 0;
  float level = (step >= 4 && step <= 6) ? 0.90f : 0.30f;
  float score = (step >= 8 && step <= 10) ? 0.90f : 0.10f;
  ++step;
  return {true, level, nowMs, score, true};
#else
  float distances[3] = {NAN, NAN, NAN};
  uint8_t good = 0;
  for (uint8_t i = 0; i < 3; ++i) {
    digitalWrite(US_TRIG_PIN, LOW);
    delayMicroseconds(4);
    digitalWrite(US_TRIG_PIN, HIGH);
    delayMicroseconds(20);
    digitalWrite(US_TRIG_PIN, LOW);
    unsigned long echoUs = pulseIn(US_ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
    if (echoUs != 0) {
      float distanceCm = (float)echoUs * 0.0347f / 2.0f;
      if (distanceCm >= MIN_DISTANCE_CM && distanceCm <= MAX_DISTANCE_CM) {
        distances[i] = distanceCm;
        ++good;
      }
    }
    if (i < 2) delay(PING_GAP_MS);
  }

  float distanceCm = medianValidDistances(distances, 3, good);
  float levelM = (SENSOR_HEIGHT_M * 100.0f - distanceCm) / 100.0f;

  // Only a window finished since the last reading counts; otherwise audio is
  // unavailable and the anomaly streak resets.
  AudioResult audio = {false, NAN};
  AudioAiResult ai;
  if (audioAiTakeResult(ai)) {
    lastMicPeak = ai.peak;
    if (ai.ok) audio = {true, ai.abnormalScore};
  }
  return {!isnan(distanceCm), levelM, nowMs, audio.anomalyScore, audio.valid};
#endif
}

bool validAudioAnomaly(const SensorSample& sample) {
  return sample.audioResultValid &&
         isfinite(sample.audioAnomalyScore) &&
         sample.audioAnomalyScore >= 0.0f &&
         sample.audioAnomalyScore <= 1.0f &&
         sample.audioAnomalyScore >= ANOMALY_SCORE_THRESHOLD;
}

void evaluateSafety(const SensorSample& sample) {
  if (!sample.valid || !isfinite(sample.waterLevelM)) {
    if (badReadingStreak < FAULT_AFTER_BAD_READINGS) ++badReadingStreak;
    if (badReadingStreak >= FAULT_AFTER_BAD_READINGS && !sensorFault) {
      sensorFault = true;
      Serial.println("SENSOR_FAULT");
    }
    if (sensorFault && !sirenActive) currentState = STATE_SENSOR_FAULT;
    return; // Hold the last valid alarm decision; invalid data never clears it.
  }

  badReadingStreak = 0;
  if (sensorFault) {
    sensorFault = false;
    Serial.println("SENSOR_RECOVERED");
  }

  float riseRateMps = 0.0f;
  if (hasPrev && sample.timestampMs > prevTimestampMs) {
    float dtSec = (sample.timestampMs - prevTimestampMs) / 1000.0f;
    riseRateMps = (sample.waterLevelM - prevWaterLevelM) / dtSec;
  }
  prevWaterLevelM = sample.waterLevelM;
  prevTimestampMs = sample.timestampMs;
  hasPrev = true;

  if (riseRateMps >= MAX_RISE_RATE_MPS) {
    if (dangerStreak < CONFIRM_RISE_SAMPLES) ++dangerStreak;
  } else {
    dangerStreak = 0;
  }

  if (validAudioAnomaly(sample)) {
    if (audioAnomalyStreak < CONFIRM_AUDIO_WINDOWS) ++audioAnomalyStreak;
  } else {
    audioAnomalyStreak = 0;
  }

  const bool waterCritical = sample.waterLevelM >= DANGER_WATER_LEVEL_M;
  const bool rapidRise = dangerStreak >= CONFIRM_RISE_SAMPLES;
  const bool audioConfirmed = audioAnomalyStreak >= CONFIRM_AUDIO_WINDOWS;

  // Water is evaluated first and is an immediate override, independent of AI.
  if (waterCritical || rapidRise || audioConfirmed) {
    setSirenOutput(true);
    currentState = STATE_WARNING;
  } else {
    const bool waterClear = sample.waterLevelM < CLEAR_WATER_LEVEL_M;
    const bool minimumOnTimeElapsed = millis() - sirenOnAtMs >= SIREN_MIN_ON_MS;
    if (sirenActive && waterClear && audioAnomalyStreak == 0 && minimumOnTimeElapsed) {
      setSirenOutput(false);
    }
    if (sirenActive) currentState = STATE_WARNING;
    else currentState = validAudioAnomaly(sample) ? STATE_ADVISORY : STATE_NORMAL;
  }

  Serial.printf("h=%.2fm | rise=%.3fm/s | AI_valid=%s | AI_score=%.3f | AI_streak=%u | mic_peak=%ld | state=%s | siren=%s\n",
                sample.waterLevelM, riseRateMps, sample.audioResultValid ? "YES" : "NO",
                sample.audioAnomalyScore, audioAnomalyStreak, (long)lastMicPeak,
                stateToString(currentState), sirenActive ? "ON" : "OFF");
}

void setup() {
  pinMode(SIREN_CTRL_PIN, OUTPUT);
  digitalWrite(SIREN_CTRL_PIN, LOW);
  sirenActive = false;

  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, LOW);
  pinMode(US_TRIG_PIN, OUTPUT);
  digitalWrite(US_TRIG_PIN, LOW);
  pinMode(US_ECHO_PIN, INPUT);

  Serial.begin(115200);
  Serial.printf("RESET_REASON=%s (%d)\n", resetReasonName(esp_reset_reason()),
                (int)esp_reset_reason());
  beginWatchdog();
#if !SIMULATE_INPUTS
  if (!audioAiBegin()) {
    Serial.println("AUDIO_AI_INIT_FAILED; running on water level only");
  }
#endif
}

void loop() {
  esp_task_wdt_reset();

  unsigned long nowMs = millis();
  if (nowMs - lastReadMs >= READ_INTERVAL_MS) {
    lastReadMs = nowMs;
    evaluateSafety(readWaterAndAudio(nowMs));
  }

  if (sensorFault && nowMs - lastLedToggleMs >= 250) {
    lastLedToggleMs = nowMs;
    ledOn = !ledOn;
    digitalWrite(STATUS_LED_PIN, ledOn ? HIGH : LOW);
  } else if (!sensorFault && ledOn) {
    ledOn = false;
    digitalWrite(STATUS_LED_PIN, LOW);
  }
  delay(10);
}
