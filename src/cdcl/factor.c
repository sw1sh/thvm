// cdcl_factor: bounded variable addition (Manthey, Heule and Biere, "Automated
// Reencoding of Boolean Formulas", HVC 2012; Kissat's factor.c). When every
// one of k literals f stands before every one of n clauses' rests R, the k * n
// clauses f | R become k clauses f | x and n clauses R | ~x with a new
// variable x: pairwise exclusions, which make pigeonhole sets hard, turn into
// a chain of small ones. ~x stands for all of the f, so f | x says nothing
// about the clauses given and R | ~x follows from the k clauses with R. As in
// Kissat a new variable is not itself one of the f. Literals are ranked by
// their clauses that could be taken apart, then by number: sets of exclusions
// built alike are then divided alike, without which the new variables of one
// say nothing about those of the next. Included from simp.c.

#define CDCL_FACTOR_WORK  100000000ull // at most, and by the literals there are:
#define CDCL_FACTOR_SHARE 80ull
#define CDCL_FACTOR_LEAST 1000000ull
#define CDCL_FACTOR_WIDTH 5u          // literals of a clause taken apart
#define CDCL_FACTOR_ROUNDS 2u         // of leaving out clauses with a literal of no other

#define CDCL_FACTOR 1u                // in mark[]: one of the f
#define CDCL_REST   2u                // of the rest of the clause at hand
#define CDCL_ONCE   4u                // counted for that clause

typedef struct {
  CdclLit lit;
  u32     from, n;                    // in cl and at
} CdclFactor;

typedef struct {
  u32         old;                    // the literals before the first new one
  CdclFactor *f;
  u32         nf, f_cap;
  CdclVec     cl;                     // by factor: the clauses with it
  CdclVec     at;                     // and which clause of the factor before has the same rest
  CdclVec     taken, once, counted;
  CdclVec     fit;                    // by record: it could be taken apart
  CdclVec     fits;                   // by literal: in how many of those
  CdclVec     count;                  // by literal
  CdclVec     due;                    // by literal: in a clause not tried yet
  CdclRank   *heap;                   // literals, those of most clauses first; old entries stay
  u32         heap_n, heap_cap;
} CdclFactoring;

// Record r counts from now on, or no longer.
static void cdcl_factor_fit(CdclSimp *p, CdclFactoring *q, u32 r, u32 fit) {
  while (q->fit.n <= r && !p->oom) {
    cdcl_vec_push(p, &q->fit, 0u);
  }
  if (p->oom || q->fit.d[r] == fit) {
    return;
  }
  q->fit.d[r] = fit;
  for (u32 k = 0; k < p->rec[r].n; k++) {
    CdclLit l = p->lit[p->rec[r].off + k];
    if (l < q->old) {
      q->fits.d[l] += fit ? 1u : 0xFFFFFFFFu;
    }
  }
}

static void cdcl_factor_push(CdclSimp *p, CdclFactoring *q, CdclLit l) {
  if (q->fits.d[l] < 2u) {
    return;
  }
  if (!cdcl_grow((void **)&q->heap, &q->heap_cap, (u64)q->heap_n + 1u, sizeof(CdclRank))) {
    p->oom = 1u;
    return;
  }
  CdclRank x = { ((u64)q->fits.d[l] << 32) | (0xFFFFFFFFu - l), l };
  u32 i = q->heap_n++;
  for (; i > 0u && q->heap[(i - 1u) / 2u].rank < x.rank; i = (i - 1u) / 2u) {
    q->heap[i] = q->heap[(i - 1u) / 2u];
  }
  q->heap[i] = x;
}

static CdclRank cdcl_factor_pop(CdclFactoring *q) {
  CdclRank top = q->heap[0], x = q->heap[--q->heap_n];
  u32 i = 0u;
  for (u32 k = 1u; k < q->heap_n; k = 2u * i + 1u) {
    k += k + 1u < q->heap_n && q->heap[k + 1u].rank > q->heap[k].rank;
    if (q->heap[k].rank <= x.rank) {
      break;
    }
    q->heap[i] = q->heap[k];
    i = k;
  }
  q->heap[i] = x;
  return top;
}

// A new variable of p's: its number, CDCL_NONE without memory.
static u32 cdcl_factor_fresh(CdclSimp *p) {
  if (!cdcl_simp_room(p, p->nvars + 1u)) {
    return CDCL_NONE;
  }
  return p->nvars++;
}

