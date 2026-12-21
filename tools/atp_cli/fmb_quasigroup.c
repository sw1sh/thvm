// Finite quasigroups. Recover both divisions from the Latin square and
// interpret the other laws in the recorded order of their arguments.
enum { Q_MUL, Q_LEFT, Q_RIGHT, Q_UNIT, Q_ROOT, Q_OPS };

typedef struct {
  u32 a, b;
  int found;
} FmbDivision;

typedef struct {
  FmbEquation ax[ALG_EQNS], goal;
  u32         op[Q_OPS], mask, nax, n;
  u8          table[3][FMB_MAX_N][FMB_MAX_N], root[FMB_MAX_N], witness[ALG_VARS];
  u64         visits, tried;
  int         stopped;
} FmbQuasi;

fn int fmb_q_has(const FmbQuasi *s, u32 k) {
  return (s->mask >> k) & 1u;
}

static int fmb_q_symbol(FmbQuasi *s, u32 k, u32 lab) {
  if (fmb_q_has(s, k)) {
    return s->op[k] == lab;
  }
  s->op[k] = lab;
  s->mask |= 1u << k;
  return 1;
}

// f(x,g(x,y)) = y and f(g(y,x),x) = y. The two orientations of a
// cancellation law give the same unordered pair of operation labels.
static int fmb_q_law(FmbQuasi *s, FmbDivision *div, Term t, Term y) {
  if (term_tag(y) != TAG_FVR || term_tag(t) != TAG_CTR) {
    return 1;
  }
  if (term_ctr_n(t) == 1u) {
    Term u = term_ctr_at(t, 0u);
    if (term_tag(u) == TAG_CTR && term_ctr_n(u) == 2u &&
        term_ctr_at(u, 0u) == y && term_ctr_at(u, 1u) == y) {
      return fmb_q_symbol(s, Q_MUL, term_ext(u)) && fmb_q_symbol(s, Q_ROOT, term_ext(t));
    }
    return 1;
  }
  if (term_ctr_n(t) != 2u) {
    return 1;
  }
  for (u32 j = 0; j < 2u; j++) {
    Term x = term_ctr_at(t, j);
    Term u = term_ctr_at(t, 1u - j);
    if (x == y && term_tag(u) == TAG_CTR && term_ctr_n(u) == 0u) {
      return fmb_q_symbol(s, Q_MUL, term_ext(t)) && fmb_q_symbol(s, Q_UNIT, term_ext(u));
    }
    if (term_tag(x) != TAG_FVR || x == y || term_tag(u) != TAG_CTR ||
        term_ctr_n(u) != 2u || term_ctr_at(u, j) != x || term_ctr_at(u, 1u - j) != y) {
      continue;
    }
    u32 a = term_ext(t), b = term_ext(u);
    // An involution identifies the product but does not displace
    // a separate name for the same division.
    if (a == b) {
      return fmb_q_symbol(s, Q_MUL, a);
    }
    if (div[j].found && !(div[j].a == a && div[j].b == b) &&
                        !(div[j].a == b && div[j].b == a)) {
      return 0;
    }
    div[j] = (FmbDivision){a, b, 1};
  }
  return 1;
}

static int fmb_q_term(const FmbQuasi *s, FmbEquation *e, Term t, int ground, u32 depth) {
  if (depth > ALG_OPS) {
    return -1;
  }
  if (term_tag(t) != TAG_CTR) {
    return !ground && term_tag(t) == TAG_FVR ? fmb_alg_slot(e, t) : -1;
  }
  u32 lab = term_ext(t);
  switch (term_ctr_n(t)) {
    case 0:
      if (fmb_q_has(s, Q_UNIT) && lab == s->op[Q_UNIT]) {
        return fmb_alg_node(e, Q_UNIT, 0, 0);
      }
      return ground ? fmb_alg_slot(e, t) : -1;
    case 1: {
      if (!fmb_q_has(s, Q_ROOT) || lab != s->op[Q_ROOT]) {
        return -1;
      }
      int a = fmb_q_term(s, e, term_ctr_at(t, 0u), ground, depth + 1u);
      return fmb_alg_node(e, Q_ROOT, a, a);
    }
    case 2:
      for (u8 k = Q_MUL; k <= Q_RIGHT; k++) {
        if (fmb_q_has(s, k) && lab == s->op[k]) {
          int a = fmb_q_term(s, e, term_ctr_at(t, 0u), ground, depth + 1u);
          int b = fmb_q_term(s, e, term_ctr_at(t, 1u), ground, depth + 1u);
          return fmb_alg_node(e, k, a, b);
        }
      }
      return -1;
    default:
      return -1;
  }
}

