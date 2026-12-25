"""cts=off finds forward subsumption's clauses without Vampire's clause code tree."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class CodeTreeSubsumption(unittest.TestCase):
    def decode(self, options, algorithm="ott"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for k, _, status, _ in rows if k == "cts"]

    def test_values(self):
        for algorithm in ("dis", "ott", "lrs"):
            base, _ = self.decode("av=off", algorithm)
            self.assertNotIn("cts_off", vstrat.spec(base))
            cfg, rows = self.decode("cts=off:av=off", algorithm)
            self.assertEqual(rows, ["ok"])
            self.assertEqual(cfg, dict(base, cts_off=1))
            self.assertIn("cts_off=1", vstrat.spec(cfg).split(","))
            self.assertIn(".cts_off = 1", vstrat.cinit("check", cfg))
            self.assertEqual(self.decode("cts=off:cts=on:av=off", algorithm), (base, ["ok", "same"]))

    def test_manual_modes(self):
        for value in (0, 1):
            self.assertEqual(vstrat.from_spec(f"cfg:cts_off={value}")["cts_off"], value)
        for value in ("-1", "2", "on"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                vstrat.from_spec(f"cfg:cts_off={value}")


if __name__ == "__main__":
    unittest.main()
