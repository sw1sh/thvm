// A small closed algebra acts on a second set of points. Internally
// a*b is left self-distributive. A right action uses the opposite law.
enum { ACT_BASE = 4, ACT_POINTS = 6, ACT_AFFINE = 10, ACT_EMPTY = 255 };
typedef enum { ACT_GENERAL, ACT_CYCLIC, ACT_PAIRED } FmbExtension;
typedef struct {
  u8 image[ACT_AFFINE][ACT_POINTS];
} FmbAction;

static int fmb_action_product(const FmbEquation *e, u8 term, int flip, u8 *a, u8 *b) {
  if (term < ALG_VARS) {
    return 0;
  }
  FmbAlgNode v = e->node[term - ALG_VARS];
  *a = flip ? v.b : v.a;
  *b = flip ? v.a : v.b;
  return 1;
}

// x*(y*z) = (x*y)*(x*z), in either orientation.
static int fmb_action_law(const FmbEquation *e, u8 lhs, u8 rhs, int flip) {
  u8 x, y, z, yz, xy, xz, a, b, c, d;
  return e->vars == 3u && e->count == 5u &&
         fmb_action_product(e, lhs, flip, &x, &yz) &&
         fmb_action_product(e, yz, flip, &y, &z) &&
         fmb_action_product(e, rhs, flip, &xy, &xz) &&
         fmb_action_product(e, xy, flip, &a, &b) &&
         fmb_action_product(e, xz, flip, &c, &d) &&
         x == a && x == c && y == b && z == d;
}

static int fmb_action_compile(LatSearch *s, FolClause **cls, int count, int *flip) {
  if (count < 3 || count > ALG_EQNS + 1 || fmb_input_refused()) {
    return 0;
  }
  int binary = 0, diagonal = 0, dist = 0, negative = 0;
  for (int i = 0; i < count; i++) {
    if (cls[i] == NULL || cls[i]->n_lits != 1u || !fol_atom_is_eq(cls[i]->lits[0].atom)) {
      return 0;
    }
    FolLit lit = cls[i]->lits[0];
    if (lit.sign && ++negative > 1) {
      return 0;
    }
    for (u32 j = 0; j < 2u; j++) {
      Term t = term_ctr_at(lit.atom, j);
      if (term_tag(t) == TAG_CTR && term_ctr_n(t) == 2u) {
        s->op[0] = term_ext(t);
        binary = 1;
      }
    }
  }
  if (!binary || !negative) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    FolLit lit = cls[i]->lits[0];
    FmbEquation *e = lit.sign ? &s->goal : &s->ax[s->nax++];
    int a = fmb_binary_term(e, term_ctr_at(lit.atom, 0u), s->op, 1u, lit.sign, 0u);
    int b = fmb_binary_term(e, term_ctr_at(lit.atom, 1u), s->op, 1u, lit.sign, 0u);
    if (a < 0 || b < 0) {
      return 0;
    }
    e->lhs = (u8)a;
    e->rhs = (u8)b;
    if (lit.sign) {
      continue;
    }
    diagonal |= e->vars == 1u && e->count == 1u && a != b;
    for (int side = 0; !dist && side < 2; side++) {
      if (fmb_action_law(e, e->lhs, e->rhs, side) || fmb_action_law(e, e->rhs, e->lhs, side)) {
        *flip = side;
        dist = 1;
      }
    }
  }
  if (!dist || !diagonal || s->goal.lhs == s->goal.rhs) {
    return 0;
  }
  if (*flip) {
    for (u32 i = 0; i <= s->nax; i++) {
      FmbEquation *e = i < s->nax ? &s->ax[i] : &s->goal;
      for (u32 j = 0; j < e->count; j++) {
        FmbAlgNode v = e->node[j];
        e->node[j] = (FmbAlgNode){0u, v.b, v.a};
      }
    }
  }
  return 1;
}

static int fmb_action_check(LatSearch *s, u32 n) {
  s->n = n;
  s->tried++;
  u8 v[ALG_VARS + ALG_OPS] = {0};
  if (!fmb_lat_diff(s, &s->goal, v, (1u << s->goal.vars) - 1u, 0u)) {
    return 0;
  }
  memcpy(s->witness, v, ALG_VARS);
  for (u32 i = 0; i < s->nax; i++) {
    if (fmb_lat_diff(s, &s->ax[i], v, (1u << s->ax[i].vars) - 1u, 0u) || s->stopped) {
      return 0;
    }
  }
  return 1;
}

