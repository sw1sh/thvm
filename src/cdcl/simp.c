// cdcl_simp: a clause set preprocessed, then solved. MiniSat's SimpSolver
// (Een and Biere, "Effective Preprocessing in SAT through Variable and
// Clause Elimination", SAT 2005), which Vampire's finite model builder
// solves with: subsumed clauses go, a clause that another one subsumes but
// for one opposite literal loses that literal, and a variable whose
// resolvents are no more than its clauses is replaced by them. Every clause
// made is the resolvent of two others and names them, so a refutation leads
// back to the clauses given (core[]); a model extends over the eliminated
// variables in reverse.

#define CDCL_SIMP_LITS    4000000u    // literals given, at most
#define CDCL_SIMP_GROW    8u          // literals in all, times those given
#define CDCL_SIMP_WIDTH   20u         // literals of a resolvent
#define CDCL_SIMP_SUBSUME 1000u       // literals of a clause tried as subsumed
#define CDCL_SIMP_WORK    400000000ull

typedef struct {
  u64 sig;                     // of its variables
  u32 off, n;
  u32 a, b;                    // the clauses it resolves, CDCL_NONE: given
  u8  dead;
} CdclRec;

typedef struct {
  u32 *d;
  u32  n, cap;
} CdclVec;

typedef struct {
  u32      nvars;
  CdclRec *rec;
  u32      nrec, rec_cap, ngiven;
  CdclLit *lit;
  u32      nlit, lit_cap, max_lit;
  CdclVec *occ;                // by literal: clauses, dead ones among them
  u32     *nocc;               // by literal: the live ones
  u8      *gone;               // by variable: eliminated
  u8      *mark;               // by literal, scratch
  CdclVec  queue;              // clauses to subsume with
  u32      head;
  u32     *heap;               // variables, fewest clause pairs first
  i32     *heap_pos;
  u32      heap_n;
  CdclVec  elim;               // the clauses of the variables eliminated: literals, the variable's first, then their count
  CdclVec  tmp;
  u32      empty;              // the empty clause
  u64      work;
  u8       oom, stopped, built;
  Cdcl    *sat;                // over the variables left
  u32     *var;                // variable -> its number there
  u32     *from;               // clause id there -> clause here
  u32      nfrom, from_cap;
  u64      mem_limit;          // of its clause arena, 0: the solver's own
  int    (*poll)(void *);
  void    *poll_arg;
  signed char *model;          // by variable, after 1
  u8      *core;               // by clause given, after 0; NULL when it was lost
} CdclSimp;

static void cdcl_simp_free(CdclSimp *p) {
  if (p == NULL) {
    return;
  }
  for (u32 i = 0; p->occ != NULL && i < 2u * p->nvars; i++) {
    free(p->occ[i].d);
  }
  free(p->occ); free(p->rec); free(p->lit); free(p->nocc); free(p->gone);
  free(p->mark); free(p->queue.d); free(p->heap); free(p->heap_pos);
  free(p->elim.d); free(p->tmp.d); free(p->var); free(p->from);
  free(p->model); free(p->core);
  cdcl_free(p->sat);
  free(p);
}

static CdclSimp *cdcl_simp_new(u32 nvars) {
  CdclSimp *p = (CdclSimp *)calloc(1, sizeof(CdclSimp));
  if (p == NULL) {
    return NULL;
  }
  size_t nv = (size_t)nvars + 1u;
  p->nvars    = nvars;
  p->empty    = CDCL_NONE;
  p->occ      = (CdclVec *)calloc(2u * nv, sizeof(CdclVec));
  p->nocc     = (u32 *)calloc(2u * nv, sizeof(u32));
  p->mark     = (u8 *)calloc(2u * nv, 1u);
  p->gone     = (u8 *)calloc(nv, 1u);
  p->heap     = (u32 *)malloc(nv * sizeof(u32));
  p->heap_pos = (i32 *)malloc(nv * sizeof(i32));
  if (p->occ == NULL || p->nocc == NULL || p->mark == NULL || p->gone == NULL ||
      p->heap == NULL || p->heap_pos == NULL) {
    cdcl_simp_free(p);
    return NULL;
  }
  for (u32 v = 0; v < nvars; v++) {
    p->heap_pos[v] = -1;
  }
  return p;
}

