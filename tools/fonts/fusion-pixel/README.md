# Fusion Pixel 12 px

InkSlip uses the unmodified Simplified Chinese monospaced TTF from
[Fusion Pixel Font 2026.11.10](https://github.com/TakWolf/fusion-pixel-font/releases/tag/2026.11.10).
The [release archive](https://github.com/TakWolf/fusion-pixel-font/releases/download/2026.11.10/fusion-pixel-font-12px-monospaced-ttf-v2026.11.10.zip)
includes the [font license](OFL.txt) and [third-party notices](LICENSES/).

The UI and reader share one embedded 12 px font. The default build includes
26,753 glyphs, including all mapped Han characters, printable ASCII and common
symbols. It omits precomposed Hangul syllables and glyphs unsuitable for the
6 px or 12 px cells. Most full-width glyphs have a blank top row and right
column, so the generator packs their remaining 11 x 11 pixels without loss.
Set `INKSLIP_FULL_FONT=0` to limit coverage to UI strings and printable ASCII.
Additional reading fonts can be installed as external `.rfnt` files.
