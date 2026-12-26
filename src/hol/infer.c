// ===================================================================
// Inferences of the given clause
// ===================================================================
//
// The given clause takes part with its variables moved up by HOL_VARS, the
// active clauses keep theirs, and a unifier's fresh variables start above
// both. Every inference works on eligible literals: the selected one, or all
// maximal ones.

typedef struct HolStep {
  const HolClause *c;      // the given clause
  HolLit           lit[HOL_MAX_LITS]; // its literals, variables moved up
  const HolClause *d;      // the partner, NULL for an inference on one clause
  u32              ci, di; // the literals that go
  HolLit           add[2]; // literals that come, before the unifier
  u32              nadd;
  HolTm            l, r;   // the equation used, larger side first, or 0
  u8               rule;
} HolStep;


static int hol_mul_cmp(Hol *h, const HolLit *a, const HolLit *b) {
  HolTm x[4], y[4];
  u32   nx = 0, ny = 0;
  for (int k = 0; k < (a->pos ? 1 : 2); k++) {
    x[nx++] = a->s;
    if (a->t) {
      x[nx++] = a->t;
    }
  }
  for (int k = 0; k < (b->pos ? 1 : 2); k++) {
    y[ny++] = b->s;
    if (b->t) {
      y[ny++] = b->t;
    }
  }
  for (u32 i = 0; i < nx; i++) {
    for (u32 j = 0; j < ny; j++) {
      if (x[i] == y[j]) {
        x[i--] = x[--nx];
        y[j]   = y[--ny];
        break;
      }
    }
  }
  if (nx == 0 || ny == 0) {
    return nx == ny ? HOL_SAME : nx > 0 ? HOL_GT : HOL_LT;
  }
  int gt = 1, lt = 1;
  for (u32 j = 0; j < ny && gt; j++) {
    int any = 0;
    for (u32 i = 0; i < nx && !any; i++) {
      any = hol_cmp(h, x[i], y[j]) == HOL_GT;
    }
    gt = any;
  }
  for (u32 i = 0; i < nx && lt && !gt; i++) {
    int any = 0;
    for (u32 j = 0; j < ny && !any; j++) {
      any = hol_cmp(h, y[j], x[i]) == HOL_GT;
    }
    lt = any;
  }
  return gt ? HOL_GT : lt ? HOL_LT : HOL_NC;
}

static int hol_flex_lit(Hol *h, const HolLit *l) {
  return HK(HN(l->s).head) == HOL_VAR && (l->t == 0 || HK(HN(l->t).head) == HOL_VAR);
}

static int hol_has(Hol *h, HolTm t, HolTm x) {
  for (; t != 0 && t != x; t = HN(t).a) {
    if (HN(t).weight < HN(x).weight || (HK(t) != HOL_APP && HK(t) != HOL_LAM)) {
      return 0;
    }
    if (HK(t) == HOL_APP && hol_has(h, HN(t).b, x)) {
      return 1;
    }
  }
  return t == x;
}

// Is a larger than b in every instance? An atom X .. of b can grow past
// anything that does not hold it.
static int hol_lit_above(Hol *h, const HolLit *a, const HolLit *b) {
  if (h->cfg->grow && b->t == 0 && HK(HN(b->s).head) == HOL_VAR) {
    return a->s != b->s && (hol_has(h, a->s, b->s) || (a->t != 0 && hol_has(h, a->t, b->s)));
  }
  return hol_mul_cmp(h, a, b) == HOL_GT;
}

static void hol_select(Hol *h, HolClause *c) {
  u32 n    = c->n < 64 ? c->n : 64;
  u8  mode = h->cfg->select;
  int best = -1;
  u32 bw   = 0;
  if (mode != 0) {
    for (u32 i = 0; i < n; i++) {
      const HolLit *l = &c->lit[i];
      if ((l->pos && mode != 3) || hol_flex_lit(h, l)) {
        continue;
      }
      u32 w = HN(l->s).weight + (l->t ? HN(l->t).weight : 0);
      w = mode == 2 ? HOL_MAX_WEIGHT * 2u - w : 2 * w + (mode == 3 && !l->pos ? w : 0);
      if (best < 0 || w > bw) {
        best = (int)i;
        bw   = w;
      }
    }
  }
  if (best >= 0) {
    c->sel = 1ull << best;
    return;
  }
  c->sel = 0;
  for (u32 i = 0; i < n; i++) {
    int max = 1;
    for (u32 j = 0; j < n && max; j++) {
      max = j == i || !hol_lit_above(h, &c->lit[j], &c->lit[i]);
    }
    if (max) {
      c->sel |= 1ull << i;
    }
  }
}

