# 云汉五笔（yunhan）

面向 Linux 桌面的轻量五笔/拼音输入法，基于 **IBus + C++** 实现。

- 项目主页：<https://github.com/Dwenyuan/yunhan>
- 下载安装包：[GitHub Releases](https://github.com/Dwenyuan/yunhan/releases)
- 详细架构设计：[docs/architecture.md](docs/architecture.md)

## 主要特性

- **五笔 86**：支持全码、简码和前缀候选
- **五笔拼音混输**：五笔优先，不会拆字时自动回退拼音
- **拼音候选附带五笔编码**：输入拼音时在候选旁显示对应五笔编码，帮助记忆字形；上屏只提交汉字
- **可靠的 Shift 中英文切换**：在窗口焦点切换、锁屏解锁后仍保持正确状态
- 复用 IBus 生态（GTK/Qt/Wayland/XWayland 兼容），不重复实现输入法框架

## 演示

![云汉五笔演示](docs/images/demo.gif)

- 混输候选（`nih`）：五笔 `尿频` 优先，拼音候选附五笔编码，如 `你好  wqvb`、`你会  wqiy wfcu`：

  ![混输候选](docs/images/mixed-input.png)

- 拼音标注（`nihao`）：显示 `你好  wqvb`，空格上屏只提交 `你好`：

  ![拼音候选标注](docs/images/pinyin-annotation.png)

> 截图在隔离的 Xvfb 会话中用真实引擎 + 真实词库 + IBus GTK3 面板录制，因此可见编码弱化色；GNOME Shell 50 候选窗只显示纯文本标注（见 `docs/known-issues.md` KI-2）。

## 安装

### 方式一：使用 deb 安装包（Ubuntu / Debian，推荐）

从 [Releases](https://github.com/Dwenyuan/yunhan/releases) 下载最新的 `.deb`，例如：

```bash
wget https://github.com/Dwenyuan/yunhan/releases/download/v0.1.0/yunhan_0.1.0_amd64.deb
sudo apt install ./yunhan_0.1.0_amd64.deb
```

deb 会安装引擎、词库、图标、设置程序、应用菜单启动项和兼容配置工具。安装后建议注销重新登录一次，然后在系统输入源设置中添加「云汉五笔」。

### 方式二：使用 tar.gz 用户级安装

适合不想安装系统包、或希望装到当前用户目录的情况。下载 tar.gz 后解压并运行安装脚本：

```bash
wget https://github.com/Dwenyuan/yunhan/releases/download/v0.1.0/yunhan-0.1.0-linux-amd64.tar.gz
tar -xzf yunhan-0.1.0-linux-amd64.tar.gz
cd yunhan-0.1.0-linux-amd64
./scripts/install-user.sh
```

脚本会安装到 `~/.local/libexec/yunhan/`、`~/.local/share/ibus/component/`、`~/.local/share/yunhan/` 等用户目录，并写入 `~/.config/environment.d/90-yunhan-ibus.conf`。首次安装后需要注销重新登录，让 `IBUS_COMPONENT_PATH` 生效。

> 用户级安装需要系统已有 `ibus`、`python3` 和 GTK4 运行库（Ubuntu 桌面默认已有）；设置窗口需要 GTK4。

### 添加输入源

安装完成后，在 GNOME 设置中启用：

1. 打开 **设置 → 键盘 → 输入源**；
2. 点击 **+**，搜索并添加 **云汉五笔**；
3. 用 `Super + Space` 切换到云汉五笔（或点击顶部输入源菜单选择）。

如果列表里暂时没有出现，先注销重新登录，再确认：

```bash
ibus list-engine | grep yunhan
```

## 使用方法

### 输入五笔

直接输入五笔 86 编码，例如：

| 输入 | 结果 |
|---|---|
| `wqiy` + 空格 | `你` |
| `wqi` | 显示前缀候选列表 |
| `zz` + 空格 | 没有候选时上屏原始字母 `zz` |

### 输入拼音 / 混输

可以直接按拼音输入，不需要切换输入方式：

| 输入 | 结果 |
|---|---|
| `nihao` + 空格 | `你好` |
| `nih` | 末尾未完成音节补全，候选包含 `你好` 等 |
| `'ni` + 空格 | 强制按拼音处理，上屏 `你`（避免被当成五笔编码） |

拼音候选会显示对应五笔编码，例如 `你好  wqvb`；实际提交到应用的内容只有 `你好`。

### 候选操作

| 按键 | 作用 |
|---|---|
| 数字键 `1`–`9` | 选择当前页对应候选 |
| `PageUp` / `PageDown`、方向键上/下 | 翻页 |
| `Backspace` | 删除最后一位编码 |
| `Esc` | 取消当前组合，不提交内容 |
| `Space` | 上屏当前页第一个候选；无候选时上屏原始编码 |
| `Enter` | 默认上屏第一个候选（可在设置中改为上屏原始字母） |
| 标点等可打印字符 | 先上屏首候选/原始编码，再输入该标点 |

### Shift 切换中英文

- **左 Shift 单击**：切换中文/英文模式（按下后释放，期间没有按其他键）；
- **右 Shift 单击**：不切换；
- 长按 Shift 不会连续切换（松开时仍按一次单击处理）；
- `Shift + 字母` 不会触发切换；
- 窗口失焦、重置或解锁后会自动复位按键状态，不会出现 Shift 卡死。

### 打开设置

在应用菜单 / Activities 搜索 **云汉五笔设置** 打开。

也可以用命令启动（按安装方式选择路径）：

- deb 安装：`/usr/libexec/yunhan/yunhan-settings`
- tar.gz 用户级安装：`~/.local/libexec/yunhan/yunhan-settings`

设置窗口支持：

- 每页候选数（5–9）
- 拼音候选显示五笔编码
- 左 Shift 行为（切换中/英文或禁用）
- 焦点切换后保留中/英文状态
- 回车行为（提交首候选 / 提交原始字母）
- 调试日志（只记录事件，不记录用户输入内容）

### Electron / Chromium 应用兼容

部分 Chromium/Electron 应用在 GNOME Wayland 下以原生 Wayland 启动时未开启 text-input 协议，需要额外启动参数才能使用输入法。可以：

- 打开 **云汉五笔设置**，在「Electron / Chromium 应用兼容」区域点击 **扫描并配置应用**；
- 或使用命令行工具（按安装方式选择）：

```bash
# 源码目录
scripts/configure-app-ime.sh

# deb 安装
yunhan-configure-app-ime

# tar.gz 用户级安装
~/.local/libexec/yunhan/configure-app-ime.sh
```

以上命令都支持 `--dry-run`（只预览，不写入）和 `--restore`（移除云汉五笔生成的覆盖）。脚本会扫描已安装的 desktop 项，根据 Chromium/Electron 运行时特征识别应用（包括 snap/flatpak），在 `~/.local/share/applications/` 写入用户级启动覆盖并注入 Wayland IME 参数。不会修改系统文件；新安装应用后可重新扫描，配置完成后需要完全退出并重新启动对应应用。

## 常见问题

### 输入法列表里找不到云汉五笔

- 用户级安装后请注销重新登录，确保 `IBUS_COMPONENT_PATH` 生效；
- 检查 `ibus list-engine | grep yunhan`；
- 确认 GNOME 设置 → 键盘 → 输入源中已添加「云汉五笔」。

### 某些 Electron / Chromium 应用无法输入中文

打开「云汉五笔设置」点击 **扫描并配置应用**，或执行对应安装方式的命令行工具（见「Electron / Chromium 应用兼容」一节），然后完全退出并重新启动对应应用。

### Wine 应用无法输入中文

Wine 依赖 XIM 服务 `ibus-x11`。先确认：

```bash
pgrep -fa ibus-x11
xprop -root XIM_SERVERS
```

正常情况下应看到 `@server=ibus`（如果 `xprop` 连不上 X 显示，请确认当前图形会话的 `DISPLAY`/`XAUTHORITY` 环境变量）。若 `ibus-x11` 没有运行，注销重新登录会自动启动；也可以在当前图形终端临时启动：

```bash
nohup /usr/libexec/ibus-x11 --kill-daemon >/dev/null 2>&1 &
```

若刚重新安装或重启过 IBus，请重新启动 Wine 应用。deb 安装和用户级安装二选一即可，不需要重复运行 `install-user.sh`。

### 如何重置用户词频

选词产生的用户词频保存在 `~/.local/share/yunhan/user.db`。关闭相关输入状态后删除该文件，下次启动会重新创建空词库：

```bash
rm -f ~/.local/share/yunhan/user.db
```

### 卸载

- deb 安装：`sudo apt remove yunhan`
- 用户级安装：删除以下文件和目录后注销重新登录：

```bash
rm -rf ~/.local/libexec/yunhan ~/.local/share/yunhan ~/.local/share/doc/yunhan
rm -f ~/.local/share/ibus/component/yunhan.xml \
  ~/.local/share/glib-2.0/schemas/org.yunhan.ibus.gschema.xml \
  ~/.local/share/applications/org.yunhan.Settings.desktop \
  ~/.local/share/icons/hicolor/scalable/apps/yunhan.svg \
  ~/.config/environment.d/90-yunhan-ibus.conf
find ~/.local/share/icons/hicolor -path '*/apps/yunhan.png' -delete 2>/dev/null || true
if [ -d ~/.local/share/glib-2.0/schemas ]; then
  glib-compile-schemas ~/.local/share/glib-2.0/schemas 2>/dev/null || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -f -t ~/.local/share/icons/hicolor 2>/dev/null || true
fi
```

## 从源码构建与测试

### 开发依赖（Ubuntu）

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  libibus-1.0-dev libglib2.0-dev libsqlite3-dev \
  libgtk-4-dev python3
```

GTK4 仅用于设置窗口 `yunhan-settings`；没有 GTK4 时仍可构建引擎，只是不生成设置程序。

### 构建与测试

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

### 构建完整词库

词库原始文件不提交仓库，由脚本按 `scripts/fetch_manifest.json` 下载并校验：

```bash
python3 scripts/fetch_dicts.py
python3 scripts/build_dict.py \
  --wubi86 data/raw/wubi86.txt \
  --pinyin data/raw/pinyin_simp.dict.yaml \
  --syllables data/syllables.txt \
  --out build/dict/yunhan.db
```

### 打包发布

```bash
scripts/make-release.sh
```

会在 `build/release/` 生成：

- `yunhan-<version>-linux-<arch>.tar.gz`：含预打包 `yunhan.db`、引擎、设置程序、component 模板、schema、图标、`scripts/install-user.sh`、`scripts/configure-app-ime.sh/.py`、文档、项目 `LICENSE`/`NOTICE` 与第三方许可；
- `yunhan_<version>_<arch>.deb`（系统安装到 `/usr/libexec/yunhan/`、`/usr/share/ibus/component/` 等，含 `/usr/share/yunhan/dict/yunhan.db` 与命令 `yunhan-configure-app-ime`）。

## 项目结构

```
src/            # C++ 引擎实现
  engine/       # 状态机、候选、Shift 检测
  dict/         # 五笔 86 / 拼音 / 用户词频
  ibus/         # IBus 引擎适配
  settings/     # GTK4 设置窗口
  config/       # GSettings 配置
tests/          # 单元测试、IBus 集成测试、词库测试
scripts/        # 词库下载/转换、应用兼容配置、安装与打包脚本
data/           # 组件模板、schema、图标、测试词库夹具与许可
docs/           # 架构、设计、测试与已知问题记录
```

## 许可

项目自身代码采用 **Apache License 2.0**（见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)）；随包分发的第三方词库数据许可见 `LICENSES/BSD-3-Clause.txt`（海峰五笔）与 `LICENSES/Apache-2.0.txt`（rime-pinyin-simp），来源登记见 `data/THIRD_PARTY.md`。图标矢量字形轮廓基于 Noto Sans CJK SC（SIL OFL 1.1，见 `LICENSES/OFL-1.1.txt`）。
