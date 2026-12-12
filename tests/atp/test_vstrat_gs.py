"""Decode the bounded clausal global subsumption option."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class GlobalSubsumption(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, {k: (status, note) for k, _, status, note in rows}

    def test_explicit_on(self):
        for algorithm, options in (("dis", "av=off:lcm=reverse:br=off:fsr=off"),
                                   ("dis", "to=lpo:sfv=off:sos=all"),
                                   ("dis", "av=off:bsd=on:fsd=on"),
                                   ("lrs", "to=lpo:plsq=on:slsq=on:s2pl=no"),
                                   ("ott", "to=kbo:gsp=on:av=on")):
            with self.subTest(algorithm=algorithm, options=options):
                base, _ = self.decode(options, algorithm)
                cfg, rows = self.decode("gs=on:" + options, algorithm)
                self.assertEqual(cfg, dict(base, gs=1))
                status, note = rows["gs"]
                self.assertEqual(status, "approx")
                for scope in ("bounded", "untyped", "unit propagation", "assumptions"):
                    self.assertIn(scope, note)
                self.assertEqual(vstrat.env(cfg), {})
                spec = vstrat.spec(cfg)
                self.assertIn("gs=1", spec.split(","))
                init = vstrat.cinit("check", cfg)
                self.assertIn(".gs = 1", init)
                self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_default_and_overrides(self):
        base, _ = self.decode("av=on")
        self.assertNotIn("gs", base)
        self.assertNotIn("gs=", vstrat.spec(base))
        self.assertNotIn(".gs =", vstrat.cinit("base", base))
        for value, expected in (("off", "same"), ("false", "same"), ("invalid", "unsup")):
            cfg, rows = self.decode("gs=on:gs=" + value)
            self.assertEqual(rows["gs"][0], expected)
            self.assertEqual(cfg, base)
        self.assertEqual(self.decode("gs=off:gs=true")[0], dict(base, gs=1))

    def test_suboptions(self):
        for value in ("from_current", "full_model"):
            cfg, rows = self.decode(f"gsaa={value}:gs=on:gsem=on")
            self.assertEqual(rows["gsaa"][0], "unsup")
            self.assertEqual(rows["gsem"][0], "unsup")
            self.assertEqual(rows["gs"][0], "approx")
            self.assertEqual(cfg, self.decode("gs=on")[0])

    def test_strategy_scope(self):
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("gs=on", algorithm)
            self.assertEqual(rows["gs"][0], "unsup")
            self.assertNotIn("gs", cfg)
        for option in ("alasca=on", "uwa=alasca_main", "to=qkbo", "to=lakbo", "to=incomp"):
            for switches in (f"{option}:gs=on", f"gs=on:{option}"):
                cfg, rows = self.decode(switches)
                self.assertEqual(rows["gs"][0], "unsup")
                self.assertEqual(cfg, self.decode(option)[0])

    def test_manual_modes(self):
        for value in (0, 1):
            self.assertEqual(vstrat.from_spec(f"cfg:gs={value}")["gs"], value)
        for value in ("-1", "2", "256", "on"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:gs=" + value)


if __name__ == "__main__":
    unittest.main()
