#pragma once

#include <stddef.h>

// Simple moving average over the last `window` values.
// Pure maths - no Arduino code here, so it can be tested on a laptop.
//
// NAN values are ignored, so one missed reading doesn't poison the average.
// Until the window has filled, it averages whatever it has so far.
class MovingAverage {
 public:
  static constexpr size_t kMaxWindow = 16;

  // window is clamped to 1..kMaxWindow. A window of 1 means no smoothing.
  explicit MovingAverage(size_t window);

  // Adds a value and returns the new average (NAN if nothing has been added yet).
  float add(float value);
  void reset();

  float value() const;  // NAN until at least one value has been added
  size_t count() const { return count_; }
  size_t window() const { return window_; }
  bool full() const { return count_ == window_; }

 private:
  size_t window_;
  float buf_[kMaxWindow];
  size_t head_ = 0;   // where the next value goes
  size_t count_ = 0;
};
