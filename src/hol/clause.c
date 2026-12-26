// ===================================================================
// Clauses: building, clausifying and simplifying
// ===================================================================
//
// A literal is an equation s = t between terms of one type, or an atom s
// (t = 0). hol_put takes a conclusion's literals as an inference wrote them
// and works them into clauses: connectives and quantifiers at the top of an
// atom are taken apart (Vampire's Inferences/HOL/CNFOnTheFly.cpp), a negative
// equation of functions gets a Skolem argument, variables that occur only as
// the heads of atoms are eliminated, and unit clauses rewrite the rest.
//
// Each clause keeps its premises with the terms put for their variables, so
// a step can be checked on instances alone. A Skolem constant stands for a
// witness of one predicate: HolSkolem's axiom is ! [Vs, X] : (P @ X =>
// P @ (sk @ Vs)), Vs the free variables of P. That of a name is
// ! [Vs] : ((name @ Vs) = P).

enum { HOL_MAX_AS = 512, HOL_MAX_LITS = 96, HOL_MAX_PREMS = 1536, HOL_MAX_TERMS = 4096, HOL_VARS = 256 };

// HOLP_HINT holds a predicate p and a term t: !! p => p t, and p t => ?? p.
// HOLP_CHOICE holds p and t: p t => p (choice p).
enum { HOLP_CLAUSE, HOLP_INPUT, HOLP_SKOLEM, HOLP_HINT, HOLP_CHOICE };

enum { HOLR_INPUT, HOLR_RESOLVE, HOLR_SUPERPOSE, HOLR_EQ_RESOLVE, HOLR_FACTOR, HOLR_EQ_FACTOR,
       HOLR_INSTANCE, HOLR_CHOICE, HOLR_SIMPLIFY, HOLR_INVERSE, HOLR_COMPONENT, HOLR_NO_MODEL,
       HOLR_FLEX, HOLR_ARGUMENT, HOLR_TEST };

static const char *const HOL_RULE_NAME[] = {
  "ho_clausify", "ho_resolution", "ho_superposition", "ho_equality_resolution", "ho_factoring",
  "ho_equality_factoring", "ho_instance", "ho_choice", "ho_simplify", "ho_inverse",
  "ho_component", "ho_no_model", "ho_flex", "ho_argument_congruence", "ho_if_then_else",
};

typedef struct {
  HolTm s, t;
  u8    pos;
} HolLit;

typedef struct {
  u32 id;     // clause, input or Skolem axiom
  u32 at;     // its first binding in the build's or clause's terms
  u16 n;
  u8  kind;
} HolPrem;

struct HolBuild {
  HolLit    lit[HOL_MAX_LITS];
  HolPrem   prem[HOL_MAX_PREMS];
  HolTm     term[HOL_MAX_TERMS];
  u32       as[HOL_MAX_AS];  // the assumptions, in order (src/hol/split.c)
  u32       nas;
  u32       n;
  u32       nprem;
  u32       nterm;
  u32       nextv;
  u32       age;
  u8        rule;
  u8        goal;
  u8        prim;     // primitive instantiations behind it
  u8        dist;     // steps from the goal
  u8        any_rule; // rewrite with units under further assumptions too
  HolBuild *next;
};

struct HolClause {
  u32      id;
  u32      n;
  u32      weight;
  u32      age;
  u32      nprem;
  u64      sel;       // eligible literals
  u64      bloom;     // symbols
  HolPrem *prem;
  HolTm   *term;
  u32     *as;        // assumptions
  u32      nas;
  u32      off;       // those that do not hold now
  u32      rule_at;   // its rewrite rules
  u32      nrule;
  u8       nv;
  u8       rule;
  u8       goal;
  u8       prim;
  u8       dist;
  u8       active;
  u8       dead;
  u8       aside;     // replaced for as long as other assumptions hold
  u8       popped;    // left the queue while it was out
  u8       filed;     // in the indices
  HolLit   lit[];
};

#define HOL_OUT(c) (((c)->dead | (c)->aside | (c)->off) != 0)

struct HolSkolem {
  HolTm key;         // the predicate, its free variables 0, 1, ...
  u8    named;       // the constant names the formula key, not a witness of it
  u8    given[2];    // its definition was put into clauses, by sign
  u32   sym;
  u32   n;
  HolTm var[16];
};

struct HolRule {
  HolTm l, r;
  u32   cl;
  u32   next;
  HolTm last;      // the head of l's last argument when it is a symbol, or 0
  u8    oriented;
};

static void *hol_alloc(Hol *h, size_t n) {
  n = (n + 7) & ~(size_t)7;
  if (h->chunk == NULL || h->chunk_n + n > HOL_CHUNK) {
    size_t  size = n > HOL_CHUNK ? n : HOL_CHUNK;
    void  **c    = (void **)malloc(sizeof(void *) + size);
    *c = h->chunk;
    h->chunk   = c;
    h->chunk_n = 0;
    h->bytes  += size;
  }
  void *p = (char *)(h->chunk + 1) + h->chunk_n;
  h->chunk_n += n;
  return p;
}

static HolBuild *hol_build(Hol *h, u8 rule) {
  HolBuild *b = h->free_build;
  if (b != NULL) {
    h->free_build = b->next;
  } else {
    b = (HolBuild *)malloc(sizeof(HolBuild));
  }
  b->n = b->nprem = b->nterm = b->nextv = b->age = b->nas = 0;
  b->rule = rule;
  b->goal = b->prim = b->any_rule = 0;
  b->dist = 255;
  b->next = NULL;
  return b;
}

static void hol_build_free(Hol *h, HolBuild *b) {
  b->next = h->free_build;
  h->free_build = b;
}

