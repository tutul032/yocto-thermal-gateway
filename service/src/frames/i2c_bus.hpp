#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace gateway {

// A device on an I2C bus with 16-bit registers, such as the MLX90640: register
// addresses and data are 16 bits, most significant byte first.
class I2cBus {
 public:
  I2cBus() = default;
  I2cBus(const I2cBus&) = delete;
  I2cBus& operator=(const I2cBus&) = delete;
  virtual ~I2cBus() = default;

  // Reads `count` registers from `address` on. False on any error.
  [[nodiscard]] virtual bool read(std::uint16_t address, std::uint16_t* words, std::size_t count) = 0;
  [[nodiscard]] virtual bool write(std::uint16_t address, std::uint16_t value) = 0;

  // Why the last call failed, for the log.
  [[nodiscard]] virtual std::string error() const = 0;
};

// Linux i2c-dev, e.g. /dev/i2c-1. Opens the device at the first call, and again
// after an error, so the sensor may come later than the service.
class LinuxI2cBus final : public I2cBus {
 public:
  static constexpr std::size_t kMaxWords = 832;  // the largest read of the MLX90640

  LinuxI2cBus(std::string device, std::uint8_t address);
  ~LinuxI2cBus() override;

  [[nodiscard]] bool read(std::uint16_t address, std::uint16_t* words, std::size_t count) override;
  [[nodiscard]] bool write(std::uint16_t address, std::uint16_t value) override;
  [[nodiscard]] std::string error() const override { return error_; }

 private:
  bool open_device();
  bool fail(const char* what);  // stores the reason, closes the device, returns false

  std::string device_;
  std::uint8_t address_;
  int fd_{-1};
  std::string error_;
  std::array<std::uint8_t, 2 * kMaxWords> buffer_{};  // reading allocates nothing
};

}  // namespace gateway
