// Typed literals that no structure makes true together, by congruence closure
// over exact linear arithmetic. A variable stands for one unknown element of
// its sort. Every number is exact, and what does not fit a bound is left out,
// so a conflict found here is a conflict, and none found says nothing.

enum {
  PC_TH_HEADS  = 256,
  PC_TH_NODES  = 4096,
  PC_TH_MONOS  = 64,
  PC_TH_PRODS  = 512,       // products of unknowns
  PC_TH_FACTS  = 512,
  PC_TH_ROWS   = 256,
  PC_TH_COLS   = 48,
  PC_TH_SPLITS = 5,
  PC_TH_CASES  = 128,
  PC_TH_DEEP   = 1024,      // cases of a deep check
  PC_TH_WORK   = 400000,    // rows combined and terms compared
  PC_TH_BYTES  = 1 << 28,   // allocated
  PC_TH_CHOICE = 32,
  PC_TH_ALTS   = 3,
  PC_TH_BASE   = 16,        // bounds multiplied
  PC_TH_TIMES  = 96,        // products of them
};

// The sum of c[i] * x[i] and k, with the unknowns x (nodes) ascending.
typedef struct {
  int    n;
  int   *x;
  TaNum *c;
  TaNum  k;
} PcThPoly;

typedef struct {
  const char     *name;       // NULL for a variable and for the value of a sum
  I10Name        *var;
  const char     *sort;
  int             nargs;
  int            *args;
  int             next;       // the previous node with this name
  int             integral;   // an unknown with integer values only
  const PcThPoly *value;      // of an arithmetic term
} PcThNode;

typedef struct {
  const PcThPoly *p;          // p >= 0, or p > 0 when strict
  int             strict;
} PcThBound;

enum { PC_TH_NONE, PC_TH_ZERO, PC_TH_GE, PC_TH_GT };

typedef struct {
  const PcThPoly *p;
  int             kind;
} PcThFact;

// Cases that cover every value of the terms they name.
typedef struct {
  PcThFact fact[PC_TH_ALTS][PC_TH_ALTS];
  int      n;
} PcThChoice;

typedef struct {
  int a, b;
} PcThPair;

typedef struct {
  int node, neg;
} PcThPred;

// What a case split may change, apart from the terms.
typedef struct {
  int              *up;       // the classes of the other terms
  const PcThPoly  **solved;   // per unknown: its value, or NULL
  int               n, cap;   // nodes in both
  int               rounds;   // of products read again
  u64               taken;    // choices made
  PcThBound         bound[PC_TH_FACTS];
  int               nbound;
  int               conflict;
} PcThState;

typedef struct {
  PcThNode *node;
  int       nnode, cap;
  int       head[PC_TH_HEADS];
  int       bad;              // a term this theory does not read
  int       cases;            // cases tried
  int       work;
  size_t    held;             // allocated before
  int       deep;             // multiply bounds and split on integers
  int       degree;           // of the largest product
  int       nproduct;
  PcThChoice choice[PC_TH_CHOICE];
  int        nchoice;
  PcThPair  diff[PC_TH_FACTS];
  int       ndiff;
  PcThPred  pred[PC_TH_FACTS];
  int       npred;
  struct PcThRow *row[2];     // room for two systems of inequalities
  PcThState st;
} PcTheory;

static TaNum pc_th_num(long long n) {
  return (TaNum){TA_REAL, n, 1};
}

static int pc_th_calc(int op, TaNum a, TaNum b, TaNum *r) {
  TaNum v[2] = {a, b};
  return ta_eval(op, TA_REAL, v, r);
}

static PcThPoly *pc_th_poly(int n) {
  PcThPoly *p = i10_alloc(sizeof *p);
  p->x = i10_alloc((size_t)(n + 1) * sizeof *p->x);
  p->c = i10_alloc((size_t)(n + 1) * sizeof *p->c);
  p->k = pc_th_num(0);
  return p;
}

static PcThPoly *pc_th_const(TaNum k) {
  PcThPoly *p = pc_th_poly(0);
  p->k = k;
  p->k.s = TA_REAL;
  return p;
}

static PcThPoly *pc_th_unknown(int x) {
  PcThPoly *p = pc_th_poly(1);
  p->n = 1;
  p->x[0] = x;
  p->c[0] = pc_th_num(1);
  return p;
}

// p + c * q, or NULL when a number is too large.
static PcThPoly *pc_th_sum(const PcThPoly *p, TaNum c, const PcThPoly *q) {
  PcThPoly *r = pc_th_poly(p->n + q->n);
  TaNum t;
  if (!pc_th_calc(TA_PROD, c, q->k, &t) || !pc_th_calc(TA_SUM, p->k, t, &r->k)) {
    return NULL;
  }
  for (int i = 0, j = 0; i < p->n || j < q->n;) {
    TaNum v = pc_th_num(0);
    int x;
    if (j == q->n || (i < p->n && p->x[i] < q->x[j])) {
      x = p->x[i];
      v = p->c[i++];
    } else {
      x = q->x[j];
      if (!pc_th_calc(TA_PROD, c, q->c[j++], &v)) {
        return NULL;
      }
      if (i < p->n && p->x[i] == x && !pc_th_calc(TA_SUM, p->c[i++], v, &v)) {
        return NULL;
      }
    }
    if (v.n != 0) {
      r->x[r->n] = x;
      r->c[r->n++] = v;
    }
  }
  return r;
}

static PcThPoly *pc_th_minus(const PcThPoly *p, const PcThPoly *q) {
  return p && q ? pc_th_sum(p, pc_th_num(-1), q) : NULL;
}

// --- terms --------------------------------------------------------------------

static int pc_th_node(PcTheory *t, const I10Term *term);

static int pc_th_new(PcTheory *t, PcThNode n) {
  if (t->nnode == PC_TH_NODES) {
    t->bad = 1;
    return 0;
  }
  if (t->nnode == t->cap) {
    int cap = t->cap ? 2 * t->cap : 64;
    PcThNode *node = i10_alloc((size_t)cap * sizeof *node);
    if (t->nnode) {
      memcpy(node, t->node, (size_t)t->nnode * sizeof *node);
    }
    t->node = node;
    t->cap = cap;
  }
  t->node[t->nnode] = n;
  return t->nnode++;
}

static int pc_th_hash(const char *name) {
  return (int)(i10_hash(name) % PC_TH_HEADS);
}

