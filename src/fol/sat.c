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
// variable, r -> l unless l > r or r is a variable; an unorientable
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
static void cnf_idx_disable(CnfState *s);
static void cnf_backward_subsume(CnfState *s, u32 new_id);
static u32 cnf_ueq_dirs_mode(const CnfState *s, Term atom, u8 mode);
static void cnf_idx_sub_insert(CnfState *s, u32 id);
static void cnf_retire(CnfState *s, u32 i);
static void cnf_empty_derived(CnfState *s, FolClause *c, FolInference rule,
                              u32 parent_a, u32 parent_b);
static u32 cnf_aset_union(CnfState *s, u32 x, u32 y);
static void cnf_trace_given(CnfState *s, u32 id);
static void cnf_trace_new(const CnfState *s, const FolClause *c, FolInference rule,
                          u32 parent_a, u32 parent_b);
// Vampire's generation order (src/fol/vgen.c, THVM_FOL_VGEN).
static void cnf_vgen_free(CnfState *s);
static u8   cnf_vgen_older(const CnfState *s, u32 a, u32 b);
static u8   cnf_vgen_consider_raw(CnfState *s);
static u8   cnf_vgen_subsumed(CnfState *s, const FolClause *c, u32 asum);
static void cnf_vgen_on_add(CnfState *s, u32 id);
static void cnf_vgen_on_retire(CnfState *s, u32 id);
static void cnf_vgen_activate(CnfState *s, u32 id);
static void cnf_vgen_entry(CnfState *s);
static const u8 *cnf_vgen_order(const CnfState *s, u32 id, u32 *nsel);
static u8  cnf_aset_subset(const CnfState *s, u32 x, u32 y);
static const u32 *cnf_aset_list(const CnfState *s, u32 id, u32 *n);
static void cnf_asets_free(CnfAsets *a);
// Heap-key penalty for clauses with no conjecture ancestry: goal
// descendants form a small cone and always pop first.
// THVM_FOL_GOAL_TIER=0 drops the penalty (flat weight order).
#define CNF_NONGOAL_PENALTY (1u << 20)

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
  s->cfrozen     = (FolLit **)calloc(s->cap, sizeof(FolLit *));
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
      s->celig_valid == NULL || s->cgoal == NULL || s->cfrozen == NULL ||
      s->cnvars == NULL || s->cassume == NULL || s->cguard == NULL ||
      s->parked == NULL || s->cstale == NULL || s->cpark_by == NULL ||
      s->cret_by == NULL || s->cindexed == NULL ||
      s->active == NULL || s->passive == NULL ||
      s->pheap == NULL || s->apq == NULL || s->ueq == NULL ||
      s->ueq_lhs == NULL || s->ueq_rhs == NULL || s->ueq_lhs_mask == NULL ||
      s->ueq_ori == NULL || s->trace == NULL ||
      s->deferred_free == NULL) {
    free(s->clauses); free(s->cage); free(s->cweight); free(s->cpri);
    free(s->cmask); free(s->cfunmask); free(s->clitcnt); free(s->cpicked);
    free(s->csel); free(s->cmaxlits); free(s->celig_valid); free(s->cgoal);
    free(s->csine); free(s->s2a_sym_slvl);
    free(s->cfrozen); free(s->cnvars); free(s->cassume); free(s->cguard);
    free(s->parked); free(s->cstale); free(s->cpark_by); free(s->cret_by); free(s->cindexed);
    free(s->active); free(s->passive); free(s->pheap); free(s->apq); free(s->ueq);
    free(s->ueq_lhs); free(s->ueq_rhs); free(s->ueq_lhs_mask); free(s->ueq_ori);
    free(s->trace); free(s->deferred_free); free(s);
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
  // Set of support (THVM_FOL_SOS=1): inferences need a conjecture-
  // descended parent.  OFF by default (unrestricted saturation).
  {
    const char *e = getenv("THVM_FOL_SOS");
    s->sos_on = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1u : 0u;
  }
  // Non-goal weight coefficient (THVM_FOL_NWC, e.g. "2.5"): stored
  // fixed-point x10; 0 keeps the legacy additive tier penalty.
  s->nwc10 = 0u;
  {
    const char *e = getenv("THVM_FOL_NWC");
    if (e != NULL && e[0] != '\0') {
      double v = atof(e);
      if (v > 0.0 && v < 400.0) s->nwc10 = (u32)(v * 10.0 + 0.5);
    }
  }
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
    s->drc = (e != NULL && e[0] == '1') ? 1u : 0u;
    e = getenv("THVM_FOL_DOE");
    s->doe = (e != NULL && e[0] == '1') ? 1u : 0u;
    e = getenv("THVM_FOL_BS");
    s->bs_off = (e != NULL && e[0] == '0') ? 1u : 0u;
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

fn void cnf_free(CnfState *s) {
  if (s == NULL) return;
  cnf_vgen_free(s);
  for (u32 i = 0; i < s->n; i++) {
    if (s->clauses[i] != NULL) fol_clause_free(s->clauses[i]);
    if (s->corpse != NULL && s->corpse[i] != NULL) fol_clause_free(s->corpse[i]);
    free(s->cfrozen[i]);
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
  free(s->clauses);
  free(s->cage);
  free(s->cweight);
  free(s->cpri);
  free(s->cmask);
  free(s->cfunmask);
  free(s->clitcnt);
  free(s->cpicked);
  free(s->csel);
  free(s->cmaxlits);
  free(s->celig_valid);
  free(s->cgoal);
  free(s->csine);
  free(s->s2a_sym_slvl);
  free(s->cfrozen);
  free(s->cnvars);
  free(s->cassume);
  free(s->cguard);
  free(s->split_pos);
  free(s->split_neg);
  free(s->split_orig);
  free(s->split_slot);
  free(s->refut_mask);
  free(s->refut_id);
  free(s->ar_units);
  free(s->guard_comp);
  free(s->guard_hash);
  free(s->comp_slot);
  free(s->model);
  cnf_asets_free(&s->asets);
  cdcl_free(s->sat);
  vsat_free(s->vsat);
  for (u32 g = 0; g < s->n_guards && s->vav_comp != NULL; g++) {
    fol_clause_free(s->vav_comp[g]);
  }
  free(s->vav_comp);
  free(s->vav_name);
  free(s->vav_lvl);
  free(s->vav_sel);
  free(s->parked);
  free(s->cstale);
  free(s->cpark_by);
  free(s->cret_by);
  free(s->cindexed);
  free(s->active);
  free(s->passive);
  free(s->pheap);
  free(s->apq);
  free(s->ueq);
  free(s->ueq_lhs);
  free(s->ueq_rhs);
  free(s->ueq_lhs_mask);
  free(s->ueq_ori);
  free(s->ueq_wc);
  free(s->deferred_free);
  free(s->trace);
  cnf_idx_teardown(&s->idx_res);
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

static u64 cnf_term_funmask_d(Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) return 0ull;
  u32 lab = term_ext(t);
  u64 m = 1ull << ((lab * 2654435761u) & 63u);
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    m |= cnf_term_funmask_d(term_ctr_at(t, i), depth + 1u);
  }
  return m;
}

static u64 cnf_clause_funmask(const FolClause *c) {
  u64 m = 0ull;
  for (u32 i = 0; i < c->n_lits; i++) {
    m |= cnf_term_funmask_d(c->lits[i].atom, 0u);
  }
  return m;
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
} CnfClauseSig;

// cnf_term_symcount_d and cnf_term_funmask_d in one walk.
static u32 cnf_term_sig_d(Term t, u32 depth, u64 *funmask) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return 1u;
  }
  u32 lab = term_ext(t);
  *funmask |= 1ull << ((lab * 2654435761u) & 63u);
  u32 w = 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    w += cnf_term_sig_d(term_ctr_at(t, i), depth + 1u, funmask);
  }
  return w;
}

static void cnf_clause_sig(const CnfState *s, const FolClause *c, CnfClauseSig *g) {
  u64 f = 0ull;
  u32 w = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    w += 1u + cnf_term_sig_d(c->lits[i].atom, 0u, &f);
  }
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

// Vampire's UnitInputType of a clause with cgoal bits g (Kernel/Inference.hpp:34-42):
// NEGATED_CONJECTURE 3 above ASSUMPTION 1 above AXIOM 0.
static inline u8 cnf_vq_input_type(u8 g) {
  return (g & 1u) ? 3u : (g & 2u) ? 1u : 0u;
}

static u8 cnf_pq_less(const CnfState *s, u32 a, u32 b) {
  if (s->cpri[a] != s->cpri[b]) return (s->cpri[a] < s->cpri[b]) ? 1u : 0u;
  if (s->vq_on) {
    // Vampire WeightQueue::lessThan: weight, age, input type (goal first), number.
    if (s->cage[a] != s->cage[b]) return (s->cage[a] < s->cage[b]) ? 1u : 0u;
    u8 ta = cnf_vq_input_type(s->cgoal[a]), tb = cnf_vq_input_type(s->cgoal[b]);
    if (ta != tb) return (ta > tb) ? 1u : 0u;
  }
  return cnf_vgen_older(s, a, b);   // tie: older first
}

static void cnf_pq_push(CnfState *s, u32 id) {
  if (s->n_pheap >= s->cap_pheap) {
    cnf_grow(&s->cap_pheap, (u8 **)&s->pheap, sizeof(u32));
    if (s->n_pheap >= s->cap_pheap) return;   // OOM: FIFO lane still holds id
  }
  u32 i = s->n_pheap++;
  s->pheap[i] = id;
  while (i > 0u) {
    u32 parent = (i - 1u) / 2u;
    if (!cnf_pq_less(s, s->pheap[i], s->pheap[parent])) break;
    u32 tmp = s->pheap[i]; s->pheap[i] = s->pheap[parent]; s->pheap[parent] = tmp;
    i = parent;
  }
}

