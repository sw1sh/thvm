// A product and its two residuals. The side q is the position of
// the fixed argument of the product. For q = 0 the law reads
// p(x,y) <= z iff y <= l(x,z). For q = 1 it reads x <= r(z,y).
static int lr_bin(Term t) {
  return term_tag(t) == TAG_CTR && term_ctr_n(t) == 2u;
}

static int lr_law(FolClause **clauses, int n, Term lhs, Term rhs) {
  Term eq = term_new_ctr(FOL_LAB_EQ, (Term[]){lhs, rhs}, 2u);
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    RewriteSubst sub = {{0}};
    if (!lit.sign && thvm_match(lit.atom, eq, &sub)) {
      return i + 1;
    }
  }
  return 0;
}

static Term lr_pair(u32 op, Term a, Term b) {
  return term_new_ctr(op, (Term[]){a, b}, 2u);
}

// A tentative signature from the outer bound must pass both full
// schema checks with three independent variables.
static int lr_schema(LoState *s, FolClause **clauses, int n, u32 q,
                     u32 meet, u32 join, u32 mul, u32 div) {
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  if (HEAP_NEXT + 96u >= limit || lo_late(s)) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  Term x = term_new_fvr(0u), y = term_new_fvr(1u), z = term_new_fvr(2u);
  Term l = q ? lr_pair(div, z, y) : lr_pair(div, x, z);
  Term m = q ? lr_pair(meet, x, l) : lr_pair(meet, l, y);
  Term p = q ? lr_pair(mul, m, y) : lr_pair(mul, x, m);
  int out = lr_law(clauses, n, lr_pair(join, p, z), z);
  Term j = lr_pair(join, lr_pair(mul, x, y), z);
  Term r = q ? lr_pair(div, j, y) : lr_pair(div, x, j);
  Term v = q ? x : y;
  int in = out ? lr_law(clauses, n, lr_pair(meet, r, v), v) : 0;
  HEAP_NEXT = mark;
  if (!in) {
    return 0;
  }
  s->lr.label[0] = mul;
  s->lr.label[1u + q] = div;
  s->lr.in[q] = in;
  s->lr.out[q] = out;
  return 1;
}

static int lr_signature(LoState *s, FolClause **clauses, int n) {
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    Term a = term_ctr_at(lit.atom, 0u);
    if (lit.sign || !lr_bin(a)) {
      continue;
    }
    u32 join = term_ext(a);
    u32 flip = join == s->op[0];
    if (join != s->op[1u - flip] || (flip && (s->lr.in[0] || s->lr.in[1]))) {
      continue;
    }
    u32 meet = s->op[flip];
    Term p = term_ctr_at(a, 0u);
    if (!lr_bin(p) || term_ext(p) == join || term_ext(p) == meet ||
        ((s->lr.in[0] || s->lr.in[1]) && term_ext(p) != s->lr.label[0])) {
      continue;
    }
    for (u32 q = 0u; q < 2u; q++) {
      Term m = term_ctr_at(p, 1u - q);
      if (s->lr.in[q] || !lr_bin(m) || term_ext(m) != meet) {
        continue;
      }
      Term r = term_ctr_at(m, q);
      if (!lr_bin(r) || !lr_schema(s, clauses, n, q, meet, join, term_ext(p), term_ext(r))) {
        continue;
      }
      if (flip) {
        s->op[0] = meet;
        s->op[1] = join;
        for (u32 k = 0u; k < LO_LAWS; k++) {
          int row = s->law[0][k];
          s->law[0][k] = s->law[1][k];
          s->law[1][k] = row;
        }
      }
      break;
    }
  }
  return s->lr.in[0] || s->lr.in[1];
}

