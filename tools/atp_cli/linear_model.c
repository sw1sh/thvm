// --- models on number lines ------------------------------------------------
//
// Finite model search cannot end where every model is infinite: a strict
// order without a last element, a dense order, a function that is injective
// and not onto.  Here the domain is a few lines, each a copy of the
// naturals, the integers or the rationals, and a few points beside them.
// For each choice of a line or point per argument a function gives a line
// or point, and on a line a linear polynomial of small coefficients, and a
// predicate is a linear comparison.
//
// Such a choice is a slot.  A clause stands for one instance for each
// choice of its variables' lines and points.  The slots get their values
// one at a time, next always one that an instance with few open slots
// waits for, and an instance is tested once its slots have values: at
// sample points, then everywhere, by refuting its negation, a conjunction
// of linear constraints, with Fourier-Motzkin elimination over the
// rationals (rounded when the lines are discrete).  A dead end goes back to
// the last slot that had a part in it.
//
// The clauses are those a saturation answers for (g_fof_claim_why), so a
// model of them is one of the problem.  docs/ATP/finite_models.md.

#define LM_SYMS      64u
#define LM_CLAUSES   400u
#define LM_VARS      10u
#define LM_ARITY     8u
#define LM_TAGS      4u
#define LM_ROWS      96u
#define LM_POINTS    32u
#define LM_STACK     48u
#define LM_SLOTS     1024u
#define LM_LEVELS    256u
#define LM_INSTANCES 6000u
#define LM_BIG       ((i64)1 << 40)
#define LM_NONE      UINT32_MAX
#define LM_OPEN      0xFFu

enum { LM_FALSE, LM_TRUE, LM_GE, LM_GT, LM_EQ, LM_NE };
enum { LM_NAT, LM_INT, LM_RAT };

typedef struct {
  u8 points, lines, kind;
} LmDomain;

static const LmDomain LM_DOMAINS[] = {
  {0u, 1u, LM_NAT}, {0u, 1u, LM_INT}, {1u, 1u, LM_NAT}, {0u, 1u, LM_RAT}, {1u, 1u, LM_RAT}, {2u, 1u, LM_NAT},
  {2u, 1u, LM_RAT}, {1u, 1u, LM_INT}, {2u, 1u, LM_INT}, {0u, 2u, LM_NAT}, {3u, 1u, LM_NAT}, {3u, 1u, LM_RAT},
  {1u, 2u, LM_NAT}, {0u, 2u, LM_RAT}, {2u, 2u, LM_NAT}, {1u, 2u, LM_RAT}, {2u, 2u, LM_RAT},
};
#define LM_N_DOMAINS (sizeof LM_DOMAINS / sizeof LM_DOMAINS[0])

// (c . x + k) / den over the arguments on lines, and the tag it lies on, or
// for a predicate its comparison with zero.
typedef struct {
  i8 c[LM_ARITY], k;
  u8 den, tag, rel;
} LmMap;

typedef struct {
  u32 lab, base;   // its first slot
  u8  arity, pred;
} LmSym;

// The ops of a literal, arguments first: a symbol, or LM_VAR + a variable.
// An equation's are those of both sides; n_l ends the left one.
#define LM_VAR 0x8000u
typedef struct {
  u32 at, n, n_l;
  u8  neg, eq;
} LmLit;

typedef struct {
  u32 lit, n_lit, n_var;
} LmClause;

typedef struct {
  LmMap *p;
  u32    n, cap;
} LmMaps;

typedef struct {
  u16          sym;
  u8           on_line;    // the arguments on lines, by bit
  const LmMaps *tries;
  const LmMap *at;
  u32          level, first;   // the instances that wait for it
} LmSlot;

typedef struct {
  u16 clause;
  u8  tag[LM_VARS];
  u8  open;            // the slots it lacked last
  u8  point;           // where it failed last
  u32 next;
} LmInst;

// (a . x + k) / d.
typedef struct {
  i64 a[LM_VARS], k, d;
} LmForm;

// a . x + k >= 0, or > 0.
typedef struct {
  i64 a[LM_VARS], k;
  u8  strict;
} LmRow;

typedef struct {
  u64 w[LM_LEVELS / 64u];
} LmLevels;

typedef struct {
  LmSym    sym[LM_SYMS];
  u32      n_sym;
  LmClause cl[LM_CLAUSES];
  u32      n_cl;
  LmLit   *lit;
  u16     *op;
  u32     *slot_of;    // by op, for the instance resolved last
  u8      *truth;      // by literal: LM_FALSE, LM_TRUE, LM_OPEN, or LM_GE for a comparison
  u32      n_lit, cap_lit, n_op, cap_op;
  LmDomain dom;
  u32      n_tag;
  LmMaps   fun[LM_ARITY + 1u], pred[LM_ARITY + 1u];
  LmSlot  *slot;
  u32      n_slot;
  LmInst  *inst;
  u32      n_inst;
  double   point[LM_POINTS][LM_VARS];
  u32      at[LM_LEVELS];
  u64      nodes;
  double   end;
} LmModel;

static void lm_drop_tries(LmModel *m) {
  for (u32 i = 0u; i <= LM_ARITY; i++) {
    free(m->fun[i].p);
    free(m->pred[i].p);
    m->fun[i] = m->pred[i] = (LmMaps){0};
  }
}

static void lm_free(LmModel *m) {
  if (m != NULL) {
    lm_drop_tries(m);
    free(m->lit);
    free(m->op);
    free(m->slot_of);
    free(m->truth);
    free(m->slot);
    free(m->inst);
  }
  free(m);
}

// --- reading the clauses ---------------------------------------------------

static int lm_symbol(LmModel *m, Term t, u8 pred) {
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < m->n_sym; i++) {
    if (m->sym[i].lab == term_ext(t) && m->sym[i].pred == pred) {
      return m->sym[i].arity == n ? (int)i : -1;
    }
  }
  if (m->n_sym == LM_SYMS || n > LM_ARITY) {
    return -1;
  }
  m->sym[m->n_sym] = (LmSym){.lab = term_ext(t), .arity = (u8)n, .pred = pred};
  return (int)m->n_sym++;
}

