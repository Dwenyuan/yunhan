#include "utf8.h"

namespace yunhan {

std::size_t utf8_codepoint_length(unsigned char lead) noexcept {
  if ((lead & 0x80u) == 0) return 1;
  if ((lead & 0xE0u) == 0xC0u) return 2;
  if ((lead & 0xF0u) == 0xE0u) return 3;
  if ((lead & 0xF8u) == 0xF0u) return 4;
  return 1;
}

std::size_t utf8_length(std::string_view text) noexcept {
  std::size_t count = 0;
  std::size_t i = 0;
  while (i < text.size()) {
    std::size_t len = utf8_codepoint_length(static_cast<unsigned char>(text[i]));
    if (i + len > text.size()) len = 1;
    ++count;
    i += len;
  }
  return count;
}

std::vector<std::string_view> utf8_split(std::string_view text) {
  std::vector<std::string_view> result;
  std::size_t i = 0;
  while (i < text.size()) {
    std::size_t len = utf8_codepoint_length(static_cast<unsigned char>(text[i]));
    if (i + len > text.size()) len = 1;
    result.emplace_back(text.substr(i, len));
    i += len;
  }
  return result;
}

}  // namespace yunhan
