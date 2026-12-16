// Acceptance criteria of issue #2. The expected values are those documented in
// docs/scenarios.md, written out here on purpose.
#include "frames/replay_source.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

#include "frames/frame_source_factory.hpp"

namespace {

using gateway::Frame;
using gateway::FrameSource;
using gateway::FrameSourceConfig;

constexpr float kTolerance = 2.0F;  // °C, covers noise and drift

constexpr const char* kScenarios[] = {"normal", "cabinet_terminal_hotspot", "bearing_overheat",
                                      "pump_dry_run", "person_walkthrough"};

std::unique_ptr<FrameSource> make(const std::string& scenario, double rate_hz = 4.0,
                                  std::uint64_t seed = 1) {
  FrameSourceConfig config;
  config.scenario = scenario;
  config.rate_hz = rate_hz;
  config.seed = seed;
  return gateway::make_frame_source(config);
}

struct Region {
  std::size_t col;
  std::size_t row;
  std::size_t width;
  std::size_t height;
};

constexpr Region kL1{2, 3, 4, 4};
constexpr Region kL2{8, 3, 4, 4};
constexpr Region kL3{14, 3, 4, 4};
constexpr Region kBearing{22, 3, 6, 6};
constexpr Region kPump{4, 14, 8, 7};
constexpr Region kFloorLeft{0, 16, 3, 3};
constexpr Region kFloorCenter{14, 16, 4, 3};
constexpr Region kFloorRight{29, 16, 3, 3};
constexpr Region kWholeImage{0, 0, gateway::kFrameWidth, gateway::kFrameHeight};

float max_in(const Frame& frame, const Region& r) {
  float result = -std::numeric_limits<float>::infinity();
  for (std::size_t row = r.row; row < r.row + r.height; ++row) {
    for (std::size_t col = r.col; col < r.col + r.width; ++col) {
      result = std::max(result, frame.at(col, row));
    }
  }
  return result;
}

float min_in(const Frame& frame, const Region& r) {
  float result = std::numeric_limits<float>::infinity();
  for (std::size_t row = r.row; row < r.row + r.height; ++row) {
    for (std::size_t col = r.col; col < r.col + r.width; ++col) {
      result = std::min(result, frame.at(col, row));
    }
  }
  return result;
}

// Every pixel of the region has this temperature.
void expect_region(const Frame& frame, const Region& region, float celsius, const char* what) {
  const auto time = std::to_string(std::chrono::duration<double>{frame.timestamp}.count());
  EXPECT_NEAR(min_in(frame, region), celsius, kTolerance) << what << " min at " << time << " s";
  EXPECT_NEAR(max_in(frame, region), celsius, kTolerance) << what << " max at " << time << " s";
}

void expect_normal_except(const Frame& frame, const char* changed) {
  const std::string skip = changed;
  if (skip != "L1") expect_region(frame, kL1, 40.0F, "L1");
  if (skip != "L2") expect_region(frame, kL2, 40.0F, "L2");
  if (skip != "L3") expect_region(frame, kL3, 40.0F, "L3");
  if (skip != "bearing") expect_region(frame, kBearing, 45.0F, "bearing");
  if (skip != "pump") expect_region(frame, kPump, 35.0F, "pump");
}

// Reads on to the first frame at or after `seconds`.
Frame read_until(FrameSource& source, double seconds) {
  Frame frame;
  do {
    EXPECT_TRUE(source.read(frame));
  } while (std::chrono::duration<double>{frame.timestamp}.count() < seconds);
  return frame;
}

// --- Criterion 1: same seed gives identical frames ---

TEST(ReplaySource, SameSeedGivesIdenticalFrames) {
  for (const char* scenario : kScenarios) {
    const auto a = make(scenario, 4.0, 42);
    const auto b = make(scenario, 4.0, 42);
    Frame frame_a;
    Frame frame_b;
    for (int i = 0; i < 1000; ++i) {
      ASSERT_TRUE(a->read(frame_a));
      ASSERT_TRUE(b->read(frame_b));
      ASSERT_EQ(frame_a.sequence, frame_b.sequence);
      ASSERT_EQ(frame_a.timestamp, frame_b.timestamp);
      ASSERT_EQ(frame_a.celsius, frame_b.celsius) << scenario << ", frame " << i;
    }
  }
}

TEST(ReplaySource, DifferentSeedGivesDifferentFrames) {
  Frame a;
  Frame b;
  ASSERT_TRUE(make("normal", 4.0, 1)->read(a));
  ASSERT_TRUE(make("normal", 4.0, 2)->read(b));
  EXPECT_NE(a.celsius, b.celsius);
}

// --- Criterion 2: documented peak temperature and timing ---

class ScenarioTiming : public testing::TestWithParam<double> {};  // frame rate

TEST_P(ScenarioTiming, NormalStaysNormal) {
  const auto source = make("normal", GetParam());
  for (int minute = 0; minute <= 10; ++minute) {
    const Frame frame = read_until(*source, minute * 60.0);
    expect_normal_except(frame, "nothing");
    expect_region(frame, kFloorCenter, 25.0F, "floor");
    EXPECT_NEAR(max_in(frame, kWholeImage), 45.0F, kTolerance);
  }
}

TEST_P(ScenarioTiming, CabinetTerminalHotspot) {
  const auto source = make("cabinet_terminal_hotspot", GetParam());
  for (const auto& [seconds, celsius] : {std::pair{10.0, 40.0F}, {70.0, 62.5F}, {130.0, 85.0F}, {600.0, 85.0F}}) {
    const Frame frame = read_until(*source, seconds);
    expect_region(frame, kL2, celsius, "L2");
    expect_normal_except(frame, "L2");
  }
}

TEST_P(ScenarioTiming, BearingOverheat) {
  const auto source = make("bearing_overheat", GetParam());
  for (const auto& [seconds, celsius] : {std::pair{30.0, 45.0F}, {630.0, 70.0F}, {1230.0, 95.0F}, {1800.0, 95.0F}}) {
    const Frame frame = read_until(*source, seconds);
    expect_region(frame, kBearing, celsius, "bearing");
    expect_normal_except(frame, "bearing");
  }
}

TEST_P(ScenarioTiming, PumpDryRun) {
  const auto source = make("pump_dry_run", GetParam());
  for (const auto& [seconds, celsius] : {std::pair{10.0, 35.0F}, {55.0, 57.5F}, {100.0, 80.0F}, {600.0, 80.0F}}) {
    const Frame frame = read_until(*source, seconds);
    expect_region(frame, kPump, celsius, "pump");
    expect_normal_except(frame, "pump");
  }
}

TEST_P(ScenarioTiming, PersonWalksThroughOnceAMinute) {
  const auto source = make("person_walkthrough", GetParam());
  for (const double start : {0.0, 60.0, 120.0}) {
    const Frame before = read_until(*source, start + 4.0);
    expect_region(before, kFloorLeft, 25.0F, "floor left");
    expect_region(before, kFloorCenter, 25.0F, "floor center");
    expect_region(before, kFloorRight, 25.0F, "floor right");

    const Frame entering = read_until(*source, start + 7.0);
    EXPECT_GT(max_in(entering, kFloorLeft), 30.0F);
    expect_region(entering, kFloorRight, 25.0F, "floor right");

    const Frame middle = read_until(*source, start + 10.0);
    EXPECT_NEAR(max_in(middle, kFloorCenter), 34.0F, kTolerance);
    expect_region(middle, kFloorLeft, 25.0F, "floor left");
    expect_region(middle, kFloorRight, 25.0F, "floor right");
    expect_normal_except(middle, "nothing");

    const Frame leaving = read_until(*source, start + 13.0);
    expect_region(leaving, kFloorLeft, 25.0F, "floor left");
    EXPECT_GT(max_in(leaving, kFloorRight), 30.0F);

    const Frame after = read_until(*source, start + 16.0);
    expect_region(after, kFloorCenter, 25.0F, "floor center");
    expect_region(after, kFloorRight, 25.0F, "floor right");
  }
}

INSTANTIATE_TEST_SUITE_P(FrameRates, ScenarioTiming, testing::Values(2.0, 4.0, 8.0),
                         [](const auto& rate) { return std::to_string(static_cast<int>(rate.param)) + "Hz"; });

// --- Noise, drift, timestamps and configuration ---

TEST(ReplaySource, NoiseAndDriftHaveTheConfiguredSize) {
  const auto source = make("normal");
  // Background pixels of the bottom rows, at no drift (0 s) and full drift (150 s).
  for (const auto& [seconds, mean_expected] : {std::pair{0.0, 25.0}, {150.0, 25.5}, {450.0, 24.5}}) {
    double sum = 0.0;
    double sum_squares = 0.0;
    int count = 0;
    Frame frame = read_until(*source, seconds);
    for (int i = 0; i < 10; ++i) {
      for (std::size_t row = 21; row < gateway::kFrameHeight; ++row) {
        for (std::size_t col = 0; col < gateway::kFrameWidth; ++col) {
          const double value = frame.at(col, row);
          sum += value;
          sum_squares += value * value;
          ++count;
        }
      }
      ASSERT_TRUE(source->read(frame));
    }
    const double mean = sum / count;
    EXPECT_NEAR(mean, mean_expected, 0.05);
    EXPECT_NEAR(std::sqrt(sum_squares / count - mean * mean), 0.2, 0.03);
  }
}

TEST(ReplaySource, NumbersAndTimestampsFollowTheFrameRate) {
  const auto source = make("normal", 3.0);
  EXPECT_DOUBLE_EQ(source->rate_hz(), 3.0);
  Frame frame;
  for (std::uint64_t i = 0; i <= 3000; ++i) {
    ASSERT_TRUE(source->read(frame));
    ASSERT_EQ(frame.sequence, i);
  }
  EXPECT_EQ(frame.timestamp, std::chrono::seconds{1000});  // no accumulated rounding error
}

TEST(FrameSourceFactory, RejectsInvalidSettings) {
  FrameSourceConfig unknown_type;
  unknown_type.type = "no_such_source";
  EXPECT_THROW(gateway::make_frame_source(unknown_type), std::invalid_argument);
  EXPECT_THROW(make("no_such_scenario"), std::invalid_argument);
  for (const double rate : {-4.0, 0.0, 1.9, 8.1, std::nan("")}) {
    EXPECT_THROW(make("normal", rate), std::invalid_argument) << rate;
  }
  gateway::ReplayConfig negative_noise;
  negative_noise.noise_sigma = -0.1F;
  EXPECT_THROW(gateway::ReplaySource{negative_noise}, std::invalid_argument);
}

}  // namespace
