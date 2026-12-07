#ifndef JSNSR04T_FILTER_H
#define JSNSR04T_FILTER_H

#include <stddef.h>

class Jsnsr04tFilter {
 public:
  static constexpr size_t kWindowSize = 5;

  Jsnsr04tFilter();

  bool addSample(float distanceMeters);
  float averageDistanceMeters() const;

 private:
  float samples_[kWindowSize];
  size_t nextIndex_;
  size_t sampleCount_;
  float sampleSum_;
};

float waterHeightFromDistance(float referenceHeightMeters,
                              float distanceMeters);
float waterRiseRate(float currentWaterHeightMeters,
                    float previousWaterHeightMeters,
                    float elapsedSeconds);

#endif
