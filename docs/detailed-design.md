# 云汉五笔详细设计

> 版本：0.1（设计基线）
> 关联：`docs/architecture.md`、`docs/requirements.md`、`docs/data-format.md`、`docs/test-plan.md`。

## 1. 模块划分与依赖

```
src/
├── main.cpp
├── engine/            # 纯逻辑，不依赖 IBus
│   ├── key_event.h
│   ├── shift_detector.{h,cpp}
│   ├── candidate.{h,cpp}
│   └── state_machine.{h,cpp}
├── dict/              # 纯数据，不依赖 IBus
│   ├── dictionary_service.{h,cpp}
│   ├── wubi_dict.{h,cpp}
│   ├── pinyin_dict.{h,cpp}
│   ├── char_to_wubi.{h,cpp}
│   └── user_dict.{h,cpp}
├── config/
│   └── settings.{h,cpp}
├── ibus/              # 唯一依赖 IBus/GLib 的胶水层
│   └── engine.{h,cpp}
└── util/
    ├── utf8.{h,cpp}
    └── log.{h,cpp}
```

依赖方向：

```
ibus/engine ──► engine/state_machine ──► dict/dictionary_service ──► dict/*
     │                    │                       │
     └─► config/settings  └─► engine/candidate    └─► user_dict (SQLite 仅加载/批量写)
```

约束：`engine/`、`dict/`、`config/` 不包含任何 IBus 头文件；`state_machine` 只依赖抽象查询接口，便于单测注入假词库。

## 2. 核心数据结构

```cpp
// engine/key_event.h
struct KeyEvent {
  enum class Type { Press, Release };
  Type type;
  uint32_t keysym;        // XKB keysym，如 XKB_KEY_a / XKB_KEY_Shift_L
  uint32_t keycode;       // 物理键码（用于区分左右 Shift 与 repeat）
  uint32_t state;         // 修饰键掩码（Control/Mod1/Mod4/Shift 等）
  uint32_t unicode;       // 可打印字符（无则为 0）
  bool     is_modifier;   // 是否修饰键
};

// engine/candidate.h
enum class Source { Wubi, Pinyin };

struct Candidate {
  std::string commit_text;   // 只含汉字，用于上屏
  std::string display_text;  // 候选窗显示文本（含标注）
  std::string annotation;    // 五笔编码标注，可为空
  std::string query_key;     // 五笔编码或拼音序列（用于用户词频键）
  Source      source;
  double      score;
};

struct CandidateList {
  std::vector<Candidate> items;   // 已排序、已去重
  size_t page = 0;
  size_t page_size = 9;
  size_t selected = 0;            // 当前页内选中序号
  // 计算：page_count()、current_page()、select(index)、next_page()、prev_page()
};

// engine/state_machine.h
enum class State { Idle, Composing, EnglishDirect };
enum class Interpretation { None, Wubi, Pinyin, Mixed };

struct CompositionResult {
  std::string preedit;            // 显示缓冲，如 "nih"
  CandidateList candidates;
};

// 查询抽象：由 DictionaryService 实现，单测可替换
class CandidateProvider {
 public:
  virtual ~CandidateProvider() = default;
  virtual std::vector<Candidate> query_wubi(std::string_view buffer) = 0;
  virtual std::vector<Candidate> query_pinyin(std::string_view buffer) = 0;
  virtual std::string wubi_annotation(std::string_view text) = 0;
};
```

## 3. ShiftDetector

纯状态机，追踪按下中的 Shift 键：

```cpp
class ShiftDetector {
 public:
  // 返回 SingleClick 表示一次有效单击；需区分左右键时用 keysym
  enum class Result { None, SingleLeftClick, SingleRightClick };
  Result on_key(const KeyEvent& ev);
  void reset();                   // focus-in/focus-out/reset/disable 必须调用
  bool shift_held() const;
 private:
  uint32_t pressed_keycode_ = 0;  // 0 表示未按下
  uint32_t pressed_keysym_  = 0;
  bool     dirty_ = false;        // 期间是否出现其他按键或 repeat
};
```

规则：

