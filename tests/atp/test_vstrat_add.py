"""Check explicit AVATAR deletion settings and the native lane round trip."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat


class AvatarDeletion(unittest.TestCase):
    def decode(self, opts, algorithm="dis"):
        strategy = vstrat.parse(f"{algorithm}+10_1_{opts}")
        cfg, rows = vstrat.to_cfg(strategy, vstrat.load_options())
        return cfg, [status for k, _, status, _ in rows if k == "add"]

    def test_roundtrip(self):
        for alg in ("dis", "ott", "lrs"):
            base, _ = self.decode("anc=all", alg)
            for value, code in (("on", 1), ("off", 0)):
                cfg, rows = self.decode(f"add={value}:anc=all", alg)
                self.assertEqual(cfg, dict(base, add=code))
                self.assertEqual(rows, ["ok" if code else "approx"])
                spec = vstrat.spec(cfg)
                self.assertIn(f"add={code}", spec.split(","))
                init = vstrat.cinit("check", cfg)
                self.assertEqual(init, vstrat.cinit("check", vstrat.from_spec(spec)))
                if code:
                    self.assertIn(".add = 1", init)

    def test_scope_and_overrides(self):
        base, _ = self.decode("av=on")
        for value in ("large", "bad"):
            cfg, rows = self.decode(f"add=on:add={value}")
            self.assertEqual(cfg, base)
            self.assertEqual(rows[-1], "unsup")
        for opts in ("av=off:add=on", "add=on:av=off"):
            self.assertEqual(self.decode(opts), (self.decode("av=off")[0], ["noop"]))
        self.assertEqual(self.decode("add=on:add=off")[0], dict(base, vavatar=1, add=0))
        for alg in ("fmb", "z3"):
            self.assertEqual(self.decode("add=on", alg)[1], ["unsup"])
        self.assertEqual(self.decode("sas=cadical:add=on")[1], ["unsup"])

    def test_invalid_manual_modes(self):
        for cfg in ("add=-1", "add=2", "add=1", "add=1,avatar=1", "add=1,vavatar=1"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + cfg)


if __name__ == "__main__":
    unittest.main()
