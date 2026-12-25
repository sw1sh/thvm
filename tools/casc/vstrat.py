"""vstrat.py: Vampire 5.0.1 strategy strings decoded and mapped onto the clausal engine's knobs.

  vstrat.py decode STRATEGY...      each field and option with Vampire's long name and our mapping
  vstrat.py spec STRATEGY           the in-process THVM_TPTP_LANE (cfg:... or fmb with optional model and preprocessing settings)
  vstrat.py follow STRATEGY         that lane with the keys under which the search also takes Vampire's order
  vstrat.py cinit NAME STRATEGY     the FofPpCfg initializer of a clausal strategy
  vstrat.py cfollow NAME STRATEGY   that initializer with the keys of follow
  vstrat.py cfgc NAME SPEC [K=V..]  the initializer of a cfg:... spec, with THVM_FOL_BS, _DRC,
                                    _DOE, _LCM and _VQ settings folded into their fields
  vstrat.py table WINNERS.tsv       options we lack, ranked by the problems whose winning
                                    strategy sets them (tools/casc/vampire_unsupported.tsv)
  vstrat.py options DUMP            vampire_options.tsv from `vampire --show_options on`
  vstrat.py slots SCHEDULE          a schedule of Vampire's, a line STRATEGY,MEGAINSTRUCTIONS each,
                                    as the slots of tools/atp_cli/tptp_schedule.c

A strategy string is SA SIGN SEL _ AWR _ OPTIONS _ TIME, as Vampire's casc mode prints it before
each attempt (`% lrs+10_1:1_sos=on:ss=axioms_149 on PROBLEM for (149ds/104Mi)`): the saturation
algorithm (dis, lrs, ott, fmb, z3), the literal selection with its sign (a negative one reverses
the polarity of non-equality literals), the age:weight ratio (a single N is 1:N), the options as
short=value pairs separated by colons, and the time limit in deciseconds.  An option left out has
Vampire's default (vampire_options.tsv); the defaults that differ from the engine's (bd=off,
bs=off, drc=encompass, sp=frequency, updr and fde=all) are part of the base configuration below.
Explicit nm and newcnf settings select the clausifier of a first-order clausal or model lane. Decoding
describes the strategy alone. Vampire does not use NewCNF on higher-order inputs.
Forward and backward subsumption demodulation use bounded contextual matching on untyped
KBO/LPO lanes. The native matcher skips sort-indexed equality.

WINNERS.tsv rows: problem, category, strategy (more columns are ignored).  The table counts, for
each option value we lack, the problems whose winning strategy sets it, by category, with the
workstream that owns the technique."""
import collections, math, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))

# CnfSelection (src/thvm.h) for each Vampire selection number; None where the engine lacks it.
SELECT = {0: 27, 1: 29, 2: 10, 3: 25, 4: 26, 10: 28, 11: 23, 21: 15, 22: 16, 30: 17, 31: 18,
          32: 19, 33: 20, 34: 21, 35: 22, 1002: 11, 1003: 12, 1004: 13, 1010: 14, 1011: 24}
# The nearest selection the engine has, for the numbers it lacks.
SELECT_NEAR = {20: 0, 666: 9, 1666: 14}
SP = {"occurrence": 0, "frequency": 1, "reverse_frequency": 2, "arity": 3, "reverse_arity": 4,
      "unary_first": 5, "unary_frequency": 6, "const_max": 7, "const_min": 8, "const_frequency": 9,
      "weighted_frequency": 10, "reverse_weighted_frequency": 11}
# Shell/Options.hpp:554-561 and FOF_SPB_* share this order.
SPB_NAMES = ("none", "goal", "units", "goal_then_units", "non_intro", "intro")
SPB = {name: code for code, name in enumerate(SPB_NAMES)}
KWS = {"const": 0, "arity": 1, "inv_arity": 2, "arity_squared": 3, "precedence": 4,
       "inv_precedence": 5, "frequency": 6, "inv_frequency": 7, "inv_arity_squared": 8}
FDBD = {"all": 0, "preordered": 1, "off": 2}
GTG = {"off": 0, "all": 1, "exists_top": 2, "exists_all": 3, "exists_sym": 4, "position": 5}

# Vampire's defaults in the engine's FofPpCfg fields (tools/atp_cli/fof_split.c), plus the knobs
# the engine reads from the environment only (vgen).
# Vampire's age is a clause's derivation depth (age_depth=1); s2a adds its SInE level to it.
BASE = dict(sup=1, select=9, avatar=1, discount=0, lrs=1, awr=(1, 1), sp=1, spb=0, lpo=0, kws=0,
            fsr=1, bsr=0, urr=0, no_br=0, cond=0, bce=0, fd_mode=0, bd_mode=2, der=1,
            unfold_defs=1, sos=0, sac=0, s2a=0, slsq=0, tgt=0, fgj=0, nwc10=0, rev_pol=0,
            age_depth=1, goal_tier=-1, sine=-1, input_eq_resolution=0, fsine=None, bs_off=1, drc=1,
            doe=0, lcm=0)
ENV_ONLY = ("vgen",)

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
    with open(path) as source:
        for line in source:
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


def precedence_boost(st, v, c):
    if v not in SPB:
        return "unsup", "precedence boost " + v
    if v in ("non_intro", "intro"):
        options = dict(st["options"])
        c["spb"] = BASE["spb"]
        if st["sa"] not in ("dis", "ott", "lrs") or not ordinary_ordering(options):
            return "unsup", "preprocessing symbol boost requires a KBO/LPO clausal lane"
        # Kernel/Ordering.cpp:751-788 bypasses BoostWrapper in these modes.
        if options.get("sp") in ("occurrence", "scramble"):
            return "noop", "symbol precedence bypasses boosts"
        c["spb"] = SPB[v]
        return "approx", "limited to preprocessing symbols with tracked provenance"
    c["spb"] = SPB[v]
    return "ok", ""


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
    if v == "theory":
        c["sos"] = 4
        return "ok", ""
    if v == "off":
        return "same", ""
    return "unsup", "set of support " + v


def h_bool(field, on=1, off=0):
    def h(v, c):
        c[field] = on if _onoff(v) else off
        return "ok", ""
    return h


def h_cts(v, c):
    # Shell/Options.cpp:528: on finds forward subsumption's clauses with the clause code tree.
    c.pop("cts_off", None)
    if _onoff(v):
        return "same", ""
    c["cts_off"] = 1
    return "ok", "substitution trees, each clause checked by itself"


def h_urr(v, c):
    # Preserve the numeric full mode already used by the shipped lanes.
    modes = {"off": 0, "ec_only": 1, "full": 2, "on": 3}
    if v not in modes:
        return "unsup", "unit resulting resolution " + v
    c["urr"] = modes[v]
    return "ok", ""


def h_bsr(v, c):
    if v not in ("off", "on", "unit_only"):
        return "unsup", "backward subsumption resolution " + v
    c["bsr"] = {"off": 0, "on": 1, "unit_only": 2}[v]
    return "ok", ""


def ordinary_ordering(options):
    return (options.get("to", "auto_kbo") in ("auto_kbo", "kbo", "lpo") and
            not options.get("uwa", "").startswith("alasca_") and
            not any(k.startswith("alasca") and _onoff(value) for k, value in options.items()))


