// ===================================================================
// Simply typed lambda terms, hash-consed in beta-eta normal form
// ===================================================================
//
// Every constructor returns a normal term: hol_app reduces a redex and
// simplifies a connective applied to a truth value or to equal sides, and
// hol_lam contracts an eta redex. Bound variables are de Bruijn indices
// (HOL_BV), free variables carry a number and a type (HOL_VAR), and a
// binding of a free variable never holds a loose index.

// Passing a limit ends the work on the term or clause at hand.
static void hol_over(Hol *h, u32 line) {
  h->over = 1;
  h->why  = line;
}

static HolTm hol_app(Hol *h, HolTm f, HolTm x);
static HolTm hol_lam(Hol *h, HolTy dom, HolTm body);
static int   hol_is_op(Hol *h, HolTm op, HolTm t);
static HolTm hol_chain(Hol *h, HolTm op, HolTm a, HolTm x);

static u32 hol_hash(u8 kind, u32 a, u32 b, HolTy ty) {
  u64 x = ((u64)a << 32 | b) * 0x9e3779b97f4a7c15ull;
  x ^= x >> 29;
  x += ((u64)ty << 3 | kind) * 0xbf58476d1ce4e5b9ull;
  x ^= x >> 32;
  x *= 0x94d049bb133111ebull;
  return (u32)(x ^ x >> 31);
}

static HolTy hol_type(Hol *h, HolTy dom, HolTy cod, const char *name) {
  for (u32 i = 1; i < h->ntype; i++) {
    const HolType *t = &h->type[i];
    if (dom != 0 ? t->dom == dom && t->cod == cod : t->dom == 0 && strcmp(t->name, name) == 0) {
      return i;
    }
  }
  if (h->ntype >= h->type_cap) {
    h->type_cap = h->type_cap ? 2 * h->type_cap : 64;
    h->type = (HolType *)realloc(h->type, h->type_cap * sizeof(HolType));
  }
  h->type[h->ntype] = (HolType){dom, cod, name};
  return h->ntype++;
}

static void hol_grow_table(Hol *h) {
  u32  cap = h->tab_cap ? 2 * h->tab_cap : 1u << 16;
  u32 *tab = (u32 *)calloc(cap, sizeof(u32));
  for (u32 i = 1; i < h->nnode; i++) {
    const HolNode *n = &h->node[i];
    u32 p = hol_hash(n->kind, n->a, n->b, n->ty) & (cap - 1);
    while (tab[p] != 0) {
      p = (p + 1) & (cap - 1);
    }
    tab[p] = i;
  }
  free(h->tab);
  h->tab     = tab;
  h->tab_cap = cap;
}

static HolTm hol_node(Hol *h, u8 kind, u32 a, u32 b, HolTy ty) {
  if (2 * h->nnode >= h->tab_cap) {
    hol_grow_table(h);
  }
  u32 p = hol_hash(kind, a, b, ty) & (h->tab_cap - 1);
  while (h->tab[p] != 0) {
    const HolNode *n = &h->node[h->tab[p]];
    if (n->a == a && n->b == b && n->ty == ty && n->kind == kind) {
      return h->tab[p];
    }
    p = (p + 1) & (h->tab_cap - 1);
  }
  if (h->nnode >= h->node_cap) {
    h->over = h->full = 1;
    return h->tru;
  }
  u32     t = h->nnode;
  HolNode n = {.a = a, .b = b, .ty = ty, .head = t, .weight = 1, .kind = kind};
  switch (kind) {
    case HOL_VAR: {
      n.nv = (u16)(a + 1);
      break;
    }
    case HOL_BV: {
      if (a > 250) {
        hol_over(h, __LINE__);
      }
      n.loose = (u8)(a + 1);
      break;
    }
    case HOL_APP: {
      const HolNode *f = &h->node[a];
      const HolNode *x = &h->node[b];
      n.head   = f->head;
      n.nargs  = (u16)(f->nargs + 1);
      n.weight = f->weight + x->weight;
      n.depth  = (u16)((f->depth > x->depth ? f->depth : x->depth) + 1);
      n.nv     = f->nv > x->nv ? f->nv : x->nv;
      n.loose  = f->loose > x->loose ? f->loose : x->loose;
      if (n.nargs >= HOL_MAX_ARGS) {
        hol_over(h, __LINE__);
      }
      break;
    }
    case HOL_LAM: {
      const HolNode *f = &h->node[a];
      n.weight = f->weight + 1;
      n.depth  = (u16)(f->depth + 1);
      n.nv     = f->nv;
      n.loose  = f->loose > 0 ? (u8)(f->loose - 1) : 0;
      break;
    }
    default: {
      break;
    }
  }
  // The walks over terms recurse on them.
  if (n.weight > HOL_MAX_WEIGHT || n.depth > HOL_MAX_DEPTH) {
    hol_over(h, __LINE__);
    return h->tru;
  }
  h->nnode++;
  h->node[t] = n;
  h->tab[p]  = t;
  return t;
}

