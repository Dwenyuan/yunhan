#!/usr/bin/env python3
"""IBus 集成测试：启动独立 ibus-daemon，验证引擎发现、按键消费与五笔上屏。"""

from __future__ import annotations

import os
import shutil
import sqlite3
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
    if len(sys.argv) not in (5, 6):
        print("usage: test_ibus_integration.py ENGINE TEMPLATE BUILD_DICT FIXTURE [SCHEMA_DIR]",
              file=sys.stderr)
        return 2
    if shutil.which("ibus-daemon") is None:
        print("skip: 未找到 ibus-daemon", file=sys.stderr)
        return 0

    engine_path, template_path, build_script, fixture = map(Path, sys.argv[1:5])
    schema_dir = sys.argv[5] if len(sys.argv) == 6 else ""
    fixtures_dir = fixture.parent
    pinyin_fixture = fixtures_dir / "pinyin_mini.tsv"
    syllables_fixture = fixtures_dir / "syllables_mini.txt"
    with tempfile.TemporaryDirectory(prefix="yunhan-ibus-test-") as tmp_name:
        tmp = Path(tmp_name)
        home = tmp / "home"
        config_home = home / ".config"
        cache_home = home / ".cache"
        component_dir = tmp / "data" / "ibus" / "component"
        for d in (config_home, cache_home, component_dir):
            d.mkdir(parents=True, exist_ok=True)

        db_path = tmp / "yunhan.db"
        built = subprocess.run(
            [
                sys.executable,
                str(build_script),
                "--wubi86",
                str(fixture),
                "--pinyin",
                str(pinyin_fixture),
                "--syllables",
                str(syllables_fixture),
                "--out",
                str(db_path),
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        check(built.returncode == 0, f"构建夹具词库失败: {built.stderr}")

        # 复制引擎到临时目录（旁边不放 yunhan-settings），并提供假的设置程序，
        # 这样 Preferences 属性激活测试不会拉起真实 GUI 进程或残留会话总线名称。
        engine_path = engine_path.resolve()
        engine_copy = tmp / "engine" / "yunhan-engine"
        engine_copy.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(engine_path, engine_copy)
        engine_copy.chmod(0o755)
        fake_bin = tmp / "bin"
        fake_bin.mkdir(parents=True, exist_ok=True)
        fake_settings = fake_bin / "yunhan-settings"
        fake_settings.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        fake_settings.chmod(0o755)

        template = template_path.read_text(encoding="utf-8")
        component_xml = (
            template.replace("@YUNHAN_ENGINE_EXEC@", str(engine_copy))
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
                "YUNHAN_DICT_PATH": str(db_path),
                "YUNHAN_USER_DB_PATH": str(tmp / "user.db"),
                "PATH": f"{fake_bin}:{os.environ.get('PATH', '')}",
            }
        )
        if schema_dir:
            env["GSETTINGS_SCHEMA_DIR"] = schema_dir
            env["GSETTINGS_BACKEND"] = "memory"
        for key in ("DISPLAY", "WAYLAND_DISPLAY", "IBUS_DAEMON_PID"):
            env.pop(key, None)

        daemon_log = (tmp / "daemon.log").open("w", encoding="utf-8")
        daemon = subprocess.Popen(
            [
                "ibus-daemon",
                "-a",
                f"unix:path={sock}",
                "-s",
                "--cache=refresh",
                "--panel=disable",
            ],
            env=env,
            stdout=daemon_log,
            stderr=daemon_log,
        )
        try:
            time.sleep(1.5)
            for key in ("HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "IBUS_COMPONENT_PATH",
                        "IBUS_ADDRESS", "YUNHAN_DICT_PATH"):
                os.environ[key] = env[key]
            for key in ("DISPLAY", "WAYLAND_DISPLAY", "IBUS_DAEMON_PID"):
                os.environ.pop(key, None)

            IBus.init()
            bus = IBus.Bus()
            check(bus.is_connected(), "无法连接到测试 ibus-daemon")
            indices = [e.get_name() for e in bus.list_engines()]
            check("yunhan" in indices, f"ibus list-engines 中未找到 yunhan: {indices[:5]}")
            check(bus.set_global_engine("yunhan"), "设置全局引擎 yunhan 失败")

            ctx = bus.create_input_context("yunhan-test")
            caps = (
                int(IBus.Capabilite.FOCUS)
                | int(IBus.Capabilite.PREEDIT_TEXT)
                | int(IBus.Capabilite.LOOKUP_TABLE)
                | int(IBus.Capabilite.PROPERTY)
            )
            ctx.set_capabilities(caps)

            commits: list[str] = []
            lookup_tables: list[list[dict]] = []
            conn = bus.get_connection()

            def on_commit(_conn, _sender, _path, _iface, _signal, param) -> None:
                payload = param.unpack()[0]
                # IBusText 序列化为 (type_name, props, text, attrlist)
                if isinstance(payload, tuple) and len(payload) >= 3:
                    commits.append(str(payload[2]))
                else:
                    commits.append(str(payload))

            def parse_lookup_table(param) -> list[dict]:
                payload = param.unpack()[0]
                candidates = []
                if isinstance(payload, tuple):
                    for item in payload:
                        if isinstance(item, list) and item and isinstance(item[0], tuple):
                            candidates = item
                            break
                parsed = []
                for cand in candidates:
                    attrs = []
                    attrlist = cand[3] if isinstance(cand, tuple) and len(cand) >= 4 else None
                    if isinstance(attrlist, tuple) and len(attrlist) >= 3:
                        for attr in (attrlist[2] or []):
                            if isinstance(attr, tuple) and len(attr) >= 6:
                                attrs.append({
                                    "type": attr[2],
                                    "value": attr[3],
                                    "start": attr[4],
                                    "end": attr[5],
                                })
                    parsed.append({"text": str(cand[2]), "attrs": attrs})
                return parsed

            def on_lookup(_conn, _sender, _path, _iface, _signal, param) -> None:
                lookup_tables.append(parse_lookup_table(param))

            sub_id = conn.signal_subscribe(
                None,
                "org.freedesktop.IBus.InputContext",
                "CommitText",
                ctx.get_object_path(),
                None,
                Gio.DBusSignalFlags.NONE,
                on_commit,
            )
            lookup_sub_id = conn.signal_subscribe(
                None,
                "org.freedesktop.IBus.InputContext",
                "UpdateLookupTable",
                ctx.get_object_path(),
                None,
                Gio.DBusSignalFlags.NONE,
                on_lookup,
            )

            def pump(ms: int = 200) -> None:
                deadline = time.time() + ms / 1000.0
                while time.time() < deadline:
                    GLib.MainContext.default().iteration(False)
                    time.sleep(0.01)

            ctx.focus_in()
            pump(300)
            check(ctx.get_engine().get_name() == "yunhan", "输入上下文未绑定 yunhan 引擎")

            def press(name: str) -> bool:
                processed = ctx.process_key_event(getattr(IBus, "KEY_" + name), 0, 0)
                pump(40)
                return bool(processed)

            for ch in ("w", "q", "i", "y"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(100)
            check(press("space"), "空格未被引擎消费")
            pump(300)
            check(commits == ["你"], f"五笔 wqiy 上屏结果不对: {commits}")

            # 选词后 2 秒防抖刷盘（GLib 秒级定时器有合并延迟，轮询等待）
            user_db = tmp / "user.db"
            debounced = None
            deadline = time.time() + 6.0
            while time.time() < deadline:
                if user_db.exists():
                    try:
                        with sqlite3.connect(user_db) as udb:
                            row = udb.execute(
                                "SELECT count FROM user_freq WHERE kind='wubi' "
                                "AND ctx='wqiy' AND text='你'"
                            ).fetchone()
                        if row is not None and row[0] >= 1:
                            debounced = row
                            break
                    except sqlite3.Error:
                        pass
                pump(200)
            check(debounced is not None and debounced[0] >= 1,
                  f"防抖刷盘未写入选词: {debounced}")

            # 组合中 reset 清空缓冲，随后空格不被消费也不上屏
            commits.clear()
            for ch in ("w", "q"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(80)
            ctx.reset()
            pump(200)
            processed = ctx.process_key_event(IBus.KEY_space, 0, 0)
            pump(150)
            check(not processed, "reset 后空格不应被消费")
            check(commits == [], f"reset 后不应上屏: {commits}")

            # 数字选词：wq 下第 2 个候选为 你好（夹具）
            commits.clear()
            for ch in ("w", "q", "2"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(300)
            check(commits == ["你好"], f"数字选词结果不对: {commits}")

            # 拼音自动回退：ni + 空格 -> 你
            commits.clear()
            for ch in ("n", "i"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(100)
            check(press("space"), "空格未被引擎消费")
            pump(300)
            check(commits == ["你"], f"拼音 ni 上屏结果不对: {commits}")

            # 拼音末尾未完整音节补全：nih + 空格 -> 你好
            commits.clear()
            for ch in ("n", "i", "h"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(100)
            check(press("space"), "空格未被引擎消费")
            pump(300)
            check(commits == ["你好"], f"拼音 nih 前缀补全结果不对: {commits}")

            # 属性菜单：InputMode 切换英文/中文
            commits.clear()
            ctx.property_activate("InputMode", 0)
            pump(150)
            processed = ctx.process_key_event(IBus.KEY_a, 0, 0)
            pump(120)
            check(not processed, "英文模式下字母不应被引擎消费")
            check(commits == [], f"英文模式下不应上屏: {commits}")
            ctx.property_activate("InputMode", 0)
            pump(150)
            processed = ctx.process_key_event(IBus.KEY_a, 0, 0)
            pump(120)
            check(processed, "切回中文模式后字母应被消费")
            ctx.process_key_event(IBus.KEY_Escape, 0, 0)
            pump(120)

            # 候选显示文本与五笔编码标注属性（弱化色 0x888888）
            lookup_tables.clear()
            for ch in ("n", "i", "h", "a", "o"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(200)
            check(bool(lookup_tables), "未收到 UpdateLookupTable 信号")
            cand = lookup_tables[-1][0]
            check(cand["text"] == "你好  wqvb", f"拼音候选显示文本不对: {cand['text']}")
            check(cand["attrs"] == [{"type": 2, "value": 0x888888, "start": 4, "end": 8}],
                  f"标注属性不对: {cand['attrs']}")
            ctx.process_key_event(IBus.KEY_Escape, 0, 0)
            pump(120)

            # ShowWubiCode 关闭后不再显示标注/属性
            ctx.property_activate("ShowWubiCode", 0)
            pump(150)
            lookup_tables.clear()
            for ch in ("n", "i", "h", "a", "o"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(200)
            cand = lookup_tables[-1][0]
            check(cand["text"] == "你好", f"关闭 show-wubi-code 后显示文本不对: {cand['text']}")
            check(cand["attrs"] == [], f"关闭后不应有标注属性: {cand['attrs']}")
            ctx.process_key_event(IBus.KEY_Escape, 0, 0)
            pump(120)
            ctx.property_activate("ShowWubiCode", 0)
            pump(150)

            # ShowWubiCode 重新打开后恢复标注
            lookup_tables.clear()
            for ch in ("n", "i", "h", "a", "o"):
                check(press(ch), f"按键 {ch} 未被引擎消费")
            pump(200)
            cand = lookup_tables[-1][0]
            check(cand["text"] == "你好  wqvb", f"重新打开后显示文本不对: {cand['text']}")
            ctx.process_key_event(IBus.KEY_Escape, 0, 0)
            pump(120)

            # Preferences 属性激活不应崩溃（测试环境无显示器时设置窗口会自行退出）
            ctx.property_activate("Preferences", 0)
            pump(400)

            # focus_out 触发用户词频刷盘
            ctx.focus_out()
            pump(300)
            user_db = tmp / "user.db"
            check(user_db.exists(), "user.db 未创建")
            with sqlite3.connect(user_db) as udb:
                rows = dict(
                    ((kind, ctx_key, text), count)
                    for kind, ctx_key, text, count in udb.execute(
                        "SELECT kind, ctx, text, count FROM user_freq"
                    )
                )
            check(rows.get(("pinyin", "ni", "你"), 0) >= 1,
                  f"拼音选词未记录到 user.db: {rows}")
            check(rows.get(("wubi", "wqiy", "你"), 0) >= 1,
                  f"五笔选词未记录到 user.db: {rows}")

            conn.signal_unsubscribe(sub_id)
            conn.signal_unsubscribe(lookup_sub_id)
            ctx.destroy()
            pump(300)
            bus.exit(False)
        finally:
            time.sleep(0.2)
            daemon.terminate()
            try:
                daemon.wait(timeout=3)
            except subprocess.TimeoutExpired:
                daemon.kill()
            daemon_log.close()

    print("ibus integration test passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
