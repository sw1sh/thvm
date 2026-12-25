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
// false literals.  The conjunction of all that is decided by CDCL(T)
// (tv_smt): the SAT solver (src/cdcl/) picks a model of its propositional
// skeleton, after the literals that integer bounds force are asserted; the
// literals that make it true in the model, a case, are refuted a prefix at a
// time in the order of their decision levels; the negation of a core of a
// refuted prefix is learned, until no model is left.  A case, a
// conjunction of literals with the equations its bounds imply, is refuted
// by linear arithmetic over the monomials of its
// polynomials (tff_poly.c) taken as unknowns, strengthened with the
// products of pairs of its inequalities, of its equations and atoms, and
// the squares of its atoms, those whose nonlinear monomials all occur in
// its rows (then, when that fails, also some of those some of whose do),
// and the squares of the sums and differences of two atoms that it
// multiplies (a Positivstellensatz certificate of low degree), and for
// integer unknowns with cuts (p > 0 is p >= 1; the gcd of the coefficients
// divides the constant); then with products of degree 3 and up a simplex
// picks (tv_prod3); when that is not enough, each sign (positive,
// zero, negative) of the atoms of its nonlinear monomials that no row
// bounds is a case.  An integer x and $to_rat(x) are one unknown, since
// $to_rat is an order embedding.  Fourier-Motzkin elimination decides the
// linear part.
// Every step is a weakening or holds in the standard models, so a
// refutation shows the conjecture valid; the record becomes $true, cited
// as inference(arithmetic_decision, [status(thm)], [...]) with the
// axioms it read.  Past a cap (TV_*) or a coefficient past 2^60 a case
// counts as not refuted.
//
// When that fails a wide pass (g_tv_wide) tries again with more instances:
// a subterm holding only some variables is a pattern too, matching is
// modulo arithmetic (tv_match_mod, tv_solve_deferred), a binding left
// incomplete is completed by another pattern, by a literal of the negated
// conjecture, or by 0, 1 and the smallest terms of its sort (tv_complete),
// a clause yields at most a quarter of the instances, and a case first
// substitutes its equations (tv_elim), an integer equation of two atoms
// without a unit coefficient over a fresh integer parameter (tv_param).  Any instance of a clause holds, so
// this only changes which are tried.
//
// Every slice of a schedule parses the problem again.  The decision reads
// only the text the erasure reads, so the first slice that fails on a
// conjecture records it in the schedule's memo (FINDPROOF_TV_MEMO) and a
// later slice with the same text and conjecture skips the decision.

#include <math.h>
#include <time.h>

#define TV_LEAVES 1024   // models checked per conjecture
#define TV_DISEQ  3      // disequations split per case
#define TV_DISEQS 32     // of the disequations read, to choose them from
#define TV_PROD   256    // products of rows per case
#define TV_PROD1  32     // of them, products some of whose monomials are new
#define TV_DEG    6      // degree of a product of rows
#define TV_MDEG   12     // degree of a monomial
#define TV_ATOMS  48
#define TV_COLS   256    // monomials
#define TV_ROWS   4096   // rows during elimination
#define TV_UNFOLD 3      // nested definition unfoldings
#define TV_SIGNS  3      // atoms split by sign per case
#define TV_UNSIGN 16     // unsigned atoms tried for a forced sign
#define TV_LPS    1024   // eliminations per case
#define TV_CPU    2      // seconds per conjecture
#define TV_WIDE_MS 2000  // CPU milliseconds of the wide pass
#define TV_BYTES  ((size_t)256 << 20)   // memory of a pass
#define TV_CNF    8      // clauses of an axiom
#define TV_CLAUSE 8      // literals of a clause
#define TV_GROUND 2      // rounds joining ground clauses
#define TV_UNIV   6      // terms a universal of the negated conjecture ranges over
#define TV_UINST  16     // instances of one such universal
#define TV_UTOTAL 64     // instances of them all
#define TV_UVARS  4      // and its variables
#define TV_INST   96     // instances of clauses per conjecture
#define TV_BIG    (1LL << 60)
#define TV_DEFER  4      // equations a pattern sets aside when matched modulo arithmetic
#define TV_ENUM   8      // terms a variable ranges over besides its patterns' bindings
#define TV_ELIM   16     // equations a leaf eliminates
#define TV_TRIES  20000  // matches tried completing the patterns of a conjecture

enum { TV_GE, TV_GT, TV_EQ };

// A polynomial over the atom monomials with integer coefficients: the
// monomial ids ascending, 0 the constant monomial.
typedef struct TvPoly {
  int n;
  int *m;
  long long *a;
} TvPoly;

// p >= 0, p > 0 or p = 0, and its item when certifying (else -1).
typedef struct TvRow {
  TvPoly *p;
  int rel;
  int item;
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
  I10Vec part;      // the wide pass: subterms with an uninterpreted head and some variables
  int wide;         // Skolemized: for the wide pass only
  int sk0, sk1;     // its Skolem symbols, g_tv_sk[sk0 .. sk1)
} TvFact;

static I10StrMap g_tv_defs;     // predicate name -> index + 1 in g_tv_defv
static I10Vec    g_tv_defv;
static I10Vec    g_tv_facts;
static I10StrMap g_tv_used;     // label -> first used occurrence, plus one
static I10Vec    g_tv_usedv;

static I10StrMap g_tv_akey;     // an atom's key -> id + 1
static int       g_tv_natoms;
static int       g_tv_aint[TV_ATOMS];
static const I10Term *g_tv_aterm[TV_ATOMS];
static I10StrMap g_tv_mkey;     // a monomial's key -> id + 1
static int       g_tv_nmono;
static int       g_tv_mint[TV_COLS];
static int       g_tv_mdeg[TV_COLS];
static int       g_tv_mat[TV_COLS][TV_MDEG];
static int       g_tv_leaves;
static int       g_tv_lps;
static clock_t   g_tv_t0;
static size_t    g_tv_held0;    // g_i10_held at the start of the pass
static int       g_tv_wide;     // the second pass: matching modulo arithmetic,
                                // partial patterns, congruence by elimination
static int       g_tv_tries;
static I10Vec    g_tv_ground;   // the literals of the negated conjecture (I10Lit *)
static I10Vec    g_tv_hyp;      // l - r of its arithmetic equations (TnPoly *)
static int       g_tv_skolem;   // tv_cnf replaces existential variables by Skolem terms
static I10VSet   g_tv_scope;    // the universal variables tv_cnf is under
static int       g_tv_nsk;

// Where a formula of the pass comes from, for the proof (tff_cert.c): the
// negated conjecture, or the instance of fact k under bind.
enum { TV_P_CONJ, TV_P_INST };

typedef struct TvProv {
  int       kind;
  int       k;
  I10Term **bind;
  I10Vec    defs;   // the tags of the definitions unfolded in it
  I10Form  *pre;    // the negated conjecture: before tv_univ, when that changed it
} TvProv;

static I10Vec        g_tv_fs;      // the pass's formulas (I10Form *)
static I10Vec        g_tv_fprov;   // where each comes from (TvProv *)
static I10Vec        g_tv_lemma;   // the refuted literals each clause tv_smt learns negates (I10Vec *)
static const TvProv *g_tv_false;   // an instance that is false outright
static I10Vec        g_tv_unfold;  // the tags of the definitions tv_nnf unfolds
static I10Vec        g_tv_sk;      // the names of tv_skolem's symbols

// --- certificates -----------------------------------------------------------
//
// Under --proof the proof (tff_cert.c) refutes each lemma again with
// g_tv_cert set (tv_certify), and the leaf records how, case by case: the
// items of the case (its literals and split literals, and the cuts,
// products, squares and roundings it derives) and the combination of them
// that is a violated constant.  When that fails, the lemma is refuted again
// with the equations integer bounds imply and the wide pass's eliminations,
// and the leaf's literals are then derived from the lemma's: an equation
// x = c by antisymmetry from two bounds, an equation solved for an atom,
// and a literal with an equation's atom replaced by its value (congruence).

enum { TV_I_HYP, TV_I_SPLIT, TV_I_CUT, TV_I_PROD, TV_I_TPROD, TV_I_SQ, TV_I_ROUND, TV_I_LIT, TV_I_ANTI,
       TV_I_EQN, TV_I_CONG };

// The sum of m[i] times item it[i] (ascending), over den.
typedef struct TvComb {
  int        n;
  int       *it;
  long long *m;
  long long  den;
} TvComb;

// HYP: literal a of the leaf, its row scaled by scale; SPLIT: the split
// literal of sign sign (1 positive, 0 zero, -1 negative) of the disequation
// literal b (a = 0, its row scaled by scale) or of atom b (a = 1); CUT: the
// combination c, strict, read as at least 1; PROD: items a times b; TPROD:
// item a, an equation, times atom b; SQ: the square of atom a (b < 0) or of
// atom a plus sign times atom b; ROUND: the combination c divided by
// c->den, its constant rounded down; LIT: literal a of the lemma, as a
// premise of the steps below; ANTI: p = 0 from items a (p >= 0) and b
// (-p >= 0); EQN: the equation ta = tb, c->den times which the combination
// c of equations is; CONG: literal item b with every occurrence of the left
// side of equation item a replaced by its right side.
typedef struct TvItem {
  int            kind;
  int            a, b, sign;
  long long      scale;
  TvComb        *c;
  const I10Term *ta, *tb;   // the terms of atoms a and b it names, or an EQN's sides
  const I10Lit  *lit;       // a LIT's, EQN's or CONG's literal, as printed
} TvItem;

// A case's refutation: its items and the integer combination fin of them,
// the constant k, which violates the relation the items give it; or a
// literal false by normalization (identity), or two complementary literals
// (pair).  With src, the leaf's literals are derived: leaf literal i is the
// literal of item src[i], or literal i of the lemma when src[i] < 0, and
// canon[i] is it as the leaf read it.  A pair whose second is -2 is a leaf
// literal and zero, the equation of a sign split (tff_cert.c).
typedef struct TvCase {
  I10Vec        items;
  TvComb       *fin;
  long long     k;
  int           identity, pair[2];
  const int    *src;
  I10Lit      **canon;
  const I10Lit *zero;
} TvCase;

typedef struct TvCert {
  I10Vec     items;      // the current case's (TvItem *)
  I10Vec     cases;      // TvCase *
  TvComb    *fin;        // the current case's refutation
  long long  k;
  int        identity, pair[2];
  I10StrMap  keys;       // an uninterpreted literal's key -> its literal + 1
  int        fail;       // a coefficient overflowed, or a derivation is missing
  int       *src;        // by leaf literal, its item or -1 (TvCase), when derived
  I10Lit   **plit;       // by leaf literal, as printed
  I10Lit   **canon;
} TvCert;

static TvCert   *g_tv_cert;
static int       g_tv_curlit;   // the literal tv_add_lit reads
static long long g_tv_dscale;   // the factor tv_diff scaled its polynomial by

static clock_t tv_cpu_now(void) {
#ifdef THVM_TPTP_EMBEDDED
  struct timespec ts;
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0) {
    return (clock_t)ts.tv_sec * CLOCKS_PER_SEC +
           (clock_t)((double)ts.tv_nsec * (CLOCKS_PER_SEC / 1e9));
  }
#endif
  return clock();
}

#ifdef THVM_TPTP_EMBEDDED
static double g_tv_emb_budget_sec = 0.0;
static u64    g_tv_emb_memo[64];
static int    g_tv_emb_nmemo = 0;

static void tv_emb_memo_reset(double budget_sec) {
  g_tv_emb_budget_sec = budget_sec;
  g_tv_emb_nmemo = 0;
}
#endif

static void tv_start(void) {
  g_tv_t0 = tv_cpu_now();
  g_tv_held0 = g_i10_held;
}

// The pass's CPU or memory budget is spent.
static int tv_spent(void) {
  if (g_i10_held - g_tv_held0 > TV_BYTES) {
    return 1;
  }
#ifdef THVM_TPTP_EMBEDDED
  if (cli_fe_late()) {
    return 1;
  }
  if (g_tv_emb_budget_sec > 0.0) {
    clock_t cap = (clock_t)(g_tv_emb_budget_sec * (double)CLOCKS_PER_SEC);
    clock_t lim = g_tv_wide ? (clock_t)TV_WIDE_MS * CLOCKS_PER_SEC / 1000
                            : (clock_t)TV_CPU * CLOCKS_PER_SEC;
    if (cap < lim) {
      lim = cap;
    }
    return tv_cpu_now() - g_tv_t0 > lim;
  }
#endif
  clock_t lim = g_tv_wide ? (clock_t)TV_WIDE_MS * CLOCKS_PER_SEC / 1000
                          : (clock_t)TV_CPU * CLOCKS_PER_SEC;
  return tv_cpu_now() - g_tv_t0 > lim;
}

static void tv_use(const char *tag) {
  if (tag == NULL) {
    return;
  }
  int *first = i10_sm_slot(&g_tv_used, tag);
  if (!*first) {
    *first = g_tv_usedv.n + 1;
  } else {
    for (int i = *first - 1; i < g_tv_usedv.n; i++) {
      if (g_tv_usedv.v[i] == tag) {
        return;
      }
    }
  }
  i10_push(&g_tv_usedv, (void *)tag);
}

// --- atoms, monomials, polynomials ------------------------------------------

static int tv_mono(const int *at, int deg);

// No atoms, and the constant monomial alone: per pass, and in the wide pass
// per conjunction.
static void tv_tables(void) {
  memset(&g_tv_akey, 0, sizeof g_tv_akey);
  memset(&g_tv_mkey, 0, sizeof g_tv_mkey);
  g_tv_natoms = 0;
  g_tv_nmono = 0;
  tv_mono(NULL, 0);
}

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
    int top = tn_op(t);
    g_tv_aint[g_tv_natoms] = (tn_sort(t) == TA_INT || top == TA_FLOOR || top == TA_CEIL ||
                              top == TA_TRUNC || top == TA_ROUND || top == TA_TOINT ||
                              top == TA_QE || top == TA_QT || top == TA_QF);
    g_tv_aterm[g_tv_natoms] = t;
    *slot = ++g_tv_natoms;
  }
  return *slot - 1;
}

// The table key of the monomial of the atoms at.
static const char *tv_mono_key(const int *at, int deg, char key[12 * 2 * TV_DEG + 1]) {
  int n = 0;
  key[0] = '\0';
  for (int i = 0; i < deg; i++) {
    n += sprintf(key + n, ".%d", at[i]);
  }
  return key;
}

static int tv_int_cmp(const void *a, const void *b) {
  return *(const int *)a - *(const int *)b;
}

// The id of the monomial of the atoms at (ascending), or -1 past the caps.
static int tv_mono(const int *at, int deg) {
  if (deg > TV_MDEG) {
    return -1;
  }
  char buf[12 * 2 * TV_DEG + 1];
  const char *k = tv_mono_key(at, deg, buf);
  int id1 = i10_sm_get(&g_tv_mkey, k);
  if (id1 == 0) {
    if (g_tv_nmono == TV_COLS) {
      return -1;
    }
    int *slot = i10_sm_slot(&g_tv_mkey, i10_strn(k, strlen(k)));
    int id = g_tv_nmono++;
    g_tv_mdeg[id] = deg;
    g_tv_mint[id] = 1;
    for (int i = 0; i < deg; i++) {
      g_tv_mat[id][i] = at[i];
      g_tv_mint[id] &= g_tv_aint[at[i]];
    }
    *slot = id1 = id + 1;
  }
  return id1 - 1;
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
static TvPoly *tv_from_tn(const TnPoly *d) {
  int ok = 1;
  long long den = 1;
  for (int i = 0; i < d->n; i++) {
    if (ta_abs(d->m[i]->c.n) > TV_BIG || d->m[i]->c.d > TV_BIG) {
      return NULL;
    }
    den = tv_lcm(den, (long long)d->m[i]->c.d, &ok);
  }
  TvPair *ps = (TvPair *)i10_alloc(sizeof(TvPair) * (size_t)(d->n + 1));
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    int at[TV_MDEG];
    if (m->n > TV_MDEG) {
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
    ps[i].a = tv_mac((long long)m->c.n, den / (long long)m->c.d, 0, 0, &ok);
    if (ps[i].m < 0) {
      return NULL;
    }
  }
  g_tv_dscale = den;
  return ok ? tv_collect(ps, d->n) : NULL;
}

static TvPoly *tv_poly_of(const I10Term *t, int s) {
  g_tn_fail = 0;
  TnPoly *d = tn_poly(t, s);
  return g_tn_fail ? NULL : tv_from_tn(d);
}

// integer coefficients, or NULL past a cap.
static TvPoly *tv_diff(const I10Term *l, const I10Term *r, int s) {
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(l, s), tn_scale(tn_poly(r, s), tn_num(s, -1)));
  return g_tn_fail ? NULL : tv_from_tn(d);
}

static int tv_integral(const TvPoly *p) {
  for (int i = 0; i < p->n; i++) {
    if (!g_tv_mint[p->m[i]]) {
      return 0;
    }
  }
  return 1;
}

static TvComb *tv_comb_new(int n) {
  TvComb *c = (TvComb *)malloc(sizeof(TvComb) + (sizeof(long long) + sizeof(int)) * (size_t)(n + 1));
  if (c != NULL) {
    c->n = 0;
    c->m = (long long *)(c + 1);
    c->it = (int *)(c->m + n + 1);
    c->den = 1;
  }
  return c;
}

static TvComb *tv_comb_unit(int item) {
  TvComb *c = tv_comb_new(1);
  if (c != NULL) {
    c->it[0] = item;
    c->m[0] = 1;
    c->n = 1;
  }
  return c;
}

static TvComb *tv_comb_dup(const TvComb *a) {
  TvComb *c = (a != NULL) ? tv_comb_new(a->n) : NULL;
  if (c != NULL) {
    c->n = a->n;
    c->den = a->den;
    memcpy(c->it, a->it, sizeof(int) * (size_t)a->n);
    memcpy(c->m, a->m, sizeof(long long) * (size_t)a->n);
  }
  return c;
}

static void tv_comb_reduce(TvComb *c) {
  long long g = c->den;
  for (int i = 0; i < c->n; i++) {
    g = tn_gcd(g, c->m[i]);
  }
  for (int i = 0; i < c->n && g > 1; i++) {
    c->m[i] /= g;
  }
  c->den /= (g > 1) ? g : 1;
}

// x p + y q, or NULL (the certificate failed) past TV_BIG.
static TvComb *tv_comb_lin(long long x, const TvComb *p, long long y, const TvComb *q) {
  if (p == NULL || q == NULL) {
    g_tv_cert->fail = 1;
    return NULL;
  }
  int ok = 1;
  long long g = tn_gcd(p->den, q->den);
  long long xs = tv_mac(x, q->den / g, 0, 0, &ok), ys = tv_mac(y, p->den / g, 0, 0, &ok);
  TvComb *c = tv_comb_new(p->n + q->n);
  if (c == NULL) {
    g_tv_cert->fail = 1;
    return NULL;
  }
  c->den = tv_mac(p->den / g, q->den, 0, 0, &ok);
  for (int i = 0, j = 0; i < p->n || j < q->n;) {
    int a = (i < p->n) ? p->it[i] : 0x7fffffff, b = (j < q->n) ? q->it[j] : 0x7fffffff;
    int it = (a < b) ? a : b;
    long long u = (a == it) ? p->m[i++] : 0, w = (b == it) ? q->m[j++] : 0;
    long long v = tv_mac(u, xs, w, ys, &ok);
    if (v != 0) {
      c->it[c->n] = it;
      c->m[c->n++] = v;
    }
  }
  if (!ok) {
    free(c);
    g_tv_cert->fail = 1;
    return NULL;
  }
  tv_comb_reduce(c);
  return c;
}

// c divided by g, in place.
static TvComb *tv_comb_div(TvComb *c, long long g) {
  int ok = 1;
  if (c != NULL) {
    c->den = tv_mac(c->den, g, 0, 0, &ok);
  }
  if (c == NULL || !ok) {
    free(c);
    g_tv_cert->fail = 1;
    return NULL;
  }
  tv_comb_reduce(c);
  return c;
}

// A copy of c in the arena, as an item's or a case's.
static TvComb *tv_comb_keep(const TvComb *a) {
  TvComb *c = (TvComb *)i10_alloc(sizeof(TvComb));
  c->n = a->n;
  c->den = a->den;
  c->it = (int *)i10_alloc(sizeof(int) * (size_t)(a->n + 1));
  c->m = (long long *)i10_alloc(sizeof(long long) * (size_t)(a->n + 1));
  memcpy(c->it, a->it, sizeof(int) * (size_t)a->n);
  memcpy(c->m, a->m, sizeof(long long) * (size_t)a->n);
  return c;
}

static int tv_item(int kind, int a, int b, int sign, long long scale, const TvComb *c) {
  TvItem *x = (TvItem *)i10_alloc(sizeof(TvItem));
  x->kind = kind;
  x->a = a;
  x->b = b;
  x->sign = sign;
  x->scale = scale;
  x->c = (c != NULL) ? tv_comb_keep(c) : NULL;
  x->ta = (kind == TV_I_SQ) ? g_tv_aterm[a] : NULL;
  x->tb = (kind == TV_I_TPROD || (kind == TV_I_SPLIT && a == 1) || (kind == TV_I_SQ && b >= 0)) ? g_tv_aterm[b]
                                                                                                 : NULL;
  x->lit = NULL;
  i10_push(&g_tv_cert->items, x);
  return g_tv_cert->items.n - 1;
}

// The row's combination *cb replaced by a new item over it: a CUT, or a
// ROUND dividing it by g.
static void tv_cert_derive(TvComb **cb, int kind, long long g) {
  TvComb *c = tv_comb_div(*cb, g);
  *cb = NULL;
  if (c != NULL) {
    int ix = tv_item(kind, 0, 0, 0, 1, c);
    free(c);
    *cb = tv_comb_unit(ix);
  }
}

