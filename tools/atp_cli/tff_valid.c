// ===================================================================
// Arithmetic validity of a conjecture (TPTP TFA)
// ===================================================================
//
// A conjecture that holds in every model of arithmetic, given some of the
// input's axioms, is proved here, before the search, as an SMT solver
// would (Vampire's AVATAR hands such cases to Z3).  Its negation is
// Skolemized (each existential becomes a fresh constant; a universal is
// dropped, a weakening) and predicate atoms with a definition
// ! [X] : (p(X) <=> F) are unfolded.  The other axioms that are universal
// clauses (at most TV_CNF of them each) are instantiated on its terms, by
// matching a subterm of the clause that holds all its variables, for two
// rounds (a ground clause is its own instance); an instance loses its
// false literals.  The conjunction of all
// that is split on its disjunctions, and each case, a conjunction of
// literals, is refuted by linear arithmetic over the monomials of its
// polynomials (tff_poly.c) taken as unknowns, strengthened with the
// products of pairs of its inequalities, the squares of its atoms and of
// the sums and differences of two atoms that it multiplies, and its
// equations times its atoms (a Positivstellensatz certificate of low
// degree), and for integer unknowns with cuts (p > 0 is p >= 1; the gcd of
// the coefficients divides the constant); when that is not enough, each
// sign of the atoms of its nonlinear monomials that no row bounds is a
// case.  An integer x and $to_rat(x) are one unknown, since $to_rat is an
// order embedding.  Fourier-Motzkin elimination decides the linear part.
// Every step is a weakening or holds in the standard models, so a
// refutation shows the conjecture valid; the record becomes $true, cited
// as inference(arithmetic_decision, [status(thm)], [...]) with the
// axioms it read.  Past a cap (TV_*) or a coefficient past 2^60 a case
// counts as not refuted.

#include <time.h>

#define TV_LEAVES 256    // conjunctions checked per conjecture
#define TV_DISEQ  3      // disequations split per conjunction
#define TV_PROD   16     // inequalities whose pairwise products are taken
#define TV_DEG    4      // degree of a monomial
#define TV_ATOMS  48
#define TV_COLS   256    // monomials
#define TV_ROWS   4096   // rows during elimination
#define TV_UNFOLD 3      // nested definition unfoldings
#define TV_SIGNS  3      // atoms split by sign per case
#define TV_LPS    1024   // eliminations per conjecture
#define TV_CPU    2      // seconds per conjecture
#define TV_CNF    4      // clauses of an axiom
#define TV_CLAUSE 8      // literals of a clause
#define TV_INST   96     // instances of clauses per conjecture
#define TV_BIG    (1LL << 60)

enum { TV_GE, TV_GT, TV_EQ };

// A polynomial over the atom monomials with integer coefficients: the
// monomial ids ascending, 0 the constant monomial.
typedef struct TvPoly {
  int n;
  int *m;
  long long *a;
} TvPoly;

// p >= 0, p > 0 or p = 0.
typedef struct TvRow {
  TvPoly *p;
  int rel;
} TvRow;

// ! [ps] : (p(ps) <=> body), from the input record tag.
typedef struct TvDef {
  const char *tag;
  I10Name **ps;
  int np;
  I10Form *body;
} TvDef;

// ! [vs] : (l1 | ... | ln), a clause of an axiom, with the subterms of its
// literals that hold every variable.
typedef struct TvFact {
  const char *tag;
  I10VSet vs;
  I10Lit **lits;
  int n;
  I10Vec pats;
} TvFact;

static I10StrMap g_tv_defs;     // predicate name -> index + 1 in g_tv_defv
static I10Vec    g_tv_defv;
static I10Vec    g_tv_facts;
static I10StrSet g_tv_used;     // the tags of the definitions and facts read
static I10Vec    g_tv_usedv;

static I10StrMap g_tv_akey;     // an atom's key -> id + 1
static int       g_tv_natoms;
static int       g_tv_aint[TV_ATOMS];
static I10StrMap g_tv_mkey;     // a monomial's key -> id + 1
static int       g_tv_nmono;
static int       g_tv_mint[TV_COLS];
static int       g_tv_mdeg[TV_COLS];
static int       g_tv_mat[TV_COLS][TV_DEG];
static int       g_tv_leaves;
static int       g_tv_lps;
static clock_t   g_tv_t0;

static void tv_use(const char *tag) {
  if (!i10_ss_has(&g_tv_used, tag)) {
    i10_ss_add(&g_tv_used, tag);
    i10_push(&g_tv_usedv, (void *)tag);
  }
}

// --- atoms, monomials, polynomials ------------------------------------------

// The id of an atom, x and $to_rat(x) alike, or -1 past the cap.
static int tv_atom(const I10Term *t) {
  for (;;) {
    int op = tn_op(t);
    int from = (op == TA_TORAT || op == TA_TOREAL) ? tn_sort(t->args[0]) : -1;
    if (from == TA_INT || (from == TA_RAT && op == TA_TORAT) || (from >= 0 && op == TA_TOREAL)) {
      t = t->args[0];
    } else {
      break;
    }
  }
  int *slot = i10_sm_slot(&g_tv_akey, tn_key(t));
  if (*slot == 0) {
    if (g_tv_natoms == TV_ATOMS) {
      return -1;
    }
    g_tv_aint[g_tv_natoms] = tn_sort(t) == TA_INT;
    *slot = ++g_tv_natoms;
  }
  return *slot - 1;
}

static int tv_int_cmp(const void *a, const void *b) {
  return *(const int *)a - *(const int *)b;
}

