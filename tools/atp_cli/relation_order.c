// Relation algebras presented by equations for union, complement,
// composition and converse. Recognize shapes before opening a proof.
enum {
  RA_COMM, RA_ASSOC, RA_PART, RA_MEET, RA_MASSOC, RA_UNIT, RA_DIST,
  RA_REV, RA_ADD, RA_MUL, RA_CYCLE, RA_TOP, RA_ZERO, RA_INPUT,
  RA_E = RA_INPUT, RA_LUNIT, RA_NID, RA_NTOP, RA_ID, RA_IDEM, RA_DN,
  RA_MAX, RA_RDIST, RA_NJOIN, RA_NMEET, RA_SPLIT, RA_AJOIN, RA_AMEET,
  RA_MCOMM, RA_MIDEM, RA_MEET_ASSOC, RA_RTOP, RA_RZERO,
  RA_RMEET, RA_RNEG, RA_RCYCLE, RA_PZERO, RA_ZEROP,
  RA_CUT, RA_MODL, RA_MODR, RA_DED, RA_REGULAR, RA_LAWS
};

typedef struct {
  u32 meet, join, neg, product, converse, unit, top, zero;
} RaSignature;

typedef struct RaState {
  LoState *s;
  LoTerm schema[LO_TERMS];
  u32 unit;
  EdState ed;
  LoTrace trace;
  EdRule law[RA_LAWS];
  u16 x, y, z, one, top, zero, mark;
} RaState;

static int ra_signature(FolClause **clauses, int n, RaSignature *r) {
  if (!g_prov_on || !g_prov_cnf || g_prov_ncnf != n || n <= RA_INPUT || n > ALG_EQNS + 1) {
    return 0;
  }
  int goal = 0, meet = 0, unit = 0;
  for (int i = 0; i < n; i++) {
    FolClause *c = clauses[i];
    if (c->n_lits != 1u || !fol_atom_is_eq(c->lits[0].atom)) {
      return 0;
    }
    FolLit lit = c->lits[0];
    if (lit.sign) {
      goal++;
      continue;
    }
    for (u32 j = 0u; j < 2u; j++) {
      Term a = term_ctr_at(lit.atom, j), b = term_ctr_at(lit.atom, 1u - j);
      if (!det_arity(a, 2u) || term_tag(term_ctr_at(a, 0u)) != TAG_FVR) {
        continue;
      }
      if (b == term_ctr_at(a, 0u) && det_arity(term_ctr_at(a, 1u), 0u)) {
        r->product = term_ext(a);
        r->unit = term_ext(term_ctr_at(a, 1u));
        unit = 1;
      }
      if (det_arity(b, 1u) && det_arity(term_ctr_at(b, 0u), 2u)) {
        Term inner = term_ctr_at(b, 0u);
        if (det_arity(term_ctr_at(inner, 0u), 1u) && det_arity(term_ctr_at(inner, 1u), 1u)) {
          r->meet = term_ext(a);
          r->neg = term_ext(b);
          r->join = term_ext(inner);
          meet = 1;
        }
      }
    }
  }
  if (!unit || !meet || goal != 1 || r->meet == r->join ||
      r->product == r->join || r->product == r->meet) {
    return 0;
  }
  int rev = 0, top = 0, zero = 0;
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    if (lit.sign) {
      continue;
    }
    for (u32 j = 0u; j < 2u; j++) {
      Term a = term_ctr_at(lit.atom, j), b = term_ctr_at(lit.atom, 1u - j);
      if (det_arity(a, 1u) && term_ext(a) != r->neg && det_arity(term_ctr_at(a, 0u), 1u) &&
          term_ext(a) == term_ext(term_ctr_at(a, 0u)) && term_tag(b) == TAG_FVR) {
        r->converse = term_ext(a);
        rev = 1;
      }
      if (det_arity(a, 0u) && det_arity(b, 2u) && term_tag(term_ctr_at(b, 0u)) == TAG_FVR) {
        if (term_ext(b) == r->join) {
          r->top = term_ext(a);
          top = 1;
        } else if (term_ext(b) == r->meet) {
          r->zero = term_ext(a);
          zero = 1;
        }
      }
    }
  }
  return rev && top && zero;
}

static u16 ra_j(LoState *s, u16 x, u16 y) {
  return lo_term(s, 1u, x, y);
}

static u16 ra_m(LoState *s, u16 x, u16 y) {
  return lo_term(s, 0u, x, y);
}

static u16 ra_p(LoState *s, u16 x, u16 y) {
  return lo_term(s, LO_MUL, x, y);
}

static u16 ra_t(LoState *s, u16 x) {
  return lo_term(s, LO_CONVERSE, x, 0u);
}

static u16 ra_n(LoState *s, u16 x) {
  return lo_term(s, LO_COMP, x, 0u);
}

