// First-order clause representation + binary resolution.
//
// thvm's existing equational layer (src/atp/, src/cp/) is unit-
// equational: every axiom and conjecture is a single equation
// `lhs = rhs`.  Full first-order clausal reasoning (Vampire/E-class)
// generalises this:
//   * a literal is a signed atom: ±P(t_1..t_n) or ±(s = t)
//   * a clause is a disjunction of literals: L_1 v L_2 v ... v L_n
//   * the empty clause (n_lits == 0) is `false` and witnesses
//     unsatisfiability
//
// This module is the foundation: types + binary resolution + a few
// structural helpers.  Saturation (subsumption, paramodulation,
// selection function, redundancy) layers on in subsequent ticks.

#define FOL_RENAME_OFFSET (FOL_MAX_VAR / 2u)

// Unification and matching over the clausal engine's variable range.
fn u8 fol_unify(Term s, Term t, FolSubst *b) {
  return thvm_unify_n(s, t, b->bindings, FOL_MAX_VAR);
}
fn Term fol_unify_apply(Term t, const FolSubst *b) {
  return thvm_unify_apply_n(t, b->bindings, FOL_MAX_VAR);
}
fn u8 fol_match(Term pattern, Term t, FolSubst *b) {
  return thvm_match_n(pattern, t, b->bindings, FOL_MAX_VAR);
}
fn Term fol_subst_apply(Term t, const FolSubst *b) {
  return thvm_subst_apply_n(t, b->bindings, FOL_MAX_VAR);
}
// Literal indices in the saturation engine fit in one byte.
#define FOL_MAX_LITS 255u
#define FOL_WIDE_LITS 64u
static u32 g_fol_lit_limit = FOL_WIDE_LITS;

// Clauses the layer could not represent: a clause or conclusion past
// FOL_MAX_LITS, a failed allocation, a position or variable past the
// walkers' bounds (sat.c, vgen.c), a key past the substitution trees'
// (vtree.c).  Each is a clause some caller silently goes
// without, so a saturation certifies nothing once this moved
// (cnf_saturation_complete). Speculative work and isolated solves restore it.

// Reasons for loss in the lane trace (THVM_TPTP_TRACE): a clause past
// FOL_MAX_LITS, one past the variable
// range, a failed allocation, a position past a walker's depth bound, a
// key past the substitution trees' bounds (vtree.c), a conclusion past
// the generation walkers' bounds (vgen.c), a nonredundant simplification, or
// a term of unknown sort left unrewritten (fol_sort_rewrites).
typedef enum {
  FOL_LOST_LITS, FOL_LOST_VARS, FOL_LOST_ALLOC, FOL_LOST_DEPTH,
  FOL_LOST_VTREE, FOL_LOST_VGEN, FOL_LOST_REDUNDANCY, FOL_LOST_SORT, FOL_LOST_NWHY
} FolLostWhy;

typedef struct {
  u64 total;
  u64 by_reason[FOL_LOST_NWHY];
} FolLoss;
static FolLoss g_fol_loss;

fn void fol_lost(FolLostWhy why) {
  g_fol_loss.total++;
  g_fol_loss.by_reason[why]++;
}

// Allocate a fresh clause with `n_lits` literals (caller fills them).
// Returns a heap-owned Clause*; release with fol_clause_free.
fn FolClause *fol_clause_new(u32 n_lits) {
  if (n_lits > g_fol_lit_limit) {
    fol_lost(FOL_LOST_LITS);
    return NULL;
  }
  FolClause *c = (FolClause *)calloc(1, sizeof(FolClause));
  if (c == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return NULL;
  }
  if (n_lits == 0u) {
    c->lits = NULL;
    c->n_lits = 0u;
    return c;
  }
  c->lits = (FolLit *)calloc(n_lits, sizeof(FolLit));
  if (c->lits == NULL) {
    free(c);
    fol_lost(FOL_LOST_ALLOC);
    return NULL;
  }
  c->n_lits = n_lits;
  return c;
}

fn void fol_clause_free(FolClause *c) {
  if (c == NULL) return;
  free(c->lits);
  free(c);
}

// Structural-equal modulo literal order: clauses are multisets of
// signed atoms.  O(n^2) marker-based match -- callers don't store
// astronomic numbers of literals per clause.
fn u8 fol_clause_eq(const FolClause *a, const FolClause *b) {
  if (a == NULL || b == NULL) return (a == b) ? 1u : 0u;
  if (a->n_lits != b->n_lits) return 0u;
  if (a->n_lits == 0u) return 1u;
  u8 used[FOL_MAX_LITS] = {0};
  for (u32 i = 0; i < a->n_lits; i++) {
    u8 found = 0u;
    for (u32 j = 0; j < b->n_lits; j++) {
      if (used[j]) continue;
      if (a->lits[i].sign != b->lits[j].sign) continue;
      if (!kbo_eq(a->lits[i].atom, b->lits[j].atom)) continue;
      used[j] = 1u;
      found = 1u;
      break;
    }
    if (!found) return 0u;
  }
  return 1u;
}

// Rename every FVR id in `t` shifted by `offset`.  Reuses
// thvm_rename_vars from src/unify/_.c -- same semantics: a no-op for
// closed terms.
static Term fol_rename_term(Term t, u32 offset) {
  return thvm_rename_vars(t, offset);
}

// Canonically renumber a clause's variables to a dense [0, k), all
// literals SHARING one numbering (a variable spanning literals stays
// one variable).  Alpha-renaming via the same nv_rewrite walk the
// equational layer uses (src/unify/_.c).
//
// Every binary inference renames its second premise's variables up
// by FOL_RENAME_OFFSET; unbound renamed variables SURVIVE into the
// conclusion.  Without canonization a stored clause carries ids in
// [OFFSET, 2*OFFSET), the NEXT inference renames those past
// FOL_MAX_VAR where the matcher treats them as unmatchable
// constants -- and unification against an id that happens to equal a
// freshly-renamed premise variable CAPTURES it.  Both silently lose
// inferences the calculus needs (PUZ001+1 spuriously saturated).
// Canonizing every clause at store time keeps all ids far below the
// cliff and makes alpha-equivalent clauses byte-comparable for
// subsumption.
fn void fol_clause_canon_vars(FolClause *c) {
  if (c == NULL) return;
  NvMap m;
  m.n = 0;
  for (u32 i = 0; i < c->n_lits; i++) {
    c->lits[i].atom = nv_rewrite(c->lits[i].atom, &m);
  }
}

