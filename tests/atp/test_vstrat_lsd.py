"""Vampire lookahead startup is local to selectors 11 and 1011."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class LookaheadDelay(unittest.TestCase):
    def decode(self, selection, options, algorithm="dis"):
        st = vstrat.parse(f"{algorithm}{selection}_93_{options}")
        return vstrat.to_cfg(st, vstrat.load_options())

    def test_roundtrip(self):
        for sel in ("+11", "-11", "+1011", "-1011"):
            for sa in ("dis", "ott", "lrs"):
                base, _ = self.decode(sel, "av=off", sa)
                cfg, rows = self.decode(sel, "av=off:lsd=100:lftc=20", sa)
                if sa == "lrs":
                    base["lftc"] = 20
                self.assertEqual(cfg, dict(base, lsd=100))
                self.assertEqual(rows[1][2], "ok")
                spec = vstrat.spec(cfg)
                self.assertIn("lsd=100", spec.split(","))
                init = vstrat.cinit("check", cfg)
                self.assertIn(".lsd = 100", init)
                self.assertEqual(init, vstrat.cinit("check", vstrat.from_spec(spec)))

    def test_defaults_and_bounds(self):
        for opts in ("lsd=0", "lsd=100:lsd=0"):
            cfg, rows = self.decode("+1011", opts)
            self.assertNotIn("lsd", cfg)
            self.assertEqual(rows[-1][2], "same")
        for sel, sa, val in (("+10", "dis", "1"), ("+11", "fmb", "1"), ("+11", "z3", "1"),
                             ("+11", "dis", "-1"), ("+11", "dis", "2147483648"), ("+11", "dis", "on")):
            cfg, rows = self.decode(sel, "lsd=" + val, sa)
            self.assertNotIn("lsd", cfg)
            self.assertEqual(rows[-1][2], "unsup")
        for fields in ("lsd=1", "select=9,lsd=1", "select=23,lsd=-1", "select=24,lsd=2147483648"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)
        self.assertEqual(vstrat.from_spec("cfg:lsd=2147483647,select=23")["lsd"], 2147483647)


if __name__ == "__main__":
    unittest.main()
