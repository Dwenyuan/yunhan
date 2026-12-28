#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "engine/candidate.h"

struct sqlite3;

namespace yunhan {

struct PinyinEntry {
  std::string pinyin;  // 音节序列，空格分隔
  std::string text;
  int32_t weight = 0;
};

// 拼音条目包含的音节数（空格分隔）。
std::size_t count_pinyin_syllables(std::string_view pinyin) noexcept;

class PinyinDict {
 public:
  using EntryScoreFn = std::function<double(const PinyinEntry&)>;

  bool load(sqlite3* db, std::string* error);

  // 按输入缓冲切分音节并查询候选（含末尾未完整音节的前缀补全）。
  // score_fn 为空时按 weight + 200*(音节数-1) 计分。
  [[nodiscard]] std::vector<Candidate> query(
      std::string_view buffer, const EntryScoreFn& score_fn = {}) const;

  [[nodiscard]] std::size_t size() const { return entries_.size(); }
  [[nodiscard]] std::size_t syllable_count() const { return syllables_.size(); }

 private:
  std::vector<PinyinEntry> entries_;  // 按 (pinyin, text) 排序
  std::unordered_set<std::string> syllables_;
  std::unordered_set<std::string> syllable_prefixes_;  // 合法音节的真前缀
  std::size_t max_syllable_len_ = 0;
};

}  // namespace yunhan
