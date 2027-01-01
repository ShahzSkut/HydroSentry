#include <Arduino.h>
#include <math.h>
#include <esp_idf_version.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "audio_ai.h"

// First integration bench test: safety_state_machine plus Edge Impulse audio
// from the INMP441 (see audio_ai.cpp for mic pins).
// Alarm rule agreed with Shahizz: the water level (JSN) gives the long siren;
// debris AND rain heard by the AI give only short siren beeps (ADVISORY).

#define SIMULATE_INPUTS 0

// Bench pinout, matching the JSN-SR04T + siren sketch that worked on the bench.
// The sensor runs in auto mode: it pings by itself, so there is no TRIG wire.
#define SIREN_CTRL_PIN 9
#define STATUS_LED_PIN 16
#define US_ECHO_PIN 10  // sensor TX/ECHO; the INMP441 uses 4-7 on the bench board

// Bench values: level = 1.00 m - distance, so the siren turns on with a target
// at 40 cm or closer and clears above 43 cm, the same as the bench sketch.
constexpr float SENSOR_HEIGHT_M = 1.00f;
constexpr float DANGER_WATER_LEVEL_M = 0.60f;
constexpr float CLEAR_WATER_LEVEL_M = 0.57f;
constexpr float MAX_RISE_RATE_MPS = 0.03f;
constexpr float MIN_DISTANCE_CM = 22.0f;   // blind spot
constexpr float MAX_DISTANCE_CM = 185.0f;
constexpr float MAX_SPREAD_CM = 10.0f;     // pulses further apart than this = unstable reading
constexpr uint32_t ECHO_TIMEOUT_US = 200000;  // auto mode: wait for the sensor's next pulse
constexpr uint8_t PULSES_PER_READING = 5;
constexpr uint8_t MIN_GOOD_PULSES = 3;
constexpr uint32_t PULSE_GAP_MS = 20;
constexpr uint32_t READ_INTERVAL_MS = 2000;
constexpr uint32_t SIREN_MIN_ON_MS = 5000;
constexpr uint8_t CONFIRM_RISE_SAMPLES = 2;
constexpr uint32_t AUDIO_PAIR_WINDOW_MS = 15000;  // debris and rain must both be heard within this
constexpr uint8_t BEEP_COUNT = 3;
constexpr uint32_t BEEP_ON_MS = 500;
constexpr uint32_t BEEP_OFF_MS = 300;
constexpr uint32_t BEEP_REPEAT_MS = 10000;  // beep again at most this often while it lasts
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
  float debrisScore;
  float rainScore;
  bool audioResultValid;
};

SystemState currentState = STATE_NORMAL;
volatile bool sirenActive = false;  // also read by the beep task
bool sensorFault = false;
uint8_t dangerStreak = 0;
uint8_t badReadingStreak = 0;
bool hasPrev = false;
float prevWaterLevelM = 0.0f;
unsigned long prevTimestampMs = 0;
unsigned long sirenOnAtMs = 0;
unsigned long lastReadMs = 0;
unsigned long lastLedToggleMs = 0;
bool ledOn = false;
int32_t lastMicPeak = 0;
int32_t lastMicRms = 0;
TaskHandle_t beepTaskHandle = nullptr;
bool hasBeeped = false;
bool demoMode = false;  // DEMO ONLY: acts as if debris and rain are heard, see checkDemoKey()
unsigned long lastBeepAtMs = 0;

void setSirenOutput(bool enable) {
  if (sirenActive == enable) return;
  sirenActive = enable;
  if (enable) sirenOnAtMs = millis();
  digitalWrite(SIREN_CTRL_PIN, enable ? HIGH : LOW);
  Serial.printf("SIREN_%s\n", enable ? "ON" : "OFF");
}

// Short advisory beeps run in their own task so the water reading (pulseIn)
// never stretches them. A long siren always wins: the task stops beeping once
// sirenActive is set, and loop() re-asserts the siren pin every pass.
void beepTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    for (uint8_t i = 0; i < BEEP_COUNT && !sirenActive; ++i) {
      digitalWrite(SIREN_CTRL_PIN, HIGH);
      vTaskDelay(pdMS_TO_TICKS(BEEP_ON_MS));
      if (sirenActive) break;
      digitalWrite(SIREN_CTRL_PIN, LOW);
      vTaskDelay(pdMS_TO_TICKS(BEEP_OFF_MS));
    }
  }
}

