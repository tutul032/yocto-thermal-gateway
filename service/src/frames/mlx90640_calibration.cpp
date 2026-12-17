#include "frames/mlx90640_calibration.hpp"

#include <cmath>
#include <limits>

namespace gateway::mlx90640 {
namespace {

constexpr double kKelvin = 273.15;
constexpr double kTa0 = 25.0;   // °C, reference of the Ta coefficients
constexpr double kVdd0 = 3.3;   // V, reference of the Vdd coefficients

// RAM offsets of the auxiliary data (section 10.7.2), from 0x0400.
constexpr std::size_t kVbe = 0x0700 - kRamAddress;
constexpr std::size_t kCpSubpage0 = 0x0708 - kRamAddress;
constexpr std::size_t kGain = 0x070A - kRamAddress;
constexpr std::size_t kPtat = 0x0720 - kRamAddress;
constexpr std::size_t kCpSubpage1 = 0x0728 - kRamAddress;
constexpr std::size_t kVdd = 0x072A - kRamAddress;

// The bits of `word` selected by `mask`, shifted down.
unsigned field(std::uint16_t word, unsigned mask) {
  unsigned shift = 0;
  while (((mask >> shift) & 1U) == 0) {
    ++shift;
  }
  return (word & mask) >> shift;
}

// The same as two's complement of `bits` bits.
int signed_field(std::uint16_t word, unsigned mask) {
  const unsigned value = field(word, mask);
  unsigned bits = 0;
  for (unsigned m = mask; m != 0; m &= m - 1) {
    ++bits;
  }
  const unsigned sign = 1U << (bits - 1);
  return (value & sign) != 0 ? static_cast<int>(value) - static_cast<int>(sign << 1U)
                             : static_cast<int>(value);
}

int signed_word(std::uint16_t word) { return signed_field(word, 0xFFFF); }

double power2(int exponent) { return std::ldexp(1.0, exponent); }

std::uint16_t ee(const Eeprom& eeprom, std::uint16_t address) {
  return eeprom[address - kEepromAddress];
}

// 4 bit signed value number `index` (0-based) of a table that starts at
// `address` with four values per word, the first in the lowest bits.
int nibble(const Eeprom& eeprom, std::uint16_t address, std::size_t index) {
  const auto word = ee(eeprom, static_cast<std::uint16_t>(address + index / 4));
  return signed_field(word, 0xFU << (4 * (index % 4)));
}

// Rows and columns count from 1 in the datasheet: "odd" there is even here.
bool odd_row(std::size_t pixel) { return (pixel / kColumns) % 2 == 0; }
bool odd_column(std::size_t pixel) { return (pixel % kColumns) % 2 == 0; }

void extract_pixels(const Eeprom& eeprom, Calibration& c) {
  const std::uint16_t occ_scales = ee(eeprom, 0x2410);
  const int occ_row_scale = static_cast<int>(field(occ_scales, 0x0F00));
  const int occ_column_scale = static_cast<int>(field(occ_scales, 0x00F0));
  const int occ_remnant_scale = static_cast<int>(field(occ_scales, 0x000F));
  const int offset_average = signed_word(ee(eeprom, 0x2411));

  const std::uint16_t acc_scales = ee(eeprom, 0x2420);
  const int alpha_scale = static_cast<int>(field(acc_scales, 0xF000)) + 30;
  const int acc_row_scale = static_cast<int>(field(acc_scales, 0x0F00));
  const int acc_column_scale = static_cast<int>(field(acc_scales, 0x00F0));
  const int acc_remnant_scale = static_cast<int>(field(acc_scales, 0x000F));
  const auto alpha_reference = static_cast<double>(ee(eeprom, 0x2421));

  const std::uint16_t scales = ee(eeprom, 0x2438);
  const int kv_scale = static_cast<int>(field(scales, 0x0F00));
  const int kta_scale_1 = static_cast<int>(field(scales, 0x00F0)) + 8;
  const int kta_scale_2 = static_cast<int>(field(scales, 0x000F));

  for (std::size_t p = 0; p < kPixels; ++p) {
    const std::size_t row = p / kColumns;
    const std::size_t column = p % kColumns;
    const std::uint16_t word = eeprom[0x40 + p];
    c.broken[p] = word == 0;
    c.outlier[p] = (word & 1U) != 0;

    c.offset[p] = offset_average + nibble(eeprom, 0x2412, row) * power2(occ_row_scale) +
                  nibble(eeprom, 0x2418, column) * power2(occ_column_scale) +
                  signed_field(word, 0xFC00) * power2(occ_remnant_scale);

    c.alpha[p] = (alpha_reference + nibble(eeprom, 0x2422, row) * power2(acc_row_scale) +
                  nibble(eeprom, 0x2428, column) * power2(acc_column_scale) +
                  signed_field(word, 0x03F0) * power2(acc_remnant_scale)) /
                 power2(alpha_scale);

    // Average Kta and Kv by odd and even row and column (11.1.5, 11.1.6).
    const std::uint16_t kta_word = ee(eeprom, odd_column(p) ? 0x2436 : 0x2437);
    const int kta_rc = signed_field(kta_word, odd_row(p) ? 0xFF00 : 0x00FF);
    c.kta[p] = (kta_rc + signed_field(word, 0x000E) * power2(kta_scale_2)) / power2(kta_scale_1);

    const unsigned kv_mask = odd_row(p) ? (odd_column(p) ? 0xF000 : 0x00F0)
                                        : (odd_column(p) ? 0x0F00 : 0x000F);
    c.kv[p] = signed_field(ee(eeprom, 0x2434), kv_mask) / power2(kv_scale);
  }

  // Compensation pixel (11.1.12 to 11.1.15)
  const std::uint16_t cp_alpha = ee(eeprom, 0x2439);
  c.cp_alpha[0] = field(cp_alpha, 0x03FF) / power2(static_cast<int>(field(acc_scales, 0xF000)) + 27);
  c.cp_alpha[1] = c.cp_alpha[0] * (1.0 + signed_field(cp_alpha, 0xFC00) / power2(7));
  const std::uint16_t cp_offset = ee(eeprom, 0x243A);
  c.cp_offset[0] = signed_field(cp_offset, 0x03FF);
  c.cp_offset[1] = c.cp_offset[0] + signed_field(cp_offset, 0xFC00);
  const std::uint16_t cp_k = ee(eeprom, 0x243B);
  c.cp_kv = signed_field(cp_k, 0xFF00) / power2(kv_scale);
  c.cp_kta = signed_field(cp_k, 0x00FF) / power2(kta_scale_1);
}

void extract_ranges(const Eeprom& eeprom, Calibration& c) {
  const std::uint16_t ct = ee(eeprom, 0x243F);
  const auto step = static_cast<double>(field(ct, 0x3000) * 10);
  const double ct3 = field(ct, 0x00F0) * step;
  const double ct4 = field(ct, 0x0F00) * step + ct3;
  c.ct = {-40.0, 0.0, ct3, ct4};

  const int ks_to_scale = static_cast<int>(field(ct, 0x000F)) + 8;
  const std::uint16_t ks_to_12 = ee(eeprom, 0x243D);
  const std::uint16_t ks_to_34 = ee(eeprom, 0x243E);
  c.ks_to = {signed_field(ks_to_12, 0x00FF) / power2(ks_to_scale),
             signed_field(ks_to_12, 0xFF00) / power2(ks_to_scale),
             signed_field(ks_to_34, 0x00FF) / power2(ks_to_scale),
             signed_field(ks_to_34, 0xFF00) / power2(ks_to_scale)};

  // 11.1.11
  c.alpha_corr[0] = 1.0 / (1.0 + c.ks_to[0] * (c.ct[1] - c.ct[0]));
  c.alpha_corr[1] = 1.0;
  c.alpha_corr[2] = 1.0 + c.ks_to[1] * (c.ct[2] - c.ct[1]);
  c.alpha_corr[3] = c.alpha_corr[2] * (1.0 + c.ks_to[2] * (c.ct[3] - c.ct[2]));
}

double fourth_root(double value) { return std::sqrt(std::sqrt(value)); }

// Signal of the surroundings that the object reflects, in K^4 (11.2.2.9).
double ta_r(double ta, double tr, double emissivity) {
  const double tr_k4 = std::pow(tr + kKelvin, 4);
  const double ta_k4 = std::pow(ta + kKelvin, 4);
  return tr_k4 - (tr_k4 - ta_k4) / emissivity;
}

}  // namespace

Calibration extract_calibration(const Eeprom& eeprom) {
  Calibration c;

  // Vdd (11.1.1)
  const std::uint16_t vdd = ee(eeprom, 0x2433);
  c.k_vdd = signed_field(vdd, 0xFF00) * 32.0;
  c.vdd_25 = (static_cast<double>(field(vdd, 0x00FF)) - 256.0) * 32.0 - 8192.0;

  // Ta (11.1.2)
  const std::uint16_t ptat = ee(eeprom, 0x2432);
  c.kv_ptat = signed_field(ptat, 0xFC00) / power2(12);
  c.kt_ptat = signed_field(ptat, 0x03FF) / power2(3);
  c.v_ptat_25 = signed_word(ee(eeprom, 0x2431));
  c.alpha_ptat = field(ee(eeprom, 0x2410), 0xF000) / power2(2) + 8.0;

  c.resolution = static_cast<int>(field(ee(eeprom, 0x2438), 0x3000));
  c.gain = signed_word(ee(eeprom, 0x2430));

  const std::uint16_t ks_ta_tgc = ee(eeprom, 0x243C);
  c.ks_ta = signed_field(ks_ta_tgc, 0xFF00) / power2(13);
  c.tgc = signed_field(ks_ta_tgc, 0x00FF) / power2(5);

  extract_ranges(eeprom, c);
  extract_pixels(eeprom, c);
  return c;
}

bool calculate_conditions(const Calibration& calibration, const Subpage& subpage,
                          Conditions& conditions) {
  const auto& ram = subpage.ram;
  const int gain_ram = signed_word(ram[kGain]);
  if (gain_ram == 0 || calibration.k_vdd == 0.0 || calibration.kt_ptat == 0.0) {
    return false;
  }

  // Resolution (11.2.2.1): the Vdd data depends on the ADC resolution set now.
  const auto resolution_now = static_cast<int>(field(subpage.control, 0x0C00));
  const double resolution_corr = power2(calibration.resolution) / power2(resolution_now);

  // Vdd (11.2.2.2)
  const double delta_v =
      (resolution_corr * signed_word(ram[kVdd]) - calibration.vdd_25) / calibration.k_vdd;
  conditions.vdd = delta_v + kVdd0;

  // Ta (11.2.2.3)
  const double v_ptat = signed_word(ram[kPtat]);
  const double v_be = signed_word(ram[kVbe]);
  const double v_ptat_art = v_ptat / (v_ptat * calibration.alpha_ptat + v_be) * power2(18);
  conditions.ta = (v_ptat_art / (1.0 + calibration.kv_ptat * delta_v) - calibration.v_ptat_25) /
                      calibration.kt_ptat +
                  kTa0;

  // Gain (11.2.2.4), compensation pixels (11.2.2.6)
  conditions.k_gain = calibration.gain / gain_ram;
  const double ta_vdd_factor = (1.0 + calibration.cp_kta * (conditions.ta - kTa0)) *
                               (1.0 + calibration.cp_kv * (conditions.vdd - kVdd0));
  const std::array<std::uint16_t, 2> cp_raw = {ram[kCpSubpage0], ram[kCpSubpage1]};
  for (std::size_t s = 0; s < 2; ++s) {
    conditions.cp[s] = signed_word(cp_raw[s]) * conditions.k_gain -
                       calibration.cp_offset[s] * ta_vdd_factor;
  }
  return std::isfinite(conditions.vdd) && std::isfinite(conditions.ta);
}

int chess_pattern(std::size_t pixel) {
  const auto row = static_cast<int>(pixel / kColumns);
  const auto column = static_cast<int>(pixel % kColumns);
  return (row % 2) ^ (column % 2);
}

PixelSignal pixel_signal(const Calibration& calibration, const Conditions& conditions,
                         const Subpage& subpage, std::size_t pixel, double emissivity) {
  PixelSignal signal;
  // Gain, offset, Ta and Vdd (11.2.2.5)
  const double gain_compensated = signed_word(subpage.ram[pixel]) * conditions.k_gain;
  signal.compensated = gain_compensated - calibration.offset[pixel] *
                                              (1.0 + calibration.kta[pixel] * (conditions.ta - kTa0)) *
                                              (1.0 + calibration.kv[pixel] * (conditions.vdd - kVdd0));

  // Emissivity (11.2.2.5.4), then the gradient with the compensation pixel of
  // the same pattern (11.2.2.7, 11.2.2.8).
  const auto pattern = static_cast<std::size_t>(chess_pattern(pixel));
  signal.v_ir = signal.compensated / emissivity - calibration.tgc * conditions.cp[pattern];
  signal.alpha = (calibration.alpha[pixel] - calibration.tgc * calibration.cp_alpha[pattern]) *
                 (1.0 + calibration.ks_ta * (conditions.ta - kTa0));
  return signal;
}

double basic_temperature(const Calibration& calibration, const PixelSignal& signal, double ta,
                         double tr, double emissivity) {
  const double ks_to2 = calibration.ks_to[1];
  const double ta_r4 = ta_r(ta, tr, emissivity);
  const double alpha = signal.alpha;
  const double sx =
      ks_to2 * fourth_root(alpha * alpha * alpha * signal.v_ir + alpha * alpha * alpha * alpha * ta_r4);
  return fourth_root(signal.v_ir / (alpha * (1.0 - ks_to2 * kKelvin) + sx) + ta_r4) - kKelvin;
}

double object_temperature(const Calibration& calibration, const PixelSignal& signal, double ta,
                          double tr, double emissivity) {
  const double to = basic_temperature(calibration, signal, ta, tr, emissivity);
  std::size_t range = 3;
  if (to < calibration.ct[1]) {
    range = 0;
  } else if (to < calibration.ct[2]) {
    range = 1;
  } else if (to < calibration.ct[3]) {
    range = 2;
  }
  const double sensitivity = signal.alpha * calibration.alpha_corr[range] *
                             (1.0 + calibration.ks_to[range] * (to - calibration.ct[range]));
  return fourth_root(signal.v_ir / sensitivity + ta_r(ta, tr, emissivity)) - kKelvin;
}

bool calculate_subpage(const Calibration& calibration, const Subpage& subpage, double emissivity,
                       std::array<float, kPixels>& celsius) {
  Conditions conditions;
  if (!calculate_conditions(calibration, subpage, conditions)) {
    return false;
  }
  const double tr = conditions.ta - kReflectedBelowTa;
  for (std::size_t p = 0; p < kPixels; ++p) {
    if (chess_pattern(p) != subpage.number) {
      continue;
    }
    if (calibration.broken[p]) {
      celsius[p] = std::numeric_limits<float>::quiet_NaN();
      continue;
    }
    const PixelSignal signal = pixel_signal(calibration, conditions, subpage, p, emissivity);
    // NaN if the data is far off, e.g. a negative fourth power.
    celsius[p] = static_cast<float>(object_temperature(calibration, signal, conditions.ta, tr, emissivity));
  }
  return true;
}

}  // namespace gateway::mlx90640