// The node of name applied to args. An unknown of an arithmetic sort is its
// own value.
static int pc_th_apply(PcTheory *t, const char *name, const int *args, int n, const char *sort,
                       int integral) {
  int h = pc_th_hash(name);
  for (int i = t->head[h] - 1; i >= 0; i = t->node[i].next - 1) {
    const PcThNode *o = &t->node[i];
    if (o->nargs == n && !strcmp(o->name, name) &&
        (n == 0 || !memcmp(o->args, args, (size_t)n * sizeof *args))) {
      return i;
    }
  }
  int *own = i10_alloc((size_t)(n + 1) * sizeof *own);
  if (n) {
    memcpy(own, args, (size_t)n * sizeof *own);
  }
  int id = pc_th_new(t, (PcThNode){.name = name, .sort = sort, .nargs = n, .args = own,
                                   .next = t->head[h],
                                   .integral = integral || !strcmp(sort, "$int")});
  if (!t->bad) {
    t->head[h] = id + 1;
    if (ta_sort_ix(sort) >= 0) {
      t->node[id].value = pc_th_unknown(id);
    }
  }
  return id;
}

static int pc_th_value(PcTheory *t, const PcThPoly *p, const char *sort) {
  if (!p) {
    t->bad = 1;
    return 0;
  }
  if (p->n == 1 && p->k.n == 0 && p->c[0].n == 1 && p->c[0].d == 1 &&
      !strcmp(t->node[p->x[0]].sort, sort)) {
    return p->x[0];
  }
  return pc_th_new(t, (PcThNode){.sort = sort, .value = p});
}

static int pc_th_int_cmp(const void *a, const void *b) {
  return *(const int *)a - *(const int *)b;
}

static int pc_th_is_product(const PcThNode *o) {
  return o->name && !strcmp(o->name, "\x02*");
}

// The unknown x * y, a product of the factors of both in one order, or -1.
static int pc_th_times(PcTheory *t, int x, int y) {
  int f[2 * PC_TH_MONOS], n = 0, in[2] = {x, y};
  for (int i = 0; i < 2; i++) {
    const PcThNode *o = &t->node[in[i]];
    int product = pc_th_is_product(o);
    int k = product ? o->nargs : 1;
    if (n + k > PC_TH_MONOS) {
      return -1;
    }
    memcpy(f + n, product ? o->args : &in[i], (size_t)k * sizeof *f);
    n += k;
  }
  qsort(f, (size_t)n, sizeof *f, pc_th_int_cmp);
  if (t->nproduct == PC_TH_PRODS) {
    return -1;
  }
  int integral = t->node[x].integral && t->node[y].integral, before = t->nnode;
  int id = pc_th_apply(t, "\x02*", f, n, integral ? "$int" : "$real", integral);
  t->nproduct += t->nnode > before;
  return id;
}

static const PcThPoly *pc_th_product(PcTheory *t, const PcThPoly *p, const PcThPoly *q) {
  if (p->n > PC_TH_MONOS || q->n > PC_TH_MONOS || (long)p->n * q->n > PC_TH_MONOS) {
    return NULL;
  }
  PcThPoly *r = pc_th_sum(pc_th_const(pc_th_num(0)), p->k, q);
  PcThPoly *rest = pc_th_sum(p, pc_th_num(-1), pc_th_const(p->k));
  r = r && rest ? pc_th_sum(r, q->k, rest) : NULL;
  for (int i = 0; r && i < p->n; i++) {
    for (int j = 0; r && j < q->n; j++) {
      TaNum c;
      int x = pc_th_times(t, p->x[i], q->x[j]);
      r = !t->bad && x >= 0 && pc_th_calc(TA_PROD, p->c[i], q->c[j], &c) ? pc_th_sum(r, c, pc_th_unknown(x))
                                                             : NULL;
    }
  }
  return r;
}

static void pc_th_bound(PcTheory *t, PcThState *s, const PcThPoly *p, int strict) {
  if (!p || s->nbound == PC_TH_FACTS) {
    t->bad |= !p;
    return;
  }
  s->bound[s->nbound++] = (PcThBound){p, strict};
}

// Whether every value of p is an integer.
static int pc_th_integral(const PcTheory *t, const PcThPoly *p) {
  for (int i = 0; i < p->n; i++) {
    if (p->c[i].d != 1 || !t->node[p->x[i]].integral) {
      return 0;
    }
  }
  return p->k.d == 1;
}

// The largest integer q with q <= p, an unknown between p - 1 and p.
static const PcThPoly *pc_th_floor(PcTheory *t, const PcThPoly *p) {
  if (!p) {
    t->bad = 1;
    return NULL;
  }
  if (pc_th_integral(t, p)) {
    return p;
  }
  int arg = pc_th_value(t, p, "$real");
  if (t->bad) {
    return NULL;
  }
  int before = t->nnode;
  int q = pc_th_apply(t, "\x02" "floor", &arg, 1, "$int", 1);
  const PcThPoly *u = pc_th_unknown(q);
  if (!t->bad && q >= before) {
    PcThPoly *low = pc_th_minus(p, u);
    pc_th_bound(t, &t->st, low, 0);
    pc_th_bound(t, &t->st, low ? pc_th_minus(pc_th_const(pc_th_num(1)), low) : NULL, 1);
  }
  return u;
}

// a / b for a numeral b other than 0, rounded as the division op asks for,
// or NULL for a quotient this theory leaves unread.
static const PcThPoly *pc_th_quotient(PcTheory *t, int op, const PcThPoly *a, const PcThPoly *b) {
  TaNum inv;
  if (b->n || b->k.n == 0 || !pc_th_calc(TA_QUOT, pc_th_num(1), b->k, &inv)) {
    return NULL;
  }
  int up = (op == TA_QE || op == TA_RE) && inv.n < 0;
  if (up) {
    inv.n = -inv.n;
  }
  PcThPoly *q = pc_th_sum(pc_th_const(pc_th_num(0)), inv, a);
  if (!q || op == TA_QUOT) {
    return q;
  }
  const PcThPoly *f = pc_th_floor(t, q);
  return f && up ? pc_th_sum(pc_th_const(pc_th_num(0)), pc_th_num(-1), f) : f;
}

static const PcThPoly *pc_th_negated(const PcThPoly *p) {
  return p ? pc_th_sum(pc_th_const(pc_th_num(0)), pc_th_num(-1), p) : NULL;
}

// Adds a choice. A fact that is too large is left out of its case.
static void pc_th_choose(PcTheory *t, PcThChoice c) {
  if (t->nchoice < PC_TH_CHOICE) {
    t->choice[t->nchoice++] = c;
  }
}

