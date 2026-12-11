"""fit_inproc.py --harvest H.tsv --base B.tsv [options]

Fits a phase of lanes for the in-process FOF/CNF portfolio (tptp_solve in
wl/THVMLink/CSource/thvmlink_tptp.c), inserted after one of its phases, greedily
as tools/casc/fit_schedule.py fits FindProof's one-core lists, with what the
phase costs counted against what it gains.

H.tsv: harvest rows (problem, lane, status, seconds, ...) of bench runs of one lane
alone (THVM_TPTP_LANE) per problem.  B.tsv: the current portfolio on the problems
(problem, -, status, seconds, verdict, trace) run with THVM_TPTP_TRACE=1, so each
problem's trace gives the time the phase named by --after ends on it.

A problem the portfolio decides before that time is unaffected.  Past it the
new phase runs its picks in turn, each for its slot, D seconds in all (the slots
plus --overhead per pick), and everything after starts D seconds later.  A
problem is decided if a pick's lane alone decides it within the pick's slot (its
time times --margin), or if the portfolio decides it at a time t with t + D at
most the wall less --guard; else a problem the portfolio decided is lost.  The
greedy takes the (lane, slot) with the largest gain less loss per second it
adds, a lane picked again extending its slot, until no pick gains or D would
pass --max-d.

--scale PHASE=K scales a phase after the new one by K (0 drops it): its lanes'
slots shrink in proportion, so a problem it decided stays decided if the lane
needed no more than K of its slot (and the shifted time still fits), and
everything after it starts (1 - K) of its time on that problem earlier.

The fit is a simulation from runs cut at their own walls. A lane with lrs (Vampire's
limited resource strategy) plans its pruning against its wall, so its 3 s run does not
predict a 0.3 s slot (on UEQ one such lane proved 285 problems at a 2.2 s wall, and only
253 of its 8 s runs finished within 2.2 s), and results depend on the load: count a
fitted list only after a paired run of both builds at 7 jobs each.

Only problems on the branch the phase is in count: the EPR branch (its trace
runs epr-n10) or the other one (--branch epr or other).  Problems are split by a
hash of their name: one in --holdout (default 3) is held out of the fit; the
script prints the picks, then gains and losses on the training part and the
held-out part.

TPTP_VCASC_LANES came from 32 lanes run alone for 3 s on the 733 gap problems
that take the clausal path and on the 226 solved ones the portfolio decides
late or not at all, with the portfolio's traces on all 4,491 solved problems
of those categories:
  fit_inproc.py --harvest gap.tsv --harvest late.tsv --base solved_trace.tsv \
      --base gap_trace.tsv --max-d 4 --guard 0.1 --scale VAMP_XTRA=0.5"""
import argparse, collections, hashlib, math, re

SOLVED = {"Theorem", "Unsatisfiable", "ContradictoryAxioms", "Satisfiable", "CounterSatisfiable"}
LISTS = {
    "VAMP": "vamp-lrg vamp-n10 vamp-n10w vamp-urr vamp-sos vamp-sos-sac vamp-lpo vamp-lpo-av "
            "vamp-lpo-sac vamp-lpo-n10 vamp-lpo-rev vamp-pre vamp-pre0 vamp-rev vamp-sat0 vamp-sat",
    "VAMP_SINE": "vamp-s-n10 vamp-s-sos vamp-s-rev vamp-s-lrg vamp-s-urr vamp-s-n10w",
    "SINE_XTRA": "vamp-sx-s10 vamp-sx-sossac vamp-sx-thf vamp-sx-lrsrev vamp-sx-lpo vamp-sx-sos "
                 "vamp-sx-slsq",
    "EPR": "epr-n10 epr-bce epr-prec epr-urr-sac epr-ott-21 epr-dis-sac epr-lpo",
    "VAMP_XTRA": "vamp-x-s10 vamp-x-lpo-arity vamp-x-lpo-nwc vamp-x-urrs2a vamp-x-urrlpo vamp-x-fgj "
                 "vamp-x-bce vamp-x-ott-lpo vamp-x-sos-prec vamp-x-rev vamp-x-nosup vamp-x-slsq "
                 "vamp-x-tgt vamp-x-urr-sac vamp-x-sat-bce",
    "SINE_URR": "vamp-urr1 vamp-urr2",
    "VCASC": "vc-dis+1010_3 vc-ott+10_1 vc-lrs+10_3 vc-lrs+34_16:1 vc-dis-1010_1 vc-lrs+1010_4 "
             "vc-lrs-1002_1",
    "VCASC2": "vc-dis+1011_93 vc-dis-1010_2:3 vc-dis-1011_10",
    "AV": "sup-av",
    "FMB": "fmb",
}
LANE_PHASE = {n: k for k, v in LISTS.items() for n in v.split()}
ENT = re.compile(r"^(\S+) +([\d.]+)\.\. *([\d.]+)")