// The id of the monomial of the atoms at (ascending), or -1 past the caps.
static int tv_mono(const int *at, int deg) {
  if (deg > TV_DEG) {
    return -1;
  }
  const char *k = "";
  for (int i = 0; i < deg; i++) {
    k = i10_fmt("%s.%d", k, at[i]);
  }
  int *slot = i10_sm_slot(&g_tv_mkey, k);
  if (*slot == 0) {
    if (g_tv_nmono == TV_COLS) {
      return -1;
    }
    int id = g_tv_nmono++;
    g_tv_mdeg[id] = deg;
    g_tv_mint[id] = 1;
    for (int i = 0; i < deg; i++) {
      g_tv_mat[id][i] = at[i];
      g_tv_mint[id] &= g_tv_aint[at[i]];
    }
    *slot = id + 1;
  }
  return *slot - 1;
}

static TvPoly *tv_new(int cap) {
  TvPoly *p = (TvPoly *)i10_alloc(sizeof(TvPoly));
  p->m = (int *)i10_alloc(sizeof(int) * (size_t)(cap > 0 ? cap : 1));
  p->a = (long long *)i10_alloc(sizeof(long long) * (size_t)(cap > 0 ? cap : 1));
  return p;
}

// x * a + y * b, or 0 with *ok cleared past TV_BIG.
static long long tv_mac(long long x, long long a, long long y, long long b, int *ok) {
  long long u, v, w;
  if (__builtin_mul_overflow(x, a, &u) || __builtin_mul_overflow(y, b, &v) ||
      __builtin_add_overflow(u, v, &w) || w > TV_BIG || w < -TV_BIG) {
    *ok = 0;
    return 0;
  }
  return w;
}

typedef struct TvPair {
  int m;
  long long a;
} TvPair;

static int tv_pair_cmp(const void *a, const void *b) {
  return ((const TvPair *)a)->m - ((const TvPair *)b)->m;
}

// The polynomial of the terms ps, like monomials collected, or NULL past
// TV_BIG.
static TvPoly *tv_collect(TvPair *ps, int n) {
  qsort(ps, (size_t)n, sizeof(TvPair), tv_pair_cmp);
  TvPoly *p = tv_new(n);
  int ok = 1;
  for (int i = 0; i < n; i++) {
    if (p->n > 0 && p->m[p->n - 1] == ps[i].m) {
      p->a[p->n - 1] = tv_mac(p->a[p->n - 1], 1, ps[i].a, 1, &ok);
    } else {
      p->m[p->n] = ps[i].m;
      p->a[p->n++] = ps[i].a;
    }
  }
  int k = 0;
  for (int i = 0; i < p->n; i++) {
    if (p->a[i] != 0) {
      p->m[k] = p->m[i];
      p->a[k++] = p->a[i];
    }
  }
  p->n = k;
  return ok ? p : NULL;
}

// a * p + b * q.
static TvPoly *tv_lin(long long a, const TvPoly *p, long long b, const TvPoly *q) {
  TvPair *ps = (TvPair *)i10_alloc(sizeof(TvPair) * (size_t)(p->n + q->n + 1));
  int ok = 1, n = 0;
  for (int i = 0; i < p->n; i++) {
    ps[n].m = p->m[i];
    ps[n++].a = tv_mac(p->a[i], a, 0, 0, &ok);
  }
  for (int i = 0; i < q->n; i++) {
    ps[n].m = q->m[i];
    ps[n++].a = tv_mac(q->a[i], b, 0, 0, &ok);
  }
  return ok ? tv_collect(ps, n) : NULL;
}

// p * q, or NULL past a cap.
static TvPoly *tv_mul(const TvPoly *p, const TvPoly *q) {
  TvPair *ps = (TvPair *)i10_alloc(sizeof(TvPair) * (size_t)(p->n * q->n + 1));
  int ok = 1, n = 0;
  for (int i = 0; i < p->n; i++) {
    for (int j = 0; j < q->n; j++) {
      int x = p->m[i], y = q->m[j], at[2 * TV_DEG];
      int d = g_tv_mdeg[x] + g_tv_mdeg[y];
      if (d > TV_DEG) {
        return NULL;
      }
      memcpy(at, g_tv_mat[x], sizeof(int) * (size_t)g_tv_mdeg[x]);
      memcpy(at + g_tv_mdeg[x], g_tv_mat[y], sizeof(int) * (size_t)g_tv_mdeg[y]);
      qsort(at, (size_t)d, sizeof(int), tv_int_cmp);
      ps[n].m = tv_mono(at, d);
      ps[n++].a = tv_mac(p->a[i], q->a[j], 0, 0, &ok);
      if (ps[n - 1].m < 0) {
        return NULL;
      }
    }
  }
  return ok ? tv_collect(ps, n) : NULL;
}

static long long tv_lcm(long long a, long long b, int *ok) {
  long long g = tn_gcd(a, b);
  return tv_mac(a / g, b, 0, 0, ok);
}

// The polynomial l - r of arithmetic sort s, scaled by a positive number to
// integer coefficients, or NULL past a cap.
static TvPoly *tv_diff(const I10Term *l, const I10Term *r, int s) {
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(l, s), tn_scale(tn_poly(r, s), tn_num(s, -1)));
  if (g_tn_fail) {
    return NULL;
  }
  int ok = 1;
  long long den = 1;
  for (int i = 0; i < d->n; i++) {
    den = tv_lcm(den, d->m[i]->c.d, &ok);
  }
  TvPair *ps = (TvPair *)i10_alloc(sizeof(TvPair) * (size_t)(d->n + 1));
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    int at[TV_DEG];
    if (m->n > TV_DEG) {
      return NULL;
    }
    for (int j = 0; j < m->n; j++) {
      at[j] = tv_atom(m->atoms[j]);
      if (at[j] < 0) {
        return NULL;
      }
    }
    qsort(at, (size_t)m->n, sizeof(int), tv_int_cmp);
    ps[i].m = tv_mono(at, m->n);
    ps[i].a = tv_mac(m->c.n, den / m->c.d, 0, 0, &ok);
    if (ps[i].m < 0) {
      return NULL;
    }
  }
  return ok ? tv_collect(ps, d->n) : NULL;
}