// Binary resolution:
//   Given clauses C1 and C2 with literals L_i in C1 and L_j in C2 of
//   opposite signs, and atoms that unify with mgu σ, the resolvent is
//   σ(C1 \ {L_i}) ∪ σ(C2 \ {L_j}).
//
// Variables of C2 are renamed by FOL_RENAME_OFFSET before the unify
// so two clauses with shared variable names don't collide.  Returns a
// freshly-allocated FolClause* on success, NULL when:
//   * sign mismatch fails (same sign -- not a complementary pair),
//   * atoms don't unify,
//   * the combined literal count exceeds the lane's limit,
//   * allocation fails.
//
// The caller owns the returned clause and must fol_clause_free it.
fn FolClause *fol_resolve(const FolClause *c1, u32 i,
                          const FolClause *c2, u32 j) {
  if (c1 == NULL || c2 == NULL) return NULL;
  if (i >= c1->n_lits || j >= c2->n_lits) return NULL;
  // Resolvent requires complementary polarity.
  if (c1->lits[i].sign == c2->lits[j].sign) return NULL;
  // Both atoms must unify (after renaming c2's variables apart).
  Term atom2_renamed = fol_rename_term(c2->lits[j].atom, FOL_RENAME_OFFSET);
  FolSubst subst = {{0}};
  if (!fol_unify(c1->lits[i].atom, atom2_renamed, &subst)) return NULL;

  u32 out_n = (c1->n_lits - 1u) + (c2->n_lits - 1u);
  if (out_n > g_fol_lit_limit) {
    fol_lost(FOL_LOST_LITS);
    return NULL;
  }

  FolClause *r = fol_clause_new(out_n);
  if (r == NULL) return NULL;
  u32 idx = 0u;
  for (u32 k = 0; k < c1->n_lits; k++) {
    if (k == i) continue;
    r->lits[idx].atom = fol_unify_apply(c1->lits[k].atom, &subst);
    r->lits[idx].sign = c1->lits[k].sign;
    idx++;
  }
  for (u32 k = 0; k < c2->n_lits; k++) {
    if (k == j) continue;
    Term renamed = fol_rename_term(c2->lits[k].atom, FOL_RENAME_OFFSET);
    r->lits[idx].atom = fol_unify_apply(renamed, &subst);
    r->lits[idx].sign = c2->lits[k].sign;
    idx++;
  }
  return r;
}

// Factoring (positive form): if two same-polarity literals in C have
// unifiable atoms, the factor is σ(C with one of them dropped).  Used
// to derive shorter clauses that may close more easily.  Returns NULL
// when atoms don't unify or signs differ.
fn FolClause *fol_factor(const FolClause *c, u32 i, u32 j) {
  if (c == NULL) return NULL;
  if (i >= c->n_lits || j >= c->n_lits || i == j) return NULL;
  if (c->lits[i].sign != c->lits[j].sign) return NULL;
  FolSubst subst = {{0}};
  if (!fol_unify(c->lits[i].atom, c->lits[j].atom, &subst)) return NULL;

  FolClause *r = fol_clause_new(c->n_lits - 1u);
  if (r == NULL) return NULL;
  u32 idx = 0u;
  for (u32 k = 0; k < c->n_lits; k++) {
    if (k == j) continue;
    r->lits[idx].atom = fol_unify_apply(c->lits[k].atom, &subst);
    r->lits[idx].sign = c->lits[k].sign;
    idx++;
  }
  return r;
}

// Convenience: a clause is the empty clause `□` (FALSE) iff it has
// zero literals.  This is the saturation success witness.
fn u8 fol_clause_is_empty(const FolClause *c) {
  return (c != NULL && c->n_lits == 0u) ? 1u : 0u;
}

// === paramodulation ==================================================
//
// Given clauses
//   C1 = (s = t) v R1    (`eq_idx` points at a positive equality literal)
//   C2 = L[u]    v R2    (`target_idx` points at any literal; the position
//                         `path` walks into that literal's atom to `u`)
// with mgu σ of s and u, the paramodulant is
//   σ( R1 v L[t] v R2 )
//
// Variables of C2 are renamed apart by FOL_RENAME_OFFSET before the
// unify so the two clauses' free variables don't collide.  `swap`
// selects the orientation of the equality (0: use s -> t, 1: use t -> s)
// -- standard paramodulation explores both.  Returns a fresh
// heap-allocated clause on success, NULL on failure (sign / shape /
// unify / cap / alloc / position-into-variable).
//
// Equality predicate is identified by the FOL_LAB_EQ label
// (= 0 by convention; callers wrap (s = t) atoms as CTR(FOL_LAB_EQ,
// [s, t]).  Reuses cp_subterm_at + cp_replace_at from src/cp for
// position handling.
#define FOL_LAB_EQ 0u

// Many-sorted equality (monomorphic typed input, --tff-guards=2): the
// contiguous labels [g_fol_tyeq_lo, g_fol_tyeq_hi) are the equality
// predicates of the uninterpreted sorts, and FOL_LAB_EQ is that of the
// arithmetic ones.  g_fol_head_sort maps a function label to 1 + the
// equality of its result sort, 0 where that is unknown.  Unifying two
// arguments of one symbol, or two sides of one equality, always pairs
// equal sorts, so clauses stay well-sorted as long as a bare variable side
// only rewrites terms of its own sort (fol_sort_rewrites).
// Default [0, 0) adds zero work for untyped runs.
#define FOL_SORT_UNKNOWN (~0u)
static u32  g_fol_tyeq_lo       = 0u;
static u32  g_fol_tyeq_hi       = 0u;
static u32 *g_fol_head_sort     = NULL;
static u32  g_fol_head_sort_cap = 0u;
static u64 *g_fol_num_sorts     = NULL;   // fol_set_number_sorts

fn void fol_set_tyeq_range(u32 lo, u32 hi) {
  g_fol_tyeq_lo = lo;
  g_fol_tyeq_hi = hi;
  if (g_fol_head_sort != NULL) {
    memset(g_fol_head_sort, 0, (size_t)g_fol_head_sort_cap * sizeof *g_fol_head_sort);
    memset(g_fol_num_sorts, 0, (size_t)g_fol_head_sort_cap * sizeof *g_fol_num_sorts);
  }
}

fn u8 fol_sorted(void) {
  return g_fol_tyeq_hi > g_fol_tyeq_lo;
}

static u8 fol_sort_room(u32 lab) {
  if (lab < g_fol_head_sort_cap) {
    return 1u;
  }
  u32 cap = (g_fol_head_sort_cap == 0u) ? 1024u : g_fol_head_sort_cap;
  while (cap <= lab) {
    cap *= 2u;
  }
  u32 *ns = (u32 *)fol_scratch_realloc(g_fol_head_sort, (size_t)cap * sizeof *ns);
  if (ns == NULL) {
    return 0u;
  }
  g_fol_head_sort = ns;
  u64 *na = (u64 *)fol_scratch_realloc(g_fol_num_sorts, (size_t)cap * sizeof *na);
  if (na == NULL) {
    return 0u;
  }
  g_fol_num_sorts = na;
  memset(ns + g_fol_head_sort_cap, 0, (size_t)(cap - g_fol_head_sort_cap) * sizeof *ns);
  memset(na + g_fol_head_sort_cap, 0, (size_t)(cap - g_fol_head_sort_cap) * sizeof *na);
  g_fol_head_sort_cap = cap;
  return 1u;
}

// eq_lab FOL_SORT_UNKNOWN forgets lab's sort and its arguments: a freed label
// may come back for a symbol of another one.
fn void fol_set_head_sort(u32 lab, u32 eq_lab) {
  if (eq_lab == FOL_SORT_UNKNOWN ? lab >= g_fol_head_sort_cap : !fol_sort_room(lab)) {
    return;
  }
  g_fol_head_sort[lab] = eq_lab + 1u;
  if (eq_lab == FOL_SORT_UNKNOWN) {
    g_fol_num_sorts[lab] = 0u;
  }
}

