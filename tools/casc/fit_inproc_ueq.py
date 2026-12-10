"""fit_inproc_ueq.py [--wall W] [--budget B] [--margin M] [--sim-margin S] [--k K] [--holdout H]
                    [--part LIST] [--scale X] LANES.tsv ...

The steps of the in-process pure UEQ portfolio (UEQ_STEPS in wl/THVMLink/CSource/thvmlink_tptp.c),
fitted greedily to single-lane runs as tools/casc/fit_schedule.py fits FindProof's one-core lists.
Each LANES.tsv row is one `bin/tptp_inproc --ueq-lane=NAME --wall=T` run: problem, lane, SZS
status, seconds (more columns are ignored); a later file's row replaces an earlier one's.

Two things differ from fit_schedule.py.  A lane runs once per solve, so a later pick of a lane
extends its slot instead of restarting it.  And a slot is a fraction of the wall W (default 15 s):
the picks fill B of it (default 0.72), and a problem counts as solved in a slot when the lane's
time times M (default 1.15, for the jitter of a loaded machine) fits.  The coverage counts below
take S (default M) in its place, to calibrate runs timed on a busier machine than the benchmark's.
The greedy takes the (lane, slot) that solves the most problems not yet solved per second it adds;
once every problem some lane solves is covered it goes on until each is covered by K lanes
(default 2) or the budget is spent, a hedge for the problems the sample lacks.

The finite-model finder keeps its place in both schedules: a step of 0.04 W (at most 3 s) after the
first, and a resume of 0.22 W (at most 14 s) after the last, which an unsatisfiable problem the
steps leave pays in full.  B leaves room for those two and for the superposition lanes after them.

Problems split by a hash of their name: one in H (default 3) is held out.  The script fits on the
rest and prints the coverage of the fitted steps and of the current schedule (CURRENT below) on
both parts, each simulated run by run: a lane that gives up early hands its time on, and the
clausal group of the current schedule shares 0.9 of what the steps and the resume leave.  Then it
prints the steps as rows of UEQ_STEPS.  Each --part LIST (a manifest whose first column names
problems, such as the gap or the guard list) gets its own line of the same counts, and each
--scale X a line for the current schedule with its step slots scaled by X.

A fitted slot ends just past the time of the problems it covers, so a run slower than the timed
one loses them. Fitted to lane times from a busy machine (where --sim-margin 0.75 reproduced the
benchmark of the schedule then current), the steps lost guard problems in the benchmark that the
hand schedule kept; its completion slots scaled up, as --scale simulates, kept them and gained."""
import argparse, collections, hashlib, math

SOLVED = {"Theorem", "Unsatisfiable", "ContradictoryAxioms", "Satisfiable", "CounterSatisfiable"}
# The clausal configurations of TPTP_UEQ_CLAUSAL, in order: a step names one by its index.
CLAUSAL = ["ueq-kbo-tgt", "ueq-lpo-tgt", "ueq-lpo-1024", "ueq-lpo-arity", "ueq-kbo-fgj"]

# The schedule in thvmlink_tptp.c: the steps at fractions of the wall, then the clausal
# configurations sharing 0.9 of what the steps and the resume leave.
CURRENT = [("twee-raw", 0.167), ("equals", 0.007), ("narrowq", 0.067), ("otter-lpo", 0.009),
           ("unfold-tgt-bd", 0.119), ("unfold-tgt", 0.080), ("lpo-cap", 0.007),
           ("encompass", 0.267), ("wm", 0.067), ("twee-freq", 0.035), ("kws-prec", 0.147),
           ("lpo-ground", 0.047), ("lpo-goal", 0.040)]
CURRENT_CLAUSAL = [("ueq-kbo-tgt", 0.34), ("ueq-lpo-tgt", 0.22), ("ueq-lpo-1024", 0.24),
                   ("ueq-lpo-arity", 0.12), ("ueq-kbo-fgj", 0.08)]

ap = argparse.ArgumentParser()
ap.add_argument("runs", nargs="+")
ap.add_argument("--wall", type=float, default=15.0)
ap.add_argument("--budget", type=float, default=0.72)
ap.add_argument("--margin", type=float, default=1.15)
ap.add_argument("--sim-margin", type=float, default=None)
ap.add_argument("--k", type=int, default=2)
ap.add_argument("--holdout", type=int, default=3)
ap.add_argument("--part", action="append", default=[])
ap.add_argument("--scale", type=float, action="append", default=[])
a = ap.parse_args()
W = a.wall

row = collections.defaultdict(dict)   # problem -> lane -> (status, seconds)
lanes = []
for path in a.runs:
    for line in open(path):
        f = line.rstrip("\n").split("\t")
        if len(f) < 4 or f[0] == "problem":
            continue
        p, lane, st, sec = f[0], f[1], f[2], float(f[3])
        if lane not in lanes:
            lanes.append(lane)
        row[p][lane] = (st, sec)


def solve_time(p, lane):
    r = row[p].get(lane)
    return r[1] if r is not None and r[0] in SOLVED else None


def held_out(p):
    return int(hashlib.md5(p.encode()).hexdigest(), 16) % a.holdout == 0


