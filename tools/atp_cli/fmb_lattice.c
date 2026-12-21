// Search finite lattices for a counterexample to a ground equation.
// The two absorption laws identify the operations. Either can be meet:
// the dual of every lattice is also enumerated.
enum { LAT_N = 11, LAT_PLAIN_N = 16, LAT_SAT_N = 24 };
enum { LAT_COMP = 2, LAT_LOW, LAT_HIGH, LAT_SYMBOLS };

typedef struct {
  FmbEquation ax[ALG_EQNS], goal;
  u32         op[LAT_SYMBOLS], nax, down[LAT_N], n;
  int         ortho;
  u8          table[LAT_SYMBOLS][LAT_SAT_N][LAT_SAT_N], witness[ALG_VARS];
  u8          reject[ALG_EQNS][ALG_VARS];
  u64         tried, visits, branches;
  int         stopped;
} LatSearch;

// f(x, g(x, y)) = x, allowing either argument order.
static int fmb_lat_absorb(Term t, Term x, u32 *pair) {
  if (term_tag(x) != TAG_FVR || term_tag(t) != TAG_CTR || term_ctr_n(t) != 2u) {
    return 0;
  }
  u32 side = term_ctr_at(t, 0u) == x ? 0u : 1u;
  Term inner = term_ctr_at(t, 1u - side);
  if (term_ctr_at(t, side) != x || term_tag(inner) != TAG_CTR || term_ctr_n(inner) != 2u ||
      term_ext(t) == term_ext(inner)) {
    return 0;
  }
  side = term_ctr_at(inner, 0u) == x ? 0u : 1u;
  Term y = term_ctr_at(inner, 1u - side);
  if (term_ctr_at(inner, side) != x || term_tag(y) != TAG_FVR || y == x) {
    return 0;
  }
  pair[0] = term_ext(t);
  pair[1] = term_ext(inner);
  return 1;
}

static int fmb_lat_signature(FolClause **cls, int count, u32 *op) {
  if (count < 3 || count > ALG_EQNS + 1 || fmb_input_refused()) {
    return 0;
  }
  int absorption = 0, negative = 0;
  for (int i = 0; i < count; i++) {
    if (cls[i] == NULL || cls[i]->n_lits != 1u || !fol_atom_is_eq(cls[i]->lits[0].atom)) {
      return 0;
    }
    if (cls[i]->lits[0].sign) {
      negative++;
      continue;
    }
    Term a = term_ctr_at(cls[i]->lits[0].atom, 0u);
    Term b = term_ctr_at(cls[i]->lits[0].atom, 1u);
    u32 pair[2];
    if (fmb_lat_absorb(a, b, pair) || fmb_lat_absorb(b, a, pair)) {
      if (!absorption) {
        op[0] = pair[0];
        op[1] = pair[1];
        absorption = 1;
      } else if (pair[0] == op[1] && pair[1] == op[0]) {
        absorption = 2;
      }
    }
  }
  return absorption == 2 && negative == 1;
}

// Either choice of the first absorption operation as meet works. Read
// the matching bound and complement from f(x,c(x)) = d or its reverse.
static int fmb_lat_ortho(u32 *op, FolClause **cls, int count, int *rows) {
  u32 bounds = 0u;
  for (int i = 0; i < count; i++) {
    FolLit lit = cls[i]->lits[0];
    if (lit.sign) {
      continue;
    }
    for (u32 j = 0; j < 2u; j++) {
      Term t = term_ctr_at(lit.atom, j), d = term_ctr_at(lit.atom, 1u - j);
      if (term_tag(t) != TAG_CTR || term_ctr_n(t) != 2u ||
          term_tag(d) != TAG_CTR || term_ctr_n(d) != 0u) {
        continue;
      }
      u32 k = term_ext(t) == op[0] ? 0u : 1u;
      if (term_ext(t) != op[k]) {
        continue;
      }
      u32 side = term_tag(term_ctr_at(t, 0u)) == TAG_FVR ? 0u : 1u;
      Term x = term_ctr_at(t, side), u = term_ctr_at(t, 1u - side);
      if (term_tag(x) != TAG_FVR || term_tag(u) != TAG_CTR ||
          term_ctr_n(u) != 1u || term_ctr_at(u, 0u) != x) {
        continue;
      }
      if ((bounds && op[LAT_COMP] != term_ext(u)) ||
          ((bounds & (1u << k)) && op[LAT_LOW + k] != term_ext(d))) {
        return 0;
      }
      op[LAT_COMP] = term_ext(u);
      op[LAT_LOW + k] = term_ext(d);
      if (rows && !side) {
        rows[k] = j ? -(i + 1) : i + 1;
      }
      bounds |= 1u << k;
    }
  }
  return bounds == 3u && op[LAT_LOW] != op[LAT_HIGH];
}