// The current case is refuted by the combination f, whose row is the
// constant c.
static void tv_cert_fin(const TvComb *f, long long c) {
  int ok = 1;
  if (f == NULL) {
    g_tv_cert->fail = 1;
    return;
  }
  g_tv_cert->k = tv_mac(c, f->den, 0, 0, &ok);
  g_tv_cert->fin = tv_comb_keep(f);
  g_tv_cert->fin->den = 1;
  g_tv_cert->fail |= !ok;
}

// The equation f = 0 whose unknowns' gcd g does not divide its constant:
// f / g >= 0 and -f / g >= 0 rounded add up to -1.
static void tv_cert_eqgcd(const TvComb *f, long long g) {
  TvComb *p = tv_comb_div(tv_comb_dup(f), g), *q = tv_comb_div(tv_comb_dup(f), g);
  if (p == NULL || q == NULL) {
    free(p);
    free(q);
    g_tv_cert->fail = 1;
    return;
  }
  for (int i = 0; i < q->n; i++) {
    q->m[i] = -q->m[i];
  }
  int a = tv_item(TV_I_ROUND, 0, 0, 0, 1, p);
  int b = tv_item(TV_I_ROUND, 0, 0, 0, 1, q);
  TvComb s = {2, (int[]){a, b}, (long long[]){1, 1}, 1};
  free(p);
  free(q);
  tv_cert_fin(&s, -1);
}

// The current case refuted: its items and refutation kept.
static void tv_cert_case(void) {
  TvCert *c = g_tv_cert;
  TvCase *k = (TvCase *)i10_alloc(sizeof(TvCase));
  for (int i = 0; i < c->items.n; i++) {
    i10_push(&k->items, c->items.v[i]);
  }
  k->fin = c->fin;
  k->k = c->k;
  k->identity = c->identity;
  k->pair[0] = c->pair[0];
  k->pair[1] = c->pair[1];
  k->src = c->src;
  k->canon = c->canon;
  k->zero = NULL;
  c->fail |= k->fin == NULL && k->identity < 0 && k->pair[0] < 0;
  i10_push(&c->cases, k);
  c->fin = NULL;
  c->identity = -1;
  c->pair[0] = c->pair[1] = -1;
}

static int tv_cert_mark(void) {
  return (g_tv_cert != NULL) ? g_tv_cert->items.n : 0;
}

static void tv_cert_cut(int n) {
  if (g_tv_cert != NULL) {
    g_tv_cert->items.n = n;
    g_tv_cert->fin = NULL;
  }
}

// The row p rel 0 (an integral p > 0 as p - 1 >= 0), and when certifying its
// item: of kind with a, b, sign and scale (TvItem), then its cut.
static TvRow *tv_row(TvPoly *p, int rel, int kind, int a, int b, int sign, long long scale) {
  TvRow *r = (TvRow *)i10_alloc(sizeof(TvRow));
  r->p = p;
  r->rel = rel;
  r->item = (g_tv_cert != NULL) ? tv_item(kind, a, b, sign, scale, NULL) : -1;
  if (rel == TV_GT && tv_integral(p)) {
    TvPoly one = {1, (int[]){0}, (long long[]){-1}};
    TvPoly *q = tv_lin(1, p, 1, &one);
    if (q != NULL) {
      r->p = q;
      r->rel = TV_GE;
      if (g_tv_cert != NULL) {
        TvComb *u = tv_comb_unit(r->item);
        r->item = (u != NULL) ? tv_item(TV_I_CUT, 0, 0, 0, 1, u) : -1;
        g_tv_cert->fail |= u == NULL;
        free(u);
      }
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
// When certifying, cb is its combination, and a violated row refutes the
// case.
static int tv_norm(long long *r, int *rel, TvComb **cb) {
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
    if (!ok && cb != NULL) {
      tv_cert_fin(*cb, c);
    }
    return ok ? 0 : -1;
  }
  if (integral && *rel == TV_GT) {
    r[0] -= 1;
    *rel = TV_GE;
    if (cb != NULL) {
      tv_cert_derive(cb, TV_I_CUT, 1);
    }
  }
  if (integral) {
    if (*rel == TV_EQ && r[0] % g != 0) {
      if (cb != NULL) {
        tv_cert_eqgcd(*cb, g);
      }
      return -1;
    }
    if (cb != NULL && *rel != TV_EQ && r[0] % g != 0) {
      tv_cert_derive(cb, TV_I_ROUND, g);
    } else if (cb != NULL) {
      *cb = tv_comb_div(*cb, g);
    }
    r[0] = (*rel == TV_EQ) ? r[0] / g : tv_floor_div(r[0], g);
  } else {
    g = tn_gcd(g, r[0]);
    if (cb != NULL) {
      *cb = tv_comb_div(*cb, g);
    }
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
  TvComb **cb;    // when certifying, each row's combination (owned)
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
    int v = tv_norm(r, &rel, (m->cb != NULL) ? &m->cb[i] : NULL);
    if (v < 0) {
      return -1;
    }
    if (v > 0) {
      if (k != i) {
        memcpy(tv_at(m, k), r, sizeof(long long) * (size_t)g_tv_nc);
      }
      if (m->cb != NULL && k != i) {
        m->cb[k] = m->cb[i];
        m->cb[i] = NULL;
      }
      m->rel[k++] = rel;
    } else if (m->cb != NULL) {
      free(m->cb[i]);
      m->cb[i] = NULL;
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
          if (m->cb != NULL) {
            TvComb *f = tv_comb_lin(1, m->cb[eq], -1, m->cb[i]);
            tv_cert_fin(f, tv_at(m, eq)[0] - c);
            free(f);
          }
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
      if (m->cb != NULL && k != i) {
        m->cb[k] = m->cb[i];
        m->cb[i] = NULL;
      }
      m->rel[k++] = m->rel[i];
    } else if (m->cb != NULL) {
      free(m->cb[i]);
      m->cb[i] = NULL;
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
  for (int i = 0; out->cb != NULL && i < out->n; i++) {
    free(out->cb[i]);
    out->cb[i] = NULL;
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
      if (out->cb != NULL) {
        out->cb[out->n] = (b == 0) ? tv_comb_dup(m->cb[i]) : tv_comb_lin(aa, m->cb[i], -sa * b, m->cb[er]);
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
      if (out->cb != NULL) {
        out->cb[out->n] = tv_comb_dup(m->cb[i]);
      }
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
      if (out->cb != NULL) {
        out->cb[out->n] = tv_comb_lin(x, m->cb[i], y, m->cb[k]);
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
  int cert = g_tv_cert != NULL;
  TvMat a = {(long long *)calloc(1, sz), (int *)calloc(TV_ROWS, sizeof(int)),
             cert ? (TvComb **)calloc(TV_ROWS, sizeof(TvComb *)) : NULL, n};
  TvMat b = {(long long *)calloc(1, sz), (int *)calloc(TV_ROWS, sizeof(int)),
             cert ? (TvComb **)calloc(TV_ROWS, sizeof(TvComb *)) : NULL, 0};
  int res = 0;
  if (a.a == NULL || a.rel == NULL || b.a == NULL || b.rel == NULL || (cert && (a.cb == NULL || b.cb == NULL))) {
    goto done;
  }
  for (int i = 0; i < n; i++) {
    long long *r = tv_at(&a, i);
    for (int k = 0; k < rs[i]->p->n; k++) {
      r[rs[i]->p->m[k]] = rs[i]->p->a[k];
    }
    a.rel[i] = rs[i]->rel;
    if (cert) {
      a.cb[i] = tv_comb_unit(rs[i]->item);
    }
  }
  for (;;) {
    if (tv_tidy(&a) < 0) {
      res = 1;
      break;
    }
    int v = tv_step(&a, &b);
    if (v <= 0 || tv_spent()) {
      break;
    }
    TvMat t = a;
    a = b;
    b = t;
  }
done:
  for (int i = 0; cert && i < TV_ROWS; i++) {
    free((a.cb != NULL) ? a.cb[i] : NULL);
    free((b.cb != NULL) ? b.cb[i] : NULL);
  }
  free(a.cb);
  free(b.cb);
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

// --- the wide pass ----------------------------------------------------------

// A pattern matched modulo arithmetic: where p and t of an arithmetic sort
// differ and p is a sum, product, negation or numeral (or a bound variable),
// the equation p = t is set aside and solved once matching is done.
typedef struct TvMatch {
  I10VSet vs;
  I10Term **bind;
  const I10Term *dp[TV_DEFER];
  const I10Term *dt[TV_DEFER];
  int nd;
} TvMatch;

static int tv_defer(TvMatch *m, const I10Term *p, const I10Term *t) {
  int s = tn_sort(t);
  if (m->nd == TV_DEFER || s < 0 || (p->var == NULL && tn_sort(p) != s)) {
    return 0;
  }
  m->dp[m->nd] = p;
  m->dt[m->nd++] = t;
  return 1;
}

static int tv_match_mod(const I10Term *p, const I10Term *t, TvMatch *m) {
  if (p->var != NULL) {
    for (int i = 0; i < m->vs.n; i++) {
      if (m->vs.v[i] == p->var) {
        if (m->bind[i] == NULL) {
          m->bind[i] = (I10Term *)t;
          return 1;
        }
        return strcmp(tn_key(m->bind[i]), tn_key(t)) == 0 || tv_defer(m, p, t);
      }
    }
    return t->var == p->var;
  }
  if (t->var == NULL && p->nargs == t->nargs && strcmp(p->fun->name->base, t->fun->name->base) == 0) {
    I10Term **save = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(m->vs.n + 1));
    memcpy(save, m->bind, sizeof(I10Term *) * (size_t)m->vs.n);
    int nd = m->nd, ok = 1;
    for (int i = 0; i < p->nargs && ok; i++) {
      ok = tv_match_mod(p->args[i], t->args[i], m);
    }
    if (ok) {
      return 1;
    }
    memcpy(m->bind, save, sizeof(I10Term *) * (size_t)m->vs.n);
    m->nd = nd;
  }
  int op = tn_op(p);
  int arith = op == TA_SUM || op == TA_NEG || op == TA_PROD || ta_num_of(p) != NULL;
  return arith && tv_defer(m, p, t);
}

// p with the bound variables of m substituted.
static I10Term *tv_bound(const TvMatch *m, const I10Term *p) {
  I10Term *r = (I10Term *)p;
  for (int i = 0; i < m->vs.n; i++) {
    if (m->bind[i] != NULL) {
      r = tf_sub_term(r, m->vs.v[i], m->bind[i]);
    }
  }
  return r;
}

// d = 0 is a multiple of an equation of the negated conjecture.
static int tv_implied(const TnPoly *d) {
  for (int h = 0; h < g_tv_hyp.n; h++) {
    const TnPoly *e = (const TnPoly *)g_tv_hyp.v[h];
    int same = e->s == d->s && e->n == d->n;
    for (int i = 0; same && i < d->n; i++) {
      const TaNum *x = &d->m[i]->c, *y = &e->m[i]->c, *x0 = &d->m[0]->c, *y0 = &e->m[0]->c;
      same = strcmp(d->m[i]->key, e->m[i]->key) == 0 &&
             (ta_i128)x->n * y0->n * y->d * x0->d == (ta_i128)y->n * x0->n * x->d * y0->d;
    }
    if (same) {
      return 1;
    }
  }
  return 0;
}

// The set-aside equations of m solved, each in turn for its one unbound
// variable when that has a unit coefficient (any nonzero one over $rat and
// $real) and occurs in no other atom: 1 when all hold.
static int tv_solve_deferred(TvMatch *m) {
  char done[TV_DEFER] = {0};
  int left = m->nd;
  for (int progress = 1; progress && left > 0;) {
    progress = 0;
    for (int k = 0; k < m->nd; k++) {
      if (done[k]) {
        continue;
      }
      int s = tn_sort(m->dt[k]);
      g_tn_fail = 0;
      TnPoly *d = tn_add(tn_poly(tv_bound(m, m->dp[k]), s),
                         tn_scale(tn_poly(m->dt[k], s), tn_num(s, -1)));
      if (g_tn_fail) {
        return 0;
      }
      int nfree = 0, x = -1, at = -1;
      for (int v = 0; v < m->vs.n; v++) {
        if (m->bind[v] != NULL) {
          continue;
        }
        int lin = -1, other = 0;
        for (int i = 0; i < d->n; i++) {
          const TnMono *mo = d->m[i];
          if (mo->n == 1 && mo->atoms[0]->var == m->vs.v[v]) {
            lin = i;
            continue;
          }
          for (int j = 0; j < mo->n; j++) {
            other |= tn_occurs(mo->atoms[j], m->vs.v[v]);
          }
        }
        if (lin >= 0 || other) {
          nfree++;
          if (lin >= 0 && !other) {
            x = v;
            at = lin;
          }
        }
      }
      if (nfree == 0) {
        if (d->n != 0 && !tv_implied(d)) {
          return 0;
        }
      } else if (nfree == 1 && x >= 0) {
        const TnMono *mx = d->m[at];
        TaNum f;
        if ((s == TA_INT && mx->c.n != 1 && mx->c.n != -1) ||
            !ta_make(s, -(ta_i128)mx->c.d, mx->c.n, &f)) {
          return 0;
        }
        TnPoly *rest = tn_new(s, d->n);
        for (int i = 0; i < d->n; i++) {
          if (i != at) {
            rest->m[rest->n++] = d->m[i];
          }
        }
        rest = tn_scale(rest, f);
        if (g_tn_fail) {
          return 0;
        }
        m->bind[x] = tn_render(rest, 0, NULL);
      } else {
        continue;
      }
      done[k] = 1;
      left--;
      progress = 1;
    }
  }
  return left == 0;
}

static int tv_size(const I10Term *t) {
  int n = 1;
  for (int i = 0; t->var == NULL && i < t->nargs; i++) {
    n += tv_size(t->args[i]);
  }
  return n;
}

// The sort of a term, as its declaration names it.
static const char *tv_sort_of(const I10Term *t) {
  if (t->var != NULL) {
    return te_var_sort(t->var);
  }
  int s = tn_sort(t);
  if (s >= 0) {
    return k_ta_sort[s];
  }
  if (t->fun->name->base[0] == '\x02') {
    return "$o";
  }
  const TeSym *y = te_sym_find(t->fun->name->base);
  return (y != NULL) ? y->res : "$i";
}

// Does a proper subterm of t have key k?
static int tv_inside(const I10Term *t, const char *k) {
  for (int i = 0; t->var == NULL && i < t->nargs; i++) {
    if (strcmp(tn_key(t->args[i]), k) == 0 || tv_inside(t->args[i], k)) {
      return 1;
    }
  }
  return 0;
}

// t with every subterm of key k replaced by v.
static I10Term *tv_replace(I10Term *t, const char *k, I10Term *v) {
  if (strcmp(tn_key(t), k) == 0) {
    return v;
  }
  if (t->var != NULL || t->nargs == 0) {
    return t;
  }
  I10Term **args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < t->nargs; i++) {
    args[i] = tv_replace(t->args[i], k, v);
  }
  return i10_app(t->fun, args, t->nargs);
}

// The literal with key k replaced by v (when k), its terms canonical and an
// equation's smaller side first.
static I10Lit *tv_canon_lit(const I10Lit *l, const char *k, I10Term *v) {
  I10Term *a = l->a->l, *b = l->a->r;
  if (k != NULL) {
    a = tv_replace(a, k, v);
    b = (b != NULL) ? tv_replace(b, k, v) : NULL;
  }
  g_tn_fail = 0;
  I10Term *ca = tn_term(a), *cb = (b != NULL) ? tn_term(b) : NULL;
  if (g_tn_fail) {
    ca = a;
    cb = b;
  }
  if (cb != NULL && strcmp(tn_key(ca), tn_key(cb)) > 0) {
    I10Term *t = ca;
    ca = cb;
    cb = t;
  }
  return i10_lit(l->neg, i10_atom(l->a->eq, ca, cb));
}

// An equation solved for one of its atoms, the largest that has a unit
// coefficient (any nonzero one over $rat and $real) and occurs in no other
// atom, or for the larger side of an equation of another sort: 1 with the
// atom *a and its value *v.
static int tv_orient(const I10Atom *e, I10Term **a, I10Term **v) {
  int s = tn_sort(e->l), best = -1;
  if (s < 0) {
    const char *kl = tn_key(e->l), *kr = tn_key(e->r);
    int c = tv_size(e->l) - tv_size(e->r);
    c = (c != 0) ? c : strcmp(kl, kr);
    I10Term *big = (c > 0) ? e->l : e->r, *small = (c > 0) ? e->r : e->l;
    if (c == 0 || tv_inside(small, tn_key(big)) || strcmp(tn_key(small), tn_key(big)) == 0) {
      return 0;
    }
    *a = big;
    *v = small;
    return 1;
  }
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(e->l, s), tn_scale(tn_poly(e->r, s), tn_num(s, -1)));
  if (g_tn_fail) {
    return 0;
  }
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    if (m->n != 1 || (s == TA_INT && m->c.n != 1 && m->c.n != -1)) {
      continue;
    }
    int free_of = 1;
    for (int j = 0; j < d->n && free_of; j++) {
      for (int q = 0; j != i && q < d->m[j]->n && free_of; q++) {
        free_of = !tv_inside(d->m[j]->atoms[q], m->keys[0]);
      }
    }
    if (free_of && (best < 0 || tv_size(m->atoms[0]) > tv_size(d->m[best]->atoms[0]))) {
      best = i;
    }
  }
  TaNum f;
  if (best < 0 || !ta_make(s, -(ta_i128)d->m[best]->c.d, d->m[best]->c.n, &f)) {
    return 0;
  }
  TnPoly *rest = tn_new(s, d->n);
  for (int i = 0; i < d->n; i++) {
    if (i != best) {
      rest->m[rest->n++] = d->m[i];
    }
  }
  rest = tn_scale(rest, f);
  if (g_tn_fail) {
    return 0;
  }
  *a = d->m[best]->atoms[0];
  *v = tn_render(rest, 0, NULL);
  return 1;
}

// The item of leaf literal i as it stands: its derivation, or a LIT for a
// literal of the lemma.
static int tv_cert_src(int i) {
  TvCert *c = g_tv_cert;
  if (c->src[i] < 0) {
    c->src[i] = tv_item(TV_I_LIT, i, 0, 0, 1, NULL);
    ((TvItem *)c->items.v[c->src[i]])->lit = c->plit[i];
  }
  return c->src[i];
}

// The equation item of the literal from items it (multipliers m, over d)
// printed as a = v.
static int tv_cert_eqn(int it, long long m, long long d, I10Term *a, I10Term *v) {
  TvComb k = {1, &it, &m, d};
  int e = tv_item(TV_I_EQN, 0, 0, 0, 1, &k);
  TvItem *x = (TvItem *)g_tv_cert->items.v[e];
  x->ta = a;
  x->tb = v;
  x->lit = i10_lit(0, i10_atom(1, a, v));
  return e;
}

// The item of leaf literal i, an equation, solved as a = v: the literal
// itself when it is printed so, else an EQN over it (a - v is the equation
// over the coefficient of a, or the equation turned round); -1 when it is
// neither.
static int tv_cert_solved(int i, I10Term *a, I10Term *v) {
  const I10Atom *e = g_tv_cert->plit[i]->a;
  const char *ka = tn_key(a), *kv = tn_key(v);
  int h = tv_cert_src(i);
  if (strcmp(tn_key(e->l), ka) == 0 && strcmp(tn_key(e->r), kv) == 0) {
    return h;
  }
  int s = tn_sort(a);
  if (s < 0) {
    return (strcmp(tn_key(e->r), ka) == 0 && strcmp(tn_key(e->l), kv) == 0) ? tv_cert_eqn(h, -1, 1, a, v) : -1;
  }
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(e->l, s), tn_scale(tn_poly(e->r, s), tn_num(s, -1)));
  for (int j = 0; !g_tn_fail && j < d->n; j++) {
    const TnMono *m = d->m[j];
    if (m->n == 1 && strcmp(m->keys[0], ka) == 0) {
      if (ta_abs(m->c.n) > TV_BIG || m->c.d > TV_BIG) {
        return -1;
      }
      return tv_cert_eqn(h, (long long)((m->c.n > 0) ? m->c.d : -m->c.d),
                         (long long)((m->c.n > 0) ? m->c.n : -m->c.n), a, v);
    }
  }
  return -1;
}

static int tv_occurs(const I10Term *t, const char *k) {
  return t != NULL && (strcmp(tn_key(t), k) == 0 || tv_inside(t, k));
}

static const char *tv_atom_key(const I10Atom *a);

// The literal p with every occurrence of the term of key k replaced by v.
static I10Lit *tv_rewrite(const I10Lit *p, const char *k, I10Term *v) {
  I10Term *r = (p->a->r != NULL) ? tv_replace(p->a->r, k, v) : NULL;
  return i10_lit(p->neg, i10_atom(p->a->eq, tv_replace(p->a->l, k, v), r));
}

// Leaf literal j with every occurrence of the left side of equation item eq
// replaced by its right side, when it has one: a CONG.  An arithmetic
// equation printed so that the rewrite misses an occurrence its canonical
// form has (now, the leaf's literal after the elimination) is first printed
// canonically (EQN).
static void tv_cert_congruence(int j, int eq, const I10Lit *now) {
  TvCert *c = g_tv_cert;
  const I10Atom *e = ((const TvItem *)c->items.v[eq])->lit->a;
  const I10Lit *p = c->plit[j];
  const char *k = tn_key(e->l);
  const I10Lit *w = tv_canon_lit(tv_rewrite(p, k, e->r), NULL, NULL);
  if ((w->neg != now->neg || strcmp(tv_atom_key(w->a), tv_atom_key(now->a)) != 0) && !p->neg && p->a->eq &&
      tn_sort(p->a->l) >= 0) {
    g_tn_fail = 0;
    I10Term *l = tn_term(p->a->l), *r = tn_term(p->a->r);
    if (!g_tn_fail) {
      int x = tv_cert_eqn(tv_cert_src(j), 1, 1, l, r);
      c->src[j] = x;
      c->plit[j] = (I10Lit *)((const TvItem *)c->items.v[x])->lit;
      p = c->plit[j];
    }
  }
  if (!tv_occurs(p->a->l, k) && !tv_occurs(p->a->r, k)) {
    return;
  }
  int g = tv_item(TV_I_CONG, eq, tv_cert_src(j), 0, 1, NULL);
  I10Lit *l = tv_rewrite(p, k, e->r);
  ((TvItem *)c->items.v[g])->lit = l;
  c->plit[j] = l;
  c->src[j] = g;
}

// Congruence by elimination: the leaf's literals with canonical terms, and
// each of up to TV_ELIM equations solved for an atom that is then replaced
// by its value in every other literal, as Gaussian elimination would; an
// atom eliminated never comes back.  Every literal holds in the leaf, so
// the replacements keep its meaning.  Into *out; returns their number.
// When the leaf's literals are derived (g_tv_cert->src), so are the
// eliminations, on the literals as printed.
// An integer equation a x + b y + c = 0 over two atoms, neither inside
// the other, with gcd(a, b) dividing c and neither coefficient a unit: its
// integer solutions are x = x0 + (b/g) t, y = y0 - (a/g) t for an integer t
// (a fresh constant), with a x0 + b y0 + c = 0. Returns 1 with the atoms and
// their values.
static int tv_param(const I10Atom *e, I10Term **x, I10Term **vx, I10Term **y, I10Term **vy) {
  if (tn_sort(e->l) != TA_INT) {
    return 0;
  }
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(e->l, TA_INT), tn_scale(tn_poly(e->r, TA_INT), tn_num(TA_INT, -1)));
  if (g_tn_fail || d->n < 2 || d->n > 3) {
    return 0;
  }
  const TnMono *m[2] = {NULL, NULL};
  ta_i128 c = 0;
  int nm = 0;
  for (int i = 0; i < d->n; i++) {
    if (d->m[i]->n == 0) {
      c = d->m[i]->c.n;
    } else if (d->m[i]->n == 1 && nm < 2) {
      m[nm++] = d->m[i];
    } else {
      return 0;
    }
  }
  if (nm != 2 || tv_inside(m[0]->atoms[0], m[1]->keys[0]) || tv_inside(m[1]->atoms[0], m[0]->keys[0])) {
    return 0;
  }
  ta_i128 a = m[0]->c.n, b = m[1]->c.n, big = (ta_i128)1 << 40;
  if (a == 1 || a == -1 || b == 1 || b == -1 || ta_abs(a) > big || ta_abs(b) > big ||
      ta_abs(c) > big * big) {
    return 0;
  }
  // Extended Euclid on |a|, |b|: g = |a| u + |b| w.
  ta_i128 r0 = (a < 0) ? -a : a, r1 = (b < 0) ? -b : b, u0 = 1, u1 = 0, w0 = 0, w1 = 1;
  while (r1 != 0) {
    ta_i128 q = r0 / r1, t;
    t = r0 - q * r1;
    r0 = r1;
    r1 = t;
    t = u0 - q * u1;
    u0 = u1;
    u1 = t;
    t = w0 - q * w1;
    w0 = w1;
    w1 = t;
  }
  ta_i128 g = r0;
  if (g == 0 || c % g != 0) {
    return 0;
  }
  // a x0 + b y0 = -c.
  ta_i128 k = -c / g;
  ta_i128 x0 = ((a < 0) ? -u0 : u0) * k, y0 = ((b < 0) ? -w0 : w0) * k;
  ta_i128 bg = b / g, ag = a / g;
  // Reduce x0 into [0, |b/g|) so the values stay small.
  ta_i128 mb = (bg < 0) ? -bg : bg;
  ta_i128 q = x0 / mb - ((x0 % mb) < 0 ? 1 : 0);
  if (q != 0) {
    x0 -= q * mb;
    y0 += q * ((bg < 0) ? -ag : ag);
  }
  TeSym *ts = (TeSym *)i10_alloc(sizeof(TeSym));
  ts->name = te_fresh(i10_fmt("tvP%d", g_tv_nsk++));
  ts->nargs = 0;
  ts->args = (const char **)i10_alloc(sizeof(char *));
  ts->res = k_ta_sort[TA_INT];
  te_sym_put(ts);
  I10Term *t = i10_app(i10_symbol(ts->name, 0, 0), NULL, 0);
  TaNum fx, fy, cx, cy;
  if (!ta_make(TA_INT, bg, 1, &fx) || !ta_make(TA_INT, -ag, 1, &fy) || !ta_make(TA_INT, x0, 1, &cx) ||
      !ta_make(TA_INT, y0, 1, &cy)) {
    return 0;
  }
  TnPoly *px = tn_add(tn_const(TA_INT, cx), tn_scale(tn_atom(TA_INT, t), fx));
  TnPoly *py = tn_add(tn_const(TA_INT, cy), tn_scale(tn_atom(TA_INT, t), fy));
  if (g_tn_fail) {
    return 0;
  }
  *x = m[0]->atoms[0];
  *vx = tn_render(px, 0, NULL);
  *y = m[1]->atoms[0];
  *vy = tn_render(py, 0, NULL);
  return 1;
}

static int tv_elim(I10Lit **ls, int n, I10Lit ***out) {
  I10Lit **r = (I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(n + 1));
  char *used = (char *)i10_alloc((size_t)n + 1);
  int cert = g_tv_cert != NULL && g_tv_cert->src != NULL;
  for (int i = 0; i < n; i++) {
    r[i] = tv_canon_lit(ls[i], NULL, NULL);
    used[i] = 0;
  }
  for (int round = 0; round < TV_ELIM && (cert || !tv_spent()); round++) {
    int best = -1;
    I10Term *a = NULL, *v = NULL;
    for (int i = 0; i < n && best < 0; i++) {
      if (!used[i] && !r[i]->neg && r[i]->a->eq && tv_orient(r[i]->a, &a, &v)) {
        best = i;
      }
    }
    if (best < 0) {
      // Else an integer equation of two atoms, solved over a parameter;
      // a certificate has no step for that.
      I10Term *b = NULL, *w = NULL;
      for (int i = 0; i < n && best < 0; i++) {
        if (!used[i] && !r[i]->neg && r[i]->a->eq && tv_param(r[i]->a, &a, &v, &b, &w)) {
          best = i;
        }
      }
      if (best < 0) {
        break;
      }
      used[best] = 1;
      if (cert) {
        g_tv_cert->fail = 1;
      }
      const char *ka = tn_key(a), *kb = tn_key(b);
      for (int j = 0; j < n; j++) {
        if (j != best) {
          r[j] = tv_canon_lit(tv_canon_lit(r[j], ka, v), kb, w);
        }
      }
      continue;
    }
    used[best] = 1;
    const char *k = tn_key(a);
    int eq = cert ? tv_cert_solved(best, a, v) : -1;
    if (cert && eq < 0) {
      g_tv_cert->fail = 1;
    }
    for (int j = 0; j < n; j++) {
      if (j != best) {
        r[j] = tv_canon_lit(r[j], k, v);
        if (eq >= 0) {
          tv_cert_congruence(j, eq, r[j]);
        }
      }
    }
  }
  if (cert) {
    g_tv_cert->canon = r;
  }
  *out = r;
  return n;
}

typedef struct TvLeaf {
  I10Vec rows;              // TvRow *
  TvPoly *dis[TV_DISEQS];   // disequations p != 0
  const I10Lit *dsrc[TV_DISEQS];  // and their literals, as given
  int dlit[TV_DISEQS];      // their literals' positions
  long long dscale[TV_DISEQS];    // and the factors their rows are scaled by
  int nd;
  int isint_atoms[16];      // atoms asserted $is_int in this leaf
  int nisint;
  const I10Term *neg_isint[16]; // terms asserted ~$is_int in this leaf
  int n_neg_isint;
  I10StrSet pos, neg;       // the other literals, by key
  int contra;
} TvLeaf;

// The literal lit into the leaf; src is the literal before tv_elim.
static void tv_add_lit(TvLeaf *lf, const I10Lit *lit, const I10Lit *src) {
  const I10Atom *a = lit->a;
  TvCert *c = g_tv_cert;
  if (a->eq) {
    if (strcmp(tn_key(a->l), tn_key(a->r)) == 0) {
      lf->contra |= lit->neg;
      if (lit->neg && c != NULL) {
        c->identity = g_tv_curlit;
      }
      return;
    }
    int s = tn_sort(a->l);
    if (s >= 0) {
      TvPoly *d = tv_diff(a->l, a->r, s);
      if (d == NULL) {
        return;
      }
      if (!lit->neg) {
        i10_push(&lf->rows, tv_row(d, TV_EQ, TV_I_HYP, g_tv_curlit, 0, 0, g_tv_dscale));
      } else if (d->n == 0) {
        lf->contra = 1;
        if (c != NULL) {
          c->identity = g_tv_curlit;
        }
      } else if ((d->n > 1 || d->m[0] != 0) && lf->nd < TV_DISEQS) {
        lf->dsrc[lf->nd] = src;
        lf->dlit[lf->nd] = g_tv_curlit;
        lf->dscale[lf->nd] = g_tv_dscale;
        lf->dis[lf->nd++] = d;
      }
      return;
    }
  } else if (tn_op(a->l) == TA_LESS) {
    TvPoly *d = tv_diff(a->l->args[1], a->l->args[0], tn_sort(a->l->args[0]));
    TvPoly z = {0, NULL, NULL};
    d = (d != NULL && lit->neg) ? tv_lin(-1, d, 0, &z) : d;
    if (d != NULL) {
      i10_push(&lf->rows, tv_row(d, lit->neg ? TV_GE : TV_GT, TV_I_HYP, g_tv_curlit, 0, 0, g_tv_dscale));
    }
    return;
  } else if (tn_op(a->l) == TA_ISINT && a->l->nargs == 1) {
    if (!lit->neg) {
      int sx = tn_sort(a->l->args[0]);
      if (sx >= 0) {
        TvPoly *px = tv_poly_of(a->l->args[0], sx);
        if (px != NULL && px->n == 1 && g_tv_mdeg[px->m[0]] == 1 && px->a[0] == g_tv_dscale &&
            lf->nisint < 16) {
          lf->isint_atoms[lf->nisint++] = g_tv_mat[px->m[0]][0];
        }
      }
    } else if (lf->n_neg_isint < 16) {
      lf->neg_isint[lf->n_neg_isint++] = a->l->args[0];
    }
  }
  const char *k = tn_lit_key(0, a);
  if (i10_ss_has(lit->neg ? &lf->pos : &lf->neg, k)) {
    lf->contra = 1;
    if (c != NULL) {
      c->pair[0] = *i10_sm_slot(&c->keys, k) - 1;
      c->pair[1] = g_tv_curlit;
    }
  }
  if (c != NULL && *i10_sm_slot(&c->keys, k) == 0) {
    *i10_sm_slot(&c->keys, k) = g_tv_curlit + 1;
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

// The id of the monomial of the atoms at (ascending) when the tables have
// it, else -1.
static int tv_mono_find(const int *at, int deg) {
  char key[12 * 2 * TV_DEG + 1];
  return i10_sm_get(&g_tv_mkey, tv_mono_key(at, deg, key)) - 1;
}

// How the nonlinear monomials of p * q meet the leaf's (nl): 2 when all of
// them are the leaf's, 1 when some are (the others may cancel against
// another product's), else 0.
static int tv_meets(const TvPoly *p, const TvPoly *q, const char *nl) {
  int all = 1, some = 0;
  for (int i = 0; i < p->n; i++) {
    for (int j = 0; j < q->n; j++) {
      int x = p->m[i], y = q->m[j], at[2 * TV_DEG];
      int d = g_tv_mdeg[x] + g_tv_mdeg[y];
      if (d > TV_DEG) {
        return 0;
      }
      if (d < 2) {
        continue;
      }
      memcpy(at, g_tv_mat[x], sizeof(int) * (size_t)g_tv_mdeg[x]);
      memcpy(at + g_tv_mdeg[x], g_tv_mat[y], sizeof(int) * (size_t)g_tv_mdeg[y]);
      qsort(at, (size_t)d, sizeof(int), tv_int_cmp);
      int m = tv_mono_find(at, d);
      if (m >= 0 && nl[m]) {
        some = 1;
      } else {
        all = 0;
      }
    }
  }
  return some ? 1 + all : 0;
}

// The products of the first n rows of the leaf whose nonlinear monomials
// meet nl at level lv (tv_meets), np of them so far; at level 1 at most
// TV_PROD1.  Returns how many.
static int tv_products_at(TvLeaf *lf, int n, const char *nl, const char *in, int lv, int *np) {
  int loose = 0, np0 = *np;
  for (int i = 0; i < n; i++) {
    const TvRow *r = (const TvRow *)lf->rows.v[i];
    for (int j = i; j < n && r->rel != TV_EQ; j++) {
      const TvRow *s = (const TvRow *)lf->rows.v[j];
      if (s->rel == TV_EQ || *np >= TV_PROD || (lv == 1 && loose >= TV_PROD1) ||
          tv_meets(r->p, s->p, nl) != lv) {
        continue;
      }
      TvPoly *p = tv_mul(r->p, s->p);
      if (p != NULL) {
        i10_push(&lf->rows, tv_row(p, (r->rel == TV_GT && s->rel == TV_GT) ? TV_GT : TV_GE, TV_I_PROD,
                                   r->item, s->item, 0, 1));
        (*np)++;
        loose += lv == 1;
      }
    }
  }
  for (int a = 0; a < g_tv_natoms; a++) {
    int one[1] = {a};
    int m1 = in[a] ? tv_mono_find(one, 1) : -1;
    if (m1 < 0) {
      continue;
    }
    TvPoly at = {1, &m1, (long long[]){1}};
    int sq_item = -1;
    TvPoly *sq = tv_mul(&at, &at);
    if (sq != NULL && *np < TV_PROD && tv_meets(&at, &at, nl) == lv) {
      TvRow *sr = tv_row(sq, TV_GE, TV_I_SQ, a, -1, 0, 1);
      sq_item = sr->item;
      i10_push(&lf->rows, sr);
      (*np)++;
    }
    if (sq != NULL) {
      for (int i = 0; i < n; i++) {
        const TvRow *r = (const TvRow *)lf->rows.v[i];
        if (r->rel != TV_EQ && *np < TV_PROD && (lv == 2 || loose < TV_PROD1) &&
            tv_meets(sq, r->p, nl) == lv) {
          TvPoly *p = tv_mul(sq, r->p);
          if (p != NULL) {
            if (sq_item < 0) {
              TvRow *sr = tv_row(sq, TV_GE, TV_I_SQ, a, -1, 0, 1);
              sq_item = sr->item;
              i10_push(&lf->rows, sr);
            }
            i10_push(&lf->rows, tv_row(p, TV_GE, TV_I_PROD, sq_item, r->item, 0, 1));
            (*np)++;
            loose += lv == 1;
          }
        }
      }
    }
    for (int i = 0; i < n; i++) {
      const TvRow *r = (const TvRow *)lf->rows.v[i];
      if (r->rel == TV_EQ && *np < TV_PROD && (lv == 2 || loose < TV_PROD1) &&
          tv_meets(r->p, &at, nl) == lv) {
        TvPoly *p = tv_mul(r->p, &at);
        if (p != NULL) {
          i10_push(&lf->rows, tv_row(p, TV_EQ, TV_I_TPROD, r->item, a, 0, 1));
          (*np)++;
          loose += lv == 1;
        }
      }
    }
  }
  return *np - np0;
}

// The products of the leaf's rows that meet its nonlinear monomials (none
// when it has none): of pairs of
// inequalities, of equations and atoms, and squares of atoms, at most
// TV_PROD, those all of whose nonlinear monomials are the leaf's (level 2)
// and when lv is 1 then those some of whose are.  Returns how many of the
// latter.
static int tv_products(TvLeaf *lf, int lv) {
  int n = lf->rows.n, np = 0;
  char nl[TV_COLS] = {0}, in[TV_ATOMS] = {0};
  for (int i = 0; i < n; i++) {
    const TvPoly *p = ((const TvRow *)lf->rows.v[i])->p;
    tv_atoms_of(p, in);
    for (int k = 0; k < p->n; k++) {
      nl[p->m[k]] |= g_tv_mdeg[p->m[k]] >= 2;
    }
  }
  tv_products_at(lf, n, nl, in, 2, &np);
  int loose = (lv == 1) ? tv_products_at(lf, n, nl, in, 1, &np) : 0;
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
          i10_push(&lf->rows, tv_row(sq, TV_GE, TV_I_SQ, a, b, sign / 2, 1));
        }
      }
    }
  }
  return loose;
}

