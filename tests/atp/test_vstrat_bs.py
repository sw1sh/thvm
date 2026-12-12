"""Decode backward subsumption independently of subsumption resolution."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class BackwardSubsumption(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for k, _, status, _ in rows if k == "bs"]

    def test_unit_only(self):
        for algorithm in ("dis", "ott", "lrs"):
            for options in ("bsr=off", "bsr=unit_only:avsq=on", "bsr=on:av=off", "bsd=on"):
                with self.subTest(algorithm=algorithm, options=options):
                    base, _ = self.decode(options, algorithm)
                    cfg, rows = self.decode(options + ":bs=unit_only", algorithm)
                    self.assertEqual(rows, ["ok"])
                    self.assertEqual(cfg, dict(base, bs_off=0, bs_unit=1))
                    self.assertEqual(vstrat.env(cfg), {})
                    spec = vstrat.spec(cfg)
                    self.assertIn("bs_off=0", spec.split(","))
                    self.assertIn("bs_unit=1", spec.split(","))
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(".bs_unit = 1", init)
                    self.assertNotIn(".bs_off = 1", init)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_default_and_overrides(self):
        base, _ = self.decode("av=on")
        self.assertEqual(base["bs_off"], 1)
        self.assertNotIn("bs_unit", base)
        self.assertNotIn("bs_unit", vstrat.spec(base))
        self.assertIn(".bs_off = 1", vstrat.cinit("base", base))
        for mode, off in (("off", 1), ("on", 0)):
            cfg, rows = self.decode("bs=unit_only:bs=" + mode)
            self.assertEqual(rows, ["ok", "ok"])
            self.assertEqual(cfg, dict(base, bs_off=off))
            self.assertEqual(cfg, self.decode("bs=" + mode)[0])
            self.assertNotIn("bs_unit", vstrat.cinit("check", cfg))
        cfg, rows = self.decode("bs=unit_only:bs=invalid")
        self.assertEqual(rows[-1], "unsup")
        self.assertEqual(cfg, base)

    def test_strategy_constraints(self):
        for options in ("bs=unit_only:fs=off", "fs=off:bs=unit_only"):
            cfg, rows = self.decode(options)
            self.assertEqual(rows, ["unsup"])
            self.assertEqual(cfg, self.decode("fs=off")[0])
        for mode, off in (("on", 0), ("off", 1)):
            cfg, rows = self.decode(f"bs={mode}:fs=off")
            self.assertEqual(rows, ["ok"])
            self.assertEqual((cfg["bs_off"], cfg["fs_off"]), (off, 1))
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("bs=unit_only", algorithm)
            self.assertEqual(rows, ["unsup"])
            self.assertEqual(cfg, self.decode("av=on", algorithm)[0])

    def test_manual_modes_and_environment(self):
        for fields in ("bs_off=1", "bs_unit=1", "bs_unit=0,bs_off=1", "bs_unit=1,bs_off=0"):
            vstrat.from_spec("cfg:" + fields)
        for fields in ("bs_unit=1,bs_off=1", "bs_off=1,bs_unit=1", "bs_unit=1,fs_off=1",
                       "bs_unit=2", "bs_unit=-1", "bs_off=2", "bs_off=-1"):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)
        with self.assertRaises(ValueError):
            vstrat.cinit("invalid", dict(vstrat.BASE, bs_unit=1))

    def test_environment_precedence(self):
        for value in ("0", "1", "2", "unit_only"):
            env = ["THVM_FOL_BS=" + value]
            disabled = vstrat.from_spec("cfg:bs_off=1", env)
            self.assertEqual(disabled["bs_off"], 1)
            self.assertFalse(disabled.get("bs_unit"))
            ordinary = vstrat.from_spec("cfg:bs_off=0", env)
            self.assertEqual(ordinary["bs_off"], int(value == "0"))
            self.assertEqual(ordinary.get("bs_unit", 0), int(value in ("2", "unit_only")))
            no_fs = vstrat.from_spec("cfg:fs_off=1", env)
            self.assertEqual(no_fs["bs_off"], int(value != "1"))
            self.assertFalse(no_fs.get("bs_unit"))
            unit = vstrat.from_spec("cfg:bs_unit=1", env)
            self.assertEqual(unit["bs_off"], int(value == "0"))
            self.assertEqual(unit.get("bs_unit", 0), int(value != "0"))
        with self.assertRaises(ValueError):
            vstrat.from_spec("cfg:bs_off=0", ["THVM_FOL_BS=3"])


if __name__ == "__main__":
    unittest.main()