// Add a copy of each outside point. A point p sends the base to its
// copy p', while p' acts as the identity. Both sets carry the original
// base action. The remaining images p*q' = h(p)' must commute with it.
static int fmb_action_pair(LatSearch *s, u32 base, const FmbAction *a, u32 m) {
  u8 (*t)[LAT_SAT_N] = s->table[0];
  u32 n = base + 2u * m;
  for (u32 i = 0; i < m; i++) {
    u32 p = base + i;
    for (u32 x = 0; x < base; x++) {
      t[x][p] = (u8)(base + a->image[x][i]);
      t[x][p + m] = (u8)(t[x][p] + m);
      t[p][x] = (u8)(p + m);
    }
    for (u32 x = 0; x < n; x++) {
      t[p + m][x] = (u8)x;
    }
    memset(t[p] + base, (int)p, m);
  }
  u8 h[ACT_POINTS] = {0};
  do {
    int ok = 1;
    for (u32 i = 0; i < m && ok; i++) {
      for (u32 x = 0; x < base; x++) {
        if (h[a->image[x][i]] != a->image[x][h[i]]) {
          ok = 0;
          break;
        }
      }
      memset(t[base + i] + base + m, (int)(base + m + h[i]), m);
    }
    if (ok && fmb_action_check(s, n)) {
      return 1;
    }
  } while (!s->stopped && fmb_alg_next(h, (1u << m) - 1u, m));
  return 0;
}

static int fmb_action_candidate(LatSearch *s, u32 base, const FmbAction *a, u32 points) {
  u8 (*t)[LAT_SAT_N] = s->table[0];
  s->n = base + points;
  for (u32 i = 0u; i < points; i++) {
    for (u32 j = 0u; j < base; j++) {
      t[j][base + i] = (u8)(base + a->image[j][i]);
    }
    memset(t[base + i], (int)(base + i), s->n);
  }
  return fmb_action_check(s, s->n);
}

// For x,y in the base and z outside, Lx(Ly(z)) = L(x*y)(Lx(z)).
// All other mixed instances follow from z*w = z for outside z.
static int fmb_action_close(const LatSearch *s, u32 base, FmbAction *a, u32 points) {
  int changed;
  do {
    changed = 0;
    for (u32 i = 0; i < points; i++) {
      for (u32 x = 0; x < base; x++) {
        u8 xi = a->image[x][i];
        if (xi == ACT_EMPTY) {
          continue;
        }
        for (u32 y = 0; y < base; y++) {
          u8 yi = a->image[y][i];
          if (yi == ACT_EMPTY) {
            continue;
          }
          u8 *p = &a->image[x][yi];
          u8 *q = &a->image[s->table[0][x][y]][xi];
          if (*p == *q) {
            continue;
          }
          if (*p == ACT_EMPTY) {
            *p = *q;
          } else if (*q == ACT_EMPTY) {
            *q = *p;
          } else {
            return 0;
          }
          changed = 1;
        }
      }
    }
  } while (changed);
  return 1;
}

// Translation of an affine base permutes the action rows cyclically
// while fixing the outside points. Keep the least rotation.
static int fmb_action_canonical(const FmbAction *a, u32 base, u32 points) {
  for (u32 shift = 1u; shift < base; shift++) {
    for (u32 i = 0u; i < base; i++) {
      int order = memcmp(a->image[(i + shift) % base], a->image[i], points);
      if (order < 0) {
        return 0;
      }
      if (order > 0) {
        break;
      }
    }
  }
  return 1;
}

static int fmb_action_extend(LatSearch *s, u32 base, FmbAction *a, u32 points, u32 cap,
                             FmbExtension kind) {
  if ((++s->branches & 255u) == 0u && cli_fe_late()) {
    s->stopped = 1;
    return 0;
  }
  if (!fmb_action_close(s, base, a, points)) {
    return 0;
  }
  for (u32 i = 0; i < points; i++) {
    for (u32 x = 0; x < base; x++) {
      if (a->image[x][i] != ACT_EMPTY) {
        continue;
      }
      // A single point generates the extension. Name the other points
      // by order of first use so there is only one fresh choice.
      for (u32 j = 0; j < points + (points < cap) && !s->stopped; j++) {
        FmbAction b = *a;
        b.image[x][i] = (u8)j;
        if (fmb_action_extend(s, base, &b, points + (j == points), cap, kind)) {
          return 1;
        }
      }
      return 0;
    }
  }
  if (points != cap || (kind != ACT_GENERAL && !fmb_action_canonical(a, base, points))) {
    return 0;
  }
  return kind == ACT_PAIRED ? fmb_action_pair(s, base, a, points)
                            : fmb_action_candidate(s, base, a, points);
}

