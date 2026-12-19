"""Decode opt-in clausal limited-resource controls for plain passive queues."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


class LimitedResources(unittest.TestCase):
    def test_first_time_check(self):
        for value in (0, 5, 14, 40, 50, 80, 99, 100):
            st = vstrat.parse(f"lrs+10_4_slsq=on:lftc={value}")
            cfg, rows = vstrat.to_cfg(st, OPTIONS)
            self.assertEqual(cfg["lftc"], value)
            self.assertEqual(rows[-1][2], "approx")
            self.assertNotIn("lrs_joint", cfg)
            spec = vstrat.spec(cfg)
            self.assertIn(f"lftc={value}", spec.split(","))
            init = vstrat.cinit("check", cfg)
            self.assertIn(f".lftc = {value}", init)
            self.assertIn(".lftc_explicit = 1", init)
            self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)
        cfg, _ = self.decode("lftc=80:lftc=0")
        self.assertEqual(cfg["lftc"], 0)
        self.assertNotIn("lftc", self.decode("av=off")[0])

    def test_first_time_check_scope(self):
        for sa in ("dis", "ott", "fmb", "z3"):
            cfg, rows = vstrat.to_cfg(vstrat.parse(f"{sa}+10_4_lftc=20"), OPTIONS)
            self.assertNotIn("lftc", cfg)
            self.assertEqual(rows[-1][2], "noop" if sa in ("dis", "ott") else "unsup")
        for value in ("-1", "101", "256", "on"):
            cfg, rows = vstrat.to_cfg(vstrat.parse(f"lrs+10_4_lftc={value}"), OPTIONS)
            self.assertNotIn("lftc", cfg)
            self.assertEqual(rows[-1][2], "unsup")
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:lrs=1,lftc=" + value)
        for fields in ("lftc=0", "lrs=0,lftc=50"):
            with self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)

    def test_simulated_instruction_limit(self):
        # LRS.cpp estimates reach against sil in place of i: the lane's wall times sil/i.
        for sil, limit in ((16000, 6107), (64000, 3540), (64000, 32929), (2000, 765), (100, 400)):
            for options in (f"sil={sil}:i={limit}", f"i={limit}:sil={sil}"):
                with self.subTest(options=options):
                    st = vstrat.parse(f"lrs+10_1:50_to=lpo:{options}")
                    cfg, rows = vstrat.to_cfg(st, OPTIONS)
                    self.assertEqual(cfg["lrs_horizon"], round(sil / limit, 4))
                    self.assertEqual([r[2] for r in rows if r[0] == "sil"], ["approx"])
                    spec = vstrat.spec(cfg)
                    self.assertIn(f"lrs_horizon={cfg['lrs_horizon']!r}", spec.split(","))
                    init = vstrat.cinit("check", cfg)
                    self.assertIn(f".lrs_horizon = {cfg['lrs_horizon']!r}f", init)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)
        cfg, _ = vstrat.to_cfg(vstrat.parse("lrs+10_4_sil=8000:sil=0:i=100"), OPTIONS)
        self.assertNotIn("lrs_horizon", cfg)
        for strategy, status in (("lrs+10_4_sil=8000", "unsup"), ("dis+10_4_sil=8000:i=100", "noop"),
                                 ("ott+10_4_sil=8000:i=100", "noop"), ("lrs+10_4_sil=x:i=100", "unsup")):
            cfg, rows = vstrat.to_cfg(vstrat.parse(strategy), OPTIONS)
            self.assertNotIn("lrs_horizon", cfg)
            self.assertEqual([r[2] for r in rows if r[0] == "sil"], [status])
        for fields in ("lrs_horizon=2.5", "lrs=1,lrs_horizon=0", "lrs=1,lrs_horizon=-1"):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)

    def decode(self, options, algorithm="lrs", ratio="4"):
        st = vstrat.parse(f"{algorithm}+10_{ratio}_{options}")
        cfg, rows = vstrat.to_cfg(st, OPTIONS)
        return cfg, [(status, note) for k, _, status, note in rows if k in ("lwlo", "lrd")]

    def test_explicit_controls(self):
        for avatar in ("av=on", "av=off"):
            base, _ = self.decode(avatar)
            for switches, extra in (("lwlo=on", dict(lrs_weight_only=1)),
                                    ("lrd=on", dict(lrs_retroactive=1)),
                                    ("lwlo=on:lrd=on", dict(lrs_weight_only=1, lrs_retroactive=1)),
                                    ("lrd=true:lwlo=true", dict(lrs_weight_only=1, lrs_retroactive=1))):
                with self.subTest(avatar=avatar, switches=switches):
                    cfg, rows = self.decode(f"{switches}:{avatar}")
                    self.assertEqual(cfg, dict(base, lrs_joint=2, lrs_admission=1, **extra))
                    self.assertEqual(len(rows), len(extra))
                    for status, note in rows:
                        self.assertEqual(status, "approx")
                        for scope in ("unsplit", "guard-free", "normalized admission", "goal exemption"):
                            self.assertIn(scope, note)
                    if "lrs_retroactive" in extra:
                        self.assertTrue(any("passive-only" in note for _, note in rows))
                    self.assertEqual(vstrat.env(cfg), {})
                    spec = vstrat.spec(cfg)
                    init = vstrat.cinit("check", cfg)
                    for key, value in dict(lrs_joint=2, lrs_admission=1, **extra).items():
                        self.assertIn(f"{key}={value}", spec.split(","))
                        self.assertIn(f".{key} = {value}", init)
                    self.assertEqual(vstrat.cinit("check", vstrat.from_spec(spec)), init)

    def test_default_and_overrides(self):
        base, _ = self.decode("av=on")
        self.assertNotIn("lrs_", vstrat.spec(base))
        self.assertNotIn("lrs_", vstrat.cinit("base", base))
        for switches in ("lwlo=off:lrd=false", "lwlo=on:lwlo=off", "lrd=on:lrd=off"):
            cfg, rows = self.decode(switches)
            self.assertEqual(cfg, base)
            self.assertTrue(all(status == "same" for status, _ in rows))
        for key in ("lwlo", "lrd"):
            cfg, rows = self.decode(f"{key}=invalid")
            self.assertEqual(cfg, base)
            self.assertEqual(rows[0][0], "unsup")
        cfg, rows = self.decode("lrd=on:s2a=off:plsq=off:lpd=on:s2pl=on")
        self.assertEqual(rows[0][0], "approx")
        self.assertEqual(cfg["lrs_joint"], 2)
        # s2a sets input ages (s2a_formula), which the joint forecast reads.
        for options in ("lwlo=on:lrd=on:s2a=on", "s2a=on:lwlo=on:lrd=on"):
            cfg, rows = self.decode(options)
            self.assertEqual((cfg["lrs_joint"], cfg["s2a_formula"]), (2, 1))
            self.assertEqual([status for status, _ in rows][:2], ["approx", "approx"])

    def test_unsupported_combinations(self):
        flags = "lwlo=on:lrd=on"
        for other in ("lpd=off", "lpd=false", "plsq=on", "slsq=true", "avsq=1", "thsq=on",
                      "anc=known", "acc=on", "aac=none", "amm=off"):
            base, _ = self.decode(other)
            for options in (flags + ":" + other, other + ":" + flags):
                with self.subTest(options=options):
                    cfg, rows = self.decode(options)
                    self.assertEqual(cfg, base)
                    self.assertEqual([status for status, _ in rows], ["unsup", "unsup"])
        for algorithm, ratio in (("dis", "1"), ("ott", "1"), ("fmb", "1"), ("z3", "1"),
                                 ("lrs", "0:1"), ("lrs", "1:0"), ("lrs", "2147483648")):
            cfg, rows = self.decode(flags, algorithm, ratio)
            self.assertEqual(cfg, self.decode("av=on", algorithm, ratio)[0])
            self.assertEqual([status for status, _ in rows], ["unsup", "unsup"])

    def test_manual_modes(self):
        for fields in ("lrs=1,lrs_joint=1,lrs_weight_only=1", "lrs_joint=2,lrs=1",
                       "lrs_joint=1", "lrs_retroactive=1", "lrs_admission=1"):
            vstrat.from_spec("cfg:" + fields)
        for fields in ("lrs_joint=-1", "lrs=1,lrs_joint=3", "lrs_joint=2", "lrs=0,lrs_joint=2",
                       "lrs_weight_only=1,lrs_joint=1", "lrs=1,lrs_weight_only=1",
                       "lrs=1,lrs_joint=0,lrs_weight_only=1", "lrs=1,lrs_joint=2,lrs_weight_only=2",
                       "lrs_admission=-1", "lrs_retroactive=2"):
            with self.subTest(fields=fields), self.assertRaises(ValueError):
                vstrat.from_spec("cfg:" + fields)
        with self.assertRaises(ValueError):
            vstrat.cinit("invalid", dict(vstrat.BASE, lrs_weight_only=1))


if __name__ == "__main__":
    unittest.main()
