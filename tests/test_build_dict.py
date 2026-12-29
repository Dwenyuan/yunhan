#!/usr/bin/env python3
"""build_dict.py 数据测试（黄金样本 + 校验规则）。"""

from __future__ import annotations

import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD_SCRIPT = ROOT / "scripts" / "build_dict.py"
FIX = ROOT / "tests" / "fixtures"


def run_build(args: list[str]) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(BUILD_SCRIPT), *args],
        capture_output=True,
        text=True,
        check=False,
    )


def dump_tables(db_path: Path) -> dict[str, list[tuple]]:
    conn = sqlite3.connect(db_path)
    try:
        out = {}
        for table in ("wubi_entries", "char_wubi", "pinyin_syllables", "pinyin_entries"):
            order = "1" if table == "pinyin_syllables" else "1, 2"
            out[table] = conn.execute(f"SELECT * FROM {table} ORDER BY {order}").fetchall()
        out["meta_keys"] = conn.execute("SELECT key FROM meta ORDER BY key").fetchall()
        out["schema_version"] = conn.execute(
            "SELECT value FROM meta WHERE key='schema_version'"
        ).fetchone()
        return out
    finally:
        conn.close()


def check(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        db1 = tmp_dir / "a" / "yunhan.db"
        db2 = tmp_dir / "b" / "yunhan.db"
        base_args = [
            "--wubi86", str(FIX / "wubi86_mini.tsv"),
            "--pinyin", str(FIX / "pinyin_mini.tsv"),
            "--syllables", str(FIX / "syllables_mini.txt"),
            "--dict-version", "test",
        ]
        r1 = run_build([*base_args, "--out", str(db1)])
        check(r1.returncode == 0, f"构建失败: {r1.stderr}")
        r2 = run_build([*base_args, "--out", str(db2)])
        check(r2.returncode == 0, f"第二次构建失败: {r2.stderr}")

        tables = dump_tables(db1)
        check(tables["schema_version"] == ("2",), "schema_version 应为 2")
        check(len(tables["wubi_entries"]) == 15, f"wubi 条数不对: {len(tables['wubi_entries'])}")
        check(
            all("z" not in code for code, _text, _w, _f in tables["wubi_entries"]),
            "z 码条目不应入库",
        )
        wubi_by_key = {(code, text): (weight, freq)
                       for code, text, weight, freq in tables["wubi_entries"]}
        check(wubi_by_key[("wqiy", "你")] == (100, 100),
              f"你 的同码权重/freq 不对: {wubi_by_key.get(('wqiy', '你'))}")
        check(wubi_by_key[("wqvb", "你好")] == (80, 80),
              f"你好 的 freq 应来自拼音词库: {wubi_by_key.get(('wqvb', '你好'))}")
        check(wubi_by_key[("a", "工")][1] == 0,
              "拼音词库未收录的字 freq 应为 0")
        char_wubi = dict(tables["char_wubi"])
        check(char_wubi.get("你") == "wqiy", f"你 应为 wqiy: {char_wubi.get('你')}")
        check(char_wubi.get("工") == "aaaa", f"工 应取最长全码 aaaa: {char_wubi.get('工')}")
        check(char_wubi.get("好") == "vbg", f"好 应为 vbg: {char_wubi.get('好')}")
        check(len(tables["pinyin_entries"]) == 6, "拼音条数不对")
        check({s for (s,) in tables["pinyin_syllables"]} == {"ni", "hao", "zhong", "guo"}, "音节表不对")

        t1, t2 = dump_tables(db1), dump_tables(db2)
        check(t1 == t2, "两次构建结果（表内容）应一致")

        # --check 模式不写文件
        check_db = tmp_dir / "c" / "check.db"
        rc = run_build([*base_args, "--out", str(check_db), "--check"])
        check(rc.returncode == 0, f"--check 应成功: {rc.stderr}")
        check(not check_db.exists(), "--check 不应写库")

        # 非法五笔（z 码）被跳过；全非法则失败
        bad_wubi = tmp_dir / "bad.tsv"
        bad_wubi.write_text("zzzz\t甲\t10\n", encoding="utf-8")
        rc = run_build(["--wubi86", str(bad_wubi), "--out", str(tmp_dir / "bad.db"), "--check"])
        check(rc.returncode != 0, "全非法五笔输入应返回非零")

        # 非法拼音音节应被跳过；全部非法则失败
        bad_pinyin = tmp_dir / "bad_pinyin.tsv"
        bad_pinyin.write_text("zzz\t甲\t10\n", encoding="utf-8")
        rc = run_build([
            "--wubi86", str(FIX / "wubi86_mini.tsv"),
            "--pinyin", str(bad_pinyin),
            "--syllables", str(FIX / "syllables_mini.txt"),
            "--out", str(tmp_dir / "badp.db"),
            "--check",
        ])
        check(rc.returncode == 0, "非法拼音行应被跳过但不阻断构建")

        # 提供 --pinyin 但缺 --syllables 应报错
        rc = run_build(["--wubi86", str(FIX / "wubi86_mini.tsv"), "--pinyin", str(FIX / "pinyin_mini.tsv"), "--check"])
        check(rc.returncode != 0, "缺 --syllables 应返回非零")

    print("build_dict tests passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