// ---- indices --------------------------------------------------------

static void hol_index_add(HolIndex *x, HolEntry e) {
  if (x->n == x->cap) {
    x->cap = x->cap ? 2 * x->cap : 8;
    x->v   = (HolEntry *)realloc(x->v, x->cap * sizeof(HolEntry));
  }
  x->v[x->n++] = e;
}

static void hol_index_fit(Hol *h) {
  u32 want = h->nsym + 1;
  if (want > h->nindex) {
    u32        cap  = 2 * want;
    HolIndex **all[] = {&h->atom[0], &h->atom[1], &h->eq, &h->into};
    for (u32 k = 0; k < 4; k++) {
      *all[k] = (HolIndex *)realloc(*all[k], cap * sizeof(HolIndex));
      memset(*all[k] + h->nindex, 0, (cap - h->nindex) * sizeof(HolIndex));
    }
    h->nindex = cap;
  }
  u32 sub = 2 * (h->nsym + 4);
  if (sub > h->nsub) {
    u32 cap = 2 * sub;
    h->sub = (HolIndex *)realloc(h->sub, cap * sizeof(HolIndex));
    memset(h->sub + h->nsub, 0, (cap - h->nsub) * sizeof(HolIndex));
    h->nsub = cap;
  }
}

// The bucket of a term: its head symbol, or 0 for a variable or a lambda.
static u32 hol_bucket(Hol *h, HolTm t) {
  HolTm hd = HN(t).head;
  return HK(hd) == HOL_SYM ? HN(hd).a : 0;
}

typedef struct {
  HolTm v[512];
  u32   n;
} HolTerms;

// The closed subterms of t with a rigid head outside lambdas, prefixes of
// applications included, and with cfg->fluid the applied variables.
static void hol_subterms(Hol *h, HolTm t, HolTerms *out) {
  if (HK(t) == HOL_LAM) {
    return;
  }
  if (HK(HN(t).head) == HOL_SYM) {
    for (HolTm p = t;; p = HN(p).a) {
      if (HN(p).loose == 0 && HN(p).ty != h->o && HSYM(HN(p).head).kind == HOLS_USER) {
        int seen = 0;
        for (u32 i = 0; i < out->n && !seen; i++) {
          seen = out->v[i] == p;
        }
        if (seen) {
          return;
        }
        if (out->n < 512) {
          out->v[out->n++] = p;
        }
      }
      if (HK(p) != HOL_APP) {
        break;
      }
    }
  } else if (h->cfg->fluid && HK(t) == HOL_APP && HN(t).loose == 0 && HN(t).ty != h->o &&
             out->n < 512) {
    int seen = 0;
    for (u32 i = 0; i < out->n && !seen; i++) {
      seen = out->v[i] == t;
    }
    if (seen) {
      return;
    }
    out->v[out->n++] = t;
  }
  for (; HK(t) == HOL_APP; t = HN(t).a) {
    hol_subterms(h, HN(t).b, out);
  }
}

static void hol_index_clause(Hol *h, const HolClause *c) {
  hol_index_fit(h);
  for (u32 i = 0; i < c->n && i < 64; i++) {
    const HolLit *l = &c->lit[i];
    if (!(c->sel >> i & 1)) {
      continue;
    }
    if (l->t == 0) {
      hol_index_add(&h->atom[l->pos][hol_bucket(h, l->s)], (HolEntry){c->id, (u8)i, 0, l->s});
    }
    int      cmp = l->t ? hol_cmp(h, l->s, l->t) : HOL_GT;
    HolTerms sub = {.n = 0};
    hol_subterms(h, l->s, &sub);
    if (l->t != 0 && cmp != HOL_GT) {
      hol_subterms(h, l->t, &sub);
    }
    for (u32 k = 0; k < sub.n; k++) {
      hol_index_add(&h->into[hol_bucket(h, sub.v[k])], (HolEntry){c->id, (u8)i, 0, sub.v[k]});
    }
    if (l->t != 0 && l->pos) {
      if (HK(l->s) != HOL_VAR) {
        hol_index_add(&h->eq[hol_bucket(h, l->s)], (HolEntry){c->id, (u8)i, 0, l->s});
      }
      if (cmp != HOL_GT && HK(l->t) != HOL_VAR) {
        hol_index_add(&h->eq[hol_bucket(h, l->t)], (HolEntry){c->id, (u8)i, 1, l->t});
      }
    }
  }
  u32 key = 0;
  for (u32 i = 0; i < c->n; i++) {
    u32 k = hol_lit_key(h, &c->lit[i]);
    key = k > key ? k : key;
  }
  hol_index_add(&h->sub[key], (HolEntry){c->id, 0, 0, 0});
}

