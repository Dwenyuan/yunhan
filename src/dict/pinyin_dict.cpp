#include "pinyin_dict.h"

#include <sqlite3.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>

namespace yunhan {

std::size_t count_pinyin_syllables(std::string_view pinyin) noexcept {
  std::size_t count = 1;
  for (char c : pinyin) {
    if (c == ' ') ++count;
  }
  return count;
}

namespace {

constexpr std::size_t kMaxSegmentationPerPrefix = 16;
constexpr std::size_t kMaxCandidates = 100;
constexpr const char* kSpace = " ";

void set_error(std::string* error, const std::string& message) {
  if (error != nullptr) {
    *error = message;
  }
}

bool valid_buffer(std::string_view buffer) {
  if (buffer.empty() || buffer.size() > 32) {
    return false;
  }
  for (char c : buffer) {
    if (c < 'a' || c > 'z') {
      return false;
    }
  }
  return true;
}

std::string join_segmentation(const std::vector<std::string>& seg) {
  std::string key;
  for (const auto& syllable : seg) {
    if (!key.empty()) key.push_back(' ');
    key += syllable;
  }
  return key;
}

}  // namespace

bool PinyinDict::load(sqlite3* db, std::string* error) {
  entries_.clear();
  syllables_.clear();
  syllable_prefixes_.clear();
  max_syllable_len_ = 0;

  {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT syllable FROM pinyin_syllables", -1, &stmt,
                           nullptr) != SQLITE_OK) {
      set_error(error, sqlite3_errmsg(db));
      return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      const auto* raw = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
      if (raw == nullptr) continue;
      std::string syllable(raw);
      if (syllable.empty()) continue;
      syllables_.insert(syllable);
      max_syllable_len_ = std::max(max_syllable_len_, syllable.size());
      for (std::size_t len = 1; len < syllable.size(); ++len) {
        syllable_prefixes_.insert(syllable.substr(0, len));
      }
    }
    sqlite3_finalize(stmt);
  }

  {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(
            db, "SELECT pinyin, text, weight FROM pinyin_entries ORDER BY pinyin, text",
            -1, &stmt, nullptr) != SQLITE_OK) {
      set_error(error, sqlite3_errmsg(db));
      return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW) {
      const auto* pinyin = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
      const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
      if (pinyin == nullptr || text == nullptr || *pinyin == '\0' || *text == '\0') {
        continue;
      }
      PinyinEntry entry;
      entry.pinyin = pinyin;
      entry.text = text;
      entry.weight = sqlite3_column_int(stmt, 2);
      entries_.push_back(std::move(entry));
    }
    sqlite3_finalize(stmt);
  }

  std::sort(entries_.begin(), entries_.end(), [](const PinyinEntry& a, const PinyinEntry& b) {
    return a.pinyin != b.pinyin ? a.pinyin < b.pinyin : a.text < b.text;
  });
  return true;
}

std::vector<Candidate> PinyinDict::query(std::string_view buffer,
                                          const EntryScoreFn& score_fn) const {
  if (!valid_buffer(buffer) || entries_.empty() || syllables_.empty()) {
    return {};
  }

  const std::size_t n = buffer.size();
  std::vector<std::vector<std::vector<std::string>>> dp(n + 1);
  dp[0].push_back({});

  for (std::size_t i = 1; i <= n; ++i) {
    for (std::size_t j = 0; j < i; ++j) {
      if (dp[j].empty()) continue;
      const std::size_t piece_len = i - j;
      if (piece_len > max_syllable_len_) continue;
      const std::string piece(buffer.substr(j, piece_len));
      if (syllables_.find(piece) == syllables_.end()) continue;
      for (const auto& seg : dp[j]) {
        if (dp[i].size() >= kMaxSegmentationPerPrefix) break;
        auto next = seg;
        next.push_back(piece);
        dp[i].push_back(std::move(next));
      }
    }
    std::sort(dp[i].begin(), dp[i].end(),
              [](const std::vector<std::string>& a, const std::vector<std::string>& b) {
                if (a.size() != b.size()) return a.size() < b.size();
                return a < b;
              });
    if (dp[i].size() > kMaxSegmentationPerPrefix) {
      dp[i].resize(kMaxSegmentationPerPrefix);
    }
  }

  std::unordered_map<std::string, Candidate> best;

  auto add_entry = [&best, &score_fn](const PinyinEntry& entry) {
    const double score =
        score_fn ? score_fn(entry)
                 : static_cast<double>(entry.weight) +
                       200.0 * static_cast<double>(count_pinyin_syllables(entry.pinyin) - 1);
    auto it = best.find(entry.text);
    if (it != best.end()) {
      if (score < it->second.score) return;
      if (score == it->second.score && entry.pinyin >= it->second.query_key) return;
    }
    Candidate candidate;
    candidate.commit_text = entry.text;
    candidate.display_text = entry.text;
    candidate.query_key = entry.pinyin;
    candidate.source = Source::Pinyin;
    candidate.score = score;
    best[entry.text] = std::move(candidate);
  };

  auto exact_query = [this, &add_entry](std::string_view key) {
    auto it = std::lower_bound(
        entries_.begin(), entries_.end(), key,
        [](const PinyinEntry& entry, std::string_view value) { return entry.pinyin < value; });
    for (; it != entries_.end() && it->pinyin == key; ++it) {
      add_entry(*it);
    }
  };

  auto prefix_query = [this, &add_entry](std::string_view prefix, bool single_syllable_only) {
    auto it = std::lower_bound(
        entries_.begin(), entries_.end(), prefix,
        [](const PinyinEntry& entry, std::string_view value) { return entry.pinyin < value; });
    for (; it != entries_.end() && it->pinyin.compare(0, prefix.size(), prefix) == 0; ++it) {
      if (single_syllable_only && it->pinyin.find(' ') != std::string::npos) {
        continue;
      }
      add_entry(*it);
    }
  };

  // 完整切分：精确查询
  for (const auto& seg : dp[n]) {
    exact_query(join_segmentation(seg));
  }

  // 末尾未完整音节：完整音节前缀 + 未完整音节前缀
  for (std::size_t i = 1; i < n; ++i) {
    if (dp[i].empty()) continue;
    const std::string remainder(buffer.substr(i));
    if (syllable_prefixes_.find(remainder) == syllable_prefixes_.end()) {
      continue;
    }
    for (const auto& seg : dp[i]) {
      std::string prefix = join_segmentation(seg);
      prefix.push_back(' ');
      prefix += remainder;
      prefix_query(prefix, false);
    }
  }

  // 没有任何完整音节：整段按单音节前缀查询（单字候选）
  if (dp[n].empty() && syllable_prefixes_.find(std::string(buffer)) != syllable_prefixes_.end()) {
    prefix_query(buffer, true);
  }

  std::vector<Candidate> result;
  result.reserve(best.size());
  for (auto& [text, candidate] : best) {
    result.push_back(std::move(candidate));
  }
  std::sort(result.begin(), result.end(), [](const Candidate& a, const Candidate& b) {
    if (a.score != b.score) return a.score > b.score;
    return a.commit_text < b.commit_text;
  });
  if (result.size() > kMaxCandidates) {
    result.resize(kMaxCandidates);
  }
  return result;
}

}  // namespace yunhan
