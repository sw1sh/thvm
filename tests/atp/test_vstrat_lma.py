"""Vampire literal maximality after substitution."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class LiteralMaximality(unittest.TestCase):
    def decode(self, selection, options, algorithm="dis"):
        st = vstrat.parse(f"{algorithm}{selection}_1_{options}")
        return vstrat.to_cfg(st, vstrat.load_options())

    def test_roundtrip(self):
        for selection in ("+1", "+10", "-11", "-30", "+35"):
            for algorithm in ("dis", "ott", "lrs"):
                base, _ = self.decode(selection, "av=off", algorithm)
                for value in ("on", "off"):
                    cfg, rows = self.decode(selection, "av=off:lma=" + value, algorithm)
                    want = dict(base, lma=0)
                    if value == "on":
                        want.update(lma=1, vq=1, vorder=1)
                    self.assertEqual(cfg, want)
                    self.assertEqual(rows[-1][2], "ok")
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(".lma_explicit = 1", init)
                    self.assertEqual(init, vstrat.cinit("check", vstrat.from_spec(vstrat.spec(cfg))))

    def test_guards(self):
        for selection in ("+0", "+1003", "-1011"):
            base, _ = self.decode(selection, "av=off")
            cfg, rows = self.decode(selection, "av=off:lma=on")
            self.assertEqual(cfg, base)
            self.assertEqual(rows[-1][2], "noop")
        for options in ("lma=bad", "lma=on:sup=off", "sup=off:lma=on"):
            cfg, rows = self.decode("+30", options)
            self.assertNotIn("lma", cfg)
            self.assertIn("unsup", [r[2] for r in rows])
        cfg, _ = self.decode("+30", "lma=on:lma=off")
        self.assertEqual(cfg["lma"], 0)
        self.assertNotIn("vorder", cfg)
        for value in ("-1", "2"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:lma=" + value)


if __name__ == "__main__":
    unittest.main()
