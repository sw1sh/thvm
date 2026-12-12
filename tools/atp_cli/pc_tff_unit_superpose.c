static I10Atom *pc_tff_unit_equation(I10Form *form) {
  I10VSet vars = pc_tff_strip_universal(&form);
  if (!vars.n || vars.n > PC_TFF_BINDINGS || form->kind != I10F_LIT ||
      form->lit->neg || !form->lit->a->eq) {
    return NULL;
  }
  I10VSet used = i10_free(form);
  if (used.n != vars.n) {
    return NULL;
  }
  for (int i = 0; i < vars.n; i++) {
    if (used.v[i] != vars.v[i]) {
      return NULL;
    }
  }
  return form->lit->a;
}

// At most one target variable becomes ground. Each remaining variable can acquire
// a context, but its image must retain a distinct conclusion binder.
static int pc_tff_unit_images(const I10Subst *subst, I10VSet out) {
  u8 seen[PC_TFF_BINDINGS] = {0};
  int ground = 0;
  for (int i = 0; i < subst->n; i++) {
    if (subst->to[i] == NULL) {
      return 0;
    }
    I10Vec vars = {0};
    i10_term_vars(subst->to[i], &vars);
    if (!vars.n) {
      ground++;
      continue;
    }
    int j = 0;
    while (j < out.n && vars.v[0] != out.v[j]) {
      j++;
    }
    if (vars.n != 1 || j == out.n || seen[j]) {
      return 0;
    }
    seen[j] = 1u;
  }
  return ground <= 1 && subst->n == out.n + ground;
}

// Recover the entire target substitution from the untouched equality side.
// Exactly one nonvariable child on the other side must be a source instance.
static int pc_tff_unit_superpose(I10Form *source, I10Form *target, I10Form *after) {
  I10Atom *rule = pc_tff_unit_equation(source);
  I10Atom *from = pc_tff_unit_equation(target);
  I10Atom *out  = pc_tff_unit_equation(after);
  if (!rule || !from || !out) {
    return 0;
  }
  I10Term *a[] = {from->l, from->r};
  I10Term *b[] = {out->l, out->r};
  PcTffDemod step = {.vars = source->vs};
  for (int side = 0; side < 2; side++) {
    I10Term *before = a[side], *result = b[side];
    if (before->var || result->var || before->fun != result->fun || before->nargs != result->nargs) {
      continue;
    }
    I10Term *values[PC_TFF_BINDINGS] = {0};
    I10Subst subst = {target->vs.v, values, target->vs.n};
    if (!pc_tff_match_pattern(a[1 - side], b[1 - side], &subst) ||
        !pc_tff_unit_images(&subst, after->vs)) {
      continue;
    }
    int changed = 0;
    for (int i = 0; i < before->nargs; i++) {
      I10Term *site = i10_subst_term(before->args[i], &subst);
      I10Term *image = result->args[i];
      if (i10_eq_term(site, image)) {
        continue;
      }
      if (changed || before->args[i]->var ||
          (!pc_tff_demod_instance(&step, rule->l, rule->r, site, image) &&
           !pc_tff_demod_instance(&step, rule->r, rule->l, site, image))) {
        changed = 0;
        break;
      }
      changed = 1;
    }
    if (changed) {
      return 1;
    }
  }
  return 0;
}
