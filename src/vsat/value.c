// Vampire var `var`'s value after vsat_solve: 1 true, 0 false, 2 don't
// care.  With the minimizer (amm on) this is
// MinimizingSolver::getAssignment (SAT/MinimizingSolver.cpp): MiniSat's
// model is cut down greedily to a few true literals, the var that
// satisfies the most still unsatisfied clauses first (a
// Lib/DynamicHeap.hpp max-heap on the counts), and a var that satisfies
// no clause it watches is a don't care unless MiniSat fixed it at level
// 0.  The cut persists across solves: a clause stays watched by its var
// until that var's value changes.  Without the minimizer it is
// MinisatInterfacing::getAssignment (SAT/MinisatInterfacing.cpp:135-157).

static int vsat_inner_value(const Vsat *s, u32 var) {
  if (var - 1u < s->model_n) {
    return s->model[var - 1u] ? 1 : 0;
  }
  return 2;
}

static u8 vsat_dontcare(const Vsat *s, u32 var) {
  return s->watcher[var].n == 0u && s->assigns[var - 1u] < 0;
}

// DynamicHeap's isGreater1 under CntComparator: the element at one-based
// index a is greater when it satisfies fewer clauses.
static u8 vsat_mheap_greater(const Vsat *s, u32 a, u32 b) {
  return s->unscnt[s->mheap[b]] > s->unscnt[s->mheap[a]];
}

static void vsat_mheap_swap(Vsat *s, u32 a, u32 b) {
  u32 t = s->mheap[a];
  s->mheap[a] = s->mheap[b];
  s->mheap[b] = t;
  s->mheap_pos[s->mheap[a]] = a;
  s->mheap_pos[s->mheap[b]] = b;
}

static void vsat_mheap_fix_increase(Vsat *s, u32 idx) {
  u32 max_idx = s->mheap_n;
  for (;;) {
    u32 child1 = idx * 2u;
    if (child1 > max_idx) {
      break;
    }
    if (child1 == max_idx) {
      if (vsat_mheap_greater(s, idx, child1)) {
        vsat_mheap_swap(s, idx, child1);
      }
      break;
    }
    u32 child2 = child1 + 1u;
    if (vsat_mheap_greater(s, idx, child1)) {
      if (vsat_mheap_greater(s, child1, child2)) {
        vsat_mheap_swap(s, idx, child2);
        idx = child2;
      } else {
        vsat_mheap_swap(s, idx, child1);
        idx = child1;
      }
    } else if (vsat_mheap_greater(s, idx, child2)) {
      vsat_mheap_swap(s, idx, child2);
      idx = child2;
    } else {
      break;
    }
  }
}

static u32 vsat_mheap_pop(Vsat *s) {
  u32 res  = s->mheap[1];
  u32 back = s->mheap_n;
  s->mheap[1] = s->mheap[back];
  s->mheap_n  = back - 1u;
  s->mheap_pos[res] = 0u;
  if (back != 1u) {
    s->mheap_pos[s->mheap[1]] = 1u;
    vsat_mheap_fix_increase(s, 1u);
  }
  return res;
}

static u8 vsat_try_watch(Vsat *s, u32 cl) {
  for (u32 k = 0; k < s->scl_n[cl]; k++) {
    i32 lit = s->scl[cl][k];
    u32 var = (u32)abs(lit);
    if (s->asgn[var] == (lit > 0) && !vsat_dontcare(s, var)) {
      s->scl_sat[cl] = 1u;
      vsat_push(s, &s->watcher[var], cl);
      return 1u;
    }
  }
  return 0u;
}

static void vsat_put_index(Vsat *s, u32 cl) {
  for (u32 k = 0; k < s->scl_n[cl]; k++) {
    i32 lit = s->scl[cl][k];
    u32 var = (u32)abs(lit);
    if ((lit > 0) == s->asgn[var]) {
      vsat_push(s, &s->clidx[var], cl);
      s->unscnt[var]++;
    }
  }
}

static void vsat_select(Vsat *s, u32 var) {
  VsatStack *sat = &s->clidx[var];
  if (s->watcher[var].n == 0u) {
    vsat_push(s, &s->touched, var);
  }
  while (sat->n > 0u) {
    u32 cl = sat->a[--sat->n];
    if (s->scl_sat[cl]) {
      continue;
    }
    s->scl_sat[cl] = 1u;
    vsat_push(s, &s->watcher[var], cl);
    for (u32 k = 0; k < s->scl_n[cl]; k++) {
      i32 lit = s->scl[cl][k];
      u32 v = (u32)abs(lit);
      if ((lit > 0) == s->asgn[v]) {
        s->unscnt[v]--;
        if (v != var && s->mheap_pos[v] != 0u) {
          vsat_mheap_fix_increase(s, s->mheap_pos[v]);
        }
      }
    }
  }
}