static int pc_th_abs(PcTheory *t, const char *name, int arg, const char *sort) {
  const PcThPoly *a = t->node[arg].value;
  int before = t->nnode, id = pc_th_apply(t, name, &arg, 1, sort, pc_th_integral(t, a));
  if (!t->bad && id >= before) {
    const PcThPoly *u = pc_th_unknown(id), *up = pc_th_minus(u, a), *down = pc_th_sum(u, pc_th_num(1), a);
    pc_th_bound(t, &t->st, up, 0);
    pc_th_bound(t, &t->st, down, 0);
    pc_th_choose(t, (PcThChoice){.n = 2, .fact = {{{a, PC_TH_GE}, {up, PC_TH_ZERO}},
                                                  {{pc_th_negated(a), PC_TH_GE}, {down, PC_TH_ZERO}}}});
  }
  return id;
}

// The quotient of two terms by its defining property for a divisor b other
// than 0: a = q * b exactly, or up to a remainder of the sign of the op.
static int pc_th_divide(PcTheory *t, int op, const int *args, const char *sort) {
  int whole = op != TA_QUOT, before = t->nnode;
  int id = pc_th_apply(t, i10_fmt("\x03%s", k_ta_op[op].tptp), args, 2, sort, whole);
  if (t->bad || id < before) {
    return id;
  }
  const PcThPoly *a = t->node[args[0]].value, *b = t->node[args[1]].value;
  const PcThPoly *r = pc_th_minus(a, pc_th_product(t, pc_th_unknown(id), b));
  const PcThPoly *nb = pc_th_negated(b), *nr = pc_th_negated(r);
  if (!r) {
    return id;
  }
  if (!whole) {
    pc_th_choose(t, (PcThChoice){.n = 2, .fact = {{{b, PC_TH_ZERO}}, {{r, PC_TH_ZERO}}}});
    return id;
  }
  const PcThPoly *low = op == TA_QE ? r : nr, *high = op == TA_QE ? pc_th_minus(nb, r) : pc_th_minus(r, b);
  pc_th_choose(t, (PcThChoice){.n = 3, .fact = {{{b, PC_TH_ZERO}},
                                                {{b, PC_TH_GT}, {r, PC_TH_GE}, {pc_th_minus(b, r), PC_TH_GT}},
                                                {{nb, PC_TH_GT}, {low, PC_TH_GE}, {high, PC_TH_GT}}}});
  return id;
}

static int pc_th_remainder(PcTheory *t, const char *name, int op, const int *args, const char *sort) {
  const PcThPoly *a = t->node[args[0]].value, *b = t->node[args[1]].value;
  int before = t->nnode;
  int id = pc_th_apply(t, name, args, 2, sort, pc_th_integral(t, a) && pc_th_integral(t, b));
  if (!t->bad && id >= before) {
    int q = pc_th_divide(t, op == TA_RE ? TA_QE : TA_QF, args, sort);
    const PcThPoly *r = t->bad ? NULL : pc_th_minus(a, pc_th_product(t, pc_th_unknown(q), b));
    r = r ? pc_th_minus(pc_th_unknown(id), r) : NULL;
    if (r) {
      pc_th_choose(t, (PcThChoice){.n = 2, .fact = {{{b, PC_TH_ZERO}}, {{r, PC_TH_ZERO}}}});
    }
  }
  return id;
}

static int pc_th_arith(PcTheory *t, const I10Term *term, int op) {
  int args[2];
  if (term->nargs < 1 || term->nargs > 2) {
    t->bad = 1;
    return 0;
  }
  for (int i = 0; i < term->nargs; i++) {
    args[i] = pc_th_node(t, term->args[i]);
    if (t->bad || !t->node[args[i]].value) {
      t->bad = 1;
      return 0;
    }
  }
  const char *sort = te_check_term(term), *name = term->fun->name->base;
  const PcThPoly *a = t->node[args[0]].value, *b = term->nargs > 1 ? t->node[args[1]].value : NULL;
  const PcThPoly *r = NULL;
  switch (op) {
    case TA_SUM:
      r = pc_th_sum(a, pc_th_num(1), b);
      break;
    case TA_DIFF:
      r = pc_th_minus(a, b);
      break;
    case TA_NEG:
      r = pc_th_sum(pc_th_const(pc_th_num(0)), pc_th_num(-1), a);
      break;
    case TA_PROD:
      r = pc_th_product(t, a, b);
      break;
    case TA_TORAT:
      // Which rational an irrational number becomes is open.
      if (!strcmp(t->node[args[0]].sort, "$real") && a->n) {
        return pc_th_apply(t, name, args, 1, sort, 0);
      }
      r = a;
      break;
    case TA_TOREAL:
      r = a;
      break;
    case TA_FLOOR:
    case TA_TOINT:
      r = pc_th_floor(t, a);
      break;
    case TA_CEIL:
      r = pc_th_floor(t, pc_th_sum(pc_th_const(pc_th_num(0)), pc_th_num(-1), a));
      r = r ? pc_th_sum(pc_th_const(pc_th_num(0)), pc_th_num(-1), r) : NULL;
      break;
    case TA_QUOT:
    case TA_QE:
    case TA_QF:
      r = pc_th_quotient(t, op, a, b);
      if (!r && !t->bad) {
        return pc_th_divide(t, op, args, sort);
      }
      break;
    case TA_ABS:
      return pc_th_abs(t, name, args[0], sort);
    case TA_RE:
    case TA_RF:
      r = pc_th_quotient(t, op, a, b);
      if (!r && !t->bad) {
        return pc_th_remainder(t, name, op, args, sort);
      }
      r = r ? pc_th_minus(a, pc_th_sum(pc_th_const(pc_th_num(0)), b->k, r)) : NULL;
      break;
    case TA_TRUNC:
    case TA_ROUND: {
      ta_i128 q;
      TaNum v;
      if (!a->n && ta_round(op, &a->k, &q) && ta_make(TA_REAL, q, 1, &v)) {
        r = pc_th_const(v);
        break;
      }
      return pc_th_apply(t, name, args, 1, sort, 1);
    }
    default:
      return pc_th_apply(t, name, args, term->nargs, sort, 0);
  }
  return pc_th_value(t, r, sort);
}

