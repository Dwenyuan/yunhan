#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace yunhan {

enum class Source { Wubi, Pinyin };

struct Candidate {
  std::string commit_text;   // 上屏文本，只含汉字
  std::string display_text;  // 候选窗显示文本
  std::string annotation;    // 五笔编码标注，可为空
  std::string query_key;     // 五笔编码或拼音序列（用户词频键）
  Source source = Source::Wubi;
  double score = 0.0;
};

// 按 show-wubi-code 规则生成 display_text（commit_text 保持不变）。
void apply_display_text(Candidate& candidate, bool show_wubi_code);

// 合并五笔与拼音候选：五笔在前，按 commit_text 去重（保留先出现者），截断到 max_count。
std::vector<Candidate> merge_candidates(std::vector<Candidate> wubi,
                                        std::vector<Candidate> pinyin,
                                        std::size_t max_count = 100);

class CandidateList {
 public:
  void set_items(std::vector<Candidate> items, std::size_t page_size);
  void clear();

  [[nodiscard]] bool empty() const { return items_.empty(); }
  [[nodiscard]] std::size_t size() const { return items_.size(); }
  [[nodiscard]] std::size_t page_size() const { return page_size_; }
  [[nodiscard]] std::size_t page() const { return page_; }
  [[nodiscard]] std::size_t page_count() const;
  [[nodiscard]] std::size_t selected() const { return selected_; }
  [[nodiscard]] std::size_t page_begin() const { return page_ * page_size_; }
  [[nodiscard]] std::size_t page_end() const;
  [[nodiscard]] const std::vector<Candidate>& items() const { return items_; }
  [[nodiscard]] const Candidate* candidate_at(std::size_t index) const;
  [[nodiscard]] const Candidate* page_first() const;
  [[nodiscard]] const Candidate* selected_candidate() const;

  bool next_page();
  bool prev_page();
  bool move_selection(int delta);
  void reset();

 private:
  std::vector<Candidate> items_;
  std::size_t page_size_ = 9;
  std::size_t page_ = 0;
  std::size_t selected_ = 0;  // 当前页内序号（0 起）
};

}  // namespace yunhan
