"""Shorten a single-goal FindProof completion certificate under strict replay."""

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from functools import lru_cache
from pathlib import Path


# A variable is a string. A constant is a one-element tuple.
def parse(text):
    tokens = iter(re.findall(r"[a-zA-Z]\w*|[^\s]", text))
    token = next(tokens, None)

    def read():
        nonlocal token
        symbol = token
        if not symbol or not re.fullmatch(r"[a-zA-Z]\w*", symbol):
            raise ValueError(f"Expected a term in {text}")
        token = next(tokens, None)
        if symbol[0].isupper():
            return symbol
        if token != "(":
            return (symbol,)
        args = []
        while True:
            token = next(tokens, None)
            args.append(read())
            if token != ",":
                break
        if token != ")":
            raise ValueError(f"Unclosed application in {text}")
        token = next(tokens, None)
        return (symbol, *args)

    term = read()
    if token is not None:
        raise ValueError(f"Unsupported term {text}")
    return term


def render(t):
    if isinstance(t, str):
        return t
    if len(t) == 1:
        return t[0]
    return t[0] + "(" + ",".join(map(render, t[1:])) + ")"


def key(a, b):
    names = {}

    def visit(t):
        if isinstance(t, str):
            return names.setdefault(t, len(names))
        return (t[0], *map(visit, t[1:]))

    return visit(a), visit(b)


def match(p, t, env):
    if isinstance(p, str):
        return env.setdefault(p, t) == t
    if not isinstance(t, tuple) or p[0] != t[0] or len(p) != len(t):
        return False
    for i in range(1, len(p)):
        if not match(p[i], t[i], env):
            return False
    return True


def subst(t, env):
    if isinstance(t, str):
        return env[t]
    return (t[0], *(subst(x, env) for x in t[1:]))


@lru_cache(32768)
def size(t):
    return 0 if isinstance(t, str) or len(t) == 1 else 1 + sum(map(size, t[1:]))


def editor(equations, limit):
    # A match preserves every function position of the pattern. Reject
    # impossible shapes before building a substitution for repeated variables.
    def shape(t, depth=4):
        if isinstance(t, str):
            return 0
        mask = 1
        if depth and len(t) == 3:
            mask |= shape(t[1], depth-1) << 1
            mask |= shape(t[2], depth-1) << (1 << depth)
        return mask

    by_head = {}
    for name, (a, b) in equations.items():
        if max(size(a), size(b)) > 12:
            continue
        for l, r in ((a, b), (b, a)):
            if isinstance(l, tuple):
                by_head.setdefault(l[0], []).append((shape(l), l, r, name))

    @lru_cache(4096)
    def candidates(head, mask):
        return [(l, r, n) for need, l, r, n in by_head.get(head, ()) if mask & need == need]

    @lru_cache(16384)
    def edits(t):
        if isinstance(t, str):
            return ()
        out = []
        for l, r, name in candidates(t[0], shape(t)):
            env = {}
            if match(l, t, env):
                try:
                    v = subst(r, env)
                except KeyError:
                    # Expansion would require guessing a fresh variable.
                    continue
                if size(v) <= limit and v != t:
                    out.append((v, name))
        for i, sub in enumerate(t[1:], 1):
            room = limit - size(t) + size(sub)
            for v, name in edits(sub):
                if size(v) <= room:
                    out.append((t[:i] + (v,) + t[i+1:], name))
        return out

    return edits


def radius(start, depth, edits, cost, budget):
    seen = {start: ()}
    level = [start]
    for _ in range(depth):
        todo = {}
        for t in level:
            for v, name in edits(t):
                if v in seen:
                    continue
                path = seen[t] + ((v, name),)
                if v not in todo or cost(path) < cost(todo[v]):
                    todo[v] = path
                if len(seen) + len(todo) >= budget:
                    seen.update(todo)
                    return seen
        if not todo:
            break
        seen.update(todo)
        level = list(todo)
    return seen


ROW = re.compile(r"cnf\((\w+), plain, (.+?) (!?=) (.+?), inference\((cp|rw|orient), "
                 r"\[status\(thm\)\], \[([\w, ]+)\]\)\)\.")
