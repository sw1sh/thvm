// Pointwise Horn rules encoded by conditional equations. A node is a
// unary predicate and a required constant value. A subject has its own
// closure. Only rules that can reach the ground disequation are fired.
enum { DM_TESTS = 32, DM_ARGS = 8, DM_LIMIT = 262144 };

typedef struct {
  Term value;
  u32 label, incoming, uses, seen;
  int parent, proof;
  u8 needed;
} DmNode;

typedef struct {
  u32 head, next, first, count, seen, hits;
  int cond;
} DmRule;

typedef struct {
  u32 node, row, next;
} DmUse;

typedef struct {
  Term term;
  u32 first;
} DmSubject;

typedef struct {
  DetState *s;
  FolClause **clauses;
  DmNode *node;
  DmRule *rule;
  DmUse *use;
  DmSubject *subject;
  u32 *key, *root, *queue;
  u32 mask, size, nodes, subjects, uses, tail;
  u32 tests, label[DM_TESTS];
  int cond[DM_TESTS];
  Term goal;
} DmSearch;

static u32 dm_node(DmSearch *d, Term atom, Term value) {
  u32 f = term_ext(atom);
  u32 slot = (0x9e3779b9u * f + 0x85ebca77u * term_ext(value)) & d->mask;
  while (d->key[slot]) {
    u32 i = d->key[slot];
    if (d->node[i].label == f && term_ext(d->node[i].value) == term_ext(value)) {
      return i;
    }
    slot = (slot + 1u) & d->mask;
  }
  if (d->nodes >= d->size) {
    d->s->stop = 1;
    return 0u;
  }
  u32 id = ++d->nodes;
  d->node[id].label = f;
  d->node[id].value = value;
  d->key[slot] = id;
  return id;
}

static void dm_fact(DmSearch *d, u32 row, Term atom, Term value) {
  Term t = term_ctr_at(atom, 0u);
  u32 left = LD_SIZE;
  if (!fmb_fde_fits(t, 0u, &left) || !cnf_term_is_ground(t, 0u)) {
    return;
  }
  u32 slot = atp_term_struct_hash(t) & d->mask;
  while (d->root[slot] && !term_eq_struct(d->subject[d->root[slot]].term, t)) {
    slot = (slot + 1u) & d->mask;
  }
  if (!d->root[slot]) {
    d->subject[++d->subjects].term = t;
    d->root[slot] = d->subjects;
  }
  DmSubject *subject = &d->subject[d->root[slot]];
  d->rule[row].head = dm_node(d, atom, value);
  d->rule[row].next = subject->first;
  subject->first = row;
}

static int dm_test(DmSearch *d, Term a) {
  if (det_arity(a, 4u)) {
    for (u32 j = 0u; j < d->tests; j++) {
      if (term_ext(a) == d->label[j]) {
        return d->cond[j];
      }
    }
  }
  return 0;
}

static void dm_rule(DmSearch *d, u32 row, Term a, Term value, int cond) {
  if (!term_eq_struct(term_ctr_at(a, 3u), value)) {
    return;
  }
  Term lhs = term_ctr_at(a, 0u), rhs = term_ctr_at(a, 1u);
  Term body = term_ctr_at(a, 2u);
  u32 n = 1u;
  if (!det_arity(rhs, 0u)) {
    if (term_tag(rhs) != TAG_CTR || term_ctr_n(rhs) < 2u || term_ctr_n(rhs) > DM_ARGS ||
        !det_arity(lhs, term_ctr_n(rhs)) || term_ext(lhs) != term_ext(rhs)) {
      return;
    }
    n = term_ctr_n(rhs);
  }
  Term var = 0;
  u32 args[DM_ARGS];
  for (u32 k = 0u; k < n; k++) {
    Term u = n == 1u ? lhs : term_ctr_at(lhs, k);
    Term v = n == 1u ? rhs : term_ctr_at(rhs, k);
    if (!det_arity(u, 1u) || !det_arity(v, 0u)) {
      return;
    }
    Term x = term_ctr_at(u, 0u);
    if (term_tag(x) != TAG_FVR || (k && x != var)) {
      return;
    }
    var = x;
    args[k] = dm_node(d, u, v);
  }
  u32 head = 0u;
  if (det_arity(body, 1u) && term_ctr_at(body, 0u) == var) {
    head = dm_node(d, body, value);
  } else if (!term_eq_struct(body, d->goal) || !term_eq_struct(value, d->s->truth)) {
    return;
  }
  if (d->s->stop || d->uses + n > d->size) {
    return;
  }
  DmNode *v = &d->node[head];
  d->rule[row] = (DmRule){head, v->incoming, d->uses + 1u, n, 0u, 0u, cond};
  v->incoming = row;
  for (u32 k = 0u; k < n; k++) {
    DmNode *u = &d->node[args[k]];
    d->use[++d->uses] = (DmUse){args[k], row, u->uses};
    u->uses = d->uses;
  }
}

