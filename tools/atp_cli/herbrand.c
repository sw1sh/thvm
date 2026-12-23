// --- the herbrand lane: ground instances over the smallest terms ------------
// A clause set with functions has no finite grounding, but a refutation often
// needs few instances over few terms. The lane grounds the clauses over the n
// cheapest ground terms (src/fol/instgen_terms.c) and hands them to the
// solver, for growing n. A term costs one for each symbol that occurs in the
// negated conjecture and two for every other symbol. Only a refutation counts.
// tools/atp_cli/hol_ground.c runs the same search on typed clauses.

enum { HB_FIRST = 8, HB_TERMS = 4096, HB_COST = 96, HB_ARGS = 16 };

typedef struct {
  u32 lab;
  u32 arity;
  u32 cost;
  u32 sort;
  u32 dom[HB_ARGS];
} HbSym;

typedef struct {
  HbSym *sym;
  u32    nsym, sym_cap;
  Term  *term;                 // by cost
  u32   *cost;
  u32   *sort;
  u32    n;
  u32    tick;
  u8     late;                 // the wall
} Hb;

static void hb_free(Hb *hb) {
  free(hb->sym);
  free(hb->term);
  free(hb->cost);
  free(hb->sort);
}

// The entry of a symbol, a new one of cost two when there is none; NULL out
// of memory or arguments.
static HbSym *hb_symbol(Hb *hb, u32 lab, u32 arity) {
  for (u32 k = 0; k < hb->nsym; k++) {
    if (hb->sym[k].lab == lab && hb->sym[k].arity == arity) {
      return &hb->sym[k];
    }
  }
  if (arity > HB_ARGS || !ig_grow32((void **)&hb->sym, &hb->sym_cap, (u64)hb->nsym + 1u, sizeof(HbSym))) {
    return NULL;
  }
  HbSym *s = &hb->sym[hb->nsym++];
  memset(s, 0, sizeof *s);
  s->lab   = lab;
  s->arity = arity;
  s->cost  = 2u;
  return s;
}

static int hb_symbols(Hb *hb, Term t, int goal, int top) {
  if (term_tag(t) != TAG_CTR) {
    return 1;
  }
  u32 ar = term_ctr_n(t);
  for (u32 i = 0; i < ar; i++) {
    if (!hb_symbols(hb, term_ctr_at(t, i), goal, 0)) {
      return 0;
    }
  }
  HbSym *s = top ? NULL : hb_symbol(hb, term_ext(t), ar);
  if (s != NULL && goal) {
    s->cost = 1u;
  }
  return top || s != NULL;
}

// The terms of head s whose arguments from the i-th on cost left together.
static void hb_fill(Hb *hb, const HbSym *s, u32 i, u32 left, u32 known, Term *args, u32 cost) {
  if (i == s->arity) {
    if (left == 0u && hb->n < HB_TERMS) {
      hb->term[hb->n]   = term_new_ctr(s->lab, args, s->arity);
      hb->sort[hb->n]   = s->sort;
      hb->cost[hb->n++] = cost;
    }
    return;
  }
  // The last argument costs all that is left, the ones before it leave at
  // least one for each still to come.
  u32 rest = s->arity - i - 1u, k = 0u;
  if (left <= rest) {
    return;
  }
  for (u32 hi = known; rest == 0u && k < hi;) {
    u32 mid = (k + hi) / 2u;
    if (hb->cost[mid] < left) {
      k = mid + 1u;
    } else {
      hi = mid;
    }
  }
  for (; k < known && hb->cost[k] <= left - rest && hb->n < HB_TERMS && !hb->late; k++) {
    hb->late = (++hb->tick & 4095u) == 0u && cli_wall_now() >= g_cli_fe_deadline;
    if (hb->sort[k] != s->dom[i]) {
      continue;
    }
    args[i] = hb->term[k];
    hb_fill(hb, s, i + 1u, left - hb->cost[k], known, args, cost);
  }
}

