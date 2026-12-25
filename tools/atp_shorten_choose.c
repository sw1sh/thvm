// Choose lemmas, their paths and their order together. The pool holds the
// laws of the proof and the general laws behind stretches of its paths,
// also after moving independent rewrites out of the way or replacing two
// rewrites by two others.
// Each path may replace a piece by one or two rewrites with other laws.
enum { CHOOSE_GAP = 8, CHOOSE_PATHS = 256, CHOOSE_EDGES = 1 << 14, CHOOSE_FAR = 2 * TERMS };
enum { CHOOSE_CONFLICTS = 40000, CHOOSE_TRIES = 16, CHOOSE_ORDERS = 64, CHOOSE_TURNS = 16, CHOOSE_MIDS = 4 };
enum { CHOOSE_LAWS = 4096, CHOOSE_SPANS = 1 << 16 };

// Also replace two rewrites by two others. The larger pool can use up the
// conflicts before a shorter proof, so the smaller one goes first.
static int choose_wide;

typedef struct {
  CdclLit take;
  int     i, j, cost;
} ChooseEdge;

typedef struct {
  const Term *from, *to;
  int         law, save;
} ChooseSpan;

typedef struct {
  SwapPlan   plan;
  int        paths, n, laws, score, size, rows;
  int        law[CHOOSE_PATHS], gain[CHOOSE_PATHS], first[CHOOSE_PATHS + 1];
  CdclLit    on[MAX], before[MAX][MAX], cite[MAX][MAX], pair[MAX][MAX];
  CdclLit    start[CHOOSE_PATHS], paid[SWAP_COUNTER];
  Chain      path[CHOOSE_PATHS];
  ChooseEdge edge[CHOOSE_EDGES];
  int        orders, keys, spans, owner[CHOOSE_ORDERS * MAX], proved[CHOOSE_LAWS];
  uint64_t   key[CHOOSE_LAWS];
  Chain      order[CHOOSE_ORDERS * MAX];
  ChooseSpan span[CHOOSE_SPANS];
  Chain      pool[MAX], chosen[MAX];
} ChoosePlan;

// Equal up to the names of the variables and the direction.
static int choose_same(const Chain *a, const Chain *b) {
  const Term *x = a->t, *y = x + a->n, *u = b->t, *v = u + b->n;
  return (same_shape_law(x, y, u, v) && same_shape_law(u, v, x, y)) ||
         (same_shape_law(x, y, v, u) && same_shape_law(v, u, x, y));
}

// The same terms up to the names of the variables and the direction.
static int choose_alike(const Chain *a, const Chain *b) {
  for (int end = 0; a->n == b->n && end < 2; end++) {
    Byte to[FRESH] = {0}, from[FRESH] = {0};
    int  ok = 1;
    for (int j = 0; j <= a->n && ok; j++) {
      const Term *x = a->t + j, *y = b->t + (end ? b->n - j : j);
      ok = x->n == y->n;
      for (int i = 0; i < x->n && ok; i++) {
        Byte u = x->s[i], v = y->s[i];
        ok = !u == !v && (!to[u] || to[u] == v) && (!from[v] || from[v] == u);
        to[u] = v;
        from[v] = u;
      }
    }
    if (ok) {
      return 1;
    }
  }
  return 0;
}

// Exchange rewrites I and I + 1 if both rules also work the other way round.
static int choose_turn(Chain *v, int i) {
  int  x = v->rule[i], y = v->rule[i + 1];
  int  l = edits(v->t + i - 1, count, 26, left, ~(UINT64_C(1) << abs(y)));
  int  m = edits(v->t + i + 1, count, 52, right, ~(UINT64_C(1) << abs(x)));
  Term u;
  for (int a = 0; a < l; a++) {
    for (int b = 0; b < m; b++) {
      if (left[a].rule == y && right[b].rule == -x && join_edits(left + a, right + b, &u) &&
          !same(&u, v->t + i - 1) && !same(&u, v->t + i) && !same(&u, v->t + i + 1)) {
        v->t[i] = u;
        v->rule[i] = y;
        v->rule[i + 1] = x;
        return 1;
      }
    }
  }
  return 0;
}

static void choose_order_add(ChoosePlan *g, int p, const Chain *v, int first) {
  if (g->orders - first == (choose_wide ? CHOOSE_ORDERS : CHOOSE_TURNS)) {
    return;
  }
  for (int k = first; k < g->orders; k++) {
    if (choose_alike(g->order + k, v)) {
      return;
    }
  }
  g->owner[g->orders] = p;
  copy_chain(g->order + g->orders++, v);
}

