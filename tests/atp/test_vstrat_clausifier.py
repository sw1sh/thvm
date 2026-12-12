"""Decode explicit Vampire naming settings for a clausal strategy."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class Clausifier(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for key, _, status, _ in rows if key in ("nm", "newcnf")]

    def test_explicit_settings(self):
        base, _ = self.decode("av=off")
        self.assertNotIn("cnf=", vstrat.spec(base))
        self.assertNotIn("nm=", vstrat.spec(base))
        for options, mode, threshold in [
            ("nm=0", 2, 0), ("nm=70", 2, 70), ("newcnf=on", 3, 8), ("newcnf=off", 2, 8),
            ("nm=0:newcnf=on", 3, 0), ("newcnf=true:nm=0", 3, 0),
            ("newcnf=on:nm=6", 3, 6), ("nm=6:newcnf=on", 3, 6),
            ("nm=2:newcnf=on:newcnf=false", 2, 2), ("newcnf=on:nm=32767", 3, 32767),
        ]:
            with self.subTest(options=options):
                cfg, statuses = self.decode("av=off:" + options)
                self.assertEqual(statuses, ["ok"] * len(options.split(":")))
                self.assertEqual(cfg, dict(base, cnf=mode, nm=threshold))
                self.assertEqual(vstrat.env(cfg), {})
                spec = vstrat.spec(cfg)
                self.assertIn(f"cnf={mode},nm={threshold}", spec)
                init = vstrat.cinit("check", cfg)
                self.assertIn(f".cnf = {mode}, .nm = {threshold}", init)
                self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_boundaries(self):
        for option in ("nm=-1", "nm=1", "nm=32768", "nm=2.0", "nm=" + "9" * 5000,
                       "newcnf=yes", "newcnf=2"):
            cfg, statuses = self.decode(option)
            self.assertEqual(statuses, ["unsup"])
            self.assertNotIn("cnf", cfg)
            self.assertNotIn("nm", cfg)
        self.assertEqual(self.decode("nm=32767")[1], ["ok"])
        cfg, _ = self.decode("av=off")
        raw = vstrat.from_spec(vstrat.spec(cfg) + ",cnf=1,nm=-1")
        self.assertIn(".cnf = 1, .nm = -1", vstrat.cinit("manual", raw))

    def test_model_lanes(self):
        for options, lane in [
            ("nm=0", "fmb:cnf=2,nm=0"),
            ("nm=32767", "fmb:cnf=2,nm=32767"),
            ("newcnf=on", "fmb:cnf=3,nm=8"),
            ("newcnf=off:nm=2", "fmb:cnf=2,nm=2"),
            ("newcnf=on:fmbss=17:nm=2", "fmb:ss=17,cnf=3,nm=2"),
            ("fmbas=function:nm=4:newcnf=on:fmbss=3", "fmb:ss=3,as=function,cnf=3,nm=4"),
        ]:
            with self.subTest(options=options):
                cfg, statuses = self.decode(options, "fmb")
                self.assertTrue(statuses)
                self.assertEqual(set(statuses), {"ok"})
                self.assertEqual(vstrat.spec(cfg), lane)
        for option in ("nm=-1", "nm=1", "nm=32768", "newcnf=bad"):
            cfg, statuses = self.decode(option, "fmb")
            self.assertEqual(statuses, ["unsup"])
            self.assertEqual(vstrat.spec(cfg), "fmb")

    def test_unsupported_algorithm(self):
        cfg, statuses = self.decode("nm=2:newcnf=on", "z3")
        self.assertEqual(statuses, ["unsup", "unsup"])
        self.assertNotIn("cnf", cfg)
        self.assertNotIn("nm", cfg)


if __name__ == "__main__":
    unittest.main()
