// The direct TFF writer instantiates entire universal clauses before
// resolving ground units. A user-sort witness and a negative predicate
// goal distinguish this path from the existing equality-only profile.
static int pc_tff_mixed_unit_profile(void) {
  int mixed = 0, witness = 0, instance = 0, skolem = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *record = pc_tff_inputs.v[i];
    const I10Form *goal = record->formula;
    if (record->role != PC_ROLE_CONJ || !goal || goal->kind != I10F_ALL) {
      continue;
    }
    const I10Form *body = goal->k[0];
    if (body->kind != I10F_NOT || body->k[0]->kind != I10F_LIT || body->k[0]->lit->a->eq) {
      return 0;
    }
    int integer = 0, user = 0;
    for (int j = 0; j < goal->vs.n; j++) {
      const char *sort = goal->vs.v[j]->sort;
      integer |= sort && !strcmp(sort, "$int");
      user |= sort && !i10_builtin_sort(sort);
    }
    mixed = integer && user;
  }
  for (int i = 0; mixed && i < pc_tff_steps.n; i++) {
    const PcTffRecord *record = pc_tff_steps.v[i];
    const I10Decl *decl = record->decl;
    witness |= decl && !decl->is_sort && decl->res && !i10_builtin_sort(decl->res);
    const PcGt *src = record->source;
    if (pc_tff_gt(src, "inference", 3)) {
      instance |= pc_tff_gt(src->kid[0], "instantiation", 0);
      skolem |= pc_tff_gt(src->kid[0], "skolemize", 0);
    }
  }
  return witness && instance && skolem;
}

static int pc_tff_mixed_unit_instance(PcTffCheck *check, const PcGt *info, I10Form *before,
                                      const I10Form *after) {
  I10Term *values[PC_TFF_BINDINGS];
  if (before->kind != I10F_ALL || !pc_tff_named_bindings(info, 1, before->vs, values) || g_i10_tf1) {
    return 0;
  }
  int work = PC_TFF_MIXED_NODES;
  for (int i = 0; i < before->vs.n; i++) {
    const char *sort = pc_tff_mixed_term_sort(check, values[i], i10_vs_empty(), 0, &work);
    if (!pc_tff_mcl_same_sort(before->vs.v[i]->sort, sort)) {
      return 0;
    }
  }
  I10Subst subst = {before->vs.v, values, before->vs.n};
  return pc_tff_same_formula(i10_subst_form(before->k[0], &subst), after);
}

static int pc_tff_mixed_unit_resolve(PcTffCheck *check, const PcTffRecord *record, int last,
                                      int witness) {
  const PcGt *parents = pc_tff_mcl_parents(record);
  if (!parents || parents->nkid != 2 || last != i10_is_false(record->formula)) {
    return 0;
  }
  PcTffMixedClause premise[2] = {0}, out = {0};
  int pivot = 0;
  for (int j = 0; j < 2; j++) {
    int id = pc_tff_checked_parent(check, parents->kid[j]);
    if (id < 0 || ((PcTffRecord *)pc_tff_steps.v[id])->role != PC_ROLE_PLAIN ||
        !pc_tff_mcl_parent(check, parents->kid[j], &premise[j]) || premise[j].nvars) {
      return 0;
    }
    pivot += id == witness;
  }
  // An empty mixed clause is admissible only as the last inference,
  // with the checked Skolem unit and its exact complement as parents.
  if (last) {
    if (pivot != 1 || premise[0].n != 1 || premise[1].n != 1) {
      return 0;
    }
  } else if (pivot || !pc_tff_mcl_read(check, record->formula, &out) || out.nvars || out.n != 1) {
    return 0;
  }
  int work = PC_TFF_MCL_WORK;
  return pc_tff_mcl_resolve(check, &premise[0], &premise[1], &out, &work);
}

