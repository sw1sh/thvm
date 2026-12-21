// A proof-producing cut rule for uniquely complemented lattices. The two
// orderings are tried symmetrically. All consequences, including the cut
// rule itself, have to be derived from the particular input equations.
static int lc_symbol(Term t, u32 lab, u32 arity) {
  return term_tag(t) == TAG_CTR && term_ext(t) == lab && term_ctr_n(t) == arity;
}

// Match both guards of the encoded Horn clause, including the else arms.
static int lc_guard(const LoState *s, Term t, Term x, Term y, u32 f) {
  if (!lc_symbol(t, s->lc.cond, 4u) || term_ctr_at(t, 3u) != y ||
      !lc_symbol(term_ctr_at(t, 1u), s->op[LAT_LOW + f], 0u)) {
    return 0;
  }
  Term b = term_ctr_at(t, 0u);
  return lc_symbol(b, s->op[f], 2u) && term_ctr_at(b, 0u) == x && term_ctr_at(b, 1u) == y;
}

static int lc_basis(LoState *s, FolClause **clauses, int count) {
  LoComplement *c = &s->lc;
  if (!s->nextra || !fmb_lat_ortho(s->op, clauses, count, c->row) || !c->row[0] || !c->row[1]) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    u32 cond = fmb_conditional_axiom(clauses[i]);
    if (cond != UINT32_MAX) {
      c->test = i + 1;
      c->cond = cond;
    }
  }
  if (!c->test) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    FolLit lit = clauses[i]->lits[0];
    Term a = term_ctr_at(lit.atom, 0u), y = term_ctr_at(lit.atom, 1u);
    if (lit.sign || !lc_symbol(a, c->cond, 4u) || term_tag(y) != TAG_FVR) {
      continue;
    }
    Term b = term_ctr_at(a, 2u);
    if (!lc_symbol(b, c->cond, 4u) || !lc_symbol(term_ctr_at(b, 2u), s->op[LAT_COMP], 1u)) {
      continue;
    }
    Term x = term_ctr_at(term_ctr_at(b, 2u), 0u);
    for (u32 f = 0u; f < 2u; f++) {
      if (term_tag(x) == TAG_FVR && x != y && lc_guard(s, a, x, y, f) &&
          lc_guard(s, b, x, y, 1u - f)) {
        c->outer = f;
        c->unique = i + 1;
        return 1;
      }
    }
  }
  return 0;
}

static u16 lc_limit(LoState *s, u32 f) {
  return lo_term(s, s->op[LAT_LOW + f] + 2u, 0u, 0u);
}

static u16 lc_test(LoState *s, u16 a, u16 b, u16 x, u16 y) {
  u16 eq = lo_term(s, LO_PAIR, a, b);
  return lo_term(s, LO_COND, eq, lo_term(s, LO_PAIR, x, y));
}

// To derive c(x) = y, first prove both equations that make y a
// complement. Discharge each guard with one rewrite and its test axiom.
static int lc_derive(LoState *s, LoPair eq, u32 depth) {
  u32 f = s->lc.outer;
  u16 x = s->term[eq.x].a, y = eq.y;
  u16 a = lo_term(s, f, x, y), b = lo_term(s, 1u - f, x, y);
  u16 hi = lc_limit(s, f), lo = lc_limit(s, 1u - f);
  int l = lo_equal(s, a, hi, depth);
  int r = lo_equal(s, b, lo, depth);
  u16 inside = lc_test(s, b, lo, eq.x, y);
  int p = lo_inst(s, s->lc.unique, lc_test(s, a, hi, inside, y), y);
  p = lo_rw(s, p, l, lc_test(s, hi, hi, inside, y), y);
  p = lo_rw(s, p, -s->lc.test, inside, y);
  p = lo_rw(s, p, r, lc_test(s, lo, lo, eq.x, y), y);
  return lo_rw(s, p, -s->lc.test, eq.x, y);
}

static u16 lc_comp(LoState *s, u16 x) {
  u32 before = s->n;
  u16 y = lo_term(s, LO_COMP, x, 0u);
  if (s->n != before) {
    for (u32 f = 0u; f < 2u; f++) {
      u16 xy = lo_term(s, f, x, y);
      lo_fact(s, xy, lc_limit(s, f), s->lc.row[f]);
    }
  }
  return y;
}

