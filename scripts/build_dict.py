#!/usr/bin/env python3
"""将原始词库转换为运行时 SQLite（yunhan.db）。

支持的原始格式：
- wubi-tsv：每行 `code<TAB>text[<TAB>weight]`；无权重时按同码内行序从高到低派生。
- 通用 TSV：每行 `key<TAB>text[<TAB>weight]`（拼音 key 为空格分隔音节）。
- Rime dict.yaml：`...` 之后每行 `text<TAB>key<TAB>weight`。
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import sqlite3
import sys
import tempfile
from pathlib import Path

WUBI_CODE_RE = re.compile(r"^[a-y]{1,4}$")
PINYIN_RE = re.compile(r"^[a-z]+(?: [a-z]+)*$")
MAX_DERIVED_WEIGHT = 100_000


class ParseStats:
    def __init__(self) -> None:
        self.skipped_invalid = 0
        self.skipped_duplicate = 0
        self.total_lines = 0


def read_text_lines(path: Path) -> list[str]:
    text = path.read_text(encoding="utf-8-sig", errors="replace")
    return text.splitlines()


def detect_format(path: Path, explicit: str) -> str:
    if explicit != "auto":
        return explicit
    if path.suffix in (".yaml", ".yml"):
        return "rime-dict"
    for line in read_text_lines(path):
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        return "rime-dict" if stripped == "---" else "tsv"
    return "tsv"


def parse_rime_dict(path: Path, stats: ParseStats) -> list[tuple[str, str, int | None]]:
    """Rime dict.yaml：返回 (key, text, weight) 列表（key 在文件第二列）。"""
    rows: list[tuple[str, str, int | None]] = []
    in_body = False
    for raw in read_text_lines(path):
        line = raw.rstrip("\r")
        if not in_body:
            if line.strip() == "...":
                in_body = True
            continue
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        stats.total_lines += 1
        parts = line.split("\t")
        if len(parts) < 2:
            stats.skipped_invalid += 1
            continue
        text = parts[0].strip()
        key = parts[1].strip()
        weight: int | None = None
        if len(parts) >= 3 and parts[2].strip():
            try:
                weight = int(parts[2].strip())
                if weight < 0:
                    raise ValueError
            except ValueError:
                stats.skipped_invalid += 1
                continue
        rows.append((key, text, weight))
    return rows


def parse_tsv(path: Path, stats: ParseStats, key_first: bool = True) -> list[tuple[str, str, int | None]]:
    """TSV：key<TAB>text[<TAB>weight]（key_first=True）或 text<TAB>key（key_first=False）。"""
    rows: list[tuple[str, str, int | None]] = []
    for raw in read_text_lines(path):
        line = raw.rstrip("\r")
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        stats.total_lines += 1
        parts = line.split("\t")
        if len(parts) < 2:
            stats.skipped_invalid += 1
            continue
        if key_first:
            key, text = parts[0].strip(), parts[1].strip()
        else:
            text, key = parts[0].strip(), parts[1].strip()
        weight: int | None = None
        if len(parts) >= 3 and parts[2].strip():
            try:
                weight = int(parts[2].strip())
                if weight < 0:
                    raise ValueError
            except ValueError:
                stats.skipped_invalid += 1
                continue
        rows.append((key, text, weight))
    return rows


def derive_weights(rows: list[tuple[str, str, int | None]]) -> dict[tuple[str, str], int]:
    """按 (key, text) 去重取最大权重；无权重行按同 key 内顺序派生。"""
    grouped: dict[str, list[tuple[str, int | None]]] = {}
    for key, text, weight in rows:
        grouped.setdefault(key, []).append((text, weight))
    result: dict[tuple[str, str], int] = {}
    for key, items in grouped.items():
        rank = 0
        for text, weight in items:
            if weight is None:
                value = max(0, MAX_DERIVED_WEIGHT - rank)
                rank += 1
            else:
                value = weight
            k = (key, text)
            if k in result:
                result[k] = max(result[k], value)
            else:
                result[k] = value
    return result


def load_wubi86(path: Path, fmt: str) -> tuple[dict[tuple[str, str], int], ParseStats]:
    stats = ParseStats()
    detected = detect_format(path, fmt)
    if detected == "rime-dict":
        raw_rows = parse_rime_dict(path, stats)
    elif detected == "tsv":
        raw_rows = parse_tsv(path, stats, key_first=True)
    else:
        raise ValueError(f"未知五笔格式：{detected}")
    rows: list[tuple[str, str, int | None]] = []
    for code, text, weight in raw_rows:
        code = code.lower()
        if not WUBI_CODE_RE.match(code) or not text or "\x00" in text:
            stats.skipped_invalid += 1
            continue
        rows.append((code, text, weight))
    return derive_weights(rows), stats


def load_syllables(path: Path) -> set[str]:
    syllables = set()
    for raw in read_text_lines(path):
        s = raw.strip().lower()
        if not s or s.startswith("#"):
            continue
        if not re.match(r"^[a-z]+$", s):
            raise ValueError(f"非法拼音音节：{s}")
        syllables.add(s)
    return syllables


def load_pinyin(path: Path, fmt: str, syllables: set[str]) -> tuple[dict[tuple[str, str], int], ParseStats]:
    stats = ParseStats()
    detected = detect_format(path, fmt)
    if detected == "rime-dict":
        raw_rows = parse_rime_dict(path, stats)  # key=第二列(pinyin), text=第一列
    elif detected == "tsv":
        raw_rows = parse_tsv(path, stats, key_first=True)  # pinyin<TAB>text<TAB>weight
    else:
        raise ValueError(f"未知拼音格式：{detected}")
    rows: list[tuple[str, str, int | None]] = []
    for pinyin, text, weight in raw_rows:
        pinyin = " ".join(pinyin.lower().split())
        if not PINYIN_RE.match(pinyin) or not text:
            stats.skipped_invalid += 1
            continue
        parts = pinyin.split(" ")
        if any(part not in syllables for part in parts):
            stats.skipped_invalid += 1
            continue
        rows.append((pinyin, text, weight))
    return derive_weights(rows), stats


def derive_char_wubi(entries: dict[tuple[str, str], int]) -> dict[str, str]:
    """单字 -> 主五笔编码：最长码优先；同长取权重高者；再取字典序最小。"""
    best: dict[str, tuple[int, int, str]] = {}
    for (code, text), weight in entries.items():
        if len(text) != 1:
            continue
        key = (len(code), weight)
        current = best.get(text)
        if current is None:
            best[text] = (len(code), weight, code)
            continue
        cur_len, cur_weight, cur_code = current
        if (key[0], key[1]) > (cur_len, cur_weight) or (
            key == (cur_len, cur_weight) and code < cur_code
        ):
            best[text] = (len(code), weight, code)
    return {text: value[2] for text, value in best.items()}


SCHEMA_SQL = """
PRAGMA journal_mode = OFF;
PRAGMA synchronous = OFF;

