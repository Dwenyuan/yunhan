# 第三方词库与数据来源

本项目的词库原始数据不提交仓库，由 `scripts/fetch_dicts.py` 按 `scripts/fetch_manifest.json` 下载并校验；下表记录来源、版本、许可证与 SHA256。更新来源后请同步更新清单与本文件。

| id | 用途 | 来源 | 版本 / 提交 | 许可证 | SHA256 |
|---|---|---|---|---|---|
| `wubi86` | 五笔 86 码表（中词库） | [haifengwubi/haifengwubi](https://github.com/haifengwubi/haifengwubi) `tables/haifengwubi86-medium.txt` | `a69e8f4acde123fd18b455a4feb9ee067f51ec25` | BSD-3-Clause（Copyright 2004-2026 孙海峰） | `c3c97fda933d21a54c267daceb7e91997a087700de4d495d12e14ae18501a7cd` |
| `pinyin` | 简体拼音词库（M2 使用） | [rime/rime-pinyin-simp](https://github.com/rime/rime-pinyin-simp) `pinyin_simp.dict.yaml` | `615f87326eb3a03bc529c1e0c63b2f6bd30fa456` | Apache-2.0 | `e341598343a0f0f2035bb1aafc34a7f3bb7887deeecb3f60796262aaa2983e6b` |

备注：

- 海峰五笔码表仓库自带 `SOURCES.md` / `NOTICE.md`，词库语料来源与许可在其仓库中说明；发布包随附完整许可文本见 `LICENSES/BSD-3-Clause.txt`。
- rime-pinyin-simp 源自 Android PinyinIME（Apache-2.0），上游作者 Gong Chen；发布包随附 `LICENSES/Apache-2.0.txt`。
- 五笔 86 码表中含 34 条 `z` 码非汉字符号条目，构建脚本按当前编码规范（`a-y`）跳过，不计入 `wubi_entries`。
- `wubi_entries.freq` 由 `rime-pinyin-simp` 的权重按文本汇总得到（仅用于前缀排序），随该来源按 Apache-2.0 分发。
- 未采用的来源：微软系统词库（专有，不可再分发）、搜狗/QQ/百度细胞词库（版权与 ToS 限制）。
