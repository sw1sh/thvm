#define ATP_SHORTEN_DISCOVER
#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

static void check_window(void) {
  Chain *rule = proof + 1, *row = proof + 2;
  count = 3;
  rule->n = 1;
  parse("(aa)", rule->t);
  parse("a", rule->t + 1);
  Term t[5] = {0};
  parse("a", t);
  for (int i = 1; i <= 4; i++) {
    int n = t[i - 1].n;
    t[i].n = 2 * n + 1;
    memcpy(t[i].s + 1, t[i - 1].s, n);
    memcpy(t[i].s + n + 1, t[i - 1].s, n);
  }
  int levels[] = {3, 4, 3, 2, 3, 2, 1, 0, 1};
  row->n = 8;
  for (int i = 0; i <= row->n; i++) {
    row->t[i] = t[levels[i]];
    if (i) {
      row->rule[i] = levels[i - 1] - levels[i];
    }
  }
  require(window_join(2, 1, 6) == 2);
  require(row->n == 6 && row->rule[1] == -1 && row->rule[6] == -1);
  for (int i = 1; i <= row->n; i++) {
    require(valid(row->t + i - 1, row->t + i, row->rule[i]));
  }
  require(!window_join(2, 1, 4));
  // Only a one-step half can meet a two-step half below four.
  goalpart[0] = (Chain){.n = 2, .t = {t[3], {0}, t[0]}};
  meetlaws(1, 2, 2, 2048, 3);
  require(!goalpart[0].rule[1]);
  meetlaws(1, 2, 2, 2048, 4);
  require(goalpart[0].n == 3 && goalpart[0].rule[1]);
  row->n = 5;
  for (int i = 0; i <= 5; i++) {
    row->t[i] = t[levels[i + 2]];
    if (i) {
      row->rule[i] = levels[i + 1] - levels[i + 2];
    }
  }
  require(window_join(2, 0, 5) == 2 && row->n == 3);
  for (int i = 1; i <= 3; i++) {
    require(valid(row->t + i - 1, row->t + i, row->rule[i]));
  }
}

static void check_five_steps(int reverse) {
  memset(proof, 0, sizeof(proof));
  count = 3;
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  Term t[6] = {0};
  t[0] = proof[1].t[1];
  for (int i = 1; i <= 5; i++) {
    int n = t[i - 1].n;
    t[i].n = 2 * n + 1;
    memcpy(t[i].s + 1, t[i - 1].s, n);
    memcpy(t[i].s + n + 1, t[i - 1].s, n);
  }
  Chain *row = proof + 2;
  int levels[] = {5, 4, 3, 4, 3, 2, 1, 0};
  row->n = 7;
  for (int i = 0; i <= 7; i++) {
    int k = reverse ? 7 - i : i;
    row->t[i] = t[levels[k]];
    if (i) {
      row->rule[i] = levels[k + (reverse ? 1 : -1)] - levels[k];
    }
  }
  require(!window_replace(2, 0, 7, 5, 0));
  require(window_join(2, 0, 7) == 2 && row->n == 5);
  for (int i = 1; i <= 5; i++) {
    require(row->rule[i] == (reverse ? -1 : 1));
    require(valid(row->t + i - 1, row->t + i, row->rule[i]));
  }
}

