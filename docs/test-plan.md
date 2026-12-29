# 云汉五笔测试计划

> 版本：0.1（设计基线）
> 关联：`docs/requirements.md`、`docs/detailed-design.md`、`docs/architecture.md` 第 7 节。

## 1. 测试层次

| 层次 | 范围 | 依赖 IBus | 运行方式 |
|---|---|---|---|
| 单元测试 | `shift_detector`、`state_machine`、`candidate`、`wubi_dict`、`pinyin_dict`、`char_to_wubi`、`user_dict`、`utf8` | 否 | `ctest` |
| 数据测试 | `build_dict.py` 黄金样本、`fetch_dicts.py` 校验逻辑 | 否 | `ctest`（Python） |
| 集成测试 | 引擎注册与 D-Bus 按键→上屏流程 | 是 | `dbus-run-session` 脚本 |
| 手工验收 | 真实桌面应用与焦点/锁屏场景 | 是 | checklist |

默认构建不包含 IBus 集成测试所需的真实桌面；单元测试必须无网络、无用户数据依赖，只读 `tests/fixtures/` 与临时目录。

## 2. 单元测试用例

### 2.1 ShiftDetector

| 用例 | 输入 | 期望 |
|---|---|---|
| 左键单击 | Shift_L Press → Release | SingleLeftClick |
| 右键单击 | Shift_R Press → Release | SingleRightClick |
| 长按 | Shift_L Press → 自动重复 x N → Release | SingleLeftClick 一次 |
| Shift+字母 | Shift_L Press → `a` Press → Shift_L Release | None |
| 左右同按 | Shift_L Press → Shift_R Press → Shift_L Release → Shift_R Release | None |
| 失焦残留 | Shift_L Press → `reset()` → Shift_L Release | None；随后再次完整单击触发一次 |
| 无按下释放 | Shift_L Release | None |

### 2.2 StateMachine

覆盖 `docs/detailed-design.md` 4.3 按键处理表的每一行，另加：

- 失焦后 Shift 单击：`Shift_L Press → on_focus_out → Shift_L Release → on_focus_in → Shift_L Press/Release` 只切换一次，状态不卡死。
- `remember-input-mode=false` / `true` 下 `on_focus_in` 的行为。
- 前导 `'`：`'` + `ni` 只产生拼音候选；`'` 后 `Escape` 清空；后续组合不再带强制标记。
- 无候选时 Space/Enter 上屏原始缓冲（不含 `'`）；有候选时按 `enter-action` 分支。
- 标点：有候选时先上屏首候选、再返回 `false` 放行标点；无候选时清空并放行。
- Ctrl/Alt/Super 组合键返回 `false` 且不改变缓冲。
- 缓冲超过 32 字母忽略追加。
- 分页/选中边界：首页 Up 不动、末页 Down 不动、Tab 不循环；数字越界不改变状态。
- `show-wubi-code` 切换后重算标注。

### 2.3 Candidate / 候选合并

- `commit_text` 与 `display_text` 分离：拼音候选 `display_text` 含 `  wqiy`，`commit_text` 为 `你`。
- 五笔与拼音同文本去重，保留五笔在前的一条。
- 五笔优先顺序：精确码组在前缀码组之前；同组按用户词频 + 词库权重 + 字典序。
- 截断上限 100 条、分页映射（页数、页内序号、选中项）正确。
- 标注规则：单字取全码；词组优先整词码，缺则逐字拼接；缺字整体不标注。

### 2.4 WubiDict / CharToWubi

- 前缀查询返回所有以缓冲开头编码的条目；精确查询与前缀分开。
- 精确组排序不受 `freq` 影响（保持同码码表顺序）；前缀组按 `freq` 降序，并在存在正词频候选时过滤 `freq == 0` 的符号/生僻项；用户词频 boost 可提升前缀候选；前缀组全为零词频时不过滤。
- 缓冲长度 > 4 返回空。
- `char_wubi` 派生规则：多编码取最长码，同长取 weight 大者，再字典序。
- 排序稳定性（同分按文本）。

