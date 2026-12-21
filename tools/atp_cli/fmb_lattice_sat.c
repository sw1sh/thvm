// A larger finite lattice as a partial order with a meet and a join for
// every pair. Only ground the counterexample. Learn missing instances of
// the universal identities from the operation tables the solver returns.
typedef struct {
  Cdcl *sat;
  u32   n, rounds;
  int   ortho;
  u32   cell[2][LAT_SAT_N][LAT_SAT_N];
  u32   value[ALG_VARS + ALG_OPS];
} LatSat;

static int fmb_lat_choice(Cdcl *sat, u32 n, u32 *base) {
  CdclLit row[LAT_SAT_N];
  *base = sat->nvars;
  for (u32 j = 0u; j < n; j++) {
    u32 id = cdcl_new_var(sat);
    if (id == CDCL_NONE) {
      return 0;
    }
    row[j] = cdcl_lit(id, 0);
    for (u32 i = 0u; i < j; i++) {
      if (!cdcl_add_clause(sat, (CdclLit[]){row[i] ^ 1u, row[j] ^ 1u}, 2u)) {
        return 0;
      }
    }
  }
  return cdcl_add_clause(sat, row, n);
}

// a <= b iff meet(a,b) = a. Symmetric cells and single-valuedness
// already give antisymmetry.
fn CdclLit fmb_lat_le(const LatSat *p, u32 a, u32 b) {
  return cdcl_lit(p->cell[0][a][b] + a, 0);
}

// In an ortholattice x^1 is the complement of x. The join is the
// complement of the meet of the complements and needs no SAT cells.
fn u32 fmb_lat_id(const LatSat *p, u32 op, u32 a, u32 b, u32 v) {
  if (p->ortho && op) {
    return p->cell[0][a ^ 1u][b ^ 1u] + (v ^ 1u);
  }
  return p->cell[op][a][b] + v;
}

static int fmb_lat_bounds(LatSat *p) {
  Cdcl *sat = p->sat;
  u32 n = p->n;
  for (u32 a = 0u; a < n; a++) {
    for (u32 b = 0u; b <= a; b++) {
      for (u32 op = 0u; op < (p->ortho ? 1u : 2u); op++) {
        if (!fmb_lat_choice(sat, n, &p->cell[op][a][b])) {
          return 0;
        }
        p->cell[op][b][a] = p->cell[op][a][b];
      }
    }
  }
  for (u32 a = 0u; a < n; a++) {
    if (cli_fe_late() || !cdcl_add_clause(sat, (CdclLit[]){fmb_lat_le(p, a, a)}, 1u)) {
      return 0;
    }
    if (p->ortho &&
        (!cdcl_add_clause(sat, (CdclLit[]){fmb_lat_le(p, 0u, a)}, 1u) ||
         !cdcl_add_clause(sat, (CdclLit[]){cdcl_lit(p->cell[0][a][a ^ 1u], 0)}, 1u))) {
      return 0;
    }
    for (u32 b = 0u; b < n; b++) {
      CdclLit le = fmb_lat_le(p, a, b);
      CdclLit join = cdcl_lit(fmb_lat_id(p, 1u, a, b, b), 0);
      if (!cdcl_add_clause(sat, (CdclLit[]){le ^ 1u, join}, 2u) ||
          !cdcl_add_clause(sat, (CdclLit[]){join ^ 1u, le}, 2u)) {
        return 0;
      }
      for (u32 c = 0u; c < n; c++) {
        CdclLit trans[] = {le ^ 1u, fmb_lat_le(p, b, c) ^ 1u, fmb_lat_le(p, a, c)};
        if (!cdcl_add_clause(sat, trans, 3u)) {
          return 0;
        }
        if (a <= b || c == a || c == b) {
          continue;
        }
        CdclLit m = cdcl_lit(p->cell[0][a][b] + c, 1);
        CdclLit j = cdcl_lit(fmb_lat_id(p, 1u, a, b, c), 1);
        if (!cdcl_add_clause(sat, (CdclLit[]){m, fmb_lat_le(p, c, a)}, 2u) ||
            !cdcl_add_clause(sat, (CdclLit[]){m, fmb_lat_le(p, c, b)}, 2u) ||
            (!p->ortho && (!cdcl_add_clause(sat, (CdclLit[]){j, fmb_lat_le(p, a, c)}, 2u) ||
                           !cdcl_add_clause(sat, (CdclLit[]){j, fmb_lat_le(p, b, c)}, 2u)))) {
          return 0;
        }
        // Every lower bound is below the meet, and dually for the join.
        for (u32 d = 0u; d < n; d++) {
          CdclLit meet[] = {m, fmb_lat_le(p, d, a) ^ 1u, fmb_lat_le(p, d, b) ^ 1u,
                            fmb_lat_le(p, d, c)};
          CdclLit upper[] = {j, fmb_lat_le(p, a, d) ^ 1u, fmb_lat_le(p, b, d) ^ 1u,
                             fmb_lat_le(p, c, d)};
          if (!cdcl_add_clause(sat, meet, 4u) ||
              (!p->ortho && !cdcl_add_clause(sat, upper, 4u))) {
            return 0;
          }
        }
      }
    }
  }
  return 1;
}