static void ra_schemas(RaState *r, RaSignature sig) {
  LoState *s = r->s;
  s->op[0] = sig.meet;
  s->op[1] = sig.join;
  s->op[LAT_COMP] = sig.neg;
  s->op[LAT_LOW] = sig.zero;
  s->op[LAT_HIGH] = sig.top;
  s->lr.label[0] = sig.product;
  s->converse = sig.converse;
  u16 x = r->x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = r->y = lo_term(s, LO_VAR, 1u, 0u);
  u16 z = r->z = lo_term(s, LO_VAR, 2u, 0u);
  u16 e = r->one = lo_term(s, sig.unit + 2u, 0u, 0u);
  u16 t = r->top = lo_term(s, sig.top + 2u, 0u, 0u);
  u16 o = r->zero = lo_term(s, sig.zero + 2u, 0u, 0u);
  u16 nx = ra_n(s, x), ny = ra_n(s, y), tx = ra_t(s, x), ty = ra_t(s, y);
  u16 xy = ra_j(s, x, y), yz = ra_j(s, y, z);
  u16 meet = ra_n(s, ra_j(s, nx, ny));
  u16 prod = ra_p(s, x, y);
  EdRule *v = r->law;
  v[RA_COMM] = (EdRule){.a = xy, .b = ra_j(s, y, x)};
  v[RA_ASSOC] = (EdRule){.a = ra_j(s, x, yz), .b = ra_j(s, xy, z)};
  v[RA_PART] = (EdRule){.a = x, .b = ra_j(s, meet, ra_n(s, ra_j(s, nx, y)))};
  v[RA_MEET] = (EdRule){.a = ra_m(s, x, y), .b = meet};
  v[RA_MASSOC] = (EdRule){.a = ra_p(s, x, ra_p(s, y, z)), .b = ra_p(s, prod, z)};
  v[RA_UNIT] = (EdRule){.a = ra_p(s, x, e), .b = x};
  v[RA_DIST] = (EdRule){.a = ra_p(s, xy, z), .b = ra_j(s, ra_p(s, x, z), ra_p(s, y, z))};
  v[RA_REV] = (EdRule){.a = ra_t(s, tx), .b = x};
  v[RA_ADD] = (EdRule){.a = ra_t(s, xy), .b = ra_j(s, tx, ty)};
  v[RA_MUL] = (EdRule){.a = ra_t(s, prod), .b = ra_p(s, ty, tx)};
  v[RA_CYCLE] = (EdRule){.a = ra_j(s, ra_p(s, tx, ra_n(s, prod)), ny), .b = ny};
  v[RA_TOP] = (EdRule){.a = t, .b = ra_j(s, x, nx)};
  v[RA_ZERO] = (EdRule){.a = o, .b = ra_m(s, x, nx)};
  v[RA_E] = (EdRule){.a = ra_t(s, e), .b = e};
  v[RA_LUNIT] = (EdRule){.a = ra_p(s, e, x), .b = x};
  v[RA_NID] = (EdRule){.a = ra_j(s, nx, nx), .b = nx};
  v[RA_NTOP] = (EdRule){.a = ra_n(s, t), .b = o};
  v[RA_ID] = (EdRule){.a = ra_j(s, x, o), .b = x};
  v[RA_IDEM] = (EdRule){.a = ra_j(s, x, x), .b = x};
  v[RA_DN] = (EdRule){.a = ra_n(s, nx), .b = x};
  v[RA_MAX] = (EdRule){.a = ra_j(s, x, t), .b = t};
  v[RA_RDIST] = (EdRule){.a = ra_p(s, x, yz), .b = ra_j(s, prod, ra_p(s, x, z))};
  u16 m = ra_m(s, x, y);
  v[RA_NJOIN] = (EdRule){.a = ra_n(s, xy), .b = ra_m(s, nx, ny)};
  v[RA_NMEET] = (EdRule){.a = ra_n(s, m), .b = ra_j(s, nx, ny)};
  v[RA_SPLIT] = (EdRule){.a = ra_j(s, m, ra_m(s, x, ny)), .b = x};
  v[RA_AJOIN] = (EdRule){.a = ra_j(s, x, m), .b = x};
  v[RA_AMEET] = (EdRule){.a = ra_m(s, x, xy), .b = x};
  v[RA_MCOMM] = (EdRule){.a = m, .b = ra_m(s, y, x)};
  v[RA_MIDEM] = (EdRule){.a = ra_m(s, x, x), .b = x};
  v[RA_MEET_ASSOC] = (EdRule){.a = ra_m(s, m, z), .b = ra_m(s, x, ra_m(s, y, z))};
  v[RA_RTOP] = (EdRule){.a = ra_t(s, t), .b = t};
  v[RA_RZERO] = (EdRule){.a = ra_t(s, o), .b = o};
  v[RA_RMEET] = (EdRule){.a = ra_t(s, m), .b = ra_m(s, tx, ty)};
  v[RA_RNEG] = (EdRule){.a = ra_t(s, nx), .b = ra_n(s, tx)};
  v[RA_RCYCLE] = (EdRule){.a = ra_j(s, ra_p(s, ra_n(s, prod), ty), nx), .b = nx};
  v[RA_PZERO] = (EdRule){.a = ra_p(s, x, o), .b = o};
  v[RA_ZEROP] = (EdRule){.a = ra_p(s, o, x), .b = o};
  u16 diff = ra_m(s, xy, ny);
  v[RA_CUT] = (EdRule){.a = ra_j(s, diff, x), .b = x};
  u16 lhs = ra_m(s, prod, z);
  u16 l = ra_m(s, x, ra_p(s, z, ty));
  u16 h = ra_m(s, y, ra_p(s, tx, z));
  u16 ml = ra_p(s, x, h), mr = ra_p(s, l, y), dd = ra_p(s, l, h);
  u16 reg = ra_p(s, ra_p(s, x, tx), x);
  v[RA_MODL] = (EdRule){.a = ra_j(s, lhs, ml), .b = ml};
  v[RA_MODR] = (EdRule){.a = ra_j(s, lhs, mr), .b = mr};
  v[RA_DED] = (EdRule){.a = ra_j(s, lhs, dd), .b = dd};
  v[RA_REGULAR] = (EdRule){.a = ra_j(s, x, reg), .b = reg};
  r->unit = sig.unit;
  r->mark = s->n;
  memcpy(r->schema, s->term, s->n * sizeof *s->term);
}

