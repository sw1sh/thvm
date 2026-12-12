"""Decode Vampire's SInE predicate levels without changing age or queue selection."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class PredicateLevels(unittest.TestCase):
    def decode(self, options):
        cfg, rows = vstrat.to_cfg(vstrat.parse("dis+10_1_" + options), OPTIONS)
        return cfg, [status for key, _, status, _ in rows if key == "s2pl"]

    def test_explicit_modes(self):
        base, _ = self.decode("av=off")
        self.assertNotIn("s2pl=", vstrat.spec(base))
        for value, mode in (("on", 1), ("no", 2), ("off", 0)):
            cfg, status = self.decode(f"av=off:s2pl={value}")
            self.assertEqual(status, ["ok"])
            self.assertEqual(cfg, dict(base, s2pl=mode))
            self.assertEqual(vstrat.env(cfg), {})
            parsed = vstrat.from_spec(vstrat.spec(cfg))
            self.assertEqual(parsed["s2pl"], mode)
            init = vstrat.cinit("check", parsed)
            if mode:
                self.assertIn(f".s2pl = {mode}", init)
            else:
                self.assertNotIn(".s2pl = ", init)

    def test_independent_sine_parameters(self):
        for options in ("s2at=5:s2pl=on:s2agt=30", "s2agt=30:s2pl=on:s2at=5"):
            cfg, status = self.decode("ss=axioms:st=3:sgt=7:" + options)
            self.assertEqual(status, ["ok"])
            parsed = vstrat.from_spec(vstrat.spec(cfg))
            self.assertEqual(parsed["fsine"], (3.0, 0, 7, 0))
            self.assertNotIn("s2a_formula", parsed)
            init = vstrat.cinit("check", parsed)
            for field in (".s2pl = 1", ".s2at = 5.0f", ".s2agt = 30"):
                self.assertIn(field, init)

    def test_invalid_modes(self):
        for value in ("true", "none", "2", "invalid"):
            cfg, status = self.decode(f"s2pl={value}")
            self.assertEqual(status, ["unsup"])
            self.assertNotIn("s2pl=", vstrat.spec(cfg))
        for value in ("3", "-1", "on"):
            with self.assertRaises(ValueError):
                vstrat.from_spec(f"cfg:s2pl={value}")

    def test_literal_comparison(self):
        for lcm in ("predicate", "reverse"):
            for mode in ("on", "no"):
                for options in (f"s2pl={mode}:lcm={lcm}", f"lcm={lcm}:s2pl={mode}"):
                    cfg, status = self.decode(options)
                    self.assertEqual(status, ["unsup"])
                    self.assertFalse(cfg.get("s2pl"))
            self.assertEqual(self.decode(f"s2pl=off:lcm={lcm}")[1], ["ok"])
        self.assertEqual(self.decode("lcm=reverse:lcm=standard:s2pl=no")[0]["s2pl"], 2)
        with self.assertRaises(ValueError):
            vstrat.from_spec("cfg:lcm=1,s2pl=1")
        with self.assertRaises(ValueError):
            vstrat.from_spec("cfg:s2pl=2", ["THVM_FOL_LCM=2"])


if __name__ == "__main__":
    unittest.main()
