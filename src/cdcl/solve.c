// cdcl_solve: the CDCL search under assumptions (types in src/cdcl/_.c).
// 1 satisfiable (the assignment in s->model), 0 unsatisfiable under the
// assumptions (s->ok turns 0 when it is unsatisfiable without them), -1
// unknown: the poll callback stopped it, the conflict budget ran out, or
// memory did.

#define CDCL_CHRONO_LEVELS 100u

static int cdcl_push_scratch(CdclLit **a, u32 *n, u32 *cap, CdclLit l) {
  if (!cdcl_grow((void **)a, cap, (u64)*n + 1u, sizeof(CdclLit))) {
    return 0;
  }
  (*a)[(*n)++] = l;
  return 1;
}

fn u32 cdcl_abstract_level(const Cdcl *s, u32 v) {
  return 1u << (s->level[v] & 31u);
}

// Is p implied by the other literals of the learnt clause (marked seen)?
// MiniSat's litRedundant over an explicit stack.
static int cdcl_redundant(Cdcl *s, CdclLit p, u32 abstract) {
  s->stack_n = 0;
  if (!cdcl_push_scratch(&s->stack, &s->stack_n, &s->stack_cap, p)) {
    s->oom = 1;
    return 0;
  }
  u32 top = s->toclear_n;
  u32 cited = (s->log != NULL) ? s->log->n : 0u;
  while (s->stack_n > 0u) {
    CdclLit q0 = s->stack[--s->stack_n];
    u32 c = s->reason[cdcl_var(q0)];
    if (s->log != NULL) {
      cdcl_log_use(s, c);
    }
    u32 n = cdcl_csize(s, c);
    CdclLit *l = cdcl_clits(s, c);
    for (u32 i = 1; i < n; i++) {
      u32 v = cdcl_var(l[i]);
      if (s->seen[v] || s->level[v] == 0u) {
        continue;
      }
      if (s->reason[v] != CDCL_NONE && (cdcl_abstract_level(s, v) & abstract) != 0u) {
        s->seen[v] = 1u;
        if (!cdcl_push_scratch(&s->stack, &s->stack_n, &s->stack_cap, l[i]) ||
            !cdcl_push_scratch(&s->toclear, &s->toclear_n, &s->toclear_cap, l[i])) {
          s->oom = 1;
          return 0;
        }
      } else {
        for (u32 k = top; k < s->toclear_n; k++) {
          s->seen[cdcl_var(s->toclear[k])] = 0u;
        }
        s->toclear_n = top;
        if (s->log != NULL) {
          cdcl_log_cut(s->log, cited);
        }
        return 0;
      }
    }
  }
  return 1;
}

