// Arithmetic decision certificates over integer-valued functions of
// user sorts. Keep a quantified clause distinct from its ground instance,
// and mark a predicate rewrite only after checking the cited equivalence.
enum {
  PC_TFF_INST_LIMIT = 128,
  PC_INST_AXIOM, PC_INST_GOAL, PC_INST_NEG, PC_INST_SK, PC_INST_CLAUSE, PC_INST_BOUND, PC_INST_GROUND
};

typedef struct {
  PcTffCheck check;
  int        kind[PC_TFF_INST_LIMIT];
  u8         used[PC_TFF_INST_LIMIT];
  int        goals, witnesses;
} PcTffInstances;

static int pc_tff_instances_profile(void) {
  if (pc_tff_steps.n < 8 || pc_tff_steps.n > PC_TFF_INST_LIMIT) {
    return 0;
  }
  int bind = 0, rewrite = 0, cut = 0, skolem = 0;
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcGt *src = ((PcTffRecord *)pc_tff_steps.v[i])->source;
    if (pc_tff_gt(src, "inference", 3)) {
      if (pc_tff_gt(src->kid[0], "cancellation", 0)) {
        return 0;
      }
      bind |= pc_tff_gt(src->kid[0], "instantiation", 0);
      rewrite |= pc_tff_gt(src->kid[0], "theory_normalization", 0) && src->kid[2]->nkid == 2;
      skolem |= pc_tff_gt(src->kid[0], "skolemize", 0);
    } else if (src && pc_tff_certificate_steps(src)) {
      cut = 1;
    }
  }
  return bind && rewrite && cut && skolem;
}

// P <=> A = B - k becomes P <=> A + k = B. Build the target over
// the original variables so the two sides share a single renaming.
static I10Form *pc_tff_instances_offset(I10Form *f) {
  if (f->kind != I10F_ALL || f->k[0]->kind != I10F_EQUIV || f->k[0]->n != 2) {
    return NULL;
  }
  I10Form *lhs = f->k[0]->k[0], *rhs = f->k[0]->k[1];
  if (lhs->kind != I10F_LIT || lhs->lit->a->eq || rhs->kind != I10F_LIT ||
      rhs->lit->neg || !rhs->lit->a->eq) {
    return NULL;
  }
  I10Term *diff = rhs->lit->a->r;
  TaNum k;
  if (diff->var || pc_tff_ring_op(diff) != TA_DIFF || !pc_tff_integer(diff->args[1], &k)) {
    return NULL;
  }
  I10Term *args[] = {rhs->lit->a->l, diff->args[1]};
  I10Term *sum    = i10_app(i10_symbol("\x03$sum", 2, 0), args, 2);
  I10Form *moved  = i10_flit(i10_lit(0, i10_atom(1, sum, diff->args[0])));
  return i10_fq(I10F_ALL, f->vs, i10_f2(I10F_EQUIV, 0, lhs, moved));
}

static int pc_tff_instances_file(PcTffInstances *s, const PcTffRecord *r, int i) {
  const PcGt *file = pc_tff_source_file(r->source);
  int moved = file != r->source;
  if ((r->role != PC_ROLE_AXIOM && r->role != PC_ROLE_CONJ) || (moved && r->role != PC_ROLE_AXIOM) ||
      !pc_tff_scalar_file(r->source, file->kid[1]->functor, moved)) {
    return 0;
  }
  I10Form *after = pc_tff_mixed_normalized(&s->check, r->formula);
  if (!after) {
    return 0;
  }
  int matches = 0;
  for (int j = 0; j < pc_tff_inputs.n; j++) {
    const PcTffRecord *source = pc_tff_inputs.v[j];
    if (source->role == r->role && !strcmp(file->kid[1]->functor, source->name)) {
      I10Form *orig = s->check.inputs[j]->formula;
      matches += pc_tff_same_formula(moved ? pc_tff_instances_offset(orig) : orig, after);
    }
  }
  if (matches != 1) {
    return 0;
  }
  s->check.proof[i].formula = after;
  s->kind[i] = r->role == PC_ROLE_CONJ ? PC_INST_GOAL : PC_INST_AXIOM;
  return r->role != PC_ROLE_CONJ || ++s->goals == 1;
}

static int pc_tff_instances_cnf(I10Form *before, I10Form *after) {
  if (before->kind != I10F_ALL || after->kind != I10F_ALL) {
    return 0;
  }
  I10Form *body = before->k[0];
  if (body->kind != I10F_EQUIV || body->n != 2 ||
      body->k[0]->kind != I10F_LIT || body->k[1]->kind != I10F_LIT) {
    return 0;
  }
  I10Form *reverse = i10_f2(I10F_OR, 0, body->k[0], pc_tff_negate_form(body->k[1]));
  return pc_tff_mixed_cnf(before, after, 0) ||
         pc_tff_same_formula(i10_fq(I10F_ALL, before->vs, reverse), after);
}

