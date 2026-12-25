#define _POSIX_C_SOURCE 200809L
#include <unistd.h>
#include <sys/wait.h>
#include <sys/resource.h>
// Random walks over explicit NAND rewrite chains. A move changes the
// interior of a segment, so every later citation remains valid.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#ifdef ATP_SHORTEN_TERMS
  enum { TERMS = ATP_SHORTEN_TERMS };
  _Static_assert(TERMS >= 64 && TERMS <= 256, "invalid chain capacity");
#elif defined(ATP_SHORTEN_LONG)
  enum { TERMS = 96 };
#else
  enum { TERMS = 64 };
#endif

#ifdef ATP_SHORTEN_PEAK
_Static_assert(ATP_SHORTEN_PEAK > 0 && ATP_SHORTEN_PEAK <= 255, "invalid NAND peak");
enum { CAP = 2 * ATP_SHORTEN_PEAK + 1, INLINE_STEPS = TERMS - 2 };
#elif defined(ATP_SHORTEN_WIDE)
enum { CAP = 191, INLINE_STEPS = TERMS - 1 };
#else
enum { CAP = 127, INLINE_STEPS = TERMS - 2 };
#endif
#ifdef ATP_SHORTEN_DISCOVER
// Two independently fresh rule applications on each side.
enum { NVAR = 131, FRONTIER_LIMIT = 2048 };
#else
enum { NVAR = 79, FRONTIER_LIMIT = 512 };
#endif
enum { MAX = 64, FRESH = 27 };
typedef unsigned char Byte;
// Prefix notation: 0 is application, 1..26 are rigid letters.
typedef struct {
  int  n;
  Byte s[CAP];
} Term;
typedef struct {
  char name[12];
  int  n, rule[TERMS], walk_id;
  Term t[TERMS];
} Chain;
typedef struct {
  int  rule;
  uint16_t site, after, pre, post;
  // Subterms left after the first pre symbols, less one. An edit built
  // by hand has zero for both, and its whole term is compared.
  int16_t open;
  Term t;
  uint64_t fixed, leaf, odd, second;
  uint64_t tail, mask;
} Edit;

static Chain proof[MAX], best[MAX];
static int   count;
static int   peak_limit, revisit, schedule;
static int peak_rank(void);
// Preserve the older walk stream. Joint search includes the boundary.
static int exact_cap;
static int term_limit = CAP;
static Edit  left[2 * MAX * CAP], right[2 * MAX * CAP];
static uint32_t seed;

static void require(int ok) {
  if (!ok) {
    fprintf(stderr, "Invalid chain or bound exceeded\n");
    exit(2);
  }
}

static uint32_t draw(void) {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return seed;
}

static int span(const Byte *s) {
  int i = 0, pending = 1;
  while (pending) {
    pending += s[i++] ? -1 : 1;
  }
  return i;
}

static const char *parse(const char *s, Term *t) {
  require(t->n < CAP);
  if (*s == '(') {
    t->s[t->n++] = 0;
    s = parse(parse(s + 1, t), t);
    require(*s == ')');
  } else {
    require(*s >= 'a' && *s <= 'z');
    t->s[t->n++] = *s - 'a' + 1;
  }
  return s + 1;
}

static const Byte *show(const Byte *s) {
  if (*s) {
    putchar('a' + *s - 1);
    return s + 1;
  }
  putchar('(');
  s = show(show(s + 1));
  putchar(')');
  return s;
}

static int same(const Term *a, const Term *b) {
  return a->n == b->n && !memcmp(a->s, b->s, a->n);
}

// Match both sides with one environment, allowing a variable to occur
// only in the replacement. The surrounding context must agree exactly.
static int match_at(const Byte *p, const Byte *s, const Byte **env,
                    const Byte *base, const uint16_t *width) {
  int pending = 1;
  while (pending) {
    Byte v = *p++;
    if (!v) {
      if (*s++) {
        return 0;
      }
      pending++;
      continue;
    }
    pending--;
    if (!env[v]) {
      env[v] = s;
      if (!pending) {
        return 1;
      }
    } else if (*env[v] != *s) {
      return 0;
    }
    int n = width ? width[s - base] : span(s);
    if (env[v] != s && (n != (width ? width[env[v] - base] : span(env[v])) || memcmp(s, env[v], n))) {
      return 0;
    }
    s += n;
  }
  return 1;
}

// Two-sided replay can bind variables in different terms.
static int match(const Byte *p, const Byte *s, const Byte **env) {
  return match_at(p, s, env, NULL, NULL);
}

#ifdef ATP_SHORTEN_DISCOVER
// Laws taken as given while a pass works on one part of a proof.
static Term given[MAX][2];
static int  givens;

static int is_given(const Term *a, const Term *b) {
  for (int k = 0; k < givens; k++) {
    if ((same(a, given[k]) && same(b, given[k] + 1)) || (same(b, given[k]) && same(a, given[k] + 1))) {
      return 1;
    }
  }
  return 0;
}
#endif

static int rewrite_site(const Term *a, const Term *b, int rule) {
#ifdef ATP_SHORTEN_DISCOVER
  if (givens && abs(rule) == 1 && is_given(a, b)) {
    return 0;
  }
#endif
  const Chain *r = &proof[abs(rule)];
  const Term *p = r->t + (rule > 0 ? 0 : r->n);
  const Term *q = r->t + (rule > 0 ? r->n : 0);
  for (int i = 0; i + p->n <= a->n && i + q->n <= b->n; i++) {
    int x = i + span(a->s + i), y = i + span(b->s + i);
    const Byte *env[FRESH] = {0};
    if (a->n - x == b->n - y && !memcmp(a->s + x, b->s + y, a->n - x) &&
        match(p->s, a->s + i, env) && match(q->s, b->s + i, env)) {
      return i;
    }
    if (a->s[i] != b->s[i]) {
      break;
    }
  }
  return -1;
}

static int valid(const Term *a, const Term *b, int rule) {
  return rewrite_site(a, b, rule) >= 0;
}

static int lookup(const char *name) {
  for (int i = 1; i < count; i++) {
    if (!strcmp(proof[i].name, name)) {
      return i;
    }
  }
  return 0;
}

// Inlining can specialize a real rewrite to an identity. Check the citation
// before dropping it, including on input from a previous search.
static void check_chains(void) {
  for (int i = 2; i < count; i++) {
    Chain *c = proof + i;
    int    n = 0;
    for (int j = 1; j <= c->n; j++) {
      int r = c->rule[j];
      require(r && abs(r) < i && valid(c->t + n, c->t + j, r));
      if (same(c->t + n, c->t + j)) {
        continue;
      }
      if (++n != j) {
        c->rule[n] = r;
        c->t[n] = c->t[j];
      }
    }
    require(n > 0);
    c->n = n;
  }
}

static void read_proof(void) {
  char line[2048], name[12], a[768], b[768];
  Chain *c = NULL;
  Term   end = {0};
  while (fgets(line, sizeof(line), stdin)) {
    if (sscanf(line, "A  %767s = %767s", a, b) == 2) {
      require(!count);
      c = &proof[++count];
      strcpy(c->name, "A");
      c->n = 1;
      require(!*parse(a, c->t) && !*parse(b, c->t + 1));
      end = c->t[1];
    } else if (sscanf(line, "## %11s  `%767s = %767[^`]", name, a, b) == 3) {
      require(c && c->n && same(&end, c->t + c->n) && count + 1 < MAX && !lookup(name) && strcmp(c->name, name));
      c = &proof[++count];
      strcpy(c->name, name);
      end.n = 0;
      require(!*parse(b, &end));
      Term first = {0};
      require(!*parse(a, &first));
      require(fgets(line, sizeof(line), stdin) && fgets(line, sizeof(line), stdin) &&
              fgets(line, sizeof(line), stdin) && sscanf(line, "%767s", a) == 1);
      require(!*parse(a, c->t) && same(&first, c->t));
    } else if (*line == '+' || *line == '-') {
      require(count > 1 && c->n + 1 < TERMS && sscanf(line + 1, "%11s %767s", name, a) == 2);
      int r = lookup(name);
      require(r && !*parse(a, &c->t[++c->n]));
      c->rule[c->n] = *line == '+' ? r : -r;
    }
  }
  require(c && c->n && same(&end, c->t + c->n) && count + 1 < MAX);
  count++;
  check_chains();
}

static void check_goal(const char *name, const char *lhs, const char *rhs) {
  Term a = {0}, b = {0};
  int  i = lookup(name);
  require(i && !*parse(lhs, &a) && !*parse(rhs, &b));
  require(same(&a, proof[i].t) && same(&b, proof[i].t + proof[i].n));
}

static int         wolfram, commute;
static const char *axiom[2] = {"((a((ba)a))(b(ca)))", "b"};

static void select_problem(const char *arg) {
  wolfram = !strcmp(arg, "--problem=wolfram") ||
            !strcmp(arg, "--problem=wolfram-commutativity");
  commute = !strcmp(arg, "--problem=wolfram-commutativity") ||
            !strcmp(arg, "--problem=alternate-commutativity");
  require(wolfram || commute || !strcmp(arg, "--problem=alternate"));
  if (wolfram) {
    axiom[0] = "(((ab)c)(a((ac)a)))";
    axiom[1] = "c";
  }
}

static void check_axiom(void) {
  check_goal("A", axiom[0], axiom[1]);
}

// The tests replace the axiom and these targets by a smaller problem.
static struct {
  const char *name, *lhs, *rhs;
} sheffer[3] = {
  {"T1", "((aa)(aa))", "a"},
  {"T2", "(a(b(bb)))", "(aa)"},
  {"T3", "(((aa)b)((cc)b))", "((b(ac))(b(ac)))"}
};

static void check_problem(void) {
  check_axiom();
  if (commute) {
    check_goal("TC", "(ab)", "(ba)");
    return;
  }
  for (int i = 0; i < 3; i++) {
    check_goal(sheffer[i].name, sheffer[i].lhs, sheffer[i].rhs);
  }
}

#ifdef ATP_SHORTEN_DISCOVER
static int  part_on, part_behind;
static void part_restore(void);
#endif

static void emit(void) {
#ifdef ATP_SHORTEN_DISCOVER
  if (part_on) {
    part_restore();
  }
#endif
  check_chains();
  puts("# Algorithmic search\n\n## Axiom\n\n```text");
  for (int i = 1; i < count; i++) {
    Chain *c = proof + i;
    if (i == 1) {
      printf("A  ");
    } else {
      printf("\n## %s  `", c->name);
    }
    show(c->t->s);
    printf(" = ");
    show(c->t[c->n].s);
    if (i > 1) {
      printf("`\n\n```text\n      ");
      show(c->t->s);
      for (int j = 1; j <= c->n; j++) {
        int r = c->rule[j];
        printf("\n%c%-4s ", r > 0 ? '+' : '-', proof[abs(r)].name);
        show(c->t[j].s);
      }
    }
    puts("\n```");
  }
}

// Fixed symbols at the same tree position must agree. Skip existential
// variables and positions deeper than the mask. Unification still checks
// repeated variables and any symbol differences outside these bit planes.
static void signature_symbol(Edit *e, Byte v, unsigned pos) {
  uint64_t bit = UINT64_C(1) << pos;
  if (v >= FRESH) {
    return;
  }
  e->fixed |= bit;
  if (v) {
    e->leaf |= bit;
    if (v & 1) {
      e->odd |= bit;
    }
    if (v & 2) {
      e->second |= bit;
    }
  }
}

static const Byte *signature(Edit *e, const Byte *p, unsigned pos) {
  if (pos >= 64) {
    return p + span(p);
  }
  Byte v = *p++;
  signature_symbol(e, v, pos);
  if (v) {
    return p;
  }
  p = signature(e, p, 2 * pos);
  return signature(e, p, 2 * pos + 1);
}

static int conflicts(const Edit *a, const Edit *b) {
  uint64_t diff = (a->leaf ^ b->leaf) | (a->odd ^ b->odd) | (a->second ^ b->second);
  if (a->fixed & b->fixed & diff) { return 1; }
  return ((a->tail ^ b->tail) & a->mask & b->mask) != 0;
}

// Substitutions can shift the suffix but cannot change its distance from the end.
static void suffix(Edit *e, const Term *t) {
  uint64_t tail = 0, mask = 0;
  for (int i = t->n - 1; i >= 0 && i >= t->n - 8 && t->s[i] < FRESH; i--) {
    tail |= (uint64_t)t->s[i] << (8 * (t->n - 1 - i));
    mask = (mask << 8) | 255;
  }
  e->tail = tail;
  e->mask = mask;
}

static void subtree_widths(const Term *t, uint16_t *width) {
  for (int i = t->n - 1; i >= 0; i--) {
    width[i] = t->s[i] ? 1 : 1 + width[i + 1] + width[i + 1 + width[i + 1]];
  }
}

// Add the signature of a term and find the tree position of each symbol.
// Positions the mask cannot hold become 64.
static void signature_sites(Edit *e, const Term *t, const uint16_t *width, Byte *site) {
  site[0] = 1;
  for (int i = 0; i < t->n; i++) {
    unsigned pos = site[i];
    Byte v = t->s[i];
    if (!v) {
      site[i + 1] = pos < 32 ? 2 * pos : 64;
      site[i + 1 + width[i + 1]] = pos < 32 ? 2 * pos + 1 : 64;
    }
    if (pos < 64) {
      signature_symbol(e, v, pos);
    }
  }
}

// The signature positions of the subterm at pos.
static uint64_t signature_below(unsigned pos) {
  uint64_t mask = 0;
  for (unsigned width = 1, row = pos; row < 64; row *= 2, width *= 2) {
    mask |= ((UINT64_C(1) << width) - 1) << row;
  }
  return mask;
}

