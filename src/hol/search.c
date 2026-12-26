// ===================================================================
// The given-clause loop
// ===================================================================

static Hol *hol_new(u32 node_cap) {
  Hol *h = (Hol *)calloc(1, sizeof(Hol));
  h->node_cap   = node_cap;
  h->node       = (HolNode *)calloc(node_cap, sizeof(HolNode));
  h->sub_memo   = (HolTm *)calloc(node_cap, sizeof(HolTm));
  h->sub_stamp  = (u32 *)calloc(node_cap, sizeof(u32));
  h->nf_stamp   = (u32 *)calloc(node_cap, sizeof(u32));
  h->chosen     = (u8 *)calloc(node_cap, 1);
  h->ground     = (u32 *)calloc(node_cap, sizeof(u32));
  h->shift_memo = (HolMemo *)calloc(HOL_CACHE, sizeof(HolMemo));
  h->inst_memo  = (HolMemo *)calloc(HOL_CACHE, sizeof(HolMemo));
  h->sk_bucket  = (u32 *)calloc(HOL_CACHE, sizeof(u32));
  h->skolem_cap = 64;
  h->skolem     = (HolSkolem *)calloc(h->skolem_cap, sizeof(HolSkolem));
  h->sk_next    = (u32 *)calloc(h->skolem_cap, sizeof(u32));
  h->nskolem    = 1;
  h->rule_cap   = 256;
  h->rule       = (HolRule *)calloc(h->rule_cap, sizeof(HolRule));
  h->unify      = (HolUnify *)calloc(1, sizeof(HolUnify));
  h->step       = (HolStep *)calloc(1, sizeof(HolStep));
  h->nnode = h->ntype = h->nsym = h->nclause = 1;
  h->clause_cap = 4096;
  h->clause     = (HolClause **)calloc(h->clause_cap, sizeof(HolClause *));
  h->sym_cap    = 256;
  h->sym        = (HolSym *)calloc(h->sym_cap, sizeof(HolSym));
  h->stamp = h->stamps = 1;
  h->work_max = 200000;
  h->o = hol_type(h, 0, 0, "$o");
  HolTy oo  = hol_type(h, h->o, h->o, NULL);
  HolTy ooo = hol_type(h, h->o, oo, NULL);
  h->tru  = hol_const(h, "$true", h->o, HOLS_TRUE);
  h->fls  = hol_const(h, "$false", h->o, HOLS_FALSE);
  h->neg  = hol_const(h, NULL, oo, HOLS_NOT);
  h->conj = hol_const(h, NULL, ooo, HOLS_AND);
  h->disj = hol_const(h, NULL, ooo, HOLS_OR);
  h->imp  = hol_const(h, NULL, ooo, HOLS_IMP);
  h->iff  = hol_const(h, NULL, ooo, HOLS_IFF);
  return h;
}

static void *hol_dup(const void *from, u32 n, u32 cap, size_t size) {
  void *p = calloc(cap, size);
  memcpy(p, from, n * size);
  return p;
}

// A search on the inputs of from, which has only those and stays allocated as
// long: its names are shared.
static Hol *hol_copy(const Hol *from) {
  Hol *h = hol_new(from->node_cap);
  free(h->tab);
  free(h->type);
  free(h->sym);
  memcpy(h->node, from->node, from->nnode * sizeof(HolNode));
  h->tab       = (u32 *)hol_dup(from->tab, from->tab_cap, from->tab_cap, sizeof(u32));
  h->type      = (HolType *)hol_dup(from->type, from->ntype, from->type_cap, sizeof(HolType));
  h->sym       = (HolSym *)hol_dup(from->sym, from->nsym, from->sym_cap, sizeof(HolSym));
  h->nnode     = from->nnode;
  h->tab_cap   = from->tab_cap;
  h->ntype     = from->ntype;
  h->type_cap  = from->type_cap;
  h->nsym      = from->nsym;
  h->sym_cap   = from->sym_cap;
  h->work_max  = from->work_max;
  h->full      = from->full;
  h->ninput    = from->ninput;
  h->input_cap = from->input_cap;
  if (from->ninput != 0) {
    h->input = (HolInput *)hol_dup(from->input, from->ninput, from->input_cap, sizeof(HolInput));
  }
  return h;
}

