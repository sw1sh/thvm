// A lifted tag identity is printed as true. It can justify an instance of
// the other premise, never an arbitrary equality between user sorts.
static int pc_tf0_truth(PcTffCheck *check, const I10Form *form) {
  if (!form) {
    return 0;
  }
  if (form->kind == I10F_ALL) {
    if (!form->vs.n || form->vs.n > PC_TFF_MCL_VARS) {
      return 0;
    }
    for (int i = 0; i < form->vs.n; i++) {
      const I10Name *v = form->vs.v[i];
      if (!pc_tff_value_sort(check, v->sort) || v->ty) {
        return 0;
      }
      for (int j = 0; j < i; j++) {
        if (!strcmp(v->base, form->vs.v[j]->base)) {
          return 0;
        }
      }
    }
    form = form->k[0];
  }
  return i10_is_true(form);
}

// The projection hides the head of the tag identity. Its remaining
// binders still describe the variables of the instantiating term.
static int pc_tf0_witness(I10Term *term, I10VSet binders) {
  I10Vec vars = {0};
  i10_term_vars(term, &vars);
  I10VSet used = i10_vs_of((I10Name **)vars.v, vars.n);
  if (used.n != binders.n) {
    return 0;
  }
  for (int i = 0; i < used.n; i++) {
    if (!pc_tff_mcl_same_sort(used.v[i]->sort, binders.v[i]->sort)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tf0_instance_at(PcTffCheck *check, const PcTffMixedClause *source,
                               const PcTffMixedClause *out, I10Term *term, I10VSet binders, int *work) {
  if (--*work <= 0) {
    return 0;
  }
  if (!term->var && pc_tf0_witness(term, binders)) {
    const char *sort = pc_tff_mcl_sort(check, term);
    for (int i = 0; i < source->nvars && *work > 0; i++) {
      if (!pc_tff_mcl_same_sort(source->vars[i]->sort, sort)) {
        continue;
      }
      PcTffMixedUnify substitution = pc_tff_mcl_subst(check, source, out, work);
      substitution.value[i] = term;
      I10Lit *lits[PC_TFF_MCL_LITS];
      int n = 0;
      if (pc_tff_mcl_collect(source, -1, &substitution, lits, &n) &&
          pc_tff_mcl_same(lits, n, out, work)) {
        return 1;
      }
    }
  }
  for (int i = 0; i < term->nargs; i++) {
    if (pc_tf0_instance_at(check, source, out, term->args[i], binders, work)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tf0_instance(PcTffCheck *check, const PcTffMixedClause *source,
                            const PcTffMixedClause *out, const I10Form *tag, int *work) {
  I10VSet binders = tag->kind == I10F_ALL ? tag->vs : i10_vs_empty();
  if (source->n != out->n || source->nvars + binders.n != out->nvars + 1) {
    return 0;
  }
  for (int i = 0; i < out->n; i++) {
    I10Atom *atom = out->lits[i]->a;
    if (pc_tf0_instance_at(check, source, out, atom->l, binders, work) ||
        (atom->eq && pc_tf0_instance_at(check, source, out, atom->r, binders, work))) {
      return 1;
    }
  }
  return 0;
}

static int pc_tf0_delete(PcTffCheck *check, const PcTffMixedClause *source,
                          const PcTffMixedClause *out, int *work, int erd) {
  if (source->n != out->n + 1) {
    return 0;
  }
  const PcTffMixedClause empty = {0};
  for (int i = 0; i < source->n; i++) {
    const I10Lit *lit = source->lits[i];
    if (!lit->neg || !lit->a->eq || (erd && lit->a->l->var == lit->a->r->var)) {
      continue;
    }
    PcTffMixedUnify unifier = pc_tff_mcl_subst(check, source, &empty, work);
    I10Lit *lits[PC_TFF_MCL_LITS];
    int n = 0;
    if (pc_tff_mcl_unify(&unifier, lit->a->l, lit->a->r, 0) &&
        pc_tff_mcl_collect(source, i, &unifier, lits, &n) &&
        pc_tff_mcl_same(lits, n, out, work)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tf0_rewrite(const PcTffMixedClause *unit, const PcTffMixedClause *source,
                           const PcTffMixedClause *out) {
  if (unit->nvars || unit->n != 1 || unit->lits[0]->neg || !unit->lits[0]->a->eq ||
      source->nvars || out->nvars || source->n != out->n) {
    return 0;
  }
  PcTffDemod step = {.equality = unit->lits[0]->a};
  for (int i = 0; i < out->n; i++) {
    const I10Lit *before = source->lits[i], *after = out->lits[i];
    if (before->neg != after->neg || before->a->eq != after->a->eq ||
        !pc_tff_demod_term(&step, before->a->l, after->a->l) ||
        (before->a->eq && !pc_tff_demod_term(&step, before->a->r, after->a->r))) {
      return 0;
    }
  }
  return step.direction != 0;
}

// A ground demodulator may be conditional on negative AVATAR guards.
// Binding a target variable to any ground subterm would reduce nvars.
static int pc_tf0_demod(PcTffCheck *check, const PcTffMixedClause *rule,
                         const PcTffMixedClause *target, const PcTffMixedClause *out, int *work) {
  if (rule->nvars || target->nvars != out->nvars) {
    return 0;
  }
  int equations = 0;
  for (int i = 0; i < rule->n; i++) {
    const I10Lit *lit = rule->lits[i];
    if (!lit->neg && lit->a->eq) {
      equations++;
    } else if (!lit->neg || !pc_tff_mcl_guard(lit, check)) {
      return 0;
    }
  }
  return equations == 1 && (pc_tff_mcl_superpose(check, rule, target, out, work) ||
                            pc_tf0_rewrite(rule, target, out));
}

static int pc_tf0_clause(PcTffCheck *check, const PcTffRecord *record, const char *rule) {
  const PcGt *parents = pc_tff_mcl_parents(record);
  int erd = !strcmp(rule, "equality_resolution_with_deletion");
  int deletion = !strcmp(rule, "equality_resolution") || erd;
  int resolution = !strcmp(rule, "resolution"), demod = !strcmp(rule, "demodulation");
  if (!parents || parents->nkid != (deletion ? 1 : 2) ||
      (!deletion && !resolution && !demod && strcmp(rule, "superposition"))) {
    return 0;
  }
  PcTffMixedClause a = {0}, b = {0}, out = {0};
  if (!i10_is_false(record->formula) && !pc_tff_mcl_read(check, record->formula, &out)) {
    return 0;
  }
  int work = PC_TFF_MCL_WORK;
  if (!pc_tff_mcl_parent(check, parents->kid[0], &a)) {
    return 0;
  }
  pc_tff_mcl_rename(&a);
  if (deletion) {
    return pc_tf0_delete(check, &a, &out, &work, erd);
  }
  int id = pc_tff_checked_parent(check, parents->kid[1]);
  if (id < 0) {
    return 0;
  }
  const PcTffRecord *second = pc_tff_steps.v[id];
  if (!resolution && pc_tf0_truth(check, second->formula)) {
    if (second->role != PC_ROLE_PLAIN || !pc_tff_gt(second->source, "inference", 3) ||
        !pc_tff_gt(second->source->kid[0], "cnf_transformation", 0)) {
      return 0;
    }
    if (demod) {
      // Removing a ground sort tag erases the entire rewrite site.
      int target = pc_tff_checked_parent(check, parents->kid[0]);
      const PcTffRecord *before = pc_tff_steps.v[target];
      return !a.nvars && !out.nvars && i10_is_true(second->formula) &&
             pc_tff_same_formula(before->formula, record->formula);
    }
    return pc_tf0_instance(check, &a, &out, second->formula, &work);
  }
  if (!pc_tff_mcl_parent(check, parents->kid[1], &b)) {
    return 0;
  }
  pc_tff_mcl_rename(&b);
  if (resolution) {
    return pc_tff_mcl_resolve_ex(check, &a, &b, &out, &work, 1);
  }
  if (demod) {
    return pc_tf0_demod(check, &a, &b, &out, &work) || pc_tf0_demod(check, &b, &a, &out, &work);
  }
  // Removing a tag can expose a variable at the original rewrite site.
  return pc_tff_mcl_superpose_ex(check, &a, &b, &out, &work, 1) ||
         pc_tff_mcl_superpose_ex(check, &b, &a, &out, &work, 1);
}

// The only negative normal form needed here is a negated ground
// conjunction of literals. Retain the source order and every sign.
static int pc_tf0_nnf(I10Form *before, I10Form *after) {
  if (pc_tff_same_formula(before, after)) {
    return 1;
  }
  if (before->kind != I10F_NOT || before->k[0]->kind != I10F_AND ||
      after->kind != I10F_OR || before->k[0]->n != after->n) {
    return 0;
  }
  for (int i = 0; i < after->n; i++) {
    I10Form *part = before->k[0]->k[i];
    if (part->kind != I10F_LIT || !pc_tff_same_formula(pc_tff_negate_form(part), after->k[i])) {
      return 0;
    }
  }
  return 1;
}

static int pc_tf0_formula(PcTffCheck *check, const PcTffRecord *record, const char *rule, PcTffClause *out) {
  const PcGt *src = record->source;
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (!parents->is_list || parents->lossy || parents->nkid != 1 || info->nkid != 1) {
    return 0;
  }
  int id = pc_tff_checked_parent(check, parents->kid[0]);
  if (id < 0 || !check->proof[id].formula) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[id];
  I10Form *before = check->proof[id].formula;
  int truth = pc_tf0_truth(check, record->formula);
  I10Form *after = truth ? i10_ftrue() : pc_tff_mixed_normalized(check, record->formula);
  if (!after || i10_is_false(after)) {
    return 0;
  }
  if (truth && i10_is_true(before) && !pc_tff_same_formula(parent->formula, record->formula)) {
    return 0;
  }
  out->formula = after;
  if (!strcmp(rule, "negated_conjecture")) {
    return parent->role == PC_ROLE_CONJ && pc_tff_file(parent->source) &&
           record->role == PC_ROLE_NEGCONJ && pc_tff_status(info, "cth") &&
           pc_tff_same_formula(pc_tff_negate_form(before), after);
  }
  if (parent->role == PC_ROLE_CONJ || record->role != PC_ROLE_PLAIN) {
    return 0;
  }
  if (!strcmp(rule, "nnf_transformation")) {
    return pc_tff_status(info, "thm") && pc_tf0_nnf(before, after);
  }
  int derived = parent->role != PC_ROLE_AXIOM && pc_tff_gt(parent->source, "inference", 3);
  if (!strcmp(rule, "skolemisation")) {
    return derived && pc_tff_gt(parent->source->kid[0], "nnf_transformation", 0) &&
           pc_tff_status(info, "esa") && pc_tff_same_formula(before, after);
  }
  if (strcmp(rule, "cnf_transformation") || !pc_tff_status(info, derived ? "esa" : "thm")) {
    return 0;
  }
  if (truth) {
    return i10_is_true(before);
  }
  PcTffMixedClause clause = {0};
  return pc_tff_mcl_read(check, record->formula, &clause) && pc_tff_clausify(before, after);
}

static int pc_tf0_step(PcTffCheck *check, const PcTffRecord *record, int index) {
  const PcGt *src = record->source;
  PcTffClause *out = &check->proof[index];
  if (record->decl) {
    return record->decl->res && !strcmp(record->decl->res, "$o") &&
           pc_tff_mixed_decl(check, record, index);
  }
  if (!record->formula || !src || *src->e != ')' || *src->b == '\'') {
    return 0;
  }
  if (record->definition) {
    return pc_tff_mixed_avatar(check, record, index, out);
  }
  if (pc_tff_file(src)) {
    return pc_tff_mixed_file(check, record, out);
  }
  if (pc_tff_gt(src, "introduced", 2) && pc_tff_gt(src->kid[0], "tautology", 0) &&
      src->kid[1]->is_list && !src->kid[1]->lossy && !src->kid[1]->nkid &&
      record->role == PC_ROLE_PLAIN && pc_tf0_truth(check, record->formula)) {
    out->formula = i10_ftrue();
    return 1;
  }
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0) ||
      !pc_tff_group_source(src)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  if (!strcmp(rule, "avatar_sat_refutation")) {
    const PcGt *parents = src->kid[2];
    return record->role == PC_ROLE_PLAIN && i10_is_false(record->formula) &&
           pc_tff_status(src->kid[1], "thm") && src->kid[1]->nkid == 1 &&
           parents->is_list && !parents->lossy && parents->nkid && check->guards.n &&
           pc_tff_avatar_close(check, parents);
  }
  // A negative unit guard and its equivalence imply the complementary
  // ground literal. This is an ordinary consequence, not a SAT premise.
  if (!strcmp(rule, "avatar_contradiction_clause") && src->kid[2]->nkid == 2) {
    const PcGt *parents = pc_tff_mcl_parents(record);
    PcTffMixedClause premise = {0}, body = {0}, after = {0};
    if (!parents || !pc_tff_mcl_parent(check, parents->kid[0], &premise) ||
        premise.n != 1 || !premise.lits[0]->neg) {
      return 0;
    }
    int id = pc_tff_mcl_guard(premise.lits[0], check);
    if (!id || !pc_tff_mcl_guard_body(check, parents->kid[1], id, &body) ||
        body.nvars || body.n != 1 || !pc_tff_mcl_read(check, record->formula, &after)) {
      return 0;
    }
    I10Lit *complement = i10_lit(!body.lits[0]->neg, body.lits[0]->a);
    int work = PC_TFF_MCL_WORK;
    return pc_tff_mcl_same(&complement, 1, &after, &work);
  }
  if (!strncmp(rule, "avatar_", 7)) {
    return pc_tff_mixed_avatar(check, record, index, out);
  }
  if (!strcmp(rule, "cnf_transformation") || !strcmp(rule, "negated_conjecture") ||
      !strcmp(rule, "nnf_transformation") || !strcmp(rule, "skolemisation")) {
    return pc_tf0_formula(check, record, rule, out);
  }
  return pc_tf0_clause(check, record, rule);
}

static int pc_tf0_sorted(int debug) {
  if (pc_tff_steps.n < 2 || pc_tff_steps.n > 512 || pc_tff_inputs.n > 128) {
    return 0;
  }
  int lifted = 0;
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    lifted |= pc_tff_gt(r->source, "introduced", 2) && pc_tff_gt(r->source->kid[0], "tautology", 0);
  }
  PcTffCheck check = {0};
  if (!lifted || !pc_tff_typecheck_originals() || i10_ss_has(&g_te_used_set, "$int") ||
      !pc_tff_mixed_input_load(&check, 0)) {
    return 0;
  }
  int closed = 0;
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    if (closed || !pc_tff_mixed_spelling(r) || i10_sm_get(&check.checked, r->name) ||
        !pc_tf0_step(&check, r, i)) {
      if (debug) {
        fprintf(stderr, "PCDBG sorted TF0 refused record: %s\n", r->name);
      }
      return 0;
    }
    *i10_sm_slot(&check.checked, r->name) = i + 1;
    closed = r->formula && r->role == PC_ROLE_PLAIN && i10_is_false(r->formula);
  }
  if (!closed || check.pending_count != check.introduced_count) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG sorted TF0 verified: %d originals, %d records, %d guards\n",
            pc_tff_inputs.n, pc_tff_steps.n, check.introduced_count);
  }
  return 1;
}