static int open_after(const Byte *s, int n) {
  int open = 0;
  for (int i = 0; i < n; i++) {
    open += s[i] ? -1 : 1;
  }
  return open;
}

// A rewrite changes the signature only at and below its own position.
static void signature_edit(Edit *e, const Edit *before, const Byte *p, unsigned pos) {
  uint64_t keep = ~signature_below(pos);
  e->fixed = before->fixed & keep;
  e->leaf = before->leaf & keep;
  e->odd = before->odd & keep;
  e->second = before->second & keep;
  if (pos < 64) {
    signature(e, p, pos);
  }
}

// Rewrite only at the marked sites when they are given.
static int edits_at(const Term *t, int upto, int offset, Edit *out, uint64_t hidden,
                    const uint16_t *width, const Byte *marked) {
  int bound = exact_cap ? term_limit : term_limit - 1;
  int n = 0;
  Edit before;
  Byte site[CAP + 1];
  before.fixed = before.leaf = before.odd = before.second = 0;
  const Byte *env[FRESH];
  uint64_t visible = ~hidden & (upto == MAX ? UINT64_MAX : (UINT64_C(1) << upto) - 1) & ~UINT64_C(1);
  for (; visible; visible &= visible - 1) {
    int r = __builtin_ctzll(visible);
    Chain *c = proof + r;
    for (int sign = -1; sign <= 1; sign += 2) {
      Term *p = c->t + (sign > 0 ? 0 : c->n);
      Term *q = c->t + (sign > 0 ? c->n : 0);
      int lead = 0, vars = 0;
      while (!p->s[lead]) {
        lead++;
      }
      for (int i = 0; i < p->n + q->n; i++) {
        Byte v = i < p->n ? p->s[i] : q->s[i - p->n];
        vars = v > vars ? v : vars;
      }
      for (int i = 0; i + p->n <= t->n && i + q->n <= bound; i++) {
        if (width[i] < p->n || t->n - width[i] + q->n > bound || (marked && !marked[i])) { continue; }
        int open = 1;
        while (open < lead && !t->s[i + open]) {
          open++;
        }
        if (open < lead) { continue; }
        for (int v = 0; v <= vars; v++) {
          env[v] = NULL;
        }
        if (!match_at(p->s, t->s + i, env, t->s, width)) {
          continue;
        }
        Term *u = &out[n].t;
        memcpy(u->s, t->s, i);
        int k = i, end = i + width[i], first = -1, last = 0;
        int j = 0;
        for (; j < q->n && k < term_limit; j++) {
          Byte x = q->s[j];
          if (env[x]) {
            int m = width[env[x] - t->s];
            if (k + m > term_limit) {
              k = term_limit + 1;
              break;
            }
            memcpy(u->s + k, env[x], m);
            k += m;
          } else {
            if (x) {
              if (first < 0) {
                first = k;
              }
              last = k + 1;
            }
            u->s[k++] = x ? x + offset : 0;
          }
        }
        if (j != q->n || k + t->n - end > bound) {
          continue;
        }
        memcpy(u->s + k, t->s + end, t->n - end);
        u->n = k + t->n - end;
        if (!n) {
          signature_sites(&before, t, width, site);
        }
        signature_edit(out + n, &before, u->s + i, site[i]);
        suffix(out + n, u);
        out[n].pre = first < 0 ? u->n : first;
        out[n].post = u->n - last;
        out[n].open = open_after(u->s, out[n].pre);
        out[n].site = i;
        out[n].after = t->n - end;
        out[n++].rule = sign * r;
      }
    }
  }
  return n;
}

static int edits(const Term *t, int upto, int offset, Edit *out, uint64_t hidden) {
  uint16_t width[CAP];
  subtree_widths(t, width);
  return edits_at(t, upto, offset, out, hidden, width, NULL);
}

static const Byte *resolve(const Byte *x, const Byte **env) {
  while (env[*x]) {
    x = env[*x];
  }
  return x;
}

// Walk the symbols of a term once and descend only into substitutions.
static int occurs(Byte v, const Byte *s, const Byte **env) {
  for (int pending = 1; pending; s++) {
    if (!*s) {
      pending++;
      continue;
    }
    pending--;
    if (*s == v || (env[*s] && occurs(v, env[*s], env))) {
      return 1;
    }
  }
  return 0;
}

// One shared substitution. Few variables are bound per attempt, so undo
// the last use instead of clearing a table. Do not nest its uses.
static const Byte *binding[NVAR];
static Byte binding_log[NVAR];
static int  binding_count;

static const Byte **bindings(void) {
  while (binding_count) {
    binding[binding_log[--binding_count]] = NULL;
  }
  return binding;
}

static int unify(const Byte *a, const Byte *b, const Byte **env);

// Unify this many pairs of consecutive subterms.
static int unify_rest(const Byte *a, const Byte *b, int pending, const Byte **env) {
  while (pending) {
    if (*a == *b) {
      pending += *a ? -1 : 1;
      a++;
      b++;
      continue;
    }
    const Byte *x = resolve(a, env), *y = resolve(b, env);
    if (*x == *y) {
      if (!*x && !unify(x, y, env)) {
        return 0;
      }
    } else {
      if (*x < FRESH) {
        const Byte *swap = x;
        x = y;
        y = swap;
      }
      if (*x < FRESH || occurs(*x, y, env)) {
        return 0;
      }
      env[*x] = y;
      if (env == binding) {
        binding_log[binding_count++] = *x;
      }
    }
    if (--pending) {
      a += span(a);
      b += span(b);
    }
  }
  return 1;
}

static int unify(const Byte *a, const Byte *b, const Byte **env) {
  return unify_rest(a, b, 1, env);
}

static int instance(const Byte *s, const Byte **env, Term *u) {
  for (int pending = 1; pending; s++) {
    pending += *s ? -1 : 1;
    if (*s && env[*s]) {
      if (!instance(env[*s], env, u)) {
        return 0;
      }
      continue;
    }
    if (u->n == term_limit) {
      return 0;
    }
    u->s[u->n++] = *s >= FRESH ? 1 : *s;
  }
  return 1;
}

#ifdef ATP_SHORTEN_DISCOVER
static int boolean_limit;
static int boolean_cost(const Term *t);
static int boolean_peak(const Chain *r);
#endif

// Fresh variables cannot change the rigid prefix or suffix.
static int fixed_overlap(const Edit *l, const Edit *r) {
  int n = l->pre < r->pre ? l->pre : r->pre;
  int k = l->post < r->post ? l->post : r->post;
  return !memcmp(l->t.s, r->t.s, n) && !memcmp(l->t.s + l->t.n - k, r->t.s + r->t.n - k, k);
}

static int join_edits(const Edit *l, const Edit *r, Term *u) {
  if (conflicts(l, r) || !fixed_overlap(l, r)) {
    return 0;
  }
  const Byte **env = bindings();
  const Edit *rigid = l->pre < r->pre ? l : r;
  int skip = rigid->pre;
  u->n = 0;
  if (!unify_rest(l->t.s + skip, r->t.s + skip, rigid->open + 1, env) || !instance(l->t.s, env, u)) {
    return 0;
  }
#ifdef ATP_SHORTEN_DISCOVER
  if (boolean_limit && boolean_cost(u) > boolean_limit) {
    return 0;
  }
#endif
  return 1;
}


// A walk changes chain interiors and citation numbers. The equation of
// each surviving chain stays fixed, so a subset of its earlier neighbors
// can reuse every two-step join, including an empty result.
enum { JOIN_MEMO = 1024, PATH_LIMIT = 12 };
typedef struct {
  int x, y, edit;
  Term mid;
} WalkHit;
typedef struct {
  uint64_t rules;
  Term a, b;
  int n;
  WalkHit hit[PATH_LIMIT];
} WalkJoin;

static WalkJoin memo[JOIN_MEMO], *walk_cache;

static void begin_walk(void) {
  walk_cache = memo;
  for (int i = 0; i < JOIN_MEMO; i++) {
    memo[i].rules = 0;
  }
  for (int i = 1; i < count; i++) {
    proof[i].walk_id = i;
  }
}

static WalkJoin *walk_join(const Term *a, const Term *b) {
  uint32_t hash = 0;
  for (int i = 0; i < a->n; i++) {
    hash = 33 * hash + a->s[i];
  }
  for (int i = 0; i < b->n; i++) {
    hash = 33 * hash + b->s[i];
  }
  return walk_cache + ((hash ^ (hash >> 16)) % JOIN_MEMO);
}

static int walk_rule(int r) {
  return r > 0 ? proof[r].walk_id : -proof[-r].walk_id;
}

static int recall(const WalkJoin *entry, const int *pos, const Term *skip, WalkHit *pick) {
  // Restore the nested edit loop's order before sampling. The earlier edit
  // index orders sites of one left rule. Ties keep the right sites in order.
  typedef struct {
    int key, x, y;
    const Term *mid;
  } Hit;
  Hit hits[PATH_LIMIT];
  int n = 0;
  for (int i = 0; i < entry->n; i++) {
    const WalkHit *h = entry->hit + i;
    int x = pos[abs(h->x)], y = pos[abs(h->y)];
    if (!x || !y || (skip && same(&h->mid, skip))) {
      continue;
    }
    int key = (x * (2 * MAX * CAP) + h->edit) * MAX + y;
    int j = n++;
    while (j > 0 && hits[j - 1].key > key) {
      hits[j] = hits[j - 1];
      j--;
    }
    hits[j] = (Hit){key, h->x > 0 ? x : -x, h->y > 0 ? y : -y, &h->mid};
  }
  for (int i = 0; i < n; i++) {
    if (draw() % (i + 1) == 0) {
      pick->x = hits[i].x;
      pick->y = hits[i].y;
      pick->mid = *hits[i].mid;
    }
  }
  return n;
}

static int middle(const Term *a, const Term *b, int id, const Term *skip,
                  uint64_t hidden, int light, WalkHit *pick) {
  WalkJoin *entry = NULL;
  if (walk_cache && !hidden && !light) {
    int pos[MAX] = {0};
    uint64_t rules = 0;
    for (int i = 1; i < id; i++) {
      int r = proof[i].walk_id;
      pos[r] = i;
      rules |= UINT64_C(1) << r;
    }
    entry = walk_join(a, b);
    if (!(rules & ~entry->rules) && same(&entry->a, a) && same(&entry->b, b)) {
      return recall(entry, pos, skip, pick);
    }
    entry->rules = rules;
    entry->a = *a;
    entry->b = *b;
    entry->n = 0;
  }
  int l = edits(a, id, 26, left, hidden), h = edits(b, id, 52, right, hidden);
  int hits = 0;
  for (int i = 0; i < l; i++) {
    for (int j = 0; j < h; j++) {
      Term u;
      if (!join_edits(left + i, right + j, &u) || same(a, &u) || same(b, &u)) {
        continue;
      }
      int x = left[i].rule, y = -right[j].rule;
      if (entry) {
        if (entry->n == PATH_LIMIT) {
          entry->rules = 0;
          entry = NULL;
        } else {
          entry->hit[entry->n++] = (WalkHit){walk_rule(x), walk_rule(y), i, u};
        }
      }
      if (skip && same(skip, &u)) {
        continue;
      }
      hits++;
      if (light ? hits == 1 || u.n < pick->mid.n : draw() % hits == 0) {
        pick->x = x;
        pick->y = y;
        pick->mid = u;
      }
    }
  }
  return hits;
}

#include "atp_shorten_routes.c"

static int move(int id, int start, int len, int expand, uint64_t hidden, int light) {
  Chain *c = &proof[id];
  Term  *a = c->t + start, *b = a + len;
  WalkHit pick = {0};
  if (len >= 2 && same(a,b) && c->n > len) {
    int tail = c->n - start - len;
    memmove(a + 1, b + 1, tail * sizeof(Term));
    memmove(c->rule + start + 1, c->rule + start + len + 1, tail * sizeof(int));
    c->n -= len;
    return len;
  }
  if (len == 1 && (!expand || c->n + 1 >= TERMS)) {
    return 0;
  }
  const Term *skip = !hidden && len == 2 ? a + 1 : NULL;
  int selected = route_cache.active && light ? row_pick(a, b, id, len, hidden, skip, &pick) : -1;
  if (!selected) {
    return 0;
  }
  if (selected < 0 && len >= 2) {
    for (int r = 1; r < id; r++) {
      if (hidden & (UINT64_C(1) << r)) {
        continue;
      }
      if (valid(a, b, r) || valid(a, b, -r)) {
        pick.x = valid(a, b, r) ? r : -r;
        break;
      }
    }
  }
  if (!pick.x && !middle(a, b, id, skip, hidden, light, &pick)) {
    return 0;
  }
  int m = pick.y ? 2 : 1, tail = c->n - start - len;
  memmove(a + m, b, (tail + 1) * sizeof(Term));
  memmove(c->rule + start + m, c->rule + start + len, (tail + 1) * sizeof(int));
  c->rule[start + 1] = pick.x;
  if (pick.y) {
    a[1] = pick.mid;
    c->rule[start + 2] = pick.y;
  }
  c->n += m - len;
  return len - m;
}

static void copy_chain(Chain *dst, const Chain *src) {
  memcpy(dst, src, offsetof(Chain, t) + (src->n + 1) * sizeof(Term));
}

static void copy_walk(Chain *dst, const Chain *src, int rows) {
  for (int i = 1; i < rows; i++) {
    copy_chain(dst + i, src + i);
  }
}

#ifdef ATP_SHORTEN_DISCOVER
// Targets behind the cut come last, so no law in front can cite them.
static int part_last(const Chain *c) {
  return part_on && !part_behind && c->n == 1 && abs(c->rule[1]) == 1 && is_given(c->t, c->t + 1);
}
#else
static int part_last(const Chain *c) {
  (void)c;
  return 0;
}
#endif

