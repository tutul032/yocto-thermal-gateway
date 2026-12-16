#include <atomic>
#include <csignal>
#include <exception>
#include <iostream>
#include <string_view>

#include "app/banner.hpp"
#include "app/config.hpp"
#include "app/gateway.hpp"

namespace {

std::atomic<bool> stop{false};
static_assert(std::atomic<bool>::is_always_lock_free, "used in a signal handler");

void on_signal(int /*signal*/) { stop = true; }

}  // namespace

int main(int argc, char* argv[]) {
  const char* config_file = "/etc/thermal-gateway/gateway.conf";
  if (argc == 2 && std::string_view{argv[1]} == "--version") {
    std::cout << gateway::version_banner() << '\n';
    return 0;
  }
  if (argc == 3 && std::string_view{argv[1]} == "--config") {
    config_file = argv[2];
  } else if (argc != 1) {
    std::cerr << "usage: thermal-gateway [--config <file> | --version]\n";
    return 2;
  }

  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  try {
    const gateway::GatewayConfig config = gateway::load_config(config_file);
    std::cerr << gateway::version_banner() << ", config " << config_file << '\n';
    gateway::run_gateway(config, stop);
  } catch (const std::exception& error) {
    std::cerr << "error: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
