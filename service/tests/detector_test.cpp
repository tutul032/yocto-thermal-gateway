// Detector rules on hand-made frames without noise, one frame per second.
#include "detect/detector.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

using gateway::Detector;
using gateway::DetectorConfig;
using gateway::Frame;
using gateway::RoiConfig;
using gateway::RoiStatus;
using gateway::State;
using std::chrono::seconds;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

RoiConfig make_roi(const std::string& name, std::size_t col) {
  RoiConfig roi;
  roi.name = name;
  roi.col = col;
  roi.width = 4;
  roi.height = 4;
  return roi;
}

// "a" on the left with WARN at 60 °C and ALARM at 70 °C, "b" next to it.
DetectorConfig make_config() {
  DetectorConfig config;
  config.rois = {make_roi("a", 0), make_roi("b", 4)};
  config.rois[0].absolute.warn = 60.0F;
  config.rois[0].absolute.alarm = 70.0F;
  config.rois[0].absolute.hysteresis = 2.0F;
  config.dwell = seconds{3};
  config.rate_window = seconds{10};
  return config;
}

// Feeds frames where ROI "a" and the rest of the image have one temperature each.
class Feeder {
 public:
  explicit Feeder(Detector& detector) : detector_{detector} {}

  const RoiStatus& feed(float a, float rest = 25.0F) {
    Frame frame;
    frame.timestamp = seconds{next_second_++};
    frame.celsius.fill(rest);
    for (std::size_t row = 0; row < 4; ++row) {
      for (std::size_t col = 0; col < 4; ++col) {
        frame.celsius[row * gateway::kFrameWidth + col] = a;
      }
    }
    return detector_.process(frame)[0];
  }

  State feed_times(int count, float a, float rest = 25.0F) {
    for (int i = 0; i < count; ++i) {
      feed(a, rest);
    }
    return detector_.latest()[0].state;
  }

  void skip_seconds(int count) { next_second_ += count; }
  void restart_clock() { next_second_ = 0; }

 private:
  Detector& detector_;
  int next_second_{0};
};

TEST(Detector, MeasuresExactlyThePixelsOfTheRoi) {
  DetectorConfig config;
  config.rois = {make_roi("corner", 28), make_roi("ref", 0)};
  config.rois[0].row = 20;
  config.rois[0].reference = "ref";  // defined after the ROI that uses it
  Detector detector{config, 4.0};

  Frame frame;
  frame.celsius.fill(1000.0F);
  for (std::size_t row = 0; row < gateway::kFrameHeight; ++row) {
    for (std::size_t col = 0; col < gateway::kFrameWidth; ++col) {
      float& pixel = frame.celsius[row * gateway::kFrameWidth + col];
      if (row >= 20 && col >= 28) pixel = 30.0F;
      if (row < 4 && col < 4) pixel = 22.0F;
    }
  }
  frame.celsius[20 * gateway::kFrameWidth + 28] = 46.0F;  // first pixel
  frame.celsius[23 * gateway::kFrameWidth + 31] = 14.0F;  // last pixel
  frame.celsius[0] = 38.0F;                               // reference: mean 23, max 38

  const auto& status = detector.process(frame);
  ASSERT_EQ(status.size(), 2U);
  EXPECT_EQ(status[0].name, "corner");
  EXPECT_FLOAT_EQ(status[0].min, 14.0F);
  EXPECT_FLOAT_EQ(status[0].max, 46.0F);
  EXPECT_FLOAT_EQ(status[0].mean, 30.0F);
  EXPECT_FLOAT_EQ(status[0].delta, 23.0F);
  EXPECT_TRUE(std::isnan(status[1].delta));
}

TEST(Detector, RaisesAfterTheDwellTimeOnly) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  EXPECT_EQ(feeder.feed_times(3, 60.0F), State::kOk);  // 2 s at the limit
  EXPECT_EQ(feeder.feed(60.0F).state, State::kWarn);   // 3 s
  EXPECT_EQ(feeder.feed_times(3, 75.0F), State::kWarn);
  EXPECT_EQ(feeder.feed(75.0F).state, State::kAlarm);
}