// First-UIP analysis of a conflict: the learnt clause in s->learnt
// (asserting literal first, a literal of the backjump level second), its
// backjump level in *bt and its LBD in *lbd.
static int cdcl_analyze(Cdcl *s, u32 confl, u32 *bt, u32 *lbd) {
  s->learnt_n = 0;
  s->toclear_n = 0;
  if (!cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, 0u)) {
    return 0;
  }
  int path = 0;
  CdclLit p = CDCL_NONE;
  u32 index = s->trail_n;
  do {
    if (s->mem[confl] & CDCL_LEARNT) {
      cdcl_bump_clause(s, confl);
    }
    if (s->log != NULL) {
      cdcl_log_use(s, confl);
    }
    u32 n = cdcl_csize(s, confl);
    CdclLit *l = cdcl_clits(s, confl);
    for (u32 j = (p == CDCL_NONE) ? 0u : 1u; j < n; j++) {
      CdclLit q = l[j];
      u32 v = cdcl_var(q);
      if (s->seen[v] || s->level[v] == 0u) {
        continue;
      }
      cdcl_bump_var(s, v);
      s->seen[v] = 1u;
      if (s->level[v] >= s->nlevels) {
        path++;
      } else if (!cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, q)) {
        return 0;
      }
    }
    do {
      index--;
    } while (!s->seen[cdcl_var(s->trail[index])] ||
             (s->chrono && s->level[cdcl_var(s->trail[index])] != s->nlevels));
    p = s->trail[index];
    confl = s->reason[cdcl_var(p)];
    s->seen[cdcl_var(p)] = 0u;
    path--;
  } while (path > 0);
  s->learnt[0] = p ^ 1u;

  for (u32 i = 1; i < s->learnt_n; i++) {
    if (!cdcl_push_scratch(&s->toclear, &s->toclear_n, &s->toclear_cap, s->learnt[i])) {
      return 0;
    }
  }
  u32 abstract = 0u;
  for (u32 i = 1; i < s->learnt_n; i++) {
    abstract |= cdcl_abstract_level(s, cdcl_var(s->learnt[i]));
  }
  u32 m = 1;
  for (u32 i = 1; i < s->learnt_n; i++) {
    CdclLit q = s->learnt[i];
    if (s->reason[cdcl_var(q)] == CDCL_NONE || !cdcl_redundant(s, q, abstract)) {
      s->learnt[m++] = q;
    }
    if (s->oom) {
      return 0;
    }
  }
  s->learnt_n = m;
  for (u32 k = 0; k < s->toclear_n; k++) {
    s->seen[cdcl_var(s->toclear[k])] = 0u;
  }

  *bt = 0u;
  if (s->learnt_n > 1u) {
    u32 mi = 1;
    for (u32 i = 2; i < s->learnt_n; i++) {
      if (s->level[cdcl_var(s->learnt[i])] > s->level[cdcl_var(s->learnt[mi])]) {
        mi = i;
      }
    }
    CdclLit t = s->learnt[1];
    s->learnt[1] = s->learnt[mi];
    s->learnt[mi] = t;
    *bt = s->level[cdcl_var(s->learnt[1])];
  }
  s->lbd_epoch++;
  u32 d = 0;
  for (u32 i = 0; i < s->learnt_n; i++) {
    u32 lv = s->level[cdcl_var(s->learnt[i])];
    if (s->lbd_stamp[lv] != s->lbd_epoch) {
      s->lbd_stamp[lv] = s->lbd_epoch;
      d++;
    }
  }
  *lbd = d;
  return 1;
}

static int cdcl_unwatch(Cdcl *s, CdclLit l, u32 c) {
  CdclWatches *ws = &s->watches[l];
  for (u32 i = 0; i < ws->n; i++) {
    if (ws->w[i].cref == c) {
      ws->w[i] = ws->w[--ws->n];
      return 1;
    }
  }
  return 0;
}

// The highest level among the literals of the conflicting clause c, with
// the two highest-level literals moved to the watched positions; *forced
// is the literal alone at that level, if one is (CaDiCaL's
// find_conflict_level, analyze.cpp).
static u32 cdcl_conflict_level(Cdcl *s, u32 c, CdclLit *forced) {
  u32 n = cdcl_csize(s, c), res = 0u, count = 0u;
  CdclLit *l = cdcl_clits(s, c);
  *forced = CDCL_NONE;
  for (u32 k = 0; k < n; k++) {
    u32 x = s->level[cdcl_var(l[k])];
    if (x > res) {
      res = x;
      *forced = l[k];
      count = 1u;
    } else if (x == res) {
      count++;
    }
  }
  if (count > 1u) {
    *forced = CDCL_NONE;
  }
  for (u32 i = 0; i < 2u; i++) {
    u32 hi = i, hl = s->level[cdcl_var(l[i])];
    for (u32 k = i + 1u; k < n; k++) {
      u32 x = s->level[cdcl_var(l[k])];
      if (x > hl) {
        hi = k;
        hl = x;
      }
    }
    if (hi == i) {
      continue;
    }
    CdclLit old = l[i];
    l[i] = l[hi];
    l[hi] = old;
    if (hi > 1u) {
      cdcl_unwatch(s, old ^ 1u, c);
      if (!cdcl_watch(s, l[i] ^ 1u, c, l[1u - i])) {
        return res;
      }
    }
  }
  return res;
}

fn int cdcl_locked(const Cdcl *s, u32 c) {
  CdclLit l0 = cdcl_clits(s, c)[0];
  return s->reason[cdcl_var(l0)] == c && cdcl_val(s, l0) == 1;
}

