// ===================================================================
// Checking the higher-order search's THF proofs
// ===================================================================
//
// The proof (hol_proof.c) is a list of thf records after the problem's own.
// A problem formula is compared with the record of that name in the problem.
// A new symbol has one axiom, of a shape that every model of the older
// symbols can satisfy: a definition, or a witness ! [Xs] : ((? [Y] : p Y) =>
// p (k Xs)). Every other step names the instances of its parents that its
// conclusion follows from; with the conclusion's variables as new constants
// this is a question about ground terms, and ph_entails answers it by
// splitting on formulas and closing equality under congruence,
// extensionality and beta reduction. The checker has its own terms (Ph*) and
// shares nothing with the search in src/hol/ but the THF reader.
//
// A step that ph_entails cannot derive leaves the whole proof unverified.

enum { PH_CONST, PH_BV, PH_APP, PH_LAM };

enum { PHC_PLAIN, PHC_TRUE, PHC_FALSE, PHC_NOT, PHC_AND, PHC_EQ, PHC_PI, PHC_CHOICE };

enum { PH_CACHE = 1 << 15, PH_LOCALS = 200000, PH_SPLITS = 20000, PH_NODES = 40000000,
       PH_EXT_PAIRS = 200, PH_SCOPE = 8192 };

typedef struct {
  const ThTy *ty;
  u32         a, b;
  u32         loose;  // one more than the largest loose bound index
  u8          k;
} PhNode;

typedef struct {
  const ThTy *ty;
  u32         tm;
  u8          kind;
} PhConst;

typedef struct {
  u32 kind, t, k, x, r;
} PhMemo;

// A term at hand in ph_entails.
typedef struct {
  u32 t;
  u32 x, y;   // operands of op, else function and argument
  u32 sk;     // a lambda term with its closed subterms taken out, or 0
  u32 at, n;  // those subterms in arg, or the pairs of a quantifier
  u8  op;
  u8  as_arg;
  u8  acts;   // applied to an argument it reduces
} PhLoc;

typedef struct {
  u32 n, i, l, r;  // a reduct r of the term n: subterm i replaced by l
} PhRed;

typedef struct {
  const ThVar *v;
  u32          tm;   // a closed term, or 0 for a binder
  u32          level;
} PhScope;

typedef struct {
  PhNode  *node;
  u32      nnode, node_cap;
  u32     *tab;
  u32      tab_cap;
  PhConst *c;
  u32      nc, c_cap;
  u32     *logic[PHC_CHOICE + 1];  // the logical constants by type
  u32      logic_cap[PHC_CHOICE + 1];
  ThTy   **fun;                    // function types by their hash
  u32      fun_cap, nfun;
  PhMemo  *memo;
  u32      tru, fls, neg, conj;
  u64      work;
  // conversion
  PhScope  scope[PH_SCOPE];
  u32      nscope, depth;
  // ph_entails
  u32     *where;    // by term: its place in loc plus one
  u32      where_cap;
  PhLoc   *loc;
  u32      nloc, loc_cap;
  u32     *root;
  u32     *arg;
  u32      narg, arg_cap;
  u32     *fact;
  u32      nfact, fact_cap;
  PhRed   *red;
  u32      nred, red_cap;
  u32     *red_tab;
  u32      red_tab_cap;
  u32     *sig;
  u32      sig_cap;
  u32     *head;
  u32      head_cap;
  u32      splits, max_splits, max_nodes;
  u8       conflict;
  u8       every;    // reduce with every function of a class, not one
} Ph;

#define PN(t) (g->node[t])

static _Noreturn void ph_fail(const char *why) {
  i10_fail(I10_RC_INPUT, "%s", why);
}

static void ph_spend(Ph *g, u64 n) {
  g->work += n;
  if (g->work > 6000000000ull ||
      ((g->work & 0xFFFFF) < n && g_pc_deadline > 0.0 && pc_wall_now() > g_pc_deadline)) {
    ph_fail("out of time");
  }
}

static void *ph_grow(void *v, u32 *cap, u32 n, size_t size) {
  if (n < *cap) {
    return v;
  }
  *cap = *cap ? 2 * *cap : 1024;
  *cap = *cap > n ? *cap : n + 1;
  v = realloc(v, *cap * size);
  if (v == NULL) {
    ph_fail("out of memory");
  }
  return v;
}

static u32 ph_hash(u64 a, u64 b, u64 c) {
  u64 x = (a * 0x9e3779b97f4a7c15ull) ^ (b + 0x7f4a7c15u) * 0xbf58476d1ce4e5b9ull;
  x ^= x >> 31;
  x = (x + c) * 0x94d049bb133111ebull;
  return (u32)(x ^ x >> 29);
}

// ---- terms ----------------------------------------------------------

// The reader's function type, without its name for each request.
static ThTy *ph_fun(Ph *g, const ThTy *dom, const ThTy *cod) {
  if (2 * g->nfun >= g->fun_cap) {
    u32    cap = g->fun_cap ? 2 * g->fun_cap : 1024;
    ThTy **v   = (ThTy **)calloc(cap, sizeof(ThTy *));
    if (v == NULL) {
      ph_fail("out of memory");
    }
    for (u32 i = 0; i < g->fun_cap; i++) {
      if (g->fun[i] != NULL) {
        u32 p = ph_hash((u64)g->fun[i]->dom->id, (u64)g->fun[i]->cod->id, 5) & (cap - 1);
        while (v[p] != NULL) {
          p = (p + 1) & (cap - 1);
        }
        v[p] = g->fun[i];
      }
    }
    free(g->fun);
    g->fun     = v;
    g->fun_cap = cap;
  }
  u32 p = ph_hash((u64)dom->id, (u64)cod->id, 5) & (g->fun_cap - 1);
  for (; g->fun[p] != NULL; p = (p + 1) & (g->fun_cap - 1)) {
    if (g->fun[p]->dom == dom && g->fun[p]->cod == cod) {
      return g->fun[p];
    }
  }
  g->nfun++;
  return g->fun[p] = th_ty_fun((ThTy *)dom, (ThTy *)cod);
}

static u32 ph_node(Ph *g, u8 k, u32 a, u32 b, const ThTy *ty) {
  if (2 * g->nnode >= g->tab_cap) {
    g->tab_cap = g->tab_cap ? 2 * g->tab_cap : 1u << 16;
    free(g->tab);
    g->tab = (u32 *)calloc(g->tab_cap, sizeof(u32));
    for (u32 i = 1; g->tab != NULL && i < g->nnode; i++) {
      const PhNode *n = &g->node[i];
      u32 p = ph_hash((u64)n->a << 2 | n->k, n->b, (u64)n->ty->id) & (g->tab_cap - 1);
      while (g->tab[p] != 0) {
        p = (p + 1) & (g->tab_cap - 1);
      }
      g->tab[p] = i;
    }
    if (g->tab == NULL) {
      ph_fail("out of memory");
    }
  }
  u32 p = ph_hash((u64)a << 2 | k, b, (u64)ty->id) & (g->tab_cap - 1);
  for (; g->tab[p] != 0; p = (p + 1) & (g->tab_cap - 1)) {
    const PhNode *n = &g->node[g->tab[p]];
    if (n->a == a && n->b == b && n->k == k && n->ty == ty) {
      return g->tab[p];
    }
  }
  if (g->nnode > g->max_nodes) {
    ph_fail("too many terms");
  }
  g->node = (PhNode *)ph_grow(g->node, &g->node_cap, g->nnode, sizeof(PhNode));
  u32 loose = 0;
  if (k == PH_BV) {
    loose = a + 1;
  } else if (k == PH_APP) {
    loose = PN(a).loose > PN(b).loose ? PN(a).loose : PN(b).loose;
  } else if (k == PH_LAM) {
    loose = PN(a).loose > 0 ? PN(a).loose - 1 : 0;
  }
  g->node[g->nnode] = (PhNode){ty, a, b, loose, k};
  g->tab[p] = g->nnode;
  ph_spend(g, 1);
  return g->nnode++;
}

static u32 ph_const(Ph *g, u8 kind, const ThTy *ty) {
  g->c = (PhConst *)ph_grow(g->c, &g->c_cap, g->nc, sizeof(PhConst));
  u32 c = g->nc++;
  u32 t = ph_node(g, PH_CONST, c, 0, ty);
  g->c[c] = (PhConst){ty, t, kind};
  return t;
}

static u8 ph_kind(const Ph *g, u32 t) {
  return g->node[t].k == PH_CONST ? g->c[g->node[t].a].kind : PHC_PLAIN;
}

// The logical constant of this kind and type.
static u32 ph_logic(Ph *g, u8 kind, const ThTy *ty) {
  u32 i = (u32)ty->id;
  u32 n = g->logic_cap[kind];
  if (i >= n) {
    g->logic[kind] = (u32 *)ph_grow(g->logic[kind], &g->logic_cap[kind], i, sizeof(u32));
    memset(g->logic[kind] + n, 0, (g->logic_cap[kind] - n) * sizeof(u32));
  }
  if (g->logic[kind][i] == 0) {
    u32 t = ph_const(g, kind, ty);
    g->logic[kind][i] = t;
  }
  return g->logic[kind][i];
}

static u32 ph_app(Ph *g, u32 f, u32 x);
static u32 ph_lam(Ph *g, ThTy *dom, u32 body);

// The operands of a conjunction or an equation: its kind, or 0.
static u8 ph_operands(const Ph *g, u32 t, u32 *x, u32 *y) {
  const PhNode *n = &g->node[t];
  if (n->k != PH_APP || g->node[n->a].k != PH_APP) {
    return 0;
  }
  u8 k = ph_kind(g, g->node[n->a].a);
  *x = g->node[n->a].b;
  *y = n->b;
  return k == PHC_AND || k == PHC_EQ ? k : 0;
}

