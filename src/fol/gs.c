// Global subsumption (Inferences/GlobalSubsumption.cpp). Each lane keeps
// its own propositional abstraction. A failed propagation probe can remove
// a literal only when the conflict survives without that assumption.
enum {
  CNF_GS_GROUND_DEPTH = 64, CNF_GS_GROUND_NODES = 4096,
  CNF_GS_MAX_IDS = 262144, CNF_GS_MAX_WORDS = 1048576,
  CNF_GS_MAX_REASONS = 512, CNF_GS_VISITS = 262144
};

typedef struct {
  u64 *key;
  u32  n, reason;
  u8   value, needed;
} CnfGsAtom;

typedef struct {
  u32 *lits, *parents;
  u32  n, nparents;
} CnfGsRow;

typedef struct CnfGsS {
  FolIdx     names, occurs;
  CnfGsAtom *atoms;
  CnfGsRow  *rows;
  u32       *trail;
  u32        nvars, cap, nwords, nlit, nparents, rows_cap, trail_cap;
  u32        used, visits;
  u8         stopped;
} CnfGs;

static void cnf_gs_free(CnfState *s) {
  CnfGs *gs = s->gs;
  if (gs == NULL) {
    return;
  }
  for (u32 i = 0u; i < gs->nvars; i++) {
    free(gs->atoms[i].key);
  }
  for (u32 i = 0u; i < gs->rows_cap; i++) {
    free(gs->rows[i].lits);
    free(gs->rows[i].parents);
  }
  cnf_idx_teardown(&gs->names);
  cnf_idx_teardown(&gs->occurs);
  free(gs->atoms);
  free(gs->rows);
  free(gs->trail);
  free(gs);
}

// Intern a prefix encoding with explicit arities. Heap relocation and
// retirement of a supporting clause cannot change its propositional name.
static void cnf_gs_encode(Term t, const u32 *map, u64 *key, u32 *n) {
  if (term_tag(t) == TAG_FVR) {
    key[(*n)++] = (1ull << 63u) | map[term_ext(t)];
    return;
  }
  key[(*n)++] = ((u64)term_ctr_n(t) << 32u) | term_ext(t);
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    cnf_gs_encode(term_ctr_at(t, i), map, key, n);
  }
}

static u32 cnf_gs_atom(CnfGs *gs, Term atom, const u32 *map) {
  u64 key[CNF_GS_GROUND_NODES];
  u32 n = 0u;
  cnf_gs_encode(atom, map, key, &n);
  u64 h = 14695981039346656037ull;
  for (u32 i = 0u; i < n; i++) {
    h = (h ^ key[i]) * 1099511628211ull;
  }
  h |= 1ull;
  const FolIdxBucket *b = cnf_idx_bucket(&gs->names, h, 0u);
  size_t bytes = n * sizeof(u64);
  for (u32 i = 0u; b != NULL && i < b->n; i++) {
    u32 v = (u32)b->ents[i];
    if (gs->atoms[v].n == n && memcmp(gs->atoms[v].key, key, bytes) == 0) {
      return v;
    }
  }
  if (gs->nwords + n > CNF_GS_MAX_WORDS || gs->nvars == CNF_GS_MAX_IDS) {
    return ~0u;
  }
  if (gs->nvars == gs->cap) {
    u32 cap = gs->cap ? 2u * gs->cap : 256u;
    CnfGsAtom *p = realloc(gs->atoms, cap * sizeof(*p));
    if (p == NULL) {
      return ~0u;
    }
    gs->atoms = p;
    gs->cap = cap;
  }
  u64 *copy = malloc(bytes);
  if (copy == NULL || !cnf_idx_push(&gs->names, h, gs->nvars)) {
    free(copy);
    return ~0u;
  }
  memcpy(copy, key, bytes);
  gs->atoms[gs->nvars] = (CnfGsAtom){.key = copy, .n = n};
  gs->nwords += n;
  return gs->nvars++;
}

typedef struct {
  Term atom;
  u32  vars, weight, index;
  u8   sign;
} CnfGsGroundLit;

static u8 cnf_gs_measure(Term t, u32 depth, u32 *left, CnfGsGroundLit *lit) {
  if (depth > CNF_GS_GROUND_DEPTH || *left == 0u) {
    return 0u;
  }
  (*left)--;
  lit->weight++;
  switch (term_tag(t)) {
    case TAG_FVR:
      lit->vars++;
      return term_ext(t) < FOL_MAX_VAR;
    case TAG_CTR:
      for (u32 i = 0u; i < term_ctr_n(t); i++) {
        if (!cnf_gs_measure(term_ctr_at(t, i), depth + 1u, left, lit)) {
          return 0u;
        }
      }
      return 1u;
    default:
      return 0u;
  }
}

