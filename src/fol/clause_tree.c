// Vampire 5.1.2's clause code tree (Indexing/ClauseCodeTree.cpp), its
// default index for forward subsumption and subsumption resolution
// (Inferences/CodeTreeForwardSubsumptionAndResolution.cpp).  It returns the
// indexed clauses that subsume a query, or do once one of the query's
// literals is complemented, in the order of the tree: the first one found
// simplifies.
//
// - Insertion: heavier literals first, the older of two equal ones, and
//   then at each place the literal whose code follows the tree furthest
//   (optimizeLiteralOrder).  The code of the literals in that order shares
//   the prefix it has in common with the tree (src/fol/ctree.c).
// - Retrieval: the first literal's code runs over the query's literals,
//   ground ones first, an equation also turned round, then all of them
//   complemented; at a literal's end the next level opens there, once per
//   query.  A match that no earlier level's matches agree with is dropped,
//   and at a clause's end the matches of all levels must agree.
// - Vampire compares two matches variable by variable.  Here the query's
//   subterms are numbered up to equality when the first two matches meet,
//   only the variables two literals share are read, and the matches of one
//   literal are looked up by the numbers of their bindings.

typedef struct {
  u64 key;       // of the root: predicate and sign
  u32 at;        // the root in the flat query
  u32 lit;
  u8  opposite;
} CcForm;

// LiteralMatcher: one level of the search.
typedef struct {
  CtBt *bt;    u32 n_bt, cap_bt;
  u32  *bind;  u32 cap_bind;    // the literal's variables: flat positions
  u32  *found; u32 n_found, cap_found;   // eagerResults
  u64   taken;                  // query literals that other levels need
  u32   entry, op, tp, form, first, n_form;
  u8    fresh, matched, eager;
} CcLevel;

// The matches of a literal with equal bindings of the shared variables: one
// of them, and the query literal that those as they stand, and those
// complemented, match (CT_NONE without one, CC_MANY with several).
typedef struct {
  u32 match, lit[2];
} CcGroup;

typedef struct {
  u32 stamp, at, n;
} CcPair;

typedef struct FolCcS {
  FolCt     t;
  u32       stamp;
  u32       max_var;
  u32      *order;  u32 cap_order;   // insertion: the start of each literal's code
  u32      *local;  u32 n_local, cap_local;   // its variables, and the clause's
  u32      *vars;   u32 n_vars, cap_vars;
  CcForm   *form;   u32 n_form, cap_form;
  CcLevel  *lv;     u32 n_lv, cap_lv;
  u32      *mb;     u32 n_mb, cap_mb;         // bindings of the query's matches: flat positions
  u32      *cls;    u32 cap_cls;              // the first position found with an equal subterm
  u32      *slot;   u32 cap_slot;
  u32      *both;   u32 cap_both, at;         // ctc_shared_vars, the list in use starts at at
  CcPair   *pair;   u32 cap_pair, pair_stamp; // ctc_together's lists by pair of literals
  CcGroup  *group;  u32 cap_group;
  u32      *left;   u32 cap_left;             // matchGlobalVars: remaining
  u32      *pick;   u32 cap_pick;
  u32       n_lits;
  u32       cut;                              // the level whose matches are all complemented
  u8        sres, classed;
} FolCc;

#define CC_WIDE 64u
#define CC_MANY (CT_NONE - 1u)

static u64 ctc_key(Term atom, u8 sign) {
  u64 key = fol_atom_is_eq(atom) ? ct_key(atom) - ((u64)term_ext(atom) << 16) : ct_key(atom);
  return key ^ ((u64)(sign & 1u) << 61);
}

static u32 ctc_number(FolCc *x, u32 **list, u32 *n, u32 *cap, u32 v) {
  for (u32 i = 0u; i < *n; i++) {
    if ((*list)[i] == v) {
      return i;
    }
  }
  x->t.oom |= !ct_push_u32(list, n, cap, v);
  return CT_NONE;
}

static void ctc_compile_term(FolCc *x, Term t, u32 depth) {
  if (x->t.oom || depth >= CT_MAX_DEPTH) {
    x->t.oom = 1u;
    return;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 i = ctc_number(x, &x->local, &x->n_local, &x->cap_local, term_ext(t));
    ct_code_push(&x->t, i == CT_NONE ? CT_AVAR : CT_CVAR, i == CT_NONE ? x->n_local - 1u : i);
    return;
  }
  ct_code_push(&x->t, CT_FUN, ct_key(t));
  for (u32 i = 0u; term_tag(t) == TAG_CTR && i < term_ctr_n(t); i++) {
    ctc_compile_term(x, term_ctr_at(t, i), depth + 1u);
  }
}