static void hol_free_index(HolIndex *x, u32 n) {
  for (u32 i = 0; i < n; i++) {
    free(x[i].v);
  }
  free(x);
}

static void hol_free(Hol *h) {
  while (h->chunk != NULL) {
    void **c = h->chunk;
    h->chunk = (void **)*c;
    free(c);
  }
  while (h->free_build != NULL || h->ready != NULL) {
    HolBuild **q = h->free_build ? &h->free_build : &h->ready;
    HolBuild  *b = *q;
    *q = b->next;
    free(b);
  }
  hol_split_free(h->split);
  hol_free_index(h->sub, h->nsub);
  hol_free_index(h->atom[0], h->nindex);
  hol_free_index(h->atom[1], h->nindex);
  hol_free_index(h->eq, h->nindex);
  hol_free_index(h->into, h->nindex);
  for (u32 i = 0; i < h->ninput; i++) {
    free(h->input[i].def);
  }
  free(h->input);
  free(h->clause);
  free(h->by_weight.v);
  free(h->by_age.v);
  free(h->act);
  free(h->known);
  free(h->pattern);
  free(h->rule);
  free(h->skolem);
  free(h->sk_next);
  free(h->sk_bucket);
  free(h->shift_memo);
  free(h->inst_memo);
  free(h->nf_stamp);
  free(h->chosen);
  free(h->ground);
  free(h->sub_stamp);
  free(h->sub_memo);
  free(h->unify);
  free(h->step);
  free(h->sym);
  free(h->type);
  free(h->tab);
  free(h->node);
  free(h);
}

static u32 hol_input(Hol *h, HolTm f, const char *name, int goal, int definition) {
  if (h->ninput == h->input_cap) {
    h->input_cap = h->input_cap ? 2 * h->input_cap : 64;
    h->input     = (HolInput *)realloc(h->input, h->input_cap * sizeof(HolInput));
  }
  h->input[h->ninput] = (HolInput){.f = f, .name = name, .goal = (u8)goal, .definition = (u8)definition};
  return h->ninput++;
}

// ---- definitions ----------------------------------------------------

static int hol_mentions(Hol *h, HolTm t, u32 sym) {
  if (h->sub_stamp[t] == h->stamp) {
    return 0;
  }
  h->sub_stamp[t] = h->stamp;
  switch (HK(t)) {
    case HOL_SYM: {
      return HN(t).a == sym || (HSYM(t).def != 0 && hol_mentions(h, HSYM(t).def, sym));
    }
    case HOL_APP: {
      return hol_mentions(h, HN(t).a, sym) || hol_mentions(h, HN(t).b, sym);
    }
    case HOL_LAM: {
      return hol_mentions(h, HN(t).a, sym);
    }
    default: {
      return 0;
    }
  }
}

// Reads ! [Xs] : (c @ Xs = t) as the definition of c by \Xs. t.
static int hol_define(Hol *h, u32 input) {
  HolTm f = h->input[input].f;
  while (HK(f) == HOL_APP && HK(HN(f).a) == HOL_SYM && HSYM(HN(f).a).kind == HOLS_PI) {
    f = HN(f).b;
    if (HK(f) != HOL_LAM) {
      return 0;
    }
    f = HN(f).a;
  }
  int kind = HK(HN(f).head) == HOL_SYM ? HSYM(HN(f).head).kind : HOLS_USER;
  if (HN(f).nargs != 2 || (kind != HOLS_EQ && kind != HOLS_IFF)) {
    return 0;
  }
  for (int k = 0; k < 2; k++) {
    HolTm l = k ? HN(f).b : HN(HN(f).a).b;
    HolTm r = k ? HN(HN(f).a).b : HN(f).b;
    HolTm c = HN(l).head;
    HolTm args[HOL_MAX_ARGS];
    u32   idx[HOL_MAX_ARGS];
    if (HK(l) == HOL_LAM || HK(c) != HOL_SYM || HSYM(c).kind != HOLS_USER || HSYM(c).def != 0) {
      continue;
    }
    u32 n  = hol_args(h, l, args);
    int ok = 1;
    for (u32 i = 0; i < n && ok; i++) {
      ok = HK(args[i]) == HOL_BV;
      for (u32 j = 0; j < i && ok; j++) {
        ok = args[i] != args[j];
      }
      idx[i] = HN(args[i]).a;
    }
    hol_restamp(h);
    ok = ok && !hol_mentions(h, r, HN(c).a);
    hol_restamp(h);
    if (!ok) {
      continue;
    }
    int   bad = 0;
    HolTm d   = hol_abstract(h, r, idx, n, 0, 0, &bad);
    if (bad || h->over) {
      h->over = h->full;
      continue;
    }
    for (u32 i = n; i > 0; i--) {
      d = hol_lam(h, HN(args[i - 1]).ty, d);
    }
    HSYM(c).def       = d;
    HSYM(c).def_input = input;
    return 1;
  }
  return 0;
}

