// Ground order reasoning for unit lattice equations. The search records
// justifications for x <= y. Certificates expand them to ordinary rewrites.
enum {
  LO_GROUND = 384, LO_FRONT = 64, LO_TERMS = 4096, LO_MAP = 8192,
  LO_FACTS = 256, LO_ASSIGNMENTS = 131072, LO_STEPS = 8192, LO_LEMMA = 32768
};
enum { LR_MAP_PRODUCT = 2, LR_MAP_LEFT, LR_MAP_RIGHT, LR_MAP_PAIR, LR_MAP_ATOM };
enum { LO_IDEM, LO_COMM, LO_ASSOC, LO_ABS, LO_LAWS };
enum {
  LO_SELF = 1, LO_PROJ, LO_INJ, LO_MEET, LO_JOIN, LO_VIA,
  LO_RESIDUAL_BOUND = 1024, LO_LR_LEFT = 1536, LO_LR_RIGHT, LO_LR_PROJECT, LO_LR_STABLE = 1664,
  LO_PRODUCT_BOUND = 2048, LO_LR_MUL = 2560, LO_LR_LUNIT, LO_LR_RUNIT,
  LO_RA_NEG = 4096, LO_RA_CONVERSE, LO_RA_PRODUCT, LO_RA_APP, LO_FACT = 32768
};

typedef struct {
  u32 op;
  u16 a, b;
} LoTerm;

typedef struct {
  u16 x, y;
} LoPair;

typedef struct {
  u64 below, above;
} LoBounds;

// These tags are local to the proof builder. Constant leaves use their label plus two.
enum { LO_UNARY = 0x10000000u, LO_BINARY = 0x20000000u };
enum { LO_COMP = 0x7ffffff0u, LO_COND, LO_PAIR, LO_VAR, LO_MUL, LO_LEFT, LO_RIGHT, LO_CONVERSE };

typedef struct {
  u32 cond, outer, f;
  int row[2], test, unique, split;
  LoPair pending[LO_FACTS];
  u32 count, calls;
} LoComplement;

typedef struct {
  u16 a, b;
  int p, q, negative;
  char *clause;
} LoInference;

enum { LO_KEEP = 32768 };
typedef struct {
  LoTerm term[LO_KEEP + 1];
  u16 node[2 * LO_KEEP], proof[2 * LO_STEPS];
  u32 definitions, bytes;
  u32 n;
  LoInference row[LO_STEPS + 1];
  u16 live[LO_STEPS + 1];
} LoTrace;

typedef struct {
  LoTrace *trace;
  u16 saved[LO_TERMS];
  LoComplement lc;
  struct RaState *ra;
  u32 converse;
  struct {
    u32 label[3];
    int in[2], out[2], id[2], assoc, project[2];
    int stable[2], turn, inverse[2], exchange;
    int split, map[LR_MAP_ATOM][2], final;
    u32 kind;
    u16 unit[2];
    struct LrDiagram *rel;
  } lr;
  u32 op[LAT_SYMBOLS];
  int law[2][LO_LAWS], goal_row, row[ALG_EQNS];
  FmbEquation goal, extra[ALG_EQNS];
  u32 nextra;
  LoTerm term[LO_TERMS];
  u16 map[LO_MAP], slot[LO_TERMS];
  int expanded[ALG_EQNS + 2], mixed;
  u8 abs_order[ALG_EQNS + 2];
  u32 n;
  LoPair goal_pair, fact[LO_FACTS];
  int source[LO_FACTS];
  u16 resolved[LO_FACTS];
  u32 nf, tried;
  LoBounds bound[LO_FRONT];
  u64 known[LO_FRONT], binary[2];
  u16 why[LO_GROUND][LO_GROUND];
  LoPair queue[LO_GROUND * LO_GROUND];
  u32 head, tail, indexed;
  u16 parent[LO_GROUND], next[2 * LO_GROUND];
  u64 up[LO_GROUND][(LO_GROUND + 63) / 64], down[LO_GROUND][(LO_GROUND + 63) / 64];
  FILE *fp;
  u32 steps, printed;
  u16 proof[2][LO_GROUND][LO_GROUND];
  double end;
  int stop;
} LoState;

static u32 lo_app(u32 op) {
  switch (op & ~(u32)EXT_MASK) {
    case LO_UNARY: return 1u;
    case LO_BINARY: return 2u;
    default: return 0u;
  }
}

static u32 lo_arity(u32 op) {
  switch (op) {
    case 0u: case 1u: case LO_COND: case LO_PAIR: case LO_MUL: case LO_LEFT: case LO_RIGHT: return 2u;
    case LO_COMP: case LO_CONVERSE: return 1u;
    default: return lo_app(op);
  }
}

