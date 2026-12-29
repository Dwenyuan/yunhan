#!/usr/bin/env python3
"""configure-app-ime.py 自动扫描逻辑测试（使用临时桌面项与假 Electron 目录）。"""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "scripts" / "configure-app-ime.py"


def run(env: dict[str, str], *args: str) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(SCRIPT), *args],
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )


def write(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")


def touch(path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("", encoding="utf-8")


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="yunhan-app-ime-") as tmp_name:
        tmp = Path(tmp_name)
        scan_dir = tmp / "usr" / "share" / "applications"
        snap_root = tmp / "snap"
        home = tmp / "home"
        data_home = home / ".local" / "share"
        app_dir = tmp / "opt" / "alpha"
        app_bin = app_dir / "alpha"
        touch(app_bin)
        touch(app_dir / "resources.pak")
        touch(app_dir / "resources" / "app.asar")

        # 普通 Electron 应用（含主 Exec 与 desktop action）
        write(
            scan_dir / "alpha.desktop",
            f"""[Desktop Entry]
Name=Alpha
Type=Application
Exec={app_bin} --profile %U
Actions=New;

[Desktop Action New]
Name=New Window
Exec={app_bin} --new
""",
        )
        # 非 Electron 应用
        write(
            scan_dir / "plain.desktop",
            """[Desktop Entry]
Name=Plain
Type=Application
Exec=/bin/true %U
""",
        )
        # snap 中的 Electron 应用
        touch(snap_root / "snap-electron" / "current" / "app" / "resources.pak")
        write(
            scan_dir / "snap-electron.desktop",
            """[Desktop Entry]
Name=Snap Electron
Type=Application
X-SnapInstanceName=snap-electron
Exec=/snap/bin/snap-electron %U
""",
        )
        # Flutter 快照也有 icudtl.dat，但不应被误判为 Electron
        touch(snap_root / "snap-flutter" / "current" / "bin" / "data" / "icudtl.dat")
        touch(snap_root / "snap-flutter" / "current" / "bin" / "libflutter_linux_gtk.so")
        write(
            scan_dir / "snap-flutter.desktop",
            """[Desktop Entry]
Name=Flutter Snap
Type=Application
X-SnapInstanceName=snap-flutter
Exec=/snap/bin/snap-flutter
""",
        )
        # flatpak 中的 Electron 应用
        touch(data_home / "flatpak" / "app" / "org.example.Electron" / "current" /
              "files" / "resources.pak")
        write(
            scan_dir / "flatpak-electron.desktop",
            """[Desktop Entry]
Name=Flatpak Electron
Type=Application
Exec=/usr/bin/flatpak run --branch=stable org.example.Electron %U
""",
        )
        # 源 desktop 自带完整参数：应直接视为已启用，不写覆盖
        write(
            scan_dir / "already.desktop",
            f"""[Desktop Entry]
Name=Already
Type=Application
Exec={app_bin} --ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3 %U
""",
        )
        # 已有用户自定义覆盖（无参数）：默认跳过，不覆盖
        write(
            scan_dir / "custom.desktop",
            f""" [Desktop Entry]
Name=Custom
Type=Application
Exec={app_bin} %U
""".lstrip(),
        )
        custom_dest = data_home / "applications" / "custom.desktop"
        write(custom_dest, "[Desktop Entry]\nName=User Custom\nExec=/custom/bin\n")
        # 用户覆盖已强制 X11：跳过
        write(
            scan_dir / "x11.desktop",
            f"""[Desktop Entry]
Name=X11
Type=Application
Exec={app_bin} %U
""",
        )
        x11_dest = data_home / "applications" / "x11.desktop"
        x11_dest.parent.mkdir(parents=True, exist_ok=True)
        x11_dest.write_text(
            f"[Desktop Entry]\nName=X11\nExec={app_bin} --ozone-platform=x11 %U\n",
            encoding="utf-8",
        )
        # 源 desktop 自带 x11 参数：跳过
        write(
            scan_dir / "upstream-x11.desktop",
            f"""[Desktop Entry]
Name=Upstream X11
Type=Application
Exec={app_bin} --ozone-platform=x11 %U
""",
        )

        env = dict(os.environ)
        env.update(
            {
                "HOME": str(home),
                "XDG_DATA_HOME": str(data_home),
                "XDG_SESSION_TYPE": "wayland",
                "WAYLAND_DISPLAY": "wayland-test",
                "YUNHAN_DESKTOP_SCAN_DIRS": str(scan_dir),
                "YUNHAN_SNAP_ROOT": str(snap_root),
            }
        )

        # 1) 非 Wayland 会话不写入
        x11_env = dict(env)
        x11_env.pop("WAYLAND_DISPLAY", None)
        x11_env["XDG_SESSION_TYPE"] = "x11"
        res = run(x11_env, "--json")
        assert res.returncode == 0, res.stderr
        payload = json.loads(res.stdout)
        assert payload["session"] == "other"
        assert not (data_home / "applications" / "alpha.desktop").exists()

        # 2) 预览：识别正确且不写文件
        res = run(env, "--dry-run", "--json")
        assert res.returncode == 0, res.stderr
        payload = json.loads(res.stdout)
        assert payload["session"] == "wayland"
        configured = {item["id"]: item["action"] for item in payload["configured"]}
        assert configured["alpha.desktop"] == "would-create"
        assert configured["snap-electron.desktop"] == "would-create"
        assert configured["flatpak-electron.desktop"] == "would-create"
        assert "plain.desktop" not in configured
        assert "snap-flutter.desktop" not in configured
        assert "already.desktop" not in configured
        assert "custom.desktop" not in configured
        already_ids = {item["id"] for item in payload["already"]}
        assert "already.desktop" in already_ids
        skipped = {item["id"]: item["reason"] for item in payload["skipped"]}
        assert skipped["custom.desktop"] == "user override"
        assert skipped["x11.desktop"] == "user x11 override"
        assert skipped["upstream-x11.desktop"] == "x11"
        assert not (data_home / "applications" / "alpha.desktop").exists()

        # 3) 正式执行：写入用户级覆盖并注入全部 Exec 行，保留用户自定义项
        res = run(env, "--json")
        assert res.returncode == 0, res.stderr
        payload = json.loads(res.stdout)
        assert payload["detected"] == 7  # alpha, snap, flatpak, already, custom, x11, upstream-x11
        alpha_dest = data_home / "applications" / "alpha.desktop"
        assert alpha_dest.exists()
        alpha_text = alpha_dest.read_text(encoding="utf-8")
        assert alpha_text.startswith("# Generated by yunhan configure-app-ime")
        assert "--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3 %U" in alpha_text
        assert f"Exec={app_bin} --new --ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3" in alpha_text
        assert alpha_text.count("--enable-wayland-ime") == 2
        assert not (data_home / "applications" / "plain.desktop").exists()
        assert not (data_home / "applications" / "snap-flutter.desktop").exists()
        snap_text = (data_home / "applications" / "snap-electron.desktop").read_text(encoding="utf-8")
        assert "--enable-wayland-ime" in snap_text
        flatpak_text = (data_home / "applications" / "flatpak-electron.desktop").read_text(encoding="utf-8")
        assert "--enable-wayland-ime" in flatpak_text
        assert not (data_home / "applications" / "already.desktop").exists()
        assert custom_dest.read_text(encoding="utf-8") == "[Desktop Entry]\nName=User Custom\nExec=/custom/bin\n"
        assert x11_dest.read_text(encoding="utf-8").endswith("--ozone-platform=x11 %U\n")
        assert not (data_home / "applications" / "upstream-x11.desktop").exists()

        # 4) 幂等：第二次运行不重复注入
        before = alpha_dest.read_text(encoding="utf-8")
        res = run(env, "--json")
        assert res.returncode == 0, res.stderr
        payload = json.loads(res.stdout)
        assert payload["configured"] == []
        already_ids = {item["id"] for item in payload["already"]}
        assert {"alpha.desktop", "snap-electron.desktop", "flatpak-electron.desktop"} <= already_ids
        assert alpha_dest.read_text(encoding="utf-8") == before

        # 5) 恢复：只删除带标记的生成文件，保留用户自定义覆盖
        res = run(env, "--restore", "--json")
        assert res.returncode == 0, res.stderr
        payload = json.loads(res.stdout)
        assert {"alpha.desktop", "snap-electron.desktop", "flatpak-electron.desktop"} <= set(payload["removed"])
        assert not alpha_dest.exists()
        assert custom_dest.exists()
        assert x11_dest.exists()

        # 6) 旧版脚本生成的覆盖（有完整 flags 但无标记）会被识别并补标记
        legacy = data_home / "applications" / "alpha.desktop"
        res = run(env, "--dry-run")
        assert res.returncode == 0, res.stderr
        # 从源文件重新生成一次，模拟旧版无标记输出
        pred = subprocess.run([sys.executable, "-c", """
from pathlib import Path
import sys
sys.path.insert(0, str(Path(sys.argv[1]).parent))
import importlib.util
spec = importlib.util.spec_from_file_location("cfg", sys.argv[1])
mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
text = Path(sys.argv[2]).read_text(encoding="utf-8")
out, _ = mod.transform_desktop(text, add_marker=False)
Path(sys.argv[3]).write_text(out, encoding="utf-8")
""", str(SCRIPT), str(scan_dir / "alpha.desktop"), str(legacy)], capture_output=True, text=True)
        assert pred.returncode == 0, pred.stderr
        res = run(env, "--json")
        assert res.returncode == 0, res.stderr
        payload = json.loads(res.stdout)
        actions = {item["id"]: item["action"] for item in payload["configured"]}
        assert actions["alpha.desktop"] == "updated"
        assert legacy.read_text(encoding="utf-8").startswith("# Generated by yunhan configure-app-ime")

    print("configure-app-ime test passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