// ---- conclusions ----------------------------------------------------

static void hol_conclude(Hol *h, void *arg) {
  const HolStep  *s = (const HolStep *)arg;
  const HolUnify *u = h->unify;
  if (s->l != 0) {
    int c = hol_cmp(h, hol_sub(h, s->l), hol_sub(h, s->r));
    if (c == HOL_LT || c == HOL_SAME) {
      return;
    }
  }
  HolBuild *b = hol_build(h, s->rule);
  HolTm     v[HOL_VARS];
  for (u32 i = 0; i < s->c->n; i++) {
    if (i != s->ci) {
      hol_lit_add(h, b, hol_sub(h, s->lit[i].s), s->lit[i].t ? hol_sub(h, s->lit[i].t) : 0,
                  s->lit[i].pos);
    }
  }
  for (u32 i = 0; s->d != NULL && i < s->d->n; i++) {
    if (i != s->di) {
      const HolLit *l = &s->d->lit[i];
      hol_lit_add(h, b, hol_sub(h, l->s), l->t ? hol_sub(h, l->t) : 0, l->pos);
    }
  }
  for (u32 i = 0; i < s->nadd; i++) {
    hol_lit_add(h, b, hol_sub(h, s->add[i].s), s->add[i].t ? hol_sub(h, s->add[i].t) : 0,
                s->add[i].pos);
  }
  for (u32 i = 0; i < u->nleft; i++) {
    hol_lit_add(h, b, u->left[2 * i], u->left[2 * i + 1], 0);
  }
  b->nextv = u->nextv;
  b->age   = (s->d && s->d->age > s->c->age ? s->d->age : s->c->age) + 1;
  b->goal  = s->c->goal | (s->d ? s->d->goal : 0);
  b->prim  = s->d && s->d->prim > s->c->prim ? s->d->prim : s->c->prim;
  for (u32 i = 0; i < s->c->nv; i++) {
    v[i] = h->var_ty[HOL_VARS + i] ? hol_sub(h, hol_var(h, HOL_VARS + i, h->var_ty[HOL_VARS + i])) : h->tru;
  }
  hol_prem_add(h, b, HOLP_CLAUSE, s->c->id, v, s->c->nv);
  hol_as_add(h, b, s->c->as, s->c->nas);
  if (s->d != NULL) {
    hol_as_add(h, b, s->d->as, s->d->nas);
    for (u32 i = 0; i < s->d->nv; i++) {
      v[i] = h->tru;
    }
    HolTm vars[HOL_VARS];
    u32   n = 0;
    for (u32 i = 0; i < s->d->n; i++) {
      hol_vars(h, s->d->lit[i].s, vars, &n, HOL_VARS);
      if (s->d->lit[i].t) {
        hol_vars(h, s->d->lit[i].t, vars, &n, HOL_VARS);
      }
    }
    for (u32 i = 0; i < n; i++) {
      v[HN(vars[i]).a] = hol_sub(h, vars[i]);
    }
    hol_prem_add(h, b, HOLP_CLAUSE, s->d->id, v, s->d->nv);
  }
  if (h->over) {
    h->over = h->full;
    h->ndropped++;
    hol_build_free(h, b);
    return;
  }
  // hol_put changes the bindings, so the build waits until the search ends.
  b->next = h->ready;
  h->ready = b;
}

static void hol_run_unify(Hol *h, HolStep *s, HolTm a, HolTm b) {
  h->work = 0;
  if ((++h->nunify & 255) == 0) {
    hol_timed_out(h);
  }
  hol_unify(h, h->unify, a, b, 2 * HOL_VARS, hol_conclude, s);
  h->over = h->full;
}

static void hol_flush(Hol *h) {
  HolBuild *b = h->ready;
  h->ready = NULL;
  while (b != NULL) {
    HolBuild *next = b->next;
    if (h->empty || h->full) {
      hol_build_free(h, b);
    } else {
      hol_put(h, b);
    }
    b = next;
  }
}

