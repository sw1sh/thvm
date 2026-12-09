"""canon.py: are the index simplifiers' normal forms canonical on small terms?

Completion of a rule set adds a rule for every critical pair whose two sides
do not rewrite to one term.  This tests the same property from the other
end: it enumerates every index term up to a size (variables x in [0, NX) and
y in [0, NY), integer constants, + * // %), simplifies each with tinygrad's
UOp.simplify and with thvm's constructors, and groups the terms by their
values on the whole domain.  Two terms with equal values whose normal forms
differ witness a simplification the system misses: a rule completion would
add.  A normal form whose value differs from its term's is a wrong rewrite.

    python3 canon.py emit OUT [MAXSIZE [NX NY]]   OUT/terms.txt, one s-expression per line
    python3 canon.py tinygrad OUT                 OUT/tg.tsv (needs tinygrad on PYTHONPATH)
    bin/probe_uop_canon OUT/terms.txt NX NY > OUT/th.tsv   (make bin/probe_uop_canon)
    python3 canon.py report OUT                   the classes with more than one normal form

All constants are positive and the variables nonnegative, so floor and C
truncation agree on every term.  thvm's constructors keep a division a
division (the multiply-shift lowering is a later graph rewrite), as
UOp.simplify does.
"""
import collections
import itertools
import json
import os
import sys

ADDC = (1, 2, 3)
MULC = (2, 3, 4)
DIVC = (2, 3, 4, 6, 8)


def enumerate_terms(maxsize):
    """Terms by node count: ('x',), ('y',), (op, a, b) with b a constant for * // %."""
    by = collections.defaultdict(list)
    by[1] = [("x",), ("y",)]
    for n in range(2, maxsize + 1):
        out = by[n]
        # a + c, a * c, a // c, a % c: the constant is one node
        for a in by[n - 2]:
            out += [("add", a, c) for c in ADDC]
            out += [("mul", a, c) for c in MULC]
            out += [("div", a, c) for c in DIVC]
            out += [("mod", a, c) for c in DIVC]
        # a + b, both non-constant
        for k in range(1, n - 1):
            for a, b in itertools.product(by[k], by[n - 1 - k]):
                out.append(("add", a, b))
    return [t for n in range(1, maxsize + 1) for t in by[n]]


def sexpr(t):
    if isinstance(t, int):
        return str(t)
    if len(t) == 1:
        return t[0]
    return "(" + " ".join([t[0]] + [sexpr(a) for a in t[1:]]) + ")"


def parse(s):
    toks = s.replace("(", " ( ").replace(")", " ) ").split()

    def go(i):
        if toks[i] == "(":
            op, args, i = toks[i + 1], [], i + 2
            while toks[i] != ")":
                a, i = go(i)
                args.append(a)
            return (op, *args), i + 1
        tok = toks[i]
        return (int(tok) if tok.lstrip("-").isdigit() else (tok,)), i + 1

    return go(0)[0]


def value(t, x, y):
    if isinstance(t, int):
        return t
    op = t[0]
    if op == "x":
        return x
    if op == "y":
        return y
    vs = [value(a, x, y) for a in t[1:]]
    if op == "add":
        return vs[0] + vs[1]
    if op == "sub":
        return vs[0] - vs[1]
    if op == "mul":
        return vs[0] * vs[1]
    if op == "div":
        q = abs(vs[0]) // abs(vs[1])
        return q if (vs[0] < 0) == (vs[1] < 0) else -q
    if op == "mod":
        return vs[0] - vs[1] * value(("div", vs[0], vs[1]), x, y)
    if op == "lt":
        return int(vs[0] < vs[1])
    if op == "where":
        return vs[1] if vs[0] else vs[2]
    raise ValueError(op)


def size(t):
    return 1 if isinstance(t, int) or len(t) == 1 else 1 + sum(size(a) for a in t[1:])


