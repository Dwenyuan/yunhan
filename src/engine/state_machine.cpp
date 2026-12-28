#include "state_machine.h"

#include <algorithm>
#include <utility>

namespace yunhan {
namespace {

constexpr std::size_t kMaxBufferLength = 32;

bool is_letter_keysym(uint32_t keysym) {
  return keysym >= 'a' && keysym <= 'z';
}

bool is_apostrophe(uint32_t keysym) {
  return keysym == '\'';
}

bool is_shift_keysym(uint32_t keysym) {
  return keysym == ks::kShift_L || keysym == ks::kShift_R;
}

bool is_modifier_keysym(uint32_t keysym) {
  switch (keysym) {
    case ks::kShift_L:
    case ks::kShift_R:
    case ks::kControl_L:
    case ks::kControl_R:
    case ks::kAlt_L:
    case ks::kAlt_R:
    case ks::kMeta_L:
    case ks::kMeta_R:
    case ks::kSuper_L:
    case ks::kSuper_R:
    case ks::kHyper_L:
    case ks::kHyper_R:
    case ks::kCaps_Lock:
    case ks::kNum_Lock:
    case ks::kISO_Level3_Shift:
      return true;
    default:
      return false;
  }
}

int digit_from_keysym(uint32_t keysym) {
  if (keysym >= '1' && keysym <= '9') {
    return static_cast<int>(keysym - '0');
  }
  // 小键盘 KP_1(0xffb1) .. KP_9(0xffb9)
  if (keysym >= 0xffb1 && keysym <= 0xffb9) {
    return static_cast<int>(keysym - 0xffb1 + 1);
  }
  return 0;
}

bool is_problematic_printable(const KeyEvent& ev) {
  return ev.unicode >= 0x20 && ev.unicode != 0x7f;
}

}  // namespace

StateMachine::StateMachine(CandidateProvider& provider) : provider_(provider) {}

void StateMachine::sync_state() {
  if (!chinese_mode_) {
    state_ = State::EnglishDirect;
  } else if (buffer_.empty() && !force_pinyin_) {
    state_ = State::Idle;
  } else {
    state_ = State::Composing;
  }
}

void StateMachine::clear_composition() {
  buffer_.clear();
  force_pinyin_ = false;
  result_.preedit.clear();
  result_.candidates.clear();
  sync_state();
}

void StateMachine::recompute(const Settings& cfg) {
  sync_state();
  if (state_ != State::Composing) {
    result_.preedit.clear();
    result_.candidates.clear();
    return;
  }

  result_.preedit = force_pinyin_ ? ("'" + buffer_) : buffer_;

  std::vector<Candidate> wubi;
  if (!force_pinyin_ && !buffer_.empty() && buffer_.size() <= 4) {
    wubi = provider_.query_wubi(buffer_);
  }
  std::vector<Candidate> pinyin = provider_.query_pinyin(buffer_);

  for (auto& candidate : wubi) {
    apply_display_text(candidate, cfg.show_wubi_code);
  }
  for (auto& candidate : pinyin) {
    if (candidate.annotation.empty() && !candidate.commit_text.empty()) {
      candidate.annotation = provider_.wubi_annotation(candidate.commit_text);
    }
    apply_display_text(candidate, cfg.show_wubi_code);
  }

  auto merged = merge_candidates(std::move(wubi), std::move(pinyin), 100);
  result_.candidates.set_items(std::move(merged),
                               static_cast<std::size_t>(std::max(1, cfg.page_size)));
}

void StateMachine::commit_text(std::string text, const CommitCallback& commit) {
  if (!text.empty() && commit) {
    commit(std::move(text));
  }
  clear_composition();
}

void StateMachine::commit_candidate(const Candidate& candidate,
                                    const CommitCallback& commit) {
  provider_.record_selection(candidate.source, candidate.query_key,
                             candidate.commit_text);
  commit_text(candidate.commit_text, commit);
}

void StateMachine::commit_raw(const CommitCallback& commit) {
  std::string raw = buffer_;
  commit_text(std::move(raw), commit);
}

bool StateMachine::on_key(const KeyEvent& ev, const Settings& cfg,
                          const CommitCallback& commit) {
  // Shift 检测器需要看到所有按键事件（按下其他键会置 dirty）。
  const ShiftDetector::Result shift_result = shift_detector_.on_key(ev);

  if (is_shift_keysym(ev.keysym)) {
    // 单击切换在释放时由 ShiftDetector 判定；Shift 事件始终交还给应用。
    if (shift_result == ShiftDetector::Result::SingleLeftClick && cfg.left_shift_toggles()) {
      set_chinese_mode(!chinese_mode_);
    }
    return false;
  }

  if (ev.type == KeyEventType::Release) {
    return false;
  }

  if (is_modifier_keysym(ev.keysym)) {
    return false;
  }

  if ((ev.state & mod::kComboFilter) != 0) {
    return false;
  }

  if (!chinese_mode_) {
    return false;
  }

  if (state_ == State::Idle) {
    if (is_letter_keysym(ev.keysym)) {
      buffer_.push_back(static_cast<char>(ev.keysym));
      force_pinyin_ = false;
      recompute(cfg);
      return true;
    }
    if (is_apostrophe(ev.keysym)) {
      force_pinyin_ = true;
      buffer_.clear();
      recompute(cfg);
      return true;
    }
    return false;
  }

  if (state_ == State::Composing) {
    return handle_composing_key(ev, cfg, commit);
  }
  return false;
}

bool StateMachine::handle_composing_key(const KeyEvent& ev, const Settings& cfg,
                                        const CommitCallback& commit) {
  if (is_letter_keysym(ev.keysym)) {
    if (buffer_.size() < kMaxBufferLength) {
      buffer_.push_back(static_cast<char>(ev.keysym));
      recompute(cfg);
    }
    return true;
  }

  if (is_apostrophe(ev.keysym)) {
    if (buffer_.empty()) {
      force_pinyin_ = true;
      recompute(cfg);
    }
    return true;
  }

  switch (ev.keysym) {
    case ks::kBackSpace: {
      if (!buffer_.empty()) {
        buffer_.pop_back();
      }
      if (buffer_.empty()) {
        clear_composition();
      } else {
        recompute(cfg);
      }
      return true;
    }
    case ks::kEscape: {
      clear_composition();
      return true;
    }
    case ' ':
    case ks::kReturn:
    case ks::kKP_Enter: {
      if (ev.keysym == ' ') {
        const Candidate* first = result_.candidates.page_first();
        if (first != nullptr) {
          commit_candidate(*first, commit);
        } else {
          commit_raw(commit);
        }
        return true;
      }
      const bool commit_first = cfg.enter_commit_first();
      const Candidate* first = result_.candidates.page_first();
      if (commit_first && first != nullptr) {
        commit_candidate(*first, commit);
      } else {
        commit_raw(commit);
      }
      return true;
    }
    case ks::kDown:
    case ks::kKP_Down:
    case ks::kPageDown:
    case ks::kKP_PageDown:
      result_.candidates.next_page();
      return true;
    case ks::kUp:
    case ks::kKP_Up:
    case ks::kPageUp:
    case ks::kKP_PageUp:
      result_.candidates.prev_page();
      return true;
    case ks::kTab: {
      if ((ev.state & mod::kShift) != 0) {
        result_.candidates.move_selection(-1);
      } else {
        result_.candidates.move_selection(1);
      }
      return true;
    }
    case ks::kISO_Left_Tab:
      result_.candidates.move_selection(-1);
      return true;
    default:
      break;
  }

  const int digit = digit_from_keysym(ev.keysym);
  if (digit >= 1 && digit <= 9) {
    const std::size_t index = result_.candidates.page_begin() +
                              static_cast<std::size_t>(digit - 1);
    const Candidate* candidate = result_.candidates.candidate_at(index);
    if (candidate != nullptr) {
      Candidate chosen = *candidate;
      commit_candidate(chosen, commit);
    }
    return true;
  }

  if (is_problematic_printable(ev)) {
    // 标点等可打印字符：先上屏首候选（或原始缓冲），再放行给应用。
    const Candidate* first = result_.candidates.page_first();
    if (first != nullptr) {
      Candidate chosen = *first;
      commit_candidate(chosen, commit);
    } else if (!buffer_.empty()) {
      commit_raw(commit);
    } else {
      clear_composition();
    }
    return false;
  }

  return true;
}

void StateMachine::on_focus_in(const Settings& cfg) {
  shift_detector_.reset();
  clear_composition();
  if (!cfg.remember_input_mode) {
    set_chinese_mode(true);
  }
}

void StateMachine::on_focus_out() {
  shift_detector_.reset();
  clear_composition();
}

void StateMachine::on_reset() {
  shift_detector_.reset();
  clear_composition();
}

void StateMachine::on_disable() {
  shift_detector_.reset();
  clear_composition();
}

void StateMachine::on_settings_changed(const Settings& cfg) {
  if (state_ == State::Composing) {
    recompute(cfg);
  }
}

void StateMachine::set_chinese_mode(bool chinese) {
  if (chinese_mode_ == chinese) {
    return;
  }
  chinese_mode_ = chinese;
  clear_composition();
}

}  // namespace yunhan