fn void fol_set_number_sorts(u32 lab, u64 sorts) {
  if (fol_sort_room(lab)) {
    g_fol_num_sorts[lab] = sorts;
  }
}

static u64 fol_number_sorts(u32 lab) {
  return lab < g_fol_head_sort_cap ? g_fol_num_sorts[lab] : 0u;
}

// The equality of the sort of a term headed by lab, or FOL_SORT_UNKNOWN.
fn u32 fol_head_sort(u32 lab) {
  if (lab < g_fol_head_sort_cap && g_fol_head_sort[lab] != 0u) {
    return g_fol_head_sort[lab] - 1u;
  }
  return fol_arith_symbol(lab) ? FOL_LAB_EQ : FOL_SORT_UNKNOWN;
}

// May side, a side of an equation of label eq_lab, rewrite the non-variable
// term sub?
fn u8 fol_sort_rewrites(Term side, u32 eq_lab, Term sub) {
  if (!fol_sorted() || term_tag(side) != TAG_FVR) {
    return 1u;
  }
  u32 sort = fol_head_sort(term_ext(sub));
  if (sort == FOL_SORT_UNKNOWN) {
    fol_lost(FOL_LOST_SORT);
  }
  return sort == eq_lab;
}

fn u8 fol_label_is_eq(u32 lab) {
  return (lab == FOL_LAB_EQ ||
          (lab >= g_fol_tyeq_lo && lab < g_fol_tyeq_hi)) ? 1u : 0u;
}

fn u8 fol_atom_is_eq(Term atom) {
  return (term_tag(atom) == TAG_CTR
          && term_ctr_n(atom) == 2u
          && fol_label_is_eq(term_ext(atom))) ? 1u : 0u;
}

typedef struct {
  KboCmp     (*cmp)(const void *ctx, Term a, Term b);
  const void *ctx;
  u8          into_eq;
} FolOrd;

static FolClause *fol_paramodulate_site(const FolClause *eq_clause, u32 eq_idx, u8 swap,
                                        const FolClause *target, u32 target_idx,
                                        const u32 *path, u32 path_len, const FolOrd *ord,
                                        Term sub, u8 ground) {
  if (eq_clause == NULL || target == NULL) return NULL;
  if (eq_idx >= eq_clause->n_lits) return NULL;
  if (target_idx >= target->n_lits) return NULL;
  if (eq_clause->lits[eq_idx].sign != 0u) return NULL;
  Term eq_atom = eq_clause->lits[eq_idx].atom;
  if (!fol_atom_is_eq(eq_atom)) return NULL;

  Term s = term_ctr_at(eq_atom, swap ? 1u : 0u);
  Term t = term_ctr_at(eq_atom, swap ? 0u : 1u);

  // SOUNDNESS (CAT015-3 false refutation): path_len == 0 addresses the
  // WHOLE ATOM: "rewriting" a predicate atom to a term manufactures a
  // variable-as-literal clause (~X0), which then resolves with anything.
  // Atoms are not terms; paramodulation positions must be proper subterms.
  // Paramodulation FROM a variable side (s = X in X = t) into a non-variable
  // proper subterm u IS required for superposition completeness (e.g. unit
  // domain collapse X = c in SWB031+2), gated by the ordering check below.
  if (path_len == 0u) return NULL;

  // A failed pivot does not need the rest of the target atom.
  Term target_atom = target->lits[target_idx].atom;
  if (!sub) {
    sub = cp_subterm_at(target_atom, path, path_len);
  }
  if (!sub || term_tag(sub) == TAG_FVR || !fol_sort_rewrites(s, term_ext(eq_atom), sub)) {
    return NULL;
  }
  u32 offset = ground ? 0u : FOL_RENAME_OFFSET;
  Term u = thvm_rename_vars(sub, offset);
  FolSubst subst = {{0}};
  if (!fol_unify(s, u, &subst)) {
    return NULL;
  }
  Term target_atom_renamed = thvm_rename_vars(target_atom, offset);

  if (ord != NULL) {
    Term ss = fol_unify_apply(s, &subst);
    KboCmp c = ord->cmp(ord->ctx, ss, fol_unify_apply(t, &subst));
    if (c == KBO_LT || c == KBO_EQ) {
      return NULL;
    }
    if (ord->into_eq && fol_atom_is_eq(target_atom_renamed)) {
      Term side  = term_ctr_at(target_atom_renamed, path[0]);
      Term other = term_ctr_at(target_atom_renamed, 1u - path[0]);
      c = ord->cmp(ord->ctx, fol_unify_apply(side, &subst),
                   fol_unify_apply(other, &subst));
      if (c == KBO_LT) {
        return NULL;
      }
    }
  }

  Term replaced_atom = cp_replace_at(target_atom_renamed, path, path_len, t);
  Term new_atom     = fol_unify_apply(replaced_atom, &subst);

  u32 out_n = (eq_clause->n_lits - 1u) + target->n_lits;
  if (out_n > g_fol_lit_limit) {
    fol_lost(FOL_LOST_LITS);
    return NULL;
  }

  FolClause *r = fol_clause_new(out_n);
  if (r == NULL) return NULL;
  u32 idx = 0u;
  // R1: lits of eq_clause minus the equality.
  for (u32 k = 0; k < eq_clause->n_lits; k++) {
    if (k == eq_idx) continue;
    r->lits[idx].atom = fol_unify_apply(eq_clause->lits[k].atom, &subst);
    r->lits[idx].sign = eq_clause->lits[k].sign;
    idx++;
  }
  // R2 + L[t]: every target literal, with target_idx replaced.
  for (u32 k = 0; k < target->n_lits; k++) {
    Term ak;
    if (k == target_idx) {
      ak = new_atom;
    } else {
      Term raw = thvm_rename_vars(target->lits[k].atom, offset);
      ak = fol_unify_apply(raw, &subst);
    }
    r->lits[idx].atom = ak;
    r->lits[idx].sign = target->lits[k].sign;
    idx++;
  }
  return r;
}

fn FolClause *fol_paramodulate_ordered(const FolClause *eq_clause, u32 eq_idx,
                                       u8 swap,
                                       const FolClause *target, u32 target_idx,
                                       const u32 *path, u32 path_len,
                                       const FolOrd *ord) {
  return fol_paramodulate_site(eq_clause, eq_idx, swap, target, target_idx,
                               path, path_len, ord, 0, 0u);
}

fn FolClause *fol_paramodulate(const FolClause *eq_clause, u32 eq_idx,
                               u8 swap,
                               const FolClause *target, u32 target_idx,
                               const u32 *path, u32 path_len) {
  return fol_paramodulate_ordered(eq_clause, eq_idx, swap, target, target_idx,
                                   path, path_len, NULL);
}

