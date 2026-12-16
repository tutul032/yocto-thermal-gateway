#pragma once

#include <chrono>
#include <cstdint>
#include <memory>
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
  std::string token;  // ThingsBoard access token, sent as the user name

  // The longest wait plus the connect timeout (5 s) stays below 30 s, the time
  // in which the service has to be back after a broker restart.
  std::chrono::milliseconds retry_initial{1000};
  std::chrono::milliseconds retry_max{15000};
};

// Keeps a connection to the broker. No call blocks, except the destructor for
// up to 2 s. Use it from one thread.
class MqttClient {
 public:
  using Clock = std::chrono::steady_clock;

  explicit MqttClient(const MqttConfig& config);
  MqttClient(const MqttClient&) = delete;
  MqttClient& operator=(const MqttClient&) = delete;
  ~MqttClient();

  // Connects, and reconnects after a loss. Call it regularly.
  void poll(Clock::time_point now);

  // Sends with QoS 1. Returns false if the message was not accepted for sending,
  // e.g. without a connection; it is then dropped.
  bool publish(const std::string& topic, const std::string& payload);

  [[nodiscard]] bool connected() const;

 private:
  void start_connecting(Clock::time_point now);
  void retry_later(Clock::time_point now, const std::string& reason);

  MqttConfig config_;
  std::string address_;
  std::unique_ptr<mqtt::async_client> client_;
  std::shared_ptr<mqtt::token> connecting_;  // set while an attempt is running
  bool was_connected_{false};
  Backoff backoff_;
  std::chrono::milliseconds logged_delay_{0};
  Clock::time_point next_attempt_{};  // the first attempt is due at once
};

}  // namespace gateway
