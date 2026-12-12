// The printer has already replaced the original arithmetic literal by
// $true. Recompute it over exact fractions without the folding engine.
static int pc_tff_fold_number(const char *text, TaNum *value) {
  const char *p = text + (*text == '-' || *text == '+');
  size_t whole = strspn(p, "0123456789");
  if (!whole || (whole > 1 && *p == '0')) {
    return 0;
  }
  p += whole;
  if (*p == '.' || *p == '/') {
    if (*p == '/' && p[1] == '0') {
      return 0;
    }
    p++;
    if (!*p) {
      return 0;
    }
    p += strspn(p, "0123456789");
  }
  return !*p && ta_parse(text, value);
}

static int pc_tff_fold_binary(int op, TaNum a, TaNum b, TaNum *value) {
  ta_i128 x, y, d;
  if (a.s != b.s || !ta_mul_ok(a.d, b.d, &d)) {
    return 0;
  }
  switch (op) {
    case TA_PROD:
      return ta_mul_ok(a.n, b.n, &x) && ta_make(a.s, x, d, value);
    case TA_SUM:
    case TA_DIFF:
      // Each product has magnitude at most 2^124, leaving room for the sum.
      return ta_mul_ok(a.n, b.d, &x) && ta_mul_ok(b.n, a.d, &y) &&
             ta_make(a.s, op == TA_SUM ? x + y : x - y, d, value);
    default:
      return 0;
  }
}

static int pc_tff_fold_term(const I10Term *term, TaNum *value, int depth, int *remaining) {
  if (!term || term->var || term->fool != I10X_PLAIN || !term->fun || term->fun->pred ||
      term->nargs != term->fun->arity || depth >= 12 || --*remaining < 0) {
    return 0;
  }
  const char *name = term->fun->name->base;
  if (!term->nargs) {
    return *name == '\x01' && pc_tff_fold_number(name + 1, value);
  }
  int op = pc_tff_ring_op(term);
  TaNum a, b;
  if (op < 0 || term->nargs != k_ta_op[op].arity ||
      !pc_tff_fold_term(term->args[0], &a, depth + 1, remaining)) {
    return 0;
  }
  if (op == TA_NEG) {
    return ta_make(a.s, -a.n, a.d, value);
  }
  return term->nargs == 2 && pc_tff_fold_term(term->args[1], &b, depth + 1, remaining) &&
         pc_tff_fold_binary(op, a, b, value);
}

static int pc_tff_fold_true(const I10Form *form) {
  int negate = form->kind == I10F_NOT;
  if (negate) {
    form = form->k[0];
  }
  if (form->kind != I10F_LIT) {
    return 0;
  }
  const I10Atom *atom = form->lit->a;
  const I10Term *lhs = atom->l, *rhs = atom->r;
  int op = -1;
  if (!atom->eq) {
    if (lhs->var || lhs->fool != I10X_PLAIN || !lhs->fun || !lhs->fun->pred ||
        lhs->nargs != 2 || lhs->fun->arity != 2 || lhs->fun->name->base[0] != '\x03') {
      return 0;
    }
    op = ta_op_ix(lhs->fun->name->base + 1);
    rhs = lhs->args[1];
    lhs = lhs->args[0];
  }
  TaNum a, b;
  ta_i128 x, y;
  int remaining = 64;
  if (!pc_tff_fold_term(lhs, &a, 0, &remaining) || !pc_tff_fold_term(rhs, &b, 0, &remaining) ||
      a.s != b.s || !ta_mul_ok(a.n, b.d, &x) || !ta_mul_ok(b.n, a.d, &y)) {
    return 0;
  }
  int truth = x == y;
  if (!atom->eq) {
    switch (op) {
      case TA_LESS:
        truth = x < y;
        break;
      case TA_LESSEQ:
        truth = x <= y;
        break;
      case TA_GREATER:
        truth = x > y;
        break;
      case TA_GREATEREQ:
        truth = x >= y;
        break;
      default:
        return 0;
    }
  }
  return truth != (negate != form->lit->neg);
}

#include "pc_tff_scalar.c"
#include "pc_txf_boolean.c"

static int pc_tff_early_fold(int debug) {
  static const char *const rules[] = {"file", "negated_conjecture", "nnf_transformation",
                                      "skolemisation", "cnf_transformation", "evaluation"};
  static const char *const statuses[] = {NULL, "cth", "thm", "esa", "esa", "thm"};
  const PcTffRecord *input = pc_tff_inputs.v[0];
  if (!input->formula || input->source || input->role != PC_ROLE_CONJ ||
      !pc_tff_mixed_spelling(input)) {
    return 0;
  }
  const I10Form *f = input->formula;
  int boolean = (f->kind == I10F_ALL || f->kind == I10F_EX) && f->vs.n &&
                f->vs.v[0]->sort && !strcmp(f->vs.v[0]->sort, "$o");
  int identity = !boolean && f->kind == I10F_ALL;
  int valid = boolean ? pc_txf_boolean(input) :
              identity ? pc_tff_scalar_identity(f) : pc_tff_fold_true(f);
  if (!valid) {
    return 0;
  }
  const char *previous = NULL;
  for (int i = 0; i < 6; i++) {
    const PcTffRecord *step = pc_tff_steps.v[i];
    const PcGt *src = step->source;
    int role = i == 0 ? PC_ROLE_CONJ : i == 1 ? PC_ROLE_NEGCONJ : PC_ROLE_PLAIN;
    if (!step->formula || step->role != role || !pc_tff_mixed_spelling(step) ||
        !src || *src->b == '\'' || *src->e != ')' ||
        !(i == 0 ? i10_is_true(step->formula) : i10_is_false(step->formula))) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(step->name, ((PcTffRecord *)pc_tff_steps.v[j])->name)) {
        return 0;
      }
    }
    if (!i) {
      if (!pc_tff_scalar_file(src, input->name, identity)) {
        return 0;
      }
    } else {
      if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], rules[i], 0) ||
          *src->kid[0]->b == '\'') {
        return 0;
      }
      const PcGt *info = src->kid[1], *parents = src->kid[2];
      if (!pc_tff_status(info, statuses[i]) || info->nkid != 1 ||
          *info->kid[0]->b == '\'' || *info->kid[0]->kid[0]->b == '\'' ||
          !parents->is_list || parents->lossy || parents->nkid != 1 ||
          !pc_tff_gt(parents->kid[0], previous, 0)) {
        return 0;
      }
    }
    previous = step->name;
    if (debug) {
      fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=VALID\n", step->name,
              !i && identity ? "theory_normalization" : rules[i]);
    }
  }
  if (debug) {
    const char *profile = boolean ? "Boolean quantifiers" : identity ? "scalar identity" : "ground fold";
    fprintf(stderr, "PCDBG typed %s verified: 6 records\n", profile);
  }
  return 1;
}
