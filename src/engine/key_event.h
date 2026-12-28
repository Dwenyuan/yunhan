#pragma once

#include <cstdint>

namespace yunhan {

enum class KeyEventType { Press, Release };

// 修饰键掩码（与 X11/IBus 的 state 位一致）。
namespace mod {
constexpr uint32_t kShift = 1u << 0;
constexpr uint32_t kControl = 1u << 2;
constexpr uint32_t kAlt = 1u << 3;
constexpr uint32_t kSuper = 1u << 6;
constexpr uint32_t kComboFilter = kControl | kAlt | kSuper;
}  // namespace mod

// 常用 XKB keysym 数值（避免逻辑层依赖 X11/IBus 头文件）。
namespace ks {
constexpr uint32_t kBackSpace = 0xff08;
constexpr uint32_t kTab = 0xff09;
constexpr uint32_t kReturn = 0xff0d;
constexpr uint32_t kEscape = 0xff1b;
constexpr uint32_t kHome = 0xff50;
constexpr uint32_t kLeft = 0xff51;
constexpr uint32_t kUp = 0xff52;
constexpr uint32_t kRight = 0xff53;
constexpr uint32_t kDown = 0xff54;
constexpr uint32_t kPageUp = 0xff55;
constexpr uint32_t kPageDown = 0xff56;
constexpr uint32_t kEnd = 0xff57;
constexpr uint32_t kKP_Enter = 0xff8d;
constexpr uint32_t kKP_Home = 0xff95;
constexpr uint32_t kKP_Up = 0xff97;
constexpr uint32_t kKP_PageUp = 0xff9a;
constexpr uint32_t kKP_PageDown = 0xff9b;
constexpr uint32_t kKP_End = 0xff9c;
constexpr uint32_t kKP_Down = 0xff99;
constexpr uint32_t kShift_L = 0xffe1;
constexpr uint32_t kShift_R = 0xffe2;
constexpr uint32_t kISO_Left_Tab = 0xfe20;
constexpr uint32_t kCaps_Lock = 0xffe5;
constexpr uint32_t kNum_Lock = 0xff7f;
constexpr uint32_t kControl_L = 0xffe3;
constexpr uint32_t kControl_R = 0xffe4;
constexpr uint32_t kAlt_L = 0xffe9;
constexpr uint32_t kAlt_R = 0xffea;
constexpr uint32_t kMeta_L = 0xffe7;
constexpr uint32_t kMeta_R = 0xffe8;
constexpr uint32_t kSuper_L = 0xffeb;
constexpr uint32_t kSuper_R = 0xffec;
constexpr uint32_t kHyper_L = 0xffed;
constexpr uint32_t kHyper_R = 0xffee;
constexpr uint32_t kISO_Level3_Shift = 0xfe03;
}  // namespace ks

struct KeyEvent {
  KeyEventType type = KeyEventType::Press;
  uint32_t keysym = 0;
  uint32_t keycode = 0;
  uint32_t state = 0;   // 修饰键掩码（不含 release 位）
  bool is_repeat = false;
  uint32_t unicode = 0;  // 可打印字符（无则为 0）
};

}  // namespace yunhan
