// cdcl_congruence: variables the clauses define alike become one. Congruence
// closure over the conjunctions among the clauses (Biere, Fazekas, Fleury and
// Froleyks, "Clausal Congruence Closure", SAT 2024; Kissat's congruence.c,
// without its parity and if-then-else gates): x | ~a | ~b with ~x | a and
// ~x | b is the gate x = a & b, two gates with the same inputs have equal
// outputs, and a gate over the class representatives of its inputs may then
// match another one, or lose all inputs but one, which its output equals.
// Every step names the clauses it follows from (CDCL_SIMP_MANY), so a core
// still leads back to the clauses given. Included from simp.c.

typedef struct {
  CdclLit out;
  u32     base;                // the clause with the output
  u32     by;                  // in defs: the binary clauses, one an input
  u32     off, n;              // in ins: the inputs, over representatives
  u8      dead, known;         // known: in the table
} CdclGate;

typedef struct {
  CdclGate *g;
  u32       n, cap;
  CdclVec   ins, defs;
  CdclVec  *occ;               // by literal: the gates with that input
  u32      *implied;           // by literal, scratch: 1 + the binary clause that gives it
  u32      *tab;               // gates by inputs, 1 + the number; a gate that changed leaves an entry
  u32       tab_cap, tab_n;
  CdclVec   todo;              // the variables that joined another's class
  u32       head;
} CdclGates;

static CdclLit cdcl_simp_root(const CdclSimp *p, CdclLit l) {
  for (CdclLit r; (r = p->rep[cdcl_var(l)] ^ (l & 1u)) != l;) {
    l = r;
  }
  return l;
}

// --- what a step follows from -----------------------------------------------

static u32 cdcl_why_open(CdclSimp *p) {
  u32 at = p->ante.n;
  cdcl_vec_push(p, &p->ante, 0u);
  return at;
}

// The steps that make l equal to its representative.
static void cdcl_why_equal(CdclSimp *p, CdclLit l) {
  for (CdclLit r; (r = p->rep[cdcl_var(l)] ^ (l & 1u)) != l; l = r) {
    cdcl_vec_push(p, &p->ante, p->why[cdcl_var(l)]);
  }
}

// The clauses of gate k and the classes of its inputs.
static void cdcl_why_gate(CdclSimp *p, const CdclGates *q, u32 k) {
  const CdclGate *g = &q->g[k];
  const CdclRec *c = &p->rec[g->base];
  cdcl_vec_push(p, &p->ante, g->base);
  for (u32 i = 0; i + 1u < c->n; i++) {
    cdcl_vec_push(p, &p->ante, q->defs.d[g->by + i]);
  }
  for (u32 i = 0; i < c->n; i++) {
    if (p->lit[c->off + i] != g->out) {
      cdcl_why_equal(p, p->lit[c->off + i]);
    }
  }
}

static void cdcl_why_close(CdclSimp *p, u32 at) {
  if (!p->oom) {
    p->ante.d[at] = p->ante.n - at - 1u;
  }
}

// --- the classes --------------------------------------------------------------

// x equals y, by the open reasons. 0 when they are opposite, which leaves the
// empty clause, or without memory.
static int cdcl_merge(CdclSimp *p, CdclGates *q, CdclLit x, CdclLit y, u32 at) {
  CdclLit r = cdcl_simp_root(p, x), t = cdcl_simp_root(p, y);
  if (r == t) {
    p->ante.n = at;
    return !p->oom;
  }
  cdcl_why_equal(p, x);
  cdcl_why_equal(p, y);
  cdcl_why_close(p, at);
  if (r == (t ^ 1u)) {
    p->tmp.n = 0u;
    cdcl_simp_put(p, at, CDCL_SIMP_MANY);
    return 0;
  }
  if (p->oom || !cdcl_grow((void **)&p->rec, &p->rec_cap, (u64)p->nrec + 1u, sizeof(CdclRec))) {
    p->oom = 1u;
    return 0;
  }
  if (p->weight[cdcl_var(r)] > p->weight[cdcl_var(t)]) {
    CdclLit s = r;
    r = t;
    t = s;
  }
  u32 v = cdcl_var(r);
  p->rep[v] = t ^ (r & 1u);
  p->why[v] = p->nrec;
  p->weight[cdcl_var(t)] += p->weight[v];
  p->rec[p->nrec++] = (CdclRec){ 0u, p->nlit, 0u, at, CDCL_SIMP_MANY, 1u, 0u };
  p->merged++;
  return cdcl_vec_push(p, &q->todo, v);
}