END = "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, [status(thm)], [{}]))."


class Trace:
    def __init__(self, text):
        lines = text.splitlines()

        def find(prefix):
            hits = [i for i, ln in enumerate(lines) if ln.startswith(prefix)]
            if len(hits) != 1:
                raise ValueError(f"Expected one record starting with {prefix}")
            return hits[0]

        def sides(i, op):
            row = re.fullmatch(r"cnf\(\w+, \w+, (.+?) (!?=) (.+?), (?:file|inference)\(.*", lines[i])
            if not row or row[2] != op:
                raise ValueError(f"Unsupported equation on line {i+1}")
            return parse(row[1]), parse(row[3])

        def rows(start, stop, op):
            for line in lines[start:stop]:
                row = ROW.fullmatch(line)
                if not row or row[3] != op:
                    raise ValueError(f"Unsupported inference {line[:80]}")
                yield row[1], (parse(row[2]), parse(row[4])), row[5], tuple(row[6].split(", "))

        start = find("cnf(t0,")
        goal = find("cnf(goal_0,")
        stop = find("cnf(contradiction_0,")
        mid = find("cnf(f1,") if any(s.startswith("cnf(f1,") for s in lines) else goal
        if not start < mid <= goal < stop or stop != len(lines)-2:
            raise ValueError("Expected one positive derivation and one final goal chain")
        self.axiom = sides(start, "=")
        self.goal = sides(goal, "!=")
        if any(re.search(r"\b[A-Z]", render(t)) for t in self.goal):
            raise ValueError("The goal must be ground")
        self.prefix = lines[:start+1]
        self.middle = lines[mid:goal+1]
        self.last = lines[-1]
        self.rows = list(rows(start+1, mid, "="))
        self.chain = []
        prev = "goal_0"
        for name, pair, kind, refs in rows(goal+1, stop, "!="):
            if kind != "rw" or len(refs) != 2 or refs[0] != prev:
                raise ValueError("Unsupported goal chain")
            self.chain.append((pair, refs[1]))
            prev = name
        if lines[stop] != END.format(prev):
            raise ValueError("Unsupported contradiction")
        self.score = (len(self.chain) + sum(r[2] != "orient" for r in self.rows), len(lines))


def improve(trace, hints, args):
    equations = {"t0": trace.axiom}
    ids = {key(*pair): "t0" for pair in (trace.axiom, trace.axiom[::-1])}
    steps = {"t0": ("axiom", ())}
    for source in [*hints, trace]:
        if key(*source.axiom) not in {key(*trace.axiom), key(*trace.axiom[::-1])}:
            raise ValueError("Different axiom in hint certificate")
        names = {"t0": "t0"}
        for label, (a, b), rule, refs in source.rows:
            if label in names:
                raise ValueError("Repeated record identifier")
            index = key(a, b)
            if index not in ids:
                name = f"t{len(steps)}"
                ids[index] = ids[key(b, a)] = name
                equations[name] = (a, b)
                steps[name] = rule, tuple(names[r] for r in refs)
            names[label] = ids[index]
    chain = [(pair, names[n]) for pair, n in trace.chain]
    bits = {n: 1 << i for i, n in enumerate(steps)}
    alts = {}
    edits = editor(equations, max(size(t) for pair in equations.values() for t in pair))
    for base, (a, b) in equations.items():
        for l, r in ((a, b), (b, a)):
            for v, rule in edits(l):
                n = ids.get(key(v, r))
                if n and bits[n] > max(bits[base], bits[rule]):
                    alt = ("rw", (base, rule))
                    if alt != steps[n]:
                        alts.setdefault(n, {})[alt] = None
    edits.cache_clear()
    mask = {}

    def cost(path):
        live = 0
        for _, name in path:
            live |= mask[name]
        return len(path) + live.bit_count()

    def optimize():
        # Cutting one derivation leaves a fixed set of still-needed ancestors.
        # Its alternatives only add their own ancestors to that set.
        while True:
            for n, (_, parents) in steps.items():
                mask[n] = bits[n]
                for p in parents:
                    mask[n] |= mask[p]
            live = 0
            for _, n in chain:
                live |= mask[n]
            best = live.bit_count()
            change = None
            for n in alts:
                if not live & bits[n]:
                    continue
                fixed = 0
                stack = [name for _, name in chain]
                while stack:
                    name = stack.pop()
                    if not fixed & bits[name]:
                        fixed |= bits[name]
                        if name != n:
                            stack.extend(steps[name][1])
                for alt in alts[n]:
                    p, q = alt[1]
                    score = (fixed | mask[p] | mask[q]).bit_count()
                    if score < best:
                        best, change = score, (n, alt)
            if change is None:
                return live
            steps[change[0]] = change[1]

    live = optimize()
    edits = editor(equations, args.limit)
    left, right = (radius(t, args.depth, edits, cost, args.states) for t in trace.goal)
    edits.cache_clear()
    join = min(left.keys() & right.keys(),
               key=lambda v: (cost(left[v] + right[v]), render(v)), default=None)
    if join is not None and cost(left[join]+right[join]) < cost(chain):
        chain = []
        pair = list(trace.goal)
        for side, route in enumerate((left[join], right[join])):
            for value, name in route:
                pair[side] = value
                chain.append((tuple(pair), name))
        live = optimize()

    out = trace.prefix.copy()

    def write(label, pair, sign, kind, refs):
        a, b = map(render, pair)
        out.append(f"cnf({label}, plain, {a} {sign} {b}, inference({kind}, [status(thm)], [{', '.join(refs)}])).")

    for name, (kind, refs) in steps.items():
        if name != "t0" and bits[name] & live:
            write(name, equations[name], "=", kind, refs)
    out.extend(trace.middle)
    prev = "goal_0"
    for i, (pair, rule) in enumerate(chain):
        label = f"g0_{i}"
        write(label, pair, "!=", "rw", (prev, rule))
        prev = label
    out.extend([END.format(prev), trace.last])
    return "\n".join(out) + "\n"


