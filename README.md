<p align="center">
  <img src="docs/icon.png" width="96" alt="ZoneFull icon">
</p>

<h1 align="center">ZoneFull</h1>

<p align="center">
  <b>让全屏只铺满你划出的那一块。</b><br>
  <sub>Fullscreen that fills only the zone you picked.</sub>
</p>

<p align="center">
  <img alt="platform" src="https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D4">
  <img alt="size" src="https://img.shields.io/badge/binary-417%20KB-lightgrey">
  <img alt="license" src="https://img.shields.io/badge/license-MIT-green">
</p>

<p align="center">
  <a href="../../releases/latest"><b>下载最新版本</b></a> ·
  <a href="../../releases/latest/download/ZoneFull.exe">直接下载 ZoneFull.exe</a> ·
  Windows 10 / 11 64 位 · 单文件 417 KB · 免安装
</p>

<p align="center">
  <img src="docs/ui.png" width="620" alt="ZoneFull screenshot">
</p>

---

把显示器划成几个区域。当任何程序进入全屏时，画面只铺满你指定的那块区域，而不是整台显示器。

## 功能

- **6 种预设布局**：单区域 1×1、左右分屏 2×1、上下分屏 1×2、四宫格 2×2、三列 3×1、三行 1×3
- **自建布局库**：新建、命名、编辑、删除，所有显示器共用
- **不规则布局**：`Shift + 单击` 拆分区域，`Alt + 单击` 合并相邻区域
- **每台显示器独立选择布局**
- **区域提示**：按快捷键或拖动窗口时显示区域框
- **快捷键可自定义**
- **三套主题**（米白 / 白色 / 黑色）与**中英文界面**
- 单文件 417 KB，静态链接，免安装，无运行库依赖

## 快速开始

1. 双击 `ZoneFull.exe`。
2. 选择显示器和布局。
3. 把窗口拖进某个区域，然后按 `F11`（或让程序进入全屏），画面就只铺满那个区域。

## 快捷键

| 默认按键 | 作用 |
| --- | --- |
| `Ctrl+Alt+Z` | 显示 / 隐藏区域框 |
| `Ctrl+Alt+1` ~ `9` | 把前台窗口吸附到第 N 个区域 |
| `Ctrl+Alt+F` | 解除当前窗口的区域约束 |
| `Ctrl+Alt+E` | 启用 / 暂停 |

四个快捷键都可以在「键盘快捷键...」里修改。

## 注意

- 目标程序以管理员身份运行时，ZoneFull 也需以管理员身份运行（左下角有「以管理员身份重启」按钮）。
- 独占全屏模式无法约束，请使用无边框窗口 / 窗口化全屏。

## 从源码构建

需要 Visual Studio 2019/2022 的 C++ 生成工具与 Windows 10/11 SDK。

```bash
bash build.sh     # Git Bash
```

```bat
:: 或从 x64 Native Tools Command Prompt 运行
build.bat
```

## English

ZoneFull divides your monitor into zones. When a program goes fullscreen, it fills
only the zone you assigned instead of the whole display. It includes 6 preset layouts
and a custom layout library, irregular layouts, per-monitor configuration, three
themes, and a Chinese/English interface.

## License

[MIT](LICENSE) © 2026 Gaawu