// --- the gates ----------------------------------------------------------------

static int cdcl_lit_cmp(const void *a, const void *b) {
  CdclLit x = *(const CdclLit *)a, y = *(const CdclLit *)b;
  return (x > y) - (x < y);
}

fn u32 cdcl_gate_slot(const CdclGates *q, u32 k) {
  u64 h = 0u;
  for (u32 i = 0; i < q->g[k].n; i++) {
    h = (h ^ q->ins.d[q->g[k].off + i]) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 32;
  }
  return (u32)h & (q->tab_cap - 1u);
}

// The gate with the inputs of k in the table, or k itself, put there.
static u32 cdcl_gate_match(CdclGates *q, u32 k) {
  const CdclGate *g = &q->g[k];
  u32 at = cdcl_gate_slot(q, k);
  for (; q->tab[at] != 0u; at = (at + 1u) & (q->tab_cap - 1u)) {
    u32 j = q->tab[at] - 1u;
    const CdclGate *h = &q->g[j];
    if (j != k && !h->dead && h->n == g->n &&
        memcmp(q->ins.d + h->off, q->ins.d + g->off, g->n * sizeof(u32)) == 0) {
      return j;
    }
  }
  q->tab[at] = k + 1u;
  q->tab_n++;
  q->g[k].known = 1u;
  return k;
}

// Room in the table for one more entry; what is left of old ones goes.
static int cdcl_gate_room(CdclSimp *p, CdclGates *q) {
  if (2u * (q->tab_n + 1u) <= q->tab_cap) {
    return 1;
  }
  u32 cap = 1024u;
  while (cap < 4u * q->n) {
    cap *= 2u;
  }
  free(q->tab);
  q->tab = (u32 *)calloc(cap, sizeof(u32));
  if (q->tab == NULL) {
    p->oom = 1u;
    return 0;
  }
  q->tab_cap = cap;
  q->tab_n = 0u;
  for (u32 k = 0; k < q->n; k++) {
    if (!q->g[k].dead && q->g[k].known) {
      u32 at = cdcl_gate_slot(q, k);
      while (q->tab[at] != 0u) {
        at = (at + 1u) & (cap - 1u);
      }
      q->tab[at] = k + 1u;
      q->tab_n++;
    }
  }
  return 1;
}

// Gate k over the representatives of its inputs, which may decide its output
// or give it to a class; fresh: not in the table yet. 0 as cdcl_merge.
static int cdcl_gate_settle(CdclSimp *p, CdclGates *q, u32 k, int fresh) {
  CdclGate *g = &q->g[k];
  u32 *in = q->ins.d + g->off, m = 0u;
  CdclLit out = cdcl_simp_root(p, g->out);
  int clash = 0, idle = 0, changed = fresh;
  for (u32 i = 0; i < g->n; i++) {
    CdclLit l = cdcl_simp_root(p, in[i]);
    changed |= l != in[i];
    if (!p->mark[l]) {
      clash |= p->mark[l ^ 1u] || l == (out ^ 1u);
      idle |= l == out;
      p->mark[l] = 1u;
      in[m++] = l;
    }
  }
  for (u32 i = 0; i < m; i++) {
    p->mark[in[i]] = 0u;
  }
  g->n = m;
  if (!changed) {
    return 1;
  }
  g->dead = clash || idle || m == 1u;
  if (clash) {
    u32 at = cdcl_why_open(p);
    cdcl_why_gate(p, q, k);
    cdcl_why_equal(p, g->out);
    cdcl_why_close(p, at);
    p->tmp.n = 0u;
    return cdcl_vec_push(p, &p->tmp, g->out ^ 1u) && cdcl_simp_put(p, at, CDCL_SIMP_MANY);
  }
  if (idle) {
    return 1;
  }
  u32 j = k;
  if (m > 1u) {
    qsort(in, m, sizeof(u32), cdcl_lit_cmp);
    if (!cdcl_gate_room(p, q)) {
      return 0;
    }
    j = cdcl_gate_match(q, k);
    if (j == k) {
      return 1;
    }
    g->dead = 1u;
  }
  u32 at = cdcl_why_open(p);
  cdcl_why_gate(p, q, k);
  if (m > 1u) {
    cdcl_why_gate(p, q, j);
  }
  return cdcl_merge(p, q, g->out, m > 1u ? q->g[j].out : in[0], at);
}

