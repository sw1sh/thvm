// Solve for the factor set of an abelian extension of a small quotient.
// A normalized f has no entries on the axes. Each remaining coordinate
// is an unknown over F2 or F3. A row stores its positive and negative
// coefficients separately (over F2 the negative mask is always empty).
enum { EXT_B = 16, EXT_K = 16, EXT_COLS = 2 * (EXT_B - 1) * (EXT_B - 1),
       EXT_WORDS = (EXT_COLS + 63) / 64 };

typedef struct {
  u64 pos[EXT_WORDS], neg[EXT_WORDS];
} FmbExtRow;

typedef struct {
  u32 b, k, cycle, dim, prime, action, cols, words, rank;
  u8  sum[EXT_B][EXT_B], minus[EXT_B], half[EXT_B];
  u8  map[EXT_B][EXT_K], dual[EXT_B][EXT_K];
  FmbExtRow basis[EXT_COLS];
} FmbExtensionSpace;

fn u8 fmb_ext_add(const FmbExtensionSpace *p, u8 x, u8 y) {
  return p->prime == 2u ? (u8)(x ^ y) : (u8)((x + y) % 3u);
}

fn u8 fmb_ext_neg(const FmbExtensionSpace *p, u8 x) {
  return p->prime == 2u || !x ? x : (u8)(3u - x);
}

fn u32 fmb_ext_cell(const FmbExtensionSpace *p, u32 x, u32 y) {
  return ((x - 1u) * (p->b - 1u) + y - 1u) * p->dim;
}

static void fmb_ext_include(const FmbExtensionSpace *p, FmbExtRow *r, u32 x, u32 y, u8 v) {
  if (!x || !y || !v) {
    return;
  }
  u32 j = fmb_ext_cell(p, x, y);
  u32 i = j >> 6u, k = j & 63u;
  if (p->prime == 2u) {
    r->pos[i] ^= (u64)v << k;
    if (k + p->dim > 64u) {
      r->pos[i + 1u] ^= (u64)v >> (64u - k);
    }
    return;
  }
  u64 bit = 1ull << k;
  u64 *a = v == 1u ? r->pos : r->neg;
  u64 *b = v == 1u ? r->neg : r->pos;
  if (a[i] & bit) {
    a[i] ^= bit;
    b[i] |= bit;
  } else if (b[i] & bit) {
    b[i] ^= bit;
  } else {
    a[i] |= bit;
  }
}

// Return the first free pivot, or -1 for a linear consequence. The
// nonzero row is normalized to have a leading coefficient of one.
static int fmb_ext_reduce(FmbExtensionSpace *p, FmbExtRow *r) {
  for (u32 i = 0; i < p->words; i++) {
    while (r->pos[i] | r->neg[i]) {
      u32 k = (u32)__builtin_ctzll(r->pos[i] | r->neg[i]);
      u32 col = 64u * i + k;
      if (r->neg[i] & (1ull << k)) {
        for (u32 j = i; j < p->words; j++) {
          u64 tmp = r->neg[j];
          r->neg[j] = r->pos[j];
          r->pos[j] = tmp;
        }
      }
      FmbExtRow *b = &p->basis[col];
      if (!b->pos[i]) {
        return (int)col;
      }
      if (p->prime == 2u) {
        for (u32 j = i; j < p->words; j++) {
          r->pos[j] ^= b->pos[j];
        }
      } else {
        for (u32 j = i; j < p->words; j++) {
          u64 a = r->pos[j], c = r->neg[j], d = b->pos[j], e = b->neg[j];
          u64 zero = ~(a | c), empty = ~(d | e);
          r->pos[j] = (a & empty) | (zero & e) | (c & d);
          r->neg[j] = (c & empty) | (zero & d) | (a & e);
        }
      }
    }
  }
  return -1;
}

static void fmb_ext_solve(const FmbExtensionSpace *p, int pivot, u8 *f) {
  u8 z[EXT_COLS] = {0};
  for (u32 i = p->cols; i-- > 0u;) {
    const FmbExtRow *r = &p->basis[i];
    if (!(r->pos[i >> 6u] & (1ull << (i & 63u)))) {
      continue;
    }
    int t = (int)i == pivot;
    for (u32 j = i + 1u; j < p->cols; j++) {
      u64 bit = 1ull << (j & 63u);
      if (r->pos[j >> 6u] & bit) {
        t -= z[j];
      } else if (r->neg[j >> 6u] & bit) {
        t += z[j];
      }
    }
    int q = (int)p->prime;
    z[i] = (u8)((t % q + q) % q);
  }
  for (u32 i = 0; i < p->cols; i += p->dim) {
    u32 a = 0u;
    for (u32 j = 0u; j < p->dim; j++) {
      a |= (u32)z[i + j] << j;
    }
    f[i / p->dim] = (u8)a;
  }
}