static int tv_integral(const TvPoly *p) {
  for (int i = 0; i < p->n; i++) {
    if (!g_tv_mint[p->m[i]]) {
      return 0;
    }
  }
  return 1;
}

// The row p rel 0, an integral p > 0 as p - 1 >= 0.
static TvRow *tv_row(TvPoly *p, int rel) {
  TvRow *r = (TvRow *)i10_alloc(sizeof(TvRow));
  r->p = p;
  r->rel = rel;
  if (rel == TV_GT && tv_integral(p)) {
    TvPoly one = {1, (int[]){0}, (long long[]){-1}};
    TvPoly *q = tv_lin(1, p, 1, &one);
    if (q != NULL) {
      r->p = q;
      r->rel = TV_GE;
    }
  }
  return r;
}

// --- Fourier-Motzkin elimination --------------------------------------------

static int g_tv_nc;   // columns of the dense rows: the constant, then the monomials

static long long tv_floor_div(long long a, long long b) {
  long long q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}

// Row r divided by the gcd of its unknowns' coefficients, with the integer
// cuts: -1 when it is violated, 0 when it holds with no unknowns, else 1.
static int tv_norm(long long *r, int *rel) {
  long long g = 0;
  int integral = 1;
  for (int j = 1; j < g_tv_nc; j++) {
    if (r[j] != 0) {
      g = tn_gcd(g, r[j]);
      integral &= g_tv_mint[j];
    }
  }
  if (g == 0) {
    long long c = r[0];
    int ok = (*rel == TV_GE) ? c >= 0 : (*rel == TV_GT) ? c > 0 : c == 0;
    return ok ? 0 : -1;
  }
  if (integral && *rel == TV_GT) {
    r[0] -= 1;
    *rel = TV_GE;
  }
  if (integral) {
    if (*rel == TV_EQ && r[0] % g != 0) {
      return -1;
    }
    r[0] = (*rel == TV_EQ) ? r[0] / g : tv_floor_div(r[0], g);
  } else {
    g = tn_gcd(g, r[0]);
    r[0] /= g;
  }
  for (int j = 1; j < g_tv_nc; j++) {
    r[j] /= g;
  }
  return 1;
}

typedef struct TvMat {
  long long *a;   // n rows of g_tv_nc
  int *rel;
  int n;
} TvMat;

static long long *tv_at(TvMat *m, int i) {
  return m->a + (size_t)i * (size_t)g_tv_nc;
}

static long long *tv_cmp_a;

static int tv_rowcmp(const void *x, const void *y) {
  const long long *a = tv_cmp_a + (size_t)(*(const int *)x) * (size_t)g_tv_nc;
  const long long *b = tv_cmp_a + (size_t)(*(const int *)y) * (size_t)g_tv_nc;
  for (int j = 1; j < g_tv_nc; j++) {
    if (a[j] != b[j]) {
      return (a[j] < b[j]) ? -1 : 1;
    }
  }
  return 0;
}

// The rows of m normalized, the weaker of two with the same unknowns
// dropped: -1 when one is violated, else 0.
static int tv_tidy(TvMat *m) {
  int k = 0;
  for (int i = 0; i < m->n; i++) {
    long long *r = tv_at(m, i);
    int rel = m->rel[i];
    int v = tv_norm(r, &rel);
    if (v < 0) {
      return -1;
    }
    if (v > 0) {
      if (k != i) {
        memcpy(tv_at(m, k), r, sizeof(long long) * (size_t)g_tv_nc);
      }
      m->rel[k++] = rel;
    }
  }
  m->n = k;
  int *ix = (int *)malloc(sizeof(int) * (size_t)(m->n + 1));
  for (int i = 0; i < m->n; i++) {
    ix[i] = i;
  }
  tv_cmp_a = m->a;
  qsort(ix, (size_t)m->n, sizeof(int), tv_rowcmp);
  char *drop = (char *)calloc((size_t)(m->n + 1), 1);
  for (int s = 0; s < m->n;) {
    int e = s + 1;
    while (e < m->n && tv_rowcmp(&ix[s], &ix[e]) == 0) {
      e++;
    }
    int best = -1, eq = -1;
    for (int t = s; t < e; t++) {
      int i = ix[t];
      long long c = tv_at(m, i)[0];
      if (m->rel[i] == TV_EQ) {
        if (eq >= 0 && tv_at(m, eq)[0] != c) {
          free(ix);
          free(drop);
          return -1;
        }
        if (eq >= 0) {
          drop[i] = 1;
        }
        eq = (eq < 0) ? i : eq;
        continue;
      }
      if (best < 0) {
        best = i;
        continue;
      }
      long long cb = tv_at(m, best)[0];
      int stronger = c < cb || (c == cb && m->rel[i] == TV_GT);
      drop[stronger ? best : i] = 1;
      best = stronger ? i : best;
    }
    s = e;
  }
  k = 0;
  for (int i = 0; i < m->n; i++) {
    if (!drop[i]) {
      if (k != i) {
        memcpy(tv_at(m, k), tv_at(m, i), sizeof(long long) * (size_t)g_tv_nc);
      }
      m->rel[k++] = m->rel[i];
    }
  }
  m->n = k;
  free(ix);
  free(drop);
  return 0;
}

