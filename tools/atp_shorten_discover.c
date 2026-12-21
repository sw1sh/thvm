// Optional Sheffer search, included by atp_shorten.c. Keep the extra
// equations until a whole alternative derivation can be priced.
static int joint_search(int score);
enum { LAWS = 4096 };
typedef struct {
  Chain c;
  int id, size, serial;
} Law;
static Law pool[LAWS];
static int npool, stage;
static void collect(Chain *c, int id, int old) {
  int size = c->t[0].n + c->t[c->n].n;
  if (size > (stage == 1 ? 24 : 12) || npool >= LAWS) {
    return;
  }
  for (int k = 1; k < old; k++) {
    if (valid(c->t, c->t + c->n, k) || valid(c->t, c->t + c->n, -k)) {
      return;
    }
  }
  for (int k = 0; k < npool; k++) {
    if (pool[k].size > size) {
      continue;
    }
    proof[old] = pool[k].c;
    if (valid(c->t, c->t + c->n, old) || valid(c->t, c->t + c->n, -old)) {
      return;
    }
  }
  pool[npool] = (Law){*c, id, size, npool};
  npool++;
}
static int rank_laws(const void *x, const void *y) {
  const Law *a = x, *b = y;
  return a->size != b->size ? a->size - b->size : a->id != b->id ? a->id - b->id : a->serial - b->serial;
}
static void insert_laws(int limit) {
  qsort(pool, npool, sizeof(Law), rank_laws);
  int n = npool < limit ? npool : limit;
  if (n > MAX - count - 2) {
    n = MAX - count - 2;
  }
  fprintf(stderr, "stage %d add %d of %d\n", stage, n, npool);
  for (int i = count - 1; i >= 2; i--) {
    for (int k = 0; k < n; k++) {
      if (pool[k].id != i) {
        continue;
      }
      memmove(proof + i + 1, proof + i, (count - i) * sizeof(Chain));
      count++;
      proof[i] = pool[k].c;
      snprintf(proof[i].name, 12, "L%u", (unsigned)(800 + count));
      for (int h = i + 1; h < count; h++) {
        Chain *r = proof + h;
        for (int j = 1; j <= r->n; j++) {
          r->rule[j] = shifted(r->rule[j], i);
        }
      }
    }
  }
  npool = 0;
}
static int checks, hits;
static void reconstruct(int h, uint64_t hidden);
static Chain pivot_proof[MAX];
static int pivot_count, selected = -1, vars = -1, noptions, width = 2 * CAP, pivot_cost = MAX * TERMS;
// Charge a shared ancestor once, including the newly inserted pivot.
static void rank_option(int row) {
  Chain *r = proof + row;
  int len = r->t[0].n + r->t[r->n].n;
  if (len > width) {
    return;
  }
  for (int h = 2; h < count; h++) {
    if (h != row) {
      reconstruct(h, 0);
    }
  }
  uint64_t need = UINT64_C(1) << row;
  int cost = 0;
  for (int h = row; h > 1; h--) {
    if (!(need >> h & 1)) {
      continue;
    }
    cost += proof[h].n;
    for (int j = 1; j <= proof[h].n; j++) {
      need |= UINT64_C(1) << abs(proof[h].rule[j]);
    }
  }
  if (len < width || cost < pivot_cost) {
    width = len;
    pivot_cost = cost;
    noptions = 0;
    vars = -1;
  }
  if (cost != pivot_cost) {
    return;
  }
  noptions++;
  Chain *p = proof + lookup("L999");
  unsigned mask = 0;
  for (int j = 0; j <= p->n; j += p->n) {
    for (int s = 0; s < p->t[j].n; s++) {
      mask |= 1u << p->t[j].s[s];
    }
  }
  int n = __builtin_popcount(mask >> 1);
  if (n > vars) {
    vars = n;
    selected = hits;
    pivot_count = count;
    memcpy(pivot_proof, proof, count * sizeof(Chain));
  }
}
// Both endpoint edits must admit the same substitution for the middle law.
static int middle_law(Mining *m, Chain *c, int id) {
  if (c->t[0].n + c->t[2].n > 20) {
    return 0;
  }
  int old = m->old;
  checks++;
  for (int h = id; h < old; h++) {
    Chain *r = m->original + h;
    // An equal-length bridge can expose a middle law used by other targets.
    if (r->n < 3 || r->t[0].n + r->t[r->n].n > width) {
      continue;
    }
    Neighbors *q = m->cache[h] + r->n;
    for (int dir = 0; dir <= 2; dir += 2) {
      Edit p = {.t = fresh(c->t[dir], 78)}, z = {.t = fresh(c->t[2 - dir], 78)};
      signature(&p, p.t.s, 1);
      signature(&z, z.t.s, 1);
      for (int a = 0; a < m->cache[h][0].n; a++) {
        Edit *e = m->cache[h][0].v + a;
        if (conflicts(e, &p)) {
          continue;
        }
        Term t = e->t;
        for (int k = 0; k < t.n; k++) {
          if (t.s[k] >= 53) {
            t.s[k] -= 26;
          }
        }
        const Byte *env[NVAR] = {0};
        if (!unify(t.s, p.t.s, env)) {
          continue;
        }
        for (int b = 0; b < q->n; b++) {
          if (conflicts(q->v + b, &z)) {
            continue;
          }
          const Byte *u[NVAR];
          memcpy(u, env, sizeof(u));
          Term l = {0}, v = {0};
          if (!unify(q->v[b].t.s, z.t.s, u) || !instance(t.s, u, &l) || !instance(z.t.s, u, &v) ||
              same(&l, &v) || same(&l, r->t) || same(&v, r->t + r->n)) {
            continue;
          }
          hits++;
          count = old + 1;
          memcpy(proof, m->original, id * sizeof(Chain));
          memcpy(proof + id + 1, m->original + id, (old - id) * sizeof(Chain));
          proof[id] = *c;
          strcpy(proof[id].name, "L999");
          for (int row = id + 1; row < count; row++) {
            Chain *d = proof + row;
            for (int j = 1; j <= d->n; j++) {
              d->rule[j] = shifted(d->rule[j], id);
            }
          }
          Chain *d = proof + h + 1;
          d->n = 3;
          d->t[1] = l;
          d->t[2] = v;
          d->t[3] = r->t[r->n];
          d->rule[1] = shifted(e->rule, id);
          d->rule[2] = dir ? -id : id;
          d->rule[3] = shifted(-q->v[b].rule, id);
          for (int j = 1; j <= 3; j++) {
            require(valid(d->t + j - 1, d->t + j, d->rule[j]));
          }
          rank_option(h + 1);
          break;
        }
      }
    }
  }
  return 0;
}
enum { MAXLAW = 5000 };
static Chain laws[MAXLAW];
static int bound[MAXLAW], nlaws;
static int used[2 * CAP][MAXLAW], nt[2 * CAP];
static int hist[TERMS];
static int lightrow(Chain *v) {
  return v->t[0].n + v->t[v->n].n <= 10;
}
static int reduce_step(Chain *v, Term *s, Term *t) {
  for (int sign = 1; sign >= -1; sign -= 2) {
    Term *p = v->t + (sign < 0 ? v->n : 0), *q = v->t + (sign > 0 ? v->n : 0);
    if (p->n < q->n || p->n > s->n || p->n == 1) {
      continue;
    }
    for (int k = 0; k + p->n <= s->n; k++) {
      if (s->s[k]) {
        continue;
      }
      const Byte *env[FRESH] = {0};
      if (!match(p->s, s->s + k, env)) {
        continue;
      }
      int end = k + span(s->s + k), n = k, j = 0;
      for (; j < q->n && n < end; j++) {
        Byte x = q->s[j];
        if (!x) {
          t->s[n++] = 0;
          continue;
        }
        if (!env[x]) {
          break;
        }
        int len = span(env[x]);
        if (n + len >= end) {
          break;
        }
        memcpy(t->s + n, env[x], len);
        n += len;
      }
      if (j == q->n && n < end) {
        memcpy(t->s, s->s, k);
        memcpy(t->s + n, s->s + end, s->n - end);
        t->n = n + s->n - end;
        return sign;
      }
    }
  }
  return 0;
}
static int reductions(Chain *c, int old, int *red, int nred) {
  int steps = 0;
  while (steps < 6) {
    Term t;
    int changed = 0;
    for (int i = 0; i < nred; i++) {
      int id = red[i];
      Chain *v = id < old ? proof + id : laws + id - old;
      int r = reduce_step(v, c->t + c->n, &t);
      if (!r) {
        continue;
      }
      if (same(&t, c->t)) {
        return 0;
      }
      c->t[++c->n] = t;
      c->rule[c->n] = id * r;
      steps++;
      changed = 1;
      break;
    }
    if (!changed) {
      break;
    }
  }
  return 1;
}
static int collect_side(Term *t, int offset, Edit *v, int old, uint64_t usedrows, int small);
static void meet_small(int front, int old, uint64_t usedrows) {
  enum { SPACE = (MAXLAW + MAX) * 2 * 12 };
  static Edit x[SPACE], y[SPACE];
  static IndexBlock ix[(SPACE + 63) / 64];
  for (int h = front + 1; h < old; h++) {
    Chain *c = proof + h;
    if (c->name[0] != 'T' || c->t[0].n + c->t[c->n].n > 12) {
      continue;
    }
    if (c->n <= 1) {
      usedrows |= UINT64_C(1) << h;
      continue;
    }
    int nl = collect_side(c->t, 26, x, old, usedrows, 1),
        nr = collect_side(c->t + c->n, 52, y, old, usedrows, 1);
    memset(ix, 0, ((nr + 63) / 64) * sizeof(IndexBlock));
    for (int i = 0; i < nr; i++) {
      index_edit(ix + i / 64, i % 64, y + i);
    }
    int bestcost = TERMS;
    Chain bestrow = *c;
    for (int i = 0; i < nl; i++) {
      int a = abs(x[i].rule);
      int ca = a < old ? 1 : laws[a - old].n;
      if (ca + 1 >= bestcost) {
        continue;
      }
      for (int base = 0; base < nr; base += 64) {
        uint64_t mask = compatible_edits(ix + base / 64, nr - base, x + i);
        for (; mask; mask &= mask - 1) {
          int j = base + __builtin_ctzll(mask);
          int b = abs(y[j].rule), cost = ca + (b < old ? 1 : laws[b - old].n);
          if (cost >= bestcost) {
            continue;
          }
          Term u;
          if (!join_edits(x + i, y + j, &u) || same(&u, c->t) || same(&u, c->t + c->n)) {
            continue;
          }
          Chain trial = *c;
          trial.n = 2;
          trial.t[1] = u;
          trial.t[2] = c->t[c->n];
          trial.rule[1] = x[i].rule;
          trial.rule[2] = -y[j].rule;
          int ok = 1;
          for (int k = 2; k >= 1; k--) {
            int r = trial.rule[k];
            if (abs(r) >= old) {
              proof[old] = laws[abs(r) - old];
              trial.rule[k] = r > 0 ? old : -old;
              if (!expand_use(&trial, k)) {
                ok = 0;
                break;
              }
            }
          }
          if (!ok) {
            continue;
          }
          for (int k = 1; k <= trial.n; k++) {
            require(valid(trial.t + k - 1, trial.t + k, trial.rule[k]));
          }
          bestcost = cost;
          bestrow = trial;
        }
      }
    }
    fprintf(stderr, "%s %d/%d => %d\n", c->name, nl, nr, bestcost);
    if (bestcost < TERMS) {
      *c = bestrow;
      usedrows |= UINT64_C(1) << h;
    }
  }
}
static int collect_side(Term *t, int offset, Edit *v, int old, uint64_t usedrows, int small) {
  int n = edits(t, old, offset, v, ~usedrows);
  for (int j = 0; j < nlaws; j++) {
    if (!small && !lightrow(laws + j) && laws[j].n > 4) {
      continue;
    }
    proof[old] = laws[j];
    int m = edits(t, old + 1, offset, v + n, ~(UINT64_C(1) << old));
    for (int k = 0; k < m; k++) {
      v[n + k].rule = (v[n + k].rule > 0 ? 1 : -1) * (old + j);
    }
    n += m;
  }
  return n;
}
static uint64_t bits(const Term *t, int shift) {
  static const uint64_t mask[] = {0,
                                  0xaaaaaaaaaaaaaaaaULL,
                                  0xccccccccccccccccULL,
                                  0xf0f0f0f0f0f0f0f0ULL,
                                  0xff00ff00ff00ff00ULL,
                                  0xffff0000ffff0000ULL,
                                  0xffffffff00000000ULL};
  uint64_t s[CAP];
  int n = 0;
  for (int k = t->n - 1; k >= 0; k--) {
    int x = t->s[k];
    if (x) {
      s[n++] = x <= 6 ? mask[x] : 0ULL - ((shift >> (x - 7)) & 1);
    } else {
      uint64_t z = s[--n];
      s[n - 1] = ~(z & s[n - 1]);
    }
  }
  return s[0];
}
static Chain goalpart[256];
static int ng;
// Boolean equality only proposes subgoals. Each still needs a rewrite path.
static void parts(Chain *r) {
  Term *a = r->t, *b = r->t + r->n;
  for (int p = 1; p < a->n; p++) {
    Term x = {.n = span(a->s + p)};
    memcpy(x.s, a->s + p, x.n);
    if (x.n < 3) {
      continue;
    }
    for (int q = 1; q < x.n; q++) {
      if (!x.s[q] || (q != 1 && q != 1 + span(x.s + 1))) {
        continue;
      }
      int end = q + span(x.s + q);
      for (int e = 0; e <= a->n; e++) {
        Term b1 = *b;
        int len = b->n;
        if (e) {
          if (!a->s[e - 1] || len + 2 > CAP) {
            continue;
          }
          memcpy(b1.s + 1, b->s, len);
          b1.s[0] = 0;
          b1.s[len + 1] = a->s[e - 1];
          len += 2;
        }
        Term y = x;
        y.n = q + len + x.n - end;
        if (y.n > CAP) {
          continue;
        }
        memcpy(y.s + q, b1.s, len);
        memcpy(y.s + q + len, x.s + end, x.n - end);
        if (same(&x, &y) || bits(&x, 0) != bits(&y, 0)) {
          continue;
        }
        int found = 0;
        for (int k = 0; k < ng; k++) {
          if (same(&x, goalpart[k].t) && same(&y, goalpart[k].t + 2)) {
            found = 1;
          }
        }
        if (!found && ng < 256) {
          Chain *c = goalpart + ng++;
          c->n = 2;
          c->t[0] = x;
          c->t[2] = y;
        }
      }
    }
  }
}
enum { SPACE = 150000, HASHES = 262144 };
typedef struct {
  Term mid;
  int r;
} Half;
static int sym(const Byte *s, const Byte **env, Term *u) {
  if (u->n == term_limit) {
    return 0;
  }
  s = resolve(s, env);
  u->s[u->n++] = *s;
  return *s || (sym(s + 1, env, u) && sym(s + 1 + span(s + 1), env, u));
}
static int price(int r, int old) {
  return !r ? 0 : abs(r) < old ? 1 : laws[abs(r) - old].n;
}
static int finish, mode;
// Each side has two fresh variable ranges. Keep the first term symbolic
// until a substitution at the join fixes both steps.
static int doubles(Term *t, int offset, Edit *v, Half *a, int old, uint64_t usedrows, int limit) {
  static int slots[HASHES];
  memset(slots, 0, sizeof(slots));
  require(2 * t->n * (old + nlaws) < SPACE);
  int n = collect_side(t, offset, v, old, usedrows, 0);
  require(n < SPACE);
  if (n > limit) {
    n = limit;
  }
  int base = n;
  for (int i = 0; i < base; i++) {
    a[i].r = 0;
  }
  for (int i = 0; i < base; i++) {
    Term *u = &v[i].t;
    int rigid = 1;
    uint16_t copies[NVAR] = {0};
    for (int e = 0; e < u->n; e++) {
      if (u->s[e] >= FRESH) {
        rigid = 0;
        copies[u->s[e]]++;
      }
    }
    if (finish) {
      if (u->n > 43) {
        continue;
      }
    } else if (mode) {
      if (u->n < t->n || price(v[i].rule, old) > 5 || (t->n > 10 ? (!rigid || u->n > 43) : (u->n > 9))) {
        continue;
      }
    } else if (u->n > 23 || u->n < t->n || price(v[i].rule, old) > 5) {
      continue;
    }
    for (int k = 1; k < old + nlaws; k++) {
      if (k < old ? !(usedrows >> k & 1) : !lightrow(laws + k - old)) {
        continue;
      }
      Chain *c = k < old ? proof + k : laws + k - old;
      for (int sign = -1; sign <= 1; sign += 2) {
        Term p = fresh(c->t[sign > 0 ? 0 : c->n], offset + 26),
             q = fresh(c->t[sign > 0 ? c->n : 0], offset + 26);
        if (!finish && (p.n < q.n || p.n <= 1 || p.n > 21)) {
          continue;
        }
        for (int pos = 0; pos < u->n; pos++) {
          if (u->s[pos]) {
            // A contraction can expose a rigid leaf shared by the old copies.
            int exposed = u->s[pos] < FRESH && u->n < t->n && p.n == 1;
            if (limit == SPACE || (!exposed && copies[u->s[pos]] < 2)) {
              continue;
            }
          }
          const Byte *env[NVAR] = {0};
          if (rigid && span(u->s + pos) < p.n) {
            continue;
          }
          if (!unify(u->s + pos, p.s, env)) {
            continue;
          }
          int end = pos + span(u->s + pos);
          Term z = *u;
          z.n = pos + q.n + u->n - end;
          if (z.n > CAP) {
            continue;
          }
          memcpy(z.s + pos, q.s, q.n);
          memcpy(z.s + pos + q.n, u->s + end, u->n - end);
          Term d = {0}, mid = {0};
          if (!sym(z.s, env, &d) ||
              d.n > (finish ? 59
                     : mode ? 45
                            : 19) ||
              !sym(u->s, env, &mid) || (!finish && d.n > mid.n && p.n != q.n) || same(&mid, &d) ||
              same(t, &d)) {
            continue;
          }
          if (!finish && mode && rigid) {
            int freevar = 0;
            for (int e = 0; e < d.n; e++) {
              if (d.s[e] >= FRESH) {
                freevar++;
              }
            }
            if (freevar) {
              continue;
            }
          }
          unsigned h = 0;
          for (int b = 0; b < d.n; b++) {
            h = h * 131 + d.s[b];
          }
          h %= HASHES;
          while (slots[h] && !same(&v[slots[h] - 1].t, &d)) {
            h = (h + 1) % HASHES;
          }
          int index = slots[h] - 1;
          if (index >= 0) {
            if (price(v[index].rule, old) + price(a[index].r, old) <= price(v[i].rule, old) + price(k, old)) {
              continue;
            }
          } else {
            if (n >= limit) {
              return n;
            }
            index = n++;
            slots[h] = index + 1;
          }
          v[index] = (Edit){.rule = v[i].rule, .t = d};
          a[index] = (Half){mid, k * sign};
          signature(v + index, d.s, 1);
          suffix(v + index, &d);
        }
      }
    }
  }
  return n;
}
static void meetlaws(int front, int old, uint64_t usedrows, int limit, int ceiling) {
  static Half l[SPACE], r[SPACE];
  static Edit x[SPACE], y[SPACE];
  static IndexBlock ix[(SPACE + 63) / 64];
  if (!finish) {
    parts(proof + front + 1);
  }
  for (int h = 0; h < ng; h++) {
    Chain *c = goalpart + h;
    mode = c->t[0].n <= 3;
    int nl = doubles(c->t, 26, x, l, old, usedrows, limit);
    int nr = doubles(c->t + c->n, 78, y, r, old, usedrows, limit);
    memset(ix, 0, ((nr + 63) / 64) * sizeof(IndexBlock));
    for (int i = 0; i < nr; i++) {
      index_edit(ix + i / 64, i % 64, y + i);
    }
    int singles = 0;
    while (singles < nr && !r[singles].r) {
      singles++;
    }
    int bestcost = ceiling;
    Chain bestrow = *c;
    for (int i = 0; i < nl; i++) {
      int a = abs(x[i].rule);
      int ca = a < old ? 1 : laws[a - old].n;
      ca += price(l[i].r, old);
      if (ca + 1 >= bestcost) {
        continue;
      }
      // doubles appends all two-step continuations after the one-step edits.
      int stop = ca + 2 >= bestcost ? singles : nr;
      IndexQuery query;
      prepare_query(&query, x + i);
      for (int base = 0; base < stop; base += 64) {
        uint64_t mask = query_edits(ix + base / 64, stop - base, &query);
        for (; mask; mask &= mask - 1) {
          int j = base + __builtin_ctzll(mask);
          int b = abs(y[j].rule), cost = ca + (b < old ? 1 : laws[b - old].n);
          cost += price(r[j].r, old);
          if (cost >= bestcost) {
            continue;
          }
          Term u;
          if (!join_edits(x + i, y + j, &u) || same(&u, c->t) || same(&u, c->t + c->n)) {
            continue;
          }
          const Byte *env[NVAR] = {0};
          require(unify(x[i].t.s, y[j].t.s, env));
          Chain trial = *c;
          trial.n = 0;
          if (l[i].r) {
            trial.t[1].n = 0;
            if (!instance(l[i].mid.s, env, trial.t + 1)) {
              continue;
            }
            trial.rule[++trial.n] = x[i].rule;
          }
          trial.rule[++trial.n] = l[i].r ? l[i].r : x[i].rule;
          trial.t[trial.n] = u;
          if (r[j].r) {
            trial.rule[++trial.n] = -r[j].r;
            trial.t[trial.n].n = 0;
            if (!instance(r[j].mid.s, env, trial.t + trial.n)) {
              continue;
            }
          }
          trial.rule[++trial.n] = -y[j].rule;
          trial.t[trial.n] = c->t[c->n];
          bestcost = cost;
          bestrow = trial;
        }
      }
    }
    if (limit == SPACE) {
      fprintf(stderr, "goal %d %d/%d => %d\n", h + 1, nl, nr, bestcost);
    }
    if (bestcost < ceiling) {
      *c = bestrow;
    }
  }
}
static int concrete_edit(const Term *t) {
  for (int i = 0; i < t->n; i++) {
    if (t->s[i] >= FRESH) {
      return 0;
    }
  }
  return 1;
}

