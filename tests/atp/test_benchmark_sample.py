"""Run with uv run --with pyarrow python tests/atp/test_benchmark_sample.py."""
import importlib.util
from collections import Counter
import math
import sys
import tempfile
import unittest
from pathlib import Path

if importlib.util.find_spec("pyarrow") is None:
    raise unittest.SkipTest("Parquet benchmark tests require pyarrow")

import pyarrow.parquet as pq

base = Path(__file__).resolve().parents[2]
assets = base / "wl/THVMLink/Assets"
sys.path.insert(0, str(base / "tools/casc"))
import benchmark_sample as bench
import replay_sample as replay


class BenchmarkTest(unittest.TestCase):
    def test_single_verdict(self):
        for text, code, verdict in [
            ("% SZS status Theorem for p", 0, "Theorem"),
            ("% SZS status Timeout for p", 1, "Timeout"),
            ("% SZS status Theorem for p", -9, "Error"),
            ("% SZS status Theorem for p", 1, "Error"),
            ("% SZS status Theorem\n% SZS status Satisfiable", 0, "Error"),
            ("noise % SZS status Theorem for p", 0, "Unknown"),
            ("", 1, "Error"),
        ]:
            self.assertEqual(bench.verdict(text, code), verdict)

    def test_proof_output(self):
        proof = b"% SZS output start Proof for input\ncnf(f,axiom,p).\n% SZS output end Proof for input"
        self.assertEqual(replay.certificate(proof), b"cnf(f,axiom,p).")
        self.assertEqual(replay.certificate(b"% SZS output start Proof for file\n" + proof +
                                            b"\n% SZS output end Proof for file"), proof)
        self.assertIsNone(replay.certificate(b"% SZS output start Proof for input\ncnf(f,axiom,p)."))
        self.assertIsNone(replay.certificate(b"% SZS status Theorem for input\n"))

    def test_pairing(self):
        data = bench.sample()
        rows = data.to_pylist()
        self.assertEqual(len(rows), 300)
        self.assertEqual(bench.order(0), bench.order(1)[::-1])
        self.assertEqual(bench.order(0), bench.order(2))
        self.assertIn("casc_sat", bench.mode("FNT"))
        self.assertIn("casc_sat", bench.mode("SAT"))
        self.assertEqual(bench.mode("THF"), ["--mode", "casc"])
        self.assertEqual(bench.mode("TF0"), ["--mode", "casc"])
        for bad in [rows[:-1], [rows[1], *rows[1:]], [dict(rows[0], Category="Other"), *rows[1:]]]:
            with self.assertRaises(ValueError):
                bench.check_sample(bad)

    def test_incomplete_pairs(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "paired.parquet"
            with self.assertRaises(ValueError):
                bench.export(bench.sample(), [], out)
            self.assertFalse(out.exists())


def table(key):
    return pq.read_table(assets / f"{key}.parquet").to_pylist()


class TutorialData(unittest.TestCase):
    def test_outcomes(self):
        for key, n, thvm, vampire, both in [
            ("casc_15s", 9824, 7244, 6487, 5852),
            ("tptp_results", 27053, 14921, 14865, 12778),
            ("casc_120s", 300, 250, 247, 225),
            ("tptp_sample_15s", 300, 260, 239, 232),
        ]:
            with self.subTest(key=key):
                rows = table(key)
                self.assertEqual(len(rows), n)
                self.assertEqual(len({r["Problem"] for r in rows}), n)
                sets = []
                for solver in ("THVM", "Vampire"):
                    solved = [r for r in rows if r[solver + "Status"] in bench.SOLVED]
                    self.assertTrue(all(0 <= r[solver + "Time"] < math.inf for r in solved))
                    sets.append({r["Problem"] for r in solved})
                a, b = sets
                self.assertEqual((len(a), len(b), len(a & b)), (thvm, vampire, both))
                models = {"Satisfiable", "CounterSatisfiable"}
                shared = a & b
                opposed = [r["Problem"] for r in rows if r["Problem"] in shared and
                           (r["THVMStatus"] in models) != (r["VampireStatus"] in models)]
                self.assertEqual(opposed, [])

    def test_sample_metadata(self):
        rows = table("tptp_sample_15s")
        bench.check_sample(rows)
        fields = ["Problem", "Domain", "Category", "SPC", "Rating", "Expected"]
        original = bench.sample().select(fields)
        actual = pq.read_table(assets / "tptp_sample_15s.parquet", columns=fields)
        self.assertTrue(original.equals(actual))
        for r in rows:
            for solver in ("THVM", "Vampire"):
                if r[solver + "Status"] in bench.SOLVED:
                    self.assertEqual(r[solver + "Exit"], 0)

    def test_strict_check_coverage(self):
        rows = table("tptp_sample_15s")
        self.assertEqual(Counter(r["StrictCheck"] for r in rows), {'VerifiedGood': 70, 'Unknown': 119, '-': 111})
        for r in rows:
            self.assertEqual(r["RepeatStatus"] != "-", r["THVMStatus"] in replay.REFUTATIONS)
            if r["StrictCheck"] != "-":
                self.assertEqual(r["RepeatStatus"], r["THVMStatus"])
            if r["StrictCheck"] == "VerifiedGood":
                self.assertIn(r["ControlCheck"], {"Unknown", "VerifiedBad"})
            else:
                self.assertEqual(r["ControlCheck"], "-")

    def test_paired_results(self):
        rows = table("tptp_sample_15s")
        self.assertEqual(Counter(r["ControlCheck"] for r in rows),
                         {"VerifiedBad": 69, "Unknown": 1, "-": 230})
        self.assertEqual(Counter(r["RepeatStatus"] for r in rows),
                         {"Theorem": 139, "Unsatisfiable": 50, "-": 111})
        self.assertEqual(Counter(r["Category"] for r in rows if r["StrictCheck"] == "Unknown"),
                         {"TF0": 17, "TF1": 26, "TFA": 24, "THF": 20, "TXF": 27, "CNF": 1, "FOF": 1, "UEQ": 3})
        self.assertEqual({r["Problem"] for r in rows if r["VampireStatus"] in bench.SOLVED and
                          r["THVMStatus"] not in bench.SOLVED},
                         {"ALG412-1", "COM290_1", "ITP267_4", "ITP397_1", "LCL093-1", "SWV953-1", "SWW603_2"})
        for solver, counts in [("THVM", [185, 240, 260]), ("Vampire", [203, 229, 239])]:
            solved = [r for r in rows if r[solver + "Status"] in bench.SOLVED]
            self.assertEqual([sum(r[solver + "Time"] <= t for r in solved) for t in (1, 5, 15)], counts)
            self.assertTrue(all((r["Expected"] in replay.REFUTATIONS) ==
                                (r[solver + "Status"] in replay.REFUTATIONS) for r in solved))

    def test_history(self):
        rows = table("casc_15s")
        change = Counter((r["PreviousTHVMStatus"] in bench.SOLVED, r["THVMStatus"] in bench.SOLVED)
                         for r in rows)
        self.assertEqual(change, {(True, True): 6692, (False, False): 2535,
                                  (False, True): 552, (True, False): 45})
        self.assertEqual(Counter(r["THVMCheck"] for r in rows),
                         {"VerifiedGood": 5029, "Unknown": 913, "-": 3882})
        for row in rows:
            self.assertEqual(row["THVMCheck"] != "-", row["THVMStatus"] in {"Theorem", "Unsatisfiable"})

    def test_membership(self):
        editions = table("casc_editions")
        rows = table("casc_15s")
        names = {r["Problem"] for r in rows}
        self.assertEqual(len({r["Problem"] for r in editions} - names), 945)
        self.assertEqual(len({(r["Year"], r["Problem"]) for r in editions if r["Problem"] in names}), 29726)
        actual = {(r["Problem"], r["Division"]) for r in editions}
        self.assertTrue(all((r["Problem"], r["ReferenceDivision"]) in actual for r in rows))


if __name__ == "__main__":
    unittest.main()