static int cdcl_vec_push(CdclSimp *p, CdclVec *v, u32 x) {
  if (!cdcl_push_scratch(&v->d, &v->n, &v->cap, x)) {
    p->oom = 1u;
    return 0;
  }
  return 1;
}

// Has the preprocessing run out of its work, or the caller of time?
static int cdcl_simp_late(CdclSimp *p, u32 n) {
  u64 before = p->work >> 18;
  p->work += n;
  if (p->work > CDCL_SIMP_WORK || p->nlit > p->max_lit) {
    return 1;
  }
  if ((p->work >> 18) != before && p->poll != NULL && p->poll(p->poll_arg)) {
    p->stopped = 1u;
  }
  return p->stopped;
}

// --- the variables by cost -------------------------------------------------

fn u64 cdcl_simp_cost(const CdclSimp *p, u32 v) {
  return (u64)p->nocc[2u * v] * p->nocc[2u * v + 1u];
}

static void cdcl_simp_sift(CdclSimp *p, u32 i) {
  u32 v = p->heap[i];
  u64 c = cdcl_simp_cost(p, v);
  while (i > 0u && cdcl_simp_cost(p, p->heap[(i - 1u) / 2u]) > c) {
    p->heap[i] = p->heap[(i - 1u) / 2u];
    p->heap_pos[p->heap[i]] = (i32)i;
    i = (i - 1u) / 2u;
  }
  for (u32 k = 2u * i + 1u; k < p->heap_n; k = 2u * i + 1u) {
    if (k + 1u < p->heap_n && cdcl_simp_cost(p, p->heap[k + 1u]) < cdcl_simp_cost(p, p->heap[k])) {
      k++;
    }
    if (cdcl_simp_cost(p, p->heap[k]) >= c) {
      break;
    }
    p->heap[i] = p->heap[k];
    p->heap_pos[p->heap[i]] = (i32)i;
    i = k;
  }
  p->heap[i] = v;
  p->heap_pos[v] = (i32)i;
}

// Variable v's clauses changed: to its place; a variable that lost one
// (back) is tried again.
static void cdcl_simp_touch(CdclSimp *p, u32 v, int back) {
  if (p->heap_pos[v] < 0) {
    if (!back || p->gone[v]) {
      return;
    }
    p->heap_pos[v] = (i32)p->heap_n;
    p->heap[p->heap_n++] = v;
  }
  cdcl_simp_sift(p, (u32)p->heap_pos[v]);
}

static u32 cdcl_simp_pop(CdclSimp *p) {
  u32 v = p->heap[0];
  p->heap_pos[v] = -1;
  if (--p->heap_n > 0u) {
    p->heap[0] = p->heap[p->heap_n];
    p->heap_pos[p->heap[0]] = 0;
    cdcl_simp_sift(p, 0u);
  }
  return v;
}

// --- clauses ----------------------------------------------------------------

// The clause of tmp, resolved from a and b.
static int cdcl_simp_put(CdclSimp *p, u32 a, u32 b) {
  u32 n = p->tmp.n, r = p->nrec;
  if (!cdcl_grow((void **)&p->rec, &p->rec_cap, (u64)r + 1u, sizeof(CdclRec)) ||
      !cdcl_grow((void **)&p->lit, &p->lit_cap, (u64)p->nlit + n + 1u, sizeof(CdclLit))) {
    p->oom = 1u;
    return 0;
  }
  CdclRec *c = &p->rec[p->nrec++];
  *c = (CdclRec){ 0u, p->nlit, n, a, b, 0u };
  for (u32 i = 0; i < n; i++) {
    CdclLit l = p->tmp.d[i];
    p->lit[p->nlit++] = l;
    c->sig |= 1ull << (cdcl_var(l) & 63u);
    p->nocc[l]++;
    if (!cdcl_vec_push(p, &p->occ[l], r)) {
      return 0;
    }
  }
  for (u32 i = 0; i < n; i++) {
    cdcl_simp_touch(p, cdcl_var(p->tmp.d[i]), 0);
  }
  if (n == 0u) {
    p->empty = r;
  }
  return cdcl_vec_push(p, &p->queue, r);
}

static void cdcl_simp_kill(CdclSimp *p, u32 r) {
  CdclRec *c = &p->rec[r];
  c->dead = 1u;
  for (u32 i = 0; i < c->n; i++) {
    CdclLit l = p->lit[c->off + i];
    p->nocc[l]--;
    cdcl_simp_touch(p, cdcl_var(l), 1);
  }
}

