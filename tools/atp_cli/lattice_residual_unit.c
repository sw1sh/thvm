// Prove reusable equations on a fresh variable. This diagram has
// no access to the ground hypotheses or the current goal.
static void lr_generic(LoState *s, void (*learn)(LoState *, LoState *, u16, u16)) {
  LoState *u = embedded_calloc(1u, sizeof *u);
  if (!u) {
    return;
  }
  u->lr = s->lr;
  u->lr.rel = embedded_calloc(1u, sizeof *u->lr.rel);
  if (!u->lr.rel) {
    embedded_free(u);
    return;
  }
  u->trace = s->trace;
  u->fp = s->fp;
  u->end = s->end;
  u->steps = s->steps;
  u->printed = s->printed;
  memcpy(u->op, s->op, sizeof u->op);
  memcpy(u->law, s->law, sizeof u->law);
  memcpy(u->abs_order, s->abs_order, sizeof u->abs_order);
  u16 e = lo_term(u, s->term[s->lr.unit[0]].op, 0u, 0u);
  u16 x = lo_term(u, LO_VAR, 0u, 0u);
  u->lr.unit[0] = u->lr.unit[1] = e;
  u->goal_pair = (LoPair){LO_GROUND - 1u, LO_GROUND - 1u};

  learn(s, u, x, e);
  s->steps = u->steps;
  s->printed = u->printed;
  s->stop |= u->stop;
  embedded_free(u->lr.rel);
  embedded_free(u);
}

static void lr_diagonal(LoState *s, LoState *u, u16 x, u16 e) {
  // If w*x <= x, then w*(x*(x\e)) <= x*(x\e) <= e.
  // Provide both sides of the cut and let the order search prove
  // the two diagonal identities and equality of the residuals at e.
  u16 l = lo_term(u, LO_LEFT, x, e);
  u16 r = lo_term(u, LO_RIGHT, e, x);
  u16 diag[2] = {lo_term(u, LO_LEFT, x, x), lo_term(u, LO_RIGHT, x, x)};
  u16 a = lo_term(u, LO_MUL, x, l);
  u16 b = lo_term(u, LO_MUL, r, x);
  lo_term(u, LO_LEFT, e, a);
  lo_term(u, LO_RIGHT, b, e);
  lo_term(u, LO_MUL, l, x);
  lo_term(u, LO_MUL, x, r);
  lr_start(u, u->lr.rel);
  lr_close(u, u->lr.rel);
  for (u32 q = 0u; q < 2u; q++) {
    if (u->why[diag[q]][e] && u->why[e][diag[q]]) {
      s->lr.stable[q] = lo_equal(u, diag[q], e, 0u);
    }
  }
  if (u->why[l][r] && u->why[r][l]) {
    s->lr.turn = lo_equal(u, l, r, 0u);
  }
}

// Seek both inverses of x\e. Close the diagram on x, x\e and
// their joins with the unit. The cuts at b <= a*b and b <= b*a
// can use either projection, one for each order of the factors.
static void lr_inverses(LoState *s, LoState *u, u16 x, u16 e) {
  u16 l = lo_term(u, LO_LEFT, x, e);
  u16 n = lo_term(u, LO_LEFT, l, e);
  lo_term(u, LO_RIGHT, e, l);
  u16 products[] = {lo_term(u, LO_MUL, l, n), lo_term(u, LO_MUL, n, l)};
  u16 above[] = {lo_term(u, 1u, x, e), lo_term(u, 1u, l, e)};
  for (u32 j = 0u; j < 2u; j++) {
    u16 a = above[j], b = lo_term(u, LO_LEFT, a, e);
    u16 h = lo_term(u, LO_MUL, b, a), k = lo_term(u, LO_MUL, a, b);
    lo_term(u, LO_RIGHT, b, k);
    lo_term(u, LO_LEFT, h, b);
    lo_term(u, LO_RIGHT, b, b);
    lo_term(u, LO_LEFT, b, b);
  }
  lo_term(u, LO_MUL, l, above[0]);
  lo_term(u, LO_MUL, above[0], l);
  lo_term(u, LO_LEFT, l, above[1]);
  lo_term(u, LO_RIGHT, above[1], l);
  lr_start(u, u->lr.rel);
  lr_close(u, u->lr.rel);
  for (u32 q = 0u; q < 2u; q++) {
    u16 p = products[q];
    if (u->why[p][e] && u->why[e][p]) {
      s->lr.inverse[q] = lo_equal(u, p, e, 0u);
    }
  }
}

