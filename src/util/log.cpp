#include "log.h"

#include <atomic>
#include <cstdio>

namespace yunhan {
namespace {
std::atomic<bool> g_debug_enabled{false};
}  // namespace

void set_debug_enabled(bool enabled) noexcept { g_debug_enabled.store(enabled); }

bool debug_enabled() noexcept { return g_debug_enabled.load(); }

void log_event(const char* event) noexcept {
  if (!g_debug_enabled.load() || event == nullptr) {
    return;
  }
  std::fprintf(stderr, "[yunhan] %s\n", event);
}

}  // namespace yunhan
