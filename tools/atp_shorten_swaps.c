// Reuse the prover's conflict-driven clause learning solver without
// loading the term heap into the standalone single-position search.
#include <math.h>
typedef uint8_t  u8;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
#define fn static inline
#include "../src/cdcl/_.c"
#include "../src/cdcl/solve.c"
#undef fn

enum { SWAP_LIMIT = 64, SWAP_COUNTER = 262144 };

typedef struct {
  CdclLit *in, *out;
} SwapTerm;

typedef struct {
  Cdcl     *sat;
  int       comm, n, ok;
  CdclLit  *paid;
  SwapTerm  term[MAX][TERMS];
} SwapPlan;

static CdclLit swap_bit(SwapPlan *p) {
  if (!p->ok) {
    return 0u;
  }
  u32 v = cdcl_new_var(p->sat);
  if (v == CDCL_NONE) {
    p->ok = 0;
    return 0u;
  }
  return cdcl_lit(v, 0);
}

// Literal zero is pinned false. A and B together imply C.
static void swap_imply(SwapPlan *p, CdclLit a, CdclLit b, CdclLit c) {
  if (p->ok) {
    p->ok = cdcl_add_clause(p->sat, (CdclLit[]){a ^ 1u, b ^ 1u, c}, 3u);
  }
}

// A different orientation costs one explicit commutativity step.
// Elsewhere the orientation must agree, including under substitutions.
static void swap_equal(SwapPlan *p, CdclLit a, CdclLit b, int soft) {
  if (a == b) {
    return;
  }
  CdclLit cost = 0u;
  if (soft) {
    cost = swap_bit(p);
    p->paid[p->n++] = cost;
  }
  swap_imply(p, a, b ^ 1u, cost);
  swap_imply(p, b, a ^ 1u, cost);
}

static void swap_copy(SwapPlan *p, const CdclLit *a, const CdclLit *b, int n) {
  for (int i = 0; i < n; i++) {
    swap_equal(p, a[i], b[i], 0);
  }
}

// Every application node in the pattern shares its bit with the
// instance. Each repeated variable shares a whole subtree of bits.
static void swap_face(SwapPlan *p, const Term *pat, const CdclLit *side,
                      const Byte *s, const CdclLit *bits, const CdclLit **env) {
  int i = 0;
  for (int j = 0; j < pat->n; j++) {
    int v = pat->s[j];
    if (!v) {
      swap_equal(p, side[j], bits[i++], 0);
    } else {
      int n = span(s + i);
      if (env[v]) {
        swap_copy(p, env[v], bits + i, n);
      } else {
        env[v] = bits + i;
      }
      i += n;
    }
  }
}

static void swap_step(SwapPlan *p, int h, int j) {
  const Chain *r = proof + h;
  const Term  *a = r->t + j - 1, *b = a + 1;
  int signed_id = r->rule[j], id = abs(signed_id);
  int i = rewrite_site(a, b, signed_id);
  require(i >= 0);
  const CdclLit *x = p->term[h][j - 1].out, *y = p->term[h][j].in;
  int u = i + span(a->s + i), v = i + span(b->s + i);
  swap_copy(p, x, y, i);
  swap_copy(p, x + u, y + v, a->n - u);
  if (id == p->comm) {
    int l = span(a->s + i + 1), rgt = u - i - 1 - l;
    swap_copy(p, x + i + 1, y + i + 1 + rgt, l);
    swap_copy(p, x + i + 1 + l, y + i + 1, rgt);
    // Opposite bits undo the original exchange, so this site can disappear.
    swap_equal(p, x[i], y[i] ^ 1u, 1);
    return;
  }
  const Chain *rule = proof + id;
  const CdclLit *env[FRESH] = {0};
  int from = signed_id > 0 ? 0 : rule->n, to = rule->n - from;
  const CdclLit *lhs = p->term[id][0].in, *rhs = p->term[id][rule->n].out;
  swap_face(p, rule->t + from, from ? rhs : lhs, a->s + i, x + i, env);
  swap_face(p, rule->t + to, to ? rhs : lhs, b->s + i, y + i, env);
}

static void swap_build(SwapPlan *p, CdclLit *cells) {
  static CdclLit fixed[CAP];
  require(swap_bit(p) == 0u);
  p->ok = cdcl_add_clause(p->sat, (CdclLit[]){1u}, 1u);
  for (int h = 1; h <= p->comm; h++) {
    p->term[h][0].in = p->term[h][proof[h].n].out = fixed;
  }
  for (int h = p->comm + 1; h < count && p->ok; h++) {
    const Chain *r = proof + h;
    int target = *r->name != 'L';
    for (int j = 0; j <= r->n; j++) {
      const Term *t = r->t + j;
      SwapTerm   *f = &p->term[h][j];
      f->in = cells;
      f->out = cells + t->n;
      cells += 2 * t->n;
      for (int i = 0; i < t->n; i++) {
        if (!t->s[i]) {
          f->in[i] = target && !j ? 0u : swap_bit(p);
          f->out[i] = target && j == r->n ? 0u : swap_bit(p);
          swap_equal(p, f->in[i], f->out[i], 1);
        }
      }
    }
    for (int j = 1; j <= r->n; j++) {
      swap_step(p, h, j);
    }
  }
}

