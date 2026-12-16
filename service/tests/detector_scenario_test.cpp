// Acceptance criteria of issue #3, on the simulated scenarios of
// docs/scenarios.md. The ROIs and limits are the example in docs/detection.md.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>

#include "detect/detector.hpp"
#include "frames/frame_source_factory.hpp"

namespace {

using gateway::Detector;
using gateway::DetectorConfig;
using gateway::Frame;
using gateway::FrameSourceConfig;
using gateway::Limits;
using gateway::RoiConfig;
using gateway::RoiStatus;
using gateway::State;

RoiConfig make_roi(const std::string& name, std::size_t col, std::size_t row, std::size_t width,
                   std::size_t height, const Limits& absolute) {
  RoiConfig roi;
  roi.name = name;
  roi.col = col;
  roi.row = row;
  roi.width = width;
  roi.height = height;
  roi.absolute = absolute;
  return roi;
}

// One config for all scenarios.
DetectorConfig plant_config() {
  DetectorConfig config;
  for (const auto& [name, col, reference] :
       {std::tuple{"L1", 2U, "L3"}, {"L2", 8U, "L1"}, {"L3", 14U, "L1"}}) {
    RoiConfig terminal = make_roi(name, col, 3, 4, 4, {70.0F, 80.0F, 2.0F});
    terminal.reference = reference;
    terminal.delta = {10.0F, 20.0F, 2.0F};
    config.rois.push_back(terminal);
  }
  config.rois.push_back(make_roi("bearing", 22, 3, 6, 6, {70.0F, 85.0F, 2.0F}));
  config.rois.push_back(make_roi("pump", 4, 14, 8, 7, {60.0F, 70.0F, 2.0F}));
  config.rois.back().rate = {8.0F, 15.0F, 2.0F};
  config.rois.push_back(make_roi("floor", 14, 15, 4, 4, {29.0F, 32.0F, 1.0F}));
  return config;
}

// What happened to one ROI during a run. Times are in seconds, -1 for never.
struct Record {
  State worst{State::kOk};
  int changes{0};
  double warn_at{-1.0};
  double alarm_at{-1.0};
  RoiStatus at_alarm;  // when ALARM was reached first
  float max{0.0F};     // highest temperature
  RoiStatus last;
};

std::map<std::string, Record> run(const std::string& scenario, const DetectorConfig& config,
                                  double duration_s, double rate_hz = 4.0, std::uint64_t seed = 1) {
  FrameSourceConfig source_config;
  source_config.scenario = scenario;
  source_config.rate_hz = rate_hz;
  source_config.seed = seed;
  const auto source = gateway::make_frame_source(source_config);
  Detector detector{config, source->rate_hz()};

  std::map<std::string, Record> records;
  Frame frame;
  double now_s = 0.0;
  while (now_s < duration_s) {
    if (!source->read(frame)) {
      ADD_FAILURE() << "no frame";
      break;
    }
    now_s = std::chrono::duration<double>{frame.timestamp}.count();
    for (const RoiStatus& status : detector.process(frame)) {
      Record& record = records[status.name];
      if (status.state != record.last.state) {
        ++record.changes;
      }
      if (status.state >= State::kWarn && record.warn_at < 0.0) {
        record.warn_at = now_s;
      }
      if (status.state == State::kAlarm && record.alarm_at < 0.0) {
        record.alarm_at = now_s;
        record.at_alarm = status;
      }
      record.worst = std::max(record.worst, status.state);
      record.max = std::max(record.max, status.max);
      record.last = status;
    }
  }
  return records;
}

void expect_others_ok(const std::map<std::string, Record>& records, const std::string& except) {
  for (const auto& [name, record] : records) {
    if (name != except) {
      EXPECT_EQ(record.worst, State::kOk) << name;
    }
  }
}

class DetectScenario : public testing::TestWithParam<double> {};  // frame rate

// --- Criterion 1: terminal hotspot alarms on delta T, normal stays OK ---

TEST_P(DetectScenario, CabinetTerminalHotspotAlarmsOnDeltaT) {
  const auto records = run("cabinet_terminal_hotspot", plant_config(), 600.0, GetParam());
  const Record& l2 = records.at("L2");
  ASSERT_EQ(l2.worst, State::kAlarm);
  EXPECT_EQ(l2.at_alarm.delta_state, State::kAlarm);
  EXPECT_EQ(l2.at_alarm.absolute_state, State::kOk);
  EXPECT_LT(l2.at_alarm.max, 70.0F);  // below even the absolute warn limit
  // 20 °C above L1 is reached 63 s after the start, then the dwell time of 5 s.
  EXPECT_NEAR(l2.alarm_at, 68.0, 3.0);
  EXPECT_EQ(l2.last.state, State::kAlarm);
  EXPECT_EQ(l2.changes, 2);  // OK, WARN, ALARM
  expect_others_ok(records, "L2");
}

TEST_P(DetectScenario, NormalStaysOkForTenMinutes) {
  for (const std::uint64_t seed : {1U, 2U, 3U}) {
    const auto records = run("normal", plant_config(), 600.0, GetParam(), seed);
    ASSERT_EQ(records.size(), 6U);
    expect_others_ok(records, "");
  }
}

// --- Criterion 2: pump triggers on rate of rise before the absolute limit ---

TEST_P(DetectScenario, PumpDryRunAlarmsOnRateOfRiseFirst) {
  const auto records = run("pump_dry_run", plant_config(), 600.0, GetParam());
  const Record& pump = records.at("pump");
  ASSERT_EQ(pump.worst, State::kAlarm);
  EXPECT_EQ(pump.at_alarm.rate_state, State::kAlarm);
  EXPECT_EQ(pump.at_alarm.absolute_state, State::kOk);
  EXPECT_LT(pump.at_alarm.max, 60.0F);  // below even the absolute warn limit
  // The ramp starts at 10 s, before the rate window has filled for the first time
  // (27 s). The rate is then already above both limits, so after the dwell time
  // of 5 s the state goes directly to ALARM.
  EXPECT_NEAR(pump.alarm_at, 32.0, 1.0);
  EXPECT_EQ(pump.changes, 1);

  // How much earlier than with the absolute limit alone?
  DetectorConfig absolute_only = plant_config();
  for (RoiConfig& roi : absolute_only.rois) {
    roi.rate = {};
  }
  const auto control = run("pump_dry_run", absolute_only, 600.0, GetParam());
  ASSERT_EQ(control.at("pump").worst, State::kAlarm);
  EXPECT_LT(pump.alarm_at + 30.0, control.at("pump").alarm_at);

  // The rate is back to 0 at the end; the absolute limit keeps the alarm.
  EXPECT_EQ(pump.last.rate_state, State::kOk);
  EXPECT_EQ(pump.last.absolute_state, State::kAlarm);
  expect_others_ok(records, "pump");
}

// --- Criterion 3: no alarm from a passing person, no flapping ---

TEST_P(DetectScenario, PersonWalkthroughDoesNotAlarm) {
  const auto records = run("person_walkthrough", plant_config(), 600.0, GetParam());
  EXPECT_GT(records.at("floor").max, 32.0F);  // above the alarm limit for a moment
  expect_others_ok(records, "");

  // It is the dwell time that prevents the alarm.
  DetectorConfig no_dwell = plant_config();
  no_dwell.dwell = std::chrono::milliseconds{0};
  const auto control = run("person_walkthrough", no_dwell, 600.0, GetParam());
  EXPECT_EQ(control.at("floor").worst, State::kAlarm);
}

// The warn limit of the bearing lies within its noise and drift, 45 °C.
TEST_P(DetectScenario, NoFlappingAroundAThreshold) {
  const auto changes = [&](float hysteresis, std::chrono::milliseconds dwell) {
    DetectorConfig config = plant_config();
    config.dwell = dwell;
    for (RoiConfig& roi : config.rois) {
      if (roi.name == "bearing") {
        roi.absolute = {45.4F, 85.0F, hysteresis};
      }
    }
    return run("person_walkthrough", config, 1800.0, GetParam()).at("bearing").changes;
  };
  using std::chrono::milliseconds;
  EXPECT_EQ(changes(2.0F, milliseconds{5000}), 1);  // to WARN, and stays there
  EXPECT_EQ(changes(2.0F, milliseconds{0}), 1);     // the hysteresis alone is enough
  EXPECT_GT(changes(0.0F, milliseconds{0}), 20);    // without both it flaps
}

// --- Not a criterion: the slow scenario goes through both levels ---

TEST_P(DetectScenario, BearingOverheatWarnsLongBeforeTheAlarm) {
  const auto records = run("bearing_overheat", plant_config(), 1800.0, GetParam());
  const Record& bearing = records.at("bearing");
  // 2.5 °C/min from 45 °C at 30 s: 70 °C at 630 s, 85 °C at 990 s. Drift of
  // 0.5 °C moves that by 12 s, noise by a few more; the dwell time is 5 s.
  EXPECT_NEAR(bearing.warn_at, 630.0, 25.0);
  EXPECT_NEAR(bearing.alarm_at, 990.0, 25.0);
  EXPECT_EQ(bearing.changes, 2);
  expect_others_ok(records, "bearing");
}

INSTANTIATE_TEST_SUITE_P(FrameRates, DetectScenario, testing::Values(2.0, 4.0, 8.0),
                         [](const auto& rate) { return std::to_string(static_cast<int>(rate.param)) + "Hz"; });

}  // namespace
