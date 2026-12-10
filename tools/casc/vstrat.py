"""vstrat.py: Vampire 5.0.1 strategy strings decoded and mapped onto the clausal engine's knobs.

  vstrat.py decode STRATEGY...      each field and option with Vampire's long name and our mapping
  vstrat.py spec STRATEGY           the THVM_TPTP_LANE='cfg:...' spec that runs it in process
  vstrat.py cinit NAME STRATEGY     the FofPpCfg initializer of a lane that runs it
  vstrat.py cfgc NAME SPEC [K=V..]  the initializer of a cfg:... spec, with THVM_FOL_BS, _DRC,
                                    _DOE, _LCM and _VQ settings folded into their fields
  vstrat.py table WINNERS.tsv       options we lack, ranked by the problems whose winning
                                    strategy sets them (tools/casc/vampire_unsupported.tsv)
  vstrat.py options DUMP            vampire_options.tsv from `vampire --show_options on`

A strategy string is SA SIGN SEL _ AWR _ OPTIONS _ TIME, as Vampire's casc mode prints it before
each attempt (`% lrs+10_1:1_sos=on:ss=axioms_149 on PROBLEM for (149ds/104Mi)`): the saturation
algorithm (dis, lrs, ott, fmb, z3), the literal selection with its sign (a negative one reverses
the polarity of non-equality literals), the age:weight ratio (a single N is 1:N), the options as
short=value pairs separated by colons, and the time limit in deciseconds.  An option left out has
Vampire's default (vampire_options.tsv); the defaults that differ from the engine's (bd=off,
bs=off, drc=encompass, sp=frequency, updr and fde=all) are part of the base configuration below.

WINNERS.tsv rows: problem, category, strategy (more columns are ignored).  The table counts, for
each option value we lack, the problems whose winning strategy sets it, by category, with the
workstream that owns the technique."""
import collections, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))

# CnfSelection (src/thvm.h) for each Vampire selection number; None where the engine lacks it.
SELECT = {1: 0, 2: 10, 10: 9, 11: 23, 21: 15, 22: 16, 30: 17, 31: 18, 32: 19, 33: 20, 34: 21,
          35: 22, 1002: 11, 1003: 12, 1004: 13, 1010: 14, 1011: 24}
# The nearest selection the engine has, for the numbers it lacks.
SELECT_NEAR = {0: 0, 3: 9, 4: 9, 20: 0, 666: 9, 1666: 14}
SP = {"occurrence": 0, "frequency": 1, "reverse_frequency": 2, "arity": 3, "reverse_arity": 4,
      "unary_first": 5, "unary_frequency": 6, "const_max": 7, "const_min": 8, "const_frequency": 9,
      "weighted_frequency": 10, "reverse_weighted_frequency": 11}
SPB = {"none": 0, "goal": 1, "units": 2, "goal_then_units": 3}
KWS = {"const": 0, "arity": 1, "inv_arity": 2, "arity_squared": 3, "precedence": 4,
       "inv_precedence": 5, "frequency": 6, "inv_frequency": 7, "inv_arity_squared": 8}
FDBD = {"all": 0, "preordered": 1, "off": 2}

# Vampire's defaults in the engine's FofPpCfg fields (tools/atp_cli/fof_split.c), plus the knobs
# the engine reads from the environment only (vgen, prc, vavatar).
# Vampire's age is a clause's derivation depth (age_depth=1); s2a adds its SInE level to it.
BASE = dict(sup=1, select=9, avatar=1, discount=0, lrs=1, awr=(1, 1), sp=1, spb=0, lpo=0, kws=0,
            fsr=1, bsr=0, urr=0, no_br=0, cond=0, bce=0, fd_mode=0, bd_mode=2, der=1,
            unfold_defs=1, sos=0, sac=0, s2a=0, slsq=0, tgt=0, fgj=0, nwc10=0, rev_pol=0,
            age_depth=1, goal_tier=-1, sine=-1, input_eq_resolution=0, fsine=None, bs_off=1, drc=1,
            doe=0, lcm=0)
