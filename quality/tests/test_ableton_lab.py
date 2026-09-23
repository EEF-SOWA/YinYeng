from __future__ import annotations

import json
from pathlib import Path
import struct
import tempfile
import unittest
import wave

import ableton_lab


class AbletonLabTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source_dir = self.root / "source"
        self.source_dir.mkdir()
        self.wav = self.source_dir / "stem.wav"
        with wave.open(str(self.wav), "wb") as audio:
            audio.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
            audio.writeframes(struct.pack("<hh", 1200, -1200) * 64)
        self.spec = self.source_dir / "spec.json"
        trials = [
            {
                "source": source,
                "setting": setting,
                "baseline": self.wav.name,
                "candidate": self.wav.name,
                "rms_delta_db": 0,
                "loudness_delta_lu": 0,
            }
            for source in ("guitar", "vocal", "drum", "mix")
            for setting in ("yin", "yang", "balanced")
        ]
        self.spec.write_text(json.dumps({"trials": trials}), encoding="utf-8")

    def test_build_pack_reuses_contract_without_reaper_controller(self):
        out_root = self.root / "ableton" / "out"
        original_out = ableton_lab.ABLETON_OUT
        ableton_lab.ABLETON_OUT = out_root
        self.addCleanup(setattr, ableton_lab, "ABLETON_OUT", original_out)

        session = ableton_lab.build_pack(self.spec, out_root / "run-001")

        self.assertTrue((session.root / "session.json").is_file())
        self.assertTrue((session.root / "private/key.json").is_file())
        self.assertEqual(24, len(list((session.root / "audio").glob("*.wav"))))
        self.assertFalse((session.root / "listen.lua").exists())

    def test_destination_must_be_inside_ableton_output(self):
        original_out = ableton_lab.ABLETON_OUT
        ableton_lab.ABLETON_OUT = self.root / "ableton" / "out"
        self.addCleanup(setattr, ableton_lab, "ABLETON_OUT", original_out)

        with self.assertRaisesRegex(ValueError, "inside"):
            ableton_lab.build_pack(self.spec, self.root / "outside")

    def test_existing_destination_is_not_overwritten(self):
        out_root = self.root / "ableton" / "out"
        original_out = ableton_lab.ABLETON_OUT
        ableton_lab.ABLETON_OUT = out_root
        self.addCleanup(setattr, ableton_lab, "ABLETON_OUT", original_out)
        destination = out_root / "run-001"
        ableton_lab.build_pack(self.spec, destination)

        with self.assertRaises(FileExistsError):
            ableton_lab.build_pack(self.spec, destination)


if __name__ == "__main__":
    unittest.main()