static int lm_op(LmModel *m, u32 op) {
  if (m->n_op == m->cap_op) {
    u32  cap = m->cap_op != 0u ? 2u * m->cap_op : 1024u;
    u16 *p = (u16 *)realloc(m->op, (size_t)cap * sizeof *p);
    if (p == NULL) {
      return 0;
    }
    m->op = p;
    m->cap_op = cap;
  }
  m->op[m->n_op++] = (u16)op;
  return 1;
}

static int lm_read_term(LmModel *m, Term t, u32 *var, u32 *n_var, u8 pred, u32 depth) {
  if (term_tag(t) == TAG_FVR && !pred) {
    u32 v = 0u;
    while (v < *n_var && var[v] != term_ext(t)) {
      v++;
    }
    if (v == *n_var) {
      if (v == LM_VARS) {
        return 0;
      }
      var[(*n_var)++] = term_ext(t);
    }
    return lm_op(m, LM_VAR + v);
  }
  if (term_tag(t) != TAG_CTR || depth + LM_ARITY >= LM_STACK) {
    return 0;
  }
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    if (!lm_read_term(m, term_ctr_at(t, i), var, n_var, 0u, depth + 1u + i)) {
      return 0;
    }
  }
  int s = lm_symbol(m, t, pred);
  return s >= 0 && lm_op(m, (u32)s);
}

static int lm_read_clause(LmModel *m, const FolClause *c) {
  u32 var[LM_VARS], n_var = 0u;
  if (m->n_cl == LM_CLAUSES) {
    return 0;
  }
  if (m->n_lit + c->n_lits > m->cap_lit) {
    u32    cap = 2u * m->cap_lit + c->n_lits + 64u;
    LmLit *p = (LmLit *)realloc(m->lit, (size_t)cap * sizeof *p);
    if (p == NULL) {
      return 0;
    }
    m->lit = p;
    m->cap_lit = cap;
  }
  LmClause *l = &m->cl[m->n_cl++];
  *l = (LmClause){.lit = m->n_lit, .n_lit = c->n_lits};
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term   a = c->lits[i].atom;
    LmLit *x = &m->lit[m->n_lit++];
    *x = (LmLit){.at = m->n_op, .neg = c->lits[i].sign, .eq = fol_atom_is_eq(a)};
    if (term_tag(a) != TAG_CTR || term_ext(a) == PC_LAB_TRUE || term_ext(a) == PC_LAB_FALSE ||
        fol_is_connective(term_ext(a))) {
      return 0;
    }
    if (x->eq) {
      if (!lm_read_term(m, term_ctr_at(a, 0u), var, &n_var, 0u, 0u)) {
        return 0;
      }
      x->n_l = m->n_op - x->at;
      if (!lm_read_term(m, term_ctr_at(a, 1u), var, &n_var, 0u, 0u)) {
        return 0;
      }
    } else if (!lm_read_term(m, a, var, &n_var, 1u, 0u)) {
      return 0;
    }
    x->n = m->n_op - x->at;
  }
  l->n_var = n_var;
  return 1;
}

// --- what a slot may be ------------------------------------------------------

static void lm_try(LmMaps *t, LmMap x) {
  if (t->n == t->cap) {
    u32    cap = t->cap != 0u ? 2u * t->cap : 64u;
    LmMap *p = (LmMap *)realloc(t->p, (size_t)cap * sizeof *p);
    if (p == NULL) {
      return;
    }
    t->p = p;
    t->cap = cap;
  }
  x.den = x.den == 0u ? 1u : x.den;
  t->p[t->n++] = x;
}

// (a * x_i + b * x_j + k) / den.
static LmMap lm_pair(u32 i, int a, u32 j, int b, int k, u8 den, u8 rel) {
  LmMap x = {.k = (i8)k, .den = den, .rel = rel};
  x.c[i] = (i8)a;
  if (b != 0) {
    x.c[j] = (i8)(x.c[j] + b);
  }
  return x;
}

static void lm_tries_on_line(LmMaps *t, u32 n, u8 kind) {
  for (u32 i = 0u; i < n; i++) {
    lm_try(t, lm_pair(i, 1, 0u, 0, 0, 1u, 0u));
  }
  lm_try(t, (LmMap){.k = 0});
  for (u32 i = 0u; i < n; i++) {
    lm_try(t, lm_pair(i, 1, 0u, 0, 1, 1u, 0u));
  }
  lm_try(t, (LmMap){.k = 1});
  for (u32 i = 0u; kind == LM_RAT && i < n; i++) {
    for (u32 j = i + 1u; j < n; j++) {
      lm_try(t, lm_pair(i, 1, j, 1, 0, 2u, 0u));
    }
  }
  for (u32 i = 0u; kind != LM_NAT && i < n; i++) {
    lm_try(t, lm_pair(i, 1, 0u, 0, -1, 1u, 0u));
    lm_try(t, lm_pair(i, -1, 0u, 0, 0, 1u, 0u));
  }
  for (int k = 0; k < 2; k++) {
    for (u32 i = 0u; i < n; i++) {
      for (u32 j = i + 1u; j < n; j++) {
        lm_try(t, lm_pair(i, 1, j, 1, k, 1u, 0u));
      }
    }
  }
  if (n > 2u) {
    LmMap x = {.k = 0};
    memset(x.c, 1, n);
    lm_try(t, x);
    x.k = 1;
    lm_try(t, x);
  }
  if (kind != LM_NAT) {
    for (u32 i = 0u; i < n; i++) {
      for (u32 j = 0u; j < n; j++) {
        if (i != j) {
          lm_try(t, lm_pair(i, 1, j, -1, 0, 1u, 0u));
        }
      }
    }
    lm_try(t, (LmMap){.k = -1});
  }
  lm_try(t, (LmMap){.k = 2});
  for (u32 i = 0u; i < n; i++) {
    lm_try(t, lm_pair(i, 1, 0u, 0, 2, 1u, 0u));
    lm_try(t, lm_pair(i, 2, 0u, 0, 0, 1u, 0u));
    lm_try(t, lm_pair(i, 2, 0u, 0, 1, 1u, 0u));
    if (kind == LM_RAT) {
      lm_try(t, lm_pair(i, 1, 0u, 0, 0, 2u, 0u));
      lm_try(t, lm_pair(i, 1, 0u, 0, 1, 2u, 0u));
    }
  }
  if (n == 0u) {
    lm_try(t, (LmMap){.k = 3});
  }
}

