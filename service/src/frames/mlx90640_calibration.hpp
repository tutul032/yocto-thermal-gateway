#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Calibration and temperature calculation of the Melexis MLX90640, as in its
// datasheet (revision 13, section 11). Pure functions on register contents, so
// that they can be tested without the sensor.
//
// Pixels are numbered from 0, row by row from the top left. The datasheet
// numbers rows and columns from 1: its pixel (12, 16) is pixel 367 here.
namespace gateway::mlx90640 {

inline constexpr std::size_t kColumns = 32;
inline constexpr std::size_t kRows = 24;
inline constexpr std::size_t kPixels = kColumns * kRows;

inline constexpr std::uint16_t kEepromAddress = 0x2400;
inline constexpr std::size_t kEepromWords = 832;  // 0x2400 to 0x273F
inline constexpr std::uint16_t kRamAddress = 0x0400;
inline constexpr std::size_t kRamWords = 832;  // 768 pixels, then auxiliary data
inline constexpr std::uint16_t kStatusRegister = 0x8000;
inline constexpr std::uint16_t kControlRegister = 0x800D;

using Eeprom = std::array<std::uint16_t, kEepromWords>;
using Ram = std::array<std::uint16_t, kRamWords>;

// One measured subpage: the RAM after "new data available", and the registers
// that tell how it was measured.
struct Subpage {
  Ram ram{};
  std::uint16_t control{0};  // control register 1, 0x800D
  int number{0};             // 0 or 1: status register 0x8000, bit 0
};

// Parameters restored from the EEPROM once after power-up (section 11.1).
struct Calibration {
  // Supply voltage and ambient temperature
  double k_vdd{0};
  double vdd_25{0};
  double kv_ptat{0};
  double kt_ptat{0};
  double v_ptat_25{0};
  double alpha_ptat{0};
  int resolution{0};  // ADC resolution at calibration, 0x2438 bits 13:12

  double gain{0};
  double ks_ta{0};
  double tgc{0};

  // Object temperature ranges 1 to 4 at index 0 to 3: corner temperature,
  // slope and sensitivity correction.
  std::array<double, 4> ct{};
  std::array<double, 4> ks_to{};
  std::array<double, 4> alpha_corr{};

  // Compensation pixel of subpage 0 and 1
  std::array<double, 2> cp_alpha{};
  std::array<double, 2> cp_offset{};
  double cp_kv{0};
  double cp_kta{0};

  std::array<double, kPixels> offset{};
  std::array<double, kPixels> alpha{};
  std::array<double, kPixels> kta{};
  std::array<double, kPixels> kv{};
  std::array<bool, kPixels> broken{};   // all calibration bits 0: no valid result
  std::array<bool, kPixels> outlier{};  // outside the calibration specification
};

[[nodiscard]] Calibration extract_calibration(const Eeprom& eeprom);

// Common for all pixels of one subpage (sections 11.2.2.1 to 11.2.2.6).
struct Conditions {
  double vdd{0};     // V
  double ta{0};      // °C, temperature of the sensor
  double k_gain{0};
  std::array<double, 2> cp{};  // compensated signal of the compensation pixels
};

// Returns false if the data cannot be from a working sensor, e.g. a gain of 0.
[[nodiscard]] bool calculate_conditions(const Calibration& calibration, const Subpage& subpage,
                                        Conditions& conditions);

// The subpage that measures this pixel in chess pattern mode (section 11.2.2.7).
[[nodiscard]] int chess_pattern(std::size_t pixel);

struct PixelSignal {
  double compensated{0};  // after gain, offset, Ta and Vdd (11.2.2.5.3)
  double v_ir{0};         // after emissivity and gradient (11.2.2.7)
  double alpha{0};        // sensitivity, compensated (11.2.2.8)
};

[[nodiscard]] PixelSignal pixel_signal(const Calibration& calibration, const Conditions& conditions,
                                       const Subpage& subpage, std::size_t pixel, double emissivity);

// Object temperature in °C for the basic range 0 °C to CT3 (11.2.2.9). `tr` is
// the temperature of the surroundings that the object reflects.
[[nodiscard]] double basic_temperature(const Calibration& calibration, const PixelSignal& signal,
                                       double ta, double tr, double emissivity);

// Object temperature in °C over all four ranges (11.2.2.9.1).
[[nodiscard]] double object_temperature(const Calibration& calibration, const PixelSignal& signal,
                                        double ta, double tr, double emissivity);

// The datasheet's estimate of the reflected temperature without a measurement.
inline constexpr double kReflectedBelowTa = 8.0;

// Writes the temperatures of the pixels measured in `subpage` to `celsius` and
// leaves the others. A broken pixel becomes NaN. Returns false, and changes
// nothing, if the subpage is not usable (see calculate_conditions).
[[nodiscard]] bool calculate_subpage(const Calibration& calibration, const Subpage& subpage,
                                     double emissivity, std::array<float, kPixels>& celsius);

}  // namespace gateway::mlx90640