ENV_ONLY = ("prc", "vgen", "vavatar")

# Options of the clausifier and the preprocessing (tools/atp_cli/vampire_pp.c, fof_prepass.c).
PREP_OPTIONS = {"ss", "st", "sd", "sgt", "nm", "newcnf", "fde", "updr", "ins", "erd", "ep", "gtg",
                "gtgl", "gsp", "tgt", "si", "rp"}
# Which workstream owns a technique the engine lacks, by Vampire option section; a technique
# that 70% of its problems share one track's categories goes to that track (cmd_table).
OWNER_BY_SECTION = {"Inferences": "core", "Saturation": "core", "AVATAR": "core",
                    "LRS Specific": "core", "Preprocessing": "prep", "Input": "prep",
                    "Theories": "tfa", "Induction": "tfa", "Finite Model Building": "models",
                    "SAT Solving": "models", "Higher-order": "thf"}


def load_options():
    path = os.path.join(HERE, "vampire_options.tsv")
    opts = {}
    for line in open(path):
        if line.startswith("short\t"):
            continue
        short, long_, default, section = line.rstrip("\n").split("\t")
        opts[short] = dict(long=long_, default=default, section=section)
    return opts


def parse(s):
    """The fields of a strategy string: sa, rev, sel, awr (age, weight), options (in order), time."""
    m = re.match(r"^([a-z0-9]+)([+-])(\d+)_(\d+(?::\d+)?)_?(.*?)(?:_(\d+))?$", s)
    if m is None:
        raise ValueError("not a strategy string: " + s)
    sa, sign, sel, awr, rest, ds = m.groups()
    if ":" in awr:
        a, w = awr.split(":")
    else:
        a, w = "1", awr
    opts = []
    if rest:
        for kv in rest.split(":"):
            if "=" in kv:
                k, v = kv.split("=", 1)
                opts.append((k, v))
    return dict(sa=sa, rev=sign == "-", sel=int(sel), awr=(int(a), int(w)), options=opts,
                time_ds=int(ds) if ds else None)


def _onoff(v):
    return v not in ("off", "false", "0", "none")


# Each handler takes (value, cfg) and returns (status, note); it may set cfg fields.
#   ok: mapped onto a knob that does what the option does
#   approx: mapped onto the nearest knob
#   same: the value is what the engine does anyway
#   noop: no effect on the search (limits, seeds, output)
#   unsup: the engine lacks the technique
#   random: a random perturbation (shuffled input, random polarities and traversals)


def h_to(v, c):
    if v == "lpo":
        c["lpo"] = 1
        return "ok", ""
    if v in ("kbo", "auto_kbo"):
        c["lpo"] = 0
        return "ok", ""
    return "unsup", "term ordering " + v


def h_sp(v, c):
    if v in SP:
        c["sp"] = SP[v]
        return "ok", ""
    c["sp"] = SP["frequency"]
    return "unsup", "symbol precedence " + v


def h_spb(v, c):
    if v in SPB:
        c["spb"] = SPB[v]
        return "ok", ""
    return "unsup", "precedence boost " + v


def h_kws(v, c):
    if v in KWS:
        c["kws"] = KWS[v]
        return "ok", ""
    return "unsup", "KBO weight scheme " + v


def h_nwc(v, c):
    x = float(v)
    if x == 10.0:
        return "same", ""
    c["nwc10"] = max(1, int(round(x * 10)))
    return "ok", ""


def h_sos(v, c):
    if v == "on":
        c["sos"] = 2
        return "ok", ""
    if v == "all":
        c["sos"] = 3
        return "ok", ""
    if v == "off":
        return "same", ""
    return "unsup", "set of support " + v


def h_bool(field, on=1, off=0):
    def h(v, c):
        c[field] = on if _onoff(v) else off
        return "ok", ""
    return h


def h_urr(v, c):
    c["urr"] = {"off": 0, "ec_only": 1, "on": 2, "full": 2}.get(v, 0)
    return ("approx", "urr=full as on") if v == "full" else ("ok", "")