static void shuffle(void) {
  if (count < 4) {
    return;
  }
  // Keep citations in the original numbering until the last adjacent swap.
  int at[MAX], where[MAX];
  for (int i = 1; i < count; i++) {
    at[i] = i;
  }
  for (int k = 0; k < count * 4; k++) {
    int i = 2 + draw() % (count - 3);
    const Chain *b = proof + at[i + 1];
    int dep = part_last(b) && !part_last(proof + at[i]);
    for (int j = 1; j <= b->n; j++) {
      dep |= abs(b->rule[j]) == at[i];
    }
    if (!dep) {
      int tmp = at[i];
      at[i] = at[i + 1];
      at[i + 1] = tmp;
    }
  }
  for (int i = 1; i < count; i++) {
    where[at[i]] = i;
  }
  for (int i = 2; i < count; i++) {
    if (at[i] == i) {
      continue;
    }
    Chain tmp;
    copy_chain(&tmp, proof + i);
    int j = i;
    while (at[j] != i) {
      int next = at[j];
      copy_chain(proof + j, proof + next);
      at[j] = j;
      j = next;
    }
    copy_chain(proof + j, &tmp);
    at[j] = j;
  }
  for (int i = 2; i < count; i++) {
    for (int j = 1; j <= proof[i].n; j++) {
      int r = proof[i].rule[j];
      proof[i].rule[j] = r > 0 ? where[r] : -where[-r];
    }
  }
}

// Expose both boundaries of a citation to local moves.
static int expand_chain(Chain *c, int j, const Chain *r) {
  int rule = c->rule[j];
  Term *a = c->t + j - 1, *b = a + 1;
  if (c->n + r->n - 1 > INLINE_STEPS) {
    return 0;
  }
  for (int i = 0; i < a->n && i < b->n; i++) {
    if (i > 0 && a->s[i - 1] != b->s[i - 1]) {
      break;
    }
    int x = i + span(a->s + i), y = i + span(b->s + i);
    const Byte *env[FRESH] = {0};
    if (a->n - x == b->n - y && !memcmp(a->s + x, b->s + y, a->n - x) &&
        match(r->t[rule > 0 ? 0 : r->n].s, a->s + i, env) &&
        match(r->t[rule > 0 ? r->n : 0].s, b->s + i, env)) {
      Chain copy = *c;
      int tail = c->n - j + 1;
      memcpy(copy.t + j + r->n - 1, b, tail * sizeof(Term));
      memcpy(copy.rule + j + r->n - 1, c->rule + j, tail * sizeof(int));
      for (int k = 1; k <= r->n; k++) {
        copy.rule[j + k - 1] = rule > 0 ? r->rule[k] : -r->rule[r->n - k + 1];
        if (k == r->n) {
          break;
        }
        Term *u = copy.t + j + k - 1;
        const Term *p = r->t + (rule > 0 ? k : r->n - k);
        memcpy(u->s, a->s, i);
        int n = i;
        for (int l = 0; l < p->n; l++) {
          Byte v = p->s[l];
          int m = env[v] ? span(env[v]) : 1;
          if (n + m + a->n - x > term_limit) {
            return 0;
          }
          if (env[v]) {
            memcpy(u->s + n, env[v], m);
          } else {
            u->s[n] = v ? 1 : 0;
          }
          n += m;
        }
        memcpy(u->s + n, a->s + x, a->n - x);
        u->n = n + a->n - x;
      }
      copy.n += r->n - 1;
#ifdef ATP_SHORTEN_DISCOVER
      if (boolean_limit && boolean_peak(&copy) > boolean_limit) {
        return 0;
      }
#endif
      *c = copy;
      return 1;
    }
  }
  return 0;
}

static int expand_use(Chain *c, int j) {
  return expand_chain(c, j, proof + abs(c->rule[j]));
}

static int compact(int inline_all) {
  int uses[MAX] = {0}, score = 0;
  for (int i = count - 1; i > 1; i--) {
    Chain *c = proof + i;
    if (*c->name == 'L' && ((!peak_limit && uses[i] == 1) || i == inline_all)) {
      for (int k = i + 1; k < count; k++) {
        Chain *d = proof + k;
        for (int j = d->n; j > 0; j--) {
          if (abs(d->rule[j]) == i && expand_use(d, j)) {
            uses[i]--;
            score += c->n - 1;
            for (int h = 1; h <= c->n; h++) {
              uses[abs(c->rule[h])]++;
            }
          }
        }
      }
    }
    if (*c->name == 'L' && !uses[i]) {
      for (int k = i + 1; k < count; k++) {
        for (int h = 1; h <= proof[k].n; h++) {
          int *r = proof[k].rule + h;
          if (abs(*r) > i) {
            *r += *r > 0 ? -1 : 1;
          }
        }
      }
      memmove(c, c + 1, (count - i - 1) * sizeof(Chain));
      count--;
    } else {
      score += c->n;
      for (int h = 1; h <= c->n; h++) {
        uses[abs(c->rule[h])]++;
      }
    }
  }
  return score;
}

// A reroute may pay off only after the last user gives up the lemma.
// Reuse the same move search but hide the lemma and its dependents.
static int reroute(int score, int limit) {
  begin_rows();
  static Chain saved[MAX];
  for (int id = count - 1; id >= 2; id--) {
    if (*proof[id].name != 'L') {
      continue;
    }
    int old = count;
    int bound = peak_limit ? peak_rank() : 0;
    memcpy(saved, proof, sizeof(proof));
    uint64_t hidden = UINT64_C(1) << id;
    for (int k = id + 1; k < count; k++) {
      Chain *c = proof + k;
      for (int j = c->n; j >= 1; j--) {
        if (abs(c->rule[j]) != id) {
          continue;
        }
        int replaced = 0;
        for (int len = TERMS > 64 && c->n > 12 ? 12 : c->n; len >= 1 && !replaced; len--) {
          int first = j - len > 0 ? j - len : 0;
          for (int s = first; s < j && s + len <= c->n; s++) {
            move(k, s, len, 1, hidden, 1);
            if (j > c->n || abs(c->rule[j]) != id) {
              j = s + 1;
              replaced = 1;
              break;
            }
          }
        }
      }
      for (int j = 1; j <= c->n; j++) {
        if (hidden & (UINT64_C(1) << abs(c->rule[j]))) {
          hidden |= UINT64_C(1) << k;
          break;
        }
      }
    }
    int cost = compact(0);
    if ((!peak_limit || peak_rank() <= bound) && (cost < score || (count < old && cost <= limit))) {
      fprintf(stderr, "rerouted %s: %d -> %d\n", saved[id].name, score, cost);
      score = cost;
      row_order();
      id = count;
    } else {
      memcpy(proof, saved, sizeof(proof));
      count = old;
    }
  }
  end_rows();
  return score;
}

static int generalize(const Byte *s, const Byte **env, Byte *names, int *n, Term *out) {
  for (int pending = 1; pending; s++) {
    pending += *s ? -1 : 1;
    if (*s && env[*s]) {
      if (!generalize(env[*s], env, names, n, out)) {
        return 0;
      }
      continue;
    }
    if (out->n >= term_limit) {
      return 0;
    }
    if (*s && !names[*s]) {
      if (*n == 26) {
        return 0;
      }
      names[*s] = ++*n;
    }
    out->s[out->n++] = names[*s];
  }
  return 1;
}

static Term fresh(Term t, int offset) {
  for (int i = 0; i < t.n; i++) {
    if (t.s[i]) {
      t.s[i] += offset;
    }
  }
  return t;
}

typedef struct {
  uint64_t reject[64 * 5], support;
} IndexBlock;

static int symbol_at(const Edit *e, int pos) {
  uint64_t bit = UINT64_C(1) << pos;
  if (!(e->leaf & bit)) {
    return 0;
  }
  return 1 + !!(e->odd & bit) + 2 * !!(e->second & bit);
}

static void index_edit(IndexBlock *block, int bit, const Edit *e) {
  for (uint64_t mask = e->fixed; mask; mask &= mask - 1) {
    int pos = __builtin_ctzll(mask);
    int val = symbol_at(e, pos);
    for (int i = 0; i < 5; i++) {
      if (i != val) {
        block->reject[5 * pos + i] |= UINT64_C(1) << bit;
      }
    }
  }
}

static uint64_t first_bits(int n) {
  return n >= 64 ? UINT64_MAX : (UINT64_C(1) << n) - 1;
}

static uint64_t compatible_edits(const IndexBlock *block, int n, const Edit *e) {
  uint64_t candidates = first_bits(n);
  for (uint64_t mask = e->fixed; mask && candidates; mask &= mask - 1) {
    int pos = __builtin_ctzll(mask);
    candidates &= ~block->reject[5 * pos + symbol_at(e, pos)];
  }
  return candidates;
}

// Signature positions start at 1. At most 63 keys precede the zero sentinel.
typedef struct {
  uint16_t key[64];
} IndexQuery;

static void query_keys(IndexQuery *q, const Edit *e, uint64_t mask) {
  int n = 0;
  for (; mask; mask &= mask - 1) {
    int pos = __builtin_ctzll(mask);
    q->key[n++] = 5 * pos + symbol_at(e, pos);
  }
  q->key[n] = 0;
}

static uint64_t query_mask(const IndexBlock *block, uint64_t candidates, const IndexQuery *q) {
  for (const uint16_t *p = q->key; *p && candidates; p++) {
    candidates &= ~block->reject[*p];
  }
  return candidates;
}

typedef struct {
  Edit *v;
  IndexBlock *index;
  // For each site of each source term: compatible edits, nonzero blocks.
  uint64_t *contexts, *live;
  Edit target;
  uint16_t width[CAP];
  // Signature position of each site, and whether any join can use it.
  Byte place[CAP + 1], marked[CAP];
  uint64_t rules;
  int n, offset, row;
} Neighbors;

// An exchange may change a citation while leaving a caller's entire
// sequence of terms intact. Remember only searches with no usable edge.
// The cache lasts for one exchange at fixed size and span bounds.
enum { EX_TERMS = 32768, EX_ROWS = 2048, EX_MISSES = 262144 };
typedef struct {
  uint64_t covered;
  uint32_t trial;
  int row;
} ExchangeMiss;

typedef struct {
  Term terms[EX_TERMS];
  uint16_t rows[EX_ROWS][TERMS];
  uint32_t laws[64], trial;
  uint64_t rules[MAX];
  int used, nrows, nlaws;
  ExchangeMiss miss[EX_MISSES];
} ExchangeCache;

static ExchangeCache *exchange_cache;

static int exchange_term(const Term *t) {
  ExchangeCache *c = exchange_cache;
  return term_slot(t, c->terms, &c->used, EX_TERMS);
}

// Both orientations supply the same set of edits.
static uint32_t exchange_law(const Chain *r) {
  uint32_t a = exchange_term(r->t), b = exchange_term(r->t + r->n);
  if (!a || !b) {
    return 0u;
  }
  return a < b ? (a << 16) | b : (b << 16) | a;
}

static void exchange_keys(Neighbors cache[MAX][TERMS]) {
  ExchangeCache *c = exchange_cache;
  for (int h = 1; h < count; h++) {
    Chain *r = proof + h;
    uint32_t pair = exchange_law(r);
    int k = 1;
    while (k <= c->nlaws && c->laws[k] != pair) {
      k++;
    }
    if (!pair || k == 64) {
      return;
    }
    if (k > c->nlaws) {
      c->laws[++c->nlaws] = pair;
    }
    c->rules[h] = UINT64_C(1) << k;
    if (h == 1) {
      continue;
    }
    uint16_t row[TERMS] = {0};
    for (int i = 0; i <= r->n; i++) {
      row[i] = (uint16_t)exchange_term(r->t + i);
      if (!row[i]) {
        return;
      }
    }
    k = 0;
    while (k < c->nrows && memcmp(c->rows[k], row, sizeof row)) {
      k++;
    }
    if (k == EX_ROWS) {
      return;
    }
    if (k == c->nrows) {
      memcpy(c->rows[c->nrows++], row, sizeof row);
    }
    cache[h]->row = k + 1;
  }
}

static ExchangeMiss *exchange_miss(const Neighbors *q) {
  ExchangeCache *c = exchange_cache;
  if (!c || !c->trial || !q->row) {
    return NULL;
  }
  uint32_t key = c->trial + q->row * UINT32_C(0x9e3779b9);
  key = (key ^ (key >> 16)) * UINT32_C(0x7feb352d);
  ExchangeMiss *p = c->miss + ((key ^ (key >> 15)) % EX_MISSES);
  if (p->row != q->row || p->trial != c->trial) {
    *p = (ExchangeMiss){.row = q->row, .trial = c->trial};
  }
  return p;
}

// Outside a trial edit, each fixed symbol must agree with the opposite
// term. A fresh variable can still absorb an arbitrary subtree.
static const Byte *context_mismatches(const Term *a, int i, const uint16_t *width,
                                      const Byte *b, int *first, int *last) {
  if (*b >= FRESH) {
    return b + 1;
  }
  if (a->s[i] != *b) {
    if (*last < 0) {
      *first = i;
    }
    *last = i;
    return b + span(b);
  }
  if (*b) {
    return b + 1;
  }
  b = context_mismatches(a, i + 1, width, b + 1, first, last);
  return context_mismatches(a, i + 1 + width[i + 1], width, b, first, last);
}

// Subtrees occupy contiguous intervals. A replacement has to cover both
// extreme mismatches, even when they lie below the signature depth.
static void index_contexts(const Term *a, const uint16_t *width, const Edit *v,
                           int n, uint64_t *bits) {
  int blocks = (n + 63) / 64;
  for (int j = 0; j < n; j++) {
    int first = a->n - 1, last = -1;
    context_mismatches(a, 0, width, v[j].t.s, &first, &last);
    for (int i = 0; i <= first; i++) {
      if (i + width[i] > last) {
        bits[i * blocks + j / 64] |= UINT64_C(1) << (j % 64);
      }
    }
  }
}

