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

// Reuse a generalization only if the two original ends are a simultaneous
// instance. Each citation of the fragment can then choose its own instance.
static int lift_fragment(Chain *v, const Chain *r, int start, int end) {
  LiftLink links[LIFT_STEPS];
  uint64_t paths[LIFT_STEPS];
  if (start >= end || !lift_links(r, links, paths)) {
    return 0;
  }
  const LiftLink *seq[LIFT_STEPS];
  const Byte *env[NVAR] = {0}, *bind[FRESH] = {0};
  for (int j = start; j < end; j++) {
    seq[j - start] = links + j;
    if (j > start && !unify(links[j - 1].side[1].s, links[j].side[0].s, env)) {
      return 0;
    }
  }
  *v = *r;
  return lift_replay(v, seq, end - start, env, 1) &&
         match(v->t[0].s, r->t[start].s, bind) && match(v->t[v->n].s, r->t[end].s, bind) &&
         (v->n < end - start || !same_shape_law(r->t + start, r->t + end, v->t, v->t + v->n));
}

static int lift_generalize(void) {
  int score = 0;
  for (int h = 2; h < count; h++) {
    Chain *r = proof + h, v;
    if (*r->name == 'L' && lift_fragment(&v, r, 0, r->n)) {
      copy_chain(r, &v);
    }
    score += r->n;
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

// Strip the common context of a pair of terms. The proposed equation
// is only a conjecture until the bidirectional search proves it.
static int lift_change(Chain *c, const Term *a, const Term *b) {
  if (same(a, b)) {
    return 0;
  }
  const Byte *x = a->s, *y = b->s;
  while (!*x && !*y) {
    int i = 1 + span(x + 1), j = 1 + span(y + 1);
    if (i == j && !memcmp(x + 1, y + 1, i - 1)) {
      x += i;
      y += j;
    } else if (span(x + i) == span(y + j) && !memcmp(x + i, y + j, span(x + i))) {
      x++;
      y++;
    } else {
      break;
    }
  }
  c->n = 2;
  c->t[0].n = span(x);
  c->t[2].n = span(y);
  memcpy(c->t[0].s, x, c->t[0].n);
  memcpy(c->t[2].s, y, c->t[2].n);
  return c->t[0].n + c->t[2].n <= 18;
}

// Keep the old edges or use just the proposed equation once or twice.
// Among shortest routes prefer the one replacing the most citations.
static int lift_reuse(Chain *dst, const Chain *r, int id) {
  Route path[TERMS] = {0};
  int   refs[TERMS] = {0};
  uint64_t hidden = ~(UINT64_C(1) << id);
  for (int i = r->n - 1; i >= 0; i--) {
    path[i] = (Route){.next = i + 1, .first = r->rule[i + 1], .cost = path[i + 1].cost + 1};
    refs[i] = refs[i + 1];
    for (int j = i + 1; j <= r->n; j++) {
      int cost = 1 + path[j].cost;
      if (cost > path[i].cost) {
        continue;
      }
      const Term *a = r->t + i, *b = r->t + j;
      int rule = valid(a, b, id) ? id : valid(a, b, -id) ? -id : 0;
      if (rule) {
        if (cost < path[i].cost || 1 + refs[j] > refs[i]) {
          path[i] = (Route){.next = j, .first = rule, .cost = cost};
          refs[i] = 1 + refs[j];
        }
      } else if (cost + 1 <= path[i].cost && (cost + 1 < path[i].cost || 2 + refs[j] > refs[i])) {
        WalkHit hit;
        if (middle(a, b, id + 1, NULL, hidden, 1, &hit)) {
          path[i] = (Route){j, hit.x, hit.y, cost + 1, hit.mid};
          refs[i] = 2 + refs[j];
        }
      }
    }
  }
  if (refs[0] < 3 || path[0].cost >= r->n) {
    return 0;
  }
  apply_route(dst, r, path);
  return 1;
}

static void lift_insert(int h, const Chain *c) {
  unsigned serial = 100;
  char name[12];
  do {
    snprintf(name, sizeof(name), "L%u", serial++);
  } while (lookup(name));
  memmove(proof + h + 1, proof + h, (count - h) * sizeof(Chain));
  count++;
  copy_chain(proof + h, c);
  strcpy(proof[h].name, name);
  for (int i = h + 1; i < count; i++) {
    Chain *r = proof + i;
    for (int j = 1; j <= r->n; j++) {
      r->rule[j] = shifted(r->rule[j], h);
    }
  }
}

enum { LIFT_PROPOSALS = 1024, LIFT_REPROOFS = 32, LIFT_FRONTIER = 8192 };

typedef struct {
  int low, rows, proposals, reproofs;
} LiftBudget;

static void lift_reprove(LiftBudget *p, int h, Chain *next) {
  uint64_t used = 2;
  int cost = 0;
  for (int k = count - 1; k >= 2; k--) {
    const Chain *r = k == h ? next : proof + k;
    if (*r->name == 'L' && !(used >> k & 1)) {
      continue;
    }
    cost += r->n;
    for (int j = 1; j <= r->n; j++) {
      used |= UINT64_C(1) << abs(r->rule[j]);
    }
  }
  if (cost + 2 >= p->low) {
    return;
  }
  // Withhold the parents made redundant by the new route. Only a
  // proof from surviving earlier rows can realize the predicted saving.
  p->reproofs--;
  finish = JOIN_FINAL;
  ng = 1;
  nlaws = 0;
  *goalpart = (Chain){.n = 2, .t = {proof[count].t[0], {0}, proof[count].t[2]}};
  meetlaws(h - 1, h, used & ((UINT64_C(1) << h) - 1), LIFT_FRONTIER, 5);
  if (!goalpart->rule[1]) {
    return;
  }
  static Chain saved[MAX];
  int rows = count;
  copy_walk(saved, proof, rows);
  lift_insert(h, goalpart);
  for (int j = 1; j <= next->n; j++) {
    if (abs(next->rule[j]) == rows) {
      next->rule[j] = next->rule[j] < 0 ? -h : h;
    }
  }
  copy_chain(proof + h + 1, next);
  check_chains();
  compact(0);
  check_chains();
  cost = compact(0);
  if (cost < p->low) {
    p->low = cost;
    p->rows = count;
    copy_walk(best, proof, count);
  }
  count = rows;
  copy_walk(proof, saved, rows);
}

static void lift_pairs(LiftBudget *p, int first) {
  for (int h = first; h < count; h++) {
    const Chain *r = proof + h;
    if (r->n < 4 || r->n > LIFT_STEPS) {
      continue;
    }
    for (int j = 2; j <= r->n; j++) {
      if (!p->proposals || !p->reproofs) {
        return;
      }
      p->proposals--;
      Chain next;
      if (lift_change(proof + count, r->t + j - 2, r->t + j) && lift_reuse(&next, r, count)) {
        lift_reprove(p, h, &next);
      }
    }
  }
}

static int lift_share(int score) {
  if (count + 2 >= MAX) {
    return score;
  }
  static Chain before[MAX];
  int        rows = count;
  LiftBudget p = {score, rows, LIFT_PROPOSALS, LIFT_REPROOFS};
  exact_cap = 1;
  copy_walk(before, proof, rows);
  lift_pairs(&p, 2);
  for (int h = 2; h + 1 < rows && p.proposals && p.reproofs; h++) {
    const Chain *r = before + h;
    if (*r->name != 'L' || r->n < 3) {
      continue;
    }
    // Leave one end step in the host, or the whole slice would
    // only reproduce the generalization already tried by lift_search.
    for (int start = 0; start <= 1; start++) {
      int end = r->n - 1 + start;
      Chain c;
      count = rows;
      copy_walk(proof, before, rows);
      if (!lift_fragment(&c, r, start, end) || same(r->t + start, r->t + end)) {
        continue;
      }
      lift_insert(h, &c);
      Chain *host = proof + h + 1;
      host->n = 2;
      host->t[1] = r->t[start ? 1 : end];
      host->t[2] = r->t[r->n];
      host->rule[1] = start ? r->rule[1] : h;
      host->rule[2] = start ? h : r->rule[r->n];
      lift_pairs(&p, h + 2);
    }
  }
  count = p.rows;
  copy_walk(proof, p.low < score ? best : before, count);
  return p.low < score ? lift_search(p.low) : score;
}
