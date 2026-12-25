#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

static unsigned comparisons, successes, skipped;

static int compare_pick(const Term *a, const Term *b, int id, int len, uint64_t hidden,
                        const Term *skip) {
  WalkHit want = {0}, got = {0};
  if (len >= 2) {
    for (int r = 1; r < id; r++) {
      if (!(hidden & (UINT64_C(1) << r)) && (valid(a, b, r) || valid(a, b, -r))) {
        want.x = valid(a, b, r) ? r : -r;
        break;
      }
    }
  }
  if (!want.x) {
    middle(a, b, id, skip, hidden, 1, &want);
  }
  uint32_t before = seed;
  int ok = row_pick(a, b, id, len, hidden, skip, &got);
  require(seed == before);
  if (ok < 0) {
    skipped++;
    return -1;
  }
  require(ok == !!want.x && got.x == want.x && got.y == want.y);
  require(!got.y || same(&got.mid, &want.mid));
  comparisons++;
  successes += ok;
  return ok;
}

static Term tree(const char *s) {
  Term t = {0};
  require(!*parse(s, &t));
  return t;
}

static void law(int i, const char *a, const char *b) {
  proof[i].n = 1;
  proof[i].t[0] = tree(a);
  proof[i].t[1] = tree(b);
}

static void check_scope(void) {
  Term a = tree("a"), b = tree("b"), ab = tree("(ab)"), ba = tree("(ba)");
  count = 6;
  law(1, "(ab)", "a");
  law(2, "(ba)", "a");
  law(3, "(ab)", "(ba)");
  law(4, "(ba)", "a");
  begin_rows();
  // a -> (a Y) and b -> (Y b) need independent fresh variables.
  require(!compare_pick(&a, &b, 3, 1, UINT64_C(1) << 2, NULL));
  require(compare_pick(&a, &b, 3, 1, 0, NULL) == 1);
  require(compare_pick(&a, &b, 5, 2, UINT64_C(1) << 2, NULL) == 1);
  require(compare_pick(&ab, &ba, 5, 2, 0, NULL) == 1);
  memmove(proof + 2, proof + 3, 3 * sizeof(Chain));
  count--;
  row_order();
  require(!compare_pick(&a, &b, 4, 1, UINT64_C(1) << 3, NULL));
  require(compare_pick(&a, &b, 4, 1, 0, NULL) == 1);
  require(compare_pick(&ab, &ba, 4, 2, 0, NULL) == 1);
  end_rows();
}

static void check_segment(void) {
  Term a = tree("a"), aa = tree("(aa)"), quad = tree("((aa)(aa))");
  count = 3;
  law(1, "(aa)", "a");
  begin_rows();
  require(!compare_pick(&aa, &a, 2, 1, 0, NULL));
  require(compare_pick(&aa, &a, 2, 2, 0, NULL) == 1);
  require(!compare_pick(&quad, &a, 2, 2, 0, &aa));
  require(compare_pick(&quad, &a, 2, 2, 0, NULL) == 1);
  end_rows();

  // A direct rewrite may end exactly at the boundary excluded from edits.
  term_limit = aa.n;
  exact_cap = 0;
  begin_rows();
  require(compare_pick(&a, &aa, 2, 2, 0, NULL) < 0);
  end_rows();
  exact_cap = 1;
  begin_rows();
  require(compare_pick(&a, &aa, 2, 2, 0, NULL) == 1);
  end_rows();
  term_limit = CAP;
  exact_cap = 0;
}

static void check_collision(void) {
  int keys[ROW_CACHE] = {0};
  Term seen[ROW_CACHE];
  int collided = 0;
  begin_rows();
  for (int i = 0; !collided && i <= ROW_CACHE; i++) {
    Term t = {.n = 3, .s = {0, 1 + i / 26, 1 + i % 26}};
    int key = row_key(&t), bucket = key % ROW_CACHE;
    if (keys[bucket]) {
      const RowEdits *p = row_edits(keys[bucket], 2, NULL);
      const RowEdits *q = row_edits(key, 2, p);
      require(p && q && p != q && p->key == keys[bucket] && q->key == key);
      compare_pick(seen + bucket, &t, 2, 1, 0, NULL);
      collided = 1;
    }
    keys[bucket] = key;
    seen[bucket] = t;
  }
  require(collided);
  end_rows();
}

