// ===================================================================
// Splitting into components under a SAT solver
// ===================================================================
//
// AVATAR (Voronkov, "AVATAR: The Architecture for First-Order Theorem
// Provers", CAV 2014). A given clause whose literals fall into parts with no
// variable in common is replaced by a propositional clause over the names of
// its parts, its components. A model of those clauses says which components
// are assumed: each assumed one is a clause of its own, and every clause
// carries the assumptions it was derived under. An empty clause under
// assumptions is a propositional clause again, and the search ends when the
// propositional clauses have no model.
//
// A name is a literal of the SAT solver: a ground unit component and its
// negation share a variable. A clause is out while one of its assumptions is
// not in the model (off), or while a clause under assumptions of its own has
// subsumed or rewritten it (aside); it is queued again once it is back.

typedef struct {
  u32 *v;
  u32  n;
  u32  cap;
} HolIds;

typedef struct {
  HolLit *lit;
  u32     n;
  u32     cl[2];   // the component as a clause, and its negation
} HolComp;

struct HolSplit {
  Cdcl    *sat;
  HolComp *comp;    // by SAT variable
  u32      ncomp;
  u32      cap;
  u32     *tab;     // components by their literals
  u32      tab_cap;
  u8      *on;      // by name: assumed now
  u8      *next;
  HolIds  *member;  // by name: the clauses that assume it
  HolIds  *undo;    // by name: the clauses put aside while it is assumed
  HolIds   clause;  // propositional clauses: length, source, names
  u32      nclause;
  u8       units;   // a clause of one component is split too (hol_ground.c)
  u8       dirty;   // the assumed components do not satisfy every clause
};

static void hol_ids_push(HolIds *x, u32 v) {
  if (x->n == x->cap) {
    x->cap = x->cap ? 2 * x->cap : 8;
    x->v   = (u32 *)realloc(x->v, x->cap * sizeof(u32));
  }
  x->v[x->n++] = v;
}

static struct HolSplit *hol_split_new(void) {
  struct HolSplit *x = (struct HolSplit *)calloc(1, sizeof *x);
  x->sat = cdcl_new();
  return x;
}

static void hol_split_free(struct HolSplit *x) {
  if (x == NULL) {
    return;
  }
  for (u32 i = 0; i < 2 * x->cap; i++) {
    free(x->member[i].v);
    free(x->undo[i].v);
  }
  cdcl_free(x->sat);
  free(x->comp);
  free(x->tab);
  free(x->on);
  free(x->next);
  free(x->member);
  free(x->undo);
  free(x->clause.v);
  free(x);
}

// Is every assumption of a one of b's?
static int hol_as_within(const u32 *a, u32 na, const u32 *b, u32 nb) {
  u32 j = 0;
  for (u32 i = 0; i < na; i++) {
    while (j < nb && b[j] < a[i]) {
      j++;
    }
    if (j == nb || b[j] != a[i]) {
      return 0;
    }
  }
  return 1;
}

static void hol_as_add(Hol *h, HolBuild *b, const u32 *a, u32 na) {
  if (na == 0 || hol_as_within(a, na, b->as, b->nas)) {
    return;
  }
  u32 u[HOL_MAX_AS];
  u32 n = 0, i = 0, j = 0;
  while (i < na || j < b->nas) {
    u32 x = j == b->nas || (i < na && a[i] < b->as[j]) ? a[i] : b->as[j];
    if (n == HOL_MAX_AS) {
      hol_over(h, __LINE__);
      return;
    }
    u[n++] = x;
    i += i < na && a[i] == x;
    j += j < b->nas && b->as[j] == x;
  }
  memcpy(b->as, u, n * sizeof(u32));
  b->nas = n;
}

static void hol_enqueue(Hol *h, HolClause *c) {
  c->popped = 0;
  hol_heap_push(h, &h->by_weight, (u64)c->weight << 32 | c->id, c->id);
  hol_heap_push(h, &h->by_age, (u64)c->age << 32 | c->id, c->id);
}

// Queues c again when nothing keeps it out any more: an active clause has
// missed the inferences made while it was out.
static void hol_wake(Hol *h, HolClause *c) {
  if (HOL_OUT(c) || (!c->active && !c->popped)) {
    return;
  }
  c->active = 0;
  hol_enqueue(h, c);
}