// Move the live clauses to the front of the arena, translate the
// reasons, and rebuild the clause lists and watches (each clause keeps
// its two watched literals).  Gives up quietly (the arena stays as it
// was) when the forwarding table cannot be allocated.
static void cdcl_rebuild(Cdcl *s) {
  u32 *fwd_old = NULL, *fwd_new = NULL;
  u32 nf = 0, cap = 0, cap2 = 0;
  u64 to = 0;
  for (u64 from = 0; from < s->mem_n;) {
    u32 hdr = s->mem[from];
    u32 len = cdcl_words(s, (u32)from);
    if (!(hdr & CDCL_DELETED)) {
      if (!cdcl_grow((void **)&fwd_old, &cap, (u64)nf + 1u, sizeof(u32)) ||
          !cdcl_grow((void **)&fwd_new, &cap2, (u64)nf + 1u, sizeof(u32))) {
        free(fwd_old);
        free(fwd_new);
        return;
      }
      fwd_old[nf] = (u32)from;
      fwd_new[nf] = (u32)to;
      nf++;
      to += len;
    }
    from += len;
  }
  for (u32 v = 0; v < s->nvars; v++) {
    u32 r = s->reason[v];
    if (r == CDCL_NONE) {
      continue;
    }
    u32 lo = 0, hi = nf;
    while (lo < hi) {
      u32 mid = (lo + hi) / 2u;
      if (fwd_old[mid] < r) {
        lo = mid + 1u;
      } else {
        hi = mid;
      }
    }
    s->reason[v] = (lo < nf && fwd_old[lo] == r) ? fwd_new[lo] : CDCL_NONE;
  }
  for (u32 k = 0; k < nf; k++) {
    u32 len = cdcl_words(s, fwd_old[k]);
    if (fwd_new[k] != fwd_old[k]) {
      memmove(s->mem + fwd_new[k], s->mem + fwd_old[k], len * sizeof(u32));
    }
  }
  s->mem_n = to;
  s->mem_wasted = 0;
  s->norig = 0;
  s->nlrn = 0;
  for (u32 i = 0; i < 2u * s->nvars; i++) {
    s->watches[i].n = 0;
  }
  for (u32 k = 0; k < nf; k++) {
    u32 c = fwd_new[k];
    if (s->mem[c] & CDCL_LEARNT) {
      s->lrn[s->nlrn++] = c;
    } else {
      s->orig[s->norig++] = c;
    }
    cdcl_attach(s, c);
  }
  free(fwd_old);
  free(fwd_new);
}

static const Cdcl *g_cdcl_sort;

static int cdcl_lrn_cmp(const void *a, const void *b) {
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  u32 lx = g_cdcl_sort->mem[x + 1u], ly = g_cdcl_sort->mem[y + 1u];
  if (lx != ly) {
    return (lx > ly) ? -1 : 1;
  }
  float ax = cdcl_cact(g_cdcl_sort, x), ay = cdcl_cact(g_cdcl_sort, y);
  if (ax != ay) {
    return (ax < ay) ? -1 : 1;
  }
  return (x < y) ? -1 : (x > y);
}

// Delete about half of the learnt clauses: the glue clauses (LBD <= 2)
// and the reasons stay; the rest go worst first (high LBD, low activity).
static void cdcl_reduce(Cdcl *s) {
  g_cdcl_sort = s;
  qsort(s->lrn, s->nlrn, sizeof(u32), cdcl_lrn_cmp);
  u32 target = s->nlrn / 2u, removed = 0, m = 0;
  for (u32 i = 0; i < s->nlrn; i++) {
    u32 c = s->lrn[i];
    if (removed < target && s->mem[c + 1u] > 2u && cdcl_csize(s, c) > 2u && !cdcl_locked(s, c)) {
      s->mem[c] |= CDCL_DELETED;
      s->mem_wasted += cdcl_words(s, c);
      removed++;
    } else {
      s->lrn[m++] = c;
    }
  }
  s->nlrn = m;
  if (s->mem_wasted * 4u > s->mem_n) {
    cdcl_rebuild(s);
  }
}

static double cdcl_luby(double y, u32 x) {
  u32 size = 1, seq = 0;
  while (size < x + 1u) {
    seq++;
    size = 2u * size + 1u;
  }
  while (size - 1u != x) {
    size = (size - 1u) >> 1;
    seq--;
    x = x % size;
  }
  return pow(y, (double)seq);
}

