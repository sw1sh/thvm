// A chain of conditional equations with one varying premise. Specialize
// either position of a two-premise rule by an actual input fact. This
// matters if one position accepts postulates but not derived theorems.
enum { DC_BANK = REWRITE_MAX_VAR / 2, DC_SIZE = 128, DC_RULES = 2048,
       DC_STATES = 16384, DC_MAP = 32768, DC_RECORDS = DC_STATES + 128 };

typedef struct {
  RewriteSubst sub;
  Term rename[REWRITE_MAX_VAR];
  u32 start, vars, left;
} DcCopy;

typedef struct {
  Term before, after, other;
  int source, fact;
  u8 first;
} DcRule;

typedef struct {
  Term term;
  u16 parent, rule, depth, cost;
  u8 forward;
} DcTarget;

typedef struct {
  Term facts[DET_INPUT];
  int refs[DET_INPUT];
  DcRule rule[DC_RULES];
  DcTarget target[DC_RECORDS];
  u16 map[DC_MAP], heap[2][DC_STATES], hit, seed;
  u32 nf, nr, n, pending[2];
  FolVt *vt;
  FolCt *cover[2];
  Term query;
} DcSearch;

// Use separate variable banks on the two sides of each unification.
// Compact the result by first occurrence while copying, with a bound
// on the expanded size even when a substitution shares large subterms.
static Term dc_copy(DetState *s, DcCopy *r, Term t) {
  if (!r->left || s->stop) {
    return 0;
  }
  r->left--;
  t = unify_walk(t, r->sub.bindings, REWRITE_MAX_VAR);
  if (term_tag(t) == TAG_FVR) {
    u32 x = term_ext(t);
    if (x >= REWRITE_MAX_VAR) {
      return 0;
    }
    if (!r->rename[x]) {
      if (r->vars >= DC_BANK) {
        return 0;
      }
      r->rename[x] = term_new_fvr(r->start + r->vars++);
    }
    return r->rename[x];
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) > 16u) {
    return 0;
  }
  Term args[16];
  u32 n = term_ctr_n(t), changed = 0u;
  for (u32 j = 0u; j < n; j++) {
    Term u = term_ctr_at(t, j);
    args[j] = dc_copy(s, r, u);
    if (!args[j]) {
      return 0;
    }
    changed |= args[j] != u;
  }
  return changed ? det_build(s, term_ext(t), args, n) : t;
}

static int dc_guard(DetState *s, Term a) {
  return det_arity(a, 4u) && term_ext(a) == s->test &&
         term_eq_struct(term_ctr_at(a, 1u), s->truth) &&
         term_eq_struct(term_ctr_at(a, 3u), s->truth);
}

static void dc_rule(DetState *s, DcSearch *d, int source, Term before, Term after,
                    Term other, u32 fact, u8 first) {
  if (d->nr == DC_RULES) {
    return;
  }
  DcCopy r = {.start = DC_BANK, .left = DC_SIZE};
  if (other && !thvm_unify(other, d->facts[fact], &r.sub)) {
    return;
  }
  u64 mark = HEAP_NEXT;
  Term a = dc_copy(s, &r, before);
  Term b = dc_copy(s, &r, after);
  Term c = other ? dc_copy(s, &r, other) : 0;
  if (!a || !b || (other && !c) || term_eq_struct(a, b)) {
    HEAP_NEXT = mark;
    return;
  }
  d->rule[d->nr++] = (DcRule){a, b, c, source, other ? d->refs[fact] : 0, first};
}

static int dc_prepare(DetState *s, DcSearch *d) {
  for (int i = 0; i < s->count; i++) {
    Term a = term_ctr_at(s->row[i], 0u);
    if (i == s->goal || dc_guard(s, a) || !term_eq_struct(term_ctr_at(s->row[i], 1u), s->truth)) {
      continue;
    }
    DcCopy r = {.start = DC_BANK, .left = DC_SIZE};
    Term f = dc_copy(s, &r, a);
    if (f) {
      d->facts[d->nf] = f;
      d->refs[d->nf++] = s->ref[i];
    }
  }
  if (!d->nf) {
    return 0;
  }
  for (int i = 0; i < s->count && !det_late(s); i++) {
    Term f = term_ctr_at(s->row[i], 0u);
    if (i == s->goal || !dc_guard(s, f) || !term_eq_struct(term_ctr_at(s->row[i], 1u), s->truth)) {
      continue;
    }
    DcCopy r = {.left = DC_SIZE};
    Term t = dc_copy(s, &r, f);
    if (!t) {
      continue;
    }
    Term a = term_ctr_at(t, 0u), b = term_ctr_at(t, 2u);
    if (!dc_guard(s, b)) {
      dc_rule(s, d, s->ref[i], a, b, 0, 0u, 0u);
      continue;
    }
    Term u = term_ctr_at(b, 0u), v = term_ctr_at(b, 2u);
    for (u32 j = 0u; j < d->nf && d->nr < DC_RULES; j++) {
      dc_rule(s, d, s->ref[i], a, v, u, j, 0u);
      dc_rule(s, d, s->ref[i], u, v, a, j, 1u);
    }
  }
  return d->nr != 0u && !s->stop;
}