static int cnf_gs_disagreement(Term a, Term b) {
  if (a == b) {
    return 0;
  }
  u32 ta = term_tag(a), tb = term_tag(b);
  if (ta != tb) {
    return ta == TAG_FVR ? -1 : 1;
  }
  u32 la = term_ext(a), lb = term_ext(b);
  if (la != lb) {
    return la < lb ? -1 : 1;
  }
  if (ta == TAG_FVR) {
    return 0;
  }
  u32 na = term_ctr_n(a), nb = term_ctr_n(b);
  if (na != nb) {
    return na < nb ? -1 : 1;
  }
  for (u32 i = 0u; i < na; i++) {
    int cmp = cnf_gs_disagreement(term_ctr_at(a, i), term_ctr_at(b, i));
    if (cmp != 0) {
      return cmp;
    }
  }
  return 0;
}

// Kernel/Grounder.cpp: sort the traversal, keeping the literal array intact.
static int cnf_gs_ground_order(const void *pa, const void *pb) {
  const CnfGsGroundLit *a = pa, *b = pb;
  if (a->vars != b->vars) {
    return a->vars < b->vars ? -1 : 1;
  }
  if (a->weight != b->weight) {
    return a->weight < b->weight ? -1 : 1;
  }
  u32 la = term_ext(a->atom), lb = term_ext(b->atom);
  if (la != lb) {
    return la < lb ? -1 : 1;
  }
  if (a->sign != b->sign) {
    return a->sign ? -1 : 1;
  }
  int cmp = cnf_gs_disagreement(a->atom, b->atom);
  if (cmp != 0) {
    return cmp;
  }
  return (a->index > b->index) - (a->index < b->index);
}

static void cnf_gs_ground_vars(Term t, u32 *renaming, u32 *next) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    if (renaming[id] == ~0u) {
      renaming[id] = (*next)++;
    }
    return;
  }
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    cnf_gs_ground_vars(term_ctr_at(t, i), renaming, next);
  }
}

static u8 cnf_gs_ground(const FolClause *c, u32 *out, CnfGs *gs) {
  if (c == NULL || c->n_lits > FOL_MAX_LITS) {
    return 0u;
  }
  if (c->n_lits == 0u) {
    return 1u;
  }
  if (out == NULL || gs == NULL || c->lits == NULL) {
    return 0u;
  }
  CnfGsGroundLit order[FOL_MAX_LITS];
  u32 left = CNF_GS_GROUND_NODES;
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit lit = c->lits[i];
    order[i] = (CnfGsGroundLit){.atom = lit.atom, .index = i, .sign = lit.sign};
    if (term_tag(lit.atom) != TAG_CTR || lit.sign > 1u ||
        !cnf_gs_measure(lit.atom, 0u, &left, &order[i])) {
      return 0u;
    }
  }
  qsort(order, c->n_lits, sizeof(order[0]), cnf_gs_ground_order);
  u32 renaming[FOL_MAX_VAR];
  memset(renaming, 0xff, sizeof(renaming));
  u32 next = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    cnf_gs_ground_vars(order[i].atom, renaming, &next);
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit lit = c->lits[i];
    u32 var = cnf_gs_atom(gs, lit.atom, renaming);
    if (var >= (~0u >> 1u)) {
      return 0u;
    }
    out[i] = 2u * var + lit.sign;
  }
  return 1u;
}

static u8 cnf_gs_reserve(CnfGs *gs, u32 id) {
  if (id >= CNF_GS_MAX_IDS) {
    return 0u;
  }
  if (id >= gs->rows_cap) {
    u32 cap = gs->rows_cap ? gs->rows_cap : 256u;
    while (id >= cap) {
      cap *= 2u;
    }
    CnfGsRow *p = realloc(gs->rows, cap * sizeof(*p));
    if (p == NULL) {
      return 0u;
    }
    memset(p + gs->rows_cap, 0, (cap - gs->rows_cap) * sizeof(*p));
    gs->rows = p;
    gs->rows_cap = cap;
  }
  return 1u;
}

static const CnfGsRow *cnf_gs_proof(const CnfState *s, u32 id) {
  return s->gs != NULL && id < s->gs->rows_cap && s->gs->rows[id].nparents
       ? &s->gs->rows[id] : NULL;
}

