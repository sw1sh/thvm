// Interpreted arithmetic in the clausal engine (TPTP TFA).
//
// The typed front end erases $int, $rat and $real to untyped symbols
// (int_sum, int_less, int_5, ...; docs/ATP/typed_first_order.md) and
// registers here which labels are numerals and which are operations.
// Forward simplification then does what Vampire's InterpretedEvaluation,
// PolynomialEvaluation and GaussianVariableElimination do
// (Inferences/InterpretedEvaluation.cpp, PolynomialEvaluation.cpp,
// GaussianVariableElimination.cpp):
//   * an operation on numerals becomes the numeral of its value (the
//     front end's evaluator), and 0 and 1 fold out of sums and products;
//   * a literal whose sides differ by a constant, as polynomials over
//     their non-arithmetic subterms, is decided, and so is an integer
//     equation whose constant the gcd of its coefficients does not
//     divide; a true literal makes the clause a tautology, a false one
//     is dropped;
//   * X != t | C becomes C[X := s] when the disequation solves to X = s
//     with X nowhere in s (over $int, X's coefficient dividing the rest);
//   * X = t | C, with X nowhere else, becomes C: the erased problem's
//     domain holds the integers or the rationals, so no t equals all X;
//     so does ~(a < X + b) | C, since no b bounds every X (ALASCA's
//     variable elimination).
// Every step holds in the standard models of the three sorts, and in the
// one-domain model the erasure merges them into (each domain countably
// infinite and identified with the others, so each operation applies to
// every element; docs/ATP/typed_first_order.md).

enum { FOL_AR_K_NONE, FOL_AR_K_NUM, FOL_AR_K_OP };

typedef struct {
  u8  kind;
  u8  s;     // the operand sort (a numeral's own sort)
  u8  op;
  u32 num;   // index into g_fol_ar_num
} FolArSym;

static FolArSym  *g_fol_ar_sym      = NULL;
static u32        g_fol_ar_cap      = 0u;
static u32        g_fol_ar_nreg     = 0u;
static FolArNum  *g_fol_ar_num      = NULL;
static u32       *g_fol_ar_num_lab  = NULL;
static u32        g_fol_ar_nnum     = 0u;
static u32        g_fol_ar_numcap   = 0u;
static u32       *g_fol_ar_numht    = NULL;   // slot = numeral index + 1
static u32        g_fol_ar_numht_n  = 0u;
static u32        g_fol_ar_op_lab[FOL_AR_NSORTS][FOL_AR_NOPS];
static FolArHooks g_fol_ar_hooks;
static u8         g_fol_ar_fail     = 0u;

#define FOL_AR_LIM   (((fol_ar_i128)1) << 110)
#define FOL_AR_MONOS 24u
#define FOL_AR_DEG   6u
#define FOL_AR_DEPTH 256u

// The precedence table of the running saturation (fol_arith_order).
#define FOL_AR_PREC_BAND (1u << 20)
static u32 *g_fol_ar_prec     = NULL;
static u32  g_fol_ar_prec_n   = 0u;
static u32  g_fol_ar_prec_num = 0u;   // next numeral precedence, counting up
static u32  g_fol_ar_prec_op  = 0u;   // next operation precedence, counting down

// The tables are persistent scratch (fol_scratch_realloc): a reset clears
// them, since the in-process solver releases its own allocations between
// problems.
fn void fol_arith_reset(void) {
  g_fol_ar_prec   = NULL;
  g_fol_ar_prec_n = 0u;
  if (g_fol_ar_sym != NULL) {
    memset(g_fol_ar_sym, 0, (size_t)g_fol_ar_cap * sizeof *g_fol_ar_sym);
  }
  if (g_fol_ar_numht != NULL) {
    memset(g_fol_ar_numht, 0, (size_t)g_fol_ar_numht_n * sizeof *g_fol_ar_numht);
  }
  g_fol_ar_nreg = 0u;
  g_fol_ar_nnum = 0u;
  memset(g_fol_ar_op_lab, 0, sizeof g_fol_ar_op_lab);
  memset(&g_fol_ar_hooks, 0, sizeof g_fol_ar_hooks);
}

fn u8 fol_arith_on(void) {
  return g_fol_ar_nreg > 0u && g_fol_ar_hooks.value != NULL;
}

fn void fol_arith_set_hooks(const FolArHooks *hooks) {
  g_fol_ar_hooks = *hooks;
}

static FolArSym *fol_ar_slot(u32 lab) {
  if (lab >= g_fol_ar_cap) {
    u32 cap = (g_fol_ar_cap == 0u) ? 1024u : g_fol_ar_cap;
    while (cap <= lab) {
      cap *= 2u;
    }
    FolArSym *ns = (FolArSym *)fol_scratch_realloc(g_fol_ar_sym, (size_t)cap * sizeof *ns);
    if (ns == NULL) {
      return NULL;
    }
    memset(ns + g_fol_ar_cap, 0, (size_t)(cap - g_fol_ar_cap) * sizeof *ns);
    g_fol_ar_sym = ns;
    g_fol_ar_cap = cap;
  }
  return &g_fol_ar_sym[lab];
}

static u32 fol_ar_num_hash(const FolArNum *x) {
  u64 h = (u64)x->s * 0x9E3779B97F4A7C15ull;
  h ^= (u64)x->n + 0x632BE59BD9B4E019ull + (h << 6) + (h >> 2);
  h ^= (u64)(x->n >> 64) + (h << 6) + (h >> 2);
  h ^= (u64)x->d + 0x85EBCA77C2B2AE63ull + (h << 6) + (h >> 2);
  return (u32)(h ^ (h >> 32));
}

static int fol_ar_num_same(const FolArNum *a, const FolArNum *b) {
  return a->s == b->s && a->n == b->n && a->d == b->d;
}

// The label of numeral x, or 0 when no label holds it.
static u32 fol_ar_num_find(const FolArNum *x) {
  if (g_fol_ar_numht_n == 0u) {
    return 0u;
  }
  u32 m = g_fol_ar_numht_n - 1u;
  for (u32 h = fol_ar_num_hash(x) & m;; h = (h + 1u) & m) {
    u32 k = g_fol_ar_numht[h];
    if (k == 0u) {
      return 0u;
    }
    if (fol_ar_num_same(&g_fol_ar_num[k - 1u], x)) {
      return g_fol_ar_num_lab[k - 1u];
    }
  }
}

static void fol_ar_num_index(u32 k) {
  u32 m = g_fol_ar_numht_n - 1u;
  u32 h = fol_ar_num_hash(&g_fol_ar_num[k]) & m;
  while (g_fol_ar_numht[h] != 0u) {
    h = (h + 1u) & m;
  }
  g_fol_ar_numht[h] = k + 1u;
}

static void fol_ar_prec_place(u32 lab, u8 kind) {
  if (g_fol_ar_prec == NULL || lab >= g_fol_ar_prec_n || g_fol_ar_prec_num >= g_fol_ar_prec_op) {
    return;
  }
  g_fol_ar_prec[lab] = (kind == FOL_AR_K_NUM) ? g_fol_ar_prec_num++ : g_fol_ar_prec_op--;
}

// Moves the arithmetic symbols below every other symbol of the precedence
// table prec (distinct values over n_labels labels), numerals below
// operations, as Vampire's PrecedenceOrdering places interpreted symbols
// (Kernel/Ordering.cpp, compareFunctionPrecedences). A recursive
// definition f(X) = t over arithmetic then orients toward t under LPO
// wherever its instance can, and a numeral the evaluation creates while
// the saturation runs takes its place in the same band. prec NULL ends
// the table's use.
fn void fol_arith_order(u32 *prec, u32 n_labels) {
  g_fol_ar_prec   = NULL;
  g_fol_ar_prec_n = 0u;
  if (prec == NULL || !fol_arith_on()) {
    return;
  }
  for (u32 i = 0; i < n_labels; i++) {
    prec[i] += FOL_AR_PREC_BAND;
  }
  g_fol_ar_prec     = prec;
  g_fol_ar_prec_n   = n_labels;
  g_fol_ar_prec_num = 0u;
  g_fol_ar_prec_op  = FOL_AR_PREC_BAND - 1u;
  u32 n = (g_fol_ar_cap < n_labels) ? g_fol_ar_cap : n_labels;
  for (u32 lab = 0; lab < n; lab++) {
    if (g_fol_ar_sym[lab].kind != FOL_AR_K_NONE) {
      fol_ar_prec_place(lab, g_fol_ar_sym[lab].kind);
    }
  }
}