// The gates with output x, and the variables a pair of binary clauses makes
// equal to it. 0 also when no time is left.
static int cdcl_gates_of(CdclSimp *p, CdclGates *q, CdclLit x) {
  const CdclVec *with = &p->occ[x], *against = &p->occ[x ^ 1u];
  u32 n = 0u;
  int ok = 1;
  for (u32 j = 0; j < against->n; j++) {
    const CdclRec *c = &p->rec[against->d[j]];
    if (!c->dead && c->n == 2u) {
      CdclLit a = p->lit[c->off] ^ p->lit[c->off + 1u] ^ x ^ 1u;
      n += q->implied[a] == 0u;
      q->implied[a] = against->d[j] + 1u;
    }
  }
  for (u32 j = 0; n > 0u && j < with->n && ok; j++) {
    u32 r = with->d[j], k = p->rec[r].n;
    const CdclLit *l = p->lit + p->rec[r].off;
    if (p->rec[r].dead || k < 2u || k - 1u > n) {
      continue;
    }
    u32 i = 0u;
    while (i < k && (l[i] == x || q->implied[l[i] ^ 1u] != 0u)) {
      i++;
    }
    ok = !cdcl_simp_late(p, i + 1u);
    if (i < k) {
      continue;
    }
    if (k == 2u) {
      CdclLit a = l[0] ^ l[1] ^ x ^ 1u;
      if (x < a) {
        u32 at = cdcl_why_open(p);
        cdcl_vec_push(p, &p->ante, r);
        cdcl_vec_push(p, &p->ante, q->implied[a] - 1u);
        ok &= cdcl_merge(p, q, x, a, at);
      }
      continue;
    }
    if (!cdcl_grow((void **)&q->g, &q->cap, (u64)q->n + 1u, sizeof(CdclGate))) {
      p->oom = 1u;
      break;
    }
    q->g[q->n++] = (CdclGate){ x, r, q->defs.n, q->ins.n, k - 1u, 0u, 0u };
    for (i = 0u; i < k; i++) {
      if (l[i] != x) {
        cdcl_vec_push(p, &q->ins, l[i] ^ 1u);
        cdcl_vec_push(p, &q->defs, q->implied[l[i] ^ 1u] - 1u);
        p->weight[cdcl_var(l[i])]++;
      }
    }
  }
  for (u32 j = 0; j < against->n; j++) {
    const CdclRec *c = &p->rec[against->d[j]];
    if (!c->dead && c->n == 2u) {
      q->implied[p->lit[c->off] ^ p->lit[c->off + 1u] ^ x ^ 1u] = 0u;
    }
  }
  return ok && !p->oom;
}