static void lm_tries_function(LmMaps *t, u32 n, LmDomain dom) {
  LmMaps on = {0};
  lm_tries_on_line(&on, n, dom.kind);
  // A constant is a point first, anything else a line.
  for (u32 pass = 0u; pass < 2u; pass++) {
    if ((pass == 0u) == (n == 0u)) {
      for (u32 p = 0u; p < dom.points; p++) {
        lm_try(t, (LmMap){.tag = (u8)p});
      }
      continue;
    }
    for (u32 i = 0u; i < on.n; i++) {
      for (u32 l = 0u; l < dom.lines; l++) {
        LmMap x = on.p[i];
        x.tag = (u8)(dom.points + l);
        lm_try(t, x);
      }
    }
  }
  free(on.p);
}

static void lm_tries_predicate(LmMaps *t, u32 n, u8 kind) {
  u8  above = kind == LM_RAT ? LM_GT : LM_GE;     // x > 0 is x - 1 >= 0 where the line is discrete
  int one = kind == LM_RAT ? 0 : -1;
  lm_try(t, (LmMap){.rel = LM_FALSE});
  lm_try(t, (LmMap){.rel = LM_TRUE});
  for (u32 i = 0u; i < n; i++) {
    for (u32 j = i + 1u; j < n; j++) {
      lm_try(t, lm_pair(j, 1, i, -1, one, 1u, above));
      lm_try(t, lm_pair(i, 1, j, -1, one, 1u, above));
      lm_try(t, lm_pair(j, 1, i, -1, 0, 1u, LM_GE));
      lm_try(t, lm_pair(i, 1, j, -1, 0, 1u, LM_GE));
      lm_try(t, lm_pair(i, 1, j, -1, 0, 1u, LM_EQ));
      lm_try(t, lm_pair(i, 1, j, -1, 0, 1u, LM_NE));
      lm_try(t, lm_pair(j, 1, i, -1, -1, 1u, LM_EQ));
      lm_try(t, lm_pair(i, 1, j, -1, -1, 1u, LM_EQ));
    }
  }
  for (u32 i = 0u; i < n; i++) {
    lm_try(t, lm_pair(i, 1, 0u, 0, one, 1u, above));
    lm_try(t, lm_pair(i, 1, 0u, 0, 0, 1u, LM_EQ));
    if (kind != LM_NAT) {
      lm_try(t, lm_pair(i, 1, 0u, 0, 0, 1u, LM_GE));
      lm_try(t, lm_pair(i, -1, 0u, 0, 0, 1u, LM_GE));
      lm_try(t, lm_pair(i, 1, 0u, 0, 0, 1u, LM_NE));
      lm_try(t, lm_pair(i, -1, 0u, 0, one, 1u, above));
    }
    lm_try(t, lm_pair(i, 1, 0u, 0, -1, 1u, LM_EQ));
    lm_try(t, lm_pair(i, -1, 0u, 0, 1, 1u, LM_GE));
    lm_try(t, lm_pair(i, 1, 0u, 0, -1, 1u, LM_NE));
  }
  for (u32 l = 0u; n >= 3u && l < n; l++) {
    for (u32 i = 0u; i < n; i++) {
      for (u32 j = i + 1u; j < n; j++) {
        if (i != l && j != l) {
          LmMap x = lm_pair(i, 1, j, 1, 0, 1u, LM_EQ);
          x.c[l] = -1;
          lm_try(t, x);
        }
      }
    }
  }
  if (n == 4u) {
    static const i8 way[3][4] = {{1, 1, -1, -1}, {1, -1, 1, -1}, {1, -1, -1, 1}};
    for (u32 w = 0u; w < 3u; w++) {
      LmMap x = {.rel = LM_EQ};
      memcpy(x.c, way[w], 4u);
      lm_try(t, x);
      x.rel = LM_GE;
      lm_try(t, x);
    }
  }
}

// --- linear constraints --------------------------------------------------------

static i64 lm_gcd(i64 a, i64 b) {
  a = a < 0 ? -a : a;
  b = b < 0 ? -b : b;
  while (b != 0) {
    i64 r = a % b;
    a = b;
    b = r;
  }
  return a;
}

// Adds a row in lowest terms, its constant rounded down when the lines are
// discrete: 0 when no point meets it, 1, or -1 without room.
static int lm_row(LmRow *row, u32 *n, LmRow f, u32 nv, u8 dense) {
  i64 g = 0;
  for (u32 v = 0u; v < nv; v++) {
    g = lm_gcd(g, f.a[v]);
  }
  if (g == 0) {
    return f.k > 0 || (f.k == 0 && !f.strict);
  }
  g = dense ? lm_gcd(g, f.k) : g;
  for (u32 v = 0u; g > 1 && v < nv; v++) {
    f.a[v] /= g;
  }
  f.k = f.k >= 0 ? f.k / g : -((-f.k + g - 1) / g);
  for (u32 i = 0u; i < *n; i++) {
    if (memcmp(row[i].a, f.a, sizeof f.a) == 0) {
      if (f.k <= row[i].k) {
        row[i].strict = f.k < row[i].k ? f.strict : (row[i].strict | f.strict);
        row[i].k = f.k;
      }
      return 1;
    }
  }
  if (*n == LM_ROWS) {
    return -1;
  }
  row[(*n)++] = f;
  return 1;
}

