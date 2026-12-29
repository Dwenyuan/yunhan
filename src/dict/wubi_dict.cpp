#include "wubi_dict.h"

#include <sqlite3.h>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace yunhan {
namespace {

constexpr std::size_t kMaxPrefixResults = 80;
constexpr std::size_t kMaxTotalResults = 100;

void set_error(std::string* error, const std::string& message) {
  if (error != nullptr) {
    *error = message;
  }
}

bool valid_wubi_prefix(std::string_view prefix) {
  if (prefix.empty() || prefix.size() > 4) {
    return false;
  }
  for (char c : prefix) {
    if (c < 'a' || c > 'y') {
      return false;
    }
  }
  return true;
}

bool code_better_for_annotation(std::string_view candidate_code,
                                int32_t candidate_weight,
                                std::string_view current_code,
                                int32_t current_weight) {
  const bool cand_full = candidate_code.size() == 4;
  const bool cur_full = current_code.size() == 4;
  if (candidate_code.empty()) return false;
  if (current_code.empty()) return true;
  return std::tuple(cand_full, candidate_code.size(), candidate_weight) >
         std::tuple(cur_full, current_code.size(), current_weight);
}

}  // namespace

bool WubiDict::load(sqlite3* db, std::string* error) {
  entries_.clear();
  text_code_.clear();
  sqlite3_stmt* stmt = nullptr;
  const char* sql = "SELECT code, text, weight, freq FROM wubi_entries ORDER BY code, text";
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    set_error(error, sqlite3_errmsg(db));
    return false;
  }
  std::unordered_map<std::string, int32_t> text_weights;
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    const auto* code_text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    const auto* word_text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
    if (code_text == nullptr || word_text == nullptr) {
      continue;
    }
    WubiEntry entry;
    entry.code = code_text;
    entry.text = word_text;
    entry.weight = sqlite3_column_int(stmt, 2);
    entry.freq = sqlite3_column_int(stmt, 3);
    entries_.push_back(std::move(entry));
  }
  sqlite3_finalize(stmt);

  std::sort(entries_.begin(), entries_.end(), [](const WubiEntry& a, const WubiEntry& b) {
    return a.code != b.code ? a.code < b.code : a.text < b.text;
  });

  for (const auto& entry : entries_) {
    const auto it = text_code_.find(entry.text);
    if (it == text_code_.end()) {
      text_code_.emplace(entry.text, entry.code);
      text_weights.emplace(entry.text, entry.weight);
    } else {
      const int32_t weight = text_weights[entry.text];
      if (code_better_for_annotation(entry.code, entry.weight, it->second, weight)) {
        it->second = entry.code;
        text_weights[entry.text] = entry.weight;
      }
    }
  }
  return true;
}

std::vector<const WubiEntry*> WubiDict::query(std::string_view prefix,
                                             const EntryBoostFn& boost) const {
  std::vector<const WubiEntry*> result;
  if (entries_.empty() || !valid_wubi_prefix(prefix)) {
    return result;
  }

  auto it = std::lower_bound(
      entries_.begin(), entries_.end(), prefix,
      [](const WubiEntry& entry, std::string_view value) { return entry.code < value; });

  std::vector<const WubiEntry*> exact;
  std::vector<const WubiEntry*> prefixed;
  for (; it != entries_.end(); ++it) {
    if (it->code.compare(0, prefix.size(), prefix) != 0) {
      break;
    }
    if (it->code.size() == prefix.size()) {
      exact.push_back(&*it);
    } else {
      prefixed.push_back(&*it);
    }
  }

  // 精确码：保留码表内顺序（weight），用户词频作为额外加分。
  auto exact_score = [&boost](const WubiEntry* entry) {
    return (boost ? boost(*entry) : 0.0) + static_cast<double>(entry->weight);
  };
  auto exact_cmp = [&exact_score](const WubiEntry* a, const WubiEntry* b) {
    const double sa = exact_score(a);
    const double sb = exact_score(b);
    if (sa != sb) return sa > sb;
    return a->text < b->text;
  };
  std::sort(exact.begin(), exact.end(), exact_cmp);

  // 前缀码：按全局词频（对数缩放）排序；若存在正词频候选，则过滤零词频的符号/生僻项。
  bool has_positive_freq = false;
  for (const WubiEntry* entry : prefixed) {
    if (entry->freq > 0) {
      has_positive_freq = true;
      break;
    }
  }
  if (has_positive_freq) {
    prefixed.erase(
        std::remove_if(prefixed.begin(), prefixed.end(),
                       [](const WubiEntry* entry) { return entry->freq <= 0; }),
        prefixed.end());
  }
  auto prefix_score = [&boost](const WubiEntry* entry) {
    const double base =
        std::log2(static_cast<double>(entry->freq) + 1.0) * 1000.0 +
        static_cast<double>(entry->weight) / 1000.0;
    return (boost ? boost(*entry) : 0.0) + base;
  };
  auto prefix_cmp = [&prefix_score](const WubiEntry* a, const WubiEntry* b) {
    const double sa = prefix_score(a);
    const double sb = prefix_score(b);
    if (sa != sb) return sa > sb;
    return a->text < b->text;
  };
  std::sort(prefixed.begin(), prefixed.end(), prefix_cmp);
  if (prefixed.size() > kMaxPrefixResults) {
    prefixed.resize(kMaxPrefixResults);
  }

  result.reserve(std::min(kMaxTotalResults, exact.size() + prefixed.size()));
  for (const auto* entry : exact) {
    if (result.size() >= kMaxTotalResults) break;
    result.push_back(entry);
  }
  for (const auto* entry : prefixed) {
    if (result.size() >= kMaxTotalResults) break;
    result.push_back(entry);
  }
  return result;
}

std::string WubiDict::annotation_code(std::string_view text) const {
  const auto it = text_code_.find(std::string(text));
  return it == text_code_.end() ? std::string() : it->second;
}

}  // namespace yunhan