static void check_window_order(void) {
  memset(proof, 0, sizeof(proof));
  count = 7;
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  proof[2] = (Chain){.name = "L1", .n = 3, .rule = {0, 1, 1, 1}};
  parse("(((aa)(aa))((aa)(aa)))", proof[2].t);
  parse("((aa)(aa))", proof[2].t + 1);
  proof[2].t[2] = proof[1].t[0];
  proof[2].t[3] = proof[1].t[1];
  proof[3] = (Chain){.name = "L2", .n = 1, .rule = {0, -2}};
  proof[3].t[0] = proof[2].t[3];
  proof[3].t[1] = proof[2].t[0];
  proof[4] = (Chain){.name = "L3", .n = 2, .rule = {0, 1, 1}};
  memcpy(proof[4].t, proof[2].t + 1, 3 * sizeof(Term));
  proof[5] = (Chain){.name = "T1", .n = 1, .rule = {0, -3}};
  proof[5].t[0] = proof[2].t[0];
  proof[5].t[1] = proof[2].t[3];
  proof[6] = (Chain){.name = "T2", .n = 1, .rule = {0, -4}};
  proof[6].t[0] = proof[4].t[2];
  proof[6].t[1] = proof[4].t[0];
  require(!window_join(2, 0, 3));
  static Chain saved[MAX];
  int h = defer_window(2, saved);
  require(h == 4 && lookup("L1") == h && lookup("T1") == 6);
  require(window_join(h, 0, 3) == 1);
  for (int i = 2; i < count; i++) {
    for (int j = 1; j <= proof[i].n; j++) {
      int r = proof[i].rule[j];
      require(abs(r) < i && valid(proof[i].t + j - 1, proof[i].t + j, r));
    }
  }
  Chain *r = proof + h;
  *r = (Chain){.n = 4, .rule = {0, -1, -1, 2, -1}};
  r->t[0] = r->t[3] = proof[1].t[1];
  r->t[1] = r->t[4] = proof[1].t[0];
  r->t[2] = proof[2].t[0];
  require(window_join(h, 0, 3) == 3 && r->n == 1 && r->rule[1] == -1);
  require(valid(r->t, r->t + 1, r->rule[1]));
}

static void check_window_bypass(int specialize) {
  memset(proof, 0, sizeof(proof));
  count = 5;
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  proof[2] = (Chain){.name = "L1", .n = 5, .rule = {0, 1, -1, 1, 1, 1}};
  parse("(((aa)(aa))((aa)(aa)))", proof[2].t);
  parse("((aa)(aa))", proof[2].t + 1);
  proof[2].t[2] = proof[2].t[0];
  proof[2].t[3] = proof[2].t[1];
  proof[2].t[4] = proof[1].t[0];
  proof[2].t[5] = proof[1].t[1];
  proof[3] = (Chain){.name = "T1", .n = 1, .rule = {0, 2}};
  proof[4] = (Chain){.name = "T2", .n = 1, .rule = {0, -2}};
  proof[3].t[0] = proof[4].t[1] = proof[2].t[0];
  proof[3].t[1] = proof[4].t[0] = proof[2].t[5];
  if (specialize) {
    proof[3].t[0].n = 0;
    parse("((((aa)(aa))((aa)(aa)))(((aa)(aa))((aa)(aa))))", proof[3].t);
    proof[3].t[1] = proof[1].t[0];
    require(valid(proof[3].t, proof[3].t + 1, 2));
  }
  require(bypass_windows(7, 1) == 7 && count == 5 && proof[3].rule[1] == 2);
  require(bypass_windows(7, 2) == (specialize ? 6 : 4) && count == 4);
  require(proof[2].n == 3 && (specialize ? proof[3].n == 3 : proof[3].rule[1] == -2));
  for (int h = 2; h <= 3; h++) {
    for (int j = 1; j <= proof[h].n; j++) {
      require(valid(proof[h].t + j - 1, proof[h].t + j, proof[h].rule[j]));
    }
  }
}

static void check_repeated_site(void) {
  static Edit edits2[2048];
  static Half halves[2048];
  memset(proof, 0, sizeof(proof));
  proof[1].n = proof[2].n = 1;
  parse("a", proof[1].t);
  parse("((aa)((bb)a))", proof[1].t + 1);
  parse("((aa)(aa))", proof[2].t);
  parse("a", proof[2].t + 1);
  Term end = {0};
  parse("((aa)((a((aa)(aa)))a))", &end);
  finish = 1;
  int n = doubles(proof[1].t, 26, edits2, halves, 3, 6, 2048);
  int found = 0;
  for (int i = 0; i < n; i++) {
    if (edits2[i].rule != 1 || halves[i].r != 2) {
      continue;
    }
    const Byte *env[NVAR] = {0};
    Term mid = {0};
    if (unify(edits2[i].t.s, end.s, env) && instance(halves[i].mid.s, env, &mid)) {
      require(valid(proof[1].t, &mid, 1) && valid(&mid, &end, 2));
      found++;
    }
  }
  require(found > 0);
}

