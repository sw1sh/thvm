// Included by atp_shorten.c. Score the reversible templates in graph.wl.
// Each binary template and its negation have the same two operands.
static int boolean_cost(const Term *t) {
  static const Byte gates[][11] = {
    {0, 1, 2},                          // NAND, AND
    {0, 1, 0, 2, 2},                    // implication
    {0, 0, 1, 1, 2},                    // reverse implication
    {0, 0, 1, 1, 0, 2, 2},              // OR, NOR
    {0, 0, 1, 0, 1, 2, 0, 2, 0, 1, 2}, // XOR, equivalence
  };
  static const Byte one[] = {0, 1, 0, 1, 1};
  int cost[CAP], binary[CAP];
  for (int i = t->n - 1; i >= 0; i--) {
    const Byte *s = t->s + i;
    cost[i] = 1;
    binary[i] = CAP + 1;
    if (*s) {
      continue;
    }
    for (size_t j = 0; j < sizeof(gates) / sizeof(*gates); j++) {
      const Byte *env[FRESH] = {0};
      if (match(gates[j], s, env)) {
        int n = 1 + cost[env[1] - t->s] + cost[env[2] - t->s];
        if (n < binary[i]) {
          binary[i] = n;
        }
      }
    }
    cost[i] = binary[i];
    const Byte *env[FRESH] = {0};
    if (s[1] && match(one, s, env)) {
      cost[i] = 1;
    }
    int n = span(s + 1);
    if (n == span(s + 1 + n) && !memcmp(s + 1, s + 1 + n, n)) {
      if (1 + cost[i + 1] < cost[i]) {
        cost[i] = 1 + cost[i + 1];
      }
      if (binary[i + 1] < cost[i]) {
        cost[i] = binary[i + 1];
      }
      // Only a constant has cost one and a non-leaf encoding.
      if (!s[1] && cost[i + 1] == 1 && s[2]) {
        cost[i] = 1;
      }
    }
  }
  return cost[0];
}

static int boolean_peak(const Chain *r) {
  int peak = 0;
  for (int j = 0; j <= r->n; j++) {
    int n = boolean_cost(r->t + j);
    if (n > peak) {
      peak = n;
    }
  }
  return peak;
}

static struct {
  int row, peak, rows, floor, start, stop;
  Chain best[MAX];
} repair;

// Keep the new critical pair as a separate proof row.
static void repair_trial(Mining *m, int price, int end, int first, int second, const Term *mid) {
  int h = repair.row, old = m->old;
  Chain *r = m->original + h;
  Chain trial = *r;
  trial.n = repair.start + 1;
  trial.rule[trial.n] = first;
  if (second) {
    trial.t[trial.n] = *mid;
    trial.rule[++trial.n] = second;
  }
  trial.t[trial.n] = r->t[end];
  for (int k = end + 1; k <= r->n; k++) {
    trial.rule[++trial.n] = r->rule[k];
    trial.t[trial.n] = r->t[k];
  }
  int peak = boolean_peak(&trial);
  if (price > peak) {
    peak = price;
  }
  if (peak >= repair.peak) {
    return;
  }
  repair.peak = peak;
  repair.rows = old + 1;
  memcpy(repair.best, m->original, h * sizeof(Chain));
  repair.best[h] = proof[old];
  unsigned serial = 888;
  do {
    snprintf(repair.best[h].name, 12, "L%u", serial++);
  } while (lookup(repair.best[h].name));
  repair.best[h + 1] = trial;
  for (int k = h + 1; k < old; k++) {
    Chain *v = repair.best + k + 1;
    *v = m->original[k];
    for (int p = 1; p <= v->n; p++) {
      v->rule[p] = shifted(v->rule[p], h);
    }
  }
}

