#include "detect/detector.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace gateway {
namespace {

constexpr std::chrono::milliseconds kMaxRateWindow = std::chrono::minutes{10};

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::invalid_argument(message);
  }
}

// The comparisons are written so that NaN is rejected too.
void validate(const Limits& limits, const std::string& what) {
  require(!std::isnan(limits.warn) && !std::isnan(limits.alarm), what + ": limit is not a number");
  require(std::isinf(limits.warn) || limits.warn <= limits.alarm,
          what + ": warn limit is above the alarm limit");
  require(limits.hysteresis >= 0.0F && std::isfinite(limits.hysteresis),
          what + ": hysteresis must not be negative");
}

void validate(const RoiConfig& roi) {
  require(!roi.name.empty(), "ROI without a name");
  const std::string what = "ROI " + roi.name;
  // Compared this way round because col + width could overflow.
  require(roi.width >= 1 && roi.width <= kFrameWidth && roi.col <= kFrameWidth - roi.width &&
              roi.height >= 1 && roi.height <= kFrameHeight && roi.row <= kFrameHeight - roi.height,
          what + ": rectangle is empty or outside the image");
  validate(roi.absolute, what + ", absolute");
  validate(roi.delta, what + ", delta");
  validate(roi.rate, what + ", rate");
  require(!roi.reference.empty() || (std::isinf(roi.delta.warn) && std::isinf(roi.delta.alarm)),
          what + ": delta limit without a reference");
}

void validate(const DetectorConfig& config) {
  require(config.dwell.count() >= 0, "dwell time must not be negative");
  require(config.rate_window.count() > 0 && config.rate_window <= kMaxRateWindow,
          "rate window must be above 0 and at most 10 minutes");
  for (const RoiConfig& roi : config.rois) {
    validate(roi);
  }
}

// Index of the ROI with this name, or rois.size().
std::size_t find_roi(const std::vector<RoiConfig>& rois, const std::string& name) {
  const auto found =
      std::find_if(rois.begin(), rois.end(), [&](const RoiConfig& roi) { return roi.name == name; });
  return static_cast<std::size_t>(found - rois.begin());
}

bool same_rectangle(const RoiConfig& a, const RoiConfig& b) {
  return a.col == b.col && a.row == b.row && a.width == b.width && a.height == b.height;
}

// Ignores pixels that are not a number, such as broken ones of a sensor.
void measure(const Frame& frame, const RoiConfig& roi, RoiStatus& status) {
  float min = std::numeric_limits<float>::infinity();
  float max = -std::numeric_limits<float>::infinity();
  double sum = 0.0;
  int count = 0;
  for (std::size_t row = roi.row; row < roi.row + roi.height; ++row) {
    for (std::size_t col = roi.col; col < roi.col + roi.width; ++col) {
      const float value = frame.at(col, row);
      if (!std::isfinite(value)) {
        continue;
      }
      min = std::min(min, value);
      max = std::max(max, value);
      sum += static_cast<double>(value);
      ++count;
    }
  }
  const bool known = count > 0;
  status.min = known ? min : RoiStatus::kUnknown;
  status.max = known ? max : RoiStatus::kUnknown;
  status.mean = known ? static_cast<float>(sum / count) : RoiStatus::kUnknown;
}

State worst_state(const RoiStatus& status) {
  return std::max({status.absolute_state, status.delta_state, status.rate_state});
}

}  // namespace

State overall_state(const std::vector<RoiStatus>& rois) {
  const auto worst = std::max_element(
      rois.begin(), rois.end(),
      [](const RoiStatus& a, const RoiStatus& b) { return a.state < b.state; });
  return worst == rois.end() ? State::kOk : worst->state;
}

Detector::Detector(const DetectorConfig& config, double rate_hz) : rate_hz_{rate_hz} {
  require(rate_hz > 0.0 && std::isfinite(rate_hz), "frame rate must be above 0");
  configure(config);
}