// Name goal subterms in evaluation order and break symmetry by the
// order of first use. Unused variable slots receive no cells.
static int fmb_lat_separate(LatSat *p, const FmbEquation *e) {
  Cdcl *sat = p->sat;
  u32 n = p->n;
  for (u32 i = 0u; i < ALG_VARS + e->count; i++) {
    if (cli_fe_late()) {
      return 0;
    }
    if (i >= e->vars && i < ALG_VARS) {
      continue;
    }
    if (!fmb_lat_choice(sat, n, &p->value[i])) {
      return 0;
    }
    // Reserve bottom and top. Introduce a new pair by its even side.
    for (u32 j = p->ortho ? 3u : 1u; j < n; j++) {
      u32 prev = p->ortho ? (j - 1u) & ~1u : j - 1u;
      CdclLit first[ALG_VARS + ALG_OPS + 1u];
      u32 m = 0u;
      first[m++] = cdcl_lit(p->value[i] + j, 1);
      for (u32 k = 0u; k < i; k++) {
        if (k < e->vars || k >= ALG_VARS) {
          first[m++] = cdcl_lit(p->value[k] + prev, 0);
        }
      }
      if (!cdcl_add_clause(sat, first, m)) {
        return 0;
      }
    }
    if (i < ALG_VARS) {
      if (p->ortho) {
        CdclLit fixed = cdcl_lit(p->value[i] + 2u * (i + 1u), 0);
        if (!cdcl_add_clause(sat, &fixed, 1u)) {
          return 0;
        }
        continue;
      }
      // Larger counterexamples often need independent generators.
      if (!cdcl_add_clause(sat, (CdclLit[]){cdcl_lit(p->value[i] + i, 0)}, 1u)) {
        return 0;
      }
      for (u32 j = 0u; j < i; j++) {
        if (!cdcl_add_clause(sat, (CdclLit[]){fmb_lat_le(p, i, j) ^ 1u}, 1u) ||
            !cdcl_add_clause(sat, (CdclLit[]){fmb_lat_le(p, j, i) ^ 1u}, 1u)) {
          return 0;
        }
      }
      continue;
    }
    FmbAlgNode t = e->node[i - ALG_VARS];
    if (t.op >= LAT_LOW) {
      if (!cdcl_add_clause(sat, (CdclLit[]){cdcl_lit(p->value[i] + t.op - LAT_LOW, 0)}, 1u)) {
        return 0;
      }
      continue;
    }
    if (t.op == LAT_COMP) {
      for (u32 a = 0u; a < n; a++) {
        CdclLit dual[] = {cdcl_lit(p->value[t.a] + a, 1),
                          cdcl_lit(p->value[i] + (a ^ 1u), 0)};
        if (!cdcl_add_clause(sat, dual, 2u)) {
          return 0;
        }
      }
      continue;
    }
    for (u32 a = 0u; a < n; a++) {
      for (u32 b = 0u; b < n; b++) {
        for (u32 v = 0u; v < n; v++) {
          CdclLit apply[] = {cdcl_lit(p->value[t.a] + a, 1), cdcl_lit(p->value[t.b] + b, 1),
                             cdcl_lit(p->value[i] + v, 1), cdcl_lit(fmb_lat_id(p, t.op, a, b, v), 0)};
          CdclLit back[] = {apply[0], apply[1], apply[2] ^ 1u, apply[3] ^ 1u};
          if (!cdcl_add_clause(sat, apply, 4u) || !cdcl_add_clause(sat, back, 4u)) {
            return 0;
          }
        }
      }
    }
  }
  for (u32 i = 0u; i < n; i++) {
    CdclLit diff[] = {cdcl_lit(p->value[e->lhs] + i, 1), cdcl_lit(p->value[e->rhs] + i, 1)};
    if (!cdcl_add_clause(sat, diff, 2u)) {
      return 0;
    }
  }
  return 1;
}

static u8 fmb_lat_read(const LatSat *p, u32 base) {
  for (u32 i = 0u; i < p->n; i++) {
    if (p->sat->model[base + i] == 1) {
      return (u8)i;
    }
  }
  return 0u;
}

static int fmb_lat_sat_poll(void *arg) {
  (void)arg;
  return cli_fe_late();
}