def superposition_from_variables(st, v, c):
    c.pop("sfv_off", None)
    if v in ("on", "true"):
        return "same", ""
    if v not in ("off", "false"):
        return "unsup", "invalid superposition from variables switch"
    options = dict(st["options"])
    if st["sa"] not in ("dis", "ott", "lrs") or not ordinary_ordering(options):
        return "unsup", "requires ordinary clausal superposition without ALASCA"
    if not _onoff(options.get("sup", "on")):
        return "noop", "superposition disabled"
    c["sfv_off"] = 1
    return "ok", "exclude variable source sides, incomplete on equality problems"


def forward_simplification(st, key, v, c):
    c.pop(key, None)
    if v in ("off", "false"):
        return "same", ""
    name = "inner rewriting" if key == "irw" else "global subsumption"
    if v not in ("on", "true"):
        return "unsup", f"invalid {name} switch"
    if st["sa"] not in ("dis", "ott", "lrs") or not ordinary_ordering(dict(st["options"])):
        return "unsup", f"{name} requires an untyped KBO/LPO clausal lane"
    c[key] = 1
    if key == "irw":
        return "approx", "untyped KBO/LPO inner rewriting, forward simplification scheduling differs"
    return "approx", ("bounded proof-producing unit propagation on selected or retained untyped clauses, "
                      "variables normalized in sorted literal order, no assumptions beyond the target clause")


def subsumption_demodulation(st, key, v, c):
    c.pop(key, None)
    if v in ("off", "false"):
        return "same", ""
    if v not in ("on", "true"):
        return "unsup", "invalid subsumption demodulation switch"
    if st["sa"] not in ("dis", "ott", "lrs"):
        return "unsup", "subsumption demodulation requires a clausal strategy"
    if not ordinary_ordering(dict(st["options"])):
        return "unsup", "requires untyped KBO/LPO without ALASCA"
    c[key] = 1
    scope = "active non-unit sides" if key == "fsd" else "non-unit sides against active targets and Otter passive clauses"
    return "approx", "bounded untyped KBO/LPO rewriting with fully matched contexts, " + scope


def h_fdbd(field):
    def h(v, c):
        if v in FDBD:
            c[field] = FDBD[v]
            return "ok", ""
        return "unsup", field + " " + v
    return h


def h_bs(v, c):
    c.pop("bs_unit", None)
    if v not in ("on", "off", "unit_only"):
        c["bs_off"] = BASE["bs_off"]
        return "unsup", "invalid backward subsumption mode"
    c["bs_off"] = int(v == "off")
    if v == "unit_only":
        c["bs_unit"] = 1
    return "ok", ""


def h_drc(v, c):
    # CnfDrc (src/thvm.h): 1 encompass, 2 off, 3 Vampire's ordering check.
    if v in ("encompass", "off", "ordering"):
        c["drc"] = {"encompass": 1, "off": 2, "ordering": 3}[v]
        return "ok", ""
    return "unsup", "demodulation redundancy check " + v


def h_vav(field, on, off=0):
    # The AVATAR options exist in the engine's Vampire AVATAR (THVM_FOL_VAVATAR), which a lane
    # that sets one of them runs instead of the engine's own.
    def h(v, c):
        c["vavatar"] = 1
        c[field] = on(v) if callable(on) else (on if v not in ("on", "ground", "known") else off)
        return "ok", "Vampire's AVATAR (vavatar)"
    return h


ANC = {"known": 0, "none": 1, "all_dependent": 2, "all": 3}


def avatar_polarity_advice(st, value, c):
    options = dict(st["options"])
    if value != options["alpa"] or value == "none":
        return "same", ""
    if value not in ("true", "false"):
        return "unsup", "AVATAR literal polarity advice " + value
    if not _onoff(options.get("av", "on")):
        return "noop", "AVATAR disabled"
    if st["sa"] not in ("dis", "ott", "lrs") or options.get("sas", "minisat") != "minisat":
        return "unsup", "polarity advice requires clausal AVATAR with MiniSat"
    # Splitter.cpp:128-143 advises the signed component, including negative ground names.
    c["vavatar"] = 1
    c["alpa"] = 1 if value == "true" else 2
    return "ok", "AVATAR component phase advice for MiniSat"


def avatar_cleave(st, value, c):
    if value not in ("on", "off"):
        return "unsup", "invalid cleaving switch"
    c.pop("cn", None)
    if value == "off":
        return "same", ""
    if not _onoff(dict(st["options"]).get("av", "on")):
        return "noop", "AVATAR disabled"
    if st["sa"] not in ("dis", "ott", "lrs"):
        return "unsup", "cleaving requires clausal AVATAR"
    # Saturation/Splitter.cpp:745-780 tries the literals of a clause that does not split.
    c["vavatar"] = 1
    c["cn"] = 1
    return "ok", "AVATAR tries single literals of its components"


def avatar_delete(st, value, c):
    options = dict(st["options"])
    if value != options["add"]:
        return "same", ""
    if not _onoff(options.get("av", "on")):
        return "noop", "AVATAR disabled"
    if value not in ("on", "off"):
        return "unsup", "AVATAR deletion policy " + value
    if st["sa"] not in ("dis", "ott", "lrs") or options.get("sas", "minisat") != "minisat":
        return "unsup", "deactivation requires clausal AVATAR with MiniSat"
    c.update(vavatar=1, add=int(value == "on"))
    if value == "off":
        return "approx", "keep descendants with lazy parking"
    return "ok", "delete branch descendants and restore only the component"


def h_sims(v, c):
    # Only Vampire's generation order (vgen) rewrites the side literals at all (sims=on); the
    # engine's own superposition rewrites the one position, as neither setting does.
    c["sims_off"] = 0 if _onoff(v) else 1
    return "approx", "sims under vgen; the engine's superposition rewrites one position"


def h_cond(v, c):
    c["cond"] = 1 if v in ("on", "fast") else 0
    return ("approx", "cond=fast as on") if v == "fast" else ("ok", "")


def h_fde(v, c):
    if v not in ("all", "none", "unused"):
        return "unsup", "function definition elimination " + v
    c["_fde"] = v
    return "ok", ""


def h_updr(v, c):
    if v not in ("on", "off", "true", "false"):
        return "unsup", "invalid predicate definition removal switch"
    c["_updr"] = _onoff(v)
    return "ok", ""


def definition_settings(c):
    # Shell/Preprocess.cpp:233-239,303-315. Keep the existing paths for
    # fde=all and fde=unused unless predicate removal was also specified.
    fde = c.pop("_fde", "all")
    updr = c.pop("_updr", None)
    c["unfold_defs"] = int(fde == "all" and updr is None)
    if fde == "unused":
        c["vpp.fde"] = 2
    elif fde == "all" and updr is not None:
        c["vpp.fde"] = 1
    if updr is False:
        c["updr_off"] = 1
    elif updr or fde == "none":
        c["vpp.updr"] = 1


def h_erd(v, c):
    if v not in ("on", "off", "true", "false"):
        return "unsup", "invalid equality resolution with deletion switch"
    c["der"] = int(_onoff(v))
    if not c["der"]:
        c["erd_off"] = 1
        return "ok", ""
    c.pop("erd_off", None)
    return "approx", "load-time ERD and clausal DER differ from Vampire's preprocessing order"


def h_tgt(v, c):
    mode = {"off": 0, "ground": 1, "full": 2}.get(v)
    if mode is None:
        return "unsup", "unknown Twee goal transformation mode"
    c["vpp.tgt"] = mode
    return "ok", ""


def h_ins(v, c):
    if not v.isascii() or not v.isdecimal():
        return "unsup", "invalid inequality splitting threshold"
    threshold = int(v)
    if threshold > 0xFFFFFFFF:
        return "unsup", "inequality splitting threshold exceeds the lane field"
    c["vpp.ins"] = threshold
    return "ok", ""