static u32 ph_and(Ph *g, u32 a, u32 b);
static u32 ph_eq(Ph *g, u32 a, u32 b);

enum { PHM_SHIFT, PHM_INST };

// t with its indices from k on raised by d (d < 0: k .. k - d - 1 not in t).
static u32 ph_shift(Ph *g, u32 t, int d, u32 k) {
  if (PN(t).loose <= k || d == 0) {
    return t;
  }
  if (PN(t).k == PH_BV) {
    return ph_node(g, PH_BV, (u32)((int)PN(t).a + d), 0, PN(t).ty);
  }
  PhMemo *m = &g->memo[ph_hash(t, (u64)k << 1, (u64)(u32)d) & (PH_CACHE - 1)];
  if (m->kind == PHM_SHIFT && m->t == t && m->k == k && m->x == (u32)d && m->r != 0) {
    return m->r;
  }
  ph_spend(g, 1);
  u32 r, x, y;
  u8  op = ph_operands(g, t, &x, &y);
  if (op != 0) {
    x = ph_shift(g, x, d, k);
    y = ph_shift(g, y, d, k);
    r = op == PHC_AND ? ph_and(g, x, y) : ph_eq(g, x, y);
  } else if (PN(t).k == PH_APP) {
    u32 f = ph_shift(g, PN(t).a, d, k);
    r = ph_app(g, f, ph_shift(g, PN(t).b, d, k));
  } else {
    r = ph_lam(g, PN(t).ty->dom, ph_shift(g, PN(t).a, d, k + 1));
  }
  *m = (PhMemo){PHM_SHIFT, t, k, (u32)d, r};
  return r;
}

// t with x for the index k, the indices above it lowered.
static u32 ph_inst(Ph *g, u32 t, u32 k, u32 x) {
  if (PN(t).loose <= k) {
    return t;
  }
  if (PN(t).k == PH_BV) {
    return PN(t).a == k ? ph_shift(g, x, (int)k, 0) : ph_node(g, PH_BV, PN(t).a - 1, 0, PN(t).ty);
  }
  PhMemo *m = &g->memo[ph_hash(t, (u64)k << 1 | 1, x) & (PH_CACHE - 1)];
  if (m->kind == PHM_INST && m->t == t && m->k == k && m->x == x && m->r != 0) {
    return m->r;
  }
  ph_spend(g, 1);
  u32 r, a, b;
  u8  op = ph_operands(g, t, &a, &b);
  if (op != 0) {
    a = ph_inst(g, a, k, x);
    b = ph_inst(g, b, k, x);
    r = op == PHC_AND ? ph_and(g, a, b) : ph_eq(g, a, b);
  } else if (PN(t).k == PH_APP) {
    u32 f = ph_inst(g, PN(t).a, k, x);
    r = ph_app(g, f, ph_inst(g, PN(t).b, k, x));
  } else {
    r = ph_lam(g, PN(t).ty->dom, ph_inst(g, PN(t).a, k + 1, x));
  }
  *m = (PhMemo){PHM_INST, t, k, x, r};
  return r;
}

static u32 ph_raw(Ph *g, u32 f, u32 x) {
  return ph_node(g, PH_APP, f, x, PN(f).ty->cod);
}

static void ph_typed(int ok) {
  if (!ok) {
    ph_fail("ill-typed term");
  }
}

static u32 ph_not(Ph *g, u32 a) {
  ph_typed(PN(a).ty == g_th_o);
  if (a == g->tru || a == g->fls) {
    return a == g->tru ? g->fls : g->tru;
  }
  if (PN(a).k == PH_APP && PN(a).a == g->neg) {
    return PN(a).b;
  }
  return ph_raw(g, g->neg, a);
}

// A conjunction holds its conjuncts once each, in order of their numbers.
static u32 ph_and(Ph *g, u32 a, u32 b) {
  u32 part[2] = {a, b};
  u32 v[1024];
  u32 n = 0;
  ph_typed(PN(a).ty == g_th_o && PN(b).ty == g_th_o);
  for (int i = 0; i < 2; i++) {
    u32 t = part[i], x, y;
    while (t != 0) {
      u32 c = t;
      t = 0;
      if (ph_operands(g, c, &x, &y) == PHC_AND) {
        c = x;
        t = y;
      }
      if (c == g->fls) {
        return c;
      }
      if (c == g->tru) {
        continue;
      }
      u32 j = n;
      while (j > 0 && v[j - 1] > c) {
        j--;
      }
      if (j > 0 && v[j - 1] == c) {
        continue;
      }
      if (n == 1024) {
        ph_fail("conjunction too long");
      }
      memmove(&v[j + 1], &v[j], (n - j) * sizeof(u32));
      v[j] = c;
      n++;
    }
  }
  if (n == 0) {
    return g->tru;
  }
  // A negated conjunction all of whose parts are here contradicts them.
  for (u32 i = 0; i < n; i++) {
    if (PN(v[i]).k == PH_APP && PN(v[i]).a == g->neg) {
      u32 t = PN(v[i]).b, j = 0;
      while (t != 0 && j < n) {
        u32 c = t;
        t = 0;
        if (ph_operands(g, c, &a, &b) == PHC_AND) {
          c = a;
          t = b;
        }
        for (j = 0; j < n && v[j] != c;) {
          j++;
        }
      }
      if (j < n) {
        return g->fls;
      }
    }
  }
  u32 r = v[n - 1];
  for (u32 i = n - 1; i > 0; i--) {
    r = ph_raw(g, ph_raw(g, g->conj, v[i - 1]), r);
  }
  return r;
}

static u32 ph_or(Ph *g, u32 a, u32 b) {
  return ph_not(g, ph_and(g, ph_not(g, a), ph_not(g, b)));
}

static int ph_has_bv(const Ph *g, u32 t, u32 k);

static u32 ph_all(Ph *g, u32 p) {
  const ThTy *ty = PN(p).ty;
  ph_typed(ty->fun && ty->cod == g_th_o);
  if (PN(p).k == PH_LAM && !ph_has_bv(g, PN(p).a, 0)) {
    return ph_shift(g, PN(p).a, -1, 0);  // no type is empty
  }
  return ph_raw(g, ph_logic(g, PHC_PI, ph_fun(g, ty, g_th_o)), p);
}

// An equation of functions says that their values are equal.
static u32 ph_eq(Ph *g, u32 a, u32 b) {
  const ThTy *ty = PN(a).ty;
  ph_typed(ty == PN(b).ty);
  if (a == b) {
    return g->tru;
  }
  if (ty->fun) {
    u32 v = ph_node(g, PH_BV, 0, 0, ty->dom);
    u32 l = ph_app(g, ph_shift(g, a, 1, 0), v);
    u32 r = ph_app(g, ph_shift(g, b, 1, 0), v);
    return ph_all(g, ph_lam(g, ty->dom, ph_eq(g, l, r)));
  }
  int flip = 0;
  if (ty == g_th_o) {
    if (a == g->tru || a == g->fls) {
      return a == g->tru ? b : ph_not(g, b);
    }
    if (b == g->tru || b == g->fls) {
      return b == g->tru ? a : ph_not(g, a);
    }
    for (int i = 0; i < 2; i++) {
      if (PN(a).k == PH_APP && PN(a).a == g->neg) {
        a = PN(a).b;
        flip = !flip;
      }
      u32 t = a;
      a = b;
      b = t;
    }
    if (a == b) {
      return flip ? g->fls : g->tru;
    }
  }
  if (a > b) {
    u32 t = a;
    a = b;
    b = t;
  }
  u32 e = ph_logic(g, PHC_EQ, ph_fun(g, ty, ph_fun(g, ty, g_th_o)));
  u32 r = ph_raw(g, ph_raw(g, e, a), b);
  return flip ? ph_not(g, r) : r;
}

static u32 ph_app(Ph *g, u32 f, u32 x) {
  if (!PN(f).ty->fun || PN(f).ty->dom != PN(x).ty) {
    ph_fail("ill-typed application");
  }
  if (PN(f).k == PH_LAM) {
    return ph_inst(g, PN(f).a, 0, x);
  }
  switch (ph_kind(g, f)) {
    case PHC_NOT: {
      return ph_not(g, x);
    }
    case PHC_PI: {
      return ph_all(g, x);
    }
    case PHC_AND:
    case PHC_EQ: {
      // One operand: a lambda term for the other.
      u32 a = ph_shift(g, x, 1, 0);
      u32 v = ph_node(g, PH_BV, 0, 0, PN(x).ty);
      return ph_lam(g, (ThTy *)PN(x).ty, ph_kind(g, f) == PHC_AND ? ph_and(g, a, v) : ph_eq(g, a, v));
    }
    default: {
      break;
    }
  }
  return ph_raw(g, f, x);
}

static int ph_has_bv(const Ph *g, u32 t, u32 k) {
  while (g->node[t].loose > k) {
    const PhNode *n = &g->node[t];
    if (n->k == PH_BV) {
      return n->a == k;
    }
    if (n->k == PH_APP) {
      if (ph_has_bv(g, n->b, k)) {
        return 1;
      }
    } else {
      k++;
    }
    t = n->a;
  }
  return 0;
}

static u32 ph_lam(Ph *g, ThTy *dom, u32 body) {
  if (PN(body).k == PH_APP) {
    u32 f = PN(body).a, x = PN(body).b;
    int op = PN(f).k == PH_APP && ph_kind(g, PN(f).a) != PHC_PLAIN && ph_kind(g, PN(f).a) != PHC_CHOICE;
    if (!op && PN(x).k == PH_BV && PN(x).a == 0 && !ph_has_bv(g, f, 0)) {
      return ph_shift(g, f, -1, 0);
    }
  }
  return ph_node(g, PH_LAM, body, 0, ph_fun(g, dom, PN(body).ty));
}

// ---- terms of the reader --------------------------------------------

