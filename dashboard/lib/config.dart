// Values copied from firmware/integration_test/integration_test.ino.
// If the firmware constants change, change them here too so the dashboard
// draws the danger line and rule lights in the right place.

/// Sensor mounting height above the "empty" level (SENSOR_HEIGHT_M).
const double sensorHeightCm = 100;

/// Siren turns on at or above this water level (DANGER_WATER_LEVEL_M).
const double dangerLevelCm = 60;

/// Water rising this fast counts as "rising fast" (MAX_RISE_RATE_MPS).
const double fastRiseCmPerS = 3;

/// AI score at or above this counts as an abnormal sound (ANOMALY_SCORE_THRESHOLD).
const double aiThreshold = 0.70;

/// Abnormal results in a row needed to sound the siren (CONFIRM_AUDIO_WINDOWS).
const int aiConfirmCount = 3;

/// The ultrasonic sensor cannot measure closer than this (MIN_DISTANCE_CM).
const double blindSpotCm = 22;

/// Firmware prints a reading every READ_INTERVAL_MS (2 s). No line for this
/// long means the board has stopped talking.
const Duration staleAfter = Duration(seconds: 6);

/// Serial speed used by Serial.begin() in the firmware.
const int baudRate = 115200;

/// Readings kept for the history charts (60 x 2 s = 2 minutes).
const int historyLength = 60;
