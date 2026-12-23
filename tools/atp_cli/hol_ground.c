// The lane hol-ground: the ground instances of the first-order clauses that a
// higher-order problem gives (tools/atp_cli/herbrand.c). A clause takes part
// when each of its atoms applies a symbol to all its arguments, down to
// variables of base type and to closed terms of any type, which are constants
// here. With several types every variable carries its type as a guard. The
// instances behind a refutation become clauses again, one split component for
// each ground literal (src/hol/split.c), so its proof is made of ho_instance
// and ho_split steps.

typedef struct {
  HolTm hd;                    // the symbol, or the closed term
  u32   n;                     // its arguments
} HgHead;

typedef struct {
  Hol       *h;
  Hb         hb;
  HgHead    *head;             // by label
  u32        nhead, head_cap;
  FolClause *cl;               // the clauses, then a fact for each term's type
  FolClause **cls;
  u32       *id;               // the clause of the search
  u32        ncl;
  u32        all;
  HolTy      one;              // the only type of the variables, 0 when several
  int        several;
} HgGround;

static int hg_label(HgGround *g, HolTm hd, u32 n) {
  for (u32 i = 0; i < g->nhead; i++) {
    if (g->head[i].hd == hd && g->head[i].n == n) {
      return (int)i;
    }
  }
  if (g->nhead == g->head_cap) {
    g->head_cap = g->head_cap ? 2 * g->head_cap : 64;
    g->head     = (HgHead *)realloc(g->head, g->head_cap * sizeof(HgHead));
  }
  g->head[g->nhead] = (HgHead){hd, n};
  return (int)g->nhead++;
}

// t as a first-order term, a Boolean one with pred as an atom; 0 when it is
// not one.
static Term hg_term(HgGround *g, HolTm t, int goal, int pred) {
  Hol *h = g->h;
  if (HK(t) == HOL_VAR) {
    if (HARROW(HN(t).ty) || HN(t).ty == h->o) {
      return 0;
    }
    g->several |= g->one != 0 && g->one != HN(t).ty;
    g->one = HN(t).ty;
    return term_new_fvr(HN(t).a);
  }
  HolTm hd = HN(t).head;
  HolTm args[HOL_MAX_ARGS];
  Term  kid[HB_ARGS];
  u32   n    = HK(t) == HOL_LAM ? 0 : hol_args(h, t, args);
  int   user = HK(t) != HOL_LAM && HK(hd) == HOL_SYM && HSYM(hd).kind == HOLS_USER && n <= HB_ARGS &&
             !HARROW(HN(t).ty) && (pred || HN(t).ty != h->o);
  for (u32 i = 0; i < n && user; i++) {
    kid[i] = hg_term(g, args[i], goal, 0);
    user   = kid[i] != 0;
  }
  if (!user && (pred || HN(t).nv != 0 || HN(t).loose != 0)) {
    return 0;
  }
  u32 lab = pc_lab_of(1 + hg_label(g, user ? hd : t, user ? n : 0));
  n = user ? n : 0;
  if (!pred) {
    HbSym *s = hb_symbol(&g->hb, lab, n);
    if (s == NULL) {
      return 0;
    }
    s->sort = HN(t).ty;
    s->cost = goal ? 1 : s->cost;
    for (u32 i = 0; i < n; i++) {
      s->dom[i] = HN(args[i]).ty;
    }
  }
  return term_new_ctr(lab, kid, n);
}

// The guard of terms of type ty: a predicate no clause has.
static Term hg_guard(HgGround *g, HolTy ty, Term t) {
  return term_new_ctr(pc_lab_of(1 + hg_label(g, 0, ty)), &t, 1);
}

