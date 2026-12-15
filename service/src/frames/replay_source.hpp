#pragma once

#include <cstdint>
#include <optional>
#include <random>
#include <string_view>

#include "frames/frame_source.hpp"

namespace gateway {

// Scene, temperatures and timing: docs/scenarios.md
enum class Scenario : std::uint8_t {
  kNormal,
  kCabinetTerminalHotspot,
  kBearingOverheat,
  kPumpDryRun,
  kPersonWalkthrough,
};

// Accepts the names used in the config, e.g. "pump_dry_run".
std::optional<Scenario> parse_scenario(std::string_view name);

struct ReplayConfig {
  Scenario scenario{Scenario::kNormal};
  double rate_hz{4.0};
  std::uint64_t seed{1};
  float noise_sigma{0.2F};      // °C, per pixel; 0 switches the noise off
  float drift_amplitude{0.5F};  // °C, whole image; 0 switches the drift off
};

// Synthetic frames. The same config always gives the same frames.
class ReplaySource final : public FrameSource {
 public:
  // Throws std::invalid_argument if a setting is out of range.
  explicit ReplaySource(const ReplayConfig& config);

  [[nodiscard]] bool read(Frame& frame) override;
  [[nodiscard]] double rate_hz() const override { return config_.rate_hz; }

 private:
  ReplayConfig config_;
  std::uint64_t next_sequence_{0};
  std::mt19937_64 random_;
  std::normal_distribution<float> noise_{0.0F, 1.0F};
};

}  // namespace gateway