// ILStruct with putIntoSequence.
static void ctc_compile_end(FolCc *x) {
  FolCt *t = &x->t;
  u32    n = x->n_local, k;
  if (t->n_idle != 0u) {
    k = t->idle[--t->n_idle];
  } else {
    u32 cap = t->cap_end;
    if (!vt_grow((void **)&t->end, &t->cap_end, t->n_end + 1u, sizeof(CtEnd))) {
      t->oom = 1u;
      return;
    }
    memset(t->end + cap, 0, (size_t)(t->cap_end - cap) * sizeof(CtEnd));
    k = t->n_end++;
  }
  CtEnd *e = &t->end[k];
  e->n_var = 0u;
  e->n     = 0u;
  e->stamp = 0u;
  if (n != 0u && !vt_grow((void **)&e->var, &e->cap_var, 3u * n, sizeof(u32))) {
    t->oom = 1u;
    return;
  }
  e->n_var = n;
  for (u32 i = 0u; i < n; i++) {
    u32 g = ctc_number(x, &x->vars, &x->n_vars, &x->cap_vars, x->local[i]);
    e->var[i] = g == CT_NONE ? x->n_vars - 1u : g;
  }
  for (u32 i = 0u; i < n; i++) {
    u32 at = 0u;
    for (u32 j = 0u; j < n; j++) {
      at += e->var[j] < e->var[i];
    }
    e->var[n + at]      = e->var[i];
    e->var[2u * n + i] = at;
  }
  x->max_var = n > x->max_var ? n : x->max_var;
  ct_code_push(t, CT_END, k);
}

// The sort of an equation is checked behind its sides.
static void ctc_compile(FolCc *x, const FolLit *l) {
  x->n_local = 0u;
  ct_code_push(&x->t, CT_FUN, ctc_key(l->atom, l->sign));
  for (u32 i = 0u; term_tag(l->atom) == TAG_CTR && i < term_ctr_n(l->atom); i++) {
    ctc_compile_term(x, term_ctr_at(l->atom, i), 1u);
  }
  if (fol_atom_is_eq(l->atom)) {
    ct_code_push(&x->t, CT_FUN, ct_key(l->atom));
  }
  if (!x->t.oom) {
    ctc_compile_end(x);
  }
}

// matchCode: how many of the ops from..to the tree has from op on; where it
// goes on when it has all of them.
static u32 ctc_shared(FolCt *t, u32 from, u32 to, u32 op, u32 *next) {
  for (u32 i = from; i < to; i++) {
    const CtOp *want = &t->code[i];
    for (;;) {
      const CtOp *o = &t->op[op];
      if (o->ins == CT_SS && want->ins == CT_FUN) {
        u32 p = ct_ss_pos(t, (u32)o->arg, want->arg, 0u);
        if (p != CT_NONE && t->ss[(u32)o->arg].tgt[p] != CT_NONE) {
          op = t->ss[(u32)o->arg].tgt[p];
          continue;
        }
      } else if (o->ins != CT_SS && ct_op_eq(t, want, o)) {
        break;
      }
      if (o->alt == CT_NONE) {
        return i - from;
      }
      op = o->alt;
    }
    op++;
  }
  *next = op;
  return to - from;
}

static u8 ctc_ground(const FolCt *t, u32 end) {
  return t->end[t->code[end - 1u].arg].n_var == 0u;
}

