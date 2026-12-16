#include "app/controller.hpp"

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>
#include <string>

namespace {

using gateway::Controller;
using gateway::Frame;
using gateway::GatewayConfig;
using gateway::LedColor;
using Json = nlohmann::json;

// L1 and the bearing of docs/scenarios.md, 40 °C and 45 °C.
GatewayConfig make_config() {
  GatewayConfig config;
  config.detector.dwell = std::chrono::milliseconds{0};
  config.detector.rois.resize(2);
  auto& l1 = config.detector.rois[0];
  l1.name = "L1";
  l1.col = 2;
  l1.row = 3;
  l1.width = 4;
  l1.height = 4;
  l1.reference = "bearing";
  l1.absolute.warn = 70.5F;
  l1.absolute.alarm = 80.0F;
  auto& bearing = config.detector.rois[1];
  bearing.name = "bearing";
  bearing.col = 22;
  bearing.row = 3;
  bearing.width = 6;
  bearing.height = 6;
  return config;
}

class ControllerTest : public testing::Test {
 protected:
  void step() {
    ASSERT_TRUE(controller_.read(frame_));
    controller_.process(frame_);
  }
  Json call(const std::string& method, const Json& params) {
    return Json::parse(controller_.handle_rpc(Json{{"method", method}, {"params", params}}.dump()));
  }
  Json attributes() { return Json::parse(controller_.attributes()); }

  Controller controller_{make_config()};
  Frame frame_;
  const Json ok_ = {{"ok", true}};
};

TEST_F(ControllerTest, AttributesDescribeTheConfig) {
  step();
  EXPECT_EQ(attributes(), Json::parse(R"({
    "led": "green", "led_mode": "auto", "scenario": "normal",
    "rois": {
      "L1": {"col": 2, "row": 3, "width": 4, "height": 4, "reference": "bearing"},
      "bearing": {"col": 22, "row": 3, "width": 6, "height": 6}},
    "thresholds": {
      "L1": {"absolute_warn": 70.5, "absolute_alarm": 80.0, "absolute_hysteresis": 2.0},
      "bearing": {}}})"));
}

TEST_F(ControllerTest, SetRoiMovesTheMonitoredArea) {
  step();
  EXPECT_NEAR(controller_.latest()[0].max, 40.0F, 2.0F);
  EXPECT_EQ(call("setRoi", {{"roi", "L1"}, {"col", 23}, {"row", 4}}), ok_);
  step();
  EXPECT_NEAR(controller_.latest()[0].max, 45.0F, 2.0F);
  EXPECT_NEAR(controller_.latest()[0].min, 45.0F, 2.0F);
  EXPECT_EQ(attributes()["rois"]["L1"],
            Json::parse(R"({"col":23,"row":4,"width":4,"height":4,"reference":"bearing"})"));
  EXPECT_EQ(call("setRoi", {{"roi", "L1"}, {"reference", ""}}), ok_);
  EXPECT_FALSE(attributes()["rois"]["L1"].contains("reference"));
}

TEST_F(ControllerTest, LedFollowsTheStateUnlessOverridden) {
  step();
  EXPECT_EQ(controller_.led(), LedColor::kGreen);
  EXPECT_EQ(call("setThresholds", {{"roi", "L1"}, {"absolute_warn", 30}}), ok_);
  step();
  EXPECT_EQ(controller_.led(), LedColor::kYellow);
  EXPECT_EQ(call("setThresholds", {{"roi", "L1"}, {"absolute_alarm", 35}}), ok_);
  step();
  EXPECT_EQ(controller_.led(), LedColor::kRed);

  EXPECT_EQ(call("setLed", {{"color", "green"}}), ok_);
  step();
  EXPECT_EQ(attributes()["led"], "green");
  EXPECT_EQ(attributes()["led_mode"], "green");
  EXPECT_EQ(call("setLed", {{"color", "auto"}}), ok_);
  EXPECT_EQ(attributes()["led"], "red");
  EXPECT_EQ(attributes()["led_mode"], "auto");
}

TEST_F(ControllerTest, AttributesChangeWithTheLedAndWithEachCommand) {
  step();
  controller_.mark_attributes_published();
  step();
  EXPECT_FALSE(controller_.attributes_changed());
  EXPECT_EQ(call("getStatus", {})["ok"], true);
  EXPECT_EQ(call("setLed", {{"color", "blue"}})["ok"], false);
  EXPECT_FALSE(controller_.attributes_changed());
  EXPECT_EQ(call("setThresholds", {{"roi", "L1"}, {"absolute_warn", 30}}), ok_);
  EXPECT_TRUE(controller_.attributes_changed());
  controller_.mark_attributes_published();
  step();  // WARN, so the light changes without a command
  EXPECT_TRUE(controller_.attributes_changed());
}

TEST_F(ControllerTest, SetScenarioStartsItFromTheBeginning) {
  for (int i = 0; i < 100; ++i) {
    step();
  }
  EXPECT_EQ(call("setScenario", {{"scenario", "cabinet_terminal_hotspot"}}), ok_);
  EXPECT_EQ(attributes()["scenario"], "cabinet_terminal_hotspot");
  step();
  EXPECT_EQ(frame_.timestamp.count(), 0);
}

TEST_F(ControllerTest, GetStatus) {
  step();
  EXPECT_EQ(call("getStatus", {}), Json::parse(R"({
    "ok": true, "state": "OK", "led": "green", "led_mode": "auto", "scenario": "normal",
    "roi_states": {"L1": "OK", "bearing": "OK"}})"));
}

TEST_F(ControllerTest, InvalidRequestsGetAnErrorAndChangeNothing) {
  step();
  const Json before = attributes();
  const auto error = [&](const std::string& method, const Json& params) {
    const Json reply = call(method, params);
    EXPECT_EQ(reply["ok"], false);
    return reply["error"].get<std::string>();
  };
  EXPECT_EQ(error("reboot", {}), "unknown method: reboot");
  EXPECT_EQ(error("setRoi", {{"roi", "L9"}, {"col", 1}}), "unknown ROI: L9");
  EXPECT_EQ(error("setRoi", {{"roi", "L1"}, {"col", 30}}),
            "ROI L1: rectangle is empty or outside the image");
  EXPECT_EQ(error("setRoi", {{"roi", "L1"}, {"reference", "L9"}}),
            "ROI L1: reference must be another ROI");
  EXPECT_EQ(error("setThresholds", {{"roi", "L9"}, {"absolute_warn", 1}}), "unknown ROI: L9");
  EXPECT_EQ(error("setThresholds", {{"roi", "L1"}, {"absolute_warn", 90}}),
            "ROI L1, absolute: warn limit is above the alarm limit");
  EXPECT_EQ(error("setThresholds", {{"roi", "bearing"}, {"delta_warn", 1}}),
            "ROI bearing: delta limit without a reference");
  EXPECT_EQ(error("setScenario", {{"scenario", "fire"}}), "unknown scenario: fire");
  EXPECT_FALSE(Json::parse(controller_.handle_rpc("\xff{"))["ok"].get<bool>());
  EXPECT_EQ(attributes(), before);
  step();
  EXPECT_GT(frame_.timestamp.count(), 0);
}

}  // namespace