// --- products of degree 3 and up, chosen by linear programming --------------
//
// When the products of pairs leave a case with nonlinear monomials
// unrefuted, its inequalities are multiplied in pairs, those of degree 1
// also in triples, fours and up to the case's degree, and by the squares of
// its atoms, and its equations by its atoms and pairs of atoms (at most
// TV_P3 products, each of degree at most TV_DEG).  The phase one of a floating-point simplex (tv_simplex) looks for
// a combination of the rows and products, nonnegative on inequalities, whose
// nonconstant monomials cancel and whose constant is negative, or zero with
// a strict row in it.  The simplex only chooses: Fourier-Motzkin elimination
// (tv_lp) then refutes the case exactly over the rows and products the
// combination uses, so rounding can lose a refutation but never make one.

#define TV_P3     1024   // products of the degree-3 search per case
#define TV_PIVOTS 2048   // simplex pivots per search

// A product of the search: row a times row b (b < 0: row a alone) and row c
// (c < 0: none); an equation, row a, times atoms b and c (c < 0: none); the
// square of atom a times row b (b < 0: none); or product a of the search
// times row b (TV_C_MUL).
enum { TV_C_ROWS, TV_C_EQATOMS, TV_C_SQ, TV_C_MUL };
typedef struct TvCand {
  TvPoly *p;
  int     rel;
  int     kind;
  int     a, b, c;
} TvCand;

static int tv_deg(const TvPoly *p) {
  int d = 0;
  for (int k = 0; k < p->n; k++) {
    if (g_tv_mdeg[p->m[k]] > d) {
      d = g_tv_mdeg[p->m[k]];
    }
  }
  return d;
}

// The phase one of the simplex method, with Bland's rule: whether A x = b
// has a solution x >= 0, for A of m rows and n columns (row-major) and
// b >= 0; x gets the basic solution found.
static int tv_simplex(const double *A, const double *b, int m, int n, double *x) {
  int     w     = n + m + 1;
  double *t     = (double *)calloc((size_t)(m + 1) * (size_t)w, sizeof(double));
  int    *basis = (int *)malloc(sizeof(int) * (size_t)(m + 1));
  int    *nz    = (int *)malloc(sizeof(int) * (size_t)w);
  int     ok    = 0;
  if (t == NULL || basis == NULL || nz == NULL) {
    goto done;
  }
  double *obj = t + (size_t)m * (size_t)w;
  for (int i = 0; i < m; i++) {
    double *r = t + (size_t)i * (size_t)w;
    memcpy(r, A + (size_t)i * (size_t)n, sizeof(double) * (size_t)n);
    r[n + i] = 1.0;
    r[w - 1] = b[i];
    basis[i] = n + i;
    for (int j = 0; j < n; j++) {
      obj[j] -= r[j];
    }
    obj[w - 1] -= b[i];
  }
  for (int it = 0; it < TV_PIVOTS; it++) {
    if ((it & 31) == 31 && tv_spent()) {
      goto done;
    }
    int e = -1;
    for (int j = 0; j < n + m && e < 0; j++) {
      if (obj[j] < -1e-9) {
        e = j;
      }
    }
    if (e < 0) {
      break;
    }
    int    l    = -1;
    double best = 0.0;
    for (int i = 0; i < m; i++) {
      double a = t[(size_t)i * (size_t)w + (size_t)e];
      if (a > 1e-9) {
        double q = t[(size_t)i * (size_t)w + (size_t)(w - 1)] / a;
        if (l < 0 || q < best - 1e-12 || (q <= best + 1e-12 && basis[i] < basis[l])) {
          l = i;
          best = q;
        }
      }
    }
    if (l < 0) {
      goto done;
    }
    double *pr = t + (size_t)l * (size_t)w;
    double  pv = pr[e];
    int     nn = 0;
    for (int j = 0; j < w; j++) {
      if (pr[j] != 0.0) {
        pr[j] /= pv;
        nz[nn++] = j;
      }
    }
    for (int i = 0; i <= m; i++) {
      double *r = t + (size_t)i * (size_t)w;
      double  f = r[e];
      if (i == l || f == 0.0) {
        continue;
      }
      for (int k = 0; k < nn; k++) {
        r[nz[k]] -= f * pr[nz[k]];
      }
      r[e] = 0.0;
    }
    basis[l] = e;
  }
  if (-obj[w - 1] > 1e-7) {
    goto done;
  }
  memset(x, 0, sizeof(double) * (size_t)n);
  for (int i = 0; i < m; i++) {
    if (basis[i] < n) {
      x[basis[i]] = t[(size_t)i * (size_t)w + (size_t)(w - 1)];
    }
  }
  ok = 1;
done:
  free(t);
  free(basis);
  free(nz);
  return ok;
}

