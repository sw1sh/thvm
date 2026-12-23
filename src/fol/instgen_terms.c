// Function terms for the full grounding (src/fol/instgen.c).
//
// The caller chooses ground terms, closed under subterms (FolIgOpts.terms),
// and each becomes a constant of the grounding. A clause is instantiated
// where all its terms are among the chosen ones: a function term with
// variables is a derived variable. It takes the chosen terms of its head in
// turn, which binds the variables below it. Every instance is one of the input
// clause, so a refutation holds for the problem, while a model says nothing.
//
// Under equality the repair of a model adds, for two chosen terms f(s) and
// f(t) with s and t in the same classes but values in different ones, the
// instance s != t | f(s) = f(t).

#define IG_DERIVED 0xFFFFFFFEu  // in place of a derived variable's name

typedef struct {
  u32 lab;
  u32 arity;
  u32 c;                       // the constant of the term
  u32 arg;                     // offset in fa: the arguments' constants
} IgFun;

// A derived variable of a template: v = lab(args), after those in its args.
typedef struct {
  u32 v;
  u32 lab;
  u32 arity;
  u32 arg;                     // offset in da: constants, or IG_VAR | variable
} IgDef;

typedef struct {
  u32 lab, arity;
  u32 n;                       // chosen terms of this head
  u32 ax;                      // the congruence template
} IgFunSym;

typedef struct IgTerms_ {
  IgFun    *fun;
  u32       nfun, fun_cap;
  u32      *fa;
  u32       nfa, fa_cap;
  u32      *tab;               // (lab, arguments) -> fun + 1
  u32       tab_cap;
  IgDef    *def;
  u32       ndef, def_cap;
  u32      *da;
  u32       nda, da_cap;
  u32      *name;              // each template's variables' names, in turn
  u32       nname, name_cap;
  IgFunSym *sym;
  u32       nsym, sym_cap;
  u32      *byterm;            // term -> its index in FolIgOpts.terms + 1
  u32      *funof;             // constant -> its entry in fun + 1
  u8        outside;           // the clause read has a ground term not chosen
} IgTerms;

static void ig_terms_free(IgTerms *x) {
  free(x->fun);
  free(x->fa);
  free(x->tab);
  free(x->def);
  free(x->da);
  free(x->name);
  free(x->byterm);
  free(x->sym);
  free(x->funof);
}

static u32 ig_fun_hash(u32 lab, u32 arity, const u32 *args) {
  return ig_hash(args, arity) ^ (lab * 0x9e3779b9u);
}

static u32 ig_fun_find(const IgTerms *x, u32 lab, u32 arity, const u32 *args) {
  if (x->tab_cap == 0u) {
    return IG_NONE;
  }
  for (u32 s = ig_fun_hash(lab, arity, args) & (x->tab_cap - 1u);; s = (s + 1u) & (x->tab_cap - 1u)) {
    if (x->tab[s] == 0u) {
      return IG_NONE;
    }
    const IgFun *f = &x->fun[x->tab[s] - 1u];
    if (f->lab == lab && f->arity == arity &&
        memcmp(x->fa + f->arg, args, arity * sizeof(u32)) == 0) {
      return f->c;
    }
  }
}

static IgFunSym *ig_fun_sym(IgTerms *x, u32 lab, u32 arity) {
  for (u32 k = 0; k < x->nsym; k++) {
    if (x->sym[k].lab == lab && x->sym[k].arity == arity) {
      return &x->sym[k];
    }
  }
  if (!ig_grow32((void **)&x->sym, &x->sym_cap, (u64)x->nsym + 1u, sizeof(IgFunSym))) {
    return NULL;
  }
  x->sym[x->nsym] = (IgFunSym){ lab, arity, 0u, IG_NONE };
  return &x->sym[x->nsym++];
}