static int lr_read(LoState *s, Term t) {
  if (term_tag(t) != TAG_CTR || s->stop || s->n >= LO_GROUND) {
    return -1;
  }
  u32 lab = term_ext(t);
  if (!term_ctr_n(t)) {
    return lo_term(s, lab + 2u, 0u, 0u);
  }
  if (!lr_bin(t)) {
    return -1;
  }
  u32 op;
  if (lab == s->op[0] || lab == s->op[1]) {
    op = lab == s->op[1];
  } else if (lab == s->lr.label[0]) {
    op = LO_MUL;
  } else if (s->lr.in[0] && lab == s->lr.label[1]) {
    op = LO_LEFT;
  } else if (s->lr.in[1] && lab == s->lr.label[2]) {
    op = LO_RIGHT;
  } else {
    return -1;
  }
  int a = lr_read(s, term_ctr_at(t, 0u));
  int b = lr_read(s, term_ctr_at(t, 1u));
  if (a < 0 || b < 0) {
    return -1;
  }
  return lo_term(s, op, (u16)a, (u16)b);
}

static int lr_input(LoState *s, FolClause **clauses, int n) {
  LdState d = {0};
  if (!ld_rules(s, &d, clauses, n)) {
    return 0;
  }
  u32 keep = 0u;
  for (u32 j = 0u; j < d.ndef; j++) {
    u32 op = term_ext(d.def[j].lhs);
    if (op != s->lr.label[0] && op != s->lr.label[1] && op != s->lr.label[2]) {
      d.def[keep++] = d.def[j];
    }
  }
  d.ndef = keep;
  s->goal_row = 0;
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    if (!cnf_term_is_ground(lit.atom, 0u)) {
      continue;
    }
    if (!ld_unfold(s, &d, &lit, i + 1)) {
      return 0;
    }
    int a = lr_read(s, term_ctr_at(lit.atom, 0u));
    int b = lr_read(s, term_ctr_at(lit.atom, 1u));
    if (a >= 0 && b >= 0) {
      if (lit.sign) {
        s->goal_pair = (LoPair){a, b};
        s->goal_row = i + 1;
      } else {
        lo_fact(s, a, b, i + 1);
      }
    }
  }
  return s->goal_row && s->n <= LO_GROUND && !s->stop;
}

// In an adjunction the fixed argument has to agree on both sides.
// Close only implications whose endpoints occur in this diagram.
static void lr_links(LoState *s) {
  for (u16 i = 0u; i < s->n; i++) {
    LoTerm p = s->term[i];
    if (p.op != LO_MUL) {
      continue;
    }
    for (u16 j = 0u; j < s->n; j++) {
      LoTerm l = s->term[j];
      u16 x, z;
      if (l.op == LO_LEFT && l.a == p.a) {
        x = p.b;
        z = l.b;
      } else if (l.op == LO_RIGHT && l.b == p.b) {
        x = p.a;
        z = l.a;
      } else {
        continue;
      }
      if (s->why[x][j]) {
        lo_add(s, i, z, LO_PRODUCT_BOUND + j);
      }
      if (s->why[i][z]) {
        lo_add(s, x, j, LO_RESIDUAL_BOUND + i);
      }
    }
  }
}

// A triple (a,b,c) represents p(a,b) <= c. Intermediate products
// and residuals need no term slots until a certificate asks for them.
enum {
  LR_N = 64, LR_MUL = 1, LR_LEFT, LR_RIGHT, LR_LUNIT, LR_RUNIT, LR_TURN,
  LR_FIRST = 64, LR_SECOND = 128, LR_LAST = 192, LR_ASSOC = 256, LR_DIV = 384
};

typedef struct LrDiagram {
  u64 upper[LR_N][LR_N], first[LR_N][LR_N], second[LR_N][LR_N];
  u16 reason[LR_N][LR_N][LR_N], proof[LR_N][LR_N][LR_N];
  u32 count;
} LrDiagram;

