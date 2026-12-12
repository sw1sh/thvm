"""Reproduce the seven individual strategy experiments in the CASC tutorial.

These settings were chosen after looking at the results. They are unsuitable
for measuring portfolio performance. Never write into a timing directory.
"""
import argparse
import csv
import json
from pathlib import Path
import re

import pyarrow.parquet as pq

from benchmark_sample import ROOT, SOLVED, SZS, WALL, run
from replay_sample import certificate, check_environment
from recheck_sample import check_controls, check_pair, digest
import swv953_model


def read_settings():
    with Path(__file__).with_name("sample_strategies.tsv").open() as f:
        return list(csv.DictReader(f, delimiter="\t"))


def targets(rows, settings):
    results = {r["Problem"]: r["VampireStatus"] for r in rows
               if r["VampireStatus"] in SOLVED and r["THVMStatus"] not in SOLVED}
    if len(settings) != 7 or len(results) != 7 or {s["Problem"] for s in settings} != results.keys():
        raise ValueError("the strategies must cover each Vampire-only problem exactly once")
    for s in settings:
        if not (1 <= int(s["Seconds"]) <= WALL and s["TraceGiven"] in {"0", "1"} and
                (s["MaxSteps"] == "-" or int(s["MaxSteps"]) > 0) and
                (s["Lane"].startswith("cfg:") or s["Lane"] == "horn-wm")):
            raise ValueError(f"invalid limits or strategy for {s['Problem']}")
    return results


def effort(log):
    counts = re.findall(r"^tptp completion wm: (\d+) selections,", log, re.M)
    if counts:
        unit = "selections"
    else:
        unit = "steps"
        counts = re.findall(r"^tptp lane .* steps (\d+) r=", log, re.M)
    if len(counts) != 1:
        raise ValueError("expected one strategy trace")
    return unit, int(counts[0])


def experiment(args, setting, env, expected):
    name = setting["Problem"]
    source = (args.tptp / "Problems" / name[:3] / (name + ".p")).read_bytes()
    folder = args.out / name
    folder.mkdir()
    original = folder / "input"
    original.write_bytes(source)
    solver = dict(env, THVM_TPTP_LANE=setting["Lane"], THVM_TPTP_TRACE="1",
                  THVM_FOL_TRACE_GIVEN=setting["TraceGiven"])
    if setting["MaxSteps"] != "-":
        solver["THVM_ATP_FOF_SAT"] = setting["MaxSteps"]
    log = folder / "solver.log"
    status, elapsed, code = run([args.thvm, "--proof", "--wall=" + setting["Seconds"], original],
                                solver, log)
    data = log.read_bytes()
    text = data.decode(errors="replace")
    row = dict(setting, InputSHA256=digest(source), Status=status, SecondsUsed=elapsed, Exit=code)
    if code or status != expected or SZS.findall(text) != [status]:
        row["Check"] = "Review"
        return row
    row["Unit"], row["Count"] = effort(text)
    if name == "SWV953-1":
        swv953_model.verify(source.decode("ascii"), folder / "model.smt2")
        row["Check"] = "IndependentModel"
        return row
    block = certificate(data)
    if not block:
        raise ValueError(f"{name} has no certificate")
    proof = block + b"\n"
    row["ProofSHA256"] = digest(proof)
    row["Records"] = len(re.findall(rb"^(?:cnf|fof|tff|thf)\(", proof, re.M))
    row["Check"] = check_pair(args.checker, env, folder / "original", source, proof)
    if row["Check"] == "VerifiedGood":
        row["ChangedInputCheck"], row["ChangedRuleCheck"] = check_controls(
            args.checker, env, folder, name, source, proof)
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tptp", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--thvm", type=Path, default=ROOT / "bin/tptp_inproc")
    parser.add_argument("--checker", type=Path, default=ROOT / "bin/FindProof")
    args = parser.parse_args()
    args.tptp = args.tptp.resolve()
    data = pq.read_table(ROOT / "wl/THVMLink/Assets/tptp_sample_15s.parquet")
    settings = read_settings()
    expected = targets(data.to_pylist(), settings)
    env = check_environment(args.tptp, "native")
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / "engines.sha256").write_text(
        "".join(f"{digest(p.read_bytes())}  {p}\n" for p in (args.thvm, args.checker)))
    failed = []
    with (args.out / "results.jsonl").open("x") as f:
        for setting in settings:
            name = setting["Problem"]
            row = experiment(args, setting, env, expected[name])
            print(json.dumps(row), file=f, flush=True)
            print(name, row["Status"], row["Check"], row.get("Count", "-"), row.get("Unit", ""),
                  row.get("Records", "-"), "records", flush=True)
            if row["Check"] not in {"VerifiedGood", "IndependentModel"}:
                failed.append(name)
    if failed:
        raise SystemExit("Review " + ", ".join(failed))


if __name__ == "__main__":
    main()