static int pc_tff_mixed_unit_step(PcTffCheck *check, const PcTffRecord *record, int i, int *witness) {
  const PcGt *src = record->source;
  int last = i + 1 == pc_tff_steps.n;
  if (record->definition || !pc_tff_mixed_spelling(record)) {
    return 0;
  }
  if (record->decl) {
    return !last && !record->decl->is_sort && strcmp(record->decl->res, "$o") &&
           pc_tff_mixed_decl(check, record, i);
  }
  PcTffClause *out = &check->proof[i];
  if (pc_tff_file(src)) {
    PcTffMixedClause clause = {0};
    return !last && pc_tff_mixed_file(check, record, out) &&
           pc_tff_mcl_read(check, record->formula, &clause) && clause.nvars;
  }
  if (!pc_tff_euf_word(src, "inference", 3) || !pc_tff_euf_word(src->kid[0], NULL, 0)) {
    return 0;
  }
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  const char *rule = src->kid[0]->functor;
  if (!info->is_list || info->lossy || !info->nkid || !pc_tff_euf_word(info->kid[0], "status", 1) ||
      !pc_tff_euf_word(info->kid[0]->kid[0], NULL, 0) || !parents->is_list || parents->lossy) {
    return 0;
  }
  if (!strcmp(rule, "resolution")) {
    return pc_tff_mixed_unit_resolve(check, record, last, *witness);
  }
  if (last || parents->nkid != 1) {
    return 0;
  }
  if (!strcmp(rule, "negated_conjecture")) {
    return pc_tff_mixed_input_step(check, record, i) == 1;
  }
  int id = pc_tff_checked_parent(check, parents->kid[0]);
  if (id < 0 || record->role != PC_ROLE_PLAIN || !check->proof[id].formula) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[id];
  I10Form *before = check->proof[id].formula;
  if (!strcmp(rule, "skolemize")) {
    for (int j = 2; j < info->nkid; j++) {
      const PcGt *bind = info->kid[j];
      if (!pc_tff_euf_word(bind, "bind", 2) ||
          !pc_tff_euf_word(bind->kid[1], NULL, 0) || !te_word(bind->kid[1]->functor, 0)) {
        return 0;
      }
    }
    if (*witness >= 0 || parent->role != PC_ROLE_NEGCONJ || record->formula->kind != I10F_LIT ||
        !pc_tff_mixed_skolem_step(check, info, before, record->formula, out) ||
        out->n != 1 || out->binder || out->lits[0].neg || out->lits[0].atom->eq) {
      return 0;
    }
    *witness = i;
    return 1;
  }
  PcTffMixedClause clause = {0};
  if (!pc_tff_status(info, "thm") || !pc_tff_mcl_read(check, record->formula, &clause)) {
    return 0;
  }
  out->formula = pc_tff_mixed_normalized(check, record->formula);
  if (!out->formula) {
    return 0;
  }
  if (!strcmp(rule, "instantiation")) {
    return parent->role == PC_ROLE_PLAIN && !clause.nvars &&
           pc_tff_mixed_unit_instance(check, info, before, out->formula);
  }
  if (strcmp(rule, "clausify") || info->nkid != 1) {
    return 0;
  }
  if (parent->role == PC_ROLE_AXIOM) {
    return clause.nvars && pc_tff_same_formula(before, out->formula);
  }
  if (parent->role != PC_ROLE_PLAIN || before->kind != I10F_LIT || !before->lit->neg ||
      !before->lit->a->eq || clause.nvars || clause.n != 1 || !clause.lits[0]->neg) {
    return 0;
  }
  const I10Atom *a = before->lit->a, *b = clause.lits[0]->a;
  return b->eq && i10_eq_term(a->l, b->r) && i10_eq_term(a->r, b->l);
}

static int pc_tff_mixed_unit_check(int debug) {
  PcTffCheck check = {0};
  if (!pc_tff_typecheck_originals() || !pc_tff_mixed_input_init(&check)) {
    return 0;
  }
  int witness = -1;
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *record = pc_tff_steps.v[i];
    int ok = !i10_sm_get(&check.checked, record->name) &&
             pc_tff_mixed_unit_step(&check, record, i, &witness);
    if (debug) {
      const PcGt *src = record->source;
      const char *rule = pc_tff_gt(src, "inference", 3) && pc_tff_gt(src->kid[0], NULL, 0)
                           ? src->kid[0]->functor : src && !src->is_list ? src->functor : "type";
      fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=%s\n",
              record->name, rule, ok ? "VALID" : "UNKNOWN");
    }
    if (!ok) {
      return 0;
    }
    *i10_sm_slot(&check.checked, record->name) = i + 1;
  }
  if (witness < 0 || check.pending_count != check.introduced_count) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG typed mixed unit verified\n");
  }
  return 1;
}