static int lo_late(LoState *s) {
  if (!s->stop && (cli_wall_now() >= s->end || embedded_abort_requested())) {
    s->stop = 1;
  }
  return s->stop;
}

// Keep the exact argument order, even for a commutative operation.
static int lo_pattern(FmbEquation *e, Term t, const u32 *op, int ground, u32 depth, u32 *left) {
  if (!*left || depth > ALG_OPS) {
    return -1;
  }
  (*left)--;
  if (ground ? term_tag(t) == TAG_CTR && term_ctr_n(t) == 0u : term_tag(t) == TAG_FVR) {
    return fmb_alg_slot(e, t);
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) != 2u ||
      (term_ext(t) != op[0] && term_ext(t) != op[1])) {
    return -1;
  }
  int a = lo_pattern(e, term_ctr_at(t, 0u), op, ground, depth + 1u, left);
  int b = lo_pattern(e, term_ctr_at(t, 1u), op, ground, depth + 1u, left);
  return fmb_alg_node(e, term_ext(t) != op[0], a, b);
}

static int lo_binary(const FmbEquation *e, u8 t, u8 f, u8 a, u8 b) {
  if (t < ALG_VARS) {
    return 0;
  }
  FmbAlgNode u = e->node[t - ALG_VARS];
  return u.op == f && u.a == a && u.b == b;
}

// Variables are numbered in order of first occurrence on the input.
static int lo_basis(LoState *s, const FmbEquation *e, int row) {
  for (int rev = 0; rev < 2; rev++) {
    u8 l = rev ? e->rhs : e->lhs;
    u8 r = rev ? e->lhs : e->rhs;
    if (l < ALG_VARS) {
      continue;
    }
    FmbAlgNode v = e->node[l - ALG_VARS];
    u8 f = v.op;
    int law;
    if (v.a == 0u && v.b == 0u && r == 0u) {
      law = LO_IDEM;
    } else if (v.a == 0u && v.b == 1u && lo_binary(e, r, f, 1u, 0u)) {
      law = LO_COMM;
    } else if (e->vars == 2u && r < 2u && (v.a == r || v.b == r)) {
      u8 t = v.a == r ? v.b : v.a;
      if (lo_binary(e, t, 1u - f, r, 1u - r)) {
        s->abs_order[row] = v.b == r;
      } else if (lo_binary(e, t, 1u - f, 1u - r, r)) {
        s->abs_order[row] = 2u | (v.b == r);
      } else {
        continue;
      }
      law = LO_ABS;
    } else if (v.b == 2u && lo_binary(e, v.a, f, 0u, 1u) && r >= ALG_VARS) {
      FmbAlgNode w = e->node[r - ALG_VARS];
      if (w.op != f || w.a != 0u || !lo_binary(e, w.b, f, 1u, 2u)) {
        continue;
      }
      law = LO_ASSOC;
    } else {
      continue;
    }
    s->law[f][law] = rev ? -row : row;
    return 1;
  }
  return 0;
}

static int lo_compile(LoState *s, FolClause **clauses, int count) {
  if (!g_prov_on || g_prov_cnf == NULL || g_prov_ncnf != count || count > ALG_EQNS + 1) {
    return 0;
  }
  for (int i = 0; i < count; i++) {
    FolLit lit = clauses[i]->lits[0];
    FmbEquation e = {0};
    u32 left = 256u;
    int a = lo_pattern(&e, term_ctr_at(lit.atom, 0u), s->op, lit.sign, 0u, &left);
    int b = lo_pattern(&e, term_ctr_at(lit.atom, 1u), s->op, lit.sign, 0u, &left);
    char *text = prov_clause_text(clauses[i]);
    int same = text && g_prov_cnf[i].text && !strcmp(text, g_prov_cnf[i].text);
    embedded_free(text);
    if (!same) {
      return 0;
    }
    if (a < 0 || b < 0) {
      s->mixed = 1;
      continue;
    }
    e.lhs = (u8)a;
    e.rhs = (u8)b;
    if (lit.sign) {
      s->goal = e;
      s->goal_row = i + 1;
    } else if (!lo_basis(s, &e, i + 1)) {
      s->row[s->nextra] = i + 1;
      s->extra[s->nextra++] = e;
    }
  }
  for (u32 f = 0u; f < 2u; f++) {
    for (u32 k = 0u; k < LO_LAWS; k++) {
      if (k != LO_IDEM && !s->law[f][k]) {
        return 0;
      }
    }
  }
  return 1;
}

static u32 lo_hash(u32 op, u16 a, u16 b) {
  return op * 0x9e3779b9u + a * 0x31a32au + b * 0x210debu;
}

