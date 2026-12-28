#!/usr/bin/env python3
"""下载并校验云汉五笔词典源文件（仅依赖标准库）。"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import sys
import tempfile
import urllib.request
from pathlib import Path


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_manifest(path: Path) -> list[dict]:
    data = json.loads(path.read_text(encoding="utf-8"))
    sources = data.get("sources")
    if not isinstance(sources, list) or not sources:
        raise ValueError("manifest 缺少非空的 sources 列表")
    return sources


def validate_entry(entry: dict) -> None:
    for key in ("id", "url", "sha256", "license", "version", "dest"):
        value = entry.get(key)
        if not isinstance(value, str) or not value.strip():
            raise ValueError(f"来源条目缺少字段 {key}")
    digest = entry["sha256"].lower()
    if len(digest) != 64 or any(c not in "0123456789abcdef" for c in digest):
        raise ValueError(f"{entry['id']}: sha256 格式不合法")
    dest = entry["dest"]
    if os.path.basename(dest) != dest or dest in (".", ".."):
        raise ValueError(f"{entry['id']}: dest 必须是单纯文件名")


def fetch_one(entry: dict, out_dir: Path, timeout: float) -> bool:
    """返回 True 表示执行了下载；False 表示已存在且校验通过。"""
    dest = out_dir / entry["dest"]
    expected = entry["sha256"].lower()
    if dest.exists() and sha256_file(dest) == expected:
        print(f"[skip] {entry['id']}: {dest} 校验通过")
        return False

    out_dir.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{entry['dest']}.", dir=out_dir)
    os.close(fd)
    tmp_path = Path(tmp_name)
    try:
        req = urllib.request.Request(entry["url"], headers={"User-Agent": "yunhan-fetch/0.1"})
        with urllib.request.urlopen(req, timeout=timeout) as resp, tmp_path.open("wb") as fh:
            shutil.copyfileobj(resp, fh)
        actual = sha256_file(tmp_path)
        if actual != expected:
            raise RuntimeError(f"sha256 不匹配：期望 {expected}，实际 {actual}")
        os.replace(tmp_path, dest)
    finally:
        if tmp_path.exists():
            tmp_path.unlink()

    print(f"[ok] {entry['id']}: 已下载并校验 {dest}")
    return True


def main(argv: list[str] | None = None) -> int:
    root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description="下载并校验云汉五笔词典源文件")
    parser.add_argument("--manifest", default=str(root / "scripts" / "fetch_manifest.json"))
    parser.add_argument("--out", default=str(root / "data" / "raw"))
    parser.add_argument("--timeout", type=float, default=60.0)
    args = parser.parse_args(argv)

    try:
        sources = load_manifest(Path(args.manifest))
    except Exception as exc:  # noqa: BLE001
        print(f"读取 manifest 失败：{exc}", file=sys.stderr)
        return 1

    out_dir = Path(args.out)
    failed = 0
    for entry in sources:
        try:
            validate_entry(entry)
            fetch_one(entry, out_dir, args.timeout)
        except Exception as exc:  # noqa: BLE001
            failed += 1
            print(f"[fail] {entry.get('id', '<unknown>')}: {exc}", file=sys.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
