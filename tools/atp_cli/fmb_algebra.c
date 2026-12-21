// Compact expression tapes and table publication for finite algebras.
// Slots [0,vars) are variables in a law or constants in a ground goal.
enum { ALG_VARS = 4, ALG_OPS = 64, ALG_EQNS = 24 };

typedef struct {
  u8 op, a, b;
} FmbAlgNode;

typedef struct {
  u32     label[ALG_VARS];
  FmbAlgNode node[ALG_OPS];
  u8      count, vars, lhs, rhs;
} FmbEquation;

static int fmb_alg_slot(FmbEquation *e, Term t) {
  for (u8 i = 0; i < e->vars; i++) {
    if (e->label[i] == term_ext(t)) {
      return i;
    }
  }
  if (e->vars >= ALG_VARS) {
    return -1;
  }
  e->label[e->vars] = term_ext(t);
  return e->vars++;
}

static int fmb_alg_node(FmbEquation *e, u8 f, int a, int b) {
  if (a < 0 || b < 0) {
    return -1;
  }
  for (u8 i = 0; i < e->count; i++) {
    FmbAlgNode v = e->node[i];
    if (v.op == f && v.a == a && v.b == b) {
      return ALG_VARS + i;
    }
  }
  if (e->count == ALG_OPS) {
    return -1;
  }
  e->node[e->count] = (FmbAlgNode){f, (u8)a, (u8)b};
  return ALG_VARS + e->count++;
}

fn int fmb_alg_next(u8 *v, u32 slots, u32 n) {
  u32 bits = slots;
  while (bits) {
    u32 k = (u32)__builtin_ctz(bits);
    if (++v[k] < n) {
      break;
    }
    v[k] = 0u;
    bits &= bits - 1u;
  }
  return bits != 0u;
}

static void fmb_alg_begin(void) {
  fmb_reset();
  g_fmb_typed = 0;
  g_fmb_claimed = 0;
}

static int fmb_alg_put(u32 lab, u32 arity, const u8 *table, u32 stride, u32 n) {
  u32 rows = arity == 2u ? n : 1u;
  u32 cols = arity ? n : 1u;
  u32 id = fmb_sym(lab, arity, 0);
  if (g_fmb.sym[id].val != NULL) {
    return 0;
  }
  u32 *val = malloc(rows * cols * sizeof(u32));
  if (val == NULL) {
    return 0;
  }
  g_fmb.sym[id].val = val;
  for (u32 i = 0; i < rows; i++) {
    for (u32 j = 0; j < cols; j++) {
      val[i * cols + j] = table[i * stride + j];
    }
  }
  return 1;
}

static int fmb_alg_finish(const char *text, u32 n, int complete) {
  if (complete) {
    fmb_claim_tables(text, n);
  }
  int claimed = g_fmb_claimed;
  fmb_reset();
  free(g_fmb_pure);
  g_fmb_pure = NULL;
  g_fmb_pure_n = 0;
  return claimed;
}
