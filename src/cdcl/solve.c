// cdcl_solve: the CDCL search under assumptions (types in src/cdcl/_.c).
// 1 satisfiable (the assignment in s->model), 0 unsatisfiable under the
// assumptions (s->ok turns 0 when it is unsatisfiable without them), -1
// unknown: the poll callback stopped it, the conflict budget ran out, or
// memory did.
//
// A solve starts as MiniSat's does. Past CDCL_FIRST_CONFLICTS it goes on as
// Kissat's does (search.c, mode.c, reduce.c, rephase.c), vivifying clauses
// (vivify.c) now and then: a focused mode, which
// decides the variable bumped last and restarts whenever the recent learnt
// clauses are worse than the average, and a stable one, which decides by
// VSIDS, restarts seldom and heads for the longest trail met without a
// conflict; each gets about the same work. Its limits are Kissat's too.

#define CDCL_CHRONO_LEVELS   100u
#define CDCL_MODE_CONFLICTS  1000.0   // of the first focused mode
#define CDCL_REDUCE          1000.0
#define CDCL_REPHASE         1000.0
#define CDCL_PROBE           100.0
#define CDCL_RELUCTANT       1024u
#define CDCL_RELUCTANT_MAX   (1u << 20)
#define CDCL_MARGIN          1.10     // of the recent LBDs over the average, to restart
#define CDCL_REASON_RATE     10.0     // decisions to a conflict: more, and reasons are not bumped
#define CDCL_REASON_GROWTH   10u

#define CDCL_SEEN 1u                  // in seen[]: of the learnt clause, or implied by it
#define CDCL_ANA  2u                  // in ana[]

static int cdcl_push_scratch(CdclLit **a, u32 *n, u32 *cap, CdclLit l) {
  if (!cdcl_grow((void **)a, cap, (u64)*n + 1u, sizeof(CdclLit))) {
    return 0;
  }
  (*a)[(*n)++] = l;
  return 1;
}