// One unknown eliminated from m: by an equation when there is one, else by
// Fourier-Motzkin.  Returns -1 past a cap, 0 when no unknown is left, else 1.
static int tv_step(TvMat *m, TvMat *out) {
  int ok = 1;
  int er = -1, ec = -1;
  long long ea = 0;
  for (int i = 0; i < m->n; i++) {
    if (m->rel[i] != TV_EQ) {
      continue;
    }
    long long *r = tv_at(m, i);
    for (int j = 1; j < g_tv_nc; j++) {
      long long a = (r[j] < 0) ? -r[j] : r[j];
      if (a != 0 && (er < 0 || a < ea)) {
        er = i;
        ec = j;
        ea = a;
      }
    }
  }
  out->n = 0;
  if (er >= 0) {
    const long long *e = tv_at(m, er);
    long long a = e[ec], sa = (a < 0) ? -1 : 1, aa = (a < 0) ? -a : a;
    for (int i = 0; i < m->n; i++) {
      if (i == er) {
        continue;
      }
      const long long *r = tv_at(m, i);
      long long *o = tv_at(out, out->n);
      long long b = r[ec];
      for (int j = 0; j < g_tv_nc; j++) {
        o[j] = (b == 0) ? r[j] : tv_mac(r[j], aa, e[j], -sa * b, &ok);
      }
      out->rel[out->n++] = m->rel[i];
    }
    return ok ? 1 : -1;
  }
  int best = -1;
  long long cost = 0;
  for (int j = 1; j < g_tv_nc; j++) {
    long long p = 0, n = 0;
    for (int i = 0; i < m->n; i++) {
      long long v = tv_at(m, i)[j];
      p += v > 0;
      n += v < 0;
    }
    if (p + n > 0 && (best < 0 || p * n - p - n < cost)) {
      best = j;
      cost = p * n - p - n;
    }
  }
  if (best < 0) {
    return 0;
  }
  for (int i = 0; i < m->n; i++) {
    const long long *r = tv_at(m, i);
    if (r[best] == 0) {
      if (out->n == TV_ROWS) {
        return -1;
      }
      memcpy(tv_at(out, out->n), r, sizeof(long long) * (size_t)g_tv_nc);
      out->rel[out->n++] = m->rel[i];
    }
  }
  for (int i = 0; i < m->n; i++) {
    const long long *p = tv_at(m, i);
    if (p[best] <= 0) {
      continue;
    }
    for (int k = 0; k < m->n; k++) {
      const long long *q = tv_at(m, k);
      if (q[best] >= 0) {
        continue;
      }
      if (out->n == TV_ROWS) {
        return -1;
      }
      long long g = tn_gcd(p[best], q[best]);
      long long x = -q[best] / g, y = p[best] / g;
      long long *o = tv_at(out, out->n);
      for (int j = 0; j < g_tv_nc; j++) {
        o[j] = tv_mac(p[j], x, q[j], y, &ok);
      }
      out->rel[out->n++] = (m->rel[i] == TV_GT || m->rel[k] == TV_GT) ? TV_GT : TV_GE;
    }
  }
  return ok ? 1 : -1;
}

// The rows have no common solution: 1, else 0 (or past a cap).
static int tv_lp(TvRow **rs, int n) {
  g_tv_nc = g_tv_nmono;
  if (n > TV_ROWS) {
    return 0;
  }
  size_t sz = sizeof(long long) * (size_t)TV_ROWS * (size_t)g_tv_nc;
  TvMat a = {(long long *)calloc(1, sz), (int *)calloc(TV_ROWS, sizeof(int)), n};
  TvMat b = {(long long *)calloc(1, sz), (int *)calloc(TV_ROWS, sizeof(int)), 0};
  int res = 0;
  if (a.a == NULL || a.rel == NULL || b.a == NULL || b.rel == NULL) {
    goto done;
  }
  for (int i = 0; i < n; i++) {
    long long *r = tv_at(&a, i);
    for (int k = 0; k < rs[i]->p->n; k++) {
      r[rs[i]->p->m[k]] = rs[i]->p->a[k];
    }
    a.rel[i] = rs[i]->rel;
  }
  for (;;) {
    if (tv_tidy(&a) < 0) {
      res = 1;
      break;
    }
    int v = tv_step(&a, &b);
    if (v <= 0) {
      break;
    }
    TvMat t = a;
    a = b;
    b = t;
  }
done:
  free(a.a);
  free(a.rel);
  free(b.a);
  free(b.rel);
  return res;
}

// --- conjunctions of literals ----------------------------------------------

static int tv_match(const I10Term *p, const I10Term *t, I10VSet vs, I10Term **bind) {
  if (p->var != NULL) {
    for (int i = 0; i < vs.n; i++) {
      if (vs.v[i] == p->var) {
        if (bind[i] == NULL) {
          bind[i] = (I10Term *)t;
          return 1;
        }
        return strcmp(tn_key(bind[i]), tn_key(t)) == 0;
      }
    }
    return t->var == p->var;
  }
  if (t->var != NULL || p->nargs != t->nargs || strcmp(p->fun->name->base, t->fun->name->base) != 0) {
    return 0;
  }
  for (int i = 0; i < p->nargs; i++) {
    if (!tv_match(p->args[i], t->args[i], vs, bind)) {
      return 0;
    }
  }
  return 1;
}

typedef struct TvLeaf {
  I10Vec rows;              // TvRow *
  TvPoly *dis[TV_DISEQ];    // disequations p != 0
  int nd;
  I10StrSet pos, neg;       // the other literals, by key
  int contra;
} TvLeaf;

static void tv_add_lit(TvLeaf *lf, const I10Lit *lit) {
  const I10Atom *a = lit->a;
  if (a->eq) {
    if (strcmp(tn_key(a->l), tn_key(a->r)) == 0) {
      lf->contra |= lit->neg;
      return;
    }
    int s = tn_sort(a->l);
    if (s >= 0) {
      TvPoly *d = tv_diff(a->l, a->r, s);
      if (d == NULL) {
        return;
      }
      if (!lit->neg) {
        i10_push(&lf->rows, tv_row(d, TV_EQ));
      } else if (lf->nd < TV_DISEQ) {
        lf->dis[lf->nd++] = d;
      }
      return;
    }
  } else if (tn_op(a->l) == TA_LESS) {
    TvPoly *d = tv_diff(a->l->args[1], a->l->args[0], tn_sort(a->l->args[0]));
    TvPoly z = {0, NULL, NULL};
    d = (d != NULL && lit->neg) ? tv_lin(-1, d, 0, &z) : d;
    if (d != NULL) {
      i10_push(&lf->rows, tv_row(d, lit->neg ? TV_GE : TV_GT));
    }
    return;
  }
  const char *k = tn_lit_key(0, a);
  if (i10_ss_has(lit->neg ? &lf->pos : &lf->neg, k)) {
    lf->contra = 1;
  }
  i10_ss_add(lit->neg ? &lf->neg : &lf->pos, k);
}

