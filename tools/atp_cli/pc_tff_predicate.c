// The untouched predicate determines the target substitution. Rename the
// equation into the conclusion's scope, then check exactly one rewrite.
static int pc_tff_predicate_superpose(PcTffCheck *check, const PcTffClause *eq,
                                      const PcTffClause *from, const PcTffClause *out) {
  if (!eq->binder || !from->binder || !out->binder || eq->n != 1 || eq->lits[0].neg ||
      !eq->lits[0].atom->eq || from->n != 2 || out->n != 2 ||
      strcmp(eq->binder->sort, out->binder->sort) != 0) {
    return 0;
  }
  PcTffClause renamed;
  pc_tff_substitute(eq, i10_var_term(out->binder), &renamed);
  const I10Atom *rule = renamed.lits[0].atom;
  if (rule->l->var || i10_eq_term(rule->l, rule->r)) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    PcTffLit before = from->lits[1 - i], after = out->lits[1 - i];
    if (before.atom->eq || after.atom->eq || before.neg != after.neg) {
      continue;
    }
    I10Term *value = pc_tff_witness(from->lits[i], out->lits[i], from->binder, 0, 0);
    if (!value || !pc_tff_sorted(check, value, from->binder->sort, &out->binder, 1, 0)) {
      continue;
    }
    PcTffClause instance;
    pc_tff_substitute(from, value, &instance);
    int seen = 0;
    I10Term *result = pc_tff_euf_rewrite(instance.lits[1 - i].atom->l, rule->l, rule->r, &seen);
    if (result && seen && i10_eq_term(result, after.atom->l)) {
      return 1;
    }
  }
  return 0;
}

// A lifted sort tag can become true. Its only remaining effect is the
// cited negative guard on one consistent ground instance of the clause.
static int pc_tff_predicate_instance(PcTffCheck *check, const PcGt *component,
                                     const PcTffClause *from, const PcTffClause *out) {
  if (!from->binder || from->n != 2 || out->binder || out->n != 3) {
    return 0;
  }
  PcTffLit guard = out->lits[2];
  if (!guard.neg || !pc_tff_guard_cited(check, component, pc_tff_guard_id(check, guard))) {
    return 0;
  }
  I10Term *value = pc_tff_witness(from->lits[0], out->lits[0], from->binder, 0, 0);
  if (!value || !pc_tff_sorted(check, value, from->binder->sort, NULL, 0, 0)) {
    return 0;
  }
  PcTffClause instance;
  pc_tff_substitute(from, value, &instance);
  instance.lits[instance.n++] = guard;
  return pc_tff_same_clause(&instance, out);
}

static int pc_tff_predicate_equation(const PcTffClause *unit, int neg) {
  return !unit->formula && !unit->binder && unit->n == 1 &&
         unit->lits[0].neg == neg && unit->lits[0].atom->eq;
}

// The normalized axiom is ![X,Y] : (~R(X,Y) | X = Y). The ground
// predicate supplies both arguments in their declared order.
static int pc_tff_extensionality(const I10Form *schema) {
  if (schema->kind != I10F_ALL || schema->vs.n != 2) {
    return 0;
  }
  const I10Form *body = schema->k[0];
  if (body->kind != I10F_OR || body->n != 2 || body->k[0]->kind != I10F_LIT ||
      body->k[1]->kind != I10F_LIT || !body->k[0]->lit->neg || body->k[1]->lit->neg ||
      body->k[0]->lit->a->eq || !body->k[1]->lit->a->eq) {
    return 0;
  }
  const I10Term *pattern = body->k[0]->lit->a->l;
  const I10Atom *eq = body->k[1]->lit->a;
  return pattern->nargs == 2 && pattern->args[0]->var == schema->vs.v[0] &&
         pattern->args[1]->var == schema->vs.v[1] && eq->l->var == schema->vs.v[0] &&
         eq->r->var == schema->vs.v[1];
}