fn void fol_arith_num(u32 lab, const FolArNum *x) {
  FolArSym *y = fol_ar_slot(lab);
  if (y == NULL || fol_ar_num_find(x) != 0u) {
    return;
  }
  if (g_fol_ar_nnum == g_fol_ar_numcap) {
    u32 cap = (g_fol_ar_numcap == 0u) ? 64u : 2u * g_fol_ar_numcap;
    FolArNum *nv = (FolArNum *)fol_scratch_realloc(g_fol_ar_num, (size_t)cap * sizeof *nv);
    if (nv == NULL) {
      return;
    }
    g_fol_ar_num = nv;
    u32 *nl = (u32 *)fol_scratch_realloc(g_fol_ar_num_lab, (size_t)cap * sizeof *nl);
    if (nl == NULL) {
      return;
    }
    g_fol_ar_num_lab = nl;
    g_fol_ar_numcap = cap;
  }
  if (2u * (g_fol_ar_nnum + 1u) > g_fol_ar_numht_n) {
    u32 n = (g_fol_ar_numht_n == 0u) ? 128u : 2u * g_fol_ar_numht_n;
    u32 *ht = (u32 *)fol_scratch_realloc(g_fol_ar_numht, (size_t)n * sizeof *ht);
    if (ht == NULL) {
      return;
    }
    memset(ht, 0, (size_t)n * sizeof *ht);
    g_fol_ar_numht = ht;
    g_fol_ar_numht_n = n;
    for (u32 k = 0; k < g_fol_ar_nnum; k++) {
      fol_ar_num_index(k);
    }
  }
  u32 k = g_fol_ar_nnum++;
  g_fol_ar_num[k] = *x;
  g_fol_ar_num_lab[k] = lab;
  fol_ar_num_index(k);
  y->kind = FOL_AR_K_NUM;
  y->s = (u8)x->s;
  y->num = k;
  g_fol_ar_nreg++;
  fol_ar_prec_place(lab, FOL_AR_K_NUM);
}

fn void fol_arith_op(u32 lab, int s, FolArOp op) {
  FolArSym *y = fol_ar_slot(lab);
  if (y == NULL || s < 0 || s >= FOL_AR_NSORTS) {
    return;
  }
  y->kind = FOL_AR_K_OP;
  y->s = (u8)s;
  y->op = (u8)op;
  g_fol_ar_op_lab[s][op] = lab;
  g_fol_ar_nreg++;
  fol_ar_prec_place(lab, FOL_AR_K_OP);
}

static const FolArSym *fol_ar_sym_of(Term t) {
  if (term_tag(t) != TAG_CTR) {
    return NULL;
  }
  u32 lab = term_ext(t);
  if (lab >= g_fol_ar_cap || g_fol_ar_sym[lab].kind == FOL_AR_K_NONE) {
    return NULL;
  }
  return &g_fol_ar_sym[lab];
}

fn u8 fol_arith_pred(Term atom) {
  const FolArSym *y = fol_ar_sym_of(atom);
  return y != NULL && y->kind == FOL_AR_K_OP &&
         (y->op == FOL_AR_LESS || y->op == FOL_AR_ISINT || y->op == FOL_AR_ISRAT);
}

// Whether the label is an interpreted numeral or operation.
fn u8 fol_arith_symbol(u32 lab) {
  return lab < g_fol_ar_cap && g_fol_ar_sym[lab].kind != FOL_AR_K_NONE;
}

static const FolArNum *fol_ar_num_of(Term t) {
  const FolArSym *y = fol_ar_sym_of(t);
  return (y != NULL && y->kind == FOL_AR_K_NUM) ? &g_fol_ar_num[y->num] : NULL;
}

static u8 fol_ar_is_fun(FolArOp op) {
  return op != FOL_AR_LESS && op != FOL_AR_ISINT && op != FOL_AR_ISRAT;
}

// --- rationals ---------------------------------------------------------------

static fol_ar_i128 fol_ar_abs(fol_ar_i128 x) {
  return (x < 0) ? -x : x;
}

static int fol_ar_mul_ok(fol_ar_i128 a, fol_ar_i128 b, fol_ar_i128 *out) {
  if (a == 0 || b == 0) {
    *out = 0;
    return 1;
  }
  if (fol_ar_abs(a) > (((fol_ar_i128)1) << 124) / fol_ar_abs(b)) {
    return 0;
  }
  *out = a * b;
  return 1;
}

static fol_ar_i128 fol_ar_gcd(fol_ar_i128 a, fol_ar_i128 b) {
  a = fol_ar_abs(a);
  b = fol_ar_abs(b);
  while (b != 0) {
    fol_ar_i128 t = a % b;
    a = b;
    b = t;
  }
  return a;
}

static int fol_ar_make(int s, fol_ar_i128 n, fol_ar_i128 d, FolArNum *r) {
  if (d == 0) {
    return 0;
  }
  if (d < 0) {
    n = -n;
    d = -d;
  }
  fol_ar_i128 g = fol_ar_gcd(n, d);
  if (g > 1) {
    n /= g;
    d /= g;
  }
  if (fol_ar_abs(n) > FOL_AR_LIM || d > FOL_AR_LIM) {
    g_fol_ar_fail = 1u;
    return 0;
  }
  r->s = s;
  r->n = n;
  r->d = d;
  return 1;
}

static int fol_ar_add(const FolArNum *a, const FolArNum *b, FolArNum *r) {
  fol_ar_i128 x, y, z;
  if (!fol_ar_mul_ok(a->n, b->d, &x) || !fol_ar_mul_ok(b->n, a->d, &y) ||
      !fol_ar_mul_ok(a->d, b->d, &z)) {
    g_fol_ar_fail = 1u;
    return 0;
  }
  return fol_ar_make(a->s, x + y, z, r);
}

static int fol_ar_mul(const FolArNum *a, const FolArNum *b, FolArNum *r) {
  fol_ar_i128 x, z;
  if (!fol_ar_mul_ok(a->n, b->n, &x) || !fol_ar_mul_ok(a->d, b->d, &z)) {
    g_fol_ar_fail = 1u;
    return 0;
  }
  return fol_ar_make(a->s, x, z, r);
}

// --- polynomials over the non-arithmetic subterms ----------------------------

// A total order on terms: tag, label or variable, arity, then children.
static int fol_ar_tcmp(Term a, Term b, u32 depth) {
  if (a == b) {
    return 0;
  }
  if (depth > FOL_AR_DEPTH) {
    g_fol_ar_fail = 1u;
    return (a < b) ? -1 : 1;
  }
  u8 ta = term_tag(a), tb = term_tag(b);
  if (ta != tb) {
    return (ta < tb) ? -1 : 1;
  }
  u32 ea = term_ext(a), eb = term_ext(b);
  if (ea != eb) {
    return (ea < eb) ? -1 : 1;
  }
  if (ta != TAG_CTR) {
    return 0;
  }
  u32 n = term_ctr_n(a), m = term_ctr_n(b);
  if (n != m) {
    return (n < m) ? -1 : 1;
  }
  for (u32 i = 0; i < n; i++) {
    int c = fol_ar_tcmp(term_ctr_at(a, i), term_ctr_at(b, i), depth + 1u);
    if (c != 0) {
      return c;
    }
  }
  return 0;
}

typedef struct {
  FolArNum c;
  u32      deg;
  Term     at[FOL_AR_DEG];   // ascending under fol_ar_tcmp
} FolArMono;

typedef struct {
  int       s;   // the sort, -1 while no arithmetic symbol was met
  u32       n;
  FolArMono m[FOL_AR_MONOS];
} FolArPoly;

static int fol_ar_same_atoms(const FolArMono *a, const FolArMono *b) {
  if (a->deg != b->deg) {
    return 0;
  }
  for (u32 i = 0; i < a->deg; i++) {
    if (fol_ar_tcmp(a->at[i], b->at[i], 0u) != 0) {
      return 0;
    }
  }
  return 1;
}