def h_bsr(v, c):
    c["bsr"] = 1 if v in ("on", "unit_only") else 0
    return ("approx", "bsr=unit_only as on") if v == "unit_only" else ("ok", "")


def h_fdbd(field):
    def h(v, c):
        if v in FDBD:
            c[field] = FDBD[v]
            return "ok", ""
        return "unsup", field + " " + v
    return h


def h_bs(v, c):
    if v == "off":
        c["bs_off"] = 1
        return "ok", ""
    c["bs_off"] = 0
    return ("approx", "bs=unit_only as on") if v == "unit_only" else ("ok", "")


def h_drc(v, c):
    if v == "ordering":
        c["drc"] = 0
        return "ok", ""
    if v == "encompass":
        c["drc"] = 1
        return "ok", ""
    return "unsup", "demodulation redundancy check " + v


def h_cond(v, c):
    c["cond"] = 1 if v in ("on", "fast") else 0
    return ("approx", "cond=fast as on") if v == "fast" else ("ok", "")


def h_fde(v, c):
    if v == "none":
        c["unfold_defs"] = 0
        return "approx", "fde=none: no definition unfolding, no pure-predicate removal"
    if v == "all":
        c["unfold_defs"] = 1
        return "same", ""
    return "unsup", "fde=unused (vampire_pp.c has it; its proofs cite rewritten clauses)"


def h_updr(v, c):
    if _onoff(v):
        return "same", ""
    return "unsup", "updr=off apart from fde (unfold_defs bundles both)"


def h_erd(v, c):
    c["der"] = 1 if _onoff(v) else 0
    return "approx", "erd as destructive equality resolution"


def h_tgt(v, c):
    if v == "off":
        c["tgt"] = 0
        return "ok", ""
    c["tgt"] = 1
    return ("ok", "") if v == "ground" else ("approx", "tgt=full as ground")


def h_ss(v, c):
    if v == "off":
        return "same", ""
    tol, depth, gen, incl = c.get("fsine") or (1.0, 0, 0, 0)
    c["fsine"] = (tol, depth, gen, 1 if v == "included" else 0)
    c["sine"] = -1
    c["input_eq_resolution"] = 1
    return "ok", ""


def h_sine_param(i, cast):
    def h(v, c):
        f = list(c.get("fsine") or (1.0, 0, 0, 0))
        f[i] = cast(v)
        c["fsine_param"] = tuple(f)
        c.setdefault("_fsine_params", {})[i] = cast(v)
        return "ok", ""
    return h


def h_s2a(v, c):
    if _onoff(v):
        c["s2a"] = 1
    return "approx", "s2a: the engine's age offset per SInE level"


def h_slsq(v, c):
    if _onoff(v):
        c["slsq"] = 1
    return "approx", "slsq: two buckets split at SInE level 1, 1:1"


def h_selsel(field, val):
    def h(v, c):
        if _onoff(v):
            c[field] = val
        return "ok", ""
    return h


def h_lcm(v, c):
    if v == "standard":
        return "same", ""
    c["lcm"] = {"predicate": 1, "reverse": 2}.get(v, 0)
    return "ok", "needs vq"


def h_prc(v, c):
    if _onoff(v):
        c["prc"] = 1
    return "ok", "needs vgen"


def h_nm(v, c):
    c["nm"] = int(v)
    return "approx", "naming threshold applies per load phase, not per lane"


def h_fgj(v, c):
    c["fgj"] = 1 if _onoff(v) else 0
    return "ok", ""