static void lr_extra(LoState *s, FolClause **clauses, int n) {
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  if (HEAP_NEXT + 96u >= limit || lo_late(s)) {
    return;
  }
  u64 mark = HEAP_NEXT;
  u32 p = s->lr.label[0], l = s->lr.label[1], r = s->lr.label[2];
  Term x = term_new_fvr(0u), y = term_new_fvr(1u), z = term_new_fvr(2u);
  s->lr.assoc = lr_law(clauses, n, lr_pair(p, lr_pair(p, x, y), z),
                       lr_pair(p, x, lr_pair(p, y, z)));
  if (s->lr.in[0] && s->lr.in[1]) {
    Term j = lr_pair(s->op[1], x, y);
    s->lr.project[0] = lr_law(clauses, n, j, lr_pair(l, lr_pair(r, x, j), x));
    s->lr.project[1] = lr_law(clauses, n, j, lr_pair(r, x, lr_pair(l, j, x)));
  }
  HEAP_NEXT = mark;
}

static void lr_units(LoState *s, FolClause **clauses, int n) {
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    if (lit.sign) {
      continue;
    }
    for (u32 j = 0u; j < 2u; j++) {
      Term t = term_ctr_at(lit.atom, j), x = term_ctr_at(lit.atom, 1u - j);
      if (!lr_bin(t) || term_ext(t) != s->lr.label[0] || term_tag(x) != TAG_FVR) {
        continue;
      }
      u32 q = term_ctr_at(t, 1u) == x ? 0u : 1u;
      Term e = term_ctr_at(t, q);
      if (term_ctr_at(t, 1u - q) == x && term_tag(e) == TAG_CTR && term_ctr_n(e) == 0u) {
        s->lr.unit[q] = lo_term(s, term_ext(e) + 2u, 0u, 0u);
        s->lr.id[q] = i + 1;
      }
    }
  }
}

static void lr_add(LrDiagram *d, u16 a, u16 b, u16 c, u16 why) {
  if (!d->reason[a][b][c]) {
    d->reason[a][b][c] = why;
    d->upper[a][b] |= 1ull << c;
    d->first[b][c] |= 1ull << a;
    d->second[a][c] |= 1ull << b;
    d->count++;
  }
}

static void lr_start(LoState *s, LrDiagram *d) {
  for (u16 i = 0u; i < s->n; i++) {
    LoTerm t = s->term[i];
    if (t.op == LO_MUL) {
      lr_add(d, t.a, t.b, i, LR_MUL);
    } else if (t.op == LO_LEFT) {
      lr_add(d, t.a, i, t.b, LR_LEFT);
    } else if (t.op == LO_RIGHT) {
      lr_add(d, i, t.b, t.a, LR_RIGHT);
    }
    if (s->lr.id[0]) {
      lr_add(d, s->lr.unit[0], i, i, LR_LUNIT);
    }
    if (s->lr.id[1]) {
      lr_add(d, i, s->lr.unit[1], i, LR_RUNIT);
    }
  }
}

static void lr_bounds(LoState *s, LrDiagram *d) {
  for (u16 i = 0u; i < s->n; i++) {
    LoTerm t = s->term[i];
    for (u16 j = 0u; j < s->n; j++) {
      if (t.op == LO_MUL && d->reason[t.a][t.b][j]) {
        lo_add(s, i, j, LO_LR_MUL);
      } else if (t.op == LO_LEFT && d->reason[t.a][j][t.b]) {
        lo_add(s, j, i, LO_LR_LEFT);
      } else if (t.op == LO_RIGHT && d->reason[j][t.b][t.a]) {
        lo_add(s, j, i, LO_LR_RIGHT);
      }
      if (s->lr.id[0] && d->reason[s->lr.unit[0]][i][j]) {
        lo_add(s, i, j, LO_LR_LUNIT);
      }
      if (s->lr.id[1] && d->reason[i][s->lr.unit[1]][j]) {
        lo_add(s, i, j, LO_LR_RUNIT);
      }
    }
  }
}

