// ===================================================================
// SZS + proof output
// ===================================================================

// Competition-clean output: in --szs/--proof mode the bench TU's
// diagnostic chatter is rerouted to stderr and the SZS lines go to the
// preserved real stdout via this stream.
static FILE *g_cli_out = NULL;
static int  g_cli_tptp_mode = 0;
static int  g_cli_want_proof = 0;
static int  g_cli_want_szs = 0;
static int  g_cli_szs_printed = 0;
static const char *g_cli_problem = NULL;
// Wall deadline (atp_now_us) for the proof emission's expensive passes
// (re-derivation, deep citation scans, bridge searches); 0 = none.
static u64 g_cli_emit_deadline_us = 0u;
// Set when the deadline lies past the wall alarm (a one-core slot that
// proves): the emission moves the alarm to the deadline.
static int g_cli_emit_rearm = 0;

// Seconds from now the proof emission may take: the slice's wall left less
// a second, at least one.  A one-core slot's wall is only its limit, and a
// slice that proves ends the schedule, so the emission may run on to the
// schedule's wall: FINDPROOF_EMIT_WALL, in seconds from the slice's launch,
// `elapsed` of them gone.
static double cli_emit_seconds(double wall, double elapsed) {
  double ew = wall;
  g_cli_emit_rearm = 0;
  const char *emw = getenv("FINDPROOF_EMIT_WALL");
  if (emw != NULL && atof(emw) - elapsed > ew) {
    ew = atof(emw) - elapsed;
    g_cli_emit_rearm = 1;
  }
  ew -= 1.0;
  return (ew < 1.0) ? 1.0 : ew;
}

// Negative units in the emitted .pr (main sets it): the engine proves
// several as a CONJUNCTION, so a saturation that joins one of them and
// not another reads QUEUE_EMPTY on an unsatisfiable problem.
static int g_cli_n_goals = 0;

// The knobs a saturation may answer under in a schedule slice or
// through the FOF front end: the WM preset the equational claim rests
// on, front-end switches that only skip a pass (and the passes they
// skip either add consequences or refuse below), and process plumbing.
// Every other THVM_ATP_* knob moves the engine off the configuration
// the claim was argued for.  docs/ATP/saturation.md has the argument.
extern char **environ;
static int cli_env_claim_safe(void) {
  static const char *ok[] = {
    "THVM_ATP_WALDMEISTER", "THVM_ATP_UNFAILING", "THVM_ATP_HORN",
    "THVM_ATP_FOF_SAT", "THVM_ATP_FOF_SAT_WALL",
    "THVM_ATP_FOF_SINE", "THVM_ATP_FOF_SLICE", "THVM_ATP_CANON_INPUT",
    "THVM_ATP_CURRY", "THVM_ATP_SINE", "THVM_ATP_SCHED_MAX_PAR", "THVM_ATP_TYPED_PROOF",
    "THVM_ATP_RSS_ABORT_MB", "THVM_ATP_HISTORY_EXPORT", NULL };
  for (char **e = environ; *e != NULL; e++) {
    if (strncmp(*e, "THVM_ATP_", 9) != 0) {
      continue;
    }
    size_t n = strcspn(*e, "=");
    int hit = 0;
    for (int i = 0; ok[i] != NULL && !hit; i++) {
      hit = strlen(ok[i]) == n && strncmp(*e, ok[i], n) == 0;
    }
    if (!hit) {
      return 0;
    }
  }
  return 1;
}

// The FOF front end's equational table answers for the problem when it
// is the Claessen-Smallbone ifeq encoding of the whole clause set: the
// input read in full (g_fof_claim_why), no or-encoded clause (the or
// lane is sound but not complete), no axiom dropped as oversized, not a
// fof-split branch.  The encoding is then complete as well as sound: a
// Horn set without a model derives every atom of some negative clause
// by unit-resulting steps, each of which the encoding replays as
// rewriting, so its goal is provable.
static int cli_fof_claim_ok(void) {
  return g_fof_claim_why == NULL && g_fof_or_ncl == 0 && !g_fof_or_used &&
         g_fof_dropped_n == 0 && !g_fof_split_child && !g_cli_fof_trivial;
}

