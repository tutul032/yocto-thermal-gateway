#include "frames/mlx90640_source.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

namespace gateway {
namespace {

using namespace mlx90640;

constexpr std::uint16_t kNewData = 0x0008;        // status register, bit 3
constexpr std::uint16_t kSubpageNumber = 0x0001;  // status register, bit 0
constexpr std::uint16_t kSubpageMode = 0x0001;    // control register, bit 0
constexpr std::uint16_t kSubpageControl = 0x0018; // bits 3 and 4: 0 = toggle the subpages
constexpr std::uint16_t kRefreshRate = 0x0380;    // bits 9 to 7
constexpr std::uint16_t kChessPattern = 0x1000;   // bit 12
constexpr std::size_t kMaxBrokenPixels = 4;       // datasheet, note 4 of table 10
constexpr auto kPollInterval = std::chrono::milliseconds{5};

static_assert(LinuxI2cBus::kMaxWords >= kEepromWords && LinuxI2cBus::kMaxWords >= kRamWords);

// Refresh rate code (bits 9 to 7) for subpages at twice the frame rate:
// code n measures 2^(n-1) subpages per second.
std::uint16_t refresh_code(double rate_hz) {
  for (std::uint16_t code = 2; code <= 5; ++code) {
    if (rate_hz == std::ldexp(1.0, code - 2)) {
      return code;
    }
  }
  throw std::invalid_argument("mlx90640: rate_hz must be 1, 2, 4 or 8");
}

}  // namespace

Mlx90640Source::Mlx90640Source(std::unique_ptr<I2cBus> bus, const Mlx90640Config& config)
    : bus_{std::move(bus)},
      config_{config},
      subpage_period_{std::chrono::duration_cast<Clock::duration>(
          std::chrono::duration<double>{0.5 / config.rate_hz})},
      refresh_code_{refresh_code(config.rate_hz)} {
  if (!(config.emissivity > 0.0 && config.emissivity <= 1.0)) {
    throw std::invalid_argument("mlx90640: emissivity must be above 0 and at most 1");
  }
  if (!bus_) {
    throw std::invalid_argument("mlx90640: no I2C bus");
  }
}

bool Mlx90640Source::failed(const std::string& problem) {
  if (problem != problem_) {
    std::cerr << "mlx90640: " << problem << '\n';
    problem_ = problem;
  }
  started_ = false;  // set the sensor up again at the next read
  return false;
}

// Datasheet figure 7: read the calibration once, then configure.
bool Mlx90640Source::start() {
  if (!bus_->read(kEepromAddress, eeprom_.data(), eeprom_.size())) {
    return failed("cannot read the EEPROM: " + bus_->error());
  }
  calibration_ = extract_calibration(eeprom_);
  const auto broken = static_cast<std::size_t>(
      std::count(calibration_.broken.begin(), calibration_.broken.end(), true));
  if (broken > kMaxBrokenPixels || calibration_.k_vdd == 0.0 || calibration_.kt_ptat == 0.0) {
    return failed("the EEPROM holds no valid calibration, is it an MLX90640?");
  }

  std::uint16_t control = 0;
  if (!bus_->read(kControlRegister, &control, 1)) {
    return failed("cannot read the control register: " + bus_->error());
  }
  const auto wanted = static_cast<std::uint16_t>(
      (control & ~(kSubpageControl | kRefreshRate)) | kSubpageMode | kChessPattern |
      (refresh_code_ << 7U));
  std::uint16_t check = 0;
  if (!bus_->write(kControlRegister, wanted) || !bus_->read(kControlRegister, &check, 1)) {
    return failed("cannot set the control register: " + bus_->error());
  }
  if (check != wanted) {
    return failed("the sensor did not accept the control register");
  }

  const auto outliers = std::count(calibration_.outlier.begin(), calibration_.outlier.end(), true);
  std::cerr << "mlx90640: ready, " << broken << " broken pixels, " << outliers << " outliers\n";
  celsius_.fill(std::numeric_limits<float>::quiet_NaN());
  started_ = true;
  start_time_ = Clock::now();
  last_ready_ = start_time_;
  return true;
}

// Waits for the next subpage and reads it (datasheet figure 7).
bool Mlx90640Source::read_subpage() {
  // A new subpage is due one period after the last: start asking at 80 %.
  std::this_thread::sleep_until(last_ready_ + subpage_period_ * 4 / 5);
  const auto deadline = Clock::now() + 2 * subpage_period_ + std::chrono::milliseconds{100};
  std::uint16_t status = 0;
  while (true) {
    if (!bus_->read(kStatusRegister, &status, 1)) {
      return failed("cannot read the status: " + bus_->error());
    }
    if ((status & kNewData) != 0) {
      break;
    }
    if (Clock::now() > deadline) {
      return failed("no new data from the sensor");
    }
    std::this_thread::sleep_for(kPollInterval);
  }
  last_ready_ = Clock::now();

  // Clear "new data", read the RAM, and read it again if the sensor wrote a
  // new subpage in the meantime.
  for (int attempt = 0; attempt < 3; ++attempt) {
    if (!bus_->write(kStatusRegister, static_cast<std::uint16_t>(status & ~kNewData)) ||
        !bus_->read(kRamAddress, subpage_.ram.data(), subpage_.ram.size()) ||
        !bus_->read(kControlRegister, &subpage_.control, 1)) {
      return failed("cannot read a subpage: " + bus_->error());
    }
    subpage_.number = (status & kSubpageNumber) != 0 ? 1 : 0;
    std::uint16_t after = 0;
    if (!bus_->read(kStatusRegister, &after, 1)) {
      return failed("cannot read the status: " + bus_->error());
    }
    if ((after & kNewData) == 0) {
      return true;
    }
    status = after;
  }
  return failed("the sensor overwrites its RAM faster than it can be read, lower rate_hz");
}

// Both subpages, into celsius_.
bool Mlx90640Source::read_frame() {
  std::array<bool, 2> seen{false, false};
  for (int i = 0; i < 4 && !(seen[0] && seen[1]); ++i) {
    if (!read_subpage()) {
      return false;
    }
    if (!calculate_subpage(calibration_, subpage_, config_.emissivity, celsius_)) {
      return failed("implausible data from the sensor");
    }
    seen[static_cast<std::size_t>(subpage_.number)] = true;
  }
  if (!(seen[0] && seen[1])) {
    return failed("the sensor measures only one subpage");
  }
  return true;
}

bool Mlx90640Source::read(Frame& frame) {
  // The first frame after a start has a higher error (datasheet, start-up):
  // read it and throw it away.
  if (!started_ && (!start() || !read_frame())) {
    return false;
  }
  if (!read_frame()) {
    return false;
  }
  frame.celsius = celsius_;
  frame.sequence = next_sequence_++;
  frame.timestamp = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start_time_);
  problem_.clear();
  return true;
}

}  // namespace gateway