// Candidate c's row, with its certificate items.
static TvRow *tv_cand_row(const TvLeaf *lf, const TvCand *cs, const TvCand *c) {
  TvRow *const *rs = (TvRow *const *)lf->rows.v;
  switch (c->kind) {
    case TV_C_MUL: {
      TvRow *ra = tv_cand_row(lf, cs, &cs[c->a]);
      return (ra != NULL) ? tv_row(c->p, c->rel, TV_I_PROD, ra->item, rs[c->b]->item, 0, 1) : NULL;
    }
    case TV_C_ROWS: {
      const TvRow *ra = rs[c->a], *rb = rs[c->b];
      if (c->c < 0) {
        return tv_row(c->p, c->rel, TV_I_PROD, ra->item, rb->item, 0, 1);
      }
      TvPoly *ab = tv_mul(ra->p, rb->p);
      if (ab == NULL) {
        return NULL;
      }
      TvRow *rab = tv_row(ab, (ra->rel == TV_GT && rb->rel == TV_GT) ? TV_GT : TV_GE, TV_I_PROD, ra->item,
                          rb->item, 0, 1);
      return tv_row(c->p, c->rel, TV_I_PROD, rab->item, rs[c->c]->item, 0, 1);
    }
    case TV_C_EQATOMS: {
      if (c->c < 0) {
        return tv_row(c->p, TV_EQ, TV_I_TPROD, rs[c->a]->item, c->b, 0, 1);
      }
      int     m1 = tv_mono_find(&c->b, 1);
      TvPoly  at = {1, &m1, (long long[]){1}};
      TvPoly *eb = (m1 >= 0) ? tv_mul(rs[c->a]->p, &at) : NULL;
      if (eb == NULL) {
        return NULL;
      }
      TvRow *reb = tv_row(eb, TV_EQ, TV_I_TPROD, rs[c->a]->item, c->b, 0, 1);
      return tv_row(c->p, TV_EQ, TV_I_TPROD, reb->item, c->c, 0, 1);
    }
    default: {
      int     aa[2] = {c->a, c->a};
      int     m2    = tv_mono_find(aa, 2);
      TvPoly  sq    = {1, &m2, (long long[]){1}};
      if (m2 < 0) {
        return NULL;
      }
      TvRow *rsq = tv_row(c->b < 0 ? c->p : tv_lin(1, &sq, 0, &sq), TV_GE, TV_I_SQ, c->a, -1, 0, 1);
      return (c->b < 0) ? rsq : tv_row(c->p, TV_GE, TV_I_PROD, rsq->item, rs[c->b]->item, 0, 1);
    }
  }
}

static void tv_cand_put(TvCand *cs, int *nc, TvPoly *p, int rel, int kind, int a, int b, int c) {
  if (p != NULL && p->n > 0 && *nc < TV_P3) {
    cs[(*nc)++] = (TvCand){p, rel, kind, a, b, c};
  }
}

static int tv_prod3(TvLeaf *lf) {
  int     n  = lf->rows.n;
  TvRow **rs = (TvRow **)lf->rows.v;
  int     nl = 0;
  char    in[TV_ATOMS] = {0};
  int    *dg = (int *)calloc((size_t)(n > 0 ? n : 1), sizeof(int));
  TvCand *cs = (TvCand *)calloc(TV_P3, sizeof(TvCand));
  if (dg == NULL || cs == NULL) {
    free(dg);
    free(cs);
    return 0;
  }
  for (int i = 0; i < n; i++) {
    dg[i] = tv_deg(rs[i]->p);
    nl |= dg[i] >= 2;
    tv_atoms_of(rs[i]->p, in);
  }
  int nc = 0;
  for (int i = 0; nl && i < n; i++) {
    for (int j = i; j < n && rs[i]->rel != TV_EQ; j++) {
      if (rs[j]->rel != TV_EQ && dg[i] + dg[j] <= TV_DEG) {
        tv_cand_put(cs, &nc, tv_mul(rs[i]->p, rs[j]->p),
                    (rs[i]->rel == TV_GT && rs[j]->rel == TV_GT) ? TV_GT : TV_GE, TV_C_ROWS, i, j, -1);
      }
    }
  }
  for (int i = 0; nl && i < n; i++) {
    for (int a = 0; a < g_tv_natoms && rs[i]->rel == TV_EQ && dg[i] < TV_DEG; a++) {
      int m1 = in[a] ? tv_mono_find(&a, 1) : -1;
      if (m1 >= 0) {
        TvPoly at = {1, &m1, (long long[]){1}};
        tv_cand_put(cs, &nc, tv_mul(rs[i]->p, &at), TV_EQ, TV_C_EQATOMS, i, a, -1);
      }
    }
  }
  int lo = nc, dmax = 0;
  for (int i = 0; nl && i < n; i++) {
    dmax = (dg[i] > dmax) ? dg[i] : dmax;
    for (int j = i; j < n && rs[i]->rel != TV_EQ && dg[i] == 1; j++) {
      TvPoly *ij = (rs[j]->rel != TV_EQ && dg[j] == 1) ? tv_mul(rs[i]->p, rs[j]->p) : NULL;
      for (int k = j; k < n && ij != NULL; k++) {
        if (rs[k]->rel != TV_EQ && dg[k] == 1) {
          int strict = rs[i]->rel == TV_GT && rs[j]->rel == TV_GT && rs[k]->rel == TV_GT;
          tv_cand_put(cs, &nc, tv_mul(ij, rs[k]->p), strict ? TV_GT : TV_GE, TV_C_ROWS, i, j, k);
        }
      }
    }
  }
  // Products of four or more inequalities of degree 1, up to the case's
  // degree, while they take at most half the candidates (Handelman's
  // representation of a polynomial positive on a polyhedron): u, v - u, z
  // and w - 1 - z positive give (u + v + w + 1)^5 > (u + v + z)^3.
  for (int d = 4, hi = nc; d <= dmax && d <= TV_DEG && hi > lo; d++, lo = hi, hi = nc) {
    for (int c = lo; c < hi && nc < TV_P3 / 2; c++) {
      int last = (cs[c].kind == TV_C_MUL) ? cs[c].b : cs[c].c;
      for (int k = last; k < n && nc < TV_P3 / 2; k++) {
        if (rs[k]->rel != TV_EQ && dg[k] == 1) {
          int strict = cs[c].rel == TV_GT && rs[k]->rel == TV_GT;
          tv_cand_put(cs, &nc, tv_mul(cs[c].p, rs[k]->p), strict ? TV_GT : TV_GE, TV_C_MUL, c, k, -1);
        }
      }
    }
  }
  for (int i = 0; nl && i < n; i++) {
    for (int a = 0; a < g_tv_natoms && rs[i]->rel == TV_EQ && dg[i] + 2 <= TV_DEG; a++) {
      for (int b = a; b < g_tv_natoms && in[a]; b++) {
        int ab[2] = {a, b};
        int m2 = in[b] ? tv_mono(ab, 2) : -1;
        if (m2 >= 0) {
          TvPoly at = {1, &m2, (long long[]){1}};
          tv_cand_put(cs, &nc, tv_mul(rs[i]->p, &at), TV_EQ, TV_C_EQATOMS, i, a, b);
        }
      }
    }
  }
  for (int a = 0; nl && a < g_tv_natoms; a++) {
    int aa[2] = {a, a};
    int m2 = in[a] ? tv_mono(aa, 2) : -1;
    if (m2 < 0) {
      continue;
    }
    TvPoly sq = {1, &m2, (long long[]){1}};
    tv_cand_put(cs, &nc, tv_lin(1, &sq, 0, &sq), TV_GE, TV_C_SQ, a, -1, -1);
    for (int i = 0; i < n; i++) {
      if (rs[i]->rel != TV_EQ && dg[i] == 1) {
        tv_cand_put(cs, &nc, tv_mul(&sq, rs[i]->p), TV_GE, TV_C_SQ, a, i, -1);
      }
    }
  }
  int res = 0;
  if (nc == 0 || tv_spent()) {
    goto out;
  }
  // Columns: the rows, then the candidates (equations twice, of both
  // signs), then the slack of the constant.  Rows: the monomials, the
  // constant, and the normalization of the slack and the strict columns.
  int     ncol = 0, nrow = 0;
  int    *mrow = (int *)malloc(sizeof(int) * (size_t)g_tv_nmono);
  int    *csrc = (int *)malloc(sizeof(int) * (size_t)(2 * (n + nc) + 1));
  if (mrow == NULL || csrc == NULL) {
    free(mrow);
    free(csrc);
    goto out;
  }
  for (int k = 0; k < g_tv_nmono; k++) {
    mrow[k] = -1;
  }
  for (int s = 0; s < n + nc; s++) {
    const TvPoly *p   = (s < n) ? rs[s]->p : cs[s - n].p;
    int           rel = (s < n) ? rs[s]->rel : cs[s - n].rel;
    for (int k = 0; k < p->n; k++) {
      if (p->m[k] != 0 && mrow[p->m[k]] < 0) {
        mrow[p->m[k]] = nrow++;
      }
    }
    csrc[ncol++] = s;
    if (rel == TV_EQ) {
      csrc[ncol++] = -1 - s;
    }
  }
  int     m = nrow + 2, slack = ncol++;
  double *A = (double *)calloc((size_t)m * (size_t)ncol, sizeof(double));
  double *b = (double *)calloc((size_t)m, sizeof(double));
  double *x = (double *)calloc((size_t)ncol, sizeof(double));
  if (A != NULL && b != NULL && x != NULL) {
    for (int j = 0; j < slack; j++) {
      int           s   = (csrc[j] >= 0) ? csrc[j] : -1 - csrc[j];
      double        sg  = (csrc[j] >= 0) ? 1.0 : -1.0;
      const TvPoly *p   = (s < n) ? rs[s]->p : cs[s - n].p;
      int           rel = (s < n) ? rs[s]->rel : cs[s - n].rel;
      double        sc  = 0.0;
      for (int k = 0; k < p->n; k++) {
        sc = fmax(sc, fabs((double)p->a[k]));
      }
      for (int k = 0; k < p->n && sc > 0.0; k++) {
        int r = (p->m[k] == 0) ? nrow : mrow[p->m[k]];
        A[(size_t)r * (size_t)ncol + (size_t)j] = sg * (double)p->a[k] / sc;
      }
      if (rel == TV_GT) {
        A[(size_t)(nrow + 1) * (size_t)ncol + (size_t)j] = 1.0;
      }
    }
    A[(size_t)nrow * (size_t)ncol + (size_t)slack] = 1.0;
    A[(size_t)(nrow + 1) * (size_t)ncol + (size_t)slack] = 1.0;
    b[nrow + 1] = 1.0;
    if (tv_simplex(A, b, m, ncol, x)) {
      char   *use = (char *)calloc((size_t)(n + nc), 1);
      TvRow **sel = (TvRow **)malloc(sizeof(TvRow *) * (size_t)(n + nc));
      int     ns  = 0;
      if (use != NULL && sel != NULL) {
        for (int j = 0; j < slack; j++) {
          if (x[j] > 1e-9) {
            use[(csrc[j] >= 0) ? csrc[j] : -1 - csrc[j]] = 1;
          }
        }
        for (int s = 0; s < n; s++) {
          if (use[s]) {
            sel[ns++] = rs[s];
          }
        }
        int nb = ns;
        for (int s = n; s < n + nc; s++) {
          TvRow *r = use[s] ? tv_cand_row(lf, cs, &cs[s - n]) : NULL;
          if (r != NULL) {
            sel[ns++] = r;
          }
        }
        res = tv_lp(sel, ns);
        if (!res && !tv_spent()) {
          // Over every row of the case, should the rounded combination
          // have left out one it needs.
          TvRow **all = (TvRow **)malloc(sizeof(TvRow *) * (size_t)(n + ns - nb));
          if (all != NULL) {
            memcpy(all, rs, sizeof(TvRow *) * (size_t)n);
            memcpy(all + n, sel + nb, sizeof(TvRow *) * (size_t)(ns - nb));
            res = tv_lp(all, n + ns - nb);
            free(all);
          }
        }
      }
      free(use);
      free(sel);
    }
  }
  free(A);
  free(b);
  free(x);
  free(mrow);
  free(csrc);
out:
  free(dg);
  free(cs);
  return res;
}

// Exact univariate integer polynomial refutation via Cauchy root bounds:
// if a single integer atom v appears in a nonlinear row and the rows mentioning
// only {1, v, v^2, ...} are falsified at both +inf and -inf within a small
// Cauchy bound, exhaustively check every integer x in [-lo, hi] in 128-bit.
static int tv_uni_int_contra(TvLeaf *lf) {
  int nrows = lf->rows.n;
  int added_eq = 0;
  for (int v = 0; v < g_tv_natoms; v++) {
    if (!g_tv_aint[v]) {
      continue;
    }
    int has_nl = 0;
    long long c[64][TV_MDEG + 1];
    int rel[64], deg[64];
    int nr = 0;
    for (int i = 0; i < nrows && nr < 64; i++) {
      const TvRow *r = (const TvRow *)lf->rows.v[i];
      const TvPoly *p = r->p;
      int only_v = 1, dmax = 0;
      long long coef[TV_MDEG + 1];
      memset(coef, 0, sizeof coef);
      for (int k = 0; k < p->n; k++) {
        int m = p->m[k], d = g_tv_mdeg[m];
        for (int j = 0; j < d; j++) {
          if (g_tv_mat[m][j] != v) {
            only_v = 0;
            break;
          }
        }
        if (!only_v) {
          break;
        }
        coef[d] += p->a[k];
        if (d > dmax) {
          dmax = d;
        }
      }
      if (!only_v || dmax == 0) {
        continue;
      }
      while (dmax > 0 && coef[dmax] == 0) {
        dmax--;
      }
      if (dmax == 0) {
        continue;
      }
      if (dmax >= 2) {
        has_nl = 1;
      }
      memcpy(c[nr], coef, sizeof coef);
      rel[nr] = r->rel;
      deg[nr] = dmax;
      nr++;
    }
    if (!has_nl || nr == 0) {
      continue;
    }
    long long hi_b = -1, lo_b = -1;
    for (int i = 0; i < nr; i++) {
      int d = deg[i];
      long long lead = c[i][d];
      long long alead = (lead < 0) ? -lead : lead;
      long long maxc = 0;
      for (int k = 0; k < d; k++) {
        long long ak = (c[i][k] < 0) ? -c[i][k] : c[i][k];
        if (ak > maxc) {
          maxc = ak;
        }
      }
      long long b = 1 + (maxc + alead - 1) / alead;
      if (b > 10000) {
        continue;
      }
      if (rel[i] == TV_EQ || lead < 0) {
        if (hi_b < 0 || b < hi_b) {
          hi_b = b;
        }
      }
      long long lead_neg = (d & 1) ? -lead : lead;
      if (rel[i] == TV_EQ || lead_neg < 0) {
        if (lo_b < 0 || b < lo_b) {
          lo_b = b;
        }
      }
    }
    if (hi_b < 0 || lo_b < 0 || hi_b + lo_b > 10000) {
      continue;
    }
    // Every value in the range must fit the 128-bit evaluation.
    long double reach = (long double)((hi_b > lo_b) ? hi_b : lo_b), most = 0.0L;
    for (int i = 0; i < nr; i++) {
      long double sum = 0.0L, pw = 1.0L;
      for (int k = 0; k <= deg[i]; k++) {
        sum += fabsl((long double)c[i][k]) * pw;
        pw *= reach;
      }
      most = (sum > most) ? sum : most;
    }
    if (most > 1e36L) {
      continue;
    }
    int nsol = 0;
    long long x_only = 0;
    for (long long x = -lo_b; x <= hi_b && nsol < 2; x++) {
      int ok = 1;
      for (int i = 0; i < nr && ok; i++) {
        __int128 val = 0;
        for (int k = deg[i]; k >= 0; k--) {
          val = val * (__int128)x + (__int128)c[i][k];
        }
        if (rel[i] == TV_EQ) {
          ok = (val == 0);
        } else if (rel[i] == TV_GT) {
          ok = (val > 0);
        } else {
          ok = (val >= 0);
        }
      }
      if (ok) {
        x_only = x;
        nsol++;
      }
    }
    if (nsol == 0) {
      if (g_tv_cert != NULL) {
        g_tv_cert->fail = 1;
      }
      return 1;
    }
    if (nsol == 1) {
      int m1 = tv_mono(&v, 1);
      if (m1 >= 0) {
        TvPoly *eq = tv_new(2);
        eq->n = 0;
        if (x_only != 0) {
          eq->m[eq->n] = 0;
          eq->a[eq->n++] = -x_only;
        }
        eq->m[eq->n] = m1;
        eq->a[eq->n++] = 1;
        i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
        added_eq = 1;
      }
    }
  }
  if (added_eq) {
    if (g_tv_cert != NULL) {
      g_tv_cert->fail = 1;
    }
    int r = (++g_tv_lps <= TV_LPS && !tv_spent()) && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
    lf->rows.n = nrows;
    return r;
  }
  return 0;
}

typedef struct {
  int atom;
  TvPoly *pnum, *pden;
  long long d1, d2;
  int sgn;   // +1 if den > 0, -1 if den < 0, 0 if only den != 0
} TvQuotInfo;

static int tv_split_atoms(TvLeaf *lf, int *at);

// Whether the products of pairs and elimination refute the leaf's rows,
// in each sign (positive, zero, negative) of its unsigned atoms when that
// needs it.  Uncertified: it only decides which rows to add.
static int tv_refuted_signed(TvLeaf *lf) {
  int n  = lf->rows.n;
  int ok = tv_products(lf, 2) >= 0 && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
  lf->rows.n = n;
  int at[TV_SIGNS];
  int ns = ok ? 0 : tv_split_atoms(lf, at);
  if (ok || ns == 0) {
    return ok;
  }
  int ncase = 1;
  for (int i = 0; i < ns; i++) {
    ncase *= 3;
  }
  for (int c = 0; c < ncase; c++) {
    if (++g_tv_lps > TV_LPS || tv_spent()) {
      return 0;
    }
    for (int i = 0, d = c; i < ns; i++, d /= 3) {
      TvPoly *p = tv_new(1);
      p->n = 1;
      p->m[0] = at[i];
      p->a[0] = (d % 3 == 2) ? -1 : 1;
      i10_push(&lf->rows, tv_row(p, (d % 3 == 1) ? TV_EQ : TV_GT, TV_I_SPLIT, 1, g_tv_mat[at[i]][0],
                                 (d % 3 == 0) ? 1 : (d % 3 == 1) ? 0 : -1, 1));
    }
    int r = tv_products(lf, 2) >= 0 && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
    lf->rows.n = n;
    if (!r) {
      return 0;
    }
  }
  return 1;
}