static void fol_ar_sort(FolArPoly *p, int s) {
  if (p->s < 0) {
    p->s = s;
  } else if (p->s != s) {
    g_fol_ar_fail = 1u;
  }
}

static void fol_ar_add_mono(FolArPoly *p, const FolArMono *m) {
  if (m->c.n == 0) {
    return;
  }
  for (u32 i = 0; i < p->n; i++) {
    if (fol_ar_same_atoms(&p->m[i], m)) {
      FolArNum c;
      if (!fol_ar_add(&p->m[i].c, &m->c, &c)) {
        return;
      }
      if (c.n == 0) {
        for (u32 j = i + 1u; j < p->n; j++) {
          p->m[j - 1u] = p->m[j];
        }
        p->n--;
      } else {
        p->m[i].c = c;
      }
      return;
    }
  }
  if (p->n == FOL_AR_MONOS) {
    g_fol_ar_fail = 1u;
    return;
  }
  p->m[p->n++] = *m;
}

// a times b, atoms merged in order.
static int fol_ar_mono_mul(const FolArMono *a, const FolArMono *b, FolArMono *r) {
  if (a->deg + b->deg > FOL_AR_DEG) {
    g_fol_ar_fail = 1u;
    return 0;
  }
  if (!fol_ar_mul(&a->c, &b->c, &r->c)) {
    return 0;
  }
  u32 i = 0u, j = 0u, k = 0u;
  while (i < a->deg || j < b->deg) {
    if (j == b->deg || (i < a->deg && fol_ar_tcmp(a->at[i], b->at[j], 0u) <= 0)) {
      r->at[k++] = a->at[i++];
    } else {
      r->at[k++] = b->at[j++];
    }
  }
  r->deg = k;
  return 1;
}

// p += mul * t, the arithmetic of t read as polynomial operations and
// any other subterm as an atom.
static void fol_ar_acc(FolArPoly *p, Term t, const FolArMono *mul, u32 depth) {
  if (g_fol_ar_fail) {
    return;
  }
  if (depth > FOL_AR_DEPTH) {
    g_fol_ar_fail = 1u;
    return;
  }
  const FolArSym *y = fol_ar_sym_of(t);
  FolArMono m;
  if (y != NULL && y->kind == FOL_AR_K_NUM) {
    fol_ar_sort(p, y->s);
    m = *mul;
    if (fol_ar_mul(&mul->c, &g_fol_ar_num[y->num], &m.c)) {
      fol_ar_add_mono(p, &m);
    }
    return;
  }
  if (y != NULL && y->kind == FOL_AR_K_OP) {
    switch ((FolArOp)y->op) {
      case FOL_AR_SUM:
        fol_ar_sort(p, y->s);
        fol_ar_acc(p, term_ctr_at(t, 0u), mul, depth + 1u);
        fol_ar_acc(p, term_ctr_at(t, 1u), mul, depth + 1u);
        return;
      case FOL_AR_NEG:
        fol_ar_sort(p, y->s);
        m = *mul;
        m.c.n = -m.c.n;
        fol_ar_acc(p, term_ctr_at(t, 0u), &m, depth + 1u);
        return;
      case FOL_AR_PROD: {
        fol_ar_sort(p, y->s);
        Term a = term_ctr_at(t, 0u), b = term_ctr_at(t, 1u);
        const FolArNum *ka = fol_ar_num_of(a);
        const FolArNum *kb = fol_ar_num_of(b);
        if (ka != NULL || kb != NULL) {
          m = *mul;
          if (fol_ar_mul(&mul->c, (ka != NULL) ? ka : kb, &m.c)) {
            fol_ar_acc(p, (ka != NULL) ? b : a, &m, depth + 1u);
          }
          return;
        }
        FolArPoly *q = (FolArPoly *)malloc(sizeof *q);
        if (q == NULL) {
          g_fol_ar_fail = 1u;
          return;
        }
        q->s = y->s;
        q->n = 0u;
        FolArMono one = {.c = {y->s, 1, 1}, .deg = 0u};
        fol_ar_acc(q, a, &one, depth + 1u);
        for (u32 i = 0; i < q->n && !g_fol_ar_fail; i++) {
          if (fol_ar_mono_mul(mul, &q->m[i], &m)) {
            fol_ar_acc(p, b, &m, depth + 1u);
          }
        }
        free(q);
        return;
      }
      case FOL_AR_QUOT: {
        const FolArNum *kb = fol_ar_num_of(term_ctr_at(t, 1u));
        if (y->s == FOL_AR_INT || kb == NULL || kb->n == 0) {
          break;
        }
        fol_ar_sort(p, y->s);
        FolArNum inv;
        m = *mul;
        if (fol_ar_make(kb->s, kb->d, kb->n, &inv) && fol_ar_mul(&mul->c, &inv, &m.c)) {
          fol_ar_acc(p, term_ctr_at(t, 0u), &m, depth + 1u);
        }
        return;
      }
      default:
        break;
    }
  }
  if (mul->deg == FOL_AR_DEG) {
    g_fol_ar_fail = 1u;
    return;
  }
  m.c = mul->c;
  m.deg = 0u;
  u32 i = 0u;
  while (i < mul->deg && fol_ar_tcmp(mul->at[i], t, 0u) <= 0) {
    m.at[m.deg++] = mul->at[i++];
  }
  m.at[m.deg++] = t;
  while (i < mul->deg) {
    m.at[m.deg++] = mul->at[i++];
  }
  fol_ar_add_mono(p, &m);
}

// p = l - r over sort s, or over the sort of the sides' arithmetic when s
// is -1; 0 when the sides overflow the caps or no sort is known.
static int fol_ar_diff_in(FolArPoly *p, Term l, Term r, int s) {
  g_fol_ar_fail = 0u;
  p->s = s;
  p->n = 0u;
  FolArMono one = {.c = {0, 1, 1}, .deg = 0u};
  FolArMono minus = {.c = {0, -1, 1}, .deg = 0u};
  fol_ar_acc(p, l, &one, 0u);
  fol_ar_acc(p, r, &minus, 0u);
  return !g_fol_ar_fail && p->s >= 0;
}

// p = l - r; 0 also when neither side holds arithmetic at its top.
static int fol_ar_diff(FolArPoly *p, Term l, Term r) {
  if (fol_ar_sym_of(l) == NULL && fol_ar_sym_of(r) == NULL) {
    return 0;
  }
  return fol_ar_diff_in(p, l, r, -1);
}

// --- literals ----------------------------------------------------------------

// The truth of an atom in every standard model: 1, 0, or -1 when it
// depends on its atoms.
static int fol_ar_truth(Term atom) {
  if (term_tag(atom) != TAG_CTR) {
    return -1;
  }
  FolArPoly p;
  if (fol_atom_is_eq(atom)) {
    if (!fol_ar_diff(&p, term_ctr_at(atom, 0u), term_ctr_at(atom, 1u))) {
      return -1;
    }
    if (p.n == 0u) {
      return 1;
    }
    if (p.n == 1u && p.m[0].deg == 0u) {
      return 0;
    }
    if (p.s != FOL_AR_INT) {
      return -1;
    }
    fol_ar_i128 g = 0, c = 0;
    for (u32 i = 0; i < p.n; i++) {
      if (p.m[i].c.d != 1) {
        return -1;
      }
      if (p.m[i].deg == 0u) {
        c = p.m[i].c.n;
      } else {
        g = fol_ar_gcd(g, p.m[i].c.n);
      }
    }
    return (g > 1 && c % g != 0) ? 0 : -1;
  }
  const FolArSym *y = fol_ar_sym_of(atom);
  if (y == NULL || y->kind != FOL_AR_K_OP) {
    return -1;
  }
  switch ((FolArOp)y->op) {
    case FOL_AR_LESS:
      if (!fol_ar_diff(&p, term_ctr_at(atom, 1u), term_ctr_at(atom, 0u))) {
        return -1;
      }
      if (p.n == 0u) {
        return 0;
      }
      if (p.n == 1u && p.m[0].deg == 0u) {
        return p.m[0].c.n > 0;
      }
      return -1;
    case FOL_AR_ISINT:
    case FOL_AR_ISRAT: {
      const FolArNum *k = fol_ar_num_of(term_ctr_at(atom, 0u));
      if (k == NULL || g_fol_ar_hooks.truth == NULL) {
        return -1;
      }
      return g_fol_ar_hooks.truth((FolArOp)y->op, y->s, k);
    }
    default:
      return -1;
  }
}