static int pc_th_node(PcTheory *t, const I10Term *term) {
  if (t->bad) {
    return 0;
  }
  if (term->var) {
    for (int i = 0; i < t->nnode; i++) {
      if (t->node[i].var && i10_cmp_name(t->node[i].var, term->var) == 0) {
        return i;
      }
    }
    const char *sort = te_var_sort(term->var);
    int id = pc_th_new(t, (PcThNode){.var = term->var, .sort = sort,
                                     .integral = !strcmp(sort, "$int")});
    if (!t->bad && ta_sort_ix(sort) >= 0) {
      t->node[id].value = pc_th_unknown(id);
    }
    return id;
  }
  const char *name = term->fun->name->base;
  if (term->fool != I10X_PLAIN || term->fun->pred) {
    t->bad = 1;
    return 0;
  }
  if (name[0] == '\x01') {
    TaNum v = ta_read_num(name + 1);
    return pc_th_value(t, pc_th_const(v), k_ta_sort[v.s]);
  }
  if (name[0] == '\x03') {
    return pc_th_arith(t, term, ta_op_ix(name + 1));
  }
  int *args = i10_alloc((size_t)(term->nargs + 1) * sizeof *args);
  for (int i = 0; i < term->nargs; i++) {
    args[i] = pc_th_node(t, term->args[i]);
  }
  const TeSym *sym = te_sym_find(name);
  return t->bad ? 0 : pc_th_apply(t, name, args, term->nargs, sym ? sym->res : "$i", 0);
}

// --- closure ------------------------------------------------------------------

static int pc_th_find(const PcThState *s, int x) {
  while (s->up[x] != x) {
    x = s->up[x];
  }
  return x;
}

// p with every solved unknown replaced by its value.
static const PcThPoly *pc_th_reduce(const PcThState *s, const PcThPoly *p) {
  const PcThPoly *r = p;
  for (int i = 0; r && i < p->n; i++) {
    const PcThPoly *v = s->solved[p->x[i]];
    if (v) {
      const PcThPoly *d = pc_th_minus(v, pc_th_unknown(p->x[i]));
      r = d ? pc_th_sum(r, p->c[i], d) : NULL;
    }
  }
  return r;
}

static int pc_th_has_solved(const PcThState *s, const PcThPoly *p) {
  for (int i = 0; i < p->n; i++) {
    if (s->solved[p->x[i]]) {
      return 1;
    }
  }
  return 0;
}

// Fractions are kept in lowest terms.
static int pc_th_same_num(const TaNum *a, const TaNum *b) {
  return a->n == b->n && a->d == b->d;
}

static int pc_th_same(const PcThPoly *p, const PcThPoly *q) {
  int same = p->n == q->n && pc_th_same_num(&p->k, &q->k);
  for (int i = 0; i < p->n && same; i++) {
    same = p->x[i] == q->x[i] && pc_th_same_num(&p->c[i], &q->c[i]);
  }
  return same;
}

static int pc_th_equal(const PcTheory *t, const PcThState *s, int a, int b) {
  if (a == b) {
    return 1;
  }
  const PcThPoly *p = t->node[a].value, *q = t->node[b].value;
  if (p && q && !pc_th_has_solved(s, p) && !pc_th_has_solved(s, q)) {
    return pc_th_same(p, q);
  }
  if (p && q) {
    const PcThPoly *d = pc_th_minus(p, q);
    d = d ? pc_th_reduce(s, d) : NULL;
    return d && d->n == 0 && d->k.n == 0;
  }
  return !p && !q && pc_th_find(s, a) == pc_th_find(s, b);
}

// The positive factor that gives p integer coefficients without a common
// divisor. 0 when p has no unknown or a number is too large.
static int pc_th_scale(const PcThPoly *p, TaNum *f) {
  ta_i128 den = 1, num = 0;
  for (int i = 0; i < p->n; i++) {
    ta_i128 a = den, b = p->c[i].d;
    while (b != 0) {
      ta_i128 r = a % b;
      a = b;
      b = r;
    }
    if (!ta_mul_ok(den / a, p->c[i].d, &den)) {
      return 0;
    }
  }
  for (int i = 0; i < p->n; i++) {
    ta_i128 v;
    if (!ta_mul_ok(ta_abs(p->c[i].n), den / p->c[i].d, &v)) {
      return 0;
    }
    while (v != 0) {
      ta_i128 r = num % v;
      num = v;
      v = r;
    }
  }
  return num != 0 && ta_make(TA_REAL, den, num, f);
}

static int pc_th_unknowns_integral(const PcTheory *t, const PcThPoly *p) {
  for (int i = 0; i < p->n; i++) {
    if (!t->node[p->x[i]].integral) {
      return 0;
    }
  }
  return 1;
}

// The unknown to solve p = 0 for: one that no product of p has as a factor
// and that is no product, so that its value can replace it in products. Else
// the longest product: a factor would come back in its own value.
static int pc_th_pivot(const PcTheory *t, const PcThPoly *p) {
  int longest = 0;
  for (int i = 0; i < p->n; i++) {
    int ok = !pc_th_is_product(&t->node[p->x[i]]);
    int best = pc_th_is_product(&t->node[p->x[longest]]) ? t->node[p->x[longest]].nargs : 0;
    longest = !ok && t->node[p->x[i]].nargs > best ? i : longest;
    for (int j = 0; j < p->n && ok; j++) {
      const PcThNode *o = &t->node[p->x[j]];
      for (int k = 0; k < o->nargs && ok && pc_th_is_product(o); k++) {
        ok = o->args[k] != p->x[i];
      }
    }
    if (ok) {
      return i;
    }
  }
  return longest;
}

// p = 0. Returns whether that is new.
static int pc_th_solve(const PcTheory *t, PcThState *s, const PcThPoly *p) {
  p = p ? pc_th_reduce(s, p) : NULL;
  if (!p) {
    return 0;
  }
  if (p->n == 0) {
    s->conflict |= p->k.n != 0;
    return 0;
  }
  TaNum f, k;
  if (pc_th_unknowns_integral(t, p) && pc_th_scale(p, &f) && pc_th_calc(TA_PROD, f, p->k, &k) &&
      k.d != 1) {
    s->conflict = 1;
    return 0;
  }
  int at = pc_th_pivot(t, p), x = p->x[at];
  if (s->solved[x] || !pc_th_calc(TA_QUOT, pc_th_num(-1), p->c[at], &f)) {
    return 0;
  }
  const PcThPoly *v = pc_th_sum(pc_th_unknown(x), f, p);
  if (!v) {
    return 0;
  }
  s->solved[x] = v;
  for (int i = 0; i < t->nnode; i++) {
    if (i != x && s->solved[i]) {
      const PcThPoly *r = pc_th_reduce(s, s->solved[i]);
      if (r) {
        s->solved[i] = r;
      }
    }
  }
  return 1;
}

