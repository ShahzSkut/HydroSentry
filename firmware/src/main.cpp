#include <Arduino.h>
#include <math.h>
#include <stdint.h>

#include "audio_classifier.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_system.h"

// Change only this line to select a bench stage.
#define STAGE_JSN_ONLY 1
#define STAGE_MIC_AI 2
#define STAGE_FULL_SLEEP_ALARM 3
#define TEST_STAGE STAGE_JSN_ONLY
#define DEBUG_DIAGNOSTICS 1

// Pin sanity/conflict check:
// - This build reserves GPIO1/2 for JSN TRIG/ECHO, GPIO4-7 for INMP441,
//   and GPIO8 for the provisional MOSFET signal. Do not reuse these for LoRa,
//   LEDs, buttons, or another peripheral in this build.
// - ESP32-S3 strapping pins are GPIO0, 3, 45, and 46. The listed pins are not
//   the standard strap pins, but board-specific routing may still conflict.
// - ESP32-S3 GPIOs are not 5-V tolerant; level-shift JSN ECHO if needed.
constexpr gpio_num_t US_TRIG_PIN = GPIO_NUM_1;
constexpr gpio_num_t US_ECHO_PIN = GPIO_NUM_2;
constexpr gpio_num_t BUZZER_MOSFET_PIN = GPIO_NUM_8;  // TODO: confirm board pin
constexpr uint32_t ECHO_TIMEOUT_US = 25000;
constexpr uint32_t READ_INTERVAL_MS = 500;
constexpr uint32_t PING_GAP_MS = 50;
constexpr uint8_t PINGS_PER_READING = 5;
constexpr uint8_t MIN_GOOD_PINGS = 3;
constexpr float MIN_DISTANCE_CM = 25.0f;
constexpr float MAX_DISTANCE_CM = 425.0f;
constexpr float SENSOR_HEIGHT_CM = 300.0f;  // TODO: set from installation geometry
constexpr float ALERT_THRESHOLD_CM = 80.0f; // TODO: set from site measurements
constexpr uint64_t SLEEP_INTERVAL_SECONDS = 60; // Bench setting; increase to minutes
constexpr uint32_t SERIAL_BOOT_HOLD_MS = 2000;
constexpr uint8_t FILTER_WINDOW_SIZE = 5;
constexpr uint8_t CLOSE_CONFIRM_SAMPLES = 2;
constexpr uint8_t SAFE_CONFIRM_SAMPLES = 3;
constexpr uint8_t CLEAR_CONFIRM_SAMPLES = 3;
constexpr uint32_t ALARM_COOLDOWN_MS = 5000;
constexpr uint8_t NO_ECHO_FAULT_PINGS = 5;

namespace {

class DistanceFilter {
 public:
  float add(float value) {
    if (!isfinite(value) || value < MIN_DISTANCE_CM || value > MAX_DISTANCE_CM) {
      return value_;
    }

    // The rolling median suppresses isolated splash/spray echoes while still
    // following a sustained level change.
    samples_[next_] = value;
    next_ = (next_ + 1) % FILTER_WINDOW_SIZE;
    if (count_ < FILTER_WINDOW_SIZE) ++count_;

    float sorted[FILTER_WINDOW_SIZE];
    for (uint8_t i = 0; i < count_; ++i) sorted[i] = samples_[i];
    for (uint8_t i = 1; i < count_; ++i) {
      const float item = sorted[i];
      uint8_t j = i;
      while (j > 0 && sorted[j - 1] > item) {
        sorted[j] = sorted[j - 1];
        --j;
      }
      sorted[j] = item;
    }
    value_ = count_ % 2 == 0
                 ? (sorted[count_ / 2 - 1] + sorted[count_ / 2]) * 0.5f
                 : sorted[count_ / 2];
    return value_;
  }

  float value() const { return value_; }