// Two rewrites in a row can often go through another term. Such a path is as
// long, but its stretches differ. Prefer the smallest terms.
static void choose_others(ChoosePlan *g, int p, int first) {
  const Chain *r = g->path + p;
  uint64_t     hidden = UINT64_C(1) << g->law[p];
  for (int i = 1; i < r->n; i++) {
    int   l = edits(r->t + i - 1, count, 26, left, hidden);
    int   m = edits(r->t + i + 1, count, 52, right, hidden), n = 0, then[CHOOSE_MIDS];
    Chain mid = {0};
    for (int a = 0; a < l; a++) {
      for (int b = 0; b < m; b++) {
        Term u;
        if (!join_edits(left + a, right + b, &u) || same(&u, r->t + i - 1) || same(&u, r->t + i) ||
            same(&u, r->t + i + 1) || (n == CHOOSE_MIDS && u.n >= mid.t[n - 1].n)) {
          continue;
        }
        int at = 0, known = 0;
        for (int k = 0; k < n; k++) {
          known |= same(&u, mid.t + k);
          at += mid.t[k].n <= u.n;
        }
        if (known) {
          continue;
        }
        n += n < CHOOSE_MIDS;
        for (int k = n - 1; k > at; k--) {
          mid.t[k] = mid.t[k - 1];
          mid.rule[k] = mid.rule[k - 1];
          then[k] = then[k - 1];
        }
        mid.t[at] = u;
        mid.rule[at] = left[a].rule;
        then[at] = -right[b].rule;
      }
    }
    for (int k = 0; k < n; k++) {
      Chain v = *r;
      v.t[i] = mid.t[k];
      v.rule[i] = mid.rule[k];
      v.rule[i + 1] = then[k];
      choose_order_add(g, p, &v, first);
    }
  }
}

// Other rewrites can stand between the parts of a shared stretch. Move
// each rewrite of a path as far as it goes in both directions, and keep
// every order on the way. The path itself comes first.
static void choose_orders(ChoosePlan *g) {
  for (int p = 0; p < g->paths && g->orders <= CHOOSE_ORDERS * (MAX - 1); p++) {
    const Chain *r = g->path + p;
    int first = g->orders;
    choose_order_add(g, p, r, first);
    for (int k = 1; k <= r->n; k++) {
      for (int up = 0; up < 2; up++) {
        Chain v = *r;
        for (int i = up ? k : k - 1; i >= 1 && i < v.n && choose_turn(&v, i); i += up ? 1 : -1) {
          choose_order_add(g, p, &v, first);
        }
      }
    }
    if (choose_wide) {
      choose_others(g, p, first);
    }
  }
}

// The most rewrites that one use of law X saves in a row.
static int choose_save(const Chain *r, int x) {
  int save = 0;
  for (int i = 0; i < r->n; i++) {
    for (int j = r->n; j - i - 1 > save; j--) {
      if (valid(r->t + i, r->t + j, x) || valid(r->t + i, r->t + j, -x)) {
        save = j - i - 1;
      }
    }
  }
  return save;
}

// The orders of a path share most of their terms. List each pair of terms
// once per law, with the rewrites that a direct step would save.
static int choose_longer(const void *a, const void *b) {
  const ChooseSpan *x = a, *y = b;
  return x->law != y->law ? x->law - y->law : y->save - x->save;
}

static void choose_spans(ChoosePlan *g) {
  int *seen = calloc(2 * CHOOSE_SPANS, sizeof(*seen));
  require(seen != NULL);
  for (int k = 0; k < g->orders; k++) {
    const Chain *r = g->order + k;
    for (int i = 0; i < r->n; i++) {
      for (int j = i + 2; j <= r->n && g->spans < CHOOSE_SPANS; j++) {
        ChooseSpan s = {r->t + i, r->t + j, g->law[g->owner[k]], j - i - 1};
        uint64_t   hash = UINT64_C(14695981039346656037) ^ (uint64_t)(s.law * MAX + s.save);
        for (int side = 0; side < 2; side++) {
          const Term *t = side ? s.to : s.from;
          for (int c = 0; c < t->n; c++) {
            hash = (hash ^ t->s[c]) * UINT64_C(1099511628211);
          }
        }
        int at = (int)(hash % (2 * CHOOSE_SPANS));
        for (; seen[at]; at = (at + 1) % (2 * CHOOSE_SPANS)) {
          const ChooseSpan *o = g->span + seen[at] - 1;
          if (o->law == s.law && o->save == s.save && same(o->from, s.from) && same(o->to, s.to)) {
            break;
          }
        }
        if (!seen[at]) {
          g->span[g->spans++] = s;
          seen[at] = g->spans;
        }
      }
    }
  }
  free(seen);
  qsort(g->span, g->spans, sizeof(*g->span), choose_longer);
}