// The old endpoint's neighborhood is independent of the trial lemma.
// Cache these once, including fresh variables for unification at the join.
// Mark the sites whose replacement alone can turn one term into another.
static void mark_direct(Neighbors *src, const Term *a, const Term *b) {
  int first = a->n - 1, last = -1;
  context_mismatches(a, 0, src->width, b->s, &first, &last);
  for (int i = 0; i <= first; i++) {
    src->marked[i] |= i + src->width[i] > last;
  }
}

// Record the nonzero context blocks of every site in one source term.
static void mark_live(Neighbors *q, Neighbors *src, int n) {
  int blocks = (q->n + 63) / 64, words = (blocks + 63) / 64;
  for (int i = 0; i < n; i++) {
    const uint64_t *context = q->contexts + (size_t)(src->offset + i) * blocks;
    uint64_t *live = q->live + (size_t)(src->offset + i) * words;
    for (int k = 0; k < blocks; k++) {
      if (context[k]) {
        live[k / 64] |= UINT64_C(1) << (k % 64);
        src->marked[i] = 1;
      }
    }
  }
}

static void neighbors(Neighbors cache[MAX][TERMS]) {
  if (exchange_cache) {
    exchange_keys(cache);
  }
  size_t remaining = 1024 * 1024;
  for (int h = 2; h < count; h++) {
    Chain *r = proof + h;
    int total = 0;
    for (int s = 0; s <= r->n; s++) {
      cache[h][s].offset = total;
      total += r->t[s].n;
      subtree_widths(r->t + s, cache[h][s].width);
      memset(cache[h][s].marked, 0, sizeof(cache[h][s].marked));
    }
    for (int s = 0; s <= r->n; s++) {
      Neighbors *q = &cache[h][s];
      suffix(&q->target, r->t + s);
      signature_sites(&q->target, r->t + s, q->width, q->place);
      q->contexts = q->live = NULL;
      for (int e = 0; e <= r->n; e++) {
        if (e != s) {
          mark_direct(cache[h] + e, r->t + e, r->t + s);
        }
      }
      q->n = edits_at(r->t + s, h, 52, right, 0, q->width, NULL);
      if (q->n) {
        size_t bytes = sizeof(Edit) * q->n;
        q->v = malloc(bytes);
        require(q->v != NULL);
        memcpy(q->v, right, bytes);
        int blocks = (q->n + 63) / 64;
        size_t words = (size_t)total * (blocks + (blocks + 63) / 64);
        // Limit the optional context masks to 8 MiB over the whole proof.
        if (words > remaining) {
          words = 0;
        }
        q->index = calloc(1, blocks * sizeof(IndexBlock) + words * sizeof(uint64_t));
        require(q->index != NULL);
        if (words) {
          remaining -= words;
          q->contexts = (uint64_t *)(q->index + blocks);
          q->live = q->contexts + (size_t)total * blocks;
          // A two-step path skips at least one term.
          for (int e = 0; e <= r->n; e++) {
            if (abs(e - s) >= 2) {
              Neighbors *src = &cache[h][e];
              index_contexts(r->t + e, src->width, q->v, q->n, q->contexts + src->offset * blocks);
              mark_live(q, src, r->t[e].n);
            }
          }
        } else {
          for (int e = 0; e <= r->n; e++) {
            if (abs(e - s) >= 2) {
              memset(cache[h][e].marked, 1, r->t[e].n);
            }
          }
        }
        for (int j = 0; j < q->n; j++) {
          index_edit(q->index + j / 64, j % 64, q->v + j);
          if (exchange_cache && cache[h]->row) {
            uint64_t mask = exchange_cache->rules[abs(q->v[j].rule)];
            q->index[j / 64].support |= mask;
            q->rules |= mask;
          }
        }
      }
    }
  }
}

typedef struct {
  int next, first, second, cost;
  Term mid;
} Route;

static int shifted(int r, int id) {
  return abs(r) < id ? r : r + (r > 0 ? 1 : -1);
}

static int exchange_rank, exchange_rows, exchange_single, exchange_growth;

static void keep_step(Route *out, const Chain *r, int id, int i) {
  out[i].first = shifted(r->rule[i + 1], id);
  out[i].second = 0;
  out[i].next = i + 1;
  out[i].cost = 1 + out[i + 1].cost;
}

// Reuse each candidate's matches across all segments of the chain.
// A second rewrite may precede the new lemma or follow it.
static int shortcuts(Route *out, const Chain *r, Neighbors *cache, int id) {
  static Route edge[TERMS][TERMS];
  static IndexQuery query[2 * CAP];
  static Byte ready[2 * CAP];
  ExchangeMiss *miss = exchange_miss(cache);
  uint64_t covered = miss ? miss->covered : 0u;
  uint64_t seen = 1u;
  if (miss) {
    // Bit zero covers direct uses. A two-step path requires just
    // one other law, so failures for separate sets can be combined.
    for (int i = 0; i <= r->n; i++) {
      seen |= cache[i].rules;
    }
    if (!(seen & ~covered)) {
      out[r->n].cost = 0;
      for (int i = r->n - 1; i >= 0; i--) {
        keep_step(out, r, id, i);
      }
      return 0;
    }
  }
  int minimum = exchange_single ? 1 : 2;
  for (int i = 0; i < r->n; i++) {
    for (int j = i + minimum; j <= r->n; j++) {
      edge[i][j].first = 0;
    }
  }
  for (int s = 0; s <= r->n; s++) {
    if (s < minimum && r->n - s < minimum) {
      continue;
    }
    // When only a single rewrite can improve this span, test the
    // endpoints together instead of generating all intermediate terms.
    int bound = exact_cap ? term_limit : term_limit - 1;
    if (minimum == 2 && !peak_limit && !exchange_rank && s <= 2 && r->n - s <= 2 &&
        (s != 2 || r->t[0].n <= bound) && (r->n - s != 2 || r->t[r->n].n <= bound)) {
      for (int e = s - 2; e <= s + 2; e += 4) {
        if (e < 0 || e > r->n) {
          continue;
        }
        Route *path = s < e ? &edge[s][e] : &edge[e][s];
        if (!path->first) {
          const Term *a = r->t + s, *b = r->t + e;
          int rule = valid(a, b, -id) ? -id : valid(a, b, id) ? id : 0;
          path->first = s < e ? rule : -rule;
          path->second = 0;
        }
      }
      continue;
    }
    int n = edits_at(r->t + s, id + 1, 26, left, ~(UINT64_C(1) << id), cache[s].width, cache[s].marked);
    memset(ready, 0, n);
    for (int e = 0; e <= r->n && n; e++) {
      if (abs(e - s) < minimum || (covered && !(cache[e].rules & ~covered))) {
        continue;
      }
      Route *path = s < e ? &edge[s][e] : &edge[e][s];
      if (path->first && !path->second) {
        continue;
      }
      for (int i = 0; i < n; i++) {
        if (!covered && !conflicts(left + i, &cache[e].target)) {
          if (unify(left[i].t.s, r->t[e].s, bindings())) {
            path->first = s < e ? left[i].rule : -left[i].rule;
            path->second = 0;
            break;
          }
        }
        if (abs(e - s) < (peak_limit || exchange_rank ? 2 : 3)) {
          continue;
        }
        if (path->first && left[i].t.n >= path->mid.n) {
          continue;
        }
        const Neighbors *q = cache + e;
        int blocks = (q->n + 63) / 64, words = (blocks + 63) / 64;
        size_t site = cache[s].offset + left[i].site;
        for (int w = 0; w < words; w++) {
          uint64_t live = q->contexts ? q->live[site * words + w] : first_bits(blocks - 64 * w);
          for (; live; live &= live - 1) {
            int k = 64 * w + __builtin_ctzll(live);
            if (covered && !(q->index[k].support & ~covered)) {
              continue;
            }
            uint64_t mask;
            if (q->contexts) {
              // The context already agrees outside the rewritten site.
              if (!ready[i]) {
                unsigned pos = cache[s].place[left[i].site];
                query_keys(query + i, left + i, left[i].fixed & signature_below(pos));
                ready[i] = 1;
              }
              mask = query_mask(q->index + k, q->contexts[site * blocks + k], query + i);
            } else {
              mask = compatible_edits(q->index + k, q->n - 64 * k, left + i);
            }
            for (; mask; mask &= mask - 1) {
              const Edit *other = q->v + 64 * k + __builtin_ctzll(mask);
              Term t;
              if ((path->first && other->t.n >= path->mid.n) || !join_edits(left + i, other, &t) ||
                  same(&t, r->t + s) || same(&t, r->t + e) || (path->first && path->mid.n <= t.n)) {
                continue;
              }
              path->mid = t;
              int old = shifted(other->rule, id);
              path->first = s < e ? left[i].rule : old;
              path->second = s < e ? -old : -left[i].rule;
            }
          }
        }
      }
    }
  }
  int changed = 0;
  out[r->n].cost = 0;
  for (int i = r->n - 1; i >= 0; i--) {
    keep_step(out, r, id, i);
    for (int j = i + minimum; j <= r->n; j++) {
      Route *p = &edge[i][j];
      int cost = 1 + (p->second != 0) + out[j].cost;
      int tie = exchange_rank || (peak_limit && p->second && p->mid.n < r->t[i + 1].n);
      if (p->first && (cost < out[i].cost || (cost == out[i].cost && tie))) {
        changed = 1;
        out[i] = *p;
        out[i].cost = cost;
        out[i].next = j;
      }
    }
  }
  // Exchange accepts tied edges, so an unchanged plan rules out every
  // eligible direct and two-step shortcut, even in a skipped segment.
  if (miss && !changed) {
    miss->covered |= seen;
  }
  return peak_limit || exchange_rank ? changed : r->n - out[0].cost;
}


static int area(void);
static int lighten(void);

enum { SHAPES = 8192 };

// Equal total sizes leave no room for a context or for a compound
// substitution. Bucket by the two tree shapes, ignoring orientation.
static unsigned law_shape(const Term *t) {
  unsigned shape = 1u;
  for (int i = 0; i < t->n; i++) {
    shape = 2u * shape + !!t->s[i];
  }
  return shape;
}

static unsigned law_bucket(const Chain *c) {
  unsigned x = law_shape(c->t), y = law_shape(c->t + c->n);
  return (x + y + 31u * x * y) % SHAPES;
}

static int same_shape_law(const Term *a, const Term *b, const Term *x, const Term *y) {
  if (a->n != x->n || b->n != y->n) {
    return 0;
  }
  const Byte *env[FRESH] = {0};
  return match(a->s, x->s, env) && match(b->s, y->s, env);
}

typedef struct {
  Term     a, b;
  int      first, next;
  unsigned mode;
} FailedLaw;

typedef struct {
  Chain original[MAX];
  Neighbors cache[MAX][TERMS];
  FailedLaw failed[SHAPES];
  int bucket[SHAPES], failures;
  int old, low, size, shrink, screened, hits;
} Mining;

// A caller can widen the eligible spans without rebuilding the neighborhoods.
static unsigned shortcut_mode(void) {
  return (unsigned)term_limit << 4 | !!exact_cap << 3 | !!peak_limit << 2 |
         !!exchange_rank << 1 | !!exchange_single;
}

// A later insertion only sees a subset of the rows already tried. Matching
// in both directions rules out an instance that identifies two variables.
static int failed_law(const Mining *m, const Chain *c, unsigned key, int id) {
  const Term *a = c->t, *b = c->t + c->n;
  unsigned mode = shortcut_mode();
  for (int i = m->bucket[key]; i; i = m->failed[i - 1].next) {
    const FailedLaw *r = m->failed + i - 1;
    if (r->mode == mode && r->first <= id &&
        ((same_shape_law(&r->a, &r->b, a, b) && same_shape_law(a, b, &r->a, &r->b)) ||
         (same_shape_law(&r->a, &r->b, b, a) && same_shape_law(b, a, &r->a, &r->b)))) {
      return 1;
    }
  }
  return 0;
}

static void remember_failure(Mining *m, const Chain *c, unsigned key, int id) {
  if (m->failures < SHAPES) {
    m->failed[m->failures++] = (FailedLaw){c->t[0], c->t[c->n], id, m->bucket[key], shortcut_mode()};
    m->bucket[key] = m->failures;
  }
}

static void apply_route(Chain *dst, const Chain *src, const Route *path) {
  *dst = *src;
  dst->n = 0;
  for (int i = 0; i < src->n;) {
    const Route *p = path + i;
    dst->rule[++dst->n] = p->first;
    if (p->second) {
      dst->t[dst->n] = p->mid;
      dst->rule[++dst->n] = p->second;
    }
    i = p->next;
    dst->t[dst->n] = src->t[i];
  }
}

