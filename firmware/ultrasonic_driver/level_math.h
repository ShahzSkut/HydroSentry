#pragma once

#include <stddef.h>
#include <stdint.h>

// Pure maths - no Arduino code here, so it can be tested on a laptop.

// Speed of sound in air (cm per microsecond) at the given air temperature.
// About 0.0347 cm/us at 27 C; it changes ~0.18% per degree.
float soundSpeedCmPerUs(float airTempC);

// Echo time (microseconds, there and back) to distance in cm.
float echoToDistanceCm(uint32_t echoUs, float soundSpeedCmPerUs);

// Distance from sensor down to the water, to water level above the reference point.
float distanceToLevelCm(float distanceCm, float sensorHeightCm);

bool isPlausibleDistance(float distanceCm, float minCm, float maxCm);

// Median of the values that are not NAN. Returns NAN if fewer than
// minValid values are usable. At most 16 values are considered.
float medianOfValid(const float* values, size_t count, size_t minValid);
