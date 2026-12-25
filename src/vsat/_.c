// Vampire 5.0.1's AVATAR SAT stack, for the clausal engine's Vampire
// trace mode (THVM_FOL_VAVATAR, docs/ATP/vampire_trace.md): the MiniSat
// that Vampire bundles (Minisat/core/Solver.cc, Minisat/mtl/Heap.h,
// Minisat/mtl/Sort.h) under SAT/MinimizingSolver.cpp, the stack that
// Saturation/Splitter.cpp:73-111 builds with the default options
// (sas=minisat, amm=on).  Every decision, heap move, tie and float
// rounding follows the original, so the same clause sequence yields the
// same model.  src/cdcl/ stays the engine's general solver.
//
// Vampire's variables count from 1 and its literals are +v and -v;
// MiniSat's variable v - 1 stands for Vampire's v
// (SAT/MinisatInterfacing.hpp), and a MiniSat literal is 2 * var + 1
// when negative.  Clause activities are floats and variable activities
// doubles, as in MiniSat.  A removed clause frees its memory and leaves
// a NULL slot that watch lists drop lazily, in order, as MiniSat's
// OccLists do.  MiniSat's garbage collector only moves clauses, so it
// has no counterpart here.

#define VSAT_UNDEF 0xFFFFFFFFu

typedef struct {
  u32   size;
  u8    learnt;
  float act;
  u32   lit[];
} VsatClause;

typedef struct {
  u32 cref, blocker;
} VsatWatch;

typedef struct {
  VsatWatch *w;
  u32        n, cap;
  u8         dirty;
} VsatWatches;

typedef struct {
  u32 *a;
  u32  n, cap;
} VsatStack;

typedef struct VsatS {
  // MiniSat (Minisat/core/Solver.h)
  u32          nvars, vcap;
  VsatClause **ca;              // by clause reference; NULL once removed
  u32          nca, ca_cap;
  VsatStack    clauses, learnts;
  VsatWatches *watches;         // by literal: clauses watching its negation
  i8          *assigns;         // by var: 1 true, 0 false, -1 undefined
  u32         *reason, *level;
  u8          *polarity;        // saved phase: 1 decides the var false
  u8          *decision, *seen;
  double      *activity;
  u32         *heap;            // order_heap, most active first
  i32         *heap_idx;
  u32          heap_n;
  u32         *trail, *trail_lim;
  u32          trail_n, nlevels, qhead;
  VsatStack    learnt, toclear, scratch;
  u32         *stk_i, *stk_l;   // litRedundant's stack
  u32          stk_n, stk_cap;
  double       var_inc, cla_inc;
  double       max_learnts, adjust_confl;
  i32          adjust_cnt;
  i64          simp_assigns, simp_props;
  u64          conflicts, propagations, decisions, budget;
  u64          num_clauses, num_learnts, clauses_literals, learnts_literals;
  u8           ok, oom, stopped;
  i8          *model;           // by var, after a satisfiable solve
  u32          model_n;
  u32          polls;
  int        (*poll)(void *);   // nonzero stops the solve (unknown)
  void        *poll_arg;
  // MinimizingSolver (SAT/MinimizingSolver.hpp)
  u8           amm;             // 0: MiniSat's model as is (-amm off)
  u32          mvars;           // _varCnt
  u8           mvalid;          // _assignmentValid
  i32        **scl;             // the clauses as added, literals sorted
  u32         *scl_n;
  u8          *scl_sat;         // _satisfiedClauses
  u32          n_scl, scl_cap;
  VsatStack    unprocessed;
  u8          *asgn;            // by Vampire var
  VsatStack   *watcher, *clidx;
  u32         *unscnt;
  u32         *mheap;           // the DynamicHeap, one-based
  u32         *mheap_pos;       // 0: not in the heap
  u32          mheap_n;
  VsatStack    touched;         // vars whose value may differ from the last vsat_changes
  i8          *known;           // without the minimizer: the model that vsat_changes last read
  u32          n_known, cap_known;
  u32          fixed_seen;      // the level 0 trail that touched covers
} Vsat;

static int vsat_grow(void **p, u32 *cap, u64 need, size_t sz) {
  if (need <= *cap) {
    return 1;
  }
  u64 ncap = (*cap == 0u) ? 16u : *cap;
  while (ncap < need) {
    ncap *= 2u;
  }
  if (ncap > 0xFFFFFFFFull) {
    return 0;
  }
  void *np = realloc(*p, (size_t)ncap * sz);
  if (np == NULL) {
    return 0;
  }
  *p = np;
  *cap = (u32)ncap;
  return 1;
}

