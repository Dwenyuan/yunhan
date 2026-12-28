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
  return yunhan::test::summary("utf8");
}