### 2.5 PinyinDict

- 切分：`nihao` → `ni hao`；`xian` 同时得到 `xian` 与 `xi an` 的解释。
- 末尾未完整音节：`nih` 返回 `ni hao` 对应候选；`n` 返回单音节前缀候选。
- 非法字母串（如 `vvv`）无候选且不崩溃。
- 多音字/多音词条目均可出现且去重。
- 词优先于单字排序、用户词频加分。
- 音节集合来自词库元数据。

### 2.6 UserDict

- `record()` 累加并在查询中提升对应候选。
- 达到批量阈值或定时后落盘；重启加载后计数保留。
- 损坏的 `user.db`：改名备份、以空表运行、不抛异常。

### 2.7 数据测试（Python）

- `tests/fixtures/` 小词表 → `build_dict.py --check` 输出与期望摘要一致（忽略 `built_at`）。
- 非法编码（`z`、超长、非小写）、重复主键取最大权重、缺音节等校验规则各自有失败用例，退出码非零。
- `fetch_dicts.py`：SHA256 不匹配时退出非零且不保留临时文件（使用本地 `file://` 夹具或 mock）。
- 确定性：同一输入两次构建得到完全相同的表内容。
- `configure-app-ime.py` 扫描测试：临时 desktop 项与假 Electron 目录、Flutter 不误判、snap/flatpak、幂等、用户自定义跳过、`--dry-run`、`--restore`、旧版覆盖迁移。

## 3. 集成测试

- 环境：`dbus-run-session` 下启动独立 `ibus-daemon`，安装临时 component 与测试词库夹具。
- 用例：
  1. `ibus list-engine` 输出包含 `yunhan`；
  2. 激活引擎，模拟键入五笔码（如 `wqiy`）→ 候选更新 → 空格上屏，D-Bus 层收到 `commit_text` 为 `你`（不含标注）；
  3. 键入英文模式按键返回给应用（引擎 `process-key-event` 返回 `false`）；
  4. `reset` / 焦点切换后缓冲与 Shift 状态清空。
- 无 IBus 环境时跳过集成测试并在 CTest 中标记 `SKIP`，不判失败。

## 4. 手工验收 checklist（M4 前）

- [x] GTK3/GTK4 Wayland 应用正常输入与上屏（2026-12-29 实测，见 4.1）。
- [x] XWayland 应用正常输入与上屏（GTK3 `GDK_BACKEND=x11` 实测）。
- [x] 终端应用正常输入与上屏（gnome-terminal Wayland 实测）。
- [x] Qt6 Widgets（Wayland）应用正常输入与上屏（2026-12-29 实测，见 4.1；Qt xcb 模式未测）。
- [x] 切换窗口焦点后单按 Shift_L 可切换中/英（两个 GTK4 窗口 Alt+Tab，含连续快速切换 10 次）。
- [x] 锁屏解锁后回到应用中单按 Shift_L 可切换中/英（用户手动验证 2026-12-29；验证的是引擎状态恢复，不要求在锁屏密码框输入中文，见 KI-4）。
- [x] Shift_R 单按不触发任何切换；Shift+字母正常；模拟重复 Shift 按下只切换一次。
- [x] 五笔 86 码表输入正确；拼音自动回退生效；前导 `'` 强制拼音。
- [x] 拼音候选显示文本与标注属性：集成测试校验 `UpdateLookupTable` 中 `你好  wqvb` 与 `IBusAttrList` 前景色范围，以及 `show-wubi-code` 开/关；GNOME Shell 50 候选窗忽略候选属性（仅显示纯文本标注），已记录（见 KI-2）。
- [x] 翻页/数字选择/回车行为/标点放行/Backspace 符合 FR-6；Escape 由状态机单测覆盖，真实桌面未单独验证。
- [x] 选词后重新输入候选顺序体现用户词频；`user.db` 计数与持久化由单测/IBus 集成测试覆盖。
- [x] 词库缺失、`user.db` 损坏时引擎不崩溃（单测覆盖）。
- [x] 日志不包含输入字母、缓冲、候选或上屏文本（代码审查 + `test_log`）。