// The definition q * den = num of the real quotient t, atom a, into the
// leaf's rows when they show den nonzero (its sign by tv_refuted_signed);
// 0 when they do not, to try again once the other quotients' definitions
// are in.
static int tv_quot_def(TvLeaf *lf, int a, const I10Term *t, const TvPoly *pa, TvQuotInfo *qs, int *nq) {
  int s = tn_sort(t);
  if (s < 0) {
    return 1;
  }
  TvPoly *pnum = tv_poly_of(t->args[0], s);
  long long d1 = g_tv_dscale;
  TvPoly *pden = tv_poly_of(t->args[1], s);
  long long d2 = g_tv_dscale;
  if (pnum == NULL || pden == NULL || d1 <= 0 || d2 <= 0) {
    return 1;
  }
  // Check whether den > 0, den < 0, or den != 0 is implied by existing leaf rows.
  int n0 = lf->rows.n;
  int ni0 = tv_cert_mark();
  TvCert *saved_cert = g_tv_cert;
  g_tv_cert = NULL;
  int sgn = 0, den_nz = 0;
  TvPoly *neg_den = tv_lin(-1, pden, 0, pden);
  if (neg_den != NULL && ++g_tv_lps <= TV_LPS && !tv_spent()) {
    i10_push(&lf->rows, tv_row(neg_den, TV_GE, TV_I_HYP, 0, 0, 0, 1));
    int lv_ok = tv_refuted_signed(lf);
    lf->rows.n = n0;
    if (lv_ok) {
      sgn = 1;
      den_nz = 1;
    }
  }
  if (!den_nz && ++g_tv_lps <= TV_LPS && !tv_spent()) {
    i10_push(&lf->rows, tv_row(pden, TV_GE, TV_I_HYP, 0, 0, 0, 1));
    int lv_ok = tv_refuted_signed(lf);
    lf->rows.n = n0;
    if (lv_ok) {
      sgn = -1;
      den_nz = 1;
    }
  }
  if (!den_nz && ++g_tv_lps <= TV_LPS && !tv_spent()) {
    i10_push(&lf->rows, tv_row(pden, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
    den_nz = tv_lp((TvRow **)lf->rows.v, lf->rows.n);
    lf->rows.n = n0;
  }
  g_tv_cert = saved_cert;
  tv_cert_cut(ni0);
  if (den_nz) {
    TvPoly *prod = tv_mul(pa, pden);
    TvPoly *eq = (prod != NULL) ? tv_lin(d1, prod, -d2, pnum) : NULL;
    if (eq != NULL) {
      if (g_tv_cert != NULL) {
        g_tv_cert->fail = 1;
      }
      i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
    }
    if (sgn != 0 && *nq < 16) {
      qs[(*nq)++] = (TvQuotInfo){a, pnum, pden, d1, d2, sgn};
    }
  }
  return den_nz;
}

// Add defining linear/product constraints for $floor, $to_int, $ceiling,
// $to_real, $to_rat, and (when den != 0 is LP-implied) $quotient atoms.
static void tv_add_arith_defs(TvLeaf *lf) {
  TvQuotInfo qs[16];
  int nq = 0, retry[16], nretry = 0;
  for (int a = 0; a < g_tv_natoms && a < TV_ATOMS; a++) {
    const I10Term *t = g_tv_aterm[a];
    if (t == NULL || t->var != NULL) {
      continue;
    }
    int op = tn_op(t);
    int m1 = tv_mono(&a, 1);
    if (m1 < 0) {
      continue;
    }
    TvPoly pa = {1, &m1, (long long[]){1}};
    if ((op == TA_TOREAL || op == TA_TORAT) && t->nargs == 1) {
      int sx = tn_sort(t->args[0]);
      if (sx < 0) {
        continue;
      }
      TvPoly *px = tv_poly_of(t->args[0], sx);
      long long den = g_tv_dscale;
      if (px == NULL || den <= 0 || den > TV_BIG / 4) {
        continue;
      }
      TvPoly *eq = tv_lin(den, &pa, -1, px);
      if (eq != NULL) {
        if (g_tv_cert != NULL) {
          g_tv_cert->fail = 1;
        }
        i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
      }
    } else if ((op == TA_FLOOR || op == TA_TOINT || op == TA_CEIL) && t->nargs == 1) {
      int sx = tn_sort(t->args[0]);
      if (sx < 0) {
        continue;
      }
      TvPoly *px = tv_poly_of(t->args[0], sx);
      long long den = g_tv_dscale;
      if (px == NULL || den <= 0 || den > TV_BIG / 4) {
        continue;
      }
      int aop = (t->args[0]->var == NULL) ? tn_op(t->args[0]) : -1;
      if (sx == TA_INT || aop == TA_FLOOR || aop == TA_CEIL ||
          aop == TA_TRUNC || aop == TA_ROUND || aop == TA_TOINT) {
        TvPoly *eq = tv_lin(den, &pa, -1, px);
        if (eq != NULL) {
          if (g_tv_cert != NULL) {
            g_tv_cert->fail = 1;
          }
          i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
        }
        continue;
      }
      TvPoly one = {1, (int[]){0}, (long long[]){den}};
      TvPoly *r1 = NULL, *r2 = NULL;
      if (op == TA_FLOOR || op == TA_TOINT) {
        // a <= x  <=>  den*x - den*a >= 0
        // x < a+1 <=>  den*a - den*x + den > 0
        r1 = tv_lin(1, px, -den, &pa);
        TvPoly *tmp = tv_lin(den, &pa, -1, px);
        r2 = (tmp != NULL) ? tv_lin(1, tmp, 1, &one) : NULL;
      } else {
        // x <= a  <=>  den*a - den*x >= 0
        // a < x+1 <=>  den*x - den*a + den > 0
        r1 = tv_lin(den, &pa, -1, px);
        TvPoly *tmp = tv_lin(1, px, -den, &pa);
        r2 = (tmp != NULL) ? tv_lin(1, tmp, 1, &one) : NULL;
      }
      if (r1 != NULL) {
        if (g_tv_cert != NULL) {
          g_tv_cert->fail = 1;
        }
        i10_push(&lf->rows, tv_row(r1, TV_GE, TV_I_HYP, 0, 0, 0, 1));
      }
      if (r2 != NULL) {
        if (g_tv_cert != NULL) {
          g_tv_cert->fail = 1;
        }
        i10_push(&lf->rows, tv_row(r2, TV_GT, TV_I_HYP, 0, 0, 0, 1));
      }
    } else if ((op == TA_TRUNC || op == TA_ROUND) && t->nargs == 1) {
      int sx = tn_sort(t->args[0]);
      if (sx < 0) {
        continue;
      }
      TvPoly *px = tv_poly_of(t->args[0], sx);
      long long den = g_tv_dscale;
      if (px == NULL || den <= 0 || den > TV_BIG / 8) {
        continue;
      }
      int aop = (t->args[0]->var == NULL) ? tn_op(t->args[0]) : -1;
      if (sx == TA_INT || aop == TA_FLOOR || aop == TA_CEIL ||
          aop == TA_TRUNC || aop == TA_ROUND || aop == TA_TOINT) {
        TvPoly *eq = tv_lin(den, &pa, -1, px);
        if (eq != NULL) {
          if (g_tv_cert != NULL) {
            g_tv_cert->fail = 1;
          }
          i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
        }
        continue;
      }
      if (op == TA_ROUND) {
        // -1/2 <= a - x <= 1/2  <=>  2*den*a - 2*px + den >= 0  and  2*px - 2*den*a + den >= 0
        TvPoly half = {1, (int[]){0}, (long long[]){den}};
        TvPoly *t1 = tv_lin(2 * den, &pa, -2, px);
        TvPoly *t2 = tv_lin(2, px, -2 * den, &pa);
        TvPoly *r1 = (t1 != NULL) ? tv_lin(1, t1, 1, &half) : NULL;
        TvPoly *r2 = (t2 != NULL) ? tv_lin(1, t2, 1, &half) : NULL;
        if (r1 != NULL) {
          if (g_tv_cert != NULL) g_tv_cert->fail = 1;
          i10_push(&lf->rows, tv_row(r1, TV_GE, TV_I_HYP, 0, 0, 0, 1));
        }
        if (r2 != NULL) {
          if (g_tv_cert != NULL) g_tv_cert->fail = 1;
          i10_push(&lf->rows, tv_row(r2, TV_GE, TV_I_HYP, 0, 0, 0, 1));
        }
      } else {
        // |a - x| < 1
        TvPoly one = {1, (int[]){0}, (long long[]){den}};
        TvPoly *t1 = tv_lin(den, &pa, -1, px);
        TvPoly *t2 = tv_lin(1, px, -den, &pa);
        TvPoly *r1 = (t1 != NULL) ? tv_lin(1, t1, 1, &one) : NULL;
        TvPoly *r2 = (t2 != NULL) ? tv_lin(1, t2, 1, &one) : NULL;
        if (r1 != NULL) {
          if (g_tv_cert != NULL) g_tv_cert->fail = 1;
          i10_push(&lf->rows, tv_row(r1, TV_GT, TV_I_HYP, 0, 0, 0, 1));
        }
        if (r2 != NULL) {
          if (g_tv_cert != NULL) g_tv_cert->fail = 1;
          i10_push(&lf->rows, tv_row(r2, TV_GT, TV_I_HYP, 0, 0, 0, 1));
        }
      }
    } else if ((op == TA_QE || op == TA_QF || op == TA_QT ||
                op == TA_RE || op == TA_RF || op == TA_RT) && t->nargs == 2) {
      int s = tn_sort(t);
      if (s < 0) {
        continue;
      }
      TvPoly *pnum = tv_poly_of(t->args[0], s);
      long long d1 = g_tv_dscale;
      TvPoly *pden = tv_poly_of(t->args[1], s);
      long long d2 = g_tv_dscale;
      if (pnum == NULL || pden == NULL || d1 <= 0 || d2 <= 0) {
        continue;
      }
      int n0 = lf->rows.n;
      int ni0 = tv_cert_mark();
      TvCert *saved_cert = g_tv_cert;
      g_tv_cert = NULL;
      int sgn = 0, den_nz = 0;
      TvPoly *neg_den = tv_lin(-1, pden, 0, pden);
      if (neg_den != NULL && ++g_tv_lps <= TV_LPS && !tv_spent()) {
        i10_push(&lf->rows, tv_row(neg_den, TV_GE, TV_I_HYP, 0, 0, 0, 1));
        int lv_ok = tv_products(lf, 2) >= 0 && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
        lf->rows.n = n0;
        if (lv_ok) {
          sgn = 1;
          den_nz = 1;
        }
      }
      if (!den_nz && ++g_tv_lps <= TV_LPS && !tv_spent()) {
        i10_push(&lf->rows, tv_row(pden, TV_GE, TV_I_HYP, 0, 0, 0, 1));
        int lv_ok = tv_products(lf, 2) >= 0 && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
        lf->rows.n = n0;
        if (lv_ok) {
          sgn = -1;
          den_nz = 1;
        }
      }
      if (!den_nz && ++g_tv_lps <= TV_LPS && !tv_spent()) {
        i10_push(&lf->rows, tv_row(pden, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
        den_nz = tv_lp((TvRow **)lf->rows.v, lf->rows.n);
        lf->rows.n = n0;
      }
      if (!den_nz) {
        // Also check direct disequation y != 0 in lf->dis.
        for (int di = 0; di < lf->nd && !den_nz; di++) {
          TvPoly *dd = lf->dis[di];
          if (dd->n == pden->n) {
            int same = 1, neg = 1;
            for (int k = 0; k < dd->n; k++) {
              if (dd->m[k] != pden->m[k] || dd->a[k] != pden->a[k]) same = 0;
              if (dd->m[k] != pden->m[k] || dd->a[k] != -pden->a[k]) neg = 0;
            }
            if (same || neg) {
              den_nz = 1;
            }
          }
        }
      }
      g_tv_cert = saved_cert;
      tv_cert_cut(ni0);
      if (!den_nz) {
        continue;
      }
      // If numerator is identically zero and denominator != 0, quotient and remainder are 0.
      if (pnum->n == 0) {
        TvPoly *z = tv_lin(1, &pa, 0, &pa);
        if (z != NULL) {
          if (g_tv_cert != NULL) g_tv_cert->fail = 1;
          i10_push(&lf->rows, tv_row(z, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
        }
        continue;
      }
      if (op == TA_QE || op == TA_QF) {
        // r = x - y * q = (d2 * pnum - d1 * q * pden) / (d1 * d2)
        TvPoly *qp = tv_mul(&pa, pden);
        TvPoly *rem = (qp != NULL) ? tv_lin(d2, pnum, -d1, qp) : NULL;
        if (rem != NULL) {
          if (op == TA_QE || sgn > 0) {
            // 0 <= r
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
            i10_push(&lf->rows, tv_row(rem, TV_GE, TV_I_HYP, 0, 0, 0, 1));
            if (sgn != 0) {
              // r < |y|  <=>  sgn*d1*pden - rem > 0
              TvPoly *ub = tv_lin(sgn * d1, pden, -1, rem);
              if (ub != NULL) {
                if (g_tv_cert != NULL) g_tv_cert->fail = 1;
                i10_push(&lf->rows, tv_row(ub, TV_GT, TV_I_HYP, 0, 0, 0, 1));
              }
            }
          } else if (op == TA_QF && sgn < 0) {
            // y < r <= 0  <=>  -rem >= 0 and rem - d1*pden > 0
            TvPoly *neg_rem = tv_lin(-1, rem, 0, rem);
            TvPoly *lb = tv_lin(1, rem, -d1, pden);
            if (neg_rem != NULL) {
              if (g_tv_cert != NULL) g_tv_cert->fail = 1;
              i10_push(&lf->rows, tv_row(neg_rem, TV_GE, TV_I_HYP, 0, 0, 0, 1));
            }
            if (lb != NULL) {
              if (g_tv_cert != NULL) g_tv_cert->fail = 1;
              i10_push(&lf->rows, tv_row(lb, TV_GT, TV_I_HYP, 0, 0, 0, 1));
            }
          }
        }
      } else if (op == TA_RE || op == TA_RF) {
        if (op == TA_RE || sgn > 0) {
          // 0 <= r < |y|
          TvPoly *r0 = tv_lin(1, &pa, 0, &pa);
          if (r0 != NULL) {
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
            i10_push(&lf->rows, tv_row(r0, TV_GE, TV_I_HYP, 0, 0, 0, 1));
          }
          if (sgn != 0) {
            TvPoly *ub = tv_lin(sgn, pden, -d2, &pa);
            if (ub != NULL) {
              if (g_tv_cert != NULL) g_tv_cert->fail = 1;
              i10_push(&lf->rows, tv_row(ub, TV_GT, TV_I_HYP, 0, 0, 0, 1));
            }
          }
        } else if (op == TA_RF && sgn < 0) {
          // y < r <= 0
          TvPoly *r0 = tv_lin(-1, &pa, 0, &pa);
          TvPoly *lb = tv_lin(d2, &pa, -1, pden);
          if (r0 != NULL) {
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
            i10_push(&lf->rows, tv_row(r0, TV_GE, TV_I_HYP, 0, 0, 0, 1));
          }
          if (lb != NULL) {
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
            i10_push(&lf->rows, tv_row(lb, TV_GT, TV_I_HYP, 0, 0, 0, 1));
          }
        }
        // Link remainder with matching quotient atom if present: r = x - y * q
        int want_q = (op == TA_RE) ? TA_QE : TA_QF;
        for (int b = 0; b < g_tv_natoms && b < TV_ATOMS; b++) {
          const I10Term *tb = g_tv_aterm[b];
          if (tb != NULL && tb->var == NULL && tn_op(tb) == want_q && tb->nargs == 2 &&
              strcmp(tn_key(tb->args[0]), tn_key(t->args[0])) == 0 &&
              strcmp(tn_key(tb->args[1]), tn_key(t->args[1])) == 0) {
            int mb = tv_mono(&b, 1);
            if (mb >= 0) {
              TvPoly pb = {1, &mb, (long long[]){1}};
              TvPoly *qp = tv_mul(&pb, pden);
              TvPoly *rhs = (qp != NULL) ? tv_lin(d2, pnum, -d1, qp) : NULL;
              TvPoly *eq = (rhs != NULL) ? tv_lin(d1 * d2, &pa, -1, rhs) : NULL;
              if (eq != NULL) {
                if (g_tv_cert != NULL) g_tv_cert->fail = 1;
                i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
              }
            }
            break;
          }
        }
      } else if (op == TA_QT || op == TA_RT) {
        // When both num and den have known signs (or num == 0 already handled), add truncation bounds.
        if (op == TA_RT && sgn != 0) {
          // -|y| < r < |y|
          TvPoly *ub = tv_lin(sgn, pden, -d2, &pa);
          TvPoly *lb = tv_lin(d2, &pa, sgn, pden);
          if (ub != NULL) {
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
            i10_push(&lf->rows, tv_row(ub, TV_GT, TV_I_HYP, 0, 0, 0, 1));
          }
          if (lb != NULL) {
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
            i10_push(&lf->rows, tv_row(lb, TV_GT, TV_I_HYP, 0, 0, 0, 1));
          }
        }
        if (op == TA_RT) {
          for (int b = 0; b < g_tv_natoms && b < TV_ATOMS; b++) {
            const I10Term *tb = g_tv_aterm[b];
            if (tb != NULL && tb->var == NULL && tn_op(tb) == TA_QT && tb->nargs == 2 &&
                strcmp(tn_key(tb->args[0]), tn_key(t->args[0])) == 0 &&
                strcmp(tn_key(tb->args[1]), tn_key(t->args[1])) == 0) {
              int mb = tv_mono(&b, 1);
              if (mb >= 0) {
                TvPoly pb = {1, &mb, (long long[]){1}};
                TvPoly *qp = tv_mul(&pb, pden);
                TvPoly *rhs = (qp != NULL) ? tv_lin(d2, pnum, -d1, qp) : NULL;
                TvPoly *eq = (rhs != NULL) ? tv_lin(d1 * d2, &pa, -1, rhs) : NULL;
                if (eq != NULL) {
                  if (g_tv_cert != NULL) g_tv_cert->fail = 1;
                  i10_push(&lf->rows, tv_row(eq, TV_EQ, TV_I_HYP, 0, 0, 0, 1));
                }
              }
              break;
            }
          }
        }
      }
    } else if (op == TA_QUOT && t->nargs == 2) {
      if (!tv_quot_def(lf, a, t, &pa, qs, &nq) && nretry < 16) {
        retry[nretry++] = a;
      }
    }
  }
  for (int k = 0; k < nretry; k++) {
    int    a  = retry[k];
    int    m1 = tv_mono(&a, 1);
    TvPoly pa = {1, &m1, (long long[]){1}};
    tv_quot_def(lf, a, g_tv_aterm[a], &pa, qs, &nq);
  }
  // Cross-multiply direct quotient comparisons (q_i - q_j >= 0 or > 0) when
  // both denominators have known nonzero signs (e.g. ARI630_1).
  int nr0 = lf->rows.n;
  for (int r = 0; r < nr0 && nq >= 2; r++) {
    const TvRow *row = (const TvRow *)lf->rows.v[r];
    const TvPoly *p = row->p;
    if (p->n != 2) {
      continue;
    }
    int m0 = p->m[0], m1 = p->m[1];
    if (g_tv_mdeg[m0] != 1 || g_tv_mdeg[m1] != 1 || p->a[0] != -p->a[1]) {
      continue;
    }
    int a_pos = (p->a[0] > 0) ? g_tv_mat[m0][0] : g_tv_mat[m1][0];
    int a_neg = (p->a[0] > 0) ? g_tv_mat[m1][0] : g_tv_mat[m0][0];
    int qi = -1, qj = -1;
    for (int k = 0; k < nq; k++) {
      if (qs[k].atom == a_pos) {
        qi = k;
      }
      if (qs[k].atom == a_neg) {
        qj = k;
      }
    }
    if (qi < 0 || qj < 0 || qi == qj) {
      continue;
    }
    // q_i - q_j rel 0  <=>  sgn_i*sgn_j * ((n_i/d1_i)*(d_j/d2_j) - (n_j/d1_j)*(d_i/d2_i)) rel 0
    TvPoly *t1 = tv_mul(qs[qi].pnum, qs[qj].pden);
    TvPoly *t2 = tv_mul(qs[qj].pnum, qs[qi].pden);
    if (t1 == NULL || t2 == NULL) {
      continue;
    }
    long long s1 = qs[qj].d1 * qs[qi].d2;
    long long s2 = qs[qi].d1 * qs[qj].d2;
    if (qs[qi].sgn * qs[qj].sgn < 0) {
      s1 = -s1;
      s2 = -s2;
    }
    TvPoly *diff = tv_lin(s1, t1, -s2, t2);
    if (diff != NULL) {
      if (g_tv_cert != NULL) {
        g_tv_cert->fail = 1;
      }
      i10_push(&lf->rows, tv_row(diff, row->rel, TV_I_HYP, 0, 0, 0, 1));
    }
  }
  // Check negated $is_int(t): contradictory if t is integral or LP-proved equal to an integer atom.
  for (int ni = 0; ni < lf->n_neg_isint && !lf->contra; ni++) {
    const I10Term *t = lf->neg_isint[ni];
    int sx = tn_sort(t);
    if (sx < 0) {
      continue;
    }
    TvPoly *px = tv_poly_of(t, sx);
    long long den = g_tv_dscale;
    if (px == NULL || den <= 0) {
      continue;
    }
    int all_int = 1;
    for (int k = 0; k < px->n; k++) {
      if (!g_tv_mint[px->m[k]] || (px->a[k] % den) != 0) {
        all_int = 0;
        break;
      }
    }
    if (all_int) {
      lf->contra = 1;
      if (g_tv_cert != NULL) g_tv_cert->fail = 1;
      break;
    }
    // Check if an existing equality row equates px/den to an integral expression (e.g. X = $floor(X)).
    for (int r = 0; r < lf->rows.n && !lf->contra; r++) {
      const TvRow *row = (const TvRow *)lf->rows.v[r];
      if (row->rel != TV_EQ) {
        continue;
      }
      if (px->n == 1 && g_tv_mdeg[px->m[0]] == 1 && px->a[0] == den) {
        int target_m = px->m[0];
        long long c_target = 0;
        int rest_int = 1;
        for (int k = 0; k < row->p->n; k++) {
          if (row->p->m[k] == target_m) {
            c_target = row->p->a[k];
          } else if (!g_tv_mint[row->p->m[k]]) {
            rest_int = 0;
          }
        }
        if (c_target != 0 && rest_int) {
          int div_ok = 1;
          for (int k = 0; k < row->p->n; k++) {
            if (row->p->m[k] != target_m && (row->p->a[k] % c_target) != 0) {
              div_ok = 0;
              break;
            }
          }
          if (div_ok) {
            lf->contra = 1;
            if (g_tv_cert != NULL) g_tv_cert->fail = 1;
          }
        }
      }
    }
  }
}

// The leaf's rows with their products are contradictory: with the products
// all of whose nonlinear monomials are its own, else with those some of
// whose are too.
static int tv_case(TvLeaf *lf) {
  int n = lf->rows.n, r = 0, ni = tv_cert_mark();
  for (int lv = 2; lv >= 1 && !r; lv--) {
    if (++g_tv_lps > TV_LPS || tv_spent()) {
      return 0;
    }
    tv_cert_cut(ni);
    int loose = tv_products(lf, lv);
    r = (lv == 2 || loose > 0) && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
    lf->rows.n = n;
  }
  if (!r && !tv_spent()) {
    tv_cert_cut(ni);
    r = tv_prod3(lf);
  }
  if (!r) {
    r = tv_uni_int_contra(lf);
  }
  if (r && g_tv_cert != NULL) {
    tv_cert_case();
  }
  return r;
}

// Up to max atoms of the leaf's nonlinear monomials whose sign no row
// a + c rel 0 bounds, into at (their degree-one monomials).
static int tv_unsigned(const TvLeaf *lf, int *at, int max) {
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
  for (int a = 0; a < g_tv_natoms && n < max; a++) {
    if (nl[a] && !sg[a]) {
      at[n] = tv_mono(&a, 1);
      n += at[n] >= 0;
    }
  }
  return n;
}

// The atoms to split a case by sign: up to TV_SIGNS of its unsigned atoms,
// first those whose sign the products of pairs force, each found with the
// signs found before it assumed (q > 0 from q * (x - a) = 1 and x > a, then
// m > 0 from m >= q * (b - a)), then the others in tv_unsigned's order.
static int tv_split_atoms(TvLeaf *lf, int *at) {
  int cand[TV_UNSIGN];
  int nc = tv_unsigned(lf, cand, TV_UNSIGN);
  if (nc <= TV_SIGNS) {
    memcpy(at, cand, (size_t)nc * sizeof *at);
    return nc;
  }
  int     n0    = lf->rows.n, ni0 = tv_cert_mark();
  TvCert *saved = g_tv_cert;
  g_tv_cert     = NULL;
  char used[TV_UNSIGN] = {0};
  int  n = 0, grew = 1;
  while (grew && n < TV_SIGNS && !tv_spent()) {
    grew = 0;
    for (int i = 0; i < nc && n < TV_SIGNS; i++) {
      for (int sgn = 1; !used[i] && sgn >= -1 && ++g_tv_lps <= TV_LPS; sgn -= 2) {
        int     nr    = lf->rows.n;
        TvPoly *other = tv_new(1);
        other->n      = 1;
        other->m[0]   = cand[i];
        other->a[0]   = -sgn;
        i10_push(&lf->rows, tv_row(other, TV_GE, TV_I_HYP, 0, 0, 0, 1));
        int forced = tv_products(lf, 2) >= 0 && tv_lp((TvRow **)lf->rows.v, lf->rows.n);
        lf->rows.n = nr;
        if (forced) {
          TvPoly *sign = tv_new(1);
          sign->n      = 1;
          sign->m[0]   = cand[i];
          sign->a[0]   = sgn;
          i10_push(&lf->rows, tv_row(sign, TV_GT, TV_I_HYP, 0, 0, 0, 1));
          used[i]  = 1;
          at[n++]  = cand[i];
          grew     = 1;
        }
      }
    }
  }
  lf->rows.n = n0;
  g_tv_cert  = saved;
  tv_cert_cut(ni0);
  for (int i = 0; i < nc && n < TV_SIGNS; i++) {
    if (!used[i]) {
      at[n++] = cand[i];
    }
  }
  return n;
}

// Of more than TV_DISEQ disequations p != 0, the ones to split on: first
// those whose p the rows force to 0 (p > 0 and p < 0 both refuted by
// elimination), each a contradiction alone, then the others in order.
static void tv_pick_diseqs(TvLeaf *lf) {
  if (lf->nd <= TV_DISEQ) {
    return;
  }
  int     n = lf->rows.n, ni = tv_cert_mark(), front = 0;
  TvCert *saved = g_tv_cert;
  g_tv_cert     = NULL;
  for (int i = 0; i < lf->nd && front < TV_DISEQ && !tv_spent(); i++) {
    int zero = 1;
    for (int sg = 1; sg >= -1 && zero; sg -= 2) {
      TvPoly  z = {0, NULL, NULL};
      TvPoly *d = (sg > 0) ? lf->dis[i] : tv_lin(-1, lf->dis[i], 0, &z);
      if (d == NULL) {
        zero = 0;
        break;
      }
      i10_push(&lf->rows, tv_row(d, TV_GT, TV_I_HYP, 0, 0, 0, 1));
      zero = tv_lp((TvRow **)lf->rows.v, lf->rows.n);
      lf->rows.n = n;
    }
    if (zero) {
      TvPoly       *d  = lf->dis[i];
      const I10Lit *sr = lf->dsrc[i];
      int           dl = lf->dlit[i];
      long long     ds = lf->dscale[i];
      for (int j = i; j > front; j--) {
        lf->dis[j]    = lf->dis[j - 1];
        lf->dsrc[j]   = lf->dsrc[j - 1];
        lf->dlit[j]   = lf->dlit[j - 1];
        lf->dscale[j] = lf->dscale[j - 1];
      }
      lf->dis[front]    = d;
      lf->dsrc[front]   = sr;
      lf->dlit[front]   = dl;
      lf->dscale[front] = ds;
      front++;
    }
  }
  g_tv_cert = saved;
  tv_cert_cut(ni);
  lf->nd = TV_DISEQ;
}

// The conjunction of the literals ls is contradictory: each case of its
// disequations, and when that needs it each sign (positive, zero or
// negative) of its unsigned atoms.
static void tv_recompute_mint(void) {
  for (int id = 0; id < g_tv_nmono; id++) {
    g_tv_mint[id] = 1;
    for (int i = 0; i < g_tv_mdeg[id]; i++) {
      g_tv_mint[id] &= g_tv_aint[g_tv_mat[id][i]];
    }
  }
}

static int tv_leaf(I10Lit **ls, int n) {
  TvLeaf lf;
  memset(&lf, 0, sizeof lf);
  I10Lit **src = ls;
  if (g_tv_wide) {
    tv_tables();
    n = tv_elim(ls, n, &ls);
  }
  for (int i = 0; i < n && !lf.contra; i++) {
    g_tv_curlit = i;
    tv_add_lit(&lf, ls[i], src[i]);
  }
  int saved_aint[16];
  int n_saved_aint = 0;
  if (!lf.contra && lf.nisint > 0) {
    for (int i = 0; i < lf.nisint; i++) {
      int at = lf.isint_atoms[i];
      if (at >= 0 && at < TV_ATOMS && !g_tv_aint[at]) {
        saved_aint[n_saved_aint++] = at;
        g_tv_aint[at] = 1;
      }
    }
    if (n_saved_aint > 0) {
      tv_recompute_mint();
      if (g_tv_cert != NULL) {
        g_tv_cert->fail = 1;
      }
    }
  }
  if (!lf.contra) {
    tv_add_arith_defs(&lf);
  }
  int result = 1;
  if (lf.contra) {
    if (g_tv_cert != NULL) {
      tv_cert_case();
    }
    goto leaf_done;
  }
  tv_pick_diseqs(&lf);
  int base = lf.rows.n, bi = tv_cert_mark();
  for (int c = 0; c < (1 << lf.nd); c++) {
    lf.rows.n = base;
    tv_cert_cut(bi);
    for (int i = 0; i < lf.nd; i++) {
      TvPoly z = {0, NULL, NULL};
      TvPoly *d = ((c >> i) & 1) ? tv_lin(-1, lf.dis[i], 0, &z) : lf.dis[i];
      if (d != NULL) {
        i10_push(&lf.rows, tv_row(d, TV_GT, TV_I_SPLIT, 0, lf.dlit[i], ((c >> i) & 1) ? -1 : 1, lf.dscale[i]));
      }
    }
    if (tv_case(&lf)) {
      continue;
    }
    int at[TV_SIGNS];
    int ns = tv_split_atoms(&lf, at), split = lf.rows.n, si = tv_cert_mark();
    if (ns == 0) {
      result = 0;
      goto leaf_done;
    }
    int ncase = 1;
    for (int i = 0; i < ns; i++) {
      ncase *= 3;
    }
    for (int s = 0; s < ncase; s++) {
      lf.rows.n = split;
      tv_cert_cut(si);
      for (int i = 0, d = s; i < ns; i++, d /= 3) {
        TvPoly *p = tv_new(1);
        p->n = 1;
        p->m[0] = at[i];
        p->a[0] = (d % 3 == 2) ? -1 : 1;
        i10_push(&lf.rows, tv_row(p, (d % 3 == 1) ? TV_EQ : TV_GT, TV_I_SPLIT, 1, g_tv_mat[at[i]][0],
                                  (d % 3 == 0) ? 1 : (d % 3 == 1) ? 0 : -1, 1));
      }
      if (!tv_case(&lf)) {
        result = 0;
        goto leaf_done;
      }
    }
  }
leaf_done:
  if (n_saved_aint > 0) {
    for (int i = 0; i < n_saved_aint; i++) {
      g_tv_aint[saved_aint[i]] = 0;
    }
    tv_recompute_mint();
  }
  return result;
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

// The terms a universal of the negated conjecture ranges over, smallest
// first, and the instances left (tv_univ).
static I10Vec g_tv_upool;
static int    g_tv_ubudget;
static int    g_tv_keep_univ;    // tv_nnf keeps universals
static int    g_tv_under_univ;   // the universals tv_nnf is inside

static int tv_upool_free(const I10Term *t, I10VSet bound) {
  if (t->var != NULL) {
    return !i10_vs_has(bound, t->var);
  }
  for (int i = 0; i < t->nargs; i++) {
    if (!tv_upool_free(t->args[i], bound)) {
      return 0;
    }
  }
  return 1;
}

// The subterms of t free of bound, not $o and not yet seen, into out by size.
static void tv_upool_term(const I10Term *t, I10VSet bound, I10StrSet *seen, I10Vec *out) {
  for (int i = 0; t->var == NULL && i < t->nargs; i++) {
    tv_upool_term(t->args[i], bound, seen, out);
  }
  const char *k = tn_key(t);
  if (strcmp(tv_sort_of(t), "$o") == 0 || !tv_upool_free(t, bound) || i10_ss_has(seen, k)) {
    return;
  }
  i10_ss_add(seen, k);
  int at = out->n;
  i10_push(out, (void *)t);
  while (at > 0 && tv_size((const I10Term *)out->v[at - 1]) > tv_size(t)) {
    out->v[at] = out->v[at - 1];
    at--;
  }
  out->v[at] = (void *)t;
}

static void tv_upool_bound(const I10Form *f, I10VSet *bound) {
  if (f->kind == I10F_ALL) {
    *bound = i10_vs_union(*bound, f->vs);
  }
  for (int i = 0; f->kind != I10F_LIT && i < f->n; i++) {
    tv_upool_bound(f->k[i], bound);
  }
}

static void tv_upool_form(const I10Form *f, I10VSet bound, I10StrSet *seen, I10Vec *out) {
  if (f->kind != I10F_LIT) {
    for (int i = 0; i < f->n; i++) {
      tv_upool_form(f->k[i], bound, seen, out);
    }
    return;
  }
  const I10Atom *a = f->lit->a;
  if (a->eq) {
    tv_upool_term(a->l, bound, seen, out);
    tv_upool_term(a->r, bound, seen, out);
    return;
  }
  for (int i = 0; i < a->l->nargs; i++) {
    tv_upool_term(a->l->args[i], bound, seen, out);
  }
}

// The terms of sort the universal f ranges over: the pool's in its own
// body first, then the rest of the pool's, smallest first.
static int tv_univ_cands(const I10Form *f, const char *sort, const I10Term **cand) {
  I10VSet   bound = f->vs;
  I10StrSet seen;
  I10Vec    own = {NULL, 0, 0};
  memset(&seen, 0, sizeof seen);
  tv_upool_bound(f->k[0], &bound);
  tv_upool_form(f->k[0], bound, &seen, &own);
  int n = 0;
  for (int pass = 0; pass < 2; pass++) {
    const I10Vec *from = (pass == 0) ? &own : &g_tv_upool;
    for (int i = 0; i < from->n && n < TV_UNIV; i++) {
      const I10Term *t = (const I10Term *)from->v[i];
      if (strcmp(tv_sort_of(t), sort) == 0 && (pass == 0 || !i10_ss_has(&seen, tn_key(t)))) {
        cand[n++] = t;
      }
    }
  }
  return n;
}

// The outermost universals of f.
static int tv_univ_count(const I10Form *f) {
  int n = (f->kind == I10F_ALL);
  for (int i = 0; (f->kind == I10F_AND || f->kind == I10F_OR) && i < f->n; i++) {
    n += tv_univ_count(f->k[i]);
  }
  return n;
}

// f with each outermost universal (of at most TV_UVARS variables) replaced
// by the conjunction of at most share of its instances, TV_UINST, and what
// is left of g_tv_ubudget; past them $true.
static I10Form *tv_univ_level(I10Form *f, int share) {
  switch (f->kind) {
    case I10F_AND:
    case I10F_OR: {
      I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
      int same = 1;
      for (int i = 0; i < f->n; i++) {
        ks[i] = tv_univ_level(f->k[i], share);
        same = same && ks[i] == f->k[i];
      }
      return same ? f : i10_flist(f->kind, ks, f->n);
    }
    case I10F_ALL: {
      const I10Term *cand[TV_UVARS][TV_UNIV];
      int            nc[TV_UVARS], total = 1;
      if (f->vs.n > TV_UVARS) {
        return i10_ftrue();
      }
      for (int v = 0; v < f->vs.n; v++) {
        nc[v] = tv_univ_cands(f, te_var_sort(f->vs.v[v]), cand[v]);
        total *= nc[v];
        total = (total < TV_UINST) ? total : TV_UINST;
      }
      total = (total < share) ? total : share;
      total = (total < g_tv_ubudget) ? total : g_tv_ubudget;
      if (total <= 0) {
        return i10_ftrue();
      }
      g_tv_ubudget -= total;
      I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(total + 1));
      for (int c = 0; c < total; c++) {
        I10Form *b = f->k[0];
        for (int v = 0, x = c; v < f->vs.n; x /= nc[v], v++) {
          b = tf_sub_form(b, f->vs.v[v], (I10Term *)cand[v][x % nc[v]]);
        }
        ks[c] = b;
      }
      return i10_flist(I10F_AND, ks, total);
    }
    default:
      return f;
  }
}

// f, in negation normal form, with its universals instantiated a nesting
// level at a time, each level's sharing what is left of g_tv_ubudget: a
// weakening, as dropping them was, so a refutation stays one.
static I10Form *tv_univ(I10Form *f) {
  for (int n; (n = tv_univ_count(f)) > 0;) {
    int share = g_tv_ubudget / n;
    f = tv_univ_level(f, (share > 0) ? share : 1);
  }
  return f;
}

// f when pos, else ~f, in negation normal form: an existential's variables
// fresh constants, a universal $true (kept, under g_tv_keep_univ, with each
// existential inside it $true), defined predicates unfolded. When
// requested, retain the unfolded heads as axiom-instantiation triggers.
static I10Form *tv_nnf(const I10Form *f, int pos, int depth, I10Vec *triggers) {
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
        i10_push(&g_tv_unfold, (void *)d->tag);
        I10Form *result = tv_nnf(b, p, depth + 1, triggers);
        if (triggers != NULL) {
          i10_push(triggers, a->l);
        }
        return result;
      }
      return i10_flit(i10_lit(!p, (I10Atom *)a));
    }
    case I10F_NOT:
      return tv_nnf(f->k[0], !pos, depth, triggers);
    case I10F_AND:
    case I10F_OR: {
      int conj = (f->kind == I10F_AND) == pos;
      I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
      for (int i = 0; i < f->n; i++) {
        ks[i] = tv_nnf(f->k[i], pos, depth, triggers);
      }
      return i10_flist(conj ? I10F_AND : I10F_OR, ks, f->n);
    }
    case I10F_EQUIV: {
      I10Form *x[2], *y[2];
      for (int i = 0; i < 2; i++) {
        x[i] = tv_nnf(f->k[0], i, depth, triggers);
        y[i] = tv_nnf(f->k[1], i, depth, triggers);
      }
      int outer = pos ? I10F_AND : I10F_OR, inner = pos ? I10F_OR : I10F_AND;
      I10Form *a[2] = {x[!pos], y[pos]}, *b[2] = {x[pos], y[!pos]};
      I10Form *ks[2] = {i10_flist(inner, a, 2), i10_flist(inner, b, 2)};
      return i10_flist(outer, ks, 2);
    }
    case I10F_CONN:
      return tv_nnf(i10_connective(f->conn, f->k[0], f->k[1]), pos, depth, triggers);
    default: {
      if ((f->kind == I10F_ALL) == pos) {
        if (!g_tv_keep_univ) {
          return i10_ftrue();
        }
        g_tv_under_univ++;
        I10Form *b = tv_nnf(f->k[0], pos, depth, NULL);
        g_tv_under_univ--;
        return i10_fq(I10F_ALL, f->vs, b);
      }
      if (g_tv_under_univ > 0) {
        return i10_ftrue();
      }
      I10Form *b = f->k[0];
      for (int i = 0; i < f->vs.n; i++) {
        I10Name *v = i10_name_var(f->vs.v[i]->base, ++g_i10_counter);
        v->sort = f->vs.v[i]->sort;
        b = tf_sub_form(b, f->vs.v[i], i10_var_term(v));
      }
      return tv_nnf(b, pos, depth, triggers);
    }
  }
}

// Propagation by bounds (tv_smt_bounds, tv_smt_leaf): the atoms of some
// literals by sign, and integer bounds on the int atoms their comparisons
// bound alone.
typedef struct TvBounds {
  I10StrSet      pos, neg;
  int            n, contra;
  const char    *key[TV_ATOMS];
  const I10Term *atom[TV_ATOMS];
  long long      lo[TV_ATOMS], hi[TV_ATOMS];
  int            has[TV_ATOMS];   // 1: lo, 2: hi
  int            from[TV_ATOMS][2];   // the literals lo and hi come from
} TvBounds;

// The int literal lit as d rel 0, or NULL.
static TnPoly *tv_int_rel(const I10Lit *lit, int *rel) {
  const I10Atom *a = lit->a;
  const I10Term *l, *r;
  if (a->eq) {
    if (lit->neg || tn_sort(a->l) != TA_INT) {
      return NULL;
    }
    l = a->l;
    r = a->r;
    *rel = TV_EQ;
  } else if (tn_op(a->l) == TA_LESS && tn_sort(a->l->args[0]) == TA_INT) {
    l = a->l->args[lit->neg ? 0 : 1];
    r = a->l->args[lit->neg ? 1 : 0];
    *rel = lit->neg ? TV_GE : TV_GT;
  } else {
    return NULL;
  }
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(l, TA_INT), tn_scale(tn_poly(r, TA_INT), tn_num(TA_INT, -1)));
  if (g_tn_fail) {
    return NULL;
  }
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    if (m->n > 1 || m->c.d != 1 || m->c.n > TV_BIG >> 20 || m->c.n < -(TV_BIG >> 20)) {
      return NULL;
    }
  }
  return d;
}

static int tv_bound_ix(const TvBounds *b, const char *key) {
  for (int i = 0; i < b->n; i++) {
    if (strcmp(b->key[i], key) == 0) {
      return i;
    }
  }
  return -1;
}

// a * x rel k, literal lit, narrows the bounds of x.
static void tv_bound_put(TvBounds *b, const TnMono *x, long long a, long long k, int rel, int lit) {
  int i = tv_bound_ix(b, x->key);
  if (i < 0) {
    if (b->n == TV_ATOMS) {
      return;
    }
    i = b->n++;
    b->key[i] = x->key;
    b->atom[i] = x->atoms[0];
    b->has[i] = 0;
  }
  if (rel == TV_EQ && k % a != 0) {
    b->contra = 1;
    return;
  }
  long long fl = tv_floor_div(k, a), ce = -tv_floor_div(-k, a);
  int up = (a < 0);   // a * x >= k bounds x from above when a < 0
  if (rel == TV_EQ || !up) {
    long long lo = (rel == TV_EQ) ? k / a : ce;
    if (!(b->has[i] & 1) || lo > b->lo[i]) {
      b->lo[i] = lo;
      b->from[i][0] = lit;
    }
    b->has[i] |= 1;
  }
  if (rel == TV_EQ || up) {
    long long hi = (rel == TV_EQ) ? k / a : fl;
    if (!(b->has[i] & 2) || hi < b->hi[i]) {
      b->hi[i] = hi;
      b->from[i][1] = lit;
    }
    b->has[i] |= 2;
  }
  if (b->has[i] == 3 && b->lo[i] > b->hi[i]) {
    b->contra = 1;
  }
}

// The key of a literal's atom, an equation's sides in either order alike.
static const char *tv_atom_key(const I10Atom *a) {
  if (a->eq && strcmp(tn_key(a->l), tn_key(a->r)) > 0) {
    return tn_lit_key(0, i10_atom(1, a->r, a->l));
  }
  return tn_lit_key(0, a);
}

// The bounds the literals ls give.
static void tv_bounds(TvBounds *b, const I10Vec *ls) {
  memset(b, 0, sizeof *b);
  for (int i = 0; i < ls->n; i++) {
    const I10Lit *lit = (const I10Lit *)ls->v[i];
    i10_ss_add(lit->neg ? &b->neg : &b->pos, tv_atom_key(lit->a));
    int rel;
    TnPoly *d = tv_int_rel(lit, &rel);
    if (d == NULL || d->n == 0 || d->n > 2) {
      continue;
    }
    long long c = (d->m[d->n - 1]->n == 0) ? d->m[d->n - 1]->c.n : 0;
    const TnMono *x = (d->m[0]->n == 1) ? d->m[0] : NULL;
    if (x == NULL || (d->n == 2 && d->m[1]->n != 0)) {
      continue;
    }
    // a * x + c rel 0, an integral > as >= 1
    tv_bound_put(b, x, x->c.n, (rel == TV_GT) ? 1 - c : -c, rel == TV_EQ ? TV_EQ : TV_GE, i);
  }
}

// The disjunct f is false where the literals of b hold.
static int tv_dead(const TvBounds *b, const I10Form *f) {
  if (f->kind != I10F_LIT) {
    return 0;
  }
  const I10Lit *lit = f->lit;
  if (i10_ss_has(lit->neg ? &b->pos : &b->neg, tv_atom_key(lit->a))) {
    return 1;
  }
  int rel;
  TnPoly *d = tv_int_rel(lit, &rel);
  if (d == NULL) {
    return 0;
  }
  ta_i128 lo = 0, hi = 0;
  int has_lo = 1, has_hi = 1;
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    if (m->n == 0) {
      lo += m->c.n;
      hi += m->c.n;
      continue;
    }
    int j = tv_bound_ix(b, m->key);
    int h = (j < 0) ? 0 : b->has[j];
    long long a = m->c.n;
    if ((h & (a > 0 ? 1 : 2)) && has_lo) {
      lo += (ta_i128)a * ((a > 0) ? b->lo[j] : b->hi[j]);
    } else {
      has_lo = 0;
    }
    if ((h & (a > 0 ? 2 : 1)) && has_hi) {
      hi += (ta_i128)a * ((a > 0) ? b->hi[j] : b->lo[j]);
    } else {
      has_hi = 0;
    }
  }
  switch (rel) {
    case TV_GT:
      return has_hi && hi <= 0;
    case TV_GE:
      return has_hi && hi < 0;
    default:
      return (has_hi && hi < 0) || (has_lo && lo > 0);
  }
}