// === subsumption ====================================================
//
// Clause C1 subsumes clause C2 iff there is a substitution σ
// (mapping C1's free variables) such that σ(C1) is a multiset
// SUBSET of C2 -- i.e. every literal of σ(C1) appears (with matching
// sign + structure) in C2 and each C2 literal is used at most once.
//
// First each C1 literal collects the C2 literals of its sign that it
// matches independently. Following Vampire's MLMatcher
// (Kernel/MLMatcher.cpp:226-250, 562-645), recheck candidates under the
// current bindings and match the most constrained remaining literal
// first. Restore the bindings after every unsuccessful trial.
//
// Only C1 indexes the binding table. A repeated variable compares its
// first target by structural equality, without dereferencing C2 variables.
//
// Complexity is |C1|! worst case. In practice the clauses are small.

// A saturation's armed deadline (sat.c: the pre-pass guard, the wall)
// reaches inside one subsumption test: past it the matcher answers "not
// subsumed" -- which only keeps a clause -- and the step aborts.  A test
// over many literals of one predicate backtracks exponentially (the
// LCL6xx modal pre-pass sat in one for over a minute).  Disarmed
// deadlines never fire.
static u8 g_cnf_late = 0u;
static inline int cnf_late_tick(void);

// `nvars` = number of binding slots the PATTERN can touch (its max
// variable id + 1; canon clauses have dense ids).  Snapshot/restore
// only that prefix -- a full FolSubst copy per literal trial is
// 512 bytes, and ground patterns (fact-heavy problems) need no copy
// at all.
// Subsumption matches an equation either way round while it is nonzero,
// as Vampire's MLMatcher does (Kernel/MLMatcher.cpp, MatchingUtils::match
// on commutative literals): the number of live states under
// THVM_FOL_VGEN (cnf_set_vgen, cnf_vgen_free).
static u32 g_fol_eq_sym = 0u;

static u8 fol_eq_swappable(Term a, Term b) {
  return g_fol_eq_sym && fol_atom_is_eq(a) && fol_atom_is_eq(b) &&
         term_ext(a) == term_ext(b);
}

// Match pattern atom a onto b, b's arguments swapped when swap is set.
static u8 fol_match_atom(Term a, Term b, FolSubst *subst, u8 swap) {
  if (!swap) {
    return fol_match(a, b, subst);
  }
  return fol_match(term_ctr_at(a, 0u), term_ctr_at(b, 1u), subst) &&
         fol_match(term_ctr_at(a, 1u), term_ctr_at(b, 0u), subst);
}

static inline u8 fol_same_head(Term a, Term b) {
  return term_tag(a) != TAG_CTR ||
         (term_tag(b) == TAG_CTR && term_ext(a) == term_ext(b) && term_ctr_n(a) == term_ctr_n(b));
}

// No when the heads of a and b or of their first two arguments differ.
static u8 fol_may_match(Term a, Term b) {
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR) {
    return 1u;
  }
  if (!fol_same_head(a, b)) {
    return fol_eq_swappable(a, b);
  }
  u32 n = term_ctr_n(a);
  if (n == 0u) {
    return 1u;
  }
  Term a0 = term_ctr_at(a, 0u), b0 = term_ctr_at(b, 0u);
  if (n == 1u) {
    return fol_same_head(a0, b0);
  }
  Term a1 = term_ctr_at(a, 1u), b1 = term_ctr_at(b, 1u);
  return (fol_same_head(a0, b0) && fol_same_head(a1, b1)) ||
         (fol_eq_swappable(a, b) && fol_same_head(a0, b1) && fol_same_head(a1, b0));
}

// Does a match b in some orientation, from empty bindings?
static u8 fol_match_atom_any(Term a, Term b, FolSubst *subst, u32 nvars) {
  if (nvars > 0u) memset(subst->bindings, 0, nvars * sizeof(Term));
  if (fol_match(a, b, subst)) {
    return 1u;
  }
  if (!fol_eq_swappable(a, b)) {
    return 0u;
  }
  if (nvars > 0u) memset(subst->bindings, 0, nvars * sizeof(Term));
  return fol_match_atom(a, b, subst, 1u);
}

// Words of a set of literals.
#define FOL_SET_WORDS ((FOL_MAX_LITS + 63u) / 64u)

// The unbound variables of t, by number mod 64: two terms without a common
// bit have none in common.
static u64 fol_open_vars(Term t, const FolSubst *subst) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    return id < FOL_MAX_VAR && subst->bindings[id] == 0 ? 1ull << (id & 63u) : 0ull;
  }
  u64 open = 0ull;
  for (u32 i = 0u; term_tag(t) == TAG_CTR && i < term_ctr_n(t); i++) {
    open |= fol_open_vars(term_ctr_at(t, i), subst);
  }
  return open;
}

// Literal i takes a target of its set, moving the owner of a taken one.
static u8 fol_pair_one(const u64 *sets, u32 words, u32 i, u8 *owner, u64 *seen) {
  for (u32 k = 0u; k < words; k++) {
    for (u64 m = sets[i * words + k] & ~seen[k]; m != 0ull; m = sets[i * words + k] & ~seen[k]) {
      u32 j = k * 64u + (u32)__builtin_ctzll(m);
      seen[k] |= m & -m;
      if (owner[j] == UINT8_MAX || fol_pair_one(sets, words, owner[j], owner, seen)) {
        owner[j] = (u8)i;
        return 1u;
      }
    }
  }
  return 0u;
}

// Whether every literal of left can have a target of its own, sets holding
// words * 64 targets for each (Kuhn's augmenting paths).
static u8 fol_pair_off(const u64 *sets, u32 words, const u64 *left) {
  u8 owner[FOL_SET_WORDS * 64u];
  memset(owner, UINT8_MAX, words * 64u);
  for (u32 k = 0u; k < words; k++) {
    for (u64 m = left[k]; m != 0ull; m &= m - 1ull) {
      u64 seen[FOL_SET_WORDS] = {0ull};
      if (!fol_pair_one(sets, words, k * 64u + (u32)__builtin_ctzll(m), owner, seen)) {
        return 0u;
      }
    }
  }
  return 1u;
}

// What a step of the search over up to 64 targets needs until it branches:
// the targets each literal matches now and its unbound variables.
typedef struct {
  u64 sets[64], open[64];
} FolPairs;