static u32 ra_label(const LoState *s, u32 op) {
  switch (op) {
    case 0u: case 1u: return s->op[op];
    case LO_MUL: return s->lr.label[0];
    case LO_COMP: return s->op[LAT_COMP];
    case LO_CONVERSE: return s->converse;
    default: return op - 2u;
  }
}

// Match all occurrences of each variable across the equation. Two
// different schema variables must remain independent in the input.
static int ra_fit(LoState *s, u16 x, Term t, Term *v) {
  LoTerm k = s->term[x];
  if (k.op == LO_VAR) {
    if (term_tag(t) != TAG_FVR) {
      return 0;
    }
    for (u32 j = 0u; j < 3u; j++) {
      if (j != k.a && v[j] == t) {
        return 0;
      }
    }
    if (v[k.a] && v[k.a] != t) {
      return 0;
    }
    v[k.a] = t;
    return 1;
  }
  u32 arity = lo_arity(k.op);
  if (!det_arity(t, arity) || term_ext(t) != ra_label(s, k.op)) {
    return 0;
  }
  return (!arity || ra_fit(s, k.a, term_ctr_at(t, 0u), v)) &&
         (arity < 2u || ra_fit(s, k.b, term_ctr_at(t, 1u), v));
}

static int ra_basis(RaState *r, FolClause **clauses, int n) {
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    u32 left = 512u;
    if (!fmb_fde_fits(lit.atom, 0u, &left)) {
      return 0;
    }
    char *text = prov_clause_text(clauses[i]);
    int same = text && g_prov_cnf[i].text && !strcmp(text, g_prov_cnf[i].text);
    embedded_free(text);
    if (!same) {
      return 0;
    }
    if (lit.sign) {
      r->s->goal_row = i + 1;
      continue;
    }
    for (u32 k = 0u; k < RA_INPUT; k++) {
      EdRule *p = &r->law[k];
      for (u32 j = 0u; j < 2u && !p->row; j++) {
        Term vars[3] = {0};
        if (ra_fit(r->s, p->a, term_ctr_at(lit.atom, j), vars) &&
            ra_fit(r->s, p->b, term_ctr_at(lit.atom, 1u - j), vars)) {
          p->row = -(i + 1);
          p->reverse = j;
        }
      }
    }
  }
  for (u32 i = 0u; i < RA_INPUT; i++) {
    if (!r->law[i].row) {
      return 0;
    }
  }
  return r->s->goal_row != 0;
}

static int ra_read(LoState *s, Term t, int var) {
  if (term_tag(t) == TAG_FVR) {
    return var;
  }
  if (term_tag(t) != TAG_CTR || s->stop) {
    return -1;
  }
  u32 lab = term_ext(t), n = term_ctr_n(t), op;
  if (!n) {
    return lo_term(s, lab + 2u, 0u, 0u);
  }
  if (n == 1u && (lab == s->op[LAT_COMP] || lab == s->converse)) {
    op = lab == s->converse ? LO_CONVERSE : LO_COMP;
  } else if (n == 2u && (lab == s->op[0] || lab == s->op[1])) {
    op = lab == s->op[1];
  } else if (n == 2u && lab == s->lr.label[0]) {
    op = LO_MUL;
  } else if (n <= 2u) {
    op = (n == 1u ? LO_UNARY : LO_BINARY) | lab;
  } else {
    return -1;
  }
  int a = ra_read(s, term_ctr_at(t, 0u), var);
  int b = n == 1u ? 0 : ra_read(s, term_ctr_at(t, 1u), var);
  return a < 0 || b < 0 ? -1 : (int)lo_term(s, op, (u16)a, (u16)b);
}

static void ra_reset(RaState *r) {
  LoState *s = r->s;
  while (s->n > r->mark) {
    s->map[s->slot[--s->n]] = 0u;
  }
  r->ed.known = r->ed.merges = 0u;
}

static void ra_apply(RaState *r, u32 law, u16 x, u16 y, u16 z) {
  ed_apply(&r->ed, r->law[law], x, y, z);
}

static int ra_learn(RaState *r, u32 first, u32 last) {
  EdState *d = &r->ed;
  if (!ed_close(d)) {
    return 0;
  }
  for (u32 i = first; i <= last; i++) {
    EdRule *law = &r->law[i];
    if (!ed_same(d, law->a, law->b)) {
      if (g_tptp_trace) {
        fprintf(stderr, "relation open law %u (%u terms, %u merges)\n", i, d->known, d->merges);
      }
      return 0;
    }
    law->row = ed_prove(d, law->a, law->b, 0u);
    if (!law->row) {
      return 0;
    }
  }
  return !r->s->stop;
}

// Close a diagram under converse. Only products with a sum on
// the right need distribution on the transposed arguments.
static void ra_transpose(RaState *r) {
  LoState *s = r->s;
  u32 end = s->n;
  for (u16 i = 0u; i < end; i++) {
    LoTerm t = s->term[i];
    ra_apply(r, RA_REV, i, 0u, 0u);
    if (t.op == 1u) {
      ra_apply(r, RA_COMM, t.a, t.b, 0u);
      ra_apply(r, RA_ADD, t.a, t.b, 0u);
    } else if (t.op == LO_MUL) {
      ra_apply(r, RA_MUL, t.a, t.b, 0u);
      LoTerm b = s->term[t.b];
      if (b.op == 1u) {
        ra_apply(r, RA_DIST, ra_t(s, b.a), ra_t(s, b.b), ra_t(s, t.a));
      }
    }
  }
}