TEST(Detector, InterruptionRestartsTheDwellTime) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  for (int i = 0; i < 20; ++i) {
    EXPECT_EQ(feeder.feed_times(3, 75.0F), State::kOk);
    EXPECT_EQ(feeder.feed(50.0F).state, State::kOk);
  }
}

TEST(Detector, ClearsOnlyBelowTheHysteresisAndAfterTheDwellTime) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(4, 75.0F), State::kAlarm);
  EXPECT_EQ(feeder.feed_times(20, 68.0F), State::kAlarm);  // not below 70 - 2
  EXPECT_EQ(feeder.feed_times(3, 67.0F), State::kAlarm);
  EXPECT_EQ(feeder.feed(67.0F).state, State::kWarn);
  EXPECT_EQ(feeder.feed_times(20, 58.0F), State::kWarn);  // not below 60 - 2
  EXPECT_EQ(feeder.feed_times(3, 57.0F), State::kWarn);
  EXPECT_EQ(feeder.feed(57.0F).state, State::kOk);
}

TEST(Detector, RateIsTheSlopePerMinuteOnceTheWindowIsFull) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  for (int second = 0; second <= 8; ++second) {
    EXPECT_TRUE(std::isnan(feeder.feed(30.0F + 0.5F * static_cast<float>(second)).rate)) << second;
  }
  for (int second = 9; second <= 40; ++second) {  // from 90 % of the window
    EXPECT_NEAR(feeder.feed(30.0F + 0.5F * static_cast<float>(second)).rate, 30.0F, 0.01F) << second;
  }
  feeder.feed_times(11, 50.0F);
  EXPECT_NEAR(detector.latest()[0].rate, 0.0F, 0.01F);  // the ramp has left the window
}

TEST(Detector, RateUsesNoSamplesFromBeforeAnOutage) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  feeder.feed_times(20, 30.0F);
  feeder.skip_seconds(100);
  for (int second = 0; second <= 8; ++second) {
    EXPECT_TRUE(std::isnan(feeder.feed(50.0F).rate)) << second;
  }
  EXPECT_NEAR(feeder.feed(50.0F).rate, 0.0F, 0.01F);
}

TEST(Detector, BrokenPixelsAreIgnoredAndABlindRoiKeepsItsState) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(4, 75.0F), State::kAlarm);
  const RoiStatus& blind = feeder.feed(kNan);
  EXPECT_TRUE(std::isnan(blind.min) && std::isnan(blind.mean) && std::isnan(blind.max));
  EXPECT_TRUE(std::isnan(blind.rate));
  EXPECT_EQ(feeder.feed_times(20, kNan), State::kAlarm);
  EXPECT_EQ(feeder.feed_times(4, 30.0F), State::kOk);

  Frame frame;
  frame.timestamp = seconds{1000};
  frame.celsius.fill(30.0F);
  frame.celsius[0] = kNan;
  const RoiStatus& status = detector.process(frame)[0];
  EXPECT_FLOAT_EQ(status.mean, 30.0F);
  EXPECT_FLOAT_EQ(status.max, 30.0F);
}

TEST(Detector, KeepsWorkingWhenTheSourceRestarts) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  feeder.feed_times(100, 30.0F);
  feeder.feed_times(2, 75.0F);
  feeder.restart_clock();
  EXPECT_EQ(feeder.feed_times(3, 75.0F), State::kOk);  // the dwell time starts again
  EXPECT_TRUE(std::isnan(detector.latest()[0].rate));
  EXPECT_EQ(feeder.feed(75.0F).state, State::kAlarm);
  feeder.feed_times(10, 75.0F);
  EXPECT_NEAR(detector.latest()[0].rate, 0.0F, 0.01F);
}

// --- Changes at runtime ---

TEST(DetectorConfigure, NewLimitsApplyAndKeepTheState) {
  DetectorConfig config = make_config();
  Detector detector{config, 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(20, 65.0F), State::kWarn);

  config.rois[0].absolute.alarm = 64.0F;
  detector.configure(config);
  EXPECT_EQ(detector.latest()[0].state, State::kWarn);
  EXPECT_NEAR(feeder.feed(65.0F).rate, 0.0F, 0.01F);  // the history is kept too
  EXPECT_EQ(feeder.feed_times(3, 65.0F), State::kAlarm);

  config.rois[0].absolute = {};
  detector.configure(config);
  EXPECT_EQ(feeder.feed_times(4, 65.0F), State::kOk);
}

