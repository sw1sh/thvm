"""Collect fresh certificates for the refutation claims in a timed sample.

Run separately so printing and checking these proofs cannot affect timed solves.
Each successful check gets an unrelated input as a negative control.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil

import pyarrow as pa
import pyarrow.parquet as pq

from benchmark_sample import ROOT, MEMORY, WALL, run, sample

REFUTATIONS = {"Theorem", "Unsatisfiable", "ContradictoryAxioms"}


def certificate(text):
    start = text.find(b"% SZS output start Proof")
    end = text.rfind(b"% SZS output end Proof")
    if start < 0 or end < start:
        return None
    return text[start:end].partition(b"\n")[2].strip() or None


def check(checker, env, folder, proof):
    path = folder / "proof.p"
    path.write_bytes(proof + b"\n")
    verdict, _, code = run([checker, "--check", "--szs", path], env, folder / "check.log")
    if code != 0 and verdict not in {"ResourceOut", "HardTimeout"}:
        return "Error"
    return verdict


def replay(row, args, env):
    if row["THVMStatus"] not in REFUTATIONS:
        return "-", "-", "-"
    name = row["Problem"]
    folder = args.out / name
    folder.mkdir()
    original = args.tptp / "Problems" / name[:3] / (name + ".p")
    log = folder / "solver.log"
    status, _, _ = run([args.thvm, f"--wall={WALL}", "--proof", original], env, log)
    if status != row["THVMStatus"]:
        return status, "-", "-"
    proof = certificate(log.read_bytes())
    if not proof:
        return status, "NoProof", "-"
    # The in-process solver refers to the source as file('input', ...).
    shutil.copyfile(original, folder / "input")
    verdict = check(args.checker, env, folder, proof)
    if verdict != "VerifiedGood":
        return status, verdict, "-"
    control = folder / "control"
    control.mkdir()
    (control / "input").write_text("fof(control,axiom,unrelated).\n")
    rejection = check(args.checker, env, control, proof)
    return status, verdict, rejection


def check_environment(tptp, profile):
    env = {k: v for k, v in os.environ.items() if not k.startswith("THVM_")}
    env.update(TPTP=str(tptp), THVM_ATP_SCHED_MAX_PAR="1", THVM_ATP_RSS_ABORT_MB=str(MEMORY),
               THVM_PROOFCHECK_STRICT=profile, THVM_PROOFCHECK_ATP="0", THVM_PROOFCHECK_WALL="13",
               THVM_PROOFCHECK_DBG="1", OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", VECLIB_MAXIMUM_THREADS="1")
    return env


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tptp", type=Path)
    parser.add_argument("timed", type=Path, help="directory produced by benchmark_sample.py")
    parser.add_argument("out", type=Path)
    parser.add_argument("--thvm", type=Path, default=ROOT / "bin/tptp_inproc")
    parser.add_argument("--checker", type=Path, default=ROOT / "bin/FindProof")
    args = parser.parse_args()
    args.tptp = args.tptp.resolve()
    data = pq.read_table(args.timed / "tptp_sample_15s.parquet")
    fields = ["Problem", "Domain", "Category", "SPC", "Rating", "Expected"]
    if not data.select(fields).equals(sample().select(fields)):
        raise ValueError("the timed rows do not match the sample")
    settings = json.loads((args.timed / "settings.json").read_text())
    solver = hashlib.sha256(args.thvm.read_bytes()).hexdigest()
    if solver != settings["sha256"][args.thvm.name]:
        raise ValueError("solver binary differs from timed run")
    env = check_environment(args.tptp, "1")
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / "checker.sha256").write_text(hashlib.sha256(args.checker.read_bytes()).hexdigest() + "\n")
    rows = []
    with (args.out / "checks.jsonl").open("x") as f:
        for row in data.to_pylist():
            result = replay(row, args, env)
            rows.append(result)
            print(json.dumps([row["Problem"], *result]), file=f, flush=True)
            if result[2] not in {"-", "Unknown", "VerifiedBad"} or result[1] == "VerifiedBad":
                print("Review", row["Problem"], result, flush=True)
    for field, column in zip(["RepeatStatus", "StrictCheck", "ControlCheck"], zip(*rows)):
        print(field, Counter(column))
        data = data.append_column(field, pa.array(column, type=pa.string()))
    pq.write_table(data, args.out / "tptp_sample_15s.parquet")


if __name__ == "__main__":
    main()
