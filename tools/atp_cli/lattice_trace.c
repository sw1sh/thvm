// A proof may outlive several diagrams. Keep only the terms cited
// by recorded equations. A local slot loses its saved id on reuse.
static u16 lo_save(LoState *s, u16 x) {
  LoTrace *t = s->trace;
  if (s->saved[x] || s->stop) {
    return s->saved[x];
  }
  LoTerm u = s->term[x];
  u32 arity = lo_arity(u.op);
  if (arity) {
    u.a = lo_save(s, u.a);
  }
  if (arity == 2u) {
    u.b = lo_save(s, u.b);
  }
  u32 h = lo_hash(u.op, u.a, u.b) & (2u * LO_KEEP - 1u);
  while (t->node[h]) {
    LoTerm a = t->term[t->node[h]];
    if (a.op == u.op && a.a == u.a && a.b == u.b) {
      s->saved[x] = t->node[h];
      return s->saved[x];
    }
    h = (h + 1u) & (2u * LO_KEEP - 1u);
  }
  if (s->stop || t->n >= LO_KEEP) {
    s->stop = 1;
    return 0u;
  }
  t->term[++t->n] = u;
  t->node[h] = s->saved[x] = (u16)t->n;
  return s->saved[x];
}

static u32 lo_proof_slot(const LoTrace *t, u16 x, u16 y) {
  u32 h = lo_hash(0u, x, y) & (2u * LO_STEPS - 1u);
  while (t->proof[h]) {
    LoInference r = t->row[t->proof[h]];
    if (r.a == x && r.b == y) {
      break;
    }
    h = (h + 1u) & (2u * LO_STEPS - 1u);
  }
  return h;
}

static int lo_step(LoState *s, u16 a, u16 b, int p, int q, int negative) {
  if (!p || s->stop || s->steps == LO_STEPS ||
      (!(s->steps & 31u) && lo_late(s))) {
    s->stop = 1;
    return 0;
  }
  u16 x = lo_save(s, a), y = lo_save(s, b);
  LoTrace *t = s->trace;
  if (!negative) {
    u32 h = lo_proof_slot(t, x, y);
    if (t->proof[h]) {
      return t->proof[h];
    }
    t->proof[h] = s->steps + 1u;
  }
  // A rewrite specializes its rule at the occurrence being changed.
  // The host equation retains its own context.
  while (q > 0 && !t->row[q].q && !t->row[q].negative) {
    q = t->row[q].p;
  }
  t->row[++s->steps] = (LoInference){x, y, p, q, negative, NULL};
  return (int)s->steps;
}

static void lo_mark(LoTrace *t, int id) {
  memset(t->live, 0, (size_t)(id + 1) * sizeof *t->live);
  t->live[id] = 1u;
  for (int i = id; i > 0; i--) {
    if (!t->live[i]) {
      continue;
    }
    LoInference r = t->row[i];
    if (r.p > 0) {
      t->live[r.p] = 1u;
    }
    if (r.q > 0) {
      t->live[r.q] = 1u;
    }
  }
}

typedef struct {
  u16 head[LO_KEEP + 1], next[2 * (LO_STEPS + 1)];
  u16 cost[LO_STEPS + 1], alias[LO_STEPS + 1];
} LoShort;

static int lo_earlier(const LoTrace *t, u16 x, u16 y, int i) {
  int q = t->proof[lo_proof_slot(t, x, y)];
  return q && q < i && t->live[q] ? q : 0;
}

static int lo_rule_parent(const LoTrace *t, const LoShort *w, int q) {
  while (q > 0) {
    q = w->alias[q];
    LoInference r = t->row[q];
    if (r.negative || r.clause) {
      return q;
    }
    if (!r.q) {
      q = r.p;
      continue;
    }
    // Rewriting one side of u = u lifts the rule through a context.
    // A caller can use the same rule directly inside that context.
    if (r.p > 0) {
      LoInference host = t->row[r.p];
      if (!host.negative && !host.clause && host.a == host.b) {
        q = r.q;
        continue;
      }
    }
    break;
  }
  return q;
}

static u32 lo_price(const LoTrace *t, const LoShort *w, int id) {
  return id <= 0 || t->live[id] == 2u ? 0u : w->cost[id];
}

