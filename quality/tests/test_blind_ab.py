from __future__ import annotations

import csv
import json
from pathlib import Path
import struct
import tempfile
import unittest
import wave

from reaper_blind import (BlindTrial, make_blind_session, parse_votes,
                          score_preferences, score_session)


def decoded(wins=8, losses=1, confidence=3):
    return [
        {"trial": f"t{i+1:02d}", "choice": "candidate" if i < wins else (
            "baseline" if i < wins + losses else "tie"),
         "confidence": confidence, "note": ""}
        for i in range(12)
    ]


class BlindSessionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.wav = self.root / "secret-baseline.wav"
        with wave.open(str(self.wav), "wb") as audio:
            audio.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
            audio.writeframes(struct.pack("<hh", 1200, -1200) * 64)
        self.trials = [BlindTrial(source, setting, self.wav, self.wav, 0, 0)
                       for source in ("guitar", "vocal", "drum", "mix")
                       for setting in ("yin", "yang", "balanced")]

    def build(self, **kwargs):
        return make_blind_session(self.trials, self.root / "run", seed=7, **kwargs)

    def votes(self, session, complete=True):
        key = json.loads(session.private_key.read_text())
        with (session.root / "votes.tsv").open("w", newline="") as handle:
            writer = csv.writer(handle, delimiter="\t", lineterminator="\n")
            writer.writerow(("trial", "choice", "confidence", "note"))
            rows = key["trials"] if complete else key["trials"][:8]
            for row in rows:
                writer.writerow((row["trial"], row["candidate_slot"], 3, "clear"))
        return key

    def test_public_pack_has_no_mapping_seed_source_names_or_original_paths(self):
        session = self.build()
        public = session.public_json.read_text() + (session.root / "trials.tsv").read_text()
        for secret in ("candidate", "baseline", "seed", str(self.wav), "guitar", "yin"):
            self.assertNotIn(secret, public)
        key = json.loads(session.private_key.read_text())
        self.assertEqual(6, sum(r["candidate_slot"] == "A" for r in key["trials"]))
        self.assertEqual(12, len(session.trial_ids))
        self.assertEqual(24, len(list((session.root / "audio").glob("*.wav"))))
        self.assertTrue((session.root / "listen.lua").is_file())

    def test_seed_reproduces_private_mapping_only(self):
        a = self.build()
        b = make_blind_session(self.trials, self.root / "other", seed=7)
        self.assertEqual(json.loads(a.private_key.read_text())["trials"],
                         json.loads(b.private_key.read_text())["trials"])

    def test_existing_run_is_never_overwritten(self):
        session = self.build()
        original = session.private_key.read_bytes()
        with self.assertRaises(FileExistsError):
            self.build()
        self.assertEqual(original, session.private_key.read_bytes())

    def test_confirmation_requires_four_unique_sources_times_three_settings(self):
        with self.assertRaises(ValueError):
            make_blind_session(self.trials[:8], self.root / "run")
        self.trials[1] = self.trials[0]
        with self.assertRaisesRegex(ValueError, "duplicate"):
            self.build()

    def test_rejects_mismatch_nonfinite_levels_and_different_lengths_before_writing(self):
        from dataclasses import replace
        for value in (float("nan"), float("inf"), 0.051):
            with self.subTest(value=value):
                trials = [replace(self.trials[0], rms_delta_db=value)] + self.trials[1:]
                with self.assertRaisesRegex(ValueError, "level mismatch"):
                    make_blind_session(trials, self.root / "run")
                self.assertFalse((self.root / "run").exists())
        other = self.root / "other.wav"
        with wave.open(str(other), "wb") as audio:
            audio.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
            audio.writeframes(b"\0" * 4)
        self.trials[0] = replace(self.trials[0], candidate=other)
        with self.assertRaisesRegex(ValueError, "frame count"):
            self.build()

    def test_requires_all_votes_and_close_before_reveal(self):
        session = self.build(objective_passed=True)
        self.votes(session, complete=False)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            score_session(session.root)
        self.assertFalse((session.root / "private/vote-lock.json").exists())
        self.votes(session)
        with self.assertRaisesRegex(ValueError, "closed"):
            score_session(session.root)
        (session.root / "closed").write_text("complete\n")
        self.assertTrue(score_session(session.root).accepted)
        self.assertTrue(score_session(session.root).accepted)
        path = session.root / "votes.tsv"
        path.write_text(path.read_text().replace("clear", "edited", 1))
        with self.assertRaisesRegex(ValueError, "changed after reveal"):
            score_session(session.root)

    def test_default_objective_gate_fails_closed(self):
        session = self.build()
        self.votes(session)
        (session.root / "closed").write_text("complete\n")
        self.assertFalse(score_session(session.root).accepted)

    def test_modified_audio_rejected(self):
        session = self.build(objective_passed=True)
        self.votes(session)
        (session.root / "closed").write_text("complete\n")
        (session.root / "audio/t01-A.wav").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "audio changed"):
            score_session(session.root)

    def test_disposable_cannot_qualify(self):
        session = self.build(purpose="disposable", objective_passed=True)
        self.votes(session)
        (session.root / "closed").write_text("complete\n")
        with self.assertRaisesRegex(ValueError, "disposable"):
            score_session(session.root)

    def test_parser_rejects_duplicates_unknown_missing_and_bad_confidence(self):
        session = self.build()
        self.votes(session)
        path = session.root / "votes.tsv"
        original = path.read_text()
        for bad in (
            original + original.splitlines(True)[1],
            original.replace("t01", "t99"),
            original.replace("\t3\t", "\t0\t"),
            original.replace("\t3\t", "\t3.0\t"),
            original.replace("\t3\tclear", "\t3"),
            original.replace("\t3\tclear", "\t3\tclear\textra"),
            original.replace("\tA\t", "\tmaybe\t").replace("\tB\t", "\tmaybe\t"),
        ):
            with self.subTest(bad=bad[:80]):
                path.write_text(bad)
                with self.assertRaises(ValueError):
                    parse_votes(path, expected_trials=set(session.trial_ids))


class ScorePreferencesTests(unittest.TestCase):
    def test_fixed_acceptance_contract(self):
        self.assertTrue(score_preferences(decoded(8, 1), objective_passed=True).accepted)
        self.assertFalse(score_preferences(decoded(8, 2), objective_passed=True).accepted)
        self.assertTrue(score_preferences(decoded(8, 4, 2), objective_passed=True).accepted)
        self.assertFalse(score_preferences(decoded(7, 0), objective_passed=True).accepted)
        self.assertFalse(score_preferences(decoded(12, 0)).accepted)
        self.assertFalse(score_preferences(decoded(0, 0), objective_passed=True).accepted)

    def test_partial_cannot_pass(self):
        with self.assertRaisesRegex(ValueError, "exactly 12"):
            score_preferences(decoded()[:8], objective_passed=True)

    def test_duplicate_cannot_pass(self):
        votes = decoded()
        votes[-1] = votes[0]
        with self.assertRaisesRegex(ValueError, "duplicate"):
            score_preferences(votes, objective_passed=True)


if __name__ == "__main__":
    unittest.main()