static void extend_side(Chain *p, int side, int outward, const Term *end) {
  require(p->n + 1 < TERMS);
  if (side) {
    p->rule[++p->n] = outward;
    p->t[p->n] = *end;
  } else {
    memmove(p->t + 1, p->t, (p->n + 1) * sizeof(Term));
    memmove(p->rule + 2, p->rule + 1, p->n * sizeof(int));
    p->n++;
    p->rule[1] = -outward;
    p->t[0] = *end;
  }
}

// Fix a concrete outer step so the remaining four can use their
// usual independent variable ranges.
static void window_five(int h, uint64_t allowed) {
  Chain *p = goalpart;
  Term end[2] = {p->t[0], p->t[2]};
  for (int side = 0; side < 2; side++) {
    int n = edits(end + side, h, 26, left, ~allowed);
    int tries = 3;
    for (int pass = 0; pass < 2; pass++) {
      for (int i = 0; i < n && tries; i++) {
        Term *u = &left[i].t;
        if ((u->n >= end[side].n) != pass || !concrete_edit(u) ||
            same(u, end) || same(u, end + 1)) {
          continue;
        }
        tries--;
        *p = (Chain){.n = 2, .t = {end[0], {0}, end[1]}};
        p->t[2 * side] = *u;
        meetlaws(h - 1, h, allowed, 2048, 5);
        if (!p->rule[1]) {
          continue;
        }
        extend_side(p, side, -left[i].rule, end + side);
        return;
      }
    }
  }
}

