"""Decode equality resolution with deletion independently of later clausal rules."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class EqualityResolution(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for key, _, status, _ in rows if key == "erd"]

    def test_explicit_off(self):
        for algorithm in ("dis", "ott", "lrs"):
            base, _ = self.decode("ins=4", algorithm)
            self.assertNotIn("erd_off", base)
            for value in ("off", "false"):
                cfg, rows = self.decode(f"erd={value}:ins=4", algorithm)
                self.assertEqual(rows, ["ok"])
                self.assertEqual(cfg, dict(base, der=0, erd_off=1))
                self.assertEqual(vstrat.env(cfg), {})
                spec = vstrat.spec(cfg)
                self.assertIn("erd_off=1", spec)
                self.assertIn("der=0", spec)
                init = vstrat.cinit("check", cfg)
                self.assertIn(".erd_off = 1", init)
                self.assertNotIn(".der = 1", init)
                self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_restore_and_invalid(self):
        base, _ = self.decode("av=off")
        for value in ("on", "true"):
            cfg, rows = self.decode(f"av=off:erd=off:erd={value}")
            self.assertEqual(rows, ["ok", "approx"])
            self.assertEqual(cfg, base)
        for value in ("0", "1", "yes", "none", "garbage"):
            cfg, rows = self.decode(f"av=off:erd={value}")
            self.assertEqual(rows, ["unsup"])
            self.assertEqual(cfg, base)

    def test_model_lane(self):
        for options, expected in [("erd=off", "fmb:erd=off"), ("erd=on", "fmb"),
                                  ("erd=off:fmbss=14", "fmb:ss=14,erd=off")]:
            cfg, rows = self.decode(options, "fmb")
            self.assertEqual(rows, ["ok"] if "off" in options else ["same"])
            self.assertEqual(vstrat.spec(cfg), expected)
        self.assertEqual(self.decode("erd=off", "z3")[1], ["unsup"])

    def test_manual_preprocessing(self):
        for fields in ("erd_off=1,vpp.erd=1", "vpp.erd=1,erd_off=1", "erd_off=2", "vpp.erd=-1"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)
        base, _ = self.decode("av=off")
        cfg = vstrat.from_spec(vstrat.spec(base) + ",erd_off=0,vpp.erd=1")
        self.assertIn("vpp.erd=1", vstrat.spec(cfg))
        self.assertIn(".vpp = {.erd = 1}", vstrat.cinit("manual", cfg))
        self.assertEqual(vstrat.from_spec("cfg:vpp.erd=0,erd_off=1")["erd_off"], 1)


if __name__ == "__main__":
    unittest.main()
