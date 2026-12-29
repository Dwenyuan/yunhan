# 已知问题与后续待修事项

> 更新时间：2026-12-29
> 来源：M0–M4 实现自查、覆盖率统计、真实桌面验收（见 `docs/test-plan.md` 4.1）。
> 说明：按优先级逐项处理；每项完成后更新本表状态并补/改对应测试与文档。

## 优先级总览

| 编号 | 事项 | 优先级 | 状态 |
|---|---|---|---|
| KI-1 | 五笔跨编码前缀候选排序被符号/生僻字抢占 | 高 | 已完成（2026-12-29） |
| KI-2 | 候选窗显示（五笔编码弱化色、`show-wubi-code` 视觉）真实桌面未人工核对 | 中 | 已完成（2026-12-29） |
| KI-3 | Qt 应用真实桌面验收未完成（本机无 Qt 示例/绑定） | 中 | 已完成（2026-12-29） |
| KI-4 | 锁屏解锁后 `Shift_L` 验收未执行 | 中 | 已完成（用户手动验证 2026-12-29） |
| KI-5 | 性能与内存指标（P95 < 10 ms、RSS < 100 MB、首键懒加载）未实测 | 中 | 已完成（2026-12-29） |
| KI-6 | `Preferences` 属性菜单仍是占位，无可视化设置窗口 | 低 | 已完成（2026-12-29） |
| KI-7 | 真实桌面安装后需重新登录才能让 GNOME 识别新 component | 低 | 已改进（安装脚本改用 systemd 服务） |
| KI-8 | 演示 GIF / 截图未制作 | 低 | 已完成（2026-12-29） |
| KI-9 | 项目代码许可证未确定 | 低 | 已完成（Apache-2.0，2026-12-29） |
| KI-10 | 测试覆盖率剩余缺口（整体 85.2%） | 低 | 已完成（93.7%，2026-12-29） |
| KI-11 | Wine / Electron（Chromium）应用输入法不可用 | 高 | 已完成（2026-12-29） |

## 详细说明

### KI-1 五笔跨编码前缀候选排序（已完成 2026-12-29）

- **原现象**：海峰五笔 86 两列码表没有显式权重，`build_dict.py` 按“同码内行序”派生权重（`100000 - rank`）。不同编码的第一条候选都是 `100000`，导致前缀查询跨编码排序时按文本字典序把符号/生僻字排在常用词前：输入 `a` 翻到第 2 页首个是符号 `⏀`；输入 `nih` 时五笔前缀候选为 `尿频`、`眉清目秀`、`𢽜`，拼音 `你好` 排第 4。
- **修复内容**：
  - `wubi_entries` 增加 `freq` 列（schema_version 升为 `2`）：由 `build_dict.py` 从 `--pinyin`（rime-pinyin-simp）权重按文本取最大值派生，不新增词库源；
  - `weight` 继续保留海峰同码顺序，精确码组排序仍按 `weight`（`a` → 工/其/东，`ni` → 悄/恍/屑）；
  - 前缀组按 `log2(freq+1)*1000 + weight/1000 + user_boost` 排序；若存在 `freq>0` 候选，过滤 `freq==0` 的符号/生僻项（全零词频时不过滤，保留生僻字兜底）；
  - 真实数据效果：`a` 前缀前几位为 工作/或/东西/其实/或者/其他/项目/功能；`nih` 仅剩 `尿频`（五笔优先）后紧跟拼音 `你好`（数字 2 可选）；旧 `⏀` 等符号不再抢占前缀候选。
- **兼容性**：`schema_version` 变为 2，已有 `yunhan.db` 需用 `scripts/build_dict.py` 重新构建（`scripts/make-release.sh` 会自动重建）。
- **验证**：`test_build_dict.py`（freq 派生）、`test_wubi_dict`（精确顺序保留、前缀频排序、零词频过滤、全零兜底、boost）、`test_ibus_e2e_real_dict.py`（真实词库 `nih`+`2` → `你好`）全部通过。
- **说明**：按需求 FR-3，五笔候选整体仍排在拼音候选之前，因此 `nih` 下 `尿频` 仍排第一；其后的 `你好` 已从第 4 位提升到第 2 位。

### KI-2 候选窗视觉核对（已完成 2026-12-29）

