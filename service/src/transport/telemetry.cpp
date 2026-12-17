#include "transport/telemetry.hpp"

#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>

namespace gateway {
namespace {

constexpr std::size_t kCellWidth = kFrameWidth / kHeatmapWidth;
constexpr std::size_t kCellHeight = kFrameHeight / kHeatmapHeight;
static_assert(kCellWidth * kHeatmapWidth == kFrameWidth);
static_assert(kCellHeight * kHeatmapHeight == kFrameHeight);

// One decimal. Unlike printf, independent of the locale. JSON has no NaN.
void append_number(std::string& json, float value) {
  std::array<char, 64> text{};
  const auto result = std::to_chars(text.data(), text.data() + text.size(), value,
                                    std::chars_format::fixed, 1);
  if (std::isfinite(value) && result.ec == std::errc{}) {
    json.append(text.data(), result.ptr);
  } else {
    json += "null";
  }
}

void append_key(std::string& json, std::string_view roi, std::string_view metric) {
  constexpr std::string_view kHex = "0123456789abcdef";
  json += json.size() > 1 ? ",\"" : "\"";
  for (const char c : roi) {
    const auto code = static_cast<unsigned char>(c);
    if (code < 0x20) {
      json += "\\u00";
      json += kHex[code / 16U];
      json += kHex[code % 16U];
    } else {
      if (c == '"' || c == '\\') {
        json += '\\';
      }
      json += c;
    }
  }
  json += metric;
  json += "\":";
}

// Leaves out values that are not known, e.g. delta T without a reference.
void append_known(std::string& json, std::string_view roi, std::string_view metric, float value) {
  if (std::isfinite(value)) {
    append_key(json, roi, metric);
    append_number(json, value);
  }
}

void append_state(std::string& json, std::string_view roi, std::string_view metric, State state) {
  append_key(json, roi, metric);
  json += '"';
  json += to_string(state);
  json += '"';
}

}  // namespace

Heatmap make_heatmap(const Frame& frame) {
  Heatmap heatmap{};
  heatmap.fill(std::numeric_limits<float>::quiet_NaN());
  for (std::size_t row = 0; row < kFrameHeight; ++row) {
    for (std::size_t col = 0; col < kFrameWidth; ++col) {
      float& cell = heatmap[row / kCellHeight * kHeatmapWidth + col / kCellWidth];
      const float value = frame.at(col, row);
      if (std::isfinite(value) && !(value <= cell)) {
        cell = value;
      }
    }
  }
  return heatmap;
}

std::string build_telemetry(const std::vector<RoiStatus>& rois, const Frame& frame,
                            double frame_rate_hz) {
  std::string json = "{";
  for (const RoiStatus& roi : rois) {
    append_known(json, roi.name, "_max", roi.max);
    append_known(json, roi.name, "_mean", roi.mean);
    append_known(json, roi.name, "_deltaT", roi.delta);
    append_known(json, roi.name, "_rate", roi.rate);
    append_state(json, roi.name, "_state", roi.state);
  }
  // No underscore in these keys, so no ROI name can collide with them.
  append_state(json, "", "state", overall_state(rois));
  append_known(json, "", "frameRate", static_cast<float>(frame_rate_hz));
  append_key(json, "", "heatmap");
  char separator = '[';
  for (const float cell : make_heatmap(frame)) {
    json += separator;
    append_number(json, cell);
    separator = ',';
  }
  json += "]}";
  return json;
}

std::string with_timestamp(const std::string& values, std::chrono::system_clock::time_point time) {
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
  return "{\"ts\":" + std::to_string(ms) + ",\"values\":" + values + "}";
}

}  // namespace gateway
