#define PC_TFF_NNF_WORK 4096

static int pc_tff_nnf_record(const I10Form *form, int *work) {
  if (--*work < 0) {
    return 0;
  }
  switch (form->kind) {
    case I10F_LIT: {
      return 1;
    }
    case I10F_NOT: {
      return form->k[0]->kind == I10F_LIT;
    }
    case I10F_ALL:
    case I10F_EX:
    case I10F_AND:
    case I10F_OR: {
      for (int i = 0; i < form->n; i++) {
        if (!pc_tff_nnf_record(form->k[i], work)) {
          return 0;
        }
      }
      return 1;
    }
    default: {
      return 0;
    }
  }
}

static I10Form *pc_tff_nnf_tree(const I10Form *form, int neg, int *work) {
  if (--*work < 0) {
    return NULL;
  }
  switch (form->kind) {
    case I10F_LIT: {
      return i10_flit(i10_lit(neg != form->lit->neg, form->lit->a));
    }
    case I10F_NOT: {
      return pc_tff_nnf_tree(form->k[0], !neg, work);
    }
    case I10F_ALL:
    case I10F_EX: {
      I10Form *body = pc_tff_nnf_tree(form->k[0], neg, work);
      if (body == NULL) {
        return NULL;
      }
      if ((form->kind == I10F_ALL) != neg) {
        return i10_fq(I10F_ALL, form->vs, body);
      }
      return pc_tff_negate_form(i10_fq(I10F_ALL, form->vs, pc_tff_negate_form(body)));
    }
    case I10F_AND:
    case I10F_OR: {
      int kind = ((form->kind == I10F_OR) != neg) ? I10F_OR : I10F_AND;
      I10Form **kids = i10_alloc((size_t)form->n * sizeof *kids);
      for (int i = 0; i < form->n; i++) {
        kids[i] = pc_tff_nnf_tree(form->k[i], neg, work);
        if (kids[i] == NULL) {
          return NULL;
        }
      }
      return pc_tff_join_form(kind, kids, form->n);
    }
    case I10F_EQUIV: {
      if (neg || form->n != 2) {
        return NULL;
      }
      I10Form *arms[2];
      for (int i = 0; i < 2; i++) {
        I10Form *kids[] = {pc_tff_nnf_tree(form->k[0], !i, work),
                           pc_tff_nnf_tree(form->k[1], i, work)};
        if (kids[0] == NULL || kids[1] == NULL) {
          return NULL;
        }
        arms[i] = pc_tff_join_form(I10F_OR, kids, 2);
      }
      return i10_flist(I10F_AND, arms, 2);
    }
    default: {
      return NULL;
    }
  }
}

static int pc_tff_nnf_transformation(const I10Form *before, const I10Form *after,
                                      const I10Form *record) {
  int work = PC_TFF_NNF_WORK;
  return pc_tff_nnf_record(record, &work) &&
         pc_tff_same_formula(pc_tff_nnf_tree(before, 0, &work), after);
}

static int pc_tff_one_int_binder(const I10Form *form) {
  return form->kind == I10F_ALL && form->vs.n == 1 && form->vs.v[0]->sort != NULL &&
         strcmp(form->vs.v[0]->sort, "$int") == 0;
}

// For the two NNF arms, lift the independent universal and replace the
// existential with f(outer) in their original positions.
static I10Form *pc_tff_dependent_skolem(I10Form *before, PcTffSkolem *intro) {
  I10Form *body = before->k[0];
  if (!pc_tff_one_int_binder(before) || intro->names->nkid != 1 ||
      body->kind != I10F_AND || body->n != 2) {
    return NULL;
  }
  I10Form *inner = NULL, *exists = NULL;
  int universal_arm = -1, universal_slot = -1, existential_arm = -1, existential_slot = -1;
  for (int arm = 0; arm < 2; arm++) {
    I10Form *branch = body->k[arm];
    if (branch->kind != I10F_OR || branch->n != 2) {
      return NULL;
    }
    for (int slot = 0; slot < 2; slot++) {
      I10Form *part = branch->k[slot];
      if (pc_tff_one_int_binder(part)) {
        if (inner != NULL) {
          return NULL;
        }
        inner = part;
        universal_arm = arm;
        universal_slot = slot;
      } else if (part->kind == I10F_NOT && pc_tff_one_int_binder(part->k[0])) {
        if (exists != NULL) {
          return NULL;
        }
        exists = part->k[0];
        existential_arm = arm;
        existential_slot = slot;
      }
    }
  }
  if (inner == NULL || exists == NULL || universal_arm == existential_arm) {
    return NULL;
  }
  I10Name *outer = before->vs.v[0], *binder = exists->vs.v[0];
  if (exists->k[0]->kind != I10F_NOT || inner->vs.v[0] == binder) {
    return NULL;
  }
  I10Form *matrix = exists->k[0]->k[0];
  const PcGt *name = intro->names->kid[0], *bind = intro->info->kid[2];
  if (!pc_tff_gt(name, NULL, 0) || !pc_tff_gt(bind, "bind", 2) ||
      !pc_tff_gt(bind->kid[0], binder->base, 0) || *bind->kid[0]->b == '\'' ||
      !pc_tff_gt(bind->kid[1], name->functor, 1)) {
    return NULL;
  }
  const PcGt *argument = bind->kid[1]->kid[0];
  if (!pc_tff_gt(argument, outer->base, 0) || *argument->b == '\'' ||
      !pc_tff_fresh_skolem_type(intro, name->functor, 1)) {
    return NULL;
  }
  I10Term *arg = i10_var_term(outer);
  I10Term *witness = i10_app(i10_symbol(name->functor, 1, 0), &arg, 1);
  I10Subst substitution = {&binder, &witness, 1};
  I10Form *kids[2][2] = {{body->k[0]->k[0], body->k[0]->k[1]},
                        {body->k[1]->k[0], body->k[1]->k[1]}};
  kids[universal_arm][universal_slot] = inner->k[0];
  kids[existential_arm][existential_slot] = i10_subst_form(matrix, &substitution);
  I10Form *arms[] = {pc_tff_join_form(I10F_OR, kids[0], 2),
                     pc_tff_join_form(I10F_OR, kids[1], 2)};
  I10VSet binders = i10_vs_union(before->vs, inner->vs);
  return i10_fq(I10F_ALL, binders, i10_flist(I10F_AND, arms, 2));
}