static HolBuild *hol_build_copy(Hol *h, const HolBuild *a) {
  HolBuild *b = hol_build(h, a->rule);
  memcpy(b->lit, a->lit, a->n * sizeof(HolLit));
  memcpy(b->prem, a->prem, a->nprem * sizeof(HolPrem));
  memcpy(b->term, a->term, a->nterm * sizeof(HolTm));
  memcpy(b->as, a->as, a->nas * sizeof(u32));
  b->nas   = a->nas;
  b->n     = a->n;
  b->nprem = a->nprem;
  b->nterm = a->nterm;
  b->nextv = a->nextv;
  b->age   = a->age;
  b->goal  = a->goal;
  b->prim  = a->prim;
  b->dist  = a->dist;
  return b;
}

static void hol_lit_add(Hol *h, HolBuild *b, HolTm s, HolTm t, int pos) {
  if (b->n == HOL_MAX_LITS) {
    hol_over(h, __LINE__);
    return;
  }
  b->lit[b->n++] = (HolLit){s, t, (u8)pos};
}

static void hol_prem_add(Hol *h, HolBuild *b, u8 kind, u32 id, const HolTm *terms, u32 n) {
  if (b->nprem == HOL_MAX_PREMS || b->nterm + n > HOL_MAX_TERMS) {
    hol_over(h, __LINE__);
    return;
  }
  b->prem[b->nprem++] = (HolPrem){id, b->nterm, (u16)n, kind};
  memcpy(b->term + b->nterm, terms, n * sizeof(HolTm));
  b->nterm += n;
}

static void hol_lit_del(HolBuild *b, u32 i) {
  b->lit[i] = b->lit[--b->n];
}

static void hol_build_put(Hol *h, HolBuild *b, u32 v, HolTm t) {
  hol_bind(h, v, t);
  for (u32 i = 0; i < b->n; i++) {
    b->lit[i].s = hol_sub(h, b->lit[i].s);
    b->lit[i].t = b->lit[i].t ? hol_sub(h, b->lit[i].t) : 0;
  }
  for (u32 i = 0; i < b->nterm; i++) {
    b->term[i] = hol_sub(h, b->term[i]);
  }
  hol_bind(h, v, 0);
}

// A new variable that p holds of when all things have p.
static HolTm hol_hint_var(Hol *h, HolBuild *b, HolTm p) {
  HolTm v[2] = {p, hol_var(h, b->nextv++, h->type[HN(p).ty].dom)};
  hol_prem_add(h, b, HOLP_HINT, 0, v, 2);
  return v[1];
}

// The Skolem term for a witness of the predicate p.
// The new constant of type ty that p stands behind, on p's variables.
static HolTm hol_introduce(Hol *h, HolBuild *b, HolTm p, HolTy ty, u8 named) {
  HolTm vars[16];
  HolTm map[HOL_MAX_VAR];
  u32   n = 0;
  hol_vars(h, p, vars, &n, 16);
  if (h->over) {
    return p;
  }
  HolTm key = p;
  if (n > 0) {
    memset(map, 0, HN(p).nv * sizeof(HolTm));
    for (u32 i = 0; i < n; i++) {
      map[HN(vars[i]).a] = hol_var(h, i, HN(vars[i]).ty);
    }
    key = hol_map(h, p, map, HN(p).nv);
  }
  u32 k = 0;
  u32 q = hol_hash(9, key, named, 0) & (HOL_CACHE - 1);
  for (k = h->sk_bucket[q]; k != 0 && (h->skolem[k].key != key || h->skolem[k].named != named);
       k = h->sk_next[k]) {
  }
  if (k == 0) {
    if (h->nskolem == h->skolem_cap) {
      h->skolem_cap *= 2;
      h->skolem  = (HolSkolem *)realloc(h->skolem, h->skolem_cap * sizeof(HolSkolem));
      h->sk_next = (u32 *)realloc(h->sk_next, h->skolem_cap * sizeof(u32));
    }
    k = h->nskolem++;
    for (u32 i = n; i > 0; i--) {
      ty = hol_type(h, HN(vars[i - 1]).ty, ty, NULL);
    }
    HolSkolem *s = &h->skolem[k];
    *s = (HolSkolem){.key = key, .n = n, .named = named};
    for (u32 i = 0; i < n; i++) {
      s->var[i] = map[HN(vars[i]).a];
    }
    s->sym = hol_sym(h, NULL, ty, HOLS_USER);
    h->sym[s->sym].skolem = 1;
    h->sk_next[k]   = h->sk_bucket[q];
    h->sk_bucket[q] = k;
  }
  HolTm t = h->sym[h->skolem[k].sym].tm;
  for (u32 i = 0; i < n; i++) {
    t = hol_app(h, t, vars[i]);
  }
  hol_prem_add(h, b, HOLP_SKOLEM, k, vars, n);
  return t;
}

static HolTm hol_skolem(Hol *h, HolBuild *b, HolTm p) {
  return hol_introduce(h, b, p, h->type[HN(p).ty].dom, 0);
}

// ---- naming ---------------------------------------------------------

typedef struct {
  u32 n[2];  // clauses of the negated formula and of the formula
} HolCount;

enum { HOL_COUNT_MAX = 1 << 12 };

static HolCount hol_count_pair(HolCount a, HolCount b, int both) {
  HolCount c;
  for (int s = 0; s < 2; s++) {
    c.n[s] = both == s ? a.n[s] + b.n[s] : a.n[s] * b.n[s];
    c.n[s] = c.n[s] < HOL_COUNT_MAX ? c.n[s] : HOL_COUNT_MAX;
  }
  return c;
}