static int dm_prepare(DmSearch *d) {
  DetState *s = d->s;
  for (int i = 0; i < s->count && d->tests < DM_TESTS; i++) {
    u32 f = fmb_conditional_axiom(d->clauses[i]);
    if (f != UINT32_MAX) {
      d->label[d->tests] = f;
      d->cond[d->tests++] = -i - 1;
    }
  }
  for (int i = 0; i < s->count; i++) {
    if (s->stop || (!(i & 255) && det_late(s))) {
      return 0;
    }
    FolLit lit = d->clauses[i]->lits[0];
    Term a = term_ctr_at(lit.atom, 0u), b = term_ctr_at(lit.atom, 1u);
    if (lit.sign || !det_arity(b, 0u)) {
      continue;
    }
    int cond = dm_test(d, a);
    if (cond) {
      dm_rule(d, i + 1, a, b, cond);
    } else if (det_arity(a, 1u)) {
      dm_fact(d, i + 1, a, b);
    }
  }
  return !s->stop && d->node[0].incoming && d->subjects;
}

static int dm_relevant(DmSearch *d) {
  d->node[0].needed = 1u;
  d->queue[d->tail++] = 0u;
  for (u32 i = 0u; i < d->tail; i++) {
    if (!(i & 255u) && det_late(d->s)) {
      return 0;
    }
    for (u32 j = d->node[d->queue[i]].incoming; j; j = d->rule[j].next) {
      DmRule *r = &d->rule[j];
      for (u32 k = 0u; k < r->count; k++) {
        u32 id = d->use[r->first + k].node;
        if (!d->node[id].needed) {
          d->node[id].needed = 1u;
          d->queue[d->tail++] = id;
        }
      }
    }
  }
  return 1;
}

static void dm_offer(DmSearch *d, u32 subject, u32 id, int parent) {
  DmNode *v = &d->node[id];
  if (v->needed && v->seen != subject) {
    v->seen = subject;
    v->parent = parent;
    d->queue[d->tail++] = id;
  }
}

// Distinct positions have distinct uses, even for a repeated premise.
// Subject numbers are timestamps on both the facts and the counters.
static int dm_close(DmSearch *d, u32 subject) {
  d->tail = 0u;
  for (u32 j = d->subject[subject].first; j; j = d->rule[j].next) {
    dm_offer(d, subject, d->rule[j].head, -(int)j);
  }
  for (u32 i = 0u; i < d->tail; i++) {
    if (!(d->s->calls++ & 255u) && det_late(d->s)) {
      return 0;
    }
    for (u32 j = d->node[d->queue[i]].uses; j; j = d->use[j].next) {
      u32 row = d->use[j].row;
      DmRule *r = &d->rule[row];
      if (!d->node[r->head].needed) {
        continue;
      }
      if (r->seen != subject) {
        r->seen = subject;
        r->hits = 0u;
      }
      if (++r->hits == r->count) {
        dm_offer(d, subject, r->head, (int)row);
        if (!r->head) {
          return 1;
        }
      }
    }
  }
  return 0;
}

