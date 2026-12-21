// Project a term x to F(x) = x*n(x) and G(x) = n(n(x)), with
// n(x) = x\e. Seek each equation on fresh variables before using
// it as a rewrite. In particular no homomorphism is assumed.

typedef struct {
  u16 x, n, f, g;
} LrFactors;

static LrFactors lr_vector(LoState *u, u16 x, u16 e) {
  u16 n = lo_term(u, LO_LEFT, x, e);
  u16 f = lo_term(u, LO_MUL, x, n);
  u16 g = lo_term(u, LO_LEFT, n, e);
  lo_term(u, LO_RIGHT, e, n);
  lo_term(u, LO_RIGHT, e, x);
  lo_term(u, LO_LEFT, f, e);
  lr_inverse_pair(u, n, g, e);
  return (LrFactors){x, n, f, g};
}

static void lr_lattice_terms(LoState *u, u32 op, LrFactors a, LrFactors b,
                             LrFactors c, u16 f, u16 g, u16 e) {
  LrFactors v[] = {a, b};
  for (u32 j = 0u; j < 2u; j++) {
    LrFactors low = op ? v[j] : c, high = op ? c : v[j];
    lo_term(u, LO_LEFT, high.x, low.x);
    lo_term(u, LO_MUL, low.f, high.g);
  }
  lo_term(u, LO_MUL, f, c.g);
  lo_term(u, LO_MUL, c.f, g);
  if (op) {
    LrFactors high = lr_vector(u, g, e);
    LrFactors low = lr_vector(u, a.g, e);
    lo_term(u, LO_LEFT, g, a.g);
    lo_term(u, LO_MUL, low.f, high.g);
  }
}

static void lr_product_terms(LoState *u, LrFactors a, LrFactors b, LrFactors prod) {
  lo_term(u, LO_MUL, b.n, a.n);
  lo_term(u, LO_MUL, b.x, prod.n);
  lr_exchange(u, b.f, a.n);
}

// For a left residual use x*(x\y) <= y. For a right residual
// use (x/y)*y <= x. Include products of each projected factor so
// the same diagram can compare the two sides in both directions.
static void lr_division_terms(LoState *u, u32 op, LrFactors a, LrFactors b,
                              LrFactors c, u16 f, u16 e) {
  int left = op == LO_LEFT;
  LrFactors l = left ? a : c, r = left ? c : b, bound = left ? b : a;
  LrFactors product = lr_vector(u, lo_term(u, LO_MUL, l.x, r.x), e);
  lo_term(u, LO_LEFT, bound.x, product.x);
  lo_term(u, LO_MUL, product.f, bound.g);
  lo_term(u, LO_MUL, l.f, r.f);
  lr_product_terms(u, l, r, product);

  u16 nf = lo_term(u, LO_LEFT, f, e);
  u16 ff = lo_term(u, LO_MUL, f, nf);
  u16 first = left ? a.f : f, second = left ? f : b.f;
  lr_exchange(u, left ? ff : b.f, l.g);
  lo_term(u, LO_MUL, second, l.g);
  lo_term(u, LO_MUL, l.g, second);
  u16 p = lo_term(u, LO_MUL, first, second);
  u16 g = lo_term(u, LO_MUL, l.g, r.g);
  lo_term(u, LO_MUL, f, c.g);
  lo_term(u, LO_MUL, p, l.g);
  lo_term(u, LO_MUL, p, g);
  lo_term(u, LO_MUL, first, l.g);
  lo_term(u, LO_MUL, second, r.g);
}

static int lr_identity(LoState *s, u16 x, u16 y) {
  return s->why[x][y] && s->why[y][x] ? lo_equal(s, x, y, 0u) : 0;
}

static void lr_map_laws(LoState *s, LoState *u, u16 x, u16 e) {
  u32 k = s->lr.kind;
  u16 y = lo_term(u, LO_VAR, 1u, 0u);
  LrFactors a = lr_vector(u, x, e), b = lr_vector(u, y, e), c;
  u16 f, g, split = 0u;
  if (k == LR_MAP_PAIR) {
    c = lr_vector(u, lo_term(u, LO_MUL, a.f, b.g), e);
    f = a.f;
    g = b.g;
    split = lo_term(u, LO_MUL, a.f, a.g);
  } else {
    u32 op = k < 2u ? k : LO_MUL + (k - LR_MAP_PRODUCT);
    c = lr_vector(u, lo_term(u, op, x, y), e);
    f = lo_term(u, op, a.f, b.f);
    g = lo_term(u, op, a.g, b.g);
    if (op < 2u) {
      lr_lattice_terms(u, op, a, b, c, f, g, e);
    } else if (op == LO_MUL) {
      lr_product_terms(u, a, b, c);
    } else {
      lr_division_terms(u, op, a, b, c, f, e);
    }
  }
  if (u->n > LR_N) {
    return;
  }
  lr_start(u, u->lr.rel);
  lr_close(u, u->lr.rel);
  if (k == LR_MAP_PAIR) {
    s->lr.split = lr_identity(u, split, x);
  }
  s->lr.map[k][0] = lr_identity(u, c.f, f);
  s->lr.map[k][1] = lr_identity(u, c.g, g);
}

