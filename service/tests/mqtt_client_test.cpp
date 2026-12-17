#include "transport/mqtt_client.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <functional>
#include <string>
#include <thread>

#include "fake_broker.hpp"

namespace {

using gateway::Backoff;
using gateway::MqttClient;
using gateway::MqttConfig;
using std::chrono::milliseconds;
using std::chrono::seconds;

constexpr const char* kTopic = "v1/devices/me/telemetry";

MqttConfig config_for(const FakeBroker& broker, const std::string& token) {
  MqttConfig config;
  config.host = "127.0.0.1";
  config.port = broker.port();
  config.token = token;
  config.retry_initial = milliseconds{20};
  config.retry_max = milliseconds{100};
  return config;
}

// Returns false if it takes longer than 10 s.
bool wait_for(const std::function<bool()>& condition, const std::function<void()>& meanwhile = [] {}) {
  const auto end = std::chrono::steady_clock::now() + seconds{10};
  while (!condition()) {
    if (std::chrono::steady_clock::now() > end) {
      return false;
    }
    meanwhile();
    std::this_thread::sleep_for(milliseconds{5});
  }
  return true;
}

TEST(Backoff, DoublesUpToTheMaximumAndStartsAgainAfterReset) {
  Backoff backoff{seconds{1}, seconds{15}};
  for (const int expected : {1, 2, 4, 8, 15, 15}) {
    EXPECT_EQ(backoff.next(), seconds{expected});
  }
  backoff.reset();
  EXPECT_EQ(backoff.next(), seconds{1});
}

TEST(Backoff, DefaultMaximumAllowsAReconnectWithin30Seconds) {
  EXPECT_LE(MqttConfig{}.retry_max + seconds{5}, seconds{30});  // connect timeout: 5 s
}

TEST(MqttClient, ConnectsWithTheTokenAndPublishes) {
  FakeBroker broker{"token"};
  broker.start();
  MqttClient client{config_for(broker, "token")};
  const auto poll = [&] { client.poll(MqttClient::Clock::now()); };
  EXPECT_FALSE(client.publish(kTopic, "too early"));
  ASSERT_TRUE(wait_for([&] { return client.connected(); }, poll));
  EXPECT_TRUE(client.publish(kTopic, "{\"a\":1}"));
  ASSERT_TRUE(wait_for([&] { return broker.message_count() > 0; }, poll));
  EXPECT_EQ(broker.messages().at(0).topic, kTopic);
  EXPECT_EQ(broker.messages().at(0).payload, "{\"a\":1}");
}

// The local broker on the gateway needs no login.
TEST(MqttClient, ConnectsWithoutUserNameIfThereIsNoToken) {
  FakeBroker broker{""};
  broker.start();
  MqttClient client{config_for(broker, "")};
  const auto poll = [&] { client.poll(MqttClient::Clock::now()); };
  ASSERT_TRUE(wait_for([&] { return client.connected(); }, poll));
  EXPECT_EQ(broker.connects(), 1);
}

TEST(MqttClient, ReconnectsEachTimeTheBrokerRestarts) {
  FakeBroker broker{"token"};
  broker.start();
  MqttClient client{config_for(broker, "token")};
  const auto poll = [&] { client.poll(MqttClient::Clock::now()); };
  for (int round = 1; round <= 3; ++round) {
    ASSERT_TRUE(wait_for([&] { return client.connected() && broker.connects() == round; }, poll)) << round;
    EXPECT_TRUE(client.publish(kTopic, std::to_string(round)));
    ASSERT_TRUE(wait_for([&] { return broker.message_count() == static_cast<std::size_t>(round); }, poll));
    broker.stop();
    ASSERT_TRUE(wait_for([&] { return !client.connected(); }, poll));
    EXPECT_FALSE(client.publish(kTopic, "lost"));
    const auto end = std::chrono::steady_clock::now() + milliseconds{300};  // some failed attempts
    while (std::chrono::steady_clock::now() < end) {
      poll();
      std::this_thread::sleep_for(milliseconds{5});
    }
    EXPECT_FALSE(client.connected());
    broker.start();
  }
}

TEST(MqttClient, WrongTokenIsReportedAndIsNotAConnection) {
  testing::internal::CaptureStderr();
  FakeBroker broker{"token"};
  broker.start();
  MqttClient client{config_for(broker, "wrong")};
  const auto end = std::chrono::steady_clock::now() + milliseconds{300};
  while (std::chrono::steady_clock::now() < end) {
    client.poll(MqttClient::Clock::now());
    EXPECT_FALSE(client.connected());
    std::this_thread::sleep_for(milliseconds{5});
  }
  EXPECT_EQ(broker.connects(), 0);
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_NE(log.find("refused, check the access token, next attempt in 20 ms"), std::string::npos) << log;
  EXPECT_EQ(log.find("wrong"), std::string::npos) << "the token is in the log";
}

TEST(MqttClient, SubscribesAfterEachConnectAndReceivesInOrder) {
  FakeBroker broker{"token"};
  broker.start();
  MqttClient client{config_for(broker, "token"), "requests/+"};
  int connects = 0;
  const auto poll = [&] { connects += client.poll(MqttClient::Clock::now()) ? 1 : 0; };
  gateway::MqttMessage message;
  for (int round = 1; round <= 2; ++round) {
    ASSERT_TRUE(wait_for([&] { return broker.subscribes() == round; }, poll));
    EXPECT_FALSE(client.receive(message));
    const std::string long_payload(1000, 'x');
    broker.send("requests/1", long_payload);
    broker.send("requests/2", "");
    ASSERT_TRUE(wait_for([&] { return client.receive(message); }, poll));
    EXPECT_EQ(message.topic, "requests/1");
    EXPECT_EQ(message.payload, long_payload);
    ASSERT_TRUE(wait_for([&] { return client.receive(message); }, poll));
    EXPECT_EQ(message.topic, "requests/2");
    EXPECT_EQ(message.payload, "");
    broker.stop();
    ASSERT_TRUE(wait_for([&] { return !client.connected(); }, poll));
    broker.start();
  }
  EXPECT_EQ(connects, 2);
}

TEST(MqttClient, DropsMessagesWhenTooManyAreWaiting) {
  FakeBroker broker{"token"};
  broker.start();
  MqttClient client{config_for(broker, "token"), "requests/+"};
  const auto poll = [&] { client.poll(MqttClient::Clock::now()); };
  ASSERT_TRUE(wait_for([&] { return broker.subscribes() == 1; }, poll));
  testing::internal::CaptureStderr();
  for (std::size_t i = 0; i < MqttClient::kMaxWaiting + 5; ++i) {
    broker.send("requests/1", std::to_string(i));
  }
  std::this_thread::sleep_for(milliseconds{500});
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_NE(log.find("one dropped"), std::string::npos);
  gateway::MqttMessage message;
  for (std::size_t i = 0; i < MqttClient::kMaxWaiting; ++i) {
    ASSERT_TRUE(client.receive(message));
    EXPECT_EQ(message.payload, std::to_string(i));
  }
  EXPECT_FALSE(client.receive(message));
}

}  // namespace
