"""cn=on tries the literals of an AVATAR component alone."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class CleaveNonsplittables(unittest.TestCase):
    def decode(self, options, algorithm="dis"):
        cfg, rows = vstrat.to_cfg(vstrat.parse(f"{algorithm}+10_1_{options}"), OPTIONS)
        return cfg, [status for k, _, status, _ in rows if k == "cn"]

    def test_values(self):
        base, _ = self.decode("sac=on")
        self.assertNotIn("cn", base)
        for algorithm in ("dis", "ott", "lrs"):
            base, _ = self.decode("sac=on", algorithm)
            cfg, rows = self.decode("cn=on:sac=on", algorithm)
            self.assertEqual(rows, ["ok"])
            self.assertEqual(cfg, dict(base, cn=1, vavatar=1))
            self.assertIn("cn=1", vstrat.spec(cfg).split(","))
            self.assertIn(".cn = 1", vstrat.cinit("check", cfg))
        self.assertEqual(self.decode("cn=on:av=off")[1], ["noop"])
        self.assertEqual(self.decode("cn=on:cn=off:sac=on")[1], ["ok", "same"])

    def test_manual_modes(self):
        self.assertEqual(vstrat.from_spec("cfg:avatar=1,vavatar=1,cn=1")["cn"], 1)
        for value in ("cfg:avatar=1,vavatar=1,cn=2", "cfg:avatar=1,cn=1"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                vstrat.from_spec(value)


if __name__ == "__main__":
    unittest.main()