typedef struct {
  u32 tm;
  u8  defined;  // of the problem, or its axiom was read
} PhSym;

static Ph    *g_ph;
static PhSym *g_ph_sym;  // by constant number
static u32    g_ph_nsym;
static int    g_ph_new;  // the symbol that the record at hand may introduce

static void ph_push(Ph *g, const ThVar *v, u32 tm) {
  if (g->nscope == PH_SCOPE) {
    ph_fail("too many variables");
  }
  g->scope[g->nscope++] = (PhScope){v, tm, g->depth};
}

static u32 ph_of(Ph *g, const ThTm *t);

static PhSym *ph_sym(const ThConst *c) {
  if ((u32)c->id >= g_ph_nsym) {
    u32 n = (u32)g_th_consts.n;
    g_ph_sym = (PhSym *)realloc(g_ph_sym, n * sizeof(PhSym));
    if (g_ph_sym == NULL) {
      ph_fail("out of memory");
    }
    memset(g_ph_sym + g_ph_nsym, 0, (n - g_ph_nsym) * sizeof(PhSym));
    g_ph_nsym = n;
  }
  return &g_ph_sym[c->id];
}

static u32 ph_symbol(Ph *g, const ThConst *c) {
  PhSym *s = ph_sym(c);
  if (s->tm == 0) {
    s->tm = ph_const(g, PHC_PLAIN, c->ty);
  }
  return s->tm;
}

static u32 ph_of_bound(Ph *g, const ThTm *t, int flip) {
  ph_push(g, t->v, 0);
  g->depth++;
  u32 b = ph_of(g, t->a);
  g->depth--;
  g->nscope--;
  return ph_lam(g, t->v->ty, flip ? ph_not(g, b) : b);
}

static u32 ph_of(Ph *g, const ThTm *t) {
  switch (t->k) {
    case THK_VAR: {
      for (u32 i = g->nscope; i-- > 0;) {
        if (g->scope[i].v == t->v) {
          return g->scope[i].tm != 0 ? g->scope[i].tm
                                     : ph_node(g, PH_BV, g->depth - 1 - g->scope[i].level, 0, t->v->ty);
        }
      }
      ph_fail("free variable");
    }
    case THK_CONST: {
      if (t->c->description_domain != NULL) {
        if (t->c->definite) {
          ph_fail("definite description");
        }
        return ph_logic(g, PHC_CHOICE, t->c->ty);
      }
      if (!ph_sym(t->c)->defined && t->c->id != g_ph_new) {
        ph_fail("symbol without an axiom");
      }
      return ph_symbol(g, t->c);
    }
    case THK_APP: {
      u32 f = ph_of(g, t->a);
      return ph_app(g, f, ph_of(g, t->b));
    }
    case THK_LAM: {
      return ph_of_bound(g, t, 0);
    }
    case THK_ALL: {
      return ph_all(g, ph_of_bound(g, t, 0));
    }
    case THK_EX: {
      return ph_not(g, ph_all(g, ph_of_bound(g, t, 1)));
    }
    case THK_NOT: {
      return ph_not(g, ph_of(g, t->a));
    }
    case THK_TRUE: {
      return g->tru;
    }
    case THK_FALSE: {
      return g->fls;
    }
    case THK_EQ: {
      u32 a = ph_of(g, t->a);
      return ph_eq(g, a, ph_of(g, t->b));
    }
    case THK_BIN: {
      u32 a = ph_of(g, t->a);
      u32 b = ph_of(g, t->b);
      switch (t->op) {
        case THC_AND: {
          return ph_and(g, a, b);
        }
        case THC_NAND: {
          return ph_not(g, ph_and(g, a, b));
        }
        case THC_OR: {
          return ph_or(g, a, b);
        }
        case THC_NOR: {
          return ph_not(g, ph_or(g, a, b));
        }
        case THC_IMP: {
          return ph_or(g, ph_not(g, a), b);
        }
        case THC_IFF: {
          return ph_eq(g, a, b);
        }
        case THC_XOR: {
          return ph_not(g, ph_eq(g, a, b));
        }
        default: {
          break;
        }
      }
      break;
    }
    default: {
      break;
    }
  }
  ph_fail("unsupported term");
}

// ---- ground entailment ----------------------------------------------

static u32 ph_find(Ph *g, u32 i) {
  while (g->root[i] != i) {
    i = g->root[i] = g->root[g->root[i]];
  }
  return i;
}

// The places 0 and 1 are $true and $false, the least of their classes.
static int ph_merge(Ph *g, u32 a, u32 b) {
  a = ph_find(g, a);
  b = ph_find(g, b);
  if (a == b) {
    return 0;
  }
  if (a > b) {
    u32 t = a;
    a = b;
    b = t;
  }
  ph_typed(PN(g->loc[a].t).ty == PN(g->loc[b].t).ty);
  g->root[b] = a;
  g->conflict |= a + b == 1;
  return 1;
}

static u32 ph_place(Ph *g, u32 t);

#define PH_APPLIED 0x80000000u
#define PH_ARG(a)  ((a) & 0x7FFFFFFFu)

// The closed subterms of a lambda term's body that are no logical constant,
// from left to right. With total 0 they are counted, and put into v when it
// is there, marked when applied to an argument. Else each is replaced by an
// index for one of the total binders around the lambda term.
static u32 ph_holes(Ph *g, u32 t, u32 depth, u32 *v, u32 *n, u32 total, int applied) {
  u8 op = PN(t).k == PH_APP ? ph_kind(g, PN(t).a) : PHC_PLAIN;
  if (PN(t).loose == 0 && op != PHC_AND && op != PHC_EQ) {
    if (PN(t).k == PH_CONST && ph_kind(g, t) != PHC_PLAIN) {
      return t;
    }
    if (total == 0) {
      if (v != NULL) {
        v[*n] = applied ? t | PH_APPLIED : t;
      }
      ++*n;
      return t;
    }
    return ph_node(g, PH_BV, depth + total - 1 - (*n)++, 0, PN(t).ty);
  }
  if (PN(t).k == PH_BV) {
    return t;
  }
  if (PN(t).k == PH_LAM) {
    u32 b = ph_holes(g, PN(t).a, depth + 1, v, n, total, 0);
    return total == 0 ? t : ph_node(g, PH_LAM, b, 0, PN(t).ty);
  }
  u32 f = ph_holes(g, PN(t).a, depth, v, n, total, 1);
  u32 x = ph_holes(g, PN(t).b, depth, v, n, total, 0);
  return total == 0 ? t : ph_raw(g, f, x);
}

// Pairs of functions whose equality the quantified formula ! p states.
static void ph_pairs(Ph *g, u32 p, u32 *v, u32 *n) {
  ThTy *ty = (ThTy *)PN(p).ty;
  v[0] = p;
  v[1] = ph_node(g, PH_LAM, g->tru, 0, ty);
  *n   = 2;
  if (PN(p).k != PH_LAM) {
    return;
  }
  ThTy *dom[64];
  u32   m = 0;
  u32   b = p;
  while (m < 64) {
    if (PN(b).k == PH_LAM) {
      dom[m++] = PN(b).ty->dom;
      b = PN(b).a;
    } else {
      break;
    }
    if (PN(b).k == PH_APP && ph_kind(g, PN(b).a) == PHC_PI && PN(PN(b).b).k == PH_LAM) {
      b = PN(b).b;
    } else {
      break;
    }
  }
  int neg = PN(b).k == PH_APP && PN(b).a == g->neg;
  u32 e   = neg ? PN(b).b : b;
  u32 l, r;
  if (ph_operands(g, e, &l, &r) == PHC_EQ && (!neg || PN(l).ty == g_th_o)) {
    r = neg ? ph_not(g, r) : r;
  } else if (neg || m > 1) {
    l = e;
    r = neg ? g->fls : g->tru;
  } else {
    return;
  }
  // Predicates are equal when their negations are.
  for (int both = 0; both < (PN(l).ty == g_th_o ? 2 : 1); both++) {
    u32 a = both ? ph_not(g, l) : l;
    u32 b = both ? ph_not(g, r) : r;
    for (u32 i = m; i > 0; i--) {
      a = ph_lam(g, dom[i - 1], a);
      b = ph_lam(g, dom[i - 1], b);
    }
    v[(*n)++] = a;
    v[(*n)++] = b;
  }
}

static void ph_arg(Ph *g, u32 x) {
  g->arg = (u32 *)ph_grow(g->arg, &g->arg_cap, g->narg, sizeof(u32));
  g->arg[g->narg++] = x;
}

