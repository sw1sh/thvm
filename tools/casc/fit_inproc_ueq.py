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
first, and a resume of 0.04 W (at most 14 s) after the last, which an unsatisfiable problem the
steps leave pays in full.  B leaves room for those two and for the superposition lanes after them.
Rows of the lane `fmb` (THVM_TPTP_LANE=fmb runs, the finder alone) time the finder: a problem
whose model it finds within its step is solved there, and one it finds later is solved by the
resume if the steps leave the resume the time.  The lanes of TPTP_UEQ_FOLLOW, which run for 0.318 W after the
resume, are not simulated (tools/casc/fit_inproc_ueq_slots.py fits them together with the steps).  Satisfiable unit-equality problems (the SAT and
FNT ones the in-process portfolio sends down this path) belong in the runs: steps that do not
give up on them run to their slots' ends, and a schedule whose steps fill more than B of the wall
left the resume no time on LAT101-1, whose model the resume finds in 0.04 s.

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
hand schedule kept; its completion slots scaled up, as --scale simulates, kept them and gained.
The same held for the 0.72 budget: the fit gave encompass 1.0 s, which its guard solves take
0.34 to 0.66 s of on a quiet machine, dropped wm and cut twee-raw below the 1.8 to 2.2 s of four
guard solves, and a benchmark at 14 jobs lost those problems.  The machine of those benchmarks
handed 14 jobs about a third of a core each, though: time a deterministic lane alone and beside
its copies before trusting a job count.  CURRENT follows the fit of tools/casc/fit_inproc_ueq_slots.py
to runs at three pinned jobs: lpo-cap and wm, whose solves the other steps repeat, keep a token
slot, and encompass takes 2.5 s, since two of its solves at 1.6 to 1.8 s alone missed a 1.95 s
slot beside two other jobs.

A lane under the limited resource strategy (LRS) plans its pruning against its own wall, so a run
cut at a slot is not the run the slot gets: kws-prec proved 285 problems with a 2.2 s wall against
253 inside 2.2 s of an 8 s run, and PLA017-10 the other way (0.22 s with 8 s, Timeout with 2.2 s
and 4 s).  Each --slot-runs WALL:FILE gives runs of its lanes timed with --wall=WALL.  A step of
such a lane is simulated from the run whose wall is nearest its slot (when within a quarter of
it), and the fit offers such a lane only the timed walls as slots.

