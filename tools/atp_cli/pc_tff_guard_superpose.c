// Guarded recursion over two or three integer parameters. The unchanged application
// determines the target renaming even if the equation or binders were flipped.
typedef struct {
  I10Name *vars[3];
  I10Term *head;
  I10Term *value;
  I10Lit  *guards[PC_TFF_MAX_LITS - 1];
  int      count;
} PcTffGuardEquation;

static int pc_tff_guard_equation_n(I10Form *form, PcTffGuardEquation *out, int arity) {
  I10VSet vars = pc_tff_strip_universal(&form);
  if ((arity != 2 && arity != 3) || vars.n != arity ||
      form->kind != I10F_OR || form->n < 2 || form->n > PC_TFF_MAX_LITS) {
    return 0;
  }
  for (int i = 0; i < form->n; i++) {
    I10Form *part = form->k[i];
    if (part->kind != I10F_LIT) {
      return 0;
    }
    I10Lit *lit = part->lit;
    if (!lit->a->eq) {
      if (out->count == PC_TFF_MAX_LITS - 1 || !pc_tff_signed_less(part, lit->neg)) {
        return 0;
      }
      out->guards[out->count++] = lit;
      continue;
    }
    if (lit->neg || out->head != NULL) {
      return 0;
    }
    for (int j = 0; j < 2; j++) {
      I10Term *head = j ? lit->a->r : lit->a->l;
      if (head->var != NULL || head->fun == NULL || head->nargs != arity ||
          head->fun->name->base[0] == '\x03') {
        continue;
      }
      u8 seen[3] = {0};
      int k = 0;
      for (; k < arity; k++) {
        int v = 0;
        while (v < arity && vars.v[v] != head->args[k]->var) {
          v++;
        }
        if (v == arity || seen[v]) {
          break;
        }
        seen[v] = 1u;
        out->vars[k] = vars.v[v];
      }
      if (k == arity) {
        out->head = head;
        out->value = j ? lit->a->l : lit->a->r;
        break;
      }
    }
    if (out->head == NULL) {
      return 0;
    }
  }
  return out->head != NULL;
}

static int pc_tff_guard_equation(I10Form *form, PcTffGuardEquation *out) {
  return pc_tff_guard_equation_n(form, out, 2);
}

// Each premise literal needs an exact signed image. Prefer an unused copy
// so that contraction can remove duplicates but never add one.
static int pc_tff_guard_images(const PcTffGuardEquation *from, const I10Subst *subst,
                               const PcTffGuardEquation *out, u8 *used) {
  for (int i = 0; i < from->count; i++) {
    I10Lit *guard = i10_subst_lit(from->guards[i], subst);
    int match = -1;
    for (int j = 0; j < out->count; j++) {
      I10Lit *image = out->guards[j];
      if (guard->neg == image->neg && tff_proof_eq_atom(guard->a, image->a)) {
        match = j;
        if (!used[j]) {
          break;
        }
      }
    }
    if (match < 0) {
      return 0;
    }
    used[match] = 1u;
  }
  return 1;
}

