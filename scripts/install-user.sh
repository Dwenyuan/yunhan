#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${1:-$ROOT/build}"

if [[ -x "$ROOT/bin/yunhan-engine" ]]; then
  ENGINE_SRC="$ROOT/bin/yunhan-engine"
else
  ENGINE_SRC="$BUILD_DIR/yunhan-engine"
fi
if [[ ! -x "$ENGINE_SRC" ]]; then
  echo "未找到引擎二进制：$ENGINE_SRC，请先运行 cmake --build build" >&2
  exit 1
fi

DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"
ENGINE_DIR="$HOME/.local/libexec/yunhan"
ENGINE_EXEC="$ENGINE_DIR/yunhan-engine"
COMPONENT_DIR="$DATA_HOME/ibus/component"
SYSTEM_COMPONENT_DIR="/usr/share/ibus/component"

install -Dm755 "$ENGINE_SRC" "$ENGINE_EXEC"
if [[ -x "$ROOT/bin/yunhan-settings" ]]; then
  install -Dm755 "$ROOT/bin/yunhan-settings" "$ENGINE_DIR/yunhan-settings"
elif [[ -x "$BUILD_DIR/yunhan-settings" ]]; then
  install -Dm755 "$BUILD_DIR/yunhan-settings" "$ENGINE_DIR/yunhan-settings"
fi
install -Dm755 "$ROOT/scripts/configure-app-ime.py" "$ENGINE_DIR/configure-app-ime.py"
install -Dm755 "$ROOT/scripts/configure-app-ime.sh" "$ENGINE_DIR/configure-app-ime.sh"
install -Dm644 "$ROOT/data/schemas/org.yunhan.ibus.gschema.xml" \
  "$DATA_HOME/glib-2.0/schemas/org.yunhan.ibus.gschema.xml"
if command -v glib-compile-schemas >/dev/null 2>&1; then
  glib-compile-schemas "$DATA_HOME/glib-2.0/schemas"
fi

install -Dm644 "$ROOT/data/icons/yunhan.svg" \
  "$DATA_HOME/icons/hicolor/scalable/apps/yunhan.svg"