// The constant of a chosen term, or IG_NONE.
static u32 ig_term_const(const FolIg *g, const IgTerms *x, Term t) {
  for (u32 s = (u32)((t * 0x9e3779b97f4a7c15ull) >> 32) & (x->tab_cap - 1u);; s = (s + 1u) & (x->tab_cap - 1u)) {
    if (x->byterm[s] == 0u || g->o.terms[x->byterm[s] - 1u] == t) {
      return x->byterm[s] == 0u ? IG_NONE : x->byterm[s];
    }
  }
}

// The chosen terms as constants, in order: constant 1 + i for term i.
static int ig_terms_new(FolIg *g, IgTerms *x) {
  x->tab_cap = 256u;
  while (x->tab_cap < 2u * (u64)g->o.nterms + 2u) {
    x->tab_cap *= 2u;
  }
  x->tab    = (u32 *)calloc(x->tab_cap, sizeof(u32));
  x->byterm = (u32 *)calloc(x->tab_cap, sizeof(u32));
  x->funof  = (u32 *)calloc(g->o.nterms + 2u, sizeof(u32));
  if (x->tab == NULL || x->byterm == NULL || x->funof == NULL) {
    return ig_fail(g, "out of memory");
  }
  for (u32 i = 0; i < g->o.nterms; i++) {
    Term t  = g->o.terms[i];
    u32  ar = term_ctr_n(t);
    u32  at = (u32)((t * 0x9e3779b97f4a7c15ull) >> 32) & (x->tab_cap - 1u);
    while (x->byterm[at] != 0u) {
      at = (at + 1u) & (x->tab_cap - 1u);
    }
    x->byterm[at] = i + 1u;
    if (ar == 0u) {
      if (ig_const(g, term_ext(t)) != i + 1u) {
        return ig_fail(g, "out of memory");
      }
      continue;
    }
    if (!ig_grow32((void **)&g->clab, &g->const_cap, (u64)g->nconst + 1u, sizeof(u32)) ||
        !ig_grow32((void **)&x->fun, &x->fun_cap, (u64)x->nfun + 1u, sizeof(IgFun)) ||
        !ig_grow32((void **)&x->fa, &x->fa_cap, (u64)x->nfa + ar, sizeof(u32))) {
      return ig_fail(g, "out of memory");
    }
    for (u32 j = 0; j < ar; j++) {
      Term a = term_ctr_at(t, j);
      u32  c = term_ctr_n(a) == 0u ? ig_const(g, term_ext(a)) : ig_term_const(g, x, a);
      if (c == IG_NONE || c > i) {
        return ig_fail(g, "terms not closed under subterms");
      }
      x->fa[x->nfa + j] = c;
    }
    x->fun[x->nfun] = (IgFun){ term_ext(t), ar, g->nconst, x->nfa };
    for (u32 s = ig_fun_hash(term_ext(t), ar, x->fa + x->nfa) & (x->tab_cap - 1u);;
         s = (s + 1u) & (x->tab_cap - 1u)) {
      if (x->tab[s] == 0u) {
        x->tab[s] = ++x->nfun;
        break;
      }
    }
    x->nfa += ar;
    x->funof[g->nconst]  = x->nfun;
    g->clab[g->nconst++] = IG_DERIVED;
    IgFunSym *s = ig_fun_sym(x, term_ext(t), ar);
    if (s == NULL) {
      return ig_fail(g, "out of memory");
    }
    s->n++;
  }
  return 1;
}

