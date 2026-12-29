# 云汉五笔（yunhan）架构设计

> 版本：0.1（设计稿）  
> 状态：仅文档阶段，代码尚未开始。

## 1. 背景与目标

现有 IBus + `ibus-table`（海峰五笔 86）在实际使用中有两个痛点：

1. 切换窗口焦点或锁屏解锁后，单按 Shift 无法切换中/英文，必须先用 Super+Space 切一次其他输入源恢复。
2. 五笔查不到字形时无法用拼音继续输入；且 ibus-table 的拼音模式需要手动切换（右 Shift），不会按需自动回退。

本项目开发一个独立的 **IBus 输入法引擎**，目标：

- **五笔 86**（唯一支持的码表版本）；词库可更新。
- **五笔 + 拼音混输**：始终同时评估五笔与拼音解释，五笔可匹配时优先五笔，无法匹配时自动回退拼音；不设纯拼音/纯五笔模式，统一通过候选排序与前导 `'` 临时强制拼音来覆盖两种使用习惯。
- **拼音候选附带五笔编码**：输入拼音时，在候选字/词旁以弱化样式显示对应五笔编码，帮助记忆字形。
- **可靠的 Shift 中/英文切换**：引擎自己维护按键状态，在 `focus-in`/`focus-out`/`reset` 时清理状态，不依赖上一次按键残留。
- 复用 IBus 现有生态（GTK/Qt/Wayland/XWayland 输入集成、ibus-daemon 调度），不自研输入法框架或 Wayland 协议。

### 非目标（v1）

- 不实现整句语言模型、云输入、账号同步。
- 不做独立皮肤/候选窗渲染框架（使用 IBusLookupTable，候选窗由 IBus/桌面环境绘制）。
- 不支持 Windows/macOS。

## 2. 技术选型

| 项 | 选择 | 说明 |
|---|---|---|
| 语言 | C++23 | 现代 C++，便于与 GObject/IBus C API 集成 |
| 构建 | CMake + pkg-config | 输出 `yunhan-engine` |
| 输入法框架 | IBus 1.0 C API | GObject 子类化 `IBusEngine` |
| 基础库 | GLib / GIO / GSettings | 主循环、UTF-8、配置 |
| 词库格式 | SQLite（原始/转换）+ 内存索引 | 热路径不查 SQLite |
| 测试 | 自研轻量断言 + CTest | 核心状态机不依赖 IBus |

依赖：

```bash
sudo apt install build-essential cmake pkg-config \
  libibus-1.0-dev libglib2.0-dev libsqlite3-dev
```

## 3. 总体架构

```
┌──────────────────────────┐
│  应用（GTK / Qt / 终端）  │
│  Wayland / XWayland      │
└────────────┬─────────────┘
             │ 输入上下文 / 按键事件 / 提交文本
┌────────────▼─────────────┐
│        ibus-daemon       │
└────────────┬─────────────┘
             │ D-Bus（org.freedesktop.IBus.Engine）
┌────────────▼─────────────────────────────────┐
│            yunhan-engine                  │
│                                              │
│  KeyEvent ──► ShiftDetector                  │
│                   │                          │
│                   ▼                          │
│  ┌────────────────────────────────────────┐  │
│  │ InputStateMachine                      │  │
│  │  Idle / Composing(Wubi) /              │  │
│  │  Composing(Pinyin) / EnglishDirect     │  │
│  └──────────────┬─────────────────────────┘  │
│                 │ 查询                      │
│  ┌──────────────▼───────────┐   ┌─────────┐  │
│  │ DictionaryService        │◄──│ Settings│  │
│  │  WubiTrie (86)           │   │ GSettings│ │
│  │  PinyinIndex             │   └─────────┘  │
│  │  CharToWubi (反查)        │                │
│  │  UserDict (用户词频)      │                │
│  └──────────────────────────┘                │
│                 │                            │
│                 ▼                            │
│  CandidateList + IBusLookupTable / Preedit   │
└──────────────────────────────────────────────┘
```