// c gave way to a clause under the assumptions as: for good when c has them
// all, else for as long as they hold.
static void hol_retire(Hol *h, HolClause *c, const u32 *as, u32 nas) {
  if (hol_as_within(as, nas, c->as, c->nas)) {
    c->dead = 1;
    return;
  }
  c->aside  = 1;
  c->popped = 1;
  for (u32 i = 0; i < nas; i++) {
    if (!hol_as_within(&as[i], 1, c->as, c->nas)) {
      hol_ids_push(&h->split->undo[as[i]], c->id);
    }
  }
}

// Files a new clause under its assumptions.
static void hol_as_file(Hol *h, HolClause *c, const u32 *as, u32 nas) {
  c->nas = nas;
  if (nas == 0) {
    return;
  }
  u32 *v = (u32 *)hol_alloc(h, nas * sizeof(u32));
  memcpy(v, as, nas * sizeof(u32));
  c->as = v;
  for (u32 i = 0; i < nas; i++) {
    hol_ids_push(&h->split->member[v[i]], c->id);
    c->off += !h->split->on[v[i]];
  }
}

// Does an assumed component, or an assumption that no clause depends on
// being false, satisfy the propositional clause?
static int hol_split_holds(const struct HolSplit *x, const u8 *on, const u32 *l, u32 n) {
  for (u32 i = 0; i < n; i++) {
    if (on[l[i]] || (x->comp[l[i] >> 1].cl[l[i] & 1] == 0 && !on[l[i] ^ 1])) {
      return 1;
    }
  }
  return 0;
}

static void hol_split_clause(Hol *h, u32 source, const u32 *l, u32 n) {
  struct HolSplit *x = h->split;
  hol_ids_push(&x->clause, n);
  hol_ids_push(&x->clause, source);
  for (u32 i = 0; i < n; i++) {
    hol_ids_push(&x->clause, l[i]);
  }
  x->nclause++;
  cdcl_add_clause(x->sat, l, n);
  x->dirty |= !x->sat->ok || !hol_split_holds(x, x->on, l, n);
}

// An empty clause under assumptions: they do not hold together.
static void hol_split_refuted(Hol *h, const HolClause *c) {
  u32 l[HOL_MAX_AS];
  for (u32 i = 0; i < c->nas; i++) {
    l[i] = c->as[i] ^ 1;
  }
  hol_split_clause(h, c->id, l, c->nas);
}

static int hol_comp_cmp(Hol *h, const HolLit *a, const HolLit *b) {
  u32 x = hol_lit_key(h, a), y = hol_lit_key(h, b);
  if (x != y) {
    return x < y ? -1 : 1;
  }
  x = HN(a->s).weight + (a->t ? HN(a->t).weight : 0);
  y = HN(b->s).weight + (b->t ? HN(b->t).weight : 0);
  return x < y ? -1 : x > y;
}

static int hol_same_lits(const HolLit *a, const HolLit *b, u32 n) {
  for (u32 i = 0; i < n; i++) {
    if (a[i].s != b[i].s || a[i].t != b[i].t || a[i].pos != b[i].pos) {
      return 0;
    }
  }
  return 1;
}