static u8 cnf_gs_record(CnfGs *gs, u32 id, const FolClause *c) {
  u32 lit[FOL_MAX_LITS];
  if (!cnf_gs_ground(c, lit, gs)) {
    return 0u;
  }
  CnfGsRow *row = &gs->rows[id];
  size_t bytes = c->n_lits * sizeof(u32);
  if (row->lits != NULL) {
    return row->n == c->n_lits && memcmp(row->lits, lit, bytes) == 0;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    for (u32 j = 0u; j < i; j++) {
      if ((lit[i] >> 1u) == (lit[j] >> 1u)) {
        return 0u;
      }
    }
  }
  if (gs->nlit + c->n_lits > CNF_GS_MAX_WORDS) {
    return 0u;
  }
  if (gs->trail_cap < gs->cap) {
    u32 *p = realloc(gs->trail, gs->cap * sizeof(u32));
    if (p == NULL) {
      return 0u;
    }
    gs->trail = p;
    gs->trail_cap = gs->cap;
  }
  row->lits = malloc(bytes);
  if (row->lits == NULL) {
    return 0u;
  }
  memcpy(row->lits, lit, bytes);
  row->n = c->n_lits;
  gs->nlit += row->n;
  // Bucket 1 holds root units. Other buckets list clauses containing
  // a literal, visited when an assignment falsifies that literal.
  for (u32 i = 0u; i < row->n; i++) {
    if (!cnf_idx_push(&gs->occurs, row->n == 1u ? 1u : lit[i] + 2u, id)) {
      gs->stopped = 1u;
      return 0u;
    }
  }
  return 1u;
}

typedef struct {
  u32 parents[CNF_GS_MAX_REASONS], n;
  u8  keep[FOL_MAX_LITS];
} CnfGsCore;

static void cnf_gs_assign(CnfGs *gs, u32 lit, u32 reason) {
  CnfGsAtom *a = &gs->atoms[lit >> 1u];
  a->value = 1u + (lit & 1u);
  a->reason = reason;
  gs->trail[gs->used++] = lit;
}

static u8 cnf_gs_reason(CnfGs *gs, CnfGsCore *core, u32 target, u32 id) {
  if (id != target) {
    if (core->n == CNF_GS_MAX_REASONS) {
      return 0u;
    }
    core->parents[core->n++] = id;
  }
  const CnfGsRow *r = &gs->rows[id];
  for (u32 j = 0u; j < r->n; j++) {
    gs->atoms[r->lits[j] >> 1u].needed = 1u;
  }
  return 1u;
}

// Try the complements of the retained literals one by one. Only the
// trail leading to the conflict contributes proof parents or survivors.
static u8 cnf_gs_probe(CnfState *s, u32 target, const u8 *keep, CnfGsCore *core) {
  CnfGs *gs = s->gs;
  const CnfGsRow *t = &gs->rows[target];
  u32 next = 0u, key = 1u, pick = 0u;
  u8 hit = 0u;
  for (;;) {
    const FolIdxBucket *b = key ? cnf_idx_bucket(&gs->occurs, key, 0u) : NULL;
    for (u32 i = 0u; b != NULL && i < b->n; i++) {
      if (!gs->visits || cnf_late_tick()) {
        goto finish;
      }
      gs->visits--;
      u32 id = (u32)b->ents[i];
      if (!cnf_aset_subset(s, s->cassume[id], s->cassume[target])) {
        continue;
      }
      const CnfGsRow *r = &gs->rows[id];
      u32 open = 0u, last = 0u;
      for (u32 j = 0u; j < r->n; j++) {
        u32 lit = r->lits[j];
        u8 value = gs->atoms[lit >> 1u].value;
        if (value == 1u + (lit & 1u)) {
          open = 2u;
          break;
        }
        if (!value) {
          last = lit;
          if (++open == 2u) {
            break;
          }
        }
      }
      if (!open) {
        hit = cnf_gs_reason(gs, core, target, id);
        goto finish;
      }
      if (open == 1u) {
        cnf_gs_assign(gs, last, id);
      }
    }
    if (next < gs->used) {
      key = (gs->trail[next++] ^ 1u) + 2u;
      continue;
    }
    while (pick < t->n && !keep[pick]) {
      pick++;
    }
    if (pick == t->n) {
      break;
    }
    u32 lit = t->lits[pick] ^ 1u;
    CnfGsAtom *a = &gs->atoms[lit >> 1u];
    if (a->value && a->value != 1u + (lit & 1u)) {
      core->keep[pick] = 1u;
      a->needed = 1u;
      hit = 1u;
      break;
    }
    if (!a->value) {
      cnf_gs_assign(gs, lit, FOL_NO_PARENT);
    }
    pick++;
    key = 0u;
  }
finish:
  while (gs->used) {
    u32 lit = gs->trail[--gs->used];
    CnfGsAtom *a = &gs->atoms[lit >> 1u];
    if (hit && a->needed) {
      if (a->reason != FOL_NO_PARENT) {
        hit = cnf_gs_reason(gs, core, target, a->reason);
      } else {
        for (u32 j = 0u; j < t->n; j++) {
          if (t->lits[j] == (lit ^ 1u)) {
            core->keep[j] = 1u;
          }
        }
      }
    }
    a->needed = a->value = 0u;
  }
  return hit;
}

