# 云汉五笔数据格式与词库约定

> 版本：0.1（设计基线）
> 关联：`docs/architecture.md` 5.5、`docs/detailed-design.md` 第 6 节。

## 1. 数据流

```
[外部词库源]
   │  scripts/fetch_dicts.py（下载 + SHA256 校验，落盘到 data/raw/）
   ▼
[原始文件 data/raw/*]   （不入库，数据来自 fetch_manifest.json）
   │  scripts/build_dict.py（解析适配 → 校验 → 生成 SQLite）
   ▼
[yunhan.db]   （运行时词库，安装到 ~/.local/share/yunhan/dict/）
   │  DictionaryService（启动/懒加载到内存索引）
   ▼
[内存索引：WubiIndex / PinyinIndex / CharToWubi]
```

用户词频独立存放在 `~/.local/share/yunhan/user.db`，不随词库更新覆盖。

## 2. 原始词库与下载清单

`scripts/fetch_dicts.py` 只认为以下清单元数据有效（`scripts/fetch_manifest.json`）：

```json
{
  "sources": [
    {
      "id": "wubi86",
      "url": "https://example.invalid/wubi86.dict.yaml",
      "sha256": "<64位十六进制>",
      "license": "BSD-3-Clause",
      "version": "2026.01",
      "format": "rime-dict",
      "dest": "wubi86.dict.yaml"
    }
  ]
}
```

规则：

- `sha256` 必须匹配，否则删除临时文件并失败退出；不提供跳过校验选项。
- 原始文件只放在 `data/raw/`（已 gitignore）；仓库只提交 `tests/fixtures/` 下的小规模夹具。
- 每个来源的 `id`、`url`、`version`、`license`、`sha256` 与获取日期同步记录到 `data/THIRD_PARTY.md`。

### 2.1 支持的原始格式

第一版支持两种适配器（其余格式先转换后使用）：

1. **Rime 词库 `.dict.yaml`**（五笔 86、拼音）：`...` 分隔的正文行 `文本\t编码\t权重`。
2. **TSV**：`key<TAB>text[<TAB>weight]`（拼音 key 为空格分隔音节），UTF-8，无表头，`#` 开头为注释；无 `weight` 时按同 key 内行序从高到低派生权重。海峰原始码表即两列 `code<TAB>text`。

规范化规则：

- 五笔编码：仅允许 `a-y`（小写），长度 1～4；`z` 码/非字母行跳过并计入跳过统计（海峰码表中 34 条 `z` 码非汉字符号）。
- 拼音编码：小写无调音节，音节间以单个空格分隔（如 `ni hao`）；每个音节必须存在于 `pinyin_syllables` 表，非法行跳过。
- 文本：非空 UTF-8；不含制表符/换行。
- 权重：非负整数；无权重行按同码/同拼音内顺序派生（`100000 - 行序`）。
- 重复 `(code, text)` 或 `(pinyin, text)` 合并为一条，取最大权重。
- 排序：输出前按主键排序，保证构建结果确定性。

## 3. 运行时词库 SQLite 模式

单个数据库文件 `yunhan.db`，包含五笔 86 码表与拼音词库。

```sql
PRAGMA journal_mode = OFF;      -- 运行时只读
PRAGMA synchronous = OFF;

CREATE TABLE meta (
  key   TEXT PRIMARY KEY,
  value TEXT NOT NULL
) WITHOUT ROWID;
-- meta 键：schema_version、dict_version、built_at(UTC ISO8601)、
--           source.<id>.version、source.<id>.license、source.<id>.sha256

CREATE TABLE wubi_entries (
  code    TEXT NOT NULL,        -- 五笔 86 编码，1..4 位，a-y
  text    TEXT NOT NULL,
  weight  INTEGER NOT NULL DEFAULT 0,  -- 同码内顺序权重（保留码表顺序）
  freq    INTEGER NOT NULL DEFAULT 0,  -- 全局词频（来自拼音词库权重，前缀排序用）
  PRIMARY KEY (code, text)
) WITHOUT ROWID;
CREATE INDEX idx_wubi_code ON wubi_entries(code);

CREATE TABLE char_wubi (        -- 反查表：单字 -> 主五笔编码（取最长全码）
  text    TEXT NOT NULL,        -- 单个 Unicode 字符
  code    TEXT NOT NULL,
  PRIMARY KEY (text)
) WITHOUT ROWID;

CREATE TABLE pinyin_syllables (
  syllable TEXT PRIMARY KEY      -- 合法无调音节，如 'ni'、'hao'
) WITHOUT ROWID;

CREATE TABLE pinyin_entries (
  pinyin  TEXT NOT NULL,        -- 音节序列，空格分隔，如 'ni hao'
  text    TEXT NOT NULL,
  weight  INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (pinyin, text)
) WITHOUT ROWID;
```