if [[ -d "$ROOT/data/icons/hicolor" ]]; then
  for png in "$ROOT"/data/icons/hicolor/*/apps/yunhan.png; do
    [[ -f "$png" ]] || continue
    size_dir="$(basename "$(dirname "$(dirname "$png")")")"
    install -Dm644 "$png" "$DATA_HOME/icons/hicolor/$size_dir/apps/yunhan.png"
  done
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -f -t "$DATA_HOME/icons/hicolor" >/dev/null 2>&1 || true
fi
if [[ -x "$ENGINE_DIR/yunhan-settings" && -f "$ROOT/data/yunhan-settings.desktop.in" ]]; then
  mkdir -p "$DATA_HOME/applications"
  rm -f "$DATA_HOME/applications/yunhan-settings.desktop"
  sed "s|@YUNHAN_SETTINGS_EXEC@|$ENGINE_DIR/yunhan-settings|g" \
    "$ROOT/data/yunhan-settings.desktop.in" > "$DATA_HOME/applications/org.yunhan.Settings.desktop"
  if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$DATA_HOME/applications" >/dev/null 2>&1 || true
  fi
fi

# 文档与第三方许可
if [[ -f "$ROOT/data/THIRD_PARTY.md" ]]; then
  install -Dm644 "$ROOT/data/THIRD_PARTY.md" "$DATA_HOME/doc/yunhan/THIRD_PARTY.md"
fi
if [[ -f "$ROOT/LICENSE" ]]; then
  install -Dm644 "$ROOT/LICENSE" "$DATA_HOME/doc/yunhan/LICENSE"
fi
if [[ -f "$ROOT/NOTICE" ]]; then
  install -Dm644 "$ROOT/NOTICE" "$DATA_HOME/doc/yunhan/NOTICE"
fi
if [[ -d "$ROOT/LICENSES" ]]; then
  for lic in "$ROOT"/LICENSES/*; do
    [[ -f "$lic" ]] || continue
    install -Dm644 "$lic" "$DATA_HOME/doc/yunhan/LICENSES/$(basename "$lic")"
  done
fi

mkdir -p "$COMPONENT_DIR" "$DATA_HOME/yunhan/dict"
if [[ -f "$ROOT/share/yunhan/dict/yunhan.db" ]]; then
  DICT_SRC="$ROOT/share/yunhan/dict/yunhan.db"
else
  DICT_SRC="$BUILD_DIR/dict/yunhan.db"
fi
if [[ -f "$DICT_SRC" ]]; then
  install -Dm644 "$DICT_SRC" "$DATA_HOME/yunhan/dict/yunhan.db"
else
  echo "提示：未找到词库 $DICT_SRC，请先运行 scripts/fetch_dicts.py 与 scripts/build_dict.py 构建词库，否则输入无候选。" >&2
fi
sed "s|@YUNHAN_ENGINE_EXEC@|$ENGINE_EXEC|g; s|@PROJECT_VERSION@|0.1.0|g" \
  "$ROOT/data/component/yunhan.xml.in" > "$COMPONENT_DIR/yunhan.xml"

# IBus 1.5.x 的 ibus_registry_load() 默认只扫描系统 component 目录；
# 通过 IBUS_COMPONENT_PATH 显式把用户目录加进去（同时保留系统目录）。
COMPONENT_PATH="$SYSTEM_COMPONENT_DIR:$COMPONENT_DIR"
mkdir -p "$CONFIG_HOME/environment.d"
cat > "$CONFIG_HOME/environment.d/90-yunhan-ibus.conf" <<EOF
IBUS_COMPONENT_PATH=$COMPONENT_PATH
EOF

# 重启 IBus daemon 会连带结束旧的 ibus-x11（XIM 服务）；Wine/X11 应用依赖
# XIM_SERVERS=@server=ibus，因此重启后需要重新拉起 ibus-x11。
start_ibus_x11() {
  local xim="/usr/libexec/ibus-x11"
  [[ -x "$xim" ]] || return 0
  local disp xauth
  disp="$(systemctl --user show-environment 2>/dev/null | sed -n 's/^DISPLAY=//p' || true)"
  disp="${disp:-${DISPLAY:-}}"
  [[ -n "$disp" ]] || return 0
  xauth="$(systemctl --user show-environment 2>/dev/null | sed -n 's/^XAUTHORITY=//p' || true)"
  xauth="${xauth:-${XAUTHORITY:-}}"
  if [[ -z "$xauth" ]]; then
    xauth="$(ls -1t "/run/user/$(id -u)"/.mutter-Xwaylandauth.* 2>/dev/null | head -n1 || true)"
  fi
  # 刚重启 IBus 服务时 daemon 可能尚未注册到会话总线；过早启动
  # ibus-x11 会立即报 "Can not connect to ibus daemon" 并退出。
  local i
  for i in $(seq 1 20); do
    if command -v ibus >/dev/null 2>&1 && ibus list-engine >/dev/null 2>&1; then
      break
    fi
    sleep 0.25
  done
  if command -v systemd-run >/dev/null 2>&1; then
    for i in $(seq 1 10); do
      systemctl --user stop yunhan-ibus-x11.service >/dev/null 2>&1 || true
      sleep 0.2
      local args=(--user --unit=yunhan-ibus-x11 --collect "--setenv=DISPLAY=$disp")
      [[ -n "$xauth" ]] && args+=("--setenv=XAUTHORITY=$xauth")
      systemd-run "${args[@]}" "$xim" --kill-daemon >/dev/null 2>&1 || true
      sleep 0.4
      if systemctl --user is-active --quiet yunhan-ibus-x11.service; then
        return 0
      fi
    done
  else
    (DISPLAY="$disp" XAUTHORITY="$xauth" nohup "$xim" --kill-daemon >/dev/null 2>&1 &) || true
  fi
}

# 优先通过 systemd 的 GNOME IBus 会话服务生效，避免手动 daemon 跨注销残留。
if command -v systemctl >/dev/null 2>&1 && \
   systemctl --user list-unit-files 2>/dev/null | grep -q '^org.freedesktop.IBus.session.GNOME.service'; then
  systemctl --user set-environment IBUS_COMPONENT_PATH="$COMPONENT_PATH" 2>/dev/null || true
  systemctl --user restart org.freedesktop.IBus.session.GNOME.service >/dev/null 2>&1 || true
  start_ibus_x11
elif command -v ibus >/dev/null 2>&1; then
  IBUS_COMPONENT_PATH="$COMPONENT_PATH" ibus restart >/dev/null 2>&1 || true
  start_ibus_x11
fi

echo "已安装云汉五笔到用户目录："
echo "  引擎:      $ENGINE_EXEC"
echo "  component: $COMPONENT_DIR/yunhan.xml"
echo "  schema:    $DATA_HOME/glib-2.0/schemas/org.yunhan.ibus.gschema.xml"
echo "  词库:      $DATA_HOME/yunhan/dict/yunhan.db"
echo "  IBUS_COMPONENT_PATH 已写入 $CONFIG_HOME/environment.d/90-yunhan-ibus.conf"
echo "  Wine/XIM: 已尝试启动 ibus-x11（XIM 服务）"
echo "  设置窗口:  应用菜单搜索「云汉五笔设置」，或运行 $ENGINE_DIR/yunhan-settings"
echo "  Electron/Chromium: 在设置窗口点击「扫描并配置应用」，或运行 $ENGINE_DIR/configure-app-ime.sh"
echo "若当前会话未生效，请注销重新登录后运行 ibus list-engine 确认 yunhan 可见。"
