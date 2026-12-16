#pragma once

#include <chrono>

namespace gateway {

// One limit with hysteresis and dwell time. Switches on when the value has been
// at or above the limit for the dwell time, and off when it has been below
// limit - hysteresis for the dwell time. An unknown value (NaN) keeps the state
// and restarts the dwell time.
class Latch {
 public:
  bool update(float value, float limit, float hysteresis, std::chrono::microseconds now,
              std::chrono::microseconds dwell) {
    const bool wants_change = on_ ? value < limit - hysteresis : value >= limit;
    if (!wants_change) {
      pending_ = false;
      return on_;
    }
    if (!pending_) {
      pending_ = true;
      since_ = now;
    }
    if (now - since_ >= dwell) {
      on_ = !on_;
      pending_ = false;
    }
    return on_;
  }

  // Restarts the dwell time, keeps the state.
  void restart_dwell() { pending_ = false; }

 private:
  bool on_{false};
  bool pending_{false};
  std::chrono::microseconds since_{0};
};

}  // namespace gateway
