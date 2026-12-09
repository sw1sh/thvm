#!/usr/bin/env python3
"""Align the clause creation order of a Vampire run with a thvm run.

  align_new.py VAMPIRE_TRACE THVM_TRACE [--show N] [--json OUT]

VAMPIRE_TRACE: Vampire's stdout under --show_active on --show_new on
(--proof_extra free).  THVM_TRACE: the stderr of a thvm run under
THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 (src/fol/sat.c cnf_trace_given,
cnf_trace_new).

The conclusions of the generating rules (resolution, factoring,
superposition, equality resolution, equality factoring, unit resulting
resolution) are grouped by the activation that produced them.  Activation k
of one trace is compared with activation k of the other: the given clauses
must agree, then their conclusions, rule and canonical clause (align.py's
canon), one by one.  Reported: the activations matched in full (given and
every conclusion), the conclusions matched before the first difference, the
first difference itself, and the plain activation prefix of align.py.
"""
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from align import canon, parse_lit, short, split_clause  # noqa: E402

LINE = re.compile(r"^\[(SA|TG|TN)\] (active|new): (?:(\d+)\. )?(.*)$")

RULES = {
    "resolution": "resolution",
    "resolve": "resolution",
    "factoring": "factoring",
    "factor": "factoring",
    "superposition": "superposition",
    "paramod": "superposition",
    "equality resolution": "equality resolution",
    "reflex": "equality resolution",
    "equality factoring": "equality factoring",
    "eq-factor": "equality factoring",
    "unit resulting resolution": "unit resulting resolution",
    "urr": "unit resulting resolution",
}


def rule_of(inf):
    name = re.split(r"\s\d", inf, maxsplit=1)[0].strip()
    return RULES.get(name, "")


def lits_of(body):
    if body == "$false":
        return []
    return [parse_lit(x) for x in body.split(" | ")]


def read(path):
    """-> list of activations: {canon, inf, new: [(rule, canon, raw, inf)]}."""
    acts = []
    with open(path, errors="replace") as f:
        for line in f:
            m = LINE.match(line.rstrip("\n"))
            if not m:
                continue
            body, _guards, inf, _extras = split_clause(m.group(4))
            if m.group(2) == "active":
                acts.append({"canon": canon(lits_of(body)), "raw": body, "inf": inf, "new": []})
                continue
            r = rule_of(inf)
            if not r or not acts:
                continue
            acts[-1]["new"].append((r, canon(lits_of(body)), body, inf))
    return acts


def main():
    args = sys.argv[1:]
    show = 4
    jout = None
    if "--show" in args:
        k = args.index("--show")
        show = int(args[k + 1])
        del args[k:k + 2]
    if "--json" in args:
        k = args.index("--json")
        jout = args[k + 1]
        del args[k:k + 2]
    v = read(args[0])
    t = read(args[1])
    n = min(len(v), len(t))
    act_prefix = 0
    while act_prefix < n and v[act_prefix]["canon"] == t[act_prefix]["canon"]:
        act_prefix += 1
    full = 0
    created = 0
    div = None
    for k in range(n):
        a, b = v[k], t[k]
        if a["canon"] != b["canon"]:
            div = {"activation": k + 1, "kind": "given", "vampire": a["canon"], "thvm": b["canon"]}
            break
        m = min(len(a["new"]), len(b["new"]))
        j = 0
        while j < m and a["new"][j][:2] == b["new"][j][:2]:
            j += 1
        created += j
        if j < len(a["new"]) or j < len(b["new"]):
            div = {"activation": k + 1, "kind": "conclusion", "index": j + 1,
                   "vampire_given": a["canon"],
                   "vampire": a["new"][j] if j < len(a["new"]) else None,
                   "thvm": b["new"][j] if j < len(b["new"]) else None,
                   "vampire_count": len(a["new"]), "thvm_count": len(b["new"])}
            break
        full += 1
    res = {
        "vampire_activations": len(v),
        "thvm_activations": len(t),
        "activation_prefix": act_prefix,
        "creation_prefix_activations": full,
        "creation_prefix_conclusions": created,
        "divergence": div,
    }
    print("vampire activations %d, thvm activations %d" % (len(v), len(t)))
    print("activation prefix: %d" % act_prefix)
    print("creation order matches through %d activations (%d conclusions)" % (full, created))
    if div is not None and div["kind"] == "given":
        print("first difference: given clause of activation %d" % div["activation"])
        print("  vampire: %s" % short(div["vampire"]))
        print("  thvm:    %s" % short(div["thvm"]))
    elif div is not None:
        k = div["activation"] - 1
        print("first difference: activation %d (%s), conclusion %d of %d (vampire) / %d (thvm)"
              % (div["activation"], short(div["vampire_given"], 80), div["index"],
                 div["vampire_count"], div["thvm_count"]))
        a, b = v[k]["new"], t[k]["new"]
        j0 = div["index"] - 1
        for j in range(max(0, j0 - show), min(max(len(a), len(b)), j0 + show + 1)):
            x = a[j] if j < len(a) else ("", "-", "", "")
            y = b[j] if j < len(b) else ("", "-", "", "")
            mark = "==" if x[:2] == y[:2] else "!="
            print("%4d %s v: %-13s %-60s | t: %-13s %s"
                  % (j + 1, mark, x[0][:13], short(x[1], 60), y[0][:13], short(y[1], 60)))
        bs = set(c[:2] for c in b)
        as_ = set(c[:2] for c in a)
        print("  as sets: vampire-only %d, thvm-only %d, common %d"
              % (len(as_ - bs), len(bs - as_), len(as_ & bs)))
    if jout:
        with open(jout, "w") as f:
            json.dump(res, f, indent=1)


if __name__ == "__main__":
    main()