// How many clauses hol_clausify makes of t, for either sign.
static HolCount hol_count(Hol *h, HolTm t, u32 *left) {
  HolCount one = {{1, 1}};
  if (HK(t) != HOL_APP || HK(HN(t).head) != HOL_SYM || *left == 0) {
    return one;
  }
  --*left;
  int   kind = HSYM(HN(t).head).kind;
  HolTm y    = HN(t).b;
  if (kind == HOLS_NOT || ((kind == HOLS_PI || kind == HOLS_SIGMA) && HK(y) == HOL_LAM)) {
    HolCount c = hol_count(h, kind == HOLS_NOT ? y : HN(y).a, left);
    return kind == HOLS_NOT ? (HolCount){{c.n[1], c.n[0]}} : c;
  }
  if (HN(t).nargs != 2 || HN(y).ty != h->o || kind == HOLS_USER) {
    return one;
  }
  HolCount a = hol_count(h, HN(HN(t).a).b, left);
  HolCount b = hol_count(h, y, left);
  HolCount na = {{a.n[1], a.n[0]}};
  switch (kind) {
    case HOLS_AND: {
      return hol_count_pair(a, b, 1);
    }
    case HOLS_OR: {
      return hol_count_pair(a, b, 0);
    }
    case HOLS_IMP: {
      return hol_count_pair(na, b, 0);
    }
    case HOLS_IFF:
    case HOLS_EQ: {
      HolCount nb = {{b.n[1], b.n[0]}};
      return hol_count_pair(hol_count_pair(a, nb, 0), hol_count_pair(na, b, 0), 1);
    }
    default: {
      return one;
    }
  }
}

// Literal i is about to split its clause: 1 when a name took its place, as
// the clauses of the other literals would be too many times those of i. The
// name's definition goes to h->pending in the direction that i needs.
static int hol_name_lit(Hol *h, HolBuild *b, u32 i) {
  if (h->cfg->naming == 0 || b->n < 2) {
    return 0;
  }
  u32 rest = 1;
  u32 own  = 1;
  for (u32 j = 0; j < b->n && rest < HOL_COUNT_MAX; j++) {
    u32 left = 4000;
    u32 n    = b->lit[j].t ? 1 : hol_count(h, b->lit[j].s, &left).n[b->lit[j].pos];
    if (j == i) {
      own = n;
    } else {
      rest *= n;
    }
  }
  if (rest < 2 || own < 2 || rest * own <= h->cfg->naming) {
    return 0;
  }
  HolLit l = b->lit[i];
  HolTm  d = hol_introduce(h, b, l.s, h->o, 1);
  if (h->over) {
    return 0;
  }
  b->lit[i].s  = d;
  HolSkolem *s = &h->skolem[b->prem[b->nprem - 1].id];
  if (!s->given[l.pos]) {
    s->given[l.pos] = 1;
    HolBuild *c = hol_build(h, HOLR_INPUT);
    c->goal  = b->goal;
    c->dist  = b->dist;
    c->age   = b->age;
    c->nextv = b->nextv;
    const HolPrem *p = &b->prem[b->nprem - 1];
    hol_prem_add(h, c, HOLP_SKOLEM, p->id, &b->term[p->at], p->n);
    hol_lit_add(h, c, d, 0, !l.pos);
    hol_lit_add(h, c, l.s, 0, l.pos);
    c->next    = h->pending;
    h->pending = c;
  }
  return 1;
}

// ---- matching and rewriting -----------------------------------------

typedef struct {
  u32 var[HOL_VARS];
  u32 n;
} HolTrail;

static void hol_unmatch(Hol *h, HolTrail *m, u32 mark) {
  while (m->n > mark) {
    h->mbind[m->var[--m->n]] = 0;
  }
}

// Extends the match of the pattern p, its variables bound to closed terms.
static int hol_match(Hol *h, HolTm p, HolTm t, HolTrail *m) {
  while (HN(p).nv != 0) {
    if (HN(p).ty != HN(t).ty) {
      return 0;
    }
    if (HK(p) == HOL_VAR) {
      HolTm b = h->mbind[HN(p).a];
      if (b != 0) {
        return b == t;
      }
      if (HN(t).loose != 0) {
        return 0;
      }
      h->mbind[HN(p).a] = t;
      m->var[m->n++]    = HN(p).a;
      return 1;
    }
    if (HK(p) != HK(t)) {
      return 0;
    }
    if (HK(p) == HOL_APP) {
      if (HN(p).weight > HN(t).weight || !hol_match(h, HN(p).b, HN(t).b, m)) {
        return 0;
      }
    }
    p = HN(p).a;
    t = HN(t).a;
  }
  return p == t;
}

static int  hol_as_within(const u32 *a, u32 na, const u32 *b, u32 nb);
static void hol_as_add(Hol *h, HolBuild *b, const u32 *a, u32 na);

// Is top smaller once s stands for its function part t? The arguments of a
// function s = X or s = \x. .. may come up any number of times.
static int hol_shrinks(Hol *h, HolTm top, HolTm t, HolTm s) {
  HolTm args[HOL_MAX_ARGS];
  u32   n = hol_args(h, top, args);
  if (HK(HN(s).head) == HOL_VAR) {
    return 0;
  }
  for (u32 i = HN(t).nargs; i < n; i++) {
    s = hol_app(h, s, args[i]);
  }
  return hol_cmp(h, top, s) == HOL_GT;
}