static void vsat_push(Vsat *s, VsatStack *st, u32 x) {
  if (st->n >= st->cap && !vsat_grow((void **)&st->a, &st->cap, (u64)st->n + 1u, sizeof(u32))) {
    s->oom = 1u;
    return;
  }
  st->a[st->n++] = x;
}

static void vsat_watch_push(Vsat *s, u32 p, u32 cref, u32 blocker) {
  VsatWatches *ws = &s->watches[p];
  if (ws->n >= ws->cap && !vsat_grow((void **)&ws->w, &ws->cap, (u64)ws->n + 1u, sizeof(VsatWatch))) {
    s->oom = 1u;
    return;
  }
  ws->w[ws->n].cref    = cref;
  ws->w[ws->n].blocker = blocker;
  ws->n++;
}

fn i8 vsat_lval(const Vsat *s, u32 p) {
  i8 a = s->assigns[p >> 1];
  return (a < 0) ? a : (i8)(a ^ (i8)(p & 1u));
}

// --- order_heap (Minisat/mtl/Heap.h): a binary min-heap under
// VarOrderLt, activity[x] > activity[y]. ---

static void vsat_heap_up(Vsat *s, u32 i) {
  u32 x = s->heap[i];
  while (i != 0u) {
    u32 p = (i - 1u) >> 1;
    if (!(s->activity[x] > s->activity[s->heap[p]])) {
      break;
    }
    s->heap[i] = s->heap[p];
    s->heap_idx[s->heap[p]] = (i32)i;
    i = p;
  }
  s->heap[i] = x;
  s->heap_idx[x] = (i32)i;
}

static void vsat_heap_down(Vsat *s, u32 i) {
  u32 x = s->heap[i];
  while (2u * i + 1u < s->heap_n) {
    u32 l = 2u * i + 1u, r = 2u * i + 2u;
    u32 child = (r < s->heap_n && s->activity[s->heap[r]] > s->activity[s->heap[l]]) ? r : l;
    if (!(s->activity[s->heap[child]] > s->activity[x])) {
      break;
    }
    s->heap[i] = s->heap[child];
    s->heap_idx[s->heap[i]] = (i32)i;
    i = child;
  }
  s->heap[i] = x;
  s->heap_idx[x] = (i32)i;
}

static void vsat_heap_insert(Vsat *s, u32 v) {
  s->heap_idx[v] = (i32)s->heap_n;
  s->heap[s->heap_n++] = v;
  vsat_heap_up(s, (u32)s->heap_idx[v]);
}

static u32 vsat_heap_remove_min(Vsat *s) {
  u32 x = s->heap[0];
  s->heap[0] = s->heap[s->heap_n - 1u];
  s->heap_idx[s->heap[0]] = 0;
  s->heap_idx[x] = -1;
  s->heap_n--;
  if (s->heap_n > 1u) {
    vsat_heap_down(s, 0u);
  }
  return x;
}

// Heap::build: the given vars in order, then percolateDown from the
// last parent to the root.
static void vsat_heap_build(Vsat *s, const u32 *ns, u32 n) {
  for (u32 i = 0; i < s->heap_n; i++) {
    s->heap_idx[s->heap[i]] = -1;
  }
  s->heap_n = 0u;
  for (u32 i = 0; i < n; i++) {
    s->heap_idx[ns[i]] = (i32)i;
    s->heap[s->heap_n++] = ns[i];
  }
  for (i64 i = (i64)s->heap_n / 2 - 1; i >= 0; i--) {
    vsat_heap_down(s, (u32)i);
  }
}

static void vsat_insert_var_order(Vsat *s, u32 x) {
  if (s->heap_idx[x] < 0 && s->decision[x]) {
    vsat_heap_insert(s, x);
  }
}

static Vsat *vsat_new(void) {
  Vsat *s = (Vsat *)calloc(1, sizeof(Vsat));
  if (s == NULL) {
    return NULL;
  }
  s->ok           = 1u;
  s->amm          = 1u;
  s->var_inc      = 1.0;
  s->cla_inc      = 1.0;
  s->simp_assigns = -1;
  return s;
}

