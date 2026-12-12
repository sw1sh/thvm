"""Decode predicate and function preprocessing independently."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class Definitions(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for key, _, status, _ in rows if key in ("fde", "updr")]

    def test_explicit_and_default(self):
        base, _ = self.decode("av=off")
        self.assertEqual(base["unfold_defs"], 1)
        for key in ("updr_off", "vpp.updr", "vpp.fde"):
            self.assertNotIn(key, base)
        for option, fields in [
            ("fde=none", {"vpp.updr": 1}),
            ("fde=unused", {"vpp.fde": 2}),
            ("updr=off", {"updr_off": 1, "vpp.fde": 1}),
            ("updr=true", {"vpp.updr": 1, "vpp.fde": 1}),
        ]:
            cfg, statuses = self.decode("av=off:" + option)
            self.assertEqual(statuses, ["ok"])
            self.assertEqual(cfg, {**base, "unfold_defs": 0, **fields})
            self.assertEqual(vstrat.env(cfg), {})

    def test_both_orders(self):
        for fde, mode in (("none", 0), ("all", 1), ("unused", 2)):
            for updr in ("on", "off"):
                with self.subTest(fde=fde, updr=updr):
                    cfg, _ = self.decode(f"fde={fde}:updr={updr}:erd=off")
                    reverse, _ = self.decode(f"erd=off:updr={updr}:fde={fde}")
                    self.assertEqual(cfg, reverse)
                    self.assertEqual(cfg["unfold_defs"], 0)
                    self.assertEqual(cfg.get("vpp.fde", 0), mode)
                    self.assertEqual(cfg.get("vpp.updr", 0), int(updr == "on"))
                    self.assertEqual(cfg.get("updr_off", 0), int(updr == "off"))
                    spec = vstrat.spec(cfg)
                    init = vstrat.cinit("check", cfg)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)
                    if mode:
                        self.assertIn(f"vpp.fde={mode}", spec)
                        self.assertIn(f".fde = {mode}", init)
                    self.assertIn("vpp.updr=1" if updr == "on" else "updr_off=1", spec)
                    self.assertIn(".updr = 1" if updr == "on" else ".updr_off = 1", init)

    def test_overrides_and_invalid(self):
        repeated, _ = self.decode("fde=none:updr=false:fde=unused:updr=on")
        self.assertEqual(repeated, self.decode("updr=on:fde=unused")[0])
        base, _ = self.decode("av=off")
        self.assertEqual(self.decode("av=off:fde=none:fde=all")[0], base)
        for option in ("updr=no", "updr=1", "fde=off", "fde=invalid"):
            cfg, statuses = self.decode("av=off:" + option)
            self.assertEqual(statuses, ["unsup"])
            self.assertEqual(cfg, base)

    def test_nonclausal(self):
        base, _ = self.decode("av=off", "z3")
        cfg, statuses = self.decode("av=off:fde=none:updr=off", "z3")
        self.assertEqual(statuses, ["unsup", "unsup"])
        self.assertEqual(cfg, base)
        cfg, statuses = self.decode("av=off:fde=none:updr=off", "fmb")
        self.assertEqual(statuses, ["unsup", "ok"])
        self.assertEqual(vstrat.spec(cfg), "fmb:updr=off")

    def test_manual_settings(self):
        for fields in ("updr_off=1,vpp.updr=1", "vpp.updr=1,updr_off=1",
                       "updr_off=2", "vpp.updr=-1", "vpp.fde=3", "vpp.fde=-1"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)
        cfg = vstrat.from_spec("cfg:updr_off=1,unfold_defs=1,vpp.updr=0")
        self.assertEqual(cfg["unfold_defs"], 1)


if __name__ == "__main__":
    unittest.main()