static void check_leaf_after_contraction(void) {
  static Edit edits2[2048];
  static Half halves[2048];
  memset(proof, 0, sizeof(proof));
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  Term start = {0}, end = {0};
  parse("((ab)(ab))", &start);
  parse("(a(bb))", &end);
  finish = 1;
  nlaws = 0;
  int n = doubles(&start, 26, edits2, halves, 2, 2, 2048);
  for (int i = 0; i < n; i++) {
    if (same(&edits2[i].t, &end) && edits2[i].rule == 1 && halves[i].r == -1) {
      require(valid(&start, &halves[i].mid, 1) && valid(&halves[i].mid, &end, -1));
      return;
    }
  }
  require(0);
}

static void check_single_exchange(void) {
  static Mining m;
  memset(proof, 0, sizeof(proof));
  count = m.old = 5;
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  proof[2] = (Chain){.name = "L1", .n = 3, .rule = {0, 1, 1, 1}};
  parse("((aa)(aa))", proof[2].t);
  parse("(a(aa))", proof[2].t + 1);
  parse("(aa)", proof[2].t + 2);
  parse("a", proof[2].t + 3);
  proof[3] = (Chain){.name = "T1", .n = 1, .rule = {0, 2}};
  proof[4] = (Chain){.name = "T2", .n = 1, .rule = {0, -2}};
  proof[3].t[0] = proof[4].t[1] = proof[2].t[0];
  proof[3].t[1] = proof[4].t[0] = proof[2].t[3];
  neighbors(m.cache);
  memcpy(m.original, proof, sizeof(proof));
  m.low = 5;
  exchange_rank = peak_rank();
  proof[3] = (Chain){.n = 2, .rule = {0, 1, 1}};
  proof[3].t[0] = proof[2].t[0];
  proof[3].t[1] = proof[2].t[2];
  proof[3].t[2] = proof[2].t[3];
  require(!try_candidate(&m, 3));
  exchange_single = 1;
  require(try_candidate(&m, 3) && m.low == 4 && count == 5);
  require(proof[2].n == 2 && proof[3].rule[1] == 2 && proof[4].rule[1] == -2);
  int before = area(), rank = peak_rank();
  require(orient_inputs(0));
  require(area() == before - 6 && peak_rank() == rank);
  require(proof[2].t[0].n == 1 && proof[3].rule[1] == -2 && proof[4].rule[1] == 2);
  require(!orient_inputs(0));
  require(area() == before - 6 && proof[2].t[0].n == 1);
  require(orient_inputs(1) && !orient_inputs(1));
  require(area() == before && peak_rank() == rank);
  require(proof[2].t[0].n == 7 && proof[3].rule[1] == 2 && proof[4].rule[1] == -2);
  require(orient_inputs(0));
  for (int h = 2; h < count; h++) {
    for (int i = 0; i <= m.original[h].n; i++) {
      free(m.cache[h][i].v);
      free(m.cache[h][i].index);
    }
    for (int i = 1; i <= proof[h].n; i++) {
      require(valid(proof[h].t + i - 1, proof[h].t + i, proof[h].rule[i]));
    }
  }
}

