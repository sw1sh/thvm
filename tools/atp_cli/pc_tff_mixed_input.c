// Monomorphic, one universal block per formula. Check every original
// independently of the clauses cited by the proof. Only integers and
// declared user sorts can be equality operands or function arguments.
enum { PC_TFF_MIXED_NODES = 512, PC_TFF_MIXED_DEPTH = 32, PC_TFF_MIXED_ARITY = 8 };

static const char *pc_tff_mixed_term_sort(PcTffCheck *check, const I10Term *term,
                                          I10VSet bound, int depth, int *work) {
  if (!term || term->fool != I10X_PLAIN || depth >= PC_TFF_MIXED_DEPTH || --*work < 0) {
    return NULL;
  }
  if (term->var) {
    for (int i = 0; i < bound.n; i++) {
      if (term->var == bound.v[i]) {
        return bound.v[i]->sort;
      }
    }
    return NULL;
  }
  if (!term->fun || term->nargs != term->fun->arity || term->nargs > PC_TFF_MIXED_ARITY) {
    return NULL;
  }
  const char *name = term->fun->name->base;
  const char *result = NULL;
  const char *const *args = NULL;
  if (name[0] == '\x01') {
    TaNum num;
    return !term->fun->pred && !term->nargs && pc_tff_integer(term, &num) ? "$int" : NULL;
  }
  if (name[0] == '\x03') {
    if (term->nargs != 2) {
      return NULL;
    }
    if (!strcmp(name + 1, "$sum") || !strcmp(name + 1, "$difference")) {
      result = "$int";
    } else if (!strcmp(name + 1, "$less") || !strcmp(name + 1, "$greater") ||
               !strcmp(name + 1, "$greatereq")) {
      result = "$o";
    } else {
      return NULL;
    }
  } else {
    const I10Decl *decl = pc_tff_type(check, name);
    if (!decl && check->allow_pending) {
      int id = *i10_sm_slot(&check->pending_types, name);
      if (id) {
        decl = ((PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
      }
    }
    if (!decl || decl->is_sort || decl->nargs != term->nargs) {
      return NULL;
    }
    result = decl->res;
    args = decl->args;
  }
  if (term->fun->pred != (strcmp(result, "$o") == 0)) {
    return NULL;
  }
  for (int i = 0; i < term->nargs; i++) {
    const char *sort = pc_tff_mixed_term_sort(check, term->args[i], bound, depth + 1, work);
    if (!sort || strcmp(sort, args ? args[i] : "$int")) {
      return NULL;
    }
  }
  return result;
}

static I10Form *pc_tff_mixed_form(PcTffCheck *check, const I10Form *f, I10VSet bound,
                                   int depth, int *work) {
  if (!f || depth >= PC_TFF_MIXED_DEPTH || --*work < 0) {
    return NULL;
  }
  if (f->kind == I10F_LIT) {
    const I10Atom *atom = f->lit->a;
    const char *sort = pc_tff_mixed_term_sort(check, atom->l, bound, depth + 1, work);
    if (!sort) {
      return NULL;
    }
    if (atom->eq) {
      const char *rhs = pc_tff_mixed_term_sort(check, atom->r, bound, depth + 1, work);
      return rhs && !strcmp(sort, rhs) && pc_tff_value_sort(check, sort) ? i10_flit(f->lit) : NULL;
    }
    if (strcmp(sort, "$o")) {
      return NULL;
    }
    const char *name = atom->l->fun->name->base;
    if (!strcmp(name, "\x03$greater") || !strcmp(name, "\x03$greatereq")) {
      int reverse = !strcmp(name, "\x03$greater");
      I10Term *args[] = {atom->l->args[reverse], atom->l->args[!reverse]};
      I10Term *less = i10_app(i10_symbol("\x03$less", 2, 1), args, 2);
      return i10_flit(i10_lit(f->lit->neg != !reverse, i10_atom(0, less, NULL)));
    }
    return i10_flit(f->lit);
  }
  if (f->kind == I10F_ALL) {
    if (bound.n || f->vs.n <= 0 || f->vs.n > PC_TFF_BINDINGS) {
      return NULL;
    }
    for (int i = 0; i < f->vs.n; i++) {
      const I10Name *var = f->vs.v[i];
      if (!pc_tff_value_sort(check, var->sort) || var->ty) {
        return NULL;
      }
      for (int j = 0; j < i; j++) {
        if (!strcmp(var->base, f->vs.v[j]->base)) {
          return NULL;
        }
      }
    }
    I10Form *body = pc_tff_mixed_form(check, f->k[0], f->vs, depth + 1, work);
    return body ? i10_fq(I10F_ALL, f->vs, body) : NULL;
  }
  if (f->kind == I10F_NOT) {
    I10Form *body = pc_tff_mixed_form(check, f->k[0], bound, depth + 1, work);
    return body ? pc_tff_negate_form(body) : NULL;
  }
  if (i10_is_false(f) && depth == 0) {
    return i10_ffalse();
  }
  if (f->n != 2 || (f->kind != I10F_AND && f->kind != I10F_OR && f->kind != I10F_EQUIV &&
                    !(f->kind == I10F_CONN && f->conn == I10C_IMPLIES))) {
    return NULL;
  }
  I10Form *kids[2];
  for (int i = 0; i < 2; i++) {
    kids[i] = pc_tff_mixed_form(check, f->k[i], bound, depth + 1, work);
    if (!kids[i]) {
      return NULL;
    }
  }
  if (f->kind == I10F_CONN) {
    kids[0] = pc_tff_negate_form(kids[0]);
    return pc_tff_join_form(I10F_OR, kids, 2);
  }
  return f->kind == I10F_EQUIV ? i10_flist(I10F_EQUIV, kids, 2)
                               : pc_tff_join_form(f->kind, kids, 2);
}

static I10Form *pc_tff_mixed_normalized(PcTffCheck *check, const I10Form *form) {
  int work = PC_TFF_MIXED_NODES;
  return pc_tff_mixed_form(check, form, i10_vs_empty(), 0, &work);
}

// Citation lookup uses decoded strings. Restrict this profile to lower
// words, so quoted atoms cannot alias variables or integer labels.
// Check quoted escapes before relying on lexer-decoded symbols.
static int pc_tff_mixed_spelling(const PcTffRecord *record) {
  if (!te_word(record->name, 0) || strlen(record->name) >= PC_NAME || !record->text) {
    return 0;
  }
  char quote = 0;
  for (const char *p = record->text; *p; p++) {
    if (!quote) {
      if (*p == '\'' || *p == '"') {
        quote = *p;
      }
    } else if (*p == '\\') {
      if (p[1] != '\\' && p[1] != quote) {
        return 0;
      }
      p++;
    } else if (*p == quote) {
      quote = 0;
    }
  }
  return !quote;
}

static int pc_tff_mixed_input_load(PcTffCheck *check, int quantified) {
  if (!pc_tff_inputs.n || pc_tff_inputs.n > 128 || !pc_tff_steps.n || pc_tff_steps.n > 512 ||
      check->mixed_euf || check->allow_pending) {
    return 0;
  }
  check->mixed_predicates = 1;
  if (!check->inputs) {
    check->inputs = i10_alloc((size_t)pc_tff_inputs.n * sizeof *check->inputs);
  }
  if (!check->proof) {
    check->proof = i10_alloc((size_t)pc_tff_steps.n * sizeof *check->proof);
  }
  int sorts = 0, conjectures = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source || r->definition || !pc_tff_mixed_spelling(r)) {
      return 0;
    }
    int *tag = i10_sm_slot(&check->originals, r->name);
    if (*tag) {
      const PcTffRecord *prev = pc_tff_inputs.v[*tag - 1];
      if (prev->role != PC_ROLE_AXIOM || r->role != PC_ROLE_AXIOM) {
        return 0;
      }
    } else {
      *tag = i + 1;
    }
    const I10Decl *decl = r->decl;
    if (!decl) {
      if (!r->formula || (quantified && r->formula->kind != I10F_ALL) ||
          (r->role == PC_ROLE_CONJ ? ++conjectures > 1 : r->role != PC_ROLE_AXIOM)) {
        return 0;
      }
      continue;
    }
    if (decl->ntv || decl->tarity || decl->nargs > PC_TFF_MIXED_ARITY ||
        !te_word(decl->name, 0) || *i10_sm_slot(&check->types, decl->name)) {
      return 0;
    }
    *i10_sm_slot(&check->types, decl->name) = i + 1;
    sorts += decl->is_sort;
  }
  if (!sorts || conjectures != 1) {
    return 0;
  }
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    const I10Decl *decl = r->decl;
    if (decl) {
      if (!decl->is_sort && strcmp(decl->res, "$o") && !pc_tff_value_sort(check, decl->res)) {
        return 0;
      }
      for (int j = 0; j < decl->nargs; j++) {
        if (!pc_tff_value_sort(check, decl->args[j])) {
          return 0;
        }
      }
      continue;
    }
    PcTffClause *input = i10_alloc(sizeof *input);
    input->formula = pc_tff_mixed_normalized(check, r->formula);
    if (!input->formula) {
      return 0;
    }
    check->inputs[i] = input;
  }
  return 1;
}

