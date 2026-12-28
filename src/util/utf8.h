#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace yunhan {

// 返回首字节对应的 UTF-8 序列长度（非法字节按 1 处理）。
std::size_t utf8_codepoint_length(unsigned char lead) noexcept;

// 字符（Unicode 码点）个数。
std::size_t utf8_length(std::string_view text) noexcept;

// 按 UTF-8 字符切分（每个元素为原字符串视图，非法字节按单字节元素保留）。
std::vector<std::string_view> utf8_split(std::string_view text);

}  // namespace yunhan
