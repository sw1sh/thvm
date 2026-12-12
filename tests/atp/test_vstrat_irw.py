"""Decode ordered inner rewriting independently of other simplifiers."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class InnerRewriting(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, {k: (status, note) for k, _, status, note in rows}

    def test_explicit_on(self):
        for algorithm, options in (("lrs", "plsq=on:fd=preordered:updr=off:lwlo=on:lrd=on"),
                                   ("lrs", "acc=on:br=off:newcnf=on:s2a=on:nm=6:ins=10"),
                                   ("lrs", "tgt=full:fde=none:cond=on:doe=on:av=off"),
                                   ("dis", "to=lpo:bs=unit_only:bsr=on:slsq=on:av=off"),
                                   ("ott", "gs=on:fsd=on:fd=off:bd=off:to=kbo")):
            with self.subTest(algorithm=algorithm, options=options):
                base, before = self.decode(options, algorithm)
                cfg, rows = self.decode("irw=on:" + options, algorithm)
                self.assertEqual(cfg, dict(base, irw=1))
                status, note = rows.pop("irw")
                self.assertEqual(rows, before)
                self.assertEqual(status, "approx")
                for scope in ("untyped", "KBO/LPO", "forward"):
                    self.assertIn(scope, note)
                self.assertEqual(vstrat.env(cfg), {})
                spec = vstrat.spec(cfg)
                self.assertIn("irw=1", spec.split(","))
                init = vstrat.cinit("check", cfg)
                self.assertIn(".irw = 1", init)
                self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_default_and_overrides(self):
        base, _ = self.decode("av=on")
        self.assertNotIn("irw", base)
        self.assertNotIn("irw=", vstrat.spec(base))
        self.assertNotIn(".irw =", vstrat.cinit("base", base))
        for value, expected in (("off", "same"), ("false", "same"), ("invalid", "unsup")):
            cfg, rows = self.decode("irw=on:irw=" + value)
            self.assertEqual(rows["irw"][0], expected)
            self.assertEqual(cfg, base)
        self.assertEqual(self.decode("irw=off:irw=true")[0], dict(base, irw=1))

    def test_strategy_scope(self):
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("irw=on", algorithm)
            self.assertEqual(rows["irw"][0], "unsup")
            self.assertNotIn("irw", cfg)
        for option in ("alasca=on", "uwa=alasca_main", "to=qkbo", "to=lakbo", "to=incomp"):
            for switches in (f"{option}:irw=on", f"irw=true:{option}"):
                cfg, rows = self.decode(switches)
                self.assertEqual(rows["irw"][0], "unsup")
                self.assertEqual(cfg, self.decode(option)[0])

    def test_manual_modes(self):
        for value in (0, 1):
            self.assertEqual(vstrat.from_spec(f"cfg:irw={value}")["irw"], value)
        for value in ("-1", "2", "256", "on"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:irw=" + value)


if __name__ == "__main__":
    unittest.main()
