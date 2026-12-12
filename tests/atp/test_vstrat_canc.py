"""Round-trip explicit arithmetic cancellation modes."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class Cancellation(unittest.TestCase):
    def decode(self, opts, alg="lrs"):
        st = vstrat.parse(f"{alg}+1010_1_{opts}")
        cfg, rows = vstrat.to_cfg(st, vstrat.load_options())
        return cfg, [status for k, _, status, _ in rows if k == "canc"]

    def test_roundtrip(self):
        for alg in ("dis", "ott", "lrs"):
            default, _ = self.decode("ev=force", alg)
            self.assertNotIn("canc", default)
            self.assertEqual(self.decode("ev=force:canc=off", alg), (default, ["same"]))
            for value, code in (("force", 1), ("cautious", 2)):
                cfg, rows = self.decode(f"canc={value}:ev=force", alg)
                self.assertEqual(cfg, dict(default, canc=code))
                self.assertEqual(rows, ["approx"])
                spec = vstrat.spec(cfg)
                self.assertIn(f"canc={code}", spec.split(","))
                init = vstrat.cinit("check", cfg)
                self.assertIn(f".canc = {code}", init)
                self.assertEqual(init, vstrat.cinit("check", vstrat.from_spec(spec)))

    def test_scope_and_overrides(self):
        self.assertNotIn("canc", self.decode("canc=cautious:canc=off")[0])
        for opt, alg in (("canc=force:canc=unknown", "dis"), ("canc=force", "fmb"),
                         ("canc=force", "z3"), ("to=qkbo:canc=cautious", "ott"),
                         ("canc=force:alasca=on", "lrs")):
            cfg, rows = self.decode(opt, alg)
            self.assertEqual(rows[-1], "unsup")
            self.assertNotIn("canc", cfg)
        for bad in (-1, 3):
            with self.assertRaises(ValueError):
                vstrat.from_spec(f"cfg:canc={bad}")


if __name__ == "__main__":
    unittest.main()