// Charge the candidate once and find disjoint shortcuts in all later chains.
static int try_candidate(Mining *m, int id) {
  Chain *original = m->original;
  int old = m->old, low = m->low;
  static Route route[MAX][TERMS];
  unsigned key = law_bucket(proof + id);
  m->screened++;
  if (failed_law(m, proof + id, key, id)) {
    return 0;
  }
  int gain = 0;
  if (exchange_cache) {
    exchange_cache->trial = exchange_law(proof + id);
  }
  for (int h = id; h < old; h++) {
    gain += shortcuts(route[h], original + h, m->cache[h], id);
  }
  if (!gain) {
    remember_failure(m, proof + id, key, id);
    return 0;
  }
  m->hits++;
  memcpy(proof, original, id * sizeof(Chain));
  int serial = 100;
  for (;;) {
    snprintf(proof[id].name, sizeof(proof[id].name), "L%u", (unsigned)serial++);
    int k = 1;
    while (k < old && strcmp(original[k].name, proof[id].name)) {
      k++;
    }
    if (k == old) {
      break;
    }
  }
  count = old + 1;
  for (int h = id; h < old; h++) {
    apply_route(proof + h + 1, original + h, route[h]);
  }
  int cost = compact(0);
  if (exchange_rank && cost == low) {
    int rank = peak_rank(), size = area();
    if (rank < exchange_rank || (rank == exchange_rank && size < m->size)) {
      exchange_rank = rank;
      exchange_rows = count;
      m->size = size;
      memcpy(best, proof, sizeof(best));
    }
    return 0;
  }
  if (revisit && cost >= low && cost <= low + 1 && count > old) {
    cost = reroute(lighten(), 0);
  }
  int better = cost < low || (m->shrink && cost == low && gain >= 2 && area() < m->size);
  if (peak_limit ? peak_rank() < m->size : better) {
    if (peak_limit) {
      cost = reroute(lighten(), 0);
      if (cost > peak_limit) {
        return 0;
      }
    }
    m->low = cost;
    fprintf(stderr, "mined %d\n", cost);
    return 1;
  }
  return 0;
}

#ifdef ATP_SHORTEN_DISCOVER
static int face(const Term *a, const Term *b, int upto);
#include "atp_shorten_discover.c"
#include "atp_shorten_boolean.c"
#include "atp_shorten_swaps.c"
#endif

// A subterm path is usable only if the cited rules still replay in isolation.
static int extract_paths(Mining *m) {
  Chain *original = m->original;
  for (int i = 2; i < m->old; i++) {
    Chain *r = original + i;
    for (int start = 0; start + 2 <= r->n; start++) {
      for (int len = 2; start + len <= r->n; len++) {
        int id = 2;
        for (int j = 1; j <= len; j++) {
          int k = abs(r->rule[start + j]);
          if (k >= id) { id = k + 1; }
        }
        for (int p = 0; p < r->t[start].n; p++) {
          Chain c = {.n = len};
          int ok = 1;
          memcpy(proof, original, id * sizeof(Chain));
          for (int j = 0; j <= len; j++) {
            Term *t = r->t + start + j;
            if (p >= t->n || memcmp(t->s, r->t[start].s, p)) { ok = 0; break; }
            c.t[j].n = span(t->s + p);
            memcpy(c.t[j].s, t->s + p, c.t[j].n);
            if (j) {
              c.rule[j] = r->rule[start + j];
              if (!valid(c.t + j - 1, c.t + j, c.rule[j])) { ok = 0; break; }
            }
          }
          if (!ok || same(c.t, c.t + len)) { continue; }
#ifdef ATP_SHORTEN_DISCOVER
          if (stage) {
            if (p) { collect(&c, id, m->old); }
            continue;
          }
#endif
          proof[id] = c;
          if (try_candidate(m, id)) {
            return 1;
          }
        }
      }
    }
  }
  return 0;
}

// For the checked Sheffer problem, distinct normal forms of T1 force
// a proper nonvariable overlap. See docs/ATP/shortening.md.
static int overlap_floor(void) {
  Term outer = fresh(proof[1].t[0], 26), inner = fresh(proof[1].t[0], 52);
  int minimum = 0;
  for (int p = 1; p < outer.n; p++) {
    if (outer.s[p]) {
      continue;
    }
    const Byte *env[NVAR] = {0};
    Term t = {0};
    if (unify(outer.s + p, inner.s, env) && instance(outer.s, env, &t) &&
        (!minimum || t.n < minimum)) {
      minimum = t.n;
    }
  }
  return minimum;
}

static int extract_mode;

static int mine_ordered(int score, int shrink, int equal_first) {
  static Mining m;
  int old = count;
  if (old + 1 >= MAX) {
    return score;
  }
  m.old = old;
  m.low = score;
  m.size = peak_limit ? peak_rank() : area();
  if (peak_limit && m.size % (MAX * TERMS) == 1 && m.size / (MAX * TERMS) == overlap_floor()) {
    return score;
  }
  m.shrink = shrink;
  m.screened = m.hits = 0;
  m.failures = 0;
  memset(m.bucket, 0, sizeof(m.bucket));
  memset(m.cache, 0, sizeof(m.cache));
  neighbors(m.cache);
  Chain *original = m.original;
  memcpy(original, proof, sizeof(proof));
#ifdef ATP_SHORTEN_DISCOVER
  if (stage == 1) {
    extract_paths(&m);
    memcpy(proof, original, sizeof(proof));
    goto done;
  }
#endif
  if (extract_mode && extract_paths(&m)) {
    goto done;
  }
  // Size-preserving equations often expose the other orientation of a
  // shared subterm. Keep the usual order within each group of first parents.
  int order[MAX], nparents = 0;
  for (int first = equal_first; first >= 0; first--) {
    for (int i = 1; i + 1 < old; i++) {
      Chain *c = original + i;
      if (!equal_first || (c->t[0].n == c->t[c->n].n) == first) {
        order[nparents++] = i;
      }
    }
  }
  for (int parent = 0; parent < nparents; parent++) {
    int i = order[parent];
    for (int j = 1; j < old; j++) {
      int id = (i > j ? i : j) + 1;
      if (id >= old) {
        continue;
      }
      for (int x = -1; x <= 1; x += 2) {
        for (int y = -1; y <= 1; y += 2) {
          Term a = fresh(original[i].t[x > 0 ? 0 : original[i].n], 26);
          Term middle = fresh(original[i].t[x > 0 ? original[i].n : 0], 26);
          Term b = fresh(original[j].t[y > 0 ? 0 : original[j].n], 52);
          Term d = fresh(original[j].t[y > 0 ? original[j].n : 0], 52);
          for (int p = 0; p < middle.n; p++) {
            const Byte **env = bindings();
            if (!unify(middle.s + p, b.s, env)) {
              continue;
            }
            int end = p + span(middle.s + p);
            Term z = middle;
            z.n = p + d.n + middle.n - end;
            if (z.n > term_limit) {
              continue;
            }
            memcpy(z.s + p, d.s, d.n);
            memcpy(z.s + p + d.n, middle.s + end, middle.n - end);
            Chain c = {.n = 2, .rule = {0, i * x, j * y}};
            int n = 0;
            Byte names[NVAR] = {0};
            if (!generalize(a.s, env, names, &n, c.t) ||
                !generalize(middle.s, env, names, &n, c.t + 1) ||
                !generalize(z.s, env, names, &n, c.t + 2) || same(c.t, c.t + 2)) {
              continue;
            }
#ifdef ATP_SHORTEN_DISCOVER
            if (stage == 4) {
              repair_prefix(&m, &c, id);
              continue;
            }
            if (stage == 3) {
              if (hits < 100000) { middle_law(&m, &c, id); }
              continue;
            }
            if (stage) {
              memcpy(proof, original, old * sizeof(Chain));
              collect(&c, id, old);
              continue;
            }
#endif
            if (exchange_rank && exchange_growth && abs(c.t[0].n - c.t[2].n) > exchange_growth) {
              continue;
            }
            proof[id] = c;
            if (try_candidate(&m, id)) {
              goto done;
            }
          }
        }
      }
    }
  }
  memcpy(proof, original, sizeof(proof));
  count = old;
done:
  fprintf(stderr, "tested %d matching %d\n", m.screened, m.hits);
  for (int h = 2; h < old; h++) {
    for (int s = 0; s <= original[h].n; s++) {
      free(m.cache[h][s].v);
      free(m.cache[h][s].index);
    }
  }
  return m.low;
}

static int mine(int score, int shrink) {
  return mine_ordered(score, shrink, 0);
}

// A tie can redirect several callers at once. Price the whole compacted
// proof before committing to one of the equal-length routes.
static int exchange_paths(int score, int bounded) {
  exact_cap = extract_mode = 1;
  if (bounded) {
    // A one-step substitution can remove a shared premise in the next pass.
    term_limit = peak_rank() / (MAX * TERMS);
    exchange_single = 1;
  }
  if (!bounded && !peak_limit) {
    exchange_cache = calloc(1u, sizeof *exchange_cache);
  }
  for (int pass = 0; !bounded || pass < 2; pass++) {
    exchange_rank = peak_rank();
    exchange_rows = 0;
    int next = mine_ordered(score, 0, bounded);
    if (next == score) {
      if (!exchange_rows) {
        break;
      }
      count = exchange_rows;
      memcpy(proof, best, sizeof(proof));
    }
    score = next;
  }
  exchange_rank = 0;
  free(exchange_cache);
  exchange_cache = NULL;
  return score;
}

static void erase_loops(void) {
  for (int i = 2; i < count; i++) {
    Chain *c = proof + i;
    for (int j = 0; j < c->n; j++) {
      for (int k = c->n; k > j; k--) {
        if (k - j < c->n && same(c->t + j, c->t + k)) {
          int tail = c->n - k;
          memmove(c->t + j + 1, c->t + k + 1, tail * sizeof(Term));
          memmove(c->rule + j + 1, c->rule + k + 1, tail * sizeof(int));
          c->n -= k - j;
          break;
        }
      }
    }
  }
}

static int area(void) {
  int n = 0;
  for (int i = 2; i < count; i++) {
    for (int j = 0; j < proof[i].n; j++) {
      n += proof[i].t[j].n;
    }
  }
  return n;
}

static int peak_rank(void) {
  enum { STRIDE = MAX * TERMS };
  int n = 0;
  for (int i = 1; i < count; i++) {
    for (int j = 0; j <= proof[i].n; j++) {
      int m = proof[i].t[j].n;
      if (m > n / STRIDE) {
        n = m * STRIDE;
      }
      n += m == n / STRIDE;
    }
  }
  return n;
}

#ifdef ATP_SHORTEN_DISCOVER
#include "atp_shorten_lift.c"
#endif

static int lighten(void) {
  begin_rows();
  int before, score;
  do {
    before = area();
    for (int id = 2; id < count; id++) {
      Chain *c = proof + id;
      for (int j = 0; j + 2 <= c->n; j++) {
        Chain saved = *c;
        move(id, j, 2, 0, 0, 1);
        if (c->n == saved.n && c->t[j + 1].n >= saved.t[j + 1].n) {
          *c = saved;
        }
      }
    }
    score = compact(0);
    row_order();
  } while (area() < before);
  end_rows();
  return score;
}

static const Byte *write_term(FILE *fp, const Byte *t, int base) {
  if (*t) {
    fputc(base + *t - 1, fp);
    return t + 1;
  }
  fputs("f(", fp);
  t = write_term(fp, t + 1, base);
  fputc(',', fp);
  t = write_term(fp, t, base);
  fputc(')', fp);
  return t;
}

static void write_equation(FILE *fp, int i, const Term *a, const Term *b, int goal) {
  fprintf(fp, "cnf(r%d,%s,", i, goal ? "negated_conjecture" : "axiom");
  write_term(fp, a->s, goal ? 'a' : 'A');
  fputs(goal ? " != " : " = ", fp);
  write_term(fp, b->s, goal ? 'a' : 'A');
  fputs(").\n", fp);
}

static void problem(FILE *fp, int id, int start, int end) {
  for (int i = 1; i <= id; i++) {
    int goal = i == id;
    int keep = goal;
    for (int j = start + 1; j <= end; j++) {
      keep |= abs(proof[id].rule[j]) == i;
    }
    if (!keep) {
      continue;
    }
    Chain *c = proof + i;
    write_equation(fp, i, c->t + (goal ? start : 0), c->t + (goal ? end : c->n), goal);
  }
}

static int launch(const char *binary, const char *input, FILE *out, int method) {
  rewind(out);
  if (ftruncate(fileno(out), 0)) {
    return -1;
  }
  pid_t pid = fork();
  require(pid >= 0);
  if (!pid) {
    if (dup2(fileno(out), STDOUT_FILENO) < 0 || !freopen("/dev/null", "w", stderr)) {
      _exit(126);
    }
    if (schedule) {
      if (setenv("THVM_ATP_SCHED_MAX_PAR", "1", 1)) {
        _exit(126);
      }
      execl(binary, binary, "--schedule", "--szs", "--proof", "--wall=1", input, (char *)NULL);
      _exit(127);
    }
    execl(binary, binary, method == 1 ? "--preset=none" : "--preset=waldmeister",
          "--fof-sat=0", "--proof", method == 0 ? "--cp-weight=4" : "--cp-weight=0",
          "--max-steps=300", "--wall=1",
          method == 1 ? "--mnf" : method == 2 ? "--encompass-demod" : "--horn=0", input, (char *)NULL);
    _exit(127);
  }
  int status;
  require(waitpid(pid, &status, 0) == pid);
  rewind(out);
  if (!WIFEXITED(status) || WEXITSTATUS(status) >= 126) {
    return -1;
  }
  return WEXITSTATUS(status) == 0;
}

// Treat FindProof's trace as suggestions. Every accepted edge must still
// replay as a single signed use of a previously available equality.
// Mirror pr_flatten_collect on the ground query sent to FindProof.
static Term flat[128];
static int  nflat;

static const Byte *collect_goal(const Byte *s) {
  if (*s) { return s + 1; }
  const Byte *end = collect_goal(collect_goal(s + 1));
  int len = (int)(end - s);
  for (int i = 0; i < nflat; i++) {
    if (flat[i].n == len && !memcmp(flat[i].s, s, len)) { return end; }
  }
  if (nflat < 128) {
    flat[nflat].n = len;
    memcpy(flat[nflat++].s, s, len);
  }
  return end;
}

static void index_goal(const Term *a, const Term *b) {
  nflat = 0;
  collect_goal(a->s);
  collect_goal(b->s);
}

