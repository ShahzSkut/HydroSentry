// HydroSentry - JSN-SR04T ULTRASONIC DRIVER (bench test)
//
// Just the ultrasonic sensor on an ESP32-S3. No LoRa, no alarm logic.
// Open in the Arduino IDE, upload, then open the Serial Monitor at 115200.
//
// The sensor is in trigger/echo mode. Each reading prints five bounded pings,
// then a median and moving average.
// Hold the sensor over a bucket of water and compare with a tape measure.
//
// Type an air temperature in C + Enter to update the speed-of-sound correction.

#include <Arduino.h>
#include "level_math.h"
#include "moving_average.h"

#include "config.h"
#include "pins_upstream.h"
#include "jsn_sr04t.h"

static JsnSr04tConfig sensorConfig() {
  JsnSr04tConfig c;
  c.airTempC = AIR_TEMP_C;
  c.echoTimeoutUs = ECHO_TIMEOUT_US;
  c.minDistanceCm = MIN_VALID_DISTANCE_CM;
  c.maxDistanceCm = MAX_VALID_DISTANCE_CM;
  c.minPingGapMs = PING_GAP_MS;
  return c;
}

static JsnSr04t sensor(PIN_US_TRIG, PIN_US_ECHO, sensorConfig());
static MovingAverage smoothing(MOVING_AVERAGE_READINGS);
static uint32_t lastReadMs = 0;
static uint32_t lastLedToggleMs = 0;
static uint32_t lastBuzzerBeepMs = 0;
static uint32_t buzzerOffAtMs = 0;
static uint8_t consecutiveBadReadings = 0;
static uint8_t consecutiveTooCloseReadings = 0;
static bool sensorFault = false;
static bool ledOn = false;
static bool buzzerOn = false;
static bool tooCloseAlert = false;

constexpr uint32_t BUZZER_REPEAT_MS = 2000;
constexpr uint32_t BUZZER_BEEP_MS = 180;
constexpr uint8_t TOO_CLOSE_READINGS_TO_ALERT = 2;

static void checkSerialForTemperature() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;
  const float temperature = line.toFloat();
  if (temperature < -10.0f || temperature > 60.0f) {
    Serial.printf("# ignored '%s' - enter air temperature in C, e.g. 27.5\n",
                  line.c_str());
    return;
  }
  sensor.setAirTemperature(temperature);
  Serial.printf("# air temperature %.1f C -> speed of sound %.5f cm/us\n",
                temperature, soundSpeedCmPerUs(temperature));
}

static void takeReading(uint32_t nowMs) {
  float pings[16];
  uint8_t good = 0;
  uint8_t tooClose = 0;
  uint8_t noEcho = 0;
  uint8_t tooFar = 0;
  for (uint8_t i = 0; i < PINGS_PER_READING; i++) {
    PingResult p = sensor.ping();
    pings[i] = p.distanceCm;
    switch (p.status) {
      case PingStatus::Ok: ++good; break;
      case PingStatus::TooClose: ++tooClose; break;
      case PingStatus::NoEcho: ++noEcho; break;
      case PingStatus::TooFar: ++tooFar; break;
    }
    Serial.printf("# ping %u: echo %lu us, %.1f cm, %s\n",
                  (unsigned)i, (unsigned long)p.echoUs, p.distanceCm,
                  pingStatusName(p.status));
  }

  const bool mostlyTooClose = tooClose > PINGS_PER_READING / 2;
  if (mostlyTooClose) {
    if (consecutiveTooCloseReadings < TOO_CLOSE_READINGS_TO_ALERT) {
      ++consecutiveTooCloseReadings;
    }
  } else {
    consecutiveTooCloseReadings = 0;
  }
  tooCloseAlert = consecutiveTooCloseReadings >= TOO_CLOSE_READINGS_TO_ALERT;

  float median = medianOfValid(pings, PINGS_PER_READING, MIN_GOOD_PINGS);
  float lowest = NAN, highest = NAN;
  for (uint8_t i = 0; i < PINGS_PER_READING; i++) {
    if (isnan(pings[i])) continue;
    if (isnan(lowest) || pings[i] < lowest) lowest = pings[i];
    if (isnan(highest) || pings[i] > highest) highest = pings[i];
  }
  if (!isnan(median) && highest - lowest > MAX_SPREAD_CM) {
    Serial.printf("# unstable: good pings spread %.1f cm (max %.0f)\n", highest - lowest, MAX_SPREAD_CM);
    median = NAN;
  }
  float averaged;
  if (isnan(median)) {
    if (consecutiveBadReadings < FAULT_AFTER_BAD_READINGS) ++consecutiveBadReadings;
    averaged = smoothing.value();
  } else {
    consecutiveBadReadings = 0;
    averaged = smoothing.add(median);
  }

  if (consecutiveBadReadings >= FAULT_AFTER_BAD_READINGS && !sensorFault) {
    sensorFault = true;
    Serial.println("SENSOR_FAULT");
  } else if (consecutiveBadReadings == 0 && sensorFault) {
    sensorFault = false;
    Serial.println("SENSOR_RECOVERED");
  }

  Serial.printf("%lu,%u,%u,%u,%u,%.1f,%.1f,%.1f,%.1f,%u\n",
                (unsigned long)nowMs, (unsigned)good, (unsigned)tooClose, (unsigned)noEcho,
                (unsigned)tooFar, median, averaged,
                isnan(averaged) ? NAN : distanceToLevelCm(averaged, SENSOR_HEIGHT_CM),
                sensor.airTemperature(),
                (unsigned)tooCloseAlert);
}