static void tv_atoms_of(const TvPoly *p, char *in) {
  for (int i = 0; i < p->n; i++) {
    for (int k = 0; k < g_tv_mdeg[p->m[i]]; k++) {
      in[g_tv_mat[p->m[i]][k]] = 1;
    }
  }
}

// The products of the leaf's rows: pairs of inequalities (the last
// TV_PROD), squares of atoms, equations times atoms.
static void tv_products(TvLeaf *lf) {
  int n = lf->rows.n, ni = 0;
  TvRow *ineq[TV_PROD];
  char in[TV_ATOMS] = {0};
  for (int i = n - 1; i >= 0; i--) {
    TvRow *r = (TvRow *)lf->rows.v[i];
    tv_atoms_of(r->p, in);
    if (r->rel != TV_EQ && ni < TV_PROD) {
      ineq[ni++] = r;
    }
  }
  for (int i = 0; i < ni; i++) {
    for (int j = i; j < ni; j++) {
      TvPoly *p = tv_mul(ineq[i]->p, ineq[j]->p);
      if (p != NULL) {
        int gt = ineq[i]->rel == TV_GT && ineq[j]->rel == TV_GT;
        i10_push(&lf->rows, tv_row(p, gt ? TV_GT : TV_GE));
      }
    }
  }
  for (int a = 0; a < g_tv_natoms; a++) {
    if (!in[a]) {
      continue;
    }
    int one[1] = {a}, two[2] = {a, a};
    int m1 = tv_mono(one, 1), m2 = tv_mono(two, 2);
    if (m1 < 0 || m2 < 0) {
      continue;
    }
    TvPoly *sq = tv_new(1);
    sq->m[0] = m2;
    sq->a[0] = 1;
    sq->n = 1;
    i10_push(&lf->rows, tv_row(sq, TV_GE));
    TvPoly at = {1, &m1, (long long[]){1}};
    for (int i = 0; i < n; i++) {
      TvRow *r = (TvRow *)lf->rows.v[i];
      if (r->rel == TV_EQ) {
        TvPoly *p = tv_mul(r->p, &at);
        if (p != NULL) {
          i10_push(&lf->rows, tv_row(p, TV_EQ));
        }
      }
    }
  }
  for (int i = 0; i < n; i++) {
    const TvPoly *p = ((const TvRow *)lf->rows.v[i])->p;
    for (int k = 0; k < p->n; k++) {
      int m = p->m[k], a = g_tv_mat[m][0], b = g_tv_mat[m][1];
      int aa[2] = {a, a}, bb[2] = {b, b};
      if (g_tv_mdeg[m] != 2 || a == b) {
        continue;
      }
      int ma = tv_mono(aa, 2), mb = tv_mono(bb, 2);
      for (int sign = -2; sign <= 2 && ma >= 0 && mb >= 0; sign += 4) {
        TvPair ps[3] = {{ma, 1}, {m, sign}, {mb, 1}};
        TvPoly *sq = tv_collect(ps, 3);
        if (sq != NULL) {
          i10_push(&lf->rows, tv_row(sq, TV_GE));
        }
      }
    }
  }
}

// The leaf's rows with their products are contradictory.
static int tv_case(TvLeaf *lf) {
  int n = lf->rows.n;
  if (++g_tv_lps > TV_LPS || clock() - g_tv_t0 > TV_CPU * CLOCKS_PER_SEC) {
    return 0;
  }
  tv_products(lf);
  int r = tv_lp((TvRow **)lf->rows.v, lf->rows.n);
  lf->rows.n = n;
  return r;
}

// Up to TV_SIGNS atoms of the leaf's nonlinear monomials whose sign no row
// a + c rel 0 bounds, into at (their degree-one monomials).
static int tv_unsigned(const TvLeaf *lf, int *at) {
  char nl[TV_ATOMS] = {0}, sg[TV_ATOMS] = {0};
  for (int i = 0; i < lf->rows.n; i++) {
    const TvPoly *p = ((const TvRow *)lf->rows.v[i])->p;
    int lin = 0, a = -1;
    for (int k = 0; k < p->n; k++) {
      int m = p->m[k];
      if (g_tv_mdeg[m] >= 2) {
        for (int j = 0; j < g_tv_mdeg[m]; j++) {
          nl[g_tv_mat[m][j]] = 1;
        }
      }
      if (g_tv_mdeg[m] > 0) {
        lin++;
        a = (g_tv_mdeg[m] == 1) ? g_tv_mat[m][0] : -1;
      }
    }
    if (lin == 1 && a >= 0) {
      sg[a] = 1;
    }
  }
  int n = 0;
  for (int a = 0; a < g_tv_natoms && n < TV_SIGNS; a++) {
    if (nl[a] && !sg[a]) {
      at[n] = tv_mono(&a, 1);
      n += at[n] >= 0;
    }
  }
  return n;
}