def h_gtg(v, c):
    if v not in GTG:
        return "unsup", "unknown goal guessing mode"
    c["gtg"] = GTG[v]
    return "ok", ""


def h_gtgl(v, c):
    if not v.isascii() or not v.isdecimal() or int(v) > 255:
        return "unsup", "goal guessing limit outside 0 to 255"
    c["gtgl"] = int(v)
    return "ok", ""


def h_ss(v, c):
    if v == "off":
        return "same", ""
    tol, depth, gen, incl = c.get("fsine") or (1.0, 0, 0, 0)
    # 5.1.2 writes ss=on, and ssat for what 5.0.1 called included
    c["fsine"] = (tol, depth, gen, 1 if v == "included" else incl)
    c["sine"] = -1
    c["input_eq_resolution"] = 1
    return "ok", ""


def h_ssat(v, c):
    """Vampire 5.1.2: which units SInE selects among, those of a goal affinity below the threshold."""
    if v == "assumption":
        return "same", ""
    if v == "axiom":
        c.setdefault("_fsine_params", {})[3] = 1
        return "ok", "the included files only, 5.0.1's ss=included"
    return "unsup", "SInE selection among the hypotheses"


def h_sosts(v, c):
    """Vampire 5.1.2: sos=on:sosts=on is 5.0.1's sos=all."""
    if _onoff(v):
        c["_sosts"] = 1
    return "ok", ""


def h_sstl(v, c):
    c["_sstl"] = int(v)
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
    if v not in ("on", "off", "true", "false"):
        return "unsup", "invalid SInE age switch"
    c["s2a_formula"] = int(v in ("on", "true"))
    return "ok", ""


def h_s2pl(v, c):
    if v not in ("off", "on", "no"):
        return "unsup", "invalid SInE predicate level mode"
    c["s2pl"] = {"off": 0, "on": 1, "no": 2}[v]
    return "ok", ""


def h_s2at(v, c):
    try:
        tolerance = float(v)
    except ValueError:
        return "unsup", "invalid SInE age tolerance"
    if tolerance != -1.0 and not 1.0 <= tolerance <= float.fromhex("0x1.fffffep127"):
        return "unsup", "SInE age tolerance must be -1 or a finite float at least 1"
    c["s2at"] = tolerance
    return "ok", ""


def h_s2agt(v, c):
    if not v.isascii() or not v.isdecimal():
        return "unsup", "SInE age generality must be an unsigned integer"
    digits = v.lstrip("0") or "0"
    if len(digits) > 10 or int(digits) > 0xFFFFFFFF:
        return "unsup", "SInE age generality exceeds the unsigned range"
    c["s2agt"] = int(digits)
    return "ok", ""


SQ_FIELDS = {"plsq": "sq_pos", "slsq": "sq_sine", "avsq": "sq_avatar", "thsq": "sq_theory"}
SQ_KEYS = {q + suffix for q in SQ_FIELDS for suffix in ("", "c", "r", "l")} | {"thsqd"}


def h_sq(key):
    def handle(v, c):
        if key == "thsqd":
            if not v.isascii() or not v.isdecimal():
                return "unsup", "invalid theory split queue denominator"
            digits = v.lstrip("0") or "0"
            if len(digits) > 10 or not 1 <= int(digits) <= 0x7FFFFFFF:
                return "unsup", "invalid theory split queue denominator"
            v = digits
        elif key[4:] in ("c", "r"):
            parts = re.split("[,/]", v)
            try:
                valid = all(math.isfinite(float(x)) for x in parts) if key.endswith("c") else all(
                    x.isascii() and x.isdecimal() and 0 < int(x) <= 0x7FFFFFFF for x in parts)
            except ValueError:
                valid = False
            if not (valid and len(parts) <= 8):
                return "unsup", "invalid split queue list"
            v = "/".join(parts)
        else:
            if v not in ("on", "off", "true", "false", "0", "1"):
                return "unsup", "invalid split queue switch"
            v = "on" if v in ("on", "true", "1") else "off"
        c.setdefault("sq", {})[key] = v
        return "ok", ""
    return handle


def h_selsel(field, val):
    def h(v, c):
        if _onoff(v):
            c[field] = val
        return "ok", ""
    return h


def h_lcm(v, c):
    if v == "standard":
        c["lcm"] = 0
        return "same", ""
    c["lcm"] = {"predicate": 1, "reverse": 2}.get(v, 0)
    return "ok", "needs vq"


def h_prc(v, c):
    if _onoff(v):
        c["prc"] = 1
    return "ok", "needs vgen"


# Shell/Options.cpp:612-626. A lane reload needs both the clausifier and the
# threshold. Leaving both options out preserves the original load settings.
def h_nm(v, c):
    digits = v.lstrip("0") or "0"
    if not v.isascii() or not v.isdecimal() or len(digits) > 5:
        return "unsup", "invalid naming threshold"
    threshold = int(digits)
    if threshold == 1 or threshold >= 32768:
        return "unsup", "naming threshold must be 0 or 2 through 32767"
    c["nm"] = threshold
    c.setdefault("cnf", 2)
    return "ok", "first-order model lane" if c.get("fmb") else "first-order clausal lane"


def h_newcnf(v, c):
    if v not in ("on", "off", "true", "false"):
        return "unsup", "invalid NewCNF switch"
    c["cnf"] = 3 if v in ("on", "true") else 2
    c.setdefault("nm", 8)
    return "ok", "first-order model lane" if c.get("fmb") else "first-order clausal lane"


def h_er(v, c):
    c.pop("er", None)
    if v == "off":
        return "same", ""
    if v == "filter":
        c["er"] = 1
        return "ok", "clausal generation in Vampire's order"
    return "unsup", "extensionality resolution " + v


def h_fdi(v, c):
    c.pop("fdi", None)
    if not v.isascii() or not v.isdecimal() or int(v) >= 1 << 31:
        return "unsup", "invalid definition threshold"
    if int(v) == 0:
        return "same", ""
    c["fdi"] = int(v)
    return "ok", "untyped clausal superposition in Vampire's order"


def h_ep(v, c):
    # Shell/EqualityProxyMono.cpp:106-243: reflexivity, symmetry and
    # transitivity, and under RSTC the congruence of every symbol.
    modes = {"R": 1, "RS": 2, "RST": 3, "RSTC": 4}
    if v in modes:
        c["ep"] = modes[v]
        return "ok", "untyped clausal refutation only"
    c.pop("ep", None)
    if v == "off":
        return "same", ""
    return "unsup", "unknown equality proxy mode"


def h_etr(v, c):
    if v not in ("on", "off", "true", "false"):
        return "unsup", "invalid equational tautology setting"
    c["etr"] = int(_onoff(v))
    return "ok", "clausal equality and predicate congruence"


def h_fgj(v, c):
    c["fgj"] = 1 if _onoff(v) else 0
    return "ok", ""


def h_thi(v, c):
    modes = {"all": 1, "full": 1, "new": 1, "strong": 2, "neg_eq": 3, "overlap": 4}
    if v == "off":
        c.pop("thi", None)
        return "same", ""
    if v in modes:
        c["thi"] = modes[v]
        return "approx", "theory instantiation over linear literals"
    return "unsup", "theory instantiation " + v


def h_thitd(v, c):
    c.pop("thitd", None)
    if not _onoff(v):
        return "same", ""
    c["thitd"] = 1
    return "approx", "arithmetic tautologies by the native solver, products of variables bounded"