// Rewrites saved by one use of the law in each row, less its own proof.
// A law that helps a single row is already part of that row.
static int choose_gain(const ChoosePlan *g, const Chain *v) {
  int gain = -v->n, uses = 0;
  copy_chain(proof + count, v);
  for (int k = 0; k < g->spans; k++) {
    const ChooseSpan *s = g->span + k;
    if (valid(s->from, s->to, count) || valid(s->from, s->to, -count)) {
      gain += s->save;
      uses++;
      while (k + 1 < g->spans && g->span[k + 1].law == s->law) {
        k++;
      }
    }
  }
  return uses > 1 ? gain : -1;
}

// Remember each law up to names and direction with its shortest proof.
static int choose_known(ChoosePlan *g, const Chain *v) {
  uint64_t key = UINT64_MAX;
  int      k = 0;
  for (int end = 0; end < 2; end++) {
    Byte     name[FRESH] = {0}, vars = 0;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (int side = 0; side < 2; side++) {
      const Term *t = v->t + (side == end ? 0 : v->n);
      for (int i = 0; i < t->n; i++) {
        Byte x = t->s[i];
        if (x && !name[x]) {
          name[x] = ++vars;
        }
        hash = (hash ^ name[x]) * UINT64_C(1099511628211);
      }
    }
    key = hash < key ? hash : key;
  }
  while (k < g->keys && g->key[k] != key) {
    k++;
  }
  if (k < g->keys && g->proved[k] <= v->n) {
    return 1;
  }
  if (k < CHOOSE_LAWS) {
    g->keys += k == g->keys;
    g->key[k] = key;
    g->proved[k] = v->n;
  }
  return 0;
}

static void choose_add(ChoosePlan *g, const Chain *v, int law, int gain) {
  if (g->paths < CHOOSE_PATHS) {
    g->law[g->paths] = law;
    g->gain[g->paths] = gain;
    copy_chain(g->path + g->paths++, v);
  }
}

// One path of each length is enough. More of them slow the solver down.
static void choose_path(ChoosePlan *g, const Chain *v, int law, int gain) {
  for (int k = 0; k < g->paths; k++) {
    if (g->law[k] == law && g->path[k].n == v->n && choose_same(g->path + k, v)) {
      return;
    }
  }
  choose_add(g, v, law, gain);
}

// Drop a child that no rewrite of the stretch touches. A rewrite of the
// whole term can also leave a child as it was, and then it has to stay.
static int choose_strip(Chain *v) {
  Chain       kept = *v;
  const Term *u = v->t;
  int         left_fixed = 1, right_fixed = 1, l = u->n > 1 ? span(u->s + 1) : 0;
  for (int j = 0; j <= v->n; j++) {
    const Term *t = v->t + j;
    if (t->n == 1) {
      return 0;
    }
    int k = span(t->s + 1), m = t->n - 1 - k;
    left_fixed &= k == l && !memcmp(t->s + 1, u->s + 1, k);
    right_fixed &= m == u->n - 1 - l && !memcmp(t->s + 1 + k, u->s + 1 + l, m);
  }
  if (!left_fixed && !right_fixed) {
    return 0;
  }
  for (int j = 0; j <= v->n; j++) {
    Term *t = kept.t + j;
    int   k = span(t->s + 1), from = left_fixed ? 1 + k : 1;
    t->n = left_fixed ? t->n - 1 - k : k;
    memmove(t->s, t->s + from, t->n);
    if (j && !valid(t - 1, t, v->rule[j])) {
      return 0;
    }
  }
  *v = kept;
  return 1;
}

