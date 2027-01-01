#include "jsn_sr04t.h"

#include <Arduino.h>
#include <math.h>
#include "level_math.h"

const char* pingStatusName(PingStatus s) {
  switch (s) {
    case PingStatus::Ok: return "ok";
    case PingStatus::NoEcho: return "no_echo";
    case PingStatus::TooClose: return "too_close";
    case PingStatus::TooFar: return "too_far";
  }
  return "?";
}

JsnSr04t::JsnSr04t(int trigPin, int echoPin, const JsnSr04tConfig& config)
    : trigPin_(trigPin), echoPin_(echoPin), config_(config) {
  soundSpeedCmPerUs_ = soundSpeedCmPerUs(config_.airTempC);
}

void JsnSr04t::begin() {
  if (trigPin_ >= 0) {
    pinMode(trigPin_, OUTPUT);
    digitalWrite(trigPin_, LOW);
  }
  pinMode(echoPin_, INPUT_PULLDOWN);  // a loose ECHO wire reads LOW, not random noise
}

void JsnSr04t::setAirTemperature(float airTempC) {
  config_.airTempC = airTempC;
  soundSpeedCmPerUs_ = soundSpeedCmPerUs(airTempC);
}

PingResult JsnSr04t::ping() {
  if (pinged_) {
    const uint32_t since = millis() - lastPingMs_;
    if (since < config_.minPingGapMs) delay(config_.minPingGapMs - since);
  }

  if (trigPin_ >= 0) {
    digitalWrite(trigPin_, LOW);
    delayMicroseconds(4);
    digitalWrite(trigPin_, HIGH);
    delayMicroseconds(20);  // JSN-SR04T wants >= 10 us; some versions need ~20 us
    digitalWrite(trigPin_, LOW);
  }

  PingResult result;
  result.echoUs = pulseIn(echoPin_, HIGH, config_.echoTimeoutUs);
  lastPingMs_ = millis();
  pinged_ = true;

  result.distanceCm = NAN;
  if (result.echoUs == 0) {
    result.status = PingStatus::NoEcho;
    return result;
  }

  const float distanceCm = echoToDistanceCm(result.echoUs, soundSpeedCmPerUs_);
  if (distanceCm < config_.minDistanceCm) {
    result.status = PingStatus::TooClose;
  } else if (distanceCm > config_.maxDistanceCm) {
    result.status = PingStatus::TooFar;
  } else {
    result.status = PingStatus::Ok;
    result.distanceCm = distanceCm;
  }
  return result;
}

float JsnSr04t::medianCm(uint8_t count, uint8_t minGood, uint8_t* goodOut) {
  if (count > 16) count = 16;
  float pings[16];
  uint8_t good = 0;
  for (uint8_t i = 0; i < count; i++) {
    pings[i] = ping().distanceCm;
    if (!isnan(pings[i])) good++;
  }
  if (goodOut) *goodOut = good;
  return medianOfValid(pings, count, minGood);
}
