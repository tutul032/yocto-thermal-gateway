#include "frames/i2c_bus.hpp"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <utility>

namespace gateway {
namespace {

std::array<std::uint8_t, 2> big_endian(std::uint16_t value) {
  return {static_cast<std::uint8_t>(value >> 8U), static_cast<std::uint8_t>(value & 0xFFU)};
}

}  // namespace

LinuxI2cBus::LinuxI2cBus(std::string device, std::uint8_t address)
    : device_{std::move(device)}, address_{address} {}

LinuxI2cBus::~LinuxI2cBus() {
  if (fd_ >= 0) {
    ::close(fd_);
  }
}

bool LinuxI2cBus::open_device() {
  if (fd_ >= 0) {
    return true;
  }
  fd_ = ::open(device_.c_str(), O_RDWR | O_CLOEXEC);
  if (fd_ < 0) {
    return fail("cannot open");
  }
  return true;
}

bool LinuxI2cBus::fail(const char* what) {
  const int code = errno;  // before anything can change it
  error_ = device_ + ": " + what + ": " + std::strerror(code);
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
  return false;
}

// One combined transfer: write the register address, then read with a repeated
// start, as the MLX90640 requires.
bool LinuxI2cBus::read(std::uint16_t address, std::uint16_t* words, std::size_t count) {
  if (count == 0 || count > kMaxWords) {
    errno = EINVAL;
    return fail("read");
  }
  if (!open_device()) {
    return false;
  }
  auto reg = big_endian(address);
  std::array<i2c_msg, 2> messages{};
  messages[0] = {address_, 0, static_cast<std::uint16_t>(reg.size()), reg.data()};
  messages[1] = {address_, I2C_M_RD, static_cast<std::uint16_t>(2 * count), buffer_.data()};
  i2c_rdwr_ioctl_data transfer{messages.data(), static_cast<std::uint32_t>(messages.size())};
  if (::ioctl(fd_, I2C_RDWR, &transfer) < 0) {
    return fail("read");
  }
  for (std::size_t i = 0; i < count; ++i) {
    words[i] = static_cast<std::uint16_t>((buffer_[2 * i] << 8U) | buffer_[2 * i + 1]);
  }
  return true;
}

bool LinuxI2cBus::write(std::uint16_t address, std::uint16_t value) {
  if (!open_device()) {
    return false;
  }
  const auto reg = big_endian(address);
  const auto data = big_endian(value);
  std::array<std::uint8_t, 4> bytes{reg[0], reg[1], data[0], data[1]};
  i2c_msg message{address_, 0, static_cast<std::uint16_t>(bytes.size()), bytes.data()};
  i2c_rdwr_ioctl_data transfer{&message, 1};
  if (::ioctl(fd_, I2C_RDWR, &transfer) < 0) {
    return fail("write");
  }
  return true;
}

}  // namespace gateway
