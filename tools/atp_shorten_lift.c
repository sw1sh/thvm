// Lift each rewrite into its observed position. Every other child on
// that path is a fresh variable shared by the two sides of this step.
enum { LIFT_STEPS = 18, LIFT_TRIALS = 2 * 1024 * 1024 };

typedef struct {
  int  rule;
  Term side[2];
} LiftLink;

typedef struct {
  int      low, rank, size, rows, left, n;
  Chain    before[MAX];
  LiftLink link[LIFT_STEPS], extra[2 * MAX * (LIFT_STEPS + 1)];
} LiftPlan;

static uint64_t lift_position(const Term *t, int at) {
  uint64_t path = 1;
  for (int i = 0; i != at;) {
    if (i > at || path >> 63 || t->s[i]) {
      return 0;
    }
    int right = i + 1 + span(t->s + i + 1);
    path = 2 * path + (at >= right);
    i = at >= right ? right : i + 1;
  }
  return path;
}

static int lift_rule(LiftLink *out, int rule, uint64_t path, int first) {
  if (!path) {
    return 0;
  }
  int depth = 63 - __builtin_clzll(path), next = first + depth;
  if (next > NVAR) {
    return 0;
  }
  const Chain *r = proof + abs(rule);
  Byte name[FRESH] = {0};
  out->rule = rule;
  for (int d = 0; d < 2; d++) {
    const Term *t = r->t + (d == (rule > 0) ? r->n : 0);
    if (t->n + 2 * depth > term_limit) {
      return 0;
    }
    Term *u = out->side + d;
    u->n = 0;
    int tail = t->n + 2 * depth;
    for (int i = 0; i < depth; i++) {
      u->s[u->n++] = 0;
      int right = (path >> (depth - 1 - i)) & 1;
      u->s[right ? u->n++ : --tail] = first + i;
    }
    for (int i = 0; i < t->n; i++) {
      Byte x = t->s[i];
      if (x && !name[x]) {
        if (next == NVAR) {
          return 0;
        }
        name[x] = next++;
      }
      u->s[u->n++] = name[x];
    }
    u->n = t->n + 2 * depth;
  }
  return next;
}

static int lift_links(const Chain *r, LiftLink *links, uint64_t *paths) {
  if (r->n > LIFT_STEPS) {
    return 0;
  }
  int next = FRESH;
  for (int j = 0; j < r->n; j++) {
    int rule = r->rule[j + 1];
    int at = rewrite_site(r->t + j, r->t + j + 1, rule);
    paths[j] = lift_position(r->t + j, at);
    next = lift_rule(links + j, rule, paths[j], next);
    if (!next) {
      return 0;
    }
  }
  return next;
}

// The unifier proposes substitutions. Rebuild and replay the actual
// chain, including any steps that specialize to an identity.
static int lift_replay(Chain *r, const LiftLink **seq, int n, const Byte **env, int open) {
  int vars = 0;
  Byte name[NVAR] = {0};
  if (open) {
    r->t[0].n = r->t[n].n = 0;
    if (!generalize(seq[0]->side[0].s, env, name, &vars, r->t) ||
        !generalize(seq[n - 1]->side[1].s, env, name, &vars, r->t + n)) {
      return 0;
    }
  } else {
    r->t[n] = r->t[r->n];
  }
  int used = 0;
  for (int i = 1; i <= n; i++) {
    const LiftLink *f = seq[i - 1];
    Term *t = r->t + i;
    if (i < n) {
      t->n = 0;
      if (!(open ? generalize(f->side[1].s, env, name, &vars, t) : instance(f->side[1].s, env, t))) {
        return 0;
      }
    }
    if (!valid(r->t + used, t, f->rule)) {
      return 0;
    }
    if (!same(r->t + used, t)) {
      r->rule[++used] = f->rule;
      r->t[used] = *t;
    }
  }
  r->n = used;
  return used != 0;
}

// A lemma may be strengthened only if its old statement is still a
// simultaneous instance. Goals always retain both prescribed endpoints.
static int lift_generalize(void) {
  int score = 0;
  for (int h = 2; h < count; h++) {
    Chain *r = proof + h;
    score += r->n;
    LiftLink links[LIFT_STEPS];
    uint64_t path[LIFT_STEPS];
    if (*r->name != 'L' || !lift_links(r, links, path)) {
      continue;
    }
    const LiftLink *seq[LIFT_STEPS];
    const Byte *env[NVAR] = {0};
    int j = 0;
    for (; j < r->n; j++) {
      seq[j] = links + j;
      if (j && !unify(links[j - 1].side[1].s, links[j].side[0].s, env)) {
        break;
      }
    }
    Chain v = *r;
    const Byte *bind[FRESH] = {0};
    if (j == r->n && lift_replay(&v, seq, r->n, env, 1) &&
        match(v.t[0].s, r->t[0].s, bind) && match(v.t[v.n].s, r->t[r->n].s, bind) &&
        (v.n < r->n || !same_shape_law(r->t, r->t + r->n, v.t, v.t + v.n))) {
      score += v.n - r->n;
      copy_chain(r, &v);
    }
  }
  return score;
}