// The HB_TERMS cheapest ground terms of cost to HB_COST; 0 at the wall.
static int hb_terms(Hb *hb) {
  hb->term = (Term *)malloc(HB_TERMS * sizeof(Term));
  hb->cost = (u32 *)malloc(HB_TERMS * sizeof(u32));
  hb->sort = (u32 *)malloc(HB_TERMS * sizeof(u32));
  if (hb->term == NULL || hb->cost == NULL || hb->sort == NULL) {
    return 0;
  }
  for (u32 cost = 1u; hb->n < HB_TERMS && cost <= HB_COST; cost++) {
    u32 known = hb->n;
    for (u32 k = 0; k < hb->nsym && hb->n < HB_TERMS; k++) {
      const HbSym *s = &hb->sym[k];
      Term args[HB_ARGS];
      if (s->arity == 0u ? s->cost == cost : s->cost < cost) {
        hb_fill(hb, s, 0u, cost - s->cost, known, args, cost);
      }
    }
  }
  return !hb->late;
}

// The refuted grounding over the first terms, or NULL with g_epr_why. With
// facts, clause ncl + i is there for the i-th term.
static FolIg *herbrand_search(FolClause **cls, int ncl, int facts, const Hb *hb) {
  FolIgOpts o = epr_opts(EPR_GROUND);
  o.ground_lits = 3e6;
  o.lit_budget  = 6e6;
  o.terms       = hb->term;
  for (u32 n = HB_FIRST;; n += n / 2u) {
    o.nterms = n < hb->n ? n : hb->n;
    FolIg *g = fol_instgen(cls, (u32)ncl + (facts ? o.nterms : 0u), &o);
    if (g == NULL) {
      g_epr_why = "out of memory";
      return NULL;
    }
    g_epr_why = g->why;
    if (getenv("THVM_ATP_VERBOSE") != NULL) {
      fprintf(stderr, "herbrand: %u terms, %u instances, %u atoms, %u rounds, core %u: %s\n", o.nterms,
              g->ncl, g->natoms, g->rounds, g->ncore,
              g->status == FOL_IG_UNSAT ? "refuted" : g->status == FOL_IG_SAT ? "open" : g->why);
    }
    if (g->status == FOL_IG_UNSAT) {
      return g;
    }
    int more = g->status == FOL_IG_SAT && o.nterms < hb->n;
    fol_ig_free(g);
    if (!more) {
      return NULL;
    }
  }
}

typedef struct {
  FolClause **cls;
  const u8   *goals;
  int         ncl;
} HbCall;

static int herbrand_run(void *arg) {
  const HbCall *c = (const HbCall *)arg;
  if (fol_sorted()) {
    g_epr_why = "sorted equality";
    return 0;
  }
  Hb  hb = {0};
  int ok = 1, constants = 0, r = 0;
  for (int i = 0; i < c->ncl && ok; i++) {
    for (u32 j = 0; c->cls[i] != NULL && j < c->cls[i]->n_lits && ok; j++) {
      ok = hb_symbols(&hb, c->cls[i]->lits[j].atom, c->goals != NULL && c->goals[i], 1);
    }
  }
  for (u32 k = 0; k < hb.nsym; k++) {
    constants += hb.sym[k].arity == 0u;
  }
  if (ok && constants == 0) {
    FolIg none = {0};
    Term  t    = epr_bot_term(&none);
    ok = t != 0 && hb_symbol(&hb, term_ext(t), 0u) != NULL;
  }
  g_epr_why = "the terms";
  if (ok && hb_terms(&hb)) {
    FolIg *g = herbrand_search(c->cls, c->ncl, 0, &hb);
    if (g != NULL) {
      r = !g_cli_want_proof || epr_proof(g);
      fol_ig_free(g);
    }
  }
  hb_free(&hb);
  return r;
}

static int herbrand_slice(FolClause **cls, const u8 *goals, int ncl, double slice_end,
                          double deadline, u64 heap_base) {
  HbCall c = { cls, goals, ncl };
  return epr_trapped(herbrand_run, &c, slice_end, deadline, heap_base);
}
