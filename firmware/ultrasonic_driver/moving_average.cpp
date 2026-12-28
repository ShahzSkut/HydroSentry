#include "moving_average.h"

#include <math.h>

MovingAverage::MovingAverage(size_t window) {
  if (window < 1) window = 1;
  if (window > kMaxWindow) window = kMaxWindow;
  window_ = window;
}

float MovingAverage::add(float value) {
  if (isnan(value)) return this->value();

  buf_[head_] = value;  // overwrites the oldest value once the window is full
  if (count_ < window_) count_++;
  head_ = (head_ + 1) % window_;
  return this->value();
}

void MovingAverage::reset() {
  head_ = 0;
  count_ = 0;
}

float MovingAverage::value() const {
  if (count_ == 0) return NAN;
  // Re-add from the buffer instead of keeping a running sum, so float
  // rounding can't build up over weeks of running.
  float total = 0.0f;
  for (size_t i = 0; i < count_; i++) total += buf_[i];
  return total / (float)count_;
}
