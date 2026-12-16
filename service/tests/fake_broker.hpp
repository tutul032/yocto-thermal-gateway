#pragma once

#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

// Just enough of an MQTT 3.1.1 broker for one client. It can be stopped and
// started again on the same port, like a real one.
class FakeBroker {
 public:
  explicit FakeBroker(std::string accepted_user) : accepted_user_{std::move(accepted_user)} {}
  FakeBroker(const FakeBroker&) = delete;
  FakeBroker& operator=(const FakeBroker&) = delete;
  ~FakeBroker() { stop(); }

  void start() {
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listener_ < 0) {
      throw std::runtime_error("fake broker: no socket");
    }
    const int on = 1;
    ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port_);  // 0 the first time: any free port
    socklen_t size = sizeof address;
    auto* generic = reinterpret_cast<sockaddr*>(&address);
    if (::bind(listener_, generic, size) != 0 || ::listen(listener_, 4) != 0 ||
        ::getsockname(listener_, generic, &size) != 0) {
      throw std::runtime_error("fake broker: cannot listen");
    }
    port_ = ntohs(address.sin_port);
    stop_ = false;
    thread_ = std::thread{[this] { serve(); }};
  }

  void stop() {
    stop_ = true;
    if (thread_.joinable()) {
      thread_.join();
      ::close(listener_);
    }
  }

  [[nodiscard]] std::uint16_t port() const { return port_; }
  [[nodiscard]] int connects() const { return connects_; }

  struct Message {
    std::string topic;
    std::string payload;
  };
  [[nodiscard]] std::size_t message_count() {
    const std::lock_guard lock{mutex_};
    return messages_.size();
  }
  [[nodiscard]] std::vector<Message> messages() {
    const std::lock_guard lock{mutex_};
    return messages_;
  }

 private:
  [[nodiscard]] bool wait_readable(int socket) const {
    while (!stop_) {
      pollfd entry{socket, POLLIN, 0};
      if (::poll(&entry, 1, 10) > 0) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] bool receive(int socket, std::string& data, std::size_t size) const {
    data.clear();
    while (data.size() < size) {
      char byte = 0;
      if (!wait_readable(socket) || ::recv(socket, &byte, 1, 0) != 1) {
        return false;
      }
      data += byte;
    }
    return true;
  }

  static std::size_t length_at(const std::string& data, std::size_t at) {
    return static_cast<std::size_t>(static_cast<unsigned char>(data.at(at))) * 256U +
           static_cast<unsigned char>(data.at(at + 1));
  }

  static void reply(int socket, const std::string& data) {
    (void)::send(socket, data.data(), data.size(), MSG_NOSIGNAL);
  }

  void serve() {
    while (wait_readable(listener_)) {
      const int socket = ::accept(listener_, nullptr, nullptr);
      while (handle_packet(socket)) {
      }
      ::close(socket);
    }
  }

  // Returns false when the connection has to be closed.
  bool handle_packet(int socket) {
    std::string head;
    if (!receive(socket, head, 1)) {
      return false;
    }
    std::size_t size = 0;
    std::string byte;
    for (unsigned shift = 0;; shift += 7) {
      if (!receive(socket, byte, 1)) {
        return false;
      }
      const auto value = static_cast<unsigned char>(byte[0]);
      size += static_cast<std::size_t>(value & 0x7FU) << shift;
      if (value < 0x80) {
        break;
      }
    }
    std::string body;
    if (!receive(socket, body, size)) {
      return false;
    }
    switch (static_cast<unsigned char>(head[0]) >> 4U) {
      case 1: {  // CONNECT: 10 bytes fixed, client id, user name
        const std::size_t user_at = 12 + length_at(body, 10);
        const bool ok = body.substr(user_at + 2, length_at(body, user_at)) == accepted_user_;
        connects_ += ok ? 1 : 0;
        reply(socket, {0x20, 2, 0, static_cast<char>(ok ? 0 : 5)});  // 5: not authorised
        return ok;
      }
      case 3: {  // PUBLISH with QoS 1: topic, packet id, payload
        const std::size_t topic_size = length_at(body, 0);
        {
          const std::lock_guard lock{mutex_};
          messages_.push_back({body.substr(2, topic_size), body.substr(topic_size + 4)});
        }
        reply(socket, std::string{0x40, 2} + body.substr(topic_size + 2, 2));
        return true;
      }
      case 12:  // PINGREQ
        reply(socket, {static_cast<char>(0xD0), 0});
        return true;
      default:  // DISCONNECT and everything not supported
        return false;
    }
  }

  std::string accepted_user_;
  std::uint16_t port_{0};
  int listener_{-1};
  std::atomic<bool> stop_{false};
  std::atomic<int> connects_{0};
  std::thread thread_;
  std::mutex mutex_;
  std::vector<Message> messages_;
};