static u16 lo_term(LoState *s, u32 op, u16 a, u16 b) {
  u32 h = lo_hash(op, a, b) & (LO_MAP - 1u);
  while (s->map[h]) {
    u16 i = s->map[h] - 1u;
    LoTerm t = s->term[i];
    if (t.op == op && t.a == a && t.b == b) {
      return i;
    }
    h = (h + 1u) & (LO_MAP - 1u);
  }
  if (s->n == LO_TERMS) {
    s->stop = 1;
    return 0u;
  }
  s->saved[s->n] = 0u;
  s->term[s->n] = (LoTerm){op, a, b};
  s->slot[s->n] = (u16)h;
  s->map[h] = s->n + 1u;
  return (u16)s->n++;
}

static LoPair lo_apply(LoState *s, const FmbEquation *e, const u8 *args) {
  u16 v[ALG_VARS + ALG_OPS];
  for (u8 i = 0u; i < e->vars; i++) {
    v[i] = args ? args[i] : lo_term(s, e->label[i] + 2u, 0u, 0u);
  }
  for (u8 i = 0u; i < e->count; i++) {
    FmbAlgNode t = e->node[i];
    v[ALG_VARS + i] = lo_term(s, t.op, v[t.a], v[t.b]);
  }
  return (LoPair){v[e->lhs], v[e->rhs]};
}

static void lo_add(LoState *s, u16 x, u16 y, u16 reason) {
  if (!s->why[x][y]) {
    s->why[x][y] = reason;
    s->up[x][y >> 6u] |= 1ull << (y & 63u);
    s->down[y][x >> 6u] |= 1ull << (x & 63u);
    s->queue[s->tail++] = (LoPair){x, y};
  }
}

static int lo_decided(const LoState *s) {
  LoPair g = s->goal_pair;
  return s->why[g.x][g.y] && s->why[g.y][g.x];
}

// Close the finite diagram under transitivity, greatest lower bounds
// and least upper bounds. Every reason points to earlier edges only.
static int lo_close(LoState *s) {
  if (s->n > LO_GROUND || lo_late(s)) {
    return 0;
  }
  // A new operation can use bounds discovered before it was present.
  // Register its two arguments and seed any already known common bounds.
  for (u16 i = s->indexed; i < s->n; i++) {
    LoTerm t = s->term[i];
    lo_add(s, i, i, LO_SELF);
    if (t.op >= 2u) {
      continue;
    }
    s->next[2u * i] = s->parent[t.a];
    s->parent[t.a] = 2u * i + 1u;
    s->next[2u * i + 1u] = s->parent[t.b];
    s->parent[t.b] = 2u * i + 2u;
    if (t.op == 0u) {
      lo_add(s, i, t.a, LO_PROJ);
      lo_add(s, i, t.b, LO_PROJ);
    } else {
      lo_add(s, t.a, i, LO_INJ);
      lo_add(s, t.b, i, LO_INJ);
    }
    for (u16 j = 0u; j < s->indexed; j++) {
      if (t.op == 0u && s->why[j][t.a] && s->why[j][t.b]) {
        lo_add(s, j, i, LO_MEET);
      } else if (t.op == 1u && s->why[t.a][j] && s->why[t.b][j]) {
        lo_add(s, i, j, LO_JOIN);
      }
    }
  }
  s->indexed = s->n;
  for (u16 i = 0u; i < s->nf; i++) {
    LoPair e = s->fact[i];
    lo_add(s, e.x, e.y, LO_FACT + i);
    lo_add(s, e.y, e.x, LO_FACT + i);
  }
  u32 words = (s->n + 63u) >> 6u;
  while (s->head < s->tail && !lo_decided(s)) {
    if (!(s->head & 255u) && lo_late(s)) {
      return 0;
    }
    LoPair p = s->queue[s->head++];
    u16 x = p.x, y = p.y;
    // Only joins containing x and meets containing y gain a new bound.
    for (u16 k = s->parent[x]; k; k = s->next[k - 1u]) {
      u16 i = (k - 1u) >> 1u;
      LoTerm t = s->term[i];
      if (t.op == 1u && s->why[(k & 1u) ? t.b : t.a][y]) {
        lo_add(s, i, y, LO_JOIN);
      }
    }
    for (u16 k = s->parent[y]; k; k = s->next[k - 1u]) {
      u16 i = (k - 1u) >> 1u;
      LoTerm t = s->term[i];
      if (t.op == 0u && s->why[x][(k & 1u) ? t.b : t.a]) {
        lo_add(s, x, i, LO_MEET);
      }
    }
    for (u32 j = 0u; j < words; j++) {
      u64 m = s->up[y][j] & ~s->up[x][j];
      for (; m; m &= m - 1u) {
        u16 z = 64u * j + (u32)__builtin_ctzll(m);
        lo_add(s, x, z, LO_VIA + y);
      }
      m = s->down[x][j] & ~s->down[y][j];
      for (; m; m &= m - 1u) {
        u16 z = 64u * j + (u32)__builtin_ctzll(m);
        lo_add(s, z, y, LO_VIA + x);
      }
    }
  }
  return lo_decided(s);
}

