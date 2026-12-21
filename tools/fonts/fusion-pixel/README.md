# Fusion Pixel 12 px

InkSlip 使用未经修改的简体中文等宽 TTF，来自 [Fusion Pixel Font 2026.11.10](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10)（[发布包](https://github.com/TakWolf/fusion-pixel-font/releases/download/2026.11.10/fusion-pixel-font-12px-monospaced-ttf-v2026.11.10.zip)）。字体许可见 [OFL.txt](OFL.txt)，第三方声明见 [LICENSES/](LICENSES/)。

界面与正文共用这一套内嵌 12 px 字库。默认构建包含 26,753 个字形：全部已映射的汉字、可打印 ASCII 与常用符号；不含预组合韩文音节，以及不适合 6 px / 12 px 点阵的字形。多数全角字形的顶行与右列为空，生成器把剩余的 11 x 11 像素无损打包。

设置环境变量 `INKSLIP_FULL_FONT=0` 可只保留界面文案与可打印 ASCII。需要其他阅读字体时，用 `tools/gen_rfnt.py` 生成外部 `.rfnt` 文件。