HANDLERS = {
    "to": h_to, "sp": h_sp, "spb": h_spb, "kws": h_kws, "nwc": h_nwc, "sos": h_sos,
    "sac": h_bool("sac"), "av": h_bool("avatar"), "fsr": h_bool("fsr"), "urr": h_urr,
    "br": h_bool("no_br", 0, 1), "bsr": h_bsr, "fd": h_fdbd("fd_mode"), "bd": h_fdbd("bd_mode"),
    "bs": h_bs, "drc": h_drc, "doe": h_bool("doe"), "cond": h_cond, "bce": h_bool("bce"),
    "fde": h_fde, "updr": h_updr, "erd": h_erd, "tgt": h_tgt, "ss": h_ss,
    "st": h_sine_param(0, float), "sd": h_sine_param(1, int), "sgt": h_sine_param(2, int),
    "s2a": h_s2a, "slsq": h_slsq, "lcm": h_lcm, "prc": h_prc, "nm": h_nm, "fgj": h_fgj,
    "sup": h_bool("sup"),
}
# Options the engine lacks, with a short note; unsup whenever the value differs from the default.
UNSUP = {
    "fs": "forward subsumption off", "fsd": "forward subsumption demodulation",
    "bsd": "backward subsumption demodulation", "gs": "global subsumption",
    "gsp": "general splitting", "gtg": "guess the goal", "er": "extensionality resolution",
    "ep": "equality proxy", "ins": "inequality splitting (vampire_pp.c; proofs cite rewritten clauses)",
    "irw": "inner rewriting", "plsq": "positive literal split queue",
    "avsq": "AVATAR split queue", "flr": "forward literal rewriting", "lwlo": "LRS weight limit only",
    "aac": "AVATAR add complementary (vavatar has it)", "anc": "AVATAR nonsplittable components (vavatar has it)",
    "amm": "AVATAR minimize model (vavatar has it)", "acc": "AVATAR congruence closure",
    "afp": "AVATAR flush period", "afq": "AVATAR flush quotient", "asg": "AVATAR split generality",
    "add": "AVATAR delete deactivated", "abs": "AVATAR buffered solver", "afr": "AVATAR fast restart",
    "alpa": "AVATAR literal polarity advice", "nicw": "nonliterals in clause weight",
    "cts": "complex term splitting?", "uhcvi": "use hashing variant index", "lma": "literal maximality aftercheck",
    "sims": "simulated time", "s2agt": "sine_to_age generality threshold",
    "s2at": "sine_to_age tolerance", "s2pl": "sine to predicate levels", "plsqc": "plsq cutoff",
    "plsqr": "plsq ratios", "slsqc": "slsq cutoffs", "slsqr": "slsq ratios", "avsqc": "avsq cutoff",
    "avsqr": "avsq ratios", "kmz": "KBO max zero", "rp": "random polarities", "si": "shuffle input",
    "thi": "theory instantiation", "sas": "SAT solver choice", "tha": "theory axioms",
    "uwa": "unification with abstraction", "canc": "cancellation", "gve": "Gaussian variable elimination",
    "newcnf": "new CNF clausifier", "rtra": "?", "ile": "?", "erml": "?", "lsd": "?",
    "gsaa": "global subsumption avatar assumptions", "gsem": "global subsumption explicit minimization",
    "ind": "induction", "fmbas": "fmb adjust sorts", "fmbsr": "fmb size weight ratio",
    "fmbsso": "fmb symmetry symbol order", "fmbes": "fmb enumeration strategy",
    "fmbksg": "fmb keep sbeam generators", "fmbdsb": "fmb detect sort bounds",
    "fmbswr": "fmb size weight ratio", "fmbikf": "fmb ignore known facts",
    "foolp": "FOOL paramodulation", "e2e": "equality to equivalence", "nwc_goal": "?",
    "rnwc": "restrict nwc to goal constants", "plsql": "plsq layered", "slsql": "slsq layered",
    "avsql": "avsq layered",
}
NOOP_ALWAYS = {"i", "sil", "random_seed", "t", "m", "p", "proof_extra", "intent", "mode", "cts",
               "uhcvi"}
# Random perturbations, which diversify Vampire's reruns of one strategy rather than add a technique.
RANDOM = {"si", "rp", "rtra", "rawr"}