ap = argparse.ArgumentParser()
ap.add_argument("--harvest", action="append", required=True)
ap.add_argument("--base", action="append", required=True)
ap.add_argument("--after", default="VAMP", help="a list of LISTS, or a lane name (fmb-resume, ...)")
ap.add_argument("--branch", default="other", choices=["other", "epr"])
ap.add_argument("--wall", type=float, default=15.0)
ap.add_argument("--guard", type=float, default=0.3)
ap.add_argument("--margin", type=float, default=1.15)
ap.add_argument("--overhead", type=float, default=0.05)
ap.add_argument("--max-d", type=float, default=4.0)
ap.add_argument("--min-slot", type=float, default=0.1)
ap.add_argument("--holdout", type=int, default=3)
ap.add_argument("--lanes", default=None, help="only these lanes (comma-separated)")
ap.add_argument("--exclude", default="", help="never these lanes (comma-separated)")
ap.add_argument("--fixed", default="", help="evaluate these picks (lane:slot,...) instead of fitting")
ap.add_argument("--show", action="store_true", help="list the problems gained and lost")
ap.add_argument("--scale", action="append", default=[], help="PHASE=K: scale a later phase by K")
a = ap.parse_args()

scale = {x.split("=")[0]: float(x.split("=")[1]) for x in a.scale}
# Each problem: base solve time (inf if not decided), the time the --after phase ends, the
# seconds each scaled phase ran before the deciding lane, and that lane's phase, offset into
# its phase, and its own start and length.
tb, tend, before, win = {}, {}, {}, {}
slots = collections.defaultdict(list)
for path in a.base:
    for line in open(path):
        f = line.rstrip("\n").split("\t")
        if len(f) < 6:
            continue
        ents = [ENT.match(e.strip()) for e in f[5].split(";")]
        ents = [(m.group(1), float(m.group(2)), float(m.group(3))) for m in ents if m]
        epr = any(n == "epr-n10" for n, _, _ in ents)
        if epr != (a.branch == "epr"):
            continue
        seen, end, pre, start = set(), None, collections.Counter(), {}
        for i, (n, s, t) in enumerate(ents):
            ph = LANE_PHASE.get(n, n)
            if n in seen:
                ph += "_RELOAD"
            seen.add(n)
            if ph == a.after:
                end = t
            start.setdefault(ph, s)
            last = i + 1 == len(ents)
            if ph in scale and not (last and f[2] in SOLVED):
                pre[ph] += t - s
        tb[f[0]] = float(f[3]) if f[2] in SOLVED else math.inf
        tend[f[0]] = end
        before[f[0]] = pre
        for n, s, t in (ents[:-1] if f[2] in SOLVED else ents):
            slots[n].append(t - s)
        if f[2] in SOLVED and ents:
            n, s, t = ents[-1]
            ph = LANE_PHASE.get(n, n) + ("_RELOAD" if n in [e[0] for e in ents[:-1]] else "")
            win[f[0]] = (ph, s - start.get(ph, s), t - s, n)

