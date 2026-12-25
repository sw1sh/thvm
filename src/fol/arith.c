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
// every element, but a numeral has a known value over its own sort only;
// docs/ATP/typed_first_order.md).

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
// Under exact: the numerals by value below NUMS, those out of its range
// from there, the operations from OPS and every other symbol from REST.
#define FOL_AR_PREC_NUMS (1u << 29)
#define FOL_AR_PREC_OPS  (3u << 28)
#define FOL_AR_PREC_REST (1u << 30)
static u8   g_fol_ar_prec_exact = 0u;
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

// Vampire's order of its numerals and operations (Kernel/Ordering.cpp:371-460,
// comparePrecedence of Kernel/Theory.cpp): a numeral by its denominator, then
// its size, then the positive one first; an operation by its age, but the
// negations above every symbol; a predicate stays where it is.
static void fol_ar_prec_exact(u32 lab, u8 kind) {
  const FolArSym *op = &g_fol_ar_sym[lab];
  if (kind != FOL_AR_K_NUM) {
    if (op->op == FOL_AR_NEG) {
      g_fol_ar_prec[lab] = ~0u - 1u - (u32)op->s;
    } else if (op->op < FOL_AR_LESS) {
      g_fol_ar_prec[lab] = g_fol_ar_prec_op++;
    }
    return;
  }
  const FolArNum *x = &g_fol_ar_num[op->num];
  fol_ar_i128     n = x->n < 0 ? -x->n : x->n;
  u8              small = x->d == 1 && x->s == FOL_AR_INT ? n < (1 << 26) : x->d <= 512 && n < (1 << 19);
  g_fol_ar_prec[lab] = small ? ((u32)(x->d - 1) << 20) + 2u * (u32)n + (x->n < 0) : g_fol_ar_prec_num++;
}

