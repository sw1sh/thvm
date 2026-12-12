static TnPoly *pc_tff_normalized_difference(PcTffEval *eval, const I10Term *atom, int side) {
  if (atom->nargs != 2) {
    return NULL;
  }
  TnPoly *left = pc_tff_eval_polynomial(eval, atom->args[0], side, 1, 0);
  TnPoly *right = pc_tff_eval_polynomial(eval, atom->args[1], side, 1, 0);
  if (g_tn_fail || left == NULL || right == NULL || left->n + right->n > TN_MAX) {
    return NULL;
  }
  return tn_add(left, tn_scale(right, tn_num(TA_INT, -1)));
}

static int pc_tff_normalized_literal(PcTffEval *eval, PcTffLit before, PcTffLit after) {
  const I10Atom *a = before.atom, *b = after.atom;
  if (before.neg != after.neg || a->eq != b->eq) {
    return 0;
  }
  if (a->eq) {
    return pc_tff_eval_term(eval, a->l, b->l, 1, 0) &&
           pc_tff_eval_term(eval, a->r, b->r, 1, 0);
  }
  if (a->l->fun == NULL || a->l->fun != b->l->fun || a->l->nargs != b->l->nargs) {
    return 0;
  }
  if (strcmp(a->l->fun->name->base, "\x03$less") == 0) {
    g_tn_fail = 0;
    TnPoly *left = pc_tff_normalized_difference(eval, a->l, 0);
    TnPoly *right = pc_tff_normalized_difference(eval, b->l, 1);
    return pc_tff_equal_polynomials(left, right);
  }
  for (int i = 0; i < a->l->nargs; i++) {
    if (!pc_tff_eval_term(eval, a->l->args[i], b->l->args[i], 1, 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_normalized_clause(const PcTffClause *parent, const PcTffClause *out) {
  if (parent->formula != NULL || out->formula != NULL || parent->binder != NULL ||
      out->binder != NULL || parent->n == 0 || parent->n < out->n) {
    return 0;
  }
  PcTffEval eval = {.work = PC_TFF_EVAL_WORK};
  int j = 0;
  for (int i = 0; i < parent->n; i++) {
    if (parent->n - i > out->n - j) {
      PcTffLit lit = parent->lits[i];
      if (pc_tff_irreflexive(lit) ||
          (lit.neg && lit.atom->eq && pc_tff_eval_term(&eval, lit.atom->l, lit.atom->r, 1, 0))) {
        continue;
      }
    }
    if (j == out->n || !pc_tff_normalized_literal(&eval, parent->lits[i], out->lits[j++])) {
      return 0;
    }
  }
  return j == out->n;
}