static void repair_order(Mining *m, int price, int reverse) {
  int h = repair.row, old = m->old;
  if (price >= repair.peak) {
    return;
  }
  Chain *r = m->original + h;
  uint64_t hidden = ~(UINT64_C(1) << old);
  Term *start = r->t + repair.start;
  int n = reverse ? 0 : edits(start, old + 1, 26, left, hidden);
  for (int end = repair.stop; end <= r->n; end++) {
    if (repair.start + 2 + r->n - end >= TERMS || price >= repair.peak) {
      continue;
    }
    Neighbors *q = m->cache[h] + (reverse ? repair.start : end);
    if (reverse && q->n) {
      n = edits(r->t + end, old + 1, 26, left, hidden);
    }
    for (int i = 0; i < n; i++) {
      IndexQuery query;
      prepare_query(&query, left + i);
      for (int base = 0; base < q->n; base += 64) {
        uint64_t mask = query_edits(q->index + base / 64, q->n - base, &query);
        for (; mask; mask &= mask - 1) {
          int j = base + __builtin_ctzll(mask);
          Term u;
          if (!join_edits(left + i, q->v + j, &u) || same(&u, start) || same(&u, r->t + end)) {
            continue;
          }
          int citation = left[i].rule > 0 ? h : -h;
          repair_trial(m, price, end, reverse ? q->v[j].rule : citation,
                       reverse ? -citation : -q->v[j].rule, &u);
          if (repair.peak == price) {
            return;
          }
        }
      }
    }
  }
}

static void repair_prefix(Mining *m, Chain *law, int id) {
  if (id > repair.row || repair.floor >= repair.peak) {
    return;
  }
  int price = boolean_peak(law);
  if (price < repair.floor) {
    price = repair.floor;
  }
  if (price >= repair.peak) {
    return;
  }
  int h = repair.row, old = m->old;
  Chain *r = m->original + h;
  proof[old] = *law;
  Term *start = r->t + repair.start;
  for (int end = r->n; end >= repair.stop; end--) {
    int sign = valid(start, r->t + end, old) ? 1 : valid(start, r->t + end, -old) ? -1 : 0;
    if (sign) {
      repair_trial(m, price, end, sign * h, 0, NULL);
      break;
    }
  }
  repair_order(m, price, 0);
  repair_order(m, price, 1);
}

static void identify(Chain *r, int x, int y) {
  for (int k = 0; k <= r->n; k++) {
    Term *t = r->t + k;
    for (int j = 0; j < t->n; j++) {
      if (t->s[j] == x) {
        t->s[j] = y;
      }
    }
  }
}

// A caller may carry distinctions that its own users never need.
static void specialize_caller(Chain *r) {
  Chain saved = *r;
  for (int x = 2; x < FRESH; x++) {
    for (int y = 1; y < x; y++) {
      *r = saved;
      identify(r, x, y);
      int j = r->n;
      while (j && valid(r->t + j - 1, r->t + j, r->rule[j])) {
        j--;
      }
      if (!j) {
        return;
      }
    }
  }
  *r = saved;
}

static int broken_prefix(int h) {
  int bad = 0;
  for (int i = h + 1; i < count; i++) {
    Chain *r = proof + i;
    for (int k = 1; k <= r->n; k++) {
      if (valid(r->t + k - 1, r->t + k, r->rule[k])) {
        continue;
      }
      if (k < r->n) {
        move(i, k - 1, 2, 0, 0, 1);
      } else if (*r->name == 'L') {
        specialize_caller(r);
      }
      if (!valid(r->t + k - 1, r->t + k, r->rule[k])) {
        if (bad && bad != i) {
          return -1;
        }
        if (!bad) {
          repair.start = k - 1;
        }
        bad = i;
        repair.stop = k;
      }
    }
  }
  return bad;
}

static int proof_boolean_peak(int skip) {
  int peak = 0;
  for (int i = 1; i < count; i++) {
    int p = i == skip ? 0 : boolean_peak(proof + i);
    if (p > peak) {
      peak = p;
    }
  }
  return peak;
}

static void reverse_lemma(int i) {
  Chain *r = proof + i;
  Chain old = *r;
  r->t[0] = old.t[r->n];
  for (int j = 1; j <= r->n; j++) {
    r->t[j] = old.t[r->n - j];
    r->rule[j] = -old.rule[r->n - j + 1];
  }
  for (int k = i + 1; k < count; k++) {
    for (int j = 1; j <= proof[k].n; j++) {
      int *rule = proof[k].rule + j;
      if (abs(*rule) == i) {
        *rule = -*rule;
      }
    }
  }
}