// Only the lattice searches assume commutativity and idempotence.
static int fmb_binary_term(FmbEquation *e, Term t, const u32 *op, u32 nops, int ground, u32 depth) {
  if (depth > ALG_OPS) {
    return -1;
  }
  if (nops == LAT_SYMBOLS && term_tag(t) == TAG_CTR) {
    if (term_ctr_n(t) == 1u && term_ext(t) == op[LAT_COMP]) {
      int a = fmb_binary_term(e, term_ctr_at(t, 0u), op, nops, ground, depth + 1u);
      return fmb_alg_node(e, LAT_COMP, a, a);
    }
    if (term_ctr_n(t) == 0u) {
      for (u8 k = LAT_LOW; k <= LAT_HIGH; k++) {
        if (term_ext(t) == op[k]) {
          return fmb_alg_node(e, k, 0, 0);
        }
      }
    }
  }
  if (ground ? term_tag(t) == TAG_CTR && term_ctr_n(t) == 0u : term_tag(t) == TAG_FVR) {
    return fmb_alg_slot(e, t);
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) != 2u ||
      (term_ext(t) != op[0] && (nops == 1u || term_ext(t) != op[1]))) {
    return -1;
  }
  u8 f = term_ext(t) != op[0];
  int a = fmb_binary_term(e, term_ctr_at(t, 0u), op, nops, ground, depth + 1u);
  int b = fmb_binary_term(e, term_ctr_at(t, 1u), op, nops, ground, depth + 1u);
  if (a < 0 || b < 0) {
    return -1;
  }
  if (nops >= 2u && a == b) {
    return a;
  }
  if (nops >= 2u && a > b) {
    int tmp = a;
    a = b;
    b = tmp;
  }
  return fmb_alg_node(e, f, a, b);
}

// A pure meet or join of the same variables on both sides holds in
// every lattice. Absorption also needs no per-table evaluation.
static int fmb_lat_law(const FmbEquation *e) {
  if (e->lhs == e->rhs) {
    return 1;
  }
  u32 mask[ALG_VARS + ALG_OPS];
  for (u32 i = 0; i < ALG_VARS; i++) {
    mask[i] = 1u << i;
  }
  u32 ops = 0;
  for (u32 i = 0; i < e->count; i++) {
    FmbAlgNode v = e->node[i];
    if (v.op >= LAT_COMP) {
      return 0;
    }
    mask[ALG_VARS + i] = mask[v.a] | mask[v.b];
    ops |= 1u << v.op;
  }
  return ops != 3u && mask[e->lhs] == mask[e->rhs];
}

static int fmb_lat_compile(LatSearch *s, FolClause **cls, int count) {
  s->ortho = fmb_lat_ortho(s->op, cls, count, NULL);
  u32 nops = s->ortho ? LAT_SYMBOLS : 2u;
  for (int i = 0; i < count; i++) {
    FolLit lit = cls[i]->lits[0];
    FmbEquation e = {0};
    Term lhs = term_ctr_at(lit.atom, 0u), rhs = term_ctr_at(lit.atom, 1u);
    int a = fmb_binary_term(&e, lhs, s->op, nops, lit.sign, 0u);
    int b = fmb_binary_term(&e, rhs, s->op, nops, lit.sign, 0u);
    if (a < 0 || b < 0) {
      return 0;
    }
    e.lhs = (u8)a;
    e.rhs = (u8)b;
    if (lit.sign) {
      s->goal = e;
    } else {
      u32 pair[2];
      if (!fmb_lat_law(&e) && !fmb_lat_absorb(lhs, rhs, pair) && !fmb_lat_absorb(rhs, lhs, pair)) {
        s->ax[s->nax++] = e;
      }
    }
  }
  return !fmb_lat_law(&s->goal);
}

fn int fmb_lat_eval(const LatSearch *s, const FmbEquation *e, u8 *v) {
  for (u32 j = 0; j < e->count; j++) {
    FmbAlgNode a = e->node[j];
    v[ALG_VARS + j] = s->table[a.op][v[a.a]][v[a.b]];
  }
  return v[e->lhs] != v[e->rhs];
}

// Interpret the compiled equations over the two tables. For a negative
// equation the slots are constants, so keep the first separating tuple.
static int fmb_lat_diff(LatSearch *s, const FmbEquation *e, u8 *v, u32 slots, u32 forced) {
  if (forced) {
    u8 x = (u8)__builtin_ctz(forced);
    for (u32 bits = slots; bits && !s->stopped; bits &= bits - 1u) {
      u32 i = (u32)__builtin_ctz(bits);
      v[i] = x;
      if (fmb_lat_diff(s, e, v, slots ^ (1u << i), forced & (forced - 1u))) {
        return 1;
      }
    }
    return 0;
  }
  for (u32 bits = slots; bits; bits &= bits - 1u) {
    v[__builtin_ctz(bits)] = 0u;
  }
  for (;;) {
    if ((++s->visits & 4095u) == 0u && cli_fe_late()) {
      s->stopped = 1;
      return 0;
    }
    if (fmb_lat_eval(s, e, v)) {
      return 1;
    }
    if (!fmb_alg_next(v, slots, s->n)) {
      return 0;
    }
  }
}