// The reason of v's value, v's literal at position 0.
fn u32 cdcl_reason(Cdcl *s, u32 v) {
  u32 c = s->reason[v];
  if (c != CDCL_NONE) {
    CdclLit *l = cdcl_clits(s, c);
    if (cdcl_var(l[0]) != v) {
      CdclLit t = l[0];
      l[0] = l[1];
      l[1] = t;
    }
  }
  return c;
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
    u32 c = cdcl_reason(s, cdcl_var(q0));
    if (s->log != NULL) {
      cdcl_log_use(s, c);
    }
    u32 n = cdcl_csize(s, c);
    CdclLit *l = cdcl_clits(s, c);
    for (u32 i = 1; i < n; i++) {
      u32 v = cdcl_var(l[i]);
      if ((s->seen[v] & CDCL_SEEN) || s->level[v] == 0u) {
        continue;
      }
      if (s->reason[v] != CDCL_NONE && (cdcl_abstract_level(s, v) & abstract) != 0u) {
        s->seen[v] |= CDCL_SEEN;
        if (!cdcl_push_scratch(&s->stack, &s->stack_n, &s->stack_cap, l[i]) ||
            !cdcl_push_scratch(&s->toclear, &s->toclear_n, &s->toclear_cap, l[i])) {
          s->oom = 1;
          return 0;
        }
      } else {
        for (u32 k = top; k < s->toclear_n; k++) {
          s->seen[cdcl_var(s->toclear[k])] &= (u8)~CDCL_SEEN;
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

// The levels of l[0..n), counted up to most.
static u32 cdcl_lbd(Cdcl *s, const CdclLit *l, u32 n, u32 most) {
  u32 d = 0u;
  s->lbd_epoch++;
  for (u32 i = 0; i < n && d < most; i++) {
    u32 lv = s->level[cdcl_var(l[i])];
    if (s->lbd_stamp[lv] != s->lbd_epoch) {
      s->lbd_stamp[lv] = s->lbd_epoch;
      d++;
    }
  }
  return d;
}

// The learnt clause c took part in a conflict: its LBD if that is lower
// now, and its use.
static void cdcl_use_clause(Cdcl *s, u32 c) {
  u32 glue = cdcl_glue(s, c);
  if (glue > 1u) {
    glue = cdcl_lbd(s, cdcl_clits(s, c), cdcl_csize(s, c), glue);
  }
  cdcl_set_glue(s, c, glue, CDCL_USED_MAX);
  s->usage[s->mode == CDCL_FOCUSED][glue < CDCL_USAGE ? glue : CDCL_USAGE - 1u]++;
}

static int cdcl_mark_ana(Cdcl *s, u32 v) {
  if (s->seen[v] & CDCL_ANA) {
    return 1;
  }
  s->seen[v] |= CDCL_ANA;
  return cdcl_push_scratch(&s->ana, &s->ana_n, &s->ana_cap, v);
}

static void cdcl_mean_open(CdclMean *m, double window) {
  *m = (CdclMean){ 0.0, 0.0, 1.0 / window, 1.0 };
}

static void cdcl_mean_add(CdclMean *m, double y) {
  m->biased += m->alpha * (y - m->biased);
  m->exp = (m->exp < 1e-200) ? 0.0 : m->exp * (1.0 - m->alpha);
  m->value = m->biased / (1.0 - m->exp);
}

// Bump the variables in the reasons of the learnt clause as well while
// conflicts take few decisions, unless that makes too many of them (MapleSAT;
// Kissat's analyze.c).
static int cdcl_reason_side(Cdcl *s) {
  if (s->mode == CDCL_FIRST || s->rate[s->mode == CDCL_STABLE].value >= CDCL_REASON_RATE) {
    return 1;
  }
  if (s->delay > 0u) {
    s->delay--;
    return 1;
  }
  u32 n = s->ana_n, most = CDCL_REASON_GROWTH * n;
  for (u32 i = 0; i < s->learnt_n && s->ana_n <= most; i++) {
    u32 c = s->reason[cdcl_var(s->learnt[i])];
    u32 k = (c != CDCL_NONE) ? cdcl_csize(s, c) : 0u;
    for (u32 j = 0; j < k && s->ana_n <= most; j++) {
      u32 v = cdcl_var(cdcl_clits(s, c)[j]);
      if (s->level[v] > 0u && !cdcl_mark_ana(s, v)) {
        return 0;
      }
    }
  }
  if (s->ana_n > most) {
    while (s->ana_n > n) {
      s->seen[s->ana[--s->ana_n]] &= (u8)~CDCL_ANA;
    }
    s->delayed++;
  } else {
    s->delayed /= 2u;
  }
  s->delay = s->delayed;
  return 1;
}

static int cdcl_rank_cmp(const void *a, const void *b) {
  const CdclRank *x = (const CdclRank *)a, *y = (const CdclRank *)b;
  if (x->rank != y->rank) {
    return (x->rank < y->rank) ? -1 : 1;
  }
  return (x->x < y->x) ? -1 : (x->x > y->x);
}

// Bump the variables of the analysis: in the focused mode each goes to the
// front of the list, in their order there.
static int cdcl_bump_ana(Cdcl *s) {
  if (s->mode == CDCL_FOCUSED) {
    if (!cdcl_grow((void **)&s->rank, &s->rank_cap, s->ana_n, sizeof(CdclRank))) {
      return 0;
    }
    for (u32 i = 0; i < s->ana_n; i++) {
      s->rank[i] = (CdclRank){ s->stamp[s->ana[i]], s->ana[i] };
    }
    qsort(s->rank, s->ana_n, sizeof(CdclRank), cdcl_rank_cmp);
  }
  for (u32 i = 0; i < s->ana_n; i++) {
    if (s->mode == CDCL_FOCUSED) {
      cdcl_queue_front(s, s->rank[i].x);
    } else {
      cdcl_bump_var(s, s->ana[i]);
    }
    s->seen[s->ana[i]] &= (u8)~CDCL_ANA;
  }
  s->ana_n = 0u;
  return 1;
}

#include "shrink.c"

// First-UIP analysis of a conflict: the learnt clause in s->learnt
// (asserting literal first, a literal of the backjump level second), its
// backjump level in *bt and its LBD in *lbd.
static int cdcl_analyze(Cdcl *s, u32 confl, u32 *bt, u32 *lbd) {
  s->learnt_n = 0;
  s->toclear_n = 0;
  s->ana_n = 0;
  if (!cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, 0u)) {
    return 0;
  }
  int path = 0;
  CdclLit p = CDCL_NONE;
  u32 index = s->trail_n;
  do {
    if (s->mem[confl] & CDCL_LEARNT) {
      cdcl_use_clause(s, confl);
    }
    if (s->log != NULL) {
      cdcl_log_use(s, confl);
    }
    u32 n = cdcl_csize(s, confl);
    CdclLit *l = cdcl_clits(s, confl);
    for (u32 j = (p == CDCL_NONE) ? 0u : 1u; j < n; j++) {
      CdclLit q = l[j];
      u32 v = cdcl_var(q);
      if ((s->seen[v] & CDCL_SEEN) || s->level[v] == 0u) {
        continue;
      }
      s->seen[v] |= CDCL_SEEN;
      if (!cdcl_mark_ana(s, v)) {
        return 0;
      }
      if (s->level[v] >= s->nlevels) {
        path++;
      } else if (!cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, q)) {
        return 0;
      }
    }
    do {
      index--;
    } while (!(s->seen[cdcl_var(s->trail[index])] & CDCL_SEEN) ||
             (s->chrono && s->level[cdcl_var(s->trail[index])] != s->nlevels));
    p = s->trail[index];
    confl = cdcl_reason(s, cdcl_var(p));
    s->seen[cdcl_var(p)] &= (u8)~CDCL_SEEN;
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
  if (s->mode != CDCL_FIRST && !s->chrono && !cdcl_shrink(s, abstract)) {
    return 0;
  }
  for (u32 k = 0; k < s->toclear_n; k++) {
    s->seen[cdcl_var(s->toclear[k])] &= (u8)~CDCL_SEEN;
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
  *lbd = cdcl_lbd(s, s->learnt, s->learnt_n, s->learnt_n);
  return cdcl_reason_side(s) && cdcl_bump_ana(s);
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

// Of the CDCL_EAGER clauses learnt last, those that the new one in learnt[]
// subsumes go: its first literal is unassigned and the others are false
// (Kissat's learn.c).
#define CDCL_EAGER 4u

static void cdcl_subsume_recent(Cdcl *s) {
  u32 n = s->learnt_n, from = (s->nlrn > CDCL_EAGER) ? s->nlrn - CDCL_EAGER : 0u, m = from;
  for (u32 i = 0; i < n; i++) {
    s->seen[cdcl_var(s->learnt[i])] |= CDCL_SEEN;
  }
  for (u32 k = from; k < s->nlrn; k++) {
    u32 c = s->lrn[k], size = cdcl_csize(s, c), left = n;
    const CdclLit *l = cdcl_clits(s, c);
    for (u32 i = 0; left > 0u && left + i <= size && i < size; i++) {
      left -= l[i] == s->learnt[0] || ((s->seen[cdcl_var(l[i])] & CDCL_SEEN) && s->val[l[i]] == 0);
    }
    if (left == 0u && size > 2u && !cdcl_locked(s, c)) {
      s->mem[c] |= CDCL_DELETED;
      s->mem_wasted += cdcl_words(s, c);
      s->subsumed++;
      continue;
    }
    s->lrn[m++] = c;
  }
  s->nlrn = m;
  for (u32 i = 0; i < n; i++) {
    s->seen[cdcl_var(s->learnt[i])] &= (u8)~CDCL_SEEN;
  }
}

// Move the live clauses to the front of the arena, translate the
// reasons, and rebuild the clause lists and watches, the binary clauses'
// first (each clause keeps its two watched literals).  Gives up quietly (the arena stays as it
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
    if (cdcl_csize(s, c) == 2u) {
      cdcl_attach(s, c);
    }
  }
  for (u32 k = 0; k < nf; k++) {
    if (cdcl_csize(s, fwd_new[k]) > 2u) {
      cdcl_attach(s, fwd_new[k]);
    }
  }
  free(fwd_old);
  free(fwd_new);
}

// The LBDs that half and nine tenths of the uses of learnt clauses in this
// mode reach (Kissat's tiers.c).
static void cdcl_tiers(Cdcl *s) {
  const u64 *use = s->usage[s->mode == CDCL_FOCUSED];
  u64 all = 0u, sum = 0u;
  for (u32 i = 0; i < CDCL_USAGE; i++) {
    all += use[i];
  }
  s->tier1 = 2u;
  s->tier2 = 6u;
  for (u32 i = 0, t1 = 0u; all > 0u && i < CDCL_USAGE; i++) {
    sum += use[i];
    if (!t1 && 2u * sum >= all) {
      s->tier1 = i;
      t1 = 1u;
    }
    if (10u * sum >= 9u * all) {
      s->tier2 = i;
      break;
    }
  }
}

// Delete a part of the learnt clauses, half at first and up to nine tenths
// later, worst first: high LBD, then long. Reasons and binary clauses stay,
// clauses of the first tier while they are used, and of the second when
// they were since the last cleanup but one (Kissat's reduce.c).
static void cdcl_reduce(Cdcl *s) {
  s->reductions++;
  s->reduce_at = s->conflicts + (u64)(CDCL_REDUCE * sqrt((double)s->reductions));
  cdcl_tiers(s);
  if (!cdcl_grow((void **)&s->rank, &s->rank_cap, s->nlrn, sizeof(CdclRank))) {
    return;
  }
  u32 n = 0u;
  for (u32 i = 0; i < s->nlrn; i++) {
    u32 c = s->lrn[i], size = cdcl_csize(s, c), glue = cdcl_glue(s, c), used = cdcl_used(s, c);
    if (size == 2u) {
      continue;
    }
    cdcl_set_glue(s, c, glue, used > 0u ? used - 1u : 0u);
    if (!cdcl_locked(s, c) && !(glue <= s->tier1 && used > 0u) &&
        !(glue <= s->tier2 && used >= CDCL_USED_MAX - 1u)) {
      s->rank[n++] = (CdclRank){ ~(((u64)glue << 32) | size), c };
    }
  }
  if (n > 1u) {
    qsort(s->rank, n, sizeof(CdclRank), cdcl_rank_cmp);
  }
  u32 most = (u32)(n * (0.9 - 0.4 / log10((double)s->reductions + 9.0))), m = 0u;
  for (u32 i = 0; i < most; i++) {
    s->mem[s->rank[i].x] |= CDCL_DELETED;
    s->mem_wasted += cdcl_words(s, s->rank[i].x);
  }
  for (u32 i = 0; i < s->nlrn; i++) {
    if (!(s->mem[s->lrn[i]] & CDCL_DELETED)) {
      s->lrn[m++] = s->lrn[i];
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
      u32      c  = cdcl_reason(s, x);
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

// The newest unassigned variable of the list, CDCL_NONE when none is left.
static u32 cdcl_queue_next(Cdcl *s) {
  u32 v = s->pick;
  while (v != CDCL_NONE && s->assign[v] >= 0) {
    v = s->older[v];
  }
  s->pick = (v != CDCL_NONE) ? v : s->oldest;
  return v;
}

// Reuse an initial decision prefix on a scheduled restart. Keep only
// decisions strictly ahead of the best unassigned candidate, by VSIDS or in
// the focused mode's list.
// An assumption that was implied can occupy an empty level.
#define CDCL_REUSE_LIMIT 4096u

static u32 cdcl_restart_level(Cdcl *s, u32 nassumps) {
  if (s->nlevels <= nassumps) {
    return s->nlevels;
  }
  u32 work = 0u, next = CDCL_NONE;
  if (s->mode == CDCL_FOCUSED) {
    next = cdcl_queue_next(s);
  } else {
    while (s->heap_n && s->assign[s->heap[0]] >= 0) {
      if (work++ == CDCL_REUSE_LIMIT) {
        s->reuse_capped++;
        return nassumps;
      }
      // Same lazy deletion as decision selection. Cancellation reinserts
      // every assigned variable it releases.
      cdcl_heap_pop(s);
    }
    next = s->heap_n ? s->heap[0] : CDCL_NONE;
  }
  if (next == CDCL_NONE) {
    return nassumps;
  }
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
    int ahead = (s->mode == CDCL_FOCUSED) ? s->stamp[v] > s->stamp[next] : s->act[v] > s->act[next];
    if (s->reason[v] != CDCL_NONE || s->level[v] != keep + 1u || !ahead) {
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

// The literal to decide, CDCL_NONE when every variable has a value.
static CdclLit cdcl_decide(Cdcl *s) {
  u32 v = CDCL_NONE;
  if (s->mode == CDCL_FOCUSED) {
    v = cdcl_queue_next(s);
  } else {
    while (v == CDCL_NONE && s->heap_n > 0u) {
      u32 x = cdcl_heap_pop(s);
      v = (s->assign[x] < 0) ? x : CDCL_NONE;
    }
  }
  if (v == CDCL_NONE) {
    return CDCL_NONE;
  }
  int value = s->phase[v] != 0u;
  if (s->mode == CDCL_STABLE && s->target[v] >= 0) {
    value = s->target[v];
  } else if (s->mode == CDCL_FOCUSED && ((s->switches >> 1) & 5u) == 1u) {
    value = ((s->switches >> 1) & 7u) == 3u;
  }
  return cdcl_lit(v, !value);
}

#include "vivify.c"
#include "walk.c"

// --- the modes --------------------------------------------------------------

// n log(n)^k, the logarithm to base ten and at least 1 (Kissat's kimits.c).
static double cdcl_nlogn(u64 n, u32 k) {
  double f = (double)n;
  for (u32 i = 0; i < k; i++) {
    f *= log10((double)n + 9.0);
  }
  return f;
}

// The values of the first n assignments, which have no conflict among them,
// if no such trail was longer since the target or the best was reset.
static void cdcl_keep_phases(Cdcl *s, u32 n) {
  int target = n > s->target_n, best = n > s->best_n;
  if (s->mode != CDCL_STABLE || (!target && !best)) {
    return;
  }
  for (u32 i = 0; i < n; i++) {
    u32 v = cdcl_var(s->trail[i]);
    s->target[v] = target ? s->assign[v] : s->target[v];
    s->best[v]   = best ? s->assign[v] : s->best[v];
  }
  s->target_n = target ? n : s->target_n;
  s->best_n   = best ? n : s->best_n;
}

static void cdcl_set_mode(Cdcl *s, u8 mode) {
  if (s->mode == CDCL_FOCUSED) {
    for (u32 v = 0; v < s->nvars; v++) {
      cdcl_heap_insert(s, v);
    }
  }
  s->mode    = mode;
  s->decided = s->decisions;
}

// Take turns: a focused mode for a number of conflicts, then a stable one
// for as many ticks.
static void cdcl_switch(Cdcl *s) {
  u64 ticks = s->ticks - s->mode_ticks;
  s->mode_ticks = s->ticks;
  s->switches++;
  if (s->mode == CDCL_FOCUSED) {
    cdcl_set_mode(s, CDCL_STABLE);
    s->mode_at = s->ticks + ticks;
    s->luby_u = s->luby_v = 1u;
    s->restart_at = s->conflicts + CDCL_RELUCTANT;
    return;
  }
  if (s->switches == 1u) {
    cdcl_mean_open(&s->fast, 33.0);
    cdcl_mean_open(&s->slow, 1e5);
    cdcl_mean_open(&s->rate[0], 1e5);
    cdcl_mean_open(&s->rate[1], 1e5);
    s->rephase_at = s->conflicts + (u64)CDCL_REPHASE;
    s->probe_at = (s->probe_at > s->conflicts) ? s->probe_at : s->conflicts + 2500u;
    s->target_n = s->best_n = 0u;
  }
  cdcl_set_mode(s, CDCL_FOCUSED);
  s->mode_at = s->conflicts + (u64)(CDCL_MODE_CONFLICTS * cdcl_nlogn((s->switches + 1u) / 2u, 4u));
  s->restart_at = s->conflicts + 1u;
}

fn int cdcl_switch_due(const Cdcl *s) {
  return (s->mode == CDCL_STABLE) ? s->ticks >= s->mode_at : s->conflicts >= s->mode_at;
}

// Knuth's reluctant doubling, back to its start past CDCL_RELUCTANT_MAX.
static void cdcl_reluctant(Cdcl *s) {
  if ((s->luby_u & (0u - s->luby_u)) == s->luby_v) {
    s->luby_u++;
    s->luby_v = 1u;
  } else {
    s->luby_v *= 2u;
  }
  if (s->luby_v * CDCL_RELUCTANT > CDCL_RELUCTANT_MAX) {
    s->luby_u = s->luby_v = 1u;
  }
  s->restart_at = s->conflicts + s->luby_v * CDCL_RELUCTANT;
}

static int cdcl_restart_due(const Cdcl *s) {
  return s->nlevels > 0u && s->conflicts >= s->restart_at &&
         (s->mode == CDCL_STABLE || s->fast.value >= CDCL_MARGIN * s->slow.value);
}

static void cdcl_restart(Cdcl *s, u32 nassumps) {
  s->restarts++;
  cdcl_keep_phases(s, s->trail_n);
  cdcl_cancel(s, cdcl_restart_level(s, nassumps));
  if (s->mode == CDCL_STABLE) {
    cdcl_reluctant(s);
  } else {
    s->restart_at = s->conflicts + (u64)log10((double)s->restarts + 9.0);
  }
}

// New values to decide by: those of the longest trail, those local search
// makes of the present ones, and in turns the default's opposite and the
// default (Kissat's rephase.c).
static void cdcl_rephase(Cdcl *s) {
  cdcl_keep_phases(s, s->trail_n);
  cdcl_cancel(s, 0u);
  u32 turn = (u32)(s->rephased++ % 6u), kind = turn % 3u;
  if (kind == 1u && !s->chrono) {
    cdcl_walk(s);
  }
  for (u32 v = 0; v < s->nvars; v++) {
    if (kind == 2u) {
      s->phase[v] = turn == 2u;
    } else if (kind == 0u && s->best[v] >= 0) {
      s->phase[v] = (u8)s->best[v];
    }
    s->target[v] = (signed char)s->phase[v];
  }
  s->target_n   = 0u;
  s->best_n     = (kind == 0u) ? 0u : s->best_n;
  s->rephase_at = s->conflicts + (u64)(CDCL_REPHASE * cdcl_nlogn(s->rephased, 3u));
}

// Work on the clauses themselves between two parts of the search. 0 when they
// have no model or memory runs out.
static int cdcl_inprocess(Cdcl *s) {
  cdcl_keep_phases(s, s->trail_n);
  cdcl_cancel(s, 0u);
  u32 confl = cdcl_propagate(s);
  if (confl != CDCL_NONE) {
    cdcl_refuted(s, confl);
  }
  // Kissat's scale for the size of the set, 25 and up.
  double size = log10((double)s->norig + 10.0) - 5.0;
  s->probes++;
  s->probe_at = s->conflicts + (u64)(CDCL_PROBE * (4.5 * size * size + 25.0) * cdcl_nlogn(s->probes, 1u));
  return s->ok && !s->oom && cdcl_vivify(s);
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
  s->switches   = 0u;
  s->mode_ticks = s->ticks;
  s->mode_at    = s->conflicts + s->first;
  s->restart_at = s->conflicts + (u64)(100.0 * cdcl_luby(2.0, restarts));
  u32 conflicts = 0u, decisions = 0u;
  int result = -1;
  for (;;) {
    if (!cdcl_propagate_until(s, work, &confl) || s->oom) {
      break;
    }
    if (confl != CDCL_NONE) {
      s->conflicts++;
      cdcl_keep_phases(s, s->nlevels > 0u ? s->trail_lim[s->nlevels - 1u] : 0u);
      if (s->mode != CDCL_FIRST) {
        cdcl_mean_add(&s->rate[s->mode == CDCL_STABLE], (double)(s->decisions - s->decided));
        s->decided = s->decisions;
      }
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
        if (s->mode == CDCL_FOCUSED) {
          cdcl_mean_add(&s->fast, lbd);
          cdcl_mean_add(&s->slow, lbd);
        }
        if (s->learnt_n == 1u) {
          if (s->log != NULL) {
            s->log->unit[cdcl_var(s->learnt[0])] = cdcl_log_close(s->log);
          }
          cdcl_assign(s, s->learnt[0], CDCL_NONE, 0u);
        } else {
          if (s->mode != CDCL_FIRST) {
            cdcl_subsume_recent(s);
          }
          u32 c = cdcl_alloc(s, s->learnt, s->learnt_n, 1);
          if (c == CDCL_NONE ||
              !cdcl_grow((void **)&s->lrn, &s->lrn_cap, (u64)s->nlrn + 1u, sizeof(u32))) {
            s->oom = 1;
            break;
          }
          cdcl_set_glue(s, c, lbd, CDCL_USED_MAX);
          s->lrn[s->nlrn++] = c;
          if (!cdcl_attach(s, c)) {
            break;
          }
          cdcl_assign(s, s->learnt[0], c, bt);
        }
      }
      if (s->mode != CDCL_FOCUSED) {
        s->var_inc *= 1.0 / 0.95;
      }
      if (conflict_budget > 0u && s->conflicts - conflicts0 >= conflict_budget) {
        break;
      }
      if ((++conflicts & 255u) == 0u && s->poll != NULL && s->poll(s->poll_arg)) {
        break;
      }
      if (s->mode != CDCL_FIRST) {
        continue;
      }
      if (s->conflicts >= s->restart_at) {
        restarts++;
        s->restarts++;
        s->restart_at = s->conflicts + (u64)(100.0 * cdcl_luby(2.0, restarts));
        u32 keep = s->reuse ? cdcl_restart_level(s, nassumps) : 0u;
        cdcl_cancel(s, keep);
      }
      if ((double)s->nlrn - (double)s->trail_n >= s->max_learnts) {
        cdcl_reduce(s);
        s->max_learnts *= 1.1;
      }
      continue;
    }
    if (cdcl_switch_due(s)) {
      cdcl_switch(s);
    }
    if (s->mode != CDCL_FIRST) {
      if (s->conflicts >= s->reduce_at) {
        cdcl_reduce(s);
      }
      if (cdcl_restart_due(s)) {
        cdcl_restart(s, nassumps);
        continue;
      }
      if (s->mode == CDCL_STABLE && s->conflicts >= s->rephase_at) {
        cdcl_rephase(s);
        continue;
      }
      if (!s->chrono && s->conflicts >= s->probe_at) {
        if (!cdcl_inprocess(s)) {
          result = s->oom ? -1 : 0;
          break;
        }
        continue;
      }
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
      next = cdcl_decide(s);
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
  cdcl_set_mode(s, CDCL_FIRST);
  return result;
}