// The most general law behind the rewrites from term I to term J.
static int choose_law(Chain *v, const Chain *r, int i, int j) {
  if (!lift_fragment(v, r, i, j)) {
    *v = *r;
    v->n = j - i;
    memmove(v->t, v->t + i, (v->n + 1) * sizeof(Term));
    memmove(v->rule + 1, v->rule + i + 1, v->n * sizeof(int));
  }
  while (choose_strip(v)) {
  }
  return v->n > 1 && !same(v->t, v->t + v->n);
}

// Another path to a lemma of the proof, or the first path to a new law.
static void choose_stretch(ChoosePlan *g, const Chain *r, int i, int j) {
  Chain v;
  if (!choose_law(&v, r, i, j)) {
    return;
  }
  for (int h = 1; h < count; h++) {
    if (choose_same(proof + h, &v)) {
      if (h > 1 && *proof[h].name == 'L') {
        choose_path(g, &v, h, 0);
      }
      return;
    }
  }
  if (choose_known(g, &v)) {
    return;
  }
  int gain = choose_gain(g, &v);
  if (gain >= 0) {
    choose_path(g, &v, 0, gain);
  }
}

// Offer another order of a path if a new law saves more in it than in the
// path itself.
static void choose_reorder(ChoosePlan *g, int rows) {
  Byte used[CHOOSE_ORDERS * MAX] = {0};
  for (int x = rows; x < count; x++) {
    int best = 0, top = 0;
    for (int k = 0; k < g->orders; k++) {
      if (!k || g->owner[k - 1] != g->owner[k]) {
        top = 0;
        used[k] = 1;
      }
      int save = choose_save(g->order + k, x);
      if (save > top) {
        top = save;
        best = k;
      }
      if (top && !used[best] && (k + 1 == g->orders || g->owner[k + 1] != g->owner[k])) {
        used[best] = 1;
        choose_add(g, g->order + best, g->law[g->owner[best]], 0);
      }
    }
  }
}

// A second proof of the same problem. Its new lemmas join the pool, and
// a law of both proofs gets both paths.
static Chain mate[MAX];
static int   mate_rows, mate_part;

static void choose_exchange(void) {
  for (int h = 1; h < count || h < mate_rows; h++) {
    Chain c = proof[h];
    proof[h] = mate[h];
    mate[h] = c;
  }
  int rows = count;
  count = mate_rows;
  mate_rows = rows;
}

static void choose_join(ChoosePlan *g) {
  int map[MAX] = {0, 1};
  for (int k = 2; k < mate_rows; k++) {
    Chain v;
    copy_chain(&v, mate + k);
    for (int j = 1; j <= v.n; j++) {
      int r = map[abs(v.rule[j])];
      v.rule[j] = valid(v.t + j - 1, v.t + j, r) ? r : -r;
    }
    int x = *v.name == 'L' ? 0 : lookup(v.name);
    for (int h = 2; h < count && !x; h++) {
      x = choose_same(proof + h, &v) ? h : 0;
    }
    if (!x && count == MAX - 1) {
      return;
    }
    if (!x || !choose_alike(proof + x, &v)) {
      choose_add(g, &v, x ? x : count, 0);
    }
    if (!x) {
      x = count;
      lift_insert(x, &v);
    }
    map[k] = x;
  }
}

static void choose_pool(ChoosePlan *g) {
  for (int h = 2; h < count; h++) {
    choose_path(g, proof + h, h, 0);
  }
  choose_join(g);
  int rows = count;
  choose_orders(g);
  choose_spans(g);
  for (int k = 0; k < g->orders; k++) {
    for (int i = 0; i < g->order[k].n; i++) {
      for (int j = i + 2; j <= g->order[k].n; j++) {
        choose_stretch(g, g->order + k, i, j);
      }
    }
  }
  // Add the new laws in order of their gain while there is room.
  for (;;) {
    int top = -1;
    for (int k = 0; k < g->paths; k++) {
      if (!g->law[k] && (top < 0 || g->gain[k] > g->gain[top])) {
        top = k;
      }
    }
    if (top < 0) {
      break;
    }
    for (int h = rows; h < count && !g->law[top]; h++) {
      if (choose_same(proof + h, g->path + top)) {
        g->law[top] = h;
      }
    }
    if (!g->law[top] && count < MAX - 1) {
      g->law[top] = count;
      lift_insert(count, g->path + top);
    }
    if (!g->law[top]) {
      g->law[top] = -1;
    }
  }
  choose_reorder(g, rows);
}

static CdclLit choose_before(const ChoosePlan *g, int x, int y) {
  return x < y ? g->before[x][y] : g->before[y][x] ^ 1u;
}

