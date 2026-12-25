"""Tautology deletion by theory instantiation (thitd) needs theory instantiation (thi)."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class TautologyDeletion(unittest.TestCase):
    def decode(self, opts):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"lrs+10_1_{opts}"), vstrat.load_options())
        return cfg, [status for k, _, status, _ in rows if k == "thitd"]

    def test_roundtrip(self):
        for opts in ("thi=overlap:thitd=on", "thitd=on:thi=overlap"):
            cfg, rows = self.decode(opts)
            self.assertEqual((cfg["thi"], cfg["thitd"], rows), (4, 1, ["approx"]))
            self.assertIn("thitd=1", vstrat.spec(cfg).split(","))
            self.assertIn(".thitd = 1", vstrat.cinit("check", cfg))
            self.assertEqual(vstrat.from_spec(vstrat.spec(cfg)), vstrat.from_spec(vstrat.spec(dict(cfg))))

    def test_without_instantiation(self):
        for opts in ("thitd=on", "thi=all:thitd=on:thi=off", "thi=all:thitd=off", "thi=all"):
            self.assertNotIn("thitd", self.decode(opts)[0])

    def test_options_without_effect(self):
        plain = vstrat.to_cfg(vstrat.parse("lrs+10_1"), vstrat.load_options())[0]
        for opt in ("isp=bottom", "tac=axiom", "taea=off", "tar=off", "uwa=off", "uwa=func_ext"):
            cfg, rows = vstrat.to_cfg(vstrat.parse(f"lrs+10_1_{opt}"), vstrat.load_options())
            self.assertEqual(cfg, plain)
            self.assertEqual([status for k, _, status, _ in rows if k == opt.split("=")[0]], ["noop"])
        rows = vstrat.to_cfg(vstrat.parse("lrs+10_1_uwa=ground"), vstrat.load_options())[1]
        self.assertEqual([status for k, _, status, _ in rows if k == "uwa"], ["unsup"])

    def test_generalisation_changes_nothing(self):
        plain = vstrat.to_cfg(vstrat.parse("lrs+10_1_thi=all"), vstrat.load_options())[0]
        cfg, rows = vstrat.to_cfg(vstrat.parse("lrs+10_1_thi=all:thigen=on"), vstrat.load_options())
        self.assertEqual(cfg, plain)
        self.assertEqual([status for k, _, status, _ in rows if k == "thigen"], ["noop"])


if __name__ == "__main__":
    unittest.main()