- **结论**：
  - 引擎侧协议输出正确：集成测试已断言拼音候选 `display_text = "你好  wqvb"`、`IBusText` 属性为 `type=2 (FOREGROUND), value=0x888888, start=4, end=8`；上屏 `commit_text` 仍为 `你好`。
  - 发现并修复一个真实 bug：关闭 `show-wubi-code` 时 `display_text` 已变为 `你好`，但 `engine.cpp` 仍按 `annotation` 非空追加属性（start/end 超出显示文本长度）。已改为仅当 `display_text` 实际包含标注且范围合法时才附加属性；集成测试覆盖开/关/再开三种状态。
  - **GNOME Shell 50 限制**：GNOME Shell 候选窗（`ibusCandidatePopup.js`，位于 `/usr/lib/gnome-shell/libshell-18.so` 资源中）只对 preedit 应用 `IBusText` 属性，候选列表使用 `lookupTable.get_candidate(i).get_text()` 纯文本渲染，因此**不会渲染候选的五笔编码弱化色**；桌面上显示纯文本 `汉字  wqiy`（仍带编码标注，上屏只提交汉字）。支持 `IBusText` 属性的面板（如 ibus-ui-gtk3）仍可使用弱化色。
- **验证**：`tests/test_ibus_integration.py` 新增 `UpdateLookupTable` 信号断言（显示文本、属性范围/颜色、`ShowWubiCode` 开关切换）。
- **后续可选**：若要在 GNOME Shell 中视觉区分编码，需要 GNOME Shell 上游支持候选属性，或改用其它面板；当前采用文本标注作为通用兜底。

### KI-3 Qt 应用验收（已完成 2026-12-29）

- **环境**：本机已安装 `qt6-base-dev`、`qt6-wayland` 与 `qt6-qpa-plugins`，无需额外安装；用 `g++ $(pkg-config --cflags --libs Qt6Widgets)` 编译最小 Qt6 Widgets 测试窗口（全屏 `QLineEdit`，`textChanged` 写入文件）验证。
- **Qt6 Wayland 实测通过**：
  - `wqiy` + 空格 → `你`；`nihao` + 空格 → `你好`
  - `ni` + 空格 → `悄`（五笔优先）；`'ni` + 空格 → `你`（前导 `'` 强制拼音）
  - `nih` + `2` → `你好`（混排候选中数字选词，KI-1 排序生效）
  - `a` + 空格 → `其`（此前验收选择过 `其`，用户词频学习生效）
  - `Shift_L` 单击切换中/英（`abc你`）；`Shift_R` 单击不切换（`你`）
- **未测分支**：Qt `QT_QPA_PLATFORM=xcb`（XWayland）因当前会话缺少 `XAUTHORITY` 无法连接 `:0`，未测；Qt Wayland 已覆盖验收要求。
- **备注**：验收产生的选词记录写入 `~/.local/share/yunhan/user.db`（学习行为正常）；如需重置用户词频可删除该文件。

### KI-4 锁屏解锁后 Shift 验收（已完成 2026-12-29）

- **结果**：用户手动锁屏 → 解锁后验证 `Shift_L` 切换正常（KI-4 通过）。
- **场景澄清**：本项验证的是“锁屏/解锁产生 focus/reset 事件后，引擎的 Shift 与组合状态没有残留、解锁回到普通应用仍能单按 `Shift_L` 切换中/英”，不是要求锁屏界面支持中文输入（原始 `ibus-table` 痛点即失焦/解锁后 Shift 失灵）。
- **锁屏密码框**：锁屏条目是否启用 IBus/中文由 GNOME Shell 与当前输入源决定；理想上密码框应强制英文/数字直通。当前引擎尚未处理 IBus `SetContentType` 的 `purpose=PASSWORD` 来强制英文，可作为后续可选优化（需要实测 GNOME 锁屏是否传入该 purpose）。
- **状态**：原始验收项完成；强制密码框英文作为新可选需求未纳入当前修复。

### KI-5 性能与内存实测（已完成 2026-12-29）

- **基准程序**：`tests/bench_latency.cpp`（目标 `bench_latency`，已接入 CTest），加载真实 11 MB `yunhan.db`（五笔 193,680 条 + 拼音 65,125 条），通过 `StateMachine::on_key` 模拟 8 组典型输入序列（`wqiy`、`wqi`、`nihao`、`nih`、`zhongguo`、`a`、`'ni`、翻页共 5,700 次按键），统计单次按键耗时与 `/proc/self/status` 内存。
- **实测结果（Release，2026-12-29）**：
  - 首次懒加载：`219.62 ms`（`ensure_loaded()`，只发生在第一次输入）
  - 按键延迟：P50 `0.022 ms`、P95 `4.210 ms`、P99 `4.898 ms`、Max `6.042 ms`（NFR-1 目标 ≤ 10 ms，通过）
  - 内存：加载后 RSS `70.8 MB`、压测后 `71.1 MB`、峰值 `71.1 MB`（NFR-2 目标 < 100 MB，通过）
