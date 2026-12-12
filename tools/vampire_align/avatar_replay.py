#!/usr/bin/env python3
"""Extract Vampire's AVATAR SAT clause stream from a --show_splitting trace.

  avatar_replay.py VAMPIRE_TRACE [aac=ground|none] [anc=..] [amm=off] [alpa=true|false] > STREAM
  avatar_replay.py --compare VAMPIRE_TRACE THVM_TRACE [aac=..] [anc=..]

VAMPIRE_TRACE: Vampire's stdout under --show_splitting on.  Each SAT clause
Vampire adds is logged: "split a clause" (the split clause), "proved" (a
branch refutation), "registering a non-splittable".  Component names are
rebuilt as Saturation/Splitter.cpp makes them: components last literal first,
a ground unit takes its atom's var (positive when the literal is), anything
else a fresh var, and with aac=ground a ground unit's complement shares it.
A non-ground component is matched up to variants, as Vampire's component
index retrieves them: the least rendering over literal orders and equation
orientations, variables renamed by first occurrence.

STREAM lines, for tests/atp/test_vsat.c:
  n              no model minimizer (amm=off), first if present
  v N            Vampire vars 1..N exist
  u L            the level of SAT literal L names a component
  p L            suggest the phase making SAT literal L true
  c L1 L2 ...    the SAT clause, literals +v / -v
  m P | M        recomputeModel: the levels added (P) and removed (M), as
                 Vampire prints them (2, ~3), comma-separated

--compare lines the stream up against the AVATAR events of a thvm trace
under THVM_FOL_VAVATAR and THVM_FOL_TRACE_GIVEN ("[TG] split: deps -> names",
"[TG] proved: deps", "[TG] non-splittable: ...", "[TG] recomputeModel: +:"
and "-:"): each SAT clause as a sorted literal set, each model as its two
lists, and reports how many events and models match before the first
difference.
"""
import itertools
import re
import sys

VAR = re.compile(r"\bX\d+\b")
HEAD = re.compile(r"^(\d+)\. (.*)$")


def top_split(s, sep):
    out, depth, cur, i = [], 0, [], 0
    while i < len(s):
        ch = s[i]
        if ch == "'":
            j = s.index("'", i + 1)
            cur.append(s[i:j + 1])
            i = j + 1
            continue
        if ch in "([":
            depth += 1
        elif ch in ")]":
            depth -= 1
        if depth == 0 and s.startswith(sep, i):
            out.append("".join(cur))
            cur = []
            i += len(sep)
            continue
        cur.append(ch)
        i += 1
    out.append("".join(cur))
    return out


def clause_parts(text):
    """(literals, dependence names) of a printed clause 'N. C <- (..) [..] {..}'."""
    m = HEAD.match(text.strip())
    body = m.group(2) if m else text.strip()
    if body.startswith("!["):
        body = body[body.index("]: ") + 3:]
    deps = []
    k = body.find(" <- (")
    if k >= 0:
        end = body.index(")", k)
        deps = [d.strip() for d in body[k + 5:end].split(",") if d.strip()]
        body = body[:k]
    else:
        # the inference annotation " [rule ...]" ends the clause text
        depth, cut = 0, len(body)
        for i, ch in enumerate(body):
            if ch == "'":
                continue
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            elif ch == "[" and depth == 0 and body[i - 1:i] == " ":
                cut = i - 1
                break
        body = body[:cut]
    return top_split(body.strip(), " | "), deps


def lit_parts(lit):
    """(atom key, positive) of a printed literal."""
    lit = lit.strip()
    if lit.startswith("~"):
        return lit[1:], False
    for op, pos in ((" != ", False), (" = ", True)):
        sides = top_split(lit, op)
        if len(sides) == 2:
            return "=(" + ",".join(sorted(sides)) + ")", pos
    return lit, True


def sat_lit(name):
    return -int(name[1:]) if name.startswith("~") else int(name)


def level_lit(level):
    v = level // 2 + 1
    return -v if level & 1 else v


def level_name(level):
    v = level // 2 + 1
    return ("~%d" % v) if level & 1 else str(v)