static int pc_tff_instances_unfold(PcTffCheck *check, I10Form *instance,
                                   I10Form *def, I10Form *after) {
  if (def->kind != I10F_ALL || def->k[0]->kind != I10F_EQUIV || def->k[0]->n != 2 ||
      instance->kind != I10F_OR || instance->n != 2 || instance->k[0]->kind != I10F_LIT ||
      instance->k[0]->lit->a->eq || instance->k[1]->kind != I10F_LIT) {
    return 0;
  }
  I10Form *lhs = def->k[0]->k[0], *rhs = def->k[0]->k[1];
  if (lhs->kind != I10F_LIT || lhs->lit->neg || lhs->lit->a->eq ||
      rhs->kind != I10F_LIT || rhs->lit->neg || !rhs->lit->a->eq) {
    return 0;
  }
  I10Term *values[PC_TFF_BINDINGS] = {0};
  I10Subst subst = {def->vs.v, values, def->vs.n};
  const I10Lit *lit = instance->k[0]->lit;
  if (!pc_tff_match_pattern(lhs->lit->a->l, lit->a->l, &subst)) {
    return 0;
  }
  int work = PC_TFF_MIXED_NODES;
  for (int j = 0; j < def->vs.n; j++) {
    const char *sort = pc_tff_mixed_term_sort(check, values[j], i10_vs_empty(), 0, &work);
    if (!pc_tff_mcl_same_sort(def->vs.v[j]->sort, sort)) {
      return 0;
    }
  }
  I10Form *eq = i10_subst_form(rhs, &subst);
  I10Form *out = i10_f2(I10F_OR, 0, lit->neg ? pc_tff_negate_form(eq) : eq, instance->k[1]);
  return pc_tff_same_formula(out, after);
}

// This profile permits user-sort terms underneath opaque integer
// functions. Only integer equations and $less can enter a certificate.
static int pc_tff_instances_ground(PcTffCheck *check, PcTffClause *out) {
  I10Form *f = out->formula;
  int work = PC_TFF_MIXED_NODES;
  out->n = f->kind == I10F_OR ? f->n : 1;
  if (out->n > PC_TFF_MAX_LITS) {
    return 0;
  }
  for (int i = 0; i < out->n; i++) {
    const I10Form *part = f->kind == I10F_OR ? f->k[i] : f;
    if (part->kind != I10F_LIT) {
      return 0;
    }
    const I10Lit *lit = part->lit;
    I10Term *term = lit->a->l;
    if (lit->a->eq) {
      const char *sort = pc_tff_mixed_term_sort(check, term, i10_vs_empty(), 0, &work);
      if (!pc_tff_mcl_same_sort(sort, "$int")) {
        return 0;
      }
    } else if (!pc_tff_integer_less(term)) {
      return 0;
    }
    out->lits[i] = (PcTffLit){lit->a, lit->neg};
  }
  return 1;
}

