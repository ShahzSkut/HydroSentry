#include "jsnsr04t_filter.h"

#include <math.h>

Jsnsr04tFilter::Jsnsr04tFilter()
    : samples_{0.0f},
      nextIndex_(0),
      sampleCount_(0),
      sampleSum_(0.0f) {}

bool Jsnsr04tFilter::addSample(float distanceMeters) {
  if (!isfinite(distanceMeters) || distanceMeters < 0.0f) {
    return false;
  }

  if (sampleCount_ == kWindowSize) {
    sampleSum_ -= samples_[nextIndex_];
  } else {
    ++sampleCount_;
  }

  samples_[nextIndex_] = distanceMeters;
  sampleSum_ += distanceMeters;
  nextIndex_ = (nextIndex_ + 1) % kWindowSize;
  return true;
}

float Jsnsr04tFilter::averageDistanceMeters() const {
  return sampleCount_ == 0 ? 0.0f : sampleSum_ / sampleCount_;
}

float waterHeightFromDistance(float referenceHeightMeters,
                              float distanceMeters) {
  return referenceHeightMeters - distanceMeters;
}

float waterRiseRate(float currentWaterHeightMeters,
                    float previousWaterHeightMeters,
                    float elapsedSeconds) {
  if (!isfinite(elapsedSeconds) || elapsedSeconds <= 0.0f) {
    return 0.0f;
  }
  return (currentWaterHeightMeters - previousWaterHeightMeters) /
         elapsedSeconds;
}