def to_cfg(st, opts):
    """(cfg, rows): the engine configuration of strategy st and one row per option:
    (short, value, status, note)."""
    c = dict(BASE)
    c["awr"] = st["awr"]
    rows = []
    if st["sa"] == "dis":
        c["discount"], c["lrs"] = 1, 0
    elif st["sa"] == "ott":
        c["discount"], c["lrs"] = 0, 0
    elif st["sa"] == "lrs":
        c["discount"], c["lrs"] = 0, 1
    elif st["sa"] == "fmb":
        c["fmb"] = 1
    else:
        rows.append(("sa", st["sa"], "unsup", "saturation algorithm " + st["sa"]))
    if st["sel"] in SELECT:
        c["select"] = SELECT[st["sel"]]
    else:
        c["select"] = SELECT_NEAR.get(st["sel"], 9)
        rows.append(("s", str(st["sel"]), "unsup", "selection %d" % st["sel"]))
    if st["rev"]:
        c["rev_pol"] = 1
    for k, v in st["options"]:
        o = opts.get(k)
        dflt = o["default"] if o else None
        if k in NOOP_ALWAYS:
            rows.append((k, v, "noop", ""))
            continue
        if k in RANDOM:
            rows.append((k, v, "random" if v != dflt else "same", ""))
            continue
        if k in HANDLERS:
            status, note = HANDLERS[k](v, c)
        elif v == dflt:
            status, note = "same", ""
        elif k in UNSUP:
            status, note = "unsup", UNSUP[k]
        else:
            status, note = "unsup", (o["long"] if o else "unknown option")
        rows.append((k, v, status, note))
    if "_fsine_params" in c:
        if c.get("fsine") is not None:
            f = list(c["fsine"])
            for i, x in c.pop("_fsine_params").items():
                f[i] = x
            c["fsine"] = tuple(f)
        else:
            c.pop("_fsine_params")
        c.pop("fsine_param", None)
    return c, rows


def spec(c):
    """The THVM_TPTP_LANE='cfg:...' spec (wl/THVMLink/CSource/thvmlink_tptp.c tptp_cfg_parse)."""
    keys = ["select", "avatar", "sac", "lrs", "sp", "spb", "s2a", "slsq", "sup", "discount",
            "goal_tier", "sine", "lpo", "fsr", "bsr", "urr", "der", "cond", "bce", "no_br",
            "rev_pol", "kws", "age_depth", "fd_mode", "bd_mode", "fgj", "nwc10",
            "input_eq_resolution", "sos", "unfold_defs", "tgt", "vq", "lcm", "drc", "doe", "bs_off"]
    parts = []
    for k in keys:
        if k in c and c[k] is not None:
            parts.append("%s=%d" % (k, c[k]))
    parts.append("awr=%d:%d" % c["awr"])
    if c.get("fsine") is not None:
        t, d, g, inc = c["fsine"]
        parts.append("fsine=%g/%d/%d/%d" % (t, d, g, inc))
    return "cfg:" + ",".join(parts)


def env(c):
    """The engine knobs the lane reads from the environment (THVM_FOL_*)."""
    e = {}
    for k in ENV_ONLY:
        if k in c:
            e["THVM_FOL_" + k.upper()] = str(c[k])
    return e


ENV_FIELDS = {"THVM_FOL_BS": ("bs_off", lambda v: 1 - int(v)), "THVM_FOL_DRC": ("drc", int),
              "THVM_FOL_DOE": ("doe", int), "THVM_FOL_LCM": ("lcm", int), "THVM_FOL_VQ": ("vq", int)}


def from_spec(text, envs=()):
    """The fields of a cfg:... spec, with the THVM_FOL_* settings that have a field folded in."""
    c = dict(sp=0, spb=0, kws=0, sos=0, sine=-1, fsine=None)
    for item in text[4:].split(","):
        k, v = item.split("=", 1)
        if k == "awr":
            c["awr"] = tuple(int(x) for x in v.split(":"))
        elif k == "fsine":
            t, d, g, inc = v.split("/")
            c["fsine"] = (float(t), int(d), int(g), int(inc))
        else:
            c[k] = int(v)
    for kv in envs:
        k, v = kv.split("=", 1)
        if k not in ENV_FIELDS:
            raise SystemExit("no lane field for %s" % kv)
        field, conv = ENV_FIELDS[k]
        c[field] = conv(v)
    return c



