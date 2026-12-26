// cdcl_vivify: clauses shortened by asserting the negations of their
// literals one after the other, the clause itself left out (Piette, Hamadi
// and Sais, ECAI 2008; Li et al., "Clause vivification by controlled unit
// propagation in CDCL SAT solvers", AIJ 2020; after Kissat's vivify.c). A
// conflict, a literal that comes out true, or literals that come out false
// name the decisions the clause needs. Clauses are tried in an order that
// lets one start from the decisions of the one before.
//
// Included by solve.c. A round costs a tenth of the ticks of the search since
// the last, shared among the learnt clauses by tier and the problem clauses.

#define CDCL_VIVIFY_EFFORT 0.1
#define CDCL_VIVIFY_TICKS  1000000u   // of a round, at least

typedef struct {
  Cdcl    *s;
  u32     *pos;                // by literal: its place by occurrences, most first
  CdclLit *lit;                // the candidate's literals, by place
  u32      lit_cap;
  u32      tried, changed;
} CdclVivify;

static int cdcl_u64_cmp(const void *a, const void *b) {
  u64 x = *(const u64 *)a, y = *(const u64 *)b;
  return (x < y) ? -1 : (x > y);
}

static int cdcl_vivify_order(CdclVivify *w) {
  Cdcl *s = w->s;
  u32 n = 2u * s->nvars;
  u64 *key = (u64 *)calloc((size_t)n + 1u, sizeof(u64));
  w->pos = (u32 *)malloc(((size_t)n + 1u) * sizeof(u32));
  if (key == NULL || w->pos == NULL) {
    free(key);
    return 0;
  }
  for (u64 c = 0; c < s->mem_n; c += cdcl_words(s, (u32)c)) {
    if (s->mem[c] & CDCL_DELETED) {
      continue;
    }
    const CdclLit *l = cdcl_clits(s, (u32)c);
    for (u32 i = 0; i < cdcl_csize(s, (u32)c); i++) {
      key[l[i]]++;
    }
  }
  for (u32 l = 0; l < n; l++) {
    u64 seen = (key[l] < 0x7FFFFFFFu) ? key[l] : 0x7FFFFFFFu;
    key[l] = ((0x7FFFFFFFu - seen) << 32) | l;
  }
  qsort(key, n, sizeof(u64), cdcl_u64_cmp);
  for (u32 i = 0; i < n; i++) {
    w->pos[(u32)key[i]] = i;
  }
  free(key);
  return 1;
}

static void cdcl_vivify_sort(const CdclVivify *w, CdclLit *l, u32 n) {
  for (u32 gap = n / 2u; gap > 0u; gap /= 2u) {
    for (u32 i = gap; i < n; i++) {
      CdclLit x = l[i];
      u32 j = i;
      for (; j >= gap && w->pos[l[j - gap]] > w->pos[x]; j -= gap) {
        l[j] = l[j - gap];
      }
      l[j] = x;
    }
  }
}

// The candidates of a tier (0: the problem clauses), those left over from
// the last round first, each part by its two first literals' places. Clauses
// true at the root go.
static CdclRank *cdcl_vivify_schedule(CdclVivify *w, u32 tier, u32 *count) {
  Cdcl *s = w->s;
  CdclRank *todo = NULL;
  u32 n = 0u, cap = 0u, left = 0u;
  int ok = 1;
  for (u64 at = 0; ok && at < s->mem_n; at += cdcl_words(s, (u32)at)) {
    u32 c = (u32)at, hdr = s->mem[c], size = hdr & CDCL_SIZE, glue = cdcl_glue(s, c);
    u32 mine = !(hdr & CDCL_LEARNT) ? 0u : glue <= s->tier1 ? 1u : glue <= s->tier2 ? 2u : 3u;
    if ((hdr & CDCL_DELETED) || size == 2u || mine != tier || cdcl_locked(s, c)) {
      continue;
    }
    u32 first = 0xFFFFFFFFu, second = 0xFFFFFFFFu;
    const CdclLit *l = cdcl_clits(s, c);
    int held = 0;
    for (u32 i = 0; i < size; i++) {
      u32 p = w->pos[l[i]];
      held |= s->val[l[i]] == 1;
      if (s->val[l[i]] < 0 && p < first) {
        second = first;
        first = p;
      } else if (s->val[l[i]] < 0 && p < second) {
        second = p;
      }
    }
    if (held) {
      s->mem[c] |= CDCL_DELETED;
      s->mem_wasted += cdcl_words(s, c);
      continue;
    }
    ok = cdcl_grow((void **)&todo, &cap, (u64)n + 1u, sizeof(CdclRank));
    if (ok) {
      todo[n++] = (CdclRank){ ((u64)first << 32) | second, c };
      left += (hdr & CDCL_LEFT) != 0u;
    }
  }
  if (!ok) {
    free(todo);
    return NULL;
  }
  if (n > 1u) {
    qsort(todo, n, sizeof(CdclRank), cdcl_rank_cmp);
  }
  if (left > 0u && left < n) {
    CdclRank *both = (CdclRank *)malloc(n * sizeof(CdclRank));
    if (both == NULL) {
      free(todo);
      return NULL;
    }
    u32 a = 0u, b = left;
    for (u32 i = 0; i < n; i++) {
      both[(s->mem[todo[i].x] & CDCL_LEFT) ? a++ : b++] = todo[i];
    }
    free(todo);
    todo = both;
  }
  for (u32 i = 0; i < n; i++) {
    s->mem[todo[i].x] |= CDCL_LEFT;
  }
  *count = n;
  return todo;
}

