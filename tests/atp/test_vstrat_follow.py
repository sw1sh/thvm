"""Decode a strategy into a lane that also takes Vampire's order of search."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/casc"))
import vstrat

OPTIONS = vstrat.load_options()


def decode(strategy):
    return vstrat.to_cfg(vstrat.parse(strategy), OPTIONS)[0]


class Follow(unittest.TestCase):
    def test_discount_lane(self):
        cfg = decode("dis+10_1024_plsq=on:drc=off:fgj=on:bd=preordered:fsr=off_10")
        keys = vstrat.spec(vstrat.follow(cfg)).split(",")
        self.assertIn("vorder=2", keys)
        self.assertIn("hyp_assume=1", keys)
        self.assertFalse([k for k in keys if k.startswith("otter_")])
        self.assertNotIn("vorder", vstrat.spec(cfg))

    def test_literal_ordering(self):
        for options, lma in (("bd=all", 1), ("lma=on", 1), ("lma=off", 0)):
            with self.subTest(options=options):
                lane = vstrat.follow(decode(f"lrs+10_1_{options}_10"))
                keys = vstrat.spec(lane).split(",")
                self.assertIn("vq=1", keys)
                self.assertIn(f"lma={lma}", keys)
                self.assertIn(f".lma = {lma}", vstrat.cinit("check", lane))

    def test_vampire_avatar(self):
        keys = vstrat.spec(vstrat.follow(decode("dis+10_1024_bd=preordered_10"))).split(",")
        self.assertIn("avatar=1", keys)
        self.assertIn("vavatar=1", keys)
        self.assertIn("vavatar=1", vstrat.spec(vstrat.follow(decode("lrs+10_1_bd=all_10"))).split(","))
        keys = vstrat.spec(vstrat.follow(decode("dis+10_1024_av=off_10"))).split(",")
        self.assertFalse([k for k in keys if k.startswith(("vavatar", "vav_queue", "add="))])

    def test_new_model_policy(self):
        for options, policy in (("bd=all", 2), ("add=large", 2), ("add=on", 1), ("add=off", 0)):
            with self.subTest(options=options):
                lane = vstrat.follow(decode(f"lrs+10_1_{options}_10"))
                keys = vstrat.spec(lane).split(",")
                self.assertIn("vav_queue=1", keys)
                self.assertIn(f"add={policy}", keys)
                self.assertEqual(vstrat.from_spec(vstrat.spec(lane))["add"], policy)
                self.assertIn(".vav_queue = 1", vstrat.cinit("check", lane))
        with self.assertRaises(ValueError):
            vstrat.from_spec("cfg:avatar=1,vavatar=1,add=2")
        with self.assertRaises(ValueError):
            vstrat.from_spec("cfg:avatar=1,vavatar=1,vav_queue=1")

    def test_preprocessing_passes(self):
        def keys(options):
            return vstrat.spec(vstrat.follow(decode(f"dis+10_1_{options}_10"))).split(",")

        for key in ("unfold_defs=0", "vpp.fde=1", "vpp.updr=1", "vpp.erd=1"):
            self.assertIn(key, keys("bd=all"))
        self.assertIn("der=1", vstrat.spec(decode("dis+10_1_10"))[4:].split(","))
        self.assertFalse([k for k in keys("bd=all") if k == "der=1"])
        self.assertIn("vpp.fde=2", keys("fde=unused"))
        self.assertFalse([k for k in keys("fde=none") if k.startswith("vpp.fde")])
        self.assertIn("vpp.updr=1", keys("fde=none"))
        for option, on, off in (("erd=off", "vpp.erd=1", "erd_off=1"), ("updr=off", "vpp.updr=1", "updr_off=1")):
            self.assertNotIn(on, keys(option))
            self.assertIn(off, keys(option))
            vstrat.from_spec("cfg:" + ",".join(keys(option))[4:])

    def test_clausifier_in_vampires_order(self):
        def keys(options):
            return vstrat.spec(vstrat.follow(decode(f"dis+10_1_{options}_10"))).split(",")

        for key in ("cnf=4", "nm=8"):
            self.assertIn(key, keys("bd=all"))
        for key in ("cnf=4", "nm=2"):
            self.assertIn(key, keys("nm=2"))
        for key in ("cnf=5", "nm=8"):
            self.assertIn(key, keys("newcnf=on"))
        self.assertIn("cnf=3", vstrat.spec(decode("dis+10_1_newcnf=on_10"))[4:].split(","))
        vstrat.from_spec("cfg:" + ",".join(keys("newcnf=on"))[4:])

    def test_selection_10(self):
        self.assertIn("select=28", vstrat.spec(decode("dis+10_1_10"))[4:].split(","))

    def test_otter_simplification_on_otter_and_lrs(self):
        for algorithm in ("ott", "lrs"):
            with self.subTest(algorithm=algorithm):
                keys = vstrat.spec(vstrat.follow(decode(f"{algorithm}+10_1_bd=all_10"))).split(",")
                self.assertIn("otter_fd=2", keys)
                self.assertIn("otter_fsr=1", keys)
        keys = vstrat.spec(vstrat.follow(decode("lrs+10_1_fsr=off_10"))).split(",")
        self.assertIn("otter_fd=2", keys)
        self.assertFalse([k for k in keys if k.startswith("otter_fsr")])

    def test_sine_moves_into_the_preprocessing_port(self):
        cfg = decode("lrs+10_4_tgt=full:ss=included:sgt=8:st=3:sd=2_10")
        self.assertTrue([k for k in vstrat.spec(cfg).split(",") if k.startswith("fsine=")])
        keys = vstrat.spec(vstrat.follow(cfg)).split(",")
        self.assertFalse([k for k in keys if k.startswith("fsine=")])
        for key in ("vpp.ss=2", "vpp.sd=2", "vpp.sgt=8", "vpp.st=3"):
            self.assertIn(key, keys)
        self.assertIn("vpp.ss=1", vstrat.spec(vstrat.follow(decode("dis+10_1_ss=axioms_10"))).split(","))

    def test_vampire_512_names(self):
        def keys(options):
            return vstrat.spec(vstrat.follow(decode(f"lrs+10_1_{options}_10"))).split(",")

        self.assertIn("vpp.ss=1", keys("ss=on:sd=2"))
        for options in ("ss=on:ssat=axiom:sd=2", "ssat=axiom:sd=2:ss=on"):
            self.assertIn("vpp.ss=2", keys(options))
            self.assertIn("vpp.sd=2", keys(options))
        self.assertIn("sos=2", keys("sos=on"))
        for options in ("sos=on:sosts=on", "sosts=on:sos=on"):
            self.assertIn("sos=3", keys(options))
        self.assertFalse([k for k in keys("sosts=on") if k.startswith("sos=") and k != "sos=0"])

    def test_arithmetic(self):
        def keys(options):
            return vstrat.spec(vstrat.follow(decode(f"dis+10_1_{options}_10"))).split(",")

        self.assertIn("smt=2", keys("sas=z3"))
        self.assertFalse([k for k in keys("sas=minisat") if k.startswith("smt=")])
        self.assertIn("ev=4", keys("ev=off"))
        self.assertIn("ev=1", keys("ev=force"))
        self.assertIn("pum=1", keys("pum=on"))
        self.assertFalse([k for k in keys("pum=off") if k.startswith("pum")])
        self.assertIn("sos=4", keys("sos=theory"))
        self.assertIn("sos=5", keys("sos=theory:sosts=on"))
        for options in ("sos=theory:sosts=on:sstl=2", "sstl=2:sos=theory"):
            self.assertIn("sstl=2", keys(options))
            self.assertIn("sos=0", keys(options))
        self.assertIn("sos=4", keys("sos=theory:sstl=0"))
        self.assertFalse([k for k in keys("sos=on:sstl=2") if k.startswith("sstl")])
        self.assertNotIn("smt=2", vstrat.spec(decode("dis+10_1_sas=z3_10")).split(","))

    def test_no_literal_limit(self):
        strategy = decode("dis+10_1_10")
        self.assertIn("max_lits=255", vstrat.spec(vstrat.follow(strategy)).split(","))
        self.assertNotIn("max_lits", vstrat.spec(strategy))
        self.assertIn(".max_lits = 255", vstrat.cinit("check", vstrat.follow(strategy)))

    def test_inputs_split_on_their_entry_turn(self):
        for strategy in ("dis+10_1024_10", "lrs+10_1_10", "lrs+10_1_sac=on_10", "ott+10_1_av=off_10"):
            self.assertIn("split_entry=1", vstrat.spec(vstrat.follow(decode(strategy))).split(","))
        for strategy in ("dis+10_1024_av=off_10", "dis+10_1_sac=on_10"):
            keys = vstrat.spec(vstrat.follow(decode(strategy))).split(",")
            self.assertFalse([k for k in keys if k == "split_entry=1"])

    def test_initializer(self):
        init = vstrat.cinit("check", vstrat.follow(decode("lrs+10_4_tgt=full:ss=included:sgt=8_10")))
        for field in (".vorder = 2", ".hyp_assume = 1", ".otter_fd = 2", ".ss = 2", ".sgt = 8", ".st = 1.0f"):
            self.assertIn(field, init)
        self.assertNotIn("formula_sine", init)

    def test_initializer_from_spec(self):
        spec = vstrat.spec(vstrat.follow(decode("lrs+10_1_ss=axioms:st=1.5:sd=4_10")))
        self.assertIn("vpp.st=1.5", spec.split(","))
        self.assertIn(".st = 1.5f", vstrat.cinit("check", vstrat.from_spec(spec)))

    def test_slot(self):
        def fields(lane):
            return dict(f.split("=", 1) for f in lane.split(","))

        for strategy in ("dis+10_1", "lrs+1011_4:1_tgt=full:ss=axioms:sd=2", "ott-21_1024_sac=on:plsq=on:plsqr=32,1",
                         "dis+1002_16_av=off:fde=none:si=on:rtra=on"):
            with self.subTest(strategy=strategy):
                lane = vstrat.slot(strategy, 700)
                base, _, edits = lane.partition(",")
                self.assertEqual(base, "v-" + strategy[:3])
                got = fields(vstrat.spec(vstrat.follow(decode(vstrat.SLOT_BASES[base] + "_i=700")))[4:])
                got.update(fields(edits) if edits else {})
                text = strategy + (":" if "=" in strategy else "_") + "i=700"
                want = fields(vstrat.spec(vstrat.follow(decode(text)))[4:])
                self.assertEqual({k: v for k, v in got.items() if k in want}, want)
                self.assertEqual({v for k, v in got.items() if k not in want} - {"0"}, set())
        self.assertIsNone(vstrat.slot("fmb+10_1_sil=2000", 700))

    def test_model_finder_unchanged(self):
        cfg = decode("fmb+10_1_fmbas=function_10")
        self.assertEqual(vstrat.follow(cfg), cfg)


if __name__ == "__main__":
    unittest.main()