// Reuse the final goal search with no new laws and only earlier premises.
static int window_replace(int h, int start, int len, int ceiling, int omit) {
  Chain *r = proof + h, *p = goalpart;
  uint64_t allowed = ((UINT64_C(1) << h) - 1) & ~(UINT64_C(1) << omit);
  if (ceiling > TERMS - r->n + len) {
    ceiling = TERMS - r->n + len;
  }
  finish = ng = 1;
  nlaws = 0;
  *p = (Chain){.n = 2, .t = {r->t[start], {0}, r->t[start + len]}};
  for (int k = 1; k < h; k++) {
    if (k == omit) {
      continue;
    }
    int rule = valid(p->t, p->t + 2, k) ? k : valid(p->t, p->t + 2, -k) ? -k : 0;
    if (rule) {
      p->n = 1;
      p->t[1] = p->t[2];
      p->rule[1] = rule;
      break;
    }
  }
  if (!p->rule[1]) {
    meetlaws(h - 1, h, allowed, 2048, ceiling);
  }
  if (!p->rule[1] && ceiling > 5) {
    window_five(h, allowed);
  }
  if (!p->rule[1] || p->n >= ceiling) {
    return 0;
  }
  for (int i = 1; i <= p->n; i++) {
    require(abs(p->rule[i]) < h && abs(p->rule[i]) != omit &&
            valid(p->t + i - 1, p->t + i, p->rule[i]));
  }
  int tail = r->n - start - len;
  memmove(r->t + start + p->n + 1, r->t + start + len + 1, tail * sizeof(Term));
  memmove(r->rule + start + p->n + 1, r->rule + start + len + 1, tail * sizeof(int));
  memcpy(r->t + start + 1, p->t + 1, p->n * sizeof(Term));
  memcpy(r->rule + start + 1, p->rule + 1, p->n * sizeof(int));
  r->n -= len - p->n;
  return p->n;
}