// The clauses that have another literal in the place of the last factor of
// one of its clauses: counted by that literal, or, when it is want, the
// clauses of want as the next factor.
static void cdcl_factor_scan(CdclSimp *p, CdclFactoring *q, CdclLit want) {
  CdclFactor last = q->f[q->nf - 1u];
  for (u32 i = 0; i < last.n && !p->oom; i++) {
    u32 r = q->cl.d[last.from + i], n = p->rec[r].n, factors = 0u;
    const CdclLit *l = p->lit + p->rec[r].off;
    CdclLit rare = CDCL_NONE;
    for (u32 k = 0; k < n; k++) {
      if (p->mark[l[k]] & CDCL_FACTOR) {
        factors++;
        continue;
      }
      p->mark[l[k]] |= CDCL_REST;
      rare = (rare == CDCL_NONE || p->nocc[l[k]] < p->nocc[rare]) ? l[k] : rare;
    }
    if (factors == 1u) {
      cdcl_simp_sweep(p, rare);
    }
    const CdclVec *o = &p->occ[rare == CDCL_NONE ? 0u : rare];
    for (u32 j = 0; factors == 1u && j < o->n; j++) {
      u32 d = o->d[j], others = 0u;
      if (d == r || p->rec[d].n != n || p->rec[d].gate || !q->fit.d[d]) {
        continue;
      }
      if (cdcl_simp_late(p, n)) {
        break;
      }
      const CdclLit *m = p->lit + p->rec[d].off;
      CdclLit other = CDCL_NONE;
      for (u32 k = 0; k < n && others < 2u; k++) {
        if (!(p->mark[m[k]] & CDCL_REST)) {
          other = m[k];
          others++;
        }
      }
      if (others != 1u || other >= q->old ||
          ((want == CDCL_NONE) ? (p->mark[other] & (CDCL_FACTOR | CDCL_ONCE)) != 0u : other != want)) {
        continue;
      }
      p->rec[d].gate = 1u;
      cdcl_vec_push(p, &q->taken, d);
      if (want != CDCL_NONE) {
        cdcl_vec_push(p, &q->cl, d);
        cdcl_vec_push(p, &q->at, i);
        break;
      }
      p->mark[other] |= CDCL_ONCE;
      cdcl_vec_push(p, &q->once, other);
      if (q->count.d[other]++ == 0u) {
        cdcl_vec_push(p, &q->counted, other);
      }
    }
    for (u32 k = 0; k < n; k++) {
      p->mark[l[k]] &= (u8)~CDCL_REST;
    }
    while (q->once.n > 0u) {
      p->mark[q->once.d[--q->once.n]] &= (u8)~CDCL_ONCE;
    }
  }
  while (q->taken.n > 0u) {
    p->rec[q->taken.d[--q->taken.n]].gate = 0u;
  }
}

static int cdcl_factor_open(CdclSimp *p, CdclFactoring *q, CdclLit l) {
  if (!cdcl_grow((void **)&q->f, &q->f_cap, (u64)q->nf + 1u, sizeof(CdclFactor))) {
    p->oom = 1u;
    return 0;
  }
  q->f[q->nf++] = (CdclFactor){ l, q->cl.n, 0u };
  p->mark[l] |= CDCL_FACTOR;
  return 1;
}

// The literal most clauses of the last factor have in its place, and at least
// two; of several the one in most, then the first.
static CdclLit cdcl_factor_next(CdclSimp *p, CdclFactoring *q) {
  CdclLit best = CDCL_NONE;
  cdcl_factor_scan(p, q, CDCL_NONE);
  for (u32 i = 0; i < q->counted.n; i++) {
    CdclLit l = q->counted.d[i];
    u32 n = q->count.d[l], most = (best == CDCL_NONE) ? 1u : q->count.d[best];
    if (n > most || (n == most && best != CDCL_NONE &&
                     (q->fits.d[l] > q->fits.d[best] || (q->fits.d[l] == q->fits.d[best] && l < best)))) {
      best = l;
    }
  }
  for (u32 i = 0; i < q->counted.n; i++) {
    q->count.d[q->counted.d[i]] = 0u;
  }
  q->counted.n = 0u;
  return best;
}

// The clauses of the first nf factors with the rests the last one has give
// way to those with a new variable.
static void cdcl_factor_apply(CdclSimp *p, CdclFactoring *q, u32 nf) {
  u32 x = cdcl_factor_fresh(p);
  if (x == CDCL_NONE) {
    return;
  }
  u32 first = p->nrec, n = q->f[nf - 1u].n;
  for (u32 i = 0; i < nf && !p->oom; i++) {
    u32 at = cdcl_why_open(p);
    p->tmp.n = 0u;
    cdcl_vec_push(p, &p->tmp, 2u * x);
    cdcl_vec_push(p, &p->tmp, q->f[i].lit);
    cdcl_simp_put(p, at, CDCL_SIMP_MANY);
  }
  for (u32 j = 0; j < n && !p->oom; j++) {
    u32 at = cdcl_why_open(p), row = j;
    const CdclFactor *f = &q->f[nf - 1u];
    const CdclRec *c = &p->rec[q->cl.d[f->from + j]];
    p->tmp.n = 0u;
    cdcl_vec_push(p, &p->tmp, 2u * x + 1u);
    for (u32 k = 0; k < c->n; k++) {
      if (p->lit[c->off + k] != f->lit) {
        cdcl_vec_push(p, &p->tmp, p->lit[c->off + k]);
      }
    }
    for (u32 i = nf; i-- > 0u;) {
      u32 r = q->cl.d[q->f[i].from + row];
      cdcl_vec_push(p, &p->ante, r);
      row = q->at.d[q->f[i].from + row];
      cdcl_factor_fit(p, q, r, 0u);
      cdcl_simp_kill(p, r);
    }
    cdcl_why_close(p, at);
    cdcl_simp_put(p, at, CDCL_SIMP_MANY);
  }
  for (u32 r = first; r < p->nrec && !p->oom; r++) {
    cdcl_factor_fit(p, q, r, 1u);
    for (u32 k = 0; k < p->rec[r].n; k++) {
      CdclLit l = p->lit[p->rec[r].off + k];
      if (l < q->old) {
        q->due.d[l] = 1u;
        cdcl_factor_push(p, q, l);
      }
    }
  }
  p->factored++;
}