static void random_term(Term *t, int n) {
  if (n <= 1) {
    t->s[t->n++] = 1u + draw() % 3u;
    return;
  }
  int a = 1u + draw() % (n - 1);
  t->s[t->n++] = 0u;
  random_term(t, a);
  random_term(t, n - a);
}

static Term random_tree(int bound) {
  Term t = {0};
  random_term(&t, 1 + draw() % bound);
  return t;
}

static Term random_edit(Term *t, int id) {
  int n = edits(t, id, 26, left, 0);
  if (!n) {
    return random_tree(7);
  }
  const Term *r = &left[draw() % n].t;
  const Byte *env[NVAR] = {0};
  Term u = {0};
  require(instance(r->s, env, &u));
  return u;
}

// A shared substitution must be empty again after a success and a failure.
static void check_bindings(void) {
  Term a = tree("((ab)a)"), b = tree("((cd)(cd))"), c = tree("((cc)d)");
  Term x = fresh(a, 26), y = fresh(b, 52), z = fresh(c, 52);
  for (int pass = 0; pass < 3; pass++) {
    const Byte *own[NVAR] = {0}, *other[NVAR] = {0};
    require(!unify(x.s, y.s, bindings()) == !unify(x.s, y.s, own));
    require(!unify(x.s, z.s, bindings()) == !unify(x.s, z.s, other));
    const Byte **env = bindings();
    for (int i = 0; i < NVAR; i++) {
      require(!env[i]);
    }
  }
}

// Signatures updated below a rewritten position equal those of the whole term.
static int check_signatures(const Term *t, int id) {
  int n = edits(t, id, 26, left, 0);
  for (int j = 0; j < n; j++) {
    Edit whole = {0};
    signature(&whole, left[j].t.s, 1);
    require(whole.fixed == left[j].fixed && whole.leaf == left[j].leaf);
    require(whole.odd == left[j].odd && whole.second == left[j].second);
    // The rest after the rigid prefix is this many whole subterms.
    const Byte *rest = left[j].t.s + left[j].pre;
    for (int m = left[j].open + 1; m; m--) {
      rest += span(rest);
    }
    require(rest == left[j].t.s + left[j].t.n);
  }
  return n;
}

static void random_laws(int rows) {
  count = rows;
  for (int i = 1; i < count; i++) {
    proof[i].n = 1;
    proof[i].t[0] = random_tree(4);
    proof[i].t[1] = random_tree(5);
  }
}

static void check_random(void) {
  int signatures = 0;
  seed = 1692394;
  for (int p = 0; p < 8; p++) {
    int rows = 9 + draw() % 23;
    term_limit = p % 3 ? 17 + draw() % (CAP - 16) : CAP;
    exact_cap = p & 1;
    random_laws(rows);
    for (int k = 0; k < 12; k++) {
      Term a = random_tree(11);
      signatures += check_signatures(&a, count);
    }
    begin_rows();
    for (int pass = 0; pass < 3; pass++) {
      for (int k = 0; k < 48; k++) {
        Term a = random_tree(11);
        int id = 2 + draw() % (count - 2);
        Term mid = random_edit(&a, id);
        Term b = k % 3 == 2 ? random_tree(10) : k % 3 ? mid : random_edit(&mid, id);
        uint64_t hidden = (UINT64_C(1) << id) - 2;
        uint64_t mask = hidden & draw();
        compare_pick(&a, &b, id, 1, mask, NULL);
        compare_pick(&a, &b, id, 3, mask, NULL);
        compare_pick(&a, &b, id, 2, 0, &mid);
        compare_pick(&a, &b, id, 3, 0, NULL);
        compare_pick(&a, &b, id, 3, hidden, NULL);
        compare_pick(&a, &b, id, 2, mask & draw(), NULL);
        compare_pick(&b, &a, id, 2, mask, NULL);
      }
      int drop = 1 + draw() % (count - 2);
      memmove(proof + drop, proof + drop + 1, (count - drop - 1) * sizeof(Chain));
      count--;
      row_order();
    }
    end_rows();
  }
  require(signatures > 1000);
  term_limit = CAP;
  exact_cap = 0;
}