| 事件 | 行为 |
|---|---|
| Shift_L/Shift_R Press（无 repeat） | 若已按下另一 Shift 键：置 `dirty_`；否则记录 `pressed_keycode_` |
| Shift 自动重复（state 含 repeat） | 仅当为当前按下键时忽略（不置 dirty）；其他键的 repeat 置 `dirty_` |
| 任意其他键 Press | `dirty_ = true`（不影响已记录状态） |
| 当前 Shift Release 且 `!dirty_` | 触发 SingleLeft/RightClick，清空状态 |
| 当前 Shift Release 且 `dirty_` | 不触发，清空状态 |
| 非当前 Shift Release / 无记录 | 忽略 |
| `reset()` | `pressed_keycode_=0; pressed_keysym_=0; dirty_=false` |

`focus-out` 后残留的按下状态由 `reset()` 清除；下一次 Shift 按下重新计数，因此不会出现 ibus-table 式残留。

## 4. InputStateMachine

### 4.1 内部状态

```cpp
struct InputState {
  State state = State::Idle;
  std::string buffer;             // 小写 a-z，不含前导 '
  bool force_pinyin = false;      // 本次组合前导 ' 标记
  bool chinese_mode = true;       // 与 EnglishDirect 对应
  CandidateList candidates;
  uint32_t page_size = 9;
  bool show_wubi_code = true;
  bool enter_commit_first = true; // enter-action == commit-first
  bool left_shift_toggles = true;
  bool remember_input_mode = true;
};
```

缓冲上限 32 个字符；超过时忽略后续字母（返回 `true` 消费）。

### 4.2 事件接口

```cpp
class StateMachine {
 public:
  explicit StateMachine(CandidateProvider& provider);
  // 返回 true 表示已消费该按键；false 表示交还给应用
  bool on_key(const KeyEvent& ev, const Settings& cfg, CommitCallback commit);
  void on_focus_in();
  void on_focus_out();
  void on_reset();
  void on_disable();
  const CompositionResult& result() const;
  State state() const;
};
```

`CommitCallback(std::string text)` 由 IBus 层注入，逻辑层不直接调用 IBus。

### 4.3 按键处理表

通用前置（所有状态）：

1. Modifier 事件（Shift_L/Shift_R 除外）：交给 `ShiftDetector`，不修改缓冲。
2. Shift 键事件：交给 `ShiftDetector`；若返回单击且 `left_shift_action == toggle-chinese-english`（左键）→ 切换 `chinese_mode`，清空组合；右键单击不动作。Shift 事件始终返回 `false`（让应用看到 Shift 释放，避免卡键）。
3. 带 `Control` / `Mod1`(Alt) / `Mod4`(Super) 掩码的按键：返回 `false`，不改变组合状态。

| 状态 | 按键 | 动作 | 消费 |
|---|---|---|---|
| EnglishDirect | 任意非 Shift 单击 | 无 | 否 |
| Idle | `a-z` | 进入 Composing，追加字母，重算候选 | 是 |
| Idle | `'` | 进入 Composing，`force_pinyin=true`，缓冲空 | 是 |
| Idle | 其他（含标点/空格/回车/退格） | 无 | 否 |
| Composing | `a-z` | 追加（≤32），重算 | 是 |
| Composing | `'` 且缓冲为空 | 置 `force_pinyin=true` | 是 |
| Composing | `'` 且缓冲非空 | 忽略 | 是 |
| Composing | `Backspace` | 弹出一个字母；缓冲空则回 Idle 并清候选 | 是 |
| Composing | `Escape` | 清空回 Idle | 是 |
| Composing | `Space` | 有候选：上屏首候选；无候选：上屏原始缓冲（含 force_pinyin 时的原始字母，不含 `'`）；回 Idle | 是 |
| Composing | `Enter` | 有候选且 `commit-first`：上屏首候选；否则上屏原始缓冲；回 Idle | 是 |
| Composing | `1`～`9`（主键盘/小键盘） | 序号在当前页范围内：上屏该候选并回 Idle；越界：忽略 | 是 |
| Composing | `Down`/`Page_Down` | 下一页（不循环），无下一页则忽略 | 是 |
| Composing | `Up`/`Page_Up` | 上一页（不循环），无上一页则忽略 | 是 |
| Composing | `Tab` / `Shift+Tab` | 当前页内下/上一个候选（不循环） | 是 |
| Composing | 其他可打印字符（标点） | 有候选：上屏首候选；无候选：上屏原始缓冲；回 Idle，**返回 false 放行该标点** | 否 |
| Composing | 其余未列按键 | 无 | 是 |