// The assumptions behind the falsified assumption `a` (MiniSat's
// analyzeFinal): `a` and every assumption the implication graph of ~a
// reaches, into final[].  Together they are unsatisfiable with the
// clauses.  0 when memory runs out.
static int cdcl_analyze_final(Cdcl *s, CdclLit a) {
  s->final_n = 0u;
  if (!cdcl_push_scratch(&s->final, &s->final_n, &s->final_cap, a)) {
    return 0;
  }
  if (s->nlevels == 0u) {
    return 1;
  }
  s->seen[cdcl_var(a)] = 1u;
  for (u32 i = s->trail_n; i > s->trail_lim[0]; i--) {
    u32 x = cdcl_var(s->trail[i - 1u]);
    if (!s->seen[x]) {
      continue;
    }
    if (s->reason[x] == CDCL_NONE) {
      if (s->level[x] > 0u &&
          !cdcl_push_scratch(&s->final, &s->final_n, &s->final_cap, s->trail[i - 1u])) {
        s->seen[x] = 0u;
        return 0;
      }
    } else {
      u32      c  = s->reason[x];
      u32      n  = cdcl_csize(s, c);
      CdclLit *ls = cdcl_clits(s, c);
      for (u32 k = 1; k < n; k++) {
        if (s->level[cdcl_var(ls[k])] > 0u) {
          s->seen[cdcl_var(ls[k])] = 1u;
        }
      }
    }
    s->seen[x] = 0u;
  }
  s->seen[cdcl_var(a)] = 0u;
  return 1;
}

// Reuse an initial decision prefix on a scheduled restart. Keep only
// decisions strictly ahead of the best unassigned VSIDS candidate.
// An assumption that was implied can occupy an empty level.
#define CDCL_REUSE_LIMIT 4096u

static u32 cdcl_restart_level(Cdcl *s, u32 nassumps) {
  if (s->nlevels <= nassumps) {
    return s->nlevels;
  }
  u32 work = 0u;
  while (s->heap_n && s->assign[s->heap[0]] >= 0) {
    if (work++ == CDCL_REUSE_LIMIT) {
      s->reuse_capped++;
      return nassumps;
    }
    // Same lazy deletion as decision selection. Cancellation reinserts
    // every assigned variable it releases.
    cdcl_heap_pop(s);
  }
  if (!s->heap_n) {
    return nassumps;
  }
  double next = s->act[s->heap[0]];
  u32 keep = nassumps;
  while (keep < s->nlevels) {
    if (work++ == CDCL_REUSE_LIMIT) {
      s->reuse_capped++;
      break;
    }
    u32 pos = s->trail_lim[keep];
    if (pos >= s->trail_n) {
      break;
    }
    u32 v = cdcl_var(s->trail[pos]);
    if (s->reason[v] != CDCL_NONE || s->level[v] != keep + 1u || s->act[v] <= next) {
      break;
    }
    keep++;
  }
  if (keep > nassumps) {
    s->reuse_hits++;
    s->reuse_levels += keep - nassumps;
  }
  return keep;
}

