# 云汉五笔（yunhan）

面向 Linux 桌面的轻量五笔/拼音输入法，基于 **IBus + C++** 实现。

详细架构设计见 [docs/architecture.md](docs/architecture.md)。

## 目标

- **五笔 86 字形**，词库可更新
- **五笔拼音混输**：五笔优先，不会拆字时自动回退拼音
- **拼音候选附带五笔编码**：输入拼音时在候选字旁显示对应的五笔拆法，帮助记忆字形
- **可靠的 Shift 中英文切换**：在窗口焦点切换、锁屏解锁后仍保持正确状态
- 复用 IBus 生态（GTK/Qt/Wayland/XWayland 兼容），不重复实现输入法框架

## 当前阶段

已完成 M3：M0–M2 能力 + 用户词频、属性菜单、配置即时生效；M4 安装与发布打包待实现。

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
sudo apt install build-essential cmake pkg-config \
  libibus-1.0-dev libglib2.0-dev libsqlite3-dev
```

## 许可

待定。