TEST(DetectorConfigure, MovedRoiStartsAgain) {
  DetectorConfig config = make_config();
  Detector detector{config, 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(4, 75.0F), State::kAlarm);
  config.rois[0].col = 8;
  detector.configure(config);
  EXPECT_EQ(detector.latest()[0].state, State::kOk);
  EXPECT_FLOAT_EQ(feeder.feed(75.0F, 31.0F).max, 31.0F);
}

TEST(DetectorConfigure, RoisCanBeAddedRemovedAndReordered) {
  DetectorConfig config = make_config();
  Detector detector{config, 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(4, 75.0F), State::kAlarm);
  config.rois = {make_roi("new", 20), config.rois[0]};
  detector.configure(config);
  feeder.feed(75.0F);
  ASSERT_EQ(detector.latest().size(), 2U);
  EXPECT_EQ(detector.latest()[0].name, "new");
  EXPECT_EQ(detector.latest()[0].state, State::kOk);
  EXPECT_EQ(detector.latest()[1].name, "a");
  EXPECT_EQ(detector.latest()[1].state, State::kAlarm);
}

TEST(DetectorConfigure, RemovingTheReferenceEndsADeltaAlarm) {
  DetectorConfig config = make_config();
  config.rois[0].absolute = {};
  config.rois[0].reference = "b";
  config.rois[0].delta.alarm = 20.0F;  // an alarm limit without a warn limit
  Detector detector{config, 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(4, 50.0F), State::kAlarm);
  config.rois[0].reference.clear();
  config.rois[0].delta = {};
  detector.configure(config);
  EXPECT_EQ(detector.latest()[0].state, State::kOk);
  EXPECT_EQ(feeder.feed(50.0F).state, State::kOk);
}

TEST(DetectorConfigure, InvalidSettingsAreRejectedAndChangeNothing) {
  Detector detector{make_config(), 1.0};
  Feeder feeder{detector};
  ASSERT_EQ(feeder.feed_times(4, 75.0F), State::kAlarm);

  const std::pair<const char*, std::function<void(DetectorConfig&)>> cases[] = {
      {"no name", [](auto& c) { c.rois[0].name.clear(); }},
      {"name used twice", [](auto& c) { c.rois[1].name = "a"; }},
      {"empty", [](auto& c) { c.rois[0].width = 0; }},
      {"too far right", [](auto& c) { c.rois[0].col = 29; }},
      {"too far down", [](auto& c) { c.rois[0].row = 21; }},
      {"overflow", [](auto& c) { c.rois[0].col = std::numeric_limits<std::size_t>::max() - 2; }},
      {"unknown reference", [](auto& c) { c.rois[0].reference = "nobody"; }},
      {"own reference", [](auto& c) { c.rois[0].reference = "a"; }},
      {"delta without reference", [](auto& c) { c.rois[0].delta.alarm = 20.0F; }},
      {"warn above alarm", [](auto& c) { c.rois[0].absolute.warn = 71.0F; }},
      {"NaN limit", [](auto& c) { c.rois[0].rate.alarm = kNan; }},
      {"negative hysteresis", [](auto& c) { c.rois[0].absolute.hysteresis = -1.0F; }},
      {"NaN hysteresis", [](auto& c) { c.rois[0].absolute.hysteresis = kNan; }},
      {"negative dwell", [](auto& c) { c.dwell = seconds{-1}; }},
      {"no rate window", [](auto& c) { c.rate_window = seconds{0}; }},
      {"huge rate window", [](auto& c) { c.rate_window = std::chrono::hours{1}; }},
  };
  for (const auto& [what, break_it] : cases) {
    DetectorConfig config = make_config();
    break_it(config);
    EXPECT_THROW(detector.configure(config), std::invalid_argument) << what;
  }
  EXPECT_EQ(detector.config().rois[0].name, "a");
  EXPECT_EQ(feeder.feed(75.0F).state, State::kAlarm);

  for (const double rate : {0.0, -1.0, std::nan("")}) {
    EXPECT_THROW((Detector{make_config(), rate}), std::invalid_argument) << rate;
  }
}

}  // namespace