### 4.1 真实桌面验收记录（2026-12-29）

- 环境：Ubuntu GNOME Wayland（5120×2880），IBus 1.5.34-rc2，真实 11 MB `yunhan.db`（五笔 193,680 条 + 拼音 65,125 条），用户级安装（`~/.local/libexec/yunhan/` + `~/.local/share/ibus/component/yunhan.xml` + `~/.config/environment.d/90-yunhan-ibus.conf`）。
- 方式：`ibus-daemon --panel disable --cache=refresh` 带 `IBUS_COMPONENT_PATH` 启动；`ibus engine yunhan` 切到引擎；用真实 GTK/终端窗口 + `ydotool` 输入，读取控件内容/文件验证；测试后已恢复原引擎 `table:wubi-haifeng86` 与原 GNOME 输入源列表。
- 通过项：
  - GTK3 Wayland：五笔、拼音回退、前导 `'`、混排顺序（`nih`+4 → 你好）、数字选词、翻页、标点放行、无候选原样上屏、Backspace、Shift_L/Shift_R 行为、Shift+字母、模拟重复 Shift、`gsettings enter-action` 即时生效。
  - GTK4 Wayland：`wqiy` + 空格 → `你`。
  - XWayland（GTK3 `GDK_BACKEND=x11`）：`wqiy` + 空格 → `你`。
  - 终端（gnome-terminal Wayland）：`wqiy` → `你`，`nihao` → `你好`。
  - Qt6 Widgets（Wayland）：`wqiy` → `你`、`nihao` → `你好`、`ni` → `悄`、`'ni` → `你`、`nih`+`2` → `你好`、`a`+空格 → `其`（用户词频学习生效）、`Shift_L` 切换（`abc你`）、`Shift_R` 不切换（`你`）。
  - 焦点切换：两个 GTK4 窗口 Alt+Tab；组合到一半切走再切回按空格插入字面空格（确认 focus-out 清空组合）；切换后 Shift_L 切换中/英正常；连续快速 Alt+Tab 10 次后仍正常；第二个窗口同样正常。
  - 候选标注（KI-2）：通过 IBus 信号断言 `UpdateLookupTable` 显示文本与 `IBusAttrList` 前景色/范围，以及 `show-wubi-code` 开/关/再开；GNOME Shell 50 候选窗仅渲染纯文本标注（已核实）。
- 后续事项：性能/内存实测（KI-5）、`Preferences` 设置窗口（KI-6）、演示素材（KI-8）、覆盖率补强（KI-10）均已完成，记录见 `docs/known-issues.md`。

## 5. 性能与资源验证

由 `tests/bench_latency.cpp`（CTest `bench_latency`）自动验证（2026-12-29 实测）：

- 按键→候选更新时间：8 组典型序列共 5,700 次按键，P50 0.022 ms / P95 4.210 ms / P99 4.898 ms / Max 6.042 ms（目标 P95 ≤ 10 ms，通过）。
- 内存：加载完整 11 MB 词库后 RSS 70.8 MB，峰值 71.1 MB（目标 < 100 MB，通过）。
- 首次按键懒加载耗时：`ensure_loaded()` 219.62 ms（一次性成本，不影响 IBus 拉起）。
- 注：阈值超标时基准返回非零；词库不存在时跳过。

## 6. 里程碑测试门禁

| 里程碑 | 必须通过 |
|---|---|
| M0 | 构建通过；`ibus list-engine` 集成用例（或带跳过说明）；基础单元测试框架可运行 |
| M1 | WubiDict / Candidate 单测；数据测试全部通过；五笔上屏集成用例 |
| M2 | PinyinDict / 混输 / 标注单测；拼音与混输集成用例 |
| M3 | ShiftDetector / StateMachine 全表单测；UserDict 单测；手工 checklist 第 2～4、8～10 项 |
| M4 | 全套单测 + 集成 + 手工 checklist + 性能/内存验证 |
