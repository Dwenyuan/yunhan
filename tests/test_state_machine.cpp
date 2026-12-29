#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "engine/state_machine.h"
#include "test_framework.h"

using namespace yunhan;

namespace {

Candidate make_candidate(const std::string& commit, const std::string& query_key,
                         Source source = Source::Wubi, const std::string& annotation = "") {
  Candidate c;
  c.commit_text = commit;
  c.display_text = commit;
  c.annotation = annotation;
  c.query_key = query_key;
  c.source = source;
  return c;
}

class FakeProvider : public CandidateProvider {
 public:
  std::map<std::string, std::vector<Candidate>> wubi;
  std::map<std::string, std::vector<Candidate>> pinyin;
  std::map<std::string, std::string> annotations;
  std::vector<std::string> wubi_queries;
  std::vector<std::string> pinyin_queries;
  std::vector<std::tuple<Source, std::string, std::string>> records;

  std::vector<Candidate> query_wubi(std::string_view buffer) override {
    wubi_queries.emplace_back(buffer);
    auto it = wubi.find(std::string(buffer));
    return it == wubi.end() ? std::vector<Candidate>{} : it->second;
  }
  std::vector<Candidate> query_pinyin(std::string_view buffer) override {
    pinyin_queries.emplace_back(buffer);
    auto it = pinyin.find(std::string(buffer));
    return it == pinyin.end() ? std::vector<Candidate>{} : it->second;
  }
  std::string wubi_annotation(std::string_view text) override {
    auto it = annotations.find(std::string(text));
    return it == annotations.end() ? std::string() : it->second;
  }
  void record_selection(Source source, std::string_view query_key,
                        std::string_view text) override {
    records.emplace_back(source, std::string(query_key), std::string(text));
  }
};

KeyEvent letter(char c) {
  KeyEvent ev;
  ev.type = KeyEventType::Press;
  ev.keysym = static_cast<uint32_t>(static_cast<unsigned char>(c));
  ev.unicode = ev.keysym;
  return ev;
}

KeyEvent keypress(uint32_t keysym, uint32_t unicode = 0, uint32_t state = 0) {
  KeyEvent ev;
  ev.type = KeyEventType::Press;
  ev.keysym = keysym;
  ev.unicode = unicode;
  ev.state = state;
  return ev;
}

KeyEvent shift(uint32_t keysym, uint32_t keycode, KeyEventType type) {
  KeyEvent ev;
  ev.type = type;
  ev.keysym = keysym;
  ev.keycode = keycode;
  return ev;
}

void type_string(StateMachine& sm, const Settings& cfg, CommitCallback& commit,
                 const std::string& text) {
  for (char c : text) {
    sm.on_key(letter(c), cfg, commit);
  }
}

}  // namespace

