// Check a sorted refutation without erasing any of the original symbols.
// Only the cited formulas enter integer reasoning. Other declarations
// and formulas, including real-valued terms, must still typecheck.
static int pc_tff_order_add(const I10Term *term, I10Name *x, I10Name *z) {
  return term->fun && term->nargs == 2 && pc_tff_ring_op(term) == TA_SUM &&
         term->args[0]->var == x &&
         (z ? term->args[1]->var == z : pc_tff_exact_zero_or_one(term->args[1], 1));
}

static int pc_tff_order_law(const I10Form *form) {
  if (form->kind == I10F_LIT) {
    I10Atom *eq = form->lit->a;
    TaNum args[2], expected, actual;
    return !form->lit->neg && eq->eq && eq->l->fun && eq->l->nargs == 2 &&
           pc_tff_ring_op(eq->l) == TA_SUM &&
           pc_tff_integer(eq->l->args[0], &args[0]) && pc_tff_integer(eq->l->args[1], &args[1]) &&
           ta_eval(TA_SUM, TA_INT, args, &expected) &&
           pc_tff_integer(eq->r, &actual) && expected.n == actual.n;
  }
  if (form->kind != I10F_ALL || (form->vs.n != 2 && form->vs.n != 3)) {
    return 0;
  }
  for (int i = 0; i < form->vs.n; i++) {
    if (strcmp(form->vs.v[i]->sort, "$int")) {
      return 0;
    }
  }
  I10Name *x = form->vs.v[0], *y = form->vs.v[1];
  I10Form *body = form->k[0];
  int asymmetric = body->kind == I10F_NOT;
  if (asymmetric) {
    body = body->k[0];
  }
  if (body->kind != (asymmetric ? I10F_AND : I10F_OR) || body->n != 2) {
    return 0;
  }
  I10Term *a = pc_tff_signed_less(body->k[0], form->vs.n == 3);
  I10Term *b = pc_tff_signed_less(body->k[1], 0);
  if (!a || !b || a->args[0]->var != x || a->args[1]->var != y) {
    return 0;
  }
  if (form->vs.n == 3) {
    I10Name *z = form->vs.v[2];
    return !asymmetric && pc_tff_order_add(b->args[0], x, z) && pc_tff_order_add(b->args[1], y, z);
  }
  // The discrete alternative to x < y is y < x + 1.
  return b->args[0]->var == y &&
         (asymmetric ? b->args[1]->var == x : pc_tff_order_add(b->args[1], x, NULL));
}

// The typed parser assigns each binder a distinct identity. Substitute
// only an explicit, nonrecursive witness in the scope of its equation.
static I10Form *pc_tff_order_original(PcTffCheck *check, I10Form *form, int normalized) {
  if (form->kind != I10F_ALL) {
    return NULL;
  }
  I10Form *body = form->k[0];
  int solved = 0;
  while (body->kind == I10F_EX) {
    if (!normalized || body->vs.n != 1 || ++solved > 4) {
      return NULL;
    }
    I10Name *x = body->vs.v[0];
    I10Form *pair = body->k[0];
    if (pair->kind != I10F_AND || pair->n != 2 || pair->k[0]->kind != I10F_LIT) {
      return NULL;
    }
    I10Lit *lit = pair->k[0]->lit;
    if (lit->neg || !lit->a->eq || lit->a->l->var != x || tn_occurs(lit->a->r, x)) {
      return NULL;
    }
    body = tf_sub_form(pair->k[1], x, lit->a->r);
  }
  if (normalized != (solved > 0)) {
    return NULL;
  }
  if (body->kind == I10F_LIT && !body->lit->a->eq) {
    I10Term *term = body->lit->a->l;
    if (term->fun && term->nargs == 2 && !strcmp(term->fun->name->base, "\x03$lesseq")) {
      I10Term *args[] = {term->args[1], term->args[0]};
      I10Term *less = i10_app(i10_symbol("\x03$less", 2, 1), args, 2);
      body = i10_flit(i10_lit(!body->lit->neg, i10_atom(0, less, NULL)));
    }
  }
  return pc_tff_mixed_normalized(check, i10_fq(I10F_ALL, form->vs, body));
}