static u32 ph_place(Ph *g, u32 t) {
  if (t >= g->where_cap) {
    u32 old = g->where_cap;
    g->where = (u32 *)ph_grow(g->where, &g->where_cap, t, sizeof(u32));
    memset(g->where + old, 0, (g->where_cap - old) * sizeof(u32));
  }
  if (g->where[t] != 0) {
    return g->where[t] - 1;
  }
  if (PN(t).loose != 0) {
    ph_fail("open term");
  }
  PhLoc l = {.t = t};
  u32   few[6];
  u32  *v = few;
  u32   n = 0;
  u32   x, y;
  if (PN(t).k == PH_APP) {
    if (PN(t).a == g->neg) {
      l.op = PHC_NOT;
      l.x  = ph_place(g, PN(t).b);
    } else if ((l.op = ph_operands(g, t, &x, &y)) != 0) {
      l.x  = ph_place(g, x);
      l.y  = ph_place(g, y);
    } else if (ph_kind(g, PN(t).a) == PHC_PI) {
      l.op = PHC_PI;
      l.x  = ph_place(g, PN(t).b);
      ph_pairs(g, PN(t).b, v, &n);
    } else {
      l.x = ph_place(g, PN(t).a);
      l.y = ph_place(g, PN(t).b);
      g->loc[l.y].as_arg = 1;
    }
  } else if (PN(t).k == PH_LAM) {
    u32 k = 0;
    ph_holes(g, PN(t).a, 1, NULL, &n, 0, 0);
    v = (u32 *)i10_alloc((n + 1) * sizeof(u32));
    ph_holes(g, PN(t).a, 1, v, &k, 0, 0);
    k    = 0;
    l.sk = n == 0 ? t : ph_node(g, PH_LAM, ph_holes(g, PN(t).a, 1, NULL, &k, n, 0), 0, PN(t).ty);
    for (u32 i = n; i > 0; i--) {
      l.sk = ph_node(g, PH_LAM, l.sk, 0, ph_fun(g, PN(PH_ARG(v[i - 1])).ty, PN(l.sk).ty));
    }
  }
  for (u32 i = 0; i < n; i++) {
    u32 mark = v[i] & PH_APPLIED;
    u32 p    = ph_place(g, v[i] ^ mark);
    g->loc[p].as_arg |= l.sk != 0;
    v[i] = p | mark;
  }
  l.acts = l.sk != 0 || ph_kind(g, t) != PHC_PLAIN ||
           (PN(t).k == PH_APP && l.op == PHC_PLAIN && ph_kind(g, PN(t).a) != PHC_PLAIN);
  l.at   = g->narg;
  l.n    = n;
  for (u32 i = 0; i < n; i++) {
    ph_arg(g, v[i]);
  }
  if (g->nloc == PH_LOCALS) {
    ph_fail("step too large");
  }
  u32 cap = g->loc_cap;
  g->loc = (PhLoc *)ph_grow(g->loc, &g->loc_cap, g->nloc, sizeof(PhLoc));
  if (cap != g->loc_cap) {
    g->root = (u32 *)realloc(g->root, g->loc_cap * sizeof(u32));
  }
  u32 i = g->nloc++;
  g->loc[i]   = l;
  g->root[i]  = i;
  g->where[t] = i + 1;
  return i;
}

// The signature of place i: what decides its value once the values of its
// parts are known. Turned, a negation is read as that of its negation.
static u32 ph_sig(Ph *g, u32 e, u32 *k) {
  const PhLoc *l = &g->loc[e >> 1];
  if (l->sk != 0) {
    u32 h = ph_hash(l->sk, 7, l->n);
    for (u32 i = 0; i < l->n; i++) {
      h = ph_hash(h, ph_find(g, PH_ARG(g->arg[l->at + i])), i);
    }
    k[0] = 100;
    return h;
  }
  k[0] = l->op;
  k[1] = ph_find(g, e & 1 ? e >> 1 : l->x);
  k[2] = l->op == PHC_NOT || l->op == PHC_PI ? 0 : ph_find(g, l->y);
  if ((l->op == PHC_EQ || l->op == PHC_AND) && k[1] > k[2]) {
    u32 t = k[1];
    k[1] = k[2];
    k[2] = t;
  }
  return ph_hash(k[0], k[1], k[2]);
}

static int ph_same_sig(Ph *g, u32 a, const u32 *ka, u32 b) {
  u32 kb[3];
  ph_sig(g, b, kb);
  if (ka[0] != kb[0]) {
    return 0;
  }
  if (ka[0] != 100) {
    return ka[1] == kb[1] && ka[2] == kb[2];
  }
  const PhLoc *x = &g->loc[a >> 1];
  const PhLoc *y = &g->loc[b >> 1];
  int ok = x->sk == y->sk && x->n == y->n;
  for (u32 i = 0; i < x->n && ok; i++) {
    ok = ph_find(g, PH_ARG(g->arg[x->at + i])) == ph_find(g, PH_ARG(g->arg[y->at + i]));
  }
  return ok;
}

static int ph_congruence(Ph *g) {
  int changed = 0;
  if (g->sig_cap < 4 * g->nloc) {
    g->sig_cap = g->sig_cap ? g->sig_cap : 4096;
    while (g->sig_cap < 4 * g->nloc) {
      g->sig_cap *= 2;
    }
    free(g->sig);
    g->sig = (u32 *)malloc(g->sig_cap * sizeof(u32));
    if (g->sig == NULL) {
      ph_fail("out of memory");
    }
  }
  memset(g->sig, 0, g->sig_cap * sizeof(u32));
  for (u32 i = 0; i < g->nloc && !g->conflict; i++) {
    if (PN(g->loc[i].t).k == PH_CONST) {
      continue;
    }
    for (u32 e = 2 * i; e < 2 * i + (g->loc[i].op == PHC_NOT ? 2 : 1); e++) {
      u32 k[3];
      u32 p = ph_sig(g, e, k) & (g->sig_cap - 1);
      for (; g->sig[p] != 0; p = (p + 1) & (g->sig_cap - 1)) {
        u32 q = g->sig[p] - 1;
        if (ph_same_sig(g, e, k, q)) {
          changed |= ph_merge(g, e & 1 ? g->loc[i].x : i, q & 1 ? g->loc[q >> 1].x : q >> 1);
          break;
        }
      }
      if (g->sig[p] == 0) {
        g->sig[p] = e + 1;
      }
    }
  }
  return changed;
}

// The place of n with its applied subterm i replaced by the function at l.
static u32 ph_reduct(Ph *g, u32 n, u32 i, u32 l) {
  if (2 * g->nred >= g->red_tab_cap) {
    g->red_tab_cap = g->red_tab_cap ? 2 * g->red_tab_cap : 1024;
    free(g->red_tab);
    g->red_tab = (u32 *)calloc(g->red_tab_cap, sizeof(u32));
    if (g->red_tab == NULL) {
      ph_fail("out of memory");
    }
    for (u32 k = 0; k < g->nred; k++) {
      u32 p = ph_hash(g->red[k].n, g->red[k].i, g->red[k].l) & (g->red_tab_cap - 1);
      while (g->red_tab[p] != 0) {
        p = (p + 1) & (g->red_tab_cap - 1);
      }
      g->red_tab[p] = k + 1;
    }
  }
  u32 p = ph_hash(n, i, l) & (g->red_tab_cap - 1);
  for (; g->red_tab[p] != 0; p = (p + 1) & (g->red_tab_cap - 1)) {
    const PhRed *q = &g->red[g->red_tab[p] - 1];
    if (q->n == n && q->i == i && q->l == l) {
      return q->r;
    }
  }
  PhLoc m = g->loc[n];
  u32   r;
  if (m.sk == 0) {
    r = ph_app(g, g->loc[l].t, g->loc[m.y].t);
  } else {
    r = m.sk;
    for (u32 k = 0; k < m.n; k++) {
      r = ph_app(g, r, g->loc[k == i ? l : PH_ARG(g->arg[m.at + k])].t);
    }
  }
  r = ph_place(g, r);
  g->red = (PhRed *)ph_grow(g->red, &g->red_cap, g->nred, sizeof(PhRed));
  g->red[g->nred] = (PhRed){n, i, l, r};
  g->red_tab[p]   = ++g->nred;
  return r;
}

// The function that is simpler to reduce with, of the places a and b.
static u32 ph_simpler(const Ph *g, u32 a, u32 b) {
  const PhLoc *l[2] = {&g->loc[a], &g->loc[b]};
  u32 w[2];
  for (int i = 0; i < 2; i++) {
    const PhNode *n = &g->node[l[i]->t];
    int constant = n->k == PH_LAM && g->node[n->a].k == PH_CONST;
    w[i] = constant ? 0 : 1 + l[i]->n;
  }
  return w[1] < w[0] ? b : a;
}

// Reduction of terms whose function became equal to a lambda term or a
// connective.
static int ph_reduce(Ph *g) {
  int  changed = 0;
  u32  n    = g->nloc;
  g->head   = (u32 *)ph_grow(g->head, &g->head_cap, 2 * n, sizeof(u32));
  u32 *head = g->head;
  u32 *next = head + n;
  int  any  = 0;
  memset(head, 0, n * sizeof(u32));
  for (u32 i = 0; i < n; i++) {
    if (g->loc[i].acts) {
      u32 r = ph_find(g, i);
      if (g->every || head[r] == 0) {
        next[i] = head[r];
        head[r] = i + 1;
      } else {
        head[r] = ph_simpler(g, head[r] - 1, i) + 1;
        next[i] = 0;
      }
      any = 1;
    }
  }
  for (u32 i = 0; i < n && any && !g->conflict; i++) {
    const PhLoc l = g->loc[i];
    if (l.sk == 0 && (l.op != PHC_PLAIN || PN(l.t).k != PH_APP)) {
      continue;
    }
    for (u32 k = 0; k < (l.sk ? l.n : 1) && g->nred < 20000; k++) {
      u32 f = l.sk ? g->arg[l.at + k] : l.x;
      if (l.sk && !(f & PH_APPLIED)) {
        // A subformula of known value simplifies the lambda term.
        u32 v = ph_find(g, f);
        if (v < 2 && f > 1) {
          changed |= ph_merge(g, i, ph_reduct(g, i, k, v));
        }
        continue;
      }
      f = PH_ARG(f);
      for (u32 q = head[ph_find(g, f)]; q != 0; q = next[q - 1]) {
        if (q - 1 != f) {
          changed |= ph_merge(g, i, ph_reduct(g, i, k, q - 1));
        }
      }
    }
  }
  return changed;
}

