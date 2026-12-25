#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

static void check_bindings(void) {
  const Byte *env[NVAR] = {0};
  const Byte  pat[] = {0, 1, 0, 2, 1};
  const Byte  match_ok[] = {0, 0, 1, 2, 0, 3, 0, 1, 2};
  const Byte  mismatch[] = {0, 0, 1, 2, 0, 3, 0, 1, 3};
  require(match(pat, match_ok, env));
  require(env[1] == match_ok + 1 && env[2] == match_ok + 5);
  require(!match(pat, mismatch, env));

  const Byte a[] = {0, 27, 0, 27, 4};
  const Byte b[] = {0, 0, 1, 2, 0, 0, 1, 53, 4};
  Term result = {0};
  memset(env, 0, sizeof(env));
  require(unify(a, b, env) && instance(a, env, &result));
  require(result.n == 9 && !memcmp(result.s, (Byte[]){0, 0, 1, 2, 0, 0, 1, 2, 4}, 9));
  memset(env, 0, sizeof(env));
  require(!unify((Byte[]){0, 27, 27}, (Byte[]){0, 53, 0, 53, 1}, env));
}

static void check_suffix(void) {
  Edit a = {0}, b = {0};
  Term x = {.n = 5, .s = {0, 27, 0, 1, 2}};
  Term y = {.n = 7, .s = {0, 0, 3, 4, 0, 1, 2}};
  suffix(&a, &x);
  suffix(&b, &y);
  require(!conflicts(&a, &b));
  y.s[5] = 5;
  suffix(&b, &y);
  require(conflicts(&a, &b));
  x.s[4] = 28;
  suffix(&a, &x);
  require(!conflicts(&a, &b));
}

static void check_failed_laws(void) {
  static Mining m;
  Chain c = {.n = 2};
  parse("(ab)", c.t);
  parse("(ca)", c.t + 2);
  unsigned key = law_bucket(&c);
  require(!failed_law(&m, &c, key, 3));
  remember_failure(&m, &c, key, 3);
  require(failed_law(&m, &c, key, 3));
  require(!failed_law(&m, &c, key, 2));
  Chain d = {.n = 1};
  parse("(zx)", d.t);
  parse("(xy)", d.t + 1);
  require(law_bucket(&d) == key && failed_law(&m, &d, key, 4));
  // The same tree shapes with two variables identified need a fresh test.
  d.t[1].s[2] = d.t[0].s[1];
  require(law_bucket(&d) == key && !failed_law(&m, &d, key, 4));
  remember_failure(&m, &d, key, 2);
  require(!failed_law(&m, &c, key, 2));
  require(failed_law(&m, &c, key, 3));
  require(failed_law(&m, &d, key, 2));
  // The same proof can be mined again with a wider set of permitted moves.
  exchange_single = 1;
  require(!failed_law(&m, &c, key, 3));
  remember_failure(&m, &c, key, 3);
  require(failed_law(&m, &c, key, 3));
  exchange_rank = 1;
  require(!failed_law(&m, &c, key, 3));
  exchange_rank = exchange_single = 0;
  peak_limit = 1;
  require(!failed_law(&m, &c, key, 3));
  peak_limit = 0;
  exact_cap = 1;
  require(!failed_law(&m, &c, key, 3));
  exact_cap = 0;
  term_limit--;
  require(!failed_law(&m, &c, key, 3));
  term_limit++;
  require(failed_law(&m, &c, key, 3));
}

static void check_widths(const Term *t, int upto) {
  uint16_t width[CAP];
  subtree_widths(t, width);
  for (int i = 0; i < t->n; i++) {
    require(width[i] == span(t->s + i));
    for (int k = 1; k < upto; k++) {
      for (int side = 0; side <= proof[k].n; side += proof[k].n) {
        const Byte *a[FRESH] = {0}, *b[FRESH] = {0};
        const Byte *p = proof[k].t[side].s;
        int ok = match(p, t->s + i, a);
        require(ok == match_at(p, t->s + i, b, t->s, width));
        if (ok) {
          for (int j = 1; j < FRESH; j++) { require(a[j] == b[j]); }
        }
      }
    }
  }
}

