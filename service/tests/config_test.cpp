#include "app/config.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "detect/detector.hpp"

namespace {

namespace fs = std::filesystem;
using gateway::GatewayConfig;

// An own folder for each test, so that tests can run in parallel.
class ConfigFile : public testing::Test {
 protected:
  void SetUp() override {
    folder_ = fs::path{testing::TempDir()} /
              (std::string{"gateway_"} + testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(folder_);
    fs::create_directories(folder_);
  }
  void TearDown() override { fs::remove_all(folder_); }

  [[nodiscard]] fs::path write(const std::string& name, const std::string& text) const {
    std::ofstream{folder_ / name} << text;
    return folder_ / name;
  }

  fs::path folder_;
};

std::string error_of(const std::string& text) {
  std::istringstream input{text};
  GatewayConfig config;
  try {
    gateway::apply_config(input, "file", config);
  } catch (const std::runtime_error& error) {
    return error.what();
  }
  return "no error";
}

// The shipped file has no token, which is right for the local broker on the
// gateway. Its ROIs are the equipment in docs/scenarios.md.
TEST_F(ConfigFile, ShippedConfigWorksWithAndWithoutToken) {
  const fs::path file = folder_ / "gateway.conf";
  fs::copy_file(DEFAULT_CONFIG, file);
  EXPECT_EQ(gateway::load_config(file).mqtt.token, "");

  (void)write("gateway.local.conf", "[mqtt]\ntoken = secret\n");
  const GatewayConfig config = gateway::load_config(file);
  EXPECT_EQ(config.mqtt.host, "127.0.0.1");
  EXPECT_EQ(config.mqtt.port, 1883);
  EXPECT_EQ(config.mqtt.token, "secret");
  EXPECT_EQ(config.publish_period, std::chrono::seconds{5});
  EXPECT_EQ(config.source.scenario, "normal");

  struct Expected {
    const char* name;
    std::size_t col, row, width, height;
  };
  const Expected expected[] = {
      {"L1", 2, 3, 4, 4}, {"L2", 8, 3, 4, 4}, {"L3", 14, 3, 4, 4}, {"bearing", 22, 3, 6, 6}, {"pump", 4, 14, 8, 7}};
  const auto& rois = config.detector.rois;
  ASSERT_EQ(rois.size(), std::size(expected));
  for (std::size_t i = 0; i < rois.size(); ++i) {
    EXPECT_EQ(rois[i].name, expected[i].name);
    EXPECT_EQ(rois[i].col, expected[i].col) << rois[i].name;
    EXPECT_EQ(rois[i].row, expected[i].row) << rois[i].name;
    EXPECT_EQ(rois[i].width, expected[i].width) << rois[i].name;
    EXPECT_EQ(rois[i].height, expected[i].height) << rois[i].name;
  }
  EXPECT_EQ(rois[1].reference, "L1");
  EXPECT_FLOAT_EQ(rois[1].delta.alarm, 20.0F);
  EXPECT_FLOAT_EQ(rois[4].rate.alarm, 15.0F);
  EXPECT_NO_THROW((gateway::Detector{config.detector, config.source.rate_hz}));
}

TEST_F(ConfigFile, LocalFileOverridesSingleSettings) {
  const fs::path file = write("gateway.conf",
                              "[mqtt]\nhost = a\nport = 1\n[roi x]\ncol = 3\nabsolute_warn = 50\n");
  (void)write("gateway.local.conf",
              "# comment\n\n[mqtt]\r\n  host=10.0.2.2 \r\ntoken = with # and = inside\n"
              "[roi x]\nabsolute_warn = 60.5\n[roi y]\n");
  const GatewayConfig config = gateway::load_config(file);
  EXPECT_EQ(config.mqtt.host, "10.0.2.2");
  EXPECT_EQ(config.mqtt.port, 1);
  EXPECT_EQ(config.mqtt.token, "with # and = inside");
  ASSERT_EQ(config.detector.rois.size(), 2U);
  EXPECT_EQ(config.detector.rois[0].col, 3U);
  EXPECT_FLOAT_EQ(config.detector.rois[0].absolute.warn, 60.5F);
}

TEST_F(ConfigFile, Mlx90640Settings) {
  const GatewayConfig shipped = gateway::load_config(DEFAULT_CONFIG);
  EXPECT_EQ(shipped.source.i2c_device, "/dev/i2c-1");
  EXPECT_EQ(shipped.source.i2c_address, 0x33);
  EXPECT_DOUBLE_EQ(shipped.source.emissivity, 0.95);

  const fs::path file = write("gateway.conf",
                              "[mqtt]\nhost = a\n[source]\ntype = mlx90640\ni2c_device = /dev/i2c-3\n"
                              "i2c_address = 0X32\nemissivity = 0.9\nrate_hz = 8\n[roi x]\n");
  const GatewayConfig config = gateway::load_config(file);
  EXPECT_EQ(config.source.type, "mlx90640");
  EXPECT_EQ(config.source.i2c_device, "/dev/i2c-3");
  EXPECT_EQ(config.source.i2c_address, 0x32);
  EXPECT_DOUBLE_EQ(config.source.emissivity, 0.9);
  EXPECT_DOUBLE_EQ(config.source.rate_hz, 8.0);
}

TEST_F(ConfigFile, MissingFileOrSettingIsAnError) {
  EXPECT_THROW(gateway::load_config(folder_ / "nothing.conf"), std::runtime_error);
  const std::string complete = "[mqtt]\nhost = a\ntoken = t\n[roi x]\n";
  EXPECT_NO_THROW(gateway::load_config(write("ok.conf", complete)));
  EXPECT_THROW(gateway::load_config(write("a.conf", "[mqtt]\ntoken = t\n[roi x]\n")), std::runtime_error);
  EXPECT_THROW(gateway::load_config(write("b.conf", "[mqtt]\nhost = a\ntoken = t\n")), std::runtime_error);
  EXPECT_THROW(gateway::load_config(write("c.conf", complete + "[mqtt]\nperiod_s = 0\n")), std::runtime_error);
  EXPECT_THROW(gateway::load_config(write("d.conf", complete + "[mqtt]\nport = 0\n")), std::runtime_error);
}

TEST(Config, ErrorsNameTheLine) {
  EXPECT_EQ(error_of("[mqtt]\n\nport = abc\n"), "file:3: port: not a valid number");
  EXPECT_EQ(error_of("[mqtt]\nport = 65536\n"), "file:2: port: not a valid number");
  EXPECT_EQ(error_of("[mqtt]\nport = 18 83\n"), "file:2: port: not a valid number");
  EXPECT_EQ(error_of("[roi x]\nrate_warn = nan\n"), "file:2: rate_warn: not a valid number");
  EXPECT_EQ(error_of("[roi x]\nwidth = -1\n"), "file:2: width: not a valid number");
  EXPECT_EQ(error_of("[detector]\ndwell_s = -1\n"), "file:2: dwell_s: must be between 0 and 86400 seconds");
  EXPECT_EQ(error_of("[mqtt]\nprot = 1\n"), "file:2: prot: unknown setting");
  EXPECT_EQ(error_of("[source]\nprot = 1\n"), "file:2: prot: unknown setting");
  EXPECT_EQ(error_of("[detector]\nprot = 1\n"), "file:2: prot: unknown setting");
  EXPECT_EQ(error_of("[source]\ni2c_address = 0x78\n"), "file:2: i2c_address: not an I2C address from 0x08 to 0x77");
  EXPECT_EQ(error_of("[source]\ni2c_address = 0x\n"), "file:2: i2c_address: not an I2C address from 0x08 to 0x77");
  EXPECT_EQ(error_of("[source]\ni2c_address = 0x3g\n"), "file:2: i2c_address: not an I2C address from 0x08 to 0x77");
  EXPECT_EQ(error_of("[source]\nemissivity = x\n"), "file:2: emissivity: not a valid number");
  EXPECT_EQ(error_of("[roi x]\nabsolute = 1\n"), "file:2: absolute: unknown setting");
  EXPECT_EQ(error_of("[roi x]\nabsolute_max = 1\n"), "file:2: absolute_max: unknown setting");
  EXPECT_EQ(error_of("[mqt]\n"), "file:1: unknown section");
  EXPECT_EQ(error_of("[roi ]\n"), "file:1: unknown section");
  EXPECT_EQ(error_of("[mqtt\n"), "file:1: missing ]");
  EXPECT_EQ(error_of("port = 1\n"), "file:1: port: setting before the first [section]");
}

TEST(Config, ErrorsNeverShowTheToken) {
  EXPECT_EQ(error_of("[mqtt]\ntoken secret\n"), "file:2: expected: setting = value");
  EXPECT_EQ(error_of("[source]\ntoken = secret\n"), "file:2: token: unknown setting");
}

}  // namespace