static u8 fol_subsume_rec(const FolClause *c1, const u64 *cand, u64 left,
                          const FolLit *c2_lits, u64 used, FolSubst *subst,
                          u32 nvars, u8 fresh, FolPairs *now) {
  if (left == 0ull) {
    return 1u;
  }
  Term saved[FOL_MAX_VAR];
  size_t bytes = nvars * sizeof(Term);
  if (bytes != 0u) {
    memcpy(saved, subst->bindings, bytes);
  }
  u32 pick = (u32)__builtin_ctzll(left);
  u64 targets = cand[pick] & ~used;
  u32 best = FOL_MAX_LITS + 1u;
  for (u64 rest = left; rest != 0ull && best > 1u; rest &= rest - 1ull) {
    u32 i = (u32)__builtin_ctzll(rest);
    u64 possible = cand[i] & ~used;
    if (!fresh && (left & (left - 1ull)) != 0ull) {
      possible = 0ull;
      for (u64 m = cand[i] & ~used; m != 0ull; m &= m - 1ull) {
        if (cnf_late_tick()) {
          return 0u;
        }
        u32 j = (u32)__builtin_ctzll(m);
        u8 nsw = fol_eq_swappable(c1->lits[i].atom, c2_lits[j].atom) ? 2u : 1u;
        for (u8 sw = 0u; sw < nsw; sw++) {
          u8 ok = fol_match_atom(c1->lits[i].atom, c2_lits[j].atom, subst, sw);
          if (bytes != 0u) {
            memcpy(subst->bindings, saved, bytes);
          }
          if (ok) {
            possible |= 1ull << j;
            break;
          }
        }
      }
    }
    now->sets[i] = possible;
    u32 count = (u32)__builtin_popcountll(possible);
    if (count == 0u) {
      return 0u;
    }
    if (count < best) {
      pick = i;
      targets = possible;
      best = count;
    }
  }
  if (best > 1u && (left & (left - 1ull)) != 0ull) {
    // Literals without a common unbound variable only compete for targets,
    // so the matching decides them. The search branches on the others.
    if (!fol_pair_off(now->sets, 1u, &left)) {
      return 0u;
    }
    u64 once = 0ull, twice = 0ull;
    for (u64 rest = left; rest != 0ull; rest &= rest - 1ull) {
      u32 i = (u32)__builtin_ctzll(rest);
      now->open[i] = fol_open_vars(c1->lits[i].atom, subst);
      twice |= once & now->open[i];
      once |= now->open[i];
    }
    if (twice == 0ull) {
      return 1u;
    }
    best = FOL_MAX_LITS + 1u;
    for (u64 rest = left; rest != 0ull; rest &= rest - 1ull) {
      u32 i = (u32)__builtin_ctzll(rest), count = (u32)__builtin_popcountll(now->sets[i]);
      if ((now->open[i] & twice) != 0ull && count < best) {
        pick = i;
        targets = now->sets[i];
        best = count;
      }
    }
  }
  Term atom = c1->lits[pick].atom;
  left &= ~(1ull << pick);
  for (; targets != 0ull; targets &= targets - 1ull) {
    if (cnf_late_tick()) {
      return 0u;
    }
    u32 j = (u32)__builtin_ctzll(targets);
    u8 nsw = fol_eq_swappable(atom, c2_lits[j].atom) ? 2u : 1u;
    for (u8 sw = 0u; sw < nsw; sw++) {
      if (fol_match_atom(atom, c2_lits[j].atom, subst, sw) &&
          fol_subsume_rec(c1, cand, left, c2_lits, used | (1ull << j),
                          subst, nvars, nvars == 0u, now)) {
        return 1u;
      }
      if (bytes != 0u) {
        memcpy(subst->bindings, saved, bytes);
      }
    }
  }
  return 0u;
}

// The same over targets of more than 64 literals.
typedef struct {
  u64 w[FOL_SET_WORDS];
} FolLitSet;

static inline void fol_set_flip(FolLitSet *s, u32 i) {
  s->w[i >> 6u] ^= 1ull << (i & 63u);
}

// The first member of s from i on that is not in skip, or FOL_MAX_LITS.
static u32 fol_set_next(const FolLitSet *s, const FolLitSet *skip, u32 i) {
  for (u32 k = i >> 6u; k < FOL_SET_WORDS; k++, i = k << 6u) {
    u64 m = (s->w[k] & ~skip->w[k]) >> (i & 63u);
    if (m != 0ull) {
      return i + (u32)__builtin_ctzll(m);
    }
  }
  return FOL_MAX_LITS;
}

static u32 fol_set_count(const FolLitSet *s, const FolLitSet *skip) {
  u32 n = 0u;
  for (u32 k = 0u; k < FOL_SET_WORDS; k++) {
    n += (u32)__builtin_popcountll(s->w[k] & ~skip->w[k]);
  }
  return n;
}

typedef struct {
  FolLitSet sets[FOL_MAX_LITS];
  u64       open[FOL_MAX_LITS];
} FolWidePairs;

static u8 fol_subsume_wide(const FolClause *c1, const FolLitSet *cand, FolLitSet *left,
                           const FolLit *c2_lits, FolLitSet *used, FolSubst *subst, u32 nvars,
                           FolWidePairs *now) {
  static const FolLitSet none = {{0ull}};
  u32 n_left = fol_set_count(left, &none);
  if (n_left == 0u) {
    return 1u;
  }
  Term saved[FOL_MAX_VAR];
  size_t bytes = nvars * sizeof(Term);
  memcpy(saved, subst->bindings, bytes);
  FolLitSet targets = none;
  u32 pick = FOL_MAX_LITS, best = FOL_MAX_LITS + 1u;
  for (u32 i = fol_set_next(left, &none, 0u); i < FOL_MAX_LITS && best > 1u;
       i = fol_set_next(left, &none, i + 1u)) {
    FolLitSet possible = cand[i];
    u32 count = fol_set_count(&cand[i], used);
    for (u32 k = 0u; k < FOL_SET_WORDS; k++) {
      possible.w[k] &= ~used->w[k];
    }
    for (u32 j = fol_set_next(&cand[i], used, 0u); j < FOL_MAX_LITS && count > 1u;
         j = fol_set_next(&cand[i], used, j + 1u)) {
      if (cnf_late_tick()) {
        return 0u;
      }
      u8 ok = fol_match_atom(c1->lits[i].atom, c2_lits[j].atom, subst, 0u);
      memcpy(subst->bindings, saved, bytes);
      if (!ok && fol_eq_swappable(c1->lits[i].atom, c2_lits[j].atom)) {
        ok = fol_match_atom(c1->lits[i].atom, c2_lits[j].atom, subst, 1u);
        memcpy(subst->bindings, saved, bytes);
      }
      if (!ok) {
        fol_set_flip(&possible, j);
      }
    }
    now->sets[i] = possible;
    count = fol_set_count(&possible, &none);
    if (count == 0u) {
      return 0u;
    }
    if (count < best) {
      pick = i;
      targets = possible;
      best = count;
    }
  }
  if (best > 1u && n_left > 1u) {
    if (!fol_pair_off(now->sets[0].w, FOL_SET_WORDS, left->w)) {
      return 0u;
    }
    u64 once = 0ull, twice = 0ull;
    for (u32 i = fol_set_next(left, &none, 0u); i < FOL_MAX_LITS; i = fol_set_next(left, &none, i + 1u)) {
      now->open[i] = fol_open_vars(c1->lits[i].atom, subst);
      twice |= once & now->open[i];
      once |= now->open[i];
    }
    if (twice == 0ull) {
      return 1u;
    }
    best = FOL_MAX_LITS + 1u;
    for (u32 i = fol_set_next(left, &none, 0u); i < FOL_MAX_LITS; i = fol_set_next(left, &none, i + 1u)) {
      u32 count = fol_set_count(&now->sets[i], &none);
      if ((now->open[i] & twice) != 0ull && count < best) {
        pick = i;
        targets = now->sets[i];
        best = count;
      }
    }
  }
  Term atom = c1->lits[pick].atom;
  fol_set_flip(left, pick);
  for (u32 j = fol_set_next(&targets, used, 0u); j < FOL_MAX_LITS; j = fol_set_next(&targets, used, j + 1u)) {
    if (cnf_late_tick()) {
      break;
    }
    u8 nsw = fol_eq_swappable(atom, c2_lits[j].atom) ? 2u : 1u;
    fol_set_flip(used, j);
    for (u8 sw = 0u; sw < nsw; sw++) {
      if (fol_match_atom(atom, c2_lits[j].atom, subst, sw) &&
          fol_subsume_wide(c1, cand, left, c2_lits, used, subst, nvars, now)) {
        return 1u;
      }
      memcpy(subst->bindings, saved, bytes);
    }
    fol_set_flip(used, j);
  }
  fol_set_flip(left, pick);
  return 0u;
}