static void lr_inverse_pair(LoState *s, u16 i, u16 n, u16 e) {
  for (u32 q = 0u; q < 2u; q++) {
    if (s->lr.inverse[q] && s->nf < LO_FACTS) {
      u16 p = lo_term(s, LO_MUL, q ? n : i, q ? i : n);
      if (!s->why[p][e] || !s->why[e][p]) {
        lo_fact(s, p, e, LO_LEMMA + s->lr.inverse[q]);
      }
    }
  }
}

static void lr_cancel(LoState *s, LrDiagram *d, u32 end) {
  u16 e = s->lr.unit[0];
  for (u16 i = 0u; i < end && s->n + 3u <= LR_N; i++) {
    LoTerm t = s->term[i];
    if (t.op != LO_LEFT || t.b != e || t.a == e) {
      continue;
    }
    u16 n = lo_term(s, LO_LEFT, i, e);
    lr_inverse_pair(s, i, n, e);
  }
  lr_start(s, d);
}

// Pair first factors x*n(x) and second factors n(n(y)) across
// the input. Concentrate on arguments of unit residuals and leaves
// that do not themselves depend on the unit.
static void lr_factors(LoState *s, LrDiagram *d, u32 end) {
  enum { WIDTH = 4 };
  u16 e = s->lr.unit[0];
  u64 free_terms = 0u, leaves = 0u, args = 0u;
  for (u16 i = 0u; i < end; i++) {
    LoTerm t = s->term[i];
    if (i == e) {
      continue;
    }
    if (t.op >= 2u && t.op < LO_COMP) {
      leaves |= 1ull << i;
    } else {
      if (t.op == LO_LEFT && t.b == e) {
        args |= 1ull << t.a;
      }
      if (!(free_terms & (1ull << t.a)) || !(free_terms & (1ull << t.b))) {
        continue;
      }
    }
    free_terms |= 1ull << i;
  }
  u16 a[WIDTH], first[WIDTH], second[WIDTH];
  u32 n = 0u;
  u64 core = args & free_terms;
  for (u32 j = 0u; j < 2u; j++) {
    u64 use = j ? leaves & ~core : core;
    for (; use && n < WIDTH && s->n + 6u <= LR_N; use &= use - 1u) {
      u16 x = __builtin_ctzll(use);
      u16 l = lo_term(s, LO_LEFT, x, e);
      u16 g = lo_term(s, LO_LEFT, l, e);
      a[n] = x;
      first[n] = lo_term(s, LO_MUL, x, l);
      second[n++] = g;
      lo_term(s, LO_RIGHT, e, l);
      lr_inverse_pair(s, l, g, e);
    }
  }
  for (u32 i = 0u; i < n; i++) {
    for (u32 j = 0u; j < n && s->n + 2u <= LR_N; j++) {
      if (i != j && (s->why[a[i]][a[j]] || s->term[a[j]].op == 1u)) {
        lo_term(s, LO_LEFT, a[j], a[i]);
        lo_term(s, LO_RIGHT, a[i], a[j]);
      }
    }
  }
  for (u32 i = 0u; i < n; i++) {
    for (u32 j = 0u; j < n && s->n < LR_N; j++) {
      if (i != j) {
        lo_term(s, LO_MUL, first[i], second[j]);
      }
    }
  }
  lr_start(s, d);
}