// Weaken either factor using its own adjunction. Raising the bound
// needs only the order. The first reason always has earlier parents.
static void lr_weaken(LoState *s, LrDiagram *d) {
  for (u16 a = 0u; a < s->n && !lo_late(s); a++) {
    for (u16 b = 0u; b < s->n; b++) {
      u64 above = d->upper[a][b];
      if (!above) {
        continue;
      }
      if (s->lr.in[1]) {
        for (u64 xs = s->down[a][0]; xs; xs &= xs - 1u) {
          u16 x = __builtin_ctzll(xs);
          for (u64 cs = above & ~d->upper[x][b]; cs; cs &= cs - 1u) {
            lr_add(d, x, b, __builtin_ctzll(cs), LR_FIRST + a);
          }
        }
      }
      if (s->lr.in[0]) {
        for (u64 ys = s->down[b][0]; ys; ys &= ys - 1u) {
          u16 y = __builtin_ctzll(ys);
          for (u64 cs = above & ~d->upper[a][y]; cs; cs &= cs - 1u) {
            lr_add(d, a, y, __builtin_ctzll(cs), LR_SECOND + b);
          }
        }
      }
      for (u64 cs = above; cs; cs &= cs - 1u) {
        u16 c = __builtin_ctzll(cs);
        for (u64 zs = s->up[c][0] & ~d->upper[a][b]; zs; zs &= zs - 1u) {
          lr_add(d, a, b, __builtin_ctzll(zs), LR_LAST + c);
        }
      }
    }
  }
}

// From a*b <= m and m*t <= c infer a*(b*t) <= c. Record the
// projection to b*t <= l(a,c) even if b*t is absent. The other
// direction uses the same two joins with the factors reversed.
static void lr_associate(LoState *s, LrDiagram *d) {
  for (u16 i = 0u; i < s->n && !lo_late(s); i++) {
    LoTerm k = s->term[i];
    for (u32 q = 0u; q < 2u; q++) {
      if (!s->lr.in[1u - q]) {
        continue;
      }
      if (k.op == LO_MUL) {
        u16 w = q ? k.b : k.a, t = q ? k.a : k.b;
        for (u16 v = 0u; v < s->n; v++) {
          u16 x = q ? i : v, y = q ? v : i;
          u64 mids = q ? d->upper[w][v] : d->upper[v][w];
          for (; mids; mids &= mids - 1u) {
            u16 m = __builtin_ctzll(mids);
            u64 cs = (q ? d->upper[t][m] : d->upper[m][t]) & ~d->upper[x][y];
            for (; cs; cs &= cs - 1u) {
              lr_add(d, x, y, __builtin_ctzll(cs), LR_ASSOC + q * LR_N + m);
            }
          }
        }
      } else if (k.op == (q ? LO_RIGHT : LO_LEFT)) {
        u16 v = q ? k.b : k.a, c = q ? k.a : k.b;
        for (u16 w = 0u; w < s->n; w++) {
          u64 mids = q ? d->upper[w][v] : d->upper[v][w];
          if (!mids) {
            continue;
          }
          for (u16 t = 0u; t < s->n; t++) {
            u64 both = mids & (q ? d->second[t][c] : d->first[t][c]);
            if (both) {
              lr_add(d, q ? t : w, q ? w : t, i, LR_DIV + q * LR_N + __builtin_ctzll(both));
            }
          }
        }
      }
    }
  }
}

// x <= y makes x/(y\x) = y and (x/y)\x = y available
// independently, when the corresponding identity was given.
static void lr_project(LoState *s, LrDiagram *d) {
  for (u16 i = 0u; i < s->n; i++) {
    LoTerm k = s->term[i];
    if (k.op != LO_LEFT && k.op != LO_RIGHT) {
      continue;
    }
    u32 q = k.op == LO_LEFT;
    u16 x = q ? k.b : k.a, y = q ? k.a : k.b;
    if (s->lr.project[q] && s->why[x][y]) {
      u64 ws = (q ? d->first[i][x] : d->second[i][x]) & ~s->down[y][0];
      for (; ws; ws &= ws - 1u) {
        lo_add(s, __builtin_ctzll(ws), y, LO_LR_PROJECT + i);
      }
    }
  }
}

static int lr_close(LoState *s, LrDiagram *d);

#include "lattice_residual_unit.c"
#include "lattice_residual_factors.c"