// The upper bounds of a meet contain both upper sets. Close their
// union under meets. Each inserted meet brings along all its known
// upper bounds, including any found by earlier law instances. Dualize
// for the lower bounds of a join.
static LoBounds lo_compare(const LoState *s, u8 op, LoBounds a, LoBounds b) {
  u64 mask = op ? a.below | b.below : a.above | b.above;
  u64 prev;
  do {
    prev = mask;
    for (u64 m = s->binary[op] & ~mask; m; m &= m - 1u) {
      u32 i = (u32)__builtin_ctzll(m);
      LoTerm t = s->term[i];
      if ((mask >> t.a) & (mask >> t.b) & 1u) {
        mask |= op ? s->bound[i].below : s->bound[i].above;
      }
    }
  } while (mask != prev);
  return op ? (LoBounds){mask, a.above & b.above}
            : (LoBounds){a.below & b.below, mask};
}

static int lo_improves(LoState *s, LoBounds a, LoBounds b) {
  int changed = 0;
  for (u64 m = a.below; m; m &= m - 1u) {
    u32 i = (u32)__builtin_ctzll(m);
    if (b.above & ~s->known[i]) {
      s->known[i] |= b.above;
      changed = 1;
    }
  }
  return changed;
}

static void lo_instances(LoState *s, u32 count, const u8 *domain, int extend) {
  for (u32 j = 0u; j < s->nextra; j++) {
    const FmbEquation *e = &s->extra[j];
    u8 next[ALG_VARS] = {0};
    do {
      if (s->tried >= LO_ASSIGNMENTS || s->nf >= LO_FACTS || s->n + e->count > LO_GROUND) {
        return;
      }
      if (!(s->tried++ & 255u) && lo_late(s)) {
        return;
      }
      LoBounds v[ALG_VARS + ALG_OPS];
      u8 args[ALG_VARS];
      for (u8 i = 0u; i < e->vars; i++) {
        args[i] = domain ? domain[next[i]] : next[i];
        v[i] = s->bound[args[i]];
      }
      for (u8 i = 0u; i < e->count; i++) {
        FmbAlgNode t = e->node[i];
        v[ALG_VARS + i] = lo_compare(s, t.op, v[t.a], v[t.b]);
      }
      LoBounds l = v[e->lhs], r = v[e->rhs];
      int keep = lo_improves(s, l, r);
      keep |= lo_improves(s, r, l);
      if (extend && s->n + e->count <= LO_FRONT &&
          (l.below != r.below || l.above != r.above)) {
        u64 goals = (1ull << s->goal_pair.x) | (1ull << s->goal_pair.y);
        keep |= (((l.below & l.above) | (r.below & r.above)) & goals) != 0u;
      }
      if (keep) {
        s->source[s->nf] = s->row[j];
        s->fact[s->nf++] = lo_apply(s, e, args);
      }
    } while (fmb_alg_next(next, (1u << e->vars) - 1u, count));
  }
}

static void lo_bounds(LoState *s, u32 front) {
  u64 mask = front == LO_FRONT ? ~0ull : (1ull << front) - 1u;
  s->binary[0] = s->binary[1] = 0u;
  for (u32 i = 0u; i < front; i++) {
    u32 op = s->term[i].op;
    if (op < 2u) {
      s->binary[op] |= 1ull << i;
    }
    s->bound[i] = (LoBounds){s->down[i][0] & mask, s->up[i][0] & mask};
    s->known[i] = s->bound[i].above;
  }
}

// Omit one operand of a nested meet or join. Lift the projection
// through the goal so the new term is available in its actual context.
static void lo_project(LoState *s, u32 count) {
  for (u32 i = s->goal.vars; i < count; i++) {
    LoTerm t = s->term[i];
    for (u32 side = 0u; side < 2u; side++) {
      LoTerm u = s->term[side ? t.b : t.a];
      if (u.op != t.op) {
        continue;
      }
      for (u32 k = 0u; k < 2u && s->n + count - i <= LO_FRONT; k++) {
        u16 image[LO_FRONT];
        for (u16 j = 0u; j < i; j++) {
          image[j] = j;
        }
        u16 x = k ? u.b : u.a;
        image[i] = lo_term(s, t.op, side ? t.a : x, side ? x : t.b);
        for (u32 j = i + 1u; j < count; j++) {
          LoTerm p = s->term[j];
          image[j] = lo_term(s, p.op, image[p.a], image[p.b]);
        }
      }
    }
  }
}