static void check_late_law(int direct) {
  static Mining m;
  memset(m.cache, 0, sizeof(m.cache));
  memset(proof, 0, sizeof(proof));
  count = m.old = 3;
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  Chain law = {.n = 2, .rule = {0, -1, -1}};
  law.t[0] = proof[1].t[0];
  parse("((aa)(aa))", law.t + 1);
  parse("(((aa)(aa))((aa)(aa)))", law.t + 2);
  proof[2] = (Chain){.name = "T1", .n = 1, .rule = {0, -1}};
  proof[2].t[0] = proof[1].t[1];
  proof[2].t[1] = law.t[2];
  if (direct == 3) {
    law.n = 3;
    law.rule[3] = -1;
    parse("((((aa)(aa))((aa)(aa)))(((aa)(aa))((aa)(aa))))", law.t + 3);
    proof[2].n = 2;
    proof[2].rule[2] = -1;
    proof[2].t[0] = law.t[0];
    proof[2].t[1] = proof[1].t[1];
    proof[2].t[2] = law.t[3];
  } else if (direct == 2) {
    proof[2].n = 2;
    proof[2].rule[2] = -1;
    proof[2].t[1] = law.t[0];
    proof[2].t[2] = law.t[2];
  } else if (direct) {
    proof[2].t[0] = law.t[2];
    proof[2].t[1] = law.t[0];
  }
  neighbors(m.cache);
  memcpy(m.original, proof, sizeof(proof));
  repair.row = broken_prefix(1);
  require(repair.row == 2 && repair.start == (direct == 2));
  require(repair.stop == proof[2].n);
  if (!direct) {
    Neighbors *q = m.cache[2];
    require(q->n == 1);
    Edit hit = q->v[0], miss = {.rule = -1};
    parse("b", &miss.t);
    signature(&miss, miss.t.s, 1);
    suffix(&miss, &miss.t);
    free(q->v);
    free(q->index);
    q->contexts = NULL;
    q->n = 65;
    q->v = calloc(q->n, sizeof(Edit));
    q->index = calloc(2, sizeof(IndexBlock));
    require(q->v && q->index);
    for (int i = 0; i < q->n; i++) {
      q->v[i] = i == 64 ? hit : miss;
      index_edit(q->index + i / 64, i % 64, q->v + i);
    }
  }
  repair.rows = 0;
  repair.floor = 5;
  repair.peak = 10;
  repair_prefix(&m, &law, 2);
  require(repair.peak == 5 && repair.rows == 4);
  if (direct == 3) {
    require(repair.best[3].n == 1 && repair.best[3].rule[1] == 2);
  } else if (direct == 1) {
    require(repair.best[3].n == 1 && repair.best[3].rule[1] == -2);
  } else {
    require(repair.best[3].rule[1] == -1 && repair.best[3].rule[2] == 2);
  }
  count = repair.rows;
  memcpy(proof, repair.best, sizeof(proof));
  for (int h = 2; h < count; h++) {
    for (int j = 1; j <= proof[h].n; j++) {
      require(valid(proof[h].t + j - 1, proof[h].t + j, proof[h].rule[j]));
    }
  }
  for (int i = 0; i <= m.original[2].n; i++) {
    free(m.cache[2][i].v);
    free(m.cache[2][i].index);
  }
}

static void check_reverse_contraction(int before) {
  memset(proof, 0, sizeof(proof));
  count = 4;
  proof[1].n = 1;
  parse("(aa)", proof[1].t);
  parse("a", proof[1].t + 1);
  proof[2] = (Chain){.name = "L1", .n = 2, .rule = {0, 1, 1}};
  parse("((aa)(aa))", proof[2].t);
  parse("(aa)", proof[2].t + 1);
  parse("a", proof[2].t + 2);
  proof[3] = (Chain){.name = "T1", .n = 2, .rule = {0, -2, 1}};
  parse("(ab)", proof[3].t);
  parse("(((ab)(ab))((ab)(ab)))", proof[3].t + 1);
  parse("((ab)(ab))", proof[3].t + 2);
  require(proof_boolean_peak(0) == 4);
  if (before) {
    reverse_lemma(3);
    Chain target = proof[3];
    require(contract_peak(4, 0) == 4 && contract_peak(4, 1) == 4);
    require(contract_before(4) == 3 && proof_boolean_peak(0) == 3);
    require(proof[3].n == 1 && same(proof[3].t, target.t) &&
            same(proof[3].t + 1, target.t + target.n));
  } else {
    require(contract_peak(4, 0) == 4 && proof[3].rule[1] == -2);
    require(contract_peak(4, 1) == 3 && proof_boolean_peak(0) == 3);
    require(proof[3].n == 1 && proof[3].rule[1] == 2);
  }
  for (int h = 2; h < count; h++) {
    for (int i = 1; i <= proof[h].n; i++) {
      require(valid(proof[h].t + i - 1, proof[h].t + i, proof[h].rule[i]));
    }
  }
}