// A total order of the laws. The targets keep their places in it.
static void choose_order(ChoosePlan *g) {
  SwapPlan *p = &g->plan;
  int       target = 0;
  for (int x = 2; x < count; x++) {
    for (int y = x + 1; y < count; y++) {
      g->before[x][y] = swap_bit(p);
    }
  }
  for (int x = 2; x < count; x++) {
    for (int y = x + 1; y < count; y++) {
      for (int z = y + 1; z < count; z++) {
        CdclLit a = g->before[x][y], b = g->before[y][z], c = g->before[x][z];
        swap_imply(p, a, b, c);
        swap_imply(p, a ^ 1u, b ^ 1u, c ^ 1u);
      }
    }
    if (*proof[x].name != 'L') {
      if (target) {
        swap_imply(p, 1u, 1u, g->before[target][x]);
      }
      target = x;
    }
  }
}

static CdclLit choose_cite(ChoosePlan *g, int x, int h) {
  if (x == 1) {
    return 1u;
  }
  if (!g->cite[x][h]) {
    SwapPlan *p = &g->plan;
    CdclLit   c = g->cite[x][h] = swap_bit(p);
    swap_imply(p, c, 1u, g->on[x]);
    swap_imply(p, c, 1u, choose_before(g, x, h));
  }
  return g->cite[x][h];
}

static CdclLit choose_both(ChoosePlan *g, int x, int y, int h) {
  if (!g->pair[x][y]) {
    SwapPlan *p = &g->plan;
    CdclLit   c = g->pair[x][y] = swap_bit(p);
    swap_imply(p, c, 1u, choose_cite(g, x, h));
    swap_imply(p, c, 1u, choose_cite(g, y, h));
  }
  return g->pair[x][y];
}

// NEED[X] holds the laws that complete a replacement with X. Bit X of its
// own mask means that X alone is enough, and bit one stands for the axiom.
static void choose_edge(ChoosePlan *g, int h, int i, int j, int cost, uint64_t *need) {
  SwapPlan *p = &g->plan;
  CdclLit   clause[1 + MAX * MAX];
  uint64_t  alone = need[1];
  int       n = 0;
  for (int x = 2; x < count; x++) {
    alone |= need[x] & (UINT64_C(1) << x);
  }
  CdclLit take = swap_bit(p);
  clause[n++] = take ^ 1u;
  if (!(alone & 2u)) {
    for (int x = 2; x < count; x++) {
      if (alone >> x & 1) {
        clause[n++] = choose_cite(g, x, h);
        continue;
      }
      for (uint64_t m = need[x] & ~alone; m; m &= m - 1) {
        clause[n++] = choose_both(g, x, __builtin_ctzll(m), h);
      }
    }
    if (n == 1) {
      return;
    }
    p->ok = p->ok && cdcl_add_clause(p->sat, clause, (u32)n);
  }
  if (g->n == CHOOSE_EDGES) {
    p->ok = 0;
    return;
  }
  g->edge[g->n++] = (ChooseEdge){take, i, j, cost};
}

static void choose_edges(ChoosePlan *g, const Chain *r, int h, int i) {
  uint64_t hidden = UINT64_C(1) << h;
  int      l = edits(r->t + i, count, 26, left, hidden);
  for (int j = i + 1; j <= r->n && j <= i + CHOOSE_GAP; j++) {
    uint64_t need[MAX] = {0}, alone = 0;
    for (int x = 1; x < count; x++) {
      if (!(hidden >> x & 1) && (valid(r->t + i, r->t + j, x) || valid(r->t + i, r->t + j, -x))) {
        need[x] = UINT64_C(1) << x;
        alone |= need[x];
      }
    }
    choose_edge(g, h, i, j, 1, need);
    if (need[1]) {
      continue;
    }
    // A law that suffices alone makes every pair with it redundant.
    memset(need, 0, sizeof(need));
    int  m = edits(r->t + j, count, 52, right, hidden);
    Term u;
    for (int a = 0; a < l; a++) {
      for (int b = 0; b < m; b++) {
        int x = abs(left[a].rule), y = abs(right[b].rule);
        if (x > y) {
          int swap = x;
          x = y;
          y = swap;
        }
        if ((alone >> x | alone >> y | need[x] >> y) & 1) {
          continue;
        }
        if (join_edits(left + a, right + b, &u) && !same(&u, r->t + i) && !same(&u, r->t + j)) {
          need[x] |= UINT64_C(1) << y;
          if (x == 1 || x == y) {
            alone |= UINT64_C(1) << y;
          }
        }
      }
    }
    choose_edge(g, h, i, j, 2, need);
  }
}