// --- CDCL(T) ----------------------------------------------------------------

// The SAT side: a variable per atom (an equation's sides in either order
// alike) and per connective of the formulas, which occur only positively,
// so a connective's variable implies it (Plaisted-Greenbaum).
typedef struct TvSmt {
  Cdcl     *s;
  I10StrMap var;   // an atom's key -> its variable + 1
} TvSmt;

static u32 tv_smt_var(TvSmt *t, const I10Lit *l) {
  int *slot = i10_sm_slot(&t->var, tv_atom_key(l->a));
  if (*slot == 0) {
    *slot = (int)cdcl_new_var(t->s) + 1;
  }
  return (u32)(*slot - 1);
}

static CdclLit tv_smt_enc(TvSmt *t, const I10Form *f) {
  if (f->kind == I10F_LIT) {
    return cdcl_lit(tv_smt_var(t, f->lit), f->lit->neg);
  }
  CdclLit g = cdcl_lit(cdcl_new_var(t->s), 0);
  CdclLit *c = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(f->n + 2));
  c[0] = g ^ 1u;
  for (int i = 0; i < f->n; i++) {
    c[1] = tv_smt_enc(t, f->k[i]);
    if (f->kind == I10F_AND) {
      cdcl_add_clause(t->s, c, 2);
    } else {
      c[i + 2] = c[1];
    }
  }
  if (f->kind == I10F_OR) {
    c[1] = g ^ 1u;
    cdcl_add_clause(t->s, c + 1, (u32)f->n + 1);
  }
  return g;
}