// Keep the values of the proper subterms in this assignment. The last
// operation must produce the value of the opposite side. Constrain its
// result directly instead of excluding only the observed wrong value.
static int fmb_lat_learn(LatSat *p, LatSearch *s, const FmbEquation *e) {
  enum { BATCH = 32 };
  u8 seen[2][LAT_SAT_N][LAT_SAT_N] = {0};
  u32 bad = 0u;
  u8  v[ALG_VARS + ALG_OPS] = {0};
  do {
    if ((++s->visits & 4095u) == 0u && cli_fe_late()) {
      s->stopped = 1;
      return -1;
    }
    if (!fmb_lat_eval(s, e, v)) {
      continue;
    }
    CdclLit forbid[ALG_OPS + 1u];
    u32 root = ALG_VARS + e->count - 1u;
    u32 other = root == e->lhs ? e->rhs : e->lhs;
    u32 count = 0u;
    int fresh = 0;
    for (u32 k = 0u; k < e->count; k++) {
      FmbAlgNode t = e->node[k];
      u32 a = v[t.a], b = v[t.b];
      if (t.op >= LAT_COMP || a == b) {
        continue;
      }
      fresh |= !seen[t.op][a][b];
      seen[t.op][a][b] = seen[t.op][b][a] = 1u;
      int final = ALG_VARS + k == root;
      u32 result = final ? v[other] : v[ALG_VARS + k];
      forbid[count++] = cdcl_lit(fmb_lat_id(p, t.op, a, b, result), !final);
    }
    if (!bad || fresh) {
      if (!cdcl_add_clause(p->sat, forbid, count)) {
        return -1;
      }
      if (++bad == BATCH) {
        break;
      }
    }
  } while (fmb_alg_next(v, (1u << e->vars) - 1u, s->n));
  return (int)bad;
}

static void fmb_lat_release(LatSat *p) {
  cdcl_free(p->sat);
  p->sat = NULL;
}

static int fmb_lat_prepare_ex(LatSat *p, const FmbEquation *goal, u32 n, int ortho) {
  if (goal->vars > n || n > LAT_SAT_N || n == 0u ||
      (ortho && ((n & 1u) || 2u * (1u + goal->vars) > n))) {
    return 0;
  }
  *p = (LatSat){.sat = fmb_cdcl_new(), .n = n, .ortho = ortho};
  if (p->sat == NULL) {
    return 0;
  }
  p->sat->poll = fmb_lat_sat_poll;
  p->sat->mem_limit = (u64)48u << 20;
  if (!fmb_lat_bounds(p) || !fmb_lat_separate(p, goal)) {
    fmb_lat_release(p);
    return 0;
  }
  return 1;
}

static int fmb_lat_prepare(LatSat *p, const FmbEquation *goal, u32 n) {
  return fmb_lat_prepare_ex(p, goal, n, 0);
}

// Resume with the same cells and clauses after the opening probe. The
// solver does not retain references into the term heap or the FMB state.
static int fmb_lat_sat(LatSat *p, LatSearch *s) {
  u32 n = p->n;
  s->n = n;
  int ok = 0;
  while (p->rounds < 512u && !cli_fe_late() && cdcl_solve(p->sat, NULL, 0u, 10000u) == 1) {
    p->rounds++;
    for (u32 op = 0u; op < 2u; op++) {
      for (u32 a = 0u; a < n; a++) {
        for (u32 b = 0u; b < n; b++) {
          s->table[op][a][b] = p->ortho && op
              ? (u8)(fmb_lat_read(p, p->cell[0][a ^ 1u][b ^ 1u]) ^ 1u)
              : fmb_lat_read(p, p->cell[op][a][b]);
        }
      }
    }
    if (p->ortho) {
      for (u32 a = 0; a < n; a++) {
        s->table[LAT_COMP][a][a] = (u8)(a ^ 1u);
        s->table[LAT_LOW][a][a] = 0u;
        s->table[LAT_HIGH][a][a] = 1u;
      }
    }
    u32 i = 0u;
    for (; i < s->nax; i++) {
      int learned = fmb_lat_learn(p, s, &s->ax[i]);
      if (learned) {
        if (learned < 0) {
          s->stopped = 1;
        }
        break;
      }
    }
    if (s->stopped) {
      break;
    }
    if (i == s->nax) {
      for (u32 k = 0u; k < s->goal.vars; k++) {
        s->witness[k] = fmb_lat_read(p, p->value[k]);
      }
      ok = 1;
      break;
    }
  }
  if (fmb_trace()) {
    fprintf(stderr, "fmb lattice sat size %u rounds %u conflicts %llu candidate %d\n",
            n, p->rounds, (unsigned long long)p->sat->conflicts, ok);
  }
  return ok;
}