static HolTm hol_delta(Hol *h, HolTm t, HolInput *in) {
  if (h->over) {
    return t;
  }
  if (HK(t) == HOL_SYM) {
    if (HSYM(t).def == 0) {
      return t;
    }
    u32 d = HSYM(t).def_input;
    u32 i = 0;
    while (i < in->ndef && in->def[i] != d) {
      i++;
    }
    if (i == in->ndef) {
      in->def = (u32 *)realloc(in->def, (in->ndef + 1) * sizeof(u32));
      in->def[in->ndef++] = d;
    }
    return hol_delta(h, HSYM(t).def, in);
  }
  if (HK(t) == HOL_VAR || HK(t) == HOL_BV) {
    return t;
  }
  if (h->sub_stamp[t] == h->stamp) {
    return h->sub_memo[t];
  }
  HolTm r;
  if (HK(t) == HOL_APP) {
    HolTm f = hol_delta(h, HN(t).a, in);
    r = hol_app(h, f, hol_delta(h, HN(t).b, in));
  } else {
    r = hol_lam(h, h->type[HN(t).ty].dom, hol_delta(h, HN(t).a, in));
  }
  h->sub_stamp[t] = h->stamp;
  h->sub_memo[t]  = r;
  return r;
}

// ---- premise selection ----------------------------------------------

typedef struct {
  u32 *v;
  u32  n;
  u32  cap;
} HolSyms;

static int hol_timed_out(Hol *h) {
  if (h->stop != NULL && h->stop(h->t_stop)) {
    h->timed = 1;
    h->full  = 1;
  }
  return h->full;
}

static void hol_syms(Hol *h, HolTm t, HolSyms *s) {
  if (h->sub_stamp[t] == h->stamp) {
    return;
  }
  h->sub_stamp[t] = h->stamp;
  if (HK(t) == HOL_SYM) {
    if (HSYM(t).kind == HOLS_USER) {
      if (s->n == s->cap) {
        s->cap = s->cap ? 2 * s->cap : 16;
        s->v   = (u32 *)realloc(s->v, s->cap * sizeof(u32));
      }
      s->v[s->n++] = HN(t).a;
    }
  } else if (HK(t) == HOL_APP || HK(t) == HOL_LAM) {
    hol_syms(h, HN(t).a, s);
    if (HK(t) == HOL_APP) {
      hol_syms(h, HN(t).b, s);
    }
  }
}

// SInE: an axiom joins when a symbol of the selection is among its rarest.
static void hol_premises(Hol *h) {
  u32 depth = h->sine;
  HolSyms *s     = (HolSyms *)calloc(h->ninput, sizeof(HolSyms));
  u8      *in    = (u8 *)calloc(h->nsym, 1);
  int      goals = 0;
  for (u32 i = 1; i < h->nsym; i++) {
    h->sym[i].occ = 0;
  }
  for (u32 i = 0; i < h->ninput; i++) {
    h->input[i].used = !h->input[i].is_def;
    if (h->input[i].used) {
      hol_restamp(h);
      hol_syms(h, h->input[i].g, &s[i]);
      hol_restamp(h);
      for (u32 k = 0; k < s[i].n; k++) {
        h->sym[s[i].v[k]].occ++;
      }
      goals += h->input[i].goal;
    }
  }
  for (u32 i = 0; i < h->ninput && goals; i++) {
    HolInput *p = &h->input[i];
    if (p->used && !p->goal && s[i].n > 0) {
      p->used = 2;
    }
    for (u32 k = 0; p->goal && k < s[i].n; k++) {
      in[s[i].v[k]] = 1;
    }
  }
  for (u32 d = 1; d <= depth && goals; d++) {
    u8 *add = (u8 *)calloc(h->nsym, 1);
    for (u32 i = 0; i < h->ninput; i++) {
      if (h->input[i].used != 2) {
        continue;
      }
      u32 min = ~0u;
      for (u32 k = 0; k < s[i].n; k++) {
        u32 o = h->sym[s[i].v[k]].occ;
        min = o < min ? o : min;
      }
      int hit = 0;
      for (u32 k = 0; k < s[i].n && !hit; k++) {
        hit = in[s[i].v[k]] && 2 * h->sym[s[i].v[k]].occ <= 3 * min;
      }
      if (hit) {
        h->input[i].used = 1;
        for (u32 k = 0; k < s[i].n; k++) {
          add[s[i].v[k]] = 1;
        }
      }
    }
    for (u32 k = 0; k < h->nsym; k++) {
      in[k] |= add[k];
    }
    free(add);
  }
  for (u32 i = 0; i < h->ninput; i++) {
    h->input[i].used = h->input[i].used == 1;
    free(s[i].v);
  }
  free(s);
  free(in);
}