// The conjunction of the literals ls is contradictory: each case of its
// disequations, and when that needs it each sign of its unsigned atoms.
static int tv_leaf(I10Lit **ls, int n) {
  TvLeaf lf;
  memset(&lf, 0, sizeof lf);
  for (int i = 0; i < n && !lf.contra; i++) {
    tv_add_lit(&lf, ls[i]);
  }
  if (lf.contra) {
    return 1;
  }
  int base = lf.rows.n;
  for (int c = 0; c < (1 << lf.nd); c++) {
    lf.rows.n = base;
    for (int i = 0; i < lf.nd; i++) {
      TvPoly z = {0, NULL, NULL};
      TvPoly *d = ((c >> i) & 1) ? tv_lin(-1, lf.dis[i], 0, &z) : lf.dis[i];
      if (d != NULL) {
        i10_push(&lf.rows, tv_row(d, TV_GT));
      }
    }
    if (tv_case(&lf)) {
      continue;
    }
    int at[TV_SIGNS];
    int ns = tv_unsigned(&lf, at), split = lf.rows.n;
    if (ns == 0) {
      return 0;
    }
    for (int s = 0; s < (1 << ns); s++) {
      lf.rows.n = split;
      for (int i = 0; i < ns; i++) {
        TvPoly *p = tv_new(1);
        int neg = (s >> i) & 1;
        p->n = 1;
        p->m[0] = at[i];
        p->a[0] = neg ? -1 : 1;
        i10_push(&lf.rows, tv_row(p, neg ? TV_GT : TV_GE));
      }
      if (!tv_case(&lf)) {
        return 0;
      }
    }
  }
  return 1;
}

// --- the negated conjecture -------------------------------------------------

static const TvDef *tv_def_of(const I10Term *p) {
  if (p->var != NULL || p->fun->name->base[0] == '\x02') {
    return NULL;
  }
  int ix = *i10_sm_slot(&g_tv_defs, p->fun->name->base);
  const TvDef *d = (ix > 0) ? (const TvDef *)g_tv_defv.v[ix - 1] : NULL;
  return (d != NULL && d->np == p->nargs) ? d : NULL;
}

// f when pos, else ~f, in negation normal form: an existential's variables
// fresh constants, a universal $true, defined predicates unfolded.
static I10Form *tv_nnf(const I10Form *f, int pos, int depth) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      int p = pos != f->lit->neg;
      const TvDef *d = a->eq ? NULL : tv_def_of(a->l);
      if (d != NULL && depth < TV_UNFOLD) {
        I10Form *b = d->body;
        for (int i = 0; i < d->np; i++) {
          b = tf_sub_form(b, d->ps[i], a->l->args[i]);
        }
        tv_use(d->tag);
        return tv_nnf(b, p, depth + 1);
      }
      return i10_flit(i10_lit(!p, (I10Atom *)a));
    }
    case I10F_NOT:
      return tv_nnf(f->k[0], !pos, depth);
    case I10F_AND:
    case I10F_OR: {
      int conj = (f->kind == I10F_AND) == pos;
      I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
      for (int i = 0; i < f->n; i++) {
        ks[i] = tv_nnf(f->k[i], pos, depth);
      }
      return i10_flist(conj ? I10F_AND : I10F_OR, ks, f->n);
    }
    case I10F_EQUIV: {
      I10Form *x[2], *y[2];
      for (int i = 0; i < 2; i++) {
        x[i] = tv_nnf(f->k[0], i, depth);
        y[i] = tv_nnf(f->k[1], i, depth);
      }
      int outer = pos ? I10F_AND : I10F_OR, inner = pos ? I10F_OR : I10F_AND;
      I10Form *a[2] = {x[!pos], y[pos]}, *b[2] = {x[pos], y[!pos]};
      I10Form *ks[2] = {i10_flist(inner, a, 2), i10_flist(inner, b, 2)};
      return i10_flist(outer, ks, 2);
    }
    case I10F_CONN:
      return tv_nnf(i10_connective(f->conn, f->k[0], f->k[1]), pos, depth);
    default: {
      if ((f->kind == I10F_ALL) == pos) {
        return i10_ftrue();
      }
      I10Form *b = f->k[0];
      for (int i = 0; i < f->vs.n; i++) {
        I10Name *v = i10_name_var(f->vs.v[i]->base, ++g_i10_counter);
        v->sort = f->vs.v[i]->sort;
        b = tf_sub_form(b, f->vs.v[i], i10_var_term(v));
      }
      return tv_nnf(b, pos, depth);
    }
  }
}

// The literals ls and the formulas fs (in negation normal form) are
// contradictory together: each disjunction is split, the first one first.
static int tv_refute(const I10Vec *ls, I10Form *const *fs, int nf) {
  I10Vec lits = {NULL, 0, 0}, ors = {NULL, 0, 0}, todo = {NULL, 0, 0};
  for (int i = 0; i < ls->n; i++) {
    i10_push(&lits, ls->v[i]);
  }
  for (int i = 0; i < nf; i++) {
    i10_push(&todo, fs[i]);
  }
  while (todo.n > 0) {
    I10Form *f = (I10Form *)todo.v[--todo.n];
    if (f->kind == I10F_LIT) {
      i10_push(&lits, f->lit);
    } else if (f->kind == I10F_AND) {
      for (int i = 0; i < f->n; i++) {
        i10_push(&todo, f->k[i]);
      }
    } else if (f->n == 0) {
      return 1;
    } else {
      i10_push(&ors, f);
    }
  }
  if (++g_tv_leaves > TV_LEAVES) {
    return 0;
  }
  if (tv_leaf((I10Lit **)lits.v, lits.n)) {
    return 1;
  }
  if (ors.n == 0) {
    return 0;
  }
  const I10Form *o = (const I10Form *)ors.v[0];
  for (int i = 0; i < o->n; i++) {
    ors.v[0] = o->k[i];
    if (!tv_refute(&lits, (I10Form *const *)ors.v, ors.n)) {
      return 0;
    }
  }
  return 1;
}

// The subterms of t with an uninterpreted head that hold all of vs.
static void tv_pats(TvFact *f, I10Term *t) {
  if (t->var != NULL) {
    return;
  }
  if (t->fun->name->base[0] != '\x01' && t->fun->name->base[0] != '\x02') {
    I10Form *lit = i10_flit(i10_lit(0, i10_atom(0, t, NULL)));
    if (i10_vs_diff(f->vs, i10_free(lit)).n == 0) {
      i10_push(&f->pats, t);
      return;
    }
  }
  for (int i = 0; i < t->nargs; i++) {
    tv_pats(f, t->args[i]);
  }
}