static int lr_close(LoState *s, LrDiagram *d) {
  while (!lo_late(s)) {
    if (lo_close(s)) {
      return 1;
    }
    u32 before = s->tail;
    if (d) {
      u32 old = d->count;
      lr_weaken(s, d);
      if (s->lr.assoc) {
        lr_associate(s, d);
      }
      lr_bounds(s, d);
      lr_project(s, d);
      lr_reuse(s, d);
      if (old != d->count) {
        continue;
      }
    } else {
      lr_links(s);
    }
    if (s->tail == before) {
      break;
    }
  }
  return 0;
}

static int lr_search(LoState *s, FolClause **clauses, int n) {
  lo_reset(s);
  u64 mark = HEAP_NEXT;
  int ok = lr_input(s, clauses, n);
  HEAP_NEXT = mark;
  if (!ok) {
    return 0;
  }
  lr_units(s, clauses, n);
  lr_extra(s, clauses, n);
  if (s->n > LO_GROUND) {
    return 0;
  }
  LrDiagram *d = NULL;
  if (s->n <= LR_N) {
    d = s->lr.rel = embedded_calloc(1u, sizeof *d);
    if (d) {
      lr_start(s, d);
    }
  }
  if (lr_close(s, d)) {
    return 1;
  }
  if (!d || lo_late(s) || !s->lr.assoc || !s->lr.project[0] || !s->lr.project[1] ||
      !s->lr.id[0] || !s->lr.id[1] || s->lr.unit[0] != s->lr.unit[1]) {
    return 0;
  }
  lr_generic(s, lr_diagonal);
  if (lr_close(s, d)) {
    return 1;
  }
  if (lo_late(s) || !s->lr.turn) {
    return 0;
  }
  // A cut on a product may have to pass through its division
  // into the unit. Rotation lets one orientation serve both sides.
  u32 end = s->n;
  for (u16 i = 0u; i < end && s->n < LR_N; i++) {
    if (s->term[i].op == LO_MUL && s->why[i][s->lr.unit[0]]) {
      lo_term(s, LO_LEFT, i, s->lr.unit[0]);
    }
  }
  if (s->n != end) {
    lr_start(s, d);
    if (lr_close(s, d)) {
      return 1;
    }
  }
  lr_generic(s, lr_inverses);
  if (!s->lr.inverse[0] && !s->lr.inverse[1]) {
    return 0;
  }
  lr_cancel(s, d, end);
  if (lr_close(s, d)) {
    return 1;
  }
  lr_factors(s, d, end);
  if (lr_close(s, d)) {
    return 1;
  }
  if (lo_late(s)) {
    return 0;
  }
  lr_generic(s, lr_commute);
  if (!s->lr.exchange) {
    return 0;
  }
  lr_cross(s, d, end);
  return lr_close(s, d) || (!lo_late(s) && lr_coordinates(s));
}

static u16 lr_div(LoState *s, u32 q, u16 a, u16 b, u16 c) {
  return q ? lo_term(s, LO_RIGHT, c, b) : lo_term(s, LO_LEFT, a, c);
}

// Expand x <= l(a,c) or x <= r(c,b) to p(a,b) <= c.
static int lr_out(LoState *s, u32 q, u16 a, u16 b, u16 c, int p) {
  u16 v = q ? a : b;
  u16 j = lr_div(s, q, a, b, c);
  u16 m = q ? lo_term(s, 0u, v, j) : lo_term(s, 0u, j, v);
  if (!q) {
    p = lo_rw(s, p, -abs(s->law[0][LO_COMM]), m, v);
  }
  u16 x = lo_term(s, LO_MUL, a, b);
  u16 prod = q ? lo_term(s, LO_MUL, m, b) : lo_term(s, LO_MUL, a, m);
  int r = lo_inst(s, s->lr.out[q], lo_term(s, 1u, prod, c), c);
  r = lo_rw(s, r, p, lo_term(s, 1u, x, c), c);
  return lo_rw(s, r, -abs(s->law[1][LO_COMM]), lo_term(s, 1u, c, x), c);
}