static int pc_tff_mixed_input_init(PcTffCheck *check) {
  return pc_tff_mixed_input_load(check, 1);
}

static int pc_tff_mixed_file(PcTffCheck *check, const PcTffRecord *r, PcTffClause *out) {
  const PcGt *file = r->source;
  if (strcmp(file->kid[0]->functor, pc_prob_directive) ||
      (r->role != PC_ROLE_CONJ && r->role != PC_ROLE_AXIOM)) {
    return 0;
  }
  I10Form *after = pc_tff_mixed_normalized(check, r->formula);
  if (!after) {
    return 0;
  }
  // Expanded includes may reuse an axiom tag. The directive, role,
  // name and full typed formula must identify exactly one original.
  const char *name = file->kid[1]->functor;
  int matches = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *original = pc_tff_inputs.v[i];
    if (original->role == r->role && !strcmp(name, original->name) &&
        pc_tff_match_formula(check->inputs[i]->formula, after, PC_TFF_INPUT)) {
      matches++;
    }
  }
  if (matches != 1) {
    return 0;
  }
  *out = (PcTffClause){.formula = after, .axiom = r->role == PC_ROLE_AXIOM ? name : NULL};
  return 1;
}

// One direction of (L1 & ... & Ln) <=> R. Universal scope, order,
// equality orientation and every literal are preserved, modulo alpha-renaming.
static int pc_tff_mixed_cnf(const I10Form *before, const I10Form *after, int skolem) {
  if (skolem) {
    if (before->kind != I10F_AND || after->kind != I10F_LIT) {
      return 0;
    }
    for (int i = 0; i < before->n; i++) {
      if (pc_tff_same_formula(before->k[i], after)) {
        return 1;
      }
    }
    return 0;
  }
  if (before->kind != I10F_ALL || after->kind != I10F_ALL) {
    return 0;
  }
  I10Form *body = before->k[0];
  if (body->kind == I10F_LIT) {
    return pc_tff_same_formula(before, after);
  }
  if (body->kind != I10F_EQUIV || body->n != 2 || body->k[1]->kind != I10F_LIT) {
    return 0;
  }
  I10Form *lhs = body->k[0];
  int n = lhs->kind == I10F_AND ? lhs->n : 1;
  I10Form *lits[PC_TFF_MAX_LITS];
  if (n < 1 || n >= PC_TFF_MAX_LITS) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    I10Form *lit = lhs->kind == I10F_AND ? lhs->k[i] : lhs;
    if (lit->kind != I10F_LIT) {
      return 0;
    }
    lits[i] = pc_tff_negate_form(lit);
  }
  lits[n] = body->k[1];
  I10Form *clause = i10_flist(I10F_OR, lits, n + 1);
  return pc_tff_same_formula(i10_fq(I10F_ALL, before->vs, clause), after);
}