fn int cdcl_vivify_reach(Cdcl *s, u32 v) {
  if ((s->seen[v] & CDCL_SEEN) || s->level[v] == 0u) {
    return 1;
  }
  s->seen[v] |= CDCL_SEEN;
  return cdcl_push_scratch(&s->toclear, &s->toclear_n, &s->toclear_cap, 2u * v);
}

// The negations of the decisions behind the false clause from (but for its
// literal implied, which is true) into learnt[], implied first. *learnt is
// set when a learnt clause took part. 0 when memory runs out.
static int cdcl_vivify_analyze(Cdcl *s, u32 from, CdclLit implied, int *learnt) {
  s->learnt_n = s->toclear_n = 0u;
  int ok = implied == CDCL_NONE ||
           cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, implied);
  u32 done = 0u;
  for (u32 c = from; ok;) {
    const CdclLit *l = cdcl_clits(s, c);
    *learnt |= (s->mem[c] & CDCL_LEARNT) != 0u;
    if (s->log != NULL) {
      cdcl_log_use(s, c);
    }
    for (u32 i = 0; ok && i < cdcl_csize(s, c); i++) {
      ok = s->val[l[i]] == 1 || cdcl_vivify_reach(s, cdcl_var(l[i]));
    }
    c = CDCL_NONE;
    while (ok && c == CDCL_NONE && done < s->toclear_n) {
      u32 v = cdcl_var(s->toclear[done++]);
      c = s->reason[v];
      if (c == CDCL_NONE) {
        ok = cdcl_push_scratch(&s->learnt, &s->learnt_n, &s->learnt_cap, cdcl_lit(v, s->assign[v] == 1));
      }
    }
    if (c == CDCL_NONE) {
      break;
    }
  }
  for (u32 k = 0; k < s->toclear_n; k++) {
    s->seen[cdcl_var(s->toclear[k])] &= (u8)~CDCL_SEEN;
  }
  return ok;
}

// The clause of learnt[] in place of c, from level 0 on. 0 when the clauses
// have no model or memory runs out.
static int cdcl_vivify_replace(Cdcl *s, u32 c) {
  u32 n = s->learnt_n, hdr = s->mem[c], glue = cdcl_glue(s, c), used = cdcl_used(s, c);
  cdcl_cancel(s, 0u);
  if (s->learn != NULL) {
    s->learn(s->learn_arg, s->learnt, n);
  }
  s->mem[c] |= CDCL_DELETED;
  s->mem_wasted += cdcl_words(s, c);
  if (n > 1u) {
    u32 d = cdcl_alloc(s, s->learnt, n, (hdr & CDCL_LEARNT) != 0u);
    if (d == CDCL_NONE || !cdcl_attach(s, d)) {
      return 0;
    }
    cdcl_set_glue(s, d, glue < n - 1u ? glue : n - 1u, used);
    return 1;
  }
  if (s->log != NULL) {
    s->log->unit[cdcl_var(s->learnt[0])] = cdcl_log_close(s->log);
  }
  cdcl_assign(s, s->learnt[0], CDCL_NONE, 0u);
  u32 confl = cdcl_propagate(s);
  if (confl != CDCL_NONE) {
    cdcl_refuted(s, confl);
    return 0;
  }
  return !s->oom;
}

