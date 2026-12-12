enum { PC_TFF_NESTED_ARITY = 3 };

typedef struct {
  PcTffSkolem *symbols;
  I10VSet      outer;
  I10Name     *lifted;
  int          lifted_arm;
  int          witness_arm;
  int          work;
} PcTffNestedSkolem;

static int pc_tff_nested_variable(const PcGt *term, const I10Name *var) {
  return pc_tff_gt(term, var->base, 0) && *term->b == *var->base;
}

static I10Term *pc_tff_nested_witness(PcTffNestedSkolem *intro, const I10Name *binder,
                                      I10VSet dependencies) {
  PcTffSkolem *symbols = intro->symbols;
  const PcGt *name = symbols->names->kid[0];
  const PcGt *bind = symbols->info->kid[2];
  if (!pc_tff_gt(name, NULL, 0) || *name->b < 'a' || *name->b > 'z' ||
      !pc_tff_gt(bind, "bind", 2) || !pc_tff_nested_variable(bind->kid[0], binder) ||
      !pc_tff_gt(bind->kid[1], name->functor, dependencies.n) || *bind->kid[1]->b != *name->b) {
    return NULL;
  }
  I10Term *args[PC_TFF_NESTED_ARITY];
  for (int i = 0; i < dependencies.n; i++) {
    if (!pc_tff_nested_variable(bind->kid[1]->kid[i], dependencies.v[i])) {
      return NULL;
    }
    args[i] = i10_var_term(dependencies.v[i]);
  }
  const I10Fun *fun = i10_symbol_find(name->functor);
  if (!fun || fun->pred || fun->arity != dependencies.n ||
      !pc_tff_fresh_skolem_type(symbols, name->functor, dependencies.n)) {
    return NULL;
  }
  return i10_app(i10_symbol(name->functor, dependencies.n, 0), args, dependencies.n);
}

// Nested binders can move through AND/OR only. A removed binder's matrix
// must be quantifier-free, so substitution cannot capture a dependency.
static I10Form *pc_tff_nested_arm(I10Form *form, PcTffNestedSkolem *intro, int arm) {
  if (--intro->work < 0) {
    return NULL;
  }
  if (form->kind == I10F_LIT) {
    return form;
  }
  if (form->kind == I10F_AND || form->kind == I10F_OR) {
    if (form->n < 2 || form->n > intro->work) {
      return NULL;
    }
    I10Form **kids = i10_alloc((size_t)form->n * sizeof *kids);
    for (int i = 0; i < form->n; i++) {
      kids[i] = pc_tff_nested_arm(form->k[i], intro, arm);
      if (kids[i] == NULL) {
        return NULL;
      }
    }
    return pc_tff_join_form(form->kind, kids, form->n);
  }
  if (arm < 0) {
    return NULL;
  }
  if (pc_tff_one_int_binder(form) && intro->lifted == NULL) {
    intro->lifted = form->vs.v[0];
    intro->lifted_arm = arm;
    return pc_tff_nested_arm(form->k[0], intro, -1);
  }
  if (form->kind != I10F_NOT || intro->witness_arm >= 0 ||
      !pc_tff_one_int_binder(form->k[0]) || form->k[0]->k[0]->kind != I10F_NOT) {
    return NULL;
  }
  I10Form *universal = form->k[0];
  I10Form *matrix = pc_tff_nested_arm(universal->k[0]->k[0], intro, -1);
  if (matrix == NULL) {
    return NULL;
  }
  I10Name *binder = universal->vs.v[0];
  I10Term *witness = pc_tff_nested_witness(intro, binder, intro->outer);
  if (witness == NULL) {
    return NULL;
  }
  intro->witness_arm = arm;
  return i10_subst_form(matrix, &(I10Subst){&binder, &witness, 1});
}

static I10Form *pc_tff_nested_skolem(I10Form *before, PcTffSkolem *symbols) {
  PcTffNestedSkolem step = {.symbols = symbols, .witness_arm = -1, .work = PC_TFF_NNF_WORK};
  PcTffNestedSkolem *intro = &step;
  I10Form *body = before->k[0];
  if (symbols->names->nkid != 1 || body->kind != I10F_AND || body->n != 2 ||
      body->k[0]->kind != I10F_OR || body->k[1]->kind != I10F_OR) {
    return NULL;
  }
  intro->outer = before->vs;
  I10Form *arms[2];
  for (int i = 0; i < 2; i++) {
    arms[i] = pc_tff_nested_arm(body->k[i], intro, i);
    if (arms[i] == NULL) {
      return NULL;
    }
  }
  if (!intro->lifted || intro->witness_arm < 0 || intro->lifted_arm == intro->witness_arm) {
    return NULL;
  }
  I10Name *lifted[] = {intro->lifted};
  I10VSet binders = i10_vs_union(before->vs, (I10VSet){lifted, 1});
  return i10_fq(I10F_ALL, binders, i10_flist(I10F_AND, arms, 2));
}
