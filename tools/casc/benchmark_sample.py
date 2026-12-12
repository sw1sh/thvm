"""Reproduce the 15-second paired TPTP sample in the CASC tutorial.

Build bin/tptp_inproc, put Vampire 5.0.1 on PATH, then run
  uv run --with pyarrow python tools/casc/benchmark_sample.py TPTP-v10.0.0 out
Use a new output directory. Raw output and partial results survive interruptions.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import signal
import subprocess
import time
import threading

import pyarrow as pa
import pyarrow.parquet as pq

ROOT = Path(__file__).resolve().parents[2]
SAMPLE = ROOT / "wl/THVMLink/Assets/casc_120s.parquet"
WALL = 15
MEMORY = 1400
SOLVED = {"Theorem", "Unsatisfiable", "ContradictoryAxioms", "Satisfiable", "CounterSatisfiable"}
SZS = re.compile(r"^%[ \t]*SZS[ \t]+status[ \t]+([a-zA-Z]+)\b", re.M)


def check_sample(rows):
    groups = "CNF FNT FOF SAT TF0 TF1 TFA THF TXF UEQ".split()
    if Counter(row["Category"] for row in rows) != Counter({k: 30 for k in groups}):
        raise ValueError("expected 30 problems in each of ten categories")
    names = {row["Problem"] for row in rows}
    if len(names) != 300 or not all(re.fullmatch(r"[A-Z]{3}\d{3}[+_^=-]\d+(\.\d+)?", n) for n in names):
        raise ValueError("expected 300 distinct TPTP problem names")


def sample():
    data = pq.read_table(SAMPLE).sort_by([("Problem", "ascending")])
    check_sample(data.to_pylist())
    return data


def order(index):
    return ["THVM", "Vampire"] if index % 2 == 0 else ["Vampire", "THVM"]


def mode(category):
    if category in {"FNT", "SAT"}:
        return ["--mode", "portfolio", "--schedule", "casc_sat"]
    return ["--mode", "casc"]


def verdict(output, code):
    statuses = set(SZS.findall(output))
    if not statuses:
        return "Error" if code else "Unknown"
    if len(statuses) != 1 or code < 0 or (code and statuses & SOLVED):
        return "Error"
    return statuses.pop()


def group_kb(pgid):
    lines = subprocess.check_output(["ps", "-A", "-o", "pgid=,rss="], text=True, timeout=3)
    rows = (line.split() for line in lines.splitlines())
    return sum(int(kb) for group, kb in rows if int(group) == pgid)


def run(command, env, log):
    done = threading.Event()
    guard = None

    def stop():
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass

    def monitor():
        nonlocal guard
        while not done.wait(0.2):
            try:
                if time.monotonic() - start > WALL + 5:
                    guard = "HardTimeout"
                elif group_kb(p.pid) > MEMORY * 1024:
                    guard = "ResourceOut"
            except (OSError, ValueError, subprocess.SubprocessError):
                guard = "GuardError"
            if guard:
                stop()
                return

    with log.open("xb") as f:
        start = time.monotonic()
        p = subprocess.Popen(command, env=env, stdin=subprocess.DEVNULL, stdout=f,
                             stderr=subprocess.STDOUT, start_new_session=True)
        watcher = threading.Thread(target=monitor)
        watcher.start()
        try:
            p.wait()
        finally:
            elapsed = time.monotonic() - start
            done.set()
            watcher.join()
            if p.poll() is None:
                stop()
                p.wait()
    if guard == "GuardError":
        raise RuntimeError("could not measure the solver's process group")
    status = guard or verdict(log.read_text(errors="replace"), p.returncode)
    if guard:
        print(f"{guard} guard fired for {log.name}", flush=True)
    return status, round(elapsed, 6), p.returncode


def export(data, pairs, out):
    if [r["Problem"] for r in pairs] != data.column("Problem").to_pylist():
        raise ValueError("incomplete or misaligned sample")
    # Keep only problem metadata from the 120-second sample.
    fresh = data.select(["Problem", "Domain", "Category", "SPC", "Rating", "Expected"])
    for solver in order(0):
        for suffix, dtype in [("Status", pa.string()), ("Time", pa.float64()), ("Exit", pa.int32())]:
            key = solver + suffix
            fresh = fresh.append_column(key, pa.array([r[key] for r in pairs], type=dtype))
    pq.write_table(fresh, out)
    if not pq.read_table(out).equals(fresh):
        raise ValueError("failed Parquet round trip")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tptp", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--thvm", type=Path, default=ROOT / "bin/tptp_inproc")
    parser.add_argument("--vampire", default="vampire")
    args = parser.parse_args()
    base = args.tptp.resolve()
    data = sample()
    rows = data.to_pylist()
    paths = [base / "Problems" / r["Domain"] / (r["Problem"] + ".p") for r in rows]
    for path in paths:
        if not path.is_file():
            raise FileNotFoundError(path)
    if not (base / "Axioms").is_dir():
        raise FileNotFoundError(base / "Axioms")
    binaries = {"THVM": args.thvm.resolve(), "Vampire": Path(shutil.which(args.vampire) or args.vampire).resolve()}
    version = subprocess.check_output([binaries["Vampire"], "--version"], text=True, timeout=5)
    env = {k: v for k, v in os.environ.items() if not k.startswith("THVM_")}
    env.update(TPTP=str(base), THVM_ATP_SCHED_MAX_PAR="1", THVM_ATP_RSS_ABORT_MB=str(MEMORY),
               OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", VECLIB_MAXIMUM_THREADS="1")
    info = {"system": platform.platform(), "vampire": version, "seconds": WALL, "memory": MEMORY,
            "sha256": {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                       for p in [SAMPLE, *binaries.values(), Path(__file__)]}}
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / "settings.json").write_text(json.dumps(info, indent=2) + "\n")
    pairs = []
    with (args.out / "results.jsonl").open("x") as f:
        for i, (row, path) in enumerate(zip(rows, paths)):
            name = row["Problem"]
            cmds = {
                "THVM": [binaries["THVM"], f"--wall={WALL}", path],
                "Vampire": [binaries["Vampire"], *mode(row["Category"]), "--cores", "1",
                            "--memory_limit", str(MEMORY), "-t", str(WALL), "--include", base, "--proof", "off", path],
            }
            result = {"Problem": name}
            for solver in order(i):
                outcome = run(cmds[solver], env, args.out / f"{name}.{solver}.log")
                result.update(zip([solver + k for k in ("Status", "Time", "Exit")], outcome))
            pairs.append(result)
            print(json.dumps(result), file=f, flush=True)
            if len(pairs) % 25 == 0:
                print(f"{len(pairs)}/{len(rows)} pairs", flush=True)
    export(data, pairs, args.out / "tptp_sample_15s.parquet")


if __name__ == "__main__":
    main()