// 1 when no point meets every row, 0 when that is not shown.
static int lm_refuted(const LmRow *in, u32 n_in, u32 nv, u8 dense) {
  LmRow row[LM_ROWS], next[LM_ROWS];
  u32   n = 0u;
  for (u32 i = 0u; i < n_in; i++) {
    int r = lm_row(row, &n, in[i], nv, dense);
    if (r <= 0) {
      return r == 0;
    }
  }
  while (n > 0u) {
    u32 pick = nv, best = UINT32_MAX;
    for (u32 v = 0u; v < nv; v++) {
      u32 up = 0u, down = 0u;
      for (u32 i = 0u; i < n; i++) {
        up += row[i].a[v] > 0;
        down += row[i].a[v] < 0;
      }
      if (up + down > 0u && up * down < best) {
        best = up * down;
        pick = v;
      }
    }
    u32 w = 0u;
    for (u32 i = 0u; i < n; i++) {
      if (row[i].a[pick] == 0) {
        int r = lm_row(next, &w, row[i], nv, dense);
        if (r <= 0) {
          return r == 0;
        }
      }
      for (u32 j = 0u; row[i].a[pick] > 0 && j < n; j++) {
        if (row[j].a[pick] >= 0) {
          continue;
        }
        i64   g = lm_gcd(row[i].a[pick], row[j].a[pick]), x = -row[j].a[pick] / g, y = row[i].a[pick] / g;
        LmRow f = {.strict = row[i].strict | row[j].strict};
        for (u32 v = 0u; v <= nv; v++) {
          i64 p = v < nv ? row[i].a[v] : row[i].k, q = v < nv ? row[j].a[v] : row[j].k, z;
          if (__builtin_mul_overflow(p, x, &p) || __builtin_mul_overflow(q, y, &q) ||
              __builtin_add_overflow(p, q, &z) || z > LM_BIG || z < -LM_BIG) {
            return 0;
          }
          *(v < nv ? &f.a[v] : &f.k) = z;
        }
        int r = lm_row(next, &w, f, nv, dense);
        if (r <= 0) {
          return r == 0;
        }
      }
    }
    memcpy(row, next, (size_t)w * sizeof *row);
    n = w;
  }
  return 0;
}

// The same with every form of apart other than zero.
static int lm_refuted_apart(LmRow *row, u32 n, const LmRow *apart, u32 n_apart, u32 nv, u8 dense) {
  if (lm_refuted(row, n, nv, dense)) {
    return 1;
  }
  if (n_apart == 0u || n_apart > 6u) {
    return 0;
  }
  for (u32 side = 0u; side < 2u; side++) {
    LmRow f = apart[0];
    for (u32 v = 0u; side == 1u && v < nv; v++) {
      f.a[v] = -f.a[v];
    }
    f.k = (side == 1u ? -f.k : f.k) - !dense;
    f.strict = dense;
    row[n] = f;
    if (!lm_refuted_apart(row, n + 1u, apart + 1, n_apart - 1u, nv, dense)) {
      return 0;
    }
  }
  return 1;
}

// --- instances -------------------------------------------------------------------

// Reads which slots instance t uses and what its literals are: the slots it
// lacks, *lack one of them; *deep the level of the last one it has.
static u32 lm_resolve(LmModel *m, const LmInst *t, u32 *lack, u32 *deep, LmLevels *used) {
  const LmClause *c = &m->cl[t->clause];
  u32 n_open = 0u;
  *lack = LM_NONE;
  *deep = 0u;
  for (u32 i = 0u; i < c->n_lit; i++) {
    const LmLit *l = &m->lit[c->lit + i];
    u8           st[LM_STACK], side = 0u;
    u32          top = 0u;
    const LmMap *map = NULL;
    for (u32 k = 0u; k < l->n; k++) {
      u32 op = m->op[l->at + k];
      if (l->eq && k == l->n_l) {
        side = st[0];
        top = 0u;
      }
      if (op >= LM_VAR) {
        st[top++] = t->tag[op - LM_VAR];
        continue;
      }
      const LmSym *s = &m->sym[op];
      u32          x = 0u;
      u8           open = 0u;
      top -= s->arity;
      for (u32 j = s->arity; j-- > 0u;) {
        open |= st[top + j] == LM_OPEN;
        x = x * m->n_tag + st[top + j];
      }
      x += s->base;
      map = NULL;
      if (!open) {
        m->slot_of[l->at + k] = x;
        map = m->slot[x].at;
        if (map == NULL) {
          *lack = *lack == LM_NONE ? x : *lack;
          n_open++;
        } else {
          u32 level = m->slot[x].level;
          *deep = level > *deep ? level : *deep;
          used->w[level / 64u] |= 1ull << (level % 64u);
        }
      } else {
        n_open++;
      }
      st[top++] = map == NULL ? LM_OPEN : map->tag;
    }
    u8 r = LM_OPEN;
    if (l->eq) {
      if (side != LM_OPEN && st[0] != LM_OPEN) {
        r = side != st[0] ? LM_FALSE : side < m->dom.points ? LM_TRUE : LM_GE;
      }
    } else if (map != NULL) {
      r = map->rel <= LM_TRUE ? map->rel : LM_GE;
    }
    m->truth[i] = r <= LM_TRUE ? (r ^ l->neg) : r;
  }
  return n_open;
}

static double lm_eval(const LmModel *m, u32 at, u32 n, const double *x) {
  double st[LM_STACK];
  u32    top = 0u;
  for (u32 i = at; i < at + n; i++) {
    if (m->op[i] >= LM_VAR) {
      st[top++] = x[m->op[i] - LM_VAR];
      continue;
    }
    const LmSlot *s = &m->slot[m->slot_of[i]];
    u32           arity = m->sym[s->sym].arity, d = 0u;
    double        v = s->at->k;
    top -= arity;
    for (u32 j = 0u; j < arity; j++) {
      if ((s->on_line >> j) & 1u) {
        v += s->at->c[d++] * st[top + j];
      }
    }
    st[top++] = s->at->den == 1u ? v : v / s->at->den;
  }
  return st[0];
}