Each --try LANE:FRAC,... prints the same counts for that schedule of steps (the clausal group of
the current schedule after it), to compare hand edits with the fit."""
import argparse, collections, hashlib, math

SOLVED = {"Theorem", "Unsatisfiable", "ContradictoryAxioms", "Satisfiable", "CounterSatisfiable"}
# The clausal configurations of TPTP_UEQ_CLAUSAL, in order: a step names one by its index.
CLAUSAL = ["ueq-kbo-tgt", "ueq-lpo-tgt", "ueq-lpo-1024", "ueq-lpo-arity", "ueq-kbo-fgj"]

# The schedule in thvmlink_tptp.c: the steps at fractions of the wall, then the clausal
# configurations sharing 0.9 of what the steps and the resume leave.
CURRENT = [("twee-raw", 0.170), ("equals", 0.004), ("narrowq", 0.015), ("otter-lpo", 0.003),
           ("unfold-tgt-bd", 0.002), ("lpo-cap", 0.004), ("encompass", 0.165), ("wm", 0.003),
           ("kws-prec", 0.220), ("lpo-ground", 0.002), ("lpo-goal", 0.011)]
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
ap.add_argument("--slot-runs", action="append", default=[])
ap.add_argument("--try", dest="tries", action="append", default=[])
a = ap.parse_args()
W = a.wall

FMB = "fmb"   # rows of THVM_TPTP_LANE=fmb runs: the finite-model finder alone
row = collections.defaultdict(dict)   # problem -> lane -> (status, seconds)
lanes = []
for path in a.runs:
    for line in open(path):
        f = line.rstrip("\n").split("\t")
        if len(f) < 4 or f[0] == "problem":
            continue
        p, lane, st, sec = f[0], f[1], f[2], float(f[3])
        if lane not in lanes and lane != FMB:
            lanes.append(lane)
        row[p][lane] = (st, sec)


slot_row = collections.defaultdict(lambda: collections.defaultdict(dict))  # lane -> wall -> problem
for spec in a.slot_runs:
    wall_s, path = spec.split(":", 1)
    for line in open(path):
        f = line.rstrip("\n").split("\t")
        if len(f) < 4 or f[0] == "problem":
            continue
        slot_row[f[1]][float(wall_s)][f[0]] = (f[2], float(f[3]))
        if f[1] not in lanes:
            lanes.append(f[1])


def solve_time(p, lane):
    r = row[p].get(lane)
    return r[1] if r is not None and r[0] in SOLVED else None


def slot_run(p, lane, cap):
    """The (status, seconds) of p in the run of lane timed nearest cap, or None."""
    walls = slot_row.get(lane)
    if not walls:
        return None
    w = min(walls, key=lambda x: abs(x - cap))
    if abs(w - cap) > 0.25 * cap:
        return None
    return walls[w].get(p, ("Timeout", w))


def fmb_solves(p):
    """Whether the finite-model finder finds p's model within its step and its resume."""
    r = row[p].get(FMB)
    return r is not None and r[0] in SOLVED and r[1] * a.margin <= FMB_STEP + FMB_RESUME


def solves(p, lane):
    """Whether some run of lane, at any wall, solves p."""
    if solve_time(p, lane) is not None:
        return True
    return any(runs.get(p, ("", 0.0))[0] in SOLVED for runs in slot_row.get(lane, {}).values())


def solve_time_at(p, lane, tau):
    """Seconds lane takes to solve p in a slot of tau seconds, or None."""
    if lane in slot_row:
        r = slot_row[lane].get(tau, {}).get(p)
        return r[1] if r is not None and r[0] in SOLVED else None
    return solve_time(p, lane)


def held_out(p):
    return int(hashlib.md5(p.encode()).hexdigest(), 16) % a.holdout == 0


SIM_MARGIN = a.margin if a.sim_margin is None else a.sim_margin


def run_step(p, lane, cap):
    """Seconds the step takes on p within cap, and whether it solves p."""
    r = slot_run(p, lane, cap) or row[p].get(lane)
    if r is None:
        return cap, False
    st, sec = r
    if st in SOLVED:
        return (sec, True) if sec * SIM_MARGIN <= cap else (cap, False)
    return min(sec, cap), False


FMB_STEP = min(0.04 * W, 3.0)
FMB_RESUME = min(14.0, 0.04 * W)


def simulate(p, steps, clausal_group=None):
    fmb = row[p].get(FMB)
    fmb_left = None   # the finder's seconds still to go when its step stops short of a model
    resume = True
    resume_cost = FMB_RESUME
    now = 0.0
    for i, (lane, frac) in enumerate(steps):
        if now >= W:
            return False
        used, ok = run_step(p, lane, min(frac * W, W - now))
        if ok:
            return True
        now += used
        if i == 0:
            if fmb is None:
                now += FMB_STEP
            elif fmb[0] in SOLVED:
                if fmb[1] * SIM_MARGIN <= FMB_STEP:
                    return True
                now += FMB_STEP
                fmb_left = fmb[1] - FMB_STEP
            elif fmb[1] < FMB_STEP:
                now += fmb[1]   # the finder gave up: nothing to resume
                resume = False
            else:
                now += FMB_STEP
                if fmb[0] == "GaveUp":
                    resume_cost = min(FMB_RESUME, fmb[1] - FMB_STEP)
    if now >= W:
        return False
    if resume:
        if fmb_left is not None and fmb_left * SIM_MARGIN <= min(FMB_RESUME, W - now):
            return True
        now = min(W, now + resume_cost)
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
    solvable = [p for p in probs if fmb_solves(p) or any(solves(p, l) for l in lanes)]
    # The finder keeps its slots, so a model it finds there counts as one lane's cover.
    cov = {p: ({FMB} if fmb_solves(p) else set()) for p in solvable}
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
                if lane in slot_row:
                    taus = sorted(slot_row[lane])
                else:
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
                            if lane not in cov[p] and solve_time_at(p, lane, tau) is not None
                            and solve_time_at(p, lane, tau) * a.margin <= tau)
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
                t = solve_time_at(p, lane, tau)
                if t is not None and t * a.margin <= tau:
                    cov[p].add(lane)
    return [(lane, slot[lane] / W) for lane in order], len(solvable)