// The argument word of x in the template being read: a constant, or
// IG_VAR | variable; IG_NONE with outside set for a ground term not chosen.
static u32 ig_term_word(FolIg *g, u32 t, Term x, u32 *vext, u32 *nvext) {
  IgTerms *w = g->terms;
  if (term_tag(x) == TAG_FVR) {
    u32 e = term_ext(x);
    for (u32 k = 0; k < *nvext; k++) {
      if (vext[k] == e) {
        return IG_VAR | k;
      }
    }
    vext[*nvext] = e;
    return IG_VAR | (*nvext)++;
  }
  if (term_tag(x) != TAG_CTR) {
    return IG_NONE;
  }
  u32 ar = term_ctr_n(x), lab = term_ext(x);
  u32 known = ig_term_const(g, w, x);
  if (known != IG_NONE) {
    return known;
  }
  if (ar == 0u) {
    u32 c = ig_sym_find(g->ch, g->ch_cap, &lab, 1u, g, 0);
    w->outside |= c == IG_NONE;
    return c;
  }
  u32 at = w->nda;
  if (!ig_grow32((void **)&w->da, &w->da_cap, (u64)w->nda + ar, sizeof(u32))) {
    return IG_NONE;
  }
  w->nda += ar;
  int ground = 1;
  for (u32 j = 0; j < ar; j++) {
    u32 a = ig_term_word(g, t, term_ctr_at(x, j), vext, nvext);
    if (a == IG_NONE) {
      return IG_NONE;
    }
    w->da[at + j] = a;
    ground &= (a & IG_VAR) == 0u;
  }
  if (ground) {
    u32 c = ig_fun_find(w, lab, ar, w->da + at);
    w->outside |= c == IG_NONE;
    return c;
  }
  for (u32 k = g->tm[t].def; k < w->ndef; k++) {
    const IgDef *d = &w->def[k];
    if (d->lab == lab && d->arity == ar && memcmp(w->da + d->arg, w->da + at, ar * sizeof(u32)) == 0) {
      return IG_VAR | d->v;
    }
  }
  if (!ig_grow32((void **)&w->def, &w->def_cap, (u64)w->ndef + 1u, sizeof(IgDef))) {
    return IG_NONE;
  }
  w->def[w->ndef++] = (IgDef){ *nvext, lab, ar, at };
  vext[*nvext] = IG_DERIVED;
  return IG_VAR | (*nvext)++;
}

static int  ig_late(FolIg *g);
static int  ig_fact(const FolIg *g, u32 a);
static void ig_join(FolIg *g, IgJoin *j, u32 d);

static const IgDef *ig_def_of(const IgTerms *x, const IgTmpl *tm, u32 v) {
  const IgDef *d = &x->def[tm->def];
  while (d->v != v) {
    d++;
  }
  return d;
}

// Bind v to c, a derived variable with everything below it: 0 when the term c
// does not match.
static int ig_terms_bind(const FolIg *g, IgJoin *j, u32 v, u32 c) {
  const IgTmpl  *tm = &g->tm[j->t];
  const IgTerms *x  = g->terms;
  if (j->asg[v] != IG_NONE) {
    return j->asg[v] == c;
  }
  j->asg[v] = c;
  j->bound[j->nb++] = v;
  if (x->name[tm->name + v] != IG_DERIVED) {
    return 1;
  }
  const IgDef *d = ig_def_of(x, tm, v);
  const IgFun *f = c <= g->o.nterms && x->funof[c] != 0u ? &x->fun[x->funof[c] - 1u] : NULL;
  if (f == NULL || f->lab != d->lab || f->arity != d->arity) {
    return 0;
  }
  for (u32 i = 0; i < d->arity; i++) {
    u32 a = x->da[d->arg + i], b = x->fa[f->arg + i];
    if ((a & IG_VAR) ? !ig_terms_bind(g, j, a & ~IG_VAR, b) : a != b) {
      return 0;
    }
  }
  return 1;
}

static void ig_terms_undo(IgJoin *j, u32 nb) {
  while (j->nb > nb) {
    j->asg[j->bound[--j->nb]] = IG_NONE;
  }
}