def cinit(name, c):
    sel = ["NONE", "NEGATIVE", "POSITIVE", "NEG_LARGEST", "NEG_EQ_LARGEST", "LARGEST",
           "MAXIMAL_NEG", "ALL_NEG_LARGEST", "NEG_EQ_LARGEST_ANY", "VAMP_10", "VAMP_2",
           "VAMP_1002", "VAMP_1003", "VAMP_1004", "VAMP_1010", "SPASS_21", "SPASS_22", "E_30",
           "E_31", "E_32", "E_33", "E_34", "E_35", "LOOKAHEAD_11", "LOOKAHEAD_1011"]
    sp = ["OCCURRENCE", "FREQUENCY", "REVERSE_FREQUENCY", "ARITY", "REVERSE_ARITY", "UNARY_FIRST",
          "UNARY_FREQUENCY", "CONST_MAX", "CONST_MIN", "CONST_FREQUENCY", "WEIGHTED_FREQUENCY",
          "REVERSE_WEIGHTED_FREQUENCY"]
    spb = ["NONE", "GOAL", "UNITS", "GOAL_THEN_UNITS"]
    kws = ["CONSTANT", "ARITY", "INV_ARITY", "ARITY_SQUARED", "PRECEDENCE", "INV_PRECEDENCE",
           "FREQUENCY", "INV_FREQUENCY", "INV_ARITY_SQUARED"]
    sos = {2: "FOF_SOS_ACTIVE_AXIOMS", 3: "FOF_SOS_ACTIVE_ALL"}
    f = ['.name = "%s"' % name, ".select = CNF_SELECT_%s" % sel[c["select"]],
         ".avatar = %d" % c["avatar"], ".sup = %d" % c.get("sup", 1),
         ".discount = %d" % c["discount"]]
    for k in ("sac", "lrs", "lpo"):
        if c.get(k):
            f.append(".%s = %d" % (k, c[k]))
    if c["sp"] != 0:
        f.append(".sp = FOF_SP_%s" % sp[c["sp"]])
    if c["spb"]:
        f.append(".spb = FOF_SPB_%s" % spb[c["spb"]])
    if c["kws"]:
        f.append(".kws = FOF_KWS_%s" % kws[c["kws"]])
    if c["sos"]:
        f.append(".sos = %s" % sos[c["sos"]])
    for k in ("s2a", "slsq", "bsr", "urr", "der", "cond", "bce", "no_br", "rev_pol", "age_depth",
              "fd_mode", "bd_mode", "fgj", "nwc10", "unfold_defs", "tgt", "input_eq_resolution", "vq",
              "lcm", "drc", "doe", "bs_off"):
        if c.get(k):
            f.append(".%s = %d" % (k, c[k]))
    f.append(".fsr = %d" % c["fsr"])
    f.append(".awr_age = %d, .awr_wt = %d" % c["awr"])
    f.append(".goal_tier = -1, .sine = %d" % c["sine"])
    if c.get("fsine") is not None:
        t, d, g, inc = c["fsine"]
        f.append(".formula_sine = &/* {%sf, %du, %du, %du} */" % (repr(float(t)), d, g, inc))
    f.append(".share = 1.0")
    return "{" + ", ".join(f) + "},"


def cmd_decode(args):
    opts = load_options()
    for s in args:
        st = parse(s)
        c, rows = to_cfg(st, opts)
        print(s)
        print("  sa=%s selection=%s%d awr=%d:%d time=%sds" % (st["sa"], "-" if st["rev"] else "+",
              st["sel"], st["awr"][0], st["awr"][1], st["time_ds"]))
        for k, v, status, note in rows:
            lo = opts[k]["long"] if k in opts else "?"
            print("  %-6s %-28s %-18s %-7s %s" % (k, lo, v, status, note))
        print("  " + spec(c))
        e = env(c)
        if e:
            print("  env " + " ".join("%s=%s" % kv for kv in sorted(e.items())))


