// Condensed detachment. Both arguments of the conditional may be
// derived theorems. Index the active formulas and the antecedents of
// the active implications separately, with either premise as given.
enum { DP_PAIRS = 1u << 20, DP_SMALL = 15u };

typedef struct {
  DetState *s;
  DcSearch *d;
  Term goal, apart[DC_RECORDS];
  int proof[DC_RECORDS], rule, reversed;
  FolCt *general, *need;
  u32 arrow, pairs, subsumed, bound, cut;
  u16 given;
  u8 as_minor, covered[DC_STATES];
} DpSearch;

static Term dp_formula(DetState *s, Term t) {
  return det_arity(t, 1u) && term_ext(t) == s->theorem ? term_ctr_at(t, 0u) : 0;
}

// Verify the whole rule P(i(X,Y)), P(X) => P(Y), including both
// occurrences of each variable. The connective need not be named i.
static int dp_rule(DetState *s, DpSearch *p) {
  for (int i = 0; i < s->count; i++) {
    Term eq = s->row[i];
    Term a = term_ctr_at(eq, 0u);
    if (i == s->goal || !dc_guard(s, a) || !term_eq_struct(term_ctr_at(eq, 1u), s->truth)) {
      continue;
    }
    Term b = term_ctr_at(a, 2u);
    if (p->rule || !dc_guard(s, b)) {
      return 0;
    }
    Term l = dp_formula(s, term_ctr_at(a, 0u));
    Term r = dp_formula(s, term_ctr_at(b, 0u));
    Term y = dp_formula(s, term_ctr_at(b, 2u));
    p->reversed = term_tag(l) == TAG_FVR;
    Term t = p->reversed ? r : l;
    Term x = p->reversed ? l : r;
    if (!det_arity(t, 2u) || term_tag(x) != TAG_FVR || term_tag(y) != TAG_FVR ||
        x == y || term_ctr_at(t, 0u) != x || term_ctr_at(t, 1u) != y) {
      return 0;
    }
    p->arrow = term_ext(t);
    p->rule = s->ref[i];
  }
  return p->rule != 0;
}

// Treat variables in the query as rigid. A theorem can replace its
// instances in either argument of a subsequent detachment.
static int dp_subsumed(DpSearch *p, Term t, u16 skip) {
  if (fol_ct_begin(p->general, t)) {
    u32 id;
    while ((id = fol_ct_next(p->general)) != CT_NONE) {
      if (id != skip) {
        p->subsumed++;
        return 1;
      }
    }
  }
  return 0;
}

static Term dp_apart(DpSearch *p, u16 i) {
  if (!p->apart[i]) {
    DcCopy rename = {.start = DC_BANK, .left = DC_SIZE};
    p->apart[i] = dc_copy(p->s, &rename, p->d->target[i].term);
  }
  return p->apart[i];
}

static Term dp_detach(DpSearch *p, u16 major, u16 minor) {
  Term f = dp_apart(p, major);
  DcCopy sub = {.left = DC_SIZE};
  if (!f || !thvm_unify(term_ctr_at(f, 0u), p->d->target[minor].term, &sub.sub)) {
    return 0;
  }
  return dc_copy(p->s, &sub, term_ctr_at(f, 1u));
}

// If the consequent matches the goal, its antecedent with the same
// bindings describes the missing premise. Check the queued theorems
// immediately, or index the requirement for a later arrival.
static void dp_check_goal(DpSearch *p, Term t, u16 i) {
  u16 major = dc_lookup(p->need, t), minor = i;
  if (!major) {
    RewriteSubst sub = {{0}};
    if (!det_arity(t, 2u) || term_ext(t) != p->arrow ||
        !thvm_match(term_ctr_at(t, 1u), p->goal, &sub)) {
      return;
    }
    u64 mark = HEAP_NEXT;
    DcCopy r = {.sub = sub, .left = DC_SIZE};
    Term want = dc_copy(p->s, &r, term_ctr_at(t, 0u));
    major = i;
    minor = want ? dc_lookup(p->general, want) : 0u;
    if (want && !minor && !dc_lookup(p->need, want)) {
      fol_ct_insert(p->need, want, major);
    }
    HEAP_NEXT = mark;
    if (!minor) {
      return;
    }
  }
  Term result = dp_detach(p, major, minor);
  RewriteSubst test = {{0}};
  if (result && thvm_match(result, p->goal, &test) &&
      dc_queue(p->d, result, major, minor, 1u, cnf_term_symcount(result))) {
    p->d->hit = p->d->n;
  }
}

