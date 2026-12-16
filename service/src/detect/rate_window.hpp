#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

namespace gateway {

// Rate of rise over the most recent part of a signal: the slope of a straight
// line fitted to all samples in the window, which averages out pixel noise.
class RateWindow {
 public:
  // Allocates room for a whole window at this sample rate. Nothing else does.
  RateWindow(std::chrono::microseconds window, double rate_hz);

  // Times must not go backwards; call clear() first if they do.
  void add(std::chrono::microseconds time, float value);
  void clear() { count_ = 0; }

  // Per minute. NaN until the samples cover the window.
  [[nodiscard]] float per_minute() const;

 private:
  struct Sample {
    std::chrono::microseconds time{0};
    float value{0.0F};
  };

  // Index 0 is the oldest sample.
  [[nodiscard]] const Sample& sample(std::size_t index) const {
    return samples_[(first_ + index) % samples_.size()];
  }
  void drop_oldest();

  std::chrono::microseconds window_;
  std::vector<Sample> samples_;  // ring buffer
  std::size_t first_{0};
  std::size_t count_{0};
};

}  // namespace gateway