// The selected inputs that are not in the search yet.
static u32 hol_put_inputs(Hol *h) {
  u32 n = 0;
  for (u32 i = 0; i < h->ninput && !h->empty; i++) {
    HolInput *p = &h->input[i];
    if (!p->used || p->put || hol_timed_out(h)) {
      continue;
    }
    HolBuild *b = hol_build(h, HOLR_INPUT);
    b->goal = p->goal;
    hol_lit_add(h, b, p->g, 0, 1);
    hol_prem_add(h, b, HOLP_INPUT, i, NULL, 0);
    for (u32 k = 0; k < p->ndef; k++) {
      hol_prem_add(h, b, HOLP_INPUT, p->def[k], NULL, 0);
    }
    hol_put(h, b);
    p->put = 1;
    n++;
  }
  return n;
}

// The next premises for a search that is out of clauses: one step of the
// selection further, or all when that adds none.
static u32 hol_widen(Hol *h) {
  if (h->sine == 0) {
    return 0;
  }
  h->sine++;
  hol_premises(h);
  u32 n = hol_put_inputs(h);
  if (n == 0) {
    h->sine = 0;
    for (u32 i = 0; i < h->ninput; i++) {
      h->input[i].used = !h->input[i].is_def;
    }
    n = hol_put_inputs(h);
  }
  return n;
}

// ---- goal literals as predicates ------------------------------------

static void hol_pattern_add(Hol *h, HolTm t) {
  for (u32 i = 0; i < h->npattern; i++) {
    if (h->pattern[i] == t) {
      return;
    }
  }
  if (h->npattern < HOL_PATTERNS && !h->over) {
    h->pattern[h->npattern++] = t;
  }
  h->over = h->full;
}

// \x. not p x
static HolTm hol_not_pred(Hol *h, HolTm p) {
  HolTy ty = h->type[HN(p).ty].dom;
  return hol_lam(h, ty, hol_not(h, hol_app(h, hol_shift(h, p, 1, 0), hol_bv(h, 0, ty))));
}

static void hol_patterns(Hol *h) {
  h->pattern = (HolTm *)calloc(HOL_PATTERNS, sizeof(HolTm));
  for (u32 c = 1; c < h->nclause; c++) {
    const HolClause *k = h->clause[c];
    if (!k->goal) {
      continue;
    }
    for (u32 i = 0; i < k->n; i++) {
      HolTm    a   = k->lit[i].t ? hol_eq(h, k->lit[i].s, k->lit[i].t) : k->lit[i].s;
      HolTerms sub = {.n = 0};
      hol_vars(h, a, sub.v, &sub.n, 8);
      if (h->over) {
        h->over = h->full;
        continue;
      }
      hol_subterms(h, a, &sub);
      for (u32 j = 0; j < sub.n && j < 12; j++) {
        HolTy ty = HN(sub.v[j]).ty;
        HolTm p  = hol_replace(h, a, sub.v[j], hol_var(h, HOL_VARS, ty));
        p = hol_lam(h, ty, hol_close_var(h, p, HOL_VARS, 0));
        if (HN(p).nv == 0) {
          hol_pattern_add(h, p);
          hol_pattern_add(h, hol_not_pred(h, p));
        }
        for (u32 q = 0; q < sub.n && q < 12; q++) {
          HolTy tz = HN(sub.v[q]).ty;
          if (q == j || h->npattern > HOL_PATTERNS / 2) {
            continue;
          }
          HolTm z = hol_replace(h, hol_replace(h, a, sub.v[j], hol_var(h, HOL_VARS, ty)), sub.v[q],
                                hol_var(h, HOL_VARS + 1, tz));
          z = hol_lam(h, tz, hol_close_var(h, z, HOL_VARS + 1, 0));
          z = hol_lam(h, ty, hol_close_var(h, z, HOL_VARS, 0));
          if (HN(z).nv == 0) {
            hol_pattern_add(h, z);
          }
        }
      }
    }
  }
}