// MinimizingSolver::updateAssignment.  A new clause seldom moves more than
// a few of the vars, so the scans skip eight unmoved ones at a time.
static void vsat_min_update(Vsat *s) {
  u32 nv = s->model_n < s->mvars ? s->model_n : s->mvars;
  for (u32 v = 1; v <= nv; v++) {
    if (v + 7u <= nv && memcmp(s->model + v - 1u, s->asgn + v, 8u) == 0) {
      v += 7u;
      continue;
    }
    u8 now = s->model[v - 1u] != 0;
    if (now != s->asgn[v]) {
      s->asgn[v] = now;
      vsat_push(s, &s->touched, v);
      VsatStack *w = &s->watcher[v];
      for (u32 k = w->n; k > 0u; k--) {
        vsat_push(s, &s->unprocessed, w->a[k - 1u]);
        s->scl_sat[w->a[k - 1u]] = 0u;
      }
      w->n = 0u;
    }
  }
  while (s->unprocessed.n > 0u) {
    u32 cl = s->unprocessed.a[--s->unprocessed.n];
    if (!vsat_try_watch(s, cl)) {
      vsat_put_index(s, cl);
    }
  }
  for (u32 v = 1; v <= s->mvars; v++) {
    const u32 *u = s->unscnt + v;
    if (v + 7u <= s->mvars && (u[0] | u[1] | u[2] | u[3] | u[4] | u[5] | u[6] | u[7]) == 0u) {
      v += 7u;
      continue;
    }
    if (s->unscnt[v] > 0u) {
      s->mheap[++s->mheap_n] = v;
      s->mheap_pos[v] = s->mheap_n;
    }
  }
  for (u32 i = s->mheap_n >> 1; i > 0u; i--) {
    vsat_mheap_fix_increase(s, i);
  }
  while (s->mheap_n > 0u) {
    u32 best = vsat_mheap_pop(s);
    if (s->unscnt[best] > 0u) {
      vsat_select(s, best);
    } else {
      s->clidx[best].n = 0u;
    }
  }
  for (; s->fixed_seen < s->trail_n; s->fixed_seen++) {
    vsat_push(s, &s->touched, (s->trail[s->fixed_seen] >> 1) + 1u);
  }
  s->mvalid = 1u;
}

static int vsat_u32_cmp(const void *a, const void *b) {
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  return (x > y) - (x < y);
}

// Without the minimizer a value is the model's own.
static void vsat_model_changes(Vsat *s) {
  if (!vsat_grow((void **)&s->known, &s->cap_known, s->model_n, sizeof(i8))) {
    s->oom = 1u;
    return;
  }
  for (u32 v = 0u; v < s->model_n; v++) {
    if (v + 8u <= s->n_known && memcmp(s->model + v, s->known + v, 8u) == 0) {
      v += 7u;
      continue;
    }
    if (v >= s->n_known || s->known[v] != s->model[v]) {
      s->known[v] = s->model[v];
      vsat_push(s, &s->touched, v + 1u);
    }
  }
  s->n_known = s->model_n > s->n_known ? s->model_n : s->n_known;
}

// The vars, in increasing order, that hold every one whose value changed
// since the last call; a new var counts as a don't care.  Valid until the
// next solve.
static u32 vsat_changes(Vsat *s, const u32 **vars) {
  if (!s->amm) {
    vsat_model_changes(s);
  } else if (!s->mvalid) {
    vsat_min_update(s);
  }
  u32 n = 0u;
  if (s->touched.n > 1u) {
    qsort(s->touched.a, s->touched.n, sizeof(u32), vsat_u32_cmp);
  }
  for (u32 i = 0u; i < s->touched.n; i++) {
    if (n == 0u || s->touched.a[n - 1u] != s->touched.a[i]) {
      s->touched.a[n++] = s->touched.a[i];
    }
  }
  s->touched.n = 0u;
  *vars = s->touched.a;
  return n;
}

static int vsat_value(Vsat *s, u32 var) {
  if (!s->amm) {
    return vsat_inner_value(s, var);
  }
  if (!s->mvalid) {
    vsat_min_update(s);
  }
  if (vsat_dontcare(s, var)) {
    return 2;
  }
  return s->asgn[var] ? 1 : 0;
}