// Only the final term is excluded from the sum of input sizes.
static int orient_inputs(int large_first) {
  int changed = 0;
  for (int i = 2; i < count; i++) {
    Chain *r = proof + i;
    int a = r->t[0].n, b = r->t[r->n].n;
    if (*r->name == 'L' && (large_first ? a < b : a > b)) {
      reverse_lemma(i);
      changed = 1;
    }
  }
  return changed;
}

// Prefix repair also handles a final citation if we read the lemma
// backwards and reverse the direction of every subsequent use.
static int reverse_callers(int h) {
  int changed = 0;
  for (int i = h + 1; i < count; i++) {
    Chain *r = proof + i;
    if (*r->name != 'L' || abs(r->rule[r->n]) != h || abs(r->rule[1]) == h) {
      continue;
    }
    reverse_lemma(i);
    changed = 1;
  }
  return changed;
}

static int specialize_peak(int score, int peak, int reverse) {
  static Chain original[MAX];
  int old = count;
  memcpy(original, proof, sizeof(proof));
  repair.peak = peak;
  repair.rows = 0;
  exact_cap = 1;
  for (int h = 2; h < old; h++) {
    Chain *r = original + h;
    if (*r->name != 'L' || boolean_peak(r) != peak) {
      continue;
    }
    unsigned mask = 0;
    for (int k = 0; k <= r->n; k++) {
      for (int j = 0; j < r->t[k].n; j++) {
        mask |= 1u << r->t[k].s[j];
      }
    }
    for (int x = 2; x < FRESH; x++) {
      for (int y = 1; y < x; y++) {
        if (!(mask >> x & 1) || !(mask >> y & 1)) {
          continue;
        }
        memcpy(proof, original, sizeof(proof));
        if (reverse && !reverse_callers(h)) {
          continue;
        }
        identify(proof + h, x, y);
        if (boolean_peak(proof + h) >= repair.peak) {
          continue;
        }
        repair.row = broken_prefix(h);
        if (repair.row < 0) {
          continue;
        }
        int other = proof_boolean_peak(repair.row);
        if (other >= repair.peak) {
          continue;
        }
        if (repair.row > 0) {
          repair.floor = other;
          stage = 4;
          mine(score, 0);
          stage = 0;
        } else {
          repair.peak = other;
          repair.rows = old;
          memcpy(repair.best, proof, sizeof(proof));
        }
      }
    }
  }
  count = repair.rows ? repair.rows : old;
  memcpy(proof, repair.rows ? repair.best : original, sizeof(proof));
  return repair.peak;
}

static int contraction(const Term *a, const Term *b) {
  return b->n < a->n && concrete_edit(b);
}

// Move a contraction into a single-use lemma. Search for a two-step
// replacement of the inverse contraction and the next caller step.
static int contract_peak(int peak, int reverse) {
  static Edit law[2 * MAX * CAP], call[2 * MAX * CAP];
  int uses[MAX] = {0}, low = peak;
  for (int h = 2; h < count; h++) {
    for (int j = 1; j <= proof[h].n; j++) {
      uses[abs(proof[h].rule[j])]++;
    }
  }
  for (int h = 2; h < count; h++) {
    Chain c = proof[h];
    if (c.n + 1 >= TERMS) {
      continue;
    }
    for (int j = 1; j < c.n; j++) {
      int r = abs(c.rule[j]);
      if ((c.rule[j] < 0) != reverse || r <= 1 || uses[r] != 1 ||
          *proof[r].name != 'L' || proof[r].n + 1 >= TERMS ||
          boolean_cost(c.t + j) != peak) {
        continue;
      }
      if (reverse) {
        reverse_lemma(r);
        c = proof[h];
      }
      Chain saved = proof[r];
      int n = edits(saved.t + saved.n, r, 26, law, 0);
      int m = edits(c.t + j, r, 26, call, 0);
      for (int i = 0; i < n; i++) {
        if (!contraction(saved.t + saved.n, &law[i].t)) {
          continue;
        }
        proof[r].n = saved.n + 1;
        proof[r].t[saved.n + 1] = law[i].t;
        proof[r].rule[saved.n + 1] = law[i].rule;
        if (boolean_peak(proof + r) >= low) {
          continue;
        }
        for (int k = 0; k < m; k++) {
          if (call[k].rule != law[i].rule || !contraction(c.t + j, &call[k].t) ||
              !valid(c.t + j - 1, &call[k].t, r)) {
            continue;
          }
          Chain *d = proof + h;
          d->t[j] = call[k].t;
          memcpy(d->t + j + 2, c.t + j + 1, (c.n - j) * sizeof(Term));
          memcpy(d->rule + j + 2, c.rule + j + 1, (c.n - j) * sizeof(int));
          d->n++;
          d->t[j + 1] = c.t[j];
          d->rule[j + 1] = -call[k].rule;
          move(h, j, 2, 0, 0, 1);
          int cost = proof_boolean_peak(0);
          if (cost < low) {
            low = cost;
            memcpy(repair.best, proof, sizeof(proof));
          }
          *d = c;
        }
      }
      proof[r] = saved;
      if (reverse) {
        reverse_lemma(r);
        c = proof[h];
      }
    }
  }
  if (low < peak) {
    memcpy(proof, repair.best, sizeof(proof));
  }
  return low;
}