// True while debris and rain have both been heard in the last AUDIO_PAIR_WINDOW_MS.
bool debrisAndRainHeard(unsigned long nowMs) {
#if SIMULATE_INPUTS
  return false;
#else
  if (demoMode) return true;
  uint32_t debrisMs, rainMs;
  audioAiLastHeard(debrisMs, rainMs);
  return debrisMs != 0 && rainMs != 0 &&
         nowMs - debrisMs <= AUDIO_PAIR_WINDOW_MS && nowMs - rainMs <= AUDIO_PAIR_WINDOW_MS;
#endif
}

// ADVISORY: beep now, then at most every BEEP_REPEAT_MS, never over the long siren.
void updateAdvisory(bool advisory, unsigned long nowMs) {
  if (!advisory || sirenActive || beepTaskHandle == nullptr) return;
  if (hasBeeped && nowMs - lastBeepAtMs < BEEP_REPEAT_MS) return;
  hasBeeped = true;
  lastBeepAtMs = nowMs;
  Serial.println("SIREN_BEEP");
  xTaskNotifyGive(beepTaskHandle);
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
  // 11 = reset over the native USB port (e.g. after an upload). Not named in
  // older ESP-IDF versions, so it is matched by number.
  if ((int)reason == 11) return "USB";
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

// Median of the good pulses; NAN if too few were good or they disagree.
float stableMedianCm(float* values, uint8_t count) {
  if (count < MIN_GOOD_PULSES) return NAN;
  for (uint8_t i = 1; i < count; ++i) {
    float value = values[i];
    uint8_t j = i;
    while (j > 0 && values[j - 1] > value) {
      values[j] = values[j - 1];
      --j;
    }
    values[j] = value;
  }
  if (values[count - 1] - values[0] > MAX_SPREAD_CM) return NAN;
  return values[count / 2];
}

SensorSample readWaterAndAudio(unsigned long nowMs) {
#if SIMULATE_INPUTS
  static uint32_t step = 0;
  float level = (step >= 4 && step <= 6) ? 0.90f : 0.30f;
  ++step;
  return {true, level, nowMs, 0.0f, 0.0f, true};
#else
  float distances[PULSES_PER_READING];
  uint8_t good = 0;
  for (uint8_t i = 0; i < PULSES_PER_READING; ++i) {
    unsigned long echoUs = pulseIn(US_ECHO_PIN, HIGH, ECHO_TIMEOUT_US);
    if (echoUs != 0) {
      float distanceCm = (float)echoUs * 0.0343f / 2.0f;
      if (distanceCm >= MIN_DISTANCE_CM && distanceCm <= MAX_DISTANCE_CM) {
        distances[good++] = distanceCm;
      }
    }
    delay(PULSE_GAP_MS);
  }

  float distanceCm = stableMedianCm(distances, good);
  float levelM = (SENSOR_HEIGHT_M * 100.0f - distanceCm) / 100.0f;

  // Newest window, for the log only; the debris/rain decision uses
  // audioAiLastHeard(), which sees every window.
  SensorSample sample = {!isnan(distanceCm), levelM, nowMs, NAN, NAN, false};
  AudioAiResult ai;
  if (audioAiTakeResult(ai)) {
    lastMicPeak = ai.peak;
    lastMicRms = ai.rms;
    if (ai.ok) {
      sample.debrisScore = ai.debrisScore;
      sample.rainScore = ai.rainScore;
      sample.audioResultValid = true;
    }
  }
  return sample;
#endif
}

void evaluateSafety(const SensorSample& sample) {
  // Audio is checked first so the beeps still work while the water reading is missing.
  const bool advisory = debrisAndRainHeard(sample.timestampMs);

  if (!sample.valid || !isfinite(sample.waterLevelM)) {
    if (badReadingStreak < FAULT_AFTER_BAD_READINGS) ++badReadingStreak;
    if (badReadingStreak >= FAULT_AFTER_BAD_READINGS && !sensorFault) {
      sensorFault = true;
      Serial.println("SENSOR_FAULT");
    }
    if (!sirenActive) {
      if (sensorFault) currentState = STATE_SENSOR_FAULT;
      else currentState = advisory ? STATE_ADVISORY : STATE_NORMAL;
    }
    updateAdvisory(advisory, sample.timestampMs);
    Serial.printf("h=--- (no sensor) | AI_valid=%s | debris=%.2f | rain=%.2f | mic_peak=%ld | mic_rms=%ld | state=%s | siren=%s\n",
                  sample.audioResultValid ? "YES" : "NO", sample.debrisScore, sample.rainScore,
                  (long)lastMicPeak, (long)lastMicRms, stateToString(currentState), sirenActive ? "ON" : "OFF");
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

  const bool waterCritical = sample.waterLevelM >= DANGER_WATER_LEVEL_M;
  const bool rapidRise = dangerStreak >= CONFIRM_RISE_SAMPLES;

  // Only the water level turns on the long siren; audio never does.
  if (waterCritical || rapidRise) {
    setSirenOutput(true);
    currentState = STATE_WARNING;
  } else {
    const bool waterClear = sample.waterLevelM < CLEAR_WATER_LEVEL_M;
    const bool minimumOnTimeElapsed = millis() - sirenOnAtMs >= SIREN_MIN_ON_MS;
    if (sirenActive && waterClear && minimumOnTimeElapsed) {
      setSirenOutput(false);
    }
    if (sirenActive) currentState = STATE_WARNING;
    else currentState = advisory ? STATE_ADVISORY : STATE_NORMAL;
  }
  updateAdvisory(advisory, sample.timestampMs);

  Serial.printf("dist=%.1fcm | h=%.2fm | rise=%.3fm/s | AI_valid=%s | debris=%.2f | rain=%.2f | mic_peak=%ld | mic_rms=%ld | state=%s | siren=%s\n",
                (SENSOR_HEIGHT_M - sample.waterLevelM) * 100.0f, sample.waterLevelM, riseRateMps, sample.audioResultValid ? "YES" : "NO",
                sample.debrisScore, sample.rainScore, (long)lastMicPeak, (long)lastMicRms,
                stateToString(currentState), sirenActive ? "ON" : "OFF");
}

void setup() {
  pinMode(SIREN_CTRL_PIN, OUTPUT);
  digitalWrite(SIREN_CTRL_PIN, LOW);
  sirenActive = false;

  pinMode(STATUS_LED_PIN, OUTPUT);
  digitalWrite(STATUS_LED_PIN, LOW);
  pinMode(US_ECHO_PIN, INPUT_PULLDOWN);  // a loose ECHO wire reads LOW, not random noise

  Serial.begin(115200);
  Serial.printf("RESET_REASON=%s (%d)\n", resetReasonName(esp_reset_reason()),
                (int)esp_reset_reason());
  beginWatchdog();
  // Core 0, above the audio task, so beep timing stays steady.
  if (xTaskCreatePinnedToCore(beepTask, "beep", 2048, nullptr, 3, &beepTaskHandle, 0) != pdPASS) {
    beepTaskHandle = nullptr;
    Serial.println("BEEP_TASK_FAILED; advisory beeps disabled");
  }
#if !SIMULATE_INPUTS
  if (!audioAiBegin()) {
    Serial.println("AUDIO_AI_INIT_FAILED; running on water level only");
  }
#endif
}

// DEMO ONLY: typing d in the Serial Monitor turns demo mode on, which acts as if
// the AI hears debris and rain (ADVISORY, beeps every BEEP_REPEAT_MS); d again
// turns it off and ADVISORY ends at the next reading. Say it is simulated.
void checkDemoKey() {
  while (Serial.available()) {
    int c = Serial.read();
    if (c != 'd' && c != 'D') continue;
#if !SIMULATE_INPUTS
    demoMode = !demoMode;
    if (demoMode) {
      hasBeeped = false;  // beep straight away, even if it beeped recently
      Serial.println("DEMO_ON: simulated debris + rain (not the AI); type d to stop");
    } else {
      audioAiClearHeard();  // also drop anything heard during the demo
      Serial.println("DEMO_OFF");
    }
#endif
  }
}

void loop() {
  esp_task_wdt_reset();
  checkDemoKey();

  unsigned long nowMs = millis();
  if (nowMs - lastReadMs >= READ_INTERVAL_MS) {
    lastReadMs = nowMs;
    evaluateSafety(readWaterAndAudio(nowMs));
  }
  if (sirenActive) digitalWrite(SIREN_CTRL_PIN, HIGH);  // a beep ending can never silence the long siren

  // Status LED: fast blink = SENSOR_FAULT, slow blink = ADVISORY, off otherwise.
  uint32_t blinkMs = sensorFault ? 250 : (currentState == STATE_ADVISORY ? 600 : 0);
  if (blinkMs && nowMs - lastLedToggleMs >= blinkMs) {
    lastLedToggleMs = nowMs;
    ledOn = !ledOn;
    digitalWrite(STATUS_LED_PIN, ledOn ? HIGH : LOW);
  } else if (!blinkMs && ledOn) {
    ledOn = false;
    digitalWrite(STATUS_LED_PIN, LOW);
  }
  delay(10);
}