// The clauses of f when pos, else of ~f, into out (each an I10Vec of
// I10Lit *), the variables of its universal quantifiers into vs: 0 when f
// has an existential quantifier or the clauses pass TV_CNF.
static int tv_cnf(const I10Form *f, int pos, I10VSet *vs, I10Vec *out) {
  switch (f->kind) {
    case I10F_LIT: {
      I10Vec *c = (I10Vec *)i10_alloc(sizeof(I10Vec));
      i10_push(c, i10_lit(pos == f->lit->neg, f->lit->a));
      i10_push(out, c);
      return 1;
    }
    case I10F_NOT:
      return tv_cnf(f->k[0], !pos, vs, out);
    case I10F_CONN:
      return tv_cnf(i10_connective(f->conn, f->k[0], f->k[1]), pos, vs, out);
    case I10F_EQUIV: {
      // a <=> b is (~a | b) & (a | ~b); its negation (a | b) & (~a | ~b).
      I10Form *a = f->k[0], *b = f->k[1], *na = i10_f1(I10F_NOT, a), *nb = i10_f1(I10F_NOT, b);
      I10Form *x[2] = {pos ? na : a, b}, *y[2] = {pos ? a : na, nb};
      I10Form *ks[2] = {i10_flist(I10F_OR, x, 2), i10_flist(I10F_OR, y, 2)};
      return tv_cnf(i10_flist(I10F_AND, ks, 2), 1, vs, out);
    }
    case I10F_AND:
    case I10F_OR: {
      if ((f->kind == I10F_AND) == pos) {
        for (int i = 0; i < f->n; i++) {
          if (!tv_cnf(f->k[i], pos, vs, out) || out->n > TV_CNF) {
            return 0;
          }
        }
        return 1;
      }
      I10Vec acc = {NULL, 0, 0};
      i10_push(&acc, i10_alloc(sizeof(I10Vec)));
      for (int i = 0; i < f->n; i++) {
        I10Vec k = {NULL, 0, 0}, next = {NULL, 0, 0};
        if (!tv_cnf(f->k[i], pos, vs, &k) || (long)acc.n * k.n > TV_CNF) {
          return 0;
        }
        for (int x = 0; x < acc.n; x++) {
          for (int y = 0; y < k.n; y++) {
            const I10Vec *cx = (const I10Vec *)acc.v[x], *cy = (const I10Vec *)k.v[y];
            I10Vec *c = (I10Vec *)i10_alloc(sizeof(I10Vec));
            for (int j = 0; j < cx->n; j++) {
              i10_push(c, cx->v[j]);
            }
            for (int j = 0; j < cy->n; j++) {
              i10_push(c, cy->v[j]);
            }
            i10_push(&next, c);
          }
        }
        acc = next;
      }
      for (int x = 0; x < acc.n; x++) {
        i10_push(out, acc.v[x]);
      }
      return out->n <= TV_CNF;
    }
    default:
      if ((f->kind == I10F_ALL) != pos) {
        return 0;
      }
      *vs = i10_vs_union(*vs, f->vs);
      return tv_cnf(f->k[0], pos, vs, out);
  }
}

// The input record in as a definition ! [X] : (p(X) <=> F) of a predicate
// with none yet: 1 when it is one.
static int tv_def(const I10Input *in) {
  I10Form *f = in->f;
  I10VSet vs = i10_vs_empty();
  while (f->kind == I10F_ALL) {
    vs = i10_vs_union(vs, f->vs);
    f = f->k[0];
  }
  if (f->kind != I10F_EQUIV) {
    return 0;
  }
  for (int side = 0; side < 2; side++) {
    const I10Form *h = f->k[side];
    if (h->kind != I10F_LIT || h->lit->neg || h->lit->a->eq) {
      continue;
    }
    const I10Term *p = h->lit->a->l;
    if (p->fun->name->base[0] == '\x02' || p->nargs != vs.n) {
      continue;
    }
    I10VSet args = i10_vs_empty();
    for (int k = 0; k < p->nargs; k++) {
      if (p->args[k]->var != NULL) {
        args = i10_vs_union(args, i10_vs_of(&p->args[k]->var, 1));
      }
    }
    int *slot = i10_sm_slot(&g_tv_defs, p->fun->name->base);
    if (args.n != vs.n || i10_vs_diff(vs, args).n != 0 || *slot != 0) {
      continue;
    }
    TvDef *d = (TvDef *)i10_alloc(sizeof(TvDef));
    d->tag = in->tag;
    d->np = p->nargs;
    d->ps = (I10Name **)i10_alloc(sizeof(I10Name *) * (size_t)(d->np + 1));
    for (int k = 0; k < d->np; k++) {
      d->ps[k] = p->args[k]->var;
    }
    d->body = f->k[1 - side];
    i10_push(&g_tv_defv, d);
    *slot = g_tv_defv.n;
    return 1;
  }
  return 0;
}

// The definitions, and the other clauses, of the input's axioms; a ground
// clause is read when a conjecture has one of its uninterpreted subterms.
static void tv_setup(void) {
  memset(&g_tv_defs, 0, sizeof g_tv_defs);
  memset(&g_tv_defv, 0, sizeof g_tv_defv);
  memset(&g_tv_facts, 0, sizeof g_tv_facts);
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    if (in->conj || ta_const(in->f) || tv_def(in)) {
      continue;
    }
    I10VSet vs = i10_vs_empty();
    I10Vec cs = {NULL, 0, 0};
    if (!tv_cnf(in->f, 1, &vs, &cs)) {
      continue;
    }
    for (int c = 0; c < cs.n; c++) {
      const I10Vec *cl = (const I10Vec *)cs.v[c];
      if (cl->n > TV_CLAUSE) {
        continue;
      }
      TvFact *t = (TvFact *)i10_alloc(sizeof(TvFact));
      t->tag = in->tag;
      t->n = cl->n;
      t->lits = (I10Lit **)cl->v;
      I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(cl->n + 1));
      for (int j = 0; j < cl->n; j++) {
        ks[j] = i10_flit(t->lits[j]);
      }
      t->vs = i10_vs_inter(vs, i10_free(i10_flist(I10F_OR, ks, cl->n)));
      for (int j = 0; j < cl->n; j++) {
        tv_pats(t, t->lits[j]->a->l);
        if (t->lits[j]->a->eq) {
          tv_pats(t, t->lits[j]->a->r);
        }
      }
      if (t->pats.n > 0) {
        i10_push(&g_tv_facts, t);
      }
    }
  }
}

