#!/usr/bin/env python3
"""Align a Vampire given-clause trace with a thvm one, content-canonically.

  align.py VAMPIRE_TRACE THVM_TRACE [--show N] [--json OUT]
  align.py --input VAMPIRE_TRACE THVM_TRACE [--show N] [--json OUT]

VAMPIRE_TRACE: Vampire's stdout under --show_active on (--proof_extra free adds
the age and weight columns).  THVM_TRACE: the stderr of a thvm run under
THVM_FOL_TRACE_GIVEN=1 (src/fol/sat.c cnf_trace_given).  Both print one
"active: N. <clause> ..." line per activation.

Each clause is canonicalized: each equality side pair and the literals are
sorted by a key that is blind to variable names, then variables are renamed
X0, X1, ... in order of first occurrence.  AVATAR guards, inference
annotations and the selected-literal order are kept as metadata, not content.

Reports the matching prefix, the first divergence with both clauses'
metadata, where each side's divergent clause appears in the other trace,
and the overlap of the two activation sets.

--input compares the clause sets the saturation starts from instead:
Vampire's "[PP] final:" lines (--show_preprocessing on) against thvm's
"[TP] final:" lines (THVM_FOL_TRACE_GIVEN=1, tools/atp_cli/vampire_pp.c),
as multisets, and then both in clause number order.
"""
import itertools
import json
import re
import sys

sys.setrecursionlimit(20000)

LINE = re.compile(r"^\[(SA|TG)\] active: (\d+)\. (.*)$")
FINAL = re.compile(r"^\[(PP|TP)\] final: (\d+)\. (.*)$")


class Parser:
    def __init__(self, s):
        self.s = s
        self.i = 0

    def peek(self):
        return self.s[self.i] if self.i < len(self.s) else ""

    def name(self):
        s, i = self.s, self.i
        if s[i] == "'":
            j = i + 1
            while s[j] != "'":
                j += 2 if s[j] == "\\" else 1
            self.i = j + 1
            return s[i:j + 1]
        j = i
        while j < len(s) and (s[j].isalnum() or s[j] in "_$"):
            j += 1
        if j == i:
            raise ValueError("bad term at %d: %r" % (i, s))
        self.i = j
        return s[i:j]

    def term(self):
        n = self.name()
        if self.peek() == "(":
            self.i += 1
            args = [self.term()]
            while self.peek() == ",":
                self.i += 1
                args.append(self.term())
            assert self.peek() == ")", self.s
            self.i += 1
            return (n, tuple(args))
        if re.fullmatch(r"X\d+", n):
            return ("$var", n)
        return (n, ())


def parse_term(s):
    p = Parser(s.strip())
    t = p.term()
    if p.i != len(p.s):
        raise ValueError("trailing text in %r" % s)
    return t


def parse_lit(s):
    s = s.strip()
    for op, neg in ((" != ", True), (" = ", False)):
        if op in s:
            l, r = s.split(op, 1)
            return (neg, "=", (parse_term(l), parse_term(r)))
    if s.startswith("~"):
        return (True, "p", (parse_term(s[1:]),))
    return (False, "p", (parse_term(s),))


def term_str(t, ren):
    if t[0] == "$var":
        if t[1] not in ren:
            ren[t[1]] = "X%d" % len(ren)
        return ren[t[1]]
    if not t[1]:
        return t[0]
    return t[0] + "(" + ",".join(term_str(a, ren) for a in t[1]) + ")"


def lit_str(lit, ren):
    neg, kind, args = lit
    if kind == "=":
        return term_str(args[0], ren) + (" != " if neg else " = ") + term_str(args[1], ren)
    return ("~" if neg else "") + term_str(args[0], ren)


def lit_local(lit):
    """Variable-blind key of one literal; orients an equality by it."""
    neg, kind, args = lit
    if kind == "=":
        a = lit_str((neg, kind, args), {})
        b = lit_str((neg, kind, (args[1], args[0])), {})
        if b < a:
            return b, (neg, kind, (args[1], args[0]))
        return a, lit
    return lit_str(lit, {}), lit


CANON_VARIANTS = 5040