// Bind the derived variables from the k-th on, the outer ones first, then the
// guards and the rest.
static void ig_terms_join(FolIg *g, IgJoin *j, u32 k) {
  const IgTmpl  *tm = &g->tm[j->t];
  const IgTerms *x  = g->terms;
  while (k < tm->ndef && j->asg[x->def[tm->def + tm->ndef - 1u - k].v] != IG_NONE) {
    k++;
  }
  if (k == tm->ndef) {
    ig_join(g, j, 0u);
    return;
  }
  const IgDef *d  = &x->def[tm->def + tm->ndef - 1u - k];
  u32          nb = j->nb, args[64], n = 0u;
  while (n < d->arity && n < 64u) {
    u32 a = x->da[d->arg + n];
    a = (a & IG_VAR) ? j->asg[a & ~IG_VAR] : a;
    if (a == IG_NONE) {
      break;
    }
    args[n++] = a;
  }
  if (n == d->arity) {
    u32 c = ig_fun_find(x, d->lab, d->arity, args);
    if (c != IG_NONE && ig_terms_bind(g, j, d->v, c)) {
      ig_terms_join(g, j, k + 1u);
    }
    ig_terms_undo(j, nb);
    return;
  }
  for (u32 i = 0; i < x->nfun && !j->err; i++) {
    if (x->fun[i].lab != d->lab || x->fun[i].arity != d->arity) {
      continue;
    }
    if ((++j->tick & 1023u) == 0u && ig_late(g)) {
      ig_fail(g, "the wall");
      j->err = 1;
      return;
    }
    if (ig_terms_bind(g, j, d->v, x->fun[i].c)) {
      ig_terms_join(g, j, k + 1u);
    }
    ig_terms_undo(j, nb);
  }
}

static void ig_terms_cover(const IgTerms *x, const IgTmpl *tm, u32 v, u8 *cov) {
  if (cov[v]) {
    return;
  }
  cov[v] = 1u;
  if (x->name[tm->name + v] == IG_DERIVED) {
    const IgDef *d = ig_def_of(x, tm, v);
    for (u32 i = 0; i < d->arity; i++) {
      u32 a = x->da[d->arg + i];
      if (a & IG_VAR) {
        ig_terms_cover(x, tm, a & ~IG_VAR, cov);
      }
    }
  }
}

// How many ways the derived variables of tm match, at most; their variables
// are marked in cov.
static double ig_terms_size(const FolIg *g, const IgTmpl *tm, u8 *cov) {
  IgTerms *x = g->terms;
  double   n = 1.0;
  for (u32 k = tm->ndef; k-- > 0u;) {
    const IgDef *d = &x->def[tm->def + k];
    if (!cov[d->v]) {
      const IgFunSym *s = ig_fun_sym(x, d->lab, d->arity);
      n *= s != NULL ? s->n : 0u;
      ig_terms_cover(x, tm, d->v, cov);
    }
  }
  return n;
}

static u32 ig_term_size(Term t) {
  u32 n = 1u;
  for (u32 i = 0; term_tag(t) == TAG_CTR && i < term_ctr_n(t); i++) {
    n += ig_term_size(term_ctr_at(t, i));
  }
  return n;
}

// After template t is read: its variables' names, and an argument word past
// the literals' own for each variable that only occurs below functions, so
// that an instance's arguments give every variable's value.
static int ig_terms_close(FolIg *g, u32 t, const u32 *vext) {
  IgTerms *x  = g->terms;
  IgTmpl  *tm = &g->tm[t];
  tm->ndef = x->ndef - tm->def;
  if (!ig_grow32((void **)&x->name, &x->name_cap, (u64)x->nname + tm->nvars + 1u, sizeof(u32)) ||
      !ig_grow((void **)&g->ta, &g->ta_cap, g->ta_n + tm->nvars, sizeof(u32))) {
    return ig_fail(g, "out of memory");
  }
  memcpy(x->name + x->nname, vext, tm->nvars * sizeof(u32));
  x->nname += tm->nvars;
  for (u32 v = 0; v < tm->nvars && tm->ndef != 0u && tm->src != IG_NONE; v++) {
    u32 k = 0;
    while (k < tm->nargs && g->ta[tm->arg + k] != (IG_VAR | v)) {
      k++;
    }
    if (k == tm->nargs) {
      g->ta[g->ta_n++] = IG_VAR | v;
      tm->nargs++;
    }
  }
  return 1;
}