// Price a path as the shortest distance plus its excess. At most one edge
// leaves a term, so the edges at a term share the bits for their excess.
static void choose_price(ChoosePlan *g, int at, const int *dist) {
  SwapPlan *p = &g->plan;
  int       end = g->n;
  swap_pay(p, g->start[at], dist[g->path[at].n]);
  for (int k = g->first[at]; k < end && p->ok; ) {
    int i = g->edge[k].i, from = p->n, top = 0;
    for (; k < end && g->edge[k].i == i; k++) {
      const ChooseEdge *e = g->edge + k;
      int               excess = dist[i] + e->cost - dist[e->j];
      for (; top < excess; top++) {
        CdclLit level = swap_bit(p);
        if (top) {
          swap_imply(p, level, 1u, p->paid[p->n - 1]);
        }
        swap_pay(p, level, 1);
      }
      if (excess) {
        swap_imply(p, e->take, 1u, p->paid[from + excess - 1]);
      }
    }
  }
}

static void choose_route(ChoosePlan *g, int at) {
  SwapPlan    *p = &g->plan;
  const Chain *r = g->path + at;
  int          h = g->law[at], dist[TERMS] = {0};
  CdclLit      active[TERMS];
  g->first[at] = g->n;
  for (int i = 0; i <= r->n; i++) {
    active[i] = swap_bit(p);
    dist[i] = i ? CHOOSE_FAR : 0;
  }
  g->start[at] = active[0];
  if (h < 0) {
    return;
  }
  memset(g->pair, 0, sizeof(g->pair));
  for (int i = 0; i < r->n && p->ok; i++) {
    CdclLit clause[2 * CHOOSE_GAP + 1] = {active[i] ^ 1u};
    int     n = 1, k = g->n;
    if (dist[i] < CHOOSE_FAR) {
      choose_edges(g, r, h, i);
    }
    for (; k < g->n; k++) {
      const ChooseEdge *e = g->edge + k;
      clause[n++] = e->take;
      swap_imply(p, e->take, 1u, active[e->j]);
      if (dist[e->j] > dist[i] + e->cost) {
        dist[e->j] = dist[i] + e->cost;
      }
    }
    p->ok = p->ok && cdcl_add_clause(p->sat, clause, (u32)n);
  }
  if (dist[r->n] < CHOOSE_FAR) {
    choose_price(g, at, dist);
  } else {
    swap_imply(p, active[0], 1u, 0u);
  }
}

static void choose_build(ChoosePlan *g) {
  SwapPlan *p = &g->plan;
  require(swap_bit(p) == 0u);
  p->ok = cdcl_add_clause(p->sat, (CdclLit[]){1u}, 1u);
  for (int h = 2; h < count; h++) {
    g->on[h] = *proof[h].name == 'L' ? swap_bit(p) : 1u;
  }
  choose_order(g);
  for (int k = 0; k < g->paths && p->ok; k++) {
    choose_route(g, k);
  }
  g->first[g->paths] = g->n;
  for (int h = 2; h < count && p->ok; h++) {
    CdclLit clause[CHOOSE_PATHS + 1] = {g->on[h] ^ 1u};
    int     n = 1;
    for (int k = 0; k < g->paths; k++) {
      if (g->law[k] == h) {
        clause[n++] = g->start[k];
      }
    }
    p->ok = cdcl_add_clause(p->sat, clause, (u32)n);
  }
}

// Rewrite A to B in one or two steps with the rows in front of row ID.
static int choose_hop(const Term *a, const Term *b, int id, int cost, WalkHit *pick) {
  *pick = (WalkHit){0};
  if (cost == 2) {
    return middle(a, b, id, NULL, 0, 1, pick) != 0;
  }
  for (int x = 1; x < id && !pick->x; x++) {
    pick->x = valid(a, b, x) ? x : valid(a, b, -x) ? -x : 0;
  }
  return pick->x != 0;
}