static void vsat_free(Vsat *s) {
  if (s == NULL) {
    return;
  }
  for (u32 i = 0; i < s->nca; i++) {
    free(s->ca[i]);
  }
  for (u32 i = 0; i < 2u * s->nvars; i++) {
    free(s->watches[i].w);
  }
  for (u32 i = 0; i < s->n_scl; i++) {
    free(s->scl[i]);
  }
  for (u32 v = 0; v <= s->mvars && s->watcher != NULL; v++) {
    free(s->watcher[v].a);
    free(s->clidx[v].a);
  }
  free(s->ca);
  free(s->clauses.a);
  free(s->learnts.a);
  free(s->watches);
  free(s->assigns);
  free(s->reason);
  free(s->level);
  free(s->polarity);
  free(s->decision);
  free(s->seen);
  free(s->activity);
  free(s->heap);
  free(s->heap_idx);
  free(s->trail);
  free(s->trail_lim);
  free(s->learnt.a);
  free(s->toclear.a);
  free(s->scratch.a);
  free(s->stk_i);
  free(s->stk_l);
  free(s->model);
  free(s->scl);
  free(s->scl_n);
  free(s->scl_sat);
  free(s->unprocessed.a);
  free(s->asgn);
  free(s->watcher);
  free(s->clidx);
  free(s->unscnt);
  free(s->mheap);
  free(s->mheap_pos);
  free(s->touched.a);
  free(s->known);
  free(s);
}

// Solver::newVar (Solver.cc:105-128) with the default user polarity
// (undefined) and decision flag (on).
static void vsat_new_var(Vsat *s) {
  u32 v = s->nvars;
  if (v + 1u > s->vcap) {
    u32 nc = (s->vcap == 0u) ? 16u : 2u * s->vcap;
    void *p[11] = {
      realloc(s->watches,  (size_t)2u * nc * sizeof(VsatWatches)),
      realloc(s->assigns,  (size_t)nc * sizeof(i8)),
      realloc(s->reason,   (size_t)nc * sizeof(u32)),
      realloc(s->level,    (size_t)nc * sizeof(u32)),
      realloc(s->polarity, (size_t)nc),
      realloc(s->decision, (size_t)nc),
      realloc(s->seen,     (size_t)nc),
      realloc(s->activity, (size_t)nc * sizeof(double)),
      realloc(s->heap,     (size_t)nc * sizeof(u32)),
      realloc(s->heap_idx, (size_t)nc * sizeof(i32)),
      realloc(s->trail,    (size_t)nc * sizeof(u32)),
    };
    if (p[0] != NULL) {
      s->watches = (VsatWatches *)p[0];
    }
    if (p[1] != NULL) {
      s->assigns = (i8 *)p[1];
    }
    if (p[2] != NULL) {
      s->reason = (u32 *)p[2];
    }
    if (p[3] != NULL) {
      s->level = (u32 *)p[3];
    }
    if (p[4] != NULL) {
      s->polarity = (u8 *)p[4];
    }
    if (p[5] != NULL) {
      s->decision = (u8 *)p[5];
    }
    if (p[6] != NULL) {
      s->seen = (u8 *)p[6];
    }
    if (p[7] != NULL) {
      s->activity = (double *)p[7];
    }
    if (p[8] != NULL) {
      s->heap = (u32 *)p[8];
    }
    if (p[9] != NULL) {
      s->heap_idx = (i32 *)p[9];
    }
    if (p[10] != NULL) {
      s->trail = (u32 *)p[10];
    }
    for (u32 k = 0; k < 11u; k++) {
      if (p[k] == NULL) {
        s->oom = 1u;
        return;
      }
    }
    void *tl = realloc(s->trail_lim, (size_t)nc * sizeof(u32));
    if (tl == NULL) {
      s->oom = 1u;
      return;
    }
    s->trail_lim = (u32 *)tl;
    s->vcap = nc;
  }
  memset(&s->watches[2u * v], 0, 2u * sizeof(VsatWatches));
  s->assigns[v]  = -1;
  s->reason[v]   = VSAT_UNDEF;
  s->level[v]    = 0u;
  s->activity[v] = 0.0;
  s->seen[v]     = 0u;
  s->polarity[v] = 1u;
  s->decision[v] = 1u;
  s->heap_idx[v] = -1;
  s->nvars = v + 1u;
  vsat_insert_var_order(s, v);
}