static void fol_ar_prec_place(u32 lab, u8 kind) {
  if (g_fol_ar_prec != NULL && lab < g_fol_ar_prec_n && g_fol_ar_prec_exact) {
    fol_ar_prec_exact(lab, kind);
    return;
  }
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
// the saturation runs takes its place in the same band. exact ranks them
// among themselves as Vampire does. prec NULL ends the table's use.
fn void fol_arith_order(u32 *prec, u32 n_labels, u8 exact) {
  g_fol_ar_prec   = NULL;
  g_fol_ar_prec_n = 0u;
  if (prec == NULL || !fol_arith_on()) {
    return;
  }
  for (u32 i = 0; i < n_labels; i++) {
    prec[i] += exact ? FOL_AR_PREC_REST : FOL_AR_PREC_BAND;
  }
  g_fol_ar_prec       = prec;
  g_fol_ar_prec_n     = n_labels;
  g_fol_ar_prec_exact = exact;
  g_fol_ar_prec_num   = exact ? FOL_AR_PREC_NUMS : 0u;
  g_fol_ar_prec_op    = exact ? FOL_AR_PREC_OPS : FOL_AR_PREC_BAND - 1u;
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

// Forgets the symbols at labels from end on. The caller is about to give
// those labels to other symbols: a value that kept one would then be
// equal to whatever symbol takes it next.
fn void fol_arith_truncate(u32 end) {
  u32 n = 0u;
  for (u32 k = 0u; k < g_fol_ar_nnum; k++) {
    u32 lab = g_fol_ar_num_lab[k];
    if (lab >= end) {
      g_fol_ar_sym[lab].kind = FOL_AR_K_NONE;
      g_fol_ar_nreg--;
      continue;
    }
    g_fol_ar_num[n] = g_fol_ar_num[k];
    g_fol_ar_num_lab[n] = lab;
    g_fol_ar_sym[lab].num = n++;
  }
  if (n < g_fol_ar_nnum) {
    g_fol_ar_nnum = n;
    memset(g_fol_ar_numht, 0, (size_t)g_fol_ar_numht_n * sizeof *g_fol_ar_numht);
    for (u32 k = 0u; k < n; k++) {
      fol_ar_num_index(k);
    }
  }
  for (u32 s = 0u; s < FOL_AR_NSORTS; s++) {
    for (u32 op = 0u; op < FOL_AR_NOPS; op++) {
      u32 lab = g_fol_ar_op_lab[s][op];
      if (lab != 0u && lab >= end) {
        g_fol_ar_op_lab[s][op] = 0u;
        g_fol_ar_sym[lab].kind = FOL_AR_K_NONE;
        g_fol_ar_nreg--;
      }
    }
  }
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

// The numeral t as an operand over sort s. The sorts share one domain, where a
// numeral of another sort is an element of unknown value over s.
static const FolArNum *fol_ar_num_in(Term t, int s) {
  const FolArNum *k = fol_ar_num_of(t);
  return (k != NULL && k->s == s) ? k : NULL;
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
  if (a == (i64)a && b == (i64)b) {
    *out = a * b;
    return fol_ar_abs(*out) <= ((fol_ar_i128)1) << 124;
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
  while (b != 0 && ((a | b) >> 64) != 0) {
    fol_ar_i128 t = a % b;
    a = b;
    b = t;
  }
  if (a == 0 || b == 0) {
    return a | b;
  }
  // Two words: halving and subtracting is much cheaper than a remainder.
  u64 x = (u64)a, y = (u64)b;
  u32 twos = (u32)__builtin_ctzll(x | y);
  x >>= __builtin_ctzll(x);
  while (y != 0u && x != 1u) {
    y >>= __builtin_ctzll(y);
    u64 least = x < y ? x : y;
    y = (x < y ? y : x) - least;
    x = least;
  }
  return (fol_ar_i128)x << twos;
}

// a / b, in one word when both fit.
static fol_ar_i128 fol_ar_quot(fol_ar_i128 a, fol_ar_i128 b) {
  if (a == (i64)a && b == (i64)b && b != -1) {
    return (i64)a / (i64)b;
  }
  return a / b;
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
    n = fol_ar_quot(n, g);
    d = fol_ar_quot(d, g);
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
        const FolArNum *ka = fol_ar_num_in(a, y->s);
        const FolArNum *kb = fol_ar_num_in(b, y->s);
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
        const FolArNum *kb = fol_ar_num_in(term_ctr_at(t, 1u), y->s);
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
      const FolArNum *k = fol_ar_num_in(term_ctr_at(atom, 0u), y->s);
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
      const FolArNum *k = fol_ar_num_in(kids[i], y->s);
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
      const FolArNum *k0 = fol_ar_num_in(kids[0], y->s);
      const FolArNum *k1 = fol_ar_num_in(kids[1], y->s);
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

// An equation between terms of an infinite arithmetic sort.  Under sorted
// equality an uninterpreted sort, which may be finite, has a label of its
// own, so nothing here may count on its size.
static u8 fol_ar_eq(Term atom) {
  return fol_atom_is_eq(atom) && term_ext(atom) == FOL_LAB_EQ;
}

// l is X = t with t free of the variable X.
static int fol_ar_naked_eq(const FolLit *l, Term x) {
  Term a = l->atom;
  if (l->sign != 0u || term_tag(a) != TAG_CTR || !fol_ar_eq(a)) {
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
  u8 eq = fol_ar_eq(a);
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
      (fol_ar_eq(atom) ? li.sign != 0u : !fol_arith_pred(atom))) {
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

// Vampire Kernel/InterpretedLiteralEvaluator.cpp:200-249. Only a
// negated integer comparison can use the successor to turn positive.
// 0 when *lit is no comparison or stands as it should.
static u8 fol_ar_norm_lit(FolLit *lit) {
  const FolArSym *op = fol_ar_sym_of(lit->atom);
  if (op == NULL || op->kind != FOL_AR_K_OP || op->op != FOL_AR_LESS ||
      op->s >= FOL_AR_NSORTS || term_ctr_n(lit->atom) != 2u) {
    return 0u;
  }
  int  sort  = op->s;
  int  shift = lit->sign && sort == FOL_AR_INT;
  Term left  = term_ctr_at(lit->atom, 0u);
  Term right = term_ctr_at(lit->atom, 1u);
  const FolArNum *value = fol_ar_num_of(left);
  if (!shift && value != NULL && value->s == sort && value->n == 0) {
    return 0u;
  }
  Term zero    = fol_ar_num_term(&(FolArNum){sort, 0, 1});
  Term addend  = right;
  Term negated = left;
  if (shift) {
    Term one = fol_ar_num_term(&(FolArNum){FOL_AR_INT, 1, 1});
    addend = fol_ar_app(FOL_AR_SUM, FOL_AR_INT, left, one);
    negated = right;
  }
  Term minus      = fol_ar_app(FOL_AR_NEG, sort, negated, 0);
  Term difference = fol_ar_app(FOL_AR_SUM, sort, addend, minus);
  Term atom       = fol_ar_app(FOL_AR_LESS, sort, zero, difference);
  if (atom == 0) {
    return 0u;
  }
  *lit = (FolLit){.atom = atom, .sign = shift ? 0u : lit->sign};
  return 1u;
}

static Term fol_ar_push_minus(Term t, u32 depth);

// -x with its minus pushed in; whole is that term where it stands, 0 else.
static Term fol_ar_push_neg(Term x, u8 sort, Term whole, u32 depth) {
  const FolArSym *op = fol_ar_sym_of(x);
  if (op != NULL && op->kind == FOL_AR_K_OP && op->s == sort) {
    if (op->op == FOL_AR_NEG && term_ctr_n(x) == 1u) {
      return term_ctr_at(x, 0u);
    }
    if (op->op == FOL_AR_SUM && term_ctr_n(x) == 2u && depth <= FOL_AR_DEPTH) {
      Term a = fol_ar_push_neg(term_ctr_at(x, 0u), sort, 0, depth + 1u);
      Term b = fol_ar_push_neg(term_ctr_at(x, 1u), sort, 0, depth + 1u);
      Term r = a != 0 && b != 0 ? fol_ar_app(FOL_AR_SUM, sort, a, b) : 0;
      return r != 0 ? r : whole;
    }
  }
  Term y = fol_ar_push_minus(x, depth + 1u);
  return y == x && whole != 0 ? whole : fol_ar_app(FOL_AR_NEG, sort, y, 0);
}

// Inferences/PushUnaryMinus.cpp, pushUMinus.
static Term fol_ar_push_minus(Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth > FOL_AR_DEPTH) {
    return t;
  }
  u32 n = term_ctr_n(t);
  const FolArSym *op = fol_ar_sym_of(t);
  if (n == 1u && op != NULL && op->kind == FOL_AR_K_OP && op->op == FOL_AR_NEG) {
    return fol_ar_push_neg(term_ctr_at(t, 0u), op->s, t, depth);
  }
  if (n == 0u) {
    return t;
  }
  Term  stk[REWRITE_MAX_ARITY];
  Term *kids = (n <= REWRITE_MAX_ARITY) ? stk : (Term *)malloc((size_t)n * sizeof(Term));
  if (kids == NULL) {
    return t;
  }
  u8 changed = 0u;
  for (u32 i = 0u; i < n; i++) {
    Term x  = term_ctr_at(t, i);
    kids[i] = fol_ar_push_minus(x, depth + 1u);
    changed |= (kids[i] != x);
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  if (kids != stk) {
    free(kids);
  }
  return r;
}

// t with its interpreted subterms evaluated bottom up as TypedEvaluator
// does (InterpretedLiteralEvaluator.cpp:415-640): operations on numerals,
// the units 0, 1 and -1 of sum, product and division, and a double minus.
static Term fol_ar_evaluate(Term t, u32 depth) {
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
    kids[i] = fol_ar_evaluate(k, depth + 1u);
    changed |= (kids[i] != k);
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  const FolArSym *y = fol_ar_sym_of(t);
  if (y != NULL && y->kind == FOL_AR_K_OP && fol_ar_is_fun((FolArOp)y->op) && n <= 2u) {
    const FolArNum *a = fol_ar_num_in(kids[0], y->s);
    const FolArNum *b = (n == 2u) ? fol_ar_num_in(kids[1], y->s) : NULL;
    Term e = 0;
    if (a != NULL && (n == 1u || b != NULL)) {
      FolArNum v, args[2] = {*a, (n == 2u) ? *b : *a};
      if (g_fol_ar_hooks.value((FolArOp)y->op, y->s, args, &v)) {
        e = fol_ar_num_term(&v);
      }
    } else if (n == 1u && y->op == FOL_AR_NEG) {
      const FolArSym *z = fol_ar_sym_of(kids[0]);
      if (z != NULL && z->kind == FOL_AR_K_OP && z->op == FOL_AR_NEG) {
        e = term_ctr_at(kids[0], 0u);
      }
    } else if (n == 2u && (a != NULL || b != NULL)) {
      const FolArNum *k = (a != NULL) ? a : b;
      Term            x = (a != NULL) ? kids[1] : kids[0];
      i64             u = (k->d == 1 && k->n >= -1 && k->n <= 1) ? (i64)k->n : 2;
      switch ((FolArOp)y->op) {
        case FOL_AR_SUM:
          e = (u == 0) ? x : 0;
          break;
        case FOL_AR_PROD:
          e = (u == 1) ? x : (u == -1) ? fol_ar_app(FOL_AR_NEG, y->s, x, 0)
            : (u == 0) ? kids[(a != NULL) ? 0u : 1u] : 0;
          break;
        case FOL_AR_QUOT:
        case FOL_AR_QE:
        case FOL_AR_QT:
        case FOL_AR_QF:
          e = (b != NULL && u == 1) ? x : 0;
          break;
        default:
          break;
      }
    }
    if (e != 0) {
      r = e;
    }
  }
  if (kids != stk) {
    free(kids);
  }
  return r;
}

// The value of an evaluated atom as EqualityEvaluator and tryEvaluatePred
// read it: only identical sides and numerals decide. -1 when they do not.
static int fol_ar_decided(Term atom) {
  if (term_tag(atom) != TAG_CTR || term_ctr_n(atom) == 0u) {
    return -1;
  }
  Term l = term_ctr_at(atom, 0u);
  if (fol_atom_is_eq(atom)) {
    Term r = term_ctr_at(atom, 1u);
    if (term_eq_struct(l, r)) {
      return 1;
    }
    const FolArNum *k = fol_ar_num_of(l);
    return (k != NULL && fol_ar_num_in(r, k->s) != NULL) ? 0 : -1;
  }
  const FolArSym *y = fol_ar_sym_of(atom);
  if (y == NULL || y->kind != FOL_AR_K_OP || fol_ar_num_of(l) == NULL ||
      (term_ctr_n(atom) == 2u && fol_ar_num_of(term_ctr_at(atom, 1u)) == NULL)) {
    return -1;
  }
  return fol_ar_truth(atom);
}

fn FolClause *fol_arith_evaluate(const FolClause *c, u8 norm, u8 *taut) {
  *taut = 0u;
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  FolLit *keep = (FolLit *)malloc(((size_t)c->n_lits + 1u) * sizeof(FolLit));
  if (keep == NULL) {
    return NULL;
  }
  u32 nk = 0u;
  u8  changed = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    FolLit lit = c->lits[i];
    changed |= norm && fol_ar_norm_lit(&lit);
    Term atom = fol_ar_evaluate(lit.atom, 0u);
    changed |= (atom != lit.atom);
    lit.atom = atom;
    int value = fol_ar_decided(atom);
    if (value < 0) {
      keep[nk++] = lit;
      continue;
    }
    changed = 1u;
    if ((value == 1) == (lit.sign == 0u)) {
      *taut = 1u;
      free(keep);
      return NULL;
    }
  }
  FolClause *r = changed ? fol_clause_new(nk) : NULL;
  if (r != NULL && nk > 0u) {
    memcpy(r->lits, keep, (size_t)nk * sizeof(FolLit));
  }
  free(keep);
  return r;
}

fn FolClause *fol_arith_norm_ineq(const FolClause *c) {
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  FolClause *out = NULL;
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit lit = c->lits[i];
    if (!fol_ar_norm_lit(&lit)) {
      continue;
    }
    if (out == NULL) {
      out = fol_clause_new(c->n_lits);
      if (out == NULL) {
        return NULL;
      }
      memcpy(out->lits, c->lits, (size_t)c->n_lits * sizeof(FolLit));
    }
    out->lits[i] = lit;
  }
  return out;
}

fn FolClause *fol_arith_push_minus(const FolClause *c) {
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  FolClause *out = NULL;
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term atom = fol_ar_push_minus(c->lits[i].atom, 0u);
    if (atom == c->lits[i].atom) {
      continue;
    }
    if (out == NULL) {
      out = fol_clause_new(c->n_lits);
      if (out == NULL) {
        return NULL;
      }
      memcpy(out->lits, c->lits, (size_t)c->n_lits * sizeof(FolLit));
    }
    out->lits[i].atom = atom;
  }
  return out;
}

// Only fold the comparison terms introduced by normalization. Keep
// the parent and literal order intact for a separate evaluation step.
static FolClause *fol_arith_fold_normalized(const FolClause *before, const FolClause *norm) {
  FolClause *out = NULL;
  for (u32 i = 0u; i < norm->n_lits; i++) {
    Term atom = norm->lits[i].atom;
    if (atom == before->lits[i].atom) {
      continue;
    }
    Term folded = fol_ar_eval(atom, 0u);
    if (folded == atom) {
      continue;
    }
    if (out == NULL) {
      out = fol_clause_new(norm->n_lits);
      if (out == NULL) {
        return NULL;
      }
      memcpy(out->lits, norm->lits, (size_t)norm->n_lits * sizeof(FolLit));
    }
    out->lits[i].atom = folded;
  }
  return out;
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

static FolClause *fol_arith_gve_step(const FolClause *c, u8 *redundant) {
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    Term atom = c->lits[i].atom;
    if (c->lits[i].sign != 1u || term_tag(atom) != TAG_CTR || !fol_ar_eq(atom)) {
      continue;
    }
    FolArPoly p;
    if (!fol_ar_diff(&p, term_ctr_at(atom, 0u), term_ctr_at(atom, 1u))) {
      continue;
    }
    for (u32 j = 0; j < p.n; j++) {
      if (p.m[j].deg != 1u || term_tag(p.m[j].at[0]) != TAG_FVR ||
          term_ext(p.m[j].at[0]) >= FOL_MAX_VAR) {
        continue;
      }
      Term sol = fol_ar_solve(&p, j);
      if (sol == 0) {
        continue;
      }
      FolSubst sub = {{0}};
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
        r->lits[k].atom = fol_subst_apply(c->lits[l].atom, &sub);
        r->lits[k].sign = c->lits[l].sign;
        // Vampire Inferences/GaussianVariableElimination.cpp:51-81.
        // Substitution in a surviving literal can increase its weight.
        if (redundant && !term_eq_struct(r->lits[k].atom, c->lits[l].atom)) {
          *redundant = 0u;
        }
        k++;
      }
      return r;
    }
  }
  return NULL;
}

fn FolClause *fol_arith_gve(const FolClause *c) {
  return fol_arith_gve_step(c, NULL);
}

// --- polynomial evaluation (Vampire's ev=force and ev=cautious) --------------
//
// Vampire's PolynomialEvaluationRule (Inferences/PolynomialEvaluation.cpp:
// 52-80) puts each argument of a literal in a normal form: the term is read
// bottom-up as a polynomial (Kernel/PolynomialNormalizer.cpp:83-343), like
// monomials are collected and numerals folded (PolynomialEvaluation.cpp:
// 235-380), and the polynomial is written back (Kernel/Polynomial.hpp:
// 1138-1372). A sum spreads, a numeral times a sum distributes, a product
// of two monomials is one monomial, and any other product keeps each sum of
// two or more monomials, itself in normal form, as one factor
// (normalizeMul). A term whose head is not arithmetic keeps its head, its
// arguments in normal form, and an operation on numerals is evaluated. The
// monomials are written as a right-nested sum, the constant first, then by
// degree and atoms (fol_ar_tcmp); the atoms of a monomial as a right-nested
// product, a coefficient c as c * m, and -m when c is -1.

static Term fol_ar_ev_term(Term t, u32 depth, u8 *reduced);
static void fol_ar_ev_acc(FolArPoly *p, Term t, const FolArNum *k, u32 depth, u8 *reduced);

static int fol_ar_ev_mono_cmp(const FolArMono *a, const FolArMono *b) {
  if (a->deg != b->deg) {
    return (a->deg < b->deg) ? -1 : 1;
  }
  for (u32 i = 0; i < a->deg; i++) {
    int c = fol_ar_tcmp(a->at[i], b->at[i], 0u);
    if (c != 0) {
      return c;
    }
  }
  return 0;
}

// p written back (its monomials sorted in place); 0 when a label is missing.
static Term fol_ar_ev_render(FolArPoly *p) {
  for (u32 i = 1u; i < p->n; i++) {
    FolArMono m = p->m[i];
    u32 j = i;
    while (j > 0u && fol_ar_ev_mono_cmp(&p->m[j - 1u], &m) > 0) {
      p->m[j] = p->m[j - 1u];
      j--;
    }
    p->m[j] = m;
  }
  if (p->n == 0u) {
    FolArNum zero = {p->s, 0, 1};
    return fol_ar_num_term(&zero);
  }
  Term t = 0;
  for (u32 i = p->n; i-- > 0u;) {
    const FolArMono *m = &p->m[i];
    Term f = 0;
    for (u32 j = m->deg; j-- > 0u;) {
      f = (f == 0) ? m->at[j] : fol_ar_app(FOL_AR_PROD, p->s, m->at[j], f);
      if (f == 0) {
        return 0;
      }
    }
    FolArNum c = m->c;
    c.s = p->s;
    if (f == 0) {
      f = fol_ar_num_term(&c);
    } else if (c.n == -1 && c.d == 1) {
      f = fol_ar_app(FOL_AR_NEG, p->s, f, 0);
    } else if (c.n != 1 || c.d != 1) {
      f = fol_ar_app(FOL_AR_PROD, p->s, fol_ar_num_term(&c), f);
    }
    if (f == 0) {
      return 0;
    }
    t = (t == 0) ? f : fol_ar_app(FOL_AR_SUM, p->s, f, t);
    if (t == 0) {
      return 0;
    }
  }
  return t;
}

// The polynomial of t over sort s, allocated; NULL on failure.
static FolArPoly *fol_ar_ev_read(Term t, int s, u32 depth, u8 *reduced) {
  FolArPoly *q = (FolArPoly *)malloc(sizeof *q);
  if (q == NULL) {
    g_fol_ar_fail = 1u;
    return NULL;
  }
  q->s = s;
  q->n = 0u;
  FolArNum one = {s, 1, 1};
  fol_ar_ev_acc(q, t, &one, depth, reduced);
  return q;
}

// m times q: q's one monomial, or q written back as one atom.
static int fol_ar_ev_factor(FolArMono *m, FolArPoly *q) {
  FolArMono f;
  if (q->n == 1u) {
    f = q->m[0];
  } else {
    f.at[0] = fol_ar_ev_render(q);
    if (f.at[0] == 0) {
      g_fol_ar_fail = 1u;
      return 0;
    }
    f.c = (FolArNum){q->s, 1, 1};
    f.deg = 1u;
  }
  FolArMono r;
  if (!fol_ar_mono_mul(m, &f, &r)) {
    return 0;
  }
  *m = r;
  return 1;
}

// Sorting alone does not count as a simplification (PolynomialEvaluation.cpp:57-78).
static void fol_ar_ev_add(FolArPoly *p, const FolArMono *m, u8 *reduced) {
  u32 before = p->n;
  fol_ar_add_mono(p, m);
  *reduced |= p->n <= before;
}

// p += k a b, a and b nonzero: a numeral factor distributes over the other
// (simplifyPoly, PolynomialEvaluation.cpp:300-320), otherwise one monomial.
static void fol_ar_ev_prod(FolArPoly *p, FolArPoly *a, FolArPoly *b, const FolArNum *k,
                           u8 *reduced) {
  const FolArPoly *num = (a->n == 1u && a->m[0].deg == 0u) ? a
                       : (b->n == 1u && b->m[0].deg == 0u) ? b : NULL;
  FolArMono m;
  if (num != NULL) {
    const FolArPoly *o = (num == a) ? b : a;
    *reduced |= o->n != 1u || o->m[0].deg == 0u || o->m[0].c.n != o->m[0].c.d ||
                num->m[0].c.n == num->m[0].c.d;
    FolArNum kk;
    if (!fol_ar_mul(k, &num->m[0].c, &kk)) {
      return;
    }
    for (u32 i = 0; i < o->n; i++) {
      m = o->m[i];
      if (!fol_ar_mul(&kk, &o->m[i].c, &m.c)) {
        return;
      }
      fol_ar_ev_add(p, &m, reduced);
    }
    return;
  }
  if (a->n == 1u && b->n == 1u && a->m[0].c.n != a->m[0].c.d && b->m[0].c.n != b->m[0].c.d) {
    *reduced = 1u;
  }
  m.c = *k;
  m.deg = 0u;
  if (fol_ar_ev_factor(&m, a) && fol_ar_ev_factor(&m, b)) {
    fol_ar_ev_add(p, &m, reduced);
  }
}

// Whether t's head is an operation the polynomial reading takes apart:
// sum, minus, product, and division by a nonzero numeral over $rat and
// $real (normalizeDiv).
static int fol_ar_ev_poly_head(const FolArSym *y, Term t) {
  if (y == NULL || y->kind != FOL_AR_K_OP) {
    return 0;
  }
  switch ((FolArOp)y->op) {
    case FOL_AR_SUM:
    case FOL_AR_NEG:
    case FOL_AR_PROD:
      return 1;
    case FOL_AR_QUOT: {
      const FolArNum *kb = fol_ar_num_in(term_ctr_at(t, 1u), y->s);
      return y->s != FOL_AR_INT && kb != NULL && kb->n != 0;
    }
    default:
      return 0;
  }
}

// p += k t.
static void fol_ar_ev_acc(FolArPoly *p, Term t, const FolArNum *k, u32 depth, u8 *reduced) {
  if (g_fol_ar_fail) {
    return;
  }
  if (depth > FOL_AR_DEPTH) {
    g_fol_ar_fail = 1u;
    return;
  }
  const FolArSym *y = fol_ar_sym_of(t);
  FolArNum kk;
  FolArMono m;
  if (fol_ar_ev_poly_head(y, t)) {
    int sort = y->s;
    fol_ar_sort(p, sort);
    Term a = term_ctr_at(t, 0u);
    switch ((FolArOp)y->op) {
      case FOL_AR_SUM:
        fol_ar_ev_acc(p, a, k, depth + 1u, reduced);
        fol_ar_ev_acc(p, term_ctr_at(t, 1u), k, depth + 1u, reduced);
        return;
      case FOL_AR_NEG:
        *reduced |= k->n != k->d || fol_ar_num_of(a) != NULL;
        kk = *k;
        kk.n = -kk.n;
        fol_ar_ev_acc(p, a, &kk, depth + 1u, reduced);
        return;
      case FOL_AR_PROD: {
        FolArPoly *qa = fol_ar_ev_read(a, sort, depth + 1u, reduced);
        FolArPoly *qb = (qa != NULL) ? fol_ar_ev_read(term_ctr_at(t, 1u), sort, depth + 1u, reduced) : NULL;
        if (qb != NULL && !g_fol_ar_fail && qa->n > 0u && qb->n > 0u) {
          fol_ar_ev_prod(p, qa, qb, k, reduced);
        } else {
          *reduced = 1u;
        }
        free(qa);
        free(qb);
        return;
      }
      default: {
        const FolArNum *kb = fol_ar_num_of(term_ctr_at(t, 1u));
        *reduced = 1u;
        FolArNum inv;
        if (fol_ar_make(kb->s, kb->d, kb->n, &inv) && fol_ar_mul(k, &inv, &kk)) {
          fol_ar_ev_acc(p, a, &kk, depth + 1u, reduced);
        }
        return;
      }
    }
  }
  Term e = fol_ar_ev_term(t, depth + 1u, reduced);
  if (g_fol_ar_fail) {
    return;
  }
  const FolArNum *ke = fol_ar_num_of(e);
  if (ke != NULL) {
    fol_ar_sort(p, ke->s);
    m.deg = 0u;
    if (fol_ar_mul(k, ke, &m.c)) {
      fol_ar_ev_add(p, &m, reduced);
    }
    return;
  }
  m.c = *k;
  m.deg = 1u;
  m.at[0] = e;
  fol_ar_ev_add(p, &m, reduced);
}

// t in normal form, t itself when that is t.
static Term fol_ar_ev_term(Term t, u32 depth, u8 *reduced) {
  if (g_fol_ar_fail || term_tag(t) != TAG_CTR) {
    return t;
  }
  if (depth > FOL_AR_DEPTH) {
    g_fol_ar_fail = 1u;
    return t;
  }
  u32 n = term_ctr_n(t);
  if (n == 0u) {
    return t;
  }
  const FolArSym *y = fol_ar_sym_of(t);
  if (fol_ar_ev_poly_head(y, t)) {
    FolArPoly *p = fol_ar_ev_read(t, y->s, depth, reduced);
    Term r = (p != NULL && !g_fol_ar_fail) ? fol_ar_ev_render(p) : 0;
    free(p);
    if (r == 0) {
      g_fol_ar_fail = 1u;
      return t;
    }
    return (fol_ar_tcmp(r, t, 0u) == 0) ? t : r;
  }
  Term  stk[REWRITE_MAX_ARITY];
  Term *kids = (n <= REWRITE_MAX_ARITY) ? stk : (Term *)malloc((size_t)n * sizeof(Term));
  if (kids == NULL) {
    g_fol_ar_fail = 1u;
    return t;
  }
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term k = term_ctr_at(t, i);
    kids[i] = fol_ar_ev_term(k, depth + 1u, reduced);
    changed |= (kids[i] != k);
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  y = fol_ar_sym_of(t);
  if (y != NULL && y->kind == FOL_AR_K_OP && fol_ar_is_fun((FolArOp)y->op) && n <= 2u) {
    FolArNum a[2];
    u8 ground = 1u;
    for (u32 i = 0; i < n && ground; i++) {
      const FolArNum *k = fol_ar_num_in(kids[i], y->s);
      ground = (k != NULL);
      if (ground) {
        a[i] = *k;
      }
    }
    FolArNum v;
    if (ground && g_fol_ar_hooks.value((FolArOp)y->op, y->s, a, &v)) {
      Term e = fol_ar_num_term(&v);
      if (e != 0) {
        *reduced = 1u;
        r = e;
      }
    }
  }
  if (kids != stk) {
    free(kids);
  }
  return r;
}

static FolClause *fol_ar_polyeval(const FolClause *c, u8 require_reduction) {
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  FolClause *r = NULL;
  for (u32 i = 0; i < c->n_lits; i++) {
    Term atom = c->lits[i].atom;
    if (term_tag(atom) != TAG_CTR || term_ctr_n(atom) == 0u) {
      continue;
    }
    u32   n = term_ctr_n(atom);
    Term  stk[REWRITE_MAX_ARITY];
    Term *kids = (n <= REWRITE_MAX_ARITY) ? stk : (Term *)malloc((size_t)n * sizeof(Term));
    if (kids == NULL) {
      continue;
    }
    u8 changed = 0u, reduced = 0u;
    for (u32 j = 0; j < n; j++) {
      Term k = term_ctr_at(atom, j);
      g_fol_ar_fail = 0u;
      u8 folded = 0u;
      kids[j] = fol_ar_ev_term(k, 0u, &folded);
      if (g_fol_ar_fail) {
        kids[j] = k;
      }
      changed |= (kids[j] != k);
      reduced |= folded && kids[j] != k;
    }
    changed &= !require_reduction || reduced;
    if (changed && r == NULL) {
      r = fol_clause_new(c->n_lits);
      if (r != NULL) {
        memcpy(r->lits, c->lits, (size_t)c->n_lits * sizeof(FolLit));
      }
    }
    if (changed && r != NULL) {
      r->lits[i].atom = term_new_ctr(term_ext(atom), kids, n);
    }
    if (kids != stk) {
      free(kids);
    }
  }
  g_fol_ar_fail = 0u;
  return r;
}

fn FolClause *fol_arith_polyeval(const FolClause *c) {
  return fol_ar_polyeval(c, 0u);
}

#include "cancel.c"

// Orient 1 + x = y as -1 + y = x so a recurrence on the predecessor
// can superpose directly. The negative offset never triggers this rule.
static FolClause *fol_ar_predecessor(Term eq) {
  for (u32 i = 0u; i < 2u; i++) {
    Term sum = term_ctr_at(eq, i);
    Term y   = term_ctr_at(eq, 1u - i);
    const FolArSym *op = fol_ar_sym_of(sum);
    if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_SUM ||
        op->s != FOL_AR_INT || term_ctr_n(sum) != 2u) {
      continue;
    }
    Term x = term_ctr_at(sum, 1u);
    const FolArNum *n = fol_ar_num_of(term_ctr_at(sum, 0u));
    if (!n || n->s != FOL_AR_INT || n->n != 1 || n->d != 1 ||
        term_tag(x) != TAG_CTR || term_ctr_n(x) != 0u || fol_ar_sym_of(x) ||
        term_tag(y) != TAG_CTR || term_ctr_n(y) != 0u || fol_ar_sym_of(y)) {
      return NULL;
    }
    Term minus = fol_ar_num_term(&(FolArNum){FOL_AR_INT, -1, 1});
    Term pred  = minus ? fol_ar_app(FOL_AR_SUM, FOL_AR_INT, minus, y) : 0;
    FolClause *out = pred ? fol_clause_new(1u) : NULL;
    if (out) {
      out->lits[0] = (FolLit){term_new_ctr(FOL_LAB_EQ, (Term[]){pred, x}, 2u), 0u};
    }
    return out;
  }
  return NULL;
}

// Expose the application as a rewrite head in c + f(X) = d + t(X).
// Only cancel after polynomial evaluation has put both constants first.
static FolClause *fol_ar_offset(const FolClause *c, u8 mode) {
  if (c->n_lits != 1u || c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom) ||
      !g_fol_ar_hooks.integer_only || term_ext(c->lits[0].atom) != FOL_LAB_EQ) {
    return NULL;
  }
  if (mode == 2u) {
    return fol_ar_predecessor(c->lits[0].atom);
  }
  Term tail[2];
  fol_ar_i128 k[2];
  for (u32 i = 0u; i < 2u; i++) {
    Term side = term_ctr_at(c->lits[0].atom, i);
    const FolArSym *op = fol_ar_sym_of(side);
    if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_SUM ||
        op->s != FOL_AR_INT || term_ctr_n(side) != 2u) {
      return NULL;
    }
    const FolArNum *num = fol_ar_num_of(term_ctr_at(side, 0u));
    if (!num || num->s != FOL_AR_INT || num->d != 1) {
      return NULL;
    }
    k[i] = num->n;
    tail[i] = term_ctr_at(side, 1u);
  }
  for (u32 i = 0u; i < 2u; i++) {
    if (term_tag(tail[i]) != TAG_CTR || !term_ctr_n(tail[i]) || fol_ar_sym_of(tail[i])) {
      continue;
    }
    Term value = tail[1u - i];
    fol_ar_i128 delta;
    if (__builtin_sub_overflow(k[1u - i], k[i], &delta) || delta < -FOL_AR_LIM || delta > FOL_AR_LIM) {
      return NULL;
    }
    if (delta) {
      Term offset = fol_ar_num_term(&(FolArNum){FOL_AR_INT, delta, 1});
      value = fol_ar_app(FOL_AR_SUM, FOL_AR_INT, offset, value);
      if (!value) {
        return NULL;
      }
    }
    FolClause *out = fol_clause_new(1u);
    if (out) {
      Term eq = term_new_ctr(FOL_LAB_EQ, (Term[]){tail[i], value}, 2u);
      out->lits[0] = (FolLit){eq, 0u};
    }
    return out;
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

// Linear elimination treats x and x*x as independent. When two input rows
// fix x, evaluate the actual product and retain both rows in the core.
static u32 fol_ar_fixed(const FolArPoly *p, const FolArMono *keys, u32 nk,
                        const FolArLin *rows, const u32 *from, u32 n, u32 *core) {
  struct {
    fol_ar_i128 lo, hi;
    u32         lower, upper;
  } bounds[FOL_AR_RVARS] = {0};
  for (u32 i = 0u; i < n; i++) {
    const FolArLin *l = &rows[i];
    if (p[from[i]].s != FOL_AR_INT || l->n != 1u ||
        (l->rel != FOL_AR_REL_GE && l->rel != FOL_AR_REL_GT)) {
      continue;
    }
    u32 v = l->v[0];
    if (keys[v].deg != 1u) {
      continue;
    }
    fol_ar_i128 k = l->k - (l->rel == FOL_AR_REL_GT);
    if (l->a[0] == 1 && (!bounds[v].lower || -k > bounds[v].lo)) {
      bounds[v].lo = -k;
      bounds[v].lower = i + 1u;
    }
    if (l->a[0] == -1 && (!bounds[v].upper || k < bounds[v].hi)) {
      bounds[v].hi = k;
      bounds[v].upper = i + 1u;
    }
  }
  for (u32 i = 0u; i < n; i++) {
    const FolArLin *l = &rows[i];
    if (l->rel != FOL_AR_REL_NE || p[from[i]].s != FOL_AR_INT) {
      continue;
    }
    u64 mask = 0u;
    u8 nonlinear = 0u, valid = 1u;
    fol_ar_i128 sum = l->k;
    for (u32 t = 0u; t < l->n && valid; t++) {
      const FolArMono *m = &keys[l->v[t]];
      nonlinear |= m->deg > 1u;
      fol_ar_i128 value = l->a[t];
      for (u32 f = 0u; f < m->deg; f++) {
        u32 v = 0u;
        while (v < nk && !(bounds[v].lower && bounds[v].upper && bounds[v].lo == bounds[v].hi &&
                           term_eq_struct(keys[v].at[0], m->at[f]))) {
          v++;
        }
        if (v == nk || !fol_ar_mul_ok(value, bounds[v].lo, &value) || fol_ar_big(value)) {
          valid = 0u;
          break;
        }
        mask |= (1ull << (bounds[v].lower - 1u)) | (1ull << (bounds[v].upper - 1u));
      }
      if (valid) {
        sum += value;
        valid = !fol_ar_big(sum);
      }
    }
    if (valid && nonlinear && sum == 0) {
      u32 out = 0u;
      core[out++] = from[i];
      for (u32 j = 0u; j < n; j++) {
        if ((mask >> j) & 1u) {
          core[out++] = from[j];
        }
      }
      return out;
    }
  }
  return 0u;
}

enum { FOL_AR_CHECK_FIXED = 1u, FOL_AR_CHECK_PRODUCT = 2u };

// Each bit denotes an original row. Only zero-constant rows with the
// indicated number of monomials can match a complete product identity.
typedef struct {
  u64 plus[FOL_AR_RVARS], minus[FOL_AR_RVARS], minus_two[FOL_AR_RVARS];
  u64 width[4], bound, strict, equation;
} FolArProductRows;

// Look for a (+ b) on the positive side of a bound. A folded term
// needs the corresponding equality in the core, in either orientation.
static u64 fol_ar_product_side(const FolArProductRows *rows, const FolArMono *keys, u32 nk,
                               u64 bounds, u32 a, u32 b, u64 *used, u64 *alias) {
  u64 pos = rows->plus[a], neg = rows->minus[a];
  u32 width = 2u;
  if (b < nk) {
    pos &= rows->plus[b];
    neg &= rows->minus[b];
    width++;
  }
  *alias = 0u;
  u64 direct = bounds & rows->width[width] & pos;
  if (direct) {
    return direct;
  }
  u64 eq = rows->equation & rows->width[width];
  bounds &= rows->width[2];
  for (u32 v = 0u; v < nk && bounds && eq; v++) {
    if (keys[v].deg == 1u && !((*used >> v) & 1u) && (bounds & rows->plus[v])) {
      u64 link = eq & ((pos & rows->minus[v]) | (neg & rows->plus[v]));
      if (link) {
        *used |= 1ull << v;
        *alias = link;
        return bounds & rows->plus[v];
      }
    }
  }
  return 0u;
}

static u32 fol_ar_product_core(const FolArPoly *p, const FolArMono *keys, u32 nk,
                               const FolArLin *rows, const u32 *from, u32 n, u32 *core) {
  FolArProductRows r = {0};
  for (u32 i = 0u; i < n; i++) {
    const FolArLin *l = &rows[i];
    if (p[from[i]].s != FOL_AR_INT || l->k || l->n > 3u || l->rel == FOL_AR_REL_NE) {
      continue;
    }
    u64 bit = 1ull << i;
    r.width[l->n] |= bit;
    if (l->rel == FOL_AR_REL_EQ) {
      r.equation |= bit;
    } else {
      r.bound |= bit;
      if (l->rel == FOL_AR_REL_GT) {
        r.strict |= bit;
      }
    }
    for (u32 j = 0u; j < l->n; j++) {
      if (l->a[j] == 1) {
        r.plus[l->v[j]] |= bit;
      } else if (l->a[j] == -1) {
        r.minus[l->v[j]] |= bit;
      } else if (l->a[j] == -2) {
        r.minus_two[l->v[j]] |= bit;
      }
    }
  }
  u64 signs = r.bound & r.width[1];
  for (u32 v = 0u; v < nk; v++) {
    if (keys[v].deg != 2u || !(r.bound & r.minus[v])) {
      continue;
    }
    for (u32 side = 0u; side < 2u; side++) {
      Term a = keys[v].at[side], b = keys[v].at[1u - side];
      u32 y = nk, q = nk, yy = nk;
      for (u32 j = 0u; j < nk; j++) {
        if (keys[j].deg == 1u) {
          if (term_eq_struct(keys[j].at[0], a)) {
            y = j;
          }
          if (term_eq_struct(keys[j].at[0], b)) {
            q = j;
          }
        } else if (keys[j].deg == 2u && term_eq_struct(keys[j].at[0], a) &&
                   term_eq_struct(keys[j].at[1], a)) {
          yy = j;
        }
      }
      if (y == nk || q == nk || y == q || !(signs & r.plus[y])) {
        continue;
      }
      u64 negative = r.strict & r.width[1] & r.minus[v];
      if (negative && (signs & r.plus[q])) {
        core[0] = from[__builtin_ctzll(signs & r.plus[y])];
        core[1] = from[__builtin_ctzll(signs & r.plus[q])];
        core[2] = from[__builtin_ctzll(negative)];
        return 3u;
      }
      // y >= 0, m >= y, q+y >= 2m imply y*q >= y*y.
      // The other two rows assert y*y > x >= y*q.
      u64 upper = r.bound & r.width[2] & r.minus[v];
      if (yy == nk || !upper) {
        continue;
      }
      for (u32 m = 0u; m < nk; m++) {
        u64 order = r.bound & r.width[2] & r.plus[m] & r.minus[y];
        if (keys[m].deg != 1u || m == q || !order || !(r.bound & r.minus_two[m])) {
          continue;
        }
        u64 used = (1ull << y) | (1ull << q) | (1ull << m);
        u64 sum_eq;
        u64 sum = fol_ar_product_side(&r, keys, nk, r.bound & r.minus_two[m], y, q, &used, &sum_eq);
        if (!sum) {
          continue;
        }
        for (u32 x = 0u; x < nk; x++) {
          if (keys[x].deg != 1u || ((used >> x) & 1u) || !(upper & r.plus[x])) {
            continue;
          }
          u64 taken = used | (1ull << x), square_eq;
          u64 square = fol_ar_product_side(&r, keys, nk, r.strict & r.minus[x], yy, nk,
                                            &taken, &square_eq);
          if (square) {
            core[0] = from[__builtin_ctzll(signs & r.plus[y])];
            core[1] = from[__builtin_ctzll(order)];
            core[2] = from[__builtin_ctzll(sum)];
            core[3] = from[__builtin_ctzll(square)];
            core[4] = from[__builtin_ctzll(upper & r.plus[x])];
            u32 out = 5u;
            if (square_eq) {
              core[out++] = from[__builtin_ctzll(square_eq)];
            }
            if (sum_eq) {
              core[out++] = from[__builtin_ctzll(sum_eq)];
            }
            return out;
          }
        }
      }
    }
  }
  return 0u;
}

static u32 fol_ar_refute(const FolLit *lits, u32 n, u32 *core, u8 modes) {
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
  if (r == 0 && (modes & FOL_AR_CHECK_FIXED)) {
    out = fol_ar_fixed(P, keys, nk, L, from, nl, core);
    if (out) {
      goto done;
    }
  }
  u32 original_nk = nk, original_nl = nl;
  if (r == 0 && fol_ar_products(P, rel, keys, &nk, ksort, L, from, &nl)) {
    S.nv = nk;
    for (u32 v = 0; v < nk; v++) {
      S.vint[v] = (u8)(ksort[v] == FOL_AR_INT);
    }
    all = (nl == 64u) ? ~0ull : ((1ull << nl) - 1u);
    r = fol_ar_refute_mask(&S, L, nl, all, &cr);
  }
  if (r == 0 && (modes & FOL_AR_CHECK_PRODUCT)) {
    out = fol_ar_product_core(P, keys, original_nk, L, from, original_nl, core);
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

fn u32 fol_arith_refute(const FolLit *lits, u32 n, u32 *core) {
  return fol_ar_refute(lits, n, core, 0u);
}

// --- theory instantiation (Vampire's thi) -------------------------------------
//
// Inferences/TheoryInstAndSimp.cpp: T[X] | C[X] gives C[t] when the pure
// theory literals T, negated, hold at X = t; Vampire asks Z3 for t, here
// Fourier-Motzkin elimination with back-substitution finds it. The literals
// read are the linear ones (a pure literal with a product of variables is
// left in C). Back substitution tries values near zero, and an assignment
// is kept only when every negated literal evaluates true at it.

#define FOL_THI_VARS 6u
#define FOL_THI_ROWS 96u

typedef struct {
  FolArNum a[FOL_THI_VARS];
  FolArNum k;
  u8       rel;   // sum a[j] x[j] + k rel 0
} FolThiRow;

static void fol_thi_zero(FolThiRow *r, int s) {
  for (u32 j = 0; j < FOL_THI_VARS; j++) {
    r->a[j] = (FolArNum){s, 0, 1};
  }
  r->k = (FolArNum){s, 0, 1};
}

// d += f * x over the first nv coefficients and the constant.
static int fol_thi_axpy(FolThiRow *d, const FolThiRow *x, const FolArNum *f, u32 nv) {
  FolArNum t;
  for (u32 j = 0; j < nv; j++) {
    if (!fol_ar_mul(&x->a[j], f, &t) || !fol_ar_add(&d->a[j], &t, &d->a[j])) {
      return 0;
    }
  }
  return fol_ar_mul(&x->k, f, &t) && fol_ar_add(&d->k, &t, &d->k);
}

// k + sum_{j < upto} a[j] val[j].
static int fol_thi_rest(const FolThiRow *r, const FolArNum *val, u32 upto, FolArNum *out) {
  *out = r->k;
  FolArNum t;
  for (u32 j = 0; j < upto; j++) {
    if (!fol_ar_mul(&r->a[j], &val[j], &t) || !fol_ar_add(out, &t, out)) {
      return 0;
    }
  }
  return 1;
}

static int fol_thi_holds(u8 rel, const FolArNum *x) {
  switch (rel) {
    case FOL_AR_REL_EQ: return x->n == 0;
    case FOL_AR_REL_GE: return x->n >= 0;
    case FOL_AR_REL_GT: return x->n > 0;
    default:            return x->n != 0;
  }
}

// a - b compared with 0: -1, 0, 1, or 2 on overflow.
static int fol_thi_cmp(const FolArNum *a, const FolArNum *b) {
  fol_ar_i128 x, y;
  if (!fol_ar_mul_ok(a->n, b->d, &x) || !fol_ar_mul_ok(b->n, a->d, &y)) {
    return 2;
  }
  return (x < y) ? -1 : (x > y) ? 1 : 0;
}

// a / b; 0 on overflow or when b is 0.
static int fol_thi_div(const FolArNum *a, const FolArNum *b, int s, FolArNum *out) {
  FolArNum inv;
  if (b->n == 0 || !fol_ar_make(s, b->d, b->n, &inv)) {
    return 0;
  }
  return fol_ar_mul(a, &inv, out);
}

static fol_ar_i128 fol_thi_floor(const FolArNum *x) {
  return fol_ar_floor_div(x->n, x->d);
}

static fol_ar_i128 fol_thi_ceil(const FolArNum *x) {
  return -fol_ar_floor_div(-x->n, x->d);
}

// Whether value v of variable j stays within lo and hi and off every
// excluded value.
static int fol_thi_ok(const FolArNum *v, const FolArNum *lo, u8 lo_on, u8 lo_strict,
                      const FolArNum *hi, u8 hi_on, u8 hi_strict, const FolArNum *ex, u32 nex) {
  if (lo_on) {
    int c = fol_thi_cmp(v, lo);
    if (c == 2 || c < 0 || (c == 0 && lo_strict)) {
      return 0;
    }
  }
  if (hi_on) {
    int c = fol_thi_cmp(v, hi);
    if (c == 2 || c > 0 || (c == 0 && hi_strict)) {
      return 0;
    }
  }
  for (u32 e = 0; e < nex; e++) {
    if (fol_thi_cmp(v, &ex[e]) == 0) {
      return 0;
    }
  }
  return 1;
}

// A solution of rows[0..nr) over nv variables (of sorts vs), in val; 0
// when none is found, the system included when it has none.
static int fol_thi_solve(const FolThiRow *rows, u32 nr, u32 nv, const int *vs, FolArNum *val) {
  FolThiRow *lev = (FolThiRow *)malloc((size_t)(nv + 1u) * FOL_THI_ROWS * sizeof *lev);
  u32        cnt[FOL_THI_VARS + 1u];
  if (lev == NULL) {
    return 0;
  }
  int ok = 0;
  g_fol_ar_fail = 0u;
  // Level nv holds the comparisons and equations; level j < nv the system
  // with x_j..x_{nv-1} eliminated.
  FolThiRow *top = lev + (size_t)nv * FOL_THI_ROWS;
  cnt[nv] = 0u;
  for (u32 i = 0; i < nr; i++) {
    if (rows[i].rel != FOL_AR_REL_NE) {
      top[cnt[nv]++] = rows[i];
    }
  }
  for (u32 j = nv; j-- > 0u;) {
    const FolThiRow *cur = lev + (size_t)(j + 1u) * FOL_THI_ROWS;
    FolThiRow       *nxt = lev + (size_t)j * FOL_THI_ROWS;
    u32              n = 0u, eq = cnt[j + 1u];
    for (u32 i = 0; i < cnt[j + 1u]; i++) {
      if (cur[i].a[j].n == 0) {
        if (n == FOL_THI_ROWS) {
          goto done;
        }
        nxt[n++] = cur[i];
      } else if (cur[i].rel == FOL_AR_REL_EQ && eq == cnt[j + 1u]) {
        eq = i;
      }
    }
    for (u32 i = 0; i < cnt[j + 1u]; i++) {
      if (cur[i].a[j].n == 0 || i == eq) {
        continue;
      }
      if (eq < cnt[j + 1u]) {
        FolArNum f;
        if (n == FOL_THI_ROWS || !fol_thi_div(&cur[i].a[j], &cur[eq].a[j], cur[i].a[j].s, &f)) {
          goto done;
        }
        f.n = -f.n;
        nxt[n] = cur[i];
        if (!fol_thi_axpy(&nxt[n], &cur[eq], &f, j + 1u)) {
          goto done;
        }
        nxt[n].a[j] = (FolArNum){cur[i].a[j].s, 0, 1};
        n++;
        continue;
      }
      if (cur[i].a[j].n < 0) {
        continue;
      }
      for (u32 u = 0; u < cnt[j + 1u]; u++) {
        if (cur[u].a[j].n >= 0) {
          continue;
        }
        FolArNum fl, fu;
        if (n == FOL_THI_ROWS || !fol_ar_make(cur[i].a[j].s, cur[i].a[j].d, cur[i].a[j].n, &fl) ||
            !fol_ar_make(cur[u].a[j].s, cur[u].a[j].d, -cur[u].a[j].n, &fu)) {
          goto done;
        }
        fol_thi_zero(&nxt[n], cur[i].a[j].s);
        if (!fol_thi_axpy(&nxt[n], &cur[i], &fl, j + 1u) || !fol_thi_axpy(&nxt[n], &cur[u], &fu, j + 1u)) {
          goto done;
        }
        nxt[n].a[j] = (FolArNum){cur[i].a[j].s, 0, 1};
        nxt[n].rel = (cur[i].rel == FOL_AR_REL_GT || cur[u].rel == FOL_AR_REL_GT) ? FOL_AR_REL_GT
                                                                                 : FOL_AR_REL_GE;
        n++;
      }
    }
    cnt[j] = n;
  }
  for (u32 i = 0; i < cnt[0]; i++) {
    if (!fol_thi_holds(lev[i].rel, &lev[i].k)) {
      goto done;
    }
  }
  for (u32 j = 0; j < nv; j++) {
    const FolThiRow *cur = lev + (size_t)(j + 1u) * FOL_THI_ROWS;
    int      s = vs[j];
    FolArNum lo = {s, 0, 1}, hi = {s, 0, 1}, fix = {s, 0, 1};
    u8       lo_on = 0u, hi_on = 0u, lo_strict = 0u, hi_strict = 0u, fix_on = 0u;
    FolArNum ex[FOL_THI_ROWS];
    u32      nex = 0u;
    for (u32 i = 0; i < cnt[j + 1u] + nr; i++) {
      const FolThiRow *r = (i < cnt[j + 1u]) ? &cur[i] : &rows[i - cnt[j + 1u]];
      if (r->a[j].n == 0 || (i >= cnt[j + 1u] && r->rel != FOL_AR_REL_NE)) {
        continue;
      }
      u8 last = 1u;
      for (u32 h = j + 1u; h < nv; h++) {
        last &= (r->a[h].n == 0);
      }
      if (!last) {
        continue;
      }
      FolArNum rest, b;
      if (!fol_thi_rest(r, val, j, &rest) || !fol_thi_div(&rest, &r->a[j], s, &b)) {
        goto done;
      }
      b.n = -b.n;
      switch (r->rel) {
        case FOL_AR_REL_EQ:
          fix = b;
          fix_on = 1u;
          break;
        case FOL_AR_REL_NE:
          if (nex < FOL_THI_ROWS) {
            ex[nex++] = b;
          }
          break;
        default: {
          u8 strict = (r->rel == FOL_AR_REL_GT);
          if (r->a[j].n > 0) {
            int c = lo_on ? fol_thi_cmp(&b, &lo) : 1;
            if (c == 2) {
              goto done;
            }
            if (c > 0 || (c == 0 && strict)) {
              lo = b;
              lo_strict = strict;
            }
            lo_on = 1u;
          } else {
            int c = hi_on ? fol_thi_cmp(&b, &hi) : -1;
            if (c == 2) {
              goto done;
            }
            if (c < 0 || (c == 0 && strict)) {
              hi = b;
              hi_strict = strict;
            }
            hi_on = 1u;
          }
          break;
        }
      }
    }
    if (fix_on) {
      if (s == FOL_AR_INT && fix.d != 1) {
        goto done;
      }
      val[j] = fix;
      continue;
    }
    // The integer nearest 0 in the bounds, then its neighbours; between two
    // close rational bounds their midpoint.
    fol_ar_i128 base = 0;
    if (lo_on && (fol_thi_cmp(&lo, &(FolArNum){s, 0, 1}) > 0 ||
                  (lo_strict && lo.n == 0))) {
      base = lo_strict ? fol_thi_floor(&lo) + 1 : fol_thi_ceil(&lo);
    } else if (hi_on && (fol_thi_cmp(&hi, &(FolArNum){s, 0, 1}) < 0 ||
                         (hi_strict && hi.n == 0))) {
      base = hi_strict ? fol_thi_ceil(&hi) - 1 : fol_thi_floor(&hi);
    }
    u8 found = 0u;
    for (u32 t = 0; t <= 2u * nex + 2u && !found; t++) {
      fol_ar_i128 off = (fol_ar_i128)((t + 1u) / 2u);
      FolArNum v = {s, (t % 2u == 1u) ? base + off : base - off, 1};
      found = fol_thi_ok(&v, &lo, lo_on, lo_strict, &hi, hi_on, hi_strict, ex, nex);
      if (found) {
        val[j] = v;
      }
    }
    if (!found && s != FOL_AR_INT && lo_on && hi_on) {
      FolArNum m;
      if (fol_ar_add(&lo, &hi, &m) && fol_ar_make(s, m.n, m.d * 2, &m) &&
          fol_thi_ok(&m, &lo, lo_on, lo_strict, &hi, hi_on, hi_strict, ex, nex)) {
        val[j] = m;
        found = 1u;
      }
    }
    if (!found) {
      goto done;
    }
  }
  ok = 1;
  for (u32 i = 0; i < nr && ok; i++) {
    FolArNum x;
    ok = fol_thi_rest(&rows[i], val, nv, &x) && fol_thi_holds(rows[i].rel, &x);
  }
done:
  free(lev);
  return ok && !g_fol_ar_fail;
}

// Literal l as a linear row over the variables xs (added as met, at most
// FOL_THI_VARS), its relation negated when neg; 0 when it is not a linear
// literal of arithmetic over variables and numerals.
static int fol_thi_row(FolLit l, u8 neg, Term *xs, u32 *nx, int *vs, FolThiRow *r) {
  FolArPoly *p = (FolArPoly *)malloc(sizeof *p);
  u8 rel;
  if (p == NULL || fol_ar_lit_poly(l, p, &rel) != 2) {
    free(p);
    return 0;
  }
  int s = p->s;
  fol_thi_zero(r, s);
  FolArNum sgn = {s, neg && (rel == FOL_AR_REL_GE || rel == FOL_AR_REL_GT) ? -1 : 1, 1};
  int ok = 1;
  for (u32 i = 0; i < p->n && ok; i++) {
    const FolArMono *m = &p->m[i];
    FolArNum c;
    ok = fol_ar_mul(&m->c, &sgn, &c);
    if (!ok) {
      break;
    }
    if (m->deg == 0u) {
      r->k = c;
      continue;
    }
    if (m->deg != 1u || term_tag(m->at[0]) != TAG_FVR || term_ext(m->at[0]) >= FOL_MAX_VAR) {
      ok = 0;
      break;
    }
    u32 j = 0u;
    while (j < *nx && term_ext(xs[j]) != term_ext(m->at[0])) {
      j++;
    }
    if (j == *nx) {
      if (*nx == FOL_THI_VARS) {
        ok = 0;
        break;
      }
      xs[(*nx)++] = m->at[0];
      vs[j] = s;
    } else if (vs[j] != s) {
      ok = 0;
      break;
    }
    r->a[j] = c;
  }
  free(p);
  if (!ok) {
    return 0;
  }
  // not(p >= 0) is -p > 0, not(p > 0) is -p >= 0.
  static const u8 negrel[] = {FOL_AR_REL_NE, FOL_AR_REL_GT, FOL_AR_REL_GE, FOL_AR_REL_EQ};
  r->rel = neg ? negrel[rel] : rel;
  return 1;
}

// X != t with X a variable outside t: the variable, else 0.
static Term fol_thi_xeq(FolLit l) {
  Term a = l.atom;
  if (l.sign != 1u || term_tag(a) != TAG_CTR || !fol_ar_eq(a)) {
    return 0;
  }
  for (u32 side = 0; side < 2u; side++) {
    Term x = term_ctr_at(a, side), t = term_ctr_at(a, 1u - side);
    if (term_tag(x) == TAG_FVR && term_tag(t) != TAG_FVR && !fol_ar_occurs(t, x, 0u)) {
      return x;
    }
  }
  return 0;
}

// The literals of c that theory instantiation takes: the pure ones that are
// not trivial (selectTheoryLiterals) and that the mode lets through
// (filterLiterals). Their number.
static u32 fol_thi_select(const FolClause *c, u8 mode, const u8 *pure, u8 *sel) {
  // TheoryInstAndSimp::selectTrivialLiterals: X != t stays out unless X
  // occurs in a non-trivial pure literal, transitively.
  u32 n = c->n_lits;
  u8  triv[FOL_MAX_LITS], check[FOL_MAX_LITS];
  for (u32 i = 0; i < n; i++) {
    triv[i] = pure[i] && fol_thi_xeq(c->lits[i]) != 0;
    check[i] = pure[i] && !triv[i];
  }
  for (u8 more = 1u; more;) {
    more = 0u;
    u8 next[FOL_MAX_LITS] = {0};
    for (u32 i = 0; i < n; i++) {
      if (!triv[i]) {
        continue;
      }
      Term x = fol_thi_xeq(c->lits[i]);
      for (u32 j = 0; j < n && triv[i]; j++) {
        if (check[j] && fol_ar_occurs(c->lits[j].atom, x, 0u)) {
          triv[i] = 0u;
          next[i] = 1u;
          more = 1u;
        }
      }
    }
    memcpy(check, next, sizeof check);
  }
  // Options::TheoryInstSimp: all, strong (no positive equation), neg_eq,
  // overlap (sharing a variable with a strong literal).
  for (u32 i = 0; i < n; i++) {
    u8 eq = fol_atom_is_eq(c->lits[i].atom);
    u8 strong = !eq || c->lits[i].sign == 1u;
    sel[i] = pure[i] && !triv[i] && (mode == 1u || mode == 4u || (mode == 2u && strong) ||
                                     (mode == 3u && eq && c->lits[i].sign == 1u));
  }
  if (mode == 4u) {
    Term sv[FOL_THI_VARS * 4u];
    u32  nsv = 0u;
    for (u32 i = 0; i < n; i++) {
      if (sel[i] && (!fol_atom_is_eq(c->lits[i].atom) || c->lits[i].sign == 1u)) {
        u32 k = 0u;
        Term tmp[8];
        fol_ar_vars(c->lits[i].atom, tmp, &k, 0u);
        for (u32 q = 0; q < k && nsv < FOL_THI_VARS * 4u; q++) {
          sv[nsv++] = tmp[q];
        }
      }
    }
    for (u32 i = 0; i < n; i++) {
      u8 hit = 0u;
      for (u32 q = 0; q < nsv && sel[i] && !hit; q++) {
        hit = (u8)fol_ar_occurs(c->lits[i].atom, sv[q], 0u);
      }
      sel[i] = sel[i] && hit;
    }
  }
  u32 ns = 0u;
  for (u32 i = 0; i < n; i++) {
    ns += sel[i];
  }
  return ns;
}

// TheoryInstAndSimp::isPure: an arithmetic literal over variables, numerals
// and operations, products of variables included.
static u8 fol_ar_pure_term(Term t, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return 1u;
  }
  if (fol_ar_sym_of(t) == NULL || depth > FOL_AR_DEPTH) {
    return 0u;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!fol_ar_pure_term(term_ctr_at(t, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 fol_ar_pure(FolLit l) {
  Term a = l.atom;
  if (term_tag(a) != TAG_CTR) {
    return 0u;
  }
  if (!fol_arith_pred(a) &&
      !(fol_ar_eq(a) && (fol_sorted() || fol_ar_sym_of(term_ctr_at(a, 0u)) != NULL ||
                         fol_ar_sym_of(term_ctr_at(a, 1u)) != NULL))) {
    return 0u;
  }
  return fol_ar_pure_term(term_ctr_at(a, 0u), 0u) &&
         (term_ctr_n(a) < 2u || fol_ar_pure_term(term_ctr_at(a, 1u), 0u));
}

fn FolClause *fol_arith_thi(const FolClause *c, u8 mode) {
  if (c == NULL || mode == 0u || mode > 4u || !fol_arith_on() || c->n_lits > FOL_MAX_LITS) {
    return NULL;
  }
  u32 n = c->n_lits;
  u8  pure[FOL_MAX_LITS], sel[FOL_MAX_LITS];
  Term xs[FOL_THI_VARS];
  int  vs[FOL_THI_VARS];
  FolThiRow r;
  for (u32 i = 0; i < n; i++) {
    u32 nx = 0u;
    pure[i] = (u8)fol_thi_row(c->lits[i], 0u, xs, &nx, vs, &r);
  }
  u32 ns = fol_thi_select(c, mode, pure, sel);
  if (ns == 0u || ns > FOL_THI_ROWS) {
    return NULL;
  }
  FolThiRow *rows = (FolThiRow *)malloc((size_t)ns * sizeof *rows);
  if (rows == NULL) {
    return NULL;
  }
  u32 nx = 0u, nr = 0u;
  for (u32 i = 0; i < n; i++) {
    if (sel[i] && !fol_thi_row(c->lits[i], 1u, xs, &nx, vs, &rows[nr++])) {
      free(rows);
      return NULL;
    }
  }
  FolArNum val[FOL_THI_VARS];
  if (nx == 0u || !fol_thi_solve(rows, ns, nx, vs, val)) {
    free(rows);
    return NULL;
  }
  free(rows);
  FolSubst sub = {{0}};
  for (u32 j = 0; j < nx; j++) {
    Term t = fol_ar_num_term(&val[j]);
    if (t == 0) {
      return NULL;
    }
    sub.bindings[term_ext(xs[j])] = t;
  }
  FolClause *d = fol_clause_new(n - ns);
  if (d == NULL) {
    return NULL;
  }
  u32 k = 0u;
  for (u32 i = 0; i < n; i++) {
    if (!sel[i]) {
      d->lits[k].atom = fol_subst_apply(c->lits[i].atom, &sub);
      d->lits[k].sign = c->lits[i].sign;
      k++;
    }
  }
  return d;
}