#include "fmb_lattice_sat.c"

// A smallest witness has no proper quotient separating the two goal
// values. Try identifying each join-irreducible with its lower cover.
// Close the merges under translation by every element in both tables.
static int fmb_lat_quotient(const LatSearch *s, u32 x, u32 y) {
  for (u32 a = 1u; a < s->n; a++) {
    u32 below = s->down[a] ^ (1u << a);
    u32 b     = 31u - (u32)__builtin_clz(below);
    if (s->down[b] != below) {
      continue;
    }
    u32 cls[LAT_N], left[LAT_N], right[LAT_N];
    for (u32 i = 0u; i < s->n; i++) {
      cls[i] = 1u << i;
    }
    cls[a] = cls[b] = (1u << a) | (1u << b);
    left[0] = a;
    right[0] = b;
    u32 end = 1u;
    for (u32 i = 0u; i < end && cls[x] != cls[y]; i++) {
      for (u32 op = 0u; op < 2u; op++) {
        for (u32 j = 0u; j < s->n; j++) {
          u32 u = s->table[op][left[i]][j];
          u32 v = s->table[op][right[i]][j];
          if (cls[u] != cls[v]) {
            left[end] = u;
            right[end++] = v;
            u32 mask = cls[u] | cls[v];
            for (u32 k = mask; k; k &= k - 1u) {
              cls[__builtin_ctz(k)] = mask;
            }
          }
        }
      }
    }
    if (cls[x] != cls[y]) {
      return 1;
    }
  }
  return 0;
}

static int fmb_lat_candidate(LatSearch *s, u32 generators) {
  // A finite meet semilattice with top has joins. The least common
  // upper bound is the first common upper bound in this linear extension.
  u32 up[LAT_N] = {0};
  for (u32 i = 0; i < s->n; i++) {
    for (u32 d = s->down[i]; d; d &= d - 1u) {
      up[__builtin_ctz(d)] |= 1u << i;
    }
  }
  for (u32 i = 0; i < s->n; i++) {
    for (u32 j = 0; j <= i; j++) {
      u8 join = (u8)__builtin_ctz(up[i] & up[j]);
      s->table[1][i][j] = s->table[1][j][i] = join;
    }
  }
  s->tried++;
  u8 v[ALG_VARS + ALG_OPS] = {0};
  if (!fmb_lat_diff(s, &s->goal, v, (1u << s->goal.vars) - 1u, generators)) {
    return 0;
  }
  if (s->nax && fmb_lat_quotient(s, v[s->goal.lhs], v[s->goal.rhs])) {
    return 0;
  }
  memcpy(s->witness, v, ALG_VARS);
  for (u32 i = 0; i < s->nax; i++) {
    // Neighboring orders often fail a law on the very same assignment.
    // Domain sizes only grow, so a saved tuple is always in range.
    memcpy(v, s->reject[i], ALG_VARS);
    if (fmb_lat_eval(s, &s->ax[i], v)) {
      return 0;
    }
    if (fmb_lat_diff(s, &s->ax[i], v, (1u << s->ax[i].vars) - 1u, 0u) || s->stopped) {
      memcpy(s->reject[i], v, ALG_VARS);
      return 0;
    }
  }
  return 1;
}