static int pc_th_join(const PcTheory *t, PcThState *s, int a, int b) {
  const PcThPoly *p = t->node[a].value, *q = t->node[b].value;
  if (p && q) {
    return pc_th_solve(t, s, pc_th_minus(p, q));
  }
  if (p || q) {
    return 0;
  }
  a = pc_th_find(s, a);
  b = pc_th_find(s, b);
  s->up[a] = b;
  return a != b;
}

static int pc_th_congruent(const PcTheory *t, const PcThState *s, const PcThNode *a,
                           const PcThNode *b) {
  if (a->nargs != b->nargs || strcmp(a->name, b->name) != 0) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_th_equal(t, s, a->args[i], b->args[i])) {
      return 0;
    }
  }
  return 1;
}

// Makes room in the state for the nodes added since.
static void pc_th_grow(const PcTheory *t, PcThState *s) {
  if (t->nnode > s->cap) {
    int cap = 2 * t->nnode;
    int *up = i10_alloc((size_t)cap * sizeof *up);
    const PcThPoly **solved = i10_alloc((size_t)cap * sizeof *solved);
    if (s->n) {
      memcpy(up, s->up, (size_t)s->n * sizeof *up);
      memcpy(solved, s->solved, (size_t)s->n * sizeof *solved);
    }
    s->up = up;
    s->solved = solved;
    s->cap = cap;
  }
  for (; s->n < t->nnode; s->n++) {
    s->up[s->n] = s->n;
    s->solved[s->n] = NULL;
  }
}

static int pc_th_degree(const PcTheory *t, const PcThPoly *p) {
  int d = p->n > 0;
  for (int i = 0; i < p->n; i++) {
    const PcThNode *o = &t->node[p->x[i]];
    if (pc_th_is_product(o) && o->nargs > d) {
      d = o->nargs;
    }
  }
  return d;
}

// Multiplies out each product with a solved factor. Returns whether that
// says something new.
static int pc_th_remultiply(PcTheory *t, PcThState *s) {
  int changed = 0, n = t->nnode;
  for (int i = 0; i < n && !s->conflict && s->rounds < 64; i++) {
    int solved = 0;
    for (int j = 0; j < t->node[i].nargs && pc_th_is_product(&t->node[i]); j++) {
      solved |= s->solved[t->node[i].args[j]] != NULL;
    }
    const PcThPoly *r = solved ? pc_th_const(pc_th_num(1)) : NULL;
    for (int j = 0; r && j < t->node[i].nargs; j++) {
      const PcThPoly *v = pc_th_reduce(s, pc_th_unknown(t->node[i].args[j]));
      r = v ? pc_th_product(t, r, v) : NULL;
    }
    if (t->bad) {
      return 0;
    }
    pc_th_grow(t, s);
    if (r && pc_th_degree(t, r) <= t->degree + 2 &&
        pc_th_solve(t, s, pc_th_minus(pc_th_unknown(i), r))) {
      changed = 1;
      s->rounds++;
    }
  }
  return changed;
}

static void pc_th_close(PcTheory *t, PcThState *s) {
  pc_th_grow(t, s);
  for (int changed = 1; changed && !s->conflict && !t->bad;) {
    changed = t->degree > 0 && pc_th_remultiply(t, s);
    // Products of equal factors come from multiplying them out again.
    for (int i = 0; i < t->nnode && !s->conflict; i++) {
      const PcThNode *a = &t->node[i];
      int same = a->name && a->nargs && !pc_th_is_product(a) ? a->next - 1 : -1;
      for (int j = same; j >= 0 && --t->work > 0; j = t->node[j].next - 1) {
        if (pc_th_congruent(t, s, a, &t->node[j]) && !pc_th_equal(t, s, i, j)) {
          changed |= pc_th_join(t, s, i, j);
        }
      }
    }
  }
  for (int i = 0; i < t->ndiff && !s->conflict; i++) {
    s->conflict = pc_th_equal(t, s, t->diff[i].a, t->diff[i].b);
  }
  for (int i = 0; i < t->npred && !s->conflict; i++) {
    for (int j = 0; j < i && !s->conflict; j++) {
      s->conflict = t->pred[i].neg != t->pred[j].neg &&
                    pc_th_congruent(t, s, &t->node[t->pred[i].node], &t->node[t->pred[j].node]);
    }
  }
}

// --- inequalities -------------------------------------------------------------

typedef struct PcThRow {
  ta_i128 c[PC_TH_COLS + 1];   // the last is the constant
  int     strict;
} PcThRow;

typedef struct {
  PcThRow *row;
  int      n;
  int      col[PC_TH_COLS];    // unknowns
  u8       integral[PC_TH_COLS];
  int      ncol;
} PcThSystem;

static ta_i128 pc_th_gcd(ta_i128 a, ta_i128 b) {
  a = ta_abs(a);
  b = ta_abs(b);
  while (b != 0) {
    ta_i128 r = a % b;
    a = b;
    b = r;
  }
  return a;
}

// Adds a row, tightened when it adds integers up. Returns 1 when it cannot
// hold.
static int pc_th_row(PcThSystem *y, PcThRow *r) {
  ta_i128 g = 0;
  int integral = 1;
  for (int i = 0; i < y->ncol; i++) {
    g = pc_th_gcd(g, r->c[i]);
    integral &= r->c[i] == 0 || y->integral[i];
  }
  ta_i128 *k = &r->c[PC_TH_COLS];
  if (integral && r->strict) {
    (*k)--;
    r->strict = 0;
  }
  if (g == 0) {
    return *k < 0 || (*k == 0 && r->strict);
  }
  if (integral) {
    *k = ta_floor_div(*k, g);
  } else {
    g = pc_th_gcd(g, *k);
    *k /= g;
  }
  for (int i = 0; i < y->ncol; i++) {
    r->c[i] /= g;
  }
  for (int i = 0; i < y->n; i++) {
    if (!memcmp(y->row[i].c, r->c, sizeof(ta_i128) * PC_TH_COLS)) {
      PcThRow *o = &y->row[i];
      if (*k < o->c[PC_TH_COLS] || (*k == o->c[PC_TH_COLS] && r->strict)) {
        *o = *r;
      }
      return 0;
    }
  }
  if (y->n < PC_TH_ROWS) {
    y->row[y->n++] = *r;
  }
  return 0;
}