// The literals of c2 that lit matches: those of its sign in same, the
// others in opposite when given.
static void fol_wide_candidates(FolLit lit, const FolLit *c2, u32 n2, u32 nvars,
                                FolLitSet *same, FolLitSet *opposite) {
  FolSubst subst;
  *same = (FolLitSet){{0ull}};
  if (opposite != NULL) {
    *opposite = *same;
  }
  for (u32 j = 0u; j < n2; j++) {
    FolLitSet *to = lit.sign == c2[j].sign ? same : opposite;
    if (to != NULL && fol_may_match(lit.atom, c2[j].atom) &&
        fol_match_atom_any(lit.atom, c2[j].atom, &subst, nvars)) {
      fol_set_flip(to, j);
    }
  }
}

static u8 fol_subsumes_wide(const FolClause *c1, const FolLit *c2, u32 n2, u32 nvars) {
  FolLitSet cand[FOL_MAX_LITS], used = {{0ull}}, left = used;
  FolSubst  subst;
  FolWidePairs now;
  for (u32 i = 0u; i < c1->n_lits; i++) {
    fol_wide_candidates(c1->lits[i], c2, n2, nvars, &cand[i], NULL);
    if (cnf_late_tick() || fol_set_count(&cand[i], &used) == 0u) {
      return 0u;
    }
    fol_set_flip(&left, i);
  }
  memset(subst.bindings, 0, nvars * sizeof(Term));
  return fol_subsume_wide(c1, cand, &left, c2, &used, &subst, nvars, &now);
}

static u32 fol_subresolve_wide(const FolClause *side, const FolLit *target, u32 n, u32 nvars) {
  static const FolLitSet none = {{0ull}};
  FolLitSet same[FOL_MAX_LITS], opposite[FOL_MAX_LITS], all = none;
  FolSubst  subst;
  FolWidePairs now;
  u32       forced = FOL_MAX_LITS;
  for (u32 i = 0u; i < side->n_lits; i++) {
    fol_wide_candidates(side->lits[i], target, n, nvars, &same[i], &opposite[i]);
    if (cnf_late_tick()) {
      return FOL_MAX_LITS;
    }
    if (fol_set_count(&same[i], &none) == 0u) {
      if (forced != FOL_MAX_LITS || fol_set_count(&opposite[i], &none) == 0u) {
        return FOL_MAX_LITS;
      }
      forced = i;
    }
    fol_set_flip(&all, i);
  }
  for (u32 i = 0u; i < side->n_lits; i++) {
    if (forced != FOL_MAX_LITS && forced != i) {
      continue;
    }
    for (u32 p = fol_set_next(&opposite[i], &none, 0u); p < FOL_MAX_LITS;
         p = fol_set_next(&opposite[i], &none, p + 1u)) {
      u8 nsw = fol_eq_swappable(side->lits[i].atom, target[p].atom) ? 2u : 1u;
      for (u8 sw = 0u; sw < nsw; sw++) {
        FolLitSet left = all, used = none;
        fol_set_flip(&left, i);
        fol_set_flip(&used, p);
        memset(subst.bindings, 0, nvars * sizeof(Term));
        if (cnf_late_tick()) {
          return FOL_MAX_LITS;
        }
        if (fol_match_atom(side->lits[i].atom, target[p].atom, &subst, sw) &&
            fol_subsume_wide(side, same, &left, target, &used, &subst, nvars, &now)) {
          return p;
        }
      }
    }
  }
  return FOL_MAX_LITS;
}

// Max variable id + 1 across the clause (clamped to FOL_MAX_VAR).
// Canon clauses have dense ids, so this equals the distinct-variable
// count.
static u32 fol_term_nvars(Term t) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    return (id >= FOL_MAX_VAR) ? FOL_MAX_VAR : id + 1u;
  }
  if (term_tag(t) != TAG_CTR) return 0u;
  u32 m = 0u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    u32 v = fol_term_nvars(term_ctr_at(t, i));
    if (v > m) m = v;
  }
  return m;
}

fn u32 fol_clause_nvars(const FolClause *c) {
  if (c == NULL) return 0u;
  u32 m = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    u32 v = fol_term_nvars(c->lits[i].atom);
    if (v > m) m = v;
  }
  return m;
}

// The target stays rigid even when its variable numbers overlap C1's.
// `nvars` variant: caller supplies the pattern's variable-slot count
// (fol_clause_nvars, cacheable per stored clause).
fn u8 fol_subsumes_frozen_nv(const FolClause *c1, const FolLit *frozen,
                             u32 n2, u32 nvars) {
  if (c1 == NULL || (frozen == NULL && n2 != 0u)) return 0u;
  if (c1->n_lits > n2) return 0u;
  if (c1->n_lits == 0u) return 1u;   // empty subsumes everything
  if (n2 > g_fol_lit_limit) {
    return 0u;
  }
  FolSubst subst;
  if (nvars > FOL_MAX_VAR) nvars = FOL_MAX_VAR;
  if (n2 > 64u) {
    return fol_subsumes_wide(c1, frozen, n2, nvars);
  }
  u64 cand[64];
  for (u32 i = 0; i < c1->n_lits; i++) {
    Term a = c1->lits[i].atom;
    u64  m = 0ull;
    for (u32 j = 0; j < n2; j++) {
      Term b = frozen[j].atom;
      if (frozen[j].sign != c1->lits[i].sign || !fol_may_match(a, b)) continue;
      if (fol_match_atom_any(a, b, &subst, nvars)) m |= 1ull << j;
    }
    if (m == 0ull) return 0u;
    cand[i] = m;
  }
  if (nvars > 0u) memset(subst.bindings, 0, nvars * sizeof(Term));
  u64 all = c1->n_lits == 64u ? ~0ull : (1ull << c1->n_lits) - 1ull;
  FolPairs now;
  return fol_subsume_rec(c1, cand, all, frozen, 0ull, &subst, nvars, 1u, &now);
}

fn u8 fol_subsumes_frozen(const FolClause *c1, const FolLit *frozen, u32 n2) {
  if (c1 == NULL) return 0u;
  return fol_subsumes_frozen_nv(c1, frozen, n2, fol_clause_nvars(c1));
}

