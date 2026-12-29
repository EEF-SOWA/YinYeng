# Bundled fonts

## Barlow (UI text)

- Source: https://github.com/google/fonts/tree/main/ofl/barlow (downloaded 2026-12-29)
- Upstream: https://github.com/jpt/barlow
- License: SIL OFL 1.1, no Reserved Font Name; `Barlow-OFL.txt` is the unmodified upstream file.
- Files: `Barlow-Medium.ttf`, `Barlow-SemiBold.ttf` (full upstream files).
- SHA-256:
  - `Barlow-Medium.ttf`: `f8906f762cb73dca441da034bc363b2d8e2e68bc10d5c05e58717646c20cc4b4`
  - `Barlow-SemiBold.ttf`: `86577cb32f8abe3673db53ca0f4221e6856751a4f6730c867e00f720f8bb1fc5`

## Shippori Mincho (wordmark only)

- Source: https://github.com/google/fonts/tree/d0b2d1307ad5d6b579d627a6e5abd25952484b96/ofl/shipporimincho
- Upstream version: 3.110 (https://github.com/fontdasu/ShipporiMincho)
- License: SIL OFL 1.1, no Reserved Font Name; `OFL.txt` is the unmodified upstream file.
- SHA-256:
  - Full upstream `ShipporiMincho-SemiBold.ttf`: `bc7925544894a91466449adb73c6d943f50c3e53eb1c74d0673fe2dbafcd4d2d`
  - Committed subset `ShipporiMincho-SemiBold.ttf`: `dfd3fbbf17149b5a59a6f1fac8b453e768316c5c6e2009654e53fe3bba3b2c16`

Subset command, run once:

```bash
uv run --with fonttools==4.60.1 pyftsubset <upstream>/ShipporiMincho-SemiBold.ttf \
  --unicodes="U+0020-007E,U+5076,U+5947,U+9006,U+9670,U+967D,U+9C57" \
  --layout-features='*' --name-IDs='*' \
  --output-file=Source/UI/Fonts/ShipporiMincho-SemiBold.ttf
```

Glyphs: printable ASCII and 偶 奇 逆 陰 陽 鱗, plus the alternates the layout features reach.