// Start on free variables. First close the unit and converse
// diagram. Then partition complements and close the small join
// diagram under the two semigroup equations.
static int ra_initial(RaState *r) {
  LoState *s = r->s;
  u16 x = r->x, e = r->one;
  u16 nx = ra_n(s, x), nnx = ra_n(s, nx);
  u16 seeds[] = {x, e, nx, ra_t(s, x), ra_t(s, e), ra_t(s, nx)};
  r->ed.s = s;
  r->ed.reflex = lo_rw(s, r->law[RA_UNIT].row, r->law[RA_UNIT].row, x, x);
  for (u32 j = 0u; j < sizeof seeds / sizeof *seeds; j++) {
    u16 a = seeds[j];
    ra_apply(r, RA_REV, a, 0u, 0u);
    ra_apply(r, RA_UNIT, a, 0u, 0u);
    ra_apply(r, RA_MUL, a, e, 0u);
  }
  ra_apply(r, RA_CYCLE, e, x, 0u);
  ra_apply(r, RA_ZERO, x, 0u, 0u);
  ra_apply(r, RA_MEET, x, nx, 0u);
  ra_apply(r, RA_TOP, nx, 0u, 0u);
  if (!ra_learn(r, RA_E, RA_NTOP)) {
    return 0;
  }
  ra_reset(r);
  u16 n3 = ra_n(s, nnx);
  u16 v[] = {x, nx, nnx, n3, ra_n(s, n3), r->top, r->zero};
  u32 n = sizeof v / sizeof *v;
  ra_apply(r, RA_NTOP, 0u, 0u, 0u);
  for (u32 i = 0u; i < n; i++) {
    ra_apply(r, RA_TOP, v[i], 0u, 0u);
    ra_apply(r, RA_NID, v[i], 0u, 0u);
    ra_apply(r, RA_PART, v[i], v[i], 0u);
    for (u32 j = 0u; j < n; j++) {
      ra_apply(r, RA_COMM, v[i], v[j], 0u);
      for (u32 k = 0u; k < n; k++) {
        ra_apply(r, RA_ASSOC, v[i], v[j], v[k]);
      }
    }
  }
  if (!ra_learn(r, RA_ID, RA_MAX)) {
    return 0;
  }
  ra_reset(r);
  ra_transpose(r);
  return ra_learn(r, RA_RDIST, RA_RDIST);
}

// Seek the two De Morgan laws and the lattice basis. Partition
// provides a sum with x*y as a summand of x. Folding an extra copy
// of that summand gives absorption. The other law follows by duality.
static int ra_lattice(RaState *r) {
  LoState *s = r->s;
  ra_reset(r);
  u16 x = r->x, y = r->y;
  u16 nx = ra_n(s, x), ny = ra_n(s, y), nz = ra_n(s, r->z);
  u16 a = ra_m(s, x, y), b = ra_m(s, x, ny);
  ra_apply(r, RA_PART, x, y, 0u);
  ra_apply(r, RA_DN, x, 0u, 0u);
  ra_apply(r, RA_DN, y, 0u, 0u);
  ra_apply(r, RA_ASSOC, a, a, b);
  ra_apply(r, RA_IDEM, a, 0u, 0u);
  ra_apply(r, RA_COMM, a, x, 0u);
  for (u16 i = 0u; i < r->mark; i++) {
    LoTerm t = s->term[i];
    if (t.op == 0u) {
      ra_apply(r, RA_MEET, t.a, t.b, 0u);
      ra_apply(r, RA_DN, ra_j(s, ra_n(s, t.a), ra_n(s, t.b)), 0u, 0u);
    }
  }
  if (!ra_learn(r, RA_NJOIN, RA_AJOIN)) {
    return 0;
  }
  ra_apply(r, RA_AJOIN, nx, ny, 0u);
  ra_apply(r, RA_COMM, nx, ny, 0u);
  ra_apply(r, RA_ASSOC, nx, ny, nz);
  ra_apply(r, RA_IDEM, nx, 0u, 0u);
  return ra_learn(r, RA_AMEET, RA_MEET_ASSOC);
}

static int ra_source(const RaState *r, u32 k) {
  EdRule p = r->law[k];
  return p.row > 0 ? LO_LEMMA + p.row : p.reverse ? p.row : -p.row;
}

static LoPair ra_instance(RaState *r, u32 k, u16 x, u16 y, u16 z) {
  u16 v[] = {x, y, z};
  u16 a = ed_subst(r->s, r->schema, r->law[k].a, v);
  u16 b = ed_subst(r->s, r->schema, r->law[k].b, v);
  return (LoPair){a, b};
}

static void ra_put(RaState *r, u32 k, u16 x, u16 y, u16 z) {
  int src = ra_source(r, k);
  if (!src || r->s->nf >= LO_FACTS || r->s->stop) {
    return;
  }
  LoPair p = ra_instance(r, k, x, y, z);
  for (u32 i = 0u; i < r->s->nf; i++) {
    LoPair e = r->s->fact[i];
    if (p.x == e.x && p.y == e.y) {
      return;
    }
  }
  lo_fact(r->s, p.x, p.y, src);
}

// Fold a join of images, then absorb the smaller argument in the
// preimage. Only complement reverses the order of its arguments.
static int ra_fold(LoState *s, u32 k, u16 x, u16 y, u16 pre, int q) {
  u16 sum = ra_j(s, y, x);
  int h = lo_step(s, sum, sum, s->ra->ed.reflex, 0, 0);
  h = lo_rw(s, h, s->ra->law[k].row, sum, pre);
  return lo_rw(s, h, q, sum, y);
}