- **门禁**：`bench_latency` 超过阈值（P95 > 10 ms 或峰值 RSS > 100 MB）返回非零；真实词库不存在时自动跳过。
- **说明**：首次加载 220 ms 为一次性成本，不影响 `ibus-daemon` 拉起；如需进一步降低首键延迟可后续做异步/内存镜像优化（当前满足 NFR-3）。

### KI-6 设置入口与设置窗口（已完成 2026-12-29）

- **实现**：新增独立 GTK4 设置程序 `yunhan-settings`（`src/settings/main.cpp`），在 `Preferences` 属性菜单激活时由引擎按同目录（或 PATH）查找并以 `g_spawn_async` 启动。
- **绑定配置项**（写入 `org.yunhan.ibus` GSettings）：`page-size`（5–9 数字框）、`show-wubi-code`（开关）、`left-shift-action`（下拉）、`remember-input-mode`（开关）、`enter-action`（下拉）、`debug-log`（开关）。
- **构建/打包**：GTK4 存在时由 CMake 构建并安装；`install-user.sh`、`scripts/make-release.sh` 的 tar.gz/deb 均包含 `yunhan-settings`。
- **测试**：`settings_app_smoke` 在 `xvfb-run` 下以 `--check` 构建完整窗口并校验 schema 绑定（16 项测试全过）。

### KI-7 首次安装体验（已改进）

- **现状**：IBus 1.5.34 默认不扫描用户 component 目录，`install-user.sh` 写入 `~/.config/environment.d/90-yunhan-ibus.conf` 后需要注销重新登录；重新登录后还应在 GNOME 设置 → 键盘 → 输入源中添加「云汉五笔」。真实桌面验收时临时用带 `IBUS_COMPONENT_PATH` 的 `ibus-daemon --cache=refresh` 启动，测试后已还原用户输入源。
- **已改进**：`install-user.sh` 不再调用 `ibus restart`（可能留下跨注销存活的手动 daemon，导致新会话 `org.freedesktop.IBus.session.GNOME.service` 报“已有 ibus-daemon”失败），改为在 GNOME 环境下通过 `systemctl --user set-environment` + 重启 `org.freedesktop.IBus.session.GNOME.service` 生效；无 systemd 环境才回退 `ibus restart`。
- **注意**：仍需确保系统 IBus 服务由 systemd 管理，避免手动 `ibus-daemon --daemonize` 跨会话残留。
- **XIM 服务**：重启 IBus daemon 会结束旧的 `ibus-x11`，导致 Wine/X11 应用的 XIM 不可用；`install-user.sh` 现会在重启服务后通过 `systemd-run --user --unit=yunhan-ibus-x11 --collect` 重新拉起 `ibus-x11`（带入 `DISPLAY` 与 `XAUTHORITY`），见 KI-11。

### KI-8 演示素材（已完成 2026-12-29）

- **产出**（`docs/images/`）：
  - `mixed-input.png`：输入 `nih` 时的混输候选，五笔 `尿频` 在前，拼音 `你好  wqvb`、`你会  wqiy wfcu`、`你还  wqgi` 等紧跟并显示五笔编码；
  - `pinyin-annotation.png`：输入 `nihao` 时的单候选 `你好  wqvb`，五笔编码以弱化色显示，空格上屏仅提交 `你好`；
  - `demo.gif`：完整演示输入 `nihao` 选词上屏 `你好`，再输入 `wqiy` 选词上屏 `你`（1200×700，约 60 KB）。
- **生成方式**：在隔离的 `Xvfb :98` + 临时 `dbus-run-session` 中启动独立 `ibus-daemon` 与真实引擎/11 MB 真实词库，使用 IBus GTK3 面板（`/usr/libexec/ibus-ui-gtk3`）和临时 GTK3 演示窗口；用 `xdotool` 注入按键、`import` 截屏，ImageMagick `convert` 将帧序列优化为 GIF。全程未使用真实桌面会话，无用户窗口/隐私内容。
- **说明**：截图展示的是 IBus GTK3 面板的候选窗，因此能看到五笔编码弱化色；GNOME Shell 50 的候选窗只渲染纯文本（见 KI-2），实际桌面显示为 `你好  wqvb` 纯文本标注。演示窗口脚本仅用于截屏，未纳入仓库。