// The given clause's literal i with u replaced by the other side of an
// equation of d, or d's literal rewritten by the given clause.
static void hol_superpose(Hol *h, HolStep *s, const HolLit *into, HolTm u, HolTm l, HolTm r) {
  s->rule   = HOLR_SUPERPOSE;
  s->l      = l;
  s->r      = r;
  s->nadd   = 1;
  s->add[0] = (HolLit){hol_replace(h, into->s, u, r), into->t ? hol_replace(h, into->t, u, r) : 0,
                       into->pos};
  hol_run_unify(h, s, u, l);
}

static void hol_infer_pairs(Hol *h, HolStep *s, u32 i) {
  const HolLit  l  = s->lit[i];
  const HolCfg *cf = h->cfg;
  s->ci = i;
  if (l.t == 0) {
    u32 k = hol_bucket(h, l.s);
    s->rule = HOLR_RESOLVE;
    s->nadd = 0;
    s->l    = 0;
    for (u32 q = 0; q < h->nindex; q++) {
      if (k != 0 && q != k && q != 0) {
        q = q < k ? k - 1 : h->nindex;
        continue;
      }
      if (!cf->flex && (k == 0 || q == 0)) {
        continue;
      }
      const HolIndex *x = &h->atom[!l.pos][q];
      for (u32 e = 0; e < x->n && !h->full; e++) {
        const HolClause *d = h->clause[x->v[e].cl];
        if (HOL_OUT(d) || hol_clash(h, l.s, x->v[e].t, cf->ext, 0)) {
          continue;
        }
        s->d  = d;
        s->di = x->v[e].lit;
        hol_run_unify(h, s, l.s, x->v[e].t);
      }
    }
  }
  int      cmp = l.t ? hol_cmp(h, l.s, l.t) : HOL_GT;
  HolTerms sub = {.n = 0};
  hol_subterms(h, l.s, &sub);
  if (l.t != 0 && cmp != HOL_GT) {
    hol_subterms(h, l.t, &sub);
  }
  for (u32 k = 0; k < sub.n; k++) {
    HolTm u  = sub.v[k];
    u32   bk = hol_bucket(h, u);
    for (u32 b = 0; b < (bk ? 2 : h->nindex); b++) {
      const HolIndex *x = &h->eq[bk && b ? bk : b];
      for (u32 e = 0; e < x->n && !h->full; e++) {
        const HolClause *d = h->clause[x->v[e].cl];
        HolTm            t = x->v[e].t;
        if (HOL_OUT(d) || HN(t).ty != HN(u).ty || hol_clash(h, u, t, cf->ext, 0)) {
          continue;
        }
        const HolLit *q = &d->lit[x->v[e].lit];
        s->d  = d;
        s->di = x->v[e].lit;
        hol_superpose(h, s, &l, u, t, x->v[e].side ? q->s : q->t);
      }
    }
  }
  if (l.t != 0 && l.pos) {
    for (int side = 0; side < (cmp == HOL_GT ? 1 : 2); side++) {
      HolTm a = side ? l.t : l.s;
      HolTm b = side ? l.s : l.t;
      if (HK(a) == HOL_VAR) {
        continue;
      }
      u32 bk = hol_bucket(h, a);
      for (u32 p = 0; p < (bk ? 2 : h->nindex); p++) {
        const HolIndex *x = &h->into[bk && p ? bk : p];
        for (u32 e = 0; e < x->n && !h->full; e++) {
          const HolClause *d = h->clause[x->v[e].cl];
          HolTm            u = x->v[e].t;
          if (HOL_OUT(d) || HN(u).ty != HN(a).ty || hol_clash(h, u, a, cf->ext, 0)) {
            continue;
          }
          s->d  = d;
          s->di = x->v[e].lit;
          hol_superpose(h, s, &d->lit[s->di], u, a, b);
        }
      }
    }
  }
  s->d = NULL;
  s->l = 0;
}

