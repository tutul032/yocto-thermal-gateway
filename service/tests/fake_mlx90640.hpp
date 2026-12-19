#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "frames/i2c_bus.hpp"
#include "frames/mlx90640_calibration.hpp"
#include "mlx90640_dump.hpp"

namespace gateway::test {

// An MLX90640 on a simulated bus that serves a register dump. After "new data"
// is cleared, the next status read finds none, the one after that finds the
// other subpage. Reading allocates nothing.
class FakeMlx90640 final : public I2cBus {
 public:
  explicit FakeMlx90640(const Mlx90640Dump& dump) : eeprom_{dump.eeprom} {
    for (std::size_t i = 0; i < 2; ++i) {
      ram_[i] = dump.subpages.at(i).ram;
    }
    control_ = dump.subpages.at(0).control;
  }

  bool read(std::uint16_t address, std::uint16_t* words, std::size_t count) override {
    ++reads;
    if (failing) {
      return false;
    }
    if (address == mlx90640::kStatusRegister && count == 1) {
      if (!new_data_ && !stalled && quiet_reads_-- <= 0) {
        new_data_ = true;  // the next subpage is ready
        subpage_ ^= 1U;
      }
      words[0] = static_cast<std::uint16_t>(subpage_ | (new_data_ ? 0x0008U : 0U) | 0x0010U);
      return true;
    }
    if (address == mlx90640::kControlRegister && count == 1) {
      words[0] = refuse_control ? std::uint16_t{0x0901} : control_;
      return true;
    }
    if (address == mlx90640::kEepromAddress && count == eeprom_.size()) {
      std::copy(eeprom_.begin(), eeprom_.end(), words);
      ++eeprom_reads;
      return true;
    }
    if (address == mlx90640::kRamAddress && count == mlx90640::kRamWords) {
      std::copy(ram_[subpage_].begin(), ram_[subpage_].end(), words);
      return true;
    }
    return false;  // the source reads nothing else
  }

  bool write(std::uint16_t address, std::uint16_t value) override {
    if (failing) {
      return false;
    }
    if (address == mlx90640::kControlRegister) {
      control_ = value;
      ++control_writes;
      return true;
    }
    if (address == mlx90640::kStatusRegister && (value & 0x0008U) == 0) {
      new_data_ = false;
      quiet_reads_ = 1;
      return true;
    }
    return false;
  }

  std::string error() const override { return "simulated failure"; }

  // Settings and counters for the tests
  bool failing{false};
  bool stalled{false};         // no new subpage
  bool refuse_control{false};  // the control register keeps its value
  int reads{0};
  int eeprom_reads{0};
  int control_writes{0};
  [[nodiscard]] std::uint16_t control() const { return control_; }

 private:
  mlx90640::Eeprom eeprom_;
  std::array<mlx90640::Ram, 2> ram_{};
  std::uint16_t control_;
  unsigned subpage_{1};
  bool new_data_{false};
  int quiet_reads_{0};
};

}  // namespace gateway::test
