#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "config/settings.h"
#include "engine/candidate.h"
#include "engine/key_event.h"
#include "engine/shift_detector.h"

namespace yunhan {

enum class State { Idle, Composing, EnglishDirect };
enum class Interpretation { None, Wubi, Pinyin, Mixed };

struct CompositionResult {
  std::string preedit;
  CandidateList candidates;
};

// 查询抽象：由 DictionaryService 实现，单测可注入假实现。
class CandidateProvider {
 public:
  virtual ~CandidateProvider() = default;
  virtual std::vector<Candidate> query_wubi(std::string_view buffer) = 0;
  virtual std::vector<Candidate> query_pinyin(std::string_view buffer) = 0;
  virtual std::string wubi_annotation(std::string_view text) = 0;
  virtual void record_selection(Source /*source*/, std::string_view /*query_key*/,
                                std::string_view /*text*/) {}
};

using CommitCallback = std::function<void(std::string)>;

class StateMachine {
 public:
  explicit StateMachine(CandidateProvider& provider);

  // 返回 true 表示消费该按键；false 表示交还给应用。
  bool on_key(const KeyEvent& ev, const Settings& cfg, const CommitCallback& commit);

  void on_focus_in(const Settings& cfg);
  void on_focus_out();
  void on_reset();
  void on_disable();

  // 配置变化后调用：组合中重算分页/显示。
  void on_settings_changed(const Settings& cfg);

  [[nodiscard]] const CompositionResult& result() const { return result_; }
  [[nodiscard]] State state() const { return state_; }
  [[nodiscard]] bool chinese_mode() const { return chinese_mode_; }
  void set_chinese_mode(bool chinese);

 private:
  bool handle_composing_key(const KeyEvent& ev, const Settings& cfg,
                            const CommitCallback& commit);
  void recompute(const Settings& cfg);
  void clear_composition();
  void commit_candidate(const Candidate& candidate, const CommitCallback& commit);
  void commit_raw(const CommitCallback& commit);
  void commit_text(std::string text, const CommitCallback& commit);
  void sync_state();

  CandidateProvider& provider_;
  ShiftDetector shift_detector_;
  bool chinese_mode_ = true;
  State state_ = State::Idle;
  std::string buffer_;
  bool force_pinyin_ = false;
  CompositionResult result_;
};

}  // namespace yunhan
