#pragma once

#include <array>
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

}  // namespace gateway
