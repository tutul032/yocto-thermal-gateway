#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "frames/frame_source.hpp"

namespace gateway {

struct FrameSourceConfig {
  std::string type{"replay"};
  double rate_hz{4.0};  // replay: 2 to 8, mlx90640: 1, 2, 4 or 8

  // Used by "replay" only.
  std::string scenario{"normal"};  // names: docs/scenarios.md
  std::uint64_t seed{1};

  // Used by "mlx90640" only.
  std::string i2c_device{"/dev/i2c-1"};
  std::uint8_t i2c_address{0x33};  // the factory setting of the sensor
  double emissivity{0.95};
};

// Throws std::invalid_argument if a setting is not valid.
std::unique_ptr<FrameSource> make_frame_source(const FrameSourceConfig& config);

}  // namespace gateway