static int pc_tff_extensionality_instance(const I10Form *schema, const PcTffClause *fact,
                                         const PcTffClause *out) {
  if (!pc_tff_extensionality(schema) || fact->formula || fact->binder || fact->n != 1 ||
      fact->lits[0].neg || fact->lits[0].atom->eq || !pc_tff_predicate_equation(out, 0)) {
    return 0;
  }
  const I10Term *ground = fact->lits[0].atom->l;
  const I10Atom *result = out->lits[0].atom;
  return ground->nargs == 2 && ground->fun == schema->k[0]->k[0]->lit->a->l->fun &&
         i10_eq_term(result->l, ground->args[0]) && i10_eq_term(result->r, ground->args[1]);
}

static int pc_tff_predicate_step(PcTffCheck *check, const PcTffRecord *record, int index) {
  const PcGt *src = record->source;
  PcTffClause *out = &check->proof[index];
  if (record->definition) {
    return pc_tff_guard_definition(check, record, index) && !out->binder;
  }
  int cnf = pc_tff_euf_word(src, "inference", 3) && pc_tff_euf_word(src->kid[0], "cnf_transformation", 0);
  if (!pc_tff_prepare(check, record->formula, out, pc_tff_file(src) || cnf)) {
    return 0;
  }
  if (pc_tff_file(src) && *src->b != '\'') {
    int id = *i10_sm_slot(&check->originals, src->kid[1]->functor);
    if (!id || !check->inputs[id - 1] || strcmp(src->kid[0]->functor, pc_prob_directive) != 0) {
      return 0;
    }
    const PcTffRecord *original = pc_tff_inputs.v[id - 1];
    return original->role == record->role &&
           pc_tff_same_formula(pc_tff_normalized(check, original->formula),
                               pc_tff_normalized(check, record->formula));
  }
  if (pc_tff_euf_word(src, "introduced", 2)) {
    return record->role == PC_ROLE_PLAIN && i10_is_true(record->formula) &&
           pc_tff_euf_word(src->kid[0], "tautology", 0) &&
           src->kid[1]->is_list && !src->kid[1]->lossy && !src->kid[1]->nkid;
  }
  if (!pc_tff_euf_word(src, "inference", 3) || !pc_tff_euf_word(src->kid[0], NULL, 0) ||
      (out->formula && !cnf)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (info->nkid != 1 || !parents->is_list || parents->lossy || !parents->nkid) {
    return 0;
  }
  int n = parents->nkid;
  int first = pc_tff_checked_parent(check, parents->kid[0]);
  const PcTffRecord *parent = first >= 0 ? pc_tff_steps.v[first] : NULL;
  const PcTffClause *a = parent ? &check->proof[first] : NULL;
  if (strcmp(rule, "negated_conjecture") == 0) {
    return n == 1 && pc_tff_status(info, "cth") && parent && parent->role == PC_ROLE_CONJ &&
           record->role == PC_ROLE_NEGCONJ && !a->formula && !a->binder && a->n == 1 &&
           !out->binder && out->n == 1 && pc_tff_same_lit(a->lits[0], out->lits[0], 1);
  }
  if (record->role != PC_ROLE_PLAIN || (parent && parent->role == PC_ROLE_CONJ)) {
    return 0;
  }
  int thm = pc_tff_status(info, "thm");
  if (strcmp(rule, "cnf_transformation") == 0 || strcmp(rule, "nnf_transformation") == 0 ||
      strcmp(rule, "skolemisation") == 0) {
    if (!a || n != 1 || (!thm && !pc_tff_status(info, "esa"))) {
      return 0;
    }
    if (out->formula) {
      return thm && a->formula && record->formula->kind == I10F_ALL &&
             record->formula->k[0]->kind == I10F_OR && pc_tff_extensionality(out->formula) &&
             pc_tff_same_formula(a->formula, out->formula);
    }
    return a->formula ? (thm && strcmp(rule, "cnf_transformation") == 0 &&
                         pc_tff_same_formula(a->formula, pc_tff_normalized(check, record->formula)))
                      : pc_tff_same_clause(a, out);
  }
  if (!thm) {
    return 0;
  }
  if (strcmp(rule, "avatar_sat_refutation") == 0) {
    return i10_is_false(record->formula) && check->guards.n && pc_tff_avatar_close(check, parents);
  }
  if (strcmp(rule, "avatar_component_clause") == 0 && i10_is_true(record->formula)) {
    if (n != 1 || !pc_tff_gt(parents->kid[0], NULL, 0)) {
      return 0;
    }
    int id = *i10_sm_slot(&check->checked, parents->kid[0]->functor);
    if (!pc_tff_guard_cited(check, parents->kid[0], id) ||
        !((PcTffRecord *)pc_tff_steps.v[id - 1])->definition ||
        check->proof[id - 1].lits[0].atom != check->truth) {
      return 0;
    }
    out->avatar_rule = PC_TFF_GUARD_COMPONENT;
    return 1;
  }
  if (strcmp(rule, "avatar_component_clause") == 0 || strcmp(rule, "avatar_split_clause") == 0 ||
      strcmp(rule, "avatar_contradiction_clause") == 0) {
    return pc_tff_guard_inference(check, rule, parents, out);
  }
  if (strcmp(rule, "equality_resolution") == 0) {
    return a && n == 1 && pc_tff_predicate_equation(a, 1) && i10_is_false(record->formula) &&
           i10_eq_term(a->lits[0].atom->l, a->lits[0].atom->r);
  }
  if (!a || a->formula || n != 2) {
    return 0;
  }
  int second = pc_tff_checked_parent(check, parents->kid[1]);
  if (second < 0 || ((PcTffRecord *)pc_tff_steps.v[second])->role == PC_ROLE_CONJ) {
    return 0;
  }
  const PcTffClause *b = &check->proof[second];
  if (b->formula) {
    return strcmp(rule, "resolution") == 0 && ((PcTffRecord *)pc_tff_steps.v[second])->role == PC_ROLE_PLAIN &&
           pc_tff_extensionality_instance(b->formula, a, out);
  }
  int superpose = strcmp(rule, "superposition") == 0;
  if (superpose || strcmp(rule, "demodulation") == 0) {
    // A lifted sort-tag axiom is true. The projection must preserve
    // the other parent's entire positive ground equation.
    const PcTffClause *truth = superpose ? b : a, *eq = superpose ? a : b;
    if (!truth->binder && !truth->avatar_rule && truth->n == 1 && !truth->lits[0].neg &&
        truth->lits[0].atom == check->truth && pc_tff_predicate_equation(eq, 0)) {
      return pc_tff_same_clause(eq, out);
    }
  }
  if (superpose) {
    if (pc_tff_predicate_equation(a, 0) && pc_tff_predicate_equation(b, 1) &&
        pc_tff_predicate_equation(out, 1)) {
      PcTffDemod step = {.single = 1, .equality = a->lits[0].atom};
      I10Atom *before = b->lits[0].atom, *after = out->lits[0].atom;
      return pc_tff_demod_term(&step, before->l, after->l) &&
             pc_tff_demod_term(&step, before->r, after->r) && step.direction;
    }
    if (a->avatar_rule == PC_TFF_GUARD_COMPONENT && i10_is_true(parent->formula)) {
      return pc_tff_predicate_instance(check, parent->source->kid[2]->kid[0], b, out);
    }
    return pc_tff_predicate_superpose(check, a, b, out);
  }
  if (strcmp(rule, "resolution") != 0 || out->binder) {
    return 0;
  }
  if (b->binder && !a->binder && !a->avatar_rule && a->n == 1) {
    const PcTffClause *unit = a;
    a = b;
    b = unit;
  }
  if (b->binder) {
    return 0;
  }
  if (!a->binder) {
    return pc_tff_resolve_ground(a, b, out);
  }
  int guarded = b->avatar_rule == PC_TFF_GUARD_COMPONENT && b->n == 2;
  if (!guarded && (b->avatar_rule || b->n != 1)) {
    return 0;
  }
  PcTffLit pivot = b->lits[guarded && pc_tff_guard_id(check, b->lits[0]) ? 1 : 0];
  for (int i = 0; i < a->n; i++) {
    I10Term *value = pc_tff_witness(a->lits[i], pivot, a->binder, 1, 0);
    if (value && pc_tff_sorted(check, value, a->binder->sort, NULL, 0, 0)) {
      PcTffClause instance;
      pc_tff_substitute(a, value, &instance);
      if (guarded ? pc_tff_guard_resolution(check, b, &instance, out)
                  : pc_tff_resolve_ground(&instance, b, out)) {
        return 1;
      }
    }
  }
  return 0;
}
