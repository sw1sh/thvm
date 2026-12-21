// Derive commutativity through a law mined from its own ancestors. The
// detour alone saves nothing. It pays when later rows cite the same law
// with the children of one node exchanged.
enum { PIVOT_SIZE = 14, PIVOT_LAWS = 24, PIVOT_CONFLICTS = 40000, PIVOT_BUDGET = 320000 };

typedef struct {
  int   low, size, rows, left, laws;
  Chain chosen[MAX];
} PivotPlan;

// Put the ancestors of one row first and keep both groups in order. The
// path model reorders children only in the rows behind commutativity.
static int pivot_ahead(int top) {
  static Chain before[MAX];
  uint64_t     need = UINT64_C(1) << top;
  for (int h = top; h >= 2; h--) {
    if (need >> h & 1) {
      for (int j = 1; j <= proof[h].n; j++) {
        need |= UINT64_C(1) << abs(proof[h].rule[j]);
      }
    }
  }
  copy_walk(before, proof, count);
  int where[MAX] = {0, 1}, n = 2;
  for (int pass = 1; pass >= 0; pass--) {
    for (int h = 2; h < count; h++) {
      if ((int)(need >> h & 1) != pass) {
        continue;
      }
      Chain *r = proof + n;
      copy_chain(r, before + h);
      for (int j = 1; j <= r->n; j++) {
        int id = where[abs(r->rule[j])];
        require(id);
        r->rule[j] = r->rule[j] < 0 ? -id : id;
      }
      where[h] = n++;
    }
  }
  return where[top];
}

// Prove each version of a law with the children of one node exchanged.
static int pivot_flips(Chain *out, int law, int comm) {
  const Chain *r = proof + law;
  int          n = 0;
  for (int side = 1; side >= 0; side--) {
    const Term *t = r->t + (side ? r->n : 0), *other = r->t + (side ? 0 : r->n);
    for (int i = 0; i < t->n; i++) {
      if (t->s[i]) {
        continue;
      }
      Chain   c = {.n = 2, .rule = {0, side ? law : -law, comm}, .t = {*other, *t}};
      CdclLit bits[CAP] = {0};
      Byte    fixed[1] = {0};
      // Literal one is true and exchanges just this node.
      bits[i] = 1u;
      swap_render(c.t + 2, t->s, bits, fixed);
      if (!same(c.t + 2, t) && !same(c.t + 2, other)) {
        out[n++] = c;
      }
    }
  }
  return n;
}

// Accept fewer rewrites, or the same number with smaller terms.
static int pivot_solve(PivotPlan *p) {
  int limit = p->left < PIVOT_CONFLICTS ? p->left : PIVOT_CONFLICTS;
  int score = swap_routes(p->low + 1, (u32)limit, &p->left);
  if (score > p->low) {
    return 0;
  }
  check_chains();
  int size = area(), shorter = score < p->low;
  if (shorter || size < p->size) {
    p->low = score;
    p->size = size;
    p->rows = count;
    copy_walk(p->chosen, proof, count);
  }
  return shorter;
}

// The law already stands before commutativity, whose proof cites it.
static int pivot_try(PivotPlan *p, int comm) {
  static Chain before[MAX];
  Chain        flips[2 * CAP];
  int          top = pivot_ahead(comm), rows = count, n = pivot_flips(flips, top - 1, top);
  copy_walk(before, proof, rows);
  for (int i = 0; i < n && p->left > 0; i++) {
    lift_insert(top + 1, flips + i);
    if (pivot_solve(p)) {
      return 1;
    }
    count = rows;
    copy_walk(proof, before, rows);
  }
  return 0;
}

static int pivot_laws(PivotPlan *p, const Chain *input, int rows, int comm) {
  static Chain pool[MAXLAW];
  int          n = 0;
  mine_laws(1, comm - 1);
  for (int k = 0; k < nlaws; k++) {
    if (laws[k].t[0].n + laws[k].t[laws[k].n].n <= PIVOT_SIZE) {
      copy_chain(pool + n++, laws + k);
    }
  }
  const Chain *r = input + comm;
  for (int k = 0; k < n; k++) {
    for (int len = r->n; len >= 3; len--) {
      for (int i = 0; i + len <= r->n; i++) {
        if (!p->left || !p->laws) {
          return 0;
        }
        // Citing the new law has to save at least the cost of its proof.
        copy_chain(proof + rows, pool + k);
        copy_chain(proof + rows + 1, r);
        if (move(rows + 1, i, len, 0, ~(UINT64_C(1) << rows), 1) < pool[k].n) {
          continue;
        }
        Chain next = proof[rows + 1];
        p->laws--;
        lift_insert(comm, pool + k);
        for (int j = 1; j <= next.n; j++) {
          if (abs(next.rule[j]) == rows) {
            next.rule[j] = next.rule[j] < 0 ? -comm : comm;
          }
        }
        next.walk_id = 0;
        copy_chain(proof + comm + 1, &next);
        if (pivot_try(p, comm + 1)) {
          return 1;
        }
        count = rows;
        copy_walk(proof, input, rows);
      }
    }
  }
  return 0;
}

static int pivot_search(int score) {
  static Chain     input[MAX];
  static PivotPlan p;
  int              uses, words, rows = count, comm = swap_prefix(&uses, &words);
  if (comm < 3 || comm == count - 1 || count + 3 >= MAX) {
    return score;
  }
  exact_cap = 1;
  p.low = score;
  p.size = area();
  p.rows = rows;
  p.left = PIVOT_BUDGET;
  p.laws = PIVOT_LAWS;
  copy_walk(input, proof, rows);
  copy_walk(p.chosen, proof, rows);
  if (!pivot_laws(&p, input, rows, comm) && p.left) {
    // The order alone can already free some rows.
    count = rows;
    copy_walk(proof, input, rows);
    pivot_ahead(comm);
    pivot_solve(&p);
  }
  count = p.rows;
  copy_walk(proof, p.chosen, count);
  check_chains();
  return p.low;
}