def cmd_table(path):
    opts = load_options()
    by = collections.defaultdict(lambda: [0, collections.Counter(), set()])
    nprob = 0
    for line in open(path):
        r = line.rstrip("\n").split("\t")
        if len(r) < 3 or r[0] == "problem" or r[2] in ("-", ""):
            continue
        nprob += 1
        prob, cat, s = r[0], r[1], r[2]
        try:
            st = parse(s)
        except ValueError:
            continue
        _, rows = to_cfg(st, opts)
        seen = set()
        for k, v, status, note in rows:
            if status not in ("unsup", "approx"):
                continue
            key = (k, v if k not in ("st", "sd", "sgt", "nwc", "s2agt", "s2at", "ins", "nm", "plsqr", "slsqr", "avsqr", "slsqc", "plsqc", "avsqc") else "*", status)
            if key in seen:
                continue
            seen.add(key)
            e = by[key]
            e[0] += 1
            e[1][cat] += 1
            e[2].add(note)
    print("# options of the winning Vampire strategies that the engine lacks (unsup) or maps to a")
    print("# near knob (approx), by the number of the %d problems whose winner sets them" % nprob)
    print("count\toption\tlong_name\tvalue\tstatus\towner\tcategories\tnote")
    for (k, v, status), (n, cats, notes) in sorted(by.items(), key=lambda x: (-x[1][0], x[0])):
        o = opts.get(k, {})
        owner = OWNER_BY_SECTION.get(o.get("section", ""), "core") if k not in ("s", "sa") else "core"
        if k in PREP_OPTIONS:
            owner = "prep"
        if k.startswith("fmb") or (k == "sa" and v == "fmb"):
            owner = "models"
        for cats_of, who in ((("UEQ",), "ueq"), (("TFA", "TFN"), "tfa"), (("FNT", "SAT", "EPR"), "models")):
            if sum(cats[x] for x in cats_of) >= 0.7 * n:
                owner = who
        cs = " ".join("%s:%d" % kv for kv in cats.most_common())
        print("%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s" % (n, k, o.get("long", "-"), v, status, owner, cs,
                                                 "; ".join(sorted(x for x in notes if x))))


def cmd_options(path):
    rows, cur, section = [], None, ""
    for line in open(path):
        line = line.rstrip("\n")
        m = re.match(r"^\*+\s+(.*?)\s+\*+$", line)
        if m:
            section = m.group(1)
            continue
        m = re.match(r"^--(\S+)(?: \((-\S+)\))?$", line)
        if m:
            cur = dict(long=m.group(1), short=(m.group(2) or "-" + m.group(1))[1:], default="",
                       section=section)
            rows.append(cur)
            continue
        if cur is None:
            continue
        m = re.match(r"^\tdefault(?: left)?: ?(.*)$", line)
        if m:
            cur["default"] = m.group(1).strip()
        m = re.match(r"^\tdefault right: (.*)$", line)
        if m:
            cur["default"] += ":" + m.group(1).strip()
    print("short\tlong\tdefault\tsection")
    for r in rows:
        print("%s\t%s\t%s\t%s" % (r["short"], r["long"], r["default"], r["section"]))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(1)
    cmd = sys.argv[1]
    if cmd == "decode":
        cmd_decode(sys.argv[2:])
    elif cmd == "spec":
        print(spec(to_cfg(parse(sys.argv[2]), load_options())[0]))
    elif cmd == "cinit":
        print(cinit(sys.argv[2], to_cfg(parse(sys.argv[3]), load_options())[0]))
    elif cmd == "cfgc":
        print(cinit(sys.argv[2], from_spec(sys.argv[3], sys.argv[4:])))
    elif cmd == "table":
        cmd_table(sys.argv[2])
    elif cmd == "options":
        cmd_options(sys.argv[2])
    else:
        print(__doc__)
        sys.exit(1)