def tinygrad_nf(terms, nx, ny):
    from tinygrad.uop.ops import UOp

    X, Y = UOp.variable("x", 0, nx - 1), UOp.variable("y", 0, ny - 1)
    ops = {"add": lambda a, b: a + b, "mul": lambda a, b: a * b, "div": lambda a, b: a // b,
           "mod": lambda a, b: a % b}

    def build(t):
        if isinstance(t, int):
            return t
        if t[0] == "x":
            return X
        if t[0] == "y":
            return Y
        return ops[t[0]](build(t[1]), build(t[2]))

    names = {"ADD": "add", "MUL": "mul", "IDIV": "div", "FLOORDIV": "div", "CDIV": "div", "MOD": "mod",
             "FLOORMOD": "mod", "CMOD": "mod", "CMPLT": "lt", "WHERE": "where", "SUB": "sub"}

    def show(u):
        if u.op.name == "CONST":
            return str(int(u.arg))
        if u.op.name in ("DEFINE_VAR", "PARAM"):
            return u.expr
        return "(" + " ".join([names.get(u.op.name, u.op.name.lower())] + [show(s) for s in u.src]) + ")"

    for t in terms:
        u = build(t)
        yield show(u.simplify())


def main():
    cmd, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    if cmd == "emit":
        maxsize = int(sys.argv[3]) if len(sys.argv) > 3 else 7
        nx, ny = (int(sys.argv[4]), int(sys.argv[5])) if len(sys.argv) > 5 else (8, 6)
        terms = enumerate_terms(maxsize)
        with open(os.path.join(out, "terms.txt"), "w") as f:
            f.write("".join(sexpr(t) + "\n" for t in terms))
        json.dump({"nx": nx, "ny": ny, "maxsize": maxsize}, open(os.path.join(out, "domain.json"), "w"))
        print(len(terms), "terms")
    elif cmd == "tinygrad":
        dom = json.load(open(os.path.join(out, "domain.json")))
        terms = [parse(l) for l in open(os.path.join(out, "terms.txt")).read().split("\n") if l]
        with open(os.path.join(out, "tg.tsv"), "w") as f:
            for t, nf in zip(terms, tinygrad_nf(terms, dom["nx"], dom["ny"])):
                f.write(f"{sexpr(t)}\t{nf}\n")
    elif cmd == "report":
        report(out)
    else:
        raise SystemExit(__doc__)


def report(out):
    dom = json.load(open(os.path.join(out, "domain.json")))
    pts = [(x, y) for x in range(dom["nx"]) for y in range(dom["ny"])]
    terms = [l for l in open(os.path.join(out, "terms.txt")).read().split("\n") if l]
    key = {s: tuple(value(parse(s), x, y) for x, y in pts) for s in terms}
    systems = {}
    for name in ("tg", "th"):
        path = os.path.join(out, name + ".tsv")
        if os.path.exists(path):
            systems[name] = dict(l.split("\t")[:2] for l in open(path).read().split("\n") if l)
    for name, nf in systems.items():
        wrong = [s for s in terms if tuple(value(parse(nf[s]), x, y) for x, y in pts) != key[s]]
        classes = collections.defaultdict(set)
        for s in terms:
            classes[key[s]].add(nf[s])
        split = {k: v for k, v in classes.items() if len(v) > 1}
        print(f"{name}: {len(terms)} terms, {len(classes)} value classes, {len(split)} with more than one "
              f"normal form, {len(wrong)} wrong normal forms")
        for s in wrong[:10]:
            print(f"  WRONG {s} -> {nf[s]}")
        # the smallest normal form of each split class, and the larger ones that miss it
        rows = []
        for k, v in split.items():
            forms = sorted(v, key=lambda f: (size(parse(f)), f))
            rows.append((size(parse(forms[1])) - size(parse(forms[0])), forms))
        rows.sort(key=lambda r: (-r[0], len(r[1][0]), r[1][0]))
        with open(os.path.join(out, f"split-{name}.txt"), "w") as f:
            for d, forms in rows:
                f.write(" == ".join(forms) + "\n")
        for d, forms in rows[:25]:
            print("  " + " == ".join(forms[:4]) + (" ..." if len(forms) > 4 else ""))
    if len(systems) == 2:
        diff = [s for s in terms if systems["tg"][s] != systems["th"][s]]
        print(f"tinygrad and thvm differ on {len(diff)} of {len(terms)} terms")
        with open(os.path.join(out, "diff.txt"), "w") as f:
            f.write("".join(f"{s}\t{systems['tg'][s]}\t{systems['th'][s]}\n" for s in diff))


if __name__ == "__main__":
    main()