static FolClause *ig_axiom_clause(u32 n);
static u32        ig_tmpl_new(FolIg *g, const FolClause *fc, u32 src);
static int        ig_tmpl_read(FolIg *g, u32 t, const FolClause *fc, u32 *vext, u32 *nvext);

// The congruence template of each function: x1 != y1 | .. | f(xs) = f(ys).
static int ig_fun_axioms(FolIg *g, u32 eq_lab) {
  IgTerms *x = g->terms;
  for (u32 i = 0; i < x->nsym; i++) {
    u32 lab = x->sym[i].lab, ar = x->sym[i].arity;
    if (ar > 64u) {
      continue;
    }
    FolClause *c = ig_axiom_clause(ar + 1u);
    if (c == NULL) {
      return ig_fail(g, "out of memory");
    }
    Term a[64], b[64];
    for (u32 j = 0; j < ar; j++) {
      a[j] = term_new_fvr(2u * j);
      b[j] = term_new_fvr(2u * j + 1u);
      Term e[2] = { a[j], b[j] };
      c->lits[j] = (FolLit){ term_new_ctr(eq_lab, e, 2u), 1u };
    }
    Term e[2] = { term_new_ctr(lab, a, ar), term_new_ctr(lab, b, ar) };
    c->lits[ar] = (FolLit){ term_new_ctr(eq_lab, e, 2u), 0u };
    u32 vext[2u * 64u + 2u], nv;
    u32 t = ig_tmpl_new(g, c, IG_NONE);
    if (t == IG_NONE || !ig_tmpl_read(g, t, c, vext, &nv)) {
      return ig_fail(g, "out of memory");
    }
    x->sym[i].ax = t;
  }
  return 1;
}

// The congruence instances that the model's classes rep violate.
static void ig_repair_fun(FolIg *g, const u32 *rep, u32 *added, int *err) {
  IgTerms *x    = g->terms;
  u32      cap  = x->tab_cap;
  u32     *slot = (u32 *)calloc(cap, sizeof(u32));
  if (slot == NULL) {
    *err = 1;
    return;
  }
  for (u32 i = 0; i < x->nfun && !*err; i++) {
    const IgFun *f = &x->fun[i];
    u32          key[64], args[2u * 64u + 2u];
    if (f->arity > 64u) {
      continue;
    }
    for (u32 j = 0; j < f->arity; j++) {
      key[j] = rep[x->fa[f->arg + j]];
    }
    u32 s = ig_fun_hash(f->lab, f->arity, key) & (cap - 1u);
    for (; slot[s] != 0u; s = (s + 1u) & (cap - 1u)) {
      const IgFun *e = &x->fun[slot[s] - 1u];
      u32          j = 0;
      while (e->lab == f->lab && e->arity == f->arity && j < f->arity &&
             rep[x->fa[e->arg + j]] == key[j]) {
        j++;
      }
      if (e->lab != f->lab || e->arity != f->arity || j < f->arity) {
        continue;
      }
      if (rep[e->c] != rep[f->c]) {
        for (j = 0; j < f->arity; j++) {
          args[2u * j]      = x->fa[e->arg + j];
          args[2u * j + 1u] = x->fa[f->arg + j];
        }
        args[2u * j]      = e->c;
        args[2u * j + 1u] = f->c;
        if (ig_add(g, ig_fun_sym(x, f->lab, f->arity)->ax, args, 0u, err, 1) != IG_NONE) {
          (*added)++;
        }
      }
      break;
    }
    if (slot[s] == 0u) {
      slot[s] = i + 1u;
    }
  }
  free(slot);
}