fn u8 lm_rel(const LmModel *m, const LmLit *l) {
  return l->eq ? LM_EQ : m->slot[m->slot_of[l->at + l->n - 1u]].at->rel;
}

static u8 lm_true_at(const LmModel *m, const LmClause *c, const double *x) {
  for (u32 i = 0u; i < c->n_lit; i++) {
    const LmLit *l = &m->lit[c->lit + i];
    if (m->truth[i] <= LM_TRUE) {
      continue;
    }
    double v = l->eq ? lm_eval(m, l->at, l->n_l, x) - lm_eval(m, l->at + l->n_l, l->n - l->n_l, x)
                     : lm_eval(m, l->at, l->n, x);
    u8     r = 0u;
    switch (lm_rel(m, l)) {
      case LM_GE: {
        r = v >= 0.0;
        break;
      }
      case LM_GT: {
        r = v > 0.0;
        break;
      }
      case LM_EQ: {
        r = v == 0.0;
        break;
      }
      default: {
        r = v != 0.0;
        break;
      }
    }
    if (r != l->neg) {
      return 1u;
    }
  }
  return 0u;
}

static u8 lm_form(const LmModel *m, u32 at, u32 n, u32 nv, LmForm *out) {
  LmForm st[LM_STACK];
  u32    top = 0u;
  for (u32 i = at; i < at + n; i++) {
    LmForm f = {{0}, 0, 1};
    if (m->op[i] >= LM_VAR) {
      f.a[m->op[i] - LM_VAR] = 1;
      st[top++] = f;
      continue;
    }
    const LmSlot *s = &m->slot[m->slot_of[i]];
    u32           arity = m->sym[s->sym].arity, d = 0u;
    top -= arity;
    for (u32 j = 0u; j < arity; j++) {
      if ((s->on_line >> j) & 1u) {
        f.d = f.d / lm_gcd(f.d, st[top + j].d) * st[top + j].d;
      }
    }
    if (f.d > (1 << 16)) {
      return 0u;
    }
    f.k = s->at->k * f.d;
    for (u32 j = 0u; j < arity; j++) {
      if (((s->on_line >> j) & 1u) == 0u) {
        continue;
      }
      i64 q = s->at->c[d++] * (f.d / st[top + j].d);
      for (u32 v = 0u; q != 0 && v < nv; v++) {
        f.a[v] += q * st[top + j].a[v];
      }
      f.k += q * st[top + j].k;
    }
    f.d *= s->at->den;
    for (u32 v = 0u; v <= nv; v++) {
      i64 z = v < nv ? f.a[v] : f.k;
      if (z > LM_BIG / 256 || z < -LM_BIG / 256) {
        return 0u;
      }
    }
    st[top++] = f;
  }
  *out = st[0];
  return 1u;
}

// Whether the instance resolved last is true at every point.
static int lm_valid(const LmModel *m, const LmInst *t) {
  const LmClause *c = &m->cl[t->clause];
  LmRow row[LM_ROWS + 8u], apart[LM_ROWS];
  u32   n = 0u, n_apart = 0u, nv = c->n_var;
  u8    dense = m->dom.kind == LM_RAT;
  for (u32 v = 0u; m->dom.kind == LM_NAT && v < nv; v++) {
    row[n] = (LmRow){.k = 0};
    row[n++].a[v] = 1;
  }
  for (u32 i = 0u; i < c->n_lit; i++) {
    const LmLit *l = &m->lit[c->lit + i];
    if (m->truth[i] <= LM_TRUE) {
      if (m->truth[i] == LM_TRUE) {
        return 1;
      }
      continue;
    }
    LmForm f, g = {{0}, 0, 1};
    if (n + 2u > LM_ROWS || n_apart == LM_ROWS || !lm_form(m, l->at, l->eq ? l->n_l : l->n, nv, &f) ||
        (l->eq && !lm_form(m, l->at + l->n_l, l->n - l->n_l, nv, &g))) {
      return 0;
    }
    LmRow p = {.k = f.k * g.d - g.k * f.d}, o = {.k = -p.k};
    for (u32 v = 0u; v < nv; v++) {
      p.a[v] = f.a[v] * g.d - g.a[v] * f.d;
      o.a[v] = -p.a[v];
    }
    // The literal is false.
    u8 rel = lm_rel(m, l);
    if (rel == LM_GE || rel == LM_GT) {
      LmRow *q = l->neg ? &p : &o;
      q->strict = (rel == LM_GT) == l->neg;
      if (q->strict && !dense) {
        q->k--;
        q->strict = 0u;
      }
      row[n++] = *q;
    } else if ((rel == LM_EQ) == l->neg) {
      row[n++] = p;
      row[n++] = o;
    } else {
      apart[n_apart++] = p;
    }
  }
  return lm_refuted_apart(row, n, apart, n_apart, nv, dense);
}

// Whether a literal of the instance resolved last is true at every point,
// whatever its open slots are.
static u8 lm_sure(const LmModel *m, const LmInst *t) {
  for (u32 i = 0u; i < m->cl[t->clause].n_lit; i++) {
    if (m->truth[i] == LM_TRUE) {
      return 1u;
    }
  }
  return 0u;
}

// Whether the instance resolved last holds, where that is settled.
static int lm_test(LmModel *m, LmInst *t) {
  const LmClause *c = &m->cl[t->clause];
  if (lm_sure(m, t)) {
    return 1;
  }
  for (u32 i = 0u; i < LM_POINTS; i++) {
    u32 p = i == 0u ? t->point : i <= t->point ? i - 1u : i;
    if (!lm_true_at(m, c, m->point[p])) {
      t->point = (u8)p;
      return 0;
    }
  }
  return lm_valid(m, t);
}

