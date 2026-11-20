#!/usr/bin/env python3
"""Negative proof fixtures for the fail-closed RB-22 gate checker."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("gates", Path(__file__).with_name("check-sound-studio-gates.py"))
gates = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gates)


class TestGates(unittest.TestCase):
    def setUp(self):
        self.sandbox = tempfile.TemporaryDirectory(prefix="rb22-gate-test-")
        self.addCleanup(self.sandbox.cleanup)
        self.root = Path(self.sandbox.name)
        self.candidate = {
            "revision": "1" * 40, "profiles": "2" * 64,
            "dependencies": "3" * 64, "toolchain": "4" * 64, "packages": "5" * 64,
        }
        file = self.root / "test-only.log"
        file.write_text("Synthetic fixture for the checker", encoding="utf-8")
        self.reports = {
            gate: {
                "schemaVersion": 1, "gate": gate, "candidate": self.candidate, "status": "PASS",
                "cases": {case: {"status": "PASS", "count": 1, "evidence": file.name} for case in cases},
                "evidence": {file.name: gates.sha256(file)},
            } for gate, cases in gates.REQUIRED.items()
        }
        for gate in self.reports:
            self.write(gate)

    def write(self, gate):
        (self.root / (gate + ".json")).write_text(json.dumps(self.reports[gate]), encoding="utf-8")

    def check(self, **kwargs):
        gates.check(self.root, *self.candidate.values(), **kwargs)

    def test_complete_technical_fixture_passes(self):
        self.check()

    def test_red_dsp_fails(self):
        self.reports["G1"]["cases"]["DSP-01"]["status"] = "FAIL"
        self.write("G1")
        with self.assertRaises(ValueError):
            self.check()

    def test_missing_goldsrc_fails(self):
        del self.reports["G4"]["cases"]["goldsrc-RUN-01"]
        self.write("G4")
        with self.assertRaises(ValueError):
            self.check()

    def test_incomplete_sdl2_fails(self):
        self.reports["G6"]["cases"]["linux-sdl2-sha256"]["count"] = 0
        self.write("G6")
        with self.assertRaises(ValueError):
            self.check()

    def test_stale_candidate_fails(self):
        self.candidate["revision"] = "0" * 40
        with self.assertRaises(ValueError):
            self.check()

    def test_evidence_tampering_fails(self):
        (self.root / "test-only.log").write_text("tampered", encoding="utf-8")
        with self.assertRaises(ValueError):
            self.check()

    def test_json_claim_without_owner_signature_fails(self):
        report = {"schemaVersion": 1, "gate": "G7", "candidate": self.candidate, "decision": "approved"}
        (self.root / "G7.json").write_text(json.dumps(report), encoding="utf-8")
        with self.assertRaises(OSError):
            self.check(owner_key=self.root / "owner.pub")


if __name__ == "__main__":
    unittest.main()
