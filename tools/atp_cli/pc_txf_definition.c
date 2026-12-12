// An equation defining a proposition can contain a universal Boolean
// written in continuation form. Derive the two supported truth tables
// before checking the first-order formula and its forward implication.
enum { TXF_DEF = TXF_CLAUSE + 1, TXF_PROJECTION };

typedef struct {
  PcTxfSort       sig;
  const I10Decl  *fresh[2];
  int             count, published;
  const PcTffRecord *file[3];
  I10Form        *expected[3];
  I10Form        *raw[3];
  int             n, cited;
  PcTxfSortedStep steps[PC_TXF_SORT_LIMIT];
  unsigned        used, definitions, projections;
} PcTxfDef;

static int pc_txf_def_implies(const I10Form *f) {
  return f->kind == I10F_CONN && f->conn == I10C_IMPLIES && f->n == 2;
}

static int pc_txf_def_var(const I10Form *f, const I10Name *v) {
  return f->kind == I10F_LIT && !f->lit->neg && !f->lit->a->eq && f->lit->a->l->var == v;
}

static I10Form *pc_txf_def_expand(const I10Form *f) {
  if (f->kind != I10F_LIT || f->lit->neg || !f->lit->a->eq) {
    return NULL;
  }
  I10Term *p = f->lit->a->l, *rhs = f->lit->a->r;
  if (!p->fun || p->nargs || rhs->fool != I10X_FORM) {
    return NULL;
  }
  I10Form *all = rhs->form;
  if (all->kind != I10F_ALL || !pc_txf_def_implies(all->k[0])) {
    return NULL;
  }
  I10Form *a = all->k[0]->k[0], *q = all->k[0]->k[1];
  if (a->kind != I10F_LIT || a->lit->neg || q->kind != I10F_ALL || q->vs.n != 1 ||
      !q->vs.v[0]->sort || q->vs.v[0]->ty || strcmp(q->vs.v[0]->sort, "$o")) {
    return NULL;
  }
  const I10Name *v = q->vs.v[0];
  for (int i = 0; i < all->vs.n; i++) {
    if (!strcmp(v->base, all->vs.v[i]->base)) {
      return NULL;
    }
  }
  I10Form *body = q->k[0], *result;
  if (pc_txf_def_var(body, v)) {
    // The Boolean universal fails at false.
    result = i10_f1(I10F_NOT, a);
  } else {
    // At true the implication holds. At false its value is
    // (~C => ~~D), equivalent to C or D.
    if (!pc_txf_def_implies(body) || !pc_txf_def_implies(body->k[0]) ||
        !pc_txf_def_implies(body->k[1]) || !pc_txf_def_implies(body->k[1]->k[0]) ||
        !pc_txf_def_var(body->k[0]->k[1], v) || !pc_txf_def_var(body->k[1]->k[0]->k[1], v) ||
        !pc_txf_def_var(body->k[1]->k[1], v)) {
      return NULL;
    }
    I10Form *c = body->k[0]->k[0], *d = body->k[1]->k[0]->k[0];
    if (c->kind != I10F_LIT || c->lit->neg || d->kind != I10F_LIT || d->lit->neg) {
      return NULL;
    }
    I10Form *choice = i10_f2(I10F_CONN, I10C_IMPLIES, i10_f1(I10F_NOT, c),
                             i10_f1(I10F_NOT, i10_f1(I10F_NOT, d)));
    result = i10_f2(I10F_CONN, I10C_IMPLIES, a, choice);
  }
  I10Form *head = i10_flit(i10_lit(0, i10_atom(0, p, NULL)));
  return i10_f2(I10F_EQUIV, 0, head, i10_fq(I10F_ALL, all->vs, result));
}

static I10Form *pc_txf_def_read(PcTxfDef *s, I10Form *f, int definition) {
  if (definition) {
    if (!f || f->kind != I10F_EQUIV || f->n != 2) {
      return NULL;
    }
    f = i10_f2(I10F_CONN, I10C_IMPLIES, f->k[0], f->k[1]);
  }
  return pc_txf_sorted_read(&s->sig, f);
}

static int pc_txf_def_symbol(PcTxfDef *s, const I10Decl *d, int fresh) {
  if (d->is_sort || d->ntv || d->tarity || d->nargs > 2 || !te_word(d->name, 0) ||
      (strcmp(d->res, "$i") && strcmp(d->res, "$o"))) {
    return 0;
  }
  for (int j = 0; j < d->nargs; j++) {
    if (strcmp(d->args[j], "$i")) {
      return 0;
    }
  }
  for (int j = 0; j < s->sig.nsym; j++) {
    if (!strcmp(d->name, s->sig.symbols[j]->name)) {
      return 0;
    }
  }
  if (fresh) {
    if (s->count == 2 || d->nargs || strcmp(d->res, "$i") ||
        (s->count && !strcmp(d->name, s->fresh[0]->name))) {
      return 0;
    }
    s->fresh[s->count++] = d;
  } else {
    s->sig.symbols[s->sig.nsym++] = d;
  }
  return 1;
}

