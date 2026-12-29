#include "engine/key_event.h"
#include "engine/shift_detector.h"
#include "test_framework.h"

using yunhan::KeyEvent;
using yunhan::KeyEventType;
using yunhan::ShiftDetector;
using Result = ShiftDetector::Result;

namespace {

KeyEvent shift_press(uint32_t keysym, uint32_t keycode, bool repeat = false) {
  KeyEvent ev;
  ev.type = KeyEventType::Press;
  ev.keysym = keysym;
  ev.keycode = keycode;
  ev.is_repeat = repeat;
  return ev;
}

KeyEvent shift_release(uint32_t keysym, uint32_t keycode) {
  KeyEvent ev;
  ev.type = KeyEventType::Release;
  ev.keysym = keysym;
  ev.keycode = keycode;
  return ev;
}

KeyEvent letter_press(char c) {
  KeyEvent ev;
  ev.type = KeyEventType::Press;
  ev.keysym = static_cast<uint32_t>(static_cast<unsigned char>(c));
  ev.keycode = 38;
  ev.unicode = ev.keysym;
  return ev;
}

}  // namespace

int main() {
  // 左键单击
  {
    ShiftDetector d;
    YH_EXPECT_TRUE(d.on_key(shift_press(yunhan::ks::kShift_L, 50)) == Result::None);
    YH_EXPECT_TRUE(d.shift_held());
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) ==
                   Result::SingleLeftClick);
    YH_EXPECT_TRUE(!d.shift_held());
  }
  // 右键单击
  {
    ShiftDetector d;
    d.on_key(shift_press(yunhan::ks::kShift_R, 62));
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_R, 62)) ==
                   Result::SingleRightClick);
  }
  // 长按自动重复不置 dirty
  {
    ShiftDetector d;
    d.on_key(shift_press(yunhan::ks::kShift_L, 50));
    d.on_key(shift_press(yunhan::ks::kShift_L, 50, true));
    d.on_key(shift_press(yunhan::ks::kShift_L, 50, true));
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) ==
                   Result::SingleLeftClick);
  }
  // Shift+字母不触发
  {
    ShiftDetector d;
    d.on_key(shift_press(yunhan::ks::kShift_L, 50));
    d.on_key(letter_press('a'));
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) == Result::None);
  }
  // 左右同按不触发
  {
    ShiftDetector d;
    d.on_key(shift_press(yunhan::ks::kShift_L, 50));
    d.on_key(shift_press(yunhan::ks::kShift_R, 62));
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) == Result::None);
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_R, 62)) == Result::None);
  }
  // 失焦残留：reset 后释放不触发，后续完整单击触发一次
  {
    ShiftDetector d;
    d.on_key(shift_press(yunhan::ks::kShift_L, 50));
    d.reset();
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) == Result::None);
    d.on_key(shift_press(yunhan::ks::kShift_L, 50));
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) ==
                   Result::SingleLeftClick);
  }
  // 无按下释放
  {
    ShiftDetector d;
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) == Result::None);
  }

  // 非 Shift 释放不影响状态
  {
    ShiftDetector d;
    KeyEvent rel = letter_press('a');
    rel.type = KeyEventType::Release;
    YH_EXPECT_TRUE(d.on_key(rel) == Result::None);
  }
  // keycode 为 0 时使用 keysym 作为按键身份
  {
    ShiftDetector d;
    YH_EXPECT_TRUE(d.on_key(shift_press(yunhan::ks::kShift_L, 0)) == Result::None);
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 0)) ==
                   Result::SingleLeftClick);
  }
  // Shift 按住期间其他键自动重复也置 dirty
  {
    ShiftDetector d;
    d.on_key(shift_press(yunhan::ks::kShift_L, 50));
    KeyEvent repeat = letter_press('a');
    repeat.is_repeat = true;
    d.on_key(repeat);
    YH_EXPECT_TRUE(d.on_key(shift_release(yunhan::ks::kShift_L, 50)) == Result::None);
  }
  return yunhan::test::summary("shift_detector");
}