static int lr_in(LoState *s, u32 q, u16 a, u16 b, u16 c, int p) {
  u16 x = q ? a : b;
  u16 y = lr_div(s, q, a, b, c);
  u16 j = lo_term(s, 1u, lo_term(s, LO_MUL, a, b), c);
  p = lo_rw(s, p, -abs(s->law[1][LO_COMM]), j, c);
  u16 r = lr_div(s, q, a, b, j);
  int k = lo_inst(s, s->lr.in[q], lo_term(s, 0u, r, x), x);
  k = lo_rw(s, k, p, lo_term(s, 0u, y, x), x);
  return lo_rw(s, k, -abs(s->law[0][LO_COMM]), lo_term(s, 0u, x, y), x);
}

static int lr_derive(LoState *s, u16 a, u16 b, u16 c, u32 depth);

static int lr_transfer(LoState *s, u16 a, u16 b, u16 z, u16 why, u32 depth) {
  u32 q = (why / LR_N) & 1u;
  u16 m = why & (LR_N - 1u);
  u16 j = why >= LR_DIV ? lo_term(s, LO_MUL, a, b) : q ? a : b;
  LoTerm k = s->term[j];
  u16 w = q ? k.b : k.a, t = q ? k.a : k.b;
  u16 v = q ? b : a, c = z;
  if (why >= LR_DIV) {
    v = q ? s->term[z].b : s->term[z].a;
    c = q ? s->term[z].a : s->term[z].b;
  }
  u16 u = lo_term(s, LO_MUL, q ? w : v, q ? v : w);
  int l = lr_derive(s, q ? w : v, q ? v : w, m, depth + 1u);
  int r = lr_derive(s, q ? t : m, q ? m : t, c, depth + 1u);
  l = lo_convert(s, 0u, u, m, l);
  r = lr_in(s, 1u - q, q ? t : m, q ? m : t, c, r);
  u16 bound = lr_div(s, 1u - q, q ? t : m, q ? m : t, c);
  int p = lo_via(s, 0u, u, m, bound, l, r);
  p = lr_out(s, 1u - q, q ? t : u, q ? u : t, c, p);
  u16 prod = lo_term(s, LO_MUL, q ? j : v, q ? v : j);
  p = lo_rw(s, p, -s->lr.assoc, lo_term(s, 1u, c, prod), c);
  if (why >= LR_DIV) {
    p = lr_in(s, q, q ? j : v, q ? v : j, c, p);
    p = lo_convert(s, 1u, j, z, p);
  }
  return p;
}

static int lr_derive(LoState *s, u16 a, u16 b, u16 c, u32 depth) {
  LrDiagram *d = s->lr.rel;
  if (s->stop || d->proof[a][b][c]) {
    return d->proof[a][b][c];
  }
  u16 why = d->reason[a][b][c];
  if (!why || depth > 256u) {
    s->stop = 1;
    return 0;
  }
  int p;
  u16 t = why & (LR_N - 1u);
  if (why == LR_MUL) {
    p = lo_idem(s, 1u, c);
  } else if (why == LR_LEFT || why == LR_RIGHT) {
    u32 q = why == LR_RIGHT;
    p = lr_out(s, q, a, b, c, lo_idem(s, 0u, q ? a : b));
  } else if (why == LR_LUNIT || why == LR_RUNIT) {
    p = lo_idem(s, 1u, c);
    u16 j = lo_term(s, 1u, c, lo_term(s, LO_MUL, a, b));
    p = lo_rw(s, p, -s->lr.id[why == LR_RUNIT], j, c);
  } else if (why == LR_TURN) {
    p = lr_derive(s, b, a, c, depth + 1u);
    p = lr_in(s, 0u, b, a, c, p);
    u16 r = lo_term(s, LO_RIGHT, c, b);
    p = lo_rw(s, p, s->lr.turn, lo_term(s, 0u, a, r), a);
    p = lr_out(s, 1u, a, b, c, p);
  } else if (why >= LR_ASSOC) {
    p = lr_transfer(s, a, b, c, why, depth);
  } else if (why >= LR_LAST) {
    int l = lr_derive(s, a, b, t, depth + 1u);
    int r = lo_prove(s, t, c, 1u, depth + 1u);
    p = lo_via(s, 1u, lo_term(s, LO_MUL, a, b), t, c, l, r);
  } else {
    u32 q = why < LR_SECOND;
    u16 x = q ? a : b;
    int l = lo_prove(s, x, t, 0u, depth + 1u);
    int r = lr_derive(s, q ? t : a, q ? b : t, c, depth + 1u);
    r = lr_in(s, q, q ? t : a, q ? b : t, c, r);
    p = lo_via(s, 0u, x, t, lr_div(s, q, a, b, c), l, r);
    p = lr_out(s, q, a, b, c, p);
  }
  d->proof[a][b][c] = (u16)p;
  return p;
}