def h_thigen(v, c):
    # TheoryInstAndSimp::instantiateGeneralised drops a variable's value when the
    # solver's core does without it. The values are numerals, and a linear literal
    # with a variable holds for all its values only as an unsolvable a X != b.
    return ("noop", "every value is needed") if _onoff(v) else ("same", "")


def h_uwa(v, c):
    # Shell/Options.cpp:3723: auto is off without ALASCA; func_ext acts on arrows alone.
    if v in ("auto", "off", "func_ext"):
        return ("same", "") if v == "auto" else ("noop", "no abstraction in first-order input")
    return "unsup", "unification with abstraction"


def h_noop(note):
    return lambda v, c: ("noop", note)


def h_sas(v, c):
    if v == "z3":
        c["smt"] = 1
        return "approx", "model-level ground arithmetic in the native AVATAR solver"
    if v == "minisat":
        c.pop("smt", None)
        return "same", ""
    return "unsup", "SAT solver " + v


def h_tha(v, c):
    if v == "on":
        c.pop("tha", None)
        return "same", ""
    if v == "off":
        c["tha"] = 1
        return "ok", ""
    if v == "some":
        c["tha"] = 2
        return "approx", "order and successor axioms"
    return "unsup", "theory axioms " + v


def h_ev(v, c):
    modes = {"force": 1, "cautious": 2, "off": 4}
    if v == "simple":
        c.pop("ev", None)
        return "same", ""
    if v in modes:
        c["ev"] = modes[v]
        return "ok", ""
    return "unsup", "evaluation " + v


def cancellation(st, v, c):
    c.pop("canc", None)
    if v == "off":
        return "same", ""
    if v not in ("force", "cautious"):
        return "unsup", "arithmetic cancellation " + v
    if st["sa"] not in ("dis", "ott", "lrs") or not ordinary_ordering(dict(st["options"])):
        return "unsup", "arithmetic cancellation requires a clausal KBO or LPO lane without ALASCA"
    c["canc"] = 1 if v == "force" else 2
    return "approx", "bounded arithmetic summands, native factor order and simplification scheduling"


def h_gve(v, c):
    modes = {"force": 1, "cautious": 2, "off": 3}
    c.pop("gve", None)
    if v not in modes:
        return "unsup", "Gaussian elimination mode " + v
    c["gve"] = modes[v]
    if v == "off":
        return "ok", ""
    return "approx", "native polynomial pivots and given-clause scheduling"


def h_theory_flattening(v, c):
    c.pop("theory_flattening", None)
    if v == "on":
        c["theory_flattening"] = 1
        return "approx", "recursive arithmetic flattening in native input order"
    if v == "off":
        return "same", ""
    return "unsup", "theory flattening " + v


def h_norm_ineq(v, c):
    if v == "on":
        c["norm_ineq"] = 1
        return "approx", "integer, rational and real comparisons in simple evaluation with separate input folding"
    if v == "off":
        c.pop("norm_ineq", None)
        return "same", ""
    return "unsup", "inequality normalization " + v


def h_pum(v, c):
    c.pop("pum", None)
    if _onoff(v):
        c["pum"] = 1
    return "ok", ""


def h_fmbss(v, c):
    if not c.get("fmb") or not v.isascii() or not v.isdecimal():
        return "unsup", "start size requires the finite-model strategy and an integer from 1 to 64"
    digits = v.lstrip("0")
    if not digits or len(digits) > 2 or int(digits) > 64:
        return "unsup", "finite-model start size must be from 1 to 64"
    c["fmb_ss"] = int(digits)
    return "ok", ""


HANDLERS = {
    "to": h_to, "sp": h_sp, "kws": h_kws, "nwc": h_nwc, "sos": h_sos,
    "sac": h_bool("sac"), "av": h_bool("avatar"), "fsr": h_bool("fsr"), "urr": h_urr,
    "br": h_bool("no_br", 0, 1), "bsr": h_bsr, "fd": h_fdbd("fd_mode"), "bd": h_fdbd("bd_mode"),
    "bs": h_bs, "drc": h_drc, "doe": h_bool("doe"), "cond": h_cond, "bce": h_bool("bce"),
    "ep": h_ep, "etr": h_etr, "er": h_er, "fdi": h_fdi, "rnwc": h_bool("rnwc"),
    "fde": h_fde, "updr": h_updr, "erd": h_erd, "tgt": h_tgt, "ss": h_ss, "ssat": h_ssat, "sosts": h_sosts, "sstl": h_sstl,
    "gsp": h_bool("vpp.gsp"), "ins": h_ins, "kmz": h_bool("kmz"), "gtg": h_gtg, "gtgl": h_gtgl,
    "st": h_sine_param(0, float), "sd": h_sine_param(1, int), "sgt": h_sine_param(2, int),
    "s2a": h_s2a, "s2pl": h_s2pl, "s2at": h_s2at, "s2agt": h_s2agt,
    "lcm": h_lcm, "prc": h_prc, "nm": h_nm, "newcnf": h_newcnf, "fgj": h_fgj,
    "sup": h_bool("sup"), "fs": h_bool("fs_off", 0, 1), "cts": h_cts, "sims": h_sims, "flr": h_bool("flr"),
    "nicw": h_bool("nicw"), "fmbss": h_fmbss, "thi": h_thi, "thitd": h_thitd, "thigen": h_thigen, "uwa": h_uwa,
    # Kernel/Ordering.cpp:346: only a symbol the search makes changes its place.
    "isp": h_noop("the search makes no symbol"),
    "tac": h_noop("TPTP input has no term algebras"), "taea": h_noop("TPTP input has no term algebras"),
    "tar": h_noop("TPTP input has no term algebras"), "sas": h_sas, "tha": h_tha, "ev": h_ev,
    "norm_ineq": h_norm_ineq, "pum": h_pum, "gve": h_gve, "thf": h_theory_flattening,
    "aac": h_vav("aac_none", lambda v: 1 if v == "none" else 0),
    "amm": h_vav("amm_off", lambda v: 0 if _onoff(v) else 1),
    "anc": h_vav("anc", lambda v: ANC.get(v, 0)),
    "acc": h_vav("acc", lambda v: 1 if _onoff(v) else 0),
}
HANDLERS.update({key: h_sq(key) for key in SQ_KEYS})
# Options the engine lacks, with a short note; unsup whenever the value differs from the default.
UNSUP = {
    "afp": "AVATAR flush period", "afq": "AVATAR flush quotient", "asg": "arithmetic subterm generalization",
    "abs": "AVATAR buffered solver", "afr": "AVATAR fast restart",
    "uhcvi": "use hashing variant index",
    "rp": "random polarities", "si": "shuffle input",
    "rtra": "?", "ile": "?", "erml": "?",
    "gsaa": "global subsumption avatar assumptions", "gsem": "global subsumption explicit minimization",
    "ind": "induction",
    "fmbsso": "fmb symmetry symbol order", "fmbes": "fmb enumeration strategy",
    "fmbksg": "fmb keep sbeam generators", "fmbdsb": "fmb detect sort bounds",
    "fmbswr": "fmb size weight ratio", "fmbikf": "fmb ignore known facts",
    "foolp": "FOOL paramodulation", "e2e": "equality to equivalence", "nwc_goal": "?",
}
NOOP_ALWAYS = {"i", "random_seed", "t", "m", "p", "proof_extra", "intent", "mode", "uhcvi"}
# Random perturbations, which diversify Vampire's reruns of one strategy rather than add a technique.
RANDOM = {"si", "rp", "rtra", "rawr"}


