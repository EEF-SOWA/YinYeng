#!/usr/bin/env python3
"""Switch artefacts after a tier change: continuity, level swell and the alias
burst the settled measurement cannot see."""

from __future__ import annotations

import json
import math
import pathlib
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import measure_alias_floor as m  # noqa: E402

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "/tmp/yinyeng-mono-transition-out")
SWITCH = 32_768
WINDOW_SECONDS = 0.1


def main() -> None:
    out: dict[str, object] = {}
    for path in sorted(ROOT.glob("transition-*.raw")):
        _, rate_text, tone_text, from_quality, to_quality = path.stem.split("-")
        rate = int(rate_text)
        tone = float(tone_text)
        x = np.fromfile(path, dtype="<f4").astype(np.float64)
        step = abs(x[SWITCH] - x[SWITCH - 1])
        local = float(np.max(np.abs(np.diff(x[SWITCH - 480 : SWITCH + 480]))))
        block = max(8, rate // 1000)
        rms = np.array(
            [
                math.sqrt(float(np.mean(x[i : i + block] ** 2)))
                for i in range(SWITCH - 10 * block, min(SWITCH + 30 * block, x.size), block)
            ]
        )
        swell = 20.0 * math.log10(float(np.max(rms)) / float(np.mean(rms[:8])))
        start = SWITCH + int(rate * 0.021)
        size = int(rate * WINDOW_SECONDS)
        burst = []
        for k in range((x.size - start) // size):
            segment = x[start + k * size : start + (k + 1) * size]
            fundamental = m.tone_magnitude(segment, rate, tone)
            _, audible, _ = m.residual_db(segment, rate, tone)
            h128 = 20.0 * math.log10(
                max(math.sqrt(m.alias_energy(segment, rate, tone, range(2, 129))) / max(fundamental, 1e-12), 1e-12)
            )
            burst.append(round(min(audible, h128), 2))
        out[path.stem] = {
            "sample_rate": rate,
            "tone_hz": tone,
            "from": int(from_quality.lstrip("q")),
            "to": int(to_quality.lstrip("q")),
            "step_ratio": round(step / max(local, 1e-12), 3),
            "rms_swell_db": round(swell, 2),
            "peak_after": round(float(np.max(np.abs(x[SWITCH:]))), 4),
            "burst_dbc": burst,
        }
        entry = out[path.stem]
        print(
            f"{path.stem:30s} step={entry['step_ratio']:.3f} swell={swell:5.2f} "
            f"peak={entry['peak_after']:.3f} burst={burst}",
            flush=True,
        )
    pathlib.Path("/tmp/transition-analysis3.json").write_text(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