// optimizeLiteralOrder: lit, by weight and age, gets the tree's order.
static void ctc_arrange(FolCc *x, const FolLit *lits, u32 *lit, u32 n) {
  FolCt *t = &x->t;
  if (t->entry == CT_NONE || n < 2u) {
    return;
  }
  t->n_code = x->n_vars = 0u;
  if (!vt_grow((void **)&x->order, &x->cap_order, 2u * n, sizeof(u32))) {
    t->oom = 1u;
    return;
  }
  u32 *from = x->order, *to = from + n;
  for (u32 i = 0u; i < n && !t->oom; i++) {
    from[i] = t->n_code;
    ctc_compile(x, &lits[lit[i]]);
    to[i] = t->n_code;
  }
  u32 op = t->entry;
  for (u32 i = 0u; i + 1u < n && !t->oom; i++) {
    u32 best = i, next = CT_NONE, len = ctc_shared(t, from[i], to[i], op, &next);
    u8  whole = len == to[i] - from[i], ground = ctc_ground(t, to[i]);
    for (u32 j = i + 1u; j < n && !whole; j++) {
      u32 k = ctc_shared(t, from[j], to[j], op, &next);
      whole = k == to[j] - from[j];
      if (whole || (k > len && (!ground || ctc_ground(t, to[j])))) {
        best   = j;
        len    = k;
        ground = ctc_ground(t, to[j]);
      }
    }
    u32 l = lit[i], a = from[i], b = to[i];
    lit[i]  = lit[best];  lit[best]  = l;
    from[i] = from[best]; from[best] = a;
    to[i]   = to[best];   to[best]   = b;
    if (!whole) {
      break;
    }
    op = next;
  }
  for (u32 i = 0u; i < t->n_code; i++) {
    if (t->code[i].ins == CT_END) {
      ct_push_u32(&t->idle, &t->n_idle, &t->cap_idle, (u32)t->code[i].arg);
    }
  }
}

static FolCc *fol_cc_new(void) {
  FolCc *x = (FolCc *)calloc(1, sizeof(FolCc));
  u32   *hole = (u32 *)malloc(CT_HOLES * sizeof(u32));
  if (x == NULL || hole == NULL) {
    free(x);
    free(hole);
    return NULL;
  }
  memset(hole, 0xff, CT_HOLES * sizeof(u32));
  x->t.hole  = hole;
  x->t.entry = CT_NONE;
  return x;
}

// ClauseCodeTree::insert. lit holds the literals' positions, the heaviest
// first and the older of two equal ones.
static u8 fol_cc_insert(FolCc *x, const FolLit *lits, u32 *lit, u32 n, u32 id) {
  ctc_arrange(x, lits, lit, n);
  x->t.n_code = x->n_vars = 0u;
  for (u32 i = 0u; i < n && !x->t.oom; i++) {
    ctc_compile(x, &lits[lit[i]]);
  }
  return !x->t.oom && ct_put(&x->t, id);
}

static void fol_cc_remove(FolCc *x, u32 id) {
  fol_ct_remove(&x->t, id);
}

// LiteralMatcher::prepareLiteral.
static u8 ctc_prepare(FolCc *x, CcLevel *v) {
  while (v->form < v->n_form && x->form[v->form].lit < CC_WIDE && (v->taken >> x->form[v->form].lit & 1u)) {
    v->form++;
  }
  if (v->form >= v->n_form) {
    return 0u;
  }
  v->tp = x->form[v->form].at;
  v->op = v->entry;
  x->t.ft[v->tp].key = x->form[v->form].key;
  return 1u;
}

// Matcher::execute: the next literal or clause end in v->op.
static u8 ctc_run(FolCc *x, CcLevel *v) {
  FolCt *t = &x->t;
  u8     back = !v->fresh;
  v->fresh = 0u;
  // Levels share the flat query: its root carries this level's sign.
  if (v->form < v->n_form) {
    t->ft[x->form[v->form].at].key = x->form[v->form].key;
  }
  u32 op = v->op, tp = v->tp;
  for (;;) {
    if (back) {
      if (v->n_bt != 0u) {
        v->n_bt--;
        tp = v->bt[v->n_bt].tp;
        op = v->bt[v->n_bt].op;
      } else {
        v->form++;
        if (cnf_late_tick() || !ctc_prepare(x, v)) {
          return 0u;
        }
        tp = v->tp;
        op = v->op;
      }
      back = 0u;
    }
    const CtOp   *o = &t->op[op];
    const CtFlat *f = &t->ft[tp];
    u32 next = op + 1u, pos = tp;
    u8  fail = 0u, stop = 0u;
    switch (o->ins) {
      case CT_FAIL: {
        fail = 1u;
        break;
      }
      case CT_SUCCESS: {
        // One round yields the clauses that end here.
        stop = v->form == v->first;
        fail = !stop;
        break;
      }
      case CT_END: {
        stop = 1u;
        break;
      }
      case CT_FUN: {
        fail = f->key != o->arg;
        pos++;
        break;
      }
      case CT_AVAR: {
        v->bind[(u32)o->arg] = tp;
        pos += f->size;
        break;
      }
      case CT_CVAR: {
        const CtFlat *prior = &t->ft[v->bind[(u32)o->arg]];
        fail = prior->size != f->size || !ct_term_eq(prior->t, f->t);
        pos += f->size;
        break;
      }
      case CT_SS: {
        u32 p = f->key == 0u ? CT_NONE : ct_ss_pos(t, (u32)o->arg, f->key, 0u);
        next = p == CT_NONE ? CT_NONE : t->ss[(u32)o->arg].tgt[p];
        fail = next == CT_NONE;
        break;
      }
    }
    if (fail) {
      if (o->alt != CT_NONE) {
        op = o->alt;
      } else {
        back = 1u;
      }
      continue;
    }
    if (o->alt != CT_NONE) {
      if (!vt_grow((void **)&v->bt, &v->cap_bt, v->n_bt + 1u, sizeof(CtBt))) {
        t->oom = 1u;
        return 0u;
      }
      v->bt[v->n_bt++] = (CtBt){ tp, o->alt };
    }
    if (stop) {
      v->op = op;
      v->tp = tp;
      return 1u;
    }
    op = next;
    tp = pos;
  }
}