static int ra_prove(LoState *s, u16 x, u16 y, u16 why, u32 depth) {
  LoTerm a = s->term[x], b = s->term[y];
  switch (why) {
    case LO_RA_NEG: {
      int q = lo_prove(s, b.a, a.a, 0u, depth + 1u);
      return ra_fold(s, RA_NMEET, x, y, ra_n(s, ra_m(s, b.a, a.a)), q);
    }
    case LO_RA_CONVERSE: {
      int q = lo_prove(s, a.a, b.a, 1u, depth + 1u);
      return ra_fold(s, RA_ADD, x, y, ra_t(s, ra_j(s, b.a, a.a)), q);
    }
    case LO_RA_APP: {
      int h = lo_step(s, x, x, s->ra->ed.reflex, 0, 0);
      if (a.a != b.a) {
        int q = lo_equal(s, a.a, b.a, depth + 1u);
        h = lo_rw(s, h, q, x, lo_term(s, a.op, b.a, a.b));
      }
      if (a.b != b.b) {
        int q = lo_equal(s, a.b, b.b, depth + 1u);
        h = lo_rw(s, h, q, x, y);
      }
      return lo_rw(s, lo_idem(s, 1u, y), h, ra_j(s, y, x), y);
    }
    case LO_RA_PRODUCT: {
      u16 z = ra_p(s, b.a, a.b);
      int l = 0, h = 0;
      if (x != z) {
        int q = lo_prove(s, a.a, b.a, 1u, depth + 1u);
        l = ra_fold(s, RA_DIST, x, z, ra_p(s, ra_j(s, b.a, a.a), a.b), q);
      }
      if (z != y) {
        int q = lo_prove(s, a.b, b.b, 1u, depth + 1u);
        h = ra_fold(s, RA_RDIST, z, y, ra_p(s, b.a, ra_j(s, b.b, a.b)), q);
      }
      return x == z ? h : z == y ? l : lo_via(s, 1u, x, z, y, l, h);
    }
    default: s->stop = 1; return 0;
  }
}

static int ra_close(LoState *s) {
  while (s->n <= LO_GROUND && !lo_late(s)) {
    if (lo_close(s)) {
      return 1;
    }
    u32 before = s->tail;
    for (u16 i = 0; i < s->n; i++) {
      LoTerm a = s->term[i];
      if (a.op != LO_COMP && a.op != LO_CONVERSE && a.op != LO_MUL && !lo_app(a.op)) {
        continue;
      }
      for (u16 j = 0; j < s->n; j++) {
        LoTerm b = s->term[j];
        if (a.op != b.op || s->why[i][j]) {
          continue;
        }
        if (a.op == LO_COMP && s->why[b.a][a.a]) {
          lo_add(s, i, j, LO_RA_NEG);
        } else if (a.op == LO_CONVERSE && s->why[a.a][b.a]) {
          lo_add(s, i, j, LO_RA_CONVERSE);
        } else if (a.op == LO_MUL && s->why[a.a][b.a] && s->why[a.b][b.b]) {
          lo_add(s, i, j, LO_RA_PRODUCT);
        } else if (lo_app(a.op) && s->why[a.a][b.a] && s->why[b.a][a.a] &&
                   s->why[a.b][b.b] && s->why[b.b][a.b]) {
          lo_add(s, i, j, LO_RA_APP);
        }
      }
    }
    if (before == s->tail) {
      break;
    }
  }
  return 0;
}

static void ra_setup(RaState *r) {
  LoState *s = r->s;
  lo_reset(s);
  s->law[0][LO_COMM] = LO_LEMMA + r->law[RA_MCOMM].row;
  s->law[0][LO_ASSOC] = LO_LEMMA + r->law[RA_MEET_ASSOC].row;
  s->law[0][LO_IDEM] = LO_LEMMA + r->law[RA_MIDEM].row;
  s->law[0][LO_ABS] = LO_LEMMA + r->law[RA_AMEET].row;
  s->law[1][LO_COMM] = -r->law[RA_COMM].row;
  s->law[1][LO_ASSOC] = -r->law[RA_ASSOC].row;
  s->law[1][LO_IDEM] = LO_LEMMA + r->law[RA_IDEM].row;
  s->law[1][LO_ABS] = LO_LEMMA + r->law[RA_AJOIN].row;
  r->zero = lo_term(s, s->op[LAT_LOW] + 2u, 0u, 0u);
  r->top = lo_term(s, s->op[LAT_HIGH] + 2u, 0u, 0u);
  r->one = lo_term(s, r->unit + 2u, 0u, 0u);
  s->ra = r;
  s->goal_pair = (LoPair){LO_GROUND - 1u, LO_GROUND - 1u};
}

static void ra_bounds(RaState *r, u32 end) {
  LoState *s = r->s;
  for (u16 i = 0u; i < end && s->nf + 2u <= LO_FACTS && s->n + 2u <= LO_GROUND; i++) {
    ra_put(r, RA_ID, i, 0u, 0u);
    ra_put(r, RA_MAX, i, 0u, 0u);
  }
}

static int ra_derive(RaState *r, u32 first, u32 last) {
  LoState *s = r->s;
  u16 x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = lo_term(s, LO_VAR, 1u, 0u);
  u16 z = lo_term(s, LO_VAR, 2u, 0u);
  LoPair goal[RA_LAWS];
  for (u32 k = first; k <= last; k++) {
    goal[k] = ra_instance(r, k, x, y, z);
  }
  ra_close(s);
  if (s->n >= LO_GROUND || s->stop) {
    return 0;
  }
  for (u32 k = first; k <= last; k++) {
    u16 a = goal[k].x, b = goal[k].y;
    if (!s->why[a][b] || !s->why[b][a]) {
      if (g_tptp_trace) {
        fprintf(stderr, "relation open order %u (%u <= %u: %u, %u)\n",
                k, a, b, s->why[a][b], s->why[b][a]);
      }
      return 0;
    }
    r->law[k].row = lo_equal(s, a, b, 0u);
  }
  return !s->stop;
}

