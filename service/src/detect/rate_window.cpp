#include "detect/rate_window.hpp"

#include <cmath>
#include <limits>

namespace gateway {
namespace {

// Part of the window that the samples must cover. Below 1, so that a late or
// missing frame does not make the rate unknown.
constexpr double kMinCoverage = 0.9;

double to_minutes(std::chrono::microseconds time) {
  return std::chrono::duration<double, std::ratio<60>>{time}.count();
}

}  // namespace

// Both ends of the window have a sample, hence one more than window * rate.
RateWindow::RateWindow(std::chrono::microseconds window, double rate_hz)
    : window_{window},
      samples_(static_cast<std::size_t>(
                   std::ceil(std::chrono::duration<double>{window}.count() * rate_hz)) +
               1) {}

void RateWindow::drop_oldest() {
  first_ = (first_ + 1) % samples_.size();
  --count_;
}

void RateWindow::add(std::chrono::microseconds time, float value) {
  while (count_ > 0 && time - sample(0).time > window_) {
    drop_oldest();
  }
  if (count_ == samples_.size()) {
    drop_oldest();
  }
  samples_[(first_ + count_) % samples_.size()] = {time, value};
  ++count_;
}

float RateWindow::per_minute() const {
  constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();
  if (count_ < 2) {
    return kUnknown;
  }
  // Relative to the oldest sample, which keeps the numbers small.
  const Sample& oldest = sample(0);
  const double covered = to_minutes(sample(count_ - 1).time - oldest.time);
  if (covered < kMinCoverage * to_minutes(window_)) {
    return kUnknown;
  }
  double sum_t = 0.0;
  double sum_v = 0.0;
  double sum_tt = 0.0;
  double sum_tv = 0.0;
  for (std::size_t i = 0; i < count_; ++i) {
    const double t = to_minutes(sample(i).time - oldest.time);
    const double v = static_cast<double>(sample(i).value) - static_cast<double>(oldest.value);
    sum_t += t;
    sum_v += v;
    sum_tt += t * t;
    sum_tv += t * v;
  }
  const auto n = static_cast<double>(count_);
  return static_cast<float>((n * sum_tv - sum_t * sum_v) / (n * sum_tt - sum_t * sum_t));
}

}  // namespace gateway
