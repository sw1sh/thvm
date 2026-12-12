// A partial theory instance retains universal integer parameters. The
// single-binder, fully ground rule keeps its original axiom requirement.
static int pc_tff_partial_rule(PcTffCheck *check, const PcGt *src) {
  if (!pc_tff_gt(src, "inference", 3) ||
      !pc_tff_gt(src->kid[0], "theory_instantiation", 0)) {
    return 0;
  }
  const PcGt *parents = src->kid[2];
  if (!parents->is_list || parents->lossy || parents->nkid != 2) {
    return 0;
  }
  int index = pc_tff_checked_parent(check, parents->kid[0]);
  return index >= 0 && check->proof[index].formula != NULL;
}

static int pc_tff_partial_match(const I10Form *before, int equation, I10VSet vars, I10VSet kept,
                                 I10Term *left, I10Term *right) {
  const I10Atom *body = before->k[equation]->lit->a;
  // One substitution covers both sides and every discarded guard.
  I10Term *values[PC_TFF_BINDINGS] = {0};
  I10Subst subst = {vars.v, values, vars.n};
  TaNum number;
  if (!pc_tff_match_pattern(body->l, left, &subst) ||
      !pc_tff_match_pattern(body->r, right, &subst) ||
      values[0] == NULL || !pc_tff_integer(values[0], &number)) {
    return 0;
  }
  for (int i = 1; i < vars.n; i++) {
    if (values[i] == NULL || values[i]->var != kept.v[i - 1]) {
      return 0;
    }
  }
  for (int i = 0; i < before->n; i++) {
    if (i != equation) {
      I10Lit *lit = i10_subst_lit(before->k[i]->lit, &subst);
      if (!pc_tff_false_less((PcTffLit){lit->a, lit->neg})) {
        return 0;
      }
    }
  }
  return 1;
}

static int pc_tff_partial(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  const PcGt *src = record->source;
  if (record->role != PC_ROLE_PLAIN || !pc_tff_partial_rule(check, src) ||
      !pc_tff_status(src->kid[1], "thm") || src->kid[1]->nkid != 1 ||
      !pc_tff_theory_arithmetic(src->kid[2]->kid[1])) {
    return 0;
  }
  int index = pc_tff_checked_parent(check, src->kid[2]->kid[0]);
  const PcTffRecord *parent = pc_tff_steps.v[index];
  if (parent->role == PC_ROLE_CONJ || !pc_tff_prepare(check, record->formula, out, 1)) {
    return 0;
  }
  I10Form *before = check->proof[index].formula;
  I10Form *after = out->formula != NULL ? out->formula : pc_tff_normalized(check, record->formula);
  if (after == NULL) {
    return 0;
  }
  I10VSet vars = pc_tff_strip_universal(&before);
  I10VSet kept = pc_tff_strip_universal(&after);
  if (vars.n < 2 || vars.n > PC_TFF_BINDINGS || kept.n != vars.n - 1 ||
      before->kind != I10F_OR || before->n < 2 || before->n > PC_TFF_MAX_LITS ||
      after->kind != I10F_LIT || after->lit->neg || !after->lit->a->eq) {
    return 0;
  }
  int equation = -1;
  for (int i = 0; i < before->n; i++) {
    I10Form *literal = before->k[i];
    if (literal->kind != I10F_LIT) {
      return 0;
    }
    if (literal->lit->a->eq) {
      if (literal->lit->neg || equation >= 0) {
        return 0;
      }
      equation = i;
    }
  }
  const I10Atom *result = after->lit->a;
  return equation >= 0 &&
         (pc_tff_partial_match(before, equation, vars, kept, result->l, result->r) ||
          pc_tff_partial_match(before, equation, vars, kept, result->r, result->l));
}