// An involutive order isomorphism preserves meets and bounds. Split
// the image of the complement at the image of the original term.
// The common part vanishes when mapped back by the involution.
static int ra_converse(RaState *r) {
  ra_setup(r);
  LoState *s = r->s;
  u16 x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = lo_term(s, LO_VAR, 1u, 0u);
  u16 tx = ra_t(s, x), ty = ra_t(s, y);
  ra_m(s, tx, ty);
  ra_m(s, x, y);
  for (u32 i = 0u; i < 2u; i++) {
    u16 a = i ? tx : x;
    ra_put(r, RA_ZERO, a, 0u, 0u);
    u16 v = ra_t(s, ra_n(s, a)), w = ra_t(s, a);
    ra_put(r, RA_SPLIT, v, w, 0u);
  }
  u32 end = s->n;
  for (u16 i = 0u; i < end; i++) {
    ra_put(r, RA_REV, i, 0u, 0u);
  }
  ra_bounds(r, s->n);
  return ra_derive(r, RA_RTOP, RA_RNEG);
}

// Transpose the given cycle law on the two reversed arguments.
static int ra_cycle(RaState *r) {
  ra_setup(r);
  LoState *s = r->s;
  u16 x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = lo_term(s, LO_VAR, 1u, 0u);
  u16 tx = ra_t(s, x), ty = ra_t(s, y);
  u16 xy = ra_p(s, ty, tx), tty = ra_t(s, ty);
  ra_put(r, RA_CYCLE, ty, tx, 0u);
  ra_put(r, RA_REV, x, 0u, 0u);
  ra_put(r, RA_REV, y, 0u, 0u);
  ra_put(r, RA_REV, ty, 0u, 0u);
  ra_put(r, RA_RNEG, tx, 0u, 0u);
  ra_put(r, RA_RNEG, xy, 0u, 0u);
  ra_put(r, RA_MUL, ty, tx, 0u);
  ra_put(r, RA_MUL, tty, ra_n(s, xy), 0u);
  if (!ra_derive(r, RA_RCYCLE, RA_RCYCLE)) {
    return 0;
  }
  ra_setup(r);
  x = lo_term(s, LO_VAR, 0u, 0u);
  tx = ra_t(s, x);
  ra_put(r, RA_REV, x, 0u, 0u);
  ra_put(r, RA_NTOP, 0u, 0u, 0u);
  ra_put(r, RA_CYCLE, tx, r->top, 0u);
  ra_put(r, RA_RCYCLE, r->top, tx, 0u);
  ra_p(s, x, r->zero);
  ra_p(s, r->zero, x);
  ra_bounds(r, s->n);
  return ra_derive(r, RA_PZERO, RA_ZEROP);
}

// In a Boolean algebra (x + y) intersect -y lies below x.
// Partition at x and bound the other piece by (x + y) intersect -(x + y).
static int ra_cut(RaState *r) {
  ra_setup(r);
  LoState *s = r->s;
  u16 x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = lo_term(s, LO_VAR, 1u, 0u);
  u16 sum = ra_j(s, x, y);
  ra_put(r, RA_NJOIN, x, y, 0u);
  ra_put(r, RA_ZERO, sum, 0u, 0u);
  ra_put(r, RA_SPLIT, ra_m(s, sum, ra_n(s, y)), x, 0u);
  ra_put(r, RA_ID, x, 0u, 0u);
  return ra_derive(r, RA_CUT, RA_CUT);
}

// Split one factor at the bound supplied by the opposite factor.
// Distribution expands the product. The cycle law puts the second
// summand below the complement of the third relation.
static int ra_modular(RaState *r, u32 side) {
  ra_setup(r);
  LoState *s = r->s;
  u16 x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = lo_term(s, LO_VAR, 1u, 0u);
  u16 z = lo_term(s, LO_VAR, 2u, 0u);
  u16 a = side ? y : x, b = side ? x : y, t = ra_t(s, a);
  u16 w = side ? ra_p(s, z, t) : ra_p(s, t, z);
  u16 l = ra_m(s, b, w), h = ra_m(s, b, ra_n(s, w));
  u16 keep = side ? ra_p(s, l, a) : ra_p(s, a, l);
  ra_put(r, RA_REV, a, 0u, 0u);
  ra_put(r, RA_DN, z, 0u, 0u);
  ra_put(r, RA_SPLIT, b, w, 0u);
  ra_put(r, RA_CUT, keep, ra_n(s, z), 0u);
  if (side) {
    ra_put(r, RA_DIST, l, h, a);
    ra_put(r, RA_RCYCLE, z, t, 0u);
  } else {
    ra_put(r, RA_RDIST, a, l, h);
    ra_put(r, RA_CYCLE, t, z, 0u);
  }
  u32 k = side ? RA_MODR : RA_MODL;
  return ra_derive(r, k, k);
}

static int ra_dedekind(RaState *r) {
  if (!ra_cut(r) || !ra_modular(r, 0u) || !ra_modular(r, 1u)) {
    return 0;
  }
  ra_setup(r);
  LoState *s = r->s;
  u16 x = lo_term(s, LO_VAR, 0u, 0u);
  u16 y = lo_term(s, LO_VAR, 1u, 0u);
  u16 z = lo_term(s, LO_VAR, 2u, 0u);
  u16 h = ra_m(s, y, ra_p(s, ra_t(s, x), z));
  ra_put(r, RA_MODL, x, y, z);
  ra_put(r, RA_MODR, x, h, z);
  ra_put(r, RA_LUNIT, x, 0u, 0u);
  ra_put(r, RA_MODR, r->one, x, x);
  return ra_derive(r, RA_DED, RA_REGULAR);
}

