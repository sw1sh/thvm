// ProofCheck: FindProof's proof-CHECKING mode -- a pure-C validator for
// first-order TSTP refutation proofs (the ProoVer 2026 task).  Included
// by tools/thvm_atp_cli.c AFTER src/thvm.c, so it reuses the FOL layer
// already linked into the binary: the formula constructors (fol_mk_*),
// the NNF/Skolemize/clausify pipeline (fol_formula_to_clauses), and the
// clause saturation prover (cnf_init/cnf_add_clause/cnf_run).  No Wolfram
// kernel, no external prover.
//
//   FindProof --check proof.p           -> % SZS status <verdict> for proof.p
//
// A proof is a sequence of annotated formulae; each DERIVED step carries
// an inference rule and cites parents.  Every step is validated
// independently by dispatching on its rule, and one SZS verdict is
// reported for the whole proof:
//
//   VerifiedGood   every step positively confirmed         (+1 right, -10 wrong)
//   VerifiedBad    a demonstrated soundness violation       (+2 right,  -1 wrong)
//   Unknown        anything else -- ABSTAIN BY DEFAULT      ( 0 always)
//
// ProoVer's scoring is brutally asymmetric: a wrong VerifiedGOOD (a bad
// proof accepted) costs -10, ten times a wrong VerifiedBad's -1, and
// abstaining is always free.  The 2026 entry inverted this in its head
// -- it guarded the cheap mistake and left the expensive one open, and
// 18 accepted-invalid proofs (-180) sank it.  The policy is therefore
// abstain-by-default on BOTH axes:
//
//   * VerifiedGood requires EVERY record confirmed: every leaf verified
//     against the linked problem file (strict mode), every derived step
//     discharged by a sound internal check or the external-ATP hook,
//     every record PARSED (a record this checker cannot read caps the
//     verdict at Unknown -- it must never be silently skipped), unique
//     names, an acyclic citation graph, and a confirmed $false root.
//   * VerifiedBad requires a DEMONSTRATED violation: a completed
//     saturation exhibiting a counter-model of a thm/cth claim, a leaf
//     whose formula semantically differs from the problem formula it
//     cites, a Skolem symbol occurring outside its introduction cone, a
//     citation cycle, duplicate names with differing formulas.  A failed
//     heuristic or an undecided obligation is NEVER VerifiedBad.
//
// Two profiles share this file (same TU, selected by binary name in
// main.c via pc_strict_default, overridable with THVM_PROOFCHECK_STRICT):
//
//   strict (CheckProof, the ProoVer entry): leaves are VERIFIED -- the
//     file() directive's problem file is loaded (its include() directives
//     expanded as FindProof expands them) and the cited formula
//     alpha-compared (a semantic mismatch is VerifiedBad; introduced()
//     and directive-less inputs abstain); unsettled thm/cth steps are
//     discharged by re-exec'ing this binary as a per-step ATP oracle
//     (the rules permit exactly this: the step and its premises only).
//   legacy (FindProof --check): file()/introduced() leaves are trusted
//     inputs -- the profile used to certify FindProof's own proofs.
//
// Obligations, all discharged through the saturation engine except the
// structural Skolem check:
//   input (strict)     leaf formula == the problem-file formula it cites
//   instantiate        parent |= conclusion          (fast path: match)
//   negated_conjecture conclusion == not(parent)      (both entailments)
//   skolemize          fresh Skolem symbol + parent entails the
//                      re-existentialised conclusion
//   consequence/horn/deduction   parents |= conclusion
//   other rules        parents |= conclusion when status is thm/cth;
//                      esa steps are never judged by entailment
//   (final)            parents |= $false  (refutation closes)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/time.h>
#include <sys/wait.h>

// --- limits ---------------------------------------------------------
// Step and problem tables grow on demand up to PC_MAX_STEPS (the
// official set carries 10006-record proofs).  PC_MAX_SYMS keeps every
// user label below the FOL connective labels (0xFFF0).  The formula
// parser itself has no token, name-length, arity or (name-keyed)
// variable cap; the checker's binder-fresh parse (every quantifier
// binding its own id) counts binders up to PC_MAX_RVARS, the size of
// its per-id tables.  PC_NAME bounds the fixed-width annotation fields
// (step names, rule names, file() directives).
#define PC_MAX_STEPS    262144
#define PC_MAX_PARENTS  1024    // an AVATAR closing step cites every split record
#define PC_ERASED_CLOSE_LIMIT 8192
#define PC_AUG_PAIRS    64      // axiom pairs the augmented completion adds
#define PC_ENTAIL_CAP   1500    // saturation step cap per entailment (default)

static u32 pc_cap = PC_ENTAIL_CAP;   // runtime override via env, set in worker

// --- ProoVer strict profile ----------------------------------------
// main.c sets pc_strict_default = 1 when the binary is invoked as
// CheckProof (the competition entry); THVM_PROOFCHECK_STRICT=0/1/native
// overrides in either direction.  pc_self_path is argv[0], the binary
// the external-ATP hook re-execs (with THVM_CHECKPROOF_PROVE=1) as its
// per-step oracle.
static int pc_strict_default = 0;
static int pc_tff_seen;
static const char *pc_self_path = NULL;
static double pc_wall_now(void);        // defined with the ATP hook below
static double g_pc_deadline = 0.0;      // absolute wall budget; 0 = untracked
static int pc_strict(void) {
  static int v = -1;
  if (v < 0) {
    const char *e = getenv("THVM_PROOFCHECK_STRICT");
    v = (e != NULL) ? (e[0] != '\0' && e[0] != '0') : pc_strict_default;
  }
  return v;
}

#include "atp_cli/fof_read.c"

typedef struct PcAlphaBinder {
  u32 a;
  u32 b;
  const struct PcAlphaBinder *outer;
} PcAlphaBinder;

typedef struct {
  int *ab;
  int *ba;
  const u32 *skolems;
  u32 n_skolems;
} PcAlphaMatch;

// Bound occurrences must agree on their enclosing binder. Free variables
// keep one bijection across the formula.
static int pc_alpha_rec(Term a, Term b, const PcAlphaMatch *match, const PcAlphaBinder *scope) {
  u32 ta = term_tag(a), tb = term_tag(b);
  if (ta != tb) return 0;
  if (ta == TAG_FVR) {
    int ia = (int)term_ext(a), ib = (int)term_ext(b);
    for (const PcAlphaBinder *binder = scope; binder != NULL; binder = binder->outer) {
      int sa = binder->a == (u32)ia;
      int sb = binder->b == (u32)ib;
      if (sa || sb) {
        return sa && sb;
      }
    }
    if (ia < 0 || ia >= PC_MAX_RVARS || ib < 0 || ib >= PC_MAX_RVARS) return ia == ib;
    if (match->ab[ia] == -1 && match->ba[ib] == -1) {
      match->ab[ia] = ib;
      match->ba[ib] = ia;
      return 1;
    }
    return match->ab[ia] == ib && match->ba[ib] == ia;
  }
  if (ta == TAG_CTR) {
    u32 label = term_ext(a);
    u32 skolem = label - FOL_LAB_SKOLEM_BASE;
    u32 expected = skolem < match->n_skolems ? match->skolems[skolem] : label;
    if (expected != term_ext(b)) return 0;
    u32 na = term_ctr_n(a), nb = term_ctr_n(b);
    if (na != nb) return 0;
    if (label == PC_LAB_ALL || label == PC_LAB_EX) {
      if (na != 2u) {
        return 0;
      }
      Term va = term_ctr_at(a, 0);
      Term vb = term_ctr_at(b, 0);
      if (term_tag(va) != TAG_FVR || term_tag(vb) != TAG_FVR) {
        return 0;
      }
      PcAlphaBinder binder = {term_ext(va), term_ext(vb), scope};
      return pc_alpha_rec(term_ctr_at(a, 1), term_ctr_at(b, 1), match, &binder);
    }
    for (u32 i = 0; i < na; i++)
      if (!pc_alpha_rec(term_ctr_at(a, i), term_ctr_at(b, i), match, scope)) return 0;
    return 1;
  }
  return a == b;
}
static u32 pc_max_var(Term t);
static int pc_alpha_match(Term a, Term b, const u32 *skolems, u32 count) {
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  u32 ma = pc_max_var(a), mb = pc_max_var(b);
  u32 m = ma > mb ? ma : mb;
  if (m > PC_MAX_RVARS) m = PC_MAX_RVARS;
  for (u32 i = 0; i < m; i++) { ab[i] = -1; ba[i] = -1; }
  PcAlphaMatch match = {ab, ba, skolems, count};
  return pc_alpha_rec(a, b, &match, NULL);
}

static int pc_alpha_eq(Term a, Term b) {
  return pc_alpha_match(a, b, NULL, 0u);
}

static int pc_nnf_step_matches(Term parent, Term conclusion) {
  u64 mark = HEAP_NEXT;
  Term normal = fol_nnf_bounded(parent, 65536u);
  int matches = normal != 0 && pc_alpha_eq(normal, conclusion);
  if (!matches) {
    normal = fol_nnf_vampire_bounded(parent, 65536u);
    matches = normal != 0 && pc_alpha_eq(normal, conclusion);
  }
  for (int read = 0; normal != 0 && !matches && read < 2; read++) {
    normal = fol_nnf_mirror_bounded(read ? parent : fol_vampire_order(parent), 65536u);
    matches = normal != 0 && pc_alpha_eq(normal, conclusion);
  }
  HEAP_NEXT = mark;
  return matches;
}
// Vampire's unused_predicate_definition_removal (makeImplFromDef in
// Shell/PredicateDefinition.cpp): the two halves of the parent's
// equivalence under the same universal prefix. 0 when it is none.
static int pc_definition_halves(Term parent, Term half[2]) {
  u32 nv = 0u;
  Term g = parent;
  while (term_tag(g) == TAG_CTR && term_ext(g) == PC_LAB_ALL && term_ctr_n(g) == 2u) {
    nv++;
    g = term_ctr_at(g, 1);
  }
  if (term_tag(g) != TAG_CTR || term_ext(g) != PC_LAB_IFF || term_ctr_n(g) != 2u) {
    return 0;
  }
  Term *vars = (Term *)malloc(sizeof(Term) * (nv + 1u));
  if (vars == NULL) {
    return 0;
  }
  g = parent;
  for (u32 i = 0; i < nv; i++) {
    vars[i] = term_ctr_at(g, 0);
    g = term_ctr_at(g, 1);
  }
  half[0] = fol_mk_imp(term_ctr_at(g, 0), term_ctr_at(g, 1));
  half[1] = fol_mk_imp(term_ctr_at(g, 1), term_ctr_at(g, 0));
  for (u32 i = nv; i-- > 0u;) {
    half[0] = fol_mk_all(vars[i], half[0]);
    half[1] = fol_mk_all(vars[i], half[1]);
  }
  free(vars);
  return 1;
}
static int pc_definition_half(Term parent, Term concl) {
  u64  mark = HEAP_NEXT;
  Term half[2];
  int  ok = pc_definition_halves(parent, half) &&
            (pc_alpha_eq(half[0], concl) || pc_alpha_eq(half[1], concl));
  HEAP_NEXT = mark;
  return ok;
}
// Vampire's pure_predicate_removal (replacePurePredicates in
// Shell/PredicateDefinition.cpp), after its definition was cut to a half or
// not: every atom of a predicate the conclusion lacks becomes $true where the
// parent uses it positively and $false where negatively, which the parent
// entails whatever the predicate means. An occurrence under an equivalence
// has no such reading and refuses the step (fol_weaken_preds).
typedef struct { u32 *lab; u32 n, cap; u8 full; } PcLabelSet;
static u8 pc_label_note(const void *ctx, u32 lab) {
  PcLabelSet *s = (PcLabelSet *)(uintptr_t)ctx;
  for (u32 i = 0; i < s->n; i++) {
    if (s->lab[i] == lab) {
      return 0u;
    }
  }
  if (s->n == s->cap) {
    u32  cap = s->cap ? 2u * s->cap : 64u;
    u32 *grown = (u32 *)realloc(s->lab, sizeof(u32) * cap);
    if (grown == NULL) {
      s->full = 1u;
      return 0u;
    }
    s->lab = grown;
    s->cap = cap;
  }
  s->lab[s->n++] = lab;
  return 0u;
}
static u8 pc_label_absent(const void *ctx, u32 lab) {
  const PcLabelSet *s = (const PcLabelSet *)ctx;
  if (lab == PC_LAB_TRUE || lab == PC_LAB_FALSE || fol_label_is_eq(lab)) {
    return 0u;
  }
  for (u32 i = 0; i < s->n; i++) {
    if (s->lab[i] == lab) {
      return 0u;
    }
  }
  return 1u;
}
static int pc_predicate_removal(Term parent, Term concl) {
  u64        mark = HEAP_NEXT;
  PcLabelSet kept = {0};
  Term       from[3] = {parent, 0, 0};
  int        n = 1 + 2 * pc_definition_halves(parent, from + 1), ok = 0;
  (void)fol_weaken_preds(concl, pc_label_note, &kept, PC_LAB_TRUE, PC_LAB_FALSE);
  for (int i = 0; i < n && !ok && !kept.full; i++) {
    Term left = fol_weaken_preds(fol_vampire_order(from[i]), pc_label_absent, &kept,
                                 PC_LAB_TRUE, PC_LAB_FALSE);
    ok = left != 0 && pc_alpha_eq(fol_vampire_order(left), concl);
  }
  free(kept.lab);
  HEAP_NEXT = mark;
  return ok;
}
// Strip leading universal quantifiers -> matrix (bound vars become free
// pattern variables usable by thvm_match).
static Term pc_strip_forall(Term f) {
  while (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_ALL)
    f = term_ctr_at(f, 1);
  return f;
}
// ===================================================================
// entailment oracle -- clausify a formula list and saturate
// ===================================================================

// $true / $false are logical constants, but the clausifier reads every
// non-connective CTR as an uninterpreted atom -- a $false premise was an
// ordinary satisfiable literal (PRV030's closure step, whose parent IS
// $false, drew a "countermodel").  Fold them away first: pc_simp_tf
// returns a formula free of $true/$false, or exactly the $true / $false
// constant.
static Term pc_tf(u32 lab) { return term_new_ctr(lab, NULL, 0); }
static int pc_is_true(Term t) {
  return term_tag(t) == TAG_CTR && term_ext(t) == PC_LAB_TRUE && term_ctr_n(t) == 0;
}
static int pc_is_false0(Term t) {
  return term_tag(t) == TAG_CTR && term_ext(t) == PC_LAB_FALSE && term_ctr_n(t) == 0;
}
static Term pc_simp_tf(Term f) {
  if (term_tag(f) != TAG_CTR) return f;
  u32 lab = term_ext(f);
  switch (lab) {
    case PC_LAB_NOT: {
      Term a = pc_simp_tf(term_ctr_at(f, 0));
      if (pc_is_true(a))   return pc_tf(PC_LAB_FALSE);
      if (pc_is_false0(a)) return pc_tf(PC_LAB_TRUE);
      return a == term_ctr_at(f, 0) ? f : fol_mk_not(a);
    }
    case PC_LAB_AND: case PC_LAB_OR: case PC_LAB_IMP: case PC_LAB_IFF: {
      Term a0 = term_ctr_at(f, 0), b0 = term_ctr_at(f, 1);
      Term a = pc_simp_tf(a0), b = pc_simp_tf(b0);
      int at = pc_is_true(a), af = pc_is_false0(a);
      int bt = pc_is_true(b), bf = pc_is_false0(b);
      if (lab == PC_LAB_AND) {
        if (af || bf) return pc_tf(PC_LAB_FALSE);
        if (at) return b;
        if (bt) return a;
        return (a == a0 && b == b0) ? f : fol_mk_and(a, b);
      }
      if (lab == PC_LAB_OR) {
        if (at || bt) return pc_tf(PC_LAB_TRUE);
        if (af) return b;
        if (bf) return a;
        return (a == a0 && b == b0) ? f : fol_mk_or(a, b);
      }
      if (lab == PC_LAB_IMP) {
        if (af || bt) return pc_tf(PC_LAB_TRUE);
        if (at) return b;
        if (bf) return pc_simp_tf(fol_mk_not(a));
        return (a == a0 && b == b0) ? f : fol_mk_imp(a, b);
      }
      // IFF
      if (at) return b;
      if (bt) return a;
      if (af) return pc_simp_tf(fol_mk_not(b));
      if (bf) return pc_simp_tf(fol_mk_not(a));
      return (a == a0 && b == b0) ? f : fol_mk_iff(a, b);
    }
    case PC_LAB_ALL: case PC_LAB_EX: {
      Term v = term_ctr_at(f, 0), b0 = term_ctr_at(f, 1);
      Term b = pc_simp_tf(b0);
      // Domains are non-empty: a quantified constant is that constant.
      if (pc_is_true(b) || pc_is_false0(b)) return b;
      if (b == b0) return f;
      return (lab == PC_LAB_ALL) ? fol_mk_all(v, b) : fol_mk_ex(v, b);
    }
    default:
      return f;
  }
}

// Most positive literals in one clause of the distributed CNF of f (*p)
// and of ~f (*n), saturating at 2, in one pass (a nest of equivalences
// stays linear).  Quantifiers do not move a literal's sign, so these
// are the counts of the Skolemized clause sets; $true and $false count
// 0, an upper bound.
static int pc_horn_max(int a, int b) {
  return a > b ? a : b;
}
static int pc_horn_sum(int a, int b) {
  return (a + b > 2) ? 2 : a + b;
}
static void pc_horn_pn(Term f, int *p, int *n);
static void pc_horn_kids(Term f, int *xp, int *xn, int *yp, int *yn) {
  pc_horn_pn(term_ctr_at(f, 0), xp, xn);
  pc_horn_pn(term_ctr_at(f, 1), yp, yn);
}
static void pc_horn_pn(Term f, int *p, int *n) {
  if (term_tag(f) != TAG_CTR) {
    *p = 2;
    *n = 2;
    return;
  }
  int xp, xn, yp, yn;
  switch (term_ext(f)) {
    case PC_LAB_NOT:
      pc_horn_pn(term_ctr_at(f, 0), &xp, &xn);
      *p = xn;
      *n = xp;
      return;
    case PC_LAB_AND:
      pc_horn_kids(f, &xp, &xn, &yp, &yn);
      *p = pc_horn_max(xp, yp);
      *n = pc_horn_sum(xn, yn);
      return;
    case PC_LAB_OR:
      pc_horn_kids(f, &xp, &xn, &yp, &yn);
      *p = pc_horn_sum(xp, yp);
      *n = pc_horn_max(xn, yn);
      return;
    case PC_LAB_IMP:
      pc_horn_kids(f, &xp, &xn, &yp, &yn);
      *p = pc_horn_sum(xn, yp);
      *n = pc_horn_max(xp, yn);
      return;
    case PC_LAB_IFF:
      pc_horn_kids(f, &xp, &xn, &yp, &yn);
      *p = pc_horn_max(pc_horn_sum(xn, yp), pc_horn_sum(xp, yn));
      *n = pc_horn_max(pc_horn_sum(xp, yp), pc_horn_sum(xn, yn));
      return;
    case PC_LAB_ALL:
    case PC_LAB_EX:
      pc_horn_pn(term_ctr_at(f, 1), p, n);
      return;
    case PC_LAB_TRUE:
    case PC_LAB_FALSE:
      *p = 0;
      *n = 0;
      return;
    default:
      *p = 1;
      *n = 0;
      return;
  }
}

// May an unsatisfiability shown for pos[0..npos) & ~neg (neg 0: none)
// confirm anything?  Always, unless the set mentions the wide-functor
// encoding; then only for a Horn clause set (the note at pc_curry).
static int pc_curry_horn_ok(const Term *pos, int npos, Term neg) {
  if (pc_ap2_lab == PC_NOT_FOUND) return 1;
  int curried = (neg != 0) && pc_has_label(neg, pc_ap2_lab);
  for (int i = 0; i < npos && !curried; i++) curried = pc_has_label(pos[i], pc_ap2_lab);
  if (!curried) return 1;
  int p, n, m = 0;
  if (neg != 0) {
    pc_horn_pn(neg, &p, &n);
    m = n;
  }
  for (int i = 0; i < npos && m <= 1; i++) {
    pc_horn_pn(pos[i], &p, &n);
    m = pc_horn_max(m, p);
  }
  return m <= 1;
}

static double pc_refute_clock = 0.0;
static u32    pc_refute_steps = 0;

// Clause-count estimate of the distributed CNF (saturating), to route
// huge disjunctive formulas through the Tseitin transformation instead
// of the exponential distribution (equisatisfiable either way, so a
// saturation verdict keeps its meaning).
static double pc_cnf_est(Term f) {
  if (term_tag(f) != TAG_CTR) return 1.0;
  u32 lab = term_ext(f);
  if (lab == PC_LAB_AND) {
    double v = pc_cnf_est(term_ctr_at(f, 0)) + pc_cnf_est(term_ctr_at(f, 1));
    return v > 1e9 ? 1e9 : v;
  }
  if (lab == PC_LAB_OR) {
    double v = pc_cnf_est(term_ctr_at(f, 0)) * pc_cnf_est(term_ctr_at(f, 1));
    return v > 1e9 ? 1e9 : v;
  }
  return 1.0;
}

// A node wider than a term node holds.  The term walkers rebuild any
// arity (term_kids_buf), but one that passed such a node through
// unsubstituted -- as the unifier and renamer did -- makes a saturation
// derive what its clauses do not entail (p(sk(X1..X17)) resolved at
// X1 := a stays p(sk(X1..X17))), so saturation leaves these clauses out
// and a missed walker costs completeness only. The parser preserves wide
// predicate heads and curries wide functions. Clausification may build a Skolem
// term over more than REWRITE_MAX_ARITY universals, a Tseitin name over
// as many free variables.
// Clausify one closed formula and saturate it within `cap` seconds;
// `ordered` attaches a KBO (all weights 1, precedence = label order).
// Wide clauses (pc_term_wide) stay out: a refutation of the rest still
// refutes, but its saturation is no countermodel.
static AtpStatus pc_saturate(Term conj, double cap, int ordered) {
  u32 nc = 0;
  FolClause **cl;
  fol_reset_skolem();
  Term sk = fol_skolemize(fol_nnf(conj));
  if (pc_cnf_est(sk) <= 4096.0) {
    cl = fol_extract_clauses(fol_distribute(sk), &nc);
  } else {
    fol_reset_tseitin();
    cl = fol_tseitin_extract_clauses(sk, &nc);
  }
  if (cl == NULL || fol_labels_exhausted()) {
    if (cl != NULL) {
      for (u32 j = 0; j < nc; j++) fol_clause_free(cl[j]);
      free(cl);
    }
    return ATP_ABORTED;
  }
  u32 kept = 0, wide = 0;
  for (u32 j = 0; j < nc; j++) {
    if (pc_clause_wide(cl[j])) {
      fol_clause_free(cl[j]);
      wide++;
    } else {
      cl[kept++] = cl[j];
    }
  }
  nc = kept;
  CnfState *s = cnf_init(pc_refute_steps ? pc_refute_steps : pc_cap);
  // Replay global subsumption and inner rewriting from the cited premises
  // with the plain calculus even if the solver's environment is still in effect.
  cnf_set_avatar(s, 0u);
  if (s != NULL) {
    s->gs_on = 0u;
    s->irw = 0u;
  }
  static u32 *kw = NULL, *kp = NULL;
  static u32 kn = 0u;
  static KboConfig kbo;
  if (ordered) {
    u32 nl = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next + 1u;
    if (nl > kn) {
      free(kw); free(kp);
      kw = (u32 *)malloc((size_t)nl * sizeof(u32));
      kp = (u32 *)malloc((size_t)nl * sizeof(u32));
      kn = (kw != NULL && kp != NULL) ? nl : 0u;
      for (u32 i = 0; i < kn; i++) { kw[i] = 1u; kp[i] = i; }
    }
    if (kn == 0u) {
      for (u32 j = 0; j < nc; j++) fol_clause_free(cl[j]);
      free(cl);
      cnf_free(s);
      return ATP_ABORTED;
    }
    kbo.weights = kw;
    kbo.precedence = kp;
    kbo.n_labels = kn;
    kbo.var_weight = 1u;
    cnf_set_kbo(s, &kbo);
  }
  for (u32 j = 0; j < nc; j++) cnf_add_clause(s, cl[j]);
  free(cl);
  cnf_set_wall_deadline(cap);
  AtpStatus st = cnf_run(s);
  cnf_set_wall_deadline(0.0);
  cnf_free(s);
  if (wide > 0 && st == ATP_QUEUE_EMPTY) return ATP_ABORTED;
  return st;
}

// Refute a conjunction: clausify all (universally closed) formulas and
// saturate.  ATP_PROVED/ATP_REFUTED = unsatisfiable, ATP_QUEUE_EMPTY =
// saturated satisfiable, anything else = undecided within the bound.
//
// The list is conjoined into ONE formula before clausification, because
// fol_formula_to_clauses resets the Skolem counter on entry: clausifying
// each formula separately would give distinct existentials the SAME
// Skolem constant and turn a satisfiable set spuriously unsatisfiable.
// pc_refute_clock / pc_refute_steps override one call's clock and
// saturation-step budget (0 = defaults): the strict equational
// fallthrough only hunts a quick proof or countermodel over the cited
// premises.
static AtpStatus pc_refute(Term *fs, int n) {
  if (n <= 0) return ATP_QUEUE_EMPTY;
  // Clock bound: a single saturation at the step cap can otherwise burn
  // minutes on heavy equational inputs (the whole proof only has ~30s).
  // ABORTED reads as "undecided" everywhere, so firing the deadline can
  // only turn a would-be verdict into an abstain.
  double rem = (g_pc_deadline > 0.0) ? g_pc_deadline - pc_wall_now() : 12.0;
  double cap = rem / 4.0;
  if (cap > 3.0) cap = 3.0;
  if (pc_refute_clock > 0.0 && cap > pc_refute_clock) cap = pc_refute_clock;
  if (cap < 0.3) return ATP_ABORTED;             // no wall left: undecided
  Term conj = 0;
  for (int i = 0; i < n; i++) {
    Term c = pc_simp_tf(pc_close(fs[i]));
    if (pc_is_false0(c)) return ATP_PROVED;      // a $false conjunct
    if (pc_is_true(c)) continue;                 // a $true conjunct
    conj = (conj == 0) ? c : fol_mk_and(conj, c);
  }
  if (conj == 0) return ATP_QUEUE_EMPTY;         // only $true: satisfiable
  // Through the wide-functor encoding only a countermodel of a non-Horn
  // set means anything (pc_curry): its refutation is no verdict.
  int horn_ok = pc_curry_horn_ok(&conj, 1, 0);
  AtpStatus st = pc_saturate(conj, cap, 0);
  if (!horn_ok && (st == ATP_PROVED || st == ATP_REFUTED)) return ATP_ABORTED;
  if (st != ATP_QUEUE_EMPTY) return st;
  // The unordered saturation's QUEUE_EMPTY witnesses no model: without
  // an ordering its demodulation rewrites naively -- an equation stated
  // smaller side first, sk10 = sk7(sk10), rewrites sk10 into an ever
  // deeper sk7 tower and buries the one-step superposition that refutes
  // (NLP147+1: a valid superposition record judged VerifiedBad).  Only
  // an ORDERED saturation (ordered resolution, paramodulation and
  // demodulation under KBO) that also empties its queue is reported as
  // a countermodel; its refutation is a proof like any other.
  rem = (g_pc_deadline > 0.0) ? g_pc_deadline - pc_wall_now() : 12.0;
  double cap2 = rem / 4.0;
  if (cap2 > cap) cap2 = cap;
  if (cap2 < 0.3) return ATP_ABORTED;
  st = pc_saturate(conj, cap2, 1);
  if (!horn_ok && (st == ATP_PROVED || st == ATP_REFUTED)) return ATP_ABORTED;
  if (st == ATP_PROVED || st == ATP_REFUTED || st == ATP_QUEUE_EMPTY) return st;
  return ATP_ABORTED;
}

enum { PC_VALID, PC_INVALID, PC_UNKNOWN };

// Plain (unquantified) equation atom PC_LAB_EQ(l, r)?
static u8 pc_plain_eq(Term f, Term *l, Term *r) {
  if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_EQ &&
      term_ctr_n(f) == 2) {
    *l = term_ctr_at(f, 0);
    *r = term_ctr_at(f, 1);
    return 1;
  }
  return 0;
}

// Leaf-grade syntactic equivalence: plain alpha; alpha of the
// universal-prefix-stripped matrices (a permuted ALL-prefix is
// invisible to the bijection over the stripped matrices, and the
// TSTP closure of either is the same); and the side-swapped variant
// when both matrices are one (dis)equation.  Real provers reprint
// imported leaves with permuted binders and reoriented equations, so
// plain alpha alone rejects genuine imports.
static int pc_leaf_syn_eq(Term a, Term b) {
  if (pc_alpha_eq(a, b)) return 1;
  Term ma = pc_strip_forall(a), mb = pc_strip_forall(b);
  if (pc_alpha_eq(ma, mb)) return 1;
  u8 nega = 0, negb = 0;
  if (term_tag(ma) == TAG_CTR && term_ext(ma) == PC_LAB_NOT &&
      term_ctr_n(ma) == 1) { nega = 1; ma = term_ctr_at(ma, 0); }
  if (term_tag(mb) == TAG_CTR && term_ext(mb) == PC_LAB_NOT &&
      term_ctr_n(mb) == 1) { negb = 1; mb = term_ctr_at(mb, 0); }
  if (nega != negb) return 0;
  Term la, ra, lb, rb;
  if (pc_plain_eq(ma, &la, &ra) && pc_plain_eq(mb, &lb, &rb)) {
    Term sw[2] = { rb, lb };
    if (pc_alpha_eq(ma, term_new_ctr(PC_LAB_EQ, sw, 2))) return 1;
  }
  return 0;
}

#include "atp_cli/proof_rewrite.c"

// Instance check: the goal pair (gl, gr) is a substitution instance of
// the derived pair (a, b) under ONE shared match, tried in both side
// orders.  Sound: a derived equation is universally quantified, so
// every instance is entailed -- including the engine's EXTENSION-
// variable records, where a rewrite introduced a fresh rhs-only
// variable and the recorded conclusion pins it to a concrete term
// (GRP706-1 t1017296: transitivity through a shared lhs binds C to
// op_c).  Requires (a, b)'s variable ids < REWRITE_MAX_VAR.
static u8 pc_pair_instance(Term gl, Term gr, Term a, Term b) {
  RewriteSubst sub;
  memset(&sub, 0, sizeof sub);
  if (thvm_match(a, gl, &sub) && thvm_match(b, gr, &sub)) return 1;
  memset(&sub, 0, sizeof sub);
  return (thvm_match(a, gr, &sub) && thvm_match(b, gl, &sub)) ? 1u : 0u;
}

// Node count of `t`, saturating at `cap`.
static u32 pc_size_capped(Term t, u32 cap) {
  u32 n = 1u;
  if (term_tag(t) == TAG_CTR && term_ctr_n(t) <= REWRITE_MAX_ARITY) {
    for (u32 i = 0; i < term_ctr_n(t) && n < cap; i++) {
      n += pc_size_capped(term_ctr_at(t, i), cap - n);
    }
  }
  return n < cap ? n : cap;
}

// The subterm of `t` at preorder index *k, or 0 past the last position.
static Term pc_pre_at(Term t, u32 *k) {
  if (*k == 0u) {
    return t;
  }
  (*k)--;
  if (term_tag(t) == TAG_CTR && term_ctr_n(t) <= REWRITE_MAX_ARITY) {
    for (u32 i = 0; i < term_ctr_n(t); i++) {
      Term s = pc_pre_at(term_ctr_at(t, i), k);
      if (s != 0) {
        return s;
      }
    }
  }
  return 0;
}

// `t` with its preorder-*k subterm replaced by `r` (*k is spent on return).
static Term pc_pre_put(Term t, u32 *k, Term r) {
  if (*k == 0u) {
    *k = ~0u;
    return r;
  }
  (*k)--;
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u ||
      term_ctr_n(t) > REWRITE_MAX_ARITY) {
    return t;
  }
  u32  n = term_ctr_n(t);
  Term kids[REWRITE_MAX_ARITY];
  for (u32 i = 0; i < n; i++) {
    kids[i] = (*k == ~0u) ? term_ctr_at(t, i) : pc_pre_put(term_ctr_at(t, i), k, r);
  }
  return term_new_ctr(term_ext(t), kids, n);
}

// Superposition of l = r into the disequation a != b, as narrowing: at
// each non-variable position of either side, unify with l, replace by r
// and instantiate the pair.  Valid when (cl, cr) is the result or an
// instance of it: the unifier's instances of both premises hold for
// every assignment and give the result.  The clausal engine's
// superposition into a negative unit (GEO063-3: extension(v,u,..) = u
// into X0 != extension(X1,X0,..) gives u != u) needs the unifier, which
// the one-rewrite route (matching only) cannot supply.  Variable ids of
// both premises must be renamed apart below REWRITE_MAX_VAR.
static u8 pc_narrow_pair(Term cl, Term cr, Term a, Term b, Term l, Term r) {
  if (term_tag(l) == TAG_FVR ||
      pc_size_capped(a, 257u) + pc_size_capped(b, 257u) > 256u) {
    return 0;
  }
  for (int side = 0; side < 2; side++) {
    Term t = side ? b : a;
    Term o = side ? a : b;
    for (u32 p = 0;; p++) {
      u32  k = p;
      Term s = pc_pre_at(t, &k);
      if (s == 0) {
        break;
      }
      if (term_tag(s) == TAG_FVR) {
        continue;
      }
      RewriteSubst sub;
      memset(&sub, 0, sizeof sub);
      if (!thvm_unify(l, s, &sub)) {
        continue;
      }
      k = p;
      Term t2 = thvm_unify_apply(pc_pre_put(t, &k, r), &sub);
      Term o2 = thvm_unify_apply(o, &sub);
      if (pc_pair_alpha_eq(cl, cr, t2, o2) || pc_pair_instance(cl, cr, t2, o2)) {
        return 1;
      }
    }
  }
  return 0;
}

// Equational fast path: a unit-equality step (the equational engine's
// own cp / orient / simp records) is settled by COMPLETION on the
// parent equations with the conclusion as the goal -- orders of
// magnitude cheaper than the blind FO refutation below, and it returns
// a POSITIVE verdict where the FO route churns until the wall or the
// heap.  Free variables are implicitly universal on both sides, which
// is exactly the completion engine's reading.  Sound: PROVED means the
// goal joins under a completion of the parents.  Anything else falls
// through to the FO route.
// Master GC-root buffer for the per-step engine sessions: every parsed
// formula (proof steps FIRST, then the strict-mode problem-file
// formulas) plus the current step's derived pair handles.  Registered
// as gc_extra_roots on each session so a mid-session collection
// relocates them IN PLACE; pc_steps / pc_prob and the locals are
// refreshed from it after.
static Term g_pc_roots[2 * PC_MAX_STEPS + 2 * PC_MAX_PARENTS + 2];
static u8   g_pc_eq_gc_refreshed = 0;   // an eq session gc'd + refreshed
// 1 while an eq session holds g_pc_roots as its gc_extra_roots: filled
// at session start, cleared on NORMAL session exit.  If a session
// heap-exhausts (longjmp to the driver's per-step handler), the exit
// refresh is skipped -- but the collector relocated the root slots IN
// PLACE, so the driver can still pc_refresh_formulas(g_pc_roots) and
// keep checking the remaining steps instead of abstaining on the whole
// proof (the check14 failure mode: one blown deep session at record ~66
// silently ended the pass).
static u8   g_pc_roots_armed = 0;
// Prior-context window for the per-step cp-cone check (see pc_entails_eq
// / pc_check_cp): the index of the record currently under check, so a
// `cp` step's superposition is normalised only by records STRICTLY
// BEFORE it -- the demodulators that existed when the CP formed.  Sound
// + non-circular: cli_emit_trace prints parents before an entry, so the
// trace is topological, and VerifiedGood still requires every record to pass
// its own (earlier-context) check, so a bogus demodulator cannot yield a
// false VerifiedGood -- it fails its own step first.
static int  g_pc_cur_idx   = -1;
// Last-resort budget boost for the axiom-augmented completion retry: a
// treatment-compressed record can depend on a demodulator OUTSIDE the
// proof cone (GRP706-1 t769119's f/ld swap), so no syntactic route over
// prior records reproduces it -- only re-deriving from the axioms does.
// The deep session's 30s clock bail cuts that completion at a machine-
// load-dependent selection count (the run-to-run VALID/UNKNOWN flap);
// the boosted retry raises the clock cap so the DETERMINISTIC selection
// cap is the binding budget.
static u8   g_pc_eq_boost  = 0;
// Defined after the PcStep section (they touch pc_steps/pc_nstep).
static u32  pc_fill_roots(Term *buf, u32 cap);
static void pc_refresh_formulas(const Term *buf);
static u32  pc_axiom_pairs(Term *pl, Term *pr, u32 cap);
static int  pc_check_cp(Term *parents, int np, Term concl);
static int  pc_refresh_step_handles(Term *out, int np, Term *concl);

// Deep validation mode (THVM_PROOFCHECK_DEEP=1): 10x budgets; the
// default stays wall-friendly.
static int pc_deep_mode(void) {
  static int deep = -1;
  if (deep < 0) {
    const char *e = getenv("THVM_PROOFCHECK_DEEP");
    deep = (e != NULL && e[0] != '0' && e[0] != '\0') ? 1 : 0;
  }
  return deep;
}

// The caller found one disequation and otherwise unit equalities. Use
// ground congruence closure before building a completion session.
static int pc_ground_conflict(const Term *parents, int np) {
  FolScc *cc = fol_scc_new();
  if (!cc) {
    return 0;
  }
  int complete = 1;
  for (int i = 0; i < np; i++) {
    Term f = parents[i];
    u8 neg = term_ext(f) == PC_LAB_NOT;
    Term atom = neg ? term_ctr_at(f, 0u) : f;
    if (!fol_scc_add(cc, (FolLit){atom, neg}, i)) {
      complete = 0;
      break;
    }
  }
  int ok = complete && !cc->oom && fol_scc_unsat(cc);
  fol_scc_free(cc);
  return ok;
}

// do_session == 0 runs only the syntactic settles (pair alpha/instance,
// one-step rewrite): cheap, deterministic, no heap growth.  1 adds the
// completion session.  The caller runs the syntactic pass and the
// cp-cone routes BEFORE any session: a session on a hard step can grow
// the heap to exhaustion (longjmp past the caller), which used to rob
// the deterministic routes of steps they settle instantly.
static int pc_entails_eq(Term *parents, int np, Term concl, int do_session) {
  Term gl = 0, gr = 0;
  Term pl[PC_MAX_PARENTS], pr[PC_MAX_PARENTS];
  int npl = 0;
  if (concl == 0) {
    // Refutation step ($false): admissible shape is equations plus
    // EXACTLY ONE disequation ~(l = r); the step is valid iff l and r
    // join under completion of the equations.  The one-parent
    // trivial-inequality case (l identical to r) settles immediately.
    int nneg = 0;
    for (int i = 0; i < np; i++) {
      Term f = parents[i];
      if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_NOT &&
          term_ctr_n(f) == 1 &&
          pc_plain_eq(term_ctr_at(f, 0), &gl, &gr)) {
        nneg++;
        continue;
      }
      if (!pc_plain_eq(f, &pl[npl], &pr[npl])) return PC_UNKNOWN;
      npl++;
    }
    if (nneg != 1) return PC_UNKNOWN;
    if (kbo_eq(gl, gr)) return PC_VALID;      // x != x: contradiction
    // Both sides of the disequation must use the same substitution.
    for (int i = 0; i < npl; i++) {
      if (pc_pair_instance(gl, gr, pl[i], pr[i])) {
        return PC_VALID;
      }
    }
    if (!do_session && npl && pc_ground_conflict(parents, np)) {
      return PC_VALID;
    }
  } else if (term_tag(concl) == TAG_CTR && term_ext(concl) == PC_LAB_NOT &&
             term_ctr_n(concl) == 1) {
    // Disequation conclusion (the goal-rewriting chain: from parent
    // disequation a != b derive c != d under the equation parents).
    // Contraposition: {eqs, a != b} |= c != d  iff  {eqs, c = d} |= a = b
    // -- so add the CONCLUSION's pair as an equation and prove the
    // parent disequation's pair as the goal.
    Term cl, cr;
    if (!pc_plain_eq(term_ctr_at(concl, 0), &cl, &cr)) return PC_UNKNOWN;
    // Direct one-rewrite route, variables allowed: the conclusion is
    // the parent disequation with ONE side rewritten once by an equation
    // parent (either direction, renamed apart), modulo side order and
    // renaming, or an instance of that.  Sound for any variables: for
    // every assignment the parent gives a != b, the equation instance
    // makes the rewritten side equal to the original one (its fresh
    // extension variables range over anything), and a universally read
    // disequation entails each of its instances.  The narrowing proofs'
    // rw records over a variable-bearing goal (COL037-1 g0_16) have
    // exactly this shape; the contraposition route below cannot take
    // them.
    {
      Term dl = 0, dr = 0;
      Term el[PC_MAX_PARENTS], er[PC_MAX_PARENTS];
      int nd = 0, ne = 0, shape = 1;
      for (int i = 0; i < np && shape; i++) {
        Term f = parents[i], a, b;
        if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_NOT &&
            term_ctr_n(f) == 1 && pc_plain_eq(term_ctr_at(f, 0), &a, &b)) {
          nd++; dl = a; dr = b;
        } else if (pc_plain_eq(f, &a, &b)) {
          el[ne] = a; er[ne] = b; ne++;
        } else {
          shape = 0;
        }
      }
      if (shape && nd == 1) {
        if (pc_pair_alpha_eq(cl, cr, dl, dr) || pc_pair_instance(cl, cr, dl, dr))
          return PC_VALID;
        for (int j = 0; j < ne; j++) {
          Term lj = thvm_rename_vars(el[j], REWRITE_MAX_VAR / 2);
          Term rj = thvm_rename_vars(er[j], REWRITE_MAX_VAR / 2);
          PcRwSet ls, rs;
          ls.n = rs.n = 0;
          pc_rewrite_all(dl, lj, rj, &ls);
          pc_rewrite_all(dl, rj, lj, &ls);
          pc_rewrite_all(dr, lj, rj, &rs);
          pc_rewrite_all(dr, rj, lj, &rs);
          for (int k = 0; k < ls.n; k++)
            if (pc_pair_alpha_eq(cl, cr, ls.out[k], dr) ||
                pc_pair_instance(cl, cr, ls.out[k], dr)) return PC_VALID;
          for (int k = 0; k < rs.n; k++)
            if (pc_pair_alpha_eq(cl, cr, dl, rs.out[k]) ||
                pc_pair_instance(cl, cr, dl, rs.out[k])) return PC_VALID;
          if (pc_max_var(dl) < REWRITE_MAX_VAR / 2 &&
              pc_max_var(dr) < REWRITE_MAX_VAR / 2 &&
              pc_max_var(el[j]) < REWRITE_MAX_VAR / 2 &&
              pc_max_var(er[j]) < REWRITE_MAX_VAR / 2 &&
              (pc_narrow_pair(cl, cr, dl, dr, lj, rj) ||
               pc_narrow_pair(cl, cr, dl, dr, rj, lj))) {
            return PC_VALID;
          }
        }
      }
    }
    // The contraposition adds the conclusion's pair as an EQUATION, whose
    // variables the completion reads universally -- but the negated
    // conclusion only supplies SOME instance (~![Y]:c!=d == ?[Y]:c=d).
    // With variables that premise is too strong (and an instance match
    // against it runs the wrong way): ground conclusions only.
    if (pc_max_var(cl) > 0 || pc_max_var(cr) > 0) return PC_UNKNOWN;
    int nneg = 0;
    for (int i = 0; i < np; i++) {
      Term f = parents[i];
      if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_NOT &&
          term_ctr_n(f) == 1 &&
          pc_plain_eq(term_ctr_at(f, 0), &gl, &gr)) {
        nneg++;
        continue;
      }
      if (!pc_plain_eq(f, &pl[npl], &pr[npl])) return PC_UNKNOWN;
      npl++;
    }
    if (nneg != 1) return PC_UNKNOWN;
    if (npl >= PC_MAX_PARENTS) return PC_UNKNOWN;
    pl[npl] = cl;
    pr[npl] = cr;
    npl++;
    if (kbo_eq(gl, gr)) return PC_VALID;
  } else {
    if (!pc_plain_eq(concl, &gl, &gr)) return PC_UNKNOWN;
    for (int i = 0; i < np; i++) {
      if (!pc_plain_eq(parents[i], &pl[i], &pr[i])) return PC_UNKNOWN;
    }
    npl = np;
  }
  // Syntactic settles first (cheap, exact):
  //   * orient / symmetry / renaming: conclusion pair == some parent
  //     pair modulo side order + variable bijection;
  //   * single rewrite: conclusion pair reachable from a parent pair by
  //     ONE application of ONE parent equation (either direction) at
  //     any position of either side -- the rw goal-chain records.
  for (int i = 0; i < npl; i++) {
    if (pc_pair_alpha_eq(gl, gr, pl[i], pr[i])) return PC_VALID;
  }
  {
    Term base_l = 0, base_r = 0;
    u8 have_base = 0;
    if (concl == 0 || (term_tag(concl) == TAG_CTR &&
                       term_ext(concl) == PC_LAB_NOT)) {
      // goal-chain shape: base pair = the parent disequation (gl, gr)
      // was set from it above only for concl==0; for the diseq
      // conclusion the roles are already (gl, gr) = parent diseq and
      // the conclusion pair rode in as an equation parent -- the
      // one-step check below still applies to every parent pair.
    }
    (void)base_l; (void)base_r; (void)have_base;
    for (int i = 0; i < npl; i++) {          // pair being transformed
      for (int j = 0; j < npl; j++) {        // equation applied
        // j == i is admissible: a `step` record can rewrite one side
        // of a pair by the pair's OWN equation (the extension-variable
        // transitivity shape, GRP706-1 t1017294: b -> a where a has a
        // variable b lacks).  The applied faces are renamed apart
        // first, so equation variables not shared with the rewritten
        // side come out FRESH (extension variables) instead of being
        // captured by same-id variables of the subject pair.
        Term lj = thvm_rename_vars(pl[j], REWRITE_MAX_VAR / 2);
        Term rj = thvm_rename_vars(pr[j], REWRITE_MAX_VAR / 2);
        PcRwSet ls, rs;
        ls.n = rs.n = 0;
        pc_rewrite_all(pl[i], lj, rj, &ls);
        pc_rewrite_all(pl[i], rj, lj, &ls);
        pc_rewrite_all(pr[i], lj, rj, &rs);
        pc_rewrite_all(pr[i], rj, lj, &rs);
        for (int k = 0; k < ls.n; k++) {
          if (pc_pair_alpha_eq(gl, gr, ls.out[k], pr[i])) return PC_VALID;
          if (pc_pair_instance(gl, gr, ls.out[k], pr[i])) return PC_VALID;
        }
        for (int k = 0; k < rs.n; k++) {
          if (pc_pair_alpha_eq(gl, gr, pl[i], rs.out[k])) return PC_VALID;
          if (pc_pair_instance(gl, gr, pl[i], rs.out[k])) return PC_VALID;
        }
      }
    }
  }
  if (!do_session) return PC_UNKNOWN;
  // KBO over the checker's label space: weight 1 everywhere, precedence
  // by label id (an arbitrary total order is admissible).
  u32 nl = PC_LAB_BASE + (u32)pc_nsyms + 1u;
  u32 *w  = (u32 *)malloc((size_t)nl * sizeof(u32));
  u32 *pr_ = (u32 *)malloc((size_t)nl * sizeof(u32));
  if (w == NULL || pr_ == NULL) { free(w); free(pr_); return PC_UNKNOWN; }
  for (u32 i = 0; i < nl; i++) { w[i] = 1u; pr_[i] = i; }
  KboConfig cfg = { w, pr_, nl, 1u };
  // Root set: all parsed formulas + this step's pair handles.
  u32 nb = pc_fill_roots(g_pc_roots, 2u * PC_MAX_STEPS);
  u32 base_pl = nb;
  for (int i = 0; i < npl; i++) {
    g_pc_roots[nb++] = pl[i];
    g_pc_roots[nb++] = pr[i];
  }
  u32 base_g = nb;
  g_pc_roots[nb++] = gl;
  g_pc_roots[nb++] = gr;
  int pc_deep = pc_deep_mode();
  u32 sel_cap = pc_deep ? 40000u : 400u;
  AtpState *s = thvm_atp_init(&cfg, sel_cap);
  int v = PC_UNKNOWN;
  u64 gc0 = gc_count();
  if (s != NULL) {
    s->gc_extra_roots = g_pc_roots;
    s->n_gc_extra_roots = nb;
    g_pc_roots_armed = 1;
    // Unfailing completion: the step theories are comm-heavy (lattice
    // equations); without E-face CPs an unorientable parent can never
    // participate and the entailment is undecidable for the session.
    thvm_atp_set_use_unfailing_cp(s, 1u);
    // Mixmost NF: goal joining must rewrite THROUGH the unorientable
    // equations (ordered E-steps), not only the oriented rules.
    thvm_atp_set_use_mixmost_nf(s, 1u);
    u8 ok = 1;
    for (int i = 0; i < npl && ok; i++) {
      // Read through the root slots: a collection during an earlier add
      // relocates them in place.
      ok = thvm_atp_add_equation(s, g_pc_roots[base_pl + 2u * (u32)i],
                                 g_pc_roots[base_pl + 2u * (u32)i + 1u]);
    }
    if (ok && thvm_atp_set_goal(s, g_pc_roots[base_g],
                                g_pc_roots[base_g + 1u])) {
      // A cp/orient/simp step's conclusion joins within a handful of
      // selections when the parents really derive it; a tight budget
      // keeps the whole-proof check inside the wall.  Heap bail: these
      // sessions share the global heap with the outer checker.
      u64 h0 = thvm_atp_heap_checkpoint();
      clock_t c0 = clock();
      AtpStatus st = ATP_RUNNING;
      long cl_cap = (pc_deep ? (g_pc_eq_boost ? 120 : 30) : 2) * CLOCKS_PER_SEC;
      // Deep sessions are GC-rooted now: let collections run instead of
      // bailing on growth (the 64MB bail was starving the budget --
      // lattice completions allocate that in under a second).
      u64 hp_cap = pc_deep ? ~0ull : (32u << 20);
      u32 k = 0;
      for (; k < sel_cap && st == ATP_RUNNING; k++) {
        st = thvm_atp_step(s);
        if ((thvm_atp_heap_checkpoint() - h0) > hp_cap) break;
        if ((clock() - c0) > cl_cap) break;
      }
      if (g_pc_eq_boost && getenv("THVM_PROOFCHECK_DBG") != NULL) {
        fprintf(stderr,
                "PCDBG boost session idx=%d npl=%d st=%d sels=%u secs=%.1f\n",
                g_pc_cur_idx, npl, (int)st, k,
                (double)(clock() - c0) / CLOCKS_PER_SEC);
      }
      if (st == ATP_PROVED) v = PC_VALID;
    }
    thvm_atp_free(s);
    g_pc_roots_armed = 0;
  }
  if (gc_count() != gc0) {
    // The session collected: the root slots hold the relocated
    // formulas -- write them back so every later step reads live Terms.
    pc_refresh_formulas(g_pc_roots);
    g_pc_eq_gc_refreshed = 1;
  }
  free(w);
  free(pr_);
  return v;
}

// --- propositional steps ---------------------------------------------
// An AVATAR closing record (avatar_sat_refutation) cites every split
// clause and branch contradiction: clauses over 0-ary symbols only.  Such
// a step is decided outright by the CDCL solver instead of the
// first-order routes.
// Ground atoms of any arity count as propositional variables too (an
// equation in either orientation as one): the abstraction only weakens
// the parents, so its refutation is a proof, but its model is no
// countermodel.  Parents may be conjunctions of clauses, an AVATAR
// definition spl <=> (ground clause) enters as its clauses, and any other
// quantifier-free ground formula (a conversion record's) by Tseitin
// names.
#define PC_PROP_LITS    524288
#define PC_PROP_VARS    131072
#define PC_PROP_BUCKETS 32768
#define PC_PROP_CLAUSES 131072
typedef struct {
  int  lits[PC_PROP_LITS];
  int  start[PC_PROP_CLAUSES + 1];
  u32  lab[PC_PROP_VARS];
  Term atom[PC_PROP_VARS];     // the ground atom or named formula; 0 if none
  u64  hash[PC_PROP_VARS];     // pc_prop_hash of atom
  int  head[PC_PROP_BUCKETS], next[PC_PROP_VARS];
  int  nl, nc, nv;
  int  vtrue;                  // the literal fixed true ($true), or 0
  u8   abstracted;             // a ground atom of positive arity was read
} PcProp;

static int pc_is_connective(u32 L) {
  return L >= PC_LAB_NOT && L <= PC_LAB_EX;
}

static u64 pc_prop_mix(u64 h) {
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 33;
  return h;
}

static u64 pc_prop_node_hash(u32 L, u64 a, u64 b) {
  return pc_prop_mix(pc_prop_mix(((u64)L << 1) ^ a) ^ b);
}

// Structural hash of a ground term or atom; an equation's sides commute.
static u64 pc_prop_hash(Term t) {
  if (term_tag(t) != TAG_CTR) {
    return pc_prop_mix(((u64)term_tag(t) << 56) ^ ((u64)term_ext(t) << 24) ^
                       (u64)term_val(t));
  }
  u32 L = term_ext(t);
  u32 n = term_ctr_n(t);
  u64 h = pc_prop_mix(((u64)L << 8) ^ (u64)n);
  if (L == PC_LAB_EQ && n == 2u) {
    return h + pc_prop_hash(term_ctr_at(t, 0)) + pc_prop_hash(term_ctr_at(t, 1));
  }
  for (u32 i = 0; i < n; i++) {
    h = pc_prop_mix(h ^ pc_prop_hash(term_ctr_at(t, i)));
  }
  return h;
}

// Most proof steps have only a handful of atoms. Build the index only
// when a ground core or a split conflict grows beyond a short scan.
#define PC_PROP_SCAN 32
static u32 pc_prop_bucket(u32 lab, u64 hash) {
  return (u32)pc_prop_mix(hash ^ lab) & (PC_PROP_BUCKETS - 1u);
}

static void pc_prop_link(PcProp *p, int v) {
  u32 bucket = pc_prop_bucket(p->lab[v], p->hash[v]);
  p->next[v] = p->head[bucket];
  p->head[bucket] = v;
}

static int pc_prop_name(PcProp *p, Term a, u32 lab, u64 h) {
  if (p->nv >= PC_PROP_VARS) {
    return -1;
  }
  int v = p->nv++;
  p->lab[v]  = lab;
  p->atom[v] = a;
  p->hash[v] = h;
  if (v == PC_PROP_SCAN) {
    memset(p->head, -1, sizeof p->head);
    for (int i = 0; i <= v; i++) {
      pc_prop_link(p, i);
    }
  } else if (v > PC_PROP_SCAN) {
    pc_prop_link(p, v);
  }
  return v;
}

// Only equations commute. A propositional name has no term.
static int pc_prop_find(const PcProp *p, Term a, u32 lab, u64 h) {
  int indexed = p->nv > PC_PROP_SCAN;
  int first = indexed ? p->head[pc_prop_bucket(lab, h)] : p->nv - 1;
  for (int v = first; v >= 0; v = indexed ? p->next[v] : v - 1) {
    Term b = p->atom[v];
    if (p->hash[v] != h || p->lab[v] != lab || (a == 0) != (b == 0)) {
      continue;
    }
    if (!a || term_eq_struct(a, b) ||
        (lab == PC_LAB_EQ && term_ctr_n(a) == 2u && term_ctr_n(b) == 2u &&
         term_eq_struct(term_ctr_at(a, 0), term_ctr_at(b, 1)) &&
         term_eq_struct(term_ctr_at(a, 1), term_ctr_at(b, 0)))) {
      return v;
    }
  }
  return -1;
}

static int pc_prop_var(PcProp *p, u32 lab) {
  int v = pc_prop_find(p, 0, lab, 0u);
  return v < 0 ? pc_prop_name(p, 0, lab, 0u) : v;
}

static int pc_prop_atom(PcProp *p, Term a, u64 h) {
  int v = pc_prop_find(p, a, term_ext(a), h);
  if (v >= 0) {
    return v;
  }
  p->abstracted = 1u;
  return pc_prop_name(p, a, term_ext(a), h);
}

// Literals of the disjunction `f` (negated when neg) into the open
// clause; 0 when `f` is not a clause of 0-ary or ground literals, *taut
// when a literal is true.
static int pc_prop_clause(PcProp *p, Term f, int neg, int *taut) {
  if (term_tag(f) != TAG_CTR) {
    return 0;
  }
  u32 L = term_ext(f);
  if (L == PC_LAB_OR && !neg) {
    for (u32 i = 0; i < term_ctr_n(f); i++) {
      if (!pc_prop_clause(p, term_ctr_at(f, i), 0, taut)) {
        return 0;
      }
    }
    return 1;
  }
  if (L == PC_LAB_NOT && term_ctr_n(f) == 1u) {
    Term a = term_ctr_at(f, 0);
    if (term_tag(a) != TAG_CTR || term_ext(a) == PC_LAB_OR) {
      return 0;
    }
    return pc_prop_clause(p, a, !neg, taut);
  }
  if (term_ctr_n(f) != 0u) {
    if ((L != PC_LAB_EQ && L < PC_LAB_BASE) || pc_is_connective(L) ||
        p->nl >= PC_PROP_LITS || pc_max_var(f) != 0u) {
      return 0;
    }
    int v = pc_prop_atom(p, f, pc_prop_hash(f));
    if (v < 0) {
      return 0;
    }
    p->lits[p->nl++] = neg ? -(v + 1) : (v + 1);
    return 1;
  }
  if (L == PC_LAB_TRUE || L == PC_LAB_FALSE) {
    *taut |= ((L == PC_LAB_TRUE) != (neg != 0));
    return 1;
  }
  if (L < PC_LAB_BASE || p->nl >= PC_PROP_LITS) {
    return 0;
  }
  int v = pc_prop_var(p, L);
  if (v < 0) {
    return 0;
  }
  p->lits[p->nl++] = neg ? -(v + 1) : (v + 1);
  return 1;
}

// The clauses of p decided by the CDCL solver (src/cdcl/; variable v is
// solver variable v): 1 satisfiable, 0 unsatisfiable, -1 past the
// conflict budget or out of memory.
#define PC_PROP_CONFLICTS 20000000u
static int pc_prop_cdcl(const PcProp *p, u32 conflicts) {
  Cdcl    *c    = cdcl_new();
  CdclLit *lits = NULL;
  int      r    = -1;
  if (c == NULL) {
    return -1;
  }
  for (int v = 0; v < p->nv; v++) {
    if (cdcl_new_var(c) == CDCL_NONE) {
      goto done;
    }
  }
  lits = (CdclLit *)malloc(((size_t)p->nl + 1u) * sizeof(CdclLit));
  if (lits == NULL) {
    goto done;
  }
  for (int k = 0; k < p->nc && c->ok; k++) {
    u32 n = 0u;
    for (int i = p->start[k]; i < p->start[k + 1]; i++) {
      int l = p->lits[i];
      lits[n++] = cdcl_lit((u32)((l > 0 ? l : -l) - 1), l < 0);
    }
    cdcl_add_clause(c, lits, n);
    if (c->oom) {
      goto done;
    }
  }
  r = c->ok ? cdcl_solve_simp(c, NULL, 0u, conflicts) : 0;
done:
  free(lits);
  cdcl_free(c);
  return r;
}

// Close the clause opened at `mark`; 0 past the clause table.
static int pc_prop_close(PcProp *p, int mark) {
  if (p->nc >= PC_PROP_CLAUSES) {
    return 0;
  }
  p->start[p->nc++] = mark;
  return 1;
}

static int pc_prop_add(PcProp *p, const int *l, int n) {
  if (p->nl + n > PC_PROP_LITS) {
    return 0;
  }
  int mark = p->nl;
  for (int i = 0; i < n; i++) {
    p->lits[p->nl++] = l[i];
  }
  return pc_prop_close(p, mark);
}

// A variable no lookup finds: the name of $true.
static int pc_prop_fresh(PcProp *p) {
  return pc_prop_name(p, 0, PC_NOT_FOUND, 0u) + 1;
}

// The literal standing for the quantifier-free ground formula `f`, its
// definition clauses added; 0 when `f` is not such a formula.  Equal
// subformulas share one Tseitin name (*h: f's structural hash), so a
// conversion record and its parent meet on their common parts.
static int pc_prop_lit(PcProp *p, Term f, u64 *h) {
  if (term_tag(f) != TAG_CTR) {
    return 0;
  }
  u32 L = term_ext(f);
  u32 n = term_ctr_n(f);
  switch (L) {
    case PC_LAB_NOT: {
      if (n != 1u) {
        return 0;
      }
      u64 ha = 0u;
      int a  = pc_prop_lit(p, term_ctr_at(f, 0), &ha);
      *h = pc_prop_node_hash(L, ha, 0u);
      return -a;
    }
    case PC_LAB_AND:
    case PC_LAB_OR:
    case PC_LAB_IMP:
    case PC_LAB_IFF: {
      if (n != 2u) {
        return 0;
      }
      u64 ha = 0u, hb = 0u;
      int a = pc_prop_lit(p, term_ctr_at(f, 0), &ha);
      int b = (a != 0) ? pc_prop_lit(p, term_ctr_at(f, 1), &hb) : 0;
      if (b == 0) {
        return 0;
      }
      *h = pc_prop_node_hash(L, ha, hb);
      int t = pc_prop_find(p, f, L, *h);
      if (t >= 0) {
        return t + 1;
      }
      t = pc_prop_name(p, f, L, *h) + 1;
      if (t == 0) {
        return 0;
      }
      if (L == PC_LAB_IMP) {
        a = -a;
      }
      int ok;
      if (L == PC_LAB_AND) {
        ok = pc_prop_add(p, (const int[]){ -t, a }, 2) &&
             pc_prop_add(p, (const int[]){ -t, b }, 2) &&
             pc_prop_add(p, (const int[]){ t, -a, -b }, 3);
      } else if (L == PC_LAB_IFF) {
        ok = pc_prop_add(p, (const int[]){ -t, -a, b }, 3) &&
             pc_prop_add(p, (const int[]){ -t, a, -b }, 3) &&
             pc_prop_add(p, (const int[]){ t, a, b }, 3) &&
             pc_prop_add(p, (const int[]){ t, -a, -b }, 3);
      } else {
        ok = pc_prop_add(p, (const int[]){ -t, a, b }, 3) &&
             pc_prop_add(p, (const int[]){ t, -a }, 2) &&
             pc_prop_add(p, (const int[]){ t, -b }, 2);
      }
      return ok ? t : 0;
    }
    case PC_LAB_TRUE:
    case PC_LAB_FALSE: {
      if (n != 0u) {
        return 0;
      }
      if (p->vtrue == 0) {
        p->vtrue = pc_prop_fresh(p);
        if (p->vtrue == 0 || !pc_prop_add(p, &p->vtrue, 1)) {
          return 0;
        }
      }
      *h = pc_prop_node_hash(L, 0u, 0u);
      return (L == PC_LAB_TRUE) ? p->vtrue : -p->vtrue;
    }
    default:
      break;
  }
  if (pc_is_connective(L)) {
    return 0;
  }
  int v = -1;
  if (n == 0u) {
    if (L >= PC_LAB_BASE) {
      *h = pc_prop_node_hash(L, 0u, 0u);
      v  = pc_prop_var(p, L);
    }
  } else if ((L == PC_LAB_EQ || L >= PC_LAB_BASE) && pc_max_var(f) == 0u) {
    *h = pc_prop_hash(f);
    v  = pc_prop_atom(p, f, *h);
  }
  return v + 1;
}

// The Tseitin literal of `f` (negated when neg) as a unit clause.
static int pc_prop_unit(PcProp *p, Term f, int neg) {
  u64 h = 0u;
  int r = pc_prop_lit(p, f, &h);
  if (neg) {
    r = -r;
  }
  return r != 0 && pc_prop_add(p, &r, 1);
}

// A parent into clauses: a clause, a conjunction of them, the AVATAR
// definition A <=> C of a 0-ary A by a ground clause C (as ~A | C and
// A | ~l for each literal l of C), or else the Tseitin literal of a
// quantifier-free ground formula as a unit.  0 when `f` is none of these.
static int pc_prop_formula(PcProp *p, Term f) {
  if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_AND &&
      term_ctr_n(f) == 2u) {
    return pc_prop_formula(p, term_ctr_at(f, 0)) &&
           pc_prop_formula(p, term_ctr_at(f, 1));
  }
  if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_IFF &&
      term_ctr_n(f) == 2u) {
    Term a = term_ctr_at(f, 0);
    if (term_tag(a) != TAG_CTR || term_ctr_n(a) != 0u ||
        term_ext(a) < PC_LAB_BASE || pc_is_connective(term_ext(a))) {
      return 0;
    }
    int va = pc_prop_var(p, term_ext(a));
    int taut = 0, mark = p->nl;
    if (va < 0 || !pc_prop_clause(p, term_ctr_at(f, 1), 0, &taut) || taut ||
        p->nl + 3 * (p->nl - mark) + 1 > PC_PROP_LITS) {
      p->nl = mark;
      return pc_prop_unit(p, f, 0);
    }
    int end = p->nl;
    p->lits[p->nl++] = -(va + 1);
    if (!pc_prop_close(p, mark)) {
      return 0;
    }
    for (int k = mark; k < end; k++) {
      int m = p->nl;
      p->lits[p->nl++] = va + 1;
      p->lits[p->nl++] = -p->lits[k];
      if (!pc_prop_close(p, m)) {
        return 0;
      }
    }
    return 1;
  }
  int taut = 0, mark = p->nl;
  if (!pc_prop_clause(p, f, 0, &taut)) {
    p->nl = mark;
    return pc_prop_unit(p, f, 0);
  }
  if (taut) {
    p->nl = mark;
    return 1;
  }
  return pc_prop_close(p, mark);
}

// parents |= concl over ground clauses: VALID when parents plus the
// negated conclusion are unsatisfiable; INVALID on a model when every
// atom is 0-ary (the formulas have no variables, so it is a genuine
// countermodel); UNKNOWN when a formula is not such a clause, an atom
// of positive arity was abstracted, or the budget runs out.
static int pc_prop_entails(Term *parents, int np, Term concl) {
  if (np < 1) {
    return PC_UNKNOWN;
  }
  PcProp *p = (PcProp *)malloc(sizeof *p);
  if (p == NULL) {
    return PC_UNKNOWN;
  }
  p->nl = p->nc = p->nv = p->vtrue = 0;
  p->abstracted = 0u;
  int ok = 1;
  for (int i = 0; i < np && ok; i++) {
    ok = pc_prop_formula(p, parents[i]);
  }
  if (ok && concl != 0) {
    // ~(l1 | .. | lk) as the units ~l1 .. ~lk.
    int taut = 0, mark = p->nl;
    ok = pc_prop_clause(p, concl, 0, &taut);
    if (taut) {
      ok = 0;
    }
    if (ok) {
      for (int k = mark; ok && k < p->nl; k++) {
        p->lits[k] = -p->lits[k];
        ok = pc_prop_close(p, k);
      }
    } else if (!taut) {
      p->nl = mark;
      ok = pc_prop_unit(p, concl, 1);
    }
  }
  int v = PC_UNKNOWN;
  if (ok) {
    p->start[p->nc] = p->nl;
    int r = pc_prop_cdcl(p, PC_PROP_CONFLICTS);
    v = (r == 0) ? PC_VALID : (r == 1 && !p->abstracted) ? PC_INVALID
                                                         : PC_UNKNOWN;
  }
  free(p);
  return v;
}

// --- guarded steps -------------------------------------------------
// AVATAR's records carry their split assumptions as 0-ary literals
// (h(a) = b | ~spl9).  When every 0-ary literal of every parent
// reappears in the conclusion, the parents entail the conclusion if they
// do with those literals removed throughout: a model either makes one
// of the conclusion's 0-ary literals true, or falsifies every parent's
// and so satisfies the stripped parents and with them the stripped
// conclusion.  The stripped step then reaches the equational routes as
// the inference it records.
#define PC_GUARD_LITS 256
typedef struct {
  Term lit[PC_GUARD_LITS];     // the literals of positive arity
  int  g[PC_GUARD_LITS];       // the 0-ary literals, +-label
  int  nl, ng;
  u8   taut;
} PcGuardSplit;

// The literals of the clause `f` into s; $false disjuncts drop.  0 when
// `f` is not a clause.
static int pc_guard_split(Term f, PcGuardSplit *s) {
  if (term_tag(f) != TAG_CTR) {
    return 0;
  }
  u32 L = term_ext(f);
  if (L == PC_LAB_OR) {
    for (u32 i = 0; i < term_ctr_n(f); i++) {
      if (!pc_guard_split(term_ctr_at(f, i), s)) {
        return 0;
      }
    }
    return 1;
  }
  Term a   = f;
  int  neg = 0;
  if (L == PC_LAB_NOT && term_ctr_n(f) == 1u) {
    a   = term_ctr_at(f, 0);
    neg = 1;
    if (term_tag(a) != TAG_CTR) {
      return 0;
    }
    L = term_ext(a);
  }
  if (pc_is_connective(L)) {
    return 0;
  }
  if (term_ctr_n(a) == 0u) {
    if (L == PC_LAB_TRUE || L == PC_LAB_FALSE) {
      s->taut |= ((L == PC_LAB_TRUE) != (neg != 0));
      return 1;
    }
    if (L < PC_LAB_BASE || s->ng >= PC_GUARD_LITS) {
      return 0;
    }
    s->g[s->ng++] = neg ? -(int)L : (int)L;
    return 1;
  }
  if (s->nl >= PC_GUARD_LITS) {
    return 0;
  }
  s->lit[s->nl++] = f;
  return 1;
}

static Term pc_guard_join(const PcGuardSplit *s) {
  if (s->nl == 0) {
    return 0;
  }
  Term t = s->lit[s->nl - 1];
  for (int i = s->nl - 2; i >= 0; i--) {
    t = fol_mk_or(s->lit[i], t);
  }
  return t;
}

static int pc_entails(Term *parents_in, int np, Term concl_in);
static int pc_guard_depth = 0;
static int pc_guard_resolve_unit(const PcGuardSplit *unit, const PcGuardSplit *clause,
                                 const PcGuardSplit *goal);

// VALID when the stripped step is; UNKNOWN otherwise (the stripped
// step is a sufficient condition only).
static int pc_guard_entails(Term *parents, int np, Term concl) {
  if (pc_guard_depth > 0 || np < 1) {
    return PC_UNKNOWN;
  }
  PcGuardSplit *sp = (PcGuardSplit *)calloc((size_t)np + 1u, sizeof *sp);
  if (sp == NULL) {
    return PC_UNKNOWN;
  }
  PcGuardSplit *cs = &sp[np];
  Term sparent[PC_MAX_PARENTS];
  int  v      = PC_UNKNOWN;
  int  nguard = 0;
  int  ns     = 0;
  if (concl != 0 && (!pc_guard_split(concl, cs) || cs->taut)) {
    goto finish;
  }
  nguard = cs->ng;
  for (int i = 0; i < np; i++) {
    if (!pc_guard_split(parents[i], &sp[i])) {
      goto finish;
    }
    for (int k = 0; k < sp[i].ng; k++) {
      int found = 0;
      for (int m = 0; m < cs->ng && !found; m++) {
        found = (cs->g[m] == sp[i].g[k]);
      }
      if (!found) {
        goto finish;
      }
    }
    nguard += sp[i].ng;
  }
  if (np == 2 && (pc_guard_resolve_unit(&sp[0], &sp[1], cs) ||
                  pc_guard_resolve_unit(&sp[1], &sp[0], cs))) {
    v = PC_VALID;
    goto finish;
  }
  if (nguard == 0) {
    goto finish;
  }
  for (int i = 0; i < np; i++) {
    if (sp[i].taut) {
      continue;
    }
    if (sp[i].nl == 0) {
      v = PC_VALID;               // the parent is its 0-ary literals alone
      goto finish;
    }
    sparent[ns++] = pc_guard_join(&sp[i]);
  }
  if (ns > 0) {
    pc_guard_depth++;
    v = pc_entails(sparent, ns, pc_guard_join(cs));
    pc_guard_depth--;
    if (v != PC_VALID) {
      v = PC_UNKNOWN;
    }
  }
finish:
  free(sp);
  return v;
}

// --- clausal superposition steps -------------------------------------
// A superposition or demodulation record from two clauses: an equation
// s = t of one parent rewrites a non-variable subterm u of a literal of
// the other, u unifying with s; the result is both parents' other
// literals and the rewritten one, under the unifier.  The step holds
// when the result subsumes the conclusion (an instance of it has only
// literals of the conclusion): the parents entail the result, and the
// result its instances.  The FO route misses such steps when the
// equation is stated smaller side first (GRP305-1: sk_c6 =
// multiply(sk_c6,sk_c4) into a two-literal clause).
#define PC_SUP_LITS 32
#define PC_VARIANT_LITS 256

// The literals of the clause `f` into out; 0 when `f` is not a clause.
static int pc_clause_read(Term f, Term *out, int *n, int cap, int drop_false) {
  if (term_tag(f) != TAG_CTR) {
    return 0;
  }
  u32 L = term_ext(f);
  if (drop_false && L == PC_LAB_FALSE && !term_ctr_n(f)) {
    return 1;
  }
  if (L == PC_LAB_OR) {
    for (u32 i = 0; i < term_ctr_n(f); i++) {
      if (!pc_clause_read(term_ctr_at(f, i), out, n, cap, drop_false)) {
        return 0;
      }
    }
    return 1;
  }
  Term a = f;
  if (L == PC_LAB_NOT && term_ctr_n(f) == 1u) {
    a = term_ctr_at(f, 0);
    if (term_tag(a) != TAG_CTR) {
      return 0;
    }
  }
  u32 La = term_ext(a);
  if (pc_is_connective(La) || La == PC_LAB_TRUE || La == PC_LAB_FALSE ||
      *n >= cap) {
    return 0;
  }
  out[(*n)++] = f;
  return 1;
}

static int pc_clause_lits(Term f, Term *out, int *n) {
  return pc_clause_read(f, out, n, PC_SUP_LITS, 0);
}

static int pc_variant_lits(Term f, Term *out, int *n) {
  return pc_clause_read(f, out, n, PC_VARIANT_LITS, 0);
}

static Term pc_lit_atom(Term l, int *neg) {
  *neg = (term_ext(l) == PC_LAB_NOT);
  return *neg ? term_ctr_at(l, 0) : l;
}

// A ground clause valid in the theory of equality: congruence closure
// (src/fol/scc.c) refutes its negated literals.  The premise-free
// theory(equality) steps of Vampire's acc=on conflicts are such clauses.
static int pc_cc_valid(Term concl) {
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (concl == 0 || pc_max_var(concl) != 0u || !pc_clause_lits(concl, lits, &n) || n == 0) {
    return 0;
  }
  FolScc *cc = fol_scc_new();
  if (cc == NULL) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    int neg;
    Term a = pc_lit_atom(lits[i], &neg);
    fol_scc_add(cc, (FolLit){ .atom = a, .sign = (u8)(neg ? 0u : 1u) }, i);
  }
  int ok = !cc->oom && fol_scc_unsat(cc);
  fol_scc_free(cc);
  return ok;
}

// Some instance of the literals r[k..nr) under `sub` lies in c[0..nc).
static int pc_lits_subsume(const Term *r, int k, int nr, const Term *c, int nc,
                           const RewriteSubst *sub) {
  if (k == nr) {
    return 1;
  }
  int  rn;
  Term ra = pc_lit_atom(r[k], &rn);
  u8   req = (term_ext(ra) == PC_LAB_EQ && term_ctr_n(ra) == 2u);
  for (int j = 0; j < nc; j++) {
    int  cn;
    Term ca = pc_lit_atom(c[j], &cn);
    if (cn != rn || term_ext(ca) != term_ext(ra)) {
      continue;
    }
    for (int flip = 0; flip < (req ? 2 : 1); flip++) {
      RewriteSubst s2 = *sub;
      u8 ok;
      if (flip) {
        ok = thvm_match(term_ctr_at(ra, 0), term_ctr_at(ca, 1), &s2) &&
             thvm_match(term_ctr_at(ra, 1), term_ctr_at(ca, 0), &s2);
      } else {
        ok = thvm_match(ra, ca, &s2);
      }
      if (ok && pc_lits_subsume(r, k + 1, nr, c, nc, &s2)) {
        return 1;
      }
    }
  }
  return 0;
}

// `t` with every occurrence of `from` replaced by `to`.
static Term pc_replace_all(Term t, Term from, Term to) {
  if (term_eq_struct(t, from)) {
    return to;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u ||
      term_ctr_n(t) > REWRITE_MAX_ARITY) {
    return t;
  }
  u32  n  = term_ctr_n(t);
  u8   ch = 0u;
  Term kids[REWRITE_MAX_ARITY];
  for (u32 i = 0; i < n; i++) {
    kids[i] = pc_replace_all(term_ctr_at(t, i), from, to);
    ch |= (kids[i] != term_ctr_at(t, i));
  }
  return ch ? term_new_ctr(term_ext(t), kids, n) : t;
}

static int pc_lits_subsume0(const Term *r, int nr, const Term *c, int nc) {
  RewriteSubst none;
  memset(&none, 0, sizeof none);
  return pc_lits_subsume(r, 0, nr, c, nc, &none);
}

// Binary resolution of two clauses on complementary unifiable literals,
// the result checked as for superposition.
static int pc_clause_res_at(const Term *la, int na, const Term *lb, int nb,
                            const Term *lc, int nc, u32 offset) {
  Term eb[PC_SUP_LITS];
  for (int k = 0; k < nb; k++) {
    eb[k] = thvm_rename_vars(lb[k], offset);
  }
  for (int i = 0; i < na; i++) {
    int  ni;
    Term ai = pc_lit_atom(la[i], &ni);
    for (int j = 0; j < nb; j++) {
      int  nj;
      Term aj = pc_lit_atom(eb[j], &nj);
      if (ni == nj || term_ext(ai) != term_ext(aj)) {
        continue;
      }
      // Equality may have been printed in opposite orientations in the
      // two clauses. The alternative unifier must also match the residue.
      Term left, right;
      int orientations = pc_plain_eq(aj, &left, &right) ? 2 : 1;
      for (int flip = 0; flip < orientations; flip++) {
        Term pivot = flip ? term_new_ctr(PC_LAB_EQ, (Term[]){right, left}, 2u) : aj;
        RewriteSubst sub;
        memset(&sub, 0, sizeof sub);
        if (!thvm_unify(ai, pivot, &sub)) {
          continue;
        }
        Term r[PC_SUP_LITS];
        int  nr = 0;
        for (int k = 0; k < na; k++) {
          if (k != i) {
            r[nr++] = thvm_unify_apply(la[k], &sub);
          }
        }
        for (int k = 0; k < nb; k++) {
          if (k != j) {
            r[nr++] = thvm_unify_apply(eb[k], &sub);
          }
        }
        if (pc_lits_subsume0(r, nr, lc, nc)) {
          return PC_VALID;
        }
      }
    }
  }
  return PC_UNKNOWN;
}

static int pc_clause_res(const Term *la, int na, const Term *lb, int nb,
                         const Term *lc, int nc) {
  return pc_clause_res_at(la, na, lb, nb, lc, nc, REWRITE_MAX_VAR / 2);
}

static int pc_clause_rewrite(const Term *la, int na, const Term *lb, int nb,
                              const Term *lc, int nc, int single_site) {
  if (!na || !nb || !nc || na + nb - 1 > PC_SUP_LITS) {
    return PC_UNKNOWN;
  }
  for (int from = 0; from < 2; from++) {
    const Term *le = from ? lb : la;
    const Term *lt = from ? la : lb;
    int ne = from ? nb : na;
    int nt = from ? na : nb;
    Term ee[PC_SUP_LITS];
    for (int k = 0; k < ne; k++) {
      if (pc_max_var(le[k]) > REWRITE_MAX_VAR / 2) {
        return PC_UNKNOWN;
      }
      ee[k] = thvm_rename_vars(le[k], REWRITE_MAX_VAR / 2);
    }
    for (int i = 0; i < nt; i++) {
      if (pc_max_var(lt[i]) > REWRITE_MAX_VAR / 2) {
        return PC_UNKNOWN;
      }
    }
    for (int e = 0; e < ne; e++) {
      if (term_ext(ee[e]) != PC_LAB_EQ || term_ctr_n(ee[e]) != 2u) {
        continue;
      }
      for (int side = 0; side < 2; side++) {
        Term s = term_ctr_at(ee[e], side);
        Term t = term_ctr_at(ee[e], 1 - side);
        if (term_tag(s) == TAG_FVR) {
          continue;
        }
        for (int i = 0; i < nt; i++) {
          int  neg;
          Term atom = pc_lit_atom(lt[i], &neg);
          if (pc_size_capped(atom, 257u) > 256u) {
            continue;
          }
          for (u32 p = 1;; p++) {
            u32  k = p;
            Term u = pc_pre_at(atom, &k);
            if (u == 0) {
              break;
            }
            if (term_tag(u) == TAG_FVR) {
              continue;
            }
            RewriteSubst sub;
            memset(&sub, 0, sizeof sub);
            if (!thvm_unify(s, u, &sub)) {
              continue;
            }
            // The rewrite at p alone; then (a demodulation record) at
            // every occurrence of the instance in the literal, and in
            // the whole clause.
            Term us = thvm_unify_apply(u, &sub);
            Term ts = thvm_unify_apply(t, &sub);
            for (int mode = 0; mode < (single_site ? 1 : 3); mode++) {
              Term r[PC_SUP_LITS];
              int  nr = 0;
              for (int j = 0; j < nt; j++) {
                if (j != i) {
                  Term lj = thvm_unify_apply(lt[j], &sub);
                  r[nr++] = (mode == 2) ? pc_replace_all(lj, us, ts) : lj;
                }
              }
              Term na2;
              if (mode == 0) {
                k   = p;
                na2 = thvm_unify_apply(pc_pre_put(atom, &k, t), &sub);
              } else {
                na2 = pc_replace_all(thvm_unify_apply(atom, &sub), us, ts);
              }
              r[nr++] = neg ? fol_mk_not(na2) : na2;
              for (int j = 0; j < ne; j++) {
                if (j != e) {
                  r[nr++] = thvm_unify_apply(ee[j], &sub);
                }
              }
              if (pc_lits_subsume0(r, nr, lc, nc)) {
                return PC_VALID;
              }
            }
          }
        }
      }
    }
  }
  return PC_UNKNOWN;
}

#include "atp_cli/unit_demod.c"

// Check a unit rewrite under the predicate heads. Keep the signs and
// literal order, including unchanged guards that constrain the source.
static int pc_clause_demod(Term rule, const Term *src, const Term *dst, int n) {
  Term l, r;
  if (pc_tff_seen || !pc_plain_eq(rule, &l, &r)) {
    return 0;
  }
  for (int dir = 0; dir < 2; dir++) {
    Term left = dir ? r : l, right = dir ? l : r;
    if (term_tag(left) != TAG_CTR) {
      continue;
    }
    RewriteSubst source = {{0}};
    u8 changed = 0u;
    int i = 0;
    for (; i < n; i++) {
      int sx, sy;
      Term x = pc_lit_atom(src[i], &sx), y = pc_lit_atom(dst[i], &sy);
      u32 arity = term_ctr_n(x);
      if (sx != sy || term_ext(x) != term_ext(y) ||
          arity != term_ctr_n(y) || arity > ATP_WALK_INL) {
        break;
      }
      PcDemodSite local[ATP_WALK_INL];
      for (u32 j = 0u; j < arity; j++) {
        local[arity - j - 1u] = (PcDemodSite){term_ctr_at(x, j), term_ctr_at(y, j)};
      }
      if (!pc_demod_walk(left, right, local, arity, &source, &changed)) {
        break;
      }
    }
    if (i == n && changed) {
      return 1;
    }
  }
  return 0;
}

static int pc_is_or(Term t) {
  return term_tag(t) == TAG_CTR && term_ext(t) == PC_LAB_OR;
}

static int pc_clause_sup(Term pa, Term pb, Term concl) {
  // A split may leave an explicit $false disjunct at the pivot.
  if (pc_is_or(pa)) {
    pa = pc_simp_tf(pa);
  }
  if (pc_is_or(pb)) {
    pb = pc_simp_tf(pb);
  }
  if (concl && pc_is_or(concl)) {
    concl = pc_simp_tf(concl);
  }
  Term la[PC_SUP_LITS], lb[PC_SUP_LITS], lc[PC_SUP_LITS];
  int  na = 0, nb = 0, nc = 0;
  int  empty = concl == 0 || pc_is_false(concl);
  if (!pc_clause_lits(pa, la, &na) || !pc_clause_lits(pb, lb, &nb) ||
      (!empty && !pc_clause_lits(concl, lc, &nc)) || na + nb - 1 > PC_SUP_LITS) {
    return PC_UNKNOWN;
  }
  if ((na == 1 && nb == nc && pc_clause_demod(la[0], lb, lc, nc)) ||
      (nb == 1 && na == nc && pc_clause_demod(lb[0], la, lc, nc))) {
    return PC_VALID;
  }
  // Resolution can split its variable bank at the first free slot of
  // the left parent. Superposition still renames by half the bank.
  u32 va = pc_max_var(pa), vb = pc_max_var(pb);
  if (va > REWRITE_MAX_VAR || vb > REWRITE_MAX_VAR - va) {
    return PC_UNKNOWN;
  }
  if (empty) {
    // Wide unit pivots cannot fall back to saturation. Require the two
    // cited units themselves to unify with opposite signs.
    int neg;
    if (na != 1 || nb != 1 ||
        term_ctr_n(pc_lit_atom(la[0], &neg)) <= REWRITE_MAX_ARITY ||
        term_ctr_n(pc_lit_atom(lb[0], &neg)) <= REWRITE_MAX_ARITY) {
      return PC_UNKNOWN;
    }
    return pc_clause_res_at(la, na, lb, nb, NULL, 0, va);
  }
  if (pc_clause_res_at(la, na, lb, nb, lc, nc, va) == PC_VALID) {
    return PC_VALID;
  }
  if (va > REWRITE_MAX_VAR / 2 || vb > REWRITE_MAX_VAR / 2) {
    return PC_UNKNOWN;
  }
  return pc_clause_rewrite(la, na, lb, nb, lc, nc, 0);
}

static u8 pc_unit_demod(Term rule, Term src, Term dst) {
  Term l, r, a, b, c, d;
  int sn, dn;
  if (!pc_plain_eq(rule, &l, &r) ||
      !pc_plain_eq(pc_lit_atom(src, &sn), &a, &b) ||
      !pc_plain_eq(pc_lit_atom(dst, &dn), &c, &d) || sn != dn) {
    return 0u;
  }
  return pc_demod_eq(l, r, a, b, c, d);
}

// A folding record can cite a source, a rule and a sequence of ground
// definitions. Contract the cited terms in order before replaying the rule.
static int pc_unit_rewrite(const Term *parents, int np, Term concl) {
  if (np < 2 || !concl || pc_size_capped(parents[0], 257u) > 256u ||
      pc_size_capped(parents[1], 257u) > 256u || pc_size_capped(concl, 257u) > 256u) {
    return PC_UNKNOWN;
  }
  Term a = parents[0], b = parents[1];
  for (int i = 2; i < np; i++) {
    Term l, r;
    if (!pc_plain_eq(parents[i], &l, &r) || term_tag(r) != TAG_CTR ||
        term_ctr_n(r) != 0u || term_ext(r) < PC_LAB_BASE ||
        term_tag(l) != TAG_CTR || term_ext(l) < PC_LAB_BASE ||
        pc_max_var(l) != 0u) {
      return PC_UNKNOWN;
    }
    a = pc_replace_all(a, l, r);
    b = pc_replace_all(b, l, r);
  }
  return pc_clause_sup(a, b, concl);
}

// parents |= concl  (concl==0 means the conclusion is $false).
static int pc_is_cur_step_formula(Term f);   // defined with PcStep
static int pc_entails(Term *parents_in, int np, Term concl_in) {
  // Unit (dis)equations under a universal prefix read as their matrix
  // (free variables are universal): Vampire prints ! [X0] : (l = r),
  // and only the matrix shape reaches the equational routes.
  Term parents[PC_MAX_PARENTS];
  for (int i = 0; i < np && i < PC_MAX_PARENTS; i++) parents[i] = pc_strip_forall(parents_in[i]);
  Term concl = (concl_in != 0) ? pc_strip_forall(concl_in) : 0;
  for (int i = 0; concl != 0 && i < np; i++) {
    if (term_eq_struct(parents[i], concl)) {
      return PC_VALID;            // a record restated (a skolemisation with no existential)
    }
  }
  {
    int pv = pc_prop_entails(parents, np, concl);
    if (pv != PC_UNKNOWN) return pv;
  }
  if (np == 0 && pc_cc_valid(concl)) {
    return PC_VALID;
  }
  // After a heap relocation the handles are re-fetched from pc_steps --
  // valid only when the caller's conclusion IS the current step's formula.
  int concl_is_step = pc_is_cur_step_formula(concl_in);
  u64 entry_gc = gc_count();
  // The FO route reads the caller's (unstripped) handles, re-fetched
  // after any relocation in the strict equational fallthrough.
  Term fo_par[PC_MAX_PARENTS];
  for (int i = 0; i < np && i < PC_MAX_PARENTS; i++) fo_par[i] = parents_in[i];
  Term fo_concl = concl_in;
  int fo_quick = 0;
  {
    int gv = pc_guard_entails(parents, np, concl);
    if (gv != PC_UNKNOWN) return gv;
    if (gc_count() != entry_gc) {
      Term rp[PC_MAX_PARENTS];
      Term c2 = concl_in;
      if (!concl_is_step || !pc_refresh_step_handles(rp, np, &c2)) {
        return PC_UNKNOWN;
      }
      for (int i = 0; i < np; i++) {
        fo_par[i]  = rp[i];
        parents[i] = pc_strip_forall(rp[i]);
      }
      fo_concl = c2;
      concl    = pc_strip_forall(c2);
      entry_gc = gc_count();
    }
  }
  // All-equational steps: settle by completion or abstain -- the FO
  // route on a pure-equation step burns seconds to heap-exhaustion per
  // step and never answers (the LAT171-1 whole-proof wall blowout).
  {
    Term l, r;
    u8 alleq = 1;
    if (concl != 0 && !pc_plain_eq(concl, &l, &r) &&
        !(term_tag(concl) == TAG_CTR && term_ext(concl) == PC_LAB_NOT &&
          term_ctr_n(concl) == 1 &&
          pc_plain_eq(term_ctr_at(concl, 0), &l, &r))) {
      alleq = 0;
    }
    for (int i = 0; alleq && i < np; i++) {
      Term f = parents[i];
      if (pc_plain_eq(f, &l, &r)) continue;
      if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_NOT &&
          term_ctr_n(f) == 1 && pc_plain_eq(term_ctr_at(f, 0), &l, &r)) {
        continue;                    // disequation parent: still equational
      }
      alleq = 0;
    }
    if (alleq) {
      if (np == 2 && concl &&
          (pc_unit_demod(parents[0], parents[1], concl) ||
           pc_unit_demod(parents[1], parents[0], concl))) {
        return PC_VALID;
      }
      // 1. Syntactic settles (pair alpha/instance, one-step rewrite):
      // cheap, deterministic, allocation-light.
      int v = pc_entails_eq(parents, np, concl, 0);
      if (v != PC_UNKNOWN) return v;
      if (pc_unit_rewrite(parents, np, concl) == PC_VALID) {
        return PC_VALID;
      }
      // 2. Focused cp-cone routes: the 2-parent completion under-derives
      // a recorded `cp` because the pair is R-NORMALISED -- the
      // demodulators that normalise are OTHER rules.  Reproduce the
      // inference directly (superpose the 2 parents / fold treatment
      // into the parent pair, normalise with the prior records) instead
      // of re-deriving the whole theory.  These run BEFORE any engine
      // session: a session on a hard step can blow the heap
      // (longjmp past this frame) and rob them of steps they settle
      // instantly.
      if (concl != 0 && g_pc_cur_idx >= 0) {
        v = pc_check_cp(parents, np, concl);
        if (v != PC_UNKNOWN) return v;
      }
      // 3. Two-parent completion session.
      u64 eq_gc0 = gc_count();
      v = pc_entails_eq(parents, np, concl, 1);
      if (v != PC_UNKNOWN) return v;
      if (pc_strict()) {
        // Strict: a step must follow from ITS premises (ProoVer: "each
        // intermediate step correctly follows from its premises"; an
        // external ATP may see "only that step and its stated
        // premises").  No axiom augmentation; instead let the FO route
        // below search the CITED premises for a proof or a countermodel.
        if (gc_count() != entry_gc) {
          Term rp2[PC_MAX_PARENTS];
          Term c2 = concl_in;
          if (!concl_is_step || !pc_refresh_step_handles(rp2, np, &c2)) {
            return PC_UNKNOWN;
          }
          for (int i = 0; i < np; i++) fo_par[i] = rp2[i];
          fo_concl = pc_is_false(c2) ? 0 : c2;
        }
        fo_quick = 1;
        goto fo_route;
      }
      if (concl == 0) return v;
      // A rooted eq-session collection relocated the heap: pc_steps was
      // refreshed through g_pc_roots (pc_refresh_formulas), but THIS
      // frame's parents/concl handles are stale from-space Terms -- the
      // axiom-augmented fallback below would read garbage (the 3
      // residual GRP706-1 abstains: every one a deep 30s/40k-selection
      // session that collected).  Re-fetch the live handles from
      // pc_steps before any further route touches them.
      Term rp[PC_MAX_PARENTS];
      if (gc_count() != eq_gc0) {
        if (!concl_is_step || !pc_refresh_step_handles(rp, np, &concl)) {
          return PC_UNKNOWN;   // cannot refresh: abstain, don't read garbage
        }
        for (int i = 0; i < np; i++) parents[i] = pc_strip_forall(rp[i]);
        concl = pc_strip_forall(concl);
        eq_gc0  = gc_count();
      }
      // 4. Axiom-augmented fallback (sound, weaker provenance):
      // treatment rewrites inside orient records are not separately
      // recorded, and their demodulators can live OUTSIDE the proof
      // cone entirely (GRP706-1 t769119's f/ld swap) -- only
      // re-deriving from the axioms reaches those.
      Term apl[PC_MAX_PARENTS], apr[PC_MAX_PARENTS];
      u32 na = pc_axiom_pairs(apl, apr, PC_AUG_PAIRS);
      if (na > 0) {
        // Parents first, axioms fill the list up to PC_AUG_PAIRS.
        Term aug[PC_MAX_PARENTS];
        int n2 = 0;
        for (int i = 0; i < np && n2 < PC_MAX_PARENTS; i++) {
          aug[n2++] = parents[i];
        }
        for (u32 i = 0; i < na && n2 < PC_AUG_PAIRS; i++) {
          Term k[2] = { apl[i], apr[i] };
          aug[n2++] = term_new_ctr(PC_LAB_EQ, k, 2);
        }
        v = pc_entails_eq(aug, n2, concl, 1);
        // Same staleness hazard after the second session.
        if (gc_count() != eq_gc0) {
          if (!concl_is_step || !pc_refresh_step_handles(rp, np, &concl)) {
            return v == PC_VALID ? v : PC_UNKNOWN;
          }
          for (int i = 0; i < np; i++) parents[i] = pc_strip_forall(rp[i]);
          concl = pc_strip_forall(concl);
        }
      }
      // 5. Last resort (deep mode): the axiom-augmented completion
      // again with a raised CLOCK cap, so the deterministic selection
      // cap is the binding budget -- the plain 30s clock bail cuts the
      // t769119-class re-derivation off at a machine-load-dependent
      // selection count (the run-to-run VALID/UNKNOWN flap).
      if (v == PC_UNKNOWN && concl != 0 && pc_deep_mode()) {
        na = pc_axiom_pairs(apl, apr, PC_AUG_PAIRS);   // fresh handles
        if (na > 0) {
          Term aug[PC_MAX_PARENTS];
          int n2 = 0;
          for (int i = 0; i < np && n2 < PC_MAX_PARENTS; i++) {
            aug[n2++] = parents[i];
          }
          for (u32 i = 0; i < na && n2 < PC_AUG_PAIRS; i++) {
            Term k[2] = { apl[i], apr[i] };
            aug[n2++] = term_new_ctr(PC_LAB_EQ, k, 2);
          }
          g_pc_eq_boost = 1;
          v = pc_entails_eq(aug, n2, concl, 1);
          g_pc_eq_boost = 0;
        }
      }
      return v;
    }
  }
  if (np == 2 && pc_clause_sup(parents[0], parents[1], concl) == PC_VALID) {
    return PC_VALID;
  }
fo_route:
  if (fo_quick) {
    // The equational routes already failed: a quick, bounded hunt only.
    pc_refute_clock = 1.0;
    pc_refute_steps = 400u;
  }
  Term fs[PC_MAX_PARENTS + 1];
  int n = 0;
  for (int i = 0; i < np && n < PC_MAX_PARENTS; i++) fs[n++] = fo_par[i];
  if (fo_concl != 0) fs[n++] = fol_mk_not(pc_close(fo_concl));
  AtpStatus st = pc_refute(fs, n);
  pc_refute_clock = 0.0;
  pc_refute_steps = 0u;
  if (st == ATP_PROVED || st == ATP_REFUTED) return PC_VALID;
  if (st == ATP_QUEUE_EMPTY) return PC_INVALID;   // counter-model exists
  return PC_UNKNOWN;
}

// ===================================================================
// proof records
// ===================================================================

enum { R_INPUT, R_INSTANTIATE, R_NEGCONJ, R_SKOLEMIZE,
       R_CONSEQUENCE, R_DEDUCTION, R_HORN, R_EP_AXIOM, R_UNKNOWN };
enum { PC_ST_NONE, PC_ST_THM, PC_ST_ESA, PC_ST_CTH };
enum { PC_ROLE_AXIOM, PC_ROLE_CONJ, PC_ROLE_NEGCONJ, PC_ROLE_PLAIN,
       PC_ROLE_OTHER };

#define PC_MAX_NEWSYMS 16
#define PC_ERASED_NEWSYMS 32
#define PC_THF_LARGE_NEWSYMS 64
#define PC_FOF_NEWSYMS 512
// new_symbols(kind, [...]) kinds.
enum { PC_NS_NONE, PC_NS_SKOLEM, PC_NS_DEFINITION, PC_NS_OTHER };
enum { PC_E_NONE, PC_E_FILE, PC_E_BARE, PC_E_NAMED, PC_E_INFER };

typedef struct {
  char  name[PC_NAME];
  Term  formula;
  int   rule;
  char  rule_name[PC_NAME];   // raw inference rule name, or ""
  char **parents;             // cited parent names (malloc'd)
  int  *par;                  // resolved step index per parent, -1 = none
  int   n_parents;
  u8    par_compound;         // a cited parent was not a plain name
  char  new_sym[PC_NAME];     // first declared new symbol, or ""
  char **new_syms;            // full new_symbols list (malloc'd)
  int   n_new_syms;
  int   ns_kind;              // PC_NS_* of the (first) new_symbols
  int   n_ns_ann;             // new_symbols(...) annotations seen
  int   role;                 // PC_ROLE_*
  int   status;               // PC_ST_*: the FIRST status(...) seen
  u8    st_mask;              // every status(...) seen: 1 << PC_ST_*
  u8    introduced;           // source was introduced(...)
  u8    sourceless;           // the record carries no source at all
  char  src_file[PC_NAME];    // file() directive path, or ""
  char  src_name[PC_NAME];    // file() directive formula name, or ""
  char *ftext;                // formula text (re-parsed with names)
  char *sk_var;               // skolemize(Var, T): Var, or NULL
  char *sk_term;              // skolemize(Var, T): T's text, or NULL
  int   n_sk_ann;             // skolemize(...) annotations seen
  u8    open_fof;             // a fof formula with FREE variables
  u8    exact_fof_file;        // a FOF record with exact file(path, name)
  u8    projection_source;     // exact THF file leaf, including a retained definition
  char *thf_info;              // optional useful_info on a THF source record
  char *long_src;                // complete file citation when src_name is too short
  const char *erased_long_name;  // unquoted TFF subset, borrows long_src
  u8    bad_src;
  u8    erased_hypothesis;
  u8    exact_fof_definition;  // FOF introduced(definition, [new_symbols(definition, [symbol])])
  u8    avatar_definition;
  u8    exact_avatar_definition;
  u8    exact_thf_inference;
  u8    erased_normalization;
  u8    erased_theory;
  u8    erased_theory_axiom;
  u8    distinct_axiom;
  u8    erased_skolems;
  u8    large_thf_skolems;
  u8    fof_skolems;
  u8    erased_predicate;      // FOF predicate equivalence before Skolemization
  u8    erased_fof_fold;       // FOF naming transformation, distinct from ground CNF folds
  u8    erased_naming;         // Exact CNF inference declaring fresh predicates
  u8    erased_definition;     // Exact plain CNF introduction, checked by erased TFF replay only
  u8    erased_ifeq;           // CNF axiom introduced(definition), only for Horn projection
  u8    erased_record;
  u8    simple_rule;
  u8    native_source;
  u8    completion_source;
  u8    completion_checked;
  u8    completion_values;     // alias can use a jointly checked conditional and truth values
} PcStep;

static PcStep *pc_steps = NULL;
static int pc_steps_cap = 0;
static int pc_nstep = 0;
static int pc_is_cur_step_formula(Term f) {
  return g_pc_cur_idx >= 0 && g_pc_cur_idx < pc_nstep &&
         f == pc_steps[g_pc_cur_idx].formula;
}
// Step-name index (open addressing; slot = step index + 1).
static int *pc_name_ht = NULL;
static u32  pc_name_ht_n = 0;
// Records the record splitter could NOT turn into a PcStep (parse
// failure, token/step overflow, unsupported record kind).  Any skipped
// record caps the whole-proof verdict at Unknown: a proof this checker
// cannot fully read must never be VerifiedGood -- the 2026 entry
// silently dropped such records and verified the remainder.
static int pc_nskipped = 0;
enum { PC_TFF_UNREAD, PC_TFF_FORMULA, PC_TFF_DECLARATION, PC_TFF_KIND_COUNT };
static int  pc_tff_proof[PC_TFF_KIND_COUNT];
static int  pc_tff_problem[PC_TFF_KIND_COUNT];
static char pc_tff_source[PC_NAME];
// A cited parent name that resolves to NO step: per-step abstain (the
// annotation grammar has forms this parser does not model), and it also
// disables the Skolem outside-the-cone violation (the cone may be
// incomplete).
static int pc_dangling = 0;

// --- strict-profile problem-file table ------------------------------
// The formulas of the problem file named by the proof's file()
// directives, for leaf verification.  Their Terms live on the same GC
// heap as the step formulas and are rooted through g_pc_roots (after
// the steps).
typedef struct {
  char name[PC_NAME];
  char *long_name;
  int  include_axiom;  // top-level expansion group of an exact FOF axiom, or zero
  Term formula;
  int  role;
  u8   completion_cnf;
} PcProb;
static PcProb *pc_prob = NULL;
static int    pc_prob_cap = 0;
static int    pc_nprob = 0;
static int    pc_prob_unparsed = 0;   // problem records we could not read
static int    pc_prob_state = 0;      // 0 not tried, 1 loaded, -1 unavailable
static int    pc_prob_full_tff;       // also admits complete, one-level TFF includes
static int    pc_prob_direct_text;    // single original file without embedded NULs
static char   pc_prob_directive[PC_NAME]; // the directive path loaded
static char   pc_proof_dir[1024];     // directory of the proof file, or ""

static void pc_prob_clear(void) {
  for (int i = 0; i < pc_nprob; i++) {
    free(pc_prob[i].long_name);
  }
  pc_nprob = 0;
}

// Collect the axiom (R_INPUT, plain-equation) pairs for the fallback
// entailment: an `orient` trace record's conclusion embodies push-side
// TREATMENT rewrites that are not separately recorded, so parents-only
// entailment can be genuinely insufficient; axioms + parent is still a
// sound (weaker-provenance) verification.
static u8 *pc_conj_pos = NULL;        // record depends positively on a conjecture
static u32 pc_axiom_pairs(Term *pl, Term *pr, u32 cap) {
  u32 n = 0;
  for (int i = 0; i < pc_nstep && n < cap; i++) {
    if (pc_steps[i].rule != R_INPUT) continue;
    // The conjecture is what the refutation must NOT assume: an
    // equational conjecture leaf here confirmed any step concluding it
    // (a bogus `cp` record deriving the goal equation, closed against
    // the negated conjecture).
    if (pc_steps[i].role == PC_ROLE_CONJ) continue;
    if (pc_conj_pos != NULL && pc_conj_pos[i]) continue;
    if (term_tag(pc_steps[i].formula) == TAG_CTR &&
        term_ext(pc_steps[i].formula) == PC_LAB_EQ &&
        term_ctr_n(pc_steps[i].formula) == 2) {
      pl[n] = term_ctr_at(pc_steps[i].formula, 0);
      pr[n] = term_ctr_at(pc_steps[i].formula, 1);
      n++;
    }
  }
  return n;
}

// Focused critical-pair check (the cp-cone route).  A recorded `cp`
// conclusion cl=cr is the SUPERPOSITION of its two cited equation
// parents, then R-NORMALISED -- so the 2-parent completion (pc_entails_eq)
// under-derives it: the demodulators that reduce the raw CP to the
// recorded (already-R-normal) sides are OTHER, lower-id rules.  Instead
// of re-completing the whole theory per step, reproduce the inference
// directly: overlap the two parents in BOTH faces, normalise each raw CP
// side with the prior proof equations (+ the two parents) KBO-oriented,
// and compare to the (also normalised) recorded pair.  Sound: a raw CP is
// a genuine equational consequence of the two parents; the demodulators
// are consequences of the axioms (each passes its own earlier-context
// check, so a bogus one fails first and blocks a false VerifiedGood); and a
// no-match is a plain abstain (PC_UNKNOWN), never a refutation.
#define PC_CP_CAP        512u
#define PC_NORM_RULES    8192u
#define PC_NORM_STEPCAP  4096u
static Term        pc_nrl[PC_NORM_RULES], pc_nrr[PC_NORM_RULES];
// Unoriented prior-equation faces for the one-E-step route (a3): every
// plain-equation parent + prior record, both sides as stored --
// including the KBO-incomparable ones the demodulator set skips.
static Term        pc_nel[PC_NORM_RULES], pc_ner[PC_NORM_RULES];
static CriticalPair pc_cp_buf[PC_CP_CAP];

// Debug term printer (THVM_PROOFCHECK_DBG diagnostics): symbol names
// from the intern table, variables as V<id>.
static void pc_dbg_term(FILE *fp, Term t) {
  if (term_tag(t) == TAG_FVR) { fprintf(fp, "V%u", (unsigned)term_ext(t)); return; }
  if (term_tag(t) != TAG_CTR) { fputc('?', fp); return; }
  u32 lab = term_ext(t);
  if (lab >= PC_LAB_BASE && lab < PC_LAB_BASE + (u32)pc_nsyms)
    fprintf(fp, "%s", pc_sym[lab - PC_LAB_BASE] + (pc_sym[lab - PC_LAB_BASE][0] == '\001'));
  else fprintf(fp, "L%u", (unsigned)lab);
  u32 n = term_ctr_n(t);
  if (n == 0) return;
  fputc('(', fp);
  for (u32 i = 0; i < n; i++) {
    if (i) fputc(',', fp);
    pc_dbg_term(fp, term_ctr_at(t, i));
  }
  fputc(')', fp);
}

// Record the largest arity seen for each CTR label into ar[label] (the
// KBO precedence in pc_check_cp ranks lower-arity symbols higher).
static void pc_scan_arity(Term t, u8 *ar, u32 nl) {
  if (term_tag(t) != TAG_CTR) return;
  u32 lab = term_ext(t), n = term_ctr_n(t);
  if (lab < nl && n > ar[lab]) ar[lab] = (u8)(n > 255u ? 255u : n);
  for (u32 i = 0; i < n; i++) pc_scan_arity(term_ctr_at(t, i), ar, nl);
}
// One full route battery under ONE KBO precedence.  engine_prec == 1
// mirrors the ENGINE's term order exactly -- tp_emit_pr's convention,
// weight 1 everywhere, precedence sorted by (arity ascending, name
// ascending) with the first symbol HIGHEST (GRP706-1:
// a>b>c>op_c>f>ld>mult>rd) -- so prior records orient as the engine
// oriented them and normal forms reproduce the recorded (R-normal)
// sides.  engine_prec == 0 is the arity-first / intern-order tie-break
// (a second, independent admissible order; some joins land only here).
static int pc_topo;                   // defined with the structure pass
static u8 *pc_anc_mark = NULL;        // ancestors of the step under check
static void pc_anc_build(int idx) {
  free(pc_anc_mark);
  pc_anc_mark = (u8 *)calloc((size_t)pc_nstep + 1, 1);
  int *stk = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  if (pc_anc_mark == NULL || stk == NULL || idx < 0 || idx >= pc_nstep) {
    free(stk);
    return;
  }
  int sp = 0;
  stk[sp++] = idx;
  while (sp > 0) {
    int n = stk[--sp];
    for (int k = 0; k < pc_steps[n].n_parents; k++) {
      int p = pc_steps[n].par[k];
      if (p >= 0 && !pc_anc_mark[p]) { pc_anc_mark[p] = 1; stk[sp++] = p; }
    }
  }
  free(stk);
}
static int pc_check_cp_cfg(Term *parents, int np, Term cl, Term cr,
                           int engine_prec) {
  u32 nl = PC_LAB_BASE + (u32)pc_nsyms + 1u;
  u32 *w  = (u32 *)malloc((size_t)nl * sizeof(u32));
  u32 *pc = (u32 *)malloc((size_t)nl * sizeof(u32));
  u8  *ar = (u8 *)calloc((size_t)nl, 1u);
  if (w == NULL || pc == NULL || ar == NULL) {
    free(w); free(pc); free(ar); return PC_UNKNOWN; }
  for (int i = 0; i < pc_nstep; i++) pc_scan_arity(pc_steps[i].formula, ar, nl);
  for (u32 i = 0; i < nl; i++) w[i] = 1u;
  if (engine_prec) {
    // rank[i] = how many user symbols sort strictly before symbol i in
    // (arity asc, name asc); first-sorted = HIGHEST precedence.
    for (u32 i = 0; i < nl; i++) pc[i] = 0u;   // non-user labels: lowest
    for (int i = 0; i < pc_nsyms; i++) {
      u32 li = PC_LAB_BASE + (u32)i;
      u32 rank = 0;
      for (int j = 0; j < pc_nsyms; j++) {
        if (j == i) continue;
        u32 lj = PC_LAB_BASE + (u32)j;
        if (ar[lj] != ar[li] ? ar[lj] < ar[li]
                             : strcmp(pc_sym[j], pc_sym[i]) < 0) rank++;
      }
      pc[li] = (u32)pc_nsyms - rank;           // earlier sort = bigger
    }
  } else {
    for (u32 i = 0; i < nl; i++) {
      // higher precedence value == bigger symbol; lower arity -> bigger.
      pc[i] = ((u32)(255u - ar[i]) << 16) | (i & 0xffffu);
    }
  }
  KboConfig cfg = { w, pc, nl, 1u };
  // Demodulator set: the cited parents, then every prior plain-equation
  // record, each oriented larger->smaller (skip KBO-incomparable so the
  // rewrite terminates).  The first two plain-equation parents are also
  // kept for the superposition route.
  u32 nn = 0, ne = 0;
  Term sl[2] = { 0, 0 }, sr[2] = { 0, 0 };
  int nsup = 0;
  for (int e = 0; e < np && nn < PC_NORM_RULES; e++) {
    Term a, b;
    if (!pc_plain_eq(parents[e], &a, &b)) continue;
    if (nsup < 2) { sl[nsup] = a; sr[nsup] = b; nsup++; }
    if (ne < PC_NORM_RULES) { pc_nel[ne] = a; pc_ner[ne] = b; ne++; }
    KboCmp c = thvm_kbo(a, b, &cfg);
    if      (c == KBO_GT) { pc_nrl[nn] = a; pc_nrr[nn] = b; nn++; }
    else if (c == KBO_LT) { pc_nrl[nn] = b; pc_nrr[nn] = a; nn++; }
  }
  // Strict: the step's CITED premises only (see pc_entails); the legacy
  // profile certifies FindProof's own traces, whose treatment rewrites
  // are not separately recorded.
  for (int i = 0; !pc_strict() && i < g_pc_cur_idx && i < pc_nstep && nn < PC_NORM_RULES; i++) {
    Term a, b;
    // File-prior records are demodulators only when the file order is a
    // well-founded order of BOTH dependency kinds (every citation points
    // back).  Otherwise an earlier record may descend from this one and
    // the two would confirm each other circularly: use ancestors only.
    if (!pc_topo && (pc_anc_mark == NULL || !pc_anc_mark[i])) continue;
    // Nor may a demodulator carry the conjecture itself (or anything
    // derived from it without negation): it is not a premise.
    if (pc_conj_pos != NULL && pc_conj_pos[i]) continue;
    if (!pc_plain_eq(g_pc_roots[i], &a, &b)) continue;   // rooted formula
    if (ne < PC_NORM_RULES) { pc_nel[ne] = a; pc_ner[ne] = b; ne++; }
    KboCmp c = thvm_kbo(a, b, &cfg);
    if      (c == KBO_GT) { pc_nrl[nn] = a; pc_nrr[nn] = b; nn++; }
    else if (c == KBO_LT) { pc_nrl[nn] = b; pc_nrr[nn] = a; nn++; }
  }
  // Recorded pair, normalised into the checker's rewrite system.
  Term ncl = thvm_rewrite_normalize(cl, pc_nrl, pc_nrr, nn, PC_NORM_STEPCAP);
  Term ncr = thvm_rewrite_normalize(cr, pc_nrl, pc_nrr, nn, PC_NORM_STEPCAP);
  int v = PC_UNKNOWN;
  // (a) Demodulation route (orient / simp / norm-step records + any cp
  // whose sides already join): the conclusion sides reduce to one common
  // form under the parents + prior equations.
  if (kbo_eq(ncl, ncr)) v = PC_VALID;
  // (a2) Treated orient / step route: the record's pair is its parent
  // pair with TREATMENT rewrites folded into either side (the engine
  // normalises a new rule against R before storing it; those
  // demodulation steps cite no separate records -- GRP706-1 t21951's
  // lhs is its parent's lhs pushed through the prior t142 equation).
  // Normalise the parent pair into the same system and compare:
  // alpha for the plain case, instance for extension variables.
  if (v == PC_UNKNOWN) {
    static int dbgcp = -1;
    if (dbgcp < 0) dbgcp = getenv("THVM_PROOFCHECK_DBGCP") != NULL ? 1 : 0;
    for (int e = 0; e < np; e++) {
      Term a, b;
      if (!pc_plain_eq(parents[e], &a, &b)) continue;
      Term na_ = thvm_rewrite_normalize(a, pc_nrl, pc_nrr, nn, PC_NORM_STEPCAP);
      Term nb_ = thvm_rewrite_normalize(b, pc_nrl, pc_nrr, nn, PC_NORM_STEPCAP);
      if (dbgcp) {
        fprintf(stderr, "PCDBGCP idx=%d eng=%d nn=%u parent=%d\n  ncl=",
                g_pc_cur_idx, engine_prec, nn, e);
        pc_dbg_term(stderr, ncl); fprintf(stderr, "\n  ncr=");
        pc_dbg_term(stderr, ncr); fprintf(stderr, "\n  na =");
        pc_dbg_term(stderr, na_); fprintf(stderr, "\n  nb =");
        pc_dbg_term(stderr, nb_); fprintf(stderr, "\n");
        const char *only = getenv("THVM_PROOFCHECK_DBGCP_RULES");
        if (only != NULL && atoi(only) == g_pc_cur_idx && e == 0) {
          fprintf(stderr, "PCDBGCP syms nl=%u:", nl);
          for (int q = 0; q < pc_nsyms && q < 12; q++)
            fprintf(stderr, " %s(lab=%u,ar=%u,pc=%u)", pc_sym[q],
                    PC_LAB_BASE + (u32)q, ar[PC_LAB_BASE + q],
                    pc[PC_LAB_BASE + q]);
          fprintf(stderr, "\n");
          for (u32 q = 0; q < nn; q++) {
            fprintf(stderr, "PCDBGCP rule %u: ", q);
            pc_dbg_term(stderr, pc_nrl[q]); fprintf(stderr, " -> ");
            pc_dbg_term(stderr, pc_nrr[q]); fprintf(stderr, "\n");
          }
        }
      }
      if (pc_pair_alpha_eq(ncl, ncr, na_, nb_) ||
          pc_pair_instance(ncl, ncr, na_, nb_)) {
        v = PC_VALID;
        break;
      }
    }
  }
  // (b) Superposition route (cp records): overlap the two parents in both
  // faces and match a normalised raw CP against the recorded pair --
  // alpha, or instance when the engine pinned an extension variable.
  if (v == PC_UNKNOWN && nsup == 2) {
    Term rl4[4] = { sl[0], sr[0], sl[1], sr[1] };
    Term rr4[4] = { sr[0], sl[0], sr[1], sl[1] };
    u32 ncp = thvm_critical_pairs(rl4, rr4, 4u, pc_cp_buf, PC_CP_CAP);
    for (u32 k = 0; k < ncp; k++) {
      Term a = thvm_rewrite_normalize(pc_cp_buf[k].lhs, pc_nrl, pc_nrr, nn,
                                      PC_NORM_STEPCAP);
      Term b = thvm_rewrite_normalize(pc_cp_buf[k].rhs, pc_nrl, pc_nrr, nn,
                                      PC_NORM_STEPCAP);
      if (pc_pair_alpha_eq(ncl, ncr, a, b) ||
          pc_pair_instance(ncl, ncr, a, b)) { v = PC_VALID; break; }
    }
  }
  // (a3) E-step beam + join (LAST -- the widest and costliest route): a
  // treated side can be STUCK as a checker normal form when the engine's
  // rewrite ran a prior equation in the direction this KBO orients the
  // other way (GRP706-1 t21951: t142's engine face is irreducible under
  // the intern-order tie-break).  From each conclusion side, apply prior
  // equations -- both faces, every position, bare-variable patterns
  // excluded -- one at a time, re-normalising after each; two rounds of
  // a small deduplicated beam.  The sides join when the beams meet.
  // Sound: every beam member is reached from a recorded conclusion side
  // by equational replacements with PRIOR records (each independently
  // checked) plus R-normalisation -- pure congruence.
  if (v == PC_UNKNOWN) {
#define PC_EBEAM 48
    Term seta[PC_EBEAM], setb[PC_EBEAM];
    u32 nA = 0, nB = 0;
    seta[nA++] = ncl;
    setb[nB++] = ncr;
    u32 expA = 0, expB = 0;              // expansion watermarks
    for (int round = 0; round < 2 && v == PC_UNKNOWN; round++) {
      u32 topA = nA, topB = nB;
      for (u32 s = expA; s < topA && v == PC_UNKNOWN; s++) {
        for (u32 q = 0; q < ne && v == PC_UNKNOWN; q++) {
          for (int face = 0; face < 2 && v == PC_UNKNOWN; face++) {
            Term fl = face == 0 ? pc_nel[q] : pc_ner[q];
            Term fr = face == 0 ? pc_ner[q] : pc_nel[q];
            if (term_tag(fl) != TAG_CTR) continue;  // bare-var: skip
            PcRwSet es;
            es.n = 0;
            pc_rewrite_all(seta[s], fl, fr, &es);
            for (int k = 0; k < es.n && v == PC_UNKNOWN; k++) {
              Term nf = thvm_rewrite_normalize(es.out[k], pc_nrl, pc_nrr,
                                               nn, PC_NORM_STEPCAP);
              u8 dup = 0;
              for (u32 d = 0; d < nA && !dup; d++) dup = kbo_eq(nf, seta[d]);
              if (dup) continue;
              for (u32 d = 0; d < nB; d++) {
                if (kbo_eq(nf, setb[d])) { v = PC_VALID; break; }
              }
              if (nA < PC_EBEAM) seta[nA++] = nf;
            }
          }
        }
      }
      for (u32 s = expB; s < topB && v == PC_UNKNOWN; s++) {
        for (u32 q = 0; q < ne && v == PC_UNKNOWN; q++) {
          for (int face = 0; face < 2 && v == PC_UNKNOWN; face++) {
            Term fl = face == 0 ? pc_nel[q] : pc_ner[q];
            Term fr = face == 0 ? pc_ner[q] : pc_nel[q];
            if (term_tag(fl) != TAG_CTR) continue;  // bare-var: skip
            PcRwSet es;
            es.n = 0;
            pc_rewrite_all(setb[s], fl, fr, &es);
            for (int k = 0; k < es.n && v == PC_UNKNOWN; k++) {
              Term nf = thvm_rewrite_normalize(es.out[k], pc_nrl, pc_nrr,
                                               nn, PC_NORM_STEPCAP);
              u8 dup = 0;
              for (u32 d = 0; d < nB && !dup; d++) dup = kbo_eq(nf, setb[d]);
              if (dup) continue;
              for (u32 d = 0; d < nA; d++) {
                if (kbo_eq(nf, seta[d])) { v = PC_VALID; break; }
              }
              if (nB < PC_EBEAM) setb[nB++] = nf;
            }
          }
        }
      }
      expA = topA;
      expB = topB;
    }
  }
  free(w); free(pc); free(ar);
  return v;
}

// Focused critical-pair check dispatcher: run the route battery under
// the ENGINE-mirror precedence first (most records are engine-R-normal,
// so their normal forms reproduce there), then under the arity-first /
// intern-order precedence (an independent admissible order that closes
// some joins the mirror misses).  Both orders are sound -- every route
// only ever certifies "recorded conclusion follows equationally from
// the cited parents + PRIOR records".
static int pc_check_cp(Term *parents, int np, Term concl) {
  if (concl == 0 || np < 1) return PC_UNKNOWN;
  Term cl, cr;
  if (!pc_plain_eq(concl, &cl, &cr)) return PC_UNKNOWN;
  if (!pc_topo) pc_anc_build(g_pc_cur_idx);
  int v = pc_check_cp_cfg(parents, np, cl, cr, 1);
  if (v == PC_UNKNOWN) v = pc_check_cp_cfg(parents, np, cl, cr, 0);
  return v;
}

// Step formulas first (pc_check_cp indexes the step region by record
// index), then the strict-profile problem-file formulas.
static u32 pc_fill_roots(Term *buf, u32 cap) {
  u32 nb = 0;
  for (int i = 0; i < pc_nstep && nb < cap; i++) {
    buf[nb++] = pc_steps[i].formula;
  }
  for (int i = 0; i < pc_nprob && nb < cap; i++) {
    buf[nb++] = pc_prob[i].formula;
  }
  return nb;
}
static void pc_refresh_formulas(const Term *buf) {
  u32 nb = 0;
  for (int i = 0; i < pc_nstep && i < PC_MAX_STEPS; i++) {
    pc_steps[i].formula = buf[nb++];
  }
  for (int i = 0; i < pc_nprob && i < PC_MAX_STEPS; i++) {
    pc_prob[i].formula = buf[nb++];
  }
}

static int pc_rule_of(const char *r) {
  if (strcmp(r, "instantiate") == 0)        return R_INSTANTIATE;
  if (strcmp(r, "negated_conjecture") == 0) return R_NEGCONJ;
  if (strcmp(r, "skolemize") == 0)          return R_SKOLEMIZE;
  if (strcmp(r, "consequence") == 0)        return R_CONSEQUENCE;
  if (strcmp(r, "deduction") == 0)          return R_DEDUCTION;
  if (strcmp(r, "horn") == 0)               return R_HORN;
  if (strcmp(r, "equality_proxy_axiom") == 0) return R_EP_AXIOM;
  return R_UNKNOWN;
}

// Step lookup by name through pc_name_ht (built by pc_index_steps once
// parsing is complete; before that, a linear scan).
static int pc_find(const char *name) {
  if (pc_name_ht == NULL) {
    for (int i = 0; i < pc_nstep; i++)
      if (strcmp(pc_steps[i].name, name) == 0) return i;
    return -1;
  }
  u32 m = pc_name_ht_n - 1u;
  for (u32 h = pc_strhash(name) & m;; h = (h + 1u) & m) {
    int s = pc_name_ht[h];
    if (s == 0) return -1;
    if (strcmp(pc_steps[s - 1].name, name) == 0) return s - 1;
  }
}

// Index step names (FIRST record of a name wins, matching the old
// linear scan) and resolve every citation to a step index.
static void pc_index_steps(void) {
  free(pc_name_ht);
  u32 n = 1024u;
  while (n < 2u * (u32)pc_nstep + 16u) n <<= 1;
  pc_name_ht = (int *)calloc(n, sizeof(int));
  pc_name_ht_n = n;
  if (pc_name_ht == NULL) { pc_name_ht_n = 0; }
  for (int i = 0; pc_name_ht != NULL && i < pc_nstep; i++) {
    u32 m = n - 1u;
    for (u32 h = pc_strhash(pc_steps[i].name) & m;; h = (h + 1u) & m) {
      int s = pc_name_ht[h];
      if (s == 0) { pc_name_ht[h] = i + 1; break; }
      if (strcmp(pc_steps[s - 1].name, pc_steps[i].name) == 0) break;
    }
  }
  for (int i = 0; i < pc_nstep; i++) {
    PcStep *st = &pc_steps[i];
    for (int k = 0; k < st->n_parents; k++) st->par[k] = pc_find(st->parents[k]);
  }
}

// ---- TSTP source annotations ----------------------------------------
// A small general-term parser over the raw source text:
//   gterm := word [ '(' gterm {',' gterm} ')' ] [ ':' gterm ]
//          | '[' [ gterm {',' gterm} ] ']' | VAR | number | 'quoted'
//          | "distinct"
// Each node keeps its source span so annotation sub-terms (the Skolem
// term of skolemize(Var, T)) can be re-parsed as formulas' terms.
#define PC_GT_MAXKIDS PC_ERASED_CLOSE_LIMIT
typedef struct PcGt {
  char functor[PC_NAME];      // "" for a list
  u8   is_list;
  u8   lossy;
  struct PcGt **kid;
  int  nkid;
  const char *b, *e;          // source span [b, e)
} PcGt;

static void pc_gt_free(PcGt *g) {
  if (g == NULL) return;
  for (int i = 0; i < g->nkid; i++) pc_gt_free(g->kid[i]);
  free(g->kid);
  free(g);
}
static const char *pc_gt_ws(const char *s) {
  while (*s && isspace((unsigned char)*s)) s++;
  return s;
}
static PcGt *pc_gt_read(const char **ps, int depth, int typed_binds);
static PcGt *pc_gt_parse(const char **ps, int depth) {
  return pc_gt_read(ps, depth, 0);
}
static int pc_gt_push(PcGt *g, PcGt *k) {
  if (g->nkid >= PC_GT_MAXKIDS) return 0;
  if ((g->nkid & 7) == 0) {
    PcGt **nk = (PcGt **)realloc(g->kid, (size_t)(g->nkid + 8) * sizeof(PcGt *));
    if (nk == NULL) return 0;
    g->kid = nk;
  }
  g->kid[g->nkid++] = k;
  return 1;
}
// A TFF bind's numeral may have a positive denominator. Keep '/' out
// of the grammar of names, parents and untyped annotations.
static int pc_gt_fraction(PcGt *k, const char **ps) {
  const char *num = k->b + (*k->b == '-' || *k->b == '+');
  const char *den = *ps + 1;
  if (k->lossy || k->nkid || !isdigit((unsigned char)*num) ||
      num + strspn(num, "0123456789") != *ps ||
      (*num == '0' && num + 1 != *ps) || *den < '1' || *den > '9') {
    return 0;
  }
  const char *end = den + strspn(den, "0123456789");
  size_t len = (size_t)(end - k->b);
  if (len >= sizeof k->functor || *pc_gt_ws(end) != ')') {
    return 0;
  }
  memcpy(k->functor, k->b, len);
  k->functor[len] = '\0';
  k->e = *ps = end;
  return 1;
}

// Parse comma-separated gterms up to `close`; 0 on malformed input.
static int pc_gt_args(PcGt *g, const char **ps, char close, int depth, int typed_binds) {
  const char *s = pc_gt_ws(*ps);
  if (*s == close) { *ps = s + 1; return 1; }
  for (;;) {
    int nested = typed_binds && ((depth == 1 && g->is_list) ||
                 (depth == 0 && g->nkid == 1 && !strcmp(g->functor, "inference") &&
                  !strcmp(g->kid[0]->functor, "instantiation")));
    PcGt *k = pc_gt_read(&s, depth + 1, nested);
    if (k == NULL) return 0;
    if (!pc_gt_push(g, k)) { pc_gt_free(k); return 0; }
    if (*s == '/' && typed_binds && depth == 2 && g->nkid == 2 && *g->b == 'b' &&
        !strcmp(g->functor, "bind") && !pc_gt_fraction(k, &s)) {
      return 0;
    }
    s = pc_gt_ws(s);
    if (*s == ',') { s++; continue; }
    if (*s == close) { *ps = s + 1; return 1; }
    return 0;
  }
}
static PcGt *pc_gt_read(const char **ps, int depth, int typed_binds) {
  if (depth > 200) return NULL;
  const char *s = pc_gt_ws(*ps);
  PcGt *g = (PcGt *)calloc(1, sizeof(PcGt));
  if (g == NULL) return NULL;
  g->b = s;
  if (*s == '[') {
    g->is_list = 1;
    s++;
    if (!pc_gt_args(g, &s, ']', depth, typed_binds)) { pc_gt_free(g); return NULL; }
  } else {
    int k = 0;
    if (*s == '\'' || *s == '"') {
      char q = *s++;
      g->lossy = q == '"';
      while (*s && *s != q) {
        if (*s == '\\' && s[1]) {
          s++;
          if (*s != q && *s != '\\') {
            g->lossy = 1;
          }
        }
        if (k < PC_NAME - 1) {
          g->functor[k++] = *s;
        } else {
          g->lossy = 1;
        }
        s++;
      }
      if (*s != q) { pc_gt_free(g); return NULL; }
      s++;
    } else {
      while (*s && (isalnum((unsigned char)*s) || *s == '_' || *s == '$' ||
                    *s == '.' || *s == '-' || *s == '+')) {
        if (k < PC_NAME - 1) {
          g->functor[k++] = *s;
        } else {
          g->lossy = 1;
        }
        s++;
      }
      if (k == 0) { pc_gt_free(g); return NULL; }
    }
    g->functor[k] = '\0';
    s = pc_gt_ws(s);
    if (*s == '(') {
      s++;
      if (!pc_gt_args(g, &s, ')', depth, typed_binds)) { pc_gt_free(g); return NULL; }
      if (g->nkid == 0) {
        g->lossy = 1;
      }
    }
  }
  s = pc_gt_ws(s);
  if (*s == ':' && !(s[1] == '=')) {   // name:details (parent_info)
    g->lossy = 1;
    s++;
    PcGt *d = pc_gt_parse(&s, depth + 1);
    if (d == NULL) { pc_gt_free(g); return NULL; }
    pc_gt_free(d);                      // details carry no citation
  }
  g->e = s;
  *ps = s;
  return g;
}
static char *pc_span_dup(const char *b, const char *e) {
  size_t n = (size_t)(e - b);
  char *r = (char *)malloc(n + 1);
  if (r == NULL) return NULL;
  memcpy(r, b, n);
  r[n] = '\0';
  return r;
}
static void pc_add_parent(PcStep *st, const char *nm) {
  // Only an exact AVATAR close can use the larger citation list. Its
  // checker reads the dynamic parent indices directly.
  int closing = st->exact_thf_inference && strcmp(st->rule_name, "avatar_sat_refutation") == 0;
  if (st->n_parents >= (closing ? PC_ERASED_CLOSE_LIMIT : PC_MAX_PARENTS)) {
    st->par_compound = 1;
    return;
  }
  if ((st->n_parents & 7) == 0) {
    char **np = (char **)realloc(st->parents, (size_t)(st->n_parents + 8) * sizeof(char *));
    int *pi = (int *)realloc(st->par, (size_t)(st->n_parents + 8) * sizeof(int));
    if (np == NULL || pi == NULL) {
      if (np) st->parents = np;
      if (pi) st->par = pi;
      st->par_compound = 1;
      return;
    }
    st->parents = np;
    st->par = pi;
  }
  st->parents[st->n_parents] = strdup(nm);
  if (!st->parents[st->n_parents]) {
    st->par_compound = 1;
    return;
  }
  st->par[st->n_parents] = -1;
  st->n_parents++;
}
// new_symbols(kind, [s1, ...]) -> st.  A second annotation is counted
// (n_ns_ann) but its symbols are appended too.
static void pc_gt_new_symbols(const PcGt *g, PcStep *st) {
  if (g->nkid < 2) return;
  st->n_ns_ann++;
  const char *kind = g->kid[0]->functor;
  int k = strcmp(kind, "skolem") == 0 ? PC_NS_SKOLEM
        : strcmp(kind, "definition") == 0 ? PC_NS_DEFINITION : PC_NS_OTHER;
  if (st->ns_kind == PC_NS_NONE) st->ns_kind = k;
  const PcGt *l = g->kid[1];
  if (!l->is_list) return;
  int limit = PC_MAX_NEWSYMS;
  if (k == PC_NS_DEFINITION && st->native_source && !strcmp(st->rule_name, "cnf_transformation")) {
    limit = PC_VARIANT_LITS;
  } else if (k == PC_NS_SKOLEM) {
    limit = st->fof_skolems ? PC_FOF_NEWSYMS :
            st->large_thf_skolems ? PC_THF_LARGE_NEWSYMS : PC_ERASED_NEWSYMS;
  }
  for (int i = 0; i < l->nkid; i++) {
    if (l->kid[i]->is_list || l->kid[i]->nkid != 0) continue;
    if (st->n_new_syms >= limit) {
      break;
    }
    if ((st->n_new_syms & 3) == 0) {
      char **ns = (char **)realloc(st->new_syms, (size_t)(st->n_new_syms + 4) * sizeof(char *));
      if (ns == NULL) break;
      st->new_syms = ns;
    }
    char *nm = strdup(l->kid[i]->functor);
    if (!nm) {
      break;
    }
    st->new_syms[st->n_new_syms++] = nm;
  }
  if (st->n_new_syms > 0 && st->new_sym[0] == '\0')
    snprintf(st->new_sym, PC_NAME, "%s", st->new_syms[0]);
}
// Useful-info list items: status(...), new_symbols(...), skolemize(...).
static void pc_gt_info(const PcGt *info, PcStep *st) {
  if (info == NULL || !info->is_list) return;
  for (int i = 0; i < info->nkid; i++) {
    const PcGt *it = info->kid[i];
    if (it->is_list) continue;
    if (strcmp(it->functor, "status") == 0 && it->nkid == 1) {
      const char *s = it->kid[0]->functor;
      int v = strcmp(s, "thm") == 0 ? PC_ST_THM
            : strcmp(s, "esa") == 0 ? PC_ST_ESA
            : strcmp(s, "cth") == 0 ? PC_ST_CTH : -1;
      if (v < 0) { st->st_mask |= (u8)(1u << 7); continue; }  // other status
      if (st->status == PC_ST_NONE) st->status = v;
      st->st_mask |= (u8)(1u << v);
    } else if (strcmp(it->functor, "new_symbols") == 0) {
      pc_gt_new_symbols(it, st);
    } else if (strcmp(it->functor, "skolemize") == 0) {
      st->n_sk_ann++;
      if (it->nkid == 2 && st->sk_var == NULL) {
        st->sk_var = pc_span_dup(it->kid[0]->b, it->kid[0]->e);
        st->sk_term = pc_span_dup(it->kid[1]->b, it->kid[1]->e);
        if (st->sk_var != NULL) {          // trim trailing blanks
          size_t n = strlen(st->sk_var);
          while (n > 0 && isspace((unsigned char)st->sk_var[n - 1])) st->sk_var[--n] = '\0';
        }
      }
    }
  }
}

static int pc_gt_definition_kind(const PcGt *g, int avatar, const char *kind) {
  if (g->lossy || g->nkid != 2 + avatar || g->kid[0]->lossy || g->kid[0]->is_list ||
      g->kid[0]->nkid != 0 || strcmp(g->kid[0]->functor, "definition") != 0) {
    return 0;
  }
  if (avatar) {
    const PcGt *marker = g->kid[2];
    if (marker->lossy || !marker->is_list || marker->nkid != 1 || marker->kid[0]->lossy ||
        marker->kid[0]->is_list || marker->kid[0]->nkid != 0 ||
        strcmp(marker->kid[0]->functor, "avatar_definition") != 0) {
      return 0;
    }
  }
  const PcGt *annotations = g->kid[1];
  if (annotations->lossy || !annotations->is_list || annotations->nkid != 1) {
    return 0;
  }
  const PcGt *symbols = annotations->kid[0];
  if (symbols->lossy || symbols->is_list || symbols->nkid != 2 ||
      strcmp(symbols->functor, "new_symbols") != 0 || symbols->kid[0]->lossy ||
      symbols->kid[0]->is_list || symbols->kid[0]->nkid != 0 ||
      strcmp(symbols->kid[0]->functor, kind) != 0) {
    return 0;
  }
  const PcGt *names = symbols->kid[1];
  return !names->lossy && names->is_list && names->nkid == 1 &&
         !names->kid[0]->lossy && !names->kid[0]->is_list && names->kid[0]->nkid == 0;
}

static int pc_gt_single_definition(const PcGt *g, int avatar) {
  return pc_gt_definition_kind(g, avatar, avatar ? "naming" : "definition");
}

static int pc_gt_thf_atom(const PcGt *g, const char *name) {
  return !g->lossy && !g->is_list && g->nkid == 0 &&
         (name == NULL || strcmp(g->functor, name) == 0);
}

static int pc_gt_thf_inference(const PcGt *g, const char *kind, int max_symbols) {
  if (g->lossy || g->nkid != 3 || !pc_gt_thf_atom(g->kid[0], NULL)) {
    return 0;
  }
  const PcGt *info = g->kid[1];
  const PcGt *parents = g->kid[2];
  int limit = pc_gt_thf_atom(g->kid[0], "avatar_sat_refutation") ? PC_ERASED_CLOSE_LIMIT : 32;
  if (!info->is_list || info->lossy || info->nkid < 1 || info->nkid > 2 ||
      !parents->is_list || parents->lossy || parents->nkid < 1 || parents->nkid > limit) {
    return 0;
  }
  const PcGt *status = info->kid[0];
  if (status->lossy || status->is_list || status->nkid != 1 ||
      strcmp(status->functor, "status") != 0 || !pc_gt_thf_atom(status->kid[0], NULL)) {
    return 0;
  }
  if (info->nkid == 2) {
    const PcGt *fresh = info->kid[1];
    if (fresh->lossy || fresh->is_list || fresh->nkid != 2 ||
        strcmp(fresh->functor, "new_symbols") != 0 || !pc_gt_thf_atom(fresh->kid[0], kind)) {
      return 0;
    }
    const PcGt *symbols = fresh->kid[1];
    if (!symbols->is_list || symbols->lossy || symbols->nkid < 1 || symbols->nkid > max_symbols) {
      return 0;
    }
    for (int i = 0; i < symbols->nkid; i++) {
      if (!pc_gt_thf_atom(symbols->kid[i], NULL)) {
        return 0;
      }
    }
  }
  // A binary inference of a clause with itself cites it twice; the
  // replays rename the two copies apart.
  int self = parents->nkid == 2;
  for (int i = 0; i < parents->nkid; i++) {
    if (!pc_gt_thf_atom(parents->kid[i], NULL)) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (strcmp(parents->kid[i]->functor, parents->kid[j]->functor) == 0 && !self) {
        return 0;
      }
    }
  }
  return 1;
}

#ifndef THVM_ATP_CLI_NO_MAIN
static const PcGt *pc_tff_source_file(const PcGt *src);
static int pc_tff_gt(const PcGt *g, const char *name, int arity);
static int pc_tff_theory_arithmetic(const PcGt *citation);
#endif

// Preserve annotation shape before the semantic profile merges statuses
// into a mask or treats an unreadable formula name as a nameless import.
static int pc_gt_native_info(const PcGt *g, int max_skolems, int max_defs) {
  const PcGt *info = g->kid[1];
  if (!info->is_list || info->lossy || info->nkid < 1 || info->nkid > 2) {
    return 0;
  }
  const PcGt *s = info->kid[0];
  if (s->lossy || s->is_list || *s->b != 's' || strcmp(s->functor, "status") ||
      s->nkid != 1 || !pc_gt_thf_atom(s->kid[0], NULL) || *s->kid[0]->b == '\'') {
    return 0;
  }
  if (info->nkid == 1) {
    return 1;
  }
  return pc_gt_thf_atom(s->kid[0], "esa") &&
         ((pc_gt_thf_atom(g->kid[0], "skolemisation") &&
           pc_gt_thf_inference(g, "skolem", max_skolems)) ||
          (pc_gt_thf_atom(g->kid[0], "cnf_transformation") &&
           pc_gt_thf_inference(g, "definition", max_defs)));
}

// File labels can be much longer than internal proof names. Preserve
// the complete decoded atom without enlarging every name in the checker.
static int pc_long_label(const char *b, const char *e, char **full) {
  *full = NULL;
  if (e - b < PC_NAME) {
    return 1;
  }
  char buf[4096];
  size_t n = 0u;
  int quoted = *b == '\'';
  if (quoted) {
    if (*--e != '\'') {
      return 0;
    }
    b++;
  } else if (!islower((unsigned char)*b)) {
    return 0;
  }
  while (b < e) {
    unsigned char c = (unsigned char)*b++;
    if (quoted) {
      if (c == '\\') {
        if (b == e || (*b != '\\' && *b != '\'')) {
          return 0;
        }
        c = (unsigned char)*b++;
      } else if (c < 32u || c > 126u || c == '\'') {
        return 0;
      }
    } else if (!isalnum(c) && c != '_') {
      return 0;
    }
    if (n == sizeof buf) {
      return 0;
    }
    buf[n++] = (char)c;
  }
  if (n >= PC_NAME) {
    *full = pc_span_dup(buf, buf + n);
    return *full != NULL;
  }
  return 1;
}

// Fill rule / parents / status / new_symbols / skolemize / file-directive
// fields from the record's source term (file(...), inference(...),
// introduced(...)).  An unreadable source leaves rule = R_UNKNOWN with
// no parents and par_compound set, which can only abstain.
static void pc_parse_source(const char *src, PcStep *st, int exact_fof_source, int exact_cnf_source) {
  st->rule = R_UNKNOWN;
  st->n_parents = 0;
  st->new_sym[0] = '\0';
  const char *s = src;
  PcGt *g = pc_gt_parse(&s, 0);
  if (g == NULL || *pc_gt_ws(s) != '\0') {
    pc_gt_free(g);
    st->par_compound = 1;
    return;
  }
  if (strcmp(g->functor, "file") == 0 && g->nkid >= 1) {
    // file('Problems/x.p', name): record path + cited name so the
    // strict profile can verify the leaf against the problem file.
    st->rule = R_INPUT;
    st->native_source = !g->lossy && *g->b == 'f' && pc_gt_thf_atom(g->kid[0], NULL) &&
                        (g->nkid == 1 || (g->nkid == 2 && pc_gt_thf_atom(g->kid[1], NULL)));
    snprintf(st->src_file, PC_NAME, "%s", g->kid[0]->functor);
    if (g->nkid >= 2 && !g->kid[1]->is_list && g->kid[1]->nkid == 0)
      snprintf(st->src_name, PC_NAME, "%s", g->kid[1]->functor);
    if (!g->lossy && g->nkid == 2 && pc_gt_thf_atom(g->kid[0], NULL) &&
        pc_gt_thf_atom(g->kid[1], NULL)) {
      st->completion_source = PC_E_FILE;
    }
    st->exact_fof_file = exact_fof_source && !g->lossy && g->nkid == 2 &&
                         !g->kid[0]->lossy && !g->kid[0]->is_list && g->kid[0]->nkid == 0 &&
                         !g->kid[1]->lossy && !g->kid[1]->is_list && g->kid[1]->nkid == 0 &&
                         st->src_file[0] != '\0' && st->src_name[0] != '\0';
    if (g->nkid >= 2 && g->kid[1]->lossy && strlen(g->kid[1]->functor) == PC_NAME - 1) {
      const PcGt *id = g->kid[1];
      const char *end = id->e;
      while (end > id->b && isspace((unsigned char)end[-1])) {
        end--;
      }
      st->bad_src = 1u;
      if (!g->lossy && *g->b == 'f' && g->nkid == 2 && pc_gt_thf_atom(g->kid[0], NULL) &&
          st->src_file[0] && !id->is_list && !id->nkid &&
          pc_long_label(id->b, end, &st->long_src) && st->long_src) {
        st->bad_src = 0u;
        if (exact_fof_source && islower((unsigned char)*id->b)) {
          st->erased_long_name = st->long_src;
        }
      }
    }
    pc_gt_free(g);
    return;
  }
  // introduced(definition): a conservative-extension leaf (goal-flatten /
  // tgt subterm naming -- fresh symbol defined equal to a term).  The
  // legacy profile trusts it as an input of the ENCODED problem exactly
  // like file(); the strict profile abstains unless the definition
  // SHAPE is positively confirmed (pc_check_definition) -- an arbitrary
  // formula could be smuggled this way (a confirmed -180 hole).  The
  // declared new_symbols list is parsed for that check.
  if (strcmp(g->functor, "introduced") == 0) {
    st->rule = R_INPUT;
    st->introduced = 1;
    st->erased_ifeq = !g->lossy && g->nkid == 1 && pc_gt_thf_atom(g->kid[0], "definition");
    st->distinct_axiom = exact_fof_source && !g->lossy && *g->b == 'i' && g->nkid == 3 &&
                         pc_gt_thf_atom(g->kid[0], "theory") &&
                         g->kid[1]->is_list && !g->kid[1]->lossy && g->kid[1]->nkid == 1 &&
                         pc_gt_thf_atom(g->kid[1]->kid[0], "distinctness_axiom") &&
                         g->kid[2]->is_list && !g->kid[2]->lossy && g->kid[2]->nkid == 0;
    st->erased_theory_axiom = exact_fof_source && !g->lossy && g->nkid == 2 &&
                               pc_gt_thf_atom(g->kid[0], "theory_axiom") &&
                               g->kid[1]->is_list && !g->kid[1]->lossy && g->kid[1]->nkid == 0;
    st->erased_predicate = exact_fof_source && pc_gt_definition_kind(g, 0, "naming");
    st->erased_definition = pc_gt_single_definition(g, 0);
    st->native_source = *g->b == 'i' && (st->erased_ifeq || st->erased_definition ||
                        pc_gt_definition_kind(g, 0, "naming") || pc_gt_single_definition(g, 1));
    st->completion_source = st->erased_ifeq ? PC_E_BARE : st->erased_definition ? PC_E_NAMED : PC_E_NONE;
    st->exact_fof_definition = exact_fof_source && st->erased_definition;
    st->exact_avatar_definition = exact_fof_source && pc_gt_single_definition(g, 1);
    for (int i = 1; i < g->nkid; i++) {
      const PcGt *l = g->kid[i];
      if (!l->is_list) continue;
      for (int j = 0; j < l->nkid; j++) {
        const PcGt *item = l->kid[j];
        if (!item->is_list && strcmp(item->functor, "new_symbols") == 0) {
          pc_gt_new_symbols(item, st);
        }
        if (!item->is_list && strcmp(item->functor, "avatar_definition") == 0) {
          st->avatar_definition = 1;
        }
      }
    }
    pc_gt_free(g);
    return;
  }
  if (strcmp(g->functor, "inference") != 0 || g->nkid < 3) {
    st->par_compound = 1;
    pc_gt_free(g);
    return;
  }
  st->simple_rule = !g->lossy && g->nkid == 3 && *g->b == 'i' &&
                    pc_gt_thf_atom(g->kid[0], NULL) && islower((unsigned char)*g->kid[0]->b);
  int max_skolems = exact_fof_source ? PC_FOF_NEWSYMS : PC_ERASED_NEWSYMS;
  int max_defs = exact_cnf_source ? PC_VARIANT_LITS : PC_MAX_NEWSYMS;
  st->native_source = st->simple_rule && pc_gt_native_info(g, max_skolems, max_defs);
  st->exact_thf_inference = pc_gt_thf_inference(g, "skolem", 1);
  if (st->exact_thf_inference && g->kid[1]->nkid == 1) {
    st->completion_source = PC_E_INFER;
  }
  snprintf(st->rule_name, PC_NAME, "%s", g->kid[0]->functor);
  st->rule = pc_rule_of(st->rule_name);
  // status(thm|esa|cth): the step's semantic claim(s); new_symbols;
  // the skolemize(Var, T) witness annotation.
  st->fof_skolems = exact_fof_source && st->native_source && g->kid[1]->nkid == 2 &&
                     !strcmp(st->rule_name, "skolemisation") && g->kid[2]->nkid == 1;
  st->large_thf_skolems = exact_fof_source && !strcmp(st->rule_name, "skolemisation") &&
                          pc_gt_thf_inference(g, "skolem", PC_THF_LARGE_NEWSYMS) &&
                          g->kid[1]->nkid == 2 &&
                          g->kid[1]->kid[1]->kid[1]->nkid > PC_ERASED_NEWSYMS;
  pc_gt_info(g->kid[1], st);
  if (st->native_source && g->kid[1]->nkid == 2) {
    st->native_source = g->kid[1]->kid[1]->kid[1]->nkid == st->n_new_syms;
  }
  if (st->fof_skolems) {
    st->fof_skolems = g->kid[1]->kid[1]->kid[1]->nkid == st->n_new_syms;
  }
  if (st->large_thf_skolems) {
    st->large_thf_skolems = g->kid[1]->kid[1]->kid[1]->nkid == st->n_new_syms;
  }
  if (st->ns_kind == PC_NS_DEFINITION && strcmp(st->rule_name, "cnf_transformation") == 0 &&
      st->n_ns_ann == 1 && st->n_new_syms > 0 && pc_gt_thf_inference(g, "definition", PC_MAX_NEWSYMS)) {
    st->erased_naming = g->kid[1]->kid[1]->kid[1]->nkid == st->n_new_syms;
  }
  if (st->ns_kind == PC_NS_SKOLEM && pc_gt_thf_inference(g, "skolem", PC_ERASED_NEWSYMS)) {
    st->erased_skolems = g->kid[1]->kid[1]->kid[1]->nkid == st->n_new_syms;
  }
  // Parents: the THIRD argument.  A compound parent (a nested inference,
  // an unnamed intermediate) cannot be resolved to a record: flag it so
  // countermodels over the partial premise set never become verdicts.
  // theory(equality) cites built-in equality, which every route has; any
  // other theory remains opaque outside the typed checking paths.
  const PcGt *pl = g->kid[2];
#ifndef THVM_ATP_CLI_NO_MAIN
  // Keep the compound citation opaque to ordinary FOF replay.
  const PcGt *file = pc_tff_source_file(g);
  if (exact_fof_source && file != NULL) {
    st->erased_normalization = 1;
    snprintf(st->src_file, PC_NAME, "%s", file->kid[0]->functor);
    snprintf(st->src_name, PC_NAME, "%s", file->kid[1]->functor);
  }
  const PcGt *info = g->kid[1];
  if (pc_tff_gt(g, "inference", 3) && pc_gt_thf_atom(g->kid[0], NULL) &&
      !info->lossy && info->is_list && info->nkid == 1 &&
      pc_tff_gt(info->kid[0], "status", 1) && pc_gt_thf_atom(info->kid[0]->kid[0], "thm") &&
      pl->is_list && !pl->lossy) {
    int equality = pc_gt_thf_atom(g->kid[0], "theory_tautology_sat_conflict") &&
                   pl->nkid == 1 && pc_tff_gt(pl->kid[0], "theory", 1) &&
                   pc_gt_thf_atom(pl->kid[0]->kid[0], "equality");
    int lemma = pc_gt_thf_atom(g->kid[0], "arithmetic_tautology") && pl->nkid == 1;
    int eval = (pc_gt_thf_atom(g->kid[0], "evaluation") ||
                pc_gt_thf_atom(g->kid[0], "theory_instantiation") ||
                pc_gt_thf_atom(g->kid[0], "inequality_normalization") ||
                pc_gt_thf_atom(g->kid[0], "cancellation") ||
                pc_gt_thf_atom(g->kid[0], "theory_flattening") ||
                pc_gt_thf_atom(g->kid[0], "gaussian_variable_elimination") ||
                pc_gt_thf_atom(g->kid[0], "polynomial_evaluation")) &&
               pl->nkid == 2 && pc_gt_thf_atom(pl->kid[0], NULL);
    st->erased_theory = equality ||
        ((lemma || eval) && pc_tff_theory_arithmetic(pl->kid[pl->nkid - 1]));
  }
#endif
  if (!pl->is_list) {
    st->par_compound = 1;
  } else {
    for (int i = 0; i < pl->nkid; i++) {
      const PcGt *p = pl->kid[i];
      if (p->is_list) { st->par_compound = 1; continue; }
      if (p->nkid == 0) { pc_add_parent(st, p->functor); continue; }
      if (strcmp(p->functor, "theory") == 0 && p->nkid == 1 &&
          !p->kid[0]->is_list && p->kid[0]->nkid == 0 &&
          strcmp(p->kid[0]->functor, "equality") == 0) continue;
      st->par_compound = 1;
    }
  }
  pc_gt_free(g);
}

// A record name as a citation spells it: one pair of outer quotes
// dropped and backslash escapes resolved, exactly as pc_gt_parse reads a
// quoted file()/parent name ('Zneg\'' and a citation of it both name
// Zneg').  Truncated at PC_NAME like the citation.
static void pc_name_copy(char *out, const char *nm) {
  size_t ln = strlen(nm), k = 0;
  if (ln >= 2 && nm[0] == '\'' && nm[ln - 1] == '\'') {
    for (size_t i = 1; i + 1 < ln && k < PC_NAME - 1; i++) {
      if (nm[i] == '\\' && i + 2 < ln) {
        i++;
      }
      out[k++] = nm[i];
    }
  } else {
    for (; k < ln && k < PC_NAME - 1; k++) {
      out[k] = nm[k];
    }
  }
  out[k] = '\0';
}

// Split fof(...)/cnf(...) inner content on TOP-LEVEL commas (respecting
// (), [] and quotes).  Each returned args[i] is heap-allocated (caller
// frees) and carries the FULL argument -- the old fixed 8K buffers
// silently truncated large formulas, which corrupted the record instead
// of failing it.  Returns the count (clamped to max), or -1 on allocation failure.
static int pc_split_args(const char *s, char **args, int max) {
  int depth = 0, na = 0;
  const char *seg = s;
  const char *p = s;
  for (;; p++) {
    char c = *p;
    if (c != '\0') {
      if (c == '\'' || c == '"') {
        const char *e = tp_quote_end(p);
        p = (e != NULL) ? e : p + strlen(p) - 1;
        continue;
      }
      if (c == '(' || c == '[') { depth++; continue; }
      if (c == ')' || c == ']') { depth--; continue; }
      if (c != ',' || depth != 0) continue;
    }
    if (na < max) {
      size_t ln = (size_t)(p - seg);
      char *b = (char *)malloc(ln + 1);
      if (b == NULL) {
        for (int i = 0; i < na; i++) {
          free(args[i]);
          args[i] = NULL;
        }
        return -1;
      }
      memcpy(b, seg, ln);
      b[ln] = '\0';
      args[na] = b;
    }
    na++;
    if (c == '\0') break;
    seg = p + 1;
  }
  return na > max ? max : na;
}

static void pc_trim(char *s) {
  int n = (int)strlen(s);
  while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
  int i = 0; while (s[i] && isspace((unsigned char)s[i])) i++;
  if (i) memmove(s, s + i, strlen(s + i) + 1);
}

static int pc_role_of(const char *r) {
  if (strcmp(r, "conjecture") == 0)         return PC_ROLE_CONJ;
  if (strcmp(r, "axiom") == 0)              return PC_ROLE_AXIOM;
  if (strcmp(r, "negated_conjecture") == 0) return PC_ROLE_NEGCONJ;
  if (strcmp(r, "plain") == 0)              return PC_ROLE_PLAIN;
  return PC_ROLE_OTHER;
}

#ifndef THVM_ATP_CLI_NO_MAIN
#include "atp_cli/pc_tff_read.c"
#endif

static int pc_is_tff_record(const char *rec) {
  return strncmp(rec, "tff", 3) == 0 &&
         (rec[3] == '(' || rec[3] == '\0' || isspace((unsigned char)rec[3]));
}

static int pc_parse_tff_record(const char *rec, int *counts, char *source_file) {
  int kind = PC_TFF_UNREAD;
#ifndef THVM_ATP_CLI_NO_MAIN
  if (!pc_tff_seen) {
    pc_tff_begin();
  }
  I10Vec *records = source_file != NULL ? &pc_tff_steps : &pc_tff_inputs;
  kind = pc_tff_read(rec, records, source_file);
#else
  (void)rec;
  (void)source_file;
#endif
  pc_tff_seen = 1;
  counts[kind]++;
  return kind != PC_TFF_UNREAD;
}

// Parse one proof record.  Returns 1 on success; a 0
// return is counted by the caller (pc_nskipped) and caps the verdict at
// Unknown -- an unread record must never be silently dropped.
static int pc_parse_record(const char *rec) {
  while (*rec && isspace((unsigned char)*rec)) rec++;
  if (pc_is_tff_record(rec)) {
    return pc_parse_tff_record(rec, pc_tff_proof, pc_tff_source);
  }
  int is_fof = strncmp(rec, "fof", 3) == 0;
  int is_cnf = strncmp(rec, "cnf", 3) == 0;
  if (!is_fof && !is_cnf) return 0;
  const char *op = strchr(rec, '(');
  if (op == NULL) return 0;
  // inner = between the outermost ( ) of the record
  const char *inner = op + 1;
  char *args[8] = {0};
  int na = pc_split_args(inner, args, 8);
  int ok = 0;
  if (na < 3) goto done;
  {
    // Strip the ONE record-closing ')' left on the last argument.  The
    // old greedy loop ate every trailing paren, mangling any formula that
    // ends in a nested application -- exactly the shape of FindProof's
    // own axiom records (no file() source, so the formula IS the last
    // argument): 'multiply(V,W,multiply(X,Y,Z))' lost both inner parens
    // and the whole step silently failed to parse ('parent missing').
    char *last = args[na - 1];
    int ll = (int)strlen(last);
    while (ll > 0 && isspace((unsigned char)last[ll - 1])) last[--ll] = '\0';
    int closed = ll > 0 && last[ll - 1] == ')';
    if (closed) {
      last[--ll] = '\0';
    }
    while (ll > 0 && isspace((unsigned char)last[ll - 1])) last[--ll] = '\0';

    if (pc_nstep >= PC_MAX_STEPS) goto done;
    if (pc_nstep >= pc_steps_cap) {
      int ncap = pc_steps_cap ? 2 * pc_steps_cap : 256;
      PcStep *ns = (PcStep *)realloc(pc_steps, (size_t)ncap * sizeof(PcStep));
      if (ns == NULL) goto done;
      pc_steps = ns;
      pc_steps_cap = ncap;
    }
    PcStep *st = &pc_steps[pc_nstep];
    memset(st, 0, sizeof *st);
    pc_trim(args[0]);
    pc_name_copy(st->name, args[0]);
    pc_trim(args[1]);
    st->role = pc_role_of(args[1]);

    PcParse scope;
    Term f = pc_parse_read(args[2], &scope);
    if (f == 0) {
      if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
        fprintf(stderr, "PCDBG parse-skip name=%s formula=[%.120s]\n",
                args[0], args[2]);
      }
      goto done;                          // unparseable formula
    }
    st->formula = f;
    st->ftext = strdup(args[2]);
    // TPTP fof formulas are CLOSED; a free variable (a binder renamed
    // away from its occurrences) leaves the record's meaning to a
    // convention -- such a record may still be REFUTED, never confirmed.
    if (is_fof && pc_close(f) != f) st->open_fof = 1;

    if (na >= 4) {
      int def_role = !strcmp(args[1], "definition");
      int complete = closed && pc_gt_ws(rec + 3) == op && strlen(args[0]) < PC_NAME;
      int with_info = is_fof && na == 5 &&
                      (st->role == PC_ROLE_CONJ || ((st->role == PC_ROLE_AXIOM || def_role) && complete));
      pc_parse_source(args[3], st, is_fof && (na == 4 || with_info),
                      is_cnf && na == 4 && closed && st->role == PC_ROLE_PLAIN);
      if (na != 4) {
        st->erased_long_name = NULL;
      }
      if (st->long_src && (na != 4 || !complete)) {
        st->bad_src = 1u;
      }
      st->erased_hypothesis = !strcmp(args[1], "hypothesis");
      st->projection_source = st->exact_fof_file && complete && st->native_source &&
                              (def_role || st->role == PC_ROLE_AXIOM || st->role == PC_ROLE_CONJ);
      if (with_info && st->exact_fof_file) {
        st->thf_info = args[4];
        args[4] = NULL;
        st->exact_fof_file = st->role == PC_ROLE_CONJ;
      }
      st->erased_ifeq &= is_cnf && st->role == PC_ROLE_AXIOM && na == 4 && closed &&
                          pc_gt_ws(rec + 3) == op && strlen(args[0]) < PC_NAME;
      st->exact_fof_definition &= na == 4;
      st->erased_definition &= is_cnf && na == 4 && st->role == PC_ROLE_PLAIN;
      st->exact_avatar_definition &= strcmp(args[1], "definition") == 0;
      st->native_source &= na == 4 && closed && pc_gt_ws(rec + 3) == op && strlen(args[0]) < PC_NAME;
      st->exact_thf_inference &= na == 4;
      st->erased_normalization &= na == 4;
      st->erased_theory &= na == 4 && !is_fof;
      st->distinct_axiom &= na == 4 && is_fof && strcmp(args[1], "axiom") == 0 && closed &&
                            pc_gt_ws(rec + 3) == op && strlen(args[0]) < PC_NAME;
      st->native_source |= st->distinct_axiom;
      st->erased_theory_axiom &= na == 4 && is_fof && strcmp(args[1], "axiom") == 0;
      st->erased_skolems &= na == 4 && is_fof;
      st->fof_skolems &= st->native_source && st->role == PC_ROLE_PLAIN;
      st->large_thf_skolems &= na == 4 && is_fof && closed && pc_gt_ws(rec + 3) == op &&
                               strlen(args[0]) < PC_NAME && st->role == PC_ROLE_PLAIN;
      st->erased_predicate &= na == 4 && is_fof && st->role == PC_ROLE_PLAIN;
      st->erased_naming &= na == 4 && is_cnf && st->role == PC_ROLE_PLAIN;
      st->erased_fof_fold = is_fof && (strcmp(st->rule_name, "ennf_transformation") == 0 ||
                                       strcmp(st->rule_name, "definition_half") == 0 ||
                                       strcmp(st->rule_name, "definition_folding") == 0);
      if (na == 4 && closed && pc_gt_ws(rec + 3) == op && strlen(args[0]) < PC_NAME) {
        int formula_rule = (st->rule == R_INPUT && !st->erased_definition) ||
                           st->erased_normalization || st->erased_fof_fold ||
                           strcmp(st->rule_name, "negated_conjecture") == 0 ||
                           strcmp(st->rule_name, "unused_predicate_definition_removal") == 0 ||
                           strcmp(st->rule_name, "pure_predicate_removal") == 0 ||
                           strcmp(st->rule_name, "nnf_transformation") == 0 ||
                           strcmp(st->rule_name, "lambda_instance") == 0 ||
                           strcmp(st->rule_name, "skolemisation") == 0;
        st->erased_record = is_fof == formula_rule;
        if ((st->completion_source == PC_E_INFER ? !st->erased_record : !is_cnf) ||
            (st->role == PC_ROLE_OTHER && strcmp(args[1], "hypothesis"))) {
          st->completion_source = PC_E_NONE;
        }
      } else {
        st->completion_source = PC_E_NONE;
      }
    } else {
      st->rule = R_INPUT;                 // no source annotation = given
      st->sourceless = 1;
    }
    pc_nstep++;
    ok = 1;
  }
done:
  for (int i = 0; i < na; i++) free(args[i]);
  return ok;
}

// ===================================================================
// strict profile: problem-file loading + leaf verification
// ===================================================================

// The source language of an erased certificate is known only after
// loading its original. Bound that read and the entire include tree.
enum { PC_ORIGINAL_BYTES = 64 * 1024 * 1024, PC_ORIGINAL_INCLUDES = 512 };

#ifndef THVM_ATP_CLI_NO_MAIN
static int pc_thf_preflight(const char *text, size_t len, const char *path);
static void pc_thf_reset_avatar(void);
static int pc_thf_original_seen;
static int pc_thf_projected;
static int pc_thf_native_replay(void);
static int pc_thf_direct(const char *proof, int model);
static int pc_hol_proof(const char *proof);
static int pc_tff_fof_replay(void);
static int pc_tff_lift_replay(void);
#endif

// Parse one problem-file record. Returns 1 on success.
enum { PC_IMPORT_LIMIT = 256 };
static int pc_unread_named;
static u8  pc_unread_leaf[PC_IMPORT_LIMIT];

static int pc_parse_problem_record(const char *rec, int group) {
  while (*rec && isspace((unsigned char)*rec)) rec++;
  if (pc_is_tff_record(rec)) {
    return pc_parse_tff_record(rec, pc_tff_problem, NULL);
  }
  if (strncmp(rec, "fof", 3) != 0 && strncmp(rec, "cnf", 3) != 0) return 0;
  const char *op = strchr(rec, '(');
  if (op == NULL) return 0;
  char *args[4] = {0};
  int na = pc_split_args(op + 1, args, 4);
  int ok = 0;
  if (na >= 3 && pc_nprob >= pc_prob_cap && pc_nprob < PC_MAX_STEPS) {
    int ncap = pc_prob_cap ? 2 * pc_prob_cap : 256;
    PcProb *np = (PcProb *)realloc(pc_prob, (size_t)ncap * sizeof(PcProb));
    if (np != NULL) { pc_prob = np; pc_prob_cap = ncap; }
  }
  if (na >= 3 && pc_nprob < pc_prob_cap) {
    char *last = args[na - 1];
    int ll = (int)strlen(last);
    while (ll > 0 && isspace((unsigned char)last[ll - 1])) last[--ll] = '\0';
    if (ll > 0 && last[ll - 1] == ')') last[--ll] = '\0';
    while (ll > 0 && isspace((unsigned char)last[ll - 1])) last[--ll] = '\0';
    pc_trim(args[0]);
    pc_trim(args[1]);
    PcParse scope;
    Term f = pc_parse_read(args[2], &scope);
    char *full;
    if (f != 0 && pc_long_label(args[0], args[0] + strlen(args[0]), &full)) {
      PcProb *pr = &pc_prob[pc_nprob];
      pr->long_name = full;
      pc_name_copy(pr->name, full ? "" : args[0]);
      pr->include_axiom = (group && na == 3 && !strncmp(rec, "fof", 3) && pc_gt_ws(rec + 3) == op &&
                           strlen(args[0]) < PC_NAME && !strcmp(args[1], "axiom")) ? group : 0;
      pr->role    = pc_role_of(args[1]);
      pr->formula = f;
      pr->completion_cnf = na == 3 && !strncmp(rec, "cnf", 3) && pc_gt_ws(rec + 3) == op &&
                           strlen(args[0]) < PC_NAME && (pr->role == PC_ROLE_AXIOM ||
                           pr->role == PC_ROLE_NEGCONJ || !strcmp(args[1], "hypothesis"));
      pc_nprob++;
      ok = 1;
    } else if (pc_nstep <= PC_IMPORT_LIMIT && *args[0] && strlen(args[0]) < PC_NAME) {
      // Unrelated unread records cannot supply a match. If even one
      // unread name is missing or collides, decline the new route.
      char name[PC_NAME];
      pc_name_copy(name, args[0]);
      pc_unread_named++;
      for (int j = 0; j < pc_nstep; j++) {
        if (!strcmp(pc_steps[j].src_name, name)) {
          pc_unread_leaf[j] = 1u;
        }
      }
    }
  }
  for (int i = 0; i < na; i++) free(args[i]);
  return ok;
}

static void pc_collect_labels(Term t, int *stamp, int mark, int *out, int *n, int cap);
#include "atp_cli/pc_stream_fof.c"

// A large flat library may use one include per theory. Count only
// whole direct reads. Nested and typed input keep the ordinary limit.
static int pc_fof_reads(const char *text, size_t len) {
  enum { MAX_FLAT = 1024 };
  if (!pc_strict() || pc_tff_seen || pc_prob_full_tff || !pc_nstep ||
      len < PC_ORIGINAL_INCLUDES * (sizeof("include('x').") - 1u) || len > PC_STREAM_KEEP) {
    return PC_ORIGINAL_INCLUDES;
  }
  const char *p = tp_skip_blank(text);
  int count = 0;
  while (tp_is_include(p)) {
    TpInclude inc;
    const char *end = tp_include_parse(p, &inc);
    int whole = end && *end == '.' && !inc.sel;
    tp_include_free(&inc);
    if (!whole || ++count > MAX_FLAT) {
      return PC_ORIGINAL_INCLUDES;
    }
    p = tp_skip_blank(end + 1);
  }
  return count > PC_ORIGINAL_INCLUDES && !strncmp(p, "fof", 3) ? count : PC_ORIGINAL_INCLUDES;
}

static char *pc_arity_text(char *text);
static void pc_load_problem_text(char *text, const char *path, TpIncludeBudget *budget);

// An include() directive of the problem file at `path`: its expansion
// (tp_include_expand -- FindProof's roots and selection semantics) joins
// the table, or the directive counts as one unread record.
static void pc_load_include(const char *rec, const char *path, TpIncludeBudget *budget) {
  pc_prob_direct_text = 0;
#ifndef THVM_ATP_CLI_NO_MAIN
  if (pc_prob_full_tff) {
    // Read each whole directive exactly once. Nested and selected inputs
    // are outside this profile. A nested directive is an unread record
    // when the recursive call below has no include resolution path.
    TpInclude inc;
    const char *end = tp_include_parse(rec, &inc);
    if (!end) {
      pc_prob_unparsed++;
      return;
    }
    char *text = *end || inc.sel ? NULL : tp_include_read(path, inc.file, budget);
    tp_include_free(&inc);
    if (!text) {
      pc_prob_unparsed++;
    } else {
      tp_blank_comments(text);
      text = pc_arity_text(text);
      int first = pc_tff_inputs.n;
      if (text != NULL) {
        pc_load_problem_text(text, NULL, budget);
      } else {
        pc_prob_unparsed++;
      }
      for (int i = first; i < pc_tff_inputs.n; i++) {
        PcTffRecord *record = pc_tff_inputs.v[i];
        record->include_group = first + 1;
      }
    }
    free(text);
    return;
  }
#endif
  char why[1400];
  char *text = tp_include_expand_bounded(path, rec, 1, NULL, why, sizeof why, budget);
  if (text == NULL) {
    pc_prob_unparsed++;
    if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
      fprintf(stderr, "PCDBG include unread: %s\n", why);
    }
    return;
  }
  tp_blank_comments(text);
  text = pc_arity_text(text);
  if (text == NULL) {
    pc_prob_unparsed++;
    return;
  }
  pc_load_problem_text(text, NULL, budget);
  free(text);
}

// Every '.'-terminated record of comment-blanked problem text into
// pc_prob, include() directives expanded against the problem file at
// `path` (NULL for an expansion, which has none left).  Whatever is not
// read -- an unparseable record, an include that does not expand, an
// unterminated tail -- counts in pc_prob_unparsed.
static void pc_load_problem_text(char *text, const char *path, TpIncludeBudget *budget) {
  int group = path == NULL ? pc_nprob + 1 : 0;
  int depth = 0;
  char *start = text;
  for (char *p = text; *p != '\0'; p++) {
    if (*p == '\'' || *p == '"') {
      const char *e = tp_quote_end(p);
      if (e == NULL) {
        break;
      }
      p = (char *)e;
    } else if (*p == '(' || *p == '[') {
      depth++;
    } else if (*p == ')' || *p == ']') {
      depth--;
    } else if (*p == '.' && depth == 0) {
      *p = '\0';
      const char *rec = tp_skip_blank(start);
      if (*rec != '\0') {
        if (tp_is_include(rec) && path != NULL) {
          pc_load_include(rec, path, budget);
          if (budget->refused) {
            return;
          }
        } else if (budget->flat_fof && (strncmp(rec, "fof", 3) || *pc_gt_ws(rec + 3) != '(')) {
          budget->refused = 1;
          return;
        } else if (!pc_parse_problem_record(rec, group)) {
          pc_prob_unparsed++;
        }
      }
      *p = '.';
      start = p + 1;
    }
  }
  if (*tp_skip_blank(start) != '\0') {
    pc_prob_unparsed++;
  }
}

// text (malloc'd) with the names of g_tff_arity set apart, or NULL.
static char *pc_arity_text(char *text) {
  if (g_tff_narity == 0 || text == NULL) {
    return text;
  }
  char *out = tff_arity_apply(text);
  free(text);
  return out;
}

typedef char PcPath[sizeof pc_proof_dir + PC_NAME + 16];

// The places to look for the problem file dpath: how many.
static int pc_problem_paths(const char *dpath, PcPath cand[4]) {
  const char *base = strrchr(dpath, '/');
  base = (base != NULL) ? base + 1 : dpath;
  int nc = 0;
  if (pc_proof_dir[0] != '\0') {
    snprintf(cand[nc++], sizeof cand[0], "%s/%s", pc_proof_dir, dpath);
    snprintf(cand[nc++], sizeof cand[0], "%s/Problems/%s", pc_proof_dir, base);
    snprintf(cand[nc++], sizeof cand[0], "%s/../Problems/%s", pc_proof_dir, base);
  }
  snprintf(cand[nc++], sizeof cand[0], "%s", dpath);
  return nc;
}

// Fill g_tff_arity from the first problem file that the proof text cites.
static void pc_arity_find(const char *proof) {
  g_tff_narity = 0;
  const char *p = pc_strict() ? strstr(proof, "file('") : NULL;
  const char *e = p != NULL ? strchr(p + 6, '\'') : NULL;
  if (e == NULL || e - (p + 6) >= PC_NAME) {
    return;
  }
  char path[PC_NAME];
  memcpy(path, p + 6, (size_t)(e - (p + 6)));
  path[e - (p + 6)] = '\0';
  PcPath cand[4];
  int    nc   = pc_problem_paths(path, cand);
  char  *text = NULL;
  size_t len  = 0;
  for (int i = 0; i < nc && text == NULL; i++) {
    text = tp_read_file_limited(cand[i], &len, 1u << 24);
  }
  if (text != NULL && memchr(text, '\0', len) == NULL) {
    tp_blank_comments(text);
    tff_arity_scan(text);
  }
  free(text);
}

// Load the problem file named by a file() directive, its include()
// directives expanded exactly as FindProof expands them.  Returns 0 when
// loaded (possibly with pc_prob_unparsed records), -1 when unavailable.
// One problem file per proof (the rules guarantee every directive names
// the same file as the Proof: header); a second, different directive
// path abstains rather than mixing tables.
static int pc_load_problem(const char *dpath) {
  if (pc_prob_state == 1) {
    return strcmp(pc_prob_directive, dpath) == 0 ? 0 : -1;
  }
  if (pc_prob_state == -1) return -1;
  pc_prob_state = -1;
  pc_unread_named = 0;
  memset(pc_unread_leaf, 0, sizeof pc_unread_leaf);
  snprintf(pc_prob_directive, PC_NAME, "%s", dpath);
  if (strlen(dpath) >= PC_NAME) {
    return -1;
  }
  PcPath cand[4];
  int nc = pc_problem_paths(dpath, cand);
  char *text = NULL;
  size_t len = 0;
  int found = -1;
  TpOversizedFile root = {0};
  TpOversizedFile *large = pc_strict() && pc_stream_proof() ? &root : NULL;
  for (int i = 0; i < nc && text == NULL; i++) {
    text = tp_read_file_or_stream(cand[i], &len, PC_ORIGINAL_BYTES, large);
    if (root.fp) {
      // As for a streamed include below, the omitted records stay unread.
      pc_prob_full_tff = pc_prob_direct_text = 0;
      pc_prob_unparsed = 1;
      int ok = pc_stream_problem(root, NULL, 0u);
      fclose(root.fp);
      if (ok) {
        pc_prob_state = 1;
        return 0;
      }
    }
    if (len == SIZE_MAX || (text && memchr(text, '\0', len))) {
      if (getenv("THVM_PROOFCHECK_DBG")) {
        fprintf(stderr, "PCDBG strict original read refused\n");
      }
      free(text);
      return -1;
    }
    found = i;
  }
  if (text == NULL) {
    return -1;
  }
  pc_prob_direct_text = 1;
  pc_prob_full_tff = pc_prob_direct_text && pc_tff_seen && pc_strict() && !pc_nstep;
#ifndef THVM_ATP_CLI_NO_MAIN
  if (pc_prob_direct_text && pc_strict() && !pc_tff_seen && pc_nstep) {
    // An erased FOF proof does not identify its original language.
    // Inspect the first local record before resolving the includes.
    const char *local = tp_skip_blank(text);
    while (tp_is_include(local)) {
      const char *end = tp_record_end(local);
      if (!end) {
        break;
      }
      local = tp_skip_blank(end + 1);
    }
    pc_prob_full_tff = pc_is_tff_record(local);
  }
  if (pc_strict() && !pc_tff_seen && pc_thf_preflight(text, len, cand[found])) {
    free(text);
    pc_prob_state = 1;
    return 0;
  }
#endif
  tp_blank_comments(text);
  text = pc_arity_text(text);
  if (text == NULL) {
    return -1;
  }
  len = strlen(text);
  TpOversizedFile file = {0};
  const char *local_fof = pc_stream_local(text, len);
  int reads = pc_fof_reads(text, len);
  TpIncludeBudget budget = {.bytes = PC_ORIGINAL_BYTES - len, .reads = reads,
                            .flat_fof = reads > PC_ORIGINAL_INCLUDES,
                            .large = local_fof ? &file : NULL};
  pc_load_problem_text(text, cand[found], &budget);
  if (file.fp) {
    int ok = budget.refused && budget.reads == PC_ORIGINAL_INCLUDES - 1 &&
             pc_stream_problem(file, local_fof, len);
    fclose(file.fp);
    if (ok) {
      // Only the cited subset was materialized. Keep pc_prob_unparsed
      // set so absence from that subset can never refute a citation.
      free(text);
      pc_prob_state = 1;
      return 0;
    }
  }
  free(text);
  if (budget.refused) {
    if (getenv("THVM_PROOFCHECK_DBG")) {
      fprintf(stderr, "PCDBG strict include refused: remaining=%zu reads=%d\n",
              budget.bytes, budget.reads);
    }
    return -1;
  }
  pc_prob_state = 1;
  return 0;
}

static int  pc_label_in_prob(u32 L);                       // symbol index section
static int  pc_step_has(int j, u32 L);

// Free variables of `t` (binder-aware) all among the ids in `ok`?
static int pc_fv_within(Term t, const u32 *ok, u32 nok, u8 *bound) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      u32 id = term_ext(t);
      if (id < PC_MAX_RVARS && bound[id]) return 1;
      for (u32 i = 0; i < nok; i++) if (ok[i] == id) return 1;
      return 0;
    }
    case TAG_CTR: {
      u32 lab = term_ext(t);
      if (lab == PC_LAB_ALL || lab == PC_LAB_EX) {
        u32 vid = term_ext(term_ctr_at(t, 0));
        u8 saved = (vid < PC_MAX_RVARS) ? bound[vid] : 0;
        if (vid < PC_MAX_RVARS) bound[vid] = 1;
        int r = pc_fv_within(term_ctr_at(t, 1), ok, nok, bound);
        if (vid < PC_MAX_RVARS) bound[vid] = saved;
        return r;
      }
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++)
        if (!pc_fv_within(term_ctr_at(t, i), ok, nok, bound)) return 0;
      return 1;
    }
    default: return 1;
  }
}

// No record of step j's derivation (j and every ancestor through the
// resolved parents) mentions L.  An unresolved parent fails.
static int pc_cone_free_of(int j, u32 L) {
  static int *stamp = NULL, *stack = NULL;
  static int  cap = 0, epoch = 0;
  if (cap < pc_nstep) {
    free(stamp);
    free(stack);
    cap = pc_nstep;
    stamp = (int *)calloc((size_t)cap, sizeof(int));
    stack = (int *)malloc((size_t)cap * sizeof(int));
    epoch = 0;
    if (stamp == NULL || stack == NULL) {
      cap = 0;
      return 0;
    }
  }
  epoch++;
  int n = 0;
  stack[n++] = j;
  stamp[j] = epoch;
  while (n > 0) {
    int k = stack[--n];
    if (pc_step_has(k, L)) {
      return 0;
    }
    const PcStep *o = &pc_steps[k];
    for (int q = 0; q < o->n_parents; q++) {
      int p = o->par[q];
      if (p < 0) {
        return 0;
      }
      if (stamp[p] != epoch) {
        stamp[p] = epoch;
        stack[n++] = p;
      }
    }
  }
  return 1;
}

// Positive confirmation for introduced(definition) leaves: Vampire's
// function_definition records (mult(a,b) = sF0) and predicate namings
// (p(X) <=> body).  VALID only when the record declares exactly one new
// symbol L and the formula (under its universal prefix) is an equation
// or an equivalence whose one side is EXACTLY L applied to pairwise-
// distinct variables, the other side (the body) free of L and with
// every free variable among L's arguments (![X]: sF0 = f(X) would force
// f constant -- not an extension at all); L occurs in no problem
// formula, no other record declares or independently introduces it;
// and the body uses only problem symbols and symbols declared by
// EARLIER introduced records (well-founded: no definition body can
// reach back through a Skolem witness or a later definition to L).
// Such a definition SET is a conservative extension -- and every
// CONSUMER of the symbols must still confirm its own step, so nothing
// can be smuggled through one.  Never INVALID: shapes this check cannot
// read simply abstain.
static int pc_check_definition(int idx, const char **why) {
  const PcStep *st = &pc_steps[idx];
  (void)why;
  if (st->n_new_syms != 1 || pc_curry_name(st->new_syms[0])) return PC_UNKNOWN;
  u32 L = pc_lookup(st->new_syms[0]);
  if (L == PC_NOT_FOUND) return PC_UNKNOWN;
  Term f = pc_strip_forall(st->formula);
  if (term_tag(f) != TAG_CTR || term_ctr_n(f) != 2) return PC_UNKNOWN;
  u32 shape = term_ext(f);
  if (shape != PC_LAB_EQ && shape != PC_LAB_IFF) return PC_UNKNOWN;
  Term lhs = term_ctr_at(f, 0), rhs = term_ctr_at(f, 1);
  Term def, body;
  if      (term_tag(lhs) == TAG_CTR && term_ext(lhs) == L) { def = lhs; body = rhs; }
  else if (term_tag(rhs) == TAG_CTR && term_ext(rhs) == L) { def = rhs; body = lhs; }
  else return PC_UNKNOWN;
  if (pc_has_label(body, L)) return PC_UNKNOWN;      // recursive definition
  u32 n = term_ctr_n(def);
  static u32 args[PC_MAX_RVARS];
  if (n > PC_MAX_RVARS) return PC_UNKNOWN;
  for (u32 i = 0; i < n; i++) {
    Term a = term_ctr_at(def, i);
    if (term_tag(a) != TAG_FVR) return PC_UNKNOWN;   // non-variable argument
    for (u32 j = 0; j < i; j++)
      if (term_ext(term_ctr_at(def, j)) == term_ext(a)) return PC_UNKNOWN;
    args[i] = term_ext(a);
  }
  {
    static u8 bound[PC_MAX_RVARS];
    memset(bound, 0, sizeof bound);
    if (!pc_fv_within(body, args, n, bound)) return PC_UNKNOWN;
  }
  if (pc_label_in_prob(L)) return PC_UNKNOWN;
  // Unique: no other record declares L or introduces it independently.
  // A definition of another symbol whose body uses L (the Twee goal
  // transformation's f(sk0) = sk1 over sk0) only uses it: that record
  // is confirmed on its own, and its body must be well founded there.
  for (int j = 0; j < pc_nstep; j++) {
    if (j == idx) continue;
    const PcStep *o = &pc_steps[j];
    for (int s = 0; s < o->n_new_syms; s++)
      if (pc_lookup(o->new_syms[s]) == L) return PC_UNKNOWN;   // defined twice
    if (!pc_step_has(j, L)) continue;
    if (o->introduced && o->n_new_syms == 1) continue;
    int from_parent = 0;
    for (int k = 0; k < o->n_parents && !from_parent; k++) {
      int p = o->par[k];
      if (p >= 0 && pc_step_has(p, L)) from_parent = 1;
    }
    if (!from_parent && !(o->st_mask == (1u << PC_ST_THM) && o->rule != R_INPUT))
      return PC_UNKNOWN;                             // another introduction
  }
  // Well-founded body: problem symbols, or symbols another record
  // declares (an introduced definition, or a skolemisation's new symbol,
  // since AVATAR's definitions name components over Skolem constants)
  // whose whole derivation is free of L, so no body reaches back to L.
  {
    static int *stamp = NULL, *buf = NULL;
    static int cap = 0;
    if (cap < pc_nsyms + 1) {
      free(stamp); free(buf);
      cap = pc_nsyms + 1;
      stamp = (int *)malloc((size_t)cap * sizeof(int));
      buf = (int *)malloc((size_t)cap * sizeof(int));
      if (stamp == NULL || buf == NULL) { cap = 0; return PC_UNKNOWN; }
    }
    for (int s = 0; s < pc_nsyms; s++) stamp[s] = -1;
    int nb = 0;
    pc_collect_labels(body, stamp, 1, buf, &nb, pc_nsyms);
    for (int k = 0; k < nb; k++) {
      u32 M = PC_LAB_BASE + (u32)buf[k];
      if (pc_label_in_prob(M)) continue;
      if (st->completion_values &&
          (M == pc_lookup("ifeq") || M == pc_lookup("true") || M == pc_lookup("false"))) {
        continue;
      }
      int declared = 0;
      for (int j = 0; j < pc_nstep && !declared; j++) {
        if (j == idx) continue;
        const PcStep *o = &pc_steps[j];
        int has = 0;
        for (int s = 0; s < o->n_new_syms && !has; s++)
          if (pc_lookup(o->new_syms[s]) == M) has = 1;
        if (has && pc_cone_free_of(j, L)) declared = 1;
      }
      if (!declared) return PC_UNKNOWN;
    }
  }
  return PC_VALID;
}

// Problem-table lookup by formula name (first match), or -1.
static int pc_prob_find(const char *name) {
  for (int i = 0; i < pc_nprob; i++) {
    const PcProb *pr = &pc_prob[i];
    if (!strcmp(pr->long_name ? pr->long_name : pr->name, name)) {
      return i;
    }
  }
  return -1;
}
// A file() formula name that names nothing: absent, or Vampire's
// placeholder 'unknown'.
static int pc_nameless(const char *nm) {
  return nm[0] == '\0' || strcmp(nm, "unknown") == 0;
}

// Some first-order knowledge bases reuse axiom names in different
// includes. Resolve a mismatching first hit only for a literal import of
// the second ground fact. Keep normal first-hit checking in all other cases.
static int pc_other_include_axiom(int idx, int first) {
  const PcStep *st = &pc_steps[idx];
  Term atom = st->formula;
  if (pc_nstep > PC_IMPORT_LIMIT || !st->exact_fof_file || st->thf_info || st->role != PC_ROLE_AXIOM ||
      !pc_prob[first].include_axiom || pc_unread_named != pc_prob_unparsed || pc_unread_leaf[idx] ||
      term_tag(atom) != TAG_CTR || pc_ix_of(term_ext(atom)) < 0 ||
      !term_ctr_n(atom) || term_ctr_n(atom) > 8u || term_eq_struct(atom, pc_prob[first].formula)) {
    return 0;
  }
  for (u32 j = 0u; j < term_ctr_n(atom); j++) {
    Term arg = term_ctr_at(atom, j);
    if (term_tag(arg) != TAG_CTR || pc_ix_of(term_ext(arg)) < 0 || term_ctr_n(arg)) {
      return 0;
    }
  }
  int found = 0;
  for (int j = first + 1; j < pc_nprob; j++) {
    const PcProb *candidate = &pc_prob[j];
    if (strcmp(candidate->name, st->src_name)) {
      continue;
    }
    if (found || !candidate->include_axiom || candidate->include_axiom == pc_prob[first].include_axiom ||
        !term_eq_struct(atom, candidate->formula)) {
      return 0;
    }
    found = 1;
  }
  return found;
}

// Compare a leaf formula against candidate problem formulas.  A
// syntactically (alpha, permuted ALL-prefix, reoriented equation) or
// PROVABLY equivalent candidate confirms the leaf when allow_valid
// (else the match only abstains).  Only a SEMANTIC difference from
// EVERY candidate -- a countermodel of one direction for each -- is a
// demonstrated lie; an undecided comparison abstains.  Large candidate
// sets are not worth the saturations: abstain.
static int pc_leaf_compare(Term leaf, const Term *cand, int ncand,
                           int allow_valid) {
  for (int k = 0; k < ncand; k++)
    if (pc_leaf_syn_eq(leaf, cand[k])) return allow_valid ? PC_VALID : PC_UNKNOWN;
  if (ncand == 0 || ncand > 8) return PC_UNKNOWN;
  int all_differ = 1;
  for (int k = 0; k < ncand; k++) {
    Term a = pc_close(leaf);
    Term b = pc_close(cand[k]);
    Term d1[2] = { a, fol_mk_not(b) };
    AtpStatus s1 = pc_refute(d1, 2);
    if (s1 == ATP_QUEUE_EMPTY) continue;               // demonstrated difference
    Term d2[2] = { b, fol_mk_not(a) };
    AtpStatus s2 = pc_refute(d2, 2);
    if (s2 == ATP_QUEUE_EMPTY) continue;               // demonstrated difference
    if ((s1 == ATP_PROVED || s1 == ATP_REFUTED) &&
        (s2 == ATP_PROVED || s2 == ATP_REFUTED))
      return allow_valid ? PC_VALID : PC_UNKNOWN;      // equivalent
    all_differ = 0;                                    // undecided comparison
  }
  return all_differ ? PC_INVALID : PC_UNKNOWN;
}

// A record with NO source annotation is neither an import (the rules
// make every axiom and conjecture import its formula through a file
// directive) nor an inference: an unjustified assertion.  When its
// formula differs semantically from every problem formula it could
// stand for (the conjecture for a conjecture record; otherwise every
// axiom and the NEGATION of every conjecture) it asserts something the
// problem never gave -- demonstrated (PRV054's axiom p(a), PRV039's
// bare plain q(a)).  A record restating a problem formula without the
// directive only abstains.
static int pc_check_sourceless(int idx, const char **why) {
  const PcStep *st = &pc_steps[idx];
  *why = "record carries no source annotation";
  if (pc_prob_state != 1 || pc_prob_unparsed) return PC_UNKNOWN;
  static Term cand[16];
  int ncand = 0;
  int want_conj = (st->role == PC_ROLE_CONJ);
  for (int i = 0; i < pc_nprob && ncand < 9; i++) {
    int is_conj = (pc_prob[i].role == PC_ROLE_CONJ);
    if (want_conj) {
      if (is_conj) cand[ncand++] = pc_prob[i].formula;
    } else {
      cand[ncand++] = is_conj ? fol_mk_not(pc_close(pc_prob[i].formula))
                              : pc_prob[i].formula;
    }
  }
  if (pc_leaf_compare(st->formula, cand, ncand, 0) == PC_INVALID) {
    *why = "record has no source and asserts a formula the problem does not give";
    return PC_INVALID;
  }
  return PC_UNKNOWN;
}

static int pc_problem_object(Term t) {
  if (term_tag(t) != TAG_CTR || term_ctr_n(t)) {
    return 0;
  }
  int ix = pc_ix_of(term_ext(t));
  return ix >= 0 && pc_sym[ix][0] == '\001' && pc_label_in_prob(term_ext(t));
}

static int pc_distinct_axiom(const PcStep *st) {
  Term l, r, f = st->formula;
  return st->distinct_axiom && !pc_tff_seen && pc_prob_state == 1 &&
         term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_NOT && term_ctr_n(f) == 1u &&
         pc_plain_eq(term_ctr_at(f, 0u), &l, &r) && pc_problem_object(l) &&
         pc_problem_object(r) && term_ext(l) != term_ext(r);
}

// Verify an input step.  Legacy profile: inputs are trusted (the
// internal-trace certification use).  Strict profile: the leaf must
// positively match the problem-file formula it cites --
//   * distinctness of two problem objects                -> confirmed
//   * introduced(definition) of confirmed shape          -> confirmed
//   * other introduced() / missing directive             -> Unknown
//   * no source at all, formula given by no problem
//     formula (pc_check_sourceless)                      -> VerifiedBad
//   * cited name absent (problem file fully parsed)      -> VerifiedBad
//     (the rules: "the checker must verify that the referenced item
//     exists in the problem file")
//   * role lie on the conjecture (either direction)      -> VerifiedBad
//   * alpha-equivalent OR proved-equivalent formula      -> confirmed
//     (real provers reprint leaves with permuted binders; the rules
//     themselves allow the alpha check "using an external ATP", which
//     can only mean equivalence)
//   * semantically DIFFERENT from everything it could
//     cite (countermodel)                                -> VerifiedBad
//   * otherwise                                          -> Unknown
static int pc_check_leaf(int idx, const char **why) {
  PcStep *st = &pc_steps[idx];
  if (!pc_strict()) return PC_VALID;
  if (st->introduced) {
    if (pc_distinct_axiom(st)) {
      *why = "distinct objects from the problem";
      return PC_VALID;
    }
    int v = pc_check_definition(idx, why);
    if (v == PC_VALID) return v;
    *why = "introduced() formula cannot be positively confirmed";
    return PC_UNKNOWN;
  }
  if (st->sourceless) return pc_check_sourceless(idx, why);
  if (st->bad_src) {
    *why = "unreadable file label";
    return PC_UNKNOWN;
  }
  const char *citation = st->long_src ? st->long_src : st->src_name;
  if (st->src_file[0] == '\0') {
    *why = "input step lacks a checkable file directive";
    return PC_UNKNOWN;
  }
  if (pc_load_problem(st->src_file) != 0) {
    *why = "problem file unavailable";
    return PC_UNKNOWN;
  }
  if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
    fprintf(stderr, "PCDBG leaf name=%s cites=%s@%s nprob=%d unparsed=%d\n",
            st->name, citation, st->src_file, pc_nprob, pc_prob_unparsed);
  }
  // Candidate problem formulas this leaf may legitimately import: the
  // named entry, or for a nameless directive (FindProof's bare
  // file('x.p'), Vampire's 'unknown') every ROLE-COMPATIBLE entry.  Role
  // compatibility bakes in the conjecture integrity: claiming a
  // non-conjecture as the conjecture (refuting the wrong statement) or
  // importing the problem's conjecture as a premise (assuming the goal)
  // leaves the candidate set without the lying entry, and the mismatch
  // surfaces as a demonstrated difference below.
  static Term cand[16];
  int ncand = 0, nrole = 0;
  int want_conj = (st->role == PC_ROLE_CONJ);
  if (!pc_nameless(citation)) {
    int named = pc_prob_find(citation);
    if (named < 0) {
      if (pc_prob_unparsed) {
        *why = "cited formula not found (problem file only partially parsed)";
        return PC_UNKNOWN;
      }
      *why = "cites a formula name absent from the problem file";
      return PC_INVALID;
    }
    int is_conj_entry = (pc_prob[named].role == PC_ROLE_CONJ);
    if (want_conj != is_conj_entry) {
      *why = want_conj
           ? "conjecture step cites a non-conjecture problem formula"
           : "the problem's conjecture is imported as a premise";
      return PC_INVALID;
    }
    if (pc_other_include_axiom(idx, named)) {
      *why = "exact ground axiom in a distinct include";
      return PC_VALID;
    }
    cand[ncand++] = pc_prob[named].formula;
  } else {
    for (int i = 0; i < pc_nprob; i++) {
      if ((pc_prob[i].role == PC_ROLE_CONJ) != want_conj) continue;
      nrole++;
      if (ncand < 9) cand[ncand++] = pc_prob[i].formula;
    }
    // Syntactic match over the WHOLE role-compatible set (cheap).
    if (nrole > ncand) {
      for (int i = 0; i < pc_nprob; i++)
        if ((pc_prob[i].role == PC_ROLE_CONJ) == want_conj &&
            pc_leaf_syn_eq(st->formula, pc_prob[i].formula)) return PC_VALID;
      *why = "formula matches no problem formula syntactically";
      return PC_UNKNOWN;
    }
  }
  if (ncand == 0) {
    if (pc_prob_unparsed) {
      *why = "cited formula not found (problem file only partially parsed)";
      return PC_UNKNOWN;
    }
    *why = "cites a formula absent from the problem file";
    return PC_INVALID;
  }
  int v = pc_leaf_compare(st->formula, cand, ncand, 1);
  if (v == PC_VALID) return v;
  if (v == PC_INVALID && !pc_prob_unparsed) {
    *why = "formula differs from every problem formula it could cite";
    return PC_INVALID;
  }
  *why = "formula is not alpha-equivalent to the cited problem formula";
  return PC_UNKNOWN;
}

// ===================================================================
// per-rule step checks
// ===================================================================

// Gather the cited parents' formulas; returns 0 if any is missing.
// Parents resolve ANYWHERE in the file: the ProoVer rules place no
// requirement on record order (the 2026 entry's strictly-earlier scan
// turned shuffled-but-valid proofs into abstains and worse).  Circular
// justification is excluded globally instead: pc_check_structure
// rejects any citation cycle BEFORE step checking starts, so a
// full-range resolution here cannot admit a formula derived from its
// own descendants.
static int pc_parent_formulas(const PcStep *st, Term *out, int *nout) {
  if (st->n_parents > PC_MAX_PARENTS) {
    return 0;
  }
  int n = 0;
  for (int i = 0; i < st->n_parents; i++) {
    int idx = st->par[i];
    if (idx < 0) return 0;
    out[n++] = pc_steps[idx].formula;
  }
  *nout = n;
  return 1;
}

// Structural pass, run before any step check.  Returns 0 with *why /
// *bad_idx set on a DEMONSTRATED structural violation:
//   * duplicate step names with differing formulas (ambiguous
//     citations -- every parent reference to that name is unsound);
//   * a citation cycle (circular justification: with cycles admitted,
//     two steps can each "derive" the other and both pass entailment).
// Also sets pc_dangling when some cited parent resolves to no step, and
// pc_topo when every citation points to an EARLIER record.
static int pc_topo = 1;
static int pc_check_structure(const char **why, int *bad_idx) {
  pc_topo = 1;
  for (int i = 0; i < pc_nstep; i++) {
    int f = pc_find(pc_steps[i].name);
    if (f >= 0 && f != i &&
        !pc_alpha_eq(pc_steps[i].formula, pc_steps[f].formula)) {
      *why = "duplicate step name with differing formulas";
      *bad_idx = i;
      return 0;
    }
  }
  u8  *colour = (u8 *)calloc((size_t)pc_nstep + 1, 1);   // 0 white 1 grey 2 black
  int *stk = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  int *pi  = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  if (colour == NULL || stk == NULL || pi == NULL) {
    free(colour); free(stk); free(pi);
    pc_dangling = 1;
    *bad_idx = -1;
    return 0;
  }
  int ok = 1;
  for (int r = 0; r < pc_nstep && ok; r++) {
    for (int k = 0; k < pc_steps[r].n_parents; k++) {
      int p = pc_steps[r].par[k];
      if (p < 0) pc_dangling = 1;
      else if (p >= r) pc_topo = 0;
    }
    if (pc_steps[r].par_compound) pc_topo = 0;
    if (colour[r] != 0) continue;
    int sp = 0;
    stk[0] = r;
    pi[0] = 0;
    colour[r] = 1;
    while (sp >= 0) {
      int node = stk[sp];
      if (pi[sp] >= pc_steps[node].n_parents) {
        colour[node] = 2;
        sp--;
        continue;
      }
      int k = pi[sp]++;
      int nx = pc_steps[node].par[k];
      if (nx < 0) continue;
      if (colour[nx] == 1) {
        *why = "circular derivation";
        *bad_idx = node;
        ok = 0;
        break;
      }
      if (colour[nx] == 0 && sp + 1 < pc_nstep + 1) {
        colour[nx] = 1;
        sp++;
        stk[sp] = nx;
        pi[sp] = 0;
      }
    }
  }
  free(colour); free(stk); free(pi);
  return ok;
}

static int pc_explicit_negation(Term parent, Term concl) {
  return term_tag(concl) == TAG_CTR && term_ext(concl) == PC_LAB_NOT && term_ctr_n(concl) == 1u &&
         pc_alpha_eq(term_ctr_at(concl, 0), parent);
}

// Stop only at an edge whose rule will actually verify the negation.
// A role annotation, mixed status or positive instantiation is insufficient.
static int pc_is_negation_step(const PcStep *st) {
  if (st->n_parents != 1 || st->par_compound || st->par[0] < 0) {
    return 0;
  }
  const PcStep *parent = &pc_steps[st->par[0]];
  int typed = pc_tff_seen;
#ifndef THVM_ATP_CLI_NO_MAIN
  typed |= pc_thf_original_seen;
#endif
  if (parent->role != PC_ROLE_CONJ) {
    return 0;
  }
  if (!typed && (parent->rule != R_INPUT || parent->introduced)) {
    // Proof-text checking cannot validate type erasure. It can still
    // recognize an explicit negation instead of reporting a positive use.
    return !pc_strict() && parent->erased_normalization && !parent->introduced &&
           st->role == PC_ROLE_NEGCONJ && st->rule == R_NEGCONJ &&
           st->st_mask == (1u << PC_ST_CTH) && pc_explicit_negation(parent->formula, st->formula);
  }
  if (st->rule == R_NEGCONJ) {
    return 1;
  }
  // These rules dispatch to pc_check_entail's cth equivalence check.
  return st->st_mask == (1u << PC_ST_CTH) &&
         (st->rule == R_CONSEQUENCE || st->rule == R_DEDUCTION ||
          st->rule == R_HORN || st->rule == R_UNKNOWN);
}
// pc_conj_pos[i]: record i is a conjecture-role record or derived from
// one through non-negation steps (memoized DFS; the citation graph is
// acyclic once pc_check_structure passed).
static void pc_conj_pos_build(void) {
  free(pc_conj_pos);
  pc_conj_pos = (u8 *)calloc((size_t)pc_nstep + 1, 1);   // 0 unknown 1 no 2 yes
  int *stk = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  int *pi = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  if (pc_conj_pos == NULL || stk == NULL || pi == NULL) {
    free(stk); free(pi);
    free(pc_conj_pos);
    pc_conj_pos = NULL;
    return;
  }
  for (int r = 0; r < pc_nstep; r++) {
    if (pc_conj_pos[r]) continue;
    int sp = 0;
    stk[0] = r; pi[0] = 0;
    while (sp >= 0) {
      int node = stk[sp];
      const PcStep *st = &pc_steps[node];
      if (st->role == PC_ROLE_CONJ) { pc_conj_pos[node] = 2; sp--; continue; }
      if (pc_is_negation_step(st)) { pc_conj_pos[node] = 1; sp--; continue; }
      if (pi[sp] < st->n_parents) {
        int p = st->par[pi[sp]++];
        if (p >= 0 && !pc_conj_pos[p] && sp + 1 <= pc_nstep) {
          sp++; stk[sp] = p; pi[sp] = 0;
        }
        continue;
      }
      u8 v = 1;
      for (int k = 0; k < st->n_parents; k++) {
        int p = st->par[k];
        if (p >= 0 && pc_conj_pos[p] == 2) v = 2;
      }
      pc_conj_pos[node] = v;
      sp--;
    }
  }
  for (int r = 0; r < pc_nstep; r++) pc_conj_pos[r] = (pc_conj_pos[r] == 2);
  free(stk); free(pi);
}
static int pc_check_conj_premise(const char **why, int *bad_idx) {
  pc_conj_pos_build();
  u8  *seen = (u8 *)calloc((size_t)pc_nstep + 1, 1);
  int *stk = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  if (pc_conj_pos == NULL || seen == NULL || stk == NULL) {
    free(seen); free(stk);
    *bad_idx = -1;
    return 0;
  }
  int ok = 1;
  for (int r = 0; r < pc_nstep && ok; r++) {
    const PcStep *root = &pc_steps[r];
    if (root->rule == R_INPUT || !pc_is_false(root->formula) || seen[r]) continue;
    int sp = 0;
    stk[sp++] = r;
    seen[r] = 1;
    while (sp > 0 && ok) {
      int node = stk[--sp];
      const PcStep *st = &pc_steps[node];
      if (pc_is_negation_step(st)) continue;
      for (int k = 0; k < st->n_parents; k++) {
        int p = st->par[k];
        if (p < 0) continue;
        if (pc_steps[p].role == PC_ROLE_CONJ) {
          *why = "the refutation uses the conjecture as a premise (not through its negation)";
          *bad_idx = node;
          ok = 0;
          break;
        }
        if (!seen[p]) { seen[p] = 1; stk[sp++] = p; }
      }
    }
  }
  free(seen); free(stk);
  return ok;
}

// --- symbol occurrence index -------------------------------------------
// Per label: the records whose formula carries it, and whether the
// problem file does.  Built once per pass (pc_sym_index_build) so the
// per-step freshness questions stay linear in the occurrences.
static int *pc_occ_start = NULL;      // CSR offsets, pc_nsyms + 1 entries
static int *pc_occ_rec = NULL;        // record indices
static u8  *pc_in_prob = NULL;        // label - PC_LAB_BASE -> in problem file
static int  pc_occ_built = 0;
static int  pc_occ_ns = 0;          // pc_nsyms when the index was built
static void pc_collect_labels(Term t, int *stamp, int mark, int *out, int *n, int cap) {
  if (term_tag(t) != TAG_CTR) return;
  u32 lab = term_ext(t);
  if (lab >= PC_LAB_BASE && lab < PC_LAB_BASE + (u32)pc_nsyms) {
    int s = (int)(lab - PC_LAB_BASE);
    if (stamp[s] != mark) {
      stamp[s] = mark;
      if (*n < cap) out[(*n)++] = s;
    }
  }
  u32 k = term_ctr_n(t);
  for (u32 i = 0; i < k; i++) pc_collect_labels(term_ctr_at(t, i), stamp, mark, out, n, cap);
}
static void pc_sym_index_build(void) {
  free(pc_occ_start); free(pc_occ_rec); free(pc_in_prob);
  pc_occ_start = NULL; pc_occ_rec = NULL; pc_in_prob = NULL;
  pc_occ_built = 0;
  int ns = pc_nsyms;
  pc_occ_ns = ns;
  int *stamp = (int *)malloc(((size_t)ns + 1) * sizeof(int));
  int *cnt = (int *)calloc((size_t)ns + 2, sizeof(int));
  int *buf = (int *)malloc(((size_t)ns + 1) * sizeof(int));
  pc_in_prob = (u8 *)calloc((size_t)ns + 1, 1);
  if (stamp == NULL || cnt == NULL || buf == NULL || pc_in_prob == NULL) {
    free(stamp); free(cnt); free(buf); return;
  }
  for (int s = 0; s < ns; s++) stamp[s] = -1;
  for (int i = 0; i < pc_nstep; i++) {
    int n = 0;
    pc_collect_labels(pc_steps[i].formula, stamp, i, buf, &n, ns);
    for (int k = 0; k < n; k++) cnt[buf[k] + 1]++;
  }
  for (int s = 0; s < ns; s++) cnt[s + 1] += cnt[s];
  pc_occ_start = (int *)malloc(((size_t)ns + 1) * sizeof(int));
  pc_occ_rec = (int *)malloc(((size_t)cnt[ns] + 1) * sizeof(int));
  if (pc_occ_start == NULL || pc_occ_rec == NULL) {
    free(stamp); free(cnt); free(buf); return;
  }
  memcpy(pc_occ_start, cnt, ((size_t)ns + 1) * sizeof(int));
  for (int s = 0; s < ns; s++) stamp[s] = -1;
  for (int i = 0; i < pc_nstep; i++) {
    int n = 0;
    pc_collect_labels(pc_steps[i].formula, stamp, i, buf, &n, ns);
    for (int k = 0; k < n; k++) pc_occ_rec[cnt[buf[k]]++] = i;
  }
  for (int s = 0; s < ns; s++) stamp[s] = -1;
  for (int j = 0; j < pc_nprob; j++) {
    int n = 0;
    pc_collect_labels(pc_prob[j].formula, stamp, 1000000 + j, buf, &n, ns);
    for (int k = 0; k < n; k++) pc_in_prob[buf[k]] = 1;
  }
  free(stamp); free(cnt); free(buf);
  pc_occ_built = 1;
}
static int pc_label_in_prob(u32 L) {
  if (!pc_occ_built || L < PC_LAB_BASE || L >= PC_LAB_BASE + (u32)pc_occ_ns) {
    for (int j = 0; j < pc_nprob; j++)
      if (pc_has_label(pc_prob[j].formula, L)) return 1;
    return 0;
  }
  return pc_in_prob[L - PC_LAB_BASE];
}
static int pc_step_has(int j, u32 L) { return pc_has_label(pc_steps[j].formula, L); }

// Occurrence modes of label L in a FORMULA: bit 1 = as a predicate
// (atom head), bit 2 = inside a term.
static int pc_label_modes_t(Term t, u32 L) {
  if (term_tag(t) != TAG_CTR) return 0;
  int m = (term_ext(t) == L) ? 2 : 0;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) m |= pc_label_modes_t(term_ctr_at(t, i), L);
  return m;
}
static int pc_label_modes(Term f, u32 L) {
  if (term_tag(f) != TAG_CTR) return 0;
  u32 lab = term_ext(f);
  switch (lab) {
    case PC_LAB_NOT: case PC_LAB_AND: case PC_LAB_OR:
    case PC_LAB_IMP: case PC_LAB_IFF: {
      int m = 0;
      u32 n = term_ctr_n(f);
      for (u32 i = 0; i < n; i++) m |= pc_label_modes(term_ctr_at(f, i), L);
      return m;
    }
    case PC_LAB_ALL: case PC_LAB_EX:
      return pc_label_modes(term_ctr_at(f, 1), L);
    case PC_LAB_EQ: {
      int m = 0;
      for (u32 i = 0; i < term_ctr_n(f); i++) m |= pc_label_modes_t(term_ctr_at(f, i), L);
      return m;
    }
    default: {
      int m = (lab == L) ? 1 : 0;
      for (u32 i = 0; i < term_ctr_n(f); i++) m |= pc_label_modes_t(term_ctr_at(f, i), L);
      return m;
    }
  }
}

// Same resolved parent set, rule and status: one inference's outputs.
static int pc_siblings(const PcStep *a, const PcStep *b) {
  if (a->n_parents != b->n_parents || a->n_parents == 0) return 0;
  if (a->par_compound || b->par_compound) return 0;
  if (strcmp(a->rule_name, b->rule_name) != 0 || a->st_mask != b->st_mask) return 0;
  for (int i = 0; i < a->n_parents; i++) {
    int hit = 0;
    for (int j = 0; j < b->n_parents && !hit; j++) hit = (a->par[i] == b->par[j]);
    if (!hit || a->par[i] < 0) return 0;
  }
  return 1;
}

// Skolem/definition-symbol freshness by UNIQUE INTRODUCTION SOURCE.
// Collect every record carrying L; a SOURCE is one none of whose
// resolved parents carries L.  Acyclicity makes every occurrence chain
// end at a source, so ONE introduction source means the symbol flows
// only downstream of one witness choice.  A descendant-cone-of-the-
// skolemize-step test is WRONG here: Vampire introduces the symbol in a
// separate introduced(..[skolem_symbol_introduction]) LEAF that the
// skolemisation step cites as a PARENT.  Sources that cannot constrain
// L are not introductions:
//   * a thm-only record: its conclusion is entailed by L-free premises,
//     so it holds for EVERY interpretation of L (a use such as
//     instantiating a universal axiom at the Skolem constant -- PRV019,
//     PRV089 -- or a tautology mentioning it -- PRV076); it must still
//     confirm on its own before any VerifiedGood;
//   * a record declaring only OTHER symbols (a definition/naming USE:
//     Vampire's avatar_definition leaves mention Skolem terms with no
//     parents).
// Sibling sources (one inference over the same parents: same rule and
// status) carrying a symbol used only as a PREDICATE are one
// introduction: a definitional (Tseitin) transformation names its
// subformulas across several emitted clauses (CSR021's def36).  A
// FUNCTION symbol gets no such grouping: two sibling skolemisations
// sharing a witness fabricate p(sk)&q(sk) from ?[X]p(X)&?[X]q(X).
// Two or more introductions are the demonstrated reuse violation, as
// is L in the problem file.  `specified` (the mandated skolemize rule,
// which declares the symbol NEW at this very step) also makes an
// occurrence in the step's own parent a violation (EVL003's groom
// re-skolemizes with sK0), and an introduction anywhere else when this
// step's result does not carry the symbol (a vacuous binder).
static int pc_sk_fresh(int idx, u32 L, int specified, const char **why) {
  const PcStep *me = &pc_steps[idx];
  if (pc_label_in_prob(L)) {
    *why = "Skolem symbol already occurs in the problem file";
    return PC_INVALID;
  }
  if (specified) {
    for (int k = 0; k < me->n_parents; k++) {
      int p = me->par[k];
      if (p >= 0 && pc_step_has(p, L)) {
        *why = "declared new symbol already occurs in the step's parent";
        return PC_INVALID;
      }
    }
  }
  if (pc_dangling) {
    *why = "Skolem freshness undecidable (incomplete citation graph)";
    return PC_UNKNOWN;
  }
  const int *list = NULL;
  int nlist = 0;
  static int *tmp = NULL, *grp = NULL;
  static int tmp_cap = 0;
  if (tmp_cap < pc_nstep + 1) {
    free(tmp); free(grp);
    tmp_cap = pc_nstep + 1;
    tmp = (int *)malloc((size_t)tmp_cap * sizeof(int));
    grp = (int *)malloc((size_t)tmp_cap * sizeof(int));
    if (tmp == NULL || grp == NULL) { tmp_cap = 0; return PC_UNKNOWN; }
  }
  if (pc_occ_built && L >= PC_LAB_BASE && L < PC_LAB_BASE + (u32)pc_occ_ns) {
    int s = (int)(L - PC_LAB_BASE);
    list = pc_occ_rec + pc_occ_start[s];
    nlist = pc_occ_start[s + 1] - pc_occ_start[s];
  } else {
    for (int j = 0; j < pc_nstep; j++) if (pc_step_has(j, L)) tmp[nlist++] = j;
    list = tmp;
  }
  int pred_only = 1;
  for (int q = 0; q < nlist; q++)
    if (pc_label_modes(pc_steps[list[q]].formula, L) & 2) pred_only = 0;
  int nsrc = 0, me_src = 0;
  for (int q = 0; q < nlist; q++) {
    int j = list[q];
    const PcStep *o = &pc_steps[j];
    int from_parent = 0;
    for (int k = 0; k < o->n_parents && !from_parent; k++) {
      int p = o->par[k];
      if (p >= 0 && pc_step_has(p, L)) from_parent = 1;
    }
    if (from_parent) continue;
    if (o->n_new_syms > 0) {
      int declares_L = 0;
      for (int s = 0; s < o->n_new_syms && !declares_L; s++)
        if (pc_lookup(o->new_syms[s]) == L) declares_L = 1;
      if (!declares_L) continue;                 // a use of L by a naming record
    }
    if (o->st_mask == (1u << PC_ST_THM) && o->rule != R_INPUT) continue;
    int merged = 0;
    if (pred_only)
      for (int g = 0; g < nsrc && !merged; g++) merged = pc_siblings(o, &pc_steps[grp[g]]);
    if (j == idx) me_src = 1;
    if (merged) continue;
    grp[nsrc++] = j;
  }
  if (specified && !me_src && nsrc > 0) {
    *why = "declared new symbol is introduced elsewhere in the proof";
    return PC_INVALID;
  }
  if (nsrc == 1 || (nsrc == 0 && specified)) return PC_VALID;
  if (nsrc == 0) {                       // unreachable once cycles are barred
    *why = "Skolem freshness undecidable";
    return PC_UNKNOWN;
  }
  *why = "Skolem symbol is not fresh (reused)";
  return PC_INVALID;
}

// Re-fetch the current step's parent/conclusion handles from pc_steps
// after a rooted eq-session collection: pc_refresh_formulas already
// rewrote pc_steps with the relocated Terms, but the pc_entails frame's
// handles are stale from-space Terms.  Fills out[0..np) and *concl;
// returns 0 (caller abstains) if the step context is missing or the
// parent count changed.
static int pc_refresh_step_handles(Term *out, int np, Term *concl) {
  if (g_pc_cur_idx < 0 || g_pc_cur_idx >= pc_nstep) return 0;
  int rnp = 0;
  if (!pc_parent_formulas(&pc_steps[g_pc_cur_idx], out, &rnp)) return 0;
  if (rnp != np) return 0;
  *concl = pc_steps[g_pc_cur_idx].formula;
  return 1;
}

static int pc_has_quant(Term t) {
  if (term_tag(t) != TAG_CTR) return 0;
  u32 lab = term_ext(t);
  if (lab == PC_LAB_ALL || lab == PC_LAB_EX) return 1;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) if (pc_has_quant(term_ctr_at(t, i))) return 1;
  return 0;
}

// A countermodel over a PARTIAL premise set (an unresolvable compound
// parent was dropped) demonstrates nothing about the real step.
static int pc_demote_partial(const PcStep *st, int v, const char **why) {
  if (v == PC_INVALID && st->par_compound) {
    *why = "countermodel uses only the resolved premises";
    return PC_UNKNOWN;
  }
  return v;
}

static int pc_check_instantiate(const PcStep *st, const char **why) {
  Term par[PC_MAX_PARENTS]; int np;
  if (!pc_parent_formulas(st, par, &np) || np < 1) { *why = "parent missing"; return PC_UNKNOWN; }
  // Fast path: the conclusion is a direct substitution instance of the
  // parent's matrix.  Only for QUANTIFIER-FREE matrix and conclusion:
  // the matcher reads binders as ordinary variables, so a nested
  // quantifier would let a free pattern variable capture a bound one
  // (![X]:?[Y]:r(X,Y) "instantiated" to ?[Y]:r(Y,Y) -- not entailed).
  Term pat = pc_strip_forall(par[0]);
  if (!pc_has_quant(pat) && !pc_has_quant(st->formula) &&
      pc_max_var(pat) < REWRITE_MAX_VAR) {
    RewriteSubst sub; memset(&sub, 0, sizeof sub);
    if (thvm_match(pat, st->formula, &sub)) {
      *why = "conclusion is a substitution instance of the parent";
      return PC_VALID;
    }
  }
  // otherwise settle by entailment (an instance is a consequence).
  int v = pc_entails(par, np, st->formula);
  if (v == PC_VALID) {
    *why = "entailment confirmed";
  } else if (v == PC_UNKNOWN) {
    *why = "instantiation could not be confirmed";
  } else if (!(st->st_mask & ((1u << PC_ST_THM) | (1u << PC_ST_CTH)))) {
    *why = "step does not claim entailment; left unconfirmed";
    v = PC_UNKNOWN;
  } else {
    *why = "conclusion is not an instance of the parent";
  }
  return pc_demote_partial(st, v, why);
}

// conclusion == not(parent) by the NNF fast path or mutual entailment.
// PC_INVALID only on a countermodel of one direction.
static int pc_negation_equiv(Term parent, Term concl) {
  if (pc_explicit_negation(parent, concl)) {
    return PC_VALID;
  }
  Term negp = fol_mk_not(parent);
  if (pc_alpha_eq(fol_nnf(negp), fol_nnf(concl))) return PC_VALID;
  Term f1[2] = { negp, fol_mk_not(concl) };     // (~parent) & (~concl)
  Term f2[2] = { concl, parent };               // (concl) & (parent)
  AtpStatus s1 = pc_refute(f1, 2);
  AtpStatus s2 = pc_refute(f2, 2);
  int e1 = (s1 == ATP_PROVED || s1 == ATP_REFUTED);
  int e2 = (s2 == ATP_PROVED || s2 == ATP_REFUTED);
  if (e1 && e2) return PC_VALID;
  if (s1 == ATP_QUEUE_EMPTY || s2 == ATP_QUEUE_EMPTY) return PC_INVALID;
  return PC_UNKNOWN;
}

static int pc_check_negconj(const PcStep *st, const char **why) {
  Term par[PC_MAX_PARENTS]; int np;
  if (!pc_parent_formulas(st, par, &np) || np < 1) { *why = "parent missing"; return PC_UNKNOWN; }
  // The parent must BE the conjecture: negating any other formula (an
  // axiom, say) yields a refutation of axioms-versus-their-own-negation
  // that proves nothing about the conjecture, yet can pass the
  // equivalence check below when the negations happen to align.  A
  // RESOLVED non-conjecture parent is the demonstrated violation.
  {
    int cidx = st->par[0];
    if (cidx < 0) {
      *why = "negated_conjecture parent missing";
      return PC_UNKNOWN;
    }
    if (pc_steps[cidx].role != PC_ROLE_CONJ) {
      *why = "negated_conjecture parent is not the conjecture";
      return PC_INVALID;
    }
  }
  int v = pc_negation_equiv(par[0], st->formula);
  if (v == PC_INVALID) *why = "not the negation of the conjecture";
  else if (v == PC_UNKNOWN) *why = "negation could not be settled";
  return v;
}

// Collect the argument tuple of every L-headed subterm in `t`.  All
// occurrences must carry the SAME tuple of plain variables (a proper
// Skolem function is applied uniformly to its scope variables);
// anything else returns -1.  Returns 0 if no occurrence, 1 otherwise.
static int pc_sk_args(Term t, u32 L, u32 *av, u32 *na, int *have) {
  if (term_tag(t) != TAG_CTR) return 0;
  if (term_ext(t) == L) {
    u32 n = term_ctr_n(t);
    if (n > PC_MAX_RVARS) return -1;
    for (u32 i = 0; i < n; i++)
      if (term_tag(term_ctr_at(t, i)) != TAG_FVR) return -1;   // non-variable argument
    if (!*have) {
      *have = 1; *na = n;
      for (u32 i = 0; i < n; i++) av[i] = term_ext(term_ctr_at(t, i));
    } else if (*na != n) {
      return -1;
    } else {
      for (u32 i = 0; i < n; i++) if (av[i] != term_ext(term_ctr_at(t, i))) return -1;
    }
    return 1;
  }
  int found = 0;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    int r = pc_sk_args(term_ctr_at(t, i), L, av, na, have);
    if (r < 0) return -1;
    found |= r;
  }
  return found;
}

// Replace every L-headed subterm by the variable V.
static Term pc_sk_abstract(Term t, u32 L, u32 V) {
  if (term_tag(t) != TAG_CTR) return t;
  if (term_ext(t) == L) return term_new_fvr(V);
  u32 n = term_ctr_n(t);
  if (n == 0) return t;
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  int changed = 0;
  for (u32 i = 0; i < n; i++) {
    Term c = term_ctr_at(t, i);
    kids[i] = pc_sk_abstract(c, L, V);
    if (kids[i] != c) changed = 1;
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  term_kids_release(kids, stk);
  return r;
}

// Insert `exists V` into the quantifier prefix of `f` at the outermost
// point where every Skolem argument variable is already universally
// bound.  V must not fall under a universal that is NOT an argument
// (the witness would gain a dependence the Skolem term does not have);
// existentials may be passed freely (their witnesses are functions of
// the outer universals already).  *ok = 0 when no sound placement
// exists.
static Term pc_sk_place(Term f, u32 V, const u32 *av, u32 na, u32 bound,
                        int *ok) {
  if (bound == na)
    return fol_mk_ex(term_new_fvr(V), f);
  if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_ALL) {
    Term var = term_ctr_at(f, 0), body = term_ctr_at(f, 1);
    u32 vid = term_ext(var);
    int is_arg = 0;
    for (u32 i = 0; i < na; i++) if (av[i] == vid) is_arg = 1;
    if (!is_arg) { *ok = 0; return f; }
    return fol_mk_all(var, pc_sk_place(body, V, av, na, bound + 1, ok));
  }
  if (term_tag(f) == TAG_CTR && term_ext(f) == PC_LAB_EX) {
    Term var = term_ctr_at(f, 0), body = term_ctr_at(f, 1);
    return fol_mk_ex(var, pc_sk_place(body, V, av, na, bound, ok));
  }
  *ok = 0;   // matrix reached with argument variables unbound
  return f;
}

// Replay the transformation before trying semantic entailment. This keeps
// witnesses at their lexical binders even when clausification moved the
// remaining universal quantifiers to the front of the result.
static int pc_skolem_step_matches(Term parent, Term conclusion, const u32 *names, u32 count) {
  if (pc_nsyms > 0 && pc_lab_of(pc_nsyms - 1) >= FOL_LAB_SKOLEM_BASE) {
    return 0;
  }
  for (u32 i = 0; i < count; i++) {
    if (pc_has_label(parent, names[i])) {
      return 0;
    }
    for (u32 j = 0; j < i; j++) {
      if (names[i] == names[j]) {
        return 0;
      }
    }
  }
  u64 mark = HEAP_NEXT;
  u32 saved_next = g_fol_skolem_next;
  u8 saved_out = g_fol_sk_out;
  Term normal = fol_nnf_bounded(pc_close(parent), 65536u);
  int matches = 0;
  // FindProof's clausifier Skolemizes over the free variables of the
  // existential's scope (fol_skolemize_min); other provers over every
  // enclosing universal.  The replay leaves every universal implicit, so
  // the conclusion's prefix may list them in any order.
  for (int pass = 0; normal != 0 && !matches && pass < 2; pass++) {
    fol_reset_skolem();
    Term skolemized = pass == 0 ? fol_skolemize_min(normal) : fol_skolemize(normal);
    if (!g_fol_sk_out && g_fol_skolem_next == count) {
      matches = pc_alpha_match(pc_strip_forall(skolemized), pc_strip_forall(conclusion), names,
                               count);
    }
  }
  g_fol_skolem_next = saved_next;
  g_fol_sk_out = saved_out;
  HEAP_NEXT = mark;
  return matches;
}

// The parent's extended NNF (fol_ennf: negations on atoms, equivalences
// kept, a negated one written as ~(p <=> q) over the normal forms of p
// and q) is the conclusion up to bound variable names.
static int pc_ennf_step_matches(Term parent, Term conclusion) {
  u64 mark = HEAP_NEXT;
  Term closed = pc_close(parent);
  u64 form_mark = HEAP_NEXT;
  int matches = pc_alpha_eq(fol_ennf(closed), conclusion);
  if (!matches) {
    HEAP_NEXT = form_mark;
    matches = pc_alpha_eq(fol_ennf(fol_vampire_order(closed)), conclusion);
  }
  if (!matches) {
    HEAP_NEXT = form_mark;
    Term folded = fol_simplify_true_false(closed, PC_LAB_TRUE, PC_LAB_FALSE);
    matches = pc_alpha_eq(fol_ennf(fol_vampire_order(folded)), conclusion);
  }
  HEAP_NEXT = mark;
  return matches;
}

// A skolemisation step that introduces no symbol only moves universal
// quantifiers to the front: the conclusion's matrix is the replayed
// Skolemization's up to a renaming of variables, whatever order the two
// universal prefixes list them in.
static int pc_prenex_step_matches(Term parent, Term conclusion) {
  u64 mark = HEAP_NEXT;
  u32 saved_next = g_fol_skolem_next;
  u8 saved_out = g_fol_sk_out;
  Term normal = fol_nnf_bounded(pc_close(parent), 65536u);
  int matches = 0;
  if (normal != 0) {
    fol_reset_skolem();
    Term skolemized = fol_skolemize(normal);
    if (!g_fol_sk_out && g_fol_skolem_next == 0u) {
      matches = pc_alpha_match(pc_strip_forall(skolemized), pc_strip_forall(conclusion), NULL, 0u);
    }
  }
  g_fol_skolem_next = saved_next;
  g_fol_sk_out = saved_out;
  HEAP_NEXT = mark;
  return matches;
}

// Semantic skolemisation check: the legacy profile's `skolemize` and
// every profile's FOREIGN esa records that declare new symbols (a
// prover's skolemisation / cnf_transformation).  `specified` == 1: the
// mandated rule name, so shape failures are demonstrated; 0: only the
// freshness violation stands, other failures abstain.
static int pc_check_skolemize(int idx, int specified, const char **why) {
  const PcStep *st = &pc_steps[idx];
  if (st->new_sym[0] == '\0') { *why = "no declared Skolem symbol"; return PC_UNKNOWN; }
  // The full declared list: real prover skolemisation records introduce
  // SEVERAL symbols in one step (SEU140+2's f50_sk declares three).
  int nsyms = (st->n_new_syms > 0) ? st->n_new_syms : 1;
  int structural_only = nsyms > PC_MAX_NEWSYMS;
  if (nsyms > PC_FOF_NEWSYMS || (structural_only && (!st->fof_skolems || specified ||
      st->st_mask != (1u << PC_ST_ESA) || st->n_parents != 1 || st->par_compound))) {
    *why = "too many Skolem symbols for semantic replay";
    return PC_UNKNOWN;
  }
  u32 Ls[PC_FOF_NEWSYMS];
  for (int s = 0; s < nsyms; s++) {
    const char *nm = (st->n_new_syms > 0) ? st->new_syms[s] : st->new_sym;
    if (pc_curry_name(nm)) {
      *why = "declared symbol is read through the wide-functor encoding";
      return PC_UNKNOWN;
    }
    Ls[s] = pc_lookup(nm);
    // every declared symbol must actually occur in the resulting formula
    if (Ls[s] == PC_NOT_FOUND || !pc_has_label(st->formula, Ls[s])) {
      *why = "declared Skolem symbol absent from the result";
      return specified ? PC_INVALID : PC_UNKNOWN;
    }
    // Abstracting a symbol into a first-order variable is meaningful
    // only in TERM position: a predicate (a definition such as a Tseitin
    // name) would become a variable ATOM, which the saturation unifies
    // with every literal -- confirming anything.
    if (pc_label_modes(st->formula, Ls[s]) & 1) {
      *why = "declared symbol is a predicate (definition), not a Skolem function";
      int fv = pc_sk_fresh(idx, Ls[s], specified, why);
      return fv == PC_INVALID ? fv : PC_UNKNOWN;
    }
  }
  // must be FRESH: no other introduction source per symbol
  for (int s = 0; s < nsyms; s++) {
    int fv = pc_sk_fresh(idx, Ls[s], specified, why);
    if (fv != PC_VALID) return fv;
  }
  // The step must relate to its PARENT: freshness alone would let a
  // "skolemize" step smuggle in an arbitrary claim wrapped around a
  // fresh symbol.  Soundness condition: the parent entails the
  // conclusion with every Skolem term abstracted to an existential
  // placed exactly where that Skolem's argument tuple binds -- then any
  // model of the parent interprets the fresh symbols as the witness
  // functions, so the step is a conservative (esa) extension.  Symbols
  // are re-existentialised in declaration order, outermost first.
  Term par[PC_MAX_PARENTS]; int np;
  if (!pc_parent_formulas(st, par, &np) || np < 1) {
    *why = "skolemize parent missing";
    return PC_UNKNOWN;
  }
  if (np == 1 && st->n_parents == 1 && !st->par_compound &&
      st->ns_kind == PC_NS_SKOLEM && st->n_ns_ann == 1 &&
      strcmp(st->rule_name, "skolemisation") == 0 &&
      pc_skolem_step_matches(par[0], st->formula, Ls, (u32)nsyms)) {
    *why = "scope-preserving Skolemization";
    return PC_VALID;
  }
  // The semantic fallback has a separate argument table per symbol.
  if (structural_only) {
    *why = "large witness list differs from the reconstructed Skolemization";
    return PC_UNKNOWN;
  }
  static u32 avs[PC_MAX_NEWSYMS][PC_MAX_RVARS];
  u32 nas[PC_MAX_NEWSYMS];
  for (int s = 0; s < nsyms; s++) {
    int have = 0;
    nas[s] = 0;
    if (pc_sk_args(st->formula, Ls[s], avs[s], &nas[s], &have) < 0) {
      *why = "Skolem symbol applied non-uniformly";
      return PC_UNKNOWN;
    }
  }
  u32 Vbase = pc_max_var(st->formula) + 1u;
  Term target = st->formula;
  for (int s = 0; s < nsyms; s++)
    target = pc_sk_abstract(target, Ls[s], Vbase + (u32)s);
  for (int s = nsyms - 1; s >= 0; s--) {
    int placed = 1;
    target = pc_sk_place(target, Vbase + (u32)s, avs[s], nas[s], 0, &placed);
    if (!placed) {
      *why = "no sound placement for the Skolem witness";
      return PC_UNKNOWN;
    }
  }
  int v = pc_entails(par, np, target);
  if (v == PC_VALID) return PC_VALID;
  if (v == PC_INVALID && !specified) v = PC_UNKNOWN;
  *why = (v == PC_INVALID)
       ? "conclusion is not a Skolemization of the parent"
       : "Skolemization could not be settled";
  return pc_demote_partial(st, v, why);
}

// --- the specified skolemize rule (strict profile) ----------------------
// ProoVer 2026 rules: a skolemization step must use the rule name
// skolemize; have status esa; introduce exactly one new Skolem symbol,
// declared with new_symbols(skolem, [sK]); indicate with
// skolemize(Var, sK(...)) the existentially quantified variable it
// eliminates and the Skolem term replacing it; the Skolem term must
// depend on at least the universally quantified variables appearing in
// the skolemized existential formula; and the result must be a correct
// skolemization of its parent.  Every obligation is syntactic, so each
// failure is demonstrated -- including skolemizations that happen to
// be semantically harmless (PRV083 eliminates a UNIVERSAL, PRV084 an
// existential of negative polarity, PRV095 puts the witness where the
// vacuous binder had no occurrence, PRV092 cites two parents, PRV093
// omits the annotation, PRV038/PRV058 claim status thm).
//
// Candidate positions: quantifier nodes of the parent binding a
// variable NAMED Var whose effective polarity is existential (a
// positive ? or a negative !; nothing under <=>).  Each is tried: the
// Skolem term is parsed in the scope of that node (its arguments must
// name binders in scope, or free variables), and the expected result
// -- the parent with that one quantifier removed and Var := the Skolem
// term -- must be alpha-equivalent to the step's formula.
typedef struct {
  Term node;                 // the eliminated quantifier node
  int  scope[PC_MAX_RVARS];  // binder ids on the path, outermost first
  u8   univ[PC_MAX_RVARS];   // ... universal in polarity?
  int  nscope;
} PcSkCand;
#define PC_SK_MAXCAND 16
static PcSkCand pc_skc[PC_SK_MAXCAND];
static int pc_nskc;
static int pc_skc_trunc;     // candidate search hit a bound: never INVALID
static const char *pc_sk_varname;
// pol: +1 positive, -1 negative, 0 both (under <=>).
static void pc_sk_find(Term f, int pol, int *scope, u8 *univ, int ns) {
  if (term_tag(f) != TAG_CTR) return;
  u32 lab = term_ext(f);
  switch (lab) {
    case PC_LAB_NOT: pc_sk_find(term_ctr_at(f, 0), -pol, scope, univ, ns); return;
    case PC_LAB_AND: case PC_LAB_OR:
      pc_sk_find(term_ctr_at(f, 0), pol, scope, univ, ns);
      pc_sk_find(term_ctr_at(f, 1), pol, scope, univ, ns);
      return;
    case PC_LAB_IMP:
      pc_sk_find(term_ctr_at(f, 0), -pol, scope, univ, ns);
      pc_sk_find(term_ctr_at(f, 1), pol, scope, univ, ns);
      return;
    case PC_LAB_IFF:
      pc_sk_find(term_ctr_at(f, 0), 0, scope, univ, ns);
      pc_sk_find(term_ctr_at(f, 1), 0, scope, univ, ns);
      return;
    case PC_LAB_ALL: case PC_LAB_EX: {
      Term var = term_ctr_at(f, 0);
      u32 vid = term_ext(var);
      int is_ex = (lab == PC_LAB_EX);
      int exist = (pol == 1 && is_ex) || (pol == -1 && !is_ex);
      int unive = (pol == 1 && !is_ex) || (pol == -1 && is_ex);
      if (exist && vid < PC_MAX_RVARS && strcmp(pc_vname[vid], pc_sk_varname) == 0) {
        if (pc_nskc < PC_SK_MAXCAND) {
          PcSkCand *c = &pc_skc[pc_nskc++];
          c->node = f;
          c->nscope = ns;
          for (int i = 0; i < ns; i++) { c->scope[i] = scope[i]; c->univ[i] = univ[i]; }
        } else {
          pc_skc_trunc = 1;
        }
      }
      if (ns < PC_MAX_RVARS) {
        scope[ns] = (int)vid;
        univ[ns] = (u8)unive;
        pc_sk_find(term_ctr_at(f, 1), pol, scope, univ, ns + 1);
      } else {
        pc_skc_trunc = 1;
      }
      return;
    }
    default: return;
  }
}
// Substitute variable id `vid` by `repl` (ids are binder-unique after
// parsing, so no capture can arise).
static Term pc_subst_var(Term t, u32 vid, Term repl) {
  if (term_tag(t) == TAG_FVR) return term_ext(t) == vid ? repl : t;
  if (term_tag(t) != TAG_CTR) return t;
  u32 n = term_ctr_n(t);
  if (n == 0) return t;
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  int ch = 0;
  for (u32 i = 0; i < n; i++) {
    Term c = term_ctr_at(t, i);
    kids[i] = pc_subst_var(c, vid, repl);
    if (kids[i] != c) ch = 1;
  }
  Term r = ch ? term_new_ctr(term_ext(t), kids, n) : t;
  term_kids_release(kids, stk);
  return r;
}
// Replace the node `target` (by identity) inside f with `repl`.
static Term pc_replace_node(Term f, Term target, Term repl, int *done) {
  if (f == target) { *done = 1; return repl; }
  if (term_tag(f) != TAG_CTR) return f;
  u32 n = term_ctr_n(f);
  if (n == 0) return f;
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  int ch = 0;
  for (u32 i = 0; i < n; i++) {
    Term c = term_ctr_at(f, i);
    kids[i] = (*done) ? c : pc_replace_node(c, target, repl, done);
    if (kids[i] != c) ch = 1;
  }
  Term r = ch ? term_new_ctr(term_ext(f), kids, n) : f;
  term_kids_release(kids, stk);
  return r;
}
static int pc_var_free_in(Term t, u32 vid) {
  if (term_tag(t) == TAG_FVR) return term_ext(t) == vid;
  if (term_tag(t) != TAG_CTR) return 0;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) if (pc_var_free_in(term_ctr_at(t, i), vid)) return 1;
  return 0;
}

static int pc_check_skolemize_spec(int idx, const char **why) {
  const PcStep *st = &pc_steps[idx];
  if (st->st_mask != (1u << PC_ST_ESA)) {
    *why = "skolemize step must have status esa (and no other status)";
    return PC_INVALID;
  }
  if (st->n_parents != 1 || st->par_compound) {
    *why = "skolemize step must cite exactly one parent";
    return PC_INVALID;
  }
  if (st->n_ns_ann != 1 || st->ns_kind != PC_NS_SKOLEM || st->n_new_syms != 1) {
    *why = "skolemize step must declare exactly one symbol with new_symbols(skolem, [sK])";
    return PC_INVALID;
  }
  if (st->n_sk_ann != 1 || st->sk_var == NULL || st->sk_term == NULL) {
    *why = "skolemize step lacks its skolemize(Var, sK(...)) annotation";
    return PC_INVALID;
  }
  int pidx = st->par[0];
  if (pidx < 0) { *why = "skolemize parent missing"; return PC_UNKNOWN; }
  if (pc_curry_name(st->new_syms[0])) {
    *why = "Skolem symbol is read through the wide-functor encoding";
    return PC_UNKNOWN;
  }
  // Interned on demand: a vacuous binder's Skolem symbol legitimately
  // occurs in no formula at all (PRV096 eliminates ?[Y] from p(a)).
  u32 L = pc_intern(st->new_syms[0]);
  if (L == PC_NOT_FOUND) { *why = "symbol table full"; return PC_UNKNOWN; }
  // Re-parse the parent with its variable NAMES (the annotation speaks
  // in them).  pc_vname then names the parent's ids until the next parse.
  const PcStep *ps = &pc_steps[pidx];
  PcParse sc;
  Term P = (ps->ftext != NULL) ? pc_parse_formula(ps->ftext, &sc) : 0;
  if (P == 0) { *why = "skolemize parent could not be re-read"; return PC_UNKNOWN; }
  static int pfree[PC_MAX_RVARS];
  int npfree = sc.nfree;
  for (int i = 0; i < npfree; i++) pfree[i] = pc_free_id[i];
  pc_nskc = 0;
  pc_skc_trunc = 0;
  pc_sk_varname = st->sk_var;
  {
    static int scope[PC_MAX_RVARS];
    static u8 univ[PC_MAX_RVARS];
    pc_sk_find(P, 1, scope, univ, 0);
  }
  if (pc_nskc == 0) {
    *why = "skolemize(Var, ...) names no existentially quantified variable of the parent";
    return pc_skc_trunc ? PC_UNKNOWN : PC_INVALID;
  }
  const char *fail = "result is not the parent with the variable replaced by the Skolem term";
  for (int c = 0; c < pc_nskc; c++) {
    PcSkCand *cd = &pc_skc[c];
    Term T = pc_parse_term_ctx(st->sk_term, cd->scope, cd->nscope, pfree, npfree);
    if (T == 0) { fail = "Skolem term uses a variable not in scope"; continue; }
    if (pc_ap2_lab != PC_NOT_FOUND && term_tag(T) == TAG_CTR && term_ext(T) == pc_ap2_lab) {
      *why = "Skolem term is read through the wide-functor encoding";
      return PC_UNKNOWN;
    }
    if (term_tag(T) != TAG_CTR || term_ext(T) != L) {
      fail = "Skolem term's head is not the declared symbol";
      continue;
    }
    int args_ok = 1;
    for (u32 i = 0; i < term_ctr_n(T); i++)
      if (term_tag(term_ctr_at(T, i)) != TAG_FVR) args_ok = 0;
    if (!args_ok) { fail = "Skolem term arguments must be variables"; continue; }
    // Dependency: every universally quantified variable in scope (or
    // free in the parent) occurring free in the eliminated subformula
    // must be an argument of the Skolem term.
    int dep_ok = 1;
    for (int i = 0; i < cd->nscope + npfree && dep_ok; i++) {
      int vid = (i < cd->nscope) ? cd->scope[i] : pfree[i - cd->nscope];
      int uni = (i < cd->nscope) ? cd->univ[i] : 1;
      if (!uni || !pc_var_free_in(cd->node, (u32)vid)) continue;
      int hit = 0;
      for (u32 a = 0; a < term_ctr_n(T) && !hit; a++)
        hit = (term_ext(term_ctr_at(T, a)) == (u32)vid);
      if (!hit) dep_ok = 0;
    }
    if (!dep_ok) { fail = "Skolem term omits a universally quantified variable it depends on"; continue; }
    Term body = term_ctr_at(cd->node, 1);
    u32 vid = term_ext(term_ctr_at(cd->node, 0));
    int done = 0;
    Term expect = pc_replace_node(P, cd->node, pc_subst_var(body, vid, T), &done);
    if (!done) continue;
    if (pc_alpha_eq(expect, st->formula) ||
        pc_leaf_syn_eq(pc_close(expect), pc_close(st->formula))) {
      int fv = pc_sk_fresh(idx, L, 1, why);
      return fv;                          // VALID when fresh, else INVALID/UNKNOWN
    }
  }
  *why = fail;
  return pc_skc_trunc ? PC_UNKNOWN : PC_INVALID;
}

// Does `f` carry a symbol absent from all of the step's parents and from
// the problem file (a symbol the step could be introducing)?
static int pc_has_fresh_symbol(const PcStep *st) {
  static int *stamp = NULL;
  static int stamp_cap = 0;
  static int *buf = NULL;
  if (stamp_cap < pc_nsyms + 1) {
    free(stamp); free(buf);
    stamp_cap = pc_nsyms + 1;
    stamp = (int *)malloc((size_t)stamp_cap * sizeof(int));
    buf = (int *)malloc((size_t)stamp_cap * sizeof(int));
    if (stamp == NULL || buf == NULL) { stamp_cap = 0; return 1; }
  }
  for (int s = 0; s < pc_nsyms; s++) stamp[s] = -1;
  int n = 0;
  pc_collect_labels(st->formula, stamp, 1, buf, &n, pc_nsyms);
  for (int k = 0; k < n; k++) {
    u32 L = PC_LAB_BASE + (u32)buf[k];
    if (pc_label_in_prob(L)) continue;
    int in_par = 0;
    for (int q = 0; q < st->n_parents && !in_par; q++) {
      int p = st->par[q];
      if (p >= 0 && pc_step_has(p, L)) in_par = 1;
    }
    if (!in_par) return 1;
  }
  return 0;
}

// Canonicalize the association of the disjunction. Keep one variable
// renaming across all literals when comparing it to the cited clause.
static Term pc_cnf_clause_shape(Term formula) {
  Term lits[PC_VARIANT_LITS];
  int n = 0;
  if (!pc_variant_lits(formula, lits, &n) || n == 0) {
    return 0;
  }
  Term result = lits[0];
  for (int i = 1; i < n; i++) {
    result = fol_mk_or(result, lits[i]);
  }
  return result;
}

// The distinct variables of t (at most cap) appended to vs, within the
// clause matcher's budget.
static int pc_term_vars(Term t, u32 *vs, u32 *n, u32 cap, u32 depth, u32 *budget) {
  if (depth > 4096u || *budget == 0u) {
    return 0;
  }
  (*budget)--;
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0; i < *n; i++) {
      if (vs[i] == id) {
        return 1;
      }
    }
    if (*n >= cap) {
      return 0;
    }
    vs[(*n)++] = id;
    return 1;
  }
  if (term_tag(t) != TAG_CTR) {
    return 1;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!pc_term_vars(term_ctr_at(t, i), vs, n, cap, depth + 1u, budget)) {
      return 0;
    }
  }
  return 1;
}

// Do the literals a[i..n) and the unused ones of b agree as multisets under
// m's one renaming of variables?  Depth first, each attempt's new bindings
// undone on backtrack; *budget bounds the attempts.
static int pc_lits_variant(const Term *a, const Term *b, int n, int i, u8 *used,
                           const PcAlphaMatch *m, u32 *budget, const Term *reverse) {
  if (i == n) {
    return 1;
  }
  u32 vs[FOL_MAX_VAR], nvs = 0u;
  if (!pc_term_vars(a[i], vs, &nvs, FOL_MAX_VAR, 0u, budget)) {
    return 0;
  }
  u8 fresh[FOL_MAX_VAR];
  for (u32 k = 0; k < nvs; k++) {
    fresh[k] = (u8)(vs[k] < PC_MAX_RVARS && m->ab[vs[k]] == -1);
  }
  int directions = reverse && reverse[i] ? 2 : 1;
  for (int j = 0; j < n; j++) {
    if (used[j]) {
      continue;
    }
    for (int flip = 0; flip < directions; flip++) {
      if (*budget == 0u) {
        return 0;
      }
      (*budget)--;
      Term lit = flip ? reverse[i] : a[i];
      if (pc_alpha_rec(lit, b[j], m, NULL)) {
        used[j] = 1u;
        if (pc_lits_variant(a, b, n, i + 1, used, m, budget, reverse)) {
          return 1;
        }
        used[j] = 0u;
      }
      for (u32 k = 0; k < nvs; k++) {
        if (fresh[k] && m->ab[vs[k]] != -1) {
          m->ba[m->ab[vs[k]]] = -1;
          m->ab[vs[k]] = -1;
        }
      }
    }
  }
  return 0;
}

// A complementary variant of the entire unit needs no substitution
// on the other parent. Check its residue with one variable renaming.
// The caller has already checked every propositional guard.
static int pc_guard_resolve_unit(const PcGuardSplit *unit, const PcGuardSplit *clause,
                                 const PcGuardSplit *goal) {
  if (unit->nl != 1 || clause->nl < 2 || clause->nl != goal->nl + 1 ||
      unit->taut || clause->taut || goal->taut) {
    return 0;
  }
  int neg;
  Term atom = pc_lit_atom(unit->lit[0], &neg);
  if (clause->nl <= PC_SUP_LITS && term_ctr_n(atom) <= REWRITE_MAX_VAR / 2u) {
    return 0;
  }
  u32 budget = 1u << 16;
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  PcAlphaMatch match = {ab, ba, NULL, 0u};
  for (int j = 0; j < clause->nl && budget; j++) {
    int sign;
    Term pivot = pc_lit_atom(clause->lit[j], &sign);
    if (neg == sign || term_ext(atom) != term_ext(pivot) || !pc_alpha_eq(atom, pivot)) {
      continue;
    }
    Term rest[PC_GUARD_LITS];
    int n = 0;
    for (int i = 0; i < clause->nl; i++) {
      if (i != j) {
        rest[n++] = clause->lit[i];
      }
    }
    u8 used[PC_GUARD_LITS] = {0};
    for (u32 k = 0; k < PC_MAX_RVARS; k++) {
      ab[k] = -1;
      ba[k] = -1;
    }
    if (pc_lits_variant(rest, goal->lit, n, 0, used, &match, &budget, NULL)) {
      return 1;
    }
  }
  return 0;
}

// The two clauses are variants: the same literals in any order, up to a
// renaming of variables (the prover's clausifier and fol_distribute order
// a clause's literals differently).
static int pc_clause_variant_ex(Term x, Term y, int symmetric) {
  Term la[PC_VARIANT_LITS], lb[PC_VARIANT_LITS];
  int na = 0, nb = 0;
  if (!pc_variant_lits(x, la, &na) || !pc_variant_lits(y, lb, &nb) || na != nb) {
    return 0;
  }
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  for (u32 i = 0; i < PC_MAX_RVARS; i++) {
    ab[i] = -1;
    ba[i] = -1;
  }
  PcAlphaMatch match = {ab, ba, NULL, 0u};
  u32 budget = 1u << 16;
  u8 used[PC_VARIANT_LITS] = {0};
  if (!symmetric) {
    return pc_lits_variant(la, lb, na, 0, used, &match, &budget, NULL);
  }
  // Splitting may orient equations independently. Both directions
  // participate in the same bijection, including on backtracking.
  u64 mark = HEAP_NEXT;
  Term reverse[PC_VARIANT_LITS] = {0};
  for (int i = 0; i < na; i++) {
    int neg;
    Term sides[2];
    if (pc_plain_eq(pc_lit_atom(la[i], &neg), &sides[1], &sides[0])) {
      Term eq = term_new_ctr(PC_LAB_EQ, sides, 2u);
      reverse[i] = neg ? fol_mk_not(eq) : eq;
    }
  }
  int ok = pc_lits_variant(la, lb, na, 0, used, &match, &budget, reverse);
  HEAP_NEXT = mark;
  return ok;
}

static int pc_clause_variant(Term x, Term y) {
  return pc_clause_variant_ex(x, y, 0);
}

static int pc_cnf_has_clause(Term cnf, Term clause) {
  if (fol_is_and(cnf)) {
    return pc_cnf_has_clause(term_ctr_at(cnf, 0), clause) ||
           pc_cnf_has_clause(term_ctr_at(cnf, 1), clause);
  }
  Term shape = pc_cnf_clause_shape(cnf);
  return shape != 0 && (pc_alpha_eq(shape, clause) || pc_clause_variant(shape, clause));
}

typedef struct PcCnfTail {
  Term term;
  const struct PcCnfTail *next;
} PcCnfTail;

typedef struct {
  Term part[PC_SUP_LITS], want[PC_SUP_LITS];
  int n;
  PcAlphaMatch match;
  u32 budget;
} PcCnfGoal;

// Distribution takes one conjunct but both sides of every disjunction.
// Reject impossible literals before exploring the remaining disjuncts.
// A full path still needs one bijection across all of its literals.
static int pc_cnf_path(Term f, const PcCnfTail *tail, PcCnfGoal *g, int at, u32 depth) {
  if (depth > 512u || !g->budget || at >= g->n) {
    return 0;
  }
  g->budget--;
  if (fol_is_and(f)) {
    return pc_cnf_path(term_ctr_at(f, 0), tail, g, at, depth + 1u) ||
           pc_cnf_path(term_ctr_at(f, 1), tail, g, at, depth + 1u);
  }
  if (pc_is_or(f)) {
    PcCnfTail right = {term_ctr_at(f, 1), tail};
    return pc_cnf_path(term_ctr_at(f, 0), &right, g, at, depth + 1u);
  }
  if ((at + 1 == g->n) != (tail == NULL)) {
    return 0;
  }
  if (!pc_clause_lits(f, g->part, &at)) {
    return 0;
  }
  if (!tail) {
    u8 used[PC_SUP_LITS] = {0};
    return pc_lits_variant(g->part, g->want, g->n, 0, used, &g->match, &g->budget, NULL);
  }
  for (int j = 0; j < g->n && g->budget; j++) {
    g->budget--;
    if (term_ext(f) == term_ext(g->want[j]) && pc_alpha_eq(f, g->want[j])) {
      return pc_cnf_path(tail->term, tail->next, g, at, depth + 1u);
    }
  }
  return 0;
}

static int pc_cnf_large(Term matrix, Term clause) {
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  PcCnfGoal g = {.match = {ab, ba, NULL, 0u}, .budget = 1u << 16};
  if (!pc_clause_lits(clause, g.want, &g.n) || !g.n) {
    return 0;
  }
  for (u32 i = 0; i < PC_MAX_RVARS; i++) {
    ab[i] = -1;
    ba[i] = -1;
  }
  return pc_cnf_path(matrix, NULL, &g, 0, 0u);
}

// Each clause in the bounded distribution of a universal matrix is a
// consequence of the parent. Existentials and nested binders need a
// separate checked transformation before this test can apply.
static int pc_cnf_step_matches(Term parent, Term conclusion) {
  u64 mark = HEAP_NEXT;
  Term clause = pc_cnf_clause_shape(pc_strip_forall(conclusion));
  int matches = 0;
  if (clause != 0) {
    Term normal = fol_nnf_bounded(parent, 65536u);
    if (normal != 0) {
      Term matrix = pc_strip_forall(normal);
      if (!pc_has_quant(matrix)) {
        matches = pc_cnf_est(matrix) <= 4096.0
                ? pc_cnf_has_clause(fol_distribute(matrix), clause)
                : pc_cnf_large(matrix, clause);
      }
    }
  }
  HEAP_NEXT = mark;
  return matches;
}

// The FOF clausifier's definitional CNF names subformulas with fresh
// predicates numbered across the problem (`def<n>`): fol_pg_extract_clauses
// at the naming threshold, or fol_tseitin_extract_clauses.  A step's group
// is every cnf_transformation step of its parent that uses such a name.
// The CNF is replayed on the parent's matrix, and one shift n = k + o must
// map the replay's k-th name to the proof's so that every clause of the
// group is a clause of the replay, up to literal order and variable
// renaming.  The replay is a conservative extension of the parent, and so
// is any part of it under an injective renaming of its names, once each
// name is fresh (pc_sk_fresh).

// The number that ends L's name, its prefix in pre[cap]; -1 when the name
// does not end in digits.
static long pc_name_number(u32 L, char *pre, size_t cap) {
  const char *nm = pc_sym[L - PC_LAB_BASE];
  size_t len = strlen(nm), d = len;
  while (d > 0 && nm[d - 1] >= '0' && nm[d - 1] <= '9') {
    d--;
  }
  if (d == len || d == 0 || d >= cap || len - d > 9) {
    return -1;
  }
  memcpy(pre, nm, d);
  pre[d] = '\0';
  return atol(nm + d);
}

// The names step j introduces under prefix pre (or any, setting pre when
// it is empty): predicate symbols outside the problem and the parent
// whose name ends in a number.  Appends their labels to out (at most
// cap); the count found.
static int pc_defcnf_names(int j, char *pre, size_t pre_cap, u32 *out, int *n, int cap) {
  static int *stamp = NULL, *buf = NULL;
  static int scap = 0;
  if (scap < pc_nsyms + 1) {
    free(stamp);
    free(buf);
    scap = pc_nsyms + 1;
    stamp = (int *)malloc((size_t)scap * sizeof(int));
    buf = (int *)malloc((size_t)scap * sizeof(int));
    if (stamp == NULL || buf == NULL) {
      scap = 0;
      return 0;
    }
  }
  for (int q = 0; q < pc_nsyms; q++) {
    stamp[q] = -1;
  }
  const PcStep *st = &pc_steps[j];
  int nb = 0, found = 0;
  pc_collect_labels(st->formula, stamp, 1, buf, &nb, pc_nsyms);
  for (int k = 0; k < nb; k++) {
    u32 L = PC_LAB_BASE + (u32)buf[k];
    char p[32];
    if (pc_label_in_prob(L) || !(pc_label_modes(st->formula, L) & 1) ||
        pc_step_has(st->par[0], L) || pc_name_number(L, p, sizeof p) < 0) {
      continue;
    }
    if (pre[0] == '\0') {
      snprintf(pre, pre_cap, "%s", p);
    } else if (strcmp(pre, p) != 0) {
      continue;
    }
    found++;
    int dup = 0;
    for (int q = 0; q < *n && !dup; q++) {
      dup = (out[q] == L);
    }
    if (!dup && *n < cap) {
      out[(*n)++] = L;
    }
  }
  return found;
}

// Atom labels of the replay's names, k < nn, replaced by map[k].
static Term pc_defcnf_relabel(Term t, const u32 *map, u32 nn) {
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  u32 L = term_ext(t);
  u32 n = term_ctr_n(t);
  int name = L >= FOL_LAB_TSEITIN_BASE && L - FOL_LAB_TSEITIN_BASE < nn;
  if (!name && L != PC_LAB_OR && L != PC_LAB_NOT) {
    return t;
  }
  if (n == 0u) {
    return name ? term_new_ctr(map[L - FOL_LAB_TSEITIN_BASE], NULL, 0u) : t;
  }
  Term stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  for (u32 i = 0; i < n; i++) {
    kids[i] = name ? term_ctr_at(t, i) : pc_defcnf_relabel(term_ctr_at(t, i), map, nn);
  }
  Term r = term_new_ctr(name ? map[L - FOL_LAB_TSEITIN_BASE] : L, kids, n);
  term_kids_release(kids, stk);
  return r;
}

#define PC_DEFCNF_GROUP 4096
#define PC_DEFCNF_NAMES 4096
static int  g_dc_grp[PC_DEFCNF_GROUP];
static int  g_dc_ng = 0;
static int  g_dc_parent = -1;
static u32  g_dc_names[PC_DEFCNF_NAMES], g_dc_map[PC_DEFCNF_NAMES];

// Whether the replay of the parent's definitional CNF holds the group's
// clauses under a single shift of the names with prefix pre.
static int pc_defcnf_replay_matches(int p, const char *pre, const u32 *names, int nn,
                                    long nmin, const int *group, int ng) {
  Term matrix = pc_strip_forall(pc_steps[p].formula);
  if (pc_has_quant(matrix) || nn <= 0) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  u32 saved_ts = g_fol_tseitin_next;
  u8 saved_out = g_fol_ts_out;
  const char *env_nm = getenv("THVM_ATP_FOF_NM");
  u32 nms[3] = {8u, 2u, env_nm != NULL ? (u32)atoi(env_nm) : 8u};
  int verdict = 0;
  for (int m = 0; m < 4 && !verdict; m++) {
    if (m == 2 && (nms[2] == 8u || nms[2] == 2u || nms[2] == 0u)) {
      continue;
    }
    fol_reset_tseitin();
    u32 nc = 0u;
    FolClause **cl = m < 3 ? fol_pg_extract_clauses(matrix, nms[m], &nc)
                           : fol_tseitin_extract_clauses(matrix, &nc);
    u32 nrep = g_fol_tseitin_next;
    Term *rt = NULL;
    if (cl != NULL && !g_fol_ts_out && nrep > 0u && nrep <= PC_DEFCNF_NAMES) {
      rt = (Term *)calloc((size_t)nc + 1u, sizeof(Term));
    }
    for (u32 i = 0; rt != NULL && i < nc; i++) {
      for (u32 l = 0; l < cl[i]->n_lits; l++) {
        Term lit = cl[i]->lits[l].sign ? fol_mk_not(cl[i]->lits[l].atom) : cl[i]->lits[l].atom;
        rt[i] = (rt[i] == 0) ? lit : fol_mk_or(rt[i], lit);
      }
      // Simplifying before naming can change the number and order of
      // definitions. Remove false disjuncts only on the emitted clauses.
      rt[i] = pc_simp_tf(rt[i]);
    }
    for (u32 k0 = 0; rt != NULL && k0 < nrep && !verdict && nmin >= (long)k0; k0++) {
      long o = nmin - (long)k0;
      for (u32 k = 0; k < nrep; k++) {
        char nm[64];
        snprintf(nm, sizeof nm, "%s%ld", pre, o + (long)k);
        // Only the group's own fresh names: a replay name never stands
        // for a symbol of the problem or of another record.
        u32 L = pc_lookup(nm);
        int fresh = 0;
        for (int q = 0; q < nn && !fresh && L != PC_NOT_FOUND; q++) {
          fresh = (names[q] == L);
        }
        g_dc_map[k] = fresh ? L : FOL_LAB_TSEITIN_BASE + k;
      }
      u64 omark = HEAP_NEXT;
      int all = 1;
      for (int g = 0; g < ng && all; g++) {
        Term row = pc_strip_forall(pc_steps[group[g]].formula);
        Term shape = pc_cnf_clause_shape(pc_simp_tf(row));
        int hit = 0;
        for (u32 i = 0; shape != 0 && i < nc && !hit; i++) {
          hit = rt[i] != 0 && pc_clause_variant(pc_defcnf_relabel(rt[i], g_dc_map, nrep), shape);
        }
        all = hit;
      }
      HEAP_NEXT = omark;
      verdict = all;
    }
    free(rt);
    if (cl != NULL) {
      for (u32 i = 0; i < nc; i++) {
        fol_clause_free(cl[i]);
      }
      free(cl);
    }
  }
  g_fol_tseitin_next = saved_ts;
  g_fol_ts_out = saved_out;
  HEAP_NEXT = mark;
  return verdict;
}

// The native writer declares a new predicate on its first emitted
// clause. Wide lists must cover exactly those names, once each.
static int pc_defcnf_declarations(const PcStep *st, const u32 *names, int count) {
  if (count <= PC_MAX_NEWSYMS && st->n_new_syms <= PC_MAX_NEWSYMS) {
    return 1;
  }
  if (!st->native_source || st->role != PC_ROLE_PLAIN || st->ns_kind != PC_NS_DEFINITION ||
      count != st->n_new_syms || st->n_ns_ann != 1 || st->st_mask != (1u << PC_ST_ESA)) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    int j = 0;
    while (j < count && pc_lookup(st->new_syms[j]) != names[i]) {
      j++;
    }
    if (j == count) {
      return 0;
    }
  }
  return 1;
}

static int pc_defcnf_group_matches(int idx) {
  const PcStep *st = &pc_steps[idx];
  if (st->n_parents != 1 || st->par_compound || st->par[0] < 0 || pc_dangling) {
    return 0;
  }
  int p = st->par[0];
  char pre[32] = "";
  int nn = 0;
  if (pc_defcnf_names(idx, pre, sizeof pre, g_dc_names, &nn, PC_DEFCNF_NAMES) == 0) {
    return 0;
  }
  // One verdict per group, for the group's members only.
  static int c_verdict = 0;
  if (g_dc_parent != p) {
    g_dc_parent = p;
    c_verdict = 0;
    g_dc_ng = 0;
    nn = 0;
    int ok = 1;
    for (int j = 0; j < pc_nstep && ok; j++) {
      const PcStep *o = &pc_steps[j];
      int first = nn;
      if (o->n_parents != 1 || o->par[0] != p || o->par_compound ||
          strcmp(o->rule_name, "cnf_transformation") != 0 ||
          pc_defcnf_names(j, pre, sizeof pre, g_dc_names, &nn, PC_DEFCNF_NAMES) == 0) {
        continue;
      }
      ok = g_dc_ng < PC_DEFCNF_GROUP && nn < PC_DEFCNF_NAMES &&
           pc_defcnf_declarations(o, g_dc_names + first, nn - first);
      if (ok) {
        g_dc_grp[g_dc_ng++] = j;
      }
    }
    long nmin = -1;
    for (int q = 0; q < nn && ok; q++) {
      const char *why = NULL;
      char pq[32];
      long v = pc_name_number(g_dc_names[q], pq, sizeof pq);
      ok = pc_sk_fresh(g_dc_grp[0], g_dc_names[q], 0, &why) == PC_VALID;
      if (nmin < 0 || v < nmin) {
        nmin = v;
      }
    }
    c_verdict = ok && pc_defcnf_replay_matches(p, pre, g_dc_names, nn, nmin, g_dc_grp, g_dc_ng);
  }
  for (int g = 0; g < g_dc_ng; g++) {
    if (g_dc_grp[g] == idx) {
      return c_verdict;
    }
  }
  return 0;
}

// The clause `t` with every atom L(s,t) turned into s = t, or 0 past
// the depth bound.  Only connectives are entered: L is a predicate.
static Term pc_ep_unproxy(Term t, u32 L, u32 depth) {
  if (depth > 4096u || term_tag(t) != TAG_CTR) {
    return depth > 4096u ? 0 : t;
  }
  u32 lab = term_ext(t), n = term_ctr_n(t);
  if (lab == L && n == 2u) {
    Term kids[2] = { term_ctr_at(t, 0), term_ctr_at(t, 1) };
    return term_new_ctr(PC_LAB_EQ, kids, 2u);
  }
  if ((lab != PC_LAB_OR && lab != PC_LAB_NOT) || n > 2u) {
    return t;
  }
  Term kids[2];
  for (u32 i = 0; i < n; i++) {
    kids[i] = pc_ep_unproxy(term_ctr_at(t, i), L, depth + 1u);
    if (kids[i] == 0) {
      return 0;
    }
  }
  return term_new_ctr(lab, kids, n);
}

static u32 pc_ep_definition_label(Term def) {
  Term d = pc_strip_forall(def);
  if (term_tag(d) != TAG_CTR || term_ext(d) != PC_LAB_IFF || term_ctr_n(d) != 2u) {
    return PC_NOT_FOUND;
  }
  Term p = term_ctr_at(d, 0), e = term_ctr_at(d, 1);
  if (term_tag(p) == TAG_CTR && term_ext(p) == PC_LAB_EQ) {
    Term tmp = p;
    p = e;
    e = tmp;
  }
  if (term_tag(p) != TAG_CTR || term_ctr_n(p) != 2u || pc_ix_of(term_ext(p)) < 0 ||
      term_tag(e) != TAG_CTR || term_ext(e) != PC_LAB_EQ ||
      term_ctr_n(e) != 2u) {
    return PC_NOT_FOUND;
  }
  Term x = term_ctr_at(p, 0), y = term_ctr_at(p, 1);
  Term l = term_ctr_at(e, 0), r = term_ctr_at(e, 1);
  if (term_tag(x) != TAG_FVR || term_tag(y) != TAG_FVR || term_ext(x) == term_ext(y) ||
      term_tag(l) != TAG_FVR || term_tag(r) != TAG_FVR ||
      !((term_ext(l) == term_ext(x) && term_ext(r) == term_ext(y)) ||
        (term_ext(l) == term_ext(y) && term_ext(r) == term_ext(x)))) {
    return PC_NOT_FOUND;
  }
  return term_ext(p);
}

// Vampire's equality_proxy_replacement: the conclusion is the clause
// parent with its equality literals s = t written L(s,t) or L(t,s), where
// the other parent defines L(X,Y) <=> X = Y.  Then the parents entail it.
static int pc_ep_replacement_matches(Term clause, Term def, Term conclusion) {
  u32 lab = pc_ep_definition_label(def);
  if (lab == PC_NOT_FOUND || pc_has_label(clause, lab)) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  Term back = pc_ep_unproxy(pc_strip_forall(conclusion), lab, 0u);
  Term from = pc_strip_forall(clause);
  int matches = back != 0 && (pc_alpha_eq(back, from) || pc_clause_variant_ex(back, from, 1));
  HEAP_NEXT = mark;
  return matches;
}

// Congruence under RSTC (Shell/EqualityProxyMono.cpp:191-243): for a
// function f of arity k, ~L(X0,X1) | ... | L(f(X0,X2,..),f(X1,X3,..));
// for a predicate p, ~L(X0,X1) | ... | ~p(X0,X2,..) | p(X1,X3,..).
// Each follows from L(X,Y) <=> X = Y.
static int pc_ep_congruence_matches(u32 lab, Term matrix, const Term *lits, int n) {
  Term last = lits[n - 1];
  if (term_tag(last) != TAG_CTR) {
    return 0;
  }
  u32 sym = term_ext(last);
  u8 pred = sym != lab;
  if (!pred) {
    Term a = term_ctr_at(last, 0);
    if (term_ctr_n(last) != 2u || term_tag(a) != TAG_CTR) {
      return 0;
    }
    sym = term_ext(a);
  }
  int k = n - (pred ? 2 : 1);
  if (k < 1 || sym == PC_LAB_NOT || sym == PC_LAB_EQ || sym == PC_LAB_OR) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  Term x[2 * PC_SUP_LITS];
  Term expected = 0;
  for (int i = 0; i < k; i++) {
    x[i] = term_new_fvr(2u * (u32)i);
    x[k + i] = term_new_fvr(2u * (u32)i + 1u);
    Term args[2] = {x[i], x[k + i]};
    Term lit = fol_mk_not(term_new_ctr(lab, args, 2u));
    expected = i == 0 ? lit : fol_mk_or(expected, lit);
  }
  Term t1 = term_new_ctr(sym, x, (u32)k), t2 = term_new_ctr(sym, x + k, (u32)k);
  if (pred) {
    expected = fol_mk_or(fol_mk_or(expected, fol_mk_not(t1)), t2);
  } else {
    Term args[2] = {t1, t2};
    expected = fol_mk_or(expected, term_new_ctr(lab, args, 2u));
  }
  int ok = pc_clause_variant(expected, matrix);
  HEAP_NEXT = mark;
  return ok;
}

static int pc_ep_axiom_matches(Term def, Term conclusion) {
  u32 lab = pc_ep_definition_label(def);
  if (lab == PC_NOT_FOUND || pc_close(def) != def) {
    return 0;
  }
  Term matrix = pc_strip_forall(conclusion);
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (!pc_clause_lits(matrix, lits, &n) || n < 1) {
    return 0;
  }
  if (pc_ep_congruence_matches(lab, matrix, lits, n)) {
    return 1;
  }
  if (n > 3) {
    return 0;
  }
  static const u8 ends[3][3][2] = {
    { {0, 0} },
    { {0, 1}, {1, 0} },
    { {0, 1}, {1, 2}, {0, 2} },
  };
  u64 mark = HEAP_NEXT;
  Term expected = 0;
  for (int i = 0; i < n; i++) {
    Term args[2] = {term_new_fvr(ends[n - 1][i][0]), term_new_fvr(ends[n - 1][i][1])};
    Term lit = term_new_ctr(lab, args, 2u);
    if (i < n - 1) {
      lit = fol_mk_not(lit);
    }
    expected = i == 0 ? lit : fol_mk_or(expected, lit);
  }
  int ok = pc_clause_variant(expected, matrix);
  HEAP_NEXT = mark;
  return ok;
}

static int pc_check_ep_axiom(const PcStep *st, const char **why) {
  if (st->n_parents == 1 && !st->par_compound && st->st_mask == (1u << PC_ST_THM) &&
      pc_ep_axiom_matches(pc_steps[st->par[0]].formula, st->formula)) {
    *why = "reflexivity, symmetry, transitivity or congruence of the cited equality proxy";
    return PC_VALID;
  }
  *why = "unconfirmed equality proxy axiom or definition citation";
  return PC_UNKNOWN;
}

// Vampire's definition_folding: the conclusion is the source parent with
// subformulas replaced by atoms L(t..) that the other parents define,
// ![X..] : (L(X..) <=> G).  Unfolding every defined atom of the
// conclusion, G with t.. for X.. and its bound variables renamed apart,
// must give back the source up to bound variable names; then the parents
// entail the conclusion.  A body variable that is neither one of X.. nor
// bound inside G fails the unfolding.
typedef struct { u32 L, n; Term atom, body; } PcFoldDef;
typedef struct { Term t; u32 frame; } PcFoldVar;
static PcFoldDef *g_pc_fold = NULL;
static u32        g_pc_fold_cap = 0u;
static u32        g_pc_fold_n = 0u;
static PcFoldVar *g_pc_fold_var = NULL;
static u32        g_pc_fold_var_cap = 0u;
static u32        g_pc_fold_frame = 0u;
static u32        g_pc_fold_fresh = 0u;
static u32        g_pc_fold_budget = 0u;

static int pc_fold_head(Term f, u32 kind, u32 first, PcFoldDef *d) {
  Term m = pc_strip_forall(f);
  if (term_tag(m) != TAG_CTR || term_ext(m) != kind || term_ctr_n(m) != 2u) {
    return 0;
  }
  for (u32 k = 0u; k < 2u; k++) {
    u32  side = first ^ k;
    Term a = term_ctr_at(m, side), g = term_ctr_at(m, 1u - side);
    if (term_tag(a) != TAG_CTR || term_ext(a) < PC_LAB_BASE ||
        (term_ext(a) >= PC_LAB_NOT && term_ext(a) < PC_LAB_EXT)) {
      continue;
    }
    u32 n = term_ctr_n(a), ok = n <= 8u && !pc_has_label(g, term_ext(a));
    for (u32 i = 0; ok && i < n; i++) {
      Term x = term_ctr_at(a, i);
      ok = term_tag(x) == TAG_FVR;
      for (u32 j = 0; ok && j < i; j++) {
        ok = term_ext(term_ctr_at(a, j)) != term_ext(x);
      }
    }
    if (ok) {
      *d = (PcFoldDef){ term_ext(a), n, a, g };
      return 1;
    }
  }
  return 0;
}

static int pc_fold_def(Term f, PcFoldDef *d) {
  return pc_fold_head(f, PC_LAB_IFF, 0u, d);
}

static int pc_fold_cmp(const void *a, const void *b) {
  u32 x = ((const PcFoldDef *)a)->L, y = ((const PcFoldDef *)b)->L;
  return (x > y) - (x < y);
}

static const PcFoldDef *pc_fold_find(u32 L) {
  u32 lo = 0u, hi = g_pc_fold_n;
  while (lo < hi) {
    u32 mid = lo + (hi - lo) / 2u;
    if (g_pc_fold[mid].L < L) {
      lo = mid + 1u;
    } else {
      hi = mid;
    }
  }
  return (lo < g_pc_fold_n && g_pc_fold[lo].L == L) ? &g_pc_fold[lo] : NULL;
}

static int pc_fold_var_fit(u32 id) {
  if (id >= (1u << 20)) {
    return 0;
  }
  if (id >= g_pc_fold_var_cap) {
    u32 cap = g_pc_fold_var_cap == 0u ? 256u : g_pc_fold_var_cap;
    while (cap <= id) {
      cap *= 2u;
    }
    PcFoldVar *nv = (PcFoldVar *)realloc(g_pc_fold_var, (size_t)cap * sizeof *nv);
    if (nv == NULL) {
      return 0;
    }
    memset(nv + g_pc_fold_var_cap, 0, (size_t)(cap - g_pc_fold_var_cap) * sizeof *nv);
    g_pc_fold_var = nv;
    g_pc_fold_var_cap = cap;
  }
  return 1;
}

// t with its defined atoms unfolded.  Frame 0 is the conclusion, whose
// variables stay; frame f > 0 is one definition body, whose variables
// read their frame-f bindings.  Zero on failure.
static Term pc_fold_unfold(Term t, u32 frame, u32 depth) {
  if (depth > 4096u || g_pc_fold_budget == 0u) {
    return 0;
  }
  g_pc_fold_budget--;
  if (term_tag(t) == TAG_FVR) {
    if (frame == 0u) {
      return t;
    }
    u32 id = term_ext(t);
    return (id < g_pc_fold_var_cap && g_pc_fold_var[id].frame == frame) ? g_pc_fold_var[id].t : 0;
  }
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  u32 lab = term_ext(t), n = term_ctr_n(t);
  if ((lab == PC_LAB_ALL || lab == PC_LAB_EX) && n == 2u) {
    Term v = term_ctr_at(t, 0);
    if (term_tag(v) != TAG_FVR) {
      return 0;
    }
    if (frame == 0u) {
      Term b = pc_fold_unfold(term_ctr_at(t, 1), 0u, depth + 1u);
      Term k[2] = { v, b };
      return b == 0 ? 0 : term_new_ctr(lab, k, 2u);
    }
    u32 id = term_ext(v);
    if (!pc_fold_var_fit(id)) {
      return 0;
    }
    PcFoldVar save = g_pc_fold_var[id];
    Term fresh = term_new_fvr(g_pc_fold_fresh++);
    g_pc_fold_var[id] = (PcFoldVar){ fresh, frame };
    Term b = pc_fold_unfold(term_ctr_at(t, 1), frame, depth + 1u);
    g_pc_fold_var[id] = save;
    Term k[2] = { fresh, b };
    return b == 0 ? 0 : term_new_ctr(lab, k, 2u);
  }
  if (n == 0u) {
    const PcFoldDef *d = pc_fold_find(lab);
    return (d != NULL && d->n == 0u) ? pc_fold_unfold(d->body, ++g_pc_fold_frame, depth + 1u) : t;
  }
  Term stack_kids[8];
  Term *kids = n <= 8u ? stack_kids : (Term *)malloc((size_t)n * sizeof(Term));
  if (kids == NULL) {
    return 0;
  }
  Term out = t;
  for (u32 i = 0; i < n && out != 0; i++) {
    kids[i] = pc_fold_unfold(term_ctr_at(t, i), frame, depth + 1u);
    if (kids[i] == 0) {
      out = 0;
    }
  }
  const PcFoldDef *d = out == 0 ? NULL : pc_fold_find(lab);
  if (out != 0 && d != NULL && d->n == n) {
    // n <= 8 (pc_fold_def)
    u32 inner = ++g_pc_fold_frame;
    PcFoldVar save[8];
    u32 ok = 1u, set = 0u;
    for (; ok && set < n; set++) {
      u32 id = term_ext(term_ctr_at(d->atom, set));
      ok = pc_fold_var_fit(id);
      if (ok) {
        save[set] = g_pc_fold_var[id];
        g_pc_fold_var[id] = (PcFoldVar){ kids[set], inner };
      }
    }
    out = ok ? pc_fold_unfold(d->body, inner, depth + 1u) : 0;
    for (u32 i = ok ? set : set - 1u; i-- > 0u;) {
      g_pc_fold_var[term_ext(term_ctr_at(d->atom, i))] = save[i];
    }
  } else if (out != 0) {
    out = term_new_ctr(lab, kids, n);
  }
  if (kids != stack_kids) {
    free(kids);
  }
  return out;
}

static int pc_fold_index(const Term *defs, u32 ndefs, u32 kind, u32 first) {
  g_pc_fold_n = 0u;
  if (ndefs == 0u) {
    return 1;
  }
  if (ndefs > g_pc_fold_cap) {
    PcFoldDef *nd = (PcFoldDef *)realloc(g_pc_fold, (size_t)ndefs * sizeof *nd);
    if (nd == NULL) {
      return 0;
    }
    g_pc_fold = nd;
    g_pc_fold_cap = ndefs;
  }
  for (u32 i = 0; i < ndefs; i++) {
    if (!pc_fold_head(defs[i], kind, first, &g_pc_fold[g_pc_fold_n++])) {
      return 0;
    }
  }
  qsort(g_pc_fold, g_pc_fold_n, sizeof *g_pc_fold, pc_fold_cmp);
  for (u32 i = 1; i < g_pc_fold_n; i++) {
    if (g_pc_fold[i].L == g_pc_fold[i - 1u].L) {
      return 0;
    }
  }
  return 1;
}

static int pc_fold_matches(Term source, const Term *defs, u32 ndefs, Term conclusion) {
  if (ndefs == 0u || !pc_fold_index(defs, ndefs, PC_LAB_IFF, 0u)) {
    return 0;
  }
  u32 m = pc_max_var(conclusion), ms = pc_max_var(source);
  g_pc_fold_fresh = (m > ms ? m : ms) + 1u;
  g_pc_fold_budget = 1u << 22;
  u64 mark = HEAP_NEXT;
  Term back = pc_fold_unfold(conclusion, 0u, 0u);
  int matches = back != 0 && pc_alpha_eq(back, source);
  HEAP_NEXT = mark;
  return matches;
}

// The clause par[0] with subterms written as the names that the other
// parents, equations, give them.
static int pc_fold_functions(const Term *par, u32 n, Term conclusion) {
  Term source = pc_strip_forall(par[0]), named = pc_strip_forall(conclusion);
  if (n < 2u || pc_has_quant(source) || pc_has_quant(named) ||
      !pc_fold_index(par + 1u, n - 1u, PC_LAB_EQ, 1u)) {
    return 0;
  }
  g_pc_fold_budget = 1u << 20;
  u64 mark = HEAP_NEXT;
  Term back = pc_fold_unfold(named, 0u, 0u);
  int ok = back != 0 && pc_clause_variant_ex(back, source, 1);
  HEAP_NEXT = mark;
  return ok;
}

// A compact record cites the source disequation, definitions eliminated
// from it, the split predicate, then definitions naming subterms of its
// argument. Expand the two groups independently, in opposite directions.
static int pc_split_inequality(const Term *par, u32 n, Term conclusion) {
  PcFoldDef def;
  Term a, b, x, y;
  int neg;
  if (n < 2u || !pc_plain_eq(pc_lit_atom(par[0], &neg), &a, &b) || !neg ||
      term_tag(conclusion) != TAG_CTR || term_ctr_n(conclusion) != 1u) {
    return 0;
  }
  u32 pred = 1u;
  while (pred < n && !pc_fold_def(par[pred], &def)) {
    pred++;
  }
  if (pred == n || def.n != 1u || term_ext(conclusion) != def.L ||
      !pc_plain_eq(pc_lit_atom(def.body, &neg), &x, &y) || !neg) {
    return 0;
  }
  Term v = term_ctr_at(def.atom, 0u);
  if (x != v && y != v) {
    return 0;
  }
  Term fixed = x == v ? y : x;
  Term arg   = term_ctr_at(conclusion, 0u);
  if (pc_max_var(fixed) || pc_has_quant(arg) || pc_has_quant(a) || pc_has_quant(b)) {
    return 0;
  }
  for (u32 i = 1u; i < n; i++) {
    if (i != pred && pc_has_quant(pc_strip_forall(par[i]))) {
      return 0;
    }
  }
  if (!pc_fold_index(par + 1u, pred - 1u, PC_LAB_EQ, 0u)) {
    return 0;
  }
  g_pc_fold_budget = 1u << 20;
  u64 mark = HEAP_NEXT;
  Term l = pc_fold_unfold(a, 0u, 0u);
  Term r = pc_fold_unfold(b, 0u, 0u);
  int ok = 0;
  if (l && r && pc_fold_index(par + pred + 1u, n - pred - 1u, PC_LAB_EQ, 1u)) {
    Term target = pc_fold_unfold(arg, 0u, 0u);
    Term source = term_eq_struct(l, fixed) ? r : term_eq_struct(r, fixed) ? l : 0;
    if (source && target && pc_max_var(source) <= REWRITE_MAX_VAR) {
      RewriteSubst sub = {{0}};
      ok = thvm_match(source, target, &sub);
    }
  }
  HEAP_NEXT = mark;
  return ok;
}

static int pc_avatar_definition(Term formula, PcFoldDef *def) {
  u8 bound[PC_MAX_RVARS] = {0};
  return pc_fold_def(formula, def) && def->n == 0u &&
         pc_fv_within(def->body, NULL, 0u, bound);
}

static int pc_avatar_component_matches(Term definition, Term conclusion) {
  PcFoldDef def;
  if (!pc_avatar_definition(definition, &def)) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  Term component = fol_mk_or(pc_strip_forall(def.body), fol_mk_not(def.atom));
  int matches = pc_clause_variant_ex(component, pc_strip_forall(conclusion), 1);
  HEAP_NEXT = mark;
  return matches;
}

// Ground AVATAR components can name each equation in either direction.
// Match the same signed multiset, consuming every occurrence once.
static int pc_avatar_ground_split(Term expected, Term source) {
  Term left[PC_VARIANT_LITS], right[PC_VARIANT_LITS];
  int n = 0, m = 0;
  if (!pc_variant_lits(expected, left, &n) || !pc_variant_lits(source, right, &m) || n != m) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    int neg;
    Term atom = pc_lit_atom(left[i], &neg);
    int j = 0;
    for (; j < m; j++) {
      int sign;
      Term other = pc_lit_atom(right[j], &sign);
      Term a, b, x, y;
      if (neg == sign &&
          (term_eq_struct(atom, other) ||
           (pc_plain_eq(atom, &a, &b) && pc_plain_eq(other, &x, &y) &&
            term_eq_struct(a, y) && term_eq_struct(b, x)))) {
        break;
      }
    }
    if (j == m) {
      return 0;
    }
    right[j] = right[--m];
  }
  return 1;
}

// Two independent one-literal components can have the same universal
// closure. AVATAR then emits the same split name just once.
static int pc_avatar_repeated_split(Term expected, Term source) {
  Term old[PC_SUP_LITS], out[PC_SUP_LITS];
  int n = 0, m = 0;
  if (!pc_clause_lits(source, old, &n) || !pc_clause_lits(expected, out, &m) || n <= m) {
    return 0;
  }
  u8 owner[PC_MAX_RVARS] = {0};
  u8 independent[PC_SUP_LITS] = {0};
  u32 budget = 1u << 16;
  for (int i = 0; i < n; i++) {
    u32 vars[FOL_MAX_VAR], count = 0u;
    if (!pc_term_vars(old[i], vars, &count, FOL_MAX_VAR, 0u, &budget)) {
      return 0;
    }
    independent[i] = count != 0u;
    for (u32 j = 0u; j < count; j++) {
      u32 v = vars[j];
      if (v >= PC_MAX_RVARS) {
        return 0;
      }
      if (owner[v]) {
        independent[owner[v] - 1] = independent[i] = 0u;
      } else {
        owner[v] = (u8)(i + 1);
      }
    }
  }
  Term reduced = 0;
  int kept = 0;
  for (int i = 0; i < n; i++) {
    int repeated = 0;
    for (int j = 0; independent[i] && j < i; j++) {
      if (independent[j] && pc_alpha_eq(old[i], old[j])) {
        repeated = 1;
        break;
      }
    }
    if (!repeated) {
      reduced = kept ? fol_mk_or(reduced, old[i]) : old[i];
      kept++;
    }
  }
  return kept == m && pc_clause_variant_ex(expected, reduced, 1);
}

// Disjoint components can move their universal binders into the disjunction.
// Check the source clause against the separately renamed component matrices
// and the unchanged ground guards.
static int pc_avatar_split_matches(const Term *parents, int np, Term conclusion) {
  Term lits[PC_VARIANT_LITS];
  int n = 0;
  if (np < 2 || np > PC_VARIANT_LITS + 1 ||
      !pc_variant_lits(pc_strip_forall(conclusion), lits, &n)) {
    return 0;
  }
  PcFoldDef defs[PC_VARIANT_LITS];
  int nd = 0;
  Term source = 0;
  for (int i = 0; i < np; i++) {
    PcFoldDef def;
    if (pc_avatar_definition(parents[i], &def)) {
      if (nd == PC_VARIANT_LITS) {
        return 0;
      }
      defs[nd++] = def;
    } else {
      if (source != 0) {
        return 0;
      }
      source = parents[i];
    }
  }
  if (source == 0 || nd == 0) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  u32 next_var = 0u;
  u8 used[PC_VARIANT_LITS] = {0};
  int named = 0, matches = 0;
  Term original = 0;
  for (int i = 0; i < n; i++) {
    int neg;
    Term atom = pc_lit_atom(lits[i], &neg);
    if (term_ctr_n(atom) != 0u) {
      goto done;
    }
    Term part = lits[i];
    if (!neg) {
      int d = 0;
      while (d < nd && defs[d].L != term_ext(atom)) {
        d++;
      }
      if (d == nd || used[d]) {
        goto done;
      }
      Term matrix = pc_strip_forall(defs[d].body);
      u32 max_var = pc_max_var(matrix);
      if (max_var >= PC_MAX_RVARS - next_var) {
        goto done;
      }
      part = thvm_rename_vars(matrix, next_var);
      next_var += max_var + 1u;
      used[d] = 1u;
      named++;
    }
    original = original == 0 ? part : fol_mk_or(original, part);
  }
  if (named == nd) {
    Term matrix = pc_strip_forall(source);
    matches = pc_max_var(original) || pc_max_var(matrix)
      ? pc_clause_variant_ex(original, matrix, 1) || pc_avatar_repeated_split(original, matrix)
      : pc_avatar_ground_split(original, matrix);
  }
done:
  HEAP_NEXT = mark;
  return matches;
}

#include "atp_cli/pc_wide_resolution.c"
#include "atp_cli/pc_unary_clause.c"

// Semantic check by the step's status claim(s):
//   thm (alone or among others) : parents |= conclusion; a countermodel
//                                 refutes the claim.
//   esa                         : proved entailment confirms; when the
//                                 conclusion carries NO symbol new to its
//                                 parents and the problem, there is no
//                                 fresh symbol whose interpretation could
//                                 extend a model, so satisfiability
//                                 preservation IS entailment: a
//                                 countermodel refutes (PRV097's trivial
//                                 p(a) |- q(a)).
//   cth                         : parents |= ~conclusion is the claim; the
//                                 step confirms only as the negation of a
//                                 conjecture (anything else would smuggle
//                                 a hypothesis into the refutation).
//   no status                   : proved entailment confirms, nothing refutes.
static int pc_check_entail(const PcStep *st, const char **why) {
  Term par[PC_MAX_PARENTS]; int np;
  if (!pc_parent_formulas(st, par, &np)) { *why = "parent missing"; return PC_UNKNOWN; }
  // A premise-free step can only claim a theorem of NOTHING -- a valid
  // formula (PRV076's `tautology` record): checked as |= conclusion.
  if (np < 1 && (st->par_compound || !(st->st_mask & (1u << PC_ST_THM)))) {
    *why = "parent missing";
    return PC_UNKNOWN;
  }
  if ((st->st_mask & (1u << PC_ST_CTH)) && !(st->st_mask & (1u << PC_ST_THM))) {
    Term nc = pc_is_false(st->formula) ? term_new_ctr(PC_LAB_TRUE, NULL, 0)
                                       : fol_mk_not(st->formula);
    int v = pc_entails(par, np, nc);
    if (v == PC_INVALID) {
      *why = "cth claim refuted: the premises do not entail the conclusion's negation";
      return pc_demote_partial(st, v, why);
    }
    int conj_par = (np == 1 && st->par[0] >= 0 && pc_steps[st->par[0]].role == PC_ROLE_CONJ);
    if (!conj_par) {
      // A cth step brings a HYPOTHESIS (its premise's negation) into
      // the refutation -- legitimate only for the conjecture.  Negating
      // an axiom or a derived formula "refutes" something the proof was
      // never asked to refute: the specified negated_conjecture rule's
      // parent requirement, holding for every cth claim.
      for (int k = 0; k < st->n_parents; k++) {
        int p = st->par[k];
        if (p >= 0 && pc_steps[p].role != PC_ROLE_CONJ) {
          *why = "cth step negates a premise that is not the conjecture";
          return PC_INVALID;
        }
      }
      *why = "cth step whose premise is not the conjecture";
      return PC_UNKNOWN;
    }
    // Fresh handles: a rooted session inside pc_entails may have
    // relocated the heap (pc_steps is refreshed; this frame's are not).
    int e = pc_negation_equiv(pc_steps[st->par[0]].formula, st->formula);
    if (e == PC_VALID) {
      *why = "negation of the conjecture confirmed";
      return PC_VALID;
    }
    *why = e == PC_INVALID ? "cth step differs from the negation of the conjecture"
                           : "negation of the conjecture could not be confirmed";
    return PC_UNKNOWN;
  }
  if (np == 2 && pc_strict() && !pc_tff_seen && st->native_source &&
      st->st_mask == (1u << PC_ST_THM) && st->role == PC_ROLE_PLAIN &&
      !strcmp(st->rule_name, "resolution") && !st->par_compound && !st->open_fof &&
      st->n_parents == 2 && st->par[0] >= 0 && st->par[1] >= 0 && !st->n_ns_ann &&
      !pc_steps[st->par[0]].open_fof && !pc_steps[st->par[1]].open_fof &&
      pc_steps[st->par[0]].role != PC_ROLE_CONJ && pc_steps[st->par[1]].role != PC_ROLE_CONJ &&
      !pc_has_quant(par[0]) && !pc_has_quant(par[1]) && !pc_has_quant(st->formula) &&
      pc_wide_resolve(par[0], par[1], st->formula)) {
    *why = "matched clausal resolvent";
    return PC_VALID;
  }
  if (np == 1 && pc_is_or(par[0]) && term_ctr_n(par[0]) == 2u &&
      !pc_tff_seen && !pc_has_quant(par[0]) && pc_max_var(par[0]) == 0u) {
    Term left = term_ctr_at(par[0], 0u), right = term_ctr_at(par[0], 1u);
    Term a, b;
    if (pc_plain_eq(left, &a, &b) && pc_plain_eq(right, &a, &b) &&
        (term_eq_struct(left, st->formula) || term_eq_struct(right, st->formula))) {
      Term other = term_eq_struct(left, st->formula) ? right : left;
      u64 mark = HEAP_NEXT;
      int ok = pc_ground_conflict((Term[]){other, fol_mk_not(st->formula)}, 2);
      HEAP_NEXT = mark;
      if (ok) {
        *why = "both disjuncts imply the ground equation";
        return PC_VALID;
      }
    }
  }
  if (np == 1 && pc_unary_clause(st, par[0])) {
    *why = "matched unary clause instance";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound &&
      strcmp(st->rule_name, "nnf_transformation") == 0 &&
      pc_nnf_step_matches(par[0], st->formula)) {
    *why = "scope-preserving normal form";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound &&
      strcmp(st->rule_name, "cnf_transformation") == 0 &&
      pc_cnf_step_matches(par[0], st->formula)) {
    *why = "clause of the distributed universal matrix";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound &&
      strcmp(st->rule_name, "cnf_transformation") == 0 &&
      pc_defcnf_group_matches((int)(st - pc_steps))) {
    *why = "a clause of the parent's definitional CNF";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound && st->new_sym[0] == '\0' &&
      st->n_new_syms == 0 && strcmp(st->rule_name, "skolemisation") == 0 &&
      pc_prenex_step_matches(par[0], st->formula)) {
    *why = "universal quantifiers moved to the front";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound &&
      (strcmp(st->rule_name, "unused_predicate_definition_removal") == 0 ||
       strcmp(st->rule_name, "definition_half") == 0) &&
      pc_definition_half(par[0], st->formula)) {
    *why = "one half of the definition";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound &&
      strcmp(st->rule_name, "pure_predicate_removal") == 0 &&
      pc_predicate_removal(par[0], st->formula)) {
    *why = "the parent without the predicates it uses with one polarity";
    return PC_VALID;
  }
  if (st->n_parents == 1 && !st->par_compound &&
      strcmp(st->rule_name, "ennf_transformation") == 0 &&
      pc_ennf_step_matches(par[0], st->formula)) {
    *why = "the extended negation normal form of the parent";
    return PC_VALID;
  }
  if (st->n_parents == 2 && !st->par_compound &&
      strcmp(st->rule_name, "equality_proxy_replacement") == 0 &&
      (pc_ep_replacement_matches(par[0], par[1], st->formula) ||
       pc_ep_replacement_matches(par[1], par[0], st->formula))) {
    *why = "equality literals written with their defined proxy";
    return PC_VALID;
  }
  if (!st->par_compound && np == 1 &&
      strcmp(st->rule_name, "avatar_component_clause") == 0 &&
      pc_avatar_component_matches(par[0], st->formula)) {
    *why = "guarded component of its definition";
    return PC_VALID;
  }
  if (!st->par_compound &&
      strcmp(st->rule_name, "avatar_split_clause") == 0 &&
      pc_avatar_split_matches(par, np, st->formula)) {
    *why = "defined names of disjoint components under their guards";
    return PC_VALID;
  }
  if (np >= 2 && !st->par_compound &&
      (strcmp(st->rule_name, "inequality_splitting") == 0 ||
       strcmp(st->rule_name, "definition_folding") == 0) &&
      pc_split_inequality(par, (u32)np, st->formula)) {
    *why = "split inequality after expanding its cited function definitions";
    return PC_VALID;
  }
  if (np >= 2 && !st->par_compound && strcmp(st->rule_name, "definition_folding") == 0) {
    if (pc_fold_functions(par, (u32)np, st->formula)) {
      *why = "subterms written as the names of their defining equations";
      return PC_VALID;
    }
    // The source is the one parent that is not definition-shaped, or
    // the first when every parent is.
    u32 src = 0u;
    for (u32 i = 0; i < (u32)np; i++) {
      PcFoldDef d;
      if (!pc_fold_def(par[i], &d)) {
        src = i;
        break;
      }
    }
    Term defs[PC_MAX_PARENTS];
    u32 nd = 0u;
    for (u32 i = 0; i < (u32)np; i++) {
      if (i != src) {
        defs[nd++] = par[i];
      }
    }
    if (pc_fold_matches(par[src], defs, nd, st->formula)) {
      *why = "defined subformulas folded into their names";
      return PC_VALID;
    }
  }
  Term concl = pc_is_false(st->formula) ? 0 : st->formula;
  int v = pc_entails(par, np, concl);
  if (v == PC_VALID) {
    *why = "entailment confirmed";
  } else if (v == PC_UNKNOWN) {
    *why = "entailment could not be established";
  } else {
    *why = "conclusion is not entailed by the parents";
    int claims_thm = (st->st_mask & (1u << PC_ST_THM)) != 0;
    int esa_closed = (st->st_mask & (1u << PC_ST_ESA)) && !pc_has_fresh_symbol(st);
    if (!claims_thm && !esa_closed) {
      // A countermodel of parents |= conclusion for an esa step that may
      // introduce a symbol, or an unannotated step, demonstrates nothing
      // -- judging esa steps by entailment is exactly how the 2026 entry
      // turned valid prover output into false VerifiedBads.
      *why = "step does not claim entailment; left unconfirmed";
      v = PC_UNKNOWN;
    } else if (!claims_thm) {
      *why = "esa step introduces no new symbol yet is not entailed by its parents";
    }
  }
  return pc_demote_partial(st, v, why);
}

// Every occurrence of L in `t` is a 0-ary term (a constant)?
static int pc_label_const_only(Term t, u32 L) {
  if (term_tag(t) != TAG_CTR) return 1;
  if (term_ext(t) == L && term_ctr_n(t) != 0) return 0;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) if (!pc_label_const_only(term_ctr_at(t, i), L)) return 0;
  return 1;
}

// A foreign record may skolemize WITHOUT declaring the symbol: Vampire's
// cnf_transformation turns ?[X0]:(a(X0) & b(X0)) straight into the
// clauses a(sK3) and b(sK3).  Undeclared fresh CONSTANTS -- absent from
// the problem and from every parent, never applied, never a predicate,
// declared by no record -- are confirmed JOINTLY over the sibling group
// G carrying them (same parents, rule and status): every introduction
// source of each constant lies in G, and the parents entail
//   ?[V1..Vk] : /\_{g in G} closure(g)[sKi := Vi].
// Then any model of the parents extends by interpreting the sKi as the
// witnesses, so each member of G is a conservative addition.  Only
// VALID or UNKNOWN: the group may fold in transformations this check
// does not model, so a failed entailment demonstrates nothing.
#define PC_JSK_MAX 16
static int pc_check_joint_skolem(int idx, const char **why) {
  const PcStep *st = &pc_steps[idx];
  if (st->n_new_syms > 0 || st->par_compound || st->n_parents == 0) return PC_UNKNOWN;
  if (st->st_mask != 0 && st->st_mask != (1u << PC_ST_ESA)) return PC_UNKNOWN;
  for (int k = 0; k < st->n_parents; k++) if (st->par[k] < 0) return PC_UNKNOWN;
  if (pc_dangling) return PC_UNKNOWN;
  static int *stamp = NULL, *buf = NULL;
  static int cap = 0;
  if (cap < pc_nsyms + 1) {
    free(stamp); free(buf);
    cap = pc_nsyms + 1;
    stamp = (int *)malloc((size_t)cap * sizeof(int));
    buf = (int *)malloc((size_t)cap * sizeof(int));
    if (stamp == NULL || buf == NULL) { cap = 0; return PC_UNKNOWN; }
  }
  for (int s = 0; s < pc_nsyms; s++) stamp[s] = -1;
  int nb = 0;
  pc_collect_labels(st->formula, stamp, 1, buf, &nb, pc_nsyms);
  u32 F[PC_JSK_MAX];
  int nf = 0;
  for (int q = 0; q < nb; q++) {
    u32 L = PC_LAB_BASE + (u32)buf[q];
    if (pc_label_in_prob(L)) continue;
    int in_par = 0;
    for (int k = 0; k < st->n_parents && !in_par; k++) in_par = pc_step_has(st->par[k], L);
    if (in_par) continue;
    if (nf >= PC_JSK_MAX || pc_curry_reserved(pc_sym[L - PC_LAB_BASE])) return PC_UNKNOWN;
    F[nf++] = L;
  }
  if (nf == 0) return PC_UNKNOWN;
  // Every fresh symbol: a constant everywhere, declared nowhere, and all
  // of its introduction sources siblings of this record.
  static int *grp = NULL;
  static int gcap = 0;
  if (gcap < pc_nstep + 1) {
    free(grp);
    gcap = pc_nstep + 1;
    grp = (int *)malloc((size_t)gcap * sizeof(int));
    if (grp == NULL) { gcap = 0; return PC_UNKNOWN; }
  }
  int ng = 0;
  for (int j = 0; j < pc_nstep; j++) {
    const PcStep *o = &pc_steps[j];
    int carries = 0;
    for (int s = 0; s < nf; s++) {
      if (!pc_step_has(j, F[s])) continue;
      carries = 1;
      if (!pc_label_const_only(o->formula, F[s])) return PC_UNKNOWN;
      if (pc_label_modes(o->formula, F[s]) & 1) return PC_UNKNOWN;
    }
    for (int s = 0; s < o->n_new_syms; s++)
      for (int q = 0; q < nf; q++)
        if (pc_lookup(o->new_syms[s]) == F[q]) return PC_UNKNOWN;
    if (!carries) continue;
    // A SOURCE of some fresh symbol: carries it while no parent does.
    int source = 0;
    for (int s = 0; s < nf && !source; s++) {
      if (!pc_step_has(j, F[s])) continue;
      int from_parent = 0;
      for (int k = 0; k < o->n_parents && !from_parent; k++) {
        int p = o->par[k];
        if (p >= 0 && pc_step_has(p, F[s])) from_parent = 1;
      }
      if (!from_parent) source = 1;
    }
    if (!source) continue;                     // downstream of the group
    if (j != idx && !pc_siblings(st, o)) {
      if (o->st_mask == (1u << PC_ST_THM) && o->rule != R_INPUT) continue;
      return PC_UNKNOWN;                       // introduced elsewhere too
    }
    grp[ng++] = j;
  }
  if (ng == 0) return PC_UNKNOWN;
  Term par[PC_MAX_PARENTS]; int np;
  if (!pc_parent_formulas(st, par, &np) || np < 1) return PC_UNKNOWN;
  u32 vmax = 0;
  for (int g = 0; g < ng; g++) {
    u32 m = pc_max_var(pc_steps[grp[g]].formula);
    if (m > vmax) vmax = m;
  }
  if (vmax + (u32)nf >= PC_MAX_RVARS) return PC_UNKNOWN;
  Term conj = 0;
  for (int g = 0; g < ng; g++) {
    Term c = pc_close(pc_steps[grp[g]].formula);
    for (int s = 0; s < nf; s++) c = pc_sk_abstract(c, F[s], vmax + (u32)s);
    conj = (conj == 0) ? c : fol_mk_and(conj, c);
  }
  for (int s = nf - 1; s >= 0; s--) conj = fol_mk_ex(term_new_fvr(vmax + (u32)s), conj);
  int v = pc_entails(par, np, conj);
  if (v == PC_VALID) return PC_VALID;
  *why = "undeclared Skolem constants could not be confirmed jointly";
  return PC_UNKNOWN;
}

#include "atp_cli/pc_completion.c"

static int pc_native_rules(void);

// Keep large untyped conflicts out of the first-order routes, whose
// parent arrays have PC_MAX_PARENTS slots. Only the exact final Boolean
// inference can use the larger, dynamically stored citation list.
static int pc_large_avatar_close(int i) {
  const PcStep *st = &pc_steps[i];
#ifndef THVM_ATP_CLI_NO_MAIN
  if (pc_thf_original_seen) {
    return 0;
  }
#endif
  return pc_strict() && !pc_tff_seen && !pc_prob_full_tff && i == pc_nstep - 1 &&
         st->native_source && st->exact_thf_inference && !st->par_compound &&
         st->n_parents <= PC_ERASED_CLOSE_LIMIT && st->role == PC_ROLE_PLAIN &&
         !st->n_ns_ann && st->st_mask == (1u << PC_ST_THM) && pc_is_false(st->formula) &&
         !strcmp(st->rule_name, "avatar_sat_refutation");
}

static int pc_large_avatar_check(int i, const char **why) {
  const PcStep *st = &pc_steps[i];
  *why = "unchecked large Boolean conflict";
  if (!pc_large_avatar_close(i)) {
    return PC_UNKNOWN;
  }
  PcProp *p = malloc(sizeof *p);
  if (!p) {
    return PC_UNKNOWN;
  }
  p->nl = p->nc = p->nv = p->vtrue = 0;
  p->abstracted = 0u;
  int verdict = PC_UNKNOWN;
  for (int j = 0; j < st->n_parents; j++) {
    int k = st->par[j];
    if (k < 0 || k >= i) {
      goto finish;
    }
    const PcStep *parent = &pc_steps[k];
    int mark = p->nl, taut = 0;
    if (parent->role != PC_ROLE_PLAIN || !parent->native_source || parent->par_compound ||
        parent->st_mask != (1u << PC_ST_THM) ||
        (strcmp(parent->rule_name, "avatar_split_clause") &&
         strcmp(parent->rule_name, "avatar_contradiction_clause")) ||
        !pc_prop_clause(p, parent->formula, 0, &taut) || p->abstracted || taut ||
        p->nl == mark || !pc_prop_close(p, mark)) {
      goto finish;
    }
  }
  p->start[p->nc] = p->nl;
  if (pc_prop_cdcl(p, PC_PROP_CONFLICTS) == 0) {
    *why = "checked large Boolean conflict from the cited AVATAR clauses";
    verdict = PC_VALID;
  }
finish:
  free(p);
  return verdict;
}

static int pc_check_step(int idx, const char **why) {
  const PcStep *st = &pc_steps[idx];
  if (st->completion_checked) {
    *why = "checked completion extension";
    return PC_VALID;
  }
  if (st->n_parents > PC_MAX_PARENTS) {
    return pc_large_avatar_check(idx, why);
  }
  if (st->rule == R_INPUT) return pc_check_leaf(idx, why);
  // A cited plain name that resolves to no record justifies the step by
  // a premise that does not exist.  Strict profile: when the name is
  // not a problem-file formula either, that is demonstrated (PRV025's
  // `ghost`); otherwise abstain.
  for (int k = 0; k < st->n_parents; k++) {
    if (st->par[k] >= 0) continue;
    if (pc_strict() && pc_prob_state == 1 && !pc_prob_unparsed &&
        pc_prob_find(st->parents[k]) < 0) {
      *why = "cites a parent that is no record of the proof";
      return PC_INVALID;
    }
    *why = "parent missing";
    return PC_UNKNOWN;
  }
  switch (st->rule) {
    case R_INSTANTIATE: return pc_check_instantiate(st, why);
    case R_NEGCONJ:     return pc_check_negconj(st, why);
    case R_SKOLEMIZE:
      return pc_strict() ? pc_check_skolemize_spec(idx, why)
                         : pc_check_skolemize(idx, 1, why);
    case R_CONSEQUENCE:
    case R_DEDUCTION:
    case R_HORN:        return pc_check_entail(st, why);
    case R_EP_AXIOM:
      return pc_strict() ? pc_check_ep_axiom(st, why) : pc_check_entail(st, why);
    default:
      // Foreign rule names (other provers' vocabularies, the equational
      // engine's own cp / orient / simp records).  An esa step that
      // annotates its Skolem symbol gets the positive skolemization
      // check first; then the semantic route by status claim, which can
      // CONFIRM any step but refutes only a claim it contradicts
      // (pc_check_entail).  An unsettled step returns PC_UNKNOWN
      // (abstain), never a false VerifiedGood.
      if ((st->st_mask & (1u << PC_ST_ESA)) && st->new_sym[0] != '\0') {
        int v = pc_check_skolemize(idx, 0, why);
        if (v != PC_UNKNOWN) return v;
      }
      {
        int v = pc_check_entail(st, why);
        if (v != PC_VALID && v != PC_INVALID) {
          const char *w2 = *why;
          if (pc_check_joint_skolem(idx, &w2) == PC_VALID) {
            *why = "fresh Skolem constants justified jointly";
            return PC_VALID;
          }
        }
        return v;
      }
  }
}

// ===================================================================
// external-ATP hook (strict profile)
// ===================================================================
//
// The ProoVer rules permit validating an unspecified inference step by
// invoking an external ATP -- but only for steps with status thm or
// cth, and the ATP may see ONLY that step and its stated premises
// (re-checking the whole conjecture is forbidden).  The oracle here is
// this very binary re-exec'd in prover mode (THVM_CHECKPROOF_PROVE=1):
// the full FindProof CLI pipeline -- equational completion plus the FOF
// clausal front -- is far stronger than the small per-step saturation
// above.  A Theorem/Unsatisfiable answer confirms the step; a
// CounterSatisfiable/Satisfiable answer on a thm claim is a concrete
// countermodel witness (VerifiedBad); anything else abstains.

static double pc_wall_now(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (double)tv.tv_sec + (double)tv.tv_usec * 1e-6;
}
static volatile pid_t g_pc_hook_child = 0;     // killed by the wall alarm

static unsigned long long pc_fnv(const char *s) {
  unsigned long long h = 1469598103934665603ull;
  for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ull; }
  return h;
}

// TPTP renderers for the obligation file.  Terms print with the intern
// table's names (re-quoted when not plain lower_words); variables print
// as V<id>, which pc_close has bound.
static void pc_print_sym(FILE *fp, u32 lab) {
  if (lab == PC_LAB_FALSE) { fputs("$false", fp); return; }
  if (lab == PC_LAB_TRUE)  { fputs("$true", fp);  return; }
  if (lab >= PC_LAB_BASE && lab < PC_LAB_BASE + (u32)pc_nsyms) {
    const char *nm = pc_sym[lab - PC_LAB_BASE];
    if (nm[0] == '\001') {
      fputs(nm + 1, fp);
      return;
    }
    int plain = (nm[0] != '\0') &&
                (islower((unsigned char)nm[0]) ||
                 isdigit((unsigned char)nm[0]) || nm[0] == '$');
    for (const char *q = nm; plain && *q; q++)
      if (!(isalnum((unsigned char)*q) || *q == '_' || *q == '$')) plain = 0;
    if (plain) { fputs(nm, fp); return; }
    fputc('\'', fp);
    for (const char *q = nm; *q; q++) {
      if (*q == '\'' || *q == '\\') fputc('\\', fp);
      fputc(*q, fp);
    }
    fputc('\'', fp);
    return;
  }
  fprintf(fp, "l%u", (unsigned)lab);
}
static void pc_print_tm(FILE *fp, Term t) {
  if (term_tag(t) == TAG_FVR) { fprintf(fp, "V%u", (unsigned)term_ext(t)); return; }
  if (term_tag(t) != TAG_CTR) { fputs("unprintable", fp); return; }
  pc_print_sym(fp, term_ext(t));
  u32 n = term_ctr_n(t);
  if (n == 0) return;
  fputc('(', fp);
  for (u32 i = 0; i < n; i++) {
    if (i) fputc(',', fp);
    pc_print_tm(fp, term_ctr_at(t, i));
  }
  fputc(')', fp);
}
static void pc_print_fof(FILE *fp, Term f) {
  if (term_tag(f) == TAG_CTR) {
    u32 lab = term_ext(f);
    if (lab == PC_LAB_NOT) {
      fputs("~(", fp);
      pc_print_fof(fp, term_ctr_at(f, 0));
      fputc(')', fp);
      return;
    }
    if (lab == PC_LAB_AND || lab == PC_LAB_OR ||
        lab == PC_LAB_IMP || lab == PC_LAB_IFF) {
      const char *op = (lab == PC_LAB_AND) ? " & "
                     : (lab == PC_LAB_OR)  ? " | "
                     : (lab == PC_LAB_IMP) ? " => " : " <=> ";
      fputc('(', fp);
      pc_print_fof(fp, term_ctr_at(f, 0));
      fputs(op, fp);
      pc_print_fof(fp, term_ctr_at(f, 1));
      fputc(')', fp);
      return;
    }
    if (lab == PC_LAB_ALL || lab == PC_LAB_EX) {
      fprintf(fp, "%c [V%u] : (", (lab == PC_LAB_ALL) ? '!' : '?',
              (unsigned)term_ext(term_ctr_at(f, 0)));
      pc_print_fof(fp, term_ctr_at(f, 1));
      fputc(')', fp);
      return;
    }
    if (lab == PC_LAB_EQ && term_ctr_n(f) == 2) {
      fputc('(', fp);
      pc_print_tm(fp, term_ctr_at(f, 0));
      fputs(" = ", fp);
      pc_print_tm(fp, term_ctr_at(f, 1));
      fputc(')', fp);
      return;
    }
  }
  pc_print_tm(fp, f);
}

// Run the oracle on `axioms |= conj` (conj == 0 encodes $false: the
// axioms alone must be unsatisfiable).  Returns PC_VALID / PC_INVALID /
// PC_UNKNOWN.  Decided results are cached under THVM_PROOFCHECK_CACHE
// when set (validation sweeps); timeouts are never cached -- they
// depend on the budget.
static int pc_atp_call(Term *axioms, int nax, Term conj, int budget_s) {
  const char *atp = getenv("THVM_PROOFCHECK_ATP");
  if (atp != NULL && (atp[0] == '\0' || strcmp(atp, "0") == 0))
    return PC_UNKNOWN;                       // hook disabled
  if (atp == NULL) {
    if (!pc_strict() || pc_self_path == NULL) return PC_UNKNOWN;
    atp = pc_self_path;
  }
  // The oracle proves the curried obligation: its Theorem confirms a
  // Horn set only, its countermodel always (pc_curry).
  int horn_ok = pc_curry_horn_ok(axioms, nax, conj);
  char *obuf = NULL;
  size_t olen = 0;
  FILE *ms = open_memstream(&obuf, &olen);
  if (ms == NULL) return PC_UNKNOWN;
  for (int i = 0; i < nax; i++) {
    fprintf(ms, "fof(p%d, axiom, ", i);
    pc_print_fof(ms, pc_close(axioms[i]));
    fputs(").\n", ms);
  }
  fputs("fof(goal, conjecture, ", ms);
  if (conj != 0) pc_print_fof(ms, pc_close(conj));
  else           fputs("$false", ms);
  fputs(").\n", ms);
  fclose(ms);
  if (obuf == NULL) return PC_UNKNOWN;

  char cpath[1200];
  cpath[0] = '\0';
  const char *cdir = getenv("THVM_PROOFCHECK_CACHE");
  if (cdir != NULL && cdir[0] != '\0') {
    snprintf(cpath, sizeof cpath, "%s/%016llx", cdir, pc_fnv(obuf));
    FILE *cf = fopen(cpath, "r");
    if (cf != NULL) {
      int c = fgetc(cf);
      fclose(cf);
      free(obuf);
      if (c == 'V') return horn_ok ? PC_VALID : PC_UNKNOWN;
      return (c == 'I') ? PC_INVALID : PC_UNKNOWN;
    }
  }

  char tmpl[1240];
  const char *tdir = getenv("TMPDIR");
  snprintf(tmpl, sizeof tmpl, "%s/pc_ob_XXXXXX",
           (tdir != NULL && tdir[0] != '\0') ? tdir : "/tmp");
  int fd = mkstemp(tmpl);
  if (fd < 0) { free(obuf); return PC_UNKNOWN; }
  ssize_t w = write(fd, obuf, olen);
  close(fd);
  if (w != (ssize_t)olen) { unlink(tmpl); free(obuf); return PC_UNKNOWN; }

  int pfd[2];
  int v = PC_UNKNOWN;
  if (pipe(pfd) == 0) {
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) {
      dup2(pfd[1], 1);
      close(pfd[0]);
      close(pfd[1]);
      int devnull = open("/dev/null", O_RDWR);
      if (devnull >= 0) { dup2(devnull, 0); dup2(devnull, 2); }
      setenv("THVM_CHECKPROOF_PROVE", "1", 1);       // self-exec: prover mode
      setenv("THVM_ATP_RSS_ABORT_MB", "4000", 0);    // bound the oracle
      char wallbuf[32];
      snprintf(wallbuf, sizeof wallbuf, "--wall=%d", budget_s);
      signal(SIGALRM, SIG_DFL);
      alarm((unsigned)budget_s + 3u);                // belt over the --wall
      execl(atp, atp, "--szs", wallbuf, tmpl, (char *)NULL);
      _exit(127);
    }
    close(pfd[1]);
    if (pid > 0) {
      g_pc_hook_child = pid;
      char out[8192];
      size_t got = 0;
      ssize_t r;
      while ((r = read(pfd[0], out + got, sizeof out - 1 - got)) > 0) {
        got += (size_t)r;
        if (got >= sizeof out - 1) {
          char drain[4096];
          while (read(pfd[0], drain, sizeof drain) > 0) {}
          break;
        }
      }
      out[got] = '\0';
      close(pfd[0]);
      int status = 0;
      waitpid(pid, &status, 0);
      g_pc_hook_child = 0;
      const char *sz = strstr(out, "SZS status ");
      if (sz != NULL) {
        sz += 11;
        if (strncmp(sz, "Theorem", 7) == 0 ||
            strncmp(sz, "Unsatisfiable", 13) == 0 ||
            strncmp(sz, "ContradictoryAxioms", 19) == 0) v = PC_VALID;
        else if (strncmp(sz, "CounterSatisfiable", 18) == 0 ||
                 strncmp(sz, "Satisfiable", 11) == 0) v = PC_INVALID;
      }
    } else {
      close(pfd[0]);
    }
  }
  unlink(tmpl);
  if (cpath[0] != '\0' && v != PC_UNKNOWN) {
    FILE *cf = fopen(cpath, "w");
    if (cf != NULL) {
      fputc(v == PC_VALID ? 'V' : 'I', cf);
      fclose(cf);
    }
  }
  free(obuf);
  if (v == PC_VALID && !horn_ok) return PC_UNKNOWN;
  return v;
}

// Discharge one unsettled derived step through the oracle.  Gates: a
// thm status (entailment IS the claim), or a negation of the
// conjecture (the specified negated_conjecture rule, or a cth claim on
// a single conjecture parent: checked as ~parent <=> conclusion);
// parents resolvable; wall budget remaining.  esa steps NEVER reach the
// ATP (the rules forbid it); a foreign cth step's countermodel is not
// treated as a violation, nor is a countermodel over a partial premise
// set.
static int *pc_pending_after = NULL;    // derived steps at or after idx
static void pc_pending_build(void) {
  free(pc_pending_after);
  pc_pending_after = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
  if (pc_pending_after == NULL) return;
  pc_pending_after[pc_nstep] = 0;
  for (int j = pc_nstep - 1; j >= 0; j--)
    pc_pending_after[j] = pc_pending_after[j + 1] + (pc_steps[j].rule != R_INPUT);
}
static int pc_atp_discharge_step(int idx, const char **why) {
  const PcStep *st = &pc_steps[idx];
  if (st->rule == R_INPUT || st->rule == R_SKOLEMIZE ||
      (st->rule == R_EP_AXIOM && pc_strict())) {
    return PC_UNKNOWN;
  }
  Term par[PC_MAX_PARENTS];
  int np;
  if (!pc_parent_formulas(st, par, &np)) return PC_UNKNOWN;
  if (np < 1 && (st->par_compound || !(st->st_mask & (1u << PC_ST_THM)))) return PC_UNKNOWN;
  double rem = (g_pc_deadline > 0.0) ? g_pc_deadline - pc_wall_now() : 8.0;
  if (rem < 1.5) return PC_UNKNOWN;
  int pending = (pc_pending_after != NULL) ? pc_pending_after[idx] : 1;
  if (pending < 1) pending = 1;
  int budget = (int)(rem / (double)pending);
  if (budget < 1) budget = 1;
  if (budget > 8) budget = 8;
  int thm = (st->st_mask & (1u << PC_ST_THM)) != 0;
  int cth = (st->st_mask & (1u << PC_ST_CTH)) != 0;
  if (st->rule == R_NEGCONJ || (cth && !thm)) {
    if (np != 1 || st->par[0] < 0 || pc_steps[st->par[0]].role != PC_ROLE_CONJ)
      return PC_UNKNOWN;
    Term equiv = fol_mk_iff(fol_mk_not(pc_close(par[0])),
                            pc_close(st->formula));
    int v = pc_atp_call(NULL, 0, equiv, budget);
    if (v == PC_INVALID) {
      if (st->rule != R_NEGCONJ) return PC_UNKNOWN;  // foreign cth: abstain
      *why = "external ATP: not the negation of the conjecture";
    } else if (v == PC_VALID) {
      *why = "external ATP confirmed the negation of the conjecture";
    }
    return v;
  }
  if (!thm) return PC_UNKNOWN;
  Term concl = pc_is_false(st->formula) ? 0 : st->formula;
  int v = pc_atp_call(par, np, concl, budget);
  if (v == PC_INVALID) {
    if (st->par_compound) return PC_UNKNOWN;
    *why = "external ATP found the step counter-satisfiable";
  } else if (v == PC_VALID) {
    *why = "external ATP confirmed entailment";
  }
  return v;
}

// ===================================================================
// driver
// ===================================================================

static char *pc_read(const char *file, size_t *len) {
  FILE *fp = fopen(file, "rb");
  if (fp == NULL) return NULL;
  fseek(fp, 0, SEEK_END);
  long n = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  if (n < 0) { fclose(fp); return NULL; }
  char *buf = (char *)malloc((size_t)n + 1);
  if (buf == NULL) { fclose(fp); return NULL; }
  size_t got = fread(buf, 1, (size_t)n, fp);
  buf[got] = '\0';
  fclose(fp);
  if (len) *len = got;
  return buf;
}

// Parse every '.'-terminated record of the (comment-stripped) proof
// text into pc_steps, counting unparseable content-bearing segments in
// pc_nskipped.  Restores the text bytes it NUL-patches, so it can run
// again on the same buffer.
static void pc_parse_all(char *text) {
  // A new proof can reuse the step array, its length and every parent index.
  g_dc_parent = -1;
  for (int i = 0; i < pc_nstep; i++) {
    free(pc_steps[i].thf_info);
    free(pc_steps[i].long_src);
  }
  pc_nstep = 0;
  int depth = 0;
  char *start = text;
  char *p = text;
  for (; *p; p++) {
    if (*p == '\'' || *p == '"') {
      const char *e = tp_quote_end(p);
      if (e == NULL) break;
      p = (char *)e;
      continue;
    }
    if (*p == '(' || *p == '[') depth++;
    else if (*p == ')' || *p == ']') depth--;
    else if (*p == '.' && depth == 0) {
      char save = *p;
      *p = '\0';
      int has_content = 0;
      for (const char *q = start; q < p; q++)
        if (!isspace((unsigned char)*q)) { has_content = 1; break; }
      if (has_content && !pc_parse_record(start)) pc_nskipped++;
      *p = save;
      start = p + 1;
    }
  }
  for (const char *q = start; *q; q++)           // unterminated trailing record
    if (!isspace((unsigned char)*q)) { pc_nskipped++; break; }
}

// Strict profile: load the problem table BEFORE the checking loop.  A
// lazy load inside the first leaf check sat ABOVE that step's heap
// watermark: the per-step rollback reclaimed the table's Terms, later
// sessions overwrote the memory, and subsequent leaf checks then
// "demonstrated" differences against recycled heap -- a false
// VerifiedBad on ANA034-10's own harvested proof.
static void pc_preload_problem(void) {
  if (!pc_strict()) return;
  if (pc_tff_source[0] != '\0') {
    pc_load_problem(pc_tff_source);
    return;
  }
  for (int i = 0; i < pc_nstep; i++) {
    if (pc_steps[i].rule == R_INPUT && pc_steps[i].src_file[0] != '\0') {
      pc_load_problem(pc_steps[i].src_file);
      return;
    }
  }
  // An erased proof may normalize every input, leaving no direct file leaf.
  for (int i = 0; i < pc_nstep; i++) {
    if (pc_steps[i].erased_normalization && pc_steps[i].src_file[0] != '\0') {
      pc_load_problem(pc_steps[i].src_file);
      return;
    }
  }
}

// A collection ran OUTSIDE any rooted engine session (the strict leaf
// checks' refutations allocate on the shared heap): every parsed Term
// dangles, but the comment-stripped proof text is still live -- re-parse
// everything onto the post-collection heap and keep checking.  Verdicts
// already recorded are plain ints.  Returns 0 (caller abstains) when the
// re-parse does not reproduce the same step count.
static int pc_reparse(char *text) {
  int nstep0 = pc_nstep, nskip0 = pc_nskipped;
  pc_nskipped = 0;
  pc_parse_all(text);
  pc_index_steps();
  int ok = (pc_nstep == nstep0);
  pc_nskipped = nskip0;
  // The problem table dangles too: rebuild it NOW (the caller skips the
  // current step's watermark rollback after a collection, so these
  // allocations survive; a lazy reload inside a later step would not).
  pc_prob_clear();
  pc_prob_state = 0;
  pc_prob_unparsed = 0;
  pc_prob_directive[0] = '\0';
  pc_preload_problem();
  return ok && !pc_tff_seen;
}

// Checking-pass accumulators.  File-scope + volatile so their values
// after a heap-exhaustion longjmp are the ones set before it (locals
// clobbered across setjmp/longjmp would be indeterminate).
static jmp_buf     pc_oom_jb;
static volatile int pc_bad;
static volatile int pc_any_unknown;
static volatile int pc_saw_false;
static const char * volatile pc_bad_why;

// The actual checking pass; prints the SZS verdict on clean completion.
// The whole pass runs under a setjmp on thvm's heap-exhaustion hook: an
// entailment whose saturation (or clausification) blows the term heap
// unwinds here and the proof abstains -- Unknown -- rather than the
// process dying with no verdict.  Because ProoVer runs one proof per
// process, a whole-proof abstain on exhaustion is the sound response.
static char g_pc_alarm_line[1300];
static void pc_worker_alarm(int sig) {
  (void)sig;
  pid_t c = g_pc_hook_child;          // reap a live oracle child first
  if (c > 0) kill(c, SIGKILL);
  size_t n = 0;
  while (g_pc_alarm_line[n] != '\0') n++;
  if (n > 0) { ssize_t w = write(1, g_pc_alarm_line, n); (void)w; }
  _exit(0);
}

static int proof_check_worker(const char *file, int szs) {
  thvm_init();
  const char *cap = getenv("THVM_PROOFCHECK_CAP");
  if (cap != NULL) { long v = atol(cap); if (v > 0) pc_cap = (u32)v; }
  const char *base = strrchr(file, '/');
  base = (base != NULL) ? base + 1 : file;
  // Hard time bound INSIDE the worker: the forked wrapper's timeout
  // covers the normal path, but when fork is unavailable the worker
  // runs inline and a long entailment saturation would otherwise be
  // unbounded.  On fire: abstain (Unknown) -- sound at zero points.
  {
    unsigned wsec = 25;
    const char *w = getenv("THVM_PROOFCHECK_WALL");
    if (w != NULL) { long v = atol(w); if (v > 0 && v < 100000) wsec = (unsigned)v; }
    if (szs) snprintf(g_pc_alarm_line, sizeof g_pc_alarm_line,
                      "%% SZS status Unknown for %s\n", base);
    else     snprintf(g_pc_alarm_line, sizeof g_pc_alarm_line,
                      "Unknown\t%s\n", base);
    signal(SIGALRM, pc_worker_alarm);
    alarm(wsec);
    // Absolute budget the external-ATP hook spends down; the margin
    // keeps the final verdict line inside the alarm.
    g_pc_deadline = pc_wall_now() + (double)wsec - 2.5;
  }

  size_t text_len = 0;
  char *text = pc_read(file, &text_len);
  if (text == NULL) {
    if (szs) printf("%% SZS status Error for %s\n", base);
    fprintf(stderr, "FindProof: cannot open %s\n", file);
    return 2;
  }
  tp_blank_comments(text);
  // The strict profile resolves file() directive paths relative to the
  // proof file's directory (the samples' layout: Problems/ beside the
  // proof).
  {
    const char *sl = strrchr(file, '/');
    if (sl != NULL && (size_t)(sl - file) < sizeof pc_proof_dir) {
      memcpy(pc_proof_dir, file, (size_t)(sl - file));
      pc_proof_dir[sl - file] = '\0';
    } else {
      pc_proof_dir[0] = '\0';
    }
  }
  if (memchr(text, '\0', text_len) == NULL) {
    pc_arity_find(text);
    text     = pc_arity_text(text);
    text     = text != NULL ? text : strdup("");
    text_len = strlen(text);
  }

#ifndef THVM_ATP_CLI_NO_MAIN
  pc_thf_reset_avatar();
#endif
  pc_bad = -1; pc_any_unknown = 0; pc_saw_false = 0; pc_bad_why = "";
  pc_nskipped = 0; pc_dangling = 0; pc_sym_reset();
  pc_tff_seen = 0;
  memset(pc_tff_proof, 0, sizeof pc_tff_proof);
  memset(pc_tff_problem, 0, sizeof pc_tff_problem);
  pc_tff_source[0] = '\0';
  pc_fresh_binders = 1;
  pc_curry_on = 1;
  pc_prob_clear(); pc_prob_state = 0; pc_prob_unparsed = 0;
  pc_prob_directive[0] = '\0';
  const char *verdict;
#ifndef THVM_ATP_CLI_NO_MAIN
  const char *thw = tp_skip_blank(text);
  int thm = !strncmp(thw, "thf(thfm_", 9u);
  if (thm || !strncmp(thw, "thf(thw", 7u)) {
    verdict = !memchr(text, '\0', text_len) && pc_thf_direct(thw, thm)
            ? "VerifiedGood" : "Unknown";
    goto report;
  }
  if (!strncmp(thw, "thf(", 4u) && strstr(thw, ",inference(ho_")) {
    verdict = !memchr(text, '\0', text_len) && pc_hol_proof(thw) ? "VerifiedGood" : "Unknown";
    goto report;
  }
#endif

  thvm_heap_exhausted = 0;
  thvm_heap_exhaust_jmp = &pc_oom_jb;
  if (setjmp(pc_oom_jb) != 0) {
    // Heap exhausted mid-check.  A step already confirmed unsound stays
    // a bug; otherwise abstain.
    thvm_heap_exhaust_jmp = NULL;
    verdict = (pc_bad >= 0 && !pc_tff_seen) ? "VerifiedBad" : "Unknown";
  } else {
    // Split into '.'-terminated records (respecting quotes / brackets)
    // and parse each IN PLACE -- the old fixed 64K copy buffer silently
    // truncated large records.  Every content-bearing segment that does
    // not become a step is COUNTED: an unread record caps the verdict
    // at Unknown (the 2026 entry dropped such records silently and
    // verified the remainder -- a confirmed false-accept hole).
    pc_parse_all(text);
    pc_preload_problem();
    if (pc_tff_seen) {
      if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
        fprintf(stderr, "PCDBG typed proof_formulas=%d proof_declarations=%d proof_unread=%d"
                        " problem_formulas=%d problem_declarations=%d problem_unread=%d\n",
                pc_tff_proof[PC_TFF_FORMULA], pc_tff_proof[PC_TFF_DECLARATION], pc_nskipped,
                pc_tff_problem[PC_TFF_FORMULA], pc_tff_problem[PC_TFF_DECLARATION], pc_prob_unparsed);
      }
      thvm_heap_exhaust_jmp = NULL;
      verdict = "Unknown";
#ifndef THVM_ATP_CLI_NO_MAIN
      int descent = pc_prob_full_tff && pc_tff_descent_proof();
      if (pc_strict() && pc_prob_state == 1 && (pc_prob_direct_text || pc_prob_full_tff) &&
          memchr(text, '\0', text_len) == NULL && pc_nskipped == 0 &&
          pc_prob_unparsed == 0 && pc_nstep == 0 && pc_nprob == 0) {
        if (pc_tff_check(descent)) {
          verdict = "VerifiedGood";
        } else if (pc_prob_direct_text && !descent && !pc_thf_original_seen) {
          thvm_heap_exhaust_jmp = &pc_oom_jb;
          if (pc_tff_lift_replay()) {
            verdict = "VerifiedGood";
          }
          thvm_heap_exhaust_jmp = NULL;
        }
      }
      if (pc_strict() && pc_prob_state == 1 && (pc_prob_direct_text || pc_prob_full_tff) &&
          memchr(text, '\0', text_len) == NULL && pc_nskipped == 0 &&
          pc_prob_unparsed == 0 && pc_nstep > 0 && pc_nprob == 0 &&
          pc_tff_steps.n == 0 && !pc_thf_original_seen) {
        thvm_heap_exhaust_jmp = &pc_oom_jb;
        if (pc_tff_fof_replay()) {
          verdict = "VerifiedGood";
        }
        thvm_heap_exhaust_jmp = NULL;
      }
#endif
      goto report;
    }
    for (int i = 0; i < pc_nstep; i++) {
      if (pc_steps[i].n_parents > PC_MAX_PARENTS && !pc_large_avatar_close(i)) {
        verdict = "Unknown";
        goto report;
      }
    }
    pc_index_steps();
    pc_sym_index_build();
    pc_pending_build();
    if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
      fprintf(stderr, "PCDBG loaded steps=%d skipped=%d nprob=%d\n",
              pc_nstep, pc_nskipped, pc_nprob);
    }

    // Structural verification first: unique names and an acyclic
    // citation graph.  Both violations are demonstrated (organizer-
    // grade bad proofs), and full-range parent resolution below is only
    // sound once cycles are excluded.
    {
      const char *swhy = NULL;
      int sbad = -1;
      if (!pc_check_structure(&swhy, &sbad) || !pc_check_conj_premise(&swhy, &sbad)) {
        if (sbad < 0) {
          // A resource failure cannot establish either validity or a bad step.
          verdict = "Unknown";
          thvm_heap_exhaust_jmp = NULL;
          goto report;
        }
        pc_bad = sbad;
        pc_bad_why = swhy;
      }
    }

#ifndef THVM_ATP_CLI_NO_MAIN
    if (pc_thf_projected && (pc_bad >= 0 || memchr(text, '\0', text_len) != NULL ||
                             !pc_native_rules())) {
      verdict = "Unknown";
      thvm_heap_exhaust_jmp = NULL;
      goto report;
    }
    if (pc_thf_original_seen && !pc_thf_projected && pc_strict()) {
      verdict = (pc_bad < 0 && memchr(text, '\0', text_len) == NULL && pc_thf_native_replay())
              ? "VerifiedGood" : "Unknown";
      thvm_heap_exhaust_jmp = NULL;
      goto report;
    }
#endif

    const char *profile = getenv("THVM_PROOFCHECK_STRICT");
    if (pc_bad < 0 && profile && !strcmp(profile, "native") &&
        (memchr(text, '\0', text_len) != NULL || !pc_native_rules())) {
      verdict = "Unknown";
      thvm_heap_exhaust_jmp = NULL;
      goto report;
    }
    if (pc_bad < 0 && pc_nstep <= PC_E_LIMIT && memchr(text, '\0', text_len) == NULL) {
      pc_completion_prepare();
    }

    // Validate every step (inputs included: the strict profile verifies
    // leaves against the problem file); report one verdict.
    int pc_retry_idx = -1;   // step already redone after a relocation
    // Check order: every LEAF first (cheap; a lying import is found
    // before the wall goes to heavy derived steps), then the derived
    // steps in file order.  The verdict is order-free: any violation is
    // VerifiedBad, VerifiedGood needs all.
    static int *ord = NULL;
    free(ord);
    ord = (int *)malloc(((size_t)pc_nstep + 1) * sizeof(int));
    int nord = 0;
    if (ord != NULL) {
      for (int j = 0; j < pc_nstep; j++) if (pc_steps[j].rule == R_INPUT) ord[nord++] = j;
      for (int j = 0; j < pc_nstep; j++) if (pc_steps[j].rule != R_INPUT) ord[nord++] = j;
    }
    for (int pos = 0; pos < pc_nstep && pc_bad < 0; pos++) {
      int i = (ord != NULL) ? ord[pos] : pos;
      const char *why = "";
      // Per-step arena discipline: pc_entails replays a whole engine
      // refutation per step on the global heap; without reclamation a
      // ~30-step equational proof exhausts from-space mid-check (LAT171-1)
      // and the isolation child dies -> blanket Unknown.  Nothing a
      // step check allocates outlives it (verdicts are ints; pc_steps'
      // formulas predate the loop), so pop the watermark -- unless a GC
      // pass moved the heap under us, where the checkpoint is stale.
      u64 _pc_hp = thvm_atp_heap_checkpoint();
      u64 _pc_gc = gc_count();
      // Per-step OOM containment: one hard entailment replay can exhaust
      // from-space on its own (LAT171-1's lattice steps).  Catch the
      // exhaustion HERE, roll the heap back, and abstain on that step
      // only -- the rest of the proof still gets checked.
      jmp_buf _pc_step_jb;
      jmp_buf *_pc_saved = thvm_heap_exhaust_jmp;
      int v;
      pc_refute_clock = 0.0;      // a longjmp may have skipped the reset
      pc_refute_steps = 0u;
      thvm_heap_exhaust_jmp = &_pc_step_jb;
      if (setjmp(_pc_step_jb) != 0) {
        v = PC_UNKNOWN;
        why = "step check exhausted the term heap";
        thvm_heap_exhausted = 0;
      } else {
        g_pc_cur_idx = i;
        v = pc_check_step(i, &why);
        g_pc_cur_idx = -1;
        // Unsettled thm/cth step: per the rules, discharge it through
        // the external ATP (this binary re-exec'd as prover) -- the one
        // mechanism that turns an unverifiable step into a decided one.
        if (v == PC_UNKNOWN) {
          int hv = pc_atp_discharge_step(i, &why);
          if (hv != PC_UNKNOWN) v = hv;
        }
        if (v == PC_VALID && !pc_strict() && pc_steps[i].erased_normalization &&
            pc_steps[i].role == PC_ROLE_CONJ) {
          v = PC_UNKNOWN;
          why = "conjecture normalization needs the typed input";
        }
        if (v == PC_VALID && pc_steps[i].open_fof) {
          v = PC_UNKNOWN;
          why = "fof formula with free variables (not well-formed TPTP)";
        }
      }
      thvm_heap_exhaust_jmp = _pc_saved;
      if (gc_count() == _pc_gc) {
        thvm_atp_heap_reset(_pc_hp);
      } else {
        // A collection moved the heap: every parsed formula Term in
        // pc_steps now dangles (they are not GC roots of the per-step
        // engine sessions).  Any verdict computed after this point could
        // be garbage -- including a WRONG VerifiedBad (observed on
        // LAT171-1 deep mode: the \$false closure step read a relocated
        // parent and 'refuted' it).  Abstain for the whole proof --
        // unless the collection ran inside a ROOTED eq session, whose
        // root slots hold the live formulas.
        if (g_pc_eq_gc_refreshed) {
          // Rooted eq-session collection, normal exit: formulas already
          // refreshed.
          g_pc_eq_gc_refreshed = 0;
        } else if (g_pc_roots_armed) {
          // Rooted eq session ended by a heap-exhaustion longjmp (the
          // per-step handler above): its exit refresh was skipped, but
          // the collector relocated g_pc_roots in place -- write the
          // live formulas back.  The abandoned session's litter still
          // fills from-space, so collect again with the formulas as the
          // ONLY roots (everything engine-internal is unreachable now)
          // and drop the address-keyed order memos; the remaining steps
          // then check on a clean heap instead of OOM-abstaining one by
          // one.
          // The root slots hold the STEP formulas and then the strict-
          // profile PROBLEM formulas (pc_fill_roots' layout): collect
          // BOTH regions -- rooting the steps alone left the problem
          // table dangling, and later leaf checks then "demonstrated"
          // differences against relocated garbage (a false VerifiedBad
          // on ANA034-10's own harvested proof).
          u32 nr = (u32)(pc_nstep < PC_MAX_STEPS ? pc_nstep : PC_MAX_STEPS)
                 + (u32)(pc_nprob < PC_MAX_STEPS ? pc_nprob : PC_MAX_STEPS);
          gc_collect(g_pc_roots, nr);
          thvm_lpo_invalidate();
          thvm_kbo_invalidate();
          pc_refresh_formulas(g_pc_roots);
        } else if (pc_reparse(text)) {
          // Unrooted collection (a strict leaf check's refutation, the
          // negconj FO route): everything re-parsed onto the live heap.
          // The verdict computed DURING the collection may have read
          // relocated Terms -- discard it in BOTH directions (a garbage
          // comparison can fabricate a countermodel OR a match).  Redo
          // the step ONCE on the fresh state; a second relocation in
          // the same step abstains on it.
          g_pc_roots_armed = 0;
          if (pc_retry_idx != i) {
            pc_retry_idx = i;
            pos--;
            continue;
          }
          v = PC_UNKNOWN;
          why = "heap relocated mid-check";
        } else {
          pc_any_unknown = 1;
          pc_bad = -1;
          break;
        }
      }
      g_pc_roots_armed = 0;
      // Refutations survive forgetting distinctness. A countermodel of
      // the weakened obligations can identify two different objects.
      if (v == PC_INVALID && pc_saw_object) {
        v = PC_UNKNOWN;
        why = "distinct-object countermodel not checked";
      }
      {
        static int pcdbg = -1;
        if (pcdbg < 0) pcdbg = getenv("THVM_PROOFCHECK_DBG") != NULL ? 1 : 0;
        if (pcdbg) {
          fprintf(stderr, "PCDBG step=%s rule=%d verdict=%s why=%s\n",
                  pc_steps[i].name, pc_steps[i].rule,
                  v == 0 ? "VALID" : v == 1 ? "INVALID" : "UNKNOWN", why);
        }
      }
      if (v == PC_VALID && pc_steps[i].rule != R_INPUT &&
          pc_is_false(pc_steps[i].formula)) pc_saw_false = 1;
      if (v == PC_INVALID) { pc_bad = i; pc_bad_why = why; break; }
      if (v == PC_UNKNOWN) pc_any_unknown = 1;
    }
    thvm_heap_exhaust_jmp = NULL;
    // Abstain-by-default assembly: VerifiedGood requires EVERY record
    // read and EVERY step confirmed, plus a confirmed derived $false.
    if (pc_tff_seen)           verdict = "Unknown";
    else if (pc_bad >= 0)      verdict = "VerifiedBad";
    else if (pc_nskipped > 0)  verdict = "Unknown";  // unread records
    else if (pc_any_unknown)   verdict = "Unknown";
    else if (!pc_saw_false)    verdict = "Unknown";  // no refutation closure
    else                       verdict = "VerifiedGood";
  }

report:
#ifndef THVM_ATP_CLI_NO_MAIN
  if (pc_tff_seen) {
    pc_tff_end();
  }
#endif
  g_tff_narity = 0;
  alarm(0);
  if (szs) printf("%% SZS status %s for %s\n", verdict, base);
  else     printf("%s\t%s\n", verdict, base);
  if (pc_bad >= 0 && !pc_tff_seen) {
    printf("%% bad step: %s (%s)\n", pc_steps[pc_bad].name, pc_bad_why);
  }
  fflush(stdout);
  return 0;
}

static void pc_alarm(int sig) {   // interrupt waitpid only
  (void)sig;
}

// FindProof --check / CheckProof entry point.  Isolates the checking
// pass in a child process: whatever happens to it -- a clean verdict, a
// heap-exhaustion fatal, or a saturation that outlives the wall bound --
// the proof still gets exactly one SZS line.  The conservative fallback
// is Unknown (0 points): under ProoVer scoring a wrong VerifiedGood
// costs -10 and a wrong VerifiedBad costs -1, so no crash or timeout
// path may ever guess a verdict.  A check that dies by a signal is a bug
// of the checker: it is named on stderr and the exit status is 1.
static int proof_check_main(const char *file, int szs) {
  const char *base = strrchr(file, '/');
  base = (base != NULL) ? base + 1 : file;

  unsigned wall = 25;
  const char *w = getenv("THVM_PROOFCHECK_WALL");
  if (w != NULL) { long v = atol(w); if (v > 0 && v < 100000) wall = (unsigned)v; }

  fflush(stdout);
  if (getenv("THVM_PROOFCHECK_INLINE") != NULL) {
    return proof_check_worker(file, szs);              // debug: no isolation
  }
  pid_t pid = fork();
  if (pid < 0) return proof_check_worker(file, szs);   // no fork: run inline
  if (pid == 0) {
#if defined(__linux__)
    // A core dump through a pipe would hold a crashed check until the wall.
    prctl(PR_SET_DUMPABLE, 0);
#endif
    _exit(proof_check_worker(file, szs));              // child prints on success
  }

  // The child's own alarm comes first.  signal(2) would restart the wait.
  struct sigaction wake = {.sa_handler = pc_alarm};
  sigemptyset(&wake.sa_mask);
  sigaction(SIGALRM, &wake, NULL);
  alarm(wall + 1u);
  int status = 0;
  pid_t r = waitpid(pid, &status, 0);
  alarm(0);
  int died = r == pid && WIFSIGNALED(status) ? WTERMSIG(status) : 0;
  if (r != pid) {
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    if (died) {
      fprintf(stderr, "FindProof: the check of %s died (signal %d)\n", base, died);
    }
    // The worker crashed or timed out before printing: abstain cleanly.
    if (szs) printf("%% SZS status Unknown for %s\n", base);
    else     printf("Unknown\t%s\n", base);
    fflush(stdout);
  }
  return died != 0;
}
