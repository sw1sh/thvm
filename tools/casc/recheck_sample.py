"""Check the retained TPTP certificates with a second build, without rerunning search.

Use the output of replay_sample.py as the checked directory. The derived
table preserves all earlier times, solver answers, and checker results.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re

import pyarrow as pa
import pyarrow.parquet as pq

from benchmark_sample import ROOT, SZS, run, sample
from replay_sample import REFUTATIONS, certificate, check_environment

FIELDS = ["NativeCheck", "ChangedInputCheck", "ChangedRuleCheck", "InputSHA256", "ProofSHA256"]
REFUSED = {"Unknown", "VerifiedBad"}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def saved_pair(folder, source, status):
    if (folder / "input").read_bytes() != source:
        raise ValueError(f"{folder} differs from the original TPTP input")
    log = (folder / "solver.log").read_bytes()
    block = certificate(log)
    proof = (folder / "proof.p").read_bytes()
    if not block or block + b"\n" != proof or SZS.findall(log.decode(errors="replace")) != [status]:
        raise ValueError(f"{folder} does not match the saved solver log")
    return proof


def unknown_rule(proof):
    altered = re.sub(rb"\binference\(\s*[a-zA-Z0-9_]+", b"inference(unsupported_inference", proof, count=1)
    if altered == proof:
        raise ValueError("no inference was changed")
    return altered


def require_refusal(name, kind, verdict):
    if verdict not in REFUSED:
        raise ValueError(f"{name} {kind} control returned {verdict}")


def check_pair(checker, env, folder, source, proof):
    folder.mkdir()
    (folder / "input").write_bytes(source)
    path = folder / "proof.p"
    path.write_bytes(proof)
    log = folder / "check.log"
    verdict, _, code = run([checker, "--check", "--szs", path], env, log)
    if (code or verdict not in REFUSED | {"VerifiedGood"} or
            SZS.findall(log.read_text(errors="replace")) != [verdict]):
        raise ValueError(f"checker failed for {folder} ({verdict}, exit {code})")
    return verdict


def check_controls(checker, env, folder, name, source, proof):
    changed_input = check_pair(checker, env, folder / "wrongfile",
                               b"fof(control,axiom,unrelated).\n", proof)
    require_refusal(name, "input", changed_input)
    changed_rule = check_pair(checker, env, folder / "wrongrule", source, unknown_rule(proof))
    require_refusal(name, "rule", changed_rule)
    return changed_input, changed_rule


def recheck(row, args, env):
    if row["StrictCheck"] == "-":
        return ["-"] * len(FIELDS)
    name = row["Problem"]
    if row["RepeatStatus"] not in REFUTATIONS or row["RepeatStatus"] != row["THVMStatus"]:
        raise ValueError(f"{name} has no matching refutation")
    folder = args.out / name
    source = (args.tptp / "Problems" / name[:3] / (name + ".p")).read_bytes()
    proof = saved_pair(args.checked / name, source, row["RepeatStatus"])
    result = check_pair(args.checker, env, folder, source, proof)
    changed_input = changed_rule = "-"
    if result == "VerifiedGood":
        changed_input, changed_rule = check_controls(args.checker, env, folder, name, source, proof)
    elif row["StrictCheck"] == "VerifiedGood" or result == "VerifiedBad":
        print("Review", name, row["StrictCheck"], "->", result, flush=True)
    return [result, changed_input, changed_rule, digest(source), digest(proof)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tptp", type=Path)
    parser.add_argument("checked", type=Path, help="directory produced by replay_sample.py")
    parser.add_argument("out", type=Path)
    parser.add_argument("--checker", type=Path, default=ROOT / "bin/FindProof")
    args = parser.parse_args()
    args.tptp = args.tptp.resolve()
    data = pq.read_table(args.checked / "tptp_sample_15s.parquet")
    fields = ["Problem", "Domain", "Category", "SPC", "Rating", "Expected"]
    if not data.select(fields).equals(sample().select(fields)) or set(FIELDS) & set(data.column_names):
        raise ValueError("expected the original matched sample and its first replay")
    env = check_environment(args.tptp, "native")
    args.out.mkdir(parents=True, exist_ok=False)
    checker_hash = digest(args.checker.read_bytes())
    (args.out / "checker.sha256").write_text(checker_hash + "\n")
    rows = []
    with (args.out / "checks.jsonl").open("x") as log:
        for row in data.to_pylist():
            result = recheck(row, args, env)
            rows.append(result)
            print(json.dumps([row["Problem"], *result]), file=log, flush=True)
    if checker_hash != digest(args.checker.read_bytes()):
        raise ValueError("checker changed during replay")
    for field, column in zip(FIELDS, zip(*rows)):
        if field.endswith("Check"):
            print(field, Counter(column))
        data = data.append_column(field, pa.array(column, type=pa.string()))
    metadata = dict(data.schema.metadata or {})
    metadata[b"NativeCheckerSHA256"] = checker_hash.encode()
    pq.write_table(data.replace_schema_metadata(metadata), args.out / "tptp_sample_15s.parquet")


if __name__ == "__main__":
    main()