// t rewritten once by a rule newer than seen: 0 when none applies, t when b
// has no room for the premise. Apart from hol_rewrite for its large frame.
__attribute__((noinline))
static HolTm hol_rule_step(Hol *h, HolTm t, HolBuild *b, u32 self, HolTm top, u32 seen) {
  HolTm hd = HN(t).head;
  if (HN(t).loose == 0 && HK(hd) == HOL_SYM && HK(t) != HOL_LAM) {
    HolTm last   = HK(t) == HOL_APP ? HN(HN(t).b).head : 0;
    int   ground = h->ground[t] > seen;
    for (u32 k = ground ? h->ground[t] : HSYM(hd).rules;; k = h->rule[k].next) {
      if (k <= seen) {
        if (!ground) {
          break;
        }
        ground = 0;
        k = HSYM(hd).rules;
        if (k <= seen) {
          break;
        }
      }
      const HolRule *q = &h->rule[k];
      if ((q->last != 0 && q->last != last) || q->cl == self || HN(q->l).nargs != HN(t).nargs ||
          HN(q->l).weight > HN(t).weight) {
        continue;
      }
      const HolClause *c = h->clause[q->cl];
      if (HOL_OUT(c) || k < c->rule_at) {
        continue;
      }
      HolTrail m = {.n = 0};
      if (!hol_match(h, q->l, t, &m)) {
        hol_unmatch(h, &m, 0);
        continue;
      }
      if (!b->any_rule && !hol_as_within(c->as, c->nas, b->as, b->nas)) {
        h->nheld++;
        hol_unmatch(h, &m, 0);
        continue;
      }
      u32   nv = c->nv;
      HolTm map[HOL_VARS];
      int   ok = 1;
      for (u32 i = 0; i < nv; i++) {
        map[i] = h->mbind[i];
        ok &= map[i] != 0 || q->oriented;
      }
      hol_unmatch(h, &m, 0);
      if (!ok) {
        continue;
      }
      HolTm s = hol_map(h, q->r, map, nv);
      if (!q->oriented && hol_cmp(h, t, s) != HOL_GT) {
        continue;
      }
      if (top && HN(t).nargs > 0 && (HK(s) == HOL_LAM || HK(HN(s).head) == HOL_VAR) &&
          !hol_shrinks(h, top, t, s)) {
        h->nheld++;
        continue;
      }
      if (b->nprem + 4 >= HOL_MAX_PREMS || b->nterm + nv + 8 > HOL_MAX_TERMS || h->over) {
        return t;
      }
      for (u32 i = 0; i < nv; i++) {
        map[i] = map[i] != 0 ? map[i] : h->tru;
      }
      hol_prem_add(h, b, HOLP_CLAUSE, q->cl, map, nv);
      hol_as_add(h, b, c->as, c->nas);
      h->nrewrite++;
      return s;
    }
  }
  return 0;
}

// t in normal form, with the rules used among b's premises. When t is the
// function part of a larger application, top is that application.
static HolTm hol_rewrite(Hol *h, HolTm t, HolBuild *b, u32 self, HolTm top) {
  // t is in normal form for the rules up to this one.
  u32 seen = h->nf_stamp[t];
  if (seen == h->nrule || h->over) {
    return t;
  }
  u32 held = h->nheld;
  HolTm r = t;
  if (HK(t) == HOL_APP) {
    HolTm f = hol_rewrite(h, HN(t).a, b, self, top ? top : t);
    HolTm x = hol_rewrite(h, HN(t).b, b, self, 0);
    if (f != HN(t).a || x != HN(t).b) {
      r = hol_app(h, f, x);
      return top ? r : hol_rewrite(h, r, b, self, 0);
    }
  } else if (HK(t) == HOL_LAM) {
    HolTm x = hol_rewrite(h, HN(t).a, b, self, 0);
    if (x != HN(t).a) {
      r = hol_lam(h, h->type[HN(t).ty].dom, x);
      return hol_rewrite(h, r, b, self, 0);
    }
  }
  HolTm s = hol_rule_step(h, t, b, self, top, seen);
  if (s != 0) {
    return s == t || top ? s : hol_rewrite(h, s, b, self, 0);
  }
  if (self == ~0u && held == h->nheld && !h->over) {
    h->nf_stamp[t] = h->nrule;
  }
  return t;
}

// ---- subsumption ----------------------------------------------------

static u64 hol_bloom(Hol *h, HolTm t) {
  u64 m = 0;
  for (;;) {
    switch (HK(t)) {
      case HOL_SYM: {
        return m | 1ull << (HN(t).a * 0x9e3779b1u >> 26);
      }
      case HOL_APP: {
        m |= hol_bloom(h, HN(t).b);
        t = HN(t).a;
        break;
      }
      case HOL_LAM: {
        t = HN(t).a;
        break;
      }
      default: {
        return m;
      }
    }
  }
}

static int hol_lit_match(Hol *h, const HolLit *p, const HolLit *l, int flip, HolTrail *m) {
  if (p->pos != l->pos || (p->t == 0) != (l->t == 0)) {
    return 0;
  }
  if (p->t == 0) {
    return !flip && hol_match(h, p->s, l->s, m);
  }
  return hol_match(h, p->s, flip ? l->t : l->s, m) && hol_match(h, p->t, flip ? l->s : l->t, m);
}

// The bucket of a literal: its sign and the head symbol of an atom, 0 and 1
// for an atom with a variable at its head.
static u32 hol_lit_key(Hol *h, const HolLit *l) {
  if (l->t != 0) {
    return 2 + l->pos;
  }
  HolTm hd = HN(l->s).head;
  return HK(hd) == HOL_SYM ? 2 * (HN(hd).a + 2) + l->pos : l->pos;
}

static int hol_subsume_from(Hol *h, const HolClause *c, u32 i, const HolLit *lit, const u32 *key, u32 n,
                            u64 used, HolTrail *m, int *fuel) {
  if (i == c->n) {
    return 1;
  }
  u32 k = hol_lit_key(h, &c->lit[i]);
  for (u32 j = 0; j < n; j++) {
    if ((used >> j & 1) || (k > 1 ? k != key[j] : ((k ^ key[j]) & 1) != 0 || lit[j].t != 0)) {
      continue;
    }
    for (int flip = 0; flip < (lit[j].t != 0 ? 2 : 1); flip++) {
      u32 mark = m->n;
      if (--*fuel < 0) {
        return 0;
      }
      if (hol_lit_match(h, &c->lit[i], &lit[j], flip, m) &&
          hol_subsume_from(h, c, i + 1, lit, key, n, used | 1ull << j, m, fuel)) {
        return 1;
      }
      hol_unmatch(h, m, mark);
    }
  }
  return 0;
}

static int hol_subsumes(Hol *h, const HolClause *c, const HolLit *lit, const u32 *key, u32 n, u64 bloom) {
  if (c->n > n || n > 64 || (c->bloom & ~bloom) != 0 || HOL_OUT(c)) {
    return 0;
  }
  for (u32 i = 0; i < c->n; i++) {
    u32 k  = hol_lit_key(h, &c->lit[i]);
    int ok = k <= 1;
    for (u32 j = 0; j < n && !ok; j++) {
      ok = key[j] == k;
    }
    if (!ok) {
      return 0;
    }
  }
  HolTrail m = {.n = 0};
  int      fuel = 300;
  int      r = hol_subsume_from(h, c, 0, lit, key, n, 0, &m, &fuel);
  hol_unmatch(h, &m, 0);
  return r;
}