// A proof step cites one or two established equations in the order
// required by the conditional. Both sides come from the same unifier.
static int dc_step(DetState *s, Term a, Term b, Term after, int p, int q, int rule) {
  int left = p, right = q;
  if (!s->shorten) {
    left = det_emit(s, det_eq(s, a), 0, p, 0);
    right = q ? det_emit(s, det_eq(s, b), 0, q, 0) : 0;
  }
  Term body = q ? det_guard(s, b, after) : after;
  int inst = det_emit(s, det_eq(s, det_guard(s, a, body)), 0, rule, 0);
  int proof = det_release(s, body, inst, left);
  if (q) {
    proof = det_release(s, after, proof, right);
  }
  s->cuts++;
  return proof;
}

// Rebuild the most general consequence going forward. A backward
// state can forget variables no longer occurring in the subgoal. In
// replay every use of a rule must instantiate both premises together.
static int dc_replay(DetState *s, DcSearch *d, u32 state, u32 fact) {
  DcCopy seed = {.left = DC_SIZE};
  Term t = dc_copy(s, &seed, d->facts[fact]);
  int proof = d->refs[fact];
  while (t && d->target[state].parent) {
    DcTarget target = d->target[state];
    DcRule r = d->rule[target.rule];
    DcCopy sub = {.left = 3u * DC_SIZE};
    if (!thvm_unify(t, r.before, &sub.sub)) {
      return 0;
    }
    Term after = dc_copy(s, &sub, r.after);
    Term premise = dc_copy(s, &sub, t);
    Term other = r.fact ? dc_copy(s, &sub, r.other) : 0;
    if (!after || !premise || (r.fact && !other)) {
      return 0;
    }
    proof = r.first ? dc_step(s, other, premise, after, r.fact, proof, r.source)
                    : dc_step(s, premise, other, after, proof, r.fact, r.source);
    if (!proof || s->stop) {
      return 0;
    }
    t = after;
    state = target.parent;
  }
  Term goal = d->target[1].term;
  RewriteSubst sub = {{0}};
  if (!t || !thvm_match(t, goal, &sub)) {
    return 0;
  }
  return s->shorten ? proof : det_emit(s, det_eq(s, goal), 0, proof, 0);
}

// Within each direction choose short terms and short derivations
// first. Break ties by insertion order.
static u32 dc_key(const DcSearch *d, u16 i) {
  return ((u32)d->target[i].cost << 16u) | i;
}

static int dc_queue(DcSearch *d, Term t, u16 parent, u16 rule, u32 forward, u32 weight) {
  if (!t || d->n + 1u >= DC_STATES) {
    return 0;
  }
  u32 key = (atp_term_struct_hash(t) ^ (forward * 0x9e3779b9u)) & (DC_MAP - 1u);
  while (d->map[key]) {
    const DcTarget *old = &d->target[d->map[key]];
    if (old->forward == forward && term_eq_struct(t, old->term)) {
      return 0;
    }
    key = (key + 1u) & (DC_MAP - 1u);
  }
  u16 i = ++d->n;
  u16 depth = parent ? d->target[parent].depth + 1u : 0u;
  d->map[key] = i;
  d->target[i] = (DcTarget){t, parent, rule, depth, depth + weight, forward};
  u16 *heap = d->heap[forward];
  u32 k = ++d->pending[forward];
  while (k > 1u && dc_key(d, i) < dc_key(d, heap[k / 2u])) {
    heap[k] = heap[k / 2u];
    k /= 2u;
  }
  heap[k] = i;
  return 1;
}

// Count structurally distinct subterms. An instance of contraction
// often duplicates a whole expression, even with no physical sharing.
static void dc_collect(Term t, Term *seen, u32 *n) {
  for (u32 j = 0u; j < *n; j++) {
    if (ct_term_eq(seen[j], t)) {
      return;
    }
  }
  seen[(*n)++] = t;
  if (term_tag(t) == TAG_CTR) {
    for (u32 j = 0u; j < term_ctr_n(t); j++) {
      dc_collect(term_ctr_at(t, j), seen, n);
    }
  }
}

static u16 dc_lookup(FolCt *tree, Term t) {
  u32 id = fol_ct_begin(tree, t) ? fol_ct_next(tree) : CT_NONE;
  return id == CT_NONE ? 0u : (u16)id;
}

static int dc_offer(DcSearch *d, Term t, u16 parent, u16 rule, u32 forward) {
  FolCt *tree = d->cover[forward];
  if (!t || dc_lookup(tree, t)) {
    return 0;
  }
  Term seen[DC_SIZE];
  u32 n = 0u;
  dc_collect(t, seen, &n);
  if (!dc_queue(d, t, parent, rule, forward, n)) {
    return 0;
  }
  fol_ct_insert(tree, t, d->n);
  return 1;
}

