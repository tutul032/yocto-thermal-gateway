#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "frames/frame_source.hpp"

namespace gateway {

struct FrameSourceConfig {
  std::string type{"replay"};
  double rate_hz{4.0};  // 2 to 8

  // Used by "replay" only.
  std::string scenario{"normal"};  // names: docs/scenarios.md
  std::uint64_t seed{1};
};

// Throws std::invalid_argument if a setting is not valid.
std::unique_ptr<FrameSource> make_frame_source(const FrameSourceConfig& config);

}  // namespace gateway