// ---- printing -------------------------------------------------------

// Terms and clauses in THF syntax for the trace (THVM_TPTP_TRACE=2).
static void hol_show(Hol *h, FILE *f, HolTm t, u32 d) {
  switch (HK(t)) {
    case HOL_VAR: {
      fprintf(f, "X%u", HN(t).a);
      break;
    }
    case HOL_BV: {
      fprintf(f, "Y%d", (int)d - 1 - (int)HN(t).a);
      break;
    }
    case HOL_SYM: {
      static const char *const LOGIC[] = {"",   "$true", "$false", "~",  "&",  "|",
                                          "=>", "<=>",   "=",      "!!", "??", "@+"};
      if (HSYM(t).kind != HOLS_USER) {
        fprintf(f, "%s", LOGIC[HSYM(t).kind]);
      } else if (HSYM(t).name != NULL) {
        fprintf(f, "%s", HSYM(t).name);
      } else {
        fprintf(f, "sk%u", HN(t).a);
      }
      break;
    }
    case HOL_APP: {
      fprintf(f, "(");
      hol_show(h, f, HN(t).a, d);
      fprintf(f, " ");
      hol_show(h, f, HN(t).b, d);
      fprintf(f, ")");
      break;
    }
    default: {
      fprintf(f, "(^Y%u. ", d);
      hol_show(h, f, HN(t).a, d + 1);
      fprintf(f, ")");
      break;
    }
  }
}

static void hol_show_clause(Hol *h, FILE *f, const HolClause *c) {
  fprintf(f, "hol %u %s%s:", c->id, HOL_RULE_NAME[c->rule], c->goal ? " goal" : "");
  for (u32 i = 0; i < c->n; i++) {
    const HolLit *l = &c->lit[i];
    fprintf(f, "%s%s", i ? " | " : " ", !l->pos && l->t == 0 ? "~ " : "");
    hol_show(h, f, l->s, 0);
    if (l->t != 0) {
      fprintf(f, l->pos ? " = " : " != ");
      hol_show(h, f, l->t, 0);
    }
  }
  for (u32 i = 0; i < c->nas; i++) {
    fprintf(f, "%s%s%u", i ? "," : "  <- ", c->as[i] & 1 ? "-" : "", c->as[i] >> 1);
  }
  fprintf(f, "  [");
  for (u32 i = 0; i < c->nprem && i < 12; i++) {
    if (c->prem[i].kind == HOLP_CLAUSE) {
      fprintf(f, " %u", c->prem[i].id);
    }
  }
  fprintf(f, " ]\n");
}

// ---- activation -----------------------------------------------------

static HolBuild *hol_reopen(Hol *h, const HolClause *c) {
  HolBuild *b = hol_build(h, HOLR_SIMPLIFY);
  HolTm     v[HOL_VARS];
  HolTm     vars[HOL_VARS];
  u32       n = 0;
  for (u32 i = 0; i < c->n; i++) {
    hol_lit_add(h, b, c->lit[i].s, c->lit[i].t, c->lit[i].pos);
    hol_vars(h, c->lit[i].s, vars, &n, HOL_VARS);
    if (c->lit[i].t) {
      hol_vars(h, c->lit[i].t, vars, &n, HOL_VARS);
    }
  }
  for (u32 i = 0; i < n; i++) {
    v[HN(vars[i]).a] = vars[i];
  }
  hol_prem_add(h, b, HOLP_CLAUSE, c->id, v, c->nv);
  b->nextv = c->nv;
  b->age   = c->age;
  b->goal  = c->goal;
  b->prim  = c->prim;
  b->dist  = c->dist;
  hol_as_add(h, b, c->as, c->nas);
  return b;
}