- 引擎作为 IBus component 注册，由 `ibus-daemon` 按需拉起，不需要常驻守护进程。
- 所有键盘输入处理、候选排序、上屏文本选择都在引擎内完成；IBus 只负责事件分发、候选窗显示与最终 `commit_text`。
- **引擎内不打印用户输入内容**；调试日志默认关闭，开启时也需显式 opt-in。

## 4. 目录结构

```
yunhan/
├── CMakeLists.txt
├── README.md
├── CLAUDE.md
├── docs/
│   ├── architecture.md          # 本文档
│   ├── requirements.md          # 需求规格
│   ├── detailed-design.md       # 详细设计
│   ├── data-format.md           # 词库格式与转换约定
│   └── test-plan.md             # 测试计划
├── LICENSES/                    # 随包分发的第三方许可证全文
├── src/
│   ├── main.cpp                 # 进程入口，注册 IBus engine GType
│   ├── version.{h,cpp}
│   ├── settings/main.cpp        # GTK4 设置窗口（yunhan-settings）
│   ├── ibus/
│   │   └── engine.{h,cpp}       # IBusEngine GObject 子类，信号桥接
│   ├── engine/
│   │   ├── state_machine.{h,cpp}# 纯逻辑状态机（可单测）
│   │   ├── shift_detector.{h,cpp}
│   │   ├── candidate.{h,cpp}    # 候选模型（显示文本 / 上屏文本）
│   │   └── key_event.h
│   ├── dict/
│   │   ├── dictionary_service.{h,cpp}
│   │   ├── wubi_dict.{h,cpp}    # 五笔码表 + 前缀索引
│   │   ├── pinyin_dict.{h,cpp}  # 拼音音节/词频 + 切分
│   │   ├── char_to_wubi.{h,cpp} # 汉字 -> 五笔编码反查
│   │   └── user_dict.{h,cpp}    # 用户词频（独立 SQLite）
│   ├── config/
│   │   └── settings.{h,cpp}     # GSettings 封装
│   └── util/
├── data/
│   ├── component/yunhan.xml.in   # IBus component 描述模板
│   ├── schemas/org.yunhan.ibus.gschema.xml
│   ├── icons/yunhan.svg
│   ├── THIRD_PARTY.md            # 第三方词库来源/许可登记
│   ├── syllables.txt             # 合法拼音音节表
│   └── raw/                      # 下载的原始词库（gitignore）
├── scripts/
│   ├── fetch_dicts.py           # 下载词库 + SHA256 校验
│   ├── build_dict.py            # 原始码表 -> SQLite
│   ├── install-user.sh          # 用户级安装
│   └── make-release.sh          # 发布打包（tar.gz / deb，预打包词库）
├── tests/
│   ├── fixtures/                # 小规模测试码表（可入库）
│   └── test_*.cpp / test_*.py
```

## 5. 引擎设计

### 5.1 IBus 集成

- 实现 `IBusEngine` 子类（C++ 内部逻辑 + GObject 类型注册），核心信号：

| 信号 | 处理 |
|---|---|
| `process-key-event` | 主入口：`ShiftDetector` → `InputStateMachine` → 返回 `TRUE/FALSE` |
| `focus-in` / `focus-in-id` | 重置按键序列与组合状态；恢复面板属性 |
| `focus-out` / `focus-out-id` | 提交或清空未完成 preedit；**清空 Shift 检测状态** |
| `reset` | 清空输入缓冲、候选、preedit、按键序列 |
| `enable` / `disable` | 注册/清理 IBus 属性菜单 |

- 候选窗：`IBusLookupTable`（每页 9 条，可配置），`IBusText` 通过 `IBusAttrList` 对附加显示信息（五笔编码）做弱化颜色（GNOME Shell 候选窗忽略候选属性，退化为纯文本标注显示）。
- 上屏：`commit_text` 使用 **独立的上屏文本**，不是候选显示文本。例如拼音候选显示 `你  wqiy`，上屏只提交 `你`。
- 属性菜单（顶栏小菜单）：中/英文状态、显示五笔编码开关、设置入口。