// --- evaluation ----------------------------------------------------------------

static Term fol_ar_num_term(const FolArNum *x) {
  u32 lab = fol_ar_num_find(x);
  if (lab == 0u && g_fol_ar_hooks.numeral != NULL) {
    lab = g_fol_ar_hooks.numeral(x);
  }
  return (lab == 0u) ? 0 : term_new_ctr(lab, NULL, 0u);
}

static u32 fol_ar_op_lab(FolArOp op, int s) {
  u32 lab = g_fol_ar_op_lab[s][op];
  if (lab == 0u && g_fol_ar_hooks.operation != NULL) {
    lab = g_fol_ar_hooks.operation(op, s);
  }
  return lab;
}

static Term fol_ar_eval(Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth > FOL_AR_DEPTH) {
    return t;
  }
  u32 n = term_ctr_n(t);
  if (n == 0u) {
    return t;
  }
  Term  stk[REWRITE_MAX_ARITY];
  Term *kids = (n <= REWRITE_MAX_ARITY) ? stk : (Term *)malloc((size_t)n * sizeof(Term));
  if (kids == NULL) {
    return t;
  }
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term k = term_ctr_at(t, i);
    kids[i] = fol_ar_eval(k, depth + 1u);
    changed |= (kids[i] != k);
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  const FolArSym *y = fol_ar_sym_of(t);
  if (y != NULL && y->kind == FOL_AR_K_OP && fol_ar_is_fun((FolArOp)y->op) && n <= 2u) {
    FolArNum a[2];
    u8 ground = 1u;
    for (u32 i = 0; i < n; i++) {
      const FolArNum *k = fol_ar_num_of(kids[i]);
      if (k == NULL) {
        ground = 0u;
        break;
      }
      a[i] = *k;
    }
    FolArNum v;
    if (ground && g_fol_ar_hooks.value((FolArOp)y->op, y->s, a, &v)) {
      Term e = fol_ar_num_term(&v);
      if (e != 0) {
        r = e;
      }
    } else if (n == 2u && (y->op == FOL_AR_SUM || y->op == FOL_AR_PROD)) {
      const FolArNum *k0 = fol_ar_num_of(kids[0]);
      const FolArNum *k1 = fol_ar_num_of(kids[1]);
      fol_ar_i128 unit = (y->op == FOL_AR_SUM) ? 0 : 1;
      if (k0 != NULL && k0->n == unit && k0->d == 1) {
        r = kids[1];
      } else if (k1 != NULL && k1->n == unit && k1->d == 1) {
        r = kids[0];
      } else if (y->op == FOL_AR_PROD && k0 != NULL && k0->n == 0) {
        r = kids[0];
      } else if (y->op == FOL_AR_PROD && k1 != NULL && k1->n == 0) {
        r = kids[1];
      }
    } else if (n == 1u && y->op == FOL_AR_NEG) {
      const FolArSym *z = fol_ar_sym_of(kids[0]);
      if (z != NULL && z->kind == FOL_AR_K_OP && z->op == FOL_AR_NEG) {
        r = term_ctr_at(kids[0], 0u);
      }
    }
  }
  if (kids != stk) {
    free(kids);
  }
  return r;
}

static int fol_ar_occurs(Term t, Term x, u32 depth);

// l is X = t with t free of the variable X.
static int fol_ar_naked_eq(const FolLit *l, Term x) {
  Term a = l->atom;
  if (l->sign != 0u || term_tag(a) != TAG_CTR || !fol_atom_is_eq(a)) {
    return 0;
  }
  for (u32 k = 0; k < 2u; k++) {
    Term s = term_ctr_at(a, k);
    if (term_tag(s) == TAG_FVR && term_ext(s) == term_ext(x) &&
        !fol_ar_occurs(term_ctr_at(a, 1u - k), x, 0u)) {
      return 1;
    }
  }
  return 0;
}

// How literal l fails as the variable X moves away: 1 once X is large
// enough, -1 once X is small enough, 2 for all but finitely many X, 0 when
// it need not fail.  X must stand alone in l: as a side of a positive
// equation (X = f(Y)), or as a linear monomial of a comparison or a
// positive equation (2X + f(Y) < a), never under another symbol.
static int fol_ar_escape(const FolLit *l, Term x) {
  Term a = l->atom;
  if (term_tag(a) != TAG_CTR) {
    return 0;
  }
  u8 eq = fol_atom_is_eq(a);
  const FolArSym *y = fol_ar_sym_of(a);
  if (eq ? l->sign != 0u : (y == NULL || y->kind != FOL_AR_K_OP || y->op != FOL_AR_LESS)) {
    return 0;
  }
  if (eq && fol_ar_naked_eq(l, x)) {
    return 2;
  }
  FolArPoly p;
  if (eq ? !fol_ar_diff(&p, term_ctr_at(a, 0u), term_ctr_at(a, 1u))
         : !fol_ar_diff_in(&p, term_ctr_at(a, 1u), term_ctr_at(a, 0u), y->s)) {
    return 0;
  }
  int dir = 0;
  for (u32 i = 0; i < p.n; i++) {
    const FolArMono *m = &p.m[i];
    if (m->deg == 1u && term_tag(m->at[0]) == TAG_FVR && term_ext(m->at[0]) == term_ext(x)) {
      dir = eq ? 2 : ((m->c.n > 0) == (l->sign != 0u)) ? 1 : -1;
      continue;
    }
    for (u32 k = 0; k < m->deg; k++) {
      if (fol_ar_occurs(m->at[k], x, 0u)) {
        return 0;
      }
    }
  }
  return dir;
}

static void fol_ar_vars(Term t, Term *out, u32 *n, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    for (u32 i = 0; i < *n; i++) {
      if (term_ext(out[i]) == term_ext(t)) {
        return;
      }
    }
    if (*n < 8u) {
      out[(*n)++] = t;
    }
    return;
  }
  if (term_tag(t) != TAG_CTR || depth > FOL_AR_DEPTH) {
    return;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    fol_ar_vars(term_ctr_at(t, i), out, n, depth + 1u);
  }
}

// Literal i of c, with atom, goes when some variable X of it stands alone
// in every literal of c that holds X and all of them fail as X moves the
// same way (fol_ar_escape): X = a | X = f(Y) | C and ~(a < X + b) | C
// are both C, since a domain holding the integers or the rationals has
// more elements than any finite set and no bound in either direction.
// ALASCA's variable elimination (Vampire, Inferences/ALASCA/
// VariableElimination.cpp) drops such literals the same way.
static int fol_ar_lone_side(const FolClause *c, u32 i, Term atom) {
  FolLit li = {.atom = atom, .sign = c->lits[i].sign};
  if (term_tag(atom) != TAG_CTR ||
      (fol_atom_is_eq(atom) ? li.sign != 0u : !fol_arith_pred(atom))) {
    return 0;
  }
  Term xs[8];
  u32  nx = 0u;
  fol_ar_vars(atom, xs, &nx, 0u);
  for (u32 v = 0; v < nx; v++) {
    int dir = fol_ar_escape(&li, xs[v]);
    u32 j = 0u;
    while (dir != 0 && j < c->n_lits) {
      if (j != i && fol_ar_occurs(c->lits[j].atom, xs[v], 0u)) {
        int d = fol_ar_escape(&c->lits[j], xs[v]);
        dir = (d == 0 || (d != 2 && dir != 2 && d != dir)) ? 0 : (dir == 2) ? d : dir;
      }
      j++;
    }
    if (dir != 0) {
      return 1;
    }
  }
  return 0;
}

