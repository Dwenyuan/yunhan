# 云汉五笔（yunhan）

面向 Linux 桌面的轻量五笔/拼音输入法，基于 **IBus + C++** 实现。

详细架构设计见 [docs/architecture.md](docs/architecture.md)。

## 目标

- **五笔 86 字形**，词库可更新
- **五笔拼音混输**：五笔优先，不会拆字时自动回退拼音
- **拼音候选附带五笔编码**：输入拼音时在候选字旁显示对应的五笔拆法，帮助记忆字形
- **可靠的 Shift 中英文切换**：在窗口焦点切换、锁屏解锁后仍保持正确状态
- 复用 IBus 生态（GTK/Qt/Wayland/XWayland 兼容），不重复实现输入法框架

## 演示

![云汉五笔演示](docs/images/demo.gif)

- 混输候选（`nih`）：五笔 `尿频` 优先，拼音候选附五笔编码，如 `你好  wqvb`、`你会  wqiy wfcu`：

  ![混输候选](docs/images/mixed-input.png)

- 拼音标注（`nihao`）：显示 `你好  wqvb`，空格上屏只提交 `你好`：

  ![拼音候选标注](docs/images/pinyin-annotation.png)

> 截图在隔离的 Xvfb 会话中用真实引擎 + 真实词库 + IBus GTK3 面板录制，因此可见编码弱化色；GNOME Shell 50 候选窗只显示纯文本标注（见 `docs/known-issues.md` KI-2）。

## 当前阶段

M4 已完成，并完成一轮真实桌面验收（GTK3/GTK4 Wayland、XWayland、gnome-terminal、Qt6、焦点切换/Shift 通过），以及性能基准、GTK4 设置窗口、Wine/Electron 兼容修复与 93.7% 行覆盖率测试补强。剩余待定事项见 [docs/known-issues.md](docs/known-issues.md)。

## 计划结构

```
src/            # C++ 引擎实现
  engine/       # IBus engine：按键处理、候选生成、preedit
  dict/         # 码表加载（五笔 86 / 拼音 / 词频）
  config/       # 配置管理
tests/          # 单元测试
scripts/        # 词库下载/转换脚本
```

## 开发依赖（Ubuntu）

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  libibus-1.0-dev libglib2.0-dev libsqlite3-dev
```

## 构建与测试

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## 词库与安装

词库原始文件不提交仓库，由脚本按 `scripts/fetch_manifest.json` 下载并校验：

```bash
python3 scripts/fetch_dicts.py
python3 scripts/build_dict.py \
  --wubi86 data/raw/wubi86.txt \
  --pinyin data/raw/pinyin_simp.dict.yaml \
  --syllables data/syllables.txt \
  --out build/dict/yunhan.db
```

用户级安装（引擎、component、GSettings、词库、图标）：

```bash
scripts/install-user.sh
```

安装后需注销重新登录（或确保 `IBUS_COMPONENT_PATH` 包含用户 component 目录），再到系统输入源设置中添加「云汉五笔」。

## 应用兼容配置（Electron / Chromium）

部分 Chromium/Electron 应用在 GNOME Wayland 下以原生 Wayland 启动时未开启 text-input 协议，需要额外启动参数才能使用输入法。可通过以下任一方式处理：

- 在应用菜单/Activities 搜索并打开 **云汉五笔设置**（安装后会在应用菜单生成「云汉五笔设置」启动项；也可运行 `~/.local/libexec/yunhan/yunhan-settings`），在窗口下方「Electron / Chromium 应用兼容」区域点击 **扫描并配置应用**；
- 或运行脚本：

```bash
scripts/configure-app-ime.sh            # 自动扫描并写入用户级 desktop 覆盖
scripts/configure-app-ime.sh --dry-run  # 只预览，不写入
scripts/configure-app-ime.sh --restore  # 移除云汉五笔生成的覆盖
```

脚本会扫描系统/用户已安装的 desktop 项，依据 Electron/Chromium 运行时特征（`.pak`、`v8_context_snapshot`、`app.asar` 等）识别应用（包括 snap/flatpak），在 `~/.local/share/applications/` 写入带标记的覆盖并注入 `--ozone-platform=wayland --enable-wayland-ime --wayland-text-input-version=3`。不修改系统文件；新安装应用后可重新扫描。需要完全退出并重新启动对应应用才生效。

## 发布打包

```bash
scripts/make-release.sh
```

会在 `build/release/` 生成：
- `yunhan-<version>-linux-<arch>.tar.gz`：含预打包 `yunhan.db`、引擎、component 模板、schema、图标、`scripts/install-user.sh`、`scripts/configure-app-ime.sh/.py`、文档、项目 `LICENSE`/`NOTICE` 与第三方许可；
- `yunhan_<version>_<arch>.deb`（系统安装到 `/usr/libexec/yunhan/`、`/usr/share/ibus/component/` 等，含 `/usr/share/yunhan/dict/yunhan.db` 与命令 `yunhan-configure-app-ime`）。

第三方词库来源、版本与许可见 `data/THIRD_PARTY.md` 与 `LICENSES/`。

## 许可

项目自身代码采用 **Apache License 2.0**（见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)）；随包分发的第三方词库数据许可见 `LICENSES/BSD-3-Clause.txt`（海峰五笔）与 `LICENSES/Apache-2.0.txt`（rime-pinyin-simp），来源登记见 `data/THIRD_PARTY.md`。图标矢量字形轮廓基于 Noto Sans CJK SC（SIL OFL 1.1，见 `LICENSES/OFL-1.1.txt`）。