static void tv_smt_assert(TvSmt *t, const I10Form *f) {
  if (f->kind == I10F_AND) {
    for (int i = 0; i < f->n; i++) {
      tv_smt_assert(t, f->k[i]);
    }
    return;
  }
  int n = (f->kind == I10F_LIT) ? 1 : f->n;
  CdclLit *c = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(n + 1));
  for (int i = 0; i < n; i++) {
    c[i] = tv_smt_enc(t, (f->kind == I10F_LIT) ? f : f->k[i]);
  }
  cdcl_add_clause(t->s, c, (u32)n);
}

static const char *tv_smt_key(const I10Lit *l) {
  return i10_fmt("%d%s", l->neg, tv_atom_key(l->a));
}

// The literals ls (and l, unless NULL) are refuted together: a lemma for
// the proof, whose clause negates them.
static void tv_smt_lemma(I10Lit **ls, int n, const I10Lit *l) {
  I10Vec *v = (I10Vec *)i10_alloc(sizeof(I10Vec));
  memset(v, 0, sizeof *v);
  for (int i = 0; i < n; i++) {
    i10_push(v, ls[i]);
  }
  if (l != NULL) {
    i10_push(v, (void *)l);
  }
  i10_push(&g_tv_lemma, v);
}

// Theory propagation by integer bounds before the search: a disjunct the
// asserted literals falsify (tv_dead) is negated, and a disjunction left
// with one disjunct, a literal, asserts it, until nothing changes.  The
// literals the bounds come from all hold, so each unit holds; when they
// contradict each other their negations are a clause.
static void tv_smt_bounds(TvSmt *t, I10Form *const *fs, int nf) {
  I10Vec    lits = {NULL, 0, 0}, ors = {NULL, 0, 0}, todo = {NULL, 0, 0};
  I10StrSet in, dead;
  memset(&in, 0, sizeof in);
  memset(&dead, 0, sizeof dead);
  for (int i = 0; i < nf; i++) {
    i10_push(&todo, fs[i]);
  }
  while (todo.n > 0) {
    const I10Form *f = (const I10Form *)todo.v[--todo.n];
    if (f->kind == I10F_LIT) {
      if (!i10_ss_has(&in, tv_smt_key(f->lit))) {
        i10_ss_add(&in, tv_smt_key(f->lit));
        i10_push(&lits, f->lit);
      }
    } else if (f->kind == I10F_AND) {
      for (int i = 0; i < f->n; i++) {
        i10_push(&todo, f->k[i]);
      }
    } else if (f->n > 0) {
      i10_push(&ors, (void *)f);
    }
  }
  for (int changed = 1; changed && !tv_spent();) {
    changed = 0;
    TvBounds b;
    tv_bounds(&b, &lits);
    if (b.contra) {
      tv_smt_lemma((I10Lit **)lits.v, lits.n, NULL);
      CdclLit *c = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(lits.n + 1));
      for (int i = 0; i < lits.n; i++) {
        const I10Lit *l = (const I10Lit *)lits.v[i];
        c[i] = cdcl_lit(tv_smt_var(t, l), !l->neg);
      }
      cdcl_add_clause(t->s, c, (u32)lits.n);
      return;
    }
    for (int i = 0; i < ors.n; i++) {
      const I10Form *o = (const I10Form *)ors.v[i];
      const I10Form *last = NULL;
      int live = 0;
      for (int j = 0; j < o->n; j++) {
        const I10Form *k = o->k[j];
        if (!tv_dead(&b, k)) {
          live++;
          last = k;
          continue;
        }
        const char *key = tv_smt_key(k->lit);
        if (!i10_ss_has(&dead, key)) {
          i10_ss_add(&dead, key);
          tv_smt_lemma((I10Lit **)lits.v, lits.n, k->lit);
          CdclLit u = cdcl_lit(tv_smt_var(t, k->lit), !k->lit->neg);
          cdcl_add_clause(t->s, &u, 1);
        }
      }
      if (live == 1 && last->kind == I10F_LIT && !i10_ss_has(&in, tv_smt_key(last->lit))) {
        i10_ss_add(&in, tv_smt_key(last->lit));
        i10_push(&lits, last->lit);
        changed = 1;
      }
    }
  }
}

static int tv_smt_true(TvSmt *t, const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT:
      return (t->s->model[tv_smt_var(t, f->lit)] == 1) != f->lit->neg;
    case I10F_AND:
      for (int i = 0; i < f->n; i++) {
        if (!tv_smt_true(t, f->k[i])) {
          return 0;
        }
      }
      return 1;
    default:
      for (int i = 0; i < f->n; i++) {
        if (tv_smt_true(t, f->k[i])) {
          return 1;
        }
      }
      return 0;
  }
}

// The decision level of a literal's atom in the model; a connective's
// after every literal's.
static u32 tv_smt_level(TvSmt *t, const I10Form *f) {
  return (f->kind == I10F_LIT) ? t->s->level[tv_smt_var(t, f->lit)] : t->s->nlevels + 1u;
}

// The literals that make f true in the model, into ls, an atom once: of a
// disjunction the disjunct whose literal ls has already, else the true one
// of the lowest level.
static void tv_smt_just(TvSmt *t, const I10Form *f, I10Vec *ls, char *in) {
  if (f->kind == I10F_LIT) {
    u32 v = tv_smt_var(t, f->lit);
    if (!in[v]) {
      in[v] = 1;
      i10_push(ls, f->lit);
    }
    return;
  }
  if (f->kind == I10F_AND) {
    for (int i = 0; i < f->n; i++) {
      tv_smt_just(t, f->k[i], ls, in);
    }
    return;
  }
  int pick = -1;
  u32 best = 0;
  for (int i = 0; i < f->n; i++) {
    const I10Form *k = f->k[i];
    if (!tv_smt_true(t, k)) {
      continue;
    }
    if (k->kind == I10F_LIT && in[tv_smt_var(t, k->lit)]) {
      return;
    }
    u32 lv = tv_smt_level(t, k);
    if (pick < 0 || lv < best) {
      pick = i;
      best = lv;
    }
  }
  tv_smt_just(t, f->k[pick], ls, in);
}

// tv_leaf on the literals ls and the equations x = c their integer bounds
// imply (c <= x <= c), with fresh tables and elimination count.
static int tv_smt_leaf(I10Lit **ls, int n) {
  tv_tables();
  g_tv_lps = 0;
  I10Vec v = {NULL, 0, 0};
  for (int i = 0; i < n; i++) {
    i10_push(&v, ls[i]);
  }
  TvBounds b;
  tv_bounds(&b, &v);
  if (b.contra) {
    return 1;
  }
  for (int i = 0; i < b.n; i++) {
    if (b.has[i] == 3 && b.lo[i] == b.hi[i]) {
      TaNum c = tn_num(TA_INT, b.lo[i]);
      i10_push(&v, i10_lit(0, i10_atom(1, (I10Term *)b.atom[i], ta_num_term(&c))));
    }
  }
  return tv_leaf((I10Lit **)v.v, v.n);
}

// The equation x = c that the bounds c <= x <= c of atom i of b give, from
// the literals ls, as an item: an EQN over an equation literal that gives
// both, else over the antisymmetry of x - c >= 0 and c - x >= 0, each its
// literal (cut when strict) rounded by x's coefficient; -1 when there is
// none.
static int tv_cert_bound(const TvBounds *b, int i, I10Lit **ls, I10Term *c) {
  int y[2];
  for (int side = 0; side < 2; side++) {
    int lit = b->from[i][side], rel;
    TnPoly *d = tv_int_rel(ls[lit], &rel);
    if (d == NULL || d->n == 0 || d->m[0]->n != 1) {
      return -1;
    }
    long long a = d->m[0]->c.n, one = 1;
    int it = tv_cert_src(lit);
    if (rel == TV_EQ) {
      return tv_cert_eqn(it, (a > 0) ? 1 : -1, (a > 0) ? a : -a, (I10Term *)b->atom[i], c);
    }
    if (rel == TV_GT) {
      TvComb k = {1, &it, &one, 1};
      it = tv_item(TV_I_CUT, 0, 0, 0, 1, &k);
    }
    if (a != 1 && a != -1) {
      TvComb k = {1, &it, &one, (a > 0) ? a : -a};
      it = tv_item(TV_I_ROUND, 0, 0, 0, 1, &k);
    }
    y[side] = it;
  }
  return tv_cert_eqn(tv_item(TV_I_ANTI, y[0], y[1], 0, 1, NULL), 1, 1, (I10Term *)b->atom[i], c);
}

// One refutation of ls by tv_leaf with its steps recorded; with derive, as
// tv_smt_leaf and the wide pass refute (the equations integer bounds imply
// added, and eliminations), the leaf's literals derived from the lemma's.
static TvCert *tv_certify_pass(I10Lit **ls, int n, int derive) {
  TvCert *c = (TvCert *)i10_alloc(sizeof(TvCert));
  c->identity = c->pair[0] = c->pair[1] = -1;
  g_tv_wide = derive;
  g_tv_cert = c;
  tv_tables();
  g_tv_lps = 0;
  tv_start();
  int r;
  if (!derive) {
    r = tv_leaf(ls, n);
  } else {
    I10Vec v = {NULL, 0, 0};
    c->src = (int *)i10_alloc(sizeof(int) * (size_t)(n + TV_ATOMS + 1));
    c->plit = (I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(n + TV_ATOMS + 1));
    for (int i = 0; i < n; i++) {
      i10_push(&v, ls[i]);
      c->src[i] = -1;
      c->plit[i] = ls[i];
    }
    TvBounds b;
    tv_bounds(&b, &v);
    for (int i = 0; i < b.n; i++) {
      if (b.has[i] == 3 && b.lo[i] == b.hi[i]) {
        TaNum k = tn_num(TA_INT, b.lo[i]);
        I10Term *t = ta_num_term(&k);
        int e = tv_cert_bound(&b, i, ls, t);
        if (e >= 0) {
          c->src[v.n] = e;
          c->plit[v.n] = (I10Lit *)((TvItem *)c->items.v[e])->lit;
          i10_push(&v, c->plit[v.n]);
        }
      }
    }
    r = tv_leaf((I10Lit **)v.v, v.n);
  }
  g_tv_cert = NULL;
  return (r && !c->fail) ? c : NULL;
}

// The refutation of the literals ls by tv_leaf, case by case, or NULL when
// it finds none: without the equations integer bounds imply and the wide
// pass's eliminations when it can, else with them.
static TvCert *tv_certify(I10Lit **ls, int n) {
  int wide = g_tv_wide;
  TvCert *c = tv_certify_pass(ls, n, 0);
  if (c == NULL) {
    c = tv_certify_pass(ls, n, 1);
  }
  g_tv_wide = wide;
  return c;
}

static u32 tv_smt_lit_level(TvSmt *t, const I10Lit *l) {
  return t->s->level[tv_smt_var(t, l)];
}

// The size of a refuted prefix of the literals ls once sorted by level: the
// literals of level 0, then about twice as many each time, a level whole,
// as the solver's partial assignments would be checked; 0 when not even
// all of them are refuted.
static int tv_smt_check(TvSmt *t, I10Lit **ls, int n) {
  for (int i = 1; i < n; i++) {
    for (int j = i; j > 0 && tv_smt_lit_level(t, ls[j - 1]) > tv_smt_lit_level(t, ls[j]); j--) {
      I10Lit *x = ls[j];
      ls[j] = ls[j - 1];
      ls[j - 1] = x;
    }
  }
  for (int e = 0; e < n;) {
    int k = (e == 0) ? 1 : (2 * e < n) ? 2 * e : n;
    u32 lv = tv_smt_lit_level(t, ls[k - 1]);
    while (k < n && tv_smt_lit_level(t, ls[k]) == lv) {
      k++;
    }
    if (tv_smt_leaf(ls, k)) {
      return k;
    }
    e = k;
  }
  return 0;
}

// A subset of the refuted literals ls that tv_leaf still refutes, in their
// order at the front of ls: runs of them dropped while the rest stay
// refuted, halving the run down to one literal.  Returns its size.
static int tv_core(I10Lit **ls, int n) {
  I10Lit **rest = (I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(n + 1));
  for (int run = (n + 1) / 2; run >= 1; run = (run == 1) ? 0 : (run + 1) / 2) {
    for (int i = 0; i < n && n > 1 && !tv_spent();) {
      int e = (i + run < n) ? i + run : n, m = 0;
      for (int j = 0; j < n; j++) {
        if (j < i || j >= e) {
          rest[m++] = ls[j];
        }
      }
      if (tv_smt_leaf(rest, m)) {
        memcpy(ls, rest, sizeof(I10Lit *) * (size_t)m);
        n = m;
      } else {
        i = e;
      }
    }
  }
  return n;
}

static int tv_smt_poll(void *arg) {
  (void)arg;
  return tv_spent();
}

// The formulas fs (in negation normal form) are contradictory together, by
// CDCL(T): the SAT solver picks a model of their propositional skeleton,
// the literals that make the formulas true in it are refuted as one case
// (tv_leaf), and the negation of a core of them is learned, until the
// skeleton has no model left.
static int tv_smt(void) {
  TvSmt t;
  memset(&t, 0, sizeof t);
  t.s = cdcl_new();
  t.s->poll = tv_smt_poll;
  for (int i = 0; i < g_tv_fs.n; i++) {
    tv_smt_assert(&t, (const I10Form *)g_tv_fs.v[i]);
  }
  tv_smt_bounds(&t, (I10Form *const *)g_tv_fs.v, g_tv_fs.n);
  int res = 0;
  while (!tv_spent() && ++g_tv_leaves <= TV_LEAVES) {
    int r = cdcl_solve(t.s, NULL, 0, 0);
    if (r <= 0) {
      res = (r == 0);
      break;
    }
    I10Vec ls = {NULL, 0, 0};
    char *in = (char *)i10_alloc((size_t)t.s->nvars + 1);
    memset(in, 0, (size_t)t.s->nvars + 1);
    for (int i = 0; i < g_tv_fs.n; i++) {
      tv_smt_just(&t, (const I10Form *)g_tv_fs.v[i], &ls, in);
    }
    int n = tv_smt_check(&t, (I10Lit **)ls.v, ls.n);
    if (n == 0) {
      break;
    }
    n = tv_core((I10Lit **)ls.v, n);
    tv_smt_lemma((I10Lit **)ls.v, n, NULL);
    CdclLit *c = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(n + 1));
    for (int i = 0; i < n; i++) {
      const I10Lit *l = (const I10Lit *)ls.v[i];
      c[i] = cdcl_lit(tv_smt_var(&t, l), !l->neg);
    }
    cdcl_add_clause(t.s, c, (u32)n);
  }
  cdcl_free(t.s);
  return res;
}

// The subterms of t with an uninterpreted head that hold all of vs.
// Whether every variable of vs occurs in t.
static int tv_holds_vars(const I10Term *t, I10VSet vs) {
  for (int v = 0; v < vs.n; v++) {
    if (!tn_occurs(t, vs.v[v])) {
      return 0;
    }
  }
  return 1;
}

// Whether the variable x occurs in one of the literals ls.
static int tv_lits_hold(I10Lit *const *ls, int n, const I10Name *x) {
  for (int j = 0; j < n; j++) {
    if (tn_occurs(ls[j]->a->l, x) || (ls[j]->a->eq && tn_occurs(ls[j]->a->r, x))) {
      return 1;
    }
  }
  return 0;
}

static void tv_pats(TvFact *f, I10Term *t) {
  if (t->var != NULL) {
    return;
  }
  if (t->fun->name->base[0] != '\x01' && t->fun->name->base[0] != '\x02' && tv_holds_vars(t, f->vs)) {
    i10_push(&f->pats, t);
    return;
  }
  for (int i = 0; i < t->nargs; i++) {
    tv_pats(f, t->args[i]);
  }
}

// The subterms of t with an uninterpreted head that hold some of vs and
// are no pattern already.
static void tv_parts(TvFact *f, I10Term *t) {
  if (t->var != NULL) {
    return;
  }
  if (t->fun->name->base[0] != '\x01' && t->fun->name->base[0] != '\x02') {
    int some = 0;
    for (int v = 0; v < f->vs.n && !some; v++) {
      some = tn_occurs(t, f->vs.v[v]);
    }
    for (int j = 0; j < f->pats.n && some; j++) {
      some = f->pats.v[j] != t;
    }
    if (some) {
      i10_push(&f->part, t);
    }
  }
  for (int i = 0; i < t->nargs; i++) {
    tv_parts(f, t->args[i]);
  }
}

// A Skolem term for the existential variable v: a fresh symbol of v's sort
// over the universal variables in scope, declared so its sort is known.
static I10Term *tv_skolem(const I10Name *v) {
  int n = g_tv_scope.n;
  TeSym *y = (TeSym *)i10_alloc(sizeof(TeSym));
  y->name = te_fresh(i10_fmt("sK%d", g_tv_nsk++));
  y->nargs = n;
  y->args = (const char **)i10_alloc(sizeof(char *) * (size_t)(n > 0 ? n : 1));
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(n + 1));
  for (int i = 0; i < n; i++) {
    y->args[i] = te_var_sort(g_tv_scope.v[i]);
    a[i] = i10_var_term(g_tv_scope.v[i]);
  }
  y->res = te_var_sort(v);
  te_sym_put(y);
  i10_push(&g_tv_sk, (void *)y->name);
  return i10_app(i10_symbol(y->name, n, 0), a, n);
}

// The clauses of f when pos, else of ~f, into out (each an I10Vec of
// I10Lit *), the variables of its universal quantifiers into vs: 0 when f
// has an existential quantifier (unless g_tv_skolem, which replaces its
// variables by Skolem terms) or the clauses pass TV_CNF.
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
    default: {
      if ((f->kind == I10F_ALL) != pos) {
        if (!g_tv_skolem) {
          return 0;
        }
        I10Form *b = f->k[0];
        for (int i = 0; i < f->vs.n; i++) {
          b = tf_sub_form(b, f->vs.v[i], tv_skolem(f->vs.v[i]));
        }
        return tv_cnf(b, pos, vs, out);
      }
      *vs = i10_vs_union(*vs, f->vs);
      I10VSet outer = g_tv_scope;
      g_tv_scope = i10_vs_union(g_tv_scope, f->vs);
      int r = tv_cnf(f->k[0], pos, vs, out);
      g_tv_scope = outer;
      return r;
    }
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

static int g_tv_base_facts;

static void tv_add_fact_form(const I10Form *form, const char *tag) {
  I10VSet vs = i10_vs_empty();
  I10Vec cs = {NULL, 0, 0};
  int wide = 0, sk0 = g_tv_sk.n;
  if (!tv_cnf(form, 1, &vs, &cs)) {
    vs = i10_vs_empty();
    memset(&cs, 0, sizeof cs);
    g_tv_skolem = 1;
    g_tv_scope = i10_vs_empty();
    sk0 = g_tv_sk.n;
    wide = tv_cnf(form, 1, &vs, &cs);
    g_tv_skolem = 0;
    if (!wide) {
      return;
    }
  }
  for (int c = 0; c < cs.n; c++) {
    const I10Vec *cl = (const I10Vec *)cs.v[c];
    if (cl->n > TV_CLAUSE) {
      continue;
    }
    TvFact *t = (TvFact *)i10_alloc(sizeof(TvFact));
    t->tag = tag;
    t->wide = wide;
    t->sk0 = sk0;
    t->sk1 = g_tv_sk.n;
    t->n = cl->n;
    t->lits = (I10Lit **)cl->v;
    // The variables of vs that occur in the clause.
    int keep = 0;
    for (int v = 0; v < vs.n; v++) {
      keep += tv_lits_hold(t->lits, t->n, vs.v[v]);
    }
    t->vs = vs;
    if (keep < vs.n) {
      t->vs.v = (I10Name **)i10_alloc(sizeof(I10Name *) * (size_t)(keep + 1));
      t->vs.n = 0;
      for (int v = 0; v < vs.n; v++) {
        if (tv_lits_hold(t->lits, t->n, vs.v[v])) {
          t->vs.v[t->vs.n++] = vs.v[v];
        }
      }
    }
    for (int j = 0; j < cl->n; j++) {
      tv_pats(t, t->lits[j]->a->l);
      if (t->lits[j]->a->eq) {
        tv_pats(t, t->lits[j]->a->r);
      }
    }
    for (int j = 0; j < cl->n; j++) {
      tv_parts(t, t->lits[j]->a->l);
      if (t->lits[j]->a->eq) {
        tv_parts(t, t->lits[j]->a->r);
      }
    }
    if (t->pats.n > 0 || t->part.n > 0) {
      i10_push(&g_tv_facts, t);
    }
  }
}

// Lift closed top-level universal hypotheses of the negated conjecture into
// g_tv_facts (tag = NULL) so E-matching instantiates them (e.g. ARI181_1).
static void tv_lift_conj_facts(const I10Form *f, int pos) {
  if (f == NULL) {
    return;
  }
  switch (f->kind) {
    case I10F_NOT:
      tv_lift_conj_facts(f->k[0], !pos);
      break;
    case I10F_AND:
      if (pos) {
        for (int i = 0; i < f->n; i++) {
          tv_lift_conj_facts(f->k[i], 1);
        }
      }
      break;
    case I10F_OR:
      if (!pos) {
        for (int i = 0; i < f->n; i++) {
          tv_lift_conj_facts(f->k[i], 0);
        }
      }
      break;
    case I10F_CONN:
      tv_lift_conj_facts(i10_connective(f->conn, f->k[0], f->k[1]), pos);
      break;
    case I10F_ALL:
    case I10F_EX:
      if ((f->kind == I10F_ALL) == pos && i10_free(f).n == 0) {
        tv_add_fact_form(pos ? f : i10_nt((I10Form *)f), NULL);
      }
      break;
    default:
      break;
  }
}