// Edits built without a rigid prefix still compare their whole terms.
static void check_plain_edits(void) {
  Edit a = {.rule = 1}, b = {.rule = 2};
  Term t;
  parse("(ab)", &a.t);
  parse("(ab)", &b.t);
  require(join_edits(&a, &b, &t) && same(&t, &a.t));
  b.t.s[2] = 1;
  require(!join_edits(&a, &b, &t));
  b.t.s[2] = FRESH + 26;
  require(join_edits(&a, &b, &t) && same(&t, &a.t));
}

static void check_queries(void) {
  IndexBlock block = {0};
  for (int i = 0; i < 64; i++) {
    Edit e = {.fixed = UINT64_C(1) << (1 + i % 63)};
    e.leaf = i % 2 ? e.fixed : 0;
    e.odd = i % 3 ? e.leaf : 0;
    e.second = i % 5 ? e.leaf : 0;
    index_edit(&block, i, &e);
  }
  Edit e = {.fixed = UINT64_MAX - 1, .leaf = UINT64_MAX - 1};
  IndexQuery query;
  for (;;) {
    query_keys(&query, &e, e.fixed);
    for (int n = 1; n <= 64; n++) {
      require(query_mask(&block, first_bits(n), &query) == compatible_edits(&block, n, &e));
    }
    if (!e.fixed) {
      break;
    }
    e.fixed &= e.fixed - 1;
  }
}

static void check_dominance(void) {
  static Frontier rows[MAX];
  uint64_t x = 1u << 2, y = 1u << 3, z = 1u << 4;
  Choice a = {y | z, 0, 3}, b = {x, 0, 8};
  offer(rows + 3, x, 2, 0);
  offer(rows + 4, y, 3, 0);
  require(!dominates(NULL, a, b));
  require(dominates(rows, a, b));
  b.cost--;
  require(!dominates(rows, a, b));
  b.cost++;
  b.need = 0;
  require(!dominates(rows, a, b));

  // Ten independent choices exceed 512 subsets. Each lemma costs
  // two steps to prove and replaces four steps with one citation.
  memset(rows, 0, sizeof(rows));
  count = 22;
  for (int h = 2; h < 12; h++) {
    *proof[h].name = 'L';
    *proof[h + 10].name = 'T';
    offer(rows + h, 0, 2, 0);
    offer(rows + h + 10, 0, 4, 0);
    offer(rows + h + 10, UINT64_C(1) << h, 1, 0);
  }
  truncated = 0;
  Choice first = select_rows(rows, 0, 0);
  require(truncated && first.cost > 30);
  truncated = 0;
  Choice retry = select_rows(rows, 0, 1);
  require(!truncated && retry.cost == 30);
  memset(proof, 0, sizeof(proof));
  count = 0;
}

static void check_direct_span(void) {
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  proof[2].n = 2;
  parse("((aa)(aa))", proof[2].t);
  proof[2].t[1] = proof[1].t[0];
  proof[2].t[2] = proof[1].t[1];
  proof[2].rule[1] = proof[2].rule[2] = 1;
  Chain row = {.n = 2, .rule = {0, 1, 1}};
  parse("(((bb)(bb))c)", row.t);
  parse("((bb)c)", row.t + 1);
  parse("(bc)", row.t + 2);
  Neighbors cache[3] = {0};
  Route path[3];
  for (int pass = 0; pass < 3; pass++) {
    for (int s = 0; s <= row.n; s++) {
      subtree_widths(row.t + s, cache[s].width);
      check_widths(row.t + s, 3);
      if (s && pass < 2) {
        require(valid(row.t + s - 1, row.t + s, row.rule[s]));
      }
    }
    int saved = shortcuts(path, &row, cache, 2);
    if (pass == 2) {
      require(!saved && path[0].next == 1);
    } else {
      require(saved == 1 && path[0].next == 2 && !path[0].second);
      require(path[0].first == (pass ? -2 : 2));
      Term tmp = row.t[0];
      row.t[0] = row.t[2];
      row.t[2] = tmp;
      row.rule[1] = row.rule[2] = -row.rule[1];
    }
    if (pass == 1) {
      row.t[2].s[1] = 4;
    }
  }
  proof[1] = (Chain){0};
  proof[2] = (Chain){0};
}