static int ph_logic_pass(Ph *g) {
  int changed = 0;
  for (u32 i = 0; i < g->nloc && !g->conflict; i++) {
    PhLoc l = g->loc[i];
    if (l.op == PHC_PLAIN) {
      continue;
    }
    u32 v = ph_find(g, i);
    u32 x = ph_find(g, l.x);
    u32 y = ph_find(g, l.y);
    switch (l.op) {
      case PHC_NOT: {
        if (x < 2) {
          changed |= ph_merge(g, i, 1 - x);
        } else if (v < 2) {
          changed |= ph_merge(g, l.x, 1 - v);
        } else {
          g->conflict |= v == x;
        }
        break;
      }
      case PHC_AND: {
        if (v == 0) {
          changed |= ph_merge(g, l.x, 0) | ph_merge(g, l.y, 0);
        } else if (x == 1 || y == 1) {
          changed |= ph_merge(g, i, 1);
        } else if (x == 0 || x == y) {
          changed |= ph_merge(g, i, l.y);
        } else if (y == 0) {
          changed |= ph_merge(g, i, l.x);
        }
        break;
      }
      case PHC_EQ: {
        if (x == y) {
          changed |= ph_merge(g, i, 0);
        } else if (v == 0) {
          changed |= ph_merge(g, l.x, l.y);
        } else if (PN(g->loc[l.x].t).ty == g_th_o) {
          if (x < 2 && y < 2) {
            changed |= ph_merge(g, i, 1);
          } else if (x == 0 || y == 0) {
            changed |= ph_merge(g, i, x == 0 ? l.y : l.x);
          } else if (v == 1 || x == 1 || y == 1) {
            // One of the three is false: the others are opposite.
            u32 a = v == 1 ? l.x : i;
            u32 b = v == 1 ? l.y : x == 1 ? l.y : l.x;
            changed |= ph_merge(g, a, ph_place(g, ph_not(g, g->loc[b].t)));
          }
        }
        break;
      }
      default: {
        for (u32 k = 0; k < l.n; k += 2) {
          u32 a = g->arg[l.at + k], b = g->arg[l.at + k + 1];
          if (v == 0) {
            changed |= ph_merge(g, a, b);
          } else if (ph_find(g, a) == ph_find(g, b)) {
            changed |= ph_merge(g, i, 0);
          }
        }
        break;
      }
    }
  }
  return changed;
}

static int ph_close(Ph *g) {
  int changed = 1;
  while (changed && !g->conflict) {
    ph_spend(g, 8 * (u64)g->nloc);
    changed = ph_logic_pass(g);
    changed |= !g->conflict && ph_congruence(g);
    if (!changed && !g->conflict) {
      changed = ph_reduce(g);
    }
  }
  return g->conflict;
}

// An undecided formula to split on, or 0.
static u32 ph_pick(Ph *g) {
  u32 arg = 0;
  for (u32 i = 2; i < g->nloc; i++) {
    const PhLoc *l = &g->loc[i];
    u32          v = ph_find(g, i);
    if (v < 2 && (l->op == PHC_AND || (l->op == PHC_EQ && PN(g->loc[l->x].t).ty == g_th_o)) &&
        ph_find(g, l->x) > 1 && ph_find(g, l->y) > 1) {
      return l->x;
    }
    if (arg == 0 && v > 1 && l->as_arg && PN(l->t).ty == g_th_o) {
      arg = i;
    }
  }
  return arg;
}

// 1 when the merged facts are contradictory.
static int ph_refute(Ph *g, int depth) {
  if (ph_close(g)) {
    return 1;
  }
  u32 s = ph_pick(g);
  if (s == 0 || depth == 200 || ++g->splits > g->max_splits) {
    return 0;
  }
  u32  n    = g->nloc;
  u32 *root = (u32 *)malloc(n * sizeof(u32));
  if (root == NULL) {
    ph_fail("out of memory");
  }
  memcpy(root, g->root, n * sizeof(u32));
  int r = 1;
  for (u32 v = 0; v < 2 && r; v++) {
    memcpy(g->root, root, n * sizeof(u32));
    for (u32 i = n; i < g->nloc; i++) {
      g->root[i] = i;
    }
    g->conflict = 0;
    ph_merge(g, s, v);
    r = ph_refute(g, depth + 1);
  }
  free(root);
  return r;
}

static void ph_fact(Ph *g, u32 t) {
  g->fact = (u32 *)ph_grow(g->fact, &g->fact_cap, g->nfact, sizeof(u32));
  g->fact[g->nfact++] = t;
}

static u32 ph_implies(Ph *g, u32 a, u32 b) {
  return ph_not(g, ph_and(g, a, ph_not(g, b)));
}

// Variables of a step stand for constants, the same ones in every step:
// number i of one of these ranges, which have PH_PARENTS blocks of PH_BLOCK.
enum { PH_BLOCK = 256, PH_PARENTS = 4096, PHV_CONCLUSION = 0, PHV_FREE = PH_BLOCK * PH_PARENTS,
       PHV_WITNESS = 2 * PHV_FREE, PHV_EXT = 3 * PHV_FREE };

typedef struct {
  const ThTy *ty;
  u32         i, tm;
} PhFixed;

static PhFixed *g_ph_fixed;
static u32      g_ph_nfixed, g_ph_fixed_cap;
static u32     *g_ph_fixed_tab;
static u32      g_ph_fixed_tab_cap;

static u32 ph_fixed(Ph *g, u32 i, const ThTy *ty) {
  if (2 * g_ph_nfixed >= g_ph_fixed_tab_cap) {
    g_ph_fixed_tab_cap = g_ph_fixed_tab_cap ? 2 * g_ph_fixed_tab_cap : 1024;
    free(g_ph_fixed_tab);
    g_ph_fixed_tab = (u32 *)calloc(g_ph_fixed_tab_cap, sizeof(u32));
    for (u32 k = 0; k < g_ph_nfixed; k++) {
      u32 p = ph_hash(g_ph_fixed[k].i, (u64)g_ph_fixed[k].ty->id, 3) & (g_ph_fixed_tab_cap - 1);
      while (g_ph_fixed_tab[p] != 0) {
        p = (p + 1) & (g_ph_fixed_tab_cap - 1);
      }
      g_ph_fixed_tab[p] = k + 1;
    }
  }
  u32 p = ph_hash(i, (u64)ty->id, 3) & (g_ph_fixed_tab_cap - 1);
  for (; g_ph_fixed_tab[p] != 0; p = (p + 1) & (g_ph_fixed_tab_cap - 1)) {
    const PhFixed *f = &g_ph_fixed[g_ph_fixed_tab[p] - 1];
    if (f->i == i && f->ty == ty) {
      return f->tm;
    }
  }
  g_ph_fixed = (PhFixed *)ph_grow(g_ph_fixed, &g_ph_fixed_cap, g_ph_nfixed, sizeof(PhFixed));
  u32 tm = ph_const(g, PHC_PLAIN, ty);
  g_ph_fixed[g_ph_nfixed] = (PhFixed){ty, i, tm};
  g_ph_fixed_tab[p] = ++g_ph_nfixed;
  return tm;
}

// Lambda terms among the arguments may be equal without a common shape: for
// pairs of them, new constants es with (a es = b es) => (a = b), and the
// quantified formulas at those constants. 1 when there was something to add.
static int ph_extend(Ph *g, int round) {
  u32 n = g->nloc, np = 0;
  u32 was = g->nfact;
  static u32 pair[PH_EXT_PAIRS][2];
  for (u32 i = 2; i < n; i++) {
    for (u32 j = 2; j < n && np < PH_EXT_PAIRS; j++) {
      const PhLoc *a = &g->loc[i], *b = &g->loc[j];
      if (i != j && a->sk != 0 && a->as_arg && b->as_arg && (b->sk == 0 || i < j) &&
          PN(a->t).ty == PN(b->t).ty) {
        pair[np][0]   = a->t;
        pair[np++][1] = b->t;
      }
    }
  }
  u32 used[4 * PH_EXT_PAIRS];
  u32 nused = 0;
  for (u32 k = 0; k < np; k++) {
    u32 a = pair[k][0], b = pair[k][1];
    for (u32 d = 0; PN(a).ty->fun; d++) {
      u32 e = ph_fixed(g, PHV_EXT + (u32)round * 100000 + 64 * k + d, PN(a).ty->dom);
      a = ph_app(g, a, e);
      b = ph_app(g, b, e);
      if (nused == 4 * PH_EXT_PAIRS || d == 63) {
        return 0;
      }
      used[nused++] = e;
    }
    ph_fact(g, ph_implies(g, ph_eq(g, a, b), ph_eq(g, pair[k][0], pair[k][1])));
  }
  for (u32 k = was; k < g->nfact; k++) {
    ph_place(g, g->fact[k]);
  }
  for (u32 i = 0; i < g->nloc && g->nfact - was < 20000; i++) {
    if (g->loc[i].op != PHC_PI) {
      continue;
    }
    u32 q = g->loc[i].t, p = PN(q).b;
    for (u32 k = 0; k < nused; k++) {
      if (PN(used[k]).ty == PN(p).ty->dom) {
        u32 f = ph_implies(g, q, ph_app(g, p, used[k]));
        ph_fact(g, f);
        ph_place(g, f);
      }
    }
  }
  return g->nfact > was;
}

// Are the facts contradictory?
static int ph_entails(Ph *g) {
  g->nloc = g->narg = g->nred = g->splits = 0;
  if (g->red_tab_cap) {
    memset(g->red_tab, 0, g->red_tab_cap * sizeof(u32));
  }
  int r = 0;
  ph_place(g, g->tru);
  ph_place(g, g->fls);
  for (int round = 0; round < 3 && !r; round++) {
    if (round > 0 && !ph_extend(g, round)) {
      break;
    }
    for (u32 i = 0; i < g->nfact; i++) {
      ph_place(g, g->fact[i]);
    }
    for (u32 i = 0; i < g->nloc; i++) {
      g->root[i] = i;
    }
    g->conflict = 0;
    g->every    = round > 0;
    for (u32 i = 0; i < g->nfact; i++) {
      ph_merge(g, ph_place(g, g->fact[i]), 0);
    }
    r = ph_refute(g, 0);
  }
  for (u32 i = 0; i < g->nloc; i++) {
    g->where[g->loc[i].t] = 0;
  }
  return r;
}