// Give the clause l[0..n); its number is the count of those given before.
// 0 when the set is past CDCL_SIMP_LITS or memory runs out.
static int cdcl_simp_add(CdclSimp *p, const CdclLit *l, u32 n) {
  int taut = 0;
  p->tmp.n = 0u;
  for (u32 i = 0; i < n && !taut; i++) {
    taut = p->mark[l[i] ^ 1u];
    if (!p->mark[l[i]] && !taut) {
      p->mark[l[i]] = 1u;
      if (!cdcl_vec_push(p, &p->tmp, l[i])) {
        return 0;
      }
    }
  }
  for (u32 i = 0; i < p->tmp.n; i++) {
    p->mark[p->tmp.d[i]] = 0u;
  }
  if (p->oom || p->nlit + n > CDCL_SIMP_LITS || !cdcl_simp_put(p, CDCL_NONE, CDCL_NONE)) {
    return 0;
  }
  if (taut) {
    cdcl_simp_kill(p, p->nrec - 1u);
  }
  p->ngiven = p->nrec;
  return 1;
}

// Drop the dead clauses from literal l's list.
static void cdcl_simp_sweep(CdclSimp *p, CdclLit l) {
  CdclVec *o = &p->occ[l];
  u32 k = 0u;
  for (u32 i = 0; i < o->n; i++) {
    if (!p->rec[o->d[i]].dead) {
      o->d[k++] = o->d[i];
    }
  }
  o->n = k;
}

// Every clause r subsumes goes, and every one it subsumes but for one
// opposite literal loses it. 0 when the empty clause came out, or no time
// is left.
static int cdcl_simp_subsume(CdclSimp *p, u32 r) {
  u32 n = p->rec[r].n;
  u64 sig = p->rec[r].sig;
  u32 best = 0u, bocc = 0xFFFFFFFFu;
  for (u32 i = 0; i < n; i++) {
    CdclLit l = p->lit[p->rec[r].off + i];
    u32 k = p->nocc[l] + p->nocc[l ^ 1u];
    p->mark[l] = 1u;
    if (k < bocc) {
      best = l;
      bocc = k;
    }
  }
  int ok = 1;
  for (u32 side = 0; side < 2u && ok; side++) {
    CdclLit bl = best ^ side;
    cdcl_simp_sweep(p, bl);
    u32 end = p->occ[bl].n;
    for (u32 j = 0; j < end && ok; j++) {
      u32 d = p->occ[bl].d[j];
      const CdclRec *c = &p->rec[d];
      if (d == r || c->dead || c->n < n || c->n > CDCL_SIMP_SUBSUME || (sig & ~c->sig) != 0u) {
        continue;
      }
      u32 same = 0u, flips = 0u;
      CdclLit flip = CDCL_NONE;
      const CdclLit *l = p->lit + c->off;
      for (u32 i = 0; i < c->n; i++) {
        same += p->mark[l[i]];
        if (p->mark[l[i] ^ 1u]) {
          flip = l[i];
          flips++;
        }
      }
      ok = !cdcl_simp_late(p, c->n);
      if (same + flips != n || flips > 1u) {
        continue;
      }
      if (flips == 1u) {
        p->tmp.n = 0u;
        for (u32 i = 0; i < c->n && !p->oom; i++) {
          if (p->lit[c->off + i] != flip) {
            cdcl_vec_push(p, &p->tmp, p->lit[c->off + i]);
          }
        }
        ok = !p->oom && cdcl_simp_put(p, d, r) && p->empty == CDCL_NONE && ok;
      }
      cdcl_simp_kill(p, d);
    }
  }
  for (u32 i = 0; i < n; i++) {
    p->mark[p->lit[p->rec[r].off + i]] = 0u;
  }
  return ok && !p->oom;
}

static int cdcl_simp_queue(CdclSimp *p) {
  while (p->head < p->queue.n) {
    u32 r = p->queue.d[p->head++];
    if (!p->rec[r].dead && !cdcl_simp_subsume(p, r)) {
      return 0;
    }
  }
  p->head = p->queue.n = 0u;
  return 1;
}

