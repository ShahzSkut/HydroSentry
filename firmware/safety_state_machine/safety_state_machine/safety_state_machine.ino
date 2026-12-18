#include <Arduino.h>

#define SIMULATE_INPUTS 1

// Confirm final GPIO pin against electrical pinout audit before hardware wiring
#define SIREN_CTRL_PIN 14

// Configurable safety thresholds (tune via site testing, not arbitrary guesses)
const float DANGER_WATER_LEVEL_M = 0.80f; // Example water height threshold (m)
const float MAX_RISE_RATE_MPS    = 0.03f; // Example rapid rise rate (0.03 m/s = 3 cm/s)
const uint8_t CONFIRM_SAMPLES    = 2;     // Consecutive triggers required to confirm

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
  bool abnormalAudioFlag; // Supplementary AI input only
};

SystemState currentState = STATE_NORMAL;
bool sirenActive = false;
uint8_t dangerStreak = 0;

bool hasPrev = false;
float prevWaterLevelM = 0.0f;
unsigned long prevTimestampMs = 0;

void setSirenOutput(bool enable) {
  sirenActive = enable;
  digitalWrite(SIREN_CTRL_PIN, enable ? HIGH : LOW);
}

const char* stateToString(SystemState s) {
  switch (s) {
    case STATE_NORMAL:       return "NORMAL";
    case STATE_ADVISORY:     return "ADVISORY";
    case STATE_WARNING:      return "WARNING";
    case STATE_SENSOR_FAULT: return "SENSOR_FAULT";
    default:               return "UNKNOWN";
  }
}

void evaluateSafety(const SensorSample& sample) {
  if (!sample.valid) {
    currentState = STATE_SENSOR_FAULT;
    dangerStreak = 0;
    // Keep siren off unless already latched in an active warning, or handle per safety policy
    setSirenOutput(false);
    return;
  }

  float riseRateMps = 0.0f;
  if (hasPrev && sample.timestampMs > prevTimestampMs) {
    float dtSec = (sample.timestampMs - prevTimestampMs) / 1000.0f;
    riseRateMps = (sample.waterLevelM - prevWaterLevelM) / dtSec;
  }

  prevWaterLevelM = sample.waterLevelM;
  prevTimestampMs = sample.timestampMs;
  hasPrev = true;

  bool waterDanger = (sample.waterLevelM >= DANGER_WATER_LEVEL_M) ||
                     (riseRateMps >= MAX_RISE_RATE_MPS);

  if (waterDanger) {
    dangerStreak++;
  } else {
    dangerStreak = 0;
  }

  if (dangerStreak >= CONFIRM_SAMPLES) {
    currentState = STATE_WARNING;
    setSirenOutput(true); // Immediate independent trigger regardless of AI
  } else if (currentState != STATE_WARNING) {
    setSirenOutput(false);
    currentState = sample.abnormalAudioFlag ? STATE_ADVISORY : STATE_NORMAL;
  }

  Serial.print("h=");
  Serial.print(sample.waterLevelM, 2);
  Serial.print("m | R_rise=");
  Serial.print(riseRateMps, 3);
  Serial.print("m/s | AI_abn=");
  Serial.print(sample.abnormalAudioFlag ? "YES" : "NO");
  Serial.print(" | State=");
  Serial.print(stateToString(currentState));
  Serial.print(" | SIREN=");
  Serial.println(sirenActive ? "ON (HIGH)" : "OFF (LOW)");
}

SensorSample getSimulatedSample(uint32_t step) {
  unsigned long nowMs = step * 2000UL;
  // Steps 0-2: normal; Step 3: advisory audio; Steps 4-6: rapid rise-rate spike; Step 7: invalid reading
  if (step < 3) {
    return {true, 0.20f + 0.01f * step, nowMs, false};
  } else if (step == 3) {
    return {true, 0.22f, nowMs, true};
  } else if (step <= 6) {
    float h = 0.22f + 0.12f * (step - 3); // +0.12m every 2s = 0.06 m/s rise rate
    return {true, h, nowMs, false};        // AI is NO, yet siren must still trigger
  } else if (step == 7) {
    return {false, -1.0f, nowMs, false};
  }
  return {true, 0.20f, nowMs, false};
}

void setup() {
  Serial.begin(115200);
  pinMode(SIREN_CTRL_PIN, OUTPUT);
  setSirenOutput(false);
}

void loop() {
  static uint32_t step = 0;
#if SIMULATE_INPUTS
  SensorSample sample = getSimulatedSample(step++);
  evaluateSafety(sample);
  delay(1000);
#endif
}