static int fmb_lat_extend(LatSearch *s, u32 v, u32 twins, u32 covered, u32 needed, u32 cuts) {
  if ((++s->branches & 1023u) == 0u && cli_fe_late()) {
    s->stopped = 1;
    return 0;
  }
  // Add elements from bottom to top, choosing the smallest available
  // strict predecessor mask first. Newly available masks contain bit v.
  u32 all = (1u << v) - 1u;
  u32 prev = s->down[v - 1u] ^ (1u << (v - 1u));
  u32 first = v + 1u == s->n ? all : prev | 1u;
  for (u32 pred = first; pred <= all && !s->stopped; pred += 2u) {
    // Twins have identical strict lower and upper sets so far. Distinguish
    // the lower-numbered one first, then release the tie.
    if (pred & twins & ~(pred << 1)) {
      continue;
    }
    u32 i = 0u;
    for (; i < v; i++) {
      // Bottom belongs to both sets. Their intersection must be the
      // principal ideal of the meet. This also enforces downward closure.
      u32 common = pred & s->down[i];
      u32 meet = 31u - (u32)__builtin_clz(common);
      if (s->down[meet] != common) {
        break;
      }
      s->table[0][i][v] = s->table[0][v][i] = (u8)meet;
    }
    if (i != v) {
      continue;
    }
    u32 parents = 0u, left = pred;
    while (left) {
      u32 j = 31u - (u32)__builtin_clz(left);
      parents |= 1u << j;
      left &= ~s->down[j];
    }
    u32 bit = 1u << v;
    s->down[v] = pred | bit;
    s->table[0][v][v] = (u8)v;
    // In a smallest countermodel the goal constants generate the entire
    // lattice. A point with at most one cover in either direction cannot
    // be obtained by a nontrivial meet or join, so must be a generator.
    u32 generators = needed & ~(parents & covered);
    if (!(parents & (parents - 1u))) {
      generators |= bit;
    }
    if (v + 1u == s->n) {
      // An interior point comparable with every element gives two smaller
      // quotients. One of them still separates the two sides of the goal.
      if (!cuts && __builtin_popcount(generators) <= s->goal.vars &&
          fmb_lat_candidate(s, generators)) {
        return 1;
      }
      continue;
    }
    u32 tied = twins & ~(pred ^ (pred << 1));
    if (pred == prev) {
      tied |= bit;
    }
    u32 comparable = (cuts & pred) | (pred == all ? bit : 0u);
    if (fmb_lat_extend(s, v + 1u, tied, covered | parents, generators, comparable)) {
      return 1;
    }
  }
  return 0;
}

static int fmb_binary_claim(const LatSearch *s, const char *text, u32 nops) {
  fmb_alg_begin();
  int ok = 1;
  for (u32 k = 0; k < nops && ok; k++) {
    ok = fmb_alg_put(s->op[k], 2u, (const u8 *)s->table[k], LAT_SAT_N, s->n);
  }
  if (s->ortho && ok) {
    u8 complement[LAT_SAT_N], bounds[2] = {0u, 1u};
    for (u32 k = 0; k < s->n; k++) {
      complement[k] = (u8)(k ^ 1u);
    }
    ok = fmb_alg_put(s->op[LAT_COMP], 1u, complement, 0u, s->n) &&
         fmb_alg_put(s->op[LAT_LOW], 0u, bounds, 0u, s->n) &&
         fmb_alg_put(s->op[LAT_HIGH], 0u, bounds + 1u, 0u, s->n);
  }
  for (u32 k = 0; k < s->goal.vars && ok; k++) {
    ok = fmb_alg_put(s->goal.label[k], 0u, s->witness + k, 0u, s->n);
  }
  return fmb_alg_finish(text, s->n, ok);
}

static int fmb_lattice(FolClause **cls, int count, const char *text, const u32 *op,
                       LatSat *p, double end) {
  LatSearch s = {.op = {op[0], op[1]}, .down = {1u}};
  if (!fmb_lat_compile(&s, cls, count)) {
    return 0;
  }
  double saved = g_cli_fe_deadline, started = cli_wall_now();
  g_cli_fe_deadline = end;
  int claimed = 0;
  int found = 0;
  if (s.ortho) {
    u32 start = p->sat ? p->n : LAT_PLAIN_N;
    for (u32 n = start; n <= LAT_SAT_N && !cli_fe_late(); n += 4u) {
      if (p->sat == NULL && !fmb_lat_prepare_ex(p, &s.goal, n, 1)) {
        continue;
      }
      found = fmb_lat_sat(p, &s);
      if (found || s.stopped || cli_fe_late()) {
        break;
      }
      fmb_lat_release(p);
    }
  } else if (p->sat == NULL) {
    for (s.n = 2u; s.n <= LAT_N && !s.stopped && !cli_fe_late(); s.n++) {
      if (fmb_lat_extend(&s, 1u, 0u, 0u, 1u, 0u)) {
        found = 1;
        break;
      }
    }
    if (!found && !s.stopped && !cli_fe_late()) {
      if (fmb_trace()) {
        fprintf(stderr, "fmb lattice enum %llu visits at %.3f\n", (unsigned long long)s.visits,
                cli_wall_now() - started);
      }
      fmb_lat_prepare(p, &s.goal, LAT_PLAIN_N);
    }
  }
  if (!s.ortho && p->sat != NULL) {
    found = fmb_lat_sat(p, &s);
  }
  if (found) {
    claimed = fmb_binary_claim(&s, text, 2u);
  }
  if (claimed || !cli_fe_late()) {
    fmb_lat_release(p);
  }
  g_cli_fe_deadline = saved;
  if (fmb_trace()) {
    fprintf(stderr, "fmb %s size %u tried %llu verified=%d\n",
            s.ortho ? "ortholattice" : "lattice", s.n, (unsigned long long)s.tried, claimed);
  }
  return claimed;
}