static const char *read_term(const char *s, Term *t, char vars[26][16], int *n) {
  if (!s || t->n >= CAP) {
    return NULL;
  }
  if ((*s == 'f' && s[1] == '(') || !strncmp(s, "nand(", 5)) {
    t->s[t->n++] = 0;
    s = read_term(s + (*s == 'f' ? 2 : 5), t, vars, n);
    if (!s || *s != ',') {
      return NULL;
    }
    s = read_term(s + 1, t, vars, n);
    return s && *s == ')' ? s + 1 : NULL;
  }
  if (!strncmp(s, "sFlat", 5)) {
    s += 5;
    if (*s < '0' || *s > '9') { return NULL; }
    int id = 0;
    while (*s >= '0' && *s <= '9') {
      id = id * 10 + *s++ - '0';
      if (id >= nflat) { return NULL; }
    }
    if (flat[id].n > CAP - t->n) { return NULL; }
    memcpy(t->s + t->n, flat[id].s, flat[id].n);
    t->n += flat[id].n;
    return s;
  }
  if (*s >= 'a' && *s <= 'z') {
    t->s[t->n++] = *s - 'a' + 1;
    return s + 1;
  }
  if (*s < 'A' || *s > 'Z') {
    return NULL;
  }
  size_t len = strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
  if (!len || len >= 16) {
    return NULL;
  }
  int i = 0;
  while (i < *n && (strlen(vars[i]) != len || memcmp(vars[i], s, len))) {
    i++;
  }
  if (i == *n) {
    if (*n == 26) {
      return NULL;
    }
    memcpy(vars[i], s, len);
    vars[i][len] = 0;
    (*n)++;
  }
  t->s[t->n++] = i + 1;
  return s + len;
}

static int face(const Term *a, const Term *b, int upto) {
  for (int i = 1; i < upto; i++) {
    if (valid(a, b, i)) {
      return i;
    }
    if (valid(a, b, -i)) {
      return -i;
    }
  }
  return 0;
}

static int splice_trace(FILE *out, int id, int start, int end, int score) {
  static Chain saved[MAX];
  int old = count, next = id, size = area();
  static unsigned serial = 1000;
  memcpy(saved, proof, sizeof(proof));
  Chain sides[2] = {0};
  sides[0].t[0] = saved[id].t[start];
  sides[1].t[0] = saved[id].t[end];
  index_goal(sides[0].t, sides[1].t);
  char line[8192];
  while (fgets(line, sizeof(line), out)) {
    if (strncmp(line, "cnf(", 4) || !strstr(line, ", plain, ")) {
      continue;
    }
    Term a = {0}, b = {0};
    char vars[26][16];
    int n = 0;
    const char *s = read_term(strstr(line, ", plain, ") + 9, &a, vars, &n);
    if (!s) {
      continue;
    }
    if (!strncmp(s, " = ", 3) && next + old - id < MAX - 1 &&
        (strstr(line, "inference(cp,") || strstr(line, "inference(rw,"))) {
      s = read_term(s + 3, &b, vars, &n);
      if (!s || *s != ',' || same(&a, &b) || face(&a, &b, next)) {
        continue;
      }
      Chain *c = proof + next;
      // A three-edge window asks move for a strictly shorter one- or two-edge witness.
      c->n = 3;
      c->t[0] = a;
      c->t[3] = b;
      if (move(next, 0, 3, 0, 0, 1) > 0) {
        int duplicate;
        do {
          snprintf(c->name, sizeof(c->name), "L%u", serial++);
          duplicate = 0;
          for (int j = 1; j < old; j++) {
            duplicate |= !strcmp(c->name, saved[j].name);
          }
        } while (duplicate);
        next++;
      }
    } else if (!strncmp(s, " != ", 4)) {
      s = read_term(s + 4, &b, vars, &n);
      if (!s || *s != ',' || n) {
        continue;
      }
      for (int k = 0; k < 2; k++) {
        Chain *c = sides + k;
        Term *t = c->t + c->n;
        if (c->n + 1 == TERMS) {
          continue;
        }
        Chain *other = sides + 1 - k;
        Term *fixed = other->t + other->n;
        int r = same(fixed, &b) ? face(t, &a, next) : 0;
        if (!r) {
          r = same(fixed, &a) ? face(t, &b, next) : 0;
          if (!r) {
            continue;
          }
          c->t[++c->n] = b;
        } else {
          c->t[++c->n] = a;
        }
        c->rule[c->n] = r;
        break;
      }
    }
  }
  int extra = next - id;
  count = old + extra;
  memcpy(proof + next, saved + id, (old - id) * sizeof(Chain));
  for (int i = next + 1; i < count; i++) {
    for (int j = 1; j <= proof[i].n; j++) {
      int *r = proof[i].rule + j;
      if (abs(*r) >= id) {
        *r += *r > 0 ? extra : -extra;
      }
    }
  }
  Chain *c = proof + next;
  int best_len = end - start;
  for (int i = 0; i <= sides[0].n; i++) {
    for (int j = 0; j <= sides[1].n; j++) {
      if (i + j >= best_len || !same(sides[0].t + i, sides[1].t + j)) {
        continue;
      }
      best_len = i + j;
      int tail = saved[id].n - end;
      c->n = start + best_len + tail;
      memcpy(c->t + start + best_len + 1, saved[id].t + end + 1, tail * sizeof(Term));
      memcpy(c->rule + start + best_len + 1, saved[id].rule + end + 1, tail * sizeof(int));
      for (int h = 1; h <= i; h++) {
        c->rule[start + h] = sides[0].rule[h];
        c->t[start + h] = sides[0].t[h];
      }
      for (int h = 1; h <= j; h++) {
        c->rule[start + i + h] = -sides[1].rule[j - h + 1];
        c->t[start + i + h] = sides[1].t[j - h];
      }
    }
  }
  if (extra) {
    for (int k = next; k < count; k++) {
      for (int len = proof[k].n; len >= 2; len--) {
        for (int i = 0; i + len <= proof[k].n; i++) {
          if ((schedule && len > 2) || face(proof[k].t + i, proof[k].t + i + len, k)) {
            move(k, i, len, 0, 0, 1);
          }
        }
      }
    }
  }
  int cost = compact(0);
  if (cost < score || (cost == score && area() < size)) {
    fprintf(stderr, "%s: %d -> %d area %d -> %d\n", saved[id].name, score, cost, size, area());
    return cost;
  }
  memcpy(proof, saved, sizeof(proof));
  count = old;
  return score;
}

static int reprove(int score, const char *binary, int window) {
  if (access(binary, X_OK)) {
    perror(binary);
    exit(2);
  }
  int failed = 0, solved = 0, attempts = 0;
  char input[] = "shorten-XXXXXX";
  int fd = mkstemp(input);
  FILE *fp = fd == -1 ? NULL : fdopen(fd, "w");
  FILE *out = tmpfile();
  require(fp && out);
  for (int i = count - 1; i > 1; i--) {
    if (proof[i].n < 4) {
      continue;
    }
    int n = proof[i].n;
    for (int width = window ? window : n; width >= 4; width = window ? 0 : width - 2) {
      for (int start = 0; start + width <= n; start++) {
        rewind(fp);
        require(!ftruncate(fd, 0));
        problem(fp, i, start, start + width);
        require(!fflush(fp));
        for (int method = 0; method < (!schedule && width == n ? 3 : 1); method++) {
          int status = launch(binary, input, out, method);
          attempts++;
          if (status < 0) {
            failed = 1;
            goto cleanup;
          }
          if (!status) {
            continue;
          }
          solved++;
          int previous_size = area();
          int cost = splice_trace(out, i, start, start + width, score);
          if (cost < score || (cost == score && area() < previous_size)) {
            score = cost;
            if (window) {
              goto cleanup;
            }
            i = count;
            goto improved;
          }
        }
      }
    }
    improved: ;
  }
cleanup:
  fclose(out);
  fclose(fp);
  unlink(input);
  fprintf(stderr, "FindProof: %d successful exits in %d calls\n", solved, attempts);
  if (failed) {
    fprintf(stderr, "FindProof unavailable or failed during reproof\n");
    exit(2);
  }
  return score;
}

static int joint_search(int score);

static int same_merge(const Chain *previous, int rows) {
  if (rows != count) { return 0; }
  for (int h = 1; h < rows; h++) {
    const Chain *a = previous + h, *b = proof + h;
    if (a->n != b->n || strcmp(a->name, b->name)) { return 0; }
    for (int j = 0; j <= a->n; j++) {
      if ((j && a->rule[j] != b->rule[j]) || !same(a->t + j, b->t + j)) { return 0; }
    }
  }
  return 1;
}

static int import_chain(const Chain *r) {
  if (count >= MAX) { return 0; }
  Chain *c = proof + count;
  *c = *r;
  if (*r->name == 'L') { snprintf(c->name, 12, "L%u", (unsigned)count); }
  for (int j = 1; j <= c->n; j++) {
    c->rule[j] = face(c->t + j - 1, c->t + j, count);
    if (!c->rule[j]) { return 0; }
  }
  count++;
  return 1;
}

static int known_path(const Chain *r) {
  for (int i = 2; i < count; i++) {
    Chain *p = proof + i;
    if (p->n != r->n) { continue; }
    int direct = 1, reverse = 1;
    for (int j = 0; j <= r->n && (direct || reverse); j++) {
      direct &= same(p->t + j, r->t + j);
      reverse &= same(p->t + j, r->t + r->n - j);
    }
    if (direct || reverse) { return 1; }
  }
  return 0;
}

// Keep distinct paths to the same equation. Joint selection prices their parents.
static int target_merge(Chain source[2][MAX], const int length[2], int first, int mask) {
  static const char *names[] = {"T1", "T2", "T3"};
  count = 2;
  proof[1] = source[first][1];
  for (int k = 0; k < 3; k++) {
    // A selected target can justify a previously unavailable lemma.
    int before;
    do {
      before = count;
      for (int pass = 0; pass < 2; pass++) {
        int d = first ^ pass;
        for (int i = 2; i < length[d] && count < MAX - 4 + k; i++) {
          Chain *r = source[d] + i;
          if (*r->name == 'L' && !known_path(r)) {
            import_chain(r);
          }
        }
      }
    } while (count != before);
    int d = (mask >> k) & 1;
    int i = 2;
    while (i < length[d] && strcmp(source[d][i].name, names[k])) { i++; }
    if (i == length[d] || !import_chain(source[d] + i)) { return 0; }
  }
  return 1;
}

static int combine(const char *path, int low, int targets) {
  static Chain source[2][MAX];
  static Chain merged[MAX];
  int rows = 0, skipped = 0, accepted = 0;
  int length[2] = {count, 0};
  int rank = peak_rank(), size = area();
  memcpy(source[0], proof, sizeof(proof));
  memset(proof, 0, sizeof(proof));
  count = 0;
  require(freopen(path, "r", stdin) != NULL);
  read_proof();
  check_problem();
  length[1] = count;
  memcpy(source[1], proof, sizeof(proof));
  int saved = length[0];
  memcpy(best, source[0], sizeof(best));
  int other = peak_rank(), steps = 0;
  term_limit = (rank > other ? rank : other) / (MAX * TERMS);
  for (int i = 2; i < count; i++) { steps += proof[i].n; }
  if (steps < low || (steps == low && (other < rank || (other == rank && area() < size)))) {
    saved = count;
    low = steps;
    rank = other;
    size = area();
    memcpy(best, proof, sizeof(best));
  }
  for (int d = 0; d < 2; d++) {
    for (int cut = targets ? 0 : 2; cut <= (targets ? 7 : length[d]); cut++) {
      if (targets) {
        if (!target_merge(source, length, d, cut)) { continue; }
        accepted++;
      } else {
        memcpy(proof, source[d], cut * sizeof(Chain));
        count = cut;
        for (int i = 2; i < count; i++) {
          if (*proof[i].name == 'L') { snprintf(proof[i].name, 12, "L%u", (unsigned)i); }
        }
        for (int i = 2; i < length[1-d] && count < MAX; i++) {
          Chain *r = source[1-d] + i;
          int lemma = *r->name == 'L';
          if (lemma ? face(r->t, r->t + r->n, count) : lookup(r->name)) { continue; }
          import_chain(r);
        }
      }
      if (count == MAX || (commute ? !lookup("TC") : !lookup("T1") || !lookup("T2") || !lookup("T3"))) {
        continue;
      }
      if (same_merge(merged, rows)) {
        skipped++;
        continue;
      }
      // An unused imported lemma can still shorten several later rows.
      rows = count;
      memcpy(merged, proof, rows * sizeof(Chain));
      for (int joint = 0; joint < 2; joint++) {
        if (joint) {
          count = rows;
          memcpy(proof, merged, rows * sizeof(Chain));
        }
        int cost = joint ? joint_search(MAX * TERMS) : compact(0);
        int value = peak_rank();
        if (cost < low || (cost == low && (value < rank || (value == rank && area() < size)))) {
          rank = value;
          size = area();
          fprintf(stderr, "combined %d %d -> %d\n", d, cut, cost);
          low = cost;
          saved = count;
          memcpy(best, proof, sizeof(best));
        }
      }
    }
  }
  if (targets) { fprintf(stderr, "target merges %d\n", accepted); }
  if (skipped) { fprintf(stderr, "skipped %d repeated merges\n", skipped); }
  count = saved;
  memcpy(proof, best, sizeof(proof));
  return low;
}

typedef struct {
  uint64_t need, used;
  int cost;
} Choice;

typedef struct {
  int n;
  Choice v[FRONTIER_LIMIT];
} Frontier;

static int truncated;

