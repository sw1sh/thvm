// In reroute and lighten only chain interiors change. Compaction may
// drop equations, never reorder the survivors. Keep the initial numbers
// on cached edits and translate the surviving rules at each commit.
enum { ROW_CACHE = 128, ROW_BYTES = 512 * 1024, ROW_TERMS = 8192, ROW_PAIRS = 65536 };
typedef struct {
  int key, top, n, blocks;
  Edit *v;
  uint64_t *prefix, *suffix;
} RowEdits;
typedef struct {
  uint64_t covered;
  uint16_t a, b;
  int single;
} RowMiss;

static struct {
  RowEdits list[ROW_CACHE];
  RowMiss misses[ROW_PAIRS];
  Term terms[ROW_TERMS];
  int active, used, pos[MAX];
  uint64_t before[MAX];
} route_cache;

static uint64_t row_mask(uint64_t rules) {
  uint64_t set = 0;
  for (; rules; rules &= rules - 1) {
    set |= UINT64_C(1) << proof[__builtin_ctzll(rules)].walk_id;
  }
  return set;
}

static void row_order(void) {
  memset(route_cache.pos, 0, sizeof(route_cache.pos));
  uint64_t set = 0;
  for (int i = 1; i < count; i++) {
    route_cache.before[i] = set;
    route_cache.pos[proof[i].walk_id] = i;
    set |= UINT64_C(1) << proof[i].walk_id;
  }
}

static void begin_rows(void) {
  route_cache.active = 1;
  route_cache.used = 0;
  memset(route_cache.misses, 0, sizeof(route_cache.misses));
  for (int i = 0; i < ROW_TERMS; i++) {
    route_cache.terms[i].n = 0;
  }
  for (int i = 1; i < count; i++) {
    proof[i].walk_id = i;
  }
  row_order();
}

static void end_rows(void) {
  route_cache.active = 0;
  for (int i = 0; i < ROW_CACHE; i++) {
    free(route_cache.list[i].v);
    free(route_cache.list[i].prefix);
    route_cache.list[i] = (RowEdits){0};
  }
}

static int term_slot(const Term *t, Term *table, int *used, int capacity) {
  uint32_t hash = 0;
  for (int i = 0; i < t->n; i++) {
    hash = 33 * hash + t->s[i];
  }
  int k = (hash ^ (hash >> 16)) % capacity;
  while (table[k].n && !same(t, table + k)) {
    k = (k + 1) % capacity;
  }
  if (!table[k].n) {
    if (*used >= 3 * capacity / 4) {
      return 0;
    }
    table[k] = *t;
    (*used)++;
  }
  return k + 1;
}

static int row_key(const Term *t) {
  return term_slot(t, route_cache.terms, &route_cache.used, ROW_TERMS);
}

static RowEdits *row_edits(int key, int id, const RowEdits *pinned) {
  RowEdits *r = route_cache.list + key % ROW_CACHE;
  if (r == pinned && r->key != key) {
    r = route_cache.list + (key + 1) % ROW_CACHE;
  }
  int top = proof[id].walk_id;
  if (r->key == key && r->top >= top) {
    return r;
  }
  const Term *t = route_cache.terms + key - 1;
  int n = edits(t, id, 26, left, 0);
  int blocks = (n + 63) / 64;
  int words = (t->n + 1) * blocks;
  if (n * sizeof(Edit) + 2 * words * sizeof(uint64_t) > ROW_BYTES) {
    return NULL;
  }
  free(r->v);
  free(r->prefix);
  *r = (RowEdits){.n = n, .blocks = blocks, .top = top};
  if (n) {
    r->v = malloc(n * sizeof(Edit));
    r->prefix = calloc(2 * words, sizeof(uint64_t));
    if (!r->v || !r->prefix) {
      return NULL;
    }
    r->suffix = r->prefix + words;
    memcpy(r->v, left, n * sizeof(Edit));
    for (int i = 0; i < n; i++) {
      Edit *e = r->v + i;
      e->rule = walk_rule(e->rule);
      uint64_t bit = UINT64_C(1) << (i % 64);
      r->prefix[e->site * blocks + i / 64] |= bit;
      r->suffix[e->after * blocks + i / 64] |= bit;
    }
    for (int i = blocks; i < words; i++) {
      r->prefix[i] |= r->prefix[i - blocks];
      r->suffix[i] |= r->suffix[i - blocks];
    }
  }
  r->key = key;
  return r;
}

static int row_rule(int r) {
  return r > 0 ? route_cache.pos[r] : -route_cache.pos[-r];
}

// Fresh variables cannot change the rigid prefix or suffix.
static int fixed_overlap(const Edit *l, const Edit *r) {
  int n = l->pre < r->pre ? l->pre : r->pre;
  int k = l->post < r->post ? l->post : r->post;
  return !memcmp(l->t.s, r->t.s, n) && !memcmp(l->t.s + l->t.n - k, r->t.s + r->t.n - k, k);
}

// Rename the right edit apart only after both fixed regions agree.
static int row_join(const Edit *l, const Edit *r, Term *u) {
  if (!fixed_overlap(l, r)) {
    return 0;
  }
  if (r->pre == r->t.n) {
    return join_edits(l, r, u);
  }
  Edit right_copy = *r;
  for (int j = r->pre; j < r->t.n - r->post; j++) {
    Byte *v = right_copy.t.s + j;
    if (*v >= FRESH && *v < FRESH + 26) {
      *v += 26;
    }
  }
  return join_edits(l, &right_copy, u);
}