 private:
  float samples_[FILTER_WINDOW_SIZE] = {};
  uint8_t count_ = 0;
  uint8_t next_ = 0;
  float value_ = NAN;
};

enum class PingStatus : uint8_t { Ok, TooClose, NoEcho, TooFar };

struct PingResult {
  PingStatus status;
  uint32_t echoUs;
  float distanceCm;
};

struct PingCounts {
  uint8_t ok;
  uint8_t tooClose;
  uint8_t noEcho;
  uint8_t tooFar;
};

struct WaterReading {
  bool valid;
  float rawCm;
  float filteredCm;
  float riseRateCmPerSecond;
  uint32_t timestampMs;
  PingCounts pings;
};

DistanceFilter distanceFilter;
uint32_t lastReadMs = 0;
float previousLevelCm = NAN;
uint32_t previousLevelAtMs = 0;
uint8_t consecutiveNoEchoPings = 0;
bool sensorFault = false;
bool noEchoHintPrinted = false;
PingResult jsnBatch[PINGS_PER_READING];
bool jsnBatchActive = false;
uint8_t jsnBatchIndex = 0;
uint32_t nextBatchPingMs = 0;

const char* resetReasonName(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "POWERON";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_TASK_WDT: return "TASK_WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_INT_WDT: return "INT_WDT";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_SW: return "SOFTWARE";
    case ESP_RST_PANIC: return "PANIC";
    default: return "OTHER";
  }
}

void recordPingStatus(PingStatus status) {
  if (status == PingStatus::NoEcho) {
    if (consecutiveNoEchoPings < UINT8_MAX) ++consecutiveNoEchoPings;
    if (consecutiveNoEchoPings >= NO_ECHO_FAULT_PINGS && !sensorFault) {
      sensorFault = true;
      Serial.println("STATE:SENSOR_FAULT JSN repeated_no_echo");
    }
#if DEBUG_DIAGNOSTICS
    if (consecutiveNoEchoPings >= NO_ECHO_FAULT_PINGS && !noEchoHintPrinted) {
      noEchoHintPrinted = true;
      Serial.println("DIAG:JSN no_echo: check sensor supply (often 5V), shared GND, TRIG=GPIO1/ECHO=GPIO2 wiring and swap, ECHO divider/level shifter, and blind-zone obstruction.");
    }
#endif
    return;
  }

  consecutiveNoEchoPings = 0;
  noEchoHintPrinted = false;
  if (sensorFault) {
    sensorFault = false;
    Serial.println("STATE:SENSOR_RECOVERED JSN echo_returned");
  }
}

void beginUltrasonic() {
  pinMode(US_TRIG_PIN, OUTPUT);
  digitalWrite(US_TRIG_PIN, LOW);
  pinMode(US_ECHO_PIN, INPUT);
}

