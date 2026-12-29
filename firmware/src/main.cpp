#include <Arduino.h>
#include <math.h>

#include "audio_classifier.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "esp_system.h"

// Change only this line to select a bench stage.
#define STAGE_JSN_ONLY 1
#define STAGE_MIC_AI 2
#define STAGE_FULL_SLEEP_ALARM 3
#define TEST_STAGE STAGE_JSN_ONLY

// Requested pin map. ESP32-S3 strap pins are GPIO0, 3, 45, and 46; GPIO1-7
// aren't straps, but may be routed to board peripherals. Verify the board
// schematic, and level-shift JSN ECHO if it can output 5 V (S3 GPIOs are not
// 5-V tolerant). In particular, check GPIO1/2 and GPIO4-7 against board use.
constexpr gpio_num_t US_TRIG_PIN = GPIO_NUM_1;
constexpr gpio_num_t US_ECHO_PIN = GPIO_NUM_2;
constexpr gpio_num_t BUZZER_MOSFET_PIN = GPIO_NUM_8;  // TODO: confirm board pin
constexpr uint32_t ECHO_TIMEOUT_US = 25000;
constexpr uint32_t READ_INTERVAL_MS = 500;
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

struct WaterReading {
  bool valid;
  float rawCm;
  float filteredCm;
  uint32_t timestampMs;
};

DistanceFilter distanceFilter;
uint32_t lastReadMs = 0;
float previousLevelCm = NAN;
uint32_t previousLevelAtMs = 0;

void beginUltrasonic() {
  pinMode(US_TRIG_PIN, OUTPUT);
  digitalWrite(US_TRIG_PIN, LOW);
  pinMode(US_ECHO_PIN, INPUT);
}

WaterReading readWater(uint32_t nowMs) {
  digitalWrite(US_TRIG_PIN, LOW);
  delayMicroseconds(3);
  digitalWrite(US_TRIG_PIN, HIGH);
  delayMicroseconds(12);
  digitalWrite(US_TRIG_PIN, LOW);

  const uint32_t echoUs = pulseIn(US_ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
  if (echoUs == 0) return {false, NAN, distanceFilter.value(), nowMs};

  const float rawCm = static_cast<float>(echoUs) * 0.0343f * 0.5f;
  if (rawCm > MAX_DISTANCE_CM) {
    return {false, rawCm, distanceFilter.value(), nowMs};
  }
  // An echo inside the JSN blind zone is not a precise distance, but it is a
  // conservative water-too-close indication for the independent alarm path.
  if (rawCm < MIN_DISTANCE_CM) return {true, rawCm, distanceFilter.value(), nowMs};
  return {true, rawCm, distanceFilter.add(rawCm), nowMs};
}

float riseRateCmPerSecond(const WaterReading& reading) {
  if (!reading.valid || !isfinite(reading.filteredCm)) return NAN;
  const float levelCm = SENSOR_HEIGHT_CM - reading.filteredCm;
  float rate = 0.0f;
  if (isfinite(previousLevelCm) && reading.timestampMs > previousLevelAtMs) {
    const float elapsedSeconds = (reading.timestampMs - previousLevelAtMs) / 1000.0f;
    rate = (levelCm - previousLevelCm) / elapsedSeconds;
  }
  previousLevelCm = levelCm;
  previousLevelAtMs = reading.timestampMs;
  return rate;
}

void printWaterReading(const WaterReading& reading) {
  if (!reading.valid) {
    Serial.printf("water raw_cm=%.1f filtered_cm=%.1f rise_cm_s=nan status=invalid_or_no_echo\n",
                  reading.rawCm, reading.filteredCm);
    return;
  }
  if (reading.rawCm < MIN_DISTANCE_CM) {
    Serial.printf("water raw_cm=%.1f filtered_cm=%.1f rise_cm_s=nan status=too_close_blind_zone\n",
                  reading.rawCm, reading.filteredCm);
    return;
  }
  Serial.printf("water raw_cm=%.1f filtered_cm=%.1f rise_cm_s=%.2f\n",
                reading.rawCm, reading.filteredCm, riseRateCmPerSecond(reading));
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
  const WaterReading reading = readWater(millis());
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
  beginUltrasonic();

#if TEST_STAGE == STAGE_JSN_ONLY
  Serial.println("HydroSentry STAGE_JSN_ONLY");
  Serial.println("JSN-SR04T TRIG=GPIO1 ECHO=GPIO2; ECHO must be <=3.3V");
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
  const uint32_t now = millis();
  if (now - lastReadMs >= READ_INTERVAL_MS) {
    lastReadMs = now;
    printWaterReading(readWater(now));
  }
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
