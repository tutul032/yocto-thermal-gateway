#include "app/gateway.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>

#include "fake_broker.hpp"

namespace {

using std::chrono::seconds;
using Json = nlohmann::json;

// The whole service: frames, detection and telemetry once per period.
TEST(Gateway, PublishesTelemetryEveryPeriod) {
  FakeBroker broker{"token"};
  broker.start();
  gateway::GatewayConfig config;
  config.mqtt.host = "127.0.0.1";
  config.mqtt.port = broker.port();
  config.mqtt.token = "token";
  config.publish_period = seconds{1};
  config.detector.rois.emplace_back().name = "L1";

  std::atomic<bool> stop{false};
  const auto start = std::chrono::steady_clock::now();
  std::thread service{[&] { gateway::run_gateway(config, stop); }};
  while (broker.message_count() < 4 && std::chrono::steady_clock::now() - start < seconds{20}) {
    std::this_thread::sleep_for(std::chrono::milliseconds{5});
  }
  const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
  stop = true;
  service.join();

  const auto messages = broker.messages();
  ASSERT_GE(messages.size(), 4U);
  EXPECT_GT(elapsed.count(), 2.9);
  // Attributes come first, right after the connect.
  EXPECT_EQ(messages[0].topic, "v1/devices/me/attributes");
  EXPECT_EQ(messages[1].topic, "v1/devices/me/telemetry");
  for (const char* key : {"{\"ts\":", "\"values\":{", "\"L1_max\":", "\"state\":\"OK\"", "\"frameRate\":",
                          "\"heatmap\":["}) {
    EXPECT_NE(messages[1].payload.find(key), std::string::npos) << key;
  }
}

// Acceptance criteria of issue #5, over MQTT as ThingsBoard does it.
class GatewayRpc : public testing::Test {
 protected:
  void SetUp() override {
    broker_.start();
    gateway::GatewayConfig config;
    config.mqtt.host = "127.0.0.1";
    config.mqtt.port = broker_.port();
    config.mqtt.token = "token";
    config.publish_period = seconds{1};
    auto& roi = config.detector.rois.emplace_back();  // background, 25 °C
    roi.name = "L1";
    service_ = std::thread{[this, config] { gateway::run_gateway(config, stop_); }};
    ASSERT_TRUE(wait_for(kAttributes, [](const Json&) { return true; }));
    const auto end = std::chrono::steady_clock::now() + seconds{10};
    while (broker_.subscribes() == 0 && std::chrono::steady_clock::now() < end) {
      std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
  }
  void TearDown() override {
    stop_ = true;
    service_.join();
  }

  void request(int id, const std::string& payload) {
    seen_ = broker_.message_count();
    broker_.send("v1/devices/me/rpc/request/" + std::to_string(id), payload);
  }

  // Waits up to 2 s for a message sent after the last request.
  bool wait_for(const std::string& topic, const std::function<bool(const Json&)>& matches) {
    const auto end = std::chrono::steady_clock::now() + seconds{2};
    while (std::chrono::steady_clock::now() < end) {
      const auto messages = broker_.messages();
      for (std::size_t i = seen_; i < messages.size(); ++i) {
        if (messages[i].topic == topic && matches(Json::parse(messages[i].payload))) {
          return true;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    return false;
  }

  static std::string reply_topic(int id) { return "v1/devices/me/rpc/response/" + std::to_string(id); }

  static constexpr const char* kAttributes = "v1/devices/me/attributes";
  static constexpr const char* kTelemetry = "v1/devices/me/telemetry";
  const Json ok_ = {{"ok", true}};

  FakeBroker broker_{"token"};
  std::atomic<bool> stop_{false};
  std::size_t seen_{0};
  std::thread service_;
};

TEST_F(GatewayRpc, SetLedShowsInTheAttributesWithinTwoSeconds) {
  request(7, R"({"method":"setLed","params":{"color":"red"}})");
  EXPECT_TRUE(wait_for(kAttributes, [](const Json& json) { return json["led"] == "red"; }));
  EXPECT_TRUE(wait_for(reply_topic(7), [&](const Json& json) { return json == ok_; }));
}

TEST_F(GatewayRpc, SetRoiShowsInTheNextTelemetry) {
  request(8, R"({"method":"setRoi","params":{"roi":"L1","col":23,"row":4}})");  // bearing, 45 °C
  ASSERT_TRUE(wait_for(reply_topic(8), [&](const Json& json) { return json == ok_; }));
  seen_ = broker_.message_count();
  // The next telemetry, whatever it contains.
  double max = 0.0;
  ASSERT_TRUE(wait_for(kTelemetry, [&](const Json& json) {
    max = json["values"]["L1_max"];
    return true;
  }));
  EXPECT_NEAR(max, 45.0, 2.0);
}

TEST_F(GatewayRpc, BadRequestsGetAnErrorAndTheServiceKeepsRunning) {
  const char* bad[] = {"nonsense", R"({"method":"reboot","params":{}})",
                       R"({"method":"setRoi","params":{"roi":"L1","col":99}})"};
  int id = 10;
  for (const char* payload : bad) {
    request(id, payload);
    EXPECT_TRUE(wait_for(reply_topic(id), [](const Json& json) { return json["ok"] == false; })) << payload;
    ++id;
  }
  request(id, R"({"method":"getStatus"})");
  EXPECT_TRUE(wait_for(reply_topic(id), [](const Json& json) { return json["ok"] == true; }));
  EXPECT_TRUE(wait_for(kTelemetry, [](const Json&) { return true; }));
}

// After a change of the scenario, the frames keep their pace.
TEST_F(GatewayRpc, SetScenarioKeepsTheFrameRate) {
  std::this_thread::sleep_for(seconds{2});
  request(20, R"({"method":"setScenario","params":{"scenario":"pump_dry_run"}})");
  EXPECT_TRUE(wait_for(kAttributes, [](const Json& json) { return json["scenario"] == "pump_dry_run"; }));
  std::this_thread::sleep_for(seconds{1});
  seen_ = broker_.message_count();
  double rate = 0.0;
  ASSERT_TRUE(wait_for(kTelemetry, [&](const Json& json) {
    rate = json["values"]["frameRate"];
    return true;
  }));
  EXPECT_NEAR(rate, 4.0, 1.0);
}

}  // namespace