static void hol_infer_self(Hol *h, HolStep *s, u32 i) {
  const HolLit l = s->lit[i];
  s->d    = NULL;
  s->l    = 0;
  s->nadd = 0;
  s->ci   = i;
  if (l.t != 0 && !l.pos) {
    s->rule = HOLR_EQ_RESOLVE;
    hol_run_unify(h, s, l.s, l.t);
    return;
  }
  for (u32 j = 0; j < s->c->n; j++) {
    const HolLit m = s->lit[j];
    if (j == i || m.pos != l.pos || (m.t == 0) != (l.t == 0) || (j < i && (s->c->sel >> j & 1))) {
      continue;
    }
    if (l.t == 0) {
      s->rule = HOLR_FACTOR;
      if (!hol_clash(h, l.s, m.s, h->cfg->ext, 0)) {
        hol_run_unify(h, s, l.s, m.s);
      }
      continue;
    }
    s->rule = HOLR_EQ_FACTOR;
    for (int k = 0; k < 4; k++) {
      HolTm a = k & 1 ? l.t : l.s;
      HolTm b = k & 1 ? l.s : l.t;
      HolTm c = k & 2 ? m.t : m.s;
      HolTm d = k & 2 ? m.s : m.t;
      if (HN(a).ty != HN(c).ty || hol_clash(h, a, c, h->cfg->ext, 0)) {
        continue;
      }
      s->nadd   = 1;
      s->add[0] = (HolLit){b, d, 0};
      hol_run_unify(h, s, a, c);
      s->nadd = 0;
    }
  }
}

// P = Q | C for predicates with a variable for one of them holds at every
// argument, where that variable's instances reduce.
static void hol_arguments(Hol *h, HolStep *s, u32 i) {
  HolTm a = s->lit[i].s;
  HolTm b = s->lit[i].t;
  HolTy ty = HN(a).ty;
  while (HARROW(ty)) {
    ty = h->type[ty].cod;
  }
  if (b == 0 || !s->lit[i].pos || !HARROW(HN(a).ty) || ty != h->o ||
      (HK(HN(a).head) != HOL_VAR && HK(HN(b).head) != HOL_VAR)) {
    return;
  }
  HolBuild *q = hol_build(h, HOLR_ARGUMENT);
  q->nextv = 2 * HOL_VARS;
  while (HARROW(HN(a).ty)) {
    HolTy dom = h->type[HN(a).ty].dom;
    HolTm bv  = hol_bv(h, 0, dom);
    HolTm x   = hol_hint_var(h, q, hol_lam(h, dom, hol_eq(h, hol_app(h, hol_shift(h, a, 1, 0), bv),
                                                         hol_app(h, hol_shift(h, b, 1, 0), bv))));
    a = hol_app(h, a, x);
    b = hol_app(h, b, x);
  }
  for (u32 j = 0; j < s->c->n; j++) {
    hol_lit_add(h, q, j == i ? a : s->lit[j].s, j == i ? b : s->lit[j].t, s->lit[j].pos);
  }
  HolTm x[HOL_VARS];
  for (u32 j = 0; j < s->c->nv; j++) {
    x[j] = hol_var(h, HOL_VARS + j, h->var_ty[HOL_VARS + j]);
  }
  hol_prem_add(h, q, HOLP_CLAUSE, s->c->id, x, s->c->nv);
  hol_as_add(h, q, s->c->as, s->c->nas);
  q->age  = s->c->age + 1;
  q->goal = s->c->goal;
  q->prim = s->c->prim;
  if (h->over) {
    h->over = h->full;
    hol_build_free(h, q);
    return;
  }
  hol_put(h, q);
}

// ---- instances of predicate variables -------------------------------

static void hol_instance(Hol *h, HolStep *s, u32 v, HolTm t, u32 nextv, int prim) {
  if (h->over) {
    h->over = h->full;
    return;
  }
  HolBuild *b = hol_build(h, HOLR_INSTANCE);
  hol_bind(h, v, t);
  for (u32 i = 0; i < s->c->n; i++) {
    hol_lit_add(h, b, hol_sub(h, s->lit[i].s), s->lit[i].t ? hol_sub(h, s->lit[i].t) : 0,
                s->lit[i].pos);
  }
  HolTm x[HOL_VARS];
  for (u32 i = 0; i < s->c->nv; i++) {
    x[i] = hol_sub(h, hol_var(h, HOL_VARS + i, h->var_ty[HOL_VARS + i]));
  }
  hol_prem_add(h, b, HOLP_CLAUSE, s->c->id, x, s->c->nv);
  hol_as_add(h, b, s->c->as, s->c->nas);
  hol_bind(h, v, 0);
  b->nextv = nextv;
  b->age   = s->c->age + 1;
  b->goal  = s->c->goal;
  b->prim  = (u8)(s->c->prim + prim);
  if (h->over) {
    h->over = h->full;
    hol_build_free(h, b);
    return;
  }
  hol_put(h, b);
}

