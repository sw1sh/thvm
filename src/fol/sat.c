// FOL saturation loop (Otter-style given-clause).
//
// Holds a set of clauses split into active (already used for
// inference) + passive (waiting).  Each step:
//   1. Pop a clause from the passive queue.
//   2. Move it to active.
//   3. Generate inferences against every active clause (resolution +
//      paramodulation + factoring + reflex-resolve + eq-factoring),
//      plus the given-clause self-inferences.
//   4. For each derived clause:
//        - empty clause   -> status = PROVED, return.
//        - tautology      -> drop.
//        - subsumed       -> drop.
//        - otherwise      -> push to passive.
//   5. step++; if step >= step_cap, status = ABORTED.
//
// Given-clause selection: pick-best (smallest symbol-count weight
// first, min-heap) with an age-ratio interleave -- every K-th pick
// takes the OLDEST passive clause (FIFO lane) so no clause starves
// (fairness => refutation completeness).  K defaults to 5;
// THVM_FOL_AGE_RATIO=1 restores pure FIFO, =0 pure best-first.
// cnf_set_awr(A, W) replaces it with Vampire's age:weight ratio: A
// age picks, then W weight picks.
//
// Ordered inference restrictions (only when a reduction ordering is
// attached via cnf_set_*): resolution + paramodulation fire only on
// MAXIMAL literals (no other literal strictly greater) unless the
// selection function picked a literal; paramodulation additionally
// only rewrites FROM the larger equation side and never from a
// clause whose selection picked a (negative) literal -- the standard
// superposition discipline.  Without an ordering, inference stays
// unrestricted (the conservative complete default).
//
// Superposition mode (cnf_set_sup, with an ordering): literals compare
// as the superposition calculus orders them (cnf_lit_cmp: an equality
// literal below every predicate literal, equality literals by the
// multiset of their sides, a negative literal counting each side
// twice); factoring and equality factoring run only on eligible
// positive literals of clauses with no selected literal, equality
// resolution only on eligible literals, and paramodulation into an
// equation only into a side that is not strictly smaller than the
// other.
//
// Demodulation by a unit equation l = r runs in the directions the
// ordering allows (cnf_ueq_dirs): l -> r unless l < r or l is a
// variable, r -> l unless l > r or r is a variable (in Vampire's order
// of inferences a variable side counts too); an unorientable
// equation keeps both and checks each instance as it fires.  Without
// an ordering a unit rewrites left to right only.
//
// Discount loop (cnf_set_discount): only ACTIVE clauses simplify.  A
// derived clause is checked against the active set alone and goes to
// passive without backward passes; the subsumption index takes a clause
// as it activates.  At activation the given clause is re-checked for
// subsumption by the active set (it may have become redundant while
// passive), then it subsumes and demodulates the active set backward.
// The Otter default simplifies with and against every stored clause,
// whose cost grows with the passive set (10x fewer steps per second on
// the GEO063-3 run).
//
// Indexing: a per-clause (root label, sign) bloom mask prefilters
// subsumption candidates (a subsumes c only if mask[a] subset of
// mask[c]); forward demodulation walks a dedicated list of active
// unit positive equalities instead of the whole active set.
//
// Literal index (THVM_FOL_INDEX=0 disables): three bucket families
// keyed by (atom root label, sign) replace the two scans that
// dominate 20k+-clause runs (measured on the AGT011+2 pre-pass) --
//   * resolution retrieval: each ACTIVE clause's ELIGIBLE literals
//     (the selected one when the policy picked, else every maximal
//     one) are listed under their key; the given clause's partners
//     come from the complementary buckets, visited in ACTIVATION
//     order, so the candidate set and the generated-clause order are
//     byte-identical to the full cross-scan (a pair with no
//     complementary eligible root-label match generates nothing
//     there: fol_resolve requires complementary signs, and two CTR
//     atoms with different roots never unify).  Clauses with an
//     eligible non-CTR atom (or a literal index past the 8-bit
//     packing) go on an always-visited fallback list; a GIVEN clause
//     with such a literal -- or with an eligible positive equality,
//     whose paramodulation TARGETS are label-unconstrained -- falls
//     back to the full scan for that step.  Active paramod sources
//     live on their own list (idx_peq), so a given without equality
//     literals skips the whole paramodulation sweep.
//   * forward subsumption: every stored clause is listed once under
//     its FIRST literal's key (non-CTR/absent -> wildcard list).  A
//     subsumer maps each of its literals onto a same-key literal of
//     the candidate (substitution preserves a CTR root and the
//     sign), so scanning the buckets of the candidate's keys plus
//     the wildcard list reaches every possible subsumer.  Verdict-
//     identical: existence is scan-order independent.
//   * backward subsumption: every stored clause is listed under each
//     DISTINCT literal key it contains; a fresh clause retrieves the
//     bucket of its own first literal's key.  Entries append in id
//     order, so the visit order matches the full 0..n walk on a
//     candidate superset -- the NULLed-slot set comes out identical.
// The subsumption families are eligibility-independent; the
// resolution family is rebuilt from the active list after any
// cnf_set_* config change (lazily, at the next step).  Any index
// allocation failure permanently clears idx_on: the full scans are
// the ground truth and need no index state.
//
// AVATAR component splitting (cnf_set_avatar / THVM_FOL_AVATAR; engine
// default OFF, the fof-avatar lanes and sup's AVATAR attempts turn it
// on), after Voronkov, "AVATAR: The Architecture for First-Order
// Theorem Provers" (CAV 2014):
//   * SPLIT.  A stored clause C whose literals partition into m >= 2
//     VARIABLE-DISJOINT components C_1 | ... | C_m (no variable spans
//     two parts -- the sound splitting criterion; ground literals are
//     singleton components, so ground splitting is the special case)
//     is replaced by m component clauses, each guarded by a
//     propositional assumption a_g ("component g holds"):  C_g is
//     stored with assumption set {a_g}, and the case analysis is
//     recorded as the SAT split clause  ~A -> a_g1 v ... v a_gm
//     (A = C's own assumption set).  C itself stays in the store as a
//     provenance-only record (cpicked, never given).  Components are
//     named by content through the component index (a hash over the
//     literals, blind to their order and variable names): a re-derived
//     component reuses its guard.  The guard supply is unbounded.
//   * ASSUMPTION TRACKING.  Every inference conclusion carries the
//     union of its parents' assumption sets: sorted guard lists,
//     interned so a clause stores one set id (0 = empty).  The
//     simplifiers respect assumptions: clause D (assumptions B) may
//     subsume / demodulate clause C (assumptions A) only when
//     B is a subset of A -- then (/\B -> D) entails the redundancy of
//     (/\A -> C) exactly as in the unconditional calculus.
//   * CLOSURE.  An empty clause with EMPTY assumptions refutes
//     outright (unchanged).  An empty clause under assumptions A
//     records the SAT refutation clause ~(/\A) -- and, being an empty
//     clause that subsumes under the B-subset gate, sweeps every
//     stored clause of that refuted branch out of the store.  The
//     guard theory {split clauses} u {refutation clauses} lives in one
//     incremental CDCL instance (src/cdcl/): each clause is added as it
//     arises and the instance re-solved, keeping its learnt clauses;
//     UNSAT => the case analysis is exhausted => ATP_PROVED.  The solve
//     has no budget; only the wall deadline stops it.
//   * MODEL-GUIDED ACTIVATION (full AVATAR's focusing discipline).
//     When the theory is satisfiable the solver's MODEL is adopted.  A
//     split extends the model without a solve, since its fresh guards
//     occur in no other SAT clause: when a named component is already
//     TRUE every fresh guard enters FALSE, else only the fresh
//     component holding the earliest literal enters TRUE (the solver's
//     saved phase follows), so one branch of each split is worked at a
//     time.  A clause is ACTIVE iff
//     every guard of its assumption set is TRUE under the current
//     model: the saturation works one branch combination at a time.
//     Inactive clauses are skipped as given (parked, NOT consumed) and
//     as inference partners; they re-enter both pick lanes when a model
//     change flips their guards.  Inference conclusions inherit their
//     parents' assumptions and so are active at birth; a component
//     outside the selected branch is born inactive.  The model is
//     refreshed whenever the theory strengthens
//     against it: after every refutation clause (the refuted branch is
//     a subset of the current model, so the model always moves or the
//     theory closes) and after a recorded split event the model
//     happens to falsify (memoized-component splits).  A solve stopped
//     by the deadline, or out of memory, falls back to the all-TRUE
//     keep-all model: every clause stays active.
//   * TERMINATION / COMPLETENESS.  Soundness never depends on the
//     model (activation only steers the search; every inference
//     stays assumption-tracked).  The SAT theory only strengthens and
//     each new refutation clause excludes the current model
//     permanently, so a model, once abandoned for a refutation, never
//     returns.  Every split clause holds in the model, so each stored
//     original under a TRUE assumption set has a TRUE component: the
//     active clauses cover the input.  Either some branch combination
//     saturates (a genuine model of the input: ATP_QUEUE_EMPTY) or the
//     theory closes (ATP_PROVED).  Within one model the loop is the
//     ordinary fair given-clause saturation.  cnf_saturation_complete
//     verifies every AVATAR invariant on the final model before a
//     saturation may claim Satisfiable / CounterSatisfiable.
//   * SOUNDNESS.  Each stored clause with assumption set A stands for
//     /\A -> C, where a_g stands for the (closed) formula ALL(C_g).
//     Splitting is sound because variable-disjointness makes
//     ALL(C_1 | ... | C_m) equivalent to ALL(C_1) v ... v ALL(C_m):
//     a model satisfies the disjunction clause-wide iff it satisfies
//     some disjunct uniformly -- no instance can mix disjuncts, as no
//     variable crosses components.  Every recorded SAT clause is thus
//     a consequence of the input set: their propositional
//     unsatisfiability over the a_g witnesses the input's
//     unsatisfiability.  Under --proof the refutation prints as TSTP
//     (tools/atp_cli/fof_split.c): avatar_definition, avatar_component_
//     clause, avatar_split_clause, avatar_contradiction_clause, and an
//     avatar_sat_refutation citing an unsatisfiable core of the split
//     and refutation clauses, which CheckProof decides propositionally.
//
// Memory: the state OWNS every FolClause* it stores.  Free via
// cnf_free.

#define CNF_DEFAULT_CAP 64u
#define CNF_AGE_RATIO_DEFAULT 5u

static void cnf_idx_teardown(FolIdx *ix);
static void cnf_gs_free(CnfState *s);
static void cnf_idx_disable(CnfState *s);
static void cnf_backward_subsume(CnfState *s, u32 new_id);
static void cnf_otter_sync(CnfState *s);
static u32 cnf_ueq_dirs_mode(const CnfState *s, Term atom, u8 mode);
static u32 cnf_ueq_dirs_id(CnfState *s, u32 id, u8 mode, KboCmp *cmp);
static void cnf_idx_sub_insert(CnfState *s, u32 id);
static void cnf_retire(CnfState *s, u32 i);
static u8 cnf_recheck_subsumed(CnfState *s, u32 id, u8 pick);
static void cnf_flush_deferred(CnfState *s);
static void cnf_empty_derived(CnfState *s, FolClause *c, FolInference rule,
                              u32 parent_a, u32 parent_b);
static u32 cnf_aset_union(CnfState *s, u32 x, u32 y);
static void cnf_trace_given(CnfState *s, u32 id);
static void cnf_trace_back(const CnfState *s, u32 id);
static u8 cnf_sq_pend(CnfState *s, u32 id);
static void cnf_sq_disable(CnfState *s);
static void cnf_sq_lrs_reset(CnfState *s);
static u8 cnf_sq_lrs_active(const CnfState *s);
static void cnf_sq_lrs_tick(CnfState *s, u32 reach);
static u8 cnf_lrs_excludes(const CnfState *s, const FolClause *c, FolInference rule,
                           u32 a, u32 b, u32 age, u32 weight);
static void cnf_sq_store(CnfState *s, u32 id, u32 main);
static void cnf_pf_set(CnfState *s, u32 id);
static void cnf_pf_start(CnfState *s);
static void cnf_pf_free(CnfState *s);
static void cnf_px_pop(CnfState *s, u32 id);
static void cnf_trace_new(const CnfState *s, const FolClause *c, FolInference rule,
                          u32 parent_a, u32 parent_b, u32 stored_id);
// Unit equation id of s rewrote a clause: a portfolio lane counts the uses of its lemmas.
static void (*g_cnf_use_hook)(const CnfState *s, u32 id) = NULL;
static void cnf_lrs_order_free(CnfLrsOrder *o);
// Vampire's generation order (src/fol/vgen.c, THVM_FOL_VGEN).
static void cnf_vgen_free(CnfState *s);
static u8   cnf_vgen_older(const CnfState *s, u32 a, u32 b);
static u8   cnf_vgen_consider_raw(CnfState *s);
static u8   cnf_vg_urr(const CnfState *s);
static void cnf_otter_admit(CnfState *s, u32 id);
static u8   cnf_split_waits(const CnfState *s);
static u8   cnf_given_split(CnfState *s, u32 given_id);
static u8   cnf_vav_record(const CnfState *s, u32 i);
static u8   cnf_vgen_turn(CnfState *s);
static u8   cnf_vgen_step(CnfState *s, FolClause *c, FolClause *d, u32 unit);
static void cnf_vgen_fd_restore(CnfState *s, FolClause *c);
static void cnf_vgen_fd_begin(CnfState *s, FolClause *c);
static u8   cnf_vgen_requeue(CnfState *s, FolClause *d, FolInference rule, u32 pa, u32 pb,
                             u8 is_sub);
static u8   cnf_vgen_requeue_empty(CnfState *s, FolClause *d, FolInference rule, u32 pa, u32 pb,
                                   u8 is_sub);
static u8   cnf_vgen_intact(const CnfState *s, const FolClause *c);
static void cnf_vgen_turn_as(CnfState *s, const FolClause *c, FolInference rule, u32 pa);
static u8 cnf_vgen_shelve(CnfState *s, u32 id, u8 early);
static u32  cnf_find_trivial_ineq(const FolClause *c);
static u8   cnf_vgen_bdem(CnfState *s, u32 new_id, u32 dirs);
static u8   cnf_vg_bd_on(const CnfState *s);
static void cnf_vgen_simp_active(CnfState *s, u32 id, u8 add);
static void cnf_vgen_on_add(CnfState *s, u32 id, FolInference rule);
static void cnf_fdi_free(CnfState *s);
static u8   cnf_fdi_own(const CnfState *s, const FolClause *c, FolInference rule);
static void cnf_fdi_on_add(CnfState *s, u32 id, u8 own);
static void cnf_fdi_passive(CnfState *s, u32 id);
static void cnf_fdi_generate(CnfState *s);
static void cnf_vgen_on_retire(CnfState *s, u32 id);
static void cnf_vgen_on_park(CnfState *s, u32 id, u32 by);
static void cnf_vgen_on_bind(CnfState *s, u32 g);
static void cnf_vgen_unhold(CnfState *s, u32 id);
static void cnf_vgen_parked_again(CnfState *s, u8 before);
static void cnf_vgen_gone(CnfState *s, const FolClause *c);
static FolClause *cnf_vgen_early(const CnfState *s, const FolClause *c, u8 *taut,
                                 FolInference *rule);
static void cnf_vgen_ct_insert(CnfState *s, u32 slot);
static FolCt *cnf_vgen_ct(const CnfState *s);
static void cnf_vgen_goal_add(CnfState *s, u32 unit);
static u8   cnf_vgen_turning(const CnfState *s);
static void cnf_vgen_activate(CnfState *s, u32 id);
static void cnf_vgen_entry(CnfState *s);
static u8   cnf_vgen_back_on(const CnfState *s);
static void cnf_vgen_model(CnfState *s, const u32 *add, u32 nadd,
                           const u32 *rem, u32 nrem);
static u8   cnf_vgen_reactivate(CnfState *s, u32 id);
static void cnf_vgen_number_as(CnfState *s, u32 id);
static void cnf_vgen_back(CnfState *s, u32 id);
static u8   cnf_vgen_waiting(const CnfState *s, u32 id);
static const u8 *cnf_vgen_order(const CnfState *s, u32 id, u32 *nsel);
static u8  cnf_aset_subset(const CnfState *s, u32 x, u32 y);
static const u32 *cnf_aset_list(const CnfState *s, u32 id, u32 *n);
static void cnf_asets_free(CnfAsets *a);
// Heap-key penalty for clauses with no conjecture ancestry: goal
// descendants form a small cone and always pop first.
// THVM_FOL_GOAL_TIER=0 drops the penalty (flat weight order).
#define CNF_NONGOAL_PENALTY (1u << 20)

// Vampire's NonGoalWeightOptionValue (Shell/Options.cpp:2730-2744)
// takes the integer part of a single-precision value times 100.
fn u32 cnf_parse_nwc(const char *text) {
  if (text == NULL) {
    return 0u;
  }
  char *end;
  float v = strtof(text, &end);
  if (end == text || *end != '\0' || !(v > 0.0f && v <= 400.0f)) {
    return 0u;
  }
  return (u32)(v * 100.0f);
}

fn CnfState *cnf_init(u32 step_cap) {
  CnfState *s = (CnfState *)calloc(1, sizeof(CnfState));
  if (s == NULL) return NULL;
  s->cap = CNF_DEFAULT_CAP;
  s->clauses = (FolClause **)calloc(s->cap, sizeof(FolClause *));
  s->cage    = (u32 *)calloc(s->cap, sizeof(u32));
  s->cweight = (u32 *)calloc(s->cap, sizeof(u32));
  s->cpri    = (u32 *)calloc(s->cap, sizeof(u32));
  s->cmask    = (u64 *)calloc(s->cap, sizeof(u64));
  s->cfunmask = (u64 *)calloc(s->cap, sizeof(u64));
  s->clitcnt  = (u16 *)calloc(s->cap, sizeof(u16));
  s->cpicked = (u8 *)calloc(s->cap, 1);
  s->csel        = (u32 *)calloc(s->cap, sizeof(u32));
  s->cmaxlits    = (u64 *)calloc(s->cap, sizeof(u64));
  s->celig_valid = (u8 *)calloc(s->cap, 1);
  s->cgoal       = (u8 *)calloc(s->cap, 1);
  s->csine       = (u16 *)calloc(s->cap, sizeof(u16));
  s->cnvars      = (u32 *)calloc(s->cap, sizeof(u32));
  s->cassume     = (u32 *)calloc(s->cap, sizeof(u32));
  s->cguard      = (u32 *)calloc(s->cap, sizeof(u32));
  s->cap_parked  = CNF_DEFAULT_CAP;
  s->parked      = (u32 *)calloc(s->cap_parked, sizeof(u32));
  s->cstale      = (u8 *)calloc(s->cap, 1);
  s->cpark_by    = (u32 *)malloc((size_t)s->cap * sizeof(u32));
  if (s->cpark_by != NULL) {
    for (u32 i = 0; i < s->cap; i++) {
      s->cpark_by[i] = ~0u;
    }
  }
  s->cret_by     = (u32 *)malloc((size_t)s->cap * 2u * sizeof(u32));
  if (s->cret_by != NULL) {
    for (u32 i = 0; i < 2u * s->cap; i++) {
      s->cret_by[i] = ~0u;
    }
  }
  s->cindexed    = (u8 *)calloc(s->cap, 1);
  s->ceqo        = (u8 *)calloc(s->cap, 1);
  s->cap_active = CNF_DEFAULT_CAP;
  s->active = (u32 *)calloc(s->cap_active, sizeof(u32));
  s->cap_passive = CNF_DEFAULT_CAP;
  s->passive = (u32 *)calloc(s->cap_passive, sizeof(u32));
  s->cap_pheap = CNF_DEFAULT_CAP;
  s->pheap = (u32 *)calloc(s->cap_pheap, sizeof(u32));
  s->cap_apq = CNF_DEFAULT_CAP;
  s->apq = (u32 *)calloc(s->cap_apq, sizeof(u32));
  s->cap_ueq = CNF_DEFAULT_CAP;
  s->ueq = (u32 *)calloc(s->cap_ueq, sizeof(u32));
  s->ueq_lhs = (Term *)calloc(s->cap_ueq, sizeof(Term));
  s->ueq_rhs = (Term *)calloc(s->cap_ueq, sizeof(Term));
  s->ueq_lhs_mask = (u64 *)calloc(s->cap_ueq, sizeof(u64));
  s->ueq_ori = (u8 *)calloc(s->cap_ueq, sizeof(u8));
  s->trace_cap = CNF_DEFAULT_CAP;
  s->trace = (FolTrace *)calloc(s->trace_cap, sizeof(FolTrace));
  s->cap_deferred = CNF_DEFAULT_CAP;
  s->deferred_free = (FolClause **)calloc(s->cap_deferred, sizeof(FolClause *));
  if (s->clauses == NULL || s->cage == NULL || s->cweight == NULL || s->cpri == NULL ||
      s->cmask == NULL || s->cfunmask == NULL || s->clitcnt == NULL ||
      s->cpicked == NULL || s->csel == NULL || s->cmaxlits == NULL ||
      s->celig_valid == NULL || s->cgoal == NULL ||
      s->cnvars == NULL || s->cassume == NULL || s->cguard == NULL ||
      s->parked == NULL || s->cstale == NULL || s->cpark_by == NULL ||
      s->cret_by == NULL || s->cindexed == NULL || s->ceqo == NULL ||
      s->active == NULL || s->passive == NULL ||
      s->pheap == NULL || s->apq == NULL || s->ueq == NULL ||
      s->ueq_lhs == NULL || s->ueq_rhs == NULL || s->ueq_lhs_mask == NULL ||
      s->ueq_ori == NULL || s->trace == NULL ||
      s->deferred_free == NULL) {
    free(s->clauses); free(s->cage); free(s->cweight); free(s->cpri);
    free(s->cmask); free(s->cfunmask); free(s->clitcnt); free(s->cpicked);
    free(s->csel); free(s->cmaxlits); free(s->celig_valid); free(s->cgoal);
    free(s->csine); free(s->s2a_sym_slvl);
    free(s->cnvars); free(s->cassume); free(s->cguard);
    free(s->parked); free(s->cstale); free(s->cpark_by); free(s->cret_by); free(s->cindexed); free(s->ceqo);
    free(s->active); free(s->passive); free(s->pheap); free(s->apq); free(s->ueq);
    free(s->ueq_lhs); free(s->ueq_rhs); free(s->ueq_lhs_mask); free(s->ueq_ori);
    free(s->trace);
  cnf_sq_disable(s); free(s->deferred_free); free(s);
    return NULL;
  }
  s->age_ratio = CNF_AGE_RATIO_DEFAULT;
  {
    const char *e = getenv("THVM_FOL_AGE_RATIO");
    if (e != NULL) s->age_ratio = (u32)atoi(e);
  }
  s->goal_tier = 1u;
  {
    const char *e = getenv("THVM_FOL_GOAL_TIER");
    if (e != NULL && e[0] == '0') s->goal_tier = 0u;
  }
  s->idx_on = 1u;
  {
    const char *e = getenv("THVM_FOL_INDEX");
    if (e != NULL && e[0] == '0') s->idx_on = 0u;
  }
  s->bdem_dt_on = 1u;
  {
    const char *e = getenv("THVM_FOL_BDEM_TREE");
    if (e != NULL && e[0] == '0') s->bdem_dt_on = 0u;
  }
  s->fsub_dt_on = 1u;
  {
    const char *e = getenv("THVM_FOL_FSUB_TREE");
    if (e != NULL && e[0] == '0') s->fsub_dt_on = 0u;
  }
  s->demod_dt_on = 1u;
  {
    const char *e = getenv("THVM_FOL_DEMOD_TREE");
    if (e != NULL && e[0] == '0') s->demod_dt_on = 0u;
  }
  s->tod_on = 1u;
  {
    const char *e = getenv("THVM_FOL_DEMOD_DIAGRAM");
    if (e != NULL && e[0] == '0') s->tod_on = 0u;
  }
  // AVATAR: engine default OFF; THVM_FOL_AVATAR=1 turns it on for
  // every CnfState (the both-modes test lever; =2 scopes guard spend
  // to input + conjecture-descended clauses), and the FOF clausal
  // pre-pass enables it explicitly via cnf_set_avatar unless =0.
  {
    const char *e = getenv("THVM_FOL_AVATAR");
    s->avatar_on = (e == NULL) ? 0u : (u8)atoi(e);
  }
  {
    const char *e = getenv("THVM_FOL_SAC");
    s->sac = (e != NULL && atoi(e) != 0) ? 1u : 0u;
  }
  // Limited-resource strategy: engine default OFF; the FOF clausal
  // pre-pass turns it on via cnf_set_lrs (THVM_FOL_LRS).
  s->lrs_on = 0u; s->lrs_wcap = ~0u; s->lrs_dropped = 0u;
  s->lrs_est = NULL; s->lrs_est_ctx = NULL; s->lrs_pops = 0u;
  // Set of support (THVM_FOL_SOS=1): inferences need a conjecture-
  // descended parent.  OFF by default (unrestricted saturation).
  {
    const char *e = getenv("THVM_FOL_SOS");
    s->sos_on = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1u : 0u;
  }
  s->nwc100 = cnf_parse_nwc(getenv("THVM_FOL_NWC"));
  {
    const char *e = getenv("THVM_FOL_VQ");
    if (e != NULL && e[0] != '\0' && e[0] != '0') cnf_set_vq(s, e[0] == '2' ? 2u : 1u);
  }
  {
    const char *e = getenv("THVM_FOL_LCM");
    if (e != NULL && e[0] != '\0') cnf_set_lcm(s, (u8)atoi(e));
  }
  cnf_set_vavatar(s, getenv("THVM_FOL_VAVATAR"));
  {
    const char *e = getenv("THVM_FOL_VGEN");
    if (e != NULL && e[0] != '\0' && e[0] != '0') cnf_set_vgen(s, 1u);
  }
  {
    const char *e = getenv("THVM_FOL_DRC");
    s->drc = (e != NULL && e[0] >= '0' && e[0] <= '3') ? (u8)(e[0] - '0') : CNF_DRC_ORDERING;
    e = getenv("THVM_FOL_DOE");
    s->doe = (e != NULL && e[0] == '1') ? 1u : 0u;
    e = getenv("THVM_FOL_BS");
    s->bs_off = (e != NULL && e[0] == '0') ? 1u : 0u;
    s->bs_unit = e != NULL && (strcmp(e, "2") == 0 || strcmp(e, "unit_only") == 0);
    e = getenv("THVM_FOL_FS");
    s->fs_off = (e != NULL && e[0] == '0') ? 1u : 0u;
    e = getenv("THVM_FOL_SIMS");
    s->sims_off = (e != NULL && e[0] == '0') ? 1u : 0u;
    e = getenv("THVM_FOL_LMA");
    s->lma = e != NULL && strcmp(e, "1") == 0;
    e = getenv("THVM_FOL_SFV");
    s->sfv_off = e != NULL && strcmp(e, "0") == 0;
    e = getenv("THVM_FOL_FLR");
    s->flr = (e != NULL && e[0] == '1') ? 1u : 0u;
    e = getenv("THVM_FOL_FSD");
    s->fsd = e != NULL && strcmp(e, "1") == 0;
    e = getenv("THVM_FOL_BSD");
    s->bsd = e != NULL && strcmp(e, "1") == 0;
    e = getenv("THVM_FOL_GS");
    s->gs_on = e != NULL && strcmp(e, "1") == 0;
    e = getenv("THVM_FOL_IRW");
    s->irw = e != NULL && strcmp(e, "1") == 0;
  }
  if (s->idx_on) {
    s->cact   = (u32 *)calloc(s->cap, sizeof(u32));
    s->cpeq   = (u8 *)calloc(s->cap, 1);
    s->cfbl   = (u8 *)calloc(s->cap, 1);
    s->cstamp = (u32 *)calloc(s->cap, sizeof(u32));
    s->cflag  = (u8 *)calloc(s->cap, 1);
    if (s->cact == NULL || s->cpeq == NULL || s->cfbl == NULL ||
        s->cstamp == NULL || s->cflag == NULL) cnf_idx_disable(s);
  }
  s->mask_fine = s->idx_on;
  s->step_cap = (step_cap == 0u) ? 1u << 30 : step_cap;
  s->status = ATP_RUNNING;
  return s;
}

// --- forward-demodulation provenance (proof mode) ---------------------
// cnf_forward_demod normalizes every derived clause before it is
// stored; the trace records only the generating inference, so without
// these steps a proof record would claim the NORMALIZED clause from
// parents that yield only the raw one (CSR021+1's resolution record
// carrying an uncited plus(n2,n1) -> n3 rewrite).
static void cnf_fd_free(CnfFdRec *r) {
  if (r == NULL) return;
  if (r->pre != NULL) fol_clause_free(r->pre);
  for (u32 k = 0; k + 1u < r->n; k++)
    if (r->mid[k] != NULL) fol_clause_free(r->mid[k]);
  free(r->rule);
  free(r->mid);
  memset(r, 0, sizeof *r);
}

typedef struct FolSccS FolScc;
typedef struct FolSmtS FolSmt;
static void fol_scc_free(FolScc *cc);
static void fol_smt_free(FolSmt *z);

fn void cnf_free(CnfState *s) {
  if (s == NULL) return;
  cnf_pf_free(s);
  cnf_vgen_free(s);
  for (u32 i = 0; i < s->n; i++) {
    if (s->clauses[i] != NULL) fol_clause_free(s->clauses[i]);
    if (s->corpse != NULL && s->corpse[i] != NULL) fol_clause_free(s->corpse[i]);
  }
  free(s->corpse);
  for (u32 i = 0; s->fdrec != NULL && i < s->fdrec_cap; i++) {
    if (s->fdrec[i] == NULL) continue;
    cnf_fd_free(s->fdrec[i]);
    free(s->fdrec[i]);
  }
  free(s->fdrec);
  cnf_fd_free(&s->fd_pend);
  // Drain any deferred frees still pending.
  for (u32 i = 0; i < s->n_deferred; i++) {
    if (s->deferred_free[i] != NULL) fol_clause_free(s->deferred_free[i]);
  }
  if (s->bdem_dt != NULL) {
    fol_dt_free(s->bdem_dt);
    free(s->bdem_dt);
  }
  for (u32 k = 0u; k < 2u; k++) {
    if (s->fsub_dt[k] != NULL) {
      fol_dt_free(s->fsub_dt[k]);
      free(s->fsub_dt[k]);
    }
  }
  if (s->demod_dt != NULL) {
    fol_dt_free(s->demod_dt);
    free(s->demod_dt);
  }
  for (u32 k = 0u; k < s->cap_tod; k++) {
    free(s->ueq_tod[k].nodes);
  }
  free(s->ueq_tod);
  free(s->entry_order);
  free(s->clauses);
  free(s->cage);
  free(s->cweight);
  free(s->cpri);
  free(s->cmask);
  free(s->cfunmask);
  free(s->clitcnt);
  free(s->cpicked);
  free(s->csel);
  free(s->sel_tags);
  free(s->cmaxlits);
  free(s->celig_valid);
  free(s->cgoal);
  free(s->nwc_symbols);
  free(s->csine);
  free(s->s2a_sym_slvl);
  free(s->cnvars);
  free(s->cassume);
  free(s->cguard);
  free(s->split_pos);
  free(s->split_neg);
  free(s->split_orig);
  free(s->split_slot);
  free(s->refut_mask);
  free(s->refut_id);
  free(s->refut_sig);
  free(s->ar_units);
  free(s->smt_units);
  free(s->guard_comp);
  free(s->guard_hash);
  free(s->comp_slot);
  free(s->model);
  cnf_asets_free(&s->asets);
  cdcl_free(s->sat);
  vsat_free(s->vsat);
  cnf_gs_free(s);
  for (u32 g = 0; g < s->n_guards && s->vav_comp != NULL; g++) {
    fol_clause_free(s->vav_comp[g]);
  }
  free(s->vav_comp);
  free(s->vav_name);
  free(s->vav_lvl);
  free(s->vav_sel);
  free(s->vav_atom);
  free(s->vav_sticky);
  free(s->vav_seen);
  fol_scc_free(s->vav_cc);
  fol_smt_free(s->vav_z);
  free(s->parked);
  free(s->cstale);
  free(s->cpark_by);
  free(s->cret_by);
  free(s->cindexed);
  free(s->ceqo);
  free(s->active);
  free(s->passive);
  free(s->pheap);
  free(s->apq);
  free(s->ueq);
  free(s->flr_cl);
  free(s->flr_key);
  free(s->flr_cp);
  free(s->flr_next);
  free(s->flr_lhs);
  free(s->flr_rhs);
  free(s->flr_osign);
  free(s->flr_part);
  free(s->flr_part_h);
  free(s->flr_part_next);
  free(s->ueq_lhs);
  free(s->ueq_rhs);
  free(s->ueq_lhs_mask);
  free(s->ueq_ori);
  free(s->ueq_wc);
  free(s->deferred_free);
  free(s->trace);
  cnf_idx_teardown(&s->idx_res);
  cnf_idx_teardown(&s->idx_fsd);
  cnf_idx_teardown(&s->idx_sub);
  cnf_idx_teardown(&s->idx_peq_lhs);
  cnf_idx_teardown(&s->idx_unit);
  cnf_idx_teardown(&s->idx_fsub);
  cnf_idx_teardown(&s->idx_bsub);
  cnf_idx_teardown(&s->idx_bsub_f);
  cnf_idx_teardown(&s->idx_bdem);
  cnf_idx_teardown(&s->idx_demod);
  free(s->idx_peq_var);
  free(s->idx_fb);
  free(s->idx_fsub_wc);
  free(s->cact);
  free(s->cpeq);
  free(s->cfbl);
  free(s->cstamp);
  free(s->cflag);
  free(s->ctouched);
  cnf_lrs_order_free(&s->lrs_order[0]);
  cnf_lrs_order_free(&s->lrs_order[1]);
  free(s->lrs_marks);
  free(s);
}

static void cnf_grow(u32 *cap, u8 **arr, u32 elsz) {
  u32 new_cap = (*cap) * 2u;
  void *new_arr = realloc(*arr, (size_t)new_cap * elsz);
  if (new_arr != NULL) {
    *arr = (u8 *)new_arr;
    *cap = new_cap;
  }
}

#define CNF_TERM_MAX_DEPTH 256u

// Symbol-count weight: every CTR node and every variable counts 1,
// plus 1 per literal.  The pick-best heap key -- smaller = simpler =
// picked earlier.
static u32 cnf_term_symcount_d(Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) return 1u;
  u32 w = 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) w += cnf_term_symcount_d(term_ctr_at(t, i), depth + 1u);
  return w;
}

static u32 cnf_term_symcount(Term t) {
  return cnf_term_symcount_d(t, 0u);
}

static u32 cnf_clause_weight(const FolClause *c) {
  u32 w = 0u;
  for (u32 i = 0; i < c->n_lits; i++)
    w += 1u + cnf_term_symcount(c->lits[i].atom);
  return w;
}

// (root label, sign) bloom mask.  Clause a can multiset-subsume
// clause c only if every (label, sign) bit of a appears in c, i.e.
// mask[a] & ~mask[c] == 0.  A one-word necessary condition that
// prunes the O(n) subsumption walks before the exponential matcher.
static u64 cnf_clause_mask(const FolClause *c) {
  u64 m = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    u32 lab = (term_tag(a) == TAG_CTR) ? term_ext(a) : 0xFFFFFFu;
    u32 h = lab * 2654435761u + (u32)c->lits[i].sign * 97u;
    m |= 1ull << (h & 63u);
  }
  return m;
}

// Argument-fingerprint mask (the mask_fine family, latched with the
// index at init): the syntactic matcher maps a pattern literal onto a
// target literal root-for-root, argument position by position, so
// every σ-stable pattern feature must be present verbatim in the
// target --
//   coarse   (label, sign)                  every literal
//   fine     (label, sign, pos, arg root)   every CTR argument
// A pattern's variable argument requires nothing (it binds anything)
// and a frozen target variable satisfies nothing (a pattern CTR never
// matches it), so ONE bit set works for both roles and the legacy
// subset test stays: mask[a] & ~mask[c] != 0 refutes "a subsumes c".
// The fine bits are what discriminate the AGT-class flood clauses,
// which share their (label, sign) multiset and differ only in ground
// constants.
static u64 cnf_clause_mask_fine(const FolClause *c) {
  u64 m = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    u32 lab = (term_tag(a) == TAG_CTR) ? term_ext(a) : 0xFFFFFFu;
    u32 h = lab * 2654435761u + (u32)c->lits[i].sign * 97u;
    m |= 1ull << (h & 63u);
    if (term_tag(a) != TAG_CTR) continue;
    u32 n = term_ctr_n(a);
    // An equation's sides share one position under symmetric subsumption.
    u8 sym = g_fol_eq_sym && fol_atom_is_eq(a);
    for (u32 p = 0; p < n; p++) {
      Term ap = term_ctr_at(a, p);
      if (term_tag(ap) != TAG_CTR) continue;
      u32 hf = (h ^ (((sym ? 0u : p) + 1u) * 0x85EBCA6Bu)) + term_ext(ap) * 2246822519u;
      m |= 1ull << (hf & 63u);
    }
  }
  return m;
}

static u64 cnf_mask_for(const CnfState *s, const FolClause *c) {
  return s->mask_fine ? cnf_clause_mask_fine(c) : cnf_clause_mask(c);
}

static u16 cnf_clause_litcnt(const FolClause *c) {
  u32 pos = 0u, neg = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].sign == 0u) pos++;
    else neg++;
  }
  if (pos > 255u) pos = 255u;
  if (neg > 255u) neg = 255u;
  return (u16)((pos << 8) | neg);
}

// A clause's forward-redundancy prefilter features (cmask, cfunmask,
// cweight and clitcnt of a stored clause), computed once per candidate
// and shared by the subsumption and subsumption-resolution passes.
typedef struct {
  u64 mask;
  u64 funmask;
  u32 weight;
  u16 litcnt;
  u16 nvars;
} CnfClauseSig;

static u8  cnf_vg_fs_on(const CnfState *s);
static u32 cnf_fs_subsumer(CnfState *s, const FolClause *c, u32 ca, u8 ns);
static u32 cnf_fs_cutter(CnfState *s, const FolClause *c, u32 ca, u8 ns, u32 *cut);

static inline int cnf_wall_fired(void);

// The depth cutoff for weights cannot truncate the variable census.
static u32 cnf_deep_nvars(const FolClause *c) {
  TermMemo seen = {0};
  Term local[REWRITE_WALK_INL];
  Term *stack = local;
  u32 n = 0u, cap = REWRITE_WALK_INL;
  u32 vars = 0u, ticks = 0u;
  for (u32 j = 0u; j < c->n_lits; j++) {
    stack[n++] = c->lits[j].atom;
    while (n) {
      Term t = stack[--n];
      if ((++ticks & 8191u) == 0u && cnf_wall_fired()) {
        g_cnf_late = 1u;
        vars = FOL_MAX_VAR;
        goto done;
      }
      switch (term_tag(t)) {
        case TAG_FVR: {
          if (term_ext(t) >= vars) {
            vars = term_ext(t) < FOL_MAX_VAR ? term_ext(t) + 1u : FOL_MAX_VAR + 1u;
          }
          break;
        }
        case TAG_CTR: {
          if (term_memo_seen(&seen, t, 0u)) {
            break;
          }
          u32 arity = term_ctr_n(t);
          while (n + arity > cap) {
            stack = term_stack_grow(stack, local, &cap, sizeof *stack);
          }
          for (u32 i = 0u; i < arity; i++) {
            stack[n++] = term_ctr_at(t, i);
          }
          break;
        }
        default: {
          break;
        }
      }
    }
  }
done:
  term_memo_free(&seen);
  term_stack_release(stack, local);
  return vars;
}

typedef struct {
  TermMemo terms;
  u32 visits;
  u16 nvars;
} CnfSigMemo;

// One-way matching preserves every fixed symbol and every edge between
// two fixed symbols inside a term. Skip atom edges (depth zero) so that
// swapping an equation's sides never changes the required bits.
fn void cnf_sig_edge(u64 *funmask, u32 lab, u32 i, Term child, u32 depth) {
  if (depth != 0u && term_tag(child) == TAG_CTR) {
    u32 h = (lab * 0x9e3779b1u + i * 0x85ebca6bu) ^ (term_ext(child) * 0xc2b2ae35u);
    *funmask |= 1ull << (h >> 26u);
  }
}

// The mask and variable maximum need each node once. Count the weight
// again for every occurrence, at its own distance from the cutoff.
static u32 cnf_term_sig_walk(Term t, u32 depth, u64 *funmask, CnfSigMemo *memo) {
  if (term_tag(t) != TAG_CTR) {
    if (term_tag(t) == TAG_FVR && term_ext(t) >= memo->nvars) {
      memo->nvars = term_ext(t) < FOL_MAX_VAR ? term_ext(t) + 1u : FOL_MAX_VAR + 1u;
    }
    return 1u;
  }
  if (depth >= CNF_TERM_MAX_DEPTH) {
    *funmask = ~0ull;
    memo->nvars = UINT16_MAX;
    return 1u;
  }
  u8 remember = ++memo->visits > 128u;
  if (remember && (g_cnf_late || (!(memo->visits & 8191u) && cnf_wall_fired()))) {
    g_cnf_late = 1u;
    *funmask = ~0ull;
    return 1u;
  }
  u64 weight;
  if (remember && term_memo(&memo->terms, t, depth, &weight, 0u)) {
    return (u32)weight;
  }
  u32 lab = term_ext(t);
  *funmask |= 1ull << ((lab * 2654435761u) & 63u);
  u32 w = 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    Term child = term_ctr_at(t, i);
    cnf_sig_edge(funmask, lab, i, child, depth);
    w += cnf_term_sig_walk(child, depth + 1u, funmask, memo);
  }
  if (remember) {
    weight = w;
    term_memo(&memo->terms, t, depth, &weight, 1u);
  }
  return w;
}

static u32 cnf_term_sig_d(Term t, u32 depth, u64 *funmask) {
  if (term_tag(t) != TAG_CTR) {
    return 1u;
  }
  if (depth >= CNF_TERM_MAX_DEPTH) {
    *funmask = ~0ull;
    return 1u;
  }
  u32 lab = term_ext(t);
  *funmask |= 1ull << ((lab * 2654435761u) & 63u);
  u32 w = 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    Term child = term_ctr_at(t, i);
    cnf_sig_edge(funmask, lab, i, child, depth);
    w += cnf_term_sig_d(child, depth + 1u, funmask);
  }
  return w;
}

static void cnf_clause_sig(const CnfState *s, const FolClause *c, CnfClauseSig *g) {
  CnfSigMemo memo = {0};
  u64 f = 0ull;
  u32 w = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    w += 1u + cnf_term_sig_walk(c->lits[i].atom, 0u, &f, &memo);
  }
  term_memo_free(&memo.terms);
  g->nvars   = memo.nvars == UINT16_MAX ? cnf_deep_nvars(c) : memo.nvars;
  g->mask    = cnf_mask_for(s, c);
  g->funmask = f;
  g->weight  = w;
  g->litcnt  = cnf_clause_litcnt(c);
}

static void cnf_stored_sig(const CnfState *s, u32 id, CnfClauseSig *g) {
  g->mask    = s->cmask[id];
  g->funmask = s->cfunmask[id];
  g->weight  = s->cweight[id];
  g->litcnt  = s->clitcnt[id];
  g->nvars   = s->cnvars[id];
}

// --- literal index (see the header comment) --------------------------

// Bucket key for a literal: atoms are CTR terms (callers route
// non-CTR atoms to the wildcard/fallback paths before keying).
static u64 cnf_idx_key(Term atom, u8 sign) {
  return 1ull + (((u64)term_ext(atom) << 1) | (u64)sign);
}

// Fine subsumption key: (root label, sign, arg0 fingerprint).  The
// fingerprint is the first argument's root label, or CNF_ARG_VAR for
// a variable argument, or CNF_ARG_NONE for arity 0.  Substitution
// preserves a CTR argument's root and can only instantiate VAR, so
//   pattern arg0 = CTR(r)  ->  matched target arg0 = CTR(r)
//   pattern arg0 = VAR     ->  matched target arg0 = anything
// which the two retrieval sides below exploit (target vars are
// frozen: a pattern CTR argument never matches them).
#define CNF_ARG_VAR  0xFFFFFFFEull
#define CNF_ARG_NONE 0xFFFFFFFDull

static u64 cnf_idx_fine_key(Term atom, u8 sign, u64 arg0) {
  u64 h = (((u64)term_ext(atom) << 1) | (u64)sign) + 0x9E37u;
  h = h * 0x100000001B3ull ^ arg0;
  return 1ull + (h << 8 >> 8);   // keep clear of the 0 = empty marker
}

// The literal's own arg0/arg1 fingerprints (insert side / pattern side).
static u64 cnf_idx_arg0(Term atom) {
  if (term_ctr_n(atom) == 0u) return CNF_ARG_NONE;
  Term a0 = term_ctr_at(atom, 0u);
  return (term_tag(a0) == TAG_CTR) ? (u64)term_ext(a0) : CNF_ARG_VAR;
}

static u64 cnf_idx_arg1(Term atom) {
  if (term_ctr_n(atom) < 2u) return CNF_ARG_NONE;
  Term a1 = term_ctr_at(atom, 1u);
  return (term_tag(a1) == TAG_CTR) ? (u64)term_ext(a1) : CNF_ARG_VAR;
}

static u64 cnf_idx_fsub_key(Term atom, u8 sign, u64 a0, u64 a1) {
  u64 h = (((u64)term_ext(atom) << 1) | (u64)sign) + 0x9E37u;
  h = (h * 0x100000001B3ull) ^ a0;
  h = (h * 0x100000001B3ull) ^ a1;
  return 1ull + (h << 8 >> 8);
}

// Literal keys leave the high bit clear. A conditional empty clause
// subsumes only targets containing its first guard and has no pivot.
static u64 cnf_idx_refutation_key(u32 guard) {
  return (1ull << 63) | guard;
}

// The keys under which a stored equation matching this target literal
// with its arguments swapped sits (g_fol_eq_sym, symmetric subsumption).
static u32 cnf_idx_fsub_swapped(Term atom, u8 sign, u64 a0, u64 a1, u64 *cand) {
  u32 n = 0u;
  if (!g_fol_eq_sym || !fol_atom_is_eq(atom)) {
    return 0u;
  }
  if (a1 != CNF_ARG_VAR && a1 != CNF_ARG_NONE) {
    cand[n++] = cnf_idx_fsub_key(atom, sign, a1, CNF_ARG_NONE);
  }
  if (a0 != CNF_ARG_VAR && a0 != CNF_ARG_NONE) {
    cand[n++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_VAR, a0);
  }
  return n;
}

static void cnf_idx_reset(FolIdx *ix) {
  for (u32 i = 0; i < ix->cap; i++) ix->slots[i].n = 0u;
}

static void cnf_idx_teardown(FolIdx *ix) {
  for (u32 i = 0; i < ix->cap; i++) free(ix->slots[i].ents);
  free(ix->slots);
  ix->slots = NULL;
  ix->cap = ix->n_used = 0u;
}

// Find the bucket for `key`; when `create` is set, claim an empty
// slot (growing the table past 75% load).  Returns NULL when absent
// (create == 0) or on allocation failure (caller disables idx_on).
static FolIdxBucket *cnf_idx_bucket(FolIdx *ix, u64 key, u8 create) {
  if (ix->cap == 0u) {
    if (!create) return NULL;
    ix->cap = 256u;
    ix->slots = (FolIdxBucket *)calloc(ix->cap, sizeof(FolIdxBucket));
    if (ix->slots == NULL) { ix->cap = 0u; return NULL; }
  }
  for (;;) {
    u32 mask = ix->cap - 1u;
    u32 i = (u32)(key * 0x9E3779B97F4A7C15ull >> 32) & mask;
    for (;;) {
      FolIdxBucket *b = &ix->slots[i];
      if (b->key == key) return b;
      if (b->key == 0ull) {
        if (!create) return NULL;
        if (ix->n_used * 4u >= ix->cap * 3u) break;   // grow first
        b->key = key;
        ix->n_used++;
        return b;
      }
      i = (i + 1u) & mask;
    }
    // Rehash into a doubled table (buckets move; entry arrays are
    // carried over by pointer).
    u32 ncap = ix->cap * 2u;
    FolIdxBucket *ns = (FolIdxBucket *)calloc(ncap, sizeof(FolIdxBucket));
    if (ns == NULL) return NULL;
    for (u32 k = 0; k < ix->cap; k++) {
      FolIdxBucket *ob = &ix->slots[k];
      if (ob->key == 0ull) continue;
      u32 j = (u32)(ob->key * 0x9E3779B97F4A7C15ull >> 32) & (ncap - 1u);
      while (ns[j].key != 0ull) j = (j + 1u) & (ncap - 1u);
      ns[j] = *ob;
    }
    free(ix->slots);
    ix->slots = ns;
    ix->cap = ncap;
  }
}

// Append an entry; returns 0 on allocation failure.
static u8 cnf_idx_push(FolIdx *ix, u64 key, u64 ent) {
  FolIdxBucket *b = cnf_idx_bucket(ix, key, 1u);
  if (b == NULL) return 0u;
  if (b->n >= b->cap) {
    u32 nc = (b->cap == 0u) ? 8u : b->cap * 2u;
    void *ne = realloc(b->ents, (size_t)nc * sizeof(u64));
    if (ne == NULL) return 0u;
    b->ents = (u64 *)ne;
    b->cap = nc;
  }
  b->ents[b->n++] = ent;
  return 1u;
}

// Append an entry if it differs from the bucket tail (O(1) per-clause dedup
// when all entries for one clause id are inserted consecutively).
static u8 cnf_idx_push_unique(FolIdx *ix, u64 key, u64 ent) {
  FolIdxBucket *b = cnf_idx_bucket(ix, key, 1u);
  if (b == NULL) return 0u;
  if (b->n > 0u && b->ents[b->n - 1u] == ent) return 1u;
  if (b->n >= b->cap) {
    u32 nc = (b->cap == 0u) ? 8u : b->cap * 2u;
    void *ne = realloc(b->ents, (size_t)nc * sizeof(u64));
    if (ne == NULL) return 0u;
    b->ents = (u64 *)ne;
    b->cap = nc;
  }
  b->ents[b->n++] = ent;
  return 1u;
}

static u8 cnf_u32_push(u32 **arr, u32 *n, u32 *cap, u32 v) {
  if (*n >= *cap) {
    u32 nc = (*cap == 0u) ? 16u : *cap * 2u;
    void *na = realloc(*arr, (size_t)nc * sizeof(u32));
    if (na == NULL) return 0u;
    *arr = (u32 *)na;
    *cap = nc;
  }
  (*arr)[(*n)++] = v;
  return 1u;
}

// Any failure to keep the index complete falls back to the full
// scans for good -- a partial index would silently drop inferences.
static void cnf_idx_disable(CnfState *s) {
  s->idx_on = 0u;
}

// --- passive priority heap (min by (cweight, id)) -------------------

// Vampire's GoalAffinity of a clause with cgoal bits g (Kernel/Inference.hpp:41-54):
// CONJECTURE above ASSUMPTION above AXIOM above DISTANT_AXIOM, an included one.
static inline u8 cnf_vq_input_type(u8 g) {
  return (g & 1u) ? 3u : (g & 2u) ? 2u : (g & CNF_MAIN_AXIOM) ? 1u : 0u;
}

static u8 cnf_pq_less_key(const CnfState *s, u32 a, u32 b, u32 wa, u32 wb) {
  if (wa != wb) {
    return wa < wb;
  }
  if (s->vq_on) {
    // Vampire WeightQueue::lessThan: weight, age, input type (goal first), number.
    if (s->cage[a] != s->cage[b]) return (s->cage[a] < s->cage[b]) ? 1u : 0u;
    u8 ta = cnf_vq_input_type(s->cgoal[a]), tb = cnf_vq_input_type(s->cgoal[b]);
    if (ta != tb) return (ta > tb) ? 1u : 0u;
  }
  return cnf_vgen_older(s, a, b);   // tie: older first
}

static u8 cnf_pq_less(const CnfState *s, u32 a, u32 b) {
  return cnf_pq_less_key(s, a, b, s->cpri[a], s->cpri[b]);
}

static void cnf_lrs_order_push(CnfLrsOrder *o, u32 id) {
  if (!o->valid) {
    return;
  }
  if (o->npend == o->cap_pend) {
    u32 cap = o->cap_pend ? 2u * o->cap_pend : 64u;
    u32 *p = (u32 *)realloc(o->pend, (size_t)cap * sizeof(u32));
    if (p == NULL) {
      o->valid = 0u;
      return;
    }
    o->pend = p;
    o->cap_pend = cap;
  }
  o->pend[o->npend++] = id;
}

// The heap gave up its top `id`: the least of the sorted entries and the
// pending ones.
static void cnf_lrs_order_pop(const CnfState *s, CnfLrsOrder *o, u32 id) {
  if (!o->valid) {
    return;
  }
  for (u32 i = o->npend; i > 0u; i--) {
    if (o->pend[i - 1u] == id) {
      o->pend[i - 1u] = o->pend[--o->npend];
      return;
    }
  }
  if (o->head < o->n && o->ids[o->head] == id) {
    o->head++;
    return;
  }
  if (o->retired && s->clauses[id] == NULL) {
    o->retired--;
    return;
  }
  o->valid = 0u;
}

static void cnf_lrs_order_free(CnfLrsOrder *o) {
  free(o->ids);
  free(o->tmp);
  free(o->pend);
  memset(o, 0, sizeof *o);
}

static void cnf_pq_push(CnfState *s, u32 id) {
  if (s->n_pheap >= s->cap_pheap) {
    cnf_grow(&s->cap_pheap, (u8 **)&s->pheap, sizeof(u32));
    if (s->n_pheap >= s->cap_pheap) {   // OOM: FIFO lane still holds id
      s->lrs_order[0].valid = 0u;
      return;
    }
  }
  u32 i = s->n_pheap++;
  s->pheap[i] = id;
  while (i > 0u) {
    u32 parent = (i - 1u) / 2u;
    if (!cnf_pq_less(s, s->pheap[i], s->pheap[parent])) break;
    u32 tmp = s->pheap[i]; s->pheap[i] = s->pheap[parent]; s->pheap[parent] = tmp;
    i = parent;
  }
  cnf_lrs_order_push(&s->lrs_order[0], id);
}

static u32 cnf_pq_pop(CnfState *s) {
  if (s->n_pheap == 0u) return ~0u;
  u32 top = s->pheap[0];
  cnf_lrs_order_pop(s, &s->lrs_order[0], top);
  s->n_pheap--;
  if (s->n_pheap > 0u) {
    s->pheap[0] = s->pheap[s->n_pheap];
    u32 i = 0u;
    for (;;) {
      u32 l = 2u * i + 1u, r = l + 1u, m = i;
      if (l < s->n_pheap && cnf_pq_less(s, s->pheap[l], s->pheap[m])) m = l;
      if (r < s->n_pheap && cnf_pq_less(s, s->pheap[r], s->pheap[m])) m = r;
      if (m == i) break;
      u32 tmp = s->pheap[i]; s->pheap[i] = s->pheap[m]; s->pheap[m] = tmp;
      i = m;
    }
  }
  return top;
}

static u8 cnf_apq_less_key(const CnfState *s, u32 a, u32 b, u32 wa, u32 wb) {
  if (s->s2a_coeff > 0u) {
    u64 ka = (u64)(s->age_depth ? s->cage[a] : a) +
             (u64)s->s2a_coeff * (u64)s->csine[a];
    u64 kb = (u64)(s->age_depth ? s->cage[b] : b) +
             (u64)s->s2a_coeff * (u64)s->csine[b];
    if (ka != kb) {
      return (ka < kb) ? 1u : 0u;
    }
  } else if (s->cage[a] != s->cage[b]) {
    return (s->cage[a] < s->cage[b]) ? 1u : 0u;
  }
  if (wa != wb) {
    return wa < wb;
  }
  if (s->vq_on && cnf_vq_input_type(s->cgoal[a]) != cnf_vq_input_type(s->cgoal[b])) {
    // Vampire AgeQueue::lessThan
    return (cnf_vq_input_type(s->cgoal[a]) > cnf_vq_input_type(s->cgoal[b])) ? 1u : 0u;
  }
  return cnf_vgen_older(s, a, b);
}

static u8 cnf_apq_less(const CnfState *s, u32 a, u32 b) {
  return cnf_apq_less_key(s, a, b, s->cpri[a], s->cpri[b]);
}

static void cnf_apq_push(CnfState *s, u32 id) {
  if (s->n_apq >= s->cap_apq) {
    cnf_grow(&s->cap_apq, (u8 **)&s->apq, sizeof(u32));
    if (s->n_apq >= s->cap_apq) {
      s->lrs_order[1].valid = 0u;
      return;
    }
  }
  u32 i = s->n_apq++;
  s->apq[i] = id;
  while (i > 0u) {
    u32 parent = (i - 1u) / 2u;
    if (!cnf_apq_less(s, s->apq[i], s->apq[parent])) break;
    u32 tmp = s->apq[i]; s->apq[i] = s->apq[parent]; s->apq[parent] = tmp;
    i = parent;
  }
  cnf_lrs_order_push(&s->lrs_order[1], id);
}

static u32 cnf_apq_pop(CnfState *s) {
  if (s->n_apq == 0u) return ~0u;
  u32 top = s->apq[0];
  cnf_lrs_order_pop(s, &s->lrs_order[1], top);
  s->n_apq--;
  if (s->n_apq > 0u) {
    s->apq[0] = s->apq[s->n_apq];
    u32 i = 0u;
    for (;;) {
      u32 l = 2u * i + 1u, r = l + 1u, m = i;
      if (l < s->n_apq && cnf_apq_less(s, s->apq[l], s->apq[m])) m = l;
      if (r < s->n_apq && cnf_apq_less(s, s->apq[r], s->apq[m])) m = r;
      if (m == i) break;
      u32 tmp = s->apq[i]; s->apq[i] = s->apq[m]; s->apq[m] = tmp;
      i = m;
    }
  }
  return top;
}

// s2a (Vampire sine_to_age): max SInE level over a term's TAG_CTR
// symbols; a goal-unreachable symbol (or one past the table) contributes
// ATP_S2A_REMOTE_LVL.  Variables contribute 0.
static u16 cnf_term_sine_level_d(const CnfState *s, Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) return 0u;
  u32 lab = term_ext(t);
  u16 best = fol_label_is_eq(lab) ? 0u :
             ((lab < s->s2a_n_labels &&
               s->s2a_sym_slvl[lab] != ATP_REL_LEVEL_REMOTE)
              ? (u16)s->s2a_sym_slvl[lab] : (u16)ATP_S2A_REMOTE_LVL);
  if (best > (u16)ATP_S2A_REMOTE_LVL) best = (u16)ATP_S2A_REMOTE_LVL;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    u16 c = cnf_term_sine_level_d(s, term_ctr_at(t, i), depth + 1u);
    if (c > best) best = c;
  }
  return best;
}

static u16 cnf_term_sine_level(const CnfState *s, Term t) {
  return cnf_term_sine_level_d(s, t, 0u);
}

// s2a / slsq: per-clause SInE level = max over its literals' atoms.  0 when off
// (byte-identical default: no table, no coefficient or cutoff).
static u16 cnf_clause_sine_level(const CnfState *s, const FolClause *c) {
  if ((s->s2a_coeff == 0u && s->slsq_cutoff == 0u) || s->s2a_sym_slvl == NULL) {
    return 0u;
  }
  u16 best = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    u16 c2 = cnf_term_sine_level(s, c->lits[i].atom);
    if (c2 > best) best = c2;
  }
  return best;
}

// s2a: install the per-symbol SInE level table (label-indexed, computed
// by the CLI D-relation over the input clauses) and arm the age-lane
// postponement with coefficient `coeff`.  Copies the table.  A NULL
// table, zero length, or coeff 0 leaves s2a off (engine byte-identical).
fn void cnf_set_sine_levels(CnfState *s, const u8 *levels, u32 n_labels,
                            u32 coeff) {
  if (s == NULL) return;
  free(s->s2a_sym_slvl);
  s->s2a_sym_slvl = NULL;
  s->s2a_n_labels = 0u;
  s->s2a_coeff    = 0u;
  if (levels == NULL || n_labels == 0u || coeff == 0u) return;
  s->s2a_sym_slvl = (u8 *)malloc((size_t)n_labels);
  if (s->s2a_sym_slvl == NULL) return;
  memcpy(s->s2a_sym_slvl, levels, (size_t)n_labels);
  s->s2a_n_labels = n_labels;
  s->s2a_coeff    = coeff;
  s->n_apq = 0u;
  s->lrs_order[1].valid = 0u;
  for (u32 i = 0u; i < s->n; i++) {
    if (s->clauses[i] != NULL) {
      s->csine[i] = cnf_clause_sine_level(s, s->clauses[i]);
      if (!s->cpicked[i]) {
        cnf_apq_push(s, i);
      }
    }
  }
  if (getenv("THVM_ATP_S2A_DUMP") != NULL) {
    u32 h0 = 0u, h1 = 0u, hk = 0u;
    for (u32 i = 0; i < n_labels; i++) {
      u8 lv = levels[i];
      if (lv == 0u) h0++;
      else if (lv == 1u) h1++;
      else if (lv != ATP_REL_LEVEL_REMOTE) hk++;
    }
    fprintf(stderr, "S2A(fof) armed coeff=%u: reached L0=%u L1=%u L2+=%u "
            "(unreached symbols -> REMOTE penalty)\n", coeff, h0, h1, hk);
  }
}

static void cnf_slsq_collect_term(Term t, u32 *syms, u32 *nsym, u32 max_syms,
                                  u32 *max_lab, u32 depth) {
  if (depth > 64u || term_tag(t) != TAG_CTR) {
    return;
  }
  u32 lab = term_ext(t);
  if (!fol_label_is_eq(lab)) {
    if (lab > *max_lab) {
      *max_lab = lab;
    }
    u8 seen = 0u;
    for (u32 i = 0u; i < *nsym; i++) {
      if (syms[i] == lab) {
        seen = 1u;
        break;
      }
    }
    if (!seen && *nsym < max_syms) {
      syms[(*nsym)++] = lab;
    }
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    cnf_slsq_collect_term(term_ctr_at(t, i), syms, nsym, max_syms, max_lab,
                          depth + 1u);
  }
}

// Compute per-symbol SInE levels over the currently loaded clauses in `s`
// (after TGT / preprocessing so TGT constants participate), arm Vampire's
// sine_level_split_queue (cutoff `cutoff`), and stamp s->csine[i] on every
// live clause.  Seeds from all-negative clauses (falling back to cgoal).
fn void cnf_arm_slsq(CnfState *s, u32 cutoff) {
  if (s == NULL) {
    return;
  }
  s->slsq_cutoff = 0u;
  s->slsq_turn = 0u;
  if (cutoff == 0u || s->n == 0u) {
    return;
  }
  enum { SLSQ_CS = 64 };
  u32 ncl = s->n;
  u32 (*csym)[SLSQ_CS] = (u32 (*)[SLSQ_CS])malloc((size_t)ncl * sizeof *csym);
  u32 *csym_n = (u32 *)calloc((size_t)ncl, sizeof(u32));
  if (csym == NULL || csym_n == NULL) {
    free(csym);
    free(csym_n);
    return;
  }
  u32 max_lab = 0u;
  for (u32 i = 0u; i < ncl; i++) {
    const FolClause *c = s->clauses[i];
    if (c == NULL) {
      continue;
    }
    for (u32 li = 0u; li < c->n_lits; li++) {
      cnf_slsq_collect_term(c->lits[li].atom, csym[i], &csym_n[i], SLSQ_CS,
                            &max_lab, 0u);
    }
  }
  u32 n_labels = max_lab + 1u;
  if (n_labels == 0u || n_labels > (1u << 20)) {
    free(csym);
    free(csym_n);
    return;
  }
  u32 *gen   = (u32 *)calloc((size_t)n_labels, sizeof(u32));
  u8  *reach = (u8 *)calloc((size_t)n_labels, 1u);
  u8  *lvl   = (u8 *)malloc((size_t)n_labels);
  if (gen == NULL || reach == NULL || lvl == NULL) {
    free(csym); free(csym_n); free(gen); free(reach); free(lvl);
    return;
  }
  memset(lvl, ATP_REL_LEVEL_REMOTE, (size_t)n_labels);
  for (u32 i = 0u; i < ncl; i++) {
    for (u32 k = 0u; k < csym_n[i]; k++) {
      gen[csym[i][k]]++;
    }
  }
  u32 n_seed = 0u;
  for (u32 pass = 0u; pass < 2u && n_seed == 0u; pass++) {
    for (u32 i = 0u; i < ncl; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || c->n_lits == 0u) {
        continue;
      }
      u8 sd = 0u;
      if (pass == 0u) {
        sd = 1u;
        for (u32 li = 0u; li < c->n_lits; li++) {
          if (!c->lits[li].sign) {
            sd = 0u;
            break;
          }
        }
      } else {
        sd = cnf_goal(s, i);
      }
      if (!sd) {
        continue;
      }
      n_seed++;
      for (u32 k = 0u; k < csym_n[i]; k++) {
        u32 sy = csym[i][k];
        if (lvl[sy] == ATP_REL_LEVEL_REMOTE) {
          lvl[sy] = 0u;
        }
        reach[sy] = 1u;
      }
    }
  }
  if (n_seed > 0u) {
    const u32 gt = 1u, rc = 64u;
    const double tol = 1.5;
    for (u32 rd = 0u; rd < 64u; rd++) {
      u8 grew = 0u;
      for (u32 i = 0u; i < ncl; i++) {
        if (csym_n[i] == 0u) {
          continue;
        }
        u32 min_all = 0xffffffffu, min_ex = 0xffffffffu;
        for (u32 k = 0u; k < csym_n[i]; k++) {
          u32 g = gen[csym[i][k]];
          if (g < min_all) min_all = g;
          if (g > gt && g < min_ex) min_ex = g;
        }
        u32 mingen = (min_ex <= rc) ? min_ex : min_all;
        u8 hit = 0u;
        for (u32 k = 0u; k < csym_n[i] && !hit; k++) {
          u32 sy = csym[i][k];
          if (!reach[sy]) continue;
          if (gen[sy] <= gt || (double)gen[sy] <= tol * (double)mingen) {
            hit = 1u;
          }
        }
        if (!hit) {
          continue;
        }
        for (u32 k = 0u; k < csym_n[i]; k++) {
          u32 sy = csym[i][k];
          if (lvl[sy] == ATP_REL_LEVEL_REMOTE) {
            lvl[sy] = (u8)(rd + 1u);
            reach[sy] = 1u;
            grew = 1u;
          }
        }
      }
      if (!grew) {
        break;
      }
    }
    free(s->s2a_sym_slvl);
    s->s2a_sym_slvl = lvl;
    s->s2a_n_labels = n_labels;
    s->slsq_cutoff  = cutoff;
    for (u32 i = 0u; i < ncl; i++) {
      if (s->clauses[i] != NULL) {
        s->csine[i] = cnf_clause_sine_level(s, s->clauses[i]);
      }
    }
    if (s->s2a_coeff > 0u) {
      s->n_apq = 0u;
      s->lrs_order[1].valid = 0u;
      for (u32 i = 0u; i < s->n; i++) {
        if (s->clauses[i] != NULL && !s->cpicked[i]) {
          cnf_apq_push(s, i);
        }
      }
    }
    lvl = NULL;
  }
  free(csym);
  free(csym_n);
  free(gen);
  free(reach);
  free(lvl);
}

static void cnf_fd_clear_pending(CnfState *s) {
  s->fd_pend_final = NULL;
  cnf_fd_free(&s->fd_pend);
}

static u8 cnf_fd_refused(CnfState *s) {
  cnf_fd_clear_pending(s);
  fol_lost(FOL_LOST_ALLOC);
  s->status = ATP_ABORTED;
  return 0u;
}

static u8 cnf_fd_reserve(CnfState *s, u32 cap) {
  CnfFdRec *r = &s->fd_pend;
  u32 *rule = (u32 *)realloc(r->rule, (size_t)cap * sizeof(u32));
  if (rule == NULL) {
    return cnf_fd_refused(s);
  }
  r->rule = rule;
  if (cap > 1u) {
    FolClause **mid = (FolClause **)realloc(r->mid, (size_t)(cap - 1u) * sizeof(FolClause *));
    if (mid == NULL) {
      return cnf_fd_refused(s);
    }
    r->mid = mid;
  }
  r->cap = cap;
  return 1u;
}

// The pending chain owns the clause before each rewrite.
static u8 cnf_fd_pend_push(CnfState *s, FolClause *c, u32 rule_id) {
  CnfFdRec *r = &s->fd_pend;
  if (r->n == r->cap && !cnf_fd_reserve(s, r->n ? 2u * r->n : 1u)) {
    fol_clause_free(c);
    return 0u;
  }
  if (r->n == 0u) {
    r->pre = c;
  } else {
    r->mid[r->n - 1u] = c;
  }
  r->rule[r->n++] = rule_id;
  return 1u;
}

// Attach the rewrite history before publishing its conclusion.
static u8 cnf_fd_attach(CnfState *s, u32 id, const FolClause *c) {
  if (s->fd_pend_final == NULL || c != s->fd_pend_final) {
    return 1u;
  }
  s->fd_pend_final = NULL;
  if (id >= s->fdrec_cap) {
    u32 nc = (s->fdrec_cap == 0u) ? 1024u : s->fdrec_cap;
    while (nc <= id) {
      nc *= 2u;
    }
    CnfFdRec **na = (CnfFdRec **)realloc(s->fdrec, (size_t)nc * sizeof(CnfFdRec *));
    if (na == NULL) {
      return cnf_fd_refused(s);
    }
    for (u32 i = s->fdrec_cap; i < nc; i++) {
      na[i] = NULL;
    }
    s->fdrec = na;
    s->fdrec_cap = nc;
  }
  CnfFdRec *r = (CnfFdRec *)malloc(sizeof(CnfFdRec));
  if (r == NULL) {
    return cnf_fd_refused(s);
  }
  *r = s->fd_pend;
  memset(&s->fd_pend, 0, sizeof s->fd_pend);
  s->fdrec[id] = r;
  return 1u;
}

// Internal: append clause + record trace metadata.  Used by every
// inference path so the provenance DAG stays consistent.
// The pick-best key of a clause of weight w (cnf_clause_weight).  Non-goal
// deprioritization: multiplicative Vampire-style nwc when set (key = w *
// nwc), else the legacy additive tier penalty.  Under cnf_set_vq the key is
// Vampire's weightForClauseSelection (Kernel/Clause.cpp:615-627): the
// literal weights alone (w less one per literal) times the coefficient's
// numerator for a non-goal clause, its denominator for a goal descendant;
// keep the existing scale for whole tenths, including LRS weight caps.
// Clause::computeWeightForClauseSelection from the literal weights vw:
// Vampire's nwc defaults to 10 (Shell/Options.cpp, NonGoalWeightOptionValue).
// Unsigned and wrapping, as Vampire's is.
static u32 cnf_vq_wcs(const CnfState *s, u32 vw, u8 goal) {
  u32 nwc = s->nwc100 ? s->nwc100 : 1000u;
  u32 factor = (goal & 1u) ? 100u : nwc;
  return vw * (nwc % 10u == 0u ? factor / 10u : factor);
}

// Kernel/Clause.cpp:596-608 checks function symbols below the literal,
// including nonconstant functions. Goal ancestry itself is unchanged.
static int cnf_nwc_init(CnfState *s, u32 labels) {
  u64 *bits = calloc(((u64)labels + 63u) / 64u, sizeof(u64));
  if (bits == NULL) {
    return 0;
  }
  free(s->nwc_symbols);
  s->nwc_symbols = bits;
  s->nwc_labels = labels;
  return 1;
}

static u8 cnf_nwc_visit(const CnfState *s, Term t, u32 depth, int mark) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  u32 lab = term_ext(t);
  if (depth && lab < s->nwc_labels) {
    u64 bit = 1ull << (lab & 63u);
    if (mark) {
      s->nwc_symbols[lab >> 6u] |= bit;
    } else if (s->nwc_symbols[lab >> 6u] & bit) {
      return 1u;
    }
  }
  u32 n = term_ctr_n(t);
  for (u32 j = 0u; j < n; j++) {
    if (cnf_nwc_visit(s, term_ctr_at(t, j), depth + 1u, mark)) {
      return 1u;
    }
  }
  return 0u;
}

static void cnf_nwc_mark(CnfState *s, const FolClause *c) {
  for (u32 i = 0u; i < c->n_lits; i++) {
    cnf_nwc_visit(s, c->lits[i].atom, 0u, 1);
  }
}

static u8 cnf_nwc_goal(const CnfState *s, const FolClause *c, u8 goal) {
  if (s->nwc_symbols == NULL || !(goal & 1u)) {
    return goal;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (cnf_nwc_visit(s, c->lits[i].atom, 0u, 0)) {
      return goal;
    }
  }
  return goal & ~1u;
}

static u32 cnf_pri_key(const CnfState *s, const FolClause *c, u32 w, u8 goal) {
  if (s->vq_on) {
    return cnf_vq_wcs(s, w - c->n_lits, cnf_nwc_goal(s, c, goal));
  }
  return ((goal & CNF_GOAL) || s->goal_tier == 0u) ? w
         : (s->nwc100 != 0u) ? (u32)(((u64)w * s->nwc100) / 100u)
                             : w + CNF_NONGOAL_PENALTY;
}

// Vampire's simplifying inferences keep their main premise's age
// (Kernel/Inference.cpp:426-452; subsumption resolution's main premise
// is the clause that loses the literal, SATSubsumptionAndResolution.cpp
// :764-776).  A simplification names that premise here for the clause
// it adds next; cnf_add_clause_traced takes it, under Vampire mode.
static u32 g_cnf_age_of = FOL_NO_PARENT;

static u8 cnf_reject_vars(const CnfState *s, const FolClause *c) {
  if (s->var_limit != 0u &&
      (s->proxy_only ? cnf_deep_nvars(c) : fol_clause_nvars(c)) > s->var_limit) {
    fol_lost(FOL_LOST_VARS);
    return 1u;
  }
  return 0u;
}

static u8 cnf_inference_goal(const CnfState *s, u8 goal, u32 parent_a, u32 parent_b) {
  if (parent_a != FOL_NO_PARENT) goal |= s->cgoal[parent_a] & ~CNF_THEORY_AXIOM;
  if (parent_b != FOL_NO_PARENT) goal |= s->cgoal[parent_b] & ~CNF_THEORY_AXIOM;
  return goal;
}

// cindexed, next to its bits 1 (indexed) and 2 (activated).
enum { CNF_LA_START = 4u, CNF_SOS_TOTAL = 8u, CNF_UEQ_INDEXED = 16u, CNF_VAV_NONSPLIT = 32u,
       CNF_THEORY_CONFLICT = 64u, CNF_THEORY_DERIVED = 128u };

// Clause::isPureTheoryDescendant: a theory axiom, or derived from such alone.
// A split component is not (Splitter.cpp:1195).
static u8 cnf_theory_only(const CnfState *s, u32 id) {
  return (s->cgoal[id] & CNF_THEORY_AXIOM) || (s->cindexed[id] & CNF_THEORY_DERIVED);
}

static u8 cnf_folded_input(const CnfState *s, FolInference rule, u32 parent) {
  if (rule != FOL_INF_EVAL || s->norm_ineq != 2u || parent == FOL_NO_PARENT ||
      s->trace[parent].rule != FOL_INF_NORM_INEQ) {
    return 0u;
  }
  u32 source = s->trace[parent].parent_a;
  return source != FOL_NO_PARENT && (s->trace[source].rule == FOL_INF_INPUT ||
                                     s->trace[source].rule == FOL_INF_THEORY_FLATTENING);
}

// The age source of a generating rule's conclusion: its premises' ages plus
// one, whatever became of them since. A conclusion stored earlier in the
// same activation can simplify a premise away, and Vampire builds the
// inference from the premises it held (Kernel/Inference.cpp:397-407).
#define CNF_AGE_GENERATED  0xFFFFFFFEu
#define CNF_AGE_URR_PREFIX 0xFFFFFFFDu

static u32 cnf_inference_age(const CnfState *s, FolInference rule,
                             u32 parent_a, u32 parent_b, u32 age_of) {
  // URResolution.cpp:149-168 emits one many-premise inference. The binary
  // proof prefix accumulates the maximum age without counting a generation.
  if (age_of == CNF_AGE_URR_PREFIX) {
    return s->cage[parent_a] > s->cage[parent_b] ? s->cage[parent_a] : s->cage[parent_b];
  }
  u8 generated = age_of == CNF_AGE_GENERATED;
  if (generated) {
    age_of = FOL_NO_PARENT;
  }
  u32 age = (rule == FOL_INF_INPUT) ? s->age_next : 0u;
  if ((rule == FOL_INF_SPLIT || rule == FOL_INF_NORM_INEQ || rule == FOL_INF_THEORY_FLATTENING ||
       rule == FOL_INF_GS || rule == FOL_INF_IRW || cnf_folded_input(s, rule, parent_a)) &&
      parent_a != FOL_NO_PARENT) {
    age = s->cage[parent_a];
  } else if (s->vq_on && age_of != FOL_NO_PARENT) {
    age = s->cage[age_of];
  } else if (s->ev_exact && parent_a != FOL_NO_PARENT &&
             (rule == FOL_INF_EVAL || rule == FOL_INF_POLYEVAL || rule == FOL_INF_CANCEL || rule == FOL_INF_GVE ||
              (rule == FOL_INF_REFLEX && !generated))) {
    // Cautious simplifications of the selected clause, which may stay.
    age = s->cage[parent_a];
  } else if (s->vq_on && rule == FOL_INF_DEMOD && parent_b != FOL_NO_PARENT) {
    // Vampire: a simplifying inference keeps its main premise's age
    // (Kernel/Inference.cpp:434-442); a demodulation's is the rewritten clause.
    age = s->cage[parent_b];
  } else if (s->vgen != NULL && rule != FOL_INF_INPUT && !generated &&
             ((parent_b != FOL_NO_PARENT) ? s->clauses[parent_b] == NULL
                                          : (parent_a != FOL_NO_PARENT && s->clauses[parent_a] == NULL))) {
    // Every other simplifying inference keeps its main premise's age too
    // (Kernel/Inference.cpp:425-441): the premise it replaced, retired.
    age = s->cage[(parent_b != FOL_NO_PARENT) ? parent_b : parent_a];
  } else if (rule != FOL_INF_INPUT && rule != FOL_INF_FDEF) {
    u32 a_age = (parent_a != FOL_NO_PARENT) ? s->cage[parent_a] : 0u;
    u32 b_age = (parent_b != FOL_NO_PARENT) ? s->cage[parent_b] : 0u;
    age = (a_age > b_age ? a_age : b_age) + 1u;
  }
  return age;
}

static i32 cnf_add_clause_sig(CnfState *s, FolClause *c, FolInference rule,
                              u32 parent_a, u32 parent_b, const CnfClauseSig *known) {
  u32 age_of = g_cnf_age_of;
  // A replay-only prefix is retired before it can ever be a given.
  u8 proof_prefix = age_of == CNF_AGE_URR_PREFIX && s && s->proxy_only;
  g_cnf_age_of = FOL_NO_PARENT;
  if (s == NULL || c == NULL || cnf_reject_vars(s, c)) return -1;
  if (s->proxy_only) {
    for (u32 i = 0u; i < c->n_lits; i++) {
      if (fol_atom_is_eq(c->lits[i].atom)) {
        // No superposition or demodulation targets exist for earlier inputs.
        s->status = ATP_ABORTED;
        return -1;
      }
    }
  }
  // Assumption set: the parents' union.  Component clauses get their
  // {guard} singleton patched in by the splitter.
  u32 asum = cnf_aset_union(s,
      (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
      (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  if (asum == ~0u) {
    fol_lost(FOL_LOST_ALLOC);
    return -1;
  }
  if (s->n_passive >= s->cap_passive) {
    cnf_grow(&s->cap_passive, (u8 **)&s->passive, sizeof(u32));
    if (s->n_passive >= s->cap_passive) {
      fol_lost(FOL_LOST_ALLOC);
      return -1;
    }
  }
  if (s->n >= s->cap) {
    // Grow the parallel per-clause arrays together, bumping cap only
    // when every realloc lands (each success is committed so a
    // partial failure can't leak).
    u32 nc = s->cap * 2u;
    void *na = realloc(s->clauses, (size_t)nc * sizeof(FolClause *));
    if (na != NULL) s->clauses = (FolClause **)na;
    void *ng_age = realloc(s->cage, (size_t)nc * sizeof(u32));
    if (ng_age != NULL) s->cage = (u32 *)ng_age;
    void *nw = realloc(s->cweight, (size_t)nc * sizeof(u32));
    if (nw != NULL) s->cweight = (u32 *)nw;
    void *nq = realloc(s->cpri, (size_t)nc * sizeof(u32));
    if (nq != NULL) s->cpri = (u32 *)nq;
    void *nm = realloc(s->cmask, (size_t)nc * sizeof(u64));
    if (nm != NULL) s->cmask = (u64 *)nm;
    void *nfm = realloc(s->cfunmask, (size_t)nc * sizeof(u64));
    if (nfm != NULL) s->cfunmask = (u64 *)nfm;
    void *nlc = realloc(s->clitcnt, (size_t)nc * sizeof(u16));
    if (nlc != NULL) s->clitcnt = (u16 *)nlc;
    void *np = realloc(s->cpicked, (size_t)nc);
    if (np != NULL) s->cpicked = (u8 *)np;
    void *ns = realloc(s->csel, (size_t)nc * sizeof(u32));
    if (ns != NULL) s->csel = (u32 *)ns;
    void *nx = realloc(s->cmaxlits, (size_t)nc * sizeof(u64));
    if (nx != NULL) s->cmaxlits = (u64 *)nx;
    void *nv = realloc(s->celig_valid, (size_t)nc);
    if (nv != NULL) s->celig_valid = (u8 *)nv;
    void *ng = realloc(s->cgoal, (size_t)nc);
    if (ng != NULL) s->cgoal = (u8 *)ng;
    void *nsi = realloc(s->csine, (size_t)nc * sizeof(u16));
    if (nsi != NULL) s->csine = (u16 *)nsi;
    void *nn = realloc(s->cnvars, (size_t)nc * sizeof(u32));
    if (nn != NULL) s->cnvars = (u32 *)nn;
    void *nu = realloc(s->cassume, (size_t)nc * sizeof(u32));
    if (nu != NULL) s->cassume = (u32 *)nu;
    void *nb = realloc(s->cguard, (size_t)nc * sizeof(u32));
    if (nb != NULL) s->cguard = (u32 *)nb;
    void *nl = realloc(s->cstale, (size_t)nc);
    if (nl != NULL) s->cstale = (u8 *)nl;
    void *npb = realloc(s->cpark_by, (size_t)nc * sizeof(u32));
    if (npb != NULL) s->cpark_by = (u32 *)npb;
    void *nrb = realloc(s->cret_by, (size_t)nc * 2u * sizeof(u32));
    if (nrb != NULL) s->cret_by = (u32 *)nrb;
    void *nxi = realloc(s->cindexed, (size_t)nc);
    if (nxi != NULL) s->cindexed = (u8 *)nxi;
    void *neo = realloc(s->ceqo, (size_t)nc);
    if (neo != NULL) s->ceqo = (u8 *)neo;
    void *nd = NULL;
    if (s->corpse != NULL) {
      nd = realloc(s->corpse, (size_t)nc * sizeof(FolClause *));
      if (nd != NULL) s->corpse = (FolClause **)nd;
    }
    if (s->idx_on) {
      void *ia = realloc(s->cact,   (size_t)nc * sizeof(u32));
      void *ip = realloc(s->cpeq,   (size_t)nc);
      void *ib = realloc(s->cfbl,   (size_t)nc);
      void *is = realloc(s->cstamp, (size_t)nc * sizeof(u32));
      void *ig = realloc(s->cflag,  (size_t)nc);
      if (ia != NULL) s->cact   = (u32 *)ia;
      if (ip != NULL) s->cpeq   = (u8 *)ip;
      if (ib != NULL) s->cfbl   = (u8 *)ib;
      if (is != NULL) s->cstamp = (u32 *)is;
      if (ig != NULL) s->cflag  = (u8 *)ig;
      if (ia == NULL || ip == NULL || ib == NULL || is == NULL || ig == NULL)
        cnf_idx_disable(s);
      else {
        memset(s->cpeq + s->n, 0, (size_t)(nc - s->n));
        memset(s->cfbl + s->n, 0, (size_t)(nc - s->n));
        memset(s->cflag + s->n, 0, (size_t)(nc - s->n));
        for (u32 i = s->n; i < nc; i++) { s->cact[i] = 0u; s->cstamp[i] = 0u; }
      }
    }
    if (na == NULL || ng_age == NULL || nw == NULL || nq == NULL || nm == NULL ||
        nfm == NULL || nlc == NULL || np == NULL ||
        ns == NULL || nx == NULL || nv == NULL || ng == NULL ||
        nn == NULL || nu == NULL || nb == NULL || nl == NULL ||
        npb == NULL || nrb == NULL || nxi == NULL || neo == NULL || (s->corpse != NULL && nd == NULL)) {
      fol_lost(FOL_LOST_ALLOC);
      return -1;
    }
    s->cap = nc;
    for (u32 i = s->n; i < s->cap; i++) s->clauses[i] = NULL;
    if (s->corpse != NULL)
      for (u32 i = s->n; i < s->cap; i++) s->corpse[i] = NULL;
  }
  while (s->n >= s->trace_cap) {
    cnf_grow(&s->trace_cap, (u8 **)&s->trace, sizeof(FolTrace));
    if (s->n >= s->trace_cap) {
      fol_lost(FOL_LOST_ALLOC);
      return -1;
    }
  }
  CnfClauseSig sig;
  if (known) {
    sig = *known;
  } else {
    cnf_clause_sig(s, c, &sig);
  }
  if (g_cnf_late || sig.nvars > FOL_MAX_VAR) {
    // No original variable may alias the renamed unit's private bank.
    s->status = ATP_ABORTED;
    return -1;
  }
  u32 id = s->n;
  if (s->retain_dead && !cnf_fd_attach(s, id, c)) {
    return -1;
  }
  s->clauses[id] = c;
  s->ceqo[id] = 0u;
  for (u32 j = 0u; j < c->n_lits && !s->eq_seen; j++) {
    s->eq_seen = fol_atom_is_eq(c->lits[j].atom);
  }
  u8 fdi_own = cnf_fdi_own(s, c, rule);
  if (s->vgen != NULL) cnf_vgen_on_add(s, id, rule);
  // Goal-relatedness inherits from either parent.  cweight stays the
  // TRUE symbol count (the subsumption prefilter depends on it); the
  // heap key cpri adds a large penalty to clauses with no conjecture
  // ancestry, so the (small) goal cone always pops first while the
  // FIFO age lane keeps axiom-side saturation fair.
  // cgoal bits: 1 descends from a negated conjecture, 2 from a hypothesis,
  // CNF_MAIN_AXIOM from an axiom of the problem file itself
  // that the reader marks apart (THVM_FOL_HYP_GOAL=0); nonzero is
  // conjecture-related.
  u8 goal = cnf_inference_goal(s, s->goal_next, parent_a, parent_b);
  // Vampire 5.1.2 ranks a definition of its own with the axioms of the
  // problem file (DefinitionIntroduction.cpp:164).
  if (rule == FOL_INF_FDEF && s->ev_exact) {
    goal |= CNF_MAIN_AXIOM;
  }
  s->cage[id]    = cnf_inference_age(s, rule, parent_a, parent_b, age_of);
  if (age_of == CNF_AGE_GENERATED || age_of == CNF_AGE_URR_PREFIX) {
    age_of = FOL_NO_PARENT;
  }
  s->cassume[id] = asum;
  s->cguard[id]  = 0u;
  s->cgoal[id]   = goal;
  s->csine[id]   = cnf_clause_sine_level(s, c);   // s2a: 0 when off
  s->cweight[id] = sig.weight;
  s->cpri[id]    = cnf_pri_key(s, c, sig.weight, goal);
  s->cmask[id]    = sig.mask;
  s->cfunmask[id] = sig.funmask;
  s->clitcnt[id]  = sig.litcnt;
  s->cpicked[id]  = 0u;
  s->cstale[id]   = 0u;
  s->cpark_by[id] = ~0u;
  s->cret_by[2u * id] = ~0u;
  s->cret_by[2u * id + 1u] = ~0u;
  s->cindexed[id] = 0u;
  if (rule != FOL_INF_SPLIT && parent_a != FOL_NO_PARENT && cnf_theory_only(s, parent_a) &&
      (parent_b == FOL_NO_PARENT || cnf_theory_only(s, parent_b))) {
    s->cindexed[id] = CNF_THEORY_DERIVED;
  }
  s->celig_valid[id] = 0u;
  s->cnvars[id]  = sig.nvars;
  // Past FOL_RENAME_OFFSET variables a rename-apart lands on the other
  // premise's ids or past FOL_MAX_VAR, where unification fails.
  if (s->cnvars[id] > FOL_RENAME_OFFSET) {
    fol_lost(FOL_LOST_VARS);
  }
  s->trace[id].rule     = rule;
  s->trace[id].parent_a = parent_a;
  s->trace[id].parent_b = parent_b;
  s->n++;
  if (s->idx_on) {
    s->cact[id] = 0u;
    s->cpeq[id] = s->cfbl[id] = 0u;
    s->cstamp[id] = 0u;
    s->cflag[id] = 0u;
    if (!s->discount && !proof_prefix) {
      cnf_idx_sub_insert(s, id);
    }
  }
  if (s->pf != NULL) {
    cnf_pf_set(s, id);
  }
  s->passive[s->n_passive++] = id;   // age (FIFO) lane
  cnf_pq_push(s, id);                // pick-best lane
  if (s->age_depth || s->s2a_coeff > 0u) {
    cnf_apq_push(s, id);
  }
  if (s->sq != NULL) {
    cnf_sq_store(s, id, age_of);
  }
  // Preprocessing can hand us the empty clause as an input. Record it
  // before closing so the proof can still name its original premises.
  if (rule == FOL_INF_INPUT && c->n_lits == 0u && asum == 0u && s->status == ATP_RUNNING) {
    s->status = ATP_PROVED;
  }
  cnf_fdi_on_add(s, id, fdi_own);
  return (i32)id;
}

static i32 cnf_add_clause_traced(CnfState *s, FolClause *c, FolInference rule,
                                 u32 parent_a, u32 parent_b) {
  return cnf_add_clause_sig(s, c, rule, parent_a, parent_b, NULL);
}

// A record kept for the proof or the subsumption indexes, which Vampire
// never puts in the passive set (a split clause, a refuted branch).
static i32 cnf_add_provenance(CnfState *s, FolClause *c, FolInference rule,
                              u32 parent_a, u32 parent_b) {
  s->fdi_hold = 1u;
  i32 id = cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
  s->fdi_hold = 0u;
  return id;
}

static void cnf_idx_bdem_insert_term(CnfState *s, Term t, u32 depth, u32 id) {
  if (!s->idx_on || term_tag(t) != TAG_CTR) {
    return;
  }
  if (depth >= 256u) {
    cnf_idx_disable(s);
    return;
  }
  u32 label = term_ext(t);
  if (!cnf_idx_push_unique(&s->idx_bdem, 1ull + (u64)label, (u64)id)) {
    cnf_idx_disable(s);
    return;
  }
  if (s->bdem_dt_on) {
    if (s->bdem_dt == NULL) {
      s->bdem_dt = (FolDt *)calloc(1u, sizeof(FolDt));
    }
    if (s->bdem_dt == NULL || !fol_dt_insert(s->bdem_dt, t, id)) {
      cnf_idx_disable(s);
      return;
    }
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n && i < 4u && s->idx_on; i++) {
    Term child = term_ctr_at(t, i);
    if (term_tag(child) == TAG_CTR) {
      u64 akey = (((u64)(i + 1u)) << 48) | (((u64)term_ext(child) & 0xFFFFFFull) << 24) |
                 ((u64)label & 0xFFFFFFull);
      if (!cnf_idx_push_unique(&s->idx_bdem, akey, (u64)id)) {
        cnf_idx_disable(s);
        return;
      }
    }
  }
  for (u32 i = 0; i < n && s->idx_on; i++) {
    cnf_idx_bdem_insert_term(s, term_ctr_at(t, i), depth + 1u, id);
  }
}

// List stored clause `id` in the subsumption and backward-demodulation
// indexes: every stored clause at store time, or each clause as it
// activates under the Discount loop (only active clauses simplify).
static void cnf_idx_sub_insert(CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  if (c == NULL || !s->idx_on) return;
  if (s->cindexed[id] & 1u) return;
  s->cindexed[id] |= 1u;
  {
    // Forward-subsumption index: pick the most specific literal as anchor
    // (non-equality > equality, concrete arg0/arg1 > var, higher weight) so
    // clauses do not all pile into one generic (~P, VAR, VAR) bucket.
    u32 anchor = 0u;
    u32 best_score = 0u;
    for (u32 i = 0u; c->n_lits > 1u && i < c->n_lits; i++) {
      Term a = c->lits[i].atom;
      if (term_tag(a) != TAG_CTR) continue;
      u64 a0 = cnf_idx_arg0(a);
      u64 a1 = cnf_idx_arg1(a);
      u32 sc = 1u;
      if (!fol_label_is_eq(term_ext(a))) sc += 4096u;
      if (a0 != CNF_ARG_VAR && a0 != CNF_ARG_NONE) sc += 2048u;
      else if (a1 != CNF_ARG_VAR && a1 != CNF_ARG_NONE) sc += 1536u;
      sc += cnf_term_symcount(a);
      if (sc > best_score) {
        best_score = sc;
        anchor = i;
      }
    }
    if (c->n_lits == 0u && s->cassume[id] != 0u) {
      u32 n;
      const u32 *guards = cnf_aset_list(s, s->cassume[id], &n);
      if (!cnf_idx_push(&s->idx_fsub, cnf_idx_refutation_key(guards[0]), id)) {
        cnf_idx_disable(s);
      }
    } else if (c->n_lits == 0u || term_tag(c->lits[anchor].atom) != TAG_CTR) {
      if (!cnf_u32_push(&s->idx_fsub_wc, &s->n_fsw, &s->cap_fsw, id))
        cnf_idx_disable(s);
    } else {
      Term aa = c->lits[anchor].atom;
      u64 a0 = cnf_idx_arg0(aa);
      u64 a1 = (a0 == CNF_ARG_VAR) ? cnf_idx_arg1(aa) : CNF_ARG_NONE;
      if (!cnf_idx_push(&s->idx_fsub,
                        cnf_idx_fsub_key(aa, c->lits[anchor].sign, a0, a1),
                        (u64)id)) {
        cnf_idx_disable(s);
      }
      if (s->fsub_dt_on) {
        u32 k = c->lits[anchor].sign & 1u;
        if (s->fsub_dt[k] == NULL) {
          s->fsub_dt[k] = (FolDt *)calloc(1u, sizeof(FolDt));
          if (s->fsub_dt[k] != NULL) {
            s->fsub_dt[k]->numbered = 1u;
          }
        }
        if (s->fsub_dt[k] == NULL || !fol_dt_insert(s->fsub_dt[k], aa, id)) {
          cnf_idx_disable(s);
        }
      }
    }
    // Backward-subsumption index, target side: every distinct coarse
    // (label, sign) key plus every distinct fine (label, sign, arg0)
    // key -- a CTR-arg0 pattern retrieves fine, a VAR-arg0 pattern
    // falls back to coarse.
    for (u32 i = 0; i < c->n_lits && s->idx_on; i++) {
      if (term_tag(c->lits[i].atom) != TAG_CTR) continue;
      u64 k = cnf_idx_key(c->lits[i].atom, c->lits[i].sign);
      if (!cnf_idx_push_unique(&s->idx_bsub, k, id)) {
        cnf_idx_disable(s);
        return;
      }
      // Backward-demodulation index: every CTR term label in literal
      // arguments.  Vampire's order keeps its own (cnf_vg_bd_index).
      u32 ar = (s->proxy_only || (s->vgen != NULL && cnf_vg_bd_on(s))) ? 0u : term_ctr_n(c->lits[i].atom);
      for (u32 a = 0u; a < ar && s->idx_on; a++) {
        cnf_idx_bdem_insert_term(s, term_ctr_at(c->lits[i].atom, a), 0u, id);
      }
    }
    for (u32 i = 0u; i < c->n_lits && s->idx_on; i++) {
      Term atom = c->lits[i].atom;
      if (term_tag(atom) != TAG_CTR) {
        continue;
      }
      u8 sign = c->lits[i].sign;
      u64 a0 = cnf_idx_arg0(atom);
      if (!cnf_idx_push_unique(&s->idx_bsub_f, cnf_idx_fine_key(atom, sign, a0), id)) {
        cnf_idx_disable(s);
        return;
      }
      // A mixed target P(b) | ~P(a) can resolve with P(a) in the
      // positive pass. Keep both fingerprints in both sign buckets
      // so the first successful pass and its insertion order survive.
      if (c->n_lits > 1u && !fol_atom_is_eq(atom)) {
        u8 opp = 1u - sign;
        const FolIdxBucket *b = cnf_idx_bucket(&s->idx_bsub, cnf_idx_key(atom, opp), 0u);
        if (b != NULL && b->n && b->ents[b->n - 1u] == id &&
            !cnf_idx_push_unique(&s->idx_bsub_f, cnf_idx_fine_key(atom, opp, a0), id)) {
          cnf_idx_disable(s);
        }
      }
    }
  }
}

// === AVATAR component splitting ======================================
// See the header comment ("AVATAR component splitting") for the
// semantics and the soundness argument.

// on: 0 = off, 1 = split every stored clause, 2 = scoped (input +
// conjecture-descended only; the guard-economy mode).
fn void cnf_set_avatar(CnfState *s, u8 on) {
  if (s != NULL) s->avatar_on = on;
}

fn void cnf_set_sac(CnfState *s, u8 on) {
  if (s != NULL) s->sac = on ? 1u : 0u;
}

// Vampire's AVATAR defaults (Shell/Options.cpp:2038-2122): aac=ground,
// anc=known, amm=on, acc=off; the spec's key=value pairs override them.
fn void cnf_set_vavatar(CnfState *s, const char *spec) {
  if (s == NULL) {
    return;
  }
  s->vav_on = (spec != NULL && spec[0] != '\0' && strcmp(spec, "0") != 0) ? 1u : 0u;
  s->vav_aac = 1u;
  s->vav_anc = 1u;
  s->vav_amm = 1u;
  s->vav_alpa = 0u;
  s->vav_acc = 0u;
  s->vav_delete = 0u;
  if (!s->vav_on) {
    return;
  }
  static const char *anc[] = { "none", "known", "all_dependent", "all" };
  for (const char *p = spec; *p != '\0';) {
    const char *end = strchr(p, ':');
    size_t n = (end == NULL) ? strlen(p) : (size_t)(end - p);
    const char *eq = memchr(p, '=', n);
    if (eq != NULL) {
      size_t kn = (size_t)(eq - p), vn = n - kn - 1u;
      const char *v = eq + 1;
      if (kn == 3u && strncmp(p, "aac", 3) == 0) {
        s->vav_aac = (vn == 4u && strncmp(v, "none", 4) == 0) ? 0u : 1u;
      } else if (kn == 3u && strncmp(p, "amm", 3) == 0) {
        s->vav_amm = (vn == 3u && strncmp(v, "off", 3) == 0) ? 0u : 1u;
      } else if (kn == 4u && strncmp(p, "alpa", 4) == 0) {
        s->vav_alpa = (vn == 4u && strncmp(v, "true", 4) == 0) ? 1u :
                      (vn == 5u && strncmp(v, "false", 5) == 0) ? 2u : 0u;
      } else if (kn == 3u && strncmp(p, "acc", 3) == 0) {
        s->vav_acc = (vn == 2u && strncmp(v, "on", 2) == 0) ? 1u : 0u;
      } else if (kn == 3u && strncmp(p, "add", 3) == 0) {
        s->vav_delete = (vn == 2u && strncmp(v, "on", 2) == 0) ? 1u :
                        (vn == 5u && strncmp(v, "large", 5) == 0) ? 2u : 0u;
      } else if (kn == 3u && strncmp(p, "anc", 3) == 0) {
        for (u8 k = 0; k < 4u; k++) {
          if (strlen(anc[k]) == vn && strncmp(v, anc[k], vn) == 0) {
            s->vav_anc = k;
          }
        }
      }
    }
    p += n;
    if (*p == ':') {
      p++;
    }
  }
}

// Variable bitset of a term (dense canon ids).  Sets *over when an id
// >= 64 appears -- the caller then treats the clause as unsplittable.
static void fol_term_varmask_d(Term t, u64 *m, u8 *over, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) {
    *over = 1u;
    return;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 v = term_ext(t);
    if (v >= 64u) *over = 1u;
    else *m |= 1ull << v;
    return;
  }
  if (term_tag(t) != TAG_CTR) return;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) fol_term_varmask_d(term_ctr_at(t, i), m, over, depth + 1u);
}

static void fol_term_varmask(Term t, u64 *m, u8 *over) {
  fol_term_varmask_d(t, m, over, 0u);
}

#define FOL_COMP_NONE 0xFFFFu

typedef struct {
  u16 up[FOL_MAX_LITS];      // the literal each one was joined to
  u16 master[FOL_MAX_VAR];   // the first literal with each variable
} FolComps;

static u32 fol_comp_root(FolComps *x, u32 i) {
  u32 r = i;
  while (x->up[r] != FOL_COMP_NONE) {
    r = x->up[r];
  }
  while (i != r) {
    u32 next = x->up[i];
    x->up[i] = (u16)r;
    i = next;
  }
  return r;
}

static u8 fol_comp_join(FolComps *x, Term t, u32 lit, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 v = term_ext(t);
    if (v >= FOL_MAX_VAR) {
      return 0u;
    }
    if (x->master[v] == FOL_COMP_NONE) {
      x->master[v] = (u16)lit;
    } else if (x->master[v] != lit) {
      u32 a = fol_comp_root(x, x->master[v]), b = fol_comp_root(x, lit);
      if (a != b) {
        x->up[a > b ? a : b] = (u16)(a < b ? a : b);
      }
    }
    return 1u;
  }
  u32 n = term_tag(t) == TAG_CTR ? term_ctr_n(t) : 0u;
  for (u32 i = 0u; i < n; i++) {
    if (!fol_comp_join(x, term_ctr_at(t, i), lit, depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

// The groups of literals that share variables, numbered by their first
// literal. order lists the literals as Vampire's component index reads them
// (Lib/IntUnionFind.cpp): group by group the first literal, and every later
// one right behind the one it was joined to.
fn u32 fol_components(const FolClause *c, u8 *comp_of, u8 *order) {
  if (c == NULL || c->n_lits == 0u) return 0u;
  u32 n = c->n_lits;   // <= FOL_MAX_LITS by construction
  FolComps x;
  memset(&x, 0xFF, sizeof x);
  for (u32 i = 0; i < n; i++) {
    if (!fol_comp_join(&x, c->lits[i].atom, i, 0u)) {
      for (u32 k = 0; k < n; k++) {
        if (comp_of != NULL) comp_of[k] = 0u;
        if (order != NULL) order[k] = (u8)k;
      }
      return 1u;
    }
  }
  u16 next[FOL_MAX_LITS];
  u8  group[FOL_MAX_LITS];
  u32 m = 0u, at = 0u;
  for (u32 i = 0; i < n; i++) {
    u32 up = x.up[i];
    group[i] = up == FOL_COMP_NONE ? (u8)m++ : group[up];
    next[i] = up == FOL_COMP_NONE ? FOL_COMP_NONE : next[up];
    if (up != FOL_COMP_NONE) {
      next[up] = (u16)i;
    }
    if (comp_of != NULL) comp_of[i] = group[i];
  }
  for (u32 i = 0; i < n && order != NULL; i++) {
    for (u32 k = x.up[i] == FOL_COMP_NONE ? i : FOL_COMP_NONE; k != FOL_COMP_NONE; k = next[k]) {
      order[at++] = (u8)k;
    }
  }
  return m;
}

// --- assumption sets ----------------------------------------------------
// Sorted guard lists interned in s->asets: one id per distinct set, id 0
// the empty set (every clause's set while avatar is off: cassume starts
// zeroed and nothing interns).  ~0u reports an allocation failure.

static u64 cnf_mix64(u64 h) {
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 33;
  h *= 0xc4ceb9fe1a85ec53ull;
  h ^= h >> 33;
  return h;
}

static u64 cnf_aset_hash(const u32 *g, u32 n) {
  u64 h = 0x9E3779B97F4A7C15ull ^ (u64)n;
  for (u32 i = 0; i < n; i++) {
    h = cnf_mix64(h ^ (u64)g[i]);
  }
  return h;
}

static const u32 *cnf_aset_list(const CnfState *s, u32 id, u32 *n) {
  if (id == 0u) {
    *n = 0u;
    return NULL;
  }
  *n = s->asets.len[id];
  return s->asets.data + s->asets.off[id];
}

static u8 cnf_aset_rehash(CnfAsets *a, u32 ncap) {
  u32 *ns = (u32 *)calloc(ncap, sizeof(u32));
  if (ns == NULL) {
    return 0u;
  }
  for (u32 id = 1u; id < a->n; id++) {
    u32 k = (u32)cnf_aset_hash(a->data + a->off[id], a->len[id]) & (ncap - 1u);
    while (ns[k] != 0u) {
      k = (k + 1u) & (ncap - 1u);
    }
    ns[k] = id + 1u;
  }
  free(a->slot);
  a->slot = ns;
  a->slot_cap = ncap;
  return 1u;
}

// The id of the set g[0..n) (sorted, no repeats), interned on first use.
static u32 cnf_aset_intern(CnfState *s, const u32 *g, u32 n) {
  if (n == 0u) {
    return 0u;
  }
  CnfAsets *a = &s->asets;
  if (a->n + 1u >= a->cap) {
    u32 nc = (a->cap == 0u) ? 64u : 2u * a->cap;
    void *p0 = realloc(a->off, (size_t)nc * sizeof(u32));
    if (p0 != NULL) a->off = (u32 *)p0;
    void *p1 = realloc(a->len, (size_t)nc * sizeof(u32));
    if (p1 != NULL) a->len = (u32 *)p1;
    void *p2 = realloc(a->act_epoch, (size_t)nc * sizeof(u32));
    if (p2 != NULL) a->act_epoch = (u32 *)p2;
    void *p3 = realloc(a->act, (size_t)nc);
    if (p3 != NULL) a->act = (u8 *)p3;
    if (p0 == NULL || p1 == NULL || p2 == NULL || p3 == NULL) {
      return ~0u;
    }
    a->cap = nc;
    if (a->n == 0u) {          // id 0: the empty set
      a->off[0] = a->len[0] = a->act_epoch[0] = 0u;
      a->act[0] = 1u;
      a->n = 1u;
    }
  }
  if (2u * (a->n + 1u) > a->slot_cap &&
      !cnf_aset_rehash(a, (a->slot_cap == 0u) ? 256u : 2u * a->slot_cap)) {
    return ~0u;
  }
  u32 mask = a->slot_cap - 1u;
  u32 k = (u32)cnf_aset_hash(g, n) & mask;
  for (; a->slot[k] != 0u; k = (k + 1u) & mask) {
    u32 id = a->slot[k] - 1u;
    if (a->len[id] == n && memcmp(a->data + a->off[id], g, (size_t)n * sizeof(u32)) == 0) {
      return id;
    }
  }
  if ((u64)a->n_data + n > a->cap_data) {
    u64 nc = (a->cap_data == 0u) ? 1024u : 2u * (u64)a->cap_data;
    while (nc < (u64)a->n_data + n) {
      nc *= 2u;
    }
    if (nc > 0xFFFFFFFFull) {
      return ~0u;
    }
    void *p = realloc(a->data, (size_t)nc * sizeof(u32));
    if (p == NULL) {
      return ~0u;
    }
    a->data = (u32 *)p;
    a->cap_data = (u32)nc;
  }
  u32 id = a->n++;
  memcpy(a->data + a->n_data, g, (size_t)n * sizeof(u32));
  a->off[id] = a->n_data;
  a->len[id] = n;
  a->act_epoch[id] = 0u;
  a->n_data += n;
  a->slot[k] = id + 1u;
  return id;
}

#define CNF_ASET_MEMO 4096u

// x u y.  A direct-mapped memo answers the repeated unions of one
// given's partner sweep.
static u32 cnf_aset_union(CnfState *s, u32 x, u32 y) {
  if (x == ~0u || y == ~0u) {
    return ~0u;
  }
  if (x == y || y == 0u) {
    return x;
  }
  if (x == 0u) {
    return y;
  }
  if (x > y) {
    u32 t = x;
    x = y;
    y = t;
  }
  CnfAsets *a = &s->asets;
  if (a->memo == NULL) {
    a->memo = (u32 *)calloc(3u * CNF_ASET_MEMO, sizeof(u32));
  }
  u32 slot = (u32)cnf_mix64(((u64)x << 32) | y) & (CNF_ASET_MEMO - 1u);
  if (a->memo != NULL && a->memo[3u * slot] == x && a->memo[3u * slot + 1u] == y) {
    return a->memo[3u * slot + 2u];
  }
  u32 nx, ny;
  const u32 *gx = cnf_aset_list(s, x, &nx);
  const u32 *gy = cnf_aset_list(s, y, &ny);
  u32 *tmp = (u32 *)malloc((size_t)(nx + ny) * sizeof(u32));
  if (tmp == NULL) {
    return ~0u;
  }
  u32 i = 0u, j = 0u, m = 0u;
  while (i < nx || j < ny) {
    if (j >= ny || (i < nx && gx[i] < gy[j])) {
      tmp[m++] = gx[i++];
    } else if (i >= nx || gy[j] < gx[i]) {
      tmp[m++] = gy[j++];
    } else {
      tmp[m++] = gx[i++];
      j++;
    }
  }
  // Interning may move the pool: gx and gy are not read past here.
  u32 r = cnf_aset_intern(s, tmp, m);
  free(tmp);
  if (r != ~0u && a->memo != NULL) {
    a->memo[3u * slot] = x;
    a->memo[3u * slot + 1u] = y;
    a->memo[3u * slot + 2u] = r;
  }
  return r;
}

// x is a subset of y: the redundancy gate (a simplifier under
// assumptions x acts on a clause under y only then).
static u8 cnf_aset_subset(const CnfState *s, u32 x, u32 y) {
  if (x == 0u || x == y) {
    return 1u;
  }
  if (y == 0u) {
    return 0u;
  }
  u32 nx, ny;
  const u32 *gx = cnf_aset_list(s, x, &nx);
  const u32 *gy = cnf_aset_list(s, y, &ny);
  if (nx > ny) {
    return 0u;
  }
  u32 j = 0u;
  for (u32 i = 0; i < nx; i++) {
    while (j < ny && gy[j] < gx[i]) {
      j++;
    }
    if (j >= ny || gy[j] != gx[i]) {
      return 0u;
    }
    j++;
  }
  return 1u;
}

// Every guard of set x TRUE in the current model (cached per model).
static u8 cnf_aset_active(const CnfState *s, u32 x) {
  if (x == 0u) {
    return 1u;
  }
  const CnfAsets *a = &s->asets;
  if (a->act_epoch[x] == s->model_epoch + 1u) {
    return a->act[x];
  }
  u32 n;
  const u32 *g = cnf_aset_list(s, x, &n);
  u8 on = 1u;
  for (u32 i = 0; i < n && on; i++) {
    on = s->model[g[i]];
  }
  a->act[x] = on;
  a->act_epoch[x] = s->model_epoch + 1u;
  return on;
}

static void cnf_asets_free(CnfAsets *a) {
  free(a->data);
  free(a->off);
  free(a->len);
  free(a->act_epoch);
  free(a->act);
  free(a->slot);
  free(a->memo);
}

// --- the component index ------------------------------------------------
// Guards name components by content (Vampire's component index): a hash
// over the literals that ignores their order and variable names, so
// variants (cnf_comp_eq) meet in one probe sequence.

static u64 cnf_shape_hash(Term t, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return 0x51ED270B27u;
  }
  if (term_tag(t) != TAG_CTR) {
    return cnf_mix64((u64)t);
  }
  u32 n = term_ctr_n(t);
  u64 h = cnf_mix64(((u64)term_ext(t) << 8) ^ (u64)n);
  if (depth < 32u) {
    for (u32 i = 0; i < n; i++) {
      h = cnf_mix64(h ^ (cnf_shape_hash(term_ctr_at(t, i), depth + 1u) + i));
    }
  }
  return h;
}

static u64 cnf_atom_shape_hash(Term a) {
  if (fol_atom_is_eq(a)) {
    u64 h0 = cnf_shape_hash(term_ctr_at(a, 0u), 0u);
    u64 h1 = cnf_shape_hash(term_ctr_at(a, 1u), 0u);
    u64 sym = cnf_mix64(h0 + h1) ^ cnf_mix64(h0 ^ h1);
    return cnf_mix64(((u64)term_ext(a) << 8) ^ sym);
  }
  return cnf_shape_hash(a, 0u);
}

static u8 cnf_atom_eq_sym(Term a, Term b) {
  if (kbo_eq(a, b)) {
    return 1u;
  }
  if (fol_atom_is_eq(a) && fol_atom_is_eq(b) && term_ext(a) == term_ext(b)) {
    return (kbo_eq(term_ctr_at(a, 0u), term_ctr_at(b, 1u)) &&
            kbo_eq(term_ctr_at(a, 1u), term_ctr_at(b, 0u))) ? 1u : 0u;
  }
  return 0u;
}

#define CNF_VARIANT_STEPS 4096u

// The renaming between two clauses so far: each side's variables with the
// other's plus one.
typedef struct {
  const FolClause *a, *b;
  u16              to[FOL_MAX_VAR], from[FOL_MAX_VAR], set[FOL_MAX_VAR];
  u32              n_set, steps;
  u8               used[FOL_MAX_LITS];
} CnfVariant;

static void cnf_variant_undo(CnfVariant *v, u32 mark) {
  while (v->n_set > mark) {
    u32 x = v->set[--v->n_set];
    v->from[v->to[x] - 1u] = 0u;
    v->to[x] = 0u;
  }
}

static u8 cnf_variant_term(CnfVariant *v, Term a, Term b) {
  if (term_tag(a) != term_tag(b)) {
    return 0u;
  }
  if (term_tag(a) == TAG_FVR) {
    u32 x = term_ext(a), y = term_ext(b);
    if (x >= FOL_MAX_VAR || y >= FOL_MAX_VAR) {
      return 0u;
    }
    if (v->to[x] == 0u && v->from[y] == 0u) {
      v->to[x] = (u16)(y + 1u);
      v->from[y] = (u16)(x + 1u);
      v->set[v->n_set++] = (u16)x;
    }
    return v->to[x] == y + 1u && v->from[y] == x + 1u;
  }
  if (term_tag(a) != TAG_CTR) {
    return a == b;
  }
  u32 n = term_ctr_n(a);
  if (term_ext(a) != term_ext(b) || n != term_ctr_n(b)) {
    return 0u;
  }
  for (u32 i = 0u; i < n; i++) {
    if (!cnf_variant_term(v, term_ctr_at(a, i), term_ctr_at(b, i))) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_variant_atom(CnfVariant *v, Term a, Term b, u32 turned) {
  if (!turned) {
    return cnf_variant_term(v, a, b);
  }
  return term_ext(a) == term_ext(b) &&
         cnf_variant_term(v, term_ctr_at(a, 0u), term_ctr_at(b, 1u)) &&
         cnf_variant_term(v, term_ctr_at(a, 1u), term_ctr_at(b, 0u));
}

static u8 cnf_variant_from(CnfVariant *v, u32 i) {
  if (i == v->a->n_lits) {
    return 1u;
  }
  FolLit x = v->a->lits[i];
  for (u32 j = 0u; j < v->b->n_lits; j++) {
    FolLit y = v->b->lits[j];
    if (v->used[j] || x.sign != y.sign) {
      continue;
    }
    u32 ways = fol_atom_is_eq(x.atom) && fol_atom_is_eq(y.atom) ? 2u : 1u;
    for (u32 turned = 0u; turned < ways; turned++) {
      if (++v->steps > CNF_VARIANT_STEPS) {
        return 0u;
      }
      u32 mark = v->n_set;
      if (cnf_variant_atom(v, x.atom, y.atom, turned)) {
        v->used[j] = 1u;
        if (cnf_variant_from(v, i + 1u)) {
          return 1u;
        }
        v->used[j] = 0u;
      }
      cnf_variant_undo(v, mark);
    }
  }
  return 0u;
}

// One clause is the other with its variables renamed, the literals in any
// order and equations either way round. Past CNF_VARIANT_STEPS: no.
static u8 cnf_comp_eq(const FolClause *a, const FolClause *b) {
  if (a == NULL || b == NULL) return (a == b) ? 1u : 0u;
  if (a->n_lits != b->n_lits) return 0u;
  CnfVariant v = {.a = a, .b = b};
  return cnf_variant_from(&v, 0u);
}

// Vampire's simplifications keep the numbers of the variables that stay;
// they order literals and tell shared ones apart. Past what a premise may
// hold they start again.
static void cnf_settle_vars(const CnfState *s, FolClause *c) {
  if (!s->keep_vars || fol_clause_nvars(c) > FOL_RENAME_OFFSET) {
    fol_clause_canon_vars(c);
  }
}

static u32 cnf_comp_hash(const FolClause *c) {
  u64 h = c->n_lits;
  for (u32 i = 0; i < c->n_lits; i++) {
    h += cnf_mix64(cnf_atom_shape_hash(c->lits[i].atom) ^
                   (c->lits[i].sign ? 0xA5A5A5A5A5A5A5A5ull : 0ull));
  }
  return (u32)cnf_mix64(h);
}

static u8 cnf_comp_rehash(CnfState *s, u32 ncap) {
  u32 *ns = (u32 *)calloc(ncap, sizeof(u32));
  if (ns == NULL) {
    return 0u;
  }
  for (u32 g = 0; g < s->n_guards; g++) {
    if (s->guard_comp[g] == ~0u) {
      continue;
    }
    u32 k = s->guard_hash[g] & (ncap - 1u);
    while (ns[k] != 0u) {
      k = (k + 1u) & (ncap - 1u);
    }
    ns[k] = g + 1u;
  }
  free(s->comp_slot);
  s->comp_slot = ns;
  s->comp_slot_cap = ncap;
  return 1u;
}

// Name guard g's component clause id (hash h) in the index.  A failed
// insert only costs the memo: a re-derived copy takes a fresh guard.
static FolClause *cnf_vav_copy(const FolClause *c) {
  FolClause *d = fol_clause_new(c->n_lits);
  if (d != NULL) {
    memcpy(d->lits, c->lits, (size_t)c->n_lits * sizeof(FolLit));
  }
  return d;
}

static void cnf_guard_name(CnfState *s, u32 g, u32 id, u32 h) {
  s->guard_comp[g] = id;
  s->guard_hash[g] = h;
  if (s->vav_on && s->vav_comp[g] == NULL) {
    s->vav_comp[g] = cnf_vav_copy(s->clauses[id]);
  }
  if (2u * (s->n_guards + 1u) > s->comp_slot_cap &&
      !cnf_comp_rehash(s, (s->comp_slot_cap == 0u) ? 256u : 2u * s->comp_slot_cap)) {
    return;
  }
  u32 mask = s->comp_slot_cap - 1u;
  u32 k = h & mask;
  while (s->comp_slot[k] != 0u) {
    k = (k + 1u) & mask;
  }
  s->comp_slot[k] = g + 1u;
}

// The guard whose component clause is a variant of `comp`, ~0u when none.
// Only live clauses match, never a --proof corpse, so a run with --proof
// searches exactly like one without: a guard whose component clause died
// just misses, and the re-derived component spends a fresh guard.  In
// Vampire AVATAR mode a name outlives its clause, as in Vampire's
// component index (Splitter.cpp:1072-1087).
static u32 cnf_guard_find(const CnfState *s, const FolClause *comp, u32 h) {
  if (s->comp_slot_cap == 0u) {
    return ~0u;
  }
  u32 mask = s->comp_slot_cap - 1u;
  for (u32 k = h & mask; s->comp_slot[k] != 0u; k = (k + 1u) & mask) {
    u32 g = s->comp_slot[k] - 1u;
    if (s->guard_hash[g] != h) {
      continue;
    }
    u32 id = s->guard_comp[g];
    const FolClause *have = s->vav_on ? s->vav_comp[g]
                          : (id < s->n) ? s->clauses[id] : NULL;
    if (have != NULL && cnf_comp_eq(have, comp)) {
      return g;
    }
  }
  return ~0u;
}

// --- the guard theory: an incremental CDCL instance ---------------------
// Guard g is solver variable g.  Split clauses (~A -> \/ a_g) and
// refutation clauses (~(/\A)) are added as they arise and the instance
// is re-solved; it keeps its learnt clauses, activities and saved
// phases across solves.  Fresh guards prefer TRUE, so a split is
// satisfied as recorded and a guard turns FALSE only where the theory
// forces it.

static inline int cnf_wall_fired(void);

static int cnf_sat_poll(void *arg) {
  (void)arg;
  return cnf_wall_fired();
}

// A fresh guard (its index; ~0u when memory runs out) with value `val`
// in the current model and as the solver's saved phase, with no
// component named yet.
static u32 cnf_guard_alloc(CnfState *s, u8 val) {
  if (s->sat == NULL) {
    s->sat = cdcl_new();
    if (s->sat == NULL) {
      return ~0u;
    }
    s->sat->poll = cnf_sat_poll;
    s->sat->chrono = s->sat_chrono;
  }
  if (s->n_guards >= s->cap_guards) {
    u32 nc = (s->cap_guards == 0u) ? 64u : 2u * s->cap_guards;
    void *p0 = realloc(s->guard_comp, (size_t)nc * sizeof(u32));
    if (p0 != NULL) s->guard_comp = (u32 *)p0;
    void *p1 = realloc(s->guard_hash, (size_t)nc * sizeof(u32));
    if (p1 != NULL) s->guard_hash = (u32 *)p1;
    void *p2 = realloc(s->model, (size_t)nc);
    if (p2 != NULL) s->model = (u8 *)p2;
    if (p0 == NULL || p1 == NULL || p2 == NULL) {
      return ~0u;
    }
    if (s->vav_on) {
      void *p3 = realloc(s->vav_name, (size_t)nc * sizeof(u32));
      if (p3 != NULL) {
        s->vav_name = (u32 *)p3;
      }
      void *p4 = realloc(s->vav_comp, (size_t)nc * sizeof(FolClause *));
      if (p4 != NULL) {
        s->vav_comp = (FolClause **)p4;
      }
      if (p3 == NULL || p4 == NULL) {
        return ~0u;
      }
    }
    s->cap_guards = nc;
  }
  u32 v = cdcl_new_var(s->sat);
  if (v == CDCL_NONE) {
    return ~0u;
  }
  s->sat->phase[v] = val;
  u32 g = s->n_guards++;
  if (g == 0u && s->lrs_joint == 2u) {
    // The forecast predates the first branch and cannot cover re-entry.
    s->lrs_age_cap = s->lrs_age_weight_cap = s->lrs_wcap = ~0u;
    cnf_sq_lrs_reset(s);
  }
  s->guard_comp[g] = ~0u;
  s->guard_hash[g] = 0u;
  s->model[g] = val;
  if (s->vav_on) {
    s->vav_name[g] = ~0u;
    s->vav_comp[g] = NULL;
  }
  return g;
}

// Add the SAT clause  \/_{g in pos} a_g  v  \/_{g in neg} ~a_g.  0 when
// memory runs out; s->sat->ok turns 0 when the theory became
// unsatisfiable.
static u8 cnf_sat_add(CnfState *s, u32 pos, u32 neg) {
  u32 np, nn;
  const u32 *gp = cnf_aset_list(s, pos, &np);
  const u32 *gn = cnf_aset_list(s, neg, &nn);
  CdclLit *lits = (CdclLit *)malloc((size_t)(np + nn + 1u) * sizeof(CdclLit));
  if (lits == NULL) {
    return 0u;
  }
  u32 n = 0u;
  for (u32 i = 0; i < np; i++) {
    lits[n++] = cdcl_lit(gp[i], 0);
  }
  for (u32 i = 0; i < nn; i++) {
    lits[n++] = cdcl_lit(gn[i], 1);
  }
  cdcl_add_clause(s->sat, lits, n);
  free(lits);
  return s->sat->oom ? 0u : 1u;
}

// --- Vampire AVATAR mode ---------------------------------------------------
// The guard theory doubles in Vampire's SAT stack (src/vsat/) under
// Vampire's names (Saturation/Splitter.cpp:593-602, 1166-1229): a
// non-ground component takes a fresh var, positive; a ground unit L the
// var of its atom (SAT2FO::toSAT), positive when L is, so A and ~A are
// one var's two literals.  Split level 2 * (var - 1) + (L negative)
// names the guard.  Each SAT clause Vampire adds reaches vsat, and the
// model is Vampire's (cnf_vav_recompute).  The engine's CDCL instance
// keeps the same theory, with g | g' and ~g | ~g' for the guards of two
// complementary units (what the shared var says), and still decides the
// close and its proof.

static i32 cnf_vav_lit(u32 level) {
  i32 v = (i32)(level / 2u + 1u);
  return (level & 1u) ? -v : v;
}

// A fresh Vampire var (1-based; 0 when memory runs out), its two levels
// unused and unselected.
static u32 cnf_vav_new_var(CnfState *s) {
  if (s->vsat == NULL) {
    s->vsat = vsat_new();
    if (s->vsat == NULL) {
      return 0u;
    }
    s->vsat->amm      = s->vav_amm;
    s->vsat->poll     = cnf_sat_poll;
    s->vsat->poll_arg = NULL;
  }
  u32 v = s->vav_nvars + 1u;
  if (2u * v > s->vav_lvl_cap) {
    u32 nc = (s->vav_lvl_cap == 0u) ? 64u : 2u * s->vav_lvl_cap;
    void *p0 = realloc(s->vav_lvl, (size_t)nc * sizeof(u32));
    if (p0 != NULL) {
      s->vav_lvl = (u32 *)p0;
    }
    void *p1 = realloc(s->vav_sel, (size_t)nc);
    if (p1 != NULL) {
      s->vav_sel = (u8 *)p1;
    }
    void *p2 = realloc(s->vav_atom, (size_t)(nc / 2u) * sizeof(Term));
    if (p2 != NULL) {
      s->vav_atom = (Term *)p2;
    }
    void *p3 = realloc(s->vav_sticky, (size_t)nc);
    if (p3 != NULL) {
      s->vav_sticky = (u8 *)p3;
    }
    if (p0 == NULL || p1 == NULL || p2 == NULL || p3 == NULL) {
      return 0u;
    }
    s->vav_lvl_cap = nc;
  }
  s->vav_atom[v - 1u] = (Term)~0ull;
  s->vav_lvl[2u * v - 2u] = ~0u;
  s->vav_lvl[2u * v - 1u] = ~0u;
  s->vav_sel[2u * v - 2u] = 0u;
  s->vav_sel[2u * v - 1u] = 0u;
  s->vav_sticky[2u * v - 2u] = 0u;
  s->vav_sticky[2u * v - 1u] = 0u;
  s->vav_nvars = v;
  vsat_ensure_vars(s->vsat, v);
  return s->vsat->oom ? 0u : v;
}

// THVM_FOL_TRACE_GIVEN also logs Vampire's AVATAR events in its
// --show_splitting words: "[TG] <event>: <SAT literals>".
static int cnf_vav_tracing(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("THVM_FOL_TRACE_GIVEN");
    on = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1 : 0;
  }
  return on;
}

static void cnf_vav_trace(const CnfState *s, const char *event, u32 set, const u32 *gp, u32 np) {
  if (!cnf_vav_tracing()) {
    return;
  }
  u32 n;
  const u32 *g = cnf_aset_list(s, set, &n);
  fprintf(stderr, "[TG] %s:", event);
  for (u32 i = 0; i < n + np; i++) {
    u32 l = s->vav_name[(i < n) ? g[i] : gp[i - n]];
    fprintf(stderr, " %s%u", (l & 1u) ? "~" : "", l / 2u + 1u);
    if (i + 1u == n && np > 0u) {
      fputs(" ->", stderr);
    }
  }
  fputc('\n', stderr);
}

static void cnf_vav_bind(CnfState *s, u32 g, u32 level) {
  s->vav_name[g]   = level;
  s->vav_lvl[level] = g;
  cnf_vgen_on_bind(s, g);
  if (s->vsat != NULL) {
    vsat_push(s->vsat, &s->vsat->touched, 1u + level / 2u);
  }
}

// Splitter.cpp:1182,1218 advises only the requested component, including
// a newly named opposite literal on a previously allocated SAT variable.
static void cnf_vav_name_component(CnfState *s, u32 g, u32 level) {
  cnf_vav_bind(s, g, level);
  if (s->vav_alpa) {
    vsat_suggest(s->vsat, level ^ (s->vav_alpa == 2u));
  }
}

// Vampire's SAT clause ~deps | names: the negated levels of assumption
// set `neg` (Splitter::collectDependenceLits, Splitter.cpp:634-641) and
// the levels of guards gp[0..np).  vsat sorts the literals and drops a
// tautology; adding marks the model stale either way
// (Splitter::addSatClauseToSolver, Splitter.cpp:1495-1498).
static void cnf_vav_add(CnfState *s, const char *event, u32 neg, const u32 *gp, u32 np) {
  cnf_vav_trace(s, event, neg, gp, np);
  s->vav_dirty = 1u;
  if (s->vsat == NULL) {
    return;
  }
  u32 nn;
  const u32 *gn = cnf_aset_list(s, neg, &nn);
  i32 *lits = (i32 *)malloc(((size_t)nn + np + 1u) * sizeof(i32));
  if (lits == NULL) {
    s->vsat->oom = 1u;
    return;
  }
  u32 n = 0u;
  for (u32 i = 0; i < nn; i++) {
    lits[n++] = -cnf_vav_lit(s->vav_name[gn[i]]);
  }
  for (u32 i = 0; i < np; i++) {
    lits[n++] = cnf_vav_lit(s->vav_name[gp[i]]);
  }
  vsat_add_clause(s->vsat, lits, n);
  free(lits);
}

// ACTIVE = every guard of the clause's assumption set is TRUE under
// the current model (trivially so with avatar off: every set is empty).
static u8 cnf_is_active(CnfState *s, u32 id) {
  return cnf_aset_active(s, s->cassume[id]);
}

// Park an inactive clause for later reactivation (a passive pop, or
// an active clause hit as a skipped inference partner), or one that
// clause by (~0u: none) simplified under assumptions id lacks.  cstale
// dedups: one parked entry per deactivation cycle.  0 on OOM -- the
// caller then just keeps the clause active (sound; activation only
// steers the search).
static u8 cnf_park_by(CnfState *s, u32 id, u32 by) {
  if (s->cstale[id]) return 1u;   // already parked
  if (s->n_parked >= s->cap_parked) {
    cnf_grow(&s->cap_parked, (u8 **)&s->parked, sizeof(u32));
    if (s->n_parked >= s->cap_parked) return 0u;
  }
  s->parked[s->n_parked++] = id;
  cnf_vgen_on_park(s, id, by);
  s->cstale[id]   = 1u;
  s->cpark_by[id] = by;
  if (by != ~0u && by != id && cnf_vav_tracing()) {
    fprintf(stderr, "[TG] park: id:%u side:%u step:%u\n", id, by, s->step);
  }
  return 1u;
}

static u8 cnf_park(CnfState *s, u32 id) {
  return cnf_park_by(s, id, ~0u);
}

// Retired clause i is redundant by w1 and w2 (~0u: none), clauses under a
// subset of its assumptions: the subsumer, or the simplifier and the
// replacement (cnf_parked_redundant follows them).
static void cnf_retired_by(CnfState *s, u32 i, u32 w1, u32 w2) {
  s->cret_by[2u * i] = w1;
  s->cret_by[2u * i + 1u] = w2;
}

// Splitter::removeComponents (Saturation/Splitter.cpp:1586-1616).
// At a model boundary no generation frame borrows an index. Remove each
// child once, even when several of its assumptions have just been lost.
// Keep proof-only split and refutation records out of the removal pass.
static void cnf_vav_delete_children(CnfState *s, const signed char *m) {
  for (u32 id = 0u; id < s->n; id++) {
    if ((id & 255u) == 0u && cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    if (s->clauses[id] == NULL || !s->cassume[id] ||
        (s->cpicked[id] && !(s->cindexed[id] & 2u) && !s->cstale[id] && !s->cguard[id])) {
      continue;
    }
    u32 count;
    const u32 *guards = cnf_aset_list(s, s->cassume[id], &count);
    for (u32 i = 0u; i < count; i++) {
      u32 g = guards[i];
      if (!s->model[g] || m[g]) {
        continue;
      }
      cnf_retire(s, id);
      if (s->clauses[id] != NULL) {
        fol_lost(FOL_LOST_ALLOC);
        s->status = ATP_ABORTED;
        return;
      }
      s->vav_deleted++;
      if (cnf_vav_tracing()) {
        fprintf(stderr, "[TG] delete-deactivated: id:%u guard:%u component:%u step:%u\n",
                id, g, s->cguard[id] ? 1u : 0u, s->step);
      }
      break;
    }
  }
}

static void cnf_vav_readd(CnfState *s, u32 g);

// Splitter::addComponents (:1554-1559) reinstates only the component.
// A fresh clause id keeps the old inference and any citations intact.
static void cnf_vav_restore(CnfState *s, u32 g) {
  u32 old = s->guard_comp[g];
  if (old >= s->n || s->clauses[old] != NULL) {
    return;
  }
  u32 age = g_cnf_age_of;
  u8 goal = s->goal_next;
  g_cnf_age_of = FOL_NO_PARENT;
  s->goal_next = 0u;
  cnf_vav_readd(s, g);
  g_cnf_age_of = age;
  s->goal_next = goal;
  u32 id = s->guard_comp[g];
  if (id == old) {
    fol_lost(FOL_LOST_ALLOC);
    s->status = ATP_ABORTED;
    return;
  }
  s->vav_restored++;
  if (cnf_vav_tracing()) {
    fprintf(stderr, "[TG] restore-component: id:%u old:%u guard:%u step:%u\n",
            id, old, g, s->step);
  }
}

// A parked clause joins the passive ones again.  0: no room, it stays.
static u8 cnf_unpark(CnfState *s, u32 id) {
  u32 heap0 = s->n_pheap;
  cnf_pq_push(s, id);
  if (s->age_depth || s->s2a_coeff > 0u) {
    cnf_apq_push(s, id);
  }
  u8 queued = (s->n_pheap > heap0) ? 1u : 0u;
  if (s->n_passive >= s->cap_passive) {
    cnf_grow(&s->cap_passive, (u8 **)&s->passive, sizeof(u32));
  }
  if (s->n_passive < s->cap_passive) {
    s->passive[s->n_passive++] = id;   // age (FIFO) lane
    queued = 1u;
  }
  if (!queued) {
    return 0u;
  }
  s->cpicked[id]   = 0u;
  s->cstale[id]    = 0u;
  s->cindexed[id] &= (u8)~CNF_VAV_NONSPLIT;
  if (s->sq != NULL && !cnf_sq_pend(s, id)) {
    cnf_sq_disable(s);
  }
  s->cpark_by[id] = ~0u;
  return 1u;
}

// Stored clause id is a record from now on: component g stands for it.  It
// may be in the indices, where it must not simplify the component.
static void cnf_hand_over(CnfState *s, u32 id, u32 g) {
  s->cpicked[id]   = 1u;
  s->cindexed[id] |= CNF_VAV_NONSPLIT;
  if (!s->vav_queue) {
    (void)cnf_park_by(s, id, s->guard_comp[g]);
  }
}

// Component id waits for clause by to lose an assumption, but by is about to
// be replaced by a SAT clause over the component: it comes back at once.
static void cnf_unpark_comp(CnfState *s, u32 id) {
  if (!s->cstale[id] || s->cpark_by[id] == ~0u || s->cpark_by[id] == id) {
    return;
  }
  if (cnf_vgen_back_on(s)) {
    cnf_vgen_unhold(s, id);
    cnf_vgen_back(s, id);
    return;
  }
  u32 at = 0u;
  while (at < s->n_parked && s->parked[at] != id) {
    at++;
  }
  if (at == s->n_parked) {
    return;
  }
  if (!cnf_unpark(s, id)) {
    return;
  }
  s->n_parked--;
  memmove(s->parked + at, s->parked + at + 1u, (size_t)(s->n_parked - at) * sizeof(u32));
}

static void cnf_model_changed(CnfState *s, u8 have_model) {
  s->model_epoch++;
  s->n_models++;
  cnf_vgen_parked_again(s, 1u);
  u32 keep = 0u;
  for (u32 i = 0; i < s->n_parked; i++) {
    u32 id = s->parked[i];
    if (s->clauses[id] == NULL) {
      s->cstale[id]   = 0u;
      s->cpark_by[id] = ~0u;
      continue;
    }
    if (have_model && s->cpark_by[id] != ~0u) {
      if (cnf_aset_active(s, s->cassume[s->cpark_by[id]])) {
        s->parked[keep++] = id;
        continue;
      }
      s->cpark_by[id] = ~0u;
    }
    if (!cnf_is_active(s, id)) { s->parked[keep++] = id; continue; }
    if (s->vav_thaw_fs && s->vav_on && s->avatar_on && have_model && !s->discount &&
        !s->cguard[id] && !(s->cindexed[id] & 2u) && cnf_recheck_subsumed(s, id, 0u)) {
      s->cstale[id] = 0u;
      continue;
    }
    if (!cnf_unpark(s, id)) {
      s->parked[keep++] = id;
    }
  }
  s->n_parked = keep;
  cnf_vgen_parked_again(s, 0u);
}

// Adopt a model (m[g] the solver's value of guard g; NULL: every guard
// TRUE, the keep-all fallback).  On change, every parked clause whose
// guards are now all-TRUE (and whose simplifying rule, if any, left the
// model) re-enters both pick lanes (matching add-time queueing); still-
// blocked ids stay parked.
static void cnf_model_adopt(CnfState *s, const signed char *m) {
  u8 deleting = s->vav_on && s->avatar_on && s->vav_delete == 1u && !s->vav_queue;
  if (deleting && m != NULL) {
    for (u32 g = 0u; g < s->n_guards; g++) {
      if (s->model[g] && !m[g]) {
        cnf_vav_delete_children(s, m);
        if (s->status == ATP_ABORTED) {
          return;
        }
        break;
      }
    }
  }
  u8 changed = 0u;
  for (u32 g = 0; g < s->n_guards; g++) {
    u8 v = (m == NULL || m[g] != 0) ? 1u : 0u;
    if (s->model[g] != v) {
      s->model[g] = v;
      changed = 1u;
      if (deleting && v) {
        cnf_vav_restore(s, g);
      }
    }
  }
  if (changed) {
    cnf_model_changed(s, m != NULL);
  }
}

// Decide the guard theory {split clauses} u {refutation clauses} and
// refresh the model.  0 iff propositionally UNSAT: the case analysis
// is exhausted and the caller closes the run.  On SAT the solver's model
// is adopted; a solve stopped by the deadline, or out of memory, falls
// back to the all-TRUE keep-all model (everything active).
static u8 cnf_avatar_solve(CnfState *s) {
  if (s->sat == NULL) return 1u;
  if (s->vav_on) {
    // Vampire recomputes its model once the clauses are processed
    // (Splitter::onAllProcessed): cnf_step's next pick.
    s->vav_dirty = 1u;
    return 1u;
  }
  int r = cdcl_solve(s->sat, NULL, 0u, 0u);
  if (r == 0) return 0u;
  if (r < 0) {
    s->n_sat_unknown++;
    cnf_model_adopt(s, NULL);
    return 1u;
  }
  cnf_model_adopt(s, s->sat->model);
  return 1u;
}

// --- split events ---------------------------------------------------------

static u8 cnf_split_reserve(CnfState *s) {
  if (s->n_split >= s->cap_split) {
    u32 nc = (s->cap_split == 0u) ? 8u : s->cap_split * 2u;
    void *p = realloc(s->split_pos,  (size_t)nc * sizeof(u32));
    if (p != NULL) s->split_pos  = (u32 *)p;
    void *q = realloc(s->split_neg,  (size_t)nc * sizeof(u32));
    if (q != NULL) s->split_neg  = (u32 *)q;
    void *r = realloc(s->split_orig, (size_t)nc * sizeof(u32));
    if (r != NULL) s->split_orig = (u32 *)r;
    if (p == NULL || q == NULL || r == NULL) return 0u;
    s->cap_split = nc;
  }
  if (2u * (s->n_split + 1u) > s->split_slot_cap) {
    u32 nc = (s->split_slot_cap == 0u) ? 64u : 2u * s->split_slot_cap;
    u32 *ns = (u32 *)calloc(nc, sizeof(u32));
    if (ns == NULL) return 0u;
    for (u32 e = 0; e < s->n_split; e++) {
      u32 k = (u32)cnf_mix64(((u64)s->split_pos[e] << 32) | s->split_neg[e]) & (nc - 1u);
      while (ns[k] != 0u) k = (k + 1u) & (nc - 1u);
      ns[k] = e + 1u;
    }
    free(s->split_slot);
    s->split_slot = ns;
    s->split_slot_cap = nc;
  }
  return 1u;
}

// A bit for each guard of the set, so a subset's bits are a subset too.
static u64 cnf_aset_sig(const CnfState *s, u32 x) {
  u32        n;
  const u32 *g   = cnf_aset_list(s, x, &n);
  u64        sig = 0u;
  for (u32 i = 0u; i < n; i++) {
    sig |= 1ull << (cnf_mix64(g[i]) >> 58);
  }
  return sig;
}

// Room for a refutation under asum. The recorded sets stay an antichain:
// 0 when one of them lies within asum, whose SAT clause is then
// propositionally subsumed, and the ones that asum lies within go (their
// clause records stay in the store).  Deep runs otherwise gather tens of
// thousands of wide sets, each paying a store, a sweep and a solve.
static u8 cnf_refut_open(CnfState *s, u32 asum) {
  u64 sig  = cnf_aset_sig(s, asum);
  u8  wide = 0u;
  for (u32 r = 0u; r < s->n_refut; r++) {
    u64 other = s->refut_sig[r];
    if ((other & ~sig) == 0u && cnf_aset_subset(s, s->refut_mask[r], asum)) {
      return 0u;
    }
    wide |= (sig & ~other) == 0u;
  }
  u32 w = 0u;
  for (u32 r = 0u; wide && r < s->n_refut; r++) {
    if ((sig & ~s->refut_sig[r]) == 0u && cnf_aset_subset(s, asum, s->refut_mask[r])) {
      continue;
    }
    s->refut_mask[w]  = s->refut_mask[r];
    s->refut_sig[w]   = s->refut_sig[r];
    s->refut_id[w++]  = s->refut_id[r];
  }
  s->n_refut = wide ? w : s->n_refut;
  if (s->n_refut < s->cap_refut) {
    return 1u;
  }
  u32   nc = s->cap_refut == 0u ? 8u : 2u * s->cap_refut;
  void *p  = realloc(s->refut_mask, (size_t)nc * sizeof(u32));
  if (p != NULL) {
    s->refut_mask = (u32 *)p;
  }
  void *q = realloc(s->refut_id, (size_t)nc * sizeof(u32));
  if (q != NULL) {
    s->refut_id = (u32 *)q;
  }
  void *z = realloc(s->refut_sig, (size_t)nc * sizeof(u64));
  if (z != NULL) {
    s->refut_sig = (u64 *)z;
  }
  if (p == NULL || q == NULL || z == NULL) {
    return 0u;
  }
  s->cap_refut = nc;
  return 1u;
}

// Records the empty clause id under asum, for which cnf_refut_open made room.
static void cnf_refut_add(CnfState *s, u32 asum, u32 id) {
  s->cpicked[id] = 1u;   // provenance alone: never given
  s->refut_mask[s->n_refut] = asum;
  s->refut_sig[s->n_refut]  = cnf_aset_sig(s, asum);
  s->refut_id[s->n_refut++] = id;
}

// The recorded split event (pos, neg), or ~0u.  With insert, record e
// under it instead (cnf_split_reserve made room).
static u32 cnf_split_slot(CnfState *s, u32 pos, u32 neg, u32 insert) {
  u32 mask = s->split_slot_cap - 1u;
  u32 k = (u32)cnf_mix64(((u64)pos << 32) | neg) & mask;
  for (; s->split_slot[k] != 0u; k = (k + 1u) & mask) {
    u32 e = s->split_slot[k] - 1u;
    if (s->split_pos[e] == pos && s->split_neg[e] == neg) return e;
  }
  if (insert != ~0u) s->split_slot[k] = insert + 1u;
  return ~0u;
}

static int cnf_u32_cmp(const void *a, const void *b) {
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  return (x > y) - (x < y);
}

// Attempt the component split of `c` (provenance rule/parents; the
// assumption set is the parents' union).  On success the ORIGINAL is
// stored as a provenance-only record (skipped by both pick lanes),
// each NEW component is stored under its guard, and the SAT split
// clause is recorded; returns the original's id (c consumed).  A
// duplicate split event (all components memo-hit an already-recorded
// event) frees c and returns the recorded original.  Returns -2 when
// the clause does not split (c untouched; caller stores normally) and
// -1 on allocation failure (c untouched; the caller stores it whole,
// which is sound).  With single, a clause of one component is named as
// a component (Vampire's anc=all, cnf_vav_nonsplit).
// The SAT solver has the split of the new clause c already.  Vampire keeps
// c all the same, and it comes back with its assumptions.
static void cnf_vav_spare(CnfState *s, FolClause *c, FolInference rule, u32 parent_a,
                          u32 parent_b, u8 goal_force, u32 asum) {
  i32 id = cnf_vgen_back_on(s) && asum != 0u
               ? cnf_add_provenance(s, c, rule, parent_a, parent_b) : -1;
  if (id < 0) {
    fol_clause_free(c);
    return;
  }
  s->cpicked[(u32)id] = 1u;
  s->cgoal[(u32)id]  |= goal_force;
  if (!cnf_vgen_shelve(s, (u32)id, 0u)) {
    cnf_retire(s, (u32)id);
  }
}

// Splitter::conjectureSingleton (Saturation/Splitter.cpp:745-773), cn=on:
// each literal of clause id's component comp is named as a component of its
// own.  No SAT clause asks for it.  The solver tries it first, and the
// minimized model keeps it until a refutation denies it.
static void cnf_vav_cleave(CnfState *s, u32 id, const FolClause *comp, u8 down) {
  for (u32 q = 0u; q < comp->n_lits; q++) {
    FolClause *one = fol_clause_new(1u);
    if (one == NULL) {
      fol_lost(FOL_LOST_ALLOC);
      return;
    }
    one->lits[0] = comp->lits[down ? comp->n_lits - 1u - q : q];
    cnf_settle_vars(s, one);
    u32 h = cnf_comp_hash(one), g = cnf_guard_find(s, one, h);
    if (g != ~0u) {
      fol_clause_free(one);
    } else {
      g = cnf_guard_alloc(s, 0u);
      u32 set = g != ~0u ? cnf_aset_intern(s, &g, 1u) : ~0u, v = set != ~0u ? cnf_vav_new_var(s) : 0u;
      i32 at = -1;
      if (v != 0u) {
        cnf_vav_bind(s, g, 2u * (v - 1u));
        at = cnf_add_clause_traced(s, one, FOL_INF_SPLIT, id, FOL_NO_PARENT);
      }
      if (at < 0) {
        fol_lost(FOL_LOST_ALLOC);
        fol_clause_free(one);
        return;
      }
      s->cassume[(u32)at] = set;
      s->cguard[(u32)at]  = g + 1u;
      cnf_guard_name(s, g, (u32)at, h);
      s->vav_dirty = 1u;
    }
    u32 level = s->vav_name[g];
    if (level != ~0u) {
      vsat_suggest(s->vsat, level);
      s->vav_sticky[level] = 1u;
      vsat_push(s->vsat, &s->vsat->touched, 1u + level / 2u);
    }
  }
}

// Splitter::handleNonSplittable (Splitter.cpp:773-780) for clause id.
static void cnf_vav_cleave_whole(CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  if (s->vav_cleave && s->vav_on && s->avatar_on == 1u && c != NULL && c->n_lits > 1u &&
      s->cguard[id] == 0u && fol_components(c, NULL, NULL) == 1u) {
    cnf_vav_cleave(s, id, c, 0u);
  }
}

// Vampire's names for a fresh component of a split and for its complement: a
// ground unit takes its atom's var, new unless the opposite unit is named
// (addGroundComponent, Splitter.cpp:1189-1229).
static u8 cnf_vav_name_fresh(CnfState *s, const FolClause *comp, u8 gunit, u32 g, u32 opp, u32 compl) {
  if (gunit && opp != ~0u && s->vav_name[opp] != ~0u && s->vav_lvl[s->vav_name[opp] ^ 1u] == ~0u) {
    cnf_vav_name_component(s, g, s->vav_name[opp] ^ 1u);
    return 1u;
  }
  u32 v = cnf_vav_new_var(s);
  if (v == 0u) {
    return 0u;
  }
  if (gunit) {
    s->vav_atom[v - 1u] = comp->lits[0].atom;
  }
  u32 lvl = 2u * (v - 1u) + ((gunit && comp->lits[0].sign) ? 1u : 0u);
  if (compl != ~0u) {
    cnf_vav_bind(s, compl, lvl ^ 1u);
  }
  cnf_vav_name_component(s, g, lvl);
  return 1u;
}

static i32 cnf_try_split(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b, u8 goal_force,
                         i32 existing_id, u8 single) {
  if (!s->avatar_on || c == NULL || (c->n_lits < 2u && !single)) {
    return -2;
  }
  // Scoped splitting (avatar_on == 2): spend guards on INPUT clauses
  // and conjecture-descended conclusions only.  Unscoped runs on
  // flood-class problems split axiom-side junk before the case
  // analysis near the goal starts.  Splitting scope is a strategy
  // choice, never a soundness one.
  u8 normalized_input = rule == FOL_INF_THEORY_FLATTENING || cnf_folded_input(s, rule, parent_a) ||
                        (rule == FOL_INF_NORM_INEQ && parent_a != FOL_NO_PARENT &&
                         (s->trace[parent_a].rule == FOL_INF_INPUT ||
                          s->trace[parent_a].rule == FOL_INF_THEORY_FLATTENING));
  if (s->avatar_on == 2u && rule != FOL_INF_INPUT && !normalized_input && !(goal_force & CNF_GOAL) && !single) {
    u8 goal = 0u;
    if (parent_a != FOL_NO_PARENT && cnf_goal(s, parent_a)) goal = 1u;
    if (parent_b != FOL_NO_PARENT && cnf_goal(s, parent_b)) goal = 1u;
    if (!goal) return -2;
  }
  u8 comp_of[FOL_MAX_LITS], order[FOL_MAX_LITS];
  u32 m = fol_components(c, comp_of, order);
  if (m < 2u && !single) {
    return -2;
  }
  u32 asum = (existing_id >= 0)
      ? s->cassume[(u32)existing_id]
      : cnf_aset_union(s,
          (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
          (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  if (asum == ~0u) return -1;
  FolClause *comp[FOL_MAX_LITS];
  u32 comp_guard[FOL_MAX_LITS], comp_h[FOL_MAX_LITS], comp_set[FOL_MAX_LITS];
  u32 opp_guard[FOL_MAX_LITS];
  i32 comp_id[FOL_MAX_LITS];
  u8  fresh[FOL_MAX_LITS], gunit[FOL_MAX_LITS];
  // Vampire AVATAR mode, -aac ground: the complementary unit of a fresh
  // ground component, named by the other literal of its var.
  FolClause *compl_c[FOL_MAX_LITS];
  u32 compl_guard[FOL_MAX_LITS], compl_set[FOL_MAX_LITS];
  u32 n_fresh = 0u;
  for (u32 k = 0; k < m; k++) {
    compl_c[k] = NULL;
    compl_guard[k] = ~0u;
  }
  for (u32 k = 0; k < m; k++) {
    opp_guard[k] = ~0u;
    comp_id[k] = -1;
    gunit[k] = 0u;
    u32 cn = 0u;
    for (u32 i = 0; i < c->n_lits; i++)
      if (comp_of[i] == k) cn++;
    comp[k] = fol_clause_new(cn);
    if (comp[k] == NULL) {
      for (u32 j = 0; j < k; j++) fol_clause_free(comp[j]);
      return -1;
    }
    cn = 0u;
    for (u32 q = 0; q < c->n_lits; q++) {
      u32 i = s->keep_vars ? order[q] : q;
      if (comp_of[i] == k) comp[k]->lits[cn++] = c->lits[i];
    }
    cnf_settle_vars(s, comp[k]);
    comp_h[k] = cnf_comp_hash(comp[k]);
    comp_guard[k] = cnf_guard_find(s, comp[k], comp_h[k]);
    fresh[k] = (comp_guard[k] == ~0u) ? 1u : 0u;
    if (fresh[k] && cn == 1u) {
      u64 vm = 0ull;
      u8 over = 0u;
      fol_term_varmask(comp[k]->lits[0].atom, &vm, &over);
      if (vm == 0ull && !over) {
        FolLit ol = { .atom = comp[k]->lits[0].atom,
                      .sign = (u8)(1u - comp[k]->lits[0].sign) };
        FolClause oc = { .lits = &ol, .n_lits = 1u };
        opp_guard[k] = cnf_guard_find(s, &oc, cnf_comp_hash(&oc));
        gunit[k] = 1u;
      }
    }
    n_fresh += fresh[k];
  }
  // Variants among the components share the name of the last one, which
  // Vampire names first.
  u32 kept = 0u;
  for (u32 k = 0; k < m; k++) {
    u32 j = k + 1u;
    while (s->vav_on && j < m && (comp_h[j] != comp_h[k] || !cnf_comp_eq(comp[j], comp[k]))) {
      j++;
    }
    if (s->vav_on && j < m) {
      fol_clause_free(comp[k]);
      n_fresh -= fresh[k];
      continue;
    }
    comp[kept]       = comp[k];
    comp_h[kept]     = comp_h[k];
    comp_guard[kept] = comp_guard[k];
    opp_guard[kept]  = opp_guard[k];
    gunit[kept]      = gunit[k];
    fresh[kept]      = fresh[k];
    kept++;
  }
  m = kept;
  u32 gl[FOL_MAX_LITS];
  u32 pos = ~0u;
  if (!cnf_split_reserve(s)) goto fail;
  if (n_fresh == 0u) {
    // Every component memoized: dedupe the split event.
    for (u32 k = 0; k < m; k++) gl[k] = comp_guard[k];
    qsort(gl, m, sizeof(u32), cnf_u32_cmp);
    u32 w = 0u;
    for (u32 k = 0; k < m; k++)
      if (w == 0u || gl[w - 1u] != gl[k]) gl[w++] = gl[k];
    pos = cnf_aset_intern(s, gl, w);
    if (pos == ~0u) goto fail;
    u32 e = cnf_split_slot(s, pos, asum, ~0u);
    if (e != ~0u) {
      if (s->vav_on) {
        // Vampire adds a re-derived split clause again (Splitter.cpp:1050).
        cnf_vav_add(s, single ? "non-splittable" : "split", asum, comp_guard, m);
      }
      for (u32 k = 0; k < m; k++) fol_clause_free(comp[k]);
      if (existing_id < 0) {
        cnf_vav_spare(s, c, rule, parent_a, parent_b, goal_force, asum);
      } else {
        s->cpicked[(u32)existing_id] = 1u;
      }
      return (i32)s->split_orig[e];
    }
  }
  // The model selects one branch of the split: the fresh guards occur
  // in no other SAT clause, so setting them extends the model.  When a
  // named component is already TRUE (or the parent assumptions do not
  // hold) every fresh guard enters FALSE; otherwise the fresh component
  // holding the earliest literal enters TRUE and the others FALSE (the
  // left branch first, as in SPASS's splitting rule).  The rest stay
  // parked until a branch refutation moves the model to them.
  u8  covered = cnf_aset_active(s, asum) ? 0u : 1u;
  u32 pick = ~0u;
  u32 fallback_pick = ~0u;
  for (u32 k = 0; k < m; k++) {
    if (!fresh[k]) {
      if (s->model[comp_guard[k]]) covered = 1u;
    } else {
      if (fallback_pick == ~0u) fallback_pick = k;
      if (pick == ~0u && (opp_guard[k] == ~0u || !s->model[opp_guard[k]])) {
        pick = k;
      }
    }
  }
  if (pick == ~0u) pick = fallback_pick;
  if (covered) pick = ~0u;
  if (s->vav_on) {
    pick = ~0u;   // a new name waits for Vampire's next model
  }
  // Fresh guards first, so a failure leaves nothing stored (an orphan
  // guard is a free variable of the theory).
  for (u32 k = 0; k < m; k++) {
    if (!fresh[k]) continue;
    comp_guard[k] = cnf_guard_alloc(s, (k == pick) ? 1u : 0u);
    if (comp_guard[k] == ~0u) goto fail;
    comp_set[k] = cnf_aset_intern(s, &comp_guard[k], 1u);
    if (comp_set[k] == ~0u) goto fail;
    if (s->vav_on && s->vav_aac && gunit[k] && opp_guard[k] == ~0u) {
      compl_c[k] = fol_clause_new(1u);
      if (compl_c[k] == NULL) {
        goto fail;
      }
      compl_c[k]->lits[0].atom = comp[k]->lits[0].atom;
      compl_c[k]->lits[0].sign = (u8)(1u - comp[k]->lits[0].sign);
      compl_guard[k] = cnf_guard_alloc(s, 0u);
      if (compl_guard[k] == ~0u) {
        goto fail;
      }
      compl_set[k] = cnf_aset_intern(s, &compl_guard[k], 1u);
      if (compl_set[k] == ~0u) {
        goto fail;
      }
    }
  }
  u8 cleave = s->vav_on && s->vav_cleave;
  // Vampire names the components last literal first: getComponents
  // pushes the roots in ascending order and its iterator pops the top
  // (Splitter.cpp:895-955, Lib/Stack.hpp).
  for (u32 k = s->vav_on && !cleave ? m : 0u; k-- > 0u;) {
    if (fresh[k] && !cnf_vav_name_fresh(s, comp[k], gunit[k], comp_guard[k], opp_guard[k], compl_guard[k])) {
      goto fail;
    }
  }
  if (pos == ~0u) {
    for (u32 k = 0; k < m; k++) gl[k] = comp_guard[k];
    qsort(gl, m, sizeof(u32), cnf_u32_cmp);
    u32 w = 0u;
    for (u32 k = 0; k < m; k++)
      if (w == 0u || gl[w - 1u] != gl[k]) gl[w++] = gl[k];
    pos = cnf_aset_intern(s, gl, w);
    if (pos == ~0u) goto fail;
  }
  // Store the original: provenance-only (never given, so it generates
  // nothing; it still serves the subsumption indexes, which is sound
  // under the assumption-subset gate).
  i32 orig = (existing_id >= 0) ? existing_id
                                : cnf_add_provenance(s, c, rule, parent_a, parent_b);
  if (orig < 0) goto fail;
  s->cpicked[(u32)orig] = 1u;
  s->cgoal[(u32)orig] |= goal_force;   // components inherit below
  i32 compl_id[FOL_MAX_LITS];
  for (u32 kk = 0; kk < m; kk++) {
    // Vampire mode stores in Vampire's order, the complement first
    // (Splitter.cpp:1219-1226), so equal keys tie as Vampire's numbers do.
    u32 k = s->vav_on ? m - 1u - kk : kk;
    compl_id[k] = -1;
    if (cleave && comp[k]->n_lits > 1u && !single) {
      cnf_vav_cleave(s, (u32)orig, comp[k], 1u);
    }
    if (cleave && fresh[k] &&
        !cnf_vav_name_fresh(s, comp[k], gunit[k], comp_guard[k], opp_guard[k], compl_guard[k])) {
      fol_lost(FOL_LOST_ALLOC);
      s->status = ATP_ABORTED;
    }
    if (!fresh[k]) {
      fol_clause_free(comp[k]);   // the guard's component clause stands
      continue;
    }
    if (compl_c[k] != NULL) {
      u32 hq = cnf_comp_hash(compl_c[k]);
      compl_id[k] = cnf_add_clause_traced(s, compl_c[k], FOL_INF_SPLIT,
                                          (u32)orig, FOL_NO_PARENT);
      if (compl_id[k] < 0) {
        fol_lost(FOL_LOST_ALLOC);
        fol_clause_free(compl_c[k]);
      } else {
        s->cassume[(u32)compl_id[k]] = compl_set[k];
        s->cguard[(u32)compl_id[k]]  = compl_guard[k] + 1u;
        cnf_guard_name(s, compl_guard[k], (u32)compl_id[k], hq);
      }
      compl_c[k] = NULL;
    }
    i32 idc = cnf_add_clause_traced(s, comp[k], FOL_INF_SPLIT,
                                    (u32)orig, FOL_NO_PARENT);
    if (idc < 0) {
      // Component store failed (OOM): the guard still enters the split
      // clause -- a free positive the SAT side can satisfy, so refutation
      // soundness holds, while saturation completeness is lost.
      fol_lost(FOL_LOST_ALLOC);
      fol_clause_free(comp[k]);
      continue;
    }
    s->cassume[(u32)idc] = comp_set[k];
    s->cguard[(u32)idc]  = comp_guard[k] + 1u;
    comp_id[k] = idc;
    cnf_guard_name(s, comp_guard[k], (u32)idc, comp_h[k]);
  }
  u32 e = s->n_split++;
  s->split_pos[e]  = pos;
  s->split_neg[e]  = asum;
  s->split_orig[e] = (u32)orig;
  cnf_split_slot(s, pos, asum, e);
  // Model maintenance: an event that allocated a fresh guard is
  // satisfied as recorded (above).  A memo-only event can be falsified
  // (every component branch FALSE while the parent assumptions hold):
  // re-solve; UNSAT here means every branch combination is already
  // refuted.
  u8 need_solve = 0u;
  if (s->vav_on) {
    cnf_vav_add(s, single ? "non-splittable" : "split", asum, comp_guard, m);
  }
  if (!cnf_sat_add(s, pos, asum)) {
    s->n_sat_unknown++;
  } else if (!s->sat->ok) {
    s->status = ATP_PROVED;
  } else if (n_fresh == 0u && cnf_aset_active(s, asum)) {
    u32 np;
    const u32 *gp = cnf_aset_list(s, pos, &np);
    u8 sat = 0u;
    for (u32 i = 0; i < np && !sat; i++) sat = s->model[gp[i]];
    if (!sat) need_solve = 1u;
  }
  if (s->vav_on) {
    // Two complementary units share Vampire's var: one of them holds
    // (g | g', recorded against the component, which the definitions
    // alone justify), and the exclusion below says at most one does.
    for (u32 k = 0; k < m && s->status == ATP_RUNNING; k++) {
      if (compl_id[k] >= 0) {
        opp_guard[k] = compl_guard[k];
      }
      if (!fresh[k] || !gunit[k] || comp_id[k] < 0 || opp_guard[k] == ~0u ||
          s->vav_name[opp_guard[k]] != (s->vav_name[comp_guard[k]] ^ 1u)) {
        continue;
      }
      u32 pair[2] = { comp_guard[k], opp_guard[k] };
      if (pair[0] > pair[1]) {
        pair[0] = opp_guard[k];
        pair[1] = comp_guard[k];
      }
      u32 cov = cnf_aset_intern(s, pair, 2u);
      if (cov == ~0u || !cnf_split_reserve(s) || cnf_split_slot(s, cov, 0u, ~0u) != ~0u) {
        continue;
      }
      u32 ec = s->n_split++;
      s->split_pos[ec]  = cov;
      s->split_neg[ec]  = 0u;
      s->split_orig[ec] = (u32)comp_id[k];
      cnf_split_slot(s, cov, 0u, ec);
      if (!cnf_sat_add(s, cov, 0u)) {
        s->n_sat_unknown++;
      } else if (!s->sat->ok) {
        s->status = ATP_PROVED;
      }
    }
  }
  // Link complementary ground unit components (A and ~A) directly in the
  // SAT solver as the 1-step binary-resolution exclusion (~g_A | ~g_notA),
  // avoiding redundant FO branch refutations on propositional/EPR splits.
  for (u32 k = 0; k < m && s->status == ATP_RUNNING; k++) {
    if (!fresh[k] || comp_id[k] < 0 || opp_guard[k] == ~0u) continue;
    u32 id_opp = s->guard_comp[opp_guard[k]];
    if (id_opp >= s->n || s->clauses[id_opp] == NULL) continue;
    u32 pair_asum = cnf_aset_union(s, comp_set[k], s->cassume[id_opp]);
    if (pair_asum == ~0u) continue;
    if (!cnf_refut_open(s, pair_asum)) continue;
    FolClause *emp = fol_clause_new(0u);
    if (emp == NULL) continue;
    i32 eid = cnf_add_clause_traced(s, emp, FOL_INF_RESOLVE,
                                    (u32)comp_id[k], id_opp);
    if (eid < 0) continue;
    cnf_refut_add(s, pair_asum, (u32)eid);
    if (!cnf_sat_add(s, 0u, pair_asum)) {
      s->n_sat_unknown++;
    } else if (!s->sat->ok) {
      s->status = ATP_PROVED;
      break;
    } else if (s->model[comp_guard[k]] && s->model[opp_guard[k]]) {
      need_solve = 1u;
    }
  }
  if (need_solve && s->status == ATP_RUNNING) {
    if (!cnf_avatar_solve(s)) s->status = ATP_PROVED;
  }
  return orig;
fail:
  for (u32 k = 0; k < m; k++) {
    fol_clause_free(comp[k]);
    fol_clause_free(compl_c[k]);
  }
  return -1;
}


// Vampire AVATAR mode: component guard g, named but its clause gone,
// is selected again: store the clause anew (Splitter.cpp:796-808).
static void cnf_vav_readd(CnfState *s, u32 g) {
  u32 old = s->guard_comp[g];
  if (!s->model[g] || old >= s->n || s->vav_comp[g] == NULL) {
    return;
  }
  if (s->clauses[old] != NULL) {
    cnf_unpark_comp(s, old);
    return;
  }
  u32 gs = cnf_aset_intern(s, &g, 1u);
  FolClause *cc = cnf_vav_copy(s->vav_comp[g]);
  if (gs == ~0u || cc == NULL) {
    fol_clause_free(cc);
    return;
  }
  cnf_vgen_number_as(s, old);
  i32 id = cnf_add_clause_traced(s, cc, FOL_INF_SPLIT, s->trace[old].parent_a, FOL_NO_PARENT);
  if (id < 0) {
    fol_clause_free(cc);
    return;
  }
  s->cassume[(u32)id] = gs;
  s->cguard[(u32)id]  = g + 1u;
  s->cindexed[(u32)id] |= s->cindexed[old] & CNF_LA_START;
  s->guard_comp[g]    = (u32)id;
  cnf_vgen_back(s, (u32)id);
}

static inline u64 cnf_kbo_call_count(void);
static void cnf_reclaim(u64 mark, u64 gc_snap, u64 kbo_snap);

// Whether the SAT solver has the clause ~asum | g from a non-splittable
// clause already, from now on yes.  Two clauses can give the same one, each
// with the other's component among its assumptions (_already_added,
// Splitter.cpp:882-888).
static u8 cnf_vav_seen(CnfState *s, u32 asum, u32 g) {
  u32 n;
  const u32 *gl = cnf_aset_list(s, asum, &n);
  u32 *lv = (u32 *)malloc(((size_t)n + 1u) * sizeof(u32));
  if (lv == NULL) {
    return 0u;
  }
  for (u32 i = 0u; i < n; i++) {
    lv[i] = s->vav_name[gl[i]] ^ 1u;
  }
  lv[n] = s->vav_name[g];
  qsort(lv, (size_t)n + 1u, sizeof(u32), cnf_u32_cmp);
  u32 key = cnf_aset_intern(s, lv, n + 1u);   // a set of literals, not of assumptions
  free(lv);
  if (key == ~0u) {
    return 0u;
  }
  if (key >= s->cap_vav_seen) {
    u32 nc = 2u * key + 64u;
    u8 *p = nc > key ? (u8 *)realloc(s->vav_seen, nc) : NULL;
    if (p == NULL) {
      return 0u;
    }
    memset(p + s->cap_vav_seen, 0, nc - s->cap_vav_seen);
    s->vav_seen     = p;
    s->cap_vav_seen = nc;
  }
  u8 seen = s->vav_seen[key];
  s->vav_seen[key] = 1u;
  return seen;
}


// Vampire AVATAR mode: Splitter::handleNonSplittable under -anc known,
// all_dependent or all (Saturation/Splitter.cpp:705-868).  A clause of
// one component that is a variant of a named component g is redundant
// for the first-order part: it becomes the SAT clause ~deps | g, once per
// distinct clause, unless it depends on g itself.  Under anc=all (or
// all_dependent, with assumptions) an unnamed one is named first, as a
// split of one component.  Returns the record standing for c, which is
// then consumed unless it is the stored existing_id, or -2 (c untouched).
static i32 cnf_vav_nonsplit(CnfState *s, FolClause *c, FolInference rule,
                            u32 parent_a, u32 parent_b, u8 goal_force,
                            i32 existing_id) {
  if (!s->vav_on || !s->avatar_on || c == NULL || c->n_lits == 0u) {
    return -2;
  }
  // Both congruence closure and SMT need every ground unit named
  // (shouldAddClauseForNonSplittable, Splitter.cpp:705-718).
  u8 gcc = 0u;
  if ((s->vav_acc || (s->smt_on && fol_arith_on())) && c->n_lits == 1u) {
    u64 vm = 0ull;
    u8 over = 0u;
    fol_term_varmask(c->lits[0].atom, &vm, &over);
    gcc = (vm == 0ull && !over) ? 1u : 0u;
  }
  if (s->vav_anc == 0u && !gcc) {
    return -2;
  }
  if (existing_id >= 0 && s->cguard[(u32)existing_id] != 0u) {
    return -2;   // a component (Splitter.cpp:986-988)
  }
  if (fol_components(c, NULL, NULL) > 1u) {
    return -2;
  }
  u32 asum = (existing_id >= 0)
      ? s->cassume[(u32)existing_id]
      : cnf_aset_union(s,
          (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
          (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  if (asum == ~0u) {
    return -2;
  }
  u32 g = ~0u;
  if (s->comp_slot_cap) {
    g = cnf_guard_find(s, c, cnf_comp_hash(c));
  }
  if (g == ~0u) {
    if (gcc || s->vav_anc == 3u || (s->vav_anc == 2u && asum != 0u)) {
      i32 r = cnf_try_split(s, c, rule, parent_a, parent_b, goal_force, existing_id, 1u);
      if (r < 0) {
        return -2;
      }
      u32 n;
      const u32 *pos = cnf_aset_list(s, s->split_pos[s->n_split - 1u], &n);
      if (n == 1u) {
        (void)cnf_vav_seen(s, asum, pos[0]);
      }
      return r;
    }
    return -2;
  }
  u32 gs = cnf_aset_intern(s, &g, 1u);
  if (gs == ~0u || !cnf_split_reserve(s)) {
    return -2;
  }
  cnf_vav_readd(s, g);
  u32 e = cnf_aset_subset(s, gs, asum) ? s->n_split : cnf_split_slot(s, gs, asum, ~0u);
  if (e == ~0u && cnf_vav_seen(s, asum, g)) {
    e = s->n_split;
  }
  if (e != ~0u) {
    // Self-dependent, or the same SAT clause again: only redundant.
    i32 rec = (existing_id >= 0) ? existing_id
            : (e < s->n_split) ? (i32)s->split_orig[e] : (i32)s->guard_comp[g];
    if (existing_id < 0) {
      cnf_vav_spare(s, c, rule, parent_a, parent_b, goal_force, asum);
    } else {
      cnf_hand_over(s, (u32)existing_id, g);
    }
    return rec;
  }
  i32 id = (existing_id >= 0) ? existing_id
                              : cnf_add_provenance(s, c, rule, parent_a, parent_b);
  if (id < 0) {
    return -2;
  }
  s->cpicked[(u32)id] = 1u;   // provenance-only, like a split original
  s->cindexed[(u32)id] |= CNF_VAV_NONSPLIT;
  s->cgoal[(u32)id]  |= goal_force;
  if (existing_id >= 0) {
    cnf_hand_over(s, (u32)id, g);
  }
  e = s->n_split++;
  s->split_pos[e]  = gs;
  s->split_neg[e]  = asum;
  s->split_orig[e] = (u32)id;
  cnf_split_slot(s, gs, asum, e);
  cnf_vav_add(s, "non-splittable", asum, &g, 1u);
  if (!cnf_sat_add(s, gs, asum)) {
    s->n_sat_unknown++;
  } else if (!s->sat->ok) {
    s->status = ATP_PROVED;
  }
  return id;
}

// Vampire's congruence closure (acc=on), and with arithmetic (sas=z3).
#include "scc.c"
#include "smt.c"

fn u8 cnf_tautology(const CnfState *s, const FolClause *c) {
  return fol_is_tautology(c) || (s->etr && fol_scc_tautology(c));
}

// The clauses of z's refutation, each with its theory or its two parents:
// the id of the last one, -1 when memory runs out.
static i32 cnf_smt_store(CnfState *s, FolSmt *z) {
  u32  top = (u32)z->conf + 1u;
  i32 *id = (i32 *)calloc((size_t)top, sizeof *id);
  i32  last = -1;
  if (id == NULL) {
    return -1;
  }
  id[top - 1u] = 1;
  for (u32 i = top; i-- > 0u;) {
    if (id[i] != 0 && z->step[i].pa >= 0) {
      id[z->step[i].pa] = id[z->step[i].pb] = 1;
    }
  }
  for (u32 i = 0u; i < top; i++) {
    const FolSmtStep *p = &z->step[i];
    if (id[i] == 0) {
      continue;
    }
    FolClause *c = p->n <= g_fol_lit_limit ? fol_clause_new(p->n) : NULL;
    for (u32 k = 0u; c != NULL && k < p->n; k++) {
      u32 x = z->lit[p->off + k];
      c->lits[k] = fol_smt_fact_lit(z, x / 2u);
      c->lits[k].sign ^= (u8)(x & 1u);
    }
    last = c == NULL || z->fail ? -1
         : cnf_add_clause_traced(s, c, (FolInference)p->rule, p->pa < 0 ? FOL_NO_PARENT : (u32)id[p->pa],
                                 p->pb < 0 ? FOL_NO_PARENT : (u32)id[p->pb]);
    if (last < 0) {
      fol_clause_free(c);
      break;
    }
    s->cpicked[(u32)last] = 1u;
    id[i] = last;
  }
  free(id);
  return last;
}

// One conflict of a theory as Vampire records it
// (SAT2FO::createConflictClause, SAT/SAT2FO.cpp:105-116): the negated
// core lits[core[0..n)] (Vampire vars vars[]) goes to Vampire's solver;
// the engine stores the ground clause, valid in the theory of equality
// or the end of z's refutation,
// and the guard clause it gives under the component names, the record a
// proof cites with the names' definitions.
static void cnf_vav_conflict(CnfState *s, const FolLit *lits, const u32 *vars, const i32 *core,
                             u32 n, FolSmt *z) {
  i32 sl[FOL_MAX_LITS] = { 0 };
  u32 gp[FOL_MAX_LITS], gn[FOL_MAX_LITS], np = 0u, nn = 0u;
  FolClause *t = (n <= g_fol_lit_limit) ? fol_clause_new(n) : NULL;
  if (t == NULL) {
    return;
  }
  u8 mapped = 1u;
  for (u32 i = 0; i < n; i++) {
    FolLit l = lits[core[i]];
    u32 v = vars[core[i]];
    t->lits[i].atom = l.atom;
    t->lits[i].sign = (u8)(1u - l.sign);
    sl[i] = (l.sign == 0u) ? -(i32)v : (i32)v;
    u32 lvl = 2u * (v - 1u) + (l.sign == 0u ? 1u : 0u);
    if (s->vav_lvl[lvl] != ~0u) {
      gp[np++] = s->vav_lvl[lvl];
    } else if (s->vav_lvl[lvl ^ 1u] != ~0u) {
      gn[nn++] = s->vav_lvl[lvl ^ 1u];
    } else {
      mapped = 0u;
    }
  }
  vsat_add_clause(s->vsat, sl, n);
  if (!mapped || !cnf_split_reserve(s)) {
    fol_clause_free(t);
    return;
  }
  qsort(gp, np, sizeof(u32), cnf_u32_cmp);
  qsort(gn, nn, sizeof(u32), cnf_u32_cmp);
  u32 pos = cnf_aset_intern(s, gp, np);
  u32 neg = cnf_aset_intern(s, gn, nn);
  if (pos == ~0u || neg == ~0u || cnf_split_slot(s, pos, neg, ~0u) != ~0u) {
    fol_clause_free(t);
    return;
  }
  i32 id;
  if (z != NULL) {
    fol_clause_free(t);
    id = cnf_smt_store(s, z);
  } else if ((id = cnf_add_clause_traced(s, t, FOL_INF_CC, FOL_NO_PARENT, FOL_NO_PARENT)) < 0) {
    fol_clause_free(t);
  }
  if (id < 0) {
    return;
  }
  s->cpicked[(u32)id] = 1u;
  s->cindexed[(u32)id] |= CNF_THEORY_CONFLICT;
  u32 e = s->n_split++;
  s->split_pos[e]  = pos;
  s->split_neg[e]  = neg;
  s->split_orig[e] = (u32)id;
  cnf_split_slot(s, pos, neg, e);
  if (!cnf_sat_add(s, pos, neg)) {
    s->n_sat_unknown++;
  } else if (!s->sat->ok) {
    s->status = ATP_PROVED;
  }
}

// SplittingBranchSelector::processDPConflicts (Saturation/
// Splitter.cpp:331-381) after a satisfiable solve under acc=on: the
// model's literals that name ground units (SAT2FO::collectAssignment,
// don't cares left out) go to congruence closure; while it refutes them,
// ShortConflictMetaDP (DP/ShortConflictMetaDP.cpp) keeps the cores at
// most one literal longer than the shortest, counting only literals not
// fixed at level 0, each core becomes a conflict clause, and the solver
// solves again.  Returns the last solve's result (1 sat, 0 unsat, -1
// unknown).  Past the deadline it keeps the last model, which the caller's
// next poll discards with the search.
static inline int cnf_wall_fired(void);

// The literals of the model that name ground units, and their vars.
static u32 cnf_vav_ground(const CnfState *s, FolLit *lits, u32 *vars) {
  u32 n = 0u;
  for (u32 v = 1; v <= s->vav_nvars; v++) {
    if (s->vav_atom[v - 1u] == (Term)~0ull) {
      continue;
    }
    int a = vsat_value(s->vsat, v);
    if (a == 2) {
      continue;
    }
    lits[n].atom = s->vav_atom[v - 1u];
    lits[n].sign = (a == 1) ? 0u : 1u;
    vars[n++] = v;
  }
  return n;
}

// The same with arithmetic, one conflict a model (fol_smt_check).
static void cnf_trace_lit(FolLit l, FILE *out);
static int cnf_vav_smt(CnfState *s) {
  int r = 1;
  while (r == 1 && s->status == ATP_RUNNING && !cnf_wall_fired()) {
    u32     nv = s->vav_nvars;
    FolLit *lits = (FolLit *)malloc(((size_t)nv + 1u) * sizeof(FolLit));
    u32    *vars = (u32 *)malloc(((size_t)nv + 1u) * sizeof(u32));
    if (s->vav_z == NULL) {
      s->vav_z = fol_smt_new();
    }
    FolSmt *z = s->vav_z;
    u32     n = lits != NULL && vars != NULL && z != NULL ? cnf_vav_ground(s, lits, vars) : 0u;
    u64     h = 1u;
    for (u32 i = 0u; i < n; i++) {
      h = cnf_mix64(h ^ (2u * vars[i] + lits[i].sign));
    }
    int ok = n == 0u || h == z->clear ? 1 : fol_smt_check(z, lits, vars, n);
    if (cnf_vav_tracing() && n > 0u && h != z->clear) {
      fprintf(stderr, "[TG] theory check: %u literals, %d, %u nodes (%u %u %u %u), %u pivots, %u rows%s", n, ok,
              z->nodes, z->splits[0], z->splits[1], z->splits[2], z->splits[3], z->pivots, z->nrow,
              ok == 0 ? "," : "\n");
      for (u32 i = 0u; ok == 0 && i < z->step[z->conf].n; i++) {
        u32 f = z->lit[z->step[z->conf].off + i] / 2u;
        fputs(i > 0u ? " & " : " ", stderr);
        cnf_trace_lit(z->fact[f].lit, stderr);
      }
      fputs(ok == 0 ? "\n" : "", stderr);
    }
    if (ok == 0) {
      const FolSmtStep *p = &z->step[z->conf];
      i32              *core = (i32 *)malloc(((size_t)p->n + 1u) * sizeof *core);
      for (u32 i = 0u; core != NULL && i < p->n; i++) {
        core[i] = (i32)(z->lit[p->off + i] / 2u);
      }
      if (core != NULL) {
        cnf_vav_conflict(s, lits, vars, core, p->n, z);
      }
      free(core);
      s->smt_conflicts++;
      ok = s->vsat->mvalid;   // kept: the conflict could not be recorded
      r = ok ? 1 : s->status == ATP_RUNNING ? vsat_solve(s->vsat) : 0;
    }
    if (ok != 0 && z != NULL) {
      z->clear = h;
    }
    if (z != NULL && z->fail) {
      fol_smt_free(z);
      s->vav_z = NULL;
    }
    free(lits);
    free(vars);
    if (ok != 0) {
      break;
    }
  }
  return r;
}

static int cnf_vav_dp(CnfState *s) {
  for (;;) {
    if (cnf_wall_fired()) {
      return 1;
    }
    u32 nv = s->vav_nvars;
    FolLit *lits = (FolLit *)malloc(((size_t)nv + 1u) * sizeof(FolLit));
    u32    *vars = (u32 *)malloc(((size_t)nv + 1u) * sizeof(u32));
    if (s->vav_cc == NULL) {
      s->vav_cc = fol_scc_new();
    }
    FolScc *cc = s->vav_cc;
    if (lits == NULL || vars == NULL || cc == NULL) {
      free(lits);
      free(vars);
      return 1;
    }
    u32 n = cnf_vav_ground(s, lits, vars);
    fol_scc_reset(cc);
    for (u32 i = 0; i < n; i++) {
      fol_scc_add(cc, lits[i], (i32)i);
    }
    if (cc->oom || !fol_scc_unsat(cc)) {
      free(lits);
      free(vars);
      return 1;
    }
    u32 nu = cc->nunsat, ncore = 0u, cap = 0u, minsz = ~0u, k = 0u, added = 0u;
    i32 *buf = NULL;
    u32 *off = (u32 *)malloc(((size_t)nu + 1u) * sizeof(u32));
    u32 *sz  = (u32 *)malloc(((size_t)nu + 1u) * sizeof(u32));
    i32 *one = (i32 *)malloc(((size_t)n + 1u) * sizeof(i32));
    for (; k < nu && off != NULL && sz != NULL && one != NULL; k++) {
      u32 m = fol_scc_core(cc, k, one, n);
      if (m == 0u) {
        break;
      }
      if (ncore + m > cap) {
        u32 nc = 2u * (ncore + m);
        i32 *nb = (i32 *)realloc(buf, (size_t)nc * sizeof(i32));
        if (nb == NULL) {
          break;
        }
        buf = nb;
        cap = nc;
      }
      memcpy(buf + ncore, one, (size_t)m * sizeof(i32));
      off[k] = ncore;
      ncore += m;
      off[k + 1u] = ncore;
      sz[k] = 0u;
      for (u32 i = 0; i < m; i++) {
        sz[k] += (s->vsat->assigns[vars[one[i]] - 1u] < 0) ? 1u : 0u;
      }
      minsz = (sz[k] < minsz) ? sz[k] : minsz;
    }
    for (u32 j = (k == nu) ? nu : 0u; j-- > 0u && s->status == ATP_RUNNING;) {
      if (nu == 1u || sz[j] <= minsz + 1u) {
        cnf_vav_conflict(s, lits, vars, buf + off[j], off[j + 1u] - off[j], NULL);
        added++;
      }
    }
    free(buf);
    free(off);
    free(sz);
    free(one);
    free(lits);
    free(vars);
    if (s->status != ATP_RUNNING) {
      return 0;
    }
    if (added == 0u) {
      return 1;
    }
    int r = vsat_solve(s->vsat);
    if (r != 1) {
      return r;
    }
  }
}

// Vampire AVATAR mode: Splitter::onAllProcessed (Saturation/
// Splitter.cpp:665-703) once a given clause's conclusions are stored.
// Whether level is selected when the solver gives its var value.
static u8 cnf_vav_chosen(const CnfState *s, u32 level, int value) {
  return value == (int)(1u - (level & 1u)) || (value == 2 && s->vav_sticky[level]);
}

// Solve, read vars 1..n through the minimizer and update the selection
// (SplittingBranchSelector::updateSelection, Splitter.cpp:385-444): a
// true var selects its positive level and drops the negative one, a
// false var the reverse, a don't care drops both but for a sticky one,
// which it selects.  The selection is the
// guards' model.  Vampire's theory is the engine's, so the engine's
// CDCL instance confirms an unsatisfiable one and decides the close.
static void cnf_vav_recompute(CnfState *s) {
  s->vav_dirty = 0u;
  if (s->vsat == NULL || s->sat == NULL) {
    return;
  }
  int r = vsat_solve(s->vsat);
  if (r == 1 && (s->vav_acc || (s->smt_on == 2u && fol_arith_on()))) {
    r = s->smt_on == 2u && fol_arith_on() ? cnf_vav_smt(s) : cnf_vav_dp(s);
    if (s->status != ATP_RUNNING) {
      return;
    }
  }
  if (r == 0) {
    int c = cdcl_solve(s->sat, NULL, 0u, 0u);
    if (c == 0) {
      s->status = ATP_PROVED;
      return;
    }
    s->vav_mismatch++;
    cnf_model_adopt(s, (c > 0) ? s->sat->model : NULL);
    return;
  }
  if (r < 0) {
    s->n_sat_unknown++;
    cnf_model_adopt(s, NULL);
    return;
  }
  // Deletion needs both models at once. Tracing reports changes in SAT
  // level order. Otherwise each bound guard can take its value directly.
  u8 back = cnf_vgen_back_on(s);
  if (!back && s->vav_delete != 1u && !cnf_vav_tracing()) {
    u8 changed = 0u;
    for (u32 g = 0u; g < s->n_guards; g++) {
      u32 level = s->vav_name[g];
      if (level == ~0u) {
        continue;
      }
      u8 now = cnf_vav_chosen(s, level, vsat_value(s->vsat, 1u + level / 2u));
      s->vav_sel[level] = now;
      changed |= s->model[g] ^ now;
      s->model[g] = now;
    }
    s->vsat->touched.n = 0u;
    s->vsat->n_known   = 0u;
    if (changed) {
      cnf_model_changed(s, 1u);
    }
    return;
  }
  const u32 *moved = NULL;
  u32 nadd = 0u, nrem = 0u;
  u32 n_moved = vsat_changes(s->vsat, &moved);
  u32 *add = (u32 *)malloc(((size_t)n_moved + 1u) * 4u * sizeof(u32)), *rem = add + 2u * ((size_t)n_moved + 1u);
  for (u32 i = 0u; i < n_moved; i++) {
    u32 v = moved[i];
    int a = vsat_value(s->vsat, v);
    u32 lv[2] = { 2u * (v - 1u), 2u * (v - 1u) + 1u };
    for (u32 k = 0; k < 2u; k++) {
      u8 now = s->vav_lvl[lv[k]] != ~0u && cnf_vav_chosen(s, lv[k], a);
      if (now != s->vav_sel[lv[k]] && add != NULL) {
        if (now) {
          add[nadd++] = s->vav_lvl[lv[k]];
        } else {
          rem[nrem++] = s->vav_lvl[lv[k]];
        }
      }
      s->vav_sel[lv[k]] = now;
    }
  }
  if (add != NULL) {
    cnf_vav_trace(s, "recomputeModel: +", 0u, add, nadd);
    cnf_vav_trace(s, "recomputeModel: -", 0u, rem, nrem);
  }
  if (back && add != NULL) {
    cnf_vgen_model(s, add, nadd, rem, nrem);
    free(add);
    return;
  }
  signed char *m = (signed char *)malloc((size_t)s->n_guards + 1u);
  if (m != NULL) {
    for (u32 g = 0; g < s->n_guards; g++) {
      u32 l = s->vav_name[g];
      m[g] = (signed char)((l != ~0u) ? s->vav_sel[l] : s->model[g]);
    }
  }
  cnf_model_adopt(s, m);
  free(add);
  free(m);
}

static i32 cnf_irw_admit(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b, u8 goal);
static u8 cnf_given_split(CnfState *s, u32 given_id);

// Shared store: the AVATAR split attempt, else the plain traced add.
// goal_force marks the clause (and its components) conjecture-related.
// A redundant split can return an existing clause without consuming
// the age hand-off in cnf_add_clause_traced.
static i32 cnf_store_sig(CnfState *s, FolClause *c, FolInference rule, u32 parent_a,
                         u32 parent_b, u8 goal_force, const CnfClauseSig *known) {
  // goal_next already holds the goal bits a queued turn carries (cnf_vg_turn).
  u8 goal_carried = (s != NULL && cnf_vgen_turning(s)) ? s->goal_next : 0u;
  goal_force |= goal_carried;
  if (s == NULL || c == NULL || cnf_reject_vars(s, c)) {
    g_cnf_age_of = FOL_NO_PARENT;
    return -1;
  }
  if (s->irw && (!s->gs_on || (s->avatar_on && !s->sac))) {
    i32 id = cnf_irw_admit(s, c, rule, parent_a, parent_b, goal_force);
    if (id == -1 && rule == FOL_INF_INPUT) {
      fol_clause_free(c);
    }
    if (id != -2) {
      return id;
    }
  }
  if (!s->sac && !cnf_split_waits(s)) {
    u32 first = s->n;
    i32 sp = cnf_try_split(s, c, rule, parent_a, parent_b, goal_force, -1, 0u);
    if (sp == -2) {
      sp = cnf_vav_nonsplit(s, c, rule, parent_a, parent_b, goal_force, -1);
    }
    if (sp >= 0) {
      g_cnf_age_of = FOL_NO_PARENT;
      if ((u32)sp >= first) {
        (void)cnf_vgen_shelve(s, (u32)sp, 0u);
      }
      return sp;
    }
  }
  // The goal mark must be in place before the clause enters the heaps:
  // lowering a stored key in place breaks the heap order, and a re-pushed
  // twin cannot rise past its stale self.
  s->goal_next = goal_force;
  // Only an unchanged clause reaches this point. Split components and
  // rewritten conclusions compute their own signatures when admitted.
  i32 id = cnf_add_clause_sig(s, c, rule, parent_a, parent_b, known);
  s->goal_next = goal_carried;
  if (id >= 0 && !s->sac && !cnf_split_waits(s)) {
    cnf_vav_cleave_whole(s, (u32)id);
  }
  return id;
}

static i32 cnf_store_new(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b, u8 goal_force) {
  return cnf_store_sig(s, c, rule, parent_a, parent_b, goal_force, NULL);
}

// Public entry point: user-added clauses get the INPUT marker.
fn i32 cnf_add_clause(CnfState *s, FolClause *c) {
  if (s == NULL || c == NULL) return -1;
  cnf_settle_vars(s, c);
  return cnf_store_new(s, c, FOL_INF_INPUT,
                       FOL_NO_PARENT, FOL_NO_PARENT, 0u);
}

fn i32 cnf_add_clause_goal(CnfState *s, FolClause *c, u8 goal_related) {
  if (s == NULL || c == NULL) return -1;
  cnf_settle_vars(s, c);
  return cnf_store_new(s, c, FOL_INF_INPUT,
                       FOL_NO_PARENT, FOL_NO_PARENT, goal_related);
}

// Ordering-aware demodulation: when CnfState carries a reduction
// ordering, gate each rewrite `s -> t` on σ(s) > σ(t).  Without any
// ordering set, demod fires unconditionally (the same naïve behaviour
// the Stage 11 forward + Stage 12 backward demod relied on).
//
// Dispatch priority for multiple set orderings: WPO > RPO > LPO > KBO.
//
// KBO compares without the per-term memo (thvm_kbo_nomemo): the clauses
// compared here are mostly built fresh, so a memo keyed by cell rarely
// hits and every miss pays a fill; one walk over the divergent subterms,
// as Vampire's KBO::State::traverse does (Kernel/KBO.cpp), is cheaper.
// g_cnf_kbo_calls ticks once per thvm_lpo() dispatch, the one memo-served
// ordering here. cnf_reclaim snapshots it alongside HEAP_NEXT/gc_count() so
// a candidate-generation window that never once compared through the memo
// can skip the memo-wide epoch bump on rollback (see cnf_reclaim below).
static u64 g_cnf_kbo_calls = 0;
static inline u64 cnf_kbo_call_count(void) { return g_cnf_kbo_calls; }
static KboCmp cnf_compare(const CnfState *s, Term lhs, Term rhs) {
  if (s == NULL) return KBO_UN;
  if (s->cnf_wpo != NULL) return (KboCmp)thvm_wpo(lhs, rhs, s->cnf_wpo);
  if (s->cnf_rpo != NULL) return (KboCmp)thvm_rpo(lhs, rhs, s->cnf_rpo);
  if (s->cnf_lpo != NULL) {
    g_cnf_kbo_calls++;
    LpoCmp r = thvm_lpo_vampire(lhs, rhs, s->cnf_lpo);
#ifdef LPO_VAMPIRE_SELFCHECK
    LpoCmp ref = thvm_lpo(lhs, rhs, s->cnf_lpo);
    if (r != ref && !g_lpo_past_deadline) {
      fprintf(stderr, "lpo_vampire %d thvm_lpo %d\n", (int)r, (int)ref);
      atp_dbg_print_term(stderr, lhs);
      fprintf(stderr, "\n");
      atp_dbg_print_term(stderr, rhs);
      fprintf(stderr, "\n");
      abort();
    }
#endif
    return (KboCmp)r;
  }
  if (s->cnf_kbo != NULL) { return thvm_kbo_nomemo(lhs, rhs, s->cnf_kbo); }
  return KBO_UN;
}

static u8 cnf_has_ordering(const CnfState *s) {
  return (s != NULL && (s->cnf_kbo != NULL || s->cnf_lpo != NULL
                        || s->cnf_rpo != NULL || s->cnf_wpo != NULL))
         ? 1u : 0u;
}

// The per-clause eligibility cache derives from the ordering +
// selection config; any config change invalidates it wholesale --
// along with the active-side literal index built from it (rebuilt
// lazily at the next cnf_step).
static void cnf_elig_invalidate(CnfState *s) {
  if (s->celig_valid != NULL && s->n > 0u) memset(s->celig_valid, 0, s->n);
  s->idx_res_valid = 0u;
}

fn void cnf_set_retain_dead(CnfState *s) {
  if (s == NULL || s->retain_dead) return;
  s->corpse = (FolClause **)calloc(s->cap, sizeof(FolClause *));
  if (s->corpse != NULL) s->retain_dead = 1u;
}

fn const FolClause *cnf_clause_at(const CnfState *s, u32 id) {
  if (s == NULL || id >= s->n) return NULL;
  if (s->clauses[id] != NULL) return s->clauses[id];
  return (s->corpse != NULL) ? s->corpse[id] : NULL;
}

fn const CnfFdRec *cnf_fdrec_at(const CnfState *s, u32 id) {
  if (s == NULL || s->fdrec == NULL || id >= s->fdrec_cap) return NULL;
  return s->fdrec[id];
}

// A new ordering voids every cached comparison of a stored clause.
static void cnf_order_invalidate(CnfState *s) {
  cnf_elig_invalidate(s);
  if (s->ceqo != NULL && s->n > 0u) memset(s->ceqo, 0, s->n);
}

fn void cnf_set_kbo(CnfState *s, const KboConfig *kbo) { if (s) { s->cnf_kbo = kbo; cnf_order_invalidate(s); } }
fn void cnf_set_lpo(CnfState *s, const LpoConfig *lpo) { if (s) { s->cnf_lpo = lpo; cnf_order_invalidate(s); } }
fn void cnf_set_rpo(CnfState *s, const RpoConfig *rpo) { if (s) { s->cnf_rpo = rpo; cnf_order_invalidate(s); } }
fn void cnf_set_wpo(CnfState *s, const WpoConfig *wpo) { if (s) { s->cnf_wpo = wpo; cnf_order_invalidate(s); } }
fn void cnf_set_select(CnfState *s, CnfSelection sel) { if (s) { s->cnf_select = sel; cnf_elig_invalidate(s); } }
fn void cnf_set_sup(CnfState *s, u8 on) { if (s) { s->sup_on = on; cnf_elig_invalidate(s); } }
fn void cnf_set_discount(CnfState *s, u8 on) { if (s) { s->discount = on; } }
fn void cnf_set_fsr(CnfState *s, u8 on) {
  if (s != NULL) {
    s->fsr = on;
  }
}
fn void cnf_set_bsr(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->bsr = mode == CNF_BSR_UNIT_ONLY ? mode : (u8)(mode != CNF_BSR_OFF);
  }
}
fn void cnf_set_urr(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->urr_mode = (mode <= 3u) ? mode : 0u;
    s->idx_res_valid = 0u;
  }
}
// Vampire's sine_to_age (SaturationAlgorithm::addInputClause): the input
// clauses added next take `age`, their SInE level; 0 restores the default.
fn void cnf_set_input_age(CnfState *s, u32 age) {
  if (s != NULL) {
    s->age_next = age;
  }
}
fn void cnf_set_der(CnfState *s, u8 on) {
  if (s != NULL) {
    s->der = on ? 1u : 0u;
  }
}
fn void cnf_set_cond(CnfState *s, u8 on) {
  if (s != NULL) {
    s->cond_on = on ? 1u : 0u;
  }
}
fn void cnf_set_bce(CnfState *s, u8 on) {
  if (s != NULL) {
    s->bce_on = on ? 1u : 0u;
  }
}
fn void cnf_set_no_br(CnfState *s, u8 on) {
  if (s != NULL) {
    s->no_br = on ? 1u : 0u;
  }
}
fn void cnf_set_rev_pol(CnfState *s, u8 on) {
  if (s != NULL) {
    s->rev_pol = on ? 1u : 0u;
    cnf_elig_invalidate(s);
  }
}
fn void cnf_set_age_depth(CnfState *s, u8 on) {
  if (s != NULL) {
    u8 want = (on || s->vq_on) ? 1u : 0u;
    if (want && !s->age_depth) {
      s->n_apq = 0u;
      s->lrs_order[1].valid = 0u;
      for (u32 i = 0; i < s->n; i++) {
        if (s->clauses[i] != NULL && !s->cpicked[i]) {
          cnf_apq_push(s, i);
        }
      }
    }
    s->age_depth = want;
  }
}
fn void cnf_set_nwc100(CnfState *s, u32 nwc100) {
  if (s != NULL) {
    s->nwc100 = nwc100;
  }
}
fn void cnf_set_nwc10(CnfState *s, u32 nwc10) {
  cnf_set_nwc100(s, 10u * nwc10);
}
fn void cnf_set_fd(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->fd_mode = (mode <= 2u) ? mode : 0u;
  }
}
// The order Vampire's unprocessed queue hands the input clauses over in.
fn void cnf_set_entry_order(CnfState *s, const u32 *ids, u32 n) {
  if (s == NULL) {
    return;
  }
  free(s->entry_order);
  s->entry_order = (n > 0u) ? (u32 *)malloc(sizeof(u32) * n) : NULL;
  s->n_entry_order = (s->entry_order != NULL) ? n : 0u;
  if (s->entry_order != NULL) {
    memcpy(s->entry_order, ids, sizeof(u32) * n);
  }
}
fn void cnf_set_bd(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->bd_mode = (mode <= 2u) ? mode : 0u;
  }
}
fn void cnf_set_fgj(CnfState *s, u8 on) {
  if (s != NULL) {
    s->fgj_on = on ? 1u : 0u;
  }
}
fn void cnf_set_thi(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->thi_mode = mode <= 4u ? mode : 0u;
  }
}
fn void cnf_set_ev(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->ev_mode = mode <= FOL_EV_OFF ? mode : 0u;
  }
}
fn void cnf_set_smt(CnfState *s, u8 on) {
  if (s != NULL) {
    s->smt_on = on;
  }
}
fn void cnf_set_awr(CnfState *s, u32 age, u32 wt) { if (s) { s->awr_age = age; s->awr_wt = wt; } }
fn void cnf_set_vq(CnfState *s, u8 on) {
  if (s) {
    s->vq_on = on ? 1u : 0u;
    s->vq_lit_requested = on == 1u;
    s->vq_lit = s->vq_lit_requested || s->s2pl_mode != 0u;
    s->vq_balance = 0;
    if (on) cnf_set_age_depth(s, 1u);   // the age queue is the derivation-depth heap
    cnf_elig_invalidate(s);
  }
}
fn void cnf_set_s2pl(CnfState *s, const u8 *levels, u32 n_labels, u8 bound, u8 mode) {
  if (s == NULL) {
    return;
  }
  u8 enabled = levels != NULL && n_labels != 0u && (mode == 1u || mode == 2u);
  s->s2pl_mode = enabled ? mode : 0u;
  s->s2pl_levels = enabled ? levels : NULL;
  s->s2pl_n_labels = enabled ? n_labels : 0u;
  s->s2pl_bound = enabled ? bound : 0u;
  s->s2pl_names = NULL;
  s->s2pl_n_names = 0u;
  s->vq_lit = s->vq_lit_requested || enabled;
  cnf_elig_invalidate(s);
}
fn void cnf_set_s2pl_names(CnfState *s, u32 first, const u8 *levels, u32 n_names) {
  if (s != NULL) {
    s->s2pl_name0 = first;
    s->s2pl_names = levels;
    s->s2pl_n_names = levels != NULL ? n_names : 0u;
    cnf_elig_invalidate(s);
  }
}
fn void cnf_set_lcm(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->lcm = (mode <= 2u) ? mode : 0u;
    cnf_elig_invalidate(s);
  }
}
fn void cnf_set_lrs(CnfState *s, u8 on) {
  if (s != NULL) {
    s->lrs_on = on;
    cnf_sq_lrs_reset(s);
    s->lrs_wcap = ~0u;
    s->lrs_age_cap = ~0u;
    s->lrs_age_weight_cap = ~0u;
  }
}

static u8 cnf_vq_age_turn(const CnfState *s, i32 *balance) {
  i32 a = (s->awr_age + s->awr_wt > 0u) ? (i32)s->awr_age : 1;
  i32 w = (s->awr_age + s->awr_wt > 0u) ? (i32)s->awr_wt : 1;
  u8 by_weight = (*balance > 0) || (*balance == 0 && a <= w) || a == 0;
  if (w == 0) {
    by_weight = 0u;
  }
  *balance += by_weight ? -a : w;
  return (u8)!by_weight;
}

typedef u8 (*CnfLrsLess)(const CnfState *s, u32 a, u32 b);

enum {
  CNF_LRS_WEIGHT_ENTRY = 1u,
  CNF_LRS_AGE_ENTRY = 2u,
  CNF_LRS_PICKED = 4u,
  CNF_LRS_EPOCH_STEP = 8u,
  CNF_LRS_SCRATCH_BYTES = 8u * 1024u * 1024u
};

typedef struct {
  u32 age;
  u32 age_weight;
  u32 weight;
  u32 picked;
} CnfLrsLimits;

static u8 cnf_lrs_joint_late(void) {
  if (!g_cnf_late && cnf_wall_fired()) {
    g_cnf_late = 1u;
  }
  return g_cnf_late;
}

static void cnf_lrs_sort(const CnfState *s, u32 *ids, u32 *tmp, u32 n, CnfLrsLess less) {
  if (n <= 32u) {
    for (u32 i = 1u; i < n; i++) {
      u32 id = ids[i], j = i;
      while (j > 0u && less(s, id, ids[j - 1u])) {
        ids[j] = ids[j - 1u];
        j--;
      }
      ids[j] = id;
    }
    return;
  }
  for (u32 w = 1u; w < n; w *= 2u) {
    for (u32 lo = 0u; lo < n; lo += 2u * w) {
      u32 mid = n - lo > w ? lo + w : n;
      u32 hi = n - mid > w ? mid + w : n;
      u32 a = lo, b = mid, k = lo;
      while (a < mid && b < hi) {
        tmp[k++] = less(s, ids[b], ids[a]) ? ids[b++] : ids[a++];
      }
      while (a < mid) {
        tmp[k++] = ids[a++];
      }
      while (b < hi) {
        tmp[k++] = ids[b++];
      }
    }
    memcpy(ids, tmp, (size_t)n * sizeof(u32));
  }
}

// Brings o up to its heap: the entries pushed since the last update go in
// by binary search, as Vampire's queues take each clause in order on
// arrival; when o lost track of the heap, the heap is sorted afresh.
// Returns 0 out of memory, 1 when it merged, 2 when it sorted afresh.
static u8 cnf_lrs_order_sync(const CnfState *s, CnfLrsOrder *o, const u32 *heap, u32 nheap,
                             CnfLrsLess less) {
  if (o->valid && o->n - o->head + o->npend + o->retired != nheap) {
    o->valid = 0u;
  }
  u32 need = o->valid ? o->n - o->head + o->npend : nheap;
  if (need > o->cap) {
    u32 cap = need + need / 2u + 64u;
    u32 *ids = (u32 *)realloc(o->ids, (size_t)cap * sizeof(u32));
    u32 *tmp = ids == NULL ? NULL : (u32 *)realloc(o->tmp, (size_t)cap * sizeof(u32));
    if (ids != NULL) {
      o->ids = ids;
    }
    if (tmp == NULL) {
      o->valid = 0u;
      return 0u;
    }
    o->tmp = tmp;
    o->cap = cap;
  }
  if (!o->valid) {
    if (nheap != 0u) {
      memcpy(o->ids, heap, (size_t)nheap * sizeof(u32));
      cnf_lrs_sort(s, o->ids, o->tmp, nheap, less);
    }
    o->head = 0u;
    o->n = nheap;
    o->npend = 0u;
    o->retired = 0u;
    o->valid = 1u;
    return 2u;
  }
  if (o->npend == 0u) {
    return 1u;
  }
  cnf_lrs_sort(s, o->pend, o->tmp, o->npend, less);
  u32 i = o->head, k = 0u;
  for (u32 p = 0u; p < o->npend; p++) {
    u32 id = o->pend[p];
    u32 lo = i, hi = o->n;
    while (lo < hi) {
      u32 mid = lo + (hi - lo) / 2u;
      if (less(s, id, o->ids[mid])) {
        hi = mid;
      } else {
        lo = mid + 1u;
      }
    }
    memcpy(o->tmp + k, o->ids + i, (size_t)(lo - i) * sizeof(u32));
    k += lo - i;
    o->tmp[k++] = id;
    i = lo;
  }
  memcpy(o->tmp + k, o->ids + i, (size_t)(o->n - i) * sizeof(u32));
  k += o->n - i;
  u32 *ids = o->ids;
  o->ids = o->tmp;
  o->tmp = ids;
  o->head = 0u;
  o->n = k;
  o->npend = 0u;
  return 1u;
}

// The low three bits are local to an update. Reuse the rest of the same
// word as its stamp, clearing the marks only when that stamp wraps.
static u8 cnf_lrs_marks_begin(CnfState *s) {
  if (s->lrs_marks_cap < s->n) {
    u32 cap = s->n + s->n / 2u + 64u;
    u16 *marks = (u16 *)realloc(s->lrs_marks, (size_t)cap * sizeof(u16));
    if (marks == NULL) {
      return 0u;
    }
    s->lrs_marks = marks;
    memset(marks + s->lrs_marks_cap, 0, (size_t)(cap - s->lrs_marks_cap) * sizeof(u16));
    s->lrs_marks_cap = cap;
  }
  s->lrs_epoch = (u16)(s->lrs_epoch + CNF_LRS_EPOCH_STEP);
  if (s->lrs_epoch == 0u) {
    memset(s->lrs_marks, 0, (size_t)s->lrs_marks_cap * sizeof(u16));
    s->lrs_epoch = CNF_LRS_EPOCH_STEP;
  }
  return 1u;
}

static u8 cnf_lrs_live(const CnfState *s, u32 id) {
  return s->clauses[id] != NULL && !s->cpicked[id] && !s->cstale[id];
}

// Marks each live clause of o once with `entry` and counts them; ~0u when
// o holds an id past the clause table or a clause without the `need` mark.
static u32 cnf_lrs_order_mark(CnfState *s, const CnfLrsOrder *o, u8 entry, u8 need) {
  u32 live = 0u;
  for (u32 i = o->head; i < o->n; i++) {
    if (((i - o->head) & 0x7Fu) == 0u && cnf_lrs_joint_late()) {
      return ~0u;
    }
    u32 id = o->ids[i];
    if (id >= s->n) {
      return ~0u;
    }
    u16 bits = s->lrs_marks[id] ^ s->lrs_epoch;
    if (bits >= CNF_LRS_EPOCH_STEP) {
      bits = 0u;
    }
    if (!cnf_lrs_live(s, id) || (bits & entry)) {
      continue;
    }
    if (need != 0u && !(bits & need)) {
      return ~0u;
    }
    s->lrs_marks[id] = s->lrs_epoch | bits | entry;
    live++;
  }
  return live;
}

typedef struct {
  const CnfLrsOrder *o;
  u32 i;
} CnfLrsWalk;

// AWPassiveClauseContainer::simulationHasNext (:302-337). A single mark
// handles both repeated entries and selections through the other queue.
fn u32 cnf_lrs_walk_head(const CnfState *s, CnfLrsWalk *w, u16 picked) {
  for (u32 k = 0u; w->i < w->o->n; k++, w->i++) {
    if ((k & 0x7Fu) == 0x7Fu && cnf_lrs_joint_late()) {
      break;
    }
    u32 id = w->o->ids[w->i];
    if (s->lrs_marks[id] != picked && cnf_lrs_live(s, id)) {
      return id;
    }
  }
  return ~0u;
}

// The buffered first unseen record needs a raw successor to set a limit.
// Both orders break ties by clause number, so duplicates are contiguous.
// A later entry picked through the other queue still counts here.
static u8 cnf_lrs_walk_more(const CnfState *s, const CnfLrsWalk *w) {
  u32 head = w->o->ids[w->i];
  for (u32 j = w->i + 1u; j < w->o->n; j++) {
    u32 id = w->o->ids[j];
    if (id != head && cnf_lrs_live(s, id)) {
      return 1u;
    }
    if ((j & 0x7Fu) == 0x7Fu && cnf_lrs_joint_late()) {
      break;
    }
  }
  return 0u;
}

static u8 cnf_lrs_unbranched(const CnfState *s) {
  return !s->avatar_on || (s->lrs_joint == 2u && !s->vav_on && s->n_guards == 0u);
}

static CnfLrsLimits cnf_lrs_walk_limits(const CnfState *s, CnfLrsWalk walk[2], u32 picks) {
  CnfLrsLimits limits = {~0u, ~0u, ~0u, 0u};
  u16 picked = s->lrs_epoch | CNF_LRS_PICKED;
  u32 age = cnf_lrs_walk_head(s, &walk[1], picked);
  u32 weight = cnf_lrs_walk_head(s, &walk[0], picked);
  if (age == ~0u || weight == ~0u) {
    return limits;
  }
  if (s->lrs_weight_only) {
    limits.age = 0u;
    limits.age_weight = 0u;
  } else if (cnf_lrs_walk_more(s, &walk[1])) {
    limits.age = s->cage[age];
    limits.age_weight = s->cpri[age];
  }
  if (cnf_lrs_walk_more(s, &walk[0])) {
    limits.weight = s->cpri[weight];
  }
  limits.picked = picks;
  return limits;
}

static CnfLrsLimits cnf_lrs_joint_limits(CnfState *s, u32 remaining_picks) {
  CnfLrsLimits limits = {~0u, ~0u, ~0u, 0u};
  u8 default_ratio = s->awr_age == 0u && s->awr_wt == 0u;
  if (!s->vq_on || !s->age_depth || s->s2a_coeff != 0u || s->sq != NULL ||
      s->slsq_cutoff != 0u || !cnf_lrs_unbranched(s) || s->n == 0u ||
      (!default_ratio && (s->awr_age == 0u || s->awr_wt == 0u ||
                          s->awr_age > INT32_MAX || s->awr_wt > INT32_MAX)) ||
      (u64)s->n + ((u64)s->n_pheap + s->n_apq) * sizeof(u32) > CNF_LRS_SCRATCH_BYTES ||
      remaining_picks >= s->n_pheap || remaining_picks >= s->n_apq ||
      cnf_lrs_joint_late()) {
    return limits;
  }
  u8 r0 = cnf_lrs_marks_begin(s) ?
             cnf_lrs_order_sync(s, &s->lrs_order[0], s->pheap, s->n_pheap, cnf_pq_less) : 0u;
  u8 r1 = r0 ? cnf_lrs_order_sync(s, &s->lrs_order[1], s->apq, s->n_apq, cnf_apq_less) : 0u;
  if (r1 == 0u) {
    s->lrs_orders_agree = 0u;
    return limits;
  }
  // Both heaps take every passive clause, so their orders hold the same live
  // clauses once a count has found them so; only an order sorted afresh
  // from its heap needs the count again. Vampire walks its queues from the
  // front without one (AWPassiveClauseContainer::simulationInit, :280-292).
  if (r0 == 2u || r1 == 2u || !s->lrs_orders_agree) {
    s->lrs_orders_agree = 0u;
    u32 n_age = cnf_lrs_order_mark(s, &s->lrs_order[1], CNF_LRS_AGE_ENTRY, 0u);
    u32 n_weight = n_age == ~0u ? ~0u
                                : cnf_lrs_order_mark(s, &s->lrs_order[0], CNF_LRS_WEIGHT_ENTRY,
                                                     CNF_LRS_AGE_ENTRY);
    if (n_weight == ~0u || n_weight != n_age) {
      return limits;
    }
    s->lrs_orders_agree = 1u;
    if (remaining_picks >= n_weight) {
      return limits;
    }
  }

  // Both orders hold the same live set. Advance a cursor only when its
  // turn arrives, then bring both to the cutoff for the limit checks.
  CnfLrsWalk walk[2] = {{&s->lrs_order[0], s->lrs_order[0].head},
                        {&s->lrs_order[1], s->lrs_order[1].head}};
  u16 picked = s->lrs_epoch | CNF_LRS_PICKED;
  i32 balance = s->vq_balance;
  for (u32 n = 0u; n < remaining_picks; n++) {
    if ((n & 0x7Fu) == 0x7Fu && cnf_lrs_joint_late()) {
      return limits;
    }
    CnfLrsWalk *chosen = &walk[cnf_vq_age_turn(s, &balance)];
    u32 id = cnf_lrs_walk_head(s, chosen, picked);
    if (id == ~0u) {
      return limits;
    }
    s->lrs_marks[id] = picked;
    chosen->i++;
  }
  return cnf_lrs_walk_limits(s, walk, remaining_picks);
}

static u8 cnf_lrs_mark_loss(CnfState *s, u32 id);

// The passive heaps keep retired entries until they reach the top.
// The forecast can forget them now. Picked and stale clauses can wake
// up again, so only a permanently empty slot leaves the sorted copy.
static void cnf_lrs_order_prune(const CnfState *s, CnfLrsOrder *o) {
  if (!o->valid) {
    return;
  }
  u32 end = o->head;
  for (u32 i = end; i < o->n; i++) {
    if ((i & 127u) == 127u && cnf_lrs_joint_late()) {
      o->valid = 0u;
      return;
    }
    u32 id = o->ids[i];
    if (s->clauses[id] != NULL) {
      o->ids[end++] = id;
    }
  }
  o->retired += o->n - end;
  o->n = end;
}

static void cnf_lrs_retire_passive(CnfState *s) {
  for (u32 k = 0u; k < s->n_pheap; k++) {
    if (g_cnf_late || ((k & 0x7Fu) == 0u && cnf_wall_fired())) {
      s->status = ATP_ABORTED;
      break;
    }
    u32 id = s->pheap[k];
    if (id >= s->n || s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id] ||
        s->cguard[id] != 0u || !cnf_is_active(s, id)) {
      continue;
    }
    if (cnf_lrs_mark_loss(s, id)) {
      cnf_retire(s, id);
      s->lrs_retroactive_dropped += s->clauses[id] == NULL;
    }
  }
  cnf_flush_deferred(s);
  if (s->lrs_joint && s->status == ATP_RUNNING) {
    cnf_lrs_order_prune(s, &s->lrs_order[0]);
    cnf_lrs_order_prune(s, &s->lrs_order[1]);
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
    }
  }
}

// Limited-resource watermark: keep roughly the `remaining_picks`
// lightest passive clauses reachable; anything heavier is discarded
// lazily at pop (cnf_pop_passive), with optional retirement on tightening.
// One O(passive) histogram walk over
// the pick-best heap array; goal-cone clauses (cgoal) are exempt at
// the discard site, so the conjecture cone never starves.  remaining_
// picks == ~0u (or every live clause fitting) clears the cap.
fn void cnf_lrs_tick(CnfState *s, u32 remaining_picks) {
  if (s == NULL || !s->lrs_on) return;
  if (s->lrs_joint == 2u && s->sq != NULL) {
    s->lrs_age_cap = s->lrs_age_weight_cap = s->lrs_wcap = ~0u;
    cnf_sq_lrs_tick(s, remaining_picks);
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
    }
    return;
  }
  if (s->lrs_joint) {
    CnfLrsLimits limits = cnf_lrs_joint_limits(s, remaining_picks);
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
      return;
    }
    u8 tightened = limits.age < s->lrs_age_cap ||
                   (limits.age == s->lrs_age_cap && limits.age_weight < s->lrs_age_weight_cap) ||
                   limits.weight < s->lrs_wcap;
    s->lrs_age_cap = limits.age;
    s->lrs_age_weight_cap = limits.age_weight;
    s->lrs_wcap = limits.weight;
    if (getenv("THVM_TPTP_TRACE") != NULL && limits.picked > 0u) {
      fprintf(stderr, "tptp clausal LRS joint: reach=%u picks=%u age=%u:%u weight=%u\n",
              remaining_picks, limits.picked, limits.age, limits.age_weight, limits.weight);
    }
    if (s->lrs_retroactive && tightened && limits.age != ~0u && limits.weight != ~0u) {
      cnf_lrs_retire_passive(s);
    }
    return;
  }
  if (remaining_picks == ~0u) { s->lrs_wcap = ~0u; return; }
  enum { CNF_LRS_HIST = 1024 };
  u32 hist[CNF_LRS_HIST];
  memset(hist, 0, sizeof hist);
  u32 live = 0u;
  for (u32 k = 0; k < s->n_pheap; k++) {
    u32 id = s->pheap[k];
    if (id >= s->n || s->clauses[id] == NULL || s->cpicked[id]) continue;
    u32 w = s->cweight[id];
    if (w >= CNF_LRS_HIST) w = CNF_LRS_HIST - 1u;
    hist[w]++;
    live++;
  }
  if (live <= remaining_picks) { s->lrs_wcap = ~0u; return; }
  u32 cum = 0u;
  for (u32 w = 0; w < CNF_LRS_HIST; w++) {
    cum += hist[w];
    if (cum >= remaining_picks) {
      u32 previous = s->lrs_wcap;
      s->lrs_wcap = w;
      if (s->lrs_retroactive && w < previous) {
        cnf_lrs_retire_passive(s);
      }
      return;
    }
  }
  s->lrs_wcap = ~0u;
}

static u8 cnf_lrs_outside_limits(const CnfState *s, u32 age, u32 weight) {
  if (s->lrs_wcap == ~0u || weight <= s->lrs_wcap) {
    return 0u;
  }
  if (!s->lrs_joint) {
    return 1u;
  }
  return s->lrs_age_cap != ~0u &&
         (age > s->lrs_age_cap || (age == s->lrs_age_cap && weight > s->lrs_age_weight_cap));
}

static u8 cnf_lrs_mark_loss(CnfState *s, u32 id) {
  if (!s->lrs_on || (cnf_goal(s, id) && s->vgen == NULL) ||
      !cnf_lrs_outside_limits(s, s->cage[id], s->lrs_joint ? s->cpri[id] : s->cweight[id])) {
    return 0u;
  }
  s->cpicked[id] = 1u;
  s->lrs_dropped++;
  return 1u;
}

// Under the explicit deletion policy, only a tightening event may
// retire old passive clauses. A normal pop always honors the queue.
static u8 cnf_lrs_discard(CnfState *s, u32 id) {
  return s->lrs_joint != 2u && cnf_lrs_mark_loss(s, id);
}

// Vampire's passive container has a limit (limitsActive,
// Saturation/AWPassiveClauseContainers.hpp:241).
static u8 cnf_lrs_limited(const CnfState *s) {
  return cnf_sq_lrs_active(s) || (s->lrs_age_cap != ~0u && s->lrs_age_weight_cap != ~0u) ||
         s->lrs_wcap != ~0u;
}

// Vampire's limits act on clauses before they are stored: LRS under the
// Vampire order with its limit simulation (lrs_joint 2) and admission.
static u8 cnf_lrs_vampire(const CnfState *s) {
  return s->vgen != NULL && s->lrs_on && s->lrs_joint == 2u && s->lrs_admission &&
         cnf_lrs_unbranched(s) && s->slsq_cutoff == 0u &&
         (s->sq == NULL ? s->lrs_wcap != ~0u : cnf_sq_lrs_active(s));
}

// AWPassiveClauseContainer::exceedsWeightLimit (:487-501) for literal
// weight vw.
static u8 cnf_lrs_over_weight(const CnfState *s, u32 cap, u32 vw, u8 goal) {
  return cap != ~0u && cnf_vq_wcs(s, vw, goal) > cap;
}

// --- term-arena junk reclamation ------------------------------------
// Candidate inference generation allocates renamed copies, failed
// unifier applications and rewrite intermediates on the bump arena
// even when the inference fails or the redundancy filters drop the
// result.  Whenever an operation is known to have retained NO new
// term (nothing stored in the clause set), everything allocated
// after its entry mark is unreachable -- roll the bump pointer back.
// Guarded against an interleaved GC pass, which compacts the arena
// and re-anchors HEAP_NEXT below the mark.  The KBO per-term memo
// keys off cell locs, so bump its epoch: a reused loc must not serve
// a stale weight/hash entry.
//
// The rollback branch's epoch bump is gated on `kbo_snap` (a
// cnf_kbo_call_count() reading taken alongside `mark`): a memo entry
// can only reference a cell in [mark, HEAP_NEXT) if some thvm_kbo()
// call built it during THIS window, so when the counter hasn't moved
// there is nothing in the memo for the rolled-back range and the
// epoch bump is pure overhead.  Demodulation tries a candidate rule's
// renamed lhs/rhs against a target and rolls back on every miss
// (cnf_forward_demod/cnf_backward_demod) -- most rule/target pairs
// never reach a successful thvm_match, so cnf_compare (the only
// thvm_kbo call site) never fires and the surrounding window's
// scratch never touches the memo at all.
//
// The GC branch stays unconditional: a compacting collector can
// relocate or reuse cells for memo entries built in an EARLIER
// window, not just this one, so "no thvm_kbo call in this window"
// says nothing about whether the collection itself invalidated
// something live.
// Where the terms of the rule stored last end. A rule can enter its index
// while a conclusion is open that is dropped later (cnf_otter_sync): the
// roll back leaves the rule's terms.
static u64 g_cnf_keep, g_cnf_keep_gc;

static void cnf_keep_heap(void) {
  g_cnf_keep    = HEAP_NEXT;
  g_cnf_keep_gc = gc_count();
}

#ifdef FOL_HEAP_SELFCHECK
static const CnfState *g_cnf_self;

// No stored rule and no stored clause may have terms from mark on.
static void cnf_heap_selfcheck(u64 mark) {
  const CnfState *s = g_cnf_self;
  if (s == NULL) {
    return;
  }
  for (u32 k = s->n_ueq > 64u ? s->n_ueq - 64u : 0u; k < s->n_ueq; k++) {
    Term t[2] = { s->ueq_lhs[k], s->ueq_rhs[k] };
    for (u32 i = 0u; i < 2u; i++) {
      if (term_tag(t[i]) == TAG_CTR && term_val(t[i]) >= mark) {
        fprintf(stderr, "HEAP SELFCHECK rule %u of clause %u step %u n %u\n", k, s->ueq[k], s->step, s->n);
        abort();
      }
    }
  }
  for (u32 k = s->n > 64u ? s->n - 64u : 0u; k < s->n; k++) {
    const FolClause *c = s->clauses[k];
    for (u32 i = 0u; c != NULL && i < c->n_lits; i++) {
      if (term_tag(c->lits[i].atom) == TAG_CTR && term_val(c->lits[i].atom) >= mark) {
        fprintf(stderr, "HEAP SELFCHECK clause %u step %u n %u\n", k, s->step, s->n);
        abort();
      }
    }
  }
}
#endif

static void cnf_reclaim(u64 mark, u64 gc_snap, u64 kbo_snap) {
  if (g_cnf_keep > mark && g_cnf_keep <= HEAP_NEXT && g_cnf_keep_gc == gc_snap) {
    mark = g_cnf_keep;
  }
  if (gc_count() != gc_snap) {
    // A GC compacted the arena since `mark` was taken -- HEAP_NEXT is
    // already re-anchored by the collector, so there's nothing to roll
    // back, but cell locs may have been relocated/reused exactly like
    // the manual-rollback case below.  The FOL clausal pre-pass runs
    // the KBO per-term memo in persistent mode (fof_clausal_prepass_once
    // sets thvm_kbo_set_persist(1)) so a reused loc must not silently
    // serve a stale weight/hash entry from before the collection.
    thvm_kbo_invalidate();
    thvm_lpo_invalidate();
    return;
  }
  if (HEAP_NEXT > mark) {
#ifdef FOL_HEAP_SELFCHECK
    cnf_heap_selfcheck(mark);
#endif
    HEAP_NEXT = mark;
    if (cnf_kbo_call_count() != kbo_snap) {
      thvm_kbo_invalidate();
      thvm_lpo_invalidate();
    }
  }
}

// Reclaim after a consider: only when the candidate was NOT stored
// (s->n unchanged) and the loop is still running.
static void cnf_reclaim_consider(CnfState *s, u32 n_before,
                                 u64 mark, u64 gc_snap, u64 kbo_snap) {
  if (s->n == n_before && s->status == ATP_RUNNING)
    cnf_reclaim(mark, gc_snap, kbo_snap);
}

// Pick a selected literal of `c` under the state's selection
// policy.  Returns the literal index or ~0u when the policy says
// "fall back to maximal literals".
static inline u8 cnf_sel_sign(const CnfState *s, FolLit lit) {
  if (!s->rev_pol || fol_atom_is_eq(lit.atom)) return lit.sign;
  return (u8)(1u - lit.sign);
}

// Vampire's literal comparators (Kernel/LiteralComparators.hpp), each
// returning <0, 0, >0 as Vampire's LESS, EQUAL, GREATER.  Vampire numbers
// predicates and functions apart, both in order of first occurrence; the
// label order of the reader is the same order within each kind.
static int cnf_vsel_ucmp(u32 x, u32 y) {
  return (x > y) - (x < y);
}

static u32 cnf_vsel_var_occs(Term t, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return 1u;
  }
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  u32 n = 0u;
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    n += cnf_vsel_var_occs(term_ctr_at(t, i), depth + 1u);
  }
  return n;
}

static void cnf_vsel_vars(Term t, u32 *vars, u32 *nv, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    for (u32 i = 0; i < *nv; i++) {
      if (vars[i] == term_ext(t)) {
        return;
      }
    }
    if (*nv < FOL_MAX_VAR) {
      vars[(*nv)++] = term_ext(t);
    }
    return;
  }
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    cnf_vsel_vars(term_ctr_at(t, i), vars, nv, depth + 1u);
  }
}

static u32 cnf_vsel_distinct_vars(Term atom) {
  u32 vars[FOL_MAX_VAR];
  u32 nv = 0u;
  cnf_vsel_vars(atom, vars, &nv, 0u);
  return nv;
}

static u32 cnf_vsel_top_vars(Term atom) {
  u32 n = 0u;
  for (u32 i = 0; i < term_ctr_n(atom); i++) {
    n += (term_tag(term_ctr_at(atom, i)) == TAG_FVR);
  }
  return n;
}

// LexComparator: the header (2 * predicate + 1 if positive), then the
// subterms in preorder: functors by number, a term above a variable,
// variables by number.
static int cnf_vsel_lex_term(Term a, Term b, u32 depth) {
  u8 ac = term_tag(a) == TAG_CTR;
  u8 bc = term_tag(b) == TAG_CTR;
  if (ac && bc) {
    int c = cnf_vsel_ucmp(term_ext(a), term_ext(b));
    for (u32 i = 0; c == 0 && depth < CNF_TERM_MAX_DEPTH && i < term_ctr_n(a); i++) {
      c = cnf_vsel_lex_term(term_ctr_at(a, i), term_ctr_at(b, i), depth + 1u);
    }
    return c;
  }
  if (ac != bc) {
    return ac ? 1 : -1;
  }
  return cnf_vsel_ucmp(term_ext(a), term_ext(b));
}

// TermSharing::argNormGt places a variable after a term and orders two
// variables by ID. For two compound sides there is no shared Vampire ID.
static u32 cnf_vsel_eq_flip(Term atom) {
  Term a = term_ctr_at(atom, 0), b = term_ctr_at(atom, 1);
  return term_tag(a) == TAG_FVR && (term_tag(b) != TAG_FVR || term_ext(a) > term_ext(b));
}

static int cnf_vsel_lex(FolLit x, FolLit y, u8 normalize_eq) {
  int c = cnf_vsel_ucmp(2u * term_ext(x.atom) + (x.sign == 0u),
                        2u * term_ext(y.atom) + (y.sign == 0u));
  u32 xf = normalize_eq ? cnf_vsel_eq_flip(x.atom) : 0u;
  u32 yf = normalize_eq ? cnf_vsel_eq_flip(y.atom) : 0u;
  for (u32 i = 0; c == 0 && i < term_ctr_n(x.atom); i++) {
    c = cnf_vsel_lex_term(term_ctr_at(x.atom, i ^ xf), term_ctr_at(y.atom, i ^ yf), 1u);
  }
  return c;
}

static u8 cnf_vsel_complete(const CnfState *s) {
  return s->cnf_select == CNF_SELECT_VAMP_2 || s->cnf_select == CNF_SELECT_VAMP_3 ||
         s->cnf_select == CNF_SELECT_VAMP_4 || s->cnf_select == CNF_SELECT_VAMP_10_BEST;
}

// Erasure wraps naked variables in positive equations. Count them as
// in the typed literal, leaving ordering and passive weights unchanged.
static u32 cnf_vsel_size_1010(const CnfState *s, FolLit lit) {
  u32 size = cnf_term_symcount(lit.atom);
  if (!s->sel_untag || !s->n_sel_tags || lit.sign || !fol_atom_is_eq(lit.atom)) {
    return size;
  }
  for (u32 i = 0u; i < 2u; i++) {
    Term side = term_ctr_at(lit.atom, i);
    if (term_tag(side) != TAG_CTR || term_ctr_n(side) != 1u ||
        term_tag(term_ctr_at(side, 0u)) != TAG_FVR) {
      continue;
    }
    for (u32 j = 0u; j < s->n_sel_tags; j++) {
      if (s->sel_tags[j] == term_ext(side)) {
        size--;
        break;
      }
    }
  }
  return size;
}

static int cnf_vsel_cmp_as(const CnfState *s, CnfSelection sel, FolLit x, FolLit y) {
  u8 xeq = fol_atom_is_eq(x.atom);
  u8 yeq = fol_atom_is_eq(y.atom);
  int c = 0;
  switch (sel) {
    case CNF_SELECT_VAMP_1002: {
      c = cnf_vsel_ucmp(cnf_term_symcount(x.atom), cnf_term_symcount(y.atom));
      break;
    }
    case CNF_SELECT_VAMP_1003:
    case CNF_SELECT_VAMP_1004: {
      u8 xpe = xeq && x.sign == 0u;
      u8 ype = yeq && y.sign == 0u;
      c = (xpe != ype) ? (xpe ? -1 : 1) : 0;
      if (c == 0) {
        c = cnf_vsel_ucmp(cnf_vsel_top_vars(y.atom), cnf_vsel_top_vars(x.atom));
      }
      if (c == 0 && sel == CNF_SELECT_VAMP_1003) {
        c = cnf_vsel_ucmp(cnf_vsel_distinct_vars(y.atom), cnf_vsel_distinct_vars(x.atom));
      }
      if (c == 0 && sel == CNF_SELECT_VAMP_1004) {
        c = cnf_vsel_ucmp(cnf_vsel_var_occs(y.atom, 0u), cnf_vsel_var_occs(x.atom, 0u));
        if (c == 0) {
          c = cnf_vsel_ucmp(cnf_term_symcount(x.atom), cnf_term_symcount(y.atom));
        }
      }
      break;
    }
    case CNF_SELECT_VAMP_1010: {
      u8 xne = xeq && x.sign != 0u;
      u8 yne = yeq && y.sign != 0u;
      c = (xne != yne) ? (xne ? 1 : -1) : 0;
      if (c == 0) {
        c = cnf_vsel_ucmp(cnf_vsel_size_1010(s, x), cnf_vsel_size_1010(s, y));
      }
      if (c == 0) {
        u8 xn = cnf_sel_sign(s, x), yn = cnf_sel_sign(s, y);
        c = (xn != yn) ? (xn ? 1 : -1) : 0;
      }
      break;
    }
    default: {
      break;
    }
  }
  return c != 0 ? c : cnf_vsel_lex(x, y, xeq && yeq && cnf_vsel_complete(s));
}

static u8 cnf_lit_maximal(const CnfState *s, const FolClause *c, u32 i);

static u32 cnf_vsel_negative(const CnfState *s, const FolClause *c);

static CnfSelection cnf_vsel_quality(const CnfState *s) {
  switch (s->cnf_select) {
    case CNF_SELECT_VAMP_2: { return CNF_SELECT_VAMP_1002; }
    case CNF_SELECT_VAMP_3: { return CNF_SELECT_VAMP_1003; }
    case CNF_SELECT_VAMP_4: { return CNF_SELECT_VAMP_1004; }
    default: { return CNF_SELECT_VAMP_1010; }
  }
}

// Kernel/BestLiteralSelector.hpp. Complete selection takes the best
// negative unless every maximal literal outranks it.
static u32 cnf_vsel_best(const CnfState *s, const FolClause *c, u64 max_mask,
                         CnfSelection quality, u8 complete) {
  if (c->n_lits <= 1u) {
    return ~0u;
  }
  u32 best = ~0u, worst_max = ~0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit lit = c->lits[i];
    if ((!complete || cnf_sel_sign(s, lit)) &&
        (best == ~0u || cnf_vsel_cmp_as(s, quality, c->lits[best], lit) < 0)) {
      best = i;
    }
    if (complete && (i < 64u ? ((max_mask >> i) & 1u) :
                     !cnf_vsel_complete(s) || cnf_lit_maximal(s, c, i)) &&
        (worst_max == ~0u || cnf_vsel_cmp_as(s, quality, c->lits[worst_max], lit) > 0)) {
      worst_max = i;
    }
  }
  if (complete && best != ~0u && worst_max != ~0u &&
      cnf_vsel_cmp_as(s, quality, c->lits[worst_max], c->lits[best]) > 0) {
    return ~0u;
  }
  return best;
}

// ELiteralSelector's literal measures (Kernel/ELiteralSelector.cpp:39-56):
// lit_standard_diff is the weight difference of an equality's sides, else
// the weight less the predicate; lit_sel_diff_weight is 100 times it plus
// the weight.
static u32 cnf_esel_diff_weight(Term atom) {
  u32 w = cnf_term_symcount(atom);
  u32 d = w - 1u;
  if (fol_atom_is_eq(atom)) {
    u32 w0 = cnf_term_symcount(term_ctr_at(atom, 0u));
    u32 w1 = cnf_term_symcount(term_ctr_at(atom, 1u));
    d = (w0 > w1) ? w0 - w1 : w1 - w0;
  }
  return 100u * d + w;
}

static u8 cnf_term_ground(Term t, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return 0u;
  }
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return 1u;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!cnf_term_ground(term_ctr_at(t, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

// The selected literal when several are selected: cnf_elig_ensure keeps
// the set in cmaxlits.
#define CNF_SEL_SET 0xFFFFFFFEu

// ELiteralSelector::doSelection (Kernel/ELiteralSelector.cpp:58-160):
// scans the literals last to first and keeps the first best, so ties go
// to the later literal.  ~0u: no negative literal qualifies, the maximal
// literals are selected.
static u32 cnf_esel(const CnfState *s, const FolClause *c) {
  u32 best = ~0u, best_v = 0u;
  u8  best_g = 0u;
  u32 n_neg = 0u;
  for (u32 i = c->n_lits; i-- > 0u;) {
    FolLit l = c->lits[i];
    if (cnf_sel_sign(s, l) != 1u) {
      continue;
    }
    n_neg++;
    switch (s->cnf_select) {
      case CNF_SELECT_E_30: {
        best = i;
        break;
      }
      case CNF_SELECT_E_31: {
        if (best == ~0u && fol_atom_is_eq(l.atom) &&
            term_tag(term_ctr_at(l.atom, 0u)) == TAG_FVR &&
            term_tag(term_ctr_at(l.atom, 1u)) == TAG_FVR) {
          best = i;
        }
        break;
      }
      case CNF_SELECT_E_32: {
        u32 w = cnf_term_symcount(l.atom);
        if (best == ~0u || w < best_v) {
          best = i;
          best_v = w;
        }
        break;
      }
      case CNF_SELECT_E_33:
      case CNF_SELECT_E_34: {
        if (s->cnf_select == CNF_SELECT_E_34 && !cnf_term_ground(l.atom, 0u)) {
          break;
        }
        u32 v = cnf_esel_diff_weight(l.atom);
        if (best == ~0u || v > best_v) {
          best = i;
          best_v = v;
        }
        break;
      }
      case CNF_SELECT_E_35: {
        u8 g = cnf_term_ground(l.atom, 0u);
        if (best_g && !g) {
          break;
        }
        u32 v = cnf_esel_diff_weight(l.atom);
        if (best == ~0u || (!best_g && g) || v > best_v) {
          best = i;
          best_v = v;
          best_g = g;
        }
        break;
      }
      default: {
        break;
      }
    }
  }
  return (s->cnf_select == CNF_SELECT_E_30 && n_neg > 1u) ? CNF_SEL_SET : best;
}

static u32 cnf_select_lit(const CnfState *s, const FolClause *c, u64 max_mask) {
  if (s == NULL || c == NULL || s->cnf_select == CNF_SELECT_NONE) return ~0u;
  switch (s->cnf_select) {
    case CNF_SELECT_NEGATIVE:
    case CNF_SELECT_POSITIVE: {
      u8 want_sign = (s->cnf_select == CNF_SELECT_NEGATIVE) ? 1u : 0u;
      for (u32 i = 0; i < c->n_lits; i++) {
        if (cnf_sel_sign(s, c->lits[i]) == want_sign) return i;
      }
      return ~0u;
    }
    case CNF_SELECT_NEG_LARGEST: {
      u32 best = ~0u, best_w = 0u;
      for (u32 i = 0; i < c->n_lits; i++) {
        if (cnf_sel_sign(s, c->lits[i]) != 1u) continue;
        u32 w = cnf_term_symcount(c->lits[i].atom);
        if (best == ~0u || w > best_w) { best = i; best_w = w; }
      }
      return best;
    }
    case CNF_SELECT_NEG_EQ_LARGEST:
    case CNF_SELECT_MAXIMAL_NEG:
    case CNF_SELECT_ALL_NEG_LARGEST: {
      if (s->cnf_select == CNF_SELECT_ALL_NEG_LARGEST) {
        for (u32 i = 0; i < c->n_lits; i++) {
          if (cnf_sel_sign(s, c->lits[i]) == 0u) return ~0u;
        }
      }
      u32 best = ~0u, best_w = 0u;
      u8 best_eq = 0u;
      for (u32 i = 0; i < c->n_lits; i++) {
        if (cnf_sel_sign(s, c->lits[i]) != 1u) continue;
        if (s->cnf_select == CNF_SELECT_MAXIMAL_NEG &&
            i < 64u && ((max_mask >> i) & 1ull) == 0ull) {
          continue;
        }
        u8 is_eq = fol_atom_is_eq(c->lits[i].atom);
        u32 w = cnf_term_symcount(c->lits[i].atom);
        if (best == ~0u || is_eq > best_eq || (is_eq == best_eq && w > best_w)) {
          best = i;
          best_eq = is_eq;
          best_w = w;
        }
      }
      return best;
    }
    case CNF_SELECT_LARGEST: {
      if (c->n_lits <= 1u) return ~0u;
      // Vampire 1002 (MaximalSize then Lexicographical): pick the single
      // largest literal of any sign; on ties keep the first (positive before
      // negative), allowing backward chaining on Horn heads like p17(X,Y).
      u32 best = ~0u, best_w = 0u;
      u8 best_pos = 0u;
      for (u32 i = 0; i < c->n_lits; i++) {
        u32 w = cnf_term_symcount(c->lits[i].atom);
        u8 pos = (u8)(cnf_sel_sign(s, c->lits[i]) == 0u);
        if (best == ~0u || w > best_w || (w == best_w && pos > best_pos)) {
          best = i;
          best_w = w;
          best_pos = pos;
        }
      }
      return best;
    }
    case CNF_SELECT_NEG_EQ_LARGEST_ANY:
    case CNF_SELECT_VAMP_10: {
      if (c->n_lits <= 1u) {
        return ~0u;
      }
      // Vampire 1010 (incomplete) / 10 (complete): best over ALL literals by
      // (neg eq, size, neg).  In complete mode (VAMP_10), a positive winner
      // falls back to ~0u so all maximal literals participate instead of
      // forcing a smaller negative guard.
      u32 best = ~0u, best_w = 0u;
      u8 best_eq = 0u, best_neg = 0u;
      for (u32 i = 0; i < c->n_lits; i++) {
        u8 neg = cnf_sel_sign(s, c->lits[i]);
        u8 is_eq = (u8)(neg && fol_atom_is_eq(c->lits[i].atom));
        u32 w = cnf_term_symcount(c->lits[i].atom);
        if (best == ~0u || is_eq > best_eq ||
            (is_eq == best_eq && (w > best_w ||
                                  (w == best_w && neg > best_neg)))) {
          best = i;
          best_eq = is_eq;
          best_w = w;
          best_neg = neg;
        }
      }
      if (s->cnf_select == CNF_SELECT_VAMP_10 && !best_neg) {
        return ~0u;
      }
      return best;
    }
    case CNF_SELECT_SPASS_21:
    case CNF_SELECT_SPASS_22: {
      if (c->n_lits <= 1u) {
        return ~0u;
      }
      if (s->cnf_select == CNF_SELECT_SPASS_21 && __builtin_popcountll(max_mask) < 2) {
        return ~0u;
      }
      u32 best = ~0u, best_w = 0u;
      for (u32 i = c->n_lits; i-- > 0u;) {
        if (cnf_sel_sign(s, c->lits[i]) != 1u) {
          continue;
        }
        u32 w = cnf_term_symcount(c->lits[i].atom);
        if (best == ~0u || w > best_w) {
          best = i;
          best_w = w;
        }
      }
      return best;
    }
    case CNF_SELECT_VAMP_2:
    case CNF_SELECT_VAMP_3:
    case CNF_SELECT_VAMP_4:
    case CNF_SELECT_VAMP_10_BEST: {
      return cnf_vsel_best(s, c, max_mask, cnf_vsel_quality(s), 1u);
    }
    case CNF_SELECT_VAMP_1: {
      return (c->n_lits <= 1u) ? ~0u : cnf_vsel_negative(s, c);
    }
    case CNF_SELECT_VAMP_1002:
    case CNF_SELECT_VAMP_1003:
    case CNF_SELECT_VAMP_1004:
    case CNF_SELECT_VAMP_1010: {
      return cnf_vsel_best(s, c, max_mask, s->cnf_select, 0u);
    }
    case CNF_SELECT_E_30:
    case CNF_SELECT_E_31:
    case CNF_SELECT_E_32:
    case CNF_SELECT_E_33:
    case CNF_SELECT_E_34:
    case CNF_SELECT_E_35: {
      return (c->n_lits <= 1u) ? ~0u : cnf_esel(s, c);
    }
    default:
      return ~0u;
  }
}

// Multiset extension of the term ordering over at most four terms:
// cancel equal pairs, then M > N iff something of M is left and every
// left element of N lies below some left element of M.
static KboCmp cnf_mset_cmp(const CnfState *s, const Term *m, u32 nm,
                           const Term *n, u32 nn) {
  u8 um[4] = {0}, un[4] = {0};
  for (u32 i = 0; i < nm; i++) {
    for (u32 j = 0; j < nn; j++) {
      if (!un[j] && kbo_eq(m[i], n[j])) { um[i] = un[j] = 1u; break; }
    }
  }
  KboCmp c[4][4];
  u8 m_left = 0u, n_left = 0u;
  for (u32 i = 0; i < nm; i++) {
    if (um[i]) continue;
    m_left = 1u;
    for (u32 j = 0; j < nn; j++) {
      if (!un[j]) c[i][j] = cnf_compare(s, m[i], n[j]);
    }
  }
  for (u32 j = 0; j < nn; j++) {
    if (!un[j]) n_left = 1u;
  }
  if (!m_left && !n_left) return KBO_EQ;
  u8 gt = m_left, lt = n_left;
  for (u32 j = 0; j < nn && gt; j++) {
    if (un[j]) continue;
    u8 dom = 0u;
    for (u32 i = 0; i < nm && !dom; i++) {
      if (!um[i] && c[i][j] == KBO_GT) dom = 1u;
    }
    if (!dom) gt = 0u;
  }
  for (u32 i = 0; i < nm && lt; i++) {
    if (um[i]) continue;
    u8 dom = 0u;
    for (u32 j = 0; j < nn && !dom; j++) {
      if (!un[j] && c[i][j] == KBO_LT) dom = 1u;
    }
    if (!dom) lt = 0u;
  }
  if (gt) return KBO_GT;
  if (lt) return KBO_LT;
  return KBO_UN;
}

// The superposition calculus's literal ordering (sup_on): an equality
// literal is below every predicate literal (Vampire's predicate
// levels) except an arithmetic comparison, which is below both
// (fol_arith_pred); predicate literals compare by their atoms, the
// negative one greater on equal atoms; equality literals by the
// multiset extension over their sides, a negative literal counting each
// side twice.
static u8 cnf_lit_level(Term atom) {
  return fol_atom_is_eq(atom) ? 1u : (fol_arith_on() && fol_arith_pred(atom)) ? 0u : 2u;
}

static KboCmp cnf_lit_cmp(const CnfState *s, const FolLit *a, const FolLit *b) {
  u8 la = cnf_lit_level(a->atom), lb = cnf_lit_level(b->atom);
  if (la != lb) return la < lb ? KBO_LT : KBO_GT;
  u8 ea = (la == 1u);
  if (!ea) {
    KboCmp c = cnf_compare(s, a->atom, b->atom);
    if (c == KBO_EQ && a->sign != b->sign) return a->sign ? KBO_GT : KBO_LT;
    return c;
  }
  Term ma[4], mb[4];
  u32 na = 0u, nb = 0u;
  for (u32 r = 0; r < (a->sign ? 2u : 1u); r++) {
    ma[na++] = term_ctr_at(a->atom, 0u);
    ma[na++] = term_ctr_at(a->atom, 1u);
  }
  for (u32 r = 0; r < (b->sign ? 2u : 1u); r++) {
    mb[nb++] = term_ctr_at(b->atom, 0u);
    mb[nb++] = term_ctr_at(b->atom, 1u);
  }
  return cnf_mset_cmp(s, ma, na, mb, nb);
}

// Vampire's literal ordering (vq_lit), PrecedenceOrdering::compare
// (Kernel/Ordering.cpp:268-298): complementary literals put the negative
// one below; then the predicate levels, equality lowest, an interpreted
// (arithmetic) predicate next and every other predicate above it, all
// predicates on one level unless lcm orders them by precedence or s2pl
// uses their trigger levels (Ordering.cpp:867-898); equalities by
// compareEqualities (Kernel/Ordering_Equality.cpp:22-55), blind to their
// signs; other literals by comparePredicates, reversed among negative
// literals under lcm=reverse.  comparePredicates is LPO's precedence on
// different predicates and its arguments left to right on one
// (Kernel/LPO.cpp:32-57), and KBO's argument weight, then the predicate
// precedence, then the variable condition (Kernel/KBO.cpp:47-69,720-760),
// the predicate symbol itself weighing nothing.
static u32 cnf_vlit_prec(const CnfState *s, u32 lab) {
  const u32 *p = NULL;
  u32        n = 0u;
  if (s->cnf_lpo != NULL) {
    p = s->cnf_lpo->precedence;
    n = s->cnf_lpo->n_labels;
  } else if (s->cnf_kbo != NULL) {
    p = s->cnf_kbo->precedence;
    n = s->cnf_kbo->n_labels;
  }
  return (p != NULL && lab < n) ? p[lab] : lab;
}

fn u8 cnf_s2pl_level(const CnfState *s, u32 lab) {
  u32 name = lab - s->s2pl_name0;
  u8  level = lab < s->s2pl_n_labels ? s->s2pl_levels[lab]
            : lab >= s->s2pl_name0 && name < s->s2pl_n_names ? s->s2pl_names[name] : 0u;
  return level == 0u || level > s->s2pl_bound ? s->s2pl_bound : level;
}

static i64 cnf_vlit_level(const CnfState *s, Term atom) {
  if (fol_atom_is_eq(atom)) {
    return 0;
  }
  u32 lab = term_ext(atom);
  i64 base = 1;
  if (s->s2pl_mode != 0u) {
    u8 level = cnf_s2pl_level(s, lab);
    base += s->s2pl_mode == 1u ? s->s2pl_bound - level : level;
  } else if (s->lcm != 0u) {
    base += cnf_vlit_prec(s, lab);
  }
  return (fol_arith_on() && fol_arith_pred(atom)) ? base : base + 0x1000;
}

// Adds coef times the KBO weight of t to *w and its variable occurrences
// to cnt[] over the variables in vars[].
static void cnf_vlit_kbo_walk(const KboConfig *k, Term t, int coef, i64 *w,
                              u32 *vars, i32 *cnt, u32 *nv, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    *w += coef * (i64)k->var_weight;
    u32 v = term_ext(t), i = 0u;
    while (i < *nv && vars[i] != v) {
      i++;
    }
    if (i == *nv && *nv < FOL_MAX_VAR) {
      vars[(*nv)++] = v;
      cnt[i] = 0;
    }
    if (i < FOL_MAX_VAR) {
      cnt[i] += coef;
    }
    return;
  }
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return;
  }
  u32 lab = term_ext(t);
  *w += coef * (i64)((lab < k->n_labels) ? k->weights[lab] : 1u);
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    cnf_vlit_kbo_walk(k, term_ctr_at(t, i), coef, w, vars, cnt, nv, depth + 1u);
  }
}

static KboCmp cnf_vlit_preds(const CnfState *s, Term x, Term y) {
  u32 p1 = term_ext(x), p2 = term_ext(y);
  u8  kbo = s->cnf_lpo == NULL && s->cnf_rpo == NULL && s->cnf_wpo == NULL && s->cnf_kbo != NULL;
  if (p1 == p2) {
    if (kbo) {
      return cnf_compare(s, x, y);
    }
    for (u32 i = 0; i < term_ctr_n(x); i++) {
      KboCmp c = cnf_compare(s, term_ctr_at(x, i), term_ctr_at(y, i));
      if (c != KBO_EQ) {
        return c;
      }
    }
    return KBO_EQ;
  }
  KboCmp prec = cnf_vlit_prec(s, p1) > cnf_vlit_prec(s, p2) ? KBO_GT : KBO_LT;
  if (!kbo) {
    return prec;
  }
  u32 vars[FOL_MAX_VAR];
  i32 cnt[FOL_MAX_VAR];
  u32 nv = 0u;
  i64 w  = 0;
  for (u32 i = 0; i < term_ctr_n(x); i++) {
    cnf_vlit_kbo_walk(s->cnf_kbo, term_ctr_at(x, i), 1, &w, vars, cnt, &nv, 1u);
  }
  for (u32 i = 0; i < term_ctr_n(y); i++) {
    cnf_vlit_kbo_walk(s->cnf_kbo, term_ctr_at(y, i), -1, &w, vars, cnt, &nv, 1u);
  }
  u8 pos = 0u, neg = 0u;
  for (u32 i = 0; i < nv; i++) {
    pos |= (u8)(cnt[i] > 0);
    neg |= (u8)(cnt[i] < 0);
  }
  KboCmp r = (w > 0) ? KBO_GT : (w < 0) ? KBO_LT : prec;
  if ((r == KBO_LT && pos) || (r == KBO_GT && neg)) {
    return KBO_UN;
  }
  return r;
}

static KboCmp cnf_vlit_eqs(const CnfState *s, Term x, Term y) {
  Term s1 = term_ctr_at(x, 0u), s2 = term_ctr_at(x, 1u);
  Term t1 = term_ctr_at(y, 0u), t2 = term_ctr_at(y, 1u);
  if (kbo_eq(s1, t1)) {
    return cnf_compare(s, s2, t2);
  }
  if (kbo_eq(s1, t2)) {
    return cnf_compare(s, s2, t1);
  }
  if (kbo_eq(s2, t1)) {
    return cnf_compare(s, s1, t2);
  }
  if (kbo_eq(s2, t2)) {
    return cnf_compare(s, s1, t1);
  }
  KboCmp c11 = cnf_compare(s, s1, t1);
  if (c11 == KBO_LT) {
    KboCmp r = cnf_vlit_eqs(s, y, x);
    return (r == KBO_GT) ? KBO_LT : (r == KBO_LT) ? KBO_GT : r;
  }
  KboCmp c22 = cnf_compare(s, s2, t2);
  if (c11 == KBO_GT) {
    switch (c22) {
      case KBO_GT: {
        return KBO_GT;
      }
      case KBO_LT: {
        KboCmp c12 = cnf_compare(s, s1, t2);
        return (c12 == KBO_GT || c12 == KBO_LT) ? c12 : KBO_UN;
      }
      default: {
        return (cnf_compare(s, s1, t2) == KBO_GT) ? KBO_GT : KBO_UN;
      }
    }
  }
  switch (c22) {
    case KBO_GT: {
      return (cnf_compare(s, s2, t1) == KBO_GT) ? KBO_GT : KBO_UN;
    }
    case KBO_LT: {
      return (cnf_compare(s, t2, s1) == KBO_GT) ? KBO_LT : KBO_UN;
    }
    default: {
      KboCmp c12 = cnf_compare(s, s1, t2);
      if (c12 == KBO_GT) {
        return (cnf_compare(s, s2, t1) == KBO_GT) ? KBO_GT : KBO_UN;
      }
      if (c12 == KBO_LT) {
        return (cnf_compare(s, t1, s2) == KBO_GT) ? KBO_LT : KBO_UN;
      }
      return KBO_UN;
    }
  }
}

static KboCmp cnf_vlit_cmp(const CnfState *s, const FolLit *a, const FolLit *b) {
  Term x = a->atom, y = b->atom;
  if (term_tag(x) != TAG_CTR || term_tag(y) != TAG_CTR) {
    return cnf_compare(s, x, y);
  }
  if (kbo_eq(x, y) || (cnf_vsel_complete(s) && fol_atom_is_eq(x) && fol_atom_is_eq(y) &&
                      kbo_eq(term_ctr_at(x, 0), term_ctr_at(y, 1)) &&
                      kbo_eq(term_ctr_at(x, 1), term_ctr_at(y, 0)))) {
    return (a->sign == b->sign) ? KBO_EQ : a->sign ? KBO_LT : KBO_GT;
  }
  i64 la = cnf_vlit_level(s, x), lb = cnf_vlit_level(s, y);
  if (la != lb) {
    return la < lb ? KBO_LT : KBO_GT;
  }
  if (la == 0) {
    return cnf_vlit_eqs(s, x, y);
  }
  if (s->lcm == 2u && (a->sign || b->sign)) {
    if (!(a->sign && b->sign)) {
      return a->sign ? KBO_LT : KBO_GT;
    }
    KboCmp r = cnf_vlit_preds(s, x, y);
    return (r == KBO_GT) ? KBO_LT : (r == KBO_LT) ? KBO_GT : r;
  }
  return cnf_vlit_preds(s, x, y);
}

// The superposition literal ordering (Bachmair and Ganzinger): a
// literal is the multiset of its sides, s = t as {s, t} and s != t as
// {s, s, t, t}; a predicate atom A reads as A = TOP, TOP below every
// term.  Literals compare by the multiset extension of the term
// ordering with common elements cancelled syntactically, which is
// stable under substitution.  Comparing whole atoms as terms instead
// (eq(s,t) against p(u) by KBO) is not this ordering, and the
// completeness of the calculus is proved for this one only.
static u32 cnf_lit_mset(const FolLit *l, Term *m) {
  Term a = l->atom;
  u8 eq = fol_atom_is_eq(a);
  m[0] = eq ? term_ctr_at(a, 0u) : a;
  m[1] = eq ? term_ctr_at(a, 1u) : 0;   // 0 is TOP
  if (l->sign == 0u) {
    return 2u;
  }
  m[2] = m[0];
  m[3] = m[1];
  return 4u;
}

static u8 cnf_mset_gt(const CnfState *s, const Term *mx, u32 nx,
                      const Term *my, u32 ny) {
  u8 cx[4] = {0}, cy[4] = {0};
  for (u32 j = 0; j < ny; j++) {
    for (u32 i = 0; i < nx; i++) {
      if (cx[i]) {
        continue;
      }
      u8 same = (mx[i] == 0 || my[j] == 0) ? (mx[i] == my[j])
                                           : kbo_eq(mx[i], my[j]);
      if (same) {
        cx[i] = cy[j] = 1u;
        break;
      }
    }
  }
  u8 left = 0u;
  for (u32 i = 0; i < nx; i++) {
    left |= (u8)!cx[i];
  }
  if (!left) {
    return 0u;
  }
  for (u32 j = 0; j < ny; j++) {
    if (cy[j]) {
      continue;
    }
    u8 dom = 0u;
    for (u32 i = 0; i < nx && !dom; i++) {
      if (cx[i] || mx[i] == 0) {
        continue;
      }
      dom = (my[j] == 0) || cnf_compare(s, mx[i], my[j]) == KBO_GT;
    }
    if (!dom) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_lit_gt(const CnfState *s, const FolLit *x, const FolLit *y) {
  Term mx[4], my[4];
  u32 nx = cnf_lit_mset(x, mx);
  u32 ny = cnf_lit_mset(y, my);
  return cnf_mset_gt(s, mx, nx, my, ny);
}

// Is b a variant of a (a renaming of its variables)?
static u8 cnf_term_variant_rec(Term a, Term b, u32 *va, u32 *vb, u32 *n, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  if (term_tag(a) == TAG_FVR || term_tag(b) == TAG_FVR) {
    if (term_tag(a) != TAG_FVR || term_tag(b) != TAG_FVR) {
      return 0u;
    }
    u32 x = term_ext(a), y = term_ext(b);
    for (u32 i = 0; i < *n; i++) {
      if (va[i] == x || vb[i] == y) {
        return va[i] == x && vb[i] == y;
      }
    }
    if (*n >= FOL_MAX_VAR) {
      return 0u;
    }
    va[*n] = x;
    vb[*n] = y;
    (*n)++;
    return 1u;
  }
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR) {
    return a == b;
  }
  u32 k = term_ctr_n(a);
  if (term_ext(a) != term_ext(b) || term_ctr_n(b) != k) {
    return 0u;
  }
  for (u32 i = 0; i < k; i++) {
    if (!cnf_term_variant_rec(term_ctr_at(a, i), term_ctr_at(b, i), va, vb, n, depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_term_variant(Term a, Term b) {
  u32 va[FOL_MAX_VAR], vb[FOL_MAX_VAR], n = 0u;
  return cnf_term_variant_rec(a, b, va, vb, &n, 0u);
}

// Demodulation as a redundancy (Bachmair and Ganzinger): rewriting C
// with l = r at the instance l' = r' deletes C, which is redundant only
// when l' = r' is smaller than C.  That holds at a strict subterm, in a
// negative literal and in a predicate's arguments (the side or atom
// above l' is greater than both l' and r'), but not always at the top
// of a side of a positive equation l' = t: there {l', r'} < {l', t}
// needs t > r', or another literal of C greater than l' = r'.
// Under encompassment (CNF_DRC_ENCOMPASS, Vampire's drc=encompass,
// Inferences/DemodulationHelper.cpp:34-108) a clause of more than one
// literal is always redundant, and a unit is when l' is a proper
// instance of l (the matcher is no renaming on l).  Vampire's drc=off
// skips the check: a rewrite that neither criterion admits counts in
// g_fol_loss, so the run claims no saturation.
static u8 cnf_demod_top_ok(const CnfState *s, const FolClause *c, u32 li,
                           Term other, Term lsig, Term rsig, Term lhs) {
  if (!cnf_has_ordering(s) || cnf_compare(s, other, rsig) == KBO_GT) {
    return 1u;
  }
  if (s->drc == CNF_DRC_ENCOMPASS) {
    return c->n_lits > 1u || !cnf_term_variant(lhs, lsig);
  }
  Term me[2] = { lsig, rsig };
  u8 lits = s->vq_lit && s->drc == CNF_DRC_VORDERING;
  FolLit eq = { .atom = lits ? term_new_ctr(term_ext(c->lits[li].atom), me, 2u) : 0, .sign = 0u };
  for (u32 j = 0; j < c->n_lits; j++) {
    if (j == li) {
      continue;
    }
    if (lits) {
      if (cnf_vlit_cmp(s, &c->lits[j], &eq) == KBO_GT) {
        return 1u;
      }
      continue;
    }
    Term mj[4];
    u32 nj = cnf_lit_mset(&c->lits[j], mj);
    if (cnf_mset_gt(s, mj, nj, me, 2u)) {
      return 1u;
    }
  }
  if (s->drc == CNF_DRC_OFF) {
    if (c->n_lits == 1u && cnf_term_variant(lhs, lsig)) {
      fol_lost(FOL_LOST_REDUNDANCY);
    }
    return 1u;
  }
  return 0u;
}

// Whether the tops of literal l's sides are held to cnf_demod_top_ok: a
// positive equation's, and under Vampire's drc=ordering a negative one's
// (DemodulationHelper::redundancyCheckNeededForPremise, :34-47).
static u8 cnf_demod_checks_top(const CnfState *s, FolLit l) {
  return fol_atom_is_eq(l.atom) && (l.sign == 0u || s->drc == CNF_DRC_VORDERING);
}

static u8 cnf_lit_over(const CnfState *s, const FolLit *a, const FolLit *b) {
  return s->vq_lit ? (cnf_vlit_cmp(s, a, b) == KBO_GT)
       : s->sup_on ? (cnf_lit_cmp(s, a, b) == KBO_GT)
                   : cnf_lit_gt(s, a, b);
}

// Ordered-inference gate: literal i of `c` is maximal iff no other
// literal is strictly greater in the literal ordering (cnf_lit_gt by
// default, cnf_lit_cmp under sup_on, cnf_vlit_cmp under vq_lit; incomparable counts as
// not-greater -- the sound over-approximation; ordering stability
// under substitution makes the pre-unification check a safe
// restriction).  Without an ordering every literal is maximal, i.e.
// inference stays unrestricted.
static u8 cnf_lit_maximal(const CnfState *s, const FolClause *c, u32 i) {
  if (!cnf_has_ordering(s)) return 1u;
  for (u32 j = 0; j < c->n_lits; j++) {
    if (j == i) continue;
    if (cnf_lit_over(s, &c->lits[j], &c->lits[i])) return 0u;
  }
  return 1u;
}

// Kernel/MaximalLiteralSelector.cpp: with a negative literal in the clause
// only the negative ones are compared, and the first left is selected alone.
static u32 cnf_vsel_negative(const CnfState *s, const FolClause *c) {
  u8 less[FOL_MAX_LITS] = {0};
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (less[i] || !cnf_sel_sign(s, c->lits[i])) {
      continue;
    }
    for (u32 j = i + 1u; j < c->n_lits && !less[i] && cnf_has_ordering(s); j++) {
      if (!less[j] && cnf_sel_sign(s, c->lits[j])) {
        less[i] = cnf_lit_over(s, &c->lits[j], &c->lits[i]);
        less[j] = !less[i] && cnf_lit_over(s, &c->lits[i], &c->lits[j]);
      }
    }
    if (!less[i]) {
      return i;
    }
  }
  return ~0u;
}

// The maximal ones of the first 64 literals. Vampire's comparison answers
// both ways and Ordering::removeNonMaximal (Kernel/Ordering.cpp) compares a
// literal that lost with no other one.
static u64 cnf_max_lits(const CnfState *s, const FolClause *c) {
  u64 m = 0ull;
  if (!s->vq_lit || !cnf_has_ordering(s)) {
    for (u32 i = 0; i < c->n_lits && i < 64u; i++) {
      m |= (u64)cnf_lit_maximal(s, c, i) << i;
    }
    return m;
  }
  u8 less[FOL_MAX_LITS] = {0};
  for (u32 i = 0; i < c->n_lits; i++) {
    for (u32 j = i + 1u; j < c->n_lits && !less[i]; j++) {
      if (!less[j]) {
        KboCmp r = cnf_vlit_cmp(s, &c->lits[i], &c->lits[j]);
        less[i] = r == KBO_LT;
        less[j] = r == KBO_GT;
      }
    }
    m |= i < 64u ? (u64)!less[i] << i : 0ull;
  }
  return m;
}

static u32 cnf_la_select(CnfState *s, const FolClause *c, u64 max_mask);

static u8 cnf_total_sos(const CnfState *s, u32 id) {
  return s->sos_all && !cnf_goal(s, id) &&
         ((s->sos_all == 1u && s->trace[id].rule == FOL_INF_INPUT) || (s->cindexed[id] & CNF_SOS_TOTAL));
}

// Fill the per-clause eligibility cache: selected literal +
// maximal-literal bitmask for the first 64 literals. Under Vampire's
// literal order cnf_elig compares the later ones on demand.
// Static per clause for a fixed config, so the O(lits^2) ordering
// scan runs once per clause, not once per candidate pair.
static void cnf_elig_ensure(CnfState *s, u32 id) {
  if (s->celig_valid[id]) return;
  const FolClause *c = s->clauses[id];
  if (c == NULL) return;   // dead slot: callers skip NULL clauses
  if (s->cnf_select == CNF_SELECT_VAMP_0 || cnf_total_sos(s, id)) {
    s->csel[id] = ~0u;
    s->cmaxlits[id] = UINT64_MAX;
    s->celig_valid[id] = 1u;
    return;
  }
  u8  la = s->cnf_select == CNF_SELECT_LOOKAHEAD_11 || s->cnf_select == CNF_SELECT_LOOKAHEAD_1011;
  u64 m = cnf_max_lits(s, c);
  s->cmaxlits[id] = m;
  if (la && (s->cindexed[id] & CNF_LA_START)) {
    s->csel[id] = cnf_vsel_best(s, c, m, CNF_SELECT_VAMP_1010, s->cnf_select == CNF_SELECT_LOOKAHEAD_11);
  } else {
    s->csel[id] = la ? cnf_la_select(s, c, m) : cnf_select_lit(s, c, m);
  }
  if (s->csel[id] == CNF_SEL_SET) {
    // E's 30: every negative literal, kept as the eligible set.
    u64 neg = 0ull;
    for (u32 i = 0; i < c->n_lits && i < 64u; i++) {
      neg |= (u64)(cnf_sel_sign(s, c->lits[i]) == 1u) << i;
    }
    s->cmaxlits[id] = neg;
  }
  s->celig_valid[id] = 1u;
}

// Eligibility under selection + ordering: when the selection policy
// picked a literal, only that literal participates; otherwise the
// literal must be maximal.  The standard "eligible literal" of
// ordered resolution / superposition.  A selection of several literals
// (CNF_SEL_SET) keeps them in cmaxlits.
static u8 cnf_elig(CnfState *s, u32 id, u32 i) {
  cnf_elig_ensure(s, id);
  if (s->csel[id] != ~0u && s->csel[id] != CNF_SEL_SET) return (i == s->csel[id]) ? 1u : 0u;
  if (i < 64u) {
    return (u8)((s->cmaxlits[id] >> i) & 1ull);
  }
  if (s->csel[id] == CNF_SEL_SET) {
    return cnf_sel_sign(s, s->clauses[id]->lits[i]);
  }
  return !(cnf_vsel_complete(s) || s->vq_lit) || s->cnf_select == CNF_SELECT_VAMP_0 ||
         cnf_total_sos(s, id) || cnf_lit_maximal(s, s->clauses[id], i);
}

// --- Vampire's lookahead selection -----------------------------------
// LookaheadLiteralSelector (Kernel/LookaheadLiteralSelector.cpp:179-338)
// selects the literal with the fewest generating inferences against the
// active set when the clause activates: binary resolutions with the
// active selected literals, superpositions from it into their subterms
// and into it from their equations, and its own equality resolution
// (GenIteratorIterator, lines 40-140).  Ties go to the greatest literal
// by Vampire's 1003 comparator chain (lines 222-238).

#define CNF_LA_SUB_CAP 256u

// Two terms unify once the second is renamed apart.
static u8 cnf_la_unify(Term a, Term b) {
  FolSubst sub;
  memset(&sub, 0, sizeof sub);
  return fol_unify(a, thvm_rename_vars(b, FOL_RENAME_OFFSET), &sub);
}

static void cnf_la_subterms_add(Term t, u8 self, Term *out, u32 *n, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return;
  }
  if (self) {
    for (u32 k = 0; k < *n; k++) {
      if (kbo_eq(out[k], t)) {
        return;
      }
    }
    if (*n < CNF_LA_SUB_CAP) {
      out[(*n)++] = t;
    }
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    cnf_la_subterms_add(term_ctr_at(t, i), 1u, out, n, depth + 1u);
  }
}

// The distinct non-variable subterms superposition may rewrite in a
// literal (EqHelper::getSubtermIterator): an equality's sides that are
// not smaller, a predicate atom's arguments.
static u32 cnf_la_subterms(const CnfState *s, FolLit l, Term *out) {
  u32 n = 0u;
  if (!fol_atom_is_eq(l.atom)) {
    cnf_la_subterms_add(l.atom, 0u, out, &n, 0u);
    return n;
  }
  Term   x = term_ctr_at(l.atom, 0u), y = term_ctr_at(l.atom, 1u);
  KboCmp o = cnf_compare(s, x, y);
  if (o != KBO_LT) {
    cnf_la_subterms_add(x, 1u, out, &n, 1u);
  }
  if (o == KBO_LT || o == KBO_UN) {
    cnf_la_subterms_add(y, 1u, out, &n, 1u);
  }
  return n;
}

// The sides of a positive equality superposition rewrites with
// (EqHelper::getLHSIterator): those not smaller than the other.
static u32 cnf_la_lhs(const CnfState *s, FolLit l, Term *out) {
  if (l.sign != 0u || !fol_atom_is_eq(l.atom)) {
    return 0u;
  }
  Term   x = term_ctr_at(l.atom, 0u), y = term_ctr_at(l.atom, 1u);
  KboCmp o = cnf_compare(s, x, y);
  u32    n = 0u;
  if (o == KBO_GT || o == KBO_UN) {
    out[n++] = x;
  }
  if (o == KBO_LT || o == KBO_UN) {
    out[n++] = y;
  }
  return n;
}

// Without Vampire's generation order there are no indices to ask.
static u32 cnf_la_scan(CnfState *s, FolLit l) {
  Term ls[2], lsub[CNF_LA_SUB_CAP], asub[CNF_LA_SUB_CAP], alhs[2];
  u32  nls  = cnf_la_lhs(s, l, ls);
  u32  nsub = cnf_la_subterms(s, l, lsub);
  u8   eq   = fol_atom_is_eq(l.atom);
  u32  n    = 0u;
  for (u32 k = 0; k < s->n_active; k++) {
    u32 a = s->active[k];
    const FolClause *ac = s->clauses[a];
    if (ac == NULL || s->cstale[a] || !cnf_is_active(s, a)) {
      continue;
    }
    for (u32 j = 0; j < ac->n_lits; j++) {
      if (!cnf_elig(s, a, j)) {
        continue;
      }
      FolLit al = ac->lits[j];
      u8     aeq = fol_atom_is_eq(al.atom);
      if (!eq && !aeq && al.sign != l.sign && term_tag(l.atom) == TAG_CTR &&
          term_tag(al.atom) == TAG_CTR && term_ext(l.atom) == term_ext(al.atom) &&
          cnf_la_unify(l.atom, al.atom)) {
        n++;
      }
      if (nls > 0u) {
        u32 na = cnf_la_subterms(s, al, asub);
        for (u32 x = 0; x < nls; x++) {
          for (u32 y = 0; y < na; y++) {
            n += fol_sort_rewrites(ls[x], term_ext(l.atom), asub[y]) && cnf_la_unify(ls[x], asub[y]);
          }
        }
      }
      u32 nal = cnf_la_lhs(s, al, alhs);
      for (u32 x = 0; x < nsub; x++) {
        for (u32 y = 0; y < nal; y++) {
          // Only the active side comes from the filtered source index
          // (Kernel/LookaheadLiteralSelector.cpp:80-98).
          if (s->sup_on && s->sfv_off && term_tag(alhs[y]) == TAG_FVR) {
            continue;
          }
          n += fol_sort_rewrites(alhs[y], term_ext(al.atom), lsub[x]) &&
               cnf_la_unify(lsub[x], alhs[y]);
        }
      }
    }
  }
  if (eq && l.sign != 0u) {
    FolSubst sub;
    memset(&sub, 0, sizeof sub);
    n += fol_unify(term_ctr_at(l.atom, 0u), term_ctr_at(l.atom, 1u), &sub);
  }
  return n;
}

static u32 cnf_vg_inferences(CnfState *s, FolLit l, u32 cap);

// MatchingUtils::isVariant (Kernel/Matcher.cpp:51-77): the same header and
// arguments equal up to a bijective renaming, an equality's also reversed.
static u8 cnf_la_variant_t(Term a, Term b, u32 *va, u32 *vb, u32 *nv, u32 depth) {
  if (term_tag(a) == TAG_FVR || term_tag(b) == TAG_FVR) {
    if (term_tag(a) != TAG_FVR || term_tag(b) != TAG_FVR) {
      return 0u;
    }
    for (u32 i = 0; i < *nv; i++) {
      if (va[i] == term_ext(a) || vb[i] == term_ext(b)) {
        return va[i] == term_ext(a) && vb[i] == term_ext(b);
      }
    }
    if (*nv >= 64u) {
      return 0u;
    }
    va[*nv] = term_ext(a);
    vb[(*nv)++] = term_ext(b);
    return 1u;
  }
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR || term_ext(a) != term_ext(b) ||
      term_ctr_n(a) != term_ctr_n(b) || depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  for (u32 i = 0; i < term_ctr_n(a); i++) {
    if (!cnf_la_variant_t(term_ctr_at(a, i), term_ctr_at(b, i), va, vb, nv, depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_la_variant(FolLit x, FolLit y) {
  u32 va[64], vb[64], nv = 0u;
  if (x.sign != y.sign) {
    return 0u;
  }
  if (cnf_la_variant_t(x.atom, y.atom, va, vb, &nv, 0u)) {
    return 1u;
  }
  if (!fol_atom_is_eq(x.atom) || !fol_atom_is_eq(y.atom)) {
    return 0u;
  }
  nv = 0u;
  return cnf_la_variant_t(term_ctr_at(x.atom, 0u), term_ctr_at(y.atom, 1u), va, vb, &nv, 1u) &&
         cnf_la_variant_t(term_ctr_at(x.atom, 1u), term_ctr_at(y.atom, 0u), va, vb, &nv, 1u);
}

// LookaheadLiteralSelector::doSelection: the complete 11 chooses among the
// negative literals (and a lone positive maximal one), else selects the
// maximal literals; 1011 among all literals.  Variants are dropped first,
// as removeVariants does it.
// pickTheBest advances all literals' iterators in step and stops at the
// first that ends; here each literal counts up to a cap that grows until
// one stays within it, so a literal with many partners costs no more than
// the winner.
static u32 cnf_la_select(CnfState *s, const FolClause *c, u64 max_mask) {
  if (c->n_lits <= 1u) {
    return ~0u;
  }
  u32 cand[64], n = 0u;
  if (s->cnf_select == CNF_SELECT_LOOKAHEAD_11) {
    for (u32 i = c->n_lits; i-- > 0u;) {
      if (i < 64u && cnf_sel_sign(s, c->lits[i]) == 1u) {
        cand[n++] = i;
      }
    }
    if (n == 0u) {
      return ~0u;
    }
  } else {
    for (u32 i = 0; i < c->n_lits && i < 64u; i++) {
      cand[n++] = i;
    }
  }
  for (u32 i = 0; n > 0u && i < n - 1u; i++) {
    for (u32 j = i + 1u; j < n; j++) {
      if (cnf_la_variant(c->lits[cand[i]], c->lits[cand[j]])) {
        n--;
        cand[j] = cand[n];
      }
    }
  }
  // The mask covers 64 literals: a longer clause can have another maximal one.
  if (s->cnf_select == CNF_SELECT_LOOKAHEAD_11 && c->n_lits <= 64u && __builtin_popcountll(max_mask) == 1) {
    u32 m = (u32)__builtin_ctzll(max_mask);
    if (cnf_sel_sign(s, c->lits[m]) == 0u) {
      cand[n++] = m;
    }
  }
  if (n == 1u) {
    return cand[0];
  }
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32 best = ~0u, best_n = 0u, cap = s->vgen != NULL ? 8u : UINT32_MAX;
  for (;;) {
    for (u32 k = 0; k < n; k++) {
      FolLit l = c->lits[cand[k]];
      u32 cnt = s->vgen != NULL ? cnf_vg_inferences(s, l, best != ~0u && best_n < cap ? best_n : cap)
                                : cnf_la_scan(s, l);
      if (best == ~0u || cnt < best_n ||
          (cnt == best_n && cnf_vsel_cmp_as(s, CNF_SELECT_VAMP_1003, c->lits[best], l) < 0)) {
        best = cand[k];
        best_n = cnt;
      }
    }
    if (best_n <= cap) {
      break;
    }
    best = ~0u;
    cap = cap > UINT32_MAX / 16u ? UINT32_MAX : cap * 16u;
  }
  cnf_reclaim(mark, gc_snap, kbo_snap);
  return best;
}

// Try lhs -> rhs (renamed apart from any target clause) at exactly
// this node, no recursion.  Returns the rewritten term on a
// successful ordering-gated match; otherwise `term` unchanged BY
// POINTER (callers compare the result against the original for
// change detection -- pointer identity, not structural equality, is
// the contract).  Factored out of cnf_rewrite_once so the demod
// index's existence scan (cnf_demod_find_at below) can probe a single
// position without also paying for the recursive descent.
//
// When the state has any ordering attached, only fires if σ(s) >
// σ(t) at the match site (σ(s) is the matched subterm `term` itself
// -- thvm_match is one-way, so σ applied to the pattern reproduces
// the subject).
// A rule registered strictly oriented (ueq_ori) is set here around its
// rewrites: every instance is then oriented, so the check is skipped.
static u8 g_cnf_rw_ori = 0u;
// The ordering record of the rule being tried (src/fol/tod.c), when it has one.
static FolTod *g_cnf_rw_tod = NULL;

static void cnf_rw_rule(const CnfState *s, u32 slot) {
  if (g_cnf_use_hook != NULL) {
    g_cnf_use_hook(s, s->ueq[slot]);
  }
  g_cnf_rw_ori = s->ueq_ori[slot];
  g_cnf_rw_tod = (s->tod_on && slot < s->cap_tod) ? &s->ueq_tod[slot] : NULL;
}

static void cnf_rw_rule_end(void) {
  g_cnf_rw_ori = 0u;
  g_cnf_rw_tod = NULL;
}

// Whether lhs under b is greater than rhs under b, from the rule's record:
// 1 yes, 0 no, 2 compare the built terms. The ordering is the one cnf_compare
// dispatches to; the weighted and recursive path orderings have no records.
static u8 cnf_tod_gt(const CnfState *s, Term lhs, Term rhs, const FolSubst *b) {
  FolTod *d = g_cnf_rw_tod;
  if (d == NULL || s->cnf_wpo != NULL || s->cnf_rpo != NULL) {
    return 2u;
  }
  if (s->cnf_lpo != NULL) {
    // The nodes hold subterms of the rule, which a collection may move.
    if (d->kind == FOL_TOD_UNBUILT || d->lpo != s->cnf_lpo || d->lhs != lhs ||
        d->gc != gc_count()) {
      fol_tod_lpo(d, s->cnf_lpo, lhs, rhs);
    }
    g_cnf_kbo_calls++;
    return fol_tod_lpo_gt(d, b);
  }
  if (s->cnf_kbo == NULL) {
    return 2u;
  }
  if (d->kind == FOL_TOD_UNBUILT || d->cfg != s->cnf_kbo) {
    fol_tod(d, s->cnf_kbo, lhs, rhs);
  }
  g_cnf_kbo_calls++;
  return fol_tod_gt(d, lhs, rhs, b);
}


static Term cnf_rewrite_bound(const CnfState *s, Term term, Term lhs, Term rhs,
                              const FolSubst *subst) {
  // lhs under the match is `term` itself.
  u8 gt = 1u;
  if (!g_cnf_rw_ori && cnf_has_ordering(s)) {
    gt = cnf_tod_gt(s, lhs, rhs, subst);
#ifdef FOL_TOD_SELFCHECK
    if (gt != 2u) {
      u8 ref = cnf_compare(s, term, fol_subst_apply(rhs, subst)) == KBO_GT ? 1u : 0u;
      // Past the lane's wall the LPO comparator answers UN (thvm_lpo_set_deadline_hook).
      if (ref != gt && !g_lpo_past_deadline) {
        fprintf(stderr, "TOD SELFCHECK MISMATCH record=%u compare=%u\n", gt, ref);
        abort();
      }
    }
#endif
    if (gt == 0u) {
      return term;
    }
  }
  Term sub_rhs = fol_subst_apply(rhs, subst);
  if (gt == 2u && cnf_compare(s, term, sub_rhs) != KBO_GT) {
    return term;
  }
  return sub_rhs;
}

static Term cnf_rewrite_try_at(const CnfState *s, Term term, Term lhs, Term rhs) {
  if (term_tag(lhs) == TAG_CTR &&
      (term_tag(term) != TAG_CTR || term_ext(lhs) != term_ext(term))) {
    return term;
  }
  FolSubst subst = {{0}};
  if (!fol_match(lhs, term, &subst)) {
    return term;
  }
  return cnf_rewrite_bound(s, term, lhs, rhs, &subst);
}

// Rewrite-once with optional ordering gate: root match first (see
// cnf_rewrite_try_at); on a miss, recurse into every child and
// rebuild if any changed.
static Term cnf_rewrite_once_d(const CnfState *s, Term term, Term lhs, Term rhs, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) return term;
  Term hit = cnf_rewrite_try_at(s, term, lhs, rhs);
  if (hit != term) return hit;
  if (term_tag(term) != TAG_CTR) return term;
  u32 n = term_ctr_n(term);
  if (n == 0u) return term;
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term orig = term_ctr_at(term, i);
    kids[i] = cnf_rewrite_once_d(s, orig, lhs, rhs, depth + 1u);
    if (kids[i] != orig) changed = 1u;
  }
  Term r = changed ? term_new_ctr(term_ext(term), kids, n) : term;
  term_kids_release(kids, stk);
  return r;
}

static Term cnf_rewrite_once(const CnfState *s, Term term, Term lhs, Term rhs) {
  return cnf_rewrite_once_d(s, term, lhs, rhs, 0u);
}

// A literal's atom is a formula, not a term: only its arguments (an
// equation's sides) and their subterms rewrite.  At the root, a rule
// with a variable left side (X = c) turned P(t) into the atom c.
static Term cnf_rewrite_atom(const CnfState *s, Term atom, Term lhs, Term rhs) {
  if (term_tag(atom) != TAG_CTR || term_ctr_n(atom) == 0u) {
    return atom;
  }
  u32  n = term_ctr_n(atom);
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  u8   changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term orig = term_ctr_at(atom, i);
    kids[i] = cnf_rewrite_once(s, orig, lhs, rhs);
    if (kids[i] != orig) {
      changed = 1u;
    }
  }
  Term r = changed ? term_new_ctr(term_ext(atom), kids, n) : atom;
  term_kids_release(kids, stk);
  return r;
}

// One literal of `c` through cnf_rewrite_once, with the top of each
// side of an equation cnf_demod_checks_top names held to cnf_demod_top_ok.
static Term cnf_rewrite_lit(const CnfState *s, const FolClause *c, u32 li,
                            Term lhs, Term rhs) {
  Term a = c->lits[li].atom;
  if (!cnf_demod_checks_top(s, c->lits[li])) {
    return cnf_rewrite_atom(s, a, lhs, rhs);
  }
  Term side[2] = { term_ctr_at(a, 0u), term_ctr_at(a, 1u) };
  Term out[2];
  for (u32 k = 0; k < 2u; k++) {
    Term hit = cnf_rewrite_try_at(s, side[k], lhs, rhs);
    if (hit != side[k] &&
        cnf_demod_top_ok(s, c, li, side[1u - k], side[k], hit, lhs)) {
      out[k] = hit;
      continue;
    }
    out[k] = side[k];
    if (term_tag(side[k]) != TAG_CTR || term_ctr_n(side[k]) == 0u) {
      continue;
    }
    u32 n = term_ctr_n(side[k]);
    Term stk[REWRITE_MAX_ARITY];
    Term *kids = term_kids_buf(stk, n);
    u8 changed = 0u;
    for (u32 i = 0; i < n; i++) {
      Term orig = term_ctr_at(side[k], i);
      kids[i] = cnf_rewrite_once(s, orig, lhs, rhs);
      changed |= (u8)(kids[i] != orig);
    }
    if (changed) {
      out[k] = term_new_ctr(term_ext(side[k]), kids, n);
    }
    term_kids_release(kids, stk);
  }
  if (out[0] == side[0] && out[1] == side[1]) {
    return a;
  }
  return term_new_ctr(term_ext(a), out, 2u);
}

// Apply an ALREADY-RENAMED lhs/rhs pair to every literal of target,
// gated by the state's ordering when set.  Returns a fresh clause if
// anything changed; NULL otherwise.  Caller owns the result.
//
// The lhs/rhs rename (thvm_rename_vars, FOL_RENAME_OFFSET) happens
// once per rule at forward index registration or at the start of
// each backward pass. Neither path renames the rule per target.
static FolClause *cnf_demodulate_pre(const CnfState *s, Term lhs, Term rhs,
                                     const FolClause *target) {
  u32 n = target->n_lits;
  Term *cache = (Term *)calloc(n, sizeof(Term));
  if (cache == NULL) return NULL;
  u8 any_change = 0u;
  for (u32 i = 0; i < n; i++) {
    Term raw = target->lits[i].atom;
    Term re  = (s->doe && !fol_atom_is_eq(raw)) ? raw : cnf_rewrite_lit(s, target, i, lhs, rhs);
    if (re != raw) any_change = 1u;
    cache[i] = re;
  }
  if (!any_change) { free(cache); return NULL; }
  FolClause *r = fol_clause_new(n);
  if (r == NULL) { free(cache); return NULL; }
  for (u32 i = 0; i < n; i++) {
    r->lits[i].atom = cache[i];
    r->lits[i].sign = target->lits[i].sign;
  }
  free(cache);
  return r;
}

// --- demodulation rule index ----------------------------------------
// The naive scan retries EVERY active unit equation against EVERY
// subterm position of a considered clause (to a CNF_DEMOD_BUDGET-
// bounded fixpoint, per considered clause) -- the dominant cost on
// wide clause sets carrying many active unit equations.  The index
// below turns "which of the n_ueq rules can rewrite THIS subterm"
// into a direct bucket lookup: thvm_match's CTR case requires the
// pattern's root label to equal the subject's, so a rule's LHS root
// label is a NECESSARY condition for it to match there -- an exact
// (not approximate) filter, never a source of missed rewrites.  A
// rule whose LHS is a bare variable matches any subject
// unconditionally (no root to key on); it lives on the always-
// scanned ueq_wc[] wildcard list instead.  Neither list needs a
// rebuild-on-config-change path (unlike idx_res): a rule's LHS root
// label is a structural fact of the clause, not a function of the
// ordering/selection config, and both lists are append-only at the
// same point ueq[] itself is (ueq[] has no removal path either --
// slots simply go stale via clauses[id] == NULL and are skipped, the
// same way cnf_demod_candidate skips them below).

static u64 cnf_demod_key(u32 label) { return 1ull + (u64)label; }

// A concrete argument's root label survives matching. Store a rule
// under its least-populated concrete-argument bucket (so applicative
// terms like aa(nat_, nat_, f, X) key on f instead of piling up under
// arg 0 = nat_), or under its root alone.
static u64 cnf_demod_arg_key(u32 label, u32 arg, u32 child) {
  return (((u64)(arg + 1u)) << 48) | (((u64)child & 0xFFFFFFull) << 24) |
         ((u64)label & 0xFFFFFFull);
}

static u64 cnf_demod_pattern_key(const CnfState *s, Term lhs) {
  u32 label = term_ext(lhs);
  u32 n = term_ctr_n(lhs);
  u64 best_key = cnf_demod_key(label);
  u32 best_cnt = ~0u;
  for (u32 i = 0u; i < n && i < REWRITE_MAX_ARITY; i++) {
    Term child = term_ctr_at(lhs, i);
    if (term_tag(child) == TAG_CTR) {
      u64 k = cnf_demod_arg_key(label, i, term_ext(child));
      const FolIdxBucket *b = cnf_idx_bucket((FolIdx *)&s->idx_demod, k, 0u);
      u32 cnt = (b != NULL) ? b->n : 0u;
      if (cnt < best_cnt) {
        best_cnt = cnt;
        best_key = k;
        if (cnt == 0u) break;
      }
    }
  }
  return best_key;
}

// Bloom-mask bit for one label -- the same multiplicative-hash spread
// cnf_clause_mask uses, so a rule's LHS mask and a target subtree's
// mask are comparable via a single AND against the SAME bit space.
static u64 cnf_demod_label_bit(u32 label) {
  u32 h = label * 2654435761u;
  return 1ull << (h & 63u);
}

// Every label appearing anywhere in `t` (all levels), OR'd into one
// 64-bit mask.  Unbounded recursion: called ONCE per rule at
// registration time over a rule's own (small, axiom/derived-clause
// sized) LHS, not over an arbitrary target -- unlike cnf_demod_find_at
// below, which walks a considered clause's structure on every
// forward-demod attempt.
static u64 cnf_demod_term_mask_d(Term t, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) return ~0ull;
  if (term_tag(t) != TAG_CTR) return 0ull;
  u64 m = cnf_demod_label_bit(term_ext(t));
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) m |= cnf_demod_term_mask_d(term_ctr_at(t, i), depth + 1u);
  return m;
}

static u64 cnf_demod_term_mask(Term t) {
  return cnf_demod_term_mask_d(t, 0u);
}

static inline u32 cnf_demod_root_hash(u32 label) {
  return (label * 2654435761u) >> 22;
}

static inline u8 cnf_demod_root_maybe(const CnfState *s, u32 label) {
  u32 h = cnf_demod_root_hash(label);
  return (u8)((s->ueq_root_bits[h >> 6] >> (h & 63u)) & 1ull);
}

// Register ueq[slot] (ueq_lhs[slot]/ueq_rhs[slot] already written) into
// the demod index.  A bucket-push failure (OOM) degrades to the
// wildcard list rather than disabling anything: demodulation is a
// redundancy simplifier, not an inference generator, so a missed
// index entry costs efficiency, never soundness or completeness --
// unlike idx_on's resolution/subsumption families, where a partial
// index would silently drop a needed inference.
static void cnf_demod_index_insert(CnfState *s, u32 slot) {
  Term lhs = s->ueq_lhs[slot];
  u8 is_var = (term_tag(lhs) != TAG_CTR) ? 1u : 0u;
  // Full-depth mask, even for a wildcard (variable) entry -- harmless
  // (cnf_demod_term_mask(FVR) is 0, and the wildcard list never
  // consults ueq_lhs_mask anyway), but keeps this a single
  // unconditional assignment rather than a branch.
  s->ueq_lhs_mask[slot] = cnf_demod_term_mask(lhs);
  if (!is_var) {
    u32 h = cnf_demod_root_hash(term_ext(lhs));
    s->ueq_root_bits[h >> 6] |= 1ull << (h & 63u);
  }
  // A bare-variable LHS (cnf_ueq_dirs_ord) matches every subject, so it
  // lives on the always-scanned wildcard list.
  // The tree lists every rule or none: a failed insert turns it off and the
  // buckets, which hold the same rules, answer alone.
  if (!is_var && s->demod_dt_on) {
    if (s->demod_dt == NULL) {
      s->demod_dt = (FolDt *)calloc(1u, sizeof(FolDt));
    }
    if (s->demod_dt == NULL || !fol_dt_insert(s->demod_dt, lhs, slot)) {
      s->demod_dt_on = 0u;
    }
  }
  if (!is_var && cnf_idx_push(&s->idx_demod, cnf_demod_pattern_key(s, lhs), (u64)slot)) {
    return;
  }
  cnf_u32_push(&s->ueq_wc, &s->n_ueq_wc, &s->cap_ueq_wc, slot);
}

// Candidate confirmation at one subterm position: the assumption gate
// + self-rewrite guard the old naive scan checked per rule, plus the
// actual (structural + ordering) match test.  `term` is a position
// inside `c`'s own literal tree, still on the ORIGINAL (pre-rewrite)
// structure -- see cnf_demod_find_at.
// `top` (non-NULL at the top of a side of a positive equation: the
// literal index and the other side) adds cnf_demod_top_ok, as
// cnf_rewrite_lit does.
typedef struct { u32 li; Term other; } CnfDemodTop;

static Term cnf_demod_candidate(const CnfState *s, u32 slot,
                                const FolClause *c, u32 asum,
                                Term term, const CnfDemodTop *top,
                                u8 allow_nonsub, FolCt *ct) {
  u32 cid = s->ueq[slot];
  const FolClause *rule = s->clauses[cid];
  if (rule == NULL || rule == c || s->cstale[cid] || cnf_vav_record(s, cid) ||
      (s->vav_queue && s->discount && !s->cpicked[cid])) {
    return 0u;
  }
  if (!cnf_aset_subset(s, s->cassume[cid], asum)) {
    if (!allow_nonsub || !s->avatar_on || !cnf_aset_active(s, s->cassume[cid])) {
      return 0u;
    }
  }
  if (ct != NULL && !fol_ct_bind(ct)) {
    return 0u;
  }
  cnf_rw_rule(s, slot);
  Term hit = ct == NULL
           ? cnf_rewrite_try_at(s, term, s->ueq_lhs[slot], s->ueq_rhs[slot])
           : cnf_rewrite_bound(s, term, s->ueq_lhs[slot], s->ueq_rhs[slot], &ct->subst);
  cnf_rw_rule_end();
  if (hit == term || (top != NULL && !cnf_demod_top_ok(s, c, top->li, top->other,
                                                        term, hit, s->ueq_lhs[slot]))) {
    return 0u;
  }
  return hit;
}

static u32 cnf_demod_find_in_bucket(const CnfState *s, u64 key, u64 mask,
                                    Term term, const FolClause *c, u32 asum,
                                    u32 bound, const CnfDemodTop *top,
                                    u8 allow_nonsub) {
  const FolIdxBucket *b = cnf_idx_bucket((FolIdx *)&s->idx_demod, key, 0u);
  for (u32 e = 0u; b != NULL && e < b->n; e++) {
    u32 slot = (u32)b->ents[e];
    if (slot >= bound) {
      break;
    }
    if ((s->ueq_lhs_mask[slot] & ~mask) == 0ull &&
        cnf_demod_candidate(s, slot, c, asum, term, top, allow_nonsub, NULL)) {
      return slot;
    }
  }
  return bound;
}

// Position-major existence scan: the smallest ueq-slot index whose
// rule rewrites SOME subterm of `term` (structurally + the ordering
// gate), among indices strictly below `bound` -- ~0u (or `bound`
// unchanged) when none improves on it.  `bound` is a branch-and-bound
// threshold: the caller passes in the best index already confirmed
// achievable by an ANCESTOR, an earlier SIBLING subtree, or an
// earlier LITERAL of the same clause (cnf_forward_demod threads its
// per-literal loop the same way) -- a candidate at index >= bound can
// never improve the answer, so it is skipped before even the cheap
// mask check, let alone thvm_match.  This is sound: tightening the
// starting bound only ever EXCLUDES indices that are already proven
// not to be the minimum, so the returned value is always the true
// min_{p, k < original bound} k over every position in `term`'s
// subtree, i.e. still exactly the min-min-swap value the header
// comment below derives -- branch-and-bound never changes an
// algorithm's ANSWER, only how much of the search it has to visit to
// reach it.
//
// `*mask_out` (when non-NULL) receives the bloom mask of every label
// in term's own subtree -- see ueq_lhs_mask's header comment; the
// caller (a recursive invocation one level up, or cnf_forward_demod
// at the literal root) folds it into ITS OWN mask before checking ITS
// bucket candidates, so the mask always covers the FULL subtree
// rooted at the position being tested, not just that position's
// immediate label.
//
// Visits exactly the positions cnf_rewrite_once's recursive descent
// would (root first, then every child) so it can't report a "hit" at a
// position the materializing walk would never reach.
//
// Equivalence with the old rule-major scan follows from the min-min
// swap:  min_p min_{k matches at p} k  ==  min_k [exists p: k matches
// at p].  The right side is exactly what the old "for i in 0..n_ueq,
// does ueq[i] change anything in c" loop picked (the first i whose
// cnf_demodulate_ordered call returned non-NULL); this returns the
// same index via bucket + mask + bound retrieval at each position
// instead of a linear candidate scan.  Neither the mask filter (a
// NECESSARY, never sufficient, condition -- see ueq_lhs_mask) nor the
// bound ever changes that value, so cnf_forward_demod materializing
// with the returned winning rule (cnf_demodulate_pre) reproduces the
// EXACT old fixpoint trajectory -- only the per-round search for
// "which rule wins" gets cheaper.  Past an armed deadline
// (cnf_late_tick) the scan stops where it is.
// The lowest slot below `best` whose rule rewrites `term` at its root;
// `mask` covers the labels of the whole term.
static u32 cnf_demod_find_root(const CnfState *s, Term term, u64 mask,
                               const FolClause *c, u32 asum, u32 best,
                               const CnfDemodTop *top, u8 allow_nonsub) {
  if (term_tag(term) == TAG_CTR) {
    u32 label = term_ext(term);
    u32 n = term_ctr_n(term);
    u8 rooted = cnf_demod_root_maybe(s, label);
    // The lowest slot wins, so the order of the tree's answers does not matter.
    if (rooted && s->demod_dt_on && s->demod_dt != NULL && fol_dt_begin(s->demod_dt, s->n_ueq)) {
      FolDt *d = s->demod_dt;
      fol_dt_generals(d, term, 0u);
      for (u32 h = 0u; h < d->n_hits; h++) {
        u32 slot = d->hits[h];
        if (slot < best && cnf_demod_candidate(s, slot, c, asum, term, top, allow_nonsub, NULL)) {
          best = slot;
        }
      }
      fol_dt_end(d);
      rooted = 0u;
    }
    if (rooted) {
      best = cnf_demod_find_in_bucket(s, cnf_demod_key(label), mask, term, c, asum,
                                      best, top, allow_nonsub);
    }
    for (u32 i = 0u; rooted && i < n && i < REWRITE_MAX_ARITY && best != 0u; i++) {
      Term child = term_ctr_at(term, i);
      if (term_tag(child) == TAG_CTR) {
        u64 key = cnf_demod_arg_key(label, i, term_ext(child));
        best = cnf_demod_find_in_bucket(s, key, mask, term, c, asum, best, top,
                                        allow_nonsub);
      }
    }
  }
  // Wildcard (variable-LHS) candidates have no required symbols to
  // mask-check -- they match unconditionally, at every position.
  for (u32 e = 0; e < s->n_ueq_wc; e++) {
    u32 k = s->ueq_wc[e];
    if (k >= best) {
      break;
    }
    if (cnf_demod_candidate(s, k, c, asum, term, top, allow_nonsub, NULL)) {
      best = k;
      break;
    }
  }
  return best;
}

static u32 cnf_demod_find_at_d(const CnfState *s, Term term,
                               const FolClause *c, u32 asum,
                               u32 bound, u64 *mask_out,
                               const CnfDemodTop *top, u8 allow_nonsub,
                               u32 depth) {
  u32 best = bound;
  u64 mask = 0ull;
  if (depth >= CNF_TERM_MAX_DEPTH) {
    if (mask_out != NULL) *mask_out = ~0ull;
    return best;
  }
  if (cnf_late_tick()) {
    if (mask_out != NULL) *mask_out = 0ull;
    return best;
  }
  if (term_tag(term) == TAG_CTR) {
    mask = cnf_demod_label_bit(term_ext(term));
    u32 n = term_ctr_n(term);
    for (u32 i = 0; i < n; i++) {
      u64 child_mask = 0ull;
      best = cnf_demod_find_at_d(s, term_ctr_at(term, i), c, asum,
                                 best, &child_mask, NULL, allow_nonsub,
                                 depth + 1u);
      mask |= child_mask;
    }
  }
  best = cnf_demod_find_root(s, term, mask, c, asum, best, top, allow_nonsub);
  if (mask_out != NULL) *mask_out = mask;
  return best;
}

static u32 cnf_demod_find_at(const CnfState *s, Term term,
                                const FolClause *c, u32 asum,
                                u32 bound, u64 *mask_out,
                                const CnfDemodTop *top, u8 allow_nonsub) {
  return cnf_demod_find_at_d(s, term, c, asum, bound, mask_out, top,
                             allow_nonsub, 0u);
}

// Keep the lowest matching slot across all eligible literal positions.
// Vampire Inferences/ForwardDemodulation.cpp:80,109 skips predicates
// under doe before choosing a rule. The caller reclaims the scan heap.
static u32 cnf_demod_pick(const CnfState *s, const FolClause *c, u32 asum, u8 ns) {
  u32 best = ~0u;
  if (s->fd_mode >= 2u) {
    return best;
  }
  for (u32 li = 0; li < c->n_lits; li++) {
    Term a = c->lits[li].atom;
    if (s->doe && !fol_atom_is_eq(a)) {
      continue;
    }
    if (!cnf_demod_checks_top(s, c->lits[li])) {
      u32 na = (term_tag(a) == TAG_CTR) ? term_ctr_n(a) : 0u;
      for (u32 k = 0; k < na; k++) {
        best = cnf_demod_find_at(s, term_ctr_at(a, k), c, asum, best, NULL, NULL, ns);
      }
      continue;
    }
    for (u32 k = 0; k < 2u; k++) {
      CnfDemodTop top = { li, term_ctr_at(a, 1u - k) };
      best = cnf_demod_find_at(s, term_ctr_at(a, k), c, asum, best, NULL, &top, ns);
    }
  }
  return best;
}

// Forward demodulation: normalize `*pc` against every unit positive
// equality in the rewrite index.  Iterates to a fixpoint
// bounded by CNF_DEMOD_BUDGET steps -- without a reduction-ordering
// check, demodulation can in principle loop on cyclic rule pairs;
// with one set, well-foundedness makes the budget cap untouched.
#define CNF_DEMOD_BUDGET 16u
#define CNF_VSTEP_BUDGET 256u

static Term cnf_term_replace(Term t, Term from, Term to, u32 depth);
static void cnf_vgen_norm_lits(CnfState *s, FolClause *c);

// Vampire's forward demodulation rewrites one term a call: the first, in
// its walk of the literals, that a unit rewrites, at all its occurrences
// in that literal (ForwardDemodulation::perform,
// Inferences/ForwardDemodulation.cpp:90-215).  The walk takes a term
// before its arguments and the last argument first
// (NonVariableNonTypeIterator::next, Kernel/TermIterators.cpp:236-279);
// among the units that rewrite a term the first in the code tree's order
// wins (src/fol/ctree.c), else the oldest.  1: *found, a term
// of literal li, is rewritten by the unit in slot *slot.
static u8 cnf_vstep_find(const CnfState *s, const FolClause *c, u32 li, u32 asum, u32 *slot,
                         Term *found, Term *replacement, u8 allow_nonsub) {
  *replacement = 0u;
  Term a = c->lits[li].atom;
  if (term_tag(a) != TAG_CTR) {
    return 0u;
  }
  u8     tops = cnf_demod_checks_top(s, c->lits[li]);
  FolCt *ct   = cnf_vgen_ct(s);
  if (ct != NULL && !ct->oom && ct->entry == CT_NONE) {
    return 0u;
  }
  typedef struct {
    Term t;
    u32  pos;
  } Position;
  Position  buf[64];
  Position *stk = buf;
  u32       cap = 64u, n = 0u;
  u8        hit = 0u;
  for (u32 k = 0; k < term_ctr_n(a) && k < 64u; k++) {
    stk[n++] = (Position){ term_ctr_at(a, k), CT_NONE };
  }
  // The sides are the first n_sides pops: nothing is pushed over them
  // before they are taken.
  u32 n_sides = tops ? n : 0u;
  while (n > 0u && !hit && !cnf_late_tick()) {
    u32  at = --n;
    Term t = stk[at].t;
    u32  pos = stk[at].pos;
    u8   side = (at < n_sides);
    n_sides = side ? at : n_sides;
    if (term_tag(t) != TAG_CTR) {
      continue;
    }
    CnfDemodTop top = { li, side ? term_ctr_at(a, 1u - at) : t };
    u32 best = ~0u;
    // Depth first: the flat side stays valid until all its children
    // have been queried. Each sibling starts past the previous subtree.
    u32 child = CT_NONE;
    if (ct != NULL && !ct->oom && (pos != CT_NONE || fol_ct_begin(ct, t))) {
      if (pos != CT_NONE) {
        fol_ct_begin_at(ct, pos);
      }
      child = ct->r_tp + 1u;
      for (u32 k = fol_ct_next(ct); k != CT_NONE; k = fol_ct_next(ct)) {
        u64 mark = HEAP_NEXT, gc = gc_count(), calls = cnf_kbo_call_count();
        *replacement = cnf_demod_candidate(s, k, c, asum, t, side ? &top : NULL, allow_nonsub, ct);
        if (*replacement != 0u) {
          best = k;
          break;
        }
        cnf_reclaim(mark, gc, calls);
      }
    } else if (ct == NULL || ct->oom) {
      best = cnf_demod_find_root(s, t, cnf_demod_term_mask(t), c, asum, ~0u,
                                 side ? &top : NULL, allow_nonsub);
    }
    if (best != ~0u) {
      *slot = best;
      *found = t;
      hit = 1u;
      break;
    }
    u32 m = term_ctr_n(t);
    if (n + m > cap) {
      u32       nc = (n + m) * 2u;
      Position *ns = (Position *)malloc((size_t)nc * sizeof(Position));
      if (ns == NULL) {
        fol_lost(FOL_LOST_ALLOC);
        break;
      }
      memcpy(ns, stk, (size_t)n * sizeof(Position));
      if (stk != buf) {
        free(stk);
      }
      stk = ns;
      cap = nc;
    }
    for (u32 k = 0; k < m; k++) {
      if (child == CT_NONE) {
        stk[n++] = (Position){ term_ctr_at(t, k), CT_NONE };
      } else {
        stk[n++] = (Position){ ct->ft[child].t, child };
        child += ct->ft[child].size;
      }
    }
  }
  if (stk != buf) {
    free(stk);
  }
  return hit;
}

// c with the atom of literal li replaced. Vampire puts that literal first
// (Inferences/ForwardDemodulation.cpp:161-172, BackwardDemodulation.cpp:143-156),
// and so does a lane that follows its queue; the others leave it in place.
static FolClause *cnf_rewritten(const CnfState *s, const FolClause *c, u32 li, Term atom) {
  FolClause *d = fol_clause_new(c->n_lits);
  if (d == NULL) {
    return NULL;
  }
  u32 at = s->vav_queue ? 0u : li;
  d->lits[at] = (FolLit){ .atom = atom, .sign = c->lits[li].sign };
  for (u32 k = 0u, n = 0u; k < c->n_lits; k++) {
    if (k != li) {
      n += (n == at);
      d->lits[n++] = c->lits[k];
    }
  }
  return d;
}

// One step of Vampire's forward demodulation on c: the rewritten clause,
// its rule's slot in *slot, or NULL.
static FolClause *cnf_vstep_ex(CnfState *s, const FolClause *c, u32 asum, u32 *slot,
                              u8 allow_nonsub) {
  if (s->fd_mode >= 2u) {
    return NULL;
  }
  for (u32 li = 0; li < c->n_lits; li++) {
    Term a = c->lits[li].atom;
    if (s->doe && !fol_atom_is_eq(a)) {
      continue;
    }
    u64  mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    Term t = 0u, hit = 0u;
    u8 any = cnf_vstep_find(s, c, li, asum, slot, &t, &hit, allow_nonsub);
    if (hit == 0u || g_cnf_late) {
      cnf_reclaim(mark, gc_snap, kbo_snap);
    }
    if (g_cnf_late) {
      return NULL;
    }
    if (!any) {
      continue;
    }
    cnf_rw_rule(s, *slot);
    // The bucket fallback probes multiple rules before choosing a slot.
    if (hit == 0u) {
      hit = cnf_rewrite_try_at(s, t, s->ueq_lhs[*slot], s->ueq_rhs[*slot]);
    }
    cnf_rw_rule_end();
    FolClause *d = (hit != t) ? cnf_rewritten(s, c, li, cnf_term_replace(a, t, hit, 0u)) : NULL;
    if (d == NULL) {
      return NULL;
    }
    cnf_settle_vars(s, d);
    cnf_vgen_norm_lits(s, d);
    return d;
  }
  return NULL;
}

// The step on a clause under assumptions asum.  Under vav_queue none when
// the first rule needs others: c then waits parked for them
// (cnf_consider_ready).
static FolClause *cnf_vstep(CnfState *s, const FolClause *c, u32 asum, u32 *slot) {
  u8 more = s->vav_queue && s->vav_on && s->avatar_on && s->n_guards;
  FolClause *d = cnf_vstep_ex(s, c, asum, slot, more);
  if (d != NULL && more && !cnf_aset_subset(s, s->cassume[s->ueq[*slot]], asum)) {
    fol_clause_free(d);
    return NULL;
  }
  return d;
}

static u32 cnf_forward_demod(CnfState *s, FolClause **pc,
                             u32 asum) {
  if (s->retain_dead) {
    // A previous conclusion's steps never reached the store (dropped
    // as redundant): discard them.  A queued clause's earlier turns
    // took steps of its own.
    cnf_fd_clear_pending(s);
    if (pc != NULL) {
      cnf_vgen_fd_restore(s, *pc);
      if (s->status == ATP_ABORTED) {
        return 0u;
      }
    }
  }
  if (pc == NULL || *pc == NULL) return 0u;
  FolClause *c = *pc;
  u32 steps = 0u;
  u32 budget = (s->vgen != NULL) ? CNF_VSTEP_BUDGET : CNF_DEMOD_BUDGET;
  for (u32 iter = 0; iter < budget; iter++) {
    if (s->vgen != NULL) {
      u32        best = ~0u;
      FolClause *d = cnf_vstep(s, c, asum, &best);
      if (d == NULL) {
        break;
      }
      cnf_trace_new(s, d, FOL_INF_DEMOD, s->ueq[best], FOL_NO_PARENT, FOL_NO_PARENT);
      cnf_vgen_goal_add(s, s->ueq[best]);
      if (s->retain_dead) {
        if (!cnf_fd_pend_push(s, c, s->ueq[best])) {
          *pc = d;
          return steps;
        }
      } else {
        fol_clause_free(c);
      }
      c = d;
      steps++;
      continue;
    }
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    u32 best = cnf_demod_pick(s, c, asum, 0u);
    if (g_cnf_late) {
      cnf_reclaim(mark, gc_snap, kbo_snap);
      break;   // the deadline passed mid-scan: the caller aborts the step
    }
    // Phase-A's own matches are scratch (a yes/no existence probe,
    // not a kept term -- cnf_demodulate_pre below re-derives the
    // actual substitution independently), so roll back
    // unconditionally before materializing: a pure bump arena makes
    // "one rollback after the whole scan" and "a rollback after every
    // rejected candidate" (the old per-rule loop's discipline)
    // equivalent -- HEAP_NEXT only ever needs to return to where it
    // was before this round's search began.
    cnf_reclaim(mark, gc_snap, kbo_snap);
    if (best == ~0u) break;
    cnf_rw_rule(s, best);
    FolClause *d = cnf_demodulate_pre(s, s->ueq_lhs[best], s->ueq_rhs[best], c);
    cnf_rw_rule_end();
    if (d == NULL) break;   // unreachable: Phase A already confirmed a hit
    if (s->retain_dead) {
      if (!cnf_fd_pend_push(s, c, s->ueq[best])) {
        *pc = d;
        return steps;
      }
    } else {
      fol_clause_free(c);
    }
    c = d;
    steps++;
    // An unorientable rule's RHS can inject renamed-range variable
    // ids; keep the working clause canonical.
    cnf_settle_vars(s, c);
  }
  *pc = c;
  if (s->retain_dead && s->fd_pend.n > 0u) s->fd_pend_final = c;
  return steps;
}

// Forward ground joinability (Vampire fgj=on): check if a positive equality
// s = t with k <= 3 distinct variables is joinable under active unit equalities
// across all k! ground variable orderings (using strictly-ordered fresh ground
// terms c < u(c) < u(u(c)) and only preordered or variable-multiset-balanced
// active equalities so ordering is independent of term weights).
#define CNF_FGJ_CONST_LAB 0x7FFFE0u
#define CNF_FGJ_WRAP_LAB  0x7FFFE1u

static u8 cnf_fgj_collect_vars(Term t, u32 *vars, u32 *nv, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) return 0u;
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0u; i < *nv; i++) {
      if (vars[i] == id) return 1u;
    }
    if (*nv >= 3u) return 0u;
    vars[(*nv)++] = id;
    return 1u;
  }
  if (term_tag(t) != TAG_CTR) return 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (!cnf_fgj_collect_vars(term_ctr_at(t, i), vars, nv, depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static Term cnf_fgj_subst(Term t, const u32 *vars, const Term *vals, u32 nv, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) return t;
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0u; i < nv; i++) {
      if (vars[i] == id) return vals[i];
    }
    return t;
  }
  if (term_tag(t) != TAG_CTR) return t;
  u32 n = term_ctr_n(t);
  if (n == 0u) return t;
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  u8 changed = 0u;
  for (u32 i = 0u; i < n; i++) {
    Term orig = term_ctr_at(t, i);
    kids[i] = cnf_fgj_subst(orig, vars, vals, nv, depth + 1u);
    if (kids[i] != orig) changed = 1u;
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  term_kids_release(kids, stk);
  return r;
}

static void cnf_fgj_count_vars(Term t, u32 *ids, u32 *cnts, u32 *n, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH || *n > 16u) return;
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0u; i < *n; i++) {
      if (ids[i] == id) { cnts[i]++; return; }
    }
    if (*n < 16u) {
      ids[*n] = id;
      cnts[*n] = 1u;
    }
    (*n)++;
    return;
  }
  if (term_tag(t) != TAG_CTR) return;
  u32 ar = term_ctr_n(t);
  for (u32 i = 0u; i < ar; i++) {
    cnf_fgj_count_vars(term_ctr_at(t, i), ids, cnts, n, depth + 1u);
  }
}

static u8 cnf_fgj_rule_safe(const CnfState *s, Term l, Term r) {
  if (cnf_compare(s, l, r) == KBO_GT) {
    return 1u;
  }
  u32 li[16], lc[16], ln = 0u;
  u32 ri[16], rc[16], rn = 0u;
  cnf_fgj_count_vars(l, li, lc, &ln, 0u);
  cnf_fgj_count_vars(r, ri, rc, &rn, 0u);
  if (ln > 16u || rn > 16u || ln != rn) {
    return 0u;
  }
  for (u32 i = 0u; i < ln; i++) {
    u8 found = 0u;
    for (u32 j = 0u; j < rn; j++) {
      if (ri[j] == li[i] && rc[j] == lc[i]) {
        found = 1u;
        break;
      }
    }
    if (!found) return 0u;
  }
  return 1u;
}

static Term cnf_fgj_nf(const CnfState *s, Term t, u32 asum, const FolClause *skip) {
  for (u32 step = 0u; step < 32u && !g_cnf_late; step++) {
    u8 changed = 0u;
    for (u32 k = 0u; k < s->n_ueq && !changed; k++) {
      if (cnf_late_tick()) return t;
      u32 cid = s->ueq[k];
      const FolClause *rc = s->clauses[cid];
      if (rc == NULL || rc == skip || s->cstale[cid]) continue;
      if (!cnf_aset_subset(s, s->cassume[cid], asum)) continue;
      if (!cnf_fgj_rule_safe(s, s->ueq_lhs[k], s->ueq_rhs[k])) continue;
      Term nt = cnf_rewrite_once(s, t, s->ueq_lhs[k], s->ueq_rhs[k]);
      if (nt != t) {
        t = nt;
        changed = 1u;
      }
    }
    if (!changed) break;
  }
  return t;
}

static u8 cnf_fgj_tautology(const CnfState *s, const FolClause *c, u32 asum) {
  if (!s->fgj_on || !cnf_has_ordering(s) || c == NULL || s->n_ueq == 0u || s->n_ueq > 512u) {
    return 0u;
  }
  static const u8 PERMS[6][3] = {
    {0,1,2}, {1,0,2}, {0,2,1}, {1,2,0}, {2,0,1}, {2,1,0}
  };
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u8 hit = 0u;
  Term g0 = term_new_ctr(CNF_FGJ_CONST_LAB, NULL, 0u);
  Term g1 = term_new_ctr(CNF_FGJ_WRAP_LAB, &g0, 1u);
  Term g2 = term_new_ctr(CNF_FGJ_WRAP_LAB, &g1, 1u);
  Term gtab[3] = { g0, g1, g2 };
  for (u32 li = 0u; li < c->n_lits && !hit && !g_cnf_late; li++) {
    if (c->lits[li].sign != 0u || !fol_atom_is_eq(c->lits[li].atom)) continue;
    Term a = term_ctr_at(c->lits[li].atom, 0u);
    Term b = term_ctr_at(c->lits[li].atom, 1u);
    u32 vars[3];
    u32 nv = 0u;
    if (!cnf_fgj_collect_vars(a, vars, &nv, 0u) ||
        !cnf_fgj_collect_vars(b, vars, &nv, 0u)) {
      continue;
    }
    u32 np = (nv <= 1u) ? 1u : (nv == 2u ? 2u : 6u);
    u8 all_joined = 1u;
    for (u32 p = 0u; p < np && all_joined && !g_cnf_late; p++) {
      Term vals[3] = { gtab[PERMS[p][0]], gtab[PERMS[p][1]], gtab[PERMS[p][2]] };
      Term ga = cnf_fgj_subst(a, vars, vals, nv, 0u);
      Term gb = cnf_fgj_subst(b, vars, vals, nv, 0u);
      Term nfa = cnf_fgj_nf(s, ga, asum, c);
      Term nfb = cnf_fgj_nf(s, gb, asum, c);
      if (g_cnf_late || !kbo_eq(nfa, nfb)) {
        all_joined = 0u;
      }
    }
    if (all_joined && !g_cnf_late) {
      hit = 1u;
    }
  }
  cnf_reclaim(mark, gc_snap, kbo_snap);
  return hit;
}

// Internal: check whether `c` is subsumed by any currently-stored
// clause (every live clause is active or passive; the store covers
// both).  Used as a forward-redundancy filter on derived clauses.
// The bloom-mask + literal-count prefilters cut most candidates
// before the exponential matcher (and before its per-call literal
// renames hit the term heap).
// One stored-subsumer test, shared by the scan and bucket paths.
// `ca` is the candidate's assumption set: a stored clause under
// assumptions B subsumes only when B is a subset of ca (AVATAR gate;
// all-zero, i.e. always-true, when avatar is off).  A stored
// conditional EMPTY clause thus sweeps exactly its refuted branch.
// Clause i left the search for the SAT solver, or for a limit: only the
// proof reads it.  Under vav_queue it simplifies nothing either, as the
// component it became would fall to it on its turn.
static u8 cnf_vav_record(const CnfState *s, u32 i) {
  return s->vav_queue && s->cpicked[i] && !(s->cindexed[i] & 2u) && !s->cstale[i] && !s->cguard[i];
}

static u8 cnf_fsub_try(const CnfState *s, u32 i, const FolClause *c,
                       u64 cm, u64 cfun, u32 cpos, u32 cneg,
                       u32 cw, u32 ca,
                       u8 allow_nonsub, u32 *witness) {
  if (cnf_late_tick()) return 0u;   // past the deadline: the step aborts
  const FolClause *a = s->clauses[i];
  if (a == NULL || s->cstale[i]) return 0u;
  if (witness && s->cpicked[i] && !(s->cindexed[i] & 2u)) {
    return 0u;  // proof-only records cannot witness permanent retirement
  }
  if (s->discount && !s->cpicked[i]) return 0u;
  if ((cnf_vav_record(s, i) || (s->cindexed[i] & CNF_VAV_NONSPLIT)) && a->n_lits != 0u) {
    return 0u;
  }
  if (a->n_lits > c->n_lits) return 0u;
  u16 lc = s->clitcnt[i];
  if ((u32)(lc >> 8) > cpos || (u32)(lc & 0xffu) > cneg) return 0u;
  if (s->cweight[i] > cw) return 0u;   // substitution never shrinks
  if ((s->cmask[i] & ~cm) != 0ull) return 0u;
  if ((s->cfunmask[i] & ~cfun) != 0ull) return 0u;
  u8 is_sub = cnf_aset_subset(s, s->cassume[i], ca);
  if (!is_sub) {
    if (!allow_nonsub || !s->avatar_on || a->n_lits == 0u ||
        !cnf_aset_active(s, s->cassume[i])) {
      return 0u;
    }
  }
  if (!fol_subsumes_frozen_nv(a, c->lits, c->n_lits, s->cnvars[i])) {
    return 0u;
  }
  if (witness && is_sub) {
    *witness = i;
  }
  return is_sub ? 2u : 1u;
}

// Collect the stored clauses whose anchor literal has the given sign and may
// generalize `atom`, an equation in either orientation. NULL when none is
// stored; *ok is cleared when the tree cannot answer. A given visit sees
// each clause as the walk meets it and may end the walk, as Vampire stops
// at the first subsumer (Inferences/ForwardSubsumptionAndResolution.cpp:90-140).
static FolDt *cnf_fsub_tree_hits(const CnfState *s, Term atom, u8 sign, u8 *ok, FolDtVisit visit, void *ctx) {
  FolDt *d = s->fsub_dt[sign & 1u];
  if (d == NULL) {
    return NULL;
  }
  if (!fol_dt_begin(d, s->n)) {
    *ok = 0u;
    return NULL;
  }
  d->visit = visit;
  d->vctx  = ctx;
  fol_dt_generals(d, atom, 0u);
  if (!d->stop && g_fol_eq_sym && fol_atom_is_eq(atom) && term_ctr_n(atom) == 2u) {
    fol_dt_generals(d, atom, 1u);
  }
  d->visit = NULL;
  return d;
}

typedef struct {
  const CnfState  *s;
  const FolClause *c;
  u64              cm, cfun;
  u32              cpos, cneg, cw, ca;
  u32             *witness;
  u8               want_ns;
  u32              ns_id;
} CnfFsubVisit;

static u8 cnf_fsub_visit(void *ctx, u32 cid) {
  CnfFsubVisit *v = (CnfFsubVisit *)ctx;
  u8 r = cnf_fsub_try(v->s, cid, v->c, v->cm, v->cfun, v->cpos, v->cneg, v->cw, v->ca, v->want_ns,
                      v->witness);
  if (r == 1u) {
    v->ns_id   = cid;
    v->want_ns = 0u;
  }
  return r == 2u;
}

static u8 cnf_fsub_find(const CnfState *s, const FolClause *c,
                        u32 ca, u8 allow_nonsub, u32 *sub_id_out,
                        const CnfClauseSig *sig, u32 *witness) {
  if (c->n_lits > g_fol_lit_limit || s->fs_off) return 0u;
  CnfClauseSig own;
  if (sig == NULL) {
    cnf_clause_sig(s, c, &own);
    sig = &own;
  }
  if (cnf_vg_fs_on(s)) {
    u32 by = cnf_fs_subsumer((CnfState *)s, c, ca, allow_nonsub);
    u8  sub = by != FOL_NO_PARENT && cnf_aset_subset(s, s->cassume[by], ca);
    if (witness != NULL && sub) {
      *witness = by;
    }
    if (sub_id_out != NULL) {
      *sub_id_out = sub ? FOL_NO_PARENT : by;
    }
    return by != FOL_NO_PARENT;
  }
  u64 cm = sig->mask;
  u64 cfun = sig->funmask;
  u16 clc = sig->litcnt;
  u32 cpos = (u32)(clc >> 8), cneg = (u32)(clc & 0xffu);
  u32 cw = sig->weight;
  u8 hit = 0u;
  u8 want_ns = allow_nonsub;
  u32 ns_id = FOL_NO_PARENT;
  u8 tree_ok = s->idx_on && s->fsub_dt_on && (!allow_nonsub || s->discount);
  for (u32 i = 0u; tree_ok && i < c->n_lits && !hit; i++) {
    Term atom = c->lits[i].atom;
    if (term_tag(atom) != TAG_CTR) {
      continue;
    }
    CnfFsubVisit v = { s, c, cm, cfun, cpos, cneg, cw, ca, witness, want_ns, ns_id };
    FolDt *d = cnf_fsub_tree_hits(s, atom, c->lits[i].sign, &tree_ok, cnf_fsub_visit, &v);
    if (d == NULL) {
      continue;
    }
    hit     = d->stop;
    want_ns = v.want_ns;
    ns_id   = v.ns_id;
    fol_dt_end(d);
  }
  // Only a conditional hit needs the bucket order to choose the clause
  // that determines when the target wakes up.
  if (!hit && ns_id != FOL_NO_PARENT) {
    tree_ok = 0u;
    want_ns = 1u;
    ns_id   = FOL_NO_PARENT;
  }
  if (s->idx_on) {
    u64 keys[5u * FOL_MAX_LITS];
    u32 nkeys = 0u;
    for (u32 i = 0; !tree_ok && i < c->n_lits && !hit; i++) {
      Term atom = c->lits[i].atom;
      if (term_tag(atom) != TAG_CTR) continue;
      u8 sign = c->lits[i].sign;
      u64 a0 = cnf_idx_arg0(atom);
      u64 a1 = cnf_idx_arg1(atom);
      u64 cand[5];
      u32 ncand = cnf_idx_fsub_swapped(atom, sign, a0, a1, cand);
      if (a0 == CNF_ARG_NONE) {
        cand[ncand++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_NONE, CNF_ARG_NONE);
      } else {
        if (a0 != CNF_ARG_VAR) {
          cand[ncand++] = cnf_idx_fsub_key(atom, sign, a0, CNF_ARG_NONE);
        }
        if (a1 != CNF_ARG_NONE && a1 != CNF_ARG_VAR) {
          cand[ncand++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_VAR, a1);
        }
        cand[ncand++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_VAR,
                                         (a1 == CNF_ARG_NONE) ? CNF_ARG_NONE : CNF_ARG_VAR);
      }
      for (u32 p = 0u; p < ncand && !hit; p++) {
        u64 k = cand[p];
        u32 seen = 0u;
        while (seen < nkeys && keys[seen] != k) seen++;
        if (seen != nkeys) continue;
        keys[nkeys++] = k;
        FolIdxBucket *b = cnf_idx_bucket((FolIdx *)&s->idx_fsub, k, 0u);
        for (u32 e = 0; b != NULL && e < b->n && !hit; ) {
          u32 cid = (u32)b->ents[e];
          if (s->clauses[cid] == NULL) {
            b->ents[e] = b->ents[--b->n];
            continue;
          }
          u8 r = cnf_fsub_try(s, cid, c, cm, cfun, cpos, cneg, cw, ca, want_ns, witness);
          if (r == 2u) {
            hit = 1u;
          } else if (r == 1u) {
            ns_id = cid;
            want_ns = 0u;
          }
          e++;
        }
      }
    }
    if (ca != 0u && !hit) {
      u32 n;
      const u32 *guards = cnf_aset_list(s, ca, &n);
      for (u32 j = 0u; j < n && !hit; j++) {
        u64 key = cnf_idx_refutation_key(guards[j]);
        const FolIdxBucket *b = cnf_idx_bucket((FolIdx *)&s->idx_fsub, key, 0u);
        for (u32 e = 0u; b != NULL && e < b->n && !hit; e++) {
          u32 id = (u32)b->ents[e];
          hit = cnf_fsub_try(s, id, c, cm, cfun, cpos, cneg, cw, ca, 0u, witness) == 2u;
        }
      }
    }
    for (u32 e = 0; e < s->n_fsw && !hit; e++) {
      u32 cid = s->idx_fsub_wc[e];
      u8 r = cnf_fsub_try(s, cid, c, cm, cfun, cpos, cneg, cw, ca, want_ns, witness);
      if (r == 2u) {
        hit = 1u;
      } else if (r == 1u) {
        ns_id = cid;
        want_ns = 0u;
      }
    }
  } else {
    for (u32 i = 0; i < s->n && !hit; i++) {
      u8 r = cnf_fsub_try(s, i, c, cm, cfun, cpos, cneg, cw, ca, want_ns, witness);
      if (r == 2u) {
        hit = 1u;
      } else if (r == 1u) {
        ns_id = i;
        want_ns = 0u;
      }
    }
  }
  if (sub_id_out != NULL) {
    *sub_id_out = hit ? FOL_NO_PARENT : ns_id;
  }
  return (hit || ns_id != FOL_NO_PARENT) ? 1u : 0u;
}

static u8 cnf_is_subsumed_ex(const CnfState *s, const FolClause *c,
                             u32 ca, u8 allow_nonsub, u32 *sub_id_out,
                             const CnfClauseSig *sig) {
  return cnf_fsub_find(s, c, ca, allow_nonsub, sub_id_out, sig, NULL);
}

// Splitter.cpp:1625-1645 returns unfrozen clauses to unprocessed.
// Returning clauses are still stale. Selected clauses are picked but
// not yet active. Requesting a witness excludes both from the match.
static u8 cnf_recheck_subsumed(CnfState *s, u32 id, u8 pick) {
  CnfClauseSig sig;
  cnf_stored_sig(s, id, &sig);
  u32 side = FOL_NO_PARENT, extra = FOL_NO_PARENT;
  cnf_fsub_find(s, s->clauses[id], s->cassume[id], pick == 2u, &extra, &sig, &side);
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return pick != 0u;
  }
  if (side == FOL_NO_PARENT) {
    if (extra == FOL_NO_PARENT || !cnf_park_by(s, id, extra)) {
      return 0u;
    }
    return 1u;
  }
  cnf_retire(s, id);
  if (s->clauses[id] != NULL) {
    return 0u;
  }
  cnf_retired_by(s, id, side, FOL_NO_PARENT);
  if (cnf_vav_tracing()) {
    fprintf(stderr, "[TG] %s-subsumed: id:%u side:%u step:%u\n",
            pick ? "pick" : "thaw", id, side, s->step);
  }
  return 1u;
}

// Otter adds each generated child immediately. By selection time a later
// sibling with fewer assumptions can now subsume an earlier child.
static u8 cnf_vav_pick_subsumed(CnfState *s, u32 id) {
  if (!s->vav_pick_fs || !s->vav_on || s->avatar_on != 1u || s->discount ||
      s->fs_off || !s->cassume[id] || s->cguard[id] || !s->cpicked[id] ||
      (s->cindexed[id] & 2u) || s->cstale[id] || !cnf_is_active(s, id)) {
    return 0u;
  }
  return cnf_recheck_subsumed(s, id, s->vav_pick_fs);
}

static u8 cnf_is_subsumed(const CnfState *s, const FolClause *c,
                          u32 ca) {
  return cnf_is_subsumed_ex(s, c, ca, 0u, NULL, NULL);
}

// A subsumer can depend on extra splits: the conclusion then waits parked
// until they leave the model (Splitter.cpp:1314-1380).
static u8 cnf_new_subsumed(CnfState *s, const FolClause *c, u32 asum,
                            const CnfClauseSig *sig, u32 *extra) {
  u8  allow = s->vgen && (s->discount || s->vav_queue) && s->vav_on && s->avatar_on && s->n_guards;
  u32 witness = FOL_NO_PARENT;
  u8  hit = cnf_fsub_find(s, c, asum, allow, extra, sig, allow ? &witness : NULL);
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  return hit;
}

typedef struct {
  const FolClause *clause;
  u64              bipolar;
  u64              funmask;
  u32              n_pos;
  u32              n_neg;
  u32              weight;
  u32              assumptions;
  u8               allow_nonsub;
} CnfFsrTarget;

// Vampire Saturation/Otter.cpp:31-83 includes passive side clauses.
// A picked record that never activated can be a proof-only parent.
static inline u8 cnf_fsr_passive(const CnfState *s) {
  return s->otter_fsr && !s->discount;
}

static u32 cnf_fsr_try(CnfState *s, u32 side, const CnfFsrTarget *target) {
  if (cnf_late_tick()) {
    return FOL_MAX_LITS;
  }
  const FolClause *a = s->clauses[side];
  if (a == NULL || a == target->clause || s->cstale[side] ||
      a->n_lits > target->clause->n_lits || s->cweight[side] > target->weight) {
    return FOL_MAX_LITS;
  }
  if ((!s->cpicked[side] && !cnf_fsr_passive(s)) ||
      (s->cpicked[side] && (cnf_fsr_passive(s) || s->vav_fsr) && !(s->cindexed[side] & 2u))) {
    return FOL_MAX_LITS;
  }
  u16 lc = s->clitcnt[side];
  u32 apos = (u32)(lc >> 8), aneg = (u32)(lc & 0xffu);
  if (apos > target->n_pos + 1u || aneg > target->n_neg + 1u ||
      (apos == target->n_pos + 1u && aneg >= target->n_neg) ||
      (aneg == target->n_neg + 1u && apos >= target->n_pos)) {
    return FOL_MAX_LITS;
  }
  if ((s->cmask[side] & ~target->bipolar) != 0ull ||
      (s->cfunmask[side] & ~target->funmask) != 0ull) {
    return FOL_MAX_LITS;
  }
  if (!cnf_aset_subset(s, s->cassume[side], target->assumptions)) {
    if (!target->allow_nonsub || !s->avatar_on || !cnf_aset_active(s, s->cassume[side])) {
      return FOL_MAX_LITS;
    }
  }
  return fol_subresolve_pivot(a, target->clause->lits, target->clause->n_lits, s->cnvars[side]);
}

static u32 cnf_fsr_find(CnfState *s, CnfFsrTarget *target, u32 *pivot) {
  const FolClause *c = target->clause;
  u32 ns_side = FOL_NO_PARENT;
  u32 ns_pivot = FOL_MAX_LITS;
  if (!s->idx_on) {
    u8 passive = cnf_fsr_passive(s);
    u32 count = passive ? s->n : s->n_active;
    for (u32 i = 0; i < count && !g_cnf_late; i++) {
      u32 side = passive ? i : s->active[i];
      u32 pv = cnf_fsr_try(s, side, target);
      if (pv != FOL_MAX_LITS) {
        if (cnf_aset_subset(s, s->cassume[side], target->assumptions)) {
          *pivot = pv;
          return side;
        }
        ns_side = side;
        ns_pivot = pv;
        target->allow_nonsub = 0u;
      }
    }
    *pivot = ns_pivot;
    return ns_side;
  }
  // The first side found cuts its literal: only a unit target, which any
  // side closes, is free of the scan's order.
  u8 tree_ok = s->fsub_dt_on && c->n_lits == 1u && !target->allow_nonsub;
  for (u32 i = 0u; tree_ok && i < 2u * c->n_lits && !g_cnf_late; i++) {
    Term atom = c->lits[i / 2u].atom;
    if (term_tag(atom) != TAG_CTR) {
      continue;
    }
    FolDt *d = cnf_fsub_tree_hits(s, atom, (u8)(i & 1u), &tree_ok, NULL, NULL);
    if (d == NULL) {
      continue;
    }
    for (u32 h = 0u; h < d->n_hits; h++) {
      if (cnf_late_tick()) {
        fol_dt_end(d);
        return FOL_NO_PARENT;
      }
      u32 side = d->hits[h];
      u32 pv   = cnf_fsr_try(s, side, target);
      if (pv != FOL_MAX_LITS) {
        if (cnf_aset_subset(s, s->cassume[side], target->assumptions)) {
          fol_dt_end(d);
          *pivot = pv;
          return side;
        }
        ns_side              = side;
        ns_pivot             = pv;
        target->allow_nonsub = 0u;
      }
    }
    fol_dt_end(d);
  }
  u64 keys[10u * FOL_MAX_LITS];
  u32 nkeys = 0u;
  for (u32 i = 0; !tree_ok && i < c->n_lits && !g_cnf_late; i++) {
    Term atom = c->lits[i].atom;
    if (term_tag(atom) != TAG_CTR) {
      continue;
    }
    u64 a0 = cnf_idx_arg0(atom);
    u64 a1 = cnf_idx_arg1(atom);
    for (u8 sign = 0; sign < 2; sign++) {
      u64 cand[5];
      u32 ncand = cnf_idx_fsub_swapped(atom, sign, a0, a1, cand);
      if (a0 == CNF_ARG_NONE) {
        cand[ncand++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_NONE, CNF_ARG_NONE);
      } else {
        if (a0 != CNF_ARG_VAR) {
          cand[ncand++] = cnf_idx_fsub_key(atom, sign, a0, CNF_ARG_NONE);
        }
        if (a1 != CNF_ARG_NONE && a1 != CNF_ARG_VAR) {
          cand[ncand++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_VAR, a1);
        }
        cand[ncand++] = cnf_idx_fsub_key(atom, sign, CNF_ARG_VAR,
                                         (a1 == CNF_ARG_NONE) ? CNF_ARG_NONE : CNF_ARG_VAR);
      }
      for (u32 k = 0; k < ncand; k++) {
        u64 key = cand[k];
        u32 seen = 0u;
        while (seen < nkeys && keys[seen] != key) {
          seen++;
        }
        if (seen != nkeys) {
          continue;
        }
        keys[nkeys++] = key;
        FolIdxBucket *b = cnf_idx_bucket(&s->idx_fsub, key, 0u);
        for (u32 e = 0; b != NULL && e < b->n; ) {
          if (cnf_late_tick()) {
            return FOL_NO_PARENT;
          }
          u32 side = (u32)b->ents[e];
          if (s->clauses[side] == NULL) {
            b->ents[e] = b->ents[--b->n];
            continue;
          }
          u32 pv = cnf_fsr_try(s, side, target);
          if (pv != FOL_MAX_LITS) {
            if (cnf_aset_subset(s, s->cassume[side], target->assumptions)) {
              *pivot = pv;
              return side;
            }
            ns_side = side;
            ns_pivot = pv;
            target->allow_nonsub = 0u;
          }
          e++;
        }
      }
    }
  }
  for (u32 e = 0; e < s->n_fsw && !g_cnf_late; e++) {
    u32 side = s->idx_fsub_wc[e];
    u32 pv = cnf_fsr_try(s, side, target);
    if (pv != FOL_MAX_LITS) {
      if (cnf_aset_subset(s, s->cassume[side], target->assumptions)) {
        *pivot = pv;
        return side;
      }
      ns_side = side;
      ns_pivot = pv;
      target->allow_nonsub = 0u;
    }
  }
  *pivot = ns_pivot;
  return ns_side;
}

static FolClause *cnf_fsr_shorten_ex(CnfState *s, const FolClause *c,
                                     u32 ca, u32 *side,
                                     u8 allow_nonsub, const CnfClauseSig *sig) {
  if (c->n_lits == 0u || c->n_lits > g_fol_lit_limit ||
      (s->n_active == 0u && !cnf_fsr_passive(s))) {
    return NULL;
  }
  CnfClauseSig own;
  if (sig == NULL) {
    cnf_clause_sig(s, c, &own);
    sig = &own;
  }
  u64 bipolar = sig->mask;
  for (u32 i = 0; i < c->n_lits; i++) {
    FolLit opposite = c->lits[i];
    opposite.sign ^= 1u;
    FolClause one = {.lits = &opposite, .n_lits = 1u};
    bipolar |= cnf_mask_for(s, &one);
  }
  u16 clc = sig->litcnt;
  CnfFsrTarget target = {
    c, bipolar, sig->funmask,
    (u32)(clc >> 8), (u32)(clc & 0xffu), sig->weight, ca, allow_nonsub
  };
  u32 pivot = FOL_MAX_LITS;
  *side = cnf_vg_fs_on(s) ? cnf_fs_cutter(s, c, ca, allow_nonsub, &pivot)
                          : cnf_fsr_find(s, &target, &pivot);
  if (*side == FOL_NO_PARENT) {
    return NULL;
  }
  FolClause *d = fol_clause_new(c->n_lits - 1u);
  if (d != NULL) {
    for (u32 i = 0, j = 0; i < c->n_lits; i++) {
      if (i != pivot) {
        d->lits[j++] = c->lits[i];
      }
    }
    cnf_settle_vars(s, d);
  }
  return d;
}

static FolClause *cnf_fsr_shorten(CnfState *s, const FolClause *c,
                                  u32 ca, u32 *side,
                                  const CnfClauseSig *sig) {
  u8 allow_ns = s->vav_fsr && s->vav_on && s->avatar_on && s->n_guards;
  return cnf_fsr_shorten_ex(s, c, ca, side, allow_ns, sig);
}

static void cnf_consider(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b);

static u8 cnf_term_is_ground(Term t, u32 depth);

static u8 cnf_ground_self_less(const FolClause *c) {
  if (c->n_lits != 1u) {
    return 0u;
  }
  Term atom = c->lits[0].atom;
  const FolArSym *op = fol_ar_sym_of(atom);
  return op && op->kind == FOL_AR_K_OP && op->op == FOL_AR_LESS && op->s == FOL_AR_INT &&
         term_ctr_n(atom) == 2u && cnf_term_is_ground(atom, 0u) &&
         term_eq_struct(term_ctr_at(atom, 0u), term_ctr_at(atom, 1u));
}

static FolClause *cnf_arith_eval(const CnfState *s, const FolClause *c, u8 *taut,
                                FolInference *rule) {
  *taut = 0u;
  FolClause *pushed = s->pum ? fol_arith_push_minus(c) : NULL;
  if (pushed != NULL) {
    *rule = FOL_INF_EVAL;
    return pushed;
  }
  // Vampire's cautious evaluation waits until the clause is selected
  // (cnf_ev_cautious).
  if (s->ev_mode == FOL_EV_OFF || (s->ev_exact && s->ev_mode != 1u)) {
    *rule = FOL_INF_EVAL;
    FolClause *e = s->ev_mode != 0u ? NULL : fol_arith_evaluate(c, s->norm_ineq, taut);
    if (!*taut && e == NULL && s->canc == 1u) {
      *rule = FOL_INF_CANCEL;
      e = fol_arith_cancel(c);
    }
    return e;
  }
  if (s->norm_ineq && s->ev_mode == 0u) {
    FolClause *normalized = fol_arith_norm_ineq(c);
    if (normalized != NULL) {
      *rule = FOL_INF_NORM_INEQ;
      return normalized;
    }
  }
  // Vampire's forced evaluation is one step: what it reads and writes comes
  // before the literals it decides.
  FolClause *d = s->ev_exact && s->ev_mode == 1u ? fol_arith_polyeval(c) : NULL;
  if (d != NULL) {
    *rule = FOL_INF_POLYEVAL;
    return d;
  }
  *rule = FOL_INF_EVAL;
  d = s->ev_exact ? fol_arith_decide(c, s->ev_mode == 1u, taut) : fol_arith_simplify(c, taut);
  // A derived polynomial identity can rewrite inside an uninterpreted
  // application, e.g. -(X + -Y) = -X + Y in a difference under a sum.
  if (*taut && s->ev_keep && c->n_lits == 1u && !c->lits[0].sign) {
    Term atom = c->lits[0].atom;
    if (fol_atom_is_eq(atom) && !cnf_term_is_ground(atom, 0u) &&
        !term_eq_struct(term_ctr_at(atom, 0u), term_ctr_at(atom, 1u))) {
      *taut = 0u;
    }
  }
  if (!*taut && d == NULL && s->ev_mode == 1u) {
    // Neither operand needs an interpreted head for t < t to be false.
    if (g_fol_ar_hooks.integer_only && cnf_ground_self_less(c)) {
      *taut = c->lits[0].sign;
      return *taut ? NULL : fol_clause_new(0u);
    }
    d = s->ev_exact ? NULL : fol_arith_polyeval(c);
    if (d == NULL && s->ev_offset) {
      d = fol_ar_offset(c, s->ev_offset);
    }
    *rule = FOL_INF_POLYEVAL;
  }
  // Saturation/SaturationAlgorithm.cpp:1753-1779 runs force after evaluation.
  if (!*taut && !d && s->canc == 1u) {
    d = fol_arith_cancel(c);
    *rule = FOL_INF_CANCEL;
  }
  return d;
}

// Interpreted arithmetic on the conclusion rid of a
// demodulation: Vampire hands a backward-simplified clause to forward
// simplification again (Saturation/SaturationAlgorithm.cpp,
// backwardSimplify through addNewClause), so a numeral the rewrite put
// under an operation is evaluated (u0(2,2) = 16 once u0(2,X) = X^4).
// The evaluated clause replaces rid.
static u8 cnf_demod_arith(CnfState *s, u32 rid) {
  if (!fol_arith_on() || s->clauses[rid] == NULL) {
    return 0u;
  }
  u8 taut = 0u;
  FolInference rule;
  FolClause *e = cnf_arith_eval(s, s->clauses[rid], &taut, &rule);
  if (!taut && e == NULL) {
    return 0u;
  }
  s->cpicked[rid] = 1u;
  cnf_retire(s, rid);
  if (e != NULL) {
    cnf_settle_vars(s, e);
    cnf_consider(s, e, rule, rid, FOL_NO_PARENT);
  }
  return 1u;
}

static Term cnf_term_replace(Term t, Term from, Term to, u32 depth) {
  if (kbo_eq(t, from)) {
    return to;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u || depth >= CNF_TERM_MAX_DEPTH) {
    return t;
  }
  u32   n = term_ctr_n(t);
  Term  stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  u8    changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term orig = term_ctr_at(t, i);
    kids[i] = cnf_term_replace(orig, from, to, depth + 1u);
    changed |= (u8)(kids[i] != orig);
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  term_kids_release(kids, stk);
  return r;
}

// A queued clause's turn while others wait behind it: one rewrite
// (cnf_vstep), and the result goes back to the queue (cnf_vgen_step).
// 1 when c went there; 0 when no rewrite applies and c stays.
static u8 cnf_turn_step(CnfState *s, FolClause *c, u32 asum) {
  u32        best = ~0u;
  FolClause *d = cnf_vstep(s, c, asum, &best);
  if (d == NULL) {
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
      cnf_vgen_fd_restore(s, c);
    }
    return 0u;
  }
  cnf_trace_new(s, d, FOL_INF_DEMOD, s->ueq[best], FOL_NO_PARENT, FOL_NO_PARENT);
  if (!cnf_vgen_step(s, c, d, s->ueq[best])) {
    fol_lost(FOL_LOST_ALLOC);
  }
  return 1u;
}

// Under THVM_FOL_VGEN a replacement with a literal t != t loses it, as
// Vampire's forward simplification of every new clause does
// (TrivialInequalitiesRemovalISE, Inferences/InferenceEngine.cpp): the
// shorter clause replaces rid.
static FolClause *cnf_drop_lit_copy(const CnfState *s, const FolClause *c, u32 drop);

static void cnf_demod_reflex(CnfState *s, u32 rid) {
  FolClause *c = s->clauses[rid];
  u32        ti = (c != NULL) ? cnf_find_trivial_ineq(c) : FOL_MAX_LITS;
  if (ti == FOL_MAX_LITS) {
    return;
  }
  FolClause *d = cnf_drop_lit_copy(s, c, ti);
  if (d == NULL) {
    return;
  }
  s->cpicked[rid] = 1u;
  cnf_retire(s, rid);
  cnf_consider(s, d, FOL_INF_REFLEX, rid, FOL_NO_PARENT);
}

// Backward demodulation: when a fresh unit positive equality lands,
// re-normalize every existing clause through it.  Modified clauses
// take a fresh id (the old slot gets NULLed + deferred-free); the
// new version still passes tautology + subsumption filters.
//
// The caller snapshots s->n so demodulated derivatives are not revisited.
// Mode 2 runs forward demodulation on the replacement before storage.
// Arithmetic evaluation still follows storage to keep its own proof step.
#define CNF_BDEM_DROPPED (-1)
#define CNF_BDEM_EMPTY   (-2)

// Store d, the simplified replacement of clause i by the equation new_id.
// Returns its id, or one of the two codes above with d gone.
static i32 cnf_bdem_store(CnfState *s, u32 new_id, u32 i, FolClause *d, u32 du, u8 is_sub,
                          u8 normalized) {
  fol_clause_dedup(d);
  if (cnf_vgen_requeue_empty(s, d, FOL_INF_DEMOD, new_id, i, is_sub)) {
    return CNF_BDEM_DROPPED;
  }
  if (fol_clause_is_empty(d)) {
    cnf_empty_derived(s, d, FOL_INF_DEMOD, new_id, i);
    return CNF_BDEM_EMPTY;
  }
  u8 taut = cnf_tautology(s, d);
  if (taut && is_sub) {
    cnf_retired_by(s, i, new_id, ~0u);
  }
  i32 rid = (taut || cnf_is_subsumed(s, d, du)) ? -1
                                               : cnf_add_clause_traced(s, d, FOL_INF_DEMOD, new_id, i);
  if (rid < 0) {
    if (normalized && s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    fol_clause_free(d);
    return CNF_BDEM_DROPPED;
  }
  if (is_sub) {
    cnf_retired_by(s, i, new_id, (u32)rid);
  }
  if (!cnf_demod_arith(s, (u32)rid) && s->vgen != NULL) {
    cnf_demod_reflex(s, (u32)rid);
  }
  return rid;
}

// The clause i that the equation new_id may rewrite, or NULL; *is_sub
// says whether i holds all of new_id's assumptions.
static FolClause *cnf_bdem_target(CnfState *s, u32 new_id, u32 i, u8 *is_sub) {
  if (i == new_id) return NULL;
  FolClause *old = s->clauses[i];
  if (old == NULL || s->cstale[i] || cnf_vav_record(s, i)) return NULL;
  if (s->vav_queue && !cnf_is_active(s, i)) {
    return NULL;   // no index holds a component the model leaves out
  }
  if (s->discount && !s->cpicked[i]) return NULL;
  *is_sub = cnf_aset_subset(s, s->cassume[new_id], s->cassume[i]);
  if (!*is_sub) {
    if (!s->avatar_on || !cnf_is_active(s, new_id) || !cnf_is_active(s, i)) {
      return NULL;
    }
  }
  return old;
}

static void cnf_bdem_replace(CnfState *s, u32 new_id, u32 i, FolClause *old, FolClause *d,
                             u8 is_sub, u32 n_before, u64 mark, u64 gc_snap, u64 kbo_snap);

static void cnf_bdem_try(CnfState *s, u32 new_id, u32 dirs,
                         const Term lhs[2], const Term rhs[2], u32 i) {
  u8         is_sub;
  FolClause *old = cnf_bdem_target(s, new_id, i, &is_sub);
  if (old == NULL) {
    return;
  }
  u32 n_before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause *d = (dirs & 1u) ? cnf_demodulate_pre(s, lhs[0], rhs[0], old) : NULL;
  if (d == NULL && (dirs & 2u)) d = cnf_demodulate_pre(s, lhs[1], rhs[1], old);
  if (d == NULL) { cnf_reclaim(mark, gc_snap, kbo_snap); return; }
  cnf_bdem_replace(s, new_id, i, old, d, is_sub, n_before, mark, gc_snap, kbo_snap);
}

// Vampire's backward demodulation rewrites one term of a target, at its
// occurrences in one literal (BackwardDemodulation::ResultFn,
// Inferences/BackwardDemodulation.cpp:86-160): the term t of literal li
// of clause i, by lhs -> rhs of the equation new_id.
static void cnf_bdem_at(CnfState *s, u32 new_id, Term lhs, Term rhs, u32 i, u32 li, Term t) {
  u8         is_sub;
  FolClause *old = cnf_bdem_target(s, new_id, i, &is_sub);
  if (old == NULL || li >= old->n_lits) {
    return;
  }
  u32 n_before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  Term a = old->lits[li].atom;
  Term hit = cnf_rewrite_try_at(s, t, lhs, rhs);
  for (u32 k = 0; k < 2u && hit != t && cnf_demod_checks_top(s, old->lits[li]); k++) {
    if (kbo_eq(term_ctr_at(a, k), t) &&
        !cnf_demod_top_ok(s, old, li, term_ctr_at(a, 1u - k), t, hit, lhs)) {
      hit = t;
    }
  }
  FolClause *d = (hit != t) ? cnf_rewritten(s, old, li, cnf_term_replace(a, t, hit, 0u)) : NULL;
  if (d == NULL) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  cnf_bdem_replace(s, new_id, i, old, d, is_sub, n_before, mark, gc_snap, kbo_snap);
}

// The replacement d takes the place of the target `old` (clause i).
static void cnf_bdem_replace(CnfState *s, u32 new_id, u32 i, FolClause *old, FolClause *d,
                             u8 is_sub, u32 n_before, u64 mark, u64 gc_snap, u64 kbo_snap) {
  cnf_settle_vars(s, d);
  cnf_trace_new(s, d, FOL_INF_DEMOD, new_id, i, FOL_NO_PARENT);
  u32 du = cnf_aset_union(s, s->cassume[new_id], s->cassume[i]);
  if (du == ~0u) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }

  if (is_sub) {
    // Clobber the old slot; defer free (or retain as a corpse so a
    // proof emitter can still print the cited parent).
    if (s->vgen != NULL) cnf_vgen_on_retire(s, i);
    s->clauses[i] = NULL;
    if (s->retain_dead) {
      s->corpse[i] = old;
    } else {
      if (s->n_deferred >= s->cap_deferred) {
        cnf_grow(&s->cap_deferred, (u8 **)&s->deferred_free, sizeof(FolClause *));
      }
      if (s->n_deferred < s->cap_deferred) {
        s->deferred_free[s->n_deferred++] = old;
      } else {
        s->clauses[i] = old;
        fol_clause_free(d);
        cnf_reclaim(mark, gc_snap, kbo_snap);
        return;
      }
    }
  } else if (!cnf_park_by(s, i, new_id)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }

  // Vampire SaturationAlgorithm.cpp:993-1019,1183-1201 sends the
  // replacement through forward simplification after removing the old
  // target. Use its combined assumptions and keep each rewrite for replay.
  u8 normalize = s->otter_fd == 2u && !s->discount && s->fd_mode < 2u;
  if ((s->otter_fd == 2u || s->discount) &&
      cnf_vgen_requeue(s, d, FOL_INF_DEMOD, new_id, i, is_sub)) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  if (normalize) {
    (void)cnf_forward_demod(s, &d, du);
    if (g_cnf_late || s->status == ATP_ABORTED) {
      s->status = ATP_ABORTED;
      if (s->retain_dead) {
        cnf_fd_clear_pending(s);
      }
      fol_clause_free(d);
      cnf_reclaim(mark, gc_snap, kbo_snap);
      return;
    }
  }
  i32 rid = cnf_bdem_store(s, new_id, i, d, du, is_sub, normalize);
  if (rid == CNF_BDEM_EMPTY) {
    if (s->status != ATP_RUNNING) {
      return;
    }
    cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);
  } else if (rid == CNF_BDEM_DROPPED) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
  }
}

// Pick the smallest idx_bdem bucket that is a necessary condition for lhs to
// match a target subterm; returns 0 when a required bucket is empty (no hit).
static u64 cnf_bdem_best_key(CnfState *s, Term lhs, u64 *required) {
  u32 label = term_ext(lhs);
  u64 best_key = cnf_demod_key(label);
  const FolIdxBucket *b0 = cnf_idx_bucket(&s->idx_bdem, best_key, 0u);
  if (b0 == NULL) return 0ull;
  u32 best_n = b0->n;
  u32 n = term_ctr_n(lhs);
  for (u32 i = 0u; i < n && i < 4u; i++) {
    Term child = term_ctr_at(lhs, i);
    if (term_tag(child) == TAG_CTR) {
      u64 k = cnf_demod_arg_key(label, i, term_ext(child));
      const FolIdxBucket *bi = cnf_idx_bucket(&s->idx_bdem, k, 0u);
      if (bi == NULL) return 0ull;
      if (bi->n < best_n) {
        best_n = bi->n;
        best_key = k;
      }
    }
  }
  cnf_term_sig_d(lhs, 1u, required);
  return best_key;
}

// Two directions can share a bucket but require different subterms.
static u32 cnf_bdem_possible(u32 dirs, const u64 required[2], u64 have) {
  if (required[0] & ~have) {
    dirs &= ~1u;
  }
  if (required[1] & ~have) {
    dirs &= ~2u;
  }
  return dirs;
}

// Mark the clauses below `n_snap` that may hold an instance of a left side.
// Returns 0 when the tree is off or busy, and then nothing is filtered.
static u8 cnf_bdem_tree_begin(CnfState *s, u32 dirs, const Term lhs[2], u32 n_snap) {
  if (!s->bdem_dt_on || s->bdem_dt == NULL || !fol_dt_begin(s->bdem_dt, n_snap)) {
    return 0u;
  }
  for (u32 k = 0u; k < 2u; k++) {
    if (dirs & (1u << k)) {
      fol_dt_instances(s->bdem_dt, lhs[k], (u8)(1u << k));
    }
  }
  return 1u;
}

// One rule can simplify much of the passive set before the next
// per-clause poll. Abort the search rather than skipping a suffix.
fn u8 cnf_scan_running(CnfState *s) {
  if (s->status == ATP_RUNNING && cnf_late_tick()) {
    s->status = ATP_ABORTED;
  }
  return s->status == ATP_RUNNING;
}

static void cnf_backward_demod_once(CnfState *s, u32 new_id) {
  FolClause *rule = s->clauses[new_id];
  if (rule == NULL) return;
  if (rule->n_lits != 1u || rule->lits[0].sign != 0u) return;
  if (!fol_atom_is_eq(rule->lits[0].atom)) return;
  // Backward and forward modes can admit different directions. Prepare
  // the backward rule once for all targets, independently of the index.
  Term eq_atom = rule->lits[0].atom;
  KboCmp eqo;
  u32 dirs = cnf_ueq_dirs_id(s, new_id, s->bd_mode, &eqo);
  if (dirs == 0u) return;
  if (s->otter_fd == 2u && !s->discount) {
    cnf_otter_sync(s);
  }
  if (cnf_vgen_bdem(s, new_id, dirs)) {
    return;
  }
  Term lhs[2], rhs[2];
  for (u32 k = 0; k < 2u; k++) {
    lhs[k] = thvm_rename_vars(term_ctr_at(eq_atom, k), FOL_RENAME_OFFSET);
    rhs[k] = thvm_rename_vars(term_ctr_at(eq_atom, 1u - k), FOL_RENAME_OFFSET);
  }
  u32 n_snap = s->n;
  u8 use_idx = s->idx_on;
  if (use_idx && (dirs & 1u) && term_tag(lhs[0]) != TAG_CTR) use_idx = 0u;
  if (use_idx && (dirs & 2u) && term_tag(lhs[1]) != TAG_CTR) use_idx = 0u;
  if (use_idx) {
    u64 keys[2] = { 0ull, 0ull };
    u64 required[2] = { 0ull, 0ull };
    for (u32 k = 0u; k < 2u; k++) {
      if (dirs & (1u << k)) {
        keys[k] = cnf_bdem_best_key(s, lhs[k], &required[k]);
      }
    }
    u8 same_key = (dirs == 3u && keys[0] != 0ull && keys[0] == keys[1]);
    u8 tree = cnf_bdem_tree_begin(s, dirs, lhs, n_snap);
    for (u32 pass = 0u; pass < 2u && s->status == ATP_RUNNING; pass++) {
      u32 pdir = same_key ? 3u : (1u << pass);
      if ((dirs & pdir) == 0u) continue;
      if (same_key && pass > 0u) break;
      u64 key = keys[pass];
      if (key == 0ull) continue;
      const FolIdxBucket *b = cnf_idx_bucket(&s->idx_bdem, key, 0u);
      if (b == NULL) continue;
      u32 bn = b->n;
      for (u32 bi = 0u; bi < bn && cnf_scan_running(s); bi++) {
        if (s->avatar_on && !cnf_is_active(s, new_id)) {
          break;
        }
        u32 i = (u32)b->ents[bi];
        if (i >= n_snap) continue;
        u32 possible = cnf_bdem_possible(pdir, required, s->cfunmask[i]);
        if (tree) {
          possible &= fol_dt_marked(s->bdem_dt, i);
        }
        if (!possible) {
          continue;
        }
        u32 n0 = s->n;
        cnf_bdem_try(s, new_id, possible, lhs, rhs, i);
        if (s->n != n0) {
          if (!s->idx_on) {
            break;
          }
          b = cnf_idx_bucket(&s->idx_bdem, key, 0u);
          if (b == NULL || bn > b->n) {
            break;
          }
        }
      }
    }
    if (tree) {
      fol_dt_end(s->bdem_dt);
    }
    return;
  }
  for (u32 i = 0; i < n_snap && cnf_scan_running(s); i++) {
    if (s->avatar_on && !cnf_is_active(s, new_id)) {
      break;
    }
    cnf_bdem_try(s, new_id, dirs, lhs, rhs, i);
  }
}

static void cnf_backward_demod(CnfState *s, u32 new_id) {
  u32 first = s->n;
  cnf_backward_demod_once(s, new_id);
  if (s->otter_fd != 2u || s->discount || s->fd_mode >= 2u) {
    return;
  }
  // Vampire Otter.cpp:64-69 calls backwardSimplify on each retained
  // replacement too. Drain generations in store order without recursion.
  // At the bound, remaining clauses stay queued for ordinary selection.
  for (u32 pass = 0u; first < s->n && pass < CNF_DEMOD_BUDGET; pass++) {
    u32 end = s->n;
    for (; first < end && s->status == ATP_RUNNING; first++) {
      if (cnf_late_tick()) {
        s->status = ATP_ABORTED;
        return;
      }
      if (s->trace[first].rule == FOL_INF_DEMOD && !s->cpicked[first] &&
          !s->cstale[first] && s->clauses[first] && cnf_is_active(s, first)) {
        cnf_backward_demod_once(s, first);
      }
    }
    if (s->status != ATP_RUNNING) {
      return;
    }
  }
}

// Backward subsumption: a freshly-added clause may subsume some
// older active/passive ones, making them redundant.  We mark them
// for removal by NULLing the slot in `clauses[]` immediately and
// pushing the FolClause* to a deferred-free queue.  Concurrent
// inference loops that captured a clause pointer at entry stay
// safe; the actual `free` happens at end-of-step.
// Clause i leaves, subsumed by new_id: for good, or while the assumptions
// of new_id that it does not share hold.
static void cnf_bsub_remove(CnfState *s, u32 new_id, u32 i) {
  if (cnf_aset_subset(s, s->cassume[new_id], s->cassume[i])) {
    cnf_retire(s, i);
    cnf_retired_by(s, i, new_id, ~0u);
  } else {
    cnf_park_by(s, i, new_id);
  }
}

// One backward-subsumption target test + removal, shared by the scan
// and bucket paths.
static void cnf_bsub_try(CnfState *s, u32 new_id, const FolClause *new_c,
                         u64 nm, u32 i) {
  if (i == new_id) return;
  FolClause *old = s->clauses[i];
  if (old == NULL || s->cstale[i] || cnf_vav_record(s, i)) return;
  if (s->vav_queue && !cnf_is_active(s, i)) return;
  if (s->discount && !s->cpicked[i]) return;
  if (new_c->n_lits > old->n_lits) return;
  if (s->cweight[new_id] > s->cweight[i]) return;
  if ((nm & ~s->cmask[i]) != 0ull) return;
  if ((s->cfunmask[new_id] & ~s->cfunmask[i]) != 0ull) return;
  u16 nlc = s->clitcnt[new_id], olc = s->clitcnt[i];
  if ((nlc >> 8) > (olc >> 8) || (nlc & 0xffu) > (olc & 0xffu)) return;
  u8 is_sub = cnf_aset_subset(s, s->cassume[new_id], s->cassume[i]);
  if (!is_sub) {
    if (!s->avatar_on || new_c->n_lits == 0u || (!s->cpicked[new_id] && !s->vav_queue) ||
        !cnf_is_active(s, new_id) || !cnf_is_active(s, i)) {
      return;
    }
  }
  if (fol_subsumes_frozen_nv(new_c, old->lits, old->n_lits, s->cnvars[new_id])) {
    cnf_bsub_remove(s, new_id, i);
  }
}

// Remove stored clause i as redundant: its slot goes NULL at once (the
// inference loops skip NULL slots), its memory at the end of the step,
// or into corpse[] when a proof may still cite it.
static void cnf_retire(CnfState *s, u32 i) {
  if (s->vgen != NULL) cnf_vgen_on_retire(s, i);
  FolClause *old = s->clauses[i];
  s->clauses[i] = NULL;
  if (s->retain_dead) {
    s->corpse[i] = old;
    return;
  }
  if (s->n_deferred >= s->cap_deferred) {
    cnf_grow(&s->cap_deferred, (u8 **)&s->deferred_free, sizeof(FolClause *));
  }
  if (s->n_deferred < s->cap_deferred) {
    s->deferred_free[s->n_deferred++] = old;
  } else {
    // Couldn't grow -- last resort, leak the clause (rather than
    // free it and risk a dangling pointer).  cnf_free will sweep.
    // Pin to clauses[] so it gets freed by cnf_free.
    s->clauses[i] = old;
  }
}

// --- single-step wall self-abort ---------------------------------------
// A single cnf_step can spend seconds inside ONE clause's backward-
// subsumption sweep (NP-hard multiset matching over a large active set)
// or across the many conclusions one given generates -- so the FOF pre-
// pass caller's between-steps wall poll (thvm_atp_cli.c) is not enough:
// one monster step overruns the slice wall with no SZS line (the 240s
// FOF NoOutput class; GEO340 burned 45s+ in one step's subsumption
// loop).  Mirror the engine's g_atp_lpo_wall_deadline_us -- a file-local
// absolute deadline the hot loops poll -- and trip s->status = ATP_ABORTED
// when it fires so cnf_step returns promptly.  Zero (default) = disarmed,
// so cnf_run and every non-pre-pass caller are byte-for-byte unaffected.
static u64 g_cnf_wall_deadline_us = 0u;
static u32 g_cnf_wall_tick = 0u;

fn void cnf_set_wall_deadline(double seconds_from_now) {
  g_cnf_late = 0u;
  if (seconds_from_now <= 0.0) { g_cnf_wall_deadline_us = 0u; return; }
  u64 now = atp_now_us();
  if (now == 0u) return;   // clock unavailable: leave the deadline off
  g_cnf_wall_deadline_us = now + (u64)(seconds_from_now * 1e6);
}

// The same self-abort against a WORK budget (atp_work_peek_us: process
// CPU, or the instruction count under --work-clock=instr): a caller that
// budgets the saturation in work time (the FOF pre-pass guard) stops it
// inside a step at the same point of the search whatever else shares
// the machine; its wall deadline above stays the hard stop.  Zero
// disarms.
static u64 g_cnf_work_deadline_us = 0u;
static u32 g_cnf_work_tick = 0u;

fn void cnf_set_work_deadline(double seconds_from_now) {
  g_cnf_late = 0u;
  g_cnf_work_tick = 0u;
  if (seconds_from_now <= 0.0) {
    g_cnf_work_deadline_us = 0u;
    return;
  }
  g_cnf_work_deadline_us = atp_work_peek_us() + (u64)(seconds_from_now * 1e6);
}

// The work clock is read on one poll in 64: a CPU-clock read is a
// syscall (~1 us on the reference pods; the wall clock's vDSO read
// ~25 ns), and the in-step polls come every few microseconds of
// subsumption -- one read per poll cost SWX223+1's fof-wall pre-pass
// 3.0M reads in 32 s of CPU.  The work deadline is a budget, not the
// kill, and a poll count keeps its stop point a function of the work
// under --work-clock=instr.
#ifdef THVM_TPTP_PORTFOLIO
static int (*g_embedded_cnf_abort)(void);
#endif

static inline int cnf_wall_fired(void) {
#ifdef THVM_TPTP_PORTFOLIO
  if (g_embedded_cnf_abort != NULL && g_embedded_cnf_abort()) {
    return 1;
  }
#endif
  if (g_cnf_wall_deadline_us != 0u) {
    u64 now = atp_now_us();
    if (now != 0u && now >= g_cnf_wall_deadline_us) {
      return 1;
    }
  }
  if (g_cnf_work_deadline_us == 0u || (++g_cnf_work_tick & 0x3fu) != 0u) {
    return 0;
  }
  return atp_work_peek_us() >= g_cnf_work_deadline_us;
}

// The deadline inside one conclusion's simplification scans: forward
// demodulation and forward subsumption over huge terms outran the
// per-conclusion poll for minutes (SWV536-1.010, SWV546-1.010: the
// fallback pre-pass stuck in one cnf_consider).  Set once a deadline
// fires mid-scan; the scans stop and cnf_consider aborts the step.
// Cleared whenever a deadline is armed or disarmed.
static u32 g_cnf_late_tick = 0u;

static inline int cnf_late_tick(void) {
  if (!g_cnf_late && (++g_cnf_late_tick & 0xffu) == 0u && cnf_wall_fired()) {
    g_cnf_late = 1u;
  }
  return g_cnf_late;
}

static void cnf_backward_subsume(CnfState *s, u32 new_id) {
  const FolClause *new_c = s->clauses[new_id];
  // An empty clause still sweeps its refuted AVATAR branch.
  if (new_c == NULL || (s->bs_unit && new_c->n_lits > (s->fs_off ? 0u : 1u))) {
    return;
  }
  u64 nm = s->cmask[new_id];
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  // Bucket retrieval: any clause new_c subsumes contains a literal
  // carrying new_c's first literal's key (substitution preserves a
  // CTR root and the sign, and the target literal it maps onto is
  // concrete -- frozen target variables never match a pattern CTR).
  // A CTR arg0 on the pattern pins the target literal's fine key;
  // a VAR arg0 falls back to the coarse (label, sign) family.
  // Entries append in id order, so the removal walk matches the full
  // 0..n scan on a candidate superset.  A non-CTR first literal can
  // map anywhere -- full scan for those rare patterns (an empty
  // clause never reaches here: PROVED first).
  if (s->idx_on && new_c->n_lits > 0u &&
      term_tag(new_c->lits[0].atom) == TAG_CTR) {
    Term p0 = new_c->lits[0].atom;
    u8 sgn = new_c->lits[0].sign;
    u64 a0 = cnf_idx_arg0(p0), a1 = a0;
    if (g_fol_eq_sym && fol_atom_is_eq(p0)) {
      a1 = cnf_idx_arg1(p0);   // a target can hold the equation turned around
      a0 = (a1 == CNF_ARG_VAR) ? a1 : a0;
    }
    for (u32 pass = 0u; pass < (a0 != CNF_ARG_VAR && a1 != a0 ? 2u : 1u); pass++) {
      const FolIdxBucket *b = (a0 == CNF_ARG_VAR)
          ? cnf_idx_bucket(&s->idx_bsub, cnf_idx_key(p0, sgn), 0u)
          : cnf_idx_bucket(&s->idx_bsub_f, cnf_idx_fine_key(p0, sgn, pass ? a1 : a0), 0u);
      for (u32 e = 0; b != NULL && e < b->n; e++) {
        if (g_cnf_late || ((e & 0x7f) == 0 && cnf_wall_fired())) { s->status = ATP_ABORTED; return; }
        cnf_bsub_try(s, new_id, new_c, nm, (u32)b->ents[e]);
      }
    }
  } else {
    for (u32 i = 0; i < s->n; i++) {
      if (g_cnf_late || ((i & 0x7f) == 0 && cnf_wall_fired())) { s->status = ATP_ABORTED; return; }
      cnf_bsub_try(s, new_id, new_c, nm, i);
    }
  }
  // Subsumption scratch (per-candidate renames) retains nothing.
  cnf_reclaim(mark, gc_snap, kbo_snap);
}

// Process the deferred-free queue.  Call at the END of cnf_step,
// after every inference-loop frame has unwound.
static void cnf_flush_deferred(CnfState *s) {
  for (u32 i = 0; i < s->n_deferred; i++) {
    fol_clause_free(s->deferred_free[i]);
  }
  s->n_deferred = 0u;
}

// A derived EMPTY clause (consumes c).  With empty assumptions this is
// the outright refutation.  Under assumptions A (AVATAR): record the
// SAT refutation clause ~(/\A), keep the empty clause as a
// provenance-only record -- which, via the assumption-gated
// subsumption sweep, retires every stored clause of the refuted
// branch -- and close the run when the guard theory goes
// propositionally UNSAT.
static void cnf_empty_derived(CnfState *s, FolClause *c, FolInference rule,
                              u32 parent_a, u32 parent_b) {
  u32 asum = cnf_aset_union(s,
      (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
      (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  if (!s->avatar_on || asum == 0u) {
    cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
    s->status = ATP_PROVED;
    return;
  }
  if (asum == ~0u) {   // OOM: the branch refutation is lost (sound)
    fol_lost(FOL_LOST_ALLOC);
    fol_clause_free(c);
    return;
  }
  if (s->vav_on) {
    // Splitter::handleEmptyClause (Splitter.cpp:1500-1541) adds every one.
    cnf_vav_add(s, "proved", asum, NULL, 0u);
  }
  if (!cnf_refut_open(s, asum)) {
    fol_clause_free(c);
    return;
  }
  i32 id = cnf_add_provenance(s, c, rule, parent_a, parent_b);
  if (id < 0) return;   // OOM: c stays unfreed by the traced add's contract
  cnf_refut_add(s, asum, (u32)id);
  if (!cnf_sat_add(s, 0u, asum)) {
    s->n_sat_unknown++;   // OOM: the theory stays as it was (sound)
  } else if (!s->sat->ok) {
    s->status = ATP_PROVED;
    return;
  }
  // Vampire's clauses stay until the model leaves the branch.
  if (!s->vav_queue) {
    cnf_backward_subsume(s, (u32)id);   // sweep the refuted branch
  }
  // The refuted branch lay inside the current model (active parents),
  // so the re-solve either closes the theory or moves the model on --
  // deactivating this branch combination and activating another.
  if (cnf_aset_active(s, asum) && !cnf_avatar_solve(s)) {
    s->status = ATP_PROVED;
    return;
  }
  // Lazy 1-guard complement promotion: when a single guard g standing for a
  // ground unit L is unconditionally refuted ($false <- {g}), ~L is an
  // unconditional theorem (cassume = 0u) that simplifies across all branches.
  // Vampire has none; its complementary component plays the part.
  if (s->status == ATP_RUNNING && !s->vav_on) {
    u32 ng = 0u;
    const u32 *gl = cnf_aset_list(s, asum, &ng);
    if (ng == 1u && gl != NULL) {
      u32 g = gl[0];
      u32 cid_g = (g < s->n_guards) ? s->guard_comp[g] : s->n;
      const FolClause *gc = (cid_g < s->n) ? cnf_clause_at(s, cid_g) : NULL;
      if (gc != NULL && gc->n_lits == 1u && s->cnvars[cid_g] == 0u) {
        FolClause *oc = fol_clause_new(1u);
        if (oc != NULL) {
          oc->lits[0].atom = gc->lits[0].atom;
          oc->lits[0].sign = (u8)(1u - gc->lits[0].sign);
          if (!cnf_is_subsumed(s, oc, 0u)) {
            i32 oid = cnf_add_clause_traced(s, oc, FOL_INF_AVATAR_NEG, (u32)id, cid_g);
            if (oid >= 0) {
              s->cassume[(u32)oid] = 0u;
              if (cnf_goal(s, (u32)id) || cnf_goal(s, cid_g)) {
                s->cgoal[(u32)oid] = s->cgoal[(u32)id] | s->cgoal[cid_g];
                s->cpri[(u32)oid]  = cnf_pri_key(s, oc, s->cweight[(u32)oid], s->cgoal[(u32)oid]);
                if (s->pf != NULL) {
                  cnf_pf_set(s, (u32)oid);
                }
                cnf_pq_push(s, (u32)oid);
                if (s->age_depth || s->s2a_coeff > 0u) {
                  cnf_apq_push(s, (u32)oid);
                }
              }
            } else {
              fol_clause_free(oc);
            }
          } else {
            fol_clause_free(oc);
          }
        }
      }
    }
  }
}

// AVATAR 1-component feedback: when a derived unit clause matches an existing
// guard g (emitting g | ~asum and letting guard_comp[g] stand) or contradicts
// an existing complementary ground unit guard opp_g (emitting ~opp_g | ~asum),
// propagate immediately to the SAT solver.  Returns 1 if id should not be
// activated (PROVED, subsumed by guard_comp[g], or deactivated by model flip).
static u8 cnf_avatar_unit_link(CnfState *s, u32 id) {
  if (!s->avatar_on || s->n_guards == 0u || s->status != ATP_RUNNING) {
    return 0u;
  }
  const FolClause *c = s->clauses[id];
  if (c == NULL || c->n_lits != 1u) {
    return 0u;
  }
  u32 asum = s->cassume[id];
  u32 g = cnf_guard_find(s, c, cnf_comp_hash(c));
  if (g != ~0u && s->guard_comp[g] != id) {
    u32 pos = cnf_aset_intern(s, &g, 1u);
    if (pos != ~0u) {
      if (cnf_aset_subset(s, pos, asum)) {
        cnf_unpark_comp(s, s->guard_comp[g]);
        cnf_hand_over(s, id, g);
        return 1u;
      }
      if (cnf_split_slot(s, pos, asum, ~0u) == ~0u && cnf_split_reserve(s)) {
        u32 e = s->n_split++;
        s->split_pos[e]  = pos;
        s->split_neg[e]  = asum;
        s->split_orig[e] = id;
        cnf_split_slot(s, pos, asum, e);
        if (!cnf_sat_add(s, pos, asum)) {
          s->n_sat_unknown++;
        } else if (!s->sat->ok) {
          s->status = ATP_PROVED;
          return 1u;
        } else if (cnf_aset_active(s, asum) && !s->model[g]) {
          if (!cnf_avatar_solve(s)) {
            s->status = ATP_PROVED;
            return 1u;
          }
        }
      }
      if (s->model[g]) {
        cnf_unpark_comp(s, s->guard_comp[g]);
      }
      cnf_hand_over(s, id, g);
      return 1u;
    }
  }
  u64 vm = 0ull;
  u8 over = 0u;
  fol_term_varmask(c->lits[0].atom, &vm, &over);
  if (vm == 0ull && !over) {
    FolLit ol = { .atom = c->lits[0].atom,
                  .sign = (u8)(1u - c->lits[0].sign) };
    FolClause oc = { .lits = &ol, .n_lits = 1u };
    u32 opp_g = cnf_guard_find(s, &oc, cnf_comp_hash(&oc));
    if (opp_g != ~0u) {
      u32 id_opp = s->guard_comp[opp_g];
      if (id_opp < s->n && s->clauses[id_opp] != NULL) {
        FolClause *emp = fol_clause_new(0u);
        if (emp != NULL) {
          cnf_empty_derived(s, emp, FOL_INF_RESOLVE, id, id_opp);
          if (s->status != ATP_RUNNING) {
            return 1u;
          }
          if (!cnf_is_active(s, id) && cnf_park(s, id)) {
            return 1u;
          }
        }
      }
    }
  }
  return 0u;
}

// Push a derived clause through the redundancy filters; consume on
// success (state-owns), free on drop.  Records the supplied
// (rule, parent_a, parent_b) in the trace if the clause survives.
//
// Order matters: forward demodulation FIRST (normalize against
// active unit equalities), then tautology / subsumption checks on
// the normalized form.  Demod-normalized clauses are more likely to
// subsume / be subsumed, so running demod before subsumption maximizes
// the redundancy filtering's bite.
//
// Forward demod doesn't update the trace -- the derivation's
// "inference rule" is whatever produced the pre-demod candidate;
// demod just normalizes the literal contents.  This matches Vampire's
// convention of treating demod as a non-inference simplifier.
// First trivial inequality literal (t != t) in c, or FOL_MAX_LITS if none.
static u32 cnf_find_trivial_ineq(const FolClause *c) {
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].sign == 1u && fol_atom_is_eq(c->lits[i].atom) &&
        kbo_eq(term_ctr_at(c->lits[i].atom, 0u),
               term_ctr_at(c->lits[i].atom, 1u))) {
      return i;
    }
  }
  return FOL_MAX_LITS;
}

static u8 cnf_term_has_fvr_d(Term t, u32 v, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH) return 1u;
  if (term_tag(t) == TAG_FVR) return (term_ext(t) == v) ? 1u : 0u;
  if (term_tag(t) != TAG_CTR) return 0u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (cnf_term_has_fvr_d(term_ctr_at(t, i), v, depth + 1u)) return 1u;
  }
  return 0u;
}

static u8 cnf_term_has_fvr(Term t, u32 v) {
  return cnf_term_has_fvr_d(t, v, 0u);
}

// First destructive equality resolution (DER) literal (X != t or t != X with
// X not occurring in t), or FOL_MAX_LITS if none.
static u32 cnf_find_der_lit(const FolClause *c) {
  if (c == NULL) return FOL_MAX_LITS;
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (c->lits[i].sign != 1u || !fol_atom_is_eq(c->lits[i].atom)) continue;
    Term l = term_ctr_at(c->lits[i].atom, 0u);
    Term r = term_ctr_at(c->lits[i].atom, 1u);
    if (term_tag(l) == TAG_FVR && !cnf_term_has_fvr(r, term_ext(l))) return i;
    if (term_tag(r) == TAG_FVR && !cnf_term_has_fvr(l, term_ext(r))) return i;
  }
  return FOL_MAX_LITS;
}

static FolClause *cnf_drop_lit_copy(const CnfState *s, const FolClause *c, u32 drop) {
  FolClause *d = fol_clause_new(c->n_lits - 1u);
  if (d == NULL) return NULL;
  for (u32 i = 0, j = 0; i < c->n_lits; i++) {
    if (i != drop) d->lits[j++] = c->lits[i];
  }
  cnf_settle_vars(s, d);
  return d;
}

static FolClause *cnf_clause_copy(const FolClause *c) {
  FolClause *d = fol_clause_new(c->n_lits);
  if (d == NULL) return NULL;
  for (u32 i = 0u; i < c->n_lits; i++) {
    d->lits[i] = c->lits[i];
  }
  return d;
}

// Literal pivot of clause i goes, cut by new_id.  Returns 0 when that leaves
// the empty clause.
static u8 cnf_bsr_cut(CnfState *s, u32 new_id, u32 i, u32 pivot) {
  u8  is_sub = cnf_aset_subset(s, s->cassume[new_id], s->cassume[i]);
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  if (!is_sub && cnf_aset_union(s, s->cassume[new_id], s->cassume[i]) == ~0u) {
    return 1u;
  }
  FolClause *d = cnf_drop_lit_copy(s, s->clauses[i], pivot);
  if (d == NULL) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return 1u;
  }
  fol_clause_dedup(d);
  if (is_sub) {
    cnf_retire(s, i);
  } else if (!cnf_park_by(s, i, new_id)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return 1u;
  }
  if (cnf_vgen_requeue_empty(s, d, FOL_INF_RESOLVE, new_id, i, is_sub)) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return 1u;
  }
  if (fol_clause_is_empty(d)) {
    cnf_empty_derived(s, d, FOL_INF_RESOLVE, new_id, i);
    return 0u;
  }
  if (cnf_tautology(s, d)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    if (is_sub) {
      cnf_retired_by(s, i, new_id, ~0u);
    }
    return 1u;
  }
  if (cnf_vgen_requeue(s, d, FOL_INF_RESOLVE, new_id, i, is_sub)) {
    cnf_trace_new(s, d, FOL_INF_RESOLVE, new_id, i, FOL_NO_PARENT);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return 1u;
  }
  u32 n_before = s->n;
  g_cnf_age_of = i;
  i32 rid = cnf_store_new(s, d, FOL_INF_RESOLVE, new_id, i, 0u);
  if (rid < 0) {
    fol_clause_free(d);
  } else if (is_sub && s->clauses[rid] == d) {
    cnf_retired_by(s, i, new_id, (u32)rid);
  }
  cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);
  return 1u;
}

// Backward subsumption resolution: shorten stored clauses (active only in
// Discount mode) when new_id subsumes all but one complementary literal of
// the target. Reuses the backward subsumption indexes and fol_subresolve_pivot.
static void cnf_backward_subresolve(CnfState *s, u32 new_id) {
  if (!s->bsr || !s->idx_on || s->status != ATP_RUNNING) return;
  const FolClause *new_c = s->clauses[new_id];
  if (new_c == NULL || new_c->n_lits == 0u || new_c->n_lits > 4u) return;
  // Vampire 5.0.1, BackwardSubsumptionAndResolution.cpp:75-108,148,169.
  if (s->bsr == CNF_BSR_UNIT_ONLY && new_c->n_lits != 1u) {
    return;
  }
  Term p0 = new_c->lits[0].atom;
  if (term_tag(p0) != TAG_CTR) return;
  u32 n_snap = s->n;
  u8 sgn0 = new_c->lits[0].sign;
  u64 a0 = cnf_idx_arg0(p0);
  u8 fine = a0 != CNF_ARG_VAR && !fol_atom_is_eq(p0);
  FolIdx *index = fine ? &s->idx_bsub_f : &s->idx_bsub;
  for (u32 pass = 0u; pass < 2u && s->status == ATP_RUNNING; pass++) {
    u8 want_sgn = (pass == 0u) ? sgn0 : (u8)(1u - sgn0);
    u64 key = fine ? cnf_idx_fine_key(p0, want_sgn, a0) : cnf_idx_key(p0, want_sgn);
    const FolIdxBucket *b = cnf_idx_bucket(index, key, 0u);
    if (b == NULL) continue;
    u32 bn = b->n;
    for (u32 e = 0u; e < bn && s->status == ATP_RUNNING; e++) {
      if (g_cnf_late || ((e & 0x7fu) == 0u && cnf_wall_fired())) {
        s->status = ATP_ABORTED;
        return;
      }
      u32 i = (u32)b->ents[e];
      if (i >= n_snap || i == new_id) continue;
      FolClause *old = s->clauses[i];
      if (old == NULL || s->cstale[i] || cnf_vav_record(s, i)) continue;
      if (s->discount && !s->cpicked[i]) continue;
      if (new_c->n_lits > old->n_lits) continue;
      if (s->cweight[new_id] > s->cweight[i]) continue;
      u8 is_sub = cnf_aset_subset(s, s->cassume[new_id], s->cassume[i]);
      if (!is_sub) {
        if (!s->avatar_on || !cnf_is_active(s, new_id) || !cnf_is_active(s, i)) {
          continue;
        }
        if (cnf_aset_union(s, s->cassume[new_id], s->cassume[i]) == ~0u) {
          continue;
        }
      }
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      u32 pivot = fol_subresolve_pivot(new_c, old->lits, old->n_lits, s->cnvars[new_id]);
      cnf_reclaim(mark, gc_snap, kbo_snap);
      if (pivot == FOL_MAX_LITS) {
        continue;
      }
      if (!cnf_bsr_cut(s, new_id, i, pivot)) {
        return;
      }
      // Storing the shortened clause can rehash the index.
      b = cnf_idx_bucket(index, key, 0u);
      new_c = s->clauses[new_id];
      if (new_c == NULL || b == NULL || b->n < bn) {
        return;
      }
    }
  }
}

static u8   cnf_vg_bs_on(const CnfState *s);
static void cnf_vg_backward(CnfState *s, u32 id);

// Clause id against the stored ones it subsumes and, with cuts, those it
// can shorten.
static void cnf_backward_clauses(CnfState *s, u32 id, u8 cuts) {
  if (cuts && cnf_vg_bs_on(s) && s->clauses[id] != NULL && s->clauses[id]->n_lits != 0u) {
    cnf_vg_backward(s, id);
    return;
  }
  if (!s->bs_off) {
    cnf_backward_subsume(s, id);
  }
  if (cuts && s->status == ATP_RUNNING) {
    cnf_backward_subresolve(s, id);
  }
}

// Find a same-sign literal pair (i, j) whose factor f = fol_factor(c, i, j)
// (deduplicated) strictly shortens and subsumes c. Caller owns the result.
static FolClause *cnf_condense_step(const CnfState *s, const FolClause *c) {
  if (c == NULL || c->n_lits < 2u || c->n_lits > 16u) {
    return NULL;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term ai = c->lits[i].atom;
    if (term_tag(ai) != TAG_CTR) {
      continue;
    }
    u32 li = term_ext(ai);
    u8 si = c->lits[i].sign;
    for (u32 j = i + 1u; j < c->n_lits; j++) {
      if (c->lits[j].sign != si) {
        continue;
      }
      Term aj = c->lits[j].atom;
      if (term_tag(aj) != TAG_CTR || term_ext(aj) != li) {
        continue;
      }
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      FolClause *f = fol_factor(c, i, j);
      if (f == NULL) {
        cnf_reclaim(mark, gc_snap, kbo_snap);
        continue;
      }
      cnf_settle_vars(s, f);
      fol_clause_dedup(f);
      if (f->n_lits < c->n_lits && fol_subsumes(f, c)) {
        return f;
      }
      fol_clause_free(f);
      cnf_reclaim(mark, gc_snap, kbo_snap);
    }
  }
  return NULL;
}

// --- forward literal rewriting (Vampire flr=on) ---------------------------
// Inferences/ForwardLiteralRewriting.cpp:30-99 over the RewriteRuleIndex of
// Indexing/LiteralIndex.cpp:158-321.  Two two-literal clauses C = A | B and
// D, a complementary variant of C, state A <=> ~B.  Compared at one
// polarity, a side not below the other that holds every variable of the
// other is a rule; its key is that side or its complement, whichever is
// positive, in C or D.  An instance L of the key's atom in a new clause
// becomes the matching instance of the other side when L is the greater:
// the resolvent with D (L positive) or the key's clause (L negative), and
// the other clause and the conclusion imply the original.  That other
// clause need not be smaller than the original, so Vampire counts the
// rule as incomplete, and the engine claims no saturation after one.  The
// engine keeps the rules of active clauses, and with otter_fd=2 on Otter
// those of the waiting ones too, as it keeps its demodulators.

static KboCmp cnf_flr_cmp(const CnfState *s, const FolLit *a, const FolLit *b) {
  if (s->vq_lit) {
    return cnf_vlit_cmp(s, a, b);
  }
  if (s->sup_on) {
    return cnf_lit_cmp(s, a, b);
  }
  return cnf_lit_gt(s, a, b) ? KBO_GT : cnf_lit_gt(s, b, a) ? KBO_LT : KBO_UN;
}

static u32 cnf_flr_bucket(Term atom) {
  return (u32)(cnf_mix64((u64)term_ext(atom)) & 255u);
}

static u8 cnf_flr_bind_atom(Term x, Term y, u32 *va, u32 *vb, u32 *n, u8 reverse) {
  if (!reverse) {
    return cnf_term_variant_rec(x, y, va, vb, n, 0u);
  }
  if (!fol_atom_is_eq(x) || !fol_atom_is_eq(y) || term_ext(x) != term_ext(y)) {
    return 0u;
  }
  return cnf_term_variant_rec(term_ctr_at(x, 0u), term_ctr_at(y, 1u), va, vb, n, 1u) &&
         cnf_term_variant_rec(term_ctr_at(x, 1u), term_ctr_at(y, 0u), va, vb, n, 1u);
}

static u8 cnf_flr_atom_variant(Term x, Term y, u32 *va, u32 *vb, u32 *n) {
  u32 n0 = *n;
  if (cnf_flr_bind_atom(x, y, va, vb, n, 0u)) {
    return 1u;
  }
  *n = n0;
  return cnf_flr_bind_atom(x, y, va, vb, n, 1u);
}

// Two-literal b a complementary variant of a: a's literal i pairs with
// b's literal i ^ *sw.
static u8 cnf_flr_compl_variant(const FolClause *a, const FolClause *b, u32 *sw) {
  for (u32 k = 0u; k < 2u; k++) {
    if (a->lits[0].sign == b->lits[k].sign || a->lits[1].sign == b->lits[1u - k].sign) {
      continue;
    }
    // The second literal can force the opposite binding even when the
    // first matches directly (Vampire Kernel/MLVariant.cpp:99-125).
    Term x = a->lits[0].atom, y = b->lits[k].atom;
    u32 va[FOL_MAX_VAR], vb[FOL_MAX_VAR];
    for (u8 reverse = 0u; reverse <= fol_atom_is_eq(x); reverse++) {
      u32 n = 0u;
      if (cnf_flr_bind_atom(x, y, va, vb, &n, reverse) &&
          cnf_flr_atom_variant(a->lits[1].atom, b->lits[1u - k].atom, va, vb, &n)) {
        *sw = k;
        return 1u;
      }
    }
  }
  return 0u;
}

static u8 cnf_flr_has_var(Term t, u32 v) {
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) == v;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0u;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (cnf_flr_has_var(term_ctr_at(t, i), v)) {
      return 1u;
    }
  }
  return 0u;
}

// Every variable of t occurs in `in` (Literal::containsAllVariablesOf).
static u8 cnf_flr_vars_within(Term t, Term in) {
  if (term_tag(t) == TAG_FVR) {
    return cnf_flr_has_var(in, term_ext(t));
  }
  if (term_tag(t) != TAG_CTR) {
    return 1u;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!cnf_flr_vars_within(term_ctr_at(t, i), in)) {
      return 0u;
    }
  }
  return 1u;
}

// The rule whose key is literal `key` of clause r (positive), with
// counterpart cp.
static void cnf_flr_rule(CnfState *s, u32 r, u32 key, u32 cp) {
  const FolClause *c = s->clauses[r];
  if (!cnf_flr_vars_within(c->lits[1u - key].atom, c->lits[key].atom)) {
    return;
  }
  if (s->n_flr >= s->cap_flr) {
    u32 nc = s->cap_flr ? 2u * s->cap_flr : 64u;
    u32  *a = (u32 *)realloc(s->flr_cl, (size_t)nc * sizeof(u32));
    if (a != NULL) s->flr_cl = a;
    u32  *b = (u32 *)realloc(s->flr_key, (size_t)nc * sizeof(u32));
    if (b != NULL) s->flr_key = b;
    u32  *d = (u32 *)realloc(s->flr_cp, (size_t)nc * sizeof(u32));
    if (d != NULL) s->flr_cp = d;
    u32  *e = (u32 *)realloc(s->flr_next, (size_t)nc * sizeof(u32));
    if (e != NULL) s->flr_next = e;
    Term *f = (Term *)realloc(s->flr_lhs, (size_t)nc * sizeof(Term));
    if (f != NULL) s->flr_lhs = f;
    Term *g = (Term *)realloc(s->flr_rhs, (size_t)nc * sizeof(Term));
    if (g != NULL) s->flr_rhs = g;
    u8   *h = (u8 *)realloc(s->flr_osign, (size_t)nc);
    if (h != NULL) s->flr_osign = h;
    if (a == NULL || b == NULL || d == NULL || e == NULL || f == NULL || g == NULL || h == NULL) {
      return;
    }
    s->cap_flr = nc;
  }
  u32 i = s->n_flr++;
  s->flr_cl[i]    = r;
  s->flr_key[i]   = key;
  s->flr_cp[i]    = cp;
  s->flr_lhs[i]   = thvm_rename_vars(c->lits[key].atom, FOL_RENAME_OFFSET);
  s->flr_rhs[i]   = thvm_rename_vars(c->lits[1u - key].atom, FOL_RENAME_OFFSET);
  cnf_keep_heap();
  s->flr_osign[i] = c->lits[1u - key].sign;
  u32 b = cnf_flr_bucket(c->lits[key].atom);
  s->flr_next[i]  = s->flr_head[b];
  s->flr_head[b]  = i + 1u;
}

// RewriteRuleIndex::handleEquivalence (:247-321): C = A | B and its
// complementary variant D, C's literal i pairing with D's i ^ sw.
static void cnf_flr_pair(CnfState *s, u32 cid, u32 did, u32 sw) {
  const FolClause *c = s->clauses[cid];
  FolLit a = c->lits[0], nb = c->lits[1];
  nb.sign ^= 1u;
  if (a.sign != 0u) {
    a.sign = 0u;
    nb.sign ^= 1u;
  }
  KboCmp o = cnf_flr_cmp(s, &a, &nb);
  for (u32 k = 0u; k < 2u; k++) {
    if (o == (k == 0u ? KBO_LT : KBO_GT) || o == KBO_EQ) {
      continue;
    }
    if (c->lits[k].sign == 0u) {
      cnf_flr_rule(s, cid, k, did);
    } else {
      cnf_flr_rule(s, did, k ^ sw, cid);
    }
  }
}

// An active two-literal clause meets its counterpart (itself, when its
// literals are complementary variants of each other) or waits for it.
static void cnf_flr_activate(CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  if (!s->flr || c == NULL || c->n_lits != 2u || !cnf_has_ordering(s)) {
    return;
  }
  u32 h = cnf_comp_hash(c);
  for (u32 e = s->flr_part_head[h & 255u]; e != 0u; e = s->flr_part_next[e - 1u]) {
    if (s->flr_part[e - 1u] == id) {
      return;   // a re-activation: its rules stand
    }
  }
  u32 va[FOL_MAX_VAR], vb[FOL_MAX_VAR], nv = 0u;
  if (c->lits[0].sign != c->lits[1].sign &&
      cnf_flr_atom_variant(c->lits[0].atom, c->lits[1].atom, va, vb, &nv)) {
    // Literals that are complementary variants each on its own need no
    // counterpart: the positive one is the key (handleClause, :226-243).
    for (u32 r = 0; r < s->n_flr; r++) {
      if (s->flr_cl[r] == id && s->flr_cp[r] == id) {
        return;
      }
    }
    if (cnf_flr_vars_within(c->lits[0].atom, c->lits[1].atom) &&
        cnf_flr_vars_within(c->lits[1].atom, c->lits[0].atom)) {
      cnf_flr_rule(s, id, c->lits[0].sign == 0u ? 0u : 1u, id);
    }
    return;
  }
  FolLit fl[2] = { c->lits[0], c->lits[1] };
  fl[0].sign ^= 1u;
  fl[1].sign ^= 1u;
  FolClause neg = { fl, 2u };
  u32 hn = cnf_comp_hash(&neg);
  u32 cp = ~0u, sw = 0u;
  for (u32 e = s->flr_part_head[hn & 255u]; e != 0u && cp == ~0u; e = s->flr_part_next[e - 1u]) {
    u32 d = s->flr_part[e - 1u];
    if (s->flr_part_h[e - 1u] == hn && s->clauses[d] != NULL && !s->cstale[d] &&
        cnf_flr_compl_variant(c, s->clauses[d], &sw)) {
      cp = d;
    }
  }
  if (s->n_flr_part >= s->cap_flr_part) {
    u32 nc = s->cap_flr_part ? 2u * s->cap_flr_part : 64u;
    u32 *a = (u32 *)realloc(s->flr_part, (size_t)nc * sizeof(u32));
    if (a != NULL) s->flr_part = a;
    u32 *b = (u32 *)realloc(s->flr_part_h, (size_t)nc * sizeof(u32));
    if (b != NULL) s->flr_part_h = b;
    u32 *d = (u32 *)realloc(s->flr_part_next, (size_t)nc * sizeof(u32));
    if (d != NULL) s->flr_part_next = d;
    if (a == NULL || b == NULL || d == NULL) {
      return;
    }
    s->cap_flr_part = nc;
  }
  u32 i = s->n_flr_part++;
  s->flr_part[i] = id;
  s->flr_part_h[i] = h;
  s->flr_part_next[i] = s->flr_part_head[h & 255u];
  s->flr_part_head[h & 255u] = i + 1u;
  if (cp != ~0u) {
    cnf_flr_pair(s, id, cp, sw);
  }
}

// ForwardLiteralRewriting::perform: the first literal of `c` (stored as id
// self, ~0u when not stored) that a live rule under a subset of asum
// rewrites, into a fresh clause whose first literal is the rewritten one;
// *premise is the clause it resolves with.  NULL when none does.
static FolClause *cnf_flr_rewrite(const CnfState *s, const FolClause *c, u32 self, u32 asum,
                                  u32 *premise) {
  if (s->n_flr == 0u) {
    return NULL;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    const FolLit *l = &c->lits[i];
    if (term_tag(l->atom) != TAG_CTR) {
      continue;
    }
    for (u32 e = s->flr_head[cnf_flr_bucket(l->atom)]; e != 0u; e = s->flr_next[e - 1u]) {
      u32 r = e - 1u, rc = s->flr_cl[r], cp = s->flr_cp[r];
      if (term_ext(s->flr_lhs[r]) != term_ext(l->atom) || rc == self || cp == self ||
          s->clauses[rc] == NULL || s->clauses[cp] == NULL || s->cstale[rc] || s->cstale[cp] ||
          !cnf_aset_subset(s, s->cassume[rc], asum) || !cnf_aset_subset(s, s->cassume[cp], asum)) {
        continue;
      }
      FolSubst sb;
      memset(&sb, 0, sizeof sb);
      if (!fol_match(s->flr_lhs[r], l->atom, &sb)) {
        if (!fol_atom_is_eq(l->atom)) {
          continue;
        }
        memset(&sb, 0, sizeof sb);
        if (!fol_match(term_ctr_at(s->flr_lhs[r], 0u), term_ctr_at(l->atom, 1u), &sb) ||
            !fol_match(term_ctr_at(s->flr_lhs[r], 1u), term_ctr_at(l->atom, 0u), &sb)) {
          continue;
        }
      }
      FolLit out = { fol_subst_apply(s->flr_rhs[r], &sb),
                     (u8)(l->sign ? s->flr_osign[r] : 1u - s->flr_osign[r]) };
      if (cnf_flr_cmp(s, l, &out) != KBO_GT) {
        continue;
      }
      FolClause *d = fol_clause_new(c->n_lits);
      if (d == NULL) {
        return NULL;
      }
      d->lits[0] = out;
      for (u32 j = 0, k = 1u; j < c->n_lits; j++) {
        if (j != i) {
          d->lits[k++] = c->lits[j];
        }
      }
      *premise = l->sign ? rc : cp;
      fol_lost(FOL_LOST_REDUNDANCY);   // no redundancy (Shell/Options.cpp:3500-3501)
      return d;
    }
  }
  return NULL;
}

#include "fsd.c"

// cnf_add_clause_traced for a clause keeping age_of's age under Vampire
// mode (FOL_NO_PARENT: a generating conclusion's age).
static i32 cnf_add_aged(CnfState *s, FolClause *c, FolInference rule,
                        u32 parent_a, u32 parent_b, u32 age_of) {
  g_cnf_age_of = age_of;
  return cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
}

#include "irw.c"
#include "gs.c"

// Discount targets the active set. Otter also simplifies passive clauses.
// The proof uses the same side-first inference in either direction.
static void cnf_backward_subdemod(CnfState *s, u32 side_id) {
  const FolClause *side = s->clauses[side_id];
  if (!s->bsd || s->status != ATP_RUNNING || side == NULL || s->cstale[side_id] ||
      !cnf_is_active(s, side_id) || !cnf_has_ordering(s)) {
    return;
  }
  u64 key = cnf_fsd_key(side);
  if (!key) {
    return;
  }
  u32 n = s->n;
  u8 indexed = s->idx_on;
  const FolIdxBucket *b = indexed ? cnf_idx_bucket(&s->idx_bsub, key, 0u) : NULL;
  u32 limit = indexed ? (b == NULL ? 0u : b->n) : n;
  for (u32 k = 0u; k < limit && s->status == ATP_RUNNING; k++) {
    if (cnf_late_tick()) {
      s->status = ATP_ABORTED;
      return;
    }
    if (indexed) {
      // Storing a replacement can grow or invalidate the bucket.
      if (!s->idx_on || (b = cnf_idx_bucket(&s->idx_bsub, key, 0u)) == NULL || k >= b->n) {
        return;
      }
    }
    u32 id = indexed ? (u32)b->ents[k] : k;
    if (id >= n || id == side_id || s->clauses[id] == NULL || s->cstale[id] || s->cguard[id] || cnf_vav_record(s, id) ||
        (s->cpicked[id] ? !(s->cindexed[id] & 2u) : s->discount) ||
        !cnf_aset_subset(s, s->cassume[side_id], s->cassume[id]) || !cnf_is_active(s, id)) {
      continue;
    }
    u64 mark = HEAP_NEXT, gc = gc_count(), calls = cnf_kbo_call_count();
    FolClause *d = cnf_fsd_rewrite(s, s->clauses[id], side);
    if (g_cnf_late) {
      fol_clause_free(d);
      cnf_reclaim(mark, gc, calls);
      s->status = ATP_ABORTED;
      return;
    }
    if (d == NULL) {
      continue;
    }
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
    if (cnf_tautology(s, d)) {
      fol_clause_free(d);
      cnf_reclaim(mark, gc, calls);
      cnf_retire(s, id);
      cnf_retired_by(s, id, side_id, FOL_NO_PARENT);
      continue;
    }
    if (cnf_vgen_requeue(s, d, FOL_INF_FSD, side_id, id, 1u)) {
      cnf_trace_new(s, d, FOL_INF_FSD, side_id, id, FOL_NO_PARENT);
      cnf_reclaim(mark, gc, calls);
      cnf_retire(s, id);
      continue;
    }
    i32 rid = cnf_add_aged(s, d, FOL_INF_FSD, side_id, id, id);
    if (rid < 0) {
      fol_clause_free(d);
      cnf_reclaim(mark, gc, calls);
      continue;
    }
    cnf_retire(s, id);
    cnf_retired_by(s, id, side_id, (u32)rid);
  }
}

static u8 cnf_flattened(const CnfState *s, FolInference rule, u32 parent) {
  if (!s->theory_flattening) {
    return 0u;
  }
  while (parent != FOL_NO_PARENT &&
         (rule == FOL_INF_GVE || rule == FOL_INF_CANCEL || rule == FOL_INF_NORM_INEQ ||
          (rule == FOL_INF_REFLEX && s->ev_exact) || cnf_folded_input(s, rule, parent))) {
    rule = s->trace[parent].rule;
    parent = s->trace[parent].parent_a;
  }
  return rule == FOL_INF_THEORY_FLATTENING;
}

static FolClause *cnf_arith_simp(const CnfState *s, const FolClause *c, u8 flat, u8 *taut,
                                FolInference *rule) {
  FolClause *d = cnf_arith_eval(s, c, taut, rule);
  if (*taut || d != NULL || s->gve >= 2u || (s->ev_exact && s->gve == 0u)) {
    return d;
  }
  *rule = FOL_INF_GVE;
  if (flat) {
    d = fol_flatten_eliminate(c);
    if (d) {
      return d;
    }
  }
  return fol_arith_gve_step(c, s->ev_exact ? rule : NULL, NULL);
}

static void cnf_consider_ready(CnfState *s, FolClause *c, FolInference rule,
                               u32 parent_a, u32 parent_b, u8 canonical);

static void cnf_consider(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b) {
  cnf_consider_ready(s, c, rule, parent_a, parent_b, 0u);
}

// A clause on its way to the store, with how it was built.
typedef struct {
  FolClause    *c;
  FolInference  rule;
  u32           pa, pb, age_of, asum;
} CnfNew;

typedef enum {
  CNF_SIMP_NONE,     // no engine applies
  CNF_SIMP_SHORTER,  // the clause was replaced where it stands
  CNF_SIMP_GONE,     // it left: queued, stored or lost
  CNF_SIMP_DISCARD   // it is redundant
} CnfSimpStep;

#define CNF_SIMP_FSR  1u   // subsumption resolution
#define CNF_SIMP_REST 2u   // subsumption demodulation, literal rewriting
#define CNF_SIMP_ALL  3u

// One simplification of a new clause that is not a rewrite by a unit
// equation. A clause taking its turn in Vampire's queue goes back to the
// end of it (SaturationAlgorithm::forwardSimplify).
static CnfSimpStep cnf_simplify_new(CnfState *s, CnfNew *n, CnfClauseSig *sig, u8 engines) {
  u32 side = FOL_NO_PARENT;
  FolInference simplification = FOL_INF_RESOLVE;
  FolClause *d = (s->fsr && (engines & CNF_SIMP_FSR))
                     ? cnf_fsr_shorten(s, n->c, n->asum, &side, sig) : NULL;
  u32 combined = n->asum;
  if (d != NULL && s->vav_fsr && !cnf_aset_subset(s, s->cassume[side], n->asum)) {
    combined = cnf_aset_union(s, n->asum, s->cassume[side]);
    if (combined == ~0u) {
      fol_clause_free(d);
      return CNF_SIMP_NONE;
    }
  }
  if (d == NULL && s->fsd && (engines & CNF_SIMP_REST) && !g_cnf_late) {
    d = cnf_fsd_find(s, n->c, n->asum, &side);
    if (d != NULL) {
      simplification = FOL_INF_FSD;
      cnf_settle_vars(s, d);
    }
  }
  if (g_cnf_late) {
    fol_clause_free(d);
    s->status = ATP_ABORTED;
    return CNF_SIMP_DISCARD;
  }
  if (d == NULL && s->flr && (engines & CNF_SIMP_REST)) {
    d = cnf_flr_rewrite(s, n->c, ~0u, n->asum, &side);
    cnf_settle_vars(s, d);
  }
  if (d == NULL) {
    return CNF_SIMP_NONE;
  }
  // Record the generating inference before replacing its conclusion.
  cnf_vgen_fd_begin(s, n->c);
  i32 orig = cnf_add_aged(s, n->c, n->rule, n->pa, n->pb, n->age_of);
  if (orig < 0) {
    fol_clause_free(d);
    return CNF_SIMP_NONE;
  }
  if (s->retain_dead) {
    cnf_fd_clear_pending(s);
  }
  // Splitter.cpp:1314-1380. The shorter clause needs both sets of
  // guards. Keep its weaker parent available when the side leaves.
  if (combined == n->asum) {
    cnf_retire(s, (u32)orig);
  } else {
    if (!cnf_park_by(s, (u32)orig, side)) {
      fol_clause_free(d);
      return CNF_SIMP_GONE; // the original is already queued
    }
  }
  s->cpicked[(u32)orig] = 1u;
  if (cnf_vgen_turning(s) && (s->vav_queue || !fol_clause_is_empty(d)) &&
      cnf_vgen_requeue(s, d, simplification, side, (u32)orig, combined == n->asum)) {
    cnf_trace_new(s, d, simplification, side, (u32)orig, FOL_NO_PARENT);
    return CNF_SIMP_GONE;
  }
  *n = (CnfNew){ d, simplification, side, (u32)orig, (u32)orig, combined };
  fol_clause_dedup(d);
  if (fol_clause_is_empty(d)) {
    cnf_empty_derived(s, d, n->rule, n->pa, n->pb);
    return CNF_SIMP_GONE;
  }
  if (cnf_tautology(s, d)) {
    return CNF_SIMP_DISCARD;
  }
  cnf_clause_sig(s, d, sig);
  return CNF_SIMP_SHORTER;
}

static void cnf_consider_ready(CnfState *s, FolClause *c, FolInference rule,
                               u32 parent_a, u32 parent_b, u8 canonical) {
  if (c == NULL) return;
  // A simplification's conclusion keeps the age of the clause it
  // simplified, through a chain of them the generating conclusion's.
  u32 age_of = FOL_NO_PARENT;
  if (s->status != ATP_RUNNING) { fol_clause_free(c); return; }
  // One given can generate thousands of conclusions; poll the wall here
  // too so a step that floods cnf_consider (rather than one long
  // subsumption sweep) also self-aborts inside the step.
  if ((++g_cnf_wall_tick & 0xff) == 0 && cnf_wall_fired()) {
    s->status = ATP_ABORTED; fol_clause_free(c); return;
  }
  // The conclusion's assumption set (the parents' union) gates the
  // simplifiers below; all-zero when avatar is off.
  u32 asum = cnf_aset_union(s,
      (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
      (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  if (asum == ~0u) {   // OOM: the conclusion is lost (sound)
    fol_lost(FOL_LOST_ALLOC);
    fol_clause_free(c);
    return;
  }
  // Canonize FIRST: binary inferences leave second-premise variables
  // in the renamed range; every downstream consumer (demod, the
  // filters, later inferences on the stored clause) needs dense ids.
  u8 vgen_raw = cnf_vgen_consider_raw(s);
  if (vgen_raw == 1u) {
    age_of = CNF_AGE_GENERATED;
  } else if (vgen_raw) {
    age_of = parent_b != FOL_NO_PARENT ? parent_b : parent_a;
  } else if (!canonical) {
    cnf_settle_vars(s, c);
  }
  if (cnf_reject_vars(s, c)) goto discard;
  if (s->theory_age != 0u && parent_a != FOL_NO_PARENT && cnf_theory_only(s, parent_a) &&
      (parent_b == FOL_NO_PARENT || cnf_theory_only(s, parent_b)) &&
      cnf_inference_age(s, rule, parent_a, parent_b, age_of) > s->theory_age) {
    // doImmediateSimplification, SaturationAlgorithm.cpp:745.
    if (vgen_raw) {
      cnf_vgen_gone(s, c);
    }
    goto discard;
  }
  if (!vgen_raw) {
    cnf_trace_new(s, c, rule, parent_a, parent_b, FOL_NO_PARENT);
  }
  // A queued clause lost its trivial literals, and was evaluated, before it
  // joined the queue (doImmediateSimplification).
  while (vgen_raw) {
    u8 taut;
    FolInference by;
    FolClause *d = cnf_vgen_early(s, c, &taut, &by);
    if (taut) {
      cnf_vgen_gone(s, c);
      goto discard;
    }
    if (d == NULL) {
      break;
    }
    cnf_vgen_fd_begin(s, c);
    i32 orig = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (orig < 0) {
      fol_clause_free(d);
      break;
    }
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    s->cpicked[(u32)orig] = 1u;
    if (!cnf_vgen_shelve(s, (u32)orig, 1u)) {
      cnf_retire(s, (u32)orig);
    }
    age_of = (u32)orig;
    c = d;
    rule = by;
    parent_a = (u32)orig;
    parent_b = FOL_NO_PARENT;
    if (fol_clause_is_empty(c)) {
      cnf_empty_derived(s, c, rule, parent_a, parent_b);
      return;
    }
    cnf_vgen_turn_as(s, c, rule, parent_a);
  }
  // SaturationAlgorithm::forwardSimplify (Saturation/SaturationAlgorithm.cpp:
  // 906-914): with lrs_preemptive_deletes, on by default, a new clause past
  // every limit goes before any simplification sees it.
  if (vgen_raw && cnf_lrs_vampire(s) && (!s->avatar_on || c->n_lits == 1u) &&
      cnf_lrs_excludes(s, c, rule, parent_a, parent_b,
                       cnf_inference_age(s, rule, parent_a, parent_b, age_of),
                       cnf_vq_wcs(s, cnf_clause_weight(c) - c->n_lits,
                                  cnf_nwc_goal(s, c, cnf_inference_goal(
                                      s, s->goal_next, parent_a, parent_b))))) {
    s->lrs_dropped++;
    s->lrs_admission_dropped++;
    goto discard;
  }
  // Vampire tries subsumption and subsumption resolution before
  // demodulation (SaturationAlgorithm.cpp:1639-1654).
  u32 extra = FOL_NO_PARENT;
  CnfClauseSig sig;
  if (vgen_raw) {
    cnf_clause_sig(s, c, &sig);
  }
  // A tautology leaves before any other clause simplifies it.
  if (vgen_raw && cnf_tautology(s, c)) {
    cnf_vgen_gone(s, c);
    goto discard;
  }
  if (s->vgen != NULL && cnf_new_subsumed(s, c, asum, vgen_raw ? &sig : NULL, &extra)) {
    if (extra != FOL_NO_PARENT) {
      cnf_vgen_fd_begin(s, c);
      if (s->status == ATP_ABORTED) {
        goto discard;
      }
    }
    goto subsumed;
  }
  if (vgen_raw && s->fsr) {
    CnfNew n = { c, rule, parent_a, parent_b, age_of, asum };
    CnfSimpStep step = cnf_simplify_new(s, &n, &sig, CNF_SIMP_FSR);
    if (step == CNF_SIMP_GONE) {
      return;
    }
    c = n.c;
    rule = n.rule;
    parent_a = n.pa;
    parent_b = n.pb;
    age_of = n.age_of;
    asum = n.asum;
    if (step == CNF_SIMP_DISCARD) {
      goto discard;
    }
  }
  if (vgen_raw && cnf_vgen_turn(s)) {
    if (cnf_turn_step(s, c, asum)) {
      return;
    }
  } else {
    (void)cnf_forward_demod(s, &c, asum);
  }
  if (g_cnf_late || s->status == ATP_ABORTED) {
    s->status = ATP_ABORTED;
    goto discard;
  }
  if (c == NULL) return;
  // Vampire's AVATAR rewrites with a rule under assumptions c lacks too:
  // c waits parked until they leave the model, and the result holds both
  // (Splitter::onClauseReduction, Saturation/Splitter.cpp:1314-1380).
  for (u32 it = 0u; s->vav_on && it < CNF_DEMOD_BUDGET; it++) {
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    u32 best = ~0u;
    FolClause *d = NULL;
    if (s->vav_queue && s->vgen != NULL) {
      d = cnf_vstep_ex(s, c, asum, &best, 1u);
    } else {
      best = cnf_demod_pick(s, c, asum, 1u);
      cnf_reclaim(mark, gc_snap, kbo_snap);
    }
    if (best == ~0u || g_cnf_late) {
      fol_clause_free(d);
      break;
    }
    u32 rid = s->ueq[best];
    u32 du = cnf_aset_union(s, s->cassume[rid], asum);
    if (du == ~0u) {
      fol_clause_free(d);
      break;
    }
    if (d == NULL) {
      cnf_rw_rule(s, best);
      d = cnf_demodulate_pre(s, s->ueq_lhs[best], s->ueq_rhs[best], c);
      cnf_rw_rule_end();
    }
    if (d == NULL) {
      break;
    }
    i32 orig = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (orig < 0) {
      fol_clause_free(d);
      break;
    }
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    s->cpicked[(u32)orig] = 1u;
    if (!cnf_park_by(s, (u32)orig, rid)) {
      fol_lost(FOL_LOST_ALLOC);
      cnf_retire(s, (u32)orig);
    }
    cnf_settle_vars(s, d);
    if (cnf_vgen_turning(s) && (s->vav_queue || !fol_clause_is_empty(d)) &&
        cnf_vgen_requeue(s, d, FOL_INF_DEMOD, rid, (u32)orig, 0u)) {
      cnf_trace_new(s, d, FOL_INF_DEMOD, rid, (u32)orig, FOL_NO_PARENT);
      return;
    }
    age_of   = (u32)orig;
    c        = d;
    rule     = FOL_INF_DEMOD;
    parent_a = rid;
    parent_b = (u32)orig;
    asum     = du;
    cnf_forward_demod(s, &c, asum);
    if (g_cnf_late || s->status == ATP_ABORTED) {
      s->status = ATP_ABORTED;
      goto discard;
    }
    if (c == NULL) {
      return;
    }
  }
  fol_clause_dedup(c);
  if (fol_clause_is_empty(c)) {
    cnf_empty_derived(s, c, rule, parent_a, parent_b);
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    return;
  }
  if (cnf_tautology(s, c)) {
    goto discard;
  }
  // Interpreted arithmetic (src/fol/arith.c): evaluation, then Gaussian
  // variable elimination, each a traced step of its own.
  u8 evaluated = vgen_raw && s->ev_exact && cnf_vgen_intact(s, c);
  for (u32 ar = 0u; ar < 16u && fol_arith_on() && !evaluated; ar++) {
    u8 taut = 0u;
    FolInference ar_rule;
    FolClause *d = cnf_arith_simp(s, c, cnf_flattened(s, rule, parent_a), &taut, &ar_rule);
    if (taut) {
      goto discard;
    }
    if (d == NULL) {
      break;
    }
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
    i32 orig = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (orig < 0) {
      fol_clause_free(d);
      break;
    }
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    s->cpicked[(u32)orig] = 1u;
    cnf_retire(s, (u32)orig);
    age_of = (u32)orig;
    c = d;
    rule = ar_rule;
    if (rule == FOL_INF_GVE && s->theory_flattening) {
      cnf_trace_new(s, c, rule, (u32)orig, FOL_NO_PARENT, FOL_NO_PARENT);
    }
    parent_a = (u32)orig;
    parent_b = FOL_NO_PARENT;
    if (fol_clause_is_empty(c)) {
      cnf_empty_derived(s, c, rule, parent_a, parent_b);
      return;
    }
    if (cnf_tautology(s, c)) {
      goto discard;
    }
  }
  // Trivial inequality removal (t != t): strip immediately via traced
  // equality_resolution so demodulated equations close on the spot.
  for (;;) {
    u32 ti = cnf_find_trivial_ineq(c);
    if (ti == FOL_MAX_LITS) break;
    FolClause *d = cnf_drop_lit_copy(s, c, ti);
    if (d == NULL) break;
    i32 orig = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (orig < 0) {
      fol_clause_free(d);
      break;
    }
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    s->cpicked[(u32)orig] = 1u;
    cnf_retire(s, (u32)orig);
    age_of = (u32)orig;
    c = d;
    rule = FOL_INF_REFLEX;
    parent_a = (u32)orig;
    parent_b = FOL_NO_PARENT;
    if (fol_clause_is_empty(c)) {
      cnf_empty_derived(s, c, rule, parent_a, parent_b);
      return;
    }
  }
  // Destructive equality resolution (X != t | C => C{X->t}): eliminate bare
  // variable disequations via traced equality_resolution before retention.
  while (s->der) {
    u32 di = cnf_find_der_lit(c);
    if (di == FOL_MAX_LITS) break;
    FolClause *d = fol_reflex_resolve(c, di);
    if (d == NULL) break;
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
    i32 orig = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (orig < 0) {
      fol_clause_free(d);
      break;
    }
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    s->cpicked[(u32)orig] = 1u;
    cnf_retire(s, (u32)orig);
    age_of = (u32)orig;
    c = d;
    rule = FOL_INF_REFLEX;
    parent_a = (u32)orig;
    parent_b = FOL_NO_PARENT;
    if (fol_clause_is_empty(c)) {
      cnf_empty_derived(s, c, rule, parent_a, parent_b);
      return;
    }
    if (cnf_tautology(s, c)) {
      goto discard;
    }
    // Strip any trivial inequality exposed by the substitution.
    for (;;) {
      u32 ti = cnf_find_trivial_ineq(c);
      if (ti == FOL_MAX_LITS) break;
      FolClause *d2 = cnf_drop_lit_copy(s, c, ti);
      if (d2 == NULL) break;
      i32 o2 = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
      if (o2 < 0) {
        fol_clause_free(d2);
        break;
      }
      s->cpicked[(u32)o2] = 1u;
      cnf_retire(s, (u32)o2);
      age_of = (u32)o2;
      c = d2;
      rule = FOL_INF_REFLEX;
      parent_a = (u32)o2;
      parent_b = FOL_NO_PARENT;
      if (fol_clause_is_empty(c)) {
        cnf_empty_derived(s, c, rule, parent_a, parent_b);
        return;
      }
    }
  }
  // Clause condensation: iteratively replace C with a strictly shorter factor
  // f that subsumes C, tracing each step as FOL_INF_FACTOR.
  while (s->cond_on) {
    FolClause *d = cnf_condense_step(s, c);
    if (d == NULL) {
      break;
    }
    i32 orig = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (orig < 0) {
      fol_clause_free(d);
      break;
    }
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    s->cpicked[(u32)orig] = 1u;
    cnf_retire(s, (u32)orig);
    age_of = (u32)orig;
    c = d;
    rule = FOL_INF_FACTOR;
    parent_a = (u32)orig;
    parent_b = FOL_NO_PARENT;
    if (cnf_tautology(s, c)) {
      goto discard;
    }
  }
  // An intact queued clause met both already.
  u8 intact = vgen_raw && cnf_vgen_intact(s, c);
  if (!intact) {
    cnf_clause_sig(s, c, &sig);
    if (cnf_new_subsumed(s, c, asum, &sig, &extra)) {
      goto subsumed;
    }
  }
  if (s->fgj_on && s->vgen == NULL && cnf_fgj_tautology(s, c, asum)) {
    goto discard;
  }
  for (u8 engines = intact ? CNF_SIMP_REST : CNF_SIMP_ALL; s->fsr || s->fsd || s->flr;
       engines = CNF_SIMP_ALL) {
    CnfNew n = { c, rule, parent_a, parent_b, age_of, asum };
    CnfSimpStep step = cnf_simplify_new(s, &n, &sig, engines);
    if (step == CNF_SIMP_NONE) {
      break;
    }
    if (step == CNF_SIMP_GONE) {
      return;
    }
    c = n.c;
    rule = n.rule;
    parent_a = n.pa;
    parent_b = n.pb;
    age_of = n.age_of;
    asum = n.asum;
    if (step == CNF_SIMP_DISCARD) {
      goto discard;
    }
    if (cnf_new_subsumed(s, c, asum, &sig, &extra)) {
      goto subsumed;
    }
  }
  if (s->lrs_admission && s->lrs_on &&
      (cnf_sq_lrs_active(s) || (s->sq == NULL && s->lrs_wcap != ~0u &&
                               (!s->lrs_joint || s->lrs_age_cap != ~0u))) &&
      cnf_lrs_unbranched(s) && (!s->avatar_on || c->n_lits == 1u) &&
      s->slsq_cutoff == 0u &&
      !fol_clause_is_empty(c) &&
      (s->vgen != NULL || !cnf_inference_goal(s, 0u, parent_a, parent_b))) {
    // Vampire's limits spare no goal descendant: its weight coefficient
    // is all the preference it gets (AWPassiveClauseContainer::exceedsAllLimits).
    u32 age = cnf_inference_age(s, rule, parent_a, parent_b, age_of);
    u32 weight = sig.weight;
    if (s->lrs_joint) {
      weight = cnf_pri_key(s, c, weight, s->vgen != NULL ? cnf_inference_goal(s, s->goal_next, parent_a, parent_b) : 0u);
    }
    if (cnf_lrs_excludes(s, c, rule, parent_a, parent_b, age, weight)) {
      s->lrs_dropped++;
      s->lrs_admission_dropped++;
      goto discard;
    }
  }
  // Store (splitting into guarded components when avatar applies);
  // run the backward passes for every fresh QUEUED clause -- the one
  // stored clause on the plain path, the components on a split (the
  // provenance-only original is cpicked and skipped).
  u32 first = s->n;
  g_cnf_age_of = age_of;
  if (cnf_store_sig(s, c, rule, parent_a, parent_b, 0u, &sig) < 0) {
    goto discard;
  }
  if (s->retain_dead) {
    cnf_fd_clear_pending(s);
  }
  u32 last = s->n;
  if (s->discount && !s->gs_on) return;
  for (u32 next = first; next < last && s->status == ATP_RUNNING; next++) {
    u32 id = next;
    if (s->clauses[id] == NULL || s->cpicked[id]) continue;
    if (s->gs_on && (cnf_gs_selected(s, &id) || (s->irw && cnf_irw_selected(s, &id)))) {
      continue;
    }
    if (s->discount) {
      continue;
    }
    cnf_backward_clauses(s, id, 1u);
    if (s->status != ATP_RUNNING) {
      return;
    }
    if (s->bsd) {
      cnf_backward_subdemod(s, id);
      if (s->status != ATP_RUNNING) {
        return;
      }
    }
    cnf_backward_demod(s, id);
  }
  if (s->otter_fd) {
    cnf_otter_sync(s);
  }
  return;

subsumed:
  if (extra != FOL_NO_PARENT && s->status == ATP_RUNNING) {
    i32 id = cnf_add_aged(s, c, rule, parent_a, parent_b, age_of);
    if (id >= 0) {
      if (cnf_park_by(s, (u32)id, extra)) {
        s->cpicked[id] = 1u;
      }
      c = NULL;
    } else {
      fol_lost(FOL_LOST_ALLOC);
    }
  }
discard:
  if (s->retain_dead) {
    cnf_fd_clear_pending(s);
  }
  fol_clause_free(c);
}

// Generate all binary resolvents for an unordered pair of clauses.
// Under a selection function, only the selected literal of each
// clause participates (with the all-literals fallback when the
// policy finds no matching lit); when an ordering is attached the
// fallback tightens to MAXIMAL literals -- ordered resolution with
// selection.
static void cnf_gen_resolution(CnfState *s, u32 a_id, u32 b_id) {
  if (s->no_br) return;
  // Set of support: a generating inference needs a conjecture-
  // descended parent -- axiom-axiom pairs are skipped wholesale.
  if (s->sos_on == 1u && !cnf_goal(s, a_id) && !cnf_goal(s, b_id)) return;
  const FolClause *a = s->clauses[a_id];
  const FolClause *b = s->clauses[b_id];
  if (a == NULL || b == NULL) return;
  for (u32 i = 0; i < a->n_lits; i++) {
    if (!cnf_elig(s, a_id, i)) continue;
    for (u32 j = 0; j < b->n_lits; j++) {
      if (a->lits[i].sign == b->lits[j].sign) continue;  // need complementary
      // Cheap unify prefilter: two CTR atoms with different root
      // labels can never unify -- skip before fol_resolve's rename
      // allocates on the term heap.
      if (term_tag(a->lits[i].atom) == TAG_CTR &&
          term_tag(b->lits[j].atom) == TAG_CTR &&
          term_ext(a->lits[i].atom) != term_ext(b->lits[j].atom)) continue;
      if (!cnf_elig(s, b_id, j)) continue;
      u32 n0 = s->n;
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      FolClause *r = fol_resolve(a, i, b, j);
      cnf_consider(s, r, FOL_INF_RESOLVE, a_id, b_id);
      cnf_reclaim_consider(s, n0, mark, gc_snap, kbo_snap);
      if (s->status != ATP_RUNNING) return;
    }
  }
}

// All same-polarity factor pairs within a single clause.
static void cnf_gen_factoring(CnfState *s, u32 c_id) {
  if (s->sos_on == 1u && !cnf_goal(s, c_id)) return;   // set of support
  const FolClause *c = s->clauses[c_id];
  if (c == NULL) return;
  // Superposition: positive factoring on a maximal literal of a clause
  // with no selected literal.
  u8 sup = s->sup_on && cnf_has_ordering(s);
  if (sup) {
    cnf_elig_ensure(s, c_id);
    if (s->csel[c_id] != ~0u) return;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    for (u32 j = i + 1u; j < c->n_lits; j++) {
      if (sup && (c->lits[i].sign != 0u ||
                  (!cnf_elig(s, c_id, i) && !cnf_elig(s, c_id, j)))) continue;
      u32 n0 = s->n;
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      FolClause *r = fol_factor(c, i, j);
      cnf_consider(s, r, FOL_INF_FACTOR, c_id, FOL_NO_PARENT);
      cnf_reclaim_consider(s, n0, mark, gc_snap, kbo_snap);
      if (s->status != ATP_RUNNING) return;
    }
  }
}

static void cnf_consider_reflex(CnfState *s, const FolClause *c, u32 c_id, u32 lit) {
  u32 before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause *r = fol_reflex_resolve(c, lit);
  cnf_consider(s, r, FOL_INF_REFLEX, c_id, FOL_NO_PARENT);
  cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
}

// Reflex-resolve on eligible negative-equality literals.
static void cnf_gen_reflex(CnfState *s, u32 c_id) {
  if (s->sos_on == 1u && !cnf_goal(s, c_id)) return;   // set of support
  const FolClause *c = s->clauses[c_id];
  if (c == NULL) return;
  u8 sup = s->sup_on && cnf_has_ordering(s);
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].sign != 1u) continue;
    if (!fol_atom_is_eq(c->lits[i].atom)) continue;
    if (sup && !cnf_elig(s, c_id, i)) continue;
    cnf_consider_reflex(s, c, c_id, i);
    if (s->status != ATP_RUNNING) return;
  }
}

// Seed instances such as reflexivity of a defined relation before ground
// search can split its input clauses. The source remains available.
static void cnf_seed_equality_resolution(CnfState *s, u32 id) {
  // The input map names the source, but seeding needs its live replacement.
  while (s->irw && s->clauses[id] == NULL) {
    u32 next = s->cret_by[2u * id];
    if (next <= id || next >= s->n || s->trace[next].parent_a != id ||
        (s->trace[next].rule != FOL_INF_IRW && s->trace[next].rule != FOL_INF_REFLEX)) {
      return;
    }
    id = next;
  }
  const FolClause *c = s->clauses[id];
  if (c == NULL || c->n_lits < 2u) return;
  for (u32 j = 0; j < c->n_lits && s->status == ATP_RUNNING; j++) {
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    Term atom = c->lits[j].atom;
    if (!c->lits[j].sign || !fol_atom_is_eq(atom)) continue;
    Term left = term_ctr_at(atom, 0), right = term_ctr_at(atom, 1);
    if (term_tag(left) != TAG_CTR || term_tag(right) != TAG_CTR ||
        term_ext(left) != term_ext(right) || kbo_eq(left, right)) continue;
    cnf_consider_reflex(s, c, id, j);
  }
}

// Paramodulation visitor context: emits a CP for each visited
// position of `target_atom`.  allow_fwd / allow_rev carry the
// ordering gate on the equation's orientation (s->t / t->s).
typedef struct {
  CnfState        *s;
  const FolClause *eq_clause;
  u32              eq_idx;
  u32              eq_id;        // for the trace
  const FolClause *target;
  u32              target_idx;
  u32              target_id;    // for the trace
  u8               allow_fwd;    // orientation s -> t permitted
  u8               allow_rev;    // orientation t -> s permitted
  Term             es;           // eq literal side 0 (unrenamed)
  Term             et;           // eq literal side 1 (unrenamed)
  const FolOrd    *ord;          // the gate under the unifier, or NULL
} CnfParamodCtx;

static KboCmp cnf_ord_cmp(const void *ctx, Term a, Term b) {
  return cnf_compare((const CnfState *)ctx, a, b);
}

// The directions in which positive equality literal i of c rewrites
// (bit 0 side 0 into the target, bit 1 side 1).  Under an ordering a side
// strictly smaller than the other never rewrites (stable under
// substitution).  Under superposition a variable side X rewrites only
// when X occurs in no other literal except as a whole side of an
// equality (Vampire's checkSuperpositionFromVariable): an atom or a
// function term holding X lies above X in every instance, so the literal
// holding it lies above the equation, which then is never the larger
// side of a maximal literal.
static u32 cnf_paramod_dirs(const CnfState *s, const FolClause *c, u32 i) {
  Term side[2] = { term_ctr_at(c->lits[i].atom, 0u), term_ctr_at(c->lits[i].atom, 1u) };
  u32 d = 3u;
  if (!cnf_has_ordering(s)) {
    return d;
  }
  KboCmp cmp = cnf_compare(s, side[0], side[1]);
  if (cmp == KBO_GT) {
    d = 1u;
  } else if (cmp == KBO_LT) {
    d = 2u;
  }
  if (!s->sup_on) {
    return d;
  }
  for (u32 k = 0u; k < 2u; k++) {
    if (!(d & (1u << k)) || term_tag(side[k]) != TAG_FVR) {
      continue;
    }
    if (s->sfv_off) {
      d &= ~(1u << k);
      continue;
    }
    u32 v = term_ext(side[k]);
    for (u32 j = 0u; j < c->n_lits; j++) {
      if (j == i) {
        continue;
      }
      Term a = c->lits[j].atom;
      u8 hit;
      if (fol_atom_is_eq(a)) {
        Term l = term_ctr_at(a, 0u), r = term_ctr_at(a, 1u);
        hit = (u8)((term_tag(l) == TAG_CTR && cnf_term_has_fvr(l, v)) ||
                   (term_tag(r) == TAG_CTR && cnf_term_has_fvr(r, v)));
      } else {
        hit = cnf_term_has_fvr(a, v);
      }
      if (hit) {
        d &= ~(1u << k);
        break;
      }
    }
  }
  return d;
}

// Root-label unify prefilter: the visited subterm is always a CTR
// node (the walker skips variables); a CTR from-side with a different
// root label can never unify with it.  Renaming preserves labels, so
// checking the UNRENAMED sides is exact -- and skips the per-position
// rename + unification entirely.
static u8 cnf_paramod_root_ok(Term side, Term sub) {
  if (term_tag(side) != TAG_CTR) return 1u;   // variable side: anything goes
  return (term_ext(side) == term_ext(sub)) ? 1u : 0u;
}

static void cnf_paramod_at_pos(const u32 *p, u32 p_len, Term sub, CnfParamodCtx *ctx) {
  u8 ground = ctx->s->cnvars[ctx->target_id] == 0u;
  for (u8 swap = 0u; swap < 2u; swap++) {
    if (swap ? !ctx->allow_rev || !cnf_paramod_root_ok(ctx->et, sub)
             : !ctx->allow_fwd || !cnf_paramod_root_ok(ctx->es, sub)) {
      continue;
    }
    u32 n0 = ctx->s->n;
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    FolClause *r = fol_paramodulate_site(ctx->eq_clause, ctx->eq_idx, swap,
                                       ctx->target, ctx->target_idx,
                                       p, p_len, ctx->ord, sub, ground);
    cnf_consider(ctx->s, r, FOL_INF_PARAMOD, ctx->eq_id, ctx->target_id);
    cnf_reclaim_consider(ctx->s, n0, mark, gc_snap, kbo_snap);
    if (ctx->s->status != ATP_RUNNING) {
      return;
    }
  }
}

// Equal subterms at different positions can produce different clauses.
static void cnf_walk_positions(Term t, u32 *path, u32 depth, CnfParamodCtx *ctx) {
  if (ctx->s->status != ATP_RUNNING || term_tag(t) != TAG_CTR) {
    return;
  }
  if (cnf_late_tick()) {
    ctx->s->status = ATP_ABORTED;
    return;
  }
  if (depth) {
    cnf_paramod_at_pos(path, depth, t, ctx);
  }
  if (ctx->s->status != ATP_RUNNING) {
    return;
  }
  u32 n = term_ctr_n(t);
  if (depth >= CP_MAX_DEPTH) {
    if (n) {
      fol_lost(FOL_LOST_DEPTH);
    }
    return;
  }
  for (u32 i = 0u; i < n && ctx->s->status == ATP_RUNNING; i++) {
    path[depth] = i;
    cnf_walk_positions(term_ctr_at(t, i), path, depth + 1u, ctx);
  }
}

// All paramodulation results of eq_clause (as the source of an
// equality literal) into target (any literal, any non-variable
// position -- the position walker never descends to variables).
//
// Selection: paramod only fires INTO the target's selected literal
// when one is picked (else its maximal literals under an attached
// ordering).  The SOURCE clause must have no selected literal --
// a clause whose selection picked a negative literal only resolves
// on it (the superposition positive-premise discipline) -- and the
// equality literal itself must be maximal.
static void cnf_gen_paramod(CnfState *s, u32 eq_id, u32 target_id) {
  // Set of support: see cnf_gen_resolution.
  if (s->sos_on == 1u && !cnf_goal(s, eq_id) && !cnf_goal(s, target_id)) return;
  const FolClause *eqc = s->clauses[eq_id];
  const FolClause *tgt = s->clauses[target_id];
  if (eqc == NULL || tgt == NULL) return;
  cnf_elig_ensure(s, eq_id);
  const FolOrd ord = { .cmp = cnf_ord_cmp, .ctx = s, .into_eq = s->sup_on };
  const FolOrd *pord = cnf_has_ordering(s) ? &ord : NULL;
  for (u32 i = 0; i < eqc->n_lits; i++) {
    if (eqc->lits[i].sign != 0u) continue;          // positive equalities only
    if (!fol_atom_is_eq(eqc->lits[i].atom)) continue;
    if (!cnf_elig(s, eq_id, i)) continue;
    Term es = term_ctr_at(eqc->lits[i].atom, 0u);
    Term et = term_ctr_at(eqc->lits[i].atom, 1u);
    u32 dirs = cnf_paramod_dirs(s, eqc, i);
    if (dirs == 0u) continue;
    u8 allow_fwd = (u8)(dirs & 1u), allow_rev = (u8)(dirs >> 1);
    // eq_id == target_id overlaps the clause with a renamed copy of
    // itself (fol_paramodulate renames the target), the same literal
    // included: f(f(X)) = g(X) into itself gives f(g(X)) = g(f(X)),
    // which nothing else derives.
    for (u32 j = 0; j < tgt->n_lits; j++) {
      if (!cnf_elig(s, target_id, j)) continue;
      CnfParamodCtx ctx = {
        .s = s, .eq_clause = eqc, .eq_idx = i, .eq_id = eq_id,
        .target = tgt, .target_idx = j, .target_id = target_id,
        .allow_fwd = allow_fwd, .allow_rev = allow_rev,
        .es = es, .et = et, .ord = pord,
      };
      u32 path[CP_MAX_DEPTH];
      Term ta = tgt->lits[j].atom;
      if (s->sup_on && cnf_has_ordering(s) && fol_atom_is_eq(ta)) {
        // Superposition rewrites only a side of the target equation
        // that is not strictly smaller than the other.
        KboCmp tc = cnf_compare(s, term_ctr_at(ta, 0u), term_ctr_at(ta, 1u));
        for (u32 k = 0; k < 2u; k++) {
          if ((k == 0u && tc == KBO_LT) || (k == 1u && tc == KBO_GT)) continue;
          path[0] = k;
          cnf_walk_positions(term_ctr_at(ta, k), path, 1u, &ctx);
          if (s->status != ATP_RUNNING) return;
        }
        continue;
      }
      cnf_walk_positions(ta, path, 0u, &ctx);
      if (s->status != ATP_RUNNING) return;
    }
  }
}

// Eq-factor every pair of positive-equality literals, on every side of
// each (equality is symmetric).  The factored side must not be smaller
// than its partner, as in the calculus (stable: the skip holds for
// every instance).
static void cnf_gen_eq_factoring(CnfState *s, u32 c_id) {
  if (s->sos_on == 1u && !cnf_goal(s, c_id)) return;   // set of support
  const FolClause *c = s->clauses[c_id];
  if (c == NULL) return;
  // Superposition: the factored equation is maximal in a clause with no
  // selected literal.
  u8 sup = s->sup_on && cnf_has_ordering(s);
  if (sup) {
    cnf_elig_ensure(s, c_id);
    if (s->csel[c_id] != ~0u) return;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].sign != 0u) continue;
    if (!fol_atom_is_eq(c->lits[i].atom)) continue;
    if (sup && !cnf_elig(s, c_id, i)) continue;
    for (u8 fi = 0u; fi < 2u; fi++) {
      if (cnf_has_ordering(s) &&
          cnf_compare(s, term_ctr_at(c->lits[i].atom, 1u - fi),
                      term_ctr_at(c->lits[i].atom, fi)) == KBO_GT) {
        continue;
      }
      for (u32 j = 0; j < c->n_lits; j++) {
        if (i == j) continue;
        if (c->lits[j].sign != 0u) continue;
        if (!fol_atom_is_eq(c->lits[j].atom)) continue;
        for (u8 fj = 0u; fj < 2u; fj++) {
          u32 n0 = s->n;
          u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
          FolClause *r = fol_eq_factor_sides(c, i, fi, j, fj);
          cnf_consider(s, r, FOL_INF_EQ_FACTOR, c_id, FOL_NO_PARENT);
          cnf_reclaim_consider(s, n0, mark, gc_snap, kbo_snap);
          if (s->status != ATP_RUNNING) return;
        }
      }
    }
  }
}

// --- active-side literal index maintenance ---------------------------

// Does the clause qualify as a paramodulation SOURCE under the
// current config?  Mirrors cnf_gen_paramod's gates exactly: the
// selection must not have picked a negative literal, and some
// positive equality literal must be maximal (indexes past the
// 64-bit eligibility mask count as maximal, like cnf_gen_paramod).
static u8 cnf_clause_is_peq(CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  if (c == NULL) return 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].sign != 0u) continue;
    if (!fol_atom_is_eq(c->lits[i].atom)) continue;
    if (!cnf_elig(s, id, i)) continue;
    return 1u;
  }
  return 0u;
}

static void cnf_idx_sub_insert_term(CnfState *s, Term t, u32 depth, u32 id) {
  if (!s->idx_on || term_tag(t) != TAG_CTR) {
    return;
  }
  if (!cnf_idx_push_unique(&s->idx_sub, 1ull + (u64)term_ext(t), (u64)id)) {
    cnf_idx_disable(s);
    return;
  }
  if (depth >= CP_MAX_DEPTH) {
    return;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n && s->idx_on; i++) {
    cnf_idx_sub_insert_term(s, term_ctr_at(t, i), depth + 1u, id);
  }
}

// Insert a freshly-activated clause into the active resolution, subterm,
// and paramodulation-source indexes.
static void cnf_idx_activate(CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  if (c == NULL || !s->idx_on) return;
  cnf_elig_ensure(s, id);
  u8 fb = 0u;
  for (u32 i = 0; i < c->n_lits && !fb; i++) {
    if (!cnf_elig(s, id, i)) continue;
    if (term_tag(c->lits[i].atom) != TAG_CTR || i > 255u) fb = 1u;
  }
  s->cfbl[id] = fb;
  if (fb) {
    if (!cnf_u32_push(&s->idx_fb, &s->n_fb, &s->cap_fb, id))
      cnf_idx_disable(s);
  } else {
    for (u32 i = 0; i < c->n_lits && s->idx_on; i++) {
      if (!cnf_elig(s, id, i)) continue;
      u64 k = cnf_idx_key(c->lits[i].atom, c->lits[i].sign);
      if (!cnf_idx_push(&s->idx_res, k, ((u64)id << 8) | (u64)i))
        cnf_idx_disable(s);
    }
  }
  if (s->idx_on && s->urr_mode > 0u && c->n_lits == 1u &&
      term_tag(c->lits[0].atom) == TAG_CTR) {
    u64 uk = cnf_idx_key(c->lits[0].atom, c->lits[0].sign);
    if (!cnf_idx_push_unique(&s->idx_unit, uk, (u64)id)) {
      cnf_idx_disable(s);
    }
  }
  if (s->proxy_only) {
    return;
  }
  // Active paramodulation target subterms: exact same positions as cnf_gen_paramod.
  for (u32 j = 0; j < c->n_lits && s->idx_on; j++) {
    if (!cnf_elig(s, id, j)) continue;
    Term ta = c->lits[j].atom;
    if (s->sup_on && cnf_has_ordering(s) && fol_atom_is_eq(ta)) {
      KboCmp tc = cnf_compare(s, term_ctr_at(ta, 0u), term_ctr_at(ta, 1u));
      if (tc != KBO_LT) cnf_idx_sub_insert_term(s, term_ctr_at(ta, 0u), 1u, id);
      if (tc != KBO_GT) cnf_idx_sub_insert_term(s, term_ctr_at(ta, 1u), 1u, id);
    } else {
      cnf_idx_sub_insert_term(s, ta, 0u, id);
    }
  }
  // Active paramodulation source sides: indexed by rewriting-side root label.
  u8 peq = cnf_clause_is_peq(s, id);
  s->cpeq[id] = peq;
  if (peq && s->idx_on) {
    u8 pushed_var = 0u;
    for (u32 i = 0; i < c->n_lits && s->idx_on; i++) {
      if (c->lits[i].sign != 0u || !fol_atom_is_eq(c->lits[i].atom)) continue;
      if (!cnf_elig(s, id, i)) continue;
      Term es = term_ctr_at(c->lits[i].atom, 0u);
      Term et = term_ctr_at(c->lits[i].atom, 1u);
      u32 dirs = cnf_paramod_dirs(s, c, i);
      u8 allow_fwd = (u8)(dirs & 1u), allow_rev = (u8)(dirs >> 1);
      for (u32 dir = 0u; dir < 2u && s->idx_on; dir++) {
        if ((dir == 0u && !allow_fwd) || (dir == 1u && !allow_rev)) continue;
        Term side = (dir == 0u) ? es : et;
        if (term_tag(side) == TAG_CTR) {
          if (!cnf_idx_push_unique(&s->idx_peq_lhs, 1ull + (u64)term_ext(side), (u64)id)) {
            cnf_idx_disable(s);
          }
        } else if (!pushed_var) {
          pushed_var = 1u;
          if (!cnf_u32_push(&s->idx_peq_var, &s->n_peq_var, &s->cap_peq_var, id)) {
            cnf_idx_disable(s);
          }
        }
      }
    }
  }
}

// Rebuild the active-side index from the active list (after a
// cnf_set_* config change moved literal eligibility).  Also refreshes
// the activation ordinals the candidate sort keys off.
static void cnf_idx_rebuild(CnfState *s) {
  cnf_idx_reset(&s->idx_res);
  cnf_idx_reset(&s->idx_sub);
  cnf_idx_reset(&s->idx_peq_lhs);
  cnf_idx_reset(&s->idx_unit);
  s->n_peq_var = s->n_fb = 0u;
  for (u32 k = 0; k < s->n_active && s->idx_on; k++) {
    u32 id = s->active[k];
    s->cact[id] = k;
    cnf_idx_activate(s, id);
  }
  s->idx_res_valid = 1u;
}

typedef struct {
  CnfState *s;
  u32       given_id;
  u32       active_snapshot;
  u32       epoch;
  u32       n_touched;
  u8        sparse;
  u8        sos_skip;
  u32       seen_lab[64];
  u32       n_seen_lab;
} CnfIdxPartnerCtx;

static inline void cnf_idx_stamp(CnfIdxPartnerCtx *ctx, u32 id, u8 bit) {
  CnfState *s = ctx->s;
  if (id == ctx->given_id || s->clauses[id] == NULL) {
    return;
  }
  if (ctx->sos_skip && !cnf_goal(s, id)) {
    return;
  }
  if (s->cstamp[id] != ctx->epoch) {
    s->cstamp[id] = ctx->epoch;
    s->cflag[id] = bit;
    if (ctx->sparse) {
      if (ctx->n_touched >= s->cap_touched) {
        if (ctx->n_touched * 8u >= ctx->active_snapshot) {
          ctx->sparse = 0u;
          return;
        }
        u32 nc = (s->cap_touched == 0u) ? 64u : s->cap_touched * 2u;
        void *nt = realloc(s->ctouched, (size_t)nc * sizeof(u32));
        if (nt == NULL) {
          ctx->sparse = 0u;
          return;
        }
        s->ctouched = (u32 *)nt;
        s->cap_touched = nc;
      }
      s->ctouched[ctx->n_touched++] = id;
    }
  } else {
    s->cflag[id] |= bit;
  }
}

static void cnf_idx_stamp_bucket(CnfIdxPartnerCtx *ctx, const FolIdx *ix,
                                 u64 key, u8 bit, u8 shift8) {
  const FolIdxBucket *b = cnf_idx_bucket((FolIdx *)ix, key, 0u);
  if (b == NULL) {
    return;
  }
  for (u32 e = 0; e < b->n; e++) {
    u32 id = shift8 ? (u32)(b->ents[e] >> 8) : (u32)b->ents[e];
    cnf_idx_stamp(ctx, id, bit);
  }
}

static void cnf_idx_stamp_sub_sources(CnfIdxPartnerCtx *ctx, Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  u32 lab = term_ext(t);
  u8 dup = 0u;
  for (u32 k = 0; k < ctx->n_seen_lab; k++) {
    if (ctx->seen_lab[k] == lab) {
      dup = 1u;
      break;
    }
  }
  if (!dup) {
    if (ctx->n_seen_lab < 64u) {
      ctx->seen_lab[ctx->n_seen_lab++] = lab;
    }
    cnf_idx_stamp_bucket(ctx, &ctx->s->idx_peq_lhs, 1ull + (u64)lab, 4u, 0u);
  }
  if (depth >= CP_MAX_DEPTH) {
    return;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    cnf_idx_stamp_sub_sources(ctx, term_ctr_at(t, i), depth + 1u);
  }
}

// Sort touched active clause ids by activation ordinal (cact) so the sparse
// path visits partners in exact activation order.
static void cnf_sort_by_cact(const u32 *cact, u32 *arr, u32 n) {
  if (n <= 1u) {
    return;
  }
  if (n <= 32u) {
    for (u32 i = 1u; i < n; i++) {
      u32 v = arr[i];
      u32 kv = cact[v];
      u32 j = i;
      while (j > 0u && cact[arr[j - 1u]] > kv) {
        arr[j] = arr[j - 1u];
        j--;
      }
      arr[j] = v;
    }
    return;
  }
  // Bottom-up heapsort: guaranteed O(n log n), zero extra allocation.
  for (u32 start = n / 2u; start > 0u; ) {
    start--;
    u32 root = start;
    for (;;) {
      u32 child = root * 2u + 1u;
      if (child >= n) break;
      if (child + 1u < n && cact[arr[child]] < cact[arr[child + 1u]]) {
        child++;
      }
      if (cact[arr[root]] < cact[arr[child]]) {
        u32 tmp = arr[root]; arr[root] = arr[child]; arr[child] = tmp;
        root = child;
      } else {
        break;
      }
    }
  }
  for (u32 end = n - 1u; end > 0u; end--) {
    u32 tmp = arr[end]; arr[end] = arr[0]; arr[0] = tmp;
    u32 root = 0u;
    for (;;) {
      u32 child = root * 2u + 1u;
      if (child >= end) break;
      if (child + 1u < end && cact[arr[child]] < cact[arr[child + 1u]]) {
        child++;
      }
      if (cact[arr[root]] < cact[arr[child]]) {
        u32 t2 = arr[root]; arr[root] = arr[child]; arr[child] = t2;
        root = child;
      } else {
        break;
      }
    }
  }
}

// Indexed cross-inference dispatch for the given clause. Retrieves exact
// partner supersets for resolution (bit 1), given->active paramodulation
// (bit 2), and active->given paramodulation (bit 4), then visits matched
// active clauses in activation order.
static u8 cnf_idx_partners(CnfState *s, u32 given_id, u32 active_snapshot) {
  const FolClause *g = s->clauses[given_id];
  if (g == NULL || !s->idx_on) return 0u;
  if (++s->idx_epoch == 0u) {
    memset(s->cstamp, 0, (size_t)s->cap * sizeof(u32));
    s->idx_epoch = 1u;
  }
  u32 epoch = s->idx_epoch;
  u8 res_all = s->cfbl[given_id];
  u8 pga_all = 0u;
  CnfIdxPartnerCtx ctx = {
    .s = s,
    .given_id = given_id,
    .active_snapshot = active_snapshot,
    .epoch = epoch,
    .n_touched = 0u,
    .sparse = (u8)(!res_all && active_snapshot > 16u),
    .sos_skip = (u8)(s->sos_on == 1u && !cnf_goal(s, given_id)),
    .n_seen_lab = 0u,
  };
  // 1. Resolution partners (bit 1).
  if (!res_all) {
    for (u32 i = 0; i < g->n_lits; i++) {
      if (!cnf_elig(s, given_id, i)) continue;
      u64 k = cnf_idx_key(g->lits[i].atom, (u8)(1u - g->lits[i].sign));
      cnf_idx_stamp_bucket(&ctx, &s->idx_res, k, 1u, 1u);
    }
    for (u32 e = 0; e < s->n_fb; e++) {
      cnf_idx_stamp(&ctx, s->idx_fb[e], 1u);
    }
  }
  // 2. given -> active paramodulation targets (bit 2).
  if (s->cpeq[given_id]) {
    for (u32 i = 0; i < g->n_lits; i++) {
      if (g->lits[i].sign != 0u || !fol_atom_is_eq(g->lits[i].atom)) continue;
      if (!cnf_elig(s, given_id, i)) continue;
      Term es = term_ctr_at(g->lits[i].atom, 0u);
      Term et = term_ctr_at(g->lits[i].atom, 1u);
      u32 dirs = cnf_paramod_dirs(s, g, i);
      u8 allow_fwd = (u8)(dirs & 1u), allow_rev = (u8)(dirs >> 1);
      for (u32 dir = 0u; dir < 2u; dir++) {
        if ((dir == 0u && !allow_fwd) || (dir == 1u && !allow_rev)) continue;
        Term side = (dir == 0u) ? es : et;
        if (term_tag(side) == TAG_CTR) {
          cnf_idx_stamp_bucket(&ctx, &s->idx_sub, 1ull + (u64)term_ext(side), 2u, 0u);
        } else {
          pga_all = 1u;
          ctx.sparse = 0u;
        }
      }
    }
  }
  // 3. active -> given paramodulation sources (bit 4).
  for (u32 j = 0; j < g->n_lits; j++) {
    if (!cnf_elig(s, given_id, j)) continue;
    Term ta = g->lits[j].atom;
    if (s->sup_on && cnf_has_ordering(s) && fol_atom_is_eq(ta)) {
      KboCmp tc = cnf_compare(s, term_ctr_at(ta, 0u), term_ctr_at(ta, 1u));
      if (tc != KBO_LT) cnf_idx_stamp_sub_sources(&ctx, term_ctr_at(ta, 0u), 1u);
      if (tc != KBO_GT) cnf_idx_stamp_sub_sources(&ctx, term_ctr_at(ta, 1u), 1u);
    } else {
      cnf_idx_stamp_sub_sources(&ctx, ta, 0u);
    }
  }
  for (u32 e = 0; e < s->n_peq_var; e++) {
    cnf_idx_stamp(&ctx, s->idx_peq_var[e], 4u);
  }

  if (ctx.sparse && !res_all && !pga_all && ctx.n_touched * 8u < active_snapshot) {
    cnf_sort_by_cact(s->cact, s->ctouched, ctx.n_touched);
    for (u32 k = 0; k < ctx.n_touched; k++) {
      if (!cnf_is_active(s, given_id) && cnf_park(s, given_id)) return 1u;
      u32 a_id = s->ctouched[k];
      if (a_id == given_id || s->clauses[a_id] == NULL || s->cstale[a_id]) continue;
      if (!cnf_is_active(s, a_id) && cnf_park(s, a_id)) continue;
      u8 fl = s->cflag[a_id];
      if (fl & 1u) {
        cnf_gen_resolution(s, given_id, a_id);
        if (s->status != ATP_RUNNING) return 1u;
      }
      if (fl & 2u) {
        cnf_gen_paramod(s, given_id, a_id);
        if (s->status != ATP_RUNNING) return 1u;
      }
      if (fl & 4u) {
        cnf_gen_paramod(s, a_id, given_id);
        if (s->status != ATP_RUNNING) return 1u;
      }
    }
    return 1u;
  }

  for (u32 k = 0; k < active_snapshot; k++) {
    if (!cnf_is_active(s, given_id) && cnf_park(s, given_id)) return 1u;
    u32 a_id = s->active[k];
    if (a_id == given_id) continue;
    u8 fl = (s->cstamp[a_id] == epoch) ? s->cflag[a_id] : 0u;
    if (!res_all && !pga_all && fl == 0u) continue;
    if (s->clauses[a_id] == NULL || s->cstale[a_id]) continue;
    if (ctx.sos_skip && !cnf_goal(s, a_id)) continue;
    if (!cnf_is_active(s, a_id) && cnf_park(s, a_id)) continue;
    if (res_all || (fl & 1u)) {
      cnf_gen_resolution(s, given_id, a_id);
      if (s->status != ATP_RUNNING) return 1u;
    }
    if (pga_all || (fl & 2u)) {
      cnf_gen_paramod(s, given_id, a_id);
      if (s->status != ATP_RUNNING) return 1u;
    }
    if (fl & 4u) {
      cnf_gen_paramod(s, a_id, given_id);
      if (s->status != ATP_RUNNING) return 1u;
    }
  }
  return 1u;
}

// --- Vampire's split passive queues -------------------------------------
//
// Saturation/SaturationAlgorithm.cpp:131-203 nests them: the positive
// literal split queue (plsq) holds sine level split queues (slsq), which
// hold AVATAR split queues (avsq), which hold theory split queues (thsq),
// which hold age/weight containers
// (Saturation/AWPassiveClauseContainers.cpp), each with its own queues and
// balance.  Saturation/PredicateSplitPassiveClauseContainers.cpp: a split
// queue adds a clause to the first queue whose cutoff its feature does not
// exceed, under the layered arrangement to every queue after it too, and
// picks by weighted round robin: the queue of least balance (the first of
// equal ones) gains its inverted ratio, every balance loses that least one,
// and an empty queue passes the pick to the next nonempty one to the right,
// else to the left.  A clause enters at the next pick, when its split set
// and goal mark are final; once picked it drops out of the other heaps
// when it surfaces there.  Every queue keeps getting picks, so a clause
// waits but is never left out: an empty tree is an empty passive set.

#include <float.h>

enum { CNF_SQ_POS, CNF_SQ_SINE, CNF_SQ_AVATAR, CNF_SQ_THEORY, CNF_SQ_GROUND_UNIT, CNF_SQ_LEVELS };

typedef struct {
  u32         *h;
  u32          n, cap;
  CnfLrsOrder *order;
} CnfSqHeap;

typedef struct {
  CnfSqHeap w;         // Vampire's WeightQueue (cnf_pq_less)
  CnfSqHeap a;         // its AgeQueue (cnf_apq_less)
  i32       balance;   // Vampire's age/weight balance
  u32       picks;     // the engine's age:weight cycle
  CnfLrsLimits limits;
} CnfSqLeaf;

typedef struct {
  u8    feat;
  u8    layered;
  u32   n;
  float cut[CNF_SQ_MAX];
  u32   inv[CNF_SQ_MAX];
} CnfSqLevel;

typedef struct {
  CnfLrsOrder order[2];
  CnfLrsWalk  walk[2];
  i32         balance;
} CnfSqSimLeaf;

typedef struct {
  CnfSqSimLeaf *leaf;
  u32          *bal;
} CnfSqSim;

struct CnfSq {
  u32        nlev;
  CnfSqLevel lev[CNF_SQ_LEVELS];
  u32        span[CNF_SQ_LEVELS + 1];  // leaves under one node of each level
  u32        boff[CNF_SQ_LEVELS];      // each level's balances in bal
  u32       *bal;
  CnfSqLeaf *leaf;
  u8         lrs_active;
  CnfSqSim   sim;
  u32       *pend;       // clauses that enter at the next pick
  u32        npend, cappend;
  u8        *sine;
  u32        sine_cap;
  u8         use_sine, input_sine, trace;
  u8         nicw;
  u8         input_theory;
  u32        theory_d, theory_cap;
  double    *theory_score;
  u32       *weight_key;
  u32        weight_cap;
};

typedef u8 (*CnfSqLess)(const CnfState *s, u32 a, u32 b);

static u8 cnf_sq_heap_push(const CnfState *s, CnfSqHeap *q, u32 id, CnfSqLess less) {
  if (q->n >= q->cap) {
    u32  nc = (q->cap == 0u) ? 64u : 2u * q->cap;
    u32 *nh = (u32 *)realloc(q->h, (size_t)nc * sizeof(u32));
    if (nh == NULL) {
      return 0u;
    }
    q->h   = nh;
    q->cap = nc;
  }
  if (q->order != NULL) {
    cnf_lrs_order_push(q->order, id);
  }
  u32 i = q->n++;
  q->h[i] = id;
  while (i > 0u) {
    u32 p = (i - 1u) / 2u;
    if (!less(s, q->h[i], q->h[p])) {
      break;
    }
    u32 t = q->h[i];
    q->h[i] = q->h[p];
    q->h[p] = t;
    i = p;
  }
  return 1u;
}

static void cnf_sq_heap_drop(const CnfState *s, CnfSqHeap *q, CnfSqLess less) {
  if (q->order != NULL) {
    cnf_lrs_order_pop(s, q->order, q->h[0]);
  }
  q->n--;
  if (q->n == 0u) {
    return;
  }
  q->h[0] = q->h[q->n];
  u32 i = 0u;
  for (;;) {
    u32 l = 2u * i + 1u, r = l + 1u, m = i;
    if (l < q->n && less(s, q->h[l], q->h[m])) {
      m = l;
    }
    if (r < q->n && less(s, q->h[r], q->h[m])) {
      m = r;
    }
    if (m == i) {
      break;
    }
    u32 t = q->h[i];
    q->h[i] = q->h[m];
    q->h[m] = t;
    i = m;
  }
}

// The heap's first clause still passive; picked, deleted, parked
// (inactive under the model) and LRS-discarded entries drop off.
static u32 cnf_sq_heap_top(CnfState *s, CnfSqHeap *q, CnfSqLess less) {
  while (q->n > 0u) {
    u32 id = q->h[0];
    if (s->clauses[id] != NULL && !s->cpicked[id] && !s->cstale[id] &&
        !cnf_lrs_discard(s, id) && (cnf_is_active(s, id) || !cnf_park(s, id))) {
      return id;
    }
    cnf_sq_heap_drop(s, q, less);
  }
  return ~0u;
}

static u8 cnf_sq_pend(CnfState *s, u32 id) {
  struct CnfSq *q = s->sq;
  if (q->npend >= q->cappend) {
    u32  nc = (q->cappend == 0u) ? 256u : 2u * q->cappend;
    u32 *np = (u32 *)realloc(q->pend, (size_t)nc * sizeof(u32));
    if (np == NULL) {
      return 0u;
    }
    q->pend    = np;
    q->cappend = nc;
  }
  q->pend[q->npend++] = id;
  return 1u;
}

static void cnf_sq_sim_free(struct CnfSq *q) {
  if (q->sim.leaf != NULL) {
    for (u32 i = 0u; i < q->span[0]; i++) {
      cnf_lrs_order_free(&q->sim.leaf[i].order[0]);
      cnf_lrs_order_free(&q->sim.leaf[i].order[1]);
      q->leaf[i].a.order = q->leaf[i].w.order = NULL;
    }
    free(q->sim.leaf);
    q->sim = (CnfSqSim){0};
  }
}

static void cnf_sq_free(struct CnfSq *q) {
  if (q == NULL) {
    return;
  }
  cnf_sq_sim_free(q);
  for (u32 i = 0u; q->leaf != NULL && i < q->span[0]; i++) {
    free(q->leaf[i].w.h);
    free(q->leaf[i].a.h);
  }
  free(q->leaf);
  free(q->bal);
  free(q->pend);
  free(q->sine);
  free(q->theory_score);
  free(q->weight_key);
  free(q);
}

static void cnf_sq_disable(CnfState *s) {
  cnf_sq_free(s->sq);
  s->sq = NULL;
}

static u8 cnf_sq_store_theory(CnfState *s, u32 id, u32 main) {
  struct CnfSq *q = s->sq;
  if (id >= q->theory_cap) {
    double *scores = realloc(q->theory_score, (size_t)s->cap * sizeof *scores);
    if (scores == NULL) {
      return 0u;
    }
    q->theory_score = scores;
    q->theory_cap = s->cap;
  }
  const FolTrace *trace = &s->trace[id];
  u32 a = trace->parent_a, b = trace->parent_b;
  double score;
  if (a == FOL_NO_PARENT && b == FOL_NO_PARENT) {
    score = trace->rule == FOL_INF_INPUT && q->input_theory ? (double)q->theory_d - 1.0 : -1.0;
  } else if (main != FOL_NO_PARENT) {
    score = q->theory_score[main];
  } else if (trace->rule == FOL_INF_DEMOD && b != FOL_NO_PARENT) {
    score = q->theory_score[b];
  } else {
    double left  = a == FOL_NO_PARENT ? 0.0 : q->theory_score[a];
    double right = b == FOL_NO_PARENT ? 0.0 : q->theory_score[b];
    // d * theory_leaves - all_leaves is additive across generating parents.
    score = left + right;
  }
  q->theory_score[id] = isfinite(score) ? score : copysign(DBL_MAX, score);
  return 1u;
}

static u8 cnf_sq_sine(const struct CnfSq *q, u32 a, u32 b) {
  u8 left  = a == FOL_NO_PARENT ? UINT8_MAX : q->sine[a];
  u8 right = b == FOL_NO_PARENT ? UINT8_MAX : q->sine[b];
  return left < right ? left : right;
}

static void cnf_sq_store(CnfState *s, u32 id, u32 main) {
  struct CnfSq *q = s->sq;
  if (q->use_sine) {
    if (id >= q->sine_cap) {
      u8 *levels = (u8 *)realloc(q->sine, s->cap);
      if (levels == NULL) {
        cnf_sq_disable(s);
        return;
      }
      q->sine = levels;
      q->sine_cap = s->cap;
    }
    const FolTrace *trace = &s->trace[id];
    u32 a = trace->parent_a, b = trace->parent_b;
    q->sine[id] = trace->rule == FOL_INF_INPUT ? q->input_sine : cnf_sq_sine(q, a, b);
  }
  if ((q->theory_d != 0u && !cnf_sq_store_theory(s, id, main)) || !cnf_sq_pend(s, id)) {
    cnf_sq_disable(s);
  }
}

static u32 cnf_selection_key(const CnfState *s, u32 id) {
  if (s->sq == NULL || !s->sq->nicw) {
    return s->cpri[id];
  }
  u32 guards = 0u;
  (void)cnf_aset_list(s, s->cassume[id], &guards);
  return cnf_pri_key(s, s->clauses[id], s->cweight[id] + guards, s->cgoal[id]);
}

static u8 cnf_sq_weight_less(const CnfState *s, u32 a, u32 b) {
  const u32 *key = s->sq->nicw ? s->sq->weight_key : s->cpri;
  return cnf_pq_less_key(s, a, b, key[a], key[b]);
}

static u8 cnf_sq_age_less(const CnfState *s, u32 a, u32 b) {
  const u32 *key = s->sq->nicw ? s->sq->weight_key : s->cpri;
  return cnf_apq_less_key(s, a, b, key[a], key[b]);
}

// The feature a split queue sorts by: the positive literals
// (PositiveLiteralMultiSplitPassiveClauseContainer), the SInE level
// (SineLevel...), the size of the split set (AvatarMultiSplit...) or
// the signed theory-axiom ancestry score (TheoryMultiSplit...).
static double cnf_sq_feature(const CnfState *s, u8 feat, u32 id) {
  switch (feat) {
    case CNF_SQ_POS:
      return (float)(s->clitcnt[id] >> 8);
    case CNF_SQ_SINE:
      return (float)s->sq->sine[id];
    case CNF_SQ_THEORY:
      return s->sq->theory_score[id];
    case CNF_SQ_GROUND_UNIT:
      return s->clauses[id]->n_lits == 1u && s->cnvars[id] == 0u ? 0.0 : 1.0;
    default: {
      u32 n = 0u;
      (void)cnf_aset_list(s, s->cassume[id], &n);
      return (float)n;
    }
  }
}

static u32 cnf_sq_bucket(const CnfSqLevel *v, double x) {
  u32 best = 0u;
  while (best + 1u < v->n && x > v->cut[best]) {
    best++;
  }
  return best;
}

// PredicateSplitPassiveClauseContainer::exceeds{Age,Weight,All}Limits
// (:367-424). A complete clause enters its own bucket or that bucket
// and all higher ones. During construction we only have lower bounds,
// so even disjoint queues must consider all higher buckets.
static u8 cnf_sq_lrs_exceeds(const struct CnfSq *q, u32 level, u32 base, u32 pos, u8 sine,
                             u32 age, u32 weight, u32 *early_cap) {
  if (level == q->nlev) {
    const CnfLrsLimits *lim = &q->leaf[base].limits;
    if (early_cap != NULL) {
      if (age <= lim->age || lim->weight == ~0u) {
        return 0u;
      }
      if (*early_cap < lim->weight) {
        *early_cap = lim->weight;
      }
      return 1u;
    }
    return weight > lim->weight &&
           (age > lim->age || (age == lim->age && weight > lim->age_weight));
  }
  const CnfSqLevel *v = &q->lev[level];
  u32 best = cnf_sq_bucket(v, v->feat == CNF_SQ_POS ? pos : sine);
  u32 end = v->layered || early_cap != NULL ? v->n : best + 1u;
  for (u32 i = best; i < end; i++) {
    u32 child = base + i * q->span[level + 1u];
    if (!cnf_sq_lrs_exceeds(q, level + 1u, child, pos, sine, age, weight, early_cap)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_lrs_excludes(const CnfState *s, const FolClause *c, FolInference rule,
                           u32 a, u32 b, u32 age, u32 weight) {
  const struct CnfSq *q = s->sq;
  if (q == NULL) {
    return cnf_lrs_outside_limits(s, age, weight);
  }
  u8 sine = !q->use_sine ? 0u : rule == FOL_INF_INPUT ? q->input_sine : cnf_sq_sine(q, a, b);
  return q->lrs_active && cnf_sq_lrs_exceeds(q, 0u, 0u, cnf_clause_litcnt(c) >> 8, sine,
                                              age, weight, NULL);
}

static u32 cnf_lrs_paramod_cap(const CnfState *s, u32 rw, u32 eq) {
  u32 age = cnf_inference_age(s, FOL_INF_PARAMOD, rw, eq, CNF_AGE_GENERATED);
  const struct CnfSq *q = s->sq;
  if (q == NULL) {
    return age > s->lrs_age_cap ? s->lrs_wcap : ~0u;
  }
  u32 left = s->clitcnt[rw] >> 8, right = s->clitcnt[eq] >> 8;
  u32 pos = right > left ? right - 1u : left;
  u8 sine = q->use_sine ? cnf_sq_sine(q, rw, eq) : 0u;
  u32 cap = 0u;
  return cnf_sq_lrs_exceeds(q, 0u, 0u, pos, sine, age, 0u, &cap) ? cap : ~0u;
}

static u8 cnf_sq_add_at(CnfState *s, u32 l, u32 base, u32 id) {
  struct CnfSq *q = s->sq;
  if (l == q->nlev) {
    CnfSqLeaf *f = &q->leaf[base];
    return cnf_sq_heap_push(s, &f->w, id, cnf_sq_weight_less) &&
           cnf_sq_heap_push(s, &f->a, id, cnf_sq_age_less);
  }
  const CnfSqLevel *v = &q->lev[l];
  u32 best = cnf_sq_bucket(v, cnf_sq_feature(s, v->feat, id));
  u32 end = v->layered ? v->n : best + 1u;
  for (u32 i = best; i < end; i++) {
    if (!cnf_sq_add_at(s, l + 1u, base + i * q->span[l + 1u], id)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_sq_empty(CnfState *s, CnfSqSim *sim, u32 l, u32 base) {
  struct CnfSq *q = s->sq;
  if (l == q->nlev) {
    if (sim != NULL) {
      return cnf_lrs_walk_head(s, &sim->leaf[base].walk[0], s->lrs_epoch | CNF_LRS_PICKED) == ~0u;
    }
    return cnf_sq_heap_top(s, &q->leaf[base].w, cnf_sq_weight_less) == ~0u;
  }
  for (u32 i = 0u; i < q->lev[l].n; i++) {
    if (!cnf_sq_empty(s, sim, l + 1u, base + i * q->span[l + 1u])) {
      return 0u;
    }
  }
  return 1u;
}

static u32 cnf_sq_take(CnfState *s, CnfSqLeaf *leaf, u8 age_turn) {
  CnfSqHeap *q = age_turn ? &leaf->a : &leaf->w;
  CnfSqLess less = age_turn ? cnf_sq_age_less : cnf_sq_weight_less;
  u32 id = cnf_sq_heap_top(s, q, less);
  if (id != ~0u) {
    cnf_sq_heap_drop(s, q, less);
  }
  return id;
}

// AWPassiveClauseContainer::popSelected under Vampire's container (vq),
// else the engine's age:weight cycle, per container.
static u32 cnf_sq_leaf_pop(CnfState *s, u32 leaf) {
  CnfSqLeaf *f = &s->sq->leaf[leaf];
  u8 age_turn;
  if (s->vq_on) {
    age_turn = cnf_vq_age_turn(s, &f->balance);
  } else if (s->awr_age + s->awr_wt > 0u) {
    f->picks++;
    age_turn = (f->picks % (s->awr_age + s->awr_wt)) < s->awr_age;
  } else {
    f->picks++;
    age_turn = (s->age_ratio != 0u && (f->picks % s->age_ratio) == 0u) ? 1u : 0u;
  }
  u32 id = cnf_sq_take(s, f, age_turn);
  if (id == ~0u) {
    id = cnf_sq_take(s, f, !age_turn);
  }
  if (id != ~0u && s->sq->trace) {
    const struct CnfSq *sq = s->sq;
    const char *names[] = {"plsq", "slsq", "avsq", "thsq", "gusq"};
    fprintf(stderr, "[TSQ] pick id=%u", id);
    for (u32 l = 0u; l < sq->nlev; l++) {
      const CnfSqLevel *v = &sq->lev[l];
      u32 bucket = (leaf / sq->span[l + 1u]) % v->n;
      fprintf(stderr, " %s=%u:%g", names[v->feat], bucket, cnf_sq_feature(s, v->feat, id));
    }
    fputc('\n', stderr);
  }
  return id;
}

static u32 cnf_sq_pop_at(CnfState *s, CnfSqSim *sim, u32 l, u32 base) {
  struct CnfSq *q = s->sq;
  if (l == q->nlev) {
    if (sim == NULL) {
      return cnf_sq_leaf_pop(s, base);
    }
    CnfSqSimLeaf *f = &sim->leaf[base];
    CnfLrsWalk *w = &f->walk[cnf_vq_age_turn(s, &f->balance)];
    u32 id = cnf_lrs_walk_head(s, w, s->lrs_epoch | CNF_LRS_PICKED);
    if (id != ~0u) {
      w->i++;
    }
    return id;
  }
  const CnfSqLevel *v = &q->lev[l];
  u32 *b  = (sim ? sim->bal : q->bal) + q->boff[l] + (base / q->span[l]) * v->n;
  u32  qi = 0u;
  for (u32 i = 1u; i < v->n; i++) {
    if (b[i] < b[qi]) {
      qi = i;
    }
  }
  u32 least = b[qi];
  b[qi] += v->inv[qi];
  for (u32 i = 0u; i < v->n; i++) {
    b[i] -= least;
  }
  u32 span = q->span[l + 1u];
  u32 cur  = qi;
  while (cur < v->n && cnf_sq_empty(s, sim, l + 1u, base + cur * span)) {
    cur++;
  }
  if (cur == v->n) {
    cur = qi;
    do {
      if (cur == 0u) {
        return ~0u;
      }
      cur--;
    } while (cnf_sq_empty(s, sim, l + 1u, base + cur * span));
  }
  return cnf_sq_pop_at(s, sim, l + 1u, base + cur * span);
}

// Compute selection keys only after AVATAR has finalized the split set.
static u8 cnf_sq_flush(CnfState *s) {
  struct CnfSq *q = s->sq;
  if (q->nicw && q->weight_cap < s->n) {
    u32 *key = (u32 *)realloc(q->weight_key, (size_t)s->cap * sizeof(u32));
    if (key == NULL) {
      cnf_sq_disable(s);
      return 0u;
    }
    q->weight_key = key;
    q->weight_cap = s->cap;
  }
  for (u32 k = 0u; k < q->npend; k++) {
    u32 id = q->pend[k];
    if (s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id]) {
      continue;
    }
    if (q->nicw) {
      q->weight_key[id] = cnf_selection_key(s, id);
    }
    if (!cnf_sq_add_at(s, 0u, 0u, id)) {
      cnf_sq_disable(s);
      return 0u;
    }
  }
  q->npend = 0u;
  return 1u;
}

static void cnf_sq_lrs_reset(CnfState *s) {
  if (s->sq != NULL) {
    s->sq->lrs_active = 0u;
    cnf_sq_sim_free(s->sq);
  }
}

static u8 cnf_sq_lrs_active(const CnfState *s) {
  return s->sq != NULL && s->sq->lrs_active;
}

// PredicateSplitPassiveClauseContainer::simulationInit through
// setLimitsFromSimulation (:246-330). Each leaf keeps its two sorted
// orders. A pick is marked once across all layered copies.
static void cnf_sq_lrs_tick(CnfState *s, u32 reach) {
  struct CnfSq *q = s->sq;
  q->lrs_active = 0u;
  if (!s->vq_on || !s->age_depth || s->s2a_coeff != 0u || s->slsq_cutoff != 0u ||
      !cnf_lrs_unbranched(s) || s->lrs_retroactive || q->nicw || q->nlev == 0u ||
      reach >= s->n || s->awr_age > INT32_MAX || s->awr_wt > INT32_MAX ||
      cnf_lrs_joint_late()) {
    return;
  }
  for (u32 l = 0; l < q->nlev; l++) {
    if (q->lev[l].feat != CNF_SQ_POS && q->lev[l].feat != CNF_SQ_SINE) {
      return;
    }
  }
  if (!cnf_sq_flush(s)) {
    return;
  }
  u32 leaves = q->span[0], nb = q->boff[q->nlev - 1u] + leaves;
  size_t bytes = leaves * sizeof(CnfSqSimLeaf) + nb * sizeof(u32);
  size_t entries = 0u;
  for (u32 i = 0; i < leaves; i++) {
    entries += (size_t)q->leaf[i].a.n + q->leaf[i].w.n;
  }
  if (bytes + s->n * sizeof(u16) + entries * 4u * sizeof(u32) > CNF_LRS_SCRATCH_BYTES ||
      !cnf_lrs_marks_begin(s)) {
    cnf_sq_sim_free(q);
    return;
  }
  CnfSqSim *sim = &q->sim;
  if (sim->leaf == NULL) {
    sim->leaf = (CnfSqSimLeaf *)calloc(1u, bytes);
    if (sim->leaf == NULL) {
      return;
    }
    sim->bal = (u32 *)(sim->leaf + leaves);
    for (u32 i = 0; i < leaves; i++) {
      q->leaf[i].w.order = &sim->leaf[i].order[0];
      q->leaf[i].a.order = &sim->leaf[i].order[1];
    }
  }
  memcpy(sim->bal, q->bal, nb * sizeof(u32));
  for (u32 i = 0; i < leaves; i++) {
    CnfSqSimLeaf *f = &sim->leaf[i];
    f->balance = q->leaf[i].balance;
    for (u32 j = 0; j < 2u; j++) {
      CnfSqHeap *heap = j ? &q->leaf[i].a : &q->leaf[i].w;
      CnfLrsLess less = j ? cnf_sq_age_less : cnf_sq_weight_less;
      if (!cnf_lrs_order_sync(s, heap->order, heap->h, heap->n, less)) {
        cnf_sq_sim_free(q);
        return;
      }
      f->walk[j] = (CnfLrsWalk){heap->order, heap->order->head};
    }
  }
  u32 picks = 0u;
  while (picks < reach) {
    if ((picks & 127u) == 0u && cnf_lrs_joint_late()) {
      break;
    }
    u32 id = cnf_sq_pop_at(s, sim, 0u, 0u);
    if (id == ~0u) {
      break;
    }
    s->lrs_marks[id] = s->lrs_epoch | CNF_LRS_PICKED;
    picks++;
  }
  u8 active = 0u;
  for (u32 i = 0; i < leaves && !g_cnf_late; i++) {
    CnfLrsLimits lim = cnf_lrs_walk_limits(s, sim->leaf[i].walk, picks);
    q->leaf[i].limits = lim;
    active |= lim.age != ~0u || lim.weight != ~0u;
  }
  q->lrs_active = !g_cnf_late && active;
  if (getenv("THVM_TPTP_TRACE") != NULL && q->lrs_active) {
    fprintf(stderr, "tptp clausal LRS split: reach=%u picks=%u leaves=%u\n", reach, picks, leaves);
  }
}

static u32 cnf_sq_pop(CnfState *s) {
  if (!cnf_sq_flush(s) || cnf_sq_empty(s, NULL, 0u, 0u)) {
    return ~0u;
  }
  u32 id = cnf_sq_pop_at(s, NULL, 0u, 0u);
  if (id != ~0u) {
    s->cpicked[id] = 1u;
  }
  return id;
}

// Vampire's int lcm of the ratios (PredicateSplitPassiveClauseContainers.cpp
// :58-68, std::lcm): it wraps past INT_MAX, and so do the inverted ratios.
static i32 cnf_sq_lcm(i32 m, u32 n) {
  u32 a = (m < 0) ? 0u - (u32)m : (u32)m;
  u32 x = a, y = n;
  while (y != 0u) {
    u32 t = x % y;
    x = y;
    y = t;
  }
  return (x == 0u) ? 0 : (i32)((a / x) * n);
}

// One level of the nesting from its options; 0 on a combination Vampire
// rejects (Shell/Options.cpp:3700-3790): cutoffs not strictly increasing,
// fewer than two ratios, a zero ratio, or one cutoff short of the ratios.
static u8 cnf_sq_level(CnfSqLevel *v, const CnfSqCfg *c, u8 feat) {
  u32 ncut = c->ncut ? c->ncut : 1u;
  u32 nr   = c->nratio ? c->nratio : 2u;
  if (nr < 2u || nr > CNF_SQ_MAX || ncut + 1u != nr || c->layered > 2u) {
    return 0u;
  }
  v->feat    = feat;
  v->n       = nr;
  v->layered = c->layered == 0u ? (u8)(feat == CNF_SQ_SINE || feat == CNF_SQ_THEORY)
                               : (u8)(c->layered == 1u);
  for (u32 i = 0u; i < ncut; i++) {
    v->cut[i] = c->ncut ? c->cut[i] : 0.0f;
    if (!isfinite(v->cut[i]) || (i > 0u && v->cut[i] <= v->cut[i - 1u])) {
      return 0u;
    }
  }
  v->cut[ncut] = INFINITY;
  u32 ratio[CNF_SQ_MAX];
  for (u32 i = 0u; i < nr; i++) {
    ratio[i] = c->nratio ? c->ratio[i] : (feat == CNF_SQ_POS && i == 1u) ? 4u : 1u;
    if (ratio[i] == 0u || ratio[i] > (u32)INT32_MAX) {
      return 0u;
    }
  }
  i32 lcm = 1;
  for (u32 i = 0u; i < nr; i++) {
    lcm = cnf_sq_lcm(lcm, ratio[i]);
  }
  for (u32 i = 0u; i < nr; i++) {
    v->inv[i] = (u32)(lcm / (i32)ratio[i]);
  }
  return 1u;
}

static u8 cnf_set_passive_queues_theory(CnfState *s, const CnfSqCfg *plsq, const CnfSqCfg *slsq,
                                       const CnfSqCfg *avsq, const CnfSqCfg *thsq,
                                       const CnfSqCfg *gusq, u32 theory_d, u8 nicw) {
  u8 use_theory = thsq != NULL && thsq->on;
  if (s == NULL || (use_theory && s->n != 0u)) {
    return 0u;
  }
  const CnfSqCfg *cfg[CNF_SQ_LEVELS] = {plsq, slsq, avsq, thsq, gusq};
  CnfSqLevel levels[CNF_SQ_LEVELS];
  u32 nlevels = 0u;
  for (u32 k = 0u; k < CNF_SQ_LEVELS; k++) {
    if (cfg[k] != NULL && cfg[k]->on) {
      if (!cnf_sq_level(&levels[nlevels], cfg[k], (u8)k)) {
        return 0u;
      }
      nlevels++;
    }
  }
  if (nlevels == 0u && !nicw) {
    cnf_sq_disable(s);
    return 1u;
  }
  struct CnfSq *q = (struct CnfSq *)calloc(1u, sizeof *q);
  if (q == NULL) {
    return 0u;
  }
  q->nlev = nlevels;
  q->nicw = nicw != 0u;
  q->theory_d = use_theory ? (theory_d == 0u ? 8u : theory_d) : 0u;
  memcpy(q->lev, levels, nlevels * sizeof(CnfSqLevel));
  q->use_sine = slsq != NULL && slsq->on;
  q->input_sine = 0u;
  const char *trace = getenv("THVM_FOL_TRACE_GIVEN");
  q->trace = trace != NULL && trace[0] != '\0' && trace[0] != '0';
  if (q->use_sine) {
    q->sine = (u8 *)malloc(s->cap);
    if (q->sine == NULL) {
      cnf_sq_free(q);
      return 0u;
    }
    q->sine_cap = s->cap;
    if (s->sq != NULL && s->sq->use_sine) {
      memcpy(q->sine, s->sq->sine, s->n);
    } else {
      memset(q->sine, UINT8_MAX, s->n);
    }
  }
  q->span[q->nlev] = 1u;
  for (u32 l = q->nlev; l-- > 0u;) {
    q->span[l] = q->lev[l].n * q->span[l + 1u];
  }
  u32 nb = 0u;
  for (u32 l = 0u; l < q->nlev; l++) {
    q->boff[l] = nb;
    nb += (q->span[0] / q->span[l]) * q->lev[l].n;
  }
  q->bal = (u32 *)calloc(nb != 0u ? nb : 1u, sizeof(u32));
  q->leaf = (CnfSqLeaf *)calloc(q->span[0], sizeof(CnfSqLeaf));
  if (q->bal == NULL || q->leaf == NULL) {
    cnf_sq_free(q);
    return 0u;
  }
  cnf_sq_disable(s);
  s->sq = q;
  for (u32 i = 0u; i < s->n; i++) {
    if (s->clauses[i] != NULL && !s->cpicked[i] && !s->cstale[i] && !cnf_sq_pend(s, i)) {
      cnf_sq_disable(s);
      return 0u;
    }
  }
  return 1u;
}

fn u8 cnf_set_passive_queues(CnfState *s, const CnfSqCfg *plsq, const CnfSqCfg *slsq,
                             const CnfSqCfg *avsq, u8 nicw) {
  return cnf_set_passive_queues_theory(s, plsq, slsq, avsq, NULL, NULL, 0u, nicw);
}

static void cnf_set_queue_theory_source(CnfState *s, u8 introduced) {
  if (s != NULL && s->sq != NULL && s->sq->theory_d != 0u) {
    s->sq->input_theory = introduced;
  }
}

fn u8 cnf_set_split_queues(CnfState *s, const CnfSqCfg *plsq, const CnfSqCfg *slsq,
                           const CnfSqCfg *avsq) {
  return cnf_set_passive_queues(s, plsq, slsq, avsq, 0u);
}

fn void cnf_set_queue_sine(CnfState *s, u8 level) {
  if (s != NULL && s->sq != NULL) {
    s->sq->input_sine = level;
  }
}

// Pop the next given clause.  Default lane: the pick-best heap
// (smallest weight first).  Every age_ratio-th pick the FIFO lane
// supplies the OLDEST surviving passive clause instead, so heavy
// clauses can't starve (fairness).  Entries consumed by the other
// lane (cpicked) or clobbered by backward subsumption (NULL slot)
// are skipped lazily; INACTIVE entries (a FALSE guard in the current
// model) are parked, not consumed -- they re-queue on a model change.
// Returns ~0u when both lanes are empty (with parked clauses pending
// that is the current branch combination's saturation -- a genuine
// model of the input, see the header's TERMINATION note).
static u32 cnf_pop_passive(CnfState *s) {
  if (s->sq != NULL && s->sq->nlev != 0u) {
    u32 id = cnf_sq_pop(s);
    if (s->sq != NULL) {
      return id;
    }
  }
  if (s->sq != NULL && s->slsq_cutoff == 0u) {
    cnf_sq_flush(s);
  }
  s->pick_count++;
  u8 age_turn;
  if (s->vq_on) {
    // Vampire AWPassiveClauseContainer::popSelected/byWeight: a positive
    // balance picks by weight, a negative one by age, zero by weight unless
    // the age share is larger; a weight pick costs the age share, an age
    // pick earns the weight share.
    age_turn = cnf_vq_age_turn(s, &s->vq_balance);
  } else if (s->awr_age + s->awr_wt > 0u) {
    age_turn = (s->pick_count % (s->awr_age + s->awr_wt)) < s->awr_age;
  } else {
    age_turn = (s->age_ratio != 0u &&
                (s->pick_count % s->age_ratio) == 0u) ? 1u : 0u;
  }
  if (s->slsq_cutoff > 0u) {
    // Vampire slsq: split passive picks between bucket 0 (csine <= cutoff)
    // and bucket 1 (csine > cutoff), alternating 1:1.  Fall back to the
    // other bucket if the preferred bucket has no live passive clauses.
    while (s->passive_head < s->n_passive) {
      u32 id = s->passive[s->passive_head];
      if (s->clauses[id] != NULL && !s->cpicked[id]) break;
      s->passive_head++;
    }
    u8 want = s->slsq_turn;
    s->slsq_turn ^= 1u;
    for (u32 pass = 0u; pass < 2u; pass++) {
      u8 b = pass == 0u ? want : (want ^ 1u);
      u32 best_id = ~0u;
      u32 best_pri = UINT32_MAX;
      u32 best_age = UINT32_MAX;
      for (u32 k = s->passive_head; k < s->n_passive; k++) {
        u32 id = s->passive[k];
        if (s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id]) continue;
        u8 cb = (s->csine[id] <= s->slsq_cutoff) ? 0u : 1u;
        if (cb != b) continue;
        if (cnf_lrs_discard(s, id)) continue;
        if (!cnf_is_active(s, id) && cnf_park(s, id)) continue;
        if (age_turn) {
          if (s->age_depth) {
            u32 ag = s->cage[id];
            u32 pr = cnf_selection_key(s, id);
            if (best_id == ~0u || ag < best_age ||
                (ag == best_age && (pr < best_pri || (pr == best_pri && id < best_id)))) {
              best_id = id; best_age = ag; best_pri = pr;
            }
          } else {
            best_id = id;
            break;
          }
        } else {
          u32 pr = cnf_selection_key(s, id);
          if (best_id == ~0u || pr < best_pri || (pr == best_pri && id < best_id)) {
            best_id = id; best_pri = pr;
          }
        }
      }
      if (best_id != ~0u) {
        s->cpicked[best_id] = 1u;
        return best_id;
      }
    }
    return ~0u;
  }
  if (!age_turn) {
    for (;;) {
      u32 id = s->sq != NULL ? cnf_sq_take(s, &s->sq->leaf[0], 0u) : cnf_pq_pop(s);
      if (id == ~0u) break;
      if (s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id]) continue;
      if (cnf_lrs_discard(s, id)) continue;
      if (!cnf_is_active(s, id) && cnf_park(s, id)) continue;
      s->cpicked[id] = 1u;
      return id;
    }
  }
  if (s->age_depth || s->s2a_coeff > 0u) {
    for (;;) {
      u32 id = s->sq != NULL ? cnf_sq_take(s, &s->sq->leaf[0], 1u) : cnf_apq_pop(s);
      if (id == ~0u) {
        break;
      }
      if (s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id]) {
        continue;
      }
      if (cnf_lrs_discard(s, id)) {
        continue;
      }
      if (!cnf_is_active(s, id) && cnf_park(s, id)) {
        continue;
      }
      s->cpicked[id] = 1u;
      return id;
    }
  } else {
  while (s->passive_head < s->n_passive) {
    u32 id = s->passive[s->passive_head++];
    if (s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id]) continue;
    if (cnf_lrs_discard(s, id)) continue;
    if (!cnf_is_active(s, id) && cnf_park(s, id)) continue;
    s->cpicked[id] = 1u;
    return id;
  }
  }
  // Age turn with a drained FIFO: fall back to the heap.
  for (;;) {
    u32 id = s->sq != NULL ? cnf_sq_take(s, &s->sq->leaf[0], 0u) : cnf_pq_pop(s);
    if (id == ~0u) break;
    if (s->clauses[id] == NULL || s->cpicked[id] || s->cstale[id]) continue;
    if (cnf_lrs_discard(s, id)) continue;
    if (!cnf_is_active(s, id) && cnf_park(s, id)) continue;
    s->cpicked[id] = 1u;
    return id;
  }
  return ~0u;
}

// One demod-list slot for unit equation `id`, rewriting side `from` to
// the other side.  ueq_lhs[]/ueq_rhs[] cache the rule renamed apart by
// FOL_RENAME_OFFSET once (see cnf_demodulate_pre); the root-label index
// (cnf_demod_index_insert) lets cnf_forward_demod retrieve only
// same-rooted candidates per subterm position.
static void cnf_ueq_push(CnfState *s, u32 id, u32 from, u8 ori) {
  if (s->n_ueq >= s->cap_ueq) {
    // ueq[]/ueq_lhs[]/ueq_rhs[]/ueq_lhs_mask[] are index-parallel:
    // grow all four to the SAME new capacity in one step.  Calling
    // cnf_grow separately per array would double cap_ueq on the
    // first call, so a later array's own "n_ueq >= cap_ueq" guard
    // would already read false and silently skip its own growth.
    u32 new_cap = s->cap_ueq * 2u;
    u32  *nu = (u32  *)realloc(s->ueq,     (size_t)new_cap * sizeof(u32));
    Term *nl = (Term *)realloc(s->ueq_lhs, (size_t)new_cap * sizeof(Term));
    Term *nr = (Term *)realloc(s->ueq_rhs, (size_t)new_cap * sizeof(Term));
    u64  *nm = (u64  *)realloc(s->ueq_lhs_mask,
                               (size_t)new_cap * sizeof(u64));
    u8   *no = (u8   *)realloc(s->ueq_ori, (size_t)new_cap * sizeof(u8));
    if (nu != NULL) s->ueq = nu;
    if (nl != NULL) s->ueq_lhs = nl;
    if (nr != NULL) s->ueq_rhs = nr;
    if (nm != NULL) s->ueq_lhs_mask = nm;
    if (no != NULL) s->ueq_ori = no;
    if (nu != NULL && nl != NULL && nr != NULL && nm != NULL && no != NULL)
      s->cap_ueq = new_cap;
  }
  if (s->n_ueq >= s->cap_ueq) return;
  if (s->tod_on && s->cap_tod < s->cap_ueq) {
    FolTod *nt = (FolTod *)realloc(s->ueq_tod, (size_t)s->cap_ueq * sizeof(FolTod));
    if (nt == NULL) {
      s->tod_on = 0u;
    } else {
      memset(nt + s->cap_tod, 0, (size_t)(s->cap_ueq - s->cap_tod) * sizeof(FolTod));
      s->ueq_tod = nt;
      s->cap_tod = s->cap_ueq;
    }
  }
  u32 slot = s->n_ueq;
  Term eq_atom = s->clauses[id]->lits[0].atom;
  s->ueq[slot]     = id;
  s->ueq_lhs[slot] = thvm_rename_vars(term_ctr_at(eq_atom, from), FOL_RENAME_OFFSET);
  s->ueq_rhs[slot] = thvm_rename_vars(term_ctr_at(eq_atom, 1u - from),
                                      FOL_RENAME_OFFSET);
  cnf_keep_heap();
  s->ueq_ori[slot] = ori;
  cnf_demod_index_insert(s, slot);
  s->n_ueq++;
  if (s->vgen != NULL) {
    cnf_vgen_ct_insert(s, slot);
  }
}

// The directions of an unorientable equation l = r, after Vampire's
// EqHelper::getDemodulationLHSIterator (Kernel/EqHelper.cpp): a side
// rewrites only if it holds every variable of the other (an instance whose
// right side keeps a variable of its own is never smaller), and an equation
// that is its own instance with the sides swapped (matchReversedArgs)
// rewrites from side 0 alone.
static u32 cnf_ueq_dirs_un(Term l, Term r) {
  u8 lr = cnf_flr_vars_within(r, l);
  u8 rl = cnf_flr_vars_within(l, r);
  if (lr && rl) {
    FolSubst b = {{0}};
    if (fol_match(l, r, &b) && fol_match(r, l, &b)) {
      return 1u;
    }
  }
  return (lr ? 1u : 0u) | (rl ? 2u : 0u);
}

// Which directions of unit equation `atom` can demodulate: bit 0 rewrites
// side 0 to side 1, bit 1 the reverse.  Under an ordering a direction
// fires only on instances where its left side is the greater, so a side
// that is a bare variable or strictly smaller never rewrites, and an
// unorientable equation rewrites the ways cnf_ueq_dirs_un allows (Vampire's
// demodulation by unorientable equations).  Without an ordering
// demodulation is unconditional and stays side 0 to side 1 (a variable
// there would rewrite terms of every sort, so not under sorts).
static u32 cnf_ueq_dirs_free(Term atom) {
  return !fol_sorted() || term_tag(term_ctr_at(atom, 0u)) != TAG_FVR;
}

// The directions of an equation whose sides compare as c.  In Vampire's order
// of inferences a variable side counts too: X = a rewrites every greater term
// to a.  The rule's variable has no sort of its own, so not under sorts.
static u32 cnf_ueq_dirs_ord(const CnfState *s, Term atom, u8 mode, KboCmp c) {
  Term l = term_ctr_at(atom, 0u), r = term_ctr_at(atom, 1u);
  u8   any = s->vgen != NULL && !fol_sorted();
  u32  sides = (any || term_tag(l) != TAG_FVR ? 1u : 0u) | (any || term_tag(r) != TAG_FVR ? 2u : 0u);
  if (c == KBO_GT || c == KBO_LT) {
    return sides & (c == KBO_GT ? 1u : 2u);
  }
  if (mode == 1u || sides == 0u) {
    return 0u;
  }
  return c == KBO_UN ? sides & cnf_ueq_dirs_un(l, r) : sides;
}

static u32 cnf_ueq_dirs_cmp(const CnfState *s, Term atom, u8 mode, KboCmp *cmp) {
  *cmp = KBO_UN;
  if (mode >= 2u) return 0u;
  if (!cnf_has_ordering(s)) return cnf_ueq_dirs_free(atom);
  *cmp = cnf_compare(s, term_ctr_at(atom, 0u), term_ctr_at(atom, 1u));
  return cnf_ueq_dirs_ord(s, atom, mode, *cmp);
}

static u32 cnf_ueq_dirs_mode(const CnfState *s, Term atom, u8 mode) {
  KboCmp c;
  return cnf_ueq_dirs_cmp(s, atom, mode, &c);
}

// cnf_ueq_dirs_cmp for stored unit equation id, its sides compared once
// (Vampire keeps the order on the literal: Ordering::getEqualityArgumentOrder).
static u32 cnf_ueq_dirs_id(CnfState *s, u32 id, u8 mode, KboCmp *cmp) {
  Term atom = s->clauses[id]->lits[0].atom;
  *cmp = KBO_UN;
  if (mode >= 2u) return 0u;
  if (!cnf_has_ordering(s)) return cnf_ueq_dirs_free(atom);
  if (s->ceqo[id] == 0u) {
    s->ceqo[id] = (u8)(cnf_compare(s, term_ctr_at(atom, 0u), term_ctr_at(atom, 1u)) + 2);
  }
  *cmp = (KboCmp)((int)s->ceqo[id] - 2);
  return cnf_ueq_dirs_ord(s, atom, mode, *cmp);
}

static u32 cnf_ueq_dirs(const CnfState *s, Term atom) {
  return cnf_ueq_dirs_mode(s, atom, s->fd_mode);
}

static void cnf_ueq_register(CnfState *s, u32 id) {
  const FolClause *g = s->clauses[id];
  if (g == NULL || g->n_lits != 1u || g->lits[0].sign || !fol_atom_is_eq(g->lits[0].atom) ||
      (s->cindexed[id] & CNF_UEQ_INDEXED)) {
    return;
  }
  // Ground joinability looks its rules up in the same index, also when
  // nothing is rewritten (Inferences/ForwardGroundJoinability.cpp:41).
  u8 mode = s->fd_mode >= 2u && s->fgj_on && s->vgen != NULL ? 0u : s->fd_mode;
  KboCmp c;
  u32 d = cnf_ueq_dirs_id(s, id, mode, &c);
  u32 before = s->n_ueq;
  if (d & 1u) {
    cnf_ueq_push(s, id, 0u, c == KBO_GT);
  }
  if (d & 2u) {
    cnf_ueq_push(s, id, 1u, c == KBO_LT);
  }
  if (s->n_ueq != before) {
    s->cindexed[id] |= CNF_UEQ_INDEXED;
  }
}

// A clause enters Otter's simplifying container: from now on it rewrites
// and cuts others, before it is ever selected (Saturation/Otter.cpp:31-83).
static void cnf_otter_admit(CnfState *s, u32 id) {
  cnf_ueq_register(s, id);
  if (s->otter_fd == 2u) {
    cnf_flr_activate(s, id);
    cnf_fsd_activate(s, id);
  }
}

// Vampire Saturation/Otter.cpp:31-83. Wait for retention so proof-only
// parents are marked picked and split components have their assumptions.
// Parked rules stay indexed and become usable only on resumption.
static void cnf_otter_sync(CnfState *s) {
  if (s->discount) {
    return;
  }
  while (s->otter_next < s->n) {
    u32 id = s->otter_next++;
    if ((!s->cpicked[id] || s->cstale[id]) && !cnf_vgen_waiting(s, id)) {
      cnf_otter_admit(s, id);
    }
  }
}

// Strip trivial inequalities (t != t) from stored clause *pid in place via
// traced equality_resolution steps. Returns 1 if the clause closed as empty.
static u8 cnf_strip_trivial_stored(CnfState *s, u32 *pid) {
  for (;;) {
    u32 cur_id = *pid;
    const FolClause *c = s->clauses[cur_id];
    if (c == NULL) return 1u;
    u32 ti = cnf_find_trivial_ineq(c);
    if (ti == FOL_MAX_LITS) return 0u;
    FolClause *d = cnf_drop_lit_copy(s, c, ti);
    if (d == NULL) return 0u;
    cnf_retire(s, cur_id);
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_REFLEX, cur_id, FOL_NO_PARENT);
      return 1u;
    }
    i32 nid = cnf_add_aged(s, d, FOL_INF_REFLEX, cur_id, FOL_NO_PARENT, cur_id);
    if (nid < 0) {
      fol_clause_free(d);
      return 1u;
    }
    s->cpicked[(u32)nid] = 1u;
    *pid = (u32)nid;
  }
}

// Apply destructive equality resolution (X != t | C => C{X->t}) to stored
// clause *pid in place via traced equality_resolution steps. Returns 1 if
// the clause was eliminated (empty, tautology, or OOM).
static u8 cnf_der_stored(CnfState *s, u32 *pid, u8 mark_picked) {
  if (!s->der) return 0u;
  for (;;) {
    u32 cur_id = *pid;
    const FolClause *c = s->clauses[cur_id];
    if (c == NULL) return 1u;
    u32 di = cnf_find_der_lit(c);
    if (di == FOL_MAX_LITS) return 0u;
    FolClause *d = fol_reflex_resolve(c, di);
    if (d == NULL) return 0u;
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
    cnf_retire(s, cur_id);
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_REFLEX, cur_id, FOL_NO_PARENT);
      return 1u;
    }
    if (cnf_tautology(s, d)) {
      fol_clause_free(d);
      return 1u;
    }
    i32 nid = cnf_add_aged(s, d, FOL_INF_REFLEX, cur_id, FOL_NO_PARENT, cur_id);
    if (nid < 0) {
      fol_clause_free(d);
      return 1u;
    }
    if (mark_picked) {
      s->cpicked[(u32)nid] = 1u;
    }
    *pid = (u32)nid;
    if (cnf_strip_trivial_stored(s, pid)) return 1u;
    if (!mark_picked && s->clauses[*pid] != NULL) {
      s->cpicked[*pid] = 0u;
    }
  }
}

// Simplify all live passive input clauses via destructive equality resolution
// before saturation begins, splitting newly splittable conclusions under AVATAR.
fn u32 cnf_der_inputs(CnfState *s) {
  if (s == NULL || !s->der || s->status != ATP_RUNNING) return 0u;
  u32 total = 0u;
  u32 n_snap = s->n;
  for (u32 id = 0u; id < n_snap && s->status == ATP_RUNNING; id++) {
    if (s->clauses[id] == NULL || s->cpicked[id]) continue;
    // Let force mode discharge the mixed-theory guards in the given loop.
    if (s->gve == 1u && cnf_flattened(s, s->trace[id].rule, s->trace[id].parent_a)) {
      continue;
    }
    u32 di = cnf_find_der_lit(s->clauses[id]);
    if (di == FOL_MAX_LITS) continue;
    u32 goal = s->cgoal[id];
    u32 prev = id;
    FolClause *cur = fol_reflex_resolve(s->clauses[id], di);
    if (cur == NULL) continue;
    cnf_settle_vars(s, cur);
    fol_clause_dedup(cur);
    cnf_retire(s, id);
    total++;
    for (;;) {
      if (fol_clause_is_empty(cur)) {
        cnf_empty_derived(s, cur, FOL_INF_REFLEX, prev, FOL_NO_PARENT);
        cur = NULL;
        break;
      }
      if (cnf_tautology(s, cur)) {
        fol_clause_free(cur);
        cur = NULL;
        break;
      }
      u32 ti = cnf_find_trivial_ineq(cur);
      u32 next_di = (ti == FOL_MAX_LITS) ? cnf_find_der_lit(cur) : FOL_MAX_LITS;
      if (ti == FOL_MAX_LITS && next_di == FOL_MAX_LITS) break;
      FolClause *d = (ti != FOL_MAX_LITS) ? cnf_drop_lit_copy(s, cur, ti)
                                          : fol_reflex_resolve(cur, next_di);
      if (d == NULL) break;
      cnf_settle_vars(s, d);
      fol_clause_dedup(d);
      i32 mid = cnf_add_aged(s, cur, FOL_INF_REFLEX, prev, FOL_NO_PARENT, prev);
      if (mid < 0) {
        fol_clause_free(d);
        break;
      }
      s->cpicked[(u32)mid] = 1u;
      cnf_retire(s, (u32)mid);
      prev = (u32)mid;
      cur = d;
    }
    if (cur != NULL && s->status == ATP_RUNNING) {
      g_cnf_age_of = prev;
      if (cnf_store_new(s, cur, FOL_INF_REFLEX, prev, FOL_NO_PARENT, goal) < 0) {
        fol_clause_free(cur);
      }
    }
  }
  cnf_flush_deferred(s);
  return total;
}

// Condense all live passive input clauses before saturation begins.
fn u32 cnf_condense_inputs(CnfState *s) {
  if (s == NULL || !s->cond_on || s->status != ATP_RUNNING) {
    return 0u;
  }
  u32 total = 0u;
  u32 n_snap = s->n;
  for (u32 id = 0u; id < n_snap && s->status == ATP_RUNNING; id++) {
    if (s->clauses[id] == NULL || s->cpicked[id]) {
      continue;
    }
    FolClause *cur = cnf_condense_step(s, s->clauses[id]);
    if (cur == NULL) {
      continue;
    }
    u32 goal = s->cgoal[id];
    u32 prev = id;
    cnf_retire(s, id);
    total++;
    for (;;) {
      if (cnf_tautology(s, cur)) {
        fol_clause_free(cur);
        cur = NULL;
        break;
      }
      FolClause *d = cnf_condense_step(s, cur);
      if (d == NULL) {
        break;
      }
      i32 mid = cnf_add_aged(s, cur, FOL_INF_FACTOR, prev, FOL_NO_PARENT, prev);
      if (mid < 0) {
        fol_clause_free(d);
        break;
      }
      s->cpicked[(u32)mid] = 1u;
      cnf_retire(s, (u32)mid);
      prev = (u32)mid;
      cur = d;
      total++;
    }
    if (cur != NULL && s->status == ATP_RUNNING) {
      g_cnf_age_of = prev;
      if (cnf_store_new(s, cur, FOL_INF_FACTOR, prev, FOL_NO_PARENT, goal) < 0) {
        fol_clause_free(cur);
      }
    }
  }
  cnf_flush_deferred(s);
  return total;
}

static u8 cnf_bce_atom_flat_vars(Term atom) {
  if (term_tag(atom) != TAG_CTR) {
    return 0u;
  }
  u32 ar = term_ctr_n(atom);
  for (u32 i = 0u; i < ar; i++) {
    Term ai = term_ctr_at(atom, i);
    if (term_tag(ai) != TAG_FVR) {
      return 0u;
    }
    u32 vi = term_val(ai);
    for (u32 j = 0u; j < i; j++) {
      if (term_val(term_ctr_at(atom, j)) == vi) {
        return 0u;
      }
    }
  }
  return 1u;
}

// First-order Blocked Clause Elimination (Kiesl et al. CADE-2016 / Vampire
// bce=on): removes clauses blocked on a non-equality literal before saturation.
// Equisatisfiable (preserves both UNSAT and SAT) and only retires clauses, so
// any refutation of the reduced set is a valid refutation of the input.
fn u32 cnf_bce_inputs(CnfState *s) {
  if (s == NULL || !s->bce_on || s->status != ATP_RUNNING) {
    return 0u;
  }
  u32 n_snap = s->n;
  if (n_snap == 0u || n_snap > 25000u) {
    return 0u;
  }
  for (u32 id = 0u; id < n_snap; id++) {
    if (s->clauses[id] != NULL && s->clauses[id]->n_lits > 255u) {
      return 0u;
    }
  }
  u8 has_eq = 0u;
  FolIdx occ = {0};
  u32 qcap = n_snap + 1u;
  u32 *work = (u32 *)malloc((size_t)qcap * sizeof(u32));
  u8  *in_q = (u8 *)calloc((size_t)n_snap, 1u);
  if (work == NULL || in_q == NULL) {
    free(work);
    free(in_q);
    return 0u;
  }
  u32 qh = 0u, qt = 0u;
  for (u32 id = 0u; id < n_snap; id++) {
    const FolClause *c = s->clauses[id];
    if (c == NULL || s->cpicked[id]) {
      continue;
    }
    work[qt++] = id;
    in_q[id] = 1u;
    for (u32 li = 0u; li < c->n_lits; li++) {
      Term a = c->lits[li].atom;
      if (term_tag(a) != TAG_CTR) {
        continue;
      }
      if (fol_atom_is_eq(a)) {
        has_eq = 1u;
        continue;
      }
      u64 key = cnf_idx_key(a, c->lits[li].sign);
      cnf_idx_push(&occ, key, ((u64)id << 8) | (u64)li);
    }
  }
  u32 total = 0u;
  u32 max_pops = n_snap * 4u + 256u;
  u32 pops = 0u;
  while (qh != qt && pops < max_pops && s->status == ATP_RUNNING) {
    if ((pops++ & 63u) == 0u && cnf_wall_fired()) {
      break;
    }
    u32 cid = work[qh++];
    if (qh == qcap) {
      qh = 0u;
    }
    in_q[cid] = 0u;
    const FolClause *c = s->clauses[cid];
    if (c == NULL || s->cpicked[cid]) {
      continue;
    }
    u8 blocked = 0u;
    for (u32 li = 0u; li < c->n_lits && li < 256u; li++) {
      Term a = c->lits[li].atom;
      if (term_tag(a) != TAG_CTR || fol_atom_is_eq(a)) {
        continue;
      }
      u64 ckey = cnf_idx_key(a, (u8)(1u - c->lits[li].sign));
      const FolIdxBucket *b = cnf_idx_bucket(&occ, ckey, 0u);
      u32 live_cnt = 0u;
      u8 self_comp = 0u;
      if (b != NULL) {
        for (u32 e = 0u; e < b->n; e++) {
          u32 oid = (u32)(b->ents[e] >> 8);
          if (s->clauses[oid] == NULL) {
            continue;
          }
          if (oid == cid) {
            self_comp = 1u;
            break;
          }
          live_cnt++;
        }
      }
      if (self_comp) {
        continue;
      }
      if (live_cnt == 0u) {
        blocked = 1u;
        break;
      }
      if (live_cnt > 128u) {
        continue;
      }
      if (has_eq && !cnf_bce_atom_flat_vars(a)) {
        continue;
      }
      u8 all_taut = 1u;
      for (u32 e = 0u; e < b->n; e++) {
        u32 oid = (u32)(b->ents[e] >> 8);
        u32 oli = (u32)(b->ents[e] & 255u);
        const FolClause *oc = s->clauses[oid];
        if (oc == NULL || oli >= oc->n_lits) {
          continue;
        }
        if (c->n_lits + oc->n_lits > g_fol_lit_limit + 2u) {
          all_taut = 0u;
          break;
        }
        u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
        FolLoss lost0 = g_fol_loss;
        FolClause *res = fol_resolve(c, li, oc, oli);
        if (g_fol_loss.total != lost0.total) {
          if (res != NULL) {
            fol_clause_free(res);
          }
          g_fol_loss = lost0;
          cnf_reclaim(mark, gc_snap, kbo_snap);
          all_taut = 0u;
          break;
        }
        if (res != NULL) {
          u8 taut = fol_is_tautology(res);
          fol_clause_free(res);
          cnf_reclaim(mark, gc_snap, kbo_snap);
          if (!taut) {
            all_taut = 0u;
            break;
          }
        } else {
          cnf_reclaim(mark, gc_snap, kbo_snap);
        }
      }
      if (all_taut) {
        blocked = 1u;
        break;
      }
    }
    if (!blocked) {
      continue;
    }
    for (u32 li = 0u; li < c->n_lits && li < 256u; li++) {
      Term a = c->lits[li].atom;
      if (term_tag(a) != TAG_CTR || fol_atom_is_eq(a)) {
        continue;
      }
      u64 ckey = cnf_idx_key(a, (u8)(1u - c->lits[li].sign));
      const FolIdxBucket *b = cnf_idx_bucket(&occ, ckey, 0u);
      if (b == NULL || b->n > 256u) {
        continue;
      }
      for (u32 e = 0u; e < b->n; e++) {
        u32 oid = (u32)(b->ents[e] >> 8);
        if (oid == cid || oid >= n_snap || s->clauses[oid] == NULL || in_q[oid]) {
          continue;
        }
        u32 next_t = qt + 1u;
        if (next_t == qcap) {
          next_t = 0u;
        }
        if (next_t != qh) {
          work[qt] = oid;
          qt = next_t;
          in_q[oid] = 1u;
        }
      }
    }
    cnf_retire(s, cid);
    total++;
  }
  cnf_idx_teardown(&occ);
  free(work);
  free(in_q);
  cnf_flush_deferred(s);
  return total;
}

// Discount pop-time forward demodulation: simplify a newly selected passive
// clause against active unit equalities that arrived while it sat in passive.
// Returns 1 if the clause was eliminated (empty, tautology, or aborted).
static u8 cnf_discount_pop_demod(CnfState *s, u32 *pid) {
  if (s->n_ueq == 0u || s->fd_mode >= 2u) return 0u;
  for (u32 iter = 0u; iter < CNF_DEMOD_BUDGET; iter++) {
    u32 cur_id = *pid;
    FolClause *c = s->clauses[cur_id];
    if (c == NULL) return 1u;
    u32 asum = s->cassume[cur_id];
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    u32 best = ~0u;
    for (u8 pass = 0u; pass < (s->avatar_on ? 2u : 1u) && best == ~0u; pass++) {
      best = cnf_demod_pick(s, c, asum, pass);
      if (g_cnf_late) {
        break;
      }
    }
    if (g_cnf_late) {
      cnf_reclaim(mark, gc_snap, kbo_snap);
      s->status = ATP_ABORTED;
      return 1u;
    }
    cnf_reclaim(mark, gc_snap, kbo_snap);
    if (best == ~0u) break;
    u32 rule_id = s->ueq[best];
    u8 is_sub = cnf_aset_subset(s, s->cassume[rule_id], asum);
    if (!is_sub && cnf_aset_union(s, s->cassume[rule_id], asum) == ~0u) {
      break;
    }
    cnf_rw_rule(s, best);
    FolClause *d = cnf_demodulate_pre(s, s->ueq_lhs[best], s->ueq_rhs[best], c);
    cnf_rw_rule_end();
    if (d == NULL) break;
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
    if (is_sub) {
      cnf_retire(s, cur_id);
    } else if (!cnf_park_by(s, cur_id, rule_id)) {
      fol_clause_free(d);
      break;
    }
    if (cnf_vgen_requeue_empty(s, d, FOL_INF_DEMOD, rule_id, cur_id, is_sub)) {
      return 1u;
    }
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_DEMOD, rule_id, cur_id);
      return 1u;
    }
    if (cnf_tautology(s, d)) {
      fol_clause_free(d);
      return 1u;
    }
    i32 nid = cnf_add_clause_traced(s, d, FOL_INF_DEMOD, rule_id, cur_id);
    if (nid < 0) {
      fol_clause_free(d);
      return 1u;
    }
    if (is_sub) {
      cnf_retired_by(s, cur_id, rule_id, (u32)nid);
    }
    s->cpicked[(u32)nid] = 1u;
    *pid = (u32)nid;
    if (cnf_strip_trivial_stored(s, pid)) return 1u;
    if (cnf_der_stored(s, pid, 1u)) return 1u;
  }
  return 0u;
}

// Forward simplifications on the selected given clause.
// Updates *pid in place as literals change. Returns 1 if the clause was
// eliminated (empty, tautology, subsumed, or aborted).
static u8 cnf_forward_subresolve(CnfState *s, u32 *pid) {
  u8 changed = 0u;
  // Vampire's Otter simplifies a clause on its queue turn only
  // (Saturation/Otter.cpp has no handleClauseBeforeActivation).
  u8 fsr = s->fsr && (s->discount || !s->split_entry || s->otter_fd != 2u);
  for (;;) {
    u32 target = *pid;
    if (s->clauses[target] == NULL) return 1u;
    u32 asum = s->cassume[target];
    u32 side = FOL_NO_PARENT;
    u8 allow_ns = (s->avatar_on && s->n_guards > 0u) ? 1u : 0u;
    CnfClauseSig sig;
    cnf_stored_sig(s, target, &sig);
    FolInference rule = FOL_INF_RESOLVE;
    FolClause *d = fsr ? cnf_fsr_shorten_ex(s, s->clauses[target], asum, &side, allow_ns, &sig)
                       : NULL;
    if (d == NULL && s->fsd && !g_cnf_late) {
      d = cnf_fsd_find(s, s->clauses[target], asum, &side);
      if (d != NULL) {
        rule = FOL_INF_FSD;
        cnf_settle_vars(s, d);
      }
    }
    if (g_cnf_late) {
      if (d != NULL) fol_clause_free(d);
      s->status = ATP_ABORTED;
      return 1u;
    }
    // Vampire's Discount simplifies a selected clause again before it
    // activates (Saturation/Discount.cpp:30-41), literal rewriting too.
    if (d == NULL && s->flr && s->discount) {
      d = cnf_flr_rewrite(s, s->clauses[target], target, asum, &side);
      cnf_settle_vars(s, d);
    }
    if (d == NULL) break;
    u8 is_sub = cnf_aset_subset(s, s->cassume[side], asum);
    u32 du = is_sub ? asum : cnf_aset_union(s, s->cassume[side], asum);
    if (du == ~0u) {
      fol_clause_free(d);
      break;
    }
    changed = 1u;
    fol_clause_dedup(d);
    if (is_sub) {
      cnf_retire(s, target);
    } else if (!cnf_park_by(s, target, side)) {
      fol_clause_free(d);
      break;
    }
    if (cnf_vgen_requeue_empty(s, d, FOL_INF_RESOLVE, side, target, is_sub)) {
      return 1u;
    }
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_RESOLVE, side, target);
      return 1u;
    }
    if (cnf_tautology(s, d)) {
      fol_clause_free(d);
      return 1u;
    }
    if (cnf_is_subsumed(s, d, du) || g_cnf_late) {
      fol_clause_free(d);
      if (g_cnf_late) s->status = ATP_ABORTED;
      return 1u;
    }
    i32 nid = cnf_add_aged(s, d, rule, side, target, target);
    if (nid < 0) {
      fol_clause_free(d);
      return 1u;
    }
    if (is_sub) {
      cnf_retired_by(s, target, side, (u32)nid);
    }
    s->cpicked[(u32)nid] = 1u;
    *pid = (u32)nid;
  }
  if (changed && !s->discount && !s->bs_off && s->status == ATP_RUNNING) {
    cnf_backward_subsume(s, *pid);
  }
  return (s->status != ATP_RUNNING) ? 1u : 0u;
}

// The theory check, AVATAR modulo arithmetic (Reger, Suda and Voronkov,
// GCAI 2016; Vampire's sas=z3): an activated ground unit that is an
// arithmetic comparison or equation, or an equation between terms, is read
// with the other active ones by linear arithmetic (fol_arith_refute). A
// refuted core L1..Lk gives the arithmetic tautology ~L1 | ... | ~Lk, which
// resolves with each unit in turn down to the empty clause under the union
// of their assumptions. The intermediate clauses are provenance only, never
// given.
#define CNF_AR_CAND 256u
static void cnf_arith_close(CnfState *s, const FolLit *lits, const u32 *ids, const u32 *core,
                            u32 k, u8 from_model);

// A lane that evaluates as Vampire does leaves theory conflicts to smt=2.
static u8 cnf_arith_checks(const CnfState *s) {
  return fol_arith_on() && !s->ev_exact;
}

static void cnf_arith_theory(CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  if (c == NULL || c->n_lits != 1u || s->cnvars[id] != 0u || !fol_arith_theory_lit(c->lits[0])) {
    return;
  }
  u32 w = 0u;
  u8 seen = 0u;
  for (u32 i = 0; i < s->n_ar_units; i++) {
    u32 u = s->ar_units[i];
    if (s->clauses[u] != NULL) {
      seen |= (u == id);
      s->ar_units[w++] = u;
    }
  }
  s->n_ar_units = w;
  if (!seen && !cnf_u32_push(&s->ar_units, &s->n_ar_units, &s->cap_ar_units, id)) {
    return;
  }
  FolLit lits[CNF_AR_CAND];
  u32    ids[CNF_AR_CAND];
  u32    n = 1u;
  lits[0] = c->lits[0];
  ids[0]  = id;
  for (u32 i = s->n_ar_units; i-- > 0u && n < CNF_AR_CAND;) {
    u32 u = s->ar_units[i];
    if (u == id || s->cstale[u] || !cnf_is_active(s, u)) {
      continue;
    }
    lits[n] = s->clauses[u]->lits[0];
    ids[n++] = u;
  }
  u32 core[64];
  u32 k = fol_arith_refute(lits, n, core);
  if (k > 0u) {
    cnf_arith_close(s, lits, ids, core, k, 0u);
  }
}

static void cnf_arith_close(CnfState *s, const FolLit *lits, const u32 *ids, const u32 *core,
                            u32 k, u8 from_model) {
  FolLit neg[64];
  for (u32 i = 0; i < k; i++) {
    neg[i].atom = lits[core[i]].atom;
    neg[i].sign = (u8)(1u - lits[core[i]].sign);
  }
  FolClause *t = fol_clause_new(k);
  if (t == NULL) {
    return;
  }
  memcpy(t->lits, neg, (size_t)k * sizeof(FolLit));
  i32 prev = cnf_add_clause_traced(s, t, FOL_INF_ARITH, FOL_NO_PARENT, FOL_NO_PARENT);
  if (prev < 0) {
    fol_clause_free(t);
    return;
  }
  s->cpicked[(u32)prev] = 1u;
  if (from_model) {
    s->smt_conflicts++;
    const char *trace = getenv("THVM_FOL_TRACE_GIVEN");
    if (trace != NULL && trace[0] != '\0' && trace[0] != '0') {
      fprintf(stderr, "[TG] model arithmetic conflict: step=%u model=%u lemma=%u core",
              s->step, s->model_epoch, (u32)prev);
      for (u32 i = 0u; i < k; i++) {
        u32 premise = ids[core[i]];
        fprintf(stderr, " %u%s", premise, (s->cindexed[premise] & 2u) ? "" : "(passive)");
      }
      fputc('\n', stderr);
    }
  }
  for (u32 i = 0; i < k; i++) {
    FolClause *r = fol_clause_new(k - 1u - i);
    if (r == NULL) {
      return;
    }
    if (k - 1u - i > 0u) {
      memcpy(r->lits, neg + i + 1u, (size_t)(k - 1u - i) * sizeof(FolLit));
    }
    if (i + 1u == k) {
      cnf_empty_derived(s, r, FOL_INF_RESOLVE, (u32)prev, ids[core[i]]);
      return;
    }
    i32 rid = cnf_add_clause_traced(s, r, FOL_INF_RESOLVE, (u32)prev, ids[core[i]]);
    if (rid < 0) {
      fol_clause_free(r);
      return;
    }
    s->cpicked[(u32)rid] = 1u;
    prev = rid;
  }
}

#define CNF_SMT_FOCUS 16u
#include "smt_pred.c"
#include "smt_fun.c"

static void cnf_smt_check(CnfState *s) {
  u8 integer = g_fol_ar_hooks.integer_only;
  u8 exchange = s->smt_pred && integer;
  u8 modes = 0u;
  if (integer && s->smt_fixed) {
    modes |= FOL_AR_CHECK_FIXED;
  }
  if (integer && s->smt_product) {
    modes |= FOL_AR_CHECK_PRODUCT;
  }
  for (; s->smt_scan < s->n; s->smt_scan++) {
    u32 id = s->smt_scan;
    const FolClause *c = s->clauses[id];
    if ((id & 255u) == 0u && cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    if (c == NULL || c->n_lits != 1u || s->cnvars[id] != 0u) {
      continue;
    }
    Term atom = c->lits[0].atom;
    u8 predicate = exchange && term_tag(atom) == TAG_CTR && term_ctr_n(atom) &&
                   !fol_atom_is_eq(atom) && !fol_arith_symbol(term_ext(atom));
    if (!predicate && !fol_arith_theory_lit(c->lits[0])) {
      continue;
    }
    if (s->n_smt_units == s->cap_smt_units) {
      u32 cap = s->cap_smt_units != 0u ? 2u * s->cap_smt_units : 64u;
      if (cap <= s->cap_smt_units) {
        return;
      }
      CnfSmtUnit *units = realloc(s->smt_units, (size_t)cap * sizeof *units);
      if (units == NULL) {
        return;
      }
      s->smt_units = units;
      s->cap_smt_units = cap;
    }
    s->smt_units[s->n_smt_units++] = (CnfSmtUnit){.id = id, .predicate = predicate};
  }
  u32 available[CNF_AR_CAND - 1u], focus[CNF_SMT_FOCUS];
  u32 predicates[CNF_AR_CAND], np = 0u;
  u8 changed = 0u;
  u32 n = 0u, nf = 0u;
  for (u32 i = s->n_smt_units; i-- > 0u;) {
    CnfSmtUnit *unit = &s->smt_units[i];
    u32 id = unit->id;
    if ((i & 255u) == 0u && cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    if (s->clauses[id] == NULL || s->cstale[id] || !cnf_is_active(s, id)) {
      changed |= unit->checked;
      unit->checked = 0u;
      continue;
    }
    if (unit->predicate) {
      changed |= !unit->checked;
      unit->checked = 1u;
      if (np < CNF_AR_CAND) {
        predicates[np++] = id;
      }
      continue;
    }
    if (!unit->checked && nf < CNF_SMT_FOCUS) {
      focus[nf++] = i;
    }
    if (n < CNF_AR_CAND - 1u) {
      available[n++] = id;
    }
  }
  for (u32 f = 0u; f < nf; f++) {
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    CnfSmtUnit *unit = &s->smt_units[focus[f]];
    u32 id = unit->id;
    unit->checked = 1u;
    FolLit lits[CNF_AR_CAND];
    u32 ids[CNF_AR_CAND], core[64];
    lits[0] = s->clauses[id]->lits[0];
    ids[0] = id;
    u32 m = 1u;
    for (u32 j = 0u; j < n; j++) {
      u32 other = available[j];
      if (other != id) {
        lits[m] = s->clauses[other]->lits[0];
        ids[m++] = other;
      }
    }
    u32 k = fol_ar_refute(lits, m, core, modes);
    if (k > 0u) {
      cnf_arith_close(s, lits, ids, core, k, 1u);
      return;
    }
  }
  if (exchange && np >= 2u && n && (nf || changed)) {
    u32 before = s->smt_conflicts;
    cnf_smt_pred(s, predicates, np, available, n);
    if (s->smt_conflicts != before || s->status == ATP_ABORTED) {
      return;
    }
  }
  if (s->smt_fun && (integer || s->smt_fun >= 3u) && n >= 3u && (nf || changed)) {
    cnf_smt_fun(s, available, n);
  }
}

// Called on each activation; the parallel portfolio's lemma exchange
// (tools/atp_cli/lemma_share.c) publishes from it.
static void (*g_cnf_activate_hook)(CnfState *s, u32 id) = NULL;

// 1 when the lane already knows c: its active unit equations rewrite c, in Vampire's order of
// forward demodulation, to a tautology or to a clause an active one subsumes.  The probe
// records no step and gives back the heap it used.
static u8 cnf_known(CnfState *s, const FolClause *c) {
  if (s->vgen == NULL) {
    return 0u;
  }
  u64              mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause       *cur  = NULL;
  const FolClause *at   = c;
  for (u32 iter = 0u; iter < CNF_VSTEP_BUDGET; iter++) {
    u32        slot = ~0u;
    FolClause *d    = cnf_vstep(s, at, 0u, &slot);
    if (d == NULL) {
      break;
    }
    if (cur != NULL) {
      fol_clause_free(cur);
    }
    cur = d;
    at  = d;
  }
  u8 known = cnf_tautology(s, at);
  if (!known) {
    CnfClauseSig sig;
    cnf_clause_sig(s, at, &sig);
    known = cnf_is_subsumed_ex(s, at, 0u, 0u, NULL, &sig);
  }
  if (cur != NULL) {
    fol_clause_free(cur);
  }
  cnf_reclaim(mark, gc_snap, kbo_snap);
  return known;
}

static AtpStatus cnf_activate_clause(CnfState *s, u32 id) {
  cnf_vgen_simp_active(s, id, 1u);
  if (s->cindexed[id] & 2u) {
    if (cnf_vgen_reactivate(s, id)) {
      cnf_trace_given(s, id);
    }
    return s->status;
  }
  s->cindexed[id] |= 2u;
  if (s->n_active >= s->cap_active) {
    cnf_grow(&s->cap_active, (u8 **)&s->active, sizeof(u32));
    if (s->n_active >= s->cap_active) {
      s->status = ATP_ABORTED;
      return s->status;
    }
  }
  if (s->cnf_select == CNF_SELECT_LOOKAHEAD_11 || s->cnf_select == CNF_SELECT_LOOKAHEAD_1011) {
    // LiteralSelector::select bypasses the startup selector for units.
    // Only first activation spends a slot. Cache probes never do.
    if (s->la_delay && !(s->cindexed[id] & CNF_LA_START) &&
        s->clauses[id]->n_lits > 1u && !cnf_total_sos(s, id)) {
      s->cindexed[id] |= CNF_LA_START;
      s->la_delay--;
    }
    s->celig_valid[id] = 0u;
    cnf_elig_ensure(s, id);
  }
  s->active[s->n_active++] = id;
  if (s->vgen != NULL) cnf_vgen_activate(s, id);
  if (s->idx_on) {
    s->cact[id] = s->n_active - 1u;
    if (!s->idx_res_valid) cnf_idx_rebuild(s);   // config changed (or first step)
    else cnf_idx_activate(s, id);
  }

  cnf_ueq_register(s, id);
  if (s->discount || s->otter_fd != 2u) {
    cnf_flr_activate(s, id);
    cnf_fsd_activate(s, id);
  }
  cnf_trace_given(s, id);
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return s->status;
  }
  if (g_cnf_activate_hook != NULL) {
    g_cnf_activate_hook(s, id);
  }
  return s->status;
}

static void cnf_bdem_active_try(CnfState *s, u32 rule_id, u32 dirs,
                                const Term lhs[2], const Term rhs[2], u32 i) {
  if (i == rule_id) return;
  FolClause *old = s->clauses[i];
  if (old == NULL || cnf_goal(s, i) || !s->cpicked[i] || s->cstale[i]) return;
  u8 is_sub = cnf_aset_subset(s, s->cassume[rule_id], s->cassume[i]);
  if (!is_sub) {
    if (!s->avatar_on || !cnf_is_active(s, rule_id) || !cnf_is_active(s, i)) {
      return;
    }
    if (cnf_aset_union(s, s->cassume[rule_id], s->cassume[i]) == ~0u) {
      return;
    }
  }
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause *d = (dirs & 1u) ? cnf_demodulate_pre(s, lhs[0], rhs[0], old) : NULL;
  if (d == NULL && (dirs & 2u)) d = cnf_demodulate_pre(s, lhs[1], rhs[1], old);
  if (d == NULL) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  cnf_settle_vars(s, d);
  fol_clause_dedup(d);
  if (is_sub) {
    cnf_retire(s, i);
  } else if (!cnf_park_by(s, i, rule_id)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  if (cnf_vgen_requeue_empty(s, d, FOL_INF_DEMOD, rule_id, i, is_sub)) {
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  if (fol_clause_is_empty(d)) {
    cnf_empty_derived(s, d, FOL_INF_DEMOD, rule_id, i);
    return;
  }
  if (cnf_tautology(s, d)) {
    fol_clause_free(d);
    return;
  }
  i32 nid = cnf_add_clause_traced(s, d, FOL_INF_DEMOD, rule_id, i);
  if (nid < 0) {
    fol_clause_free(d);
    return;
  }
  u32 uid = (u32)nid;
  s->cpicked[uid] = 1u;
  if (cnf_strip_trivial_stored(s, &uid) || s->status != ATP_RUNNING) return;
  if (cnf_discount_pop_demod(s, &uid) || s->status != ATP_RUNNING) return;
  if (s->discount) cnf_idx_sub_insert(s, uid);
  cnf_activate_clause(s, uid);
}

// When an active unit equality is loaded by cnf_add_active_axiom, rewrite
// already-active axioms in place so active axioms and demodulated passive
// goals share one normal form.
static void cnf_backward_demod_active_axioms(CnfState *s, u32 rule_id) {
  FolClause *rule = s->clauses[rule_id];
  if (rule == NULL || rule->n_lits != 1u || rule->lits[0].sign != 0u ||
      !fol_atom_is_eq(rule->lits[0].atom)) {
    return;
  }
  Term eq_atom = rule->lits[0].atom;
  u32 dirs = cnf_ueq_dirs_mode(s, eq_atom, s->bd_mode);
  if (dirs == 0u) return;
  Term lhs[2], rhs[2];
  for (u32 k = 0u; k < 2u; k++) {
    lhs[k] = thvm_rename_vars(term_ctr_at(eq_atom, k), FOL_RENAME_OFFSET);
    rhs[k] = thvm_rename_vars(term_ctr_at(eq_atom, 1u - k), FOL_RENAME_OFFSET);
  }
  u32 n_snap = s->n;
  u8 use_idx = s->idx_on;
  if (use_idx && (dirs & 1u) && term_tag(lhs[0]) != TAG_CTR) use_idx = 0u;
  if (use_idx && (dirs & 2u) && term_tag(lhs[1]) != TAG_CTR) use_idx = 0u;
  if (use_idx) {
    u64 keys[2] = { 0ull, 0ull };
    u64 required[2] = { 0ull, 0ull };
    for (u32 k = 0u; k < 2u; k++) {
      if (dirs & (1u << k)) {
        keys[k] = cnf_bdem_best_key(s, lhs[k], &required[k]);
      }
    }
    u8 same_key = (dirs == 3u && keys[0] != 0ull && keys[0] == keys[1]);
    u8 tree = cnf_bdem_tree_begin(s, dirs, lhs, n_snap);
    for (u32 pass = 0u; pass < 2u && s->status == ATP_RUNNING; pass++) {
      u32 pdir = same_key ? 3u : (1u << pass);
      if ((dirs & pdir) == 0u) continue;
      if (same_key && pass > 0u) break;
      u64 key = keys[pass];
      if (key == 0ull) continue;
      const FolIdxBucket *b = cnf_idx_bucket(&s->idx_bdem, key, 0u);
      if (b == NULL) continue;
      u32 bn = b->n;
      for (u32 bi = 0u; bi < bn && s->status == ATP_RUNNING; bi++) {
        u32 i = (u32)b->ents[bi];
        if (i >= n_snap) continue;
        u32 possible = cnf_bdem_possible(pdir, required, s->cfunmask[i]);
        if (tree) {
          possible &= fol_dt_marked(s->bdem_dt, i);
        }
        if (!possible) {
          continue;
        }
        u32 n0 = s->n;
        cnf_bdem_active_try(s, rule_id, possible, lhs, rhs, i);
        if (s->n != n0) {
          if (!s->idx_on) {
            break;
          }
          b = cnf_idx_bucket(&s->idx_bdem, key, 0u);
          if (b == NULL || bn > b->n) {
            break;
          }
        }
      }
    }
    if (tree) {
      fol_dt_end(s->bdem_dt);
    }
    return;
  }
  u32 act_snap = s->n_active;
  for (u32 k = 0u; k < act_snap && s->status == ATP_RUNNING; k++) {
    cnf_bdem_active_try(s, rule_id, dirs, lhs, rhs, s->active[k]);
  }
}

static i32 cnf_add_active_from(CnfState *s, FolClause *c, FolInference rule, u32 parent) {
  cnf_settle_vars(s, c);
  i32 id = cnf_add_clause_traced(s, c, rule, parent, FOL_NO_PARENT);
  if (id < 0) {
    fol_clause_free(c);
    return id;
  }
  u32 uid = (u32)id;
  s->cpicked[uid] = 1u;
  if (cnf_der_stored(s, &uid, 1u) || s->status != ATP_RUNNING) {
    return id;
  }
  if (s->discount) {
    if (cnf_discount_pop_demod(s, &uid) || s->status != ATP_RUNNING) {
      return id;
    }
    cnf_idx_sub_insert(s, uid);
  }
  if (s->sos_all && (s->sos_all == 2u || s->la_delay || rule == FOL_INF_NORM_INEQ ||
                     rule == FOL_INF_THEORY_FLATTENING || cnf_folded_input(s, rule, parent))) {
    // Normalization replaces the input record even without lookahead.
    s->cindexed[uid] |= CNF_SOS_TOTAL;
  }
  cnf_activate_clause(s, uid);
  if (cnf_arith_checks(s) && s->status == ATP_RUNNING) {
    cnf_arith_theory(s, uid);
  }
  if (s->discount && s->status == ATP_RUNNING) {
    cnf_backward_demod_active_axioms(s, uid);
  }
  return id;
}

// Active input still has an input trace record, but never becomes a given clause.
fn i32 cnf_add_active_axiom(CnfState *s, FolClause *c) {
  return cnf_add_active_from(s, c, FOL_INF_INPUT, FOL_NO_PARENT);
}

static i32 cnf_add_normalized_input(CnfState *s, FolClause *c, u8 goal, u8 active,
                                    i32 *original) {
  cnf_settle_vars(s, c);
  FolClause *flat = s->theory_flattening ? fol_theory_flatten(c, s->var_limit) : NULL;
  FolClause *norm = NULL;
  FolInference norm_rule = FOL_INF_NORM_INEQ;
  if (s->ev_exact) {
    // An axiom that enters active is simplified first (addInputSOSClause).
    u8 taut = 0u;
    norm = active ? cnf_arith_eval(s, flat ? flat : c, &taut, &norm_rule) : NULL;
  } else if (s->norm_ineq && !s->ev_mode) {
    norm = fol_arith_norm_ineq(flat ? flat : c);
  }
  if (!flat && !norm) {
    *original = active ? cnf_add_active_axiom(s, c) : cnf_add_clause_goal(s, c, goal);
    return *original;
  }
  s->goal_next = goal;
  i32 input = cnf_add_clause_traced(s, c, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT);
  s->goal_next = 0u;
  *original = input;
  if (input < 0) {
    fol_clause_free(c);
    fol_clause_free(flat);
    fol_clause_free(norm);
    return -1;
  }
  FolClause *fold = norm && s->norm_ineq == 2u && !s->ev_exact ? fol_arith_fold_normalized(flat ? flat : c, norm) : NULL;
  s->cpicked[(u32)input] = 1u;
  cnf_retire(s, (u32)input);
  if (flat) {
    cnf_settle_vars(s, flat);
    cnf_trace_new(s, flat, FOL_INF_THEORY_FLATTENING, (u32)input, FOL_NO_PARENT, FOL_NO_PARENT);
  }
  if (flat && norm) {
    input = cnf_add_clause_traced(s, flat, FOL_INF_THEORY_FLATTENING, (u32)input, FOL_NO_PARENT);
    if (input < 0) {
      fol_clause_free(flat);
      fol_clause_free(norm);
      fol_clause_free(fold);
      return -1;
    }
    s->cpicked[(u32)input] = 1u;
    cnf_retire(s, (u32)input);
  }
  FolClause *d = norm ? norm : flat;
  FolInference rule = norm ? norm_rule : FOL_INF_THEORY_FLATTENING;
  if (fold) {
    cnf_settle_vars(s, norm);
    input = cnf_add_clause_traced(s, norm, rule, (u32)input, FOL_NO_PARENT);
    if (input < 0) {
      fol_clause_free(norm);
      fol_clause_free(fold);
      return -1;
    }
    s->cpicked[(u32)input] = 1u;
    cnf_retire(s, (u32)input);
    d = fold;
    rule = FOL_INF_EVAL;
  }
  if (active) {
    return cnf_add_active_from(s, d, rule, (u32)input);
  }
  if (norm) {
    cnf_settle_vars(s, d);
  }
  i32 id = cnf_store_new(s, d, rule, (u32)input, FOL_NO_PARENT, goal);
  if (id < 0) {
    fol_clause_free(d);
  }
  return id;
}

static u8 cnf_term_has_label(Term t, u32 lab) {
  if (term_tag(t) != TAG_CTR) return 0u;
  if (term_ext(t) == lab) return 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (cnf_term_has_label(term_ctr_at(t, i), lab)) return 1u;
  }
  return 0u;
}

static u8 cnf_clause_has_label(const FolClause *c, u32 lab) {
  if (c == NULL) return 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    if (term_tag(a) != TAG_CTR) continue;
    u32 n = term_ctr_n(a);
    for (u32 k = 0u; k < n; k++) {
      if (cnf_term_has_label(term_ctr_at(a, k), lab)) return 1u;
    }
  }
  return 0u;
}

static u8 cnf_term_vars_subset(Term t, const u32 *vars, u32 nvars) {
  if (term_tag(t) == TAG_FVR) {
    u32 vid = term_ext(t);
    for (u32 i = 0u; i < nvars; i++) {
      if (vars[i] == vid) return 1u;
    }
    return 0u;
  }
  if (term_tag(t) != TAG_CTR) return 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (!cnf_term_vars_subset(term_ctr_at(t, i), vars, nvars)) return 0u;
  }
  return 1u;
}

static u8 cnf_is_func_def_side(Term lhs, Term rhs, u32 *lab_out) {
  if (term_tag(lhs) != TAG_CTR) return 0u;
  u32 lab = term_ext(lhs);
  if (fol_label_is_eq(lab)) return 0u;
  u32 ar = term_ctr_n(lhs);
  if (ar < 1u || ar > 16u) return 0u;
  u32 vars[16];
  for (u32 i = 0u; i < ar; i++) {
    Term arg = term_ctr_at(lhs, i);
    if (term_tag(arg) != TAG_FVR) return 0u;
    u32 vid = term_ext(arg);
    for (u32 j = 0u; j < i; j++) {
      if (vars[j] == vid) return 0u;
    }
    vars[i] = vid;
  }
  if (cnf_term_has_label(rhs, lab)) return 0u;
  if (!cnf_term_vars_subset(rhs, vars, ar)) return 0u;
  if (cnf_term_symcount(rhs) > 64u) return 0u;
  *lab_out = lab;
  return 1u;
}

static u8 cnf_term_is_ground(Term t, u32 depth) {
  if (depth > 64u) {
    return 0u;
  }
  if (term_tag(t) == TAG_FVR) {
    return 0u;
  }
  if (term_tag(t) != TAG_CTR) {
    return 1u;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (!cnf_term_is_ground(term_ctr_at(t, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_term_ground_eq(Term a, Term b, u32 depth) {
  if (a == b) {
    return 1u;
  }
  if (depth > 64u || term_tag(a) != term_tag(b)) {
    return 0u;
  }
  if (term_tag(a) != TAG_CTR) {
    return 0u;
  }
  u32 n = term_ctr_n(a);
  if (term_ext(a) != term_ext(b) || n != term_ctr_n(b)) {
    return 0u;
  }
  for (u32 i = 0u; i < n; i++) {
    if (!cnf_term_ground_eq(term_ctr_at(a, i), term_ctr_at(b, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

// Propagate unconditional ground non-equality unit clauses across the loaded
// clause set before definition unfolding / saturation: unit-subsume clauses
// sharing the same literal, and trace-resolve opposite literals as
// FOL_INF_RESOLVE so propositional switches unlock unit function definitions.
// A literal meets the first unit with its atom, in unit order, through a
// table of the units' atom hashes: comparing each literal with every unit
// took 0.4 to 0.7 s per lane on GRP653+3's 31850 clauses, past the slot of
// the lane before its first step.
fn u32 cnf_unit_prop_inputs(CnfState *s) {
  if (s == NULL || s->status != ATP_RUNNING || s->n < 2u) {
    return 0u;
  }
  u32 total = 0u;
  for (u32 pass = 0u; pass < 8u && s->status == ATP_RUNNING; pass++) {
    u32 u_ids[512];
    Term u_atoms[512];
    u8 u_signs[512];
    u32 n_units = 0u;
    u32 n_snap = s->n;
    for (u32 i = 0u; i < n_snap && n_units < 512u; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || s->cassume[i] != 0u || c->n_lits != 1u) {
        continue;
      }
      Term atom = c->lits[0].atom;
      if (fol_atom_is_eq(atom) || !cnf_term_is_ground(atom, 0u)) {
        continue;
      }
      u_ids[n_units] = i;
      u_atoms[n_units] = atom;
      u_signs[n_units] = c->lits[0].sign;
      n_units++;
    }
    if (n_units == 0u) {
      break;
    }
    u16 u_head[1024];
    u16 u_next[512];
    u64 u_hash[512];
    memset(u_head, 0, sizeof u_head);
    for (u32 u = n_units; u-- > 0u;) {
      u_hash[u] = cnf_shape_hash(u_atoms[u], 0u);
      u32 b = (u32)(u_hash[u] & 1023u);
      u_next[u] = u_head[b];
      u_head[b] = (u16)(u + 1u);
    }
    u32 pass_edits = 0u;
    for (u32 i = 0u; i < n_snap && s->status == ATP_RUNNING; i++) {
      u32 cur_id = i;
      for (u32 step = 0u; step < 32u && s->status == ATP_RUNNING; step++) {
        const FolClause *c = s->clauses[cur_id];
        if (c == NULL || s->cassume[cur_id] != 0u) {
          break;
        }
        int hit_lit = -1;
        u32 hit_uid = 0u;
        u8 subsumed = 0u;
        for (u32 li = 0u; li < c->n_lits && !subsumed && hit_lit < 0; li++) {
          Term a = c->lits[li].atom;
          if (fol_atom_is_eq(a)) {
            continue;
          }
          u8 sgn = c->lits[li].sign;
          u64 h = cnf_shape_hash(a, 0u);
          for (u32 e = u_head[h & 1023u]; e != 0u; e = u_next[e - 1u]) {
            u32 u = e - 1u;
            if (u_hash[u] != h || u_ids[u] == cur_id || s->clauses[u_ids[u]] == NULL) {
              continue;
            }
            if (cnf_term_ground_eq(a, u_atoms[u], 0u)) {
              if (sgn == u_signs[u]) {
                subsumed = 1u;
              } else {
                hit_lit = (int)li;
                hit_uid = u_ids[u];
              }
              break;
            }
          }
        }
        if (subsumed) {
          cnf_retire(s, cur_id);
          pass_edits++;
          total++;
          break;
        }
        if (hit_lit < 0) {
          break;
        }
        u32 nl = c->n_lits - 1u;
        FolClause *rew = fol_clause_new(nl);
        if (rew == NULL) {
          break;
        }
        u32 out_i = 0u;
        for (u32 li = 0u; li < c->n_lits; li++) {
          if ((int)li != hit_lit) {
            rew->lits[out_i++] = c->lits[li];
          }
        }
        u8 was_picked = s->cpicked[cur_id];
        u8 was_goal = (u8)(cnf_goal(s, cur_id) || cnf_goal(s, hit_uid));
        cnf_retire(s, cur_id);
        pass_edits++;
        total++;
        if (nl == 0u) {
          cnf_empty_derived(s, rew, FOL_INF_RESOLVE, cur_id, hit_uid);
          return total;
        }
        cnf_settle_vars(s, rew);
        fol_clause_dedup(rew);
        if (cnf_tautology(s, rew)) {
          fol_clause_free(rew);
          break;
        }
        i32 nid = cnf_add_clause_traced(s, rew, FOL_INF_RESOLVE, cur_id, hit_uid);
        if (nid < 0) {
          fol_clause_free(rew);
          break;
        }
        u32 uid = (u32)nid;
        s->cage[uid] = 0u;
        if (was_picked) {
          s->cgoal[uid] = was_goal;
          s->cpicked[uid] = 1u;
        }
        if (cnf_strip_trivial_stored(s, &uid)) {
          if (s->status != ATP_RUNNING) {
            return total;
          }
          break;
        }
        if (was_picked) {
          if (s->discount) {
            cnf_idx_sub_insert(s, uid);
          }
          cnf_activate_clause(s, uid);
        }
        cur_id = uid;
      }
    }
    if (pass_edits == 0u) {
      break;
    }
  }
  cnf_flush_deferred(s);
  return total;
}

// Only uninterpreted predicates can be assigned their sole polarity.
// Normalization can make every integer comparison positive.
// Vampire Shell/PredicateDefinition.cpp:102-120 excludes built-ins too.
fn u32 cnf_pure_elim_inputs(CnfState *s) {
  if (s == NULL || s->status != ATP_RUNNING || s->n < 2u) {
    return 0u;
  }
  u32 max_lab = 0u;
  for (u32 i = 0u; i < s->n; i++) {
    const FolClause *c = s->clauses[i];
    if (c == NULL) {
      continue;
    }
    for (u32 li = 0u; li < c->n_lits; li++) {
      Term a = c->lits[li].atom;
      if (term_tag(a) == TAG_CTR && term_ext(a) > max_lab) {
        max_lab = term_ext(a);
      }
    }
  }
  if (max_lab >= (1u << 20)) {
    return 0u;
  }
  u8 *pol = (u8 *)calloc((size_t)max_lab + 1u, 1u);
  if (pol == NULL) {
    return 0u;
  }
  u32 total = 0u;
  for (u32 pass = 0u; pass < 8u && s->status == ATP_RUNNING; pass++) {
    memset(pol, 0, (size_t)max_lab + 1u);
    for (u32 i = 0u; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL) {
        continue;
      }
      for (u32 li = 0u; li < c->n_lits; li++) {
        Term a = c->lits[li].atom;
        if (term_tag(a) != TAG_CTR || fol_atom_is_eq(a) || fol_arith_pred(a)) {
          continue;
        }
        u32 lab = term_ext(a);
        if (lab <= max_lab) {
          pol[lab] |= (u8)(c->lits[li].sign ? 2u : 1u);
        }
      }
    }
    u32 retired = 0u;
    for (u32 i = 0u; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || s->cassume[i] != 0u) {
        continue;
      }
      u8 is_pure = 0u;
      for (u32 li = 0u; li < c->n_lits; li++) {
        Term a = c->lits[li].atom;
        if (term_tag(a) != TAG_CTR || fol_atom_is_eq(a)) {
          continue;
        }
        u32 lab = term_ext(a);
        if (lab <= max_lab && (pol[lab] == 1u || pol[lab] == 2u)) {
          is_pure = 1u;
          break;
        }
      }
      if (is_pure) {
        cnf_retire(s, i);
        retired++;
        total++;
      }
    }
    if (retired == 0u) {
      break;
    }
  }
  free(pol);
  cnf_flush_deferred(s);
  return total;
}

// Which of a pass's definitions (at most 64) each clause holds a symbol of,
// as cnf_clause_has_label finds it: bit d for def_labs[d].  A clause's bits
// are computed once (a clause id names one clause for good), where scanning
// every clause for each definition took 0.1 to 0.2 s per lane on GRP653+3's
// 31850 clauses, past the slot of the lane before its first step.
typedef struct {
  u32  key[128];   // a definition's label + 1, 0 for an empty slot
  u64  bits[128];
  u64 *mask;       // per clause id below n
  u32  n, cap;
} CnfDefBits;

static u32 cnf_def_bits_slot(u32 lab) {
  return (lab * 0x9E3779B1u) >> 25;
}

static void cnf_def_bits_init(CnfDefBits *db, const u32 *labs, u32 n_defs) {
  memset(db->key, 0, sizeof db->key);
  for (u32 d = 0u; d < n_defs; d++) {
    u32 h = cnf_def_bits_slot(labs[d]);
    while (db->key[h] != 0u && db->key[h] != labs[d] + 1u) {
      h = (h + 1u) & 127u;
    }
    if (db->key[h] == 0u) {
      db->key[h] = labs[d] + 1u;
      db->bits[h] = 0ull;
    }
    db->bits[h] |= 1ull << d;
  }
  db->mask = NULL;
  db->n = db->cap = 0u;
}

static u64 cnf_term_def_bits(const CnfDefBits *db, Term t) {
  if (term_tag(t) != TAG_CTR) return 0ull;
  u64 m = 0ull;
  for (u32 h = cnf_def_bits_slot(term_ext(t)); db->key[h] != 0u; h = (h + 1u) & 127u) {
    if (db->key[h] == term_ext(t) + 1u) {
      m = db->bits[h];
      break;
    }
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    m |= cnf_term_def_bits(db, term_ctr_at(t, i));
  }
  return m;
}

static u64 cnf_clause_def_bits(const CnfDefBits *db, const FolClause *c) {
  if (c == NULL) return 0ull;
  u64 m = 0ull;
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    if (term_tag(a) != TAG_CTR) continue;
    u32 n = term_ctr_n(a);
    for (u32 k = 0u; k < n; k++) {
      m |= cnf_term_def_bits(db, term_ctr_at(a, k));
    }
  }
  return m;
}

static u64 cnf_def_mask(const CnfState *s, CnfDefBits *db, u32 id) {
  if (id >= db->n) {
    if (id >= db->cap) {
      u32 cap = db->cap * 2u > s->n ? db->cap * 2u : s->n;
      if (cap <= id) cap = id + 1u;
      u64 *m = (u64 *)realloc(db->mask, (size_t)cap * sizeof(u64));
      if (m == NULL) {
        return cnf_clause_def_bits(db, s->clauses[id]);
      }
      db->mask = m;
      db->cap = cap;
    }
    for (u32 i = db->n; i <= id; i++) {
      db->mask[i] = cnf_clause_def_bits(db, s->clauses[i]);
    }
    db->n = id + 1u;
  }
  return db->mask[id];
}

// Unfold non-recursive function definitions f(X1..Xn) = rhs across the input
// clause set before saturation, recording every rewrite as a traced
// FOL_INF_DEMOD step regardless of term ordering orientation. Retires pure
// definitions whose defined symbol no longer occurs anywhere else.
fn u32 cnf_unfold_definitions(CnfState *s) {
  if (s == NULL || s->status != ATP_RUNNING || s->n < 2u) return 0u;
  u32 total = 0u;
  for (u32 pass = 0u; pass < 4u && s->status == ATP_RUNNING; pass++) {
    u32 pass_unfolds = 0u;
    u32 n_cand = s->n;
    // Collect candidate definitions in this pass.
    u32 def_ids[64], def_labs[64];
    u8  def_side[64];
    u32 n_defs = 0u;
    for (u32 i = 0u; i < n_cand && n_defs < 64u; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || s->cassume[i] != 0u) continue;
      if (c->n_lits != 1u || c->lits[0].sign != 0u || !fol_atom_is_eq(c->lits[0].atom)) continue;
      Term s0 = term_ctr_at(c->lits[0].atom, 0u);
      Term s1 = term_ctr_at(c->lits[0].atom, 1u);
      u32 lab0 = 0u, lab1 = 0u;
      u8 ok0 = cnf_is_func_def_side(s0, s1, &lab0);
      u8 ok1 = cnf_is_func_def_side(s1, s0, &lab1);
      if (!ok0 && !ok1) continue;
      u8 side = 0u;
      u32 lab = lab0;
      if (ok0 && ok1) {
        // Synonym f(X)=g(X): unfold the higher-label symbol into the lower.
        if (lab1 > lab0) { side = 1u; lab = lab1; }
      } else if (ok1) {
        side = 1u;
        lab = lab1;
      }
      def_ids[n_defs]  = i;
      def_side[n_defs] = side;
      def_labs[n_defs] = lab;
      n_defs++;
    }
    if (n_defs == 0u) break;
    CnfDefBits db;
    cnf_def_bits_init(&db, def_labs, n_defs);
    for (u32 d = 0u; d < n_defs && s->status == ATP_RUNNING; d++) {
      u32 def_id = def_ids[d];
      u32 lab = def_labs[d];
      if (s->clauses[def_id] == NULL) continue;
      // Skip symbols defined by multiple distinct equations.
      u32 dup_def = 0u;
      for (u32 d2 = 0u; d2 < n_defs; d2++) {
        if (d2 != d && def_labs[d2] == lab && s->clauses[def_ids[d2]] != NULL) {
          dup_def = 1u;
          break;
        }
      }
      if (dup_def) continue;
      Term eq_atom = s->clauses[def_id]->lits[0].atom;
      Term lhs = term_ctr_at(eq_atom, def_side[d]);
      Term rhs = term_ctr_at(eq_atom, 1u - def_side[d]);
      // Skip if rhs contains lab (could happen after an earlier unfold in pass).
      if (cnf_term_has_label(rhs, lab)) continue;
      Term plhs = thvm_rename_vars(lhs, FOL_RENAME_OFFSET);
      Term prhs = thvm_rename_vars(rhs, FOL_RENAME_OFFSET);

      const KboConfig *sv_kbo = s->cnf_kbo;
      const LpoConfig *sv_lpo = s->cnf_lpo;
      const RpoConfig *sv_rpo = s->cnf_rpo;
      const WpoConfig *sv_wpo = s->cnf_wpo;

      u32 n_snap = s->n;
      for (u32 cid = 0u; cid < n_snap && s->status == ATP_RUNNING; cid++) {
        if (cid == def_id) continue;
        if (s->clauses[cid] == NULL) continue;
        if (((cnf_def_mask(s, &db, cid) >> d) & 1ull) == 0ull) continue;
        u32 cur_id = cid;
        for (u32 step = 0u; step < 16u && s->status == ATP_RUNNING; step++) {
          if (s->clauses[cur_id] == NULL || s->cweight[cur_id] > 512u) break;
          s->cnf_kbo = NULL; s->cnf_lpo = NULL; s->cnf_rpo = NULL; s->cnf_wpo = NULL;
          u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
          FolClause *rew = cnf_demodulate_pre(s, plhs, prhs, s->clauses[cur_id]);
          s->cnf_kbo = sv_kbo; s->cnf_lpo = sv_lpo; s->cnf_rpo = sv_rpo; s->cnf_wpo = sv_wpo;
          if (rew == NULL) {
            cnf_reclaim(mark, gc_snap, kbo_snap);
            break;
          }
          cnf_settle_vars(s, rew);
          fol_clause_dedup(rew);
          u8 was_picked = s->cpicked[cur_id];
          cnf_retire(s, cur_id);
          pass_unfolds++;
          total++;
          if (fol_clause_is_empty(rew)) {
            cnf_empty_derived(s, rew, FOL_INF_DEMOD, def_id, cur_id);
            free(db.mask);
            return total;
          }
          if (cnf_tautology(s, rew)) {
            fol_clause_free(rew);
            break;
          }
          i32 nid = cnf_add_clause_traced(s, rew, FOL_INF_DEMOD, def_id, cur_id);
          if (nid < 0) {
            fol_clause_free(rew);
            break;
          }
          u32 uid = (u32)nid;
          if (was_picked) s->cpicked[uid] = 1u;
          if (cnf_strip_trivial_stored(s, &uid)) {
            if (s->status != ATP_RUNNING) {
              free(db.mask);
              return total;
            }
            break;
          }
          if (was_picked) {
            if (s->discount) cnf_idx_sub_insert(s, uid);
            cnf_activate_clause(s, uid);
          }
          cur_id = uid;
        }
      }
      // If the defined symbol no longer occurs in any other live clause,
      // retire the definition (retaining it in corpse[] for proofs).
      if (s->status == ATP_RUNNING && s->clauses[def_id] != NULL) {
        u8 still_used = 0u;
        for (u32 i = 0u; i < s->n; i++) {
          if (i == def_id || s->clauses[i] == NULL) continue;
          if ((cnf_def_mask(s, &db, i) >> d) & 1ull) {
            still_used = 1u;
            break;
          }
        }
        if (!still_used) {
          cnf_retire(s, def_id);
        }
      }
    }
    free(db.mask);
    if (pass_unfolds == 0u) break;
  }
  cnf_flush_deferred(s);
  return total;
}

// Fold ground subterm definitions (Twee goal transformation, Vampire
// definition_folding) bottom-up across all loaded input clauses before
// saturation begins, tracing each rewrite as FOL_INF_DEMOD.
fn u32 cnf_fold_tgt_defs(CnfState *s, const i32 *def_cids, u32 n_defs) {
  if (s == NULL || def_cids == NULL || n_defs == 0u || s->status != ATP_RUNNING) {
    return 0u;
  }
  u32 max_def = 0u;
  for (u32 k = 0u; k < n_defs; k++) {
    if (def_cids[k] >= 0 && (u32)def_cids[k] > max_def) {
      max_def = (u32)def_cids[k];
    }
  }
  u8 *is_def = (u8 *)calloc((size_t)max_def + 1u, 1u);
  if (is_def == NULL) {
    return 0u;
  }
  for (u32 k = 0u; k < n_defs; k++) {
    if (def_cids[k] >= 0) {
      is_def[(u32)def_cids[k]] = 1u;
    }
  }
  u32 total = 0u;
  for (u32 k = 0u; k < n_defs && s->status == ATP_RUNNING; k++) {
    if (def_cids[k] < 0) {
      continue;
    }
    u32 def_id = (u32)def_cids[k];
    FolClause *dc = (def_id < s->n) ? s->clauses[def_id] : NULL;
    if (dc == NULL || dc->n_lits != 1u || dc->lits[0].sign != 0u ||
        !fol_atom_is_eq(dc->lits[0].atom)) {
      continue;
    }
    Term plhs = term_ctr_at(dc->lits[0].atom, 0u);
    Term prhs = term_ctr_at(dc->lits[0].atom, 1u);
    if (term_tag(plhs) != TAG_CTR) {
      continue;
    }
    u32 root_lab = term_ext(plhs);
    u32 n_snap = s->n;
    for (u32 i = 0u; i < n_snap && s->status == ATP_RUNNING; i++) {
      if (i <= max_def && is_def[i]) {
        continue;
      }
      if (s->clauses[i] == NULL || !cnf_clause_has_label(s->clauses[i], root_lab)) {
        continue;
      }
      if (cnf_late_tick()) {
        s->status = ATP_ABORTED;
        break;
      }
      u32 cur_id = i;
      for (u32 step = 0u; step < 64u && s->status == ATP_RUNNING; step++) {
        if (s->clauses[cur_id] == NULL) {
          break;
        }
        u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
        FolClause *rew = cnf_demodulate_pre(s, plhs, prhs, s->clauses[cur_id]);
        if (rew == NULL) {
          cnf_reclaim(mark, gc_snap, kbo_snap);
          break;
        }
        cnf_settle_vars(s, rew);
        fol_clause_dedup(rew);
        u8 was_picked = s->cpicked[cur_id];
        u8 was_goal = s->cgoal[cur_id];
        cnf_retire(s, cur_id);
        total++;
        if (fol_clause_is_empty(rew)) {
          cnf_empty_derived(s, rew, FOL_INF_DEMOD, def_id, cur_id);
          free(is_def);
          return total;
        }
        if (cnf_tautology(s, rew)) {
          fol_clause_free(rew);
          break;
        }
        i32 nid = cnf_add_clause_traced(s, rew, FOL_INF_DEMOD, def_id, cur_id);
        if (nid < 0) {
          fol_clause_free(rew);
          break;
        }
        u32 uid = (u32)nid;
        s->cage[uid] = 0u;
        if (was_picked) {
          s->cgoal[uid] = was_goal;
          s->cpicked[uid] = 1u;
        }
        if (cnf_strip_trivial_stored(s, &uid)) {
          if (s->status != ATP_RUNNING) {
            free(is_def);
            return total;
          }
          break;
        }
        if (was_picked) {
          if (s->discount) {
            cnf_idx_sub_insert(s, uid);
          }
          cnf_activate_clause(s, uid);
        }
        cur_id = uid;
      }
    }
  }
  free(is_def);
  cnf_flush_deferred(s);
  return total;
}

// --- unit-resulting resolution (URR) -------------------------------------
// Resolves a multi-literal clause against active unit clauses simultaneously
// to derive only an empty clause (1 ec_only) or also units (2 full, 3 on).
// Materializes each successful derivation as a standard chain of binary
// FOL_INF_RESOLVE steps so proof checkers verify it natively.
#define CNF_URR_MAX_LITS    8u
#define CNF_URR_EMIT_BUDGET 256u
#define CNF_URR_TRY_BUDGET  4096u

// Vampire 5.0.1 Inferences/URResolution.cpp:82-90,130-146,281-286.
// Count literals, including the one kept for a unit conclusion. Two
// literals sharing just one variable can still give different resolvents.
static u8 cnf_urr_first_only(const FolClause *c) {
  u32 nonground = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (!cnf_term_is_ground(c->lits[i].atom, 0u) && ++nonground > 1u) {
      return 0u;
    }
  }
  return 1u;
}

static u8 cnf_urr_arg0_clash(Term a, Term b) {
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR) {
    return 0u;
  }
  u32 na = term_ctr_n(a), nb = term_ctr_n(b);
  if (na != nb) {
    return 1u;
  }
  if (na >= 1u) {
    Term a0 = term_ctr_at(a, 0u), b0 = term_ctr_at(b, 0u);
    if (term_tag(a0) == TAG_CTR && term_tag(b0) == TAG_CTR &&
        term_ext(a0) != term_ext(b0)) {
      return 1u;
    }
  }
  return 0u;
}

typedef struct {
  u32        id;
  u32        eq[2];
  FolClause *lift[2];
} CnfUrrUnit;

// A typed X = Y becomes tag(X) = tag(Y). Lift a ground disequality
// through the same tag only with proofs of both fixed points. The
// optional interval [first, side->id) contains siblings from this pass.
static u8 cnf_urr_lift(CnfState *s, FolLit lit, CnfUrrUnit *side, u32 *tries, u32 first) {
  const FolClause *unit = s->clauses[side->id];
  if (!unit || !s->n_sel_tags || lit.sign || !fol_atom_is_eq(lit.atom) ||
      s->cnvars[side->id] || s->cstale[side->id] || !unit->lits[0].sign ||
      term_ext(unit->lits[0].atom) != term_ext(lit.atom)) {
    return 0u;
  }
  Term x = term_ctr_at(lit.atom, 0u), y = term_ctr_at(lit.atom, 1u);
  if (term_tag(x) != TAG_CTR || term_tag(y) != TAG_CTR || term_ext(x) != term_ext(y) ||
      term_ctr_n(x) != 1u || term_ctr_n(y) != 1u ||
      term_tag(term_ctr_at(x, 0u)) != TAG_FVR || term_tag(term_ctr_at(y, 0u)) != TAG_FVR) {
    return 0u;
  }
  u32 tag = term_ext(x), j = 0u;
  while (j < s->n_sel_tags && s->sel_tags[j] != tag) {
    j++;
  }
  if (j == s->n_sel_tags) {
    return 0u;
  }
  const FolIdxBucket *b = cnf_idx_bucket(&s->idx_unit, cnf_idx_key(lit.atom, 0u), 0u);
  u32 active = b ? b->n : 0u;
  u32 fresh = side->id - first;
  for (u32 k = 0u; k < 2u; k++) {
    Term target = term_ctr_at(unit->lits[0].atom, k);
    for (u32 i = 0u; i < active + fresh && *tries; i++) {
      if (cnf_late_tick()) {
        s->status = ATP_ABORTED;
        return 0u;
      }
      u32 id = i < active ? (u32)b->ents[i] : first + (i - active);
      const FolClause *c = s->clauses[id];
      if (!c || (s->cstale[id] && !(s->cindexed[id] & CNF_VAV_NONSPLIT)) || c->n_lits != 1u ||
          c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom) ||
          term_ext(c->lits[0].atom) != term_ext(lit.atom)) {
        continue;
      }
      if (i < active) {
        if (s->cassume[id]) {
          continue;
        }
      } else {
        // A named component's original resolution still proves the
        // witness under its own assumptions. Cite that derivation,
        // never the component or a proof-only intermediate.
        if ((s->cpicked[id] && !(s->cindexed[id] & CNF_VAV_NONSPLIT)) ||
            s->trace[id].rule != FOL_INF_RESOLVE ||
            !cnf_aset_subset(s, s->cassume[id], s->cassume[side->id])) {
          continue;
        }
      }
      Term eq = c->lits[0].atom;
      for (u32 d = 0u; d < 2u && *tries; d++) {
        Term large = term_ctr_at(eq, d), small = term_ctr_at(eq, 1u - d);
        if (term_tag(large) != TAG_CTR || term_ext(large) != tag || term_ctr_n(large) != 1u ||
            term_tag(small) != TAG_CTR || term_ext(small) != term_ext(target) ||
            !kbo_eq(term_ctr_at(large, 0u), small)) {
          continue;
        }
        (*tries)--;
        side->lift[k] = fol_paramodulate(c, 0u, (u8)(1u - d), unit, 0u, &k, 1u);
        if (side->lift[k]) {
          side->eq[k] = id;
          break;
        }
      }
      if (side->lift[k]) {
        break;
      }
    }
    if (!side->lift[k]) {
      return 0u;
    }
    unit = side->lift[k];
  }
  return 1u;
}

#include "resolve_unit.c"

// An AVATAR conflict can retire the given unit during this scan. Like
// ordinary resolution, keep the caller's snapshot until deferred cleanup.
static FolClause *cnf_urr_resolve(CnfState *s, const FolClause *base, u32 li,
                                  const FolClause *unit, u32 uid, CnfUrrUnit *side, u32 *tries) {
  *side = (CnfUrrUnit){.id = uid};
  if (cnf_late_tick()) {
    s->status = ATP_ABORTED;
    return NULL;
  }
  Term a = base->lits[li].atom, b = unit->lits[0].atom;
  u8 clash = cnf_urr_arg0_clash(a, b);
  if (!clash && *tries) {
    (*tries)--;
    FolClause *out = fol_resolve_unit(s, base, li, unit, uid);
    if (out || s->proxy_only || s->status != ATP_RUNNING) {
      return out;
    }
  }
  // Vampire 5.0.1 Indexing/LiteralSubstitutionTree.hpp:90-103 queries
  // equalities both ways. In explicit urr=on retry failed pivots only.
  if (s->urr_sym && s->urr_mode == 3u && *tries && fol_atom_is_eq(a) && fol_atom_is_eq(b) &&
      term_ext(a) == term_ext(b)) {
    Term args[] = {term_ctr_at(b, 1u), term_ctr_at(b, 0u)};
    u8 compatible = 1u;
    for (u32 j = 0u; j < 2u; j++) {
      Term x = term_ctr_at(a, j);
      if (term_tag(x) == TAG_CTR && term_tag(args[j]) == TAG_CTR && term_ext(x) != term_ext(args[j])) {
        compatible = 0u;
        break;
      }
    }
    if (compatible) {
      (*tries)--;
      FolLit reversed = {term_new_ctr(term_ext(b), args, 2u), unit->lits[0].sign};
      FolClause tmp = {&reversed, 1u};
      return fol_resolve_unit(s, base, li, &tmp, FOL_NO_PARENT);
    }
  }
  if (clash && s->urr_tags && *tries && cnf_urr_lift(s, base->lits[li], side, tries, uid) && *tries) {
    (*tries)--;
    return fol_resolve_unit(s, base, li, side->lift[1], FOL_NO_PARENT);
  }
  return NULL;
}

static void cnf_urr_release(CnfUrrUnit *side) {
  if (side->lift[0]) {
    fol_clause_free(side->lift[0]);
    fol_clause_free(side->lift[1]);
  }
}

// Only successful paths need stored proof parents.
static i32 cnf_urr_parent(CnfState *s, const FolClause *c, FolInference rule, u32 a, u32 b) {
  FolClause *cp = cnf_clause_copy(c);
  if (!cp) {
    return -1;
  }
  u32 age = s->vq_on && rule == FOL_INF_RESOLVE ? CNF_AGE_URR_PREFIX : FOL_NO_PARENT;
  i32 id  = cnf_add_aged(s, cp, rule, a, b, age);
  if (id < 0) {
    fol_clause_free(cp);
    return -1;
  }
  s->cpicked[id] = 1u;
  cnf_retire(s, (u32)id);
  return id;
}

static u8 cnf_urr_emit(CnfState *s, u32 base_id, FolClause **chain,
                       const CnfUrrUnit *units, u32 depth, u8 has_goal) {
  if (s->sos_on == 1u && !has_goal) return 0u;
  if (s->proxy_only && (g_cnf_late || cnf_wall_fired())) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  u32 prev = base_id, uid = FOL_NO_PARENT;
  for (u32 k = 0u; k < depth; k++) {
    uid = units[k].id;
    for (u32 i = 0u; i < 2u && units[k].lift[i]; i++) {
      i32 id = cnf_urr_parent(s, units[k].lift[i], FOL_INF_PARAMOD, units[k].eq[i], uid);
      if (id < 0) {
        return 0u;
      }
      uid = (u32)id;
    }
    if (k + 1u < depth) {
      i32 id = cnf_urr_parent(s, chain[k + 1u], FOL_INF_RESOLVE, prev, uid);
      if (id < 0) {
        return 0u;
      }
      prev = (u32)id;
    }
  }
  FolClause *fin = cnf_clause_copy(chain[depth]);
  if (fin == NULL) return 0u;
  if (fin->n_lits == 0u) {
    cnf_empty_derived(s, fin, FOL_INF_RESOLVE, prev, uid);
    return (s->status != ATP_RUNNING) ? 1u : 0u;
  }
  cnf_consider_ready(s, fin, FOL_INF_RESOLVE, prev, uid, 1u);
  return (s->status != ATP_RUNNING) ? 1u : 0u;
}

static u8 cnf_urr_dfs(CnfState *s, u32 base_id, FolClause **chain,
                      CnfUrrUnit *units, u32 depth, u8 skip_used, u32 skipped_idx,
                      u8 has_goal, u32 *emit_budget, u32 *try_budget) {
  if (s->status != ATP_RUNNING || *emit_budget == 0u || *try_budget == 0u) {
    return 0u;
  }
  const FolClause *cur = chain[depth];
  if (cur->n_lits == 0u) {
    (*emit_budget)--;
    return cnf_urr_emit(s, base_id, chain, units, depth, has_goal);
  }
  // In ec_only the last literal must still resolve. Only a completed
  // refutation records the intermediate unit (Vampire URResolution.cpp:56,77,263-267).
  if (cur->n_lits == 1u && s->urr_mode != 1u) {
    if (depth >= 1u) {
      (*emit_budget)--;
      if (cnf_urr_emit(s, base_id, chain, units, depth, has_goal)) {
        return 1u;
      }
      if (skip_used || *emit_budget == 0u) {
        return 0u;
      }
    } else if (skip_used) {
      return 0u;
    }
  }
  u32 best_li = ~0u, best_cnt = ~0u;
  u32 zero_cnt = 0u, zero_li = ~0u;
  for (u32 i = 0u; i < cur->n_lits; i++) {
    if (skip_used && i == skipped_idx) {
      continue;
    }
    Term a = cur->lits[i].atom;
    u32 cnt = 0u;
    if (term_tag(a) == TAG_CTR) {
      const FolIdxBucket *b = cnf_idx_bucket(
          &s->idx_unit, cnf_idx_key(a, (u8)(1u - cur->lits[i].sign)), 0u);
      cnt = (b != NULL) ? b->n : 0u;
    }
    if (cnt == 0u) {
      zero_cnt++;
      zero_li = i;
      if (skip_used || zero_cnt >= 2u) {
        return 0u;
      }
      continue;
    }
    if (cnt < best_cnt) {
      best_cnt = cnt;
      best_li = i;
    }
  }
  if (zero_cnt == 1u) {
    if (cur->n_lits == 1u) {
      return 0u;
    }
    skip_used = 1u;
    skipped_idx = zero_li;
  }
  if (best_li == ~0u) {
    return 0u;
  }
  u8 first_only = s->urr_mode != 2u && cnf_urr_first_only(cur);
  Term ba = cur->lits[best_li].atom;
  u64 bkey = cnf_idx_key(ba, (u8)(1u - cur->lits[best_li].sign));
  const FolIdxBucket *b = cnf_idx_bucket(&s->idx_unit, bkey, 0u);
  if (b != NULL) {
    u32 bn = b->n;
    for (u32 e = 0u; e < bn && *emit_budget > 0u && *try_budget > 0u &&
                     s->status == ATP_RUNNING; e++) {
      b = cnf_idx_bucket(&s->idx_unit, bkey, 0u);
      if (b == NULL || e >= b->n) {
        break;
      }
      u32 uid = (u32)b->ents[e];
      const FolClause *uc = s->clauses[uid];
      if (uc == NULL || uc->n_lits != 1u || !cnf_is_active(s, uid)) {
        continue;
      }
      FolClause *next = cnf_urr_resolve(s, cur, best_li, uc, uid, &units[depth], try_budget);
      if (next == NULL) {
        cnf_urr_release(&units[depth]);
        continue;
      }
      u32 next_skip = skipped_idx;
      if (skip_used && skipped_idx != ~0u && best_li < skipped_idx) {
        next_skip--;
      }
      chain[depth + 1u] = next;
      u8 stop = cnf_urr_dfs(s, base_id, chain, units, depth + 1u, skip_used,
                            next_skip, (u8)(has_goal | s->cgoal[uid]),
                            emit_budget, try_budget);
      cnf_urr_release(&units[depth]);
      fol_clause_free(next);
      if (stop) {
        return 1u;
      }
      if (first_only) {
        break;
      }
    }
  }
  if (!skip_used && cur->n_lits >= 2u && *emit_budget > 0u &&
      *try_budget > 0u && s->status == ATP_RUNNING) {
    return cnf_urr_dfs(s, base_id, chain, units, depth, 1u, best_li,
                       has_goal, emit_budget, try_budget);
  }
  return 0u;
}

// A ground comparison against a diagonal or a ground comparison with
// one shared argument leaves just one equality for unification to assume.
static u8 cnf_uwa_mismatch(Term ground, Term other, u8 schema, Term pair[2]) {
  const FolArSym *op = fol_ar_sym_of(ground);
  if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_LESS || op->s != FOL_AR_INT ||
      term_tag(other) != TAG_CTR || term_ext(other) != term_ext(ground) ||
      term_ctr_n(ground) != 2u || term_ctr_n(other) != 2u) {
    return 0u;
  }
  Term x = term_ctr_at(other, 0u), y = term_ctr_at(other, 1u);
  Term a = term_ctr_at(ground, 0u), b = term_ctr_at(ground, 1u);
  if (schema) {
    if (term_tag(x) != TAG_FVR || x != y || kbo_eq(a, b)) {
      return 0u;
    }
    pair[0] = a;
    pair[1] = b;
  } else {
    u8 left = kbo_eq(a, x), right = kbo_eq(b, y);
    if (left == right) {
      return 0u;
    }
    pair[0] = left ? b : a;
    pair[1] = left ? y : x;
  }
  // Vampire Kernel/UnificationWithAbstraction.cpp, ONE_INTERP.
  const FolArSym *p = fol_ar_sym_of(pair[0]), *q = fol_ar_sym_of(pair[1]);
  return (p || q) && (!p || p->s == FOL_AR_INT) && (!q || q->s == FOL_AR_INT) &&
         !(p && q && p->kind == FOL_AR_K_NUM && q->kind == FOL_AR_K_NUM);
}

static void cnf_gen_uwa_unit(CnfState *s, u32 g) {
  const FolClause *gc = s->clauses[g];
  if (!gc || gc->n_lits != 1u || !fol_arith_pred(gc->lits[0].atom) ||
      s->cstale[g] || !cnf_is_active(s, g)) {
    return;
  }
  u64 key = cnf_idx_key(gc->lits[0].atom, !gc->lits[0].sign);
  u8 indexed = s->idx_on;
  const FolIdxBucket *bucket = indexed ? cnf_idx_bucket(&s->idx_res, key, 0u) : NULL;
  u32 n = indexed ? (bucket ? bucket->n : 0u) : s->n_active;
  for (u32 j = 0u; j < n && s->status == ATP_RUNNING; j++) {
    if (s->clauses[g] == NULL || s->cstale[g] || !cnf_is_active(s, g)) {
      return;
    }
    if (indexed) {
      bucket = cnf_idx_bucket(&s->idx_res, key, 0u);
      if (!bucket || j >= bucket->n) {
        return;
      }
    }
    u32 p = indexed ? (u32)(bucket->ents[j] >> 8) : s->active[j];
    FolLit gl = s->clauses[g]->lits[0];
    const FolClause *pc = s->clauses[p];
    if (!pc || pc->n_lits != 1u || gl.sign == pc->lits[0].sign || s->cstale[p] ||
        !cnf_is_active(s, p) || (s->sos_on == 1u && !cnf_goal(s, p) && !cnf_goal(s, g)) ||
        (s->cnvars[g] && s->cnvars[p])) {
      continue;
    }
    Term pair[2];
    Term ground = s->cnvars[g] ? pc->lits[0].atom : gl.atom;
    Term other = s->cnvars[g] ? gl.atom : pc->lits[0].atom;
    if (!cnf_uwa_mismatch(ground, other, s->cnvars[g] || s->cnvars[p], pair)) {
      continue;
    }
    u32 before = s->n;
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    FolClause *r = fol_clause_new(1u);
    if (r == NULL) {
      return;
    }
    r->lits[0] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, pair, 2u), .sign = 1u};
    cnf_consider(s, r, FOL_INF_CONSTRAINED_RESOLUTION, g, p);
    cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
  }
}

// A branch can produce both the sort witness and the disequality in
// one URR pass. Mode 3 also follows P(t) into ~P(X) | f(X) = c
// so demodulation can use f(t) = c before the branch changes.
// Snapshot the end to avoid processing this pass's own conclusions.
static void cnf_urr_follow(CnfState *s, u32 first, u32 *emits, u32 *tries) {
  if (s->urr_tags < 2u || !s->avatar_on || s->discount || !s->n_sel_tags || !s->idx_on) {
    return;
  }
  u32 end = s->n;
  FolClause *chain[CNF_URR_MAX_LITS + 2u];
  CnfUrrUnit units[CNF_URR_MAX_LITS + 2u];
  for (u32 id = first; id < end && *emits && *tries && s->status == ATP_RUNNING; id++) {
    const FolClause *u = s->clauses[id];
    if (!u || s->cpicked[id] || s->cstale[id] || !s->cassume[id] || s->cnvars[id] ||
        s->trace[id].rule != FOL_INF_RESOLVE || u->n_lits != 1u ||
        !cnf_is_active(s, id)) {
      continue;
    }
    Term atom = u->lits[0].atom;
    u8 lift = fol_atom_is_eq(atom);
    if (lift != u->lits[0].sign || (!lift && (s->urr_tags < 3u || term_tag(atom) != TAG_CTR))) {
      continue;
    }
    FolIdx *index = lift ? &s->idx_bsub_f : &s->idx_bsub;
    u32 count = lift ? s->n_sel_tags : 1u;
    for (u32 j = 0u; j < count; j++) {
      u32 tag = lift ? s->sel_tags[j] : 0u;
      u64 key = lift ? cnf_idx_fine_key(atom, 0u, tag) : cnf_idx_key(atom, 1u);
      const FolIdxBucket *b = cnf_idx_bucket(index, key, 0u);
      u32 n = b ? b->n : 0u;
      for (u32 i = 0u; i < n; i++) {
        if (!*emits || !*tries || s->status != ATP_RUNNING || !s->idx_on) {
          return;
        }
        if (cnf_late_tick()) {
          s->status = ATP_ABORTED;
          return;
        }
        b = cnf_idx_bucket(index, key, 0u);
        if (!b || i >= b->n || b->ents[i] >= first) {
          break;
        }
        u32 aid = (u32)b->ents[i];
        FolClause *a = s->clauses[aid];
        if (!a || !(s->cindexed[aid] & 2u) || s->cstale[aid] || !cnf_is_active(s, aid) ||
            a->n_lits < 2u || a->n_lits > CNF_URR_MAX_LITS) {
          continue;
        }
        for (u32 li = 0u; li < a->n_lits; li++) {
          FolLit lit = a->lits[li];
          if (lift) {
            if (lit.sign || !fol_atom_is_eq(lit.atom) || cnf_idx_arg0(lit.atom) != tag) {
              continue;
            }
          } else if (a->n_lits != 2u || !lit.sign || term_tag(lit.atom) != TAG_CTR ||
                     term_ext(lit.atom) != term_ext(atom) || cnf_urr_arg0_clash(lit.atom, atom) ||
                     a->lits[1u - li].sign || !fol_atom_is_eq(a->lits[1u - li].atom)) {
            continue;
          }
          units[0] = (CnfUrrUnit){.id = id};
          if ((!lift || cnf_urr_lift(s, lit, units, tries, first)) && *tries) {
            (*tries)--;
            chain[0] = a;
            chain[1] = fol_resolve_unit(s, a, li, lift ? units[0].lift[1] : u,
                                        lift ? FOL_NO_PARENT : id);
            if (chain[1] && (lift || (chain[1]->n_lits == 1u &&
                                     cnf_term_is_ground(chain[1]->lits[0].atom, 0u)))) {
              cnf_urr_dfs(s, aid, chain, units, 1u, s->urr_mode == 1u, ~0u,
                          s->cgoal[aid] | s->cgoal[id], emits, tries);
            }
            fol_clause_free(chain[1]);
          }
          cnf_urr_release(units);
          if (!s->clauses[id] || s->cstale[id] || !cnf_is_active(s, id) ||
              !s->clauses[aid] || s->cstale[aid] || !cnf_is_active(s, aid) ||
              !*emits || !*tries || s->status != ATP_RUNNING || !s->idx_on) {
            return;
          }
        }
      }
    }
  }
}

static void cnf_gen_urr(CnfState *s, u32 given_id) {
  if (s->urr_mode == 0u || !s->idx_on || s->status != ATP_RUNNING) return;
  FolClause *g = s->clauses[given_id];
  if (g == NULL) return;
  u32 n_before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32 emit_budget = CNF_URR_EMIT_BUDGET;
  u32 try_budget = CNF_URR_TRY_BUDGET;
  FolClause *chain[CNF_URR_MAX_LITS + 2u];
  CnfUrrUnit units[CNF_URR_MAX_LITS + 2u];
  u8 ec_only = (s->urr_mode == 1u) ? 1u : 0u;
  if (g->n_lits >= 2u && g->n_lits <= CNF_URR_MAX_LITS) {
    chain[0] = g;
    cnf_urr_dfs(s, given_id, chain, units, 0u, ec_only, ~0u,
                s->cgoal[given_id], &emit_budget, &try_budget);
  } else if (g->n_lits == 1u && term_tag(g->lits[0].atom) == TAG_CTR) {
    u64 ckey = cnf_idx_key(g->lits[0].atom, (u8)(1u - g->lits[0].sign));
    const FolIdxBucket *ub = cnf_idx_bucket(&s->idx_unit, ckey, 0u);
    if (ub != NULL) {
      u32 ubn = ub->n;
      for (u32 e = 0u; e < ubn && try_budget > 0u && s->status == ATP_RUNNING; e++) {
        ub = cnf_idx_bucket(&s->idx_unit, ckey, 0u);
        if (ub == NULL || e >= ub->n) break;
        u32 uid = (u32)ub->ents[e];
        if (uid == given_id) continue;
        const FolClause *uc = s->clauses[uid];
        if (uc == NULL || uc->n_lits != 1u || !cnf_is_active(s, uid)) continue;
        if (s->sos_on == 1u && !cnf_goal(s, given_id) && !cnf_goal(s, uid)) continue;
        if (cnf_urr_arg0_clash(g->lits[0].atom, uc->lits[0].atom)) continue;
        try_budget--;
        if (cnf_late_tick()) {
          s->status = ATP_ABORTED;
          break;
        }
        FolClause *ec = fol_resolve_unit(s, g, 0u, uc, uid);
        if (ec != NULL) {
          cnf_empty_derived(s, ec, FOL_INF_RESOLVE, given_id, uid);
          if (s->status != ATP_RUNNING || s->urr_mode != 2u) {
            break;
          }
        }
      }
    }
    const FolIdxBucket *b = cnf_idx_bucket(&s->idx_bsub, ckey, 0u);
    if (b != NULL) {
      u32 bn = b->n;
      for (u32 e = 0u; e < bn && emit_budget > 0u && try_budget > 0u &&
                       s->status == ATP_RUNNING; e++) {
        b = cnf_idx_bucket(&s->idx_bsub, ckey, 0u);
        if (b == NULL || e >= b->n) break;
        u32 aid = (u32)b->ents[e];
        if (aid == given_id || !s->cpicked[aid]) continue;
        FolClause *ac = s->clauses[aid];
        if (ac == NULL || ac->n_lits < 2u || ac->n_lits > CNF_URR_MAX_LITS) continue;
        if (!cnf_is_active(s, aid)) continue;
        for (u32 li = 0u; li < ac->n_lits && emit_budget > 0u && try_budget > 0u &&
                          s->status == ATP_RUNNING; li++) {
          if (ac->lits[li].sign == g->lits[0].sign) continue;
          if (term_tag(ac->lits[li].atom) != TAG_CTR ||
              term_ext(ac->lits[li].atom) != term_ext(g->lits[0].atom)) continue;
          FolClause *step1 = cnf_urr_resolve(s, ac, li, g, given_id, &units[0], &try_budget);
          if (step1 == NULL) {
            cnf_urr_release(&units[0]);
            continue;
          }
          chain[0] = ac;
          chain[1] = step1;
          u8 stop = cnf_urr_dfs(s, aid, chain, units, 1u, ec_only, ~0u,
                                (u8)(s->cgoal[aid] | s->cgoal[given_id]),
                                &emit_budget, &try_budget);
          cnf_urr_release(&units[0]);
          fol_clause_free(step1);
          if (stop) break;
        }
      }
    }
  }
  cnf_urr_follow(s, n_before, &emit_budget, &try_budget);
  cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);
}

// Interpreted arithmetic (src/fol/arith.c) on an input clause, which
// reached the given loop without cnf_consider: retire it for its
// simplification.  An input that arithmetic makes true stays: the
// theory facts (int_sum(int_m1,int_1) = int_0) are the rewrite rules
// that instantiate a variable under an operation (int_sum(X,int_1)).
static u8 cnf_arith_given(CnfState *s, u32 id) {
  u8 flat = cnf_flattened(s, s->trace[id].rule, s->trace[id].parent_a);
  if (!fol_arith_on() || (!flat && s->trace[id].rule != FOL_INF_INPUT) ||
      (s->ev_exact && (s->cgoal[id] & CNF_THEORY_AXIOM))) {
    return 0u;
  }
  u8 taut = 0u;
  FolInference rule;
  FolClause *d = cnf_arith_simp(s, s->clauses[id], flat, &taut, &rule);
  if (taut) {
    return 0u;
  }
  if (d == NULL) {
    return 0u;
  }
  if (cnf_tautology(s, d)) {
    fol_clause_free(d);
    return 0u;
  }
  cnf_retire(s, id);
  cnf_consider(s, d, rule, id, FOL_NO_PARENT);
  return 1u;
}

// from: the last step from id to the clause that replaces it. Vampire drops a
// premise its simpler form makes redundant whatever becomes of that form;
// elsewhere it stays unless the form is stored as it is.
static u8 cnf_cautious_retire(CnfState *s, u32 id, u32 from, u32 first, FolInference rule) {
  if (s->status == ATP_RUNNING && s->clauses[id] != NULL && s->ev_exact) {
    cnf_retire(s, id);
  }
  if (s->status == ATP_RUNNING && s->clauses[id] != NULL) {
    for (u32 i = first; i < s->n; i++) {
      if (s->clauses[i] != NULL && !s->cpicked[i] && !s->cstale[i] &&
          s->trace[i].rule == rule && s->trace[i].parent_a == from &&
          s->cassume[i] == s->cassume[id]) {
        cnf_retire(s, id);
        cnf_retired_by(s, id, i, FOL_NO_PARENT);
        break;
      }
    }
  }
  return s->clauses[id] == NULL;
}

static u8 cnf_gve_cautious(CnfState *s, u32 id) {
  if (s->gve != 2u || !fol_arith_on() || s->clauses[id] == NULL) {
    return 0u;
  }
  u32 first = s->n, from = id;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u8 redundant = 1u;
  FolInference rule = FOL_INF_GVE;
  FolClause *d = NULL;
  if (cnf_flattened(s, s->trace[id].rule, s->trace[id].parent_a)) {
    d = fol_flatten_eliminate(s->clauses[id]);
  }
  if (d) {
    redundant = 0u;
  } else {
    d = fol_arith_gve_step(s->clauses[id], s->ev_exact ? &rule : NULL, &redundant);
  }
  // Vampire eliminates until no variable is left to (Inferences/LfpRule.hpp).
  while (d != NULL && s->ev_exact) {
    FolInference by;
    cnf_settle_vars(s, d);
    FolClause *next = fol_arith_gve_step(d, &by, &redundant);
    i32 mid = next != NULL ? cnf_add_aged(s, d, rule, from, FOL_NO_PARENT, from) : -1;
    if (mid < 0) {
      fol_clause_free(next);
      break;
    }
    s->cpicked[(u32)mid] = 1u;
    cnf_retire(s, (u32)mid);
    from = (u32)mid;
    d    = next;
    rule = by;
  }
  if (d != NULL) {
    cnf_consider(s, d, rule, from, FOL_NO_PARENT);
  }
  cnf_reclaim_consider(s, first, mark, gc_snap, kbo_snap);
  return redundant ? cnf_cautious_retire(s, id, from, first, rule) : s->clauses[id] == NULL;
}

// Vampire 5.0.1 Inferences/InferenceEngine.cpp:520-590. Each changed
// literal must strictly decrease. Otherwise generate and keep the given.
static u8 cnf_cautious_smaller(const CnfState *s, const FolClause *c, const FolClause *d) {
  u8 smaller = 1u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (d->lits[i].atom == c->lits[i].atom) {
      continue;
    }
    KboCmp cmp = s->vq_lit ? cnf_vlit_cmp(s, &d->lits[i], &c->lits[i])
                           : cnf_lit_cmp(s, &d->lits[i], &c->lits[i]);
    if (cmp != KBO_LT) {
      smaller = 0u;
      break;
    }
  }
  return smaller;
}

// Saturation/SaturationAlgorithm.cpp:1527-1537 puts cautious
// cancellation between polynomial evaluation and Gaussian elimination.
static u8 cnf_cancel_cautious(CnfState *s, u32 id) {
  if (s->canc != 2u || !fol_arith_on() || !s->clauses[id]) {
    return 0u;
  }
  u32 first = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause *d = fol_arith_cancel(s->clauses[id]);
  u8 smaller = d && cnf_cautious_smaller(s, s->clauses[id], d);
  if (d) {
    cnf_consider(s, d, FOL_INF_CANCEL, id, FOL_NO_PARENT);
  }
  cnf_reclaim_consider(s, first, mark, gc_snap, kbo_snap);
  return smaller ? cnf_cautious_retire(s, id, id, first, FOL_INF_CANCEL) : s->clauses[id] == NULL;
}

static u8 cnf_ev_cautious(CnfState *s, u32 id) {
  if ((s->ev_mode != 2u && s->ev_mode != 3u) || !fol_arith_on() || s->clauses[id] == NULL) {
    return 0u;
  }
  const FolClause *c = s->clauses[id];
  u32 first = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  // A rewrite or AVATAR split can expose t < t after input evaluation.
  // The interpreted predicate supplies the sort even in a mixed problem.
  if (cnf_ground_self_less(c) && !c->lits[0].sign) {
    cnf_consider(s, fol_clause_new(0u), FOL_INF_EVAL, id, FOL_NO_PARENT);
    cnf_reclaim_consider(s, first, mark, gc_snap, kbo_snap);
    return 1u;
  }
  // SimplifyingGeneratingLiteralSimplification::simplify: a clause that shows
  // true goes, and one that only loses literals stays beside the shorter one.
  u8         taut = 0u;
  FolClause *cut = s->ev_exact ? fol_arith_decide(c, 0u, &taut) : NULL;
  if (taut || cut != NULL) {
    u8 gone = taut && !(s->cgoal[id] & CNF_THEORY_AXIOM);
    if (gone) {
      cnf_retire(s, id);
    } else if (cut != NULL) {
      cnf_consider(s, cut, FOL_INF_EVAL, id, FOL_NO_PARENT);
    }
    cnf_reclaim_consider(s, first, mark, gc_snap, kbo_snap);
    return s->clauses[id] == NULL;
  }
  // Order alone is no change here (PolynomialEvaluation.cpp:30-79).
  FolClause *d = fol_ar_polyeval(c, s->ev_exact || s->ev_mode == 3u);
  if (d == NULL) {
    cnf_reclaim_consider(s, first, mark, gc_snap, kbo_snap);
    return 0u;
  }
  u8 smaller = cnf_cautious_smaller(s, c, d);
  cnf_consider(s, d, FOL_INF_POLYEVAL, id, FOL_NO_PARENT);
  cnf_reclaim_consider(s, first, mark, gc_snap, kbo_snap);
  return smaller ? cnf_cautious_retire(s, id, id, first, FOL_INF_POLYEVAL) : s->clauses[id] == NULL;
}

// Vampire's theory instantiation simplifies before anything generates, and a
// premise it finds redundant generates nothing (CompositeSGI::generateSimplify).
static void cnf_gen_thi(CnfState *s, u32 id) {
  if (s->thi_mode == 0u || s->clauses[id] == NULL || !cnf_is_active(s, id) || cnf_theory_only(s, id)) {
    return;
  }
  u32 n_before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  // The theory axioms are known apart only in Vampire's input order.
  if (s->thi_drop && s->ev_exact && fol_smt_tautology(s->clauses[id], s->thi_mode)) {
    cnf_retire(s, id);
  } else {
    cnf_consider(s, fol_arith_thi(s->clauses[id], s->thi_mode), FOL_INF_THI, id, FOL_NO_PARENT);
  }
  cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);
}

// One Otter-style given-clause step.
// Vampire's generating inferences in Vampire's order (THVM_FOL_VGEN).
#include "vgen.c"
#include "fdi.c"
#include "fgj.c"
#include "uwa.c"
#include "bound_resolution.c"
#include "ac_cancel.c"
#include "pri_net.c"

// Split at activation (sac): the given's components, or under Vampire's
// AVATAR its name as a non-splittable.  1 when the given is consumed.
static u8 cnf_given_split(CnfState *s, u32 given_id) {
  FolInference rule = s->trace[given_id].rule;
  if (s->irw && s->avatar_on == 2u) {
    // Keep input scope across the rewrite chain without changing proof parents.
    u32 id = given_id;
    u8 rewritten = 0u;
    while ((s->trace[id].rule == FOL_INF_IRW || s->trace[id].rule == FOL_INF_REFLEX) &&
           s->trace[id].parent_a < id && s->trace[id].parent_b == FOL_NO_PARENT) {
      rewritten |= s->trace[id].rule == FOL_INF_IRW;
      id = s->trace[id].parent_a;
    }
    if (rewritten && s->trace[id].rule == FOL_INF_INPUT) {
      rule = FOL_INF_INPUT;
    }
  }
  i32 sp = cnf_try_split(s, s->clauses[given_id], rule,
                         FOL_NO_PARENT, FOL_NO_PARENT, s->cgoal[given_id],
                         (i32)given_id, 0u);
  if (sp == -2) {
    cnf_vav_cleave_whole(s, given_id);
    sp = cnf_vav_nonsplit(s, s->clauses[given_id], s->trace[given_id].rule,
                          FOL_NO_PARENT, FOL_NO_PARENT, s->cgoal[given_id],
                          (i32)given_id);
  }
  if (sp < 0) {
    return 0u;
  }
  if (s->vav_queue) {
    s->cindexed[given_id] &= (u8)~2u;   // a record now, active or not before
  }
  (void)cnf_vgen_shelve(s, given_id, 0u);
  return 1u;
}

// A step can end before its generation with clauses in the queue: the
// backward replacements Discount built, or the empty clause that a cut of
// the given left.  A new model is only ever taken with the queue empty.
static AtpStatus cnf_end_step(CnfState *s) {
  if (s->vgen != NULL && s->vgen->n_pend) {
    cnf_vg_flush(s, s->vgen);
  }
  s->step++;
  cnf_flush_deferred(s);
  return s->status;
}

fn AtpStatus cnf_step(CnfState *s) {
  if (s == NULL) return ATP_ABORTED;
#ifdef FOL_HEAP_SELFCHECK
  g_cnf_self = s;
#endif
  if (s->status != ATP_RUNNING) return s->status;
  if (s->step >= s->step_cap) {
    s->status = ATP_ABORTED;
    return s->status;
  }
  // Clauses a new model brings back may split (doUnprocessedLoop,
  // SaturationAlgorithm.cpp:1192-1220).
  while (s->vav_on && s->vav_dirty) {
    cnf_vav_recompute(s);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }

  if (s->vgen != NULL && !s->vgen->entered) {
    cnf_vgen_entry(s);
    while (s->status == ATP_RUNNING && s->vav_on && s->vav_dirty) {
      cnf_vav_recompute(s);
    }
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->gs_on && !s->gs_entered) {
    cnf_gs_inputs(s);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->smt_on == 1u && s->avatar_on && fol_arith_on()) {
    cnf_smt_check(s);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
    if (s->vav_on && s->vav_dirty) {
      cnf_vav_recompute(s);
      if (s->status != ATP_RUNNING) {
        return s->status;
      }
    }
  }
  if (s->otter_fd) {
    cnf_otter_sync(s);
  }
  if (s->pf != NULL) {
    cnf_pf_start(s);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  u32 given_id = cnf_pop_passive(s);
  if (s->pf != NULL && given_id != ~0u) {
    cnf_px_pop(s, given_id);
  }
  if (given_id == ~0u) {
    // LRS discarded passive clauses: a drained queue is then a
    // resource artifact, NOT a saturation of the input -- report the
    // bounded-abort status so no caller (the FOF pre-pass SInE
    // saturated-cone retry, any Satisfiable claim) misreads it.
    s->status = (s->lrs_on && s->lrs_dropped > 0u) ? ATP_ABORTED
                                                   : ATP_QUEUE_EMPTY;
    return s->status;
  }
  // SaturationAlgorithm.cpp:1292-1294 counts the current pick before
  // simplification. Its conclusions reach LRS before s->step advances.
  if (s->vgen != NULL) {
    s->vgen->selections++;
  }
  if (s->sq != NULL && s->sq->nicw && s->sq->trace) {
    u32 guards = 0u;
    (void)cnf_aset_list(s, s->cassume[given_id], &guards);
    fprintf(stderr, "[TW] pick id=%u weight=%u guards=%u base=%u priority=%u\n",
            given_id, s->cweight[given_id], guards, s->cpri[given_id], cnf_selection_key(s, given_id));
  }
  if (s->vav_pick_fs && cnf_vav_pick_subsumed(s, given_id)) {
    return cnf_end_step(s);
  }
  if (cnf_arith_given(s, given_id)) {
    return cnf_end_step(s);
  }

  if (s->discount) {
    // Discount: the given meets the active set only now -- forward-demodulate
    // against active unit equalities that arrived while it sat in passive,
    // drop if subsumed, simplify via FSR, then backward-simplify active.
    u32 selected = given_id;
    if ((s->vgen != NULL && (!s->avatar_on || s->vav_on)) ? cnf_vgen_select(s, given_id)
                                                          : cnf_discount_pop_demod(s, &given_id)) {
      return cnf_end_step(s);
    }
    // Discount can expose new arithmetic after the input simplification.
    // In force mode trace the evaluation against the final rewrite.
    if ((s->ev_mode == 1u || s->canc == 1u) && given_id != selected &&
        cnf_demod_arith(s, given_id)) {
      return cnf_end_step(s);
    }
    if ((s->context_subsumption && fol_fgj_context(s, s->clauses[given_id], given_id)) ||
        (s->fgj_on && (s->vgen != NULL
                         ? fol_fgj(s, s->clauses[given_id], given_id, s->cassume[given_id])
                         : cnf_fgj_tautology(s, s->clauses[given_id], s->cassume[given_id])))) {
      cnf_retire(s, given_id);
      return cnf_end_step(s);
    }
    if (s->der && cnf_der_stored(s, &given_id, 1u)) {
      return cnf_end_step(s);
    }
    // Clear cpicked for the subsumption check so the unindexed scan path
    // does not find the clause subsuming itself.
    s->cpicked[given_id] = 0u;
    u32 sub_by = FOL_NO_PARENT;
    u8 allow_ns = (s->avatar_on && s->n_guards > 0u) ? 1u : 0u;
    CnfClauseSig gsig;
    cnf_stored_sig(s, given_id, &gsig);
    u8 sub = cnf_is_subsumed_ex(s, s->clauses[given_id], s->cassume[given_id], allow_ns, &sub_by,
                                &gsig);
    s->cpicked[given_id] = 1u;
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
      return s->status;
    }
    if (sub) {
      if (sub_by == FOL_NO_PARENT) {
        cnf_retire(s, given_id);
        return cnf_end_step(s);
      }
      if (cnf_park_by(s, given_id, sub_by)) {
        return cnf_end_step(s);
      }
    }
  } else if (s->vgen != NULL && s->fgj_on &&
             fol_fgj(s, s->clauses[given_id], given_id, s->cassume[given_id])) {
    // Vampire tests ground joinability on the clause it selected, in every
    // saturation algorithm (Saturation/SaturationAlgorithm.cpp:1300-1313).
    cnf_retire(s, given_id);
    return cnf_end_step(s);
  }
  if (((s->fsr || s->fsd || (s->flr && s->discount)) && cnf_forward_subresolve(s, &given_id)) ||
      (s->gs_on && cnf_gs_selected(s, &given_id)) ||
      (s->irw && cnf_irw_selected(s, &given_id))) {
    return cnf_end_step(s);
  }
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return s->status;
  }
  // Vampire's Discount forward-simplifies the clause it selected, and that
  // ends in a split (SaturationAlgorithm::forwardSimplify). A clause that
  // waited in passive while its component was named goes to the SAT solver.
  if (s->discount && s->vgen != NULL && s->avatar_on && s->vav_on && !s->sac &&
      cnf_given_split(s, given_id)) {
    return cnf_end_step(s);
  }
  // Vampire's Discount simplifies backward with the given before it
  // activates and splits it (Saturation/Discount.cpp:30-41,
  // SaturationAlgorithm.cpp:1097-1114).
  u8 split_late = (s->vav_on && s->discount) ? 1u : 0u;
  if (s->avatar_on && s->sac && !split_late && cnf_given_split(s, given_id)) {
    return cnf_end_step(s);
  }
  if (s->avatar_on && !s->vav_on && cnf_avatar_unit_link(s, given_id)) {
    return cnf_end_step(s);
  }
  if (s->discount) {
    if (!split_late) {
      cnf_idx_sub_insert(s, given_id);
    }
    cnf_backward_clauses(s, given_id, 1u);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  // Otter inputs bypass cnf_consider. Also check the selected side
  // against clauses admitted since it was queued.
  if (s->bsd) {
    cnf_backward_subdemod(s, given_id);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->discount) {
    cnf_backward_demod(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
    if (s->avatar_on && (s->cstale[given_id] || (!cnf_is_active(s, given_id) && cnf_park(s, given_id)))) {
      return cnf_end_step(s);
    }
  }
  if (split_late) {
    if (s->avatar_on && s->sac && cnf_given_split(s, given_id)) {
      return cnf_end_step(s);
    }
    cnf_idx_sub_insert(s, given_id);
  }

  if (cnf_activate_clause(s, given_id) != ATP_RUNNING) {
    return s->status;
  }
  u8 evaluated_away = cnf_ev_cautious(s, given_id);
  if (!evaluated_away && s->status == ATP_RUNNING && s->canc == 2u) {
    evaluated_away = cnf_cancel_cautious(s, given_id);
  }
  if (!evaluated_away && s->status == ATP_RUNNING && s->gve == 2u) {
    evaluated_away = cnf_gve_cautious(s, given_id);
  }
  if (s->status != ATP_RUNNING) {
    return s->status;
  }
  if (evaluated_away) {
    return cnf_end_step(s);
  }
  if (cnf_arith_checks(s)) {
    cnf_arith_theory(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
  }
  if (s->ac_cancel) {
    cnf_ac_cancel(s, given_id);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->urr_mode > 0u && !(s->vgen != NULL && s->vgen->gen && cnf_vg_urr(s))) {
    cnf_gen_urr(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
  }
  if (s->bound_res) {
    cnf_gen_bound_resolution(s, given_id);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->uwa_unit && !s->no_br && fol_arith_on()) {
    cnf_gen_uwa_unit(s, given_id);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->uwa_sup) {
    cnf_gen_uwa_sup(s, given_id);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  if (s->vgen != NULL && s->vgen->gen) {
    cnf_gen_thi(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
    if (s->clauses[given_id] == NULL) {
      return cnf_end_step(s);
    }
    cnf_vgen_generate(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
    return cnf_end_step(s);
  }

  // Self-inferences first.
  cnf_gen_factoring(s, given_id);
  if (s->status != ATP_RUNNING) return s->status;
  cnf_gen_reflex(s, given_id);
  if (s->status != ATP_RUNNING) return s->status;
  cnf_gen_eq_factoring(s, given_id);
  if (s->status != ATP_RUNNING) return s->status;
  // Self-paramod: given's own equality literals against its other
  // literals.  Useful when a clause carries both an equation and a
  // predicate atom that the equation rewrites.
  cnf_gen_paramod(s, given_id, given_id);
  if (s->status != ATP_RUNNING) return s->status;

  // Cross-inferences with every other active clause.  Snapshot the
  // active count before the loop -- new clauses added during the
  // step go straight to passive, not active.  Skip slots whose
  // clauses[] has been NULLed by backward subsumption.
  u32 active_snapshot = s->n_active;
  if (s->clauses[given_id] == NULL) {
    // Backward subsumption clobbered the given clause; skip its
    // cross-inferences.  Continue stepping (another passive will
    // pop next iteration).
    return cnf_end_step(s);
  }
  if (!(s->idx_on && cnf_idx_partners(s, given_id, active_snapshot))) {
    for (u32 k = 0; k < active_snapshot; k++) {
      // Mid-step model flip: see cnf_idx_partners.
      if (!cnf_is_active(s, given_id) && cnf_park(s, given_id)) break;
      u32 a_id = s->active[k];
      if (a_id == given_id) continue;
      if (s->clauses[a_id] == NULL || s->cstale[a_id]) continue;
      // Model-guided activation: park FALSE-branch partners (see
      // cnf_idx_partners).
      if (!cnf_is_active(s, a_id) && cnf_park(s, a_id)) continue;
      cnf_gen_resolution(s, given_id, a_id);
      if (s->status != ATP_RUNNING) return s->status;
      // Paramodulation BOTH directions: given's equalities -> active,
      // active's equalities -> given.
      cnf_gen_paramod(s, given_id, a_id);
      if (s->status != ATP_RUNNING) return s->status;
      cnf_gen_paramod(s, a_id, given_id);
      if (s->status != ATP_RUNNING) return s->status;
    }
  }
  if (s->status != ATP_RUNNING) return s->status;

  cnf_gen_thi(s, given_id);
  if (s->status != ATP_RUNNING) return s->status;

  return cnf_end_step(s);
}

// Run the loop to a terminal status (or step_cap).  Returns the
// final status.
fn AtpStatus cnf_run(CnfState *s) {
  if (s == NULL) return ATP_ABORTED;
  while (s->status == ATP_RUNNING) {
    AtpStatus st = cnf_step(s);
    if (st != ATP_RUNNING) break;
  }
  return s->status;
}

static u8 cnf_aset_all_true(const CnfState *s, u32 x) {
  u32 n = 0u;
  const u32 *gl = cnf_aset_list(s, x, &n);
  for (u32 i = 0u; i < n; i++) {
    if (s->model[gl[i]] == 0u) return 0u;
  }
  return 1u;
}

static u8 cnf_aset_any_true(const CnfState *s, u32 x) {
  u32 n = 0u;
  const u32 *gl = cnf_aset_list(s, x, &n);
  for (u32 i = 0u; i < n; i++) {
    if (s->model[gl[i]] != 0u) return 1u;
  }
  return 0u;
}

// Whether clause c belongs to the final saturated set, its assumptions
// true: live, activated and not parked; parked by a clause that does
// (cnf_park_by); or retired as redundant by clauses that do
// (cnf_retired_by), since a clause redundant by redundant clauses is
// redundant by what makes them so. A unit the AVATAR link handed to its
// component is never activated, and a clause retired without a recorded
// reason is not followed, so both stay refusals. *budget bounds the walk.
static u8 cnf_final_covered(const CnfState *s, u32 c, u32 *budget) {
  if (*budget == 0u || c >= s->n || !cnf_aset_all_true(s, s->cassume[c])) {
    return 0u;
  }
  (*budget)--;
  if (s->clauses[c] == NULL) {
    u32 w1 = s->cret_by[2u * c], w2 = s->cret_by[2u * c + 1u];
    return w1 != ~0u && cnf_final_covered(s, w1, budget) &&
           (w2 == ~0u || cnf_final_covered(s, w2, budget));
  }
  if (s->cstale[c]) {
    return s->cpark_by[c] != ~0u && cnf_final_covered(s, s->cpark_by[c], budget);
  }
  return (s->cindexed[c] & 2u) != 0u;
}

// Whether clause id, its assumptions true, is a tautology or subsumed by a
// clause of the final saturated set once that set has rewritten it.  The
// rewrites are those of the search, each redundant by smaller clauses, so
// the clause itself is redundant.
static u8 cnf_final_reduces(CnfState *s, u32 id) {
  FolClause *c = cnf_clause_copy(s->clauses[id]);
  u32 asum = s->cassume[id];
  u64 lost = g_fol_loss.total;
  u8  done = 0u, open = c != NULL;
  for (u32 step = 0u; open && step < 256u; step++) {
    if (fol_is_tautology(c)) {
      done = 1u;
      break;
    }
    u32 by = FOL_NO_PARENT, conditional = FOL_NO_PARENT, budget = 256u, slot = 0u;
    if (cnf_fsub_find(s, c, asum, 1u, &conditional, NULL, &by)) {
      by   = by != FOL_NO_PARENT ? by : conditional;
      done = by != FOL_NO_PARENT && by != id && cnf_final_covered(s, by, &budget);
      break;
    }
    FolInference rule;
    FolClause   *d = cnf_early_simp(s, c, 1u, &done, &rule);
    if (d == NULL && !done) {
      d = cnf_vstep_ex(s, c, asum, &slot, 1u);
    }
    open = d != NULL;
    if (open) {
      fol_clause_free(c);
      c = d;
    }
  }
  fol_clause_free(c);
  return done && g_fol_loss.total == lost && !g_cnf_late;
}

// A clause out of the search is redundant in the final branch when what
// parked it (subsumed, rewritten or cut it on a condition) belongs to the
// final saturated set (cnf_final_covered), or when that set reduces it.  Only
// the second holds for one that split or was simplified on its own, which
// waits by itself (cnf_vgen_shelve).
static u8 cnf_parked_redundant(const CnfState *s, u32 id) {
  u32 budget = 256u;
  return (s->cstale[id] && s->cpark_by[id] != ~0u && s->cpark_by[id] != id &&
          cnf_final_covered(s, s->cpark_by[id], &budget)) ||
         cnf_final_reduces((CnfState *)s, id);
}

// The selections that take a negative literal, or else every maximal one.
static u8 cnf_select_complete(const CnfState *s) {
  switch (s->cnf_select) {
    case CNF_SELECT_POSITIVE:
    case CNF_SELECT_LARGEST:
    case CNF_SELECT_NEG_EQ_LARGEST_ANY:
    case CNF_SELECT_VAMP_1002:
    case CNF_SELECT_VAMP_1003:
    case CNF_SELECT_VAMP_1004:
    case CNF_SELECT_VAMP_1010:
    case CNF_SELECT_LOOKAHEAD_1011:
    case CNF_SELECT_VAMP_0: {
      return 0u;
    }
    default: {
      return 1u;
    }
  }
}

// The theorem takes a selected negative literal, or else every literal that
// is maximal when s != t is the multiset {s, s, t, t} and s = t is {s, t}.
// Whether clause id's eligible literals hold such a choice.
static u8 cnf_vlit_covers(const CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  u8 may[FOL_MAX_LITS];
  if (!s->celig_valid[id] || c->n_lits > FOL_MAX_LITS) {
    return 0u;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    may[i] = cnf_elig((CnfState *)s, id, i);
    if (may[i] && cnf_sel_sign(s, c->lits[i])) {
      return 1u;
    }
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    u8 max = !may[i];
    for (u32 j = 0u; j < c->n_lits && max; j++) {
      const FolLit *a = &c->lits[j], *b = &c->lits[i];
      if (fol_atom_is_eq(a->atom) && fol_atom_is_eq(b->atom)) {
        Term x[4], y[4];
        u32  nx = cnf_lit_mset(a, x), ny = cnf_lit_mset(b, y);
        max = j == i || !cnf_mset_gt(s, x, nx, y, ny);
      } else {
        max = cnf_vlit_cmp(s, a, b) != KBO_GT;
      }
    }
    if (max) {
      return 0u;
    }
  }
  return 1u;
}

// Whether split e only says that a ground atom or its complement holds, as two
// names of one var do.  Every model of the clauses satisfies it, so the guard
// model may choose neither: the minimizer drops a var no clause needs.
static u8 cnf_split_trivial(const CnfState *s, u32 e) {
  u32        n;
  const u32 *g = cnf_aset_list(s, s->split_pos[e], &n);
  return s->vav_on && n == 2u && s->vav_name[g[0]] == (s->vav_name[g[1]] ^ 1u);
}

// An empty passive set certifies the clauses given to the state
// satisfiable (Bachmair and Ganzinger's saturation theorem; with AVATAR,
// Voronkov CAV 2014 Theorem 2) only when every inference the calculus
// needs ran and every deletion was a redundancy: a KBO attached (total
// on ground terms), a selection that picks negative literals only (or
// none), no incomplete restriction (SOS, disabled binary resolution, LRS
// drop, or lost clause), and the literal ordering and the polarity the
// theorem is proved for.  Vampire's literal ordering (vq_lit) puts a
// negative literal below its complement, which changes no maximal literal,
// since only a tautology holds both, unless lcm=reverse turns the atoms
// round.  It also compares equations blind to their signs, so the final set
// must be saturated under the sign as well (cnf_vlit_covers).  Reversed
// polarity selects and factors as if every predicate but equality were its
// complement, and no other rule tells the two apart (under vgen).  Under
// AVATAR, the final guard model must additionally satisfy every recorded split
// (but the trivial ones) and refutation clause, with no unknown CDCL solve, no
// missing TRUE component, no active clause left parked, and every live active
// clause processed, except a clause made redundant by the final set
// (cnf_parked_redundant).
// docs/ATP/saturation.md and docs/ATP/avatar.md have the argument.
// The first condition that fails, NULL when none does.
static const char *cnf_saturation_gap(const CnfState *s) {
  if (s == NULL || s->status != ATP_QUEUE_EMPTY) {
    return "the search has not ended";
  }
  if (g_fol_loss.total != 0u) {
    return "a clause was lost";
  }
  // Deleted branch descendants have no redundancy witness in the final
  // model.  Under vav_queue none is needed: a premise that came back was
  // activated again since, so its conclusions were built again.
  if (s->vav_deleted && (!s->vav_queue || s->vav_mismatch)) {
    return "a branch's clauses were deleted";
  }
  if (s->cnf_rpo != NULL || s->cnf_wpo != NULL ||
      (s->cnf_lpo != NULL ? !s->cnf_lpo->total : s->cnf_kbo == NULL)) {
    return "the term ordering";
  }
  if (s->fgj_on != 0u) {
    return "ground joinability";
  }
  if (!cnf_select_complete(s)) {
    return "the literal selection";
  }
  if (s->vgen && s->vgen->gen && !s->sup_on && s->eq_seen) {
    return "equality without superposition";
  }
  if (s->sos_on || s->no_br || s->theory_age != 0u) {
    return "a restricted inference rule";
  }
  if (s->lrs_dropped != 0u) {
    return "the limited resource strategy dropped a clause";
  }
  if (s->vq_lit && s->lcm == 2u) {
    return "the literal ordering";
  }
  for (u32 i = 0u; s->vq_lit && s->eq_seen && i < s->n_active; i++) {
    u32 id = s->active[i];
    if (s->clauses[id] != NULL && !cnf_vlit_covers(s, id)) {
      return "the literal ordering";
    }
  }
  if (s->rev_pol && s->vgen == NULL) {
    return "reversed polarity";
  }
  if (s->sup_on && s->sfv_off && s->eq_seen) {
    return "no superposition from variables";
  }
  if (!s->avatar_on) {
    return s->n_parked == 0u ? NULL : "a parked clause";
  }
  if (s->n_sat_unknown != 0u) {
    return "a splitting model was not found";
  }
  for (u32 g = 0u; g < s->n_guards; g++) {
    if (s->model[g] != 0u && s->guard_comp[g] == ~0u) {
      return "a component is missing";
    }
  }
  for (u32 e = 0u; e < s->n_split; e++) {
    if (cnf_aset_all_true(s, s->split_neg[e]) &&
        !cnf_aset_any_true(s, s->split_pos[e]) && !cnf_split_trivial(s, e)) {
      return "the model leaves a split open";
    }
  }
  for (u32 r = 0u; r < s->n_refut; r++) {
    if (cnf_aset_all_true(s, s->refut_mask[r])) {
      return "the model holds a refuted branch";
    }
  }
  for (u32 i = 0u; i < s->n_parked; i++) {
    u32 id = s->parked[i];
    if (s->clauses[id] != NULL && cnf_aset_all_true(s, s->cassume[id]) &&
        !cnf_parked_redundant(s, id)) {
      return "a parked clause";
    }
  }
  for (u32 id = 0u; id < s->n; id++) {
    if (s->clauses[id] != NULL && cnf_aset_all_true(s, s->cassume[id]) &&
        s->cpicked[id] == 0u && !cnf_parked_redundant(s, id)) {
      return "a clause was never selected";
    }
  }
  return NULL;
}

fn u8 cnf_saturation_complete(const CnfState *s) {
  return cnf_saturation_gap(s) == NULL;
}

// === given-clause trace (THVM_FOL_TRACE_GIVEN) =======================
//
// THVM_FOL_TRACE_GIVEN=1 prints one stderr line per clause entering the
// active set, shaped like Vampire's --show_active (with --proof_extra) so
// the two streams align:
//   [TG] active: <n>. <lits> <- (<guards>) [<rule> <parents>] {id:..,step:..,nSel:..,w:..,a:..,pri:..,goal:..}
// <n> counts activations.  The eligible literals (the selected one, else
// every maximal one) print first and nSel counts them, as Vampire prints
// a clause after literal selection.  Labels print through the namer
// (cnf_set_trace_namer), s<label> without one; variables print X<id>.

static const char *cnf_rule_name(FolInference r);
static int g_cnf_trace_given = -1;
static int (*g_cnf_trace_namer)(u32 lab, char *buf, size_t cap) = NULL;

fn void cnf_set_trace_namer(int (*namer)(u32 lab, char *buf, size_t cap)) {
  g_cnf_trace_namer = namer;
}

static void cnf_trace_term(Term t, FILE *out) {
  static u32 ticks = 0u;
  if (g_cnf_late) {
    return;
  }
  if ((++ticks & 8191u) == 0u && cnf_wall_fired()) {
    g_cnf_late = 1u;
    fputs("...", out);
    return;
  }
  switch (term_tag(t)) {
    case TAG_FVR: {
      fprintf(out, "X%u", term_ext(t));
      return;
    }
    case TAG_CTR: {
      char nm[256];
      u32  lab = term_ext(t);
      if (g_cnf_trace_namer == NULL || !g_cnf_trace_namer(lab, nm, sizeof nm)) {
        snprintf(nm, sizeof nm, "s%u", lab);
      }
      fputs(nm, out);
      u32 n = term_ctr_n(t);
      if (n > 0u) {
        fputc(strchr(nm, '(') != NULL ? ',' : '(', out);   // "product(k" is a symbol
        for (u32 i = 0; i < n; i++) {
          if (i > 0u) {
            fputc(',', out);
          }
          cnf_trace_term(term_ctr_at(t, i), out);
        }
        fputc(')', out);
      }
      return;
    }
    default: {
      fputc('?', out);
      return;
    }
  }
}

static void cnf_trace_lit(FolLit l, FILE *out) {
  if (fol_atom_is_eq(l.atom)) {
    cnf_trace_term(term_ctr_at(l.atom, 0), out);
    fputs(l.sign ? " != " : " = ", out);
    cnf_trace_term(term_ctr_at(l.atom, 1), out);
    return;
  }
  if (l.sign) {
    fputc('~', out);
  }
  cnf_trace_term(l.atom, out);
}

static void cnf_trace_assumes(const CnfState *s, u32 id, FILE *out) {
  u32 ng;
  const u32 *g = cnf_aset_list(s, s->cassume[id], &ng);
  for (u32 i = 0; i < ng; i++) {
    fprintf(out, "%s%u%s", i > 0u ? "," : " <- (", g[i], i + 1u < ng ? "" : ")");
  }
}

// Stored clause id comes back into the queue with a new model.
static void cnf_trace_back(const CnfState *s, u32 id) {
  if (!cnf_vav_tracing()) {
    return;
  }
  const FolClause *c = s->clauses[id];
  fputs("[TG] back: ", stderr);
  for (u32 i = 0u; i < c->n_lits; i++) {
    fputs(i > 0u ? " | " : "", stderr);
    cnf_trace_lit(c->lits[i], stderr);
  }
  cnf_trace_assumes(s, id, stderr);
  fprintf(stderr, " {id:%u,step:%u}\n", id, s->step);
}

static void cnf_trace_given(CnfState *s, u32 id) {
  if (g_cnf_trace_given < 0) {
    const char *e = getenv("THVM_FOL_TRACE_GIVEN");
    g_cnf_trace_given = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1 : 0;
  }
  const FolClause *c = s->clauses[id];
  if (!g_cnf_trace_given || c == NULL) {
    return;
  }
  FILE *out = stderr;
  u32 nsel = 0u, printed = 0u;
  fprintf(out, "[TG] active: %u. ", s->n_active);
  if (c->n_lits == 0u) {
    fputs("$false", out);
  }
  const u8 *vord = cnf_vgen_order(s, id, &nsel);
  for (u32 i = 0; vord != NULL && i < c->n_lits; i++) {
    fputs(i > 0u ? " | " : "", out);
    cnf_trace_lit(c->lits[vord[i]], out);
  }
  for (u32 pass = 0; vord == NULL && pass < 2u; pass++) {
    for (u32 i = 0; i < c->n_lits; i++) {
      u8 elig = cnf_elig(s, id, i);
      if (elig != (pass == 0u)) {
        continue;
      }
      fputs(printed++ > 0u ? " | " : "", out);
      nsel += elig;
      cnf_trace_lit(c->lits[i], out);
    }
  }
  cnf_trace_assumes(s, id, out);
  const FolTrace *t = &s->trace[id];
  fprintf(out, " [%s", cnf_rule_name(t->rule));
  if (t->parent_a != FOL_NO_PARENT) {
    fprintf(out, " %u", t->parent_a);
  }
  if (t->parent_b != FOL_NO_PARENT) {
    fprintf(out, ",%u", t->parent_b);
  }
  const CnfGsRow *gs = cnf_gs_proof(s, id);
  for (u32 j = 0u; gs != NULL && j < gs->nparents; j++) {
    fprintf(out, ",%u", gs->parents[j]);
  }
  fprintf(out, "] {id:%u,step:%u,nSel:%u,w:%u,a:%u,pri:%u,goal:%u}\n", id, s->step, nsel,
          s->cweight[id], s->cage[id], s->cpri[id], cnf_goal(s, id));
}

// THVM_FOL_TRACE_NEW=1: one line per conclusion as it enters forward
// simplification, the counterpart of Vampire's --show_new.
static int g_cnf_trace_new = -1;
static void cnf_trace_new(const CnfState *s, const FolClause *c, FolInference rule,
                          u32 parent_a, u32 parent_b, u32 stored_id) {
  if (rule == FOL_INF_DEMOD && parent_a != FOL_NO_PARENT && g_cnf_use_hook != NULL) {
    g_cnf_use_hook(s, parent_a);
  }
  if (g_cnf_trace_new < 0) {
    const char *e = getenv("THVM_FOL_TRACE_NEW");
    g_cnf_trace_new = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1 : 0;
  }
  if (!g_cnf_trace_new || (s->vgen != NULL && s->vgen->quiet)) {
    return;
  }
  FILE *out = stderr;
  fputs("[TN] new: ", out);
  if (c->n_lits == 0u) {
    fputs("$false", out);
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    fputs(i > 0u ? " | " : "", out);
    cnf_trace_lit(c->lits[i], out);
  }
  fprintf(out, " [%s", cnf_rule_name(rule));
  if (parent_a != FOL_NO_PARENT) {
    fprintf(out, " %u", parent_a);
  }
  if (parent_b != FOL_NO_PARENT) {
    fprintf(out, ",%u", parent_b);
  }
  const CnfGsRow *gs = cnf_gs_proof(s, stored_id);
  for (u32 j = 0u; gs != NULL && j < gs->nparents; j++) {
    fprintf(out, ",%u", gs->parents[j]);
  }
  fprintf(out, "] {step:%u}\n", s->step);
}

// === proof printer ===================================================
//
// Recursively walk the trace DAG from a root clause.  Print each
// ancestor exactly once (track visited via a bitmap on the stack).
// The output format is text-only; one line per visited clause:
//   c<id>: <rule> [c<a>[, c<b>]]   <literals>
// Children before parents would be the topological reversal; we
// instead print parents first (post-order on the inverse DAG) so a
// reader sees the dependencies before the clause that uses them.

static const char *cnf_rule_name(FolInference r) {
  switch (r) {
    case FOL_INF_INPUT:     return "input";
    case FOL_INF_RESOLVE:   return "resolve";
    case FOL_INF_FACTOR:    return "factor";
    case FOL_INF_PARAMOD:   return "paramod";
    case FOL_INF_REFLEX:    return "reflex";
    case FOL_INF_EQ_FACTOR: return "eq-factor";
    case FOL_INF_DEMOD:     return "demod";
    case FOL_INF_FSD:       return "subsumption_demodulation";
    case FOL_INF_GS:        return "global_subsumption";
    case FOL_INF_IRW:       return "inner_rewriting";
    case FOL_INF_SPLIT:     return "split";
    case FOL_INF_EVAL:      return "evaluation";
    case FOL_INF_GVE:       return "gve";
    case FOL_INF_ARITH:     return "arithmetic";
    case FOL_INF_CC:        return "theory tautology sat conflict";
    case FOL_INF_THI:       return "theory_instantiation";
    case FOL_INF_POLYEVAL:  return "polynomial_evaluation";
    case FOL_INF_CANCEL:    return "cancellation";
    case FOL_INF_FDEF:      return "function definition";
    case FOL_INF_THEORY_FLATTENING: return "theory_flattening";
    case FOL_INF_NORM_INEQ: return "inequality_normalization";
    case FOL_INF_CONSTRAINED_RESOLUTION: return "constrained_resolution";
    case FOL_INF_CONSTRAINED_SUPERPOSITION: return "constrained_superposition";
    default:                return "?";
  }
}

static void cnf_print_atom(Term atom, FILE *out) {
  if (term_tag(atom) == TAG_FVR) {
    fprintf(out, "v%u", term_ext(atom));
    return;
  }
  if (term_tag(atom) == TAG_CTR) {
    u32 lab = term_ext(atom);
    u32 n   = term_ctr_n(atom);
    fprintf(out, "s%u", lab);
    if (n > 0u) {
      fprintf(out, "(");
      for (u32 i = 0; i < n; i++) {
        if (i > 0u) fprintf(out, ", ");
        cnf_print_atom(term_ctr_at(atom, i), out);
      }
      fprintf(out, ")");
    }
    return;
  }
  fprintf(out, "?");
}

static void cnf_print_clause_line(const CnfState *s, u32 id, FILE *out) {
  const FolClause *c = cnf_clause_at(s, id);
  if (c == NULL) {
    fprintf(out, "c%u: <freed>\n", id);
    return;
  }
  const FolTrace *t = &s->trace[id];
  fprintf(out, "c%u: %s", id, cnf_rule_name(t->rule));
  if (t->parent_a != FOL_NO_PARENT) {
    fprintf(out, " [c%u", t->parent_a);
    if (t->parent_b != FOL_NO_PARENT) fprintf(out, ", c%u", t->parent_b);
    const CnfGsRow *gs = cnf_gs_proof(s, id);
    for (u32 j = 0u; gs != NULL && j < gs->nparents; j++) {
      fprintf(out, ", c%u", gs->parents[j]);
    }
    fprintf(out, "]");
  }
  fprintf(out, "   ");
  if (c->n_lits == 0u) {
    fprintf(out, "FALSE");
  } else {
    for (u32 i = 0; i < c->n_lits; i++) {
      if (i > 0u) fprintf(out, " | ");
      if (c->lits[i].sign != 0u) fprintf(out, "~");
      cnf_print_atom(c->lits[i].atom, out);
    }
  }
  // AVATAR: show the assumption guards a conditional clause depends on.
  if (s->cassume != NULL && s->cassume[id] != 0u) {
    u32 ng;
    const u32 *g = cnf_aset_list(s, s->cassume[id], &ng);
    fprintf(out, "   <-");
    for (u32 i = 0; i < ng; i++) fprintf(out, " a%u", g[i]);
  }
  fprintf(out, "\n");
}

static void cnf_print_proof_rec(const CnfState *s, u32 id,
                                u8 *visited, u32 n, FILE *out) {
  if (id >= n || visited[id]) return;
  visited[id] = 1u;
  const FolTrace *t = &s->trace[id];
  if (t->parent_a != FOL_NO_PARENT) {
    cnf_print_proof_rec(s, t->parent_a, visited, n, out);
  }
  if (t->parent_b != FOL_NO_PARENT) {
    cnf_print_proof_rec(s, t->parent_b, visited, n, out);
  }
  const CnfGsRow *gs = cnf_gs_proof(s, id);
  for (u32 j = 0u; gs != NULL && j < gs->nparents; j++) {
    cnf_print_proof_rec(s, gs->parents[j], visited, n, out);
  }
  cnf_print_clause_line(s, id, out);
}

fn void cnf_print_proof(const CnfState *s, void *out_raw, u32 root_id) {
  if (s == NULL || out_raw == NULL) return;
  if (root_id >= s->n) return;
  FILE *out = (FILE *)out_raw;
  u8 *visited = (u8 *)calloc(s->n, 1);
  if (visited == NULL) return;
  cnf_print_proof_rec(s, root_id, visited, s->n, out);
  free(visited);
}
