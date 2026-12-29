#!/usr/bin/env bash
set -euo pipefail

# 为常见 Chromium/Electron 应用写入用户级 .desktop 覆盖：
# GNOME Wayland 下原生 Wayland 的 Chromium 必须显式开启 text-input-v3 协议，
# 否则 IBus 引擎收不到按键事件（输入法在这些程序里完全不可用）。
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
DEST_DIR="$DATA_HOME/applications"
SEARCH_DIRS=(
  "/usr/share/applications"
  "/var/lib/snapd/desktop/applications"
  "/var/lib/flatpak/exports/share/applications"
)
DESKTOP_IDS=(
  "microsoft-edge.desktop"
  "com.microsoft.Edge.desktop"
  "obsidian_obsidian.desktop"
  "qq.desktop"
  "jlceda-pro.desktop"
)

find_source() {
  local id="$1" dir
  for dir in "${SEARCH_DIRS[@]}"; do
    if [[ -f "$dir/$id" ]]; then
      printf '%s\n' "$dir/$id"
      return 0
    fi
  done
  return 1
}

configure_one() {
  local id="$1" src
  if ! src="$(find_source "$id")"; then
    return 0
  fi
  python3 - "$src" "$DEST_DIR/$id" <<'PY'
"""Copy a .desktop entry and add Chromium's Wayland IME flags to every Exec line."""
import pathlib
import re
import sys

src = pathlib.Path(sys.argv[1])
dst = pathlib.Path(sys.argv[2])
flags = " --ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3"

lines = src.read_text(encoding="utf-8").splitlines(keepends=True)
out = []
for line in lines:
    if line.startswith("Exec="):
        body = line[len("Exec="):].rstrip("\n")
        if "--enable-wayland-ime" not in body:
            match = re.search(r"\s+%[fFuUdDnNickvm]", body)
            if match:
                body = body[:match.start()] + flags + body[match.start():]
            else:
                body = body + flags
            line = "Exec=" + body + "\n"
    out.append(line)

dst.parent.mkdir(parents=True, exist_ok=True)
dst.write_text("".join(out), encoding="utf-8")
PY
  echo "已配置: $DEST_DIR/$id"
}

for id in "${DESKTOP_IDS[@]}"; do
  configure_one "$id"
done

echo "提示：重新从应用菜单启动这些程序后生效（可先完全退出对应程序）。"
