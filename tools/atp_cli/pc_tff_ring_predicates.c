// Mixed source signature, integer proof binders and equations. Other
// sorts only occur inside declared applications such as P(box(X)).
static int pc_tff_ring_size(const I10Form *form, int depth, int *work) {
  if (!form || depth >= PC_TFF_MCL_DEPTH || (*work)-- <= 0 ||
      form->vs.n > PC_TFF_CL_VARS) {
    return 0;
  }
  if (form->kind == I10F_LIT) {
    const I10Atom *a = form->lit->a;
    return pc_tff_mcl_term_bound(a->l, 0, work) &&
           (!a->eq || pc_tff_mcl_term_bound(a->r, 0, work));
  }
  for (int j = 0; j < form->n; j++) {
    if (!pc_tff_ring_size(form->k[j], depth + 1, work)) {
      return 0;
    }
  }
  return 1;
}

// A < B implies C < D if A-B equals C-D plus the claimed gap.
// The open order law preserves the difference. Ground weakening drops
// exactly one. Products can cancel without treating a square as linear.
static int pc_tff_ring_order(I10Form *form, int unit) {
  I10VSet vars = pc_tff_strip_universal(&form);
  if ((unit ? vars.n != 0 : vars.n != 3) || form->kind != I10F_OR || form->n != 2) {
    return 0;
  }
  I10Term *a = pc_tff_signed_less(form->k[0], 1);
  I10Term *b = pc_tff_signed_less(form->k[1], 0);
  return a && b && pc_tff_ring_difference(a, b, unit);
}

static int pc_tff_ring_file(PcTffCheck *check, const PcTffRecord *record, I10Form *actual) {
  const PcGt *file = pc_tff_source_file(record->source);
  int normalize = file != record->source;
  int i = i10_sm_get(&check->originals, file->kid[1]->functor) - 1;
  if (i < 0 || !check->inputs[i]) {
    return 0;
  }
  const PcTffRecord *source = pc_tff_inputs.v[i];
  if (record->role != source->role || !pc_tff_scalar_file(record->source, source->name, normalize)) {
    return 0;
  }
  I10Form *before = pc_tff_normalized(check, source->formula);
  if (!normalize) {
    return record->role == PC_ROLE_CONJ && pc_tff_same_formula(before, actual);
  }
  return record->role == PC_ROLE_AXIOM && !pc_tff_same_formula(before, actual) &&
         pc_tff_match_formula(before, actual, PC_TFF_RING_BOUND);
}

// In a conjunction, an independent universal over one literal may be
// lifted after replacing existential binders by fresh constants. No
// existential is ever traversed under a universal.
static I10Form *pc_tff_ring_strip(I10Form *f, PcTffSkolem *intro, I10VSet *kept) {
  if (f->kind == I10F_EX) {
    if (f->vs.n != 1 || !f->vs.v[0]->sort || strcmp(f->vs.v[0]->sort, "$int")) {
      return NULL;
    }
    I10Term *value = pc_tff_fresh_constant(intro, f->vs.v[0]);
    I10Subst subst = {f->vs.v, &value, 1};
    return value ? pc_tff_ring_strip(i10_subst_form(f->k[0], &subst), intro, kept) : NULL;
  }
  if (f->kind == I10F_AND && f->n == 2) {
    I10Form *a = pc_tff_ring_strip(f->k[0], intro, kept);
    I10Form *b = pc_tff_ring_strip(f->k[1], intro, kept);
    return a && b ? i10_f2(I10F_AND, 0, a, b) : NULL;
  }
  if (f->kind == I10F_ALL) {
    if (kept->n || !pc_tff_one_int_binder(f)) {
      return NULL;
    }
    *kept = f->vs;
    f = f->k[0];
  }
  return f->kind == I10F_LIT || (f->kind == I10F_NOT && f->k[0]->kind == I10F_LIT) ? f : NULL;
}

