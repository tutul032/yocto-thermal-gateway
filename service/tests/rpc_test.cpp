// The parser for RPC requests from ThingsBoard. Methods: docs/rpc.md
#include "transport/rpc.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <string>

namespace {

using gateway::LedColor;
using gateway::Limits;
using gateway::parse_rpc;
using gateway::RoiConfig;

std::string error_of(const std::string& payload) {
  try {
    (void)parse_rpc(payload);
  } catch (const std::invalid_argument& error) {
    return error.what();
  }
  return "no error";
}

std::string request(const std::string& method, const std::string& params) {
  return R"({"method":")" + method + R"(","params":)" + params + "}";
}

TEST(RpcParser, SetRoi) {
  const auto all = std::get<gateway::SetRoi>(parse_rpc(request(
      "setRoi", R"({"roi":"L1","col":1,"row":0,"width":3,"height":4,"reference":"L2"})")));
  EXPECT_EQ(all.roi, "L1");
  EXPECT_EQ(all.col, 1U);
  EXPECT_EQ(all.row, 0U);
  EXPECT_EQ(all.width, 3U);
  EXPECT_EQ(all.height, 4U);
  EXPECT_EQ(all.reference, "L2");

  const auto some = std::get<gateway::SetRoi>(parse_rpc(request("setRoi", R"({"row":7,"roi":"L1"})")));
  EXPECT_EQ(some.row, 7U);
  EXPECT_FALSE(some.col || some.width || some.height || some.reference);
}

TEST(RpcParser, SetThresholds) {
  const auto parsed = std::get<gateway::SetThresholds>(parse_rpc(request(
      "setThresholds",
      R"({"roi":"L1","absolute_warn":60.5,"delta_alarm":null,"rate_hysteresis":1})")));
  EXPECT_EQ(parsed.roi, "L1");
  ASSERT_EQ(parsed.changes.size(), 3U);
  RoiConfig roi;
  roi.delta.alarm = 5.0F;
  for (const auto& change : parsed.changes) {
    roi.*(change.metric).*(change.limit) = change.value;
  }
  EXPECT_FLOAT_EQ(roi.absolute.warn, 60.5F);
  EXPECT_TRUE(std::isinf(roi.delta.alarm));
  EXPECT_FLOAT_EQ(roi.rate.hysteresis, 1.0F);
}

TEST(RpcParser, SetScenarioSetLedAndGetStatus) {
  EXPECT_EQ(std::get<gateway::SetScenario>(parse_rpc(request("setScenario", R"({"scenario":"normal"})"))).scenario,
            "normal");
  const auto color = [](const std::string& name) {
    return std::get<gateway::SetLed>(parse_rpc(request("setLed", R"({"color":")" + name + "\"}"))).color;
  };
  EXPECT_EQ(color("green"), LedColor::kGreen);
  EXPECT_EQ(color("yellow"), LedColor::kYellow);
  EXPECT_EQ(color("red"), LedColor::kRed);
  EXPECT_EQ(color("off"), LedColor::kOff);
  EXPECT_EQ(color("auto"), std::nullopt);
  for (const char* params : {"{}", "null", "\"\"", "[]"}) {
    EXPECT_TRUE(std::holds_alternative<gateway::GetStatus>(parse_rpc(request("getStatus", params))));
  }
  EXPECT_TRUE(std::holds_alternative<gateway::GetStatus>(parse_rpc(R"({"method":"getStatus"})")));
}

TEST(RpcParser, RejectsWhatIsNotARequest) {
  for (const char* payload : {"", "nonsense", "{", "[]", "null", "5", "{\"method\":\"getStatus\"} x", "\xff\xfe"}) {
    EXPECT_EQ(error_of(payload), "request is not a JSON object") << payload;
  }
  EXPECT_EQ(error_of(std::string(4097, ' ')), "request is too long");
  EXPECT_EQ(error_of(std::string(4096, '[')), "request is not a JSON object");
  EXPECT_EQ(error_of("{}"), "method is missing");
  EXPECT_EQ(error_of(R"({"method":1})"), "method must be a string");
  EXPECT_EQ(error_of(request("reboot", "{}")), "unknown method: reboot");
  for (const char* method : {"setRoi", "setThresholds", "setScenario", "setLed"}) {
    EXPECT_EQ(error_of(std::string{R"({"method":")"} + method + "\"}"), "params must be a JSON object");
    EXPECT_EQ(error_of(request(method, "[1]")), "params must be a JSON object");
    EXPECT_NE(error_of(request(method, "{}")), "no error");
  }
}

TEST(RpcParser, RejectsBadParams) {
  const auto roi = [](const std::string& params) { return error_of(request("setRoi", params)); };
  EXPECT_EQ(roi(R"({"col":1})"), "roi is missing");
  EXPECT_EQ(roi(R"({"roi":"L1"})"), "nothing to change");
  EXPECT_EQ(roi(R"({"roi":1,"col":1})"), "roi must be a string");
  EXPECT_EQ(roi(R"({"roi":"L1","colour":1})"), "unknown parameter: colour");
  EXPECT_EQ(roi(R"({"roi":"L1","reference":null})"), "reference must be a string");
  for (const char* value : {"-1", "1.5", "\"1\"", "null", "true", "99999999999999999999999"}) {
    for (const char* key : {"col", "row", "width", "height"}) {
      EXPECT_EQ(roi(std::string{R"({"roi":"L1",")"} + key + "\":" + value + "}"),
                std::string{key} + " must be a whole number from 0")
          << value;
    }
  }

  const auto limits = [](const std::string& params) { return error_of(request("setThresholds", params)); };
  EXPECT_EQ(limits(R"({"absolute_warn":1})"), "roi is missing");
  EXPECT_EQ(limits(R"({"roi":"L1"})"), "nothing to change");
  EXPECT_EQ(limits(R"({"roi":"L1","absolute":1})"), "unknown parameter: absolute");
  EXPECT_EQ(limits(R"({"roi":"L1","absolute_warn":"60"})"), "absolute_warn must be a number or null");
  EXPECT_EQ(limits(R"({"roi":"L1","absolute_warn":1e39})"), "absolute_warn must be a number or null");
  EXPECT_EQ(limits(R"({"roi":"L1","absolute_hysteresis":null})"), "absolute_hysteresis must be a number");

  EXPECT_EQ(error_of(request("setLed", R"({"color":"blue"})")),
            "color must be green, yellow, red, off or auto");
  EXPECT_EQ(error_of(request("setLed", R"({"color":"red","x":1})")), "expected exactly one parameter: color");
  EXPECT_EQ(error_of(request("setScenario", R"({"scenario":5})")), "scenario must be a string");
}

TEST(RpcTopic, ReplyGoesToTheIdOfTheRequest) {
  using gateway::rpc_response_topic;
  EXPECT_EQ(rpc_response_topic("v1/devices/me/rpc/request/42"), "v1/devices/me/rpc/response/42");
  for (const char* topic : {"", "v1/devices/me/rpc/request/", "v1/devices/me/rpc/request/4/2",
                            "v1/devices/me/rpc/request/x", "v1/devices/me/attributes"}) {
    EXPECT_EQ(rpc_response_topic(topic), std::nullopt) << topic;
  }
}

}  // namespace