// Reads p >= 0 (or > 0). A bound with too many unknowns is left out.
static int pc_th_read(const PcTheory *t, PcThSystem *y, const PcThPoly *p, int strict) {
  PcThRow r = {.strict = strict};
  int integral = pc_th_unknowns_integral(t, p);
  TaNum f = pc_th_num(1), v;
  if (p->n && !pc_th_scale(p, &f)) {
    return 0;
  }
  // The constant may need a further factor over the rationals.
  if (!pc_th_calc(TA_PROD, f, p->k, &v)) {
    return 0;
  }
  ta_i128 more = integral ? 1 : v.d;
  if (integral && v.d != 1) {
    // sum + n/d >= 0 over the integers is sum + floor(n/d) >= 0.
    v.n = ta_floor_div(v.n, v.d);
    r.strict = 0;
  }
  r.c[PC_TH_COLS] = v.n;
  for (int i = 0; i < p->n; i++) {
    int j = 0;
    while (j < y->ncol && y->col[j] != p->x[i]) {
      j++;
    }
    if (j == y->ncol) {
      if (y->ncol == PC_TH_COLS) {
        return 0;
      }
      y->integral[y->ncol] = (u8)t->node[p->x[i]].integral;
      y->col[y->ncol++] = p->x[i];
    }
    if (!pc_th_calc(TA_PROD, f, p->c[i], &v) || v.d != 1 || !ta_mul_ok(v.n, more, &r.c[j])) {
      return 0;
    }
  }
  return pc_th_row(y, &r);
}

// Fourier and Motzkin's elimination. Leaving a combination out only loses
// conflicts.
static int pc_th_eliminate(PcTheory *t, PcThSystem *y) {
  PcThRow *next = t->row[1];
  for (;;) {
    int best = -1;
    long cost = 0;
    for (int c = 0; c < y->ncol; c++) {
      long pos = 0, neg = 0;
      for (int i = 0; i < y->n; i++) {
        pos += y->row[i].c[c] > 0;
        neg += y->row[i].c[c] < 0;
      }
      if (pos + neg && (best < 0 || pos * neg - pos - neg < cost)) {
        best = c;
        cost = pos * neg - pos - neg;
      }
    }
    if (best < 0) {
      return 0;
    }
    PcThSystem z = *y;
    z.row = next;
    z.n = 0;
    for (int i = 0; i < y->n; i++) {
      if (y->row[i].c[best] == 0) {
        z.row[z.n++] = y->row[i];
      }
    }
    for (int i = 0; i < y->n; i++) {
      for (int j = 0; j < y->n && y->row[i].c[best] > 0; j++) {
        if (y->row[j].c[best] >= 0) {
          continue;
        }
        if (--t->work < 0) {
          return 0;
        }
        const PcThRow *a = &y->row[i], *b = &y->row[j];
        ta_i128 fa = -b->c[best], fb = a->c[best];
        PcThRow r = {.strict = a->strict || b->strict};
        int ok = 1;
        for (int c = 0; ok && c <= PC_TH_COLS; c++) {
          ta_i128 u = 0, v = 0;
          ok = ta_mul_ok(a->c[c], fa, &u) && ta_mul_ok(b->c[c], fb, &v);
          r.c[c] = ok ? u + v : 0;
          ok = ok && ta_abs(r.c[c]) < TA_I128_LIM;
        }
        if (ok && pc_th_row(&z, &r)) {
          return 1;
        }
      }
    }
    next = y->row;
    *y = z;
  }
}

static int pc_th_opposite(const PcThPoly *p, const PcThPoly *q) {
  const PcThPoly *s = pc_th_sum(p, pc_th_num(1), q);
  return s && s->n == 0 && s->k.n == 0;
}

// Whether equations, congruence and linear inequalities refute the state.
static int pc_th_linear(PcTheory *t, PcThState *s) {
  for (;;) {
    pc_th_close(t, s);
    if (s->conflict) {
      return 1;
    }
    if (!s->nbound || t->bad) {
      return 0;
    }
    PcThSystem y = {.row = t->row[0]};
    t->work -= s->nbound;
    const PcThPoly **b = i10_alloc((size_t)(s->nbound + 1) * sizeof *b);
    for (int i = 0; i < s->nbound; i++) {
      b[i] = pc_th_reduce(s, s->bound[i].p);
    }
    int refuted = 0;
    for (int i = 0; i < s->nbound && !refuted; i++) {
      refuted = b[i] && pc_th_read(t, &y, b[i], s->bound[i].strict);
    }
    refuted = refuted || (y.n && pc_th_eliminate(t, &y));
    if (refuted) {
      return 1;
    }
    // p >= 0 and -p >= 0 make p = 0, which may join more terms.
    int joined = 0;
    for (int i = 0; i < s->nbound && !joined; i++) {
      for (int j = 0; j < i && !joined; j++) {
        if (b[i] && b[j] && b[i]->n && b[i]->n == b[j]->n && !s->bound[i].strict &&
            !s->bound[j].strict && pc_th_opposite(b[i], b[j])) {
          joined = pc_th_solve(t, s, b[i]);
        }
      }
    }
    if (!joined) {
      return 0;
    }
  }
}

static PcThState *pc_th_branch(const PcTheory *t, const PcThState *s) {
  PcThState *c = i10_alloc(sizeof *c);
  *c = *s;
  c->n = c->cap = 0;
  c->up = NULL;
  c->solved = NULL;
  pc_th_grow(t, c);
  memcpy(c->up, s->up, (size_t)s->n * sizeof *c->up);
  memcpy(c->solved, s->solved, (size_t)s->n * sizeof *c->solved);
  return c;
}

static void pc_th_assume(PcTheory *t, PcThState *s, const PcThFact *f) {
  if (f->kind == PC_TH_ZERO) {
    pc_th_solve(t, s, f->p);
  } else if (f->kind != PC_TH_NONE && f->p) {
    pc_th_bound(t, s, f->p, f->kind == PC_TH_GT);
  }
}

// The two sides of a disequation between numbers that says something new.
static int pc_th_sides(const PcTheory *t, const PcThState *s, int i, PcThChoice *c) {
  const PcThPoly *p = t->node[t->diff[i].a].value, *q = t->node[t->diff[i].b].value;
  const PcThPoly *d = p && q ? pc_th_minus(p, q) : NULL;
  d = d ? pc_th_reduce(s, d) : NULL;
  const PcThPoly *e = d && d->n ? pc_th_negated(d) : NULL;
  if (!e) {
    return 0;
  }
  for (int j = 0; j < s->nbound; j++) {
    const PcThPoly *b = s->bound[j].strict ? pc_th_reduce(s, s->bound[j].p) : NULL;
    if (b && (pc_th_opposite(b, d) || pc_th_opposite(b, e))) {
      return 0;
    }
  }
  *c = (PcThChoice){.n = 2, .fact = {{{d, PC_TH_GT}}, {{e, PC_TH_GT}}}};
  return 1;
}