// 1 satisfiable (model[] holds the model), 0 unsatisfiable (final[]
// holds the failed assumptions, none when the clauses alone are
// unsatisfiable), -1 unknown: the conflict budget (0 = none) or the
// poll stopped the search, or memory ran out.
static int cdcl_solve(Cdcl *s, const CdclLit *assumps, u32 nassumps, u64 conflict_budget) {
  s->final_n = 0u;
  if (!s->ok || s->oom) {
    return s->oom ? -1 : 0;
  }
  cdcl_cancel(s, 0u);
  u64 visits = 0u;
  u64 *work = s->poll != NULL ? &visits : NULL;
  u32 confl;
  if (!cdcl_propagate_until(s, work, &confl) || s->oom) {
    return -1;
  }
  if (confl != CDCL_NONE) {
    cdcl_refuted(s, confl);
    return 0;
  }
  if (s->max_learnts < s->norig / 3.0) {
    s->max_learnts = s->norig / 3.0;
  }
  u32 restarts = 0;
  u64 conflicts0 = s->conflicts;
  u64 restart_at = s->conflicts + (u64)(100.0 * cdcl_luby(2.0, restarts));
  u32 conflicts = 0u, decisions = 0u;
  int result = -1;
  for (;;) {
    if (!cdcl_propagate_until(s, work, &confl) || s->oom) {
      break;
    }
    if (confl != CDCL_NONE) {
      s->conflicts++;
      CdclLit forced = CDCL_NONE;
      u32 clevel = s->chrono ? cdcl_conflict_level(s, confl, &forced) : s->nlevels;
      if (s->oom) {
        break;
      }
      if (clevel == 0u) {
        cdcl_refuted(s, confl);
        result = 0;
        break;
      }
      if (forced != CDCL_NONE) {
        // One literal at the conflict's level: the clause implies it one
        // level down, with no analysis.
        cdcl_cancel(s, clevel - 1u);
        cdcl_assign(s, forced, confl, cdcl_implied_level(s, confl));
      } else {
        u32 bt = 0, lbd = 0;
        cdcl_cancel(s, clevel);
        if (!cdcl_analyze(s, confl, &bt, &lbd)) {
          s->oom = 1;
          break;
        }
        // Chronological backtracking (Nadel and Ryvchin, SAT 2018): a jump
        // over more than CDCL_CHRONO_LEVELS levels above the assumptions
        // undoes one level only, the asserting literal taking level bt.
        u32 to = bt;
        if (s->chrono && bt >= nassumps && s->nlevels - bt > CDCL_CHRONO_LEVELS) {
          to = s->nlevels - 1u;
          s->chronos++;
        }
        cdcl_cancel(s, to);
        if (s->learn != NULL) {
          s->learn(s->learn_arg, s->learnt, s->learnt_n);
        }
        if (s->learnt_n == 1u) {
          if (s->log != NULL) {
            s->log->unit[cdcl_var(s->learnt[0])] = cdcl_log_close(s->log);
          }
          cdcl_assign(s, s->learnt[0], CDCL_NONE, 0u);
        } else {
          u32 c = cdcl_alloc(s, s->learnt, s->learnt_n, 1);
          if (c == CDCL_NONE ||
              !cdcl_grow((void **)&s->lrn, &s->lrn_cap, (u64)s->nlrn + 1u, sizeof(u32))) {
            s->oom = 1;
            break;
          }
          s->mem[c + 1u] = lbd;
          s->lrn[s->nlrn++] = c;
          if (!cdcl_attach(s, c)) {
            break;
          }
          cdcl_bump_clause(s, c);
          cdcl_assign(s, s->learnt[0], c, bt);
        }
      }
      s->var_inc *= 1.0 / 0.95;
      s->cla_inc *= 1.0 / 0.999;
      if (conflict_budget > 0u && s->conflicts - conflicts0 >= conflict_budget) {
        break;
      }
      if ((++conflicts & 255u) == 0u && s->poll != NULL && s->poll(s->poll_arg)) {
        break;
      }
      if (s->conflicts >= restart_at) {
        restarts++;
        s->restarts++;
        restart_at = s->conflicts + (u64)(100.0 * cdcl_luby(2.0, restarts));
        u32 keep = s->reuse ? cdcl_restart_level(s, nassumps) : 0u;
        cdcl_cancel(s, keep);
      }
      if ((double)s->nlrn - (double)s->trail_n >= s->max_learnts) {
        cdcl_reduce(s);
        s->max_learnts *= 1.1;
      }
      continue;
    }
    CdclLit next = CDCL_NONE;
    while (s->nlevels < nassumps) {
      CdclLit a = assumps[s->nlevels];
      int v = cdcl_val(s, a);
      if (v == 1) {
        s->trail_lim[s->nlevels++] = s->trail_n;
      } else if (v == 0) {
        result = cdcl_analyze_final(s, a) ? 0 : -1;
        if (result < 0) {
          s->oom = 1;
        }
        break;
      } else {
        next = a;
        break;
      }
    }
    if (result == 0) {
      break;
    }
    if (next == CDCL_NONE) {
      while (s->heap_n > 0u) {
        u32 v = cdcl_heap_pop(s);
        if (s->assign[v] < 0) {
          next = cdcl_lit(v, s->phase[v] == 0u);
          break;
        }
      }
      if (next == CDCL_NONE) {
        free(s->model);
        s->model = (signed char *)malloc((size_t)s->nvars + 1u);
        if (s->model == NULL) {
          s->oom = 1;
          break;
        }
        memcpy(s->model, s->assign, s->nvars);
        result = 1;
        break;
      }
      s->decisions++;
      if ((++decisions & 1023u) == 0u && s->poll != NULL && s->poll(s->poll_arg)) {
        break;
      }
    }
    s->trail_lim[s->nlevels++] = s->trail_n;
    cdcl_enqueue(s, next, CDCL_NONE);
  }
  cdcl_cancel(s, 0u);
  return result;
}
