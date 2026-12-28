#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct sqlite3;

namespace yunhan {

struct WubiEntry {
  std::string code;
  std::string text;
  int32_t weight = 0;
};

class WubiDict {
 public:
  using EntryScoreFn = std::function<double(const WubiEntry&)>;

  bool load(sqlite3* db, std::string* error);

  // 返回前缀匹配条目：精确码组在前，其后前缀组；组内按 score 降序、文本字典序。
  // score_fn 为空时以词库 weight 作为 score。
  [[nodiscard]] std::vector<const WubiEntry*> query(
      std::string_view prefix, const EntryScoreFn& score_fn = {}) const;

  // 词组标注用：给定文本的精确整词编码（优先 4 码，其次更长，再权重高、字典序）。
  [[nodiscard]] std::string annotation_code(std::string_view text) const;

  [[nodiscard]] const std::vector<WubiEntry>& entries() const { return entries_; }
  [[nodiscard]] std::size_t size() const { return entries_.size(); }

 private:
  std::vector<WubiEntry> entries_;  // 按 (code, text) 排序
  std::unordered_map<std::string, std::string> text_code_;
};

}  // namespace yunhan