// Evaluate quotient terms once. Pull a single output coordinate back
// through the tape, accumulating coefficients at each factor-set cell.
static void fmb_ext_quotient(const FmbExtensionSpace *p, const FmbEquation *e, u8 *v) {
  for (u32 j = 0; j < e->count; j++) {
    FmbAlgNode t = e->node[j];
    u8 x = v[t.a], y = v[t.b];
    u8 *out = v + ALG_VARS + j;
    switch (t.op) {
      case Q_MUL:   *out = p->sum[x][y];           break;
      case Q_LEFT:  *out = p->sum[p->minus[x]][y]; break;
      case Q_RIGHT: *out = p->sum[x][p->minus[y]]; break;
      case Q_ROOT:  *out = p->half[x];             break;
      default:      *out = 0u;                     break;
    }
  }
}

static int fmb_ext_row(const FmbExtensionSpace *p, const FmbEquation *e, const u8 *v,
                       u8 coordinate, FmbExtRow *r) {
  u8 w[ALG_VARS + ALG_OPS] = {0};
  w[e->lhs] = coordinate;
  w[e->rhs] = fmb_ext_add(p, w[e->rhs], fmb_ext_neg(p, coordinate));
  for (u32 j = e->count; j-- > 0u;) {
    u8 c = w[ALG_VARS + j];
    if (!c) {
      continue;
    }
    FmbAlgNode t = e->node[j];
    u8 x = v[t.a], y = v[t.b], z = v[ALG_VARS + j];
    u8 u, a, b;
    switch (t.op) {
      case Q_MUL:
        a = p->dual[y][c];
        b = c;
        fmb_ext_include(p, r, x, y, c);
        break;
      case Q_LEFT:
        a = fmb_ext_neg(p, p->dual[z][c]);
        b = c;
        fmb_ext_include(p, r, x, z, fmb_ext_neg(p, c));
        break;
      case Q_RIGHT:
        u = p->dual[p->minus[y]][c];
        a = u;
        b = fmb_ext_neg(p, u);
        fmb_ext_include(p, r, z, y, b);
        break;
      case Q_ROOT:
        // Halving in F3 is negation.
        a = fmb_ext_neg(p, c);
        b = 0u;
        fmb_ext_include(p, r, z, z, c);
        break;
      default:
        continue;
    }
    w[t.a] = fmb_ext_add(p, w[t.a], a);
    w[t.b] = fmb_ext_add(p, w[t.b], b);
  }
  for (u32 j = 0; j < e->vars; j++) {
    if (w[j]) {
      return 0;
    }
  }
  return 1;
}

// A law must hold for independent kernel coordinates on every variable.
// A nonzero free coefficient or a quotient mismatch separates a goal
// already at f=0. Otherwise look for a goal row outside the span.
static int fmb_ext_constraints(FmbQuasi *s, FmbExtensionSpace *p, const FmbEquation *e,
                               int goal, int *pivot) {
  u8 v[ALG_VARS + ALG_OPS] = {0};
  do {
    if ((++s->visits & 255u) == 0u && cli_fe_late()) {
      s->stopped = 1;
      return 0;
    }
    fmb_ext_quotient(p, e, v);
    if (v[e->lhs] != v[e->rhs]) {
      return goal;
    }
    for (u32 j = 0; j < p->dim; j++) {
      FmbExtRow r = {0};
      if (!fmb_ext_row(p, e, v, (u8)(1u << j), &r)) {
        return goal;
      }
      int col = fmb_ext_reduce(p, &r);
      if (col >= 0) {
        p->basis[col] = r;
        if (goal) {
          *pivot = col;
          return 1;
        }
        p->rank++;
      }
    }
  } while (fmb_alg_next(v, (1u << e->vars) - 1u, p->b));
  return !goal;
}

static int fmb_ext_candidate(FmbQuasi *s, FmbExtensionSpace *p) {
  int pivot = -1;
  p->rank = 0;
  memset(p->basis, 0, p->cols * sizeof(FmbExtRow));
  for (u32 j = 0; j < s->nax; j++) {
    if (!fmb_ext_constraints(s, p, &s->ax[j], 0, &pivot)) {
      return 0;
    }
  }
  if (!fmb_ext_constraints(s, p, &s->goal, 1, &pivot)) {
    return 0;
  }
  u8 f[EXT_B * EXT_B] = {0};
  fmb_ext_solve(p, pivot, f);
  u32 n = p->b * p->k;
  for (u32 i = 0; i < n; i++) {
    for (u32 j = 0; j < n; j++) {
      u32 x = i / p->k, y = j / p->k;
      u8 a = p->map[y][i % p->k];
      u8 b = (u8)(j % p->k);
      u8 cell = x && y ? f[fmb_ext_cell(p, x, y) / p->dim] : 0u;
      u8 c = fmb_ext_add(p, fmb_ext_add(p, a, b), cell);
      s->table[Q_MUL][i][j] = (u8)(p->sum[x][y] * p->k + c);
    }
  }
  if (fmb_trace()) {
    fprintf(stderr, "fmb extension quotient=%u cycle=%u kernel=%u action=%u rank=%u/%u pivot=%d\n",
            p->b, p->cycle, p->k, p->action, p->rank, p->cols, pivot);
  }
  return fmb_q_candidate(s, n);
}