// Memory of a case can go unless the case added terms.
static void pc_th_leave(const PcTheory *t, int nodes, const I10Mark *mark) {
  if (t->nnode == nodes) {
    i10_release(mark);
  }
}

static int pc_th_spent(const PcTheory *t) {
  return t->work < 0 || g_i10_held - t->held > (t->deep ? 4 : 1) * (size_t)PC_TH_BYTES;
}

// Keeps the side of each disequation whose other side is refuted.
static int pc_th_settle(PcTheory *t, PcThState *s) {
  for (int changed = 1; changed;) {
    changed = 0;
    for (int i = 0; i < t->ndiff && !pc_th_spent(t); i++) {
      PcThChoice c;
      for (int j = 0; j < 2 && pc_th_sides(t, s, i, &c); j++) {
        I10Mark mark = i10_mark();
        int nodes = t->nnode;
        PcThState *b = pc_th_branch(t, s);
        pc_th_assume(t, b, &c.fact[j][0]);
        int refuted = pc_th_linear(t, b);
        pc_th_leave(t, nodes, &mark);
        if (refuted) {
          pc_th_assume(t, s, &c.fact[!j][0]);
          if (pc_th_linear(t, s)) {
            return 1;
          }
          changed = 1;
        }
      }
    }
  }
  return 0;
}

// Adds products of the bounds up to the degree of the problem, and squares.
static void pc_th_multiply(PcTheory *t, PcThState *s) {
  PcThBound b[PC_TH_BASE + PC_TH_TIMES];
  int n = 0, nodes = t->nnode;
  for (int i = 0; i < nodes && n < PC_TH_BASE / 2; i++) {
    // An unknown that is a factor somewhere.
    int factor = 0;
    for (int j = 0; j < nodes && !factor; j++) {
      for (int k = 0; k < t->node[j].nargs && pc_th_is_product(&t->node[j]) && !factor; k++) {
        factor = t->node[j].args[k] == i;
      }
    }
    const PcThPoly *u = factor && !s->solved[i] ? pc_th_unknown(i) : NULL;
    const PcThPoly *sq = u ? pc_th_product(t, u, u) : NULL;
    if (sq) {
      b[n++] = (PcThBound){sq, 0};
      pc_th_bound(t, s, sq, 0);
    }
  }
  pc_th_grow(t, s);
  for (int i = 0; i < s->nbound && n < PC_TH_BASE; i++) {
    const PcThPoly *p = pc_th_reduce(s, s->bound[i].p);
    int strict = s->bound[i].strict;
    if (p && strict && pc_th_integral(t, p)) {
      p = pc_th_minus(p, pc_th_const(pc_th_num(1)));
      strict = 0;
    }
    int known = !p || !p->n || p->n > 8;
    for (int j = 0; j < n && !known; j++) {
      const PcThPoly *d = pc_th_minus(p, b[j].p);
      known = d && !d->n && !d->k.n;
    }
    if (!known) {
      b[n++] = (PcThBound){p, strict};
    }
  }
  int base = n;
  for (int i = 0; i < n && !t->bad; i++) {
    // Each product once: a base bound times one that is not before it.
    for (int j = 0; j < base && j <= i && n < PC_TH_BASE + PC_TH_TIMES; j++) {
      const PcThPoly *p = pc_th_degree(t, b[i].p) + pc_th_degree(t, b[j].p) <= t->degree
                              ? pc_th_product(t, b[i].p, b[j].p) : NULL;
      int known = !p;
      for (int k = 0; k < n && !known; k++) {
        const PcThPoly *d = pc_th_minus(p, b[k].p);
        known = d && !d->n && !d->k.n;
      }
      if (!known) {
        b[n++] = (PcThBound){p, b[i].strict && b[j].strict};
        pc_th_bound(t, s, p, b[i].strict && b[j].strict);
      }
    }
  }
  pc_th_grow(t, s);
}

// Cases for unknown u of a product: on an end of its range when it is an
// integer with one, else on its sign.
static int pc_th_range(const PcTheory *t, const PcThState *s, int u, PcThChoice *c) {
  int factor = 0;
  for (int j = 0; j < t->nnode && !factor; j++) {
    for (int k = 0; k < t->node[j].nargs && pc_th_is_product(&t->node[j]) && !factor; k++) {
      factor = t->node[j].args[k] == u;
    }
  }
  if (!factor || s->solved[u]) {
    return 0;
  }
  int whole = t->node[u].integral, has[2] = {0, 0};
  TaNum end[2];
  for (int i = 0; i < s->nbound; i++) {
    const PcThPoly *p = pc_th_reduce(s, s->bound[i].p);
    TaNum q, m;
    if (!p || p->n != 1 || p->x[0] != u || !pc_th_calc(TA_QUOT, p->k, p->c[0], &q) ||
        !pc_th_calc(TA_PROD, q, pc_th_num(-1), &m)) {
      continue;
    }
    // u >= m or u <= m, read as an integer end.
    int up = p->c[0].n < 0;
    ta_i128 e = up ? ta_floor_div(m.n, m.d) : -ta_floor_div(-m.n, m.d);
    if (s->bound[i].strict && m.d == 1) {
      e += up ? -1 : 1;
    }
    if (!has[up] || (up ? e < end[1].n : e > end[0].n)) {
      end[up] = pc_th_num(0);
      end[up].n = e;
    }
    has[up] = 1;
  }
  const PcThPoly *x = pc_th_unknown(u), *one = pc_th_const(pc_th_num(1));
  if (!has[0] && !has[1]) {
    *c = (PcThChoice){.n = 2, .fact = {{{whole ? pc_th_minus(x, one) : x, PC_TH_GE}},
                                       {{pc_th_negated(x), PC_TH_GE}}}};
    return 1;
  }
  if (!whole) {
    return 0;
  }
  int up = !has[0];
  const PcThPoly *d = pc_th_minus(x, pc_th_const(end[up]));
  d = d && up ? pc_th_negated(d) : d;
  const PcThPoly *rest = d ? pc_th_minus(d, one) : NULL;
  *c = (PcThChoice){.n = 2, .fact = {{{d, PC_TH_ZERO}}, {{rest, PC_TH_GE}}}};
  return rest != NULL;
}

