#include "test_framework.h"
#include "util/utf8.h"

int main() {
  using namespace yunhan;
  YH_EXPECT_EQ(utf8_length(""), std::size_t{0});
  YH_EXPECT_EQ(utf8_length("abc"), std::size_t{3});
  YH_EXPECT_EQ(utf8_length("你好"), std::size_t{2});
  auto parts = utf8_split("你好a");
  YH_EXPECT_EQ(parts.size(), std::size_t{3});
  YH_EXPECT_EQ(parts[0], std::string_view("你"));
  YH_EXPECT_EQ(parts[1], std::string_view("好"));
  YH_EXPECT_EQ(parts[2], std::string_view("a"));
  // 4 字节码点与非法前导字节按 1 字节兜底
  YH_EXPECT_EQ(utf8_length("😀"), std::size_t{1});
  YH_EXPECT_EQ(utf8_length("\xF8"), std::size_t{1});
  auto emoji = utf8_split("😀");
  YH_EXPECT_EQ(emoji.size(), std::size_t{1});
  YH_EXPECT_EQ(emoji[0], std::string_view("😀"));
  return yunhan::test::summary("utf8");
}