static int window_join(int h, int start, int len) {
  if (len == 3) {
    return move(h, start, len, 0, 0, 1);
  }
  int n = window_replace(h, start, len, len, 0);
  return n ? len - n : 0;
}

// Pay for longer segments only if dropping the cited row recovers the cost.
static int bypass_windows(int score, int budget) {
  static Chain saved[MAX];
  for (int id = count - 1; id >= 2 && budget; id--) {
    if (*proof[id].name != 'L') {
      continue;
    }
    int old = count, complete = 1, tries = 12;
    memcpy(saved, proof, sizeof(proof));
    for (int h = id + 1; h < count && complete; h++) {
      Chain *r = proof + h;
      for (int j = r->n; j > 0; j--) {
        if (abs(r->rule[j]) != id) {
          continue;
        }
        complete = 0;
        for (int len = r->n < 5 ? r->n : 5; len >= 1 && !complete; len--) {
          for (int s = j > len ? j - len : 0; s < j && s + len <= r->n && tries && budget; s++) {
            tries--;
            budget--;
            if (window_replace(h, s, len, 5, id)) {
              j = s + 1;
              complete = 1;
              break;
            }
          }
        }
        if (!complete) {
          break;
        }
      }
    }
    int cost = complete ? compact(0) : score;
    if (cost < score) {
      score = cost;
      id = count;
    } else {
      count = old;
      memcpy(proof, saved, sizeof(proof));
    }
  }
  return score;
}

