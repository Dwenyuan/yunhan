#!/usr/bin/env python3
"""从 data/icons/yunhan.svg 生成 hicolor 各尺寸 PNG 图标。

SVG 为纯矢量路径（已把“汉”“五”字形转成路径，不依赖系统字体），
使用 GdkPixbuf 的 SVG 加载器（librsvg）光栅化到各标准尺寸。
用法：python3 scripts/render_icons.py
"""

from __future__ import annotations

import re
import sys
import tempfile
from pathlib import Path

SIZES = (16, 24, 32, 48, 64, 128, 256)


def main() -> int:
    try:
        import gi
        gi.require_version("GdkPixbuf", "2.0")
        from gi.repository import GdkPixbuf
    except Exception as exc:  # noqa: BLE001
        print(f"需要系统 PyGObject/GdkPixbuf 与 SVG loader：{exc}", file=sys.stderr)
        return 1

    root = Path(__file__).resolve().parent.parent
    svg_path = root / "data" / "icons" / "yunhan.svg"
    source = svg_path.read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="yunhan-icon-") as tmp_name:
        tmp = Path(tmp_name)
        for size in SIZES:
            variant = re.sub(
                r"<svg[^>]*>",
                f'<svg xmlns="http://www.w3.org/2000/svg" width="{size}" '
                f'height="{size}" viewBox="0 0 512 512">',
                source,
                count=1,
            )
            variant_path = tmp / f"yunhan-{size}.svg"
            variant_path.write_text(variant, encoding="utf-8")
            pixbuf = GdkPixbuf.Pixbuf.new_from_file(str(variant_path))
            if pixbuf.get_width() != size or pixbuf.get_height() != size:
                pixbuf = pixbuf.scale_simple(size, size, GdkPixbuf.InterpType.BILINEAR)
            out_dir = root / "data" / "icons" / "hicolor" / f"{size}x{size}" / "apps"
            out_dir.mkdir(parents=True, exist_ok=True)
            out_path = out_dir / "yunhan.png"
            pixbuf.savev(str(out_path), "png", [], [])
            print(f"生成 {out_path.relative_to(root)} ({size}x{size})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