static int lr_recover(LoState *s, u16 w, u16 y, u16 i, u32 depth) {
  LoTerm k = s->term[i];
  u32 q = k.op == LO_LEFT;
  u16 x = q ? k.b : k.a;
  u16 j = lo_term(s, 1u, x, y);
  int h = lo_prove(s, x, y, 1u, depth + 1u);
  h = lo_rw(s, h, -abs(s->law[1][LO_COMM]), j, y);
  u16 inner = lr_div(s, 1u - q, j, j, x);
  int e = lo_inst(s, s->lr.project[q], j, lr_div(s, q, inner, inner, x));
  u16 outer = lr_div(s, q, i, i, x);
  e = lo_rw(s, e, h, j, outer);
  e = lo_rw(s, e, h, y, outer);
  int p = lr_derive(s, q ? w : i, q ? i : w, x, depth + 1u);
  p = lr_in(s, q, q ? w : i, q ? i : w, x, p);
  return lo_rw(s, p, e, lo_term(s, 0u, w, y), w);
}

static int lr_prove(LoState *s, u16 x, u16 y, u16 why, u32 depth) {
  if (why == LO_LR_MUL) {
    return lr_derive(s, s->term[x].a, s->term[x].b, y, depth + 1u);
  }
  if (why == LO_LR_LUNIT || why == LO_LR_RUNIT) {
    u32 q = why == LO_LR_RUNIT;
    u16 e = s->lr.unit[q];
    int p = lr_derive(s, q ? x : e, q ? e : x, y, depth + 1u);
    return lo_rw(s, p, -s->lr.id[q], lo_term(s, 1u, y, x), y);
  }
  if (why >= LO_LR_STABLE && why < LO_PRODUCT_BOUND) {
    u32 q = (why - LO_LR_STABLE) / LR_N;
    u16 t = (why - LO_LR_STABLE) % LR_N;
    int p = lr_derive(s, q ? x : t, q ? t : x, t, depth + 1u);
    p = lr_in(s, q, q ? x : t, q ? t : x, t, p);
    return lo_rw(s, p, s->lr.stable[q], lo_term(s, 0u, x, y), x);
  }
  if (why >= LO_LR_PROJECT && why < LO_PRODUCT_BOUND) {
    return lr_recover(s, x, y, why - LO_LR_PROJECT, depth);
  }
  if (why >= LO_PRODUCT_BOUND) {
    u16 j = why - LO_PRODUCT_BOUND;
    u32 q = s->term[j].op == LO_RIGHT;
    LoTerm t = s->term[x];
    int p = lo_prove(s, q ? t.a : t.b, j, 0u, depth + 1u);
    return lr_out(s, q, t.a, t.b, y, p);
  }
  LoTerm l = s->term[y];
  u32 q = l.op == LO_RIGHT;
  u16 a = q ? x : l.a, b = q ? l.b : x, c = q ? l.a : l.b;
  int p = why == LO_LR_LEFT || why == LO_LR_RIGHT ?
          lr_derive(s, a, b, c, depth + 1u) :
          lo_prove(s, why - LO_RESIDUAL_BOUND, c, 1u, depth + 1u);
  return lr_in(s, q, a, b, c, p);
}