static int pc_tff_ring_skolem(PcTffCheck *check, const PcTffRecord *record,
                               const PcTffRecord *parent) {
  const PcGt *info = record->source->kid[1];
  if (record->role != PC_ROLE_PLAIN || parent->role != PC_ROLE_PLAIN ||
      !pc_tff_gt(parent->source, "inference", 3) ||
      !pc_tff_gt(parent->source->kid[0], "nnf_transformation", 0) ||
      !pc_tff_status(info, "esa") || info->nkid != 4 ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2) ||
      !pc_tff_gt(info->kid[1]->kid[0], "skolem", 0)) {
    return 0;
  }
  const PcGt *names = info->kid[1]->kid[1];
  if (!names->is_list || names->lossy || names->nkid != 2) {
    return 0;
  }
  PcTffSkolem intro = {check, info, names, 0};
  I10VSet kept = i10_vs_empty();
  I10Form *body = pc_tff_ring_strip(parent->formula, &intro, &kept);
  if (!body || intro.used != 2 || kept.n != 1) {
    return 0;
  }
  I10Form *expected = i10_fq(I10F_ALL, kept, body);
  return pc_tff_same_formula(pc_tff_normalized(check, expected), pc_tff_normalized(check, record->formula));
}

// Preserve every signed predicate in place. Each parallel occurrence
// must match the same equality direction, with its own local instance.
static int pc_tff_ring_rewrite(I10Form *rule, I10Form *target, I10Form *after) {
  PcTffClausal a, b, c;
  if (!pc_tff_cl_body(rule, &a) || a.n != 1 || a.lit[0]->neg || !a.lit[0]->a->eq ||
      !pc_tff_cl_body(target, &b) || !pc_tff_cl_body(after, &c) || b.n != c.n ||
      b.vars.n != c.vars.n) {
    return 0;
  }
  PcTffDemod step = {.vars = a.vars, .equality = a.lit[0]->a};
  I10Term *images[PC_TFF_CL_VARS];
  for (int i = 0; i < b.vars.n; i++) {
    images[i] = i10_var_term(b.vars.v[i]);
  }
  I10Subst rename = {c.vars.v, images, c.vars.n};
  for (int i = 0; i < b.n; i++) {
    if (b.lit[i]->a->eq || c.lit[i]->a->eq || b.lit[i]->neg != c.lit[i]->neg ||
        !pc_tff_demod_term(&step, b.lit[i]->a->l, i10_subst_term(c.lit[i]->a->l, &rename))) {
      return 0;
    }
  }
  return step.direction != 0;
}