说明：

- 上屏后调用 `commit(text)`，随后清空缓冲/候选并更新 preedit。
- preedit 显示缓冲字母；前导 `'` 强制拼音时 preedit 显示 `'` + 缓冲（如 `'ni`）。
- 选词时调用 `UserDict::record(kind, query_key, commit_text)`（见第 6 节）。
- `on_focus_in`：清 ShiftDetector；清组合；若 `!remember_input_mode` 则 `chinese_mode=true`。
- `on_focus_out`：清 ShiftDetector；清组合（不提交未完成缓冲，符合 FR-7）。
- `on_reset` / `on_disable`：清 ShiftDetector 与组合。

## 5. 候选生成与排序

### 5.1 流程

```
recompute(buffer, force_pinyin):
  wubi = []
  if not force_pinyin and buffer 长度 1..4:
      wubi = provider.query_wubi(buffer)
  pinyin = provider.query_pinyin(buffer)
  merged = concat(wubi, pinyin)   // 五笔在前
  按 commit_text 去重（保留首次出现）
  截断到 max_candidates = 100
  重新分页：page=0, selected=0
```

- 拼接后不再跨源重排；各源内部已排序。
- 若两源都无候选，候选列表为空，preedit 仍显示缓冲字母。

### 5.2 五笔查询与排序

`WubiDict::query(prefix)`（五笔 86）：

1. 在按 `(code, text)` 排序的条目数组中二分定位 `[lower_bound(prefix), lower_bound(prefix_next))`，其中 `prefix_next` 为 `prefix` 末字符加 1（编码字符集 `a-y` 连续）。
2. 把条目分为精确组（`code == prefix`）与前缀组（`code` 以 prefix 开头且更长）。
3. 精确组按 `score = user_boost + weight` 降序（`weight` 来自同码内顺序，保留海峰码表排序），`text` 字典序兜底；精确组整体排在前缀组之前。
4. 前缀组：若存在 `freq > 0` 的候选，则过滤 `freq == 0` 的符号/生僻项（全部为零词频时不过滤）；按 `score = user_boost + log2(freq+1)*1000 + weight/1000` 降序、`text` 兜底。
5. `user_boost = 1000*log2(user_count+2)`（用户词频）。上限：前缀组取前 80 条，避免长前缀枚举过多。

### 5.3 拼音切分与查询

- 音节集合来自 `pinyin_syllables`，加载为 `unordered_set<string_view>` 与按长度降序排列的列表。
- DP 切分：`dp[i]` 表示前 `i` 个字母的所有合法切分（每个前缀最多保留 16 条，按切分音节数由少到多、再按字典序）。
  - 若存在完整切分：对每条切分序列 `s1 s2 ... sk`，精确查询 `pinyin_entries`（键 `"s1 s2 ... sk"`）。
  - 末尾未完整音节 `r`：对每个可完整切分的前缀 `s1 ... sk`（`k ≥ 1`），当 `r` 是某个合法音节的**真前缀**时，按键前缀 `"s1 ... sk r"` 范围查询 `pinyin_entries`（如 `nih` → 前缀 `"ni h"` 命中 `ni hao`）。
  - 若无任何完整切分：整段 buffer 按单音节前缀查询，且只保留单音节条目（单字候选）。
- 结果合并：同一 `text` 保留 score 最高者（同分取字典序更小的 pinyin）；每条记录 `query_key` 为条目完整音节序列 `entry.pinyin`（用于用户词频）。
- 排序：`score = weight + 200*(音节数-1)`（M3 加入用户词频后再加 `1000*log2(user_count+2)`），ties 按 `text` 字典序。
- 结果上限 100 条。