static void hol_lit_keys(Hol *h, const HolLit *lit, u32 n, u32 *key) {
  for (u32 i = 0; i < n; i++) {
    key[i] = hol_lit_key(h, &lit[i]);
  }
}

// The active clause that has these literals among its instances, or 0. The
// active clauses are filed under the largest key of their literals.
static u32 hol_is_subsumed(Hol *h, const HolLit *lit, u32 n, u64 bloom, u32 self) {
  u32 key[HOL_MAX_LITS + 2];
  hol_lit_keys(h, lit, n, key);
  key[n]     = 0;
  key[n + 1] = 1;
  for (u32 i = 0; i < n + 2; i++) {
    int seen = key[i] >= h->nsub;
    for (u32 j = 0; j < i && !seen; j++) {
      seen = key[j] == key[i];
    }
    if (seen) {
      continue;
    }
    const HolIndex *x = &h->sub[key[i]];
    for (u32 e = 0; e < x->n; e++) {
      if (x->v[e].cl != self && hol_subsumes(h, h->clause[x->v[e].cl], lit, key, n, bloom)) {
        return x->v[e].cl;
      }
    }
  }
  return 0;
}

// 1 when a clause of the same literals and assumptions was stored before.
static int hol_is_known(Hol *h, const HolLit *lit, u32 n, const u32 *as, u32 nas) {
  u64 k = n;
  for (u32 i = 0; i < nas; i++) {
    k = (k ^ as[i]) * 0x94d049bb133111ebull;
    k ^= k >> 31;
  }
  for (u32 i = 0; i < n; i++) {
    u64 x = ((u64)lit[i].s << 33 | (u64)lit[i].t << 1 | lit[i].pos) * 0x9e3779b97f4a7c15ull;
    k += (x ^ x >> 32) * 0x94d049bb133111ebull;
  }
  k |= 1;
  if (2 * h->nknown >= h->known_cap) {
    u32  cap = h->known_cap ? 2 * h->known_cap : 1u << 14;
    u64 *v   = (u64 *)calloc(cap, sizeof(u64));
    for (u32 i = 0; i < h->known_cap; i++) {
      if (h->known[i] != 0) {
        u32 p = (u32)(h->known[i] >> 20) & (cap - 1);
        while (v[p] != 0) {
          p = (p + 1) & (cap - 1);
        }
        v[p] = h->known[i];
      }
    }
    free(h->known);
    h->known     = v;
    h->known_cap = cap;
  }
  u32 p = (u32)(k >> 20) & (h->known_cap - 1);
  while (h->known[p] != 0) {
    if (h->known[p] == k) {
      return 1;
    }
    p = (p + 1) & (h->known_cap - 1);
  }
  h->known[p] = k;
  h->nknown++;
  return 0;
}

// ---- clausification -------------------------------------------------

// Takes the premises' variable number v out: 1 when it occurs in the build
// only as the head of atoms, collecting them.
static int hol_pure_head(Hol *h, const HolBuild *b, u32 v, u32 *pos, u32 *npos, u32 *neg, u32 *nneg) {
  *npos = *nneg = 0;
  for (u32 i = 0; i < b->n; i++) {
    const HolLit *l = &b->lit[i];
    HolTm         s = l->s;
    if (l->t == 0 && HK(HN(s).head) == HOL_VAR && HN(HN(s).head).a == v) {
      for (; HK(s) == HOL_APP; s = HN(s).a) {
        if (hol_occurs(h, HN(s).b, v)) {
          return 0;
        }
      }
      if (l->pos) {
        pos[(*npos)++] = i;
      } else {
        neg[(*nneg)++] = i;
      }
    } else if (hol_occurs(h, s, v) || (l->t != 0 && hol_occurs(h, l->t, v))) {
      return 0;
    }
  }
  return 1;
}

// \x1 .. xn. body for the types of the arguments of s.
static HolTm hol_lam_args(Hol *h, HolTm s, HolTm body) {
  for (; HK(s) == HOL_APP; s = HN(s).a) {
    body = hol_lam(h, HN(HN(s).b).ty, body);
  }
  return body;
}

// Leibniz equality: a head variable with one negative atom X a is
// instantiated with \x. x = a, one positive atom X b with \x. x != b, and one
// of a single sign with a truth value. Each instance implies the clause.
static int hol_elim_heads(Hol *h, HolBuild *b) {
  for (u32 i = 0; i < b->n; i++) {
    HolTm s  = b->lit[i].s;
    HolTm hd = HN(s).head;
    if (b->lit[i].t != 0 || HK(hd) != HOL_VAR) {
      continue;
    }
    u32 v = HN(hd).a;
    if (s == hd) {
      hol_build_put(h, b, v, b->lit[i].pos ? h->fls : h->tru);
      return 1;
    }
    u32 pos[HOL_MAX_LITS], neg[HOL_MAX_LITS], np, nn;
    if (!hol_pure_head(h, b, v, pos, &np, neg, &nn)) {
      continue;
    }
    HolTm body;
    if (np == 0 || nn == 0) {
      body = nn == 0 ? h->fls : h->tru;
    } else if (nn == 1 || np == 1) {
      HolTm args[HOL_MAX_ARGS];
      HolTm a = b->lit[nn == 1 ? neg[0] : pos[0]].s;
      u32   n = hol_args(h, a, args);
      body = h->tru;
      for (u32 j = 0; j < n; j++) {
        HolTm e = hol_eq(h, hol_bv(h, n - 1 - j, HN(args[j]).ty), hol_shift(h, args[j], (int)n, 0));
        body = hol_app2(h, h->conj, body, e);
      }
      body = nn == 1 ? body : hol_not(h, body);
    } else {
      continue;
    }
    hol_build_put(h, b, v, hol_lam_args(h, s, body));
    return 1;
  }
  return 0;
}