void Detector::configure(const DetectorConfig& config) {
  validate(config);

  // Built completely before anything is replaced, so an error changes nothing.
  DetectorConfig new_config = config;
  std::vector<Memory> memory;
  std::vector<RoiStatus> status;
  memory.reserve(config.rois.size());
  status.reserve(config.rois.size());
  for (std::size_t i = 0; i < config.rois.size(); ++i) {
    const RoiConfig& roi = config.rois[i];
    require(find_roi(config.rois, roi.name) == i, "ROI " + roi.name + ": name is used twice");
    std::size_t reference = kNoReference;
    if (!roi.reference.empty()) {
      reference = find_roi(config.rois, roi.reference);
      require(reference < config.rois.size() && reference != i,
              "ROI " + roi.name + ": reference must be another ROI");
    }

    Memory entry{reference, RateWindow{config.rate_window, rate_hz_}, {}, {}, {}};
    RoiStatus entry_status;
    entry_status.name = roi.name;
    const std::size_t old = find_roi(config_.rois, roi.name);
    if (old < config_.rois.size() && same_rectangle(config_.rois[old], roi)) {
      entry.absolute = memory_[old].absolute;
      entry.rate = memory_[old].rate;
      if (config.rate_window == config_.rate_window) {
        entry.history = memory_[old].history;
      }
      entry_status = status_[old];
      if (config_.rois[old].reference == roi.reference) {
        entry.delta = memory_[old].delta;
      } else {
        // Another comparison. Without a reference, delta would also stay unknown
        // and an active alarm could never end.
        entry_status.delta = RoiStatus::kUnknown;
        entry_status.delta_state = State::kOk;
        entry_status.state = worst_state(entry_status);
      }
    }
    memory.push_back(std::move(entry));
    status.push_back(std::move(entry_status));
  }

  std::swap(config_, new_config);
  memory_.swap(memory);
  status_.swap(status);
}

State Detector::evaluate(MetricLatches& latches, float value, const Limits& limits,
                         std::chrono::microseconds now) const {
  const bool warn = latches.warn.update(value, limits.warn, limits.hysteresis, now, config_.dwell);
  const bool alarm =
      latches.alarm.update(value, limits.alarm, limits.hysteresis, now, config_.dwell);
  if (alarm) {
    return State::kAlarm;
  }
  return warn ? State::kWarn : State::kOk;
}

void Detector::restart_timing() {
  for (Memory& memory : memory_) {
    memory.history.clear();
    for (MetricLatches* latches : {&memory.absolute, &memory.delta, &memory.rate}) {
      latches->warn.restart_dwell();
      latches->alarm.restart_dwell();
    }
  }
}

const std::vector<RoiStatus>& Detector::process(const Frame& frame) {
  const auto now = frame.timestamp;
  if (now < last_timestamp_) {  // the source was restarted
    restart_timing();
  }
  last_timestamp_ = now;

  // All of them first: a reference can come after the ROI that uses it.
  for (std::size_t i = 0; i < status_.size(); ++i) {
    measure(frame, config_.rois[i], status_[i]);
  }

  for (std::size_t i = 0; i < status_.size(); ++i) {
    const RoiConfig& roi = config_.rois[i];
    Memory& memory = memory_[i];
    RoiStatus& status = status_[i];

    status.delta = memory.reference == kNoReference ? RoiStatus::kUnknown
                                                    : status.max - status_[memory.reference].mean;
    status.rate = RoiStatus::kUnknown;
    if (!std::isnan(status.max)) {
      memory.history.add(now, status.max);
      status.rate = memory.history.per_minute();
    }

    status.absolute_state = evaluate(memory.absolute, status.max, roi.absolute, now);
    status.delta_state = evaluate(memory.delta, status.delta, roi.delta, now);
    status.rate_state = evaluate(memory.rate, status.rate, roi.rate, now);
    status.state = worst_state(status);
  }
  return status_;
}

}  // namespace gateway