static void updateBuzzer(uint32_t nowMs) {
  if (!tooCloseAlert) {
    if (buzzerOn) digitalWrite(PIN_BUZZER, LOW);
    buzzerOn = false;
    lastBuzzerBeepMs = 0;
    return;
  }

  if (buzzerOn && (int32_t)(nowMs - buzzerOffAtMs) >= 0) {
    digitalWrite(PIN_BUZZER, LOW);
    buzzerOn = false;
  }

  if (!buzzerOn && (lastBuzzerBeepMs == 0 || nowMs - lastBuzzerBeepMs >= BUZZER_REPEAT_MS)) {
    digitalWrite(PIN_BUZZER, HIGH);
    buzzerOn = true;
    buzzerOffAtMs = nowMs + BUZZER_BEEP_MS;
    lastBuzzerBeepMs = nowMs;
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(50);
  delay(500);

  Serial.println();
  Serial.println("# HydroSentry ultrasonic driver (JSN-SR04T)");
  if (PIN_US_TRIG < 0) {
    Serial.printf("# auto mode (no TRIG), ECHO GPIO%d (through a divider if the sensor outputs 5 V)\n",
                  PIN_US_ECHO);
  } else {
    Serial.printf("# TRIG GPIO%d, ECHO GPIO%d (ECHO through a divider if the sensor outputs 5 V)\n",
                  PIN_US_TRIG, PIN_US_ECHO);
  }
  Serial.printf("# %u pings per reading, median needs %u good within %.0f cm, moving average over %u readings\n",
                (unsigned)PINGS_PER_READING, (unsigned)MIN_GOOD_PINGS, MAX_SPREAD_CM,
                (unsigned)MOVING_AVERAGE_READINGS);
  Serial.printf("# active buzzer signal GPIO%d; beep on repeated TOO_CLOSE only, every %lu ms\n",
                PIN_BUZZER, (unsigned long)BUZZER_REPEAT_MS);
  Serial.printf("# valid range %.0f-%.0f cm, sensor height %.0f cm\n", MIN_VALID_DISTANCE_CM,
                MAX_VALID_DISTANCE_CM, SENSOR_HEIGHT_CM);
  Serial.println("# type air temperature in C + Enter to update sound-speed correction");
  sensor.begin();
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_STATUS_LED, OUTPUT);
  digitalWrite(PIN_STATUS_LED, LOW);
  Serial.println("t_ms,good_pings,too_close_pings,no_echo_pings,too_far_pings,median_cm,average_cm,level_cm,air_temp_c,buzzer_alert");
}

void loop() {
  checkSerialForTemperature();
  uint32_t now = millis();
  updateBuzzer(now);
  if (sensorFault && now - lastLedToggleMs >= 250) {
    lastLedToggleMs = now;
    ledOn = !ledOn;
    digitalWrite(PIN_STATUS_LED, ledOn ? HIGH : LOW);
  } else if (!sensorFault && ledOn) {
    ledOn = false;
    digitalWrite(PIN_STATUS_LED, LOW);
  }
  if (now - lastReadMs >= READ_INTERVAL_MS) {
    lastReadMs = now;
    takeReading(now);
  }
  delay(10);
}
