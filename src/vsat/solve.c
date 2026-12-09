// MiniSat's search as Vampire 5.0.1 bundles it (Minisat/core/Solver.cc
// and Solver.h) with its default options: var_decay 0.95, clause_decay
// 0.999, conflict clause minimization 2 (deep), full phase saving, Luby
// restarts from 100 conflicts, learnt clause limit a third of the
// problem clauses growing by 1.1 every 100 * 1.5^k conflicts, and
// satisfied clauses removed at level 0.  MinisatInterfacing.cpp:90-111
// solves without assumptions under an unlimited conflict budget.

static void vsat_bump_var(Vsat *s, u32 v) {
  if ((s->activity[v] += s->var_inc) > 1e100) {
    for (u32 i = 0; i < s->nvars; i++) {
      s->activity[i] *= 1e-100;
    }
    s->var_inc *= 1e-100;
  }
  if (s->heap_idx[v] >= 0) {
    vsat_heap_up(s, (u32)s->heap_idx[v]);
  }
}

static void vsat_bump_clause(Vsat *s, VsatClause *c) {
  if ((c->act += s->cla_inc) > 1e20) {
    for (u32 i = 0; i < s->learnts.n; i++) {
      s->ca[s->learnts.a[i]]->act *= 1e-20;
    }
    s->cla_inc *= 1e-20;
  }
}

static void vsat_stk_push(Vsat *s, u32 i, u32 l) {
  if (s->stk_n >= s->stk_cap) {
    u32 nc = (s->stk_cap == 0u) ? 64u : 2u * s->stk_cap;
    void *a = realloc(s->stk_i, (size_t)nc * sizeof(u32));
    if (a != NULL) {
      s->stk_i = (u32 *)a;
    }
    void *b = realloc(s->stk_l, (size_t)nc * sizeof(u32));
    if (b != NULL) {
      s->stk_l = (u32 *)b;
    }
    if (a == NULL || b == NULL) {
      s->oom = 1u;
      return;
    }
    s->stk_cap = nc;
  }
  s->stk_i[s->stk_n] = i;
  s->stk_l[s->stk_n] = l;
  s->stk_n++;
}

// Solver::litRedundant (Solver.cc:409-466).
enum { VSAT_SEEN_UNDEF = 0, VSAT_SEEN_SOURCE = 1, VSAT_SEEN_REMOVABLE = 2, VSAT_SEEN_FAILED = 3 };

static int vsat_lit_redundant(Vsat *s, u32 p) {
  VsatClause *c = s->ca[s->reason[p >> 1]];
  s->stk_n = 0u;
  for (u32 i = 1; ; i++) {
    if (i < c->size) {
      u32 l = c->lit[i];
      u32 v = l >> 1;
      if (s->level[v] == 0u || s->seen[v] == VSAT_SEEN_SOURCE || s->seen[v] == VSAT_SEEN_REMOVABLE) {
        continue;
      }
      if (s->reason[v] == VSAT_UNDEF || s->seen[v] == VSAT_SEEN_FAILED) {
        vsat_stk_push(s, 0u, p);
        for (u32 k = 0; k < s->stk_n; k++) {
          u32 x = s->stk_l[k] >> 1;
          if (s->seen[x] == VSAT_SEEN_UNDEF) {
            s->seen[x] = VSAT_SEEN_FAILED;
            vsat_push(s, &s->toclear, s->stk_l[k]);
          }
        }
        return 0;
      }
      vsat_stk_push(s, i, p);
      i = 0u;
      p = l;
      c = s->ca[s->reason[v]];
    } else {
      if (s->seen[p >> 1] == VSAT_SEEN_UNDEF) {
        s->seen[p >> 1] = VSAT_SEEN_REMOVABLE;
        vsat_push(s, &s->toclear, p);
      }
      if (s->stk_n == 0u) {
        break;
      }
      s->stk_n--;
      i = s->stk_i[s->stk_n];
      p = s->stk_l[s->stk_n];
      c = s->ca[s->reason[p >> 1]];
    }
  }
  return 1;
}