### KI-9 项目代码许可证（已完成 2026-12-29）

- **决定**：项目自身代码采用 **Apache License 2.0**，已补充根目录 `LICENSE`（全文）与 `NOTICE`（版权与第三方声明）；第三方词库数据许可继续按 `LICENSES/BSD-3-Clause.txt`（海峰五笔）与 `LICENSES/Apache-2.0.txt`（rime-pinyin-simp）随包分发，来源登记见 `data/THIRD_PARTY.md`。
- **打包/安装**：`scripts/make-release.sh` 将 `LICENSE`/`NOTICE` 放入 tar.gz 根目录与 deb 的 `/usr/share/doc/yunhan/`；`scripts/install-user.sh` 与 CMake `install` 也安装项目许可文件到用户/系统文档目录。

### KI-10 覆盖率剩余缺口（已完成 2026-12-29）

- **复测方式**：
  ```bash
  cmake -S . -B build-cov -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_CXX_FLAGS="--coverage -O0 -g" -DCMAKE_EXE_LINKER_FLAGS="--coverage"
  cmake --build build-cov
  ctest --test-dir build-cov -E bench_latency --output-on-failure
  ```
  Debug `-O0` 下 `bench_latency` 的延迟阈值不适用，因此覆盖率运行排除该用例（Release 基准仍由正常构建的 CTest 校验）。
- **最新结果**：全仓 `src/` 行覆盖 **93.7%（1434/1531）**，18/18 覆盖率用例通过（正常 Release 构建共 19 项 CTest）。
  - 主要文件：`dict/wubi_dict.cpp`、`dict/char_to_wubi.cpp`、`util/log.cpp`、`version.cpp` 100%；`dict/dictionary_service.cpp` 99.2%；`engine/candidate.cpp` 98.6%；`engine/state_machine.cpp` 98.0%；`dict/pinyin_dict.cpp` 98.0%；`engine/shift_detector.cpp` 97.6%；`dict/user_dict.cpp` 96.7%；`util/utf8.cpp` 96.0%；`settings/main.cpp` 82.1%（新增应用兼容扫描 GUI）；`ibus/engine.cpp` 93.3%；`config/settings.cpp` 91.8%；`main.cpp` 69.0%。
- **新增测试**：
  - `UserDict`：环境变量路径优先级、未知 kind/NULL 行跳过、隐式 load、备份路径被占用失败降级、坏表结构备份重建、独占锁导致 `BEGIN IMMEDIATE` 失败、表被删除导致写入失败后的回滚/重试；
  - `StateMachine`：上下翻页、小键盘数字、无候选/空缓冲标点、组合中再次 `'`、未处理功能键、释放/修饰键、reset/disable、同值模式切换；
  - `Candidate` / `ShiftDetector` / `utf8`：空列表/翻页复位、keycode=0 回退 keysym、修饰键自动重复置 dirty、4 字节 UTF-8 与非法前导字节；
  - `WubiDict` / `CharToWubi` / `DictionaryService`：缺表与 `error=nullptr` 错误分支、NULL 字段、同权文本排序、默认路径优先级、缺 meta/旧 schema 降级、析构自动刷盘；
  - `PinyinDict`：等长多切分、无效行跳过、缺表错误分支、单前缀切分上限截断；
  - 新增 `tests/test_engine.cpp`（CMake 拆出 `yunhan-ibus` 静态库供 `yunhan-engine` 与测试共用），直接验证 `enable/disable/reset/finalize`、按键/释放事件、Shift 切换、属性菜单、focus-out 立即刷盘及 user.db 落盘；
  - `settings_app_smoke` 在 `--check` 下遍历并操作开关/数字框/下拉框校验 GSettings 绑定；新增 `settings_app_missing_schema` 验证缺 schema 时退出码非零；
  - `test_ibus_integration.py`：防抖 2 秒刷盘（轮询等待 GLib 秒级定时器）、组合中 `reset`、`Preferences` 属性激活（使用临时复制的引擎与假 `yunhan-settings`，不拉起真实 GUI 进程）；设置窗口 smoke 测试通过 `dbus-run-session` 隔离会话总线，并模拟点击「扫描并配置应用」按钮校验状态更新；新增 `test_configure_app_ime.py` 覆盖自动扫描、snap/flatpak、Flutter 防误判、幂等、恢复与旧版覆盖迁移。