static int pc_tff_order_leaf(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  I10Form *after = pc_tff_mixed_normalized(check, record->formula);
  if (!after) {
    return 0;
  }
  out->formula = after;
  const PcGt *src = record->source;
  if (pc_tff_theory_axiom(src)) {
    return *src->kid[0]->b == 't' && pc_tff_order_law(after);
  }
  const PcGt *file = pc_tff_source_file(src);
  if (!file) {
    return 0;
  }
  int index = *i10_sm_slot(&check->originals, file->kid[1]->functor) - 1;
  if (index < 0) {
    return 0;
  }
  const PcTffRecord *in = pc_tff_inputs.v[index];
  if (!in->formula || in->role != PC_ROLE_AXIOM || !pc_tff_scalar_file(src, in->name, src != file)) {
    return 0;
  }
  I10Form *before = pc_tff_order_original(check, in->formula, src != file);
  return before && pc_tff_same_formula(before, after);
}

static int pc_tff_order_close(PcTffCheck *check, const PcTffRecord *record) {
  const PcGt *parents = pc_tff_mcl_parents(record);
  PcTffMixedClause clause = {0};
  if (!parents || parents->nkid != 2 || !pc_tff_theory_arithmetic(parents->kid[1]) ||
      !pc_tff_mcl_parent(check, parents->kid[0], &clause) ||
      clause.n != 1 || clause.nvars != 1 || strcmp(clause.vars[0]->sort, "$int")) {
    return 0;
  }
  // Instantiating ![X:$int]: k < X at k produces k < k.
  I10Lit *lit = clause.lits[0];
  I10Term *less = lit->a->l;
  TaNum k;
  return !lit->neg && !lit->a->eq && pc_tff_integer_less(less) &&
         pc_tff_integer(less->args[0], &k) && less->args[1]->var == clause.vars[0];
}

static int pc_tff_order_step(PcTffCheck *check, const PcTffRecord *record, int index) {
  const PcGt *src = record->source;
  PcTffClause *out = &check->proof[index];
  if (!record->formula || record->decl || record->definition || !src || *src->b == '\'') {
    return 0;
  }
  if (record->role == PC_ROLE_AXIOM && !record->hypothesis) {
    return pc_tff_order_leaf(check, record, out);
  }
  if (record->role != PC_ROLE_PLAIN || !pc_tff_gt(src, "inference", 3) ||
      !pc_tff_gt(src->kid[0], NULL, 0) || *src->kid[0]->b == '\'') {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  if (index == pc_tff_steps.n - 1) {
    return !strcmp(rule, "evaluation") && i10_is_false(record->formula) && pc_tff_order_close(check, record);
  }
  if (!strcmp(rule, "cnf_transformation") || !strcmp(rule, "nnf_transformation")) {
    return pc_tf0_formula(check, record, rule, out);
  }
  return pc_tff_mixed_clausal(check, record, out);
}

static int pc_tff_shift_order(int debug) {
  if (pc_tff_inputs.n > 512 || pc_tff_steps.n < 2 || pc_tff_steps.n > 64) {
    return 0;
  }
  const PcTffRecord *last = pc_tff_steps.v[pc_tff_steps.n - 1];
  PcTffCheck check = {.mixed_predicates = 1};
  if (!last->formula || !i10_is_false(last->formula) || last->role != PC_ROLE_PLAIN ||
      !pc_tff_gt(last->source, "inference", 3) || !pc_tff_gt(last->source->kid[0], "evaluation", 0) ||
      !pc_tff_check_signature(1, &check)) {
    return 0;
  }
  check.proof = i10_alloc((size_t)pc_tff_steps.n * sizeof *check.proof);
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *record = pc_tff_steps.v[i];
    if (!pc_tff_mixed_spelling(record) || i10_sm_get(&check.checked, record->name) ||
        !pc_tff_order_step(&check, record, i)) {
      if (debug) {
        fprintf(stderr, "PCDBG sorted integer order refused: %s\n", record->name);
      }
      return 0;
    }
    *i10_sm_slot(&check.checked, record->name) = i + 1;
  }
  if (debug) {
    fprintf(stderr, "PCDBG sorted integer order verified: %d originals, %d records\n",
            pc_tff_inputs.n, pc_tff_steps.n);
  }
  return 1;
}