SIM_MARGIN = a.margin if a.sim_margin is None else a.sim_margin


def run_step(p, lane, cap):
    """Seconds the step takes on p within cap, and whether it solves p."""
    r = row[p].get(lane)
    if r is None:
        return cap, False
    st, sec = r
    if st in SOLVED:
        return (sec, True) if sec * SIM_MARGIN <= cap else (cap, False)
    return min(sec, cap), False


FMB_STEP = min(0.04 * W, 3.0)
FMB_RESUME = min(14.0, 0.22 * W) if W >= 15.0 else min(1.5, 0.08 * W)


def simulate(p, steps, clausal_group=None):
    now = 0.0
    for i, (lane, frac) in enumerate(steps):
        if now >= W:
            return False
        used, ok = run_step(p, lane, min(frac * W, W - now))
        if ok:
            return True
        now += used
        if i == 0:
            now += FMB_STEP
    now = min(W, now + FMB_RESUME)
    if clausal_group:
        budget = 0.9 * (W - now)
        total = sum(s for _, s in clausal_group)
        end_all = now + budget
        for i, (lane, share) in enumerate(clausal_group):
            if now >= end_all:
                break
            cap = end_all - now
            if i + 1 < len(clausal_group):
                cap = min(cap, budget * share / total)
            used, ok = run_step(p, lane, cap)
            if ok:
                return True
            now += used
    return False


def fit(probs):
    solvable = [p for p in probs if any(solve_time(p, l) is not None for l in lanes)]
    cov = {p: set() for p in solvable}
    slot = {}
    order = []
    B = a.budget * W
    used = 0.0
    for k in range(1, a.k + 1):
        while used < B:
            need = [p for p in solvable if len(cov[p]) < k]
            best = None
            for lane in lanes:
                cur = slot.get(lane, 0.0)
                taus = sorted({math.ceil(solve_time(p, lane) * a.margin * 10.0 - 1e-9) / 10.0
                               for p in need
                               if lane not in cov[p] and solve_time(p, lane) is not None})
                for tau in taus:
                    tau = max(tau, 0.1)
                    if tau <= cur:
                        continue
                    extra = tau - cur
                    if used + extra > B:
                        break
                    n = sum(1 for p in need
                            if lane not in cov[p] and solve_time(p, lane) is not None
                            and solve_time(p, lane) * a.margin <= tau)
                    v = n / extra
                    if n > 0 and (best is None or v > best[0]):
                        best = (v, lane, tau, n)
            if best is None:
                break
            _, lane, tau, n = best
            used += tau - slot.get(lane, 0.0)
            if lane not in slot:
                order.append(lane)
            slot[lane] = tau
            for p in solvable:
                t = solve_time(p, lane)
                if t is not None and t * a.margin <= tau:
                    cov[p].add(lane)
    return [(lane, slot[lane] / W) for lane in order], len(solvable)


probs = sorted(row)
train = [p for p in probs if not held_out(p)]
test = [p for p in probs if held_out(p)]
steps, n_solvable = fit(train)
print(f"{len(probs)} problems: {len(train)} train ({n_solvable} solved by some lane), "
      f"{len(test)} held out")
for name, part in (("train", train), ("held out", test)):
    new = sum(simulate(p, steps) for p in part)
    old = sum(simulate(p, CURRENT, CURRENT_CLAUSAL) for p in part)
    some = sum(1 for p in part if any(solve_time(p, l) is not None for l in lanes))
    print(f"  {name:8s}: fitted {new}, current {old}, some lane {some} of {len(part)}")
parts = [(path, {line.split("\t")[0] for line in open(path)}) for path in a.part]
for path, names in parts:
    part = [p for p in probs if p in names]
    new = sum(simulate(p, steps) for p in part)
    old = sum(simulate(p, CURRENT, CURRENT_CLAUSAL) for p in part)
    some = sum(1 for p in part if any(solve_time(p, l) is not None for l in lanes))
    print(f"  {path}: fitted {new}, current {old}, some lane {some} of {len(part)}")
for x in a.scale:
    scaled = [(lane, frac * x) for lane, frac in CURRENT]
    counts = [f"{path} {sum(simulate(p, scaled, CURRENT_CLAUSAL) for p in probs if p in names)}"
              for path, names in parts]
    print(f"  current x{x:g}: all {sum(simulate(p, scaled, CURRENT_CLAUSAL) for p in probs)}",
          *counts)
print(f"steps ({sum(f for _, f in steps) * W:.2f} s of {W:.0f} s):")


def c_row(lane, frac):
    if lane in CLAUSAL:
        return f"{{NULL, &TPTP_UEQ_CLAUSAL[{CLAUSAL.index(lane)}], {frac:.3f}, 0}},"
    return f"{{&TPTP_UEQ_{lane.upper().replace('-', '_')}, NULL, {frac:.3f}, 0}},"


for i, (lane, frac) in enumerate(steps):
    print(f"  {c_row(lane, frac):58s} // {frac * W:.1f} s")
    if i == 0:
        print(f"  {'{NULL, NULL, 0.04, 1},':58s} // fmb")
