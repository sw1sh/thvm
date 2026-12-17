"""fit_inproc_ueq_slots.py [--budget S] [--loss-weight L] [--seeds N] [--iters N] [--won WON.tsv]
                          [--try STEP=SECONDS,...] CROSS.tsv

Slot lengths for the in-process pure UEQ portfolio (UEQ_STEPS and TPTP_UEQ_FOLLOW in
wl/THVMLink/CSource/thvmlink_tptp.c), fitted to a table of every step alone on every problem.
tools/casc/fit_inproc_ueq.py fits the completion steps greedily and leaves the lanes of
TPTP_UEQ_FOLLOW out; this script fits both together and prices what a new slot costs the others.

CROSS.tsv rows: problem, step@cap, SZS status, milliseconds. Each is one run
`bin/tptp_inproc --ueq-lane=STEP --wall=CAP PROBLEM`, timed from outside. A candidate lane that
no list holds yet runs the same way through `THVM_TPTP_LANE=cfg:...`
(`tools/casc/vstrat.py follow`). Time the runs on a machine that gives each job a whole core: time
one deterministic lane alone and beside its copies first, and pin the jobs.

A step timed at one cap solves a problem in a slot of L seconds when its time is within
MARGIN * L. A step timed at several caps runs under the limited resource strategy, which plans
its pruning against its wall, so a run cut short is not the run a shorter slot gets: such a step
takes one of its timed caps as its slot, or none.

WON.tsv rows (optional): problem, step, seconds. The step that proved the problem in a traced run
of the whole portfolio (`THVM_ATP_VERBOSE=1 THVM_TPTP_TRACE=1`) and its time inside the step, for
the problems the cross table leaves out because every schedule proves them. They hold that step's
slot above their times.

The score of a schedule is its count of solved problems at the margins 0.85 and 1.0 together,
less LOSS_WEIGHT for each problem the current schedule (CURRENT below) solves and it does not, so
that a fit does not trade problems one for one on times that a second run would not repeat. The
search is simulated annealing from CURRENT over the slot lengths that matter (just past a solve
time), within BUDGET seconds at a 15 s wall (default 13.6, the wall less the finite-model finder's
step and resume and the setup). Each --try prints the same counts for CURRENT with the named slots
replaced."""
import argparse, collections, math, random

SOLVED = {"Theorem", "Unsatisfiable"}
MARGINS = (0.85, 1.0)
# The schedule in thvmlink_tptp.c, in seconds at a 15 s wall.
CURRENT = {"twee-raw": 2.55, "equals": 0.06, "narrowq": 0.23, "otter-lpo": 0.04,
           "unfold-tgt-bd": 0.03, "lpo-cap": 0.06, "encompass": 2.48, "wm": 0.05,
           "kws-prec": 3.30, "lpo-ground": 0.03, "lpo-goal": 0.17,
           "ueq-vamp-ikws": 0.38, "ueq-vamp-slsq": 0.37, "ueq-vamp-plsq": 0.31,
           "ueq-vamp-ufreq": 0.42, "ueq-vamp-cfreq": 0.23, "ueq-vamp-ufirst": 0.23,
           "ueq-vamp-cmin": 0.21, "ueq-vamp-s2a": 0.24, "ueq-vamp-anc": 0.29,
           "ueq-vamp-slsq64": 0.28, "ueq-vamp-ott-arity": 0.12, "ueq-vamp-ott-avsq": 0.09,
           "ueq-vamp-bdall": 2.0}

ap = argparse.ArgumentParser()
ap.add_argument("cross")
ap.add_argument("--won")
ap.add_argument("--budget", type=float, default=13.6)
ap.add_argument("--loss-weight", type=float, default=2.0)
ap.add_argument("--seeds", type=int, default=6)
ap.add_argument("--iters", type=int, default=12000)
ap.add_argument("--try", dest="tries", action="append", default=[])
args = ap.parse_args()

times = collections.defaultdict(dict)   # step@cap -> problem -> seconds
caps = collections.defaultdict(set)     # step -> caps it was timed at
problems = set()
for line in open(args.cross):
    name, step_cap, status, ms = line.rstrip("\n").split("\t")[:4]
    step, cap = step_cap.split("@")
    problems.add(name)
    caps[step].add(float(cap))
    if status in SOLVED:
        times[step_cap][name] = int(ms) / 1000.0