static CtEnd *ctc_end(FolCc *x, u32 level) {
  return &x->t.end[x->t.op[x->lv[level].op].arg];
}

static void ctc_record(FolCc *x, const CcLevel *v) {
  FolCt *t = &x->t;
  CtEnd *e = &t->end[t->op[v->op].arg];
  if (e->stamp != x->stamp) {
    e->stamp = x->stamp;
    e->visited = e->finished = e->opposite_only = 0u;
    e->n = 0u;
  }
  if (e->finished) {
    return;
  }
  if (e->n == 0u && x->form[v->form].opposite) {
    e->opposite_only = 1u;
  }
  if (!vt_grow((void **)&e->match, &e->cap, 2u * (e->n + 1u), sizeof(u32)) ||
      !vt_grow((void **)&x->mb, &x->cap_mb, x->n_mb + e->n_var + 1u, sizeof(u32))) {
    t->oom = 1u;
    return;
  }
  for (u32 i = 0u; i < e->n_var; i++) {
    x->mb[x->n_mb + e->var[2u * e->n_var + i]] = v->bind[i];
  }
  e->match[2u * e->n]      = v->form;
  e->match[2u * e->n + 1u] = x->n_mb;
  e->n++;
  x->n_mb += e->n_var;
}

static void ctc_found(FolCc *x, CcLevel *v, u32 op) {
  x->t.oom |= !ct_push_u32(&v->found, &v->n_found, &v->cap_found, op);
}

// LiteralMatcher::doEagerMatching: the clauses that end here come first,
// then the literals in the order they were found.
static void ctc_exhaust(FolCc *x, u32 level) {
  CcLevel *v = &x->lv[level];
  u32      op = v->op, ends = 0u;
  v->n_found = 0u;
  while (ctc_run(x, v)) {
    if (x->t.op[v->op].ins == CT_END) {
      ctc_record(x, v);
      ctc_found(x, v, v->op);
    } else {
      ctc_found(x, v, v->op);
      for (u32 i = v->n_found - 1u; i > ends && !x->t.oom; i--) {
        u32 o = v->found[i];
        v->found[i] = v->found[i - 1u];
        v->found[i - 1u] = o;
      }
      ends++;
    }
  }
  for (u32 i = 0u, j = v->n_found; i + 1u < j; i++) {
    u32 o = v->found[i];
    v->found[i] = v->found[--j];
    v->found[j] = o;
  }
  v->eager = 1u;
  v->op    = op;
}

// ClauseMatcher::occupiedPositions: a query literal that is all another
// level can match.
static u64 ctc_occupied(FolCc *x) {
  u64 taken = 0ull;
  for (u32 k = 0u; x->n_lits <= CC_WIDE && k < x->n_lv; k++) {
    if (x->lv[k].eager) {
      const CtEnd *e = ctc_end(x, k);
      u64 domain = 0ull;
      for (u32 i = 0u; i < e->n; i++) {
        domain |= 1ull << x->form[e->match[2u * i]].lit;
      }
      taken |= domain != 0ull && (domain & (domain - 1ull)) == 0ull ? domain : 0ull;
    }
  }
  return taken;
}