### 5.4 拼音候选五笔标注

```
annotation(text):
  if !show_wubi_code: return ""
  若 text 为单字: char_wubi[text]（缺失则空）
  否则:
    code = wubi_entries 中 text 的任一条精确整词编码（优先 4 码，其次最长）
    若无: 逐字查 char_wubi；任一缺字则整体为空；
         否则以单空格拼接
display_text = commit_text + (annotation.empty() ? "" : "  " + annotation)
```

## 6. DictionaryService 与内存索引

```cpp
class DictionaryService final : public CandidateProvider {
 public:
  bool load(const std::filesystem::path& db_path);   // 懒调用，首次按键时触发
  bool switch_pinyin(bool enabled);                  // 占位；v1 始终启用
  // CandidateProvider 接口实现
};
```

- **加载时机**：`main.cpp` 不加载词库；首次 `prompt`/按键需要查询时调用 `ensure_loaded()`（从引擎主线程同步加载，实测超 NFR-3 再改异步）。
- **默认路径**：`~/.local/share/yunhan/dict/yunhan.db`（`XDG_DATA_HOME` 优先）；可用环境变量 `YUNHAN_DICT_PATH` 覆盖（测试/调试用）。用户词频默认 `~/.local/share/yunhan/user.db`，可用 `YUNHAN_USER_DB_PATH` 覆盖。
- **WubiDict**：启动时加载五笔 86 码表（唯一支持版本）。
  ```cpp
  struct WubiEntry { std::string code; std::string text; int32_t weight; int32_t freq; };
  // entries_ 按 (code, text) 排序；weight 保留同码顺序，freq 用于前缀跨码排序
  ```
- **PinyinDict**：`entries_` 按 `pinyin` 排序的 `std::vector<PinyinEntry>` + 音节集合；前缀与精确查询均二分。
- **CharToWubi**：`unordered_map<std::string, std::string>`（单字 → 全码）。
- **UserDict**：`unordered_map<UserKey, int32_t>`；`record()` 累加并标记脏，达到 200 条脏数据立即批量 UPSERT；引擎侧另有选词后 2 秒防抖刷盘、30 秒定时刷盘，以及 `focus-out`/`disable`/退出时刷盘。查询只用内存表加分（`1000*log2(count+2)`），SQLite 不在按键热路径。损坏 `user.db` 改名 `.bak` 后以空表运行。
- **线程模型**：查询全部在引擎主线程（IBus 主循环）执行；`UserDict` 刷盘可以放到 GThread/GLib idle，写锁只在快照拷贝时短暂持有。
- **内存估算**：常见五笔码表约 3～10 万条、拼音词表约 20～50 万条，条目结构按字符串驻留/共享缓冲优化，目标 < 100 MB；实测超标再换紧凑编码（见 `docs/data-format.md` 待定事项）。

## 7. IBus 引擎胶水层

### 7.1 类型与主循环

- `YunhanEngine`：继承 `IBusEngine` 的 GObject 子类（`G_DEFINE_TYPE`），持有 `StateMachine`、`DictionaryService`、`Settings`。
- `main.cpp`：
  1. `ibus_init()`；
  2. 连接 bus，创建 `IBusFactory`，注册引擎名 `yunhan`；
  3. `ibus_main()` 进入主循环。
- component XML 与安装位置见 `docs/architecture.md` 5.2。

### 7.2 信号桥接

| 信号 | 处理 |
|---|---|
| `process-key-event` | 把 `IBusKeyEvent` 转 `KeyEvent`（含 release 与 repeat 掩码）→ `StateMachine::on_key()` → 更新 preedit/lookup table → 返回消费结果 |
| `focus-in` / `focus-in-id` | `StateMachine::on_focus_in()`，刷新界面属性 |
| `focus-out` / `focus-out-id` | `StateMachine::on_focus_out()`，隐藏 preedit/lookup |
| `reset` | `StateMachine::on_reset()` |
| `enable` / `disable` | 注册/清理属性，`on_disable()` |
| `property-activate` | 处理属性菜单激活项 |

