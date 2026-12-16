#include "frames/replay_source.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace gateway {
namespace {

constexpr double kMinRateHz = 2.0;
constexpr double kMaxRateHz = 8.0;

constexpr float kBackground = 25.0F;
constexpr double kDriftPeriodS = 600.0;
constexpr double kTwoPi = 6.283185307179586;

// A piece of equipment: a rectangle of uniform temperature.
struct Object {
  std::size_t col;
  std::size_t row;
  std::size_t width;
  std::size_t height;
  float celsius;
};

enum ObjectIndex : std::uint8_t { kTerminal1, kTerminal2, kTerminal3, kBearing, kPump, kObjectCount };

using Scene = std::array<Object, kObjectCount>;

constexpr Scene kNormalScene{{
    {2, 3, 4, 4, 40.0F},    // terminal L1
    {8, 3, 4, 4, 40.0F},    // terminal L2
    {14, 3, 4, 4, 40.0F},   // terminal L3
    {22, 3, 6, 6, 45.0F},   // bearing
    {4, 14, 8, 7, 35.0F},   // pump
}};

// Linear from the normal temperature to `peak`, which is then held.
float ramp(float normal, float peak, double start_s, double end_s, double now_s) {
  const double progress = std::clamp((now_s - start_s) / (end_s - start_s), 0.0, 1.0);
  return normal + (peak - normal) * static_cast<float>(progress);
}

Scene scene_at(Scenario scenario, double now_s) {
  Scene scene = kNormalScene;
  const auto heat = [&](ObjectIndex index, float peak, double start_s, double end_s) {
    scene[index].celsius = ramp(scene[index].celsius, peak, start_s, end_s, now_s);
  };
  switch (scenario) {
    case Scenario::kCabinetTerminalHotspot:
      heat(kTerminal2, 85.0F, 10.0, 130.0);
      break;
    case Scenario::kBearingOverheat:
      heat(kBearing, 95.0F, 30.0, 1230.0);
      break;
    case Scenario::kPumpDryRun:
      heat(kPump, 80.0F, 10.0, 100.0);
      break;
    case Scenario::kNormal:
    case Scenario::kPersonWalkthrough:
      break;
  }
  return scene;
}

void draw(const Object& object, Frame& frame) {
  for (std::size_t row = object.row; row < object.row + object.height; ++row) {
    for (std::size_t col = object.col; col < object.col + object.width; ++col) {
      frame.celsius[row * kFrameWidth + col] = object.celsius;
    }
  }
}

// A warm blob with soft edges that crosses the image from left to right. It
// never hides warmer equipment.
void draw_person(double now_s, Frame& frame) {
  constexpr double kFirstStartS = 5.0;
  constexpr double kRepeatS = 60.0;
  constexpr double kCrossingS = 10.0;
  constexpr double kStartCol = -6.5;  // outside the image on both sides,
  constexpr double kEndCol = 37.5;    // and in its centre halfway
  constexpr double kCenterRow = 17.0;
  constexpr double kSigmaCols = 2.5;
  constexpr double kSigmaRows = 4.0;
  constexpr double kPeak = 34.0;

  if (now_s < kFirstStartS) {
    return;
  }
  const double walking_s = std::fmod(now_s - kFirstStartS, kRepeatS);
  if (walking_s > kCrossingS) {
    return;
  }
  const double center_col = kStartCol + (kEndCol - kStartCol) * walking_s / kCrossingS;
  for (std::size_t row = 0; row < kFrameHeight; ++row) {
    for (std::size_t col = 0; col < kFrameWidth; ++col) {
      const double dx = (static_cast<double>(col) - center_col) / kSigmaCols;
      const double dy = (static_cast<double>(row) - kCenterRow) / kSigmaRows;
      const double blob = kBackground + (kPeak - kBackground) * std::exp(-0.5 * (dx * dx + dy * dy));
      float& pixel = frame.celsius[row * kFrameWidth + col];
      pixel = std::max(pixel, static_cast<float>(blob));
    }
  }
}

}  // namespace

std::optional<Scenario> parse_scenario(std::string_view name) {
  if (name == "normal") return Scenario::kNormal;
  if (name == "cabinet_terminal_hotspot") return Scenario::kCabinetTerminalHotspot;
  if (name == "bearing_overheat") return Scenario::kBearingOverheat;
  if (name == "pump_dry_run") return Scenario::kPumpDryRun;
  if (name == "person_walkthrough") return Scenario::kPersonWalkthrough;
  return std::nullopt;
}

ReplaySource::ReplaySource(const ReplayConfig& config) : config_{config}, random_{config.seed} {
  // Written so that NaN is rejected too.
  if (!(config.rate_hz >= kMinRateHz && config.rate_hz <= kMaxRateHz)) {
    throw std::invalid_argument("frame rate must be between 2 and 8 Hz");
  }
  if (!(config.noise_sigma >= 0.0F)) {
    throw std::invalid_argument("noise must not be negative");
  }
}

bool ReplaySource::read(Frame& frame) {
  // Calculated from the sequence number, so rounding errors do not add up.
  const double now_s = static_cast<double>(next_sequence_) / config_.rate_hz;
  frame.sequence = next_sequence_++;
  frame.timestamp = std::chrono::microseconds{std::llround(now_s * 1e6)};

  frame.celsius.fill(kBackground);
  for (const Object& object : scene_at(config_.scenario, now_s)) {
    draw(object, frame);
  }
  if (config_.scenario == Scenario::kPersonWalkthrough) {
    draw_person(now_s, frame);
  }

  const float drift =
      config_.drift_amplitude * static_cast<float>(std::sin(kTwoPi * now_s / kDriftPeriodS));
  for (std::size_t i = 0; i < kFramePixels; ++i) {
    frame.celsius[i] += drift + config_.noise_sigma * noise_(random_);
  }
  return true;
}

}  // namespace gateway
