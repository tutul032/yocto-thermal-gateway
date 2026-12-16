#include "transport/rpc.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>

namespace gateway {
namespace {

using Json = nlohmann::json;

constexpr std::size_t kMaxPayload = 4096;

constexpr std::array<LedColor, 4> kColors{LedColor::kGreen, LedColor::kYellow, LedColor::kRed,
                                          LedColor::kOff};

[[noreturn]] void fail(const std::string& message) { throw std::invalid_argument(message); }

std::string to_text(const std::string& key, const Json& value) {
  if (!value.is_string()) {
    fail(key + " must be a string");
  }
  return value.get<std::string>();
}

std::size_t to_count(const std::string& key, const Json& value) {
  if (!value.is_number_unsigned()) {
    fail(key + " must be a whole number from 0");
  }
  return value.get<std::size_t>();
}

// null removes a limit.
float to_limit(const std::string& key, const Json& value, bool removable) {
  if (removable && value.is_null()) {
    return std::numeric_limits<float>::infinity();
  }
  if (!value.is_number() ||
      std::abs(value.get<double>()) > static_cast<double>(std::numeric_limits<float>::max())) {
    fail(key + (removable ? " must be a number or null" : " must be a number"));
  }
  return value.get<float>();
}

SetRoi parse_set_roi(const Json& params) {
  SetRoi request;
  for (const auto& [key, value] : params.items()) {
    if (key == "roi") {
      request.roi = to_text(key, value);
    } else if (key == "col") {
      request.col = to_count(key, value);
    } else if (key == "row") {
      request.row = to_count(key, value);
    } else if (key == "width") {
      request.width = to_count(key, value);
    } else if (key == "height") {
      request.height = to_count(key, value);
    } else if (key == "reference") {
      request.reference = to_text(key, value);
    } else {
      fail("unknown parameter: " + key);
    }
  }
  if (request.roi.empty()) {
    fail("roi is missing");
  }
  if (params.size() < 2) {
    fail("nothing to change");
  }
  return request;
}

SetThresholds parse_set_thresholds(const Json& params) {
  SetThresholds request;
  for (const auto& item : params.items()) {
    const std::string& key = item.key();
    if (key == "roi") {
      request.roi = to_text(key, item.value());
      continue;
    }
    const auto* const name = std::find_if(kLimitNames.begin(), kLimitNames.end(),
                                          [&](const LimitName& entry) { return key == entry.name; });
    if (name == kLimitNames.end()) {
      fail("unknown parameter: " + key);
    }
    const bool removable = name->limit != &Limits::hysteresis;
    request.changes.push_back({name->metric, name->limit, to_limit(key, item.value(), removable)});
  }
  if (request.roi.empty()) {
    fail("roi is missing");
  }
  if (request.changes.empty()) {
    fail("nothing to change");
  }
  return request;
}

// For methods with exactly one parameter, a string.
std::string only_text(const Json& params, const std::string& key) {
  if (params.size() != 1 || !params.contains(key)) {
    fail("expected exactly one parameter: " + key);
  }
  return to_text(key, params.at(key));
}

SetLed parse_set_led(const Json& params) {
  const std::string text = only_text(params, "color");
  if (text == "auto") {
    return {};
  }
  const auto* const color = std::find_if(kColors.begin(), kColors.end(),
                                         [&](LedColor entry) { return text == to_string(entry); });
  if (color == kColors.end()) {
    fail("color must be green, yellow, red, off or auto");
  }
  return {*color};
}

}  // namespace

const char* to_string(LedColor color) {
  switch (color) {
    case LedColor::kGreen:
      return "green";
    case LedColor::kYellow:
      return "yellow";
    case LedColor::kRed:
      return "red";
    case LedColor::kOff:
      break;
  }
  return "off";
}

RpcRequest parse_rpc(const std::string& payload) {
  if (payload.size() > kMaxPayload) {
    fail("request is too long");
  }
  const Json request = Json::parse(payload, nullptr, false);
  if (!request.is_object()) {  // also if it is not JSON at all
    fail("request is not a JSON object");
  }
  const auto method_entry = request.find("method");
  if (method_entry == request.end()) {
    fail("method is missing");
  }
  const std::string method = to_text("method", *method_entry);
  if (method == "getStatus") {
    return GetStatus{};  // ThingsBoard widgets send various empty params
  }

  const auto params = request.find("params");
  const bool has_params = params != request.end() && params->is_object();
  const auto require_params = [&]() -> const Json& {
    if (!has_params) {
      fail("params must be a JSON object");
    }
    return *params;
  };
  if (method == "setRoi") {
    return parse_set_roi(require_params());
  }
  if (method == "setThresholds") {
    return parse_set_thresholds(require_params());
  }
  if (method == "setScenario") {
    return SetScenario{only_text(require_params(), "scenario")};
  }
  if (method == "setLed") {
    return parse_set_led(require_params());
  }
  fail("unknown method: " + method);
}

std::optional<std::string> rpc_response_topic(const std::string& request_topic) {
  constexpr std::string_view kPrefix = "v1/devices/me/rpc/request/";
  if (request_topic.rfind(kPrefix, 0) != 0) {
    return std::nullopt;
  }
  const std::string id = request_topic.substr(kPrefix.size());
  if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos) {
    return std::nullopt;
  }
  return "v1/devices/me/rpc/response/" + id;
}

}  // namespace gateway