// Variable v gives way to its representative in every clause and takes its
// value in a model.
static int cdcl_simp_replace(CdclSimp *p, u32 v) {
  const u32 value[] = { 2u * v, cdcl_simp_root(p, 2u * v) ^ 1u, 2u, 2u * v + 1u, 1u };
  for (u32 i = 0; i < 5u; i++) {
    cdcl_vec_push(p, &p->elim, value[i]);
  }
  p->gone[v] = 1u;
  for (u32 side = 0; side < 2u; side++) {
    CdclVec *o = &p->occ[2u * v + side];
    for (u32 j = 0; j < o->n && !p->oom; j++) {
      u32 r = o->d[j], at = cdcl_why_open(p);
      if (p->rec[r].dead) {
        p->ante.n = at;
        continue;
      }
      int holds = 0;
      p->tmp.n = 0u;
      cdcl_vec_push(p, &p->ante, r);
      for (u32 i = 0; i < p->rec[r].n && !p->oom; i++) {
        CdclLit l = p->lit[p->rec[r].off + i], t = cdcl_simp_root(p, l);
        cdcl_why_equal(p, l);
        holds |= p->mark[t ^ 1u];
        if (!p->mark[t] && cdcl_vec_push(p, &p->tmp, t)) {
          p->mark[t] = 1u;
        }
      }
      for (u32 i = 0; i < p->tmp.n; i++) {
        p->mark[p->tmp.d[i]] = 0u;
      }
      cdcl_why_close(p, at);
      p->work += p->rec[r].n;
      if (holds) {
        p->ante.n = at;
      } else if (!cdcl_simp_put(p, at, CDCL_SIMP_MANY)) {
        return 0;
      }
      cdcl_simp_kill(p, r);
    }
    free(o->d);
    *o = (CdclVec){ NULL, 0u, 0u };
  }
  return !p->oom;
}

// 0 when the empty clause came out, or no memory is left.
static int cdcl_congruence(CdclSimp *p) {
  CdclGates q = {0};
  size_t nl = 2u * (size_t)p->nvars + 2u;
  q.occ     = (CdclVec *)calloc(nl, sizeof(CdclVec));
  q.implied = (u32 *)calloc(nl, sizeof(u32));
  p->oom   |= q.occ == NULL || q.implied == NULL;
  u32 before = p->merged;
  int go = !p->oom;
  for (CdclLit x = 0; go && x < 2u * p->nvars; x++) {
    if (p->nocc[x] > 0u && p->nocc[x ^ 1u] > 0u) {
      go = cdcl_gates_of(p, &q, x);
    }
  }
  int ok = p->empty == CDCL_NONE && !p->oom;
  for (u32 k = 0; ok && k < q.n; k++) {
    ok = cdcl_gate_settle(p, &q, k, 1);
    for (u32 i = 0; ok && !q.g[k].dead && i < q.g[k].n; i++) {
      ok = cdcl_vec_push(p, &q.occ[q.ins.d[q.g[k].off + i]], k);
    }
  }
  while (ok && q.head < q.todo.n && !cdcl_simp_late(p, 1u)) {
    u32 v = q.todo.d[q.head++];
    for (CdclLit l = 2u * v; ok && l < 2u * v + 2u; l++) {
      const CdclVec *o = &q.occ[l];
      for (u32 j = 0; ok && j < o->n; j++) {
        u32 k = o->d[j];
        if (!q.g[k].dead) {
          p->work += q.g[k].n;
          ok = cdcl_gate_settle(p, &q, k, 0) &&
               (q.g[k].dead || cdcl_vec_push(p, &q.occ[cdcl_simp_root(p, l)], k));
        }
      }
    }
  }
  for (u32 v = 0; ok && p->merged > before && v < p->nvars; v++) {
    if (p->rep[v] != 2u * v && !p->gone[v]) {
      ok = cdcl_simp_replace(p, v);
    }
  }
  p->gates += q.n;
  for (size_t l = 0; q.occ != NULL && l < nl; l++) {
    free(q.occ[l].d);
  }
  free(q.occ); free(q.implied); free(q.g); free(q.ins.d); free(q.defs.d);
  free(q.tab); free(q.todo.d);
  return ok && p->empty == CDCL_NONE && !p->oom;
}
