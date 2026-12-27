# Shippori Mincho subsets

- Source: https://github.com/google/fonts/tree/d0b2d1307ad5d6b579d627a6e5abd25952484b96/ofl/shipporimincho
- Upstream version: 3.110 (https://github.com/fontdasu/ShipporiMincho)
- License: SIL OFL 1.1, no Reserved Font Name; `OFL.txt` is the unmodified upstream file.
- SHA-256 of the full fonts:
  - `ShipporiMincho-Regular.ttf`: `769b5269f0f9bc6534b352c0e6bd856a566e03ff788f107191c2d835863570b2`
  - `ShipporiMincho-SemiBold.ttf`: `bc7925544894a91466449adb73c6d943f50c3e53eb1c74d0673fe2dbafcd4d2d`

Subset command, run once per weight (`Regular`, `SemiBold`):

```bash
uv run --with fonttools==4.60.1 pyftsubset <upstream>/ShipporiMincho-<weight>.ttf \
  --unicodes="U+0020-007E,U+5076,U+5947,U+9006,U+9670,U+967D,U+9C57" \
  --layout-features='*' --name-IDs='*' \
  --output-file=Source/UI/Fonts/ShipporiMincho-<weight>.ttf
```

Glyphs: printable ASCII and 偶 奇 逆 陰 陽 鱗, plus the alternates the layout features reach.
The upstream font has no Δ (U+0394), so that character and anything else outside the subset uses the system fallback font.