// Solver::analyze (Solver.cc:300-404): the first-UIP learnt clause in
// s->learnt, asserting literal first, a literal of the backtrack level
// second.
static u32 vsat_analyze(Vsat *s, u32 confl) {
  u32 path_c = 0u, p = VSAT_UNDEF;
  i64 index = (i64)s->trail_n - 1;
  s->learnt.n = 0u;
  vsat_push(s, &s->learnt, VSAT_UNDEF);
  do {
    VsatClause *c = s->ca[confl];
    if (c->learnt) {
      vsat_bump_clause(s, c);
    }
    for (u32 j = (p == VSAT_UNDEF) ? 0u : 1u; j < c->size; j++) {
      u32 q = c->lit[j];
      u32 v = q >> 1;
      if (!s->seen[v] && s->level[v] > 0u) {
        vsat_bump_var(s, v);
        s->seen[v] = 1u;
        if (s->level[v] >= s->nlevels) {
          path_c++;
        } else {
          vsat_push(s, &s->learnt, q);
        }
      }
    }
    while (!s->seen[s->trail[index--] >> 1]) {
    }
    p = s->trail[index + 1];
    confl = s->reason[p >> 1];
    s->seen[p >> 1] = 0u;
    path_c--;
  } while (path_c > 0u);
  s->learnt.a[0] = p ^ 1u;
  s->toclear.n = 0u;
  for (u32 i = 0; i < s->learnt.n; i++) {
    vsat_push(s, &s->toclear, s->learnt.a[i]);
  }
  u32 j = 1u;
  for (u32 i = 1; i < s->learnt.n; i++) {
    u32 x = s->learnt.a[i];
    if (s->reason[x >> 1] == VSAT_UNDEF || !vsat_lit_redundant(s, x)) {
      s->learnt.a[j++] = x;
    }
  }
  s->learnt.n = j;
  u32 bt = 0u;
  if (s->learnt.n > 1u) {
    u32 max_i = 1u;
    for (u32 i = 2; i < s->learnt.n; i++) {
      if (s->level[s->learnt.a[i] >> 1] > s->level[s->learnt.a[max_i] >> 1]) {
        max_i = i;
      }
    }
    u32 q = s->learnt.a[max_i];
    s->learnt.a[max_i] = s->learnt.a[1];
    s->learnt.a[1] = q;
    bt = s->level[q >> 1];
  }
  for (u32 i = 0; i < s->toclear.n; i++) {
    s->seen[s->toclear.a[i] >> 1] = 0u;
  }
  return bt;
}

// reduceDB_lt (Solver.cc:609-613): not a strict order, so the result
// depends on Minisat/mtl/Sort.h's algorithm, ported as is.
static int vsat_reduce_lt(const Vsat *s, u32 x, u32 y) {
  const VsatClause *a = s->ca[x], *b = s->ca[y];
  return a->size > 2u && (b->size == 2u || a->act < b->act);
}

static void vsat_sort_learnts(const Vsat *s, u32 *a, u32 n) {
  if (n <= 15u) {
    for (u32 i = 0; i + 1u < n; i++) {
      u32 best = i;
      for (u32 j = i + 1u; j < n; j++) {
        if (vsat_reduce_lt(s, a[j], a[best])) {
          best = j;
        }
      }
      u32 t = a[i];
      a[i] = a[best];
      a[best] = t;
    }
    return;
  }
  u32 pivot = a[n / 2u];
  i64 i = -1, j = (i64)n;
  for (;;) {
    do {
      i++;
    } while (vsat_reduce_lt(s, a[i], pivot));
    do {
      j--;
    } while (vsat_reduce_lt(s, pivot, a[j]));
    if (i >= j) {
      break;
    }
    u32 t = a[i];
    a[i] = a[j];
    a[j] = t;
  }
  vsat_sort_learnts(s, a, (u32)i);
  vsat_sort_learnts(s, a + i, n - (u32)i);
}

// Solver::reduceDB (Solver.cc:614-631).
static void vsat_reduce_db(Vsat *s) {
  double extra_lim = s->cla_inc / (double)s->learnts.n;
  vsat_sort_learnts(s, s->learnts.a, s->learnts.n);
  u32 j = 0u;
  for (u32 i = 0; i < s->learnts.n; i++) {
    u32 cr = s->learnts.a[i];
    VsatClause *c = s->ca[cr];
    if (c->size > 2u && !vsat_locked(s, cr) &&
        (i < s->learnts.n / 2u || (double)c->act < extra_lim)) {
      vsat_remove_clause(s, cr);
    } else {
      s->learnts.a[j++] = cr;
    }
  }
  s->learnts.n = j;
}

// Solver::removeSatisfied (Solver.cc:634-652).
static void vsat_remove_satisfied(Vsat *s, VsatStack *cs) {
  u32 j = 0u;
  for (u32 i = 0; i < cs->n; i++) {
    u32 cr = cs->a[i];
    VsatClause *c = s->ca[cr];
    u8 sat = 0u;
    for (u32 k = 0; k < c->size && !sat; k++) {
      sat = (vsat_lval(s, c->lit[k]) == 1) ? 1u : 0u;
    }
    if (sat) {
      vsat_remove_clause(s, cr);
      continue;
    }
    for (u32 k = 2; k < c->size; k++) {
      if (vsat_lval(s, c->lit[k]) == 0) {
        c->lit[k] = c->lit[c->size - 1u];
        c->size--;
        k--;
      }
    }
    cs->a[j++] = cr;
  }
  cs->n = j;
}