static u32 hol_sym(Hol *h, const char *name, HolTy ty, u8 kind) {
  if (h->nsym == h->sym_cap) {
    h->sym_cap = h->sym_cap ? 2 * h->sym_cap : 256;
    h->sym     = (HolSym *)realloc(h->sym, h->sym_cap * sizeof(HolSym));
  }
  u32 s = h->nsym++;
  h->sym[s]    = (HolSym){.name = name, .ty = ty, .kind = kind, .prec = s};
  h->sym[s].tm = hol_node(h, HOL_SYM, s, 0, ty);
  return s;
}

static HolTm hol_const(Hol *h, const char *name, HolTy ty, u8 kind) {
  u32 s = hol_sym(h, name, ty, kind);
  return h->sym[s].tm;
}

// The equality, quantifier or choice constant at a type.
static HolTm hol_logical(Hol *h, u8 kind, HolTy at) {
  if (kind == HOLS_EQ && at == h->o) {
    return h->iff;
  }
  HolTy pred = hol_type(h, at, h->o, NULL);
  HolTy dom  = kind == HOLS_EQ ? at : pred;
  for (u32 i = 1; i < h->nsym; i++) {
    if (h->sym[i].kind == kind && h->type[h->sym[i].ty].dom == dom) {
      return h->sym[i].tm;
    }
  }
  HolTy ty   = kind == HOLS_EQ       ? hol_type(h, at, pred, NULL)
               : kind == HOLS_CHOICE ? hol_type(h, pred, at, NULL)
                                     : hol_type(h, pred, h->o, NULL);
  return hol_const(h, NULL, ty, kind);
}

static HolTm hol_var(Hol *h, u32 i, HolTy ty) {
  if (i >= HOL_MAX_VAR) {
    hol_over(h, __LINE__);
    i = 0;
  }
  return hol_node(h, HOL_VAR, i, 0, ty);
}

static HolTm hol_bv(Hol *h, u32 i, HolTy ty) {
  return hol_node(h, HOL_BV, i, 0, ty);
}

static int hol_has_bv(Hol *h, HolTm t, u32 i) {
  while (HN(t).loose > i) {
    switch (HK(t)) {
      case HOL_BV: {
        return HN(t).a == i;
      }
      case HOL_APP: {
        if (hol_has_bv(h, HN(t).b, i)) {
          return 1;
        }
        t = HN(t).a;
        break;
      }
      case HOL_LAM: {
        t = HN(t).a;
        i++;
        break;
      }
      default: {
        return 0;
      }
    }
  }
  return 0;
}

static HolMemo *hol_memo(HolMemo *table, HolTm t, u32 k, u32 x) {
  u64 key = ((u64)t * 0x9e3779b97f4a7c15ull) ^ ((u64)x << 20) ^ k;
  return &table[(key ^ key >> 31) & (HOL_CACHE - 1)];
}

