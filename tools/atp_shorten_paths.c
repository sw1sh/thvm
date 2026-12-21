// Allow a route to bypass intermediate terms while solving for child
// orders. An edge either equates two terms or applies one earlier rule.
enum { SWAP_GAP = 16, SWAP_TURNS = 3, ROUTE_CONFLICTS = 80000 };

typedef struct {
  CdclLit take;
  int     i, j, cost, start, end;
} SwapEdge;

typedef struct {
  SwapPlan plan;
  CdclLit  enabled[MAX];
  int      first[MAX + 1], n, work;
  SwapEdge edge[SWAP_CHOICES];
} SwapGraph;

// Descend both contexts together. The untouched sibling is rigid but
// its final order still has to agree on the two sides of the rewrite.
static void swap_context(SwapMatch *m, int h, int ref, SwapView x, SwapView y,
                         const SwapTask *context, int n, int turns) {
  if (!m->plan->ok || --m->budget < 0 || m->plan->choices - m->start >= SWAP_LOCAL) {
    return;
  }
  swap_candidates(m, h, ref, x, y, context, n, turns);
  if (*x.term || *y.term) {
    return;
  }
  int i = 1 + span(x.term + 1), j = 1 + span(y.term + 1);
  m->a[n] = *x.bits;
  for (int rev = 0; rev <= 1 && rev <= turns; rev++) {
    m->b[n] = *y.bits ^ (CdclLit)rev;
    if (m->a[n] == (m->b[n] ^ 1u)) {
      continue;
    }
    for (int side = 0; side < 2; side++) {
      int other = side ^ rev;
      SwapView dx = swap_part(x, side ? i : 1), dy = swap_part(y, other ? j : 1);
      SwapTask sib = {swap_part(x, side ? 1 : i), swap_part(y, other ? 1 : j), context, 1};
      if (swap_compatible(sib.pattern, sib.instance)) {
        swap_context(m, h, ref, dx, dy, &sib, n + 1, turns - rev);
      }
    }
  }
}

static void swap_edge(SwapGraph *g, int h, int i, int j, int cost) {
  SwapPlan *p = &g->plan;
  const Chain *r = proof + h;
  SwapView x = {r->t[i].s, p->term[h][i].out}, y = {r->t[j].s, p->term[h][j].in};
  SwapMatch m = {.plan = p, .start = p->choices, .budget = 250000};
  if (cost) {
    int ref = j == i + 1 && abs(r->rule[j]) != p->comm ? r->rule[j] : 0;
    swap_context(&m, h, ref, x, y, NULL, 0, SWAP_TURNS);
  } else {
    SwapTask same = {x, y, NULL, 1};
    swap_align(&m, &same, 0, SWAP_TURNS);
  }
  g->work -= 250000 - m.budget;
  if (g->work < 0) {
    p->ok = 0;
  }
  if (p->choices == m.start || !p->ok) {
    return;
  }
  CdclLit take = swap_bit(p), clause[SWAP_LOCAL + 1] = {take ^ 1u};
  for (int k = m.start; k < p->choices; k++) {
    clause[k - m.start + 1] = p->option[k].use;
  }
  p->ok = p->ok && cdcl_add_clause(p->sat, clause, (u32)(p->choices - m.start + 1));
  g->edge[g->n++] = (SwapEdge){take, i, j, cost, m.start, p->choices};
}

static void swap_pay(SwapPlan *p, CdclLit selected, int cost) {
  if (cost < 0 || cost > SWAP_COUNTER - p->n) {
    p->ok = 0;
    return;
  }
  for (int j = 0; j < cost; j++) {
    p->paid[p->n++] = selected;
  }
}