static void hol_primitive(Hol *h, HolStep *s, u32 i) {
  HolTm     a  = s->lit[i].s;
  HolTm     hd = HN(a).head;
  u32       v  = HN(hd).a;
  HolTm     args[HOL_MAX_ARGS];
  u32       n  = hol_args(h, a, args);
  HolUnify *u  = h->unify;
  int       lv = h->cfg->prim;
  for (u32 k = 0; k < h->npattern && s->c->prim == 0; k++) {
    if (HN(h->pattern[k]).ty == HN(hd).ty) {
      hol_instance(h, s, v, h->pattern[k], 2 * HOL_VARS, 1);
    }
  }
  if (lv == 0 || s->c->prim >= h->cfg->prim_max || n == 0) {
    return;
  }
  for (u32 j = 0; j < n; j++) {
    HolTy ty = HN(args[j]).ty;
    HolTm x  = hol_bv(h, n - 1 - j, ty);
    if (ty == h->o) {
      hol_instance(h, s, v, hol_lam_args(h, a, x), 2 * HOL_VARS, 1);
    }
    for (u32 k = j + 1; k < n; k++) {
      if (HN(args[k]).ty == ty) {
        HolTm e = hol_eq(h, x, hol_bv(h, n - 1 - k, ty));
        hol_instance(h, s, v, hol_lam_args(h, a, e), 2 * HOL_VARS, 1);
        hol_instance(h, s, v, hol_lam_args(h, a, hol_not(h, e)), 2 * HOL_VARS, 1);
      }
    }
  }
  // \xs. xj = H and its negation, H one term for all xs.
  for (u32 j = 0; j < n && lv >= 2; j++) {
    HolTy ty = HN(args[j]).ty;
    HolTm e  = hol_eq(h, hol_bv(h, n - 1 - j, ty), hol_var(h, 2 * HOL_VARS, ty));
    hol_instance(h, s, v, hol_lam_args(h, a, e), 2 * HOL_VARS + 1, 1);
    hol_instance(h, s, v, hol_lam_args(h, a, hol_not(h, e)), 2 * HOL_VARS + 1, 1);
  }
  HolTm heads[64];
  u32   nh = 0;
  heads[nh++] = h->neg;
  if (lv >= 2) {
    heads[nh++] = h->conj;
    heads[nh++] = h->disj;
    for (u32 j = 0; j < n && nh < 60; j++) {
      HolTm e    = hol_logical(h, HOLS_EQ, HN(args[j]).ty);
      int   seen = 0;
      for (u32 k = 0; k < nh; k++) {
        seen |= heads[k] == e;
      }
      if (!seen) {
        heads[nh++] = e;
      }
    }
  }
  if (lv >= 3) {
    for (u32 j = 1; j < h->nbinder && nh < 60; j++) {
      heads[nh++] = h->binder[j];
    }
  }
  for (u32 j = 0; j < nh; j++) {
    u->nextv = 2 * HOL_VARS;
    HolTm t = hol_general(h, u, heads[j], -1, args, n, heads[j] == h->neg || lv < 2       ? 1
                                                       : h->sym[HN(heads[j]).a].kind == HOLS_PI ||
                                                           h->sym[HN(heads[j]).a].kind == HOLS_SIGMA
                                                         ? 1
                                                         : 2);
    hol_instance(h, s, v, t, u->nextv, 1);
  }
}

// An instance of the choice axiom for each closed choice term of the clause.
static void hol_choice_terms(Hol *h, HolTm t, u32 age) {
  for (;;) {
    if (HK(t) == HOL_LAM) {
      t = HN(t).a;
      continue;
    }
    if (HK(t) != HOL_APP) {
      return;
    }
    HolTm f = HN(t).a;
    if (HK(f) == HOL_SYM && HSYM(f).kind == HOLS_CHOICE && HN(t).loose == 0 && HN(t).nv == 0 &&
        !h->chosen[t]) {
      h->chosen[t] = 1;
      HolBuild *b = hol_build(h, HOLR_CHOICE);
      HolTm x = hol_var(h, 0, h->type[HN(HN(t).b).ty].dom);
      HolTm v[2] = {HN(t).b, x};
      b->nextv = 1;
      hol_prem_add(h, b, HOLP_CHOICE, 0, v, 2);
      hol_lit_add(h, b, hol_app(h, HN(t).b, x), 0, 0);
      hol_lit_add(h, b, hol_app(h, HN(t).b, t), 0, 1);
      b->age = age + 1;
      hol_put(h, b);
    }
    hol_choice_terms(h, HN(t).b, age);
    t = f;
  }
}