// ---- the proof's records --------------------------------------------

enum { PHR_FORMULA, PHR_CONJECTURE, PHR_COMPONENT };

typedef struct {
  const char *name;
  const ThTm *f;
  u32         form;    // the formula
  u32         open;    // \Xs. body for its leading universal variables Xs
  ThVar     **var;
  u32         nvar;
  u32         head;    // PHR_COMPONENT: the name, open and var those of its clause
  u8          kind;
} PhRec;

typedef struct {
  Ph       *g;
  ThParser  ps;
  PhRec    *rec;
  u32       nrec, rec_cap;
  I10StrMap names;
  I10StrMap problem;  // names of the problem's records
  int       nproblem;
  int       done;     // $false was derived
} PhProof;

static int ph_is_atom(const ThParser *ps, const char *s) {
  return ps->tok == THT_ATOM && strcmp(ps->text, s) == 0;
}

static void ph_word(ThParser *ps, const char *s) {
  if (!ph_is_atom(ps, s)) {
    ph_fail("unexpected annotation");
  }
  th_lex(ps);
}

// The leading universal variables of f, and the rest.
static const ThTm *ph_strip(const ThTm *f, ThVar ***var, u32 *n) {
  const ThTm *b = f;
  *n = 0;
  for (; b->k == THK_ALL; b = b->a) {
    ++*n;
  }
  *var = (ThVar **)i10_alloc((*n + 1) * sizeof(ThVar *));
  *n   = 0;
  for (b = f; b->k == THK_ALL; b = b->a) {
    (*var)[(*n)++] = b->v;
  }
  return b;
}

static u32 ph_abstract(Ph *g, const ThTm *body, ThVar **var, u32 n) {
  for (u32 i = 0; i < n; i++) {
    ph_push(g, var[i], 0);
    g->depth++;
  }
  u32 t = ph_of(g, body);
  g->nscope = g->depth = 0;
  for (u32 i = n; i > 0; i--) {
    t = ph_lam(g, var[i - 1]->ty, t);
  }
  return t;
}

static ThTm *ph_thf(ThParser *ps) {
  if (ps->tok != THT_DOLLAR || strcmp(ps->text, "$thf") != 0) {
    ph_fail("expected $thf");
  }
  th_lex(ps);
  th_expect(ps, THT_LP, "'('");
  ThTm *t = th_apply(th_p_logic(ps), NULL, 0);
  th_expect(ps, THT_RP, "')'");
  return t;
}

static PhRec *ph_parent(PhProof *P, ThParser *ps) {
  if (ps->tok != THT_ATOM) {
    ph_fail("expected a parent");
  }
  int at = *i10_sm_slot(&P->names, ps->text);
  if (at == 0) {
    ph_fail("unknown parent");
  }
  th_lex(ps);
  return &P->rec[at - 1];
}

// parent:[bind(X,$thf(t)),...] as an instance of r's open formula. Variables
// without a term stand for any value.
static u32 ph_parent_instance(PhProof *P, ThParser *ps, const PhRec *r, u32 number) {
  Ph  *g = P->g;
  if (number >= PH_PARENTS || r->nvar > PH_BLOCK) {
    ph_fail("too many variables");
  }
  u32 *to = (u32 *)i10_alloc((r->nvar + 1) * sizeof(u32));
  memset(to, 0, (r->nvar + 1) * sizeof(u32));
  if (ps->tok == THT_COLON) {
    th_lex(ps);
    th_expect(ps, THT_LB, "'['");
    for (;;) {
      ph_word(ps, "bind");
      th_expect(ps, THT_LP, "'('");
      u32 i = 0;
      while (i < r->nvar && (ps->tok != THT_VAR || strcmp(r->var[i]->name, ps->text) != 0)) {
        i++;
      }
      if (i == r->nvar || to[i] != 0) {
        ph_fail("term for a variable that the parent lacks");
      }
      th_lex(ps);
      th_expect(ps, THT_COMMA, "','");
      to[i] = ph_of(g, ph_thf(ps));
      th_expect(ps, THT_RP, "')'");
      if (ps->tok != THT_COMMA) {
        break;
      }
      th_lex(ps);
    }
    th_expect(ps, THT_RB, "']'");
  }
  u32 t = r->open;
  for (u32 i = 0; i < r->nvar; i++) {
    t = ph_app(g, t, to[i] != 0 ? to[i] : ph_fixed(g, PHV_FREE + PH_BLOCK * number + i, r->var[i]->ty));
  }
  return t;
}

// The constant applied to exactly these variables, or NULL.
static ThConst *ph_defined(const ThTm *t, ThVar **var, u32 n) {
  for (; n > 0; n--, t = t->a) {
    if (t->k != THK_APP || t->b->k != THK_VAR || t->b->v != var[n - 1]) {
      return NULL;
    }
  }
  return t->k == THK_CONST && t->c->description_domain == NULL ? t->c : NULL;
}

// The axiom of a new symbol, or an instance of the axiom of choice.
static void ph_introduced(PhProof *P, PhRec *r) {
  Ph         *g = P->g;
  ThVar     **var;
  u32         n;
  const ThTm *b = ph_strip(r->f, &var, &n);
  ThParser   *ps = &P->ps;
  th_expect(ps, THT_LP, "'('");
  if (ph_is_atom(ps, "axiom_of_choice")) {
    // ! [P: t > $o, X: t] : ((P @ X) => (P @ (@+ [Y: t] : (P @ Y))))
    if (n != 2 || var[0]->ty != ph_fun(g, var[1]->ty, g_th_o)) {
      ph_fail("not the axiom of choice");
    }
    u32 p  = ph_fixed(g, PHV_CONCLUSION, var[0]->ty);
    u32 x  = ph_fixed(g, PHV_CONCLUSION + 1, var[1]->ty);
    u32 ch = ph_logic(g, PHC_CHOICE, ph_fun(g, var[0]->ty, var[1]->ty));
    r->form = ph_of(g, r->f);
    r->open = ph_abstract(g, b, var, n);
    r->var  = var;
    r->nvar = n;
    if (ph_app(g, ph_app(g, r->open, p), x) != ph_implies(g, ph_app(g, p, x), ph_app(g, p, ph_app(g, ch, p)))) {
      ph_fail("not the axiom of choice");
    }
    return;
  }
  ThConst *c = NULL;
  if (b->k == THK_EQ) {
    c = ph_defined(b->a, var, n);
  } else if (b->k == THK_BIN && b->op == THC_IMP && b->a->k == THK_EX) {
    // The witness is the first new constant of the conclusion.
    ThParser look = *ps;
    ph_word(&look, "definition");
    th_expect(&look, THT_COMMA, "','");
    th_expect(&look, THT_LB, "'['");
    ph_word(&look, "new_symbols");
    th_expect(&look, THT_LP, "'('");
    ph_word(&look, "skolem");
    th_expect(&look, THT_COMMA, "','");
    th_expect(&look, THT_LB, "'['");
    int *slot = look.tok == THT_ATOM ? i10_sm_slot(&g_th_constmap, look.text) : NULL;
    c = slot != NULL && *slot != 0 ? (ThConst *)g_th_consts.v[*slot - 1] : NULL;
  }
  if (c == NULL || ph_sym(c)->defined) {
    ph_fail("no new symbol to introduce");
  }
  if (b->k == THK_EQ) {
    // The defining side must not hold the symbol.
    for (u32 i = 0; i < n; i++) {
      ph_push(g, var[i], 0);
      g->depth++;
    }
    ph_of(g, b->b);
    g->nscope = g->depth = 0;
    if (n == 0 && c->ty == g_th_o) {
      r->kind = PHR_COMPONENT;
      const ThTm *q = ph_strip(b->b, &r->var, &r->nvar);
      r->open = ph_abstract(g, q, r->var, r->nvar);
    }
    g_ph_new = c->id;
    r->form  = ph_of(g, r->f);
    if (r->kind == PHR_COMPONENT) {
      r->head = ph_symbol(g, c);
    } else {
      r->open = ph_abstract(g, b, var, n);
      r->var  = var;
      r->nvar = n;
    }
  } else {
    for (u32 i = 0; i < n; i++) {
      ph_push(g, var[i], ph_fixed(g, PHV_CONCLUSION + i, var[i]->ty));
    }
    u32 p = ph_of_bound(g, b->a, 0);
    g_ph_new = c->id;
    u32 q = ph_of(g, b->b);
    u32 w = ph_symbol(g, c);
    for (u32 i = 0; i < n; i++) {
      w = ph_app(g, w, ph_fixed(g, PHV_CONCLUSION + i, var[i]->ty));
    }
    g->nscope = 0;
    if (PN(w).ty != b->a->v->ty || q != ph_app(g, p, w)) {
      ph_fail("not a witness axiom");
    }
    r->form = ph_of(g, r->f);
    r->open = ph_abstract(g, b, var, n);
    r->var  = var;
    r->nvar = n;
  }
  g_ph_new = -1;
  ph_sym(c)->defined = 1;
}

// t with the constant c replaced by the closed term d.
static u32 ph_replace(Ph *g, u32 t, u32 c, u32 d) {
  if (t == c) {
    return d;
  }
  u32 a, b;
  u8  op = ph_operands(g, t, &a, &b);
  if (op != 0) {
    a = ph_replace(g, a, c, d);
    b = ph_replace(g, b, c, d);
    return op == PHC_AND ? ph_and(g, a, b) : ph_eq(g, a, b);
  }
  if (PN(t).k == PH_APP) {
    u32 f = ph_replace(g, PN(t).a, c, d);
    u32 x = ph_replace(g, PN(t).b, c, d);
    return f == PN(t).a && x == PN(t).b ? t : ph_app(g, f, x);
  }
  if (PN(t).k == PH_LAM) {
    u32 b = ph_replace(g, PN(t).a, c, d);
    return b == PN(t).a ? t : ph_lam(g, PN(t).ty->dom, b);
  }
  return t;
}