// A can reuse B's continuation if its savings also pay for every
// extra row using only parents in the union. All parents precede users.
static int dominates(const Frontier *rows, Choice a, Choice b) {
  int budget = b.cost - a.cost;
  if (budget < 0) { return 0; }
  uint64_t extra = a.need & ~b.need;
  if (!extra) { return 1; }
  if (!rows || budget < __builtin_popcountll(extra)) { return 0; }
  for (; extra; extra &= extra - 1) {
    const Frontier *row = rows + __builtin_ctzll(extra);
    int cost = budget + 1;
    for (int j = 0; j < row->n; j++) {
      Choice x = row->v[j];
      if (x.cost < cost && !(x.need & ~(a.need | b.need))) { cost = x.cost; }
    }
    budget -= cost;
    if (budget < 0) { return 0; }
  }
  return 1;
}

static void insert_choice(const Frontier *rows, Frontier *f, uint64_t need, int cost, uint64_t used) {
  Choice candidate = {need, used, cost};
  for (int i = 0; i < f->n; i++) {
    if (dominates(rows, f->v[i], candidate)) { return; }
  }
  for (int i = 0; i < f->n;) {
    Choice *a = f->v + i;
    if (dominates(rows, candidate, *a)) {
      *a = f->v[--f->n];
    } else { i++; }
  }
  if (f->n < FRONTIER_LIMIT) { f->v[f->n++] = candidate; }
  else { truncated = 1; }
}

static void offer(Frontier *f, uint64_t need, int cost, uint64_t used) {
  insert_choice(NULL, f, need, cost, used);
}

static uint64_t parent_bit(int id) {
  return id <= 1 || *proof[id].name != 'L' ? 0 : UINT64_C(1) << id;
}

static void reconstruct(int h, uint64_t hidden) {
  Chain old = proof[h], *r = proof + h;
  Route path[TERMS] = {0};
  for (int i = old.n - 1; i >= 0; i--) {
    path[i].cost = TERMS;
    for (int j = old.n; j > i; j--) {
      if (path[j].cost + 1 >= path[i].cost) { continue; }
      // Ask move to reconstruct a one- or two-step bridge using only selected rows.
      r->n = 3;
      r->t[0] = old.t[i];
      r->t[3] = old.t[j];
      if (!move(h, 0, 3, 0, hidden, 1)) { continue; }
      int cost = r->n + path[j].cost;
      if (cost < path[i].cost) {
        path[i] = (Route){j, r->rule[1], r->n == 2 ? r->rule[2] : 0, cost, r->t[1]};
      }
    }
  }
  require(path[0].cost < TERMS);
  apply_route(r, &old, path);
}

// Charge selected rows once in reverse proof order.
static Choice select_rows(const Frontier *rows, uint64_t required, int priced) {
  static Frontier live, prev;
  const Frontier *prices = priced ? rows : NULL;
  live.n = 0;
  offer(&live, required, 0, 0);
  for (int h = count - 1; h >= 2; h--) {
    uint64_t flag = parent_bit(h);
    prev = live;
    live.n = 0;
    for (int a = 0; a < prev.n; a++) {
      Choice x = prev.v[a];
      if (flag && !(flag & x.need)) {
        insert_choice(prices, &live, x.need, x.cost, x.used);
        continue;
      }
      for (int b = 0; b < rows[h].n; b++) {
        Choice y = rows[h].v[b];
        insert_choice(prices, &live, (x.need & ~flag) | y.need, x.cost + y.cost, x.used | flag);
      }
    }
  }
  require(live.n == 1);
  return live.v[0];
}

static int joint_pass(int score) {
  exact_cap = 1;
  static Frontier paths[TERMS];
  truncated = 0;
  static Frontier rows[MAX];
  uint64_t must[MAX] = {0}, required = 0;
  for (int h = 2; h < count; h++) {
    Chain *r = proof + h;

    Edit *cache[TERMS] = {0};
    int sizes[TERMS] = {0};
    size_t reserved = 0;
    paths[0].n = 0;
    offer(paths, 0, 0, 0);
    for (int j = 1; j <= r->n; j++) {
      paths[j].n = 0;
      int nr = edits(r->t + j, h, 52, right, 0);
      static IndexBlock blocks[(2 * MAX * CAP + 63) / 64];
      memset(blocks, 0, (nr + 63) / 64 * sizeof(IndexBlock));
      for (int b = 0; b < nr; b++) {
        index_edit(blocks + b / 64, b % 64, right + b);
      }
      for (int i = 0; i < j; i++) {
        Frontier edge;
        edge.n = 0;
        for (int k = 1; k < h; k++) {
          if (valid(r->t + i, r->t + j, k) || valid(r->t + i, r->t + j, -k)) { offer(&edge, parent_bit(k), 1, 0); }
        }
        if (!cache[i]) {
          // At most two edits per earlier rule per prefix position.
          size_t space = 2u * (h - 1) * r->t[i].n;
          if (reserved + space > sizeof(left) / sizeof(*left)) {
            memset(cache, 0, sizeof(cache));
            reserved = 0;
          }
          cache[i] = left + reserved;
          sizes[i] = edits(r->t + i, h, 26, cache[i], 0);
          reserved += sizes[i];
        }
        Edit *lhs = cache[i];
        uint64_t covered = 0;
        for (int k = 0; k < edge.n; k++) { covered |= edge.v[k].need ? edge.v[k].need : UINT64_MAX; }
        int nl = sizes[i];
        for (int a = 0; a < nl; a++) {
          if (covered & (UINT64_C(1) << abs(lhs[a].rule))) { continue; }
          for (int base = 0; base < nr; base += 64) {
            uint64_t mask = compatible_edits(blocks + base / 64, nr - base, lhs + a);
            for (; mask; mask &= mask - 1) {
              int b = base + __builtin_ctzll(mask);
              Term u;
              if (join_edits(lhs + a, right + b, &u) && !same(&u, r->t + i) && !same(&u, r->t + j)) {
                offer(&edge, parent_bit(abs(lhs[a].rule)) | parent_bit(abs(right[b].rule)), 2, 0);
              }
            }
          }
        }
        for (int b = 0; b < edge.n; b++) {
          for (uint64_t m = edge.v[b].need; m; m &= m - 1) {
            edge.v[b].need |= must[__builtin_ctzll(m)];
          }
        }
        for (int a = 0; a < paths[i].n; a++) {
          for (int b = 0; b < edge.n; b++) {
            Choice x = paths[i].v[a], y = edge.v[b];
            if (x.cost + y.cost < TERMS) { offer(paths + j, x.need | y.need, x.cost + y.cost, 0); }
          }
        }
      }
    }
    rows[h] = paths[r->n];
    if (!rows[h].n) { return score; }
    must[h] = rows[h].v[0].need;
    for (int i = 1; i < rows[h].n; i++) { must[h] &= rows[h].v[i].need; }
    if (!parent_bit(h)) { required |= must[h]; }
  }
  int incomplete = truncated;
  truncated = 0;
  Choice pick = select_rows(rows, required, 0);
  if (truncated) {
    truncated = 0;
    Choice retry = select_rows(rows, required, 1);
    if (retry.cost < pick.cost) { pick = retry; }
  }
  truncated |= incomplete;
  if (truncated) { fprintf(stderr, "joint dependency search truncated at %d choices\n", FRONTIER_LIMIT); }
  if (pick.cost >= score) { return compact(0); }
  uint64_t hidden = 0;
  for (int h = 2; h < count; h++) {
    if (parent_bit(h) && !(pick.used & parent_bit(h))) { hidden |= parent_bit(h); }
    else { reconstruct(h, hidden); }
  }
  int result = compact(0);
  require(result <= pick.cost);
  return result;
}

// Inlining exposes intermediate terms that were absent from the caller.
static int joint_search(int score) {
  for (;;) {
    int next = joint_pass(score);
    if (next >= score) { return score; }
    score = next;
  }
}

#ifdef ATP_SHORTEN_DISCOVER
#include "atp_shorten_paths.c"
#include "atp_shorten_pivots.c"
#include "atp_shorten_choose.c"
#include "atp_shorten_parts.c"
#include "atp_shorten_order.c"
#include "atp_shorten_explore.c"
#endif

// A zero pass limit means to stop at the first plateau.
static int extract_rounds(int score, int passes) {
  static Chain previous[MAX];
  int rows = 0;
  extract_mode = revisit = 1;
  for (int pass = 0; !passes || pass < passes; pass++) {
    int before = score, size = area();
    erase_loops();
    score = reroute(compact(0), 0);
    // Rerouting alone may have improved the previous round. Avoid
    // repeating a deterministic search on exactly the same proof.
    if (rows && same_merge(previous, rows)) {
      break;
    }
    rows = count;
    memcpy(previous, proof, rows * sizeof(Chain));
    score = mine(score, 1);
    score = lighten();
    if (score == before && area() >= size) {
      break;
    }
    if (!same_merge(previous, rows)) {
      rows = 0;
    }
  }
  return score;
}

static int prepare(int score) {
  score = joint_search(score);
  exact_cap = 0;
  term_limit = peak_rank() / (MAX * TERMS);
  peak_limit = score;
  score = mine(score, 0);
  peak_limit = 0;
  term_limit = peak_rank() / (MAX * TERMS);
  return extract_rounds(score, 0);
}

typedef struct {
  int height, score, rows;
  Chain chains[MAX];
} PeakRecord;

static void remember_peak(PeakRecord *record, int score) {
  int height = peak_rank() / (MAX * TERMS);
  if (!record->rows || height < record->height || (height == record->height && score < record->score)) {
    record->height = height;
    record->score = score;
    record->rows = count;
    memcpy(record->chains, proof, sizeof(proof));
  }
}

static int reduce_peak(int score, PeakRecord *record) {
  term_limit = peak_rank() / (MAX * TERMS);
  for (;;) {
    int before = peak_rank();
    remember_peak(record, score);
    peak_limit = score + 2;
    score = mine(score, 0);
    term_limit = peak_rank() / (MAX * TERMS);
    if (peak_rank() >= before) {
      break;
    }
  }
  peak_limit = 0;
  return extract_rounds(score, 0);
}

// Keep the low-peak intermediate even when subsequent exchanges expand it.
static int refine_paths(int score, int prefer_peak) {
  static Chain shortest[MAX];
  static PeakRecord small;
  int rows = count, low = score, rank = peak_rank(), size = area();
  memcpy(shortest, proof, sizeof(proof));
  for (;;) {
    seed = 1;
    extract_mode = exact_cap = revisit = 0;
    score = joint_search(reduce_peak(score, &small));
    remember_peak(&small, score);
    seed = 1;
    term_limit = CAP;
    revisit = 0;
    score = exchange_paths(score, 0);
    remember_peak(&small, score);
    int next = peak_rank(), total = area();
    if (score > low || (score == low && (next > rank || (next == rank && total >= size)))) {
      break;
    }
    low = score;
    rank = next;
    size = total;
    rows = count;
    memcpy(shortest, proof, sizeof(proof));
  }
  count = prefer_peak ? small.rows : rows;
  memcpy(proof, prefer_peak ? small.chains : shortest, sizeof(proof));
  return prefer_peak ? small.score : low;
}

static int nand_bound(const char *arg) {
  char *end;
  long cap = strtol(arg, &end, 10);
  require(!*end && cap >= 1 && cap <= CAP / 2);
  int bound = 2 * (int)cap + 1;
  require(bound >= peak_rank() / (MAX * TERMS));
  return bound;
}

// Tighten against the original rows. The selected proof can already
// have inlined or discarded a lemma needed by a lower-peak route.
static int bounded_joint(int score, int bound) {
  static Chain input[MAX];
  int rows = count, floor = peak_rank() / (MAX * TERMS), limit = bound;
  memcpy(input, proof, rows * sizeof(Chain));
  int low = score, kept = rows;
  for (;;) {
    term_limit = bound;
    int cost = joint_search(score);
    if (cost > low) {
      count = kept;
      memcpy(proof, best, kept * sizeof(Chain));
      break;
    }
    low = cost;
    int height = peak_rank() / (MAX * TERMS);
    require(height <= bound);
    if (height <= floor) { break; }
    kept = count;
    memcpy(best, proof, kept * sizeof(Chain));
    bound = height - 2;
    count = rows;
    memcpy(proof, input, rows * sizeof(Chain));
  }
  term_limit = limit;
  return low;
}

static int walk(int score, int rounds, int ceiling, int limit, int automatic, int native) {
  int low = score, size = area(), saved = count;
  if (automatic || rounds > 0) {
    begin_walk();
  }
  copy_walk(best, proof, saved);
  static Chain incumbent[MAX];
  int baseline = low, initial = saved;
  if (automatic) {
    copy_walk(incumbent, best, initial);
    rounds = 256 * low;
    ceiling = size + size / 12;
  }
  for (int k = 0; k < rounds; k++) {
    if (k % (ceiling ? 64 : 200) == 0) {
      copy_walk(proof, best, saved);
      count = saved;
      score = compact(2 + draw() % (count - 2));
    }
    if (count > 3 && k % (ceiling ? 8 : 100) == 0) {
      shuffle();
    }
    int id = 2 + draw() % (count - 2);
    Chain *c = proof + id;
    if (c->n < 2) {
      continue;
    }
    int len = 2 + draw() % (c->n - 1);
    if (draw() % (ceiling ? 2 : 3) == 0) {
      len = 2;
    }
    if (score < low + (ceiling ? 5 : 3) && draw() % (ceiling ? 8 : 20) == 0) {
      len = 1;
    }
    move(id, draw() % (c->n - len + 1), len, 1, 0, 0);
    score = compact(0);
    int cost = score == low ? area() : 0;
    int better = score < low || (score == low && (ceiling ? cost <= ceiling : cost < size));
    if (limit && count != saved) {
      better = count < saved && score <= limit;
    }
    if (better) {
      size = score == low ? cost : area();
      if (!automatic || score < low) {
        fprintf(stderr, "%d area %d at %d\n", score, size, k);
      }
      if (score != low || !same_merge(best, saved)) {
        copy_walk(best, proof, count);
      }
      low = score;
      saved = count;
    }
  }
  walk_cache = NULL;
  copy_walk(proof, best, saved);
  count = saved;
  if (rounds > 0) {
    low = lighten();
  }
  if (limit) {
    low = reroute(low, limit);
  }
  if (!automatic && ceiling && !limit && !peak_limit && !native) {
    erase_loops();
    low = mine(reroute(compact(0), 0), 0);
  }
  if (automatic && low >= baseline) {
    copy_walk(proof, incumbent, initial);
    count = initial;
    low = baseline;
  }
  return low;
}

