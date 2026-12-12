// First-order logic with Boolean terms (FOOL), restricted to closed
// quantification over $o. Values are 0, 1 or -1 for unsupported input.
// Inspect both branches even when the first one decides the result.
enum { PC_TXF_VARS = 8, PC_TXF_DEPTH = 32, PC_TXF_VISITS = 16384 };

typedef struct {
  const I10Name *vars[PC_TXF_VARS];
  int            n, bits, left;
} PcTxfBool;

static int pc_txf_eval(PcTxfBool *env, const I10Form *f, int depth);

static int pc_txf_term(PcTxfBool *env, const I10Term *term, int depth) {
  if (!term || term->nargs || term->fun) {
    return -1;
  }
  if (term->fool == I10X_FORM && !term->var) {
    return pc_txf_eval(env, term->form, depth);
  }
  if (term->fool == I10X_PLAIN && term->var) {
    for (int i = 0; i < env->n; i++) {
      if (env->vars[i] == term->var) {
        return (env->bits >> i) & 1;
      }
    }
  }
  return -1;
}

static int pc_txf_quantify(PcTxfBool *env, const I10Form *f, int depth) {
  int mark = env->n, saved = env->bits;
  if (f->vs.n < 1 || f->vs.n > PC_TXF_VARS - mark || f->n != 1) {
    return -1;
  }
  for (int i = 0; i < f->vs.n; i++) {
    const I10Name *v = f->vs.v[i];
    if (v->ty || !v->sort || strcmp(v->sort, "$o")) {
      return -1;
    }
    for (int j = 0; j < env->n; j++) {
      if (!strcmp(v->base, env->vars[j]->base)) {
        return -1;
      }
    }
    env->vars[env->n++] = v;
  }
  int all = f->kind == I10F_ALL;
  int result = all;
  for (int assignment = 0; assignment < (1 << f->vs.n); assignment++) {
    env->bits = saved | (assignment << mark);
    int val = pc_txf_eval(env, f->k[0], depth + 1);
    if (val < 0) {
      return -1;
    }
    result = all ? result && val : result || val;
  }
  env->bits = saved;
  env->n = mark;
  return result;
}

static int pc_txf_eval(PcTxfBool *env, const I10Form *f, int depth) {
  if (!f || depth >= PC_TXF_DEPTH || --env->left < 0) {
    return -1;
  }
  switch (f->kind) {
    case I10F_ALL:
    case I10F_EX:
      return pc_txf_quantify(env, f, depth);
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      int x = pc_txf_term(env, a->l, depth + 1);
      if (x < 0) {
        return -1;
      }
      int y = a->eq ? pc_txf_term(env, a->r, depth + 1) : 1;
      return y < 0 ? -1 : (x == y) != f->lit->neg;
    }
    case I10F_NOT: {
      int x = pc_txf_eval(env, f->k[0], depth + 1);
      return x < 0 ? -1 : !x;
    }
    case I10F_AND:
    case I10F_OR: {
      int and_node = f->kind == I10F_AND;
      int result = and_node;
      for (int i = 0; i < f->n; i++) {
        int x = pc_txf_eval(env, f->k[i], depth + 1);
        if (x < 0) {
          return -1;
        }
        result = and_node ? result && x : result || x;
      }
      return result;
    }
    case I10F_EQUIV:
    case I10F_CONN: {
      if (f->n != 2 || (f->kind == I10F_CONN && f->conn != I10C_IMPLIES)) {
        return -1;
      }
      int x = pc_txf_eval(env, f->k[0], depth + 1);
      if (x < 0) {
        return -1;
      }
      int y = pc_txf_eval(env, f->k[1], depth + 1);
      return y < 0 ? -1 : f->kind == I10F_EQUIV ? x == y : !x || y;
    }
    default:
      return -1;
  }
}

static int pc_txf_boolean(const PcTffRecord *input) {
  PcTxfBool env = {.left = PC_TXF_VISITS};
  return !strchr(input->text, '\'') && pc_txf_eval(&env, input->formula, 0) == 1;
}