static void check_exchange_misses(void) {
  static Neighbors cache[MAX][TERMS];
  Chain row = {.n = 2, .rule = {0, 2, 2}};
  parse("((((aa)(aa))((aa)(aa)))(((aa)(aa))((aa)(aa))))", row.t);
  parse("(((aa)(aa))((aa)(aa)))", row.t + 1);
  parse("((aa)(aa))", row.t + 2);
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  proof[2] = proof[1];
  proof[3] = row;
  Chain trial = {.n = 1};
  trial.t[0] = row.t[0];
  trial.t[1] = proof[1].t[1];
  count = 4;
  exchange_rank = 1;
  exchange_cache = calloc(1u, sizeof *exchange_cache);
  require(exchange_cache != NULL);
  Route path[3];
  uint64_t covered = 0;
  for (int pass = 0; pass < 3; pass++) {
    if (pass == 2) {
      // A new rule on the other side can now meet the trial at a.
      proof[2].t[0] = row.t[2];
      row.rule[1] = row.rule[2] = 1;
      proof[3] = row;
    }
    neighbors(cache);
    int id = pass == 2 ? 3 : 2;
    Chain save = proof[id];
    proof[id] = trial;
    exchange_cache->trial = exchange_law(&trial);
    ExchangeMiss *p = exchange_miss(cache[3]);
    require(p && p->covered == covered);
    int changed = shortcuts(path, &row, cache[3], id);
    if (pass == 2) {
      require(changed && path[0].next == 2 && path[0].second);
      require(valid(row.t, &path[0].mid, path[0].first));
      require(valid(&path[0].mid, row.t + 2, path[0].second));
    } else {
      require(!changed && path[0].cost == 2 && path[0].first == 3 && path[1].first == 3);
      require(p->covered && (!pass || p->covered == covered));
      covered = p->covered;
    }
    proof[id] = save;
    Term t = trial.t[0];
    trial.t[0] = trial.t[1];
    trial.t[1] = t;
    for (int h = 2; h < count; h++) {
      for (int j = 0; j <= proof[h].n; j++) {
        free(cache[h][j].v);
        free(cache[h][j].index);
        cache[h][j] = (Neighbors){0};
      }
    }
  }
  free(exchange_cache);
  exchange_cache = NULL;
  exchange_rank = 0;
  count = 0;
  memset(proof, 0, sizeof proof);
}

int main(void) {
  check_failed_laws();
  check_direct_span();
  check_exchange_misses();
  check_dominance();
  check_bindings();
  check_suffix();
  check_plain_edits();
  check_queries();
  char vars[26][16];
  int n = 0;
  Term t = {0};
  const char *end = read_term("f(A,f(B2,f(C,A))) = ", &t, vars, &n);
  require(end && !strcmp(end, " = ") && n == 3 && t.n == 7);
  require(!memcmp(t.s, (Byte[]){0, 1, 0, 2, 0, 3, 1}, 7));
  t.n = 0;
  require(!read_term("ABCDEFGHIJKLMNOPQRSTUVWXYZ", &t, vars, &n));
  Term a = {0}, b = {0};
  parse("((aa)(aa))", &a);
  parse("(ab)", &b);
  index_goal(&a, &b);
  n = 0;
  end = read_term("f(sFlat1,sFlat2),", &t, vars, &n);
  require(end && *end == ',' && !n && t.n == 11);
  require(!memcmp(t.s + 1, a.s, a.n) && !memcmp(t.s + 1 + a.n, b.s, b.n));
  t.n = CAP - 2;
  require(!read_term("sFlat0", &t, vars, &n));
  t.n = 0;
  require(!read_term("sFlat", &t, vars, &n));
  require(!read_term("sFlat128", &t, vars, &n));
  index_goal(&b, &b);
  require(!read_term("sFlat1", &t, vars, &n));
  puts("verified bindings, signatures, failed laws, dominance and term names");
  return 0;
}