// Stable partition of the suffix. A dependent of a dependent must
// also stay behind the row whose proof is about to change.
static int defer_window(int h, Chain *saved) {
  memcpy(saved + h, proof + h, (count - h) * sizeof(Chain));
  int map[MAX] = {0};
  uint64_t blocked = UINT64_C(1) << h;
  for (int i = h + 1; i < count; i++) {
    for (int j = 1; j <= proof[i].n; j++) {
      if (blocked & (UINT64_C(1) << abs(proof[i].rule[j]))) {
        blocked |= UINT64_C(1) << i;
        break;
      }
    }
  }
  int next = h;
  for (int pass = 0; pass <= 1; pass++) {
    for (int i = h; i < count; i++) {
      if ((int)((blocked >> i) & 1) == pass) {
        map[i] = next;
        proof[next++] = saved[i];
      }
    }
  }
  for (int i = h; i < count; i++) {
    for (int j = 1; j <= proof[i].n; j++) {
      int r = proof[i].rule[j];
      if (abs(r) >= h) {
        proof[i].rule[j] = r > 0 ? map[r] : -map[-r];
      }
    }
  }
  return map[h];
}

static int shorten_windows(void) {
  static Chain saved[MAX];
  int budget = 48;
  exact_cap = 1;
  for (int h = count - 1; h >= 2 && budget; h--) {
    int before = proof[h].n;
    if (before < 3) {
      continue;
    }
    int row = defer_window(h, saved);
    Chain *r = proof + row;
    for (int len = r->n; len >= 3 && budget; len--) {
      for (int i = 0; i + len <= r->n && budget; i++) {
        budget--;
        if (window_join(row, i, len)) {
          len = r->n + 1;
          break;
        }
      }
    }
    if (r->n == before) {
      memcpy(proof + h, saved + h, (count - h) * sizeof(Chain));
    }
  }
  return bypass_windows(joint_search(compact(0)), 64);
}