// Tests instance i or lets it wait for a slot it lacks: 0 when it fails,
// with the levels that made it.
static int lm_place(LmModel *m, u32 i, LmLevels *blame) {
  LmInst  *t = &m->inst[i];
  LmLevels used = {{0}};
  u32      lack, deep;
  u32      open = lm_resolve(m, t, &lack, &deep, &used);
  t->open = (u8)(open > 250u ? 250u : open);
  if (open == 0u || lm_sure(m, t)) {
    if (!lm_test(m, t)) {
      for (u32 k = 0u; k < LM_LEVELS / 64u; k++) {
        blame->w[k] |= used.w[k];
      }
      return 0;
    }
    lack = m->at[deep];
  }
  t->next = m->slot[lack].first;
  m->slot[lack].first = i;
  return 1;
}

// The instances that waited for x, which has a value or is about to get
// one: 0 when one fails.
static int lm_place_all(LmModel *m, u32 x, LmLevels *blame) {
  u32 i = m->slot[x].first;
  m->slot[x].first = LM_NONE;
  while (i != LM_NONE) {
    u32 next = m->inst[i].next;
    if (!lm_place(m, i, blame)) {
      m->inst[i].next = m->slot[x].first;
      m->slot[x].first = i;
      while (next != LM_NONE) {
        i = next;
        next = m->inst[i].next;
        m->inst[i].next = m->slot[x].first;
        m->slot[x].first = i;
      }
      return 0;
    }
    i = next;
  }
  return 1;
}

// --- search ----------------------------------------------------------------------

static void lm_points(LmModel *m) {
  u64 h = 0x9E3779B97F4A7C15ull;
  for (u32 p = 0u; p < LM_POINTS; p++) {
    for (u32 v = 0u; v < LM_VARS; v++) {
      h = cnf_mix64(h + p);
      double x = (double)(h % (p < LM_POINTS / 2u ? 3u : 7u));
      m->point[p][v] = p < 2u                    ? p
                       : m->dom.kind == LM_NAT   ? x
                       : p < LM_POINTS / 2u      ? x - 1.0
                       : m->dom.kind == LM_RAT   ? 0.5 * (x - 3.0)
                                                 : x - 3.0;
    }
  }
}

// The slots and instances of the domain: 0 when they are too many.
static int lm_lay_out(LmModel *m) {
  m->n_tag = (u32)m->dom.points + m->dom.lines;
  m->n_slot = m->n_inst = 0u;
  lm_drop_tries(m);
  for (u32 i = 0u; i <= LM_ARITY; i++) {
    lm_tries_function(&m->fun[i], i, m->dom);
    lm_tries_predicate(&m->pred[i], i, m->dom.kind);
  }
  for (u32 i = 0u; i < m->n_sym; i++) {
    LmSym *s = &m->sym[i];
    u32    n = 1u;
    for (u32 j = 0u; j < s->arity; j++) {
      n *= m->n_tag;
      if (n > LM_SLOTS) {
        return 0;
      }
    }
    if (m->n_slot + n > LM_SLOTS) {
      return 0;
    }
    s->base = m->n_slot;
    for (u32 k = 0u; k < n; k++) {
      LmSlot *x = &m->slot[m->n_slot++];
      u32     dim = 0u, rest = k;
      *x = (LmSlot){.sym = (u16)i, .first = LM_NONE};
      for (u32 j = 0u; j < s->arity; j++, rest /= m->n_tag) {
        if (rest % m->n_tag >= m->dom.points) {
          x->on_line |= (u8)(1u << j);
          dim++;
        }
      }
      x->tries = s->pred ? &m->pred[dim] : &m->fun[dim];
    }
  }
  for (u32 i = 0u; i < m->n_cl; i++) {
    u32 n = 1u;
    for (u32 v = 0u; v < m->cl[i].n_var; v++) {
      n *= m->n_tag;
      if (n > LM_INSTANCES) {
        return 0;
      }
    }
    if (m->n_inst + n > LM_INSTANCES) {
      return 0;
    }
    for (u32 k = 0u; k < n; k++) {
      LmInst *t = &m->inst[m->n_inst++];
      u32     rest = k;
      *t = (LmInst){.clause = (u16)i, .next = LM_NONE};
      for (u32 v = 0u; v < m->cl[i].n_var; v++, rest /= m->n_tag) {
        t->tag[v] = (u8)(rest % m->n_tag);
      }
    }
  }
  lm_points(m);
  return 1;
}

// The slot that an instance with the fewest open ones waits for.
static u32 lm_pick(const LmModel *m) {
  u32 best = UINT32_MAX, pick = LM_NONE;
  for (u32 x = 0u; x < m->n_slot; x++) {
    if (m->slot[x].at != NULL) {
      continue;
    }
    for (u32 i = m->slot[x].first; i != LM_NONE; i = m->inst[i].next) {
      u32 cost = m->inst[i].open * 1024u + m->slot[x].tries->n;
      if (cost < best) {
        best = cost;
        pick = x;
      }
    }
  }
  return pick;
}