static int fmb_q_compile(FmbQuasi *s, FolClause **cls, int count) {
  if (count < 3 || count > ALG_EQNS + 1 || fmb_input_refused()) {
    return 0;
  }
  FmbDivision div[2] = {0};
  int negative = 0;
  for (int i = 0; i < count; i++) {
    if (cls[i] == NULL || cls[i]->n_lits != 1u || !fol_atom_is_eq(cls[i]->lits[0].atom)) {
      return 0;
    }
    FolLit lit = cls[i]->lits[0];
    if (lit.sign) {
      negative++;
    } else {
      Term a = term_ctr_at(lit.atom, 0u), b = term_ctr_at(lit.atom, 1u);
      if (!fmb_q_law(s, div, a, b) || !fmb_q_law(s, div, b, a)) {
        return 0;
      }
    }
  }
  if (negative != 1 || (!div[0].found && !div[1].found)) {
    return 0;
  }
  if (!fmb_q_has(s, Q_MUL)) {
    if (!div[0].found || !div[1].found) {
      return 0;
    }
    u32 a = div[0].a;
    fmb_q_symbol(s, Q_MUL, a == div[1].a || a == div[1].b ? a : div[0].b);
  }
  for (u32 j = 0; j < 2u; j++) {
    if (!div[j].found) {
      continue;
    }
    u32 mul = s->op[Q_MUL];
    if (div[j].a != mul && div[j].b != mul) {
      return 0;
    }
    u32 other = div[j].a == mul ? div[j].b : div[j].a;
    if (other != mul && !(j && fmb_q_has(s, Q_LEFT) && other == s->op[Q_LEFT])) {
      fmb_q_symbol(s, Q_LEFT + j, other);
    }
  }
  if (!fmb_q_has(s, Q_LEFT) && !fmb_q_has(s, Q_RIGHT)) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    FolLit lit = cls[i]->lits[0];
    FmbEquation *e = lit.sign ? &s->goal : &s->ax[s->nax++];
    int a = fmb_q_term(s, e, term_ctr_at(lit.atom, 0u), lit.sign, 0u);
    int b = fmb_q_term(s, e, term_ctr_at(lit.atom, 1u), lit.sign, 0u);
    if (a < 0 || b < 0) {
      return 0;
    }
    e->lhs = (u8)a;
    e->rhs = (u8)b;
  }
  return s->goal.lhs != s->goal.rhs;
}

static int fmb_q_divisions(FmbQuasi *s) {
  u64 cols[FMB_MAX_N] = {0}, squares = 0u;
  for (u32 x = 0; x < s->n; x++) {
    u64 row = 0u;
    for (u32 y = 0; y < s->n; y++) {
      u8 z = s->table[Q_MUL][x][y];
      if (z >= s->n || ((row | cols[y]) & (1ull << z))) {
        return 0;
      }
      row |= 1ull << z;
      cols[y] |= 1ull << z;
      s->table[Q_LEFT][x][z] = (u8)y;
      s->table[Q_RIGHT][z][y] = (u8)x;
      if (x == y && fmb_q_has(s, Q_ROOT)) {
        if (squares & (1ull << z)) {
          return 0;
        }
        squares |= 1ull << z;
        s->root[z] = (u8)x;
      }
    }
  }
  return 1;
}

static int fmb_q_diff(FmbQuasi *s, const FmbEquation *e, u8 *v) {
  memset(v, 0, ALG_VARS);
  do {
    if ((++s->visits & 4095u) == 0u && cli_fe_late()) {
      s->stopped = 1;
      return 0;
    }
    for (u32 i = 0; i < e->count; i++) {
      FmbAlgNode t = e->node[i];
      switch (t.op) {
        case Q_UNIT:
          v[ALG_VARS + i] = 0u;
          break;
        case Q_ROOT:
          v[ALG_VARS + i] = s->root[v[t.a]];
          break;
        default:
          v[ALG_VARS + i] = s->table[t.op][v[t.a]][v[t.b]];
          break;
      }
    }
    if (v[e->lhs] != v[e->rhs]) {
      return 1;
    }
  } while (fmb_alg_next(v, (1u << e->vars) - 1u, s->n));
  return 0;
}

