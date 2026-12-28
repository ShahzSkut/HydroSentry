#include "level_math.h"

#include <math.h>

float soundSpeedCmPerUs(float airTempC) {
  // 331.3 m/s at 0 C, plus 0.606 m/s per degree. 1 m/s = 0.0001 cm/us.
  return (331.3f + 0.606f * airTempC) * 0.0001f;
}

float echoToDistanceCm(uint32_t echoUs, float soundSpeedCmPerUs) {
  // The pulse travels down and back, so halve it.
  return (float)echoUs * soundSpeedCmPerUs / 2.0f;
}

float distanceToLevelCm(float distanceCm, float sensorHeightCm) {
  return sensorHeightCm - distanceCm;
}

bool isPlausibleDistance(float distanceCm, float minCm, float maxCm) {
  return !isnan(distanceCm) && distanceCm >= minCm && distanceCm <= maxCm;
}

float medianOfValid(const float* values, size_t count, size_t minValid) {
  float buf[16];
  size_t n = 0;
  for (size_t i = 0; i < count && n < 16; i++) {
    if (!isnan(values[i])) buf[n++] = values[i];
  }
  if (n == 0 || n < minValid) return NAN;

  // Insertion sort: fine for a handful of values.
  for (size_t i = 1; i < n; i++) {
    float key = buf[i];
    size_t j = i;
    while (j > 0 && buf[j - 1] > key) {
      buf[j] = buf[j - 1];
      j--;
    }
    buf[j] = key;
  }
  if (n % 2 == 1) return buf[n / 2];
  return (buf[n / 2 - 1] + buf[n / 2]) / 2.0f;
}