// 1 when a saturation (QUEUE_EMPTY) of the equational engine soundly
// reports Satisfiable / CounterSatisfiable; else GaveUp.  The engine
// ran a completeness-preserving configuration and lost no critical
// pair to a bound (g_atp_bench_lossy); the goal is one ground equation
// (an existential goal is decided by BUDGETED narrowing, so its
// saturation witnesses nothing); and every front-end pass that ran
// kept the problem's models: the Horn release only adds consequences,
// while SInE, the equals encoding, definition unfolding and a curry
// drop remove or rewrite axioms and refuse.
static int cli_strategy_complete(void) {
  const char *mw = getenv("THVM_ATP_MAXW");
  // Twee --max-term-size: a per-side hard CP drop, lossy exactly like the
  // -mw sum cap, so a saturation under it certifies nothing (GaveUp, never
  // Satisfiable) -- the dropped CPs could have refuted.
  const char *mts = getenv("THVM_ATP_MAX_TERM_SIZE");
  const char *am = getenv("THVM_ATP_AUTO_MAXW");
  const char *rr = getenv("THVM_ATP_RANDOM_RATIO");
  // Encompassment demodulation drops CPs joined via skolem-ground steps
  // without Twee's simplerThan redundancy discipline, so a saturation
  // under it certifies nothing about the full problem: GaveUp, never
  // Satisfiable.
  const char *en = getenv("THVM_ATP_ENCOMPASS");
  // Simpler-join carries the simplerThan discipline but not the
  // below-peak connectedness side condition of Twee's step3, so its
  // CP drops are not exactly completeness-preserving either: GaveUp,
  // never Satisfiable.
  const char *sj = getenv("THVM_ATP_SIMPLER_JOIN");
  // Pop-time ground-joinability case-split: the discard is a redundancy
  // claim (ground-joinable CPs are redundant), completeness-preserving
  // in theory -- but the implementation is young, and an over-discard
  // would make a saturation certify nothing.  Conservative: GaveUp,
  // never Satisfiable, until the mechanism has corpus history.
  const char *pgj = getenv("THVM_ATP_POP_GJ");
  // THVM_ATP_FOF=0 reads any input with the unit-equality reader, which
  // skips fof() records and misreads a clause of several literals.
  const char *fof = getenv("THVM_ATP_FOF");
  // Without unfailing CP formation (use_unfailing_cp, armed by the WM
  // preset; THVM_ATP_UNFAILING overrides either way) an unorientable
  // equation contributes NO ordered overlaps, so a QUEUE_EMPTY that
  // leaves one in the final rule store certifies nothing -- the missing
  // overlaps could refute.  COL002-5's S-combinator axiom is inherently
  // KBO-unorientable (the unfolding direction duplicates a variable,
  // the folding direction loses the weight-tie lexicographic compare)
  // and the bare tgt slice "saturated" in 8 steps / 0 CPs on the
  // unsatisfiable problem, claiming Satisfiable.
  const char *wmp = getenv("THVM_ATP_WALDMEISTER");
  const char *uf  = getenv("THVM_ATP_UNFAILING");
  u8 unfailing = (uf != NULL && uf[0] != '\0')
                   ? (uf[0] != '0')
                   : (wmp != NULL && wmp[0] != '\0' && wmp[0] != '0');
  if (!unfailing && g_atp_bench_unorient > 0) return 0;
  // A TF1 problem's unit-equality translation (tff_tf1.c) saturating is no
  // model of the problem: type variables range over the whole universe.
  // The TH0 encoding (thf_encode.c) and the arithmetic theory axioms are
  // incomplete, so their saturations witness nothing either.
  if (g_cli_tf1 || g_cli_thf || g_cli_tfa) {
    return 0;
  }
  if (g_atp_bench_lossy != 0u || g_cli_n_goals != 1) {
    return 0;
  }
  if (g_cli_fof_applied && !cli_fof_claim_ok()) {
    return 0;
  }
  if ((g_cli_fof_applied || getenv("FINDPROOF_SLICE") != NULL) &&
      !cli_env_claim_safe()) {
    return 0;
  }
  return !g_cli_goal_existential && !g_cli_sine_applied
      && !g_cli_equals_applied && g_cli_defunfold_n == 0 && !g_curry_dropped
      && (mw == NULL || *mw == '0') && (am == NULL || *am == '0')
      && (mts == NULL || *mts == '0')
      && (rr == NULL || *rr == '0') && (en == NULL || *en == '0')
      && (sj == NULL || *sj == '0') && (pgj == NULL || *pgj == '0')
      && (fof == NULL || *fof != '0');
}

