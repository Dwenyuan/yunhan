#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "dict/dictionary_service.h"
#include "engine/state_machine.h"

namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

long read_status_kb(const char* key) {
  std::ifstream in("/proc/self/status");
  std::string line;
  const std::string prefix = std::string(key) + ":";
  while (std::getline(in, line)) {
    if (line.compare(0, prefix.size(), prefix) == 0) {
      return std::strtol(line.c_str() + prefix.size(), nullptr, 10);
    }
  }
  return 0;
}

double percentile(std::vector<double> values, double p) {
  if (values.empty()) return 0.0;
  std::sort(values.begin(), values.end());
  const std::size_t idx = static_cast<std::size_t>(
      std::ceil(p * static_cast<double>(values.size()))) - 1;
  return values[std::min(idx, values.size() - 1)];
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path db_path =
      argc > 1 ? std::filesystem::path(argv[1])
               : std::filesystem::path("build/dict/yunhan.db");
  if (!std::filesystem::exists(db_path)) {
    std::fprintf(stderr, "skip: dictionary not found: %s\n", db_path.c_str());
    return 0;
  }

  const auto user_db = std::filesystem::temp_directory_path() /
                       ("yunhan_bench_user_" + std::to_string(getpid()) + ".db");
  std::filesystem::remove(user_db);

  yunhan::DictionaryService service(db_path, user_db);

  // 首次懒加载耗时
  const auto load_start = Clock::now();
  const bool loaded = service.ensure_loaded();
  const double load_ms = elapsed_ms(load_start);
  if (!loaded) {
    std::fprintf(stderr, "failed to load dictionary: %s\n", db_path.c_str());
    return 1;
  }
  const long rss_after_load_kb = read_status_kb("VmRSS");

  yunhan::StateMachine sm(service);
  yunhan::Settings cfg;
  auto commit = [](std::string) {};

  auto press = [&](uint32_t keysym, uint32_t unicode = 0) {
    yunhan::KeyEvent ev;
    ev.type = yunhan::KeyEventType::Press;
    ev.keysym = keysym;
    ev.unicode = unicode != 0 ? unicode : keysym;
    return sm.on_key(ev, cfg, commit);
  };

  const std::vector<std::vector<uint32_t>> sequences = {
      {'w', 'q', 'i', 'y', ' '},
      {'w', 'q', 'i', ' ', 0},
      {'n', 'i', 'h', 'a', 'o', ' '},
      {'n', 'i', 'h', ' ', 0},
      {'z', 'h', 'o', 'n', 'g', 'g', 'u', 'o', ' '},
      {'a', ' ', 0, 0},
      {'\'', 'n', 'i', ' ', 0},
      {'w', 'q', yunhan::ks::kDown, ' ', 0},
  };

  // warm-up
  for (int i = 0; i < 3; ++i) {
    for (const auto& seq : sequences) {
      for (uint32_t k : seq) {
        if (k != 0) press(k);
      }
      press(yunhan::ks::kEscape);
    }
  }

  std::vector<double> latencies_ms;
  constexpr int kIterations = 150;  // ~1000+ key samples
  latencies_ms.reserve(kIterations * 16);
  for (int i = 0; i < kIterations; ++i) {
    for (const auto& seq : sequences) {
      for (uint32_t k : seq) {
        if (k == 0) continue;
        const auto start = Clock::now();
        press(k);
        latencies_ms.push_back(elapsed_ms(start));
      }
      press(yunhan::ks::kEscape);
    }
  }
  const long rss_after_bench_kb = read_status_kb("VmRSS");
  const long hwm_kb = read_status_kb("VmHWM");

  service.flush_user_dict();
  std::filesystem::remove(user_db);

  const double p50 = percentile(latencies_ms, 0.50);
  const double p95 = percentile(latencies_ms, 0.95);
  const double p99 = percentile(latencies_ms, 0.99);
  const double max_ms = *std::max_element(latencies_ms.begin(), latencies_ms.end());

  std::printf("db=%s\n", db_path.c_str());
  std::printf("samples=%zu\n", latencies_ms.size());
  std::printf("first_load_ms=%.2f\n", load_ms);
  std::printf("p50_ms=%.3f\n", p50);
  std::printf("p95_ms=%.3f\n", p95);
  std::printf("p99_ms=%.3f\n", p99);
  std::printf("max_ms=%.3f\n", max_ms);
  std::printf("rss_after_load_mb=%.1f\n", rss_after_load_kb / 1024.0);
  std::printf("rss_after_bench_mb=%.1f\n", rss_after_bench_kb / 1024.0);
  std::printf("rss_peak_mb=%.1f\n", hwm_kb / 1024.0);

  // NFR-1 / NFR-2 阈值检查
  bool ok = true;
  if (p95 > 10.0) {
    std::fprintf(stderr, "FAIL: p95 %.3f ms > 10 ms\n", p95);
    ok = false;
  }
  if (hwm_kb / 1024.0 > 100.0) {
    std::fprintf(stderr, "FAIL: peak RSS %.1f MB > 100 MB\n", hwm_kb / 1024.0);
    ok = false;
  }
  return ok ? 0 : 1;
}
