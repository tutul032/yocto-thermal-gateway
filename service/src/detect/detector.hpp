#pragma once

#include <array>
#include <chrono>
#include <limits>
#include <string>
#include <vector>

#include "detect/latch.hpp"
#include "detect/rate_window.hpp"
#include "detect/roi.hpp"
#include "frames/frame.hpp"

namespace gateway {

// Result for one ROI. A temperature or rate that is not known is NaN.
struct RoiStatus {
  static constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();

  std::string name;

  float min{kUnknown};    // °C
  float mean{kUnknown};   // °C
  float max{kUnknown};    // °C
  float delta{kUnknown};  // °C, max above the mean of the reference; unknown without a reference
  float rate{kUnknown};   // °C/min, unknown until the rate window has filled

  // The worst of the three below, which say which metric caused it.
  State state{State::kOk};
  State absolute_state{State::kOk};
  State delta_state{State::kOk};
  State rate_state{State::kOk};
};

// The worst state of all ROIs, OK if there is none.
State overall_state(const std::vector<RoiStatus>& rois);

// Finds hotspots in thermal frames. Not thread-safe: call process() and
// configure() from the same thread.
class Detector {
 public:
  // `rate_hz` is the frame rate of the source. Throws std::invalid_argument if
  // a setting is not valid.
  Detector(const DetectorConfig& config, double rate_hz);

  // Replaces all ROIs and limits, also between two frames. An ROI with the same
  // name and rectangle as before keeps its state, but a new reference resets its
  // delta state. Throws std::invalid_argument if a setting is not valid, and
  // then changes nothing.
  void configure(const DetectorConfig& config);

  // Evaluates one frame, without allocating. The result has one entry per ROI
  // in the order of the config. It is overwritten by the next call of process()
  // or configure().
  const std::vector<RoiStatus>& process(const Frame& frame);

  [[nodiscard]] const std::vector<RoiStatus>& latest() const { return status_; }
  [[nodiscard]] const DetectorConfig& config() const { return config_; }

 private:
  static constexpr std::size_t kNoReference = std::numeric_limits<std::size_t>::max();

  struct MetricLatches {
    Latch warn;
    Latch alarm;
  };

  // What has to be remembered between frames for one ROI.
  struct Memory {
    std::size_t reference{kNoReference};  // index
    RateWindow history;                   // of the hottest pixel
    MetricLatches absolute;
    MetricLatches delta;
    MetricLatches rate;
  };

  State evaluate(MetricLatches& latches, float value, const Limits& limits,
                 std::chrono::microseconds now) const;
  void restart_timing();

  double rate_hz_;
  DetectorConfig config_;
  // One entry per ROI each, in the order of config_.rois.
  std::vector<Memory> memory_;
  std::vector<RoiStatus> status_;
  std::chrono::microseconds last_timestamp_{0};
};

}  // namespace gateway
