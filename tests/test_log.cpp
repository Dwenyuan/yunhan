#include <unistd.h>

#include <cstdio>
#include <functional>
#include <string>

#include "test_framework.h"
#include "util/log.h"

namespace {

std::string capture_stderr(const std::function<void()>& fn) {
  std::fflush(stderr);
  const int saved = dup(fileno(stderr));
  FILE* tmp = std::tmpfile();
  if (tmp == nullptr) return {};
  dup2(fileno(tmp), fileno(stderr));
  fn();
  std::fflush(stderr);
  dup2(saved, fileno(stderr));
  close(saved);
  std::fseek(tmp, 0, SEEK_SET);
  char buffer[512];
  const std::size_t n = std::fread(buffer, 1, sizeof(buffer), tmp);
  std::fclose(tmp);
  return std::string(buffer, n);
}

}  // namespace

int main() {
  yunhan::set_debug_enabled(false);
  YH_EXPECT_TRUE(!yunhan::debug_enabled());
  auto empty_out = capture_stderr([]() { yunhan::log_event("hidden"); });
  YH_EXPECT_TRUE(empty_out.empty());

  yunhan::set_debug_enabled(true);
  YH_EXPECT_TRUE(yunhan::debug_enabled());
  auto out = capture_stderr([]() { yunhan::log_event("event_a"); });
  YH_EXPECT_EQ(out, std::string("[yunhan] event_a\n"));
  auto null_out = capture_stderr([]() { yunhan::log_event(nullptr); });
  YH_EXPECT_TRUE(null_out.empty());

  yunhan::set_debug_enabled(false);
  auto off_out = capture_stderr([]() { yunhan::log_event("event_b"); });
  YH_EXPECT_TRUE(off_out.empty());
  return yunhan::test::summary("log");
}