// Adds d to the loose indices from c up.
static HolTm hol_shift(Hol *h, HolTm t, int d, u32 c) {
  if (HN(t).loose <= c || d == 0) {
    return t;
  }
  if (HK(t) == HOL_BV) {
    return hol_bv(h, (u32)((int)HN(t).a + d), HN(t).ty);
  }
  u64      key = (u64)(u32)d << 32 | c;
  HolMemo *m   = hol_memo(h->shift_memo, t, (u32)d * 31 + c, 0);
  if (m->t == t && m->key == key) {
    return m->r;
  }
  HolTm r = HK(t) == HOL_APP
              ? hol_app(h, hol_shift(h, HN(t).a, d, c), hol_shift(h, HN(t).b, d, c))
              : hol_lam(h, h->type[HN(t).ty].dom, hol_shift(h, HN(t).a, d, c + 1));
  // A limit passed on the way leaves r unfinished.
  if (!h->over) {
    *m = (HolMemo){key, t, 0, r};
  }
  return r;
}

// Puts x for the loose index k of t and lowers the indices above it.
static HolTm hol_inst(Hol *h, HolTm t, u32 k, HolTm x) {
  if (HN(t).loose <= k || h->over) {
    return t;
  }
  if (HK(t) == HOL_BV) {
    return HN(t).a == k ? hol_shift(h, x, (int)k, 0) : hol_bv(h, HN(t).a - 1, HN(t).ty);
  }
  if (++h->work > h->work_max) {
    hol_over(h, __LINE__);
    return t;
  }
  HolMemo *m = hol_memo(h->inst_memo, t, k, x);
  if (m->t == t && m->x == x && m->key == k) {
    return m->r;
  }
  HolTm r;
  if (HK(t) == HOL_APP) {
    HolTm f = hol_inst(h, HN(t).a, k, x);
    r = hol_app(h, f, hol_inst(h, HN(t).b, k, x));
  } else {
    r = hol_lam(h, h->type[HN(t).ty].dom, hol_inst(h, HN(t).a, k + 1, x));
  }
  if (!h->over) {
    *m = (HolMemo){k, t, x, r};
  }
  return r;
}

static HolTm hol_not(Hol *h, HolTm a) {
  return hol_app(h, h->neg, a);
}

static int hol_negates(Hol *h, HolTm a, HolTm b) {
  return (HK(a) == HOL_APP && HN(a).a == h->neg && HN(a).b == b) ||
         (HK(b) == HOL_APP && HN(b).a == h->neg && HN(b).b == a);
}

static HolTm hol_app2(Hol *h, HolTm f, HolTm x, HolTm y);

static int hol_is_op(Hol *h, HolTm op, HolTm t) {
  return HK(t) == HOL_APP && HN(t).nargs == 2 && HN(t).head == op;
}

// a op x for a conjunction or disjunction, whose operands stand in a chain
// nested to the right in the order of their numbers, each once: 0 when a may
// go in front as it is. Long chains stay as they are written.
static HolTm hol_chain(Hol *h, HolTm op, HolTm a, HolTm x) {
  if (hol_is_op(h, op, a)) {
    return hol_app2(h, op, HN(HN(a).a).b, hol_app2(h, op, HN(a).b, x));
  }
  u32 n = 0;
  for (HolTm z = x;; z = HN(z).b) {
    int   more = hol_is_op(h, op, z);
    HolTm y    = more ? HN(HN(z).a).b : z;
    if (y == a) {
      return x;
    }
    if (hol_negates(h, a, y)) {
      return HSYM(op).kind == HOLS_AND ? h->fls : h->tru;
    }
    if (!more) {
      break;
    }
    if (++n == HOL_CHAIN) {
      return 0;
    }
  }
  if (n > 0 && HN(HN(x).a).b < a) {
    return hol_app2(h, op, HN(HN(x).a).b, hol_app2(h, op, a, HN(x).b));
  }
  return 0;
}

