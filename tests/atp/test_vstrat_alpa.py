"""Decode literal polarity advice for Vampire AVATAR with MiniSat."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class AvatarPolarityAdvice(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for k, _, status, _ in rows if k == "alpa"]

    def test_signed_advice(self):
        for algorithm in ("dis", "ott", "lrs"):
            for options in ("av=on", "aac=none:acc=on", "anc=all:amm=off:sas=minisat"):
                base, _ = self.decode(options, algorithm)
                for value, code in (("true", 1), ("false", 2)):
                    with self.subTest(algorithm=algorithm, options=options, value=value):
                        cfg, rows = self.decode(f"alpa={value}:" + options, algorithm)
                        self.assertEqual(rows, ["ok"])
                        self.assertEqual(cfg, dict(base, alpa=code, vavatar=1))
                        self.assertEqual(vstrat.env(cfg), {})
                        spec = vstrat.spec(cfg)
                        self.assertIn(f"alpa={code}", spec.split(","))
                        self.assertIn("vavatar=1", spec.split(","))
                        init = vstrat.cinit("check", cfg)
                        self.assertIn(f".alpa = {code}", init)
                        self.assertIn(".vavatar = 1", init)
                        self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_default_and_overrides(self):
        base, _ = self.decode("av=on")
        self.assertNotIn("alpa", base)
        self.assertNotIn("vavatar", base)
        self.assertNotIn("alpa", vstrat.spec(base))
        self.assertNotIn(".alpa", vstrat.cinit("base", base))
        for options in ("av=on", "amm=off"):
            ordinary, _ = self.decode(options)
            for value, expected in (("none", "same"), ("random", "unsup"), ("off", "unsup")):
                cfg, rows = self.decode(f"alpa=true:{options}:alpa={value}")
                self.assertEqual(rows[-1], expected)
                self.assertEqual(cfg, ordinary)
        cfg, _ = self.decode("alpa=true:alpa=false")
        self.assertEqual(cfg, dict(base, vavatar=1, alpa=2))

    def test_solver_scope(self):
        for option, status in (("av=off", "noop"), ("sas=z3", "unsup"), ("sas=cadical", "unsup")):
            for options in (f"{option}:alpa=false", f"alpa=true:{option}"):
                cfg, rows = self.decode(options)
                self.assertEqual(cfg, self.decode(option)[0])
                self.assertEqual(rows, [status])
        for algorithm in ("fmb", "z3"):
            cfg, rows = self.decode("alpa=true", algorithm)
            self.assertEqual(cfg, self.decode("av=on", algorithm)[0])
            self.assertEqual(rows, ["unsup"])
        cfg, _ = self.decode("alpa=false:fmbss=7", "fmb")
        self.assertEqual(vstrat.spec(cfg), "fmb:ss=7")

    def test_manual_modes(self):
        self.assertEqual(vstrat.from_spec("cfg:alpa=0")["alpa"], 0)
        for code in (1, 2):
            cfg = vstrat.from_spec(f"cfg:alpa={code},avatar=1,vavatar=1")
            self.assertEqual(cfg["alpa"], code)
            self.assertEqual(vstrat.from_spec(f"cfg:alpa={code},avatar=1,vavatar=1,smt=1")["alpa"], code)
        for fields in ("alpa=3", "alpa=-1", "alpa=true", "avatar=0,vavatar=1,alpa=1",
                       "avatar=1,vavatar=0,alpa=2", "alpa=1", "avatar=1,alpa=2"):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)


if __name__ == "__main__":
    unittest.main()
