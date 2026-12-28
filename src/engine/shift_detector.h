#pragma once

#include <cstdint>

#include "engine/key_event.h"

namespace yunhan {

class ShiftDetector {
 public:
  enum class Result { None, SingleLeftClick, SingleRightClick };

  Result on_key(const KeyEvent& ev);
  void reset();
  [[nodiscard]] bool shift_held() const { return pressed_id_ != 0; }

 private:
  uint32_t pressed_id_ = 0;      // 物理键标识：keycode 优先，否则 keysym
  uint32_t pressed_keysym_ = 0;  // Shift_L / Shift_R
  bool dirty_ = false;           // 期间出现其他按键或重复
};

}  // namespace yunhan
