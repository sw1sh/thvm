"""Vampire's thf strategy option selects theory flattening."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class TheoryFlattening(unittest.TestCase):
    def decode(self, opts, alg="lrs"):
        st = vstrat.parse(f"{alg}+1010_1_{opts}")
        cfg, rows = vstrat.to_cfg(st, vstrat.load_options())
        return cfg, [status for k, _, status, _ in rows if k == "thf"]

    def test_roundtrip(self):
        for alg in ("dis", "ott", "lrs"):
            default, _ = self.decode("gve=force", alg)
            cfg, rows = self.decode("gve=force:thf=on", alg)
            self.assertEqual(cfg, dict(default, theory_flattening=1))
            self.assertEqual(rows, ["approx"])
            spec = vstrat.spec(cfg)
            self.assertIn("theory_flattening=1", spec.split(","))
            init = vstrat.cinit("check", cfg)
            self.assertIn(".theory_flattening = 1", init)
            self.assertEqual(init, vstrat.cinit("check", vstrat.from_spec(spec)))
            self.assertEqual(self.decode("gve=force:thf=on:thf=off", alg)[0], default)

    def test_scope_and_overrides(self):
        cfg, rows = self.decode("thf=on:thf=unknown")
        self.assertNotIn("theory_flattening", cfg)
        self.assertEqual(rows[-1], "unsup")
        for alg in ("fmb", "z3"):
            self.assertEqual(self.decode("thf=on", alg)[1], ["unsup"])
        for bad in (-1, 2):
            with self.assertRaises(ValueError):
                vstrat.from_spec(f"cfg:theory_flattening={bad}")