// ClauseMatcher::enterLiteral: with last, only the clauses that end here.
static void ctc_enter(FolCc *x, u32 entry, u8 last) {
  u32 cap = x->cap_lv;
  if (x->n_lv != 0u) {
    ctc_end(x, x->n_lv - 1u)->visited = 1u;
  }
  u64 taken = last ? 0ull : ctc_occupied(x);
  if (!vt_grow((void **)&x->lv, &x->cap_lv, x->n_lv + 1u, sizeof(CcLevel))) {
    x->t.oom = 1u;
    return;
  }
  memset(x->lv + cap, 0, (size_t)(x->cap_lv - cap) * sizeof(CcLevel));
  CcLevel *v = &x->lv[x->n_lv];
  if (!vt_grow((void **)&v->bind, &v->cap_bind, x->max_var + 1u, sizeof(u32))) {
    x->t.oom = 1u;
    return;
  }
  x->n_lv++;
  v->n_bt = v->n_found = 0u;
  v->taken  = taken;
  v->entry  = v->op = entry;
  v->form   = 0u;
  v->n_form = x->sres && x->cut != CT_NONE ? x->n_form / 2u : x->n_form;
  v->fresh  = 1u;
  v->matched = v->eager = 0u;
  if (!last && ctc_prepare(x, v)) {
    v->first = v->form;
    return;
  }
  v->first = v->form;
  v->eager = 1u;
  v->fresh = 0u;
  for (u32 o = entry; o != CT_NONE; o = x->t.op[o].alt) {
    if (x->t.op[o].ins == CT_SUCCESS) {
      ctc_found(x, v, o);
    }
  }
}

static u8 ctc_level_next(FolCc *x, CcLevel *v) {
  if (v->eager) {
    v->matched = v->n_found != 0u;
    if (v->matched) {
      v->op = v->found[--v->n_found];
    }
    return v->matched;
  }
  if (!v->fresh && !v->matched) {
    return 0u;
  }
  v->matched = ctc_run(x, v);
  if (v->matched && x->t.op[v->op].ins == CT_END) {
    ctc_record(x, v);
  }
  return v->matched;
}

static u8 ctc_same_term(const FolCc *x, u32 a, u32 b) {
  const CtFlat *f = &x->t.ft[a], *g = &x->t.ft[b];
  if (f->key != g->key || f->var != g->var || f->size != g->size) {
    return 0u;
  }
  u32 k = 1u;
  while (k < f->size && x->cls[a + k] == x->cls[b + k]) {
    k += x->t.ft[a + k].size;
  }
  return k >= f->size;
}

static u8 ctc_classes(FolCc *x) {
  const FolCt *t = &x->t;
  u32 cap = 16u;
  while (cap < 2u * t->n_ft) {
    cap *= 2u;
  }
  if (!vt_grow((void **)&x->cls, &x->cap_cls, t->n_ft + 1u, sizeof(u32)) ||
      !vt_grow((void **)&x->slot, &x->cap_slot, cap, sizeof(u32))) {
    x->t.oom = 1u;
    return 0u;
  }
  memset(x->slot, 0xFF, (size_t)cap * sizeof(u32));
  for (u32 p = t->n_ft; p-- > 0u;) {
    const CtFlat *f = &t->ft[p];
    u64 h = cnf_term_mix(f->key, f->var);
    for (u32 k = 1u; k < f->size; k += t->ft[p + k].size) {
      h = cnf_term_mix(h, x->cls[p + k]);
    }
    u32 i = (u32)(h ^ (h >> 32)) & (cap - 1u);
    while (x->slot[i] != CT_NONE && !ctc_same_term(x, x->slot[i], p)) {
      i = (i + 1u) & (cap - 1u);
    }
    x->slot[i] = x->slot[i] == CT_NONE ? p : x->slot[i];
    x->cls[p]  = x->slot[i];
  }
  x->classed = 1u;
  return 1u;
}

// The variables that two literals of a clause have in common, as the place
// of each in either's bindings, written from both[at] on.
static u32 ctc_shared_vars(FolCc *x, const CtEnd *a, const CtEnd *b, u32 at) {
  u32 n = a->n_var < b->n_var ? a->n_var : b->n_var, m = 0u;
  x->at = at;
  if ((!x->classed && !ctc_classes(x)) || !vt_grow((void **)&x->both, &x->cap_both, at + 2u * n + 1u, sizeof(u32))) {
    x->t.oom = 1u;
    return 0u;
  }
  const u32 *av = a->var + a->n_var, *bv = b->var + b->n_var;
  for (u32 p = 0u, q = 0u; p < a->n_var && q < b->n_var;) {
    if (av[p] == bv[q]) {
      x->both[at + 2u * m]        = p++;
      x->both[at + 2u * m++ + 1u] = q++;
    } else if (av[p] < bv[q]) {
      p++;
    } else {
      q++;
    }
  }
  return m;
}

