#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace gateway {

// Ordered by severity, so states can be compared.
enum class State : std::uint8_t { kOk, kWarn, kAlarm };

constexpr const char* to_string(State state) {
  switch (state) {
    case State::kWarn:
      return "WARN";
    case State::kAlarm:
      return "ALARM";
    case State::kOk:
      break;
  }
  return "OK";
}

// Limits for one metric, in the unit of that metric. The default is no limit.
struct Limits {
  float warn{std::numeric_limits<float>::infinity()};
  float alarm{std::numeric_limits<float>::infinity()};
  float hysteresis{2.0F};  // a state ends only this far below its limit
};

// A rectangle of the image. Columns and rows count from 0 at the top left.
struct RoiConfig {
  std::string name;
  std::size_t col{0};
  std::size_t row{0};
  std::size_t width{1};
  std::size_t height{1};
  std::string reference;  // name of the ROI to compare with; empty for none

  Limits absolute;  // °C, hottest pixel
  Limits delta;     // °C, hottest pixel above the mean of the reference
  Limits rate;      // °C/min, rise of the hottest pixel
};

// The limits of an ROI by the names used in the config file and over MQTT.
struct LimitName {
  const char* name;
  Limits RoiConfig::*metric;
  float Limits::*limit;
};
inline constexpr std::array<LimitName, 9> kLimitNames{{
    {"absolute_warn", &RoiConfig::absolute, &Limits::warn},
    {"absolute_alarm", &RoiConfig::absolute, &Limits::alarm},
    {"absolute_hysteresis", &RoiConfig::absolute, &Limits::hysteresis},
    {"delta_warn", &RoiConfig::delta, &Limits::warn},
    {"delta_alarm", &RoiConfig::delta, &Limits::alarm},
    {"delta_hysteresis", &RoiConfig::delta, &Limits::hysteresis},
    {"rate_warn", &RoiConfig::rate, &Limits::warn},
    {"rate_alarm", &RoiConfig::rate, &Limits::alarm},
    {"rate_hysteresis", &RoiConfig::rate, &Limits::hysteresis},
}};

struct DetectorConfig {
  std::vector<RoiConfig> rois;
  // A limit must be crossed for this long without a break before the state
  // changes, in both directions.
  std::chrono::milliseconds dwell{5000};
  std::chrono::milliseconds rate_window{30000};
};

}  // namespace gateway