// A right edit leaves its prefix and suffix intact. Either must agree
// with the corresponding rigid region of the left edit wherever they
// overlap. The masks retain the original rule and position order.
static int row_middle(const Term *a, const Term *b, const RowEdits *lhs, const RowEdits *rhs,
                      int id, const Term *skip, uint64_t hidden, uint64_t *blocked, WalkHit *pick) {
  int pre = 0, post = 0, hits = 0;
  while (pre < a->n && pre < b->n && a->s[pre] == b->s[pre]) {
    pre++;
  }
  while (post < a->n && post < b->n && a->s[a->n - 1 - post] == b->s[b->n - 1 - post]) {
    post++;
  }
  for (int i = 0; i < lhs->n && rhs->n; i++) {
    const Edit *l = lhs->v + i;
    int x = row_rule(l->rule);
    if (!x || abs(x) >= id) {
      continue;
    }
    int p = pre < l->site ? pre : l->site;
    int s = post < l->after ? post : l->after;
    while (p < b->n && p < l->pre && l->t.s[p] == b->s[p]) {
      p++;
    }
    while (s < b->n && s < l->post && l->t.s[l->t.n - 1 - s] == b->s[b->n - 1 - s]) {
      s++;
    }
    // Only a disagreement constrains the other edit. Reaching a fresh
    // variable with no mismatch leaves the remaining context unknown.
    if (p == l->pre) {
      p = b->n;
    }
    if (s == l->post) {
      s = b->n;
    }
    const uint64_t *prefix = rhs->prefix + p * rhs->blocks;
    const uint64_t *suffix = rhs->suffix + s * rhs->blocks;
    for (int k = 0; k < rhs->blocks; k++) {
      for (uint64_t mask = prefix[k] & suffix[k]; mask; mask &= mask - 1) {
        const Edit *r = rhs->v + 64 * k + __builtin_ctzll(mask);
        Term t;
        if (!row_join(l, r, &t) || same(a, &t) || same(b, &t) || (skip && same(skip, &t))) {
          continue;
        }
        int y = -row_rule(r->rule);
        if (!y || abs(y) >= id) {
          continue;
        }
        uint64_t stop = hidden & ((UINT64_C(1) << abs(x)) | (UINT64_C(1) << abs(y)));
        if (stop) {
          *blocked |= stop;
        } else if (++hits == 1 || t.n < pick->mid.n) {
          pick->x = x;
          pick->y = y;
          pick->mid = t;
        }
      }
    }
  }
  return hits;
}

static int row_direct(const RowEdits *lhs, const Term *a, const Term *b, int id,
                      uint64_t hidden, uint64_t *blocked) {
  uint64_t checked = 0;
  for (int i = 0; i < lhs->n; i++) {
    const Edit *e = lhs->v + i;
    int r = abs(row_rule(e->rule));
    if (!r || r >= id || (checked & (UINT64_C(1) << r)) || e->pre > b->n || e->post > b->n ||
        memcmp(e->t.s, b->s, e->pre) || memcmp(e->t.s + e->t.n - e->post, b->s + b->n - e->post, e->post)) {
      continue;
    }
    checked |= UINT64_C(1) << r;
    int rule = valid(a, b, r) ? r : valid(a, b, -r) ? -r : 0;
    if (rule) {
      if (!(hidden & (UINT64_C(1) << r))) {
        return rule;
      }
      *blocked |= UINT64_C(1) << r;
    }
  }
  return 0;
}

// A miss persists when all participating rules are still blocked.
// A one-step segment only tested expansions, so its miss cannot rule
// out a direct replacement on a longer segment.
static int row_pick(const Term *a, const Term *b, int id, int len, uint64_t hidden,
                    const Term *skip, WalkHit *pick) {
  if (len >= 2 && b->n > (exact_cap ? term_limit : term_limit - 1)) {
    return -1;
  }
  int x = row_key(a), y = row_key(b);
  if (!x || !y) {
    return -1;
  }
  unsigned key = (x * 2654435761u + y * 2246822519u) % ROW_PAIRS;
  RowMiss *miss = route_cache.misses + key;
  uint64_t allowed = route_cache.before[id];
  if (!skip && miss->a == x && miss->b == y && (!miss->single || len == 1) &&
      !((allowed & ~row_mask(hidden)) & ~miss->covered)) {
    return 0;
  }
  const RowEdits *lhs = row_edits(x, id, NULL);
  if (!lhs) {
    return -1;
  }
  uint64_t blocked = 0;
  if (len >= 2 && (pick->x = row_direct(lhs, a, b, id, hidden, &blocked))) {
    return 1;
  }
  const RowEdits *rhs = row_edits(y, id, lhs);
  if (!rhs) {
    return -1;
  }
  if (row_middle(a, b, lhs, rhs, id, skip, hidden, &blocked, pick)) {
    return 1;
  }
  if (!skip) {
    *miss = (RowMiss){allowed & ~row_mask(blocked), x, y, len == 1};
  }
  return 0;
}
