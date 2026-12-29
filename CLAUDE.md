# 云汉五笔（yunhan）

面向 Linux 桌面的 IBus 输入法引擎，C++23 + CMake。

## 文档

- 架构设计：`docs/architecture.md`（开始开发前先读）
- 需求规格：`docs/requirements.md`
- 详细设计：`docs/detailed-design.md`
- 词库格式：`docs/data-format.md`
- 测试计划：`docs/test-plan.md`
- 已知问题与待修事项：`docs/known-issues.md`

## 当前状态

M4 已完成并做过一轮真实桌面验收（2026-12-29，GTK3/GTK4 Wayland、XWayland、gnome-terminal、焦点切换/Shift 均通过；Qt、锁屏解锁、候选窗视觉与性能实测待补）。后续待修事项见 `docs/known-issues.md`，逐项处理。

## 核心约束

- 基于 **IBus + C++**，不自研输入法框架或 Wayland 协议，不使用 Qt。
- 五笔 **86**；支持五笔拼音混输，拼音候选附带五笔编码。
- 拼音候选的 `display_text` 与 `commit_text` 必须分离（显示带编码，上屏只提交汉字）。
- Shift 检测由引擎自己维护；`focus-in` / `focus-out` / `reset` / `disable` 必须重置按键状态。
- 不记录用户输入内容到日志；调试日志默认关闭。
- 大词库不提交仓库：用 `scripts/fetch_dicts.py` 下载并校验，仓库只放小规模测试夹具。

## 构建与测试（脚手架建立后生效）

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## 代码约定

- 热路径不访问 SQLite；词库加载到内存结构后查询。
- 状态机逻辑（`src/engine/state_machine.*`、`shift_detector.*`）不依赖 IBus，便于单测。
- 依赖通过 pkg-config：`ibus-1.0`、`glib-2.0`、`sqlite3`。
- 提交信息简洁说明改动；不要提交词库原始数据或构建产物。