probs = sorted(row)
train = [p for p in probs if not held_out(p)]
test = [p for p in probs if held_out(p)]
steps, n_solvable = fit(train)
print(f"{len(probs)} problems: {len(train)} train ({n_solvable} solved by some lane), "
      f"{len(test)} held out")
cur_fill = sum(f for _, f in CURRENT)
print(f"current steps fill {cur_fill:.3f} of the wall (budget {a.budget:g})"
      + ("" if cur_fill <= a.budget + 1e-9 else ": over budget, the resume starves"))
for name, part in (("train", train), ("held out", test)):
    new = sum(simulate(p, steps) for p in part)
    old = sum(simulate(p, CURRENT, CURRENT_CLAUSAL) for p in part)
    some = sum(1 for p in part if fmb_solves(p) or any(solves(p, l) for l in lanes))
    print(f"  {name:8s}: fitted {new}, current {old}, some lane {some} of {len(part)}")
parts = [(path, {line.rstrip("\n").split("\t")[0] for line in open(path)}) for path in a.part]
for path, names in parts:
    part = [p for p in probs if p in names]
    new = sum(simulate(p, steps) for p in part)
    old = sum(simulate(p, CURRENT, CURRENT_CLAUSAL) for p in part)
    some = sum(1 for p in part if fmb_solves(p) or any(solves(p, l) for l in lanes))
    print(f"  {path}: fitted {new}, current {old}, some lane {some} of {len(part)}")
for x in a.scale:
    scaled = [(lane, frac * x) for lane, frac in CURRENT]
    counts = [f"{path} {sum(simulate(p, scaled, CURRENT_CLAUSAL) for p in probs if p in names)}"
              for path, names in parts]
    print(f"  current x{x:g}: all {sum(simulate(p, scaled, CURRENT_CLAUSAL) for p in probs)}",
          *counts)
for spec in a.tries:
    cand = [(x.split(":")[0], float(x.split(":")[1])) for x in spec.split(",")]
    counts = [f"{path} {sum(simulate(p, cand, CURRENT_CLAUSAL) for p in probs if p in names)}"
              for path, names in parts]
    print(f"  try (fill {sum(f for _, f in cand):.3f}): all "
          f"{sum(simulate(p, cand, CURRENT_CLAUSAL) for p in probs)}", *counts)
print(f"steps ({sum(f for _, f in steps) * W:.2f} s of {W:.0f} s):")


def c_row(lane, frac):
    if lane in CLAUSAL:
        return f"{{NULL, &TPTP_UEQ_CLAUSAL[{CLAUSAL.index(lane)}], {frac:.3f}, 0}},"
    return f"{{&TPTP_UEQ_{lane.upper().replace('-', '_')}, NULL, {frac:.3f}, 0}},"


for i, (lane, frac) in enumerate(steps):
    print(f"  {c_row(lane, frac):58s} // {frac * W:.1f} s")
    if i == 0:
        print(f"  {'{NULL, NULL, 0.04, 1},':58s} // fmb")