### 5.2 IBus component 注册

`data/component/yunhan.xml.in` 描述：

```xml
<component>
  <name>org.yunhan.IBus</name>
  <description>云汉五笔输入法</description>
  <version>0.1.0</version>
  <exec>@ENGINE_EXEC@</exec>
  <engines>
    <engine>
      <name>yunhan</name>
      <language>zh_CN</language>
      <icon>yunhan</icon>
      <layout>us</layout>
      <longname>云汉五笔</longname>
      <description>五笔 86 / 拼音混输输入法</description>
      <rank>50</rank>
    </engine>
  </engines>
</component>
```

- 用户级安装：`~/.local/share/ibus/component/yunhan.xml` + `~/.local/bin/yunhan-engine`（或 `~/.local/libexec/yunhan/`），`ibus restart` 后 `ibus list-engine` 应出现 `yunhan`。
  - 注意：IBus 1.5.x（含 1.5.34）的 `ibus_registry_load()` 默认只扫描系统 component 目录，用户目录需通过 `IBUS_COMPONENT_PATH=/usr/share/ibus/component:~/.local/share/ibus/component` 加入（`scripts/install-user.sh` 会写入 `~/.config/environment.d/90-yunhan-ibus.conf`，重新登录后生效）。
- 系统级安装：`/usr/local/bin/yunhan-engine`、`/usr/local/share/ibus/component/`。

### 5.3 状态机

状态：

- `Idle`：无组合输入。
- `Composing`：有输入缓冲 `buffer`（小写字母序列）；解释方式 `Interpretation::Wubi` / `Pinyin` / `Mixed`。
- `EnglishDirect`：直通英文模式，普通按键直接交给应用。

按键处理流程：

```
KeyEvent(keysym, keycode, state)
  ├─ release 事件 ──► ShiftDetector 检查是否单按 Shift → 切换中/英文/直通
  ├─ EnglishDirect：除中/英文切换外直接返回 FALSE（交给应用）
  ├─ Composing：
  │    Backspace → 删除缓冲末尾，重算候选
  │    Escape    → 清空缓冲/preedit
  │    Enter     → 提交原始缓冲/首候选（按配置）
  │    1..9/Space → 选择并上屏对应候选（显示文本≠上屏文本）
  │    Up/Down/PgUp/PgDn/Tab → 翻页/移动
  │    a-z       → 追加缓冲，重算候选
  │    其他标点  → 上屏首候选后按标点处理
  └─ Idle：a-z 开始组合；Shift 单按切换中/英文
```

**Shift 检测（解决失焦后失灵）**：

- 独立 `ShiftDetector`：记录本次按下的键，只有「按下 Shift_L/Shift_R → 期间无其他键 → 同键释放」才算一次单击；忽略自动重复（repeat）。
- `Shift_L` 默认切换中/英文；`Shift_R` 无默认动作（不提供五笔/拼音模式切换）。
- `focus-in` / `focus-out` / `reset` / `disable` 必须清空 `pressed_key` 等状态，避免像 ibus-table 那样使用上一窗口残留的 `_prev_key`。
- 单元测试必须覆盖：`Shift_L 按下 → focus_out → Shift_L 释放 → focus_in → Shift_L 按下/释放` 应只触发一次切换，不能卡死或双触发。

> 说明：如果焦点切换后 IBus/GNOME 完全没有把按键事件送给引擎，引擎层无能为力；需通过调试日志区分是「引擎状态 bug」还是「上层事件丢失」，必要时提供配置/上游修复方案。

### 5.4 候选生成与混输策略

输入缓冲只有小写字母（`a-z`）。引擎不区分纯五笔/纯拼音模式，始终同时评估：

1. **五笔解释**：用五笔前缀索引查 `buffer`。
   - 有精确候选或前缀候选 → 生成五笔候选（按词频/用户词频/长度排序）。
   - 五笔码最长 4 码；长度超过 4 且无匹配时必然走拼音。