// ite A X Y, the witness z of (A => z = X) & (~A => z = Y), as two clauses.
static void hol_test_put(Hol *h, HolTy ty) {
  HolTm a = hol_var(h, 0, h->o);
  HolTm x = hol_var(h, 1, ty);
  HolTm y = hol_var(h, 2, ty);
  HolTm z = hol_bv(h, 0, ty);
  HolTm p = hol_lam(h, ty, hol_app2(h, h->conj, hol_app2(h, h->imp, a, hol_eq(h, z, x)),
                                    hol_app2(h, h->imp, hol_not(h, a), hol_eq(h, z, y))));
  for (int k = 0; k < 2; k++) {
    HolTm     v[2] = {p, k ? y : x};
    HolBuild *b    = hol_build(h, HOLR_TEST);
    b->nextv = 3;
    HolTm t = hol_skolem(h, b, p);
    hol_prem_add(h, b, HOLP_HINT, 0, v, 2);
    hol_lit_add(h, b, t, v[1], 1);
    hol_build_put(h, b, 0, k ? h->fls : h->tru);
    hol_put(h, b);
  }
}

// The same for each type that a function variable of the problem yields: the
// number of types.
static u32 hol_tests(Hol *h) {
  HolTy ty[8];
  HolTm vars[HOL_VARS];
  u32   n    = 0;
  u32   last = h->nclause;
  for (u32 i = 1; i < last && !h->empty; i++) {
    const HolClause *c = h->clause[i];
    u32              m = 0;
    for (u32 k = 0; k < c->n && !c->dead; k++) {
      hol_vars(h, c->lit[k].s, vars, &m, HOL_VARS);
      if (c->lit[k].t) {
        hol_vars(h, c->lit[k].t, vars, &m, HOL_VARS);
      }
    }
    for (u32 k = 0; k < m; k++) {
      HolTy t = HN(vars[k]).ty;
      int   f = HARROW(t);
      while (HARROW(t)) {
        t = h->type[t].cod;
      }
      for (u32 j = 0; j < n; j++) {
        f = f && ty[j] != t;
      }
      if (f && t != h->o && n < 8) {
        ty[n++] = t;
      }
    }
  }
  for (u32 k = 0; k < n && !h->empty && !h->full; k++) {
    hol_test_put(h, ty[k]);
  }
  return n;
}

// \v[i]. ?? v[i+1] .. v[n-1]. g
static HolTm hol_some(Hol *h, HolTm g, const HolTm *v, u32 i, u32 n) {
  for (u32 j = n; j > i; j--) {
    HolTy ty = HN(v[j - 1]).ty;
    g = hol_lam(h, ty, hol_close_var(h, g, HN(v[j - 1]).a, 0));
    g = j - 1 == i ? g : hol_app(h, hol_logical(h, HOLS_SIGMA, ty), g);
  }
  return g;
}