def verify(checker, path):
    env = dict(os.environ, THVM_PROOFCHECK_STRICT="1", THVM_PROOFCHECK_ATP="0",
               THVM_PROOFCHECK_WALL="35")
    proc = subprocess.run([checker, "--check", "--szs", "./"+path.name], cwd=path.parent,
                          env=env, text=True, capture_output=True, timeout=42)
    statuses = re.findall(r"^% SZS status (\w+)", proc.stdout, re.M)
    if proc.returncode or statuses != ["VerifiedGood"]:
        raise ValueError(f"Strict replay failed for {path.name} ({statuses})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("hints", type=Path, nargs="*")
    parser.add_argument("--checker", required=True, type=Path)
    parser.add_argument("-o", "--output", required=True, type=Path)
    parser.add_argument("--depth", type=int, default=5)
    parser.add_argument("--limit", type=int, default=7)
    parser.add_argument("--states", type=int, default=25000)
    parser.add_argument("--passes", type=int, default=3)
    args = parser.parse_args()
    if min(args.limit, args.depth, args.states, args.passes) < 1:
        parser.error("Search limits must be positive")
    checker = args.checker.resolve(strict=True)
    if args.source.resolve().parent != args.output.parent.resolve() or args.output.exists():
        parser.error("Choose an unused output name beside the original proof and input")

    text = args.source.read_text()
    trace = Trace(text)
    hints = [Trace(p.read_text()) for p in args.hints]
    for path in [args.source, *args.hints]:
        verify(checker, path)
    before = trace.score[0]
    accepted = 0
    for _ in range(args.passes):
        candidate = improve(trace, hints, args)
        trial = Trace(candidate)
        if trial.score >= trace.score:
            if hints:
                hints = []
                continue
            break
        with tempfile.NamedTemporaryFile(mode="w", suffix=".proof", dir=args.output.parent) as tmp:
            tmp.write(candidate)
            tmp.flush()
            verify(checker, Path(tmp.name))
        trace, text, hints = trial, candidate, []
        accepted += 1
    with args.output.open("x") as out:
        out.write(text)
    print(json.dumps({"Before": before, "After": trace.score[0], "Improvements": accepted}))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, RecursionError, subprocess.TimeoutExpired) as exc:
        sys.exit(str(exc))