def canon(lits):
    """The clause up to variable names, literal order and the symmetry of
    equality: literals sorted by their variable-blind key, then the least
    rendering over the orders of equal-key literals and the orientations
    of equalities whose two sides have the same key."""
    if not lits:
        return "$false"
    keyed = sorted((lit_local(l) for l in lits), key=lambda kl: kl[0])
    groups = []
    for k, l in keyed:
        if groups and groups[-1][0] == k:
            groups[-1][1].append(l)
        else:
            groups.append((k, [l]))
    choices = []
    total = 1
    for k, ls in groups:
        flips = []
        for l in ls:
            neg, kind, args = l
            alt = (neg, kind, (args[1], args[0])) if kind == "=" else None
            flips.append([l, alt] if alt is not None and lit_str(alt, {}) == k else [l])
        orders = list(itertools.permutations(range(len(ls)))) if len(ls) <= 7 else [tuple(range(len(ls)))]
        n = len(orders)
        for f in flips:
            n *= len(f)
        choices.append((orders, flips))
        total *= n
    if total == 1 or total > CANON_VARIANTS:
        ren = {}
        return " | ".join(lit_str(l, ren) for _, l in keyed)

    def group_variants(orders, flips):
        for order in orders:
            for picks in itertools.product(*(flips[i] for i in order)):
                yield picks

    best = None
    for combo in itertools.product(*(list(group_variants(o, f)) for o, f in choices)):
        ren = {}
        txt = " | ".join(lit_str(l, ren) for picks in combo for l in picks)
        if best is None or txt < best:
            best = txt
    return best


def split_clause(body):
    """body after 'N. ' -> (literal text, guards, inference, extras)."""
    extras = ""
    m = re.search(r" \{([^{}]*)\}\s*$", body)
    if m:
        extras = m.group(1)
        body = body[:m.start()]
    inf = ""
    k = body.rfind(" [")
    if k >= 0 and body.rstrip().endswith("]"):
        inf = body[k + 2:body.rstrip().rfind("]")]
        body = body[:k]
    guards = ""
    k = body.rfind(" <- (")
    if k >= 0:
        guards = body[k + 5:].rstrip().rstrip(")")
        body = body[:k]
    body = body.strip()
    if body.startswith("!["):
        body = body[body.index("]: ") + 3:]
    return body, guards, inf, extras


def parse_extras(x):
    d = {}
    for kv in x.split(","):
        if ":" in kv:
            k, v = kv.split(":", 1)
            d[k.strip()] = v.strip()
    return d


def read_trace(path, pattern=LINE):
    """The activations of the trace's last saturation run: thvm numbers its
    activations, and a run that starts over (the SInE cone's retry on the
    whole set, a later schedule attempt) restarts at 1."""
    out = []
    runs = 0
    with open(path, errors="replace") as f:
        for line in f:
            m = pattern.match(line.rstrip("\n"))
            if not m:
                continue
            if m.group(1) == "TG" and m.group(2) == "1":
                out = []
                runs += 1
            body, guards, inf, extras = split_clause(m.group(3))
            if body == "$false":
                lits = []
            else:
                lits = [parse_lit(x) for x in body.split(" | ")]
            ex = parse_extras(extras)
            nsel = int(ex.get("nSel", "0") or 0)
            out.append({
                "n": int(m.group(2)),
                "lits": lits,
                "canon": canon(lits),
                "sel": canon(lits[:nsel]) if nsel else "",
                "raw": body,
                "guards": guards,
                "inf": inf,
                "extra": ex,
            })
    if runs > 1:
        print(f"{path}: {runs} saturation runs, aligning the last", file=sys.stderr)
    return out


def first_index(seq, key, start=0):
    for i in range(start, len(seq)):
        if seq[i]["canon"] == key:
            return i
    return -1


def short(s, n=160):
    return s if len(s) <= n else s[:n - 3] + "..."


def dedup_canon(lits):
    """canon of the clause with its repeated literals dropped (Vampire's
    preprocessed clauses can repeat one; thvm's insertion merges them)."""
    seen = {}
    for neg, kind, args in lits:
        key = (neg, kind, tuple(sorted(args, key=repr)) if kind == "=" else args)
        seen.setdefault(key, (neg, kind, args))
    return canon(list(seen.values()))


def compare_inputs(v, t, show, jout):
    from collections import Counter
    for c in v + t:
        c["canon"] = dedup_canon(c["lits"])
    cv = Counter(c["canon"] for c in v)
    ct = Counter(c["canon"] for c in t)
    common = sum((cv & ct).values())
    vonly = cv - ct
    tonly = ct - cv
    vs = [c["canon"] for c in sorted(v, key=lambda c: c["n"])]
    ts = [c["canon"] for c in sorted(t, key=lambda c: c["n"])]
    p = 0
    while p < min(len(vs), len(ts)) and vs[p] == ts[p]:
        p += 1
    res = {
        "vampire_clauses": len(v),
        "thvm_clauses": len(t),
        "common": common,
        "vampire_only": sum(vonly.values()),
        "thvm_only": sum(tonly.values()),
        "equal_sets": not vonly and not tonly,
        "number_order_prefix": p,
    }
    print("vampire %d clauses, thvm %d clauses, %d in common" % (len(v), len(t), common))
    print("clause sets %s" % ("equal" if res["equal_sets"] else "differ"))
    print("in clause number order: equal over the first %d" % p)
    for name, d in (("vampire-only", vonly), ("thvm-only", tonly)):
        for k, (c, n) in enumerate(sorted(d.items())):
            if k >= show:
                print("  %s: ... %d more" % (name, len(d) - show))
                break
            print("  %s%s: %s" % (name, " x%d" % n if n > 1 else "", short(c)))
    if p < min(len(vs), len(ts)):
        print("  first number-order difference at %d: vampire %s | thvm %s"
              % (p + 1, short(vs[p], 70), short(ts[p], 70)))
    if jout:
        res["vampire_only_clauses"] = sorted(vonly)
        res["thvm_only_clauses"] = sorted(tonly)
        with open(jout, "w") as f:
            json.dump(res, f, indent=1)