// The model fixes the laws and their order. Among all paths they allow,
// take the one with the fewest rewrites and then the smallest terms.
static int choose_replay(const ChoosePlan *g, int at, int id) {
  static struct {
    int     steps, size, from;
    WalkHit pick;
  } hop[TERMS];
  const Chain *r = g->path + at;
  Chain       *c = proof + id;
  int          back[TERMS], n = 0;
  for (int i = 0; i <= r->n; i++) {
    hop[i].steps = i ? CHOOSE_FAR : 0;
    hop[i].size = 0;
  }
  for (int k = g->first[at]; k < g->first[at + 1]; k++) {
    const ChooseEdge *e = g->edge + k;
    int     steps = hop[e->i].steps + e->cost, size = hop[e->i].size + r->t[e->i].n;
    WalkHit pick;
    if (hop[e->i].steps >= CHOOSE_FAR || steps > hop[e->j].steps ||
        (steps == hop[e->j].steps && size >= hop[e->j].size) ||
        !choose_hop(r->t + e->i, r->t + e->j, id, e->cost, &pick)) {
      continue;
    }
    size += e->cost == 2 ? pick.mid.n : 0;
    if (steps < hop[e->j].steps || size < hop[e->j].size) {
      hop[e->j].steps = steps;
      hop[e->j].size = size;
      hop[e->j].from = e->i;
      hop[e->j].pick = pick;
    }
  }
  if (hop[r->n].steps >= TERMS) {
    return 0;
  }
  for (int j = r->n; j; j = hop[j].from) {
    back[n++] = j;
  }
  c->n = c->walk_id = 0;
  c->t[0] = r->t[0];
  while (n) {
    int            j = back[--n];
    const WalkHit *pick = &hop[j].pick;
    c->rule[++c->n] = pick->x;
    if (pick->y) {
      c->t[c->n] = pick->mid;
      c->rule[++c->n] = pick->y;
    }
    c->t[c->n] = r->t[j];
  }
  return 1;
}

static int choose_rebuild(const ChoosePlan *g, const Byte *model) {
  char name[MAX][12];
  int  row[MAX] = {0}, laws = count;
  for (int h = 2; h < laws; h++) {
    int place = 2;
    for (int x = 2; x < laws; x++) {
      place += x != h && swap_on(model, choose_before(g, x, h));
    }
    row[place] = h;
    memcpy(name[h], proof[h].name, sizeof(name[h]));
  }
  count = 2;
  for (int k = 2; k < laws; k++) {
    int h = row[k], at = 0;
    if (!swap_on(model, g->on[h])) {
      continue;
    }
    while (at < g->paths && (g->law[at] != h || !swap_on(model, g->start[at]))) {
      at++;
    }
    if (at == g->paths || !choose_replay(g, at, count)) {
      return 0;
    }
    memcpy(proof[count++].name, name[h], sizeof(name[h]));
  }
  return 1;
}

// Replay the proposal and keep it if it has fewer rewrites, or as many
// rewrites and smaller terms.
static void choose_keep(ChoosePlan *g, const Byte *model) {
  copy_walk(proof, g->pool, g->laws);
  count = g->laws;
  if (!choose_rebuild(g, model)) {
    return;
  }
  check_chains();
  compact(0);
  erase_loops();
  int score = lighten();
  orient_inputs(0);
  int size = area();
  if (score < g->score || (score == g->score && size < g->size)) {
    g->score = score;
    g->size = size;
    g->rows = count;
    copy_walk(g->chosen, proof, count);
  }
}

// The next proposal has to use a different set of laws.
static void choose_other(ChoosePlan *g, const Byte *model) {
  SwapPlan *p = &g->plan;
  CdclLit   clause[MAX];
  int       n = 0;
  for (int h = 2; h < g->laws; h++) {
    if (g->on[h] != 1u) {
      clause[n++] = g->on[h] ^ (CdclLit)swap_on(model, g->on[h]);
    }
  }
  p->ok = p->ok && cdcl_add_clause(p->sat, clause, (u32)n);
}