// The resolvent of clauses a (its literals marked, but for v's) and b into
// tmp, a's literals first; 0 for a tautology.
static int cdcl_simp_resolve(CdclSimp *p, u32 a, u32 b, u32 v) {
  const CdclRec *x = &p->rec[a], *y = &p->rec[b];
  p->tmp.n = 0u;
  for (u32 i = 0; i < x->n; i++) {
    CdclLit l = p->lit[x->off + i];
    if (cdcl_var(l) != v && !cdcl_vec_push(p, &p->tmp, l)) {
      return 0;
    }
  }
  for (u32 i = 0; i < y->n; i++) {
    CdclLit l = p->lit[y->off + i];
    if (cdcl_var(l) == v || p->mark[l]) {
      continue;
    }
    if (p->mark[l ^ 1u] || !cdcl_vec_push(p, &p->tmp, l)) {
      return 0;
    }
  }
  return 1;
}

static void cdcl_simp_marks(CdclSimp *p, u32 r, u32 v, u8 on) {
  for (u32 i = 0; i < p->rec[r].n; i++) {
    CdclLit l = p->lit[p->rec[r].off + i];
    if (cdcl_var(l) != v) {
      p->mark[l] = on;
    }
  }
}

// The clauses of literal l onto the elimination stack, then ~l alone: the
// value the extension gives the variable unless one of them needs l.
static void cdcl_simp_keep(CdclSimp *p, CdclLit l) {
  const CdclVec *o = &p->occ[l];
  for (u32 j = 0; j < o->n; j++) {
    const CdclRec *c = &p->rec[o->d[j]];
    cdcl_vec_push(p, &p->elim, l);
    for (u32 i = 0; i < c->n; i++) {
      if (p->lit[c->off + i] != l) {
        cdcl_vec_push(p, &p->elim, p->lit[c->off + i]);
      }
    }
    cdcl_vec_push(p, &p->elim, c->n);
  }
  cdcl_vec_push(p, &p->elim, l ^ 1u);
  cdcl_vec_push(p, &p->elim, 1u);
}

// Replace the clauses of v by their resolvents on it when these are not
// more, none wider than CDCL_SIMP_WIDTH. 0 when no time or memory is left.
static int cdcl_simp_drop(CdclSimp *p, u32 v) {
  cdcl_simp_sweep(p, 2u * v);
  cdcl_simp_sweep(p, 2u * v + 1u);
  u32 np = p->occ[2u * v].n, nn = p->occ[2u * v + 1u].n, made = 0u;
  int fits = 1, late = 0;
  for (u32 i = 0; i < np && fits; i++) {
    u32 a = p->occ[2u * v].d[i];
    cdcl_simp_marks(p, a, v, 1u);
    for (u32 j = 0; j < nn && fits; j++) {
      u32 b = p->occ[2u * v + 1u].d[j];
      late |= cdcl_simp_late(p, p->rec[a].n + p->rec[b].n);
      if (cdcl_simp_resolve(p, a, b, v)) {
        fits = ++made <= np + nn && p->tmp.n <= CDCL_SIMP_WIDTH;
      }
      fits &= !late && !p->oom;
    }
    cdcl_simp_marks(p, a, v, 0u);
  }
  if (late || p->oom) {
    return 0;
  }
  if (!fits) {
    return 1;
  }
  cdcl_simp_keep(p, np > nn ? 2u * v + 1u : 2u * v);
  p->gone[v] = 1u;
  for (u32 i = 0; i < np && !p->oom; i++) {
    u32 a = p->occ[2u * v].d[i];
    cdcl_simp_marks(p, a, v, 1u);
    for (u32 j = 0; j < nn && !p->oom; j++) {
      u32 b = p->occ[2u * v + 1u].d[j];
      if (cdcl_simp_resolve(p, a, b, v)) {
        cdcl_simp_put(p, a, b);
      }
    }
    cdcl_simp_marks(p, a, v, 0u);
  }
  for (u32 side = 0; side < 2u; side++) {
    CdclVec *o = &p->occ[2u * v + side];
    for (u32 i = 0; i < o->n; i++) {
      cdcl_simp_kill(p, o->d[i]);
    }
    free(o->d);
    *o = (CdclVec){ NULL, 0u, 0u };
  }
  return !p->oom && p->empty == CDCL_NONE;
}