static u32 vsat_alloc(Vsat *s, const u32 *lits, u32 n, u8 learnt) {
  if (s->nca >= s->ca_cap &&
      !vsat_grow((void **)&s->ca, &s->ca_cap, (u64)s->nca + 1u, sizeof(VsatClause *))) {
    s->oom = 1u;
    return VSAT_UNDEF;
  }
  VsatClause *c = (VsatClause *)malloc(sizeof(VsatClause) + (size_t)n * sizeof(u32));
  if (c == NULL) {
    s->oom = 1u;
    return VSAT_UNDEF;
  }
  c->size   = n;
  c->learnt = learnt;
  c->act    = 0.0f;
  memcpy(c->lit, lits, (size_t)n * sizeof(u32));
  s->ca[s->nca] = c;
  return s->nca++;
}

static void vsat_attach(Vsat *s, u32 cr) {
  const VsatClause *c = s->ca[cr];
  vsat_watch_push(s, c->lit[0] ^ 1u, cr, c->lit[1]);
  vsat_watch_push(s, c->lit[1] ^ 1u, cr, c->lit[0]);
  if (c->learnt) {
    s->num_learnts++;
    s->learnts_literals += c->size;
  } else {
    s->num_clauses++;
    s->clauses_literals += c->size;
  }
}

static u8 vsat_locked(const Vsat *s, u32 cr) {
  u32 l0 = s->ca[cr]->lit[0];
  return vsat_lval(s, l0) == 1 && s->reason[l0 >> 1] == cr;
}

// Solver::removeClause with the lazy detachClause (OccLists::smudge).
static void vsat_remove_clause(Vsat *s, u32 cr) {
  VsatClause *c = s->ca[cr];
  s->watches[c->lit[0] ^ 1u].dirty = 1u;
  s->watches[c->lit[1] ^ 1u].dirty = 1u;
  if (c->learnt) {
    s->num_learnts--;
    s->learnts_literals -= c->size;
  } else {
    s->num_clauses--;
    s->clauses_literals -= c->size;
  }
  if (vsat_locked(s, cr)) {
    s->reason[c->lit[0] >> 1] = VSAT_UNDEF;
  }
  free(c);
  s->ca[cr] = NULL;
}

static void vsat_enqueue(Vsat *s, u32 p, u32 from) {
  s->assigns[p >> 1] = (i8)(1u - (p & 1u));
  s->reason[p >> 1]  = from;
  s->level[p >> 1]   = s->nlevels;
  s->trail[s->trail_n++] = p;
}

// Solver::cancelUntil with full phase saving (phase_saving = 2).
static void vsat_cancel(Vsat *s, u32 level) {
  if (s->nlevels <= level) {
    return;
  }
  for (i64 c = (i64)s->trail_n - 1; c >= (i64)s->trail_lim[level]; c--) {
    u32 x = s->trail[c] >> 1;
    s->assigns[x]  = -1;
    s->polarity[x] = (u8)(s->trail[c] & 1u);
    vsat_insert_var_order(s, x);
  }
  s->qhead   = s->trail_lim[level];
  s->trail_n = s->trail_lim[level];
  s->nlevels = level;
}

// Solver::pickBranchLit with random_var_freq 0 and rnd_pol off: the most
// active unassigned var, at its saved phase.
static u32 vsat_pick(Vsat *s) {
  u32 next = VSAT_UNDEF;
  while (next == VSAT_UNDEF || s->assigns[next] >= 0 || !s->decision[next]) {
    if (s->heap_n == 0u) {
      return VSAT_UNDEF;
    }
    next = vsat_heap_remove_min(s);
  }
  return 2u * next + s->polarity[next];
}

// OccLists::clean: drop the watchers of removed clauses, keeping order.
static void vsat_clean(Vsat *s, u32 p) {
  VsatWatches *ws = &s->watches[p];
  u32 j = 0u;
  for (u32 i = 0; i < ws->n; i++) {
    if (s->ca[ws->w[i].cref] != NULL) {
      ws->w[j++] = ws->w[i];
    }
  }
  ws->n = j;
  ws->dirty = 0u;
}