static Term dm_equation(DetState *s, Term a, Term b) {
  return det_build(s, FOL_LAB_EQ, (Term[]){a, b}, 2u);
}

static int dm_replay(DmSearch *d, u32 id, Term arg, u32 depth) {
  DmNode *v = &d->node[id];
  DetState *s = d->s;
  if (v->proof) {
    return v->proof;
  }
  int row = v->parent;
  if (depth > 256u || det_late(s) || !unit_original(d->clauses[abs(row) - 1], abs(row) - 1)) {
    return 0;
  }
  if (row < 0) {
    return v->proof = row;
  }
  DmRule *r = &d->rule[row];
  if (!unit_original(d->clauses[-r->cond - 1], -r->cond - 1)) {
    return 0;
  }
  Term a = term_ctr_at(d->clauses[row - 1]->lits[0].atom, 0u);
  Term tuple = term_ctr_at(a, 0u), rhs = term_ctr_at(a, 1u);
  Term body = id ? det_unary(s, v->label, arg) : d->goal;
  Term args[DM_ARGS];
  int fact[DM_ARGS];
  for (u32 j = 0u; j < r->count; j++) {
    u32 k = d->use[r->first + j].node;
    fact[j] = dm_replay(d, k, arg, depth + 1u);
    if (!fact[j]) {
      return 0;
    }
    args[j] = det_unary(s, d->node[k].label, arg);
  }
  int p = -row;
  for (u32 j = 0u; j <= r->count; j++) {
    Term left = r->count == 1u ? args[0] : det_build(s, term_ext(tuple), args, r->count);
    Term t = det_build(s, term_ext(a), (Term[]){left, rhs, body, v->value}, 4u);
    p = det_emit(s, dm_equation(s, t, v->value), 0, p, j ? fact[j - 1u] : 0);
    if (j < r->count) {
      args[j] = d->node[d->use[r->first + j].node].value;
    }
  }
  s->cuts++;
  v->proof = det_emit(s, dm_equation(s, body, v->value), 0, p, r->cond);
  return v->proof;
}

static int detachment_monadic(DetState *s, FolClause **clauses) {
  u32 n = (u32)s->count + 1u;
  DmSearch d = {.s = s, .clauses = clauses, .size = 4u * n};
  u32 cap = 1u;
  while (cap <= 2u * d.size) {
    cap *= 2u;
  }
  d.mask = cap - 1u;
  d.node = embedded_calloc(d.size + 1u, sizeof *d.node);
  d.rule = embedded_calloc(n, sizeof *d.rule);
  d.use = embedded_calloc(d.size + 1u, sizeof *d.use);
  d.subject = embedded_calloc(n, sizeof *d.subject);
  d.key = embedded_calloc(cap, sizeof *d.key);
  d.root = embedded_calloc(cap, sizeof *d.root);
  d.queue = embedded_calloc(d.size + 1u, sizeof *d.queue);
  int proof = 0;
  if (d.node && d.rule && d.use && d.subject && d.key && d.root && d.queue &&
      unit_original(clauses[s->goal], s->goal)) {
    Term eq = clauses[s->goal]->lits[0].atom;
    d.goal = term_ctr_at(eq, 0u);
    s->truth = d.node[0].value = term_ctr_at(eq, 1u);
    if (dm_prepare(&d) && dm_relevant(&d)) {
      for (u32 i = 1u; i <= d.subjects && !s->stop; i++) {
        if (dm_close(&d, i)) {
          proof = dm_replay(&d, 0u, d.subject[i].term, 0u);
          break;
        }
      }
    }
  }
  if (g_tptp_trace) {
    fprintf(stderr, "predicate closure: %u predicates, %u subjects, %u uses\n",
            d.nodes, d.subjects, d.uses);
  }
  embedded_free(d.queue);
  embedded_free(d.root);
  embedded_free(d.key);
  embedded_free(d.subject);
  embedded_free(d.use);
  embedded_free(d.rule);
  embedded_free(d.node);
  return proof;
}