2. **拼音解释**：将 `buffer` 按拼音音节切分（动态规划/最长匹配），查拼音词库。
3. **合并**：
   - 五笔候选优先展示，拼音候选紧随其后；五笔无匹配（或缓冲长度 > 4）时仅展示拼音候选。
   - 两种解释都合法时（如 `ni` 既是五笔前缀又是拼音），五笔候选在前，拼音候选随后，用户可直接数字选择。
   - 输入过程中可用前导 `'` 临时强制本次按拼音解释（preedit 显示 `'` + 缓冲）；除此之外不设纯五笔/纯拼音模式。

**拼音候选显示五笔编码**：

- 逐字反查表 `char_to_wubi` 给出每个汉字的主五笔码（五笔 86 全码）。
- 单字候选：`你  wqiy`
- 词组候选：优先用该词在五笔词表中的整词编码；没有则逐字拼接（如 `ni'hao` 对应 `你好  wqiy vbg`，具体格式后续定）。
- 展示文本用 `IBusText` 属性把五笔编码部分设为弱化色；候选数据保存 `commit_text` 与 `display_text` 两套字符串。

### 5.5 数据与词库

**数据源（下载脚本管理，不直接入库）**：

- 五笔 86 码表：优先选择许可清晰、更新活跃的公开词库（如海峰五笔 v10 BSD-3-Clause、Rime 五笔 86、ibus-table-wubi 系列等），需在 `data/THIRD_PARTY.md` 记录来源、版本、许可证、SHA256。
- 拼音词库：拼音音节表 + 词频/短语数据（可来自开源拼音词库或 Rime 方案），同样记录许可。
- 如果候选来源许可不适合直接再分发，只提供 `scripts/fetch_dicts.py` 下载，不将原始大文件提交仓库。

**构建期转换**（`scripts/build_dict.py`）：

- 原始文本（如 `wubi86.txt`）→ SQLite 工作库：

```sql
-- 完整模式（含 meta / pinyin_syllables / 约束）见 docs/data-format.md
CREATE TABLE wubi_entries (
  code   TEXT NOT NULL,   -- 五笔 86 编码 a-y，1..4 位
  text   TEXT NOT NULL,   -- 汉字/词
  weight INTEGER NOT NULL DEFAULT 0,  -- 同码内顺序权重
  freq   INTEGER NOT NULL DEFAULT 0,  -- 全局词频（前缀排序）
  PRIMARY KEY (code, text)
);
CREATE INDEX idx_wubi_code ON wubi_entries(code);

CREATE TABLE char_wubi (  -- 汉字 -> 主五笔编码反查（标注用，取最长全码）
  text TEXT NOT NULL,
  code TEXT NOT NULL,
  PRIMARY KEY (text)
);

CREATE TABLE pinyin_entries (
  pinyin TEXT NOT NULL,   -- 无调音节，空格分隔，如 "ni hao"
  text   TEXT NOT NULL,
  weight INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (pinyin, text)
);
```

**运行时加载**：

- `DictionaryService` 启动时把 SQLite 加载为内存结构：
  - 五笔：按编码排序的数组 / Trie，支持按前缀枚举候选；
  - 拼音：音节集合 + 以音节序列为 key 的映射；
  - `char_to_wubi`：哈希表，O(1) 反查；
  - 用户词频：独立 `~/.local/share/yunhan/user.db`，异步批量写回。
- 热路径只读内存结构，目标按键→候选 < 10 ms，内存占用 < 100 MB。
- 启动加载可延迟到首次按键/配置懒加载，避免影响 IBus 拉起速度。

### 5.6 配置（GSettings）

Schema：`org.yunhan.ibus`，安装到 `~/.local/share/glib-2.0/schemas/`（或 `/usr/local/share/glib-2.0/schemas/`）。

