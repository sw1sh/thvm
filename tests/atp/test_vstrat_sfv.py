"""Decode the source-variable filter independently of superposition mode."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class SuperpositionFromVariables(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for k, _, status, _ in rows if k == "sfv"]

    def test_explicit_off(self):
        for algorithm in ("dis", "ott", "lrs"):
            for options in ("av=off:to=kbo", "sims=off:to=lpo", "fsd=on:slsq=on:br=off"):
                with self.subTest(algorithm=algorithm, options=options):
                    base, _ = self.decode(options, algorithm)
                    cfg, rows = self.decode("sfv=off:" + options, algorithm)
                    self.assertEqual(rows, ["ok"])
                    self.assertEqual(cfg, dict(base, sfv_off=1))
                    self.assertEqual(vstrat.env(cfg), {})
                    spec = vstrat.spec(cfg)
                    self.assertIn("sfv_off=1", spec.split(","))
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(".sfv_off = 1", init)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_ordinary_and_overrides(self):
        base, _ = self.decode("av=on")
        self.assertNotIn("sfv_off", base)
        self.assertNotIn("sfv_off", vstrat.spec(base))
        self.assertNotIn("sfv_off", vstrat.cinit("base", base))
        for value, expected in (("on", "same"), ("true", "same"), ("invalid", "unsup")):
            cfg, rows = self.decode(f"sfv=off:sfv={value}")
            self.assertEqual(rows, ["ok", expected])
            self.assertEqual(cfg, base)
        self.assertEqual(self.decode("sfv=on:sfv=false")[0], dict(base, sfv_off=1))

    def test_strategy_scope(self):
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("sfv=off", algorithm)
            self.assertEqual(rows, ["unsup"])
            self.assertNotIn("sfv_off", cfg)
        cfg, _ = self.decode("sfv=off:fmbss=7", "fmb")
        self.assertEqual(vstrat.spec(cfg), "fmb:ss=7")
        for options, status in (("sup=off", "noop"), ("alasca=on", "unsup"),
                                ("uwa=alasca_main", "unsup"), ("to=lakbo", "unsup")):
            for switches in (f"{options}:sfv=off", f"sfv=off:{options}"):
                cfg, rows = self.decode(switches)
                self.assertEqual(rows, [status])
                self.assertEqual(cfg, self.decode(options)[0])

    def test_manual_modes(self):
        for value in (0, 1):
            self.assertEqual(vstrat.from_spec(f"cfg:sfv_off={value}")["sfv_off"], value)
        for value in ("-1", "2", "256", "on"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:sfv_off=" + value)


if __name__ == "__main__":
    unittest.main()