fn FolClause *fol_arith_simplify(const FolClause *c, u8 *taut) {
  *taut = 0u;
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  FolLit keep[FOL_MAX_LITS];
  u32    nk      = 0u;
  u8     changed = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    Term a = fol_ar_eval(c->lits[i].atom, 0u);
    changed |= (a != c->lits[i].atom);
    if (fol_ar_lone_side(c, i, a)) {
      changed = 1u;
      continue;
    }
    int tv = fol_ar_truth(a);
    if (tv >= 0) {
      if ((tv == 1) != (c->lits[i].sign == 1u)) {
        *taut = 1u;
        return NULL;
      }
      changed = 1u;
      continue;
    }
    keep[nk].atom = a;
    keep[nk].sign = c->lits[i].sign;
    nk++;
  }
  if (!changed) {
    return NULL;
  }
  FolClause *r = fol_clause_new(nk);
  if (r != NULL && nk > 0u) {
    memcpy(r->lits, keep, (size_t)nk * sizeof(FolLit));
  }
  return r;
}

// --- Gaussian variable elimination ------------------------------------------

static int fol_ar_occurs(Term t, Term x, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) == term_ext(x);
  }
  if (term_tag(t) != TAG_CTR || depth > FOL_AR_DEPTH) {
    return depth > FOL_AR_DEPTH;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (fol_ar_occurs(term_ctr_at(t, i), x, depth + 1u)) {
      return 1;
    }
  }
  return 0;
}

static Term fol_ar_app(FolArOp op, int s, Term a, Term b) {
  u32 lab = fol_ar_op_lab(op, s);
  if (lab == 0u || a == 0 || (op != FOL_AR_NEG && b == 0)) {
    return 0;
  }
  Term k[2] = {a, b};
  return term_new_ctr(lab, k, (op == FOL_AR_NEG) ? 1u : 2u);
}

static Term fol_ar_mono_term(const FolArMono *m, int s) {
  Term t = 0;
  for (u32 i = 0; i < m->deg; i++) {
    t = (t == 0) ? m->at[i] : fol_ar_app(FOL_AR_PROD, s, t, m->at[i]);
    if (t == 0) {
      return 0;
    }
  }
  FolArNum c = m->c;
  c.s = s;
  if (t == 0) {
    return fol_ar_num_term(&c);
  }
  if (c.n == 1 && c.d == 1) {
    return t;
  }
  if (c.n == -1 && c.d == 1) {
    return fol_ar_app(FOL_AR_NEG, s, t, 0);
  }
  return fol_ar_app(FOL_AR_PROD, s, fol_ar_num_term(&c), t);
}

static Term fol_ar_poly_term(const FolArPoly *p) {
  if (p->n == 0u) {
    FolArNum zero = {p->s, 0, 1};
    return fol_ar_num_term(&zero);
  }
  Term t = 0;
  for (u32 i = 0; i < p->n; i++) {
    Term m = fol_ar_mono_term(&p->m[i], p->s);
    t = (t == 0) ? m : fol_ar_app(FOL_AR_SUM, p->s, t, m);
    if (t == 0) {
      return 0;
    }
  }
  return t;
}

// The solution for the variable of monomial j of p = 0 (p - c X with every
// coefficient divided by -c), as a term; 0 when it has none.
// The solution of p = 0 for its monomial j, a lone variable X, or 0. Over
// $int the coefficient of X must divide every other one (2X + 3 = 53 is
// X = 25), so the solution stays an integer polynomial.
static Term fol_ar_solve(const FolArPoly *p, u32 j) {
  const FolArNum *a = &p->m[j].c;
  Term x = p->m[j].at[0];
  FolArPoly *q = (FolArPoly *)malloc(sizeof *q);
  if (q == NULL) {
    return 0;
  }
  q->s = p->s;
  q->n = 0u;
  FolArNum f;
  Term sol = 0;
  g_fol_ar_fail = 0u;
  if (fol_ar_make(p->s, -a->d, a->n, &f)) {
    for (u32 i = 0; i < p->n; i++) {
      if (i == j) {
        continue;
      }
      for (u32 k = 0; k < p->m[i].deg; k++) {
        if (fol_ar_occurs(p->m[i].at[k], x, 0u)) {
          free(q);
          return 0;
        }
      }
      FolArMono m = p->m[i];
      if (!fol_ar_mul(&p->m[i].c, &f, &m.c)) {
        break;
      }
      if (p->s == FOL_AR_INT && m.c.d != 1) {
        free(q);
        return 0;
      }
      q->m[q->n++] = m;
    }
    if (!g_fol_ar_fail) {
      sol = fol_ar_poly_term(q);
    }
  }
  free(q);
  return sol;
}

fn FolClause *fol_arith_gve(const FolClause *c) {
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    Term atom = c->lits[i].atom;
    if (c->lits[i].sign != 1u || term_tag(atom) != TAG_CTR || !fol_atom_is_eq(atom)) {
      continue;
    }
    FolArPoly p;
    if (!fol_ar_diff(&p, term_ctr_at(atom, 0u), term_ctr_at(atom, 1u))) {
      continue;
    }
    for (u32 j = 0; j < p.n; j++) {
      if (p.m[j].deg != 1u || term_tag(p.m[j].at[0]) != TAG_FVR ||
          term_ext(p.m[j].at[0]) >= REWRITE_MAX_VAR) {
        continue;
      }
      Term sol = fol_ar_solve(&p, j);
      if (sol == 0) {
        continue;
      }
      RewriteSubst sub = {{0}};
      sub.bindings[term_ext(p.m[j].at[0])] = sol;
      FolClause *r = fol_clause_new(c->n_lits - 1u);
      if (r == NULL) {
        return NULL;
      }
      u32 k = 0u;
      for (u32 l = 0; l < c->n_lits; l++) {
        if (l == i) {
          continue;
        }
        r->lits[k].atom = thvm_subst_apply(c->lits[l].atom, &sub);
        r->lits[k].sign = c->lits[l].sign;
        k++;
      }
      return r;
    }
  }
  return NULL;
}

// --- ground refutation (AVATAR modulo arithmetic) ----------------------------
//
// A set of ground literals is refuted when linear arithmetic derives a false
// constant from it: Vampire hands the same literals to Z3 (sas=z3; Reger,
// Suda and Voronkov, "AVATAR Modulo Theories", GCAI 2016). Each monomial of
// the literals' polynomials is one unknown, a nonlinear monomial and a
// non-arithmetic subterm included. Equations are eliminated first, then
// Fourier-Motzkin elimination combines the inequalities, and a row whose
// unknowns are all integer-valued is rounded: p > 0 becomes p - 1 >= 0 and
// the constant of a row divided by the gcd of its coefficients rounds down,
// as integer cuts do. A disequation p != 0 refutes when p > 0 and p < 0 each
// refute with the rest. Every derived row holds in the standard models, so
// the literals of a refuted core cannot hold together.

#define FOL_AR_RCAND 256u    // candidate literals read
#define FOL_AR_RLITS 64u     // literals of one system (provenance bits)
#define FOL_AR_RVARS 48u     // unknowns of one system
#define FOL_AR_RROWS 768u    // rows during elimination
#define FOL_AR_RDISEQ 8u
#define FOL_AR_RLIM  (((fol_ar_i128)1) << 100)

enum { FOL_AR_REL_EQ, FOL_AR_REL_GE, FOL_AR_REL_GT, FOL_AR_REL_NE };

// A literal as rel(sum a[i] * unknown v[i] + k), integer coefficients.
typedef struct {
  u8          rel;
  u8          n;
  u8          v[FOL_AR_MONOS];
  fol_ar_i128 a[FOL_AR_MONOS];
  fol_ar_i128 k;
} FolArLin;

typedef struct {
  u32          nv;
  u32          n;
  fol_ar_i128 *c;       // FOL_AR_RROWS rows of nv coefficients
  fol_ar_i128 *k;
  u8          *rel;
  u64         *src;
  u8           vint[FOL_AR_RVARS];
} FolArSys;