def literal_maximality(st, value, c):
    final = dict(st["options"])
    if value != final["lma"]:
        return "same", ""
    if st["sa"] not in ("dis", "ott", "lrs") or value not in ("on", "off", "true", "false"):
        return "unsup", "literal maximality requires a clausal strategy and a boolean"
    if not _onoff(value):
        c["lma"] = 0
        return "ok", ""
    if st["sel"] in (0, 1002, 1003, 1004, 1010, 1011, 1666):
        return "noop", "selector skips the maximality aftercheck"
    if st["sel"] not in SELECT or not _onoff(final.get("sup", "on")):
        return "unsup", "aftercheck requires superposition and a supported complete selector"
    c.update(lma=1, vq=1, vorder=1)
    return "ok", "Vampire generation and literal ordering, refutations only"


def lookahead_delay(st, value, c):
    if value != dict(st["options"])["lsd"]:
        return "same", ""
    digits = value.lstrip("0") or "0"
    if not value.isascii() or not value.isdecimal() or len(digits) > 10 or int(digits) > 0x7FFFFFFF:
        return "unsup", "invalid lookahead delay"
    if int(digits) == 0:
        return "same", ""
    if st["sa"] not in ("dis", "ott", "lrs") or st["sel"] not in (11, 1011):
        return "unsup", "delay requires clausal lookahead selection"
    c["lsd"] = int(digits)
    return "ok", ""


def lrs_horizon(st, value, c):
    # LRS.cpp estimates the clauses still reachable from the instructions left before sil, which
    # stands in for i; the lane's wall stands in for i, so its estimate runs to sil/i of it.
    options = dict(st["options"])
    if value != options["sil"]:
        return "same", ""
    if not value.isascii() or not value.isdecimal():
        return "unsup", "invalid simulated instruction limit"
    if st["sa"] in ("dis", "ott"):
        return "noop", "no LRS estimates"
    if st["sa"] != "lrs":
        return "unsup", "requires clausal LRS"
    if int(value) == 0:
        return "same", ""
    limit = options.get("i", "")
    if not limit.isascii() or not limit.isdecimal() or int(limit) == 0:
        return "unsup", "requires an instruction limit"
    c["lrs_horizon"] = round(int(value) / int(limit), 4)
    return "approx", "LRS estimates against sil/i times the lane's wall"


def lrs_option(st, key, value, c):
    # Check the final switches so queue and LRS options can come in either order.
    options = dict(st["options"])
    if key == "lftc":
        if value != options[key]:
            return "same", ""
        if not value.isascii() or not value.isdecimal() or int(value) > 100:
            return "unsup", "invalid LRS first check percentage"
        if st["sa"] in ("dis", "ott"):
            return "noop", "no LRS estimates"
        if st["sa"] != "lrs":
            return "unsup", "requires clausal LRS"
        c[key] = int(value)
        return "approx", "lane work budget and 256-step cadence, no separate instruction threshold"
    if value != options[key] or value in ("off", "false"):
        return "same", ""
    if value not in ("on", "true"):
        return "unsup", "invalid LRS switch"
    if st["sa"] != "lrs" or not all(0 < n <= 0x7FFFFFFF for n in st["awr"]):
        return "unsup", "requires LRS with positive age and weight ratios"
    if any(options.get(q, "off") not in ("off", "false", "0") for q in SQ_FIELDS):
        return "unsup", "joint LRS requires unsplit queues"
    if _onoff(options.get("av", "on")) and (any(k in options for k in ("aac", "amm", "anc", "acc"))
                                            or options.get("add") in ("on", "off")):
        return "unsup", "joint LRS cannot forecast Vampire AVATAR components"
    if options.get("lpd", "on") not in ("on", "true"):
        return "unsup", "joint LRS requires preemptive deletes"
    c.update(lrs_joint=2, lrs_admission=1)
    scope = "unsplit, guard-free only, normalized admission, goal exemption"
    if key == "lwlo":
        c["lrs_weight_only"] = 1
        return "approx", "weight-only limit, " + scope
    c["lrs_retroactive"] = 1
    return "approx", "passive-only deletes, " + scope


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
        if k in ("erd", "updr") and c.get("fmb"):
            if v not in ("on", "off", "true", "false"):
                status, note = "unsup", "invalid input pass switch"
            elif v != dict(st["options"])[k] or _onoff(v):
                status, note = "same", ""
            else:
                c[k + "_off"] = 1
                status, note = "ok", "model search on front-end clauses"
        elif k == "fmbsr":
            if v != dict(st["options"])[k]:
                status, note = "same", ""
            elif c.get("fmb") and re.fullmatch(r"0\.[1-9]|[1-3](?:\.[0-9])?|4(?:\.0)?", v):
                c["fmb_sr"] = 10 * int(v[0]) + (int(v[2]) if len(v) == 3 else 0)
                status, note = "approx", "constant symmetry prefix per inferred sort under local caps"
            else:
                status, note = "unsup", "requires model search and tenths from 0.1 to 4.0"
        elif k == "fmbas":
            final = dict(st["options"])
            if v != final[k] or v == "group":
                status, note = "same", ""
            elif v == "function" and c.get("fmb") and final.get("fmbdsb", "off") in ("off", "false"):
                # Shell/Options.cpp:888-903. Use conservative TF0 monotonicity.
                c["fmb_function"] = 1
                status, note = "approx", "TF0 sort functions and one shared size; untyped uniform only"
            else:
                status, note = "unsup", "requires fmbas=function with sa=fmb and fmbdsb=off"
        elif k == "lsd":
            status, note = lookahead_delay(st, v, c)
        elif k == "lma":
            status, note = literal_maximality(st, v, c)
        elif k in ("lwlo", "lrd", "lftc"):
            status, note = lrs_option(st, k, v, c)
        elif k == "sil":
            status, note = lrs_horizon(st, v, c)
        elif k in ("fsd", "bsd"):
            status, note = subsumption_demodulation(st, k, v, c)
        elif k in ("gs", "irw"):
            status, note = forward_simplification(st, k, v, c)
        elif k == "sfv":
            status, note = superposition_from_variables(st, v, c)
        elif k == "alpa":
            status, note = avatar_polarity_advice(st, v, c)
        elif k == "cn":
            status, note = avatar_cleave(st, v, c)
        elif k == "add":
            status, note = avatar_delete(st, v, c)
        elif k == "spb":
            status, note = precedence_boost(st, v, c)
        elif k == "bs" and v == "unit_only" and (st["sa"] not in ("dis", "ott", "lrs") or
                                                 not _onoff(dict(st["options"]).get("fs", "on"))):
            # Shell/Options.cpp:1643 requires forward subsumption for this mode.
            h_bs("off", c)
            status, note = "unsup", "bs=unit_only requires a clausal strategy with fs=on"
        elif k == "erd" and st["sa"] not in ("dis", "lrs", "ott"):
            # Keep the decoded field for inspection outside a clausal lane.
            if v in ("on", "off", "true", "false"):
                c["der"] = int(_onoff(v))
            status, note = "unsup", "load-time ERD control requires a clausal strategy"
        elif k == "thf" and st["sa"] not in ("dis", "lrs", "ott"):
            status, note = "unsup", "theory flattening requires a clausal strategy"
        elif k == "canc":
            status, note = cancellation(st, v, c)
        elif k == "gve" and st["sa"] not in ("dis", "lrs", "ott"):
            status, note = "unsup", "Gaussian elimination requires a clausal strategy"
        elif k in ("nm", "newcnf") and st["sa"] not in ("dis", "lrs", "ott", "fmb"):
            status, note = "unsup", "per-lane clausification requires a clausal or model strategy"
        elif k in ("fde", "updr") and st["sa"] not in ("dis", "lrs", "ott"):
            status, note = "unsup", "definition preprocessing requires a clausal strategy"
        elif k == "ep" and v != "off" and st["sa"] not in ("dis", "lrs", "ott"):
            status, note = "unsup", "equality proxy requires a clausal strategy"
        elif k in HANDLERS:
            status, note = HANDLERS[k](v, c)
        elif v == dflt:
            status, note = "same", ""
        elif k in UNSUP:
            status, note = "unsup", UNSUP[k]
        else:
            status, note = "unsup", (o["long"] if o else "unknown option")
        rows.append((k, v, status, note))
    if "_fde" in c or "_updr" in c:
        definition_settings(c)
    if c["urr"] == 2 and not c["avatar"]:
        # Shell/Options.cpp:1919 requires splitting for full, in either option order.
        rows = [(k, v, "unsup", "urr=full requires av=on") if (k, v) == ("urr", "full")
                else (k, v, status, note) for k, v, status, note in rows]
        c["urr"] = 0
    if not c.get("thi"):
        # Shell/Options.cpp:2425: thitd is only useful with thi.
        c.pop("thitd", None)
    if c.get("fdi") and not c["sup"]:
        rows = [(k, v, "unsup", "definitions need superposition") if k == "fdi" else (k, v, status, note)
                for k, v, status, note in rows]
        c.pop("fdi")
    if c.get("fdi") or c.get("er"):
        c["vgen"] = 1
    if c.get("s2pl") and c["lcm"]:
        # Shell/Options.cpp:1116-1117 disallows both nonstandard literal orders.
        rows = [(k, v, "unsup", "s2pl requires lcm=standard") if k == "s2pl" and v in ("on", "no")
                else (k, v, status, note) for k, v, status, note in rows]
        c.pop("s2pl")
    if "_fsine_params" in c:
        if c.get("fsine") is not None:
            f = list(c["fsine"])
            for i, x in c.pop("_fsine_params").items():
                f[i] = x
            c["fsine"] = tuple(f)
        else:
            c.pop("_fsine_params")
        c.pop("fsine_param", None)
    limit = c.pop("_sstl", 0)
    if limit and c["sos"] == 4:
        # SaturationAlgorithm.cpp:611: under a limit the theory axioms wait in
        # passive as any other, and sosts selects for none.
        c["sos"], c["sstl"] = 0, limit
        c.pop("_sosts", 0)
    if c.pop("_sosts", 0) and c["sos"] in (2, 4):
        c["sos"] += 1
    return c, rows