static int pc_tff_mixed_decl(PcTffCheck *check, const PcTffRecord *r, int i) {
  const I10Decl *decl = r->decl;
  const char *name = decl->name;
  if (r->source || decl->is_sort || decl->ntv || decl->tarity || decl->nargs ||
      !te_word(name, 0) || strlen(name) >= PC_NAME || pc_tff_type(check, name) ||
      *i10_sm_slot(&check->pending_types, name) || *i10_sm_slot(&check->pending_guards, name)) {
    return 0;
  }
  if (!strcmp(decl->res, "$o")) {
    *i10_sm_slot(&check->pending_guards, name) = i + 1;
  } else if (pc_tff_value_sort(check, decl->res)) {
    *i10_sm_slot(&check->pending_types, name) = i + 1;
  } else {
    return 0;
  }
  check->pending_count++;
  return 1;
}

static int pc_tff_mixed_witness(PcTffCheck *check, const PcGt *info, I10Form *before,
                                const I10Form *after, PcTffClause *out) {
  if (before->kind != I10F_NOT || before->k[0]->kind != I10F_ALL ||
      !pc_tff_status(info, "esa") || info->nkid != before->k[0]->vs.n + 2 ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2)) {
    return 0;
  }
  for (int j = 2; j < info->nkid; j++) {
    const PcGt *bind = info->kid[j];
    if (!pc_tff_gt(bind, "bind", 2) || !pc_tff_gt(bind->kid[1], NULL, 0) ||
        *bind->kid[1]->b == '\'' || !te_word(bind->kid[1]->functor, 0)) {
      return 0;
    }
  }
  // Permit the declared constants only while checking this candidate.
  // The shared witness checker publishes their types only after checking
  // the complete binding bijection, substitution and negation normal form.
  check->allow_pending = 1;
  I10Form *candidate = pc_tff_mixed_normalized(check, after);
  check->allow_pending = 0;
  if (!candidate || candidate->kind != I10F_AND) {
    return 0;
  }
  for (int j = 0; j < candidate->n; j++) {
    if (candidate->k[j]->kind != I10F_LIT) {
      return 0;
    }
  }
  PcTffClause validated = {0};
  if (!pc_tff_mixed_skolem_step(check, info, before, after, &validated)) {
    return 0;
  }
  *out = (PcTffClause){.formula = candidate};
  return 1;
}