h = collections.defaultdict(dict)
lanes = []
want = set(a.lanes.split(",")) if a.lanes else None
skip = set(x for x in a.exclude.split(",") if x)
for path in a.harvest:
    for line in open(path):
        f = line.rstrip("\n").split("\t")
        if f[0] not in tb or f[1] in skip or (want is not None and f[1] not in want):
            continue
        if f[1] not in h:
            lanes.append(f[1])
            h[f[1]]
        if f[2] in SOLVED:
            h[f[1]][f[0]] = float(f[3])

# A lane's slot: the 90th percentile of its runs that did not decide (a run that saturates
# early hands its time on, so the high runs are the slot).
slot_len = {n: sorted(v)[int(0.9 * (len(v) - 1))] for n, v in slots.items()}

# A problem whose trace never reached the phase's end was decided before it, or
# stopped (a give-up) before it: either way the new phase does not change it.
probs = [p for p in tb if tend[p] is not None or tb[p] == math.inf]


def held(p):
    return int(hashlib.md5(p.encode()).hexdigest(), 16) % a.holdout == 0


train = [p for p in probs if not held(p)]
test = [p for p in probs if held(p)]


def outcome(picks, ps):
    d = sum(s for _, s in picks) + a.overhead * len(picks)
    gained, lost = [], []
    for p in ps:
        base_ok = tb[p] <= a.wall
        if tend[p] is None or (base_ok and tb[p] <= tend[p]):
            continue
        new_ok = any(h[l].get(p, math.inf) * a.margin <= s for l, s in picks)
        shift = d - sum((1.0 - scale[q]) * x for q, x in before[p].items())
        keep = base_ok
        if base_ok and p in win and win[p][0] in scale:
            keep = win[p][2] <= scale[win[p][0]] * slot_len[win[p][3]]
        ok = new_ok or (keep and tb[p] + shift <= a.wall - a.guard)
        if ok and not base_ok:
            gained.append(p)
        elif base_ok and not ok:
            lost.append(p)
    return gained, lost


def score(picks, ps):
    g, l = outcome(picks, ps)
    return len(g) - len(l)


def fit(ps):
    picks, cur = [], score([], ps)
    while True:
        d = sum(s for _, s in picks) + a.overhead * len(picks)
        best = None
        for lane in lanes:
            idx = next((i for i, (l, _) in enumerate(picks) if l == lane), None)
            old = picks[idx][1] if idx is not None else 0.0
            for s in sorted({max(a.min_slot, math.ceil(t * a.margin * 20) / 20)
                             for t in h[lane].values()}):
                if s <= old:
                    continue
                add = s - old + (a.overhead if idx is None else 0.0)
                if d + add > a.max_d:
                    break
                trial = list(picks)
                if idx is None:
                    trial.append((lane, s))
                else:
                    trial[idx] = (lane, s)
                sc = score(trial, ps)
                if sc <= cur:
                    continue
                v = (sc - cur) / add
                if best is None or v > best[0]:
                    best = (v, lane, s, idx, sc)
        if best is None:
            return picks
        _, lane, s, idx, cur = best
        if idx is None:
            picks.append((lane, s))
        else:
            picks[idx] = (lane, s)


if a.fixed:
    picks = [(x.split(":")[0], float(x.split(":")[1])) for x in a.fixed.split(",")]
else:
    picks = fit(train)
d = sum(s for _, s in picks) + a.overhead * len(picks)
print("phase after %s on the %s branch: D=%.2f s, %d picks of %d lanes; train %d, test %d problems"
      % (a.after, a.branch, d, len(picks), len(lanes), len(train), len(test)))
for lane, s in picks:
    print("  %-14s %5.2f s" % (lane, s))
for name, ps in (("train", train), ("test", test), ("all", probs)):
    g, l = outcome(picks, ps)
    print("%-5s gain %3d  loss %3d  net %+d" % (name, len(g), len(l), len(g) - len(l)))
    if a.show and name == "all":
        print("  gained:", " ".join(sorted(g)))
        print("  lost:", " ".join(sorted(l)))
