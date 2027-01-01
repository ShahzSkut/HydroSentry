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
  NoEcho,       // timed out: nothing came back (sensor unplugged, water out of range)
  TooClose,     // inside the ~25 cm blind zone
  TooFar,       // beyond the practical range
};

struct PingResult {
  PingStatus status;
  uint32_t echoUs;   // 0 if no echo
  float distanceCm;  // NAN unless status is Ok
};

const char* pingStatusName(PingStatus s);

struct JsnSr04tConfig {
  float airTempC = 27.0f;          // sets the speed of sound
  uint32_t echoTimeoutUs = 30000;  // ~5 m round trip
  float minDistanceCm = 25.0f;     // blind zone
  float maxDistanceCm = 450.0f;
  uint32_t minPingGapMs = 60;      // sensor needs ~50 ms to settle between pings
};

class JsnSr04t {
 public:
  // trigPin = -1 for auto mode (no TRIG wire).
  JsnSr04t(int trigPin, int echoPin, const JsnSr04tConfig& config = JsnSr04tConfig());

  void begin();

  // One ping. Waits first if the last ping was less than minPingGapMs ago,
  // then blocks for up to echoTimeoutUs.
  PingResult ping();

  // Takes `count` pings (max 16) and returns the median of the good ones,
  // which throws away splashes and odd echoes. NAN if fewer than `minGood`
  // pings were good. `goodOut` (optional) gets the number of good pings.
  float medianCm(uint8_t count, uint8_t minGood, uint8_t* goodOut = nullptr);

  // Update this from a temperature sensor if one is fitted.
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
