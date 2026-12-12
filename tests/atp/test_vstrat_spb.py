"""Decode precedence boosts for input and preprocessing symbols."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class SymbolPrecedenceBoost(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [(status, note) for k, _, status, note in rows if k == "spb"]

    def test_preprocessing_boosts(self):
        for algorithm, options in (("lrs", "tgt=full:kws=precedence"),
                                   ("ott", "av=off:sp=frequency"),
                                   ("dis", "to=lpo:sp=weighted_frequency:newcnf=on:nm=32")):
            base, _ = self.decode(options, algorithm)
            for value, code in (("non_intro", 4), ("intro", 5)):
                with self.subTest(algorithm=algorithm, value=value):
                    cfg, rows = self.decode(f"spb={value}:" + options, algorithm)
                    self.assertEqual(cfg, dict(base, spb=code))
                    self.assertEqual(rows[0][0], "approx")
                    self.assertIn("provenance", rows[0][1])
                    self.assertEqual(vstrat.env(cfg), {})
                    spec = vstrat.spec(cfg)
                    self.assertIn(f"spb={code}", spec.split(","))
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(f".spb = FOF_SPB_{value.upper()}", init)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_existing_modes(self):
        base, _ = self.decode("av=on")
        self.assertEqual(base["spb"], 0)
        for code, name in enumerate(("none", "goal", "units", "goal_then_units")):
            cfg, rows = self.decode(f"spb=intro:spb={name}")
            self.assertEqual(rows[-1][0], "ok")
            self.assertEqual(cfg, dict(base, spb=code))
            init = vstrat.cinit("check", cfg)
            if code:
                self.assertIn(f".spb = FOF_SPB_{name.upper()}", init)
            else:
                self.assertNotIn(".spb =", init)
        for value in ("non-intro", "introduced", "INTRO", "5"):
            cfg, rows = self.decode("spb=" + value)
            self.assertEqual(rows[0][0], "unsup")
            self.assertEqual(cfg, base)

    def test_scope(self):
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("spb=intro", algorithm)
            self.assertEqual(rows[0][0], "unsup")
            self.assertEqual(cfg["spb"], 0)
        for option, status in (("to=lakbo", "unsup"), ("alasca=on", "unsup"),
                               ("sp=occurrence", "noop"), ("sp=scramble", "noop")):
            for options in (f"{option}:spb=non_intro", f"spb=intro:{option}"):
                cfg, rows = self.decode(options)
                self.assertEqual(cfg, self.decode(option)[0])
                self.assertEqual(rows[0][0], status)

    def test_manual_modes(self):
        for value in range(6):
            self.assertEqual(vstrat.from_spec(f"cfg:spb={value}")["spb"], value)
        for value in (-1, 6, 256):
            with self.assertRaises(ValueError):
                vstrat.from_spec(f"cfg:spb={value}")
            with self.assertRaises(ValueError):
                vstrat.cinit("invalid", dict(vstrat.BASE, spb=value))


if __name__ == "__main__":
    unittest.main()