// Enumerate idempotent bases with bijective left translations. Check
// distribution on the base before assigning any images of outside points.
static int fmb_action_base(LatSearch *s, u32 base, u32 row, u32 col, u32 used, u32 cap) {
  u8 (*t)[LAT_SAT_N] = s->table[0];
  if (row == base) {
    for (u32 x = 0; x < base; x++) {
      for (u32 y = 0; y < base; y++) {
        for (u32 z = 0; z < base; z++) {
          if (t[x][t[y][z]] != t[t[x][y]][t[x][z]]) {
            return 0;
          }
        }
      }
    }
    if (cap == 0u) {
      return fmb_action_candidate(s, base, NULL, 0u);
    }
    FmbAction a;
    memset(&a, ACT_EMPTY, sizeof(a));
    return fmb_action_extend(s, base, &a, 1u, cap, ACT_GENERAL);
  }
  if (col == base) {
    return fmb_action_base(s, base, row + 1u, 0u, 0u, cap);
  }
  for (u32 v = 0; v < base && !s->stopped; v++) {
    if ((row == col) != (row == v) || (used & (1u << v))) {
      continue;
    }
    t[row][col] = (u8)v;
    if (fmb_action_base(s, base, row, col + 1u, used | (1u << v), cap)) {
      return 1;
    }
  }
  return 0;
}

// Every x*y = x + q(y-x) modulo b is idempotent and self-distributive.
// Split the zero fibre by retaining a second preimage of zero whenever
// the right argument stays there. Test every law on the resulting table.
static int fmb_action_affine(LatSearch *s) {
  u8 (*t)[LAT_SAT_N] = s->table[0];
  for (u32 b = 2u; b <= ACT_AFFINE && !s->stopped; b++) {
    for (u32 q = 0; q < b && !s->stopped; q++) {
      u32 row = 0u, col = 0u;
      for (u32 x = 0; x < b; x++) {
        for (u32 y = 0; y < b; y++) {
          t[x][y] = (u8)((x + q * (b + y - x)) % b);
        }
        row |= 1u << t[0][x];
        col |= 1u << t[x][0];
        t[x][b] = t[x][0] ? t[x][0] : (u8)b;
        t[b][x] = t[0][x];
      }
      t[b][b] = (u8)b;
      if (fmb_action_check(s, b) || fmb_action_check(s, b + 1u)) {
        return 1;
      }
      // In an affine Latin base every row and column is a translate
      // of the first one. Each left translation acts on the extension.
      if ((row & col) == (1u << b) - 1u) {
        for (u32 m = 1u; m <= ACT_BASE && !s->stopped; m++) {
          FmbAction a;
          memset(&a, ACT_EMPTY, sizeof(a));
          if (m <= 2u && fmb_action_extend(s, b, &a, 1u, m, ACT_PAIRED)) {
            return 1;
          }
          if (b + m <= ACT_AFFINE &&
              fmb_action_extend(s, b, &a, 1u, m, ACT_CYCLIC)) {
            return 1;
          }
        }
      }
    }
  }
  return 0;
}

static int fmb_action_search(LatSearch *s) {
  for (u32 n = 2u; n <= ACT_BASE + ACT_POINTS && !s->stopped && !cli_fe_late(); n++) {
    for (u32 base = 1u; base <= ACT_BASE && base <= n && !s->stopped; base++) {
      if (n - base <= ACT_POINTS && fmb_action_base(s, base, 0u, 0u, 0u, n - base)) {
        return 1;
      }
    }
  }
  return 0;
}

static int fmb_action(FolClause **cls, int count, const char *text, double end) {
  LatSearch s = {0};
  int flip = 0;
  if (!fmb_action_compile(&s, cls, count, &flip)) {
    return -1;
  }
  double saved = g_cli_fe_deadline;
  g_cli_fe_deadline = end;
  int claimed = 0;
  int affine = !cli_fe_late() && fmb_action_affine(&s);
  if (affine || fmb_action_search(&s)) {
    if (flip) {
      for (u32 i = 0; i < s.n; i++) {
        for (u32 j = 0; j < i; j++) {
          u8 x = s.table[0][i][j];
          s.table[0][i][j] = s.table[0][j][i];
          s.table[0][j][i] = x;
        }
      }
    }
    claimed = fmb_binary_claim(&s, text, 1u);
  }
  g_cli_fe_deadline = saved;
  if (fmb_trace()) {
    fprintf(stderr, "fmb action size %u tried %llu nodes %llu affine=%d verified=%d\n", s.n,
            (unsigned long long)s.tried, (unsigned long long)s.branches, affine, claimed);
  }
  return claimed;
}
