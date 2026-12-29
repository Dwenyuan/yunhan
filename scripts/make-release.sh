#!/usr/bin/env bash
# 生成发布包：预打包词库的 tar.gz（用户级安装）与 deb（系统级安装）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${1:-$ROOT/build}"
VERSION="$(grep -oE 'project\(yunhan VERSION [0-9.]+' "$ROOT/CMakeLists.txt" | awk '{print $3}')"
ARCH="$(dpkg --print-architecture 2>/dev/null || uname -m)"
RELEASE_DIR="$BUILD_DIR/release"

echo "[1/4] 准备词库..."
RAW_WUBI="$ROOT/data/raw/wubi86.txt"
RAW_PINYIN="$ROOT/data/raw/pinyin_simp.dict.yaml"
if [[ ! -f "$RAW_WUBI" || ! -f "$RAW_PINYIN" ]]; then
  python3 "$ROOT/scripts/fetch_dicts.py"
fi
python3 "$ROOT/scripts/build_dict.py" \
  --wubi86 "$RAW_WUBI" \
  --pinyin "$RAW_PINYIN" \
  --syllables "$ROOT/data/syllables.txt" \
  --out "$BUILD_DIR/dict/yunhan.db"

echo "[2/4] 构建引擎..."
if [[ ! -x "$BUILD_DIR/yunhan-engine" ]]; then
  cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
fi
cmake --build "$BUILD_DIR" >/dev/null

echo "[3/4] 生成用户级 tar.gz..."
STAGE_NAME="yunhan-${VERSION}-linux-${ARCH}"
STAGE_DIR="$RELEASE_DIR/$STAGE_NAME"
rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR"/{bin,data/component,data/schemas,data/icons,share/yunhan/dict,scripts,LICENSES}
install -m755 "$BUILD_DIR/yunhan-engine" "$STAGE_DIR/bin/yunhan-engine"
if [[ -x "$BUILD_DIR/yunhan-settings" ]]; then
  install -m755 "$BUILD_DIR/yunhan-settings" "$STAGE_DIR/bin/yunhan-settings"
fi
install -m644 "$ROOT/data/component/yunhan.xml.in" "$STAGE_DIR/data/component/yunhan.xml.in"
install -m644 "$ROOT/data/schemas/org.yunhan.ibus.gschema.xml" "$STAGE_DIR/data/schemas/"
install -m644 "$ROOT/data/icons/yunhan.svg" "$STAGE_DIR/data/icons/"
cp -R "$ROOT/data/icons/hicolor" "$STAGE_DIR/data/icons/"
install -m644 "$ROOT/data/THIRD_PARTY.md" "$STAGE_DIR/data/THIRD_PARTY.md"
install -m644 "$ROOT/data/yunhan-settings.desktop.in" "$STAGE_DIR/data/yunhan-settings.desktop.in"
install -m644 "$ROOT/LICENSES/"* "$STAGE_DIR/LICENSES/"
install -m644 "$BUILD_DIR/dict/yunhan.db" "$STAGE_DIR/share/yunhan/dict/yunhan.db"
install -m755 "$ROOT/scripts/install-user.sh" "$STAGE_DIR/scripts/install-user.sh"
install -m755 "$ROOT/scripts/configure-app-ime.sh" "$STAGE_DIR/scripts/configure-app-ime.sh"
install -m644 "$ROOT/scripts/configure-app-ime.py" "$STAGE_DIR/scripts/configure-app-ime.py"
install -m644 "$ROOT/README.md" "$STAGE_DIR/README.md"
cp -R "$ROOT/docs" "$STAGE_DIR/docs"
install -m644 "$ROOT/LICENSE" "$STAGE_DIR/LICENSE"
install -m644 "$ROOT/NOTICE" "$STAGE_DIR/NOTICE"
mkdir -p "$RELEASE_DIR"
tar -C "$RELEASE_DIR" -czf "$RELEASE_DIR/$STAGE_NAME.tar.gz" "$STAGE_NAME"
echo "   -> $RELEASE_DIR/$STAGE_NAME.tar.gz"