// Materialize just the laws cited by proved subgoals, before the final two targets.
static void assemble(int front, int old, uint64_t usedrows) {
  Chain goal = proof[old - 1], prev = proof[front];
  count = front;
  usedrows &= ~(UINT64_C(1) << front);
  int marked[256] = {0};
  for (int h = 0; h < ng; h++) {
    Chain c = goalpart[h];
    if (!c.rule[1]) {
      continue;
    }
    for (int k = 1; k <= c.n; k++) {
      int r = c.rule[k];
      if (abs(r) < old) {
        require(abs(r) < front);
        continue;
      }
      int id = 0;
      for (int i = 1; i < count; i++) {
        if (!(usedrows >> i & 1)) {
          continue;
        }
        for (int s = -1; s <= 1; s += 2) {
          if (valid(c.t + k - 1, c.t + k, i * s)) {
            id = i * s;
            break;
          }
        }
        if (id) {
          break;
        }
      }
      if (!id) {
        Chain u = laws[abs(r) - old];
        for (int e = 1; e <= u.n; e++) {
          require(abs(u.rule[e]) < front);
        }
        require(count < MAX - 3);
        snprintf(u.name, 12, "L%u", (unsigned)count + 300);
        proof[count] = u;
        id = (r > 0 ? 1 : -1) * count;
        usedrows |= UINT64_C(1) << count++;
      }
      c.rule[k] = id;
    }
    require(count < MAX - 3);
    snprintf(c.name, 12, "L%u", (unsigned)count + 300);
    proof[count] = c;
    marked[h] = count;
    usedrows |= UINT64_C(1) << count++;
  }
  proof[count] = prev;
  usedrows |= UINT64_C(1) << count++;
  Chain prefix = goal;
  prefix.n = 0;
  for (int h = 0; h < ng; h++) {
    if (!marked[h]) {
      continue;
    }
    Chain *v = proof + marked[h];
    Term *x = v->t, *y = v->t + v->n;
    Term a = prefix.t[prefix.n];
    for (int p = 0; p + x->n <= a.n; p++) {
      if (memcmp(a.s + p, x->s, x->n)) {
        continue;
      }
      Term z = a;
      z.n = a.n + y->n - x->n;
      if (z.n > CAP) {
        continue;
      }
      memcpy(z.s + p, y->s, y->n);
      memcpy(z.s + p + y->n, a.s + p + x->n, a.n - p - x->n);
      prefix.rule[++prefix.n] = marked[h];
      prefix.t[prefix.n] = z;
      break;
    }
  }
  fprintf(stderr, "added %d prefix %d\n", count - front, prefix.n);
  ng = 1;
  goalpart[0] = (Chain){.n = 2, .t = {prefix.t[prefix.n], {0}, goal.t[goal.n]}};
  nlaws = 0;
  finish = 1;
  meetlaws(count - 1, count, usedrows, SPACE, TERMS);
  Chain *tail = goalpart;
  if (tail->rule[1]) {
    for (int k = 1; k <= tail->n; k++) {
      prefix.rule[++prefix.n] = tail->rule[k];
      prefix.t[prefix.n] = tail->t[k];
    }
    goal = prefix;
  }
  proof[count++] = goal;
  check_problem();
}
static void develop(int deep) {
  int old = count;
  require(old + 1 < MAX);
  static Chain original[MAX];
  memcpy(original, proof, sizeof(proof));
  nlaws = 0;
  memset(nt, 0, sizeof(nt));
  memset(hist, 0, sizeof(hist));
  int front = 0;
  if (deep) {
    front = lookup("T2");
    require(front == old - 2);
  } else {
    int alt = lookup("L999");
    for (int h = 2; h < count; h++) {
      for (int j = 1; j <= proof[h].n; j++) {
        if (!front && abs(proof[h].rule[j]) == alt) {
          front = h;
        }
      }
    }
  }
  require(front);
  uint64_t use = UINT64_C(1) << front;
  for (int h = front; h >= 2; h--) {
    if ((use >> h) & 1) {
      for (int j = 1; j <= proof[h].n; j++) {
        use |= UINT64_C(1) << abs(proof[h].rule[j]);
      }
    }
  }
  int total = 0;
  int red[MAXLAW + MAX], nred = 0;
  for (int h = 1; h < old; h++) {
    if ((use >> h) & 1) {
      red[nred++] = h;
    }
  }
  // Extend by an ancestor, pair generated laws, then simplify larger overlaps.
  for (int batch = 0; batch < (deep ? 2 : 3); batch++) {
    int stop = nlaws;
    if (batch == 2) {
      for (int h = 0; h < stop; h++) {
        if (lightrow(laws + h)) {
          red[nred++] = old + h;
        }
      }
    }
    for (int zix = batch ? 0 : -1; zix < (batch ? stop : nlaws) && nlaws < MAXLAW; zix++) {
      if (!batch && zix >= 0 && laws[zix].n >= 4) {
        continue;
      }
      if (zix >= 0) {
        original[old] = laws[zix];
      }
      if (batch && !lightrow(laws + zix)) {
        continue;
      }
      for (int extra = batch ? 0 : -1; extra < (batch ? stop : 0); extra++) {
        if (batch) {
          if (extra < zix && lightrow(laws + extra) && (batch == 2 || laws[zix].n <= 6)) {
            continue;
          }
          if (batch == 1 && laws[extra].n > 6) {
            continue;
          }
          if (batch == 2 && !lightrow(laws + extra) && laws[extra].n > 3) {
            continue;
          }
          original[old + 1] = laws[extra];
        }
        int end_rows = old + (zix >= 0) + (batch != 0);
        for (int i = batch ? old : 1; i < end_rows; i++) {
          for (int j = batch ? old : 1; j < end_rows; j++) {
            if (zix >= 0 && (i == old) == (j == old)) {
              continue;
            }
            int id = (i > j ? i : j) + 1;
            if (zix >= 0) {
              id = batch ? bound[extra] : (i == old ? j : i) + 1;
              if (id < bound[zix]) {
                id = bound[zix];
              }
            }
            if ((i < old && ((use >> i) & 1) == 0) || (j < old && ((use >> j) & 1) == 0)) {
              continue;
            }
            if (id >= old) {
              continue;
            }
            for (int x = -1; x <= 1; x += 2) {
              for (int y = -1; y <= 1; y += 2) {
                Term a = fresh(original[i].t[x > 0 ? 0 : original[i].n], 26);
                Term middle = fresh(original[i].t[x > 0 ? original[i].n : 0], 26);
                Term b = fresh(original[j].t[y > 0 ? 0 : original[j].n], 52);
                Term d = fresh(original[j].t[y > 0 ? original[j].n : 0], 52);
                for (int p = 0; p < middle.n; p++) {
                  if (batch == 2 && (middle.s[p] || b.s[0])) {
                    continue;
                  }
                  const Byte *env[NVAR] = {0};
                  if (!unify(middle.s + p, b.s, env)) {
                    continue;
                  }
                  int end = p + span(middle.s + p);
                  Term z = middle;
                  z.n = p + d.n + middle.n - end;
                  if (z.n > term_limit) {
                    continue;
                  }
                  memcpy(z.s + p, d.s, d.n);
                  memcpy(z.s + p + d.n, middle.s + end, middle.n - end);
                  Chain c = {.n = 2, .rule = {0, i * x, j * y}};
                  int n = 0;
                  Byte names[NVAR] = {0};
                  if (!generalize(a.s, env, names, &n, c.t) ||
                      !generalize(middle.s, env, names, &n, c.t + 1) ||
                      !generalize(z.s, env, names, &n, c.t + 2) || same(c.t, c.t + 2)) {
                    continue;
                  }
                  int size = c.t[0].n + c.t[2].n;
                  int depth = zix < 0 ? 2 : laws[zix].n + 1;
                  if (batch == 2) {
                    if (n > 3 || size > 30 || c.t[0].n > 7 || !reductions(&c, old, red, nred)) {
                      continue;
                    }
                    if (c.n == 2) {
                      continue;
                    }
                    size = c.t[0].n + c.t[c.n].n;
                  }
                  if (size > (batch == 2 ? 16 : batch ? 10 : depth == 2 ? 18 : 14)) {
                    continue;
                  }
                  int skip = 0;
                  for (int e = 1; e < old; e++) {
                    if (((use >> e) & 1) == 0) {
                      continue;
                    }
                    if (valid(c.t, c.t + c.n, e) || valid(c.t, c.t + c.n, -e)) {
                      skip = 1;
                      break;
                    }
                  }
                  for (int t = 0; t < nt[size] && !skip; t++) {
                    int e = used[size][t];
                    proof[old].n = 1;
                    proof[old].t[0] = laws[e].t[0];
                    proof[old].t[1] = laws[e].t[laws[e].n];
                    if (valid(c.t, c.t + c.n, old) || valid(c.t, c.t + c.n, -old)) {
                      skip = 1;
                    }
                  }
                  if (skip) {
                    continue;
                  }
                  proof[old] = original[old];
                  if (batch) {
                    int ok = 1;
                    for (int u = c.n; u > 2; u--) {
                      int r = c.rule[u];
                      if (abs(r) < old) {
                        continue;
                      }
                      proof[old + 1] = laws[abs(r) - old];
                      c.rule[u] = r > 0 ? old + 1 : -old - 1;
                      if (!expand_use(&c, u)) {
                        ok = 0;
                        break;
                      }
                    }
                    if (!ok) {
                      continue;
                    }
                    proof[old + 1] = original[old + 1];
                    if (!expand_use(&c, 2) || !expand_use(&c, 1)) {
                      continue;
                    }
                  } else if (zix >= 0 && !expand_use(&c, i == old ? 1 : 2)) {
                    continue;
                  }
                  for (int w = 1; w <= c.n; w++) {
                    require(valid(c.t + w - 1, c.t + w, c.rule[w]));
                  }
                  total++;
                  if (nlaws == MAXLAW) {
                    continue;
                  }
                  used[size][nt[size]++] = nlaws;
                  bound[nlaws] = id;
                  laws[nlaws++] = c;
                  hist[c.n]++;
                }
              }
            }
          }
        }
      }
    }
  }
  fprintf(stderr, "total %d\n", total);
  fprintf(stderr, "pool %d\n", nlaws);
  for (int z = 2; z < 10; z++) {
    fprintf(stderr, " %d:%d", z, hist[z]);
  }
  fprintf(stderr, "\n");
  memcpy(proof, original, sizeof(proof));
  count = old;
  if (!deep) {
    meet_small(front, old, use);
    return;
  }
  int start = nlaws;
  for (int h = 0; h < start; h++) {
    Chain c = laws[h];
    if (!lightrow(&c) || c.n < 5) {
      continue;
    }
    for (int side = 0; side < 2; side++) {
      Term *t = c.t + (side ? c.n : 0);
      int m = edits(t, old, 26, left, ~use);
      for (int e = 0; e < m; e++) {
        Term *u = &left[e].t;
        if (t->n != u->n || same(u, t) || same(u, c.t + (side ? 0 : c.n))) {
          continue;
        }
        if (!concrete_edit(u)) {
          continue;
        }
        Chain v = c;
        extend_side(&v, side, left[e].rule, u);
        for (int k = 1; k <= v.n; k++) {
          require(valid(v.t + k - 1, v.t + k, v.rule[k]));
        }
        require(nlaws < MAXLAW);
        laws[nlaws++] = v;
      }
    }
  }
  meetlaws(front, old, use, SPACE, TERMS);
  assemble(front, old, use);
}
// The final search needs independent targets at the end, in T2, T3 order.
static int order_targets(void) {
  int t2 = lookup("T2"), t3 = lookup("T3");
  require(t2 && t3);
  Chain a = proof[t2], b = proof[t3];
  int next = 2;
  for (int h = 2; h < count; h++) {
    if (h != t2 && h != t3) {
      proof[next++] = proof[h];
    }
  }
  proof[next] = a;
  proof[next + 1] = b;
  for (int h = 2; h < count; h++) {
    for (int k = 1; k <= proof[h].n; k++) {
      int r = proof[h].rule[k];
      if (abs(r) == t2 || abs(r) == t3) {
        return 0;
      }
      int shift = (abs(r) > t2) + (abs(r) > t3);
      proof[h].rule[k] = r > 0 ? r - shift : r + shift;
    }
  }
  return 1;
}