// Whether the state has no model. Splits follow the order of the candidates;
// only the first one varies.
static int pc_th_refute(PcTheory *t, PcThState *s, int splits, int from) {
  if (++t->cases > (t->deep ? PC_TH_DEEP : PC_TH_CASES) || t->bad || pc_th_spent(t)) {
    return 0;
  }
  if (pc_th_linear(t, s) || pc_th_settle(t, s)) {
    return 1;
  }
  if (t->deep && t->degree > 1) {
    I10Mark mark = i10_mark();
    int nodes = t->nnode;
    PcThState *c = pc_th_branch(t, s);
    pc_th_multiply(t, c);
    int refuted = !t->bad && pc_th_linear(t, c);
    pc_th_leave(t, nodes, &mark);
    if (refuted) {
      return 1;
    }
  }
  if (!splits || s->nbound == PC_TH_FACTS) {
    return 0;
  }
  int diffs = t->nchoice, ranges = diffs + t->ndiff;
  for (int i = from; i < ranges + (t->deep ? t->nnode : 0) && !t->bad; i++) {
    PcThChoice c;
    pc_th_grow(t, s);
    if (i < diffs) {
      if (s->taken >> i & 1) {
        continue;
      }
      c = t->choice[i];
    } else if (!(i < ranges ? pc_th_sides(t, s, i - diffs, &c) : pc_th_range(t, s, i - ranges, &c))) {
      continue;
    }
    int refuted = 1;
    for (int j = 0; j < c.n && refuted; j++) {
      I10Mark mark = i10_mark();
      int nodes = t->nnode;
      PcThState *b = pc_th_branch(t, s);
      if (i < diffs) {
        b->taken |= 1ull << i;
      }
      for (int k = 0; k < PC_TH_ALTS; k++) {
        pc_th_assume(t, b, &c.fact[j][k]);
      }
      refuted = pc_th_refute(t, b, splits - 1, i < ranges ? i + 1 : i);
      pc_th_leave(t, nodes, &mark);
    }
    if (refuted) {
      return 1;
    }
    if (splits < (t->deep ? 2 : 1) * PC_TH_SPLITS) {
      return 0;
    }
  }
  return 0;
}

// --- literals -----------------------------------------------------------------

typedef struct {
  I10Atom *atom;
  int      neg;
} PcThLit;

static void pc_th_equation(PcTheory *t, PcThPair p, int neg, PcThPair *eq, int *neq) {
  if (neg && t->ndiff < PC_TH_FACTS) {
    t->diff[t->ndiff++] = p;
  } else if (!neg && *neq < PC_TH_FACTS) {
    eq[(*neq)++] = p;
  }
}

static void pc_th_literal(PcTheory *t, const PcThLit *l, PcThPair *eq, int *neq) {
  const I10Atom *a = l->atom;
  if (a->eq) {
    PcThPair p = {pc_th_node(t, a->l), pc_th_node(t, a->r)};
    pc_th_equation(t, p, l->neg, eq, neq);
    return;
  }
  const char *name = a->l->fun->name->base;
  if (name[0] == '\x03') {
    int op = ta_op_ix(name + 1), neg = l->neg;
    if (op == TA_ISINT || op == TA_ISRAT) {
      // $is_int(x) is x = $floor(x). Every number read here is rational
      // unless its sort is $real.
      int x = pc_th_node(t, a->l->args[0]);
      const PcThPoly *p = t->bad ? NULL : t->node[x].value;
      if (p && op == TA_ISINT) {
        const PcThPoly *q = pc_th_floor(t, p);
        int f = q ? pc_th_value(t, q, "$real") : 0;
        if (!t->bad) {
          pc_th_equation(t, (PcThPair){x, f}, neg, eq, neq);
        }
      } else if (p && neg && (!p->n || strcmp(t->node[x].sort, "$real") != 0)) {
        pc_th_equation(t, (PcThPair){x, x}, 1, eq, neq);
      }
      return;
    }
    if (op != TA_LESS && op != TA_LESSEQ && op != TA_GREATER && op != TA_GREATEREQ) {
      return;
    }
    int x = pc_th_node(t, a->l->args[0]), y = pc_th_node(t, a->l->args[1]);
    if (t->bad) {
      return;
    }
    // x < y, x <= y and their opposites as a bound on big - small.
    int flip = op == TA_GREATER || op == TA_GREATEREQ;
    int strict = op == TA_LESS || op == TA_GREATER;
    int small = flip ^ neg ? y : x, big = flip ^ neg ? x : y;
    pc_th_bound(t, &t->st, pc_th_minus(t->node[big].value, t->node[small].value), strict ^ neg);
    return;
  }
  int *args = i10_alloc((size_t)(a->l->nargs + 1) * sizeof *args);
  for (int i = 0; i < a->l->nargs; i++) {
    args[i] = pc_th_node(t, a->l->args[i]);
  }
  if (!t->bad && t->npred < PC_TH_FACTS) {
    int id = pc_th_apply(t, name, args, a->l->nargs, "$o", 0);
    t->pred[t->npred++] = (PcThPred){id, l->neg};
  }
}

// Whether no structure makes all n literals true.
static int pc_th_unsat_in(const PcThLit *lits, int n, int deep) {
  PcTheory *t = i10_alloc(sizeof *t);
  t->deep = deep;
  t->held = g_i10_held;
  t->row[0] = i10_alloc(PC_TH_ROWS * sizeof **t->row);
  t->row[1] = i10_alloc(PC_TH_ROWS * sizeof **t->row);
  t->work = deep ? 8 * PC_TH_WORK : PC_TH_WORK;
  PcThPair eq[PC_TH_FACTS];
  int neq = 0;
  for (int i = 0; i < n && !t->bad; i++) {
    pc_th_literal(t, &lits[i], eq, &neq);
  }
  if (t->bad) {
    return 0;
  }
  PcThState *s = &t->st;
  pc_th_grow(t, s);
  for (int i = 0; i < t->nnode; i++) {
    if (pc_th_is_product(&t->node[i]) && t->node[i].nargs > t->degree) {
      t->degree = t->node[i].nargs;
    }
  }
  for (int i = 0; i < neq; i++) {
    pc_th_join(t, s, eq[i].a, eq[i].b);
  }
  return pc_th_refute(t, s, (deep ? 2 : 1) * PC_TH_SPLITS, 0);
}

static int pc_th_unsat(const PcThLit *lits, int n, int deep) {
  I10Mark mark = i10_mark();
  int r = pc_th_unsat_in(lits, n, deep);
  i10_release(&mark);
  return r;
}