// Lower the bound until no choice within the pool has fewer rewrites.
// Then compare other sets of laws with the same number of rewrites.
static void choose_solve(ChoosePlan *g) {
  SwapPlan *p = &g->plan;
  int       low = g->score, tie = 0, tries = CHOOSE_TRIES;
  CdclLit  *limit = calloc(low + 2, sizeof(*limit));
  if (limit && p->ok && p->n * low <= 4 * SWAP_COUNTER) {
    limit[0] = 1u;
    swap_counter(p, limit, low + 1);
    while (p->ok && tries && p->sat->conflicts < CHOOSE_CONFLICTS) {
      CdclLit bound = limit[low + tie] ^ 1u;
      if (cdcl_solve(p->sat, &bound, 1u, CHOOSE_CONFLICTS - p->sat->conflicts) != 1) {
        if (tie++) {
          break;
        }
        continue;
      }
      const Byte *model = (const Byte *)p->sat->model;
      choose_keep(g, model);
      if (tie) {
        tries--;
        choose_other(g, model);
        for (u32 v = 0; v < p->sat->nvars; v++) {
          p->sat->phase[v] = draw() & 1u;
        }
        continue;
      }
      int cost = 0;
      for (int k = 0; k < p->n; k++) {
        cost += swap_on(model, p->paid[k]);
      }
      low = cost < g->score ? cost : g->score;
    }
  }
  free(limit);
}

// Propose random sets of laws that differ from the input and cost at most
// choose_vary - 1 more rewrites, and keep the best of three.
static int choose_vary;

static void choose_random(ChoosePlan *g) {
  enum { TRIES = 3, CONFLICTS = 8000 };
  SwapPlan *p = &g->plan;
  int       old = g->score, top = old + choose_vary, n = 0;
  CdclLit  *limit = calloc(top + 1, sizeof(*limit)), clause[MAX];
  if (limit && p->ok && p->n * old <= 4 * SWAP_COUNTER) {
    limit[0] = 1u;
    swap_counter(p, limit, top);
    for (int h = 2; h < g->laws; h++) {
      if (g->on[h] != 1u) {
        clause[n++] = g->on[h] ^ (CdclLit)(h < g->rows);
      }
    }
    p->ok = p->ok && cdcl_add_clause(p->sat, clause, (u32)n);
    g->score = top;
    for (int k = 0; k < TRIES && p->ok; k++) {
      CdclLit bound = limit[top] ^ 1u;
      for (u32 v = 0; v < p->sat->nvars; v++) {
        p->sat->phase[v] = !(draw() & 3u);
      }
      if (cdcl_solve(p->sat, &bound, 1u, CONFLICTS) != 1) {
        break;
      }
      const Byte *model = (const Byte *)p->sat->model;
      choose_keep(g, model);
      choose_other(g, model);
    }
    g->score = g->score == top ? old : g->score;
  }
  free(limit);
}

static int choose_once(int score) {
  ChoosePlan *g = calloc(1, sizeof(*g));
  if (!g || count + 1 >= MAX) {
    free(g);
    return score;
  }
  exact_cap = 1;
  // The last term of a row does not count, so begin at the shorter side.
  orient_inputs(0);
  g->score = score;
  g->size = area();
  g->rows = count;
  copy_walk(g->chosen, proof, count);
  // The solver finds a shorter proof much sooner from the longer one.
  if (mate_rows && !mate_part) {
    choose_exchange();
  }
  g->plan.paid = g->paid;
  g->plan.sat = cdcl_new();
  g->plan.ok = g->plan.sat != NULL;
  if (g->plan.ok) {
    g->plan.sat->mem_limit = (u64)1 << 27;
    choose_pool(g);
    g->laws = count;
    copy_walk(g->pool, proof, count);
    choose_build(g);
    if (choose_vary) {
      choose_random(g);
    } else {
      choose_solve(g);
    }
  }
  score = g->score;
  count = g->rows;
  copy_walk(proof, g->chosen, count);
  cdcl_free(g->plan.sat);
  free(g);
  return score;
}

static int choose_search(int score) {
  if (choose_vary) {
    choose_wide = draw() & 1;
    return choose_once(score);
  }
  int next = choose_once(score);
  if (!mate_rows && next == score) {
    choose_wide = 1;
    next = choose_once(score);
    choose_wide = 0;
  }
  return next;
}

// Read the second proof and keep the shorter one in front.
static int choose_mate(const char *file, int score) {
  int other = 0;
  mate_rows = count;
  copy_walk(mate, proof, count);
  memset(proof, 0, sizeof(proof));
  count = 0;
  require(freopen(file, "r", stdin) != NULL);
  read_proof();
  // A proof of commutativity alone can replace that part of a whole proof.
  mate_part = !commute && lookup("TC");
  if (mate_part) {
    check_axiom();
    choose_exchange();
    return score;
  }
  check_problem();
  for (int h = 2; h < count; h++) {
    other += proof[h].n;
  }
  if (other < score) {
    return other;
  }
  choose_exchange();
  return score;
}