// Append a chain of random rewrites with the laws in front of it. It goes
// back and forth once, so it has a shortcut of two rewrites.
static void random_chain(void) {
  Chain *c = proof + count;
  c->n = 0;
  c->t[0] = random_tree(6);
  for (int k = 0; k < 60 && c->n < 3; k++) {
    Term u = random_edit(c->t + c->n, count);
    int  r = u.n <= 21 && !same(&u, c->t + c->n) ? face(c->t + c->n, &u, count) : 0;
    if (r) {
      c->t[++c->n] = u;
      c->rule[c->n] = r;
    }
  }
  if (c->n < 2) {
    return;
  }
  memmove(c->t + 3, c->t + 1, c->n * sizeof(Term));
  memmove(c->rule + 3, c->rule + 1, c->n * sizeof(int));
  c->t[2] = c->t[0];
  c->rule[2] = -c->rule[1];
  c->n += 2;
  count++;
}

// No edit at an unmarked site can lead directly or by one more rewrite
// to another term of its row.
static long check_marked(const Chain *r, const Neighbors *cache, int id) {
  long skips = 0;
  for (int s = 0; s <= r->n; s++) {
    int n = edits(r->t + s, id, 26, left, 0);
    for (int i = 0; i < n; i++) {
      if (cache[s].marked[left[i].site]) {
        continue;
      }
      skips++;
      for (int e = 0; e <= r->n; e++) {
        const Byte *env[NVAR] = {0};
        require(e == s || !unify(left[i].t.s, r->t[e].s, env));
        for (int j = 0; abs(e - s) >= 2 && j < cache[e].n; j++) {
          Term u;
          require(!join_edits(left + i, cache[e].v + j, &u));
        }
      }
    }
  }
  return skips;
}

// The masks of matching contexts only save time. Without them the search
// finds the same shortcuts, and every shortcut replays.
static int check_shortcuts(const Chain *r, Neighbors *cache, int id) {
  Route     path[TERMS], plain[TERMS];
  uint64_t *saved[TERMS];
  int       hits = 0, changed = shortcuts(path, r, cache, id);
  for (int j = 0; j <= r->n; j++) {
    saved[j] = cache[j].contexts;
    cache[j].contexts = NULL;
  }
  require(shortcuts(plain, r, cache, id) == changed);
  for (int j = 0; j <= r->n; j++) {
    cache[j].contexts = saved[j];
  }
  for (int j = 0; j < r->n; j++) {
    const Route *p = path + j, *q = plain + j;
    require(p->next == q->next && p->cost == q->cost && p->first == q->first && p->second == q->second);
    // The numbers leave room for the trial law in front of row ID.
    int x = p->first, y = p->second;
    x -= abs(x) > id ? (x > 0 ? 1 : -1) : 0;
    y -= abs(y) > id ? (y > 0 ? 1 : -1) : 0;
    if (y) {
      require(same(&p->mid, &q->mid));
      require(valid(r->t + j, &p->mid, x) && valid(&p->mid, r->t + p->next, y));
      hits++;
    } else {
      require(valid(r->t + j, r->t + p->next, x));
    }
  }
  return hits;
}

static void check_random_chains(void) {
  static Neighbors cache[MAX][TERMS];
  long             skips = 0;
  int              hits = 0;
  seed = 5881;
  for (int p = 0; p < 12; p++) {
    random_laws(5 + draw() % 4);
    int laws = count;
    random_chain();
    random_chain();
    memset(cache, 0, sizeof(cache));
    neighbors(cache);
    for (int h = laws; h < count; h++) {
      skips += check_marked(proof + h, cache[h], h);
      for (int id = 1; id < h; id++) {
        hits += check_shortcuts(proof + h, cache[h], id);
      }
    }
    for (int h = 2; h < count; h++) {
      for (int j = 0; j <= proof[h].n; j++) {
        free(cache[h][j].v);
        free(cache[h][j].index);
      }
    }
  }
  require(skips > 0 && hits > 0);
  printf("verified %d shortcuts, %ld edits skipped\n", hits, skips);
}

int main(void) {
  check_scope();
  check_segment();
  check_collision();
  check_bindings();
  check_random();
  check_random_chains();
  require(comparisons > 100 && successes > 20);
  printf("verified %u indexed choices, %u hits, %u fallbacks\n", comparisons, successes, skipped);
  return 0;
}