typedef struct {
  u16 raw, normal, row;
  u8  kind, pick;
} LrImage;

typedef struct {
  LrImage at[2][LR_N];
  u32 needed[LR_MAP_ATOM];
} LrPlan;

static int lr_pairing(LoState *s, LoTerm t, u32 q) {
  if (t.op != LO_MUL) {
    return -1;
  }
  u16 e = s->lr.unit[0];
  LoTerm k = s->term[t.a], g = s->term[t.b];
  if (k.op != LO_MUL || g.op != LO_LEFT || g.b != e) {
    return -1;
  }
  LoTerm a = s->term[k.b], b = s->term[g.a];
  if (a.op != LO_LEFT || a.a != k.a || a.b != e || b.op != LO_LEFT || b.b != e) {
    return -1;
  }
  return q ? b.a : k.a;
}

// Compute the two candidate forms first. No proof search is needed
// for the maps when the resulting equations still differ.
static u16 lr_image(LoState *s, LrPlan *p, u16 x, u32 q) {
  LrImage *a = &p->at[q][x];
  if (a->raw || s->stop) {
    return a->normal;
  }
  u16 e = s->lr.unit[0], n = lo_term(s, LO_LEFT, x, e);
  a->raw = q ? lo_term(s, LO_LEFT, n, e) : lo_term(s, LO_MUL, x, n);
  LoTerm t = s->term[x];
  int pick = lr_pairing(s, t, q);
  if (pick >= 0) {
    a->kind = LR_MAP_PAIR;
    a->pick = (u8)pick;
    a->normal = lr_image(s, p, a->pick, q);
  } else if (t.op < 2u || (t.op >= LO_MUL && t.op <= LO_RIGHT)) {
    a->kind = (u8)(t.op < 2u ? t.op : LR_MAP_PRODUCT + t.op - LO_MUL);
    u16 l = lr_image(s, p, t.a, q);
    u16 r = lr_image(s, p, t.b, q);
    a->normal = lo_term(s, t.op, l, r);
  } else {
    a->kind = LR_MAP_ATOM;
    a->normal = a->raw;
    return a->raw;
  }
  p->needed[a->kind] |= 1u << q;
  return a->normal;
}

static int lr_normalize(LoState *s, LrPlan *p, u16 x, u32 q) {
  LrImage *a = &p->at[q][x];
  if (a->row || a->kind == LR_MAP_ATOM || s->stop) {
    return a->row;
  }
  int law = s->lr.map[a->kind][q];
  int h;
  if (a->kind == LR_MAP_PAIR) {
    LrImage *v = &p->at[q][a->pick];
    h = lo_step(s, a->raw, v->raw, law, 0, 0);
    int r = lr_normalize(s, p, a->pick, q);
    if (r) {
      h = lo_rw(s, h, r, a->raw, a->normal);
    }
  } else {
    LoTerm t = s->term[x];
    LrImage *l = &p->at[q][t.a], *r = &p->at[q][t.b];
    h = lo_step(s, a->raw, lo_term(s, t.op, l->raw, r->raw), law, 0, 0);
    int first = lr_normalize(s, p, t.a, q);
    int second = lr_normalize(s, p, t.b, q);
    if (first) {
      h = lo_rw(s, h, first, a->raw, lo_term(s, t.op, l->normal, r->raw));
    }
    if (second) {
      h = lo_rw(s, h, second, a->raw, a->normal);
    }
  }
  a->row = (u16)h;
  return h;
}

static int lr_rebuild(LoState *s, LrPlan *p, u16 x) {
  LrImage *f = &p->at[0][x], *g = &p->at[1][x];
  int h = lo_step(s, lo_term(s, LO_MUL, f->raw, g->raw), x, s->lr.split, 0, 0);
  int first = lr_normalize(s, p, x, 0u);
  int second = lr_normalize(s, p, x, 1u);
  if (first) {
    h = lo_rw(s, h, first, lo_term(s, LO_MUL, f->normal, g->raw), x);
  }
  if (second) {
    h = lo_rw(s, h, second, lo_term(s, LO_MUL, f->normal, g->normal), x);
  }
  return h;
}

static int lr_coordinates(LoState *s) {
  LrPlan plan = {0};
  u16 x = s->goal_pair.x, y = s->goal_pair.y;
  for (u32 q = 0u; q < 2u; q++) {
    u16 a = lr_image(s, &plan, x, q);
    u16 b = lr_image(s, &plan, y, q);
    if (a != b || lo_late(s)) {
      return 0;
    }
  }
  for (u32 k = 0u; k < LR_MAP_ATOM; k++) {
    u32 need = plan.needed[k];
    if (!need && k != LR_MAP_PAIR) {
      continue;
    }
    s->lr.kind = k;
    lr_generic(s, lr_map_laws);
    if (lo_late(s) || ((need & 1u) && !s->lr.map[k][0]) ||
        ((need & 2u) && !s->lr.map[k][1])) {
      return 0;
    }
  }
  if (!s->lr.split) {
    return 0;
  }
  int a = lr_rebuild(s, &plan, x);
  int b = lr_rebuild(s, &plan, y);
  s->lr.final = lo_rw(s, b, a, x, y);
  return s->lr.final && !s->stop;
}