static void check_target_dependency(void) {
  static Chain source[2][MAX];
  int lengths[] = {6, 6};
  Chain *s = source[0];
  s[1] = (Chain){.name = "A", .n = 1};
  parse("(aa)", s[1].t);
  parse("a", s[1].t + 1);
  s[2] = (Chain){.name = "T1", .n = 2, .rule = {0, 1, 1}};
  parse("((aa)(aa))", s[2].t);
  s[2].t[1] = s[1].t[0];
  s[2].t[2] = s[1].t[1];
  s[3] = (Chain){.name = "L3", .n = 2, .rule = {0, 1, 2}};
  parse("(((aa)(aa))((aa)(aa)))", s[3].t);
  s[3].t[1] = s[2].t[0];
  s[3].t[2] = s[2].t[2];
  s[4] = (Chain){.name = "T2", .n = 1, .rule = {0, 3}};
  s[5] = (Chain){.name = "T3", .n = 1, .rule = {0, -3}};
  s[4].t[0] = s[5].t[1] = s[3].t[0];
  s[4].t[1] = s[5].t[0] = s[3].t[2];
  memcpy(source[1], s, sizeof(source[1]));
  require(target_merge(source, lengths, 0, 5));
  require(count == 6 && proof[3].rule[2] == 2 && proof[4].rule[1] == 3 && proof[5].rule[1] == -3);
  s[2] = s[4];
  strcpy(s[2].name, "T1");
  require(!target_merge(source, lengths, 0, 0));
}

static void check_overlap_floor(void) {
  memset(proof, 0, sizeof(proof));
  parse("((a((ba)a))(b(ca)))", proof[1].t);
  term_limit = 33;
  require(overlap_floor() == 33);
  term_limit = 32;
  require(overlap_floor() == 0);
  term_limit = CAP;
  require(overlap_floor() == 33);
  memset(proof, 0, sizeof(proof));
}

static void check_block_index(void) {
  enum { N = 2 * 4096 + 13, BLOCKS = (N + 63) / 64 };
  static IndexBlock ix[BLOCKS], coarse[3];
  Edit leaf = {.fixed = 2, .leaf = 2}, app = {.fixed = 2};
  for (int i = 0; i < N; i++) {
    int exception = i == 63 || i == 4096 || i >= 8192;
    index_edit(ix + i / 64, i % 64, exception ? &leaf : &app);
  }
  index_blocks(coarse, ix, N);
  IndexQuery q;
  prepare_query(&q, &leaf);
  int stops[] = {0, 62, 63, 64, 65, 4095, 4096, 4097, 8192, N};
  for (unsigned i = 0; i < sizeof(stops) / sizeof(*stops); i++) {
    int stop = stops[i], page = 0;
    uint64_t blocks = 0;
    int next = next_block(coarse, &q, stop, &page, &blocks);
    for (int base = 0; base < stop; base += 64) {
      uint64_t mask = query_edits(ix + base / 64, stop - base, &q);
      require(next == base || !mask);
      if (next == base) {
        next = next_block(coarse, &q, stop, &page, &blocks);
      }
    }
    require(next == stop);
  }
}

static void check_law_index(void) {
  Chain *r = laws;
  r->n = 1;
  parse("(ab)", r->t);
  parse("a", r->t + 1);
  unsigned bucket = law_bucket(r);
  shapes[bucket] = 1;
  Chain opposite = {.n = 1};
  parse("c", opposite.t);
  parse("(cc)", opposite.t + 1);
  require(law_bucket(&opposite) == bucket && covered_law(&opposite, bucket));
  opposite.t[1].s[1] = 4;
  require(law_bucket(&opposite) == bucket && !covered_law(&opposite, bucket));
  shapes[bucket] = 0;
  *r = (Chain){0};
}

static void check_swap_paths(void) {
  memset(proof, 0, sizeof(proof));
  count = 5;
  proof[1] = (Chain){.name = "A", .n = 1};
  parse("(ab)", proof[1].t);
  parse("(ba)", proof[1].t + 1);
  proof[2] = (Chain){.name = "L1", .n = 1, .rule = {0, 1}};
  parse("((ab)c)", proof[2].t);
  parse("(c(ab))", proof[2].t + 1);
  proof[3] = (Chain){.name = "T1", .n = 2, .rule = {0, 2, -1}};
  parse("(((ab)c)d)", proof[3].t);
  parse("((c(ab))d)", proof[3].t + 1);
  parse("((c(ba))d)", proof[3].t + 2);
  proof[4] = (Chain){.name = "T2", .n = 2, .rule = {0, 1, -2}};
  parse("(d(fe))", proof[4].t);
  parse("(d(ef))", proof[4].t + 1);
  parse("((ef)d)", proof[4].t + 2);
  check_chains();
  copy_walk(best, proof, count);
  require(swap_paths(5) == 4 && count == 5 && proof[2].n == 2);
  check_chains();
  for (int h = 3; h <= 4; h++) {
    require(proof[h].n == 1 && proof[h].rule[1] == (h == 3 ? 2 : -2));
    require(same(proof[h].t, best[h].t) && same(proof[h].t + 1, best[h].t + 2));
  }
  copy_walk(best, proof, count);
  require(swap_paths(4) == 4 && same_merge(best, count));
  require(swap_search(4, 1) == 4 && same_merge(best, count));
  count = 3;
  proof[2] = (Chain){.name = "T1", .n = 2, .rule = {0, 1, 1}};
  parse("((ab)(ab))", proof[2].t);
  parse("((ba)(ab))", proof[2].t + 1);
  parse("((ba)(ba))", proof[2].t + 2);
  check_chains();
  copy_walk(best, proof, count);
  require(swap_paths(2) == 2 && same_merge(best, count));
  require(swap_search(2, 1) == 2 && same_merge(best, count));
  proof[1].t[1] = proof[1].t[0];
  require(swap_paths(2) == 2);
}