// A meet has a product bound obtained by inserting an identity
// before either factor. The same bound applies at a common suffix.
static void ra_restrict(RaState *r, u16 x, u16 y) {
  LoState *s = r->s;
  LoTerm a = s->term[x], b = s->term[y];
  ra_put(r, RA_MODR, r->one, y, x);
  ra_put(r, RA_MAX, ra_t(s, y), 0u, 0u);
  if (a.op == LO_COMP) {
    ra_put(r, RA_NMEET, a.a, y, 0u);
    ra_m(s, ra_n(s, ra_m(s, a.a, y)), y);
    ra_put(r, RA_CUT, x, ra_n(s, y), 0u);
  }
  if (a.op == LO_MUL && b.op == LO_MUL && a.b == b.b) {
    ra_put(r, RA_MODR, r->one, a.b, ra_m(s, x, y));
    ra_put(r, RA_MAX, ra_p(s, a.b, ra_t(s, a.b)), 0u, 0u);
  }
}

static void ra_subunit(RaState *r, u16 x) {
  LoState *s = r->s;
  ra_put(r, RA_MODL, x, r->top, r->one);
  ra_put(r, RA_UNIT, ra_t(s, x), 0u, 0u);
}

static void ra_intersection(RaState *r, u16 x, u16 y) {
  LoState *s = r->s;
  LoTerm t = s->term[x];
  ra_restrict(r, x, y);
  ra_put(r, RA_SPLIT, x, y, 0u);
  ra_put(r, RA_ID, ra_n(s, x), 0u, 0u);
  switch (t.op) {
    case LO_MUL:
      ra_put(r, RA_DED, t.a, t.b, y);
      break;
    case 1u:
      ra_put(r, RA_CUT, t.a, t.b, 0u);
      ra_put(r, RA_CUT, t.b, t.a, 0u);
      break;
  }
}

// The complement of a sum creates an implicit intersection. Expose
// product bounds there, including a product under double negation.
static void ra_dual(RaState *r, u16 x, u16 y) {
  LoState *s = r->s;
  LoTerm t = s->term[x];
  if (t.op == LO_COMP) {
    t = s->term[t.a];
    if (t.op == LO_MUL) {
      ra_put(r, RA_DED, t.a, t.b, ra_n(s, y));
    }
  }
}

static void ra_product(RaState *r, u16 i) {
  LoState *s = r->s;
  LoTerm t = s->term[i];
  LoTerm a = s->term[t.a], b = s->term[t.b];
  ra_put(r, RA_MUL, t.a, t.b, 0u);
  ra_put(r, RA_DED, t.a, t.b, r->top);
  ra_put(r, RA_CYCLE, t.a, t.b, 0u);
  ra_put(r, RA_RCYCLE, t.a, t.b, 0u);
  if (a.op == LO_MUL) {
    ra_put(r, RA_MASSOC, a.a, a.b, t.b);
  }
  if (b.op == LO_MUL) {
    ra_put(r, RA_MASSOC, t.a, b.a, b.b);
  }
  if (t.b == r->top) {
    ra_put(r, RA_MASSOC, t.a, r->top, r->top);
    ra_put(r, RA_RCYCLE, i, r->top, 0u);
    ra_put(r, RA_MAX, ra_p(s, r->top, r->top), 0u, 0u);
  }
  if (t.a == r->top) {
    ra_put(r, RA_MASSOC, r->top, r->top, t.b);
    ra_put(r, RA_CYCLE, r->top, i, 0u);
    ra_put(r, RA_MAX, ra_p(s, r->top, r->top), 0u, 0u);
  }
  // A product and its converse create two overlapping association
  // sites. Expose both so that bounds on either pair can be used.
  u16 ta = ra_t(s, t.a), tb = ra_t(s, t.b);
  ra_put(r, RA_MASSOC, ta, t.a, t.b);
  ra_put(r, RA_MASSOC, t.a, t.b, tb);
  ra_put(r, RA_MASSOC, tb, ta, i);
  ra_put(r, RA_MASSOC, i, tb, ta);
  ra_put(r, RA_PZERO, t.a, 0u, 0u);
  ra_put(r, RA_ZEROP, t.b, 0u, 0u);
}