// Find a multiset match with exactly one opposite-polarity pair. Resolving
// that pair leaves only literals already in the target's remainder.
static u32 fol_subresolve_pivot(const FolClause *side, const FolLit *target,
                                u32 n, u32 nvars) {
  if (side->n_lits > n || n > g_fol_lit_limit) {
    return FOL_MAX_LITS;
  }
  if (n > 64u) {
    return fol_subresolve_wide(side, target, n, nvars < FOL_MAX_VAR ? nvars : FOL_MAX_VAR);
  }
  u64 same[64], opposite[64];
  u32 forced = FOL_MAX_LITS;
  FolSubst subst;
  FolPairs now;
  for (u32 i = 0; i < side->n_lits; i++) {
    FolLit lit = side->lits[i];
    Term a = lit.atom;
    same[i] = opposite[i] = 0ull;
    for (u32 j = 0; j < n; j++) {
      Term b = target[j].atom;
      if (!fol_may_match(a, b)) {
        continue;
      }
      if (cnf_late_tick()) {
        return FOL_MAX_LITS;
      }
      if (fol_match_atom_any(a, b, &subst, nvars)) {
        u64 *matches = (lit.sign == target[j].sign) ? same : opposite;
        matches[i] |= 1ull << j;
      }
    }
    if (same[i] == 0ull) {
      if (opposite[i] == 0ull || forced != FOL_MAX_LITS) {
        return FOL_MAX_LITS;
      }
      forced = i;
    }
  }
  u64 all = side->n_lits == 64u ? ~0ull : (1ull << side->n_lits) - 1ull;
  for (u32 i = 0; i < side->n_lits; i++) {
    if ((forced != FOL_MAX_LITS && forced != i) || opposite[i] == 0ull) {
      continue;
    }
    u64 left = all & ~(1ull << i);
    for (u64 m = opposite[i]; m != 0ull; m &= m - 1ull) {
      u32 pivot = (u32)__builtin_ctzll(m);
      if (cnf_late_tick()) {
        return FOL_MAX_LITS;
      }
      u8 nsw = fol_eq_swappable(side->lits[i].atom, target[pivot].atom) ? 2u : 1u;
      for (u8 sw = 0u; sw < nsw; sw++) {
        if (nvars != 0u) {
          memset(subst.bindings, 0, (size_t)nvars * sizeof(Term));
        }
        if (fol_match_atom(side->lits[i].atom, target[pivot].atom, &subst, sw) &&
            fol_subsume_rec(side, same, left, target, 1ull << pivot, &subst, nvars, nvars == 0u, &now)) {
          return pivot;
        }
      }
    }
  }
  return FOL_MAX_LITS;
}

// Freeze `c`'s literals into `out` (size >= c->n_lits): variables
// renamed apart by FOL_RENAME_OFFSET so a matcher treats them as
// constants.
fn void fol_freeze_lits(const FolClause *c, FolLit *out) {
  for (u32 k = 0; k < c->n_lits; k++) {
    out[k].atom = thvm_rename_vars(c->lits[k].atom, FOL_RENAME_OFFSET);
    out[k].sign = c->lits[k].sign;
  }
}

fn u8 fol_subsumes(const FolClause *c1, const FolClause *c2) {
  if (c1 == NULL || c2 == NULL) return 0u;
  if (c1->n_lits > c2->n_lits) return 0u;
  if (c1->n_lits == 0u) return 1u;   // empty subsumes everything
  if (c2->n_lits > g_fol_lit_limit) return 0u;

  return fol_subsumes_frozen(c1, c2->lits, c2->n_lits);
}

// Tautology check: a clause is a tautology iff it contains both a
// positive and a negative occurrence of the same atom.  Cheap O(n^2)
// scan, used by saturation loops to drop derived clauses before they
// enter the passive set.
fn u8 fol_is_tautology(const FolClause *c) {
  if (c == NULL) return 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    for (u32 j = i + 1u; j < c->n_lits; j++) {
      if (c->lits[i].sign == c->lits[j].sign) continue;
      if (kbo_eq(c->lits[i].atom, c->lits[j].atom)) return 1u;
    }
  }
  // Equality-reflexivity tautology: (s = s) positive.
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].sign != 0u) continue;
    if (!fol_atom_is_eq(c->lits[i].atom)) continue;
    Term lhs = term_ctr_at(c->lits[i].atom, 0u);
    Term rhs = term_ctr_at(c->lits[i].atom, 1u);
    if (kbo_eq(lhs, rhs)) return 1u;
  }
  return 0u;
}

// Drop repeated literals in place: the same sign and atom, an equation
// either way round.
// One literal, or one equation read either way.
static u8 fol_lit_same(const FolLit *k, const FolLit *l) {
  if (k->sign != l->sign) {
    return 0u;
  }
  return kbo_eq(k->atom, l->atom) ||
         (fol_atom_is_eq(k->atom) && fol_atom_is_eq(l->atom) &&
          term_ext(k->atom) == term_ext(l->atom) &&
          kbo_eq(term_ctr_at(k->atom, 0u), term_ctr_at(l->atom, 1u)) &&
          kbo_eq(term_ctr_at(k->atom, 1u), term_ctr_at(l->atom, 0u)));
}

static u8 fol_clause_has_dup(const FolClause *c) {
  for (u32 i = 1u; i < c->n_lits; i++) {
    for (u32 j = 0u; j < i; j++) {
      if (fol_lit_same(&c->lits[j], &c->lits[i])) {
        return 1u;
      }
    }
  }
  return 0u;
}

fn void fol_clause_dedup(FolClause *c) {
  if (c == NULL) {
    return;
  }
  u32 n = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    const FolLit *l   = &c->lits[i];
    u8            dup = 0u;
    for (u32 j = 0; j < n && !dup; j++) {
      dup = fol_lit_same(&c->lits[j], l);
    }
    if (!dup) {
      c->lits[n++] = *l;
    }
  }
  c->n_lits = n;
}

// === equality factoring =============================================
//
// Standard (Vampire-style) equality factoring: given a clause
//   C = (s1 = t1) v (s2 = t2) v R          (both positive equalities)
// and σ that unifies s1 and s2, derive
//   σ((s1 = t1) v ¬(t1 = t2) v R)
// dropping the second equality and adding the negative `¬(t1 = t2)`
// witness.  Together with paramodulation + reflex-resolve, this
// completes the equality-inference family.
//
// Returns NULL on:
//   * either literal is not a positive equality,
//   * the equalities don't unify on the chosen side,
//   * literal-cap overflow.
//
// Equality is symmetric, so the calculus factors on either side of
// either literal: `fi` / `fj` pick the side of literal i / j that plays
// s1 / s2 (fol_eq_factor takes both literals as stored).
fn FolClause *fol_eq_factor_sides(const FolClause *c, u32 i, u8 fi,
                                  u32 j, u8 fj) {
  if (c == NULL || i == j) return NULL;
  if (i >= c->n_lits || j >= c->n_lits) return NULL;
  const FolLit *li = &c->lits[i];
  const FolLit *lj = &c->lits[j];
  if (li->sign != 0u || lj->sign != 0u) return NULL;
  if (!fol_atom_is_eq(li->atom) || !fol_atom_is_eq(lj->atom)) return NULL;
  u32 eq_lab = term_ext(li->atom);
  if (term_ext(lj->atom) != eq_lab) return NULL;

  Term s1 = term_ctr_at(li->atom, fi ? 1u : 0u);
  Term t1 = term_ctr_at(li->atom, fi ? 0u : 1u);
  Term s2 = term_ctr_at(lj->atom, fj ? 1u : 0u);
  Term t2 = term_ctr_at(lj->atom, fj ? 0u : 1u);

  FolSubst subst = {{0}};
  if (!fol_unify(s1, s2, &subst)) return NULL;

  Term t1_sub = fol_unify_apply(t1, &subst);
  Term t2_sub = fol_unify_apply(t2, &subst);
  Term s1_sub = fol_unify_apply(s1, &subst);

  // The new clause has same size as c: keeps `i`, drops `j`, and
  // adds the witness ¬(t1 = t2).  Net: -1 + 1 = 0.
  if (c->n_lits > g_fol_lit_limit) return NULL;
  FolClause *r = fol_clause_new(c->n_lits);
  if (r == NULL) return NULL;
  u32 idx = 0u;
  for (u32 k = 0; k < c->n_lits; k++) {
    if (k == j) continue;
    if (k == i) {
      // Rebuild s1 = t1 under σ.
      Term kids[2] = { s1_sub, t1_sub };
      r->lits[idx].atom = term_new_ctr(eq_lab, kids, 2u);
      r->lits[idx].sign = 0u;
    } else {
      r->lits[idx].atom = fol_unify_apply(c->lits[k].atom, &subst);
      r->lits[idx].sign = c->lits[k].sign;
    }
    idx++;
  }
  // Append ¬(t1 = t2)_σ.
  Term kids[2] = { t1_sub, t2_sub };
  r->lits[idx].atom = term_new_ctr(eq_lab, kids, 2u);
  r->lits[idx].sign = 1u;
  return r;
}