class Splitter:
    def __init__(self, aac, anc, alpa="none"):
        self.aac, self.anc = aac, anc
        if alpa not in ("none", "true", "false"):
            raise ValueError("polarity replay requires deterministic advice")
        self.alpa = alpa
        self.nvars = 0
        self.atom_var = {}
        self.comp = {}   # component key -> level
        self.out = []

    def key(self, lits):
        if len(lits) == 1 and not VAR.search(lits[0]):
            return ("g",) + lit_parts(lits[0])
        forms = []
        for lit in lits:
            f = {lit}
            for op in (" != ", " = "):
                sides = top_split(lit, op)
                if len(sides) == 2:
                    f.add(sides[1] + op + sides[0])
                    break
            forms.append(sorted(f))
        best = None
        orders = itertools.permutations(range(len(lits))) if len(lits) <= 6 else [range(len(lits))]
        for order in orders:
            for pick in itertools.product(*(forms[i] for i in order)):
                ren = {}
                text = " | ".join(VAR.sub(lambda m: ren.setdefault(m.group(0), "Y%d" % len(ren)), l) for l in pick)
                if best is None or text < best:
                    best = text
        return ("n", best)

    def new_var(self):
        self.nvars += 1
        self.out.append("v %d" % self.nvars)
        return self.nvars

    def name(self, lits):
        k = self.key(lits)
        if k in self.comp:
            return self.comp[k]
        if k[0] == "g":
            atom, pos = k[1], k[2]
            v = self.atom_var.get(atom)
            if v is None:
                v = self.atom_var[atom] = self.new_var()
            level = 2 * (v - 1) + (0 if pos else 1)
            if self.aac:
                self.comp[("g", atom, not pos)] = level ^ 1
                self.out.append("u %d" % level_lit(level ^ 1))
        else:
            level = 2 * (self.new_var() - 1)
        self.comp[k] = level
        self.out.append("u %d" % level_lit(level))
        if self.alpa != "none":
            self.out.append("p %d" % level_lit(level ^ (self.alpa == "false")))
        return level

    def components(self, lits):
        n = len(lits)
        vs = [set(VAR.findall(l)) for l in lits]
        root = list(range(n))

        def find(x):
            while root[x] != x:
                x = root[x]
            return x
        for i in range(n):
            for j in range(i + 1, n):
                if vs[i] & vs[j]:
                    a, b = find(i), find(j)
                    root[max(a, b)] = min(a, b)
        groups = {}
        for i in range(n):
            groups.setdefault(find(i), []).append(lits[i])
        return [groups[r] for r in sorted(groups, reverse=True)]

    def clause(self, lits):
        self.out.append("c " + " ".join(str(l) for l in lits))

    def split(self, text):
        lits, deps = clause_parts(text)
        names = [self.name(c) for c in self.components(lits)]
        self.clause([-sat_lit(d) for d in deps] + [level_lit(l) for l in names])

    def nonsplit(self, text):
        lits, deps = clause_parts(text)
        level = self.name(lits)
        self.clause(sorted([-sat_lit(d) for d in deps] + [level_lit(level)]))

    def proved(self, text):
        names = re.findall(r" <- \(([^)]*)\)", text)
        self.clause([-sat_lit(n.strip()) for n in names])

    def model(self, text):
        m = re.match(r"\+ (.*?)\t - (.*)$", text)
        self.out.append("m %s | %s" % (m.group(1).rstrip(","), m.group(2).strip().rstrip(",")))


def stream(path, opts):
    sp = Splitter(opts.get("aac", "ground") != "none", opts.get("anc", "known"), opts.get("alpa", "none"))
    if opts.get("amm", "on") == "off":
        sp.out.append("n")
    for line in open(path, errors="replace"):
        line = line.rstrip("\n")
        if not line.startswith("[AVATAR] "):
            continue
        rest = line[9:]
        if rest.startswith("split a clause: "):
            sp.split(rest[16:])
        elif rest.startswith("registering a non-splittable: "):
            sp.nonsplit(rest[30:])
        elif rest.startswith("proved "):
            sp.proved(rest[7:])
        elif rest.startswith("recomputeModel: "):
            sp.model(rest[16:])
    return sp.out


def vampire_events(out):
    ev = []
    for row in out:
        if row.startswith("c "):
            ev.append(("c", " ".join(str(l) for l in sorted(int(x) for x in row[2:].split()))))
        elif row.startswith("m "):
            plus, minus = row[2:].split("|")
            ev.append(("m", ",".join(plus.split(",")).strip() + " | " + minus.strip()))
    return ev


def thvm_events(path):
    ev, plus = [], None
    for line in open(path, errors="replace"):
        if not line.startswith("[TG] ") or line.startswith("[TG] active"):
            continue
        event, _, rest = line[5:].rstrip("\n").partition(":")
        toks = rest.split()
        if event == "recomputeModel":
            if toks[:1] == ["+:"]:
                plus = ",".join(toks[1:])
            elif toks[:1] == ["-:"]:
                ev.append(("m", (plus or "") + " | " + ",".join(toks[1:])))
            continue
        if event not in ("split", "proved", "non-splittable"):
            continue
        if "->" in toks:
            k = toks.index("->")
            deps, names = toks[:k], toks[k + 1:]
        elif event == "proved":
            deps, names = toks, []
        else:
            deps, names = [], toks
        lits = sorted({-sat_lit(d) for d in deps} | {sat_lit(n) for n in names})
        ev.append(("c", " ".join(str(l) for l in lits)))
    return ev


def compare(vpath, tpath, opts):
    v, t = vampire_events(stream(vpath, opts)), thvm_events(tpath)
    n = 0
    while n < len(v) and n < len(t) and v[n] == t[n]:
        n += 1
    vm = sum(1 for e in v if e[0] == "m")
    tm = sum(1 for e in t if e[0] == "m")
    mm = sum(1 for e in v[:n] if e[0] == "m")
    print("AVATAR events: vampire %d (%d models), thvm %d (%d models)" % (len(v), vm, len(t), tm))
    print("matching prefix: %d events, %d models" % (n, mm))
    if n < len(v) or n < len(t):
        show = lambda e: "end" if e is None else ("clause " if e[0] == "c" else "model + ") + e[1]
        print("first difference at event %d:" % (n + 1))
        print("  vampire: %s" % show(v[n] if n < len(v) else None))
        print("  thvm:    %s" % show(t[n] if n < len(t) else None))


def main():
    if sys.argv[1] == "--compare":
        compare(sys.argv[2], sys.argv[3], dict(a.split("=", 1) for a in sys.argv[4:]))
        return
    print("\n".join(stream(sys.argv[1], dict(a.split("=", 1) for a in sys.argv[2:]))))


if __name__ == "__main__":
    main()