PingResult readPing() {
  digitalWrite(US_TRIG_PIN, LOW);
  delayMicroseconds(3);
  digitalWrite(US_TRIG_PIN, HIGH);
  delayMicroseconds(12);
  digitalWrite(US_TRIG_PIN, LOW);

  const uint32_t echoUs = pulseIn(US_ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
  if (echoUs == 0) return {PingStatus::NoEcho, 0, NAN};

  const float distanceCm = static_cast<float>(echoUs) * 0.0343f * 0.5f;
  if (distanceCm < MIN_DISTANCE_CM) {
    return {PingStatus::TooClose, echoUs, distanceCm};
  }
  if (distanceCm > MAX_DISTANCE_CM) {
    return {PingStatus::TooFar, echoUs, distanceCm};
  }
  return {PingStatus::Ok, echoUs, distanceCm};
}

void addPingCount(PingCounts& counts, PingStatus status) {
  switch (status) {
    case PingStatus::Ok: ++counts.ok; break;
    case PingStatus::TooClose: ++counts.tooClose; break;
    case PingStatus::NoEcho: ++counts.noEcho; break;
    case PingStatus::TooFar: ++counts.tooFar; break;
  }
}

float updateRiseRate(float filteredCm, uint32_t timestampMs) {
  if (!isfinite(filteredCm)) return NAN;
  const float levelCm = SENSOR_HEIGHT_CM - filteredCm;
  float rate = 0.0f;
  if (isfinite(previousLevelCm) && timestampMs > previousLevelAtMs) {
    const float elapsedSeconds = (timestampMs - previousLevelAtMs) / 1000.0f;
    rate = (levelCm - previousLevelCm) / elapsedSeconds;
  }
  previousLevelCm = levelCm;
  previousLevelAtMs = timestampMs;
  return rate;
}

void printWaterReading(const WaterReading& reading) {
  Serial.printf("water raw_cm=%.1f filtered_cm=%.1f rise_cm_s=%.2f "
                "pings_ok=%u pings_too_close=%u pings_no_echo=%u pings_too_far=%u\n",
                reading.rawCm, reading.filteredCm, reading.riseRateCmPerSecond,
                static_cast<unsigned>(reading.pings.ok),
                static_cast<unsigned>(reading.pings.tooClose),
                static_cast<unsigned>(reading.pings.noEcho),
                static_cast<unsigned>(reading.pings.tooFar));
}

WaterReading makeSinglePingReading(const PingResult& ping, uint32_t timestampMs) {
  recordPingStatus(ping.status);
  PingCounts counts = {};
  addPingCount(counts, ping.status);

  const bool valid = ping.status == PingStatus::Ok || ping.status == PingStatus::TooClose;
  const float filteredCm = ping.status == PingStatus::Ok
                               ? distanceFilter.add(ping.distanceCm)
                               : distanceFilter.value();
  const float rawCm = ping.status == PingStatus::NoEcho ? NAN : ping.distanceCm;
  const float riseRate = ping.status == PingStatus::Ok
                             ? updateRiseRate(filteredCm, timestampMs)
                             : NAN;
  return {valid, rawCm, filteredCm, riseRate,
          timestampMs, counts};
}

float medianGoodPings(const float* values, uint8_t count) {
  if (count < MIN_GOOD_PINGS) return NAN;
  float sorted[PINGS_PER_READING];
  for (uint8_t i = 0; i < count; ++i) sorted[i] = values[i];
  for (uint8_t i = 1; i < count; ++i) {
    const float item = sorted[i];
    uint8_t j = i;
    while (j > 0 && sorted[j - 1] > item) {
      sorted[j] = sorted[j - 1];
      --j;
    }
    sorted[j] = item;
  }
  return count % 2 == 0 ? (sorted[count / 2 - 1] + sorted[count / 2]) * 0.5f
                        : sorted[count / 2];
}

WaterReading makeBatchReading(const PingResult* results, uint8_t count,
                              uint32_t timestampMs) {
  PingCounts counts = {};
  float goodDistances[PINGS_PER_READING];
  uint8_t goodCount = 0;
  for (uint8_t i = 0; i < count; ++i) {
    recordPingStatus(results[i].status);
    addPingCount(counts, results[i].status);
    if (results[i].status == PingStatus::Ok) {
      goodDistances[goodCount++] = results[i].distanceCm;
    }
  }

  const float rawCm = medianGoodPings(goodDistances, goodCount);
  const bool valid = isfinite(rawCm);
  const float filteredCm = valid ? distanceFilter.add(rawCm) : distanceFilter.value();
  const float riseRate = valid ? updateRiseRate(filteredCm, timestampMs) : NAN;
  return {valid, rawCm, filteredCm, riseRate,
          timestampMs, counts};
}

void runJsnOnlyStage() {
  const uint32_t now = millis();
  if (!jsnBatchActive && now - lastReadMs >= READ_INTERVAL_MS) {
    lastReadMs = now;
    jsnBatchActive = true;
    jsnBatchIndex = 0;
    nextBatchPingMs = now;
  }
  if (!jsnBatchActive || static_cast<int32_t>(now - nextBatchPingMs) < 0) return;

  jsnBatch[jsnBatchIndex++] = readPing();
  if (jsnBatchIndex >= PINGS_PER_READING) {
    printWaterReading(makeBatchReading(jsnBatch, jsnBatchIndex, millis()));
    jsnBatchActive = false;
  } else {
    nextBatchPingMs = millis() + PING_GAP_MS;
  }
}

void logAudioCheck() {
  const AudioClassification result = audioClassifierRun();
  if (!result.valid) {
    Serial.printf("AI result unavailable; rms=%.1f peak=%ld\n",
                  result.rms, static_cast<long>(result.peak));
    return;
  }
  Serial.printf("AI source=%s abnormal_score=%.3f rms=%.1f peak=%ld\n",
                result.source, result.abnormalScore, result.rms,
                static_cast<long>(result.peak));
}

#if TEST_STAGE == STAGE_FULL_SLEEP_ALARM
enum class FullState : uint8_t { BootHold, Monitor, Alarm, Cooldown };
FullState fullState = FullState::BootHold;
uint32_t nextActionMs = 0;
uint8_t closeStreak = 0;
uint8_t clearStreak = 0;
bool alarmLatched = false;
bool alarmOutputInitialized = false;

void transitionTo(FullState next, const char* message) {
  fullState = next;
  Serial.printf("STATE:%s\n", message);
}

// Path A is the hardware-only water safety path. It owns the debounce,
// hysteresis, and latch decisions; classifier results never enter these tests.
bool pathAConfirmClose(bool tooClose) {
  if (!tooClose) {
    closeStreak = 0;
    return false;
  }
  clearStreak = 0;
  if (closeStreak < CLOSE_CONFIRM_SAMPLES) ++closeStreak;
  return closeStreak >= CLOSE_CONFIRM_SAMPLES;
}

bool pathAConfirmAlarmClear(bool safelyClear) {
  if (safelyClear) {
    if (clearStreak < CLEAR_CONFIRM_SAMPLES) ++clearStreak;
  } else {
    clearStreak = 0;
  }
  return clearStreak >= CLEAR_CONFIRM_SAMPLES;
}

bool pathAConfirmSafeForSleep(bool safelyClear) {
  if (safelyClear) {
    if (clearStreak < SAFE_CONFIRM_SAMPLES) ++clearStreak;
  } else {
    clearStreak = 0;
  }
  return clearStreak >= SAFE_CONFIRM_SAMPLES;
}

void setAlarmOutput(bool enabled) {
  if (!alarmOutputInitialized || alarmLatched != enabled) {
    alarmLatched = enabled;
    digitalWrite(BUZZER_MOSFET_PIN, enabled ? HIGH : LOW);
    Serial.printf("ALARM_OUTPUT:%s (GPIO%d placeholder)\n",
                  enabled ? "ON" : "OFF", static_cast<int>(BUZZER_MOSFET_PIN));
  }
  alarmOutputInitialized = true;
}

void enterDeepSleep() {
  Serial.printf("STATE:SLEEP timer_seconds=%llu\n",
                static_cast<unsigned long long>(SLEEP_INTERVAL_SECONDS));
  Serial.flush();
  esp_sleep_enable_timer_wakeup(SLEEP_INTERVAL_SECONDS * 1000000ULL);
  esp_deep_sleep_start();
}

void sampleFullMode() {
  Serial.println("STATE:WAKE_JSN");
  const WaterReading reading = makeSinglePingReading(readPing(), millis());
  printWaterReading(reading);

  if (!reading.valid) {
    closeStreak = 0;
    clearStreak = 0;
    transitionTo(FullState::Cooldown, "COOLDOWN invalid_sensor_retry");
    nextActionMs = millis() + READ_INTERVAL_MS;
    return;
  }

  // Use the raw measurement for the safety trip so filtering cannot hide a
  // sudden rise. Filtered distance remains useful for diagnostics/trend output.
  const bool tooClose = reading.rawCm <= ALERT_THRESHOLD_CM;
  if (fullState == FullState::Alarm) {
    if (pathAConfirmAlarmClear(reading.rawCm > ALERT_THRESHOLD_CM + 10.0f)) {
      setAlarmOutput(false);
      closeStreak = 0;
      transitionTo(FullState::Cooldown, "COOLDOWN alarm_clear_confirmed");
      nextActionMs = millis() + ALARM_COOLDOWN_MS;
    } else {
      nextActionMs = millis() + READ_INTERVAL_MS;
    }
    return;
  }

  const bool alarmConfirmed = pathAConfirmClose(tooClose);
  if (tooClose) {
    transitionTo(FullState::Monitor, "AI_CHECK water_threshold");
    logAudioCheck();
    if (alarmConfirmed) {
      setAlarmOutput(true);
      transitionTo(FullState::Alarm, "ALARM latched_after_debounce");
      nextActionMs = millis() + READ_INTERVAL_MS;
    } else {
      transitionTo(FullState::Cooldown, "COOLDOWN close_debounce");
      nextActionMs = millis() + READ_INTERVAL_MS;
    }
    return;
  }

  if (pathAConfirmSafeForSleep(reading.rawCm > ALERT_THRESHOLD_CM)) {
    enterDeepSleep();
  } else {
    transitionTo(FullState::Cooldown, "COOLDOWN safe_confirmation");
    nextActionMs = millis() + READ_INTERVAL_MS;
  }
}

void runFullStage() {
  const uint32_t now = millis();
  if (static_cast<int32_t>(now - nextActionMs) < 0) return;
  if (fullState == FullState::BootHold) {
    transitionTo(FullState::Monitor, "BOOT_HOLD complete");
  }
  if (fullState == FullState::Cooldown) {
    if (static_cast<int32_t>(now - nextActionMs) < 0) return;
    if (alarmLatched) {
      sampleFullMode();
      return;
    }
    transitionTo(FullState::Monitor, "COOLDOWN complete");
  }
  sampleFullMode();
}
#endif

}  // namespace