// The value of a connective or quantifier f applied to x, 0 when it stays.
static HolTm hol_simplify(Hol *h, HolTm f, HolTm x) {
  HolTm head = HN(f).head;
  u8    kind = HSYM(head).kind;
  if (f == head) {
    if (kind == HOLS_NOT) {
      if (x == h->tru || x == h->fls) {
        return x == h->tru ? h->fls : h->tru;
      }
      return HK(x) == HOL_APP && HN(x).a == h->neg ? HN(x).b : 0;
    }
    if ((kind == HOLS_PI || kind == HOLS_SIGMA) && HK(x) == HOL_LAM && !hol_has_bv(h, HN(x).a, 0)) {
      return hol_shift(h, HN(x).a, -1, 0);
    }
    return 0;
  }
  if (HN(f).nargs != 1) {
    return 0;
  }
  HolTm a = HN(f).b;
  switch (kind) {
    case HOLS_AND: {
      if (a == h->fls || x == h->fls || hol_negates(h, a, x)) {
        return h->fls;
      }
      return a == h->tru || a == x ? x : x == h->tru ? a : 0;
    }
    case HOLS_OR: {
      if (a == h->tru || x == h->tru || hol_negates(h, a, x)) {
        return h->tru;
      }
      return a == h->fls || a == x ? x : x == h->fls ? a : 0;
    }
    case HOLS_IMP: {
      if (a == h->fls || x == h->tru || a == x) {
        return h->tru;
      }
      if (x == h->fls) {
        return hol_not(h, a);
      }
      return a == h->tru ? x : hol_app2(h, h->disj, hol_not(h, a), x);
    }
    case HOLS_IFF: {
      if (a == x) {
        return h->tru;
      }
      if (hol_negates(h, a, x)) {
        return h->fls;
      }
      if (a == h->tru || x == h->tru) {
        return a == h->tru ? x : a;
      }
      if (a == h->fls || x == h->fls) {
        return hol_not(h, a == h->fls ? x : a);
      }
      return 0;
    }
    case HOLS_EQ: {
      return a == x ? h->tru : 0;
    }
    default: {
      return 0;
    }
  }
}

static HolTm hol_app(Hol *h, HolTm f, HolTm x) {
  if (h->over) {
    return f;
  }
  if (HK(f) == HOL_LAM) {
    return hol_inst(h, HN(f).a, 0, x);
  }
  HolTm head = HN(f).head;
  if (HK(head) == HOL_SYM && HSYM(head).kind != HOLS_USER) {
    HolTm r = hol_simplify(h, f, x);
    if (r != 0) {
      return r;
    }
    u8 kind = HSYM(head).kind;
    if (HN(f).nargs == 1 && (kind == HOLS_AND || kind == HOLS_OR)) {
      r = hol_chain(h, head, HN(f).b, x);
      if (r != 0) {
        return r;
      }
    }
    if (HN(f).nargs == 1 && x < HN(f).b &&
        (kind == HOLS_IFF || kind == HOLS_EQ ||
         ((kind == HOLS_AND || kind == HOLS_OR) && !hol_is_op(h, head, x)))) {
      HolTm y = HN(f).b;
      f = hol_node(h, HOL_APP, head, x, HN(f).ty);
      x = y;
    }
  }
  return hol_node(h, HOL_APP, f, x, h->type[HN(f).ty].cod);
}

static HolTm hol_app2(Hol *h, HolTm f, HolTm x, HolTm y) {
  return hol_app(h, hol_app(h, f, x), y);
}

static HolTm hol_lam(Hol *h, HolTy dom, HolTm body) {
  if (h->over) {
    return body;
  }
  if (HK(body) == HOL_APP && HK(HN(body).b) == HOL_BV && HN(HN(body).b).a == 0 &&
      !hol_has_bv(h, HN(body).a, 0)) {
    return hol_shift(h, HN(body).a, -1, 0);
  }
  return hol_node(h, HOL_LAM, body, 0, hol_type(h, dom, HN(body).ty, NULL));
}