static struct {
  int cost, rank, rows;
  Chain proof[MAX];
} prepared;

static int prefer_discovery(int score) {
  if (score < prepared.cost || (score == prepared.cost && peak_rank() < prepared.rank)) {
    return score;
  }
  count = prepared.rows;
  memcpy(proof, prepared.proof, sizeof(proof));
  return prepared.cost;
}

static int mine(int score, int shrink);
static int discover(int score) {
  require(CAP >= 127 && count <= MAX - 9);
  prepared.cost = score;
  prepared.rank = peak_rank();
  prepared.rows = count;
  memcpy(prepared.proof, proof, sizeof(proof));
  // Reserve the generated names even when the input came from a previous pass.
  for (int h = 2; h < count; h++) {
    if (*proof[h].name == 'L' && strtol(proof[h].name + 1, NULL, 10) >= 300) {
      snprintf(proof[h].name, 12, "L%u", 1000u + h);
    }
  }
  term_limit = prepared.rank / (MAX * TERMS);
  if (term_limit < 61) {
    term_limit = 61;
  }
  for (stage = 1; stage <= 2; stage++) {
    mine(score, 0);
    insert_laws(3);
  }
  stage = 3;
  exact_cap = 1;
  mine(score, 0);
  fprintf(stderr, "checks %d hits %d options %d width %d cost %d\n", checks, hits, noptions, width,
          pivot_cost);
  stage = 0;
  exact_cap = 0;
  if (selected < 0) {
    return prefer_discovery(MAX * TERMS);
  }
  count = pivot_count;
  memcpy(proof, pivot_proof, count * sizeof(Chain));
  fprintf(stderr, "selected hit %d with %d variables\n", selected, vars);
  develop(0);
  compact(0);
  if (!order_targets()) {
    return prefer_discovery(MAX * TERMS);
  }
  term_limit = 127;
  develop(1);
  int result = joint_search(MAX * TERMS);
  check_problem();
  return result;
}