static u16 dc_take(DcSearch *d, u32 forward) {
  u16 *heap = d->heap[forward];
  u32 n = --d->pending[forward], k = 1u;
  u16 first = heap[1], last = heap[n + 1u];
  while (2u * k <= n) {
    u32 j = 2u * k;
    if (j < n && dc_key(d, heap[j + 1u]) < dc_key(d, heap[j])) {
      j++;
    }
    if (dc_key(d, last) <= dc_key(d, heap[j])) {
      break;
    }
    heap[k] = heap[j];
    k = j;
  }
  heap[k] = last;
  return first;
}

static void dc_hit(void *ctx, const VtEnt *e) {
  DcSearch *d = ctx;
  if (!d->hit) {
    RewriteSubst sub = {{0}};
    if (thvm_unify(d->query, d->target[e->id].term, &sub)) {
      d->hit = e->id;
    }
  }
}

static u16 dc_join(DcSearch *d, u16 forward, u16 backward) {
  // Reverse the selected forward links onto the path to the goal.
  // The root's rule field is the fact that started this path.
  while (d->target[forward].parent) {
    u16 next = d->target[forward].parent;
    d->target[forward].parent = backward;
    backward = forward;
    forward = next;
  }
  d->seed = d->target[forward].rule;
  return backward;
}

static u16 dc_path(DetState *s, DcSearch *d, Term goal, u32 side) {
  // dc_copy bounds every subsequent term in either queue.
  if (cnf_term_symcount(goal) > DC_SIZE || !d->nr) {
    return 0;
  }
  for (u32 j = 0u; j < 2u; j++) {
    d->cover[j] = embedded_calloc(1u, sizeof *d->cover[j]);
    if (!d->cover[j]) {
      return 0;
    }
    d->cover[j]->entry = CT_NONE;
  }
  if (!dc_offer(d, goal, 0u, 0u, 0u)) {
    return 0;
  }
  for (u32 j = 0u; j < d->nf; j++) {
    DcCopy seed = {.left = DC_SIZE};
    dc_offer(d, dc_copy(s, &seed, d->facts[j]), 0u, j, 1u);
  }
  VtTree index[2] = {{VT_NONE, 0u}, {VT_NONE, 0u}};
  d->vt = embedded_calloc(1u, sizeof *d->vt);
  if (!d->vt) {
    return 0;
  }
  while ((d->pending[0] || d->pending[1]) && !det_late(s) && !d->vt->mutation_failed) {
    if (!d->pending[side]) {
      side = 1u - side;
    }
    u16 i = dc_take(d, side);
    Term target = d->target[i].term;
    s->calls++;
    // Look up a unifiable term on the other side. The tree has its
    // own variable numbering. The exact test needs separate banks.
    u64 top = HEAP_NEXT;
    DcCopy q = {.start = DC_BANK, .left = DC_SIZE};
    d->query = dc_copy(s, &q, target);
    if (!d->query) {
      return 0;
    }
    fol_vt_unify_term(d->vt, &index[1u - side], target, dc_hit, d);
    HEAP_NEXT = top;
    if (d->hit) {
      return dc_join(d, side ? i : d->hit, side ? d->hit : i);
    }
    fol_vt_insert_term(d->vt, &index[side], target, (VtEnt){.num = i, .id = i});
    for (u32 j = 0u; j < d->nr && d->n + 1u < DC_STATES; j++) {
      if (!(j & 63u) && det_late(s)) {
        return 0;
      }
      DcRule r = d->rule[j];
      DcCopy sub = {.left = DC_SIZE};
      if (!thvm_unify(target, side ? r.before : r.after, &sub.sub)) {
        continue;
      }
      u64 mark = HEAP_NEXT;
      Term t = dc_copy(s, &sub, side ? r.after : r.before);
      if (!dc_offer(d, t, i, j, side)) {
        HEAP_NEXT = mark;
      }
    }
    side = 1u - side;
  }
  return 0;
}

static void dc_free(DcSearch *d) {
  fol_ct_free(d->cover[0]);
  fol_ct_free(d->cover[1]);
  fol_vt_free(d->vt);
  embedded_free(d);
}

static int detachment_chain(DetState *s, Term goal) {
  DcSearch *d = embedded_calloc(1u, sizeof *d);
  if (!d) {
    return 0;
  }
  u16 start = dc_prepare(s, d) ? dc_path(s, d, goal, 0u) : 0u;
  int p = start ? dc_replay(s, d, start, d->seed) : 0;
  if (g_tptp_trace) {
    fprintf(stderr, "conditional chains: %u facts, %u rules, %u targets\n", d->nf, d->nr, d->n);
  }
  dc_free(d);
  return p;
}
