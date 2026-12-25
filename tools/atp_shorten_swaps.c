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

enum { SWAP_LIMIT = 64, SWAP_COUNTER = 262144, SWAP_LOCAL = 512, SWAP_CHOICES = 16384 };

typedef struct {
  CdclLit use;
  int     rule;
} SwapOption;

typedef struct {
  CdclLit *in, *out;
  int      start, end;
} SwapTerm;

typedef struct {
  Cdcl       *sat;
  int         comm, n, ok, choices;
  SwapOption *option;
  CdclLit    *paid, *enabled;
  SwapTerm    term[MAX][TERMS];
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

typedef struct {
  const Byte    *term;
  const CdclLit *bits;
} SwapView;

typedef struct SwapTask {
  SwapView               pattern, instance;
  const struct SwapTask *next;
  int                    rigid;
} SwapTask;

typedef struct {
  SwapPlan *plan;
  SwapView  env[FRESH];
  CdclLit   a[2 * CAP], b[2 * CAP];
  int       rule, start, budget;
} SwapMatch;

static SwapView swap_part(SwapView x, int i) {
  return (SwapView){x.term + i, x.bits + i};
}

static int swap_compatible(SwapView x, SwapView y) {
  if (*x.term || *y.term) {
    return *x.term == *y.term;
  }
  return span(x.term) == span(y.term);
}

// Collect equalities only along a complete two-sided match. In a rigid
// comparison only child order can change, including in repeated bindings.
static void swap_align(SwapMatch *m, const SwapTask *job, int n, int turns) {
  SwapPlan *p = m->plan;
  if (!p->ok || --m->budget < 0 || p->choices - m->start >= SWAP_LOCAL) {
    return;
  }
  if (!job) {
    if (p->choices == SWAP_CHOICES) {
      p->ok = 0;
      return;
    }
    CdclLit use = swap_bit(p);
    p->option[p->choices++] = (SwapOption){use, m->rule};
    if (p->enabled && abs(m->rule) > p->comm) {
      swap_imply(p, use, 1u, p->enabled[abs(m->rule)]);
    }
    for (int i = 0; i < n; i++) {
      if (m->a[i] != m->b[i]) {
        swap_imply(p, use, m->a[i], m->b[i]);
        swap_imply(p, use, m->b[i], m->a[i]);
      }
    }
    return;
  }
  SwapView x = job->pattern, y = job->instance;
  int v = *x.term;
  if (v && !job->rigid) {
    SwapView old = m->env[v];
    if (!old.term) {
      m->env[v] = y;
      swap_align(m, job->next, n, turns);
      m->env[v] = old;
    } else if (p->enabled) {
      if (swap_compatible(old, y)) {
        SwapTask both = {old, y, job->next, 1};
        swap_align(m, &both, n, turns);
      }
    } else {
      int width = span(y.term);
      if (width == span(old.term) && !memcmp(y.term, old.term, width)) {
        memcpy(m->a + n, old.bits, width * sizeof(CdclLit));
        memcpy(m->b + n, y.bits, width * sizeof(CdclLit));
        swap_align(m, job->next, n + width, turns);
      }
    }
    return;
  }
  if (v || *y.term) {
    if (v == *y.term) {
      swap_align(m, job->next, n, turns);
    }
    return;
  }
  if (job->rigid && !swap_compatible(x, y)) {
    return;
  }
  int i = 1 + span(x.term + 1), j = 1 + span(y.term + 1);
  m->a[n] = *x.bits;
  for (int reverse = 0; reverse <= 1 && reverse <= turns; reverse++) {
    m->b[n] = *y.bits ^ (CdclLit)reverse;
    if (m->a[n] == (m->b[n] ^ 1u)) {
      continue;
    }
    SwapTask right = {swap_part(x, i), swap_part(y, reverse ? 1 : j), job->next, job->rigid};
    SwapTask left  = {swap_part(x, 1), swap_part(y, reverse ? j : 1), &right, job->rigid};
    swap_align(m, &left, n + 1, turns - reverse);
  }
}

static void swap_cite(SwapMatch *m, int rule, SwapView x, SwapView y,
                      const SwapTask *context, int n, int turns) {
  int id = abs(rule);
  const Chain *r = proof + id;
  int from = rule > 0 ? 0 : r->n, to = r->n - from;
  if (span(x.term) < r->t[from].n || span(y.term) < r->t[to].n) {
    return;
  }
  const SwapTerm *ends = m->plan->term[id];
  const CdclLit  *a = ends[0].in, *b = ends[r->n].out;
  SwapTask        rhs = {{r->t[to].s, to ? b : a}, y, context, 0};
  SwapTask        lhs = {{r->t[from].s, from ? b : a}, x, &rhs, 0};
  m->rule = rule;
  swap_align(m, &lhs, n, turns);
}

static void swap_candidates(SwapMatch *m, int h, int ref, SwapView x, SwapView y,
                            const SwapTask *context, int n, int turns) {
  if (ref) {
    swap_cite(m, ref, x, y, context, n, turns);
  }
  for (int i = 1; i < h && m->plan->ok && m->budget > 0; i++) {
    if (i == m->plan->comm) {
      continue;
    }
    if (i != ref) {
      swap_cite(m, i, x, y, context, n, turns);
    }
    if (-i != ref) {
      swap_cite(m, -i, x, y, context, n, turns);
    }
  }
}

static void swap_choose(SwapPlan *p, int h, int j, int site, int u, int v) {
  const Term *a = proof[h].t + j - 1, *b = a + 1;
  const CdclLit *x = p->term[h][j - 1].out, *y = p->term[h][j].in;
  SwapMatch m = {.plan = p, .start = p->choices, .budget = 80000};
  int n = 0;
  for (int i = 0; i < site; i++) {
    m.a[n] = x[i];
    m.b[n++] = y[i];
  }
  for (int i = 0; i < a->n - u; i++) {
    m.a[n] = x[u + i];
    m.b[n++] = y[v + i];
  }
  SwapView src = {a->s + site, x + site}, dst = {b->s + site, y + site};
  int ref = proof[h].rule[j];
  swap_candidates(&m, h, ref, src, dst, NULL, n, 2);
  CdclLit clauses[SWAP_LOCAL];
  for (int i = m.start; i < p->choices; i++) {
    clauses[i - m.start] = p->option[i].use;
  }
  p->term[h][j].start = m.start;
  p->term[h][j].end = p->choices;
  p->ok = p->ok && p->choices > m.start &&
          cdcl_add_clause(p->sat, clauses, (u32)(p->choices - m.start));
}

static void swap_step(SwapPlan *p, int h, int j) {
  const Chain *r = proof + h;
  const Term  *a = r->t + j - 1, *b = a + 1;
  int signed_id = r->rule[j], id = abs(signed_id);
  int i = rewrite_site(a, b, signed_id);
  require(i >= 0);
  const CdclLit *x = p->term[h][j - 1].out, *y = p->term[h][j].in;
  if (givens && id == 1 && is_given(a, b)) {
    // A law taken as given has to keep both of its terms.
    for (int k = 0; k < a->n + b->n; k++) {
      swap_equal(p, k < a->n ? x[k] : y[k - a->n], 0u, 0);
    }
    return;
  }
  int u = i + span(a->s + i), v = i + span(b->s + i);
  if (p->option && id != p->comm) {
    swap_choose(p, h, j, i, u, v);
    return;
  }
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

static void swap_begin(SwapPlan *p) {
  static CdclLit fixed[CAP];
  require(swap_bit(p) == 0u);
  p->ok = cdcl_add_clause(p->sat, (CdclLit[]){1u}, 1u);
  for (int h = 1; h <= p->comm; h++) {
    p->term[h][0].in = p->term[h][proof[h].n].out = fixed;
  }
}

static CdclLit *swap_sides(SwapPlan *p, int h, CdclLit *cells) {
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
  return cells;
}

static void swap_build(SwapPlan *p, CdclLit *cells) {
  swap_begin(p);
  for (int h = p->comm + 1; h < count && p->ok; h++) {
    cells = swap_sides(p, h, cells);
    for (int j = 1; j <= proof[h].n && p->ok; j++) {
      swap_step(p, h, j);
    }
  }
}

// Sequential counter. A negative assumption on bit k excludes k or
// more exchanges without rebuilding the formula between solves.
static void swap_counter(SwapPlan *p, CdclLit *limit, int cap) {
  CdclLit next[cap + 1];
  memcpy(next, limit, sizeof(next));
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
  if (!rule || r->n + 1 >= TERMS || !valid(r->t + r->n, t, rule)) {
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
    if (p->enabled && !swap_on(model, p->enabled[h])) {
      continue;
    }
    for (int j = 0; j <= before->n; j++) {
      const Term     *t = before->t + j;
      const SwapTerm *f = &p->term[h][j];
      if (f->start < 0) {
        continue;
      }
      CdclLit current[CAP];
      memcpy(current, f->in, t->n * sizeof(*current));
      Term u = {0};
      swap_render(&u, t->s, current, model);
      if (!j) {
        r->t[0] = u;
      } else {
        int rule = before->rule[j];
        for (int k = f->start; k < f->end; k++) {
          if (swap_on(model, p->option[k].use)) {
            rule = p->option[k].rule;
            break;
          }
        }
        if (!swap_append(r, &u, rule)) {
          return 0;
        }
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
    if ((!r->n && (!p->enabled || *r->name != 'L')) ||
        (*r->name != 'L' && (!same(r->t, before->t) ||
        !same(r->t + r->n, before->t + before->n)))) {
      return 0;
    }
  }
  return 1;
}

static void erase_loops(void);

static int swap_prefix(int *nuses, int *nwords) {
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
  *nuses = uses;
  *nwords = words;
  return comm;
}

static int swap_search(int score, int joint) {
  int uses, words, comm = swap_prefix(&uses, &words);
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
  if (joint) {
    p->option = malloc(SWAP_CHOICES * sizeof(*p->option));
  }
  if (p->sat && (!joint || p->option)) {
    p->sat->mem_limit = (u64)1 << 24;
    p->comm = comm;
    p->paid = cells + 2 * words;
    p->ok = 1;
    swap_build(p, cells);
    CdclLit limit[SWAP_LIMIT + 2] = {1u};
    // Keep the fixed-citation counter layout reproducible. The joint
    // search asks for one improvement and uses the first model.
    swap_counter(p, limit, joint ? uses : uses + 1);
    Byte *model = malloc(p->sat->nvars);
    int found = 0;
    for (int k = uses; k && model && p->ok; k--) {
      CdclLit bound = limit[k] ^ 1u;
      if (cdcl_solve(p->sat, &bound, 1u, 50000u) != 1) {
        break;
      }
      memcpy(model, p->sat->model, p->sat->nvars);
      found = 1;
      if (joint) {
        break;
      }
    }
    if (found) {
      static Chain original[MAX];
      int rows = count;
      copy_walk(original, proof, rows);
      int next = score;
      if (swap_rebuild(p, model, original)) {
        if (joint) {
          erase_loops();
          joint_search(compact(0));
          next = lighten();
        } else {
          next = compact(0);
        }
      }
      if (next < score) {
        score = next;
      } else {
        count = rows;
        copy_walk(proof, original, rows);
      }
    }
    free(model);
  }
  cdcl_free(p->sat);
  free(p->option);
  free(p);
  free(cells);
  return score;
}

static int swap_paths(int score) {
  return swap_search(score, 0);
}
