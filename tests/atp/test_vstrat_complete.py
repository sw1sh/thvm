"""Vampire selection numbers and their independent polarity flag."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class CompleteSelection(unittest.TestCase):
    def test_total_is_separate_from_native_maximal(self):
        opts = vstrat.load_options()
        for alg in ("lrs", "dis", "ott"):
            cfg, rows = vstrat.to_cfg(vstrat.parse(f"{alg}+0_1_av=off"), opts)
            self.assertEqual(cfg["select"], 27)
            self.assertFalse(any(row[0] == "s" for row in rows))
            rebuilt = vstrat.from_spec(vstrat.spec(cfg))
            self.assertIn(".select = CNF_SELECT_VAMP_0,", vstrat.cinit("check", rebuilt))
            self.assertEqual(vstrat.from_spec("cfg:select=0")["select"], 0)

    def test_roundtrip(self):
        opts = vstrat.load_options()
        for alg in ("dis", "lrs", "ott"):
            for sign in ("+", "-"):
                for number, code in ((1, 29), (3, 25), (4, 26), (1003, 12), (1004, 13)):
                    parsed = vstrat.parse(f"{alg}{sign}{number}_1_av=off")
                    cfg, rows = vstrat.to_cfg(parsed, opts)
                    self.assertFalse(any(row[0] == "s" for row in rows))
                    self.assertEqual(cfg["select"], code)
                    self.assertEqual(cfg.get("rev_pol", 0), int(sign == "-"))
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(f".select = CNF_SELECT_VAMP_{number},", init)
                    rebuilt = vstrat.from_spec(vstrat.spec(cfg))
                    self.assertEqual(init, vstrat.cinit("check", rebuilt))


if __name__ == "__main__":
    unittest.main()