#include "completion_proof.c"

// The internal signature differs from the problem's (quoted atoms,
// hashed long names, curried wide functors): proof text is printed
// through cli_proof_write, which maps every record back.
static int cli_proof_renamed(void) { return g_tp_nren > 0 || g_curry_nfn > 0; }

static void cli_proof_write(FILE *out, const char *text, size_t len) {
  if (g_curry_nfn > 0) {
    size_t ul = 0;
    char *u = tp_uncurry_text(text, len, &ul);
    if (u != NULL) {
      tp_unrename_write(out, u, ul);
      free(u);
      return;
    }
  }
  tp_unrename_write(out, text, len);
}

static void cli_proof_hook(AtpState *s) {
  if (!g_cli_want_proof || g_atp_bench_status != (int)ATP_PROVED) return;
  if (g_cli_emit_rearm) {
    u64 now = atp_now_us();
    u64 left = (g_cli_emit_deadline_us > now) ? g_cli_emit_deadline_us - now : 0u;
    alarm((unsigned)(left / 1000000u) + 30u);
  }
  const PrProblem *pr = (const PrProblem *)g_atp_bench_pr;
  if (pr == NULL) return;
  // The bench's stdout is rerouted to stderr in competition mode; the
  // SZS stream goes to the preserved real stdout (g_cli_out).
  FILE *real_out = (g_cli_out != NULL) ? g_cli_out : stdout;
  if (g_cli_want_szs && !g_cli_szs_printed) {
    // FOF ontology when a conjecture was negated (Theorem); CNF
    // ontology for clausal input (Unsatisfiable).  The status stands
    // whatever the emission below decides.
    char *st_buf = NULL;
    size_t st_len = 0;
    FILE *st_ms = open_memstream(&st_buf, &st_len);
    FILE *st_out = (st_ms != NULL) ? st_ms : real_out;
    fprintf(st_out, "%% SZS status %s for %s\n",
            g_cli_fof_conjecture ? "Theorem" :
            g_cli_tptp_mode      ? "Unsatisfiable" : "Theorem",
            g_cli_problem);
    if (st_ms != NULL) {
      fclose(st_ms);
      if (cli_proof_renamed()) cli_proof_write(real_out, st_buf, st_len);
      else fwrite(st_buf, 1, st_len, real_out);
      free(st_buf);
    }
    fflush(real_out);
    g_cli_szs_printed = 1;
  }
  // The block is built in memory and printed only when every step in it
  // is derived (renamed input identifiers -- quoted atoms, hashed long
  // names -- get the problem's own names back on the way out).
  char *blk_buf = NULL;
  size_t blk_len = 0;
  FILE *out = open_memstream(&blk_buf, &blk_len);
  if (out == NULL) {
    fprintf(stderr, "FindProof: proof withheld: no memory for the proof block\n");
    return;
  }
  const char *deep = getenv("THVM_ATP_PROOF_RESOLVE_DEEP");
  CompletionProofOptions options = {
    .path = g_cli_problem,
    .deadline_us = g_cli_emit_deadline_us,
    .fof = g_cli_fof_applied,
    .shorten = !g_cli_fof_applied && cli_shorten_proof(),
    .resolve_deep = deep == NULL || (deep[0] != '0' && deep[0] != '\0'),
  };
  int ok = completion_write_proof(out, s, pr, options);
  ok = fclose(out) == 0 && ok;
  if (ok) {
    if (cli_proof_renamed()) cli_proof_write(real_out, blk_buf, blk_len);
    else fwrite(blk_buf, 1, blk_len, real_out);
  } else if (g_cli_n_unjust > 0u) {
    fprintf(stderr, "FindProof: proof withheld: %s is not derived from "
            "what it cites\n", g_cli_unjust_what);
  } else {
    fprintf(stderr, "FindProof: proof withheld: no goal reaches $false\n");
  }
  free(blk_buf);
  fflush(real_out);
}