static int pc_tff_ring_step(PcTffCheck *check, const PcTffRecord *record, int i) {
  const I10Decl *decl = record->decl;
  const PcGt *src = record->source;
  if (decl) {
    if (src || decl->is_sort || decl->ntv || decl->tarity || decl->nargs || strcmp(decl->res, "$int") ||
        !te_word(decl->name, 0) || pc_tff_type(check, decl->name) ||
        i10_sm_get(&check->pending_types, decl->name) || check->pending_count >= 2) {
      return 0;
    }
    *i10_sm_slot(&check->pending_types, decl->name) = i + 1;
    check->pending_count++;
    return 1;
  }
  int work = PC_TFF_MCL_NODES;
  if (!src || *src->e != ')' || !pc_tff_ring_size(record->formula, 0, &work)) {
    return 0;
  }
  const PcGt *file = pc_tff_source_file(src);
  if (file) {
    return pc_tff_ring_file(check, record, pc_tff_normalized(check, record->formula));
  }
  if (strchr(record->text, '\'')) {
    return 0;
  }
  if (pc_tff_theory_axiom(src)) {
    I10Form *form = pc_tff_normalized(check, record->formula);
    return record->role == PC_ROLE_AXIOM && form &&
           (pc_tff_integer_identity(form) || pc_tff_ring_order(form, 0));
  }
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0)) {
    return 0;
  }
  const PcGt *parents = src->kid[2];
  const PcGt *rule = src->kid[0];
  if (!parents->is_list || parents->lossy || !parents->nkid) {
    return 0;
  }
  if (pc_tff_gt(rule, "arithmetic_tautology", 0)) {
    check->allow_pending = 1;
    I10Form *form = pc_tff_normalized(check, record->formula);
    check->allow_pending = 0;
    return pc_tff_mcl_parents(record) && parents->nkid == 1 &&
           pc_tff_theory_arithmetic(parents->kid[0]) && form && pc_tff_ring_order(form, 1);
  }
  if (i10_is_false(record->formula)) {
    // The ordinary mixed clause reader requires a nonempty result.
    // Close only on two cited, complementary ground units.
    PcTffMixedClause a = {0}, b = {0};
    return pc_tff_gt(rule, "resolution", 0) && pc_tff_mcl_parents(record) && parents->nkid == 2 &&
           pc_tff_mcl_parent(check, parents->kid[0], &a) &&
           pc_tff_mcl_parent(check, parents->kid[1], &b) &&
           a.n == 1 && b.n == 1 && !a.nvars && !b.nvars &&
           a.lits[0]->neg != b.lits[0]->neg && tff_proof_eq_atom(a.lits[0]->a, b.lits[0]->a);
  }
  if (pc_tff_gt(rule, "resolution", 0) || pc_tff_gt(rule, "superposition", 0)) {
    return pc_tff_mixed_clausal(check, record, &check->proof[i]);
  }
  int a = pc_tff_checked_parent(check, parents->kid[0]);
  if (a < 0) {
    return 0;
  }
  const PcTffRecord *p = pc_tff_steps.v[a];
  if (pc_tff_gt(rule, "demodulation", 0)) {
    if (!pc_tff_mcl_parents(record) || parents->nkid != 2 || p->role != PC_ROLE_PLAIN) {
      return 0;
    }
    int b = pc_tff_checked_parent(check, parents->kid[1]);
    if (b < 0 || ((const PcTffRecord *)pc_tff_steps.v[b])->role != PC_ROLE_PLAIN) {
      return 0;
    }
    I10Form *left = pc_tff_normalized(check, p->formula);
    I10Form *right = pc_tff_normalized(check, ((const PcTffRecord *)pc_tff_steps.v[b])->formula);
    I10Form *after = pc_tff_normalized(check, record->formula);
    return pc_tff_ring_rewrite(left, right, after) || pc_tff_ring_rewrite(right, left, after);
  }
  if (parents->nkid != 1) {
    return 0;
  }
  if (pc_tff_gt(rule, "skolemisation", 0)) {
    return pc_tff_ring_skolem(check, record, p);
  }
  if (pc_tff_gt(rule, "cnf_transformation", 0)) {
    int sk = pc_tff_gt(p->source, "inference", 3) && pc_tff_gt(p->source->kid[0], "skolemisation", 0);
    if ((!sk && p->role != PC_ROLE_AXIOM) || !pc_tff_status(src->kid[1], sk ? "esa" : "thm")) {
      return 0;
    }
  } else if (!pc_tff_gt(rule, "negated_conjecture", 0) &&
             !(pc_tff_gt(rule, "nnf_transformation", 0) && p->role == PC_ROLE_NEGCONJ)) {
    return 0;
  }
  return pc_tff_structural_step(check, record, &check->proof[i]);
}

static int pc_tff_ring_predicates(int debug) {
  if (pc_tff_inputs.n > 128 || pc_tff_steps.n > 128 || !pc_tff_steps.n) {
    return 0;
  }
  int mixed = 0, normalized = 0, arithmetic = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    mixed |= r->decl && r->decl->is_sort;
  }
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    if (pc_tff_gt(r->source, "inference", 3)) {
      normalized |= pc_tff_gt(r->source->kid[0], "theory_normalization", 0);
      arithmetic |= pc_tff_gt(r->source->kid[0], "arithmetic_tautology", 0);
    }
  }
  if (!mixed || !normalized || !arithmetic) {
    return 0;
  }
  PcTffCheck check = {.ring_predicates = 1};
  check.inputs = i10_alloc((size_t)pc_tff_inputs.n * sizeof *check.inputs);
  check.proof = i10_alloc((size_t)pc_tff_steps.n * sizeof *check.proof);
  if (!pc_tff_index_originals(&check, debug) || check.mixed_euf || check.mixed_predicates) {
    return 0;
  }
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    if (!pc_tff_mixed_spelling(r) || i10_sm_get(&check.checked, r->name) || r->definition ||
        (i + 1 == pc_tff_steps.n) != (r->formula && i10_is_false(r->formula))) {
      return 0;
    }
    int ok = pc_tff_ring_step(&check, r, i);
    if (debug) {
      fprintf(stderr, "PCDBG typed ring step=%s verdict=%s\n", r->name, ok ? "VALID" : "UNKNOWN");
    }
    if (!ok) {
      return 0;
    }
    *i10_sm_slot(&check.checked, r->name) = i + 1;
  }
  if (check.pending_count != 2 || check.introduced_count != check.pending_count) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG typed ring predicates verified: %d records\n", pc_tff_steps.n);
  }
  return 1;
}
