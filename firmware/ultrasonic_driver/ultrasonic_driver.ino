#define SIMULATE_SENSOR 1

#include "jsnsr04t_filter.h"

static constexpr float H_REFERENCE_METERS = 1.50f;
static constexpr float SIMULATED_BASE_DISTANCE_METERS = 1.20f;
static constexpr float SIMULATED_RISE_METERS = 0.25f;
static constexpr uint32_t SAMPLE_INTERVAL_MS = 1000;
static constexpr uint32_t SIMULATED_RISE_START_MS = 15000;

static Jsnsr04tFilter distanceFilter;
static uint32_t lastSampleMs = 0;
static bool hasPreviousWaterHeight = false;
static float previousWaterHeightMeters = 0.0f;
static uint32_t previousSampleMs = 0;

static float readDistanceMeters(uint32_t elapsedMs) {
#if SIMULATE_SENSOR
  const float riseMeters =
      elapsedMs >= SIMULATED_RISE_START_MS ? SIMULATED_RISE_METERS : 0.0f;
  const float noiseMeters = static_cast<float>(random(-15, 16)) / 1000.0f;
  return SIMULATED_BASE_DISTANCE_METERS - riseMeters + noiseMeters;
#else
#error "Implement the JSN-SR04T hardware reader before disabling simulation."
#endif
}

void setup() {
  Serial.begin(115200);
  randomSeed(micros());
  Serial.println("HydroSentry ultrasonic driver (simulation)");
  Serial.println("time_ms,distance_m,filtered_distance_m,h_water_m,R_rise_m_per_s");
}

void loop() {
  const uint32_t nowMs = millis();
  if (nowMs - lastSampleMs < SAMPLE_INTERVAL_MS) {
    return;
  }
  lastSampleMs = nowMs;

  const float distanceMeters = readDistanceMeters(nowMs);
  if (!distanceFilter.addSample(distanceMeters)) {
    Serial.println("ERROR: invalid ultrasonic distance sample");
    return;
  }

  const float filteredDistanceMeters = distanceFilter.averageDistanceMeters();
  const float waterHeightMeters =
      waterHeightFromDistance(H_REFERENCE_METERS, filteredDistanceMeters);

  float riseRateMetersPerSecond = 0.0f;
  if (hasPreviousWaterHeight) {
    const float elapsedSeconds =
        static_cast<float>(nowMs - previousSampleMs) / 1000.0f;
    riseRateMetersPerSecond = waterRiseRate(
        waterHeightMeters, previousWaterHeightMeters, elapsedSeconds);
  }

  Serial.print(nowMs);
  Serial.print(',');
  Serial.print(distanceMeters, 3);
  Serial.print(',');
  Serial.print(filteredDistanceMeters, 3);
  Serial.print(',');
  Serial.print(waterHeightMeters, 3);
  Serial.print(',');
  Serial.println(riseRateMetersPerSecond, 3);

  previousWaterHeightMeters = waterHeightMeters;
  previousSampleMs = nowMs;
  hasPreviousWaterHeight = true;
}