def spec(c):
    """The THVM_TPTP_LANE spec used by the in-process solver."""
    if c.get("fmb"):
        options = []
        if "fmb_ss" in c:
            options.append("ss=%d" % c["fmb_ss"])
        if c.get("fmb_function"):
            options.append("as=function")
        if "fmb_sr" in c:
            options.append("sr=%d.%d" % divmod(c["fmb_sr"], 10))
        for key in ("erd", "updr"):
            if c.get(key + "_off"):
                options.append(key + "=off")
        if "cnf" in c:
            options.extend(("cnf=%d" % c["cnf"], "nm=%d" % c["nm"]))
        return "fmb:" + ",".join(options) if options else "fmb"
    keys = ["select", "lsd", "lma", "avatar", "sac", "lrs", "lftc", "lrs_joint", "lrs_weight_only", "lrs_admission",
            "lrs_retroactive", "sp", "spb", "s2a", "s2a_formula", "s2pl", "s2agt",
            "slsq", "sup", "discount", "cnf", "nm",
            "goal_tier", "sine", "lpo", "max_lits", "fsr", "bsr", "fsd", "bsd", "gs", "irw", "urr", "der", "erd_off", "cond", "bce", "no_br",
            "rev_pol", "kws", "kmz", "age_depth", "fd_mode", "bd_mode", "fgj", "ep", "etr", "er", "fdi", "vgen", "nwc10", "rnwc",
            "input_eq_resolution", "sos", "unfold_defs", "updr_off", "tgt", "vq", "vorder", "hyp_assume", "otter_fd",
            "otter_fsr", "split_entry", "lcm", "drc", "prc", "doe", "bs_off",
            "bs_unit", "fs_off", "cts_off", "sims_off", "sfv_off", "flr", "vavatar", "vav_queue", "vav_fsr", "alpa", "cn", "aac_none", "amm_off", "anc", "acc", "add",
            "vpp.tgt", "vpp.gsp", "vpp.ins", "vpp.fde", "vpp.updr", "vpp.erd", "vpp.ss", "vpp.sd", "vpp.sgt",
            "gtg", "gtgl", "nicw", "thi", "thitd", "sstl", "smt", "tha", "ev", "canc", "gve", "theory_flattening", "norm_ineq", "pum"]
    sq = c.get("sq", {})
    parts = []
    for k in keys:
        if k in c and c[k] is not None and k not in sq:
            parts.append("%s=%d" % (k, c[k]))
    parts.append("awr=%d:%d" % c["awr"])
    if c.get("vpp.st") is not None:
        parts.append("vpp.st=%g" % c["vpp.st"])
    if c.get("fsine") is not None:
        t, d, g, inc = c["fsine"]
        parts.append("fsine=%g/%d/%d/%d" % (t, d, g, inc))
    if c.get("s2at") is not None:
        parts.append("s2at=%r" % c["s2at"])
    if c.get("lrs_horizon") is not None:
        parts.append("lrs_horizon=%r" % c["lrs_horizon"])
    parts.extend("%s=%s" % (key, val) for key, val in sorted(sq.items()))
    return "cfg:" + ",".join(parts)


def follow(c):
    """c with the keys under which the lane takes Vampire's search order as well as its options
    (docs/ATP/vampire_trace.md): Vampire's passive container and generation order, its literal
    ordering and maximality aftercheck, Vampire's AVATAR and its turns after a new model, a hypothesis read as an assumption, Otter's
    simplification by the passive clauses and of the input, and its definition elimination,
    equality resolution with deletion and SInE in the preprocessing port."""
    c = dict(c)
    if c.get("fmb"):
        return c
    c["vorder"] = 2
    c.pop("vgen", None)
    c["vq"] = 1
    c.setdefault("lma", 1)
    c["hyp_assume"] = 1
    if c.get("smt"):
        c["smt"] = 2
    if c.get("avatar"):
        c["vavatar"] = 1
        c["vav_queue"] = 1
        c["vav_fsr"] = 1
        # Shell/Options.cpp: avatar_delete_deactivated is large by default.
        c.setdefault("add", 2)
    # Vampire's clausifier in Vampire's order, naming=8 unless set.
    c["cnf"] = c.get("cnf", 2) + 2
    c.setdefault("nm", 8)
    # Vampire's clauses have no literal limit.
    c.setdefault("max_lits", 255)
    if c.get("unfold_defs"):
        c["unfold_defs"], c["vpp.fde"] = 0, 1
    # Vampire adds no equality resolvents of the input clauses.
    c["input_eq_resolution"] = 0
    if not c.get("updr_off"):
        c["vpp.updr"] = 1
    if not c.get("erd_off"):
        c["vpp.erd"] = 1
    # erd is a preprocessing pass: no derived clause is resolved in place.
    c["der"] = 0
    if not c["discount"]:
        c["otter_fd"] = 2
        if c["fsr"]:
            c["otter_fsr"] = 1
    if not c["discount"] or (c.get("avatar") and not c.get("sac")):
        c["split_entry"] = 1
    if c.get("fsine") is not None:
        tolerance, depth, generality, included = c["fsine"]
        c["vpp.ss"], c["vpp.st"], c["vpp.sd"], c["vpp.sgt"] = 2 if included else 1, tolerance, depth, generality
        c["fsine"] = None
    return c