// Sequential counter. A negative assumption on bit k excludes k or
// more exchanges without rebuilding the formula between solves.
static void swap_counter(SwapPlan *p, CdclLit *limit, int cap) {
  CdclLit next[SWAP_LIMIT + 2] = {1u};
  for (int i = 0; i < p->n && p->ok; i++) {
    for (int j = 1; j <= cap && j <= i + 1; j++) {
      next[j] = swap_bit(p);
      swap_imply(p, limit[j], 1u, next[j]);
      swap_imply(p, limit[j - 1], p->paid[i], next[j]);
    }
    memcpy(limit, next, (cap + 1) * sizeof(*limit));
  }
}

static int swap_on(const Byte *model, CdclLit l) {
  return model[cdcl_var(l)] ^ (l & 1u);
}

static void swap_render(Term *out, const Byte *s, const CdclLit *bits, const Byte *model) {
  out->s[out->n++] = *s;
  if (!*s) {
    int b = 1 + span(s + 1), reverse = swap_on(model, bits[0]);
    int first = reverse ? b : 1, second = reverse ? 1 : b;
    swap_render(out, s + first, bits + first, model);
    swap_render(out, s + second, bits + second, model);
  }
}

static int swap_append(Chain *r, const Term *t, int rule) {
  if (same(t, r->t + r->n)) {
    return 1;
  }
  if (r->n + 1 >= TERMS || !valid(r->t + r->n, t, rule)) {
    return 0;
  }
  r->t[++r->n] = *t;
  r->rule[r->n] = rule;
  return 1;
}

// Render one changed node at a time. A satisfying assignment is only a
// proposal until every transition has replayed as one signed rewrite.
static int swap_rebuild(const SwapPlan *p, const Byte *model, const Chain *original) {
  for (int h = p->comm + 1; h < count; h++) {
    const Chain *before = original + h;
    Chain *r = proof + h;
    r->n = 0;
    for (int j = 0; j <= before->n; j++) {
      const Term     *t = before->t + j;
      const SwapTerm *f = &p->term[h][j];
      CdclLit current[CAP];
      memcpy(current, f->in, t->n * sizeof(*current));
      Term u = {0};
      swap_render(&u, t->s, current, model);
      if (!j) {
        r->t[0] = u;
      } else if (!swap_append(r, &u, before->rule[j])) {
        return 0;
      }
      for (int i = 0; i < t->n; i++) {
        if (swap_on(model, current[i]) == swap_on(model, f->out[i])) {
          continue;
        }
        current[i] = f->out[i];
        u.n = 0;
        swap_render(&u, t->s, current, model);
        if (!swap_append(r, &u, p->comm)) {
          return 0;
        }
      }
    }
    if (!r->n || (*r->name != 'L' && (!same(r->t, before->t) ||
        !same(r->t + r->n, before->t + before->n)))) {
      return 0;
    }
  }
  return 1;
}

static int swap_paths(int score) {
  int comm = 0, uses = 0, words = 0;
  for (int h = 1; h < count; h++) {
    const Chain *r = proof + h;
    if (!comm) {
      const Term *x = r->t, *y = x + r->n;
      if (x->n == 3 && y->n == 3 && x->s[1] != x->s[2] &&
          x->s[1] == y->s[2] && x->s[2] == y->s[1]) {
        comm = h;
      }
      continue;
    }
    for (int j = 0; j <= r->n; j++) {
      words += r->t[j].n;
      uses += j && abs(r->rule[j]) == comm;
    }
  }
  if (!uses || uses > SWAP_LIMIT || (words + uses) * (uses + 1) > SWAP_COUNTER) {
    return score;
  }
  SwapPlan *p = calloc(1, sizeof(*p));
  CdclLit *cells = calloc(3 * words + uses, sizeof(*cells));
  if (!p || !cells) {
    free(p);
    free(cells);
    return score;
  }
  p->sat = cdcl_new();
  if (p->sat) {
    p->comm = comm;
    p->paid = cells + 2 * words;
    p->ok = 1;
    swap_build(p, cells);
    CdclLit limit[SWAP_LIMIT + 2] = {1u};
    swap_counter(p, limit, uses + 1);
    Byte *model = malloc(p->sat->nvars);
    int found = 0;
    for (int k = uses; k && model && p->ok; k--) {
      CdclLit bound = limit[k] ^ 1u;
      if (cdcl_solve(p->sat, &bound, 1u, 50000u) != 1) {
        break;
      }
      memcpy(model, p->sat->model, p->sat->nvars);
      found = 1;
    }
    if (found) {
      static Chain original[MAX];
      int rows = count;
      copy_walk(original, proof, rows);
      int next = swap_rebuild(p, model, original) ? compact(0) : score;
      if (next < score) {
        score = next;
      } else {
        count = rows;
        copy_walk(proof, original, rows);
      }
    }
    free(model);
    cdcl_free(p->sat);
  }
  free(p);
  free(cells);
  return score;
}
