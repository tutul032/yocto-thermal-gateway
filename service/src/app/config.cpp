#include "app/config.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace gateway {
namespace {

std::string_view trim(std::string_view text) {
  constexpr std::string_view kSpace = " \t\r";
  const auto first = text.find_first_not_of(kSpace);
  if (first == std::string_view::npos) {
    return {};
  }
  return text.substr(first, text.find_last_not_of(kSpace) - first + 1);
}

template <typename T>
T to_number(std::string_view value_text) {
  const std::string text{value_text};
  T value{};
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) {
    throw std::runtime_error("not a valid number");
  }
  if constexpr (std::is_floating_point_v<T>) {
    if (!std::isfinite(value)) {
      throw std::runtime_error("not a valid number");
    }
  }
  return value;
}

std::chrono::milliseconds to_duration(std::string_view text) {
  constexpr double kMaxSeconds = 86400.0;
  const auto seconds = to_number<double>(text);
  if (seconds < 0.0 || seconds > kMaxSeconds) {
    throw std::runtime_error("must be between 0 and 86400 seconds");
  }
  return std::chrono::milliseconds{std::llround(seconds * 1000.0)};
}

[[noreturn]] void unknown_key() { throw std::runtime_error("unknown setting"); }

void set_mqtt(GatewayConfig& config, std::string_view key, std::string_view value) {
  if (key == "host") {
    config.mqtt.host = value;
  } else if (key == "port") {
    config.mqtt.port = to_number<std::uint16_t>(value);
  } else if (key == "token") {
    config.mqtt.token = value;
  } else if (key == "period_s") {
    config.publish_period = to_duration(value);
  } else {
    unknown_key();
  }
}

// A 7-bit I2C address, decimal or hexadecimal with 0x.
std::uint8_t to_i2c_address(std::string_view value) {
  const bool hex = value.size() > 2 && value[0] == '0' && (value[1] == 'x' || value[1] == 'X');
  const std::string text{hex ? value.substr(2) : value};
  std::uint8_t address = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, address, hex ? 16 : 10);
  if (result.ec != std::errc{} || result.ptr != end || address < 0x08 || address > 0x77) {
    throw std::runtime_error("not an I2C address from 0x08 to 0x77");
  }
  return address;
}

void set_source(FrameSourceConfig& source, std::string_view key, std::string_view value) {
  if (key == "type") {
    source.type = value;
  } else if (key == "rate_hz") {
    source.rate_hz = to_number<double>(value);
  } else if (key == "scenario") {
    source.scenario = value;
  } else if (key == "seed") {
    source.seed = to_number<std::uint64_t>(value);
  } else if (key == "i2c_device") {
    source.i2c_device = value;
  } else if (key == "i2c_address") {
    source.i2c_address = to_i2c_address(value);
  } else if (key == "emissivity") {
    source.emissivity = to_number<double>(value);
  } else {
    unknown_key();
  }
}

void set_detector(DetectorConfig& detector, std::string_view key, std::string_view value) {
  if (key == "dwell_s") {
    detector.dwell = to_duration(value);
  } else if (key == "rate_window_s") {
    detector.rate_window = to_duration(value);
  } else {
    unknown_key();
  }
}

void set_roi(RoiConfig& roi, std::string_view key, std::string_view value) {
  if (key == "col") {
    roi.col = to_number<std::size_t>(value);
  } else if (key == "row") {
    roi.row = to_number<std::size_t>(value);
  } else if (key == "width") {
    roi.width = to_number<std::size_t>(value);
  } else if (key == "height") {
    roi.height = to_number<std::size_t>(value);
  } else if (key == "reference") {
    roi.reference = value;
  } else if (const auto* const limit =
                 std::find_if(kLimitNames.begin(), kLimitNames.end(),
                              [&](const LimitName& entry) { return key == entry.name; });
             limit != kLimitNames.end()) {
    roi.*(limit->metric).*(limit->limit) = to_number<float>(value);
  } else {
    unknown_key();
  }
}

constexpr std::string_view kRoiPrefix = "roi ";

// Adds the ROI if there is none with this name yet.
RoiConfig& find_or_add_roi(std::vector<RoiConfig>& rois, std::string_view name) {
  const auto found =
      std::find_if(rois.begin(), rois.end(), [&](const RoiConfig& roi) { return roi.name == name; });
  if (found != rois.end()) {
    return *found;
  }
  rois.emplace_back().name = name;
  return rois.back();
}

void open_section(GatewayConfig& config, std::string_view section) {
  if (section.substr(0, kRoiPrefix.size()) == kRoiPrefix) {
    find_or_add_roi(config.detector.rois, trim(section.substr(kRoiPrefix.size())));
  } else if (section != "mqtt" && section != "source" && section != "detector") {
    throw std::runtime_error("unknown section");
  }
}

void set(GatewayConfig& config, std::string_view section, std::string_view key,
         std::string_view value) {
  if (section == "mqtt") {
    set_mqtt(config, key, value);
  } else if (section == "source") {
    set_source(config.source, key, value);
  } else if (section == "detector") {
    set_detector(config.detector, key, value);
  } else if (!section.empty()) {
    set_roi(find_or_add_roi(config.detector.rois, trim(section.substr(kRoiPrefix.size()))), key,
            value);
  } else {
    throw std::runtime_error("setting before the first [section]");
  }
}

void read_file(const std::filesystem::path& file, GatewayConfig& config) {
  std::ifstream input{file};
  if (!input) {
    throw std::runtime_error("cannot read " + file.string());
  }
  apply_config(input, file.string(), config);
}

}  // namespace

void apply_config(std::istream& input, const std::string& name, GatewayConfig& config) {
  std::string section;
  std::string line;
  for (int number = 1; std::getline(input, line); ++number) {
    const std::string_view text = trim(line);
    if (text.empty() || text.front() == '#') {
      continue;
    }
    std::string where = name + ":" + std::to_string(number) + ": ";
    try {
      if (text.front() == '[') {
        if (text.back() != ']') {
          throw std::runtime_error("missing ]");
        }
        section = trim(text.substr(1, text.size() - 2));
        open_section(config, section);
        continue;
      }
      const auto equals = text.find('=');
      if (equals == std::string_view::npos) {
        throw std::runtime_error("expected: setting = value");
      }
      const std::string_view key = trim(text.substr(0, equals));
      where.append(key).append(": ");
      set(config, section, key, trim(text.substr(equals + 1)));
    } catch (const std::runtime_error& error) {
      throw std::runtime_error(where + error.what());
    }
  }
}

GatewayConfig load_config(const std::filesystem::path& file) {
  GatewayConfig config;
  read_file(file, config);
  std::filesystem::path local = file;
  local.replace_extension(".local" + file.extension().string());
  if (std::filesystem::exists(local)) {
    read_file(local, config);
  }

  const auto require = [&](bool condition, const std::string& message) {
    if (!condition) {
      throw std::runtime_error(file.string() + ": " + message);
    }
  };
  require(!config.mqtt.host.empty(), "[mqtt] host is missing");
  require(config.mqtt.port != 0, "[mqtt] port must not be 0");
  require(config.publish_period >= std::chrono::seconds{1}, "[mqtt] period_s must be at least 1");
  require(!config.detector.rois.empty(), "no [roi <name>] section");
  return config;
}

}  // namespace gateway