// For x <= y + z the terms y * (x + z) and z + (x * y) may be
// comparable by a further identity. If the second term and x * y
// are already represented, add the first as a comparison target.
// Do the same for the dual order. No comparison is assumed here.
static u32 lo_intervals(LoState *s, u32 base, u8 *domain) {
  u64 selected = 0u;
  u32 n = s->n;
  for (u32 i = s->goal.vars; i < n; i++) {
    u32 op = s->term[i].op;
    LoBounds x = s->bound[i];
    u64 peers = (op ? x.below : x.above) & s->binary[1u - op];
    for (; peers; peers &= peers - 1u) {
      LoTerm t = s->term[__builtin_ctzll(peers)];
      u64 args = (1ull << t.a) | (1ull << t.b);
      if (args & (x.below | x.above)) {
        continue;
      }
      for (u32 k = 0u; k < 2u && s->n + 2u <= LO_FRONT; k++) {
        u16 y = k ? t.b : t.a, z = k ? t.a : t.b;
        LoBounds u = lo_compare(s, op, x, s->bound[y]);
        if (!(u.above & u.below)) {
          continue;
        }
        LoBounds v = lo_compare(s, 1u - op, u, s->bound[z]);
        if (v.above & v.below) {
          lo_term(s, op, y, lo_term(s, 1u - op, i, z));
          selected |= args | (1ull << i);
        }
      }
    }
  }
  // Projected terms participate in a separate round with the
  // constants, keeping the original substitution domain intact.
  u32 size = 0u;
  for (u32 i = 0u; i < s->goal.vars; i++) {
    domain[size++] = i;
  }
  for (u32 i = base; i < n; i++) {
    if ((selected >> i) & 1u) {
      domain[size++] = i;
    }
  }
  return size;
}

static int lo_search(LoState *s) {
  s->goal_pair = lo_apply(s, &s->goal, NULL);
  u32 count = s->n;
  if (count > LO_FRONT) {
    return 0;
  }
  if (lo_close(s)) {
    return 1;
  }
  if (!s->nextra || s->stop) {
    return 0;
  }
  // An intermediate inequality can use the join of the factors of
  // a goal meet, or dually the meet of the summands of a goal join.
  // Compare against these terms without enlarging the substitutions.
  if (count + 2u <= LO_FRONT) {
    for (u32 side = 0u; side < 2u; side++) {
      LoTerm t = s->term[side ? s->goal_pair.y : s->goal_pair.x];
      if (t.op < 2u) {
        lo_term(s, 1u - t.op, t.a, t.b);
      }
    }
    if (s->n > count && lo_close(s)) {
      return 1;
    }
  }
  u8 projected[LO_FRONT];
  u32 size = 0u, base = s->n;
  lo_project(s, count);
  if (s->n > base) {
    if (lo_close(s)) {
      return 1;
    }
    lo_bounds(s, s->n);
    size = lo_intervals(s, base, projected);
    if (lo_close(s)) {
      return 1;
    }
  }
  u32 front = s->n;
  lo_bounds(s, front);
  lo_instances(s, s->goal.vars, NULL, 0);
  if (s->nf && lo_close(s)) {
    return 1;
  }
  // A new comparison can make a previously inert instance productive.
  while (!s->stop && s->tried < LO_ASSIGNMENTS) {
    u32 before = s->nf;
    lo_bounds(s, front);
    lo_instances(s, count, NULL, 0);
    if (size > s->goal.vars) {
      lo_instances(s, size, projected, 0);
    }
    if (s->nf == before) {
      break;
    }
    if (lo_close(s)) {
      return 1;
    }
  }
  // An equation touching the goal can expose the missing term of a
  // second substitution. Add those terms to the comparison masks once.
  if (s->stop || s->n >= LO_FRONT || s->tried >= LO_ASSIGNMENTS) {
    return 0;
  }
  u32 before = s->nf;
  lo_instances(s, count, NULL, 1);
  if (s->nf > before && lo_close(s)) {
    return 1;
  }
  if (s->stop || s->n == front || s->n > LO_FRONT) {
    return 0;
  }
  lo_bounds(s, s->n);
  before = s->nf;
  lo_instances(s, count, NULL, 0);
  return s->nf > before && lo_close(s);
}

static u32 lo_label(const LoState *s, u32 op) {
  switch (op) {
    case LO_COND: return s->lc.cond;
    case LO_COMP: return s->op[LAT_COMP];
    case LO_CONVERSE: return s->converse;
    case LO_MUL: case LO_LEFT: case LO_RIGHT: return s->lr.label[op - LO_MUL];
    case 0u: case 1u: return s->op[op];
    default: return lo_app(op) ? op & EXT_MASK : op - 2u;
  }
}