if command -v dpkg-deb >/dev/null 2>&1; then
  echo "[4/4] 生成 deb..."
  DEB_ROOT="$RELEASE_DIR/debroot"
  rm -rf "$DEB_ROOT"
  mkdir -p "$DEB_ROOT/DEBIAN" \
    "$DEB_ROOT/usr/bin" \
    "$DEB_ROOT/usr/libexec/yunhan" \
    "$DEB_ROOT/usr/share/applications" \
    "$DEB_ROOT/usr/share/ibus/component" \
    "$DEB_ROOT/usr/share/glib-2.0/schemas" \
    "$DEB_ROOT/usr/share/icons/hicolor/scalable/apps" \
    "$DEB_ROOT/usr/share/yunhan/dict" \
    "$DEB_ROOT/usr/share/doc/yunhan/LICENSES"

  install -m755 "$BUILD_DIR/yunhan-engine" "$DEB_ROOT/usr/libexec/yunhan/yunhan-engine"
  if [[ -x "$BUILD_DIR/yunhan-settings" ]]; then
    install -m755 "$BUILD_DIR/yunhan-settings" "$DEB_ROOT/usr/libexec/yunhan/yunhan-settings"
  fi
  install -m755 "$ROOT/scripts/configure-app-ime.py" "$DEB_ROOT/usr/libexec/yunhan/configure-app-ime.py"
  install -m755 "$ROOT/scripts/configure-app-ime.py" "$DEB_ROOT/usr/bin/yunhan-configure-app-ime"
  sed "s|@YUNHAN_ENGINE_EXEC@|/usr/libexec/yunhan/yunhan-engine|g; s|@PROJECT_VERSION@|${VERSION}|g" \
    "$ROOT/data/component/yunhan.xml.in" > "$DEB_ROOT/usr/share/ibus/component/yunhan.xml"
  install -m644 "$ROOT/data/schemas/org.yunhan.ibus.gschema.xml" "$DEB_ROOT/usr/share/glib-2.0/schemas/"
  install -m644 "$ROOT/data/icons/yunhan.svg" "$DEB_ROOT/usr/share/icons/hicolor/scalable/apps/"
  cp -R "$ROOT/data/icons/hicolor/." "$DEB_ROOT/usr/share/icons/hicolor/"
  if [[ -x "$BUILD_DIR/yunhan-settings" ]]; then
    sed "s|@YUNHAN_SETTINGS_EXEC@|/usr/libexec/yunhan/yunhan-settings|g" \
      "$ROOT/data/yunhan-settings.desktop.in" > "$DEB_ROOT/usr/share/applications/org.yunhan.Settings.desktop"
  fi
  install -m644 "$BUILD_DIR/dict/yunhan.db" "$DEB_ROOT/usr/share/yunhan/dict/yunhan.db"
  install -m644 "$ROOT/data/THIRD_PARTY.md" "$DEB_ROOT/usr/share/doc/yunhan/THIRD_PARTY.md"
  install -m644 "$ROOT/LICENSE" "$DEB_ROOT/usr/share/doc/yunhan/LICENSE"
  install -m644 "$ROOT/NOTICE" "$DEB_ROOT/usr/share/doc/yunhan/NOTICE"
  install -m644 "$ROOT/LICENSES/"* "$DEB_ROOT/usr/share/doc/yunhan/LICENSES/"

  cat > "$DEB_ROOT/DEBIAN/control" <<EOF
Package: yunhan
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${ARCH}
Maintainer: yunhan contributors <yunhan@example.invalid>
Depends: ibus, libibus-1.0-5, libglib2.0-0t64 | libglib2.0-0, libsqlite3-0, python3
Description: 云汉五笔 IBus 输入法（五笔 86 + 拼音混输）
EOF
  cat > "$DEB_ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v glib-compile-schemas >/dev/null 2>&1; then
  glib-compile-schemas /usr/share/glib-2.0/schemas >/dev/null 2>&1 || true
fi
if command -v ibus >/dev/null 2>&1; then
  ibus restart >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database /usr/share/applications >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -f -t /usr/share/icons/hicolor >/dev/null 2>&1 || true
fi
exit 0
EOF
  cp "$DEB_ROOT/DEBIAN/postinst" "$DEB_ROOT/DEBIAN/postrm"
  chmod 755 "$DEB_ROOT/DEBIAN/postinst" "$DEB_ROOT/DEBIAN/postrm"

  DEB_FILE="$RELEASE_DIR/yunhan_${VERSION}_${ARCH}.deb"
  dpkg-deb --root-owner-group --build "$DEB_ROOT" "$DEB_FILE" >/dev/null
  echo "   -> $DEB_FILE"
else
  echo "[4/4] 跳过 deb（未找到 dpkg-deb）"
fi

echo "发布产物："
ls -lh "$RELEASE_DIR"/*.tar.gz "$RELEASE_DIR"/*.deb 2>/dev/null || true