// A closed Boolean subterm, below a non-logical symbol, that is no variable
// and no truth value.
static HolTm hol_bool_subterm(Hol *h, HolTm t, int top) {
  if (HK(t) == HOL_LAM) {
    return 0;
  }
  if (!top && HN(t).ty == h->o && HN(t).loose == 0 && HK(HN(t).head) == HOL_SYM && t != h->tru &&
      t != h->fls) {
    return t;
  }
  for (; HK(t) == HOL_APP; t = HN(t).a) {
    HolTm r = hol_bool_subterm(h, HN(t).b, 0);
    if (r != 0) {
      return r;
    }
  }
  return 0;
}

// Both parts of a clause that a connective split: c is worked off first.
static void hol_put_split(Hol *h, HolBuild *b, HolBuild *c) {
  if (h->over) {
    h->over = h->full;
    h->ndropped++;
    hol_build_free(h, b);
    hol_build_free(h, c);
    return;
  }
  b->next    = h->pending;
  c->next    = b;
  h->pending = c;
}

static int hol_symbol_kind(Hol *h, HolTm t) {
  HolTm hd = HN(t).head;
  return HK(hd) == HOL_SYM ? HSYM(hd).kind : HOLS_USER;
}

// One pass over the literals: 1 when the build changed, 2 when it was
// split or dropped (and freed), 0 when every literal is in normal form.
static int hol_clausify(Hol *h, HolBuild *b) {
  for (u32 i = 0; i < b->n; i++) {
    HolLit *l = &b->lit[i];
    if (l->t != 0) {
      if (l->s == l->t) {
        if (l->pos) {
          hol_build_free(h, b);
          return 2;
        }
        hol_lit_del(b, i);
        return 1;
      }
      HolTy ty = HN(l->s).ty;
      if (ty == h->o) {
        l->s = hol_app2(h, h->iff, l->s, l->t);
        l->t = 0;
        return 1;
      }
      if (HARROW(ty) && (!l->pos || HK(l->s) == HOL_LAM || HK(l->t) == HOL_LAM || h->cfg->fluid > 1)) {
        HolTy dom = h->type[ty].dom;
        HolTm bv  = hol_bv(h, 0, dom);
        HolTm e   = hol_eq(h, hol_app(h, hol_shift(h, l->s, 1, 0), bv),
                           hol_app(h, hol_shift(h, l->t, 1, 0), bv));
        HolTm x   = l->pos ? hol_hint_var(h, b, hol_lam(h, dom, e))
                           : hol_skolem(h, b, hol_lam(h, dom, hol_not(h, e)));
        l->s = hol_app(h, l->s, x);
        l->t = hol_app(h, l->t, x);
        return 1;
      }
      continue;
    }
    HolTm s = l->s;
    if (s == h->tru || s == h->fls) {
      if ((s == h->tru) == l->pos) {
        hol_build_free(h, b);
        return 2;
      }
      hol_lit_del(b, i);
      return 1;
    }
    int   kind = hol_symbol_kind(h, s);
    int   pos  = l->pos;
    HolTm y    = HK(s) == HOL_APP ? HN(s).b : 0;
    HolTm x    = y != 0 && HN(s).nargs == 2 ? HN(HN(s).a).b : 0;
    switch (kind) {
      case HOLS_NOT: {
        *l = (HolLit){y, 0, (u8)!pos};
        return 1;
      }
      case HOLS_AND:
      case HOLS_OR:
      case HOLS_IMP: {
        int px = kind == HOLS_IMP ? !pos : pos;
        if ((kind == HOLS_AND) != pos) {
          *l = (HolLit){x, 0, (u8)px};
          hol_lit_add(h, b, y, 0, pos);
          return 1;
        }
        if (hol_name_lit(h, b, i)) {
          return 1;
        }
        HolBuild *c = hol_build_copy(h, b);
        b->lit[i] = (HolLit){x, 0, (u8)px};
        c->lit[i] = (HolLit){y, 0, (u8)pos};
        hol_put_split(h, c, b);
        return 2;
      }
      case HOLS_IFF: {
        if (hol_name_lit(h, b, i)) {
          return 1;
        }
        HolBuild *c = hol_build_copy(h, b);
        b->lit[i] = (HolLit){x, 0, 1};
        hol_lit_add(h, b, y, 0, !pos);
        c->lit[i] = (HolLit){x, 0, 0};
        hol_lit_add(h, c, y, 0, pos);
        hol_put_split(h, c, b);
        return 2;
      }
      case HOLS_EQ: {
        *l = (HolLit){x, y, (u8)pos};
        return 1;
      }
      case HOLS_PI:
      case HOLS_SIGMA: {
        HolTy dom = h->type[HN(y).ty].dom;
        if ((kind == HOLS_PI) == pos) {
          l->s = hol_app(h, y, hol_hint_var(h, b, y));
        } else {
          HolTm p = kind == HOLS_SIGMA
                      ? y
                      : hol_lam(h, dom, hol_not(h, hol_app(h, hol_shift(h, y, 1, 0), hol_bv(h, 0, dom))));
          HolTm sk = hol_skolem(h, b, p);
          b->lit[i].s = hol_app(h, y, sk);
        }
        return 1;
      }
      default: {
        break;
      }
    }
  }
  // Every literal is an atom of a rigid or variable head, or an equation.
  for (u32 i = 0; i < b->n; i++) {
    for (u32 j = i + 1; j < b->n; j++) {
      const HolLit *p = &b->lit[i];
      const HolLit *q = &b->lit[j];
      if ((p->s == q->s && p->t == q->t) || (p->s == q->t && p->t == q->s)) {
        if (p->pos != q->pos) {
          hol_build_free(h, b);
          return 2;
        }
        hol_lit_del(b, j);
        return 1;
      }
    }
  }
  for (u32 i = 0; i < b->n; i++) {
    const HolLit *l = &b->lit[i];
    if (l->t == 0 || l->pos) {
      if (l->t != 0 && HK(l->s) == HOL_APP && HK(l->t) == HOL_APP && HN(l->s).b == HN(l->t).b &&
          HK(HN(l->s).b) == HOL_VAR && h->cfg->fluid < 2) {
        // f X = g X with X nowhere else is f = g.
        u32   v    = HN(HN(l->s).b).a;
        HolTm f    = HN(l->s).a;
        HolTm g    = HN(l->t).a;
        int   once = !hol_occurs(h, f, v) && !hol_occurs(h, g, v);
        for (u32 j = 0; j < b->n && once; j++) {
          once = j == i || !(hol_occurs(h, b->lit[j].s, v) ||
                             (b->lit[j].t != 0 && hol_occurs(h, b->lit[j].t, v)));
        }
        if (once) {
          HolTy dom = HN(HN(l->s).b).ty;
          HolTm bv  = hol_bv(h, 0, dom);
          HolTm e   = hol_eq(h, hol_app(h, hol_shift(h, f, 1, 0), bv), hol_app(h, hol_shift(h, g, 1, 0), bv));
          HolTm k   = hol_skolem(h, b, hol_lam(h, dom, hol_not(h, e)));
          b->lit[i].s = f;
          b->lit[i].t = g;
          hol_build_put(h, b, v, k);
          return 1;
        }
      }
      continue;
    }
    for (int k = 0; k < 2; k++) {
      HolTm x = k ? l->t : l->s;
      HolTm t = k ? l->s : l->t;
      if (HK(x) == HOL_VAR && !hol_occurs(h, t, HN(x).a)) {
        hol_lit_del(b, i);
        hol_build_put(h, b, HN(x).a, t);
        return 1;
      }
    }
  }
  return hol_elim_heads(h, b);
}