static u8 cnf_gs_selected(CnfState *s, u32 *pid) {
  u32 id = *pid;
  const FolClause *c = s->clauses[id];
  if (!s->gs_on || s->status != ATP_RUNNING || c == NULL || !c->n_lits ||
      s->cstale[id] || !cnf_is_active(s, id) || g_fol_tyeq_hi > g_fol_tyeq_lo || fol_arith_on()) {
    return 0u;
  }
  if (s->gs == NULL) {
    s->gs = calloc(1u, sizeof(CnfGs));
  }
  CnfGs *gs = s->gs;
  if (gs == NULL || gs->stopped || !cnf_gs_reserve(gs, s->n) ||
      !cnf_gs_record(gs, id, c) || s->cguard[id] || (s->cindexed[id] & 2u)) {
    return 0u;
  }
  gs->visits = CNF_GS_VISITS;
  u8 keep[FOL_MAX_LITS];
  memset(keep, 1, c->n_lits);
  CnfGsCore best = {0};
  if (!cnf_gs_probe(s, id, keep, &best) || !best.n || !memcmp(keep, best.keep, c->n_lits)) {
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
      return 1u;
    }
    return 0u;
  }
  for (u32 j = 0u; j < c->n_lits && gs->visits && !g_cnf_late; j++) {
    if (best.keep[j]) {
      CnfGsCore trial = {0};
      memcpy(keep, best.keep, c->n_lits);
      keep[j] = 0u;
      if (cnf_gs_probe(s, id, keep, &trial) && trial.n) {
        best = trial;
      }
    }
  }
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  if (gs->nparents + best.n > CNF_GS_MAX_WORDS) {
    return 0u;
  }
  u32 n = 0u;
  for (u32 j = 0u; j < c->n_lits; j++) {
    n += best.keep[j];
  }
  // Leave branch closure to the splitter. Publishing a guarded empty
  // needs both a proof record and a persistent SAT refutation mask.
  if (!n && s->cassume[id]) {
    return 0u;
  }
  u32 *parents = malloc(best.n * sizeof(u32));
  FolClause *d = fol_clause_new(n);
  if (parents == NULL || d == NULL) {
    free(parents);
    fol_clause_free(d);
    return 0u;
  }
  memcpy(parents, best.parents, best.n * sizeof(u32));
  u32 k = 0u;
  for (u32 j = 0u; j < c->n_lits; j++) {
    if (best.keep[j]) {
      d->lits[k++] = c->lits[j];
    }
  }
  u32 rid = s->n;
  // All supporting rows are valid under the target's assumptions.
  // Keep the original alone as the source of queue and goal metadata.
  if (n) {
    fol_clause_canon_vars(d);
  }
  if (cnf_add_aged(s, d, FOL_INF_GS, id, FOL_NO_PARENT, id) < 0) {
    free(parents);
    fol_clause_free(d);
    return 0u;
  }
  gs->rows[rid].parents = parents;
  gs->rows[rid].nparents = best.n;
  gs->nparents += best.n;
  cnf_trace_new(s, d, FOL_INF_GS, id, FOL_NO_PARENT, rid);
  if (!n) {
    s->status = ATP_PROVED;
    return 1u;
  }
  s->cpicked[rid] = s->cpicked[id];
  cnf_retire(s, id);
  cnf_retired_by(s, id, rid, FOL_NO_PARENT);
  *pid = rid;
  return 0u;
}

static void cnf_gs_inputs(CnfState *s) {
  s->gs_entered = 1u;
  // The unprocessed stack presents the initial clauses last first.
  for (u32 i = s->n; i-- > 0u && s->status == ATP_RUNNING;) {
    if (cnf_late_tick()) {
      s->status = ATP_ABORTED;
      break;
    }
    if (!s->cpicked[i] || (s->cindexed[i] & 2u)) {
      u32 id = i;
      if (!cnf_gs_selected(s, &id) && s->irw) {
        cnf_irw_selected(s, &id);
      }
    }
  }
}
