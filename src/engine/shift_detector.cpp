#include "shift_detector.h"

namespace yunhan {
namespace {

bool is_shift_keysym(uint32_t keysym) {
  return keysym == ks::kShift_L || keysym == ks::kShift_R;
}

uint32_t key_identity(const KeyEvent& ev) {
  return ev.keycode != 0 ? ev.keycode : ev.keysym;
}

}  // namespace

ShiftDetector::Result ShiftDetector::on_key(const KeyEvent& ev) {
  const bool shift_key = is_shift_keysym(ev.keysym);
  const uint32_t id = key_identity(ev);

  if (ev.type == KeyEventType::Release) {
    if (!shift_key) {
      return Result::None;
    }
    if (pressed_id_ == 0) {
      return Result::None;
    }
    if (id != pressed_id_) {
      return Result::None;
    }
    Result result = Result::None;
    if (!dirty_) {
      result = pressed_keysym_ == ks::kShift_L ? Result::SingleLeftClick
                                               : Result::SingleRightClick;
    }
    pressed_id_ = 0;
    pressed_keysym_ = 0;
    dirty_ = false;
    return result;
  }

  // Press
  if (shift_key) {
    if (pressed_id_ == 0) {
      pressed_id_ = id;
      pressed_keysym_ = ev.keysym;
      dirty_ = false;
    } else if (id != pressed_id_) {
      dirty_ = true;  // 左右 Shift 同按
    }
    // 同一 Shift 的自动重复或再次按下不置 dirty。
    return Result::None;
  }

  if (ev.is_repeat) {
    if (pressed_id_ != 0) {
      dirty_ = true;
    }
    return Result::None;
  }

  if (pressed_id_ != 0) {
    dirty_ = true;
  }
  return Result::None;
}

void ShiftDetector::reset() {
  pressed_id_ = 0;
  pressed_keysym_ = 0;
  dirty_ = false;
}

}  // namespace yunhan