// The class of what match m of e gives the k-th shared variable; side 0 for
// ctc_shared_vars's a.
fn u32 ctc_bound(const FolCc *x, const CtEnd *e, u32 m, u32 side, u32 k) {
  return x->cls[x->mb[e->match[2u * m + 1u] + x->both[x->at + 2u * k + side]]];
}

// Two literals of the clause may take these matches together.
static u8 ctc_agree(const FolCc *x, const CtEnd *a, u32 i, const CtEnd *b, u32 j, u32 shared) {
  const CcForm *f = &x->form[a->match[2u * i]], *g = &x->form[b->match[2u * j]];
  if (f->lit == g->lit || (f->opposite && g->opposite)) {
    return 0u;
  }
  u32 k = 0u;
  while (k < shared && ctc_bound(x, a, i, 0u, k) == ctc_bound(x, b, j, 1u, k)) {
    k++;
  }
  return k == shared;
}

static void ctc_swap(CtEnd *e, u32 i, u32 j) {
  for (u32 k = 0u; k < 2u; k++) {
    u32 m = e->match[2u * i + k];
    e->match[2u * i + k] = e->match[2u * j + k];
    e->match[2u * j + k] = m;
  }
}

// The group of p's matches that bind the shared variables as match m of e
// does, or the free place for it.
static CcGroup *ctc_group(FolCc *x, const CtEnd *e, u32 m, u32 side, const CtEnd *p, u32 shared, u32 mask) {
  u64 h = 0ull;
  for (u32 k = 0u; k < shared; k++) {
    h = cnf_term_mix(h, ctc_bound(x, e, m, side, k));
  }
  for (u32 i = (u32)(h ^ (h >> 32)) & mask;; i = (i + 1u) & mask) {
    CcGroup *g = &x->group[i];
    u32      k = 0u;
    while (g->match != CT_NONE && k < shared &&
           ctc_bound(x, e, m, side, k) == ctc_bound(x, p, g->match, 1u, k)) {
      k++;
    }
    if (g->match == CT_NONE || k == shared) {
      return g;
    }
  }
}

// Drops the matches of e that agree with none of p's (existsCompatibleMatch).
static void ctc_drop_lone(FolCc *x, CtEnd *e, const CtEnd *p) {
  u32 shared = ctc_shared_vars(x, e, p, 0u), cap = 4u;
  while (cap < 2u * p->n) {
    cap *= 2u;
  }
  if (x->t.oom || !vt_grow((void **)&x->group, &x->cap_group, cap, sizeof(CcGroup))) {
    x->t.oom = 1u;
    return;
  }
  memset(x->group, 0xFF, (size_t)cap * sizeof(CcGroup));
  for (u32 i = 0u; i < p->n; i++) {
    CcGroup      *g = ctc_group(x, p, i, 1u, p, shared, cap - 1u);
    const CcForm *f = &x->form[p->match[2u * i]];
    u32          *l = &g->lit[f->opposite];
    g->match = g->match == CT_NONE ? i : g->match;
    *l       = *l == CT_NONE || *l == f->lit ? f->lit : CC_MANY;
  }
  for (u32 m = e->n; m-- > 0u;) {
    const CcGroup *g = ctc_group(x, e, m, 0u, p, shared, cap - 1u);
    const CcForm  *f = &x->form[e->match[2u * m]];
    u8 some = 0u;
    for (u32 o = 0u; o < 2u - f->opposite; o++) {
      some |= g->lit[o] != CT_NONE && g->lit[o] != f->lit;
    }
    if (!some) {
      ctc_swap(e, m, --e->n);
    }
  }
}

static u8 ctc_may_enter(FolCc *x) {
  u32    top = x->n_lv - 1u;
  CtEnd *e = ctc_end(x, top);
  if (e->stamp == x->stamp && e->visited) {
    return 0u;
  }
  if (top != 0u && e->n_var != 0u && !x->lv[top].eager) {
    ctc_exhaust(x, top);
  }
  for (u32 k = 0u; k < top && !x->t.oom; k++) {
    const CtEnd *p = ctc_end(x, k);
    if (p->n_var != 0u && !x->lv[k].eager) {
      ctc_exhaust(x, k);
    }
    ctc_drop_lone(x, e, p);
    if (e->n == 0u) {
      return 0u;
    }
  }
  return 1u;
}

