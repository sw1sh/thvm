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

static int lo_step(LoState *s, u16 a, u16 b, int p, int q, int negative) {
  if (!p || s->stop || s->steps == LO_STEPS ||
      (!(s->steps & 31u) && lo_late(s))) {
    s->stop = 1;
    return 0;
  }
  u16 x = lo_save(s, a), y = lo_save(s, b);
  LoTrace *t = s->trace;
  if (!negative) {
    u32 h = lo_hash(0u, x, y) & (2u * LO_STEPS - 1u);
    while (t->proof[h]) {
      LoInference r = t->row[t->proof[h]];
      if (r.a == x && r.b == y) {
        return t->proof[h];
      }
      h = (h + 1u) & (2u * LO_STEPS - 1u);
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

// Parents always precede the row that cites them. Mark them in one
// backward pass, then renumber in input order as the proof is printed.
static int lo_trace(LoState *s, int id) {
  if (!id || s->stop) {
    return 0;
  }
  LoTrace *t = s->trace;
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