// f .. x .. != f .. y .. | x = y gives f an inverse: the witness w for y in
// ?? y us. f .. y us .. = z has w (f .. x ..) = x, us the other arguments in
// which the two sides differ.
static void hol_inverse(Hol *h, const HolClause *c) {
  if (c->n != 2 || c->lit[0].pos == c->lit[1].pos) {
    return;
  }
  const HolLit *e = &c->lit[c->lit[0].pos ? 0 : 1];
  const HolLit *f = &c->lit[c->lit[0].pos ? 1 : 0];
  if (e->t == 0 || f->t == 0 || HK(e->s) != HOL_VAR || HK(e->t) != HOL_VAR ||
      HN(f->s).head != HN(f->t).head || HK(HN(f->s).head) != HOL_SYM || HK(f->s) != HOL_APP ||
      HN(f->s).nargs != HN(f->t).nargs) {
    return;
  }
  HolTm a[HOL_MAX_ARGS], b[HOL_MAX_ARGS], zs[HOL_VARS];
  u32   n = hol_args(h, f->s, a), nz = 0;
  HolTm v[HOL_MAX_ARGS], at[HOL_MAX_ARGS];
  HolTm x = 0;
  u32   m = 1;
  hol_args(h, f->t, b);
  for (u32 i = 0; i < n; i++) {
    if ((a[i] == e->s && b[i] == e->t) || (a[i] == e->t && b[i] == e->s)) {
      if (x != 0) {
        return;
      }
      x     = a[i];
      v[0]  = b[i];
      at[0] = a[i];
    } else if (a[i] == b[i]) {
      hol_vars(h, a[i], zs, &nz, HOL_VARS);
    } else if (HK(a[i]) != HOL_VAR || HK(b[i]) != HOL_VAR) {
      return;
    } else {
      v[m]    = b[i];
      at[m++] = a[i];
    }
    for (u32 j = 0; j < i; j++) {
      if (a[j] != b[j] && (a[i] == a[j] || b[i] == b[j] || a[i] == b[j] || b[i] == a[j])) {
        return;
      }
    }
  }
  for (u32 i = 0; i < nz; i++) {
    if (zs[i] == e->s || zs[i] == e->t) {
      return;
    }
  }
  if (x == 0 || h->over || c->nv + 1 >= HOL_VARS) {
    return;
  }
  HolBuild *q = hol_build(h, HOLR_INVERSE);
  HolTm z = hol_var(h, c->nv, HN(f->s).ty);
  HolTm g = hol_eq(h, f->t, z);
  HolTm s = g;
  HolTm w = 0;
  HolTm to[HOL_VARS];
  q->nextv = c->nv + 1;
  for (u32 i = 0; i < c->nv; i++) {
    to[i] = h->tru;
  }
  for (u32 i = 0; i < nz; i++) {
    to[HN(zs[i]).a] = zs[i];
  }
  for (u32 i = 0; i < m; i++) {
    HolTm hint[2] = {hol_some(h, g, v, i, m), at[i]};
    hol_prem_add(h, q, HOLP_HINT, 0, hint, 2);
    HolTm k = hol_skolem(h, q, hol_some(h, s, v, i, m));
    g = hol_replace(h, g, v[i], at[i]);
    s = hol_replace(h, s, v[i], k);
    w = i == 0 ? k : w;
    to[HN(at[i]).a] = at[i];
    to[HN(v[i]).a]  = k;
  }
  hol_lit_add(h, q, w, x, 1);
  hol_prem_add(h, q, HOLP_CLAUSE, c->id, to, c->nv);
  hol_as_add(h, q, c->as, c->nas);
  q->age  = c->age;
  q->goal = c->goal;
  q->prim = c->prim;
  if (h->over) {
    h->over = h->full;
    h->ndropped++;
    hol_build_free(h, q);
    return;
  }
  hol_build_put(h, q, c->nv, f->s);
  hol_put(h, q);
}

static void hol_infer(Hol *h, HolClause *c) {
  HolStep *s = h->step;
  memset(s, 0, offsetof(HolStep, lit));
  s->c = c;
  HolTm vars[HOL_VARS];
  u32   n = 0;
  memset(h->var_ty + HOL_VARS, 0, c->nv * sizeof(HolTy));
  for (u32 i = 0; i < c->n; i++) {
    s->lit[i]   = c->lit[i];
    s->lit[i].s = hol_offset(h, c->lit[i].s, HOL_VARS);
    s->lit[i].t = c->lit[i].t ? hol_offset(h, c->lit[i].t, HOL_VARS) : 0;
    hol_vars(h, c->lit[i].s, vars, &n, HOL_VARS);
    if (c->lit[i].t) {
      hol_vars(h, c->lit[i].t, vars, &n, HOL_VARS);
    }
  }
  for (u32 i = 0; i < n; i++) {
    h->var_ty[HOL_VARS + HN(vars[i]).a] = HN(vars[i]).ty;
  }
  h->over = h->full;
  for (u32 i = 0; i < c->n && i < 64 && !h->empty && !h->full; i++) {
    if (!(c->sel >> i & 1)) {
      continue;
    }
    hol_infer_self(h, s, i);
    hol_arguments(h, s, i);
    hol_infer_pairs(h, s, i);
    hol_flush(h);
    if (c->lit[i].t == 0 && HK(HN(c->lit[i].s).head) == HOL_VAR && !h->empty) {
      hol_primitive(h, s, i);
    }
  }
  for (u32 i = 0; i < c->n && !h->empty && !h->full && h->nchoice; i++) {
    hol_choice_terms(h, c->lit[i].s, c->age);
    if (c->lit[i].t) {
      hol_choice_terms(h, c->lit[i].t, c->age);
    }
  }
}