// The clauses left into a solver over their variables, renumbered.
static int cdcl_simp_build(CdclSimp *p) {
  p->built = 1u;
  p->sat   = cdcl_new();
  p->var   = (u32 *)malloc(((size_t)p->nvars + 1u) * sizeof(u32));
  if (p->sat == NULL || p->var == NULL || !cdcl_log_open(p->sat)) {
    return 0;
  }
  p->sat->poll     = p->poll;
  p->sat->poll_arg = p->poll_arg;
  if (p->mem_limit != 0u) {
    p->sat->mem_limit = p->mem_limit;
  }
  for (u32 v = 0; v < p->nvars; v++) {
    p->var[v] = CDCL_NONE;
    if (p->nocc[2u * v] + p->nocc[2u * v + 1u] > 0u) {
      p->var[v] = cdcl_new_var(p->sat);
    }
  }
  for (u32 r = 0; r < p->nrec && p->sat->ok && !p->sat->oom; r++) {
    const CdclRec *c = &p->rec[r];
    if (c->dead) {
      continue;
    }
    p->tmp.n = 0u;
    for (u32 i = 0; i < c->n; i++) {
      CdclLit l = p->lit[c->off + i];
      cdcl_vec_push(p, &p->tmp, cdcl_lit(p->var[cdcl_var(l)], (int)(l & 1u)));
    }
    if (p->oom || !cdcl_grow((void **)&p->from, &p->from_cap, (u64)p->nfrom + 1u, sizeof(u32))) {
      return 0;
    }
    u32 id = p->sat->log->nid;
    cdcl_add_clause(p->sat, p->tmp.d, p->tmp.n);
    if (p->sat->log->nid > id) {
      p->from[p->nfrom++] = r;
    }
  }
  return !p->sat->oom;
}

// The model of the clauses given, from the solver's.
static int cdcl_simp_model(CdclSimp *p) {
  p->model = (signed char *)calloc((size_t)p->nvars + 1u, 1u);
  if (p->model == NULL) {
    return 0;
  }
  for (u32 v = 0; v < p->nvars; v++) {
    if (p->var[v] != CDCL_NONE) {
      p->model[v] = p->sat->model[p->var[v]] == 1;
    }
  }
  for (u32 end = p->elim.n; end > 0u;) {
    u32 n = p->elim.d[end - 1u];
    const CdclLit *l = p->elim.d + (end - 1u - n);
    int held = 0;
    for (u32 i = 1; i < n && !held; i++) {
      held = p->model[cdcl_var(l[i])] == (signed char)((l[i] & 1u) ^ 1u);
    }
    if (!held) {
      p->model[cdcl_var(l[0])] = (signed char)((l[0] & 1u) ^ 1u);
    }
    end -= n + 1u;
  }
  return 1;
}

// The clauses given that the refutation rests on, from the solver's log or
// the empty clause of the preprocessing.
static void cdcl_simp_core(CdclSimp *p) {
  u8 *used = (u8 *)calloc((size_t)p->nrec + 1u, 1u);
  int ok = used != NULL;
  if (ok && p->empty != CDCL_NONE) {
    used[p->empty] = 1u;
  } else if (ok) {
    u8 *ids = (u8 *)calloc((size_t)p->sat->log->nid + 1u, 1u);
    ok = ids != NULL && cdcl_core(p->sat, ids);
    for (u32 i = 0; ok && i < p->nfrom; i++) {
      used[p->from[i]] = ids[i];
    }
    free(ids);
  }
  for (u32 r = p->nrec; ok && r-- > p->ngiven;) {
    if (used[r]) {
      used[p->rec[r].a] = used[p->rec[r].b] = 1u;
    }
  }
  if (ok) {
    p->core = used;
  } else {
    free(used);
  }
}