// Forget the passes' state.  It lives in the i10 arena, so whoever frees the
// arena (i10_reset) calls this too: the witness proof (tc_witness_proof)
// reads g_tv_sk before tv_setup runs, and must not follow an earlier
// problem's freed Skolem names.
static void tv_reset(void) {
  g_tv_sk = (I10Vec){0};
  g_tv_skolem = 0;
  g_tv_nsk = 0;
  g_tv_scope = (I10VSet){0};
  g_tv_unfold = (I10Vec){0};
  g_tv_false = NULL;
  g_tv_cert = NULL;
  g_tv_used = (I10StrMap){0};
  g_tv_usedv = (I10Vec){0};
  g_tv_akey = (I10StrMap){0};
  g_tv_natoms = 0;
  g_tv_mkey = (I10StrMap){0};
  g_tv_nmono = 0;
  memset(&g_tv_defs, 0, sizeof g_tv_defs);
  memset(&g_tv_defv, 0, sizeof g_tv_defv);
  memset(&g_tv_facts, 0, sizeof g_tv_facts);
  memset(&g_tv_ground, 0, sizeof g_tv_ground);
  memset(&g_tv_hyp, 0, sizeof g_tv_hyp);
  memset(&g_tv_fs, 0, sizeof g_tv_fs);
  memset(&g_tv_fprov, 0, sizeof g_tv_fprov);
  memset(&g_tv_lemma, 0, sizeof g_tv_lemma);
  memset(&g_tv_upool, 0, sizeof g_tv_upool);
}

// The definitions, and the other clauses, of the input's axioms; a ground
// clause is read when a conjecture has one of its uninterpreted subterms.
static void tv_setup(void) {
  tv_reset();
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    if (in->conj || ta_const(in->f) || tv_def(in)) {
      continue;
    }
    tv_add_fact_form(in->f, in->tag);
  }
  g_tv_base_facts = g_tv_facts.n;
}

// The subterms of t not yet in seen, into terms; in the wide pass its
// variables too, the constants of the negated conjecture a variable may range
// over.
static void tv_subterms(const I10Term *t, I10Vec *terms, I10StrSet *seen) {
  if (t->var != NULL && !g_tv_wide) {
    return;
  }
  for (int i = 0; t->var == NULL && i < t->nargs; i++) {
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

static int *g_tv_nemit;   // instances emitted per fact

// The instance of fact k under bind, in negation normal form and without
// its false literals, into out unless done holds it: 0 when it is false.
static int tv_emit(int k, I10Term **bind, I10StrSet *done, I10Vec *out) {
  const TvFact *f = (const TvFact *)g_tv_facts.v[k];
  const char *key = i10_fmt("%d", k);
  for (int v = 0; v < f->vs.n; v++) {
    key = i10_fmt("%s,%s", key, tn_key(bind[v]));
  }
  if (i10_ss_has(done, key) || out->n >= TV_INST || (g_tv_wide && g_tv_nemit[k] >= TV_INST / 4)) {
    return 1;
  }
  i10_ss_add(done, key);
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  int n = 0;
  memset(&g_tv_unfold, 0, sizeof g_tv_unfold);
  for (int c = 0; c < f->n; c++) {
    I10Term *l = f->lits[c]->a->l, *r = f->lits[c]->a->r;
    for (int v = 0; v < f->vs.n; v++) {
      l = tf_sub_term(l, f->vs.v[v], bind[v]);
      r = (r != NULL) ? tf_sub_term(r, f->vs.v[v], bind[v]) : NULL;
    }
    I10Form *g = tn_lit(i10_flit(i10_lit(f->lits[c]->neg, i10_atom(f->lits[c]->a->eq, l, r))));
    if (i10_is_true(g)) {
      return 1;
    }
    if (!i10_is_false(g)) {
      ks[n++] = tv_nnf(g, 1, 0, NULL);
    }
  }
  tv_use(f->tag);
  TvProv *pv = (TvProv *)i10_alloc(sizeof(TvProv));
  pv->kind = TV_P_INST;
  pv->k = k;
  pv->bind = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
  memcpy(pv->bind, bind, sizeof(I10Term *) * (size_t)f->vs.n);
  pv->defs = g_tv_unfold;
  if (n == 0) {
    g_tv_false = pv;
    return 0;
  }
  i10_push(out, (n == 1) ? ks[0] : i10_flist(I10F_OR, ks, n));
  i10_push(&g_tv_fprov, pv);
  g_tv_nemit[k]++;
  return 1;
}

// The wide pass: the binding of fact k completed, a variable at a time, by
// another of its patterns matched on the terms, by one of its literals
// matched on a literal of the negated conjecture of the other sign, or, when
// neither binds it, by each of the TV_ENUM smallest terms of its sort; every
// complete binding emitted.  0 when an instance is false.
static int tv_complete(int k, I10Term **bind, const I10Vec *terms, I10StrSet *done,
                       I10Vec *out, int depth) {
  const TvFact *f = (const TvFact *)g_tv_facts.v[k];
  int u = 0;
  while (u < f->vs.n && bind[u] != NULL) {
    u++;
  }
  if (u == f->vs.n) {
    return tv_emit(k, bind, done, out);
  }
  if (depth >= 3 || out->n >= TV_INST || ++g_tv_tries > TV_TRIES || tv_spent()) {
    return 1;
  }
  I10Term **b = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
  for (int j = 0; j < f->pats.n + f->part.n; j++) {
    const I10Term *q = (const I10Term *)((j < f->pats.n) ? f->pats.v[j] : f->part.v[j - f->pats.n]);
    if (!tn_occurs(q, f->vs.v[u])) {
      continue;
    }
    for (int i = 0; i < terms->n && g_tv_tries <= TV_TRIES; i++) {
      TvMatch m = {f->vs, b, {NULL}, {NULL}, 0};
      memcpy(b, bind, sizeof(I10Term *) * (size_t)f->vs.n);
      g_tv_tries++;
      if (tv_match_mod(q, (const I10Term *)terms->v[i], &m) && tv_solve_deferred(&m) &&
          b[u] != NULL) {
        if (!tv_complete(k, b, terms, done, out, depth + 1)) {
          return 0;
        }
        b = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
      }
    }
  }
  for (int c = 0; c < f->n; c++) {
    const I10Lit *l = f->lits[c];
    int has = tn_occurs(l->a->l, f->vs.v[u]) || (l->a->r != NULL && tn_occurs(l->a->r, f->vs.v[u]));
    for (int g = 0; has && g < g_tv_ground.n; g++) {
      const I10Lit *h = (const I10Lit *)g_tv_ground.v[g];
      if (h->neg == l->neg || h->a->eq != l->a->eq) {
        continue;
      }
      for (int swap = 0; swap < (l->a->eq ? 2 : 1); swap++) {
        TvMatch m = {f->vs, b, {NULL}, {NULL}, 0};
        memcpy(b, bind, sizeof(I10Term *) * (size_t)f->vs.n);
        g_tv_tries++;
        const I10Term *hl = swap ? h->a->r : h->a->l, *hr = swap ? h->a->l : h->a->r;
        if (tv_match_mod(l->a->l, hl, &m) && (!l->a->eq || tv_match_mod(l->a->r, hr, &m)) &&
            tv_solve_deferred(&m) && b[u] != NULL) {
            if (!tv_complete(k, b, terms, done, out, depth + 1)) {
            return 0;
          }
          b = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
        }
      }
    }
  }
  const char *sort = te_var_sort(f->vs.v[u]);
  const I10Term *pick[TV_ENUM];
  int np = 0, nnum = 0;
  for (int s = 0; s < TA_NSORTS; s++) {
    for (int c = 0; c < 2 && strcmp(sort, k_ta_sort[s]) == 0; c++) {
      TaNum x = tn_num(s, c);
      pick[np++] = ta_num_term(&x);
      nnum = np;
    }
  }
  for (int i = 0; i < terms->n; i++) {
    const I10Term *t = (const I10Term *)terms->v[i];
    int dup = 0;
    for (int j = 0; j < nnum; j++) {
      dup |= strcmp(tn_key(t), tn_key(pick[j])) == 0;
    }
    if (dup || strcmp(tv_sort_of(t), sort) != 0) {
      continue;
    }
    int at = np;
    while (at > 0 && tv_size(pick[at - 1]) > tv_size(t)) {
      at--;
    }
    if (at < TV_ENUM) {
      for (int j = (np < TV_ENUM) ? np : TV_ENUM - 1; j > at; j--) {
        pick[j] = pick[j - 1];
      }
      pick[at] = t;
      np += np < TV_ENUM;
    }
  }
  for (int i = 0; i < np; i++) {
    memcpy(b, bind, sizeof(I10Term *) * (size_t)f->vs.n);
    b[u] = (I10Term *)pick[i];
    if (!tv_complete(k, b, terms, done, out, depth + 1)) {
      return 0;
    }
    b = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
  }
  return 1;
}

// The instances of the clauses on the terms from the index from on, in
// negation normal form and without their false literals, into out: 0 when
// one is false.  The first pass matches the patterns that hold every
// variable of a clause, syntactically; the wide pass matches modulo
// arithmetic, and the partial patterns too, completing what they bind.
static int tv_instances(const I10Vec *terms, int from, I10StrSet *done, I10Vec *out, int ground) {
  for (int i = from; i < terms->n && !(g_tv_wide && tv_spent()); i++) {
    const I10Term *t = (const I10Term *)terms->v[i];
    for (int k = 0; k < g_tv_facts.n; k++) {
      const TvFact *f = (const TvFact *)g_tv_facts.v[k];
      int np = (ground && f->vs.n > 0) ? 0 : g_tv_wide ? f->pats.n + f->part.n : f->wide ? 0 : f->pats.n;
      for (int j = 0; j < np; j++) {
        const I10Term *q = (const I10Term *)((j < f->pats.n) ? f->pats.v[j] : f->part.v[j - f->pats.n]);
        I10Term **bind = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
        if (!g_tv_wide) {
          if (tv_match(q, t, f->vs, bind) && !tv_emit(k, bind, done, out)) {
            return 0;
          }
          continue;
        }
        TvMatch m = {f->vs, bind, {NULL}, {NULL}, 0};
        if (tv_match_mod(q, t, &m) && tv_solve_deferred(&m) &&
            !tv_complete(k, bind, terms, done, out, 0)) {
          return 0;
        }
      }
    }
  }
  return 1;
}

// Does the literal hold every variable of fact f?
static int tv_holds_all(const TvFact *f, const I10Lit *l) {
  for (int v = 0; v < f->vs.n; v++) {
    if (!tn_occurs(l->a->l, f->vs.v[v]) && (l->a->r == NULL || !tn_occurs(l->a->r, f->vs.v[v]))) {
      return 0;
    }
  }
  return 1;
}

// The wide pass: the instances of the Skolemized clauses one of whose
// literals, holding every variable of its clause, matches a literal of the
// negated conjecture of the other sign.  0 when one is false.  Seeding every
// clause spends the time cap on instances the patterns would not need.
static int tv_seed(const I10Vec *terms, I10StrSet *done, I10Vec *out) {
  for (int k = 0; k < g_tv_facts.n && !tv_spent(); k++) {
    const TvFact *f = (const TvFact *)g_tv_facts.v[k];
    for (int c = 0; c < f->n && f->wide; c++) {
      const I10Lit *l = f->lits[c];
      for (int g = 0; tv_holds_all(f, l) && g < g_tv_ground.n; g++) {
        const I10Lit *h = (const I10Lit *)g_tv_ground.v[g];
        if (h->neg == l->neg || h->a->eq != l->a->eq) {
          continue;
        }
        for (int swap = 0; swap < (l->a->eq ? 2 : 1); swap++) {
          I10Term **bind = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->vs.n + 1));
          TvMatch m = {f->vs, bind, {NULL}, {NULL}, 0};
          const I10Term *hl = swap ? h->a->r : h->a->l, *hr = swap ? h->a->l : h->a->r;
          if (tv_match_mod(l->a->l, hl, &m) && (!l->a->eq || tv_match_mod(l->a->r, hr, &m)) &&
              tv_solve_deferred(&m) && !tv_complete(k, bind, terms, done, out, 0)) {
            return 0;
          }
        }
      }
    }
  }
  return 1;
}

// The literals of the conjunction f, into g_tv_ground, and the differences
// of its arithmetic equations into g_tv_hyp.
static void tv_ground_lits(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    int s = a->eq ? tn_sort(a->l) : -1;
    i10_push(&g_tv_ground, f->lit);
    if (!f->lit->neg && s >= 0) {
      g_tn_fail = 0;
      TnPoly *d = tn_add(tn_poly(a->l, s), tn_scale(tn_poly(a->r, s), tn_num(s, -1)));
      if (!g_tn_fail && d->n > 0) {
        i10_push(&g_tv_hyp, d);
      }
    }
  } else if (f->kind == I10F_AND) {
    for (int i = 0; i < f->n; i++) {
      tv_ground_lits(f->k[i]);
    }
  }
}

// One pass of the decision on f (g_tv_wide picks which).
static int tv_pass(I10Form *f) {
  memset(&g_tv_used, 0, sizeof g_tv_used);
  memset(&g_tv_usedv, 0, sizeof g_tv_usedv);
  memset(&g_tv_ground, 0, sizeof g_tv_ground);
  memset(&g_tv_hyp, 0, sizeof g_tv_hyp);
  g_tv_leaves = 0;
  g_tv_lps = 0;
  g_tv_tries = 0;
  g_tv_facts.n = g_tv_base_facts;
  tv_lift_conj_facts(f, 0);
  g_tv_nemit = (int *)i10_alloc(sizeof(int) * (size_t)(g_tv_facts.n + 1));
  memset(g_tv_nemit, 0, sizeof(int) * (size_t)(g_tv_facts.n + 1));
  tv_tables();
  tv_start();
  memset(&g_tv_fs, 0, sizeof g_tv_fs);
  memset(&g_tv_fprov, 0, sizeof g_tv_fprov);
  memset(&g_tv_lemma, 0, sizeof g_tv_lemma);
  g_tv_false = NULL;
  I10Vec terms = {NULL, 0, 0};
  I10StrSet seen, done;
  memset(&seen, 0, sizeof seen);
  memset(&done, 0, sizeof done);
  TvProv *conj = (TvProv *)i10_alloc(sizeof(TvProv));
  memset(conj, 0, sizeof *conj);
  memset(&g_tv_unfold, 0, sizeof g_tv_unfold);
  I10Vec triggers = {NULL, 0, 0};
  g_tv_keep_univ = 1;
  g_tv_under_univ = 0;
  I10Form *nf = tv_nnf(f, 0, 0, g_tv_wide ? &triggers : NULL);
  g_tv_keep_univ = 0;
  I10VSet   bound = i10_vs_empty();
  I10StrSet useen;
  memset(&useen, 0, sizeof useen);
  memset(&g_tv_upool, 0, sizeof g_tv_upool);
  tv_upool_bound(nf, &bound);
  tv_upool_form(nf, bound, &useen, &g_tv_upool);
  g_tv_ubudget = TV_UTOTAL;
  I10Form *uf = tv_univ(nf);
  conj->pre = (uf != nf) ? nf : NULL;
  i10_push(&g_tv_fs, uf);
  i10_push(&g_tv_fprov, conj);
  conj->defs = g_tv_unfold;
  tv_ground_lits((const I10Form *)g_tv_fs.v[0]);
  for (int i = 0; i < triggers.n; i++) {
    tv_subterms((const I10Term *)triggers.v[i], &terms, &seen);
  }
  int r = 1;
  if (i10_is_false(f)) {
    for (int k = 0; k < g_tv_facts.n && r; k++) {
      const TvFact *tf = (const TvFact *)g_tv_facts.v[k];
      if (tf->vs.n == 0) {
        r = tv_emit(k, NULL, &done, &g_tv_fs);
      }
    }
  }
  // The ground clauses that share a term with the formulas join first, in
  // rounds of their own, since joining one instantiates nothing.
  for (int round = 0, from = 0, upto = 0; round < TV_GROUND && r && upto < g_tv_fs.n; round++) {
    for (int i = upto; i < g_tv_fs.n; i++) {
      tv_form_terms((const I10Form *)g_tv_fs.v[i], &terms, &seen);
    }
    upto = g_tv_fs.n;
    r = tv_instances(&terms, from, &done, &g_tv_fs, 1);
    from = terms.n;
  }
  for (int round = 0, from = 0, upto = 0; round < 2 && r; round++) {
    for (int i = upto; i < g_tv_fs.n; i++) {
      tv_form_terms((const I10Form *)g_tv_fs.v[i], &terms, &seen);
    }
    upto = g_tv_fs.n;
    if (g_tv_wide && round == 0) {
      r = tv_seed(&terms, &done, &g_tv_fs);
    }
    r = r && tv_instances(&terms, from, &done, &g_tv_fs, 0);
    from = terms.n;
  }
  return !r || tv_smt();
}

// f, a closed formula, holds in arithmetic given the definitions and facts:
// the first pass, then when that fails the wide one.
static int tv_valid(I10Form *f) {
  long long counter = g_i10_counter;
  g_tv_wide = 0;
  int r = tv_pass(f);
  if (!r) {
    g_tv_wide = 1;
    r = tv_pass(f);
    g_tv_wide = 0;
  }
  g_i10_counter = counter;
  return r;
}

// The schedule's memo: one hex key a line, of the text and a conjecture
// the decision failed on.
static u64 tv_memo_key(const char *tag) {
  u64 h = g_te_text;
  for (const char *c = tag;; c++) {
    h = (h ^ (u8)*c) * 1099511628211ull;
    if (*c == '\0') {
      return h;
    }
  }
}

static int tv_memo_has(u64 key) {
#ifdef THVM_TPTP_EMBEDDED
  for (int i = 0; i < g_tv_emb_nmemo; i++) {
    if (g_tv_emb_memo[i] == key) {
      return 1;
    }
  }
  return 0;
#else
  const char *path = getenv("FINDPROOF_TV_MEMO");
  FILE *fp = (path != NULL && path[0] != '\0') ? fopen(path, "r") : NULL;
  if (fp == NULL) {
    return 0;
  }
  unsigned long long k;
  int hit = 0;
  while (!hit && fscanf(fp, "%llx", &k) == 1) {
    hit = (k == key);
  }
  fclose(fp);
  return hit;
#endif
}

// One write of one line on an O_APPEND descriptor, so concurrent slices
// never interleave.
static void tv_memo_put(u64 key) {
#ifdef THVM_TPTP_EMBEDDED
  if (g_tv_emb_nmemo < (int)(sizeof g_tv_emb_memo / sizeof g_tv_emb_memo[0])) {
    g_tv_emb_memo[g_tv_emb_nmemo++] = key;
  }
#else
  const char *path = getenv("FINDPROOF_TV_MEMO");
  int fd = (path != NULL && path[0] != '\0') ? open(path, O_WRONLY | O_APPEND | O_CREAT, 0600) : -1;
  if (fd < 0) {
    return;
  }
  char line[24];
  int n = snprintf(line, sizeof line, "%016llx\n", (unsigned long long)key);
  ssize_t w = write(fd, line, (size_t)n);
  (void)w;
  close(fd);
#endif
}

// The decision on the conjecture in, unless the memo has it.
static int tv_decide(I10Input *in) {
  if (strcmp(in->role, "conjecture") != 0 || ta_const(in->f)) {
    return 0;
  }
  u64 key = tv_memo_key(in->tag);
  if (tv_memo_has(key)) {
    return 0;
  }
  if (tv_valid(in->f)) {
    return 1;
  }
  tv_memo_put(key);
  return 0;
}

static char *tc_proof(const I10Input *in, const char *src);   // tff_cert.c

// Facts retain the lexer's own tag pointer. Included files may share a label.
static int tv_source_index(const char *tag) {
  int index = -1;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    if (in->tag == tag) {
      if (index >= 0) {
        return -1;
      }
      index = i;
    }
  }
  return index;
}

static const char *tv_input_source(const I10Input *in) {
  const char *by = in->arithmetic_source;
  if (!by) {
    by = prov_intro_at(in->tag, 0);
  }
  return by ? by : i10_fmt("file('%s', %s)", g_cli_probpath, in->tag);
}

static const char *tv_decision_source(const char *deps) {
  for (int i = 0; i < g_tv_usedv.n; i++) {
    int index = tv_source_index(g_tv_usedv.v[i]);
    const char *by = index < 0 ? "unknown" : tv_input_source(g_i10_inputs.v[index]);
    deps = *deps ? i10_fmt("%s, %s", deps, by) : by;
  }
  return i10_fmt("inference(arithmetic_decision, [status(thm)], [%s])", deps);
}

// The conjecture in, normalized when norm: $true when it is valid, and its
// citation; under --proof the decision's refutation is the proof.
static void tv_record(I10Input *in, int norm) {
  const char *src = in->arithmetic_source;   // set where tr_apply changed it
  if (src == NULL) {
    src = i10_fmt("file('%s', %s)", g_cli_probpath, in->tag);
    if (norm) {
      src = i10_fmt("inference(theory_normalization, [status(thm)], [%s])", src);
    }
  }
  if (tv_decide(in)) {
    if (g_cli_want_proof && g_cli_prepass_proof == NULL) {
      g_cli_prepass_proof = tc_proof(in, src);
    }
    src = tv_decision_source(src);
    in->f = i10_ftrue();
    norm = 1;
  }
  if (norm && !prov_intro_at(in->tag, 0)) {
    in->arithmetic_source = src;
  }
}

// Refute an unsatisfiable TFA axiom set (no conjecture record) directly via
// CDCL(T) on the synthetic conjecture $false.
static int tv_refute_axioms(void) {
  if (g_tv_facts.n == 0) {
    return 0;
  }
  u64 key = tv_memo_key("__axioms_unsat__");
  if (tv_memo_has(key)) {
    return 0;
  }
  if (!tv_valid(i10_ffalse())) {
    tv_memo_put(key);
    return 0;
  }
  const char *tag = te_fresh("arith_unsat");
  I10Input *syn = (I10Input *)i10_alloc(sizeof(I10Input));
  memset(syn, 0, sizeof *syn);
  syn->tag = tag;
  syn->arithmetic_source = tv_decision_source("");
  syn->role = "axiom";
  syn->conj = 0;
  syn->f = i10_ffalse();
  i10_push(&g_i10_inputs, syn);
  return 1;
}