- `commit` 回调：`ibus_engine_commit_text(self, ibus_text)`，其中文本为 `commit_text`。
- preedit：`ibus_engine_update_preedit_text()` 显示缓冲；无缓冲时清空/隐藏。
- 候选窗：`ibus_engine_update_lookup_table()`，每页 `page-size` 条；游标同步当前选中项。
  - 每条候选用 `IBusText`；`display_text` 中标注部分通过 `IBusAttrList` 加 `IBUS_ATTR_TYPE_FOREGROUND`（颜色 0x888888）弱化；`show-wubi-code=false` 时无标注也不附加属性（属性范围必须落在 `display_text` 字符长度内）。
  - 说明：GNOME Shell 50 候选窗只对 preedit 应用 `IBusText` 属性，候选列表按纯文本渲染，因此 GNOME Shell 下显示 `汉字  wqiy` 但无弱化色。
- 属性菜单：
  - `InputMode`（中/英，可见、可切换）；
  - `ShowWubiCode`：开关（绑定 GSettings `show-wubi-code`）；
  - `Preferences`：启动同目录（或 PATH 中）的 `yunhan-settings` GTK4 设置窗口，绑定全部 GSettings 配置项。

### 7.3 错误处理

- 词库缺失：记录不含用户数据的错误事件（引擎名、文件路径、错误码），以“无候选、缓冲可原样上屏”模式运行，不崩溃。
- GSettings 读取失败：使用默认值并记录错误事件。
- `UserDict` 写入失败：静默降级，仅在 debug 日志记录错误码。

## 8. 构建与安装

- CMake 目标：
  - `yunhan-core`（静态库：`engine/`、`dict/`、`config/`、`util/`）；
  - `yunhan-engine`（可执行：`main.cpp` + `ibus/engine.cpp`，链接 `yunhan-core`、`ibus-1.0`、`glib-2.0`/`gio-2.0`、`sqlite3`）；
  - 测试目标逐个链接 `yunhan-core`（不链接 IBus）。
- 安装：见 `docs/architecture.md` 第 6 节与 `scripts/install-user.sh`。

## 9. GSettings Schema

Schema id：`org.yunhan.ibus`。

| key | 类型 | 默认 | 范围/取值 | 说明 |
|---|---|---|---|---|
| `page-size` | `i` | `9` | 5～9 | 每页候选数 |
| `show-wubi-code` | `b` | `true` | — | 拼音候选显示五笔编码 |
| `left-shift-action` | `s` | `"toggle-chinese-english"` | `"toggle-chinese-english"` / `"disabled"` | 左 Shift 单击行为 |
| `remember-input-mode` | `b` | `true` | — | 焦点切换后保留中/英状态 |
| `enter-action` | `s` | `"commit-first"` | `"commit-first"` / `"commit-raw"` | 回车行为 |
| `debug-log` | `b` | `false` | — | 调试日志（不含输入内容） |

所有键变更通过 `GSettings::changed` 信号推送到 `StateMachine`，即时生效。

## 10. 关键设计决策记录

| 编号 | 决策 | 理由 |
|---|---|---|
| D-1 | `commit_text` 与 `display_text` 在候选模型层即分离 | 防止 IBus 层误把带标注的显示文本上屏（核心约束） |
| D-2 | `wubi_entries` 以 `(code, text)` 为主键 | 仅支持五笔 86，无需版本维度，结构更简单 |
| D-3 | 标注取单字最长全码；词组优先整词编码，否则逐字拼接 | 帮助记忆完整五笔字形，与架构文档示例一致 |
| D-4 | Shift 单击在释放时判定，focus 事件清空检测状态 | 根治 ibus-table 失焦后残留 `_prev_key` 导致 Shift 失灵 |
| D-5 | 五笔/拼音始终同时查询，五笔在前 | 统一体验，无需模式切换；前导 `'` 仅作临时强制 |
| D-6 | 词库 SQLite 只在加载/写回时访问，热路径全内存 | 满足 NFR-1 按键延迟 |
| D-7 | 词库加载延迟到首次输入 | 不拖慢 IBus 拉起与焦点切换（NFR-3） |