static int ra_order(RaState *r, FolClause **clauses, int n) {
  if (!ra_converse(r) || !ra_cycle(r) || !ra_dedekind(r)) {
    return 0;
  }
  ra_setup(r);
  LoState *s = r->s;
  int found = 0;
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    int var = -1;
    if (!cnf_term_is_ground(lit.atom, 0u)) {
      if (lit.sign || fol_clause_nvars(clauses[i]) != 1u) {
        continue;
      }
      int basis = 0;
      for (u32 j = 0u; j < RA_INPUT; j++) {
        basis |= r->law[j].row == -(i + 1);
      }
      if (basis) {
        continue;
      }
      var = r->one;
    }
    int a = ra_read(s, term_ctr_at(lit.atom, 0u), var);
    int b = ra_read(s, term_ctr_at(lit.atom, 1u), var);
    if (a < 0 || b < 0) {
      continue;
    }
    if (lit.sign) {
      s->goal_pair = (LoPair){a, b};
      found = 1;
    } else {
      lo_fact(s, a, b, i + 1);
    }
  }
  if (!found || s->n > LO_GROUND || s->stop) {
    return 0;
  }
  u32 end = s->n;
  ra_put(r, RA_RZERO, 0u, 0u, 0u);
  ra_put(r, RA_RTOP, 0u, 0u, 0u);
  ra_put(r, RA_E, 0u, 0u, 0u);
  ra_put(r, RA_NTOP, 0u, 0u, 0u);
  for (u16 i = 0u; i < end && s->n + 24u <= LO_GROUND; i++) {
    LoTerm t = s->term[i];
    if (lo_app(t.op)) {
      continue;
    }
    ra_put(r, RA_REV, i, 0u, 0u);
    ra_put(r, RA_DN, i, 0u, 0u);
    ra_put(r, RA_TOP, i, 0u, 0u);
    ra_put(r, RA_ZERO, i, 0u, 0u);
    ra_put(r, RA_UNIT, i, 0u, 0u);
    ra_put(r, RA_LUNIT, i, 0u, 0u);
    if (!lo_arity(t.op) && i != r->top && i != r->zero && i != r->one) {
      ra_put(r, RA_REGULAR, i, 0u, 0u);
      ra_subunit(r, i);
    }
    switch (t.op) {
      case 0u: case 1u:
        if (t.op == 0u) {
          ra_intersection(r, t.a, t.b);
          ra_intersection(r, t.b, t.a);
        } else {
          ra_dual(r, t.a, t.b);
          ra_dual(r, t.b, t.a);
        }
        ra_put(r, t.op ? RA_ADD : RA_RMEET, t.a, t.b, 0u);
        ra_put(r, t.op ? RA_NJOIN : RA_NMEET, t.a, t.b, 0u);
        break;
      case LO_COMP:
        ra_put(r, RA_RNEG, t.a, 0u, 0u);
        break;
      case LO_MUL:
        ra_product(r, i);
        break;
    }
  }
  ra_bounds(r, end);
  if (!ra_close(s)) {
    return 0;
  }
  return lo_equal(s, s->goal_pair.x, s->goal_pair.y, 0u);
}

static int ra_ground(RaState *r, FolClause **clauses) {
  LoState *s = r->s;
  ra_reset(r);
  Term goal = clauses[s->goal_row - 1]->lits[0].atom;
  int a = ra_read(s, term_ctr_at(goal, 0u), -1);
  int b = ra_read(s, term_ctr_at(goal, 1u), -1);
  if (a < 0 || b < 0) {
    return 0;
  }
  s->goal_pair = (LoPair){a, b};
  u32 end = s->n;
  for (u16 i = 0u; i < end; i++) {
    LoTerm t = s->term[i];
    if (t.op == 1u) {
      ra_apply(r, RA_COMM, t.a, t.b, 0u);
    } else if (t.op == LO_MUL) {
      LoTerm l = s->term[t.a], h = s->term[t.b];
      if (l.op == 1u) {
        ra_apply(r, RA_DIST, l.a, l.b, t.b);
      }
      if (h.op == 1u) {
        ra_apply(r, RA_RDIST, t.a, h.a, h.b);
      }
    }
    if (t.op < 2u) {
      ra_apply(r, t.op ? RA_NJOIN : RA_NMEET, t.a, t.b, 0u);
    }
    if (i >= r->mark || i == r->one || i == r->top || i == r->zero) {
      for (u32 k = RA_E; k <= RA_MAX; k++) {
        ra_apply(r, k, i, 0u, 0u);
      }
    }
  }
  if (!ed_close(&r->ed) || !ed_same(&r->ed, a, b)) {
    return 0;
  }
  return ed_prove(&r->ed, a, b, 0u);
}

static int ra_write(RaState *r, FolClause **clauses, int n) {
  LoState *s = r->s;
  char *out = NULL;
  size_t len = 0u;
  s->fp = open_memstream(&out, &len);
  if (!s->fp) {
    return 0;
  }
  prov_reset_emitted();
  fprintf(s->fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
  int proof = 0;
  if (ra_initial(r) && ra_lattice(r)) {
    proof = ra_ground(r, clauses);
    if (!proof && !lo_late(s)) {
      proof = ra_order(r, clauses, n);
    }
  }
  if (proof) {
    u16 y = s->goal_pair.y;
    int id = lo_trace(s, lo_step(s, y, y, -s->goal_row, proof, 1), clauses, n);
    fprintf(s->fp, "cnf(lo_end, plain, $false, inference(trivial_inequality_removal, "
                   "[status(thm)], [lo%d])).\n", id);
    fprintf(s->fp, "%% SZS output end Proof for %s\n", g_cli_probpath);
  }
  int ok = proof && !s->stop && !ferror(s->fp);
  if (fclose(s->fp) != 0) {
    ok = 0;
  }
  prov_reset_emitted();
  if (!ok || !out || !len || lo_late(s)) {
    embedded_free_stream_buffer(out);
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(out);
  return g_cli_prepass_proof != NULL;
}

static int relation_order(FolClause **clauses, int n, double end) {
  RaSignature sig = {0};
  if (!ra_signature(clauses, n, &sig)) {
    return -1;
  }
  RaState *r = embedded_calloc(1u, sizeof *r);
  if (!r) {
    return 0;
  }
  LoState *s = r->s = embedded_calloc(1u, sizeof *s);
  if (!s) {
    embedded_free(r);
    return 0;
  }
  s->trace = &r->trace;
  s->end = end;
  ra_schemas(r, sig);
  int ok = ra_basis(r, clauses, n) && ra_write(r, clauses, n);
  if (g_tptp_trace) {
    fprintf(stderr, "relation order: %u terms, %u merges, %u steps\n", s->n, r->ed.merges, s->steps);
  }
  embedded_free(s);
  embedded_free(r);
  return ok;
}
