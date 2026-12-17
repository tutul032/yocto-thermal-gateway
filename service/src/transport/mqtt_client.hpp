#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

#include "transport/backoff.hpp"

namespace mqtt {
class async_client;
class token;
}  // namespace mqtt

namespace gateway {

struct MqttConfig {
  std::string host;
  std::uint16_t port{1883};
  // ThingsBoard access token, sent as the user name. Empty: no user name, for
  // the local broker on the gateway.
  std::string token;

  // The longest wait plus the connect timeout (5 s) stays below 30 s, the time
  // in which the service has to be back after a broker restart.
  std::chrono::milliseconds retry_initial{1000};
  std::chrono::milliseconds retry_max{15000};
};

struct MqttMessage {
  std::string topic;
  std::string payload;
};

// Keeps a connection to the broker. No call blocks, except the destructor for
// up to 2 s. Use it from one thread.
class MqttClient {
 public:
  using Clock = std::chrono::steady_clock;

  // Subscribes to `subscription` after each connect, unless it is empty.
  explicit MqttClient(const MqttConfig& config, std::string subscription = {});
  MqttClient(const MqttClient&) = delete;
  MqttClient& operator=(const MqttClient&) = delete;
  ~MqttClient();

  // Connects, and reconnects after a loss. Call it regularly. Returns true once
  // after each successful connect.
  bool poll(Clock::time_point now);

  // Takes the oldest received message. Returns false if there is none. Up to
  // kMaxWaiting messages are kept, further ones are dropped.
  [[nodiscard]] bool receive(MqttMessage& message);
  static constexpr std::size_t kMaxWaiting = 16;

  // Sends with QoS 1. Returns false if the message was not accepted for sending,
  // e.g. without a connection; it is then dropped.
  bool publish(const std::string& topic, const std::string& payload);

  [[nodiscard]] bool connected() const;

 private:
  void start_connecting(Clock::time_point now);
  void retry_later(Clock::time_point now, const std::string& reason);
  void subscribe();
  void check_subscription();

  MqttConfig config_;
  std::string address_;
  std::string subscription_;

  // Filled by the thread of the MQTT library, so it must outlive client_.
  std::mutex inbox_mutex_;
  std::deque<MqttMessage> inbox_;

  std::unique_ptr<mqtt::async_client> client_;
  std::shared_ptr<mqtt::token> connecting_;  // set while an attempt is running
  std::shared_ptr<mqtt::token> subscribing_;  // until the broker has answered
  bool was_connected_{false};
  Backoff backoff_;
  std::chrono::milliseconds logged_delay_{0};
  Clock::time_point next_attempt_{};  // the first attempt is due at once
};

}  // namespace gateway