// 1 a model, 0 none of this kind, -1 out of time or room.
static int lm_search(LmModel *m, double end) {
  LmLevels blame[LM_LEVELS] = {{{0}}};
  u32      next[LM_LEVELS], l = 0u;
  for (u32 i = 0u; i < m->n_inst; i++) {
    LmLevels none = {{0}};
    LmInst  *t = &m->inst[i];
    u32      lack, deep, open = lm_resolve(m, t, &lack, &deep, &none);
    if (open == 0u || lm_sure(m, t)) {
      if (!lm_test(m, t)) {
        return 0;
      }
      continue;
    }
    t->open = (u8)(open > 250u ? 250u : open);
    t->next = m->slot[lack].first;
    m->slot[lack].first = i;
  }
  for (;;) {
    u32 x = lm_pick(m);
    if (x == LM_NONE) {
      return 1;
    }
    if (l == LM_LEVELS) {
      return -1;
    }
    blame[l] = (LmLevels){{0}};
    next[l] = 0u;
    // Some of them may no longer need x.
    u8 fits = (u8)lm_place_all(m, x, &blame[l]);
    if (fits && m->slot[x].first == LM_NONE) {
      continue;
    }
    if (!fits) {
      next[l] = m->slot[x].tries->n;
    }
    m->at[l] = x;
    for (;;) {
      LmSlot *s = &m->slot[m->at[l]];
      u8      down = 0u;
      while (next[l] < s->tries->n && !down) {
        s->at = &s->tries->p[next[l]++];
        s->level = l;
        if ((++m->nodes & 15u) == 0u && (cli_wall_now() >= end || embedded_abort_requested())) {
          return -1;
        }
        down = (u8)lm_place_all(m, m->at[l], &blame[l]);
      }
      if (down) {
        l++;
        break;
      }
      s->at = NULL;
      LmLevels b = blame[l];
      b.w[l / 64u] &= (1ull << (l % 64u)) - 1ull;
      u32 to = LM_NONE;
      for (u32 k = l / 64u + 1u; k-- > 0u && to == LM_NONE;) {
        if (b.w[k] != 0ull) {
          to = k * 64u + 63u - (u32)__builtin_clzll(b.w[k]);
        }
      }
      if (to == LM_NONE) {
        return 0;
      }
      while (--l > to) {
        m->slot[m->at[l]].at = NULL;
      }
      for (u32 k = 0u; k < LM_LEVELS / 64u; k++) {
        blame[l].w[k] |= b.w[k];
      }
    }
  }
}

// Every instance again, the slots that none of them needs at their first value.
static int lm_verify(LmModel *m) {
  for (u32 x = 0u; x < m->n_slot; x++) {
    m->slot[x].at = m->slot[x].at == NULL ? &m->slot[x].tries->p[0] : m->slot[x].at;
  }
  for (u32 i = 0u; i < m->n_inst; i++) {
    LmLevels used = {{0}};
    u32      lack, deep;
    if (lm_resolve(m, &m->inst[i], &lack, &deep, &used) != 0u || !lm_valid(m, &m->inst[i])) {
      return 0;
    }
  }
  return 1;
}

// --- the claim ---------------------------------------------------------------------

static void lm_print_number(FILE *out, int c, u32 den, u8 kind) {
  if (kind != LM_RAT) {
    fprintf(out, "%d", c);
  } else if (c % (int)den == 0) {
    fprintf(out, "%d/1", c / (int)den);
  } else {
    fprintf(out, "%d/%u", c, den);
  }
}

static void lm_print_form(FILE *out, const LmSlot *s, u32 arity, u8 kind) {
  const LmMap *x = s->at;
  u32 n = 0u, left = 0u, d = 0u;
  for (u32 j = 0u; j < LM_ARITY; j++) {
    n += x->c[j] != 0;
  }
  n += x->k != 0 || n == 0u;
  for (u32 i = 0u; i + 1u < n; i++) {
    fputs("$sum(", out);
  }
  for (u32 j = 0u; j <= arity; j++) {
    int c = j == arity ? x->k : ((s->on_line >> j) & 1u) ? x->c[d++] : 0;
    if (c == 0 && (j < arity || left > 0u)) {
      continue;
    }
    if (left > 0u) {
      fputc(',', out);
    }
    if (j == arity) {
      lm_print_number(out, c, x->den, kind);
    } else if (c == (int)x->den) {
      fprintf(out, "X%u", j + 1u);
    } else {
      fputs("$product(", out);
      lm_print_number(out, c, x->den, kind);
      fprintf(out, ",X%u)", j + 1u);
    }
    if (left++ > 0u) {
      fputc(')', out);
    }
  }
}

static void lm_print_domain(FILE *out, const LmModel *m, const char *sort) {
  u32 p = m->dom.points, n = m->n_tag;
  for (u32 t = 0u; t < n; t++) {
    if (t < p) {
      fprintf(out, "tff(declare_point%u,type,point%u: $i).\n", t + 1u, t + 1u);
    } else {
      fprintf(out, "tff(declare_line%u,type,line%u: %s > $i).\n", t - p + 1u, t - p + 1u, sort);
    }
  }
  fputs("tff(domain,axiom,! [X: $i] : ( ", out);
  for (u32 t = 0u; t < n; t++) {
    fputs(t > 0u ? " | " : "", out);
    if (t < p) {
      fprintf(out, "X = point%u", t + 1u);
    } else {
      fprintf(out, "? [I: %s] : ( %sX = line%u(I) )", sort, m->dom.kind == LM_NAT ? "$greatereq(I,0) & " : "",
              t - p + 1u);
    }
  }
  fputs(" )).\n", out);
  for (u32 t = 0u; t < n; t++) {
    if (t >= p) {
      fprintf(out, "tff(distinct_line%u,axiom,! [I: %s,J: %s] : ( line%u(I) = line%u(J) => I = J )).\n", t - p + 1u,
              sort, sort, t - p + 1u, t - p + 1u);
    }
    for (u32 u = t + 1u; u < n; u++) {
      if (u < p) {
        fprintf(out, "tff(distinct_%u_%u,axiom,point%u != point%u).\n", t + 1u, u + 1u, t + 1u, u + 1u);
      } else if (t < p) {
        fprintf(out, "tff(distinct_%u_%u,axiom,! [I: %s] : point%u != line%u(I)).\n", t + 1u, u + 1u, sort, t + 1u,
                u - p + 1u);
      } else {
        fprintf(out, "tff(distinct_%u_%u,axiom,! [I: %s,J: %s] : line%u(I) != line%u(J)).\n", t + 1u, u + 1u, sort,
                sort, t - p + 1u, u - p + 1u);
      }
    }
  }
}