# Million instructions of Vampire's per second of a slot.
SLOT_MI = 5500.0
# The lanes a slot starts from, by saturation algorithm.
SLOT_BASES = {"v-dis": "dis+10_1", "v-lrs": "lrs+10_1", "v-ott": "ott+10_1"}


def slot(strategy, mi):
    """Vampire's strategy as the lane of a slot of tools/atp_cli/tptp_schedule.c: one of SLOT_BASES
    with the fields that differ from it, or None for a run of the model finder."""
    def fields(text):
        text += "%si=%d" % (":" if "=" in text else "_", mi)
        lane = spec(follow(to_cfg(parse(text), load_options())[0]))
        return dict(f.split("=", 1) for f in lane[4:].split(",")) if lane.startswith("cfg:") else None

    new = fields(strategy)
    if new is None:
        return None
    base = "v-" + strategy[:3]
    old = fields(SLOT_BASES[base])
    edits = ["%s=%s" % (key, val) for key, val in new.items() if old.get(key) != val]
    return ",".join([base] + edits + [key + "=0" for key in old if key not in new])


def cmd_slots(path):
    """A schedule of Vampire's, a line STRATEGY,MEGAINSTRUCTIONS each, as slots of a 15 s wall."""
    with open(path) as f:
        for line in f:
            strategy, mi = line.strip().rsplit(",", 1)
            lane = slot(strategy, int(mi))
            if lane is not None:
                print('  {"%s", %.3ff},' % (lane, max(int(mi) / SLOT_MI, 0.005)))


def env(c):
    """The engine knobs the lane reads from the environment (THVM_FOL_*)."""
    e = {}
    for k in ENV_ONLY:
        if k in c:
            e["THVM_FOL_" + k.upper()] = str(c[k])
    return e


ENV_FIELDS = {"THVM_FOL_DRC": ("drc", int),
              "THVM_FOL_DOE": ("doe", int), "THVM_FOL_LCM": ("lcm", int), "THVM_FOL_VQ": ("vq", int)}


def check_spb(c):
    if c.get("spb", 0) not in SPB.values():
        raise ValueError("spb must be between 0 and 5")


def check_avatar(c):
    if c.get("add", 0) not in (0, 1, 2):
        raise ValueError("add must be 0, 1 or 2")
    if c.get("vav_queue", 0) not in (0, 1):
        raise ValueError("vav_queue must be 0 or 1")
    if c.get("vav_queue") and (c.get("vavatar") != 1 or not c.get("vorder")):
        raise ValueError("vav_queue requires vavatar=1 and vorder")
    if c.get("add") == 2 and not c.get("vav_queue"):
        raise ValueError("add=2 requires vav_queue=1")
    if c.get("add") and (c.get("avatar") != 1 or c.get("vavatar") != 1):
        raise ValueError("add requires avatar=1 and vavatar=1")
    if c.get("alpa", 0) not in (0, 1, 2):
        raise ValueError("alpa must be 0, 1 or 2")
    if c.get("alpa") and (c.get("avatar") != 1 or c.get("vavatar") != 1):
        raise ValueError("alpa requires avatar=1 and vavatar=1")
    if c.get("cn", 0) not in (0, 1):
        raise ValueError("cn must be 0 or 1")
    if c.get("cn") and (c.get("avatar") != 1 or c.get("vavatar") != 1):
        raise ValueError("cn requires avatar=1 and vavatar=1")


def check_bs(c):
    for k in ("bs_off", "bs_unit"):
        if c.get(k, 0) not in (0, 1):
            raise ValueError(k + " must be 0 or 1")
    if c.get("bs_unit") and (c.get("bs_off") or c.get("fs_off")):
        raise ValueError("bs_unit conflicts with bs_off or fs_off")


def check_selection(c):
    if c.get("lma", 0) not in (0, 1):
        raise ValueError("lma must be 0 or 1")
    delay = c.get("lsd", 0)
    if not 0 <= delay <= 0x7FFFFFFF or (delay and c.get("select") not in (23, 24)):
        raise ValueError("lsd requires lookahead selection and a nonnegative signed integer")


def check_lrs(c):
    if "lftc" in c and (c.get("lrs") != 1 or not 0 <= c["lftc"] <= 100):
        raise ValueError("lftc requires lrs=1 and a percentage from 0 to 100")
    if "lrs_horizon" in c and (c.get("lrs") != 1 or not c["lrs_horizon"] > 0):
        raise ValueError("lrs_horizon requires lrs=1 and a positive multiple")
    joint = c.get("lrs_joint", 0)
    if joint not in (0, 1, 2):
        raise ValueError("lrs_joint must be 0, 1 or 2")
    for k in ("lrs_weight_only", "lrs_admission", "lrs_retroactive"):
        if c.get(k, 0) not in (0, 1):
            raise ValueError(k + " must be 0 or 1")
    if joint == 2 and c.get("lrs") != 1:
        raise ValueError("lrs_joint=2 requires lrs=1")
    if c.get("lrs_weight_only") and (c.get("lrs") != 1 or not joint):
        raise ValueError("lrs_weight_only requires lrs=1 and joint limits")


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
        elif k in ("s2at", "vpp.st", "lrs_horizon"):
            c[k] = float(v)
        elif k in SQ_KEYS and (k != "slsq" or v in ("on", "off", "true", "false")):
            status, note = h_sq(k)(v, c)
            if status != "ok":
                raise ValueError(note)
        else:
            c[k] = int(v)
    check_spb(c)
    check_avatar(c)
    check_bs(c)
    bs = None
    for kv in envs:
        k, v = kv.split("=", 1)
        if k == "THVM_FOL_BS":
            if v not in ("0", "1", "2", "unit_only"):
                raise ValueError("THVM_FOL_BS must be 0, 1, 2 or unit_only")
            bs = v
            continue
        if k not in ENV_FIELDS:
            raise SystemExit("no lane field for %s" % kv)
        field, conv = ENV_FIELDS[k]
        c[field] = conv(v)
    if bs is not None:
        # cnf_backward_subsume skips every nonempty clause in unit mode without FS.
        unit = bs in ("2", "unit_only")
        c["bs_off"] = int(bs == "0" or c.get("bs_off", 0) or (unit and bool(c.get("fs_off"))))
        if c["bs_off"]:
            c.pop("bs_unit", None)
        elif unit:
            c["bs_unit"] = 1
    check_selection(c)
    check_lrs(c)
    if c.get("theory_flattening", 0) not in (0, 1):
        raise ValueError("theory_flattening must be 0 or 1")
    if c.get("canc", 0) not in (0, 1, 2):
        raise ValueError("canc must be 0, 1 or 2")
    if c.get("gve", 0) not in (0, 1, 2, 3):
        raise ValueError("gve must be 0, 1, 2 or 3")
    if c.get("s2pl", 0) not in (0, 1, 2):
        raise ValueError("s2pl must be 0, 1 or 2")
    if c.get("s2pl") and c.get("lcm"):
        raise ValueError("s2pl requires lcm=standard")
    if c.get("ep", 0) not in (0, 1, 2, 3, 4):
        raise ValueError("ep must be 0, 1, 2, 3 or 4")
    if c.get("etr", 0) not in (0, 1):
        raise ValueError("etr must be 0 or 1")
    for k in ("fsd", "bsd", "gs", "irw", "sfv_off", "cts_off", "erd_off", "vpp.erd", "updr_off", "vpp.updr"):
        if c.get(k, 0) not in (0, 1):
            raise ValueError(k + " must be 0 or 1")
    if c.get("erd_off") and c.get("vpp.erd"):
        raise ValueError("erd_off conflicts with vpp.erd")
    if c.get("updr_off") and c.get("vpp.updr"):
        raise ValueError("updr_off conflicts with vpp.updr")
    if c.get("vpp.fde", 0) not in (0, 1, 2):
        raise ValueError("vpp.fde must be 0, 1 or 2")
    return c