static int ph_occurs(const Ph *g, u32 t, u32 c) {
  for (;;) {
    if (t == c) {
      return 1;
    }
    const PhNode *n = &g->node[t];
    if (n->k == PH_APP) {
      if (ph_occurs(g, n->b, c)) {
        return 1;
      }
    } else if (n->k != PH_LAM) {
      return 0;
    }
    t = n->a;
  }
}

// f as c = d for a constant c of `in` that the formula `out` lacks: c .. = t
// with distinct variables as arguments, and only those in t.
static int ph_definition(Ph *g, u32 f, u32 in, u32 out, u32 *c, u32 *d) {
  const ThTy *dom[64];
  u32 m = 0;
  while (PN(f).k == PH_APP && ph_kind(g, PN(f).a) == PHC_PI && m < 64) {
    u32 p = PN(f).b;
    dom[m++] = PN(p).ty->dom;
    f = PN(p).k == PH_LAM ? PN(p).a
                          : ph_app(g, ph_shift(g, p, 1, 0), ph_node(g, PH_BV, 0, 0, PN(p).ty->dom));
  }
  u32 side[2];
  int neg = PN(f).k == PH_APP && PN(f).a == g->neg;
  if (neg) {
    f = PN(f).b;
  }
  if (ph_operands(g, f, &side[0], &side[1]) != PHC_EQ || PN(side[0]).ty != g_th_o) {
    if (neg || ph_operands(g, f, &side[0], &side[1]) != PHC_EQ) {
      // A definition with a truth value as its right side.
      side[0] = f;
      side[1] = g->tru;
    }
  }
  for (int i = 0; i < 2; i++) {
    u32 l = side[i], r = neg ? ph_not(g, side[1 - i]) : side[1 - i];
    u32 at[64], n = 0;
    for (; PN(l).k == PH_APP && n < 64; l = PN(l).a) {
      at[n++] = PN(l).b;
    }
    if (PN(l).k != PH_CONST || ph_kind(g, l) != PHC_PLAIN || ph_occurs(g, r, l) || !ph_occurs(g, in, l) ||
        ph_occurs(g, out, l)) {
      continue;
    }
    int ok = 1;
    for (u32 j = 0; j < n && ok; j++) {
      ok = PN(at[j]).k == PH_BV;
      for (u32 k = 0; k < j && ok; k++) {
        ok = at[j] != at[k];
      }
    }
    if (!ok) {
      continue;
    }
    // \x1 .. xm. r at the variables of the arguments, \y1 .. yn. around it.
    u32 t = r;
    for (u32 j = 0; j < m; j++) {
      t = ph_lam(g, (ThTy *)dom[m - 1 - j], t);
    }
    for (u32 j = 0; j < m; j++) {
      u32 x = 0;
      for (u32 k = 0; k < n; k++) {
        if (PN(at[k]).a == m - 1 - j) {
          x = ph_node(g, PH_BV, k, 0, dom[j]);
        }
      }
      if (x == 0) {
        if (ph_has_bv(g, r, m - 1 - j)) {
          ok = 0;
          break;
        }
        x = ph_fixed(g, PHV_FREE, dom[j]);
      }
      t = ph_app(g, t, x);
    }
    for (u32 k = 0; k < n && ok; k++) {
      t = ph_lam(g, (ThTy *)PN(at[k]).ty, t);
    }
    if (ok && PN(t).loose == 0) {
      *c = l;
      *d = t;
      return 1;
    }
  }
  return 0;
}

// Adds the literals of the propositional clause t.
static int ph_literals(const ThTm *t, Cdcl *s, u32 *var, u32 *nv, u32 *lits, u32 *n) {
  while (t->k == THK_ALL) {
    t = t->a;
  }
  if (t->k == THK_BIN && t->op == THC_OR) {
    return ph_literals(t->a, s, var, nv, lits, n) && ph_literals(t->b, s, var, nv, lits, n);
  }
  int neg = t->k == THK_NOT;
  t = neg ? t->a : t;
  if (t->k != THK_CONST || t->c->ty != g_th_o || t->c->description_domain != NULL || *n == 1024) {
    return 0;
  }
  if (var[t->c->id] == 0) {
    cdcl_new_var(s);
    var[t->c->id] = ++*nv;
  }
  lits[(*n)++] = cdcl_lit(var[t->c->id] - 1, neg);
  return 1;
}

// The propositional clauses of the parents have no model.
static int ph_no_model(PhProof *P, ThParser *ps) {
  Cdcl *s = cdcl_new();
  u32  *var = (u32 *)i10_alloc((size_t)g_th_consts.n * sizeof(u32));
  memset(var, 0, (size_t)g_th_consts.n * sizeof(u32));
  u32 nv = 0;
  int ok = 1;
  while (ok) {
    const PhRec *r = ph_parent(P, ps);
    u32          lits[1024];
    u32          n = 0;
    ok = r->kind == PHR_FORMULA && ph_literals(r->f, s, var, &nv, lits, &n);
    if (ok) {
      cdcl_add_clause(s, lits, n);
    }
    if (ps->tok != THT_COMMA) {
      break;
    }
    th_lex(ps);
  }
  ok = ok && !s->oom && (!s->ok || cdcl_solve(s, NULL, 0, 20000000u) == 0);
  cdcl_free(s);
  return ok;
}

static void ph_inference(PhProof *P, PhRec *r) {
  Ph       *g  = P->g;
  ThParser *ps = &P->ps;
  th_expect(ps, THT_LP, "'('");
  if (ps->tok != THT_ATOM) {
    ph_fail("expected a rule");
  }
  const char *rule = ps->text;
  int negated = strcmp(rule, "negated_conjecture") == 0;
  int unfold  = strcmp(rule, "ho_unfold") == 0;
  int split   = strcmp(rule, "ho_split") == 0;
  if (!negated && strncmp(rule, "ho_", 3) != 0) {
    ph_fail("unknown rule");
  }
  th_lex(ps);
  th_expect(ps, THT_COMMA, "','");
  th_expect(ps, THT_LB, "'['");
  // The conclusion's variables are constants from here on.
  const ThTm *b = ph_strip(r->f, &r->var, &r->nvar);
  if (r->nvar >= PHV_FREE) {
    ph_fail("too many variables");
  }
  r->form = ph_of(g, r->f);
  r->open = ph_abstract(g, b, r->var, r->nvar);
  g_th_scope.n = 0;
  u32 goal = r->open;
  for (u32 i = 0; i < r->nvar; i++) {
    u32 c = ph_fixed(g, PHV_CONCLUSION + i, r->var[i]->ty);
    ph_push(g, r->var[i], c);
    i10_push(&g_th_scope, r->var[i]);
    goal = ph_app(g, goal, c);
  }
  g->nfact = 0;
  ph_fact(g, ph_not(g, goal));
  while (ps->tok == THT_ATOM) {
    if (ph_is_atom(ps, "status")) {
      th_lex(ps);
      th_expect(ps, THT_LP, "'('");
      ph_word(ps, negated ? "cth" : "thm");
      th_expect(ps, THT_RP, "')'");
    } else {
      ph_word(ps, "instance");
      th_expect(ps, THT_LP, "'('");
      u32 p = ph_of(g, ph_thf(ps));
      th_expect(ps, THT_COMMA, "','");
      u32 t = ph_of(g, ph_thf(ps));
      th_expect(ps, THT_RP, "')'");
      if (!PN(p).ty->fun || PN(p).ty->cod != g_th_o) {
        ph_fail("instance of no predicate");
      }
      ph_fact(g, ph_implies(g, ph_all(g, p), ph_app(g, p, t)));
      ph_fact(g, ph_implies(g, ph_app(g, p, t), ph_not(g, ph_all(g, ph_lam(g, PN(p).ty->dom,
                 ph_not(g, ph_app(g, ph_shift(g, p, 1, 0), ph_node(g, PH_BV, 0, 0, PN(p).ty->dom))))))));
    }
    if (ps->tok == THT_COMMA) {
      th_lex(ps);
    }
  }
  th_expect(ps, THT_RB, "']'");
  th_expect(ps, THT_COMMA, "','");
  th_expect(ps, THT_LB, "'['");
  if (strcmp(rule, "ho_no_model") == 0) {
    if (r->form != g->fls || !ph_no_model(P, ps)) {
      ph_fail("the propositional clauses may have a model");
    }
  } else if (negated) {
    const PhRec *q = ph_parent(P, ps);
    if (q->kind != PHR_CONJECTURE || r->form != ph_not(g, q->form)) {
      ph_fail("not the negated conjecture");
    }
  } else if (unfold) {
    const PhRec *q = ph_parent(P, ps);
    u32 have = q->form;
    u32 want = r->form;
    if (q->kind == PHR_CONJECTURE) {
      ph_fail("the conjecture as a premise");
    }
    ThParser defs = *ps;
    int again = 1;
    for (int round = 0; again && have != want && round < 64; round++) {
      again = 0;
      *ps = defs;
      while (ps->tok == THT_COMMA) {
        th_lex(ps);
        const PhRec *e = ph_parent(P, ps);
        u32 c, d;
        if (e->kind == PHR_CONJECTURE) {
          ph_fail("the conjecture as a premise");
        }
        ph_spend(g, 1000);
        if (ph_definition(g, e->form, have, want, &c, &d)) {
          have  = ph_replace(g, have, c, d);
          again = 1;
        }
      }
    }
    while (ps->tok == THT_COMMA) {
      th_lex(ps);
      ph_parent(P, ps);
    }
    if (have != want) {
      ph_fail("the unfolded formula differs");
    }
  } else {
    ThParser start = *ps;
    if (split) {
      // Wk_i stands for the variable number i of the k-th component.
      u32 k = 0;
      for (;;) {
        const PhRec *q = ph_parent(P, ps);
        if (q->kind == PHR_COMPONENT) {
          if (q->nvar > PH_BLOCK || k >= PH_PARENTS) {
            ph_fail("too many witnesses");
          }
          for (u32 i = 0; i < q->nvar; i++) {
            const char *x = q->var[i]->name;
            ThVar      *w = th_var_new(i10_fmt("W%u_%s", k, *x == 'X' ? x + 1 : x), q->var[i]->ty);
            ph_push(g, w, ph_fixed(g, PHV_WITNESS + PH_BLOCK * k + i, w->ty));
            i10_push(&g_th_scope, w);
          }
          k++;
        }
        if (ps->tok == THT_COLON) {
          th_lex(ps);
          th_skip_balanced(ps);
        }
        if (ps->tok != THT_COMMA) {
          break;
        }
        th_lex(ps);
      }
      *ps = start;
    }
    u32 k = 0;
    for (u32 number = 0; ps->tok != THT_RB; number++) {
      const PhRec *q = ph_parent(P, ps);
      if (q->kind == PHR_CONJECTURE) {
        ph_fail("the conjecture as a premise");
      }
      if (q->kind != PHR_COMPONENT) {
        ph_fact(g, ps->tok == THT_COLON ? ph_parent_instance(P, ps, q, number) : q->form);
      } else {
        ph_fact(g, q->form);
        if (split) {
          // Without the component its clause fails at the witnesses.
          u32 t = q->open;
          for (u32 i = 0; i < q->nvar; i++) {
            t = ph_app(g, t, ph_fixed(g, PHV_WITNESS + PH_BLOCK * k + i, q->var[i]->ty));
          }
          k++;
          ph_fact(g, ph_implies(g, t, q->head));
        } else {
          ph_fact(g, ph_implies(g, q->head, ph_parent_instance(P, ps, q, number)));
        }
      }
      if (ps->tok == THT_COMMA) {
        th_lex(ps);
      }
    }
    if (!ph_entails(g)) {
      ph_fail(i10_fmt("cannot derive %s", r->name));
    }
  }
  g->nscope = 0;
  g_th_scope.n = 0;
  th_expect(ps, THT_RB, "']'");
  P->done |= r->form == g->fls;
}