static int dp_offer(DpSearch *p, Term t, u16 major, u16 minor) {
  if (!t) {
    return 0;
  }
  u32 size = cnf_term_symcount(t);
  if (major && p->bound && size > p->bound) {
    RewriteSubst direct = {{0}};
    if (!thvm_match(t, p->goal, &direct)) {
      p->cut++;
      return 0;
    }
  }
  if (dp_subsumed(p, t, 0u) || !dc_queue(p->d, t, major, minor, 1u, size)) {
    return 0;
  }
  fol_ct_insert(p->general, t, p->d->n);
  RewriteSubst sub = {{0}};
  if (thvm_match(t, p->goal, &sub)) {
    p->d->hit = p->d->n;
  } else {
    dp_check_goal(p, t, p->d->n);
  }
  return 1;
}

// A target's parent is its major premise. The rule field is its
// minor premise or, for an input, the original clause number.
static void dp_pair(void *ctx, const VtEnt *e) {
  DpSearch *p = ctx;
  DcSearch *d = p->d;
  u16 major = p->as_minor ? e->id : p->given;
  u16 minor = p->as_minor ? p->given : e->id;
  if (p->covered[major] || d->hit || d->n + 1u >= DC_STATES || p->s->stop ||
      p->pairs >= DP_PAIRS || (!(p->pairs++ & 255u) && det_late(p->s))) {
    return;
  }
  u64 mark = HEAP_NEXT;
  Term after = dp_detach(p, major, minor);
  if (!dp_offer(p, after, major, minor)) {
    HEAP_NEXT = mark;
  } else if (dc_lookup(p->general, term_ctr_at(d->target[major].term, 1u))) {
    p->covered[major] = 1u;
  }
}

static int dp_replay(DpSearch *p) {
  DetState *s = p->s;
  DcSearch *d = p->d;
  p->proof[d->hit] = 1;
  for (u16 i = d->hit; i; i--) {
    DcTarget v = d->target[i];
    if (p->proof[i] && v.parent) {
      p->proof[v.parent] = 1;
      p->proof[v.rule] = 1;
    }
  }
  for (u16 i = 1u; i <= d->hit && !s->stop; i++) {
    if (!p->proof[i]) {
      continue;
    }
    DcTarget v = d->target[i];
    if (!v.parent) {
      p->proof[i] = s->ref[v.rule];
      continue;
    }
    Term f = p->apart[v.parent], t = d->target[v.rule].term;
    DcCopy sub = {.left = 3u * DC_SIZE};
    if (!thvm_unify(term_ctr_at(f, 0u), t, &sub.sub)) {
      return 0;
    }
    Term result = dc_copy(s, &sub, term_ctr_at(f, 1u));
    Term a = dc_copy(s, &sub, f);
    Term b = dc_copy(s, &sub, t);
    if (!result || !a || !b || !term_eq_struct(result, v.term)) {
      return 0;
    }
    Term lhs = det_th(s, a), rhs = det_th(s, b), after = det_th(s, result);
    int l = p->proof[v.parent], r = p->proof[v.rule];
    p->proof[i] = p->reversed ? dc_step(s, rhs, lhs, after, r, l, p->rule)
                              : dc_step(s, lhs, rhs, after, l, r, p->rule);
    if (!p->proof[i]) {
      return 0;
    }
  }
  // A negative return asks det_prove to try the chain search.
  if (s->shorten && p->proof[d->hit] > 0) {
    return p->proof[d->hit];
  }
  return det_emit(s, det_eq(s, det_th(s, p->goal)), 0, p->proof[d->hit], 0);
}

// A proof of (X -> Y) -> ((Y -> Z) -> (X -> Z)) makes a
// chain of established implications composable. The path finder
// works on the endpoints. Every link still needs two detachments.
static Term dp_arrow(DpSearch *p, Term a, Term b) {
  return det_build(p->s, p->arrow, (Term[]){a, b}, 2u);
}

static u16 dp_transitive(DpSearch *p) {
  Term a = term_new_fvr(0u), b = term_new_fvr(1u), c = term_new_fvr(2u);
  Term lhs = dp_arrow(p, a, b);
  Term rhs = dp_arrow(p, dp_arrow(p, b, c), dp_arrow(p, a, c));
  Term law = dp_arrow(p, lhs, rhs);
  return law ? dc_lookup(p->general, law) : 0u;
}

// Reserve the tail of the proof array for reconstruction when the
// forward search filled the entire queue.
static u16 dp_extend(DpSearch *p, u16 major, u16 minor) {
  DcSearch *d = p->d;
  if (!major || !minor || d->n + 1u >= DC_RECORDS) {
    return 0u;
  }
  Term f = d->target[major].term;
  if (!det_arity(f, 2u) || term_ext(f) != p->arrow) {
    return 0u;
  }
  Term t = dp_detach(p, major, minor);
  if (!t) {
    return 0u;
  }
  d->target[++d->n] = (DcTarget){.term = t, .parent = major, .rule = minor};
  return d->n;
}