def main():
    args = sys.argv[1:]
    inputs = "--input" in args
    if inputs:
        args.remove("--input")
    show = 5
    jout = None
    if "--show" in args:
        k = args.index("--show")
        show = int(args[k + 1])
        del args[k:k + 2]
    if "--json" in args:
        k = args.index("--json")
        jout = args[k + 1]
        del args[k:k + 2]
    if inputs:
        compare_inputs(read_trace(args[0], FINAL), read_trace(args[1], FINAL), show, jout)
        return
    v = read_trace(args[0])
    t = read_trace(args[1])
    n = min(len(v), len(t))
    p = 0
    while p < n and v[p]["canon"] == t[p]["canon"]:
        p += 1
    # Permutation prefix: the longest prefix over which both traces activated
    # the same multiset of clauses, order aside (tie-break order is where the
    # two provers' clause numbering differs).
    pp = 0
    diff = {}
    for i in range(n):
        for key, d in ((v[i]["canon"], 1), (t[i]["canon"], -1)):
            diff[key] = diff.get(key, 0) + d
            if diff[key] == 0:
                del diff[key]
        if not diff:
            pp = i + 1
    first_n = set(c["canon"] for c in t[:len(v)])
    vs = set(c["canon"] for c in v)
    ts = set(c["canon"] for c in t)
    sel_mismatch = [i for i in range(p) if v[i]["sel"] and t[i]["sel"] and v[i]["sel"] != t[i]["sel"]]
    res = {
        "vampire_activations": len(v),
        "thvm_activations": len(t),
        "prefix": p,
        "permutation_prefix": pp,
        "vampire_set_in_thvm_first_n": len(set(c["canon"] for c in v) & first_n),
        "selection_mismatches_in_prefix": len(sel_mismatch),
        "common_clauses": len(vs & ts),
        "vampire_only": len(vs - ts),
        "thvm_only": len(ts - vs),
    }
    print("vampire activations %d, thvm activations %d" % (len(v), len(t)))
    print("matching prefix: %d (as a multiset, order aside: %d)" % (p, pp))
    print("of vampire's %d activated clauses, thvm activated %d within its first %d"
          % (len(vs), res["vampire_set_in_thvm_first_n"], len(v)))
    print("activated by both: %d distinct clauses (vampire-only %d, thvm-only %d)"
          % (res["common_clauses"], res["vampire_only"], res["thvm_only"]))
    if sel_mismatch:
        i = sel_mismatch[0]
        print("selection differs inside the prefix at %d: vampire selects %r, thvm %r"
              % (i + 1, v[i]["sel"], t[i]["sel"]))
    if p < n:
        a, b = v[p], t[p]
        ja = first_index(t, a["canon"])
        jb = first_index(v, b["canon"])
        print("first divergence at activation %d:" % (p + 1))
        print("  vampire: %s" % short(a["canon"]))
        print("           [%s] <- (%s) {%s}" % (a["inf"], a["guards"], ",".join("%s:%s" % kv for kv in a["extra"].items())))
        print("           in thvm at activation %s" % (ja + 1 if ja >= 0 else "never"))
        print("  thvm:    %s" % short(b["canon"]))
        print("           [%s] <- (%s) {%s}" % (b["inf"], b["guards"], ",".join("%s:%s" % kv for kv in b["extra"].items())))
        print("           in vampire at activation %s" % (jb + 1 if jb >= 0 else "never"))
        res["divergence"] = {"vampire": a, "thvm": b, "vampire_clause_in_thvm": ja + 1,
                             "thvm_clause_in_vampire": jb + 1}
    for i in range(max(0, p - show), min(n, p + show)):
        mark = "==" if v[i]["canon"] == t[i]["canon"] else "!="
        print("%4d %s v: %-70s | t: %s" % (i + 1, mark, short(v[i]["canon"], 70), short(t[i]["canon"], 70)))
    if jout:
        with open(jout, "w") as f:
            json.dump(res, f, indent=1)


if __name__ == "__main__":
    main()
