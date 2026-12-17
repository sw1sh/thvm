"""Decode the refutation-only equality proxy for untyped clausal lanes."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class EqualityProxy(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for key, _, status, _ in rows if key == "ep"]

    def test_proxy_modes(self):
        for algorithm in ("dis", "ott", "lrs"):
            base, _ = self.decode("av=off:erd=off", algorithm)
            self.assertNotIn("ep", base)
            for value, mode in (("R", 1), ("RS", 2), ("RST", 3), ("RSTC", 4)):
                with self.subTest(algorithm=algorithm, value=value):
                    cfg, rows = self.decode(f"av=off:ep={value}:erd=off", algorithm)
                    self.assertEqual(rows, ["ok"])
                    self.assertEqual(cfg, dict(base, ep=mode))
                    self.assertEqual(vstrat.env(cfg), {})
                    spec = vstrat.spec(cfg)
                    self.assertIn(f"ep={mode}", spec.split(","))
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(f".ep = {mode}", init)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_off_and_unsupported(self):
        base, _ = self.decode("av=off")
        cfg, rows = self.decode("av=off:ep=RST:ep=off")
        self.assertEqual(rows, ["ok", "same"])
        self.assertEqual(cfg, base)
        for value in ("rstc", "rs", "S", "on", "3", "invalid"):
            cfg, rows = self.decode(f"av=off:ep={value}")
            self.assertEqual(rows, ["unsup"])
            self.assertEqual(cfg, base)
        self.assertEqual(self.decode("ep=RST:ep=RSTC")[0]["ep"], 4)

    def test_nonclausal(self):
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("ep=RS", algorithm)
            self.assertEqual(rows, ["unsup"])
            self.assertNotIn("ep", cfg)
        cfg, rows = self.decode("ep=R:fmbss=17", "fmb")
        self.assertEqual(rows, ["unsup"])
        self.assertEqual(vstrat.spec(cfg), "fmb:ss=17")

    def test_manual_modes(self):
        self.assertEqual(vstrat.from_spec("cfg:ep=0")["ep"], 0)
        for value in ("-1", "5", "256", "RST"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:ep=" + value)


if __name__ == "__main__":
    unittest.main()
