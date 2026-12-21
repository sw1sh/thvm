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

static int lo_general_rule(const LoTrace *t, int q) {
  while (q > 0 && !t->row[q].q && !t->row[q].negative) {
    q = t->row[q].p;
  }
  return q;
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
  q = lo_general_rule(t, q);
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

static int lo_changed_child(LoTerm a, LoTerm b) {
  if (a.op != b.op || !lo_arity(a.op) || (a.a != b.a && a.b != b.b)) {
    return -1;
  }
  return a.a == b.a;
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
    int side = lo_changed_child(a, b);
    if (side < 0) {
      return;
    }
    x = side ? a.b : a.a;
    y = side ? b.b : b.a;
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

typedef struct {
  Term term;
  u16  size;
  u8   ground;
} LoNative;

// Saved children precede their parents. Rebuild each term once for the
// same unit matcher used in clausal proof output and independent replay.
static void lo_native_term(const LoState *s, LoNative *v, u32 i) {
  LoTerm u = s->trace->term[i];
  if (u.op == LO_VAR) {
    if (u.a < REWRITE_MAX_VAR) {
      v[i] = (LoNative){term_new_fvr(u.a), 1u, 0u};
    }
    return;
  }
  if (u.op == LO_PAIR || u.op == LO_COND) {
    return;
  }
  u32 n = lo_arity(u.op);
  if ((n && !v[u.a].term) || (n == 2u && !v[u.b].term)) {
    return;
  }
  u32 size = 1u + (n ? v[u.a].size : 0u) + (n == 2u ? v[u.b].size : 0u);
  if (size <= 255u) {
    Term args[] = {n ? v[u.a].term : 0u, n == 2u ? v[u.b].term : 0u};
    u8 ground = (!n || v[u.a].ground) && (n != 2u || v[u.b].ground);
    v[i] = (LoNative){term_new_ctr(lo_label(s, u.op), args, n), (u16)size, ground};
  }
}

static int lo_native_pair(const LoTrace *t, const LoNative *v, FolClause **clauses,
                          int count, int id, Term *a, Term *b) {
  if (id < 0 && -id <= count) {
    const FolClause *c = clauses[-id - 1];
    if (!fof_fd_unit(c) || c->lits[0].sign) {
      return 0;
    }
    *a = term_ctr_at(c->lits[0].atom, 0u);
    *b = term_ctr_at(c->lits[0].atom, 1u);
    return 1;
  }
  if (id <= 0 || !t->live[id]) {
    return 0;
  }
  LoInference r = t->row[id];
  if (r.negative || r.clause || v[r.a].size + v[r.b].size > 255u) {
    return 0;
  }
  *a = v[r.a].term;
  *b = v[r.b].term;
  return *a && *b;
}

static int lo_match_pair(Term a, Term b, Term x, Term y) {
  RewriteSubst sub = {{0}};
  return thvm_match(a, x, &sub) && thvm_match(b, y, &sub);
}

// An explicit host instance witnesses the overlap substitution. Walk
// the single changed branch while the general host has a nonvariable
// position. The rule has a separate substitution shared by its faces.
static int lo_overlap(const LoTrace *t, const LoNative *v, LoInference host, LoInference dst,
                      Term a, Term b, Term l, Term h) {
  if (!v[host.a].term || !v[host.b].term || v[host.a].size + v[host.b].size > 255u ||
      pc_max_var(a) > REWRITE_MAX_VAR / 2 || pc_max_var(b) > REWRITE_MAX_VAR / 2 ||
      pc_max_var(l) > REWRITE_MAX_VAR / 2 || pc_max_var(h) > REWRITE_MAX_VAR / 2) {
    return 0;
  }
  for (int k = 0; k < 2; k++) {
    u16 changed = k ? host.a : host.b, fixed = k ? host.b : host.a;
    if (fixed != dst.a && fixed != dst.b) {
      continue;
    }
    for (int flip = 0; flip < 2; flip++) {
      Term p = flip ? b : a;
      if (!lo_match_pair(p, flip ? a : b, v[changed].term, v[fixed].term)) {
        continue;
      }
      u16 x = changed, y = fixed == dst.a ? dst.b : dst.a;
      while (x != y && term_tag(p) == TAG_CTR) {
        if ((term_tag(l) == TAG_CTR && lo_match_pair(l, h, v[x].term, v[y].term)) ||
            (term_tag(h) == TAG_CTR && lo_match_pair(h, l, v[x].term, v[y].term))) {
          return 1;
        }
        LoTerm u = t->term[x], w = t->term[y];
        int side = lo_changed_child(u, w);
        if (side < 0) {
          break;
        }
        p = term_ctr_at(p, (u32)side);
        x = side ? u.b : u.a;
        y = side ? w.b : w.a;
      }
    }
  }
  return 0;
}

// The final rule may discard an argument changed by an earlier rewrite.
// Keep the rule and try it directly on the host's earlier versions. A
// successful match also accounts for any intervening instantiations.
static void lo_try_host(const LoTrace *t, const LoNative *v, FolClause **clauses,
                        int count, int i, LoInference *r) {
  Term l, h, x, y;
  if (!lo_native_pair(t, v, clauses, count, r->q, &l, &h) ||
      !lo_native_pair(t, v, clauses, count, i, &x, &y)) {
    return;
  }
  int p = r->p;
  for (int j = 0; j < 4 && p > 0; j++) {
    LoInference host = t->row[p];
    if (host.negative || host.clause) {
      break;
    }
    p = host.p;
    Term a, b;
    if (!lo_native_pair(t, v, clauses, count, p, &a, &b)) {
      continue;
    }
    if (pc_demod_eq(l, h, a, b, x, y)) {
      r->p = p;
    } else if (!j && !host.q && pc_demod_eq(a, b, l, h, x, y)) {
      // The more general host can match the rule even when the rule
      // cannot match the host until after instantiation.
      r->p = r->q;
      r->q = p;
      return;
    } else if (!j && !host.q && lo_overlap(t, v, host, *r, a, b, l, h)) {
      r->p = p;
    }
  }
}

// A substitution changes a term's size by a sum of the variable
// multiplicities times the extra symbols in the corresponding bindings.
static void lo_slice_sizes(CliSliceStep *z) {
  if (!z->l || pc_max_var(z->l) > WMO_VAR_CNT_CAP || pc_max_var(z->r) > WMO_VAR_CNT_CAP) {
    return;
  }
  u16 a[WMO_VAR_CNT_CAP] = {0}, b[WMO_VAR_CNT_CAP] = {0};
  wmo_var_counts(z->l, a);
  wmo_var_counts(z->r, b);
  z->no_shrink = z->left <= z->right;
  z->no_grow = z->left >= z->right;
  z->ground = 1u;
  for (u32 j = 0u; j < WMO_VAR_CNT_CAP; j++) {
    z->no_shrink &= a[j] <= b[j];
    z->no_grow &= a[j] >= b[j];
    z->ground &= !(a[j] || b[j]);
  }
}

// Input clauses precede the proof in the completion writer's array.
// Its zero reference denotes a missing second parent.
static u32 lo_slice_index(int p, int count) {
  return (u32)(p > 0 ? count + p : -p);
}

static int lo_slice_parent(u32 p, u32 count) {
  return p > count ? (int)(p - count) : -(int)p;
}

static void lo_slice(LoTrace *t, const LoNative *v, FolClause **clauses, int count,
                     int id, double end) {
  if (cli_wall_now() >= end || embedded_abort_requested()) {
    return;
  }
  u32 n = (u32)(count + id);
  CliSliceStep *step = embedded_calloc(n + 1u, sizeof *step);
  if (!step) {
    return;
  }
  for (int i = 1; i <= id; i++) {
    if (!(i & 127) && (cli_wall_now() >= end || embedded_abort_requested())) {
      goto finish;
    }
    if (t->live[i] != 2u) {
      continue;
    }
    const LoInference *r = t->row + i;
    if (r->p < -count || r->q < -count) {
      goto finish;
    }
    CliSliceStep *z = step + count + i;
    z->a = lo_slice_index(r->p, count);
    z->b = lo_slice_index(r->q, count);
    step[z->a].users++;
    if (z->b) {
      step[z->b].users++;
    }
    if (!r->negative && !r->clause) {
      z->kind = r->q ? CLI_SLICE_RW : CLI_SLICE_OTHER;
      if (lo_native_pair(t, v, clauses, count, i, &z->l, &z->r)) {
        z->left = (u8)v[r->a].size;
        z->right = (u8)v[r->b].size;
        z->ground = v[r->a].ground && v[r->b].ground;
      } else {
        z->l = 0u;
      }
    }
  }
  for (int k = 1; k <= count; k++) {
    CliSliceStep *z = step + k;
    if (z->users && lo_native_pair(t, v, clauses, count, -k, &z->l, &z->r)) {
      cli_slice_measure(z);
      lo_slice_sizes(z);
    }
  }
  cli_slice_reduce_steps(step, n, end, (u32)count, embedded_abort_requested);
  for (int i = 1; i <= id; i++) {
    const CliSliceStep *z = step + count + i;
    if (z->changed && !z->removed) {
      t->row[i].p = lo_slice_parent(z->a, (u32)count);
      t->row[i].q = lo_slice_parent(z->b, (u32)count);
    }
    if (t->live[i] == 2u && !z->removed) {
      t->row[i].q = lo_general_rule(t, t->row[i].q);
    }
  }
finish:
  embedded_free(step);
}

static void lo_fold_hosts(LoState *s, int id, FolClause **clauses, int count, double end) {
  if (!clauses || cli_wall_now() >= end || embedded_abort_requested()) {
    return;
  }
  LoTrace *t = s->trace;
  u64 mark = thvm_atp_heap_checkpoint();
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  if (mark + 3u * t->n + 64u >= limit) {
    return;
  }
  LoNative *v = embedded_calloc((size_t)t->n + 1u, sizeof *v);
  if (!v) {
    return;
  }
  for (u32 i = 1u; i <= t->n; i++) {
    if (!(i & 127u) && (cli_wall_now() >= end || embedded_abort_requested())) {
      goto finish;
    }
    lo_native_term(s, v, i);
  }
  t->live[id] = 2u;
  for (int i = id; i > 0; i--) {
    if (!(i & 7) && (cli_wall_now() >= end || embedded_abort_requested())) {
      goto finish;
    }
    if (t->live[i] != 2u) {
      continue;
    }
    LoInference *r = t->row + i;
    if (!r->negative && !r->clause && r->p > 0 && r->q) {
      lo_try_host(t, v, clauses, count, i, r);
    }
    if (r->p > 0) {
      t->live[r->p] = 2u;
    }
    if (r->q > 0) {
      t->live[r->q] = 2u;
    }
  }
  lo_slice(t, v, clauses, count, id, end);
finish:
  thvm_atp_heap_reset(mark);
  embedded_free(v);
  lo_mark(t, id);
}

// Parents always precede the row that cites them. Renumber in input order.
static int lo_trace(LoState *s, int id, FolClause **clauses, int count) {
  if (!id || s->stop) {
    return 0;
  }
  LoTrace *t = s->trace;
  lo_mark(t, id);
  if (cli_shorten_proof()) {
    double now = cli_wall_now();
    double end = now + fmin(0.003, (s->end - now - 0.002) * 0.1);
    lo_shorten(s, id, end);
    lo_fold_hosts(s, id, clauses, count, end);
    lo_shorten(s, id, end);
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
