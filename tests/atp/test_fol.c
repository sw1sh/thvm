// test_fol.c -- First-order clause representation + binary resolution.

#include "../../src/thvm.c"
#include "../test.h"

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
                      .numeral = ar_numeral, .operation = ar_operation};
  fol_arith_set_hooks(&hooks);
}

static FolClause *ar_clause(u32 n, const Term *atoms, const u8 *signs) {
  FolClause *c = fol_clause_new(n);
  for (u32 i = 0; i < n; i++) {
    c->lits[i] = (FolLit){.atom = atoms[i], .sign = signs[i]};
  }
  return c;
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
  if (nl > FOL_MAX_LITS) fol_append_wide(out, n, cap, lits, nl);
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

int main(void) {
  thvm_init();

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
    // FOL_MAX_LITS.  It chunks into pieces of at most 8 literals linked by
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

  TEST_BEGIN("fol/sat-ueq-dirs-oriented");
  {
    // A unit equation demodulates in the directions the ordering allows:
    // a = b and b = a both rewrite a to b, f(X) = X rewrites only f(X),
    // X = Y never; an unorientable f(X) = f(Y) keeps both directions
    // (each instance is checked when it fires).  Without an ordering the
    // rule runs left to right only.
    CnfState *s = cnf_init(16);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, k(L_b), k(L_a))), 1u);
    cnf_set_kbo(s, &skbo);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, k(L_a), k(L_b))), 1u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, k(L_b), k(L_a))), 2u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, pred1(L_f, v(0)), v(0))), 1u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, v(0), pred1(L_f, v(0)))), 2u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, v(0), v(1))), 0u);
    CHECK_EQ(cnf_ueq_dirs(s, pred2(0u, pred1(L_f, v(0)), pred1(L_f, v(1)))), 3u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/sat-ueq-register-oriented");
  {
    // A rule the ordering orients when it is registered rewrites every
    // instance (the ordering is stable under substitution), so it is
    // marked and its instances are not compared again; each direction of
    // an unorientable rule is checked per instance.  The root of a
    // non-variable left side is recorded for the demodulation lookup.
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
    CHECK_EQ(s->n_ueq, 4u);
    CHECK(s->n_ueq == 4u && s->ueq_ori[0] == 1u && s->ueq_ori[1] == 1u &&
          s->ueq_ori[2] == 0u && s->ueq_ori[3] == 0u);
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
      CHECK_EQ(cnf_demod_find_at(s, subject[i], target, 0u, ~0u, NULL, NULL), i);
    }
    Term nested = pred2(L_f, pred2(L_f, a, b), a);
    target->lits[0] = (FolLit){.atom = pred1(P_P, nested), .sign = 0};
    CHECK_EQ(cnf_demod_find_at(s, nested, target, 0u, ~0u, NULL, NULL), 0u);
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
    FolClause *hy = fol_clause_new(1);
    hy->lits[0] = (FolLit){ .atom = pred1(P_Q, k(L_b)), .sign = 0 };
    FolClause *gl = fol_clause_new(1);
    gl->lits[0] = (FolLit){ .atom = pred1(P_Q, pred1(L_f, k(L_a))), .sign = 1 };
    i32 ia = cnf_add_clause(s, ax);
    i32 ih = cnf_add_clause_goal(s, hy, 2u);
    i32 ig = cnf_add_clause_goal(s, gl, 1u);
    CHECK(ia >= 0 && ih >= 0 && ig >= 0);
    CHECK_EQ(s->cpri[ia], 200u);
    CHECK_EQ(s->cpri[ih], 200u);
    CHECK_EQ(s->cpri[ig], 30u);
    CHECK_EQ(s->cgoal[ig], 1u);
    CHECK_EQ(cnf_pq_pop(s), (u32)ig);
    CHECK_EQ(cnf_pq_pop(s), (u32)ih);   // equal key and age: the assumption first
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
      fol_vt_remove_lit(vt, &tr, sum[i], (u32)num[i] - 1u, 0u, 0u);
      g.n = 0u;
      fol_vt_unify_lit(vt, &tr, query, vt_got_hit, &g);
      CHECK_EQ(g.n, 6u - i);
    }
    CHECK_EQ(tr.root, VT_NONE);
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
    g.n = 0u;
    fol_vt_unify_term(vt, &tr, pred1(L_f, k(L_b)), vt_got_hit, &g);
    CHECK_EQ(g.n, 1u);
    CHECK_EQ(g.got[0], 3u);
    fol_vt_free(vt);
  }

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
    u32 want[7] = { 2u, 4u, 5u, 6u, 1u, 3u, 0u };
    CHECK_EQ(s->n, 15u);
    for (u32 i = 0; i < 7u && 8u + i < s->n; i++) {
      const FolClause *r = s->clauses[8u + i];
      CHECK(r != NULL && r->n_lits == 2u);
      u8 has = 0u;
      for (u32 j = 0; r != NULL && j < r->n_lits; j++) {
        Term a = r->lits[j].atom;
        has |= (term_tag(a) == TAG_CTR && term_ext(a) == P_R0 + want[i]);
      }
      CHECK(has);
      CHECK_EQ(s->vgen->num[8u + i], ((u64)1u << 40) | (u64)(i + 1u));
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
    //   mode 0 (all):        registers both directions (dirs == 3)
    //   mode 1 (preordered): registers neither direction (dirs == 0)
    //   mode 2 (off):        registers neither direction (dirs == 0)
    // Oriented equation f(X, a) = X:
    //   mode 1 (preordered): registers side 0 -> side 1 (dirs == 1)
    CnfState *s = cnf_init(64);
    cnf_set_kbo(s, &skbo);
    Term comm = pred2(0u, pred2(L_f, v(0), v(1)), pred2(L_f, v(1), v(0)));
    Term orient = pred2(0u, pred2(L_f, v(0), k(L_a)), v(0));
    CHECK_EQ(cnf_ueq_dirs_mode(s, comm, 0u), 3u);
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
    s->cnf_select = CNF_SELECT_LARGEST;
    CHECK_EQ(cnf_saturation_complete(s), 0u);
    s->cnf_select = CNF_SELECT_NONE;
    CHECK_EQ(cnf_saturation_complete(s), 1u);
    cnf_free(s);
  }

  TEST_BEGIN("fol/vq-container-keeps-saturation-claims");
  {
    // (P(a) | Q(b)) & (~P(a) | R(c)) saturates under Vampire's passive
    // container and generation order either way; only mode 1, which adds
    // Vampire's literal ordering, keeps the saturation from answering.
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
      CHECK_EQ(cnf_saturation_complete(s), (mode == 2u) ? 1u : 0u);
      cnf_free(s);
    }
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
    g_fol_lost = 0u;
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
    CHECK_EQ(g_fol_lost, 0u);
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
    g_fol_lost = 0u;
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
  g_fol_lost = 0u;

  TEST_BEGIN("fol/vgen-wide-terms");
  {
    // p(sk(X0..X69)) | ~q(X5), q(a), ~p(sk(X0..X4,b,X6..X69)): satisfiable.
    // Vampire's generation order resolves q(a) into the first clause; its
    // walkers held 64 arguments, and sk's 70 came out without the binding
    // X5 = a: p(sk(X0..X69)), which refutes the third clause (HWV082+1 of
    // TPTP, Skolem functions of 102 arguments).  The resolvent carries the
    // binding, the trees take the wide keys, and the set saturates.
    enum { NW = 70u };
    g_fol_lost = 0u;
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
    CHECK_EQ(g_fol_lost, 0u);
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
  g_fol_lost = 0u;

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
    cnf_set_select(s, CNF_SELECT_VAMP_2);
    CHECK_EQ(cnf_select_lit(s, c, ~0ull), ~0u);
    // Negative equality beats positive non-equality under VAMP_10.
    FolClause *ce = fol_clause_new(2);
    ce->lits[0] = (FolLit){ pred2(0u, v(0), k(L_a)), 1u };
    ce->lits[1] = (FolLit){ pred2(P_R, pred1(L_f, v(0)), pred1(L_f, k(L_a))), 0u };
    cnf_set_select(s, CNF_SELECT_VAMP_10);
    CHECK_EQ(cnf_select_lit(s, ce, ~0ull), 0u);
    cnf_set_select(s, CNF_SELECT_VAMP_2);
    CHECK_EQ(cnf_select_lit(s, ce, ~0ull), ~0u);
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
    fol_arith_order(prec, 256u);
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
    fol_arith_order(NULL, 0u);
    u32 before = prec[ar_lab(9)];
    c = ar_clause(1u, (Term[]){pred1(P_Q, ar_sum(ar_num(2), ar_num(7)))}, (u8[]){0u});
    d = fol_arith_simplify(c, &taut);
    CHECK(d != NULL && prec[ar_lab(9)] == before);
    fol_clause_free(c);
    fol_clause_free(d);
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

  thvm_free();
  TEST_REPORT();
}