static HolTm hol_eq(Hol *h, HolTm a, HolTm b) {
  return hol_app2(h, hol_logical(h, HOLS_EQ, HN(a).ty), a, b);
}

// The arguments of an application, first to last.
static u32 hol_args(Hol *h, HolTm t, HolTm *args) {
  u32 n = HN(t).nargs;
  for (u32 i = n; i > 0; i--) {
    args[i - 1] = HN(t).b;
    t = HN(t).a;
  }
  return n;
}

// sub_memo[t] is t's image in the traversal that h->stamp names. Every
// traversal other than hol_sub takes a stamp of its own and leaves a fresh one.
static void hol_restamp(Hol *h) {
  h->stamp = ++h->stamps;
}

// Bindings of free variables. h->stamp names their current state for
// hol_sub, so a result stays valid until the next change.
static void hol_bind(Hol *h, u32 v, HolTm t) {
  h->bind[v] = t;
  h->stamp   = ++h->stamps;
}

static HolTm hol_sub(Hol *h, HolTm t) {
  if (HN(t).nv == 0 || h->over) {
    return t;
  }
  if (HK(t) == HOL_VAR) {
    HolTm b = h->bind[HN(t).a];
    return b != 0 ? hol_sub(h, b) : t;
  }
  if (h->sub_stamp[t] == h->stamp) {
    return h->sub_memo[t];
  }
  if (++h->work > h->work_max) {
    hol_over(h, __LINE__);
    return t;
  }
  u32   stamp = h->stamp;
  HolTm r;
  if (HK(t) == HOL_APP) {
    HolTm f = hol_sub(h, HN(t).a);
    r = hol_app(h, f, hol_sub(h, HN(t).b));
  } else {
    r = hol_lam(h, h->type[HN(t).ty].dom, hol_sub(h, HN(t).a));
  }
  h->sub_stamp[t] = stamp;
  h->sub_memo[t]  = r;
  return r;
}

// One simultaneous replacement of the variables below n.
static HolTm hol_map_in(Hol *h, HolTm t, const HolTm *map, u32 n) {
  if (HN(t).nv == 0 || h->over) {
    return t;
  }
  if (HK(t) == HOL_VAR) {
    return HN(t).a < n && map[HN(t).a] != 0 ? map[HN(t).a] : t;
  }
  if (h->sub_stamp[t] == h->stamp) {
    return h->sub_memo[t];
  }
  HolTm r;
  if (HK(t) == HOL_APP) {
    HolTm f = hol_map_in(h, HN(t).a, map, n);
    r = hol_app(h, f, hol_map_in(h, HN(t).b, map, n));
  } else {
    r = hol_lam(h, h->type[HN(t).ty].dom, hol_map_in(h, HN(t).a, map, n));
  }
  h->sub_stamp[t] = h->stamp;
  h->sub_memo[t]  = r;
  return r;
}

// Adds off to every free variable's number.
static HolTm hol_offset_in(Hol *h, HolTm t, u32 off) {
  if (HN(t).nv == 0 || h->over) {
    return t;
  }
  if (HK(t) == HOL_VAR) {
    return hol_var(h, HN(t).a + off, HN(t).ty);
  }
  if (h->sub_stamp[t] == h->stamp) {
    return h->sub_memo[t];
  }
  HolTm r;
  if (HK(t) == HOL_APP) {
    HolTm f = hol_offset_in(h, HN(t).a, off);
    r = hol_app(h, f, hol_offset_in(h, HN(t).b, off));
  } else {
    r = hol_lam(h, h->type[HN(t).ty].dom, hol_offset_in(h, HN(t).a, off));
  }
  h->sub_stamp[t] = h->stamp;
  h->sub_memo[t]  = r;
  return r;
}

