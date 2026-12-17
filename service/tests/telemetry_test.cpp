// Telemetry JSON, as described in docs/telemetry.md.
#include "transport/telemetry.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <string>

namespace {

using gateway::Frame;
using gateway::RoiStatus;
using gateway::State;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

std::string heatmap_of(const std::string& value) {
  std::string text = "\"heatmap\":[";
  for (int i = 0; i < 48; ++i) {
    text += (i == 0 ? "" : ",") + value;
  }
  return text + "]";
}

Frame uniform_frame(float celsius) {
  Frame frame;
  frame.celsius.fill(celsius);
  return frame;
}

TEST(Telemetry, ContainsAllKeys) {
  RoiStatus l2;
  l2.name = "L2";
  l2.max = 62.04F;
  l2.mean = 61.5F;
  l2.delta = 21.96F;
  l2.rate = -0.5F;
  l2.state = State::kAlarm;
  RoiStatus pump;
  pump.name = "pump";
  pump.max = 35.0F;
  pump.mean = 34.0F;
  pump.state = State::kWarn;
  EXPECT_EQ(gateway::build_telemetry({l2, pump}, uniform_frame(25.0F), 3.98),
            R"({"L2_max":62.0,"L2_mean":61.5,"L2_deltaT":22.0,"L2_rate":-0.5,"L2_state":"ALARM",)"
            R"("pump_max":35.0,"pump_mean":34.0,"pump_state":"WARN",)"  // others are unknown
            R"("state":"ALARM","frameRate":4.0,)" +
                heatmap_of("25.0") + "}");
}

TEST(Telemetry, OverallStateIsTheWorst) {
  const auto has = [](const std::vector<RoiStatus>& rois, const std::string& text) {
    return gateway::build_telemetry(rois, uniform_frame(25.0F), 4.0).find(text) != std::string::npos;
  };
  std::vector<RoiStatus> rois(3);
  EXPECT_TRUE(has(rois, R"(,"state":"OK")"));
  rois[1].state = State::kWarn;
  EXPECT_TRUE(has(rois, R"(,"state":"WARN")"));
  rois[0].state = State::kAlarm;
  EXPECT_TRUE(has(rois, R"(,"state":"ALARM")"));
}

TEST(Telemetry, StaysValidJsonWithoutRoisOrPixels) {
  EXPECT_EQ(gateway::build_telemetry({}, uniform_frame(kNan), 4.0),
            R"({"state":"OK","frameRate":4.0,)" + heatmap_of("null") + "}");
}

TEST(Telemetry, EscapesRoiNames) {
  RoiStatus roi;
  roi.name = "a\"b\\c\n";
  const std::string json = gateway::build_telemetry({roi}, uniform_frame(25.0F), 4.0);
  EXPECT_EQ(json.rfind(R"({"a\"b\\c\u000a_state":"OK",)", 0), 0U) << json;
}

TEST(Telemetry, TimestampIsInMillisecondsSince1970) {
  const std::chrono::system_clock::time_point time{std::chrono::milliseconds{1765969200123}};
  EXPECT_EQ(gateway::with_timestamp(R"({"state":"OK"})", time),
            R"({"ts":1765969200123,"values":{"state":"OK"}})");
}

TEST(Heatmap, EachCellIsTheHottestOfItsPixels) {
  Frame frame;
  for (std::size_t i = 0; i < gateway::kFramePixels; ++i) {
    frame.celsius[i] = static_cast<float>(i);  // the hottest is at the bottom right
  }
  frame.celsius[0] = kNan;
  const auto heatmap = gateway::make_heatmap(frame);
  ASSERT_EQ(heatmap.size(), 48U);
  for (std::size_t row = 0; row < 6; ++row) {
    for (std::size_t col = 0; col < 8; ++col) {
      EXPECT_FLOAT_EQ(heatmap[row * 8 + col], frame.at(col * 4 + 3, row * 4 + 3)) << col << "," << row;
    }
  }
}

}  // namespace