static void lc_candidate(LoState *s, u16 x, u16 y) {
  LoComplement *c = &s->lc;
  if (c->count == LO_FACTS) {
    s->stop = 1;
    return;
  }
  lc_comp(s, x);
  lo_term(s, 0u, x, y);
  lo_term(s, 1u, x, y);
  c->pending[c->count++] = (LoPair){x, y};
}

static int lc_close(LoState *s) {
  while (!s->stop && s->n <= LO_GROUND) {
    if (lo_close(s)) {
      return 1;
    }
    u32 before = s->nf;
    for (u32 i = 0u; i < s->lc.count; i++) {
      LoPair p = s->lc.pending[i];
      if (p.x == UINT16_MAX) {
        continue;
      }
      u16 a = lo_term(s, 0u, p.x, p.y), b = lo_term(s, 1u, p.x, p.y);
      u16 l = lc_limit(s, 0u), h = lc_limit(s, 1u);
      if (s->why[a][l] && s->why[l][a] && s->why[b][h] && s->why[h][b]) {
        lo_fact(s, lc_comp(s, p.x), p.y, 0);
        s->lc.pending[i].x = UINT16_MAX;
      }
    }
    if (s->nf == before) {
      break;
    }
  }
  return 0;
}

// Seek the orthomodular decomposition x = t + x * c(t), t = x * y.
// These are free variables. Only an actual derivation can license later
// instances. Try the dual if the first orientation fails.
static int lc_decomposition(LoState *s, u32 f) {
  lo_reset(s);
  s->lc.f = f;
  u16 x = lo_term(s, LO_VAR, 0u, 0u), y = lo_term(s, LO_VAR, 1u, 0u);
  u16 t = lo_term(s, f, x, y);
  u16 cx = lc_comp(s, x), ct = lc_comp(s, t);
  u16 u = lo_term(s, 1u - f, t, lo_term(s, f, x, ct));
  s->goal_pair = (LoPair){x, u};
  lc_candidate(s, cx, x);
  lc_candidate(s, cx, u);

  // The cut, the relative complement and the opposite bound.
  u16 seeds[] = {x, ct, lo_term(s, 1u - f, t, cx)};
  for (u32 j = 0u; j < s->nextra; j++) {
    const FmbEquation *e = &s->extra[j];
    u8 v[ALG_VARS] = {0};
    do {
      u8 args[ALG_VARS] = {0};
      u32 mask = 0u;
      for (u32 i = 0u; i < e->vars; i++) {
        args[i] = (u8)seeds[v[i]];
        mask |= 1u << v[i];
      }
      if (e->vars >= 3u && mask != 7u) {
        continue;
      }
      if (s->n + e->count > LO_GROUND || s->nf == LO_FACTS) {
        break;
      }
      s->tried++;
      LoPair p = lo_apply(s, e, args);
      lo_fact(s, p.x, p.y, s->row[j]);
    } while (fmb_alg_next(v, (1u << e->vars) - 1u, 3u));
  }
  if (!lc_close(s)) {
    return 0;
  }
  s->lc.split = lo_equal(s, x, u, 0u);
  return !s->stop && s->lc.split;
}

// If a + b = 1, the decomposition of b gives a complement of a below b.
// Queue that candidate. An unproved premise never contributes an edge.
static void lc_cut(LoState *s, u16 a, u16 b) {
  u32 f = s->lc.f;
  u16 t = lo_term(s, f, b, a);
  u16 k = lo_term(s, f, b, lc_comp(s, t));
  u16 sum = lo_term(s, 1u - f, t, k);
  lo_fact(s, b, sum, LO_LEMMA + s->lc.split);
  lc_candidate(s, a, k);
  if (s->term[a].op == LO_COMP) {
    lc_candidate(s, a, s->term[a].a);
  }
  lo_term(s, 1u - f, a, b);
}

static u16 lc_neg(LoState *s, u16 t) {
  if (s->term[t].op == LO_COMP) {
    u16 x = s->term[t].a;
    lc_candidate(s, t, x);
    return x;
  }
  return lc_comp(s, t);
}

enum { LC_WIDTH = 32, LC_CALLS = 128 };

