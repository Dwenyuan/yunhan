#!/usr/bin/env python3
"""真实词库 E2E 测试：启动独立 ibus-daemon，用真实 yunhan.db 验证五笔/拼音/前导'/Shift。"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

try:
    import gi

    gi.require_version("IBus", "1.0")
    gi.require_version("Gio", "2.0")
    from gi.repository import Gio, GLib, IBus
except Exception as exc:  # noqa: BLE001
    print(f"skip: PyGObject/IBus 绑定不可用: {exc}", file=sys.stderr)
    raise SystemExit(0)


def check(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> int:
    if len(sys.argv) not in (4, 5):
        print("usage: test_ibus_e2e_real_dict.py ENGINE TEMPLATE REAL_DICT [SCHEMA_DIR]",
              file=sys.stderr)
        return 2
    engine_path, template_path, real_db = map(Path, sys.argv[1:4])
    schema_dir = sys.argv[4] if len(sys.argv) == 5 else ""
    if not real_db.exists():
        print(f"skip: 真实词库不存在: {real_db}（先运行 fetch_dicts.py 与 build_dict.py）",
              file=sys.stderr)
        return 0
    if shutil.which("ibus-daemon") is None:
        print("skip: 未找到 ibus-daemon", file=sys.stderr)
        return 0

    with tempfile.TemporaryDirectory(prefix="yunhan-e2e-real-") as tmp_name:
        tmp = Path(tmp_name)
        home = tmp / "home"
        config_home = home / ".config"
        cache_home = home / ".cache"
        component_dir = tmp / "data" / "ibus" / "component"
        for d in (config_home, cache_home, component_dir):
            d.mkdir(parents=True, exist_ok=True)

        component_xml = (
            template_path.read_text(encoding="utf-8")
            .replace("@YUNHAN_ENGINE_EXEC@", str(engine_path))
            .replace("@PROJECT_VERSION@", "0.1.0")
        )
        (component_dir / "yunhan.xml").write_text(component_xml, encoding="utf-8")

        sock = tmp / "ibus.sock"
        env = dict(os.environ)
        env.update(
            {
                "HOME": str(home),
                "XDG_CONFIG_HOME": str(config_home),
                "XDG_CACHE_HOME": str(cache_home),
                "IBUS_COMPONENT_PATH": f"{component_dir}:/usr/share/ibus/component",
                "IBUS_ADDRESS": f"unix:path={sock}",
                "YUNHAN_DICT_PATH": str(real_db),
                "YUNHAN_USER_DB_PATH": str(tmp / "user.db"),
            }
        )
        if schema_dir:
            env["GSETTINGS_SCHEMA_DIR"] = schema_dir
            env["GSETTINGS_BACKEND"] = "memory"
        for key in ("DISPLAY", "WAYLAND_DISPLAY", "IBUS_DAEMON_PID"):
            env.pop(key, None)

        log_file = (tmp / "daemon.log").open("w", encoding="utf-8")
        daemon = subprocess.Popen(
            ["ibus-daemon", "-a", f"unix:path={sock}", "-s", "--cache=refresh",
             "--panel=disable"],
            env=env,
            stdout=log_file,
            stderr=log_file,
        )
        try:
            time.sleep(1.5)
            for key in ("HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "IBUS_COMPONENT_PATH",
                        "IBUS_ADDRESS", "YUNHAN_DICT_PATH", "YUNHAN_USER_DB_PATH"):
                os.environ[key] = env[key]
            for key in ("DISPLAY", "WAYLAND_DISPLAY", "IBUS_DAEMON_PID"):
                os.environ.pop(key, None)

            IBus.init()
            bus = IBus.Bus()
            check(bus.is_connected(), "无法连接到测试 ibus-daemon")
            check(bus.set_global_engine("yunhan"), "设置全局引擎 yunhan 失败")
            ctx = bus.create_input_context("yunhan-e2e")
            caps = (
                int(IBus.Capabilite.FOCUS)
                | int(IBus.Capabilite.PREEDIT_TEXT)
                | int(IBus.Capabilite.LOOKUP_TABLE)
                | int(IBus.Capabilite.PROPERTY)
            )
            ctx.set_capabilities(caps)

            commits: list[str] = []
            conn = bus.get_connection()

            def on_commit(_conn, _sender, _path, _iface, _signal, param) -> None:
                payload = param.unpack()[0]
                if isinstance(payload, tuple) and len(payload) >= 3:
                    commits.append(str(payload[2]))
                else:
                    commits.append(str(payload))

            sub_id = conn.signal_subscribe(
                None,
                "org.freedesktop.IBus.InputContext",
                "CommitText",
                ctx.get_object_path(),
                None,
                Gio.DBusSignalFlags.NONE,
                on_commit,
            )

            def pump(ms: int = 150) -> None:
                deadline = time.time() + ms / 1000.0
                while time.time() < deadline:
                    GLib.MainContext.default().iteration(False)
                    time.sleep(0.01)

            def key(keyval: int, keycode: int = 0, state: int = 0) -> bool:
                processed = bool(ctx.process_key_event(keyval, keycode, state))
                pump(40)
                return processed

            def type_text(text: str) -> None:
                for ch in text:
                    key(ord(ch))

            ctx.focus_in()
            pump(300)

            # 五笔：wqiy + 空格 -> 你
            commits.clear()
            type_text("wqiy")
            pump(100)
            check(key(0x20), "空格未被消费")
            pump(300)
            check(commits == ["你"], f"五笔 wqiy 上屏不对: {commits}")

            # 拼音自动回退：nihao + 空格 -> 你好
            commits.clear()
            type_text("nihao")
            pump(100)
            check(key(0x20), "空格未被消费")
            pump(300)
            check(commits == ["你好"], f"拼音 nihao 上屏不对: {commits}")

            # 混排：nih 的零词频五笔前缀被过滤，只剩 尿频，数字 2 选拼音 你好
            commits.clear()
            type_text("nih")
            pump(100)
            check(key(ord("2")), "数字键未被消费")
            pump(300)
            check(commits == ["你好"], f"nih+2 选择拼音 你好不对: {commits}")

            # 前导 ' 强制拼音
            commits.clear()
            key(0x27)  # apostrophe
            type_text("ni")
            pump(100)
            check(key(0x20), "空格未被消费")
            pump(300)
            check(commits == ["你"], f"前导 ' 强制拼音上屏不对: {commits}")

            # Shift_L 单击切换中/英文
            release_mask = 1 << 30
            commits.clear()
            key(0xFFE1, 50, 0)
            key(0xFFE1, 50, release_mask)
            pump(120)
            check(not key(ord("a")), "英文模式下字母不应被消费")
            pump(120)
            check(commits == [], f"英文模式下不应上屏: {commits}")
            key(0xFFE1, 50, 0)
            key(0xFFE1, 50, release_mask)
            pump(120)
            check(key(ord("a")), "切回中文后字母应被消费")
            key(0xFF1B)  # Escape 清空组合
            pump(120)

            conn.signal_unsubscribe(sub_id)
            bus.exit(False)
        finally:
            time.sleep(0.2)
            daemon.terminate()
            try:
                daemon.wait(timeout=3)
            except subprocess.TimeoutExpired:
                daemon.kill()
            log_file.close()

    print("ibus real-dict e2e test passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