static int swap_graph(SwapGraph *g, CdclLit *cells) {
  SwapPlan *p = &g->plan;
  swap_begin(p);
  g->work = 8000000;
  int lower = 0;
  for (int h = 2; h <= p->comm; h++) {
    lower += proof[h].n;
  }
  for (int h = p->comm + 1; h < count && p->ok; h++) {
    const Chain *r = proof + h;
    cells = swap_sides(p, h, cells);
    g->enabled[h] = *r->name == 'L' ? swap_bit(p) : 1u;
    CdclLit active[TERMS] = {g->enabled[h]};
    int dist[TERMS] = {0};
    for (int i = 1; i <= r->n; i++) {
      active[i] = swap_bit(p);
      dist[i] = 2 * TERMS;
    }
    g->first[h] = g->n;
    for (int i = 0; i < r->n && p->ok; i++) {
      int start = g->n;
      for (int j = i + 1; j <= r->n && j <= i + SWAP_GAP && p->ok; j++) {
        swap_edge(g, h, i, j, 0);
        swap_edge(g, h, i, j, 1);
      }
      // Every visited term except the last must have a successor.
      CdclLit choices[2 * SWAP_GAP + 1] = {active[i] ^ 1u};
      for (int k = start; k < g->n; k++) {
        const SwapEdge *e = g->edge + k;
        choices[1 + k - start] = e->take;
        swap_imply(p, e->take, 1u, active[e->j]);
        if (dist[e->j] > dist[i] + e->cost) {
          dist[e->j] = dist[i] + e->cost;
        }
      }
      p->ok = p->ok && cdcl_add_clause(p->sat, choices, (u32)(1 + g->n - start));
    }
    g->first[h + 1] = g->n;
    if (!p->ok || dist[r->n] > r->n) {
      p->ok = 0;
      break;
    }
    // Price a path as the shortest distance plus its excess. The
    // distance differences telescope, even if it skips several terms.
    if (g->enabled[h] == 1u) {
      lower += dist[r->n];
    } else {
      swap_pay(p, g->enabled[h], dist[r->n]);
    }
    for (int k = g->first[h]; k < g->n && p->ok; k++) {
      const SwapEdge *e = g->edge + k;
      swap_pay(p, e->take, dist[e->i] + e->cost - dist[e->j]);
    }
  }
  return lower;
}

static int swap_follow(SwapGraph *g, const Byte *model, const Chain *before) {
  SwapPlan *p = &g->plan;
  for (int h = p->comm + 1; h < count; h++) {
    if (!swap_on(model, g->enabled[h])) {
      continue;
    }
    for (int j = 1; j <= before[h].n; j++) {
      p->term[h][j].start = -1;
    }
    int i = 0;
    for (int k = g->first[h]; k < g->first[h + 1]; k++) {
      const SwapEdge *e = g->edge + k;
      if (i == e->i && swap_on(model, e->take)) {
        i = e->j;
        p->term[h][i].start = e->start;
        p->term[h][i].end = e->end;
      }
    }
    if (i != before[h].n) {
      return 0;
    }
  }
  return swap_rebuild(p, model, before);
}

// Charge the conflicts to LEFT when the caller shares a budget.
static int swap_routes(int score, u32 conflicts, int *left) {
  int uses, words, comm = swap_prefix(&uses, &words);
  if (!comm || !words || words > SWAP_COUNTER) {
    return score;
  }
  SwapGraph *g = calloc(1, sizeof(*g));
  CdclLit *cells = calloc(3 * words + SWAP_COUNTER, sizeof(*cells));
  if (!g || !cells) {
    free(g);
    free(cells);
    return score;
  }
  SwapPlan *p = &g->plan;
  p->option = malloc(SWAP_CHOICES * sizeof(*p->option));
  p->sat = cdcl_new();
  if (p->option && p->sat) {
    p->sat->mem_limit = (u64)1 << 27;
    p->comm = comm;
    p->paid = cells + 2 * words;
    p->enabled = g->enabled;
    p->ok = 1;
    int cap = score - swap_graph(g, cells);
    if (p->ok && cap > 0 && cap <= SWAP_LIMIT && p->n * cap <= 2 * SWAP_COUNTER) {
      CdclLit limit[SWAP_LIMIT + 2] = {1u};
      swap_counter(p, limit, cap);
      CdclLit bound = limit[cap] ^ 1u;
      int found = p->ok && cdcl_solve(p->sat, &bound, 1u, conflicts) == 1;
      if (left) {
        *left -= (u64)*left < p->sat->conflicts ? *left : (int)p->sat->conflicts;
      }
      if (found) {
        static Chain before[MAX];
        int rows = count, next = score;
        copy_walk(before, proof, rows);
        if (swap_follow(g, (const Byte *)p->sat->model, before)) {
          compact(0);
          erase_loops();
          joint_search(lift_search(lighten()));
          next = lighten();
        }
        if (next < score) {
          score = next;
        } else {
          count = rows;
          copy_walk(proof, before, rows);
        }
      }
    }
  }
  cdcl_free(p->sat);
  free(p->option);
  free(cells);
  free(g);
  return score;
}