static void lo_print(LoState *s, const LoTerm *terms, u16 t) {
  if (s->stop || ++s->printed > (1u << 20u) || (!(s->printed & 1023u) && lo_late(s))) {
    s->stop = 1;
    return;
  }
  LoTerm u = terms[t];
  if (u.op == LO_VAR) {
    fprintf(s->fp, "X%u", u.a);
    return;
  }
  char name[PC_NAME + 16];
  if (!prov_sym_name(lo_label(s, u.op), name, sizeof name)) {
    s->stop = 1;
    return;
  }
  fputs(name, s->fp);
  if (u.op == LO_COND) {
    for (u32 j = 0u; j < 2u; j++) {
      LoTerm pair = terms[j ? u.b : u.a];
      fputc(j ? ',' : '(', s->fp);
      lo_print(s, terms, pair.a);
      fputc(',', s->fp);
      lo_print(s, terms, pair.b);
    }
    fputc(')', s->fp);
  } else if (u.op == LO_COMP || u.op == LO_CONVERSE || lo_app(u.op) == 1u) {
    fputc('(', s->fp);
    lo_print(s, terms, u.a);
    fputc(')', s->fp);
  } else if (u.op < 2u || (u.op >= LO_MUL && u.op <= LO_RIGHT) || lo_app(u.op) == 2u) {
    fputc('(', s->fp);
    lo_print(s, terms, u.a);
    fputc(',', s->fp);
    lo_print(s, terms, u.b);
    fputc(')', s->fp);
  }
}

// A negative parent refers to an original clause c(-parent-1).
// Positive parents are the earlier steps of this certificate.
static void lo_ref(FILE *fp, int id) {
  if (id < 0) {
    fprintf(fp, "c%d", -id - 1);
  } else {
    fprintf(fp, "lo%d", id);
  }
}

static int lo_emit(LoState *s, LoInference r) {
  int p = r.p, q = r.q;
  if (!p || s->stop || s->steps == LO_STEPS ||
      (!(s->steps & 31u) && (lo_late(s) || ftell(s->fp) > (8 << 20))) ||
      (p < 0 && !prov_emit_input(s->fp, -p - 1)) ||
      (q < 0 && !prov_emit_input(s->fp, -q - 1))) {
    s->stop = 1;
    return 0;
  }
  fprintf(s->fp, "cnf(lo%u, plain, ", ++s->steps);
  if (r.clause) {
    fputs(r.clause, s->fp);
  } else {
    lo_print(s, s->trace->term, r.a);
    fputs(r.negative ? " != " : " = ", s->fp);
    lo_print(s, s->trace->term, r.b);
  }
  fprintf(s->fp, ", inference(%s, [status(thm)], [", q ? "rw" : "instantiate");
  lo_ref(s->fp, p);
  if (q) {
    fputs(", ", s->fp);
    lo_ref(s->fp, q);
  }
  fputs("])).\n", s->fp);
  return (int)s->steps;
}

#include "lattice_trace.c"

static int lo_source(const LoState *s, int row) {
  if (row >= LO_LEMMA) {
    return row - LO_LEMMA;
  }
  return s->expanded[row] ? s->expanded[row] : -row;
}

static int lo_inst(LoState *s, int row, u16 a, u16 b) {
  int src = lo_source(s, abs(row));
  return row > 0 ? lo_step(s, a, b, src, 0, 0) : lo_step(s, b, a, src, 0, 0);
}

static int lo_rw(LoState *s, int p, int q, u16 a, u16 b) {
  return lo_step(s, a, b, p, q, 0);
}

// Normalize both operand orders once per absorption law. Keep the
// input equation's direction for later instantiation.
static int lo_abs_rule(LoState *s, u32 f) {
  int row = s->law[f][LO_ABS];
  u8 order = row >= LO_LEMMA ? 0u : s->abs_order[abs(row)];
  if (order && !s->expanded[abs(row)]) {
    u16 x = lo_term(s, LO_VAR, 0u, 0u), y = lo_term(s, LO_VAR, 1u, 0u);
    u16 t = lo_term(s, 1u - f, x, y);
    int p = -abs(row);
    if (order & 2u) {
      u16 u = order & 1u ? lo_term(s, f, t, x) : lo_term(s, f, x, t);
      p = lo_rw(s, p, lo_source(s, abs(s->law[1u - f][LO_COMM])), row > 0 ? u : x, row > 0 ? x : u);
    }
    if (order & 1u) {
      u16 u = lo_term(s, f, x, t);
      p = lo_rw(s, p, lo_source(s, abs(s->law[f][LO_COMM])), row > 0 ? u : x, row > 0 ? x : u);
    }
    s->expanded[abs(row)] = p;
  }
  return lo_source(s, abs(row));
}