// The problem's name for the record q, that of its source for a type instance.
static const char *ph_cited(const ThRec *q) {
  return q->origin != NULL ? q->origin : q->tag;
}

// The type instances of a polymorphic problem, built here from the problem
// alone, and the names a proof uses for their symbols and sorts.
static void ph_instances(void) {
  th_monomorphize();
  for (int i = 0; i < g_th_consts.n; i++) {
    int *slot = i10_sm_slot(&g_th_constmap, ((const ThConst *)g_th_consts.v[i])->name);
    if (*slot == 0) {
      *slot = i + 1;
    }
  }
  for (int i = 0; i < g_th_tys.n; i++) {
    const ThTy *ty = (const ThTy *)g_th_tys.v[i];
    if (ty->ctor != NULL && !ty->open) {
      *i10_sm_slot(&g_th_tymap, i10_fmt("b:%s", ty->name)) = i + 1;
    }
  }
}

static void ph_leaf(PhProof *P, PhRec *r, const char *role) {
  Ph       *g  = P->g;
  ThParser *ps = &P->ps;
  th_expect(ps, THT_LP, "'('");
  if (ps->tok != THT_ATOM) {
    ph_fail("expected a file name");
  }
  th_lex(ps);
  th_expect(ps, THT_COMMA, "','");
  int conjecture = strcmp(role, "conjecture") == 0;
  int at = *i10_sm_slot(&P->problem, ps->text);
  r->form = ph_of(g, r->f);
  r->open = r->form;
  r->kind = conjecture ? PHR_CONJECTURE : PHR_FORMULA;
  int ok = 0, instance = 0;
  for (int i = at - 1; at != 0 && i < P->nproblem && !ok; i++) {
    const ThRec *q = (const ThRec *)g_th_recs.v[i];
    instance = q->origin != NULL;
    if (strcmp(ph_cited(q), ps->text) == 0 && q->conj == conjecture &&
        (strcmp(q->role, "conjecture") == 0) == conjecture) {
      ok = ph_of(g, q->f) == r->form;
    }
  }
  if (!ok) {
    ph_fail(i10_fmt("%s is not that formula of the problem", r->name));
  }
  th_lex(ps);
  th_expect(ps, THT_RP, "')'");
  if (instance) {
    th_expect(ps, THT_COMMA, "','");
    th_expect(ps, THT_LB, "'['");
    ph_word(ps, "type_instantiation");
    th_expect(ps, THT_RB, "']'");
  }
}

static void ph_record(PhProof *P) {
  ThParser *ps = &P->ps;
  ph_word(ps, "thf");
  th_expect(ps, THT_LP, "'('");
  if (ps->tok != THT_ATOM) {
    ph_fail("expected a record name");
  }
  const char *name = ps->text;
  th_lex(ps);
  th_expect(ps, THT_COMMA, "','");
  if (ps->tok != THT_ATOM) {
    ph_fail("expected a role");
  }
  const char *role = ps->text;
  th_lex(ps);
  th_expect(ps, THT_COMMA, "','");
  if (strcmp(role, "type") == 0) {
    th_p_typing(ps, NULL);
    th_expect(ps, THT_RP, "')'");
    th_expect(ps, THT_DOT, "'.'");
    return;
  }
  int *slot = i10_sm_slot(&P->names, name);
  if (*slot != 0) {
    ph_fail("two records of one name");
  }
  g_th_scope.n = 0;
  PhRec r = {.name = name, .f = th_apply(th_p_logic(ps), NULL, 0)};
  th_need_o(r.f);
  th_expect(ps, THT_COMMA, "','");
  if (ph_is_atom(ps, "file")) {
    th_lex(ps);
    ph_leaf(P, &r, role);
  } else if (ph_is_atom(ps, "introduced")) {
    th_lex(ps);
    ph_introduced(P, &r);
    th_skip_balanced(ps);
    while (ps->tok == THT_COMMA) {
      th_lex(ps);
      th_skip_balanced(ps);
    }
    th_expect(ps, THT_RP, "')'");
  } else {
    ph_word(ps, "inference");
    ph_inference(P, &r);
    th_expect(ps, THT_RP, "')'");
  }
  th_expect(ps, THT_RP, "')'");
  th_expect(ps, THT_DOT, "'.'");
  P->rec = (PhRec *)ph_grow(P->rec, &P->rec_cap, P->nrec, sizeof(PhRec));
  P->rec[P->nrec++] = r;
  *i10_sm_slot(&P->names, name) = (int)P->nrec;
}

static Ph *ph_new(void) {
  Ph *g = (Ph *)calloc(1, sizeof *g);
  g->memo = (PhMemo *)calloc(PH_CACHE, sizeof(PhMemo));
  g->nnode = 1;
  g->max_splits = PH_SPLITS;
  g->max_nodes  = PH_NODES;
  g->node = (PhNode *)ph_grow(g->node, &g->node_cap, 1, sizeof(PhNode));
  ThTy *oo = ph_fun(g, g_th_o, g_th_o);
  g->tru  = ph_const(g, PHC_TRUE, g_th_o);
  g->fls  = ph_const(g, PHC_FALSE, g_th_o);
  g->neg  = ph_const(g, PHC_NOT, oo);
  g->conj = ph_const(g, PHC_AND, ph_fun(g, g_th_o, oo));
  return g;
}

// 1 when every record of the proof checks against the problem and $false is
// one of them. The process ends after a check: the state is not freed.
static int pc_hol_check(const char *problem, const char *proof) {
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
      fprintf(stderr, "PCDBG thf proof: %s\n", g_i10_msg);
    }
    th_reset();
    return 0;
  }
  thf_read(problem);
  if (g_th_polymorphic) {
    ph_instances();
  }
  static PhProof P;
  P.g = g_ph = ph_new();
  P.nproblem = g_th_recs.n;
  for (int i = 0; i < g_th_recs.n; i++) {
    int *slot = i10_sm_slot(&P.problem, ph_cited((const ThRec *)g_th_recs.v[i]));
    if (*slot == 0) {
      *slot = i + 1;
    }
  }
  g_ph_new  = -1;
  g_ph_nsym = (u32)g_th_consts.n;
  g_ph_sym  = (PhSym *)calloc(g_ph_nsym + 1, sizeof(PhSym));
  for (u32 i = 0; i < g_ph_nsym; i++) {
    g_ph_sym[i].defined = 1;
  }
  g_th_node_limit = 1 << 30;
  P.ps = (ThParser){.p = proof, .line = 1};
  th_lex(&P.ps);
  while (P.ps.tok != THT_EOF) {
    ph_record(&P);
  }
  return P.done;
}

// Checks a proof of the higher-order search against the problem file that its
// formulas cite.
static int pc_hol_proof(const char *proof) {
  const char *file = strstr(proof, ",file('");
  const char *end  = file != NULL ? strchr(file + 7, '\'') : NULL;
  char        path[2048];
  if (end == NULL || end - file >= 1024) {
    return 0;
  }
  file += 7;
  char *text = NULL;
  for (int beside = 1; beside >= 0 && text == NULL; beside--) {
    if (beside && (*file == '/' || pc_proof_dir[0] == '\0')) {
      continue;
    }
    snprintf(path, sizeof path, "%s%s%.*s", beside ? pc_proof_dir : "", beside ? "/" : "",
             (int)(end - file), file);
    size_t n = 0;
    text = tp_read_file(path, &n);
    if (text != NULL && memchr(text, '\0', n) != NULL) {
      return 0;
    }
  }
  return text != NULL && pc_hol_check(tp_preprocess(path, text), proof);
}