static void cdcl_factor_from(CdclSimp *p, CdclFactoring *q, CdclLit l) {
  cdcl_simp_sweep(p, l);
  q->cl.n = q->at.n = 0u;
  if (!cdcl_factor_open(p, q, l)) {
    return;
  }
  for (u32 j = 0; j < p->occ[l].n; j++) {
    if (q->fit.d[p->occ[l].d[j]]) {
      cdcl_vec_push(p, &q->cl, p->occ[l].d[j]);
      cdcl_vec_push(p, &q->at, 0u);
    }
  }
  q->f[0].n = q->cl.n;
  u32 best = 0u;
  u64 gain = 0u;
  while (q->f[q->nf - 1u].n > 1u && !p->oom) {
    CdclLit next = cdcl_factor_next(p, q);
    if (next == CDCL_NONE || p->oom || cdcl_simp_late(p, 1u) || !cdcl_factor_open(p, q, next)) {
      break;
    }
    // The clauses scanned are the last factor's, so next opens after it.
    q->nf--;
    cdcl_factor_scan(p, q, next);
    q->nf++;
    u32 n = q->cl.n - q->f[q->nf - 1u].from;
    q->f[q->nf - 1u].n = n;
    u64 before = (u64)n * q->nf, after = (u64)n + q->nf;
    if (before > after + gain) {
      gain = before - after;
      best = q->nf;
    }
  }
  for (u32 i = 0; i < q->nf; i++) {
    p->mark[q->f[i].lit] = 0u;
  }
  if (best > 0u && !p->oom) {
    cdcl_factor_apply(p, q, best);
  }
  q->nf = 0u;
}

// 0 without memory. The clauses it makes stay out of the queue.
static int cdcl_factor(CdclSimp *p) {
  CdclFactoring q = {0};
  u64 work = p->work, most = CDCL_FACTOR_LEAST + CDCL_FACTOR_SHARE * p->nlit;
  q.old   = 2u * p->nvars;
  p->work = CDCL_SIMP_WORK - (most < CDCL_FACTOR_WORK ? most : CDCL_FACTOR_WORK);
  p->max_lit += p->nlit;
  for (CdclLit l = 0; l < q.old && !p->oom; l++) {
    cdcl_vec_push(p, &q.count, 0u);
    cdcl_vec_push(p, &q.due, 1u);
    cdcl_vec_push(p, &q.fits, 0u);
  }
  for (u32 r = 0; r < p->nrec && !p->oom; r++) {
    cdcl_factor_fit(p, &q, r, !p->rec[r].dead && p->rec[r].n >= 2u && p->rec[r].n <= CDCL_FACTOR_WIDTH);
  }
  for (u32 i = 0; i < CDCL_FACTOR_ROUNDS; i++) {
    for (u32 r = 0; r < p->nrec && !p->oom; r++) {
      const CdclLit *l = p->lit + p->rec[r].off;
      u32 k = 0u;
      while (q.fit.d[r] && k < p->rec[r].n && q.fits.d[l[k]] >= 2u) {
        k++;
      }
      cdcl_factor_fit(p, &q, r, q.fit.d[r] && k == p->rec[r].n);
    }
  }
  for (CdclLit l = 0; l < q.old && !p->oom; l++) {
    cdcl_factor_push(p, &q, l);
  }
  while (q.heap_n > 0u && !p->oom && !cdcl_simp_late(p, 1u)) {
    CdclRank top = cdcl_factor_pop(&q);
    if (!q.due.d[top.x]) {
      continue;
    }
    if (q.fits.d[top.x] < (u32)(top.rank >> 32)) {
      cdcl_factor_push(p, &q, top.x);
      continue;
    }
    q.due.d[top.x] = 0u;
    cdcl_factor_from(p, &q, top.x);
  }
  p->work = work;
  p->head = p->queue.n = 0u;
  free(q.f); free(q.cl.d); free(q.at.d); free(q.taken.d); free(q.once.d);
  free(q.counted.d); free(q.fit.d); free(q.fits.d); free(q.count.d); free(q.due.d); free(q.heap);
  return !p->oom;
}