static int pc_tff_instances_step(PcTffInstances *s, const PcTffRecord *r, int i) {
  PcTffCheck *check = &s->check;
  PcTffClause *out = &check->proof[i];
  const PcGt *src = r->source;
  if (r->decl) {
    return !i && r->decl->res && !i10_builtin_sort(r->decl->res) && pc_tff_mixed_decl(check, r, i);
  }
  if (!src || *src->e != ')' || !r->formula || r->definition ||
      i10_is_false(r->formula) != (i == pc_tff_steps.n - 1)) {
    return 0;
  }
  if (pc_tff_source_file(src)) {
    return pc_tff_instances_file(s, r, i);
  }
  if (pc_tff_gt(src, "introduced", 2)) {
    out->formula = pc_tff_mixed_normalized(check, r->formula);
    if (r->role != PC_ROLE_PLAIN || !out->formula || !pc_tff_instances_ground(check, out)) {
      return 0;
    }
    s->kind[i] = PC_INST_GROUND;
    if (pc_tff_trichotomy_source(src)) {
      return pc_tff_trichotomy(out);
    }
    const PcGt *steps = pc_tff_certificate_steps(src);
    return steps && steps->nkid == 2 && pc_tff_gt(steps->kid[0], "cut", 3) &&
           pc_tff_certificate(out, steps);
  }
  if (!pc_tff_euf_word(src, "inference", 3) || !pc_tff_euf_word(src->kid[0], NULL, 0)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (!info->is_list || info->lossy || !info->nkid ||
      !pc_tff_euf_word(info->kid[0], "status", 1) || !pc_tff_euf_word(info->kid[0]->kid[0], NULL, 0) ||
      !parents->is_list || parents->lossy || parents->nkid < 1 || parents->nkid > 2) {
    return 0;
  }
  int ids[2] = {-1, -1};
  for (int j = 0; j < parents->nkid; j++) {
    ids[j] = pc_tff_checked_parent(check, parents->kid[j]);
    if (ids[j] < 0 || ids[j] >= i || *parents->kid[j]->b == '\'') {
      return 0;
    }
    s->used[ids[j]] = 1;
  }
  int a = ids[0], b = ids[1];
  I10Form *before = check->proof[a].formula;
  if (!strcmp(rule, "negated_conjecture")) {
    s->kind[i] = PC_INST_NEG;
    return b < 0 && s->kind[a] == PC_INST_GOAL && pc_tff_mixed_input_step(check, r, i) == 1;
  }
  if (r->role != PC_ROLE_PLAIN) {
    return 0;
  }
  if (!strcmp(rule, "skolemize")) {
    s->kind[i] = PC_INST_SK;
    return b < 0 && s->kind[a] == PC_INST_NEG && ++s->witnesses == 1 &&
           pc_tff_mixed_witness(check, info, before, r->formula, out);
  }
  if (!pc_tff_status(info, "thm") || !(out->formula = pc_tff_mixed_normalized(check, r->formula))) {
    return 0;
  }
  if (!strcmp(rule, "instantiation")) {
    s->kind[i] = PC_INST_BOUND;
    return b < 0 && s->kind[a] == PC_INST_CLAUSE &&
           pc_tff_mixed_unit_instance(check, info, before, out->formula);
  }
  if (info->nkid != 1) {
    return 0;
  }
  if (!strcmp(rule, "clausify") && b < 0 && s->kind[a] == PC_INST_AXIOM) {
    s->kind[i] = PC_INST_CLAUSE;
    return pc_tff_instances_cnf(before, out->formula);
  }
  s->kind[i] = PC_INST_GROUND;
  if (!pc_tff_instances_ground(check, out)) {
    return 0;
  }
  if (!strcmp(rule, "clausify")) {
    return b < 0 && s->kind[a] == PC_INST_SK && pc_tff_mixed_cnf(before, out->formula, 1);
  }
  if (!strcmp(rule, "theory_normalization")) {
    return s->kind[a] == PC_INST_BOUND && b >= 0 && s->kind[b] == PC_INST_AXIOM &&
           pc_tff_instances_unfold(check, before, check->proof[b].formula, out->formula);
  }
  if (s->kind[a] != PC_INST_GROUND) {
    return 0;
  }
  if (!strcmp(rule, "factoring")) {
    return b < 0 && pc_tff_factor_ground(&check->proof[a], out);
  }
  return !strcmp(rule, "resolution") && b >= 0 && b != a && s->kind[b] == PC_INST_GROUND &&
         pc_tff_resolve_ground(&check->proof[a], &check->proof[b], out);
}

static int pc_tff_instances_check(int debug) {
  PcTffInstances s = {0};
  if (!pc_tff_mixed_input_init(&s.check)) {
    return 0;
  }
  // Duplicate labels must originate in different includes. The full
  // typed formula still has to identify one and only one of them.
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    for (int j = 0; j < i; j++) {
      const PcTffRecord *p = pc_tff_inputs.v[j];
      if (!strcmp(r->name, p->name) &&
          (!r->include_group || !p->include_group || r->include_group == p->include_group)) {
        return 0;
      }
    }
  }
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    if (!pc_tff_mixed_spelling(r) || i10_sm_get(&s.check.checked, r->name) ||
        !pc_tff_instances_step(&s, r, i)) {
      if (debug) {
        fprintf(stderr, "PCDBG typed arithmetic instance refused: %s\n", r->name);
      }
      return 0;
    }
    *i10_sm_slot(&s.check.checked, r->name) = i + 1;
  }
  for (int i = 1; i < pc_tff_steps.n - 1; i++) {
    if (!s.used[i]) {
      return 0;
    }
  }
  if (s.goals != 1 || s.witnesses != 1 || s.check.introduced_count != 1 ||
      s.check.pending_count != 1 || s.kind[pc_tff_steps.n - 1] != PC_INST_GROUND) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG typed arithmetic instances verified: %d records\n", pc_tff_steps.n);
  }
  return 1;
}