won = collections.defaultdict(dict)     # step -> problem -> seconds inside the step
if args.won:
    for line in open(args.won):
        name, step, seconds = line.rstrip("\n").split("\t")[:3]
        won[step][name] = float(seconds)
steps = sorted(caps)
current = {step: CURRENT.get(step, 0.0) for step in steps}
memo = {}


def solved_by(step, slot, margin):
    key = (step, slot, margin)
    if key not in memo:
        got = {name for name, t in won[step].items() if t <= margin * slot}
        timed = sorted(caps[step])
        if slot <= 0:
            got = set()
        elif len(timed) > 1:
            fit = [cap for cap in timed if cap <= slot + 1e-9]
            if fit:
                got |= set(times[f"{step}@{fit[-1]}"])
        else:
            limit = margin * min(slot, timed[0])
            got |= {name for name, t in times[f"{step}@{timed[0]}"].items() if t <= limit}
        memo[key] = frozenset(got)
    return memo[key]


def solved(schedule, margin):
    got = set()
    for step, slot in schedule.items():
        got |= solved_by(step, slot, margin)
    return got


base = {margin: solved(current, margin) for margin in MARGINS}


def score(schedule):
    total = 0.0
    for margin in MARGINS:
        got = solved(schedule, margin)
        total += len(got) - args.loss_weight * len(base[margin] - got)
    return total


def slots(step):
    timed = sorted(caps[step])
    if len(timed) > 1:
        return [0.0] + timed
    seen = list(times[f"{step}@{timed[0]}"].values()) + list(won[step].values())
    ends = sorted({round(t / margin + 0.02, 2) for margin in MARGINS for t in seen})
    return [0.0] + [end for end in ends if end <= timed[0]]


grid = {step: slots(step) for step in steps}


def fit(seed):
    rng = random.Random(seed)
    schedule = dict(current)
    while sum(schedule.values()) > args.budget:
        step = rng.choice(steps)
        shorter = [slot for slot in grid[step] if slot < schedule[step]]
        if shorter:
            schedule[step] = shorter[-1]
    now = score(schedule)
    best, best_schedule = now, dict(schedule)
    for it in range(args.iters):
        temperature = 1.5 * (1 - it / args.iters) + 0.05
        step = rng.choice(steps)
        new = dict(schedule)
        new[step] = rng.choice(grid[step])
        for _ in range(80):
            if sum(new.values()) <= args.budget:
                break
            other = rng.choice(steps)
            shorter = [slot for slot in grid[other] if slot < new[other]]
            if other != step and shorter:
                new[other] = rng.choice(shorter[-8:])
        if sum(new.values()) > args.budget:
            continue
        value = score(new)
        if value >= now or rng.random() < math.exp((value - now) / temperature):
            schedule, now = new, value
            if now > best or (now == best and sum(schedule.values()) < sum(best_schedule.values())):
                best, best_schedule = now, dict(schedule)
    return best, best_schedule


def show(schedule):
    order = sorted(schedule.items(), key=lambda item: -item[1])
    return " ".join(f"{step}={slot:.2f}" for step, slot in order if slot > 0)


def report(tag, schedule):
    for margin in MARGINS:
        got = solved(schedule, margin)
        print(f"  {tag} at margin {margin}: {len(got)} (current {len(base[margin])})",
              "gained", " ".join(sorted(got - base[margin])) or "none",
              "| lost", " ".join(sorted(base[margin] - got)) or "none")


n_won = sum(len(v) for v in won.values())
print(f"{len(problems)} problems in the cross table, {n_won} more by their winning step")
print(f"current ({sum(current.values()):.2f} s): {show(current)}")
print("  solves", ", ".join(f"{len(base[margin])} at margin {margin}" for margin in MARGINS))
fits = sorted((fit(seed) for seed in range(args.seeds)),
              key=lambda item: (-item[0], sum(item[1].values())))
for value, schedule in fits[:3]:
    print(f"fit ({sum(schedule.values()):.2f} s, score {value:g}): {show(schedule)}")
    report("fit", schedule)
for spec in args.tries:
    schedule = dict(current)
    for pair in spec.split(","):
        step, slot = pair.split("=")
        schedule[step] = float(slot)
    print(f"try ({sum(schedule.values()):.2f} s): {show(schedule)}")
    report("try", schedule)