CREATE TABLE meta (
  key   TEXT PRIMARY KEY,
  value TEXT NOT NULL
) WITHOUT ROWID;

CREATE TABLE wubi_entries (
  code    TEXT NOT NULL,
  text    TEXT NOT NULL,
  weight  INTEGER NOT NULL DEFAULT 0,
  freq    INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (code, text)
) WITHOUT ROWID;
CREATE INDEX idx_wubi_code ON wubi_entries(code);

CREATE TABLE char_wubi (
  text    TEXT NOT NULL,
  code    TEXT NOT NULL,
  PRIMARY KEY (text)
) WITHOUT ROWID;

CREATE TABLE pinyin_syllables (
  syllable TEXT PRIMARY KEY
) WITHOUT ROWID;

CREATE TABLE pinyin_entries (
  pinyin  TEXT NOT NULL,
  text    TEXT NOT NULL,
  weight  INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (pinyin, text)
) WITHOUT ROWID;
"""


def source_meta(manifest_path: Path, dest_name: str) -> dict[str, str]:
    if not manifest_path.exists():
        return {}
    try:
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
    except Exception:  # noqa: BLE001
        return {}
    for entry in data.get("sources", []):
        if not isinstance(entry, dict) or entry.get("dest") != dest_name:
            continue
        sid = entry.get("id")
        if not isinstance(sid, str) or not sid:
            continue
        meta: dict[str, str] = {}
        for key in ("version", "license", "sha256"):
            value = entry.get(key)
            if isinstance(value, str) and value:
                meta[f"source.{sid}.{key}"] = value
        return meta
    return {}


def write_db(
    out_path: Path,
    wubi: dict[tuple[str, str], int],
    freq: dict[str, int],
    char_wubi: dict[str, str],
    pinyin: dict[tuple[str, str], int],
    syllables: set[str],
    meta: dict[str, str],
) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{out_path.name}.", dir=out_path.parent)
    os.close(fd)
    tmp_path = Path(tmp_name)
    try:
        conn = sqlite3.connect(tmp_path)
        try:
            conn.executescript(SCHEMA_SQL)
            conn.executemany(
                "INSERT INTO meta(key, value) VALUES (?, ?)",
                sorted(meta.items()),
            )
            conn.executemany(
                "INSERT INTO wubi_entries(code, text, weight, freq) VALUES (?, ?, ?, ?)",
                [
                    (code, text, weight, freq.get(text, 0))
                    for (code, text), weight in sorted(wubi.items())
                ],
            )
            conn.executemany(
                "INSERT INTO char_wubi(text, code) VALUES (?, ?)",
                sorted(char_wubi.items()),
            )
            conn.executemany(
                "INSERT INTO pinyin_syllables(syllable) VALUES (?)",
                [(s,) for s in sorted(syllables)],
            )
            conn.executemany(
                "INSERT INTO pinyin_entries(pinyin, text, weight) VALUES (?, ?, ?)",
                [(pinyin, text, weight) for (pinyin, text), weight in sorted(pinyin.items())],
            )
            conn.commit()
        finally:
            conn.close()
        os.replace(tmp_path, out_path)
    finally:
        if tmp_path.exists():
            tmp_path.unlink()


def main(argv: list[str] | None = None) -> int:
    root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="构建运行时词库 yunhan.db")
    parser.add_argument("--wubi86", required=True, help="五笔 86 原始词库文件")
    parser.add_argument("--wubi86-format", choices=["auto", "tsv", "rime-dict"], default="auto")
    parser.add_argument("--pinyin", help="拼音原始词库文件（可选）")
    parser.add_argument("--pinyin-format", choices=["auto", "tsv", "rime-dict"], default="auto")
    parser.add_argument("--syllables", help="合法拼音音节表（提供 --pinyin 时必需）")
    parser.add_argument("--out", help="输出 SQLite 路径")
    parser.add_argument("--dict-version", default="dev")
    parser.add_argument("--manifest", default=str(root / "scripts" / "fetch_manifest.json"))
    parser.add_argument("--check", action="store_true", help="只校验不写库")
    args = parser.parse_args(argv)

    if not args.check and not args.out:
        parser.error("未指定 --out（--check 模式除外）")
    if args.pinyin and not args.syllables:
        parser.error("提供 --pinyin 时必须同时提供 --syllables")

    try:
        wubi, wubi_stats = load_wubi86(Path(args.wubi86), args.wubi86_format)
        char_wubi = derive_char_wubi(wubi)
        syllables: set[str] = set()
        pinyin: dict[tuple[str, str], int] = {}
        pinyin_stats = ParseStats()
        if args.pinyin:
            syllables = load_syllables(Path(args.syllables))
            pinyin, pinyin_stats = load_pinyin(Path(args.pinyin), args.pinyin_format, syllables)
    except Exception as exc:  # noqa: BLE001
        print(f"[error] {exc}", file=sys.stderr)
        return 1

    print(
        f"wubi86: {len(wubi)} 条，单字反查 {len(char_wubi)} 条，"
        f"输入 {wubi_stats.total_lines} 行，跳过非法 {wubi_stats.skipped_invalid} 行",
        file=sys.stderr,
    )
    if args.pinyin:
        print(
            f"pinyin: {len(pinyin)} 条，音节 {len(syllables)} 个，"
            f"输入 {pinyin_stats.total_lines} 行，跳过非法 {pinyin_stats.skipped_invalid} 行",
            file=sys.stderr,
        )
    freq = {}
    for (_pinyin, text), weight in pinyin.items():
        if weight > freq.get(text, 0):
            freq[text] = weight

    if not wubi:
        print("[error] 五笔 86 词库为空", file=sys.stderr)
        return 1

    if args.check:
        print("check ok", file=sys.stderr)
        return 0

    meta = {
        "schema_version": "2",
        "dict_version": args.dict_version,
        "built_at": dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    manifest_path = Path(args.manifest)
    meta.update(source_meta(manifest_path, Path(args.wubi86).name))
    if args.pinyin:
        meta.update(source_meta(manifest_path, Path(args.pinyin).name))

    out_path = Path(args.out)
    write_db(out_path, wubi, freq, char_wubi, pinyin, syllables, meta)
    print(f"已写入 {out_path}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
