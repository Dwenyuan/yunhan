#include <string_view>

#include "test_framework.h"
#include "version.h"

int main() {
  YH_EXPECT_TRUE(!yunhan::version().empty());
  YH_EXPECT_EQ(yunhan::version(), std::string_view("0.1.0"));
  return yunhan::test::summary("version");
}
