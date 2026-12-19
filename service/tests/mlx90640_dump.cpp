#include "mlx90640_dump.hpp"

#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace gateway::test {
namespace {

std::uint16_t to_word(const std::string& text) {
  std::size_t used = 0;
  const unsigned long value = std::stoul(text, &used, 16);
  if (used != text.size() || value > 0xFFFF) {
    throw std::runtime_error("not a 16-bit word: " + text);
  }
  return static_cast<std::uint16_t>(value);
}

}  // namespace

Mlx90640Dump load_mlx90640_dump(const std::string& path) {
  std::ifstream file{path};
  if (!file) {
    throw std::runtime_error("cannot open " + path);
  }
  Mlx90640Dump dump;
  std::uint16_t* target = nullptr;
  std::size_t count = 0;
  std::size_t capacity = 0;
  bool have_eeprom = false;
  std::string line;
  while (std::getline(file, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    std::istringstream words{line};
    std::string first;
    words >> first;
    if (first == "eeprom" || first == "subpage") {
      if (count != capacity) {
        throw std::runtime_error("a block is short: " + std::to_string(count) + " words");
      }
      if (first == "eeprom") {
        target = dump.eeprom.data();
        capacity = dump.eeprom.size();
        have_eeprom = true;
      } else {
        std::string control_word;
        std::string control;
        auto& subpage = dump.subpages.emplace_back();
        if (!(words >> subpage.number >> control_word >> control) || control_word != "control") {
          throw std::runtime_error("bad line: " + line);
        }
        subpage.control = to_word(control);
        target = subpage.ram.data();
        capacity = subpage.ram.size();
      }
      count = 0;
      continue;
    }
    for (std::string word = first; !word.empty(); word.clear(), words >> word) {
      if (target == nullptr || count == capacity) {
        throw std::runtime_error("too many words");
      }
      target[count++] = to_word(word);
    }
  }
  if (!have_eeprom || count != capacity) {
    throw std::runtime_error("incomplete dump: " + path);
  }
  return dump;
}

}  // namespace gateway::test