// ClauseMatcher::matchGlobalVars: one match for every literal such that all
// agree, or 0. The tries reorder the matches, as Vampire's do.
static u8 ctc_together(FolCc *x, u32 n, u32 *cut) {
  u32 pairs = x->cap_pair;
  if (!vt_grow((void **)&x->left, &x->cap_left, n * (n + 1u), sizeof(u32)) ||
      !vt_grow((void **)&x->pick, &x->cap_pick, n, sizeof(u32)) ||
      !vt_grow((void **)&x->pair, &x->cap_pair, n * n, sizeof(CcPair))) {
    x->t.oom = 1u;
    return 0u;
  }
  memset(x->pair + pairs, 0, (size_t)(x->cap_pair - pairs) * sizeof(CcPair));
  if (++x->pair_stamp == 0u) {
    memset(x->pair, 0, (size_t)x->cap_pair * sizeof(CcPair));
    x->pair_stamp = 1u;
  }
  u32 *left = x->left, *pick = x->pick, w = n + 1u, i = 0u, used = 0u;
  for (u32 j = 0u; j < n; j++) {
    left[j * w] = ctc_end(x, j)->n;
  }
  pick[0] = 0u;
  while (i < n) {
    if (cnf_late_tick() || x->t.oom) {
      return 0u;
    }
    if (pick[i] == left[i * w + i]) {
      if (i == 0u) {
        return 0u;
      }
      pick[--i]++;
      continue;
    }
    const CtEnd *e = ctc_end(x, i);
    u8 open = 1u;
    for (u32 j = i + 1u; j < n && open; j++) {
      CtEnd *o = ctc_end(x, j);
      CcPair *c = &x->pair[j * n + i];
      if (c->stamp != x->pair_stamp) {
        *c   = (CcPair){ x->pair_stamp, used, ctc_shared_vars(x, e, o, used) };
        used += 2u * c->n;
      }
      x->at = c->at;
      u32 rem = left[j * w + i], shared = c->n;
      for (u32 k = 0u; k < rem && !x->t.oom;) {
        if (ctc_agree(x, e, pick[i], o, k, shared)) {
          k++;
        } else {
          ctc_swap(o, k, --rem);
        }
      }
      open = rem != 0u;
      left[j * w + i + 1u] = rem;
    }
    if (!open) {
      pick[i]++;
    } else if (++i < n) {
      pick[i] = 0u;
    }
  }
  *cut = CT_NONE;
  for (u32 j = 0u; x->sres && j < n && *cut == CT_NONE; j++) {
    const CcForm *f = &x->form[ctc_end(x, j)->match[2u * pick[j]]];
    *cut = f->opposite ? f->lit : CT_NONE;
  }
  return 1u;
}

// ClauseMatcher::checkCandidate.
static u8 ctc_check(FolCc *x, u32 *cut) {
  u32 n = x->n_lv - 1u;
  *cut = CT_NONE;
  if (n > 1u) {
    for (u32 k = n; k-- > 0u && !x->lv[k].eager;) {
      if (ctc_end(x, k)->n_var != 0u) {
        ctc_exhaust(x, k);
      }
    }
    return !x->t.oom && ctc_together(x, n, cut);
  }
  if (n == 1u && x->sres) {
    const CtEnd *e = ctc_end(x, 0u);
    for (u32 i = 0u; i < e->n; i++) {
      const CcForm *f = &x->form[e->match[2u * i]];
      if (!f->opposite) {
        *cut = CT_NONE;
        break;
      }
      *cut = f->lit;
    }
  }
  return 1u;
}

// ClauseMatcher::leaveLiteral.
static void ctc_leave(FolCc *x) {
  x->n_lv--;
  if (x->n_lv != 0u) {
    ctc_end(x, x->n_lv - 1u)->finished = 1u;
    if (x->cut == x->n_lv - 1u) {
      x->cut = CT_NONE;
    }
  }
}

