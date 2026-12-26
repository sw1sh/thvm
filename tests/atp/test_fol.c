// test_fol.c -- First-order clause representation + binary resolution.

#include "../../src/thvm.c"
#include "../test.h"
#include <setjmp.h>

// Predicate labels.
#define P_P  1u   // P(_)
#define P_Q  2u   // Q(_)
#define P_R  3u   // R(_,_)
// Object constants / functions.
#define L_a  10u
#define L_b  11u
#define L_f  12u
#define L_c  13u
#define L_d  14u

static Term k(u32 lab) { return term_new_ctr(lab, NULL, 0); }
static Term v(u32 id) { return term_new_fvr(id); }
static Term pred1(u32 lab, Term x) { Term cs[1] = {x}; return term_new_ctr(lab, cs, 1); }
static Term pred2(u32 lab, Term x, Term y) { Term cs[2] = {x, y}; return term_new_ctr(lab, cs, 2); }

// Abandons a clausification while variable 3 stands for a Skolem term.
static jmp_buf g_cut_jb;
static void cut_in_scope(void) {
  if (g_fol_run_map_cap > 3u && term_tag(g_fol_run_map[3]) == TAG_CTR) {
    longjmp(g_cut_jb, 1);
  }
}

static u8 drops_label(const void *ctx, u32 lab) { return lab == *(const u32 *)ctx; }

static KboCmp paramod_kbo(const void *cfg, Term a, Term b) {
  return thvm_kbo(a, b, cfg);
}

// --- interpreted arithmetic (src/fol/arith.c) ---------------------------
// $int numerals -50..50 at labels 150 + n; the operations at 40..43, and
// the $rat comparison at 44 for the tests that register it.
#define AR_SUM   40u
#define AR_PROD  41u
#define AR_NEG   42u
#define AR_LESS  43u
#define AR_RLESS 44u

static u32 ar_lab(int n) { return (u32)(150 + n); }
static Term ar_num(int n) { return k(ar_lab(n)); }
static Term ar_sum(Term a, Term b) { return pred2(AR_SUM, a, b); }
static Term ar_prod(Term a, Term b) { return pred2(AR_PROD, a, b); }

static int ar_value(FolArOp op, int s, const FolArNum *a, FolArNum *out) {
  switch (op) {
    case FOL_AR_SUM:  *out = (FolArNum){s, a[0].n + a[1].n, 1}; return 1;
    case FOL_AR_PROD: *out = (FolArNum){s, a[0].n * a[1].n, 1}; return 1;
    case FOL_AR_NEG:  *out = (FolArNum){s, -a[0].n, 1}; return 1;
    default:          return 0;
  }
}

static int ar_truth(FolArOp op, int s, const FolArNum *a) {
  (void)s;
  return (op == FOL_AR_ISINT) ? (a[0].d == 1) : -1;
}

static u32 ar_numeral(const FolArNum *x) {
  if (x->d != 1 || x->n < -50 || x->n > 50) {
    return 0u;
  }
  u32 lab = ar_lab((int)x->n);
  fol_arith_num(lab, x);
  return lab;
}

static u32 ar_operation(FolArOp op, int s) {
  (void)op;
  (void)s;
  return 0u;
}

static u32 ar_times_lab(int n) { return (u32)(240 + n); }
static u32 ar_scale(const FolArNum *k) {
  if (k->d != 1 || k->n < -10 || k->n > 10) {
    return 0u;
  }
  u32 lab = ar_times_lab((int)k->n);
  fol_arith_scale(lab, k);
  return lab;
}

// Registers the operations and the numerals 0, 1, 2, 3, 5 and 7; the
// hook names the rest when evaluation reaches them.
static void ar_setup(void) {
  fol_arith_reset();
  fol_arith_op(AR_SUM, FOL_AR_INT, FOL_AR_SUM);
  fol_arith_op(AR_PROD, FOL_AR_INT, FOL_AR_PROD);
  fol_arith_op(AR_NEG, FOL_AR_INT, FOL_AR_NEG);
  fol_arith_op(AR_LESS, FOL_AR_INT, FOL_AR_LESS);
  static const int nums[] = {0, 1, 2, 3, 5, 7};
  for (u32 i = 0; i < sizeof nums / sizeof nums[0]; i++) {
    FolArNum x = {FOL_AR_INT, nums[i], 1};
    fol_arith_num(ar_lab(nums[i]), &x);
  }
  FolArHooks hooks = {.value = ar_value, .truth = ar_truth,
                      .numeral = ar_numeral, .operation = ar_operation, .scale = ar_scale};
  fol_arith_set_hooks(&hooks);
}

// Numerals named in the order evaluation reaches them, as the solver does.
static u32 g_ar_next = 0u;
static u32 ar_numeral_next(const FolArNum *x) {
  fol_arith_num(g_ar_next, x);
  return g_ar_next++;
}

static int ar_int_constant(u32 lab) {

  return lab == L_a || lab == L_b || lab == L_c;
}

static FolClause *ar_clause(u32 n, const Term *atoms, const u8 *signs) {
  FolClause *c = fol_clause_new(n);
  for (u32 i = 0; i < n; i++) {
    c->lits[i] = (FolLit){.atom = atoms[i], .sign = signs[i]};
  }
  return c;
}

// The label of the numeral that a + b evaluates to, read off P(a + b).
static u32 ar_sum_label(int a, int b) {
  u8 taut = 0u;
  FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, ar_sum(ar_num(a), ar_num(b)))}, (u8[]){0u});
  FolClause *d = fol_arith_simplify(c, &taut);
  u32 lab = (d != NULL && d->n_lits == 1u) ? term_ext(term_ctr_at(d->lits[0].atom, 0u)) : 0u;
  if (d != NULL) {
    fol_clause_free(d);
  }
  fol_clause_free(c);
  return lab;
}

// One bit per valuation of the four fixture atoms, independent of GS names.
static u32 gs_models(const FolClause *c, const Term *atoms, u32 n) {
  static const u32 columns[] = {0xaaaau, 0xccccu, 0xf0f0u, 0xff00u};
  u32 models = 0u;
  for (u32 j = 0u; j < c->n_lits; j++) {
    u32 i = 0u;
    while (i < n && !kbo_eq(c->lits[j].atom, atoms[i])) {
      i++;
    }
    CHECK(i < n);
    if (i < n) {
      models |= columns[i] ^ (c->lits[j].sign ? 0xffffu : 0u);
    }
  }
  return models & (n == 3u ? 0xffu : 0xffffu);
}

static u32 ar_head(Term t) {
  return (term_tag(t) == TAG_CTR) ? term_ext(t) : 0xFFFFFFFFu;
}

// The distribution fol_distribute replaced (every joined side
// distributed again), kept as the oracle its terms must equal.
static Term dist_ref(Term f) {
  if (term_tag(f) != TAG_CTR) return f;
  u32 lab = term_ext(f);
  if (lab == FOL_LAB_AND) {
    return fol_mk_and(dist_ref(term_ctr_at(f, 0u)), dist_ref(term_ctr_at(f, 1u)));
  }
  if (lab != FOL_LAB_OR) return f;
  Term dp = dist_ref(term_ctr_at(f, 0u));
  Term dq = dist_ref(term_ctr_at(f, 1u));
  if (term_tag(dp) == TAG_CTR && term_ext(dp) == FOL_LAB_AND) {
    return fol_mk_and(dist_ref(fol_mk_or(term_ctr_at(dp, 0u), dq)),
                      dist_ref(fol_mk_or(term_ctr_at(dp, 1u), dq)));
  }
  if (term_tag(dq) == TAG_CTR && term_ext(dq) == FOL_LAB_AND) {
    return fol_mk_and(dist_ref(fol_mk_or(dp, term_ctr_at(dq, 0u))),
                      dist_ref(fol_mk_or(dp, term_ctr_at(dq, 1u))));
  }
  return fol_mk_or(dp, dq);
}

// --- recursive oracles ------------------------------------------------
// The clausification walkers as they were before their explicit stacks
// (src/fol/cnf.c at 156e7d0f), with every pair of calls sequenced left
// to right: the order clang gave their argument lists, and the CASC
// binary is a clang (zig cc) build.  The walkers must agree with them
// term for term, label for label, clause for clause.
static Term nnf_ref(Term f, u8 neg) {
  if (term_tag(f) != TAG_CTR) return neg ? fol_mk_not(f) : f;
  u32 lab = term_ext(f);
  Term p = term_ctr_at(f, 0u), q = term_ctr_at(f, 1u);
  switch (lab) {
    case FOL_LAB_NOT: return nnf_ref(p, (u8)(neg ^ 1u));
    case FOL_LAB_AND: case FOL_LAB_OR: {
      Term a = nnf_ref(p, neg);
      Term b = nnf_ref(q, neg);
      return ((lab == FOL_LAB_AND) ^ neg) ? fol_mk_and(a, b) : fol_mk_or(a, b);
    }
    case FOL_LAB_IMP: {
      Term a = nnf_ref(p, (u8)(neg ^ 1u));
      Term b = nnf_ref(q, neg);
      return neg ? fol_mk_and(a, b) : fol_mk_or(a, b);
    }
    case FOL_LAB_IFF: {
      if (neg) {
        Term a = nnf_ref(p, 0u), b = nnf_ref(q, 1u);
        Term l = fol_mk_and(a, b);
        Term c = nnf_ref(p, 1u), d = nnf_ref(q, 0u);
        Term r = fol_mk_and(c, d);
        return fol_mk_or(l, r);
      }
      Term a = nnf_ref(p, 1u), b = nnf_ref(q, 0u);
      Term l = fol_mk_or(a, b);
      Term c = nnf_ref(p, 0u), d = nnf_ref(q, 1u);
      Term r = fol_mk_or(c, d);
      return fol_mk_and(l, r);
    }
    case FOL_LAB_ALL: case FOL_LAB_EX: {
      Term b = nnf_ref(q, neg);
      return ((lab == FOL_LAB_ALL) ^ neg) ? fol_mk_all(p, b) : fol_mk_ex(p, b);
    }
    default: return neg ? fol_mk_not(f) : f;
  }
}

static Term vsubst_ref(Term t, u32 vid, Term repl) {
  if (term_tag(t) == TAG_FVR) return (term_ext(t) == vid) ? repl : t;
  if (term_tag(t) != TAG_CTR) return t;
  u32 lab = term_ext(t);
  if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
    Term var = term_ctr_at(t, 0u);
    if (term_tag(var) == TAG_FVR && term_ext(var) == vid) return t;
  }
  u32 n = term_ctr_n(t);
  if (n == 0u) return t;
  Term *kids = (Term *)malloc((size_t)n * sizeof(Term));
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    kids[i] = vsubst_ref(term_ctr_at(t, i), vid, repl);
    if (kids[i] != term_ctr_at(t, i)) changed = 1u;
  }
  Term r = changed ? term_new_ctr(lab, kids, n) : t;
  free(kids);
  return r;
}

static Term sk_ref(Term f, u32 n_univ) {
  if (term_tag(f) != TAG_CTR) return f;
  u32 lab = term_ext(f);
  switch (lab) {
    case FOL_LAB_NOT: {
      Term a = sk_ref(term_ctr_at(f, 0u), n_univ);
      return fol_mk_not(a);
    }
    case FOL_LAB_AND: case FOL_LAB_OR: case FOL_LAB_IMP: case FOL_LAB_IFF: {
      Term kids[2];
      kids[0] = sk_ref(term_ctr_at(f, 0u), n_univ);
      kids[1] = sk_ref(term_ctr_at(f, 1u), n_univ);
      return term_new_ctr(lab, kids, 2u);
    }
    case FOL_LAB_ALL:
      fol_sk_fit(&g_fol_sk_univ, &g_fol_sk_univ_cap, n_univ);
      g_fol_sk_univ[n_univ] = term_ctr_at(f, 0u);
      return sk_ref(term_ctr_at(f, 1u), n_univ + 1u);
    case FOL_LAB_EX: {
      Term var = term_ctr_at(f, 0u), body = term_ctr_at(f, 1u);
      if (term_tag(var) != TAG_FVR) return f;
      if (FOL_LAB_SKOLEM_BASE + g_fol_skolem_next > (u32)EXT_MASK) {
        g_fol_sk_out = 1u;
        return f;
      }
      u32 sk_label = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next++;
      Term sk;
      if (n_univ == 0u) {
        sk = term_new_ctr(sk_label, NULL, 0u);
      } else if (n_univ <= REWRITE_MAX_ARITY) {
        sk = term_new_ctr(sk_label, g_fol_sk_univ, n_univ);
      } else {
        fol_vepoch_next();
        fol_stamp_vars(body);
        u32 na = 0u;
        for (u32 i = 0; i < n_univ; i++) {
          Term u = g_fol_sk_univ[i];
          if (term_tag(u) != TAG_FVR || !fol_var_stamped(term_ext(u))) continue;
          u32 dup = 0u;
          for (u32 j = 0; j < na && !dup; j++) dup = (g_fol_sk_args[j] == u);
          if (dup) continue;
          fol_sk_fit(&g_fol_sk_args, &g_fol_sk_args_cap, na);
          g_fol_sk_args[na++] = u;
        }
        sk = term_new_ctr(sk_label, na ? g_fol_sk_args : NULL, na);
      }
      return sk_ref(vsubst_ref(body, term_ext(var), sk), n_univ);
    }
    default: return f;
  }
}

// Rectification oracle (fol_rectify): a binder keeps its id unless the id
// occurs free or a binder earlier in left-to-right order took it; then it
// binds the next id above the formula's largest.  rr_scope counts the
// binders of an id in scope; rr_map holds a renamed id plus one.
static u32 *rr_scope, *rr_map, rr_next;
static u8  *rr_taken;

static void rect_scan_ref(Term t, u32 *top) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    if (id > *top) *top = id;
    if (rr_scope != NULL && rr_scope[id] == 0u) rr_taken[id] = 1u;
    return;
  }
  if (term_tag(t) != TAG_CTR) return;
  u32 lab = term_ext(t), n = term_ctr_n(t);
  if ((lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && n == 2u &&
      term_tag(term_ctr_at(t, 0u)) == TAG_FVR) {
    u32 id = term_ext(term_ctr_at(t, 0u));
    if (id > *top) *top = id;
    if (rr_scope != NULL) rr_scope[id]++;
    rect_scan_ref(term_ctr_at(t, 1u), top);
    if (rr_scope != NULL) rr_scope[id]--;
    return;
  }
  for (u32 i = 0; i < n; i++) rect_scan_ref(term_ctr_at(t, i), top);
}

static Term rect_go_ref(Term t) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    return rr_map[id] ? term_new_fvr(rr_map[id] - 1u) : t;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u) return t;
  u32 lab = term_ext(t), n = term_ctr_n(t);
  u32 id = 0u, saved = 0u;
  u8 binder = (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && n == 2u &&
              term_tag(term_ctr_at(t, 0u)) == TAG_FVR;
  if (binder) {
    id = term_ext(term_ctr_at(t, 0u));
    saved = rr_map[id];
    if (!rr_taken[id]) rr_taken[id] = 1u;
    else rr_map[id] = 1u + rr_next++;
  }
  Term kids[REWRITE_MAX_ARITY];
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    kids[i] = rect_go_ref(term_ctr_at(t, i));
    if (kids[i] != term_ctr_at(t, i)) changed = 1u;
  }
  if (binder) rr_map[id] = saved;
  return changed ? term_new_ctr(lab, kids, n) : t;
}

static Term rect_ref(Term f) {
  u32 top = 0u;
  rr_scope = NULL;
  rect_scan_ref(f, &top);
  rr_scope = (u32 *)calloc(top + 1u, sizeof(u32));
  rr_map   = (u32 *)calloc(top + 1u, sizeof(u32));
  rr_taken = (u8 *)calloc(top + 1u, 1u);
  rect_scan_ref(f, &top);
  rr_next = top + 1u;
  Term r = rect_go_ref(f);
  free(rr_scope);
  free(rr_map);
  free(rr_taken);
  rr_scope = NULL;
  return r;
}

static Term sk_rect_ref(Term f) {
  return sk_ref(rect_ref(f), 0u);
}

static Term or_cnf_ref(Term x, Term y) {
  if (term_tag(x) == TAG_CTR && term_ext(x) == FOL_LAB_AND) {
    Term a = or_cnf_ref(term_ctr_at(x, 0u), y);
    Term b = or_cnf_ref(term_ctr_at(x, 1u), y);
    return fol_mk_and(a, b);
  }
  if (term_tag(y) == TAG_CTR && term_ext(y) == FOL_LAB_AND) {
    Term a = or_cnf_ref(x, term_ctr_at(y, 0u));
    Term b = or_cnf_ref(x, term_ctr_at(y, 1u));
    return fol_mk_and(a, b);
  }
  return fol_mk_or(x, y);
}

static Term distribute_ref(Term f) {
  if (term_tag(f) != TAG_CTR) return f;
  u32 lab = term_ext(f);
  if (lab != FOL_LAB_AND && lab != FOL_LAB_OR) return f;
  Term a = distribute_ref(term_ctr_at(f, 0u));
  Term b = distribute_ref(term_ctr_at(f, 1u));
  return (lab == FOL_LAB_AND) ? fol_mk_and(a, b) : or_cnf_ref(a, b);
}

static void extract_or_ref(Term f, FolLit **lits, u32 *n, u32 *cap) {
  if (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_OR) {
    extract_or_ref(term_ctr_at(f, 0u), lits, n, cap);
    extract_or_ref(term_ctr_at(f, 1u), lits, n, cap);
    return;
  }
  FolLit lit;
  if (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_NOT) {
    lit.atom = term_ctr_at(f, 0u);
    lit.sign = 1u;
  } else {
    lit.atom = f;
    lit.sign = 0u;
  }
  fol_extract_lit(lits, n, cap, lit);
}

static void extract_and_ref(Term f, FolClause ***out, u32 *n, u32 *cap) {
  if (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_AND) {
    extract_and_ref(term_ctr_at(f, 0u), out, n, cap);
    extract_and_ref(term_ctr_at(f, 1u), out, n, cap);
    return;
  }
  FolLit *lits = NULL;
  u32 nl = 0u, capl = 0u;
  extract_or_ref(f, &lits, &nl, &capl);
  if (nl > FOL_WIDE_LITS) fol_append_wide(out, n, cap, lits, nl);
  else fol_push_lits(out, n, cap, lits, nl);
  free(lits);
}

static void collect_vars_ref(Term t, u32 *n) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    if (fol_var_stamped(id)) return;
    fol_vstamp_fit(id);
    g_fol_vstamp[id] = g_fol_vepoch;
    fol_sk_fit(&g_fol_ts_vars, &g_fol_ts_vars_cap, *n);
    g_fol_ts_vars[(*n)++] = t;
    return;
  }
  if (term_tag(t) != TAG_CTR) return;
  u32 nk = term_ctr_n(t);
  for (u32 i = 0; i < nk; i++) collect_vars_ref(term_ctr_at(t, i), n);
}

static FolLit tseitin_ref(Term f, FolClause ***out, u32 *n, u32 *cap) {
  if (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_NOT)
    return (FolLit){ .atom = term_ctr_at(f, 0u), .sign = 1u };
  if (term_tag(f) != TAG_CTR || !fol_is_connective(term_ext(f)))
    return (FolLit){ .atom = f, .sign = 0u };
  u32 lab = term_ext(f);
  FolLit b = tseitin_ref(term_ctr_at(f, 0u), out, n, cap);
  FolLit c = tseitin_ref(term_ctr_at(f, 1u), out, n, cap);
  u32 nv = 0u;
  fol_vepoch_next();
  collect_vars_ref(f, &nv);
  Term aux = fol_fresh_aux(g_fol_ts_vars, nv);
  FolLit na = { .atom = aux, .sign = 1u }, pa = { .atom = aux, .sign = 0u };
  FolLit nb = { .atom = b.atom, .sign = (u8)(b.sign ^ 1u) };
  FolLit nc = { .atom = c.atom, .sign = (u8)(c.sign ^ 1u) };
  if (lab == FOL_LAB_AND) {
    FolLit c1[2] = { na, b }, c2[2] = { na, c }, c3[3] = { nb, nc, pa };
    fol_tseitin_emit(out, n, cap, c1, 2);
    fol_tseitin_emit(out, n, cap, c2, 2);
    fol_tseitin_emit(out, n, cap, c3, 3);
  } else {
    FolLit c1[3] = { na, b, c }, c2[2] = { nb, pa }, c3[2] = { nc, pa };
    fol_tseitin_emit(out, n, cap, c1, 3);
    fol_tseitin_emit(out, n, cap, c2, 2);
    fol_tseitin_emit(out, n, cap, c3, 2);
  }
  return pa;
}

// Naive-distribution clause count, saturating (small formulas only).
static u32 est_ref(Term f) {
  if (term_tag(f) != TAG_CTR) return 1u;
  u32 lab = term_ext(f);
  if (lab != FOL_LAB_AND && lab != FOL_LAB_OR) return 1u;
  u64 a = est_ref(term_ctr_at(f, 0u)), b = est_ref(term_ctr_at(f, 1u));
  u64 r = (lab == FOL_LAB_AND) ? a + b : a * b;
  return (r > 100000u) ? 100000u : (u32)r;
}

// Structural equality over an explicit stack (the deep cases outgrow any
// recursive comparison).
static int teq(Term a, Term b) {
  static Term *st = NULL;
  static u32 cap = 0u;
  u32 n = 0u;
  if (cap == 0u) { cap = 1024u; st = (Term *)malloc(cap * sizeof(Term)); }
  st[n++] = a;
  st[n++] = b;
  while (n > 0u) {
    Term y = st[--n], x = st[--n];
    if (x == y) continue;
    if (term_tag(x) != TAG_CTR || term_tag(y) != TAG_CTR) return 0;
    u32 k = term_ctr_n(x);
    if (term_ext(x) != term_ext(y) || term_ctr_n(y) != k) return 0;
    if (n + 2u * k > cap) {
      while (n + 2u * k > cap) cap *= 2u;
      st = (Term *)realloc(st, cap * sizeof(Term));
    }
    for (u32 i = 0; i < k; i++) {
      st[n++] = term_ctr_at(x, i);
      st[n++] = term_ctr_at(y, i);
    }
  }
  return 1;
}

static int clauses_eq(FolClause **a, u32 na, FolClause **b, u32 nb) {
  if (na != nb) return 0;
  for (u32 c = 0; c < na; c++) {
    if (a[c]->n_lits != b[c]->n_lits) return 0;
    for (u32 i = 0; i < a[c]->n_lits; i++) {
      if (a[c]->lits[i].sign != b[c]->lits[i].sign) return 0;
      if (!teq(a[c]->lits[i].atom, b[c]->lits[i].atom)) return 0;
    }
  }
  return 1;
}

static void clauses_free(FolClause **cs, u32 n) {
  for (u32 c = 0; c < n; c++) fol_clause_free(cs[c]);
  free(cs);
}

// A random first-order formula over every connective, depth <= d, with
// variables drawn from ids [0, nv) (binders over the same id nest and
// shadow; LCG state *s).
static Term rand_fol(u32 *s, u32 d, u32 nv) {
  *s = *s * 1103515245u + 12345u;
  u32 r = (*s >> 16) % 11u;
  u32 x = (*s >> 8) % nv, y = (*s >> 24) % nv;
  if (d == 0u || r < 3u) {
    if (r == 0u) return pred1(P_P, v(x));
    if (r == 1u) return pred2(P_R, v(x), k(L_a + (y & 3u)));
    return pred2(P_R, v(x), v(y));
  }
  if (r == 3u) return fol_mk_not(rand_fol(s, d - 1u, nv));
  if (r == 9u) return fol_mk_all(v(x), rand_fol(s, d - 1u, nv));
  if (r == 10u) return fol_mk_ex(v(x), rand_fol(s, d - 1u, nv));
  Term a = rand_fol(s, d - 1u, nv);
  Term b = rand_fol(s, d - 1u, nv);
  if (r <= 5u) return fol_mk_and(a, b);
  if (r <= 7u) return fol_mk_or(a, b);
  return (r == 8u) ? fol_mk_imp(a, b) : fol_mk_iff(a, b);
}

// A random matrix under random quantifier blocks: 1..4 blocks of 1..6
// binders each (universal or existential per block), variables drawn
// from [0, nv) -- runs of existential binders, variables bound twice,
// existential binders over a universal's name (capture), all under
// narrow or wide universal scopes.
static Term rand_prefixed(u32 *s, u32 nv, u32 wide) {
  Term f = rand_fol(s, 4u, nv);
  *s = *s * 1103515245u + 12345u;
  u32 nb = 1u + (*s >> 16) % 4u;
  for (u32 b = 0; b < nb; b++) {
    *s = *s * 1103515245u + 12345u;
    u32 ex = (*s >> 16) & 1u, len = 1u + (*s >> 20) % 6u;
    for (u32 i = 0; i < len; i++) {
      *s = *s * 1103515245u + 12345u;
      Term x = v((*s >> 16) % nv);
      f = ex ? fol_mk_ex(x, f) : fol_mk_all(x, f);
    }
  }
  // The wide scope's universals overlap the matrix's variables (ids 3
  // up): some are mentioned, some rebound below, some neither.
  for (u32 i = wide; i-- > 0u;) f = fol_mk_all(v(3u + i), f);
  return f;
}

// A random NNF formula over P/Q literals of depth <= d (LCG state *s).
static Term rand_nnf(u32 *s, u32 d) {
  *s = *s * 1103515245u + 12345u;
  u32 r = (*s >> 16) & 7u;
  if (d == 0u || r < 2u) {
    Term a = pred1((r & 1u) ? P_P : P_Q, k(L_a + ((*s >> 20) & 3u)));
    return (r == 0u) ? fol_mk_not(a) : a;
  }
  Term x = rand_nnf(s, d - 1u);
  Term y = rand_nnf(s, d - 1u);
  return (r & 1u) ? fol_mk_and(x, y) : fol_mk_or(x, y);
}

typedef struct {
  u64 got[32];
  u32 n;
} VtGot;

static void vt_got_hit(void *ctx, const VtEnt *e) {
  VtGot *g = (VtGot *)ctx;
  if (g->n < 32u) {
    g->got[g->n++] = e->num;
  }
}

typedef struct {
  u8  live[512];
  u32 next;
} VtLeafOrder;

static void vt_check_live(void *ctx, const VtEnt *e) {
  VtLeafOrder *g = ctx;
  while (g->next < 512u && !g->live[g->next]) {
    g->next++;
  }
  CHECK_EQ(e->id, g->next);
  CHECK(e->num == e->id / 8u && e->lit == (e->id / 4u) % 2u &&
        e->age == e->id % 4u && e->sub == e->id % 3u);
  g->next++;
}

static void test_vtree_slot_reuse(void) {
  TEST_BEGIN("fol/vtree-only-arguments-need-slots");
  FolVt *vt = (FolVt *)calloc(1, sizeof(FolVt));
  VtTree tr = {VT_NONE, 0u};
  for (u32 i = 0u; i < 1024u; i++) {
    Term a = k(64u + i);
    fol_vt_insert_term(vt, &tr, a, (VtEnt){.num = i, .id = i});
  }
  CHECK_EQ(vt->n_slot, 0u);
  for (u32 i = 0u; i < 1024u; i++) {
    fol_vt_remove_term(vt, &tr, k(64u + i), i, i, 0u, 0u);
  }
  CHECK_EQ(tr.root, VT_NONE);
  Term keys[8];
  for (u32 i = 0u; i < 8u; i++) {
    keys[i] = pred2(P_R, pred1(L_f, k(64u + i)), pred1(L_f, k(72u - i)));
    fol_vt_insert_term(vt, &tr, keys[i], (VtEnt){.num = i, .id = i});
  }
  u32 slots = vt->n_slot;
  for (u32 pass = 0u; pass < 512u; pass++) {
    u32 i = pass % 8u;
    fol_vt_insert_term(vt, &tr, keys[i], (VtEnt){.num = 77u, .id = 77u});
    fol_vt_remove_term(vt, &tr, keys[i], 77u, 77u, 0u, 0u);
  }
  CHECK_EQ(vt->n_slot, slots);
  CHECK(!vt->mutation_failed);
  for (u32 i = 0u; i < 8u; i++) {
    VtGot one = {0};
    fol_vt_unify_term(vt, &tr, keys[i], vt_got_hit, &one);
    CHECK(one.n == 1u && one.got[0] == i);
  }
  u32 args = 0u;
  for (u32 i = 0u; i < vt->n_cell; i++) {
    args += vt->cell[i].n;
  }
  CHECK_EQ(vt->n_slot, args);
  fol_vt_free(vt);
}

static void test_vtree_leaf_retire(void) {
  TEST_BEGIN("fol/vtree-retire-large-batches");
  FolVt *vt = (FolVt *)calloc(1, sizeof(FolVt));
  VtTree tr = {VT_NONE, 0u};
  VtLeafOrder g = {0};
  Term fa = pred1(L_f, k(L_a));
  for (u32 phase = 0u; phase < 8u; phase++) {
    for (u32 i = 0u; i < 512u; i++) {
      u32 id = (i * 73u + phase) % 512u;
      u8 keep = phase == 7u ? 0u : !(phase & 1u) || id % (phase + 2u) == 1u;
      VtEnt e = {.num = id / 8u, .id = id, .lit = (id / 4u) % 2u,
                 .age = id % 4u, .sub = id % 3u};
      if (keep && !g.live[id]) {
        fol_vt_insert_term(vt, &tr, fa, e);
      } else if (!keep && g.live[id]) {
        // Removal falls back to the clause id when numbering changed.
        fol_vt_remove_term(vt, &tr, fa, i % 23u ? e.num : 901u, id, e.lit, e.sub);
      }
      g.live[id] = keep;
      if (i == 128u && phase) {
        g.next = 0u;
        fol_vt_unify_term(vt, &tr, fa, vt_check_live, &g);
        while (g.next < 512u && !g.live[g.next]) {
          g.next++;
        }
        CHECK_EQ(g.next, 512u);
      }
    }
    g.next = 0u;
    fol_vt_instances_term(vt, &tr, fa, vt_check_live, &g);
    while (g.next < 512u && !g.live[g.next]) {
      g.next++;
    }
    CHECK_EQ(g.next, 512u);
    CHECK(!vt->mutation_failed);
  }
  CHECK_EQ(tr.root, VT_NONE);
  fol_vt_insert_term(vt, &tr, fa, (VtEnt){.id = 4u, .num = 17u});
  VtGot one = {0};
  fol_vt_instances_term(vt, &tr, fa, vt_got_hit, &one);
  CHECK(one.n == 1u && one.got[0] == 17u);
  fol_vt_free(vt);
}

// Every coordinate takes one of four constants or a shared variable.
// Queries cross singleton chains, sorted branches and removed leaves.
static void test_vtree_instance_paths(void) {
  TEST_BEGIN("fol/vtree-instance-paths");
  FolVt *vt = (FolVt *)calloc(1, sizeof(FolVt));
  VtTree tr = {VT_NONE, 0u};
  u32 pair = 67u;
  Term a[] = {k(L_a), k(L_b), k(L_c), k(L_d), v(23)};
  Term keys[25];
  for (u32 i = 0; i < 25u; i++) {
    keys[i] = pred2(pair, pred1(L_f, a[i / 5u]), pred1(L_f, a[i % 5u]));
    fol_vt_insert_term(vt, &tr, keys[i], (VtEnt){.num = i, .id = i});
  }
  for (u32 round = 0; round < 2u; round++) {
    for (u32 q = 0; q < 27u; q++) {
      Term query = q < 25u ? keys[q] : pred2(pair, v(1), v(q == 25u ? 2 : 1));
      for (u32 rigid = 0; rigid < 2u; rigid++) {
        VtGot g = {0};
        if (rigid) {
          fol_vt_instances_term(vt, &tr, query, vt_got_hit, &g);
        } else {
          fol_vt_unify_term(vt, &tr, query, vt_got_hit, &g);
        }
        u32 want = 0u, count = 0u, got = 0u;
        for (u32 j = 0; j < g.n; j++) {
          if (g.got[j] < 25u) {
            got |= 1u << g.got[j];
          }
        }
        for (u32 i = 0; i < 25u; i++) {
          if (round && i % 3u == 1u) {
            continue;
          }
          u32 x = i / 5u, y = i % 5u;
          u32 u = q < 25u ? q / 5u : 4u, w = q < 25u ? q % 5u : 4u;
          int left  = x == u || u == 4u || (!rigid && x == 4u);
          int right = y == w || w == 4u || (!rigid && y == 4u);
          int repeat_key = i == 24u && u != w && u != 4u && w != 4u;
          int repeat_query = (q == 24u || q == 26u) && x != y && (rigid || (x != 4u && y != 4u));
          if (left && right && !repeat_key && !repeat_query) {
            want |= 1u << i;
            count++;
          }
        }
        CHECK_EQ(got, want);
        CHECK_EQ(g.n, count);
        CHECK_EQ(vt->n_trail, 0u);
        CHECK_EQ(vt->rigid, 0u);
      }
    }
    if (!round) {
      for (u32 i = 1u; i < 25u; i += 3u) {
        fol_vt_remove_term(vt, &tr, keys[i], i, i, 0u, 0u);
      }
    }
  }
  for (u32 i = 0; i < 25u; i++) {
    if (i % 3u != 1u) {
      fol_vt_remove_term(vt, &tr, keys[i], i, i, 0u, 0u);
    }
  }
  CHECK_EQ(tr.root, VT_NONE);
  for (u32 i = 0; i < 25u; i++) {
    fol_vt_insert_term(vt, &tr, keys[24u - i], (VtEnt){.num = i, .id = i});
  }
  VtGot g = {0};
  fol_vt_instances_term(vt, &tr, pred2(pair, v(1), v(1)), vt_got_hit, &g);
  CHECK_EQ(g.n, 5u);
  fol_vt_free(vt);
}

// The ordering record of a rule answers as thvm_kbo does on the built instances.
static void test_ordering_record(void) {
  TEST_BEGIN("fol/ordering-record");
  const u32 pair = 15u;
  static const u32 w1[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,2,2};
  static const u32 w0[16] = {1,1,1,1,1,1,1,1,1,1,1,1,0,1,3,3};
  static const u32 pr[16] = {0,1,2,3,4,5,6,7,8,9,10,11,15,12,13,14};
  const KboConfig orders[2] = {
    { .weights = w1, .precedence = pr, .n_labels = 16, .var_weight = 1u },
    { .weights = w0, .precedence = pr, .n_labels = 16, .var_weight = 1u },
  };
  Term x = v(0), y = v(1), a = k(L_a), b = k(L_b);
  Term p0 = v(128), p1 = v(129), p2 = v(130);
  Term rules[][2] = {
    {pred2(pair, p0, p1), pred2(pair, p1, p0)},
    {pred2(pair, p0, pred2(pair, p1, p2)), pred2(pair, p1, pred2(pair, p0, p2))},
    {pred2(pair, pred1(L_f, p0), p1), pred2(pair, p0, pred1(L_f, p1))},
    {pred2(pair, p0, p0), pred1(L_f, p1)},
    {pred2(pair, p0, p1), pred1(L_f, p0)},
    {pred1(L_f, p0), pred2(pair, p0, p0)},
    {pred2(pair, p0, p1), pred2(L_d, p1, p0)},
    {pred2(L_d, p0, p1), pred2(pair, p1, p0)},
    {pred1(L_f, p0), p0},
    {pred2(pair, p0, pred1(L_f, p1)), pred2(pair, pred1(L_f, p1), p0)},
    {pred2(pair, pred2(pair, p0, p1), p2), pred2(pair, p0, pred2(pair, p1, p2))},
    {pred2(pair, p0, pred2(pair, p0, p1)), pred2(pair, p1, pred1(L_f, p0))},
  };
  Term subjects[] = {
    x, y, a, b, pred1(L_f, a), pred1(L_f, x), pred2(pair, a, b), pred2(pair, x, y),
    pred2(pair, y, x), pred1(L_f, pred1(L_f, b)), pred2(L_d, x, x),
  };
  const u8  lhs_vars[] = {3u, 7u, 3u, 1u, 3u, 1u, 3u, 3u, 1u, 3u, 7u, 3u};
  const u32 n_rules    = sizeof rules / sizeof rules[0];
  const u32 n_subj     = sizeof subjects / sizeof subjects[0];
  u32 decided = 0u, wrong = 0u, fired = 0u;
  u64 allocated = 0u;
  for (u32 o = 0u; o < 2u; o++) {
    for (u32 r = 0u; r < n_rules; r++) {
      FolTod d = {0};
      fol_tod(&d, &orders[o], rules[r][0], rules[r][1]);
      CHECK(d.kind != FOL_TOD_UNBUILT);
      for (u32 i = 0u; i < n_subj * n_subj * n_subj; i++) {
        FolSubst sub = {{0}};
        // A match binds the variables of the left side only.
        sub.bindings[128] = subjects[i % n_subj];
        if (lhs_vars[r] & 2u) {
          sub.bindings[129] = subjects[(i / n_subj) % n_subj];
        }
        if (lhs_vars[r] & 4u) {
          sub.bindings[130] = subjects[i / (n_subj * n_subj)];
        }
        u64 top = CURRENT_CTX->heap_next;
        u8  got = fol_tod_gt(&d, rules[r][0], rules[r][1], &sub);
        allocated += CURRENT_CTX->heap_next - top;
        Term l = fol_subst_apply(rules[r][0], &sub);
        Term t = fol_subst_apply(rules[r][1], &sub);
        u8 ref = thvm_kbo(l, t, &orders[o]) == KBO_GT ? 1u : 0u;
        if (got != 2u) {
          decided++;
          wrong += (got != ref) ? 1u : 0u;
          fired += got;
        }
      }
    }
  }
  CHECK_EQ(wrong, 0u);
  CHECK_EQ(allocated, 0u);
  CHECK(fired > 1000u);
  CHECK(decided > 2u * (n_rules - 1u) * n_subj * n_subj * n_subj);
  // Commutativity never needs the built terms; a right side with its own variable never fires.
  FolTod d = {0};
  fol_tod(&d, &orders[0], rules[0][0], rules[0][1]);
  CHECK_EQ(d.kind, FOL_TOD_POLY);
  CHECK_EQ(d.n, 0u);
  CHECK_EQ(d.tie, FOL_TOD_TIE_ARGS);
  fol_tod(&d, &orders[0], rules[3][0], rules[3][1]);
  CHECK_EQ(d.kind, FOL_TOD_NEVER);
  fol_tod(&d, &orders[0], rules[5][0], rules[5][1]);
  CHECK_EQ(d.n, 1u);
  CHECK_EQ(d.coef[0], -1);
  fol_tod(&d, &orders[0], p0, pred1(L_f, p0));
  CHECK_EQ(d.kind, FOL_TOD_FULL);
  TEST_BEGIN("fol/ordering-record-kbo-applied");
  {
    // The left image shares a handle with the right pattern. Its p1 is
    // a subject variable, while p1 on the right is still to be replaced.
    Term shared = pred1(L_f, p1);
    Term lhs = pred2(pair, p0, shared);
    Term rhs = pred2(pair, shared, p0);
    FolSubst sub = {{0}};
    sub.bindings[128] = shared;
    sub.bindings[129] = pred1(L_f, a);
    for (u32 o = 0u; o < 2u; o++) {
      fol_tod(&d, &orders[o], lhs, rhs);
      u64 top = CURRENT_CTX->heap_next;
      CHECK_EQ(fol_tod_gt(&d, lhs, rhs, &sub), 0u);
      CHECK_EQ(CURRENT_CTX->heap_next, top);
      fol_tod(&d, &orders[o], rhs, lhs);
      CHECK_EQ(fol_tod_gt(&d, rhs, lhs, &sub), 0u);
      CHECK_EQ(CURRENT_CTX->heap_next, top);
      sub.bindings[129] = pred1(L_f, p1);
      CHECK_EQ(fol_tod_gt(&d, rhs, lhs, &sub), 1u);
      sub.bindings[129] = pred1(L_f, a);
    }
  }
  // Lexicographic path ordering: the diagram answers as thvm_lpo does, for every rule.
  static const u32 pa[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
  static const u32 pb[16] = {0,1,2,3,4,5,6,7,8,9,13,12,15,11,14,10};
  static const u32 pc[16] = {0,1,2,3,4,5,6,7,8,9,10,10,12,13,14,14};
  const LpoConfig paths[3] = {
    { .precedence = pa, .n_labels = 16, .total = 1u },
    { .precedence = pb, .n_labels = 16, .total = 1u },
    { .precedence = pc, .n_labels = 16, .total = 0u },
  };
  TEST_BEGIN("fol/term-partial-order");
  {
    FolTpoCtx order = {.lpo = &paths[0]};
    FolTpo po = {0};
    u8 rel = TPO_UNK;
    CHECK(!fol_tpo_get(&order, &po, p0, p1, &rel));
    CHECK(fol_tpo_set(&order, &po, p0, p1, TPO_GT));
    CHECK(fol_tpo_set(&order, &po, p1, p2, TPO_EQ));
    CHECK(fol_tpo_get(&order, &po, p0, p2, &rel) && rel == TPO_GT);
    CHECK(fol_tpo_get(&order, &po, p2, p0, &rel) && rel == TPO_LT);
    CHECK(fol_tpo_get(&order, &po, pred1(L_f, p0), p2, &rel) && rel == TPO_GT);
    CHECK(fol_tpo_get(&order, &po, p2, pred1(L_f, p0), &rel) && rel == TPO_LT);
    CHECK(!fol_tpo_set(&order, &po, p0, p2, TPO_NGE));
    CHECK(!order.stop);

    // A failed greater-or-equal test on open terms need not imply less.
    po = (FolTpo){0};
    CHECK(fol_tpo_set(&order, &po, p0, p1, TPO_NGE));
    CHECK(fol_tpo_get(&order, &po, p0, p1, &rel) && rel == TPO_INC);
    CHECK(!fol_tpo_get(&order, &po, p1, p0, &rel));
    CHECK(fol_tpo_set(&order, &po, p1, p2, TPO_LT));
    CHECK(fol_tpo_get(&order, &po, p0, p2, &rel) && rel == TPO_INC);
    CHECK(!fol_tpo_get(&order, &po, p2, p0, &rel));
    po = (FolTpo){0};
    for (u32 j = 1u; j < FOL_TPO_TERMS; j++) {
      CHECK(fol_tpo_set(&order, &po, v(j - 1u), v(j), TPO_EQ));
    }
    CHECK(!fol_tpo_set(&order, &po, v(0), v(FOL_TPO_TERMS), TPO_GT));
    CHECK(order.stop && po.n == FOL_TPO_TERMS);
  }
  TEST_BEGIN("fol/ordering-record-lpo-leaf");
  {
    FolSubst sub = {{0}};
    sub.bindings[128] = p1;
    sub.bindings[129] = pred1(L_f, x);
    sub.bindings[130] = a;
    Term rhs = pred2(pair, p0, pred1(L_f, p2));
    FolTodNode nodes[FOL_TOD_ROOT + 1u] = {0};
    FolTod d = {.kind = FOL_TOD_LPO, .nodes = nodes, .lpo = &paths[0], .root = FOL_TOD_ROOT};
    FolTodNode *leaf = &nodes[FOL_TOD_ROOT];
    *leaf = (FolTodNode){p0, rhs, FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO, FOL_TOD_LEAF, 0u};
    // An instantiated left variable cannot equal or exceed a compound.
    u64 before = HEAP_NEXT;
    CHECK_EQ(fol_tod_lpo_gt(&d, &sub), 0u);
    CHECK_EQ(HEAP_NEXT, before);

    // The bound image shares the raw handle on the other side. Only
    // occurrences in the rule are substituted, never inside the image.
    Term shared = pred1(L_f, p0);
    sub.bindings[128] = shared;
    *leaf = (FolTodNode){shared, p0, FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO, FOL_TOD_LEAF, 0u};
    before = HEAP_NEXT;
    CHECK_EQ(fol_tod_lpo_gt(&d, &sub), 1u);
    leaf->gt = FOL_TOD_NO;
    leaf->eq = FOL_TOD_YES;
    CHECK_EQ(fol_tod_lpo_gt(&d, &sub), 0u);
    CHECK_EQ(HEAP_NEXT, before);
    sub.bindings[128] = p1;
    *leaf = (FolTodNode){rhs, p0, FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO, FOL_TOD_LEAF, 0u};
    before = HEAP_NEXT;
    CHECK_EQ(fol_tod_lpo_gt(&d, &sub), 1u);
    CHECK_EQ(HEAP_NEXT, before);
    *leaf = (FolTodNode){rhs, x, FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO, FOL_TOD_LEAF, 0u};
    CHECK_EQ(fol_tod_lpo_gt(&d, &sub), 0u);

    Term args[] = {x, y, a, b, p0, p1, p2, rhs, pred1(L_f, a), pred1(L_f, x),
                   pred1(L_f, p0), pred2(pair, x, p1), v(FOL_MAX_VAR)};
    const u32 n = sizeof args / sizeof args[0];
    for (u32 o = 0u; o < 3u; o++) {
      d.lpo = &paths[o];
      for (u32 i = 0u; i < n; i++) {
        for (u32 j = 0u; j < n; j++) {
          Term l = fol_subst_apply(args[i], &sub), r = fol_subst_apply(args[j], &sub);
          LpoCmp ref = thvm_lpo(l, r, d.lpo);
          *leaf = (FolTodNode){args[i], args[j], FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO, FOL_TOD_LEAF, 0u};
          CHECK_EQ(fol_tod_lpo_gt(&d, &sub), ref == LPO_GT);
          leaf->gt = FOL_TOD_NO;
          leaf->eq = FOL_TOD_YES;
          CHECK_EQ(fol_tod_lpo_gt(&d, &sub), ref == LPO_EQ);
        }
      }
    }
  }

  TEST_BEGIN("fol/ordering-record-lpo-branches");
  {
    FolSubst sub = {{0}};
    FolTod g = {0};
    sub.bindings[128] = x;
    sub.bindings[129] = y;
    fol_tod_lpo(&g, &paths[0], pred1(L_f, p0), p0);
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 1u);
    CHECK_EQ(g.root, FOL_TOD_YES);
    fol_tod_lpo(&g, &paths[0], p0, pred1(L_f, p0));
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 0u);
    CHECK_EQ(g.root, FOL_TOD_NO);

    // Two incoming edges can share the same expansion. Crossing one
    // must not change the result of the other.
    fol_tod_lpo(&g, &paths[0], p0, p1);
    u16 always = fol_tod_node(&g, pred1(L_f, p0), p0, FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO);
    g.nodes[g.root].gt = g.nodes[g.root].eq = always;
    sub.bindings[128] = pred1(L_f, y);
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 1u);
    CHECK_EQ(g.nodes[g.root].gt, FOL_TOD_YES);
    sub.bindings[128] = y;
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 1u);
    CHECK_EQ(g.nodes[g.root].eq, FOL_TOD_YES);
    sub.bindings[128] = x;
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 0u);
    free(g.nodes);
  }
  TEST_BEGIN("fol/ordering-record-lpo-path");
  {
    FolSubst sub = {{0}};
    FolTod g = {0};
    Term lhs = pred2(pair, p0, p0);
    Term rhs = pred2(pair, p1, p1);
    fol_tod_lpo(&g, &paths[0], lhs, rhs);
    // x > y implies pair(x,x) > y. Equal first arguments imply
    // equal second arguments. Incomparable variables take neither exit.
    sub.bindings[128] = pred1(L_f, y);
    sub.bindings[129] = y;
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 1u);
    CHECK(g.root > FOL_TOD_YES);
    CHECK_EQ(g.nodes[g.root].gt, FOL_TOD_YES);
    sub.bindings[128] = y;
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 0u);
    CHECK_EQ(g.nodes[g.root].eq, FOL_TOD_NO);
    sub.bindings[128] = x;
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 0u);
    CHECK_EQ(g.nodes[g.root].nge, FOL_TOD_NO);
    sub.bindings[128] = pred1(L_f, y);
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 1u);

    // Reaching the third pair in lexicographic order means x = y = z.
    lhs = term_new_ctr(pair, (Term[]){p0, p1, p0}, 3u);
    rhs = term_new_ctr(pair, (Term[]){p1, p2, p2}, 3u);
    fol_tod_lpo(&g, &paths[0], lhs, rhs);
    sub.bindings[128] = sub.bindings[129] = sub.bindings[130] = a;
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 0u);
    u16 second = g.nodes[g.root].eq;
    CHECK(second > FOL_TOD_YES);
    CHECK_EQ(g.nodes[second].eq, FOL_TOD_NO);
    sub.bindings[128] = sub.bindings[129] = pred1(L_f, a);
    CHECK_EQ(fol_tod_lpo_gt(&g, &sub), 1u);
    free(g.nodes);
  }
  TEST_BEGIN("fol/ordering-record-lpo-expanded");
  Term more[][2] = {
    {pred2(pair, pred2(pair, p1, p0), p2),
     pred2(pair, p0, pred2(pair, pred2(pair, p0, pred2(pair, p1, pred2(pair, p1, p1))), pred2(pair, p0, p2)))},
    {pred2(L_d, p0, p1), pred2(pair, pred2(L_d, p1, p0), pred2(pair, pred2(L_d, p1, p0), pred2(L_d, p1, p0)))},
    {pred2(pair, pred2(L_d, p0, p1), pred2(L_d, p0, p1)), pred2(pair, pred2(L_d, p1, p0), pred2(L_d, p1, p0))},
  };
  const u32 n_more = sizeof more / sizeof more[0];
  u32 lpo_wrong = 0u, lpo_fired = 0u, lpo_open = 0u;
  for (u32 o = 0u; o < 3u; o++) {
    for (u32 r = 0u; r < n_rules + n_more; r++) {
      Term lhs  = r < n_rules ? rules[r][0] : more[r - n_rules][0];
      Term rhs  = r < n_rules ? rules[r][1] : more[r - n_rules][1];
      u8   vars = r < n_rules ? lhs_vars[r] : (r == n_rules ? 7u : 3u);
      FolTod g  = {0};
      fol_tod_lpo(&g, &paths[o], lhs, rhs);
      CHECK_EQ(g.kind, FOL_TOD_LPO);
      for (u32 i = 0u; i < n_subj * n_subj * n_subj; i++) {
        FolSubst sub = {{0}};
        sub.bindings[128] = subjects[i % n_subj];
        if (vars & 2u) {
          sub.bindings[129] = subjects[(i / n_subj) % n_subj];
        }
        if (vars & 4u) {
          sub.bindings[130] = subjects[i / (n_subj * n_subj)];
        }
        u8 got = fol_tod_lpo_gt(&g, &sub);
        u8 ref = thvm_lpo(fol_subst_apply(lhs, &sub), fol_subst_apply(rhs, &sub), &paths[o]) == LPO_GT
                     ? 1u : 0u;
        lpo_open  += (got == 2u) ? 1u : 0u;
        lpo_wrong += (got != ref) ? 1u : 0u;
        lpo_fired += ref;
      }
      CHECK(g.n_nodes <= FOL_TOD_NODES);
      free(g.nodes);
    }
  }
  CHECK_EQ(lpo_wrong, 0u);
  CHECK_EQ(lpo_open, 0u);
  CHECK(lpo_fired > 1000u);
}

// --- differential tests of the clause tree, wide subsumption and the solver

static u64 g_rnd = 88172645463325252ull;
static u32 rnd(u32 n) {
  g_rnd ^= g_rnd << 13;
  g_rnd ^= g_rnd >> 7;
  g_rnd ^= g_rnd << 17;
  return (u32)((g_rnd >> 20) % n);
}

static Term rnd_term(u32 vars, u32 depth) {
  u32 r = rnd(depth != 0u ? 6u : 4u);
  return r < 2u && vars != 0u ? v(rnd(vars)) : r < 4u ? k(rnd(2u) ? L_a : L_b)
                                                     : pred1(L_f, rnd_term(vars, depth - 1u));
}

static FolClause *rnd_clause(u32 n, u32 vars) {
  FolClause *c = fol_clause_new(n);
  for (u32 i = 0u; i < n; i++) {
    u32  r = rnd(6u);
    Term a = r < 2u ? pred1(P_P, rnd_term(vars, 1u))
           : r < 4u ? pred2(P_R, rnd_term(vars, 1u), rnd_term(vars, 1u))
                    : pred2(FOL_LAB_EQ, rnd_term(vars, 1u), rnd_term(vars, 1u));
    c->lits[i] = (FolLit){a, (u8)rnd(2u)};
  }
  fol_clause_dedup(c);
  return c;
}

// Two sorts: a, b and the variables below 2 of the first, c, d(_) and the
// variables from 2 on of the second.
enum { SORT_EQ = 5u, SORT_GUARD = 7u };

static Term rnd_sorted_term(u32 sort) {
  if (rnd(5u) < 2u) {
    return v(2u * sort + rnd(2u));
  }
  return sort == 0u ? k(rnd(2u) ? L_a : L_b) : rnd(3u) == 0u ? k(L_c) : pred1(L_d, rnd_sorted_term(0u));
}

static FolClause *rnd_sorted_clause(u32 n) {
  FolClause *c = fol_clause_new(n);
  for (u32 i = 0u; i < n; i++) {
    u32  r = rnd(8u), sort = r % 2u;
    Term a = r < 2u   ? pred1(sort ? P_Q : P_P, rnd_sorted_term(sort))
             : r < 4u ? pred2(P_R, rnd_sorted_term(0u), rnd_sorted_term(1u))
                      : pred2(SORT_EQ + sort, rnd_sorted_term(sort), rnd_sorted_term(sort));
    c->lits[i] = (FolLit){a, (u8)rnd(2u)};
  }
  fol_clause_dedup(c);
  return c;
}

static u32 term_vars(Term t) {
  if (term_tag(t) == TAG_FVR) {
    return 1u << term_ext(t);
  }
  u32 vars = 0u;
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    vars |= term_vars(term_ctr_at(t, i));
  }
  return vars;
}

// The clause over one sort: a guard for each variable, one equality.
static FolClause *guard_sorts(const FolClause *c) {
  u32 vars = 0u, n = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    vars |= term_vars(c->lits[i].atom);
  }
  FolClause *g = fol_clause_new(c->n_lits + (u32)__builtin_popcount(vars));
  for (u32 x = 0u; x < 4u; x++) {
    if (vars >> x & 1u) {
      g->lits[n++] = (FolLit){pred1(SORT_GUARD + x / 2u, v(x)), 1u};
    }
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    u32  l = term_ext(a);
    if (l == SORT_EQ || l == SORT_EQ + 1u) {
      a = pred2(FOL_LAB_EQ, term_ctr_at(a, 0u), term_ctr_at(a, 1u));
    }
    g->lits[n++] = (FolLit){a, c->lits[i].sign};
  }
  return g;
}

// A saturated set of sorted clauses has a model: the same clauses with
// guards in place of the sorts are never refuted.
static void test_sorted_saturation(void) {
  TEST_BEGIN("fol/sorted-saturation-has-a-model");
  static const u32 weights[16] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
  static const u32 prec[16]    = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 13, 12, 11, 14, 10, 15};
  const KboConfig  order       = {.weights = weights, .precedence = prec, .n_labels = 16, .var_weight = 1u};
  const u8 selections[] = {CNF_SELECT_NONE, CNF_SELECT_VAMP_10, CNF_SELECT_LOOKAHEAD_11, CNF_SELECT_VAMP_1};
  enum { INPUTS = 7u, FACTS = 4u };
  u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi, wrong = 0u, sat = 0u, unsat = 0u, small = 0u, vlit = 0u;
  for (u32 round = 0u; round < 600u; round++) {
    FolClause *c[INPUTS];
    for (u32 i = 0u; i < INPUTS; i++) {
      c[i] = rnd_sorted_clause(1u + rnd(3u));
    }
    AtpStatus r[2];
    u32       form = rnd(1u << 11);
    for (u32 sorted = 0u; sorted < 2u; sorted++) {
      fol_set_tyeq_range(sorted ? SORT_EQ : 0u, sorted ? SORT_EQ + 2u : 0u);
      for (u32 l = L_a; sorted && l <= L_d; l++) {
        fol_set_head_sort(l, l == L_a || l == L_b ? SORT_EQ : SORT_EQ + 1u);
      }
      CnfState *s = cnf_init(100);
      cnf_set_kbo(s, &order);
      cnf_set_sup(s, 1u);
      if (sorted) {
        cnf_set_vgen(s, form & 1u);
        cnf_set_discount(s, form >> 1 & 1u);
        cnf_set_fsr(s, form >> 2 & 1u);
        cnf_set_bsr(s, form >> 3 & 1u);
        cnf_set_fd(s, form >> 4 & 1u ? 2u : 0u);
        cnf_set_select(s, selections[form >> 5 & 3u]);
        cnf_set_avatar(s, form >> 7 & 1u);
        if (form >> 7 & form >> 8 & 1u) {
          cnf_set_sac(s, form >> 9 & 1u);
          cnf_set_vavatar(s, "1");
          s->vav_queue = s->vav_fsr = (u8)(form & 1u);
        }
        cnf_set_vq(s, form >> 10 & 1u);
      } else {
        Term fact[] = {pred1(SORT_GUARD, k(L_a)), pred1(SORT_GUARD, k(L_b)), pred1(SORT_GUARD + 1u, k(L_c)),
                       pred1(SORT_GUARD + 1u, pred1(L_d, v(0)))};
        for (u32 i = 0u; i < FACTS; i++) {
          cnf_add_clause(s, ar_clause(1u, &fact[i], (u8[]){0u}));
        }
      }
      for (u32 i = 0u; i < INPUTS; i++) {
        cnf_add_clause(s, sorted ? cnf_clause_copy(c[i]) : guard_sorts(c[i]));
      }
      r[sorted] = cnf_run(s);
      if (r[sorted] == ATP_QUEUE_EMPTY && !cnf_saturation_complete(s)) {
        r[sorted] = ATP_ABORTED;
      }
      cnf_free(s);
    }
    wrong += (r[0] == ATP_PROVED && r[1] == ATP_QUEUE_EMPTY) || (r[0] == ATP_QUEUE_EMPTY && r[1] == ATP_PROVED);
    sat   += r[0] == ATP_QUEUE_EMPTY && r[1] == ATP_QUEUE_EMPTY;
    unsat += r[0] == ATP_PROVED && r[1] == ATP_PROVED;
    vlit  += (form >> 10 & 1u) && r[1] == ATP_QUEUE_EMPTY;
    for (u32 i = 0u; i < INPUTS; i++) {
      const FolLit *l = c[i]->lits;
      small += r[1] == ATP_QUEUE_EMPTY && c[i]->n_lits == 1u && l->sign == 0u && term_ext(l->atom) == SORT_EQ &&
               (term_tag(term_ctr_at(l->atom, 0u)) == TAG_FVR) != (term_tag(term_ctr_at(l->atom, 1u)) == TAG_FVR);
      fol_clause_free(c[i]);
    }
  }
  CHECK_EQ(wrong, 0u);
  CHECK(sat > 40u && unsat > 40u && small > 4u && vlit > 20u);
  fol_set_tyeq_range(lo, hi);
}

// The clause tree returns the stored clauses that subsume a query or cut one
// of its literals, each once.  One that does both may come as either.
static void test_clause_tree(void) {
  TEST_BEGIN("fol/clause-tree-matches-pairwise-subsumption");
  enum { STORED = 24 };
  u32 wrong = 0u, missed = 0u, found = 0u, cuts = 0u;
  g_fol_eq_sym++;
  for (u32 round = 0u; round < 60u; round++) {
    FolCc     *x = fol_cc_new();
    FolClause *c[STORED];
    u8         in[STORED];
    for (u32 i = 0u; i < STORED; i++) {
      u32 lit[6] = {0u, 1u, 2u, 3u, 4u, 5u};
      c[i]  = rnd_clause(1u + rnd(round % 2u ? 6u : 3u), 3u);
      in[i] = fol_cc_insert(x, c[i]->lits, lit, c[i]->n_lits, i);
      CHECK(in[i]);
    }
    for (u32 q = 0u; q < 40u; q++) {
      if (q >= 20u && q < 20u + STORED / 2u) {
        fol_cc_remove(x, q - 20u);
        in[q - 20u] = 0u;
      }
      FolClause *t = rnd_clause(2u + rnd(round % 2u ? 9u : 4u), rnd(2u) * 2u);
      FolLit     frozen[12];
      fol_freeze_lits(t, frozen);
      u8  got[STORED] = {0u}, any = 0u;
      u32 at;
      if (fol_cc_begin(x, t->lits, t->n_lits, 1u)) {
        for (u32 id = fol_cc_next(x, &at); id != CT_NONE; id = fol_cc_next(x, &at)) {
          any = 1u;
          wrong += got[id];
          got[id] = 1u;
          if (at == CT_NONE) {
            wrong += !in[id] || !fol_subsumes(c[id], t);
            found++;
          } else {
            FolLit was = frozen[at];
            frozen[at].sign ^= 1u;
            wrong += !in[id] || !fol_subsumes_frozen(c[id], frozen, t->n_lits);
            frozen[at] = was;
            cuts++;
          }
        }
      }
      u8 expected = 0u;
      for (u32 i = 0u; i < STORED; i++) {
        u8 s = in[i] && fol_subsumes(c[i], t);
        missed += s && !got[i];
        expected |= s || (in[i] && fol_subresolve_pivot(c[i], frozen, t->n_lits,
                                                        fol_clause_nvars(c[i])) != FOL_MAX_LITS);
      }
      missed += expected && !any;
      fol_clause_free(t);
    }
    for (u32 i = 0u; i < STORED; i++) {
      fol_clause_free(c[i]);
    }
    fol_cc_free(x);
  }
  g_fol_eq_sym--;
  CHECK_EQ(wrong, 0u);
  CHECK_EQ(missed, 0u);
  CHECK(found > 100u && cuts > 100u);
}

// Under cts=off the substitution trees answer with a stored clause that
// subsumes the query if there is one, else with one that cuts a literal.
static void test_subsumption_trees(const KboConfig *order) {
  TEST_BEGIN("fol/subsumption-trees-match-pairwise-subsumption");
  enum { STORED = 24 };
  u32 wrong = 0u, found = 0u, cuts = 0u, none = 0u;
  for (u32 round = 0u; round < 60u; round++) {
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, order);
    cnf_set_avatar(s, 0u);
    cnf_set_vgen(s, 1u);
    s->cts_off = s->fsr = 1u;
    u8 in[STORED];
    for (u32 i = 0u; i < STORED; i++) {
      FolClause *c = rnd_clause(1u + rnd(3u), 3u);
      in[i] = 0u;
      if (cnf_add_clause(s, c) == (i32)s->n - 1 && s->n - 1u < STORED) {
        in[s->n - 1u] = 1u;
        cnf_vg_fs_index(s, s->vgen, s->n - 1u, 1u);
      }
    }
    for (u32 q = 0u; q < 40u; q++) {
      if (q >= 20u && q < 20u + STORED / 2u && in[q - 20u]) {
        cnf_vg_fs_index(s, s->vgen, q - 20u, 0u);
        in[q - 20u] = 0u;
      }
      FolClause *t = rnd_clause(2u + rnd(4u), rnd(2u) * 2u);
      u32 cut, by = cnf_fs_seek(s, t, 0u, 0u, &cut);
      u8  sub = 0u, cuttable = 0u;
      for (u32 i = 0u; i < STORED; i++) {
        sub |= in[i] && fol_subsumes(s->clauses[i], t);
        cuttable |= in[i] && fol_subresolve_pivot(s->clauses[i], t->lits, t->n_lits,
                                                  fol_clause_nvars(s->clauses[i])) != FOL_MAX_LITS;
      }
      if (by == FOL_NO_PARENT) {
        wrong += sub || cuttable;
        none++;
      } else if (cut == FOL_MAX_LITS) {
        wrong += !in[by] || !fol_subsumes(s->clauses[by], t);
        found++;
      } else {
        t->lits[cut].sign ^= 1u;
        wrong += sub || !in[by] || !fol_subsumes(s->clauses[by], t);
        cuts++;
      }
      fol_clause_free(t);
    }
    cnf_free(s);
  }
  CHECK_EQ(wrong, 0u);
  CHECK(found > 100u && cuts > 100u && none > 50u);
}

// The backward index finds every stored clause that a new one subsumes or
// shortens, each once.
static void test_backward_trees(const KboConfig *order) {
  TEST_BEGIN("fol/backward-trees-match-pairwise-subsumption");
  enum { STORED = 24 };
  u32 wrong = 0u, found = 0u, cuts = 0u;
  for (u32 round = 0u; round < 400u; round++) {
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, order);
    cnf_set_avatar(s, 0u);
    cnf_set_vgen(s, 1u);
    s->bsr = 1u + round % 2u;
    for (u32 i = 0u; i < STORED; i++) {
      cnf_add_clause(s, rnd_clause(1u + rnd(4u), rnd(2u) * 3u));
    }
    for (u32 i = 0u; i < s->n; i++) {
      cnf_vg_bs_index(s, s->vgen, i, 1u);
    }
    for (u32 i = 0u; i < s->n; i += 5u) {
      cnf_vg_bs_index(s, s->vgen, i, 0u);
    }
    u32 old = s->n;
    if (cnf_add_clause(s, rnd_clause(1u + rnd(2u), 3u)) != (i32)old) {
      cnf_free(s);
      continue;
    }
    const FolClause *c = s->clauses[old];
    cnf_bs_collect(s, old);
    for (u32 i = 0u; i < old; i++) {
      const FolClause *t = s->clauses[i];
      u8  in = i % 5u != 0u, sub = in && fol_subsumes(c, t), seen = 0u;
      u8  sr = in && !sub && (s->bsr == 1u || c->n_lits == 1u) &&
               fol_subresolve_pivot(c, t->lits, t->n_lits, fol_clause_nvars(c)) != FOL_MAX_LITS;
      for (u32 k = 0u; k < s->vgen->n_bs; k++) {
        CnfBsHit h = s->vgen->bs_hit[k];
        if (h.id != i) {
          continue;
        }
        wrong += seen || (h.cut == FOL_MAX_LITS ? !sub : !sr);
        if (h.cut != FOL_MAX_LITS) {
          t->lits[h.cut].sign ^= 1u;
          wrong += !fol_subsumes(c, t);
          t->lits[h.cut].sign ^= 1u;
        }
        seen = 1u;
      }
      wrong += seen != (sub || sr);
      found += sub;
      cuts  += sr;
    }
    cnf_free(s);
  }
  CHECK_EQ(wrong, 0u);
  CHECK(found > 100u && cuts > 100u);
}

// The search over sets of more than 64 literals agrees with the one over
// words, on clauses both can read and with the rest of a wide clause added.
static void test_wide_subsumption(void) {
  TEST_BEGIN("fol/wide-subsumption-matches-narrow");
  u32 limit = g_fol_lit_limit, differ = 0u, yes = 0u, cut = 0u;
  g_fol_lit_limit = 200u;
  for (u32 round = 0u; round < 4000u; round++) {
    FolClause *a = rnd_clause(1u + rnd(3u), 3u), *b = rnd_clause(2u + rnd(5u), 0u);
    FolLit     wide[100];
    u32        n = b->n_lits, nv = fol_clause_nvars(a), at = 0u;
    for (u32 i = 0u; i < 100u; i++) {
      wide[i] = i % 10u == 3u && at < n ? b->lits[at++]
                                        : (FolLit){pred2(P_Q, ar_num((int)(i % 50u)), k(L_c)), (u8)(i & 1u)};
    }
    u8 s = fol_subsumes_frozen_nv(a, b->lits, n, nv);
    differ += s != fol_subsumes_wide(a, b->lits, n, nv);
    differ += s != fol_subsumes_frozen_nv(a, wide, 100u, nv);
    u8 r = fol_subresolve_pivot(a, b->lits, n, nv) != FOL_MAX_LITS;
    differ += r != (fol_subresolve_wide(a, b->lits, n, nv) != FOL_MAX_LITS);
    differ += r != (fol_subresolve_pivot(a, wide, 100u, nv) != FOL_MAX_LITS);
    yes += s;
    cut += r;
    fol_clause_free(a);
    fol_clause_free(b);
  }
  g_fol_lit_limit = limit;
  CHECK_EQ(differ, 0u);
  CHECK(yes > 100u && cut > 100u);
}

// Literals i.. of a onto distinct ones of b, tried in every way.
static u8 subsumes_plainly(const FolClause *a, const FolClause *b, u32 i, u32 used, FolSubst subst) {
  if (i == a->n_lits) {
    return 1u;
  }
  for (u32 j = 0u; j < b->n_lits; j++) {
    if ((used >> j & 1u) || a->lits[i].sign != b->lits[j].sign ||
        !fol_same_head(a->lits[i].atom, b->lits[j].atom)) {
      continue;
    }
    for (u8 swap = 0u; swap <= fol_eq_swappable(a->lits[i].atom, b->lits[j].atom); swap++) {
      FolSubst next = subst;
      if (fol_match_atom(a->lits[i].atom, b->lits[j].atom, &next, swap) &&
          subsumes_plainly(a, b, i + 1u, used | 1u << j, next)) {
        return 1u;
      }
    }
  }
  return 0u;
}

static void test_crowded_subsumption(void) {
  TEST_BEGIN("fol/subsumption-matches-every-assignment");
  u32 differ = 0u, yes = 0u;
  for (u32 round = 0u; round < 6000u; round++) {
    FolClause *a = rnd_clause(2u + rnd(4u), 3u), *b = rnd_clause(4u + rnd(4u), 0u);
    for (u32 i = 0u; i < a->n_lits; i++) {
      a->lits[i].sign = rnd(8u) == 0u;
    }
    for (u32 i = 0u; i < b->n_lits; i++) {
      b->lits[i].sign = rnd(8u) == 0u;
    }
    FolSubst none = {{0}};
    u8       s = subsumes_plainly(a, b, 0u, 0u, none);
    differ += s != fol_subsumes_frozen_nv(a, b->lits, b->n_lits, fol_clause_nvars(a));
    differ += s != fol_subsumes_wide(a, b->lits, b->n_lits, fol_clause_nvars(a));
    yes += s;
    fol_clause_free(a);
    fol_clause_free(b);
  }
  CHECK_EQ(differ, 0u);
  CHECK(yes > 100u);
  printf("  %u of 6000 subsume\n", yes);
  // 20 literals R(a,X) for 19 or 20 places: no arrangement needs a try.
  TEST_BEGIN("fol/subsumption-counts-the-places");
  u32 limit = g_fol_lit_limit;
  g_fol_lit_limit = 200u;
  for (u32 wide = 0u; wide < 2u; wide++) {
    for (u32 places = 19u; places < 21u; places++) {
      FolLit a[22], b[100];
      u32    n = wide ? 100u : 40u;
      for (u32 i = 0u; i < 20u; i++) {
        a[i] = (FolLit){pred2(P_R, k(L_a), v(i)), 1u};
      }
      a[20] = (FolLit){pred2(P_Q, v(20u), v(21u)), 0u};
      a[21] = (FolLit){pred2(P_Q, v(21u), v(22u)), 0u};
      for (u32 i = 0u; i < n; i++) {
        b[i] = i < places ? (FolLit){pred2(P_R, k(L_a), ar_num((int)i)), 1u}
                          : (FolLit){pred2(P_Q, ar_num((int)i), ar_num((int)i + 1)), 0u};
      }
      FolClause c = {.lits = a, .n_lits = 22u};
      CHECK_EQ(fol_subsumes_frozen_nv(&c, b, n, 23u), places == 20u);
      b[places - 1u].sign = 0u;
      CHECK_EQ(fol_subresolve_pivot(&c, b, n, 23u), places == 20u ? 19u : FOL_MAX_LITS);
    }
  }
  g_fol_lit_limit = limit;
}

// The literals of a split part in the order of Vampire's union-find: the
// first, and each later one right behind the one it was joined to.
static void test_component_order(void) {
  TEST_BEGIN("fol/component-order");
  u8 of[4], order[4];
  FolLit joined[3] = {{pred2(P_R, v(0), v(1)), 0u}, {pred1(P_P, v(0)), 0u}, {pred1(P_P, v(1)), 1u}};
  FolClause c = {.lits = joined, .n_lits = 3u};
  CHECK_EQ(fol_components(&c, of, order), 1u);
  CHECK(order[0] == 0u && order[1] == 2u && order[2] == 1u);
  FolLit two[4] = {{pred1(P_P, v(100)), 0u}, {pred1(P_P, v(200)), 1u},
                   {pred2(P_R, v(100), k(L_a)), 0u}, {pred2(P_R, v(200), k(L_a)), 0u}};
  c = (FolClause){.lits = two, .n_lits = 4u};
  CHECK_EQ(fol_components(&c, of, order), 2u);
  CHECK(of[0] == 0u && of[1] == 1u && of[2] == 0u && of[3] == 1u);
  CHECK(order[0] == 0u && order[1] == 2u && order[2] == 1u && order[3] == 3u);
}

// A renamed and shuffled clause has the name of the original; binding one
// variable to another, or a changed sign, gives another clause.
static void test_component_variants(void) {
  TEST_BEGIN("fol/component-variants");
  u32 wrong = 0u, bound = 0u;
  for (u32 round = 0u; round < 2000u; round++) {
    FolClause *a = rnd_clause(1u + rnd(4u), 3u), *b = fol_clause_new(a->n_lits), *d = fol_clause_new(a->n_lits);
    FolSubst turn = {0}, join = {0};
    u32 shift = rnd(3u), at = rnd(a->n_lits), nv = fol_clause_nvars(a);
    for (u32 i = 0u; i < nv; i++) {
      turn.bindings[i] = v(40u + (i + shift) % nv);
    }
    join.bindings[0] = v(1u);
    u64 had = 0u, has = 0u;
    u8  over = 0u;
    for (u32 i = 0u; i < a->n_lits; i++) {
      FolLit l = a->lits[(i + at) % a->n_lits];
      b->lits[i] = (FolLit){fol_subst_apply(l.atom, &turn), l.sign};
      d->lits[i] = (FolLit){fol_subst_apply(a->lits[i].atom, &join), a->lits[i].sign};
      fol_term_varmask(a->lits[i].atom, &had, &over);
      fol_term_varmask(d->lits[i].atom, &has, &over);
    }
    wrong += !cnf_comp_eq(a, b) || !cnf_comp_eq(b, a) || cnf_comp_hash(a) != cnf_comp_hash(b);
    if (__builtin_popcountll(had) != __builtin_popcountll(has)) {
      bound++;
      wrong += cnf_comp_eq(a, d) || cnf_comp_eq(d, a);
    }
    b->lits[0].sign ^= 1u;
    wrong += a->n_lits == 1u && cnf_comp_eq(a, b);
    fol_clause_free(a);
    fol_clause_free(b);
    fol_clause_free(d);
  }
  CHECK_EQ(wrong, 0u);
  CHECK(bound > 100u);
}

typedef struct { int k[3], xy, c; u8 op, sign; } SmtRow;

static int smt_row_holds(const SmtRow *r, const int *x) {
  int l = r->k[0] * x[0] + r->k[1] * x[1] + r->k[2] * x[2] + r->xy * x[0] * x[1];
  return (r->op ? l < r->c : l == r->c) != (r->sign != 0u);
}

// Random comparisons over three integers.  With bounds on them among the
// literals enumeration gives the answer; without, a refutation has no model.
static void test_smt_check(void) {
  TEST_BEGIN("fol/smt-check-matches-enumeration");
  ar_setup();
  for (int i = -7; i <= 7; i++) {
    fol_arith_num(ar_lab(i), &(FolArNum){FOL_AR_INT, i, 1});
  }
  Term x[3] = {k(L_a), k(L_b), k(L_c)};
  u32  wrong = 0u, open = 0u, refuted = 0u, consistent = 0u, nonlinear = 0u;
  for (u32 round = 0u; round < 3000u; round++) {
    SmtRow row[5];
    FolLit lits[11];
    u32    keys[11], n = 2u + rnd(4u), m = n, products = 0u;
    for (u32 i = 0u; i < n; i++) {
      SmtRow *r = &row[i];
      *r = (SmtRow){.c = (int)rnd(7u) - 3, .op = rnd(4u) != 0u, .sign = (u8)rnd(2u)};
      Term sum = ar_num(0);
      for (u32 j = 0u; j < 3u; j++) {
        r->k[j] = (int)rnd(5u) - 2;
        sum = r->k[j] != 0 ? ar_sum(sum, ar_prod(ar_num(r->k[j]), x[j])) : sum;
      }
      if (rnd(5u) == 0u) {
        r->xy = rnd(2u) ? 1 : -1;
        sum = ar_sum(sum, ar_prod(ar_num(r->xy), ar_prod(x[0], x[1])));
        products++;
      }
      lits[i] = (FolLit){pred2(r->op ? AR_LESS : FOL_LAB_EQ, sum, ar_num(r->c)), r->sign};
      keys[i] = i + 1u;
    }
    for (u32 j = 0u; j < 6u && round % 2u == 0u; j++, m++) {
      lits[m] = (FolLit){pred2(AR_LESS, x[j / 2u], ar_num(j % 2u ? 7 : -6)), (u8)(j % 2u == 0u)};
      keys[m] = m + 1u;
    }
    u8 model = 0u;
    for (int a = -6; a <= 6 && !model; a++) {
      for (int b = -6; b <= 6 && !model; b++) {
        for (int c = -6; c <= 6 && !model; c++) {
          u32 i = 0u;
          while (i < n && smt_row_holds(&row[i], (int[]){a, b, c})) {
            i++;
          }
          model = i == n;
        }
      }
    }
    FolSmt *z = fol_smt_new();
    int     r = fol_smt_check(z, lits, keys, m);
    wrong      += (r == 0 && model) || (r == 1 && m > n && !model);
    open       += products == 0u && m > n && r < 0;
    refuted    += r == 0;
    consistent += r == 1;
    nonlinear  += products != 0u && r == 0;
    fol_smt_free(z);
  }
  CHECK_EQ(wrong, 0u);
  CHECK_EQ(open, 0u);
  CHECK(refuted > 100u && consistent > 100u && nonlinear > 5u);
  fol_arith_reset();
}

// Equality of terms that arithmetic makes equal reaches the functions over
// them, and the conflict names only what it needs.
static void test_smt_combination(void) {
  TEST_BEGIN("fol/smt-check-combines-equality-and-arithmetic");
  ar_setup();
  Term    a = k(L_a), b = k(L_b), c = k(L_c);
  FolLit  lits[] = {{pred2(AR_LESS, c, a), 0u}, {pred2(AR_LESS, b, a), 1u}, {pred2(AR_LESS, a, b), 1u},
                    {pred2(FOL_LAB_EQ, pred1(L_f, a), pred1(L_f, b)), 1u}};
  FolSmt *z = fol_smt_new();
  CHECK_EQ(fol_smt_check(z, lits, (u32[]){1u, 2u, 3u, 4u}, 4u), 0);
  const FolSmtStep *p = &z->step[z->conf];
  u32 cited = 0u;
  for (u32 i = 0u; i < p->n; i++) {
    cited |= 1u << (z->lit[p->off + i] / 2u);
  }
  CHECK_EQ(cited, 14u);
  CHECK_EQ(fol_smt_check(z, lits, (u32[]){1u, 2u, 3u, 4u}, 3u), 1);
  fol_smt_free(z);
  fol_arith_reset();
}

// Whether step i is a resolvent of its parents.
static u8 smt_resolvent(const FolSmt *z, i32 i) {
  const FolSmtStep *p = &z->step[i], *a = &z->step[p->pa], *b = &z->step[p->pb];
  for (u32 j = 0u; j < a->n; j++) {
    u32 x = z->lit[a->off + j];
    u8  ok = fol_smt_step_has(z, p->pb, x ^ 1u);
    for (u32 k = 0u; k < a->n + b->n && ok; k++) {
      u32 y = z->lit[k < a->n ? a->off + k : b->off + k - a->n];
      ok = y == (k < a->n ? x : x ^ 1u) || fol_smt_step_has(z, i, y);
    }
    if (ok) {
      return 1u;
    }
  }
  return 0u;
}

// A refutation: each clause is a resolvent or holds by itself, and the last
// one negates literals of the input.
static u32 smt_bad_steps(FolSmt *z, const FolLit *lits, u32 n) {
  u32 bad = 0u;
  for (i32 i = 0; i <= z->conf; i++) {
    const FolSmtStep *p = &z->step[i];
    FolLit neg[32];
    u32    keys[32];
    if (p->n > 32u) {
      return 1u;
    }
    for (u32 j = 0u; j < p->n; j++) {
      u32 x = z->lit[p->off + j];
      neg[j] = fol_smt_fact_lit(z, x / 2u);
      neg[j].sign ^= (u8)(1u - (x & 1u));
      keys[j] = j + 1u;
      u8 input = i != z->conf;
      for (u32 k = 0u; k < n && !input; k++) {
        input = lits[k].sign == neg[j].sign && kbo_eq(lits[k].atom, neg[j].atom);
      }
      bad += !input;
    }
    if (p->pa >= 0) {
      bad += !smt_resolvent(z, i);
      continue;
    }
    FolSmt *one = fol_smt_new();
    bad += fol_smt_check(one, neg, keys, p->n) != 0;
    fol_smt_free(one);
  }
  return bad;
}

// Products that share a factor stand in the order of the other factors, or
// in the reverse one.  Each set is consistent without its last literal.
static void test_smt_order(void) {
  TEST_BEGIN("fol/smt-check-orders-products");
  ar_setup();
  Term   a = k(L_a), b = k(L_b), c = k(L_c), zero = ar_num(0);
  Term   fa = pred1(L_f, a), fb = pred1(L_f, b), fc = pred1(L_f, c);
  Term   ac = ar_prod(a, c), bc = ar_prod(b, c), ab = ar_prod(a, b), bb = ar_prod(b, b);
  FolLit sets[6][7] = {
    {{pred2(AR_LESS, b, a), 0u}, {pred2(AR_LESS, zero, c), 0u}, {pred2(AR_LESS, ac, bc), 0u}},
    {{pred2(AR_LESS, b, a), 0u}, {pred2(AR_LESS, c, zero), 0u}, {pred2(AR_LESS, bc, ac), 0u}},
    {{pred2(FOL_LAB_EQ, ac, bc), 0u}, {pred2(AR_LESS, zero, c), 0u}, {pred2(FOL_LAB_EQ, a, b), 1u}},
    // a >= b > 0 through a + b = f(b) >= 2 f(c) >= 2 b, and b b = f(a) > c >= a b.
    {{pred2(FOL_LAB_EQ, bb, fa), 0u}, {pred2(AR_LESS, c, fa), 0u}, {pred2(AR_LESS, c, ab), 1u},
     {pred2(AR_LESS, zero, b), 0u}, {pred2(FOL_LAB_EQ, ar_sum(a, b), fb), 0u},
     {pred2(AR_LESS, fb, ar_prod(ar_num(2), fc)), 1u}, {pred2(AR_LESS, fc, b), 1u}},
    // The shared factor may be zero, and is in the first model.
    {{pred2(AR_LESS, a, b), 1u}, {pred2(AR_LESS, c, zero), 1u}, {pred2(AR_LESS, ac, bc), 0u}},
    {{pred2(AR_LESS, b, a), 1u}, {pred2(AR_LESS, zero, c), 1u}, {pred2(AR_LESS, ac, bc), 0u}},
  };
  const u32 keys[7] = {1u, 2u, 3u, 4u, 5u, 6u, 7u};
  for (u32 i = 0u; i < 6u; i++) {
    u32     n = i == 3u ? 7u : 3u;
    FolSmt *z = fol_smt_new();
    CHECK_EQ(fol_smt_check(z, sets[i], keys, n), 0);
    CHECK_EQ(smt_bad_steps(z, sets[i], n), 0u);
    fol_smt_free(z);
    z = fol_smt_new();
    CHECK_EQ(fol_smt_check(z, sets[i], keys, n - 1u), 1);
    fol_smt_free(z);
  }
  fol_arith_reset();
}

// The solver keeps its terms between calls.  A term first met after a call
// that made it equal to another is still a term of its own.
static void test_smt_persistent(void) {
  TEST_BEGIN("fol/smt-check-keeps-terms-apart-between-calls");
  ar_setup();
  Term a = k(L_a), zero = ar_num(0);
  for (u32 side = 0u; side < 2u; side++) {
    Term   x = side ? a : zero, y = side ? zero : a;
    FolLit lits[] = {{pred2(FOL_LAB_EQ, a, zero), 0u}, {pred2(FOL_LAB_EQ, pred1(L_f, x), ar_num(1)), 0u},
                     {pred2(AR_LESS, pred1(L_f, y), ar_num(2)), 1u}};
    FolSmt *z = fol_smt_new();
    CHECK_EQ(fol_smt_check(z, lits, (u32[]){1u, 2u}, 2u), 1);
    CHECK_EQ(fol_smt_check(z, lits, (u32[]){1u, 2u, 3u}, 3u), 0);
    CHECK_EQ(z->step[z->conf].n, 3u);
    CHECK_EQ(fol_smt_check(z, lits + 1, (u32[]){2u, 3u}, 2u), 1);
    fol_smt_free(z);
  }

  TEST_BEGIN("fol/smt-check-agrees-with-a-fresh-solver");
  enum { POOL = 40u };
  u32 differ = 0u, bad = 0u, refuted = 0u, consistent = 0u;
  for (u32 round = 0u; round < 150u; round++) {
    FolLit pool[POOL];
    for (u32 i = 0u; i < POOL; i++) {
      Term side[2];
      for (u32 j = 0u; j < 2u; j++) {
        Term t = k((u32[]){L_a, L_b, L_c}[rnd(3u)]);
        t = rnd(3u) == 0u ? ar_num((int)rnd(4u)) : t;
        for (u32 d = rnd(3u); d-- > 0u;) {
          t = pred1(L_f, t);
        }
        side[j] = rnd(4u) == 0u ? ar_sum(t, ar_num(1)) : t;
      }
      pool[i] = (FolLit){pred2(rnd(3u) == 0u ? AR_LESS : FOL_LAB_EQ, side[0], side[1]), (u8)(rnd(3u) == 0u)};
    }
    FolSmt *z = fol_smt_new();
    for (u32 call = 0u; call < 25u; call++) {
      FolLit lits[6];
      u32    keys[6], n = 2u + rnd(5u), at = rnd(POOL);
      for (u32 i = 0u; i < n; i++, at = (at + 1u + rnd(6u)) % POOL) {
        lits[i] = pool[at];
        keys[i] = at + 1u;
      }
      FolSmt *fresh = fol_smt_new();
      int     r = fol_smt_check(z, lits, keys, n), one = fol_smt_check(fresh, lits, keys, n);
      differ     += r != one;
      refuted    += r == 0;
      consistent += r == 1;
      bad        += r == 0 ? smt_bad_steps(z, lits, n) : 0u;
      fol_smt_free(fresh);
    }
    fol_smt_free(z);
  }
  CHECK_EQ(differ, 0u);
  CHECK_EQ(bad, 0u);
  CHECK(refuted > 100u && consistent > 100u);
  fol_arith_reset();
}

// Rows of forms that calls stopped using leave the tableau and come back.
static void test_smt_sweep(void) {
  TEST_BEGIN("fol/smt-tableau-keeps-the-forms-in-use");
  ar_setup();
  for (int i = -4; i <= 4; i++) {
    fol_arith_num(ar_lab(i), &(FolArNum){FOL_AR_INT, i, 1});
  }
  enum { POOL = 300u };
  Term x[4] = {k(L_a), k(L_b), k(L_c), pred1(L_f, k(L_a))};
  u32  differ = 0u, bad = 0u, refuted = 0u, consistent = 0u, most = 0u, swept = 0u, back = 0u;
  for (u32 round = 0u; round < 20u; round++) {
    FolLit pool[POOL];
    for (u32 i = 0u; i < POOL; i++) {
      Term sum = ar_num(0);
      for (u32 j = 0u; j < 4u; j++) {
        int c = (int)rnd(5u) - 2;
        sum = c != 0 ? ar_sum(sum, ar_prod(ar_num(c), x[j])) : sum;
      }
      pool[i] = (FolLit){pred2(rnd(4u) == 0u ? FOL_LAB_EQ : AR_LESS, sum, ar_num((int)rnd(7u) - 3)), (u8)rnd(2u)};
    }
    FolSmt *z = fol_smt_new();
    for (u32 call = 0u; call < 60u; call++) {
      FolLit lits[8];
      u32    keys[8], n = 3u + rnd(6u), at = rnd(POOL), rows = z->nrow, forms = 0u;
      for (u32 i = 0u; i < n; i++, at = (at + 1u + rnd(30u)) % POOL) {
        lits[i] = pool[at];
        keys[i] = at + 1u;
      }
      FolSmt *fresh = fol_smt_new();
      int     r = fol_smt_check(z, lits, keys, n), one = fol_smt_check(fresh, lits, keys, n);
      differ     += r >= 0 && one >= 0 && r != one;
      bad        += r == 0 ? smt_bad_steps(z, lits, n) : 0u;
      refuted    += r == 0;
      consistent += r == 1;
      swept      += z->nrow < rows;
      most        = z->nrow > most ? z->nrow : most;
      for (u32 v = 0u; v < z->nvar; v++) {
        forms += z->var[v].ndef != 0u;
      }
      back += swept > 0u && forms > z->nrow;
      fol_smt_free(fresh);
      if (z->fail) {
        fol_smt_free(z);
        z = fol_smt_new();
      }
    }
    fol_smt_free(z);
  }
  CHECK_EQ(differ, 0u);
  CHECK_EQ(bad, 0u);
  CHECK(refuted > 100u && consistent > 100u && swept > 20u && back > 100u);
  CHECK(most < 150u);
  fol_arith_reset();
}

// A unit whose component is named after it was active goes to the SAT solver
// on its next turn.  Its component must be in the search then, and the unit
// may not simplify it any more.
static void test_unit_hand_over(void) {
  TEST_BEGIN("fol/avatar-unit-handed-to-its-component");
  static const u32 w[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
  static const u32 q[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
  KboConfig order = {.weights = w, .precedence = q, .n_labels = 16, .var_weight = 1u};
  for (u32 vav = 0u; vav < 2u; vav++) {
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &order);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_sac(s, 0u);
    if (vav) {
      cnf_set_vavatar(s, "1:aac=none");
    }
    Term one[] = {pred1(P_P, k(L_a)), pred1(P_Q, k(L_b))};
    Term two[] = {pred1(P_R, k(L_a)), pred1(P_R, k(L_b))};
    CHECK(cnf_add_clause(s, ar_clause(2u, one, (u8[]){0u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(2u, two, (u8[]){0u, 0u})) >= 0);
    CHECK_EQ(s->n_guards, 4u);
    signed char all[] = {1, 1, 1, 1};
    cnf_model_adopt(s, all);
    u32 comp = s->guard_comp[0], other = s->guard_comp[2];
    i32 unit = cnf_add_clause_traced(s, ar_clause(1u, one, (u8[]){0u}), FOL_INF_RESOLVE, other,
                                     FOL_NO_PARENT);
    CHECK(unit >= 0 && comp < s->n && other < s->n);
    CHECK(term_eq_struct(s->clauses[comp]->lits[0].atom, one[0]));
    CHECK_EQ(s->cassume[unit], s->cassume[other]);
    s->cpicked[unit] = 1u;
    CHECK_EQ(cnf_activate_clause(s, (u32)unit), ATP_RUNNING);
    CHECK(cnf_park_by(s, comp, (u32)unit));
    u32 splits = s->n_split;
    if (vav) {
      CHECK_EQ(cnf_vav_nonsplit(s, s->clauses[unit], FOL_INF_RESOLVE, FOL_NO_PARENT, FOL_NO_PARENT,
                                0u, unit), unit);
    } else {
      CHECK_EQ(cnf_avatar_unit_link(s, (u32)unit), 1u);
    }
    CHECK_EQ(s->n_split, splits + 1u);
    CHECK(!s->cstale[comp] && !s->cpicked[comp]);
    CHECK(s->cstale[unit] && s->cpark_by[unit] == comp);
    CnfClauseSig sig;
    u32          by = FOL_NO_PARENT;
    cnf_stored_sig(s, comp, &sig);
    CHECK(!cnf_is_subsumed_ex(s, s->clauses[comp], s->cassume[comp], 1u, &by, &sig));
    CHECK_EQ(by, FOL_NO_PARENT);
    cnf_free(s);
  }
}

static CnfState *lma_state(u8 on) {
  static const u32 w[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
  static const u32 p[16] = {0,1,2,3,4,5,6,7,8,9,13,10,14,11,12,15};
  static KboConfig order = { .weights = w, .precedence = p, .n_labels = 16, .var_weight = 1u };
  CnfState *s = cnf_init(32);
  cnf_set_kbo(s, &order);
  cnf_set_sup(s, 1u);
  cnf_set_vgen(s, 1u);
  cnf_set_vq(s, 1u);
  cnf_set_select(s, CNF_SELECT_NONE);
  cnf_set_fd(s, 2u);
  cnf_set_bd(s, 2u);
  s->fs_off = s->bs_off = 1u;
  s->lma = on;
  return s;
}

static void lma_add(CnfState *s, const FolLit *lits, u32 n) {
  FolClause *c = fol_clause_new(n);
  memcpy(c->lits, lits, n * sizeof(FolLit));
  u32 id = s->n;
  CHECK_EQ(cnf_add_clause(s, c), id);
  cnf_vgen_activate(s, id);
}

// One more unit equation: 1 when it is ground joinable by the ones before it,
// otherwise it joins them as a rewrite rule.
static u8 fgj_eq(CnfState *s, Term l, Term r, u32 *id) {
  FolLit lit = { pred2(FOL_LAB_EQ, l, r), 0u };
  *id = s->n;
  lma_add(s, &lit, 1u);
  u8 hit = fol_fgj(s, s->clauses[*id], *id, 0u);
  if (!hit) {
    cnf_ueq_register(s, *id);
  }
  return hit;
}

typedef struct {
  u32 *w, *p;
  u32  calls, arity;
} FdiTestSyms;

static u32 fdi_test_fresh(void *ctx, u32 arity) {
  FdiTestSyms *f = (FdiTestSyms *)ctx;
  u32 lab = 30u + f->calls++;
  f->arity = arity;
  f->w[lab] = 1u;
  f->p[lab] = 100u + lab;
  return lab;
}

// Vampire's fdi (Inferences/DefinitionIntroduction.cpp): P(g(c,g(a,b))) and
// P(g(a,g(b,c))) enter the passive set, the last input first.  g(a,g(b,c))
// joins the entry g(c,g(a,b)) as their lgg g(X0,g(X1,X2)), weight 10 over
// the threshold 8; the inner g(a,b) and g(b,c) generalise only to g(X0,X1)
// and stay apart.  The first given clause hands out sF(X2,X0,X1) =
// g(X0,g(X1,X2)), its arguments in the order a DHMap gives 2, 1, 0
// inserted, an axiom of age 0.
static void test_fdi(void) {
  TEST_BEGIN("fol/fdi-defines-lgg");
  enum { L_G = 20u };
  u32 w[32], p[32];
  for (u32 i = 0; i < 32u; i++) {
    w[i] = 1u;
    p[i] = i;
  }
  KboConfig   order = { .weights = w, .precedence = p, .n_labels = 32, .var_weight = 1u };
  FdiTestSyms syms = { w, p, 0u, 0u };
  CnfState   *s = NULL;
  for (u8 exact = 0u; exact < 2u; exact++) {
    syms.calls = 0u;
    s = cnf_init(32);
    s->ev_exact = exact;
    cnf_set_kbo(s, &order);
    cnf_set_sup(s, 1u);
    cnf_set_vgen(s, 1u);
    cnf_set_fdi(s, 8u, fdi_test_fresh, &syms);
    Term t[2] = { pred2(L_G, k(L_a), pred2(L_G, k(L_b), k(L_c))),
                  pred2(L_G, k(L_c), pred2(L_G, k(L_a), k(L_b))) };
    for (u32 i = 0; i < 2u; i++) {
      FolClause *c = fol_clause_new(1);
      c->lits[0] = (FolLit){ .atom = pred1(P_P, t[i]), .sign = 0 };
      CHECK_EQ(cnf_add_clause(s, c), (i32)i);
    }
    CHECK_EQ(cnf_step(s), ATP_RUNNING);
    CHECK_EQ(syms.calls, 1u);
    CHECK_EQ(syms.arity, 3u);
    u32 found = 0u;
    for (u32 id = 0; id < s->n; id++) {
      if (s->trace[id].rule != FOL_INF_FDEF || s->clauses[id] == NULL) {
        continue;
      }
      found++;
      Term gen = pred2(L_G, v(0), pred2(L_G, v(1), v(2)));
      Term sf_args[3] = { v(2), v(0), v(1) };
      Term sf = term_new_ctr(30u, sf_args, 3u);
      Term atom = s->clauses[id]->lits[0].atom;
      CHECK_EQ(s->clauses[id]->n_lits, 1u);
      CHECK(fol_atom_is_eq(atom));
      CHECK(kbo_eq(term_ctr_at(atom, 0), gen));
      CHECK(kbo_eq(term_ctr_at(atom, 1), sf));
      CHECK_EQ(s->cage[id], 0u);
      CHECK_EQ(s->cgoal[id], exact ? CNF_MAIN_AXIOM : 0u);
    }
    CHECK_EQ(found, 1u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/fdi-threshold-and-repeated-pair");
  syms.calls = 0u;
  s = cnf_init(32);
  cnf_set_kbo(s, &order);
  cnf_set_sup(s, 1u);
  cnf_set_fdi(s, 6u, fdi_test_fresh, &syms);
  CHECK(s->fdi == NULL);
  cnf_set_vgen(s, 1u);
  cnf_set_fdi(s, 6u, fdi_test_fresh, &syms);
  // g(a,a) and g(b,b) disagree twice on the same pair. Weight 6
  // equals the threshold. Only the next ordinary offer crosses it.
  for (u32 i = 0; i < 3u; i++) {
    Term a = k(i == 0u ? L_a : i == 1u ? L_b : L_c);
    FolClause *c = fol_clause_new(1u);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, pred2(L_G, a, a)) };
    CHECK_EQ(cnf_add_clause(s, c), (i32)i);
    if (i == 2u) {
      cnf_fdi_definition(s, i);
    }
    cnf_fdi_passive(s, i);
  }
  CHECK_EQ(syms.calls, 0u);
  cnf_fdi_passive(s, 0u);
  CHECK_EQ(syms.calls, 1u);
  CHECK_EQ(syms.arity, 1u);
  // Rebuilding the same generalisation must not introduce a second symbol.
  for (u32 i = 0; i < 3u; i++) {
    cnf_fdi_passive(s, i & 1u);
  }
  CHECK_EQ(syms.calls, 1u);
  cnf_set_vgen(s, 0u);
  CHECK(s->fdi == NULL);
  cnf_free(s);
}

static void test_vg_term_ages(void) {
  TEST_BEGIN("fol/vgen-term-ages");
  CnfState *s  = lma_state(0u);
  CnfVgen  *vg = s->vgen;
  // Same bucket and tag, changing only one half of the full key.
  CHECK_EQ(cnf_term_ids_put(&vg->ids, 0u, 0u), 1u);
  CHECK_EQ(cnf_term_ids_put(&vg->ids, 0u, 1u), 2u);
  CHECK_EQ(cnf_term_ids_put(&vg->ids, 1ull << 34, 0u), 3u);
  for (u32 i = 0; i < 25000u; i++) {
    CHECK_EQ(cnf_term_ids_put(&vg->ids, cnf_term_mix(1u, i), i), 4u + i);
  }
  for (u32 i = 25000u; i-- > 0u;) {
    CHECK_EQ(cnf_term_ids_put(&vg->ids, cnf_term_mix(1u, i), i), 4u + i);
  }
  CHECK_EQ(cnf_term_ids_put(&vg->ids, 1ull << 34, 0u), 3u);
  CHECK_EQ(cnf_term_ids_put(&vg->ids, 0u, 1u), 2u);
  CHECK_EQ(cnf_term_ids_put(&vg->ids, 0u, 0u), 1u);
  CHECK_EQ(cnf_vg_tid(vg, pred1(L_d, v(0))), 25004u);
  CHECK_EQ(cnf_vg_tid(vg, v(0)), 25005u);
  CHECK_EQ(cnf_vg_tid(vg, pred1(L_d, v(0))), 25004u);
  CHECK_EQ(vg->ids.n, 25005u);
  cnf_free(s);
}

static void test_vg_given_ids(void) {
  TEST_BEGIN("fol/vgen-given-term-numbers");
  CnfState *s  = lma_state(0u);
  CnfVgen  *vg = s->vgen;
  Term da = pred1(L_d, k(L_a)), db = pred1(L_d, k(L_b));
  CnfTermIds ids = {0}, lits = {0}, copy;
  u64 h1, h2;
  CHECK_EQ(cnf_term_see(&ids, NULL, db, &h1, &h2, 0u), 2u);
  CHECK_EQ(cnf_term_see(&ids, NULL, da, &h1, &h2, 0u), 4u);
  CHECK(cnf_term_ids_copy(&copy, &ids));
  CHECK_EQ(cnf_term_ids_put(&copy, h1, h2), 4u);
  // A literal and its complement are two, an equation read both ways is one.
  Term ab = pred2(FOL_LAB_EQ, da, db), ba = pred2(FOL_LAB_EQ, db, da);
  CHECK_EQ(cnf_lit_see(&ids, &lits, NULL, ab, 1u, &h1, &h2), 1u);
  CHECK_EQ(cnf_lit_see(&ids, &lits, NULL, ab, 0u, &h1, &h2), 2u);
  CHECK_EQ(cnf_lit_see(&ids, &lits, NULL, ba, 1u, &h1, &h2), 1u);
  CHECK_EQ(ids.n, 4u);
  cnf_vgen_take_ids(s, &ids, &lits);
  CHECK_EQ(ids.n, 0u);
  CHECK_EQ(lits.n, 0u);
  CHECK_EQ(vg->lit_ids.n, 2u);
  CHECK_EQ(vg->ids.n, 4u);
  CHECK_EQ(cnf_vg_tid(vg, db), 2u);
  // A second table is refused and stays the caller's.
  cnf_vgen_take_ids(s, &copy, &lits);
  CHECK_EQ(copy.n, 4u);
  cnf_term_ids_free(&copy);
  // The input keeps the sides it came with, a conclusion gets the order.
  FolClause *input = fol_clause_new(1u);
  input->lits[0] = (FolLit){pred2(FOL_LAB_EQ, da, db), 1u};
  CHECK_EQ(cnf_add_clause(s, input), 0);
  CHECK_EQ(term_ctr_at(input->lits[0].atom, 0u), da);
  CHECK_EQ(term_ctr_at(cnf_vg_norm_eq(vg, input->lits[0].atom, 1u), 0u), db);
  cnf_free(s);
}

static void test_vg_normal_ages(void) {
  TEST_BEGIN("fol/vgen-normal-ages");
  CnfState *s  = lma_state(0u);
  CnfVgen  *vg = s->vgen;
  Term a = k(L_a), b = k(L_b);
  Term da = pred1(L_d, a), db = pred1(L_d, b);
  FolLit lit[] = {
    {pred2(FOL_LAB_EQ, v(1u), v(0u)), 1u},
    {pred2(FOL_LAB_EQ, v(0u), b), 0u}
  };
  FolClause c = {.lits = lit, .n_lits = 2u};
  cnf_vgen_norm_lits(s, &c);
  CHECK_EQ(vg->ids.n, 0u);
  CHECK_EQ(term_ctr_at(lit[0].atom, 0u), v(0u));
  CHECK_EQ(term_ctr_at(lit[1].atom, 0u), b);
  CHECK_EQ(cnf_vg_tid(vg, da), 2u);
  FolLit eq = {pred2(FOL_LAB_EQ, db, da), 1u};
  FolSubst sub = {{0}};
  cnf_vg_ren_reset(vg);
  FolLit r = cnf_vg_lit(vg, eq, 0u, &sub);
  CHECK_EQ(vg->ids.n, 4u);
  CHECK_EQ(term_ctr_at(r.atom, 0u), da);
  CHECK_EQ(term_ctr_at(r.atom, 1u), db);
  CHECK_EQ(r.sign, 1u);
  r = cnf_vg_replace_lit(vg, r, a, k(L_c));
  CHECK_EQ(vg->ids.n, 6u);
  CHECK_EQ(term_ctr_at(r.atom, 0u), db);
  CHECK_EQ(cnf_vg_tid(vg, term_ctr_at(r.atom, 1u)), 6u);
  FolClause *input = fol_clause_new(1u);
  input->lits[0] = eq;
  CHECK_EQ(cnf_add_clause(s, input), 0);
  CHECK_EQ(term_ctr_at(input->lits[0].atom, 0u), da);
  CHECK_EQ(vg->ids.n, 6u);
  cnf_free(s);
}

// a > c > b.  Vampire's order puts a != b below c = a, the theorem's above.
static void test_vlit_covers(void) {
  TEST_BEGIN("fol/vampire-literals-cover-the-maximal-ones");
  Term ca = pred2(FOL_LAB_EQ, k(L_c), k(L_a)), ab = pred2(FOL_LAB_EQ, k(L_a), k(L_b));
  const struct {
    FolLit lit[2];
    u8     covered;
  } cases[] = {
    {{{ca, 0u}, {ab, 1u}}, 0u},
    {{{ab, 0u}, {ca, 1u}}, 1u},
    {{{ca, 0u}, {ab, 0u}}, 1u},
    {{{pred1(P_P, k(L_a)), 0u}, {pred1(P_Q, k(L_b)), 1u}}, 1u},
  };
  for (u32 i = 0u; i < 4u; i++) {
    CnfState *s = lma_state(0u);
    lma_add(s, cases[i].lit, 2u);
    cnf_elig_ensure(s, 0u);
    CHECK_EQ(cnf_vlit_covers(s, 0u), cases[i].covered);
    s->celig_valid[0] = 0u;
    CHECK_EQ(cnf_vlit_covers(s, 0u), 0u);
    cnf_free(s);
  }
  // The same pairs after 68 copies of b = b, past the 64 literals of the mask.
  u32 limit = g_fol_lit_limit;
  g_fol_lit_limit = FOL_MAX_LITS;
  for (u32 i = 0u; i < 2u; i++) {
    FolLit lit[70];
    for (u32 j = 0u; j < 68u; j++) {
      lit[j] = (FolLit){pred2(FOL_LAB_EQ, k(L_b), k(L_b)), 0u};
    }
    memcpy(lit + 68, cases[i].lit, 2u * sizeof(FolLit));
    CnfState *s = lma_state(0u);
    lma_add(s, lit, 70u);
    cnf_elig_ensure(s, 0u);
    CHECK_EQ(cnf_vlit_covers(s, 0u), cases[i].covered);
    cnf_free(s);
  }
  g_fol_lit_limit = limit;
}

static void test_vg_reuse(void) {
  TEST_BEGIN("fol/vgen-unchanged-substitution");
  CnfState *s  = lma_state(0u);
  CnfVgen  *vg = s->vgen;
  FolSubst  sb = {{0}};
  Term a = k(L_a), left = pred1(L_d, a), right = pred1(L_d, v(0));
  Term t = pred2(L_f, left, right);
  cnf_vg_ren_reset(vg);
  u64 mark = HEAP_NEXT;
  CHECK_EQ(cnf_vg_ap(vg, t, FOL_RENAME_OFFSET, &sb, 0u), t);
  CHECK_EQ(HEAP_NEXT, mark);
  CHECK_EQ(vg->ren[FOL_RENAME_OFFSET], 0u);
  CHECK_EQ(vg->ids.n, 4u);
  CHECK_EQ(cnf_vg_tid(vg, a), 1u);
  CHECK_EQ(cnf_vg_tid(vg, left), 2u);
  CHECK_EQ(cnf_vg_tid(vg, right), 3u);
  CHECK_EQ(cnf_vg_tid(vg, t), 4u);
  sb.bindings[FOL_RENAME_OFFSET] = a;
  cnf_vg_ren_reset(vg);
  Term inst = cnf_vg_ap(vg, t, FOL_RENAME_OFFSET, &sb, 0u);
  CHECK(inst != t);
  CHECK_EQ(term_ctr_at(inst, 0u), left);
  CHECK(term_eq_struct(term_ctr_at(inst, 1u), left));
  CHECK_EQ(term_ctr_at(right, 0u), v(0));
  CHECK_EQ(HEAP_NEXT, mark + 5u);
  CHECK_EQ(vg->ids.n, 5u);

  TEST_BEGIN("fol/vgen-pack-stable-prefix");
  mark = HEAP_NEXT;
  vg->keep_below = mark;
  Term fresh = k(L_b);
  Term both = pred2(L_f, t, fresh);
  CHECK_EQ(term_val(fresh), mark);
  u32 at = vg->n_pk;
  CHECK(cnf_vg_pack(vg, both, 0u));
  CHECK_EQ(vg->n_pk, at + 4u);
  cnf_reclaim(mark, gc_count(), cnf_kbo_call_count());
  Term overwritten = k(L_c);
  CHECK_EQ(term_val(overwritten), term_val(fresh));
  Term copy = cnf_vg_unpack(vg, &at);
  CHECK_EQ(term_ctr_at(copy, 0u), t);
  CHECK_EQ(term_ext(term_ctr_at(copy, 1u)), L_b);
  CHECK_EQ(at, vg->n_pk);
  cnf_vg_flush(s, vg);
  CHECK_EQ(vg->keep_below, 0u);
  CHECK_EQ(vg->n_pk, 0u);
  cnf_free(s);

  TEST_BEGIN("fol/vgen-reuse-packed-proof-step");
  for (u32 mode = 0u; mode < 4u; mode++) {
    s = lma_state(0u);
    cnf_set_retain_dead(s);
    vg = s->vgen;
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(0u, left, a)}, (u8[]){0u})), 0u);
    Term from = pred1(P_P, left), to = pred1(P_P, a);
    FolClause *c = ar_clause(1u, &from, (u8[]){0u});
    FolClause *d = ar_clause(1u, &to, (u8[]){0u});
    u32 start = cnf_vg_pack_clause(vg, c);
    vg->cur_e = (CnfVgNew){.c = c, .at = mode == 3u ? CNF_VG_UNPACKED : start,
                           .fd = CNF_VG_NO_FD};
    vg->snap_ok = mode != 2u;
    vg->snap_n = 1u;
    vg->snap[0] = c->lits[0];
    if (mode == 1u) {
      c->lits[0].atom = pred1(P_Q, left);
    }
    Term original = c->lits[0].atom;
    CHECK(cnf_vgen_step(s, c, d, 0u));
    CHECK_EQ(vg->n_fdl, 1u);
    CHECK_EQ(vg->fdl[0].at == start, mode == 0u);
    vg->cur_e = vg->pend[0];
    vg->fd_for = d;
    cnf_vgen_fd_restore(s, d);
    CHECK_EQ(s->fd_pend.n, 1u);
    CHECK(term_eq_struct(s->fd_pend.pre->lits[0].atom, original));
    cnf_fd_clear_pending(s);
    vg->n_fdl = 0u;
    cnf_free(s);
  }
}

static void test_vg_proof_chain(void) {
  TEST_BEGIN("fol/vgen-packed-rewrite-chain");
  CnfState *s = lma_state(0u);
  cnf_set_retain_dead(s);
  CnfVgen *vg = s->vgen;
  vg->cur_e = (CnfVgNew){.at = CNF_VG_UNPACKED, .fd = CNF_VG_NO_FD};
  for (u32 j = 0u; j < 5u; j++) {
    Term u = pred2(FOL_LAB_EQ, k(100u + j), k(L_a));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &u, (u8[]){0u})), j);
  }
  FolClause *c = NULL;
  for (u32 i = 0u; i <= 80u; i++) {
    FolClause *d = fol_clause_new(i % 3u ? 1u : 37u);
    for (u32 j = 0; j < d->n_lits; j++) {
      d->lits[j] = (FolLit){.atom = k(128u + 40u * i + j), .sign = (i + j) & 1u};
    }
    if (c) {
      CHECK(cnf_vgen_step(s, c, d, (i - 1u) % 5u));
      CHECK_EQ(vg->n_pend, 1u);
      vg->cur_e = vg->pend[0];
      vg->n_pend = 0u;
    }
    c = d;
  }
  vg->fd_for = c;
  cnf_vgen_fd_restore(s, c);
  CHECK_EQ(s->fd_pend.n, 80u);
  CHECK(s->fd_pend_final == c);
  for (u32 i = 0u; i < s->fd_pend.n; i++) {
    FolClause *p = i ? s->fd_pend.mid[i - 1u] : s->fd_pend.pre;
    CHECK_EQ(s->fd_pend.rule[i], i % 5u);
    CHECK_EQ(p->n_lits, i % 3u ? 1u : 37u);
    for (u32 j = 0u; j < p->n_lits; j++) {
      CHECK_EQ(term_ext(p->lits[j].atom), 128u + 40u * i + j);
      CHECK_EQ(p->lits[j].sign, (i + j) & 1u);
    }
  }
  cnf_fd_clear_pending(s);
  fol_clause_free(c);
  cnf_free(s);
}

static void test_vg_pack(void) {
  TEST_BEGIN("fol/vgen-pack");
  Term     x = v(0), y = v(1);
  Term     t = pred2(L_f, pred2(L_f, x, pred1(L_d, y)), pred2(15u, y, x));
  CnfVgen *vg = (CnfVgen *)calloc(1, sizeof(CnfVgen));
  CHECK(vg != NULL);
  CHECK(cnf_vg_pack(vg, t, 0u));
  CHECK(cnf_vg_pack(vg, x, 0u));
  CHECK(vg->n_pk == 9u);
  u32  at = 0u;
  Term back = cnf_vg_unpack(vg, &at);
  CHECK(at == 8u);
  CHECK(back != t && term_eq_struct(back, t));
  CHECK(cnf_vg_unpack(vg, &at) == x && at == 9u);
  TEST_BEGIN("fol/vgen-unpack-sharing");
  cnf_vg_share_begin(vg);
  u64 mark = HEAP_NEXT;
  at = 0u;
  Term dropped = cnf_vg_unpack(vg, &at);
  CHECK(term_eq_struct(dropped, t));
  CHECK(vg->share && vg->share->n > 0u);
  u32 slot = vg->share->added[0];
  cnf_vg_share_end(vg, 0u);
  CHECK_EQ(vg->share->slot[slot], 0u);
  HEAP_NEXT = mark;
  Term other = pred1(L_d, x);
  cnf_vg_share_begin(vg);
  at = 0u;
  Term kept = cnf_vg_unpack(vg, &at);
  CHECK(term_eq_struct(kept, t));
  CHECK(!term_eq_struct(term_ctr_at(term_ctr_at(kept, 0u), 1u), other));
  cnf_vg_share_end(vg, 1u);
  cnf_vg_share_begin(vg);
  mark = HEAP_NEXT;
  at = 0u;
  CHECK_EQ(cnf_vg_unpack(vg, &at), kept);
  CHECK_EQ(HEAP_NEXT, mark);
  cnf_vg_share_end(vg, 1u);
  // A collection invalidates even the retained handles.
  vg->share->gc++;
  cnf_vg_share_begin(vg);
  at = 0u;
  Term rebuilt = cnf_vg_unpack(vg, &at);
  CHECK(rebuilt != kept && term_eq_struct(rebuilt, t));
  cnf_vg_share_end(vg, 1u);
  TEST_BEGIN("fol/vgen-packed-block-boundaries");
  {
    CnfVgen *queue = (CnfVgen *)calloc(1, sizeof(CnfVgen));
    Term var = v((u32)EXT_MASK);
    for (u32 i = 1u; i < CNF_VG_PK_WORDS; i++) {
      CHECK(cnf_vg_pack(queue, var, 0u));
    }
    u32 start = queue->n_pk;
    CHECK_EQ(start, CNF_VG_PK_WORDS - 1u);
    // The full reference crosses a block boundary. It is never followed.
    Term old = term_new(1u, TAG_CTR, (u32)EXT_MASK, VAL_MASK - 1u);
    queue->keep_below = VAL_MASK;
    CHECK(cnf_vg_pack(queue, old, 0u));
    CHECK_EQ(queue->n_pk, start + 2u);
    queue->keep_below = 0u;
    Term kids[CNF_VG_PACK_ARGS + 1u];
    for (u32 i = 0u; i <= CNF_VG_PACK_ARGS; i++) {
      kids[i] = i % 2u ? var : k(0u);
    }
    Term wide = term_new_ctr((u32)EXT_MASK, kids, CNF_VG_PACK_ARGS);
    CHECK(cnf_vg_pack(queue, wide, 0u));
    CHECK_EQ(queue->n_pk, start + 3u + CNF_VG_PACK_ARGS);
    u32 end = queue->n_pk;
    Term bad = term_new_ctr(0u, kids, CNF_VG_PACK_ARGS + 1u);
    FolClause *pair = ar_clause(2u, (Term[]){wide, bad}, (u8[]){0u, 1u});
    CHECK_EQ(cnf_vg_pack_clause(queue, pair), CNF_VG_UNPACKED);
    CHECK_EQ(queue->n_pk, end);
    fol_clause_free(pair);
    u32 pos = start - 1u;
    CHECK_EQ(cnf_vg_unpack(queue, &pos), var);
    CHECK_EQ(cnf_vg_unpack(queue, &pos), old);
    CHECK(term_eq_struct(cnf_vg_unpack(queue, &pos), wide));
    CHECK_EQ(pos, queue->n_pk);
    cnf_vg_free(queue);
  }
  // A term too deep to pack stays on the heap.
  Term deep = x;
  for (u32 i = 0; i < CNF_VG_PACK_DEPTH + 2u; i++) {
    deep = pred1(L_d, deep);
  }
  CHECK(!cnf_vg_pack(vg, deep, 0u));
  cnf_vg_free(vg);
}

// The entries of a code-tree walk, in order, CT_NONE-terminated.
static u32 ct_walk(FolCt *x, Term t, u32 *out, u32 cap) {
  u32 n = 0u;
  if (fol_ct_begin(x, t)) {
    for (u32 e = fol_ct_next(x); e != CT_NONE && n + 1u < cap; e = fol_ct_next(x)) {
      out[n++] = e;
    }
  }
  out[n] = CT_NONE;
  return n;
}

// Vampire's term code tree (Indexing/CodeTree.cpp): an op before its
// alternatives, the latest alternative first, the chain of more than five
// symbol alternatives compressed, removal unlinking emptied blocks.
static void test_ctree(void) {
  TEST_BEGIN("fol/code-tree-order");
  u32    got[32];
  FolCt *x = (FolCt *)calloc(1, sizeof(FolCt));
  x->entry = CT_NONE;
  Term a = k(L_a), b = k(L_b), c = k(L_c);
  CHECK(fol_ct_insert(x, pred2(L_f, v(0), v(1)), 0u));
  CHECK(fol_ct_insert(x, pred2(L_f, a, v(0)), 1u));
  CHECK(fol_ct_insert(x, pred2(L_f, v(3), v(3)), 2u));
  // f(X,X) branches off at its second argument, f(a,Y) at its first: the
  // later branch point is tried first.
  CHECK_EQ(ct_walk(x, pred2(L_f, a, a), got, 32u), 3u);
  CHECK(got[0] == 0u && got[1] == 2u && got[2] == 1u);
  CHECK_EQ(ct_walk(x, pred2(L_f, b, c), got, 32u), 1u);
  CHECK_EQ(ct_walk(x, pred2(L_f, b, b), got, 32u), 2u);
  CHECK(got[0] == 0u && got[1] == 2u);
  Term left  = pred2(L_f, b, c);
  Term right = pred2(L_f, a, a);
  CHECK(fol_ct_begin(x, pred2(L_f, left, right)));
  CHECK_EQ(fol_ct_next(x), 0u);
  fol_ct_begin_at(x, 1u + x->ft[1].size);
  CHECK_EQ(fol_ct_next(x), 0u);
  CHECK_EQ(fol_ct_next(x), 2u);
  CHECK_EQ(fol_ct_next(x), 1u);
  CHECK_EQ(fol_ct_next(x), CT_NONE);
  fol_ct_begin_at(x, 1u);
  CHECK_EQ(fol_ct_next(x), 0u);
  CHECK_EQ(fol_ct_next(x), CT_NONE);
  CHECK_EQ(ct_walk(x, pred1(L_d, a), got, 32u), 0u);
  fol_ct_remove(x, 0u);
  CHECK_EQ(ct_walk(x, pred2(L_f, a, a), got, 32u), 2u);
  CHECK(got[0] == 2u && got[1] == 1u);
  fol_ct_remove(x, 1u);
  CHECK_EQ(ct_walk(x, pred2(L_f, a, a), got, 32u), 1u);
  CHECK(got[0] == 2u);
  CHECK_EQ(ct_walk(x, pred2(L_f, a, b), got, 32u), 0u);
  CHECK(!x->oom);
  fol_ct_free(x);

  TEST_BEGIN("fol/code-tree-immediate-alternative");
  x = (FolCt *)calloc(1u, sizeof(FolCt));
  x->entry = CT_NONE;
  // A mismatch on the root can take its alternative without a frame.
  CHECK(fol_ct_insert(x, pred1(L_d, a), 0u));
  CHECK(fol_ct_insert(x, pred1(L_f, pred1(L_c, b)), 1u));
  CHECK_EQ(ct_walk(x, pred1(L_f, pred1(L_c, b)), got, 32u), 1u);
  CHECK_EQ(got[0], 1u);
  CHECK_EQ(x->cap_bt, 0u);
  // A successful root still has to save the variable alternative at
  // its next instruction. Resume it after both a hit and a later miss.
  CHECK(fol_ct_insert(x, pred1(L_f, v(1)), 2u));
  CHECK_EQ(ct_walk(x, pred1(L_f, pred1(L_c, b)), got, 32u), 2u);
  CHECK(got[0] == 1u && got[1] == 2u);
  CHECK_EQ(ct_walk(x, pred1(L_f, pred1(L_c, a)), got, 32u), 1u);
  CHECK_EQ(got[0], 2u);
  fol_ct_free(x);

  TEST_BEGIN("fol/code-tree-bindings");
  x = (FolCt *)calloc(1, sizeof(FolCt));
  x->entry = CT_NONE;
  Term first = pred2(L_f, v(131), v(128));
  Term next  = pred2(L_f, v(128), v(131));
  Term query = pred2(L_f, left, v(0));
  CHECK(fol_ct_insert(x, first, 9u));
  CHECK(fol_ct_insert(x, next, 11u));
  CHECK(fol_ct_insert(x, pred2(L_f, v(7), v(7)), 12u));
  CHECK(fol_ct_begin(x, pred1(L_d, query)));
  fol_ct_begin_at(x, 1u);
  CHECK_EQ(fol_ct_next(x), 9u);
  CHECK(fol_ct_bind(x));
  CHECK_EQ(x->subst.bindings[131], left);
  CHECK_EQ(x->subst.bindings[128], v(0));
  CHECK_EQ(fol_ct_next(x), 11u);
  CHECK(fol_ct_bind(x));
  CHECK_EQ(x->subst.bindings[128], left);
  CHECK_EQ(x->subst.bindings[131], v(0));
  CHECK_EQ(fol_ct_next(x), CT_NONE);
  fol_ct_remove(x, 11u);
  CHECK(fol_ct_begin(x, pred2(L_f, left, pred2(L_f, b, c))));
  CHECK_EQ(fol_ct_next(x), 9u);
  CHECK_EQ(fol_ct_next(x), 12u);
  CHECK(fol_ct_bind(x));
  CHECK_EQ(x->subst.bindings[7], left);
  CHECK_EQ(x->subst.bindings[131], 0u);
  CHECK_EQ(fol_ct_next(x), CT_NONE);
  CHECK(fol_ct_insert(x, pred1(L_d, v(FOL_MAX_VAR)), 20u));
  CHECK(fol_ct_begin(x, pred1(L_d, a)));
  CHECK_EQ(fol_ct_next(x), 20u);
  CHECK(!fol_ct_bind(x));
  CHECK(fol_ct_insert(x, pred1(L_d, a), 21u));
  CHECK(fol_ct_begin(x, pred1(L_d, a)));
  CHECK_EQ(fol_ct_next(x), 20u);
  CHECK_EQ(fol_ct_next(x), 21u);
  CHECK(fol_ct_bind(x));
  CHECK_EQ(x->subst.bindings[7], 0u);
  fol_ct_free(x);

  TEST_BEGIN("fol/code-tree-compress");
  x = (FolCt *)calloc(1, sizeof(FolCt));
  x->entry = CT_NONE;
  for (u32 i = 0; i < 9u; i++) {
    CHECK(fol_ct_insert(x, pred1(L_d, k(100u + i)), i));
  }
  // The eighth symbol finds six alternatives behind the first: all but the
  // first move into one search structure.
  CHECK_EQ(x->n_ss, 1u);
  CHECK_EQ(x->ss[0].n, 8u);
  CHECK(fol_ct_insert(x, pred1(L_d, v(0)), 20u));
  for (u32 i = 0; i < 9u; i++) {
    CHECK_EQ(ct_walk(x, pred1(L_d, k(100u + i)), got, 32u), 2u);
    CHECK(got[0] == i && got[1] == 20u);
  }
  CHECK_EQ(ct_walk(x, pred1(L_d, a), got, 32u), 1u);
  CHECK(got[0] == 20u);
  for (u32 i = 0; i < 9u; i++) {
    fol_ct_remove(x, i);
    CHECK_EQ(ct_walk(x, pred1(L_d, k(100u + i)), got, 32u), 1u);
    CHECK(got[0] == 20u);
  }
  CHECK(fol_ct_insert(x, pred1(L_d, k(104u)), 21u));
  CHECK_EQ(ct_walk(x, pred1(L_d, k(104u)), got, 32u), 2u);
  CHECK(!x->oom);
  fol_ct_free(x);
}

static void test_context_subsumption(void) {
  TEST_BEGIN("fol/sat-congruence");
  CnfState *s = lma_state(0u);
  cnf_set_avatar(s, 0u);
  cnf_set_discount(s, 1u);
  cnf_set_fd(s, 0u);
  Term x = v(0), y = v(1);
  Term xy = pred2(L_f, x, y), yx = pred2(L_f, y, x);
  FolLit rule = {pred2(FOL_LAB_EQ, xy, yx), 0u};
  lma_add(s, &rule, 1u);
  cnf_ueq_register(s, 0u);
  Term a = k(L_a), b = k(L_b);
  Term ab = pred2(L_f, a, b), ba = pred2(L_f, b, a);
  Term l = pred1(L_d, pred2(L_c, ab, yx));
  Term r = pred1(L_d, pred2(L_c, ba, xy));
  FolLit lit = {pred2(FOL_LAB_EQ, l, r), 0u};
  FolClause c = {.n_lits = 1u, .lits = &lit};
  CHECK(fol_fgj_context(s, &c, 1u));
  CHECK(!fol_fgj_context(s, &c, 0u));
  s->cstale[0] = 1u;
  CHECK(!fol_fgj_context(s, &c, 1u));
  s->cstale[0] = 0u;
  lit.sign = 1u;
  CHECK(!fol_fgj_context(s, &c, 1u));
  lit.sign = 0u;
  lit.atom = pred2(FOL_LAB_EQ, ab, ba);
  CHECK(!fol_fgj_context(s, &c, 1u));
  lit.atom = pred2(FOL_LAB_EQ, l, pred1(L_d, pred2(L_c, ba, pred2(L_f, x, x))));
  CHECK(!fol_fgj_context(s, &c, 1u));
  lit.atom = pred2(FOL_LAB_EQ, l, pred1(L_b, pred2(L_c, ba, xy)));
  CHECK(!fol_fgj_context(s, &c, 1u));
  cnf_free(s);
}

// Vampire's ground joinability test (Inferences/ForwardGroundJoinability.cpp):
// every order of the variables, the equal ones included, and only older rules.
static void test_fgj(void) {
  TEST_BEGIN("fol/fgj-case-split");
  u32  id, old;
  Term x = v(0), y = v(1), z = v(2), w = v(3);
  CnfState *s = lma_state(0u);
  cnf_set_fd(s, 0u);
  CHECK(!fgj_eq(s, pred2(L_f, x, y), pred2(L_f, y, x), &id));
  // Four variables, where z = w is a case of its own.
  CHECK(fgj_eq(s, pred2(15u, pred2(15u, x, y), pred2(L_f, z, w)),
               pred2(15u, pred2(15u, x, y), pred2(L_f, w, z)), &id));
  CHECK(!fgj_eq(s, pred2(L_f, pred2(L_f, x, y), z), pred2(L_f, x, pred2(L_f, y, z)), &id));
  cnf_free(s);

  // With f(x,f(y,z)) = f(y,f(x,z)) beside commutativity three arguments sort.
  s = lma_state(0u);
  cnf_set_fd(s, 0u);
  CHECK(!fgj_eq(s, pred2(L_f, x, y), pred2(L_f, y, x), &id));
  CHECK(!fgj_eq(s, pred2(L_f, x, pred2(L_f, y, z)), pred2(L_f, y, pred2(L_f, x, z)), &id));
  CHECK(fgj_eq(s, pred2(L_f, x, pred2(L_f, y, z)), pred2(L_f, z, pred2(L_f, y, x)), &id));
  cnf_free(s);

  TEST_BEGIN("fol/fgj-code-tree");
  s = lma_state(0u);
  cnf_set_fd(s, 0u);
  {
    // Commutativity leaves f(a,a) unchanged. The later branch at the
    // second argument f(X,X) precedes the older f(a,Y) alternative.
    Term a = k(L_a), b = k(L_b);
    Term left[]  = {pred2(L_f, x, y), pred2(L_f, a, y), pred2(L_f, z, z)};
    Term right[] = {pred2(L_f, y, x), b, z};
    for (u32 j = 0u; j < 3u; j++) {
      FolLit lit = {pred2(FOL_LAB_EQ, left[j], right[j]), 0u};
      lma_add(s, &lit, 1u);
      cnf_ueq_register(s, j);
    }
    Term t = pred2(L_f, a, a);
    FolLit test = {pred2(FOL_LAB_EQ, t, a), 0u};
    lma_add(s, &test, 1u);
    CHECK(fol_fgj(s, s->clauses[3], 3u, 0u));
    s->cstale[2] = 1u;
    CHECK(!fol_fgj(s, s->clauses[3], 3u, 0u));
    test.atom = pred2(FOL_LAB_EQ, t, b);
    lma_add(s, &test, 1u);
    CHECK(fol_fgj(s, s->clauses[4], 4u, 0u));
    s->vgen->ct->oom = 1u;
    CHECK(fol_fgj(s, s->clauses[4], 4u, 0u));
  }
  cnf_free(s);

  TEST_BEGIN("fol/fgj-late-match");
  s = lma_state(0u);
  cnf_set_fd(s, 0u);
  {
    // Parked and stale entries must not hide a match beyond the old
    // 256-candidate buffer. Keep them in the index until the test ends.
    Term lhs = pred2(L_f, x, y);
    Term rhs = k(L_c);
    for (u32 j = 0u; j <= 256u; j++) {
      Term r = j == 256u ? rhs : k(32u + j);
      FolLit lit = {pred2(FOL_LAB_EQ, lhs, r), 0u};
      lma_add(s, &lit, 1u);
      cnf_ueq_register(s, j);
      s->cstale[j] = j != 256u;
    }
    CHECK_EQ(s->n_ueq, 257u);
    FolLit test = {pred2(FOL_LAB_EQ, pred2(L_f, k(L_a), k(L_b)), rhs), 0u};
    lma_add(s, &test, 1u);
    CHECK(fol_fgj(s, s->clauses[257], 257u, 0u));
    s->vgen->ct->oom = 1u;
    CHECK(fol_fgj(s, s->clauses[257], 257u, 0u));
  }
  cnf_free(s);

  TEST_BEGIN("fol/fgj-rule-age");
  // A rule is no help to an equation older than itself.
  s = lma_state(0u);
  cnf_set_fd(s, 0u);
  CHECK(!fgj_eq(s, pred1(L_d, pred2(L_f, x, y)), pred1(L_d, pred2(L_f, y, x)), &old));
  CHECK(!fgj_eq(s, pred2(L_f, x, y), pred2(L_f, y, x), &id));
  CHECK(!fol_fgj(s, s->clauses[old], old, 0u));
  CHECK(fgj_eq(s, pred1(L_d, pred2(L_f, x, y)), pred1(L_d, pred2(L_f, y, x)), &id));
  cnf_free(s);
}

// The tree answers "which clauses hold an instance of this pattern" with a
// superset, and exactly for a linear pattern shorter than the cut.
static u8 dt_has_instance(Term pattern, Term t) {
  FolSubst b = {{0}};
  if (term_tag(t) == TAG_CTR && fol_match(pattern, t, &b)) {
    return 1u;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0u;
  }
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    if (dt_has_instance(pattern, term_ctr_at(t, i))) {
      return 1u;
    }
  }
  return 0u;
}

static void dt_insert_all(FolDt *d, Term t, u32 id) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  CHECK(fol_dt_insert(d, t, id));
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    dt_insert_all(d, term_ctr_at(t, i), id);
  }
}

static u8 dt_stop_at(void *ctx, u32 id) {
  return id == *(const u32 *)ctx;
}

static void test_discrimination_tree_order(void) {
  TEST_BEGIN("fol/discrimination-tree-order");
  const u32 pair = 15u;
  Term x = v(0), y = v(1), z = v(2), a = k(L_a), b = k(L_b);
  Term aa = pred2(pair, a, a), ab = pred2(pair, a, b), ba = pred2(pair, b, a);
  Term xy = pred2(pair, x, y), yx = pred2(pair, y, x), xx = pred2(pair, x, x);
  Term both = pred2(pair, aa, aa), mixed = pred2(pair, ab, ba);
  Term patterns[] = {xy, xx, pred2(pair, xy, z), pred2(pair, xx, z),
                     pred2(pair, xy, xy), pred2(pair, xy, yx), both};
  FolDt d = {.numbered = 1u};
  for (u32 i = 0u; i < sizeof patterns / sizeof patterns[0]; i++) {
    CHECK(fol_dt_insert(&d, patterns[i], i));
  }
  u32 all[] = {1u, 0u, 3u, 2u, 5u, 4u, 6u};
  u32 some[] = {0u, 2u, 5u};
  u32 stop = 3u;
  for (u32 pass = 0u; pass < 3u; pass++) {
    CHECK(fol_dt_begin(&d, 7u));
    if (pass == 0u) {
      d.visit = dt_stop_at;
      d.vctx  = &stop;
    }
    fol_dt_generals(&d, pass == 1u ? mixed : both, 0u);
    u32 count = pass == 2u ? 7u : 3u;
    CHECK_EQ(d.n_hits, count);
    CHECK_EQ(d.stop, pass == 0u);
    for (u32 j = 0u; j < count && j < d.n_hits; j++) {
      CHECK_EQ(d.hits[j], pass == 1u ? some[j] : all[j]);
    }
    fol_dt_end(&d);
  }
  // An oversized application under a wildcard sibling still visits
  // every entry of the cut subtree, even with unmatched arguments.
  Term many[FOL_DT_ARGS + 1u];
  for (u32 i = 0u; i <= FOL_DT_ARGS; i++) {
    many[i] = a;
  }
  Term wide = term_new_ctr(L_f, many, FOL_DT_ARGS + 1u);
  CHECK(fol_dt_insert(&d, pred2(pair, wide, a), 7u));
  CHECK(fol_dt_begin(&d, 8u));
  fol_dt_generals(&d, pred2(pair, wide, b), 0u);
  CHECK_EQ(d.n_hits, 2u);
  if (d.n_hits == 2u) {
    CHECK_EQ(d.hits[0], 0u);
    CHECK_EQ(d.hits[1], 7u);
  }
  fol_dt_end(&d);
  fol_dt_free(&d);

  // A wildcard skips the whole left arm while an exact edge consumes
  // its first child. Both paths must retain the final right sibling.
  Term args[FOL_DT_ARGS];
  for (u32 j = 0u; j < FOL_DT_ARGS; j++) {
    args[j] = j == 0u ? ab : b;
  }
  Term full = term_new_ctr(L_f, args, FOL_DT_ARGS);
  args[FOL_DT_ARGS - 1u] = x;
  Term pat = term_new_ctr(L_f, args, FOL_DT_ARGS);
  FolDt tails = {.numbered = 1u};
  CHECK(fol_dt_insert(&tails, pred2(pair, x, b), 0u));
  CHECK(fol_dt_insert(&tails, pred2(pair, pat, x), 1u));
  CHECK(fol_dt_insert(&tails, pred2(pair, full, a), 2u));
  CHECK(fol_dt_insert(&tails, pred2(pair, full, b), 3u));
  for (u32 j = 0u; j < 4u; j++) {
    Term rhs = j < 2u ? b : a;
    Term query = (j & 1u) ? pred2(pair, rhs, full) : pred2(pair, full, rhs);
    CHECK(fol_dt_begin(&tails, 4u));
    fol_dt_generals(&tails, query, j & 1u);
    CHECK_EQ(tails.n_hits, j < 2u ? 3u : 1u);
    if (j < 2u && tails.n_hits == 3u) {
      CHECK_EQ(tails.hits[0], 0u);
      CHECK_EQ(tails.hits[1], 1u);
      CHECK_EQ(tails.hits[2], 3u);
    } else if (tails.n_hits == 1u) {
      CHECK_EQ(tails.hits[0], 2u);
    }
    fol_dt_end(&tails);
  }
  fol_dt_free(&tails);

  // Many narrow branches need no hash slots. Promote the children of
  // a node together when the ninth constructor arrives.
  FolDt index = {.numbered = 1u};
  u32 fan = FOL_DT_SCAN + 1u;
  for (u32 j = 0u; j < fan; j++) {
    for (u32 i = 0u; i < 6u; i++) {
      Term p = pred2(pair, k(30u + i), k(40u + j));
      CHECK(fol_dt_insert(&index, p, fan * i + j));
    }
    if (j + 1u == FOL_DT_SCAN) {
      CHECK_EQ(index.cap_hash, 0u);
    }
  }
  CHECK_EQ(index.n_hash, 6u * fan);
  for (u32 i = 0u; i < 6u; i++) {
    for (u32 j = 0u; j <= fan; j++) {
      Term p = pred2(pair, k(30u + i), k(40u + j));
      CHECK(fol_dt_begin(&index, 6u * fan));
      fol_dt_generals(&index, p, 0u);
      CHECK_EQ(index.n_hits, j < fan);
      if (index.n_hits == 1u) {
        CHECK_EQ(index.hits[0], fan * i + j);
      }
      fol_dt_end(&index);
    }
  }
  fol_dt_free(&index);
}

static void test_discrimination_tree(void) {
  TEST_BEGIN("fol/discrimination-tree");
  const u32 pair = 15u;
  Term x = v(0), y = v(1), a = k(L_a), b = k(L_b);
  Term leaves[] = {x, y, a, b, pred1(L_f, a), pred1(L_f, x), pred2(pair, a, b), pred2(pair, x, x)};
  Term stored[64];
  u32  n = 0u;
  for (u32 i = 0u; i < 8u; i++) {
    for (u32 j = 0u; j < 8u; j++) {
      stored[n++] = pred2(pair, pred1(L_f, leaves[i]), leaves[j]);
    }
  }
  Term deep = a;
  for (u32 i = 0u; i < 40u; i++) {
    deep = pred2(pair, deep, pred1(L_f, b));
  }
  FolDt d = {0};
  CHECK(!fol_dt_begin(&d, 64u));
  for (u32 id = 0u; id < n; id++) {
    dt_insert_all(&d, stored[id], id);
  }
  dt_insert_all(&d, deep, n);
  Term p0 = v(128), p1 = v(129);
  Term patterns[] = {
    pred1(L_f, p0), pred1(L_f, a), pred1(L_f, pred1(L_f, p0)), pred2(pair, p0, p1),
    pred2(pair, pred1(L_f, p0), b), pred2(pair, pred1(L_f, pred2(pair, p0, p1)), p1),
    pred2(pair, p0, p0), pred2(pair, pred1(L_f, p0), p0), pred2(pair, a, pred1(L_f, b)),
    pred2(pair, pred2(pair, p0, pred1(L_f, b)), pred1(L_f, b)), pred1(L_c, p0), k(L_c),
  };
  u8 linear[] = {1u, 1u, 1u, 1u, 1u, 0u, 0u, 0u, 1u, 1u, 1u, 1u};
  for (u32 q = 0u; q < sizeof patterns / sizeof patterns[0]; q++) {
    CHECK(fol_dt_begin(&d, n + 1u));
    CHECK(!fol_dt_begin(&d, n + 1u));
    fol_dt_instances(&d, patterns[q], 1u);
    for (u32 id = 0u; id <= n; id++) {
      u8 want = dt_has_instance(patterns[q], id < n ? stored[id] : deep);
      u8 got  = fol_dt_marked(&d, id) & 1u;
      CHECK(got >= want);
      if (linear[q] && id < n) {
        CHECK_EQ(got, want);
      }
    }
    fol_dt_end(&d);
  }
  // Two directions are kept apart, and an old query's marks do not survive.
  CHECK(fol_dt_begin(&d, n + 1u));
  fol_dt_instances(&d, pred1(L_f, a), 1u);
  fol_dt_instances(&d, pred2(pair, a, b), 2u);
  u32 both = 0u;
  for (u32 id = 0u; id < n; id++) {
    u8 m = fol_dt_marked(&d, id);
    CHECK_EQ(m & 1u, dt_has_instance(pred1(L_f, a), stored[id]));
    CHECK_EQ((m >> 1) & 1u, dt_has_instance(pred2(pair, a, b), stored[id]));
    both += m == 3u;
  }
  CHECK(both > 0u);
  fol_dt_end(&d);
  CHECK(fol_dt_begin(&d, n + 1u));
  for (u32 id = 0u; id <= n; id++) {
    CHECK_EQ(fol_dt_marked(&d, id), 0u);
  }
  fol_dt_end(&d);
  // Generalizations: the stored terms a query is an instance of, each clause once.
  // A numbered tree also compares repeated variables.
  for (u8 numbered = 0u; numbered < 2u; numbered++) {
    FolDt g = {0};
    g.numbered = numbered;
    Term general[] = {
      pred2(pair, x, y), pred2(pair, x, x), pred2(pair, pred1(L_f, x), y), pred2(pair, a, x),
      pred2(pair, pred1(L_f, a), b), pred1(L_f, x), pred2(pair, pred2(pair, x, y), pred1(L_f, b)), deep,
    };
    u32 ng = sizeof general / sizeof general[0];
    for (u32 id = 0u; id < ng; id++) {
      CHECK(fol_dt_insert(&g, general[id], id));
      CHECK(fol_dt_insert(&g, general[id], id));
    }
    for (u32 pass = 0u; pass < 2u; pass++) {
      for (u32 q = 0u; q <= n; q++) {
        Term query = q < n ? stored[q] : deep;
        Term other = query;
        if (pass) {
          Term sides[2] = {term_ctr_at(query, 1u), term_ctr_at(query, 0u)};
          other = term_new_ctr(pair, sides, 2u);
        }
        CHECK(fol_dt_begin(&g, ng));
        fol_dt_generals(&g, query, (u8)pass);
        u8 seen[8] = {0};
        for (u32 h = 0u; h < g.n_hits; h++) {
          CHECK(g.hits[h] < ng);
          CHECK_EQ(seen[g.hits[h]], 0u);
          seen[g.hits[h]] = 1u;
        }
        for (u32 id = 0u; id < ng; id++) {
          FolSubst sb = {{0}};
          u8 want = fol_match(thvm_rename_vars(general[id], FOL_RENAME_OFFSET), other, &sb);
          CHECK(seen[id] >= want);
          // Only a repeated variable or the cut may add a candidate.
          if ((numbered || id != 1u) && id != 7u && q < n) {
            CHECK_EQ(seen[id], want);
          }
        }
        fol_dt_end(&g);
      }
    }
    fol_dt_free(&g);
  }
  // The deep term passes the cut: it stays a candidate for a pattern that agrees up to there.
  Term deep_pattern = p0;
  for (u32 i = 0u; i < 40u; i++) {
    deep_pattern = pred2(pair, deep_pattern, pred1(L_f, b));
  }
  CHECK(fol_dt_begin(&d, n + 1u));
  fol_dt_instances(&d, deep_pattern, 1u);
  CHECK_EQ(fol_dt_marked(&d, n), 1u);
  fol_dt_end(&d);
  fol_dt_free(&d);
}

static void test_term_feature_mask(void) {
  TEST_BEGIN("fol/term-feature-mask");
  const u32 pair = 15u;
  Term x = v(0), y = v(1), a = k(L_a), b = k(L_b);
  Term left  = pred2(pair, pred1(L_f, x), y);
  Term right = pred2(pair, x, pred1(L_f, y));
  u64 ml = 0ull, mr = 0ull;
  cnf_term_sig_d(left, 1u, &ml);
  cnf_term_sig_d(right, 1u, &mr);
  CHECK((ml & ~mr) != 0ull);
  CHECK((mr & ~ml) != 0ull);

  CnfState *s = cnf_init(8u);
  Term choices[] = {v(2), a, pred1(L_f, b), pred2(pair, b, x)};
  for (u32 i = 0u; i < 4u; i++) {
    for (u32 j = 0u; j < 4u; j++) {
      Term t = pred2(pair, pred1(L_f, choices[i]), choices[j]);
      Term u = pred1(L_f, t);
      FolLit lit = {pred2(FOL_LAB_EQ, a, u), 1u};
      FolClause c = {&lit, 1u};
      CnfClauseSig sig;
      cnf_clause_sig(s, &c, &sig);
      CHECK_EQ(sig.weight, cnf_clause_weight(&c));
      CHECK_EQ(ml & ~sig.funmask, 0ull);
      lit.atom = pred2(FOL_LAB_EQ, u, a);
      CnfClauseSig flipped;
      cnf_clause_sig(s, &c, &flipped);
      CHECK_EQ(flipped.funmask, sig.funmask);
    }
  }
  // Compare to the full matcher even when a pattern variable is repeated.
  u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi, sym = g_fol_eq_sym;
  fol_set_tyeq_range(5u, 7u);
  g_fol_eq_sym = 1u;
  Term rep = pred2(pair, pred1(L_f, x), x);
  Term z = v(2);
  Term terms[] = {pred2(pair, pred1(L_f, z), z), pred2(pair, pred1(L_f, a), b),
                  pred2(pair, z, pred1(L_f, z)), z};
  u32 labels[] = {FOL_LAB_EQ, 5u, 6u};
  for (u32 p = 0u; p < 3u; p++) {
    FolLit rule = {pred2(labels[p], rep, a), 1u};
    FolClause pat = {&rule, 1u};
    CnfClauseSig need;
    cnf_clause_sig(s, &pat, &need);
    for (u32 q = 0u; q < 3u; q++) {
      for (u32 i = 0u; i < 4u; i++) {
        FolLit subj = {pred2(labels[q], a, terms[i]), 1u};
        FolClause target = {&subj, 1u};
        CnfClauseSig have;
        cnf_clause_sig(s, &target, &have);
        u8 match = fol_subsumes(&pat, &target);
        CHECK_EQ(match, p == q && i == 0u);
        CHECK(!match || !(need.funmask & ~have.funmask));
        if (i == 3u || p != q) {
          CHECK((need.funmask & ~have.funmask) != 0ull);
        }
      }
    }
  }
  g_fol_eq_sym = sym;
  fol_set_tyeq_range(lo, hi);
  cnf_free(s);

  // An unvisited suffix may contain any rewrite pattern.
  Term deep = left;
  for (u32 i = 0u; i < CNF_TERM_MAX_DEPTH; i++) {
    deep = pred1(L_f, deep);
  }
  u64 md = 0ull;
  cnf_term_sig_d(deep, 1u, &md);
  CHECK_EQ(md, ~0ull);
}

static Term mask_pair(Term x, Term y) {
  return pred2(15u, pred1(L_f, x), pred1(L_f, y));
}

static void test_rewrite_root(void) {
  TEST_BEGIN("fol/rewrite-root");
  Term x = v(FOL_RENAME_OFFSET), y = v(FOL_RENAME_OFFSET + 1u);
  Term a = k(L_a), b = k(L_b), z = v(0);
  Term lhs[] = {x, a, pred1(L_f, x), pred2(L_f, x, x), pred2(FOL_LAB_EQ, x, y),
                pred2(5u, x, x), pred2(6u, y, x), pred2(P_R, pred1(L_f, x), x)};
  Term terms[] = {a, b, z, k(L_f), pred1(L_f, a), pred2(L_f, a, b), pred2(L_f, z, z),
                  pred2(FOL_LAB_EQ, a, b), pred2(FOL_LAB_EQ, b, a), pred2(5u, a, a),
                  pred2(5u, a, b), pred2(6u, b, a), pred2(P_R, pred1(L_f, z), z)};
  u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi;
  fol_set_tyeq_range(5u, 7u);
  for (u32 i = 0u; i < sizeof(lhs) / sizeof(*lhs); i++) {
    Term rhs = i == 1u ? b : pred1(L_d, x);
    for (u32 j = 0u; j < sizeof(terms) / sizeof(*terms); j++) {
      FolSubst sub = {{0}};
      Term hit = cnf_rewrite_try_at(NULL, terms[j], lhs[i], rhs);
      if (fol_match(lhs[i], terms[j], &sub)) {
        CHECK(kbo_eq(hit, fol_subst_apply(rhs, &sub)));
      } else {
        CHECK_EQ(hit, terms[j]);
      }
    }
  }
  fol_set_tyeq_range(lo, hi);
  // A root miss must still allow the same rule to rewrite both children.
  Term tree = pred2(P_R, pred1(L_f, a), pred1(L_f, z));
  CHECK(kbo_eq(cnf_rewrite_once(NULL, tree, pred1(L_f, x), x), pred2(P_R, a, z)));
}

static void test_bdem_shared_key(const KboConfig *order) {
  TEST_BEGIN("fol/bdem-shared-key");
  // Both sides index as h(f(_),f(_)). The nested g and j distinguish
  // the two matches, whose ground instances orient in opposite ways.
  Term x = v(0), y = v(1), a = k(L_a), b = k(L_b);
  Term ga = pred1(8u, a), ja = pred1(9u, a), ffb = pred1(L_f, pred1(L_f, b));
  Term left = mask_pair(pred1(8u, x), y), right = mask_pair(y, pred1(9u, x));
  Term eq = pred2(FOL_LAB_EQ, left, right);
  Term targets[] = {mask_pair(ga, b), mask_pair(ffb, ja), mask_pair(a, b)};
  Term expect[] = {mask_pair(b, ja), mask_pair(ga, ffb)};
  for (u32 active = 0u; active < 2u; active++) {
    for (u32 index = 0u; index < 2u; index++) {
      CnfState *s = cnf_init(16u);
      s->idx_on = index;
      cnf_set_kbo(s, order);
      cnf_set_discount(s, active);
      cnf_set_fd(s, 2u);
      cnf_set_bd(s, 0u);
      CHECK_EQ(cnf_ueq_dirs_mode(s, eq, s->bd_mode), 3u);
      for (u32 i = 0u; i < 3u; i++) {
        Term p = pred1(P_P, targets[i]);
        FolClause *c = ar_clause(1u, &p, (u8[]){0u});
        CHECK_EQ(active ? cnf_add_active_axiom(s, c) : cnf_add_clause(s, c), i);
      }
      if (index) {
        u64 need[2] = {0ull, 0ull};
        u64 key = cnf_bdem_best_key(s, left, &need[0]);
        CHECK(key != 0ull);
        CHECK_EQ(key, cnf_bdem_best_key(s, right, &need[1]));
        CHECK_EQ(cnf_bdem_possible(3u, need, s->cfunmask[0]), 1u);
        CHECK_EQ(cnf_bdem_possible(3u, need, s->cfunmask[1]), 2u);
        CHECK_EQ(cnf_bdem_possible(3u, need, s->cfunmask[2]), 0u);
      }
      FolClause *rule = ar_clause(1u, &eq, (u8[]){0u});
      if (active) {
        CHECK_EQ(cnf_add_active_axiom(s, rule), 3u);
      } else {
        CHECK_EQ(cnf_add_clause(s, rule), 3u);
        cnf_backward_demod_once(s, 3u);
      }
      CHECK_EQ(s->n, 6u);
      CHECK(!s->clauses[0] && !s->clauses[1] && s->clauses[2]);
      for (u32 i = 0u; i < 2u; i++) {
        FolClause *c = s->clauses[4u + i];
        CHECK(c && c->n_lits == 1u && kbo_eq(c->lits[0].atom, pred1(P_P, expect[i])));
        CHECK_EQ(s->trace[4u + i].rule, FOL_INF_DEMOD);
        CHECK_EQ(s->trace[4u + i].parent_b, i);
      }
      cnf_free(s);
    }
  }
}

static void test_discount_forward(void) {
  TEST_BEGIN("fol/vgen-discount-forward-demodulation");
  Term a = k(L_a), b = k(L_b), x = v(0);
  Term fa = pred1(L_f, a), fb = pred1(L_f, b);
  Term rule = pred2(FOL_LAB_EQ, pred1(L_f, x), x);
  for (u8 same = 0u; same < 2u; same++) {
    CnfState *s = lma_state(0u);
    cnf_set_discount(s, 1u);
    cnf_set_fd(s, 0u);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:aac=none");
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &rule, (u8[]){0u})), 0u);
    u32 g = cnf_guard_alloc(s, 1u);
    s->cassume[0] = cnf_aset_intern(s, &g, 1u);
    Term target = pred2(P_R, fa, same ? pred1(L_f, a) : fb);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &target, (u8[]){0u})), 1u);
    u32 slot = ~0u;
    CHECK(!cnf_vstep(s, s->clauses[1], 0u, &slot));
    FolClause *d = cnf_vstep_ex(s, s->clauses[1], 0u, &slot, 1u);
    CHECK(d && slot == 0u);
    if (d) {
      Term expect = same ? pred2(P_R, a, a) : pred2(P_R, fa, b);
      CHECK(kbo_eq(d->lits[0].atom, expect));
      fol_clause_free(d);
    }
    s->cpicked[1] = 1u;
    CHECK(cnf_vgen_select(s, 1u));
    CHECK(s->cstale[1] && s->cpark_by[1] == 0u);
    cnf_free(s);
  }
}

static void test_vgen_indexed_subterms(void) {
  TEST_BEGIN("fol/vgen-indexed-subterms");
  CnfState *s = lma_state(0u);
  CnfVgen *vg = s->vgen;
  Term a = k(L_a), b = k(L_b);
  Term fa = pred1(L_f, a), fb = pred1(L_f, b);
  Term atoms[] = {pred1(P_P, fa), pred2(FOL_LAB_EQ, fa, fb)};
  FolClause *c = ar_clause(2u, atoms, (u8[]){0u, 0u});
  CHECK(vg && cnf_vg_grow(vg, 1u));
  if (vg && vg->cap) {
    vg->ord[0] = (u8 *)calloc(4u, 1u);
    u32 n = 0u;
    u32 base = vg->n_tbuf;
    const Term *all = cnf_vg_subs_get(vg, c, 0u, 1u, KBO_UN, &n);
    CHECK(all && n == 4u && all[0] == a && all[1] == fa && all[2] == b && all[3] == fb);
    // The selected literal moved to the front. Its side is still keyed by
    // literal number, even if a later ordering call would disagree.
    vg->ord[0][0] = 1u;
    vg->ord[0][1] = 0u;
    i8 *sides = (i8 *)vg->ord[0] + 2u;
    vg->nsel[0] = 1u;
    cnf_vg_index(s, vg, 0u, c, 1u);
    CHECK_EQ(sides[1], cnf_vg_sides(s, atoms[1]));
    cnf_vg_index(s, vg, 0u, c, 0u);
    sides[0] = KBO_UN;
    sides[1] = KBO_GT;
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 0u), a);
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 1u), fa);
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 2u), 0u);
    sides[1] = KBO_LT;
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 0u), b);
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 1u), fb);
    sides[1] = KBO_UN;
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 3u), fb);
    CHECK_EQ(vg->subs.n_used, 3u);
    CHECK_EQ(vg->subs.n_pool, 8u);
    vg->subs.gc--;
    CHECK_EQ(cnf_vg_subterm_at(vg, c, 0u, 1u, 1u), fa);
    CHECK_EQ(vg->subs.n_used, 1u);
    CHECK_EQ(vg->subs.n_pool, 4u);
    CHECK_EQ(vg->n_tbuf, base);
  }
  fol_clause_free(c);
  cnf_free(s);
}

static void test_proxy_indexes(void) {
  TEST_BEGIN("fol/equality-proxy-generating-indexes");
  for (u8 discount = 0u; discount <= 1u; discount++) {
    for (u8 br = 0u; br <= 1u; br++) {
      CnfState *s = lma_state(0u);
      cnf_set_discount(s, discount);
      cnf_set_no_br(s, !br);
      cnf_set_bd(s, 0u);
      cnf_set_urr(s, 3u);
      s->proxy_only = 1u;
      FolClause *unit = fol_clause_new(1u);
      unit->lits[0] = (FolLit){pred2(P_R, pred1(L_f, v(0)), k(L_a)), 0u};
      CHECK_EQ(cnf_add_active_axiom(s, unit), 0);
      CHECK(s->idx_on && s->vgen != NULL);
      CHECK_EQ(s->idx_unit.n_used, 1u);
      CHECK_EQ(s->idx_bsub.n_used, 1u);
      CHECK_EQ(s->idx_bdem.n_used, 0u);
      CHECK_EQ(s->idx_sub.n_used, 0u);
      CHECK(s->bdem_dt == NULL);
      CHECK_EQ(s->vgen->sub.root, VT_NONE);
      CHECK_EQ(s->vgen->bd.root, VT_NONE);
      CHECK_EQ(s->vgen->br_n, br + 1u);   // with the units of URR
      CHECK_EQ(s->vgen->ids.n, 0u);
      CHECK_EQ(s->vgen->nsel[0], 1u);
      CHECK(s->status == ATP_RUNNING);

      FolClause *native = fol_clause_new(1u);
      native->lits[0] = (FolLit){pred2(FOL_LAB_EQ, k(L_a), k(L_b)), 0u};
      CHECK_EQ(cnf_add_active_axiom(s, native), -1);
      CHECK(s->status == ATP_ABORTED);
      CHECK_EQ(s->n, 1u);
      cnf_free(s);
    }
  }
}

static void test_paramod_deadline(void) {
  TEST_BEGIN("fol/paramod-deadline-inside-position-scan");
  CnfState *s = cnf_init(32);
  Term eq = pred2(FOL_LAB_EQ, k(L_a), k(L_b));
  Term body = pred1(P_Q, pred1(L_f, k(L_d)));
  CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &eq, (u8[]){0u})), 0);
  CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &body, (u8[]){0u})), 1);
  g_cnf_wall_deadline_us = 1u;
  g_cnf_late_tick = 255u;
  cnf_gen_paramod(s, 0u, 1u);
  CHECK(s->status == ATP_ABORTED && g_cnf_late);
  CHECK_EQ(s->n, 2u);
  cnf_set_wall_deadline(0.0);
  cnf_free(s);
}

static void test_bdem_deadline(void) {
  TEST_BEGIN("fol/bdem-deadline-inside-partner-scan");
  Term target = pred1(P_Q, pred1(L_f, k(L_a)));
  Term rule = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), v(0));
  for (u32 mode = 0u; mode < 3u; mode++) {
    CnfState *s = lma_state(0u);
    cnf_set_bd(s, 0u);
    cnf_set_discount(s, 1u);
    if (mode != 2u) {
      cnf_set_vgen(s, 0u);
      s->idx_on = mode != 0u;
    }
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &target, (u8[]){0u})), 0u);
    if (mode == 2u) {
      cnf_vgen_entry(s);
      CHECK(s->vgen->in_simp[0]);
    }
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &rule, (u8[]){0u})), 1u);
    s->cpicked[1] = 1u;
    g_cnf_wall_deadline_us = 1u;
    g_cnf_late_tick = 255u;
    cnf_backward_demod_once(s, 1u);
    CHECK(s->status == ATP_ABORTED && g_cnf_late);
    CHECK(s->n == 2u && s->clauses[0]);
    CHECK(!s->vgen || !s->vgen->n_pend);
    cnf_set_wall_deadline(0.0);
    cnf_free(s);
  }
}

static void test_discount_bdem(void) {
  TEST_BEGIN("fol/vgen-discount-backward-demodulation");
  Term a = k(L_a), b = k(L_b), x = v(0);
  Term fa = pred1(L_f, a), fb = pred1(L_f, b);
  Term rule = pred2(FOL_LAB_EQ, pred1(L_f, x), x);
  for (u8 cascade = 0u; cascade < 2u; cascade++) {
    CnfState *s = lma_state(0u);
    cnf_set_discount(s, 1u);
    cnf_set_bd(s, 0u);
    Term target = cascade ? pred2(FOL_LAB_EQ, fb, a) : pred2(P_R, fa, fb);
    Term other  = pred2(P_R, a, b);
    Term wait   = pred1(P_Q, fa);
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &target, (u8[]){0u})), 0u);
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &other, (u8[]){0u})), 1u);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &wait, (u8[]){0u})), 2u);
    cnf_vgen_entry(s);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &rule, (u8[]){0u})), 3u);
    s->cage[0] = 3u;
    s->cpicked[3] = 1u;
    CHECK(s->vgen->in_simp[0] && s->vgen->in_simp[1]);
    CHECK(!s->vgen->in_simp[2] && !s->vgen->in_simp[3]);
    CHECK(cnf_park(s, 1u));
    CHECK(!s->vgen->in_simp[1]);
    cnf_model_changed(s, 1u);
    CHECK(!s->cpicked[1] && !s->vgen->in_simp[1]);
    s->cpicked[1] = 1u;
    CHECK_EQ(cnf_activate_clause(s, 1u), ATP_RUNNING);
    CHECK(s->vgen->in_simp[1]);
    cnf_backward_demod(s, 3u);
    CHECK(!s->clauses[0] && !s->vgen->in_simp[0]);
    CHECK_EQ(s->vgen->n_pend, 1u);
    CHECK_EQ(cnf_activate_clause(s, 3u), ATP_RUNNING);
    CHECK(s->vgen->in_simp[3]);
    CHECK_EQ(cnf_end_step(s), ATP_RUNNING);
    CHECK_EQ(s->vgen->n_pend, 0u);
    CHECK_EQ(s->n, 5u);
    CHECK(s->clauses[1] && s->clauses[2]);
    if (s->n == 5u && s->clauses[4]) {
      CHECK(!s->cpicked[4] && !s->vgen->in_simp[4]);
      CHECK_EQ(s->cage[4], 3u);
      CHECK_EQ(s->trace[4].parent_b, 0u);
      Term got = s->clauses[4]->lits[0].atom;
      if (cascade) {
        CHECK(kbo_eq(got, pred2(FOL_LAB_EQ, a, b)) || kbo_eq(got, pred2(FOL_LAB_EQ, b, a)));
      } else {
        CHECK(kbo_eq(got, pred2(P_R, a, fb)) || kbo_eq(got, pred2(P_R, fa, b)));
      }
    }
    cnf_free(s);
  }
}

static void test_vgen_prc_variables(void) {
  TEST_BEGIN("fol/vgen-partial-redundancy-variables");
  for (u32 bank = 0u; bank < 2u; bank++) {
    CnfState *s  = lma_state(0u);
    CnfVgen  *vg = s->vgen;
    vg->prc = 1u;
    lma_add(s, (FolLit[]){{pred2(P_P, v(0u), pred2(L_f, v(1u), v(2u))), 1u}}, 1u);
    FolLit lit = {pred2(P_P, v(0u), v(2u)), 1u};
    FolClause sparse = {.lits = &lit, .n_lits = 1u};
    FolLit other = {pred1(P_Q, k(L_a)), 0u};
    FolClause from = {.lits = &other, .n_lits = 1u};
    FolSubst sb = {{0}};
    u32 off = bank ? CNF_VG_OFF : 0u;
    cnf_vg_ren_reset(vg);
    cnf_vg_pr_insert(vg, 0u, s->clauses[0], off, &sb, &from, 0u);
    // ConstraintIndex visits slots 1 (X2), 2 (X0) and 3 (X1).
    CHECK_EQ(vg->ren[off + 2u], 0u);
    CHECK_EQ(vg->ren[off], 1u);
    CHECK_EQ(vg->ren[off + 1u], 2u);
    cnf_vg_ren_reset(vg);
    cnf_vg_pr_insert(vg, 1u, &sparse, off, &sb, &from, 0u);
    CHECK_EQ(vg->n_out, 2u);
    CHECK_EQ(vg->ren[off + 2u], 0u);
    CHECK_EQ(vg->ren[off], 1u);
    CHECK_EQ(vg->ren[off + 1u], ~0u);
    cnf_vg_ren_reset(vg);
    sb.bindings[off + 2u] = pred1(L_f, v(off));
    CHECK(cnf_vg_pr_blocked(vg, 1u, off, &sb));
    CHECK_EQ(vg->n_out, 1u);
    cnf_free(s);
  }
}

static void test_vgen_prc_guard(void) {
  TEST_BEGIN("fol/vgen-partial-redundancy-guards");
  for (u32 sup = 0u; sup < 2u; sup++) {
    for (u32 guard = 0u; guard < 3u; guard++) {
      CnfState *s = lma_state(0u);
      s->vgen->prc = 1u;
      Term a = k(L_a), x = v(0u), fx = pred1(L_f, x), fa = pred1(L_f, a);
      if (sup) {
        lma_add(s, (FolLit[]){{pred1(P_P, fx), 0u}}, 1u);
        lma_add(s, (FolLit[]){{pred2(FOL_LAB_EQ, fa, a), 0u}}, 1u);
      } else {
        lma_add(s, (FolLit[]){{pred1(P_P, x), 1u}, {pred1(P_Q, v(1u)), 1u}}, 2u);
        lma_add(s, (FolLit[]){{pred1(P_P, a), 0u}}, 1u);
      }
      cnf_set_avatar(s, 1u);
      if (guard) {
        u32 g = cnf_guard_alloc(s, 1u);
        s->cassume[guard - 1u] = cnf_aset_intern(s, &g, 1u);
      }
      if (sup) {
        Term eq = s->clauses[1]->lits[0].atom;
        u32 es  = kbo_eq(term_ctr_at(eq, 0u), fa) ? 0u : 1u;
        cnf_vg_perform(s, s->vgen, 0u, s->clauses[0], 0u, fx, 1u, s->clauses[1], 0u, es, 1u);
      } else {
        cnf_vg_resolution(s, s->vgen, 0u, s->clauses[0]);
      }
      // A conditional side premise cannot make this instance
      // permanently redundant once its branch closes.
      u8 recorded = s->vgen->pr != NULL && s->vgen->pr[0] != NULL;
      if (recorded != (guard != 2u)) {
        printf("  partial redundancy with superposition %u guard %u\n", sup, guard);
      }
      CHECK_EQ(recorded, guard != 2u);
      cnf_free(s);
    }
  }
}

static void test_vgen_equality_sorts(void) {
  TEST_BEGIN("fol/vgen-equality-sorts");
  u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi;
  fol_set_tyeq_range(5u, 7u);
  for (u32 label = 5u; label < 7u; label++) {
    CnfState *s = lma_state(0u);
    Term a = k(L_a), b = k(L_b);
    // The predicate fixes the numbering, so admission reverses Y = X.
    lma_add(s, (FolLit[]){{pred2(P_R, v(0), v(1)), 1u}, {pred2(label, v(1), v(0)), 0u}}, 2u);
    Term sorted = s->clauses[0]->lits[1].atom;
    CHECK(kbo_eq(sorted, pred2(label, v(0), v(1))));
    FolLit reversed = {pred2(label, v(1), v(0)), 1u};
    cnf_vgen_norm_lits(s, &(FolClause){&reversed, 1u});
    CHECK(reversed.sign && kbo_eq(reversed.atom, sorted));
    FolLit lit = {pred2(label, a, v(0)), 1u};
    FolSubst sub = {{0}};
    sub.bindings[0] = b;
    cnf_vg_ren_reset(s->vgen);
    FolLit applied = cnf_vg_lit(s->vgen, lit, 0u, &sub);
    FolLit replaced = cnf_vg_replace_lit(s->vgen, lit, v(0), b);
    CHECK(applied.sign && kbo_eq(applied.atom, pred2(label, a, b)));
    CHECK(replaced.sign && kbo_eq(replaced.atom, pred2(label, a, b)));
    cnf_free(s);

    // Factoring f(a) = a with X = b requires the same equality sort.
    s = lma_state(0u);
    lma_add(s, (FolLit[]){{pred2(5u, pred1(L_f, a), a), 0u}, {pred2(label, v(0), b), 0u}}, 2u);
    cnf_vg_eq_factoring(s, s->vgen, 0u, s->clauses[0]);
    // Both positive equations can be the selected pivot.
    CHECK_EQ(s->vgen->n_pend, label == 5u ? 2u : 0u);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, label == 5u ? 3u : 1u);
    Term fa = pred1(L_f, a);
    FolLit expect[] = {{pred2(5u, a, b), 1u}, {pred2(5u, fa, b), 0u}};
    u32 seen = 0u;
    for (u32 i = 1u; i < s->n; i++) {
      CHECK_EQ(s->trace[i].rule, FOL_INF_EQ_FACTOR);
      expect[1].atom = pred2(5u, fa, b);
      seen |= fol_clause_eq(s->clauses[i], &(FolClause){expect, 2u});
      expect[1].atom = pred2(5u, a, fa);
      seen |= fol_clause_eq(s->clauses[i], &(FolClause){expect, 2u}) << 1;
    }
    CHECK_EQ(seen, label == 5u ? 3u : 0u);
    cnf_free(s);
  }
  fol_set_tyeq_range(lo, hi);
}

static void test_lma(void) {
  TEST_BEGIN("fol/vgen-lma-resolution");
  for (u8 on = 0u; on < 2u; on++) {
    for (u32 g = 0u; g < 2u; g++) {
      // Initially incomparable. Substituting X=a leaves Q(Y) above P(a).
      CnfState *s = lma_state(on);
      s->vgen->prc = 1u;
      lma_add(s, (FolLit[]){{pred1(P_P, v(0)), 1u}, {pred1(P_Q, v(1)), 1u}}, 2u);
      lma_add(s, (FolLit[]){{pred1(P_P, k(L_a)), 0u}}, 1u);
      CHECK_EQ(s->vgen->nsel[0], 2u);
      cnf_vg_resolution(s, s->vgen, g, s->clauses[g]);
      cnf_vg_flush(s, s->vgen);
      CHECK_EQ(s->n, on ? 2u : 3u);
      CHECK_EQ(s->vgen->pr != NULL && s->vgen->pr[0] != NULL, !on);
      if (!on && s->n == 3u) {
        CHECK_EQ(s->trace[2].rule, FOL_INF_RESOLVE);
        CHECK(kbo_eq(s->clauses[2]->lits[0].atom, pred1(P_Q, v(0))));
      }
      cnf_free(s);
    }
  }
  for (u32 mode = 0u; mode < 5u; mode++) {
    CnfState *s = lma_state(1u);
    s->sos_all = 1u;
    cnf_set_rev_pol(s, mode == 1u);
    if (mode == 2u) {
      cnf_set_select(s, CNF_SELECT_VAMP_0);
    } else if (mode == 3u) {
      cnf_set_select(s, CNF_SELECT_VAMP_1003);
    } else if (mode == 4u) {
      cnf_set_vq(s, 2u);
    }
    // Both pivots tie after unification. Only a selection-positive tie blocks.
    lma_add(s, (FolLit[]){{pred2(P_P, v(0), v(1)), 0u}, {pred2(P_P, v(1), v(0)), 0u}}, 2u);
    lma_add(s, (FolLit[]){{pred2(P_P, k(L_a), k(L_a)), 1u}}, 1u);
    CHECK_EQ(s->vgen->nsel[0], 2u);
    cnf_vg_resolution(s, s->vgen, 0u, s->clauses[0]);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, mode == 0u ? 2u : 4u);
    cnf_free(s);
  }
  TEST_BEGIN("fol/vgen-lma-unary");
  {
    CnfState *s = lma_state(1u);
    Term a = k(L_a);
    lma_add(s, (FolLit[]){{pred2(P_P, v(0), a), 0u}, {pred2(P_P, a, v(0)), 0u}}, 2u);
    CHECK_EQ(s->vgen->nsel[0], 2u);
    cnf_vg_factoring(s, s->vgen, 0u, s->clauses[0]);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, 2u);
    cnf_free(s);
  }
  for (u8 on = 0u; on < 2u; on++) {
    Term a = k(L_a), b = k(L_b), c = k(L_c);
    Term fx = pred1(L_f, v(0)), fa = pred1(L_f, a);
    Term gy = pred2(15u, v(1), b);
    CnfState *s = lma_state(on);
    lma_add(s, (FolLit[]){{pred2(P_P, v(0), a), 0u}, {pred2(P_P, a, v(0)), 0u},
                           {pred2(P_Q, v(1), b), 0u}}, 3u);
    CHECK_EQ(s->vgen->nsel[0], 3u);
    cnf_vg_factoring(s, s->vgen, 0u, s->clauses[0]);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, on ? 1u : 2u);
    cnf_free(s);
    s = lma_state(on);
    cnf_set_select(s, CNF_SELECT_E_30);
    lma_add(s, (FolLit[]){{pred2(0u, fx, fa), 1u}, {pred2(0u, gy, c), 1u}}, 2u);
    CHECK_EQ(s->vgen->nsel[0], 2u);
    cnf_vg_eq_resolution(s, s->vgen, 0u, s->clauses[0]);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, on ? 1u : 2u);
    cnf_free(s);
    s = lma_state(on);
    s->sos_all = 1u;
    lma_add(s, (FolLit[]){{pred2(0u, fx, b), 0u}, {pred2(0u, fa, c), 0u},
                           {pred2(0u, gy, pred2(15u, a, a)), 0u}}, 3u);
    CHECK_EQ(s->vgen->nsel[0], 3u);
    cnf_vg_eq_factoring(s, s->vgen, 0u, s->clauses[0]);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, on ? 1u : 3u);
    cnf_free(s);
  }
  TEST_BEGIN("fol/vgen-index-remove-unordered");
  {
    // Past the wall the path ordering calls every pair incomparable
    // (lpo_deadline_fired). A clause leaving the generating indices takes out
    // what it put in while the ordering still answered: the subterms of the
    // larger side only.
    CnfState *s = lma_state(0u);
    lma_add(s, (FolLit[]){{pred2(0u, pred1(L_f, pred1(L_f, k(L_a))), k(L_a)), 0u}}, 1u);
    lma_add(s, (FolLit[]){{pred2(0u, k(L_a), pred1(L_f, k(L_b))), 1u}}, 1u);
    CHECK(s->vgen->sub.root != VT_NONE);
    CHECK(s->vgen->lhs.root != VT_NONE);
    s->cnf_kbo = NULL;
    CHECK_EQ(cnf_compare(s, pred1(L_f, k(L_a)), k(L_a)), KBO_UN);
    cnf_retire(s, 0u);
    cnf_retire(s, 1u);
    CHECK_EQ(s->vgen->sub.root, VT_NONE);
    CHECK_EQ(s->vgen->lhs.root, VT_NONE);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vgen-lma-superposition");
  for (u8 selected = 0u; selected < 2u; selected++) {
    CnfState *s = lma_state(1u);
    cnf_set_select(s, CNF_SELECT_E_30);
    s->sims_off = 1u;
    Term a = pred1(L_f, pred1(L_f, k(L_a))), b = k(L_b);
    Term larger = pred1(P_P, pred1(L_f, a)), smaller = pred1(P_P, k(L_c));
    lma_add(s, (FolLit[]){{selected ? smaller : larger, 0u}, {pred1(P_P, a), 1u},
                           {selected ? larger : smaller, 1u}}, 3u);
    lma_add(s, (FolLit[]){{pred2(0u, a, b), 0u}}, 1u);
    CHECK_EQ(s->vgen->nsel[0], 2u);
    CHECK_EQ(s->vgen->ord[0][1], 2u);
    u32 es = kbo_eq(term_ctr_at(s->clauses[1]->lits[0].atom, 0), a) ? 0u : 1u;
    cnf_vg_perform(s, s->vgen, 0u, s->clauses[0], 1u, a, 1u, s->clauses[1], 0u, es, 1u);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, selected ? 2u : 3u);
    cnf_free(s);
  }
  for (u32 mode = 0u; mode < 4u; mode++) {
    CnfState *s = lma_state(mode != 0u);
    s->sos_all = 1u;
    s->sims_off = mode == 1u;
    Term a = pred1(L_f, pred1(L_f, k(L_a))), b = k(L_b);
    // P(f(b)) is below P(f(f(a))) but above its rewritten instance P(b).
    lma_add(s, (FolLit[]){{pred1(P_P, a), 0u}, {pred1(P_P, pred1(L_f, a)), 0u}}, 2u);
    lma_add(s, (FolLit[]){{pred2(0u, a, b), 0u}}, 1u);
    u32 es = kbo_eq(term_ctr_at(s->clauses[1]->lits[0].atom, 0), a) ? 0u : 1u;
    cnf_vg_perform(s, s->vgen, 0u, s->clauses[0], 0u, a, 1u, s->clauses[1], 0u, es, mode & 1u);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, mode == 1u ? 2u : 3u);
    cnf_free(s);
  }
  for (u8 on = 0u; on < 2u; on++) {
    CnfState *s = lma_state(on);
    s->sos_all = 1u;
    Term b = k(L_b), fa = pred1(L_f, k(L_a)), fx = pred1(L_f, v(0));
    lma_add(s, (FolLit[]){{pred1(P_P, fa), 0u}}, 1u);
    lma_add(s, (FolLit[]){{pred2(0u, fx, b), 0u}, {pred2(0u, fa, b), 0u}}, 2u);
    u32 es = kbo_eq(term_ctr_at(s->clauses[1]->lits[0].atom, 0), fx) ? 0u : 1u;
    cnf_vg_perform(s, s->vgen, 0u, s->clauses[0], 0u, fa, 1u, s->clauses[1], 0u, es, 1u);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->n, on ? 2u : 3u);
    cnf_free(s);
  }
}

static u8 lrs_record_pick(void *ctx, u32 selections, u32 *reach) {
  (void)reach;
  *(u32 *)ctx = selections;
  return 0u;
}

static void test_lrs_selection(void) {
  TEST_BEGIN("fol/lrs-counts-current-selection");
  CnfState *s = lma_state(0u);
  cnf_set_select(s, CNF_SELECT_NEGATIVE);
  cnf_set_awr(s, 0u, 1u);
  cnf_set_lrs(s, 1u);
  s->lrs_joint = 2u;
  u32 sampled = 0u;
  s->lrs_est = lrs_record_pick;
  s->lrs_est_ctx = &sampled;
  for (u32 i = 0u; i < 9u; i++) {
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, (Term[]){k(i + 3u)}, (u8[]){0u})), i);
  }
  Term fact = pred1(P_P, k(12u));
  Term rule[] = {pred1(P_P, v(0)), pred1(P_Q, v(0))};
  CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &fact, (u8[]){0u})), 9u);
  CHECK_EQ(cnf_add_clause(s, ar_clause(2u, rule, (u8[]){1u, 0u})), 10u);
  for (u32 i = 0u; i < 10u; i++) {
    CHECK_EQ(cnf_step(s), ATP_RUNNING);
  }
  s->lrs_pops = 499u;
  cnf_vg_lrs_popped(s);
  CHECK_EQ(s->lrs_pops, 499u);
  // Selection 11 generates Q(12). Its turn is inside cnf_step.
  CHECK_EQ(cnf_step(s), ATP_RUNNING);
  CHECK_EQ(s->n, 12u);
  CHECK_EQ(sampled, 11u);
  CHECK_EQ(s->lrs_pops, 0u);
  sampled = 0u;
  s->lrs_wcap = 100u;
  for (u32 i = 0u; i < 50u; i++) {
    cnf_vg_lrs_popped(s);
  }
  CHECK_EQ(sampled, 0u);
  cnf_vg_lrs_popped(s);
  CHECK_EQ(sampled, 11u);
  cnf_free(s);
}

static CnfState *lrs_split_state(u8 layered, u8 nested) {
  CnfState *s = cnf_init(64);
  cnf_set_vq(s, 2u);
  cnf_set_awr(s, 1u, 3u);
  cnf_set_lrs(s, 1u);
  s->lrs_joint = 2u;
  s->lrs_admission = 1u;
  CnfSqCfg sl = {.on = 1u, .layered = layered ? 1u : 2u, .ncut = 2u,
                 .cut = {1, 3}, .nratio = 3u, .ratio = {2, 1, 3}};
  CnfSqCfg pl = {.on = 1u};
  CHECK(cnf_set_split_queues(s, nested ? &pl : NULL, &sl, NULL));
  for (u32 i = 0u; i < 19u; i++) {
    cnf_set_queue_sine(s, (u8)((i * 3u) % 7u));
    cnf_set_input_age(s, (i * 7u) % 11u);
    FolClause *c = fol_clause_new(1u);
    c->lits[0] = (FolLit){.atom = pred1(P_P, k(100u + i)), .sign = i & 1u};
    CHECK_EQ(cnf_add_clause(s, c), (i32)i);
    s->cpri[i] = 1u + (i * 13u) % 19u;
  }
  CHECK(cnf_sq_flush(s));
  s->cstale[3] = 1u;
  s->cstale[11] = 1u;
  return s;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("fol/abandoned-skolemization-leaves-no-scope");
  {
    u64 mark = HEAP_NEXT;
    Term big = pred2(P_R, v(3), v(4));
    for (u32 i = 0u; i < 17u; i++) {
      big = fol_mk_and(big, big);
    }
    fol_set_poll(cut_in_scope);
    volatile int cut = 1;
    if (setjmp(g_cut_jb) == 0) {
      fol_skolemize(fol_mk_ex(v(3), fol_mk_ex(v(4), big)));
      cut = 0;
    }
    CHECK(cut);
    fol_set_poll(NULL);
    HEAP_NEXT = mark;
    // The same variable, bound by a universal: it stays a variable.
    Term body = fol_mk_and(pred2(P_R, v(3), v(4)), pred2(P_R, v(3), v(5)));
    Term n = fol_skolemize(fol_mk_all(v(3), fol_mk_ex(v(4), fol_mk_ex(v(5), body))));
    for (u32 i = 0u; i < 2u; i++) {
      Term r = term_ctr_at(n, i);
      CHECK(term_ctr_at(r, 0u) == v(3));
      CHECK(term_tag(term_ctr_at(r, 1u)) == TAG_CTR && term_ctr_at(term_ctr_at(r, 1u), 0u) == v(3));
    }
  }

  TEST_BEGIN("fol/vgen-shuffle-only-this-batch");
  {
    u32 order[3][16];
    for (u32 pass = 0u; pass < 3u; pass++) {
      CnfVgNew e[18] = {0};
      u32 state = pass == 0u ? 0u : 37u;
      for (u32 i = 0u; i < 18u; i++) {
        e[i] = (CnfVgNew){.num = i, .pa = 2u * i, .at = 5u * i, .fd = 9u * i};
      }
      CnfVgen vg = {.pend = e, .n_pend = 17u, .shuffle = state};
      cnf_vg_queue_order(NULL, &vg, 1u);
      CHECK_EQ(e[0].num, 0u);
      CHECK_EQ(e[17].num, 17u);
      u32 seen = 0u;
      for (u32 i = 0u; i < 16u; i++) {
        CnfVgNew q = e[i + 1u];
        order[pass][i] = (u32)q.num;
        CHECK(q.num > 0u && q.num <= 16u);
        CHECK(q.pa == 2u * q.num && q.at == 5u * q.num && q.fd == 9u * q.num);
        seen |= 1u << (q.num & 31u);
        if (!pass) {
          CHECK_EQ(q.num, 16u - i);
        }
      }
      CHECK_EQ(seen, 0x1fffeu);
    }
    CHECK(memcmp(order[0], order[1], sizeof(order[0])) != 0);
    CHECK(memcmp(order[1], order[2], sizeof(order[1])) == 0);
  }

  TEST_BEGIN("fol/set-of-support-active-axiom");
  {
    CnfState *s = cnf_init(1);
    s->sos_on = 1u;
    cnf_set_discount(s, 1u);
    Term atom = pred1(P_P, k(L_a));
    FolClause *axiom = fol_clause_new(1);
    axiom->lits[0] = (FolLit){.atom = atom, .sign = 0u};
    CHECK_EQ(cnf_add_active_axiom(s, axiom), 0);
    CHECK_EQ(s->n_active, 1);
    CHECK_EQ(s->step, 0);
    FolClause *goal = fol_clause_new(1);
    goal->lits[0] = (FolLit){.atom = atom, .sign = 1u};
    CHECK_EQ(cnf_add_clause_goal(s, goal, 1u), 1);
    CHECK_EQ(cnf_step(s), ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/set-of-support-all-active-literals");
  for (u8 all = 0u; all <= 1u; all++) {
    CnfState *s = cnf_init(10);
    s->sos_on = 1u;
    s->sos_all = all;
    cnf_set_discount(s, 1u);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_a));
    FolClause *rule = fol_clause_new(2u);
    rule->lits[0] = (FolLit){.atom = p, .sign = 1u};
    rule->lits[1] = (FolLit){.atom = q, .sign = 0u};
    CHECK_EQ(cnf_add_active_axiom(s, rule), 0);
    FolClause *fact = fol_clause_new(1u);
    fact->lits[0] = (FolLit){.atom = p, .sign = 0u};
    CHECK_EQ(cnf_add_active_axiom(s, fact), 1);
    FolClause *goal = fol_clause_new(1u);
    goal->lits[0] = (FolLit){.atom = q, .sign = 1u};
    CHECK_EQ(cnf_add_clause_goal(s, goal, 1u), 2);
    // Force the index to rebuild from the policy and the stored input roles.
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    AtpStatus status = ATP_RUNNING;
    while (status == ATP_RUNNING) {
      status = cnf_step(s);
    }
    CHECK_EQ(status, all ? ATP_PROVED : ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/set-of-support-theory");
  // sos=theory: a theory axiom starts active with all its literals selected
  // (sosts=on), and clauses of the problem combine without a goal.
  for (u8 mode = 1u; mode <= 2u; mode++) {
    for (u8 vgen = 0u; vgen < 2u; vgen++) {
      CnfState *s = cnf_init(32);
      s->sos_on = s->sos_all = mode;
      cnf_set_vgen(s, vgen);
      cnf_set_select(s, CNF_SELECT_NEGATIVE);
      Term p = pred1(P_P, k(L_a)), q = pred1(P_Q, k(L_a)), r = pred1(P_P, k(L_b));
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){q, r}, (u8[]){1u, 0u})), 0);
      CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){p, q}, (u8[]){1u, 0u})), 1);
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &p, (u8[]){0u})), 2);
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &r, (u8[]){1u})), 3);
      CHECK(cnf_total_sos(s, 0u));
      CHECK_EQ(cnf_total_sos(s, 1u), mode == 1u);
      CHECK_EQ(cnf_run(s), mode == 2u ? ATP_PROVED : ATP_QUEUE_EMPTY);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/theory-age-limit");
  for (u32 limit = 0u; limit < 3u; limit++) {
    // p0, p0 => p1, p1 => p2 from the theory: p1 has age 1, p2 age 2.
    CnfState *s = cnf_init(32);
    s->theory_age = limit;
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    Term at[] = {pred1(P_P, k(L_a)), pred1(P_P, k(L_b)), pred1(P_P, k(L_c))};
    CHECK_EQ(cnf_add_clause_goal(s, ar_clause(1u, &at[0], (u8[]){0u}), CNF_THEORY_AXIOM), 0);
    CHECK_EQ(cnf_add_clause_goal(s, ar_clause(2u, (Term[]){at[0], at[1]}, (u8[]){1u, 0u}), CNF_THEORY_AXIOM), 1);
    CHECK_EQ(cnf_add_clause_goal(s, ar_clause(2u, (Term[]){at[1], at[2]}, (u8[]){1u, 0u}), CNF_THEORY_AXIOM), 2);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    u32 found = 0u;
    for (u32 i = 3u; i < s->n; i++) {
      for (u32 j = 1u; j < 3u; j++) {
        found |= (u32)(s->clauses[i] != NULL && s->clauses[i]->n_lits == 1u &&
                       kbo_eq(s->clauses[i]->lits[0].atom, at[j])) << j;
      }
    }
    CHECK_EQ(found, limit == 1u ? 2u : 6u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/set-of-support-normalized-background");
  ar_setup();
  for (u8 all = 0u; all < 2u; all++) {
    for (u8 delay = 0u; delay < 2u; delay++) {
      for (u8 mode = 0u; mode < 3u; mode++) {
        u8 active = mode == 0u;
        u8 goal   = mode == 1u;
        CnfState *s = cnf_init(16);
        s->sos_on = 1u;
        s->sos_all = all;
        s->norm_ineq = 1u;
        s->la_delay = delay;
        cnf_set_discount(s, 1u);
        cnf_set_select(s, CNF_SELECT_NEGATIVE);
        Term atoms[] = {pred1(P_P, v(0)), pred1(P_Q, v(0)), pred2(AR_LESS, v(0), ar_num(0))};
        FolClause *rule = ar_clause(3u, atoms, (u8[]){1, 0, 0});
        i32 original = -1;
        CHECK_EQ(cnf_add_normalized_input(s, rule, goal, active, &original), 1);
        CHECK_EQ(original, 0);
        CHECK_EQ(s->trace[1].rule, FOL_INF_NORM_INEQ);
        CHECK_EQ(s->cgoal[1], goal);
        CHECK_EQ(s->n_active, active);
        CHECK_EQ(cnf_total_sos(s, 1u), all && active);
        CHECK(cnf_elig(s, 1u, 0u));
        CHECK_EQ(cnf_elig(s, 1u, 1u), all && active);
        CHECK_EQ(cnf_elig(s, 1u, 2u), all && active);
        cnf_set_select(s, CNF_SELECT_NEGATIVE);
        CHECK_EQ(cnf_elig(s, 1u, 1u), all && active);
        cnf_free(s);
      }
    }
  }
  fol_arith_reset();

  TEST_BEGIN("fol/normalize-rational-and-real-inequalities");
  for (int sort = FOL_AR_RAT; sort <= FOL_AR_REAL; sort++) {
    ar_setup();
    const u32 less = 50u, sum = 51u, neg = 52u;
    fol_arith_op(less, sort, FOL_AR_LESS);
    fol_arith_op(sum, sort, FOL_AR_SUM);
    fol_arith_num(53u, &(FolArNum){sort, 0, 1});
    fol_arith_num(54u, &(FolArNum){sort, 1, 2});
    Term zero = k(53u), half = k(54u);
    Term atoms[] = {pred2(less, v(0), half), pred1(P_P, v(0)), pred2(less, half, v(1)),
                    pred2(less, zero, v(0)), pred2(less, zero, v(1))};
    const u8 signs[] = {0u, 1u, 1u, 1u, 0u};
    FolClause *c = ar_clause(5u, atoms, signs);
    CHECK(fol_arith_norm_ineq(c) == NULL);
    fol_arith_op(neg, sort, FOL_AR_NEG);
    FolClause *d = fol_arith_norm_ineq(c);
    CHECK(d && d->n_lits == 5u);
    if (d && d->n_lits == 5u) {
      Term expected[] = {pred2(less, zero, pred2(sum, half, pred1(neg, v(0)))), atoms[1],
                         pred2(less, zero, pred2(sum, v(1), pred1(neg, half))), atoms[3], atoms[4]};
      for (u32 j = 0u; j < 5u; j++) {
        CHECK(d->lits[j].sign == signs[j] && term_eq_struct(d->lits[j].atom, expected[j]));
        CHECK(c->lits[j].atom == atoms[j] && c->lits[j].sign == signs[j]);
      }
      CHECK(fol_arith_norm_ineq(d) == NULL);
    }
    fol_clause_free(d);
    fol_clause_free(c);
    for (u8 mode = 0u; mode < 4u; mode++) {
      CnfState *s = cnf_init(16);
      s->ev_mode = mode == 3u;
      s->norm_ineq = mode == 3u ? 1u : mode;
      Term atom = pred2(less, v(0), zero);
      c = ar_clause(1u, &atom, (u8[]){1u});
      i32 original = -1;
      i32 id = cnf_add_normalized_input(s, c, 1u, 0u, &original);
      CHECK_EQ(original, 0);
      CHECK_EQ(id, mode == 3u ? 0u : mode);
      if (id > 0) {
        CHECK_EQ(s->trace[1].rule, FOL_INF_NORM_INEQ);
        CHECK_EQ(s->trace[1].parent_a, 0u);
        CHECK(s->clauses[id]->lits[0].sign);
      }
      if (id == 2) {
        CHECK_EQ(s->trace[2].rule, FOL_INF_EVAL);
        CHECK_EQ(s->trace[2].parent_a, 1u);
        CHECK(term_eq_struct(s->clauses[2]->lits[0].atom, pred2(less, zero, pred1(neg, v(0)))));
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/evaluate-normalized-input");
  ar_setup();
  for (u8 active = 0u; active < 2u; active++) {
    CnfState *s = cnf_init(16);
    cnf_set_retain_dead(s);
    cnf_set_input_age(s, 7u);
    s->sos_on = active;
    s->sos_all = active;
    s->norm_ineq = 2u;
    Term side = pred1(P_P, ar_sum(v(0), ar_num(0)));
    Term atoms[] = {side, pred2(AR_LESS, v(0), ar_num(0)), pred2(AR_LESS, v(0), ar_num(3))};
    FolClause *rule = ar_clause(3u, atoms, (u8[]){0u, 0u, 1u});
    i32 original = -1;
    i32 id = cnf_add_normalized_input(s, rule, !active, active, &original);
    CHECK_EQ(original, 0);
    CHECK_EQ(id, 2);
    if (id == 2) {
      CHECK_EQ(s->trace[1].rule, FOL_INF_NORM_INEQ);
      CHECK_EQ(s->trace[1].parent_a, 0u);
      CHECK_EQ(s->trace[2].rule, FOL_INF_EVAL);
      CHECK_EQ(s->trace[2].parent_a, 1u);
      CHECK_EQ(s->trace[2].parent_b, FOL_NO_PARENT);
      CHECK(s->clauses[0] == NULL && s->clauses[1] == NULL);
      CHECK(cnf_clause_at(s, 0u) == rule && cnf_clause_at(s, 1u) != NULL);
      CHECK_EQ(s->cage[2], 7u);
      CHECK_EQ(s->cgoal[2], !active);
      CHECK_EQ(s->n_active, active);
      CHECK_EQ(cnf_total_sos(s, 2u), active);
      CHECK_EQ(s->clauses[2]->n_lits, 3u);
      Term upper = ar_sum(ar_sum(v(0), ar_num(1)), ar_num(-3));
      Term expected[] = {side, pred2(AR_LESS, ar_num(0), pred1(AR_NEG, v(0))),
                         pred2(AR_LESS, ar_num(0), upper)};
      for (u32 j = 0u; j < 3u; j++) {
        CHECK(!s->clauses[2]->lits[j].sign && term_eq_struct(s->clauses[2]->lits[j].atom, expected[j]));
      }
    }
    cnf_free(s);
  }
  {
    CnfState *s = cnf_init(16);
    s->norm_ineq = 2u;
    Term less = pred2(AR_LESS, v(0), v(1));
    i32 original = -1;
    CHECK_EQ(cnf_add_normalized_input(s, ar_clause(1u, &less, (u8[]){0u}), 1u, 0u, &original), 1);
    CHECK_EQ(s->n, 2u);
    CHECK_EQ(s->trace[1].rule, FOL_INF_NORM_INEQ);
    cnf_free(s);
  }
  fol_arith_reset();

  TEST_BEGIN("fol/empty-clause-detection");
  {
    FolClause *c = fol_clause_new(0);
    CHECK(c != NULL);
    CHECK(fol_clause_is_empty(c));
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/clause-eq-modulo-order");
  {
    // P(a) v ¬Q(b)  ==  ¬Q(b) v P(a)  (multiset of signed atoms).
    FolClause *a = fol_clause_new(2);
    a->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    a->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    FolClause *b = fol_clause_new(2);
    b->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    b->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    CHECK(fol_clause_eq(a, b));
    // Different sign on otherwise-equal atoms => not equal.
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    CHECK(!fol_clause_eq(a, c));
    fol_clause_free(a);
    fol_clause_free(b);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/binary-resolution-ground");
  {
    // C1 = P(a)        (one positive literal)
    // C2 = ¬P(a) v Q(b) (negative P(a), positive Q(b))
    // Resolvent = Q(b).
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r != NULL);
    CHECK(r->n_lits == 1);
    CHECK(r->lits[0].sign == 0);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_Q, k(L_b))));
    fol_clause_free(c1);
    fol_clause_free(c2);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/binary-resolution-with-unification");
  {
    // C1 = P(x)         (variable x)
    // C2 = ¬P(a) v Q(b) (ground)
    // Resolvent (after σ = {x ↦ a}) = Q(b).
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r != NULL);
    CHECK(r->n_lits == 1);
    CHECK(r->lits[0].sign == 0);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_Q, k(L_b))));
    fol_clause_free(c1);
    fol_clause_free(c2);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/resolution-to-empty-clause");
  {
    // C1 = P(a)   C2 = ¬P(a).  Resolvent is the empty clause (FALSE).
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r != NULL);
    CHECK(fol_clause_is_empty(r));
    fol_clause_free(c1);
    fol_clause_free(c2);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/resolution-fails-same-sign");
  {
    // Two positives can't resolve directly.
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r == NULL);
    fol_clause_free(c1);
    fol_clause_free(c2);
  }

  TEST_BEGIN("fol/resolution-fails-non-unifying-atoms");
  {
    // P(a) and ¬P(b): different ground atoms => no unifier => no resolvent.
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 1 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r == NULL);
    fol_clause_free(c1);
    fol_clause_free(c2);
  }

  TEST_BEGIN("fol/resolution-with-shared-vars");
  {
    // C1 = P(x) v Q(x)   (x in both literals)
    // C2 = ¬P(a)
    // Resolvent: Q(x') where x' is the c1-side variable renamed (or
    // not -- here it's the c1's x, since c2 has no vars).
    // After σ = {x ↦ a}, resolvent = Q(a).
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r != NULL);
    CHECK(r->n_lits == 1);
    CHECK(r->lits[0].sign == 0);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_Q, k(L_a))));
    fol_clause_free(c1);
    fol_clause_free(c2);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/factoring");
  {
    // C = P(x) v P(a).  Factor at (0, 1): σ = {x ↦ a}, drop one P-lit.
    // Result = P(a).
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *r = fol_factor(c, 0, 1);
    CHECK(r != NULL);
    CHECK(r->n_lits == 1);
    CHECK(r->lits[0].sign == 0);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_P, k(L_a))));
    fol_clause_free(c);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/factoring-non-unifying");
  {
    // P(a) v P(b): no unifier on distinct grounds.
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 0 };
    FolClause *r = fol_factor(c, 0, 1);
    CHECK(r == NULL);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/factoring-sign-mismatch");
  {
    // P(a) v ¬P(a): opposite signs -- factoring (same-polarity) fails.
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *r = fol_factor(c, 0, 1);
    CHECK(r == NULL);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/two-place-predicate");
  {
    // C1 = R(x, b),  C2 = ¬R(a, y).  σ = {x ↦ a, y ↦ b'} (b in c2 renamed).
    // Actually y in c2 is FVR-id 0 too; after rename y becomes FVR-id
    // (FOL_RENAME_OFFSET).  σ unifies (x, b) with (a, y_renamed):
    //   x ↦ a, y_renamed ↦ b.  Empty resolvent.
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(P_R, v(0), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred2(P_R, k(L_a), v(0)), .sign = 1 };
    FolClause *r = fol_resolve(c1, 0, c2, 0);
    CHECK(r != NULL);
    CHECK(fol_clause_is_empty(r));
    fol_clause_free(c1);
    fol_clause_free(c2);
    fol_clause_free(r);
  }

  // === paramodulation ==========================================

  TEST_BEGIN("fol/paramod-basic");
  {
    // eq_clause = (a = b)        positive equality
    // target    = P(a)
    // path      = [0]            (P's child 0 = a)
    // paramodulant = P(b)
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));      // FOL_LAB_EQ = 0
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    u32 path[1] = { 0u };
    FolClause *p = fol_paramodulate(eqc, 0, /*swap*/ 0, tgt, 0, path, 1);
    CHECK(p != NULL);
    CHECK(p->n_lits == 1);
    CHECK(p->lits[0].sign == 0);
    CHECK(kbo_eq(p->lits[0].atom, pred1(P_P, k(L_b))));
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(p);
  }

  TEST_BEGIN("fol/paramod-ordered-after-unification");
  {
    const u32 weights[16] = { [L_a] = 1u, [L_f] = 1u, [L_d] = 3u };
    const u32 precedence[16] = { [L_a] = 1u, [L_f] = 2u, [L_d] = 3u };
    const KboConfig kbo = {
      .weights = weights, .precedence = precedence, .n_labels = 16, .var_weight = 1u,
    };
    FolOrd ord = { .cmp = paramod_kbo, .ctx = &kbo, .into_eq = 0u };
    FolClause *eqc = fol_clause_new(1);
    FolClause *tgt = fol_clause_new(1);
    Term fx = pred1(L_f, v(0));
    Term fa = pred1(L_f, k(L_a));
    u32 path[] = { 0u };
    eqc->lits[0] = (FolLit){ .atom = pred2(FOL_LAB_EQ, fx, k(L_d)), .sign = 0 };
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, fa), .sign = 0 };
    CHECK(thvm_kbo(fx, k(L_d), &kbo) == KBO_UN);
    CHECK(thvm_kbo(fa, k(L_d), &kbo) == KBO_LT);
    FolClause *result = fol_paramodulate(eqc, 0, 0, tgt, 0, path, 1);
    CHECK(result != NULL);
    fol_clause_free(result);
    result = fol_paramodulate_ordered(eqc, 0, 0, tgt, 0, path, 1, &ord);
    CHECK(result == NULL);
    fol_clause_free(result);

    eqc->lits[0].atom = pred2(FOL_LAB_EQ, fx, v(0));
    tgt->lits[0].atom = pred2(FOL_LAB_EQ, fa, k(L_d));
    result = fol_paramodulate_ordered(eqc, 0, 0, tgt, 0, path, 1, &ord);
    CHECK(result != NULL);
    fol_clause_free(result);
    ord.into_eq = 1u;
    result = fol_paramodulate_ordered(eqc, 0, 0, tgt, 0, path, 1, &ord);
    CHECK(result == NULL);
    fol_clause_free(result);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/paramod-reject-before-copying-unrelated-context");
  {
    Term left = pred1(L_f, k(L_a));
    Term side = pred1(L_f, k(L_b));
    Term rest = v(0);
    for (u32 j = 0u; j < 12u; j++) {
      rest = pred2(L_f, rest, rest);
    }
    FolLit rule = {pred2(FOL_LAB_EQ, left, k(L_b)), 0u};
    FolLit body = {pred2(P_R, side, rest), 0u};
    FolClause eq = {&rule, 1u}, target = {&body, 1u};
    u32 path[] = {0u};
    u64 mark = HEAP_NEXT;
    FolClause *out = fol_paramodulate(&eq, 0u, 0u, &target, 0u, path, 1u);
    CHECK(out == NULL);
    CHECK_EQ(HEAP_NEXT, mark);
    fol_clause_free(out);

    // The target variable is shared with the context, but distinct
    // from the same-numbered variable on the source's right side.
    rule.atom = pred2(FOL_LAB_EQ, left, v(0));
    body.atom = pred2(P_R, pred1(L_f, v(0)), v(0));
    out = fol_paramodulate(&eq, 0u, 0u, &target, 0u, path, 1u);
    CHECK(out && out->n_lits == 1u && kbo_eq(out->lits[0].atom, pred2(P_R, v(0), k(L_a))));
    fol_clause_free(out);
  }

  TEST_BEGIN("fol/paramod-swapped-orientation");
  {
    // eq_clause = (a = b)
    // target    = P(b)
    // path      = [0]
    // With swap=1, use orientation b -> a; paramodulant = P(a).
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 0 };
    u32 path[1] = { 0u };
    FolClause *p = fol_paramodulate(eqc, 0, /*swap*/ 1, tgt, 0, path, 1);
    CHECK(p != NULL);
    CHECK(p->n_lits == 1);
    CHECK(kbo_eq(p->lits[0].atom, pred1(P_P, k(L_a))));
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(p);
  }

  TEST_BEGIN("fol/paramod-with-unification");
  {
    // eq_clause = (f(x) = b)     (with variable x)
    // target    = P(f(a))
    // path      = [0]            (P's child 0 = f(a))
    // unify f(x) with f(a): x ↦ a.  paramodulant = P(b).
    Term f_a = pred1(L_f, k(L_a));
    Term eq_atom = pred2(0u, pred1(L_f, v(0)), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = eq_atom, .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, f_a), .sign = 0 };
    u32 path[1] = { 0u };
    FolClause *p = fol_paramodulate(eqc, 0, 0, tgt, 0, path, 1);
    CHECK(p != NULL);
    CHECK(p->n_lits == 1);
    CHECK(kbo_eq(p->lits[0].atom, pred1(P_P, k(L_b))));
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(p);
  }

  TEST_BEGIN("fol/paramod-fails-on-negative-equality");
  {
    // eq_clause = ¬(a = b): negative equality -- paramod fires only on
    // POSITIVE equality.  Should return NULL.
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 1 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    u32 path[1] = { 0u };
    FolClause *p = fol_paramodulate(eqc, 0, 0, tgt, 0, path, 1);
    CHECK(p == NULL);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/paramod-into-variable-position-fails");
  {
    // target = P(x), path [0] = x (FVR).  Paramod into variable
    // positions is disallowed (no useful CP).
    Term eq_atom = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = eq_atom, .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, v(5)), .sign = 0 };
    u32 path[1] = { 0u };
    FolClause *p = fol_paramodulate(eqc, 0, 0, tgt, 0, path, 1);
    CHECK(p == NULL);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/paramod-multi-literal");
  {
    // eq_clause = (a = b) v Q(c)
    // target    = P(a) v R(a, a)
    // paramod at target_idx=0, path=[0]:
    //   drop eq -> keep Q(c).  Replace P(a) with P(b).
    //   Final: Q(c) v P(b) v R(a, a).
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(2);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    eqc->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *tgt = fol_clause_new(2);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    tgt->lits[1] = (FolLit){ .atom = pred2(P_R, k(L_a), k(L_a)), .sign = 0 };
    u32 path[1] = { 0u };
    FolClause *p = fol_paramodulate(eqc, 0, 0, tgt, 0, path, 1);
    CHECK(p != NULL);
    CHECK(p->n_lits == 3);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(p);
  }

  // === reflexivity resolution =====================================

  TEST_BEGIN("fol/reflex-resolve-trivial");
  {
    // C = ¬(a = a) v P(b).  Atoms unify trivially => resolvent = P(b).
    Term a_eq_a = pred2(0u, k(L_a), k(L_a));
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = a_eq_a, .sign = 1 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 0 };
    FolClause *r = fol_reflex_resolve(c, 0);
    CHECK(r != NULL);
    CHECK(r->n_lits == 1);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_P, k(L_b))));
    fol_clause_free(c);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/reflex-resolve-with-unifier");
  {
    // C = ¬(x = a) v P(x).  σ = {x ↦ a} unifies x and a.
    // Resolvent = P(a).
    Term eq_atom = pred2(0u, v(0), k(L_a));
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = eq_atom, .sign = 1 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    FolClause *r = fol_reflex_resolve(c, 0);
    CHECK(r != NULL);
    CHECK(r->n_lits == 1);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_P, k(L_a))));
    fol_clause_free(c);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/input-equality-resolution");
  {
    CnfState *s = cnf_init(16);
    FolClause *input = fol_clause_new(3);
    input->lits[0] = (FolLit){.atom = pred1(P_P, v(0)), .sign = 1};
    input->lits[1] = (FolLit){.atom = pred2(0, pred1(L_f, v(0)), pred1(L_f, v(1))), .sign = 1};
    input->lits[2] = (FolLit){.atom = pred2(P_R, v(0), v(1)), .sign = 0};
    i32 id = cnf_add_clause(s, input);
    CHECK_EQ(id, 0);
    cnf_seed_equality_resolution(s, (u32)id);
    CHECK_EQ(s->n, 2u);
    CHECK(s->clauses[0] == input);
    if (s->n == 2u) {
      CHECK_EQ(s->trace[1].rule, FOL_INF_REFLEX);
      CHECK_EQ(s->trace[1].parent_a, (u32)id);
      CHECK_EQ(s->clauses[1]->n_lits, 2u);
      CHECK(kbo_eq(s->clauses[1]->lits[1].atom, pred2(P_R, v(0), v(0))));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/reflex-resolve-fails-positive");
  {
    // Positive equality literal -- reflex-resolve requires negative.
    Term a_eq_a = pred2(0u, k(L_a), k(L_a));
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = a_eq_a, .sign = 0 };
    FolClause *r = fol_reflex_resolve(c, 0);
    CHECK(r == NULL);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/reflex-resolve-fails-non-eq");
  {
    // ¬P(a) is not an equality literal.
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *r = fol_reflex_resolve(c, 0);
    CHECK(r == NULL);
    fol_clause_free(c);
  }

  // === subsumption =================================================

  TEST_BEGIN("fol/subsumes-identical");
  {
    FolClause *a = fol_clause_new(1);
    a->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *b = fol_clause_new(1);
    b->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    CHECK(fol_subsumes(a, b));
    CHECK(fol_subsumes(b, a));
    fol_clause_free(a);
    fol_clause_free(b);
  }

  TEST_BEGIN("fol/subsumption-rigid-query");
  {
    Term x = v(0), y = v(1);
    FolLit pattern[] = {{pred2(P_R, x, y), 0u}, {pred1(P_Q, x), 0u}};
    FolClause side = {pattern, 2u};
    Term args[] = {x, y, pred1(L_f, x), pred1(L_f, y), k(L_a)};
    for (u32 i = 0u; i < 5u; i++) {
      for (u32 j = 0u; j < 5u; j++) {
        FolLit query[] = {{pred1(P_Q, args[j]), 0u}, {pred2(P_R, args[i], x), 0u}};
        FolClause target = {query, 2u};
        FolLit renamed[2];
        fol_freeze_lits(&target, renamed);
        u64 mark = HEAP_NEXT;
        CHECK_EQ(fol_subsumes(&side, &target), i == j);
        CHECK_EQ(HEAP_NEXT, mark);
        CHECK_EQ(fol_subsumes_frozen(&side, renamed, 2u), i == j);
        query[0].sign = renamed[0].sign = 1u;
        CHECK_EQ(fol_subresolve_pivot(&side, query, 2u, 2u), i == j ? 0u : FOL_MAX_LITS);
        CHECK_EQ(fol_subresolve_pivot(&side, renamed, 2u, 2u), i == j ? 0u : FOL_MAX_LITS);
      }
    }
  }

  TEST_BEGIN("fol/subsumes-via-instance");
  {
    // P(x) subsumes P(a) (σ = {x ↦ a}).  Not the reverse.
    FolClause *general = fol_clause_new(1);
    general->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    FolClause *specific = fol_clause_new(1);
    specific->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    CHECK(fol_subsumes(general, specific));
    CHECK(!fol_subsumes(specific, general));
    fol_clause_free(general);
    fol_clause_free(specific);
  }

  TEST_BEGIN("fol/subsumes-subset-of-literals");
  {
    // P(a) subsumes P(a) v Q(b)  (the proper-subset case).
    FolClause *small = fol_clause_new(1);
    small->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *big = fol_clause_new(2);
    big->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    big->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    CHECK(fol_subsumes(small, big));
    CHECK(!fol_subsumes(big, small));
    fol_clause_free(small);
    fol_clause_free(big);
  }

  TEST_BEGIN("fol/subsumes-sign-mismatch");
  {
    // P(a) does NOT subsume ¬P(a) (signs differ).
    FolClause *a = fol_clause_new(1);
    a->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *b = fol_clause_new(1);
    b->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    CHECK(!fol_subsumes(a, b));
    fol_clause_free(a);
    fol_clause_free(b);
  }

  TEST_BEGIN("fol/subsumes-shared-vars-consistent");
  {
    // P(x) v Q(x) subsumes P(a) v Q(a):
    //   σ = {x ↦ a} maps consistently across both literals.
    FolClause *gen = fol_clause_new(2);
    gen->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    gen->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *spec = fol_clause_new(2);
    spec->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    spec->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    CHECK(fol_subsumes(gen, spec));
    // Inconsistent: P(x) v Q(x) does NOT subsume P(a) v Q(b).
    FolClause *bad = fol_clause_new(2);
    bad->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    bad->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    CHECK(!fol_subsumes(gen, bad));
    fol_clause_free(gen);
    fol_clause_free(spec);
    fol_clause_free(bad);
  }

  TEST_BEGIN("fol/subsumes-empty-clause");
  {
    // The empty clause subsumes everything.
    FolClause *empty = fol_clause_new(0);
    FolClause *anything = fol_clause_new(2);
    anything->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    anything->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    CHECK(fol_subsumes(empty, anything));
    // But a non-empty clause does not subsume the empty clause (no
    // literal to match into).
    CHECK(!fol_subsumes(anything, empty));
    fol_clause_free(empty);
    fol_clause_free(anything);
  }

  TEST_BEGIN("fol/subsumes-wide-chain-checked-forward");
  {
    // R(x0,x1) v R(x2,x3) v ... v R(x1,x2) v R(x3,x4) v ...: a chain of 24
    // links, the even ones first, so no literal shares a variable with the
    // one before it.  Against a ground chain each literal matches all 24
    // targets from no bindings.  The match follows the chain once each
    // choice is checked forward; without the check a broken target chain
    // was refuted only after every combination of the even links.
    enum { NL = 24u, L_C0 = 100u };
    FolClause *pat = fol_clause_new(NL);
    for (u32 i = 0; i < NL; i++) {
      u32 link = (i < NL / 2u) ? 2u * i : 2u * (i - NL / 2u) + 1u;
      pat->lits[i] = (FolLit){ .atom = pred2(P_R, v(link), v(link + 1u)), .sign = 0 };
    }
    FolClause *chain = fol_clause_new(NL);
    FolClause *broken = fol_clause_new(NL);
    for (u32 i = 0; i < NL; i++) {
      u32 j = (i * 7u) % NL;   // the targets in another order
      chain->lits[j] = (FolLit){ .atom = pred2(P_R, k(L_C0 + i), k(L_C0 + i + 1u)), .sign = 0 };
      broken->lits[j] = chain->lits[j];
    }
    broken->lits[(11u * 7u) % NL].atom = pred2(P_R, k(L_C0 + 11u), k(L_C0 + 99u));
    CHECK(fol_subsumes(pat, chain));
    CHECK(!fol_subsumes(pat, broken));
    // Subsumption resolution over the same chain: the first link negated
    // resolves against R(c0,c1), the rest matches.
    pat->lits[0].sign = 1;
    CHECK_EQ(fol_subresolve_pivot(pat, chain->lits, NL, NL + 1u), 0u);
    CHECK_EQ(fol_subresolve_pivot(pat, broken->lits, NL, NL + 1u), FOL_MAX_LITS);
    fol_clause_free(pat);
    fol_clause_free(chain);
    fol_clause_free(broken);
  }

  TEST_BEGIN("fol/subsumes-candidate-mask-boundary");
  {
    enum { WIDTH = 64u, L_C0 = 100u };
    u32 saved_limit = g_fol_lit_limit;
    g_fol_lit_limit = WIDTH + 1u;
    FolClause *pat = fol_clause_new(WIDTH);
    FolClause *wide = fol_clause_new(WIDTH + 1u);
    CHECK(pat != NULL && wide != NULL);
    if (pat != NULL && wide != NULL) {
      for (u32 i = 0; i < wide->n_lits; i++) {
        wide->lits[i] = (FolLit){.atom = pred1(P_P, k(L_C0 + i)), .sign = 0};
        if (i < WIDTH) {
          pat->lits[i] = wide->lits[i];
        }
      }
      CHECK(fol_subsumes(pat, wide));
      CHECK(fol_subsumes(wide, wide));
      pat->lits[WIDTH - 1u].sign = 1u;
      CHECK_EQ(fol_subresolve_pivot(pat, wide->lits, wide->n_lits, 0u), WIDTH - 1u);
      CHECK_EQ(fol_subresolve_pivot(wide, wide->lits, wide->n_lits, 0u), FOL_MAX_LITS);
    }
    fol_clause_free(wide);
    fol_clause_free(pat);
    g_fol_lit_limit = saved_limit;
  }

  TEST_BEGIN("fol/subsumes-permuted");
  {
    // P(a) v Q(b)  subsumes  Q(b) v P(a)  (multiset match).
    FolClause *a = fol_clause_new(2);
    a->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    a->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *b = fol_clause_new(2);
    b->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    b->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    CHECK(fol_subsumes(a, b));
    CHECK(fol_subsumes(b, a));
    fol_clause_free(a);
    fol_clause_free(b);
  }

  // === tautology ====================================================

  TEST_BEGIN("fol/tautology-pm-A");
  {
    // P(a) v ¬P(a) is a tautology.
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    CHECK(fol_is_tautology(c));
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/tautology-reflex-eq");
  {
    // (a = a) is a tautology.
    Term a_eq_a = pred2(0u, k(L_a), k(L_a));
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = a_eq_a, .sign = 0 };
    CHECK(fol_is_tautology(c));
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/tautology-negative");
  {
    // P(a) v Q(b): not a tautology.
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    CHECK(!fol_is_tautology(c));
    // ¬(a = a) is also NOT a tautology (it's UNSAT in fact).
    Term a_eq_a = pred2(0u, k(L_a), k(L_a));
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = a_eq_a, .sign = 1 };
    CHECK(!fol_is_tautology(c2));
    fol_clause_free(c);
    fol_clause_free(c2);
  }

  TEST_BEGIN("fol/dedup");
  {
    // P(a) v a = b v ¬P(a) v b = a v P(a) v ¬(b = a) -> P(a) v a = b v
    // ¬P(a) v ¬(b = a): repeats go (an equation either way round), a
    // literal of the other sign stays.
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    Term b_eq_a = pred2(0u, k(L_b), k(L_a));
    FolClause *c = fol_clause_new(6);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    c->lits[2] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c->lits[3] = (FolLit){ .atom = b_eq_a, .sign = 0 };
    c->lits[4] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[5] = (FolLit){ .atom = b_eq_a, .sign = 1 };
    fol_clause_dedup(c);
    CHECK(c->n_lits == 4u);
    CHECK(c->lits[0].sign == 0 && kbo_eq(c->lits[0].atom, pred1(P_P, k(L_a))));
    CHECK(c->lits[1].sign == 0 && kbo_eq(c->lits[1].atom, a_eq_b));
    CHECK(c->lits[2].sign == 1 && kbo_eq(c->lits[2].atom, pred1(P_P, k(L_a))));
    CHECK(c->lits[3].sign == 1 && kbo_eq(c->lits[3].atom, b_eq_a));
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/avatar-sat-guard-both-sides");
  {
    // ~a2 v a0 v a1, ~a2 v a0 v a2, ~a0, ~a1: satisfiable with a2 false.
    // The second clause (a split whose component is its own guard) is a
    // tautology and forces nothing; taking a2 as its unit refuted the
    // set in the DPLL the CDCL solver replaced.
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 1u);
    u32 g[3];
    for (u32 i = 0; i < 3u; i++) {
      g[i] = cnf_guard_alloc(s, 1u);
      CHECK_EQ(g[i], i);
    }
    u32 s01 = cnf_aset_intern(s, (u32[]){0u, 1u}, 2u);
    u32 s02 = cnf_aset_intern(s, (u32[]){0u, 2u}, 2u);
    u32 s0  = cnf_aset_intern(s, (u32[]){0u}, 1u);
    u32 s1  = cnf_aset_intern(s, (u32[]){1u}, 1u);
    u32 s2  = cnf_aset_intern(s, (u32[]){2u}, 1u);
    CHECK(cnf_sat_add(s, s01, s2));
    CHECK(cnf_sat_add(s, s02, s2));
    CHECK(cnf_sat_add(s, 0u, s0));
    CHECK(cnf_sat_add(s, 0u, s1));
    CHECK(cnf_avatar_solve(s) == 1u);
    CHECK(s->model[2] == 0u);
    CHECK(cnf_aset_union(s, s0, s1) == s01);
    CHECK(cnf_aset_subset(s, s0, s01) && !cnf_aset_subset(s, s2, s01));
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-guard-memo-live-only");
  {
    // A guard names its component while the component clause lives.
    // Once it dies, a re-derived copy takes a fresh guard, with or
    // without --proof: the corpse --proof keeps (retain_dead) is no
    // match.  Matching it made a --proof run search differently, and on
    // SWW938+1.p split clauses derived under a guard's own component
    // into ~a v b v a, which the solver before d9c3ebb0 refuted.
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 1u);
    FolClause *d = fol_clause_new(1);
    d->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    u32 h = cnf_comp_hash(d);
    i32 id = cnf_add_clause(s, d);
    cnf_set_retain_dead(s);
    CHECK(id >= 0 && s->retain_dead);
    u32 g = cnf_guard_alloc(s, 1u);
    cnf_guard_name(s, g, (u32)id, h);
    FolClause *copy = fol_clause_new(1);
    copy->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    CHECK_EQ(cnf_comp_hash(copy), h);
    CHECK_EQ(cnf_guard_find(s, copy, h), g);
    s->corpse[id] = s->clauses[id];
    s->clauses[id] = NULL;
    CHECK(cnf_clause_at(s, (u32)id) != NULL);
    CHECK_EQ(cnf_guard_find(s, copy, h), ~0u);
    fol_clause_free(copy);
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-many-components");
  {
    // 300 clauses R_i(X) | S_i(Y) split into 600 components before
    // A(X) | B(Y) does: past the 256 guards the bitset layer had, where
    // A | B stored whole and resolution refuted it outright.  Now every
    // component gets a guard, the original is a provenance-only record
    // that is never given, and the run closes through the guard theory:
    // A(X) under a with ~A(c), B(Y) under b with ~B(c), split a v b.
    CnfState *s = cnf_init(100000);
    cnf_set_avatar(s, 1u);
    for (u32 i = 0; i < 300u; i++) {
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = pred1(1000u + 2u * i, v(0)), .sign = 0 };
      c->lits[1] = (FolLit){ .atom = pred1(1001u + 2u * i, v(1)), .sign = 0 };
      CHECK(cnf_add_clause(s, c) >= 0);
    }
    FolClause *ab = fol_clause_new(2);
    ab->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    ab->lits[1] = (FolLit){ .atom = pred1(P_Q, v(1)), .sign = 0 };
    CHECK(cnf_add_clause(s, ab) >= 0);
    FolClause *na = fol_clause_new(1);
    na->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_c)), .sign = 1 };
    CHECK(cnf_add_clause(s, na) >= 0);
    FolClause *nb = fol_clause_new(1);
    nb->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_c)), .sign = 1 };
    CHECK(cnf_add_clause(s, nb) >= 0);
    CHECK_EQ(s->n_guards, 602u);
    CHECK_EQ(s->n_split, 301u);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    CHECK_EQ(s->n_refut, 2u);
    for (u32 i = 0; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      CHECK(c == NULL || c->n_lits > 0u || s->cassume[i] != 0u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-resplit-drops-age-handoff");
  {
    CnfState *s = cnf_init(16);
    cnf_set_vq(s, 2u);
    cnf_set_avatar(s, 1u);
    FolClause *split = fol_clause_new(2);
    split->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    split->lits[1] = (FolLit){ .atom = pred1(P_Q, v(1)), .sign = 0 };
    FolClause *duplicate = cnf_clause_copy(split);
    cnf_set_input_age(s, 9u);
    i32 original = cnf_add_clause(s, split);
    CHECK(original >= 0);
    CHECK_EQ(s->n_split, 1u);
    CHECK_EQ(s->cage[original], 9u);

    FolClause *waiting = fol_clause_new(1);
    waiting->lits[0] = (FolLit){ .atom = pred1(P_R, k(L_a)), .sign = 0 };
    cnf_set_input_age(s, 4u);
    i32 older = cnf_add_clause(s, waiting);
    u32 count = s->n;
    g_cnf_age_of = (u32)original;
    CHECK_EQ(cnf_store_new(s, duplicate, FOL_INF_RESOLVE, (u32)original, FOL_NO_PARENT, 0u),
             original);
    CHECK_EQ(s->n, count);
    CHECK_EQ(g_cnf_age_of, FOL_NO_PARENT);

    FolClause *next = fol_clause_new(1);
    next->lits[0] = (FolLit){ .atom = pred1(P_R, k(L_b)), .sign = 0 };
    cnf_set_input_age(s, 1u);
    i32 younger = cnf_add_clause(s, next);
    CHECK_EQ(s->cage[older], 4u);
    CHECK_EQ(s->cage[younger], 1u);
    cnf_step(s);
    CHECK_EQ(s->n_active, 1u);
    if (s->n_active == 1u) {
      CHECK_EQ(s->active[0], (u32)younger);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-split-selects-one-branch");
  {
    // Q(f(Y)) | P(X) splits; the model selects the component of the
    // earliest literal, Q(f(Y)), and leaves P(X) unselected until a
    // branch refutation moves the model.  R(Z) | Q(f(Y)) meets the
    // selected Q(f(Y)): its fresh R(Z) is not selected.  P(X) | S(Z)
    // meets the named, unselected P(X): its fresh S(Z) is selected.
    // ~Q(f(c)) refutes the Q branch, the model moves to P(X) and R(Z),
    // and that branch saturates.  Before, every fresh guard entered
    // TRUE: each split kept all its components active.
    CnfState *s = cnf_init(1000);
    cnf_set_avatar(s, 1u);
    enum { L_R = 2000, L_S = 2001 };
    FolClause *a = fol_clause_new(2);
    a->lits[0] = (FolLit){ .atom = pred1(P_Q, pred1(L_f, v(1))), .sign = 0 };
    a->lits[1] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    CHECK(cnf_add_clause(s, a) >= 0);
    FolClause *b = fol_clause_new(2);
    b->lits[0] = (FolLit){ .atom = pred1(L_R, v(2)), .sign = 0 };
    b->lits[1] = (FolLit){ .atom = pred1(P_Q, pred1(L_f, v(1))), .sign = 0 };
    CHECK(cnf_add_clause(s, b) >= 0);
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(L_S, v(2)), .sign = 0 };
    CHECK(cnf_add_clause(s, c) >= 0);
    CHECK_EQ(s->n_guards, 4u);
    CHECK_EQ(s->n_split, 3u);
    u32 gp = ~0u, gq = ~0u, gr = ~0u, gs = ~0u;
    for (u32 g = 0; g < s->n_guards; g++) {
      const FolClause *gc = s->clauses[s->guard_comp[g]];
      switch (term_ext(gc->lits[0].atom)) {
        case P_P: gp = g; break;
        case P_Q: gq = g; break;
        case L_R: gr = g; break;
        case L_S: gs = g; break;
        default: break;
      }
    }
    CHECK(gp != ~0u && gq != ~0u && gr != ~0u && gs != ~0u);
    CHECK(s->model[gq] == 1u && s->model[gp] == 0u);
    CHECK(s->model[gr] == 0u && s->model[gs] == 1u);
    FolClause *nq = fol_clause_new(1);
    nq->lits[0] = (FolLit){ .atom = pred1(P_Q, pred1(L_f, k(L_c))), .sign = 1 };
    CHECK(cnf_add_clause(s, nq) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK_EQ(s->n_refut, 1u);
    CHECK(s->model[gq] == 0u && s->model[gp] == 1u && s->model[gr] == 1u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-incremental-solver");
  {
    // 24 clauses P_i(X) | Q_i(Y) split first, then E(X) | F(Y),
    // A(X) | B(Y) and the four ground pairs ~A(c) | ~E(c), ~B(c) | ~E(c),
    // ~A(c) | ~F(c), ~B(c) | ~F(c) (themselves split into ground
    // components).  The guard theory closes only by search: no unit
    // propagates at the start.  The node-budgeted DPLL this replaced
    // branched on the 24 irrelevant splits first, backtracked
    // chronologically through all 2^24 of their combinations, ran out
    // of budget, called the theory satisfiable and saturated
    // (ATP_QUEUE_EMPTY).  The CDCL solver learns the core and proves it.
    CnfState *s = cnf_init(100000);
    cnf_set_avatar(s, 1u);
    for (u32 i = 0; i < 24u; i++) {
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = pred1(1000u + 2u * i, v(0)), .sign = 0 };
      c->lits[1] = (FolLit){ .atom = pred1(1001u + 2u * i, v(1)), .sign = 0 };
      CHECK(cnf_add_clause(s, c) >= 0);
    }
    const u32 A = 2000u, B = 2001u, E = 2002u, F = 2003u;
    const u32 pairs[2][2] = {{E, F}, {A, B}};
    for (u32 i = 0; i < 2u; i++) {
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = pred1(pairs[i][0], v(0)), .sign = 0 };
      c->lits[1] = (FolLit){ .atom = pred1(pairs[i][1], v(1)), .sign = 0 };
      CHECK(cnf_add_clause(s, c) >= 0);
    }
    const u32 neg[4][2] = {{A, E}, {B, E}, {A, F}, {B, F}};
    for (u32 i = 0; i < 4u; i++) {
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = pred1(neg[i][0], k(L_c)), .sign = 1 };
      c->lits[1] = (FolLit){ .atom = pred1(neg[i][1], k(L_c)), .sign = 1 };
      CHECK(cnf_add_clause(s, c) >= 0);
    }
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    CHECK_EQ(s->n_sat_unknown, 0u);
    CHECK(s->n_refut >= 4u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-split-under-assumptions");
  {
    // A(c,d) | B(Y) splits into a: A(c,d) and b: B(Y).  Resolving the
    // component A(c,d) with ~A(X,Y) | D(X) | E(Y) (one component: every
    // literal shares a variable with ~A) derives D(c) | E(d) under {a},
    // which splits again: the SAT clause ~a v d v e.  ~D(c), ~E(d) and
    // ~B(e) refute d, e and b, and the theory closes.
    CnfState *s = cnf_init(100000);
    cnf_set_avatar(s, 1u);
    const u32 A = 2000u, B = 2001u, D = 2002u, E = 2003u, L_e = 15u;
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred2(A, k(L_c), k(L_d)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(B, v(0)), .sign = 0 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    FolClause *c2 = fol_clause_new(3);
    c2->lits[0] = (FolLit){ .atom = pred2(A, v(0), v(1)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(D, v(0)), .sign = 0 };
    c2->lits[2] = (FolLit){ .atom = pred1(E, v(1)), .sign = 0 };
    CHECK(cnf_add_clause(s, c2) >= 0);
    const u32 units[3][2] = {{D, L_c}, {E, L_d}, {B, L_e}};
    for (u32 i = 0; i < 3u; i++) {
      FolClause *u = fol_clause_new(1);
      u->lits[0] = (FolLit){ .atom = pred1(units[i][0], k(units[i][1])), .sign = 1 };
      CHECK(cnf_add_clause(s, u) >= 0);
    }
    CHECK_EQ(s->n_split, 1u);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    u32 conditional = 0u;
    for (u32 e = 0; e < s->n_split; e++) {
      u32 nn, np;
      cnf_aset_list(s, s->split_neg[e], &nn);
      cnf_aset_list(s, s->split_pos[e], &np);
      if (nn == 1u && np == 2u) {
        conditional++;
      }
    }
    CHECK(conditional >= 1u);
    cnf_free(s);
  }

  // === equality factoring =========================================

  TEST_BEGIN("fol/eq-factor-ground");
  {
    // C = (a = b) v (a = c).
    // σ unifies a with a (trivial), derive (a = b) v ¬(b = c).
    Term a_b = pred2(0u, k(L_a), k(L_b));
    Term a_c = pred2(0u, k(L_a), k(L_c));
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = a_b, .sign = 0 };
    c->lits[1] = (FolLit){ .atom = a_c, .sign = 0 };
    FolClause *r = fol_eq_factor(c, 0, 1);
    CHECK(r != NULL);
    CHECK(r->n_lits == 2);
    // [0] = (a = b) positive
    CHECK(r->lits[0].sign == 0);
    CHECK(fol_atom_is_eq(r->lits[0].atom));
    // [1] = ¬(b = c) negative
    CHECK(r->lits[1].sign == 1);
    CHECK(fol_atom_is_eq(r->lits[1].atom));
    CHECK(kbo_eq(term_ctr_at(r->lits[1].atom, 0), k(L_b)));
    CHECK(kbo_eq(term_ctr_at(r->lits[1].atom, 1), k(L_c)));
    fol_clause_free(c);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/eq-factor-with-unification");
  {
    // C = (x = b) v (a = c).  σ = {x ↦ a} unifies x with a.
    // Result: (a = b) v ¬(b = c).
    Term x_b = pred2(0u, v(0), k(L_b));
    Term a_c = pred2(0u, k(L_a), k(L_c));
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = x_b, .sign = 0 };
    c->lits[1] = (FolLit){ .atom = a_c, .sign = 0 };
    FolClause *r = fol_eq_factor(c, 0, 1);
    CHECK(r != NULL);
    CHECK(r->n_lits == 2);
    // [0] = (a = b)
    CHECK(kbo_eq(term_ctr_at(r->lits[0].atom, 0), k(L_a)));
    CHECK(kbo_eq(term_ctr_at(r->lits[0].atom, 1), k(L_b)));
    fol_clause_free(c);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/eq-factor-non-eq-fails");
  {
    // Non-equality literal -- factoring doesn't fire.
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *r = fol_eq_factor(c, 0, 1);
    CHECK(r == NULL);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/eq-factor-non-unify-fails");
  {
    // (a = b) v (c = d): a doesn't unify with c.
    Term a_b = pred2(0u, k(L_a), k(L_b));
    Term c_d = pred2(0u, k(L_c), k(L_a));   // use a-distinct LHS for clarity
    FolClause *cl = fol_clause_new(2);
    cl->lits[0] = (FolLit){ .atom = a_b, .sign = 0 };
    cl->lits[1] = (FolLit){ .atom = c_d, .sign = 0 };
    FolClause *r = fol_eq_factor(cl, 0, 1);
    CHECK(r == NULL);
    fol_clause_free(cl);
  }

  // === saturation loop ============================================

  TEST_BEGIN("fol/sat-empty-input");
  {
    for (u32 mode = 0u; mode < 3u; mode++) {
      CnfState *s = cnf_init(16);
      CHECK(s != NULL);
      if (mode != 0u) {
        cnf_set_avatar(s, 1u);
        cnf_set_vgen(s, 1u);
      }
      FolClause *empty = fol_clause_new(0u);
      i32 id = mode == 2u ? cnf_add_active_axiom(s, empty) :
               mode == 1u ? cnf_add_clause_goal(s, empty, 1u) : cnf_add_clause(s, empty);
      CHECK_EQ(id, 0);
      CHECK_EQ(cnf_run(s), ATP_PROVED);
      CHECK_EQ(s->step, 0u);
      CHECK_EQ(s->trace[0].rule, FOL_INF_INPUT);
      CHECK_EQ(s->cgoal[0], mode == 1u);
      CHECK_EQ(s->cassume[0], 0u);
      CHECK_EQ(cnf_clause_at(s, 0u)->n_lits, 0u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-trivial-resolution");
  {
    // C1 = P(a)         (one clause)
    // C2 = ¬P(a)        (its negation)
    // Saturation should derive the empty clause -> PROVED.
    CnfState *s = cnf_init(64);
    CHECK(s != NULL);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-three-clause-chain");
  {
    // Classic example:
    //   C1: P(a)
    //   C2: ¬P(x) v Q(x)
    //   C3: ¬Q(a)
    // Saturate: resolve C1+C2 => Q(a).  Then Q(a)+C3 => empty clause.
    CnfState *s = cnf_init(128);
    CHECK(s != NULL);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-unsat-no-resolve");
  {
    // C1: P(a)
    // C2: Q(b)
    // No common predicate, no resolution possible -> QUEUE_EMPTY.
    CnfState *s = cnf_init(64);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-step-cap");
  {
    // P(x) v P(f(x)): self-resolves into P(f(f(x))), P(f(f(f(x)))),
    // etc. (no goal, no termination).  step_cap = 4 should bound it
    // to ABORTED before the queue grows unboundedly.
    CnfState *s = cnf_init(4);
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, pred1(L_f, v(0))), .sign = 1 };
    cnf_add_clause(s, c);
    AtpStatus st = cnf_run(s);
    // Saturation must reach a terminal status -- either QUEUE_EMPTY
    // (if the inference chain dies) or ABORTED via step_cap.
    CHECK(st == ATP_QUEUE_EMPTY || st == ATP_ABORTED || st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-tautology-dropped");
  {
    // C1: P(x) v ¬P(x) -- tautology.
    // After adding it (it goes to passive then is selected as given),
    // it survives in the active set but generates no useful CPs.
    // No goal -> QUEUE_EMPTY.
    CnfState *s = cnf_init(64);
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
    cnf_add_clause(s, c);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_QUEUE_EMPTY || st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-eq-reflexivity-resolution");
  {
    // ¬(x = x): negative reflexive equality.
    // Reflex-resolve fires immediately, yielding the empty clause.
    CnfState *s = cnf_init(64);
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = pred2(0u, v(0), v(0)), .sign = 1 };
    cnf_add_clause(s, c);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  // === paramodulation in saturation ===============================

  TEST_BEGIN("fol/sat-demod-chain");
  {
    // C1=(a=b), C2=(b=c), C3=P(a), C4=¬P(c).
    // Forward demod chains: P(a)->P(b)->P(c), then resolves with ¬P(c).
    // Same shape as the paramod-chain test, but here demod (not
    // paramod-into-paramod) should drive the simplification too.
    CnfState *s = cnf_init(256);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred2(0u, k(L_b), k(L_c)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c4 = fol_clause_new(1);
    c4->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_c)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    cnf_add_clause(s, c4);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-ordered-demod-allows-correct-orientation");
  {
    // Attach KBO with precedence putting `a` strictly above `b`.
    // (a = b): under KBO orientation a -> b is allowed; b -> a is not.
    // With ordering on, demod should still rewrite a -> b in P(a).
    static const u32 W[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
    // Make `a` (L_a=10) heavier than `b` (L_b=11): precedence-based,
    // a > b.  Higher precedence value = greater under thvm.
    static const u32 P[32] = {
      0,0,0,0,0,0,0,0,0,0,  // 0..9
      9,                    // L_a = 10 -> 9
      1,                    // L_b = 11 -> 1
      0,                    // L_f = 12 -> 0
      0,                    // L_c = 13 -> 0
      0,                    // L_d = 14 -> 0
      0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    KboConfig kbo = { .weights = W, .precedence = P, .n_labels = 16, .var_weight = 1u };

    CnfState *s = cnf_init(128);
    cnf_set_kbo(s, &kbo);

    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-ordered-demod-blocks-wrong-orientation");
  {
    // Cyclic rule pair (a=b) ∧ (b=a) under KBO with precedence a > b.
    // Without an ordering: demod would loop, capped at CNF_DEMOD_BUDGET.
    // With ordering: a -> b allowed (a > b), but b -> a blocked (b < a).
    // Saturation still terminates -- the cycle doesn't fire.
    static const u32 W[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
    static const u32 P[32] = {
      0,0,0,0,0,0,0,0,0,0,
      9, 1,
      0,0,0,
      0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    KboConfig kbo = { .weights = W, .precedence = P, .n_labels = 16, .var_weight = 1u };

    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &kbo);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred2(0u, k(L_b), k(L_a)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st != ATP_RUNNING);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-variable-side-equation-rewrites-terms-only");
  {
    // X = c, S(a), ¬S(Y) v P(Y), T(b), ¬T(Y) v ¬Q(Y): satisfiable (one
    // element c; S, P, T true, Q false).  Demodulation by X = c rewrites
    // terms, never a whole atom: at the root it made the resolvents P(a)
    // and ¬Q(b) the atoms c and ¬c and refuted the set.  Without an
    // ordering (the rule demodulates left to right) and with KBO,
    // superposition and the Discount loop.
    const u32 P_S = 4u;
    const u32 P_T = 5u;
    static const u32 W[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
    static const u32 P[32] = {
      0,0,0,0,0,0,0,0,0,0,
      9, 1,
      0,0,0,
      0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    };
    KboConfig kbo = { .weights = W, .precedence = P, .n_labels = 16, .var_weight = 1u };
    for (u32 mode = 0; mode < 2u; mode++) {
      CnfState *s = cnf_init(256);
      if (mode == 1u) {
        cnf_set_kbo(s, &kbo);
        cnf_set_sup(s, 1u);
        cnf_set_discount(s, 1u);
      }
      FolClause *c1 = fol_clause_new(1);
      c1->lits[0] = (FolLit){ .atom = pred2(0u, v(0), k(L_c)), .sign = 0 };
      FolClause *c2 = fol_clause_new(1);
      c2->lits[0] = (FolLit){ .atom = pred1(P_S, k(L_a)), .sign = 0 };
      FolClause *c3 = fol_clause_new(2);
      c3->lits[0] = (FolLit){ .atom = pred1(P_S, v(0)), .sign = 1 };
      c3->lits[1] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
      FolClause *c4 = fol_clause_new(1);
      c4->lits[0] = (FolLit){ .atom = pred1(P_T, k(L_b)), .sign = 0 };
      FolClause *c5 = fol_clause_new(2);
      c5->lits[0] = (FolLit){ .atom = pred1(P_T, v(0)), .sign = 1 };
      c5->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 1 };
      cnf_add_clause(s, c1);
      cnf_add_clause(s, c2);
      cnf_add_clause(s, c3);
      cnf_add_clause(s, c4);
      cnf_add_clause(s, c5);
      AtpStatus st = cnf_run(s);
      CHECK(st != ATP_PROVED && st != ATP_REFUTED);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-trace-records-resolution");
  {
    // C1 = P(a), C2 = ¬P(a).  After cnf_run -> PROVED, the empty
    // clause should be at some id with rule=RESOLVE and parents
    // pointing to the two input clauses.
    CnfState *s = cnf_init(64);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    i32 id1 = cnf_add_clause(s, c1);
    i32 id2 = cnf_add_clause(s, c2);
    CHECK(id1 == 0);
    CHECK(id2 == 1);
    // Input clauses' trace.
    CHECK(s->trace[0].rule == FOL_INF_INPUT);
    CHECK(s->trace[0].parent_a == FOL_NO_PARENT);
    CHECK(s->trace[1].rule == FOL_INF_INPUT);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    // The empty clause must exist somewhere with rule=RESOLVE.
    u8 found_empty = 0;
    for (u32 i = 0; i < s->n; i++) {
      if (s->clauses[i] == NULL) continue;
      if (s->clauses[i]->n_lits == 0u) {
        found_empty = 1;
        CHECK(s->trace[i].rule == FOL_INF_RESOLVE);
        // Parents are c0 and c1 in some order.
        u8 parents_ok =
          (s->trace[i].parent_a == 0u && s->trace[i].parent_b == 1u) ||
          (s->trace[i].parent_a == 1u && s->trace[i].parent_b == 0u);
        CHECK(parents_ok);
        break;
      }
    }
    CHECK(found_empty);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-print-proof-doesnt-crash");
  {
    // Smoke test: run a small refutation and print its proof DAG to
    // /dev/null.  Verifies the printer walks the trace without
    // segfaulting.
    CnfState *s = cnf_init(64);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    u32 empty_id = 0;
    for (u32 i = 0; i < s->n; i++) {
      if (s->clauses[i] != NULL && s->clauses[i]->n_lits == 0u) {
        empty_id = i;
        break;
      }
    }
    FILE *null_out = fopen("/dev/null", "w");
    CHECK(null_out != NULL);
    cnf_print_proof(s, null_out, empty_id);
    fclose(null_out);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-trace-paramod-recorded");
  {
    // (a=b), P(a), ¬P(b) -> paramod chain.  The empty clause's
    // ancestor should include a PARAMOD node.
    CnfState *s = cnf_init(128);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    // At least one derived clause has rule=PARAMOD (or rule=DEMOD if
    // demod fired first since backward demod runs on the eq).
    u8 found_eq_inference = 0;
    for (u32 i = 0; i < s->n; i++) {
      if (s->clauses[i] == NULL) continue;
      if (s->trace[i].rule == FOL_INF_PARAMOD
          || s->trace[i].rule == FOL_INF_DEMOD) {
        found_eq_inference = 1;
        break;
      }
    }
    CHECK(found_eq_inference);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-selection-negative-completes");
  {
    // Three-clause chain under CNF_SELECT_NEGATIVE.  Selection picks
    // the negative literal in C2 (¬P(x)) and C3 (¬Q(a)); C1 = P(a)
    // has no negative literal so falls back to "all literals" -- the
    // positive P(a).  Saturation proceeds the same as the no-
    // selection case for Horn-style clauses.
    CnfState *s = cnf_init(128);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-selection-positive-completes");
  {
    // Same chain under CNF_SELECT_POSITIVE.
    CnfState *s = cnf_init(128);
    cnf_set_select(s, CNF_SELECT_POSITIVE);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-selection-falls-back-when-no-target-polarity");
  {
    // C1 = P(a) v Q(a)        (all positive)
    // C2 = ¬P(a)               (one negative)
    // Under NEGATIVE selection: C1 has no neg lit -> falls back to
    // "all literals" -> P(a) and Q(a) both eligible.  Resolution
    // P(a) + ¬P(a) gives Q(a).  No more inferences possible against
    // ¬P(a) (already used), and Q(a) has no complement -> QUEUE_EMPTY
    // (Q(a) survives as a non-refuted fact).
    CnfState *s = cnf_init(128);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-backward-demod");
  {
    // Setup that requires BACKWARD demod (not just forward).
    //   C1: P(a)        (added first; lives in active when C2 arrives)
    //   C2: ¬P(b)
    //   C3: (a = b)     (the unit eq, added last)
    //
    // Without backward demod: forward demod on a NEW derivative
    // rewrites it, but C1, C2 sit unchanged in active.  Resolution
    // P(a) + ¬P(b) doesn't apply (different atoms).  Paramod is
    // wired but might fire after multiple steps.
    //
    // With backward demod: when C3 lands as a unit positive eq, it
    // rewrites C1 -> P(b).  Then resolution P(b) + ¬P(b) closes
    // immediately -> empty clause.
    CnfState *s = cnf_init(128);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 1 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-demod-budget-doesnt-loop");
  {
    // (a=b) and (b=a): cyclic rule pair.  Without an ordering check,
    // demod could loop a -> b -> a -> ...  CNF_DEMOD_BUDGET caps the
    // chain at 16; saturation must reach a terminal status.
    CnfState *s = cnf_init(64);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred2(0u, k(L_b), k(L_a)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    // Either QUEUE_EMPTY (saturation completed) or PROVED (some
    // derived empty clause).  Not RUNNING, not infinite-loop.
    CHECK(st != ATP_RUNNING);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-paramod-into-predicate");
  {
    // C1: (a = b)         positive equality
    // C2: P(a)            atom containing `a`
    // C3: ¬P(b)           the negation of the paramodulant
    // Paramod C1 into C2 at [0]: derive P(b).  Then resolve P(b) with
    // C3 -> empty clause -> PROVED.
    CnfState *s = cnf_init(128);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-paramod-chain");
  {
    // C1: (a = b)
    // C2: (b = c)
    // C3: ¬P(c)
    // C4: P(a)
    // Chain of paramodulations: P(a) -> P(b) -> P(c) closes against C3.
    CnfState *s = cnf_init(256);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred2(0u, k(L_b), k(L_c)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_c)), .sign = 1 };
    FolClause *c4 = fol_clause_new(1);
    c4->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    cnf_add_clause(s, c4);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-backward-subsumption");
  {
    // Setup that lets backward subsumption fire on a derived clause:
    //   C1: ¬P(x) v Q(x)
    //   C2: P(a) v P(b)            (two specific instances)
    //   C3: ¬Q(a)
    //   C4: ¬Q(b)
    // Resolving C1+C2 (twice) gives Q(a) v P(b) and P(a) v Q(b).
    // Resolving these against C3, C4 chains to empty -> PROVED.  The
    // derived clauses' active set may grow large; backward subsumption
    // keeps it bounded by pruning subsumed entries.  We assert
    // PROVED -- specific subsumed-count tracking would need a stat
    // counter that isn't shipped yet.
    CnfState *s = cnf_init(256);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    FolClause *c4 = fol_clause_new(1);
    c4->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    cnf_add_clause(s, c4);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-paramod-with-unification");
  {
    // C1: (f(x) = a)        equality with variable
    // C2: P(f(b))            target containing f(b)
    // C3: ¬P(a)              negation of expected paramodulant
    // σ = {x ↦ b}: paramod C1 into C2 at [0] -> P(a).  Refutes against C3.
    CnfState *s = cnf_init(256);
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_b))), .sign = 0 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  // === CNF preprocessing: NNF =====================================

  TEST_BEGIN("fol/nnf-atom");
  {
    // A bare predicate atom is its own NNF.
    Term p = pred1(P_P, k(L_a));
    Term n = fol_nnf(p);
    CHECK(kbo_eq(n, p));
  }

  TEST_BEGIN("fol/nnf-double-neg");
  {
    // ¬¬P(a) -> P(a).
    Term p = pred1(P_P, k(L_a));
    Term ff = fol_mk_not(fol_mk_not(p));
    Term n = fol_nnf(ff);
    CHECK(kbo_eq(n, p));
  }

  TEST_BEGIN("fol/nnf-demorgan-and");
  {
    // ¬(P ∧ Q) -> ¬P ∨ ¬Q.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term ff = fol_mk_not(fol_mk_and(p, q));
    Term n = fol_nnf(ff);
    Term expect = fol_mk_or(fol_mk_not(p), fol_mk_not(q));
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/nnf-demorgan-or");
  {
    // ¬(P ∨ Q) -> ¬P ∧ ¬Q.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term ff = fol_mk_not(fol_mk_or(p, q));
    Term n = fol_nnf(ff);
    Term expect = fol_mk_and(fol_mk_not(p), fol_mk_not(q));
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/nnf-imp");
  {
    // P -> Q  ==>  ¬P ∨ Q.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term n = fol_nnf(fol_mk_imp(p, q));
    Term expect = fol_mk_or(fol_mk_not(p), q);
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/nnf-neg-imp");
  {
    // ¬(P -> Q)  ==>  P ∧ ¬Q.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term n = fol_nnf(fol_mk_not(fol_mk_imp(p, q)));
    Term expect = fol_mk_and(p, fol_mk_not(q));
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/nnf-iff");
  {
    // P <-> Q  ==>  (¬P ∨ Q) ∧ (P ∨ ¬Q).  Equivalent to the textbook
    // form (¬P ∨ Q) ∧ (¬Q ∨ P) up to OR-argument order; the NNF
    // implementation here emits the (P ∨ ¬Q) variant.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term n = fol_nnf(fol_mk_iff(p, q));
    Term left  = fol_mk_or(fol_mk_not(p), q);
    Term right = fol_mk_or(p, fol_mk_not(q));
    Term expect = fol_mk_and(left, right);
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/nnf-quantifiers");
  {
    // ¬(∀x.P(x))  ==>  ∃x.¬P(x)
    // ¬(∃x.P(x))  ==>  ∀x.¬P(x)
    Term x = v(0);
    Term px = pred1(P_P, x);
    {
      Term n = fol_nnf(fol_mk_not(fol_mk_all(x, px)));
      Term expect = fol_mk_ex(x, fol_mk_not(px));
      CHECK(kbo_eq(n, expect));
    }
    {
      Term n = fol_nnf(fol_mk_not(fol_mk_ex(x, px)));
      Term expect = fol_mk_all(x, fol_mk_not(px));
      CHECK(kbo_eq(n, expect));
    }
  }

  TEST_BEGIN("fol/nnf-nested");
  {
    // ¬(P ∧ (Q -> R))  ==>  ¬P ∨ (Q ∧ ¬R).
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_a));
    Term r = pred2(P_R, k(L_a), k(L_b));
    Term inner = fol_mk_imp(q, r);
    Term ff = fol_mk_not(fol_mk_and(p, inner));
    Term n = fol_nnf(ff);
    Term expect = fol_mk_or(fol_mk_not(p), fol_mk_and(q, fol_mk_not(r)));
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/nnf-is-connective");
  {
    CHECK(fol_is_connective(FOL_LAB_NOT));
    CHECK(fol_is_connective(FOL_LAB_AND));
    CHECK(fol_is_connective(FOL_LAB_OR));
    CHECK(fol_is_connective(FOL_LAB_IMP));
    CHECK(fol_is_connective(FOL_LAB_IFF));
    CHECK(fol_is_connective(FOL_LAB_ALL));
    CHECK(fol_is_connective(FOL_LAB_EX));
    CHECK(!fol_is_connective(P_P));
    CHECK(!fol_is_connective(L_a));
  }

  // === Skolemization ==============================================

  TEST_BEGIN("fol/skolem-existential-constant");
  {
    // ∃y.P(y) -- no enclosing ∀.  Skolemizes y to a 0-ary
    // Skolem constant sk_0.  Result: P(sk_0).
    fol_reset_skolem();
    Term y = v(0);
    Term f = fol_mk_ex(y, pred1(P_P, y));
    Term n = fol_skolemize(fol_nnf(f));
    // n should be: P(sk_0)  where sk_0 is a CTR with label FOL_LAB_SKOLEM_BASE
    CHECK(term_tag(n) == TAG_CTR);
    CHECK(term_ext(n) == P_P);
    CHECK(term_ctr_n(n) == 1);
    Term arg = term_ctr_at(n, 0);
    CHECK(term_tag(arg) == TAG_CTR);
    CHECK(fol_is_skolem(term_ext(arg)));
    CHECK(term_ctr_n(arg) == 0);
  }

  TEST_BEGIN("fol/skolem-existential-under-universal");
  {
    // ∀x.∃y.P(x, y) -- y becomes sk(x).
    fol_reset_skolem();
    Term x = v(0);
    Term y = v(1);
    Term f = fol_mk_all(x, fol_mk_ex(y, pred2(P_R, x, y)));
    Term n = fol_skolemize(fol_nnf(f));
    // Expected: P(x, sk(x))  -- the ∀ is dropped; ∃ replaced.
    CHECK(term_tag(n) == TAG_CTR);
    CHECK(term_ext(n) == P_R);
    CHECK(term_ctr_n(n) == 2);
    Term arg0 = term_ctr_at(n, 0);
    Term arg1 = term_ctr_at(n, 1);
    CHECK(term_tag(arg0) == TAG_FVR);
    CHECK(term_ext(arg0) == 0);                   // x
    CHECK(term_tag(arg1) == TAG_CTR);
    CHECK(fol_is_skolem(term_ext(arg1)));
    CHECK(term_ctr_n(arg1) == 1);                 // unary sk(x)
    CHECK(kbo_eq(term_ctr_at(arg1, 0), x));
  }

  TEST_BEGIN("fol/skolem-drops-forall");
  {
    // ∀x.P(x) -- no existentials.  Just drops the ∀.
    fol_reset_skolem();
    Term x = v(0);
    Term f = fol_mk_all(x, pred1(P_P, x));
    Term n = fol_skolemize(fol_nnf(f));
    Term expect = pred1(P_P, x);
    CHECK(kbo_eq(n, expect));
  }

  TEST_BEGIN("fol/skolem-rectifies-rebound-binders");
  {
    // (∀x.P(x)) ∨ (∀x.Q(x)) and ∀x.(P(x) ∨ ∀x.Q(x)): the two binders of
    // x become two variables, P(x) ∨ Q(x') with x' != x, not P(x) ∨ Q(x).
    fol_reset_skolem();
    Term x = v(0);
    Term sib = fol_mk_or(fol_mk_all(x, pred1(P_P, x)),
                         fol_mk_all(x, pred1(P_Q, x)));
    Term nest = fol_mk_all(x, fol_mk_or(pred1(P_P, x),
                                        fol_mk_all(x, pred1(P_Q, x))));
    Term fs[2] = { sib, nest };
    for (u32 i = 0; i < 2u; i++) {
      Term n = fol_skolemize(fol_nnf(fs[i]));
      CHECK(term_ext(n) == FOL_LAB_OR);
      Term a = term_ctr_at(term_ctr_at(n, 0), 0);
      Term b = term_ctr_at(term_ctr_at(n, 1), 0);
      CHECK(term_tag(a) == TAG_FVR && term_tag(b) == TAG_FVR);
      CHECK(term_ext(a) != term_ext(b));
    }
    // A formula whose binders are already distinct comes back unchanged.
    Term y = v(1);
    Term ok = fol_mk_or(fol_mk_all(x, pred1(P_P, x)),
                        fol_mk_all(y, pred1(P_Q, y)));
    CHECK(kbo_eq(fol_skolemize(ok), fol_mk_or(pred1(P_P, x), pred1(P_Q, y))));
  }

  TEST_BEGIN("fol/skolem-fresh-labels-distinct");
  {
    // Two unrelated existentials should get distinct Skolem labels.
    fol_reset_skolem();
    Term y1 = v(0);
    Term y2 = v(1);
    Term f1 = fol_mk_ex(y1, pred1(P_P, y1));
    Term f2 = fol_mk_ex(y2, pred1(P_Q, y2));
    Term and = fol_mk_and(f1, f2);
    Term n = fol_skolemize(fol_nnf(and));
    // n = P(sk_a) ∧ Q(sk_b) with sk_a != sk_b.
    CHECK(term_ext(n) == FOL_LAB_AND);
    Term left  = term_ctr_at(n, 0);
    Term right = term_ctr_at(n, 1);
    Term sk_a = term_ctr_at(left, 0);
    Term sk_b = term_ctr_at(right, 0);
    CHECK(fol_is_skolem(term_ext(sk_a)));
    CHECK(fol_is_skolem(term_ext(sk_b)));
    CHECK(term_ext(sk_a) != term_ext(sk_b));
  }

  // === demodulation ===============================================

  TEST_BEGIN("fol/demod-atom-no-match");
  {
    // a -> b applied to P(c): no rewrite (c doesn't match a).
    Term s = k(L_a), t = k(L_b);
    Term atom = pred1(P_P, k(L_c));
    Term out = fol_demodulate_atom(s, t, atom);
    CHECK(kbo_eq(out, atom));
  }

  TEST_BEGIN("fol/demod-atom-replaces-subterm");
  {
    // a -> b applied to P(a): yields P(b).
    Term s = k(L_a), t = k(L_b);
    Term atom = pred1(P_P, k(L_a));
    Term out = fol_demodulate_atom(s, t, atom);
    Term expect = pred1(P_P, k(L_b));
    CHECK(kbo_eq(out, expect));
  }

  TEST_BEGIN("fol/demod-atom-replaces-deep");
  {
    // a -> b applied to P(f(g(a, c))): rewrites the deep `a`.
    Term s = k(L_a), t = k(L_b);
    Term inner = pred2(L_a, k(L_a), k(L_c));   // uses L_a as a binary CTR
    Term atom  = pred1(P_P, inner);            // P(a(a, c))
    Term out   = fol_demodulate_atom(s, t, atom);
    // After rewrite: a -> b matches at root of `inner`? Yes, `inner`
    // is CTR with label L_a so its label MATCHES our s = L_a-CTR
    // (also unary in s).  Wait -- s is k(L_a) which is a 0-ary CTR.
    // `inner` is a 2-ary L_a-CTR.  They have the SAME label but
    // different arities.  thvm_match checks arity equality, so they
    // don't match at the root of `inner`.  But the leaf `a` inside
    // does match.  So `inner` becomes `a(b, c)`.
    Term expect_inner = pred2(L_a, k(L_b), k(L_c));
    Term expect = pred1(P_P, expect_inner);
    CHECK(kbo_eq(out, expect));
  }

  TEST_BEGIN("fol/demod-clause-unit-eq");
  {
    // eq_clause = (a = b); target = P(a) v Q(a).
    // Result: P(b) v Q(b).
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    FolClause *tgt = fol_clause_new(2);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    tgt->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolClause *r = fol_demodulate(eqc, tgt);
    CHECK(r != NULL);
    CHECK(r->n_lits == 2);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_P, k(L_b))));
    CHECK(kbo_eq(r->lits[1].atom, pred1(P_Q, k(L_b))));
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/demod-clause-no-change");
  {
    // eq_clause = (a = b); target = P(c).  No rewrite -> NULL.
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_c)), .sign = 0 };
    FolClause *r = fol_demodulate(eqc, tgt);
    CHECK(r == NULL);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/demod-not-unit-rejects");
  {
    // eq_clause has 2 literals -- not a unit equality, rejects.
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(2);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 0 };
    eqc->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *r = fol_demodulate(eqc, tgt);
    CHECK(r == NULL);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/demod-negative-eq-rejects");
  {
    // Negative equality -- not a rewrite rule, rejects.
    Term a_eq_b = pred2(0u, k(L_a), k(L_b));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = a_eq_b, .sign = 1 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *r = fol_demodulate(eqc, tgt);
    CHECK(r == NULL);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/demod-preserves-target-vars");
  {
    // Rule: f(x) = a.  Target: P(f(b), x).
    // Rewrite f(b) -> a in literal 0.  Literal 1 has bare `x`.
    // The result must keep `x` (var id 0) consistent across both
    // literals of the result -- not split into rule-x and target-x.
    Term f_x = pred1(L_f, v(0));
    Term eq_atom = pred2(0u, f_x, k(L_a));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = eq_atom, .sign = 0 };
    FolClause *tgt = fol_clause_new(2);
    tgt->lits[0] = (FolLit){ .atom = pred2(P_R, pred1(L_f, k(L_b)), v(0)), .sign = 0 };
    tgt->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *r = fol_demodulate(eqc, tgt);
    CHECK(r != NULL);
    CHECK(r->n_lits == 2);
    // Lit 0: R(a, v0) -- f(b) rewrote to a, but v0 must stay v0.
    Term lit0 = r->lits[0].atom;
    CHECK(term_ext(lit0) == P_R);
    Term lit0_kid0 = term_ctr_at(lit0, 0);
    CHECK(kbo_eq(lit0_kid0, k(L_a)));
    Term lit0_kid1 = term_ctr_at(lit0, 1);
    CHECK(term_tag(lit0_kid1) == TAG_FVR);
    CHECK(term_ext(lit0_kid1) == 0);
    // Lit 1: Q(v0) -- unchanged, v0 stays.
    Term lit1 = r->lits[1].atom;
    Term lit1_kid0 = term_ctr_at(lit1, 0);
    CHECK(term_tag(lit1_kid0) == TAG_FVR);
    CHECK(term_ext(lit1_kid0) == 0);
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(r);
  }

  TEST_BEGIN("fol/demod-with-unification");
  {
    // eq_clause = (f(x) = a).  target = P(f(b)).
    // σ = {x ↦ b}.  After rewrite: P(a).
    Term f_x = pred1(L_f, v(0));
    Term eq_atom = pred2(0u, f_x, k(L_a));
    FolClause *eqc = fol_clause_new(1);
    eqc->lits[0] = (FolLit){ .atom = eq_atom, .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_b))), .sign = 0 };
    FolClause *r = fol_demodulate(eqc, tgt);
    CHECK(r != NULL);
    CHECK(kbo_eq(r->lits[0].atom, pred1(P_P, k(L_a))));
    fol_clause_free(eqc);
    fol_clause_free(tgt);
    fol_clause_free(r);
  }

  // === CNF distribution ===========================================

  TEST_BEGIN("fol/distribute-atom-passthrough");
  {
    Term atom = pred1(P_P, k(L_a));
    Term d = fol_distribute(atom);
    CHECK(kbo_eq(d, atom));
  }

  TEST_BEGIN("fol/distribute-and-passthrough");
  {
    // (P ∧ Q) stays unchanged (already CNF).
    Term f = fol_mk_and(pred1(P_P, k(L_a)), pred1(P_Q, k(L_b)));
    Term d = fol_distribute(f);
    CHECK(kbo_eq(d, f));
  }

  TEST_BEGIN("fol/distribute-or-over-and");
  {
    // P ∨ (Q ∧ R)  =>  (P ∨ Q) ∧ (P ∨ R)
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term r = pred2(P_R, k(L_a), k(L_b));
    Term f = fol_mk_or(p, fol_mk_and(q, r));
    Term d = fol_distribute(f);
    Term expect = fol_mk_and(fol_mk_or(p, q), fol_mk_or(p, r));
    CHECK(kbo_eq(d, expect));
  }

  TEST_BEGIN("fol/distribute-and-over-or-left");
  {
    // (P ∧ Q) ∨ R  =>  (P ∨ R) ∧ (Q ∨ R)
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term r = pred2(P_R, k(L_a), k(L_b));
    Term f = fol_mk_or(fol_mk_and(p, q), r);
    Term d = fol_distribute(f);
    Term expect = fol_mk_and(fol_mk_or(p, r), fol_mk_or(q, r));
    CHECK(kbo_eq(d, expect));
  }

  // === clause extraction ==========================================

  TEST_BEGIN("fol/extract-unit-clause");
  {
    // Just an atom -> one clause with one positive literal.
    u32 n = 0;
    Term atom = pred1(P_P, k(L_a));
    FolClause **cs = fol_extract_clauses(atom, &n);
    CHECK(n == 1);
    CHECK(cs[0]->n_lits == 1);
    CHECK(cs[0]->lits[0].sign == 0);
    CHECK(kbo_eq(cs[0]->lits[0].atom, atom));
    fol_clause_free(cs[0]);
    free(cs);
  }

  TEST_BEGIN("fol/extract-negated-unit");
  {
    Term atom = pred1(P_P, k(L_a));
    Term neg  = fol_mk_not(atom);
    u32 n = 0;
    FolClause **cs = fol_extract_clauses(neg, &n);
    CHECK(n == 1);
    CHECK(cs[0]->n_lits == 1);
    CHECK(cs[0]->lits[0].sign == 1);
    CHECK(kbo_eq(cs[0]->lits[0].atom, atom));
    fol_clause_free(cs[0]);
    free(cs);
  }

  TEST_BEGIN("fol/extract-multi-clause");
  {
    // (P ∨ Q) ∧ (¬R ∨ S)
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term r = pred2(P_R, k(L_a), k(L_b));
    Term s_atom = pred1(P_P, k(L_c));
    Term f = fol_mk_and(fol_mk_or(p, q),
                         fol_mk_or(fol_mk_not(r), s_atom));
    u32 n = 0;
    FolClause **cs = fol_extract_clauses(f, &n);
    CHECK(n == 2);
    CHECK(cs[0]->n_lits == 2);
    CHECK(cs[1]->n_lits == 2);
    // First clause: P, Q positive.
    CHECK(cs[0]->lits[0].sign == 0);
    CHECK(cs[0]->lits[1].sign == 0);
    // Second clause: ¬R, S.
    CHECK(cs[1]->lits[0].sign == 1);
    CHECK(cs[1]->lits[1].sign == 0);
    fol_clause_free(cs[0]);
    fol_clause_free(cs[1]);
    free(cs);
  }

  // === Tseitin structural CNF ====================================

  TEST_BEGIN("fol/tseitin-atom-single-clause");
  {
    // Atom F: just emits the unit clause { F }.
    Term p = pred1(P_P, k(L_a));
    u32 n = 0;
    FolClause **cs = fol_tseitin_extract_clauses(p, &n);
    CHECK(n == 1);
    CHECK(cs[0]->n_lits == 1);
    CHECK(cs[0]->lits[0].sign == 0);
    CHECK(kbo_eq(cs[0]->lits[0].atom, p));
    fol_clause_free(cs[0]);
    free(cs);
  }

  TEST_BEGIN("fol/tseitin-and-emits-three-encoding-plus-unit");
  {
    // P ∧ Q: Tseitin emits
    //   aux ↔ P ∧ Q:  3 clauses
    //   + unit aux
    // = 4 clauses total.  Naïve distribute would emit { P }, { Q }
    // i.e. 2 clauses; Tseitin is BIGGER for this trivial case but
    // the asymptotic win shows on deep formulas.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term f = fol_mk_and(p, q);
    u32 n = 0;
    FolClause **cs = fol_tseitin_extract_clauses(f, &n);
    CHECK(n == 4);
    for (u32 i = 0; i < n; i++) fol_clause_free(cs[i]);
    free(cs);
  }

  TEST_BEGIN("fol/tseitin-or-emits-three-encoding-plus-unit");
  {
    // P ∨ Q: similar shape, 4 clauses total.
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term f = fol_mk_or(p, q);
    u32 n = 0;
    FolClause **cs = fol_tseitin_extract_clauses(f, &n);
    CHECK(n == 4);
    for (u32 i = 0; i < n; i++) fol_clause_free(cs[i]);
    free(cs);
  }

  TEST_BEGIN("fol/tseitin-aux-labels-are-recognized");
  {
    // After fol_tseitin_extract_clauses runs, each aux's label
    // should pass fol_is_tseitin_aux().  And NOT pass fol_is_skolem
    // (they're disjoint ranges).
    Term p = pred1(P_P, k(L_a));
    Term q = pred1(P_Q, k(L_b));
    Term f = fol_mk_and(p, q);
    u32 n = 0;
    FolClause **cs = fol_tseitin_extract_clauses(f, &n);
    u8 found_aux = 0;
    for (u32 i = 0; i < n; i++) {
      for (u32 j = 0; j < cs[i]->n_lits; j++) {
        u32 lab = term_ext(cs[i]->lits[j].atom);
        if (fol_is_tseitin_aux(lab)) {
          found_aux = 1;
          CHECK(!fol_is_skolem(lab));
        }
      }
    }
    CHECK(found_aux);
    for (u32 i = 0; i < n; i++) fol_clause_free(cs[i]);
    free(cs);
  }

  // Vampire's NewCNF (fol_name_newcnf): (a & b) | (c & d) | (e & f) at
  // threshold 2.  The first conjunction splits the clause in two, the
  // second the two in four, so the third sits in four clauses, past 2: it
  // is named, positively only, and NewCNF ends with 6 clauses.  At 8
  // nothing is named and the expansion is the 8 clauses of distribution.
  // Vampire's NNF writes an exclusive or as a conjunction, as NewCNF
  // expands it: ~(p <-> q) -> (p | q) & (~p | ~q); ours as a disjunction.
  TEST_BEGIN("fol/nnf-vampire-xor");
  {
    Term p = pred1(P_P, k(L_a)), q = pred1(P_Q, k(L_b));
    Term x = fol_mk_not(fol_mk_iff(p, q));
    Term np = fol_mk_not(p), nq = fol_mk_not(q);
    CHECK(kbo_eq(fol_nnf_vampire(x), fol_mk_and(fol_mk_or(p, q), fol_mk_or(np, nq))));
    CHECK(kbo_eq(fol_nnf(x), fol_mk_or(fol_mk_and(p, nq), fol_mk_and(np, q))));
    Term e = fol_mk_iff(p, q);
    CHECK(kbo_eq(fol_nnf_vampire(e), fol_nnf(e)));
  }

  TEST_BEGIN("fol/naming-upper-threshold");
  {
    fol_reset_tseitin();
    Term f = 0, ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0;
    // Count 2^15 clauses without distributing the disjunction.
    for (u32 i = 0; i < 15u; i++) {
      Term pair = fol_mk_and(pred1(P_P, k(100u + i)), pred1(P_Q, k(100u + i)));
      f = i == 0u ? pair : fol_mk_or(f, pair);
      if (i == 13u) {
        (void)fol_name_vampire(f, 32767u, &ennf, &defs, &kept, &n);
        CHECK_EQ(n, 0u);
      }
    }
    (void)fol_name_vampire(f, 32767u, &ennf, &defs, &kept, &n);
    CHECK_EQ(n, 1u);
    (void)fol_name_vampire(f, 0u, &ennf, &defs, &kept, &n);
    CHECK_EQ(n, 0u);
  }

  // Vampire's SimplifyFalseTrue, which runs before its Naming: $true and
  // $false (here the labels 90 and 91) fold into their parents.
  TEST_BEGIN("fol/simplify-true-false");
  {
    u32 LT = 90u, LF = 91u;
    Term t = k(LT), f = k(LF);
    Term pa = pred1(P_P, k(L_a)), pb = pred1(P_P, k(L_b));
    Term g = fol_mk_and(fol_mk_iff(fol_mk_and(t, pa), pa), fol_mk_iff(fol_mk_and(f, pa), f));
    CHECK(kbo_eq(fol_simplify_true_false(g, LT, LF), fol_mk_iff(pa, pa)));
    CHECK(kbo_eq(fol_simplify_true_false(fol_mk_imp(pa, f), LT, LF), fol_mk_not(pa)));
    CHECK(kbo_eq(fol_simplify_true_false(fol_mk_iff(f, pb), LT, LF), fol_mk_not(pb)));
    CHECK(kbo_eq(fol_simplify_true_false(fol_mk_iff(pb, t), LT, LF), pb));
    CHECK(kbo_eq(fol_simplify_true_false(fol_mk_or(pa, fol_mk_not(f)), LT, LF), t));
    CHECK(kbo_eq(fol_simplify_true_false(fol_mk_all(v(1u), fol_mk_or(pa, t)), LT, LF), t));
    Term h = fol_mk_imp(pa, fol_mk_or(pb, pa));
    CHECK(fol_simplify_true_false(h, LT, LF) == h);
  }

  // The mirrored NNF is Vampire's with every junction's arguments reversed.
  TEST_BEGIN("fol/nnf-mirror");
  {
    Term p = pred1(P_P, k(L_a)), q = pred1(P_Q, k(L_b)), r = pred1(P_P, k(L_c));
    Term np = fol_mk_not(p), nq = fol_mk_not(q), nr = fol_mk_not(r);
    CHECK(kbo_eq(fol_nnf_mirror(fol_mk_and(p, fol_mk_or(q, r))), fol_mk_and(fol_mk_or(r, q), p)));
    CHECK(kbo_eq(fol_nnf_mirror(fol_mk_imp(fol_mk_and(p, q), r)), fol_mk_or(r, fol_mk_or(nq, np))));
    CHECK(kbo_eq(fol_nnf_mirror(fol_mk_not(fol_mk_imp(p, r))), fol_mk_and(nr, p)));
    Term e = fol_mk_iff(p, q);
    CHECK(kbo_eq(fol_nnf_mirror(e), fol_mk_and(fol_mk_or(p, nq), fol_mk_or(q, np))));
    CHECK(kbo_eq(fol_nnf_mirror(fol_mk_not(e)), fol_mk_and(fol_mk_or(nq, np), fol_mk_or(q, p))));
    CHECK_EQ(fol_nnf_mirror_bounded(e, 2u), 0u);
  }

  // Every binder takes the next number in reading order; a variable bound
  // again inside is another one, and the outer one returns behind it.
  TEST_BEGIN("fol/rectify-reading");
  {
    Term p5 = pred1(P_P, v(5u)), q5 = pred1(P_Q, v(5u));
    Term f = fol_mk_all(v(5u), fol_mk_and(fol_mk_ex(v(5u), q5), fol_mk_or(p5, fol_mk_all(v(2u), pred2(P_R, v(2u), v(5u))))));
    Term g = fol_mk_all(v(0u), fol_mk_and(fol_mk_ex(v(1u), pred1(P_Q, v(1u))),
                                          fol_mk_or(pred1(P_P, v(0u)), fol_mk_all(v(2u), pred2(P_R, v(2u), v(0u))))));
    CHECK(kbo_eq(fol_rectify_reading(f), g));
    CHECK_EQ(fol_rectify_reading(g), g);
  }

  // Vampire's replacePurePredicates: Q becomes $true where it counts
  // positively and $false where negatively, and the constants fold away.
  TEST_BEGIN("fol/weaken-preds");
  {
    u32 LT = 90u, LF = 91u, Q = P_Q, R = P_R;
    Term p = pred1(P_P, k(L_a)), q = pred1(P_Q, k(L_b)), s = pred1(P_P, k(L_b)), t = pred1(P_P, k(L_c));
    Term r = pred2(P_R, k(L_a), k(L_b));
    Term np = fol_mk_not(p), nq = fol_mk_not(q);
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_and(p, q), drops_label, &Q, LT, LF), p));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_or(p, q), drops_label, &Q, LT, LF), k(LT)));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_or(p, nq), drops_label, &Q, LT, LF), k(LT)));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_imp(p, fol_mk_and(q, s)), drops_label, &Q, LT, LF), fol_mk_imp(p, s)));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_imp(q, p), drops_label, &Q, LT, LF), k(LT)));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_imp(fol_mk_or(q, p), s), drops_label, &Q, LT, LF), fol_mk_imp(p, s)));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_not(fol_mk_and(q, p)), drops_label, &Q, LT, LF), k(LT)));
    CHECK(kbo_eq(fol_weaken_preds(fol_mk_all(v(1u), fol_mk_and(np, q)), drops_label, &Q, LT, LF),
                 fol_mk_all(v(1u), np)));
    // An occurrence under an equivalence has both polarities.
    CHECK_EQ(fol_weaken_preds(fol_mk_iff(p, q), drops_label, &Q, LT, LF), 0u);
    // A junction an argument collapses to goes behind the others.
    Term f = fol_mk_or(fol_mk_and(q, fol_mk_or(p, s)), t);
    CHECK(kbo_eq(fol_weaken_preds(f, drops_label, &Q, LT, LF), fol_mk_or(t, fol_mk_or(p, s))));
    CHECK(fol_weaken_preds(f, drops_label, &R, LT, LF) == f);
    CHECK(fol_weaken_preds(fol_mk_iff(p, r), drops_label, &Q, LT, LF) != 0);
  }

  // Vampire runs Naming::apply_iter, where an equivalence with one side
  // named returns as its pos the neg it had before: in
  // (a1 & a2 & a3 & a4) => (b <=> (c1 & c2 & c3 & (e <=> f1 & f2))), as in
  // SWB's owl_bool_intersectionof_class_002, the right side counts 6 and 3
  // clauses, the equivalence 9 = T at threshold 8; its right side is named
  // and it returns pos 9, so the disjunction over it names it too.
  TEST_BEGIN("fol/naming-equivalence-pos-after-naming");
  {
    fol_reset_tseitin();
    Term a1 = pred2(P_R, k(L_a), k(L_b)), a2 = pred2(P_R, k(L_b), k(L_c));
    Term a3 = pred2(P_R, k(L_c), k(L_d)), a4 = pred2(P_R, k(L_d), k(L_a));
    Term b = pred1(P_P, k(L_a)), e = pred1(P_P, k(L_b));
    Term c1 = pred1(P_Q, k(L_a)), c2 = pred1(P_Q, k(L_b)), c3 = pred1(P_Q, k(L_c));
    Term f1 = pred1(P_P, k(L_c)), f2 = pred1(P_P, k(L_d));
    Term rhs = fol_mk_and(fol_mk_and(c1, c2), fol_mk_and(c3, fol_mk_iff(e, fol_mk_and(f1, f2))));
    Term g = fol_mk_imp(fol_mk_and(fol_mk_and(a1, a2), fol_mk_and(a3, a4)), fol_mk_iff(b, rhs));
    Term ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0;
    (void)fol_name_vampire_opts(g, 8u, &ennf, &defs, &kept, &n, 1u);
    CHECK_EQ(n, 2u);
    if (n == 2u) {
      Term body = term_ctr_at(defs[1], 1u);
      CHECK_EQ(term_ext(body), FOL_LAB_IFF);
      CHECK(kbo_eq(term_ctr_at(body, 0u), b));
      CHECK(kbo_eq(term_ctr_at(body, 1u), term_ctr_at(defs[0], 0u)));
    }
  }

  // Vampire reads (a & b | c & d) | e & f as e & f, then c & d, then a & b,
  // each with its arguments reversed (fol_vampire_order).  At threshold 2
  // NewCNF expands f & e into two clauses, d & c into four, and names b & a,
  // which sits in four; the name is defined one way.
  TEST_BEGIN("fol/newcnf-naming-replay-order");
  {
    fol_reset_tseitin();
    Term pa = pred1(P_P, k(L_a)), pb = pred1(P_P, k(L_b));
    Term qa = pred1(P_Q, k(L_a)), qb = pred1(P_Q, k(L_b));
    Term pc = pred1(P_P, k(L_c)), pd = pred1(P_P, k(L_d));
    Term f = fol_mk_or(fol_mk_or(fol_mk_and(pa, pb), fol_mk_and(qa, qb)), fol_mk_and(pc, pd));
    Term ba = fol_mk_and(pb, pa), dc = fol_mk_and(qb, qa), fe = fol_mk_and(pd, pc);
    CHECK(kbo_eq(fol_vampire_order(f), fol_mk_or(fe, fol_mk_or(dc, ba))));
    Term imp = fol_mk_imp(pa, fol_mk_or(pb, pc));
    CHECK(kbo_eq(fol_vampire_order(imp), fol_mk_imp(pa, fol_mk_or(pc, pb))));
    Term ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0;
    Term named = fol_name_newcnf_opts(f, 2u, &ennf, &defs, &kept, &n, 1u, UINT32_MAX, UINT32_MAX);
    CHECK_EQ(n, 1u);
    CHECK_EQ(g_fol_nc_clauses, 6u);
    CHECK(ennf != 0);
    Term atom = term_ctr_at(defs[0], 0u);
    CHECK(fol_is_tseitin_aux(term_ext(atom)));
    CHECK(kbo_eq(term_ctr_at(defs[0], 1u), ba));
    CHECK_EQ(term_ext(kept[0]), FOL_LAB_IMP);
    CHECK(kbo_eq(kept[0], fol_mk_imp(atom, ba)));
    CHECK(kbo_eq(named, fol_mk_or(fe, fol_mk_or(dc, atom))));
    named = fol_name_newcnf_opts(f, 8u, &ennf, &defs, &kept, &n, 1u, UINT32_MAX, UINT32_MAX);
    CHECK_EQ(n, 0u);
    CHECK_EQ(g_fol_nc_clauses, 8u);
    CHECK(named == f);
  }

  // NewCNF processes $true and $false (labels 90, 91) when they come off
  // its queue: t | a | $true is read $true first, which drops the one
  // clause, so neither a = q1 & q2 & q3 nor t = p(c) & p(d) is expanded;
  // read as an atom, $true lets a put t in three clauses and t is named.
  // A negated constant is the other one, and ((a & b) | $true) & (c | d)
  // keeps the one clause c | d.
  TEST_BEGIN("fol/newcnf-processes-constants");
  {
    fol_reset_tseitin();
    u32 LT = 90u, LF = 91u;
    Term t = fol_mk_and(pred1(P_P, k(L_c)), pred1(P_P, k(L_d)));
    Term a = fol_mk_and(fol_mk_and(pred1(P_Q, k(L_a)), pred1(P_Q, k(L_b))), pred1(P_Q, k(L_c)));
    Term f = fol_mk_or(fol_mk_or(t, a), k(LT));
    Term ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0;
    fol_name_newcnf_opts(f, 2u, &ennf, &defs, &kept, &n, 1u, UINT32_MAX, UINT32_MAX);
    CHECK_EQ(n, 1u);
    fol_name_newcnf_opts(f, 2u, &ennf, &defs, &kept, &n, 1u, LT, LF);
    CHECK_EQ(n, 0u);
    CHECK_EQ(g_fol_nc_clauses, 0u);
    Term g = fol_mk_or(fol_mk_or(t, a), fol_mk_not(k(LF)));
    fol_name_newcnf_opts(g, 2u, &ennf, &defs, &kept, &n, 1u, LT, LF);
    CHECK_EQ(n, 0u);
    CHECK_EQ(g_fol_nc_clauses, 0u);
    Term pa = pred1(P_P, k(L_a)), pb = pred1(P_P, k(L_b));
    Term h = fol_mk_and(fol_mk_or(fol_mk_and(pa, pb), k(LT)),
                        fol_mk_or(pred2(P_R, k(L_a), k(L_b)), pred2(P_R, k(L_b), k(L_a))));
    fol_name_newcnf_opts(h, 8u, &ennf, &defs, &kept, &n, 1u, LT, LF);
    CHECK_EQ(g_fol_nc_clauses, 1u);
  }

  // ![X]: (p(X) <=> ![Y]: (q(Y) => (r(X,Y) & p(Y)))): the clauses and their
  // literals stand as in Vampire's unit list, and the negative side of the
  // equivalence Skolemizes Y.
  TEST_BEGIN("fol/newcnf-clauses-in-list-order");
  for (u32 nm = 0u; nm <= 8u; nm += 8u) {
    Term px = pred1(P_P, v(0)), py = pred1(P_P, v(1)), qy = pred1(P_Q, v(1)), rxy = pred2(P_R, v(0), v(1));
    Term f = fol_mk_all(v(0), fol_mk_iff(px, fol_mk_all(v(1), fol_mk_imp(qy, fol_mk_and(rxy, py)))));
    Term ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0, nc = 0;
    CHECK(fol_name_newcnf_opts(f, nm, &ennf, &defs, &kept, &n, 1u, UINT32_MAX, UINT32_MAX) == f);
    FolClause **cls = fol_newcnf_clauses(&nc);
    CHECK_EQ(nc, 4u);
    FolLit want[4][3] = {
      {{.atom = qy, .sign = 0}, {.atom = px, .sign = 0}},
      {{.atom = qy, .sign = 1}, {.atom = rxy, .sign = 0}, {.atom = px, .sign = 1}},
      {{.atom = qy, .sign = 1}, {.atom = py, .sign = 0}, {.atom = px, .sign = 1}},
      {{.atom = py, .sign = 1}, {.atom = rxy, .sign = 1}, {.atom = px, .sign = 0}},
    };
    for (u32 i = 0u; i < nc; i++) {
      CHECK_EQ(cls[i]->n_lits, i == 0u ? 2u : 3u);
      for (u32 j = 0u; j < cls[i]->n_lits; j++) {
        CHECK(kbo_eq(cls[i]->lits[j].atom, want[i][j].atom) && cls[i]->lits[j].sign == want[i][j].sign);
      }
      fol_clause_free(cls[i]);
    }
    free(cls);
    CHECK_EQ(g_nc_nborn, 1u);
    CHECK(g_nc_born[0].of == 1u && !g_nc_born[0].name);
  }

  TEST_BEGIN("fol/newcnf-names-past-threshold");
  {
    fol_reset_tseitin();
    Term ab = fol_mk_and(pred1(P_P, k(L_a)), pred1(P_P, k(L_b)));
    Term cd = fol_mk_and(pred1(P_Q, k(L_a)), pred1(P_Q, k(L_b)));
    Term ef = fol_mk_and(pred1(P_P, k(L_c)), pred1(P_P, k(L_d)));
    Term f = fol_mk_or(fol_mk_or(ab, cd), ef);
    Term ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0;
    Term named = fol_name_newcnf(f, 2u, &ennf, &defs, &kept, &n);
    CHECK_EQ(n, 1u);
    CHECK_EQ(g_fol_nc_clauses, 6u);
    CHECK(ennf != 0);
    Term atom = term_ctr_at(defs[0], 0u);
    CHECK(fol_is_tseitin_aux(term_ext(atom)));
    CHECK(kbo_eq(term_ctr_at(defs[0], 1u), ef));
    CHECK_EQ(term_ext(kept[0]), FOL_LAB_IMP);
    CHECK(kbo_eq(kept[0], fol_mk_imp(atom, ef)));
    CHECK(kbo_eq(named, fol_mk_or(fol_mk_or(ab, cd), atom)));
    named = fol_name_newcnf(f, 8u, &ennf, &defs, &kept, &n);
    CHECK_EQ(n, 0u);
    CHECK_EQ(g_fol_nc_clauses, 8u);
    CHECK(named == f);
  }

  // Under an equivalence a named subformula occurs in both polarities:
  // p <-> ((a & b) | (c & d) | (e & f)) names e & f, and the clause set
  // keeps the whole definition.  A repeated literal and a complementary
  // pair are dropped as NewCNF's pushLiteral drops them: (a | a | ~a)
  // leaves no clause.
  TEST_BEGIN("fol/newcnf-polarity-and-tautologies");
  {
    fol_reset_tseitin();
    Term ab = fol_mk_and(pred1(P_P, k(L_a)), pred1(P_P, k(L_b)));
    Term cd = fol_mk_and(pred1(P_Q, k(L_a)), pred1(P_Q, k(L_b)));
    Term ef = fol_mk_and(pred1(P_P, k(L_c)), pred1(P_P, k(L_d)));
    Term f = fol_mk_iff(pred1(P_Q, k(L_c)), fol_mk_or(fol_mk_or(ab, cd), ef));
    Term ennf = 0, *defs = NULL, *kept = NULL;
    u32 n = 0;
    fol_name_newcnf(f, 2u, &ennf, &defs, &kept, &n);
    CHECK(n >= 1u);
    for (u32 i = 0; i < n; i++) {
      CHECK(kept[i] == defs[i]);
    }
    Term a = pred1(P_P, k(L_a));
    Term t = fol_mk_or(fol_mk_or(a, a), fol_mk_not(a));
    fol_name_newcnf(t, 2u, &ennf, &defs, &kept, &n);
    CHECK_EQ(n, 0u);
    CHECK_EQ(g_fol_nc_clauses, 0u);
  }

  TEST_BEGIN("fol/tseitin-e2e-smoke");
  {
    // Smallest end-to-end test: P ∧ ¬P (contradiction) -> empty.
    // Via Tseitin: aux ↔ (P ∧ ¬P) yields the contradiction encoding;
    // saturation should reach UNSAT.
    Term p = pred1(P_P, k(L_a));
    Term conj = fol_mk_and(p, fol_mk_not(p));    // unsatisfiable
    u32 nc = 0;
    FolClause **clauses = fol_formula_to_clauses_tseitin(conj, &nc);
    CHECK(nc > 0);
    CnfState *s = cnf_init(1024);
    for (u32 i = 0; i < nc; i++) cnf_add_clause(s, clauses[i]);
    free(clauses);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  // === end-to-end formula -> clauses -> PROVED ====================

  TEST_BEGIN("fol/e2e-modus-ponens");
  {
    // ∀x. P(x) -> Q(x)
    // P(a)
    // ¬Q(a)
    // Expect: empty clause derivable via cnf_run.
    Term x = v(0);
    Term px = pred1(P_P, x);
    Term qx = pred1(P_Q, x);
    Term formula = fol_mk_all(x, fol_mk_imp(px, qx));

    u32 nc = 0;
    FolClause **clauses = fol_formula_to_clauses(formula, &nc);
    CHECK(nc == 1);
    // The single clause is ¬P(x) ∨ Q(x).
    CHECK(clauses[0]->n_lits == 2);

    CnfState *s = cnf_init(128);
    cnf_add_clause(s, clauses[0]);
    free(clauses);

    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    cnf_add_clause(s, c2);

    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c3);

    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/e2e-existential-witness");
  {
    // ∃x.P(x)   (one positive existential, no other axioms).
    // After Skolemization: P(sk_0).  Saturation: one clause, no
    // resolution possible -> QUEUE_EMPTY (satisfiable).
    Term y = v(0);
    Term formula = fol_mk_ex(y, pred1(P_P, y));
    u32 nc = 0;
    FolClause **clauses = fol_formula_to_clauses(formula, &nc);
    CHECK(nc == 1);
    CHECK(clauses[0]->n_lits == 1);
    // The atom should be P(sk_0) where sk_0 is a fresh Skolem.
    Term arg = term_ctr_at(clauses[0]->lits[0].atom, 0);
    CHECK(fol_is_skolem(term_ext(arg)));

    CnfState *s = cnf_init(64);
    cnf_add_clause(s, clauses[0]);
    free(clauses);
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/e2e-russell-style");
  {
    // The "barber" / Russell-style: ¬(∃x.∀y. shaves(x, y) <-> ¬shaves(y, y)).
    // The negation is the test conjecture; if we drop the negation
    // and produce clauses, saturation should derive the contradiction.
    // We craft it directly as the clause-form refutation target:
    //
    // ∃x.∀y.(shaves(x, y) <-> ¬shaves(y, y))
    // ==> Skolemize x -> b (the barber).
    // ∀y. shaves(b, y) <-> ¬shaves(y, y)
    // <-> expansion produces two clauses each direction.
    //
    // For simplicity: prove that ∃y.(¬shaves(y, y)) implies that we
    // have a witness whose shaves(b, witness) leads to contradiction
    // with both polarities.
    //
    // Direct refutation: assume shaves(b, b) <-> ¬shaves(b, b).
    // After NNF + skolem + CNF: yields the empty clause via
    // resolution.
    Term b = v(0);                                  // barber
    Term shaves_bb = pred2(P_R, b, b);              // shaves(b, b)
    Term phi = fol_mk_iff(shaves_bb, fol_mk_not(shaves_bb));
    // Wrap to make x_0 universal (so saturation works post-Skolem).
    Term f = fol_mk_all(b, phi);
    u32 nc = 0;
    FolClause **clauses = fol_formula_to_clauses(f, &nc);
    CnfState *s = cnf_init(256);
    for (u32 i = 0; i < nc; i++) cnf_add_clause(s, clauses[i]);
    free(clauses);
    AtpStatus st = cnf_run(s);
    // Russell paradox: this should yield the empty clause.
    CHECK(st == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/skolem-nested-quantifier-scope");
  {
    // ∀x.∀y.∃z.R(x, y, z): z becomes sk(x, y).
    // (Need 3-arg predicate; use existing labels P_P / etc. for a
    //  simpler test: ∀x.∃z.(P(x) ∧ Q(z)).)
    fol_reset_skolem();
    Term x = v(0);
    Term z = v(1);
    Term inner = fol_mk_and(pred1(P_P, x), pred1(P_Q, z));
    Term f = fol_mk_all(x, fol_mk_ex(z, inner));
    Term n = fol_skolemize(fol_nnf(f));
    // Result: P(x) ∧ Q(sk(x)).
    CHECK(term_ext(n) == FOL_LAB_AND);
    Term q_atom = term_ctr_at(n, 1);
    CHECK(term_ext(q_atom) == P_Q);
    Term sk = term_ctr_at(q_atom, 0);
    CHECK(fol_is_skolem(term_ext(sk)));
    CHECK(term_ctr_n(sk) == 1);
    CHECK(kbo_eq(term_ctr_at(sk, 0), x));
  }

  TEST_BEGIN("fol/wide-clause-chunks-into-narrow-pieces");
  {
    // R(x, c0) | ... | R(x, c69): one variable-connected component past
    // FOL_WIDE_LITS.  It chunks into pieces of at most 8 literals linked by
    // aux atoms over x, every original literal kept, and the pieces
    // refute against the 70 units ~R(a, ci).
    fol_reset_tseitin();
    const u32 W = 70u;
    Term x = v(0);
    Term f = pred2(P_R, x, k(100u));
    for (u32 i = 1; i < W; i++) f = fol_mk_or(f, pred2(P_R, x, k(100u + i)));
    u32 n = 0;
    FolClause **cs = fol_extract_clauses(f, &n);
    CHECK(n > 1u);
    u32 orig = 0u, aux_ok = 1u, narrow = 1u;
    for (u32 c = 0; c < n; c++) {
      if (cs[c]->n_lits > 8u) narrow = 0u;
      for (u32 l = 0; l < cs[c]->n_lits; l++) {
        Term a = cs[c]->lits[l].atom;
        if (term_ext(a) == P_R) orig++;
        else if (!fol_is_tseitin_aux(term_ext(a)) || term_ctr_n(a) != 1u) aux_ok = 0u;
      }
    }
    CHECK(narrow);
    CHECK(aux_ok);
    CHECK_EQ(orig, W);
    CnfState *st = cnf_init(1u << 20);
    for (u32 c = 0; c < n; c++) cnf_add_clause(st, cs[c]);
    free(cs);
    for (u32 i = 0; i < W; i++) {
      FolClause *u = fol_clause_new(1);
      u->lits[0] = (FolLit){ .atom = pred2(P_R, k(L_a), k(100u + i)), .sign = 1 };
      cnf_add_clause(st, u);
    }
    CHECK(cnf_run(st) == ATP_PROVED);
    cnf_free(st);
  }

  TEST_BEGIN("fol/wide-clause-names-disjoint-components");
  {
    // ~P0(x0) | ... | ~P84(x84), no variable shared: the negated
    // conjecture ?[X]:P0(X) & ... & ?[X]:P84(X).  Each literal is named
    // by a propositional atom (P_i(x) -> d_i, a one-condition Horn rule)
    // and the goal over the d_i chunks into Horn pieces of at most 8
    // literals: no clause gains a second positive literal.  With the 85
    // facts P_i(ci) the set refutes.
    fol_reset_tseitin();
    const u32 W = 85u;
    Term f = fol_mk_not(pred1(200u, v(0)));
    for (u32 i = 1; i < W; i++) f = fol_mk_or(f, fol_mk_not(pred1(200u + i, v(i))));
    u32 n = 0;
    FolClause **cs = fol_extract_clauses(f, &n);
    u32 named = 0u, narrow = 1u, horn = 1u;
    for (u32 c = 0; c < n; c++) {
      if (cs[c]->n_lits > 8u) narrow = 0u;
      u32 pos = 0u, orig = 0u;
      for (u32 l = 0; l < cs[c]->n_lits; l++) {
        Term a = cs[c]->lits[l].atom;
        if (cs[c]->lits[l].sign == 0u) pos++;
        if (!fol_is_tseitin_aux(term_ext(a))) orig++;
        else if (term_ctr_n(a) != 0u) horn = 0u;   // names are propositional
      }
      if (pos > 1u) horn = 0u;
      if (orig > 0u) {
        CHECK_EQ(orig, 1u);
        CHECK_EQ(cs[c]->n_lits, 2u);
        named++;
      }
    }
    CHECK(narrow);
    CHECK(horn);
    CHECK_EQ(named, W);
    CnfState *st = cnf_init(1u << 20);
    for (u32 c = 0; c < n; c++) cnf_add_clause(st, cs[c]);
    free(cs);
    for (u32 i = 0; i < W; i++) {
      FolClause *u = fol_clause_new(1);
      u->lits[0] = (FolLit){ .atom = pred1(200u + i, k(300u + i)), .sign = 0 };
      cnf_add_clause(st, u);
    }
    CHECK(cnf_run(st) == ATP_PROVED);
    cnf_free(st);
    // Satisfiable without the fact for P84: the names add no refutation.
    fol_reset_tseitin();
    u32 n2 = 0;
    FolClause **cs2 = fol_extract_clauses(f, &n2);
    CnfState *st2 = cnf_init(1u << 20);
    for (u32 c = 0; c < n2; c++) cnf_add_clause(st2, cs2[c]);
    free(cs2);
    for (u32 i = 0; i + 1u < W; i++) {
      FolClause *u = fol_clause_new(1);
      u->lits[0] = (FolLit){ .atom = pred1(200u + i, k(300u + i)), .sign = 0 };
      cnf_add_clause(st2, u);
    }
    CHECK(cnf_run(st2) == ATP_QUEUE_EMPTY);
    cnf_free(st2);
  }

  TEST_BEGIN("fol/distribute-builds-each-clause-once");
  {
    // (a1 & ... & a60) | (b1 & ... & b60): 3600 clauses ai | bj,
    // a-major, and the heap grows by the result alone -- distributing a
    // joined side again per conjunct of the other allocated ~N^3 nodes.
    const u32 N = 60u;
    Term A = pred1(P_P, k(1000u)), B = pred1(P_Q, k(2000u));
    for (u32 i = 1; i < N; i++) {
      A = fol_mk_and(A, pred1(P_P, k(1000u + i)));
      B = fol_mk_and(B, pred1(P_Q, k(2000u + i)));
    }
    Term f = fol_mk_or(A, B);
    u64 h0 = CURRENT_CTX->heap_next;
    Term d = fol_distribute(f);
    u64 used = CURRENT_CTX->heap_next - h0;
    CHECK(used < 16u * (u64)N * N);
    u32 n = 0;
    FolClause **cs = fol_extract_clauses(d, &n);
    CHECK_EQ(n, N * N);
    u32 ok = (cs != NULL);
    for (u32 c = 0; ok && c < n; c++) {
      ok = cs[c]->n_lits == 2u &&
           kbo_eq(cs[c]->lits[0].atom, pred1(P_P, k(1000u + c / N))) &&
           kbo_eq(cs[c]->lits[1].atom, pred1(P_Q, k(2000u + c % N)));
    }
    CHECK(ok);
    for (u32 c = 0; c < n; c++) fol_clause_free(cs[c]);
    free(cs);
    CHECK(kbo_eq(d, dist_ref(f)));
    // Random NNF formulas: the same terms as the old distribution.
    u32 s = 20260929u, same = 1u;
    for (u32 t = 0; t < 300u && same; t++) {
      Term g = rand_nnf(&s, 6u);
      same = kbo_eq(fol_distribute(g), dist_ref(g));
    }
    CHECK(same);
  }

  TEST_BEGIN("fol/walkers-match-recursive-oracles");
  {
    // Random formulas over every connective, shadowing binders
    // included: NNF terms; Skolem terms and label counts (from raw and
    // from NNF input); distributed terms and their clauses, in order;
    // Tseitin clauses and name counts.
    u32 s = 20260930u;
    int nnf_ok = 1, sk_ok = 1, dist_ok = 1, ts_ok = 1, n_dist = 0;
    for (u32 t = 0; t < 600u; t++) {
      Term f = rand_fol(&s, 2u + t % 7u, (t % 3u == 0u) ? 12u : 4u);
      Term n1 = fol_nnf(f);
      nnf_ok &= teq(n1, nnf_ref(f, 0u));
      for (int raw = 0; raw < 2; raw++) {
        Term in = raw ? f : n1;
        fol_reset_skolem();
        Term s1 = fol_skolemize(in);
        u32 c1 = g_fol_skolem_next;
        fol_reset_skolem();
        Term s0 = sk_rect_ref(in);
        sk_ok &= teq(s1, s0) && c1 == g_fol_skolem_next;
      }
      fol_reset_skolem();
      Term sk = fol_skolemize(n1);
      if (dist_ok && est_ref(sk) <= 2000u) {
        Term d1 = fol_distribute(sk);
        Term d0 = distribute_ref(sk);
        dist_ok &= teq(d1, d0);
        u32 m1 = 0u, m0 = 0u, cap0 = 0u;
        fol_reset_tseitin();
        FolClause **x1 = fol_extract_clauses(d1, &m1);
        fol_reset_tseitin();
        FolClause **x0 = NULL;
        extract_and_ref(d0, &x0, &m0, &cap0);
        dist_ok &= clauses_eq(x1, m1, x0, m0);
        clauses_free(x1, m1);
        clauses_free(x0, m0);
        n_dist++;
      }
      u32 m1 = 0u, m0 = 0u, cap0 = 0u;
      fol_reset_tseitin();
      FolClause **t1 = fol_tseitin_extract_clauses(sk, &m1);
      u32 a1 = g_fol_tseitin_next;
      fol_reset_tseitin();
      FolClause **t0 = NULL;
      FolLit root = tseitin_ref(sk, &t0, &m0, &cap0);
      fol_tseitin_emit(&t0, &m0, &cap0, &root, 1u);
      ts_ok &= clauses_eq(t1, m1, t0, m0) && a1 == g_fol_tseitin_next;
      clauses_free(t1, m1);
      clauses_free(t0, m0);
    }
    CHECK(nnf_ok);
    CHECK(sk_ok);
    CHECK(dist_ok);
    CHECK(ts_ok);
    CHECK(n_dist > 200);
    // Wide universal scopes (past REWRITE_MAX_ARITY universals): the
    // Skolem term keeps the universals its body mentions, an inner one
    // included.
    int wide_ok = 1;
    for (u32 w = 15u; w < 24u; w++) {
      Term inner = fol_mk_ex(v(41u), fol_mk_and(pred2(P_R, v(41u), v(40u)),
                                                pred2(P_R, v(w - 3u), v(41u))));
      Term f = fol_mk_ex(v(40u), fol_mk_and(pred2(P_R, v(40u), v(w % 5u)), inner));
      for (u32 i = w; i-- > 0u;) f = fol_mk_all(v(i), f);
      fol_reset_skolem();
      Term s1 = fol_skolemize(f);
      fol_reset_skolem();
      wide_ok &= teq(s1, sk_rect_ref(f)) && g_fol_skolem_next == 2u;
    }
    CHECK(wide_ok);
    // Quantifier blocks: existential runs Skolemized at once must give
    // what one binder at a time gives (shadowing and capture included),
    // under narrow and wide universal scopes.
    int run_ok = 1;
    for (u32 t = 0; t < 1500u; t++) {
      Term f = rand_prefixed(&s, (t % 2u) ? 5u : 9u, (t % 5u == 0u) ? 17u : t % 4u);
      for (int raw = 0; raw < 2; raw++) {
        Term in = raw ? f : fol_nnf(f);
        fol_reset_skolem();
        Term s1 = fol_skolemize(in);
        u32 c1 = g_fol_skolem_next;
        fol_reset_skolem();
        Term s0 = sk_rect_ref(in);
        run_ok &= teq(s1, s0) && c1 == g_fol_skolem_next;
      }
    }
    CHECK(run_ok);
    // A 30k-binder existential prefix over a formula mentioning every
    // variable: one substitution walk, each variable its own Skolem
    // constant.
    {
      const u32 K = 30000u;
      Term body = pred1(P_P, v(0u));
      for (u32 i = 1; i < K; i++) body = fol_mk_and(body, pred1(P_P, v(i)));
      Term f = body;
      for (u32 i = K; i-- > 0u;) f = fol_mk_ex(v(i), f);
      fol_reset_skolem();
      Term sk = fol_skolemize(f);
      CHECK_EQ(g_fol_skolem_next, K);
      int consts = 1;
      Term spine = sk;
      for (u32 i = K - 1u; consts && i > 0u; i--) {
        Term a = term_ctr_at(spine, 1u);
        Term c = term_ctr_at(a, 0u);
        consts = term_ext(spine) == FOL_LAB_AND && term_ext(a) == P_P &&
                 term_ext(c) == FOL_LAB_SKOLEM_BASE + i && term_ctr_n(c) == 0u;
        spine = term_ctr_at(spine, 0u);
      }
      CHECK(consts);
    }
  }

  TEST_BEGIN("fol/walkers-take-any-depth");
  {
    // A 200k-conjunct chain, left-nested as the TPTP parser builds it,
    // under a universal and an existential binder: past any C stack
    // (HWV061+1 is 117k levels; one frame per level overflowed 8 MB in
    // fol_nnf_rec).
    const u32 N = 200000u;
    Term chain = pred2(P_R, v(0u), k(L_a));
    for (u32 i = 1; i < N; i++) {
      chain = fol_mk_and(chain, pred2(P_R, v(i % 2u), k(1000u + i % 5000u)));
    }
    Term f = fol_mk_all(v(0u), fol_mk_ex(v(1u), chain));
    CHECK_EQ(fol_depth(f, 1000000u), N + 3u);
    CHECK_EQ(fol_depth(f, 100u), 100u);
    CHECK(teq(fol_nnf(fol_mk_not(fol_mk_not(f))), f));
    // ~f: ?[x0] ![x1] of an OR chain of negated atoms, left-nested.
    Term g = fol_nnf(fol_mk_not(f));
    int shape = term_ext(g) == FOL_LAB_EX && term_ext(term_ctr_at(g, 1u)) == FOL_LAB_ALL;
    Term spine = term_ctr_at(term_ctr_at(g, 1u), 1u);
    for (u32 i = N - 1u; shape && i > 0u; i--) {
      shape = term_ext(spine) == FOL_LAB_OR &&
              term_ext(term_ctr_at(spine, 1u)) == FOL_LAB_NOT;
      spine = term_ctr_at(spine, 0u);
    }
    CHECK(shape && term_ext(spine) == FOL_LAB_NOT);
    // Skolemized, distributed, extracted: N unit clauses in chain order,
    // x1 read as sk0(x0).
    fol_reset_skolem();
    Term sk = fol_skolemize(fol_nnf(f));
    CHECK_EQ(g_fol_skolem_next, 1u);
    Term sk0 = term_new_ctr(FOL_LAB_SKOLEM_BASE, (Term[]){ v(0u) }, 1u);
    u32 m = 0u;
    FolClause **cs = fol_extract_clauses(fol_distribute(sk), &m);
    CHECK_EQ(m, N);
    int units = (cs != NULL && m == N);
    for (u32 i = 0; units && i < N; i++) {
      Term want = (i == 0u) ? pred2(P_R, v(0u), k(L_a))
                            : pred2(P_R, (i % 2u) ? sk0 : v(0u), k(1000u + i % 5000u));
      units = cs[i]->n_lits == 1u && cs[i]->lits[0].sign == 0u &&
              teq(cs[i]->lits[0].atom, want);
    }
    CHECK(units);
    clauses_free(cs, m);
    // Tseitin over a 12k-deep disjunction chain: one name per compound,
    // the recursive oracle's clauses exactly (the oracle's own frames
    // bound the depth; every compound's name collects its subformula's
    // variables, quadratic in the chain).
    const u32 M = 12000u;
    Term ors = pred1(P_P, k(L_a));
    for (u32 i = 1; i < M; i++) ors = fol_mk_or(ors, pred1(P_Q, k(1000u + i)));
    u32 m1 = 0u, m0 = 0u, cap0 = 0u;
    fol_reset_tseitin();
    FolClause **t1 = fol_tseitin_extract_clauses(ors, &m1);
    CHECK_EQ(g_fol_tseitin_next, M - 1u);
    CHECK_EQ(m1, 3u * (M - 1u) + 1u);
    fol_reset_tseitin();
    FolClause **t0 = NULL;
    FolLit root = tseitin_ref(ors, &t0, &m0, &cap0);
    fol_tseitin_emit(&t0, &m0, &cap0, &root, 1u);
    CHECK(clauses_eq(t1, m1, t0, m0));
    clauses_free(t1, m1);
    clauses_free(t0, m0);
  }

  // --- superposition mode (cnf_set_sup / cnf_set_discount) ------------
  // KBO with unit weights and precedence a > b > f > c.
  static const u32 SW[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
  static const u32 SP[32] = {0,0,0,0,0,0,0,0,0,0, 9,3,2,1,0};
  KboConfig skbo = { .weights = SW, .precedence = SP, .n_labels = 16, .var_weight = 1u };

  test_rewrite_root();
  test_sorted_saturation();
  test_bdem_shared_key(&skbo);
  test_discount_forward();
  test_vgen_indexed_subterms();
  test_proxy_indexes();
  test_paramod_deadline();
  test_bdem_deadline();
  test_discount_bdem();

  TEST_BEGIN("fol/sat-ueq-dirs-oriented");
  {
    // A unit equation demodulates in the directions the ordering allows:
    // a = b and b = a both rewrite a to b, f(X) = X rewrites only f(X),
    // X = Y never; an unorientable side rewrites only if it holds every
    // variable of the other (EqHelper::getDemodulationLHSIterator), so
    // f(X) = f(Y) never.  Without an ordering the rule runs left to right
    // only.
    CnfState *s = cnf_init(16);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, k(L_b), k(L_a))), 1u);
    cnf_set_kbo(s, &skbo);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, k(L_a), k(L_b))), 1u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, k(L_b), k(L_a))), 2u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, pred1(L_f, v(0)), v(0))), 1u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, v(0), pred1(L_f, v(0)))), 2u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, v(0), v(1))), 0u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, pred1(L_f, v(0)), pred1(L_f, v(1)))), 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-ueq-register-oriented");
  {
    // A rule the ordering orients when it is registered rewrites every
    // instance (the ordering is stable under substitution), so it is
    // marked and its instances are not compared again; f(X) = f(Y) has no
    // side that may rewrite.  The root of a non-variable left side is
    // recorded for the demodulation lookup.
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    Term atoms[] = { pred2(0u, pred1(L_f, v(0)), v(0)),
                     pred2(0u, k(L_b), k(L_a)),
                     pred2(0u, pred1(L_f, v(0)), pred1(L_f, v(1))) };
    for (u32 i = 0u; i < 3u; i++) {
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){.atom = atoms[i], .sign = 0};
      i32 id = cnf_add_clause(s, rule);
      CHECK(id >= 0);
      if (id >= 0) {
        cnf_ueq_register(s, (u32)id);
      }
    }
    CHECK_EQ(s->n_ueq, 2u);
    CHECK(s->n_ueq == 2u && s->ueq_ori[0] == 1u && s->ueq_ori[1] == 1u);
    CHECK(kbo_eq(s->ueq_lhs[1], k(L_a)));
    CHECK(cnf_demod_root_maybe(s, L_f) && cnf_demod_root_maybe(s, L_a));
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-demod-encompassment-and-doe");
  {
    // f(X) = X rewrites the unit f(a) = a at the top of a side only under
    // encompassment (Vampire's drc=encompass): f(a) is a proper instance
    // of f(X), though the instance f(a) = a is no smaller than the clause.
    // Under doe (demodulate equational literals only) P(f(a)) stays.
    for (u8 mode = 0u; mode < 3u; mode++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      s->drc = (mode == 1u);
      s->doe = (mode == 2u);
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), v(0)), .sign = 0 };
      i32 id = cnf_add_clause(s, rule);
      CHECK(id >= 0);
      if (id >= 0) {
        cnf_ueq_register(s, (u32)id);
      }
      FolClause *c = fol_clause_new(1);
      c->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, k(L_a)), k(L_a)), .sign = 0 };
      cnf_forward_demod(s, &c, 0u);
      CHECK(c != NULL && kbo_eq(term_ctr_at(c->lits[0].atom, 0u),
                                mode == 1u ? k(L_a) : pred1(L_f, k(L_a))));
      fol_clause_free(c);
      FolClause *d = fol_clause_new(1);
      d->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
      cnf_forward_demod(s, &d, 0u);
      CHECK(d != NULL && kbo_eq(d->lits[0].atom,
                                pred1(P_P, mode == 2u ? pred1(L_f, k(L_a)) : k(L_a))));
      fol_clause_free(d);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-inner-rewriting");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    s->irw = 1u;
    Term x = v(0u), y = v(1u), a = k(L_a), b = k(L_b);
    Term fx = pred1(L_f, x), xf = pred2(0u, x, fx);
    Term pa = pred1(P_P, a), pb = pred1(P_P, b);
    Term ab = pred2(0u, a, b), ba = pred2(0u, b, a), bb = pred2(0u, b, b);
    Term nested = pred2(P_R, pred1(L_f, pred1(L_f, x)), pred1(L_f, x));
    Term qfx = pred1(P_Q, pred1(L_f, x)), pfa = pred1(P_P, pred1(L_f, a));
    const struct {
      Term in[4], out[4];
      u8 signs[4], n, taut;
    } cases[] = {
      // Separate copies on either side of the rule. The new outer f(X)
      // waits for a second pass, and the instance f(a) stays unchanged.
      {{nested, xf, qfx, pfa}, {pred2(P_R, fx, x), xf, pred1(P_Q, x), pfa}, {0, 1, 1, 0}, 4, 0},
      {{xf, pfa}, {0}, {1, 0}, 2, 0},
      {{xf, pred1(P_Q, pred1(L_f, y))}, {0}, {1, 0}, 2, 0},
      {{pred2(0u, x, y), pred2(P_R, x, y)}, {0}, {1, 0}, 2, 0},
      {{ab, pa}, {0}, {0, 0}, 2, 0},
      {{ab, pb}, {0}, {1, 0}, 2, 0},
      {{ba, pa}, {ba, pb}, {1, 0}, 2, 0},
      // b != b remains for another simplifier. A positive b = b
      // discards the clause, even after an earlier literal changed.
      {{ab, ba}, {ab, bb}, {1, 1}, 2, 0},
      {{ab, ba}, {0}, {1, 0}, 2, 1},
      {{ab, pa, ba}, {0}, {1, 0, 0}, 3, 1},
    };
    for (u32 i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
      FolClause *in = ar_clause(cases[i].n, cases[i].in, cases[i].signs);
      u8 taut = 0u;
      FolClause *out = cnf_irw_once(s, in, &taut);
      CHECK_EQ(taut, cases[i].taut);
      CHECK_EQ(out != NULL, cases[i].out[0] != 0);
      CHECK_EQ(in->n_lits, cases[i].n);
      for (u32 j = 0u; j < cases[i].n; j++) {
        CHECK_EQ(in->lits[j].atom, cases[i].in[j]);
        CHECK_EQ(in->lits[j].sign, cases[i].signs[j]);
      }
      if (out != NULL) {
        CHECK(out != in && out->lits != in->lits);
        if (out == in || out->lits == in->lits) {
          fol_clause_free(in);
          continue;
        }
        FolClause *want = ar_clause(cases[i].n, cases[i].out, cases[i].signs);
        CHECK(clauses_eq(&out, 1u, &want, 1u));
        fol_clause_free(want);
        fol_clause_free(out);
      }
      fol_clause_free(in);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-inner-rewriting-first-applicable");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    s->irw = 1u;
    Term a = k(L_a), b = k(L_b), c = k(L_c);
    Term ab = pred2(0u, a, b), bc = pred2(0u, b, c);
    u8 signs[] = {1, 1, 0};
    FolClause *in = ar_clause(3u, (Term[]){ab, bc, pred2(P_R, a, b)}, signs);
    // a > b > c. Both rules apply initially. On the second call only
    // b -> c applies, including inside the first disequality.
    Term expected[][3] = {{ab, bc, pred2(P_R, b, b)}, {pred2(0u, a, c), bc, pred2(P_R, c, c)}};
    for (u32 i = 0u; i < 2u; i++) {
      u8 taut = 0u;
      FolClause *out = cnf_irw_once(s, in, &taut);
      CHECK(!taut && out != NULL);
      if (out == NULL) {
        break;
      }
      FolClause *want = ar_clause(3u, expected[i], signs);
      CHECK(clauses_eq(&out, 1u, &want, 1u));
      fol_clause_free(want);
      fol_clause_free(in);
      in = out;
    }
    u8 taut = 0u;
    FolClause *last = cnf_irw_once(s, in, &taut);
    CHECK(last == NULL && !taut);
    fol_clause_free(last);
    fol_clause_free(in);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-inner-rewriting-admission");
  {
    Term a = k(L_a), b = k(L_b);
    for (u8 late = 0u; late < 2u; late++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_avatar(s, 2u);
      cnf_set_sac(s, 0u);
      s->irw = 1u;
      FolClause *input = ar_clause(2u, (Term[]){pred2(0u, a, b), pred1(P_P, a)}, (u8[]){1, 0});
      g_cnf_late = late;
      if (late) {
        g_cnf_age_of = 0u;
      }
      i32 id = cnf_add_clause(s, input);
      g_cnf_late = 0u;
      CHECK_EQ(g_cnf_age_of, FOL_NO_PARENT);
      CHECK_EQ(id, late ? -1 : 0);
      CHECK_EQ(s->status, late ? ATP_ABORTED : ATP_RUNNING);
      CHECK_EQ(s->n, late ? 0u : 4u);
      CHECK_EQ(s->n_split, late ? 0u : 1u);
      if (s->n_split == 1u) {
        CHECK_EQ(s->split_orig[0], 1u);
        CHECK_EQ(s->trace[1].rule, FOL_INF_IRW);
        CHECK_EQ(s->trace[1].parent_a, 0u);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-inner-rewriting-equality-seed");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    s->irw = 1u;
    Term x = v(0u), y = v(1u), z = v(2u), fx = pred1(L_f, x);
    Term a = k(L_a), b = k(L_b);
    Term pair = pred2(0u, pred2(15u, y, a), pred2(15u, b, z));
    Term atoms[] = {pred2(0u, fx, x), pair, pred2(P_R, fx, pred2(15u, y, z))};
    i32 id = cnf_add_clause(s, ar_clause(3u, atoms, (u8[]){1, 1, 0}));
    CHECK_EQ(id, 0);
    CHECK_EQ(s->n, 2u);
    cnf_seed_equality_resolution(s, (u32)id);
    CHECK_EQ(s->n, 3u);
    if (s->n == 3u) {
      CHECK_EQ(s->trace[2].rule, FOL_INF_REFLEX);
      CHECK_EQ(s->trace[2].parent_a, 1u);
      CHECK_EQ(s->clauses[2]->n_lits, 2u);
      CHECK(teq(s->clauses[2]->lits[1].atom, pred2(P_R, x, pred2(15u, b, a))));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-inner-rewriting-resolvent");
  {
    // Resolve a != b | Q(c) and ~Q(c) | P(a). Only the resolvent
    // contains both the pivot and a site. Its replacement keeps the
    // union of assumptions and is the source of any eager split.
    for (u8 eager = 0u; eager < 2u; eager++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_discount(s, 1u);
      cnf_set_retain_dead(s);
      cnf_set_vavatar(s, NULL);
      cnf_set_avatar(s, 0u);
      cnf_set_vq(s, eager ? 2u : 0u);
      s->gs_on = 0u;
      s->irw = 1u;
      Term a = k(L_a), b = k(L_b), qc = pred1(P_Q, k(L_c));
      Term ab = pred2(0u, a, b), pa = pred1(P_P, a), pb = pred1(P_P, b);
      FolClause *l = ar_clause(2u, (Term[]){ab, qc}, (u8[]){1, 0});
      FolClause *r = ar_clause(2u, (Term[]){qc, pa}, (u8[]){1, 0});
      cnf_set_input_age(s, 6u);
      CHECK_EQ(cnf_add_clause(s, l), 0);
      cnf_set_input_age(s, 3u);
      CHECK_EQ(cnf_add_clause_goal(s, r, 1u), 1);
      cnf_set_input_age(s, 0u);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, !eager);
      u32 guards[2];
      for (u32 j = 0u; j < 2u; j++) {
        guards[j] = cnf_guard_alloc(s, 1u);
        s->cassume[j] = cnf_aset_intern(s, &guards[j], 1u);
      }
      u32 both = cnf_aset_intern(s, guards, 2u);
      cnf_consider(s, fol_resolve(l, 1u, r, 0u), FOL_INF_RESOLVE, 0u, 1u);
      CHECK_EQ(s->status, ATP_RUNNING);
      CHECK_EQ(s->n, eager ? 6u : 4u);
      if (s->n >= 4u) {
        CHECK_EQ(s->trace[2].rule, FOL_INF_RESOLVE);
        CHECK_EQ(s->trace[2].parent_a, 0u);
        CHECK_EQ(s->trace[2].parent_b, 1u);
        CHECK_EQ(s->trace[3].rule, FOL_INF_IRW);
        CHECK_EQ(s->trace[3].parent_a, 2u);
        CHECK_EQ(s->trace[3].parent_b, FOL_NO_PARENT);
        CHECK(s->clauses[2] == NULL && s->clauses[3] != NULL);
        CHECK_EQ(s->cpicked[3], eager);
        for (u32 j = 2u; j <= 3u; j++) {
          const FolClause *cl = cnf_clause_at(s, j);
          CHECK(cl != NULL && cl->n_lits == 2u);
          if (cl != NULL && cl->n_lits == 2u) {
            CHECK(cl->lits[0].sign && teq(cl->lits[0].atom, ab));
            CHECK(!cl->lits[1].sign && teq(cl->lits[1].atom, j == 2u ? pa : pb));
          }
          CHECK_EQ(s->cage[j], 7u);
          CHECK_EQ(s->cgoal[j], 1u);
          CHECK_EQ(s->cassume[j], both);
        }
      }
      CHECK_EQ(s->n_split, eager);
      if (eager && s->n_split == 1u && s->n == 6u) {
        CHECK_EQ(s->split_orig[0], 3u);
        CHECK_EQ(s->split_neg[0], both);
        for (u32 j = 4u; j <= 5u; j++) {
          CHECK_EQ(s->trace[j].rule, FOL_INF_SPLIT);
          CHECK_EQ(s->trace[j].parent_a, 3u);
          CHECK_EQ(s->cage[j], 7u);
          CHECK_EQ(s->cgoal[j], 1u);
          CHECK(s->cguard[j] != 0u);
          CHECK_EQ(s->clauses[j]->n_lits, 1u);
          CHECK(teq(s->clauses[j]->lits[0].atom, j == 4u ? ab : pb));
        }
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-inner-rewriting-guard-source");
  {
    // The active component f(X) != X | P(f(X)) has a rewrite site,
    // but its guard names the original clause.
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, NULL);
    cnf_set_sac(s, 0u);
    s->irw = 0u;
    Term x = v(0u), fx = pred1(L_f, x);
    Term atoms[] = {pred2(0u, fx, x), pred1(P_P, fx), pred1(P_Q, k(L_a))};
    CHECK_EQ(cnf_add_clause(s, ar_clause(3u, atoms, (u8[]){1, 0, 0})), 0);
    CHECK_EQ(s->n, 3u);
    if (s->n == 3u) {
      s->irw = 1u;
      u32 id = 1u;
      const FolClause *source = s->clauses[id];
      CHECK(s->cguard[id] && cnf_is_active(s, id) && !(s->cindexed[id] & 2u));
      u8 taut = 0u;
      FolClause *d = cnf_irw_once(s, source, &taut);
      CHECK(d != NULL && !taut);
      fol_clause_free(d);
      CHECK_EQ(cnf_irw_selected(s, &id), 0u);
      CHECK_EQ(id, 1u);
      CHECK_EQ(s->n, 3u);
      CHECK(s->clauses[1] == source && s->guard_comp[0] == 1u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-forward-subsumption-demodulation");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_vq(s, 1u);
    Term x = v(0u), y = v(1u), a = k(L_a), b = k(L_b), c = k(L_c);
    Term fx = pred1(L_f, x), fy = pred1(L_f, y), fa = pred1(L_f, a);
    Term px = pred1(P_P, x), pa = pred1(P_P, a), qa = pred1(P_Q, a);
    Term qfa = pred1(P_Q, fa), eq = pred2(0u, fx, x), to_b = pred2(0u, fx, b);
    Term small = pred2(0u, fa, c);
    // Each side is eq | ~condition. The target is ~matched | site [| extra].
    // Only the site may change. A zero result means no rewrite is allowed.
    const struct {
      Term rule, condition, matched, site, extra, result;
      u8 neg_rule, pos_match;
    } cases[] = {
      {eq, px, pa, qfa, 0, qa, 0u, 0u},
      {pred2(0u, x, fx), px, pa, qfa, 0, qa, 0u, 0u},
      {eq, px, px, pred1(P_Q, fx), 0, pred1(P_Q, x), 0u, 0u},
      {eq, px, pa, pred2(P_R, fa, fa), qfa, pred2(P_R, a, a), 0u, 0u},
      // The condition determines a variable absent from the rewrite pattern.
      {pred2(0u, fx, y), pred2(P_R, x, y), pred2(P_R, a, b), qfa, 0, pred1(P_Q, b), 0u, 0u},
      {eq, pred2(0u, x, c), pred2(0u, c, a), qfa, 0, qa, 0u, 0u},
      // a > b > c. The matched predicate cannot justify rewriting f(a) = c.
      {to_b, px, pa, pred2(0u, fa, a), 0, pred2(0u, b, a), 0u, 0u},
      {to_b, px, pa, small, 0, 0, 0u, 0u},
      {to_b, px, pa, small, qa, pred2(0u, b, c), 0u, 0u},
      {pred2(0u, b, c), px, pa, pred1(P_Q, c), 0, 0, 0u, 0u},
      // Matched atoms are never rewrite sites, even if they contain f(a).
      {eq, pred1(P_P, fx), pred1(P_P, fa), qa, 0, 0, 0u, 0u},
      {eq, px, pa, qfa, 0, 0, 1u, 0u},
      {eq, px, pa, qfa, 0, 0, 0u, 1u},
      {eq, px, pred1(P_P, b), qfa, 0, 0, 0u, 0u},
      // Target variables are rigid. An unbound RHS cannot borrow the target's Y.
      {eq, px, px, qfa, 0, 0, 0u, 0u},
      {pred2(0u, fx, y), px, pred1(P_P, y), pred1(P_Q, fy), 0, 0, 0u, 0u},
    };
    for (u32 i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
      FolLit left[] = {{cases[i].rule, cases[i].neg_rule}, {cases[i].condition, 1u}};
      FolLit right[] = {{cases[i].matched, !cases[i].pos_match}, {cases[i].site, 0u},
                        {cases[i].extra, 0u}};
      FolClause side = {left, 2u}, target = {right, cases[i].extra ? 3u : 2u};
      FolClause *out = cnf_fsd_rewrite(s, &target, &side);
      CHECK_EQ(out != NULL, cases[i].result != 0);
      CHECK(left[0].atom == cases[i].rule && left[1].atom == cases[i].condition);
      CHECK(right[0].atom == cases[i].matched && right[1].atom == cases[i].site);
      if (out != NULL) {
        CHECK(out != &target && out != &side);
        CHECK_EQ(out->n_lits, target.n_lits);
        if (out->n_lits == target.n_lits && cases[i].result != 0) {
          for (u32 j = 0u; j < target.n_lits; j++) {
            CHECK_EQ(out->lits[j].sign, right[j].sign);
            CHECK(teq(out->lits[j].atom, j == 1u ? cases[i].result : right[j].atom));
          }
        }
        fol_clause_free(out);
      }
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-forward-subsumption-demodulation-multiset");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_vq(s, 1u);
    Term x = v(0u), y = v(1u), a = k(L_a), b = k(L_b);
    FolLit left[] = {{pred1(P_P, x), 1u}, {pred1(P_P, y), 1u}, {pred2(0u, pred1(L_f, x), y), 0u}};
    FolLit right[] = {{pred1(P_P, a), 1u}, {pred1(P_P, b), 1u}, {pred1(P_Q, pred1(L_f, b)), 1u}};
    FolClause side = {left, 3u}, target = {right, 3u};
    // X=a, Y=b matches the conditions but cannot rewrite. Try X=b, Y=a.
    FolClause *out = cnf_fsd_rewrite(s, &target, &side);
    CHECK(out != NULL && out->n_lits == 3u && out->lits[2].sign == 1u &&
          teq(out->lits[2].atom, pred1(P_Q, a)));
    fol_clause_free(out);
    // The two conditions cannot consume the same occurrence of ~P(b).
    right[0].atom = pred2(P_R, a, b);
    out = cnf_fsd_rewrite(s, &target, &side);
    CHECK(out == NULL);
    fol_clause_free(out);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-global-subsumption-selected");
  {
    // P(X) | Q(X), ~P(X) | R(X) entail Q(X) | R(X). Only with
    // the same argument can we drop ~R(X) from Q(X) | ~R(X) | S(X).
    enum { GS_GROUND, GS_SHARED, GS_DISTINCT, GS_SUBSET, GS_OUTSIDE };
    const u32 P_S = 4u;
    for (u32 mode = GS_GROUND; mode <= GS_OUTSIDE; mode++) {
      CnfState *s = cnf_init(32);
      cnf_set_vq(s, 2u);
      cnf_set_discount(s, 1u);
      cnf_set_avatar(s, 0u);
      cnf_set_retain_dead(s);
      s->gs_on = 1u;
      Term x = (mode == GS_SHARED || mode == GS_DISTINCT) ? v(0u) : k(L_a);
      Term y = mode == GS_DISTINCT ? v(1u) : x;
      Term p = pred1(P_P, x), q = pred1(P_Q, x), r = pred1(P_R, x);
      Term t = pred1(P_S, y);
      CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){p, q}, (u8[]){0, 0})), 0);
      CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){p, r}, (u8[]){1, 0})), 1);
      FolClause *target = ar_clause(3u, (Term[]){q, pred1(P_R, y), t}, (u8[]){0, 1, 0});
      cnf_set_input_age(s, 7u);
      CHECK_EQ(cnf_add_clause_goal(s, target, 1u), 2);
      cnf_set_input_age(s, 0u);
      u32 asum = 0u;
      if (mode == GS_SUBSET || mode == GS_OUTSIDE) {
        // Both guards are true. Support under g0 can shorten the
        // target under {g0,g1}, but cannot shorten it under {g1}.
        cnf_set_avatar(s, 1u);
        u32 g[2];
        g[0] = cnf_guard_alloc(s, 1u);
        g[1] = cnf_guard_alloc(s, 1u);
        s->cassume[0] = cnf_aset_intern(s, g, 1u);
        asum = mode == GS_SUBSET ? cnf_aset_intern(s, g, 2u) : cnf_aset_intern(s, g + 1, 1u);
        s->cassume[2] = asum;
      }
      for (u32 i = 0u; i < 2u; i++) {
        u32 id = i;
        s->cpicked[id] = 1u;
        CHECK_EQ(cnf_gs_selected(s, &id), 0u);
        CHECK_EQ(id, i);
        CHECK_EQ(cnf_activate_clause(s, id), ATP_RUNNING);
      }
      u32 id = 2u;
      s->cpicked[id] = 1u;
      CHECK_EQ(cnf_gs_selected(s, &id), 0u);
      CHECK_EQ(s->status, ATP_RUNNING);
      if (mode == GS_DISTINCT || mode == GS_OUTSIDE) {
        CHECK_EQ(id, 2u);
        CHECK(s->clauses[2] == target && target->n_lits == 3u);
      } else {
        CHECK(id > 2u && id < s->n);
        if (id > 2u && id < s->n) {
          CHECK_EQ(s->trace[id].rule, FOL_INF_GS);
          CHECK_EQ(s->trace[id].parent_a, 2u);
          CHECK(cnf_clause_at(s, 2u) == target);
          CHECK_EQ(s->cage[id], 7u);
          CHECK_EQ(s->cgoal[id], 1u);
          CHECK_EQ(s->cassume[id], asum);
          const FolClause *out = s->clauses[id];
          CHECK(out != NULL && out->n_lits == 2u);
          if (out != NULL && out->n_lits == 2u) {
            CHECK_EQ(out->lits[0].sign | out->lits[1].sign, 0u);
            u32 qi = kbo_eq(out->lits[0].atom, q) ? 0u : 1u;
            CHECK(kbo_eq(out->lits[qi].atom, q));
            CHECK(kbo_eq(out->lits[1u - qi].atom, t));
          }
        }
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-global-subsumption-empty-refusal");
  {
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 0u);
    s->gs_on = 1u;
    Term atom = pred1(P_P, k(L_a));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &atom, (u8[]){0})), 0);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &atom, (u8[]){1})), 1);
    cnf_set_avatar(s, 1u);
    u32 g = cnf_guard_alloc(s, 1u);
    s->cassume[1] = cnf_aset_intern(s, &g, 1u);
    u32 id = 0u;
    CHECK_EQ(cnf_gs_selected(s, &id), 0u);
    id = 1u;
    CHECK_EQ(cnf_gs_selected(s, &id), 0u);
    CHECK_EQ(s->n, 2u);
    CHECK_EQ(s->n_refut, 0u);
    CHECK_EQ(s->status, ATP_RUNNING);
    s->cassume[1] = 0u;
    s->gs->nparents = CNF_GS_MAX_WORDS;
    CHECK_EQ(cnf_gs_selected(s, &id), 0u);
    CHECK_EQ(s->n, 2u);
    CHECK_EQ(s->status, ATP_RUNNING);
    s->gs->nparents = 0u;
    CHECK_EQ(cnf_gs_selected(s, &id), 1u);
    CHECK_EQ(s->status, ATP_PROVED);
    CHECK(cnf_gs_proof(s, 2u) != NULL);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-global-subsumption-truth-table");
  {
    // Vary the pivot and all target signs. The last target atom
    // either repeats the pivot or introduces a fourth atom.
    Term a[] = {pred1(P_P, k(L_a)), pred1(P_Q, k(L_a)), pred1(P_R, k(L_a)), pred1(4u, k(L_a))};
    for (u32 n = 3u; n <= 4u; n++) {
      u32 changed = 0u;
      for (u32 mask = 0u; mask < 16u; mask++) {
        CnfState *s = cnf_init(16);
        cnf_set_avatar(s, 0u);
        cnf_set_retain_dead(s);
        s->gs_on = 1u;
        u8 pivot = mask >> 3u;
        u8 signs[] = {mask & 1u, (mask >> 1u) & 1u, (mask >> 2u) & 1u};
        Term target[] = {a[1], a[2], a[n == 3u ? 0u : 3u]};
        CHECK_EQ(cnf_add_clause(s, ar_clause(2u, a, (u8[]){pivot, 0})), 0);
        CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){a[0], a[2]}, (u8[]){!pivot, 0})), 1);
        CHECK_EQ(cnf_add_clause(s, ar_clause(3u, target, signs)), 2);
        u32 id = 0u;
        for (u32 i = 0u; i < 3u; i++) {
          id = i;
          CHECK_EQ(cnf_gs_selected(s, &id), 0u);
          if (i < 2u) {
            CHECK_EQ(id, i);
          }
        }
        if (id != 2u) {
          changed++;
          CHECK_EQ(s->trace[id].rule, FOL_INF_GS);
          CHECK_EQ(s->trace[id].parent_a, 2u);
          const CnfGsRow *proof = cnf_gs_proof(s, id);
          CHECK(proof != NULL);
          u32 models = gs_models(cnf_clause_at(s, 2u), a, n);
          for (u32 j = 0u; proof != NULL && j < proof->nparents; j++) {
            u32 parent = proof->parents[j];
            CHECK(parent < 2u);
            if (parent < 2u) {
              models &= gs_models(cnf_clause_at(s, parent), a, n);
            }
          }
          CHECK(models != 0u);
          CHECK_EQ(models & ~gs_models(cnf_clause_at(s, id), a, n), 0u);
        }
        // A zero visit budget interrupts the first propagation. Then
        // retry the full target, followed by an empty probe.
        CHECK(s->gs != NULL && s->gs->rows[2].n == 3u);
        if (s->gs != NULL && s->gs->rows[2].n == 3u) {
          for (u32 i = 0u; i < 3u; i++) {
            CnfGsCore core = {0};
            u8 keep[] = {i < 2u, i < 2u, i < 2u};
            s->gs->visits = i == 0u ? 0u : CNF_GS_VISITS;
            CHECK_EQ(cnf_gs_probe(s, 2u, keep, &core), i == 1u);
            CHECK_EQ(s->gs->used, 0u);
            for (u32 j = 0u; j < s->gs->nvars; j++) {
              CHECK_EQ(s->gs->atoms[j].value | s->gs->atoms[j].needed, 0u);
            }
          }
        }
        cnf_free(s);
      }
      CHECK(changed > 0u && changed < 16u);
    }
  }

  TEST_BEGIN("fol/sat-forward-subsumption-demodulation-guards");
  {
    for (u8 indexed = 0u; indexed <= 1u; indexed++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_avatar(s, 0u);
      cnf_set_vq(s, 2u);
      cnf_set_sup(s, 1u);
      cnf_set_retain_dead(s);
      if (!indexed) {
        cnf_idx_disable(s);
      }
      s->fsd = 1u;
      Term x = v(0u), a = k(L_a);
      FolClause *side = ar_clause(2u, (Term[]){pred1(P_P, x), pred2(0u, pred1(L_f, x), x)},
                                  (u8[]){0u, 0u});
      FolClause *target = ar_clause(2u, (Term[]){pred1(P_P, a), pred1(P_Q, pred1(L_f, a))},
                                    (u8[]){0u, 0u});
      CHECK_EQ(cnf_add_clause(s, side), 0);
      cnf_set_input_age(s, 7u);
      CHECK_EQ(cnf_add_clause(s, target), 1);
      s->cpicked[0] = 1u;
      CHECK_EQ(cnf_activate_clause(s, 0u), ATP_RUNNING);
      cnf_set_avatar(s, 1u);
      u32 g = cnf_guard_alloc(s, 1u);
      u32 asum = cnf_aset_intern(s, &g, 1u);
      s->cassume[0] = asum;
      u32 id = 1u;
      s->cpicked[id] = 1u;
      CHECK_EQ(cnf_forward_subresolve(s, &id), 0u);
      CHECK_EQ(id, 1u);
      s->cassume[1] = asum;
      cnf_model_adopt(s, (signed char[]){0});
      CHECK_EQ(cnf_forward_subresolve(s, &id), 0u);
      CHECK_EQ(id, 1u);
      cnf_model_adopt(s, (signed char[]){1});
      CHECK_EQ(cnf_forward_subresolve(s, &id), 0u);
      CHECK_EQ(id, 2u);
      CHECK_EQ(s->trace[id].rule, FOL_INF_FSD);
      CHECK_EQ(s->trace[id].parent_a, 0u);
      CHECK_EQ(s->trace[id].parent_b, 1u);
      CHECK_EQ(s->cage[id], 7u);
      CHECK_EQ(s->cassume[id], asum);
      CHECK(s->clauses[1] == NULL && cnf_clause_at(s, 1u) == target);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-backward-subsumption-demodulation-guards");
  {
    for (u8 indexed = 0u; indexed <= 1u; indexed++) {
      for (u8 mode = 0u; mode < 3u; mode++) {
        // Otter can simplify either passive or active targets. Discount
        // requires a picked, activated target, including after a model flip.
        u8 discount = mode == 2u;
        CnfState *s = cnf_init(16);
        cnf_set_kbo(s, &skbo);
        cnf_set_avatar(s, 0u);
        cnf_set_vq(s, 2u);
        cnf_set_sup(s, 1u);
        cnf_set_discount(s, discount);
        cnf_set_retain_dead(s);
        if (!indexed) {
          cnf_idx_disable(s);
        }
        Term x = v(0u), a = k(L_a);
        FolClause *target = ar_clause(2u, (Term[]){pred1(P_P, a), pred1(P_Q, pred1(L_f, a))},
                                      (u8[]){0u, 0u});
        FolClause *side = ar_clause(2u, (Term[]){pred2(0u, pred1(L_f, x), x), pred1(P_P, x)},
                                    (u8[]){0u, 0u});
        cnf_set_input_age(s, 7u);
        CHECK_EQ(cnf_add_clause_goal(s, target, 1u), 0);
        cnf_set_input_age(s, 2u);
        CHECK_EQ(cnf_add_clause(s, side), 1);
        s->cpicked[1] = discount;
        s->bsd = 1u;
        cnf_idx_sub_insert(s, 0u);
        // Membership in the simplification index alone is insufficient.
        s->cpicked[0] = 1u;
        cnf_backward_subdemod(s, 1u);
        CHECK_EQ(s->n, 2u);
        if (mode != 0u) {
          CHECK_EQ(cnf_activate_clause(s, 0u), ATP_RUNNING);
        }
        if (discount) {
          s->cpicked[0] = 0u;
          cnf_backward_subdemod(s, 1u);
          CHECK_EQ(s->n, 2u);
        }
        s->cpicked[0] = mode != 0u;
        cnf_set_avatar(s, 1u);
        u32 g = cnf_guard_alloc(s, 1u);
        u32 asum = cnf_aset_intern(s, &g, 1u);
        s->cassume[1] = asum;
        cnf_backward_subdemod(s, 1u);
        CHECK_EQ(s->n, 2u);
        CHECK_EQ(s->n_parked, 0u);
        s->cassume[0] = asum;
        cnf_model_adopt(s, (signed char[]){0});
        cnf_backward_subdemod(s, 1u);
        CHECK_EQ(s->n, 2u);
        cnf_model_adopt(s, (signed char[]){1});
        s->cguard[0] = g + 1u;
        cnf_backward_subdemod(s, 1u);
        CHECK_EQ(s->n, 2u);
        s->cguard[0] = 0u;
        for (u32 id = 0u; id < 2u; id++) {
          s->cstale[id] = 1u;
          cnf_backward_subdemod(s, 1u);
          CHECK_EQ(s->n, 2u);
          s->cstale[id] = 0u;
        }
        CHECK(s->clauses[0] == target && s->clauses[1] == side);
        cnf_backward_subdemod(s, 1u);
        CHECK_EQ(s->status, ATP_RUNNING);
        CHECK_EQ(s->n, 3u);
        CHECK(s->clauses[0] == NULL && cnf_clause_at(s, 0u) == target);
        CHECK(s->clauses[1] == side);
        CHECK_EQ(s->cret_by[0], 1u);
        CHECK_EQ(s->cret_by[1], 2u);
        if (s->n == 3u) {
          CHECK_EQ(s->trace[2].rule, FOL_INF_FSD);
          CHECK_EQ(s->trace[2].parent_a, 1u);
          CHECK_EQ(s->trace[2].parent_b, 0u);
          CHECK_EQ(s->cage[2], 7u);
          CHECK_EQ(s->cgoal[2], 1u);
          CHECK_EQ(s->cassume[2], asum);
          CHECK(!s->cpicked[2] && !(s->cindexed[2] & 2u));
          FolClause *d = s->clauses[2];
          CHECK(d != NULL && d->n_lits == 2u && teq(d->lits[0].atom, pred1(P_P, a)) &&
                teq(d->lits[1].atom, pred1(P_Q, a)));
        }
        cnf_free(s);
      }
    }
  }

  TEST_BEGIN("fol/sat-backward-subsumption-demodulation-snapshot");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_avatar(s, 0u);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 0u);
    s->bsd = 1u;
    Term x = v(0u), a = k(L_a), fa = pred1(L_f, a);
    Term tail = k(L_b);
    // Eight entries fill the P bucket. Every replacement grows the
    // same bucket and still contains a redex for the next sweep.
    for (u32 i = 0u; i < 7u; i++) {
      FolClause *c = ar_clause(2u, (Term[]){pred1(P_P, a), pred2(P_R, pred1(L_f, fa), tail)},
                               (u8[]){0u, 0u});
      CHECK_EQ(cnf_add_clause(s, c), (i32)i);
      tail = pred1(L_f, tail);
    }
    FolClause *side = ar_clause(2u, (Term[]){pred1(P_P, x), pred2(0u, pred1(L_f, x), x)},
                                (u8[]){0u, 0u});
    CHECK_EQ(cnf_add_clause(s, side), 7);
    cnf_backward_subdemod(s, 7u);
    CHECK_EQ(s->n, 15u);
    for (u32 i = 0u; i < 7u; i++) {
      u32 id = s->cret_by[2u * i + 1u];
      CHECK(s->clauses[i] == NULL && s->cret_by[2u * i] == 7u);
      CHECK(id >= 8u && id < s->n && s->trace[id].parent_b == i &&
            s->clauses[id] != NULL && s->clauses[id]->n_lits == 2u &&
            teq(term_ctr_at(s->clauses[id]->lits[1].atom, 0u), fa));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-retire-on-tighten");
  {
    for (u8 eager = 0u; eager <= 1u; eager++) {
      CnfState *s = cnf_init(16);
      cnf_set_avatar(s, 0u);
      cnf_set_retain_dead(s);
      cnf_set_lrs(s, 1u);
      s->lrs_retroactive = eager;
      Term nested = pred1(L_f, pred1(L_f, k(L_a)));
      FolClause *light = ar_clause(1u, (Term[]){pred1(P_P, k(L_a))}, (u8[]){0u});
      FolClause *heavy = ar_clause(1u, (Term[]){pred1(P_P, nested)}, (u8[]){0u});
      FolClause *goal = ar_clause(1u, (Term[]){pred1(P_Q, nested)}, (u8[]){0u});
      i32 light_id = cnf_add_clause(s, light);
      i32 heavy_id = cnf_add_clause(s, heavy);
      i32 goal_id = cnf_add_clause(s, goal);
      CHECK(light_id >= 0 && heavy_id >= 0 && goal_id >= 0);
      if (light_id < 0 || heavy_id < 0 || goal_id < 0) {
        cnf_free(s);
        continue;
      }
      s->cgoal[goal_id] = 1u;
      cnf_lrs_tick(s, 1u);
      CHECK_EQ(s->lrs_wcap, s->cweight[light_id]);
      CHECK(s->clauses[light_id] == light);
      CHECK(s->clauses[goal_id] == goal);
      CHECK((s->clauses[heavy_id] == NULL) == eager);
      CHECK(cnf_clause_at(s, (u32)heavy_id) == heavy);
      CHECK_EQ(s->lrs_dropped, eager);
      CHECK_EQ(s->lrs_retroactive_dropped, eager);
      cnf_lrs_tick(s, 1u);
      CHECK_EQ(s->lrs_dropped, eager);
      cnf_lrs_tick(s, ~0u);
      CHECK_EQ(s->lrs_wcap, ~0u);
      CHECK_EQ(cnf_run(s), eager ? ATP_ABORTED : ATP_QUEUE_EMPTY);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-lrs-joint-pick-coverage");
  {
    static const u32 ages[]       = {0u, 1u, 2u, 3u, 4u, 5u, 2u, 3u};
    static const u32 priorities[] = {1u, 9u, 8u, 2u, 3u, 10u, 11u, 3u};
    static const struct {
      u32 age_ratio, weight_ratio;
      i32 balance;
      u32 picks[3];
      u32 age_cap, age_weight_cap;
      u8 rejected;
      u8 eager;
    } cases[] = {
      {1u, 1u,  0, {0u, 1u, 3u}, 2u, 8u, (1u << 5) | (1u << 6), 0u},
      {1u, 2u, -1, {0u, 3u, 7u}, 1u, 9u, (1u << 2) | (1u << 5) | (1u << 6), 0u},
      {2u, 1u,  0, {0u, 3u, 1u}, 2u, 8u, (1u << 5) | (1u << 6), 0u},
      {1u, 1u,  0, {0u, 1u, 3u}, 2u, 8u, (1u << 5) | (1u << 6), 1u},
    };
    for (u32 j = 0u; j < sizeof cases / sizeof cases[0]; j++) {
      CnfState *s = cnf_init(16);
      cnf_set_avatar(s, 0u);
      cnf_set_retain_dead(s);
      cnf_set_lrs(s, 1u);
      cnf_set_vq(s, 2u);
      cnf_set_awr(s, cases[j].age_ratio, cases[j].weight_ratio);
      s->vq_balance = cases[j].balance;
      s->lrs_joint = 1u;
      s->lrs_retroactive = cases[j].eager;
      for (u32 i = 0u; i < 8u; i++) {
        cnf_set_input_age(s, ages[i]);
        FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, k(L_a + i))}, (u8[]){0u});
        CHECK_EQ(cnf_add_clause(s, c), (i32)i);
        s->cpri[i] = priorities[i];
      }
      s->n_pheap = 0u;
      s->n_apq = 0u;
      for (u32 i = 0u; i < 8u; i++) {
        cnf_pq_push(s, i);
        cnf_apq_push(s, i);
      }
      u32 old_weight[8], old_age[8];
      memcpy(old_weight, s->pheap, sizeof old_weight);
      memcpy(old_age, s->apq, sizeof old_age);
      cnf_lrs_tick(s, 3u);
      CHECK_EQ(s->lrs_age_cap, cases[j].age_cap);
      CHECK_EQ(s->lrs_age_weight_cap, cases[j].age_weight_cap);
      CHECK_EQ(s->lrs_wcap, 3u);
      CHECK_EQ(s->vq_balance, cases[j].balance);
      CHECK_EQ(s->n_pheap, 8u);
      CHECK_EQ(s->n_apq, 8u);
      CHECK(memcmp(old_weight, s->pheap, sizeof old_weight) == 0);
      CHECK(memcmp(old_age, s->apq, sizeof old_age) == 0);
      CHECK_EQ(s->lrs_dropped, cases[j].eager ? 2u : 0u);
      for (u32 i = 0u; i < 3u; i++) {
        CHECK_EQ(cnf_pop_passive(s), cases[j].picks[i]);
      }
      for (u32 id = 0u; id < 8u; id++) {
        u8 rejected = (cases[j].rejected >> id) & 1u;
        if (cases[j].eager) {
          CHECK((s->clauses[id] == NULL) == rejected);
          CHECK(cnf_clause_at(s, id) != NULL);
        } else {
          CHECK_EQ(cnf_lrs_discard(s, id), rejected);
        }
      }
      CHECK_EQ(s->lrs_retroactive_dropped, cases[j].eager ? 2u : 0u);
      CHECK_EQ(s->lrs_dropped, j == 1u ? 3u : 2u);
      cnf_lrs_tick(s, ~0u);
      CHECK_EQ(s->lrs_wcap, ~0u);
      CHECK_EQ(cnf_run(s), ATP_ABORTED);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-lrs-weight-only-passive-retirement");
  {
    static const u32 labels[]     = {L_a, L_b, L_c};
    static const u32 priorities[] = {1u, 3u, 2u};
    for (u8 eager = 0u; eager <= 1u; eager++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_select(s, CNF_SELECT_NONE);
      cnf_set_avatar(s, 1u);
      cnf_set_retain_dead(s);
      cnf_set_vq(s, 2u);
      cnf_set_awr(s, 1u, 1u);
      cnf_set_lrs(s, 1u);
      s->lrs_joint = 2u;
      s->lrs_weight_only = 1u;
      s->lrs_admission = 1u;
      s->lrs_retroactive = eager;
      for (u32 i = 0u; i < 3u; i++) {
        cnf_set_input_age(s, i);
        FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, k(labels[i]))}, (u8[]){0u});
        CHECK_EQ(cnf_add_clause(s, c), (i32)i);
        s->cpri[i] = priorities[i];
      }
      CHECK_EQ(s->n_guards, 0u);
      s->n_pheap = 0u;
      s->n_apq = 0u;
      for (u32 i = 0u; i < 3u; i++) {
        cnf_pq_push(s, i);
        cnf_apq_push(s, i);
      }
      u32 old_weight[3], old_age[3];
      memcpy(old_weight, s->pheap, sizeof old_weight);
      memcpy(old_age, s->apq, sizeof old_age);
      // The simulated picks are 0 by weight and 1 by age. Only the
      // weight iterator has a raw successor behind its next entry (2).
      cnf_lrs_tick(s, 2u);
      CHECK_EQ(s->lrs_age_cap, 0u);
      CHECK_EQ(s->lrs_age_weight_cap, 0u);
      CHECK_EQ(s->lrs_wcap, 2u);
      CHECK_EQ(s->vq_balance, 0);
      CHECK_EQ(s->n_pheap, 3u);
      CHECK_EQ(s->n_apq, 3u);
      CHECK(memcmp(old_weight, s->pheap, sizeof old_weight) == 0);
      CHECK(memcmp(old_age, s->apq, sizeof old_age) == 0);
      CHECK_EQ(s->lrs_dropped, eager);
      CHECK_EQ(s->lrs_retroactive_dropped, eager);
      CHECK((s->clauses[1] == NULL) == eager);
      CHECK(cnf_clause_at(s, 1u) != NULL);
      CHECK(s->clauses[2] != NULL && !s->cpicked[2]);

      // Drain under the live cap. Admission must never act at pop.
      CHECK_EQ(cnf_run(s), eager ? ATP_ABORTED : ATP_QUEUE_EMPTY);
      CHECK_EQ(s->n_active, 3u - eager);
      CHECK(s->n_active >= 2u && s->active[0] == 0u && s->active[1] == (eager ? 2u : 1u));
      CHECK(eager || (s->n_active == 3u && s->active[2] == 2u));
      CHECK_EQ(s->lrs_admission_dropped, 0u);
      CHECK_EQ(s->lrs_retroactive_dropped, eager);
      CHECK_EQ(s->lrs_dropped, eager);
      CHECK_EQ(cnf_saturation_complete(s), !eager);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-lrs-joint-coverage-guards");
  {
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 0u);
    cnf_set_lrs(s, 1u);
    cnf_set_vq(s, 2u);
    s->lrs_joint = 1u;
    static const u32 priorities[] = {1u, 3u, 2u};
    for (u32 i = 0u; i < 3u; i++) {
      cnf_set_input_age(s, i);
      FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, k(L_a + i))}, (u8[]){0u});
      CHECK_EQ(cnf_add_clause(s, c), (i32)i);
      s->cpri[i] = priorities[i];
    }
    s->n_pheap = 0u;
    s->n_apq = 0u;
    for (u32 i = 0u; i < 3u; i++) {
      cnf_pq_push(s, i);
      cnf_apq_push(s, i);
    }
    cnf_lrs_tick(s, 2u);
    CHECK_EQ(s->lrs_age_cap, ~0u);
    CHECK_EQ(s->lrs_wcap, 2u);
    CHECK_EQ(cnf_lrs_discard(s, 1u), 0u);

    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_age_cap, 1u);
    CHECK_EQ(s->lrs_wcap, 2u);
    s->slsq_cutoff = 1u;
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_age_cap, ~0u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    s->slsq_cutoff = 0u;
    cnf_set_avatar(s, 1u);
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    s->lrs_joint = 2u;
    s->lrs_weight_only = 1u;
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_age_cap, 0u);
    CHECK_EQ(s->lrs_age_weight_cap, 0u);
    CHECK_EQ(s->lrs_wcap, 2u);
    s->slsq_cutoff = 1u;
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_age_cap, ~0u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    s->slsq_cutoff = 0u;
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_wcap, 2u);
    CHECK_EQ(cnf_guard_alloc(s, 1u), 0u);
    CHECK_EQ(s->lrs_age_cap, ~0u);
    CHECK_EQ(s->lrs_age_weight_cap, ~0u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_age_cap, ~0u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    s->lrs_joint = 1u;
    s->lrs_weight_only = 0u;
    cnf_set_avatar(s, 0u);
    cnf_set_awr(s, 1u, 0u);
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    cnf_set_awr(s, 1u, 1u);
    s->n_apq--;
    cnf_lrs_tick(s, 1u);
    CHECK_EQ(s->lrs_wcap, ~0u);
    CHECK_EQ(s->lrs_dropped, 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-order-incremental");
  {
    // The heaps' orders kept across limit updates, as clauses join and
    // leave the passive set, set the limits that orders sorted afresh set:
    // on kept orders the update walks without counting the live clauses.
    CnfState *s = cnf_init(64);
    cnf_set_avatar(s, 0u);
    cnf_set_lrs(s, 1u);
    cnf_set_vq(s, 2u);
    cnf_set_awr(s, 1u, 2u);
    s->lrs_joint = 1u;
    for (u32 i = 0u; i < 24u; i++) {
      cnf_set_input_age(s, (5u * i) % 7u);
      FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, k(60u + i))}, (u8[]){0u});
      CHECK_EQ(cnf_add_clause(s, c), (i32)i);
      s->cpri[i] = (7u * i + 3u) % 11u;
    }
    s->n_pheap = 0u;
    s->n_apq = 0u;
    for (u32 i = 0u; i < 12u; i++) {
      cnf_pq_push(s, i);
      cnf_apq_push(s, i);
    }
    cnf_lrs_tick(s, 4u);
    CHECK(s->lrs_order[0].valid && s->lrs_order[1].valid);
    for (u32 round = 0u; round < 3u; round++) {
      for (u32 i = 12u + 4u * round; i < 16u + 4u * round; i++) {
        cnf_pq_push(s, i);
        cnf_apq_push(s, i);
      }
      s->cpicked[cnf_pq_pop(s)] = 1u;
      s->cpicked[cnf_apq_pop(s)] = 1u;
      s->cstale[3u + 4u * round] = 1u;
      cnf_lrs_tick(s, 5u);
      CHECK(s->lrs_order[0].valid && s->lrs_order[1].valid);
      CHECK(s->lrs_orders_agree);
      u32 age = s->lrs_age_cap, age_weight = s->lrs_age_weight_cap, weight = s->lrs_wcap;
      CHECK(weight != ~0u && age != ~0u);
      s->lrs_order[0].valid = 0u;
      s->lrs_order[1].valid = 0u;
      cnf_lrs_tick(s, 5u);
      CHECK_EQ(s->lrs_age_cap, age);
      CHECK_EQ(s->lrs_age_weight_cap, age_weight);
      CHECK_EQ(s->lrs_wcap, weight);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-retired-queue-entries");
  {
    CnfState *s = cnf_init(16);
    cnf_set_retain_dead(s);
    cnf_set_avatar(s, 0u);
    cnf_set_vq(s, 2u);
    cnf_set_awr(s, 1u, 3u);
    cnf_set_lrs(s, 1u);
    s->lrs_joint = 2u;
    for (u32 i = 0u; i < 10u; i++) {
      cnf_set_input_age(s, i);
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, (Term[]){k(i + 10u)}, (u8[]){0u})), (i32)i);
    }
    cnf_pq_push(s, 2u);
    cnf_apq_push(s, 2u);
    (void)cnf_lrs_joint_limits(s, 2u);
    CHECK_EQ(cnf_pq_pop(s), 0u);
    CHECK_EQ(cnf_apq_pop(s), 0u);
    s->cpicked[0] = 1u;
    s->cstale[4] = 1u;
    s->cpicked[5] = 1u;
    cnf_retire(s, 2u);
    cnf_retire(s, 3u);
    cnf_lrs_retire_passive(s);
    CHECK_EQ(s->n_pheap, 10u);
    CHECK_EQ(s->n_apq, 10u);
    for (u32 q = 0u; q < 2u; q++) {
      CnfLrsOrder *o = &s->lrs_order[q];
      CHECK_EQ(o->n - o->head, 7u);
      CHECK_EQ(o->retired, 3u);
      CHECK(o->valid);
    }
    s->cstale[4] = 0u;
    s->cpicked[5] = 0u;
    cnf_set_input_age(s, 10u);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, (Term[]){k(30u)}, (u8[]){0u})), 10);
    CnfLrsLimits lim = cnf_lrs_joint_limits(s, 2u);
    CHECK_EQ(lim.picked, 2u);
    CHECK_EQ(lim.age, 5u);
    for (u32 q = 0u; q < 2u; q++) {
      CnfLrsOrder *o = &s->lrs_order[q];
      CHECK_EQ(o->n - o->head, 8u);
      for (u32 i = 0u; i < 11u; i++) {
        CHECK((q ? cnf_apq_pop(s) : cnf_pq_pop(s)) != ~0u);
        CHECK(o->valid);
      }
      CHECK_EQ(o->head, o->n);
      CHECK_EQ(o->retired, 0u);
    }
    CHECK(cnf_clause_at(s, 2u) != NULL && cnf_clause_at(s, 3u) != NULL);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-joint-all-prefixes");
  {
    // Directly choose the best live clause in each order. Compare every
    // horizon, including the last unseen head with no raw successor.
    CnfState *s = cnf_init(32);
    cnf_set_avatar(s, 0u);
    cnf_set_lrs(s, 1u);
    cnf_set_vq(s, 2u);
    s->lrs_joint = 2u;
    for (u32 i = 0u; i < 13u; i++) {
      cnf_set_input_age(s, (i * 3u) % 5u);
      FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, k(60u + i))}, (u8[]){0u});
      CHECK_EQ(cnf_add_clause(s, c), (i32)i);
      s->cpri[i] = (7u * i + 2u) % 9u;
    }
    s->n_pheap = s->n_apq = 0u;
    for (u32 i = 0u; i < 13u; i++) {
      cnf_pq_push(s, i);
      cnf_apq_push(s, i);
      if (i % 3u == 0u) {
        cnf_pq_push(s, i);
      } else {
        cnf_apq_push(s, i);
      }
    }
    s->cpicked[4] = 1u;
    s->cstale[10] = 1u;
    cnf_set_awr(s, 1u, 3u);
    CnfLrsLimits first = cnf_lrs_joint_limits(s, 7u);
    u32 mismatch = 0u;
    for (u32 i = 0u; i < 8200u; i++) {
      CnfLrsLimits next = cnf_lrs_joint_limits(s, 7u);
      mismatch += first.picked != next.picked || first.age != next.age ||
                  first.age_weight != next.age_weight || first.weight != next.weight;
    }
    CHECK_EQ(mismatch, 0u);
    for (u32 r = 1u; r <= 5u; r++) {
      cnf_set_awr(s, r, 6u - r);
      for (i32 start = -2; start <= 2; start++) {
        s->vq_balance = start;
        i32 balance = start;
        u8 taken[13] = {0};
        for (u32 n = 0u; n <= 11u; n++) {
          u32 a = ~0u, w = ~0u;
          for (u32 i = 0u; i < 13u; i++) {
            if (taken[i] || s->cpicked[i] || s->cstale[i]) {
              continue;
            }
            if (a == ~0u || cnf_apq_less(s, i, a)) {
              a = i;
            }
            if (w == ~0u || cnf_pq_less(s, i, w)) {
              w = i;
            }
          }
          u8 more_a = 0u, more_w = 0u;
          for (u32 i = 0u; i < 13u && a != ~0u; i++) {
            if (!s->cpicked[i] && !s->cstale[i]) {
              more_a |= cnf_apq_less(s, a, i);
              more_w |= cnf_pq_less(s, w, i);
            }
          }
          for (u32 fresh = 0u; fresh < 2u; fresh++) {
            if (fresh) {
              s->lrs_order[0].valid = 0u;
            }
            CnfLrsLimits lim = cnf_lrs_joint_limits(s, n);
            CHECK_EQ(lim.picked, a == ~0u ? 0u : n);
            CHECK_EQ(lim.age, more_a ? s->cage[a] : ~0u);
            CHECK_EQ(lim.age_weight, more_a ? s->cpri[a] : ~0u);
            CHECK_EQ(lim.weight, more_w ? s->cpri[w] : ~0u);
          }
          if (a != ~0u) {
            taken[cnf_vq_age_turn(s, &balance) ? a : w] = 1u;
          }
        }
      }
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-split-coverage");
  for (u8 layered = 0u; layered < 2u; layered++) {
    for (u8 nested = 0u; nested < 2u; nested++) {
      CnfState *s = lrs_split_state(layered, nested);
      CnfState *r = lrs_split_state(layered, nested);
      CHECK_EQ(cnf_pop_passive(s), cnf_pop_passive(r));
      cnf_lrs_tick(s, 3u);
      CHECK(cnf_lrs_limited(s));
      CHECK_EQ(s->lrs_dropped, 0u);
      // Compare every forecast with real picks in r. A picked clause
      // still counts as a raw iterator successor in Vampire's simulation.
      for (u32 n = 0u; n <= 16u; n++) {
        cnf_lrs_tick(s, n);
        for (u32 j = 0u; j < s->sq->span[0]; j++) {
          const CnfSqLeaf *f = &s->sq->leaf[j];
          const CnfSqLeaf *g = &r->sq->leaf[j];
          for (u8 age = 0u; age < 2u; age++) {
            CnfSqLess less = age ? cnf_sq_age_less : cnf_sq_weight_less;
            const CnfSqHeap *heap = age ? &g->a : &g->w;
            u32 best = ~0u;
            for (u32 i = 0; i < heap->n; i++) {
              u32 id = heap->h[i];
              if (cnf_lrs_live(r, id) && (best == ~0u || less(r, id, best))) {
                best = id;
              }
            }
            u8 more = 0u;
            heap = age ? &f->a : &f->w;
            for (u32 i = 0; best != ~0u && i < heap->n; i++) {
              u32 id = heap->h[i];
              if (cnf_lrs_live(s, id) && less(s, best, id)) {
                more = 1u;
              }
            }
            if (age) {
              CHECK_EQ(f->limits.age, more ? s->cage[best] : ~0u);
              CHECK_EQ(f->limits.age_weight, more ? s->cpri[best] : ~0u);
            } else {
              CHECK_EQ(f->limits.weight, more ? s->cpri[best] : ~0u);
            }
          }
        }
        if (n < 16u) {
          CHECK(cnf_pop_passive(r) != ~0u);
        }
      }
      cnf_free(r);
      r = lrs_split_state(layered, nested);
      CHECK(cnf_pop_passive(r) != ~0u);
      s->lrs_weight_only = 1u;
      cnf_lrs_tick(s, 0u);
      CHECK(cnf_lrs_limited(s));
      for (u32 j = 0u; j < s->sq->span[0]; j++) {
        const CnfSqLeaf *f = &s->sq->leaf[j];
        if (f->limits.weight != ~0u) {
          CHECK_EQ(f->limits.age, 0u);
          CHECK_EQ(f->limits.age_weight, 0u);
        }
      }
      cnf_lrs_tick(s, ~0u);
      CHECK(!cnf_lrs_limited(s));
      // Compare incremental updates with a fresh forecast after real
      // picks, lazy removals and new entries in both orders.
      s->lrs_weight_only = 0u;
      for (u32 j = 0u; j < 4u; j++) {
        CHECK_EQ(cnf_pop_passive(s), cnf_pop_passive(r));
        for (u32 side = 0u; side < 2u; side++) {
          CnfState *t = side ? r : s;
          cnf_set_queue_sine(t, (u8)(2u * j));
          cnf_set_input_age(t, 3u - j);
          FolClause *c = fol_clause_new(1u);
          c->lits[0] = (FolLit){.atom = pred1(P_Q, k(130u + j)), .sign = j & 1u};
          CHECK_EQ(cnf_add_clause(t, c), 19u + j);
        }
        cnf_lrs_tick(s, j + 1u);
      }
      cnf_lrs_tick(r, 4u);
      for (u32 j = 0u; j < s->sq->span[0]; j++) {
        CnfLrsLimits a = s->sq->leaf[j].limits;
        CnfLrsLimits b = r->sq->leaf[j].limits;
        CHECK_EQ(a.age, b.age);
        CHECK_EQ(a.age_weight, b.age_weight);
        CHECK_EQ(a.weight, b.weight);
      }
      // Forecasting must preserve all balances and both real heaps.
      for (u32 i = 0u; i < 16u; i++) {
        CHECK_EQ(cnf_pop_passive(s), cnf_pop_passive(r));
      }
      cnf_free(r);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-lrs-split-admission");
  {
    // The ground resolvent P(f(a)) has age 6 and selection weight 30.
    // A layered queue accepts a clause when any eligible leaf accepts it.
    static const struct {
      u8 layered, left, right, drop;
      u32 near_cap, far_cap;
    } cases[] = {
      {1u, 0u, 5u, 0u, 29u, 30u},
      {1u, 5u, 0u, 0u, 30u, 29u},
      {1u, 0u, 5u, 1u, 29u, 29u},
      {1u, 5u, 5u, 1u, 30u, 29u},
      {0u, 0u, 5u, 1u, 29u, 30u},
      {0u, 5u, 5u, 0u, 29u, 30u},
    };
    for (u32 j = 0u; j < sizeof cases / sizeof cases[0]; j++) {
      CnfState *s = cnf_init(64);
      cnf_set_vq(s, 2u);
      cnf_set_nwc10(s, 10u);
      cnf_set_lrs(s, 1u);
      s->lrs_joint = 2u;
      s->lrs_admission = 1u;
      CnfSqCfg sl = {.on = 1u, .layered = cases[j].layered ? 1u : 2u};
      CHECK(cnf_set_split_queues(s, NULL, &sl, NULL));
      cnf_set_queue_sine(s, cases[j].left);
      cnf_set_input_age(s, 5u);
      FolClause *a = ar_clause(2u, (Term[]){pred1(P_Q, v(0)), pred1(P_P, pred1(L_f, v(0)))},
                               (u8[]){1u, 0u});
      CHECK_EQ(cnf_add_clause(s, a), 0u);
      cnf_set_queue_sine(s, cases[j].right);
      cnf_set_input_age(s, 0u);
      FolClause *b = ar_clause(1u, (Term[]){pred1(P_Q, k(L_a))}, (u8[]){0u});
      CHECK_EQ(cnf_add_clause(s, b), 1u);
      s->sq->leaf[0].limits = (CnfLrsLimits){5u, 100u, cases[j].near_cap, 0u};
      s->sq->leaf[1].limits = (CnfLrsLimits){5u, 100u, cases[j].far_cap, 0u};
      s->sq->lrs_active = 1u;
      cnf_consider(s, fol_resolve(a, 0u, b, 0u), FOL_INF_RESOLVE, 0u, 1u);
      CHECK_EQ(s->lrs_admission_dropped, cases[j].drop);
      CHECK_EQ(s->lrs_dropped, cases[j].drop);
      CHECK_EQ(s->n, 3u - cases[j].drop);
      if (s->n == 3u) {
        CHECK_EQ(s->cpri[2], 30u);
        CHECK_EQ(s->cage[2], 6u);
        CHECK_EQ(s->sq->sine[2], cases[j].left < cases[j].right ? cases[j].left : cases[j].right);
      }
      cnf_set_avatar(s, 1u);
      CHECK_EQ(cnf_guard_alloc(s, 1u), 0u);
      CHECK(!cnf_lrs_limited(s));
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-lrs-split-superposition");
  for (u8 far = 0u; far < 2u; far++) {
    CnfState *s = lma_state(0u);
    cnf_set_lrs(s, 1u);
    s->lrs_joint = 2u;
    s->lrs_admission = 1u;
    CnfSqCfg sl = {.on = 1u, .layered = 1u};
    CHECK(cnf_set_split_queues(s, NULL, &sl, NULL));
    Term a = k(L_a), fx = pred1(L_f, v(0u)), fa = pred1(L_f, a);
    cnf_set_queue_sine(s, far ? 5u : 0u);
    lma_add(s, (FolLit[]){{pred1(P_P, fx), 0u}}, 1u);
    cnf_set_queue_sine(s, 5u);
    lma_add(s, (FolLit[]){{pred2(FOL_LAB_EQ, fa, a), 0u}}, 1u);
    s->sq->leaf[0].limits = (CnfLrsLimits){~0u, ~0u, ~0u, 0u};
    s->sq->leaf[1].limits = (CnfLrsLimits){0u, 0u, 0u, 0u};
    s->sq->lrs_active = 1u;
    Term eq = s->clauses[1]->lits[0].atom;
    u32 es = kbo_eq(term_ctr_at(eq, 0u), fa) ? 0u : 1u;
    cnf_vg_perform(s, s->vgen, 0u, s->clauses[0], 0u, fx, 1u, s->clauses[1], 0u, es, 1u);
    CHECK_EQ(s->lrs_dropped, far);
    CHECK_EQ(s->lrs_admission_dropped, 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-last-superposition-weight");
  for (u32 limit = 6u; limit <= 7u; limit++) {
    // Matching f(X) to f(a) also turns the other argument into a
    // redex. The lower bound is six symbols, but the result has seven.
    CnfState *s = lma_state(0u);
    KboConfig order = *s->cnf_kbo;
    u32 weights[16];
    memcpy(weights, order.weights, sizeof weights);
    weights[L_f] = 4u;
    order.weights = weights;
    cnf_set_kbo(s, &order);
    cnf_set_lrs(s, 1u);
    s->lrs_joint = 2u;
    s->lrs_admission = 1u;
    Term a = k(L_a), fx = pred1(L_f, v(0u)), fa = pred1(L_f, a);
    Term gaa = pred2(L_d, a, a);
    lma_add(s, (FolLit[]){{pred2(P_R, fx, fa), 0u}}, 1u);
    lma_add(s, (FolLit[]){{pred2(FOL_LAB_EQ, fa, gaa), 0u}}, 1u);
    s->lrs_age_cap = s->lrs_age_weight_cap = 0u;
    s->lrs_wcap = cnf_vq_wcs(s, limit, 0u);
    Term eq = s->clauses[1]->lits[0].atom;
    u32 es = kbo_eq(term_ctr_at(eq, 0u), fa) ? 0u : 1u;
    cnf_vg_perform(s, s->vgen, 0u, s->clauses[0], 0u, fx, 1u, s->clauses[1], 0u, es, 1u);
    CHECK_EQ(s->lrs_dropped, limit == 6u);
    CHECK_EQ(s->lrs_admission_dropped, 0u);
    CHECK_EQ(s->vgen->n_pend, limit == 7u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-lrs-normalized-child-admission");
  {
    static const struct {
      u8 admission;
      u32 weight_cap;
      u32 age_cap;
      u8 goal_parent;
      u8 rejected;
      u8 close_proof;
      u8 avatar_joint;
    } cases[] = {
      {0u, 29u, 5u, 0u, 0u, 0u},
      {1u, 30u, 5u, 0u, 0u, 0u},
      {1u, 29u, 5u, 0u, 1u, 0u},
      {1u, 29u, 5u, 1u, 0u, 0u},
      {1u, 29u, 6u, 0u, 0u, 0u},
      {1u, 29u, 5u, 0u, 1u, 1u},
      {1u, 29u, 5u, 0u, 1u, 0u, 1u},
      {1u, 30u, 5u, 0u, 0u, 0u, 1u},
    };
    for (u32 j = 0u; j < sizeof cases / sizeof cases[0]; j++) {
      CnfState *s = cnf_init(64);
      cnf_set_retain_dead(s);
      cnf_set_avatar(s, 0u);
      cnf_set_vq(s, 2u);
      cnf_set_nwc10(s, 10u);
      cnf_set_lrs(s, 1u);
      s->lrs_joint = cases[j].avatar_joint ? 2u : 1u;
      s->lrs_admission = cases[j].admission;
      s->lrs_age_cap = cases[j].age_cap;
      s->lrs_age_weight_cap = 100u;
      s->lrs_wcap = cases[j].weight_cap;
      cnf_set_input_age(s, 5u);
      FolClause *parent = ar_clause(3u, (Term[]){
        pred2(P_R, v(0), v(1)),
        pred1(P_P, pred1(L_f, v(0))),
        pred1(P_P, pred1(L_f, v(1))),
      }, (u8[]){1u, 0u, 0u});
      FolClause *diagonal = ar_clause(1u, (Term[]){pred2(P_R, k(L_a), k(L_a))}, (u8[]){0u});
      i32 parent_id = cnf_add_clause(s, parent);
      cnf_set_input_age(s, 0u);
      i32 diagonal_id = cnf_add_clause_goal(s, diagonal, cases[j].goal_parent);
      CHECK(parent_id >= 0 && diagonal_id >= 0);
      if (parent_id < 0 || diagonal_id < 0) {
        cnf_free(s);
        continue;
      }

      s->cpicked[parent_id] = 1u;
      CHECK_EQ(cnf_activate_clause(s, (u32)parent_id), ATP_RUNNING);
      FolClause *child = fol_resolve(parent, 0u, diagonal, 0u);
      CHECK(child != NULL && child->n_lits == 2u);
      if (child == NULL) {
        cnf_free(s);
        continue;
      }
      CHECK_EQ(cnf_clause_weight(child) - child->n_lits, 6u);
      cnf_set_avatar(s, cases[j].avatar_joint);
      u32 before = s->n;
      u32 passive_before = s->n_passive;
      cnf_consider(s, child, FOL_INF_RESOLVE, (u32)parent_id, (u32)diagonal_id);
      CHECK_EQ(s->n - before, 1u - cases[j].rejected);
      CHECK_EQ(s->n_passive - passive_before, 1u - cases[j].rejected);
      CHECK_EQ(s->lrs_admission_dropped, cases[j].rejected);
      CHECK_EQ(s->lrs_dropped, cases[j].rejected);
      CHECK(s->clauses[parent_id] == parent);
      CHECK_EQ(s->n_active, 1u);
      if (!cases[j].rejected && s->n > before) {
        CHECK_EQ(s->clauses[before]->n_lits, 1u);
        CHECK_EQ(s->cpri[before], 30u);
        CHECK_EQ(s->cage[before], 6u);
        CHECK_EQ(s->cgoal[before], cases[j].goal_parent);
      }

      if (cases[j].close_proof) {
        FolClause *rule = ar_clause(2u, (Term[]){k(30u), k(31u)}, (u8[]){1u, 0u});
        FolClause *fact = ar_clause(1u, (Term[]){k(30u)}, (u8[]){0u});
        i32 rule_id = cnf_add_clause(s, rule);
        i32 fact_id = cnf_add_clause(s, fact);
        CHECK(rule_id >= 0 && fact_id >= 0);
        if (rule_id >= 0 && fact_id >= 0) {
          FolClause *proof_unit = fol_resolve(rule, 0u, fact, 0u);
          u32 unit_id = s->n;
          cnf_consider(s, proof_unit, FOL_INF_RESOLVE, (u32)rule_id, (u32)fact_id);
          CHECK(s->n > unit_id && s->clauses[unit_id] != NULL);
          if (s->n > unit_id && s->clauses[unit_id] != NULL) {
            CHECK_EQ(s->cpri[unit_id], 10u);
            FolClause *denied = ar_clause(1u, (Term[]){k(31u)}, (u8[]){1u});
            i32 denied_id = cnf_add_clause_goal(s, denied, 1u);
            CHECK(denied_id >= 0);
            if (denied_id >= 0) {
              FolClause *empty = fol_resolve(s->clauses[unit_id], 0u, denied, 0u);
              u32 proof_id = s->n;
              cnf_consider(s, empty, FOL_INF_RESOLVE, unit_id, (u32)denied_id);
              CHECK_EQ(s->status, ATP_PROVED);
              CHECK(s->n > proof_id);
              if (s->n > proof_id) {
                CHECK_EQ(s->trace[proof_id].parent_a, unit_id);
                CHECK_EQ(s->trace[proof_id].parent_b, (u32)denied_id);
                CHECK(cnf_clause_at(s, proof_id)->n_lits == 0u);
              }
            }
          }
        }
        CHECK_EQ(s->lrs_admission_dropped, 1u);
      } else {
        cnf_lrs_tick(s, ~0u);
        CHECK_EQ(cnf_run(s), cases[j].rejected ? ATP_ABORTED : ATP_QUEUE_EMPTY);
        CHECK(s->step < s->step_cap);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-demod-drc-modes");
  {
    // f(X) = a rewrites the top of f(Y) = b (a > b) only under Vampire's
    // drc=off: f(Y) = a is no smaller than f(Y) = b and f(Y) is no proper
    // instance of f(X), so the rewrite counts as an incompleteness.  The
    // negative f(b) != b becomes a != b unless Vampire's drc=ordering
    // checks negative literals too (Inferences/DemodulationHelper.cpp).
    static const u8 modes[4] = { CNF_DRC_ORDERING, CNF_DRC_ENCOMPASS, CNF_DRC_OFF,
                                 CNF_DRC_VORDERING };
    for (u32 m = 0u; m < 4u; m++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      s->drc = modes[m];
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), k(L_a)), .sign = 0 };
      i32 id = cnf_add_clause(s, rule);
      CHECK(id >= 0);
      if (id >= 0) {
        cnf_ueq_register(s, (u32)id);
      }
      FolLoss lost0 = g_fol_loss;
      u8  top   = (modes[m] == CNF_DRC_OFF) ? 1u : 0u;
      FolClause *c = fol_clause_new(1);
      c->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(1)), k(L_b)), .sign = 0 };
      cnf_forward_demod(s, &c, 0u);
      CHECK(c != NULL && kbo_eq(term_ctr_at(c->lits[0].atom, 0u),
                                top ? k(L_a) : pred1(L_f, v(1))));
      CHECK_EQ(g_fol_loss.total != lost0.total, top);
      CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_REDUNDANCY] - lost0.by_reason[FOL_LOST_REDUNDANCY],
               g_fol_loss.total - lost0.total);
      g_fol_loss = lost0;
      fol_clause_free(c);
      FolClause *d = fol_clause_new(1);
      d->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, k(L_b)), k(L_b)), .sign = 1 };
      cnf_forward_demod(s, &d, 0u);
      CHECK(d != NULL && kbo_eq(term_ctr_at(d->lits[0].atom, 0u),
                                modes[m] == CNF_DRC_VORDERING ? pred1(L_f, k(L_b)) : k(L_a)));
      fol_clause_free(d);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-fs-off");
  {
    // Vampire's fs=off: the active P(X) no longer subsumes P(a) | Q(a).
    for (u8 off = 0u; off < 2u; off++) {
      CnfState *s = cnf_init(16);
      s->fs_off = off;
      FolClause *ax = fol_clause_new(1);
      ax->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
      CHECK_EQ(cnf_add_active_axiom(s, ax), 0);
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
      CHECK_EQ(cnf_is_subsumed(s, c, 0u), (u8)(1u - off));
      fol_clause_free(c);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/sat-forward-literal-rewriting");
  {
    // Vampire's flr=on (Inferences/ForwardLiteralRewriting.cpp): the
    // active ~P(f(X)) | Q(X) and ~Q(X) | P(f(X)) state P(f(X)) <=> Q(X)
    // with P(f(X)) the greater, a rule of the second clause.  Q(c) |
    // P(f(a)) becomes Q(a) | Q(c), a resolvent with the first; ~P(f(b))
    // becomes ~Q(b), one with the second.  R(X, Y) | ~R(Y, X), whose
    // literals are complementary variants each on its own, is its own
    // counterpart: R(a, b) becomes the smaller R(b, a), R(b, a) stays.
    FolLoss lost0 = g_fol_loss;
    CnfState *s = cnf_init(32);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    s->flr = 1u;
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, v(0))), .sign = 1 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_P, pred1(L_f, v(0))), .sign = 0 };
    CHECK_EQ(cnf_add_active_axiom(s, c1), 0);
    CHECK_EQ(s->n_flr, 0u);
    CHECK_EQ(cnf_add_active_axiom(s, c2), 1);
    CHECK(s->n_flr == 1u && s->flr_cl[0] == 1u && s->flr_cp[0] == 0u);
    FolClause *t = fol_clause_new(2);
    t->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_c)), .sign = 0 };
    t->lits[1] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    u32 prem = ~0u;
    FolClause *r = cnf_flr_rewrite(s, t, ~0u, 0u, &prem);
    CHECK(r != NULL && prem == 0u && r->n_lits == 2u && r->lits[0].sign == 0u &&
          kbo_eq(r->lits[0].atom, pred1(P_Q, k(L_a))) &&
          kbo_eq(r->lits[1].atom, pred1(P_Q, k(L_c))));
    fol_clause_free(r);
    fol_clause_free(t);
    t = fol_clause_new(1);
    t->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_b))), .sign = 1 };
    prem = ~0u;
    r = cnf_flr_rewrite(s, t, ~0u, 0u, &prem);
    CHECK(r != NULL && prem == 1u && r->n_lits == 1u && r->lits[0].sign == 1u &&
          kbo_eq(r->lits[0].atom, pred1(P_Q, k(L_b))));
    fol_clause_free(r);
    fol_clause_free(t);
    FolClause *c3 = fol_clause_new(2);
    c3->lits[0] = (FolLit){ .atom = pred2(P_R, v(0), v(1)), .sign = 0 };
    c3->lits[1] = (FolLit){ .atom = pred2(P_R, v(1), v(0)), .sign = 1 };
    CHECK_EQ(cnf_add_active_axiom(s, c3), 2);
    CHECK(s->n_flr == 2u && s->flr_cl[1] == 2u && s->flr_cp[1] == 2u);
    for (u32 i = 0u; i < 2u; i++) {
      t = fol_clause_new(1);
      t->lits[0] = (FolLit){ .atom = i ? pred2(P_R, k(L_b), k(L_a)) : pred2(P_R, k(L_a), k(L_b)),
                             .sign = 0 };
      prem = ~0u;
      r = cnf_flr_rewrite(s, t, ~0u, 0u, &prem);
      CHECK_EQ(r != NULL, i == 0u);
      CHECK(i == 1u || (r != NULL && prem == 2u && r->lits[0].sign == 0u &&
                        kbo_eq(r->lits[0].atom, pred2(P_R, k(L_b), k(L_a)))));
      fol_clause_free(r);
      fol_clause_free(t);
    }
    // A rewrite leaves no redundancy argument: the run claims no saturation.
    CHECK_EQ(g_fol_loss.total, lost0.total + 3u);
    CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_REDUNDANCY],
             lost0.by_reason[FOL_LOST_REDUNDANCY] + 3u);
    g_fol_loss = lost0;
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-flr-equality-variant");
  {
    // X=Y | ~R(X,Y) and U!=V | R(V,U) need the reversed equality binding.
    FolLit left[]  = {{pred2(0u, v(0), v(1)), 0u}, {pred2(P_R, v(0), v(1)), 1u}};
    FolLit right[] = {{pred2(0u, v(2), v(3)), 1u}, {pred2(P_R, v(3), v(2)), 0u}};
    FolClause a = {left, 2u}, b = {right, 2u};
    u32 sw = ~0u;
    CHECK(cnf_flr_compl_variant(&a, &b, &sw) && sw == 0u);
    right[1].atom = pred2(P_R, v(3), v(3));
    CHECK(!cnf_flr_compl_variant(&a, &b, &sw));
    right[1].atom = pred2(P_R, v(3), v(4));
    CHECK(!cnf_flr_compl_variant(&a, &b, &sw));
    right[1].atom = pred2(P_R, v(2), v(3));
    CHECK(cnf_flr_compl_variant(&a, &b, &sw) && sw == 0u);
    right[1].atom = pred2(P_R, v(3), v(2));
    FolLit flip = right[0];
    right[0] = right[1];
    right[1] = flip;
    CHECK(cnf_flr_compl_variant(&a, &b, &sw) && sw == 1u);

    FolLoss lost0 = g_fol_loss;
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    s->flr = 1u;
    FolClause *c = fol_clause_new(2), *d = fol_clause_new(2);
    memcpy(c->lits, right, sizeof right);
    memcpy(d->lits, left, sizeof left);
    CHECK_EQ(cnf_add_active_axiom(s, c), 0);
    CHECK_EQ(cnf_add_active_axiom(s, d), 1);
    CHECK_EQ(s->n_flr, 1u);
    FolLit lit = {pred2(P_R, k(L_a), k(L_b)), 0u};
    FolClause input = {&lit, 1u};
    u32 prem = ~0u;
    FolClause *r = cnf_flr_rewrite(s, &input, ~0u, 0u, &prem);
    CHECK(r != NULL && prem == 1u && r->n_lits == 1u && !r->lits[0].sign &&
          cnf_atom_eq_sym(r->lits[0].atom, pred2(0u, k(L_a), k(L_b))));
    fol_clause_free(r);
    cnf_free(s);
    g_fol_loss = lost0;
  }

  TEST_BEGIN("fol/scc-congruence-cores");
  {
    // Vampire's congruence closure (src/fol/scc.c): a = b refutes
    // f(a) != f(b) by congruence and P(a), ~P(b) through TRUE != FALSE,
    // each core the literals that explain it; c = d stays out of both.
    // After a reset the structure decides a new set: a = b alone holds.
    FolScc *cc = fol_scc_new();
    CHECK(cc != NULL);
    FolLit l[5] = {
      { pred2(0u, k(L_c), k(L_d)), 0 },
      { pred2(0u, k(L_a), k(L_b)), 0 },
      { pred2(0u, pred1(L_f, k(L_a)), pred1(L_f, k(L_b))), 1 },
      { pred1(P_P, k(L_a)), 0 },
      { pred1(P_P, k(L_b)), 1 },
    };
    for (u32 i = 0; i < 5u; i++) {
      fol_scc_add(cc, l[i], (i32)i);
    }
    CHECK(fol_scc_unsat(cc) && cc->nunsat == 2u);
    i32 core[8];
    u32 want[2] = { (1u << 3) | (1u << 4) | (1u << 1), (1u << 2) | (1u << 1) };
    for (u32 k2 = 0; k2 < 2u && cc->nunsat == 2u; k2++) {
      u32 n = fol_scc_core(cc, k2, core, 8u), got = 0u;
      for (u32 i = 0; i < n; i++) {
        got |= 1u << core[i];
      }
      CHECK_EQ(n, k2 == 0u ? 3u : 2u);
      CHECK_EQ(got, want[k2]);
    }
    fol_scc_reset(cc);
    fol_scc_add(cc, l[1], 0);
    CHECK(!fol_scc_unsat(cc));
    // A constant equation cannot identify two unary functions, even if
    // a caller reuses the same symbol labels for both arities.
    Term fa = pred1(L_a, k(L_c)), fb = pred1(L_b, k(L_c));
    CHECK(fol_scc_add(cc, (FolLit){pred2(0u, fa, fb), 1u}, 1));
    CHECK(!fol_scc_unsat(cc));
    fol_scc_free(cc);
  }

  TEST_BEGIN("fol/etr-closure-and-rigid-variables");
  {
    Term a = k(L_a), b = k(L_b), c = k(L_c);
    Term x = pred1(L_f, v(0)), y = pred1(L_f, v(1));
    FolLit eq[] = {
      {pred2(0u, x, b), 1u}, {pred2(0u, b, c), 1u},
      {pred2(0u, pred1(L_f, x), pred1(L_f, c)), 0u}
    };
    FolClause chain = {eq, 3u};
    CHECK(!fol_is_tautology(&chain));
    CHECK(fol_scc_tautology(&chain));
    eq[1].atom = pred2(0u, a, c);
    CHECK(!fol_scc_tautology(&chain));

    FolLit pair[] = {{pred2(0u, x, a), 1u}, {pred1(P_P, x), 1u}, {pred1(P_P, a), 0u}};
    FolClause bridge = {pair, 3u};
    CHECK(!fol_is_tautology(&bridge));
    CHECK(fol_scc_tautology(&bridge));
    pair[1].atom = pred1(P_P, y);
    CHECK(!fol_scc_tautology(&bridge));
    pair[1].atom = pred1(P_Q, x);
    CHECK(!fol_scc_tautology(&bridge));
    pair[1] = (FolLit){pred1(P_P, x), 0u};
    CHECK(!fol_scc_tautology(&bridge));
    pair[1].sign = 1u;
    pair[0].sign = 0u;
    CHECK(!fol_scc_tautology(&bridge));
    pair[0].sign = 1u;
    CHECK(fol_scc_tautology(&bridge));

    FolLit wide[66];
    wide[0] = pair[0];
    for (u32 i = 1u; i < 64u; i++) {
      wide[i] = (FolLit){pred1(P_Q, v(i)), 0u};
    }
    wide[64] = pair[1];
    wide[65] = pair[2];
    FolClause many = {wide, 66u};
    CHECK(fol_scc_tautology(&many));

    // The ground AVATAR converter must still skip both nonground atoms.
    FolScc *cc = fol_scc_new();
    CHECK(cc != NULL);
    if (cc != NULL) {
      fol_scc_add(cc, pair[0], 0);
      fol_scc_add(cc, pair[1], 1);
      CHECK_EQ(cc->nneq, 1u);
      CHECK_EQ(cc->npend, 0u);
      cc->etr = 1u;
      cc->etr_visits = 65536u;
      CHECK(!fol_scc_add(cc, pair[0], 0));
      cc->etr_visits = 0u;
      CHECK(fol_scc_add(cc, (FolLit){pair[0].atom, 0u}, 0));
      CHECK(fol_scc_add(cc, (FolLit){pair[0].atom, 1u}, 1));
      cc->etr_visits = 65536u;
      CHECK(!fol_scc_unsat(cc));
      CHECK_EQ(cc->npend, 1u);
      cc->etr_visits = 0u;
      CHECK(fol_scc_unsat(cc));
      cc->oom = 1u;
      CHECK(!fol_scc_add(cc, pair[0], 0));
      fol_scc_free(cc);
    }
  }

  TEST_BEGIN("fol/etr-resolvent");
  {
    Term x = pred1(L_f, v(0)), a = k(L_a);
    FolLit left[] = {{pred2(0u, x, a), 1u}, {pred1(P_P, v(0)), 0u}};
    FolLit right[] = {{pred1(P_P, v(0)), 1u}, {pred2(0u, pred1(L_f, x), pred1(L_f, a)), 0u}};
    FolClause l = {left, 2u}, r = {right, 2u};
    CHECK(!fol_scc_tautology(&l));
    CHECK(!fol_scc_tautology(&r));
    FolClause *res = fol_resolve(&l, 1u, &r, 0u);
    CHECK(res != NULL && !fol_is_tautology(res) && fol_scc_tautology(res));
    fol_clause_free(res);
    for (u8 enabled = 0u; enabled < 2u; enabled++) {
      CnfState *s = cnf_init(16);
      cnf_set_avatar(s, 0u);
      s->etr = enabled;
      FolClause *p = fol_clause_new(2u);
      FolClause *q = fol_clause_new(2u);
      memcpy(p->lits, left, sizeof left);
      memcpy(q->lits, right, sizeof right);
      CHECK_EQ(cnf_add_clause(s, p), 0);
      CHECK_EQ(cnf_add_clause(s, q), 1);
      cnf_consider(s, fol_resolve(p, 1u, q, 0u), FOL_INF_RESOLVE, 0u, 1u);
      CHECK_EQ(s->n, enabled ? 2u : 3u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/etr-symbols-and-bounds");
  {
    Term a = k(L_a), b = k(L_b);
    // f/0 = g/0 does not imply f/1(a) = g/1(a) under currying.
    FolLit lits[] = {{pred2(0u, a, b), 1u}, {pred2(0u, pred1(L_a, a), pred1(L_b, a)), 0u}};
    FolClause cl = {lits, 2u};
    CHECK(!fol_scc_tautology(&cl));
    lits[1].atom = pred2(0u, v(L_a), b);
    CHECK(!fol_scc_tautology(&cl));
    lits[1].atom = pred2(0u, pred1(L_f, a), pred1(L_f, b));
    CHECK(fol_scc_tautology(&cl));

    u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi;
    fol_set_tyeq_range(40u, 42u);
    lits[0].atom = pred2(40u, a, b);
    lits[1].atom = pred2(41u, pred1(L_f, a), pred1(L_f, b));
    CHECK(fol_scc_tautology(&cl));
    lits[1].atom = pred2(41u, pred1(L_f, a), pred1(L_d, b));
    CHECK(!fol_scc_tautology(&cl));
    fol_set_tyeq_range(lo, hi);

    Term wide[REWRITE_MAX_ARITY + 1u];
    for (u32 i = 0u; i <= REWRITE_MAX_ARITY; i++) {
      wide[i] = a;
    }
    Term deep = a;
    for (u32 i = 0u; i < CNF_TERM_MAX_DEPTH; i++) {
      deep = pred1(L_f, deep);
    }
    Term bad[] = {build_num(1u), term_new_ctr(L_f, wide, REWRITE_MAX_ARITY + 1u), deep};
    for (u32 i = 0u; i < sizeof bad / sizeof bad[0]; i++) {
      lits[0].atom = pred2(0u, bad[i], b);
      lits[1].atom = pred2(0u, pred1(L_f, bad[i]), pred1(L_f, b));
      CHECK(!fol_scc_tautology(&cl));
    }
  }

  TEST_BEGIN("fol/sat-sup-from-variable");
  {
    // Under superposition a variable side X of a positive equality
    // rewrites only when X occurs nowhere else but as a whole side of an
    // equality: in ~P(X) | X = a and f(X) = b | X = a the literal holding
    // X lies above X = a in every instance, so only a rewrites.  Plain
    // paramodulation keeps both directions.
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
    c1->lits[1] = (FolLit){ .atom = pred2(0u, v(0), k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred2(0u, v(0), k(L_a)), .sign = 0 };
    c2->lits[1] = (FolLit){ .atom = pred2(0u, k(L_b), v(0)), .sign = 0 };
    FolClause *c3 = fol_clause_new(2);
    c3->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), k(L_b)), .sign = 0 };
    c3->lits[1] = (FolLit){ .atom = pred2(0u, v(0), k(L_a)), .sign = 0 };
    CHECK_EQ(cnf_paramod_dirs(s, c1, 1u), 3u);
    cnf_set_sup(s, 1u);
    CHECK_EQ(cnf_paramod_dirs(s, c1, 1u), 2u);
    CHECK_EQ(cnf_paramod_dirs(s, c2, 0u), 3u);
    CHECK_EQ(cnf_paramod_dirs(s, c2, 1u), 3u);
    CHECK_EQ(cnf_paramod_dirs(s, c3, 1u), 2u);
    fol_clause_free(c1);
    fol_clause_free(c2);
    fol_clause_free(c3);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-sfv-source-sides");
  {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    s->sfv_off = 1u;
    Term x = v(0u), y = v(1u), c = k(L_c);
    FolLit eq[] = {{pred2(0u, x, c), 0u}, {pred2(0u, c, x), 0u},
                   {pred2(0u, x, y), 0u}, {pred2(0u, pred1(L_f, x), x), 0u}};
    const u32 dirs[] = {2u, 1u, 0u, 1u};
    for (u32 i = 0u; i < 4u; i++) {
      FolClause unit = {&eq[i], 1u};
      u32 side[2];
      CHECK_EQ(cnf_paramod_dirs(s, &unit, 0u), dirs[i]);
      // Equality factoring uses the unfiltered iterator.
      CHECK_EQ(cnf_vg_lhs(s, eq[i], side), i == 3u ? 1u : 2u);
      u32 n = cnf_vg_sup_lhs(s, eq[i], side);
      CHECK_EQ(n, dirs[i] != 0u);
      if (n == 1u) {
        CHECK_EQ(side[0], i == 0u ? 1u : 0u);
      }
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-sfv-generation-and-lookahead");
  {
    // X=c collapses the domain. Test native scans, native indexing and
    // Vampire generation with the equation either active or selected.
    for (u8 mode = 0u; mode < 3u; mode++) {
      for (u8 given_eq = 0u; given_eq <= 1u; given_eq++) {
        for (u8 off = 0u; off <= 1u; off++) {
          CnfState *s = cnf_init(64);
          cnf_set_kbo(s, &skbo);
          cnf_set_sup(s, 1u);
          cnf_set_avatar(s, 0u);
          cnf_set_select(s, CNF_SELECT_NONE);
          cnf_set_vq(s, 2u);
          cnf_set_vgen(s, mode == 2u);
          cnf_set_fd(s, 2u);
          cnf_set_bd(s, 2u);
          s->bs_off = 1u;
          s->sfv_off = off;
          if (mode == 0u) {
            cnf_idx_disable(s);
          }
          Term c = k(L_c);
          FolClause *eq = ar_clause(1u, (Term[]){pred2(0u, v(0u), c)}, (u8[]){0u});
          FolClause *pa = ar_clause(1u, (Term[]){pred1(P_P, k(L_a))}, (u8[]){0u});
          FolClause *given = given_eq ? eq : pa;
          CHECK_EQ(cnf_add_active_axiom(s, given_eq ? pa : eq), 0);
          // LookaheadLiteralSelector.cpp:80-98 filters the active LHS
          // index but still estimates both sides of a candidate equation.
          u32 partners = s->vgen != NULL ? cnf_vg_inferences(s, given->lits[0], UINT32_MAX)
                                         : cnf_la_scan(s, given->lits[0]);
          CHECK_EQ(partners, given_eq || !off);
          CHECK_EQ(cnf_add_clause(s, given), 1);
          CHECK_EQ(cnf_step(s), ATP_RUNNING);
          if (s->idx_on) {
            CHECK_EQ(s->n_peq_var != 0u, !off);
          }
          u8 hit = 0u;
          for (u32 i = 2u; i < s->n; i++) {
            const FolClause *d = s->clauses[i];
            if (s->trace[i].rule == FOL_INF_PARAMOD && d != NULL && d->n_lits == 1u &&
                !d->lits[0].sign && teq(d->lits[0].atom, pred1(P_P, c))) {
              hit = 1u;
            }
          }
          CHECK_EQ(hit, !off);
          FolClause *deny = ar_clause(1u, (Term[]){pred1(P_P, k(L_b))}, (u8[]){1u});
          CHECK(cnf_add_clause(s, deny) >= 0);
          CHECK_EQ(cnf_run(s), off ? ATP_QUEUE_EMPTY : ATP_PROVED);
          CHECK_EQ(cnf_saturation_complete(s), 0u);
          cnf_free(s);
        }
      }
    }
  }

  TEST_BEGIN("fol/sat-sfv-nonvariable-and-equality-free");
  {
    for (u8 vgen = 0u; vgen <= 1u; vgen++) {
      for (u8 equality = 0u; equality <= 1u; equality++) {
        CnfState *s = cnf_init(32);
        cnf_set_kbo(s, &skbo);
        cnf_set_sup(s, 1u);
        cnf_set_avatar(s, 0u);
        cnf_set_select(s, CNF_SELECT_NONE);
        cnf_set_vq(s, 2u);
        cnf_set_vgen(s, vgen);
        cnf_set_fd(s, 2u);
        cnf_set_bd(s, 2u);
        s->sfv_off = 1u;
        Term x = v(0u), a = k(L_a);
        if (equality) {
          FolClause *rule = ar_clause(1u, (Term[]){pred2(0u, pred1(L_f, x), x)}, (u8[]){0u});
          CHECK_EQ(cnf_add_clause(s, rule), 0);
        }
        FolClause *pos = ar_clause(1u, (Term[]){pred1(P_P, pred1(L_f, a))}, (u8[]){0u});
        FolClause *neg = ar_clause(1u, (Term[]){pred1(P_P, a)}, (u8[]){1u});
        CHECK(cnf_add_clause(s, pos) >= 0);
        CHECK(cnf_add_clause(s, neg) >= 0);
        CHECK_EQ(cnf_run(s), equality ? ATP_PROVED : ATP_QUEUE_EMPTY);
        CHECK_EQ(cnf_saturation_complete(s), !equality);
        cnf_free(s);
      }
    }
  }

  TEST_BEGIN("fol/sat-sup-literal-order");
  {
    // Under sup_on an equality literal lies below a predicate literal
    // whatever the terms, a negative literal above the positive one on
    // the same atom, and equalities compare by the multiset of their
    // sides (a negative literal counting each twice).  Without sup a
    // predicate atom A reads as A = TOP and every literal compares by the
    // multiset of its sides, so f(f(a)) = b, whose side f(f(a)) outweighs
    // P(c), lies above P(c).
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_c)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred2(0u, pred1(L_f, pred1(L_f, k(L_a))), k(L_b)),
                           .sign = 0 };
    CHECK(!cnf_lit_maximal(s, c, 0u) && cnf_lit_maximal(s, c, 1u));
    cnf_set_sup(s, 1u);
    CHECK(cnf_lit_maximal(s, c, 0u) && !cnf_lit_maximal(s, c, 1u));
    FolLit pa = { .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolLit na = { .atom = pred1(P_P, k(L_a)), .sign = 1 };
    CHECK(cnf_lit_cmp(s, &na, &pa) == KBO_GT);
    FolLit eab  = { .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolLit neab = { .atom = pred2(0u, k(L_a), k(L_b)), .sign = 1 };
    FolLit ebc  = { .atom = pred2(0u, k(L_b), k(L_c)), .sign = 0 };
    CHECK(cnf_lit_cmp(s, &neab, &eab) == KBO_GT);
    CHECK(cnf_lit_cmp(s, &eab, &ebc) == KBO_GT);
    CHECK(cnf_lit_cmp(s, &ebc, &neab) == KBO_LT);
    fol_clause_free(c);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-sup-discount-refutes-non-horn");
  {
    // a = b | P(a), ~P(X), f(a) != f(b): resolution gives a = b, which
    // rewrites f(a) != f(b) to f(b) != f(b).  The Discount loop with
    // superposition, oriented demodulation and a 1:1 age:weight ratio
    // must find it, under each literal selection.
    static const u32 sels[3] = { CNF_SELECT_NONE, CNF_SELECT_NEGATIVE, CNF_SELECT_NEG_LARGEST };
    for (u32 si = 0; si < 3u; si++) {
      CnfState *s = cnf_init(256);
      cnf_set_kbo(s, &skbo);
      cnf_set_select(s, sels[si]);
      cnf_set_sup(s, 1u);
      cnf_set_discount(s, 1u);
      cnf_set_awr(s, 1u, 1u);
      FolClause *c1 = fol_clause_new(2);
      c1->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
      c1->lits[1] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      FolClause *c2 = fol_clause_new(1);
      c2->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
      FolClause *c3 = fol_clause_new(1);
      c3->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, k(L_a)), pred1(L_f, k(L_b))),
                              .sign = 1 };
      cnf_add_clause(s, c1);
      cnf_add_clause(s, c2);
      cnf_add_clause(s, c3);
      CHECK(cnf_run(s) == ATP_PROVED);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/discount-equational-demodulation");
  for (u8 doe = 0u; doe < 2u; doe++) {
    CnfState *s = cnf_init(16);
    cnf_set_discount(s, 1u);
    cnf_set_kbo(s, &skbo);
    cnf_set_bd(s, 2u);
    cnf_set_retain_dead(s);
    s->doe = doe;
    Term a = k(L_a), fa = pred1(L_f, a), fb = pred1(L_f, k(L_b));
    for (u32 i = 0u; i < 2u; i++) {
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, i ? fb : fa, a)};
      CHECK_EQ(cnf_add_clause(s, rule), i);
      CHECK(cnf_step(s) == ATP_RUNNING);
    }
    FolClause *mixed = fol_clause_new(2);
    mixed->lits[0] = (FolLit){.atom = pred1(P_P, fa)};
    mixed->lits[1] = (FolLit){.atom = pred2(FOL_LAB_EQ, fb, a), .sign = 1u};
    CHECK_EQ(cnf_add_clause(s, mixed), 2);
    u32 id = 2u;
    CHECK(!cnf_discount_pop_demod(s, &id));
    CHECK_EQ(id, doe ? 4u : 5u);
    CHECK_EQ(s->clauses[id]->n_lits, 1u);
    CHECK(kbo_eq(s->clauses[id]->lits[0].atom, pred1(P_P, doe ? fa : a)));
    if (id > 2u) {
      CHECK_EQ(s->trace[3].rule, FOL_INF_DEMOD);
      CHECK_EQ(s->trace[3].parent_a, doe ? 1u : 0u);
      CHECK_EQ(s->trace[id].rule, FOL_INF_REFLEX);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/otter-passive-demodulation");
  for (u8 mode = 0u; mode < 4u; mode++) {
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_discount(s, mode == 2u);
    cnf_set_fd(s, mode == 3u ? 2u : 0u);
    cnf_set_bd(s, 2u);
    s->otter_fd = mode != 0u;
    cnf_set_awr(s, 1u, 0u);
    Term a = k(L_a), fa = pred1(L_f, a);
    FolClause *fact = fol_clause_new(1);
    fact->lits[0] = (FolLit){.atom = pred1(P_P, a)};
    CHECK_EQ(cnf_add_clause(s, fact), 0);
    CHECK(cnf_step(s) == ATP_RUNNING);
    FolClause *rule = fol_clause_new(1);
    rule->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), v(0))};
    cnf_consider(s, rule, FOL_INF_RESOLVE, 0u, 0u);
    CHECK_EQ(s->n, 2u);
    CHECK_EQ(s->n_active, 1u);
    CHECK_EQ(s->n_ueq, mode == 1u ? 1u : 0u);
    FolClause *target = fol_clause_new(1);
    target->lits[0] = (FolLit){.atom = pred1(P_Q, fa)};
    if (mode == 1u) {
      CHECK_EQ(cnf_demod_pick(s, target, 0u, 0u), 0u);
      CHECK_EQ(cnf_demod_pick(s, s->clauses[1], 0u, 0u), ~0u);
      cnf_set_avatar(s, 1u);
      u32 g = cnf_guard_alloc(s, 0u);
      u32 guard = cnf_aset_intern(s, &g, 1u);
      s->cassume[1] = guard;
      CHECK_EQ(cnf_demod_pick(s, target, 0u, 0u), ~0u);
      CHECK_EQ(cnf_demod_pick(s, target, guard, 0u), 0u);
      CHECK(cnf_park(s, 1u));
      CHECK_EQ(cnf_demod_pick(s, target, guard, 0u), ~0u);
      cnf_model_adopt(s, NULL);
      CHECK_EQ(cnf_demod_pick(s, target, guard, 0u), 0u);
    }
    CHECK(cnf_step(s) == ATP_RUNNING);
    CHECK_EQ(s->n_active, 2u);
    CHECK_EQ(s->n_ueq, mode == 3u ? 0u : 1u);
    cnf_retire(s, 1u);
    CHECK_EQ(cnf_demod_pick(s, target, 0u, 0u), ~0u);
    fol_clause_free(target);
    cnf_free(s);
  }

  TEST_BEGIN("fol/otter-backward-replacement");
  enum { FD_PASSIVE, FD_CHAIN, FD_BLOCKED, FD_SHARED, FD_NO_PROOF, FD_TAUTOLOGY, FD_CASES };
  for (u8 scan = 0u; scan < 2u; scan++) {
    for (u8 mode = 0u; mode < FD_CASES; mode++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_discount(s, 0u);
      cnf_set_vq(s, 1u);
      cnf_set_bd(s, 0u);
      cnf_set_fd(s, 0u);
      if (mode != FD_NO_PROOF) {
        cnf_set_retain_dead(s);
      }
      if (scan) {
        cnf_idx_disable(s);
      }
      s->otter_fd = mode == FD_PASSIVE ? 1u : 2u;
      Term a = k(L_a), fa = pred1(L_f, a), fb = pred1(L_f, k(L_b));
      FolClause *side = fol_clause_new(1);
      side->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, fa, a)};
      CHECK_EQ(cnf_add_clause(s, side), 0);
      FolClause *target = fol_clause_new(mode == FD_TAUTOLOGY ? 2u : 1u);
      target->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, fb))};
      if (mode == FD_TAUTOLOGY) {
        target->lits[1] = (FolLit){.atom = pred1(P_P, a), .sign = 1u};
      }
      CHECK_EQ(cnf_add_clause(s, target), 1);
      s->cage[1] = 7u;
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, fb, a)};
      CHECK_EQ(cnf_add_clause(s, rule), 2);
      if (mode == FD_BLOCKED || mode == FD_SHARED) {
        cnf_set_avatar(s, 1u);
        u32 g = cnf_guard_alloc(s, 0u);
        s->cassume[0] = cnf_aset_intern(s, &g, 1u);
        if (mode == FD_SHARED) {
          s->cassume[1] = s->cassume[0];
        }
      }
      cnf_backward_demod(s, 2u);
      CHECK(s->clauses[1] == NULL);
      CHECK(s->fd_pend_final == NULL && s->fd_pend.n == 0u);
      CHECK_EQ(s->n, mode == FD_TAUTOLOGY ? 3u : 4u);
      if (s->n == 4u && mode != FD_TAUTOLOGY) {
        u8 reduced = mode != FD_PASSIVE && mode != FD_BLOCKED;
        CHECK(kbo_eq(s->clauses[3]->lits[0].atom, pred1(P_P, reduced ? a : fa)));
        CHECK_EQ(s->cassume[3], s->cassume[1]);
        CHECK_EQ(s->cage[3], 7u);
        CHECK_EQ(s->trace[3].rule, FOL_INF_DEMOD);
        CHECK_EQ(s->trace[3].parent_a, 2u);
        CHECK_EQ(s->trace[3].parent_b, 1u);
        const CnfFdRec *fd = cnf_fdrec_at(s, 3u);
        if (reduced && s->retain_dead) {
          CHECK(fd && fd->n == 1u && fd->rule[0] == 0u);
          CHECK(fd && fd->pre && kbo_eq(fd->pre->lits[0].atom, pred1(P_P, fa)));
        } else {
          CHECK(fd == NULL);
        }
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/discarded-forward-demodulation-trace");
  {
    CnfState *s = cnf_init(16);
    cnf_set_retain_dead(s);
    Term a = k(L_a), fa = pred1(L_f, a);
    FolClause *eq = fol_clause_new(1);
    eq->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, fa, a), .sign = 0};
    cnf_add_clause(s, eq);
    CHECK(cnf_step(s) == ATP_RUNNING);
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){.atom = pred1(P_P, fa), .sign = 0};
    c->lits[1] = (FolLit){.atom = pred1(P_P, a), .sign = 1};
    cnf_consider(s, c, FOL_INF_RESOLVE, 0u, 0u);
    CHECK_EQ(s->n, 1u);
    CHECK(s->fd_pend_final == NULL && s->fd_pend.n == 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/forward-demodulation-minimum-slot");
  {
    CnfState *s = cnf_init(16);
    Term a = k(L_a), b = k(L_b);
    Term pattern[] = { pred2(L_f, v(0), b), pred2(L_f, a, v(0)),
                       pred2(L_f, v(0), v(1)), v(0) };
    for (u32 i = 0u; i < 4u; i++) {
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, pattern[i], a), .sign = 0};
      i32 id = cnf_add_clause(s, rule);
      CHECK(id >= 0);
      if (id >= 0) {
        cnf_ueq_push(s, (u32)id, 0u, 0u);
      }
    }
    CHECK_EQ(s->n_ueq, 4u);
    FolClause *target = fol_clause_new(1);
    Term subject[] = { pred2(L_f, a, b), pred2(L_f, a, v(0)),
                       pred2(L_f, v(0), v(1)), b };
    for (u32 i = 0u; i < 4u; i++) {
      target->lits[0] = (FolLit){.atom = pred1(P_P, subject[i]), .sign = 0};
      CHECK_EQ(cnf_demod_find_at(s, subject[i], target, 0u, ~0u, NULL, NULL, 0u), i);
    }
    Term nested = pred2(L_f, pred2(L_f, a, b), a);
    target->lits[0] = (FolLit){.atom = pred1(P_P, nested), .sign = 0};
    CHECK_EQ(cnf_demod_find_at(s, nested, target, 0u, ~0u, NULL, NULL, 0u), 0u);
    fol_clause_free(target);
    cnf_free(s);
  }

  TEST_BEGIN("fol/otter-passive-subsumption-resolution");
  for (u8 indexed = 0u; indexed < 2u; indexed++) {
    CnfState *s = cnf_init(16);
    if (!indexed) {
      cnf_idx_disable(s);
    }
    cnf_set_avatar(s, 1u);
    cnf_set_fsr(s, 1u);
    FolClause *side = fol_clause_new(2);
    side->lits[0] = (FolLit){.atom = pred1(P_Q, v(0))};
    side->lits[1] = (FolLit){.atom = pred1(P_P, pred1(L_f, v(0)))};
    CHECK_EQ(cnf_add_clause(s, side), 0);
    FolClause *target = fol_clause_new(2);
    target->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1u};
    target->lits[1] = (FolLit){.atom = pred1(P_Q, k(L_a))};
    u32 id = FOL_NO_PARENT;
    CHECK(!cnf_fsr_shorten(s, target, 0u, &id, NULL));
    s->otter_fsr = 1u;
    cnf_set_discount(s, 1u);
    CHECK(!cnf_fsr_shorten(s, target, 0u, &id, NULL));
    cnf_set_discount(s, 0u);
    s->cpicked[0] = 1u;
    CHECK(!cnf_fsr_shorten(s, target, 0u, &id, NULL));
    s->cpicked[0] = 0u;
    u32 g = cnf_guard_alloc(s, 1u);
    u32 guard = cnf_aset_intern(s, &g, 1u);
    s->cassume[0] = guard;
    CHECK(!cnf_fsr_shorten(s, target, 0u, &id, NULL));
    FolClause *shorter = cnf_fsr_shorten(s, target, guard, &id, NULL);
    CHECK(id == 0u && shorter && shorter->n_lits == 1u &&
          kbo_eq(shorter->lits[0].atom, target->lits[1].atom));
    fol_clause_free(shorter);
    CHECK(cnf_park(s, 0u));
    CHECK(!cnf_fsr_shorten(s, target, guard, &id, NULL));
    cnf_retire(s, 0u);
    CHECK(!cnf_fsr_shorten(s, target, guard, &id, NULL));
    fol_clause_free(target);
    cnf_free(s);
  }

  TEST_BEGIN("fol/forward-subsumption-resolution");
  for (u8 mode = 0u; mode < 4u; mode++) {
    CnfState *s = cnf_init(16);
    if ((mode & 1u) == 0u) {
      cnf_idx_disable(s);
    }
    cnf_set_retain_dead(s);
    cnf_set_discount(s, 1u);
    cnf_set_fsr(s, 1u);
    cnf_set_awr(s, 1u, 0u);
    FolClause *side = fol_clause_new(2);
    side->lits[0] = (FolLit){.atom = pred1(P_Q, v(0)), .sign = 0};
    side->lits[1] = (FolLit){.atom = pred1(P_P, pred1(L_f, v(0))), .sign = 0};
    cnf_add_clause(s, side);
    FolClause *target = fol_clause_new(3);
    target->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1};
    target->lits[1] = (FolLit){.atom = pred1(P_Q, k(L_a)), .sign = 0};
    target->lits[2] = (FolLit){.atom = pred1(P_R, k(L_b)), .sign = 0};
    if ((mode & 2u) == 0u) {
      cnf_add_clause(s, target);
      CHECK(cnf_step(s) == ATP_RUNNING && cnf_step(s) == ATP_RUNNING);
    } else {
      CHECK(cnf_step(s) == ATP_RUNNING);
      u32 partner_epoch = s->idx_epoch;
      cnf_consider(s, target, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT);
      CHECK_EQ(s->idx_epoch, partner_epoch);
    }
    CHECK(s->n == 3u && s->clauses[1] == NULL && cnf_clause_at(s, 1u) == target);
    CHECK(s->n == 3u && s->clauses[2] != NULL && s->clauses[2]->n_lits == 2u &&
          s->trace[2].rule == FOL_INF_RESOLVE &&
          s->trace[2].parent_a == 0u && s->trace[2].parent_b == 1u);
    cnf_free(s);
  }

  // Vampire mode: a simplification's conclusion keeps the age of the
  // clause it simplified (Kernel/Inference.cpp:426-452), here a
  // generated clause of age 1 that forward subsumption resolution and
  // trivial inequality removal shorten; otherwise the age grows by one
  // per step.
  TEST_BEGIN("fol/vq-simplification-age");
  for (u8 vq = 0u; vq < 2u; vq++) {
    CnfState *s = cnf_init(16);
    cnf_set_discount(s, 1u);
    cnf_set_fsr(s, 1u);
    if (vq) {
      cnf_set_vq(s, 1u);
    }
    FolClause *side = fol_clause_new(2);
    side->lits[0] = (FolLit){.atom = pred1(P_Q, v(0)), .sign = 0};
    side->lits[1] = (FolLit){.atom = pred1(P_P, pred1(L_f, v(0))), .sign = 0};
    cnf_add_clause(s, side);
    CHECK(cnf_step(s) == ATP_RUNNING);
    FolClause *target = fol_clause_new(3);
    target->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1};
    target->lits[1] = (FolLit){.atom = pred1(P_Q, k(L_a)), .sign = 0};
    target->lits[2] = (FolLit){.atom = pred1(P_R, k(L_b)), .sign = 0};
    cnf_consider(s, target, FOL_INF_RESOLVE, 0u, 0u);
    CHECK(s->n == 3u && s->trace[2].rule == FOL_INF_RESOLVE && s->trace[2].parent_b == 1u);
    CHECK_EQ(s->cage[1], 1u);
    CHECK_EQ(s->cage[2], vq ? 1u : 2u);
    FolClause *triv = fol_clause_new(2);
    triv->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, k(L_a), k(L_a)), .sign = 1};
    triv->lits[1] = (FolLit){.atom = pred1(P_R, k(L_a)), .sign = 0};
    cnf_consider(s, triv, FOL_INF_RESOLVE, 0u, 0u);
    CHECK(s->n == 5u && s->trace[4].rule == FOL_INF_REFLEX && s->trace[4].parent_a == 3u);
    CHECK_EQ(s->cage[4], vq ? 1u : 2u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/subsumption-resolution-consistent-matching");
  {
    FolLit side_lits[] = {{.atom = pred1(P_P, v(0)), .sign = 0},
                          {.atom = pred1(P_Q, v(0)), .sign = 0}};
    FolLit target_lits[] = {{.atom = pred1(P_P, k(L_a)), .sign = 1},
                            {.atom = pred1(P_Q, k(L_b)), .sign = 0},
                            {.atom = pred1(P_P, k(L_b)), .sign = 1}};
    FolClause side = {.lits = side_lits, .n_lits = 2};
    CHECK_EQ(fol_subresolve_pivot(&side, target_lits, 3u, 1u), 2u);
    CHECK_EQ(fol_subresolve_pivot(&side, target_lits, 2u, 1u), FOL_MAX_LITS);
    target_lits[1].sign = 1;
    CHECK_EQ(fol_subresolve_pivot(&side, target_lits, 3u, 1u), FOL_MAX_LITS);
  }

  TEST_BEGIN("fol/sat-sup-discount-saturates-satisfiable");
  {
    // P(a) | Q(a), ~P(a), a = b: satisfiable; the Discount loop must
    // empty its queue rather than refute or run on.
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_awr(s, 3u, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    cnf_add_clause(s, c3);
    CHECK(cnf_run(s) == ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-vampire-modes");
  {
    // Verify selection policies 4..8 on a mixed clause:
    //   0: P(f(a))  (pos, w=3)
    //   1: ~Q(a)    (neg, w=2)
    //   2: a != b   (neg eq, w=3)
    //   3: P(a)     (pos, w=2)
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    FolClause *c = fol_clause_new(4);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    c->lits[2] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 1 };
    c->lits[3] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);

    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], 2u);

    cnf_set_select(s, CNF_SELECT_LARGEST);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], 0u);  // tie w=3 prefers positive

    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST_ANY);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], 2u);  // prefers neg eq

    cnf_set_select(s, CNF_SELECT_ALL_NEG_LARGEST);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], ~0u); // has positive literals -> fallback maximal
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-vampire-best-and-spass");
  {
    // Vampire's BestLiteralSelector chains (1002, 1003, 1004, 1010) and
    // SpassLiteralSelector (21, 22) on the clause of the test above, whose
    // Lex headers (2 * predicate + positive) are 3, 4, 0, 3.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    FolClause *c = fol_clause_new(4);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    c->lits[2] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 1 };
    c->lits[3] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);
    static const struct { CnfSelection sel; u32 want; } cases[] = {
      { CNF_SELECT_VAMP_1002, 0u },   // largest, then the greater header
      { CNF_SELECT_VAMP_1003, 1u },   // no variables anywhere: the greatest header
      { CNF_SELECT_VAMP_1004, 0u },   // largest, then the greater header
      { CNF_SELECT_VAMP_1010, 2u },   // the negative equality
      { CNF_SELECT_SPASS_22,  2u },   // the heaviest negative literal
    };
    for (u32 i = 0; i < sizeof cases / sizeof cases[0]; i++) {
      cnf_set_select(s, cases[i].sel);
      cnf_elig_ensure(s, (u32)id);
      CHECK_EQ(s->csel[id], cases[i].want);
    }
    // ~P(a) | P(f(a)): one maximal literal, so Spass 21 selects it (the
    // maximal fallback) while Spass 22 still takes the negative literal.
    FolClause *d = fol_clause_new(2);
    d->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    d->lits[1] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    i32 jd = cnf_add_clause(s, d);
    CHECK(jd >= 0);
    cnf_set_select(s, CNF_SELECT_SPASS_21);
    cnf_elig_ensure(s, (u32)jd);
    CHECK_EQ(s->csel[jd], ~0u);
    cnf_set_select(s, CNF_SELECT_SPASS_22);
    cnf_elig_ensure(s, (u32)jd);
    CHECK_EQ(s->csel[jd], 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-typed-1010");
  {
    CnfState *s = cnf_init(64);
    cnf_set_select(s, CNF_SELECT_VAMP_1010);
    s->sel_untag = 1u;
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){.atom = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), pred1(L_f, v(1)))};
    c->lits[1] = (FolLit){.atom = pred2(P_P, v(0), v(1)), .sign = 1u};
    CHECK_EQ(cnf_vsel_best(s, c, 3u, CNF_SELECT_VAMP_1010, 0u), 0u);
    u32 original = cnf_clause_weight(c);
    s->sel_tags = malloc(sizeof *s->sel_tags);
    s->sel_tags[0] = L_f;
    s->n_sel_tags = 1u;
    CHECK_EQ(cnf_vsel_best(s, c, 3u, CNF_SELECT_VAMP_1010, 0u), 1u);
    CHECK_EQ(cnf_clause_weight(c), original);
    CHECK_EQ(cnf_vsel_best(s, c, 3u, CNF_SELECT_VAMP_1002, 0u), 0u);
    c->lits[0].sign = 1u;
    CHECK_EQ(cnf_vsel_best(s, c, 3u, CNF_SELECT_VAMP_1010, 0u), 0u);
    c->lits[0].sign = 0u;
    s->sel_tags[0] = L_a;
    CHECK_EQ(cnf_vsel_best(s, c, 3u, CNF_SELECT_VAMP_1010, 0u), 0u);
    fol_clause_free(c);
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-vampire-total");
  {
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    Term pa = pred1(P_P, k(L_a));
    Term qf = pred1(P_Q, pred1(L_f, pred1(L_f, k(L_a))));
    FolClause *rule = fol_clause_new(2);
    rule->lits[0] = (FolLit){ pa, 1u };
    rule->lits[1] = (FolLit){ qf, 0u };
    FolClause *fact = fol_clause_new(1);
    fact->lits[0] = (FolLit){ pa, 0u };
    CHECK_EQ(cnf_add_clause(s, rule), 0);
    CHECK_EQ(cnf_add_clause(s, fact), 1);
    cnf_set_select(s, CNF_SELECT_NONE);
    u8 ord[2], nsel;
    cnf_vg_order(s, 0u, ord, &nsel);
    CHECK_EQ(nsel, 1u);
    CHECK_EQ(ord[0], 1u);
    cnf_gen_resolution(s, 0u, 1u);
    CHECK_EQ(s->n, 2u);
    cnf_set_select(s, CNF_SELECT_VAMP_0);
    cnf_vg_order(s, 0u, ord, &nsel);
    CHECK_EQ(nsel, 2u);
    CHECK_EQ(ord[0], 0u);
    CHECK_EQ(ord[1], 1u);
    CHECK_EQ(cnf_lit_maximal(s, rule, 0u), 0u);
    cnf_set_select(s, CNF_SELECT_NONE);
    CHECK(!cnf_elig(s, 0u, 0u));
    cnf_set_select(s, CNF_SELECT_VAMP_0);
    cnf_gen_resolution(s, 0u, 1u);
    CHECK_EQ(s->n, 3u);
    CHECK(s->n == 3u && s->trace[2].rule == FOL_INF_RESOLVE &&
          s->clauses[2]->n_lits == 1u && kbo_eq(s->clauses[2]->lits[0].atom, qf));
    CHECK(s->clauses[0] == NULL); // the new unit backward-subsumed the rule
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-vampire-complete-best");
  {
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_vq(s, 1u);
    Term fx = pred1(L_f, v(0)), fy = pred1(L_f, v(1)), fa = pred1(L_f, k(L_a));
    FolClause *pair = fol_clause_new(2);
    FolClause *mixed = fol_clause_new(3);
    mixed->lits[0] = (FolLit){ pred2(P_R, fa, fa), 0u };
    mixed->lits[1] = (FolLit){ pred1(P_Q, k(L_a)), 1u };
    mixed->lits[2] = (FolLit){ pred1(P_P, v(1)), 0u };
    i32 mix = cnf_add_clause(s, mixed);
    FolClause *prefix = fol_clause_new(3);
    prefix->lits[0] = (FolLit){ pred1(P_P, fx), 0u };
    prefix->lits[1] = (FolLit){ pred1(P_Q, v(0)), 1u };
    prefix->lits[2] = (FolLit){ pred2(P_R, fy, fy), 0u };
    i32 pre = cnf_add_clause(s, prefix);
    CHECK(mix >= 0 && pre >= 0);
    for (u32 mode = 0u; mode < 2u; mode++) {
      cnf_set_select(s, mode ? CNF_SELECT_VAMP_4 : CNF_SELECT_VAMP_3);
      pair->lits[0] = (FolLit){ pred2(P_R, v(0), v(1)), 1u };
      pair->lits[1] = (FolLit){ pred1(P_P, k(L_a)), 1u };
      CHECK_EQ(cnf_select_lit(s, pair, 3u), 1u);
      pair->lits[0] = (FolLit){ pred2(P_R, fx, fx), 1u };
      pair->lits[1] = (FolLit){ pred1(P_P, fx), 1u };
      CHECK_EQ(cnf_select_lit(s, pair, 3u), mode);
      pair->lits[0] = (FolLit){ pred1(P_P, pred1(L_f, fa)), 1u };
      pair->lits[1] = (FolLit){ pred1(P_Q, k(L_a)), 1u };
      CHECK_EQ(cnf_select_lit(s, pair, 3u), 1u - mode);
      // The best positive beats ~Q, but the other maximal literal loses to it.
      cnf_elig_ensure(s, (u32)mix);
      CHECK_EQ(s->cmaxlits[mix], 5ull);
      CHECK_EQ(s->csel[mix], 1u);
      // Both maximals beat ~Q. Only a proper subset is put in quality order.
      u8 ord[3], nsel;
      cnf_vg_order(s, (u32)pre, ord, &nsel);
      CHECK_EQ(nsel, 2u);
      CHECK_EQ(ord[0], mode ? 0u : 2u);
      CHECK_EQ(ord[1], mode ? 2u : 0u);
      CHECK_EQ(ord[2], 1u);
      cnf_set_rev_pol(s, 1u);
      pair->lits[0] = (FolLit){ pred2(0u, fa, k(L_b)), 0u };
      pair->lits[1] = (FolLit){ pred1(P_P, v(0)), 0u };
      CHECK_EQ(cnf_select_lit(s, pair, 3u), 1u);
      pair->lits[0].sign = 1u;
      CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
      cnf_set_rev_pol(s, 0u);
      pair->lits[0] = (FolLit){ pred2(0u, v(0), pred1(L_f, k(L_b))), 1u };
      pair->lits[1] = (FolLit){ pred2(0u, fa, v(1)), 1u };
      CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
      pair->lits[0] = (FolLit){ pred2(0u, v(1), fa), 0u };
      CHECK_EQ(cnf_vlit_cmp(s, &pair->lits[0], &pair->lits[1]), KBO_GT);
    }
    // Two maximal literals of one size: the later predicate is the better one.
    cnf_set_select(s, CNF_SELECT_VAMP_2);
    pair->lits[0] = (FolLit){ pred1(P_P, v(0)), 0u };
    pair->lits[1] = (FolLit){ pred1(P_Q, v(1)), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 1u);
    pair->lits[0].sign = 1u;
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 1u);
    cnf_set_select(s, CNF_SELECT_VAMP_10);
    CHECK(cnf_elig(s, (u32)mix, 0u) && cnf_elig(s, (u32)mix, 2u));
    CHECK(!cnf_elig(s, (u32)mix, 1u));
    cnf_set_select(s, CNF_SELECT_VAMP_10_BEST);
    // The negative ties the smaller maximal in size and wins on sign.
    CHECK(cnf_elig(s, (u32)mix, 1u));
    CHECK(!cnf_elig(s, (u32)mix, 0u) && !cnf_elig(s, (u32)mix, 2u));
    CHECK(cnf_elig(s, (u32)pre, 0u) && cnf_elig(s, (u32)pre, 2u));
    CHECK(!cnf_elig(s, (u32)pre, 1u));
    pair->lits[0] = (FolLit){ pred2(0u, v(0), v(1)), 1u };
    pair->lits[1] = (FolLit){ pred2(P_R, fa, fa), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
    pair->lits[0] = (FolLit){ pred1(P_Q, k(L_a)), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 1u);
    cnf_set_rev_pol(s, 1u);
    pair->lits[0].sign = 0u;
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
    cnf_set_rev_pol(s, 0u);
    // Selection 1 compares the negative literals with each other only. mix
    // and pre have one, which no maximal positive one displaces.
    cnf_set_select(s, CNF_SELECT_VAMP_1);
    CHECK(cnf_elig(s, (u32)mix, 1u) && !cnf_elig(s, (u32)mix, 0u) && !cnf_elig(s, (u32)mix, 2u));
    CHECK(cnf_elig(s, (u32)pre, 1u) && !cnf_elig(s, (u32)pre, 0u) && !cnf_elig(s, (u32)pre, 2u));
    pair->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 1u };
    pair->lits[1] = (FolLit){ pred1(P_P, fa), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 2u), 1u);
    pair->lits[0] = (FolLit){ pred1(P_P, fa), 1u };
    pair->lits[1] = (FolLit){ pred1(P_P, k(L_a)), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 1u), 0u);
    pair->lits[0] = (FolLit){ pred1(P_P, v(0)), 1u };
    pair->lits[1] = (FolLit){ pred1(P_P, v(1)), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
    pair->lits[0].sign = pair->lits[1].sign = 0u;
    CHECK_EQ(cnf_select_lit(s, pair, 3u), ~0u);
    cnf_set_rev_pol(s, 1u);
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
    cnf_set_rev_pol(s, 0u);
    Term ids[64];
    for (u32 i = 0u; i < 64u; i++) {
      ids[i] = v(i);
    }
    for (u32 n = 64u; n > 1u; n /= 2u) {
      for (u32 i = 0u; i < n / 2u; i++) {
        ids[i] = pred2(L_d, ids[2u * i], ids[2u * i + 1u]);
      }
    }
    cnf_set_select(s, CNF_SELECT_VAMP_3);
    pair->lits[0] = (FolLit){ pred1(P_P, ids[0]), 1u };
    pair->lits[1] = (FolLit){ pred1(P_Q, pred2(L_d, ids[0], v(64))), 1u };
    CHECK_EQ(cnf_select_lit(s, pair, 3u), 0u);
    CHECK_EQ(cnf_vlit_preds(s, pair->lits[0].atom, pred1(P_Q, v(64))), KBO_UN);
    u32 saved_limit = g_fol_lit_limit;
    g_fol_lit_limit = 65u;
    FolClause *wide = fol_clause_new(65);
    Term t = k(L_a);
    for (u32 i = 65u; i-- > 0u;) {
      wide->lits[i] = (FolLit){ pred1(P_P, t), i == 64u };
      t = pred1(L_f, t);
    }
    i32 wid = cnf_add_clause(s, wide);
    CHECK(wid >= 0);
    for (u32 mode = 0u; mode < 2u; mode++) {
      cnf_set_select(s, mode ? CNF_SELECT_VAMP_4 : CNF_SELECT_VAMP_3);
      CHECK(cnf_elig(s, (u32)wid, 0u));
      CHECK(!cnf_elig(s, (u32)wid, 64u));
      CHECK_EQ(s->csel[wid], ~0u);
    }
    cnf_set_select(s, CNF_SELECT_VAMP_10_BEST);
    CHECK(cnf_elig(s, (u32)wid, 0u) && !cnf_elig(s, (u32)wid, 64u));
    g_fol_lit_limit = saved_limit;
    fol_clause_free(pair);
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-vampire-e");
  {
    // Vampire's ELiteralSelector (30 to 35) on
    //   ~P(a) | X != Y | Q(a) | ~R(f(a),X) | ~P(f(a))
    // whose negative literals weigh 2, 3, 4, 3 and score 100 * diff +
    // weight 102, 3, 304, 203.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    FolClause *c = fol_clause_new(5);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c->lits[1] = (FolLit){ .atom = pred2(0u, v(0), v(1)), .sign = 1 };
    c->lits[2] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    c->lits[3] = (FolLit){ .atom = pred2(P_R, pred1(L_f, k(L_a)), v(0)), .sign = 1 };
    c->lits[4] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1 };
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);
    static const struct { CnfSelection sel; u32 want; } cases[] = {
      { CNF_SELECT_E_31, 1u },   // the variable disequality
      { CNF_SELECT_E_32, 0u },   // the lightest negative literal
      { CNF_SELECT_E_33, 3u },   // the largest score
      { CNF_SELECT_E_34, 4u },   // the largest score of a ground one
      { CNF_SELECT_E_35, 4u },   // ground first
    };
    for (u32 i = 0; i < sizeof cases / sizeof cases[0]; i++) {
      cnf_set_select(s, cases[i].sel);
      cnf_elig_ensure(s, (u32)id);
      CHECK_EQ(s->csel[id], cases[i].want);
    }
    // 30 selects every negative literal.
    cnf_set_select(s, CNF_SELECT_E_30);
    CHECK(!cnf_elig(s, (u32)id, 2u) && cnf_elig(s, (u32)id, 0u) && cnf_elig(s, (u32)id, 1u) &&
          cnf_elig(s, (u32)id, 3u) && cnf_elig(s, (u32)id, 4u));
    u8 ord[FOL_MAX_LITS], nsel;
    cnf_vg_order(s, (u32)id, ord, &nsel);
    CHECK_EQ(nsel, 4u);
    CHECK(memcmp(ord, (u8[]){0, 1, 3, 4, 2}, 5u) == 0);
    FolClause *multi = fol_clause_new(4);
    multi->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 1u };
    multi->lits[1] = (FolLit){ pred1(P_Q, k(L_a)), 1u };
    multi->lits[2] = (FolLit){ pred1(P_P, k(L_b)), 0u };
    multi->lits[3] = (FolLit){ pred1(P_Q, k(L_b)), 0u };
    i32 mid = cnf_add_clause(s, multi);
    CHECK(mid >= 0);
    cnf_set_rev_pol(s, 1u);
    cnf_vg_order(s, (u32)mid, ord, &nsel);
    CHECK_EQ(nsel, 2u);
    CHECK(memcmp(ord, (u8[]){2, 3, 0, 1}, 4u) == 0);
    cnf_set_rev_pol(s, 0u);
    u32 saved_limit = g_fol_lit_limit;
    g_fol_lit_limit = 66u;
    FolClause *tail = fol_clause_new(66);
    for (u32 i = 0u; i < 66u; i++) {
      tail->lits[i] = (FolLit){ pred1(P_P, k(100u + i)), i == 2u || i == 65u };
    }
    i32 tid = cnf_add_clause(s, tail);
    CHECK(tid >= 0);
    cnf_vg_order(s, (u32)tid, ord, &nsel);
    CHECK_EQ(nsel, 2u);
    CHECK_EQ(ord[0], 2u);
    CHECK_EQ(ord[1], 65u);
    CHECK_EQ(ord[64], 64u);
    CHECK_EQ(ord[65], 1u);
    CHECK(!cnf_elig(s, (u32)tid, 64u));
    CHECK(cnf_elig(s, (u32)tid, 65u));
    g_fol_lit_limit = saved_limit;
    // Without a ground negative literal 34 falls back to the maximal
    // literals and 35 takes the best non-ground one.
    FolClause *d = fol_clause_new(3);
    d->lits[0] = (FolLit){ .atom = pred2(P_R, pred1(L_f, k(L_a)), v(0)), .sign = 1 };
    d->lits[1] = (FolLit){ .atom = pred2(0u, v(0), v(1)), .sign = 1 };
    d->lits[2] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    i32 jd = cnf_add_clause(s, d);
    CHECK(jd >= 0);
    cnf_set_select(s, CNF_SELECT_E_34);
    cnf_elig_ensure(s, (u32)jd);
    CHECK_EQ(s->csel[jd], ~0u);
    cnf_set_select(s, CNF_SELECT_E_35);
    cnf_elig_ensure(s, (u32)jd);
    CHECK_EQ(s->csel[jd], 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/saturation-lightest-negative");
  {
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_E_32);
    // A selected negative literal and an all-positive clause using maximality.
    FolClause *mixed = fol_clause_new(2);
    mixed->lits[0] = (FolLit){.atom = pred1(P_P, v(0)), .sign = 1};
    mixed->lits[1] = (FolLit){.atom = pred1(P_Q, v(0)), .sign = 0};
    FolClause *both = fol_clause_new(2);
    both->lits[0] = (FolLit){.atom = pred1(P_P, k(L_a)), .sign = 0};
    both->lits[1] = (FolLit){.atom = pred1(P_R, k(L_a)), .sign = 0};
    i32 a = cnf_add_clause(s, mixed);
    i32 b = cnf_add_clause(s, both);
    CHECK(a >= 0 && b >= 0);
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    cnf_elig_ensure(s, (u32)a);
    cnf_elig_ensure(s, (u32)b);
    CHECK_EQ(s->csel[a], 0u);
    CHECK_EQ(s->csel[b], ~0u);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    cnf_set_rev_pol(s, 1u);
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    cnf_set_rev_pol(s, 0u);
    cnf_set_vq(s, 1u);
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    cnf_set_vq(s, 2u);
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    s->lrs_dropped = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->lrs_dropped = 0u;
    s->no_br = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->no_br = 0u;
    cnf_set_select(s, CNF_SELECT_POSITIVE);
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/selection-vampire-lookahead");
  {
    // Vampire's lookahead selection counts each literal's generating
    // inferences against the active set: with Q(a) active, ~Q(X) resolves
    // once and ~P(X) never, so ~P(X) is selected although the 1003
    // comparator alone prefers ~Q(X) (the greater Lex header).
    for (u32 complete = 0; complete < 2u; complete++) {
      CnfState *s = cnf_init(64);
      cnf_set_kbo(s, &skbo);
      cnf_set_sup(s, 1u);
      cnf_set_select(s, complete ? CNF_SELECT_LOOKAHEAD_11 : CNF_SELECT_LOOKAHEAD_1011);
      FolClause *qa = fol_clause_new(1);
      qa->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
      i32 qid = cnf_add_clause(s, qa);
      CHECK(qid >= 0);
      cnf_activate_clause(s, (u32)qid);
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
      c->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 1 };
      i32 id = cnf_add_clause(s, c);
      CHECK(id >= 0);
      cnf_activate_clause(s, (u32)id);
      CHECK_EQ(s->csel[id], 0u);
      // Nothing active to count against: the comparator decides.
      FolClause *d = fol_clause_new(2);
      d->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
      d->lits[1] = (FolLit){ .atom = pred1(P_R, v(0)), .sign = 1 };
      i32 jd = cnf_add_clause(s, d);
      CHECK(jd >= 0);
      cnf_elig_ensure(s, (u32)jd);
      CHECK_EQ(s->csel[jd], 1u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/lookahead-index");
  {
    // The generating indices give the counts of a scan over the active
    // clauses, up to one past the cap, and the same literal wins.
    u32 seed = 12345u, differ = 0u, most = 0u, wrong = 0u, eqs = 0u;
    for (u32 run = 0u; run < 24u; run++) {
      CnfState *s[2];
      for (u32 k = 0u; k < 2u; k++) {
        s[k] = cnf_init(256);
        cnf_set_kbo(s[k], &skbo);
        cnf_set_sup(s[k], 1u);
        if (k == 0u) {
          cnf_set_vgen(s[k], 1u);
        }
        cnf_set_select(s[k], run & 1u ? CNF_SELECT_LOOKAHEAD_11 : CNF_SELECT_LOOKAHEAD_1011);
      }
      for (u32 i = 0u; i < 60u; i++) {
        FolLit lit[3];
        for (u32 j = 0u; j < 3u; j++) {
          Term t[2];
          for (u32 q = 0u; q < 2u; q++) {
            u32 r = cnf_shuffle_pick(&seed, 5u);
            t[q] = r == 0u ? v(0) : r == 1u ? v(1) : r == 2u ? k(L_a) :
                   r == 3u ? pred1(L_f, k(L_b)) : pred1(L_f, v(q));
          }
          u32 r = cnf_shuffle_pick(&seed, 4u);
          lit[j].atom = r == 0u ? pred2(FOL_LAB_EQ, t[0], t[1]) :
                        pred1(r == 1u ? P_P : r == 2u ? P_Q : P_R, t[0]);
          lit[j].sign = (u8)cnf_shuffle_pick(&seed, 2u);
          eqs += r == 0u;
        }
        for (u32 j = 0u; j < 3u; j++) {
          u32 all = cnf_la_scan(s[1], lit[j]);
          most = all > most ? all : most;
          differ += cnf_vg_inferences(s[0], lit[j], UINT32_MAX) != all;
          differ += cnf_vg_inferences(s[0], lit[j], 3u) != (all > 3u ? 4u : all);
        }
        i32 id[2];
        for (u32 k = 0u; k < 2u; k++) {
          FolClause *c = fol_clause_new(3u);
          memcpy(c->lits, lit, sizeof lit);
          id[k] = cnf_add_clause(s[k], c);
          if (id[k] >= 0) {
            cnf_activate_clause(s[k], (u32)id[k]);
          }
        }
        wrong += id[0] != id[1] || (id[0] >= 0 && s[0]->csel[id[0]] != s[1]->csel[id[1]]);
      }
      cnf_free(s[0]);
      cnf_free(s[1]);
    }
    CHECK_EQ(differ, 0u);
    CHECK_EQ(wrong, 0u);
    CHECK(most > 128u && eqs > 100u);
  }

  TEST_BEGIN("fol/maximal-literals");
  {
    // cnf_max_lits compares fewer pairs than cnf_lit_maximal one literal at
    // a time and finds the same maximal ones.
    u32 seed = 99u, differ = 0u, part = 0u;
    static const u32 prec[16] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 13u, 12u, 11u, 14u, 10u, 15u};
    KboConfig total = skbo;
    total.precedence = prec;
    for (u32 lcm = 0u; lcm < 3u; lcm++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &total);
      cnf_set_sup(s, 1u);
      cnf_set_vq(s, 1u);
      s->lcm = (u8)lcm;
      for (u32 i = 0u; i < 400u; i++) {
        u32 n = 2u + cnf_shuffle_pick(&seed, 6u);
        FolClause *c = fol_clause_new(n);
        for (u32 j = 0u; j < n; j++) {
          Term t[2];
          for (u32 q = 0u; q < 2u; q++) {
            u32 r = cnf_shuffle_pick(&seed, 4u);
            t[q] = r < 2u ? v(r) : r == 2u ? k(L_a) : pred1(L_f, v(q));
          }
          u32 r = cnf_shuffle_pick(&seed, 3u);
          c->lits[j].atom = r == 0u ? pred2(FOL_LAB_EQ, t[0], t[1]) : pred1(r == 1u ? P_P : P_Q, t[0]);
          c->lits[j].sign = (u8)cnf_shuffle_pick(&seed, 2u);
        }
        u64 one = 0ull;
        for (u32 j = 0u; j < n; j++) {
          one |= (u64)cnf_lit_maximal(s, c, j) << j;
        }
        differ += cnf_max_lits(s, c) != one;
        part += one != (1ull << n) - 1ull;
        fol_clause_free(c);
      }
      cnf_free(s);
    }
    CHECK_EQ(differ, 0u);
    CHECK(part > 100u);
  }

  TEST_BEGIN("fol/lookahead-delay");
  {
    for (u32 mode = 0u; mode < 4u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_kbo(s, &skbo);
      cnf_set_sup(s, 1u);
      cnf_set_select(s, mode & 1u ? CNF_SELECT_LOOKAHEAD_11 : CNF_SELECT_LOOKAHEAD_1011);
      u8 rev = mode >> 1u;
      s->rev_pol = rev;
      s->la_delay = 1u;
      Term qa = pred1(P_Q, k(L_a));
      Term atoms[] = {pred1(P_P, v(0)), pred1(P_Q, v(0))};
      u8 signs[] = {!rev, !rev};
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &qa, &rev)), 0);
      CHECK_EQ(s->la_delay, 1u);
      CHECK_EQ(cnf_add_clause(s, ar_clause(2u, atoms, signs)), 1);
      CHECK_EQ(cnf_add_clause(s, ar_clause(2u, atoms, signs)), 2);
      cnf_elig_ensure(s, 2u);
      cnf_elig_ensure(s, 1u);
      CHECK_EQ(s->la_delay, 1u);
      // Q wins the startup lexicographic tie. Lookahead prefers P,
      // which cannot resolve against the active unit.
      cnf_activate_clause(s, 1u);
      CHECK_EQ(s->la_delay, 0u);
      CHECK_EQ(s->csel[1], 1u);
      cnf_activate_clause(s, 1u);
      s->celig_valid[1] = 0u;
      cnf_elig_ensure(s, 1u);
      CHECK_EQ(s->csel[1], 1u);
      cnf_activate_clause(s, 2u);
      CHECK_EQ(s->csel[2], 0u);
      CHECK_EQ(s->csel[1], 1u);
      CHECK_EQ(s->n_active, 3u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/lookahead-counts-within-a-sort");
  {
    // Superposition with a variable side reaches the terms of its sort only:
    // a = X, of a's sort, does not rewrite the c in R(X, c), and X = a not
    // the one in Q(c).
    u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi;
    fol_set_tyeq_range(SORT_EQ, SORT_EQ + 2u);
    for (u32 l = L_a; l <= L_d; l++) {
      fol_set_head_sort(l, l == L_a || l == L_b ? SORT_EQ : SORT_EQ + 1u);
    }
    for (u32 vgen = 0u; vgen < 2u; vgen++) {
      for (u32 sort = 0u; sort < 2u; sort++) {
        CnfState *s = cnf_init(16);
        cnf_set_kbo(s, &skbo);
        cnf_set_sup(s, 1u);
        cnf_set_vgen(s, vgen);
        cnf_set_select(s, CNF_SELECT_LOOKAHEAD_1011);
        Term unit = pred2(SORT_EQ + sort, k(sort ? L_c : L_a), v(0));
        Term atoms[] = {pred1(P_P, v(0)), pred2(P_R, v(0), k(L_c))};
        CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &unit, (u8[]){0u})), 0);
        CHECK_EQ(cnf_add_clause(s, ar_clause(2u, atoms, (u8[]){0u, 0u})), 1);
        cnf_activate_clause(s, 1u);
        CHECK_EQ(s->csel[1], sort ? 0u : 1u);
        cnf_free(s);

        s = cnf_init(16);
        cnf_set_kbo(s, &skbo);
        cnf_set_sup(s, 1u);
        cnf_set_vgen(s, vgen);
        cnf_set_select(s, CNF_SELECT_LOOKAHEAD_1011);
        Term fact = pred1(P_Q, k(sort ? L_a : L_c));
        Term pair[] = {pred1(P_Q, v(1)), pred2(SORT_EQ, v(0), k(L_a))};
        CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &fact, (u8[]){0u})), 0);
        CHECK_EQ(cnf_add_clause(s, ar_clause(2u, pair, (u8[]){1u, 0u})), 1);
        cnf_activate_clause(s, 1u);
        CHECK_EQ(s->csel[1], sort ? 0u : 1u);
        cnf_free(s);
      }
    }
    fol_set_tyeq_range(lo, hi);
  }

  TEST_BEGIN("fol/lookahead-delay-sos");
  {
    for (u8 all = 0u; all < 2u; all++) {
      CnfState *s = cnf_init(16);
      cnf_set_select(s, CNF_SELECT_LOOKAHEAD_1011);
      s->sos_on = 1u;
      s->sos_all = all;
      s->la_delay = 2u;
      Term atoms[] = {pred1(P_P, v(0)), pred1(P_Q, v(0))};
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, atoms, (u8[]){1, 1})), 0);
      CHECK_EQ(s->la_delay, 1u + all);
      CHECK_EQ(s->csel[0], all ? ~0u : 1u);
      cnf_activate_clause(s, 0u);
      CHECK_EQ(s->la_delay, 1u + all);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vq-literal-ordering");
  {
    // Vampire's literal ordering under --fol-vq (Kernel/Ordering.cpp,
    // PrecedenceOrdering::compare).  Precedence a < b < P < Q < f.
    static const u32 VW[16] = {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1};
    static const u32 VP[16] = {0,5,6,4,0,0,0,0,0,0, 1,2,7,3,0,0};
    KboConfig vkbo = { .weights = VW, .precedence = VP, .n_labels = 16, .var_weight = 1u };
    LpoConfig vlpo = { .precedence = VP, .n_labels = 16, .total = 1u };
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &vkbo);
    cnf_set_lpo(s, &vlpo);
    cnf_set_sup(s, 1u);
    // LPO puts Q(a) above P(f(f(a))) by the predicate precedence alone,
    // where LPO on the atoms has P(f(f(a))) above Q(a) (f > Q).
    FolLit qa   = { .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolLit npff = { .atom = pred1(P_P, pred1(L_f, pred1(L_f, k(L_a)))), .sign = 1 };
    FolLit pa   = { .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolLit npa  = { .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *c = fol_clause_new(3);
    c->lits[0] = qa;
    c->lits[1] = npff;
    c->lits[2] = pa;
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);
    cnf_set_select(s, CNF_SELECT_SPASS_21);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->cmaxlits[id], 2ull);
    cnf_set_vq(s, 1u);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->cmaxlits[id], 1ull);
    CHECK_EQ(s->csel[id], ~0u);
    // The negative one of complementary literals is the smaller.
    CHECK_EQ(cnf_vlit_cmp(s, &npa, &pa), KBO_LT);
    CHECK_EQ(cnf_vlit_cmp(s, &pa, &npa), KBO_GT);
    // Equalities compare blind to their signs: f(a) = a above
    // f(a) != d since a > d, where the doubled negative literal is the
    // greater multiset.
    FolLit e1 = { .atom = pred2(0u, pred1(L_f, k(L_a)), k(L_a)), .sign = 0 };
    FolLit e2 = { .atom = pred2(0u, pred1(L_f, k(L_a)), k(L_d)), .sign = 1 };
    CHECK_EQ(cnf_vlit_cmp(s, &e1, &e2), KBO_GT);
    CHECK_EQ(cnf_lit_cmp(s, &e1, &e2), KBO_LT);
    // An equality is below every predicate literal.
    CHECK_EQ(cnf_vlit_cmp(s, &e1, &pa), KBO_LT);
    // KBO: the argument weight first (P(f(f(a))) above Q(a)), the
    // precedence on equal weights (Q(a) above P(b)), and the variable
    // condition (P(f(X)) and Q(Y) incomparable).
    cnf_set_lpo(s, NULL);
    FolLit pb  = { .atom = pred1(P_P, k(L_b)), .sign = 0 };
    FolLit pfx = { .atom = pred1(P_P, pred1(L_f, v(0))), .sign = 0 };
    FolLit qy  = { .atom = pred1(P_Q, v(1)), .sign = 0 };
    CHECK_EQ(cnf_vlit_cmp(s, &npff, &qa), KBO_GT);
    CHECK_EQ(cnf_vlit_cmp(s, &qa, &pb), KBO_GT);
    CHECK_EQ(cnf_vlit_cmp(s, &pfx, &qy), KBO_UN);
    // lcm=predicate: predicates by precedence before anything else;
    // lcm=reverse as well, and within one predicate a negative literal
    // below a positive one and the order reversed among negative ones.
    cnf_set_lcm(s, 1u);
    CHECK_EQ(cnf_vlit_cmp(s, &npff, &qa), KBO_LT);
    cnf_set_lcm(s, 2u);
    FolLit nqa  = { .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    FolLit qb   = { .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolLit nqfa = { .atom = pred1(P_Q, pred1(L_f, k(L_a))), .sign = 1 };
    CHECK_EQ(cnf_vlit_cmp(s, &nqa, &pb), KBO_GT);
    CHECK_EQ(cnf_vlit_cmp(s, &nqa, &qb), KBO_LT);
    CHECK_EQ(cnf_vlit_cmp(s, &nqa, &nqfa), KBO_GT);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sine-predicate-levels");
  {
    static const u32 prec[16] = {[P_P] = 1u, [P_Q] = 2u};
    KboConfig order = {.weights = SW, .precedence = prec, .n_labels = 16, .var_weight = 1u};
    LpoConfig lpo = {.precedence = prec, .n_labels = 16, .total = 1u};
    CnfState *s = cnf_init(32);
    cnf_set_avatar(s, 0u);
    cnf_set_vq(s, 0u);
    cnf_set_age_depth(s, 0u);
    struct CnfVgenS *generation = s->vgen;
    cnf_set_kbo(s, &order);
    cnf_set_select(s, CNF_SELECT_NONE);
    FolLit p = {pred1(P_P, k(L_a)), 0u};
    FolLit q = {pred1(P_Q, pred1(L_f, k(L_a))), 0u};
    FolLit eq = {pred2(FOL_LAB_EQ, k(L_a), k(L_b)), 0u};
    FolClause *pair = fol_clause_new(2u);
    pair->lits[0] = p;
    pair->lits[1] = q;
    CHECK_EQ(cnf_add_clause(s, pair), 0);
    const u8 levels[] = {0u, 1u, 3u, UINT8_MAX};
    cnf_set_s2pl(s, levels, 4u, 4u, 1u);
    CHECK(s->vq_lit && !s->vq_on && !s->age_depth && s->vgen == generation);
    CHECK_EQ(cnf_vlit_cmp(s, &p, &q), KBO_GT);
    CHECK_EQ(cnf_vlit_cmp(s, &eq, &q), KBO_LT);
    CHECK_EQ(cnf_vlit_level(s, pred2(P_R, k(L_a), k(L_b))), 0x1001);
    CHECK_EQ(cnf_vlit_level(s, pred1(15u, k(L_a))), 0x1001);
    cnf_elig_ensure(s, 0u);
    CHECK_EQ(s->cmaxlits[0], 1ull);
    cnf_set_s2pl(s, levels, 4u, 4u, 2u);
    CHECK(!s->celig_valid[0]);
    CHECK_EQ(cnf_vlit_cmp(s, &p, &q), KBO_LT);
    CHECK_EQ(cnf_vlit_cmp(s, &eq, &p), KBO_LT);
    CHECK_EQ(cnf_vlit_level(s, pred1(15u, k(L_a))), 0x1005);
    cnf_elig_ensure(s, 0u);
    CHECK_EQ(s->cmaxlits[0], 2ull);
    // On a tie KBO uses argument weight, LPO uses predicate precedence.
    const u8 tied[] = {0u, 1u, 1u};
    FolLit heavy = {pred1(P_P, pred1(L_f, pred1(L_f, k(L_a)))), 0u};
    cnf_set_s2pl(s, tied, 3u, 2u, 1u);
    CHECK_EQ(cnf_vlit_cmp(s, &heavy, &q), KBO_GT);
    cnf_set_lpo(s, &lpo);
    CHECK_EQ(cnf_vlit_cmp(s, &heavy, &q), KBO_LT);
    ar_setup();
    FolLit less = {pred2(AR_LESS, ar_num(1), ar_num(2)), 0u};
    CHECK_EQ(cnf_vlit_cmp(s, &eq, &less), KBO_LT);
    CHECK_EQ(cnf_vlit_cmp(s, &less, &p), KBO_LT);
    fol_arith_reset();
    cnf_set_s2pl(s, NULL, 0u, 0u, 0u);
    CHECK(!s->vq_lit && !s->vq_on && !s->age_depth && s->vgen == generation);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sine-predicate-level-restoration");
  {
    const u8 levels[] = {0u, 1u};
    for (u8 kind = 0u; kind < 6u; kind++) {
      u8 vq = kind % 3u, equality = kind >= 3u;
      CnfState *s = cnf_init(32);
      cnf_set_kbo(s, &skbo);
      cnf_set_select(s, CNF_SELECT_NONE);
      cnf_set_avatar(s, 0u);
      cnf_set_vq(s, vq);
      cnf_set_s2pl(s, levels, 2u, 2u, 1u);
      cnf_set_vq(s, vq);
      CHECK(s->vq_lit && s->vq_on == (vq != 0u));
      if (equality) {
        FolClause *eq = ar_clause(1u, (Term[]){pred2(0u, k(L_a), k(L_b))}, (u8[]){0u});
        CHECK(cnf_add_clause(s, eq) >= 0);
      }
      CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
      CHECK(cnf_saturation_complete(s));
      cnf_set_s2pl(s, NULL, 0u, 0u, 0u);
      CHECK_EQ(s->vq_lit, vq == 1u);
      CHECK_EQ(cnf_saturation_complete(s), !equality || vq != 1u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vq-passive-keys-and-first-pick");
  {
    // Vampire's queue keys: weight without the per-literal +1, times 10 for
    // a goal clause and times nwc (default 10) x 10 otherwise.  The goal mark
    // of an input is in place when it enters the heaps, so the first pick,
    // by weight, is the negated conjecture; an assumption (cgoal 2) keeps
    // the non-goal key.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_vq(s, 1u);
    cnf_set_awr(s, 1u, 4u);
    FolClause *ax = fol_clause_new(1);
    ax->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    // Before both axioms goes the one of the problem file itself.
    FolClause *mx = fol_clause_new(1);
    mx->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 0 };
    FolClause *hy = fol_clause_new(1);
    hy->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *gl = fol_clause_new(1);
    gl->lits[0] = (FolLit){ .atom = pred1(P_Q, pred1(L_f, k(L_a))), .sign = 1 };
    i32 ia = cnf_add_clause(s, ax);
    i32 im = cnf_add_clause_goal(s, mx, CNF_MAIN_AXIOM);
    i32 ih = cnf_add_clause_goal(s, hy, 2u);
    i32 ig = cnf_add_clause_goal(s, gl, 1u);
    CHECK(ia >= 0 && im >= 0 && ih >= 0 && ig >= 0);
    CHECK_EQ(cnf_goal(s, (u32)im), 0u);
    CHECK(cnf_goal(s, (u32)ih) != 0u);
    CHECK_EQ(s->cpri[ia], 200u);
    CHECK_EQ(s->cpri[im], 200u);
    CHECK_EQ(s->cpri[ih], 200u);
    CHECK_EQ(s->cpri[ig], 30u);
    CHECK_EQ(s->cgoal[ig], 1u);
    CHECK_EQ(cnf_pq_pop(s), (u32)ig);
    CHECK_EQ(cnf_pq_pop(s), (u32)ih);   // equal key and age: the assumption first
    CHECK_EQ(cnf_pq_pop(s), (u32)im);
    CHECK_EQ(cnf_pq_pop(s), (u32)ia);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vtree-boo017-partner-order");
  {
    // BOO017-1 under Vampire: clause 21's selected literal ~sum(X0,X1,X3)
    // resolves against the positive sum literals activated as 23, 5, 6,
    // 17, 18, 1, 3 and gets its partners back in the order 6, 18, 1, 3, 5,
    // 17, 23 (conclusions 27 to 33 of Vampire's --show_new trace).  The
    // labels follow Vampire's symbol numbers: add, multiply,
    // additive_identity, multiplicative_identity, inverse, x, y, z.
    enum { F_ADD = 60u, F_AI = 62u, F_MI = 63u, F_INV = 64u,
           F_X = 65u, F_Y = 66u, F_Z = 67u, P_SUM = 70u };
    Term sum[7];
    u64  num[7] = { 23u, 5u, 6u, 17u, 18u, 1u, 3u };
    Term s3[3];
    s3[0] = k(F_X); s3[1] = k(F_Y); s3[2] = k(F_Z);
    sum[0] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = k(F_AI); s3[1] = v(0); s3[2] = v(0);
    sum[1] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = k(F_AI); s3[2] = v(0);
    sum[2] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = pred1(F_INV, v(0)); s3[1] = v(0); s3[2] = k(F_MI);
    sum[3] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = pred1(F_INV, v(0)); s3[2] = k(F_MI);
    sum[4] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = v(1); s3[2] = pred2(F_ADD, v(0), v(1));
    sum[5] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(1); s3[1] = v(0); s3[2] = v(2);
    sum[6] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = v(1); s3[2] = v(3);
    Term query = term_new_ctr(P_SUM, s3, 3);
    FolVt *vt = (FolVt *)calloc(1, sizeof(FolVt));
    VtTree tr = { VT_NONE, 0u };
    for (u32 i = 0; i < 7u; i++) {
      fol_vt_insert_lit(vt, &tr, sum[i], (VtEnt){ .num = num[i], .id = (u32)num[i] - 1u });
    }
    CHECK(!vt->oom);
    VtGot g = {0};
    fol_vt_unify_lit(vt, &tr, query, vt_got_hit, &g);
    u64 want[7] = { 6u, 18u, 1u, 3u, 5u, 17u, 23u };
    CHECK_EQ(g.n, 7u);
    for (u32 i = 0; i < 7u && i < g.n; i++) {
      CHECK_EQ(g.got[i], want[i]);
    }
    // sum(inverse(c), c, Z) meets 17 by its function child, then 1 and 3
    // through variable children.
    s3[0] = pred1(F_INV, k(F_X)); s3[1] = k(F_X); s3[2] = v(5);
    g.n = 0u;
    fol_vt_unify_lit(vt, &tr, term_new_ctr(P_SUM, s3, 3), vt_got_hit, &g);
    CHECK_EQ(g.n, 3u);
    u64 inv[3] = { 1u, 3u, 17u };
    u32 seen = 0u;
    for (u32 i = 0; i < g.n; i++) {
      for (u32 j = 0; j < 3u; j++) {
        seen += (g.got[i] == inv[j]);
      }
    }
    CHECK_EQ(seen, 3u);
    // Removing every entry empties the tree.
    for (u32 i = 0; i < 7u; i++) {
      fol_vt_remove_lit(vt, &tr, sum[i], num[i], (u32)num[i] - 1u, 0u, 0u);
      g.n = 0u;
      fol_vt_unify_lit(vt, &tr, query, vt_got_hit, &g);
      CHECK_EQ(g.n, 6u - i);
    }
    CHECK_EQ(tr.root, VT_NONE);
    fol_vt_free(vt);
  }

  TEST_BEGIN("fol/vtree-sorted-leaf-remove");
  {
    // Ten entries under one key: past six the leaf is sorted by clause
    // number, and a removal finds its entry by that number.  Clause 4 holds
    // two literals there; an entry stored under another number than the one
    // given is still found by the scan.
    enum { F_LA = 60u, P_LQ = 70u };
    Term atom = term_new_ctr(P_LQ, (Term[]){ k(F_LA) }, 1);
    FolVt *vt = (FolVt *)calloc(1, sizeof(FolVt));
    VtTree tr = { VT_NONE, 0u };
    u64 num[10] = { 9u, 2u, 4u, 4u, 7u, 1u, 12u, 5u, 3u, 8u };
    u32 lit[10] = { 0u, 0u, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u };
    for (u32 i = 0; i < 10u; i++) {
      fol_vt_insert_lit(vt, &tr, atom, (VtEnt){ .num = num[i], .id = 100u + i, .lit = lit[i] });
    }
    VtGot g = {0};
    fol_vt_unify_lit(vt, &tr, atom, vt_got_hit, &g);
    CHECK_EQ(g.n, 10u);
    for (u32 i = 1; i < g.n; i++) {
      CHECK(g.got[i - 1u] <= g.got[i]);
    }
    fol_vt_remove_lit(vt, &tr, atom, 4u, 103u, 1u, 0u);
    fol_vt_remove_lit(vt, &tr, atom, 12u, 106u, 0u, 0u);
    fol_vt_remove_lit(vt, &tr, atom, 6u, 104u, 0u, 0u);
    g.n = 0u;
    fol_vt_unify_lit(vt, &tr, atom, vt_got_hit, &g);
    u64 want[7] = { 1u, 2u, 3u, 4u, 5u, 8u, 9u };
    CHECK_EQ(g.n, 7u);
    for (u32 i = 0; i < 7u && i < g.n; i++) {
      CHECK_EQ(g.got[i], want[i]);
    }
    fol_vt_free(vt);
  }

  TEST_BEGIN("fol/vtree-term-index-and-leaf-order");
  {
    // A term tree binds S0 to the term and S1 to its sort.  Seven entries
    // under one key turn the leaf into a list sorted by clause number.
    FolVt *vt = (FolVt *)calloc(1, sizeof(FolVt));
    VtTree tr = { VT_NONE, 0u };
    Term fa = pred1(L_f, k(L_a));
    for (u32 i = 0; i < 7u; i++) {
      u64 n = (i * 5u) % 7u + 10u;
      fol_vt_insert_term(vt, &tr, fa, (VtEnt){ .num = n, .id = (u32)n });
    }
    fol_vt_insert_term(vt, &tr, pred1(L_f, v(3)), (VtEnt){ .num = 3u, .id = 3u });
    fol_vt_insert_term(vt, &tr, k(L_b), (VtEnt){ .num = 4u, .id = 4u });
    VtGot g = {0};
    fol_vt_unify_term(vt, &tr, pred1(L_f, v(7)), vt_got_hit, &g);
    CHECK_EQ(g.n, 8u);
    u64 prev = 0u;
    u32 sorted = 1u, has3 = 0u;
    for (u32 i = 0; i < g.n; i++) {
      if (g.got[i] == 3u) {
        has3 = 1u;
        continue;
      }
      sorted &= (g.got[i] > prev);
      prev = g.got[i];
    }
    CHECK(sorted && has3);
    g.n = 0u;
    fol_vt_unify_term(vt, &tr, v(1), vt_got_hit, &g);
    CHECK_EQ(g.n, 9u);
    // Instances (backward demodulation): f(X) has the seven f(a) and f(Y),
    // f(a) only the seven; f(Y) is no instance of f(a).
    g.n = 0u;
    fol_vt_instances_term(vt, &tr, pred1(L_f, v(7)), vt_got_hit, &g);
    CHECK_EQ(g.n, 8u);
    g.n = 0u;
    fol_vt_instances_term(vt, &tr, fa, vt_got_hit, &g);
    CHECK_EQ(g.n, 7u);
    for (u32 i = 0; i < g.n; i++) {
      CHECK(g.got[i] != 3u);
    }
    g.n = 0u;
    fol_vt_unify_term(vt, &tr, pred1(L_f, k(L_b)), vt_got_hit, &g);
    CHECK_EQ(g.n, 1u);
    CHECK_EQ(g.got[0], 3u);
    fol_vt_free(vt);
    // More than three children stand in the order of their symbols' ages.
    for (u32 late = 0u; late < 2u; late++) {
      vt = (FolVt *)calloc(1, sizeof(FolVt));
      tr = (VtTree){ VT_NONE, 0u };
      if (late) {
        vt->late_lo = 70u;
        vt->late_hi = 90u;
      }
      const u32 lab[] = {92u, 71u, 60u, 91u, 72u};
      for (u32 i = 0; i < 5u; i++) {
        fol_vt_insert_term(vt, &tr, pred1(L_f, k(lab[i])), (VtEnt){ .num = lab[i], .id = i });
      }
      g.n = 0u;
      fol_vt_unify_term(vt, &tr, pred1(L_f, v(7)), vt_got_hit, &g);
      const u32 want[2][5] = {{60u, 71u, 72u, 91u, 92u}, {60u, 91u, 92u, 71u, 72u}};
      CHECK_EQ(g.n, 5u);
      for (u32 i = 0; i < g.n; i++) {
        CHECK_EQ(g.got[i], want[late][i]);
      }
      fol_vt_free(vt);
    }
  }

  test_vtree_instance_paths();
  test_vtree_leaf_retire();
  test_vtree_slot_reuse();
  test_term_feature_mask();
  test_discrimination_tree();
  test_discrimination_tree_order();
  test_ordering_record();
  test_vgen_prc_variables();
  test_vgen_prc_guard();
  test_vgen_equality_sorts();
  test_lma();
  test_context_subsumption();
  test_fgj();
  test_vg_pack();
  test_vg_proof_chain();
  test_vg_term_ages();
  test_vg_given_ids();
  test_vg_normal_ages();
  test_vlit_covers();
  test_vg_reuse();
  test_fdi();
  test_ctree();
  test_clause_tree();
  test_subsumption_trees(&skbo);
  test_backward_trees(&skbo);
  test_wide_subsumption();
  test_crowded_subsumption();
  test_component_order();
  test_component_variants();
  test_smt_check();
  test_smt_combination();
  test_smt_order();
  test_smt_sweep();
  test_smt_persistent();
  test_unit_hand_over();
  test_lrs_selection();

  TEST_BEGIN("fol/vgen-entry-subsumption");
  {
    // Vampire simplifies the input clauses last first: of the variants
    // P(X) | Q(X) and P(Y) | Q(Y) the first goes, R(a) goes to the later
    // R(X); S(b) goes to the earlier S(X) only by backward subsumption,
    // so it stays when that is off.  Discount simplifies none of them.
    enum { P_R1 = 80u, P_S1 = 81u };
    for (u32 mode = 0; mode < 3u; mode++) {
      CnfState *s = cnf_init(32);
      cnf_set_vgen(s, 1u);
      cnf_set_select(s, CNF_SELECT_NEGATIVE);
      s->bs_off = (mode == 1u) ? 1u : 0u;
      cnf_set_discount(s, (mode == 2u) ? 1u : 0u);
      FolClause *c[6];
      for (u32 i = 0; i < 2u; i++) {
        c[i] = fol_clause_new(2);
        c[i]->lits[0] = (FolLit){ .atom = pred1(P_P, v(i)), .sign = 0 };
        c[i]->lits[1] = (FolLit){ .atom = pred1(P_Q, v(i)), .sign = 0 };
      }
      c[2] = fol_clause_new(1);
      c[2]->lits[0] = (FolLit){ .atom = pred1(P_R1, k(L_a)), .sign = 0 };
      c[3] = fol_clause_new(1);
      c[3]->lits[0] = (FolLit){ .atom = pred1(P_R1, v(0)), .sign = 0 };
      c[4] = fol_clause_new(1);
      c[4]->lits[0] = (FolLit){ .atom = pred1(P_S1, v(0)), .sign = 0 };
      c[5] = fol_clause_new(1);
      c[5]->lits[0] = (FolLit){ .atom = pred1(P_S1, k(L_b)), .sign = 0 };
      for (u32 i = 0; i < 6u; i++) {
        CHECK_EQ(cnf_add_clause(s, c[i]), (i32)i);
      }
      CHECK_EQ(cnf_step(s), ATP_RUNNING);
      u8 want[6] = { 0u, 1u, 0u, 1u, 1u, (mode == 1u) ? 1u : 0u };
      for (u32 i = 0; i < 6u; i++) {
        CHECK_EQ(s->clauses[i] != NULL, (mode == 2u) ? 1u : want[i]);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vgen-paramodulates-without-superposition");
  {
    // tests/atp/data/saturation/self_overlap.p: f(f(X)) = g(X) superposed
    // into itself gives f(g(X)) = g(f(X)), which refutes
    // f(g(a)) != g(f(a)). Vampire's generating inferences are its
    // superposition calculus: without superposition and an ordering they
    // would skip every paramodulation and saturate, so the engine
    // generates there as without VGEN; with them VGEN superposes.
    enum { F_G = 15u };
    for (u32 sup = 0; sup < 2u; sup++) {
      CnfState *s = cnf_init(256);
      cnf_set_vgen(s, 1u);
      if (sup) {
        cnf_set_kbo(s, &skbo);
        cnf_set_sup(s, 1u);
      }
      FolClause *c[3];
      c[0] = fol_clause_new(1);
      c[0]->lits[0] = (FolLit){ .atom = pred2(FOL_LAB_EQ, pred1(L_f, pred1(L_f, v(0))),
                                              pred1(F_G, v(0))), .sign = 0 };
      c[1] = fol_clause_new(2);
      c[1]->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 0 };
      c[1]->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
      c[2] = fol_clause_new(1);
      c[2]->lits[0] = (FolLit){ .atom = pred2(FOL_LAB_EQ, pred1(L_f, pred1(F_G, k(L_a))),
                                              pred1(F_G, pred1(L_f, k(L_a)))), .sign = 1 };
      for (u32 i = 0; i < 3u; i++) {
        CHECK(cnf_add_clause_goal(s, c[i], (u8)(i == 2u)) >= 0);
      }
      CHECK_EQ(cnf_run(s), ATP_PROVED);
      CHECK_EQ(s->vgen->gen, sup);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vgen-sims-off");
  {
    // Vampire's sims=off (Inferences/Superposition.cpp:378-413): a = b
    // superposed into P(a) | Q(a) rewrites the literal it enters only,
    // P(b) | Q(a) or P(a) | Q(b); sims=on rewrites every a.
    for (u8 off = 0u; off < 2u; off++) {
      CnfState *s = cnf_init(32);
      cnf_set_kbo(s, &skbo);
      cnf_set_sup(s, 1u);
      cnf_set_vgen(s, 1u);
      cnf_set_fd(s, 2u);
      cnf_set_bd(s, 2u);
      s->sims_off = off;
      FolClause *ax = fol_clause_new(2);
      ax->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      ax->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
      CHECK_EQ(cnf_add_active_axiom(s, ax), 0);
      FolClause *eq = fol_clause_new(1);
      eq->lits[0] = (FolLit){ .atom = pred2(FOL_LAB_EQ, k(L_a), k(L_b)), .sign = 0 };
      CHECK_EQ(cnf_add_clause(s, eq), 1);
      CHECK_EQ(cnf_step(s), ATP_RUNNING);
      u32 mixed = 0u, all_b = 0u;
      for (u32 i = 2u; i < s->n; i++) {
        const FolClause *r = s->clauses[i];
        if (r == NULL || r->n_lits != 2u) {
          continue;
        }
        u32 na = 0u;
        for (u32 j = 0; j < 2u; j++) {
          na += kbo_eq(term_ctr_at(r->lits[j].atom, 0u), k(L_a)) ? 1u : 0u;
        }
        mixed += (na == 1u);
        all_b += (na == 0u);
      }
      CHECK(off ? (mixed >= 1u && all_b == 0u) : (mixed == 0u && all_b >= 1u));
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vgen-resolution-order-and-numbers");
  {
    // Vampire's generation order (src/fol/vgen.c): the BOO017-1 sum literals
    // of the vtree test, each in a clause with its own marker r_k, activate
    // in that order; the given ~sum(X0,X1,X2) | q(X0,X1,X2) resolves with
    // them in substitution-tree order (Vampire's 6, 18, 1, 3, 5, 17, 23)
    // and the conclusions of the first activation are numbered as they are
    // built.
    enum { F_ADD = 60u, F_AI = 62u, F_MI = 63u, F_INV = 64u,
           F_X = 65u, F_Y = 66u, F_Z = 67u, P_SUM = 70u, P_Q3 = 71u, P_R0 = 72u };
    CnfState *s = cnf_init(64);
    cnf_set_vgen(s, 1u);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    CHECK(s->vgen != NULL);
    Term s3[3];
    Term sum[7];
    s3[0] = k(F_X); s3[1] = k(F_Y); s3[2] = k(F_Z);
    sum[0] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = k(F_AI); s3[1] = v(0); s3[2] = v(0);
    sum[1] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = k(F_AI); s3[2] = v(0);
    sum[2] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = pred1(F_INV, v(0)); s3[1] = v(0); s3[2] = k(F_MI);
    sum[3] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = pred1(F_INV, v(0)); s3[2] = k(F_MI);
    sum[4] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(0); s3[1] = v(1); s3[2] = pred2(F_ADD, v(0), v(1));
    sum[5] = term_new_ctr(P_SUM, s3, 3);
    s3[0] = v(1); s3[1] = v(0); s3[2] = v(2);
    sum[6] = term_new_ctr(P_SUM, s3, 3);
    for (u32 i = 0; i < 7u; i++) {
      FolClause *c = fol_clause_new(2);
      c->lits[0] = (FolLit){ .atom = sum[i], .sign = 0 };
      c->lits[1] = (FolLit){ .atom = k(P_R0 + i), .sign = 0 };
      CHECK_EQ(cnf_add_active_axiom(s, c), (i32)i);
    }
    s3[0] = v(0); s3[1] = v(1); s3[2] = v(2);
    FolClause *g = fol_clause_new(2);
    g->lits[0] = (FolLit){ .atom = term_new_ctr(P_SUM, s3, 3), .sign = 1 };
    g->lits[1] = (FolLit){ .atom = term_new_ctr(P_Q3, s3, 3), .sign = 0 };
    CHECK_EQ(cnf_add_clause(s, g), 7);
    CHECK_EQ(cnf_step(s), ATP_RUNNING);
    // Built in this order and numbered so, then stored from the last back.
    u32 want[7] = { 2u, 4u, 5u, 6u, 1u, 3u, 0u };
    CHECK_EQ(s->n, 15u);
    for (u32 i = 0; i < 7u && 8u + i < s->n; i++) {
      const FolClause *r = s->clauses[8u + i];
      CHECK(r != NULL && r->n_lits == 2u);
      u8 has = 0u;
      for (u32 j = 0; r != NULL && j < r->n_lits; j++) {
        Term a = r->lits[j].atom;
        has |= (term_tag(a) == TAG_CTR && term_ext(a) == P_R0 + want[6u - i]);
      }
      CHECK(has);
      CHECK_EQ(s->vgen->num[8u + i], ((u64)1u << 40) | (u64)(7u - i));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vgen-symmetric-subsumption");
  {
    // Under THVM_FOL_VGEN an equation's sides keep Vampire's order, so
    // subsumption matches an equation either way round: f(X0, g(X0)) = a
    // subsumes a = f(X1, g(X1)), while a second state keeps it on after
    // the first is freed.
    CnfState *other = cnf_init(16);
    cnf_set_vgen(other, 1u);
    CnfState *s = cnf_init(16);
    cnf_set_vgen(s, 1u);
    cnf_free(other);
    FolClause *ax = fol_clause_new(1);
    ax->lits[0] = (FolLit){ .atom = pred2(0u, pred2(L_c, v(0), pred1(L_f, v(0))), k(L_a)), .sign = 0 };
    CHECK_EQ(cnf_add_active_axiom(s, ax), 0);
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), pred2(L_c, v(1), pred1(L_f, v(1)))), .sign = 0 };
    CHECK(cnf_is_subsumed(s, c, 0u));
    fol_clause_free(c);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vgen-selection-replacement-to-passive");
  {
    // Vampire's Discount selection: a selected clause that f(X) = X
    // rewrites is not activated; P(a) replaces P(f(a)) in passive and
    // keeps its age, as every simplifying inference does.
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &skbo);
    cnf_set_discount(s, 1u);
    cnf_set_vgen(s, 1u);
    FolClause *rule = fol_clause_new(1);
    rule->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), v(0)), .sign = 0 };
    i32 rid = cnf_add_clause(s, rule);
    CHECK(rid >= 0);
    if (rid >= 0) {
      cnf_ueq_register(s, (u32)rid);
    }
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);
    if (id >= 0) {
      s->cage[id] = 3u;
      s->cpicked[id] = 1u;
      u32 n0 = s->n;
      CHECK_EQ(cnf_vgen_select(s, (u32)id), 1u);
      CHECK(s->clauses[id] == NULL);
      CHECK_EQ(s->n, n0 + 1u);
      const FolClause *r = s->clauses[n0];
      CHECK(r != NULL && r->n_lits == 1u && kbo_eq(r->lits[0].atom, pred1(P_P, k(L_a))));
      CHECK_EQ(s->cpicked[n0], 0u);
      CHECK_EQ(s->cage[n0], 3u);
      CHECK_EQ(cnf_vgen_select(s, n0), 0u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vgen-subsumption-before-demodulation");
  {
    // Vampire tries forward subsumption before demodulation: the active
    // P(f(X)) deletes the conclusion P(f(a)), which f(X) = X would
    // otherwise rewrite to P(a) and keep.
    for (u8 on = 0u; on < 2u; on++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_discount(s, 1u);
      if (on) {
        cnf_set_vgen(s, 1u);
      }
      FolClause *rule = fol_clause_new(1);
      rule->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), v(0)), .sign = 0 };
      FolClause *pf = fol_clause_new(1);
      pf->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, v(0))), .sign = 0 };
      i32 rid = cnf_add_clause(s, rule);
      i32 pid = cnf_add_clause(s, pf);
      CHECK(rid >= 0 && pid >= 0);
      if (rid >= 0 && pid >= 0) {
        cnf_ueq_register(s, (u32)rid);
        s->cpicked[rid] = 1u;
        s->cpicked[pid] = 1u;
        cnf_idx_sub_insert(s, (u32)rid);
        cnf_idx_sub_insert(s, (u32)pid);
        FolClause *c = fol_clause_new(1);
        c->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
        u32 n0 = s->n;
        cnf_consider(s, c, FOL_INF_RESOLVE, (u32)pid, (u32)rid);
        CHECK_EQ(s->n, on ? n0 : n0 + 1u);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/extensionality-filter");
  {
    Term eq = pred2(FOL_LAB_EQ, v(0), v(1));
    Term other = pred2(FOL_LAB_EQ, k(L_a), k(L_b));
    Term lits[3] = {pred2(P_R, v(1), v(0)), eq, other};
    FolClause *c = ar_clause(3u, lits, (u8[]){1u, 0u, 0u});
    CHECK_EQ(cnf_vg_ext_pivot(c), -1);
    c->lits[2].sign = 1u;
    CHECK_EQ(cnf_vg_ext_pivot(c), -1);
    c->lits[2] = (FolLit){.atom = pred2(FOL_LAB_EQ, v(1), v(2))};
    CHECK_EQ(cnf_vg_ext_pivot(c), -1);
    c->lits[2].atom = pred1(P_Q, v(2));
    CHECK_EQ(cnf_vg_ext_pivot(c), 1);
    c->lits[1].sign = 1u;
    CHECK_EQ(cnf_vg_ext_pivot(c), -1);
    c->lits[1] = (FolLit){.atom = pred2(FOL_LAB_EQ, v(0), v(0))};
    CHECK_EQ(cnf_vg_ext_pivot(c), -1);
    fol_clause_free(c);
    c = ar_clause(1u, &eq, (u8[]){0u});
    CHECK_EQ(cnf_vg_ext_pivot(c), -1);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/extensionality-forward-backward");
  {
    for (u32 reverse = 0u; reverse < 2u; reverse++) {
      CnfState *s = lma_state(0u);
      cnf_set_select(s, CNF_SELECT_NEGATIVE);
      CnfVgen *vg = s->vgen;
      vg->er = 1u;
      Term rel = term_new_ctr(P_R, (Term[]){v(0), v(1), v(2)}, 3u);
      Term eq = pred2(FOL_LAB_EQ, v(0), v(1));
      Term neq = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), k(L_a));
      Term q = pred2(P_Q, v(0), v(2));
      FolClause *e = ar_clause(2u, (Term[]){rel, eq}, (u8[]){1u, 0u});
      FolClause *d = ar_clause(2u, (Term[]){neq, q}, (u8[]){1u, 0u});
      CHECK_EQ(cnf_add_active_axiom(s, reverse ? d : e), 0);
      CHECK_EQ(cnf_add_active_axiom(s, reverse ? e : d), 1);
      CHECK_EQ(vg->nsel[reverse], 1u);
      CHECK_EQ(vg->ord[reverse][0], 0u);
      s->sos_on = 1u;
      fol_extensionality(s, 1u);
      CHECK_EQ(vg->n_pend, 0u);
      s->sos_on = 0u;
      fol_extensionality(s, 1u);
      CHECK_EQ(vg->n_pend, 2u);
      u32 orientations = 0u;
      for (u32 i = 0; i < vg->n_pend; i++) {
        CnfVgNew *r = &vg->pend[i];
        CHECK_EQ(r->rule, FOL_INF_RESOLVE);
        CHECK_EQ(r->pa, reverse);
        CHECK_EQ(r->pb, 1u - reverse);
        CHECK_EQ(r->c->n_lits, 2u);
        CHECK_EQ(r->c->lits[0].sign, 1u);
        CHECK_EQ(r->c->lits[1].sign, 0u);
        u32 at = r->at;
        Term p = at == CNF_VG_UNPACKED ? r->c->lits[0].atom : cnf_vg_unpack(vg, &at);
        Term b = at == CNF_VG_UNPACKED ? r->c->lits[1].atom : cnf_vg_unpack(vg, &at);
        CHECK_EQ(term_ext(p), P_R);
        CHECK_EQ(term_ext(b), P_Q);
        u32 side = term_ext(term_ctr_at(p, 0u)) == L_f ? 0u : 1u;
        orientations |= 1u << side;
        Term t = term_ctr_at(p, side);
        CHECK_EQ(term_ext(t), L_f);
        CHECK_EQ(term_ext(term_ctr_at(p, 1u - side)), L_a);
        CHECK_EQ(term_ctr_at(t, 0u), term_ctr_at(b, 0u));
        CHECK(term_ctr_at(p, 2u) != term_ctr_at(b, 1u));
      }
      CHECK_EQ(orientations, 3u);
      cnf_retire(s, 0u);
      fol_extensionality(s, 1u);
      CHECK_EQ(vg->n_pend, 2u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/extensionality-typed");
  {
    fol_set_tyeq_range(7u, 9u);
    CnfState *s = lma_state(0u);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    CnfVgen *vg = s->vgen;
    vg->er = 1u;
    Term var_eq = pred2(7u, v(0), v(1));
    Term other = pred2(8u, pred1(L_f, v(0)), pred1(L_f, v(1)));
    FolClause *e = ar_clause(2u, (Term[]){other, var_eq}, (u8[]){1u, 0u});
    CHECK_EQ(cnf_vg_ext_pivot(e), 1);
    CHECK_EQ(cnf_add_active_axiom(s, e), 0);
    for (u32 sort = 8u; sort >= 7u; sort--) {
      Term neq = pred2(sort, k(L_a), k(L_b));
      i32 id = cnf_add_active_axiom(s, ar_clause(1u, &neq, (u8[]){1u}));
      CHECK_EQ(id, (i32)(9u - sort));
      fol_extensionality(s, (u32)id);
      CHECK_EQ(vg->n_pend, sort == 7u ? 2u : 0u);
    }
    cnf_retire(s, 1u);
    fol_extensionality(s, 0u);
    CHECK_EQ(vg->n_pend, 4u);
    cnf_retire(s, 2u);
    fol_extensionality(s, 0u);
    CHECK_EQ(vg->n_pend, 4u);
    cnf_free(s);
    fol_set_tyeq_range(0u, 0u);
  }

  TEST_BEGIN("fol/extensionality-without-superposition");
  {
    CnfState *s = lma_state(0u);
    cnf_set_vq(s, 0u);
    cnf_set_sup(s, 0u);
    s->vgen->er = 1u;
    Term neq = pred2(FOL_LAB_EQ, k(L_a), k(L_b));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &neq, (u8[]){1u})), 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK(s->vgen->gen);
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vgen-partial-redundancy");
  {
    // Vampire's prc=on: the given ~p(X0) | q(X0) resolves first with the
    // unit p(Y), which records the instance X0 -> Y of the given; the
    // resolution with p(a), an instance of it, is then skipped.
    u64 made[2];
    for (u8 prc = 0u; prc <= 1u; prc++) {
      CnfState *s = cnf_init(64);
      cnf_set_vgen(s, 1u);
      cnf_set_select(s, CNF_SELECT_NEGATIVE);
      s->vgen->prc = prc;
      FolClause *py = fol_clause_new(1);
      py->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
      CHECK_EQ(cnf_add_active_axiom(s, py), 0);
      FolClause *pa = fol_clause_new(1);
      pa->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      CHECK_EQ(cnf_add_active_axiom(s, pa), 1);
      FolClause *g = fol_clause_new(2);
      g->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
      g->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
      CHECK_EQ(cnf_add_clause(s, g), 2);
      CHECK_EQ(cnf_step(s), ATP_RUNNING);
      made[prc] = s->vgen->cidx;
      cnf_free(s);
    }
    CHECK_EQ(made[0], made[1] + 1u);
  }

  TEST_BEGIN("fol/discount-pop-demod-and-fixpoint-fsr");
  {
    // Fixpoint FSR: active P(a) and Q(a) shorten (~P(a) | ~Q(a) | R(a)) to R(a)
    // in one cnf_step without bouncing back to passive.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_discount(s, 1u);
    cnf_set_fsr(s, 1u);
    FolClause *pa = fol_clause_new(1);
    pa->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *qa = fol_clause_new(1);
    qa->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolClause *nr = fol_clause_new(1);
    nr->lits[0] = (FolLit){ .atom = pred1(P_R, k(L_a)), .sign = 1 };
    FolClause *c = fol_clause_new(3);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    c->lits[2] = (FolLit){ .atom = pred1(P_R, k(L_a)), .sign = 0 };
    cnf_add_clause(s, pa);
    cnf_add_clause(s, qa);
    cnf_add_clause(s, nr);
    cnf_add_clause(s, c);
    CHECK(cnf_run(s) == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/unfold-function-definitions");
  {
    // Def: f(X) = g(g(X)) (heavier RHS so KBO orients backwards!)
    // Fact: ~P(f(a)), P(g(g(a))) -> unfolding f eliminates f and closes immediately.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_retain_dead(s);
    u32 L_g = 15u;
    FolClause *def = fol_clause_new(1);
    def->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), pred1(L_g, pred1(L_g, v(0)))), .sign = 0 };
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_g, pred1(L_g, k(L_a)))), .sign = 0 };
    cnf_add_clause(s, def);
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    u32 n_unf = cnf_unfold_definitions(s);
    CHECK(n_unf >= 1u);
    CHECK(s->clauses[0] == NULL); // pure definition retired (kept in corpse)
    CHECK(cnf_run(s) == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/backward-subsumption-unit-only");
  {
    // Both P(X) and P(X) | Q(X) subsume P(a) | Q(a). Reverse the
    // resolution setting to check that it independently shortens the
    // opposite target ~P(a) | Q(a) when its index is available.
    for (u8 indexed = 0u; indexed <= 1u; indexed++) {
      for (u8 unit = 0u; unit <= 1u; unit++) {
        for (u32 width = 1u; width <= 2u; width++) {
          CnfState *s = cnf_init(16);
          cnf_set_avatar(s, 0u);
          cnf_set_retain_dead(s);
          if (!indexed) {
            cnf_idx_disable(s);
          }
          s->bs_off = 0u;
          s->bs_unit = unit;
          cnf_set_bsr(s, unit ? CNF_BSR_ON : CNF_BSR_UNIT_ONLY);
          Term a = k(L_a), x = v(0u);
          Term target[] = {pred1(P_P, a), pred1(P_Q, a)};
          FolClause *same = ar_clause(2u, target, (u8[]){0u, 0u});
          FolClause *opposite = ar_clause(2u, target, (u8[]){1u, 0u});
          FolClause *side = ar_clause(width, (Term[]){pred1(P_P, x), pred1(P_Q, x)},
                                      (u8[]){0u, 0u});
          CHECK_EQ(cnf_add_active_axiom(s, same), 0);
          CHECK_EQ(cnf_add_active_axiom(s, opposite), 1);
          CHECK_EQ(cnf_add_clause(s, side), 2);
          cnf_backward_subsume(s, 2u);
          u8 removed = !unit || width == 1u;
          CHECK_EQ(s->clauses[0] == NULL, removed);
          CHECK_EQ(s->cret_by[0], removed ? 2u : FOL_NO_PARENT);
          CHECK_EQ(s->cret_by[1], FOL_NO_PARENT);
          CHECK(cnf_clause_at(s, 0u) == same);
          CHECK(s->clauses[1] == opposite && s->clauses[2] == side);
          CHECK_EQ(s->n, 3u);
          if (s->idx_on) {
            cnf_backward_subresolve(s, 2u);
            u8 shortened = unit || width == 1u;
            CHECK_EQ(s->clauses[1] == NULL, shortened);
            CHECK_EQ(s->n, 3u + shortened);
            if (s->n == 4u) {
              const FolClause *d = s->clauses[3];
              CHECK(d != NULL && d->n_lits == 1u && !d->lits[0].sign &&
                    teq(d->lits[0].atom, target[1]));
              CHECK_EQ(s->trace[3].rule, FOL_INF_RESOLVE);
              CHECK_EQ(s->trace[3].parent_a, 2u);
              CHECK_EQ(s->trace[3].parent_b, 1u);
            }
          }
          cnf_free(s);
        }
      }
    }
  }

  TEST_BEGIN("fol/backward-subsumption-unit-only-branch-refutation");
  {
    // The empty refutation still sweeps its branch, leaving unguarded
    // clauses alone even when ordinary simplifiers must be units.
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, NULL);
    s->bs_unit = 1u;
    u32 g = cnf_guard_alloc(s, 1u);
    Term pa = pred1(P_P, k(L_a));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &pa, (u8[]){0u})), 0);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &pa, (u8[]){1u})), 1);
    s->cassume[0] = cnf_aset_intern(s, &g, 1u);
    cnf_empty_derived(s, fol_clause_new(0u), FOL_INF_RESOLVE, 0u, 1u);
    CHECK_EQ(s->status, ATP_RUNNING);
    CHECK_EQ(s->n_refut, 1u);
    CHECK(s->clauses[0] == NULL && s->clauses[1] != NULL);
    CHECK_EQ(s->cret_by[0], 2u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/forward-subsumption-guarded-empty");
  {
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, NULL);
    u32 g[3];
    for (u32 j = 0u; j < 3u; j++) {
      g[j] = cnf_guard_alloc(s, 1u);
    }
    Term pa = pred1(P_P, k(L_a));
    Term qa = pred1(P_Q, k(L_a));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &pa, (u8[]){0u})), 0);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &pa, (u8[]){1u})), 1);
    s->cassume[0] = cnf_aset_intern(s, g + 1, 1u);
    s->cassume[1] = cnf_aset_intern(s, g + 2, 1u);
    cnf_empty_derived(s, fol_clause_new(0u), FOL_INF_RESOLVE, 0u, 1u);
    CHECK_EQ(s->status, ATP_RUNNING);
    CHECK_EQ(s->n_refut, 1u);
    CHECK_EQ(s->n_fsw, 0u);
    FolClause *q = ar_clause(1u, &qa, (u8[]){0u});
    u32 both = cnf_aset_intern(s, g + 1, 2u);
    u32 all  = cnf_aset_intern(s, g, 3u);
    for (u32 scan = 0u; scan < 2u; scan++) {
      CHECK_EQ(s->idx_on, !scan);
      CHECK(!cnf_is_subsumed(s, q, 0u));
      CHECK(!cnf_is_subsumed(s, q, s->cassume[0]));
      CHECK(!cnf_is_subsumed(s, q, s->cassume[1]));
      CHECK(cnf_is_subsumed(s, q, both));
      CHECK(cnf_is_subsumed(s, q, all));
      u32 witness = FOL_NO_PARENT;
      CHECK(!cnf_fsub_find(s, q, all, 0u, NULL, NULL, &witness));
      CHECK_EQ(witness, FOL_NO_PARENT);
      cnf_idx_disable(s);
    }
    fol_clause_free(q);
    cnf_free(s);
  }

  TEST_BEGIN("fol/backward-subresolve-fine-order");
  {
    // The later mixed target is seen on the first pass, before the
    // earlier negative-only target. Only its negative P(a) matches.
    CnfState *s = cnf_init(16);
    cnf_set_retain_dead(s);
    cnf_set_bsr(s, CNF_BSR_UNIT_ONLY);
    Term pa = pred1(P_P, k(L_a));
    Term pb = pred1(P_P, k(L_b));
    Term px = pred1(P_P, v(0));
    Term qa = pred1(P_Q, k(L_a));
    Term qb = pred1(P_Q, k(L_b));
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){pa, qa}, (u8[]){1u, 0u})), 0);
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){pb, pa}, (u8[]){0u, 1u})), 1);
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){pb, qb}, (u8[]){1u, 0u})), 2);
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){px, qb}, (u8[]){1u, 0u})), 3);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &pa, (u8[]){0u})), 4);
    cnf_backward_subresolve(s, 4u);
    CHECK_EQ(s->n, 7u);
    CHECK(s->clauses[0] == NULL && s->clauses[1] == NULL);
    CHECK(s->clauses[2] != NULL && s->clauses[3] != NULL);
    if (s->n == 7u) {
      CHECK_EQ(s->trace[5].parent_b, 1u);
      CHECK_EQ(s->trace[6].parent_b, 0u);
      CHECK(s->clauses[5] != NULL && kbo_eq(s->clauses[5]->lits[0].atom, pb));
      CHECK(s->clauses[6] != NULL && kbo_eq(s->clauses[6]->lits[0].atom, qa));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/backward-subresolve-swapped-equality");
  {
    CnfState *s = cnf_init(16);
    cnf_set_bsr(s, CNF_BSR_UNIT_ONLY);
    u32 saved = g_fol_eq_sym;
    g_fol_eq_sym = 1u;
    Term ab = pred2(FOL_LAB_EQ, k(L_a), k(L_b));
    Term ba = pred2(FOL_LAB_EQ, k(L_b), k(L_a));
    Term qa = pred1(P_Q, k(L_a));
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){ba, qa}, (u8[]){1u, 0u})), 0);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &ab, (u8[]){0u})), 1);
    cnf_backward_subresolve(s, 1u);
    CHECK_EQ(s->n, 3u);
    CHECK(s->clauses[0] == NULL);
    if (s->n == 3u) {
      CHECK_EQ(s->trace[2].parent_b, 0u);
      CHECK(s->clauses[2] != NULL && kbo_eq(s->clauses[2]->lits[0].atom, qa));
    }
    g_fol_eq_sym = saved;
    cnf_free(s);
  }

  TEST_BEGIN("fol/backward-subsumption-resolution-unit-only");
  // Both P(X) and P(X) | Q(X) can shorten ~P(a) | Q(a) to Q(a).
  // Only the former may simplify in unit_only mode.
  for (u8 discount = 0u; discount <= 1u; discount++) {
    for (u8 mode = 0u; mode <= 2u; mode++) {
      for (u32 width = 1u; width <= 2u; width++) {
        CnfState *s = cnf_init(16);
        cnf_set_retain_dead(s);
        cnf_set_discount(s, discount);
        cnf_set_bsr(s, mode);
        FolClause *target = fol_clause_new(2);
        target->lits[0] = (FolLit){.atom = pred1(P_P, k(L_a)), .sign = 1u};
        target->lits[1] = (FolLit){.atom = pred1(P_Q, k(L_a)), .sign = 0u};
        CHECK_EQ(cnf_add_active_axiom(s, target), 0);
        FolClause *side = fol_clause_new(width);
        side->lits[0] = (FolLit){.atom = pred1(P_P, v(0)), .sign = 0u};
        if (width == 2u) {
          side->lits[1] = (FolLit){.atom = pred1(P_Q, v(0)), .sign = 0u};
        }
        CHECK_EQ(cnf_add_clause(s, side), 1);
        cnf_backward_subresolve(s, 1u);
        u8 shortened = mode == 1u || (mode == 2u && width == 1u);
        CHECK_EQ(s->n, shortened ? 3u : 2u);
        CHECK_EQ(s->clauses[0] == NULL, shortened);
        if (s->n == 3u) {
          const FolClause *result = s->clauses[2];
          CHECK(result != NULL && result->n_lits == 1u && !result->lits[0].sign &&
                kbo_eq(result->lits[0].atom, pred1(P_Q, k(L_a))));
          CHECK_EQ(s->trace[2].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[2].parent_a, 1u);
          CHECK_EQ(s->trace[2].parent_b, 0u);
          CHECK(cnf_clause_at(s, 0u) == target);
        }
        cnf_free(s);
      }
    }
  }

  TEST_BEGIN("fol/backward-subsumption-resolution");
  {
    // Active clause (~P(a) | Q(a)) is shortened to Q(a) when P(a) arrives
    // under BSR, then resolves with ~Q(a) to close.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_retain_dead(s);
    cnf_set_bsr(s, 1u);
    FolClause *c0 = fol_clause_new(2);
    c0->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c0->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    cnf_add_clause(s, c0);
    cnf_add_clause(s, c1);
    cnf_add_clause(s, c2);
    CHECK(cnf_run(s) == ATP_PROVED);
    u32 eid = ~0u;
    for (u32 i = 0; i < s->n; i++) {
      if (s->clauses[i] != NULL && s->clauses[i]->n_lits == 0u) {
        eid = i;
        break;
      }
    }
    CHECK(eid != ~0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/urr-empty-only-forward-and-backward");
  {
    // Resolve ~P(X) | Q(X) with P(a), then ~Q(a) or ~Q(b). Use one
    // generation pass so a later selection of Q(a) cannot mask a leak.
    for (u8 backward = 0u; backward <= 1u; backward++) {
      for (u8 match = 0u; match <= 1u; match++) {
        CnfState *s = cnf_init(32);
        s->idx_on = 1u;
        cnf_set_avatar(s, 0u);
        cnf_set_urr(s, 1u);
        cnf_set_no_br(s, 1u);
        cnf_set_retain_dead(s);
        FolClause *base = fol_clause_new(2u);
        base->lits[0] = (FolLit){pred1(P_P, v(0)), 1u};
        base->lits[1] = (FolLit){pred1(P_Q, v(0)), 0u};
        FolClause *left = fol_clause_new(1u);
        left->lits[0] = (FolLit){pred1(P_P, k(L_a)), 0u};
        FolClause *right = fol_clause_new(1u);
        right->lits[0] = (FolLit){pred1(P_Q, k(match ? L_a : L_b)), 1u};
        CHECK_EQ(cnf_add_active_axiom(s, backward ? base : left), 0);
        CHECK_EQ(cnf_add_active_axiom(s, right), 1);
        CHECK_EQ(cnf_add_clause(s, backward ? left : base), 2);
        cnf_gen_urr(s, 2u);
        CHECK_EQ(s->status, match ? ATP_PROVED : ATP_RUNNING);
        CHECK_EQ(s->n, match ? 5u : 3u);
        if (match && s->n == 5u) {
          const FolClause *mid = cnf_clause_at(s, 3u);
          CHECK(s->cpicked[3] && s->clauses[3] == NULL);
          CHECK(mid != NULL && mid->n_lits == 1u && !mid->lits[0].sign &&
                kbo_eq(mid->lits[0].atom, pred1(P_Q, k(L_a))));
          CHECK_EQ(s->trace[3].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[3].parent_a, backward ? 0u : 2u);
          CHECK_EQ(s->trace[3].parent_b, backward ? 2u : 0u);
          CHECK(s->clauses[4] != NULL && s->clauses[4]->n_lits == 0u);
          CHECK_EQ(s->trace[4].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[4].parent_a, 3u);
          CHECK_EQ(s->trace[4].parent_b, 1u);
        }
        cnf_free(s);
      }
    }
  }

  TEST_BEGIN("fol/urr-first-unifier-avatar");
  {
    // Two simultaneously live assumptions P(a) and P(b) cover the model.
    // ~P(X) closes both branches in full, only the first in on and ec_only.
    for (u8 mode = 1u; mode <= 3u; mode++) {
      CnfState *s = cnf_init(64);
      s->idx_on = 1u;
      cnf_set_avatar(s, 1u);
      cnf_set_urr(s, mode);
      cnf_set_no_br(s, 1u);
      CHECK_EQ(s->urr_mode, mode);
      u32 guards[2];
      for (u32 i = 0u; i < 2u; i++) {
        guards[i] = cnf_guard_alloc(s, 1u);
        FolClause *unit = fol_clause_new(1u);
        unit->lits[0] = (FolLit){pred1(P_P, k(i ? L_b : L_a)), 0u};
        CHECK_EQ(cnf_add_active_axiom(s, unit), (i32)i);
        s->cassume[i] = cnf_aset_intern(s, &guards[i], 1u);
      }
      CHECK(cnf_sat_add(s, cnf_aset_intern(s, guards, 2u), 0u));
      FolClause *query = fol_clause_new(1u);
      query->lits[0] = (FolLit){pred1(P_P, v(0)), 1u};
      CHECK_EQ(cnf_add_clause(s, query), 2);
      cnf_gen_urr(s, 2u);
      CHECK_EQ(s->n_refut, mode == 2u ? 2u : 1u);
      CHECK_EQ(s->status, mode == 2u ? ATP_PROVED : ATP_RUNNING);
      for (u32 i = 0u; i < s->n_refut; i++) {
        FolTrace step = s->trace[s->refut_id[i]];
        CHECK_EQ(step.rule, FOL_INF_RESOLVE);
        CHECK_EQ(step.parent_a, 2u);
        CHECK_EQ(step.parent_b, i);
        CHECK_EQ(s->refut_mask[i], s->cassume[i]);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/urr-tagged-disequality");
  {
    enum { TAG_OK, TAG_OFF, TAG_USER, TAG_MISSING, TAG_WRONG, TAG_PARKED, TAG_BRANCH, TAG_CASES };
    for (u8 mode = 0u; mode < TAG_CASES; mode++) {
      CnfState *s = cnf_init(16);
      cnf_set_urr(s, 3u);
      cnf_set_fd(s, 2u);
      cnf_set_retain_dead(s);
      s->urr_tags = mode != TAG_OFF;
      s->sel_tags = malloc(sizeof *s->sel_tags);
      s->sel_tags[0] = mode == TAG_USER ? L_a : L_f;
      s->n_sel_tags = 1u;
      Term a = k(L_a), b = k(L_b);
      FolClause *left = fol_clause_new(1u);
      left->lits[0].atom = pred2(FOL_LAB_EQ, pred1(L_f, a), a);
      CHECK_EQ(cnf_add_active_axiom(s, left), 0);
      FolClause *right = fol_clause_new(1u);
      right->lits[0].atom = pred2(FOL_LAB_EQ, mode == TAG_WRONG ? a : b, pred1(L_f, b));
      CHECK_EQ(cnf_add_active_axiom(s, right), 1);
      if (mode == TAG_MISSING) {
        cnf_retire(s, 1u);
      } else if (mode == TAG_PARKED) {
        s->cstale[1] = 1u;
      } else if (mode == TAG_BRANCH) {
        cnf_set_avatar(s, 1u);
        u32 guard = cnf_guard_alloc(s, 0u);
        s->cassume[1] = cnf_aset_intern(s, &guard, 1u);
      }
      FolClause *neq = fol_clause_new(1u);
      neq->lits[0] = (FolLit){pred2(FOL_LAB_EQ, a, b), 1u};
      CHECK_EQ(cnf_add_active_axiom(s, neq), 2);
      FolClause *schema = fol_clause_new(2u);
      schema->lits[0].atom = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), pred1(L_f, v(1)));
      schema->lits[1].atom = pred2(P_R, v(0), v(1));
      CHECK_EQ(cnf_add_clause(s, schema), 3);
      cnf_gen_urr(s, 3u);
      CHECK_EQ(s->n, mode == TAG_OK ? 7u : 4u);
      if (s->n == 7u) {
        CHECK(s->corpse[4] && s->corpse[5] && !s->clauses[4] && !s->clauses[5]);
        CHECK_EQ(s->trace[4].rule, FOL_INF_PARAMOD);
        CHECK_EQ(s->trace[4].parent_a, 0u);
        CHECK_EQ(s->trace[4].parent_b, 2u);
        CHECK_EQ(s->trace[5].rule, FOL_INF_PARAMOD);
        CHECK_EQ(s->trace[5].parent_a, 1u);
        CHECK_EQ(s->trace[5].parent_b, 4u);
        CHECK_EQ(s->trace[6].rule, FOL_INF_RESOLVE);
        CHECK_EQ(s->trace[6].parent_a, 3u);
        CHECK_EQ(s->trace[6].parent_b, 5u);
        CHECK(s->clauses[6] && kbo_eq(s->clauses[6]->lits[0].atom, pred2(P_R, a, b)));
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vav-nonsplit-scratch");
  {
    CnfState *s = cnf_init(16);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:anc=known:acc=off");
    FolClause *key = fol_clause_new(1u);
    key->lits[0].atom = pred2(P_R, v(0), v(1));
    CHECK_EQ(cnf_add_clause(s, key), 0);
    FolClause *query = fol_clause_new(1u);
    Term atom = pred2(P_R, v(7), v(7));
    query->lits[0].atom = atom;
    for (u32 pass = 0u; pass < 2u; pass++) {
      if (pass) {
        cnf_guard_name(s, cnf_guard_alloc(s, 1u), 0u, cnf_comp_hash(key));
        CHECK_EQ(cnf_comp_hash(query), cnf_comp_hash(key));
      }
      u64 mark = HEAP_NEXT;
      CHECK_EQ(cnf_vav_nonsplit(s, query, FOL_INF_RESOLVE, 0u, 0u, 0u, -1), -2);
      CHECK_EQ(query->lits[0].atom, atom);
      CHECK_EQ(HEAP_NEXT, mark);
    }
    fol_clause_free(query);
    cnf_free(s);
  }

  TEST_BEGIN("fol/urr-tagged-branch");
  {
    enum { BR_SAME, BR_SUBSET, BR_EXTRA, BR_PARKED, BR_INACTIVE, BR_DISABLED, BR_PROOF_ONLY, BR_NAMED, BR_COUNT };
    for (u8 mode = 0u; mode < BR_COUNT; mode++) {
      CnfState *s = cnf_init(16);
      cnf_set_urr(s, 3u);
      cnf_set_fd(s, 2u);
      cnf_set_discount(s, 0u);
      cnf_set_avatar(s, 1u);
      cnf_set_retain_dead(s);
      if (mode == BR_NAMED) {
        cnf_set_vavatar(s, "1:anc=known:acc=off");
      }
      s->urr_tags = mode == BR_DISABLED ? 1u : 2u;
      s->sel_tags = malloc(sizeof *s->sel_tags);
      s->sel_tags[0] = L_f;
      s->n_sel_tags = 1u;
      u32 guards[2];
      guards[0] = cnf_guard_alloc(s, mode != BR_INACTIVE);
      guards[1] = cnf_guard_alloc(s, 1u);
      u32 first = cnf_aset_intern(s, guards, 1u);
      u32 both = cnf_aset_intern(s, guards, 2u);
      Term a = k(L_a), b = k(L_b);
      FolClause *schema = fol_clause_new(2u);
      schema->lits[0].atom = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), pred1(L_f, v(1)));
      schema->lits[1].atom = pred2(P_R, v(0), v(1));
      CHECK_EQ(cnf_add_active_axiom(s, schema), 0);
      FolClause *left = fol_clause_new(1u);
      left->lits[0].atom = pred2(FOL_LAB_EQ, pred1(L_f, a), a);
      CHECK_EQ(cnf_add_active_axiom(s, left), 1);
      FolClause *right = fol_clause_new(1u);
      right->lits[0].atom = pred2(FOL_LAB_EQ, pred1(L_f, b), b);
      CHECK_EQ(cnf_add_clause_traced(s, right, FOL_INF_RESOLVE, 0u, 1u), 2);
      s->cassume[2] = mode == BR_EXTRA ? both : first;
      s->cstale[2] = mode == BR_PARKED;
      if (mode == BR_PROOF_ONLY) {
        s->cpicked[2] = 1u;
      } else if (mode == BR_NAMED) {
        cnf_guard_name(s, guards[1], 2u, cnf_comp_hash(right));
        CHECK_EQ(cnf_vav_nonsplit(s, right, FOL_INF_RESOLVE, 0u, 1u, 0u, 2), 2);
        CHECK(s->cpicked[2] && (s->cindexed[2] & CNF_VAV_NONSPLIT));
        CHECK_EQ(s->n_split, 1u);
        CHECK_EQ(s->split_orig[0], 2u);
      }
      FolClause *neq = fol_clause_new(1u);
      neq->lits[0] = (FolLit){pred2(FOL_LAB_EQ, a, b), 1u};
      CHECK_EQ(cnf_add_clause_traced(s, neq, FOL_INF_RESOLVE, 0u, 1u), 3);
      s->cassume[3] = mode == BR_SUBSET ? both : first;
      u32 emits = 8u, tries = 32u;
      cnf_urr_follow(s, 2u, &emits, &tries);
      CHECK_EQ(s->n, mode == BR_SAME || mode == BR_SUBSET || mode == BR_NAMED ? 7u : 4u);
      if (s->n == 7u) {
        CHECK_EQ(s->trace[5].parent_a, 2u);
        CHECK_EQ(s->trace[5].parent_b, 4u);
        CHECK_EQ(s->trace[6].parent_a, 0u);
        CHECK_EQ(s->trace[6].parent_b, 5u);
        CHECK_EQ(s->cassume[6], s->cassume[3]);
        CHECK(s->clauses[6] && kbo_eq(s->clauses[6]->lits[0].atom, pred2(P_R, a, b)));
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/urr-branch-image");
  {
    enum { IMG_GOOD, IMG_OPEN, IMG_INACTIVE, IMG_OFF, IMG_EC, IMG_LIMIT, IMG_COUNT };
    for (u8 mode = 0u; mode < IMG_COUNT; mode++) {
      CnfState *s = cnf_init(16);
      cnf_set_urr(s, mode == IMG_EC ? 1u : 3u);
      cnf_set_fd(s, 2u);
      cnf_set_discount(s, 0u);
      cnf_set_avatar(s, 1u);
      cnf_set_retain_dead(s);
      s->urr_tags = mode == IMG_OFF ? 2u : 3u;
      s->sel_tags = malloc(sizeof *s->sel_tags);
      s->sel_tags[0] = 15u;
      s->n_sel_tags = 1u;
      u32 guards[2];
      guards[0] = cnf_guard_alloc(s, 1u);
      guards[1] = cnf_guard_alloc(s, mode != IMG_INACTIVE);
      FolClause *schema = fol_clause_new(2u);
      schema->lits[0] = (FolLit){pred1(P_P, v(0)), 1u};
      Term rhs = mode == IMG_OPEN ? v(1) : k(L_c);
      schema->lits[1].atom = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), rhs);
      CHECK_EQ(cnf_add_active_axiom(s, schema), 0);
      s->cassume[0] = cnf_aset_intern(s, guards, 1u);
      FolClause *fact = fol_clause_new(1u);
      fact->lits[0].atom = pred1(P_P, k(L_a));
      CHECK_EQ(cnf_add_clause_traced(s, fact, FOL_INF_RESOLVE, 0u, FOL_NO_PARENT), 1);
      s->cassume[1] = cnf_aset_intern(s, guards + 1, 1u);
      u32 emits = mode == IMG_LIMIT ? 0u : 1u, tries = 16u;
      cnf_urr_follow(s, 1u, &emits, &tries);
      CHECK_EQ(s->n, mode == IMG_GOOD ? 3u : 2u);
      if (s->n == 3u) {
        CHECK_EQ(emits, 0u);
        CHECK_EQ(s->trace[2].parent_a, 0u);
        CHECK_EQ(s->trace[2].parent_b, 1u);
        CHECK_EQ(s->cassume[2], cnf_aset_intern(s, guards, 2u));
        CHECK(kbo_eq(s->clauses[2]->lits[0].atom, pred2(FOL_LAB_EQ, pred1(L_f, k(L_a)), k(L_c))));
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/urr-retired-given");
  {
    CnfState *s = cnf_init(16);
    cnf_set_urr(s, 3u);
    cnf_set_retain_dead(s);
    FolClause *unit = fol_clause_new(1u);
    unit->lits[0] = (FolLit){pred1(P_P, k(L_a)), 1u};
    CHECK_EQ(cnf_add_clause(s, unit), 0);
    FolClause *base = fol_clause_new(2u);
    base->lits[0].atom = pred1(P_P, v(0));
    base->lits[1].atom = pred1(P_Q, v(0));
    cnf_retire(s, 0u);
    CnfUrrUnit side;
    u32 tries = 2u;
    FolClause *d = cnf_urr_resolve(s, base, 0u, unit, 0u, &side, &tries);
    CHECK(d && d->n_lits == 1u && kbo_eq(d->lits[0].atom, pred1(P_Q, k(L_a))));
    cnf_urr_release(&side);
    fol_clause_free(d);
    fol_clause_free(base);
    cnf_free(s);
  }

  TEST_BEGIN("fol/urr-first-unifier-nonground");
  {
    // R(a,b) fails to unify. R(a,a) and R(b,b) both match ~R(X,X).
    // If Q(X) survives, both results matter even though X is the only variable.
    for (u8 mode = 2u; mode <= 3u; mode++) {
      for (u8 shared = 0u; shared <= 1u; shared++) {
        CnfState *s = cnf_init(64);
        cnf_set_urr(s, mode);
        for (u32 i = 0u; i < 3u; i++) {
          FolClause *unit = fol_clause_new(1u);
          unit->lits[0] = (FolLit){pred2(P_R, k(i == 2u ? L_b : L_a), k(i == 1u ? L_a : L_b)), 0u};
          CHECK_EQ(cnf_add_active_axiom(s, unit), (i32)i);
        }
        FolClause *base = fol_clause_new(2u);
        base->lits[0] = (FolLit){pred2(P_R, v(0), v(0)), 1u};
        base->lits[1] = (FolLit){pred1(P_Q, shared ? v(0) : k(L_c)), 0u};
        CHECK_EQ(cnf_add_clause(s, base), 3);
        FolClause *chain[CNF_URR_MAX_LITS + 2u] = {base};
        CnfUrrUnit units[CNF_URR_MAX_LITS + 2u];
        u32 emits = 8u, tries = 8u;
        CHECK_EQ(cnf_urr_dfs(s, 3u, chain, units, 0u, 0u, ~0u, 0u, &emits, &tries), 0u);
        u32 expected = mode == 3u && !shared ? 1u : 2u;
        CHECK_EQ(8u - emits, expected);
        CHECK_EQ(8u - tries, expected + 1u);
        cnf_free(s);
      }
    }
  }

  TEST_BEGIN("fol/shared-signature");
  {
    CnfState *s = cnf_init(16);
    Term shared = v(7);
    for (u32 i = 0u; i < 13u; i++) {
      shared = pred2(15u, shared, shared);
    }
    FolLit lits[] = {{pred2(P_R, shared, pred1(L_f, shared)), 1u}, {pred1(P_P, shared), 0u}};
    FolClause c = {lits, 2u};
    CnfClauseSig ordinary, memo;
    cnf_clause_sig(s, &c, &ordinary);
    u64 mask = 0u;
    u32 weight = c.n_lits;
    for (u32 j = 0u; j < c.n_lits; j++) {
      weight += cnf_term_sig_d(lits[j].atom, 0u, &mask);
    }
    CHECK_EQ(ordinary.weight, weight);
    CHECK_EQ(ordinary.funmask, mask);
    CHECK_EQ(ordinary.nvars, fol_clause_nvars(&c));
    s->proxy_only = 1u;
    cnf_clause_sig(s, &c, &memo);
    CHECK_EQ(memo.weight, ordinary.weight);
    CHECK_EQ(memo.funmask, ordinary.funmask);
    CHECK_EQ(memo.nvars, fol_clause_nvars(&c));
    for (u32 i = 13u; i < 29u; i++) {
      shared = pred2(15u, shared, shared);
    }
    lits[0].atom = pred1(P_P, shared);
    c.n_lits = 1u;
    cnf_clause_sig(s, &c, &memo);
    s->proxy_only = 0u;
    cnf_clause_sig(s, &c, &ordinary);
    CHECK_EQ(ordinary.weight, (1u << 30u) + 1u);
    CHECK_EQ(ordinary.nvars, 8u);
    CHECK_EQ(ordinary.funmask, memo.funmask);
    CHECK_EQ(memo.weight, (1u << 30u) + 1u);
    CHECK_EQ(memo.nvars, 8u);
    for (u32 i = 0u; i < CNF_TERM_MAX_DEPTH; i++) {
      shared = pred1(L_f, shared);
    }
    lits[0].atom = pred1(P_P, shared);
    cnf_clause_sig(s, &c, &ordinary);
    s->proxy_only = 1u;
    cnf_clause_sig(s, &c, &memo);
    CHECK_EQ(memo.weight, CNF_TERM_MAX_DEPTH + 2u);
    CHECK_EQ(ordinary.nvars, 8u);
    CHECK_EQ(ordinary.weight, memo.weight);
    CHECK_EQ(memo.funmask, ~0ull);
    CHECK_EQ(memo.nvars, 8u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/reject-oversized-variable-before-renaming");
  for (u8 proxy = 0u; proxy <= 1u; proxy++) {
    CnfState *s = cnf_init(16);
    s->proxy_only = proxy;
    FolLit lit = {pred1(P_P, v(FOL_MAX_VAR)), 0u};
    FolClause c = {&lit, 1u};
    CHECK(cnf_add_clause_traced(s, &c, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT) < 0);
    CHECK_EQ(s->n, 0u);
    CHECK_EQ(s->status, ATP_ABORTED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/boundary-variable-in-a-deep-term");
  {
    FolLoss saved_loss = g_fol_loss;
    CnfState *s = cnf_init(16);
    Term t = v(FOL_MAX_VAR - 1u);
    for (u32 j = 0u; j < CNF_TERM_MAX_DEPTH; j++) {
      t = pred1(L_f, t);
    }
    FolClause *c = ar_clause(1u, &t, (u8[]){0u});
    CHECK_EQ(cnf_add_clause_traced(s, c, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT), 0);
    CHECK_EQ(s->cnvars[0], FOL_MAX_VAR);
    CHECK_EQ(s->status, ATP_RUNNING);
    CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_VARS], saved_loss.by_reason[FOL_LOST_VARS] + 1u);
    cnf_free(s);
    g_fol_loss = saved_loss;
  }

  TEST_BEGIN("fol/check-deadline-inside-variable-scan");
  for (u8 proxy = 0u; proxy <= 1u; proxy++) {
    CnfState *s = cnf_init(16);
    s->proxy_only = proxy;
    Term t = v(5);
    for (u32 i = 0u; i < 8300u; i++) {
      t = pred1(L_f, t);
    }
    FolLit lit = {pred1(P_P, t), 0u};
    FolClause c = {&lit, 1u};
    g_cnf_wall_deadline_us = 1u;
    CHECK(cnf_add_clause_traced(s, &c, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT) < 0);
    CHECK_EQ(g_cnf_late, 1u);
    CHECK_EQ(s->n, 0u);
    CHECK_EQ(s->status, ATP_ABORTED);
    cnf_set_wall_deadline(0.0);
    CHECK_EQ(g_cnf_late, 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/urr-one-generation-with-binary-replay");
  {
    for (u8 vq = 0u; vq <= 2u; vq++) {
      for (u32 oldest = 0u; oldest < 4u; oldest++) {
        CnfState *s = cnf_init(64);
        cnf_set_vq(s, vq);
        cnf_set_urr(s, 3u);
        CnfSqCfg thsq = {.on = 1u, .ncut = 1u, .cut = {16.0f}};
        CHECK(cnf_set_passive_queues_theory(s, NULL, NULL, NULL, &thsq, NULL, 64u, 0u));
        const u32 symbols[] = {P_P, P_Q, P_R};
        FolClause *base = fol_clause_new(4u);
        for (u32 i = 0u; i < 3u; i++) {
          cnf_set_input_age(s, oldest == i ? 7u : 0u);
          FolClause *unit = fol_clause_new(1u);
          unit->lits[0] = (FolLit){pred1(symbols[i], k(L_a)), 0u};
          CHECK_EQ(cnf_add_active_axiom(s, unit), (i32)i);
          base->lits[i] = (FolLit){pred1(symbols[i], v(0)), 1u};
        }
        cnf_set_input_age(s, oldest == 3u ? 7u : 0u);
        base->lits[3] = (FolLit){pred1(4u, v(0)), 0u};
        CHECK_EQ(cnf_add_clause(s, base), 3);
        FolClause *chain[CNF_URR_MAX_LITS + 2u] = {base};
        CnfUrrUnit units[CNF_URR_MAX_LITS + 2u];
        u32 emits = 8u, tries = 8u;
        CHECK_EQ(cnf_urr_dfs(s, 3u, chain, units, 0u, 0u, ~0u, 0u, &emits, &tries), 0u);
        CHECK_EQ(s->n, 7u);
        if (s->n == 7u) {
          u32 age = s->cage[3u];
          for (u32 i = 4u; i <= 6u; i++) {
            CHECK_EQ(s->trace[i].rule, FOL_INF_RESOLVE);
            CHECK_EQ(s->trace[i].parent_a, i - 1u);
            u32 uid = s->trace[i].parent_b;
            CHECK(uid < 3u);
            age = age > s->cage[uid] ? age : s->cage[uid];
            age += !vq || i == 6u;
            CHECK_EQ(s->cage[i], age);
            CHECK(cnf_sq_feature(s, CNF_SQ_THEORY, i) == -(double)(i - 2u));
          }
          CHECK(!vq || s->cage[6u] == 8u);
        }
        cnf_free(s);
      }
    }
  }

  TEST_BEGIN("fol/unit-resulting-resolution-full-and-ec-only");
  {
    // (~P(X) | ~Q(X) | R(X)), P(a), Q(a), ~R(a).
    // Test both URR full (mode 2) and URR empty-clause-only (mode 1).
    for (u32 mode = 1u; mode <= 2u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_kbo(s, &skbo);
      cnf_set_retain_dead(s);
      cnf_set_select(s, CNF_SELECT_NEGATIVE);
      cnf_set_urr(s, mode);
      FolClause *c0 = fol_clause_new(3);
      c0->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 1 };
      c0->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 1 };
      c0->lits[2] = (FolLit){ .atom = pred1(P_R, v(0)), .sign = 0 };
      FolClause *c1 = fol_clause_new(1);
      c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      FolClause *c2 = fol_clause_new(1);
      c2->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
      FolClause *c3 = fol_clause_new(1);
      c3->lits[0] = (FolLit){ .atom = pred1(P_R, k(L_a)), .sign = 1 };
      cnf_add_clause(s, c0);
      cnf_add_clause(s, c1);
      cnf_add_clause(s, c2);
      cnf_add_clause(s, c3);
      CHECK(cnf_run(s) == ATP_PROVED);
      u32 eid = ~0u;
      for (u32 i = 0; i < s->n; i++) {
        if (s->clauses[i] != NULL && s->clauses[i]->n_lits == 0u) {
          eid = i;
          break;
        }
      }
      CHECK(eid != ~0u);
      CHECK(s->trace[eid].rule == FOL_INF_RESOLVE);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/destructive-equality-resolution");
  {
    // (X != f(Y) | P(X, Y)), ~P(f(a), a): DER collapses clause 0 to P(f(Y), Y)
    // immediately via traced FOL_INF_REFLEX and resolves to close.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_retain_dead(s);
    cnf_set_der(s, 1u);
    FolClause *c0 = fol_clause_new(2);
    c0->lits[0] = (FolLit){ .atom = pred2(0u, v(0), pred1(L_f, v(1))), .sign = 1 };
    c0->lits[1] = (FolLit){ .atom = pred2(P_P, v(0), v(1)), .sign = 0 };
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred2(P_P, pred1(L_f, k(L_a)), k(L_a)), .sign = 1 };
    cnf_add_clause(s, c0);
    cnf_add_clause(s, c1);
    CHECK(cnf_der_inputs(s) == 1u);
    CHECK(s->clauses[0] == NULL); // original retired
    CHECK(cnf_run(s) == ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/input-age");
  {
    // Vampire's sine_to_age gives an input clause its SInE level as its
    // age (cnf_set_input_age).  P(a), Q(b), P(c) weigh the same, so under
    // Vampire's passive container both queues order them by age: P(c)
    // (age 0, the default restored) first, then Q(b) (1), then P(a) (3).
    CnfState *s = cnf_init(16);
    cnf_set_vq(s, 1u);
    FolClause *pa = fol_clause_new(1);
    pa->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    FolClause *qb = fol_clause_new(1);
    qb->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *rc = fol_clause_new(1);
    rc->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_c)), .sign = 0 };
    cnf_set_input_age(s, 3u);
    i32 pid = cnf_add_clause(s, pa);
    cnf_set_input_age(s, 1u);
    i32 qid = cnf_add_clause(s, qb);
    cnf_set_input_age(s, 0u);
    i32 rid = cnf_add_clause(s, rc);
    CHECK_EQ(s->cage[pid], 3u);
    CHECK_EQ(s->cage[qid], 1u);
    CHECK_EQ(s->cage[rid], 0u);
    cnf_step(s);
    CHECK(s->cpicked[rid] && !s->cpicked[qid] && !s->cpicked[pid]);
    cnf_step(s);
    CHECK(s->cpicked[qid] && !s->cpicked[pid]);
    cnf_free(s);
  }

  TEST_BEGIN("fol/reverse-polarity-selection");
  {
    // On (P(a) | ~Q(a) | a != b):
    //   normal CNF_SELECT_NEGATIVE selects ~Q(a) (idx 1)
    //   reverse-polarity CNF_SELECT_NEGATIVE flips non-eq signs so P(a) (idx 0)
    //   looks negative and is selected, while a != b keeps its negative sign.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    FolClause *c = fol_clause_new(3);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    c->lits[2] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_b)), .sign = 1 };
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], 1u);
    cnf_set_rev_pol(s, 1u);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], 0u);
    // Negative equality keeps its true sign under reverse polarity.
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_elig_ensure(s, (u32)id);
    CHECK_EQ(s->csel[id], 2u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/restrict-nongoal-coefficient");
  {
    CnfState *s = cnf_init(64);
    cnf_set_vq(s, 2u);
    cnf_set_nwc100(s, 50u);
    FolClause *input = fol_clause_new(1u);
    input->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1u};
    CHECK(cnf_nwc_init(s, 256u));
    cnf_nwc_mark(s, input);
    i32 g = cnf_add_clause_goal(s, input, 1u);
    CHECK(g >= 0);
    CHECK_EQ(s->cpri[g], 30u);
    FolClause *gone = fol_clause_new(1u);
    gone->lits[0] = (FolLit){.atom = pred1(P_P, k(L_b)), .sign = 1u};
    i32 h = cnf_add_clause_goal(s, gone, 1u);
    CHECK(h >= 0);
    CHECK_EQ(s->cpri[h], 10u);
    CHECK_EQ(s->cgoal[h], 1u);
    FolClause *retained = fol_clause_new(1u);
    retained->lits[0] = (FolLit){.atom = pred1(P_Q, pred1(L_f, k(L_b))), .sign = 1u};
    CHECK_EQ(cnf_pri_key(s, retained, 4u, 1u), 30u);
    CHECK_EQ(cnf_pri_key(s, retained, 4u, 0u), 15u);
    retained->lits[0].atom = pred1(P_Q, k(L_a));
    CHECK_EQ(cnf_pri_key(s, retained, 3u, 1u), 20u);
    CHECK_EQ(cnf_pri_key(s, retained, 3u, 2u), 10u);
    fol_clause_free(retained);
    cnf_free(s);
  }

  TEST_BEGIN("fol/non-goal-hundredths");
  {
    // At 0.68 a 13-symbol axiom beats a 9-symbol goal. At 0.7 it loses.
    for (u32 j = 0u; j < 2u; j++) {
      CnfState *s = cnf_init(64);
      cnf_set_vq(s, 2u);
      cnf_set_awr(s, 0u, 1u);
      if (j == 0u) {
        cnf_set_nwc100(s, 68u);
      } else {
        cnf_set_nwc10(s, 7u);
      }
      Term a = k(L_a), b = k(L_b);
      for (u32 k = 0u; k < 11u; k++) {
        a = pred1(L_f, a);
        if (k < 7u) {
          b = pred1(L_f, b);
        }
      }
      FolClause *ax = fol_clause_new(1), *gl = fol_clause_new(1);
      ax->lits[0] = (FolLit){.atom = pred1(P_P, a), .sign = 0};
      gl->lits[0] = (FolLit){.atom = pred1(P_Q, b), .sign = 1};
      i32 ia = cnf_add_clause(s, ax);
      i32 ig = cnf_add_clause_goal(s, gl, 1u);
      CHECK(ia >= 0 && ig >= 0);
      CHECK_EQ(s->cpri[ia], j ? 91u : 884u);
      CHECK_EQ(s->cpri[ig], j ? 90u : 900u);
      CHECK_EQ(cnf_pq_pop(s), (u32)(j ? ig : ia));
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/age-depth-queue-and-nwc");
  {
    // Heavy input axiom added BEFORE light input goal:
    // With age_depth=1 and awr=1:0 (pure age lane), both have depth 0,
    // so the light goal pops BEFORE the heavy axiom.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_nwc10(s, 20u); // 2.0x non-goal priority
    cnf_set_age_depth(s, 1u);
    cnf_set_awr(s, 1u, 0u);
    FolClause *heavy = fol_clause_new(2);
    heavy->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, pred1(L_f, k(L_a)))), .sign = 0 };
    heavy->lits[1] = (FolLit){ .atom = pred1(P_Q, pred1(L_f, k(L_a))), .sign = 0 };
    FolClause *light = fol_clause_new(1);
    light->lits[0] = (FolLit){ .atom = pred1(P_R, k(L_a)), .sign = 1 };
    i32 h_id = cnf_add_clause(s, heavy);
    i32 l_id = cnf_add_clause_goal(s, light, 1u);
    CHECK(h_id == 0 && l_id == 1);
    CHECK_EQ(s->cage[0], 0u);
    CHECK_EQ(s->cage[1], 0u);
    CHECK(s->cpri[0] == s->cweight[0] * 2u);
    CHECK(s->cpri[1] == s->cweight[1]);
    CHECK_EQ(cnf_step(s), ATP_RUNNING);
    // Light goal (id 1) must have activated first, not heavy axiom (id 0).
    CHECK_EQ(s->n_active, 1u);
    CHECK_EQ(s->active[0], 1u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/demod-preordered-and-off");
  {
    // Unorientable commutativity f(X, Y) = f(Y, X):
    //   mode 0 (all):        side 0 only, as it is its own variant swapped (dirs == 1)
    //   mode 1 (preordered): registers neither direction (dirs == 0)
    //   mode 2 (off):        registers neither direction (dirs == 0)
    // Oriented equation f(X, a) = X:
    //   mode 1 (preordered): registers side 0 -> side 1 (dirs == 1)
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    Term comm = pred2(0u, pred2(L_f, v(0), v(1)), pred2(L_f, v(1), v(0)));
    Term orient = pred2(0u, pred2(L_f, v(0), k(L_a)), v(0));
    CHECK_EQ(cnf_ueq_dirs_mode(s, comm, 0u), 1u);
    CHECK_EQ(cnf_ueq_dirs_mode(s, comm, 1u), 0u);
    CHECK_EQ(cnf_ueq_dirs_mode(s, comm, 2u), 0u);
    CHECK_EQ(cnf_ueq_dirs_mode(s, orient, 1u), 1u);
    CHECK_EQ(cnf_ueq_dirs_mode(s, orient, 2u), 0u);
    cnf_set_fd(s, 1u);
    cnf_set_bd(s, 2u);
    CHECK_EQ(s->fd_mode, 1u);
    CHECK_EQ(s->bd_mode, 2u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-saturation-completeness-and-guards");
  {
    // Satisfiable split problem: (P(a) | Q(b)) & (~P(a) | R(c)).
    // AVATAR splits both clauses and saturates a valid model branch;
    // cnf_saturation_complete must accept it, while refusing incomplete
    // modes (no_br, rev_pol, positive selection, n_sat_unknown).
    g_fol_loss = (FolLoss){0};   // the losses of earlier tests
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_avatar(s, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 0 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK(cnf_add_clause(s, c2) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK(s->n_split >= 1u);
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    s->no_br = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->no_br = 0u;
    s->rev_pol = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->rev_pol = 0u;
    s->n_sat_unknown = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->n_sat_unknown = 0u;
    s->vav_deleted = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->vav_queue = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    s->vav_mismatch = 1u;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->vav_mismatch = 0u;
    s->vav_queue = 0u;
    s->vav_deleted = 0u;
    s->cnf_select = CNF_SELECT_LARGEST;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    cnf_set_select(s, CNF_SELECT_VAMP_0);
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    for (u32 mode = 0u; mode < 2u; mode++) {
      cnf_set_select(s, mode ? CNF_SELECT_VAMP_4 : CNF_SELECT_VAMP_3);
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      cnf_set_rev_pol(s, 1u);
      CHECK_EQ(cnf_saturation_complete(s), 0u);
      cnf_set_vgen(s, 1u);
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      s->eq_seen = 1u;
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      s->eq_seen = 0u;
      cnf_set_vgen(s, 0u);
      cnf_set_rev_pol(s, 0u);
      cnf_set_vq(s, 1u);
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      s->eq_seen = 1u;
      CHECK_EQ(cnf_saturation_complete(s), 0u);
      s->eq_seen = 0u;
      cnf_set_vq(s, 0u);
    }
    s->cnf_select = CNF_SELECT_NONE;
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vq-container-keeps-saturation-claims");
  {
    // (P(a) | Q(b)) & (~P(a) | R(c)) saturates under Vampire's passive
    // container and generation order either way.  Vampire's literal
    // ordering, which mode 1 adds, answers too while no clause holds an
    // equality, except with the atoms of negative literals reversed.
    for (u32 mode = 1; mode <= 2u; mode++) {
      CnfState *s = cnf_init(256);
      cnf_set_kbo(s, &skbo);
      cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
      cnf_set_vq(s, (u8)mode);
      cnf_set_vgen(s, 1u);
      CHECK(s->vq_on == 1u && s->vq_lit == (mode == 1u));
      FolClause *c1 = fol_clause_new(2);
      c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
      FolClause *c2 = fol_clause_new(2);
      c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
      c2->lits[1] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 0 };
      CHECK(cnf_add_clause(s, c1) >= 0);
      CHECK(cnf_add_clause(s, c2) >= 0);
      CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      cnf_set_lcm(s, 1u);
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      cnf_set_lcm(s, 2u);
      CHECK_EQ(cnf_saturation_complete(s), mode == 2u);
      cnf_set_lcm(s, 0u);
      for (u32 sel = CNF_SELECT_NONE; sel <= CNF_SELECT_VAMP_1; sel++) {
        s->cnf_select = (CnfSelection)sel;
        u8 any = sel == CNF_SELECT_POSITIVE || sel == CNF_SELECT_LARGEST ||
                 sel == CNF_SELECT_LOOKAHEAD_1011 || sel == CNF_SELECT_VAMP_0 ||
                 sel == CNF_SELECT_NEG_EQ_LARGEST_ANY ||
                 (sel >= CNF_SELECT_VAMP_1002 && sel <= CNF_SELECT_VAMP_1010);
        CHECK_EQ(cnf_saturation_complete(s), !any);
      }
      cnf_free(s);
    }
    for (u32 mode = 1; mode <= 2u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_kbo(s, &skbo);
      cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
      cnf_set_vq(s, (u8)mode);
      cnf_set_sup(s, 1u);
      FolClause *eq = ar_clause(1u, (Term[]){pred2(0u, k(L_a), k(L_b))}, (u8[]){0u});
      CHECK(cnf_add_clause(s, eq) >= 0);
      CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
      CHECK(cnf_saturation_complete(s));
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/opt-in-clause-bounds");
  {
    FolLoss saved_loss = g_fol_loss;
    u32 saved_limit = g_fol_lit_limit;
    static const u32 widths[] = {64u, 66u, 255u, 256u};
    for (u32 arm = 0u; arm < 2u; arm++) {
      g_fol_lit_limit = arm == 0u ? FOL_WIDE_LITS : FOL_MAX_LITS;
      g_fol_loss = (FolLoss){0};
      u32 accepted = 0u;
      for (u32 i = 0u; i < (arm == 0u ? 2u : 4u); i++) {
        u32 width = widths[i];
        u32 left = width / 2u;
        FolClause *a = fol_clause_new(left + 1u);
        FolClause *b = fol_clause_new(width - left + 1u);
        CHECK(a != NULL && b != NULL);
        if (a == NULL || b == NULL) {
          fol_clause_free(a);
          fol_clause_free(b);
          continue;
        }
        a->lits[0] = (FolLit){.atom = k(300u), .sign = 0u};
        b->lits[0] = (FolLit){.atom = k(300u), .sign = 1u};
        for (u32 j = 0u; j < width; j++) {
          if (j < left) {
            a->lits[j + 1u] = (FolLit){.atom = k(301u + j), .sign = 0u};
          } else {
            b->lits[j - left + 1u] = (FolLit){.atom = k(301u + j), .sign = 0u};
          }
        }
        FolClause *r = fol_resolve(a, 0u, b, 0u);
        CHECK_EQ(r != NULL, width <= g_fol_lit_limit);
        if (r != NULL) {
          accepted++;
          CHECK_EQ(r->n_lits, width);
          if (width > 64u) {
            FolClause unit = {.n_lits = 1u, .lits = &r->lits[0]};
            CHECK_EQ(fol_subsumes(&unit, r), 1u);
            unit.lits = &r->lits[width - 1u];
            CHECK_EQ(fol_subsumes(&unit, r), 1u);
          }
        }
        fol_clause_free(r);
        fol_clause_free(a);
        fol_clause_free(b);
      }
      CHECK_EQ(accepted, arm == 0u ? 1u : 3u);
      CHECK_EQ(g_fol_loss.total, 1u);
      CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_LITS], 1u);
    }
    g_fol_lit_limit = saved_limit;
    g_fol_loss = (FolLoss){0};
    CnfState *s = cnf_init(10u);
    s->var_limit = FOL_RENAME_OFFSET;
    Term vars[FOL_RENAME_OFFSET + 1u];
    for (u32 i = 0u; i < FOL_RENAME_OFFSET + 1u; i++) {
      vars[i] = v(i);
    }
    for (u32 n = FOL_RENAME_OFFSET; n <= FOL_RENAME_OFFSET + 1u; n++) {
      FolClause *c = fol_clause_new(1u);
      c->lits[0] = (FolLit){.atom = term_new_ctr(P_P, vars, n), .sign = 0u};
      i32 id = cnf_add_clause(s, c);
      CHECK_EQ(id >= 0, n == FOL_RENAME_OFFSET);
      if (id < 0) {
        fol_clause_free(c);
      }
    }
    CHECK_EQ(s->n, 1u);
    CHECK_EQ(g_fol_loss.total, 1u);
    CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_VARS], 1u);
    cnf_free(s);
    g_fol_loss = saved_loss;
  }

  TEST_BEGIN("fol/wide-clauses");
  for (u32 sat = 0u; sat <= 1u; sat++) {
    // W(X0..X49) | Q(X1), ~W(Y0..Y49) | Q(Y0), then ~Q(a) (unsatisfiable)
    // or ~Q(a) | R(b,b) (satisfiable).  Every refutation resolves two
    // premises of 49 or 50 variables on W, renamed apart: past 64 binding
    // slots a variable never bound, the resolvent was never made, and the
    // set saturated with every wide clause lost (the SYN8xx and HWV057-1
    // modal and QBF translations, predicates of arity 40 to 114).
    enum { P_W = 4u, NW = 50u };
    g_fol_loss = (FolLoss){0};
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    Term xs[NW];
    for (u32 i = 0; i < NW; i++) {
      xs[i] = v(i);
    }
    FolClause *w = fol_clause_new(2);
    w->lits[0] = (FolLit){ .atom = term_new_ctr(P_W, xs, NW), .sign = 0 };
    w->lits[1] = (FolLit){ .atom = pred1(P_Q, v(1)), .sign = 0 };
    FolClause *r = fol_clause_new(2);
    r->lits[0] = (FolLit){ .atom = term_new_ctr(P_W, xs, NW), .sign = 1 };
    r->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
    FolClause *g = fol_clause_new(sat ? 2u : 1u);
    g->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
    if (sat) {
      g->lits[1] = (FolLit){ .atom = pred2(P_R, k(L_b), k(L_b)), .sign = 0 };
    }
    CHECK(cnf_add_clause(s, w) >= 0);
    CHECK(cnf_add_clause(s, r) >= 0);
    CHECK(cnf_add_clause(s, g) >= 0);
    CHECK_EQ(cnf_run(s), sat ? ATP_QUEUE_EMPTY : ATP_PROVED);
    CHECK_EQ(g_fol_loss.total, 0u);
    if (sat) {
      CHECK_EQ(cnf_saturation_complete(s), 1u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vgen-deep-terms-no-claim");
  for (u32 tc = 0; tc < 2u; tc++) {
    // tc 0: p(f^300(X)) | q(X), ~p(f^300(a)), ~q(a): unsatisfiable, and
    // f^300(a) is deeper than the generating indices take a key, so
    // Vampire's generation order never resolves the p literals.  tc 1:
    // ~q(X) | p(f^520(X)), q(a): in the resolvent X sits below the depth
    // at which the substitution walker follows a binding.  A walker that
    // stops leaves an inference out, or (tc 1) a variable in place of a,
    // so neither run may claim a saturation, nor keep p(f^520(Y))
    // (SYN986+1.004 of TPTP, terms 513 deep).
    g_fol_loss = (FolLoss){0};
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_vgen(s, 1u);
    u32 depth = tc ? 520u : 300u;
    Term fx = v(0), fa = k(L_a);
    for (u32 i = 0; i < depth; i++) {
      fx = pred1(L_f, fx);
      fa = pred1(L_f, fa);
    }
    if (tc == 0u) {
      FolClause *c1 = fol_clause_new(2);
      c1->lits[0] = (FolLit){ .atom = pred1(P_P, fx), .sign = 0 };
      c1->lits[1] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 0 };
      FolClause *c2 = fol_clause_new(1);
      c2->lits[0] = (FolLit){ .atom = pred1(P_P, fa), .sign = 1 };
      FolClause *c3 = fol_clause_new(1);
      c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 1 };
      CHECK(cnf_add_clause(s, c1) >= 0);
      CHECK(cnf_add_clause(s, c2) >= 0);
      CHECK(cnf_add_clause(s, c3) >= 0);
    } else {
      FolClause *c1 = fol_clause_new(2);
      c1->lits[0] = (FolLit){ .atom = pred1(P_Q, v(0)), .sign = 1 };
      c1->lits[1] = (FolLit){ .atom = pred1(P_P, fx), .sign = 0 };
      FolClause *c2 = fol_clause_new(1);
      c2->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
      CHECK(cnf_add_clause(s, c1) >= 0);
      CHECK(cnf_add_clause(s, c2) >= 0);
    }
    AtpStatus st = cnf_run(s);
    CHECK(st == ATP_PROVED || cnf_saturation_complete(s) == 0u);
    for (u32 i = 0; tc == 1u && i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || c->n_lits != 1u || term_ext(c->lits[0].atom) != P_P) {
        continue;
      }
      Term t = term_ctr_at(c->lits[0].atom, 0);
      while (term_tag(t) == TAG_CTR && term_ctr_n(t) == 1u) {
        t = term_ctr_at(t, 0);
      }
      CHECK(term_tag(t) != TAG_FVR);
    }
    cnf_free(s);
  }
  g_fol_loss = (FolLoss){0};

  TEST_BEGIN("fol/vgen-wide-terms");
  {
    // p(sk(X0..X69)) | ~q(X5), q(a), ~p(sk(X0..X4,b,X6..X69)): satisfiable.
    // Vampire's generation order resolves q(a) into the first clause; its
    // walkers held 64 arguments, and sk's 70 came out without the binding
    // X5 = a: p(sk(X0..X69)), which refutes the third clause (HWV082+1 of
    // TPTP, Skolem functions of 102 arguments).  The resolvent carries the
    // binding, the trees take the wide keys, and the set saturates.
    enum { NW = 70u };
    g_fol_loss = (FolLoss){0};
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_vgen(s, 1u);
    Term xs[NW];
    for (u32 i = 0; i < NW; i++) {
      xs[i] = v(i);
    }
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, term_new_ctr(L_d, xs, NW)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, v(5)), .sign = 1 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    xs[5] = k(L_b);
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_P, term_new_ctr(L_d, xs, NW)), .sign = 1 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK(cnf_add_clause(s, c2) >= 0);
    CHECK(cnf_add_clause(s, c3) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK_EQ(g_fol_loss.total, 0u);
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    u32 found = 0u;
    for (u32 i = 0; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || c->n_lits != 1u || term_ext(c->lits[0].atom) != P_P ||
          c->lits[0].sign != 0u) {
        continue;
      }
      CHECK(kbo_eq(term_ctr_at(term_ctr_at(c->lits[0].atom, 0), 5), k(L_a)));
      found++;
    }
    CHECK_EQ(found, 1u);
    cnf_free(s);
  }
  g_fol_loss = (FolLoss){0};

  TEST_BEGIN("fol/avatar-saturation-parked-redundant");
  {
    // A clause parked by another's conditional simplification is redundant
    // only when that clause, or the end of its parking chain, is in the final
    // saturated set: live, activated, not parked, its assumptions true.  A
    // unit the AVATAR link hands to its component is never activated, and a
    // parking cycle leaves no clause in the set.
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_avatar(s, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 0 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK(cnf_add_clause(s, c2) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    u32 act[2];
    u32 na = 0u;
    for (u32 id = 0u; id < s->n && na < 2u; id++) {
      if (s->clauses[id] != NULL && (s->cindexed[id] & 2u) != 0u && !s->cstale[id] &&
          cnf_aset_all_true(s, s->cassume[id])) {
        act[na++] = id;
      }
    }
    CHECK_EQ(na, 2u);
    if (na == 2u) {
      CHECK(cnf_park_by(s, act[0], act[1]));
      CHECK_EQ(cnf_saturation_complete(s), 1u);
      s->cindexed[act[1]] &= (u8)~2u;
      CHECK_EQ(cnf_saturation_complete(s), 0u);
      s->cindexed[act[1]] |= 2u;
      CHECK(cnf_park_by(s, act[1], act[0]));
      CHECK_EQ(cnf_saturation_complete(s), 0u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-split-at-activation");
  {
    // With sac=1, splittable input clauses do NOT split at birth (n_split == 0),
    // and instead split when activated in cnf_step. Both unsatisfiable and
    // satisfiable problems must reach the exact right status.
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_avatar(s, 1u);
    cnf_set_sac(s, 1u);
    cnf_set_discount(s, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *c3 = fol_clause_new(1);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK(cnf_add_clause(s, c2) >= 0);
    CHECK(cnf_add_clause(s, c3) >= 0);
    CHECK_EQ(s->n_split, 0u);
    CHECK_EQ(s->n_guards, 0u);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    CHECK(s->n_split >= 1u);
    cnf_free(s);

    // Satisfiable under sac=1: saturates cleanly and cnf_saturation_complete == 1.
    CnfState *s2 = cnf_init(256);
    cnf_set_kbo(s2, &skbo);
    cnf_set_select(s2, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_avatar(s2, 1u);
    cnf_set_sac(s2, 1u);
    cnf_set_discount(s2, 1u);
    FolClause *d1 = fol_clause_new(2);
    d1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    d1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *d2 = fol_clause_new(2);
    d2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    d2->lits[1] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 0 };
    CHECK(cnf_add_clause(s2, d1) >= 0);
    CHECK(cnf_add_clause(s2, d2) >= 0);
    CHECK_EQ(s2->n_split, 0u);
    CHECK_EQ(cnf_run(s2), ATP_QUEUE_EMPTY);
    CHECK(s2->n_split >= 1u);
    CHECK_EQ(cnf_saturation_complete(s2), 1u);
    cnf_free(s2);
  }

  TEST_BEGIN("fol/vavatar-literal-polarity-advice");
  {
    // R(a,b) | ~Q(X) | ~P(a) names -1, +2, +3 in reverse order.
    // The negative non-ground component has its own positive SAT name.
    static const char *spec[] = {
      "1:aac=none:amm=off", "1:aac=none:amm=off:alpa=true",
      "1:aac=none:amm=off:alpa=false", "1:aac=none:amm=off:alpa=none"
    };
    for (u32 i = 0u; i < 4u; i++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, 0u);
      cnf_set_vavatar(s, "1:alpa=true");
      cnf_set_vavatar(s, spec[i]);
      CHECK_EQ(s->vav_alpa, i == 3u ? 0u : i);
      Term atoms[] = {pred2(P_R, k(L_a), k(L_b)), pred1(P_Q, v(0)), pred1(P_P, k(L_a))};
      CHECK(cnf_add_clause(s, ar_clause(3u, atoms, (u8[]){0, 1, 1})) >= 0);
      CHECK_EQ(s->vav_nvars, 3u);
      if (s->vav_nvars == 3u) {
        CHECK_EQ(s->vsat->polarity[0], i != 2u);
        CHECK_EQ(s->vsat->polarity[1], i != 1u);
        CHECK_EQ(s->vsat->polarity[2], i != 1u);
        CHECK_EQ(s->vsat->trail_n, 0u);
        cnf_vav_recompute(s);
        // MiniSat decides 1 then 3. With alpa=false this forces 2
        // true against the advice, and cancellation saves that phase.
        CHECK_EQ(s->vav_sel[1], i != 2u);
        CHECK_EQ(s->vav_sel[2], i == 1u || i == 2u);
        CHECK_EQ(s->vav_sel[4], i == 1u);
        CHECK_EQ(s->vsat->polarity[1], i == 0u || i == 3u);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vavatar-polarity-complement-reuse");
  {
    for (u32 aac = 0u; aac < 2u; aac++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, 0u);
      cnf_set_vavatar(s, aac ? "1:aac=ground:alpa=true" : "1:aac=none:alpa=true");
      Term p = pred1(P_P, k(L_a));
      for (u32 i = 0u; i < 3u; i++) {
        // Name P, then ~P, then P again. Only a fresh name advises.
        Term atoms[] = {pred1(P_Q, k(i == 0u ? L_a : i == 1u ? L_b : L_c)), p};
        CHECK(cnf_add_clause(s, ar_clause(2u, atoms, (u8[]){0, i == 1u})) >= 0);
        CHECK_EQ(s->vav_nvars, 2u + i);
        if (s->vav_nvars != 0u) {
          CHECK(s->vav_lvl[0] != ~0u);
          CHECK_EQ(s->vav_lvl[1] != ~0u, aac || i != 0u);
          CHECK_EQ(s->vsat->polarity[0], !aac && i != 0u);
        }
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vavatar-cleaves-what-does-not-split");
  g_fol_loss = (FolLoss){0};   // the losses of earlier tests
  {
    // p(X) | q(X) keeps its name to itself; p(X) and q(X) are tried alone,
    // and a refuted one goes for good.
    for (u32 amm = 0u; amm < 2u; amm++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, 0u);
      cnf_set_vavatar(s, amm ? "1:amm=on" : "1:amm=off");
      s->vav_cleave = 1u;
      Term both[] = {pred1(P_P, v(0)), pred1(P_Q, v(0))}, p = pred1(P_P, k(L_a));
      CHECK(cnf_add_clause(s, ar_clause(2u, both, (u8[]){0u, 0u})) >= 0);
      CHECK_EQ(s->vav_nvars, 2u);
      cnf_vav_recompute(s);
      CHECK(s->n_guards == 2u && s->model[0] && s->model[1]);
      CHECK(cnf_add_clause(s, ar_clause(1u, &p, (u8[]){1u})) >= 0);
      CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
      CHECK(!s->model[0] && s->model[1]);
      cnf_free(s);
    }
    u32 differ = 0u, sat = 0u, unsat = 0u, tried = 0u;
    for (u32 round = 0u; round < 400u; round++) {
      FolClause *c[7];
      for (u32 i = 0u; i < 7u; i++) {
        c[i] = rnd_clause(1u + rnd(3u), rnd(3u));
      }
      AtpStatus r[2];
      for (u32 on = 0u; on < 2u; on++) {
        g_fol_loss = (FolLoss){0};
        CnfState *s = cnf_init(100);
        cnf_set_kbo(s, &skbo);
        cnf_set_sup(s, 1u);
        cnf_set_vgen(s, round / 2u % 2u);
        cnf_set_avatar(s, 1u);
        cnf_set_sac(s, round % 2u);
        cnf_set_vavatar(s, "1");
        s->vav_cleave = on;
        for (u32 i = 0u; i < 7u; i++) {
          cnf_add_clause(s, cnf_clause_copy(c[i]));
        }
        r[on] = cnf_run(s);
        r[on] = r[on] == ATP_QUEUE_EMPTY && !cnf_saturation_complete(s) ? ATP_ABORTED : r[on];
        for (u32 l = 0u; l < 2u * s->vav_nvars; l++) {
          tried += s->vav_sticky[l];
        }
        cnf_free(s);
      }
      differ += (r[0] == ATP_PROVED && r[1] == ATP_QUEUE_EMPTY) || (r[0] == ATP_QUEUE_EMPTY && r[1] == ATP_PROVED);
      sat    += r[1] == ATP_QUEUE_EMPTY;
      unsat  += r[1] == ATP_PROVED;
      for (u32 i = 0u; i < 7u; i++) {
        fol_clause_free(c[i]);
      }
    }
    CHECK_EQ(differ, 0u);
    CHECK(sat > 5u);
    CHECK(unsat > 50u);
    CHECK(tried > 100u);
  }

  TEST_BEGIN("fol/an-atom-the-model-leaves-open");
  g_fol_loss = (FolLoss){0};   // the losses of earlier tests
  {
    // p(a) | q(b) needs one of its atoms.  The model says nothing about the
    // other, neither the atom nor its complement, and is still one.
    for (u32 form = 0u; form < 4u; form++) {
      CnfState *s = cnf_init(64);
      cnf_set_kbo(s, &skbo);
      cnf_set_sup(s, 1u);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, form & 1u);
      cnf_set_vgen(s, form >> 1u);
      cnf_set_vavatar(s, "1");
      Term both[] = {pred1(P_P, k(L_a)), pred1(P_Q, k(L_b))};
      CHECK(cnf_add_clause(s, ar_clause(2u, both, (u8[]){0u, 0u})) >= 0);
      CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
      u32 open = 0u;
      for (u32 e = 0u; e < s->n_split; e++) {
        open += !cnf_aset_any_true(s, s->split_pos[e]);
      }
      CHECK(open > 0u);
      CHECK(cnf_saturation_complete(s));
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/a-parked-clause-the-final-set-reduces");
  g_fol_loss = (FolLoss){0};   // the losses of earlier tests
  for (u32 form = 0u; form < 4u; form++) {
    // d(c) = a and p(a) make p(d(c)) | q(c) redundant, not r(a, d(c)) | q(c),
    // and p(X) | ~p(X) needs neither.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, form & 1u);
    cnf_set_vgen(s, form >> 1u);
    Term dc = pred1(L_d, k(L_c)), eq = pred2(FOL_LAB_EQ, dc, k(L_a)), pa = pred1(P_P, k(L_a));
    cnf_add_clause(s, ar_clause(1u, &eq, (u8[]){0u}));
    cnf_add_clause(s, ar_clause(1u, &pa, (u8[]){0u}));
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    CHECK(cnf_saturation_complete(s));
    Term atoms[3][2] = {{pred1(P_P, dc), pred1(P_Q, k(L_c))},
                        {pred2(P_R, k(L_a), dc), pred1(P_Q, k(L_c))},
                        {pred1(P_P, v(0)), pred1(P_P, v(0))}};
    for (u32 i = 0u; i < 3u; i++) {
      FolClause *c = ar_clause(2u, atoms[i], (u8[]){0u, i == 2u});
      i32 id = cnf_add_provenance(s, c, FOL_INF_RESOLVE, 0u, 1u);
      CHECK(id >= 0);
      s->cstale[(u32)id]   = 1u;
      s->cpark_by[(u32)id] = (u32)id;
      CHECK_EQ(cnf_parked_redundant(s, (u32)id), i != 1u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/a-rule-outlives-the-turn-that-indexed-it");
  {
    // An equation can enter the index of rewrite rules during the turn of a
    // later clause.  When that clause is dropped, the terms made in its turn
    // are freed, but not those of the rule.
    CnfState *s = cnf_init(16u);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 0u);
    s->otter_fd = 2u;
    FolClause *eq = fol_clause_new(1u);
    eq->lits[0] = (FolLit){pred2(FOL_LAB_EQ, pred1(L_f, pred1(L_f, v(0u))), k(L_a)), 0u};
    CHECK(cnf_add_clause(s, eq) >= 0);
    FolClause *two = fol_clause_new(2u);
    two->lits[0] = (FolLit){pred1(P_P, pred1(L_f, v(0u))), 0u};
    two->lits[1] = (FolLit){pred2(P_R, v(0u), v(0u)), 1u};
    CHECK(cnf_add_clause(s, two) >= 0);
    s->otter_next = 0u;
    u64 mark = HEAP_NEXT, gc = gc_count(), kbo = cnf_kbo_call_count();
    cnf_otter_sync(s);
    CHECK_EQ(s->n_ueq, 1u);
    u64 rule = HEAP_NEXT;
    CHECK(rule > mark);
    pred1(P_P, k(L_b));
    cnf_reclaim_consider(s, s->n, mark, gc, kbo);
    CHECK_EQ(HEAP_NEXT, rule);
    mark = HEAP_NEXT;
    cnf_flr_rule(s, 1u, 0u, 1u);
    CHECK_EQ(s->n_flr, 1u);
    rule = HEAP_NEXT;
    CHECK(rule > mark);
    pred1(P_P, k(L_b));
    cnf_reclaim_consider(s, s->n, mark, gc, kbo);
    CHECK_EQ(HEAP_NEXT, rule);
    // Terms no rule holds are freed as before.
    pred1(P_P, k(L_b));
    cnf_reclaim_consider(s, s->n, rule, gc, kbo);
    CHECK_EQ(HEAP_NEXT, rule);
    cnf_free(s);
  }

  TEST_BEGIN("fol/a-step-ends-with-an-empty-queue");
  {
    // The branch model may change between two steps, and only with nothing
    // in the queue.  A cut of the given can leave the empty clause there.
    // What is parked then still lacks an assumption, or a clause under the
    // model holds it back.
    u32 left = 0u, models = 0u, closed = 0u, waits = 0u, missed = 0u;
    for (u32 round = 0u; round < 300u; round++) {
      CnfState *s = cnf_init(120);
      cnf_set_kbo(s, &skbo);
      cnf_set_sup(s, 1u);
      cnf_set_discount(s, 1u);
      cnf_set_vgen(s, 1u);
      cnf_set_fsr(s, 1u);
      cnf_set_bsr(s, 1u);
      cnf_set_fd(s, 2u);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, round % 2u);
      cnf_set_vavatar(s, round / 2u % 2u ? "1:amm=on" : "1:amm=off");
      s->vav_queue = s->vav_fsr = s->flr = 1u;
      for (u32 i = 0u; i < 9u; i++) {
        cnf_add_clause(s, rnd_clause(1u + rnd(4u), rnd(4u)));
      }
      while (cnf_step(s) == ATP_RUNNING) {
        left += s->vgen->n_pend != 0u;
        for (u32 i = 0u; i < s->n_parked; i++) {
          u32 id = s->parked[i], by = s->cpark_by[id];
          waits++;
          missed += s->clauses[id] == NULL || s->vgen->held[id].at != i + 1u ||
                    (cnf_is_active(s, id) && (by == ~0u || !cnf_is_active(s, by)));
        }
      }
      models += s->n_models > 1u;
      closed += s->status == ATP_PROVED;
      cnf_free(s);
    }
    CHECK_EQ(left, 0u);
    CHECK_EQ(missed, 0u);
    CHECK(models > 50u && closed > 50u && waits > 500u);
  }

  TEST_BEGIN("fol/reversed-polarity-keeps-the-verdict");
  g_fol_loss = (FolLoss){0};   // the losses of earlier tests
  {
    const u8 selections[] = {CNF_SELECT_VAMP_10, CNF_SELECT_LOOKAHEAD_11, CNF_SELECT_VAMP_10_BEST};
    u32 differ = 0u, sat = 0u, unsat = 0u;
    for (u32 round = 0u; round < 400u; round++) {
      FolClause *c[6];
      for (u32 i = 0u; i < 6u; i++) {
        c[i] = rnd_clause(1u + rnd(3u), rnd(3u));
      }
      AtpStatus r[2];
      for (u32 rev = 0u; rev < 2u; rev++) {
        CnfState *s = cnf_init(100);
        cnf_set_kbo(s, &skbo);
        cnf_set_sup(s, 1u);
        cnf_set_vgen(s, 1u);
        cnf_set_select(s, selections[round % 3u]);
        cnf_set_rev_pol(s, rev);
        for (u32 i = 0u; i < 6u; i++) {
          cnf_add_clause(s, cnf_clause_copy(c[i]));
        }
        r[rev] = cnf_run(s);
        r[rev] = r[rev] == ATP_QUEUE_EMPTY && !cnf_saturation_complete(s) ? ATP_ABORTED : r[rev];
        cnf_free(s);
      }
      differ += (r[0] == ATP_PROVED && r[1] == ATP_QUEUE_EMPTY) || (r[0] == ATP_QUEUE_EMPTY && r[1] == ATP_PROVED);
      sat    += r[1] == ATP_QUEUE_EMPTY;
      unsat  += r[1] == ATP_PROVED;
      for (u32 i = 0u; i < 6u; i++) {
        fol_clause_free(c[i]);
      }
    }
    CHECK_EQ(differ, 0u);
    CHECK(sat > 20u && unsat > 50u);
  }

  TEST_BEGIN("fol/vavatar-smt-ground-units");
  {
    ar_setup();
    for (u32 mode = 0u; mode < 6u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, 0u);
      if (mode != 1u) {
        cnf_set_vavatar(s, mode == 2u ? "1:acc=on" : "1:acc=off");
      }
      cnf_set_smt(s, mode != 0u && mode != 2u);
      Term p = pred1(P_P, mode == 3u ? v(0) : k(L_a));
      u8 sign = mode == 5u, named = mode == 2u || mode >= 4u;
      CHECK(cnf_add_clause(s, ar_clause(1u, &p, &sign)) >= 0);
      CHECK_EQ(s->vav_acc, mode == 2u);
      CHECK_EQ(s->vav_nvars, named);
      // The input unit and the disjunction of its two polarities.
      CHECK_EQ(s->n_split, 2u * named);
      if (named && s->vav_nvars) {
        for (u32 i = 0u; i < 2u; i++) {
          u32 g = s->vav_lvl[i];
          CHECK(g != ~0u);
          if (g != ~0u) {
            u32 id = s->guard_comp[g];
            CHECK(id < s->n && s->clauses[id] && s->cassume[id] && s->clauses[id]->lits[0].sign == i &&
                  term_eq_struct(s->clauses[id]->lits[0].atom, p));
          }
        }
        cnf_vav_recompute(s);
        CHECK_EQ(s->vav_sel[sign], 1u);
        CHECK_EQ(s->vav_sel[!sign], 0u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/vavatar-guard-adoption");
  {
    for (u32 minimize = 0u; minimize <= 1u; minimize++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_vavatar(s, minimize ? "1:amm=on" : "1:amm=off");
      for (u32 i = 0u; i < 2u; i++) {
        Term atom = pred1(i ? P_P : P_Q, k(L_a));
        CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &atom, (u8[]){0u})), (i32)i);
      }
      u32 pos = cnf_guard_alloc(s, 0u), neg = cnf_guard_alloc(s, 1u);
      u32 unbound = cnf_guard_alloc(s, 1u), spare = cnf_guard_alloc(s, 1u);
      CHECK_EQ(cnf_vav_new_var(s), 1u);
      CHECK_EQ(cnf_vav_new_var(s), 2u);
      cnf_vav_bind(s, neg, 1u);
      cnf_vav_bind(s, pos, 0u);
      cnf_vav_bind(s, spare, 2u);
      vsat_add_clause(s->vsat, (i32[]){1}, 1u);
      for (u32 i = 0u; i < 2u; i++) {
        s->cassume[i] = cnf_aset_intern(s, &pos, 1u);
        CHECK(!cnf_is_active(s, i));
        CHECK(cnf_park(s, 1u - i));
      }
      u32 start = s->n_passive, epoch = s->model_epoch;
      cnf_vav_recompute(s);
      CHECK_EQ(s->model[pos], 1u);
      CHECK_EQ(s->model[neg], 0u);
      CHECK_EQ(s->model[unbound], 1u);
      CHECK_EQ(s->model[spare], vsat_value(s->vsat, 2u) == 1);
      CHECK_EQ(s->vav_sel[3], 0u);
      CHECK_EQ(s->model_epoch, epoch + 1u);
      CHECK_EQ(s->n_parked, 0u);
      CHECK_EQ(s->n_passive, start + 2u);
      CHECK_EQ(s->passive[start], 1u);
      CHECK_EQ(s->passive[start + 1u], 0u);
      cnf_vav_recompute(s);
      CHECK_EQ(s->model_epoch, epoch + 1u);
      CHECK_EQ(s->n_passive, start + 2u);
      // The fallback changes the model without changing the last SAT selection.
      cnf_model_adopt(s, NULL);
      CHECK_EQ(s->model[neg], 1u);
      cnf_vav_recompute(s);
      CHECK_EQ(s->model[neg], 0u);
      CHECK_EQ(s->model_epoch, epoch + 3u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vavatar-delete-deactivated");
  {
    const char *specs[] = {"1:aac=none", "1:aac=none:add=off", "1:aac=none:add=on"};
    const signed char both[] = {1, 1};
    const signed char second[] = {0, 1};
    for (u32 mode = 0u; mode < 3u; mode++) {
      u8 delete = mode == 2u;
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_sac(s, 0u);
      cnf_set_vavatar(s, "1:add=on");
      cnf_set_vavatar(s, specs[mode]);
      cnf_set_retain_dead(s);
      CHECK_EQ(s->vav_delete, delete);
      cnf_set_input_age(s, 7u);
      Term split_atoms[] = {pred1(P_P, k(L_a)), pred1(P_Q, k(L_b))};
      i32 orig = cnf_add_clause(s, ar_clause(2u, split_atoms, (u8[]){0u, 0u}));
      CHECK(orig >= 0);
      CHECK_EQ(s->n_guards, 2u);
      if (orig < 0 || s->n_guards != 2u) {
        cnf_free(s);
        continue;
      }
      u32 first = s->guard_comp[0], other = s->guard_comp[1];
      CHECK(first < s->n && other < s->n);
      if (first >= s->n || other >= s->n) {
        cnf_free(s);
        continue;
      }
      const FolClause *component = s->clauses[first], *kept = s->clauses[other];
      const FolClause *template = s->vav_comp[0];
      CHECK(component && kept && template && component->n_lits == 1u);
      if (!component || !kept || !template || component->n_lits != 1u) {
        cnf_free(s);
        continue;
      }
      cnf_model_adopt(s, both);

      Term result = pred1(P_R, k(L_c));
      FolClause *side = ar_clause(2u, (Term[]){component->lits[0].atom, result}, (u8[]){1u, 0u});
      i32 premise = cnf_add_clause_traced(s, side, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT);
      CHECK(premise >= 0);
      if (premise < 0) {
        fol_clause_free(side);
        cnf_free(s);
        continue;
      }
      FolClause *derived = ar_clause(1u, &result, (u8[]){0u});
      i32 child = cnf_add_clause_traced(s, derived, FOL_INF_RESOLVE, first, (u32)premise);
      CHECK(child >= 0);
      if (child < 0) {
        fol_clause_free(derived);
        cnf_free(s);
        continue;
      }
      u32 asum = s->cassume[first], age = s->cage[first], count = s->n;
      CHECK_EQ(s->cassume[child], asum);
      s->cpicked[child] = 1u;
      CHECK_EQ(cnf_activate_clause(s, (u32)child), ATP_RUNNING);
      CHECK(!(s->cindexed[first] & 2u) && (s->cindexed[child] & 2u));

      u32 epoch = s->model_epoch;
      cnf_model_adopt(s, both);
      CHECK_EQ(s->model_epoch, epoch);
      CHECK_EQ(s->n, count);
      CHECK_EQ(s->vav_deleted, 0u);
      CHECK_EQ(s->vav_restored, 0u);

      cnf_model_adopt(s, second);
      CHECK_EQ(s->model_epoch, epoch + 1u);
      CHECK(!cnf_is_active(s, first) && !cnf_is_active(s, (u32)child));
      CHECK(cnf_is_active(s, other));
      CHECK(s->clauses[first] == (delete ? NULL : component));
      CHECK(s->clauses[child] == (delete ? NULL : derived));
      CHECK(s->clauses[other] == kept && s->clauses[premise] == side);
      CHECK_EQ(s->guard_comp[0], first);
      CHECK(s->vav_comp[0] == template);
      CHECK_EQ(s->vav_deleted, delete ? 2u : 0u);
      CHECK_EQ(s->vav_restored, 0u);

      cnf_model_adopt(s, second);
      CHECK_EQ(s->model_epoch, epoch + 1u);
      CHECK_EQ(s->n, count);
      CHECK_EQ(s->vav_deleted, delete ? 2u : 0u);

      cnf_model_adopt(s, both);
      CHECK_EQ(s->model_epoch, epoch + 2u);
      CHECK_EQ(s->n, count + delete);
      CHECK_EQ(s->vav_restored, delete);
      CHECK_EQ(s->guard_comp[0], delete ? count : first);
      CHECK_EQ(s->guard_comp[1], other);
      CHECK(s->clauses[other] == kept && s->clauses[premise] == side);
      u32 replacement = s->guard_comp[0];
      CHECK(replacement < s->n && s->clauses[replacement] != NULL);
      if (replacement < s->n && s->clauses[replacement] != NULL) {
        CHECK(cnf_is_active(s, replacement));
        CHECK(cnf_comp_eq(s->clauses[replacement], template));
        CHECK_EQ(s->cage[replacement], age);
        CHECK_EQ(s->cassume[replacement], asum);
        CHECK_EQ(s->cguard[replacement], 1u);
        CHECK_EQ(s->trace[replacement].rule, FOL_INF_SPLIT);
        CHECK_EQ(s->trace[replacement].parent_a, (u32)orig);
      }
      if (delete) {
        CHECK(s->clauses[first] == NULL && s->clauses[child] == NULL);
        CHECK(cnf_clause_at(s, first) == component && cnf_clause_at(s, (u32)child) == derived);
        FILE *proof = tmpfile();
        CHECK(proof != NULL);
        if (proof != NULL) {
          cnf_print_proof(s, proof, (u32)child);
          rewind(proof);
          char output[512] = {0}, citation[96];
          size_t n = fread(output, 1u, sizeof output - 1u, proof);
          CHECK(n > 0u && n < sizeof output - 1u);
          CHECK(strstr(output, "<freed>") == NULL);
          snprintf(citation, sizeof citation, "c%u: resolve [c%u, c%u]", (u32)child, first, (u32)premise);
          CHECK(strstr(output, citation) != NULL);
          fclose(proof);
        }
      }
      cnf_model_adopt(s, both);
      CHECK_EQ(s->model_epoch, epoch + 2u);
      CHECK_EQ(s->n, count + delete);
      CHECK_EQ(s->vav_restored, delete);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/vavatar-simplify-before-split");
  {
    // Vampire's Discount simplifies backward with the given before it
    // splits it (Saturation/Discount.cpp:30-41): the given a = d rewrites
    // the active P(X) | f(a) = X while it is still the input, so the
    // result holds no assumption, and only then does acc=on name it.
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_sac(s, 1u);
    cnf_set_awr(s, 1u, 0u);
    cnf_set_vavatar(s, "1:acc=on");
    FolClause *t = fol_clause_new(2);
    t->lits[0] = (FolLit){ .atom = pred1(P_P, v(0)), .sign = 0 };
    t->lits[1] = (FolLit){ .atom = pred2(0u, pred1(L_f, k(L_a)), v(0)), .sign = 0 };
    FolClause *r = fol_clause_new(1);
    r->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_d)), .sign = 0 };
    CHECK(cnf_add_clause(s, t) >= 0);
    CHECK(cnf_add_clause(s, r) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    u32 plain = 0u, named = 0u;
    Term fd = pred1(L_f, k(L_d));
    for (u32 i = 0; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL || c->n_lits != 2u || s->trace[i].rule != FOL_INF_DEMOD) {
        continue;
      }
      for (u32 j = 0; j < 2u; j++) {
        Term a = c->lits[j].atom;
        if (fol_atom_is_eq(a) && (kbo_eq(term_ctr_at(a, 0), fd) || kbo_eq(term_ctr_at(a, 1), fd))) {
          plain += (s->cassume[i] == 0u) ? 1u : 0u;
          named += (s->cassume[i] != 0u) ? 1u : 0u;
        }
      }
    }
    CHECK_EQ(plain, 1u);
    CHECK_EQ(named, 0u);
    CHECK(s->n_split >= 1u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-discount-backward-replacement");
  for (u8 sac = 0u; sac <= 1u; sac++) {
    CnfState *s = lma_state(0u);
    cnf_set_bd(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:acc=on:aac=none");
    cnf_set_sac(s, sac);
    Term target = pred1(P_P, pred1(L_f, k(L_a)));
    Term rule   = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), v(0));
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &target, (u8[]){0u})), 0u);
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &rule, (u8[]){0u})), 1u);
    cnf_vgen_entry(s);
    s->cpicked[1] = 1u;
    cnf_backward_demod(s, 1u);
    cnf_vg_flush(s, s->vgen);
    CHECK_EQ(s->trace[2].rule, FOL_INF_DEMOD);
    CHECK_EQ(s->n_split, !sac);
    CHECK_EQ(s->cpicked[2], !sac);
    if (!sac && s->n_split == 1u) {
      CHECK_EQ(s->split_orig[0], 2u);
      CHECK_EQ(s->n_guards, 1u);
      cnf_vav_recompute(s);
      u32 id = cnf_pop_passive(s);
      CHECK_EQ(id, s->guard_comp[0]);
      CHECK(id < s->n && s->cguard[id] && kbo_eq(s->clauses[id]->lits[0].atom, pred1(P_P, k(L_a))));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-discount-new-subsumption");
  for (u8 mode = 0u; mode < 6u; mode++) {
    CnfState *s = lma_state(0u);
    if (!(mode & 1u)) {
      cnf_idx_disable(s);
    }
    cnf_set_retain_dead(s);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:anc=none");
    cnf_set_sac(s, 1u);
    s->fs_off = 0u;
    u32 g = cnf_guard_alloc(s, 1u);
    Term side = pred1(P_P, v(0));
    Term atom = pred1(P_P, k(L_a));
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &side, (u8[]){0u})), 0u);
    s->cassume[0] = cnf_aset_intern(s, &g, 1u);
    if (mode >= 4u) {
      cnf_model_adopt(s, (signed char[]){0});
    }
    u32 parent = mode / 2u == 1u ? 0u : FOL_NO_PARENT;
    cnf_consider(s, ar_clause(1u, &atom, (u8[]){0u}), FOL_INF_INPUT, parent, FOL_NO_PARENT);
    if (parent == 0u) {
      CHECK_EQ(s->n, 1u);
    } else {
      CHECK_EQ(s->n, 2u);
      CHECK_EQ(s->n_parked, mode < 2u);
      if (mode < 2u) {
        CHECK(s->cpicked[1] && s->cstale[1] && s->cpark_by[1] == 0u);
        CHECK_EQ(s->cassume[1], 0u);
        cnf_model_adopt(s, (signed char[]){0});
      }
      CHECK(!s->cpicked[1] && !s->cstale[1]);
      CHECK_EQ(cnf_pop_passive(s), 1u);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-discount-conditional-witness-order");
  for (u8 tree = 0u; tree < 2u; tree++) {
    CnfState *s = lma_state(0u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:anc=none");
    s->fs_off = 0u;
    s->fsub_dt_on = tree;
    Term sides[] = {pred1(P_P, pred1(L_f, v(0))), pred1(P_P, pred1(L_f, k(L_a)))};
    for (u32 j = 0u; j < 2u; j++) {
      u32 g = cnf_guard_alloc(s, 1u);
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &sides[j], (u8[]){0u})), j);
      s->cassume[j] = cnf_aset_intern(s, &g, 1u);
    }
    FolClause *q = ar_clause(1u, &sides[1], (u8[]){0u});
    u32 extra = FOL_NO_PARENT;
    CHECK(cnf_new_subsumed(s, q, 0u, NULL, &extra));
    CHECK_EQ(extra, 0u);
    CHECK(cnf_new_subsumed(s, q, s->cassume[1], NULL, &extra));
    CHECK_EQ(extra, FOL_NO_PARENT);
    fol_clause_free(q);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-selection-forward-subsumption");
  for (u8 arm = 0u; arm < 12u; arm++) {
    CnfState *s = cnf_init(64);
    if (!(arm & 1u)) {
      cnf_idx_disable(s);
    }
    cnf_set_retain_dead(s);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:anc=none");
    s->bs_off = 1u;
    s->vav_pick_fs = arm < 6u ? arm / 2u : 2u;
    s->fs_off = arm / 2u == 3u;
    s->discount = arm / 2u == 4u;
    u32 g[2];
    for (u32 i = 0u; i < 2u; i++) {
      g[i] = cnf_guard_alloc(s, 1u);
    }
    u32 first  = cnf_aset_intern(s, g, 1u);
    u32 second = cnf_aset_intern(s, g + 1u, 1u);
    u32 both   = cnf_aset_intern(s, g, 2u);
    Term p = pred1(P_P, k(L_a)), q = pred1(P_Q, k(L_a));
    for (u32 i = 0u; i < 5u; i++) {
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, i < 3u ? &p : &q, (u8[]){0u})), i);
    }
    // A proof-only record, the selected unit and a later passive sibling.
    s->cpicked[0] = 1u;
    s->cpicked[1] = 1u;
    s->cassume[1] = both;
    s->cassume[2] = second;
    s->cguard[1] = arm / 2u == 5u;
    u8 permanent = arm / 2u == 1u || arm / 2u == 2u;
    CHECK_EQ(cnf_vav_pick_subsumed(s, 1u), permanent);
    if (permanent) {
      CHECK(!s->clauses[1] && s->corpse[1]);
      CHECK_EQ(s->cret_by[2], 2u);
      CHECK_EQ(s->cret_by[3], FOL_NO_PARENT);
    } else {
      CHECK(s->clauses[1] && !s->cstale[1]);
    }
    CHECK(s->clauses[2] && !s->cpicked[2]);
    // A different live assumption can only justify a temporary reduction.
    s->cpicked[3] = 1u;
    s->cassume[3] = first;
    s->cassume[4] = second;
    s->cguard[3] = s->cguard[1];
    u8 temporary = arm / 2u == 2u;
    CHECK_EQ(cnf_vav_pick_subsumed(s, 3u), temporary);
    CHECK(s->clauses[3] && s->cstale[3] == temporary);
    CHECK_EQ(s->n_parked, temporary);
    if (temporary) {
      CHECK_EQ(s->cpark_by[3], 4u);
      CHECK(!cnf_parked_redundant(s, 3u));
      cnf_model_adopt(s, (signed char[]){1, 0});
      CHECK(!s->cpicked[3] && !s->cstale[3]);
      CHECK_EQ(s->n_parked, 0u);
      // A stale model must not let an inactive witness suppress the return.
      s->cpicked[3] = 1u;
      CHECK(!cnf_vav_pick_subsumed(s, 3u));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-thaw-forward-subsumption");
  for (u8 mode = 0u; mode < 8u; mode++) {
    CnfState *s = cnf_init(64);
    if (!(mode & 1u)) {
      cnf_idx_disable(s);
    }
    cnf_set_retain_dead(s);
    cnf_set_avatar(s, 1u);
    cnf_set_vavatar(s, "1:anc=none");
    s->vav_thaw_fs = (mode & 2u) != 0u;
    s->fs_off = (mode & 4u) != 0u;
    u32 g[3];
    for (u32 i = 0u; i < 3u; i++) {
      g[i] = cnf_guard_alloc(s, 1u);
    }
    u32 source = cnf_aset_intern(s, g, 1u);
    Term p = pred1(P_P, k(L_a)), q = pred1(P_Q, k(L_a));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &q, (u8[]){1u})), 0);
    s->cassume[0] = cnf_aset_intern(s, g + 1u, 1u);
    for (u32 i = 1u; i <= 5u; i++) {
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &p, (u8[]){0u})), i);
      s->cassume[i] = source;
      s->cpicked[i] = 1u;
    }
    // A proof-only record and a live match with an extra assumption
    // must not suppress the first returning copy.
    s->cassume[2] = cnf_aset_intern(s, g + 2u, 1u);
    s->cpicked[2] = 0u;
    for (u32 i = 3u; i <= 5u; i++) {
      CHECK(cnf_park_by(s, i, 0u));
    }
    s->cguard[5] = 1u;
    cnf_model_adopt(s, (signed char[]){0, 0, 1});
    CHECK_EQ(s->n_parked, 3u);
    cnf_model_adopt(s, (signed char[]){1, 0, 1});
    CHECK_EQ(s->n_parked, 0u);
    CHECK(s->clauses[3] && !s->cpicked[3] && !s->cstale[3]);
    CHECK(s->clauses[5] && !s->cpicked[5] && !s->cstale[5]);
    if (s->vav_thaw_fs && !s->fs_off) {
      CHECK(!s->clauses[4] && s->corpse[4] && !s->cstale[4]);
      CHECK_EQ(s->cret_by[8], 3u);
      CHECK_EQ(s->cret_by[9], FOL_NO_PARENT);
    } else {
      CHECK(s->clauses[4] && !s->cpicked[4] && !s->cstale[4]);
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-generated-subsumption-resolution");
  for (u8 mode = 0u; mode < 4u; mode++) {
    CnfState *s = cnf_init(64);
    if (!(mode & 1u)) {
      cnf_idx_disable(s);
    }
    cnf_set_retain_dead(s);
    cnf_set_avatar(s, 1u);
    cnf_set_sac(s, 1u);
    cnf_set_vavatar(s, "1:anc=none");
    cnf_set_fsr(s, 1u);
    s->bs_off = 1u;
    s->otter_fsr = (mode & 2u) != 0u;
    s->vav_fsr = 1u;
    u32 g[3];
    for (u32 i = 0u; i < 3u; i++) {
      g[i] = cnf_guard_alloc(s, 1u);
    }
    Term atoms[] = {pred1(P_P, k(L_a)), pred1(P_Q, k(L_a)), pred1(P_R, k(L_a))};
    for (u32 i = 0u; i < 2u; i++) {
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, atoms + i, (u8[]){1u})), i);
      s->cassume[i] = cnf_aset_intern(s, g + i + 1u, 1u);
      if (!s->otter_fsr) {
        s->cpicked[i] = 1u;
        CHECK_EQ(cnf_activate_clause(s, i), ATP_RUNNING);
      }
    }
    Term trigger = pred1(P_P, k(L_b));
    CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &trigger, (u8[]){0u})), 2);
    u32 source = cnf_aset_intern(s, g, 1u);
    s->cassume[2] = source;
    Term body[] = {trigger, atoms[0], atoms[1], atoms[2]};
    CHECK_EQ(cnf_add_clause(s, ar_clause(4u, body, (u8[]){1u, 0u, 0u, 0u})), 3);
    FolClause *target = ar_clause(3u, atoms, (u8[]){0u, 0u, 0u});
    cnf_consider(s, target, FOL_INF_RESOLVE, 2u, 3u);
    CHECK_EQ(s->n, 7u);
    if (s->n == 7u) {
      CHECK(s->clauses[4] == target && s->cassume[4] == source);
      CHECK(s->cstale[4] && s->cpicked[4] && s->cpark_by[4] == 0u);
      CHECK(s->cstale[5] && s->cpicked[5] && s->cpark_by[5] == 1u);
      CHECK_EQ(s->cassume[5], cnf_aset_intern(s, g, 2u));
      CHECK_EQ(s->cassume[6], cnf_aset_intern(s, g, 3u));
      CHECK(s->clauses[6] && s->clauses[6]->n_lits == 1u &&
            kbo_eq(s->clauses[6]->lits[0].atom, atoms[2]));
      for (u32 i = 0u; i < 2u; i++) {
        CHECK_EQ(s->trace[5u + i].rule, FOL_INF_RESOLVE);
        CHECK_EQ(s->trace[5u + i].parent_a, i);
        CHECK_EQ(s->trace[5u + i].parent_b, 4u + i);
      }
      cnf_model_adopt(s, (signed char[]){1, 1, 0});
      CHECK(!cnf_is_active(s, 6u) && s->cstale[4] && !s->cstale[5] && !s->cpicked[5]);
      cnf_model_adopt(s, (signed char[]){1, 0, 0});
      CHECK(!cnf_is_active(s, 5u) && !s->cstale[4] && !s->cpicked[4]);
      CHECK_EQ(s->n_parked, 0u);
      u32 side = FOL_NO_PARENT;
      CHECK(!cnf_fsr_shorten(s, target, source, &side, NULL));
    }
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-new-clause-nonsubset-demod");
  {
    // Vampire's AVATAR rewrites a new clause with an active rule under
    // assumptions it lacks (Splitter::onClauseReduction): a = d <- {g}
    // turns P(f(a)) into P(f(d)) <- {g}, and P(f(a)) waits parked until
    // g leaves the model.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_sac(s, 1u);
    cnf_set_vavatar(s, "1");
    FolClause *r = fol_clause_new(1);
    r->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_d)), .sign = 0 };
    i32 rid = cnf_add_clause(s, r);
    CHECK(rid >= 0);
    u32 g = cnf_guard_alloc(s, 1u);
    u32 gs = cnf_aset_intern(s, &g, 1u);
    s->cassume[(u32)rid] = gs;
    s->cpicked[(u32)rid] = 1u;
    cnf_activate_clause(s, (u32)rid);
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    u32 n0 = s->n;
    cnf_consider(s, c, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT);
    CHECK_EQ(s->n, n0 + 2u);
    CHECK(s->clauses[n0] != NULL && s->cstale[n0] && s->cpark_by[n0] == (u32)rid);
    CHECK(kbo_eq(s->clauses[n0]->lits[0].atom, pred1(P_P, pred1(L_f, k(L_a)))));
    CHECK(s->clauses[n0 + 1u] != NULL && s->cassume[n0 + 1u] == gs);
    CHECK(kbo_eq(s->clauses[n0 + 1u]->lits[0].atom, pred1(P_P, pred1(L_f, k(L_d)))));
    CHECK_EQ(s->trace[n0 + 1u].rule, FOL_INF_DEMOD);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vavatar-vgen-select-nonsubset");
  {
    // Vampire's Discount selection under its AVATAR (cnf_vgen_select):
    // the selected P(f(a)) meets the active a = d <- {g}, whose assumption
    // it lacks; it waits parked under the rule and P(f(d)) <- {g} goes
    // back to passive.
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_sac(s, 1u);
    cnf_set_vgen(s, 1u);
    cnf_set_vavatar(s, "1");
    FolClause *r = fol_clause_new(1);
    r->lits[0] = (FolLit){ .atom = pred2(0u, k(L_a), k(L_d)), .sign = 0 };
    i32 rid = cnf_add_clause(s, r);
    CHECK(rid >= 0);
    u32 g = cnf_guard_alloc(s, 1u);
    u32 gs = cnf_aset_intern(s, &g, 1u);
    s->cassume[(u32)rid] = gs;
    s->cpicked[(u32)rid] = 1u;
    cnf_activate_clause(s, (u32)rid);
    FolClause *c = fol_clause_new(1);
    c->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0 };
    i32 id = cnf_add_clause(s, c);
    CHECK(id >= 0);
    s->cpicked[(u32)id] = 1u;
    u32 n0 = s->n;
    CHECK_EQ(cnf_vgen_select(s, (u32)id), 1u);
    CHECK(s->clauses[id] != NULL && s->cstale[id] && s->cpark_by[id] == (u32)rid);
    CHECK_EQ(s->n, n0 + 1u);
    CHECK(s->clauses[n0] != NULL && s->cassume[n0] == gs && !s->cpicked[n0]);
    CHECK(kbo_eq(s->clauses[n0]->lits[0].atom, pred1(P_P, pred1(L_f, k(L_d)))));
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-complement-link");
  {
    // Splitting a clause with complementary ground units P(a) and ~P(a) links
    // their guards via an immediate binary refutation clause ~g_P | ~g_notP.
    // Unsatisfiable case: (P(a) | Q(b)), (~P(a) | Q(b)), (~Q(b) | R(c)), (~Q(b) | ~R(c)).
    CnfState *s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_avatar(s, 1u);
    cnf_set_discount(s, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    c2->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *c3 = fol_clause_new(2);
    c3->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    c3->lits[1] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 0 };
    FolClause *c4 = fol_clause_new(2);
    c4->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    c4->lits[1] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 1 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK(cnf_add_clause(s, c2) >= 0);
    CHECK(cnf_add_clause(s, c3) >= 0);
    CHECK(cnf_add_clause(s, c4) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // Satisfiable case with complementary ground units must still saturate cleanly.
    CnfState *s2 = cnf_init(256);
    cnf_set_kbo(s2, &skbo);
    cnf_set_select(s2, CNF_SELECT_NEG_EQ_LARGEST);
    cnf_set_avatar(s2, 1u);
    cnf_set_discount(s2, 1u);
    FolClause *d1 = fol_clause_new(2);
    d1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    d1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *d2 = fol_clause_new(2);
    d2->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    d2->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    CHECK(cnf_add_clause(s2, d1) >= 0);
    CHECK(cnf_add_clause(s2, d2) >= 0);
    CHECK_EQ(cnf_run(s2), ATP_QUEUE_EMPTY);
    CHECK_EQ(cnf_saturation_complete(s2), 1u);
    cnf_free(s2);
  }

  TEST_BEGIN("fol/condensation");
  {
    // P(X, Y) | P(X, a) condenses to P(X, a) with FOL_INF_FACTOR trace.
    CnfState *s = cnf_init(64);
    cnf_set_retain_dead(s);
    cnf_set_cond(s, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred2(P_P, v(0), v(1)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred2(P_P, v(0), k(L_a)), .sign = 0 };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK_EQ(cnf_condense_inputs(s), 1u);
    CHECK(s->n == 2u && s->clauses[0] == NULL && s->clauses[1] != NULL);
    CHECK_EQ(s->clauses[1]->n_lits, 1u);
    CHECK_EQ(s->trace[1].rule, FOL_INF_FACTOR);
    CHECK_EQ(s->trace[1].parent_a, 0u);

    // P(X, a) | P(b, Y) must NOT condense: its factor P(b, a) does not subsume it.
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ .atom = pred2(P_P, v(0), k(L_a)), .sign = 0 };
    c2->lits[1] = (FolLit){ .atom = pred2(P_P, k(L_b), v(1)), .sign = 0 };
    i32 id2 = cnf_add_clause(s, c2);
    CHECK(id2 >= 0);
    CHECK_EQ(cnf_condense_inputs(s), 0u);
    CHECK(s->clauses[(u32)id2] != NULL && s->clauses[(u32)id2]->n_lits == 2u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/tgt-fold");
  {
    // Born-inter-reduced TGT definitions f(a) = sk0, g(sk0) = sk1 fold
    // P(g(f(a))) bottom-up to P(sk1) at cage=0, traced as FOL_INF_DEMOD.
    u32 w[128], p[128];
    for (u32 i = 0u; i < 128u; i++) { w[i] = 1u; p[i] = i + 2u; }
    u32 L_g = 15u, sk0 = 100u, sk1 = 101u;
    p[sk0] = 0u; p[sk1] = 1u;
    KboConfig tkbo = { .weights = w, .precedence = p, .n_labels = 128u, .var_weight = 1u };
    CnfState *s = cnf_init(64);
    cnf_set_retain_dead(s);
    cnf_set_kbo(s, &tkbo);
    FolClause *d0 = fol_clause_new(1);
    d0->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_f, k(L_a)), k(sk0)), .sign = 0 };
    FolClause *d1 = fol_clause_new(1);
    d1->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_g, k(sk0)), k(sk1)), .sign = 0 };
    FolClause *c1 = fol_clause_new(1);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_g, pred1(L_f, k(L_a)))), .sign = 0 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_P, k(sk1)), .sign = 1 };
    i32 defs[2];
    defs[0] = cnf_add_clause_goal(s, d0, 1u);
    defs[1] = cnf_add_clause_goal(s, d1, 1u);
    CHECK(defs[0] == 0 && defs[1] == 1);
    CHECK(cnf_add_clause_goal(s, c1, 0u) == 2);
    CHECK(cnf_add_clause_goal(s, c2, 1u) == 3);
    CHECK_EQ(cnf_fold_tgt_defs(s, defs, 2u), 2u);
    CHECK(s->clauses[2] == NULL);
    u32 folded_id = s->n - 1u;
    CHECK(s->clauses[folded_id] != NULL);
    CHECK_EQ(s->trace[folded_id].rule, FOL_INF_DEMOD);
    CHECK_EQ(s->cage[folded_id], 0u);
    CHECK(kbo_eq(s->clauses[folded_id]->lits[0].atom, pred1(P_P, k(sk1))));
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/unit-prop-unfold");
  {
    // Propositional guard sw strips ~sw | g(X) = f(X) into unit g(X) = f(X),
    // subsumes sw | Q(a), and lets cnf_unfold_definitions eliminate g.
    u32 L_g = 15u;
    CnfState *s = cnf_init(64);
    cnf_set_retain_dead(s);
    Term sw = k(P_R);
    FolClause *u0 = fol_clause_new(1);
    u0->lits[0] = (FolLit){ .atom = sw, .sign = 0 };
    FolClause *gdef = fol_clause_new(2);
    gdef->lits[0] = (FolLit){ .atom = sw, .sign = 1 };
    gdef->lits[1] = (FolLit){ .atom = pred2(0u, pred1(L_g, v(0)), pred1(L_f, v(0))), .sign = 0 };
    FolClause *sub = fol_clause_new(2);
    sub->lits[0] = (FolLit){ .atom = sw, .sign = 0 };
    sub->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    FolClause *p1 = fol_clause_new(1);
    p1->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_g, k(L_a))), .sign = 0 };
    FolClause *p2 = fol_clause_new(1);
    p2->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1 };
    FolClause *pure_cl = fol_clause_new(2);
    pure_cl->lits[0] = (FolLit){ .atom = k(L_c), .sign = 1 };
    pure_cl->lits[1] = (FolLit){ .atom = pred2(0u, pred1(L_f, v(0)), pred1(L_g, v(0))), .sign = 0 };
    CHECK(cnf_add_clause(s, u0) == 0);
    CHECK(cnf_add_clause(s, gdef) == 1);
    CHECK(cnf_add_clause(s, sub) == 2);
    CHECK(cnf_add_clause(s, p1) == 3);
    CHECK(cnf_add_clause(s, p2) == 4);
    CHECK(cnf_add_clause(s, pure_cl) == 5);
    CHECK_EQ(cnf_unit_prop_inputs(s), 2u);
    CHECK(s->clauses[1] == NULL && s->clauses[2] == NULL);
    CHECK_EQ(s->trace[6].rule, FOL_INF_RESOLVE);
    CHECK_EQ(cnf_pure_elim_inputs(s), 2u);
    CHECK(s->clauses[5] == NULL);
    CHECK_EQ(cnf_unfold_definitions(s), 1u);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/pure-elimination-retains-interpreted-predicates");
  ar_setup();
  for (u8 sign = 0u; sign < 2u; sign++) {
    CnfState *s = cnf_init(16);
    fol_arith_op(AR_RLESS, FOL_AR_RAT, FOL_AR_LESS);
    fol_arith_op(45u, FOL_AR_RAT, FOL_AR_ISINT);
    fol_arith_op(46u, FOL_AR_REAL, FOL_AR_ISRAT);
    Term atoms[] = {pred2(AR_LESS, v(0), v(1)), pred2(AR_RLESS, v(0), v(1)),
                    pred1(45u, v(0)), pred1(46u, v(0))};
    for (u32 j = 0u; j < 4u; j++) {
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &atoms[j], &sign)), (i32)j);
    }
    Term p = pred1(P_P, v(0));
    Term q = pred1(P_Q, v(0));
    CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){p, q}, (u8[]){0u, 1u})), 4);
    CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){q, atoms[0]}, (u8[]){0u, sign})), 5);
    CHECK_EQ(cnf_pure_elim_inputs(s), 2u);
    CHECK(s->clauses[4] == NULL && s->clauses[5] == NULL);
    for (u32 j = 0u; j < 4u; j++) {
      CHECK(s->clauses[j] != NULL);
    }
    cnf_free(s);
  }
  fol_arith_reset();

  TEST_BEGIN("fol/unit-prop-many-units");
  {
    // 400 ground units P(c_i): each ~P(c_i) | Q(c_i) resolves to Q(c_i), each
    // P(c_i) | Q(c_i) is subsumed, and of two copies of the unit P(c_0) the
    // first meets the second (the first unit in order with its atom) and goes.
    enum { NU = 400u, C0 = 1000u };
    CnfState *s = cnf_init(4096);
    cnf_set_retain_dead(s);
    for (u32 i = 0u; i < NU; i++) {
      FolClause *u = fol_clause_new(1);
      u->lits[0] = (FolLit){ .atom = pred1(P_P, k(C0 + i)), .sign = 0 };
      CHECK(cnf_add_clause(s, u) == (i32)i);
    }
    FolClause *dup = fol_clause_new(1);
    dup->lits[0] = (FolLit){ .atom = pred1(P_P, k(C0)), .sign = 0 };
    CHECK(cnf_add_clause(s, dup) == (i32)NU);
    for (u32 i = 0u; i < NU; i++) {
      FolClause *res = fol_clause_new(2);
      res->lits[0] = (FolLit){ .atom = pred1(P_P, k(C0 + i)), .sign = 1 };
      res->lits[1] = (FolLit){ .atom = pred1(P_Q, k(C0 + i)), .sign = 0 };
      CHECK(cnf_add_clause(s, res) == (i32)(NU + 1u + 2u * i));
      FolClause *sub = fol_clause_new(2);
      sub->lits[0] = (FolLit){ .atom = pred1(P_Q, k(C0 + i)), .sign = 0 };
      sub->lits[1] = (FolLit){ .atom = pred1(P_P, k(C0 + i)), .sign = 0 };
      CHECK(cnf_add_clause(s, sub) == (i32)(NU + 2u + 2u * i));
    }
    u32 n_in = s->n;
    CHECK_EQ(cnf_unit_prop_inputs(s), 2u * NU + 1u);
    CHECK(s->clauses[0] == NULL && s->clauses[NU] != NULL);
    u32 n_res = 0u, n_left = 0u;
    for (u32 i = 1u; i < NU; i++) {
      n_left += s->clauses[i] != NULL;
    }
    for (u32 i = NU + 1u; i < n_in; i++) {
      n_left += s->clauses[i] != NULL;
    }
    for (u32 i = n_in; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c != NULL && c->n_lits == 1u && s->trace[i].rule == FOL_INF_RESOLVE &&
          c->lits[0].sign == 0u && term_ext(c->lits[0].atom) == P_Q) {
        n_res++;
      }
    }
    CHECK_EQ(n_left, NU - 1u);
    CHECK_EQ(n_res, NU);
    cnf_free(s);
  }

  TEST_BEGIN("fol/unfold-definitions-many-clauses");
  {
    // h(X) = g(X) unfolds h into g, then in the same pass g(X) = f(X)
    // unfolds g into f, in the input clauses and in the clauses h's turn
    // made; both definitions go, neither symbol being left.
    enum { NC = 300u, C0 = 1000u };
    u32 L_g = 15u, L_h = 16u;
    CnfState *s = cnf_init(4096);
    cnf_set_retain_dead(s);
    FolClause *gdef = fol_clause_new(1);
    gdef->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_g, v(0)), pred1(L_f, v(0))), .sign = 0 };
    FolClause *hdef = fol_clause_new(1);
    hdef->lits[0] = (FolLit){ .atom = pred2(0u, pred1(L_h, v(0)), pred1(L_g, v(0))), .sign = 0 };
    CHECK(cnf_add_clause(s, hdef) == 0);
    CHECK(cnf_add_clause(s, gdef) == 1);
    for (u32 i = 0u; i < NC; i++) {
      FolClause *p = fol_clause_new(1);
      p->lits[0] = (FolLit){ .atom = pred1(P_P, pred1(L_g, k(C0 + i))), .sign = 0 };
      CHECK(cnf_add_clause(s, p) == (i32)(2u + 2u * i));
      FolClause *q = fol_clause_new(1);
      q->lits[0] = (FolLit){ .atom = pred1(P_Q, pred1(L_h, k(C0 + i))), .sign = 0 };
      CHECK(cnf_add_clause(s, q) == (i32)(3u + 2u * i));
    }
    CHECK_EQ(cnf_unfold_definitions(s), 3u * NC);
    CHECK(s->clauses[0] == NULL && s->clauses[1] == NULL);
    u32 n_pf = 0u, n_qf = 0u, n_other = 0u;
    for (u32 i = 0u; i < s->n; i++) {
      const FolClause *c = s->clauses[i];
      if (c == NULL) {
        continue;
      }
      Term a = c->lits[0].atom;
      Term arg = term_ctr_at(a, 0u);
      if (term_ext(a) == P_P && term_ext(arg) == L_f) {
        n_pf++;
      } else if (term_ext(a) == P_Q && term_ext(arg) == L_f) {
        n_qf++;
      } else {
        n_other++;
      }
    }
    CHECK_EQ(n_pf, NC);
    CHECK_EQ(n_qf, NC);
    CHECK_EQ(n_other, 0u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/slsq-split-queue");
  {
    // cnf_arm_slsq assigns level 0 to negative goal P(a), level 1 to P(a) | Q(b),
    // and remote (> cutoff 1) to unrelated R(c), then alternates buckets cleanly
    // and closes the contradiction.
    CnfState *s = cnf_init(64);
    cnf_set_retain_dead(s);
    FolClause *g = fol_clause_new(1);
    g->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
    c1->lits[1] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 1 };
    FolClause *c2 = fol_clause_new(1);
    c2->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *far = fol_clause_new(1);
    far->lits[0] = (FolLit){ .atom = pred1(P_R, k(L_c)), .sign = 0 };
    CHECK(cnf_add_clause_goal(s, g, 1u) == 0);
    CHECK(cnf_add_clause(s, c1) == 1);
    CHECK(cnf_add_clause(s, c2) == 2);
    CHECK(cnf_add_clause(s, far) == 3);
    cnf_arm_slsq(s, 1u);
    CHECK_EQ(s->slsq_cutoff, 1u);
    CHECK_EQ(s->csine[0], 0u);
    CHECK(s->csine[1] <= 1u);
    CHECK(s->csine[3] > 1u);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/ground-unit-split-queue");
  {
    for (u8 enabled = 0u; enabled < 2u; enabled++) {
      CnfState *s = cnf_init(64);
      cnf_set_awr(s, 0u, 1u);
      CnfSqCfg ground = {.on = enabled};
      CHECK(cnf_set_passive_queues_theory(s, NULL, NULL, NULL, NULL, &ground, 0u, 0u));
      FolClause *schema = fol_clause_new(1u);
      schema->lits[0] = (FolLit){.atom = pred1(P_P, v(0)), .sign = 0u};
      CHECK_EQ(cnf_add_clause(s, schema), 0);
      FolClause *pair = fol_clause_new(2u);
      pair->lits[0] = (FolLit){.atom = pred1(P_Q, k(L_a)), .sign = 0u};
      pair->lits[1] = (FolLit){.atom = pred1(P_R, k(L_b)), .sign = 1u};
      CHECK_EQ(cnf_add_clause(s, pair), 1);
      FolClause *unit = fol_clause_new(1u);
      unit->lits[0] = (FolLit){.atom = pred2(P_R, pred1(L_f, pred1(L_f, k(L_c))),
                                             pred1(L_f, k(L_a))), .sign = 1u};
      CHECK_EQ(cnf_add_clause(s, unit), 2);
      CHECK(s->cweight[2] > s->cweight[1]);
      const u32 order[2][3] = {{0u, 1u, 2u}, {2u, 0u, 1u}};
      for (u32 j = 0u; j < 3u; j++) {
        CHECK_EQ(cnf_pop_passive(s), order[enabled][j]);
      }
      CHECK_EQ(cnf_pop_passive(s), ~0u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/theory-split-queue-ancestry");
  {
    for (u8 enabled = 0u; enabled < 3u; enabled++) {
      CnfState *s = cnf_init(64);
      cnf_set_awr(s, 0u, 1u);
      CnfSqCfg thsq = {.on = enabled != 0u, .ncut = 1u, .cut = {16.0f}};
      CnfSqCfg plsq = {.on = enabled == 2u};
      CHECK(cnf_set_passive_queues_theory(s, &plsq, NULL, NULL, &thsq, NULL, 64u, 0u));

      FolClause *original = fol_clause_new(1u);
      original->lits[0] = (FolLit){.atom = pred2(P_R, pred1(L_f, k(L_a)), k(L_a)), .sign = 0u};
      CHECK_EQ(cnf_add_clause(s, original), 0);
      FolClause *theory = fol_clause_new(1u);
      theory->lits[0] = (FolLit){.atom = pred1(P_P, k(L_b)), .sign = 0u};
      cnf_set_queue_theory_source(s, 1u);
      CHECK_EQ(cnf_add_clause(s, theory), 1);
      cnf_set_queue_theory_source(s, 0u);

      if (enabled) {
        CHECK_EQ(s->sq->nlev, enabled);
        CHECK_EQ(s->sq->lev[enabled - 1u].feat, CNF_SQ_THEORY);
        CHECK(s->sq->lev[enabled - 1u].layered);
        CHECK(cnf_sq_feature(s, CNF_SQ_THEORY, 0u) == -1.0);
        CHECK(cnf_sq_feature(s, CNF_SQ_THEORY, 1u) == 63.0);
      }
      CHECK_EQ(cnf_pop_passive(s), enabled ? 0u : 1u);
      CHECK_EQ(cnf_pop_passive(s), enabled ? 1u : 0u);
      CHECK_EQ(cnf_pop_passive(s), ~0u);

      if (enabled) {
        const FolInference rules[] = {FOL_INF_RESOLVE, FOL_INF_DEMOD, FOL_INF_RESOLVE,
                                      FOL_INF_PARAMOD, FOL_INF_ARITH};
        const u32 left[] = {0u, 1u, 1u, 2u, FOL_NO_PARENT};
        const u32 right[] = {1u, 0u, 0u, 2u, FOL_NO_PARENT};
        const u32 main[] = {FOL_NO_PARENT, FOL_NO_PARENT, 0u, FOL_NO_PARENT, FOL_NO_PARENT};
        const int score[] = {62, -1, -1, 124, -1};
        for (u32 j = 0u; j < sizeof rules / sizeof rules[0]; j++) {
          FolClause *c = fol_clause_new(1u);
          c->lits[0] = (FolLit){.atom = pred1(P_Q, k(L_c)), .sign = 0u};
          CHECK_EQ(cnf_add_aged(s, c, rules[j], left[j], right[j], main[j]), (i32)(j + 2u));
          CHECK(cnf_sq_feature(s, CNF_SQ_THEORY, j + 2u) == score[j]);
        }
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/split-queue-layered");
  {
    // slsq at its defaults (cutoff 0, ratios 1,1, layered): P(a), P(b),
    // P(c) at level 0 sit in both subqueues, the heavier R(f(a), a) at
    // level 5 in the second only, and the round robin starts at the first.
    // Layered, the second subqueue's lightest is a level-0 clause; with
    // slsql off it holds R(f(a), a) alone, and once it runs dry the pick
    // falls back to the first.
    for (u8 layered = 0u; layered < 2u; layered++) {
      CnfState *s = cnf_init(64);
      cnf_set_awr(s, 0u, 1u);
      CnfSqCfg sl = {.on = 1u, .layered = layered ? 0u : 2u};
      CHECK(cnf_set_split_queues(s, NULL, &sl, NULL));
      FolClause *far = fol_clause_new(1);
      far->lits[0] = (FolLit){ .atom = pred2(P_R, pred1(L_f, k(L_a)), k(L_a)), .sign = 0 };
      cnf_set_queue_sine(s, 5u);
      CHECK(cnf_add_clause(s, far) == 0);
      CHECK_EQ(s->cage[0], 0u);
      cnf_set_queue_sine(s, 0u);
      const u32 cs[3] = {L_a, L_b, L_c};
      for (u32 i = 0; i < 3u; i++) {
        FolClause *c = fol_clause_new(1);
        c->lits[0] = (FolLit){ .atom = pred1(P_P, k(cs[i])), .sign = 0 };
        CHECK(cnf_add_clause(s, c) == (i32)(i + 1u));
      }
      const u32 want[2][4] = {{1u, 0u, 2u, 3u}, {1u, 2u, 3u, 0u}};
      for (u32 i = 0; i < 4u; i++) {
        CHECK_EQ(cnf_pop_passive(s), want[layered][i]);
      }
      CHECK_EQ(cnf_pop_passive(s), ~0u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/split-queue-ratios");
  {
    // plsq at its defaults (cutoff 0, ratios 1,4, not layered): clauses
    // without a positive literal and the others are picked 1:4 by weighted
    // round robin, the first pick from the first subqueue.
    CnfState *s = cnf_init(64);
    cnf_set_awr(s, 0u, 1u);
    CnfSqCfg pl = {.on = 1u};
    CHECK(cnf_set_split_queues(s, &pl, NULL, NULL));
    const u32 cs[4] = {L_a, L_b, L_c, L_d};
    for (u32 i = 0; i < 2u; i++) {
      FolClause *c = fol_clause_new(1);
      c->lits[0] = (FolLit){ .atom = pred1(P_Q, k(cs[i])), .sign = 1 };
      CHECK(cnf_add_clause(s, c) == (i32)i);
    }
    for (u32 i = 0; i < 4u; i++) {
      FolClause *c = fol_clause_new(1);
      c->lits[0] = (FolLit){ .atom = pred1(P_P, k(cs[i])), .sign = 0 };
      CHECK(cnf_add_clause(s, c) == (i32)(i + 2u));
    }
    const u32 want[6] = {0u, 2u, 3u, 4u, 5u, 1u};
    for (u32 i = 0; i < 6u; i++) {
      CHECK_EQ(cnf_pop_passive(s), want[i]);
    }
    cnf_free(s);
    // Vampire's int lcm wraps (std::lcm), and the inverted ratios with it.
    CnfSqLevel lv;
    CnfSqCfg wrap = {.on = 1u, .nratio = 2u, .ratio = {52993u, 1048576u}};
    CHECK(cnf_sq_level(&lv, &wrap, CNF_SQ_AVATAR));
    CHECK_EQ(lv.inv[0], (u32)-5045);
    CHECK_EQ(lv.inv[1], (u32)-255);
    // Combinations Vampire rejects leave the queue out.
    CnfSqCfg bad = {.on = 1u, .ncut = 2u, .cut = {2.0f, 1.0f}, .nratio = 3u, .ratio = {1u, 1u, 1u}};
    CHECK(!cnf_sq_level(&lv, &bad, CNF_SQ_SINE));
    CnfSqCfg short_r = {.on = 1u, .ncut = 2u, .cut = {1.0f, 2.0f}, .nratio = 2u, .ratio = {1u, 1u}};
    CHECK(!cnf_sq_level(&lv, &short_r, CNF_SQ_SINE));
  }

  TEST_BEGIN("fol/split-queue-avatar");
  {
    // avsq sorts by the size of the split set: P(a), P(b) without one
    // in the first subqueue, P(c) and P(d) under guards in the second.
    CnfState *s = cnf_init(64);
    cnf_set_awr(s, 0u, 1u);
    u32 g0 = cnf_guard_alloc(s, 1u);
    u32 g1 = cnf_guard_alloc(s, 1u);
    u32 s0  = cnf_aset_intern(s, (u32[]){g0}, 1u);
    u32 s01 = cnf_aset_intern(s, (u32[]){g0, g1}, 2u);
    CnfSqCfg av = {.on = 1u};
    CHECK(cnf_set_split_queues(s, NULL, NULL, &av));
    const u32 cs[4] = {L_a, L_b, L_c, L_d};
    for (u32 i = 0; i < 4u; i++) {
      FolClause *c = fol_clause_new(1);
      c->lits[0] = (FolLit){ .atom = pred1(P_P, k(cs[i])), .sign = 0 };
      CHECK(cnf_add_clause(s, c) == (i32)i);
    }
    s->cassume[2] = s0;
    s->cassume[3] = s01;
    const u32 want[4] = {0u, 2u, 1u, 3u};
    for (u32 i = 0; i < 4u; i++) {
      CHECK_EQ(cnf_pop_passive(s), want[i]);
    }
  }

  TEST_BEGIN("fol/nonliteral-clause-weight");
  {
    for (u8 enabled = 0u; enabled < 2u; enabled++) {
      CnfState *s = cnf_init(64);
      cnf_set_vq(s, 2u);
      cnf_set_awr(s, 0u, 1u);
      cnf_set_nwc10(s, 20u);
      CHECK(cnf_set_passive_queues(s, NULL, NULL, NULL, enabled));
      u32 guards[2];
      guards[0] = cnf_guard_alloc(s, 1u);
      guards[1] = cnf_guard_alloc(s, 1u);
      FolClause *heavy = fol_clause_new(1);
      heavy->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 0};
      CHECK_EQ(cnf_add_clause(s, heavy), 0);
      FolClause *light = fol_clause_new(1);
      light->lits[0] = (FolLit){.atom = pred1(P_Q, k(L_b)), .sign = 0};
      CHECK_EQ(cnf_add_clause(s, light), 1);
      s->cassume[1] = cnf_aset_intern(s, guards, 2u);

      CHECK_EQ(s->cweight[0], 4u);
      CHECK_EQ(s->cweight[1], 3u);
      CHECK_EQ(s->cpri[0], 60u);
      CHECK_EQ(s->cpri[1], 40u);
      CHECK_EQ(cnf_selection_key(s, 0u), 60u);
      CHECK_EQ(cnf_selection_key(s, 1u), enabled ? 80u : 40u);
      CHECK_EQ(cnf_pop_passive(s), enabled ? 0u : 1u);
      CHECK_EQ(cnf_pop_passive(s), enabled ? 1u : 0u);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/split-queue-saturation");
  {
    // The queues only order the work: a refutation whose premise sits in
    // the starved subqueue is still found, and a satisfiable set reports
    // saturation only once every clause was selected.
    for (u8 sat = 0u; sat < 2u; sat++) {
      CnfState *s = cnf_init(256);
      CnfSqCfg sl = {.on = 1u, .layered = 2u, .nratio = 2u, .ratio = {1000u, 1u}};
      CHECK(cnf_set_split_queues(s, NULL, &sl, NULL));
      FolClause *g = fol_clause_new(1);
      g->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
      CHECK(cnf_add_clause_goal(s, g, 1u) == 0);
      for (u32 i = 0; i < 8u; i++) {
        FolClause *c = fol_clause_new(2);
        c->lits[0] = (FolLit){ .atom = pred1(P_Q, k(100u + i)), .sign = 1 };
        c->lits[1] = (FolLit){ .atom = pred1(P_Q, k(101u + i)), .sign = 0 };
        CHECK(cnf_add_clause(s, c) >= 0);
      }
      cnf_set_queue_sine(s, 255u);
      FolClause *far = fol_clause_new(1);
      far->lits[0] = (FolLit){ .atom = pred1(P_P, k(sat ? L_b : L_a)), .sign = 0 };
      i32 fid = cnf_add_clause(s, far);
      CHECK(fid >= 0);
      cnf_set_queue_sine(s, 0u);
      AtpStatus st = cnf_run(s);
      CHECK_EQ(st, sat ? ATP_QUEUE_EMPTY : ATP_PROVED);
      if (sat) {
        CHECK(s->cpicked[fid]);
      }
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/paramod-from-var-domain-collapse");
  {
    // SWB031+2 regression: superposition must paramodulate FROM a variable
    // side (X = c into P(a), ~P(b)), regardless of whether c is minimal or
    // maximal in the KBO precedence.  Refusing var-side paramodulation caused
    // false Satisfiable claims when the domain collapsed to 1 element.
    for (int c_max = 0; c_max <= 1; c_max++) {
      u32 w[32], p[32];
      for (u32 i = 0; i < 32; i++) { w[i] = 1u; p[i] = i + 1u; }
      if (c_max) { p[L_c] = 30u; p[L_a] = 2u; p[L_b] = 3u; }
      else       { p[L_c] = 1u;  p[L_a] = 10u; p[L_b] = 11u; }
      KboConfig kbo = { .weights = w, .precedence = p, .n_labels = 32u, .var_weight = 1u };
      CnfState *s = cnf_init(64);
      cnf_set_kbo(s, &kbo);
      cnf_set_sup(s, 1u);
      FolClause *c_eq = fol_clause_new(1);
      c_eq->lits[0] = (FolLit){ .atom = pred2(0u, v(0), k(L_c)), .sign = 0 };
      FolClause *c_pa = fol_clause_new(1);
      c_pa->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 0 };
      FolClause *c_npb = fol_clause_new(1);
      c_npb->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_b)), .sign = 1 };
      CHECK(cnf_add_clause(s, c_eq) == 0);
      CHECK(cnf_add_clause(s, c_pa) == 1);
      CHECK(cnf_add_clause(s, c_npb) == 2);
      CHECK_EQ(cnf_run(s), ATP_PROVED);
      cnf_free(s);
    }
    // path_len == 0 (whole-atom rewrite) remains rejected (CAT015-3 guard).
    FolClause *eq_xy = fol_clause_new(1);
    eq_xy->lits[0] = (FolLit){ .atom = pred2(0u, v(0), v(1)), .sign = 0 };
    FolClause *tgt = fol_clause_new(1);
    tgt->lits[0] = (FolLit){ .atom = pred1(P_P, k(L_a)), .sign = 1 };
    u32 path[1] = { 0u };
    CHECK(fol_paramodulate(eq_xy, 0, 0, tgt, 0, path, 0) == NULL);
    fol_clause_free(eq_xy);
    fol_clause_free(tgt);
  }

  TEST_BEGIN("fol/skolem-min-arity-and-pg-cnf");
  {
    // Unused enclosing universal variables are omitted by fol_skolemize_min.
    fol_reset_skolem();
    Term x0 = v(0), x1 = v(1), y = v(2);
    Term f = fol_mk_all(x0, fol_mk_all(x1, fol_mk_ex(y, pred2(P_R, x1, y))));
    Term sk = fol_skolemize_min(fol_nnf(f));
    CHECK(term_tag(sk) == TAG_CTR && term_ext(sk) == P_R);
    Term arg1 = term_ctr_at(sk, 1u);
    CHECK(term_tag(arg1) == TAG_CTR && fol_is_skolem(term_ext(arg1)));
    CHECK_EQ(term_ctr_n(arg1), 1u);
    CHECK(kbo_eq(term_ctr_at(arg1, 0u), x1));

    // Plaisted-Greenbaum definitional CNF keeps clauses compact and equisatisfiable.
    // (a1 & a2 & a3) | (b1 & b2 & b3) | (c1 & c2 & c3): product 27 > nm=8.
    fol_reset_tseitin();
    Term g1 = fol_mk_and(pred1(P_P, k(10u)), fol_mk_and(pred1(P_P, k(11u)), pred1(P_P, k(12u))));
    Term g2 = fol_mk_and(pred1(P_Q, k(10u)), fol_mk_and(pred1(P_Q, k(11u)), pred1(P_Q, k(12u))));
    Term g3 = fol_mk_and(pred1(P_R, k(10u)), fol_mk_and(pred1(P_R, k(11u)), pred1(P_R, k(12u))));
    Term disj = fol_mk_or(g1, fol_mk_or(g2, g3));
    u32 nc = 0u;
    FolClause **cs = fol_pg_extract_clauses(disj, 8u, &nc);
    CHECK(cs != NULL);
    // Naming one 3-conjunct group drops product 27 -> 9, naming a second drops 9 -> 3:
    // 2*3 + 3 = 9 clauses total (vs 27 naive or 25 full Tseitin).
    CHECK_EQ(nc, 9u);
    CHECK_EQ(g_fol_tseitin_next, 2u);
    // Refute by negating one atom from each group.
    CnfState *s = cnf_init(256);
    for (u32 i = 0u; i < nc; i++) {
      CHECK(cnf_add_clause(s, cs[i]) >= 0);
    }
    free(cs);
    FolClause *n1 = fol_clause_new(1); n1->lits[0] = (FolLit){ pred1(P_P, k(10u)), 1u };
    FolClause *n2 = fol_clause_new(1); n2->lits[0] = (FolLit){ pred1(P_Q, k(11u)), 1u };
    FolClause *n3 = fol_clause_new(1); n3->lits[0] = (FolLit){ pred1(P_R, k(12u)), 1u };
    CHECK(cnf_add_clause(s, n1) >= 0);
    CHECK(cnf_add_clause(s, n2) >= 0);
    CHECK(cnf_add_clause(s, n3) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // Satisfiable when only two groups are contradicted.
    fol_reset_tseitin();
    cs = fol_pg_extract_clauses(disj, 8u, &nc);
    s = cnf_init(256);
    for (u32 i = 0u; i < nc; i++) {
      CHECK(cnf_add_clause(s, cs[i]) >= 0);
    }
    free(cs);
    n1 = fol_clause_new(1); n1->lits[0] = (FolLit){ pred1(P_P, k(10u)), 1u };
    n2 = fol_clause_new(1); n2->lits[0] = (FolLit){ pred1(P_Q, k(11u)), 1u };
    CHECK(cnf_add_clause(s, n1) >= 0);
    CHECK(cnf_add_clause(s, n2) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-symmetric-eq-guard");
  {
    // Splitting (a = b | P(c)) and (b = a | Q(c)) must assign the SAME AVATAR
    // guard to (a = b) and (b = a) without mutating literal orientation.
    CnfState *s = cnf_init(64);
    cnf_set_avatar(s, 1u);
    FolClause *c1 = fol_clause_new(2);
    c1->lits[0] = (FolLit){ pred2(0u, k(L_a), k(L_b)), 0u };
    c1->lits[1] = (FolLit){ pred1(P_P, k(L_c)), 0u };
    FolClause *c2 = fol_clause_new(2);
    c2->lits[0] = (FolLit){ pred2(0u, k(L_b), k(L_a)), 0u };
    c2->lits[1] = (FolLit){ pred1(P_Q, k(L_c)), 0u };
    CHECK(cnf_add_clause(s, c1) >= 0);
    CHECK(cnf_add_clause(s, c2) >= 0);
    // 3 distinct components: (a=b), P(c), Q(c) -> exactly 3 guards, not 4.
    CHECK_EQ(s->n_guards, 3u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vamp-select-s2a-urr-bce");
  {
    // 1. CNF_SELECT_VAMP_10 and CNF_SELECT_VAMP_2: small negative type guard
    //    must NOT be forced when a larger positive literal exists (returns ~0u).
    CnfState *s = cnf_init(64);
    FolClause *c = fol_clause_new(2);
    c->lits[0] = (FolLit){ pred1(P_P, v(0)), 1u };
    c->lits[1] = (FolLit){ pred2(P_R, pred1(L_f, v(0)), pred1(L_f, k(L_a))), 0u };
    cnf_set_select(s, CNF_SELECT_VAMP_10);
    CHECK_EQ(cnf_select_lit(s, c, ~0ull), ~0u);
    // Under VAMP_2 the larger one wins only when it alone is maximal.
    cnf_set_select(s, CNF_SELECT_VAMP_2);
    CHECK_EQ(cnf_select_lit(s, c, 2ull), ~0u);
    CHECK_EQ(cnf_select_lit(s, c, 3ull), 0u);
    // Negative equality beats positive non-equality under VAMP_10.
    FolClause *ce = fol_clause_new(2);
    ce->lits[0] = (FolLit){ pred2(0u, v(0), k(L_a)), 1u };
    ce->lits[1] = (FolLit){ pred2(P_R, pred1(L_f, v(0)), pred1(L_f, k(L_a))), 0u };
    cnf_set_select(s, CNF_SELECT_VAMP_10);
    CHECK_EQ(cnf_select_lit(s, ce, ~0ull), 0u);
    cnf_set_select(s, CNF_SELECT_VAMP_2);
    CHECK_EQ(cnf_select_lit(s, ce, 2ull), ~0u);
    fol_clause_free(c);
    fol_clause_free(ce);
    cnf_free(s);

    // 2. O(log N) s2a via apq: lower SInE level clause popped first on age pick.
    s = cnf_init(64);
    u8 slvls[32];
    memset(slvls, 0xff, sizeof slvls);
    slvls[L_a] = 0u;
    slvls[P_P] = 5u;
    slvls[P_Q] = 0u;
    cnf_set_awr(s, 1u, 0u);
    cnf_set_sine_levels(s, slvls, 32u, 100u);
    FolClause *far = fol_clause_new(1); far->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 0u };
    FolClause *near = fol_clause_new(1); near->lits[0] = (FolLit){ pred1(P_Q, k(L_a)), 0u };
    CHECK_EQ(cnf_add_clause(s, far), 0);
    CHECK_EQ(cnf_add_clause(s, near), 1);
    CHECK_EQ(cnf_pop_passive(s), 1u);
    cnf_free(s);

    // 3. URR emits derived negative unit even when >150 unrelated positive units
    //    populate the complementary bucket (previous bug starved emission).
    s = cnf_init(512);
    cnf_set_urr(s, 2u);
    cnf_set_no_br(s, 1u);
    for (u32 i = 0u; i < 150u; i++) {
      FolClause *u = fol_clause_new(1);
      u->lits[0] = (FolLit){ pred1(P_P, k(100u + i)), 0u };
      CHECK(cnf_add_clause(s, u) >= 0);
    }
    FolClause *u_qa = fol_clause_new(1); u_qa->lits[0] = (FolLit){ pred1(P_Q, k(L_a)), 1u };
    FolClause *u_pa = fol_clause_new(1); u_pa->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 0u };
    FolClause *bin = fol_clause_new(2);
    bin->lits[0] = (FolLit){ pred1(P_P, v(0)), 1u };
    bin->lits[1] = (FolLit){ pred1(P_Q, v(0)), 0u };
    CHECK(cnf_add_clause(s, u_qa) >= 0);
    CHECK(cnf_add_clause(s, u_pa) >= 0);
    CHECK(cnf_add_clause(s, bin) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // 4. FOL-BCE eliminates blocked clause without losing unsat soundness.
    s = cnf_init(64);
    cnf_set_bce(s, 1u);
    // C0 = P(X) | Q(X) (blocked on P against C1 = ~P(X) | ~Q(X) -> tautology Q|~Q).
    // Plus satisfiable extra clause R(a).
    FolClause *b0 = fol_clause_new(2);
    b0->lits[0] = (FolLit){ pred1(P_P, v(0)), 0u };
    b0->lits[1] = (FolLit){ pred1(P_Q, v(0)), 0u };
    FolClause *b1 = fol_clause_new(2);
    b1->lits[0] = (FolLit){ pred1(P_P, v(0)), 1u };
    b1->lits[1] = (FolLit){ pred1(P_Q, v(0)), 1u };
    CHECK(cnf_add_clause(s, b0) >= 0);
    CHECK(cnf_add_clause(s, b1) >= 0);
    u32 dropped = cnf_bce_inputs(s);
    CHECK(dropped >= 1u);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    cnf_free(s);

    // Unsat core must never be eliminated by BCE.
    s = cnf_init(64);
    cnf_set_bce(s, 1u);
    FolClause *u0 = fol_clause_new(1); u0->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 0u };
    FolClause *u1 = fol_clause_new(1); u1->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 1u };
    FolClause *blk = fol_clause_new(2);
    blk->lits[0] = (FolLit){ pred1(P_R, v(0)), 0u };
    blk->lits[1] = (FolLit){ pred1(P_Q, v(0)), 0u };
    CHECK(cnf_add_clause(s, u0) >= 0);
    CHECK(cnf_add_clause(s, u1) >= 0);
    CHECK(cnf_add_clause(s, blk) >= 0);
    CHECK(cnf_bce_inputs(s) == 1u);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);
  }

  TEST_BEGIN("fol/avatar-nonsubset-demod-and-unit-link");
  {
    // 1. AVATAR non-subset demodulation: unconditional f(a) != b gets rewritten
    //    by branch-guarded a = b <- {g1} (from a = b | P(a)), derives f(b) != b
    //    <- {g1}; when branch g1 fails (f(b) = b <- {g1}), model flips to P(a)
    //    and cpark_by wakes the original f(a) != b cleanly.
    //    Here: (a = b | c = d), f(a) != f(b), f(c) != f(d).
    //    Branch 1 (a = b): non-subset demod rewrites f(a) != f(b) -> f(b) != f(b) -> bot <- {g1}.
    //    Branch 2 (c = d): cpark_by wakes any parked clauses, rewrites f(c) != f(d) -> bot <- {g2}.
    CnfState *s = cnf_init(512);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_select(s, CNF_SELECT_VAMP_10);
    FolClause *disj = fol_clause_new(2);
    disj->lits[0] = (FolLit){ pred2(0u, k(L_a), k(L_b)), 0u };
    disj->lits[1] = (FolLit){ pred2(0u, k(L_c), k(L_d)), 0u };
    FolClause *n1 = fol_clause_new(1);
    n1->lits[0] = (FolLit){ pred2(0u, pred1(L_f, k(L_a)), pred1(L_f, k(L_b))), 1u };
    FolClause *n2 = fol_clause_new(1);
    n2->lits[0] = (FolLit){ pred2(0u, pred1(L_f, k(L_c)), pred1(L_f, k(L_d))), 1u };
    CHECK(cnf_add_clause(s, disj) >= 0);
    CHECK(cnf_add_clause(s, n1) >= 0);
    CHECK(cnf_add_clause(s, n2) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // 2. AVATAR 1-component unit link: P(a) | Q(b), ~P(a) | R(c), ~R(c), ~Q(b).
    //    Derived unit ~P(a) links directly to complementary guard of P(a).
    s = cnf_init(256);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_avatar(s, 1u);
    FolClause *u1 = fol_clause_new(2);
    u1->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 0u };
    u1->lits[1] = (FolLit){ pred1(P_Q, k(L_b)), 0u };
    FolClause *u2 = fol_clause_new(2);
    u2->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 1u };
    u2->lits[1] = (FolLit){ pred1(P_R, k(L_c)), 0u };
    FolClause *u3 = fol_clause_new(1); u3->lits[0] = (FolLit){ pred1(P_R, k(L_c)), 1u };
    FolClause *u4 = fol_clause_new(1); u4->lits[0] = (FolLit){ pred1(P_Q, k(L_b)), 1u };
    CHECK(cnf_add_clause(s, u1) >= 0);
    CHECK(cnf_add_clause(s, u2) >= 0);
    CHECK(cnf_add_clause(s, u3) >= 0);
    CHECK(cnf_add_clause(s, u4) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // 3. AVATAR non-subset forward subsumption resolution + cpark_by wake:
    //    (P(a) | R(b)), (~P(X) | Q(X)), ~Q(a), (~R(b) | S(c)), ~S(c).
    //    Active P(a) <- {g1} FSR-simplifies unconditional ~P(X) | Q(X) -> Q(a) <- {g1}
    //    (parking original), refutes branch g1 via ~Q(a), wakes original on model flip,
    //    and refutes branch g2 via R(b) -> S(c) -> bot.
    s = cnf_init(512);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_fsr(s, 1u);
    cnf_set_avatar(s, 1u);
    cnf_set_select(s, CNF_SELECT_VAMP_10);
    FolClause *f1 = fol_clause_new(2);
    f1->lits[0] = (FolLit){ pred1(P_P, k(L_a)), 0u };
    f1->lits[1] = (FolLit){ pred1(P_R, k(L_b)), 0u };
    FolClause *f2 = fol_clause_new(2);
    f2->lits[0] = (FolLit){ pred1(P_P, v(0)), 1u };
    f2->lits[1] = (FolLit){ pred1(P_Q, v(0)), 0u };
    FolClause *f3 = fol_clause_new(1); f3->lits[0] = (FolLit){ pred1(P_Q, k(L_a)), 1u };
    FolClause *f4 = fol_clause_new(2);
    f4->lits[0] = (FolLit){ pred1(P_R, k(L_b)), 1u };
    f4->lits[1] = (FolLit){ pred1(P_Q, k(L_c)), 0u };
    FolClause *f5 = fol_clause_new(1); f5->lits[0] = (FolLit){ pred1(P_Q, k(L_c)), 1u };
    CHECK(cnf_add_clause(s, f1) >= 0);
    CHECK(cnf_add_clause(s, f2) >= 0);
    CHECK(cnf_add_clause(s, f3) >= 0);
    CHECK(cnf_add_clause(s, f4) >= 0);
    CHECK(cnf_add_clause(s, f5) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // 4. Forward ground joinability (fgj=on): commutative f(X,Y)=f(Y,X)
    //    joins d(f(X,Y))=d(f(Y,X)) without breaking refutation or saturation.
    s = cnf_init(512);
    cnf_set_kbo(s, &skbo);
    cnf_set_sup(s, 1u);
    cnf_set_discount(s, 1u);
    cnf_set_fgj(s, 1u);
    FolClause *g1 = fol_clause_new(1);
    g1->lits[0] = (FolLit){ pred2(FOL_LAB_EQ, pred2(L_f, v(0), v(1)), pred2(L_f, v(1), v(0))), 0u };
    FolClause *g2 = fol_clause_new(1);
    g2->lits[0] = (FolLit){ pred2(FOL_LAB_EQ, pred1(L_d, pred2(L_f, k(L_a), k(L_b))),
                                  pred1(L_d, pred2(L_f, k(L_b), k(L_a)))), 1u };
    CHECK(cnf_add_clause(s, g1) >= 0);
    CHECK(cnf_add_clause(s, g2) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    cnf_free(s);

    // 5. AVATAR reactivated clause must still partner with the last slot
    //    s->active[active_snapshot - 1] (regression for SYN375+1 false SAT).
    for (u8 use_idx = 0u; use_idx <= 1u; use_idx++) {
      s = cnf_init(512);
      cnf_set_kbo(s, &skbo);
      cnf_set_sup(s, 1u);
      cnf_set_discount(s, 1u);
      cnf_set_fsr(s, 1u);
      cnf_set_avatar(s, 1u);
      cnf_set_select(s, CNF_SELECT_NEG_EQ_LARGEST);
      cnf_set_awr(s, 1u, 1u);
      s->idx_on = use_idx;
      Term x0 = v(0), y0 = v(1);
      Term px = pred1(P_P, x0);
      Term py = pred1(P_P, y0);
      Term ex_py = fol_mk_ex(y0, py);
      Term all_px = fol_mk_all(x0, px);
      Term lhs = fol_mk_all(x0, fol_mk_iff(px, ex_py));
      Term rhs = fol_mk_iff(all_px, ex_py);
      Term neg = fol_mk_not(fol_mk_iff(lhs, rhs));
      Term sk = fol_skolemize(fol_nnf(neg));
      u32 ncls = 0u;
      FolClause **cls = fol_pg_extract_clauses(sk, 1u, &ncls);
      CHECK(cls != NULL && ncls > 0u);
      for (u32 i = 0u; i < ncls; i++) {
        CHECK(cnf_add_clause(s, cls[i]) >= 0);
      }
      free(cls);
      CHECK_EQ(cnf_run(s), ATP_PROVED);
      cnf_free(s);
    }
  }

  TEST_BEGIN("fol/arith-wide-numbers");
  {
    // One word or two, the gcd is Euclid's, the quotient C's and the product
    // refused past 2^124 only.
    u32 differ = 0u, wide = 0u, refused = 0u;
    for (u32 i = 0u; i < 20000u; i++) {
      fol_ar_i128 x[2];
      for (u32 k = 0u; k < 2u; k++) {
        u64 hi = ((u64)rnd(1u << 31) << 32) ^ rnd(1u << 31), lo = ((u64)rnd(1u << 31) << 33) ^ rnd(1u << 31);
        x[k] = (fol_ar_i128)(((unsigned __int128)hi << 64 | lo) >> (4u + rnd(124u)));
        x[k] = rnd(2u) ? -x[k] : x[k];
      }
      fol_ar_i128 a = fol_ar_abs(x[0]), b = fol_ar_abs(x[1]), m;
      while (b != 0) {
        fol_ar_i128 t = a % b;
        a = b;
        b = t;
      }
      differ += fol_ar_gcd(x[0], x[1]) != a;
      differ += x[1] != 0 && fol_ar_quot(x[0], x[1]) != x[0] / x[1];
      u8 fits = x[0] == 0 || x[1] == 0 ||
                fol_ar_abs(x[0]) <= (((fol_ar_i128)1) << 124) / fol_ar_abs(x[1]);
      int ok = fol_ar_mul_ok(x[0], x[1], &m);
      differ += ok != fits || (ok && m != x[0] * x[1]);
      wide += fol_ar_abs(x[0]) >> 64 != 0;
      refused += !ok;
    }
    i64 low = INT64_MIN;
    fol_ar_i128 m;
    CHECK(fol_ar_quot(low, -1) == -(fol_ar_i128)low);
    CHECK(!fol_ar_mul_ok(low, low, &m));
    CHECK_EQ(differ, 0u);
    CHECK(wide > 1000u && refused > 1000u);
  }

  TEST_BEGIN("fol/arith-evaluate");
  {
    ar_setup();
    u8 taut = 0u;
    // P(2 + 3) => P(5); P(3 + 3) => P(6), a numeral the hook names.
    FolClause *c = ar_clause(1u, (Term[]){pred1(P_P, ar_sum(ar_num(2), ar_num(3)))}, (u8[]){0u});
    FolClause *d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && !taut && d->n_lits == 1u);
    CHECK(d != NULL && ar_head(term_ctr_at(d->lits[0].atom, 0u)) == ar_lab(5));
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(1u, (Term[]){pred1(P_P, ar_sum(ar_num(3), ar_num(3)))}, (u8[]){0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && ar_head(term_ctr_at(d->lits[0].atom, 0u)) == ar_lab(6));
    fol_clause_free(c);
    fol_clause_free(d);
    // P(X + 0) => P(X); P(a) unchanged.
    c = ar_clause(1u, (Term[]){pred1(P_P, ar_sum(v(0), ar_num(0)))}, (u8[]){0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && term_tag(term_ctr_at(d->lits[0].atom, 0u)) == TAG_FVR);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(1u, (Term[]){pred1(P_P, k(L_a))}, (u8[]){0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/arith-push-minus");
  {
    ar_setup();
    Term x = v(0), a = k(L_a), fa = pred1(L_f, a);
    Term nx = pred1(AR_NEG, x), na = pred1(AR_NEG, a);
    Term pairs[][2] = {
      {pred1(AR_NEG, ar_sum(x, a)), ar_sum(nx, na)},
      {pred1(AR_NEG, nx), x},
      {pred1(AR_NEG, ar_sum(nx, ar_sum(a, x))), ar_sum(x, ar_sum(na, nx))},
      {pred1(L_f, pred1(AR_NEG, na)), fa},
      {pred1(AR_NEG, pred1(L_f, pred1(AR_NEG, na))), pred1(AR_NEG, fa)},
      {ar_sum(nx, ar_num(1)), 0},
      {pred1(AR_NEG, ar_num(1)), 0},
      {pred1(AR_NEG, ar_prod(x, a)), 0},
    };
    for (u32 i = 0u; i < sizeof pairs / sizeof pairs[0]; i++) {
      // The other literal stays as it is, and a second pass changes nothing.
      FolClause *c = ar_clause(2u, (Term[]){pred1(P_Q, a), pred2(AR_LESS, pairs[i][0], x)}, (u8[]){1u, 0u});
      FolClause *d = fol_arith_push_minus(c);
      CHECK_EQ(d != NULL, pairs[i][1] != 0);
      if (d != NULL) {
        CHECK(term_eq_struct(d->lits[1].atom, pred2(AR_LESS, pairs[i][1], x)));
        CHECK(d->lits[0].atom == c->lits[0].atom && d->lits[0].sign == 1u && d->lits[1].sign == 0u);
        CHECK(fol_arith_push_minus(d) == NULL);
      }
      fol_clause_free(d);
      fol_clause_free(c);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-decide-literals");
  {
    ar_setup();
    u8 taut = 0u;
    Term qa = pred1(P_Q, k(L_a));
    Term fa = pred1(L_f, k(L_a));
    // 3 < 2 | Q(a) => Q(a); 2 < 3 | Q(a) is a tautology.
    FolClause *c = ar_clause(2u, (Term[]){pred2(AR_LESS, ar_num(3), ar_num(2)), qa}, (u8[]){0u, 0u});
    FolClause *d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(2u, (Term[]){pred2(AR_LESS, ar_num(2), ar_num(3)), qa}, (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && taut);
    fol_clause_free(c);
    // f(a) = f(a) + 1 is false: dropped when positive, a tautology when
    // negated; f(a) < f(a) + 1 holds.
    Term shifted = pred2(FOL_LAB_EQ, fa, ar_sum(fa, ar_num(1)));
    c = ar_clause(2u, (Term[]){shifted, qa}, (u8[]){0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(2u, (Term[]){shifted, qa}, (u8[]){1u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && taut);
    fol_clause_free(c);
    c = ar_clause(1u, (Term[]){pred2(AR_LESS, fa, ar_sum(ar_num(1), fa))}, (u8[]){0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && taut);
    fol_clause_free(c);
    // 2 * X = 5 has no integer solution; 2 * X = 6 does.
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, ar_prod(ar_num(2), v(0)), ar_num(5)),
                               pred1(P_Q, v(0))}, (u8[]){0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, ar_prod(ar_num(2), v(0)), ar_num(6)),
                               pred1(P_Q, v(0))}, (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/arith-lone-variable");
  {
    ar_setup();
    u8 taut = 0u;
    // X = f(Y) | Q(Y) => Q(Y); X = Y | R(X, Z) => R(X, Z) (Y is alone);
    // X = f(X) | Q(Y) and X = a | Q(X) stay.
    FolClause *c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), pred1(L_f, v(1))),
                                          pred1(P_Q, v(1))}, (u8[]){0u, 0u});
    FolClause *d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), v(1)), pred2(P_R, v(0), v(2))},
                  (u8[]){0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_R);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), pred1(L_f, v(0))), pred1(P_Q, v(1))},
                  (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)), pred1(P_Q, v(0))}, (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    // X != a is no lone positive side.
    c = ar_clause(1u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a))}, (u8[]){1u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    // X = a | X = f(Y) | Q(Y) => Q(Y): two values miss an infinite domain;
    // X = a | X = b alone is false.
    c = ar_clause(3u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)), pred2(FOL_LAB_EQ, pred1(L_f, v(1)), v(0)),
                               pred1(P_Q, v(1))}, (u8[]){0u, 0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)), pred2(FOL_LAB_EQ, v(0), k(L_b))},
                  (u8[]){0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 0u && !taut);
    fol_clause_free(c);
    fol_clause_free(d);
    // X = a | X != b and X = a | X = f(X) keep X bound elsewhere.
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)), pred2(FOL_LAB_EQ, v(0), k(L_b))},
                  (u8[]){0u, 1u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)), pred2(FOL_LAB_EQ, v(0), pred1(L_f, v(0)))},
                  (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    // ~(a < X + b) fails once X is large (ARI603_1's last step);
    // X < a | 2 * X < b | Q(Y) => Q(Y), both failing for X large.
    c = ar_clause(1u, (Term[]){pred2(AR_LESS, k(L_a), ar_sum(v(0), k(L_b)))}, (u8[]){1u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 0u && !taut);
    fol_clause_free(c);
    fol_clause_free(d);
    c = ar_clause(3u, (Term[]){pred2(AR_LESS, v(0), k(L_a)),
                               pred2(AR_LESS, ar_prod(ar_num(2), v(0)), k(L_b)),
                               pred1(P_Q, v(1))}, (u8[]){0u, 0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    // a < X | X = b | Q(Y) => Q(Y): X small misses b too.
    c = ar_clause(3u, (Term[]){pred2(AR_LESS, k(L_a), v(0)), pred2(FOL_LAB_EQ, v(0), k(L_b)),
                               pred1(P_Q, v(1))}, (u8[]){0u, 0u, 0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q);
    fol_clause_free(c);
    fol_clause_free(d);
    // X < a | b < X bounds X from both sides (true for b < a); X < f(X),
    // X * X < a, X < a | Q(X) and X < a | X != b keep X.
    c = ar_clause(2u, (Term[]){pred2(AR_LESS, v(0), k(L_a)), pred2(AR_LESS, k(L_b), v(0))},
                  (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    c = ar_clause(1u, (Term[]){pred2(AR_LESS, v(0), pred1(L_f, v(0)))}, (u8[]){0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    c = ar_clause(1u, (Term[]){pred2(AR_LESS, ar_prod(v(0), v(0)), k(L_a))}, (u8[]){0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    c = ar_clause(2u, (Term[]){pred2(AR_LESS, v(0), k(L_a)), pred1(P_Q, v(0))}, (u8[]){0u, 0u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
    c = ar_clause(2u, (Term[]){pred2(AR_LESS, v(0), k(L_a)), pred2(FOL_LAB_EQ, v(0), k(L_b))},
                  (u8[]){0u, 1u});
    CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
    fol_clause_free(c);
  }

  TEST_BEGIN("fol/arith-precedence");
  {
    ar_setup();
    u32 prec[256];
    for (u32 i = 0; i < 256u; i++) {
      prec[i] = i;
    }
    fol_arith_order(prec, 256u, 0u);
    // Numerals, then operations, then every other symbol in its old order.
    CHECK(prec[ar_lab(7)] < prec[AR_SUM] && prec[ar_lab(0)] < prec[AR_LESS]);
    CHECK(prec[AR_SUM] < prec[P_Q] && prec[AR_LESS] < prec[L_a]);
    CHECK(prec[P_Q] < prec[L_a] && prec[L_a] < prec[L_f] && prec[L_f] < prec[200]);
    // A numeral the evaluation creates joins the numerals.
    u8 taut = 0u;
    FolClause *c = ar_clause(1u, (Term[]){pred1(P_Q, ar_sum(ar_num(3), ar_num(3)))}, (u8[]){0u});
    FolClause *d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && prec[ar_lab(6)] < prec[AR_PROD] && prec[ar_lab(6)] < prec[P_Q]);
    fol_clause_free(c);
    fol_clause_free(d);
    u8 distinct = 1u;
    for (u32 i = 0; i < 256u; i++) {
      for (u32 j = i + 1u; j < 256u; j++) {
        distinct &= (prec[i] != prec[j]);
      }
    }
    CHECK(distinct);
    // Once the table is released, new numerals leave it alone.
    fol_arith_order(NULL, 0u, 0u);
    u32 before = prec[ar_lab(9)];
    c = ar_clause(1u, (Term[]){pred1(P_Q, ar_sum(ar_num(2), ar_num(7)))}, (u8[]){0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && prec[ar_lab(9)] == before);
    fol_clause_free(c);
    fol_clause_free(d);
    // Vampire's order: 0 < 1 < -1 < 2 < operations < symbols < negation.
    for (u32 i = 0; i < 256u; i++) {
      prec[i] = i;
    }
    fol_arith_num(ar_lab(-1), &(FolArNum){FOL_AR_INT, -1, 1});
    fol_arith_order(prec, 256u, 1u);
    CHECK(prec[ar_lab(0)] < prec[ar_lab(1)] && prec[ar_lab(1)] < prec[ar_lab(-1)]);
    CHECK(prec[ar_lab(-1)] < prec[ar_lab(2)] && prec[ar_lab(2)] < prec[ar_lab(7)]);
    CHECK(prec[ar_lab(7)] < prec[AR_SUM] && prec[AR_SUM] < prec[P_Q] && prec[P_Q] < prec[L_a]);
    CHECK(prec[AR_LESS] > prec[AR_SUM] && prec[200] < prec[AR_NEG]);
    fol_arith_order(NULL, 0u, 0u);
  }

  TEST_BEGIN("fol/arith-polynomials-by-age");
  {
    // A lane that follows Vampire writes a sum by the age of its monomials
    // and c * m with the symbol "c times".
    ar_setup();
    enum { INT = FOL_AR_INT + 1 };
    fol_set_number_sorts(P_P, FOL_NUM_DECLARED | INT);
    fol_set_number_sorts(P_R, FOL_NUM_DECLARED | INT | INT << 2);
    fol_set_number_sorts(L_f, FOL_NUM_DECLARED | INT | (u64)INT << FOL_NUM_VALUE);
    u32 prec[256];
    Term a = k(L_a), b = k(L_b), c = k(L_c), fa = pred1(L_f, a);
    // NEW starts a lane; out 0: the term stands as it is.
    enum { NEW = 1 };
    const struct { u8 fresh; Term in, out; } step[] = {
      {NEW, b, 0},
      {0, ar_sum(a, b), ar_sum(b, a)},
      {0, ar_sum(b, a), 0},
      // The value f(a) is made after c, though f(a) was read before it.
      {0, ar_sum(fa, c), ar_sum(c, fa)},
      // The inner sum's monomials are made first, then the one added to it.
      {NEW, ar_sum(a, ar_sum(b, c)), ar_sum(b, ar_sum(c, a))},
      {0, ar_sum(ar_sum(a, b), c), ar_sum(b, ar_sum(c, a))},
      // A numeral is a monomial like any other.
      {NEW, ar_sum(a, ar_num(1)), 0},
      {0, ar_sum(ar_num(1), a), ar_sum(a, ar_num(1))},
      {NEW, ar_sum(ar_num(1), a), 0},
      {0, ar_sum(ar_sum(a, ar_num(1)), ar_num(1)), ar_sum(ar_num(2), a)},
      // Factors by age too, applications before variables.
      {NEW, ar_prod(b, a), 0},
      {0, ar_prod(a, b), ar_prod(b, a)},
      {0, ar_prod(v(0u), a), ar_prod(a, v(0u))},
      {NEW, ar_prod(ar_num(2), a), pred1(ar_times_lab(2), a)},
      {0, pred1(ar_times_lab(2), a), 0},
      {0, ar_prod(ar_num(3), pred1(ar_times_lab(2), a)), pred1(ar_times_lab(6), a)},
      {0, ar_prod(ar_num(2), ar_sum(b, a)),
       ar_sum(pred1(ar_times_lab(2), a), pred1(ar_times_lab(2), b))},
      {0, pred1(AR_NEG, a), pred1(ar_times_lab(-1), a)},
      {0, ar_sum(a, pred1(AR_NEG, a)), ar_num(0)},
      {0, ar_prod(ar_sum(a, b), ar_sum(a, b)), 0},
    };
    for (u32 i = 0u; i < sizeof step / sizeof step[0]; i++) {
      if (step[i].fresh) {
        for (u32 l = 0u; l < 256u; l++) {
          prec[l] = l;
        }
        fol_arith_order(prec, 256u, 1u);
      }
      FolClause *cl = ar_clause(1u, (Term[]){pred1(P_P, step[i].in)}, (u8[]){0u});
      FolClause *d = fol_arith_polyeval(cl);
      if ((d == NULL) != (step[i].out == 0) ||
          (d != NULL && !term_eq_struct(d->lits[0].atom, pred1(P_P, step[i].out)))) {
        fprintf(stderr, "  step %u: ", i);
        cnf_trace_term(d == NULL ? cl->lits[0].atom : d->lits[0].atom, stderr);
        fputc('\n', stderr);
      }
      CHECK(step[i].out == 0 ? d == NULL
                             : d != NULL && term_eq_struct(d->lits[0].atom, pred1(P_P, step[i].out)));
      fol_clause_free(d);
      fol_clause_free(cl);
    }
    // "c times" is newer than every other symbol, below the negation.
    CHECK(prec[ar_times_lab(2)] > prec[L_f] && prec[ar_times_lab(6)] > prec[ar_times_lab(2)] &&
          prec[ar_times_lab(6)] < prec[AR_NEG]);
    // The other rules read it: 2 (3) is 6 and 2 (X) = 6 solves to 3.
    u8         taut = 0u;
    FolClause *cl = ar_clause(1u, (Term[]){pred1(P_P, pred1(ar_times_lab(2), ar_num(3)))}, (u8[]){0u});
    FolClause *d = fol_arith_simplify(cl, &taut);
    CHECK(d != NULL && term_eq_struct(d->lits[0].atom, pred1(P_P, ar_num(6))));
    fol_clause_free(d);
    fol_clause_free(cl);
    cl = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, pred1(ar_times_lab(2), v(0u)), ar_num(6)), pred1(P_P, v(0u))},
                   (u8[]){1u, 0u});
    d = fol_arith_gve(cl);
    CHECK(d != NULL && d->n_lits == 1u && term_eq_struct(d->lits[0].atom, pred1(P_P, ar_num(3))));
    fol_clause_free(d);
    fol_clause_free(cl);
    // An order alone is no change, but a lone number beside it is one
    // (PolynomialEvaluation.cpp:57-78).
    fol_arith_order(prec, 256u, 1u);
    cl = ar_clause(1u, (Term[]){pred1(P_P, b)}, (u8[]){0u});
    CHECK(fol_arith_polyeval(cl) == NULL);
    fol_clause_free(cl);
    cl = ar_clause(1u, (Term[]){pred1(P_P, ar_sum(a, b))}, (u8[]){0u});
    CHECK(fol_ar_polyeval(cl, 1u) == NULL);
    fol_clause_free(cl);
    cl = ar_clause(1u, (Term[]){pred2(P_R, a, ar_sum(a, b))}, (u8[]){0u});
    d = fol_ar_polyeval(cl, 1u);
    CHECK(d != NULL && term_eq_struct(d->lits[0].atom, pred2(P_R, a, ar_sum(b, a))));
    fol_clause_free(d);
    fol_clause_free(cl);
    // A variable is a monomial only where a number stands, and one of $real
    // has no part in the order of $int.
    for (u32 k = 0u; k < 3u; k++) {
      u32 sort = (u32[]){0u, FOL_AR_INT + 1u, FOL_AR_REAL + 1u}[k];
      fol_set_tyeq_range(20u, 22u);
      fol_set_number_sorts(P_P, FOL_NUM_DECLARED | sort);
      fol_set_number_sorts(P_Q, FOL_NUM_DECLARED | (FOL_AR_INT + 1u));
      fol_arith_order(prec, 256u, 1u);
      cl = ar_clause(2u, (Term[]){pred1(P_P, v(0u)), pred1(P_Q, ar_sum(v(1u), v(2u)))}, (u8[]){0u, 0u});
      CHECK(fol_arith_polyeval(cl) == NULL);
      fol_clause_free(cl);
      cl = ar_clause(1u, (Term[]){pred1(P_Q, ar_sum(v(1u), v(0u)))}, (u8[]){0u});
      d = fol_arith_polyeval(cl);
      CHECK(k == 1u ? d != NULL && term_eq_struct(d->lits[0].atom, pred1(P_Q, ar_sum(v(0u), v(1u)))) : d == NULL);
      fol_clause_free(d);
      fol_clause_free(cl);
    }
    fol_set_tyeq_range(0u, 0u);
    fol_arith_order(NULL, 0u, 0u);
  }

  TEST_BEGIN("fol/arith-literal-order");
  {
    // With arithmetic registered, a comparison literal lies below an
    // equality literal under sup_on, which lies below other predicates;
    // without it the comparison is an ordinary predicate again.
    ar_setup();
    u32 w[256], p[256];
    for (u32 i = 0; i < 256u; i++) {
      w[i] = 1u;
      p[i] = i;
    }
    KboConfig kc = { .weights = w, .precedence = p, .n_labels = 256u, .var_weight = 1u };
    CnfState *s = cnf_init(16);
    cnf_set_kbo(s, &kc);
    cnf_set_sup(s, 1u);
    FolLit lt = { .atom = pred2(AR_LESS, ar_num(0), pred1(L_f, k(L_a))), .sign = 1 };
    FolLit eq = { .atom = pred2(0u, k(L_a), k(L_b)), .sign = 0 };
    FolLit pq = { .atom = pred1(P_Q, k(L_a)), .sign = 0 };
    CHECK(cnf_lit_cmp(s, &lt, &eq) == KBO_LT && cnf_lit_cmp(s, &eq, &lt) == KBO_GT);
    CHECK(cnf_lit_cmp(s, &lt, &pq) == KBO_LT && cnf_lit_cmp(s, &eq, &pq) == KBO_LT);
    fol_arith_reset();
    CHECK(cnf_lit_cmp(s, &lt, &eq) == KBO_GT);
    cnf_free(s);
  }

  TEST_BEGIN("fol/theory-flattening");
  {
    ar_setup();
    Term a = k(L_a), b = k(L_b);
    Term f = pred1(L_f, ar_sum(a, v(0)));
    Term lit = pred2(AR_LESS, f, a);
    FolClause *c = ar_clause(1u, &lit, (u8[]){1u});
    FolClause *d = fol_theory_flatten(c, 5u);
    CHECK(d && d->n_lits == 5u && fol_clause_nvars(d) == 5u);
    if (d && d->n_lits == 5u) {
      Term expected[] = {pred2(AR_LESS, v(1), v(4)), pred2(FOL_LAB_EQ, pred1(L_f, v(2)), v(1)),
                         pred2(FOL_LAB_EQ, ar_sum(v(3), v(0)), v(2)),
                         pred2(FOL_LAB_EQ, a, v(3)), pred2(FOL_LAB_EQ, a, v(4))};
      for (u32 j = 0u; j < 5u; j++) {
        CHECK(d->lits[j].sign && term_eq_struct(d->lits[j].atom, expected[j]));
      }
      CHECK(fol_theory_flatten(d, 0u) == NULL);
    }
    fol_clause_free(d);
    CHECK(fol_theory_flatten(c, 4u) == NULL);
    u32 limit = g_fol_lit_limit;
    g_fol_lit_limit = 4u;
    CHECK(fol_theory_flatten(c, 0u) == NULL);
    g_fol_lit_limit = limit;
    CHECK(c->lits[0].atom == lit);
    c->lits[0].atom = pred2(FOL_LAB_EQ, a, ar_num(0));
    CHECK(fol_theory_flatten(c, 0u) == NULL);
    c->lits[0].atom = pred2(FOL_LAB_EQ, f, ar_num(0));
    d = fol_theory_flatten(c, 0u);
    CHECK(d && d->n_lits == 3u && term_eq_struct(d->lits[0].atom,
          pred2(FOL_LAB_EQ, pred1(L_f, v(1)), ar_num(0))));
    fol_clause_free(d);
    fol_clause_free(c);
    for (u8 norm = 0u; norm < 2u; norm++) {
      CnfState *s = cnf_init(16);
      s->theory_flattening = 1u;
      s->norm_ineq = norm;
      s->gve = 1u;
      cnf_set_input_age(s, 7u);
      Term cmp = pred2(AR_LESS, a, b);
      c = ar_clause(1u, &cmp, (u8[]){0u});
      i32 original = -1;
      i32 id = cnf_add_normalized_input(s, c, 1u, 0u, &original);
      CHECK_EQ(original, 0);
      CHECK_EQ(id, 1 + norm);
      CHECK_EQ(s->trace[1].rule, FOL_INF_THEORY_FLATTENING);
      CHECK_EQ(s->trace[1].parent_a, 0);
      CHECK_EQ(s->cage[1], 7);
      CHECK_EQ(s->cgoal[1], 1);
      if (norm) {
        CHECK_EQ(s->trace[2].rule, FOL_INF_NORM_INEQ);
        CHECK_EQ(s->trace[2].parent_a, 1);
        CHECK_EQ(s->cage[2], 7);
        CHECK_EQ(s->cgoal[2], 1);
      } else {
        CHECK_EQ(s->clauses[1]->n_lits, 3);
        cnf_set_der(s, 1u);
        CHECK_EQ(cnf_der_inputs(s), 0);
        CHECK(cnf_arith_given(s, 1u));
        CHECK(s->n == 4u && s->trace[2].rule == FOL_INF_GVE &&
              s->trace[3].rule == FOL_INF_GVE && s->clauses[3] &&
              term_eq_struct(s->clauses[3]->lits[0].atom, cmp));
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-gaussian-elimination");
  {
    ar_setup();
    // X != Y + 1 | R(X, Y) => R(Y + 1, Y).
    FolClause *c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), ar_sum(v(1), ar_num(1))),
                                          pred2(P_R, v(0), v(1))}, (u8[]){1u, 0u});
    FolClause *d = fol_arith_gve(c);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_R);
    if (d != NULL && d->n_lits == 1u) {
      Term x = term_ctr_at(d->lits[0].atom, 0u), y = term_ctr_at(d->lits[0].atom, 1u);
      CHECK(ar_head(x) == AR_SUM && term_tag(y) == TAG_FVR);
      CHECK(ar_head(x) == AR_SUM && term_ctr_at(x, 0u) == y &&
            ar_head(term_ctr_at(x, 1u)) == ar_lab(1));
    }
    fol_clause_free(c);
    fol_clause_free(d);
    // 2 * X + 3 != 7 | Q(X) => Q(2): 2 divides 3 - 7.
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, ar_sum(ar_prod(ar_num(2), v(0)), ar_num(3)),
                                     ar_num(7)),
                               pred1(P_Q, v(0))}, (u8[]){1u, 0u});
    d = fol_arith_gve(c);
    CHECK(d != NULL && d->n_lits == 1u && ar_head(d->lits[0].atom) == P_Q &&
          ar_head(term_ctr_at(d->lits[0].atom, 0u)) == ar_lab(2));
    fol_clause_free(c);
    fol_clause_free(d);
    // 2 * X != f(a) | Q(X): 2 does not divide f(a)'s coefficient over $int.
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, ar_prod(ar_num(2), v(0)), pred1(L_f, k(L_a))),
                               pred1(P_Q, v(0))}, (u8[]){1u, 0u});
    CHECK(fol_arith_gve(c) == NULL);
    fol_clause_free(c);
    // X != f(X) + 1 | Q(X): X occurs in the rest.
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), ar_sum(pred1(L_f, v(0)), ar_num(1))),
                               pred1(P_Q, v(0))}, (u8[]){1u, 0u});
    CHECK(fol_arith_gve(c) == NULL);
    fol_clause_free(c);
    // X != f(Y) | R(X, Y) in an uninterpreted sort goes only as in Vampire.
    FolInference by = FOL_INF_GVE;
    u8 gone = 1u;
    u32 lo = g_fol_tyeq_lo, hi = g_fol_tyeq_hi;
    g_fol_tyeq_lo = 900u;
    g_fol_tyeq_hi = 901u;
    c = ar_clause(2u, (Term[]){pred2(900u, v(0), pred1(L_f, v(1))),
                               pred2(P_R, v(0), v(1))}, (u8[]){1u, 0u});
    CHECK(fol_arith_gve(c) == NULL);
    d = fol_arith_gve_step(c, &by, &gone);
    CHECK(by == FOL_INF_REFLEX && gone == 0u);
    CHECK(d != NULL && d->n_lits == 1u &&
          term_eq_struct(d->lits[0].atom, pred2(P_R, pred1(L_f, v(1)), v(1))));
    fol_clause_free(c);
    fol_clause_free(d);
    g_fol_tyeq_lo = lo;
    g_fol_tyeq_hi = hi;
    // X + 1 != Y | R(X, Y): the first side's variable comes first, X = Y - 1.
    c = ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, ar_sum(v(0), ar_num(1)), v(1)),
                               pred2(P_R, v(0), v(1))}, (u8[]){1u, 0u});
    d = fol_arith_gve_step(c, &by, NULL);
    CHECK(by == FOL_INF_GVE && d != NULL && d->n_lits == 1u &&
          term_tag(term_ctr_at(d->lits[0].atom, 1u)) == TAG_FVR);
    fol_clause_free(c);
    fol_clause_free(d);
  }

  TEST_BEGIN("fol/arith-gaussian-to-the-end");
  {
    // X != a | Y != b | R(X, Y): one cautious step takes both, and the
    // selected clause stays beside R(a, b).
    ar_setup();
    CnfState *s = cnf_init(32);
    s->gve = 2u;
    s->ev_exact = 1u;
    cnf_set_discount(s, 0u);
    CHECK_EQ(cnf_add_clause(s, ar_clause(3u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)),
                                                      pred2(FOL_LAB_EQ, v(1), k(L_b)),
                                                      pred2(P_R, v(0), v(1))}, (u8[]){1u, 1u, 0u})), 0);
    CHECK_EQ(cnf_gve_cautious(s, 0u), 0u);
    CHECK_EQ(s->n, 3u);
    if (s->n == 3u) {
      CHECK(s->clauses[0] != NULL && s->clauses[1] == NULL && s->clauses[2] != NULL);
      CHECK(s->clauses[2] != NULL && s->clauses[2]->n_lits == 1u &&
            term_eq_struct(s->clauses[2]->lits[0].atom, pred2(P_R, k(L_a), k(L_b))));
      CHECK_EQ(s->trace[1].parent_a, 0u);
      CHECK_EQ(s->trace[2].parent_a, 1u);
      CHECK_EQ(s->cage[2], s->cage[0]);
    }
    cnf_free(s);
    // X != a | R(Y, Z): the variables that stay keep their numbers, and no
    // literal changed, so the shorter clause replaces the selected one.
    s = cnf_init(32);
    s->gve = 2u;
    s->ev_exact = s->keep_vars = 1u;
    cnf_set_discount(s, 0u);
    CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){pred2(FOL_LAB_EQ, v(0), k(L_a)),
                                                      pred2(P_R, v(1), v(2))}, (u8[]){1u, 0u})), 0);
    CHECK_EQ(cnf_gve_cautious(s, 0u), 1u);
    CHECK(s->n == 2u && s->clauses[0] == NULL && s->clauses[1] != NULL &&
          term_eq_struct(s->clauses[1]->lits[0].atom, pred2(P_R, v(1), v(2))));
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-gaussian-modes");
  {
    ar_setup();
    for (u8 mode = 0u; mode <= 3u; mode++) {
      for (u8 used = 0u; used < 2u; used++) {
        CnfState *s = cnf_init(32);
        s->gve = mode;
        cnf_set_discount(s, 0u);
        Term pivot = pred2(FOL_LAB_EQ, ar_sum(v(0), ar_num(1)), ar_num(3));
        Term body = pred1(P_Q, used ? v(0) : k(L_a));
        CHECK_EQ(cnf_add_clause(s, ar_clause(2u, (Term[]){pivot, body}, (u8[]){1u, 0u})), 0);
        CHECK_EQ(cnf_arith_given(s, 0u), mode < 2u);
        if (mode >= 2u) {
          CHECK_EQ(cnf_gve_cautious(s, 0u), mode == 2u && !used);
        }
        CHECK_EQ(s->clauses[0] != NULL, mode == 3u || (mode == 2u && used));
        CHECK_EQ(s->n, mode == 3u ? 1u : 2u);
        if (s->n == 2u) {
          CHECK_EQ(s->trace[1].rule, FOL_INF_GVE);
          CHECK_EQ(s->trace[1].parent_a, 0u);
          CHECK(s->clauses[1] && s->clauses[1]->n_lits == 1u &&
                term_eq_struct(s->clauses[1]->lits[0].atom, used ? pred1(P_Q, ar_num(2)) : body));
        }
        cnf_free(s);
      }
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-constrained-resolution");
  {
    ar_setup();
    Term a = k(L_a), b = k(L_b), one = ar_num(1);
    Term diagonal = pred2(AR_LESS, v(0), v(0));
    Term bound = pred2(AR_LESS, one, a);
    for (u32 mode = 0u; mode < 8u; mode++) {
      CnfState *s = cnf_init(64);
      s->idx_on = mode & 1u;
      s->uwa_unit = mode >= 2u;
      s->no_br = mode >= 6u;
      Term other = mode == 4u ? pred2(AR_LESS, b, a) : diagonal;
      for (u32 i = 0u; i < 2u; i++) {
        u8 neg = (i ^ (mode >> 1)) & 1u;
        CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){neg ? other : bound}, &neg)) >= 0);
      }
      cnf_run(s);
      u32 found = 0u;
      for (u32 i = 0; i < s->n; i++) {
        if (s->trace[i].rule != FOL_INF_CONSTRAINED_RESOLUTION) {
          continue;
        }
        found++;
        CHECK(s->trace[i].parent_a + s->trace[i].parent_b == 1u);
        FolClause *d = s->clauses[i];
        CHECK(d && d->n_lits == 1u && d->lits[0].sign && fol_atom_is_eq(d->lits[0].atom));
        if (d && d->n_lits == 1u && fol_atom_is_eq(d->lits[0].atom)) {
          Term l = term_ctr_at(d->lits[0].atom, 0u);
          Term r = term_ctr_at(d->lits[0].atom, 1u);
          Term rhs = mode == 4u ? b : a;
          CHECK((kbo_eq(l, one) && kbo_eq(r, rhs)) || (kbo_eq(r, one) && kbo_eq(l, rhs)));
        }
      }
      CHECK_EQ(found, mode >= 2u && mode < 6u);
      cnf_free(s);
    }
    CnfState *s = cnf_init(64);
    cnf_set_avatar(s, 1u);
    s->uwa_unit = 1u;
    s->idx_on = 1u;
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &bound, (u8[]){0u})), 0);
    CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &diagonal, (u8[]){1u})), 1);
    u32 guards[2];
    for (u32 j = 0u; j < 2u; j++) {
      guards[j] = cnf_guard_alloc(s, 1u);
      s->cassume[j] = cnf_aset_intern(s, &guards[j], 1u);
    }
    s->cstale[0] = 1u;
    cnf_gen_uwa_unit(s, 1u);
    CHECK_EQ(s->n, 2u);
    s->cstale[0] = 0u;
    s->sos_on = 1u;
    cnf_gen_uwa_unit(s, 1u);
    CHECK_EQ(s->n, 2u);
    s->sos_on = 0u;
    cnf_gen_uwa_unit(s, 1u);
    CHECK_EQ(s->n, 3u);
    if (s->n == 3u) {
      CHECK_EQ(s->cassume[2], cnf_aset_intern(s, guards, 2u));
      CHECK_EQ(s->trace[2].rule, FOL_INF_CONSTRAINED_RESOLUTION);
    }
    cnf_free(s);
    Term pair[2];
    CHECK(!cnf_uwa_mismatch(pred2(AR_LESS, a, b), diagonal, 1u, pair));
    CHECK(!cnf_uwa_mismatch(pred2(AR_LESS, one, ar_num(2)), diagonal, 1u, pair));
    CHECK(!cnf_uwa_mismatch(bound, pred2(AR_LESS, b, one), 0u, pair));
    CHECK(!cnf_uwa_mismatch(bound, pred2(AR_LESS, v(0), v(1)), 1u, pair));
    CHECK(!cnf_uwa_mismatch(bound, bound, 0u, pair));
    CHECK(cnf_uwa_mismatch(pred2(AR_LESS, a, ar_sum(b, one)), diagonal, 1u, pair));
    fol_arith_op(AR_LESS, FOL_AR_RAT, FOL_AR_LESS);
    CHECK(!cnf_uwa_mismatch(bound, diagonal, 1u, pair));
    ar_setup();
  }

  TEST_BEGIN("fol/arith-constrained-superposition");
  {
    ar_setup();
    u32 w[256], p[256];
    for (u32 i = 0u; i < 256u; i++) {
      w[i] = 1u;
      p[i] = i;
    }
    p[P_R] = 300u;
    KboConfig kc = {.weights = w, .precedence = p, .n_labels = 256u, .var_weight = 1u};
    Term a = k(L_a), fa = pred1(L_f, a), two = ar_num(2);
    Term ground = pred2(FOL_LAB_EQ, pred2(P_R, two, fa), a);
    Term pair[2], root = term_ctr_at(ground, 0u);
    CHECK(!cnf_uwa_match(pred2(P_R, v(0), fa), root, &(FolSubst){0}, pair));
    CHECK(!cnf_uwa_match(pred2(P_R, fa, two), root, &(FolSubst){0}, pair));
    CHECK(!cnf_uwa_match(pred2(P_R, two, a), root, &(FolSubst){0}, pair));
    CHECK(!cnf_uwa_match(pred2(P_R, ar_num(1), fa), root, &(FolSubst){0}, pair));
    CHECK(!cnf_uwa_match(ar_sum(two, two), ar_sum(two, fa), &(FolSubst){0}, pair));
    CHECK(!cnf_uwa_match(pred2(P_R, two, pred1(L_f, two)), root, &(FolSubst){0}, pair));
    CHECK(cnf_uwa_match(pred2(P_R, ar_sum(v(0), ar_num(1)), v(0)), pred2(P_R, fa, two),
                        &(FolSubst){0}, pair));
    CHECK(teq(pair[0], fa) && teq(pair[1], ar_sum(two, ar_num(1))));
    Term base = pred2(FOL_LAB_EQ, ar_num(1), pred2(P_R, v(0), ar_num(0)));
    Term recur = pred2(FOL_LAB_EQ, ar_prod(v(1), pred2(P_R, v(1), v(0))),
                       pred2(P_R, v(1), ar_sum(v(0), ar_num(1))));
    Term cond = pred2(AR_LESS, v(0), ar_num(0));
    for (u32 mode = 0; mode < 8u; mode++) {
      u8 successor = mode >= 4u;
      CnfState *s = cnf_init(64);
      cnf_set_retain_dead(s);
      cnf_set_kbo(s, &kc);
      cnf_set_sup(s, 1u);
      cnf_set_fd(s, 2u);
      cnf_set_bd(s, 2u);
      s->idx_on = mode & 1u;
      s->uwa_sup = 1u;
      FolClause *t = successor ? ar_clause(2u, (Term[]){recur, cond}, (u8[]){0u, 0u})
                               : ar_clause(1u, &base, (u8[]){0u});
      CHECK_EQ(cnf_add_active_axiom(s, t), 0);
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &ground, (u8[]){0u})), 1);
      cnf_set_avatar(s, 1u);
      u32 guards[2];
      for (u32 j = 0u; j < 2u; j++) {
        guards[j] = cnf_guard_alloc(s, 1u);
        s->cassume[j] = cnf_aset_intern(s, &guards[j], 1u);
      }
      u32 both = cnf_aset_intern(s, guards, 2u);
      u32 given = (mode >> 1) & 1u;
      g_fol_ar_hooks.integer_only = 0u;
      cnf_gen_uwa_sup(s, given);
      CHECK_EQ(s->n, 2u);
      g_fol_ar_hooks.integer_only = 1u;
      s->cstale[1u - given] = 1u;
      cnf_gen_uwa_sup(s, given);
      CHECK_EQ(s->n, 2u);
      s->cstale[1u - given] = 0u;
      s->sos_on = 1u;
      cnf_gen_uwa_sup(s, given);
      CHECK_EQ(s->n, 2u);
      s->sos_on = 0u;
      cnf_gen_uwa_sup(s, given);
      const FolClause *d = cnf_clause_at(s, 2u);
      CHECK(d && d->n_lits == 2u + successor);
      if (d && d->n_lits == 2u + successor) {
        CHECK_EQ(s->trace[2].rule, FOL_INF_CONSTRAINED_SUPERPOSITION);
        CHECK_EQ(s->trace[2].parent_a, 0u);
        CHECK_EQ(s->trace[2].parent_b, 1u);
        CHECK_EQ(s->cassume[2], both);
        Term value = successor ? ar_prod(two, pred2(P_R, two, v(0))) : ar_num(1);
        Term exp = successor ? ar_sum(v(0), ar_num(1)) : ar_num(0);
        CHECK(!d->lits[successor].sign && teq(d->lits[successor].atom, pred2(FOL_LAB_EQ, value, a)));
        CHECK(d->lits[successor + 1u].sign &&
              teq(d->lits[successor + 1u].atom, successor ? pred2(FOL_LAB_EQ, fa, exp)
                                                         : pred2(FOL_LAB_EQ, exp, fa)));
        if (successor) {
          CHECK(!d->lits[0].sign && teq(d->lits[0].atom, cond));
          CHECK(s->n >= 4u && s->trace[3].rule == FOL_INF_GVE && s->trace[3].parent_a == 2u);
          CHECK(s->n >= 4u && s->cassume[3] == both && s->cnvars[3] == 0u);
        }
      }
      cnf_free(s);
    }
    ar_setup();
  }

  TEST_BEGIN("fol/arith-ground-refute");
  {
    // Ground literals refuted by linear arithmetic, with the core that the
    // refutation uses; a, b, c, d are $int constants by their comparisons.
    ar_setup();
    Term a = k(L_a), b = k(L_b), c = k(L_c), d = k(L_d);
    u32 core[64];
    // a < b, b < c, ~(a < c), and d < a, which the refutation does not need.
    FolLit l1[4] = {{pred2(AR_LESS, a, b), 0}, {pred2(AR_LESS, b, c), 0},
                    {pred2(AR_LESS, a, c), 1}, {pred2(AR_LESS, d, a), 0}};
    u32 n = fol_arith_refute(l1, 4u, core);
    CHECK_EQ(n, 3u);
    CHECK(n == 3u && core[0] == 0u && core[1] == 1u && core[2] == 2u);
    CHECK_EQ(fol_arith_refute(l1, 2u, core), 0u);
    CHECK_EQ(fol_arith_refute(l1 + 3, 1u, core), 0u);
    // No integer lies strictly between a and a + 1.
    FolLit l2[2] = {{pred2(AR_LESS, a, b), 0}, {pred2(AR_LESS, b, ar_sum(a, ar_num(1))), 0}};
    CHECK_EQ(fol_arith_refute(l2, 2u, core), 2u);
    // 2 * a = 2 * b + 1 has no integer solution.
    FolLit l3[1] = {{pred2(FOL_LAB_EQ, ar_prod(ar_num(2), a),
                           ar_sum(ar_prod(ar_num(2), b), ar_num(1))), 0}};
    CHECK_EQ(fol_arith_refute(l3, 1u, core), 1u);
    // a <= b, b <= a and a != b.
    FolLit l4[3] = {{pred2(FOL_LAB_EQ, a, b), 1}, {pred2(AR_LESS, b, a), 1},
                    {pred2(AR_LESS, a, b), 1}};
    CHECK_EQ(fol_arith_refute(l4, 3u, core), 3u);
    CHECK_EQ(fol_arith_refute(l4, 2u, core), 0u);
    // f(a) + f(a) = 7 equates an unknown to 7/2; f(a) is one unknown.
    Term fa = pred1(L_f, a);
    FolLit l5[2] = {{pred2(FOL_LAB_EQ, ar_sum(fa, fa), ar_num(7)), 0}, {pred2(AR_LESS, a, fa), 0}};
    CHECK_EQ(fol_arith_refute(l5, 2u, core), 1u);
    CHECK(core[0] == 0u);
    // A literal that is no arithmetic comparison is not read.
    FolLit l6[1] = {{pred1(P_Q, a), 0}};
    CHECK(!fol_arith_theory_lit(l6[0]));
    CHECK_EQ(fol_arith_refute(l6, 1u, core), 0u);
    // a = c joins two unknowns: a < b, b < c, c = a.
    FolLit l7[3] = {{pred2(AR_LESS, a, b), 0}, {pred2(AR_LESS, b, c), 0},
                    {pred2(FOL_LAB_EQ, c, a), 0}};
    CHECK_EQ(fol_arith_theory_lit(l7[2]), 1u);
    CHECK_EQ(fol_arith_refute(l7, 3u, core), 3u);
    // a < b over $int and b < a over $rat: an element's value in one sort
    // says nothing of its value in another, so a is two unknowns.
    fol_arith_op(AR_RLESS, FOL_AR_RAT, FOL_AR_LESS);
    FolLit l8[2] = {{pred2(AR_LESS, a, b), 0}, {pred2(AR_RLESS, b, a), 0}};
    CHECK_EQ(fol_arith_refute(l8, 2u, core), 0u);
    FolLit l9[2] = {{pred2(AR_RLESS, a, b), 0}, {pred2(AR_RLESS, b, a), 0}};
    CHECK_EQ(fol_arith_refute(l9, 2u, core), 2u);
    // a * c != b * c with a = b: the row (a - b) * c = 0 refutes them, which
    // no linear reading of the unknowns a * c and b * c does.
    FolLit l10[2] = {{pred2(FOL_LAB_EQ, ar_prod(a, c), ar_prod(b, c)), 1}, {pred2(FOL_LAB_EQ, a, b), 0}};
    CHECK_EQ(fol_arith_refute(l10, 2u, core), 2u);
    // f(b) = d * f(c), f(c) = c * f(a), e = d * c and f(b) != e * f(a), the
    // shape of an unfolded factorial: d * f(c) = d * c * f(a) = e * f(a).
    Term fb = pred1(L_f, b), fc = pred1(L_f, c), e = k(2002u);
    FolLit l11[4] = {{pred2(FOL_LAB_EQ, fb, ar_prod(e, fa)), 1},
                     {pred2(FOL_LAB_EQ, fb, ar_prod(d, fc)), 0},
                     {pred2(FOL_LAB_EQ, fc, ar_prod(c, fa)), 0},
                     {pred2(FOL_LAB_EQ, e, ar_prod(d, c)), 0}};
    CHECK_EQ(fol_arith_refute(l11, 4u, core), 4u);
    CHECK_EQ(fol_arith_refute(l11, 3u, core), 0u);
  }

  TEST_BEGIN("fol/arith-theory-check");
  {
    // a < b, b < c, ~(a < c) as input units: no inference applies, the
    // theory check refutes them through the arithmetic tautology
    // ~(a < b) | ~(b < c) | a < c.
    ar_setup();
    Term a = k(L_a), b = k(L_b), c = k(L_c);
    CnfState *s = cnf_init(4096);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, b)}, (u8[]){0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, b, c)}, (u8[]){0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, c)}, (u8[]){1u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    u32 lemmas = 0u;
    for (u32 i = 0; i < s->n; i++) {
      lemmas += (s->trace[i].rule == FOL_INF_ARITH);
    }
    CHECK_EQ(lemmas, 1u);
    cnf_free(s);
    // Under AVATAR, b < a | c < a splits; a + 1 < b refutes the first
    // branch and a < c the second, each by arithmetic alone.
    s = cnf_init(4096);
    cnf_set_avatar(s, 1u);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred2(AR_LESS, b, a), pred2(AR_LESS, c, a)},
                                      (u8[]){0u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, ar_sum(a, ar_num(1)), b)},
                                      (u8[]){0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, c)}, (u8[]){0u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    CHECK_EQ(s->n_refut, 2u);
    cnf_free(s);
    // Without arithmetic the same units saturate.
    fol_arith_reset();
    s = cnf_init(4096);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, b)}, (u8[]){0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, b, c)}, (u8[]){0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, c)}, (u8[]){1u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    cnf_free(s);
  }

  TEST_BEGIN("fol/arith-smt-check");
  {
    // AVATAR modulo arithmetic (cnf_set_smt, Vampire's sas=z3): the split
    // b < a | c < a and the units a + 1 < b, a < c. The model-level check
    // reads each branch's component with the units before they are given,
    // so both branches close in fewer given clauses than the activation
    // check needs.
    ar_setup();
    Term a = k(L_a), b = k(L_b), c = k(L_c);
    u32 steps[2] = {0u, 0u};
    for (u32 on = 0; on < 2u; on++) {
      CnfState *s = cnf_init(4096);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, (u8)on);
      CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred2(AR_LESS, b, a), pred2(AR_LESS, c, a)},
                                        (u8[]){0u, 0u})) >= 0);
      CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, ar_sum(a, ar_num(1)), b)},
                                        (u8[]){0u})) >= 0);
      CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, c)}, (u8[]){0u})) >= 0);
      CHECK_EQ(cnf_run(s), ATP_PROVED);
      CHECK(on ? s->smt_conflicts > 0u : s->smt_conflicts == 0u);
      steps[on] = s->step;
      cnf_free(s);
    }
    CHECK(steps[1] < steps[0]);
    // b < a | c < a with a < c alone has a model (b < a): no refutation.
    CnfState *s = cnf_init(4096);
    cnf_set_avatar(s, 1u);
    cnf_set_smt(s, 1u);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred2(AR_LESS, b, a), pred2(AR_LESS, c, a)},
                                      (u8[]){0u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred2(AR_LESS, a, c)}, (u8[]){0u})) >= 0);
    CHECK(cnf_run(s) != ATP_PROVED);
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-fixed-polynomial");
  {
    ar_setup();
    Term a = k(L_a), b = k(L_b), zero = ar_num(0), one = ar_num(1);
    Term aa = ar_prod(a, a);
    Term rhs = ar_sum(one, ar_sum(ar_prod(ar_num(2), aa), ar_prod(ar_num(3), ar_prod(aa, aa))));
    for (u32 mode = 0u; mode < 11u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      s->smt_fixed = mode != 1u;
      g_fol_ar_hooks.integer_only = mode != 2u;
      Term atoms[] = {pred2(AR_LESS, a, zero),
                      pred2(AR_LESS, mode == 5u ? one : zero, mode == 6u ? b : a),
                      pred2(FOL_LAB_EQ, mode == 7u ? zero : one, rhs),
                      pred2(AR_LESS, b, zero)};
      for (u32 i = 0u; i < 4u; i++) {
        if (mode == i + 3u && i < 2u) {
          continue;
        }
        CHECK(cnf_add_clause(s, ar_clause(1u, &atoms[i], (u8[]){1u})) >= 0);
      }
      if (mode == 8u) {
        s->cstale[1] = 1u;
      }
      u32 guards[2];
      if (mode >= 9u) {
        for (u32 i = 0u; i < 2u; i++) {
          guards[i] = cnf_guard_alloc(s, i || mode == 10u);
          s->cassume[1u + i] = cnf_aset_intern(s, &guards[i], 1u);
        }
      }
      cnf_smt_check(s);
      if (mode == 9u) {
        CHECK_EQ(s->smt_conflicts, 0u);
        s->model[guards[0]] = 1u;
        s->model_epoch++;
        cnf_smt_check(s);
      }
      u8 closes = mode == 0u || mode >= 9u;
      CHECK_EQ(s->smt_conflicts, closes);
      if (closes) {
        CHECK_EQ(s->n, 8u);
      }
      if (closes && s->n >= 8u) {
        CHECK_EQ(s->trace[4].rule, FOL_INF_ARITH);
        u32 parents = 0u;
        for (u32 i = 5u; i < 8u; i++) {
          CHECK_EQ(s->trace[i].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[i].parent_a, i - 1u);
          if (s->trace[i].parent_b < 3u) {
            parents |= 1u << s->trace[i].parent_b;
          }
        }
        CHECK_EQ(parents, 7u);
        CHECK_EQ(s->cassume[7], mode ? cnf_aset_intern(s, guards, 2u) : 0u);
        if (mode) {
          CHECK(s->n_refut == 1u && s->refut_mask[0] == s->cassume[7]);
        } else {
          CHECK_EQ(s->status, ATP_PROVED);
        }
      }
      cnf_free(s);
    }
    // 1 < a < 3 and b = 3 force a*a*b = 12. Omit the weaker lower bound.
    Term twelve = ar_prod(ar_num(3), ar_sum(ar_num(2), ar_num(2)));
    FolLit units[] = {{pred2(FOL_LAB_EQ, ar_prod(aa, b), twelve), 1u},
                      {pred2(AR_LESS, a, zero), 1u},
                      {pred2(AR_LESS, one, a), 0u},
                      {pred2(AR_LESS, a, ar_num(3)), 0u},
                      {pred2(AR_LESS, b, ar_num(3)), 1u},
                      {pred2(AR_LESS, ar_num(3), b), 1u}};
    u32 core[6] = {0};
    CHECK_EQ(fol_ar_refute(units, 6u, core, 1u), 5u);
    CHECK_EQ(core[0], 0u);
    for (u32 i = 1u; i < 5u; i++) {
      CHECK_EQ(core[i], i + 1u);
    }
    CHECK_EQ(fol_ar_refute(units, 5u, core, 1u), 0u);
    fol_arith_num(ar_lab(4), &(FolArNum){FOL_AR_INT, (fol_ar_i128)1 << 64, 1});
    units[0].atom = pred2(FOL_LAB_EQ, aa, zero);
    units[1].atom = pred2(AR_LESS, a, ar_num(4));
    units[2] = (FolLit){pred2(AR_LESS, ar_num(4), a), 1u};
    CHECK_EQ(fol_ar_refute(units, 3u, core, 1u), 0u);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-signed-product");
  {
    ar_setup();
    Term x = k(L_a), y = k(L_b), m = k(L_c), q = k(L_d);
    Term zero = ar_num(0);
    Term twice = ar_prod(ar_num(2), m);
    Term square = ar_prod(y, y);
    Term product = ar_prod(q, y);
    FolLit mean[] = {{pred2(AR_LESS, x, product), 1u},
                     {pred2(AR_LESS, x, square), 0u},
                     {pred2(AR_LESS, ar_sum(y, q), twice), 1u},
                     {pred2(AR_LESS, m, y), 1u},
                     {pred2(AR_LESS, zero, y), 0u}};
    u32 core[5] = {0};
    CHECK_EQ(fol_ar_refute(mean, 5u, core, FOL_AR_CHECK_FIXED), 0u);
    CHECK_EQ(fol_ar_refute(mean, 5u, core, FOL_AR_CHECK_FIXED | FOL_AR_CHECK_PRODUCT), 5u);
    for (u32 i = 0u; i < 5u; i++) {
      CHECK_EQ(core[i], 4u - i);
      FolLit missing[4];
      u32 n = 0u;
      for (u32 j = 0u; j < 5u; j++) {
        if (i != j) {
          missing[n++] = mean[j];
        }
      }
      u32 partial[4];
      CHECK_EQ(fol_ar_refute(missing, n, partial, FOL_AR_CHECK_PRODUCT), 0u);
    }
    mean[2].atom = pred2(AR_LESS, ar_sum(y, q), m);
    CHECK_EQ(fol_ar_refute(mean, 5u, core, FOL_AR_CHECK_PRODUCT), 0u);
    mean[2].atom = pred2(AR_LESS, ar_sum(y, q), twice);
    mean[1] = (FolLit){pred2(AR_LESS, square, x), 1u};
    CHECK_EQ(fol_ar_refute(mean, 5u, core, FOL_AR_CHECK_PRODUCT), 0u);

    Term atoms[] = {pred2(AR_LESS, y, zero), pred2(AR_LESS, q, zero),
                    pred2(AR_LESS, product, zero)};
    for (u32 mode = 0; mode < 4u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      g_fol_ar_hooks.integer_only = mode != 1u;
      s->smt_product = mode != 0u;
      for (u32 i = 0; i < 3u; i++) {
        CHECK(cnf_add_clause(s, ar_clause(1u, &atoms[i], (u8[]){i < 2u})) >= 0);
      }
      if (mode == 2u) {
        s->cstale[1] = 1u;
      }
      u32 g = cnf_guard_alloc(s, 0u);
      s->cassume[0] = cnf_aset_intern(s, &g, 1u);
      cnf_smt_check(s);
      CHECK_EQ(s->smt_conflicts, 0u);
      s->model[g] = 1u;
      s->model_epoch++;
      cnf_smt_check(s);
      CHECK_EQ(s->smt_conflicts, mode == 3u);
      if (mode == 3u) {
        CHECK(s->n_refut == 1u && s->refut_mask[0] == s->cassume[0]);
        CHECK_EQ(s->trace[3].rule, FOL_INF_ARITH);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-predicate-congruence");
  {
    ar_setup();
    Term c = k(L_c), p = k(L_a), d = k(L_b);
    Term twice = ar_prod(ar_num(2), d);
    Term even = pred2(FOL_LAB_EQ, c, ar_prod(ar_num(2), p));
    Term hi = pred2(AR_LESS, c, twice);
    Term lo = pred2(AR_LESS, ar_sum(twice, ar_num(1)), c);
    for (u32 mode = 0u; mode < 12u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      s->smt_pred = mode != 1u;
      g_fol_ar_hooks.integer_only = mode != 2u;
      Term a = pred2(P_R, c, p);
      Term b = pred2(mode == 6u ? P_Q : P_R, twice, mode == 7u ? d : p);
      Term atoms[] = {even, hi, lo, a, b};
      for (u32 j = 0; j < 5u; j++) {
        if (mode == j + 3u && j < 3u) {
          continue;
        }
        u8 sign = j == 1u || j == 2u || (j == 4u && mode != 8u);
        CHECK(cnf_add_clause(s, ar_clause(1u, &atoms[j], &sign)) >= 0);
      }
      if (mode == 9u) {
        s->cstale[3] = 1u;
      }
      u32 guards[2];
      if (mode >= 10u) {
        for (u32 j = 0u; j < 2u; j++) {
          guards[j] = cnf_guard_alloc(s, j || mode == 11u);
          s->cassume[3u + j] = cnf_aset_intern(s, &guards[j], 1u);
        }
      }
      cnf_smt_check(s);
      if (mode == 10u) {
        CHECK_EQ(s->smt_conflicts, 0u);
        s->model[guards[0]] = 1u;
        s->model_epoch++;
        cnf_smt_check(s);
      }
      u8 closes = mode == 0u || mode >= 10u;
      CHECK_EQ(s->smt_conflicts, closes);
      if (closes && s->n >= 8u) {
        CHECK_EQ(s->trace[5].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[6].rule, FOL_INF_RESOLVE);
        CHECK_EQ(s->trace[7].rule, FOL_INF_RESOLVE);
        CHECK_EQ(s->trace[6].parent_a, 5u);
        CHECK_EQ(s->trace[7].parent_a, 6u);
        CHECK_EQ(s->trace[6].parent_b, 3u);
        CHECK_EQ(s->trace[7].parent_b, 4u);
        CHECK_EQ(s->cassume[7], mode ? cnf_aset_intern(s, guards, 2u) : 0u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-mixed-index");
  {
    ar_setup();
    g_fol_ar_hooks.int_constant = ar_int_constant;
    for (u32 mode = 0u; mode < 6u; mode++) {
      Term i = k(mode == 1u ? L_d : L_a), m = k(L_b), t = k(mode == 2u ? L_d : L_c);
      FolLit rows[] = {{pred2(FOL_LAB_EQ, i, m), 1u},
                       {pred2(FOL_LAB_EQ, k(L_d), k(L_b)), 0u},
                       {pred2(AR_LESS, i, m), 1u},
                       {pred2(AR_LESS, i, t), 0u},
                       {pred2(FOL_LAB_EQ, t, ar_sum(m, ar_num(mode == 3u ? 2 : 1))), 0u}};
      if (mode == 4u) {
        rows[4].atom = pred2(FOL_LAB_EQ, t, ar_sum(k(L_d), ar_num(1)));
      }
      if (mode == 5u) {
        g_fol_ar_hooks.int_constant = NULL;
      }
      u32 core[64];
      u32 count = cnf_smt_int_core(NULL, rows, 5u, core);
      CHECK_EQ(count, mode ? 0u : 4u);
      for (u32 j = 0; j < count; j++) {
        CHECK(core[j] != 1u && core[j] < 5u);
      }
      if (mode == 1u) {
        CnfSmtInts names = {0};
        rows[1].atom = pred2(FOL_LAB_EQ, k(L_a), k(L_b));
        cnf_smt_int_add(&names, L_d, 0u);
        cnf_smt_int_add(&names, L_d, 0u);
        CHECK_EQ(names.n, 1u);
        CHECK_EQ(cnf_smt_int_core(&names, rows, 5u, core), 4u);
        CHECK_EQ(cnf_smt_int_core(NULL, rows, 5u, core), 0u);
      }
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-skolem-application");
  {
    ar_setup();
    g_fol_ar_hooks.int_constant = ar_int_constant;
    CnfSmtInts names = {0};
    Term app = pred1(L_f, k(L_d));
    CHECK(!cnf_smt_int_term(&names, app, 0));
    cnf_smt_int_add(&names, L_f, 1u);
    CHECK(cnf_smt_int_term(&names, app, 0));
    CHECK(!cnf_smt_int_term(NULL, app, 0));
    CHECK(!cnf_smt_int_term(&names, k(L_d), 0));
    CHECK(!cnf_smt_int_term(&names, k(L_f), 0));
    CHECK(!cnf_smt_int_term(&names, pred2(L_f, k(L_d), k(L_d)), 0));
    CHECK(!cnf_smt_int_term(&names, pred1(L_f, v(0)), 0));
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-named-read-chain");
  {
    ar_setup();
    g_fol_ar_hooks.int_constant = ar_int_constant;
    for (u32 mode = 0u; mode < 9u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      s->smt_fun = mode == 1u ? 5u : 7u;
      Term x = k(mode == 5u ? L_d : L_a), y = ar_num(0);
      Term a = k(20u), b = k(21u), p = k(22u), q = k(23u);
      Term m = k(24u), n = k(25u);
      Term rows[] = {pred2(AR_LESS, x, y), pred2(AR_LESS, y, mode == 2u ? k(L_b) : x),
                     pred2(0, pred1(L_f, x), a), pred2(0, b, pred1(L_f, y)),
                     pred2(0, pred2(P_R, k(L_c), a), p),
                     pred2(0, pred2(P_R, k(mode == 3u ? L_b : L_c), b), q),
                     pred2(0, m, pred1(P_P, p)), pred2(0, pred1(P_P, q), n),
                     pred2(0, y, n), pred2(0, mode == 4u ? k(L_b) : y, m)};
      for (u32 j = 0u; j < 10u; j++) {
        u8 sign = j < 2u || j == 9u;
        CHECK(cnf_add_clause(s, ar_clause(1u, &rows[j], &sign)) >= 0);
      }
      if (mode == 6u) {
        s->cstale[4] = 1u;
      }
      u32 guards[10];
      if (mode == 7u) {
        for (u32 j = 0u; j < 10u; j++) {
          guards[j] = cnf_guard_alloc(s, j != 3u);
          s->cassume[j] = cnf_aset_intern(s, &guards[j], 1u);
        }
        cnf_smt_check(s);
        CHECK_EQ(s->smt_conflicts, 0u);
        s->model[guards[3]] = 1u;
        s->model_epoch++;
      }
      if (mode == 8u) {
        s->cstale[8] = 1u;
      }
      cnf_smt_check(s);
      int closes = mode == 0u || mode == 7u;
      CHECK_EQ(s->smt_conflicts, closes);
      if (closes && s->n >= 26u) {
        CHECK_EQ(s->trace[10].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[13].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[17].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[21].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[25].rule, FOL_INF_ARITH);
        CHECK_EQ(s->cassume[24], mode == 7u ? cnf_aset_intern(s, guards + 2, 8u) : 0u);
      } else {
        CHECK_EQ(s->n, 10u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-read-successor");
  {
    ar_setup();
    g_fol_ar_hooks.int_constant = ar_int_constant;
    for (u32 mode = 0u; mode < 7u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      s->smt_fun = mode == 1u ? 7u : 8u;
      Term x = k(L_a), y = k(L_b), z = k(mode == 5u ? L_d : L_c);
      Term sum = ar_sum(z, ar_num(mode == 2u ? 0 : 1));
      Term rows[] = {pred2(AR_LESS, x, ar_num(0)), pred2(AR_LESS, ar_num(0), x),
                     pred2(0, pred1(L_f, x), x), pred2(0, pred1(L_f, ar_num(0)), y),
                     mode == 6u ? pred2(0, sum, x) : pred2(0, x, sum),
                     mode == 3u ? pred2(AR_LESS, y, z) : pred2(AR_LESS, z, y)};
      for (u32 j = 0u; j < 6u; j++) {
        u8 sign = j < 2u || (j == 5u && mode != 4u);
        CHECK(cnf_add_clause(s, ar_clause(1u, &rows[j], &sign)) >= 0);
      }
      cnf_smt_check(s);
      int closes = mode == 0u || mode == 6u;
      CHECK_EQ(s->smt_conflicts, closes);
      if (closes && s->n >= 14u) {
        CHECK_EQ(s->trace[6].rule, FOL_INF_ARITH);
        CHECK_EQ(s->trace[9].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[13].rule, FOL_INF_ARITH);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-distinct-read-window");
  {
    ar_setup();
    g_fol_ar_hooks.integer_only = 1u;
    for (u32 mode = 7u; mode <= 8u; mode++) {
      CnfState *s = cnf_init(512);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      s->smt_fun = mode;
      Term x = k(L_a), y = ar_num(0), u = k(L_c), v = k(L_d);
      Term rows[] = {pred2(AR_LESS, x, y), pred2(AR_LESS, y, x),
                     pred2(0, pred1(L_f, x), u), pred2(0, v, pred1(L_f, y)), pred2(0, u, v)};
      for (u32 j = 0u; j < 5u; j++) {
        u8 sign = j < 2u || j == 4u;
        CHECK(cnf_add_clause(s, ar_clause(1u, &rows[j], &sign)) >= 0);
      }
      for (u32 j = 0u; j < 260u; j++) {
        Term alias = j % 2u ? pred2(0, k(20u), k(21u)) : pred2(0, k(21u), k(20u));
        CHECK(cnf_add_clause(s, ar_clause(1u, &alias, (u8[]){0u})) >= 0);
      }
      u32 distinct[CNF_AR_CAND - 1u];
      cnf_smt_check(s);
      CHECK_EQ(s->smt_conflicts, mode == 8u);
      if (mode == 7u) {
        CHECK_EQ(cnf_smt_distinct(s, distinct), 6u);
        CHECK_EQ(distinct[0], 264u);
        s->cstale[264] = 1u;
        CHECK_EQ(cnf_smt_distinct(s, distinct), 6u);
        CHECK_EQ(distinct[0], 263u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-function-congruence");
  {
    ar_setup();
    Term x = k(L_a), q = k(L_b), a = k(L_c), b = k(L_d);
    for (u32 mode = 0u; mode < 11u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_avatar(s, 1u);
      cnf_set_smt(s, 1u);
      s->smt_fun = mode != 1u;
      g_fol_ar_hooks.integer_only = mode != 2u;
      Term f = pred2(L_f, q, x);
      Term g = pred2(mode == 4u ? P_R : L_f, mode == 5u ? x : q, ar_sum(q, q));
      Term atoms[] = {pred2(FOL_LAB_EQ, x, ar_prod(ar_num(mode == 3u ? 3 : 2), q)),
                      pred2(FOL_LAB_EQ, f, a), pred2(FOL_LAB_EQ, b, g),
                      mode == 9u ? pred2(FOL_LAB_EQ, a, b) : pred2(FOL_LAB_EQ, b, a)};
      for (u32 j = 0u; j < 4u; j++) {
        u8 sign = (j == 3u && mode != 6u) || (j == 2u && mode == 7u);
        CHECK(cnf_add_clause(s, ar_clause(1u, &atoms[j], &sign)) >= 0);
      }
      if (mode == 8u) {
        s->cstale[1] = 1u;
      }
      u32 guards[3];
      if (mode == 10u) {
        for (u32 j = 0u; j < 3u; j++) {
          guards[j] = cnf_guard_alloc(s, j != 0u);
          s->cassume[1u + j] = cnf_aset_intern(s, &guards[j], 1u);
        }
        cnf_smt_check(s);
        CHECK_EQ(s->smt_conflicts, 0u);
        s->model[guards[0]] = 1u;
        s->model_epoch++;
      }
      cnf_smt_check(s);
      int closes = mode == 0u || mode >= 9u;
      CHECK_EQ(s->smt_conflicts, closes);
      CHECK(closes ? s->n >= 9u : s->n == 4u);
      if (closes && s->n >= 9u) {
        CHECK_EQ(s->trace[4].rule, FOL_INF_CC);
        CHECK_EQ(s->trace[8].rule, FOL_INF_ARITH);
        for (u32 j = 5u; j <= 7u; j++) {
          CHECK_EQ(s->trace[j].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[j].parent_a, j - 1u);
        }
        CHECK_EQ(s->cassume[7], mode == 10u ? cnf_aset_intern(s, guards, 3u) : 0u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-bound-resolution");
  {
    ar_setup();
    Term c = k(L_c);
    for (u32 mode = 0u; mode < 10u; mode++) {
      CnfState *s = cnf_init(64);
      g_fol_ar_hooks.integer_only = mode != 4u;
      Term guard = pred2(AR_LESS, v(0), ar_num(0));
      Term trigger = pred2(AR_LESS, ar_num(1), c);
      u8 sign = 0u;
      if (mode == 2u || mode == 3u) {
        guard = pred2(AR_LESS, ar_num(2), v(0));
        trigger = pred2(AR_LESS, c, ar_num(mode == 2u ? 3 : 5));
      }
      if (mode == 5u || mode == 6u) {
        guard = pred2(AR_LESS, v(0), ar_num(2));
        trigger = pred2(AR_LESS, c, ar_num(mode == 5u ? 3 : 1));
        sign = 1u;
      }
      Term body = pred1(P_Q, v(0));
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(2u, (Term[]){guard, body}, (u8[]){0u, 0u})), 0);
      CHECK_EQ(cnf_add_active_axiom(s, ar_clause(1u, &trigger, &sign)), 1);
      s->cstale[1] = mode == 7u;
      s->sos_on = mode == 8u;
      s->no_br = mode == 9u;
      cnf_gen_bound_resolution(s, mode & 1u);
      if (mode <= 2u || mode == 5u) {
        CHECK_EQ(s->n, 5u);
        if (s->n == 5u) {
          CHECK_EQ(s->trace[2].rule, FOL_INF_ARITH);
          CHECK_EQ(s->trace[3].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[3].parent_b, 1u);
          CHECK_EQ(s->trace[4].rule, FOL_INF_RESOLVE);
          CHECK_EQ(s->trace[4].parent_a, 0u);
          CHECK_EQ(s->trace[4].parent_b, 3u);
          CHECK(s->clauses[4] && teq(s->clauses[4]->lits[0].atom, pred1(P_Q, c)));
        }
      } else {
        CHECK_EQ(s->n, 2u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-thi");
  {
    // Vampire's theory instantiation: the pure literals of a clause,
    // negated, solved by the value nearest 0 and dropped from the instance.
    ar_setup();
    Term x = v(0);
    Term zero = ar_num(0), two = ar_num(2), three = ar_num(3);
    // P(X) | ~(0 < X) | 2 < X: 0 < X and X <= 2 give X = 1, P(1).
    FolClause *c = ar_clause(3u, (Term[]){pred1(P_P, x), pred2(AR_LESS, zero, x), pred2(AR_LESS, two, x)},
                             (u8[]){0u, 1u, 0u});
    FolClause *d = fol_arith_thi(c, 2u);
    CHECK(d != NULL && d->n_lits == 1u && term_eq_struct(d->lits[0].atom, pred1(P_P, ar_num(1))));
    fol_clause_free(d);
    fol_clause_free(c);
    // P(X) | 0 < X: X <= 0 gives X = 0.
    c = ar_clause(2u, (Term[]){pred1(P_P, x), pred2(AR_LESS, zero, x)}, (u8[]){0u, 0u});
    d = fol_arith_thi(c, 2u);
    CHECK(d != NULL && d->n_lits == 1u && term_eq_struct(d->lits[0].atom, pred1(P_P, zero)));
    fol_clause_free(d);
    fol_clause_free(c);
    // P(X) | ~(X < 3) | ~(0 < X - 1) : X < 3 and 1 < X give X = 2 over $int.
    c = ar_clause(3u, (Term[]){pred1(P_P, x), pred2(AR_LESS, x, three),
                               pred2(AR_LESS, zero, ar_sum(x, pred1(AR_NEG, ar_num(1))))},
                  (u8[]){0u, 1u, 1u});
    d = fol_arith_thi(c, 2u);
    CHECK(d != NULL && d->n_lits == 1u && term_eq_struct(d->lits[0].atom, pred1(P_P, two)));
    fol_clause_free(d);
    fol_clause_free(c);
    // X + Y = 4, X > 1 and Y > 1 leave just (2, 2).
    Term y = v(1), one = ar_num(1);
    c = ar_clause(4u, (Term[]){pred2(P_P, x, y), pred2(FOL_LAB_EQ, ar_sum(x, y), ar_sum(two, two)),
                               pred2(AR_LESS, one, x), pred2(AR_LESS, one, y)},
                  (u8[]){0u, 1u, 1u, 1u});
    d = fol_arith_thi(c, 2u);
    CHECK(d != NULL && d->n_lits == 1u && term_eq_struct(d->lits[0].atom, pred2(P_P, two, two)));
    fol_clause_free(d);
    fol_clause_free(c);
    u32 saved_limit = g_fol_lit_limit;
    g_fol_lit_limit = FOL_MAX_LITS;
    c = fol_clause_new(FOL_THI_ROWS + 1u);
    g_fol_lit_limit = saved_limit;
    CHECK(c != NULL);
    FolLit bound = { .atom = pred2(AR_LESS, zero, x), .sign = 0u };
    for (u32 i = 0u; i < c->n_lits; i++) {
      c->lits[i] = bound;
    }
    CHECK(fol_arith_thi(c, 2u) == NULL);
    fol_clause_free(c);
    // P(X) | X < 2 | 0 < X - 1 has no solution (X >= 2 and X <= 1).
    c = ar_clause(3u, (Term[]){pred1(P_P, x), pred2(AR_LESS, x, two),
                               pred2(AR_LESS, zero, ar_sum(x, pred1(AR_NEG, ar_num(1))))},
                  (u8[]){0u, 0u, 0u});
    CHECK(fol_arith_thi(c, 1u) == NULL);
    fol_clause_free(c);
    // P(X) | X != 3 is trivial, left to Gaussian elimination; P(X) | X = 2
    // is a positive equation, read by thi=all but not thi=strong.
    c = ar_clause(2u, (Term[]){pred1(P_P, x), pred2(FOL_LAB_EQ, x, three)}, (u8[]){0u, 1u});
    CHECK(fol_arith_thi(c, 1u) == NULL);
    fol_clause_free(c);
    c = ar_clause(2u, (Term[]){pred1(P_P, x), pred2(FOL_LAB_EQ, x, two)}, (u8[]){0u, 0u});
    CHECK(fol_arith_thi(c, 2u) == NULL);
    d = fol_arith_thi(c, 1u);
    CHECK(d != NULL && d->n_lits == 1u && term_eq_struct(d->lits[0].atom, pred1(P_P, zero)));
    fol_clause_free(d);
    fol_clause_free(c);
    // A pure clause whose negation holds somewhere refutes: ~(0 < X) | X < 0
    // is false at X = 1.
    c = ar_clause(2u, (Term[]){pred2(AR_LESS, zero, x), pred2(AR_LESS, x, zero)}, (u8[]){1u, 0u});
    d = fol_arith_thi(c, 2u);
    CHECK(d != NULL && d->n_lits == 0u);
    fol_clause_free(d);
    fol_clause_free(c);
    // In saturation the given clause P(X) | ~(0 < X) | 1 < X gives its
    // instance P(1), traced as theory instantiation.
    CnfState *s = cnf_init(4096);
    cnf_set_thi(s, 2u);
    CHECK(cnf_add_clause(s, ar_clause(3u, (Term[]){pred1(P_P, x), pred2(AR_LESS, zero, x),
                                                   pred2(AR_LESS, ar_num(1), x)},
                                      (u8[]){0u, 1u, 0u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_QUEUE_EMPTY);
    u32 thi = 0u;
    for (u32 i = 0; i < s->n; i++) {
      if (s->trace[i].rule == FOL_INF_THI && s->clauses[i] != NULL) {
        thi += (s->clauses[i]->n_lits == 1u &&
                term_eq_struct(s->clauses[i]->lits[0].atom, pred1(P_P, ar_num(1))));
      }
    }
    CHECK(thi >= 1u);
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/thi-tautology");
  {
    // The literals that theory instantiation takes can be true by
    // themselves: over the integers one of X < 2, 1 < X holds.
    ar_setup();
    Term x = v(0), y = v(1), z = v(2);
    Term zero = ar_num(0), one = ar_num(1), two = ar_num(2);
    FolClause *c = ar_clause(3u, (Term[]){pred1(P_P, x), pred2(AR_LESS, x, two), pred2(AR_LESS, one, x)},
                             (u8[]){0u, 0u, 0u});
    CHECK(fol_smt_tautology(c, 1u) && fol_smt_tautology(c, 2u) && fol_smt_tautology(c, 4u));
    CHECK(!fol_smt_tautology(c, 0u) && !fol_smt_tautology(c, 3u));
    fol_clause_free(c);
    c = ar_clause(3u, (Term[]){pred1(P_P, x), pred2(AR_LESS, x, one), pred2(AR_LESS, one, x)},
                  (u8[]){0u, 0u, 0u});
    CHECK(!fol_smt_tautology(c, 1u));
    fol_clause_free(c);
    // X = 1 closes the gap, a positive equation that thi=strong leaves out.
    c = ar_clause(4u, (Term[]){pred1(P_P, x), pred2(AR_LESS, x, one), pred2(AR_LESS, one, x),
                               pred2(FOL_LAB_EQ, x, one)}, (u8[]){0u, 0u, 0u, 0u});
    CHECK(fol_smt_tautology(c, 1u) && fol_smt_tautology(c, 4u) && !fol_smt_tautology(c, 2u));
    fol_clause_free(c);
    // Products of variables: X < Y and 0 < Z give X * Z < Y * Z.
    Term mono[] = {pred2(AR_LESS, x, y), pred2(AR_LESS, zero, z),
                   pred2(AR_LESS, ar_prod(x, z), ar_prod(y, z))};
    c = ar_clause(3u, mono, (u8[]){1u, 1u, 0u});
    CHECK(fol_smt_tautology(c, 1u) && fol_arith_thi(c, 1u) != NULL);
    fol_clause_free(c);
    c = ar_clause(3u, (Term[]){mono[2], pred2(AR_LESS, z, zero), mono[0]}, (u8[]){1u, 0u, 0u});
    CHECK(fol_smt_tautology(c, 4u));
    fol_clause_free(c);
    c = ar_clause(2u, (Term[]){mono[0], mono[2]}, (u8[]){1u, 0u});
    CHECK(!fol_smt_tautology(c, 1u));
    fol_clause_free(c);
    // A constant is not pure.
    c = ar_clause(2u, (Term[]){pred2(AR_LESS, k(L_a), two), pred2(AR_LESS, one, k(L_a))}, (u8[]){0u, 0u});
    CHECK(!fol_smt_tautology(c, 1u));
    fol_clause_free(c);
    // It leaves the search at its activation when thitd is on and it is no
    // theory axiom nor derived from theory axioms alone.
    for (u32 mode = 0u; mode < 5u; mode++) {
      CnfState *s = cnf_init(4096);
      cnf_set_thi(s, 1u);
      s->thi_drop = mode != 1u;
      s->ev_exact = mode != 2u;
      Term law[] = {pred2(AR_LESS, x, two), pred2(AR_LESS, one, x)};
      i32 id = cnf_add_clause_goal(s, ar_clause(2u, law, (u8[]){0u, 0u}), mode >= 3u ? CNF_THEORY_AXIOM : 0u);
      if (mode == 4u) {
        id = cnf_add_clause_traced(s, ar_clause(2u, law, (u8[]){0u, 0u}), FOL_INF_RESOLVE, (u32)id, (u32)id);
      }
      CHECK(id >= 0);
      cnf_gen_thi(s, (u32)id);
      CHECK_EQ(s->clauses[id] == NULL, mode == 0u);
      CHECK_EQ(cnf_theory_only(s, (u32)id), mode >= 3u);
      cnf_free(s);
    }
    // An instance comes before what the clause generates.
    CnfState *s = cnf_init(4096);
    cnf_set_vgen(s, 1u);
    cnf_set_thi(s, 1u);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred1(P_P, x), pred1(P_Q, x)}, (u8[]){1u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred1(P_P, x), pred2(AR_LESS, zero, x)},
                                      (u8[]){0u, 0u})) >= 0);
    (void)cnf_run(s);
    u32 inst = ~0u, res = ~0u;
    for (u32 i = 0u; i < s->n; i++) {
      inst = inst == ~0u && s->trace[i].rule == FOL_INF_THI ? i : inst;
      res = res == ~0u && s->trace[i].rule == FOL_INF_RESOLVE ? i : res;
    }
    CHECK(inst < res && res != ~0u);
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-keep-identities");
  {
    ar_setup();
    CnfState *s = cnf_init(64);
    Term x = v(0), y = v(1);
    Term lhs = pred1(AR_NEG, ar_sum(x, pred1(AR_NEG, y)));
    Term rhs = ar_sum(pred1(AR_NEG, x), y);
    Term law = pred2(FOL_LAB_EQ, lhs, rhs);
    Term ground = pred2(FOL_LAB_EQ, ar_sum(ar_num(1), ar_num(2)), ar_num(3));
    for (u32 mode = 0u; mode < 6u; mode++) {
      s->ev_keep = mode != 0u;
      Term atoms[] = {mode == 2u ? ground : law, pred1(P_Q, x)};
      if (mode == 4u) {
        atoms[0] = pred2(FOL_LAB_EQ, lhs, lhs);
      }
      FolClause *cl = ar_clause(mode == 3u ? 2u : 1u, atoms, (u8[]){mode == 5u, 0u});
      u8 taut;
      FolInference rule;
      FolClause *out = cnf_arith_eval(s, cl, &taut, &rule);
      CHECK_EQ(taut, mode != 1u && mode != 5u);
      CHECK_EQ(out != NULL, mode == 5u);
      if (out) {
        CHECK_EQ(out->n_lits, 0u);
        fol_clause_free(out);
      }
      fol_clause_free(cl);
    }
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-irreflexive-application");
  {
    ar_setup();
    for (u32 mode = 0u; mode < 6u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_ev(s, mode == 3u ? 0u : (mode == 4u ? 2u : 1u));
      g_fol_ar_hooks.integer_only = mode != 5u;
      Term a = pred1(L_f, k(L_a)), b = pred1(L_f, k(mode == 2u ? L_b : L_a));
      Term lt = pred2(AR_LESS, a, b);
      FolClause *cl = ar_clause(1u, &lt, (u8[]){mode == 1u});
      u8 taut;
      FolInference rule;
      FolClause *out = cnf_arith_eval(s, cl, &taut, &rule);
      CHECK_EQ(taut, mode == 1u);
      CHECK_EQ(out != NULL, mode == 0u);
      if (out) {
        CHECK_EQ(out->n_lits, 0u);
        CHECK_EQ(rule, FOL_INF_EVAL);
        fol_clause_free(out);
      }
      fol_clause_free(cl);
      cnf_free(s);
    }
    g_fol_ar_hooks.integer_only = 1u;
    CnfState *s = cnf_init(64);
    cnf_set_ev(s, 1u);
    Term fa = pred1(L_f, k(L_a));
    Term less = pred2(AR_LESS, pred1(L_f, v(0)), fa);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred1(P_P, v(0)), less}, (u8[]){1u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, k(L_a))}, (u8[]){0u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    CHECK(s->n >= 4u);
    if (s->n >= 4u) {
      CHECK_EQ(s->trace[s->n - 1u].rule, FOL_INF_EVAL);
      CHECK_EQ(s->trace[s->n - 1u].parent_a, s->n - 2u);
      CHECK_EQ(s->trace[s->n - 2u].rule, FOL_INF_RESOLVE);
    }
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-cancel");
  {
    ar_setup();
    Term a = k(L_a), b = k(L_b), c = k(L_c), x = v(0u);
    Term ax = ar_prod(a, x), xa = ar_prod(x, a);
    Term seven = ar_num(7), five = ar_num(5), two = ar_num(2);
    Term pair = pred2(AR_LESS, ar_sum(c, a), ar_sum(b, c));
    Term less = pred2(AR_LESS, a, b);
    Term lit[] = {
      pair, pred2(FOL_LAB_EQ, ar_sum(c, ax), ar_sum(xa, b)), pred1(P_P, x),
      pred2(AR_LESS, ar_prod(seven, x), ar_prod(five, x)),
      pred2(FOL_LAB_EQ, ar_prod(five, x), ar_prod(seven, x)),
      pred2(AR_LESS, ar_prod(pred1(AR_NEG, five), x), ar_prod(seven, x)),
      pred2(FOL_LAB_EQ, ar_sum(x, x), ar_sum(a, x)),
      pred2(AR_LESS, ar_sum(ar_prod(two, x), x), ar_prod(two, x)),
    };
    u8 signs[] = {1u, 1u, 0u, 0u, 1u, 1u, 1u, 0u};
    FolClause *cl = ar_clause(8u, lit, signs);
    FolClause *out = fol_arith_cancel(cl);
    Term expected[] = {
      less, pred2(FOL_LAB_EQ, c, b), lit[2],
      pred2(AR_LESS, ar_prod(two, x), ar_num(0)),
      pred2(FOL_LAB_EQ, ar_num(0), ar_prod(two, x)),
      pred2(AR_LESS, ar_num(0), ar_prod(ar_num(12), x)),
      pred2(FOL_LAB_EQ, x, a),
      pred2(AR_LESS, ar_prod(two, x), x),
    };
    CHECK(out && out->n_lits == 8u);
    if (out && out->n_lits == 8u) {
      for (u32 j = 0u; j < 8u; j++) {
        CHECK(teq(out->lits[j].atom, expected[j]));
        CHECK_EQ(out->lits[j].sign, signs[j]);
        CHECK(teq(cl->lits[j].atom, lit[j]));
      }
    }
    fol_clause_free(out);
    fol_clause_free(cl);
    fol_arith_op(AR_RLESS, FOL_AR_RAT, FOL_AR_LESS);
    Term large = x;
    for (u32 i = 0u; i < FOL_AR_DEG; i++) {
      large = ar_prod(large, a);
    }
    Term huge = k(302u);
    fol_arith_num(302u, &(FolArNum){FOL_AR_INT, FOL_AR_LIM, 1});
    Term declined[] = {
      pred2(P_R, ar_sum(c, a), ar_sum(c, b)),
      pred2(AR_RLESS, ar_sum(c, a), ar_sum(c, b)),
      pred2(FOL_LAB_EQ, a, b),
      pred2(AR_LESS, ar_sum(c, a), ar_sum(b, k(L_d))),
      pred2(AR_LESS, ar_sum(large, a), ar_sum(large, b)),
      pred2(AR_LESS, ar_prod(huge, x), ar_prod(pred1(AR_NEG, huge), x)),
    };
    cl = ar_clause(6u, declined, (u8[6]){0});
    CHECK(fol_arith_cancel(cl) == NULL);
    fol_clause_free(cl);

    u32 w[256], p[256];
    for (u32 i = 0u; i < 256u; i++) {
      w[i] = 1u;
      p[i] = i;
    }
    KboConfig kc = {.weights = w, .precedence = p, .n_labels = 256u, .var_weight = 1u};
    for (u32 i = 0u; i < 4u; i++) {
      CnfState *s = cnf_init(64);
      s->canc = i == 3u ? 2u : (u8)i;
      if (i != 3u) {
        cnf_set_kbo(s, &kc);
      }
      cl = ar_clause(1u, &pair, (u8[]){0u});
      u8 taut;
      FolInference rule;
      out = cnf_arith_eval(s, cl, &taut, &rule);
      CHECK(!taut && (out != NULL) == (i == 1u));
      if (out) {
        CHECK_EQ(rule, FOL_INF_CANCEL);
        CHECK(teq(out->lits[0].atom, less));
      }
      fol_clause_free(out);
      CHECK_EQ(cnf_add_active_axiom(s, cl), 0);
      CHECK_EQ(cnf_cancel_cautious(s, 0u), i == 2u);
      CHECK_EQ(s->n, i >= 2u ? 2u : 1u);
      if (s->n == 2u) {
        CHECK_EQ(s->trace[1].rule, FOL_INF_CANCEL);
        CHECK_EQ(s->trace[1].parent_a, 0u);
        CHECK_EQ(s->trace[1].parent_b, FOL_NO_PARENT);
        CHECK(s->clauses[1] && teq(s->clauses[1]->lits[0].atom, less));
        CHECK_EQ(s->clauses[0] == NULL, i == 2u);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-unit-offset");
  {
    ar_setup();
    CnfState *s = cnf_init(64);
    Term fx = pred1(L_f, v(0)), product = ar_prod(ar_num(7), v(0));
    for (u32 mode = 0u; mode < 10u; mode++) {
      cnf_set_ev(s, mode == 5u ? 2u : 1u);
      s->ev_offset = mode != 4u;
      g_fol_ar_hooks.integer_only = mode != 6u;
      int c = mode == 2u ? 5 : 1, d = mode == 3u ? 1 : 3;
      Term a = ar_sum(ar_num(c), fx), b = ar_sum(ar_num(d), product);
      Term eq = mode == 1u ? pred2(FOL_LAB_EQ, b, a) : pred2(FOL_LAB_EQ, a, b);
      if (mode == 9u) {
        eq = pred2(FOL_LAB_EQ, a, product);
      }
      FolClause *cl = ar_clause(mode == 8u ? 2u : 1u, (Term[]){eq, pred1(P_P, v(0))},
                                (u8[]){mode == 7u, 0u});
      u8 taut;
      FolInference rule;
      FolClause *out = cnf_arith_eval(s, cl, &taut, &rule);
      CHECK(!taut);
      if (mode < 4u) {
        Term value = c == d ? product : ar_sum(ar_num(d - c), product);
        CHECK(out && out->n_lits == 1u && !out->lits[0].sign &&
              term_eq_struct(out->lits[0].atom, pred2(FOL_LAB_EQ, fx, value)));
        CHECK_EQ(rule, FOL_INF_POLYEVAL);
        if (out) {
          CHECK(cnf_arith_eval(s, out, &taut, &rule) == NULL && !taut);
        }
      } else {
        CHECK(out == NULL);
      }
      if (out) {
        fol_clause_free(out);
      }
      fol_clause_free(cl);
    }
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-predecessor-offset");
  {
    ar_setup();
    CnfState *s = cnf_init(64);
    for (u32 mode = 0u; mode < 12u; mode++) {
      cnf_set_ev(s, mode == 4u ? 2u : 1u);
      s->ev_offset = mode == 2u ? 0u : (mode == 3u ? 1u : 2u);
      g_fol_ar_hooks.integer_only = mode != 5u;
      Term x = mode == 6u ? v(0) : k(L_a);
      Term y = mode == 7u ? pred1(L_f, k(L_b)) : k(L_b);
      Term a = ar_sum(ar_num(mode == 8u ? 2 : (mode == 9u ? -1 : 1)), x);
      Term eq = mode == 1u ? pred2(FOL_LAB_EQ, y, a) : pred2(FOL_LAB_EQ, a, y);
      FolClause *cl = ar_clause(mode == 10u ? 2u : 1u, (Term[]){eq, pred1(P_P, x)},
                                (u8[]){mode == 11u, 0u});
      u8 taut;
      FolInference rule;
      FolClause *out = cnf_arith_eval(s, cl, &taut, &rule);
      CHECK(!taut);
      if (mode == 6u) {
        CHECK(fol_ar_offset(cl, 2u) == NULL);
        CHECK(out && out->n_lits == 0u && rule == FOL_INF_EVAL);
      } else if (mode < 2u) {
        Term expected = pred2(FOL_LAB_EQ, ar_sum(ar_num(-1), y), x);
        CHECK(out && out->n_lits == 1u && !out->lits[0].sign && term_eq_struct(out->lits[0].atom, expected));
        CHECK_EQ(rule, FOL_INF_POLYEVAL);
        FolClause *again = cnf_arith_eval(s, out, &taut, &rule);
        CHECK(!again && !taut);
        if (again) {
          fol_clause_free(again);
        }
      } else {
        CHECK(out == NULL);
      }
      if (out) {
        fol_clause_free(out);
      }
      fol_clause_free(cl);
    }
    cnf_free(s);
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-polyeval");
  {
    // Vampire's polynomial evaluation: each argument of a literal in
    // normal form, the constant first, a numeral times a sum distributed,
    // any other product with a sum kept whole.
    ar_setup();
    Term a = k(L_a), b = k(L_b), c = k(L_c);
    // (a + 1) + (b + 1) = c gives 2 + (a + b) = c, a fixpoint.
    FolClause *cl = ar_clause(1u, (Term[]){pred2(FOL_LAB_EQ, ar_sum(ar_sum(a, ar_num(1)),
                                                                    ar_sum(b, ar_num(1))), c)},
                              (u8[]){0u});
    FolClause *d = fol_arith_polyeval(cl);
    CHECK(d != NULL && d->n_lits == 1u &&
          term_eq_struct(d->lits[0].atom, pred2(FOL_LAB_EQ, ar_sum(ar_num(2), ar_sum(a, b)), c)));
    CHECK(d != NULL && fol_arith_polyeval(d) == NULL);
    fol_clause_free(d);
    fol_clause_free(cl);
    // P(f(b + a)) gives P(f(a + b)); ~Q(a + b) is already in normal form.
    cl = ar_clause(2u, (Term[]){pred1(P_P, pred1(L_f, ar_sum(b, a))), pred1(P_Q, ar_sum(a, b))},
                   (u8[]){0u, 1u});
    d = fol_arith_polyeval(cl);
    CHECK(d != NULL && d->n_lits == 2u &&
          term_eq_struct(d->lits[0].atom, pred1(P_P, pred1(L_f, ar_sum(a, b)))) &&
          d->lits[1].atom == cl->lits[1].atom && d->lits[1].sign == 1u);
    fol_clause_free(d);
    fol_clause_free(cl);
    // 2 * (b + a) gives 2 * a + 2 * b; (c + b) * a gives a * (b + c);
    // a + -a gives 0.
    cl = ar_clause(3u, (Term[]){pred1(P_P, ar_prod(ar_num(2), ar_sum(b, a))),
                                pred1(P_Q, ar_prod(ar_sum(c, b), a)),
                                pred1(P_P, ar_sum(a, pred1(AR_NEG, a)))},
                   (u8[]){0u, 0u, 0u});
    d = fol_arith_polyeval(cl);
    CHECK(d != NULL && d->n_lits == 3u);
    if (d != NULL && d->n_lits == 3u) {
      CHECK(term_eq_struct(d->lits[0].atom,
                           pred1(P_P, ar_sum(ar_prod(ar_num(2), a), ar_prod(ar_num(2), b)))));
      CHECK(term_eq_struct(d->lits[1].atom, pred1(P_Q, ar_prod(a, ar_sum(b, c)))));
      CHECK(term_eq_struct(d->lits[2].atom, pred1(P_P, ar_num(0))));
      CHECK(fol_arith_polyeval(d) == NULL);
    }
    fol_clause_free(d);
    fol_clause_free(cl);
    // A pure permutation must not retire an oriented offset definition.
    Term offset = pred2(FOL_LAB_EQ, ar_sum(a, ar_num(1)), c);
    Term nested = pred1(P_Q, pred1(L_f, ar_prod(ar_sum(c, b), a)));
    cl = ar_clause(3u, (Term[]){offset, nested, pred1(P_P, ar_sum(a, a))}, (u8[]){0u, 1u, 0u});
    d = fol_ar_polyeval(cl, 1u);
    CHECK(d != NULL && d->n_lits == 3u && d->lits[0].atom == offset &&
          d->lits[1].atom == nested && d->lits[1].sign == 1u &&
          term_eq_struct(d->lits[2].atom, pred1(P_P, ar_prod(ar_num(2), a))));
    fol_clause_free(d);
    fol_clause_free(cl);
    Term folds[] = {ar_sum(a, ar_num(0)), ar_prod(ar_num(0), b),
                    ar_prod(ar_num(2), ar_sum(a, b)), ar_prod(ar_num(2), ar_prod(ar_num(3), a)),
                    ar_sum(a, pred1(AR_NEG, a)), ar_sum(ar_sum(a, ar_num(1)), ar_num(1))};
    for (u32 j = 0u; j < sizeof folds / sizeof folds[0]; j++) {
      cl = ar_clause(1u, (Term[]){pred1(P_P, folds[j])}, (u8[]){0u});
      d = fol_ar_polyeval(cl, 1u);
      FolClause *full = fol_arith_polyeval(cl);
      CHECK(d != NULL && full != NULL && term_eq_struct(d->lits[0].atom, full->lits[0].atom));
      fol_clause_free(full);
      fol_clause_free(d);
      fol_clause_free(cl);
    }
    for (u8 mode = 2u; mode <= 3u; mode++) {
      CnfState *s = cnf_init(16);
      cnf_set_ev(s, mode);
      CHECK_EQ(s->ev_mode, mode);
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &offset, (u8[]){0u})), 0);
      cnf_ev_cautious(s, 0u);
      CHECK_EQ(s->n, mode == 2u ? 2u : 1u);
      CHECK(mode == 2u || s->clauses[0] != NULL);
      cnf_set_ev(s, FOL_EV_OFF + 1u);
      CHECK_EQ(s->ev_mode, 0u);
      cnf_free(s);
    }
    // P(a + b) and ~P(b + a) resolve only in normal form: refuted under
    // ev=force and ev=cautious, saturated under ev=simple.
    for (u8 mode = 0u; mode < 3u; mode++) {
      CnfState *s = cnf_init(4096);
      cnf_set_ev(s, mode);
      CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, ar_sum(a, b))}, (u8[]){0u})) >= 0);
      CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, ar_sum(b, a))}, (u8[]){1u})) >= 0);
      AtpStatus st = cnf_run(s);
      CHECK(mode == 0u ? st != ATP_PROVED : st == ATP_PROVED);
      u32 evaluations = 0u;
      for (u32 i = 0u; i < s->n; i++) {
        evaluations += s->trace[i].rule == FOL_INF_POLYEVAL;
      }
      CHECK(mode == 0u ? evaluations == 0u : evaluations > 0u);
      cnf_free(s);
    }
    Term cancelled = ar_sum(a, ar_sum(b, pred1(AR_NEG, b)));
    for (u8 seeded = 0u; seeded < 2u; seeded++) {
      CnfState *s = cnf_init(16);
      cnf_set_kbo(s, &skbo);
      cnf_set_discount(s, 0u);
      cnf_set_ev(s, 2u);
      if (seeded) {
        CHECK_EQ(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, a)}, (u8[]){0u})), 0);
      }
      i32 id = cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, cancelled)}, (u8[]){0u}));
      CHECK(id >= 0);
      if (id >= 0) {
        CHECK_EQ(cnf_ev_cautious(s, (u32)id), !seeded);
        CHECK((s->clauses[id] == NULL) == !seeded);
      }
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-saturation");
  {
    // P(1), ~P(X) | P(X + 2), ~P(7): refuted only by evaluating the sums;
    // the conclusions trace the evaluation steps.
    ar_setup();
    CnfState *s = cnf_init(4096);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, ar_num(1))}, (u8[]){0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred1(P_P, v(0)),
                                                   pred1(P_P, ar_sum(v(0), ar_num(2)))},
                                      (u8[]){1u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, ar_num(7))}, (u8[]){1u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    u32 evals = 0u;
    for (u32 i = 0; i < s->n; i++) {
      evals += (s->trace[i].rule == FOL_INF_EVAL);
    }
    CHECK(evals >= 3u);
    cnf_free(s);
    fol_arith_reset();
    CHECK(!fol_arith_on());
  }

  TEST_BEGIN("fol/pri-net");
  {
    // Symbol-anonymous counts of a stored clause, with the goal input's
    // symbols as the goal set, and the trace columns of a derived clause.
    CnfState *s = cnf_init(64);
    CHECK(cnf_set_pri_net(s));
    CHECK(!cnf_set_pri_net(s));
    FolClause *g = fol_clause_new(1u);
    g->lits[0] = (FolLit){.atom = pred1(P_P, k(L_a)), .sign = 1u};
    CHECK_EQ(cnf_add_clause_goal(s, g, 1u), 0);
    // R(f(X0), a) | f(X0) != X1 | Q(c)
    FolClause *c = fol_clause_new(3u);
    c->lits[0] = (FolLit){.atom = pred2(P_R, pred1(L_f, v(0)), k(L_a)), .sign = 0u};
    c->lits[1] = (FolLit){.atom = pred2(FOL_LAB_EQ, pred1(L_f, v(0)), v(1)), .sign = 1u};
    c->lits[2] = (FolLit){.atom = pred1(P_Q, k(L_c)), .sign = 0u};
    CHECK_EQ(cnf_add_clause(s, c), 1);
    cnf_pf_goal_input(s, 0u);
    cnf_pf_goal_input(s, 1u);
    float f[CNF_PF_OWN];
    CHECK(cnf_pf_features(s, 1u, f));
    const float want[CNF_PF_OWN] = {3, 2, 1, 1, 0, 1, 13, 5, 2, 3, 2, 5, 1,
                                      0, FOL_INF_INPUT, 0, 0, 0, 0, 0, 0};
    for (u32 j = 0; j < CNF_PF_OWN; j++) {
      if (j != 19u) {
        CHECK(f[j] == want[j]);
      }
    }
    CHECK(f[19] == (float)s->cpri[1]);
    CHECK(cnf_pf_features(s, 0u, f));
    CHECK(f[0] == 1.0f && f[2] == 1.0f && f[6] == 3.0f && f[11] == 2.0f && f[12] == 2.0f);
    CHECK(f[16] == 1.0f);
    // Q(a) from both: one past its parents' age, goal-related through ~P(a).
    FolClause *d = fol_clause_new(1u);
    d->lits[0] = (FolLit){.atom = pred1(P_Q, k(L_a)), .sign = 0u};
    CHECK_EQ(cnf_add_clause_traced(s, d, FOL_INF_RESOLVE, 0u, 1u), 2);
    CHECK(cnf_pf_features(s, 2u, f));
    CHECK(f[11] == 2.0f && f[12] == 1.0f);
    CHECK(f[13] == 1.0f && f[14] == (float)FOL_INF_RESOLVE && f[15] == 2.0f && f[16] == 1.0f);
    CHECK(!cnf_pf_features(s, 3u, f));
    // Atoms that could unify share symbols: P(X) and P(f(a)) the head, P(a) and P(f(a)) none.
    FolClause *u = fol_clause_new(3u);
    u->lits[0] = (FolLit){.atom = pred1(P_P, v(0)), .sign = 0u};
    u->lits[1] = (FolLit){.atom = pred1(P_P, pred1(L_f, k(L_a))), .sign = 1u};
    u->lits[2] = (FolLit){.atom = pred1(P_P, k(L_a)), .sign = 1u};
    u32 nt = cnf_pf_toks(s->pf, u);
    CHECK_EQ(nt, 7u);
    CHECK_EQ(cnf_px_skip(s->pf->tok, 0u, nt), 2u);
    CHECK_EQ(cnf_px_skip(s->pf->tok, 2u, nt), 5u);
    CHECK_EQ(cnf_px_fit(s->pf->tok, 0u, nt, s->pf->tok, 2u, nt), 2u);
    CHECK_EQ(cnf_px_fit(s->pf->tok, 5u, nt, s->pf->tok, 2u, nt), 0u);
    fol_clause_free(u);
    cnf_free(s);
    // P(a), P(X) => P(f(X)), ~P(f(f(a))): armed, the waiting clauses are scored at the
    // first selection and the search ends as without the net; split queues are refused.
    for (u32 split = 0; split < 2u; split++) {
      CnfState *n = cnf_init(256);
      if (split) {
        CnfSqCfg sl = {.on = 1u, .layered = 2u, .nratio = 2u, .ratio = {1000u, 1u}};
        CHECK(cnf_set_split_queues(n, NULL, &sl, NULL));
      }
      CHECK(cnf_set_pri_net(n));
      FolClause *in[3] = {fol_clause_new(1u), fol_clause_new(2u), fol_clause_new(1u)};
      in[0]->lits[0] = (FolLit){.atom = pred1(P_P, k(L_a)), .sign = 0u};
      in[1]->lits[0] = (FolLit){.atom = pred1(P_P, v(0)), .sign = 1u};
      in[1]->lits[1] = (FolLit){.atom = pred1(P_P, pred1(L_f, v(0))), .sign = 0u};
      in[2]->lits[0] = (FolLit){.atom = pred1(P_P, pred1(L_f, pred1(L_f, k(L_a)))), .sign = 1u};
      for (u32 i = 0; i < 3u; i++) {
        CHECK((i == 2u ? cnf_add_clause_goal(n, in[i], 1u) : cnf_add_clause(n, in[i])) >= 0);
      }
      CHECK(!n->pf->ready);
      CHECK_EQ(cnf_run(n), split ? ATP_ABORTED : ATP_PROVED);
      if (!split) {
        CHECK(n->pf->ready && n->pf->glob[0] == 3.0f && n->pf->glob[3] == 1.0f);
        CHECK(n->pf->sym[P_P].level == 0u && n->pf->sym[P_P].freq == 4u);
      }
      cnf_free(n);
    }
  }

  TEST_BEGIN("fol/arith-cautious-irreflexive");
  {
    ar_setup();
    for (u8 mode = 0u; mode < 6u; mode++) {
      CnfState *s = cnf_init(64);
      cnf_set_ev(s, mode == 4u ? 0u : 2u);
      cnf_set_discount(s, 1u);
      cnf_set_bd(s, 2u);
      cnf_set_awr(s, 1u, 0u);
      Term a = k(L_a), b = k(L_b);
      Term fa = pred1(L_f, a);
      Term eq = pred2(FOL_LAB_EQ, fa, a);
      Term lt = pred2(AR_LESS, fa, mode == 1u ? b : a);
      Term atoms[] = {lt, pred1(P_Q, b)};
      if (mode == 5u) {
        atoms[0] = pred2(P_P, fa, a);
      }
      CHECK_EQ(cnf_add_clause(s, ar_clause(1u, &eq, (u8[]){0u})), 0);
      CHECK_EQ(cnf_add_clause(s, ar_clause(mode == 3u ? 2u : 1u, atoms, (u8[]){mode == 2u, 0u})), 1);
      CHECK_EQ(cnf_step(s), ATP_RUNNING);
      CHECK_EQ(cnf_step(s) == ATP_PROVED, mode == 0u);
      u32 evaluated = 0u;
      for (u32 i = 0; i < s->n; i++) {
        u32 parent = s->trace[i].parent_a;
        if (s->trace[i].rule == FOL_INF_EVAL && parent < i &&
            s->trace[parent].rule == FOL_INF_DEMOD && s->trace[parent].parent_b == 1u) {
          evaluated++;
        }
      }
      CHECK_EQ(evaluated, mode == 0u);
      cnf_free(s);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-discount-forward-demod");
  {
    ar_setup();
    for (u8 mode = 0u; mode < 3u; mode++) {
      for (u8 offset = 0u; offset < 2u; offset++) {
        CnfState *s = cnf_init(64);
        cnf_set_discount(s, 1u);
        cnf_set_bd(s, 2u);
        cnf_set_awr(s, 1u, 0u);
        cnf_set_ev(s, mode);
        Term fa = pred1(L_f, k(L_a));
        Term eq = pred2(FOL_LAB_EQ, fa, ar_num(2));
        Term goal = pred2(FOL_LAB_EQ, ar_sum(ar_num(5), fa), ar_num(offset ? 3 : 7));
        int rule_id = cnf_add_clause(s, ar_clause(1u, &eq, (u8[]){0u}));
        int goal_id = cnf_add_clause(s, ar_clause(1u, &goal, (u8[]){1u}));
        CHECK(rule_id >= 0 && goal_id >= 0);
        CHECK_EQ(cnf_step(s), ATP_RUNNING);
        CHECK(s->n_ueq == 1u && term_eq_struct(s->ueq_lhs[0], fa));
        AtpStatus status = cnf_step(s);
        if (offset) {
          CHECK(status != ATP_PROVED);
        }
        if (mode == 1u && !offset) {
          CHECK_EQ(status, ATP_PROVED);
          u32 evaluations = 0u;
          for (u32 i = 0u; i < s->n; i++) {
            u32 pa = s->trace[i].parent_a;
            if (s->trace[i].rule == FOL_INF_EVAL && pa < i && s->trace[pa].rule == FOL_INF_DEMOD &&
                s->trace[pa].parent_a == (u32)rule_id && s->trace[pa].parent_b == (u32)goal_id) {
              evaluations++;
            }
          }
          CHECK(evaluations > 0u);
        }
        cnf_free(s);
      }
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-truncate");
  {
    // A lane names 12 and 10, gives up, and its labels go to the next
    // lane. There 8 takes the first of them, and 12 must not still own it.
    ar_setup();
    FolArHooks hooks = {.value = ar_value, .truth = ar_truth,
                        .numeral = ar_numeral_next, .operation = ar_operation};
    fol_arith_set_hooks(&hooks);
    g_ar_next = 300u;
    CHECK_EQ(ar_sum_label(5, 7), 300u);
    CHECK_EQ(ar_sum_label(5, 5), 301u);
    CHECK_EQ(ar_sum_label(5, 7), 300u);
    fol_arith_op(302u, FOL_AR_INT, FOL_AR_ISINT);
    CHECK(fol_arith_symbol(300u) && fol_arith_symbol(302u));
    fol_arith_truncate(300u);
    CHECK(!fol_arith_symbol(300u) && !fol_arith_symbol(301u) && !fol_arith_symbol(302u));
    g_ar_next = 300u;
    CHECK_EQ(ar_sum_label(3, 5), 300u);
    CHECK_EQ(ar_sum_label(5, 7), 301u);
    CHECK_EQ(ar_sum_label(2, 5), ar_lab(7));
    CHECK(fol_arith_on());
    fol_arith_truncate(0u);
    CHECK(!fol_arith_on() && !fol_arith_symbol(AR_SUM) && !fol_arith_symbol(ar_lab(7)));
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-operand-sort");
  {
    // The erased problem has one domain, in which the numeral of one sort is
    // no particular number of another: an operation over $int leaves a $real
    // operand alone, and numerals of two sorts are neither equal nor unequal.
    enum { R0 = 230u, R1 = 231u, RQUOT = 45u, RSUM = 46u, ISINT = 47u };
    ar_setup();
    fol_arith_num(R0, &(FolArNum){FOL_AR_REAL, 0, 1});
    fol_arith_num(R1, &(FolArNum){FOL_AR_REAL, 1, 1});
    fol_arith_op(RQUOT, FOL_AR_REAL, FOL_AR_QUOT);
    fol_arith_op(RSUM, FOL_AR_REAL, FOL_AR_SUM);
    fol_arith_op(ISINT, FOL_AR_REAL, FOL_AR_ISINT);
    Term fa = pred1(L_f, k(L_a));
    Term mixed[] = {
      pred1(P_P, pred1(AR_NEG, k(R0))),
      pred1(P_P, ar_sum(k(R0), ar_num(2))),
      pred1(P_P, ar_sum(k(R0), fa)),
      pred1(P_P, ar_sum(fa, k(R0))),
      pred1(P_P, ar_prod(k(R1), fa)),
      pred1(P_P, ar_prod(fa, k(R0))),
      pred1(P_P, pred2(RQUOT, fa, ar_num(1))),
      pred1(P_P, pred2(RSUM, ar_num(0), fa)),
      pred1(ISINT, ar_num(3)),
      pred2(AR_LESS, k(R0), ar_num(1)),
      pred2(0u, k(R0), ar_num(0)),
      pred2(0u, k(R0), ar_num(3)),
      pred2(0u, ar_prod(k(R1), fa), fa),
      pred2(0u, pred2(RQUOT, fa, ar_num(1)), fa),
    };
    for (u32 i = 0u; i < sizeof mixed / sizeof mixed[0]; i++) {
      for (u8 sign = 0u; sign < 2u; sign++) {
        FolClause *c = ar_clause(1u, &mixed[i], &sign);
        u8 taut = 0u;
        CHECK(fol_arith_simplify(c, &taut) == NULL && !taut);
        CHECK(fol_arith_evaluate(c, 0u, &taut) == NULL && !taut);
        CHECK(fol_ar_polyeval(c, 1u) == NULL);
        fol_clause_free(c);
      }
    }
    Term same[] = {pred1(P_P, pred2(RSUM, k(R0), fa)), pred1(P_P, ar_sum(ar_num(0), fa))};
    for (u32 i = 0u; i < 2u; i++) {
      u8 taut = 0u, sign = 0u;
      FolClause *c = ar_clause(1u, &same[i], &sign);
      FolClause *r = fol_arith_evaluate(c, 0u, &taut);
      CHECK(r != NULL && term_eq_struct(r->lits[0].atom, pred1(P_P, fa)));
      fol_clause_free(r);
      fol_clause_free(c);
    }
    fol_arith_reset();
  }

  TEST_BEGIN("fol/arith-backward-demod");
  {
    // P(f(a) + 5) is stored before f(a) = 2 is derived (from f(a) = 2 |
    // Q(a) and ~Q(a)); backward demodulation rewrites it to P(2 + 5),
    // which evaluates to P(7) and meets ~P(7).  The evaluation step
    // cites the demodulated clause, whose second parent is P(f(a) + 5).
    ar_setup();
    Term fa = pred1(L_f, k(L_a));
    CnfState *s = cnf_init(4096);
    cnf_set_select(s, CNF_SELECT_NEGATIVE);
    cnf_set_bd(s, 0u);
    i32 id1 = cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, ar_sum(fa, ar_num(5)))},
                                         (u8[]){0u}));
    CHECK(id1 >= 0);
    CHECK(cnf_add_clause(s, ar_clause(2u, (Term[]){pred2(0u, fa, ar_num(2)), pred1(P_Q, k(L_a))},
                                      (u8[]){0u, 0u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_Q, k(L_a))}, (u8[]){1u})) >= 0);
    CHECK(cnf_add_clause(s, ar_clause(1u, (Term[]){pred1(P_P, ar_num(7))}, (u8[]){1u})) >= 0);
    CHECK_EQ(cnf_run(s), ATP_PROVED);
    u32 bd_evals = 0u;
    for (u32 i = 0; i < s->n; i++) {
      u32 pa = s->trace[i].parent_a;
      if (s->trace[i].rule == FOL_INF_EVAL && pa != FOL_NO_PARENT &&
          s->trace[pa].rule == FOL_INF_DEMOD && s->trace[pa].parent_b == (u32)id1) {
        bd_evals++;
      }
    }
    CHECK(bd_evals >= 1u);
    cnf_free(s);
    fol_arith_reset();
  }

  thvm_free();
  TEST_REPORT();
}