static u32 hol_weigh(Hol *h, const HolClause *c) {
  double w = 0;
  for (u32 i = 0; i < c->n; i++) {
    const HolLit *l = &c->lit[i];
    double        x = HN(l->s).weight + (l->t ? HN(l->t).weight : 0);
    if (HK(HN(l->s).head) == HOL_VAR && l->t == 0) {
      x += 2;
    }
    w += x;
  }
  if (!c->goal) {
    w *= h->cfg->nongoal;
  }
  w *= 1.0 + 0.5 * c->prim;
  return (u32)(4 * w) + c->n;
}

static void hol_heap_push(Hol *h, HolHeap *q, u64 key, u32 id) {
  if (q->n == q->cap) {
    q->cap = q->cap ? 2 * q->cap : 1024;
    q->v   = (HolHeapItem *)realloc(q->v, q->cap * sizeof(HolHeapItem));
  }
  u32 i = q->n++;
  while (i > 0 && q->v[(i - 1) / 2].key > key) {
    q->v[i] = q->v[(i - 1) / 2];
    i = (i - 1) / 2;
  }
  q->v[i] = (HolHeapItem){key, id};
  (void)h;
}

static u32 hol_heap_pop(HolHeap *q) {
  u32         r = q->v[0].id;
  HolHeapItem x = q->v[--q->n];
  u32         i = 0;
  for (;;) {
    u32 c = 2 * i + 1;
    if (c >= q->n) {
      break;
    }
    if (c + 1 < q->n && q->v[c + 1].key < q->v[c].key) {
      c++;
    }
    if (q->v[c].key >= x.key) {
      break;
    }
    q->v[i] = q->v[c];
    i = c;
  }
  if (q->n > 0) {
    q->v[i] = x;
  }
  return r;
}

static HolClause *hol_clause_new(Hol *h, u32 n) {
  if (h->nclause == h->clause_cap) {
    h->clause_cap = 2 * h->clause_cap;
    h->clause     = (HolClause **)realloc(h->clause, h->clause_cap * sizeof(HolClause *));
  }
  HolClause *c = (HolClause *)hol_alloc(h, sizeof(HolClause) + n * sizeof(HolLit));
  memset(c, 0, sizeof *c);
  c->n  = n;
  c->id = h->nclause;
  h->clause[h->nclause++] = c;
  return c;
}

#include "split.c"

// The empty clause from equations X .. != Y .. alone: every variable becomes a
// constant function, those of one result type the same.
static HolClause *hol_close_flex(Hol *h, const HolClause *c) {
  HolTm vars[HOL_VARS];
  HolTy base[HOL_VARS];
  u32   n = 0, nb = 0;
  for (u32 i = 0; i < c->n; i++) {
    hol_vars(h, c->lit[i].s, vars, &n, HOL_VARS);
    hol_vars(h, c->lit[i].t, vars, &n, HOL_VARS);
  }
  HolClause *e = hol_clause_new(h, 0);
  e->rule  = HOLR_FLEX;
  e->dead  = 1;
  e->nprem = 1;
  e->prem  = (HolPrem *)hol_alloc(h, sizeof(HolPrem));
  e->term  = (HolTm *)hol_alloc(h, c->nv * sizeof(HolTm) + 1);
  *e->prem = (HolPrem){c->id, 0, c->nv, HOLP_CLAUSE};
  for (u32 i = 0; i < n; i++) {
    HolTy dom[HOL_MAX_ARGS];
    HolTy ty = HN(vars[i]).ty;
    u32   k = 0, b = 0;
    for (; HARROW(ty) && k < HOL_MAX_ARGS; ty = h->type[ty].cod) {
      dom[k++] = h->type[ty].dom;
    }
    while (b < nb && base[b] != ty) {
      b++;
    }
    base[b] = ty;
    nb += b == nb;
    HolTm t = hol_var(h, b, ty);
    for (; k > 0; k--) {
      t = hol_lam(h, dom[k - 1], t);
    }
    e->term[HN(vars[i]).a] = t;
  }
  hol_as_file(h, e, c->as, c->nas);
  return e;
}