// Solver::propagate (Solver.cc:536-593).
static u32 vsat_propagate(Vsat *s) {
  u32 confl     = VSAT_UNDEF;
  u64 num_props = 0u;
  while (s->qhead < s->trail_n) {
    u32 p = s->trail[s->qhead++];
    if (s->watches[p].dirty) {
      vsat_clean(s, p);
    }
    VsatWatches *ws = &s->watches[p];
    VsatWatch *i, *j, *end;
    num_props++;
    for (i = j = ws->w, end = ws->w + ws->n; i != end;) {
      u32 blocker = i->blocker;
      if (vsat_lval(s, blocker) == 1) {
        *j++ = *i++;
        continue;
      }
      u32 cr = i->cref;
      VsatClause *c = s->ca[cr];
      u32 false_lit = p ^ 1u;
      if (c->lit[0] == false_lit) {
        c->lit[0] = c->lit[1];
        c->lit[1] = false_lit;
      }
      i++;
      u32 first = c->lit[0];
      VsatWatch w = { cr, first };
      if (first != blocker && vsat_lval(s, first) == 1) {
        *j++ = w;
        continue;
      }
      u8 moved = 0u;
      for (u32 k = 2; k < c->size; k++) {
        if (vsat_lval(s, c->lit[k]) != 0) {
          c->lit[1] = c->lit[k];
          c->lit[k] = false_lit;
          vsat_watch_push(s, c->lit[1] ^ 1u, cr, first);
          moved = 1u;
          break;
        }
      }
      if (moved) {
        continue;
      }
      *j++ = w;
      if (vsat_lval(s, first) == 0) {
        confl = cr;
        s->qhead = s->trail_n;
        while (i < end) {
          *j++ = *i++;
        }
      } else {
        vsat_enqueue(s, first, cr);
      }
    }
    ws->n -= (u32)(i - j);
  }
  s->propagations += num_props;
  s->simp_props   -= (i64)num_props;
  return confl;
}

// Solver::addClause_ (Solver.cc:139-169) at decision level 0: sort,
// drop satisfied clauses, false and repeated literals.
static int vsat_add_minisat(Vsat *s, u32 *ps, u32 n) {
  if (!s->ok) {
    return 0;
  }
  for (u32 i = 1; i < n; i++) {
    u32 x = ps[i], k = i;
    while (k > 0u && ps[k - 1u] > x) {
      ps[k] = ps[k - 1u];
      k--;
    }
    ps[k] = x;
  }
  u32 p = VSAT_UNDEF, j = 0u;
  for (u32 i = 0; i < n; i++) {
    i8 v = vsat_lval(s, ps[i]);
    if (v == 1 || (p != VSAT_UNDEF && ps[i] == (p ^ 1u))) {
      return 1;
    }
    if (v != 0 && ps[i] != p) {
      ps[j++] = p = ps[i];
    }
  }
  if (j == 0u) {
    s->ok = 0u;
    return 0;
  }
  if (j == 1u) {
    vsat_enqueue(s, ps[0], VSAT_UNDEF);
    s->ok = (vsat_propagate(s) == VSAT_UNDEF) ? 1u : 0u;
    return s->ok;
  }
  u32 cr = vsat_alloc(s, ps, j, 0u);
  if (cr == VSAT_UNDEF) {
    return 0;
  }
  vsat_push(s, &s->clauses, cr);
  vsat_attach(s, cr);
  return 1;
}

// SplittingBranchSelector::updateVarCnt -> ensureVarCount: Vampire vars
// 1..n exist (MinimizingSolver.cpp:27-40, MinisatInterfacing.cpp:32-41).
static void vsat_ensure_vars(Vsat *s, u32 n) {
  if (s->amm && n > s->mvars) {
    u32 nc   = n + 1u;
    u32 from = (s->mvars == 0u) ? 0u : s->mvars + 1u;
    void *p[6] = {
      realloc(s->asgn,      (size_t)nc),
      realloc(s->watcher,   (size_t)nc * sizeof(VsatStack)),
      realloc(s->clidx,     (size_t)nc * sizeof(VsatStack)),
      realloc(s->unscnt,    (size_t)nc * sizeof(u32)),
      realloc(s->mheap,     (size_t)nc * sizeof(u32)),
      realloc(s->mheap_pos, (size_t)nc * sizeof(u32)),
    };
    if (p[0] != NULL) {
      s->asgn = (u8 *)p[0];
    }
    if (p[1] != NULL) {
      s->watcher = (VsatStack *)p[1];
    }
    if (p[2] != NULL) {
      s->clidx = (VsatStack *)p[2];
    }
    if (p[3] != NULL) {
      s->unscnt = (u32 *)p[3];
    }
    if (p[4] != NULL) {
      s->mheap = (u32 *)p[4];
    }
    if (p[5] != NULL) {
      s->mheap_pos = (u32 *)p[5];
    }
    for (u32 k = 0; k < 6u; k++) {
      if (p[k] == NULL) {
        s->oom = 1u;
        return;
      }
    }
    for (u32 v = from; v < nc; v++) {
      s->asgn[v]      = 0u;
      s->unscnt[v]    = 0u;
      s->mheap_pos[v] = 0u;
      memset(&s->watcher[v], 0, sizeof(VsatStack));
      memset(&s->clidx[v], 0, sizeof(VsatStack));
    }
    s->mvars  = n;
    s->mvalid = 0u;
  }
  while (s->nvars < n && !s->oom) {
    vsat_new_var(s);
  }
}