// Test whether x*n(x) commutes with n(y), where n(t) = t\e.
// Compare both multiplication orders at the two upper bounds
// y + e and n(y) + e before passing to the residual itself.
static void lr_commute(LoState *s, LoState *u, u16 x, u16 e) {
  u16 y = lo_term(u, LO_VAR, 1u, 0u);
  u16 k = lo_term(u, LO_MUL, x, lo_term(u, LO_LEFT, x, e));
  lo_term(u, LO_LEFT, k, e);
  u16 w = lo_term(u, LO_LEFT, y, e);
  u16 above[2] = {lo_term(u, 1u, y, e), lo_term(u, 1u, w, e)};
  for (u32 j = 0u; j < 2u; j++) {
    u16 t = above[j], v = lo_term(u, LO_LEFT, t, e);
    u16 g = lo_term(u, LO_LEFT, v, e);
    lr_inverse_pair(u, v, g, e);
    lo_term(u, LO_RIGHT, e, v);
    u16 h = lo_term(u, 1u, k, v);
    lo_term(u, LO_LEFT, h, v);
    u16 l = lo_term(u, LO_MUL, k, t);
    u16 r = lo_term(u, LO_MUL, t, k);
    lo_term(u, LO_LEFT, l, r);
    lo_term(u, LO_RIGHT, l, r);
    lo_term(u, LO_LEFT, r, l);
    lo_term(u, LO_RIGHT, r, l);
    lo_term(u, LO_MUL, v, k);
    lo_term(u, LO_MUL, k, v);
  }
  lo_term(u, LO_LEFT, w, above[1]);
  lo_term(u, LO_MUL, w, above[0]);
  lo_term(u, LO_RIGHT, above[1], w);
  lo_term(u, LO_MUL, above[0], w);
  u16 wk = lo_term(u, LO_MUL, w, k);
  u16 kw = lo_term(u, LO_MUL, k, w);
  lr_start(u, u->lr.rel);
  lr_close(u, u->lr.rel);
  if (u->why[wk][kw] && u->why[kw][wk]) {
    s->lr.exchange = lo_equal(u, kw, wk, 0u);
  }
}

static void lr_exchange(LoState *s, u16 a, u16 b) {
  if (s->n + 2u <= LR_N && s->nf < LO_FACTS && s->lr.exchange) {
    u16 l = lo_term(s, LO_MUL, a, b);
    u16 r = lo_term(s, LO_MUL, b, a);
    lo_fact(s, l, r, LO_LEMMA + s->lr.exchange);
  }
}

static void lr_cross(LoState *s, LrDiagram *d, u32 end) {
  u16 e = s->lr.unit[0];
  for (u16 i = 0u; i < end; i++) {
    LoTerm t = s->term[i];
    if (t.op != LO_MUL) {
      continue;
    }
    for (u32 q = 0u; q < 2u; q++) {
      u16 a = q ? t.b : t.a, b = q ? t.a : t.b;
      LoTerm k = s->term[a], w = s->term[b];
      if (k.op == LO_MUL && w.op == LO_LEFT && w.b == e) {
        LoTerm l = s->term[k.b];
        if (l.op == LO_LEFT && l.a == k.a && l.b == e) {
          lr_exchange(s, a, b);
        }
      }
    }
  }
  // For a left residual the factor of its upper argument may
  // have to move across the other factor before associating.
  for (u16 i = 0u; i < end && s->n + 6u <= LR_N; i++) {
    LoTerm t = s->term[i];
    if (t.op != LO_LEFT || t.b == e) {
      continue;
    }
    u16 n = lo_term(s, LO_LEFT, t.b, e);
    u16 k = lo_term(s, LO_MUL, t.b, n);
    u16 g = lo_term(s, LO_LEFT, n, e);
    u16 l = lo_term(s, LO_LEFT, i, e);
    u16 w = lo_term(s, LO_LEFT, l, e);
    lo_term(s, LO_RIGHT, e, i);
    lr_exchange(s, k, g);
    lr_exchange(s, k, w);
  }
  lr_start(s, d);
}

static void lr_reuse(LoState *s, LrDiagram *d) {
  u16 e = s->lr.unit[0];
  for (u16 i = 0u; i < s->n; i++) {
    for (u32 q = 0u; q < 2u; q++) {
      if (s->lr.stable[q]) {
        u64 ws = (q ? d->first[i][i] : d->second[i][i]) & ~s->down[e][0];
        for (; ws; ws &= ws - 1u) {
          lo_add(s, __builtin_ctzll(ws), e, LO_LR_STABLE + q * LR_N + i);
        }
      }
    }
    if (s->lr.turn) {
      u64 xs = d->first[i][e] & ~d->second[i][e];
      for (; xs; xs &= xs - 1u) {
        lr_add(d, i, __builtin_ctzll(xs), e, LR_TURN);
      }
    }
  }
}