static int fmb_q_candidate(FmbQuasi *s, u32 n) {
  s->n = n;
  s->tried++;
  if (!fmb_q_divisions(s)) {
    return 0;
  }
  u8 v[ALG_VARS + ALG_OPS] = {0};
  for (u32 i = 0; i < s->nax; i++) {
    if (fmb_q_diff(s, &s->ax[i], v) || s->stopped) {
      return 0;
    }
  }
  if (!fmb_q_diff(s, &s->goal, v)) {
    return 0;
  }
  memcpy(s->witness, v, ALG_VARS);
  return 1;
}

static int fmb_q_claim(const FmbQuasi *s, const char *text) {
  fmb_alg_begin();
  int ok = 1;
  for (u32 k = Q_MUL; k <= Q_RIGHT && ok; k++) {
    if (fmb_q_has(s, k)) {
      ok = fmb_alg_put(s->op[k], 2u, (const u8 *)s->table[k], FMB_MAX_N, s->n);
    }
  }
  if (ok && fmb_q_has(s, Q_UNIT)) {
    u8 unit = 0u;
    ok = fmb_alg_put(s->op[Q_UNIT], 0u, &unit, 0u, s->n);
  }
  if (ok && fmb_q_has(s, Q_ROOT)) {
    ok = fmb_alg_put(s->op[Q_ROOT], 1u, s->root, 0u, s->n);
  }
  for (u32 i = 0; i < s->goal.vars && ok; i++) {
    ok = fmb_alg_put(s->goal.label[i], 0u, s->witness + i, 0u, s->n);
  }
  return fmb_alg_finish(text, s->n, ok);
}

// A cyclic group of order k acts on Z/m by multiplication by r. The
// resulting group gives both an involutive core x y^-1 x and the two
// halves of a Chein loop. No division entries need to be guessed.
static int fmb_q_groups(FmbQuasi *s) {
  u8 g[FMB_MAX_N][FMB_MAX_N], inv[FMB_MAX_N];
  u8 (*t)[FMB_MAX_N] = s->table[Q_MUL];
  int loop = fmb_q_has(s, Q_UNIT);
  u32 bound = FMB_MAX_N / 2u;
  for (u32 n = 4u; n <= bound && !s->stopped; n++) {
    if ((!loop && n % 2u == 0u) || (loop && fmb_q_has(s, Q_ROOT))) {
      continue;
    }
    for (u32 m = 3u; m < n; m++) {
      if (n % m) {
        continue;
      }
      u32 k = n / m;
      for (u32 r = 2u; r < m && !s->stopped; r++) {
        u32 power[FMB_MAX_N] = {1u};
        for (u32 j = 1u; j <= k; j++) {
          power[j] = (power[j - 1u] * r) % m;
        }
        if (power[k] != 1u) {
          continue;
        }
        for (u32 x = 0; x < n; x++) {
          for (u32 y = 0; y < n; y++) {
            u32 lo = (x + power[x / m] * y) % m;
            u32 hi = (x / m + y / m) % k;
            g[x][y] = (u8)(lo + hi * m);
            if (!g[x][y]) {
              inv[x] = (u8)y;
            }
          }
        }
        for (u32 x = 0; x < n; x++) {
          for (u32 y = 0; y < n; y++) {
            if (loop) {
              t[x][y]         = g[x][y];
              t[x][y + n]     = (u8)(g[y][x] + n);
              t[x + n][y]     = (u8)(g[x][inv[y]] + n);
              t[x + n][y + n] = g[inv[y]][x];
            } else {
              t[x][y] = g[g[x][inv[y]]][x];
            }
          }
        }
        if (fmb_q_candidate(s, loop ? 2u * n : n)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

#include "fmb_extension.c"

static int fmb_quasigroup(FolClause **cls, int count, const char *text, double end,
                          double check_end) {
  FmbQuasi s = {0};
  if (!fmb_q_compile(&s, cls, count)) {
    return -1;
  }
  double saved = g_cli_fe_deadline;
  g_cli_fe_deadline = end;
  int claimed = 0;
  if (!cli_fe_late() && (fmb_q_groups(&s) || fmb_extension(&s))) {
    g_cli_fe_deadline = check_end;
    claimed = fmb_q_claim(&s, text);
  }
  g_cli_fe_deadline = saved;
  if (fmb_trace()) {
    fprintf(stderr, "fmb quasigroup size %u tried %llu verified=%d\n", s.n,
            (unsigned long long)s.tried, claimed);
  }
  return claimed;
}