static void lm_print(FILE *out, const LmModel *m) {
  static const char *REL[] = {"", "", "$greatereq", "$greater"};
  const char *sort = m->dom.kind == LM_RAT ? "$rat" : "$int", *zero = m->dom.kind == LM_RAT ? "0/1" : "0";
  u32         p = m->dom.points;
  lm_print_domain(out, m, sort);
  for (u32 x = 0u; x < m->n_slot; x++) {
    const LmSlot *s = &m->slot[x];
    const LmSym  *y = &m->sym[s->sym];
    char          name[TP_NAME_LEN + 4u];
    if (!fof_trace_sym_name(y->lab, name, sizeof name)) {
      continue;
    }
    fprintf(out, "tff(value_%u,axiom,", x);
    u32 n = 0u, rest = x - y->base;
    for (u32 j = 0u; j < y->arity; j++) {
      if ((s->on_line >> j) & 1u) {
        fprintf(out, "%sX%u: %s", n++ == 0u ? "! [" : ",", j + 1u, sort);
      }
    }
    fputs(n > 0u ? "] : ( " : "", out);
    u32 guard = 0u;
    for (u32 j = 0u; m->dom.kind == LM_NAT && j < y->arity; j++) {
      if ((s->on_line >> j) & 1u) {
        fprintf(out, "%s$greatereq(X%u,0)", guard++ == 0u ? "( " : " & ", j + 1u);
      }
    }
    fputs(guard > 0u ? " ) => ( " : "", out);
    fputs(y->pred && s->at->rel == LM_FALSE ? "~" : "", out);
    fputs(name, out);
    for (u32 j = 0u; j < y->arity; j++, rest /= m->n_tag) {
      u32 t = rest % m->n_tag;
      fputs(j == 0u ? "(" : ",", out);
      if (t < p) {
        fprintf(out, "point%u", t + 1u);
      } else {
        fprintf(out, "line%u(X%u)", t - p + 1u, j + 1u);
      }
    }
    fputs(y->arity > 0u ? ")" : "", out);
    if (!y->pred && s->at->tag < p) {
      fprintf(out, " = point%u", s->at->tag + 1u);
    } else if (!y->pred) {
      fprintf(out, " = line%u(", s->at->tag - p + 1u);
      lm_print_form(out, s, y->arity, m->dom.kind);
      fputc(')', out);
    } else if (s->at->rel == LM_GE || s->at->rel == LM_GT) {
      fprintf(out, " <=> %s(", REL[s->at->rel]);
      lm_print_form(out, s, y->arity, m->dom.kind);
      fprintf(out, ",%s)", zero);
    } else if (s->at->rel > LM_TRUE) {
      fputs(s->at->rel == LM_NE ? " <~> ( " : " <=> ( ", out);
      lm_print_form(out, s, y->arity, m->dom.kind);
      fprintf(out, " = %s )", zero);
    }
    fprintf(out, "%s%s).\n", guard > 0u ? " )" : "", n > 0u ? " )" : "");
  }
}

static int lm_read(LmModel *m, FolClause **clauses, int count) {
  u32 open = 0u;
  if (g_fof_claim_why != NULL || count <= 0 || (u32)count > LM_CLAUSES) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    if (clauses[i] != NULL && !lm_read_clause(m, clauses[i])) {
      return 0;
    }
  }
  for (u32 i = 0u; i < m->n_sym; i++) {
    open |= !m->sym[i].pred && m->sym[i].arity > 0u;
  }
  u32 most = 0u;
  for (u32 i = 0u; i < m->n_cl; i++) {
    most = m->cl[i].n_lit > most ? m->cl[i].n_lit : most;
  }
  m->slot = (LmSlot *)malloc(LM_SLOTS * sizeof *m->slot);
  m->inst = (LmInst *)malloc(LM_INSTANCES * sizeof *m->inst);
  m->slot_of = (u32 *)malloc(((size_t)m->n_op + 1u) * sizeof *m->slot_of);
  m->truth = (u8 *)malloc((size_t)most + 1u);
  // Without a proper function a model can be finite.
  return open && m->slot != NULL && m->inst != NULL && m->slot_of != NULL && m->truth != NULL;
}

// 1 when the clauses have a model of this kind.  Each domain in turn gets a
// share of the time, which doubles from round to round.
static int linear_model(FolClause **clauses, int count, double end) {
  LmModel *m = (LmModel *)calloc(1, sizeof *m);
  int      r = 0;
  u8       closed[LM_N_DOMAINS] = {0};
  u32      left = LM_N_DOMAINS;
  double   start = cli_wall_now();
  if (m == NULL || !lm_read(m, clauses, count)) {
    lm_free(m);
    return 0;
  }
  for (double share = 0.001; r != 1 && left > 0u && cli_wall_now() < end; share *= 2.0) {
    for (u32 i = 0u; r != 1 && i < LM_N_DOMAINS; i++) {
      if (closed[i]) {
        continue;
      }
      double now = cli_wall_now();
      if (now >= end || embedded_abort_requested()) {
        break;
      }
      m->dom = LM_DOMAINS[i];
      m->nodes = 0u;
      r = lm_lay_out(m) ? lm_search(m, fmin(end, now + share)) : 0;
      if (r == 0) {
        closed[i] = 1u;
        left--;
      }
      if (fmb_trace()) {
        fprintf(stderr, "linear model %u points %u lines %c: %d, %u slots, %u instances, %llu tries, %.4f s\n",
                m->dom.points, m->dom.lines, "NZQ"[m->dom.kind], r, m->n_slot, m->n_inst,
                (unsigned long long)m->nodes, cli_wall_now() - start);
      }
    }
  }
  r = r == 1 && lm_verify(m);
  if (r == 1 && !g_fmb_typed) {
    char  *text = NULL;
    size_t len = 0u;
    FILE  *out = open_memstream(&text, &len);
    if (out != NULL) {
      fprintf(out, "%% SZS output start Model for %s\n", g_cli_probpath);
      lm_print(out, m);
      fprintf(out, "%% SZS output end Model for %s\n", g_cli_probpath);
      if (fclose(out) == 0 && text != NULL) {
        g_cli_prepass_proof = embedded_copy_proof(text);
      } else {
        embedded_free_stream_buffer(text);
      }
    }
  }
  lm_free(m);
  return r == 1;
}