static HolTm hol_map(Hol *h, HolTm t, const HolTm *map, u32 n) {
  hol_restamp(h);
  t = hol_map_in(h, t, map, n);
  hol_restamp(h);
  return t;
}

static HolTm hol_offset(Hol *h, HolTm t, u32 off) {
  hol_restamp(h);
  t = hol_offset_in(h, t, off);
  hol_restamp(h);
  return t;
}

// Replaces the closed subterm u of t by r.
static HolTm hol_replace(Hol *h, HolTm t, HolTm u, HolTm r) {
  if (t == u) {
    return r;
  }
  if (HN(t).weight <= HN(u).weight || h->over) {
    return t;
  }
  if (HK(t) == HOL_APP) {
    HolTm f = hol_replace(h, HN(t).a, u, r);
    HolTm x = hol_replace(h, HN(t).b, u, r);
    return f == HN(t).a && x == HN(t).b ? t : hol_app(h, f, x);
  }
  if (HK(t) == HOL_LAM) {
    HolTm b = hol_replace(h, HN(t).a, u, r);
    return b == HN(t).a ? t : hol_lam(h, h->type[HN(t).ty].dom, b);
  }
  return t;
}

// 0: v does not occur in t, 1: only below a variable's arguments, 2: rigidly.
static int hol_occurs(Hol *h, HolTm t, u32 v) {
  int flex = 0;
  while (HN(t).nv > v) {
    switch (HK(t)) {
      case HOL_VAR: {
        return HN(t).a == v ? 2 : 0;
      }
      case HOL_APP: {
        if (HK(HN(t).head) == HOL_VAR) {
          HolTm args[HOL_MAX_ARGS];
          u32   n = hol_args(h, t, args);
          for (u32 i = 0; i < n; i++) {
            if (hol_occurs(h, args[i], v)) {
              flex = 1;
            }
          }
          return HN(HN(t).head).a == v ? 2 : flex;
        }
        int r = hol_occurs(h, HN(t).b, v);
        if (r == 2) {
          return 2;
        }
        flex |= r;
        t = HN(t).a;
        break;
      }
      case HOL_LAM: {
        t = HN(t).a;
        break;
      }
      default: {
        return flex;
      }
    }
  }
  return flex;
}

// Appends t's free variables to vars in the order of their first occurrence.
static void hol_vars(Hol *h, HolTm t, HolTm *vars, u32 *n, u32 max) {
  if (HN(t).nv == 0) {
    return;
  }
  switch (HK(t)) {
    case HOL_VAR: {
      for (u32 i = 0; i < *n; i++) {
        if (vars[i] == t) {
          return;
        }
      }
      if (*n < max) {
        vars[(*n)++] = t;
      } else {
        hol_over(h, __LINE__);
      }
      break;
    }
    case HOL_APP: {
      hol_vars(h, HN(t).a, vars, n, max);
      hol_vars(h, HN(t).b, vars, n, max);
      break;
    }
    case HOL_LAM: {
      hol_vars(h, HN(t).a, vars, n, max);
      break;
    }
    default: {
      break;
    }
  }
}

// t with the variable number v as the index d of a binder to come.
static HolTm hol_close_var(Hol *h, HolTm t, u32 v, u32 d) {
  if (HN(t).nv <= v || h->over) {
    return t;
  }
  switch (HK(t)) {
    case HOL_VAR: {
      return HN(t).a == v ? hol_bv(h, d, HN(t).ty) : t;
    }
    case HOL_APP: {
      HolTm f = hol_close_var(h, HN(t).a, v, d);
      return hol_app(h, f, hol_close_var(h, HN(t).b, v, d));
    }
    case HOL_LAM: {
      return hol_lam(h, h->type[HN(t).ty].dom, hol_close_var(h, HN(t).a, v, d + 1));
    }
    default: {
      return t;
    }
  }
}