// Collect sufficient cuts for a disjunction to cover the top. Flatten
// joins and branch at meets. Negated terms are handled by duality.
static void lc_cover(LoState *s, u16 *v, u32 n) {
  if (s->stop || n >= LC_WIDTH || ++s->lc.calls > LC_CALLS || s->n > LO_GROUND) {
    s->stop = 1;
    return;
  }
  u32 f = s->lc.f;
  u32 i = n;
  for (u32 j = 0u; j < n; j++) {
    LoTerm a = s->term[v[j]];
    int neg = a.op == LO_COMP;
    LoTerm t = neg ? s->term[a.a] : a;
    if (t.op >= 2u) {
      continue;
    }
    i = j;
    if (t.op != (f ^ (u32)neg)) {
      break;
    }
  }
  if (i == n) {
    return;
  }
  u16 t = v[i];
  LoTerm u = s->term[t];
  int neg = u.op == LO_COMP;
  if (neg) {
    u = s->term[u.a];
  }
  u16 a = neg ? lc_neg(s, u.a) : u.a;
  u16 b = neg ? lc_neg(s, u.b) : u.b;
  v[i] = v[n - 1u];
  if (u.op != (f ^ (u32)neg)) {
    if (neg) {
      lc_cut(s, u.a, t);
      lc_cut(s, u.b, t);
    }
    v[n - 1u] = a;
    v[n] = b;
    lc_cover(s, v, n + 1u);
    return;
  }
  u16 rest = n == 1u ? lc_limit(s, f) : v[0];
  for (u32 j = 1u; j + 1u < n; j++) {
    rest = lo_term(s, 1u - f, rest, v[j]);
  }
  u16 branch[LC_WIDTH];
  memcpy(branch, v, n * sizeof(u16));
  branch[n - 1u] = a;
  v[n - 1u] = b;
  lc_cover(s, branch, n);
  lc_cover(s, v, n);
  if (neg) {
    lc_cut(s, a, rest);
    lc_cut(s, b, rest);
  } else {
    lc_cut(s, rest, a);
    lc_cut(s, rest, b);
  }
}

static int lc_ground(LoState *s, Term t, u32 depth, u32 *left) {
  if (term_tag(t) != TAG_CTR || depth > LC_WIDTH || !*left) {
    return -1;
  }
  (*left)--;
  if (!term_ctr_n(t)) {
    return lo_term(s, term_ext(t) + 2u, 0u, 0u);
  }
  if (lc_symbol(t, s->op[LAT_COMP], 1u)) {
    int a = lc_ground(s, term_ctr_at(t, 0u), depth + 1u, left);
    return a < 0 ? -1 : (int)lc_comp(s, (u16)a);
  }
  u32 f = term_ext(t) != s->op[0];
  if (!lc_symbol(t, s->op[f], 2u)) {
    return -1;
  }
  int a = lc_ground(s, term_ctr_at(t, 0u), depth + 1u, left);
  int b = lc_ground(s, term_ctr_at(t, 1u), depth + 1u, left);
  return a < 0 || b < 0 ? -1 : (int)lo_term(s, f, (u16)a, (u16)b);
}

static int lc_decide(LoState *s) {
  if (s->n > LO_GROUND || s->stop) {
    return 0;
  }
  if (lo_close(s)) {
    return 1;
  }
  for (u32 i = 0u; i < 2u; i++) {
    u16 a = i ? s->goal_pair.y : s->goal_pair.x;
    u16 b = i ? s->goal_pair.x : s->goal_pair.y;
    if (s->lc.f ? s->why[b][a] : s->why[a][b]) {
      continue;
    }
    u16 ca = lc_neg(s, a);
    u16 v[LC_WIDTH] = {ca, b};
    lc_cover(s, v, 2u);
    lc_cut(s, ca, b);
  }
  return lc_close(s);
}

static int lc_search(LoState *s, FolClause **clauses, int count) {
  if (!lc_decomposition(s, 0u) && !lc_decomposition(s, 1u)) {
    return 0;
  }
  lo_reset(s);
  s->goal_row = 0;
  for (int i = 0; i < count; i++) {
    FolLit lit = clauses[i]->lits[0];
    u32 left = 128u;
    int a = lc_ground(s, term_ctr_at(lit.atom, 0u), 0u, &left);
    int b = lc_ground(s, term_ctr_at(lit.atom, 1u), 0u, &left);
    if (a < 0 || b < 0) {
      continue;
    }
    if (lit.sign) {
      s->goal_pair = (LoPair){(u16)a, (u16)b};
      s->goal_row = i + 1;
    } else {
      lo_fact(s, (u16)a, (u16)b, i + 1);
    }
  }
  return s->goal_row && lc_decide(s);
}
