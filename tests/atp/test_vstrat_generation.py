"""Decode the generating rules that need Vampire's order: er=filter, fdi=N and rnwc."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class Generation(unittest.TestCase):
    def decode(self, options):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"lrs+10_1_{options}"), OPTIONS)
        return cfg, {k: status for k, _, status, _ in rows}

    def test_fields(self):
        base, _ = self.decode("sac=on")
        for option, key, value in (("er=filter", "er", 1), ("fdi=128", "fdi", 128)):
            with self.subTest(option=option):
                cfg, rows = self.decode("sac=on:" + option)
                self.assertEqual(rows[key], "ok")
                self.assertEqual(cfg, {**base, key: value, "vgen": 1})
                self.assertIn(f"{key}={value}", vstrat.spec(cfg).split(","))
                self.assertIn("vgen=1", vstrat.spec(cfg).split(","))
                lane = vstrat.spec(vstrat.follow(cfg)).split(",")
                self.assertIn(f"{key}={value}", lane)
                self.assertNotIn("vgen=1", lane)
                self.assertEqual(vstrat.cinit("x", vstrat.from_spec(vstrat.spec(cfg))), vstrat.cinit("x", cfg))
        self.assertEqual(self.decode("rnwc=on:nwc=5")[0]["rnwc"], 1)

    def test_rejected(self):
        for option, key in (("er=known", "er"), ("fdi=x", "fdi"), ("sup=off:fdi=8", "fdi")):
            with self.subTest(option=option):
                cfg, rows = self.decode(option)
                self.assertEqual(rows[key], "unsup")
                self.assertNotIn(key, cfg)
        for option in ("er=filter:er=off", "fdi=8:fdi=0"):
            cfg, _ = self.decode(option)
            self.assertNotIn("vgen", cfg)


if __name__ == "__main__":
    unittest.main()
