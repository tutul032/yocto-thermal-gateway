#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

#include "detect/detector.hpp"
#include "frames/frame.hpp"

namespace gateway {

inline constexpr const char* kTelemetryTopic = "v1/devices/me/telemetry";

inline constexpr std::size_t kHeatmapWidth = 8;
inline constexpr std::size_t kHeatmapHeight = 6;
using Heatmap = std::array<float, kHeatmapWidth * kHeatmapHeight>;

// The hottest pixel of each cell, row by row. Not the mean, which would hide
// small hotspots. NaN if a cell has no valid pixel.
Heatmap make_heatmap(const Frame& frame);

// One JSON object in the format of ThingsBoard. Keys: docs/telemetry.md
std::string build_telemetry(const std::vector<RoiStatus>& rois, const Frame& frame,
                            double frame_rate_hz);

// {"ts":<ms since 1970>,"values":<values>}: with the time of the measurement,
// ThingsBoard files values that arrive late, e.g. from the queue of the
// bridge on the gateway, under the right time.
std::string with_timestamp(const std::string& values, std::chrono::system_clock::time_point time);

}  // namespace gateway
