"""merge.py OUT RUN[:PATTERN] ...: per-rule verdicts from the WL checks and the provers.

Each RUN contributes only the rules whose ID matches the glob PATTERN (default *);
a later run's WL verdict replaces an earlier one, and a decisive prover answer
(Theorem, CounterSatisfiable) is kept over a Timeout or Crash.

A problem is the rule itself (its name is the rule ID), a grid instance (.gN)
or an int32 edge instance (.eN).  The TPTP files read iconst as the identity,
so the provers decide the unbounded-integer ("Z") reading.
"""
import collections
import csv
import fnmatch
import glob
import os
import sys

out = sys.argv[1]
specs = [(a.split(":", 1) + ["*"])[:2] for a in sys.argv[2:]]
DECISIVE = {"Theorem", "CounterSatisfiable"}


def rows(path):
    with open(path) as f:
        r = csv.reader(f, delimiter="\t")
        head = next(r)
        for line in r:
            yield dict(zip(head, line))


wl = collections.defaultdict(dict)       # problem -> mode -> (status, model)
rule_of = {}
prov = collections.defaultdict(dict)     # problem -> (prover, style) -> status
source = {}
for run, pat in specs:
    for path in sorted(glob.glob(os.path.join(run, "wl-*.tsv"))):
        for r in rows(path):
            if fnmatch.fnmatchcase(r["rule"], pat):
                wl[r["problem"]][r["mode"]] = (r["status"], r["model"])
                rule_of[r["problem"]] = r["rule"]
    if os.path.exists(os.path.join(run, "rules.tsv")):
        for r in rows(os.path.join(run, "rules.tsv")):
            source[r["rule"]] = r["source"]
    if not os.path.exists(os.path.join(run, "manifest.tsv")):
        continue
    man = {r["path"]: r for r in rows(os.path.join(run, "manifest.tsv"))}
    for r in man.values():
        source.setdefault(r["rule"], r["source"])
    for pf in sorted(glob.glob(os.path.join(run, "provers*.tsv"))):
        with open(pf) as f:
            for line in f:
                path, prover, status, secs = line.rstrip("\n").split("\t")
                m = man[path]
                if not fnmatch.fnmatchcase(m["rule"], pat):
                    continue
                key = (prover, m["style"])
                if status in DECISIVE or prov[m["problem"]].get(key) not in DECISIVE:
                    prov[m["problem"]][key] = status
                rule_of[m["problem"]] = m["rule"]

rules = collections.OrderedDict()
for p in sorted(rule_of):
    rules.setdefault(rule_of[p], []).append(p)

# prover answers that contradict a WL decision of the same problem
conflicts = []
for p, ps in prov.items():
    z = wl.get(p, {}).get("Z", ("", ""))[0]
    for key, st in ps.items():
        if st == "Theorem" and z == "Refuted":
            conflicts.append((p, key, st, "WL Z refuted " + wl[p]["Z"][1]))
        if st == "CounterSatisfiable" and z == "Proved":
            conflicts.append((p, key, st, "WL Z proved"))


def kind(p):
    tail = p.rsplit(".", 1)[-1]
    if tail[:1] == "g" and tail[1:].isdigit():
        return "grid"
    if tail[:1] == "e" and tail[1:].isdigit():
        return "edge"
    return "rule"


def verdict(rule, ps):
    """(status, evidence) for a rule."""
    refuted = []
    for p in ps:
        for mode in ("Z", "Bits", "Float"):
            st, model = wl.get(p, {}).get(mode, ("", ""))
            if st == "Refuted":
                refuted.append(f"{mode} {p} {model}")
    if refuted:
        return "refuted", refuted[0]
    base = [p for p in ps if kind(p) == "rule"]
    for p in base:
        who = [f"{pv}/{sty}" for (pv, sty), st in prov.get(p, {}).items() if st == "Theorem"]
        z = wl.get(p, {})
        wlp = [m for m in ("Z", "Bits", "Float") if z.get(m, ("",))[0] == "Proved"]
        if who or wlp:
            return "proved", " ".join(sorted(who) + ["WL " + m for m in wlp])
    grids = [p for p in ps if kind(p) == "grid"]
    if grids and all(any(st == "Theorem" for st in prov.get(p, {}).values())
                     or wl.get(p, {}).get("Z", ("",))[0] == "Proved"
                     or wl.get(p, {}).get("Bits", ("",))[0] == "Proved" for p in grids):
        return "instances", f"{len(grids)} grid instances proved"
    return "unknown", ""


def c_class(ps):
    """thvm only: the C and W readings over every problem of the rule."""
    c = [(p, wl[p]["C"][1]) for p in ps if wl.get(p, {}).get("C", ("",))[0] == "Refuted"]
    w = [(p, wl[p]["W"][1]) for p in ps if wl.get(p, {}).get("W", ("",))[0] == "Refuted"]
    if w:
        return "wrong-int32", f"W {w[0][0]} {w[0][1]}"
    if c:
        return "ub-int32", f"C {c[0][0]} {c[0][1]}"
    if any("C" in wl.get(p, {}) for p in ps):
        return "ok", ""
    return "", ""


with open(out, "w") as f:
    f.write("rule\tsource\tstatus\tevidence\tint32\tint32_evidence\n")
    counts = collections.Counter()
    for rule, ps in rules.items():
        st, ev = verdict(rule, ps)
        ck, cev = c_class(ps) if rule.startswith("th.") else ("", "")
        counts[(rule.split(".")[0], st)] += 1
        if ck:
            counts[("th-int32", ck)] += 1
        f.write("\t".join([rule, source.get(rule, ""), st, ev, ck, cev]) + "\n")

for k in sorted(counts):
    print(k, counts[k])
print("conflicts:", len(conflicts))
for c in conflicts:
    print("  ", c)