static u32 cnf_pq_pop(CnfState *s) {
  if (s->n_pheap == 0u) return ~0u;
  u32 top = s->pheap[0];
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

static u8 cnf_apq_less(const CnfState *s, u32 a, u32 b) {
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
  if (s->cpri[a] != s->cpri[b]) {
    return (s->cpri[a] < s->cpri[b]) ? 1u : 0u;
  }
  if (s->vq_on && cnf_vq_input_type(s->cgoal[a]) != cnf_vq_input_type(s->cgoal[b])) {
    // Vampire AgeQueue::lessThan
    return (cnf_vq_input_type(s->cgoal[a]) > cnf_vq_input_type(s->cgoal[b])) ? 1u : 0u;
  }
  return cnf_vgen_older(s, a, b);
}

static void cnf_apq_push(CnfState *s, u32 id) {
  if (s->n_apq >= s->cap_apq) {
    cnf_grow(&s->cap_apq, (u8 **)&s->apq, sizeof(u32));
    if (s->n_apq >= s->cap_apq) return;
  }
  u32 i = s->n_apq++;
  s->apq[i] = id;
  while (i > 0u) {
    u32 parent = (i - 1u) / 2u;
    if (!cnf_apq_less(s, s->apq[i], s->apq[parent])) break;
    u32 tmp = s->apq[i]; s->apq[i] = s->apq[parent]; s->apq[parent] = tmp;
    i = parent;
  }
}

static u32 cnf_apq_pop(CnfState *s) {
  if (s->n_apq == 0u) return ~0u;
  u32 top = s->apq[0];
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
        sd = s->cgoal[i];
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

// Record one forward-demodulation step: `c` (owned from here on) is the
// clause before the rewrite by unit-equation clause `rule_id`.
static void cnf_fd_pend_push(CnfState *s, FolClause *c, u32 rule_id) {
  CnfFdRec *r = &s->fd_pend;
  u32 *nr = (u32 *)realloc(r->rule, (size_t)(r->n + 1u) * sizeof(u32));
  FolClause **nm = (FolClause **)realloc(r->mid, (size_t)(r->n + 1u) * sizeof(FolClause *));
  if (nr != NULL) r->rule = nr;
  if (nm != NULL) r->mid = nm;
  if (nr == NULL || nm == NULL) { fol_clause_free(c); return; }
  if (r->n == 0u) r->pre = c;
  else r->mid[r->n - 1u] = c;
  r->rule[r->n++] = rule_id;
}

// Hand the pending steps to stored clause `id` when `c` is the clause
// they normalized into.
static void cnf_fd_attach(CnfState *s, u32 id, const FolClause *c) {
  if (s->fd_pend_final == NULL || c != s->fd_pend_final) return;
  s->fd_pend_final = NULL;
  if (id >= s->fdrec_cap) {
    u32 nc = (s->fdrec_cap == 0u) ? 1024u : s->fdrec_cap;
    while (nc <= id) nc *= 2u;
    CnfFdRec **na = (CnfFdRec **)realloc(s->fdrec, (size_t)nc * sizeof(CnfFdRec *));
    if (na == NULL) { cnf_fd_free(&s->fd_pend); return; }
    for (u32 i = s->fdrec_cap; i < nc; i++) na[i] = NULL;
    s->fdrec = na;
    s->fdrec_cap = nc;
  }
  CnfFdRec *r = (CnfFdRec *)malloc(sizeof(CnfFdRec));
  if (r == NULL) { cnf_fd_free(&s->fd_pend); return; }
  *r = s->fd_pend;
  memset(&s->fd_pend, 0, sizeof s->fd_pend);
  s->fdrec[id] = r;
}

static void cnf_fd_clear_pending(CnfState *s) {
  s->fd_pend_final = NULL;
  cnf_fd_free(&s->fd_pend);
}

// Internal: append clause + record trace metadata.  Used by every
// inference path so the provenance DAG stays consistent.
// The pick-best key of a clause of weight w (cnf_clause_weight).  Non-goal
// deprioritization: multiplicative Vampire-style nwc when set (key = w *
// nwc), else the legacy additive tier penalty.  Under cnf_set_vq the key is
// Vampire's weightForClauseSelection (Kernel/Clause.cpp:615-627): the
// literal weights alone (w less one per literal) times the coefficient's
// numerator for a non-goal clause, its denominator for a goal descendant;
// nwc10/10 is that fraction.
static u32 cnf_pri_key(const CnfState *s, const FolClause *c, u32 w, u8 goal) {
  if (s->vq_on) {
    // Clause::computeWeightForClauseSelection: Vampire's nwc defaults to 10
    // (Shell/Options.cpp, NonGoalWeightOptionValue).
    u32 vw = w - c->n_lits;
    return vw * ((goal & 1u) ? 10u : (s->nwc10 != 0u) ? s->nwc10 : 100u);
  }
  return (goal || s->goal_tier == 0u) ? w
         : (s->nwc10 != 0u) ? (w * s->nwc10) / 10u
                            : w + CNF_NONGOAL_PENALTY;
}

// Vampire's simplifying inferences keep their main premise's age
// (Kernel/Inference.cpp:426-452; subsumption resolution's main premise
// is the clause that loses the literal, SATSubsumptionAndResolution.cpp
// :764-776).  A simplification names that premise here for the clause
// it adds next; cnf_add_clause_traced takes it, under Vampire mode.
static u32 g_cnf_age_of = FOL_NO_PARENT;

static i32 cnf_add_clause_traced(CnfState *s, FolClause *c,
                                 FolInference rule,
                                 u32 parent_a, u32 parent_b) {
  u32 age_of = g_cnf_age_of;
  g_cnf_age_of = FOL_NO_PARENT;
  if (s == NULL || c == NULL) return -1;
  // Assumption set: the parents' union.  Component clauses get their
  // {guard} singleton patched in by the splitter.
  u32 asum = cnf_aset_union(s,
      (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
      (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  if (asum == ~0u) {
    g_fol_lost++;
    return -1;
  }
  if (s->n_passive >= s->cap_passive) {
    cnf_grow(&s->cap_passive, (u8 **)&s->passive, sizeof(u32));
    if (s->n_passive >= s->cap_passive) {
      g_fol_lost++;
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
    void *nf = realloc(s->cfrozen, (size_t)nc * sizeof(FolLit *));
    if (nf != NULL) s->cfrozen = (FolLit **)nf;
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
        nf == NULL || nn == NULL || nu == NULL || nb == NULL || nl == NULL ||
        npb == NULL || nrb == NULL || nxi == NULL || (s->corpse != NULL && nd == NULL)) {
      g_fol_lost++;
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
      g_fol_lost++;
      return -1;
    }
  }
  u32 id = s->n;
  s->clauses[id] = c;
  if (s->vgen != NULL) cnf_vgen_on_add(s, id);
  // Goal-relatedness inherits from either parent.  cweight stays the
  // TRUE symbol count (the subsumption prefilter depends on it); the
  // heap key cpri adds a large penalty to clauses with no conjecture
  // ancestry, so the (small) goal cone always pops first while the
  // FIFO age lane keeps axiom-side saturation fair.
  // cgoal bits: 1 descends from a negated conjecture, 2 from a hypothesis
  // that the reader marks apart (THVM_FOL_HYP_GOAL=0); nonzero is
  // conjecture-related.
  u8 goal = s->goal_next;
  if (parent_a != FOL_NO_PARENT) goal |= s->cgoal[parent_a];
  if (parent_b != FOL_NO_PARENT) goal |= s->cgoal[parent_b];
  u32 age = (rule == FOL_INF_INPUT) ? s->age_next : 0u;
  if (rule == FOL_INF_SPLIT && parent_a != FOL_NO_PARENT) {
    age = s->cage[parent_a];
  } else if (s->vq_on && age_of != FOL_NO_PARENT) {
    age = s->cage[age_of];
  } else if (s->vq_on && rule == FOL_INF_DEMOD && parent_b != FOL_NO_PARENT) {
    // Vampire: a simplifying inference keeps its main premise's age
    // (Kernel/Inference.cpp:434-442); a demodulation's is the rewritten clause.
    age = s->cage[parent_b];
  } else if (s->vgen != NULL && rule != FOL_INF_INPUT &&
             ((parent_b != FOL_NO_PARENT) ? s->clauses[parent_b] == NULL
                                          : (parent_a != FOL_NO_PARENT && s->clauses[parent_a] == NULL))) {
    // Every other simplifying inference keeps its main premise's age too
    // (Kernel/Inference.cpp:425-441): the premise it replaced, retired.
    age = s->cage[(parent_b != FOL_NO_PARENT) ? parent_b : parent_a];
  } else if (rule != FOL_INF_INPUT) {
    u32 a_age = (parent_a != FOL_NO_PARENT) ? s->cage[parent_a] : 0u;
    u32 b_age = (parent_b != FOL_NO_PARENT) ? s->cage[parent_b] : 0u;
    age = (a_age > b_age ? a_age : b_age) + 1u;
  }
  s->cage[id]    = age;
  s->cassume[id] = asum;
  s->cguard[id]  = 0u;
  u32 w = cnf_clause_weight(c);
  s->cgoal[id]   = goal;
  s->csine[id]   = cnf_clause_sine_level(s, c);   // s2a: 0 when off
  s->cweight[id] = w;
  s->cpri[id]    = cnf_pri_key(s, c, w, goal);
  s->cmask[id]    = cnf_mask_for(s, c);
  s->cfunmask[id] = cnf_clause_funmask(c);
  s->clitcnt[id]  = cnf_clause_litcnt(c);
  s->cpicked[id]  = 0u;
  s->cstale[id]   = 0u;
  s->cpark_by[id] = ~0u;
  s->cret_by[2u * id] = ~0u;
  s->cret_by[2u * id + 1u] = ~0u;
  s->cindexed[id] = 0u;
  s->celig_valid[id] = 0u;
  // Freeze eagerly in Otter mode; in Discount mode passive clauses are never
  // backward-subsumed until activated, so defer allocation until demand.
  if (s->discount) {
    s->cfrozen[id] = NULL;
  } else {
    s->cfrozen[id] = (FolLit *)malloc(sizeof(FolLit) * (size_t)(c->n_lits ? c->n_lits : 1u));
    if (s->cfrozen[id] != NULL) fol_freeze_lits(c, s->cfrozen[id]);
  }
  s->cnvars[id]  = fol_clause_nvars(c);
  // Past FOL_RENAME_OFFSET variables a rename-apart lands on the other
  // premise's ids or past REWRITE_MAX_VAR, where unification fails.
  if (s->cnvars[id] > FOL_RENAME_OFFSET) g_fol_lost++;
  s->trace[id].rule     = rule;
  s->trace[id].parent_a = parent_a;
  s->trace[id].parent_b = parent_b;
  if (s->retain_dead) cnf_fd_attach(s, id, c);
  s->n++;
  if (s->idx_on) {
    s->cact[id] = 0u;
    s->cpeq[id] = s->cfbl[id] = 0u;
    s->cstamp[id] = 0u;
    s->cflag[id] = 0u;
    if (!s->discount) cnf_idx_sub_insert(s, id);
  }
  s->passive[s->n_passive++] = id;   // age (FIFO) lane
  cnf_pq_push(s, id);                // pick-best lane
  if (s->age_depth || s->s2a_coeff > 0u) {
    cnf_apq_push(s, id);
  }
  return (i32)id;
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
static inline FolLit *cnf_ensure_frozen(CnfState *s, u32 id) {
  if (s->cfrozen[id] != NULL) {
    return s->cfrozen[id];
  }
  const FolClause *c = s->clauses[id];
  if (c == NULL) {
    return NULL;
  }
  s->cfrozen[id] = (FolLit *)malloc(sizeof(FolLit) * (size_t)(c->n_lits ? c->n_lits : 1u));
  if (s->cfrozen[id] != NULL) {
    fol_freeze_lits(c, s->cfrozen[id]);
  }
  return s->cfrozen[id];
}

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
    for (u32 i = 0u; i < c->n_lits; i++) {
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
    if (c->n_lits == 0u || term_tag(c->lits[anchor].atom) != TAG_CTR) {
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
    }
    // Backward-subsumption index, target side: every distinct coarse
    // (label, sign) key plus every distinct fine (label, sign, arg0)
    // key -- a CTR-arg0 pattern retrieves fine, a VAR-arg0 pattern
    // falls back to coarse.
    for (u32 i = 0; i < c->n_lits && s->idx_on; i++) {
      if (term_tag(c->lits[i].atom) != TAG_CTR) continue;
      u64 k  = cnf_idx_key(c->lits[i].atom, c->lits[i].sign);
      u64 kf = cnf_idx_fine_key(c->lits[i].atom, c->lits[i].sign,
                                cnf_idx_arg0(c->lits[i].atom));
      u8 dup = 0u, dupf = 0u;
      for (u32 j = 0; j < i && !(dup && dupf); j++) {
        if (term_tag(c->lits[j].atom) != TAG_CTR) continue;
        if (cnf_idx_key(c->lits[j].atom, c->lits[j].sign) == k) dup = 1u;
        if (cnf_idx_fine_key(c->lits[j].atom, c->lits[j].sign,
                             cnf_idx_arg0(c->lits[j].atom)) == kf) dupf = 1u;
      }
      if (!dup && !cnf_idx_push(&s->idx_bsub, k, (u64)id)) cnf_idx_disable(s);
      if (s->idx_on && !dupf &&
          !cnf_idx_push(&s->idx_bsub_f, kf, (u64)id)) cnf_idx_disable(s);
      // Backward-demodulation index: every CTR term label in literal arguments.
      u32 ar = term_ctr_n(c->lits[i].atom);
      for (u32 a = 0u; a < ar && s->idx_on; a++) {
        cnf_idx_bdem_insert_term(s, term_ctr_at(c->lits[i].atom, a), 0u, id);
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
// anc=known, amm=on; the spec's key=value pairs override them.
fn void cnf_set_vavatar(CnfState *s, const char *spec) {
  if (s == NULL) {
    return;
  }
  s->vav_on = (spec != NULL && spec[0] != '\0' && strcmp(spec, "0") != 0) ? 1u : 0u;
  s->vav_aac = 1u;
  s->vav_anc = 1u;
  s->vav_amm = 1u;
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

fn u32 fol_components(const FolClause *c, u8 *comp_of) {
  if (c == NULL || c->n_lits == 0u) return 0u;
  u32 n = c->n_lits;   // <= FOL_MAX_LITS by construction
  u64 vm[FOL_MAX_LITS];
  u8 over = 0u;
  for (u32 i = 0; i < n; i++) {
    vm[i] = 0ull;
    fol_term_varmask(c->lits[i].atom, &vm[i], &over);
  }
  if (over) {
    if (comp_of != NULL) memset(comp_of, 0, n);
    return 1u;
  }
  // Pairwise label merging to a fixpoint: literals sharing a variable
  // end up with one label.  O(n^3) worst case at n <= 64 -- fine.
  u8 lab[FOL_MAX_LITS];
  for (u32 i = 0; i < n; i++) lab[i] = (u8)i;
  for (u8 changed = 1u; changed; ) {
    changed = 0u;
    for (u32 i = 0; i < n; i++) {
      for (u32 j = i + 1u; j < n; j++) {
        if ((vm[i] & vm[j]) == 0ull || lab[i] == lab[j]) continue;
        u8 from = lab[j], to = lab[i];
        for (u32 k = 0; k < n; k++)
          if (lab[k] == from) lab[k] = to;
        changed = 1u;
      }
    }
  }
  u8 dense[FOL_MAX_LITS];
  memset(dense, 0xFF, sizeof dense);
  u32 m = 0u;
  for (u32 i = 0; i < n; i++) {
    if (dense[lab[i]] == 0xFF) dense[lab[i]] = (u8)m++;
    if (comp_of != NULL) comp_of[i] = dense[lab[i]];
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
static u8 cnf_aset_active(CnfState *s, u32 x) {
  if (x == 0u) {
    return 1u;
  }
  CnfAsets *a = &s->asets;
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
// equal components (fol_clause_eq) meet in one probe sequence.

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

static u8 cnf_comp_eq(const FolClause *a, const FolClause *b) {
  if (a == NULL || b == NULL) return (a == b) ? 1u : 0u;
  if (a->n_lits != b->n_lits) return 0u;
  if (a->n_lits == 0u) return 1u;
  u8 used[FOL_MAX_LITS] = {0};
  for (u32 i = 0u; i < a->n_lits; i++) {
    u8 found = 0u;
    for (u32 j = 0u; j < b->n_lits; j++) {
      if (used[j] || a->lits[i].sign != b->lits[j].sign) continue;
      if (!cnf_atom_eq_sym(a->lits[i].atom, b->lits[j].atom)) continue;
      used[j] = 1u;
      found = 1u;
      break;
    }
    if (!found) return 0u;
  }
  return 1u;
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

// The guard whose component clause matches `comp` (post-canon content
// equality; fol_clause_eq is literal-order-insensitive), ~0u when none.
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
    if (p0 == NULL || p1 == NULL) {
      return 0u;
    }
    s->vav_lvl_cap = nc;
  }
  s->vav_lvl[2u * v - 2u] = ~0u;
  s->vav_lvl[2u * v - 1u] = ~0u;
  s->vav_sel[2u * v - 2u] = 0u;
  s->vav_sel[2u * v - 1u] = 0u;
  s->vav_nvars = v;
  vsat_ensure_vars(s->vsat, v);
  return s->vsat->oom ? 0u : v;
}

// THVM_FOL_TRACE_GIVEN also logs Vampire's AVATAR events in its
// --show_splitting words: "[TG] <event>: <SAT literals>".
static void cnf_vav_trace(const CnfState *s, const char *event, u32 set, const u32 *gp, u32 np) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("THVM_FOL_TRACE_GIVEN");
    on = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1 : 0;
  }
  if (!on) {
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
  s->cstale[id]   = 1u;
  s->cpark_by[id] = by;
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

// Adopt a model (m[g] the solver's value of guard g; NULL: every guard
// TRUE, the keep-all fallback).  On change, every parked clause whose
// guards are now all-TRUE (and whose simplifying rule, if any, left the
// model) re-enters both pick lanes (matching add-time queueing); still-
// blocked ids stay parked.
static void cnf_model_adopt(CnfState *s, const signed char *m) {
  u8 changed = 0u;
  for (u32 g = 0; g < s->n_guards; g++) {
    u8 v = (m == NULL || m[g] != 0) ? 1u : 0u;
    if (s->model[g] != v) {
      s->model[g] = v;
      changed = 1u;
    }
  }
  if (!changed) return;
  s->model_epoch++;
  s->n_models++;
  u32 keep = 0u;
  for (u32 i = 0; i < s->n_parked; i++) {
    u32 id = s->parked[i];
    if (s->clauses[id] == NULL) {
      s->cstale[id]   = 0u;
      s->cpark_by[id] = ~0u;
      continue;
    }
    if (m != NULL && s->cpark_by[id] != ~0u) {
      if (cnf_aset_active(s, s->cassume[s->cpark_by[id]])) {
        s->parked[keep++] = id;
        continue;
      }
      s->cpark_by[id] = ~0u;
    }
    if (!cnf_is_active(s, id)) { s->parked[keep++] = id; continue; }
    u32 heap0 = s->n_pheap;
    cnf_pq_push(s, id);
    if (s->age_depth || s->s2a_coeff > 0u) {
      cnf_apq_push(s, id);
    }
    u8 queued = (s->n_pheap > heap0) ? 1u : 0u;
    if (s->n_passive >= s->cap_passive)
      cnf_grow(&s->cap_passive, (u8 **)&s->passive, sizeof(u32));
    if (s->n_passive < s->cap_passive) {
      s->passive[s->n_passive++] = id;   // age (FIFO) lane
      queued = 1u;
    }
    if (!queued) { s->parked[keep++] = id; continue; }
    s->cpicked[id]  = 0u;
    s->cstale[id]   = 0u;
    s->cpark_by[id] = ~0u;
  }
  s->n_parked = keep;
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

static u8 cnf_refut_reserve(CnfState *s) {
  if (s->n_refut < s->cap_refut) return 1u;
  u32 nc = (s->cap_refut == 0u) ? 8u : s->cap_refut * 2u;
  void *p = realloc(s->refut_mask, (size_t)nc * sizeof(u32));
  if (p != NULL) s->refut_mask = (u32 *)p;
  void *q = realloc(s->refut_id,   (size_t)nc * sizeof(u32));
  if (q != NULL) s->refut_id   = (u32 *)q;
  if (p == NULL || q == NULL) return 0u;
  s->cap_refut = nc;
  return 1u;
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
  if (s->avatar_on == 2u && rule != FOL_INF_INPUT && !goal_force && !single) {
    u8 goal = 0u;
    if (parent_a != FOL_NO_PARENT && s->cgoal[parent_a]) goal = 1u;
    if (parent_b != FOL_NO_PARENT && s->cgoal[parent_b]) goal = 1u;
    if (!goal) return -2;
  }
  u8 comp_of[FOL_MAX_LITS];
  u32 m = fol_components(c, comp_of);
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
    for (u32 i = 0; i < c->n_lits; i++)
      if (comp_of[i] == k) comp[k]->lits[cn++] = c->lits[i];
    fol_clause_canon_vars(comp[k]);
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
        fol_clause_free(c);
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
  if (s->vav_on) {
    // Vampire names the components last literal first: getComponents
    // pushes the roots in ascending order and its iterator pops the top
    // (Splitter.cpp:895-955, Lib/Stack.hpp).  A fresh ground unit takes
    // its atom's var, new unless the opposite unit is named
    // (addGroundComponent, Splitter.cpp:1189-1229).
    for (u32 kk = 0; kk < m; kk++) {
      u32 k = m - 1u - kk;
      if (!fresh[k]) {
        continue;
      }
      if (gunit[k] && opp_guard[k] != ~0u && s->vav_name[opp_guard[k]] != ~0u &&
          s->vav_lvl[s->vav_name[opp_guard[k]] ^ 1u] == ~0u) {
        cnf_vav_bind(s, comp_guard[k], s->vav_name[opp_guard[k]] ^ 1u);
        continue;
      }
      u32 v = cnf_vav_new_var(s);
      if (v == 0u) {
        goto fail;
      }
      u32 lvl = 2u * (v - 1u) + ((gunit[k] && comp[k]->lits[0].sign) ? 1u : 0u);
      if (compl_guard[k] != ~0u) {
        cnf_vav_bind(s, compl_guard[k], lvl ^ 1u);
      }
      cnf_vav_bind(s, comp_guard[k], lvl);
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
                                : cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
  if (orig < 0) goto fail;
  s->cpicked[(u32)orig] = 1u;
  s->cgoal[(u32)orig] |= goal_force;   // components inherit below
  i32 compl_id[FOL_MAX_LITS];
  for (u32 kk = 0; kk < m; kk++) {
    // Vampire mode stores in Vampire's order, the complement first
    // (Splitter.cpp:1219-1226), so equal keys tie as Vampire's numbers do.
    u32 k = s->vav_on ? m - 1u - kk : kk;
    compl_id[k] = -1;
    if (!fresh[k]) {
      fol_clause_free(comp[k]);   // the guard's component clause stands
      continue;
    }
    if (compl_c[k] != NULL) {
      u32 hq = cnf_comp_hash(compl_c[k]);
      compl_id[k] = cnf_add_clause_traced(s, compl_c[k], FOL_INF_SPLIT,
                                          (u32)orig, FOL_NO_PARENT);
      if (compl_id[k] < 0) {
        g_fol_lost++;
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
      g_fol_lost++;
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
    u8 subsumed = 0u;
    for (u32 r = 0; r < s->n_refut; r++) {
      if (cnf_aset_subset(s, s->refut_mask[r], pair_asum)) {
        subsumed = 1u;
        break;
      }
    }
    if (subsumed) continue;
    u32 w = 0u;
    for (u32 r = 0; r < s->n_refut; r++) {
      if (cnf_aset_subset(s, pair_asum, s->refut_mask[r])) continue;
      s->refut_mask[w] = s->refut_mask[r];
      s->refut_id[w]   = s->refut_id[r];
      w++;
    }
    s->n_refut = w;
    if (!cnf_refut_reserve(s)) continue;
    FolClause *emp = fol_clause_new(0u);
    if (emp == NULL) continue;
    i32 eid = cnf_add_clause_traced(s, emp, FOL_INF_RESOLVE,
                                    (u32)comp_id[k], id_opp);
    if (eid < 0) continue;
    s->cpicked[(u32)eid] = 1u;
    s->refut_mask[s->n_refut] = pair_asum;
    s->refut_id[s->n_refut]   = (u32)eid;
    s->n_refut++;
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
  if (!s->model[g] || old >= s->n || s->clauses[old] != NULL || s->vav_comp[g] == NULL) {
    return;
  }
  u32 gs = cnf_aset_intern(s, &g, 1u);
  FolClause *cc = cnf_vav_copy(s->vav_comp[g]);
  if (gs == ~0u || cc == NULL) {
    fol_clause_free(cc);
    return;
  }
  i32 id = cnf_add_clause_traced(s, cc, FOL_INF_SPLIT, s->trace[old].parent_a, FOL_NO_PARENT);
  if (id < 0) {
    fol_clause_free(cc);
    return;
  }
  s->cassume[(u32)id] = gs;
  s->cguard[(u32)id]  = g + 1u;
  s->guard_comp[g]    = (u32)id;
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
  if (!s->vav_on || !s->avatar_on || s->vav_anc == 0u || c == NULL || c->n_lits == 0u) {
    return -2;
  }
  if (existing_id >= 0 && s->cguard[(u32)existing_id] != 0u) {
    return -2;   // a component (Splitter.cpp:986-988)
  }
  if (fol_components(c, NULL) > 1u) {
    return -2;
  }
  u32 asum = (existing_id >= 0)
      ? s->cassume[(u32)existing_id]
      : cnf_aset_union(s,
          (parent_a != FOL_NO_PARENT) ? s->cassume[parent_a] : 0u,
          (parent_b != FOL_NO_PARENT) ? s->cassume[parent_b] : 0u);
  FolClause *key = cnf_vav_copy(c);
  if (asum == ~0u || key == NULL) {
    fol_clause_free(key);
    return -2;
  }
  fol_clause_canon_vars(key);
  u32 g = cnf_guard_find(s, key, cnf_comp_hash(key));
  fol_clause_free(key);
  if (g == ~0u) {
    if (s->vav_anc == 3u || (s->vav_anc == 2u && asum != 0u)) {
      i32 r = cnf_try_split(s, c, rule, parent_a, parent_b, goal_force, existing_id, 1u);
      return (r >= 0) ? r : -2;
    }
    return -2;
  }
  u32 gs = cnf_aset_intern(s, &g, 1u);
  if (gs == ~0u || !cnf_split_reserve(s)) {
    return -2;
  }
  cnf_vav_readd(s, g);
  u32 e = cnf_aset_subset(s, gs, asum) ? s->n_split : cnf_split_slot(s, gs, asum, ~0u);
  if (e != ~0u) {
    // Self-dependent, or the same SAT clause again: only redundant.
    i32 rec = (existing_id >= 0) ? existing_id
            : (e < s->n_split) ? (i32)s->split_orig[e] : (i32)s->guard_comp[g];
    if (existing_id < 0) {
      fol_clause_free(c);
    }
    return rec;
  }
  i32 id = (existing_id >= 0) ? existing_id
                              : cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
  if (id < 0) {
    return -2;
  }
  s->cpicked[(u32)id] = 1u;   // provenance-only, like a split original
  s->cgoal[(u32)id]  |= goal_force;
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

// Vampire AVATAR mode: Splitter::onAllProcessed (Saturation/
// Splitter.cpp:665-703) once a given clause's conclusions are stored.
// Solve, read vars 1..n through the minimizer and update the selection
// (SplittingBranchSelector::updateSelection, Splitter.cpp:385-444): a
// true var selects its positive level and drops the negative one, a
// false var the reverse, a don't care drops both.  The selection is the
// guards' model.  Vampire's theory is the engine's, so the engine's
// CDCL instance confirms an unsatisfiable one and decides the close.
static void cnf_vav_recompute(CnfState *s) {
  s->vav_dirty = 0u;
  if (s->vsat == NULL || s->sat == NULL) {
    return;
  }
  int r = vsat_solve(s->vsat);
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
  u32 *add = (u32 *)malloc(((size_t)s->n_guards + 1u) * 2u * sizeof(u32));
  u32 nadd = 0u, nrem = 0u;
  for (u32 v = 1; v <= s->vav_nvars; v++) {
    int a = vsat_value(s->vsat, v);
    u32 lv[2] = { 2u * (v - 1u), 2u * (v - 1u) + 1u };
    for (u32 k = 0; k < 2u; k++) {
      u8 now = ((k == 0u ? a == 1 : a == 0) && s->vav_lvl[lv[k]] != ~0u) ? 1u : 0u;
      if (now != s->vav_sel[lv[k]] && add != NULL) {
        if (now) {
          add[nadd++] = s->vav_lvl[lv[k]];
        } else {
          add[s->n_guards + 1u + nrem++] = s->vav_lvl[lv[k]];
        }
      }
      s->vav_sel[lv[k]] = now;
    }
  }
  if (add != NULL) {
    cnf_vav_trace(s, "recomputeModel: +", 0u, add, nadd);
    cnf_vav_trace(s, "recomputeModel: -", 0u, add + s->n_guards + 1u, nrem);
    free(add);
  }
  signed char *m = (signed char *)malloc((size_t)s->n_guards + 1u);
  if (m != NULL) {
    for (u32 g = 0; g < s->n_guards; g++) {
      u32 l = s->vav_name[g];
      m[g] = (signed char)((l != ~0u) ? s->vav_sel[l] : s->model[g]);
    }
  }
  cnf_model_adopt(s, m);
  free(m);
}

// Shared store: the AVATAR split attempt, else the plain traced add.
// goal_force marks the clause (and its components) conjecture-related.
static i32 cnf_store_new(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b, u8 goal_force) {
  if (s == NULL || c == NULL) return -1;
  if (!s->sac) {
    i32 sp = cnf_try_split(s, c, rule, parent_a, parent_b, goal_force, -1, 0u);
    if (sp >= 0) return sp;
    if (sp == -2) {
      sp = cnf_vav_nonsplit(s, c, rule, parent_a, parent_b, goal_force, -1);
      if (sp >= 0) {
        return sp;
      }
    }
  }
  // The goal mark must be in place before the clause enters the heaps:
  // lowering a stored key in place breaks the heap order, and a re-pushed
  // twin cannot rise past its stale self.
  s->goal_next = goal_force;
  i32 id = cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
  s->goal_next = 0u;
  return id;
}

// Public entry point: user-added clauses get the INPUT marker.
fn i32 cnf_add_clause(CnfState *s, FolClause *c) {
  if (s == NULL || c == NULL) return -1;
  fol_clause_canon_vars(c);
  return cnf_store_new(s, c, FOL_INF_INPUT,
                       FOL_NO_PARENT, FOL_NO_PARENT, 0u);
}

fn i32 cnf_add_clause_goal(CnfState *s, FolClause *c, u8 goal_related) {
  if (s == NULL || c == NULL) return -1;
  fol_clause_canon_vars(c);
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
// g_cnf_kbo_calls ticks once per thvm_kbo() dispatch here -- the ONLY
// call site in this file.  cnf_reclaim snapshots it alongside
// HEAP_NEXT/gc_count() so a candidate-generation window that never
// once compared through KBO can skip the memo-wide epoch bump on
// rollback (see cnf_reclaim below).
static u64 g_cnf_kbo_calls = 0;
static inline u64 cnf_kbo_call_count(void) { return g_cnf_kbo_calls; }
static KboCmp cnf_compare(const CnfState *s, Term lhs, Term rhs) {
  if (s == NULL) return KBO_UN;
  if (s->cnf_wpo != NULL) return (KboCmp)thvm_wpo(lhs, rhs, s->cnf_wpo);
  if (s->cnf_rpo != NULL) return (KboCmp)thvm_rpo(lhs, rhs, s->cnf_rpo);
  if (s->cnf_lpo != NULL) { g_cnf_kbo_calls++; return (KboCmp)thvm_lpo(lhs, rhs, s->cnf_lpo); }
  if (s->cnf_kbo != NULL) { g_cnf_kbo_calls++; return thvm_kbo(lhs, rhs, s->cnf_kbo); }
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

fn void cnf_set_kbo(CnfState *s, const KboConfig *kbo) { if (s) { s->cnf_kbo = kbo; cnf_elig_invalidate(s); } }
fn void cnf_set_lpo(CnfState *s, const LpoConfig *lpo) { if (s) { s->cnf_lpo = lpo; cnf_elig_invalidate(s); } }
fn void cnf_set_rpo(CnfState *s, const RpoConfig *rpo) { if (s) { s->cnf_rpo = rpo; cnf_elig_invalidate(s); } }
fn void cnf_set_wpo(CnfState *s, const WpoConfig *wpo) { if (s) { s->cnf_wpo = wpo; cnf_elig_invalidate(s); } }
fn void cnf_set_select(CnfState *s, CnfSelection sel) { if (s) { s->cnf_select = sel; cnf_elig_invalidate(s); } }
fn void cnf_set_sup(CnfState *s, u8 on) { if (s) { s->sup_on = on; cnf_elig_invalidate(s); } }
fn void cnf_set_discount(CnfState *s, u8 on) { if (s) { s->discount = on; } }
fn void cnf_set_fsr(CnfState *s, u8 on) {
  if (s != NULL) {
    s->fsr = on;
  }
}
fn void cnf_set_bsr(CnfState *s, u8 on) {
  if (s != NULL) {
    s->bsr = on ? 1u : 0u;
  }
}
fn void cnf_set_urr(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->urr_mode = (mode <= 2u) ? mode : 0u;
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
      for (u32 i = 0; i < s->n; i++) {
        if (s->clauses[i] != NULL && !s->cpicked[i]) {
          cnf_apq_push(s, i);
        }
      }
    }
    s->age_depth = want;
  }
}
fn void cnf_set_nwc10(CnfState *s, u32 nwc10) {
  if (s != NULL) {
    s->nwc10 = nwc10;
  }
}
fn void cnf_set_fd(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->fd_mode = (mode <= 2u) ? mode : 0u;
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
fn void cnf_set_awr(CnfState *s, u32 age, u32 wt) { if (s) { s->awr_age = age; s->awr_wt = wt; } }
fn void cnf_set_vq(CnfState *s, u8 on) {
  if (s) {
    s->vq_on = on ? 1u : 0u;
    s->vq_lit = (on == 1u) ? 1u : 0u;
    s->vq_balance = 0;
    if (on) cnf_set_age_depth(s, 1u);   // the age queue is the derivation-depth heap
    cnf_elig_invalidate(s);
  }
}
fn void cnf_set_lcm(CnfState *s, u8 mode) {
  if (s != NULL) {
    s->lcm = (mode <= 2u) ? mode : 0u;
    cnf_elig_invalidate(s);
  }
}
fn void cnf_set_lrs(CnfState *s, u8 on) { if (s) { s->lrs_on = on; s->lrs_wcap = ~0u; } }

// Limited-resource watermark: keep roughly the `remaining_picks`
// lightest passive clauses reachable; anything heavier is discarded
// lazily at pop (cnf_pop_passive).  One O(passive) histogram walk over
// the pick-best heap array; goal-cone clauses (cgoal) are exempt at
// the discard site, so the conjecture cone never starves.  remaining_
// picks == ~0u (or every live clause fitting) clears the cap.
fn void cnf_lrs_tick(CnfState *s, u32 remaining_picks) {
  if (s == NULL || !s->lrs_on) return;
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
    if (cum >= remaining_picks) { s->lrs_wcap = w; return; }
  }
  s->lrs_wcap = ~0u;
}

// Discard gate for the pop lanes: a passive clause past the LRS
// watermark is consumed unpicked (cpicked marks it spent; the slot
// stays for subsumption duty).  Goal-cone clauses are exempt.
static u8 cnf_lrs_discard(CnfState *s, u32 id) {
  if (!s->lrs_on || s->lrs_wcap == ~0u) return 0u;
  if (s->cgoal[id] || s->cweight[id] <= s->lrs_wcap) return 0u;
  s->cpicked[id] = 1u;
  s->lrs_dropped++;
  return 1u;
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
static void cnf_reclaim(u64 mark, u64 gc_snap, u64 kbo_snap) {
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
    if (*nv < 64u) {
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
  u32 vars[64];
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

static int cnf_vsel_lex(FolLit x, FolLit y) {
  int c = cnf_vsel_ucmp(2u * term_ext(x.atom) + (x.sign == 0u),
                        2u * term_ext(y.atom) + (y.sign == 0u));
  for (u32 i = 0; c == 0 && i < term_ctr_n(x.atom); i++) {
    c = cnf_vsel_lex_term(term_ctr_at(x.atom, i), term_ctr_at(y.atom, i), 1u);
  }
  return c;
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
        c = cnf_vsel_ucmp(cnf_term_symcount(x.atom), cnf_term_symcount(y.atom));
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
  return c != 0 ? c : cnf_vsel_lex(x, y);
}

static int cnf_vsel_cmp(const CnfState *s, FolLit x, FolLit y) {
  return cnf_vsel_cmp_as(s, s->cnf_select, x, y);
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
    case CNF_SELECT_VAMP_1002:
    case CNF_SELECT_VAMP_1003:
    case CNF_SELECT_VAMP_1004:
    case CNF_SELECT_VAMP_1010: {
      // BestLiteralSelector::doSelection: the first literal no later one beats.
      if (c->n_lits <= 1u) {
        return ~0u;
      }
      u32 best = 0u;
      for (u32 i = 1; i < c->n_lits; i++) {
        if (cnf_vsel_cmp(s, c->lits[best], c->lits[i]) < 0) {
          best = i;
        }
      }
      return best;
    }
    case CNF_SELECT_E_30:
    case CNF_SELECT_E_31:
    case CNF_SELECT_E_32:
    case CNF_SELECT_E_33:
    case CNF_SELECT_E_34:
    case CNF_SELECT_E_35: {
      return (c->n_lits <= 1u) ? ~0u : cnf_esel(s, c);
    }
    case CNF_SELECT_VAMP_2: {
      if (c->n_lits <= 1u) {
        return ~0u;
      }
      // Vampire 2 (complete): best over ALL literals by (size, pos); select
      // only when negative, otherwise fall back to all maximal literals (~0u).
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
      return (best != ~0u && !best_pos) ? best : ~0u;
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
// predicates on one level unless lcm orders them by precedence
// (predLevelsFromOptsAndPrec, Ordering.cpp:841-858); equalities by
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

static i64 cnf_vlit_level(const CnfState *s, Term atom) {
  if (fol_atom_is_eq(atom)) {
    return 0;
  }
  i64 base = (s->lcm != 0u) ? 1 + (i64)cnf_vlit_prec(s, term_ext(atom)) : 1;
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
    if (i == *nv && *nv < 64u) {
      vars[(*nv)++] = v;
      cnt[i] = 0;
    }
    if (i < 64u) {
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
  u32 vars[64];
  i32 cnt[64];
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
  if (kbo_eq(x, y)) {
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
    if (*n >= REWRITE_MAX_VAR) {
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
  u32 va[REWRITE_MAX_VAR], vb[REWRITE_MAX_VAR], n = 0u;
  return cnf_term_variant_rec(a, b, va, vb, &n, 0u);
}

// Demodulation as a redundancy (Bachmair and Ganzinger): rewriting C
// with l = r at the instance l' = r' deletes C, which is redundant only
// when l' = r' is smaller than C.  That holds at a strict subterm, in a
// negative literal and in a predicate's arguments (the side or atom
// above l' is greater than both l' and r'), but not always at the top
// of a side of a positive equation l' = t: there {l', r'} < {l', t}
// needs t > r', or another literal of C greater than l' = r'.
// Under encompassment (drc 1, Vampire's drc=encompass,
// Inferences/DemodulationHelper.cpp:34-108) a clause of more than one
// literal is always redundant, and a unit is when l' is a proper
// instance of l (the matcher is no renaming on l).
static u8 cnf_demod_top_ok(const CnfState *s, const FolClause *c, u32 li,
                           Term other, Term lsig, Term rsig, Term lhs) {
  if (!cnf_has_ordering(s) || cnf_compare(s, other, rsig) == KBO_GT) {
    return 1u;
  }
  if (s->drc == 1u) {
    return c->n_lits > 1u || !cnf_term_variant(lhs, lsig);
  }
  Term me[2] = { lsig, rsig };
  for (u32 j = 0; j < c->n_lits; j++) {
    if (j == li) {
      continue;
    }
    Term mj[4];
    u32 nj = cnf_lit_mset(&c->lits[j], mj);
    if (cnf_mset_gt(s, mj, nj, me, 2u)) {
      return 1u;
    }
  }
  return 0u;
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
    u8 gt = s->vq_lit ? (cnf_vlit_cmp(s, &c->lits[j], &c->lits[i]) == KBO_GT)
          : s->sup_on ? (cnf_lit_cmp(s, &c->lits[j], &c->lits[i]) == KBO_GT)
                      : cnf_lit_gt(s, &c->lits[j], &c->lits[i]);
    if (gt) return 0u;
  }
  return 1u;
}

static u32 cnf_la_select(CnfState *s, const FolClause *c, u64 max_mask);

// Fill the per-clause eligibility cache: selected literal +
// maximal-literal bitmask (FOL_MAX_LITS = 64 fits a u64 exactly).
// Static per clause for a fixed config, so the O(lits^2) ordering
// scan runs once per clause, not once per candidate pair.
static void cnf_elig_ensure(CnfState *s, u32 id) {
  if (s->celig_valid[id]) return;
  const FolClause *c = s->clauses[id];
  if (c == NULL) return;   // dead slot: callers skip NULL clauses
  if (s->sos_all && !s->cgoal[id] && s->trace[id].rule == FOL_INF_INPUT) {
    s->csel[id] = ~0u;
    s->cmaxlits[id] = UINT64_MAX;
    s->celig_valid[id] = 1u;
    return;
  }
  u64 m = 0ull;
  for (u32 i = 0; i < c->n_lits && i < 64u; i++) {
    if (cnf_lit_maximal(s, c, i)) m |= 1ull << i;
  }
  s->cmaxlits[id] = m;
  u8 la = s->cnf_select == CNF_SELECT_LOOKAHEAD_11 || s->cnf_select == CNF_SELECT_LOOKAHEAD_1011;
  s->csel[id] = la ? cnf_la_select(s, c, m) : cnf_select_lit(s, c, m);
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
  return (i < 64u) ? (u8)((s->cmaxlits[id] >> i) & 1ull) : 1u;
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
  RewriteSubst sub;
  memset(&sub, 0, sizeof sub);
  return thvm_unify(a, thvm_rename_vars(b, FOL_RENAME_OFFSET), &sub);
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

static u32 cnf_la_count(CnfState *s, FolLit l) {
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
            n += cnf_la_unify(ls[x], asub[y]);
          }
        }
      }
      u32 nal = cnf_la_lhs(s, al, alhs);
      for (u32 x = 0; x < nsub; x++) {
        for (u32 y = 0; y < nal; y++) {
          n += cnf_la_unify(lsub[x], alhs[y]);
        }
      }
    }
  }
  if (eq && l.sign != 0u) {
    RewriteSubst sub;
    memset(&sub, 0, sizeof sub);
    n += thvm_unify(term_ctr_at(l.atom, 0u), term_ctr_at(l.atom, 1u), &sub);
  }
  return n;
}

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
  if (s->cnf_select == CNF_SELECT_LOOKAHEAD_11 && __builtin_popcountll(max_mask) == 1) {
    u32 m = (u32)__builtin_ctzll(max_mask);
    if (cnf_sel_sign(s, c->lits[m]) == 0u) {
      cand[n++] = m;
    }
  }
  if (n == 1u) {
    return cand[0];
  }
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32 best = ~0u, best_n = 0u;
  for (u32 k = 0; k < n; k++) {
    u32 cnt = cnf_la_count(s, c->lits[cand[k]]);
    if (best == ~0u || cnt < best_n ||
        (cnt == best_n && cnf_vsel_cmp_as(s, CNF_SELECT_VAMP_1003, c->lits[best], c->lits[cand[k]]) < 0)) {
      best = cand[k];
      best_n = cnt;
    }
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

static Term cnf_rewrite_try_at(const CnfState *s, Term term, Term lhs, Term rhs) {
  RewriteSubst subst = {{0}};
  if (thvm_match(lhs, term, &subst)) {
    Term sub_rhs = thvm_subst_apply(rhs, &subst);
    u8 ok = 1u;
    if (!g_cnf_rw_ori && cnf_has_ordering(s)) {
      // σ(lhs) == term under a successful one-way match.
      ok = (cnf_compare(s, term, sub_rhs) == KBO_GT) ? 1u : 0u;
    }
    if (ok) return sub_rhs;
  }
  return term;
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
// side of a positive equation held to cnf_demod_top_ok.
static Term cnf_rewrite_lit(const CnfState *s, const FolClause *c, u32 li,
                            Term lhs, Term rhs) {
  Term a = c->lits[li].atom;
  if (c->lits[li].sign != 0u || !fol_atom_is_eq(a)) {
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
// ONCE per rule instead of once per (rule, target) attempt: for
// cnf_forward_demod that's at ueq[] registration time (cnf_step's
// "register on the demod rule list" fills ueq_lhs[]/ueq_rhs[] --
// see thvm.h); for cnf_backward_demod, once per call, before its loop
// over every stored target (its rule is a brand-new clause not yet in
// ueq[], so there's no registration-time hook to cache into -- the
// per-call hoist is the natural scope there).  Neither call site
// re-derives the renamed pair per attempt.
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
// same way cnf_demod_candidate_ok skips them below).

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
  // A bare-variable LHS reaches here only without an ordering, where
  // demodulation is unconditional (cnf_ueq_dirs never registers one
  // under an ordering: no reduction ordering orients "X = t").  It
  // matches every subject, so it lives on the always-scanned wildcard
  // list.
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

static u8 cnf_demod_candidate_ok(const CnfState *s, u32 slot,
                                 const FolClause *c, u32 asum,
                                 Term term, const CnfDemodTop *top,
                                 u8 allow_nonsub) {
  u32 cid = s->ueq[slot];
  const FolClause *rule = s->clauses[cid];
  if (rule == NULL || rule == c || s->cstale[cid]) {
    return 0u;
  }
  if (!cnf_aset_subset(s, s->cassume[cid], asum)) {
    if (!allow_nonsub || !s->avatar_on || !cnf_aset_active(s, s->cassume[cid])) {
      return 0u;
    }
  }
  g_cnf_rw_ori = s->ueq_ori[slot];
  Term hit = cnf_rewrite_try_at(s, term, s->ueq_lhs[slot], s->ueq_rhs[slot]);
  g_cnf_rw_ori = 0u;
  if (hit == term) {
    return 0u;
  }
  return top == NULL || cnf_demod_top_ok(s, c, top->li, top->other, term, hit,
                                         s->ueq_lhs[slot]);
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
        cnf_demod_candidate_ok(s, slot, c, asum, term, top, allow_nonsub)) {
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
    u32 label = term_ext(term);
    mask = cnf_demod_label_bit(label);
    u32 n = term_ctr_n(term);
    for (u32 i = 0; i < n; i++) {
      u64 child_mask = 0ull;
      best = cnf_demod_find_at_d(s, term_ctr_at(term, i), c, asum,
                                 best, &child_mask, NULL, allow_nonsub,
                                 depth + 1u);
      mask |= child_mask;
    }
    u8 rooted = cnf_demod_root_maybe(s, label);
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
    if (cnf_demod_candidate_ok(s, k, c, asum, term, top, allow_nonsub)) {
      best = k;
      break;
    }
  }
  if (mask_out != NULL) *mask_out = mask;
  return best;
}

static u32 cnf_demod_find_at_ex(const CnfState *s, Term term,
                                const FolClause *c, u32 asum,
                                u32 bound, u64 *mask_out,
                                const CnfDemodTop *top, u8 allow_nonsub) {
  return cnf_demod_find_at_d(s, term, c, asum, bound, mask_out, top,
                             allow_nonsub, 0u);
}

static u32 cnf_demod_find_at(const CnfState *s, Term term,
                             const FolClause *c, u32 asum,
                             u32 bound, u64 *mask_out,
                             const CnfDemodTop *top) {
  return cnf_demod_find_at_d(s, term, c, asum, bound, mask_out, top, 0u, 0u);
}

// Forward demodulation: normalize `*pc` against every unit positive
// equality currently in the active set.  Iterates to a fixpoint
// bounded by CNF_DEMOD_BUDGET steps -- without a reduction-ordering
// check, demodulation can in principle loop on cyclic rule pairs;
// with one set, well-foundedness makes the budget cap untouched.
#define CNF_DEMOD_BUDGET 16u

static void cnf_forward_demod(CnfState *s, FolClause **pc,
                              u32 asum) {
  if (s->retain_dead) {
    // A previous conclusion's steps never reached the store (dropped
    // as redundant): discard them.
    cnf_fd_clear_pending(s);
  }
  if (pc == NULL || *pc == NULL) return;
  FolClause *c = *pc;
  for (u32 iter = 0; iter < CNF_DEMOD_BUDGET; iter++) {
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    // Thread `best` across literals too (as the branch-and-bound
    // `bound` argument), not just within one literal's own subtree:
    // a match found in literal 0 tightens what literal 1 onward even
    // bothers attempting.  Each literal is its own top-level position;
    // no parent needs its subtree mask, so mask_out is unused here.
    // The positions are those cnf_rewrite_lit rewrites: below the atom.
    u32 best = ~0u;
    for (u32 li = 0; li < c->n_lits; li++) {
      Term a = c->lits[li].atom;
      if (s->doe && !fol_atom_is_eq(a)) {
        continue;   // Vampire doe=on (Inferences/ForwardDemodulation.cpp:80)
      }
      if (c->lits[li].sign != 0u || !fol_atom_is_eq(a)) {
        u32 na = (term_tag(a) == TAG_CTR) ? term_ctr_n(a) : 0u;
        for (u32 k = 0; k < na; k++) {
          best = cnf_demod_find_at(s, term_ctr_at(a, k), c, asum, best,
                                   NULL, NULL);
        }
        continue;
      }
      // The equation's root is no rule's redex; its sides' tops are
      // held to cnf_demod_top_ok, as in cnf_rewrite_lit.
      for (u32 k = 0; k < 2u; k++) {
        CnfDemodTop top = { li, term_ctr_at(a, 1u - k) };
        best = cnf_demod_find_at(s, term_ctr_at(a, k), c, asum, best,
                                 NULL, &top);
      }
    }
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
    g_cnf_rw_ori = s->ueq_ori[best];
    FolClause *d = cnf_demodulate_pre(s, s->ueq_lhs[best], s->ueq_rhs[best], c);
    g_cnf_rw_ori = 0u;
    if (d == NULL) break;   // unreachable: Phase A already confirmed a hit
    if (s->retain_dead) cnf_fd_pend_push(s, c, s->ueq[best]);
    else fol_clause_free(c);
    c = d;
    // An unorientable rule's RHS can inject renamed-range variable
    // ids; keep the working clause canonical.
    fol_clause_canon_vars(c);
  }
  *pc = c;
  if (s->retain_dead && s->fd_pend.n > 0u) s->fd_pend_final = c;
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
static u8 cnf_fsub_try(const CnfState *s, u32 i, const FolClause *c,
                       u64 cm, u64 cfun, u32 cpos, u32 cneg,
                       u32 cw, const FolLit *frozen, u32 ca,
                       u8 allow_nonsub) {
  if (cnf_late_tick()) return 0u;   // past the deadline: the step aborts
  const FolClause *a = s->clauses[i];
  if (a == NULL || s->cstale[i]) return 0u;
  if (s->discount && !s->cpicked[i]) return 0u;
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
  if (!fol_subsumes_frozen_nv(a, frozen, c->n_lits, s->cnvars[i])) {
    return 0u;
  }
  return is_sub ? 2u : 1u;
}

static u8 cnf_is_subsumed_ex(const CnfState *s, const FolClause *c,
                             u32 ca, u8 allow_nonsub, u32 *sub_id_out,
                             const CnfClauseSig *sig) {
  if (c->n_lits > FOL_MAX_LITS) return 0u;
  CnfClauseSig own;
  if (sig == NULL) {
    cnf_clause_sig(s, c, &own);
    sig = &own;
  }
  u64 cm = sig->mask;
  u64 cfun = sig->funmask;
  u16 clc = sig->litcnt;
  u32 cpos = (u32)(clc >> 8), cneg = (u32)(clc & 0xffu);
  u32 cw = sig->weight;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  // Freeze the candidate ONCE; every surviving pattern reuses it.
  FolLit frozen[FOL_MAX_LITS];
  fol_freeze_lits(c, frozen);
  u8 hit = 0u;
  u8 want_ns = allow_nonsub;
  u32 ns_id = FOL_NO_PARENT;
  if (s->idx_on) {
    u64 keys[5u * FOL_MAX_LITS];
    u32 nkeys = 0u;
    for (u32 i = 0; i < c->n_lits && !hit; i++) {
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
          u8 r = cnf_fsub_try(s, cid, c, cm, cfun, cpos, cneg, cw, frozen, ca, want_ns);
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
    for (u32 e = 0; e < s->n_fsw && !hit; e++) {
      u32 cid = s->idx_fsub_wc[e];
      u8 r = cnf_fsub_try(s, cid, c, cm, cfun, cpos, cneg, cw, frozen, ca, want_ns);
      if (r == 2u) {
        hit = 1u;
      } else if (r == 1u) {
        ns_id = cid;
        want_ns = 0u;
      }
    }
  } else {
    for (u32 i = 0; i < s->n && !hit; i++) {
      u8 r = cnf_fsub_try(s, i, c, cm, cfun, cpos, cneg, cw, frozen, ca, want_ns);
      if (r == 2u) {
        hit = 1u;
      } else if (r == 1u) {
        ns_id = i;
        want_ns = 0u;
      }
    }
  }
  // The matcher retains nothing -- its renames are pure scratch.
  cnf_reclaim(mark, gc_snap, kbo_snap);
  if (sub_id_out != NULL) {
    *sub_id_out = hit ? FOL_NO_PARENT : ns_id;
  }
  return (hit || ns_id != FOL_NO_PARENT) ? 1u : 0u;
}

static u8 cnf_is_subsumed(const CnfState *s, const FolClause *c,
                          u32 ca) {
  return cnf_is_subsumed_ex(s, c, ca, 0u, NULL, NULL);
}

typedef struct {
  const FolClause *clause;
  const FolLit    *frozen;
  u64              bipolar;
  u64              funmask;
  u32              n_pos;
  u32              n_neg;
  u32              weight;
  u32              assumptions;
  u8               allow_nonsub;
} CnfFsrTarget;

static u32 cnf_fsr_try(const CnfState *s, u32 side, const CnfFsrTarget *target) {
  if (cnf_late_tick()) {
    return FOL_MAX_LITS;
  }
  const FolClause *a = s->clauses[side];
  if (a == NULL || a == target->clause || s->cstale[side] || !s->cpicked[side] ||
      a->n_lits > target->clause->n_lits || s->cweight[side] > target->weight) {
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
  return fol_subresolve_pivot(a, target->frozen, target->clause->n_lits, s->cnvars[side]);
}

static u32 cnf_fsr_find(CnfState *s, CnfFsrTarget *target, u32 *pivot) {
  const FolClause *c = target->clause;
  u32 ns_side = FOL_NO_PARENT;
  u32 ns_pivot = FOL_MAX_LITS;
  if (!s->idx_on) {
    for (u32 i = 0; i < s->n_active && !g_cnf_late; i++) {
      u32 side = s->active[i];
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
  u64 keys[10u * FOL_MAX_LITS];
  u32 nkeys = 0u;
  for (u32 i = 0; i < c->n_lits && !g_cnf_late; i++) {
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
                                     const FolLit *frozen, u32 ca, u32 *side,
                                     u8 allow_nonsub, const CnfClauseSig *sig) {
  if (c->n_lits == 0u || c->n_lits > FOL_MAX_LITS || s->n_active == 0u) {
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
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolLit scratch[FOL_MAX_LITS];
  if (frozen == NULL) {
    fol_freeze_lits(c, scratch);
    frozen = scratch;
  }
  u16 clc = sig->litcnt;
  CnfFsrTarget target = {
    c, frozen, bipolar, sig->funmask,
    (u32)(clc >> 8), (u32)(clc & 0xffu), sig->weight, ca, allow_nonsub
  };
  u32 pivot = FOL_MAX_LITS;
  *side = cnf_fsr_find(s, &target, &pivot);
  cnf_reclaim(mark, gc_snap, kbo_snap);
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
    fol_clause_canon_vars(d);
  }
  return d;
}

static FolClause *cnf_fsr_shorten(CnfState *s, const FolClause *c,
                                  const FolLit *frozen, u32 ca, u32 *side,
                                  const CnfClauseSig *sig) {
  return cnf_fsr_shorten_ex(s, c, frozen, ca, side, 0u, sig);
}

// Backward demodulation: when a fresh unit positive equality lands,
// re-normalize every existing clause through it.  Modified clauses
// take a fresh id (the old slot gets NULLed + deferred-free); the
// new version still passes tautology + subsumption filters.
//
// Snapshot s->n BEFORE the loop so demodulated derivatives we add
// don't get re-visited.  Doesn't recurse into cnf_consider's
// forward-demod (the rule has already been applied; further demod
// would be no-op against this particular rule, and we don't fire
// the OTHER active rules here -- those run on the next iteration
// of the saturation loop when this clause comes off passive).
static void cnf_bdem_try(CnfState *s, u32 new_id, u32 dirs,
                         const Term lhs[2], const Term rhs[2], u32 i) {
  if (i == new_id) return;
  FolClause *old = s->clauses[i];
  if (old == NULL || s->cstale[i]) return;
  if (s->discount && !s->cpicked[i]) return;
  u8 is_sub = cnf_aset_subset(s, s->cassume[new_id], s->cassume[i]);
  if (!is_sub) {
    if (!s->avatar_on || !cnf_is_active(s, new_id) || !cnf_is_active(s, i)) {
      return;
    }
  }
  u32 n_before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause *d = (dirs & 1u) ? cnf_demodulate_pre(s, lhs[0], rhs[0], old) : NULL;
  if (d == NULL && (dirs & 2u)) d = cnf_demodulate_pre(s, lhs[1], rhs[1], old);
  if (d == NULL) { cnf_reclaim(mark, gc_snap, kbo_snap); return; }
  fol_clause_canon_vars(d);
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

  // Push d through tautology + subsumption (forward-demod is
  // intentionally skipped here; see comment above).
  fol_clause_dedup(d);
  if (fol_clause_is_empty(d)) {
    cnf_empty_derived(s, d, FOL_INF_DEMOD, new_id, i);
    if (s->status != ATP_RUNNING) return;
    cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);
    return;
  }
  if (fol_is_tautology(d)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    if (is_sub) {
      cnf_retired_by(s, i, new_id, ~0u);
    }
    return;
  }
  if (cnf_is_subsumed(s, d, du)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  i32 rid = cnf_add_clause_traced(s, d, FOL_INF_DEMOD, new_id, i);
  if (rid >= 0 && is_sub) {
    cnf_retired_by(s, i, new_id, (u32)rid);
  }
  cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);   // add may have failed
}

// Pick the smallest idx_bdem bucket that is a necessary condition for lhs to
// match a target subterm; returns 0 when a required bucket is empty (no hit).
static u64 cnf_bdem_best_key(CnfState *s, Term lhs) {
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
  return best_key;
}

static void cnf_backward_demod(CnfState *s, u32 new_id) {
  FolClause *rule = s->clauses[new_id];
  if (rule == NULL) return;
  if (rule->n_lits != 1u || rule->lits[0].sign != 0u) return;
  if (!fol_atom_is_eq(rule->lits[0].atom)) return;
  // `rule` isn't a ueq[] entry yet (registration only happens if/when
  // this clause is later popped as given -- see cnf_step), so there's
  // no cached ueq_lhs/ueq_rhs to reuse here.  It IS the same rule for
  // every target this call considers, though, so rename its lhs/rhs
  // ONCE up front instead of once per (rule, target) attempt.
  Term eq_atom = rule->lits[0].atom;
  u32 dirs = cnf_ueq_dirs_mode(s, eq_atom, s->bd_mode);
  if (dirs == 0u) return;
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
    if (dirs & 1u) keys[0] = cnf_bdem_best_key(s, lhs[0]);
    if (dirs & 2u) keys[1] = cnf_bdem_best_key(s, lhs[1]);
    u8 same_key = (dirs == 3u && keys[0] != 0ull && keys[0] == keys[1]);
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
        if (s->avatar_on && !cnf_is_active(s, new_id)) {
          break;
        }
        u32 i = (u32)b->ents[bi];
        if (i >= n_snap) continue;
        u32 n0 = s->n;
        cnf_bdem_try(s, new_id, pdir, lhs, rhs, i);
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
    return;
  }
  for (u32 i = 0; i < n_snap && s->status == ATP_RUNNING; i++) {
    if (s->avatar_on && !cnf_is_active(s, new_id)) {
      break;
    }
    cnf_bdem_try(s, new_id, dirs, lhs, rhs, i);
  }
}

// Backward subsumption: a freshly-added clause may subsume some
// older active/passive ones, making them redundant.  We mark them
// for removal by NULLing the slot in `clauses[]` immediately and
// pushing the FolClause* to a deferred-free queue.  Concurrent
// inference loops that captured a clause pointer at entry stay
// safe; the actual `free` happens at end-of-step.
// One backward-subsumption target test + removal, shared by the scan
// and bucket paths.
static void cnf_bsub_try(CnfState *s, u32 new_id, const FolClause *new_c,
                         u64 nm, u32 i) {
  if (i == new_id) return;
  FolClause *old = s->clauses[i];
  if (old == NULL || s->cstale[i]) return;
  if (s->discount && !s->cpicked[i]) return;
  if (new_c->n_lits > old->n_lits) return;
  if (s->cweight[new_id] > s->cweight[i]) return;
  if ((nm & ~s->cmask[i]) != 0ull) return;
  if ((s->cfunmask[new_id] & ~s->cfunmask[i]) != 0ull) return;
  u16 nlc = s->clitcnt[new_id], olc = s->clitcnt[i];
  if ((nlc >> 8) > (olc >> 8) || (nlc & 0xffu) > (olc & 0xffu)) return;
  u8 is_sub = cnf_aset_subset(s, s->cassume[new_id], s->cassume[i]);
  if (!is_sub) {
    if (!s->avatar_on || new_c->n_lits == 0u || !s->cpicked[new_id] ||
        !cnf_is_active(s, new_id) || !cnf_is_active(s, i)) {
      return;
    }
  }
  u8 sub = (s->cfrozen[i] != NULL)
             ? fol_subsumes_frozen_nv(new_c, s->cfrozen[i], old->n_lits,
                                      s->cnvars[new_id])
             : fol_subsumes(new_c, old);
  if (sub) {
    if (is_sub) {
      cnf_retire(s, i);
      cnf_retired_by(s, i, new_id, ~0u);
    } else {
      cnf_park_by(s, i, new_id);
    }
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
#ifdef THVM_TPTP_EMBEDDED
static int (*g_embedded_cnf_abort)(void);
#endif

static inline int cnf_wall_fired(void) {
#ifdef THVM_TPTP_EMBEDDED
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
  if (new_c == NULL) return;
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
    u64 a0 = cnf_idx_arg0(p0);
    const FolIdxBucket *b;
    if (a0 == CNF_ARG_VAR) {
      b = cnf_idx_bucket(&s->idx_bsub, cnf_idx_key(p0, sgn), 0u);
    } else {
      b = cnf_idx_bucket(&s->idx_bsub_f, cnf_idx_fine_key(p0, sgn, a0), 0u);
    }
    for (u32 e = 0; b != NULL && e < b->n; e++) {
      if (g_cnf_late || ((e & 0x7f) == 0 && cnf_wall_fired())) { s->status = ATP_ABORTED; return; }
      cnf_bsub_try(s, new_id, new_c, nm, (u32)b->ents[e]);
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
    g_fol_lost++;
    fol_clause_free(c);
    return;
  }
  if (s->vav_on) {
    // Splitter::handleEmptyClause (Splitter.cpp:1500-1541) adds every one.
    cnf_vav_add(s, "proved", asum, NULL, 0u);
  }
  // The recorded refutation masks stay an ANTICHAIN: a new empty
  // whose assumptions contain a recorded mask adds nothing (its SAT
  // clause is propositionally subsumed) -- drop it; and a new
  // narrower mask retires every recorded superset (their clause
  // records stay in the store; the SAT theory only strengthens).
  // Deep flood runs otherwise accumulate tens of thousands of wide
  // masks, each paying a store + sweep + solve.
  for (u32 r = 0; r < s->n_refut; r++) {
    if (cnf_aset_subset(s, s->refut_mask[r], asum)) { fol_clause_free(c); return; }
  }
  {
    u32 w = 0u;
    for (u32 r = 0; r < s->n_refut; r++) {
      if (cnf_aset_subset(s, asum, s->refut_mask[r])) continue;  // superset: retire
      s->refut_mask[w] = s->refut_mask[r];
      s->refut_id[w]   = s->refut_id[r];
      w++;
    }
    s->n_refut = w;
  }
  if (!cnf_refut_reserve(s)) { fol_clause_free(c); return; }
  i32 id = cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
  if (id < 0) return;   // OOM: c stays unfreed by the traced add's contract
  s->cpicked[(u32)id] = 1u;   // provenance-only: never given
  s->refut_mask[s->n_refut] = asum;
  s->refut_id[s->n_refut]   = (u32)id;
  s->n_refut++;
  if (!cnf_sat_add(s, 0u, asum)) {
    s->n_sat_unknown++;   // OOM: the theory stays as it was (sound)
  } else if (!s->sat->ok) {
    s->status = ATP_PROVED;
    return;
  }
  cnf_backward_subsume(s, (u32)id);   // sweep the refuted branch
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
              if (s->cgoal[(u32)id] || s->cgoal[cid_g]) {
                s->cgoal[(u32)oid] = s->cgoal[(u32)id] | s->cgoal[cid_g];
                s->cpri[(u32)oid]  = cnf_pri_key(s, oc, s->cweight[(u32)oid], s->cgoal[(u32)oid]);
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

static FolClause *cnf_drop_lit_copy(const FolClause *c, u32 drop) {
  FolClause *d = fol_clause_new(c->n_lits - 1u);
  if (d == NULL) return NULL;
  for (u32 i = 0, j = 0; i < c->n_lits; i++) {
    if (i != drop) d->lits[j++] = c->lits[i];
  }
  fol_clause_canon_vars(d);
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

// Backward subsumption resolution: shorten stored clauses (active only in
// Discount mode) when new_id subsumes all but one complementary literal of
// the target. Reuses idx_bsub and fol_subresolve_pivot.
static void cnf_backward_subresolve(CnfState *s, u32 new_id) {
  if (!s->bsr || !s->idx_on || s->status != ATP_RUNNING) return;
  const FolClause *new_c = s->clauses[new_id];
  if (new_c == NULL || new_c->n_lits == 0u || new_c->n_lits > 4u) return;
  Term p0 = new_c->lits[0].atom;
  if (term_tag(p0) != TAG_CTR) return;
  u32 n_snap = s->n;
  u8 sgn0 = new_c->lits[0].sign;
  for (u32 pass = 0u; pass < 2u && s->status == ATP_RUNNING; pass++) {
    u8 want_sgn = (pass == 0u) ? sgn0 : (u8)(1u - sgn0);
    const FolIdxBucket *b = cnf_idx_bucket(&s->idx_bsub, cnf_idx_key(p0, want_sgn), 0u);
    if (b == NULL) continue;
    u32 bn = b->n;
    for (u32 e = 0u; e < bn && s->status == ATP_RUNNING; e++) {
      if (g_cnf_late || ((e & 0x7fu) == 0u && cnf_wall_fired())) {
        s->status = ATP_ABORTED;
        return;
      }
      // Re-fetch bucket pointer in case cnf_store_new rehashed idx_bsub.
      b = cnf_idx_bucket(&s->idx_bsub, cnf_idx_key(p0, want_sgn), 0u);
      if (b == NULL || e >= b->n) break;
      u32 i = (u32)b->ents[e];
      if (i >= n_snap || i == new_id) continue;
      FolClause *old = s->clauses[i];
      if (old == NULL || s->cfrozen[i] == NULL || s->cstale[i]) continue;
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
      u32 pivot = fol_subresolve_pivot(new_c, s->cfrozen[i], old->n_lits, s->cnvars[new_id]);
      if (pivot == FOL_MAX_LITS) {
        cnf_reclaim(mark, gc_snap, kbo_snap);
        continue;
      }
      FolClause *d = cnf_drop_lit_copy(old, pivot);
      if (d == NULL) {
        cnf_reclaim(mark, gc_snap, kbo_snap);
        continue;
      }
      fol_clause_dedup(d);
      if (is_sub) {
        cnf_retire(s, i);
      } else if (!cnf_park_by(s, i, new_id)) {
        fol_clause_free(d);
        cnf_reclaim(mark, gc_snap, kbo_snap);
        continue;
      }
      if (fol_clause_is_empty(d)) {
        cnf_empty_derived(s, d, FOL_INF_RESOLVE, new_id, i);
        return;
      }
      if (fol_is_tautology(d)) {
        fol_clause_free(d);
        cnf_reclaim(mark, gc_snap, kbo_snap);
        if (is_sub) {
          cnf_retired_by(s, i, new_id, ~0u);
        }
        continue;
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
      // Re-fetch new_c in case s->clauses grew (new_c pointer itself is heap-stable).
      new_c = s->clauses[new_id];
      if (new_c == NULL) return;
    }
  }
}

// Find a same-sign literal pair (i, j) whose factor f = fol_factor(c, i, j)
// (deduplicated) strictly shortens and subsumes c. Caller owns the result.
static FolClause *cnf_condense_step(const FolClause *c) {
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
      fol_clause_canon_vars(f);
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

// cnf_add_clause_traced for a clause keeping age_of's age under Vampire
// mode (FOL_NO_PARENT: a generating conclusion's age).
static i32 cnf_add_aged(CnfState *s, FolClause *c, FolInference rule,
                        u32 parent_a, u32 parent_b, u32 age_of) {
  g_cnf_age_of = age_of;
  return cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
}

static void cnf_consider(CnfState *s, FolClause *c,
                         FolInference rule,
                         u32 parent_a, u32 parent_b) {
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
    g_fol_lost++;
    fol_clause_free(c);
    return;
  }
  // Canonize FIRST: binary inferences leave second-premise variables
  // in the renamed range; every downstream consumer (demod, the
  // filters, later inferences on the stored clause) needs dense ids.
  if (!cnf_vgen_consider_raw(s)) fol_clause_canon_vars(c);
  cnf_trace_new(s, c, rule, parent_a, parent_b);
  if (s->vgen != NULL && cnf_vgen_subsumed(s, c, asum)) {
    goto discard;
  }
  cnf_forward_demod(s, &c, asum);
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    goto discard;
  }
  if (c == NULL) return;
  fol_clause_dedup(c);
  if (fol_clause_is_empty(c)) {
    cnf_empty_derived(s, c, rule, parent_a, parent_b);
    if (s->retain_dead) {
      cnf_fd_clear_pending(s);
    }
    return;
  }
  if (fol_is_tautology(c)) {
    goto discard;
  }
  // Interpreted arithmetic (src/fol/arith.c): evaluation, then Gaussian
  // variable elimination, each a traced step of its own.
  for (u32 ar = 0u; ar < 16u && fol_arith_on(); ar++) {
    u8 taut = 0u;
    FolInference ar_rule = FOL_INF_EVAL;
    FolClause *d = fol_arith_simplify(c, &taut);
    if (taut) {
      goto discard;
    }
    if (d == NULL) {
      d = fol_arith_gve(c);
      ar_rule = FOL_INF_GVE;
    }
    if (d == NULL) {
      break;
    }
    fol_clause_canon_vars(d);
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
    parent_a = (u32)orig;
    parent_b = FOL_NO_PARENT;
    if (fol_clause_is_empty(c)) {
      cnf_empty_derived(s, c, rule, parent_a, parent_b);
      return;
    }
    if (fol_is_tautology(c)) {
      goto discard;
    }
  }
  // Trivial inequality removal (t != t): strip immediately via traced
  // equality_resolution so demodulated equations close on the spot.
  for (;;) {
    u32 ti = cnf_find_trivial_ineq(c);
    if (ti == FOL_MAX_LITS) break;
    FolClause *d = cnf_drop_lit_copy(c, ti);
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
    fol_clause_canon_vars(d);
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
    if (fol_is_tautology(c)) {
      goto discard;
    }
    // Strip any trivial inequality exposed by the substitution.
    for (;;) {
      u32 ti = cnf_find_trivial_ineq(c);
      if (ti == FOL_MAX_LITS) break;
      FolClause *d2 = cnf_drop_lit_copy(c, ti);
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
    FolClause *d = cnf_condense_step(c);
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
    if (fol_is_tautology(c)) {
      goto discard;
    }
  }
  CnfClauseSig sig;
  cnf_clause_sig(s, c, &sig);
  if (cnf_is_subsumed_ex(s, c, asum, 0u, NULL, &sig) || g_cnf_late) {
    if (g_cnf_late) s->status = ATP_ABORTED;
    goto discard;
  }
  if (s->fgj_on && cnf_fgj_tautology(s, c, asum)) {
    goto discard;
  }
  while (s->fsr) {
    u32 side;
    FolClause *d = cnf_fsr_shorten(s, c, NULL, asum, &side, &sig);
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
      goto discard;
    }
    if (d == NULL) {
      break;
    }
    // Record the generating inference before replacing its conclusion.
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
    rule = FOL_INF_RESOLVE;
    parent_a = side;
    parent_b = (u32)orig;
    fol_clause_dedup(c);
    if (fol_clause_is_empty(c)) {
      cnf_empty_derived(s, c, rule, parent_a, parent_b);
      return;
    }
    if (fol_is_tautology(c)) {
      goto discard;
    }
    cnf_clause_sig(s, c, &sig);
    if (cnf_is_subsumed_ex(s, c, asum, 0u, NULL, &sig) || g_cnf_late) {
      if (g_cnf_late) s->status = ATP_ABORTED;
      goto discard;
    }
  }
  // Store (splitting into guarded components when avatar applies);
  // run the backward passes for every fresh QUEUED clause -- the one
  // stored clause on the plain path, the components on a split (the
  // provenance-only original is cpicked and skipped).
  u32 first = s->n;
  g_cnf_age_of = age_of;
  cnf_store_new(s, c, rule, parent_a, parent_b, 0u);
  if (s->retain_dead) {
    cnf_fd_clear_pending(s);
  }
  u32 last = s->n;
  if (s->discount) return;   // the given simplifies the active set instead
  for (u32 id = first; id < last && s->status == ATP_RUNNING; id++) {
    if (s->clauses[id] == NULL || s->cpicked[id]) continue;
    if (!s->bs_off) cnf_backward_subsume(s, id);
    if (s->status != ATP_RUNNING) return;
    if (s->bsr) cnf_backward_subresolve(s, id);
    if (s->status != ATP_RUNNING) return;
    cnf_backward_demod(s, id);
  }
  return;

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
  if (s->sos_on && !s->cgoal[a_id] && !s->cgoal[b_id]) return;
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
  if (s->sos_on && !s->cgoal[c_id]) return;   // set of support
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
  if (s->sos_on && !s->cgoal[c_id]) return;   // set of support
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

// Recursive position walker: invokes `cb` at every non-variable
// position inside `atom`, passing the current path.  Caps depth at
// CP_MAX_DEPTH (the existing cp/_.c walker's bound -- positions
// stored on the CP are tagged with a u8 array of length CP_MAX_DEPTH,
// reusing the same convention here keeps the depth budget consistent).
typedef void (*CnfPosCb)(const u32 *p, u32 p_len, Term sub, void *ctx);

static void cnf_walk_positions(Term t, u32 *path, u32 depth,
                               CnfPosCb cb, void *ctx) {
  if (term_tag(t) != TAG_CTR) return;
  cb(path, depth, t, ctx);
  if (depth >= CP_MAX_DEPTH) {
    if (term_ctr_n(t) > 0u) {
      g_fol_lost++;   // positions below are never paramodulated into
    }
    return;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    path[depth] = i;
    cnf_walk_positions(term_ctr_at(t, i), path, depth + 1u, cb, ctx);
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

static void cnf_paramod_at_pos(const u32 *p, u32 p_len, Term sub, void *raw) {
  CnfParamodCtx *ctx = (CnfParamodCtx *)raw;
  if (ctx->s->status != ATP_RUNNING) return;
  // Both orientations (s->t, t->s) are needed for refutation
  // completeness UNLESS the ordering already orients the equation --
  // then only the larger-side-to-smaller rewrite fires (ordered
  // paramodulation; the reverse instance can never be maximal).
  if (ctx->allow_fwd && cnf_paramod_root_ok(ctx->es, sub)) {
    u32 n0 = ctx->s->n;
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    FolClause *r0 = fol_paramodulate_ordered(ctx->eq_clause, ctx->eq_idx, /*swap*/ 0,
                                             ctx->target, ctx->target_idx,
                                             p, p_len, ctx->ord);
    cnf_consider(ctx->s, r0, FOL_INF_PARAMOD, ctx->eq_id, ctx->target_id);
    cnf_reclaim_consider(ctx->s, n0, mark, gc_snap, kbo_snap);
    if (ctx->s->status != ATP_RUNNING) return;
  }
  if (ctx->allow_rev && cnf_paramod_root_ok(ctx->et, sub)) {
    u32 n0 = ctx->s->n;
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    FolClause *r1 = fol_paramodulate_ordered(ctx->eq_clause, ctx->eq_idx, /*swap*/ 1,
                                             ctx->target, ctx->target_idx,
                                             p, p_len, ctx->ord);
    cnf_consider(ctx->s, r1, FOL_INF_PARAMOD, ctx->eq_id, ctx->target_id);
    cnf_reclaim_consider(ctx->s, n0, mark, gc_snap, kbo_snap);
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
  if (s->sos_on && !s->cgoal[eq_id] && !s->cgoal[target_id]) return;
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
          cnf_walk_positions(term_ctr_at(ta, k), path, 1u,
                             cnf_paramod_at_pos, &ctx);
          if (s->status != ATP_RUNNING) return;
        }
        continue;
      }
      cnf_walk_positions(ta, path, 0u, cnf_paramod_at_pos, &ctx);
      if (s->status != ATP_RUNNING) return;
    }
  }
}

// Eq-factor every pair of positive-equality literals, on every side of
// each (equality is symmetric).  The factored side must not be smaller
// than its partner, as in the calculus (stable: the skip holds for
// every instance).
static void cnf_gen_eq_factoring(CnfState *s, u32 c_id) {
  if (s->sos_on && !s->cgoal[c_id]) return;   // set of support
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
  if (ctx->sos_skip && !s->cgoal[id]) {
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
    .sos_skip = (u8)(s->sos_on && !s->cgoal[given_id]),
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
    if (ctx.sos_skip && !s->cgoal[a_id]) continue;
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
  s->pick_count++;
  u8 age_turn;
  if (s->vq_on) {
    // Vampire AWPassiveClauseContainer::popSelected/byWeight: a positive
    // balance picks by weight, a negative one by age, zero by weight unless
    // the age share is larger; a weight pick costs the age share, an age
    // pick earns the weight share.
    i32 a = (s->awr_age + s->awr_wt > 0u) ? (i32)s->awr_age : 1;
    i32 w = (s->awr_age + s->awr_wt > 0u) ? (i32)s->awr_wt : 1;
    u8 by_weight = (s->vq_balance > 0) || (s->vq_balance == 0 && a <= w) || a == 0;
    if (w == 0) by_weight = 0u;
    s->vq_balance += by_weight ? -a : w;
    age_turn = (u8)!by_weight;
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
            u32 pr = s->cpri[id];
            if (best_id == ~0u || ag < best_age ||
                (ag == best_age && (pr < best_pri || (pr == best_pri && id < best_id)))) {
              best_id = id; best_age = ag; best_pri = pr;
            }
          } else {
            best_id = id;
            break;
          }
        } else {
          u32 pr = s->cpri[id];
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
      u32 id = cnf_pq_pop(s);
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
      u32 id = cnf_apq_pop(s);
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
    u32 id = cnf_pq_pop(s);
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
  u32 slot = s->n_ueq;
  Term eq_atom = s->clauses[id]->lits[0].atom;
  s->ueq[slot]     = id;
  s->ueq_lhs[slot] = thvm_rename_vars(term_ctr_at(eq_atom, from), FOL_RENAME_OFFSET);
  s->ueq_rhs[slot] = thvm_rename_vars(term_ctr_at(eq_atom, 1u - from),
                                      FOL_RENAME_OFFSET);
  s->ueq_ori[slot] = ori;
  cnf_demod_index_insert(s, slot);
  s->n_ueq++;
}

// Which directions of unit equation `atom` can demodulate: bit 0 rewrites
// side 0 to side 1, bit 1 the reverse.  Under an ordering a direction
// fires only on instances where its left side is the greater, so a side
// that is a bare variable or strictly smaller never rewrites, and an
// unorientable equation rewrites both ways (Vampire's demodulation by
// unorientable equations).  Without an ordering demodulation is
// unconditional and stays side 0 to side 1.
static u32 cnf_ueq_dirs_cmp(const CnfState *s, Term atom, u8 mode, KboCmp *cmp) {
  *cmp = KBO_UN;
  if (mode >= 2u) return 0u;
  if (!cnf_has_ordering(s)) return 1u;
  Term l = term_ctr_at(atom, 0u), r = term_ctr_at(atom, 1u);
  KboCmp c = cnf_compare(s, l, r);
  *cmp = c;
  if (mode == 1u) {
    if (c == KBO_GT && term_tag(l) != TAG_FVR) return 1u;
    if (c == KBO_LT && term_tag(r) != TAG_FVR) return 2u;
    return 0u;
  }
  u32 d = 0u;
  if (c != KBO_LT && term_tag(l) != TAG_FVR) d |= 1u;
  if (c != KBO_GT && term_tag(r) != TAG_FVR) d |= 2u;
  return d;
}

static u32 cnf_ueq_dirs_mode(const CnfState *s, Term atom, u8 mode) {
  KboCmp c;
  return cnf_ueq_dirs_cmp(s, atom, mode, &c);
}

static u32 cnf_ueq_dirs(const CnfState *s, Term atom) {
  return cnf_ueq_dirs_mode(s, atom, s->fd_mode);
}

static void cnf_ueq_register(CnfState *s, u32 id) {
  KboCmp c;
  u32 d = cnf_ueq_dirs_cmp(s, s->clauses[id]->lits[0].atom, s->fd_mode, &c);
  if (d & 1u) cnf_ueq_push(s, id, 0u, c == KBO_GT);
  if (d & 2u) cnf_ueq_push(s, id, 1u, c == KBO_LT);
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
    FolClause *d = cnf_drop_lit_copy(c, ti);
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
    fol_clause_canon_vars(d);
    fol_clause_dedup(d);
    cnf_retire(s, cur_id);
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_REFLEX, cur_id, FOL_NO_PARENT);
      return 1u;
    }
    if (fol_is_tautology(d)) {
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
    u32 di = cnf_find_der_lit(s->clauses[id]);
    if (di == FOL_MAX_LITS) continue;
    u32 goal = s->cgoal[id];
    u32 prev = id;
    FolClause *cur = fol_reflex_resolve(s->clauses[id], di);
    if (cur == NULL) continue;
    fol_clause_canon_vars(cur);
    fol_clause_dedup(cur);
    cnf_retire(s, id);
    total++;
    for (;;) {
      if (fol_clause_is_empty(cur)) {
        cnf_empty_derived(s, cur, FOL_INF_REFLEX, prev, FOL_NO_PARENT);
        cur = NULL;
        break;
      }
      if (fol_is_tautology(cur)) {
        fol_clause_free(cur);
        cur = NULL;
        break;
      }
      u32 ti = cnf_find_trivial_ineq(cur);
      u32 next_di = (ti == FOL_MAX_LITS) ? cnf_find_der_lit(cur) : FOL_MAX_LITS;
      if (ti == FOL_MAX_LITS && next_di == FOL_MAX_LITS) break;
      FolClause *d = (ti != FOL_MAX_LITS) ? cnf_drop_lit_copy(cur, ti)
                                          : fol_reflex_resolve(cur, next_di);
      if (d == NULL) break;
      fol_clause_canon_vars(d);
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
    FolClause *cur = cnf_condense_step(s->clauses[id]);
    if (cur == NULL) {
      continue;
    }
    u32 goal = s->cgoal[id];
    u32 prev = id;
    cnf_retire(s, id);
    total++;
    for (;;) {
      if (fol_is_tautology(cur)) {
        fol_clause_free(cur);
        cur = NULL;
        break;
      }
      FolClause *d = cnf_condense_step(cur);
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
        if (c->n_lits + oc->n_lits > FOL_MAX_LITS + 2u) {
          all_taut = 0u;
          break;
        }
        u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
        u64 lost0 = g_fol_lost;
        FolClause *res = fol_resolve(c, li, oc, oli);
        if (g_fol_lost != lost0) {
          if (res != NULL) {
            fol_clause_free(res);
          }
          g_fol_lost = lost0;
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
  if (s->n_ueq == 0u) return 0u;
  for (u32 iter = 0u; iter < CNF_DEMOD_BUDGET; iter++) {
    u32 cur_id = *pid;
    FolClause *c = s->clauses[cur_id];
    if (c == NULL) return 1u;
    u32 asum = s->cassume[cur_id];
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    u32 best = ~0u;
    for (u8 pass = 0u; pass < (s->avatar_on ? 2u : 1u) && best == ~0u; pass++) {
      for (u32 li = 0u; li < c->n_lits; li++) {
        Term a = c->lits[li].atom;
        if (c->lits[li].sign != 0u || !fol_atom_is_eq(a)) {
          u32 na = (term_tag(a) == TAG_CTR) ? term_ctr_n(a) : 0u;
          for (u32 k = 0u; k < na; k++) {
            best = cnf_demod_find_at_ex(s, term_ctr_at(a, k), c, asum, best,
                                        NULL, NULL, pass);
          }
          continue;
        }
        for (u32 k = 0u; k < 2u; k++) {
          CnfDemodTop top = { li, term_ctr_at(a, 1u - k) };
          best = cnf_demod_find_at_ex(s, term_ctr_at(a, k), c, asum, best,
                                      NULL, &top, pass);
        }
      }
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
    g_cnf_rw_ori = s->ueq_ori[best];
    FolClause *d = cnf_demodulate_pre(s, s->ueq_lhs[best], s->ueq_rhs[best], c);
    g_cnf_rw_ori = 0u;
    if (d == NULL) break;
    fol_clause_canon_vars(d);
    fol_clause_dedup(d);
    if (is_sub) {
      cnf_retire(s, cur_id);
    } else if (!cnf_park_by(s, cur_id, rule_id)) {
      fol_clause_free(d);
      break;
    }
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_DEMOD, rule_id, cur_id);
      return 1u;
    }
    if (fol_is_tautology(d)) {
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

// Fixpoint forward subsumption resolution on the selected given clause.
// Updates *pid in place as literals are dropped; returns 1 if the clause was
// eliminated (empty, tautology, subsumed, or aborted).
static u8 cnf_forward_subresolve(CnfState *s, u32 *pid) {
  u8 changed = 0u;
  for (;;) {
    u32 target = *pid;
    if (s->clauses[target] == NULL) return 1u;
    u32 asum = s->cassume[target];
    u32 side = FOL_NO_PARENT;
    FolLit *fr = cnf_ensure_frozen(s, target);
    u8 allow_ns = (s->avatar_on && s->n_guards > 0u) ? 1u : 0u;
    CnfClauseSig sig;
    cnf_stored_sig(s, target, &sig);
    FolClause *d = cnf_fsr_shorten_ex(s, s->clauses[target], fr, asum, &side, allow_ns, &sig);
    if (g_cnf_late) {
      if (d != NULL) fol_clause_free(d);
      s->status = ATP_ABORTED;
      return 1u;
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
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, FOL_INF_RESOLVE, side, target);
      return 1u;
    }
    if (fol_is_tautology(d)) {
      fol_clause_free(d);
      return 1u;
    }
    if (cnf_is_subsumed(s, d, du) || g_cnf_late) {
      fol_clause_free(d);
      if (g_cnf_late) s->status = ATP_ABORTED;
      return 1u;
    }
    i32 nid = cnf_add_aged(s, d, FOL_INF_RESOLVE, side, target, target);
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
  if (k == 0u) {
    return;
  }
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

static AtpStatus cnf_activate_clause(CnfState *s, u32 id) {
  cnf_ensure_frozen(s, id);
  if (s->cindexed[id] & 2u) {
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
    // Vampire selects as the clause activates, against the active set.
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

  // Register unit positive equalities on the demod rule list.
  {
    const FolClause *g = s->clauses[id];
    if (g != NULL && g->n_lits == 1u && g->lits[0].sign == 0u &&
        fol_atom_is_eq(g->lits[0].atom)) {
      cnf_ueq_register(s, id);
    }
  }
  cnf_trace_given(s, id);
  return s->status;
}

static void cnf_bdem_active_try(CnfState *s, u32 rule_id, u32 dirs,
                                const Term lhs[2], const Term rhs[2], u32 i) {
  if (i == rule_id) return;
  FolClause *old = s->clauses[i];
  if (old == NULL || s->cgoal[i] || !s->cpicked[i] || s->cstale[i]) return;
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
  fol_clause_canon_vars(d);
  fol_clause_dedup(d);
  if (is_sub) {
    cnf_retire(s, i);
  } else if (!cnf_park_by(s, i, rule_id)) {
    fol_clause_free(d);
    cnf_reclaim(mark, gc_snap, kbo_snap);
    return;
  }
  if (fol_clause_is_empty(d)) {
    cnf_empty_derived(s, d, FOL_INF_DEMOD, rule_id, i);
    return;
  }
  if (fol_is_tautology(d)) {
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
    if (dirs & 1u) keys[0] = cnf_bdem_best_key(s, lhs[0]);
    if (dirs & 2u) keys[1] = cnf_bdem_best_key(s, lhs[1]);
    u8 same_key = (dirs == 3u && keys[0] != 0ull && keys[0] == keys[1]);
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
        u32 n0 = s->n;
        cnf_bdem_active_try(s, rule_id, pdir, lhs, rhs, i);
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
    return;
  }
  u32 act_snap = s->n_active;
  for (u32 k = 0u; k < act_snap && s->status == ATP_RUNNING; k++) {
    cnf_bdem_active_try(s, rule_id, dirs, lhs, rhs, s->active[k]);
  }
}

// Active input still has an input trace record, but never becomes a given clause.
fn i32 cnf_add_active_axiom(CnfState *s, FolClause *c) {
  fol_clause_canon_vars(c);
  i32 id = cnf_add_clause_traced(s, c, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT);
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
  cnf_activate_clause(s, uid);
  if (fol_arith_on() && s->status == ATP_RUNNING) {
    cnf_arith_theory(s, uid);
  }
  if (s->discount && s->status == ATP_RUNNING) {
    cnf_backward_demod_active_axioms(s, uid);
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
          for (u32 u = 0u; u < n_units; u++) {
            if (u_ids[u] == cur_id || s->clauses[u_ids[u]] == NULL) {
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
        u8 was_goal = (u8)(s->cgoal[cur_id] || s->cgoal[hit_uid]);
        cnf_retire(s, cur_id);
        pass_edits++;
        total++;
        if (nl == 0u) {
          cnf_empty_derived(s, rew, FOL_INF_RESOLVE, cur_id, hit_uid);
          return total;
        }
        fol_clause_canon_vars(rew);
        fol_clause_dedup(rew);
        if (fol_is_tautology(rew)) {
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

// Eliminate clauses containing a pure non-equality predicate literal (a
// predicate appearing with only one polarity across all live clauses).
// Equisatisfiable for refutation; retired clauses are never cited in proofs.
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
        if (term_tag(a) != TAG_CTR || fol_atom_is_eq(a)) {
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
        if (!cnf_clause_has_label(s->clauses[cid], lab)) continue;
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
          fol_clause_canon_vars(rew);
          fol_clause_dedup(rew);
          u8 was_picked = s->cpicked[cur_id];
          cnf_retire(s, cur_id);
          pass_unfolds++;
          total++;
          if (fol_clause_is_empty(rew)) {
            cnf_empty_derived(s, rew, FOL_INF_DEMOD, def_id, cur_id);
            return total;
          }
          if (fol_is_tautology(rew)) {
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
            if (s->status != ATP_RUNNING) return total;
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
          if (cnf_clause_has_label(s->clauses[i], lab)) {
            still_used = 1u;
            break;
          }
        }
        if (!still_used) {
          cnf_retire(s, def_id);
        }
      }
    }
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
        fol_clause_canon_vars(rew);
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
        if (fol_is_tautology(rew)) {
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
// to derive an empty clause (mode 1: ec_only) or a unit clause (mode 2: full).
// Materializes each successful derivation as a standard chain of binary
// FOL_INF_RESOLVE steps so proof checkers verify it natively.
#define CNF_URR_MAX_LITS    8u
#define CNF_URR_EMIT_BUDGET 256u
#define CNF_URR_TRY_BUDGET  4096u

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

static u8 cnf_urr_emit(CnfState *s, u32 base_id, FolClause **chain,
                       const u32 *units, u32 depth, u8 has_goal) {
  if (s->sos_on && !has_goal) return 0u;
  u32 prev = base_id;
  for (u32 k = 1u; k < depth; k++) {
    FolClause *cp = cnf_clause_copy(chain[k]);
    if (cp == NULL) return 0u;
    i32 mid = cnf_add_clause_traced(s, cp, FOL_INF_RESOLVE, prev, units[k - 1u]);
    if (mid < 0) {
      fol_clause_free(cp);
      return 0u;
    }
    s->cpicked[(u32)mid] = 1u;
    cnf_retire(s, (u32)mid);
    prev = (u32)mid;
  }
  FolClause *fin = cnf_clause_copy(chain[depth]);
  if (fin == NULL) return 0u;
  if (fin->n_lits == 0u) {
    cnf_empty_derived(s, fin, FOL_INF_RESOLVE, prev, units[depth - 1u]);
    return (s->status != ATP_RUNNING) ? 1u : 0u;
  }
  cnf_consider(s, fin, FOL_INF_RESOLVE, prev, units[depth - 1u]);
  return (s->status != ATP_RUNNING) ? 1u : 0u;
}

static u8 cnf_urr_dfs(CnfState *s, u32 base_id, FolClause **chain,
                      u32 *units, u32 depth, u8 skip_used, u32 skipped_idx,
                      u8 has_goal, u32 *emit_budget, u32 *try_budget) {
  if (s->status != ATP_RUNNING || *emit_budget == 0u || *try_budget == 0u) {
    return 0u;
  }
  const FolClause *cur = chain[depth];
  if (cur->n_lits == 0u) {
    (*emit_budget)--;
    return cnf_urr_emit(s, base_id, chain, units, depth, has_goal);
  }
  if (cur->n_lits == 1u) {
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
      if (cnf_urr_arg0_clash(ba, uc->lits[0].atom)) {
        continue;
      }
      (*try_budget)--;
      FolClause *next = fol_resolve(cur, best_li, uc, 0u);
      if (next == NULL) {
        continue;
      }
      fol_clause_canon_vars(next);
      u32 next_skip = skipped_idx;
      if (skip_used && best_li < skipped_idx) {
        next_skip--;
      }
      chain[depth + 1u] = next;
      units[depth] = uid;
      u8 stop = cnf_urr_dfs(s, base_id, chain, units, depth + 1u, skip_used,
                            next_skip, (u8)(has_goal | s->cgoal[uid]),
                            emit_budget, try_budget);
      fol_clause_free(next);
      if (stop) {
        return 1u;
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

static void cnf_gen_urr(CnfState *s, u32 given_id) {
  if (s->urr_mode == 0u || !s->idx_on || s->status != ATP_RUNNING) return;
  FolClause *g = s->clauses[given_id];
  if (g == NULL) return;
  u32 n_before = s->n;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32 emit_budget = CNF_URR_EMIT_BUDGET;
  u32 try_budget = CNF_URR_TRY_BUDGET;
  FolClause *chain[CNF_URR_MAX_LITS + 2u];
  u32 units[CNF_URR_MAX_LITS + 2u];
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
        if (s->sos_on && !s->cgoal[given_id] && !s->cgoal[uid]) continue;
        if (cnf_urr_arg0_clash(g->lits[0].atom, uc->lits[0].atom)) continue;
        try_budget--;
        FolClause *ec = fol_resolve(g, 0u, uc, 0u);
        if (ec != NULL) {
          cnf_empty_derived(s, ec, FOL_INF_RESOLVE, given_id, uid);
          if (s->status != ATP_RUNNING) break;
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
          if (cnf_urr_arg0_clash(ac->lits[li].atom, g->lits[0].atom)) continue;
          try_budget--;
          FolClause *step1 = fol_resolve(ac, li, g, 0u);
          if (step1 == NULL) continue;
          fol_clause_canon_vars(step1);
          chain[0] = ac;
          chain[1] = step1;
          units[0] = given_id;
          u8 stop = cnf_urr_dfs(s, aid, chain, units, 1u, ec_only, ~0u,
                                (u8)(s->cgoal[aid] | s->cgoal[given_id]),
                                &emit_budget, &try_budget);
          fol_clause_free(step1);
          if (stop) break;
        }
      }
    }
  }
  cnf_reclaim_consider(s, n_before, mark, gc_snap, kbo_snap);
}

// Interpreted arithmetic (src/fol/arith.c) on an input clause, which
// reached the given loop without cnf_consider: retire it for its
// simplification.  An input that arithmetic makes true stays: the
// theory facts (int_sum(int_m1,int_1) = int_0) are the rewrite rules
// that instantiate a variable under an operation (int_sum(X,int_1)).
static u8 cnf_arith_given(CnfState *s, u32 id) {
  if (!fol_arith_on() || s->trace[id].rule != FOL_INF_INPUT) {
    return 0u;
  }
  u8 taut = 0u;
  FolInference rule = FOL_INF_EVAL;
  FolClause *d = fol_arith_simplify(s->clauses[id], &taut);
  if (taut) {
    return 0u;
  }
  if (d == NULL) {
    d = fol_arith_gve(s->clauses[id]);
    rule = FOL_INF_GVE;
  }
  if (d == NULL) {
    return 0u;
  }
  if (fol_is_tautology(d)) {
    fol_clause_free(d);
    return 0u;
  }
  cnf_retire(s, id);
  cnf_consider(s, d, rule, id, FOL_NO_PARENT);
  return 1u;
}

// One Otter-style given-clause step.
// Vampire's generating inferences in Vampire's order (THVM_FOL_VGEN).
#include "vgen.c"

fn AtpStatus cnf_step(CnfState *s) {
  if (s == NULL) return ATP_ABORTED;
  if (s->status != ATP_RUNNING) return s->status;
  if (s->step >= s->step_cap) {
    s->status = ATP_ABORTED;
    return s->status;
  }
  if (s->vav_on && s->vav_dirty) {
    cnf_vav_recompute(s);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }

  if (s->vgen != NULL && !s->vgen->entered) {
    cnf_vgen_entry(s);
    if (s->status != ATP_RUNNING) {
      return s->status;
    }
  }
  u32 given_id = cnf_pop_passive(s);
  if (given_id == ~0u) {
    // LRS discarded passive clauses: a drained queue is then a
    // resource artifact, NOT a saturation of the input -- report the
    // bounded-abort status so no caller (the FOF pre-pass SInE
    // saturated-cone retry, any Satisfiable claim) misreads it.
    s->status = (s->lrs_on && s->lrs_dropped > 0u) ? ATP_ABORTED
                                                   : ATP_QUEUE_EMPTY;
    return s->status;
  }
  if (cnf_arith_given(s, given_id)) {
    s->step++;
    cnf_flush_deferred(s);
    return s->status;
  }

  if (s->discount) {
    // Discount: the given meets the active set only now -- forward-demodulate
    // against active unit equalities that arrived while it sat in passive,
    // drop if subsumed, simplify via FSR, then backward-simplify active.
    if ((s->vgen != NULL && !s->avatar_on) ? cnf_vgen_select(s, given_id)
                                           : cnf_discount_pop_demod(s, &given_id)) {
      s->step++;
      cnf_flush_deferred(s);
      return s->status;
    }
    if (s->fgj_on && cnf_fgj_tautology(s, s->clauses[given_id], s->cassume[given_id])) {
      cnf_retire(s, given_id);
      s->step++;
      cnf_flush_deferred(s);
      return s->status;
    }
    if (s->der && cnf_der_stored(s, &given_id, 1u)) {
      s->step++;
      cnf_flush_deferred(s);
      return s->status;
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
        s->step++;
        cnf_flush_deferred(s);
        return s->status;
      }
      if (cnf_park_by(s, given_id, sub_by)) {
        s->step++;
        cnf_flush_deferred(s);
        return s->status;
      }
    }
  }
  if (s->fsr && cnf_forward_subresolve(s, &given_id)) {
    s->step++;
    cnf_flush_deferred(s);
    return s->status;
  }
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return s->status;
  }
  if (s->avatar_on && s->sac) {
    i32 sp = cnf_try_split(s, s->clauses[given_id], s->trace[given_id].rule,
                           FOL_NO_PARENT, FOL_NO_PARENT, s->cgoal[given_id],
                           (i32)given_id, 0u);
    if (sp == -2) {
      sp = cnf_vav_nonsplit(s, s->clauses[given_id], s->trace[given_id].rule,
                            FOL_NO_PARENT, FOL_NO_PARENT, s->cgoal[given_id],
                            (i32)given_id);
    }
    if (sp >= 0) {
      s->step++;
      cnf_flush_deferred(s);
      return s->status;
    }
  }
  if (s->avatar_on && !s->vav_on && cnf_avatar_unit_link(s, given_id)) {
    s->step++;
    cnf_flush_deferred(s);
    return s->status;
  }
  if (s->discount) {
    cnf_idx_sub_insert(s, given_id);
    if (!s->bs_off) cnf_backward_subsume(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
    if (s->bsr) {
      cnf_backward_subresolve(s, given_id);
      if (s->status != ATP_RUNNING) return s->status;
    }
    cnf_backward_demod(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
    if (s->avatar_on && (s->cstale[given_id] || (!cnf_is_active(s, given_id) && cnf_park(s, given_id)))) {
      s->step++;
      cnf_flush_deferred(s);
      return s->status;
    }
  }

  if (cnf_activate_clause(s, given_id) != ATP_RUNNING) {
    return s->status;
  }
  if (fol_arith_on()) {
    cnf_arith_theory(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
  }
  if (s->urr_mode > 0u) {
    cnf_gen_urr(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
  }
  if (s->vgen != NULL && s->vgen->gen) {
    cnf_vgen_generate(s, given_id);
    if (s->status != ATP_RUNNING) return s->status;
    s->step++;
    cnf_flush_deferred(s);
    return s->status;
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
    s->step++;
    cnf_flush_deferred(s);
    return s->status;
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

  s->step++;
  cnf_flush_deferred(s);
  return s->status;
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

// A clause parked by clause b's conditional simplification (subsumed,
// rewritten or cut) is redundant in the final branch when b belongs to the
// final saturated set (cnf_final_covered).
static u8 cnf_parked_redundant(const CnfState *s, u32 id) {
  u32 budget = 256u;
  return s->cstale[id] && s->cpark_by[id] != ~0u && cnf_final_covered(s, s->cpark_by[id], &budget);
}

// An empty passive set certifies the clauses given to the state
// satisfiable (Bachmair and Ganzinger's saturation theorem; with AVATAR,
// Voronkov CAV 2014 Theorem 2) only when every inference the calculus
// needs ran and every deletion was a redundancy: a KBO attached (total
// on ground terms), a selection that picks negative literals only (or
// none), no incomplete restriction (SOS, disabled binary resolution,
// reversed polarity, LRS drop, or lost clause), and the literal ordering
// the theorem is proved for: not Vampire's (vq_lit), which puts a negative
// literal below its complement and compares equations blind to their
// signs.  Under AVATAR, the final
// guard model must additionally satisfy every recorded split and
// refutation clause with no unknown CDCL solve, no missing TRUE component,
// no active clause left parked, and every live active clause processed,
// except a clause made redundant by the final set (cnf_parked_redundant).
// docs/ATP/saturation.md and docs/ATP/avatar.md have the argument.
fn u8 cnf_saturation_complete(const CnfState *s) {
  if (s == NULL || s->status != ATP_QUEUE_EMPTY || g_fol_lost != 0u) {
    return 0u;
  }
  if (s->cnf_rpo != NULL || s->cnf_wpo != NULL || s->fgj_on != 0u) {
    return 0u;
  }
  if (s->cnf_lpo != NULL) {
    if (!s->cnf_lpo->total) {
      return 0u;
    }
  } else if (s->cnf_kbo == NULL) {
    return 0u;
  }
  if (s->cnf_select != CNF_SELECT_NONE &&
      s->cnf_select != CNF_SELECT_NEGATIVE &&
      s->cnf_select != CNF_SELECT_NEG_LARGEST &&
      s->cnf_select != CNF_SELECT_NEG_EQ_LARGEST &&
      s->cnf_select != CNF_SELECT_MAXIMAL_NEG &&
      s->cnf_select != CNF_SELECT_ALL_NEG_LARGEST &&
      s->cnf_select != CNF_SELECT_VAMP_10 &&
      s->cnf_select != CNF_SELECT_VAMP_2) {
    return 0u;
  }
  if (s->sos_on || s->no_br || s->rev_pol || s->lrs_dropped != 0u || s->vq_lit) {
    return 0u;
  }
  if (!s->avatar_on) {
    return s->n_parked == 0u;
  }
  if (s->n_sat_unknown != 0u) {
    return 0u;
  }
  for (u32 g = 0u; g < s->n_guards; g++) {
    if (s->model[g] != 0u && s->guard_comp[g] == ~0u) {
      return 0u;
    }
  }
  for (u32 e = 0u; e < s->n_split; e++) {
    if (cnf_aset_all_true(s, s->split_neg[e]) &&
        !cnf_aset_any_true(s, s->split_pos[e])) {
      return 0u;
    }
  }
  for (u32 r = 0u; r < s->n_refut; r++) {
    if (cnf_aset_all_true(s, s->refut_mask[r])) {
      return 0u;
    }
  }
  for (u32 i = 0u; i < s->n_parked; i++) {
    u32 id = s->parked[i];
    if (s->clauses[id] != NULL && cnf_aset_all_true(s, s->cassume[id]) &&
        !cnf_parked_redundant(s, id)) {
      return 0u;
    }
  }
  for (u32 id = 0u; id < s->n; id++) {
    if (s->clauses[id] != NULL && cnf_aset_all_true(s, s->cassume[id]) &&
        s->cpicked[id] == 0u && !cnf_parked_redundant(s, id)) {
      return 0u;
    }
  }
  return 1u;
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
        fputc('(', out);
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
  if (s->cassume[id] != 0u) {
    u32 ng;
    const u32 *g = cnf_aset_list(s, s->cassume[id], &ng);
    fputs(" <- (", out);
    for (u32 i = 0; i < ng; i++) {
      fprintf(out, "%s%u", i > 0u ? "," : "", g[i]);
    }
    fputc(')', out);
  }
  const FolTrace *t = &s->trace[id];
  fprintf(out, " [%s", cnf_rule_name(t->rule));
  if (t->parent_a != FOL_NO_PARENT) {
    fprintf(out, " %u", t->parent_a);
  }
  if (t->parent_b != FOL_NO_PARENT) {
    fprintf(out, ",%u", t->parent_b);
  }
  fprintf(out, "] {id:%u,step:%u,nSel:%u,w:%u,a:%u,pri:%u,goal:%u}\n", id, s->step, nsel,
          s->cweight[id], s->cage[id], s->cpri[id], s->cgoal[id]);
}

// THVM_FOL_TRACE_NEW=1: one line per conclusion as it enters forward
// simplification, the counterpart of Vampire's --show_new.
static int g_cnf_trace_new = -1;
static void cnf_trace_new(const CnfState *s, const FolClause *c, FolInference rule,
                          u32 parent_a, u32 parent_b) {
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
    case FOL_INF_SPLIT:     return "split";
    case FOL_INF_EVAL:      return "evaluation";
    case FOL_INF_GVE:       return "gve";
    case FOL_INF_ARITH:     return "arithmetic";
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
  const FolClause *c = s->clauses[id];
  if (c == NULL) {
    fprintf(out, "c%u: <freed>\n", id);
    return;
  }
  const FolTrace *t = &s->trace[id];
  fprintf(out, "c%u: %s", id, cnf_rule_name(t->rule));
  if (t->parent_a != FOL_NO_PARENT) {
    fprintf(out, " [c%u", t->parent_a);
    if (t->parent_b != FOL_NO_PARENT) fprintf(out, ", c%u", t->parent_b);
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
