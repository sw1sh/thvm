"""fit_schedule.py RUNS.tsv [T] [OVERHEAD] [K]: FindProof's one-core time-sliced sequences (SEQ_UEQ
and SEQ_REST in tools/atp_cli/main.c), fitted greedily to single-lane runs, as Vampire's and E's
schedules are.  RUNS.tsv has one line per `FindProof --lane=NAME --szs --wall=W` run: problem,
TPTP category (UEQ, CNF, FOF, ...), lane, SZS status, seconds.  Repeatedly takes the (lane, limit)
that solves the most problems not yet solved per second of limit plus OVERHEAD (default 0.3 s);
once every problem some lane solves is covered, goes on until each is solved by K distinct lanes
(default 2) or the limits fill T seconds (default 120).  Prints each sequence, its coverage
against the best single lane, and its C rows.  docs/ATP/casc_strategy.md section 3.3."""
import collections, math, sys

SOLVED = {"Theorem", "Unsatisfiable", "ContradictoryAxioms", "Satisfiable", "CounterSatisfiable"}
path = sys.argv[1]
T = float(sys.argv[2]) if len(sys.argv) > 2 else 120.0
C = float(sys.argv[3]) if len(sys.argv) > 3 else 0.3
K = int(sys.argv[4]) if len(sys.argv) > 4 else 2

t = collections.defaultdict(dict)        # class -> problem -> lane -> seconds
cost = collections.defaultdict(dict)     # class -> problem -> lane -> seconds spent (any status)
lanes = []
for line in open(path):
    p, c, lane, st, sec = line.rstrip("\n").split("\t")
    cls = "UEQ" if c == "UEQ" else "REST"
    sec = float(sec)
    if lane not in lanes:
        lanes.append(lane)
    cost[cls].setdefault(p, {})[lane] = sec
    t[cls].setdefault(p, {})
    if st in SOLVED:
        t[cls][p][lane] = sec

def fit(cls):
    probs = sorted(cost[cls])
    solvable = [p for p in probs if t[cls][p]]
    cov = {p: set() for p in solvable}   # the lanes whose slices so far solve p
    sched, used = [], 0.0
    # Coverage by one lane first; then, while time is left, by K distinct lanes, so that the
    # rest of the wall goes to lanes that solve the training problems another way: a hedge for
    # the problems the sample does not have.
    for k in range(1, K + 1):
        while used < T:
            need = [p for p in solvable if len(cov[p]) < k]
            best = None
            for lane in lanes:
                times = sorted(t[cls][p][lane] for p in need if lane in t[cls][p] and lane not in cov[p])
                for tau in times:
                    tau_r = float(max(1, math.ceil(tau + 0.2)))
                    if used + tau_r + C > T:
                        break
                    n = sum(1 for p in need if lane not in cov[p] and t[cls][p].get(lane, 1e9) <= tau_r)
                    v = n / (tau_r + C)
                    if best is None or v > best[0]:
                        best = (v, lane, tau_r, n)
            if best is None:
                break
            v, lane, tau_r, n = best
            sched.append((lane, tau_r, n))
            used += tau_r + C
            for p in solvable:
                if t[cls][p].get(lane, 1e9) <= tau_r:
                    cov[p].add(lane)
    total = len(solvable)
    got = sum(1 for p in solvable if cov[p])
    single = max((sum(1 for p in probs if lane in t[cls][p]), lane) for lane in lanes)
    print(f"== {cls}: {len(probs)} problems, {total} solved by some lane, schedule covers {got} in {used:.1f}s; best single lane {single[1]} {single[0]}")
    for lane, tau_r, n in sched:
        print(f"  {lane:18s} {tau_r:6.1f}s  +{n}")
    print("C:")
    for lane, tau_r, n in sched:
        print(f'  {{"{lane}", {tau_r:.1f}}},')
    return sched

for cls in ("UEQ", "REST"):
    fit(cls)
