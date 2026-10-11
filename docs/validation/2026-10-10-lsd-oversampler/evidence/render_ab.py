"""Render level-matched A/B files: Kaiser (181bc9b) vs LSD (v0.1.5) oversampler."""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent / "ab"
ROOT.mkdir(exist_ok=True)
RENDERERS = {
    "lsd": "/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng/build/YinYengQualityRender",
    "kaiser": "/tmp/yy-kaiser/YinYengQualityRender",
}
COMMON = ["--block-pattern", "64,127,256", "--input-db", "0", "--mix", "1",
          "--output-db", "0", "--auto-gain", "false", "--bypass", "false"]

def render(name, bin_path, fixture, quality, freq=0.0, dur=144000, amp=0.8, sr=48000,
           yin="0.7", yang="0.5"):
    out = ROOT / f"{name}-{fixture}-q{quality}.wav"
    cmd = [bin_path, "--output", str(out), "--fixture", fixture,
           "--sample-rate", str(sr), "--duration-samples", str(dur),
           "--frequency-hz", str(freq), "--frequency2-hz", "0",
           "--amplitude", str(amp), "--yin", yin, "--yang", yang,
           "--quality", str(quality)] + COMMON
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        print(f"FAIL {out.name}: {r.stderr.strip() or r.stdout.strip()}", file=sys.stderr)
        return False
    print(out.name)
    return True

ok = True
for name, bin_path in RENDERERS.items():
    for fixture in ("vocal", "kick", "drumbus"):
        for q in (0, 2):
            ok &= render(name, bin_path, fixture, q)
    ok &= render(name, bin_path, "sine", 2, freq=19000.0, dur=48000, amp=0.5,
                 yin="0.5", yang="0.5")
sys.exit(0 if ok else 1)