static int pc_txf_def_sources(PcTxfDef *s) {
  int goals = 0;
  s->sig.sort = "$i";
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source || !pc_tff_mixed_spelling(r) || strpbrk(r->text, "'\"")) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(r->name, ((PcTffRecord *)pc_tff_inputs.v[j])->name)) {
        return 0;
      }
    }
    if (r->decl) {
      if (!pc_txf_def_symbol(s, r->decl, 0)) {
        return 0;
      }
      continue;
    }
    if (!r->formula || s->n == 3 || (!r->definition && (r->role != PC_ROLE_CONJ || ++goals > 1))) {
      return 0;
    }
    s->file[s->n++] = r;
  }
  if (!goals || s->n < 2) {
    return 0;
  }
  for (int i = 0; i < s->n; i++) {
    const PcTffRecord *r = s->file[i];
    s->raw[i] = r->definition ? pc_txf_def_expand(r->formula) : r->formula;
    s->expected[i] = pc_txf_def_read(s, s->raw[i], r->definition);
    if (!s->expected[i] || s->sig.quantifiers != 1) {
      return 0;
    }
  }
  return 1;
}

static int pc_txf_def_file(PcTxfDef *s, const PcTffRecord *r, int index) {
  PcTxfSortedStep *out = &s->steps[index];
  out->form = pc_txf_def_read(s, r->formula, r->definition);
  if (!out->form || s->sig.quantifiers != 1) {
    return 0;
  }
  for (int i = 0; i < s->n; i++) {
    const PcTffRecord *source = s->file[i];
    if (!(s->cited & (1 << i)) && r->role == source->role && r->definition == source->definition &&
        pc_tff_scalar_file(r->source, source->name, 0) && pc_txf_same_shape(s->raw[i], r->formula) &&
        pc_tff_same_formula(s->expected[i], out->form)) {
      s->cited |= 1 << i;
      out->kind = r->definition ? TXF_DEF : TXF_GOAL;
      if (r->definition) {
        s->definitions |= 1u << index;
      }
      return 1;
    }
  }
  return 0;
}

// A propositional head does not bind individuals. Move the universal
// prefix of the consequent over the negative head, then require exactly
// the disjuncts of this one clause under a single variable permutation.
static int pc_txf_def_cnf(I10Form *forward, PcTxfSortedStep *out) {
  if (forward->kind != I10F_OR || forward->n != 2 || forward->k[1]->kind != I10F_ALL ||
      out->raw->kind != I10F_ALL || !pc_txf_clause_syntax(out->raw->k[0])) {
    return 0;
  }
  I10Form *all = forward->k[1];
  I10Form *parts[] = {forward->k[0], all->k[0]};
  I10Form *body = pc_tff_join_form(I10F_OR, parts, 2);
  PcTffClausal expected = {0};
  out->kind = TXF_CLAUSE;
  return pc_tff_cl_body(i10_fq(I10F_ALL, all->vs, body), &expected) &&
         pc_tff_cl_body(out->form, &out->clause) &&
         pc_tff_cl_result(expected.lit, expected.n, &out->clause);
}

static I10Form *pc_txf_def_skolem(PcTxfDef *s, const PcGt *info, I10Form *neg) {
  if (!s->count || s->published || neg->kind != I10F_NOT || neg->k[0]->kind != I10F_OR ||
      !pc_tff_status(info, "esa") || info->nkid != s->count + 2 ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2) || !pc_tff_gt(info->kid[1]->kid[0], "skolem", 0)) {
    return NULL;
  }
  const PcGt *names = info->kid[1]->kid[1];
  I10Form *goal = neg->k[0];
  if (goal->n < 2 || goal->n > 3 || !names->is_list || names->lossy || names->nkid != s->count) {
    return NULL;
  }
  I10Form *all = goal->k[goal->n - 1];
  if (all->kind != I10F_ALL || all->vs.n != s->count) {
    return NULL;
  }
  I10Term *values[2];
  for (int j = 0; j < s->count; j++) {
    const I10Decl *d = s->fresh[j];
    const PcGt *bind = info->kid[2 + j];
    if (!pc_tff_gt(names->kid[j], d->name, 0) || *names->kid[j]->b == '\'' ||
        !pc_tff_gt(bind, "bind", 2) || !pc_tff_gt(bind->kid[0], all->vs.v[j]->base, 0) ||
        *bind->kid[0]->b == '\'' || !pc_tff_gt(bind->kid[1], d->name, 0) ||
        *bind->kid[1]->b == '\'') {
      return NULL;
    }
    values[j] = i10_app(i10_symbol(d->name, 0, 0), NULL, 0);
    s->sig.symbols[s->sig.nsym++] = d;
  }
  s->published = 1;
  I10Form *parts[3];
  for (int j = 0; j < goal->n - 1; j++) {
    if (goal->k[j]->kind != I10F_LIT || !goal->k[j]->lit->neg) {
      return NULL;
    }
    parts[j] = pc_tff_negate_form(goal->k[j]);
  }
  I10Subst bindings = {all->vs.v, values, all->vs.n};
  int work = PC_TFF_NNF_WORK;
  I10Form *body = i10_subst_form(all->k[0], &bindings);
  parts[goal->n - 1] = pc_tff_nnf_tree(body, 1, &work);
  return parts[goal->n - 1] ? pc_tff_join_form(I10F_AND, parts, goal->n) : NULL;
}