static void dp_compose(DpSearch *p) {
  if (det_late(p->s) || !det_arity(p->goal, 2u) || term_ext(p->goal) != p->arrow) {
    return;
  }
  u16 trans = dp_transitive(p);
  if (!trans) {
    return;
  }
  DcSearch *path = embedded_calloc(1u, sizeof *path);
  if (!path) {
    return;
  }
  for (u16 i = 1u; i <= p->d->n && path->nr < DC_RULES; i++) {
    Term f = p->apart[i];
    if (f) {
      path->rule[path->nr++] = (DcRule){
        .before = term_ctr_at(f, 0u), .after = term_ctr_at(f, 1u), .source = i
      };
    }
  }
  path->facts[path->nf++] = term_ctr_at(p->goal, 0u);
  u16 at = dc_path(p->s, path, term_ctr_at(p->goal, 1u), 1u);
  u16 proof = 0u;
  u32 length = 0u;
  while (at && path->target[at].parent) {
    DcTarget v = path->target[at];
    u16 next = path->rule[v.rule].source;
    proof = proof ? dp_extend(p, dp_extend(p, trans, proof), next) : next;
    if (!proof) {
      break;
    }
    length++;
    at = v.parent;
  }
  RewriteSubst sub = {{0}};
  if (proof && thvm_match(p->d->target[proof].term, p->goal, &sub)) {
    p->d->hit = proof;
    if (g_tptp_trace) {
      fprintf(stderr, "implication path: %u edges, %u states\n", length, path->n);
    }
  }
  dc_free(path);
}

// In the forward queue a theorem may wait behind thousands of lighter
// formulas. Work back from the requested consequent through selected
// implications and match the remaining premise against the entire queue.
static void dp_demand_path(DpSearch *p, DcSearch *open) {
  DcSearch *d = p->d;
  VtTree facts = {VT_NONE, 0u};
  open->vt = embedded_calloc(1u, sizeof *open->vt);
  open->cover[0] = embedded_calloc(1u, sizeof *open->cover[0]);
  if (!open->vt || !open->cover[0]) {
    return;
  }
  open->cover[0]->entry = CT_NONE;
  if (!dc_offer(open, p->goal, 0u, 0u, 0u)) {
    return;
  }
  for (u16 i = 1u; i <= d->n; i++) {
    if (!(i & 63u) && det_late(p->s)) {
      return;
    }
    Term t = d->target[i].term;
    fol_vt_insert_term(open->vt, &facts, t, (VtEnt){.num = i, .id = i});
    if (open->nr < DC_RULES && (p->apart[i] || !d->target[i].parent) &&
        det_arity(t, 2u) && term_ext(t) == p->arrow) {
      Term f = dp_apart(p, i);
      if (f) {
        open->rule[open->nr++] = (DcRule){
          .before = term_ctr_at(f, 0u), .after = term_ctr_at(f, 1u), .source = i
        };
      }
    }
  }
  // A small first closure may exhaust all its rules long before the
  // next useful formula fits. Leave time to widen the forward search.
  u32 budget = DP_PAIRS;
  u32 visits = p->bound == DP_SMALL && p->cut ? 1024u : DC_STATES;
  while (open->pending[0] && visits && budget && !open->vt->mutation_failed && !det_late(p->s)) {
    visits--;
    u16 i = dc_take(open, 0u);
    DcTarget target = open->target[i];
    if (target.parent) {
      u64 mark = HEAP_NEXT;
      DcCopy q = {.start = DC_BANK, .left = DC_SIZE};
      d->query = dc_copy(p->s, &q, target.term);
      if (!d->query) {
        return;
      }
      fol_vt_unify_term(open->vt, &facts, target.term, dc_hit, d);
      d->query = 0;
      HEAP_NEXT = mark;
      if (d->hit) {
        u16 proof = d->hit;
        d->hit = 0u;
        u32 n = d->n;
        for (u16 at = i; proof && open->target[at].parent; at = open->target[at].parent) {
          DcTarget step = open->target[at];
          proof = dp_extend(p, open->rule[step.rule].source, proof);
        }
        RewriteSubst sub = {{0}};
        if (proof && thvm_match(d->target[proof].term, p->goal, &sub)) {
          d->hit = proof;
          if (g_tptp_trace) {
            fprintf(stderr, "backward detachment: %u applications, %u demands\n",
                    d->n - n, open->n);
          }
          return;
        }
        d->n = n;
        HEAP_NEXT = mark;
      }
    }
    if (target.depth >= 32u || open->n + 1u >= DC_STATES) {
      continue;
    }
    for (u32 j = 0; j < open->nr && budget && open->n + 1u < DC_STATES; j++) {
      if (!(--budget & 63u) && det_late(p->s)) {
        return;
      }
      DcRule rule = open->rule[j];
      DcCopy sub = {.left = DC_SIZE};
      if (!thvm_unify(target.term, rule.after, &sub.sub)) {
        continue;
      }
      u64 mark = HEAP_NEXT;
      Term want = dc_copy(p->s, &sub, rule.before);
      if (!dc_offer(open, want, i, j, 0u)) {
        HEAP_NEXT = mark;
      }
    }
  }
}