// Read each path backwards so the same join handles a peak before a citation.
static int contract_before(int peak) {
  for (int h = 2; h < count; h++) {
    reverse_lemma(h);
  }
  int low = contract_peak(peak, 0);
  if (low == peak) {
    low = contract_peak(peak, 1);
  }
  for (int h = count - 1; h >= 2; h--) {
    reverse_lemma(h);
  }
  return low;
}

static int boolean_search(int score, int bound) {
  term_limit = CAP;
  int low = proof_boolean_peak(0);
  for (;;) {
    int before = low;
    low = specialize_peak(score, low, 0);
    low = contract_peak(low, 0);
    if (low == before) {
      low = specialize_peak(score, low, 1);
    }
    if (low == before) {
      low = contract_peak(low, 1);
    }
    if (low == before) {
      low = contract_before(low);
    }
    if (low == before) {
      break;
    }
  }
  // A symbolic overlap can be wider than its final specialized instance.
  if (peak_rank() / (MAX * TERMS) > bound) {
    return MAX * TERMS;
  }
  term_limit = bound;
  boolean_limit = low;
  int cost = joint_search(compact(0));
  boolean_limit = 0;
  require(proof_boolean_peak(0) <= low);
  return cost;
}

static int boolean_better(int value, int cost, int rank, int peak, int steps, int height) {
  return value < peak || (value == peak && (cost < steps || (cost == steps && rank < height)));
}

static void boolean_routes(const Chain *input, int rows, int score, int reduced, int bound) {
  static Chain alternate[MAX], seed_rows[MAX];
  int seed_count = count, initial = proof_boolean_peak(0);
  memcpy(seed_rows, proof, sizeof(proof));
  int other = boolean_search(reduced, bound);
  int value = proof_boolean_peak(0), rank = peak_rank();
  int n = count;
  memcpy(alternate, proof, sizeof(proof));
  count = rows;
  memcpy(proof, input, sizeof(proof));
  int start = proof_boolean_peak(0);
  int cost = boolean_search(score, bound);
  int peak = proof_boolean_peak(0);
  if (cost == MAX * TERMS) {
    count = rows;
    memcpy(proof, input, sizeof(proof));
    cost = score;
    peak = start;
  }
  if (other < MAX * TERMS && boolean_better(value, other, rank, peak, cost, peak_rank())) {
    count = n;
    memcpy(proof, alternate, sizeof(proof));
    peak = value;
    cost = other;
  }
  // A larger input can put a failed citation inside the repairable prefix.
  if (peak >= initial) {
    n = count;
    rank = peak_rank();
    memcpy(alternate, proof, sizeof(proof));
    count = seed_count;
    memcpy(proof, seed_rows, sizeof(proof));
    int retry = orient_inputs(1) ? boolean_search(reduced, bound) : MAX * TERMS;
    if (retry == MAX * TERMS ||
        !boolean_better(proof_boolean_peak(0), retry, peak_rank(), peak, cost, rank)) {
      count = n;
      memcpy(proof, alternate, sizeof(proof));
    }
  }
  require(peak_rank() / (MAX * TERMS) <= bound);
  fprintf(stderr, "Boolean peak %d -> %d\n", start, proof_boolean_peak(0));
}
