# SONFORM Resona

**中文** · [English](README.en.md)

SONFORM Resona 是 WTdusk 开发的水晶颂钵物理建模音源。它实时合成钵体的共振，既能演奏清晰的敲击音，也能用持续摩擦奏法让共鸣慢慢浮现。

**Windows x64 · VST3 与独立版 · v0.1.0**

[下载 0.1.0 安装包](https://github.com/WTdusk/sonform-resona/releases/tag/v0.1.0)

## 实机演示

![SONFORM Resona 0.1.0 主界面，左侧为激励设置，中央为可演奏的钵体，右侧为音色与效果，底部为 MIDI 键盘](docs/images/resona-interface.png)

<details>
<summary>效果器面板与独立版截图</summary>

![SONFORM Resona 六段效果器面板](docs/images/resona-effects.png)

![SONFORM Resona 独立版，顶部集成音频与 MIDI 设置](docs/images/resona-standalone-header.png)

</details>

## 安装

1. 从发布页下载 Windows x64 安装程序，选择 VST3、独立版或两者。两种组件的安装目录可分别设置。
2. **VST3** 安装到 DAW 扫描的目录。安装后重新扫描插件，在乐器轨道加载 **SONFORM Resona**。
3. **独立版**可从 Windows 开始菜单启动，在顶栏打开音频与 MIDI 设置。点击界面中央的钵体即可试听 C4。

安装程序随附源码和许可证，未做 Authenticode 数字签名。发布页提供 SHA-256 校验文件。

## 演奏与声音

- **Strike（敲击）**随 MIDI 力度激发钵体，松键后自然衰减。**Rub（摩擦）**随持续按键逐渐建立共振，支持 MIDI CC64 延音踏板。
- 用 **C0**（MIDI 12）切换 Strike，用 **C♯0**（MIDI 13）切换 Rub。屏幕键盘和外部 MIDI 均可触发这两个切换键。
- **Standard A440** 将主模态对齐到标准 MIDI 音高，**Bowl Tuning** 保留各钵自身的音高偏移。**Excitation Brightness**、**Decay**、**Damping** 和 **Stereo Width** 分别控制激励亮度、衰减、阻尼与立体声宽度。
- 点击 **FX** 可打开 Gain EQ、Cut / Shelf、Compress、Granular、Delay 和 Reverb。效果器默认旁路，**INIT FX** 恢复效果器默认值并清除尾音。

## 从源码构建

在 Windows 上安装 CMake 3.22 或更新版本，以及 Visual Studio 的「使用 C++ 的桌面开发」工作负载。构建使用仓库内的 JUCE 和模态参数，无需下载样本库。请在仓库根目录执行：

```powershell
cmake -S "Projects/Crystal Bowl Modeling" -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

VST3 和独立版位于 `build/CrystalBowl_artefacts/Release`。更多实现细节见[模型说明](docs/modeling.md)。

## 许可

项目源码采用 [GNU AGPL-3.0-only](LICENSE.md)。JUCE 9.0.2 通过[其 AGPLv3 选项](JUCE-9.0.2/LICENSE.md)使用，随附依赖保留各自的许可声明。
