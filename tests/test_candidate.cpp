#include <string>
#include <vector>

#include "engine/candidate.h"
#include "test_framework.h"

using yunhan::Candidate;
using yunhan::CandidateList;
using yunhan::Source;

namespace {

Candidate make_candidate(const std::string& commit, const std::string& annotation = "") {
  Candidate c;
  c.commit_text = commit;
  c.display_text = commit;
  c.annotation = annotation;
  c.source = annotation.empty() ? Source::Wubi : Source::Pinyin;
  return c;
}

}  // namespace

int main() {
  // 分页/选中
  std::vector<Candidate> items;
  for (int i = 0; i < 12; ++i) {
    items.push_back(make_candidate("字" + std::to_string(i)));
  }
  CandidateList list;
  list.set_items(items, 9);
  YH_EXPECT_EQ(list.size(), std::size_t{12});
  YH_EXPECT_EQ(list.page_count(), std::size_t{2});
  YH_EXPECT_EQ(list.page(), std::size_t{0});
  YH_EXPECT_EQ(list.page_begin(), std::size_t{0});
  YH_EXPECT_EQ(list.page_end(), std::size_t{9});
  YH_EXPECT_TRUE(list.page_first() != nullptr);
  YH_EXPECT_EQ(list.page_first()->commit_text, std::string("字0"));
  YH_EXPECT_TRUE(list.prev_page() == false);
  YH_EXPECT_TRUE(list.next_page() == true);
  YH_EXPECT_EQ(list.page(), std::size_t{1});
  YH_EXPECT_EQ(list.page_begin(), std::size_t{9});
  YH_EXPECT_EQ(list.page_end(), std::size_t{12});
  YH_EXPECT_EQ(list.page_first()->commit_text, std::string("字9"));
  YH_EXPECT_TRUE(list.next_page() == false);
  YH_EXPECT_TRUE(list.candidate_at(100) == nullptr);

  // 页内移动不越界
  list.set_items(items, 9);
  YH_EXPECT_TRUE(list.move_selection(-1) == false);
  YH_EXPECT_EQ(list.selected(), std::size_t{0});
  YH_EXPECT_TRUE(list.move_selection(1) == true);
  YH_EXPECT_EQ(list.selected(), std::size_t{1});
  YH_EXPECT_EQ(list.selected_candidate()->commit_text, std::string("字1"));
  YH_EXPECT_TRUE(list.move_selection(100) == true);
  YH_EXPECT_EQ(list.selected(), std::size_t{8});
  YH_EXPECT_TRUE(list.move_selection(1) == false);

  // 合并：五笔在前，按 commit_text 去重（保留五笔）
  auto merged = yunhan::merge_candidates({make_candidate("你"), make_candidate("我")},
                                         {make_candidate("你", "wqiy"), make_candidate("他")},
                                         100);
  YH_EXPECT_EQ(merged.size(), std::size_t{3});
  YH_EXPECT_EQ(merged[0].commit_text, std::string("你"));
  YH_EXPECT_EQ(merged[0].source, Source::Wubi);
  YH_EXPECT_EQ(merged[1].commit_text, std::string("我"));
  YH_EXPECT_EQ(merged[2].commit_text, std::string("他"));

  // 截断
  auto limited = yunhan::merge_candidates({make_candidate("甲"), make_candidate("乙")},
                                          {make_candidate("丙")}, 2);
  YH_EXPECT_EQ(limited.size(), std::size_t{2});

  // 显示文本与上屏文本分离
  Candidate pinyin = make_candidate("你", "wqiy");
  yunhan::apply_display_text(pinyin, true);
  YH_EXPECT_EQ(pinyin.commit_text, std::string("你"));
  YH_EXPECT_EQ(pinyin.display_text, std::string("你  wqiy"));
  yunhan::apply_display_text(pinyin, false);
  YH_EXPECT_EQ(pinyin.display_text, std::string("你"));


  // 空列表与翻页/复位边界
  CandidateList empty;
  YH_EXPECT_EQ(empty.page_count(), std::size_t{0});
  YH_EXPECT_TRUE(empty.page_first() == nullptr);
  YH_EXPECT_TRUE(empty.selected_candidate() == nullptr);
  YH_EXPECT_TRUE(empty.move_selection(1) == false);

  list.set_items(items, 9);
  YH_EXPECT_TRUE(list.next_page() == true);
  YH_EXPECT_EQ(list.page(), std::size_t{1});
  YH_EXPECT_TRUE(list.prev_page() == true);
  YH_EXPECT_EQ(list.page(), std::size_t{0});
  list.move_selection(3);
  list.next_page();
  list.reset();
  YH_EXPECT_EQ(list.page(), std::size_t{0});
  YH_EXPECT_EQ(list.selected(), std::size_t{0});

  // page_size 为 0 时按 1 处理
  list.set_items(items, 0);
  YH_EXPECT_EQ(list.page_count(), items.size());

  return yunhan::test::summary("candidate");
}
