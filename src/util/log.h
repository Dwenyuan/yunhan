#pragma once

namespace yunhan {

void set_debug_enabled(bool enabled) noexcept;
bool debug_enabled() noexcept;

// 仅记录事件元数据（不含用户输入内容）。
void log_event(const char* event) noexcept;

}  // namespace yunhan