- **剩余缺口说明**：主要是防御性/不可达分支（如 `recompute` 非组合分支、`state_machine` 尾部默认分支、部分回滚错误路径）、`main.cpp` 的 IBus 连接失败启动分支、30 秒周期刷盘回调与设置窗口缺 schema 时的正常 GUI 分支；后续可按需补强。

### KI-11 Wine / Electron 应用输入法不可用（已完成 2026-12-29）

- **现象**：Wine 程序（如企业微信）和 Electron/Chromium 程序（Edge、QQ、Obsidian、嘉立创 EDA、微信内置浏览器等）无法使用云汉五笔；其他 GTK/Qt 应用正常。
- **原因与修复**：
  1. **Wine / XWayland（XIM）**：Wine 通过 XIM 协议接入输入法，依赖 X11 上运行 `ibus-x11` 且 `XIM_SERVERS=@server=ibus`。GNOME 登录时由 `/etc/xdg/Xwayland-session.d/10-ibus-x11` 启动 `ibus-x11 &`；但安装脚本重启 `org.freedesktop.IBus.session.GNOME.service` 会令旧 `ibus-x11` 随 daemon 一起退出，此后 XIM 服务消失。修复：`scripts/install-user.sh` 在重启 IBus 服务后调用 `start_ibus_x11()`，通过用户级 transient systemd 单元 `yunhan-ibus-x11.service` 启动 `/usr/libexec/ibus-x11 --kill-daemon`，显式传入当前会话的 `DISPLAY` 与 `XAUTHORITY`。当前会话已重新拉起，`xprop -root XIM_SERVERS` 输出 `@server=ibus`；修复前已启动的 Wine 程序需重启一次以重新连接 XIM。
  2. **Electron / Chromium（Wayland text-input）**：这些应用在 GNOME Wayland 下默认以原生 Wayland 运行但未开启 IME，IBus 收不到按键。需为其启动参数加上 `--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3`（`text-input-v3` 自 Chromium 129 起支持，GNOME/Mutter 仅实现 v3 协议）。
     - **自动扫描**：`scripts/configure-app-ime.py`（`scripts/configure-app-ime.sh` 为兼容入口）扫描 `XDG_DATA_DIRS`、snap、flatpak 的 desktop 项，依据 `resources.pak`/`v8_context_snapshot.bin`/`chrome_100_percent.pak`/`app.asar` 等特征识别 Electron/Chromium（避免把同样带 `icudtl.dat` 的 Flutter 应用误判），在 `~/.local/share/applications/` 写入带标记的用户级覆盖并注入参数；不修改系统文件。支持 `--dry-run`、`--restore`、`--json` 和 `--force`。当前本机扫描 128 个桌面项，识别并配置 Edge、QQ、Obsidian、嘉立创 EDA 4 个应用；重复运行幂等。
     - **GUI 入口**：`yunhan-settings` 新增「Electron / Chromium 应用兼容」区域和「扫描并配置应用」按钮，点击后调用上述脚本并在窗口内显示扫描/配置结果；新安装应用后再次点击扫描即可。另新增 `data/yunhan-settings.desktop.in`，`install-user.sh`/CMake/deb 都安装「云汉五笔设置」应用菜单启动项，用户可在应用菜单搜索「云汉五笔设置」打开（GNOME Shell 输入源菜单不显示 IBus 属性菜单，桌面启动项更易发现）。
     - **注意事项**：`NoDisplay=true`/`Hidden=true` 的辅助桌面项（如 `WeChatAppEx`）不处理；用户已有自定义 desktop 覆盖默认跳过（`--force` 可覆盖）；Flatpak/Snap 沙箱中若无法读取应用目录可能需要手动处理。
- **说明**：微信主程序为 Qt，使用 `QT_IM_MODULE=ibus`（会话环境已设置）由 IBus 接入；`WeChatAppEx`（微信内置 Chromium 运行时）由其主程序拉起且不转发 IME 参数，属于微信上游启动参数限制；若仅微信内置浏览器/小程序页面仍不可用，需等待微信支持或改用 XWayland 运行微信。
