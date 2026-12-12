// For an integer-valued F, ~(F(u) - k < d) entails ~(F(u) < d + k).
// Use one binder map for F(u) and all surrounding literals.
static int pc_tff_mixed_decrement(const PcTffClausal *before, const PcTffClausal *after) {
  if (!before->vars.n || before->vars.n != after->vars.n || before->n != after->n) {
    return 0;
  }
  I10Term *images[PC_TFF_CL_VARS];
  I10Subst rename = {before->vars.v, images, before->vars.n};
  for (int i = 0; i < rename.n; i++) {
    if (strcmp(before->vars.v[i]->sort, after->vars.v[i]->sort) != 0) {
      return 0;
    }
    images[i] = i10_var_term(after->vars.v[i]);
  }
  int changed = 0;
  for (int i = 0; i < before->n; i++) {
    I10Lit *a = i10_subst_lit(before->lit[i], &rename);
    I10Lit *b = after->lit[i];
    if (a->neg != b->neg) {
      return 0;
    }
    if (tff_proof_eq_atom(a->a, b->a)) {
      continue;
    }
    I10Term *left = a->a->l, *right = b->a->l;
    if (changed || !a->neg || a->a->eq || b->a->eq ||
        !pc_tff_integer_less(left) || !pc_tff_integer_less(right)) {
      return 0;
    }
    I10Term *sum = left->args[0], *base = right->args[0];
    TaNum args[2], expected, actual;
    if (!sum->fun || sum->nargs != 2 || pc_tff_ring_op(sum) != TA_SUM ||
        !base->fun || base->nargs != 1 || base->fun->name->base[0] == '\x03' ||
        !i10_eq_term(sum->args[0], base) ||
        !pc_tff_integer(left->args[1], &args[0]) || args[0].n < 0 ||
        !pc_tff_integer(sum->args[1], &args[1]) || args[1].n >= 0 ||
        !ta_eval(TA_DIFF, TA_INT, args, &expected) ||
        !pc_tff_integer(right->args[1], &actual) || actual.n != expected.n) {
      return 0;
    }
    changed = 1;
  }
  return changed;
}

// A ground order axiom can precede Skolem introduction. Check both
// equation operands against $int without publishing any pending symbol.
static int pc_tff_mixed_order_body(PcTffCheck *check, const I10Form *form,
                                    PcTffClause *out, int depth) {
  if (form->kind == I10F_OR) {
    if (depth >= 2 || form->n < 2 || form->n > 3) {
      return 0;
    }
    for (int i = 0; i < form->n; i++) {
      if (!pc_tff_mixed_order_body(check, form->k[i], out, depth + 1)) {
        return 0;
      }
    }
    return 1;
  }
  int flip = form->kind == I10F_NOT;
  if (flip) {
    form = form->k[0];
  }
  if (form->kind != I10F_LIT || out->n >= 3) {
    return 0;
  }
  I10Atom *a = form->lit->a;
  if (a->eq) {
    if (!pc_tff_sorted(check, a->l, "$int", NULL, 0, 0) ||
        !pc_tff_sorted(check, a->r, "$int", NULL, 0, 0)) {
      return 0;
    }
  } else if (!pc_tff_integer_less(a->l) || !pc_tff_sorted(check, a->l, "$o", NULL, 0, 0)) {
    return 0;
  }
  out->lits[out->n++] = (PcTffLit){a, flip != form->lit->neg};
  return 1;
}

static int pc_tff_mixed_order(PcTffCheck *check, const I10Form *formula) {
  PcTffClause clause = {0};
  int saved = check->allow_pending;
  check->allow_pending = 1;
  int ok = pc_tff_mixed_order_body(check, formula, &clause, 0);
  check->allow_pending = saved;
  if (!ok || clause.n < 2) {
    return 0;
  }
  int equations = 0, negative = 0;
  for (int i = 0; i < clause.n; i++) {
    equations += clause.lits[i].atom->eq;
    negative += clause.lits[i].neg;
  }
  if (equations) {
    return equations == 1 && negative == clause.n && pc_tff_order_conflict(&clause);
  }
  // x < d+1 | d < x, where x is the very same ground integer term.
  if (negative || clause.n != 2) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    I10Term *a = clause.lits[i].atom->l, *b = clause.lits[1 - i].atom->l;
    TaNum args[2], gap;
    if (i10_eq_term(a->args[0], b->args[1]) &&
        pc_tff_integer(a->args[1], &args[0]) && pc_tff_integer(b->args[0], &args[1]) &&
        ta_eval(TA_DIFF, TA_INT, args, &gap) && gap.n == 1) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_mixed_arithmetic(PcTffCheck *check, const PcTffRecord *record) {
  const PcGt *src = record->source;
  if (!record->formula || record->role != PC_ROLE_PLAIN || record->definition ||
      !pc_tff_gt(src, "inference", 3) || !pc_tff_status(src->kid[1], "thm") ||
      src->kid[1]->nkid != 1 || !src->kid[2]->is_list || src->kid[2]->lossy) {
    return 0;
  }
  const PcGt *parents = src->kid[2];
  if (pc_tff_gt(src->kid[0], "arithmetic_tautology", 0)) {
    return parents->nkid == 1 && pc_tff_theory_arithmetic(parents->kid[0]) &&
           pc_tff_mixed_order(check, record->formula);
  }
  if (!pc_tff_gt(src->kid[0], "cancellation", 0) || parents->nkid != 2 ||
      !pc_tff_theory_arithmetic(parents->kid[1])) {
    return 0;
  }
  int id = pc_tff_checked_parent(check, parents->kid[0]);
  if (id < 0) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[id];
  PcTffClausal before, after;
  return parent->role == PC_ROLE_PLAIN && !check->allow_pending &&
         pc_tff_cl_body(pc_tff_mixed_normalized(check, parent->formula), &before) &&
         pc_tff_cl_body(pc_tff_mixed_normalized(check, record->formula), &after) &&
         pc_tff_mixed_decrement(&before, &after);
}