// 1 checked, 0 malformed input step, -1 reserved for checked downstream
// rules. The caller publishes check->checked only after success.
static int pc_tff_mixed_input_step(PcTffCheck *check, const PcTffRecord *record, int i) {
  if (check->allow_pending) {
    return 0;
  }
  if (record->decl) {
    return pc_tff_mixed_decl(check, record, i);
  }
  const PcGt *src = record->source;
  PcTffClause *out = &check->proof[i];
  if (pc_tff_file(src)) {
    return pc_tff_mixed_file(check, record, out);
  }
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0)) {
    return -1;
  }
  const char *rule = src->kid[0]->functor;
  int negate = !strcmp(rule, "negated_conjecture");
  int skolem = !strcmp(rule, "skolemisation");
  if (!negate && !skolem && strcmp(rule, "cnf_transformation")) {
    return -1;
  }
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (!parents->is_list || parents->lossy || parents->nkid != 1 ||
      !info->is_list || info->lossy || !info->nkid ||
      *src->b == '\'' || *src->kid[0]->b == '\'' ||
      !pc_tff_gt(info->kid[0], "status", 1) || *info->kid[0]->b == '\'' ||
      *info->kid[0]->kid[0]->b == '\'' ||
      record->role != (negate ? PC_ROLE_NEGCONJ : PC_ROLE_PLAIN)) {
    return 0;
  }
  int id = pc_tff_checked_parent(check, parents->kid[0]);
  if (id < 0 || id >= i || !check->proof[id].formula) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[id];
  I10Form *before = check->proof[id].formula;
  if (skolem) {
    return parent->role == PC_ROLE_NEGCONJ &&
           pc_tff_mixed_witness(check, info, before, record->formula, out);
  }
  I10Form *after = pc_tff_mixed_normalized(check, record->formula);
  if (!after || info->nkid != 1) {
    return 0;
  }
  if (negate) {
    if (parent->role != PC_ROLE_CONJ || !pc_tff_file(parent->source) ||
        !pc_tff_status(info, "cth") || !pc_tff_same_formula(pc_tff_negate_form(before), after)) {
      return 0;
    }
  } else {
    int from_skolem = parent->role == PC_ROLE_PLAIN && pc_tff_gt(parent->source, "inference", 3) &&
                      pc_tff_gt(parent->source->kid[0], "skolemisation", 0);
    if ((!from_skolem && (parent->role != PC_ROLE_AXIOM || !pc_tff_file(parent->source))) ||
        !pc_tff_status(info, from_skolem ? "esa" : "thm") ||
        !pc_tff_mixed_cnf(before, after, from_skolem)) {
      return 0;
    }
  }
  *out = (PcTffClause){.formula = after};
  return 1;
}