// The name of the component of these literals of c. map takes the variables of
// c to those of the component.
static u32 hol_component(Hol *h, const HolClause *c, HolLit *lit, u32 n, HolTm *map) {
  struct HolSplit *x = h->split;
  for (u32 i = 1; i < n; i++) {
    for (u32 j = i; j > 0 && hol_comp_cmp(h, &lit[j], &lit[j - 1]) < 0; j--) {
      HolLit t = lit[j];
      lit[j] = lit[j - 1];
      lit[j - 1] = t;
    }
  }
  HolTm vars[HOL_VARS];
  u32   nv = 0;
  for (u32 i = 0; i < n; i++) {
    hol_vars(h, lit[i].s, vars, &nv, HOL_VARS);
    if (lit[i].t) {
      hol_vars(h, lit[i].t, vars, &nv, HOL_VARS);
    }
  }
  memset(map, 0, HOL_VARS * sizeof(HolTm));
  for (u32 i = 0; i < nv; i++) {
    map[HN(vars[i]).a] = hol_var(h, i, HN(vars[i]).ty);
  }
  u32 neg = n == 1 && nv == 0 && !lit[0].pos;
  u64 key = n;
  for (u32 i = 0; i < n; i++) {
    lit[i].s = hol_map(h, lit[i].s, map, c->nv);
    lit[i].t = lit[i].t ? hol_map(h, lit[i].t, map, c->nv) : 0;
    lit[i].pos ^= neg;
    key = (key ^ ((u64)lit[i].s << 33 | (u64)lit[i].t << 1 | lit[i].pos)) * 0x9e3779b97f4a7c15ull;
    key ^= key >> 29;
  }
  if (2 * (x->ncomp + 1) > x->tab_cap) {
    x->tab_cap = x->tab_cap ? 2 * x->tab_cap : 1024;
    x->tab     = (u32 *)realloc(x->tab, 2 * (size_t)x->tab_cap * sizeof(u32));
    memset(x->tab, 0, 2 * (size_t)x->tab_cap * sizeof(u32));
    for (u32 v = 0; v < x->ncomp; v++) {
      u32 p = x->comp[v].n >> 8 & (x->tab_cap - 1);
      while (x->tab[p] != 0) {
        p = (p + 1) & (x->tab_cap - 1);
      }
      x->tab[p] = v + 1;
    }
  }
  // A component's n holds its length in the low byte, hash bits above.
  u32 tag = (u32)(key >> 32) << 8 | n;
  u32 p   = tag >> 8 & (x->tab_cap - 1);
  u32 v   = ~0u;
  for (; x->tab[p] != 0; p = (p + 1) & (x->tab_cap - 1)) {
    const HolComp *k = &x->comp[x->tab[p] - 1];
    if (k->n == tag && hol_same_lits(k->lit, lit, n)) {
      v = x->tab[p] - 1;
      break;
    }
  }
  if (v == ~0u) {
    if (x->ncomp == x->cap) {
      u32 cap = x->cap ? 2 * x->cap : 256;
      x->comp   = (HolComp *)realloc(x->comp, cap * sizeof(HolComp));
      x->on     = (u8 *)realloc(x->on, 2 * cap);
      x->next   = (u8 *)realloc(x->next, 2 * cap);
      x->member = (HolIds *)realloc(x->member, 2 * cap * sizeof(HolIds));
      x->undo   = (HolIds *)realloc(x->undo, 2 * cap * sizeof(HolIds));
      memset(x->on + 2 * x->cap, 0, 2 * (cap - x->cap));
      memset(x->member + 2 * x->cap, 0, 2 * (cap - x->cap) * sizeof(HolIds));
      memset(x->undo + 2 * x->cap, 0, 2 * (cap - x->cap) * sizeof(HolIds));
      x->cap = cap;
    }
    v = x->ncomp++;
    cdcl_new_var(x->sat);
    HolLit *l = (HolLit *)hol_alloc(h, n * sizeof(HolLit));
    memcpy(l, lit, n * sizeof(HolLit));
    x->comp[v] = (HolComp){l, tag, {0, 0}};
    x->tab[p]  = v + 1;
  }
  u32 name = 2 * v + neg;
  if (x->comp[v].cl[neg] == 0) {
    HolClause *d = hol_clause_new(h, n);
    d->rule = HOLR_COMPONENT;
    d->nv   = (u8)nv;
    d->goal = c->goal;
    d->prim = c->prim;
    d->dist = c->dist;
    d->age  = c->age;
    for (u32 i = 0; i < n; i++) {
      d->lit[i] = (HolLit){lit[i].s, lit[i].t, (u8)(lit[i].pos ^ neg)};
      d->bloom |= hol_bloom(h, lit[i].s) | (lit[i].t ? hol_bloom(h, lit[i].t) : 0);
    }
    hol_as_file(h, d, &name, 1);
    d->weight = hol_weigh(h, d);
    d->popped = 1;
    x->comp[v].cl[neg] = d->id;
    // A clause that counted on the name being free may need it assumed now.
    x->dirty |= !x->on[name] && !x->on[name ^ 1];
    hol_wake(h, d);
  }
  return name;
}

// The names of c's components, 0 when it has only one: component k holds the
// variables v with own[v] == k, as var[v].
static u32 hol_parts(Hol *h, const HolClause *c, u32 *name, u32 *own, HolTm *var) {
  u32 part[HOL_MAX_LITS];
  u32 owner[HOL_VARS];
  if (c->n < 2 && !h->split->units) {
    return 0;
  }
  memset(owner, 0xFF, c->nv * sizeof(u32));
  for (u32 i = 0; i < c->n; i++) {
    HolTm vars[HOL_VARS];
    u32   n = 0;
    part[i] = i;
    hol_vars(h, c->lit[i].s, vars, &n, HOL_VARS);
    if (c->lit[i].t) {
      hol_vars(h, c->lit[i].t, vars, &n, HOL_VARS);
    }
    for (u32 k = 0; k < n; k++) {
      u32 v = HN(vars[k]).a;
      if (owner[v] != ~0u && part[owner[v]] != part[i]) {
        u32 from = part[owner[v]], to = part[i];
        for (u32 j = 0; j <= i; j++) {
          part[j] = part[j] == from ? to : part[j];
        }
      }
      owner[v] = i;
    }
  }
  u32 parts = 0;
  for (u32 i = 0; i < c->n; i++) {
    parts += part[i] == i;
  }
  if (parts < 2 && !h->split->units) {
    return 0;
  }
  u32 n = 0;
  for (u32 i = 0; i < c->n; i++) {
    HolLit lit[HOL_MAX_LITS];
    u32    m = 0;
    for (u32 j = 0; j < c->n && part[i] == i; j++) {
      if (part[j] == i) {
        lit[m++] = c->lit[j];
      }
    }
    if (m > 0) {
      HolTm map[HOL_VARS];
      name[n] = hol_component(h, c, lit, m, map);
      for (u32 v = 0; v < c->nv; v++) {
        if (map[v] != 0) {
          own[v] = n;
          var[v] = map[v];
        }
      }
      n++;
    }
  }
  return n;
}