static int cdcl_vivify_clause(CdclVivify *w, u32 c) {
  Cdcl *s = w->s;
  u32 size = cdcl_csize(s, c), n = 0u, k = 0u, confl = CDCL_NONE, fell = 0u;
  if (!cdcl_grow((void **)&w->lit, &w->lit_cap, size, sizeof(CdclLit))) {
    s->oom = 1;
    return 0;
  }
  for (u32 i = 0; i < size; i++) {
    CdclLit l = cdcl_clits(s, c)[i];
    u32 v = cdcl_var(l);
    if (s->assign[v] >= 0 && s->level[v] == 0u) {
      if (s->val[l] == 1) {
        return 1;
      }
      continue;
    }
    if (s->val[l] == 1 && s->reason[v] == c) {
      cdcl_cancel(s, s->level[v] - 1u);
    }
    w->lit[n++] = l;
  }
  w->tried++;
  cdcl_vivify_sort(w, w->lit, n);
  s->ignore = c;
  CdclLit implied = CDCL_NONE;
  for (u32 i = 0; i < n && implied == CDCL_NONE && confl == CDCL_NONE && !s->oom; i++) {
    CdclLit l = w->lit[i];
    if (k < s->nlevels) {
      if (s->trail[s->trail_lim[k]] == (l ^ 1u)) {
        k++;
        continue;
      }
      cdcl_cancel(s, k);
    }
    if (s->val[l] == 1) {
      implied = l;
    } else if (s->val[l] == 0) {
      fell++;
    } else {
      s->trail_lim[s->nlevels++] = s->trail_n;
      cdcl_enqueue(s, l ^ 1u, CDCL_NONE);
      k++;
      confl = cdcl_propagate(s);
    }
  }
  s->ignore = CDCL_NONE;
  if (s->oom || (confl == CDCL_NONE && implied == CDCL_NONE && fell == 0u)) {
    return !s->oom;
  }
  u32 from = (implied != CDCL_NONE) ? cdcl_reason(s, cdcl_var(implied)) : (confl != CDCL_NONE) ? confl : c;
  u32 cited = (s->log != NULL) ? s->log->n : 0u;
  int learnt = 0;
  if (!cdcl_vivify_analyze(s, from, implied, &learnt)) {
    s->oom = 1;
    return 0;
  }
  if (s->learnt_n < n) {
    w->changed++;
    return cdcl_vivify_replace(s, c);
  }
  // Implied by other clauses, whole: a learnt clause may go, a problem clause
  // if only such clauses imply it.
  if (s->log != NULL) {
    cdcl_log_cut(s->log, cited);
  }
  if ((s->mem[c] & CDCL_LEARNT) ? implied != CDCL_NONE : from != c && !learnt) {
    s->mem[c] |= CDCL_DELETED;
    s->mem_wasted += cdcl_words(s, c);
    w->changed++;
  }
  if (confl != CDCL_NONE) {
    cdcl_cancel(s, s->nlevels - 1u);
  }
  return 1;
}

// A round, from level 0 with everything propagated. 0 when the clauses have
// no model (s->ok) or memory runs out.
static int cdcl_vivify(Cdcl *s) {
  static const double share[4] = { 0.3, 0.3, 0.3, 0.1 };
  CdclVivify w = { s, NULL, NULL, 0u, 0u, 0u };
  u64 ticks = s->ticks;
  double budget = CDCL_VIVIFY_EFFORT * (double)(ticks - s->vivify_ticks);
  budget = (budget > CDCL_VIVIFY_TICKS) ? budget : CDCL_VIVIFY_TICKS;
  double end = (double)ticks;
  int ok = 1;
  s->probing = 1u;
  if (cdcl_vivify_order(&w)) {
    for (u32 k = 1u; k <= 4u && ok; k++) {
      u32 tier = k % 4u, n = 0u;
      CdclRank *todo = cdcl_vivify_schedule(&w, tier, &n);
      end += budget * share[tier];
      for (u32 i = 0; i < n && ok && (double)s->ticks < end; i++) {
        u32 c = todo[i].x;
        s->mem[c] &= ~CDCL_LEFT;
        ok = (s->mem[c] & CDCL_DELETED) || cdcl_vivify_clause(&w, c);
        if ((i & 255u) == 255u && s->poll != NULL && s->poll(s->poll_arg)) {
          break;
        }
      }
      free(todo);
      cdcl_cancel(s, 0u);
    }
  }
  free(w.pos);
  free(w.lit);
  s->probing = 0u;
  s->vivify_tried += w.tried;
  s->vivified += w.changed;
  s->ticks = ticks;
  s->vivify_ticks = ticks;
  if (ok) {
    cdcl_rebuild(s);
  }
  return ok;
}