// One binary call supplies both arguments of the same instance for the
// replacement and all residual comparisons. Neither context contracts guards.
static int pc_tff_guard_binary_site(PcTffGuardEquation *rule, I10Term *site, I10Term *result,
                                    const PcTffGuardEquation *out, u8 *used) {
  if (site->var || site->fun != rule->head->fun || site->nargs != 2 || i10_eq_term(site, result)) {
    return 0;
  }
  I10Subst instance = {rule->vars, site->args, 2};
  if (!i10_eq_term(i10_subst_term(rule->value, &instance), result) ||
      !pc_tff_guard_images(rule, &instance, out, used)) {
    return 0;
  }
  for (int i = 0; i < out->count; i++) {
    if (!used[i]) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_guard_ground_sum(PcTffGuardEquation *rule, I10Form *target, I10Form *after) {
  if (!target->lit->neg || !target->lit->a->eq ||
      after->kind != I10F_OR || after->n != rule->count + 1) {
    return 0;
  }
  I10Form *last = after->k[rule->count];
  if (last->kind != I10F_LIT || !last->lit->neg || !last->lit->a->eq ||
      !i10_eq_term(target->lit->a->r, last->lit->a->r)) {
    return 0;
  }
  I10Term *a = target->lit->a->l, *b = last->lit->a->l;
  if (a->var || b->var || pc_tff_ring_op(a) != TA_SUM || a->fun != b->fun ||
      !i10_eq_term(a->args[0], b->args[0])) {
    return 0;
  }
  PcTffGuardEquation out = {.count = rule->count};
  for (int i = 0; i < out.count; i++) {
    I10Form *part = after->k[i];
    if (part->kind != I10F_LIT || !pc_tff_signed_less(part, part->lit->neg)) {
      return 0;
    }
    out.guards[i] = part->lit;
  }
  u8 used[PC_TFF_MAX_LITS - 1] = {0};
  return pc_tff_guard_binary_site(rule, a->args[1], b->args[1], &out, used);
}

static int pc_tff_guard_superpose(I10Form *source, I10Form *target, I10Form *after) {
  PcTffGuardEquation rule = {0}, before = {0}, out = {0};
  int arity = source->kind == I10F_ALL ? source->vs.n : 0;
  if (!pc_tff_guard_equation_n(source, &rule, arity)) {
    return 0;
  }
  if (arity == 2 && target->kind == I10F_LIT) {
    return pc_tff_guard_ground_sum(&rule, target, after);
  }
  if (!pc_tff_guard_equation_n(target, &before, arity) ||
      !pc_tff_guard_equation_n(after, &out, arity) || before.head->fun != out.head->fun ||
      (arity == 2 && rule.head->fun != before.head->fun) ||
      (arity == 3 && rule.count + before.count != out.count) ||
      before.value->var || out.value->var) {
    return 0;
  }
  I10Subst rename = {before.vars, out.head->args, arity};
  I10Term *product = i10_subst_term(before.value, &rename);
  I10Term *image = out.value;
  u8 used[PC_TFF_MAX_LITS - 1] = {0};
  if (arity == 2 && product->nargs == 1 && product->fun->name->base[0] != '\x03') {
    return image->fun == product->fun && image->nargs == 1 &&
           rule.count + before.count == out.count &&
           pc_tff_guard_images(&before, &rename, &out, used) &&
           pc_tff_guard_binary_site(&rule, product->args[0], image->args[0], &out, used);
  }
  // An affine recursion may leave an unchanged offset outside the product.
  if (pc_tff_ring_op(product) == TA_SUM && pc_tff_ring_op(image) == TA_SUM) {
    if (!i10_eq_term(product->args[1], image->args[1])) {
      return 0;
    }
    product = product->args[0];
    image = image->args[0];
  }
  if (product->var || image->var || pc_tff_ring_op(product) != TA_PROD ||
      pc_tff_ring_op(image) != TA_PROD) {
    return 0;
  }
  I10Term *site = NULL, *replacement = NULL;
  I10Subst instance = {0};
  for (int i = 0; i < 2; i++) {
    I10Term *factor = product->args[i], *result = image->args[i];
    // A ternary recurrence can use the same site twice in (a * t) * t.
    if (arity == 3 && i == 0 && !factor->var && pc_tff_ring_op(factor) == TA_PROD) {
      if (result->var || pc_tff_ring_op(result) != TA_PROD ||
          !i10_eq_term(factor->args[0], result->args[0]) ||
          !i10_eq_term(factor->args[1], product->args[1]) ||
          !i10_eq_term(result->args[1], image->args[1])) {
        return 0;
      }
      factor = factor->args[1];
      result = result->args[1];
    }
    if (i10_eq_term(factor, result)) {
      continue;
    }
    if (site == NULL) {
      if (factor->var != NULL || factor->fun != rule.head->fun || factor->nargs != arity) {
        return 0;
      }
      site = factor;
      instance = (I10Subst){rule.vars, site->args, arity};
      replacement = i10_subst_term(rule.value, &instance);
    }
    if (!i10_eq_term(site, factor) || !i10_eq_term(replacement, result)) {
      return 0;
    }
  }
  if (site == NULL || !pc_tff_guard_images(&rule, &instance, &out, used) ||
      !pc_tff_guard_images(&before, &rename, &out, used)) {
    return 0;
  }
  for (int i = 0; i < out.count; i++) {
    if (!used[i]) {
      return 0;
    }
  }
  return 1;
}
