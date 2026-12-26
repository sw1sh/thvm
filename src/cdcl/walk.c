// cdcl_walk: local search for values that leave few problem clauses open
// (ProbSAT, Balint and Schoening, SAT 2012, as in Kissat's walk.c). It
// starts from the values the search would decide, with their consequences
// (its warmup.c), and flips a literal of one open clause after another, the
// likelier the fewer clauses that opens. When fewer clauses are open at some
// point than at the start, those values become the saved ones. Included from
// solve.c; at the root, not under chrono.

#define CDCL_WALK_EFFORT 0.05         // of the search's ticks since the last walk
#define CDCL_WALK_LEAST  1000000u
#define CDCL_WALK_MOST   (1u << 27)   // literals of the clauses walked over
#define CDCL_WALK_BREAKS 64u

typedef struct {
  u32 holds;                          // its true literals
  u32 at;                             // its place among the open ones
} CdclWalkClause;

typedef struct {
  u32            *lits, *end;         // the clauses, by clause the end of its literals
  u32            *in, *in_end;        // by literal: the clauses it is in
  CdclWalkClause *cl;
  u32            *open;
  u32             n, nopen;
  u8             *val;                // by literal
  u8             *best;               // by variable
  u32            *since;              // the variables flipped since best was right
  u32             nsince, most;       // more than most of them: none is kept
  double          score[CDCL_WALK_BREAKS];
  u64             steps;
} CdclWalk;

static void cdcl_walk_free(CdclWalk *w) {
  free(w->lits); free(w->end); free(w->in); free(w->in_end); free(w->cl);
  free(w->open); free(w->val); free(w->best); free(w->since);
}

// Decide every variable, past conflicts, for the values to start from.
static void cdcl_walk_warm(Cdcl *s, CdclWalk *w) {
  u64 ticks = s->ticks, propagations = s->propagations;
  u32 confl;
  s->probing = 1u;
  for (CdclLit l; (l = cdcl_decide(s)) != CDCL_NONE;) {
    s->trail_lim[s->nlevels++] = s->trail_n;
    cdcl_enqueue(s, l, CDCL_NONE);
    cdcl_propagate_until(s, NULL, &confl);
  }
  for (u32 v = 0; v < s->nvars; v++) {
    w->val[2u * v]      = s->assign[v] == 1;
    w->val[2u * v + 1u] = s->assign[v] != 1;
    w->best[v]          = s->assign[v] == 1;
  }
  cdcl_cancel(s, 0u);
  s->probing = 0u;
  s->ticks = ticks;
  s->propagations = propagations;
}

static void cdcl_walk_push(CdclWalk *w, u32 c) {
  w->cl[c].at = w->nopen;
  w->open[w->nopen++] = c;
}

// The literals of clause c without a value at the root, to `to` unless that
// is NULL: their number, 0 when c holds there.
static u32 cdcl_walk_lits(const Cdcl *s, u32 c, u32 *to) {
  u32 n = cdcl_csize(s, c), k = 0u;
  const CdclLit *l = cdcl_clits(s, c);
  for (u32 i = 0; i < n; i++) {
    if (s->val[l[i]] == 1) {
      return 0u;
    }
  }
  for (u32 i = 0; i < n; i++) {
    if (s->val[l[i]] < 0) {
      if (to != NULL) {
        to[k] = l[i];
      }
      k++;
    }
  }
  return k;
}

// The problem clauses open at the root. 0 without any, without memory or
// past CDCL_WALK_MOST.
static int cdcl_walk_load(Cdcl *s, CdclWalk *w) {
  u64 all = 0u;
  for (u32 i = 0; i < s->norig; i++) {
    u32 n = cdcl_walk_lits(s, s->orig[i], NULL);
    all += n;
    w->n += n > 0u;
  }
  if (w->n == 0u || all > CDCL_WALK_MOST) {
    return 0;
  }
  w->lits   = (u32 *)malloc((size_t)all * sizeof(u32));
  w->in     = (u32 *)malloc((size_t)all * sizeof(u32));
  w->in_end = (u32 *)calloc((size_t)s->nvars * 2u + 1u, sizeof(u32));
  w->end    = (u32 *)malloc((size_t)w->n * sizeof(u32));
  w->open   = (u32 *)malloc((size_t)w->n * sizeof(u32));
  w->cl     = (CdclWalkClause *)calloc(w->n, sizeof(CdclWalkClause));
  if (!w->lits || !w->in || !w->in_end || !w->end || !w->open || !w->cl) {
    return 0;
  }
  u32 end = 0u, c = 0u;
  for (u32 i = 0; i < s->norig; i++) {
    u32 n = cdcl_walk_lits(s, s->orig[i], w->lits + end);
    for (u32 k = 0; k < n; k++) {
      w->in_end[w->lits[end++]]++;
    }
    if (n > 0u) {
      w->end[c++] = end;
    }
  }
  // From counts to ends, filled in from behind.
  for (u32 l = 1; l < 2u * s->nvars; l++) {
    w->in_end[l] += w->in_end[l - 1u];
  }
  w->in_end[2u * s->nvars] = end;
  for (u32 j = end; c-- > 0u;) {
    for (u32 from = c > 0u ? w->end[c - 1u] : 0u; j > from; j--) {
      w->in[--w->in_end[w->lits[j - 1u]]] = c;
      w->cl[c].holds += w->val[w->lits[j - 1u]];
    }
  }
  for (c = 0; c < w->n; c++) {
    if (w->cl[c].holds == 0u) {
      cdcl_walk_push(w, c);
    }
  }
  // Now in_end[l] is where l's clauses start, and l + 1's where they end.
  return 1;
}