| key | 类型 | 默认 | 说明 |
|---|---|---|---|
| `page-size` | i | 9 | 候选每页数量 |
| `show-wubi-code` | b | true | 拼音候选是否显示五笔编码 |
| `left-shift-action` | s | `"toggle-chinese-english"` | 可改为禁用 |
| `remember-input-mode` | b | true | 焦点切换后是否保留中/英文状态 |
| `debug-log` | b | false | 调试日志（不记录输入文本） |

## 6. 构建、安装与运行

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

用户级安装（MVP）：

```bash
scripts/install-user.sh
```

执行内容：

1. 安装二进制到 `~/.local/libexec/yunhan/yunhan-engine`。
2. 安装 component XML 到 `~/.local/share/ibus/component/yunhan.xml`。
3. 安装 GSettings schema 并 `glib-compile-schemas`。
4. 安装词典到 `~/.local/share/yunhan/dict/`。
5. 安装图标到 `~/.local/share/icons/hicolor/scalable/apps/yunhan.svg`。
6. `ibus restart`，提示用户到 GNOME 设置添加「云汉五笔」输入源。

系统级安装可通过 CMake `install()` 到 `/usr/local`。

## 7. 测试策略

- **单元测试（不依赖 IBus）**：
  - `ShiftDetector`：单击、长按、Shift+字母、左右 Shift、repeat、focus-out 中断序列。
  - `WubiDict`：前缀查询、精确查询、排序。
  - `PinyinDict`：音节切分、多音、词组、自动回退条件。
  - `CandidateList`：显示文本 vs 上屏文本、五笔编码标注、翻页/选择索引映射。
  - `StateMachine`：组合输入全流程、Escape/Enter/Backspace/标点。
- **集成测试**：
  - `dbus-run-session` 启动测试用 `ibus-daemon`，检查 `ibus list-engine` 能发现引擎。
  - 通过 IBus D-Bus 或创建输入上下文发送按键事件，验证 commit 文本。
  - 手工/脚本 checklist：GTK4 应用、Qt 应用、终端、XWayland 应用；切换焦点后 Shift_L；锁屏解锁后 Shift_L；右 Shift 单按不触发任何切换；五笔→拼音自动回退；拼音候选标注。
- **数据测试**：词库转换脚本的黄金样本测试（固定小词表→预期 SQLite/候选结果）。

## 8. 里程碑

1. **M0 骨架**：CMake 工程、engine 进程、component 注册、`ibus list-engine` 可见、空引擎可开关。
2. **M1 五笔 86**：下载/转换五笔 86 词库；实现五笔输入、候选、翻页、上屏。
3. **M2 拼音与混输**：拼音音节切分、词库、自动回退；拼音候选附带五笔编码。
4. **M3 Shift 稳定性**：焦点/锁屏切换状态机修复；配置项；用户词频学习。
5. **M4 打包体验**：安装脚本、图标、文档、演示 GIF/截图、可能的 GTK 设置窗口。

## 9. 风险与待定事项

- **上层事件丢失**：需先确认 Shift 失灵是 ibus-table 状态问题还是 GNOME/IBus 事件分发问题；若事件根本不到引擎，需要给出替代方案（如改用 fcitx5 或上游修复）。
- **词库许可**：下载来源与再分发许可必须逐个确认，未确认前不把大数据文件提交仓库。
- **码表版本一致性**：选定权威五笔 86 码表并记录版本号与 SHA256，避免词库更新后混用。
- **拼音词库质量**：自动回退的候选质量取决于词频与分词；先做单字+常用词，再考虑整句。
- **歧义策略**：五笔/拼音前缀重叠（如 `ni`）的排序与快捷键交互需要在 M2 实测调优。
- **候选窗渲染差异**：GNOME Shell / IBus 面板 / 不同应用对 `IBusLookupTable` 属性颜色支持不同，需实测。
- **许可**：项目代码采用 Apache-2.0（见 `LICENSE`/`NOTICE`）；第三方词库许可登记见 `data/THIRD_PARTY.md`。
