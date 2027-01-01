#pragma once

#include <stdint.h>

// Driver for the JSN-SR04T waterproof ultrasonic sensor.
//
// Two modes:
//   TRIG/ECHO (mode 0): pulse TRIG high for 20 us, then time how long ECHO stays high.
//   Auto (trigPin = -1): the sensor pings by itself; just time its next ECHO pulse.
//     This is how the bench board is set up. Needs a longer echoTimeoutUs (~200 ms).
// The echo time covers the trip down to the water and back, so
//   distance = echo time x speed of sound / 2
//
// Wiring: ESP32-S3 pins are NOT 5 V tolerant. If ECHO swings to 5 V, put a
// voltage divider (e.g. 1k / 2k) or a level shifter on it.

enum class PingStatus : uint8_t {
  Ok,
  NoEcho,
  TooClose,
  TooFar,
};

struct PingResult {
  PingStatus status;
  uint32_t echoUs;
  float distanceCm;
};

const char* pingStatusName(PingStatus s);

struct JsnSr04tConfig {
  float airTempC = 27.0f;
  uint32_t echoTimeoutUs = 30000;
  float minDistanceCm = 25.0f;
  float maxDistanceCm = 450.0f;
  uint32_t minPingGapMs = 50;
};

class JsnSr04t {
 public:
  // trigPin = -1 for auto mode (no TRIG wire).
  JsnSr04t(int trigPin, int echoPin, const JsnSr04tConfig& config = JsnSr04tConfig());
  void begin();
  PingResult ping();
  float medianCm(uint8_t count, uint8_t minGood, uint8_t* goodOut = nullptr);
  void setAirTemperature(float airTempC);
  float airTemperature() const { return config_.airTempC; }

 private:
  int trigPin_;
  int echoPin_;
  JsnSr04tConfig config_;
  float soundSpeedCmPerUs_;
  uint32_t lastPingMs_ = 0;
  bool pinged_ = false;
};
