"""Decode forward and backward subsumption demodulation independently."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class SubsumptionDemodulation(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, {k: (status, note) for k, _, status, note in rows}

    def test_explicit_on(self):
        for algorithm in ("dis", "ott", "lrs"):
            for options in ("fd=off:fsr=off:bd=off:bs=off", "bd=preordered:plsq=on:to=lpo",
                            "av=off:fd=all:bsr=unit_only:to=kbo"):
                base, _ = self.decode(options, algorithm)
                for key in ("fsd", "bsd"):
                    with self.subTest(algorithm=algorithm, options=options, key=key):
                        cfg, rows = self.decode(f"{key}=on:" + options, algorithm)
                        self.assertEqual(cfg, {**base, key: 1})
                        status, note = rows[key]
                        self.assertEqual(status, "approx")
                        for scope in ("bounded", "active", "non-unit", "untyped", "KBO/LPO"):
                            self.assertIn(scope, note)
                        self.assertEqual(vstrat.env(cfg), {})
                        spec = vstrat.spec(cfg)
                        self.assertIn(f"{key}=1", spec.split(","))
                        init = vstrat.cinit("check", cfg)
                        self.assertIn(f".{key} = 1", init)
                        self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_default_and_overrides(self):
        base, _ = self.decode("av=on")
        for key in ("fsd", "bsd"):
            self.assertNotIn(key, base)
            self.assertNotIn(key + "=", vstrat.spec(base))
            self.assertNotIn("." + key + " =", vstrat.cinit("base", base))
            for value, expected in (("off", "same"), ("false", "same"), ("invalid", "unsup")):
                cfg, rows = self.decode(f"{key}=on:{key}={value}")
                self.assertEqual(rows[key][0], expected)
                self.assertEqual(cfg, base)
            self.assertEqual(self.decode(f"{key}=off:{key}=true")[0], {**base, key: 1})

    def test_independent_controls(self):
        base, _ = self.decode("av=on")
        cfg, rows = self.decode("bsd=on:fsd=on:fsdmm=2:bsdmm=3")
        self.assertEqual(cfg, dict(base, fsd=1, bsd=1))
        for key in ("fsd", "bsd"):
            self.assertEqual(rows[key + "mm"][0], "unsup")
            self.assertEqual(rows[key][0], "approx")
            other = "fsd" if key == "bsd" else "bsd"
            self.assertEqual(self.decode(f"bsd=on:fsd=on:{key}=off")[0], {**base, other: 1})
        self.assertEqual(vstrat.cinit("both", cfg), vstrat.cinit("both", vstrat.from_spec(vstrat.spec(cfg))))

    def test_unsupported_order_and_arithmetic(self):
        for options in ("alasca=on", "uwa=alasca_main", "to=qkbo", "to=incomp",
                        "to=lakbo:alasca=on:uwa=alasca_main:ep=RS"):
            for switches in (f"bsd=on:fsd=on:{options}", f"{options}:fsd=on:bsd=on"):
                cfg, rows = self.decode(switches, "ott")
                self.assertEqual(cfg, self.decode(options, "ott")[0])
                for key in ("fsd", "bsd"):
                    self.assertEqual(rows[key][0], "unsup")
        cfg, _ = self.decode("alasca=off:bsd=on:to=auto_kbo")
        self.assertEqual(cfg["bsd"], 1)

    def test_nonclausal(self):
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("fsd=on:bsd=on", algorithm)
            for key in ("fsd", "bsd"):
                self.assertEqual(rows[key][0], "unsup")
                self.assertNotIn(key, cfg)
        cfg, _ = self.decode("fsd=on:bsd=on:fmbss=7", "fmb")
        self.assertEqual(vstrat.spec(cfg), "fmb:ss=7")

    def test_manual_modes(self):
        for key in ("fsd", "bsd"):
            for value in (0, 1):
                self.assertEqual(vstrat.from_spec(f"cfg:{key}={value}")[key], value)
            for value in ("-1", "2", "256", "on"):
                with self.assertRaises(ValueError):
                    vstrat.from_spec(f"cfg:{key}=" + value)


if __name__ == "__main__":
    unittest.main()
