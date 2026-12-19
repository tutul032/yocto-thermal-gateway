// MLX90640 calculation against the example of its datasheet (revision 13,
// section 11.2), read from the register dump in data/.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>

#include "frames/mlx90640_calibration.hpp"
#include "mlx90640_dump.hpp"

namespace {

using namespace gateway::mlx90640;

// The datasheet's pixel (12, 16), counted from 1.
constexpr std::size_t kExamplePixel = (12 - 1) * kColumns + (16 - 1);

class Mlx90640Example : public ::testing::Test {
 protected:
  void SetUp() override {
    dump_ = gateway::test::load_mlx90640_dump(MLX90640_DUMP);
    ASSERT_EQ(dump_.subpages.size(), 2U);
    calibration_ = extract_calibration(dump_.eeprom);
  }

  gateway::test::Mlx90640Dump dump_;
  Calibration calibration_;
};

TEST_F(Mlx90640Example, DumpHoldsTheExampleRegisters) {
  EXPECT_EQ(kExamplePixel, 367U);
  EXPECT_EQ(dump_.eeprom[0x25AF - kEepromAddress], 0x08A0);
  EXPECT_EQ(dump_.subpages[0].ram[kExamplePixel], 609);
  EXPECT_EQ(dump_.subpages[0].ram[0x072A - kRamAddress], 0xCCC5);
  EXPECT_EQ(dump_.subpages[1].number, 1);
}

// Table 12, decoded values.
TEST_F(Mlx90640Example, RestoresTheCalibrationParameters) {
  const auto& c = calibration_;
  EXPECT_DOUBLE_EQ(c.k_vdd, -3168);
  EXPECT_DOUBLE_EQ(c.vdd_25, -13056);
  EXPECT_DOUBLE_EQ(c.kv_ptat, 0.0053710937500);
  EXPECT_DOUBLE_EQ(c.kt_ptat, 42.25);
  EXPECT_DOUBLE_EQ(c.v_ptat_25, 12273);
  EXPECT_DOUBLE_EQ(c.alpha_ptat, 9);
  EXPECT_EQ(c.resolution, 2);
  EXPECT_DOUBLE_EQ(c.gain, 6383);
  EXPECT_DOUBLE_EQ(c.ks_ta, -0.001953125);
  EXPECT_DOUBLE_EQ(c.tgc, 1);

  EXPECT_DOUBLE_EQ(c.ct[0], -40);
  EXPECT_DOUBLE_EQ(c.ct[1], 0);
  EXPECT_DOUBLE_EQ(c.ct[2], 160);
  EXPECT_DOUBLE_EQ(c.ct[3], 320);
  for (double ks_to : c.ks_to) {
    EXPECT_DOUBLE_EQ(ks_to, -0.00080108642578125);
  }
  EXPECT_NEAR(c.alpha_corr[0], 1.033104231, 1e-9);
  EXPECT_DOUBLE_EQ(c.alpha_corr[1], 1);
  EXPECT_NEAR(c.alpha_corr[3], 0.76008087418, 1e-9);

  EXPECT_NEAR(c.cp_alpha[0], 4.07453626394272e-09, 1e-22);
  EXPECT_NEAR(c.cp_alpha[1], 3.85171006200835e-09, 1e-22);
  EXPECT_DOUBLE_EQ(c.cp_offset[0], -75);
  EXPECT_DOUBLE_EQ(c.cp_offset[1], -77);
  EXPECT_DOUBLE_EQ(c.cp_kv, 0.5);
  EXPECT_DOUBLE_EQ(c.cp_kta, 0.00457763671875);

  // Pixel (12, 16), sections 11.1.3 to 11.1.6
  EXPECT_DOUBLE_EQ(c.offset[kExamplePixel], -75);
  EXPECT_NEAR(c.alpha[kExamplePixel], 1.26223312690854e-07, 1e-20);
  EXPECT_DOUBLE_EQ(c.kta[kExamplePixel], 0.005126953125);
  EXPECT_DOUBLE_EQ(c.kv[kExamplePixel], 0.5);
  EXPECT_FALSE(c.broken[kExamplePixel]);
  EXPECT_FALSE(c.outlier[kExamplePixel]);
}

// Sections 11.2.2.2 to 11.2.2.6.
TEST_F(Mlx90640Example, CalculatesTheConditionsOfTheSubpage) {
  Conditions conditions;
  ASSERT_TRUE(calculate_conditions(calibration_, dump_.subpages[0], conditions));
  EXPECT_NEAR(conditions.vdd, 3.319, 0.0005);
  EXPECT_NEAR(conditions.ta, 39.184, 0.0005);
  EXPECT_NEAR(conditions.k_gain, 1.01753546947234, 1e-12);
  EXPECT_NEAR(conditions.cp[0], 25.6666575059956, 1e-3);
  // The datasheet prints 21.6315865670509, which does not follow from its own
  // line before: -56.98 - (-77) * (1 + 0.004578 * 14.184) * (1 + 0.5 * 0.019).
  EXPECT_NEAR(conditions.cp[1],
              -56.9819862904511 + 77 * (1 + 0.00457763671875 * (39.184 - 25)) * (1 + 0.5 * (3.319 - 3.3)),
              0.03);  // there with Ta and Vdd rounded
}

TEST_F(Mlx90640Example, CompensatesThePixelSignal) {
  Conditions conditions;
  ASSERT_TRUE(calculate_conditions(calibration_, dump_.subpages[0], conditions));
  const PixelSignal signal = pixel_signal(calibration_, conditions, dump_.subpages[0], kExamplePixel, 1.0);
  EXPECT_NEAR(signal.compensated, 700.882495690877, 1e-3);
  // The datasheet subtracts its value for the compensation pixel of subpage 1
  // (21.63, see above), although its formula takes subpage 0 for this pixel
  // in chess pattern mode, as here: 700.882 - 25.667.
  EXPECT_NEAR(signal.v_ir, 700.882495690877 - 25.6666575059956, 2e-3);
  EXPECT_NEAR(signal.alpha, 1.1876487360496e-07, 1e-12);  // Ta rounded there
}

// Section 11.2.2.9 with the datasheet's own numbers: To = 80.36 °C.
TEST_F(Mlx90640Example, CalculatesTheObjectTemperature) {
  PixelSignal signal;
  signal.v_ir = 679.250909123826;
  signal.alpha = 1.1876487360496e-07;
  const double ta = 39.184;
  EXPECT_NEAR(basic_temperature(calibration_, signal, ta, ta - kReflectedBelowTa, 1.0), 80.363312506592,
              0.002);
}

TEST_F(Mlx90640Example, ExtendedRangesAgreeWithTheBasicRangeAtItsEdges) {
  PixelSignal signal;
  signal.alpha = 1.1876487360496e-07;
  for (double v_ir : {50.0, 679.25, 3000.0, 6000.0, 12000.0}) {
    signal.v_ir = v_ir;
    const double basic = basic_temperature(calibration_, signal, 39.184, 31.184, 1.0);
    const double extended = object_temperature(calibration_, signal, 39.184, 31.184, 1.0);
    if (basic > 0.0 && basic < 160.0) {
      EXPECT_NEAR(extended, basic, 0.5) << "V_IR " << v_ir;
    }
    EXPECT_TRUE(std::isfinite(extended)) << "V_IR " << v_ir;
  }
  // Rising signal, rising temperature, also across CT3 and CT4.
  double last = -300.0;
  for (int step = 0; step < 160; ++step) {
    signal.v_ir = 250.0 * step;
    const double to = object_temperature(calibration_, signal, 39.184, 31.184, 1.0);
    EXPECT_GT(to, last) << "V_IR " << signal.v_ir;
    last = to;
  }
  EXPECT_GT(last, 320.0);
}

TEST_F(Mlx90640Example, CalculatesTheWholeSubpage) {
  std::array<float, kPixels> celsius{};
  celsius.fill(-1000.0F);
  ASSERT_TRUE(calculate_subpage(calibration_, dump_.subpages[0], 1.0, celsius));
  // Subpage 0 with its own compensation pixel: 80.2 °C rather than the
  // datasheet's 80.36 (see CompensatesThePixelSignal). The other pixels have
  // the same reading but other row and column corrections.
  EXPECT_NEAR(celsius[kExamplePixel], 80.216, 0.02);
  for (std::size_t p = 0; p < kPixels; ++p) {
    if (chess_pattern(p) == 1) {
      EXPECT_EQ(celsius[p], -1000.0F) << "pixel " << p << " belongs to subpage 1";
    } else {
      EXPECT_TRUE(std::isfinite(celsius[p])) << "pixel " << p;
    }
  }
  ASSERT_TRUE(calculate_subpage(calibration_, dump_.subpages[1], 1.0, celsius));
  for (float value : celsius) {
    ASSERT_TRUE(std::isfinite(value));
    EXPECT_GT(value, 40.0F);
    EXPECT_LT(value, 250.0F);
  }
}

TEST_F(Mlx90640Example, BrokenPixelIsNotANumber) {
  dump_.eeprom[0x2440 + kExamplePixel - kEepromAddress] = 0;
  calibration_ = extract_calibration(dump_.eeprom);
  EXPECT_TRUE(calibration_.broken[kExamplePixel]);
  std::array<float, kPixels> celsius{};
  ASSERT_TRUE(calculate_subpage(calibration_, dump_.subpages[0], 1.0, celsius));
  EXPECT_TRUE(std::isnan(celsius[kExamplePixel]));
  EXPECT_TRUE(std::isfinite(celsius[kExamplePixel + 2]));
}

TEST_F(Mlx90640Example, RejectsASubpageWithoutGain) {
  dump_.subpages[0].ram[0x070A - kRamAddress] = 0;
  std::array<float, kPixels> celsius{};
  celsius.fill(1.0F);
  EXPECT_FALSE(calculate_subpage(calibration_, dump_.subpages[0], 1.0, celsius));
  EXPECT_EQ(celsius[0], 1.0F);
}

TEST(Mlx90640, ChessPatternAlternatesByRowAndColumn) {
  EXPECT_EQ(chess_pattern(0), 0);    // row 1, column 1 in the datasheet
  EXPECT_EQ(chess_pattern(1), 1);
  EXPECT_EQ(chess_pattern(31), 1);
  EXPECT_EQ(chess_pattern(32), 1);   // row 2, column 1
  EXPECT_EQ(chess_pattern(33), 0);
  EXPECT_EQ(chess_pattern(367), 0);  // row 12, column 16
  EXPECT_EQ(chess_pattern(kPixels - 1), 0);
}

}  // namespace