// Stores the finished build as a clause and queues it.
static void hol_store(Hol *h, HolBuild *b) {
  HolTm vars[HOL_VARS];
  u32   n = 0;
  for (u32 i = 0; i < b->n; i++) {
    hol_vars(h, b->lit[i].s, vars, &n, HOL_VARS - 1);
    if (b->lit[i].t != 0) {
      hol_vars(h, b->lit[i].t, vars, &n, HOL_VARS - 1);
    }
  }
  u32 nclause = n;
  for (u32 i = 0; i < b->nterm; i++) {
    hol_vars(h, b->term[i], vars, &n, HOL_VARS - 1);
  }
  if (h->over) {
    return;
  }
  HolTm map[HOL_MAX_VAR];
  u32   top = 0;
  for (u32 i = 0; i < n; i++) {
    top = HN(vars[i]).nv > top ? HN(vars[i]).nv : top;
  }
  memset(map, 0, top * sizeof(HolTm));
  for (u32 i = 0; i < n; i++) {
    map[HN(vars[i]).a] = hol_var(h, i, HN(vars[i]).ty);
  }
  HolLit lit[HOL_MAX_LITS];
  u64    bloom = 0;
  for (u32 i = 0; i < b->n; i++) {
    HolLit l = b->lit[i];
    l.s = hol_map(h, l.s, map, top);
    l.t = l.t ? hol_map(h, l.t, map, top) : 0;
    if (l.t != 0 && hol_cmp(h, l.s, l.t) == HOL_LT) {
      HolTm x = l.s;
      l.s = l.t;
      l.t = x;
    }
    lit[i] = l;
    bloom |= hol_bloom(h, l.s) | (l.t ? hol_bloom(h, l.t) : 0);
  }
  for (u32 i = 0; i < b->nterm; i++) {
    b->term[i] = hol_map(h, b->term[i], map, top);
  }
  if (h->over) {
    return;
  }
  if (b->n > 0 && hol_is_known(h, lit, b->n, b->as, b->nas)) {
    h->nsubsumed++;
    return;
  }
  HolClause *c = hol_clause_new(h, b->n);
  memcpy(c->lit, lit, b->n * sizeof(HolLit));
  c->bloom = bloom;
  c->nv   = (u8)nclause;
  c->rule = b->rule;
  c->goal = b->goal;
  c->prim = b->prim;
  c->dist = b->dist;
  c->age  = b->age;
  c->nprem = b->nprem;
  c->prem  = (HolPrem *)hol_alloc(h, b->nprem * sizeof(HolPrem) + 1);
  c->term  = (HolTm *)hol_alloc(h, b->nterm * sizeof(HolTm) + 1);
  memcpy(c->prem, b->prem, b->nprem * sizeof(HolPrem));
  memcpy(c->term, b->term, b->nterm * sizeof(HolTm));
  hol_as_file(h, c, b->as, b->nas);
  int flex = 1;
  for (u32 i = 0; i < c->n; i++) {
    const HolLit *l = &c->lit[i];
    flex &= !l->pos && l->t != 0 && HK(HN(l->s).head) == HOL_VAR && HK(HN(l->t).head) == HOL_VAR;
  }
  if (flex) {
    c->dead = 1;
    c = c->n == 0 ? c : hol_close_flex(h, c);
    if (c->nas == 0) {
      h->empty = c->id;
    } else {
      hol_split_refuted(h, c);
    }
    return;
  }
  c->weight = hol_weigh(h, c);
  hol_enqueue(h, c);
}

static int hol_simplify_lits(Hol *h, HolBuild *b, u32 self) {
  int changed = 0;
  if (h->nrule == 0) {
    return 0;
  }
  for (u32 i = 0; i < b->n; i++) {
    HolLit *l = &b->lit[i];
    HolTm   s = hol_rewrite(h, l->s, b, self, 0);
    HolTm   t = l->t ? hol_rewrite(h, l->t, b, self, 0) : 0;
    changed |= s != l->s || t != l->t;
    l->s = s;
    l->t = t;
  }
  return changed;
}

// Stores b as a clause, or leaves its parts in h->pending.
static void hol_put_one(Hol *h, HolBuild *b) {
  h->nput++;
  h->work = 0;
  for (;;) {
    if (h->over || h->empty) {
      break;
    }
    int r = hol_clausify(h, b);
    if (r == 2) {
      return;
    }
    if (r == 1 || hol_simplify_lits(h, b, ~0u)) {
      continue;
    }
    if (h->cfg->cases) {
      HolTm t = 0;
      u32   i = 0;
      for (; i < b->n && t == 0; i++) {
        t = hol_bool_subterm(h, b->lit[i].s, 1);
        if (t == 0 && b->lit[i].t != 0) {
          t = hol_bool_subterm(h, b->lit[i].t, 1);
        }
      }
      if (t != 0 && b->n < h->cfg->cases * 8u) {
        HolBuild *c = hol_build_copy(h, b);
        for (u32 j = 0; j < b->n; j++) {
          b->lit[j].s = hol_replace(h, b->lit[j].s, t, h->tru);
          b->lit[j].t = b->lit[j].t ? hol_replace(h, b->lit[j].t, t, h->tru) : 0;
          c->lit[j].s = hol_replace(h, c->lit[j].s, t, h->fls);
          c->lit[j].t = c->lit[j].t ? hol_replace(h, c->lit[j].t, t, h->fls) : 0;
        }
        hol_lit_add(h, b, t, 0, 0);
        hol_lit_add(h, c, t, 0, 1);
        hol_put_split(h, c, b);
        return;
      }
    }
    hol_store(h, b);
    break;
  }
  if (h->over) {
    h->over = h->full;
    h->ndropped++;
  }
  hol_build_free(h, b);
}

static int hol_timed_out(Hol *h);

// Works a build into clauses and frees it.
static void hol_put(Hol *h, HolBuild *b) {
  b->next    = NULL;
  h->pending = b;
  while ((b = h->pending) != NULL) {
    h->pending = b->next;
    if ((h->nput & 63) == 0) {
      hol_timed_out(h);
    }
    h->over |= h->full;
    hol_put_one(h, b);
  }
}