// The literal as a polynomial compared with 0 (p > 0, p >= 0, p = 0 or
// p != 0): 2 for a comparison or an equation of arithmetic, 1 for an
// equation of two other terms (p->s is -1: its sort is the sort of the
// arithmetic that holds the terms), 0 when it is neither.
static int fol_ar_lit_poly(FolLit l, FolArPoly *p, u8 *rel) {
  Term a = l.atom;
  if (term_tag(a) != TAG_CTR) {
    return 0;
  }
  if (fol_atom_is_eq(a)) {
    Term x = term_ctr_at(a, 0u), y = term_ctr_at(a, 1u);
    *rel = l.sign ? FOL_AR_REL_NE : FOL_AR_REL_EQ;
    if (fol_ar_sym_of(x) != NULL || fol_ar_sym_of(y) != NULL) {
      return fol_ar_diff_in(p, x, y, -1) ? 2 : 0;
    }
    if (x == y || fol_ar_tcmp(x, y, 0u) == 0) {
      return 0;
    }
    p->s = -1;
    p->n = 2u;
    p->m[0] = (FolArMono){.c = {0, 1, 1}, .deg = 1u, .at = {x}};
    p->m[1] = (FolArMono){.c = {0, -1, 1}, .deg = 1u, .at = {y}};
    return 1;
  }
  const FolArSym *y = fol_ar_sym_of(a);
  if (y == NULL || y->kind != FOL_AR_K_OP || y->op != FOL_AR_LESS) {
    return 0;
  }
  if (l.sign) {
    *rel = FOL_AR_REL_GE;
    return fol_ar_diff_in(p, term_ctr_at(a, 0u), term_ctr_at(a, 1u), y->s) ? 2 : 0;
  }
  *rel = FOL_AR_REL_GT;
  return fol_ar_diff_in(p, term_ctr_at(a, 1u), term_ctr_at(a, 0u), y->s) ? 2 : 0;
}

fn u8 fol_arith_theory_lit(FolLit l) {
  if (!fol_arith_on()) {
    return 0u;
  }
  FolArPoly *p = (FolArPoly *)malloc(sizeof *p);
  if (p == NULL) {
    return 0u;
  }
  u8 rel;
  int k = fol_ar_lit_poly(l, p, &rel);
  free(p);
  return (u8)(k > 0 ? k : 0);
}

static int fol_ar_big(fol_ar_i128 x) {
  return x > FOL_AR_RLIM || x < -FOL_AR_RLIM;
}

static fol_ar_i128 fol_ar_floor_div(fol_ar_i128 a, fol_ar_i128 b) {
  fol_ar_i128 q = a / b;
  return (q * b != a && ((a < 0) != (b < 0))) ? q - 1 : q;
}

// Row i rounded and reduced: 1 when it is a false constant, -1 past the
// size limit, 2 when it is a true constant (to be dropped), else 0.
static int fol_ar_row_norm(FolArSys *S, u32 i) {
  fol_ar_i128 *c = S->c + (size_t)i * S->nv;
  fol_ar_i128 g = 0;
  u8 isint = 1u;
  for (u32 j = 0; j < S->nv; j++) {
    if (c[j] != 0) {
      if (fol_ar_big(c[j])) {
        return -1;
      }
      g = fol_ar_gcd(g, c[j]);
      isint &= S->vint[j];
    }
  }
  fol_ar_i128 k = S->k[i];
  if (fol_ar_big(k)) {
    return -1;
  }
  if (g == 0) {
    u8 ok = (S->rel[i] == FOL_AR_REL_EQ) ? (k == 0) : (S->rel[i] == FOL_AR_REL_GE) ? (k >= 0) : (k > 0);
    return ok ? 2 : 1;
  }
  if (isint) {
    if (S->rel[i] == FOL_AR_REL_GT) {
      k -= 1;
      S->rel[i] = FOL_AR_REL_GE;
    }
    if (S->rel[i] == FOL_AR_REL_EQ && k % g != 0) {
      return 1;
    }
    k = fol_ar_floor_div(k, g);
  } else {
    g = fol_ar_gcd(g, k);
    k /= (g > 0) ? g : 1;
  }
  if (g > 1) {
    for (u32 j = 0; j < S->nv; j++) {
      c[j] /= g;
    }
  }
  S->k[i] = k;
  return 0;
}

static void fol_ar_row_drop(FolArSys *S, u32 i) {
  u32 last = S->n - 1u;
  if (i != last) {
    memcpy(S->c + (size_t)i * S->nv, S->c + (size_t)last * S->nv, (size_t)S->nv * sizeof(fol_ar_i128));
    S->k[i] = S->k[last];
    S->rel[i] = S->rel[last];
    S->src[i] = S->src[last];
  }
  S->n--;
}

// Row d = x * row i + y * row j (x > 0 unless row i is an equation).
static int fol_ar_row_comb(FolArSys *S, u32 d, fol_ar_i128 x, u32 i, fol_ar_i128 y, u32 j) {
  fol_ar_i128 *cd = S->c + (size_t)d * S->nv;
  const fol_ar_i128 *ci = S->c + (size_t)i * S->nv;
  const fol_ar_i128 *cj = S->c + (size_t)j * S->nv;
  for (u32 v = 0; v < S->nv; v++) {
    fol_ar_i128 a, b;
    if (!fol_ar_mul_ok(x, ci[v], &a) || !fol_ar_mul_ok(y, cj[v], &b)) {
      return 0;
    }
    cd[v] = a + b;
  }
  fol_ar_i128 a, b;
  if (!fol_ar_mul_ok(x, S->k[i], &a) || !fol_ar_mul_ok(y, S->k[j], &b)) {
    return 0;
  }
  S->k[d] = a + b;
  u8 ri = S->rel[i], rj = S->rel[j];
  S->rel[d] = (ri == FOL_AR_REL_GT || rj == FOL_AR_REL_GT) ? FOL_AR_REL_GT
              : (ri == FOL_AR_REL_EQ && rj == FOL_AR_REL_EQ) ? FOL_AR_REL_EQ : FOL_AR_REL_GE;
  S->src[d] = S->src[i] | S->src[j];
  return 1;
}

// Normalizes every row; 1 refuted (*core set), -1 gave up, else 0.
static int fol_ar_sys_norm(FolArSys *S, u64 *core) {
  for (u32 i = 0; i < S->n;) {
    int r = fol_ar_row_norm(S, i);
    if (r == 1) {
      *core = S->src[i];
      return 1;
    }
    if (r == -1) {
      return -1;
    }
    if (r == 2) {
      fol_ar_row_drop(S, i);
      continue;
    }
    i++;
  }
  return 0;
}

// Elimination over the system: 1 refuted (*core holds the rows' sources),
// 0 when no false row arises, -1 when a cap stops it.
static int fol_ar_sys_solve(FolArSys *S, u64 *core) {
  int r = fol_ar_sys_norm(S, core);
  if (r != 0) {
    return r;
  }
  for (u32 e = 0; e < S->n;) {
    if (S->rel[e] != FOL_AR_REL_EQ) {
      e++;
      continue;
    }
    const fol_ar_i128 *ce = S->c + (size_t)e * S->nv;
    u32 j = S->nv;
    for (u32 v = 0; v < S->nv; v++) {
      if (ce[v] != 0 && (j == S->nv || fol_ar_abs(ce[v]) < fol_ar_abs(ce[j]))) {
        j = v;
      }
    }
    fol_ar_i128 a = ce[j];
    fol_ar_i128 x = fol_ar_abs(a);
    for (u32 i = 0; i < S->n; i++) {
      fol_ar_i128 b = S->c[(size_t)i * S->nv + j];
      if (i == e || b == 0) {
        continue;
      }
      if (!fol_ar_row_comb(S, i, x, i, (a > 0) ? -b : b, e)) {
        return -1;
      }
    }
    fol_ar_row_drop(S, e);
    r = fol_ar_sys_norm(S, core);
    if (r != 0) {
      return r;
    }
    e = 0u;
  }
  for (;;) {
    u32 best = S->nv;
    u64 cost = ~0ull;
    for (u32 v = 0; v < S->nv; v++) {
      u32 np = 0u, nn = 0u;
      for (u32 i = 0; i < S->n; i++) {
        fol_ar_i128 b = S->c[(size_t)i * S->nv + v];
        np += (b > 0);
        nn += (b < 0);
      }
      if (np + nn == 0u) {
        continue;
      }
      u64 k = (u64)np * nn;
      if (k < cost) {
        cost = k;
        best = v;
      }
    }
    if (best == S->nv) {
      return 0;
    }
    u32 n0 = S->n;
    if (n0 + cost > FOL_AR_RROWS) {
      return -1;
    }
    for (u32 i = 0; i < n0; i++) {
      fol_ar_i128 bi = S->c[(size_t)i * S->nv + best];
      if (bi <= 0) {
        continue;
      }
      for (u32 j = 0; j < n0; j++) {
        fol_ar_i128 bj = S->c[(size_t)j * S->nv + best];
        if (bj >= 0) {
          continue;
        }
        if (!fol_ar_row_comb(S, S->n, -bj, i, bi, j)) {
          return -1;
        }
        S->n++;
      }
    }
    for (u32 i = n0; i-- > 0;) {
      if (S->c[(size_t)i * S->nv + best] != 0) {
        fol_ar_row_drop(S, i);
      }
    }
    r = fol_ar_sys_norm(S, core);
    if (r != 0) {
      return r;
    }
  }
}