// The scores by the clauses a flip opens, for clauses of an average size
// (the values are Balint's and Schoening's).
static void cdcl_walk_scores(CdclWalk *w, double size) {
  static const double fit[6][2] = { { 0.0, 2.0 }, { 3.0, 2.5 }, { 4.0, 2.85 },
                                    { 5.0, 3.7 }, { 6.0, 5.1 }, { 7.0, 7.4 } };
  u32 i = 0u;
  while (i < 4u && fit[i + 1u][0] < size) {
    i++;
  }
  double slope = (fit[i + 1u][1] - fit[i][1]) / (fit[i + 1u][0] - fit[i][0]);
  double cb = fit[i][1] + slope * (size - fit[i][0]), x = 1.0;
  for (u32 k = 0; k < CDCL_WALK_BREAKS; k++, x /= cb) {
    w->score[k] = x;
  }
}

static double cdcl_walk_random(u64 *seed) {
  *seed = *seed * 6364136223846793005ull + 1442695040888963407ull;
  return (double)(*seed >> 32) / 4294967296.0;
}

// The literal of the open clause c to make true.
static CdclLit cdcl_walk_pick(CdclWalk *w, u32 c, u64 *seed, double *score) {
  u32 from = c > 0u ? w->end[c - 1u] : 0u, n = w->end[c] - from;
  const CdclLit *l = w->lits + from;
  double sum = 0.0;
  for (u32 i = 0; i < n; i++) {
    u32 a = w->in_end[l[i] ^ 1u], b = w->in_end[(l[i] ^ 1u) + 1u], breaks = 0u;
    for (u32 k = a; k < b; k++) {
      breaks += w->cl[w->in[k]].holds == 1u;
    }
    w->steps += 1u + b - a;
    score[i] = w->score[breaks < CDCL_WALK_BREAKS ? breaks : CDCL_WALK_BREAKS - 1u];
    sum += score[i];
  }
  double at = sum * cdcl_walk_random(seed);
  u32 i = 0u;
  for (sum = score[0]; i + 1u < n && at >= sum; sum += score[i]) {
    i++;
  }
  return l[i];
}

static void cdcl_walk_flip(CdclWalk *w, CdclLit l) {
  w->val[l] = 1u;
  w->val[l ^ 1u] = 0u;
  for (u32 k = w->in_end[l]; k < w->in_end[l + 1u]; k++) {
    CdclWalkClause *c = &w->cl[w->in[k]];
    if (c->holds++ == 0u) {
      u32 last = w->open[--w->nopen];
      w->open[c->at] = last;
      w->cl[last].at = c->at;
    }
  }
  for (u32 k = w->in_end[l ^ 1u]; k < w->in_end[(l ^ 1u) + 1u]; k++) {
    if (--w->cl[w->in[k]].holds == 0u) {
      cdcl_walk_push(w, w->in[k]);
    }
  }
  w->steps += w->in_end[l + 1u] - w->in_end[l] + w->in_end[(l ^ 1u) + 1u] - w->in_end[l ^ 1u];
}

// best follows the values, which are the best so far.
static void cdcl_walk_keep(CdclWalk *w, u32 nvars) {
  for (u32 i = 0; w->nsince <= w->most && i < w->nsince; i++) {
    w->best[w->since[i]] = w->val[2u * w->since[i]];
  }
  for (u32 v = 0; w->nsince > w->most && v < nvars; v++) {
    w->best[v] = w->val[2u * v];
  }
  w->nsince = 0u;
}

static void cdcl_walk(Cdcl *s) {
  CdclWalk w = {0};
  u64 limit = (u64)(CDCL_WALK_EFFORT * (double)(s->ticks - s->walk_at));
  limit = limit > CDCL_WALK_LEAST ? limit : CDCL_WALK_LEAST;
  s->walk_at = s->ticks;
  w.most  = s->nvars / 4u;
  w.val   = (u8 *)malloc(2u * (size_t)s->nvars + 1u);
  w.best  = (u8 *)malloc((size_t)s->nvars + 1u);
  w.since = (u32 *)malloc(((size_t)w.most + 1u) * sizeof(u32));
  double *score = NULL;
  if (w.val != NULL && w.best != NULL && w.since != NULL && s->qhead == s->trail_n) {
    cdcl_walk_warm(s, &w);
    u32 longest = 0u;
    if (cdcl_walk_load(s, &w)) {
      for (u32 c = 0; c < w.n; c++) {
        u32 n = w.end[c] - (c > 0u ? w.end[c - 1u] : 0u);
        longest = (n > longest) ? n : longest;
      }
      score = (double *)malloc((size_t)longest * sizeof(double));
    }
  }
  if (score != NULL) {
    u32 first = w.nopen, least = first;
    u64 seed = ++s->walks;
    cdcl_walk_scores(&w, (double)w.end[w.n - 1u] / w.n);
    for (u64 flips = 0u; least > 0u && w.steps < limit; flips++) {
      if ((flips & 1023u) == 1023u && s->poll != NULL && s->poll(s->poll_arg)) {
        break;
      }
      CdclLit l = cdcl_walk_pick(&w, w.open[flips % w.nopen], &seed, score);
      cdcl_walk_flip(&w, l);
      if (w.nsince < w.most) {
        w.since[w.nsince] = cdcl_var(l);
      }
      w.nsince += w.nsince <= w.most;
      if (w.nopen < least) {
        least = w.nopen;
        cdcl_walk_keep(&w, s->nvars);
      }
    }
    if (least < first) {
      memcpy(s->phase, w.best, s->nvars);
      s->walked++;
    }
  }
  free(score);
  cdcl_walk_free(&w);
}