// Derive f(a,g(a,b)) = a by absorption, commuting inside if needed.
static int lo_absorb(LoState *s, u32 f, u16 a, u16 b, int swap) {
  u16 t = lo_term(s, 1u - f, a, b);
  lo_abs_rule(s, f);
  int p = lo_inst(s, s->law[f][LO_ABS], lo_term(s, f, a, t), a);
  if (swap) {
    t = lo_term(s, 1u - f, b, a);
    p = lo_rw(s, p, lo_source(s, abs(s->law[1u - f][LO_COMM])), lo_term(s, f, a, t), a);
  }
  return p;
}

// f(x,g(x,f(x,x))) = x contracts to f(x,x) = x by the other absorption.
static int lo_idem(LoState *s, u32 f, u16 x) {
  u16 xx = lo_term(s, f, x, x);
  if (s->law[f][LO_IDEM]) {
    return lo_inst(s, s->law[f][LO_IDEM], xx, x);
  }
  int p = lo_absorb(s, f, x, xx, 0);
  return lo_rw(s, p, lo_abs_rule(s, 1u - f), xx, x);
}

static int lc_derive(LoState *s, LoPair eq, u32 depth);
static int lr_prove(LoState *s, u16 x, u16 y, u16 why, u32 depth);
static int ra_prove(LoState *s, u16 x, u16 y, u16 why, u32 depth);

static int lo_via(LoState *s, u32 f, u16 x, u16 z, u16 y, int l, int r) {
  u16 a = f ? y : x, b = f ? x : y;
  u16 az = lo_term(s, f, a, z);
  u16 zb = lo_term(s, f, z, b);
  int p = lo_rw(s, f ? r : l, f ? l : r, lo_term(s, f, a, zb), a);
  p = lo_rw(s, p, lo_source(s, abs(s->law[f][LO_ASSOC])), lo_term(s, f, az, b), a);
  return lo_rw(s, p, f ? r : l, lo_term(s, f, a, b), a);
}

static int lo_convert(LoState *s, u32 f, u16 x, u16 y, int q) {
  u16 a = f ? y : x, b = f ? x : y;
  int p = lo_absorb(s, f, a, b, 1);
  return lo_rw(s, p, q, lo_term(s, f, a, b), a);
}

// The same x <= y can be cited as meet(x,y) = x or join(y,x) = y.
// The two directions are dual, including their transitivity steps.
static int lo_prove(LoState *s, u16 x, u16 y, u32 f, u32 depth) {
  if (s->proof[f][x][y] || s->stop) {
    return s->proof[f][x][y];
  }
  u16 why = s->why[x][y];
  if (!why || depth > 256u) {
    s->stop = 1;
    return 0;
  }
  u16 a = f ? y : x, b = f ? x : y;
  u16 ab = lo_term(s, f, a, b);
  int assoc = lo_source(s, abs(s->law[f][LO_ASSOC]));
  int p;
  if (why == LO_SELF) {
    p = lo_idem(s, f, a);
  } else if (why >= LO_FACT) {
    u32 i = why - LO_FACT;
    LoPair e = s->fact[i];
    int q = s->resolved[i];
    if (!q) {
      if (s->source[i] >= LO_LEMMA) {
        q = lo_step(s, e.x, e.y, s->source[i] - LO_LEMMA, 0, 0);
      } else if (!s->source[i]) {
        q = lc_derive(s, e, depth + 1u);
      } else {
        q = lo_inst(s, s->source[i], e.x, e.y);
      }
      s->resolved[i] = (u16)q;
    }
    p = lo_idem(s, f, a);
    p = lo_rw(s, p, q, ab, a);
  } else if (why >= LO_RESIDUAL_BOUND && f == (u32)(why >= LO_PRODUCT_BOUND)) {
    p = why >= LO_RA_NEG ? ra_prove(s, x, y, why, depth) : lr_prove(s, x, y, why, depth);
  } else if (why >= LO_VIA && why < LO_RESIDUAL_BOUND) {
    u16 z = why - LO_VIA;
    int l = lo_prove(s, x, z, f, depth + 1u);
    int r = lo_prove(s, z, y, f, depth + 1u);
    p = lo_via(s, f, x, z, y, l, r);
  } else if (why == (f ? LO_PROJ : LO_INJ)) {
    LoTerm t = s->term[b];
    p = lo_absorb(s, f, a, t.a == a ? t.b : t.a, t.a != a);
  } else if (why == (f ? LO_JOIN : LO_MEET)) {
    LoTerm t = s->term[b];
    int l = lo_prove(s, f ? t.a : x, f ? y : t.a, f, depth + 1u);
    int r = lo_prove(s, f ? t.b : x, f ? y : t.b, f, depth + 1u);
    u16 ac = lo_term(s, f, a, t.a);
    p = lo_rw(s, r, l, lo_term(s, f, ac, t.b), a);
    p = lo_rw(s, p, assoc, ab, a);
  } else {
    int q = lo_prove(s, x, y, 1u - f, depth + 1u);
    p = lo_convert(s, f, x, y, q);
  }
  s->proof[f][x][y] = (u16)p;
  return p;
}