static int finish_auto(int score, const PeakRecord *milestone) {
  int low = walk(score, 0, 0, 0, 1, 0);
  if (milestone && peak_rank() / (MAX * TERMS) == milestone->height && low > milestone->score) {
    count = milestone->rows;
    low = milestone->score;
    memcpy(proof, milestone->chains, sizeof(proof));
  }
  return joint_search(low);
}

// Keep the proof but start each stage with the same settings as a fresh run.
static void restart_walk(void) {
  seed = 1;
  extract_mode = exact_cap = revisit = peak_limit = 0;
  term_limit = CAP;
}

static void escape_paths(int score, int bounded, int paths) {
  static Chain chosen[MAX];
  static PeakRecord small;
  int low = score, rank = peak_rank(), size = area(), rows = count;
  memcpy(chosen, proof, sizeof(proof));
  // The path search keeps subproofs intact but restricts new overlaps
  // during exchange to the size difference of the starting axiom.
  if (paths) {
    exchange_growth = abs(proof[1].t[0].n - proof[1].t[proof[1].n].n);
  }
  int stop = bounded || paths ? 4 : 8;
  for (int stage = bounded ? 2 : 0; stage < stop; stage++) {
    restart_walk();
    switch (stage) {
      case 0:
        score = refine_paths(score, 1);
        break;
      case 1: {
        int bound = peak_rank() / (MAX * TERMS) + 4;
        score = bounded_joint(score, bound < CAP ? bound : CAP);
        break;
      }
      case 2:
        seed = 103;
        score = walk(score, 20000, 0, score + 4, 0, 0);
        break;
      case 4:
        seed = 161;
        score = walk(score, 10000, 0, score, 0, 0);
        break;
      case 6:
        score = finish_auto(reduce_peak(score, &small), &small);
        break;
      default:
        score = prepare(score);
        if (!bounded) {
          score = finish_auto(score, NULL);
        }
        break;
    }
    check_problem();
    int next = peak_rank(), total = area();
    if (score < low || (score == low && (next < rank || (next == rank && total < size)))) {
      low = score;
      rank = next;
      size = total;
      rows = count;
      memcpy(chosen, proof, sizeof(proof));
    }
  }
  count = rows;
  memcpy(proof, chosen, sizeof(proof));
#ifdef ATP_SHORTEN_DISCOVER
  if (paths) {
    exchange_growth = 0;
    restart_walk();
    swap_routes(low, ROUTE_CONFLICTS, NULL);
  }
#endif
}

int main(int argc, char **argv) {
  if (argc > 1 && !strncmp(argv[1], "--problem=", 10)) {
    select_problem(argv[1]);
    argv++;
    argc--;
  }
#ifdef ATP_SHORTEN_DISCOVER
  if (argc > 1 && !strncmp(argv[1], "--part=", 7)) {
    part_options(argv[1]);
    argv++;
    argc--;
  }
  char *order[4] = {argv[0]};
  int explore = argc > 1 && !strcmp(argv[1], "--explore");
  if (explore || (argc > 1 && !strcmp(argv[1], "--passes"))) {
    int jobs = argc > 3 ? atoi(argv[3]) : 1, width = argc > 4 && !explore ? atoi(argv[4]) : 1;
    require(argc >= 3 && argc <= 6 - explore && atoi(argv[2]) > 0 && jobs > 0 && !part_cut && !part_seed);
    require(width > 0 && width <= ORDER_STATES);
    if (argc > 5 - explore) {
      order_bound(argv[argc - 1]);
      require(!explore || order_cost == ORDER_SECONDS);
    }
    int pass = explore ? explore_search(atoi(argv[2]), jobs) : order_search(atoi(argv[2]), jobs, width);
    order[1] = (char *)order_passes[pass][0];
    order[2] = (char *)order_passes[pass][1];
    argc = 2 + (order[2] != NULL);
    argv = order;
  }
#endif
  int targets = argc == 4 && !strcmp(argv[1], "--combine") && !strcmp(argv[3], "--targets");
  if (targets) { argc--; }
  int escape = argc > 1 && !strcmp(argv[1], "--escape");
  int lower = argc > 1 && !strcmp(argv[1], "--auto-peak");
  int exchange = argc > 1 && !strcmp(argv[1], "--exchange");
  int derive = argc > 1 && !strcmp(argv[1], "--sheffer");
  int bounded = (exchange || escape || derive) && argc == 3 && !strcmp(argv[2], "--bounded");
  int prefer_peak = argc > 1 && !strcmp(argv[1], "--refine-peak");
  int refine = prefer_peak || (argc > 1 && !strcmp(argv[1], "--refine"));
  int automatic = lower || exchange || refine || escape || (argc > 1 && !strcmp(argv[1], "--auto"));
  int discovery = argc > 1 && (!strcmp(argv[1], "--discover") || !strcmp(argv[1], "--discover-seed"));
  require(!commute || (!discovery && !targets));
  int extend = argc == 3 && !strcmp(argv[1], "--discover") && !strcmp(argv[2], "--escape");
  int boolean = argc > 1 && !strcmp(argv[1], "--boolean");
  int lift = argc > 1 && !strcmp(argv[1], "--lift");
  int swaps = argc > 1 && !strcmp(argv[1], "--swaps");
  int joint = (lift || swaps) && argc == 3 && !strcmp(argv[2], "--joint");
  int paths = (swaps || escape) && argc == 3 && !strcmp(argv[2], "--paths");
  int pivot = swaps && argc == 3 && !strcmp(argv[2], "--pivot");
  int windows = argc > 1 + swaps && !strcmp(argv[1 + swaps], "--windows");
  int vary = argc == 2 && !strcmp(argv[1], "--vary");
  require(vary || argc < 2 || strcmp(argv[1], "--vary"));
  int choose = vary || (argc > 1 && !strcmp(argv[1], "--choose"));
  require(!derive || (commute && (argc == 2 || bounded)));
#ifdef ATP_SHORTEN_DISCOVER
  automatic |= discovery || boolean || swaps || windows || derive || lift || choose;
  lower |= boolean;
#else
  require(argc < 2 || (strcmp(argv[1], "--passes") && strcmp(argv[1], "--explore") && strncmp(argv[1], "--part=", 7)));
  require(!discovery && !boolean && !swaps && !windows && !derive && !lift && !paths && !choose);
#endif
  require(!automatic || argc == 2 || extend || bounded || joint || paths || pivot ||
          (argc == 3 && (boolean || choose || (swaps && windows))));
  if (argc >= 4 && !strcmp(argv[argc - 1], "--reroute")) {
    revisit = 1;
    argc--;
  }
  int shrink = argc >= 4 && !strcmp(argv[3], "--compact");
  require(automatic || argc == 3 || argc == 4 || ((argc == 5 || argc == 6) && (shrink || !strcmp(argv[3], "--lemmas"))));
  int rounds = atoi(argv[1]), score = 0;
  int passes = shrink && argc >= 5 ? atoi(argv[4]) : 1;
  int ceiling = argc == 4 || argc == 6 ? atoi(argv[argc - 1]) : 0;
  int limit = argc >= 5 && !shrink ? atoi(argv[4]) : 0;
  schedule = !strcmp(argv[1], "--schedule");
  int native = schedule || !strcmp(argv[1], "--reprove");
  require(!revisit || (rounds > 0 && (argc == 3 || shrink)));
  require(automatic || argc == 3 || rounds > 0 || native || !strcmp(argv[1], "--peak"));
  require(argc < 5 || (shrink ? passes > 0 : limit > 0));
  require(automatic || argc == 3 || argc == 5 || ceiling > 0 || (argc == 4 && shrink));
  seed = automatic ? 1 : (uint32_t)atoi(argv[2]);
  read_proof();
  check_problem();
#ifdef ATP_SHORTEN_DISCOVER
  if (vary) {
    seed = part_seed ? part_seed : 1;
    choose_vary = 1 + draw() % 3;
  }
  part_begin();
#endif
  require(count > 2);
  for (int i = 2; i < count; i++) {
    score += proof[i].n;
  }
  require(!limit || score <= limit);
  if (exchange || refine || escape) {
    if (escape) {
      escape_paths(score, bounded, paths);
    } else if (refine) {
      refine_paths(score, prefer_peak);
    } else {
      exchange_paths(score, bounded);
    }
    check_problem();
    emit();
    return 0;
  }
#ifdef ATP_SHORTEN_DISCOVER
  if (lift || derive) {
    if (lift) {
      score = lift_search(score);
      if (joint) {
        joint_search(lift_share(score));
      }
    } else {
      space = bounded ? BOUNDED_SPACE : SPACE;
      derive_sheffer();
    }
    check_problem();
    emit();
    return 0;
  }
  if (swaps || windows || choose) {
    if (choose) {
      choose_search(argc == 3 ? choose_mate(argv[2], score) : score);
    } else if (paths) {
      swap_routes(score, ROUTE_CONFLICTS, NULL);
    } else if (pivot) {
      pivot_search(score);
    } else if (joint) {
      swap_search(score, 1);
    } else if (swaps) {
      swap_paths(score);
    }
    if (windows) {
      score = shorten_windows();
      exchange_single = 1;
      exchange_paths(score, 0);
      orient_inputs(0);
    }
    check_problem();
    emit();
    return 0;
  }
  static Chain boolean_input[MAX];
  int input_rows = count, input_cost = score;
  int boolean_bound = boolean && argc == 3 ? nand_bound(argv[2]) : CAP;
  if (boolean) {
    memcpy(boolean_input, proof, sizeof(proof));
  }
  if (discovery) {
    score = prepare(score);
    extract_mode = revisit = 0;
    term_limit = CAP;
    fprintf(stderr, "prepared %d %d\n", score, area());
    score = discover(score);
    if (!strcmp(argv[1], "--discover-seed")) {
      prefer_discovery(score);
      emit();
      return 0;
    }
    term_limit = CAP;
    exact_cap = 0;
  }
#endif
  if (!strcmp(argv[1], "--combine")) { require(argc == 3); score = combine(argv[2], score, targets); }
  static PeakRecord milestone;
  if (lower) {
    score = reduce_peak(score, &milestone);
  } else if (automatic) {
    score = prepare(score);
  } else if (!strcmp(argv[1], "--extract")) {
    passes = atoi(argv[2]);
    require(argc == 3 && passes > 0);
    score = extract_rounds(score, passes);
  }
  peak_limit = !strcmp(argv[1], "--peak") ? (ceiling ? ceiling : MAX * TERMS) : 0;
  if (peak_limit) {
    int attempts = atoi(argv[2]);
    require(argc <= 4 && !shrink && attempts > 0 && score <= peak_limit);
    for (int k = 0; k < attempts; k++) {
      int bound = peak_rank();
      score = mine(score, 0);
      if (peak_rank() >= bound) {
        break;
      }
    }
  }
  if (native) {
    require(argc == 3 || (argc == 4 && ceiling >= 4 && ceiling < TERMS));
    seed = 1;
    score = reprove(score, argv[2], ceiling);
  }
  if (rounds > 0 && ((!ceiling && !limit) || shrink)) {
    for (int pass = 0; pass < passes; pass++) {
      int before = score, size = area();
      erase_loops();
      score = mine(reroute(compact(0), 0), shrink);
      if (shrink && (pass + 1 < passes || ceiling)) {
        score = lighten();
      }
      if (score == before && area() >= size) {
        break;
      }
    }
  }
  int low = automatic ? finish_auto(score, lower ? &milestone : NULL) :
                        walk(score, rounds, ceiling, limit, 0, native);
  if (!strcmp(argv[1], "--inline")) {
    int budget = atoi(argv[2]);
    require(argc == 3 && score <= budget);
    static Chain original[MAX];
    int old = count, saved = count;
    memcpy(original, proof, sizeof(proof));
    for (int i = 2; i < old; i++) {
      if (*original[i].name != 'L') {
        continue;
      }
      count = old;
      memcpy(proof, original, sizeof(proof));
      compact(i);
      erase_loops();
      int cost = compact(0);
      if (cost <= budget && (count < saved || (count == saved && cost < low))) {
        low = cost;
        saved = count;
        memcpy(best, proof, sizeof(best));
      }
    }
    memcpy(proof, best, sizeof(best));
    count = saved;
  }
  if (!strcmp(argv[1], "--joint")) {
    require(argc == 3);
    low = bounded_joint(low, nand_bound(argv[2]));
  }
#ifdef ATP_SHORTEN_DISCOVER
  if (boolean) {
    extract_mode = revisit = 0;
    boolean_routes(boolean_input, input_rows, input_cost, low, boolean_bound);
  }
  if (discovery) {
    low = prefer_discovery(low);
    if (extend) {
      escape_paths(low, 0, 0);
    }
  }
#endif
  check_problem();
  emit();
  int peak = 0, rewrites = 0;
  for (int i = 1; i < count; i++) {
    if (i > 1) {
      rewrites += proof[i].n;
    }
    for (int j = 0; j <= proof[i].n; j++) {
      int nodes = proof[i].t[j].n / 2;
      if (nodes > peak) {
        peak = nodes;
      }
    }
  }
  fprintf(stderr, "rewrites %d area %d peak %d lemmas %d\n", rewrites, area(), peak, count - (commute ? 3 : 5));
  return 0;
}