// MiniSat Solver::suggestPolarity seeds the saved sign. Phase saving can
// overwrite it, and unit propagation still takes precedence.
static void vsat_suggest(Vsat *s, u32 lit) {
  if (!s->oom && (lit >> 1u) < s->nvars) {
    s->polarity[lit >> 1u] = (u8)(lit & 1u);
  }
}

static int vsat_i32_cmp(const void *a, const void *b) {
  i32 x = *(const i32 *)a, y = *(const i32 *)b;
  int vx = abs(x), vy = abs(y);
  return (vx != vy) ? (vx > vy) - (vx < vy) : (x > y) - (x < y);
}

// SplittingBranchSelector::addSatClauseToSolver (Vampire 5.1.2,
// Saturation/Splitter.cpp:456-466): the literals sorted by variable, a
// negative one first, with repeats dropped and a tautology discarded
// (SAT/SATClause.cpp:107-153), then
// MinimizingSolver::addClause (SAT/MinimizingSolver.cpp:42-50): MiniSat
// gets the clause and the minimizer queues it.  The vars must exist.
static void vsat_add_clause(Vsat *s, const i32 *lits, u32 n) {
  i32 *cl = (i32 *)malloc(((size_t)n + 1u) * sizeof(i32));
  if (cl == NULL) {
    s->oom = 1u;
    return;
  }
  memcpy(cl, lits, (size_t)n * sizeof(i32));
  qsort(cl, n, sizeof(i32), vsat_i32_cmp);
  u32 m = 0u;
  for (u32 i = 0; i < n; i++) {
    if (m > 0u && abs(cl[m - 1u]) == abs(cl[i])) {
      if (cl[m - 1u] != cl[i]) {
        free(cl);
        return;
      }
      continue;
    }
    cl[m++] = cl[i];
  }
  u32 top = 0u;
  for (u32 i = 0; i < m; i++) {
    top = ((u32)abs(cl[i]) > top) ? (u32)abs(cl[i]) : top;
  }
  if (top > s->nvars) {
    vsat_ensure_vars(s, top);
  }
  s->mvalid = 0u;
  s->scratch.n = 0u;
  for (u32 i = 0; i < m; i++) {
    vsat_push(s, &s->scratch, 2u * ((u32)abs(cl[i]) - 1u) + (cl[i] < 0 ? 1u : 0u));
  }
  if (s->oom) {
    free(cl);
    return;
  }
  vsat_add_minisat(s, s->scratch.a, m);
  if (!s->amm || m == 0u) {
    free(cl);
    return;
  }
  if (s->n_scl >= s->scl_cap) {
    u32 nc = (s->scl_cap == 0u) ? 64u : 2u * s->scl_cap;
    void *p0 = realloc(s->scl,     (size_t)nc * sizeof(i32 *));
    if (p0 != NULL) {
      s->scl = (i32 **)p0;
    }
    void *p1 = realloc(s->scl_n,   (size_t)nc * sizeof(u32));
    if (p1 != NULL) {
      s->scl_n = (u32 *)p1;
    }
    void *p2 = realloc(s->scl_sat, (size_t)nc);
    if (p2 != NULL) {
      s->scl_sat = (u8 *)p2;
    }
    if (p0 == NULL || p1 == NULL || p2 == NULL) {
      s->oom = 1u;
      free(cl);
      return;
    }
    s->scl_cap = nc;
  }
  s->scl[s->n_scl]     = cl;
  s->scl_n[s->n_scl]   = m;
  s->scl_sat[s->n_scl] = 0u;
  vsat_push(s, &s->unprocessed, s->n_scl);
  s->n_scl++;
}