// 1 when unit clauses rewrote c, which is out then.
static int hol_resimplify(Hol *h, HolClause *c) {
  h->work = 0;
  HolBuild *b = hol_reopen(h, c);
  b->any_rule = 1;
  if (!hol_simplify_lits(h, b, c->filed ? c->id : ~0u) || h->over) {
    h->over = h->full;
    hol_build_free(h, b);
    return 0;
  }
  b->any_rule = 0;
  hol_retire(h, c, b->as, b->nas);
  hol_put(h, b);
  return 1;
}

// Does t apply a variable? Then an instance may reduce to something larger.
static int hol_applies_var(Hol *h, HolTm t) {
  for (; HN(t).nv != 0 && (HK(t) == HOL_APP || HK(t) == HOL_LAM); t = HN(t).a) {
    if (HK(t) == HOL_APP && (HK(HN(t).head) == HOL_VAR || hol_applies_var(h, HN(t).b))) {
      return 1;
    }
  }
  return 0;
}

static void hol_rule_add(Hol *h, const HolClause *c, HolTm l, HolTm r, int oriented) {
  if (HK(HN(l).head) != HOL_SYM || HK(l) == HOL_LAM) {
    return;
  }
  if (h->nrule + 2 >= h->rule_cap) {
    h->rule_cap *= 2;
    h->rule = (HolRule *)realloc(h->rule, h->rule_cap * sizeof(HolRule));
  }
  u32   k    = ++h->nrule;
  u32  *list = HN(l).nv == 0 ? &h->ground[l] : &HSYM(HN(l).head).rules;
  HolTm last = HK(l) == HOL_APP ? HN(HN(l).b).head : 0;
  last = last != 0 && HK(last) == HOL_SYM && HK(HN(l).b) != HOL_LAM ? last : 0;
  h->rule[k] = (HolRule){l, r, c->id, *list, last, (u8)oriented};
  *list      = k;
}

static void hol_activate(Hol *h, HolClause *c) {
  c->active = 1;
  int again = c->filed;
  if (!again) {
    hol_select(h, c);
    hol_index_clause(h, c);
    c->filed = 1;
  }
  if (h->nact == h->act_cap) {
    h->act_cap = h->act_cap ? 2 * h->act_cap : 1024;
    h->act     = (u32 *)realloc(h->act, h->act_cap * sizeof(u32));
  }
  // A unit that was out gets new rules: terms were found normal without it.
  if (c->n == 1) {
    c->rule_at = h->nrule + 1;
    const HolLit l = c->lit[0];
    if (l.t == 0) {
      hol_rule_add(h, c, l.s, l.pos ? h->tru : h->fls, 1);
    } else if (l.pos) {
      int cmp = hol_cmp(h, l.s, l.t);
      hol_rule_add(h, c, l.s, l.t, cmp == HOL_GT && !hol_applies_var(h, l.t));
      if (cmp != HOL_GT) {
        hol_rule_add(h, c, l.t, l.s, 0);
      }
    }
    c->nrule = h->nrule + 1 - c->rule_at;
  }
  u32 n = 0;
  for (u32 i = 0; i < h->nact && !h->empty; i++) {
    HolClause *d = h->clause[h->act[i]];
    if (d->dead) {
      continue;
    }
    if (HOL_OUT(d) || d == c) {
      h->act[n++] = d->id;
      continue;
    }
    if (c->n <= d->n && (c->bloom & ~d->bloom) == 0) {
      u32 key[HOL_MAX_LITS];
      hol_lit_keys(h, d->lit, d->n, key);
      if (hol_subsumes(h, c, d->lit, key, d->n, d->bloom)) {
        hol_retire(h, d, c->as, c->nas);
        if (d->aside) {
          h->act[n++] = d->id;
        }
        continue;
      }
    }
    if (c->nrule != 0 && !h->full) {
      int hit = 0;
      for (u32 k = c->rule_at; k < c->rule_at + c->nrule; k++) {
        hit |= (hol_bloom(h, h->rule[k].l) & ~d->bloom) == 0;
      }
      if (hit && hol_resimplify(h, d) && d->dead) {
        continue;
      }
    }
    h->act[n++] = d->id;
  }
  if (!h->empty) {
    h->nact = n;
  }
  if (!again) {
    h->act[h->nact++] = c->id;
  }
}

