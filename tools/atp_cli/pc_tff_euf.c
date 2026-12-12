static int pc_tff_euf_word(const PcGt *g, const char *name, int arity) {
  return pc_tff_gt(g, name, arity) && *g->b != '\'';
}

// PcGt and the typed parser both unescape single-quoted symbols. Compare
// the whole application to the checked side, without interning a new name.
static int pc_tff_euf_side(PcTffCheck *check, const PcGt *g, I10Term *term) {
  const char *name = term->fun->name->base;
  TaNum num;
  if (pc_tff_integer(term, &num)) {
    return pc_tff_euf_word(g, name + 1, 0);
  }
  if (!pc_tff_gt(g, name, term->nargs) || (*g->b != '\'' && !te_word(name, 0))) {
    return 0;
  }
  const I10Decl *decl = pc_tff_type(check, name);
  if (!decl || decl->is_sort || decl->ntv || decl->tarity || decl->nargs != term->nargs) {
    return 0;
  }
  for (int i = 0; i < term->nargs; i++) {
    if (!pc_tff_euf_side(check, g->kid[i], term->args[i])) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_euf_hyp(const PcGt *g, int n, u8 *used) {
  const char *name = g->functor;
  long long id;
  if (g->is_list || g->nkid || *g->b != 'h' || name[1] < '1' || name[1] > '9' ||
      !pc_tff_cert_number(name + 1, name + strlen(name), &id) || id > n || used[id - 1]) {
    return -1;
  }
  used[id - 1] = 1u;
  return (int)id - 1;
}

static I10Term *pc_tff_euf_rewrite(I10Term *term, I10Term *from, I10Term *to, int *seen) {
  if (i10_eq_term(term, from)) {
    if (*seen) {
      return NULL;
    }
    *seen = 1;
    return to;
  }
  I10Term **args = NULL;
  for (int i = 0; i < term->nargs; i++) {
    I10Term *arg = pc_tff_euf_rewrite(term->args[i], from, to, seen);
    if (arg == NULL) {
      return NULL;
    }
    if (arg != term->args[i]) {
      args = i10_alloc((size_t)term->nargs * sizeof *args);
      memcpy(args, term->args, (size_t)term->nargs * sizeof *args);
      args[i] = arg;
    }
  }
  return args ? i10_app(term->fun, args, term->nargs) : term;
}

// One oriented hypothesis, then a chain of single congruence rewrites
// against fresh complemented literals. Only the last result may be negative.
static int pc_tff_euf_certificate(PcTffCheck *check, const PcGt *src, const PcTffClause *out) {
  if (out->binder || out->formula || out->n < 2 || out->n > PC_TFF_MAX_LITS ||
      !pc_tff_euf_word(src, "introduced", 2) ||
      !pc_tff_euf_word(src->kid[0], "tautology", 0)) {
    return 0;
  }
  const PcGt *info = src->kid[1];
  if (!info->is_list || info->lossy || info->nkid != 2 ||
      !pc_tff_euf_word(info->kid[0], "arithmetic_lemma", 0) ||
      !pc_tff_euf_word(info->kid[1], "certificate", 1)) {
    return 0;
  }
  const PcGt *steps = info->kid[1]->kid[0];
  if (!steps->is_list || steps->lossy || steps->nkid != out->n + 1 ||
      steps->nkid > PC_TFF_CERT_STEPS) {
    return 0;
  }
  int work = 512;
  for (int i = 0; i < out->n; i++) {
    I10Atom *a = out->lits[i].atom;
    if (!a->eq || !pc_tff_product_term(a->l, &work, 0) || !pc_tff_product_term(a->r, &work, 0)) {
      return 0;
    }
  }
  const PcGt *eq = steps->kid[0];
  if (!pc_tff_euf_word(eq, "equation", 5) || !pc_tff_euf_word(eq->kid[0], "e1", 0) ||
      !pc_tff_euf_word(eq->kid[2], "1", 0) || !pc_tff_euf_word(eq->kid[3], "$fot", 1) ||
      !pc_tff_euf_word(eq->kid[4], "$fot", 1)) {
    return 0;
  }
  const PcGt *terms = eq->kid[1];
  long long weight;
  if (!terms->is_list || terms->lossy || terms->nkid != 1 ||
      !pc_tff_cert_weight(terms->kid[0], &weight) || (weight != 1 && weight != -1)) {
    return 0;
  }
  const PcGt *ref = terms->kid[0];
  const char *colon = pc_gt_ws(ref->b + strlen(ref->functor));
  const char *digit = pc_gt_ws(colon + 1) + (weight < 0);
  if (*digit != '1' || pc_gt_ws(digit + 1) != ref->e) {
    return 0;
  }
  u8 used[PC_TFF_MAX_LITS] = {0};
  int h = pc_tff_euf_hyp(ref, out->n, used);
  if (h < 0 || !out->lits[h].neg) {
    return 0;
  }
  I10Atom *a = out->lits[h].atom;
  I10Term *left  = weight > 0 ? a->l : a->r;
  I10Term *right = weight > 0 ? a->r : a->l;
  if (!pc_tff_euf_side(check, eq->kid[3]->kid[0], left) ||
      !pc_tff_euf_side(check, eq->kid[4]->kid[0], right)) {
    return 0;
  }
  const char *prev = "e1";
  for (int i = 1; i < out->n; i++) {
    const PcGt *step = steps->kid[i];
    const char *name = i10_fmt("g%d", i);
    if (!pc_tff_euf_word(step, "congruence", 3) || !pc_tff_euf_word(step->kid[0], name, 0) ||
        !pc_tff_euf_word(step->kid[1], prev, 0) || step->kid[2]->lossy ||
        i10_eq_term(left, right)) {
      return 0;
    }
    h = pc_tff_euf_hyp(step->kid[2], out->n, used);
    if (h < 0 || out->lits[h].neg != (i < out->n - 1)) {
      return 0;
    }
    a = out->lits[h].atom;
    int seen = 0;
    I10Term *x = pc_tff_euf_rewrite(a->l, left, right, &seen);
    I10Term *y = pc_tff_euf_rewrite(a->r, left, right, &seen);
    if (!x || !y || !seen) {
      return 0;
    }
    left = x;
    right = y;
    prev = name;
  }
  const PcGt *last = steps->kid[out->n];
  return pc_tff_euf_word(last, "identity", 1) && pc_tff_euf_word(last->kid[0], prev, 0) &&
         i10_eq_term(left, right);
}

// Equality with uninterpreted functions (EUF) over declared sorts.
// Keep this path disjoint from all interpreted arithmetic inferences.
static int pc_tff_euf_rule(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  const PcGt *src = record->source;
  if (!src || record->definition) {
    return 0;
  }
  if (pc_tff_file(src) && *src->b != '\'') {
    if (strcmp(src->kid[0]->functor, pc_prob_directive) != 0) {
      return 0;
    }
    int id = *i10_sm_slot(&check->originals, src->kid[1]->functor);
    if (!id || !check->inputs[id - 1]) {
      return 0;
    }
    const PcTffRecord *original = pc_tff_inputs.v[id - 1];
    if (original->role != record->role || !pc_tff_prepare(check, record->formula, out, 1)) {
      return 0;
    }
    return pc_tff_same_formula(pc_tff_normalized(check, original->formula),
                               pc_tff_normalized(check, record->formula));
  }
  if (pc_tff_euf_word(src, "introduced", 2)) {
    return record->role == PC_ROLE_PLAIN && pc_tff_clause(check, record->formula, out) &&
           pc_tff_euf_certificate(check, src, out);
  }
  if (!pc_tff_euf_word(src, "inference", 3) || !pc_tff_euf_word(src->kid[0], NULL, 0)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  if (strcmp(rule, "negated_conjecture") == 0 || strcmp(rule, "skolemize") == 0 ||
      strcmp(rule, "instantiation") == 0 || strcmp(rule, "clausify") == 0) {
    return pc_tff_structural_step(check, record, out);
  }
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (record->role != PC_ROLE_PLAIN || strcmp(rule, "resolution") != 0 ||
      !pc_tff_status(info, "thm") || info->nkid != 1 || !parents->is_list ||
      parents->lossy || parents->nkid != 2 || !pc_tff_clause(check, record->formula, out) ||
      out->binder) {
    return 0;
  }
  const PcTffClause *premise[2];
  for (int j = 0; j < 2; j++) {
    int index = pc_tff_parent(check, parents->kid[j]);
    if (index < 0 || check->proof[index].binder ||
        ((const PcTffRecord *)pc_tff_steps.v[index])->role == PC_ROLE_CONJ) {
      return 0;
    }
    premise[j] = &check->proof[index];
  }
  return pc_tff_resolve_ground(premise[0], premise[1], out) ||
         pc_tff_resolve_ground(premise[1], premise[0], out);
}