// The subterms of t not yet in seen, into terms.
static void tv_subterms(const I10Term *t, I10Vec *terms, I10StrSet *seen) {
  if (t->var != NULL) {
    return;
  }
  for (int i = 0; i < t->nargs; i++) {
    tv_subterms(t->args[i], terms, seen);
  }
  const char *k = tn_key(t);
  if (!i10_ss_has(seen, k)) {
    i10_ss_add(seen, k);
    i10_push(terms, (void *)t);
  }
}

static void tv_form_terms(const I10Form *f, I10Vec *terms, I10StrSet *seen) {
  if (f->kind == I10F_LIT) {
    tv_subterms(f->lit->a->l, terms, seen);
    if (f->lit->a->eq) {
      tv_subterms(f->lit->a->r, terms, seen);
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    tv_form_terms(f->k[i], terms, seen);
  }
}

// The instances of the clauses on the terms from the index from on, in
// negation normal form and without their false literals, into out: 0 when
// one is false.
static int tv_instances(const I10Vec *terms, int from, I10StrSet *done, I10Vec *out) {
  for (int i = from; i < terms->n; i++) {
    const I10Term *t = (const I10Term *)terms->v[i];
    for (int k = 0; k < g_tv_facts.n; k++) {
      const TvFact *f = (const TvFact *)g_tv_facts.v[k];
      for (int j = 0; j < f->pats.n; j++) {
        I10Term **bind = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
        if (!tv_match((const I10Term *)f->pats.v[j], t, f->vs, bind)) {
          continue;
        }
        const char *key = i10_fmt("%d", k);
        for (int v = 0; v < f->vs.n; v++) {
          key = i10_fmt("%s,%s", key, tn_key(bind[v]));
        }
        if (i10_ss_has(done, key) || out->n >= TV_INST) {
          continue;
        }
        i10_ss_add(done, key);
        I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
        int n = 0, sat = 0;
        for (int c = 0; c < f->n && !sat; c++) {
          I10Term *l = f->lits[c]->a->l, *r = f->lits[c]->a->r;
          for (int v = 0; v < f->vs.n; v++) {
            l = tf_sub_term(l, f->vs.v[v], bind[v]);
            r = (r != NULL) ? tf_sub_term(r, f->vs.v[v], bind[v]) : NULL;
          }
          I10Form *g = tn_lit(i10_lit(f->lits[c]->neg, i10_atom(f->lits[c]->a->eq, l, r)));
          if (i10_is_true(g)) {
            sat = 1;
          } else if (!i10_is_false(g)) {
            ks[n++] = tv_nnf(g, 1, 0);
          }
        }
        if (sat) {
          continue;
        }
        tv_use(f->tag);
        if (n == 0) {
          return 0;
        }
        i10_push(out, (n == 1) ? ks[0] : i10_flist(I10F_OR, ks, n));
      }
    }
  }
  return 1;
}

// f, a closed formula, holds in arithmetic given the definitions and facts.
static int tv_valid(I10Form *f) {
  memset(&g_tv_akey, 0, sizeof g_tv_akey);
  memset(&g_tv_mkey, 0, sizeof g_tv_mkey);
  memset(&g_tv_used, 0, sizeof g_tv_used);
  memset(&g_tv_usedv, 0, sizeof g_tv_usedv);
  g_tv_natoms = 0;
  g_tv_nmono = 0;
  g_tv_leaves = 0;
  g_tv_lps = 0;
  tv_mono(NULL, 0);
  g_tv_t0 = clock();
  long long counter = g_i10_counter;
  I10Vec fs = {NULL, 0, 0}, terms = {NULL, 0, 0}, none = {NULL, 0, 0};
  I10StrSet seen, done;
  memset(&seen, 0, sizeof seen);
  memset(&done, 0, sizeof done);
  i10_push(&fs, tv_nnf(f, 0, 0));
  int r = 1;
  for (int round = 0, from = 0, upto = 0; round < 2 && r; round++) {
    for (int i = upto; i < fs.n; i++) {
      tv_form_terms((const I10Form *)fs.v[i], &terms, &seen);
    }
    upto = fs.n;
    r = tv_instances(&terms, from, &done, &fs);
    from = terms.n;
  }
  r = !r || tv_refute(&none, (I10Form *const *)fs.v, fs.n);
  g_i10_counter = counter;
  return r;
}

// The conjecture in, normalized when norm: $true when it is valid, and its
// citation.
static void tv_record(I10Input *in, int norm) {
  const char *src = i10_fmt("file('%s', %s)", g_cli_probpath, in->tag);
  if (norm) {
    src = i10_fmt("inference(theory_normalization, [status(thm)], [%s])", src);
  }
  if (strcmp(in->role, "conjecture") == 0 && !ta_const(in->f) && tv_valid(in->f)) {
    for (int i = 0; i < g_tv_usedv.n; i++) {
      const char *tag = (const char *)g_tv_usedv.v[i], *by = prov_intro_src(tag);
      by = (by != NULL) ? by : i10_fmt("file('%s', %s)", g_cli_probpath, tag);
      src = i10_fmt("%s, %s", src, by);
    }
    src = i10_fmt("inference(arithmetic_decision, [status(thm)], [%s])", src);
    in->f = i10_ftrue();
    norm = 1;
  }
  if (norm && prov_intro_src(in->tag) == NULL) {
    prov_intro_note(in->tag, src);
  }
}