static void check_swap_routes(void) {
  memset(proof, 0, sizeof(proof));
  count = 5;
  proof[1] = (Chain){.name = "A", .n = 1};
  parse("(ab)", proof[1].t);
  parse("(ba)", proof[1].t + 1);
  proof[2] = (Chain){.name = "L1", .n = 1, .rule = {0, 1}};
  parse("((ab)c)", proof[2].t);
  parse("(c(ab))", proof[2].t + 1);
  proof[3] = (Chain){.name = "T1", .n = 1, .rule = {0, 2}};
  parse("(((ab)c)d)", proof[3].t);
  parse("((c(ab))d)", proof[3].t + 1);
  proof[4] = (Chain){.name = "T2", .n = 1, .rule = {0, -2}};
  parse("(d(ef))", proof[4].t);
  parse("((ef)d)", proof[4].t + 1);
  check_chains();
  Chain targets[2] = {proof[3], proof[4]};
  require(swap_search(3, 1) == 3);
  require(swap_routes(3, ROUTE_CONFLICTS, NULL) == 2 && count == 4);
  check_chains();
  for (int i = 0; i < 2; i++) {
    Chain *r = proof + 2 + i;
    require(r->n == 1 && abs(r->rule[1]) == 1);
    require(same(r->t, targets[i].t) && same(r->t + 1, targets[i].t + 1));
  }
  require(swap_routes(2, ROUTE_CONFLICTS, NULL) == 2);

  // The target needs one substitution at the root. Replacing the whole
  // segment allows the proof to skip two intermediate terms at once.
  memset(proof, 0, sizeof(proof));
  count = 4;
  proof[1] = (Chain){.name = "A", .n = 1};
  parse("a", proof[1].t);
  parse("b", proof[1].t + 1);
  proof[2] = (Chain){.name = "T1", .n = 1, .rule = {0, 1}};
  parse("(ab)", proof[2].t);
  parse("(ba)", proof[2].t + 1);
  proof[3] = (Chain){.name = "T2", .n = 3, .rule = {0, 1, 1, -1}};
  parse("((ab)c)", proof[3].t);
  parse("(dc)", proof[3].t + 1);
  parse("(de)", proof[3].t + 2);
  parse("(f(gh))", proof[3].t + 3);
  check_chains();
  Term start = proof[3].t[0], end = proof[3].t[3];
  require(swap_routes(4, ROUTE_CONFLICTS, NULL) == 2 && count == 4 && proof[3].n == 1);
  require(same(&start, proof[3].t) && same(&end, proof[3].t + 1));
  check_chains();
}

int main(void) {
  check_block_index();
  check_law_index();
  check_overlap_floor();
  check_window();
  check_five_steps(0);
  check_five_steps(1);
  check_window_order();
  check_window_bypass(0);
  check_window_bypass(1);
  check_repeated_site();
  check_leaf_after_contraction();
  check_single_exchange();
  check_late_law(0);
  check_late_law(1);
  check_late_law(2);
  check_late_law(3);
  check_reverse_contraction(0);
  check_reverse_contraction(1);
  check_target_dependency();
  check_swap_paths();
  check_swap_routes();
  puts("verified windows, exchanges, repairs, argument orders and routes");
  return 0;
}