static void ctc_form(FolCc *x, Term atom, u8 sign, u32 lit, u8 swap) {
  FolCt *t = &x->t;
  if (!vt_grow((void **)&x->form, &x->cap_form, x->n_form + 1u, sizeof(CcForm)) ||
      !vt_grow((void **)&t->ft, &t->cap_ft, t->n_ft + 1u, sizeof(CtFlat))) {
    t->oom = 1u;
    return;
  }
  u32 n = term_tag(atom) == TAG_CTR ? term_ctr_n(atom) : 0u;
  x->form[x->n_form++] = (CcForm){ ctc_key(atom, sign), t->n_ft, lit, 0u };
  t->ft[t->n_ft++] = (CtFlat){ 0u, atom, 1u, 0u };
  for (u32 i = 0u; i < n && !t->oom; i++) {
    ct_flatten(t, term_ctr_at(atom, swap ? n - 1u - i : i), 1u);
  }
  if (fol_atom_is_eq(atom) && !t->oom) {
    if (!vt_grow((void **)&t->ft, &t->cap_ft, t->n_ft + 1u, sizeof(CtFlat))) {
      t->oom = 1u;
      return;
    }
    t->ft[t->n_ft++] = (CtFlat){ ct_key(atom), atom, 1u, 0u };
  }
}

// ClauseMatcher::init.
static u8 fol_cc_begin(FolCc *x, const FolLit *lits, u32 n, u8 sres) {
  FolCt *t = &x->t;
  x->n_lv = 0u;
  if (t->oom || t->entry == CT_NONE || n == 0u) {
    return 0u;
  }
  x->n_form = x->n_mb = t->n_ft = 0u;
  x->n_lits = n;
  x->sres   = sres;
  x->cut    = CT_NONE;
  x->classed = 0u;
  for (u8 open = 0u; open < 2u; open++) {
    for (u32 i = 0u; i < n; i++) {
      if (cnf_term_is_ground(lits[i].atom, 0u) != open) {
        for (u8 swap = 0u; swap <= fol_atom_is_eq(lits[i].atom); swap++) {
          ctc_form(x, lits[i].atom, lits[i].sign, i, swap);
        }
      }
    }
  }
  u32 base = x->n_form;
  if (sres && !t->oom && !vt_grow((void **)&x->form, &x->cap_form, 2u * base, sizeof(CcForm))) {
    t->oom = 1u;
  }
  for (u32 i = 0u; sres && !t->oom && i < base; i++) {
    CcForm f = x->form[i];
    f.key ^= 1ull << 61;
    f.opposite = 1u;
    x->form[x->n_form++] = f;
  }
  if (++x->stamp == 0u) {
    for (u32 i = 0u; i < t->n_end; i++) {
      t->end[i].stamp = 0u;
    }
    x->stamp = 1u;
  }
  if (!t->oom) {
    ctc_enter(x, t->entry, 0u);
  }
  return !t->oom;
}

// ClauseMatcher::next: the next clause, CT_NONE without one. It subsumes
// the query when *cut is CT_NONE, else it cuts that literal.
static u32 fol_cc_next(FolCc *x, u32 *cut) {
  while (x->n_lv != 0u && !x->t.oom && !cnf_late_tick()) {
    CcLevel *v = &x->lv[x->n_lv - 1u];
    if (!ctc_level_next(x, v)) {
      if (g_cnf_late || x->t.oom) {
        break;
      }
      ctc_leave(x);
      continue;
    }
    const CtOp *o = &x->t.op[v->op];
    if (o->ins == CT_SUCCESS) {
      u32 id = (u32)o->arg;
      if (ctc_check(x, cut)) {
        return id;
      }
    } else if (ctc_may_enter(x) && !x->t.oom) {
      u32 top = x->n_lv - 1u;
      if (x->sres && x->cut == CT_NONE && ctc_end(x, top)->opposite_only) {
        x->cut = top;
      }
      ctc_enter(x, x->lv[top].op + 1u, x->n_lv == x->n_lits);
    }
  }
  return CT_NONE;
}

static void fol_cc_free(FolCc *x) {
  if (x == NULL) {
    return;
  }
  for (u32 i = 0u; i < x->cap_lv; i++) {
    free(x->lv[i].bt); free(x->lv[i].bind); free(x->lv[i].found);
  }
  free(x->order); free(x->local); free(x->vars); free(x->form); free(x->lv); free(x->mb);
  free(x->left); free(x->pick); free(x->cls); free(x->slot); free(x->both); free(x->pair); free(x->group);
  fol_ct_release(&x->t);
  free(x);
}