static int pc_txf_def_infer(PcTxfDef *s, const PcTffRecord *r, int index) {
  const PcGt *src = r->source;
  if (!pc_tff_gt(src, "inference", 3) || *src->b != 'i' || !pc_tff_gt(src->kid[0], NULL, 0) ||
      *src->kid[0]->b == '\'' || (r->role != PC_ROLE_PLAIN && r->role != PC_ROLE_NEGCONJ)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (!parents->is_list || parents->lossy || parents->nkid < 1 || parents->nkid > 2 ||
      !info->is_list || info->lossy || !info->nkid || !pc_tff_gt(info->kid[0], "status", 1) ||
      *info->kid[0]->b != 's' || *info->kid[0]->kid[0]->b == '\'') {
    return 0;
  }
  PcTxfSortedStep *from[2] = {0};
  for (int j = 0; j < parents->nkid; j++) {
    for (int k = s->count; k < index; k++) {
      const PcTffRecord *p = pc_tff_steps.v[k];
      if (pc_tff_gt(parents->kid[j], p->name, 0)) {
        from[j] = &s->steps[k];
        s->used |= 1u << k;
      }
    }
    if (!from[j] || from[j]->kind == TXF_PROJECTION) {
      return 0;
    }
  }
  PcTxfSortedStep *a = from[0], *b = from[1], *out = &s->steps[index];
  if (!strcmp(rule, "skolemisation")) {
    if (b || a->kind != TXF_NEG || r->role != PC_ROLE_PLAIN) {
      return 0;
    }
    I10Form *expected = pc_txf_def_skolem(s, info, a->form);
    int work = PC_TFF_NNF_WORK;
    out->kind = TXF_SK;
    out->form = pc_txf_sorted_read(&s->sig, r->formula);
    return expected && out->form && !s->sig.quantifiers && pc_tff_nnf_record(out->raw, &work) &&
           pc_tff_same_formula(expected, out->form);
  }
  if (info->nkid != 1) {
    return 0;
  }
  out->form = i10_is_false(r->formula) ? r->formula : pc_txf_sorted_read(&s->sig, r->formula);
  if (!out->form) {
    return 0;
  }
  if (a->kind == TXF_DEF) {
    if (b || r->role != PC_ROLE_PLAIN || !pc_tff_status(info, "thm")) {
      return 0;
    }
    if (!strcmp(rule, "unused_predicate_definition_removal")) {
      unsigned bit = 1u << (a - s->steps);
      if ((s->projections & bit) || !pc_txf_def_implies(r->formula) ||
          !pc_tff_same_formula(a->form, out->form)) {
        return 0;
      }
      s->projections |= bit;
      s->used |= 1u << index;
      out->kind = TXF_PROJECTION;
      return 1;
    }
    return !strcmp(rule, "cnf_transformation") && pc_txf_def_cnf(a->form, out);
  }
  if (strcmp(rule, "negated_conjecture") && strcmp(rule, "cnf_transformation") &&
      strcmp(rule, "resolution") && strcmp(rule, "demodulation") && strcmp(rule, "equality_resolution")) {
    return 0;
  }
  return pc_txf_sorted_infer(r, out, a, b, 0);
}

static int pc_txf_definition_replay(int debug) {
  int n = pc_tff_steps.n;
  if (pc_tff_inputs.n < 3 || pc_tff_inputs.n > 16 || n < 6 || n > PC_TXF_SORT_LIMIT ||
      !((PcTffRecord *)pc_tff_steps.v[0])->decl) {
    return 0;
  }
  PcTxfDef s = {0};
  if (!pc_txf_def_sources(&s)) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    if (!pc_tff_mixed_spelling(r)) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(r->name, ((PcTffRecord *)pc_tff_steps.v[j])->name)) {
        return 0;
      }
    }
    if (r->decl) {
      if (i != s.count || r->source || !pc_txf_def_symbol(&s, r->decl, 1)) {
        return 0;
      }
      s.used |= 1u << i;
      continue;
    }
    if (!r->source || *r->source->e != ')' || !r->formula || i10_is_false(r->formula) != (i == n - 1)) {
      return 0;
    }
    s.steps[i].raw = r->formula;
    if (!(pc_tff_file(r->source) ? pc_txf_def_file(&s, r, i) : pc_txf_def_infer(&s, r, i))) {
      if (debug) {
        fprintf(stderr, "PCDBG TXF definition refused: %s\n", r->name);
      }
      return 0;
    }
  }
  if (!s.published || s.cited != (1 << s.n) - 1 || s.projections != s.definitions ||
      s.used != (1u << (n - 1)) - 1u || s.steps[n - 1].kind != TXF_CLAUSE) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG TXF quantified definitions verified: %d records\n", n - s.count);
  }
  return 1;
}