static void fol_ar_sys_add(FolArSys *S, const FolArLin *L, int neg, u8 rel, u64 bit) {
  u32 i = S->n++;
  fol_ar_i128 *c = S->c + (size_t)i * S->nv;
  memset(c, 0, (size_t)S->nv * sizeof *c);
  for (u32 t = 0; t < L->n; t++) {
    c[L->v[t]] = neg ? -L->a[t] : L->a[t];
  }
  S->k[i] = neg ? -L->k : L->k;
  S->rel[i] = rel;
  S->src[i] = bit;
}

// The literals of mask refuted: 1 with *core, 0, or -1 when a cap stops it.
static int fol_ar_refute_mask(FolArSys *S, const FolArLin *L, u32 nl, u64 mask, u64 *core) {
  S->n = 0u;
  for (u32 i = 0; i < nl; i++) {
    if (((mask >> i) & 1u) && L[i].rel != FOL_AR_REL_NE) {
      fol_ar_sys_add(S, &L[i], 0, L[i].rel, 1ull << i);
    }
  }
  u32 base = S->n;
  size_t bytes = (size_t)base * S->nv * sizeof(fol_ar_i128);
  fol_ar_i128 *save_c = (fol_ar_i128 *)malloc(bytes + 1u);
  fol_ar_i128 *save_k = (fol_ar_i128 *)malloc((size_t)base * sizeof(fol_ar_i128) + 1u);
  u8 *save_rel = (u8 *)malloc((size_t)base + 1u);
  u64 *save_src = (u64 *)malloc((size_t)base * sizeof(u64) + 1u);
  if (save_c == NULL || save_k == NULL || save_rel == NULL || save_src == NULL) {
    free(save_c);
    free(save_k);
    free(save_rel);
    free(save_src);
    return -1;
  }
  memcpy(save_c, S->c, bytes);
  memcpy(save_k, S->k, (size_t)base * sizeof(fol_ar_i128));
  memcpy(save_rel, S->rel, base);
  memcpy(save_src, S->src, (size_t)base * sizeof(u64));
  int r = fol_ar_sys_solve(S, core);
  u32 nd = 0u;
  for (u32 d = 0; r == 0 && d < nl && nd < FOL_AR_RDISEQ; d++) {
    if (!((mask >> d) & 1u) || L[d].rel != FOL_AR_REL_NE) {
      continue;
    }
    nd++;
    u64 side[2] = {0u, 0u};
    int ok = 1;
    for (int sgn = 0; sgn < 2 && ok; sgn++) {
      S->n = base;
      memcpy(S->c, save_c, bytes);
      memcpy(S->k, save_k, (size_t)base * sizeof(fol_ar_i128));
      memcpy(S->rel, save_rel, base);
      memcpy(S->src, save_src, (size_t)base * sizeof(u64));
      fol_ar_sys_add(S, &L[d], sgn, FOL_AR_REL_GT, 1ull << d);
      int rs = fol_ar_sys_solve(S, &side[sgn]);
      ok = (rs == 1);
    }
    if (ok) {
      *core = side[0] | side[1];
      r = 1;
    }
  }
  free(save_c);
  free(save_k);
  free(save_rel);
  free(save_src);
  return r;
}

// p compared with 0 by rel as an integer row over the unknowns keys[0..nk),
// its coefficients scaled by their common denominator: 0 when an unknown
// has no slot or a number is too large.
static int fol_ar_lin_of(const FolArPoly *p, u8 rel, const FolArMono *keys, u32 nk, FolArLin *l) {
  l->rel = rel;
  l->n = 0u;
  l->k = 0;
  fol_ar_i128 den = 1;
  for (u32 t = 0; t < p->n; t++) {
    fol_ar_i128 g = fol_ar_gcd(den, p->m[t].c.d);
    if (!fol_ar_mul_ok(den / g, p->m[t].c.d, &den)) {
      return 0;
    }
  }
  if (den <= 0 || fol_ar_big(den)) {
    return 0;
  }
  for (u32 t = 0; t < p->n; t++) {
    fol_ar_i128 a;
    if (!fol_ar_mul_ok(p->m[t].c.n, den / p->m[t].c.d, &a) || fol_ar_big(a)) {
      return 0;
    }
    if (p->m[t].deg == 0u) {
      l->k += a;
      continue;
    }
    u32 v = 0u;
    while (v < nk && !fol_ar_same_atoms(&keys[v], &p->m[t])) {
      v++;
    }
    if (v == nk) {
      return 0;
    }
    l->v[l->n] = (u8)v;
    l->a[l->n] = a;
    l->n++;
  }
  return 1;
}

// Whether monomials a and b hold a common atom.
static int fol_ar_mono_meet(const FolArMono *a, const FolArMono *b) {
  for (u32 i = 0; i < a->deg; i++) {
    for (u32 j = 0; j < b->deg; j++) {
      if (fol_ar_tcmp(a->at[i], b->at[j], 0u) == 0) {
        return 1;
      }
    }
  }
  return 0;
}

// k / e for monomials whose atoms are sorted, coefficient 1: 0 unless every
// atom of e is one of k's.
static int fol_ar_mono_div(const FolArMono *k, const FolArMono *e, FolArMono *out) {
  u32 i = 0u, j = 0u, d = 0u;
  while (i < k->deg) {
    int c = (j < e->deg) ? fol_ar_tcmp(k->at[i], e->at[j], 0u) : -1;
    if (c == 0) {
      i++;
      j++;
    } else if (c < 0) {
      out->at[d++] = k->at[i++];
    } else {
      return 0;
    }
  }
  if (j < e->deg || d == 0u) {
    return 0;
  }
  out->deg = d;
  out->c = (FolArNum){k->c.s, 1, 1};
  return 1;
}

#define FOL_AR_RPROD 32u     // product rows of one system

// Each equation P = 0 of the rows times the monomials m that make one of its
// monomials a nonlinear unknown, as the rows P * m = 0: x * y meets x = t as
// t * y, which Z3 sees in the literals Vampire hands it. The new unknowns
// join keys while they fit; 1 when a row was added.
static int fol_ar_products(const FolArPoly *P, const u8 *rel, FolArMono *keys, u32 *nk, i8 *ksort,
                           FolArLin *L, u32 *from, u32 *nl) {
  FolArPoly *Q = (FolArPoly *)malloc(sizeof *Q);
  FolArMono *seen = (FolArMono *)malloc(FOL_AR_RPROD * sizeof *seen);
  u32 *seen_q = (u32 *)malloc(FOL_AR_RPROD * sizeof *seen_q);
  if (Q == NULL || seen == NULL || seen_q == NULL) {
    free(Q);
    free(seen);
    free(seen_q);
    return 0;
  }
  u32 nl0 = *nl, nk0 = *nk, ns = 0u;
  for (u32 q = 0; q < nl0 && *nl < FOL_AR_RLITS && ns < FOL_AR_RPROD; q++) {
    const FolArPoly *p = &P[from[q]];
    if (rel[from[q]] != FOL_AR_REL_EQ || L[q].n == 0u) {
      continue;
    }
    i8 s = ksort[L[q].v[0]];
    for (u32 t = 0; t < p->n && *nl < FOL_AR_RLITS && ns < FOL_AR_RPROD; t++) {
      if (p->m[t].deg == 0u) {
        continue;
      }
      for (u32 k = 0; k < nk0 && *nl < FOL_AR_RLITS && ns < FOL_AR_RPROD; k++) {
        FolArMono m;
        // An equation of two terms holds in every sort; one of arithmetic
        // multiplies only within its own.
        i8 ps = (s >= 0) ? s : ksort[k];
        if (keys[k].deg < 2u || (s >= 0 && ksort[k] >= 0 && ksort[k] != s) ||
            !fol_ar_mono_div(&keys[k], &p->m[t], &m)) {
          continue;
        }
        u8 dup = 0u;
        for (u32 i = 0; i < ns && !dup; i++) {
          dup = (seen_q[i] == q && fol_ar_same_atoms(&seen[i], &m));
        }
        if (dup) {
          continue;
        }
        seen[ns] = m;
        seen_q[ns++] = q;
        g_fol_ar_fail = 0u;
        Q->s = p->s;
        Q->n = 0u;
        for (u32 u = 0; u < p->n && !g_fol_ar_fail; u++) {
          FolArMono w;
          if (fol_ar_mono_mul(&p->m[u], &m, &w)) {
            fol_ar_add_mono(Q, &w);
          }
        }
        if (g_fol_ar_fail) {
          continue;
        }
        u32 save = *nk;
        u8 fits = 1u;
        for (u32 u = 0; u < Q->n && fits; u++) {
          if (Q->m[u].deg == 0u) {
            continue;
          }
          u32 v = 0u;
          while (v < *nk && !fol_ar_same_atoms(&keys[v], &Q->m[u])) {
            v++;
          }
          if (v == *nk) {
            fits = (u8)(*nk < FOL_AR_RVARS);
            if (fits) {
              keys[*nk] = Q->m[u];
              ksort[(*nk)++] = ps;
            }
          } else if (ksort[v] >= 0 && ps >= 0 && ksort[v] != ps) {
            fits = 0u;
          }
        }
        if (!fits || !fol_ar_lin_of(Q, FOL_AR_REL_EQ, keys, *nk, &L[*nl])) {
          *nk = save;
          continue;
        }
        from[*nl] = from[q];
        (*nl)++;
      }
    }
  }
  free(Q);
  free(seen);
  free(seen_q);
  return *nl > nl0;
}