static int lo_equal(LoState *s, u16 a, u16 b, u32 depth) {
  int p = lo_prove(s, b, a, 0u, depth);
  int q = lo_prove(s, a, b, 0u, depth);
  p = lo_rw(s, p, lo_source(s, abs(s->law[0][LO_COMM])), lo_term(s, 0u, a, b), b);
  return lo_rw(s, p, q, a, b);
}

static void lo_reset(LoState *s) {
  memset(s->map, 0, sizeof s->map);
  memset(s->why, 0, sizeof s->why);
  memset(s->parent, 0, sizeof s->parent);
  memset(s->up, 0, sizeof s->up);
  memset(s->down, 0, sizeof s->down);
  s->indexed = s->head = 0u;
  memset(s->proof, 0, sizeof s->proof);
  memset(s->resolved, 0, sizeof s->resolved);
  memset(s->expanded, 0, sizeof s->expanded);
  s->n = s->nf = s->tail = s->lc.count = s->lc.calls = 0u;
}

static void lo_fact(LoState *s, u16 a, u16 b, int row) {
  if (s->nf >= LO_FACTS) {
    s->stop = 1;
    return;
  }
  s->source[s->nf] = row;
  s->fact[s->nf++] = (LoPair){a, b};
}

#include "lattice_complement.c"
#include "lattice_definitions.c"
#include "lattice_residual.c"

static int lo_mixed(LoState *s, FolClause **clauses, int n) {
  if (s->lc.unique) {
    return lc_search(s, clauses, n);
  }
  if (lr_signature(s, clauses, n)) {
    return lr_search(s, clauses, n);
  }
  return ld_search(s, clauses, n);
}

static int lo_write(LoState *s, FolClause **clauses, int count, int mixed) {
  s->trace = embedded_calloc(1u, sizeof *s->trace);
  if (!s->trace) {
    return 0;
  }
  char *out = NULL;
  size_t len = 0u;
  s->fp = open_memstream(&out, &len);
  if (!s->fp) {
    return 0;
  }
  prov_reset_emitted();
  fprintf(s->fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
  if (mixed && !lo_mixed(s, clauses, count)) {
    fclose(s->fp);
    prov_reset_emitted();
    embedded_free_stream_buffer(out);
    return 0;
  }
  u16 x = s->goal_pair.x, y = s->goal_pair.y;
  int id;
  if (s->lr.final) {
    id = lo_step(s, y, y, lo_source(s, s->goal_row), s->lr.final, 1);
  } else {
    int p = lo_prove(s, x, y, 0u, 0u);
    int q = lo_prove(s, y, x, 0u, 0u);
    id = lo_step(s, lo_term(s, 0u, x, y), y, lo_source(s, s->goal_row), p, 1);
    id = lo_step(s, lo_term(s, 0u, y, x), y, id, lo_source(s, abs(s->law[0][LO_COMM])), 1);
    id = lo_step(s, y, y, id, q, 1);
  }
  id = lo_trace(s, id, clauses, count);
  fprintf(s->fp, "cnf(lo_end, plain, $false, inference(trivial_inequality_removal, "
                 "[status(thm)], [lo%d])).\n", id);
  fprintf(s->fp, "%% SZS output end Proof for %s\n", g_cli_probpath);
  int ok = !s->stop && !ferror(s->fp) && id;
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

static int lattice_order(FolClause **clauses, int count, const u32 *op, double end) {
  LoState *s = embedded_calloc(1u, sizeof *s);
  if (!s) {
    return 0;
  }
  s->op[0] = op[0];
  s->op[1] = op[1];
  s->end = end;
  int ok = 0;
  if (lo_compile(s, clauses, count)) {
    if (s->goal_row && lo_search(s)) {
      ok = lo_write(s, clauses, count, 0);
    } else if (!lo_late(s) && s->mixed) {
      lc_basis(s, clauses, count);
      ok = lo_write(s, clauses, count, 1);
    }
  }
  if (g_tptp_trace) {
    fprintf(stderr, "lattice order: %u substitutions, %u equations, %u comparisons, %u steps\n",
            s->tried, s->nf, s->tail, s->steps);
  }
  if (s->trace) {
    for (u32 i = 1u; i <= s->trace->definitions; i++) {
      if (s->trace->row[i].clause) {
        embedded_free(s->trace->row[i].clause);
      }
    }
    embedded_free(s->trace);
  }
  if (s->lr.rel) {
    embedded_free(s->lr.rel);
  }
  embedded_free(s);
  return ok;
}
