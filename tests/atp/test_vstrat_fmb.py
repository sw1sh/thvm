"""Route explicit finite-model strategies independently of their starting size."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


def decode(strategy):
    return vstrat.to_cfg(vstrat.parse(strategy), OPTIONS)


class LaneFamily(unittest.TestCase):
    def test_fmb(self):
        for suffix, expected in [("", "fmb"), ("fmbss=1", "fmb:ss=1"),
                                 ("fmbss=0003", "fmb:ss=3"), ("fmbss=64", "fmb:ss=64")]:
            cfg, _ = decode("fmb+10_1_" + suffix)
            self.assertEqual(vstrat.spec(cfg), expected)
            with self.assertRaisesRegex(ValueError, "finite-model"):
                vstrat.cinit("test", cfg)

    def test_symmetry_and_input_passes(self):
        for options, expected in [
            ("erd=off:updr=off:fmbsr=1.3", "fmb:sr=1.3,erd=off,updr=off"),
            ("fmbss=8:fmbsr=1.7", "fmb:ss=8,sr=1.7"),
            ("fmbsr=4:erd=false:updr=false", "fmb:sr=4.0,erd=off,updr=off"),
            ("fmbsr=0.1:updr=off:updr=true", "fmb:sr=0.1"),
            ("erd=off:erd=on", "fmb"),
        ]:
            cfg, rows = decode("fmb+10_1_" + options)
            self.assertEqual(vstrat.spec(cfg), expected)
            self.assertNotIn("unsup", [r[2] for r in rows])
        for option in ("fmbsr=0", "fmbsr=4.1", "fmbsr=1.33", "fmbsr=-1", "erd=2", "updr=no"):
            cfg, rows = decode("fmb+10_1_" + option)
            self.assertEqual(vstrat.spec(cfg), "fmb")
            self.assertIn("unsup", [r[2] for r in rows])

    def test_function_adjustment(self):
        for suffix, expected in [("fmbas=function", "fmb:as=function"),
                                 ("fmbas=function:fmbss=17", "fmb:ss=17,as=function"),
                                 ("fmbss=17:fmbas=function", "fmb:ss=17,as=function")]:
            cfg, rows = decode("fmb+10_1_" + suffix)
            self.assertEqual(vstrat.spec(cfg), expected)
            self.assertIn(("fmbas", "function", "approx"), [r[:3] for r in rows])
        for option in ("fmbas=predicate", "fmbas=function:fmbdsb=on"):
            cfg, rows = decode("fmb+10_1_" + option)
            self.assertEqual(vstrat.spec(cfg), "fmb")
            self.assertTrue(any(r[0] == "fmbas" and r[2] == "unsup" for r in rows))
        cfg, _ = decode("fmb+10_1_fmbas=function:fmbas=group")
        self.assertEqual(vstrat.spec(cfg), "fmb")
        cfg, rows = decode("ott+10_1_fmbas=function")
        self.assertTrue(vstrat.spec(cfg).startswith("cfg:"))
        self.assertIn(("fmbas", "function", "unsup"), [r[:3] for r in rows])

    def test_no_start_size_in_saved_winner(self):
        cfg, _ = decode("fmb+10_1_sil=64000:random_seed=3878815347:i=22061:nm=2:gsp=on_137")
        self.assertEqual(vstrat.spec(cfg), "fmb:cnf=2,nm=2")

    def test_unsupported_start_does_not_change_family(self):
        for size in ("0", "65", "-1", "02x", "99999999999999999999"):
            cfg, rows = decode("fmb+10_1_fmbss=" + size)
            self.assertIn(("fmbss", size, "unsup"), [row[:3] for row in rows])
            self.assertEqual(vstrat.spec(cfg), "fmb")
        cfg, rows = decode("ott+10_1_fmbss=7")
        self.assertTrue(vstrat.spec(cfg).startswith("cfg:"))
        self.assertIn(("fmbss", "7", "unsup"), [row[:3] for row in rows])

    def test_last_theory_instantiation_setting_wins(self):
        off, _ = decode("lrs+10_1_thi=all:thi=off")
        base, _ = decode("lrs+10_1_thi=off")
        self.assertEqual(vstrat.spec(off), vstrat.spec(base))
        on, _ = decode("lrs+10_1_thi=off:thi=strong")
        self.assertEqual(on["thi"], 2)


if __name__ == "__main__":
    unittest.main()