fn u32 fol_arith_refute(const FolLit *lits, u32 n, u32 *core) {
  if (n == 0u || !fol_arith_on()) {
    return 0u;
  }
  if (n > FOL_AR_RCAND) {
    n = FOL_AR_RCAND;
  }
  FolArPoly *P = (FolArPoly *)malloc((size_t)n * sizeof *P);
  u8 *rel = (u8 *)malloc(n);
  u8 *ok = (u8 *)calloc(n, 1);
  FolArMono *keys = (FolArMono *)malloc(FOL_AR_RVARS * sizeof *keys);
  FolArLin *L = (FolArLin *)malloc(FOL_AR_RLITS * sizeof *L);
  u32 *pick = (u32 *)malloc(FOL_AR_RLITS * sizeof *pick);
  FolArSys S = {0};
  S.c = (fol_ar_i128 *)malloc((size_t)FOL_AR_RROWS * FOL_AR_RVARS * sizeof(fol_ar_i128));
  S.k = (fol_ar_i128 *)malloc(FOL_AR_RROWS * sizeof(fol_ar_i128));
  S.rel = (u8 *)malloc(FOL_AR_RROWS);
  S.src = (u64 *)malloc(FOL_AR_RROWS * sizeof(u64));
  u32 out = 0u;
  if (P == NULL || rel == NULL || ok == NULL || keys == NULL || L == NULL || pick == NULL ||
      S.c == NULL || S.k == NULL || S.rel == NULL || S.src == NULL) {
    goto done;
  }
  for (u32 i = 0; i < n; i++) {
    ok[i] = (u8)(fol_ar_lit_poly(lits[i], &P[i], &rel[i]) > 0 && P[i].n > 0u);
  }
  if (!ok[0]) {
    goto done;
  }
  // The literals connected to the first through shared unknowns, nearest
  // first, while the unknowns fit.
  u32 nk = 0u, npick = 0u;
  i8 ksort[FOL_AR_RVARS];
  ok[0] = 2u;
  pick[npick++] = 0u;
  for (u32 q = 0; q < npick; q++) {
    const FolArPoly *p = &P[pick[q]];
    for (u32 t = 0; t < p->n; t++) {
      if (p->m[t].deg == 0u) {
        continue;
      }
      u32 v = 0u;
      while (v < nk && !fol_ar_same_atoms(&keys[v], &p->m[t])) {
        v++;
      }
      if (v == nk) {
        if (nk == FOL_AR_RVARS) {
          goto build;
        }
        keys[nk++] = p->m[t];
      }
    }
    for (u32 i = 1; i < n && npick < FOL_AR_RLITS; i++) {
      if (ok[i] != 1u) {
        continue;
      }
      u8 meets = 0u;
      for (u32 t = 0; t < P[i].n && !meets; t++) {
        for (u32 u = 0; u < p->n && !meets; u++) {
          meets = fol_ar_mono_meet(&P[i].m[t], &p->m[u]);
        }
      }
      if (meets) {
        ok[i] = 2u;
        pick[npick++] = i;
      }
    }
  }
build:;
  // Each picked literal whose unknowns all have a slot, as integer rows. An
  // unknown has one sort: the comparisons and equations of arithmetic fix
  // it first, in order, then the equations between other terms, which
  // join unknowns of one sort only. A literal that would give an unknown a
  // second sort is left out: an element's value as an integer and as a
  // rational are unrelated in the model of the erased problem.
  u32 nl = 0u;
  u32 from[FOL_AR_RLITS];
  for (u32 v = 0; v < nk; v++) {
    ksort[v] = -1;
  }
  for (u32 pass = 0; pass < 2u; pass++) {
    for (u32 q = 0; q < npick; q++) {
      const FolArPoly *p = &P[pick[q]];
      if ((p->s >= 0) != (pass == 0u) || !fol_ar_lin_of(p, rel[pick[q]], keys, nk, &L[nl])) {
        continue;
      }
      i8 s = (i8)p->s;
      u8 fits = 1u;
      for (u32 t = 0; t < L[nl].n && fits; t++) {
        i8 ks = ksort[L[nl].v[t]];
        if (ks >= 0 && s >= 0 && ks != s) {
          fits = 0u;
        } else if (ks >= 0) {
          s = ks;
        }
      }
      if (!fits) {
        continue;
      }
      for (u32 t = 0; t < L[nl].n && s >= 0; t++) {
        ksort[L[nl].v[t]] = s;
      }
      from[nl++] = pick[q];
    }
  }
  u8 has0 = 0u;
  for (u32 i = 0; i < nl; i++) {
    has0 |= (from[i] == 0u);
  }
  if (!has0) {
    goto done;
  }
  S.nv = nk;
  for (u32 v = 0; v < nk; v++) {
    S.vint[v] = (u8)(ksort[v] == FOL_AR_INT);
  }
  u64 all = (nl == 64u) ? ~0ull : ((1ull << nl) - 1u);
  u64 cr = 0u;
  int r = fol_ar_refute_mask(&S, L, nl, all, &cr);
  if (r == 0 && fol_ar_products(P, rel, keys, &nk, ksort, L, from, &nl)) {
    S.nv = nk;
    for (u32 v = 0; v < nk; v++) {
      S.vint[v] = (u8)(ksort[v] == FOL_AR_INT);
    }
    all = (nl == 64u) ? ~0ull : ((1ull << nl) - 1u);
    r = fol_ar_refute_mask(&S, L, nl, all, &cr);
  }
  if (r != 1) {
    goto done;
  }
  // Shrink the core: drop each literal whose removal keeps it refuted.
  for (u32 i = 0; i < nl && __builtin_popcountll(cr) > 1; i++) {
    if (!((cr >> i) & 1u)) {
      continue;
    }
    u64 c2 = 0u;
    if (fol_ar_refute_mask(&S, L, nl, cr & ~(1ull << i), &c2) == 1) {
      cr = c2;
    }
  }
  for (u32 i = 0; i < nl; i++) {
    u8 dup = 0u;
    for (u32 j = 0; j < out && !dup; j++) {
      dup = (core[j] == from[i]);
    }
    if (((cr >> i) & 1u) && !dup) {
      core[out++] = from[i];
    }
  }
done:
  free(P);
  free(rel);
  free(ok);
  free(keys);
  free(L);
  free(pick);
  free(S.c);
  free(S.k);
  free(S.rel);
  free(S.src);
  return out;
}
