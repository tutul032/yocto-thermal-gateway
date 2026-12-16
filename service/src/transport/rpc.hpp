#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "detect/roi.hpp"

namespace gateway {

inline constexpr const char* kRpcRequestFilter = "v1/devices/me/rpc/request/+";

enum class LedColor : std::uint8_t { kGreen, kYellow, kRed, kOff };
const char* to_string(LedColor color);

// The methods that ThingsBoard can call: docs/rpc.md. What is not given in a
// request stays as it is.
struct SetRoi {
  std::string roi;
  std::optional<std::size_t> col;
  std::optional<std::size_t> row;
  std::optional<std::size_t> width;
  std::optional<std::size_t> height;
  std::optional<std::string> reference;  // empty: no reference any more
};

struct SetThresholds {
  struct Change {
    Limits RoiConfig::*metric;
    float Limits::*limit;
    float value;  // infinity: no limit any more
  };
  std::string roi;
  std::vector<Change> changes;
};

struct SetScenario {
  std::string scenario;
};

struct SetLed {
  std::optional<LedColor> color;  // nothing: follow the overall state
};

struct GetStatus {};

using RpcRequest = std::variant<SetRoi, SetThresholds, SetScenario, SetLed, GetStatus>;

// Checks names, types and that the request is complete, but not whether the ROI
// exists or the values fit. Throws std::invalid_argument with a message for the
// caller.
RpcRequest parse_rpc(const std::string& payload);

// The topic for the reply to a request, or nothing if `request_topic` is not
// that of an RPC request.
std::optional<std::string> rpc_response_topic(const std::string& request_topic);

}  // namespace gateway
