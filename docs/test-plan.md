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

## 3. 集成测试

- 环境：`dbus-run-session` 下启动独立 `ibus-daemon`，安装临时 component 与测试词库夹具。
- 用例：
  1. `ibus list-engine` 输出包含 `yunhan`；
  2. 激活引擎，模拟键入五笔码（如 `wqiy`）→ 候选更新 → 空格上屏，D-Bus 层收到 `commit_text` 为 `你`（不含标注）；
  3. 键入英文模式按键返回给应用（引擎 `process-key-event` 返回 `false`）；
  4. `reset` / 焦点切换后缓冲与 Shift 状态清空。
- 无 IBus 环境时跳过集成测试并在 CTest 中标记 `SKIP`，不判失败。

## 4. 手工验收 checklist（M4 前）

- [ ] GTK4 应用、Qt 应用、终端、XWayland 应用均可正常输入与上屏。
- [ ] 切换窗口焦点后单按 Shift_L 可切换中/英（重复 10 次，含快速切换）。
- [ ] 锁屏解锁后单按 Shift_L 可切换中/英。
- [ ] Shift_R 单按不触发任何切换；长按 Shift 不误触发；Shift+字母正常。
- [ ] 五笔 86 码表输入正确；拼音自动回退生效；前导 `'` 强制拼音。
- [ ] 拼音候选显示五笔编码；开关 `show-wubi-code` 后即时更新；上屏文本不含编码。
- [ ] 翻页/数字选择/回车行为/标点放行/Escape/Backspace 均符合 FR-6。
- [ ] 选词后重新输入，候选顺序体现用户词频；重启后在 `user.db` 中可见计数。
- [ ] 词库缺失、`user.db` 损坏时引擎不崩溃。
- [ ] 检查日志文件：不包含输入字母、缓冲、候选或上屏文本。

## 5. 性能与资源验证

- 按键→候选更新时间：使用 C++ 微基准（`tests/bench_*` 或临时开关）对典型 2～4 码查询取样 1000 次，取 P95 ≤ 10 ms。
- 内存：加载完整词库后读取 `/proc/<pid>/status` 的 `VmRSS` < 100 MB。
- 首次按键懒加载耗时：记录从启动到首次候选的耗时，确认不影响 IBus 拉起。

## 6. 里程碑测试门禁

| 里程碑 | 必须通过 |
|---|---|
| M0 | 构建通过；`ibus list-engine` 集成用例（或带跳过说明）；基础单元测试框架可运行 |
| M1 | WubiDict / Candidate 单测；数据测试全部通过；五笔上屏集成用例 |
| M2 | PinyinDict / 混输 / 标注单测；拼音与混输集成用例 |
| M3 | ShiftDetector / StateMachine 全表单测；UserDict 单测；手工 checklist 第 2～4、8～10 项 |
| M4 | 全套单测 + 集成 + 手工 checklist + 性能/内存验证 |