// 1 satisfiable (model[]), 0 unsatisfiable (core[]), -1 unknown: the
// conflict budget (0: none), the poll or memory stopped it. A call after an
// unknown goes on with the search.
static int cdcl_simp(CdclSimp *p, u64 conflict_budget) {
  if (!p->built) {
    p->stopped = 0u;
    p->max_lit = CDCL_SIMP_GROW * p->nlit + 1024u;
    for (u32 v = 0; v < p->nvars; v++) {
      if (p->nocc[2u * v] + p->nocc[2u * v + 1u] > 0u) {
        cdcl_simp_touch(p, v, 1);
      }
    }
    int go = cdcl_simp_queue(p);
    while (go && p->heap_n > 0u) {
      go = cdcl_simp_drop(p, cdcl_simp_pop(p)) && cdcl_simp_queue(p);
    }
    if (p->oom || p->stopped) {
      return -1;
    }
    if (p->empty == CDCL_NONE && !cdcl_simp_build(p)) {
      p->oom = 1u;
      return -1;
    }
  }
  int r = (p->empty != CDCL_NONE) ? 0 : (p->sat->nvars == 0u) ? 1 :
          cdcl_solve(p->sat, NULL, 0u, conflict_budget);
  if (r == 0) {
    cdcl_simp_core(p);
  } else if (r == 1 && !cdcl_simp_model(p)) {
    r = -1;
  }
  p->oom |= p->sat != NULL && p->sat->oom;
  return r;
}

// The clauses of s at its root, then the assumptions as units: 0 when they
// are too many.
static int cdcl_simp_load(CdclSimp *p, Cdcl *s, const CdclLit *assumps, u32 nassumps) {
  u64 lits = nassumps;
  for (u32 k = 0; k < s->norig; k++) {
    lits += cdcl_csize(s, s->orig[k]);
  }
  if (lits > CDCL_SIMP_LITS) {
    return 0;
  }
  for (u32 k = 0; k < nassumps; k++) {
    if (!cdcl_simp_add(p, &assumps[k], 1u)) {
      return 0;
    }
  }
  for (u32 k = 0; k < s->norig; k++) {
    const CdclLit *l = cdcl_clits(s, s->orig[k]);
    u32 n = cdcl_csize(s, s->orig[k]);
    int held = 0;
    s->learnt_n = 0u;
    for (u32 i = 0; i < n && !held; i++) {
      int v = cdcl_val(s, l[i]);
      held = v == 1;
      if (v < 0 && !cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, l[i])) {
        return 0;
      }
    }
    if (!held && !cdcl_simp_add(p, s->learnt, s->learnt_n)) {
      return 0;
    }
  }
  return 1;
}

// cdcl_solve, its clauses preprocessed once CDCL_PLAIN conflicts have not
// decided them.
#define CDCL_PLAIN 4096u

static int cdcl_solve_simp(Cdcl *s, const CdclLit *assumps, u32 nassumps, u64 conflict_budget) {
  if (conflict_budget != 0u && conflict_budget <= CDCL_PLAIN) {
    return cdcl_solve(s, assumps, nassumps, conflict_budget);
  }
  u64 conflicts = s->conflicts;
  int r = cdcl_solve(s, assumps, nassumps, CDCL_PLAIN);
  if (r >= 0 || s->oom || s->conflicts - conflicts < CDCL_PLAIN) {
    return r;
  }
  u64 rest = (conflict_budget != 0u) ? conflict_budget - CDCL_PLAIN : 0u;
  signed char *model = NULL;
  CdclSimp *p = cdcl_simp_new(s->nvars);
  int ok = p != NULL && cdcl_simp_load(p, s, assumps, nassumps);
  if (ok) {
    p->poll      = s->poll;
    p->poll_arg  = s->poll_arg;
    p->mem_limit = s->mem_limit;
    r = cdcl_simp(p, rest);
    s->conflicts += (p->sat != NULL) ? p->sat->conflicts : 0u;
    model = (r == 1) ? (signed char *)malloc((size_t)s->nvars + 1u) : NULL;
    ok = !p->oom && (r != 1 || model != NULL);
  }
  if (!ok) {
    cdcl_simp_free(p);
    return cdcl_solve(s, assumps, nassumps, rest);
  }
  if (r == 1) {
    for (u32 v = 0; v < s->nvars; v++) {
      model[v] = (s->assign[v] >= 0) ? s->assign[v] : p->model[v];
    }
    free(s->model);
    s->model = model;
  } else if (r == 0) {
    for (u32 k = 0; k < nassumps; k++) {
      if ((p->core == NULL || p->core[k]) &&
          !cdcl_push_scratch(&s->final, &s->final_n, &s->final_cap, assumps[k])) {
        s->oom = 1;
        r = -1;
      }
    }
    s->ok = s->final_n > 0u || r < 0;
  }
  cdcl_simp_free(p);
  return r;
}