void setup() {
  Serial.begin(115200);
  audioClassifierSetDebugDiagnostics(DEBUG_DIAGNOSTICS != 0);
  beginUltrasonic();
#if DEBUG_DIAGNOSTICS
  const esp_reset_reason_t resetReason = esp_reset_reason();
  Serial.printf("RESET_REASON=%s (%d)\n", resetReasonName(resetReason),
                static_cast<int>(resetReason));
#endif

#if TEST_STAGE == STAGE_JSN_ONLY
  Serial.println("HydroSentry STAGE_JSN_ONLY");
  Serial.println("JSN-SR04T TRIG=GPIO1 ECHO=GPIO2; ECHO must be <=3.3V");
  Serial.printf("Echo timeout=%luus, ping gap=%lums; pings=%u (min good=%u), report=%lums\n",
                static_cast<unsigned long>(ECHO_TIMEOUT_US),
                static_cast<unsigned long>(PING_GAP_MS),
                static_cast<unsigned>(PINGS_PER_READING),
                static_cast<unsigned>(MIN_GOOD_PINGS),
                static_cast<unsigned long>(READ_INTERVAL_MS));
#elif TEST_STAGE == STAGE_MIC_AI
  Serial.println("HydroSentry STAGE_MIC_AI");
  Serial.println("INMP441 SD=GPIO4 LR=GPIO5 WS=GPIO6 SCK=GPIO7");
  if (!audioClassifierBegin()) Serial.println("MIC_INIT_FAILED");
#elif TEST_STAGE == STAGE_FULL_SLEEP_ALARM
  pinMode(BUZZER_MOSFET_PIN, OUTPUT);
  digitalWrite(BUZZER_MOSFET_PIN, LOW);
  Serial.println("HydroSentry STAGE_FULL_SLEEP_ALARM");
  Serial.printf("Buzzer/MOSFET GPIO%d is a placeholder; verify hardware before connecting.\n",
                static_cast<int>(BUZZER_MOSFET_PIN));
  Serial.println("PATH A safety: raw JSN threshold + debounce controls alarm; AI is diagnostic only.");
  if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
    nextActionMs = millis();
  } else {
    nextActionMs = millis() + SERIAL_BOOT_HOLD_MS;
    Serial.println("STATE:BOOT_HOLD serial_window_ms=2000");
  }
#else
#error "TEST_STAGE must be STAGE_JSN_ONLY, STAGE_MIC_AI, or STAGE_FULL_SLEEP_ALARM"
#endif
}

void loop() {
#if TEST_STAGE == STAGE_JSN_ONLY
  runJsnOnlyStage();
  yield();
#elif TEST_STAGE == STAGE_MIC_AI
  static uint32_t lastInferenceMs = 0;
  const uint32_t now = millis();
  if (now - lastInferenceMs >= 1000) {
    lastInferenceMs = now;
    logAudioCheck();
  }
  yield();
#elif TEST_STAGE == STAGE_FULL_SLEEP_ALARM
  runFullStage();
  yield();
#endif
}