static void hg_clause(HgGround *g, const HolClause *c) {
  Hol       *h = g->h;
  FolClause *f = &g->cl[g->ncl];
  f->n_lits = 0;
  f->lits   = (FolLit *)calloc(c->n + c->nv + 1u, sizeof(FolLit));
  for (u32 i = 0; i < c->n; i++) {
    const HolLit *l = &c->lit[i];
    Term          a;
    if (l->t != 0) {
      Term e[2] = {0, 0};
      if (!HARROW(HN(l->s).ty) && HN(l->s).ty != h->o) {
        e[0] = hg_term(g, l->s, c->goal, 0);
        e[1] = hg_term(g, l->t, c->goal, 0);
      }
      a = e[0] == 0 || e[1] == 0 ? 0 : term_new_ctr(FOL_LAB_EQ, e, 2);
    } else {
      a = hg_term(g, l->s, c->goal, 1);
    }
    if (a == 0) {
      free(f->lits);
      f->lits = NULL;
      return;
    }
    f->lits[f->n_lits++] = (FolLit){a, !l->pos};
  }
  g->id[g->ncl++] = c->id;
}

// ---- back from the grounding ------------------------------------------

static HolTm hg_back(HgGround *g, Term t, const u32 *name, const Term *val, u32 nv) {
  if (term_tag(t) == TAG_FVR) {
    for (u32 v = 0; v < nv; v++) {
      if (name[v] == term_ext(t)) {
        return hg_back(g, val[v], NULL, NULL, 0);
      }
    }
    return 0;
  }
  u32   k = 0;
  while (pc_lab_of(1 + (int)k) != term_ext(t)) {
    k++;
  }
  HolTm r = g->head[k].hd;
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    r = hol_app(g->h, r, hg_back(g, term_ctr_at(t, i), name, val, nv));
  }
  return r;
}

// The clause of the grounding's instance c: an instance of a clause of the
// search, or an axiom of equality.
static void hg_instance(HgGround *g, const FolIg *ig, u32 c) {
  Hol          *h  = g->h;
  const IgTmpl *tm = &ig->tm[ig->cl[c].t];
  const u32    *a  = ig->arg + ig->cl[c].arg;
  const u32    *name = ig->terms->name + tm->name;
  Term         *val  = (Term *)calloc(tm->nvars + 1u, sizeof(Term));
  if (tm->src != IG_NONE && tm->src >= g->ncl) {
    free(val);
    return;
  }
  for (u32 k = 0; k < tm->nargs; k++) {
    u32 x = ig->ta[tm->arg + k];
    if ((x & IG_VAR) && a[k] != 0 && a[k] <= ig->o.nterms) {
      val[x & ~IG_VAR] = ig->o.terms[a[k] - 1];
    }
  }
  const HolClause *p = tm->src == IG_NONE ? NULL : h->clause[g->id[tm->src]];
  HolLit           lit[HOL_MAX_LITS];
  HolTm            bind[HOL_VARS] = {0};
  u32              n = 0, m = p != NULL ? p->n : tm->fc->n_lits;
  for (u32 v = 0; p != NULL && v < tm->nvars; v++) {
    if (name[v] < p->nv && val[v] != 0) {
      bind[name[v]] = hg_back(g, val[v], NULL, NULL, 0);
    }
  }
  for (u32 v = 0; p != NULL && v < p->nv; v++) {
    hol_bind(h, v, bind[v]);
  }
  for (u32 i = 0; i < m && i < HOL_MAX_LITS; i++) {
    HolLit l;
    if (p != NULL) {
      l = (HolLit){hol_sub(h, p->lit[i].s), p->lit[i].t ? hol_sub(h, p->lit[i].t) : 0, p->lit[i].pos};
    } else {
      Term t = tm->fc->lits[i].atom;
      l.pos = !tm->fc->lits[i].sign;
      l.t   = 0;
      if (term_ext(t) == FOL_LAB_EQ) {
        l.s = hg_back(g, term_ctr_at(t, 0), name, val, tm->nvars);
        l.t = hg_back(g, term_ctr_at(t, 1), name, val, tm->nvars);
      } else {
        l.s = hg_back(g, t, name, val, tm->nvars);
      }
    }
    if (l.t != 0 && hol_cmp(h, l.s, l.t) == HOL_LT) {
      HolTm x = l.s;
      l.s = l.t;
      l.t = x;
    }
    u32 j = 0;
    while (j < n && (lit[j].s != l.s || lit[j].t != l.t || lit[j].pos != l.pos)) {
      j++;
    }
    lit[j] = l;
    n += j == n;
  }
  for (u32 v = 0; p != NULL && v < p->nv; v++) {
    hol_bind(h, v, 0);
  }
  HolClause *d = hol_clause_new(h, n);
  memcpy(d->lit, lit, n * sizeof(HolLit));
  d->rule = HOLR_INSTANCE;
  if (p != NULL) {
    d->nprem = 1;
    d->prem  = (HolPrem *)hol_alloc(h, sizeof(HolPrem));
    d->term  = (HolTm *)hol_alloc(h, p->nv * sizeof(HolTm) + 1);
    *d->prem = (HolPrem){p->id, 0, p->nv, HOLP_CLAUSE};
    memcpy(d->term, bind, p->nv * sizeof(HolTm));
  }
  hol_split(h, d);
  free(val);
}

