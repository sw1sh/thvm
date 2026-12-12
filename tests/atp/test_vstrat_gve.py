"""Round-trip explicit Gaussian variable elimination modes."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class GaussianElimination(unittest.TestCase):
    def decode(self, opts, alg="lrs"):
        st = vstrat.parse(f"{alg}+1010_1_{opts}")
        cfg, rows = vstrat.to_cfg(st, vstrat.load_options())
        return cfg, [status for k, _, status, _ in rows if k == "gve"]

    def test_roundtrip(self):
        for alg in ("dis", "ott", "lrs"):
            default, _ = self.decode("ev=force", alg)
            self.assertNotIn("gve", default)
            for value, code in (("force", 1), ("cautious", 2), ("off", 3)):
                cfg, rows = self.decode(f"gve={value}:ev=force", alg)
                self.assertEqual(cfg, dict(default, gve=code))
                self.assertEqual(rows, ["ok" if value == "off" else "approx"])
                spec = vstrat.spec(cfg)
                self.assertIn(f"gve={code}", spec.split(","))
                init = vstrat.cinit("check", cfg)
                self.assertIn(f".gve = {code}", init)
                self.assertEqual(init, vstrat.cinit("check", vstrat.from_spec(spec)))

    def test_scope_and_overrides(self):
        self.assertEqual(self.decode("gve=cautious:gve=off")[0]["gve"], 3)
        cfg, rows = self.decode("gve=force:gve=unknown")
        self.assertNotIn("gve", cfg)
        self.assertEqual(rows[-1], "unsup")
        for alg in ("fmb", "z3"):
            self.assertEqual(self.decode("gve=force", alg)[1], ["unsup"])
        for bad in (-1, 4):
            with self.assertRaises(ValueError):
                vstrat.from_spec(f"cfg:gve={bad}")


if __name__ == "__main__":
    unittest.main()
