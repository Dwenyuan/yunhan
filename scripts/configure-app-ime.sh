#!/usr/bin/env bash
set -euo pipefail

# 兼容入口：自动扫描 Chromium/Electron 应用并写入用户级 Wayland IME 启动参数。
# 具体逻辑在 configure-app-ime.py（也方便设置窗口直接调用）。
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "$DIR/configure-app-ime.py" "$@"