// Only one position may differ. Saved term ids include the argument order
// and variable identity, so an unchanged sibling needs no substitution.
static void lo_short_rule(LoTrace *t, const LoShort *w, int i, int host, u16 x, u16 y,
                          u32 *cost) {
  while (x != y) {
    int q = lo_earlier(t, x, y, i);
    if (!q) {
      q = lo_earlier(t, y, x, i);
    }
    if (q) {
      q = lo_rule_parent(t, w, q);
      u32 n = lo_price(t, w, host) + (host == q ? 0u : lo_price(t, w, q));
      if (n < *cost) {
        *cost = n;
        t->row[i].p = host;
        t->row[i].q = q;
      }
    }
    LoTerm a = t->term[x], b = t->term[y];
    if (a.op != b.op || !lo_arity(a.op) || (a.a != b.a && a.b != b.b)) {
      return;
    }
    x = a.a == b.a ? a.b : a.a;
    y = a.a == b.a ? b.b : b.a;
  }
}

// Find earlier equations sharing one side, then look up a single rewrite
// for the other. Restrict both citations to the original proof. Selecting a
// different pair can only drop rows. A 2 marks a parent already requested
// by a later step, whose cost is shared.
static void lo_shorten(LoState *s, int id, double end) {
  if (cli_wall_now() >= end || embedded_abort_requested()) {
    return;
  }
  LoTrace *t = s->trace;
  LoShort *w = embedded_calloc(1u, sizeof *w);
  if (w == NULL) {
    return;
  }
  for (int i = 1; i <= id; i++) {
    if (!t->live[i]) {
      continue;
    }
    LoInference *r = &t->row[i];
    w->alias[i] = (u16)i;
    if (r->p > 0) {
      r->p = w->alias[r->p];
    }
    if (r->q > 0) {
      r->q = lo_rule_parent(t, w, r->q);
    }
    u32 cost = 1u + lo_price(t, w, r->p) + lo_price(t, w, r->q);
    w->cost[i] = (u16)(cost < UINT16_MAX ? cost : UINT16_MAX);
    if (r->negative || r->clause) {
      continue;
    }
    int earlier = lo_earlier(t, r->b, r->a, i);
    if (earlier) {
      w->alias[i] = (u16)earlier;
      continue;
    }
    for (int k = 0; k < 2; k++) {
      u16 x = k ? r->b : r->a;
      w->next[2 * i + k] = w->head[x];
      w->head[x] = (u16)(2 * i + k);
    }
  }
  u32 probes = 0u;
  t->live[id] = 2u;
  for (int i = id; i > 0; i--) {
    if (t->live[i] != 2u) {
      continue;
    }
    LoInference *r = &t->row[i];
    if (!r->negative && !r->clause && r->q) {
      u32 cost = lo_price(t, w, r->p) + lo_price(t, w, r->q);
      for (int k = 0; k < 2 && cost; k++) {
        u16 x = k ? r->b : r->a, y = k ? r->a : r->b;
        for (u16 e = w->head[x]; e && cost; e = w->next[e]) {
          if (!(probes++ & 127u) &&
              (probes > 65536u || cli_wall_now() >= end || embedded_abort_requested())) {
            goto finish;
          }
          int j = e >> 1;
          if (j < i && lo_price(t, w, j) < cost) {
            u16 z = e & 1u ? t->row[j].a : t->row[j].b;
            lo_short_rule(t, w, i, j, z, y, &cost);
          }
        }
      }
    }
    if (r->p > 0) {
      t->live[r->p] = 2u;
    }
    if (r->q > 0) {
      t->live[r->q] = 2u;
    }
  }
finish:
  embedded_free(w);
  lo_mark(t, id);
}

// Parents always precede the row that cites them. Renumber in input order.
static int lo_trace(LoState *s, int id) {
  if (!id || s->stop) {
    return 0;
  }
  LoTrace *t = s->trace;
  lo_mark(t, id);
  if (cli_shorten_proof()) {
    double now = cli_wall_now();
    lo_shorten(s, id, now + fmin(0.003, (s->end - now - 0.002) * 0.1));
  }
  s->steps = 0u;
  for (int i = 1; i <= id && !s->stop; i++) {
    if (!t->live[i]) {
      continue;
    }
    LoInference r = t->row[i];
    r.p = r.p > 0 ? t->live[r.p] : r.p;
    r.q = r.q > 0 ? t->live[r.q] : r.q;
    t->live[i] = (u16)lo_emit(s, r);
  }
  return s->stop ? 0 : t->live[id];
}