static int hg_run(void *arg) {
  HgGround *g = (HgGround *)arg;
  Hol      *h = g->h;
  g_epr_why = "sorted equality";
  if (fol_sorted()) {
    return 0;
  }
  u32 n = h->nclause;
  g->cl  = (FolClause *)calloc(n + (size_t)HB_TERMS, sizeof(FolClause));
  g->cls = (FolClause **)calloc(n + (size_t)HB_TERMS, sizeof(FolClause *));
  g->id  = (u32 *)calloc(n, sizeof(u32));
  for (u32 i = 1; i < n && !hol_timed_out(h); i++) {
    if (h->clause[i]->n > 0 && !h->clause[i]->dead) {
      hg_clause(g, h->clause[i]);
    }
  }
  g_epr_why = "the terms";
  if (!hb_terms(&g->hb)) {
    return 0;
  }
  u32 all = g->ncl;
  for (u32 i = 0; i < g->hb.nsym; i++) {
    g->several |= g->one != 0 && g->hb.sym[i].sort != g->one;
  }
  if (g->several) {
    for (u32 i = 0; i < g->ncl; i++) {
      HolTm vars[HOL_VARS];
      u32   nv = 0;
      const HolClause *c = h->clause[g->id[i]];
      hop_lit_vars(h, c->lit, c->n, vars, &nv);
      for (u32 k = 0; k < nv; k++) {
        g->cl[i].lits[g->cl[i].n_lits++] =
            (FolLit){hg_guard(g, HN(vars[k]).ty, term_new_fvr(HN(vars[k]).a)), 1};
      }
    }
    for (u32 i = 0; i < g->hb.n; i++) {
      g->cl[all].lits    = (FolLit *)calloc(1, sizeof(FolLit));
      g->cl[all].lits[0] = (FolLit){hg_guard(g, g->hb.sort[i], g->hb.term[i]), 0};
      g->cl[all++].n_lits = 1;
    }
  }
  for (u32 i = 0; i < all; i++) {
    g->cls[i] = &g->cl[i];
  }
  g->all = all;
  FolIg *ig = herbrand_search(g->cls, (int)g->ncl, g->several, &g->hb);
  if (ig == NULL) {
    return 0;
  }
  h->split        = hol_split_new();
  h->split->units = 1;
  h->over = 0;
  h->work = 0;
  h->work_max = ~0ull;
  hol_restamp(h);
  for (u32 i = 0; i < ig->ncore; i++) {
    hg_instance(g, ig, ig->core[i]);
  }
  fol_ig_free(ig);
  hol_split_update(h);
  g_epr_why = "the instances have a model";
  return h->empty != 0;
}

// The lane on the clauses of h: 1 refuted, else 0.
static int hol_ground(Hol *h) {
  HgGround g    = {.h = h};
  int      heap = HEAP == NULL;
  if (heap) {
    thvm_init();
  }
  int r = epr_trapped(hg_run, &g, h->t_stop, h->t_stop, HEAP_NEXT);
  if (r == 0 && g_tptp_trace) {
    fprintf(stderr, "hol-ground: %u of %u clause(s), %u term(s): %s\n", g.ncl, h->nclause - 1, g.hb.n,
            g_epr_why != NULL ? g_epr_why : "");
  }
  for (u32 i = 0; i < g.all; i++) {
    free(g.cl[i].lits);
  }
  free(g.cl);
  free(g.cls);
  free(g.id);
  free(g.head);
  hb_free(&g.hb);
  if (heap) {
    thvm_free();
  }
  return r;
}