// Solver::simplify (Solver.cc:676-712) without released variables.
static int vsat_simplify(Vsat *s) {
  if (!s->ok || vsat_propagate(s) != VSAT_UNDEF) {
    s->ok = 0u;
    return 0;
  }
  if ((i64)s->trail_n == s->simp_assigns || s->simp_props > 0) {
    return 1;
  }
  vsat_remove_satisfied(s, &s->learnts);
  vsat_remove_satisfied(s, &s->clauses);
  s->qhead = s->trail_n;
  s->scratch.n = 0u;
  for (u32 v = 0; v < s->nvars; v++) {
    if (s->decision[v] && s->assigns[v] < 0) {
      vsat_push(s, &s->scratch, v);
    }
  }
  vsat_heap_build(s, s->scratch.a, s->scratch.n);
  s->simp_assigns = (i64)s->trail_n;
  s->simp_props   = (i64)(s->clauses_literals + s->learnts_literals);
  return 1;
}

static int vsat_within_budget(Vsat *s) {
  if (s->poll != NULL && (++s->polls & 1023u) == 0u && s->poll(s->poll_arg)) {
    s->stopped = 1u;
  }
  return !s->stopped && !s->oom && s->conflicts < s->budget;
}

// Solver::search (Solver.cc:731-816): 1 model, 0 unsatisfiable, -1
// restart or stop.
static int vsat_search(Vsat *s, int nof_conflicts) {
  int conflict_c = 0;
  for (;;) {
    u32 confl = vsat_propagate(s);
    if (confl != VSAT_UNDEF) {
      s->conflicts++;
      conflict_c++;
      if (s->nlevels == 0u) {
        return 0;
      }
      u32 bt = vsat_analyze(s, confl);
      vsat_cancel(s, bt);
      if (s->learnt.n == 1u) {
        vsat_enqueue(s, s->learnt.a[0], VSAT_UNDEF);
      } else {
        u32 cr = vsat_alloc(s, s->learnt.a, s->learnt.n, 1u);
        if (cr == VSAT_UNDEF) {
          return -1;
        }
        vsat_push(s, &s->learnts, cr);
        vsat_attach(s, cr);
        vsat_bump_clause(s, s->ca[cr]);
        vsat_enqueue(s, s->learnt.a[0], cr);
      }
      s->var_inc *= (1 / 0.95);
      s->cla_inc *= (1 / 0.999);
      if (--s->adjust_cnt == 0) {
        s->adjust_confl *= 1.5;
        s->adjust_cnt    = (i32)s->adjust_confl;
        s->max_learnts  *= 1.1;
      }
      if (s->oom) {
        return -1;
      }
    } else {
      if ((nof_conflicts >= 0 && conflict_c >= nof_conflicts) || !vsat_within_budget(s)) {
        vsat_cancel(s, 0u);
        return -1;
      }
      if (s->nlevels == 0u && !vsat_simplify(s)) {
        return 0;
      }
      if ((double)((i64)s->learnts.n - (i64)s->trail_n) >= s->max_learnts) {
        vsat_reduce_db(s);
      }
      s->decisions++;
      u32 next = vsat_pick(s);
      if (next == VSAT_UNDEF) {
        return 1;
      }
      s->trail_lim[s->nlevels++] = s->trail_n;
      vsat_enqueue(s, next, VSAT_UNDEF);
    }
  }
}

static double vsat_luby(double y, int x) {
  int size, seq;
  for (size = 1, seq = 0; size < x + 1; seq++, size = 2 * size + 1) {
  }
  while (size - 1 != x) {
    size = (size - 1) >> 1;
    seq--;
    x = x % size;
  }
  return pow(y, seq);
}

// MinimizingSolver::solveUnderAssumptionsLimited over Solver::solve_
// (Solver.cc:843-886): 1 satisfiable, 0 unsatisfiable, -1 stopped (the
// poll, or memory).
static int vsat_solve(Vsat *s) {
  s->mvalid  = 0u;
  s->model_n = 0u;
  s->stopped = 0u;
  s->budget  = s->conflicts + 0xFFFFFFFFull;
  if (s->oom) {
    return -1;
  }
  if (!s->ok) {
    return 0;
  }
  s->max_learnts  = (double)s->num_clauses * ((double)1 / (double)3);
  s->adjust_confl = 100.0;
  s->adjust_cnt   = 100;
  int status = -1, restarts = 0;
  while (status < 0) {
    double base = vsat_luby(2.0, restarts);
    status = vsat_search(s, (int)(base * 100));
    if (!vsat_within_budget(s)) {
      break;
    }
    restarts++;
  }
  if (status == 1) {
    void *m = realloc(s->model, (size_t)s->nvars + 1u);
    if (m == NULL) {
      s->oom = 1u;
      status = -1;
    } else {
      s->model = (i8 *)m;
      for (u32 v = 0; v < s->nvars; v++) {
        s->model[v] = s->assigns[v];
      }
      s->model_n = s->nvars;
    }
  } else if (status == 0) {
    s->ok = 0u;
  }
  vsat_cancel(s, 0u);
  return status;
}