def sq_cinit(sq):
    result = []
    if "thsqd" in sq:
        result.append(".theory_d = %du" % int(sq["thsqd"]))
    for key, field in SQ_FIELDS.items():
        if sq.get(key) != "on":
            continue
        parts = [".on = 1"]
        if key + "l" in sq:
            parts.append(".layered = %d" % (1 if sq[key + "l"] == "on" else 2))
        if key + "c" in sq:
            cutoffs = sq[key + "c"].split("/")
            parts.append(".ncut = %d, .cut = {%s}" % (
                len(cutoffs), ", ".join(repr(float(x)) + "f" for x in cutoffs)))
        if key + "r" in sq:
            ratios = sq[key + "r"].split("/")
            parts.append(".nratio = %d, .ratio = {%s}" % (
                len(ratios), ", ".join(str(int(x)) + "u" for x in ratios)))
        result.append(".%s = {%s}" % (field, ", ".join(parts)))
    return result


def cinit(name, c):
    if c.get("fmb"):
        raise ValueError("use spec for a finite-model strategy, which has no FofPpCfg")
    check_selection(c)
    check_spb(c)
    check_avatar(c)
    check_lrs(c)
    check_bs(c)
    sel = ["NONE", "NEGATIVE", "POSITIVE", "NEG_LARGEST", "NEG_EQ_LARGEST", "LARGEST",
           "MAXIMAL_NEG", "ALL_NEG_LARGEST", "NEG_EQ_LARGEST_ANY", "VAMP_10", "VAMP_2",
           "VAMP_1002", "VAMP_1003", "VAMP_1004", "VAMP_1010", "SPASS_21", "SPASS_22", "E_30",
           "E_31", "E_32", "E_33", "E_34", "E_35", "LOOKAHEAD_11", "LOOKAHEAD_1011",
           "VAMP_3", "VAMP_4", "VAMP_0", "VAMP_10_BEST", "VAMP_1"]
    sp = ["OCCURRENCE", "FREQUENCY", "REVERSE_FREQUENCY", "ARITY", "REVERSE_ARITY", "UNARY_FIRST",
          "UNARY_FREQUENCY", "CONST_MAX", "CONST_MIN", "CONST_FREQUENCY", "WEIGHTED_FREQUENCY",
          "REVERSE_WEIGHTED_FREQUENCY"]
    kws = ["CONSTANT", "ARITY", "INV_ARITY", "ARITY_SQUARED", "PRECEDENCE", "INV_PRECEDENCE",
           "FREQUENCY", "INV_FREQUENCY", "INV_ARITY_SQUARED"]
    sos = {2: "FOF_SOS_ACTIVE_AXIOMS", 3: "FOF_SOS_ACTIVE_ALL",
           4: "FOF_SOS_ACTIVE_THEORY", 5: "FOF_SOS_ACTIVE_THEORY_ALL"}
    f = ['.name = "%s"' % name, ".select = CNF_SELECT_%s" % sel[c["select"]],
         ".avatar = %d" % c["avatar"], ".sup = %d" % c.get("sup", 1),
         ".discount = %d" % c["discount"]]
    for k in ("lsd", "sac", "lrs", "lrs_joint", "lrs_weight_only", "lrs_admission", "lrs_retroactive", "lpo"):
        if c.get(k):
            f.append(".%s = %d" % (k, c[k]))
    if "lma" in c:
        f.extend([f'.lma = {c["lma"]}', ".lma_explicit = 1"])
    if "lftc" in c:
        f.extend([f'.lftc = {c["lftc"]}', ".lftc_explicit = 1"])
    if c["sp"] != 0:
        f.append(".sp = FOF_SP_%s" % sp[c["sp"]])
    if c["spb"]:
        f.append(".spb = FOF_SPB_%s" % SPB_NAMES[c["spb"]].upper())
    if c["kws"]:
        f.append(".kws = FOF_KWS_%s" % kws[c["kws"]])
    if c["sos"]:
        f.append(".sos = %s" % sos[c["sos"]])
    for k in ("s2a", "s2a_formula", "s2pl", "s2agt", "slsq", "bsr", "fsd", "bsd", "gs", "irw", "urr", "der", "erd_off", "cond", "bce", "no_br",
              "rev_pol", "age_depth",
              "fd_mode", "bd_mode", "fgj", "ep", "etr", "er", "fdi", "rnwc", "unfold_defs", "updr_off", "tgt", "input_eq_resolution", "vq", "vorder",
              "hyp_assume", "otter_fd", "otter_fsr", "split_entry",
              "lcm", "drc", "prc", "doe", "bs_off", "bs_unit", "fs_off", "cts_off", "sims_off", "sfv_off", "flr", "vavatar", "vav_queue", "vav_fsr", "alpa", "cn", "aac_none",
              "amm_off", "anc", "acc", "add", "kmz", "gtg", "gtgl", "nicw", "thi", "thitd", "sstl", "smt", "tha", "ev", "canc", "gve", "theory_flattening", "norm_ineq", "pum"):
        if c.get(k):
            f.append(".%s = %d" % (k, c[k]))
    if "vgen" in c:
        f.append(".vgen = %d, .vgen_explicit = 1" % c["vgen"])
    if c.get("nwc10"):
        f.append(".nwc100 = %d" % (10 * c["nwc10"]))
    if c.get("gtgl") == 0:
        f.append(".gtgl_explicit = 1")
    for k in ("cnf", "nm", "max_lits"):
        if k in c:
            f.append(".%s = %d" % (k, c[k]))
    vpp = [".%s = %d" % (k, c["vpp." + k]) for k in ("tgt", "gsp", "ins", "fde", "updr", "erd", "ss", "sd", "sgt")
           if c.get("vpp." + k)]
    if c.get("vpp.st") is not None:
        vpp.append(".st = %rf" % float(c["vpp.st"]))
    if vpp:
        f.append(".vpp = {%s}" % ", ".join(vpp))
    if c.get("s2at") is not None:
        f.append(".s2at = %rf" % c["s2at"])
    if c.get("lrs_horizon") is not None:
        f.append(".lrs_horizon = %rf" % c["lrs_horizon"])
    f.extend(sq_cinit(c.get("sq", {})))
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
    elif cmd == "follow":
        print(spec(follow(to_cfg(parse(sys.argv[2]), load_options())[0])))
    elif cmd == "cfollow":
        print(cinit(sys.argv[2], follow(to_cfg(parse(sys.argv[3]), load_options())[0])))
    elif cmd == "cinit":
        try:
            print(cinit(sys.argv[2], to_cfg(parse(sys.argv[3]), load_options())[0]))
        except ValueError as exc:
            sys.exit(str(exc))
    elif cmd == "cfgc":
        print(cinit(sys.argv[2], from_spec(sys.argv[3], sys.argv[4:])))
    elif cmd == "table":
        cmd_table(sys.argv[2])
    elif cmd == "options":
        cmd_options(sys.argv[2])
    elif cmd == "slots":
        cmd_slots(sys.argv[2])
    else:
        print(__doc__)
        sys.exit(1)