// Replaces the given clause by its components: 1 when it has several.
static int hol_split(Hol *h, HolClause *c) {
  u32   name[HOL_MAX_LITS + HOL_MAX_AS];
  u32   own[HOL_VARS];
  HolTm var[HOL_VARS];
  u32   n = hol_parts(h, c, name, own, var);
  if (n == 0) {
    return 0;
  }
  for (u32 i = 0; i < c->nas; i++) {
    name[n++] = c->as[i] ^ 1;
  }
  c->dead = 1;
  h->nsplit++;
  hol_split_clause(h, c->id, name, n);
  return 1;
}

// Makes the assumed components satisfy the propositional clauses again, with
// as few of them as a pass over the clauses finds. Without a model the search
// is over.
static void hol_split_update(Hol *h) {
  struct HolSplit *x = h->split;
  if (!x->dirty) {
    return;
  }
  x->dirty = 0;
  int r = cdcl_solve(x->sat, NULL, 0, 0);
  if (r < 0) {
    h->full = 1;
    return;
  }
  if (r == 0) {
    HolClause *c = hol_clause_new(h, 0);
    c->rule  = HOLR_NO_MODEL;
    h->empty = c->id;
    return;
  }
  h->nmodel++;
  const signed char *m = x->sat->model;
  memset(x->next, 0, 2 * x->ncomp);
  for (int pass = 0; pass < 2; pass++) {
    for (u32 i = 0, p = 0; i < x->nclause; i++) {
      u32        n = x->clause.v[p];
      const u32 *l = &x->clause.v[p + 2];
      u32        best = ~0u, good = 0;
      p += 2 + n;
      for (u32 k = 0; k < n; k++) {
        if (m[l[k] >> 1] != (int)(l[k] & 1)) {
          const HolComp *q = &x->comp[l[k] >> 1];
          if (q->cl[l[k] & 1] == 0 || x->next[l[k]]) {
            best = ~0u;
            good = 0;
            break;
          }
          good++;
          if (best == ~0u || (x->on[l[k]] && !x->on[best])) {
            best = l[k];
          }
        }
      }
      if (best != ~0u && (pass == 1 || good == 1)) {
        x->next[best] = 1;
      }
    }
  }
  if (h->show) {
    fprintf(stderr, "hol model:");
    for (u32 l = 0; l < 2 * x->ncomp; l++) {
      if (x->next[l]) {
        fprintf(stderr, " %s%u", l & 1 ? "-" : "", l >> 1);
      }
    }
    fprintf(stderr, "\n");
  }
  for (u32 l = 0; l < 2 * x->ncomp; l++) {
    if (x->on[l] && !x->next[l]) {
      x->on[l] = 0;
      for (u32 i = 0; i < x->member[l].n; i++) {
        h->clause[x->member[l].v[i]]->off++;
      }
    }
  }
  for (u32 l = 0; l < 2 * x->ncomp; l++) {
    if (!x->on[l] && x->next[l]) {
      x->on[l] = 1;
      for (u32 i = 0; i < x->member[l].n; i++) {
        HolClause *c = h->clause[x->member[l].v[i]];
        c->off--;
        hol_wake(h, c);
      }
    }
  }
  for (u32 l = 0; l < 2 * x->ncomp; l++) {
    for (u32 i = 0; !x->on[l] && i < x->undo[l].n; i++) {
      HolClause *c = h->clause[x->undo[l].v[i]];
      c->aside = 0;
      hol_wake(h, c);
    }
    x->undo[l].n = x->on[l] ? x->undo[l].n : 0;
  }
}