fn FolClause *fol_eq_factor(const FolClause *c, u32 i, u32 j) {
  return fol_eq_factor_sides(c, i, 0u, j, 0u);
}

// === reflexivity resolution =========================================
//
// If a clause contains a NEGATIVE equality literal ¬(s = t) and s and
// t unify with mgu σ, the resolvent is σ(C minus that literal).  This
// is the standard reflexivity-resolution inference, sometimes called
// "equality resolution".  Returns NULL when the literal isn't a
// negative equality / atoms don't unify / cap.
fn FolClause *fol_reflex_resolve(const FolClause *c, u32 idx) {
  if (c == NULL || idx >= c->n_lits) return NULL;
  if (c->lits[idx].sign != 1u) return NULL;
  Term atom = c->lits[idx].atom;
  if (!fol_atom_is_eq(atom)) return NULL;

  FolSubst subst = {{0}};
  if (!fol_unify(term_ctr_at(atom, 0u), term_ctr_at(atom, 1u), &subst)) {
    return NULL;
  }
  FolClause *r = fol_clause_new(c->n_lits - 1u);
  if (r == NULL) return NULL;
  u32 j = 0u;
  for (u32 k = 0; k < c->n_lits; k++) {
    if (k == idx) continue;
    r->lits[j].atom = fol_unify_apply(c->lits[k].atom, &subst);
    r->lits[j].sign = c->lits[k].sign;
    j++;
  }
  return r;
}

// === demodulation ===================================================
//
// A unit positive equality clause `[s = t]` can act as an oriented
// rewrite rule.  Demodulation walks every other clause's atoms,
// matches the rule's LHS against any subterm, and replaces with the
// rule's RHS (with the matching σ applied).
//
// Naïve directed-equality demodulation (no ordering check):
//   * `s` is taken as the rule's input, `t` as the output.
//   * No σ(s) > σ(t) check -- callers may give us a non-orientable
//     equation, in which case demodulation may not preserve
//     completeness.  An ordering-aware version is a follow-up that
//     plugs in a KboConfig / LpoConfig / RpoConfig / WpoConfig.
//
// Returns a new clause IF any literal changed; otherwise NULL
// (caller can skip the swap).  Recursive rewrite is bottom-up,
// applying the rule innermost-first (left-to-right at each node).

static Term fol_rewrite_once(Term term, Term s, Term t);

static Term fol_rewrite_at_root(Term term, Term s, Term t) {
  FolSubst subst = {{0}};
  if (fol_match(s, term, &subst)) {
    return fol_subst_apply(t, &subst);
  }
  return term;
}

static Term fol_rewrite_once(Term term, Term s, Term t) {
  // Try root first.
  Term root = fol_rewrite_at_root(term, s, t);
  if (root != term) return root;

  if (term_tag(term) != TAG_CTR) return term;
  u32 n = term_ctr_n(term);
  if (n == 0u) return term;
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term orig = term_ctr_at(term, i);
    kids[i] = fol_rewrite_once(orig, s, t);
    if (kids[i] != orig) changed = 1u;
  }
  Term r = changed ? term_new_ctr(term_ext(term), kids, n) : term;
  term_kids_release(kids, stk);
  return r;
}

// Apply the rewrite `s -> t` to a single literal's atom.  Returns
// the new atom (== old atom if no rewrite fired).
fn Term fol_demodulate_atom(Term s, Term t, Term atom) {
  return fol_rewrite_once(atom, s, t);
}

// Apply `eq_clause`'s positive equality as a rewrite rule to every
// literal of `target`.  Returns a fresh clause if anything rewrote,
// NULL otherwise.  Caller owns the result.
//
// Variables: the RULE's free variables are renamed apart by
// FOL_RENAME_OFFSET (not the target's).  thvm_match binds only the
// PATTERN-side variables, so renaming the rule's s/t makes its vars
// distinct from the target's; the substitution lands in the
// rule-renamed-var range and gets eliminated when applied to t.
// Target variables stay in their original IDs and remain consistent
// across the resulting clause's literals.
fn FolClause *fol_demodulate(const FolClause *eq_clause, const FolClause *target) {
  if (eq_clause == NULL || target == NULL) return NULL;
  if (eq_clause->n_lits != 1u) return NULL;
  if (eq_clause->lits[0].sign != 0u) return NULL;
  Term eq_atom = eq_clause->lits[0].atom;
  if (!fol_atom_is_eq(eq_atom)) return NULL;
  Term s_raw = term_ctr_at(eq_atom, 0u);
  Term t_raw = term_ctr_at(eq_atom, 1u);
  Term s = thvm_rename_vars(s_raw, FOL_RENAME_OFFSET);
  Term t = thvm_rename_vars(t_raw, FOL_RENAME_OFFSET);

  u32 n = target->n_lits;
  u8 any_change = 0u;
  Term *cache = (Term *)calloc(n, sizeof(Term));
  if (cache == NULL) return NULL;
  for (u32 i = 0; i < n; i++) {
    Term raw = target->lits[i].atom;
    Term re  = fol_rewrite_once(raw, s, t);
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

// === interpreted arithmetic =========================================
// Evaluation and Gaussian variable elimination for TPTP TFA problems,
// called from forward simplification in sat.c.
#include "arith.c"
#include "theory_flatten.c"

// === Vampire's substitution tree ====================================
// The partner order of Vampire's generating indices, for the clausal
// engine's Vampire mode (src/fol/vgen.c).
#include "vtree.c"
#include "ctree.c"
#include "dtree.c"
#include "tpo.c"
#include "tod.c"

// === saturation loop ================================================
// CnfState + given-clause driver.  See `sat.c` for the
// implementation; we include it here so the single-TU build sees
// everything in one place.
#include "sat.c"

// === CNF preprocessing ==============================================
// Formula -> CNF pipeline (NNF + Skolemize + distribute + extract).
#include "cnf.c"
