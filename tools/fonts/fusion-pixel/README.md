# Fusion Pixel 12 px 与 RFNT 字库

[项目首页](../../../README.md) | [设备使用](../../../docs/user-guide.md) | [部署与恢复](../../../docs/deployment.md)

InkSlip 使用未经修改的简体中文等宽 TTF，来自 [Fusion Pixel Font 2026.11.10](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10)（[发布包](https://github.com/TakWolf/fusion-pixel-font/releases/download/2026.11.10/fusion-pixel-font-12px-monospaced-ttf-v2026.11.10.zip)）。字体许可见 [OFL.txt](OFL.txt)，第三方声明见 [LICENSES/](LICENSES/)。

## 三种生成结果

| 输出 | 字符来源与用途 |
| --- | --- |
| Emergency Font | 可打印 ASCII 和 [界面文案](../../../locales/)，编入固件。没有卡或系统字库时仍可使用菜单和恢复提示 |
| External Font，`standard` | 生成器默认选项，覆盖 GB2312、[补充字符](../../full_font_extra.txt)和界面字符中的可用字形。适合空间紧张的设备 |
| External Font，`full` | 从源字体的映射中选取可用字形，排除预组合韩文音节和控制字符等。标准 LittleFS 安装镜像使用此选项 |

在仓库根目录用安装了 Pillow 的 Python 运行。以下输出路径彼此独立。外置资源采用 [RFNT v1](../../../firmware/lib/gfx/font_format.h)，无需把 TTF 复制到设备。

```sh
python tools/gen_builtin_fonts.py --force
python tools/gen_builtin_fonts.py --rfnt-only --rfnt-charset standard --rfnt-out tools/fonts/standard12.rfnt
python tools/gen_builtin_fonts.py --rfnt-only --rfnt-charset full --rfnt-out tools/fonts/fusion12.rfnt
```

[生成器](../../gen_builtin_fonts.py)会报告字形数、跳过数和体积。以本版资源为例，应急字库 433 个字形，生成器估算 8,528 B。标准外置文件 8,834 个字形、295,237 B，完整外置文件 26,753 个字形、890,347 B。文案或字体变化后以重新生成的结果为准。通常构建会按需更新应急字库，`python tools/device.py images` 会独立生成完整资源。

## 选择和恢复

1. 复制 `.rfnt` 到卡根目录的 `fonts/` 或通过[传书接口](../../../docs/api.md)放到内部 `/fonts/`。
2. 在文件浏览里选择字库，可分别设为“阅读字库”或“界面字库”；设置页的“阅读字库 / 界面字库”也可分别选择。阅读器依次尝试 `activeFontPath`、`/usr/fonts/fusion12.rfnt`，两者都无法打开时使用 Emergency Font，部分正文可能缺字。界面依次尝试 `activeUiFontPath`、`/usr/fonts/fusion12.rfnt`，两者都无法打开、缺字或读取失败时回退 Emergency Font，保证菜单和恢复提示可读。
3. 若希望脱离卡使用默认完整字库，可用资源镜像安装，或按[字库安装接口](../../../docs/api.md#文件书籍与字库)从现有文件恢复。写入整个文件系统会替换内部书籍和进度，务必先备份。
4. 同路径替换字库后若分页异常，可在设置中清理分页缓存，再打开书籍。当前字体标识取自路径。

## 自定义字库

[gen_rfnt.py](../../gen_rfnt.py) 支持 TTF、OTF、TTC，可用 `--index` 选字面、`--sizes` 导出多个字号、`--preview` 输出预览。下面用仓库现有输入生成一个子集样例，实际使用时把 `--from-text` 后的路径换成自己的 UTF-8 文本。

```sh
python tools/gen_rfnt.py --font tools/fonts/fusion-pixel/fusion-pixel-12px-monospaced-zh_hans.ttf --size 12 --from-text tools/full_font_extra.txt --out tools/fonts/custom12.rfnt
```

子集只适合包含相应字符的文本。更换源字体时，请一并核对源文件的许可与分发要求。
