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
  int32_t weight = 0;  // 同码内顺序权重（保留码表顺序）
  int32_t freq = 0;    // 全局词频（前缀查询跨码排序用）
};

class WubiDict {
 public:
  // 额外加分（用户词频）：返回要加到基础分上的值。
  using EntryBoostFn = std::function<double(const WubiEntry&)>;

  bool load(sqlite3* db, std::string* error);

  // 返回前缀匹配条目：精确码组在前（按 boost + weight 排序，保留码表顺序），
  // 其后前缀组（按 boost + 全局词频 log 分排序；存在正词频候选时过滤零词频项）。
  [[nodiscard]] std::vector<const WubiEntry*> query(
      std::string_view prefix, const EntryBoostFn& boost = {}) const;

  // 词组标注用：给定文本的精确整词编码（优先 4 码，其次更长，再权重高、字典序）。
  [[nodiscard]] std::string annotation_code(std::string_view text) const;

  [[nodiscard]] const std::vector<WubiEntry>& entries() const { return entries_; }
  [[nodiscard]] std::size_t size() const { return entries_.size(); }

 private:
  std::vector<WubiEntry> entries_;  // 按 (code, text) 排序
  std::unordered_map<std::string, std::string> text_code_;
};

}  // namespace yunhan