int main() {
  // 1. 五笔组合 + 空格上屏
  {
    FakeProvider provider;
    provider.wubi["wq"] = {make_candidate("你", "wq"), make_candidate("我", "wq")};
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "wq");
    YH_EXPECT_EQ(sm.state(), State::Composing);
    YH_EXPECT_EQ(sm.result().preedit, std::string("wq"));
    YH_EXPECT_EQ(sm.result().candidates.size(), std::size_t{2});
    YH_EXPECT_TRUE(sm.on_key(keypress(' ', ' '), cfg, commit));
    YH_EXPECT_EQ(commits.size(), std::size_t{1});
    YH_EXPECT_EQ(commits[0], std::string("你"));
    YH_EXPECT_EQ(sm.state(), State::Idle);
    YH_EXPECT_TRUE(sm.result().preedit.empty());
    YH_EXPECT_EQ(provider.records.size(), std::size_t{1});
    YH_EXPECT_EQ(std::get<1>(provider.records[0]), std::string("wq"));
    YH_EXPECT_EQ(std::get<2>(provider.records[0]), std::string("你"));
  }

  // 2. 拼音候选 display/commit 分离 + show_wubi_code
  {
    FakeProvider provider;
    provider.pinyin["ni"] = {make_candidate("你", "ni", Source::Pinyin, "wqiy")};
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "ni");
    YH_EXPECT_EQ(sm.result().candidates.selected_candidate()->display_text,
                 std::string("你  wqiy"));
    YH_EXPECT_EQ(sm.result().candidates.selected_candidate()->commit_text, std::string("你"));
    cfg.show_wubi_code = false;
    sm.on_settings_changed(cfg);
    YH_EXPECT_EQ(sm.result().candidates.selected_candidate()->display_text, std::string("你"));
    YH_EXPECT_TRUE(sm.on_key(keypress(' ', ' '), cfg, commit));
    YH_EXPECT_EQ(commits[0], std::string("你"));
  }

  // 3. 前导 ' 强制拼音
  {
    FakeProvider provider;
    provider.pinyin["ni"] = {make_candidate("你", "ni", Source::Pinyin, "wqiy")};
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    YH_EXPECT_TRUE(sm.on_key(keypress('\'', '\''), cfg, commit));
    type_string(sm, cfg, commit, "ni");
    YH_EXPECT_EQ(sm.result().preedit, std::string("'ni"));
    YH_EXPECT_TRUE(provider.wubi_queries.empty());
    YH_EXPECT_EQ(sm.result().candidates.size(), std::size_t{1});
    // Escape 清空后恢复自动策略
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kEscape), cfg, commit));
    YH_EXPECT_EQ(sm.state(), State::Idle);
    type_string(sm, cfg, commit, "w");
    YH_EXPECT_TRUE(!provider.wubi_queries.empty());
    YH_EXPECT_TRUE(provider.wubi_queries.back().starts_with("w"));
  }

  // 4. 数字选择 + 越界忽略
  {
    FakeProvider provider;
    provider.wubi["wq"] = {make_candidate("你", "wq"), make_candidate("我", "wq"),
                           make_candidate("他", "wq")};
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "wq");
    YH_EXPECT_TRUE(sm.on_key(keypress('9', '9'), cfg, commit));
    YH_EXPECT_TRUE(commits.empty());
    YH_EXPECT_EQ(sm.state(), State::Composing);
    YH_EXPECT_TRUE(sm.on_key(keypress('2', '2'), cfg, commit));
    YH_EXPECT_EQ(commits.size(), std::size_t{1});
    YH_EXPECT_EQ(commits[0], std::string("我"));
    YH_EXPECT_EQ(sm.state(), State::Idle);
  }

  // 5. 翻页
  {
    FakeProvider provider;
    std::vector<Candidate> many;
    for (int i = 0; i < 12; ++i) {
      many.push_back(make_candidate("字" + std::to_string(i), "a"));
    }
    provider.wubi["a"] = many;
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "a");
    YH_EXPECT_EQ(sm.result().candidates.page_count(), std::size_t{2});
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kDown), cfg, commit));
    YH_EXPECT_EQ(sm.result().candidates.page(), std::size_t{1});
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kDown), cfg, commit));  // 末页不动
    YH_EXPECT_EQ(sm.result().candidates.page(), std::size_t{1});
    YH_EXPECT_TRUE(sm.on_key(keypress('1', '1'), cfg, commit));
    YH_EXPECT_EQ(commits.size(), std::size_t{1});
    YH_EXPECT_EQ(commits[0], std::string("字9"));
  }

  // 6. Tab 页内移动
  {
    FakeProvider provider;
    std::vector<Candidate> many;
    for (int i = 0; i < 4; ++i) {
      many.push_back(make_candidate("字" + std::to_string(i), "a"));
    }
    provider.wubi["a"] = many;
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    type_string(sm, cfg, commit, "a");
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kTab), cfg, commit));
    YH_EXPECT_EQ(sm.result().candidates.selected(), std::size_t{1});
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kISO_Left_Tab), cfg, commit));
    YH_EXPECT_EQ(sm.result().candidates.selected(), std::size_t{0});
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kTab, 0, mod::kShift), cfg, commit));
    YH_EXPECT_EQ(sm.result().candidates.selected(), std::size_t{0});
  }

  // 7. Enter 行为 + 无候选提交原始缓冲
  {
    FakeProvider provider;
    provider.wubi["wq"] = {make_candidate("你", "wq")};
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "wq");
    cfg.enter_action = "commit-raw";
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kReturn), cfg, commit));
    YH_EXPECT_EQ(commits.back(), std::string("wq"));

    commits.clear();
    type_string(sm, cfg, commit, "wq");
    cfg.enter_action = "commit-first";
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kReturn), cfg, commit));
    YH_EXPECT_EQ(commits.back(), std::string("你"));

    commits.clear();
    type_string(sm, cfg, commit, "zz");
    YH_EXPECT_TRUE(sm.on_key(keypress(' ', ' '), cfg, commit));
    YH_EXPECT_EQ(commits.back(), std::string("zz"));
  }

  // 8. Backspace / Escape / 标点
  {
    FakeProvider provider;
    provider.wubi["wq"] = {make_candidate("你", "wq")};
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "wq");
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kBackSpace), cfg, commit));
    YH_EXPECT_EQ(sm.result().preedit, std::string("w"));
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kBackSpace), cfg, commit));
    YH_EXPECT_EQ(sm.state(), State::Idle);

    type_string(sm, cfg, commit, "wq");
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kEscape), cfg, commit));
    YH_EXPECT_EQ(sm.state(), State::Idle);

    type_string(sm, cfg, commit, "wq");
    // '.' 不消费，先上屏首候选再放行
    YH_EXPECT_TRUE(!sm.on_key(keypress('.', '.'), cfg, commit));
    YH_EXPECT_EQ(commits.size(), std::size_t{1});
    YH_EXPECT_EQ(commits[0], std::string("你"));
    YH_EXPECT_EQ(sm.state(), State::Idle);
  }

  // 9. Shift 单击切换 / 双击不误触 / focus 重置
  {
    FakeProvider provider;
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    YH_EXPECT_TRUE(!sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Press), cfg, commit));
    YH_EXPECT_TRUE(!sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Release), cfg, commit));
    YH_EXPECT_TRUE(!sm.chinese_mode());
    YH_EXPECT_EQ(sm.state(), State::EnglishDirect);
    YH_EXPECT_TRUE(!sm.on_key(letter('a'), cfg, commit));  // 英文模式直通
    YH_EXPECT_EQ(sm.state(), State::EnglishDirect);

    // 右键单击不切换
    sm.on_key(shift(ks::kShift_R, 62, KeyEventType::Press), cfg, commit);
    sm.on_key(shift(ks::kShift_R, 62, KeyEventType::Release), cfg, commit);
    YH_EXPECT_TRUE(!sm.chinese_mode());

    // 失焦中断序列：释放不触发，随后完整单击只切换一次
    sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Press), cfg, commit);
    sm.on_focus_out();
    sm.on_focus_in(cfg);
    YH_EXPECT_TRUE(!sm.chinese_mode());
    sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Release), cfg, commit);
    YH_EXPECT_TRUE(!sm.chinese_mode());
    sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Press), cfg, commit);
    sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Release), cfg, commit);
    YH_EXPECT_TRUE(sm.chinese_mode());

    // remember-input-mode=false：focus-in 复位为中文
    cfg.remember_input_mode = false;
    sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Press), cfg, commit);
    sm.on_key(shift(ks::kShift_L, 50, KeyEventType::Release), cfg, commit);
    YH_EXPECT_TRUE(!sm.chinese_mode());
    sm.on_focus_in(cfg);
    YH_EXPECT_TRUE(sm.chinese_mode());
  }

  // 10. Ctrl 组合键不改缓冲
  {
    FakeProvider provider;
    provider.wubi["w"] = {make_candidate("我", "w")};
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    type_string(sm, cfg, commit, "w");
    KeyEvent ctrl_c = keypress('c', 'c', mod::kControl);
    YH_EXPECT_TRUE(!sm.on_key(ctrl_c, cfg, commit));
    YH_EXPECT_EQ(sm.result().preedit, std::string("w"));
    YH_EXPECT_EQ(sm.state(), State::Composing);
  }

  // 11. 缓冲上限 32
  {
    FakeProvider provider;
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    for (int i = 0; i < 40; ++i) {
      sm.on_key(letter('a'), cfg, commit);
    }
    YH_EXPECT_EQ(sm.result().preedit.size(), std::size_t{32});
  }

  // 12. 混输合并：五笔优先，同文本去重（保留五笔候选）
  {
    FakeProvider provider;
    provider.wubi["ni"] = {make_candidate("你", "ni", Source::Wubi)};
    provider.pinyin["ni"] = {make_candidate("你", "ni", Source::Pinyin, "wqiy"),
                             make_candidate("尼", "ni", Source::Pinyin, "nxw")};
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    type_string(sm, cfg, commit, "ni");
    YH_EXPECT_EQ(sm.result().candidates.size(), std::size_t{2});
    YH_EXPECT_TRUE(sm.result().candidates.candidate_at(0)->source == Source::Wubi);
    YH_EXPECT_EQ(sm.result().candidates.candidate_at(0)->commit_text, std::string("你"));
    YH_EXPECT_EQ(sm.result().candidates.candidate_at(0)->display_text, std::string("你"));
    YH_EXPECT_TRUE(sm.result().candidates.candidate_at(1)->source == Source::Pinyin);
    YH_EXPECT_EQ(sm.result().candidates.candidate_at(1)->display_text, std::string("尼  nxw"));
  }


  // 13. 翻页 Up、小键盘数字、标点无候选、空缓冲标点、未处理按键
  {
    FakeProvider provider;
    std::vector<Candidate> many;
    for (int i = 0; i < 12; ++i) {
      many.push_back(make_candidate("字" + std::to_string(i), "a"));
    }
    provider.wubi["a"] = many;
    StateMachine sm(provider);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    type_string(sm, cfg, commit, "a");
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kDown), cfg, commit));
    YH_EXPECT_EQ(sm.result().candidates.page(), std::size_t{1});
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kUp), cfg, commit));
    YH_EXPECT_EQ(sm.result().candidates.page(), std::size_t{0});
    YH_EXPECT_TRUE(sm.on_key(keypress(ks::kDown), cfg, commit));
    // 小键盘 KP_2(0xffb2) 选择当前页第 2 项（总第 11 项）
    YH_EXPECT_TRUE(sm.on_key(keypress(0xffb2), cfg, commit));
    YH_EXPECT_EQ(commits.back(), std::string("字10"));

    // 无候选时标点：先提交原始缓冲再放行
    commits.clear();
    type_string(sm, cfg, commit, "zz");
    YH_EXPECT_TRUE(!sm.on_key(keypress('.', '.'), cfg, commit));
    YH_EXPECT_EQ(commits.size(), std::size_t{1});
    YH_EXPECT_EQ(commits[0], std::string("zz"));
    YH_EXPECT_EQ(sm.state(), State::Idle);

    // 空缓冲（强制拼音）时标点直接清空并放行
    commits.clear();
    YH_EXPECT_TRUE(sm.on_key(keypress('\'', '\''), cfg, commit));
    YH_EXPECT_EQ(sm.result().preedit, std::string("'"));
    YH_EXPECT_TRUE(!sm.on_key(keypress('.', '.'), cfg, commit));
    YH_EXPECT_TRUE(commits.empty());
    YH_EXPECT_EQ(sm.state(), State::Idle);

    // 组合中再次按 ' 不改变状态
    YH_EXPECT_TRUE(sm.on_key(keypress('\'', '\''), cfg, commit));
    YH_EXPECT_TRUE(sm.on_key(keypress('\'', '\''), cfg, commit));
    YH_EXPECT_EQ(sm.state(), State::Composing);
    YH_EXPECT_EQ(sm.result().preedit, std::string("'"));

    // 可打印字符处理前的未处理功能键：消费且不改缓冲
    type_string(sm, cfg, commit, "ni");
    YH_EXPECT_TRUE(sm.on_key(keypress(0xffbe), cfg, commit));
    YH_EXPECT_EQ(sm.result().preedit, std::string("'ni"));
  }

  // 14. 释放事件、修饰键、reset/disable 与同值模式切换
  {
    FakeProvider provider;
    provider.wubi["wq"] = {make_candidate("你", "wq")};
    StateMachine sm(provider);
    Settings cfg;
    CommitCallback commit = [](std::string) {};
    type_string(sm, cfg, commit, "wq");

    KeyEvent release_q;
    release_q.type = KeyEventType::Release;
    release_q.keysym = 'q';
    release_q.keycode = 24;
    YH_EXPECT_TRUE(!sm.on_key(release_q, cfg, commit));
    YH_EXPECT_EQ(sm.result().preedit, std::string("wq"));

    YH_EXPECT_TRUE(!sm.on_key(keypress(ks::kControl_L), cfg, commit));
    YH_EXPECT_TRUE(!sm.on_key(keypress(ks::kAlt_L), cfg, commit));
    YH_EXPECT_EQ(sm.result().preedit, std::string("wq"));

    sm.on_reset();
    YH_EXPECT_EQ(sm.state(), State::Idle);
    YH_EXPECT_TRUE(sm.result().preedit.empty());
    type_string(sm, cfg, commit, "wq");
    sm.on_disable();
    YH_EXPECT_EQ(sm.state(), State::Idle);
    YH_EXPECT_TRUE(sm.result().preedit.empty());

    // 已是中文时重复设置不重置状态；非组合状态重算设置安全
    sm.set_chinese_mode(true);
    type_string(sm, cfg, commit, "wq");
    YH_EXPECT_EQ(sm.state(), State::Composing);
    YH_EXPECT_TRUE(sm.result().preedit == "wq");
    sm.on_settings_changed(cfg);
    YH_EXPECT_EQ(sm.result().preedit, std::string("wq"));
    sm.on_reset();
    sm.on_settings_changed(cfg);
    YH_EXPECT_EQ(sm.state(), State::Idle);
  }

  return yunhan::test::summary("state_machine");
}