// Try a cyclic unipotent action and the two dual actions by shears.
// All maps act on the right, with (x,a)*(y,b)=(x+y, R(y)a+b+f(x,y)).
static u32 fmb_ext_map(const FmbExtensionSpace *p, u32 y, u32 a) {
  u32 lo = y % p->cycle, hi = y / p->cycle;
  switch (p->action) {
    case 1:
      for (u32 j = 0; j < lo; j++) {
        a ^= a << 1u;
      }
      break;
    case 2:
      a ^= (hi & a & 1u) << 1u;
      break;
    case 3:
      a ^= (a & 1u) * (((lo & 1u) << 1u) | ((hi & 1u) << 2u));
      break;
    case 4:
      a ^= ((lo & 1u) & (a >> 1u)) ^ ((hi & 1u) & (a >> 2u));
      break;
  }
  return a & (p->k - 1u);
}

static void fmb_ext_prepare(FmbExtensionSpace *p) {
  u32 m = p->cycle;
  p->cols = (p->b - 1u) * (p->b - 1u) * p->dim;
  p->words = (p->cols + 63u) / 64u;
  for (u32 x = 0; x < p->b; x++) {
    for (u32 y = 0; y < p->b; y++) {
      u32 hi = p->prime == 2u ? (x / m) ^ (y / m) : (x / m + y / m) % (p->b / m);
      u32 z = hi * m + (x + y) % m;
      p->sum[x][y] = (u8)z;
      if (!z) {
        p->minus[x] = (u8)y;
      }
      if (x == y) {
        p->half[z] = (u8)x;
      }
    }
    for (u32 a = 0; a < p->k; a++) {
      if (!p->action) {
        p->map[x][a] = p->dual[x][a] = (u8)a;
        continue;
      }
      p->map[x][a] = (u8)fmb_ext_map(p, x, a);
      u32 dual = 0u;
      for (u32 j = 0; j < p->dim; j++) {
        u32 v = fmb_ext_map(p, x, 1u << j);
        dual |= (u32)__builtin_parity(a & v) << j;
      }
      p->dual[x][a] = (u8)dual;
    }
  }
}

static int fmb_ext_search(FmbQuasi *s, FmbExtensionSpace *p) {
  if (!fmb_q_has(s, Q_ROOT)) {
    p->prime = 2u;
    for (u32 n = 4u; n <= FMB_MAX_N && !s->stopped; n *= 2u) {
      for (p->k = 2u, p->dim = 1u; p->k < n && p->k <= EXT_K; p->k *= 2u, p->dim++) {
        p->b = n / p->k;
        if (p->b > EXT_B) {
          continue;
        }
        for (p->cycle = 2u; p->cycle <= p->b; p->cycle *= 2u) {
          for (p->action = 0; p->action <= 4u && !s->stopped; p->action++) {
            if ((p->action && p->dim < 2u) ||
                (p->action == 1u && p->cycle < p->dim) ||
                (p->action >= 2u && p->cycle == p->b) ||
                (p->action >= 3u && p->dim < 3u)) {
              continue;
            }
            fmb_ext_prepare(p);
            if (fmb_ext_candidate(s, p)) {
              return 1;
            }
          }
        }
      }
    }
  }
  p->prime = p->k = 3u;
  p->dim = 1u;
  p->action = 0u;
  for (p->b = 3u; p->b <= EXT_B && !s->stopped; p->b += 2u) {
    for (p->cycle = 3u; p->cycle <= p->b && !s->stopped; p->cycle += 2u) {
      if (p->b % p->cycle) {
        continue;
      }
      fmb_ext_prepare(p);
      if (fmb_ext_candidate(s, p)) {
        return 1;
      }
    }
  }
  return 0;
}

static int fmb_extension(FmbQuasi *s) {
  if (!fmb_q_has(s, Q_UNIT) || s->stopped || cli_fe_late()) {
    return 0;
  }
  FmbExtensionSpace *p = calloc(1u, sizeof(*p));
  int found = p && fmb_ext_search(s, p);
  free(p);
  return found;
}