static void dp_backward(DpSearch *p) {
  if (det_late(p->s) || cnf_term_symcount(p->goal) > DC_SIZE) {
    return;
  }
  DcSearch *open = embedded_calloc(1u, sizeof *open);
  if (open) {
    dp_demand_path(p, open);
    dc_free(open);
  }
}

static int dp_search(DpSearch *p) {
  DetState *s = p->s;
  DcSearch *d = p->d;
  p->general = embedded_calloc(1u, sizeof *p->general);
  p->need = embedded_calloc(1u, sizeof *p->need);
  if (!p->general || !p->need) {
    return 0;
  }
  p->general->entry = p->need->entry = CT_NONE;
  for (int i = 0; i < s->count && !d->hit; i++) {
    Term eq = s->row[i];
    if (i != s->goal && term_eq_struct(term_ctr_at(eq, 1u), s->truth)) {
      Term f = dp_formula(s, term_ctr_at(eq, 0u));
      if (f) {
        DcCopy seed = {.left = DC_SIZE};
        dp_offer(p, dc_copy(s, &seed, f), 0u, (u16)i);
      }
    }
  }
  VtTree majors = {VT_NONE, 0u}, minors = {VT_NONE, 0u};
  d->vt = embedded_calloc(1u, sizeof *d->vt);
  if (!d->vt) {
    return 0;
  }
  // Highly redundant closures may try millions of pairs before
  // filling the formula table. Bound both before the path search.
  while (!d->hit && d->pending[1] && d->n + 1u < DC_STATES && p->pairs < DP_PAIRS &&
         !det_late(s) && !d->vt->mutation_failed) {
    u16 i = p->given = dc_take(d, 1u);
    Term t = d->target[i].term;
    if (dp_subsumed(p, t, i)) {
      continue;
    }
    s->calls++;
    // If B is already proved, every consequence of using A => B
    // as a major is covered. It can still serve as a minor.
    if (det_arity(t, 2u) && term_ext(t) == p->arrow &&
        !dc_lookup(p->general, term_ctr_at(t, 1u))) {
      if (!dp_apart(p, i)) {
        return 0;
      }
      Term a = term_ctr_at(t, 0u);
      p->as_minor = 0u;
      fol_vt_unify_term(d->vt, &minors, a, dp_pair, p);
      // Insert before the second lookup to include self-detachment.
      if (!p->covered[i]) {
        fol_vt_insert_term(d->vt, &majors, a, (VtEnt){.num = i, .id = i});
      }
    }
    p->as_minor = 1u;
    fol_vt_unify_term(d->vt, &majors, t, dp_pair, p);
    fol_vt_insert_term(d->vt, &minors, t, (VtEnt){.num = i, .id = i});
  }
  if (!d->hit) {
    u32 count = d->n;
    dp_compose(p);
    if (!d->hit && s->horn) {
      d->n = count;
      dp_backward(p);
    }
  }
  return d->hit && !s->stop ? dp_replay(p) : 0;
}

static int dp_round(DetState *s, Term goal, u32 bound, int *widen) {
  DpSearch *p = embedded_calloc(1u, sizeof *p);
  if (!p) {
    return 0;
  }
  if (!dp_rule(s, p)) {
    embedded_free(p);
    return -1;
  }
  p->s = s;
  p->bound = bound;
  p->goal = dp_formula(s, goal);
  p->d = embedded_calloc(1u, sizeof *p->d);
  int result = 0;
  if (p->d) {
    result = dp_search(p);
    *widen = bound && p->cut && !p->d->hit;
    if (g_tptp_trace) {
      fprintf(stderr, "condensed detachment: %u pairs, %u formulas, %u subsumed, %u deferred at %u\n",
              p->pairs, p->d->n, p->subsumed, p->cut, bound);
    }
    fol_ct_free(p->need);
    fol_ct_free(p->general);
    dc_free(p->d);
  }
  embedded_free(p);
  return result;
}

// Widen only when a derived formula was deferred. Each pass owns its
// indices and terms, and all passes use the same absolute deadline.
static int detachment_pair(DetState *s, Term goal) {
  static const u32 bounds[] = {DP_SMALL, 19u, 29u, 0u};
  u32 i = s->horn ? 0u : sizeof bounds / sizeof *bounds - 1u;
  for (;;) {
    u64 mark = HEAP_NEXT;
    int widen = 0;
    int proof = dp_round(s, goal, bounds[i], &widen);
    if (proof || !widen || det_late(s)) {
      return proof;
    }
    HEAP_NEXT = mark;
    i++;
  }
}