static void lift_offer(LiftPlan *p, int h, const LiftLink **seq, int n, const Byte **env) {
  Chain v = proof[h];
  if (!lift_replay(&v, seq, n, env, 0)) {
    return;
  }
  int rows = count;
  copy_chain(proof + h, &v);
  erase_loops();
  int cost = compact(0);
  int rank = peak_rank(), size = area();
  if (cost < p->low || (cost == p->low && (rank < p->rank || (rank == p->rank && size < p->size)))) {
    p->low = cost;
    p->rank = rank;
    p->size = size;
    p->rows = count;
    copy_walk(best, proof, count);
  }
  count = rows;
  copy_walk(proof, p->before, rows);
}

// Meet from the two fixed endpoints. Solve the gap directly or insert
// one earlier equation. Each trial starts from the same partial unifier.
static void lift_gap(LiftPlan *p, int h, const LiftLink **seq, int n, int gap) {
  const Chain *r = proof + h;
  const Byte *env[NVAR] = {0};
  const Byte *a = r->t[0].s, *b = r->t[r->n].s;
  for (int j = 0; j < gap; j++) {
    if (!unify(a, seq[j]->side[0].s, env)) {
      return;
    }
    a = seq[j]->side[1].s;
  }
  for (int j = n - 1; j >= gap; j--) {
    if (!unify(b, seq[j]->side[1].s, env)) {
      return;
    }
    b = seq[j]->side[0].s;
  }
  const Byte *trial[NVAR];
  memcpy(trial, env, sizeof(trial));
  if (unify(a, b, trial)) {
    if (gap == 0) {
      lift_offer(p, h, seq, n, trial);
    }
    return;
  }
  const Byte *x = resolve(a, env), *y = resolve(b, env);
  const LiftLink *path[LIFT_STEPS];
  memcpy(path, seq, gap * sizeof(*seq));
  memcpy(path + gap + 1, seq + gap, (n - gap) * sizeof(*seq));
  for (int i = 0; i < p->n && p->left; i++) {
    const LiftLink *z = p->extra + i;
    if ((*x && *x < FRESH && !z->side[0].s[0]) || (*y && *y < FRESH && !z->side[1].s[0])) {
      continue;
    }
    p->left--;
    memcpy(trial, env, sizeof(trial));
    if (unify(a, z->side[0].s, trial) && unify(b, z->side[1].s, trial)) {
      path[gap] = z;
      lift_offer(p, h, path, n + 1, trial);
    }
  }
}

static void lift_row(LiftPlan *p, int h) {
  const Chain *r = proof + h;
  uint64_t paths[LIFT_STEPS + 1] = {1};
  int next = lift_links(r, p->link, paths + 1);
  if (!next || r->n < 2) {
    return;
  }
  p->n = 0;
  for (int i = 0; i <= r->n; i++) {
    int k = 0;
    while (k < i && paths[k] != paths[i]) {
      k++;
    }
    if (k == i) {
      for (int id = 1; id < h; id++) {
        for (int sign = -1; sign <= 1; sign += 2) {
          if (lift_rule(p->extra + p->n, sign * id, paths[i], next)) {
            p->n++;
          }
        }
      }
    }
  }
  // Enumerate masks with one, two or three omissions in numeric order.
  for (int d = 1; d <= 3 && d < r->n; d++) {
    unsigned mask = (1u << d) - 1;
    while (mask < (1u << r->n) && p->left) {
      const LiftLink *seq[LIFT_STEPS];
      int n = 0;
      for (int j = 0; j < r->n; j++) {
        if (!(mask & (1u << j))) {
          seq[n++] = p->link + j;
        }
      }
      for (int gap = 0; gap <= n && p->left; gap++) {
        lift_gap(p, h, seq, n, gap);
      }
      unsigned bit = mask & -mask, carry = mask + bit;
      mask = carry | (((carry ^ mask) >> 2) / bit);
    }
  }
}

static int lift_search(int score) {
  static LiftPlan p;
  p.left = LIFT_TRIALS;
  for (;;) {
    p.low = lift_generalize();
    p.rank = peak_rank();
    p.size = area();
    p.rows = count;
    copy_walk(best, proof, count);
    copy_walk(p.before, proof, count);
    for (int h = count - 1; h >= 2 && p.left; h--) {
      lift_row(&p, h);
    }
    count = p.rows;
    copy_walk(proof, best, count);
    check_chains();
    if (p.low >= score || !p.left) {
      return p.low;
    }
    score = p.low;
  }
}