说明：

- `schema_version = 2`；加载时若不匹配，引擎拒绝使用并记录不含用户数据的错误事件。
- `wubi_entries.weight` 保存同码内顺序权重（海峰两列码表按行序派生，`100000 - rank`）；`wubi_entries.freq` 由 `build_dict.py` 从 `--pinyin` 词库权重按文本取最大值派生（未收录则为 0），仅用于前缀查询的跨码排序，不改变精确码组的码表顺序。
- `char_wubi` 由 `build_dict.py` 从 `wubi_entries` 的单字条目派生：同一字多个编码时取**最长码（全码）**；同长取 `weight` 大者，再取字典序最小者。每字一条。
- `wubi_entries` 的 `weight` 沿用来源权重；用户词频不写回此处。

## 4. 用户词频库

独立文件 `~/.local/share/yunhan/user.db`（首次选词后创建）：

```sql
CREATE TABLE IF NOT EXISTS user_freq (
  kind       TEXT NOT NULL,      -- 'wubi' | 'pinyin'
  ctx        TEXT NOT NULL,      -- 查询键：五笔编码，或空格分隔拼音序列
  text       TEXT NOT NULL,      -- 上屏文本
  count      INTEGER NOT NULL DEFAULT 0,
  updated_at INTEGER NOT NULL,   -- Unix 秒
  PRIMARY KEY (kind, ctx, text)
) WITHOUT ROWID;
```

- 只记录计数，不记录时间序列、不记录输入上下文。
- 引擎内存中维护 `(kind, ctx, text) -> count`；选词时 `count += 1`，200 条脏数据或 30 秒定时、选词后 2 秒防抖，以及 `focus-out`/`disable`/退出时批量 `UPSERT` 落盘。
- 加载失败（文件损坏、无权限）时以空表运行并尝试改名备份为 `user.db.bak`，不阻断输入。

## 5. 脚本接口

### 5.1 `scripts/fetch_dicts.py`

```bash
python3 scripts/fetch_dicts.py [--manifest scripts/fetch_manifest.json] [--out data/raw]
```

- 仅依赖标准库；按清单下载、校验、落盘；已存在且校验通过的文件跳过。
- 输出每个来源的校验结果；任何失败返回非零退出码。

### 5.2 `scripts/build_dict.py`

```bash
python3 scripts/build_dict.py \
  --wubi86 data/raw/wubi86.txt \
  --pinyin data/raw/pinyin.tsv \
  --syllables data/syllables.txt \
  --out build/yunhan.db
```

- `--syllables` 为随仓库的合法拼音音节表 `data/syllables.txt`（415 个无调音节，每行一个，由 rime-pinyin-simp 音节集合生成）。
- 提供 `--pinyin` 时同时把其权重汇总为 `wubi_entries.freq`（按文本取最大权重）；未提供则 freq 全为 0。
- 输出 SQLite 后执行自检：表行数、非法编码计数为 0、`char_wubi` 每字一条；筛选后五笔为空时返回非零。
- `--check` 模式仅校验不写库，供 CTest 黄金样本测试使用。
- 已实现：`scripts/fetch_dicts.py`、`scripts/build_dict.py`、`scripts/fetch_manifest.json`、`tests/test_build_dict.py`。

## 6. 夹具与测试

`tests/fixtures/` 中保留：

- `wubi86_mini.tsv`：十几条覆盖单字、简码、词组的条目；
- `pinyin_mini.tsv`：覆盖单音节、多音节、多音字、词组；
- `syllables_mini.txt`；
- 期望输出摘要（文本/TSV 形式，不含 `built_at` 时间戳），供确定性比对。

## 7. 待定事项

- 五笔 86 与拼音词库的具体来源与许可证已在 `data/THIRD_PARTY.md` 确定（海峰五笔 BSD-3-Clause、rime-pinyin-simp Apache-2.0）。
  - 候选调研结论：五笔 86 选海峰五笔 v10 86 版（BSD-3-Clause，TSV 格式）；拼音选 rime-pinyin-simp（Apache-2.0，带词频）；微软系统词库闭源不可再分发，搜狗/QQ/百度词库受版权限制，均不采用。
- 是否需要把运行时词库进一步转为二进制内存镜像以缩短首键加载时间（当前方案先用 SQLite 加载，实测超 NFR-3 再优化）。