// 1 with the empty clause in h->empty, 0 when no clause is left, -1 when a
// limit ended the search.
static int hol_search(Hol *h, const HolCfg *cfg) {
  h->cfg = cfg;
  h->unify->depth   = cfg->depth;
  h->unify->max_sol = cfg->unifiers;
  h->unify->open    = cfg->open;
  h->unify->ext     = cfg->ext;
  hol_index_fit(h);
  for (u32 i = 0; i < h->ninput && cfg->unfold; i++) {
    HolInput *p = &h->input[i];
    if (!p->goal && (p->definition || cfg->unfold > 1)) {
      p->is_def = (u8)hol_define(h, i);
    }
  }
  h->work_max = 4000000;
  int unfold = cfg->unfold;
  for (u32 i = 0; i < h->ninput; i++) {
    HolInput *p = &h->input[i];
    p->used = !p->is_def;
    if (p->used && unfold) {
      h->work  = 0;
      hol_restamp(h);
      HolTm f = hol_delta(h, p->f, p);
      hol_restamp(h);
      if (h->full) {
        return -1;
      }
      if (h->over) {
        // The unfolded problem is too large: keep the definitions.
        h->over = 0;
        unfold  = 0;
        for (u32 j = 0; j < h->ninput; j++) {
          h->input[j].is_def = 0;
          h->input[j].ndef   = 0;
        }
        for (u32 j = 1; j < h->nsym; j++) {
          h->sym[j].def = 0;
        }
        i = ~0u;
        continue;
      }
      p->g = f;
    } else {
      p->g = p->f;
    }
  }
  h->work_max = 200000;
  h->sine = cfg->sine;
  if (h->sine) {
    hol_premises(h);
  }
  h->nbinder = 1;
  for (u32 i = 1; i < h->nsym; i++) {
    u8 k = h->sym[i].kind;
    if ((k == HOLS_PI || k == HOLS_SIGMA) && h->nbinder < 32) {
      h->binder[h->nbinder++] = h->sym[i].tm;
    }
    h->nchoice |= k == HOLS_CHOICE;
  }
  hol_put_inputs(h);
  if (cfg->ground) {
    return h->empty != 0 || h->instances(h);
  }
  if (cfg->test && hol_tests(h) == 0) {
    return h->empty != 0;
  }
  if (cfg->abstract) {
    hol_patterns(h);
  }
  if (cfg->support) {
    u32 n = h->nclause;
    for (u32 i = 1; i < n && !h->empty; i++) {
      if (!h->clause[i]->goal && !h->clause[i]->dead) {
        hol_activate(h, h->clause[i]);
      }
    }
  }
  if (cfg->split) {
    h->split = hol_split_new();
  }
  u32 turn = 0;
  while (!h->empty) {
    if (cfg->split) {
      hol_split_update(h);
      if (h->empty) {
        break;
      }
    }
    if (hol_timed_out(h) || h->bytes > ((size_t)900 << 20)) {
      return -1;
    }
    u32 span = (u32)cfg->age + cfg->weight;
    HolHeap *q = turn % span < cfg->age ? &h->by_age : &h->by_weight;
    if (q->n == 0) {
      q = q == &h->by_age ? &h->by_weight : &h->by_age;
      if (q->n == 0) {
        if (hol_widen(h) == 0) {
          return h->empty ? 1 : h->full ? -1 : 0;
        }
        continue;
      }
    }
    HolClause *c = h->clause[hol_heap_pop(q)];
    if (HOL_OUT(c) || c->active) {
      c->popped |= !c->active;
      continue;
    }
    turn++;
    if (hol_resimplify(h, c)) {
      continue;
    }
    u32 by = hol_is_subsumed(h, c->lit, c->n, c->bloom, c->id);
    if (by != 0) {
      hol_retire(h, c, h->clause[by]->as, h->clause[by]->nas);
      continue;
    }
    if (cfg->split && hol_split(h, c)) {
      continue;
    }
    h->ngiven++;
    if (h->show) {
      hol_show_clause(h, stderr, c);
    }
    if (cfg->inverse && !c->filed) {
      hol_inverse(h, c);
    }
    hol_activate(h, c);
    if (!h->empty) {
      hol_infer(h, c);
    }
  }
  return 1;
}
