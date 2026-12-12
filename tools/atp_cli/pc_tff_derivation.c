#define PC_TFF_BINDINGS 16

static int pc_tff_status(const PcGt *info, const char *status) {
  return info->is_list && !info->lossy && info->nkid > 0 &&
         pc_tff_gt(info->kid[0], "status", 1) &&
         pc_tff_gt(info->kid[0]->kid[0], status, 0);
}

static I10Term *pc_tff_read_witness(const PcGt *value) {
  if (value->lossy || value->is_list) {
    return NULL;
  }
  I10Parser parser = {.p = i10_strn(value->b, (size_t)(value->e - value->b)),
                      .file = "typed proof binding", .line = 1, .strict_types = 1};
  I10Scope scope = {.typed = 1};
  i10_lex(&parser);
  I10Term *term = i10_p_term(&parser, &scope);
  return parser.tok == I10T_EOF ? term : NULL;
}

static I10Term *pc_tff_bound_term(const PcGt *binding, const I10Name *variable) {
  if (!pc_tff_gt(binding, "bind", 2) ||
      !pc_tff_gt(binding->kid[0], variable->base, 0) || *binding->kid[0]->b == '\'') {
    return NULL;
  }
  return pc_tff_read_witness(binding->kid[1]);
}

static int pc_tff_named_bindings(const PcGt *info, int offset, I10VSet vars, I10Term **values) {
  if (vars.n <= 0 || vars.n > PC_TFF_BINDINGS || info->nkid - offset != vars.n) {
    return 0;
  }
  memset(values, 0, (size_t)vars.n * sizeof *values);
  for (int i = offset; i < info->nkid; i++) {
    const PcGt *binding = info->kid[i];
    if (!pc_tff_gt(binding, "bind", 2) || *binding->b == '\'') {
      return 0;
    }
    int j = 0;
    while (j < vars.n && !pc_tff_gt(binding->kid[0], vars.v[j]->base, 0)) {
      j++;
    }
    if (j == vars.n || values[j] != NULL) {
      return 0;
    }
    values[j] = pc_tff_bound_term(binding, vars.v[j]);
    if (values[j] == NULL) {
      return 0;
    }
  }
  return 1;
}

typedef struct {
  PcTffCheck *check;
  const PcGt *info;
  const PcGt *names;
  int         used;
} PcTffSkolem;

static int pc_tff_fresh_skolem_type(PcTffSkolem *intro, const char *name, int arity) {
  int id = *i10_sm_slot(&intro->check->pending_types, name);
  if (id == 0 || pc_tff_type(intro->check, name) != NULL) {
    return 0;
  }
  const I10Decl *decl = ((const PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
  if (decl->ntv || !pc_tff_int_decl(decl) || decl->nargs != arity || strcmp(decl->res, "$int") != 0) {
    return 0;
  }
  *i10_sm_slot(&intro->check->fresh_types, name) = id;
  intro->check->introduced_count++;
  intro->used++;
  return 1;
}

static I10Term *pc_tff_fresh_constant(PcTffSkolem *intro, const I10Name *binder) {
  int next = intro->used;
  if (next == intro->names->nkid || !pc_tff_gt(intro->names->kid[next], NULL, 0)) {
    return NULL;
  }
  I10Term *term = pc_tff_bound_term(intro->info->kid[next + 2], binder);
  if (term == NULL || term->var != NULL || term->fool != I10X_PLAIN ||
      term->fun == NULL || term->nargs != 0 ||
      strcmp(term->fun->name->base, intro->names->kid[next]->functor) != 0) {
    return NULL;
  }
  return pc_tff_fresh_skolem_type(intro, term->fun->name->base, 0) ? term : NULL;
}

#include "pc_tff_skolem.c"
#include "pc_tff_nested_skolem.c"

// Replace negative universal binders by fresh constants. This profile
// has no positive universals and hence needs no Skolem dependencies.
static I10Form *pc_tff_skolem_tree(I10Form *form, int neg, PcTffSkolem *intro) {
  switch (form->kind) {
    case I10F_LIT: {
      return i10_flit(i10_lit(neg != form->lit->neg, form->lit->a));
    }
    case I10F_NOT: {
      return pc_tff_skolem_tree(form->k[0], !neg, intro);
    }
    case I10F_ALL: {
      if (!neg || form->vs.n > PC_TFF_BINDINGS) {
        return NULL;
      }
      I10Term *values[PC_TFF_BINDINGS];
      for (int i = 0; i < form->vs.n; i++) {
        values[i] = pc_tff_fresh_constant(intro, form->vs.v[i]);
        if (values[i] == NULL) {
          return NULL;
        }
      }
      I10Subst bindings = {form->vs.v, values, form->vs.n};
      return pc_tff_skolem_tree(i10_subst_form(form->k[0], &bindings), neg, intro);
    }
    case I10F_EQUIV: {
      if (!neg || form->n != 2 || intro->used != PC_TFF_NESTED_ARITY) {
        return NULL;
      }
      for (int i = 0; i < 2; i++) {
        I10Form *part = form->k[i];
        if (part->kind != I10F_LIT || part->lit->neg || part->lit->a->eq) {
          return NULL;
        }
      }
      I10Form *left = form->k[0], *right = form->k[1];
      I10Form *pos[] = {left, pc_tff_negate_form(right)};
      I10Form *negated[] = {pc_tff_negate_form(left), right};
      I10Form *arms[] = {i10_flist(I10F_AND, pos, 2), i10_flist(I10F_AND, negated, 2)};
      return i10_flist(I10F_OR, arms, 2);
    }
    case I10F_OR:
    case I10F_AND: {
      int kind = ((form->kind == I10F_OR) != neg) ? I10F_OR : I10F_AND;
      I10Form **children = i10_alloc((size_t)form->n * sizeof *children);
      for (int i = 0; i < form->n; i++) {
        children[i] = pc_tff_skolem_tree(form->k[i], neg, intro);
        if (children[i] == NULL) {
          return NULL;
        }
      }
      return pc_tff_join_form(kind, children, form->n);
    }
    default: {
      return NULL;
    }
  }
}

static I10Form *pc_tff_skolemize(PcTffCheck *check, const PcGt *info, I10Form *before) {
  if (!pc_tff_status(info, "esa") || info->nkid < 3 ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2) ||
      !pc_tff_gt(info->kid[1]->kid[0], "skolem", 0)) {
    return NULL;
  }
  const PcGt *names = info->kid[1]->kid[1];
  if (!names->is_list || names->lossy || names->nkid > PC_TFF_BINDINGS ||
      info->nkid != names->nkid + 2) {
    return NULL;
  }
  PcTffSkolem intro = {check, info, names, 0};
  if (before->kind == I10F_ALL && before->vs.n == PC_TFF_NESTED_ARITY) {
    return pc_tff_nested_skolem(before, &intro);
  }
  I10Form *result = before->kind == I10F_ALL ? pc_tff_dependent_skolem(before, &intro)
                                         : pc_tff_skolem_tree(before, 0, &intro);
  return intro.used == names->nkid ? result : NULL;
}

static int pc_tff_mixed_skolem_step(PcTffCheck *check, const PcGt *info, I10Form *before,
                                    const I10Form *after, PcTffClause *out) {
  if (before->kind != I10F_NOT || before->k[0]->kind != I10F_ALL ||
      !pc_tff_status(info, "esa") || info->nkid < 3 ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2) || *info->kid[1]->b == '\'' ||
      !pc_tff_gt(info->kid[1]->kid[0], "skolem", 0) || *info->kid[1]->kid[0]->b == '\'') {
    return 0;
  }
  I10Form *universal = before->k[0];
  I10VSet vars = universal->vs;
  const PcGt *names = info->kid[1]->kid[1];
  I10Term *values[PC_TFF_BINDINGS];
  if (!names->is_list || names->lossy || names->nkid != vars.n ||
      !pc_tff_named_bindings(info, 2, vars, values)) {
    return 0;
  }
  int ids[PC_TFF_BINDINGS];
  const char *symbols[PC_TFF_BINDINGS];
  u8 listed[PC_TFF_BINDINGS] = {0};
  for (int i = 0; i < vars.n; i++) {
    I10Term *term = values[i];
    if (term->var != NULL || term->fool != I10X_PLAIN || term->fun == NULL ||
        term->fun->pred || term->nargs != 0 || vars.v[i]->sort == NULL) {
      return 0;
    }
    const char *symbol = term->fun->name->base;
    if (*symbol < 'a' || *symbol > 'z' || pc_tff_type(check, symbol) != NULL) {
      return 0;
    }
    int j = 0;
    while (j < names->nkid && !pc_tff_gt(names->kid[j], symbol, 0)) {
      j++;
    }
    if (j == names->nkid || listed[j] || *names->kid[j]->b != *symbol) {
      return 0;
    }
    listed[j] = 1;
    int id = *i10_sm_slot(&check->pending_types, symbol);
    if (id == 0) {
      return 0;
    }
    const I10Decl *decl = ((const PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
    if (decl->is_sort || decl->ntv || decl->tarity || decl->nargs != 0 ||
        strcmp(decl->res, vars.v[i]->sort) != 0) {
      return 0;
    }
    ids[i] = id;
    symbols[i] = symbol;
  }
  I10Subst bindings = {vars.v, values, vars.n};
  I10Form *body = i10_subst_form(universal->k[0], &bindings);
  int work = PC_TFF_NNF_WORK;
  I10Form *expected = pc_tff_nnf_tree(body, 1, &work);
  if (expected == NULL || i10_free(expected).n != 0) {
    return 0;
  }

  for (int i = 0; i < vars.n; i++) {
    *i10_sm_slot(&check->fresh_types, symbols[i]) = ids[i];
  }
  int valid = pc_tff_prepare(check, after, out, 1) &&
              pc_tff_same_formula(expected, out->formula ? out->formula : pc_tff_normalized(check, after));
  if (!valid) {
    for (int i = 0; i < vars.n; i++) {
      *i10_sm_slot(&check->fresh_types, symbols[i]) = 0;
    }
    return 0;
  }
  check->introduced_count += vars.n;
  return 1;
}

static I10Form *pc_tff_instance(PcTffCheck *check, const PcGt *info, I10Form *before) {
  if (!pc_tff_status(info, "thm") || info->nkid < 2 || info->nkid > PC_TFF_BINDINGS + 1) {
    return NULL;
  }
  if (check->mixed_euf) {
    I10Term *values[PC_TFF_BINDINGS];
    if (before->kind != I10F_ALL || !pc_tff_named_bindings(info, 1, before->vs, values)) {
      return NULL;
    }
    for (int i = 0; i < before->vs.n; i++) {
      const char *sort = before->vs.v[i]->sort;
      if (sort == NULL || !pc_tff_sorted(check, values[i], sort, NULL, 0, 0)) {
        return NULL;
      }
    }
    I10Subst bindings = {before->vs.v, values, before->vs.n};
    return i10_subst_form(before->k[0], &bindings);
  }
  I10Name *binders[PC_TFF_BINDINGS];
  I10Term *values[PC_TFF_BINDINGS];
  int n = 0;
  while (before->kind == I10F_ALL) {
    for (int i = 0; i < before->vs.n; i++) {
      if (n == info->nkid - 1) {
        return NULL;
      }
      binders[n] = before->vs.v[i];
      values[n] = pc_tff_bound_term(info->kid[n + 1], binders[n]);
      if (values[n] == NULL || !pc_tff_sorted(check, values[n], "$int", NULL, 0, 0)) {
        return NULL;
      }
      n++;
    }
    before = before->k[0];
  }
  I10Subst bindings = {binders, values, n};
  return n == info->nkid - 1 ? i10_subst_form(before, &bindings) : NULL;
}

#include "pc_tff_demod.c"
#include "pc_tff_groups.c"

// Clausification may list the universal variables in first-use order.
// Match the complete clause once, then require a bijection of its binders.
static int pc_tff_clausal_variant(const I10Form *a, const I10Form *b) {
  if (a->kind != I10F_ALL || b->kind != I10F_ALL || a->vs.n < 2 ||
      a->vs.n != b->vs.n || a->vs.n > PC_TFF_BINDINGS) {
    return 0;
  }
  I10Term *values[PC_TFF_BINDINGS] = {0};
  I10Subst subst = {a->vs.v, values, a->vs.n};
  const I10Form *x = a->k[0], *y = b->k[0];
  if (x->kind != y->kind || x->n != y->n || (x->kind != I10F_LIT && x->kind != I10F_OR)) {
    return 0;
  }
  int n = x->kind == I10F_LIT ? 1 : x->n;
  for (int i = 0; i < n; i++) {
    const I10Form *p = x->kind == I10F_LIT ? x : x->k[i];
    const I10Form *q = y->kind == I10F_LIT ? y : y->k[i];
    if (p->kind != I10F_LIT || q->kind != I10F_LIT || p->lit->neg != q->lit->neg) {
      return 0;
    }
    I10Atom *left = p->lit->a, *right = q->lit->a;
    if (left->eq != right->eq || !pc_tff_match_pattern(left->l, right->l, &subst) ||
        (left->eq && !pc_tff_match_pattern(left->r, right->r, &subst))) {
      return 0;
    }
  }
  u8 used[PC_TFF_BINDINGS] = {0};
  for (int i = 0; i < subst.n; i++) {
    if (values[i] == NULL || values[i]->var == NULL) {
      return 0;
    }
    int j = 0;
    while (j < b->vs.n && b->vs.v[j] != values[i]->var) {
      j++;
    }
    if (j == b->vs.n || used[j] || strcmp(a->vs.v[i]->sort, b->vs.v[j]->sort) != 0) {
      return 0;
    }
    used[j] = 1;
  }
  return 1;
}

// Ground clause emission can orient an equality. Keep the signs and
// the order of every literal, including the surrounding guards.
static int pc_tff_oriented_ground(I10Form **lits, int n, const I10Form *after) {
  if (n < 2 || after->kind != I10F_OR || after->n != n) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    const I10Form *part = after->k[i];
    if (part->kind != I10F_LIT || part->lit->neg != lits[i]->lit->neg) {
      return 0;
    }
    const I10Atom *a = lits[i]->lit->a, *b = part->lit->a;
    if (!tff_proof_eq_atom(a, b) &&
        !(a->eq && b->eq && i10_eq_term(a->l, b->r) && i10_eq_term(a->r, b->l))) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_clausify(I10Form *before, const I10Form *after) {
  // A ground instance block can have more conjuncts than the search
  // CNF bound. A projected clause needs no distribution over siblings.
  if (!g_tv_skolem && before->kind == I10F_AND && before->n <= PC_TFF_MAX_LITS &&
      i10_free(before).n == 0 && (after->kind == I10F_LIT || after->kind == I10F_OR)) {
    int clause = 1;
    for (int j = 0; j < after->n; j++) {
      if (after->k[j]->kind != I10F_LIT) {
        clause = 0;
      }
    }
    for (int i = 0; clause && i < before->n; i++) {
      if (pc_tff_same_formula(before->k[i], after)) {
        return 1;
      }
    }
  }
  I10VSet binders = i10_vs_empty();
  I10Vec clauses = {0};
  if (g_tv_skolem || !tv_cnf(before, 1, &binders, &clauses) || binders.n > PC_TFF_BINDINGS) {
    return 0;
  }
  for (int i = 0; i < clauses.n; i++) {
    I10Vec *clause = clauses.v[i];
    if (clause->n > PC_TFF_MAX_LITS) {
      return 0;
    }
    I10Form *lits[PC_TFF_MAX_LITS];
    int n = 0;
    for (int j = 0; j < clause->n; j++) {
      I10Lit *lit = clause->v[j];
      int k = 0;
      while (k < n && (lit->neg != lits[k]->lit->neg ||
                        !tff_proof_eq_atom(lit->a, lits[k]->lit->a))) {
        k++;
      }
      if (k == n) {
        lits[n++] = i10_flit(lit);
      }
    }
    I10Form *body = n == 1 ? lits[0] : i10_flist(I10F_OR, lits, n);
    I10Form *result = body;
    if (binders.n > 0) {
      result = i10_fq(I10F_ALL, binders, result);
    }
    if (pc_tff_same_formula(result, after) ||
        (!binders.n && pc_tff_oriented_ground(lits, n, after)) ||
        (before->kind == I10F_ALL && before->vs.n == binders.n &&
         pc_tff_clausal_variant(result, after))) {
      return 1;
    }
    if (clauses.n > 1) {
      // The CNF traversal collects universal binders across sibling clauses.
      I10VSet used = i10_free(body);
      if (i10_vs_diff(used, binders).n != 0) {
        return 0;
      }
      if (pc_tff_same_formula(used.n ? i10_fq(I10F_ALL, used, body) : body, after)) {
        return 1;
      }
      if (n == 2) {
        I10Form *swapped[] = {lits[1], lits[0]};
        I10Form *rev = i10_flist(I10F_OR, swapped, 2);
        if (pc_tff_same_formula(used.n ? i10_fq(I10F_ALL, used, rev) : rev, after)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

#include "pc_tff_uwa.c"
#include "pc_tff_partial.c"
#include "pc_tff_eval.c"

static int pc_tff_structural_rule(PcTffCheck *check, const PcGt *src) {
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  if (pc_tff_partial_rule(check, src)) {
    return 1;
  }
  if (strcmp(rule, "evaluation") == 0 || strcmp(rule, "polynomial_evaluation") == 0) {
    const PcGt *parents = src->kid[2];
    if (!parents->is_list || parents->lossy || parents->nkid != 2) {
      return 0;
    }
    int index = pc_tff_checked_parent(check, parents->kid[0]);
    return index >= 0 && (check->proof[index].formula != NULL || check->proof[index].binder != NULL ||
                          (strcmp(rule, "evaluation") == 0 && pc_tff_guarded_eval(check, &check->proof[index])) ||
                          (strcmp(rule, "evaluation") == 0 && check->proof[index].n == 1 &&
                           check->proof[index].lits[0].neg && check->proof[index].lits[0].atom->eq));
  }
  if (strcmp(rule, "demodulation") == 0) {
    const PcGt *parents = src->kid[2];
    if (parents->is_list && !parents->lossy && parents->nkid == 2) {
      for (int i = 0; i < 2; i++) {
        int index = pc_tff_checked_parent(check, parents->kid[i]);
        if (index >= 0 && (check->proof[index].binder != NULL || check->proof[index].formula != NULL)) {
          return 1;
        }
      }
    }
    return 0;
  }
  // Keep the clause path for identity steps that propagate axiom provenance.
  if (strcmp(rule, "nnf_transformation") == 0 || strcmp(rule, "cnf_transformation") == 0 ||
      strcmp(rule, "skolemisation") == 0) {
    const PcGt *parents = src->kid[2];
    if (!parents->is_list || parents->lossy || parents->nkid != 1) {
      return 0;
    }
    int index = pc_tff_checked_parent(check, parents->kid[0]);
    return index >= 0 && check->proof[index].formula != NULL;
  }
  return strcmp(rule, "superposition") == 0 || strcmp(rule, "constrained_superposition") == 0 ||
         strcmp(rule, "negated_conjecture") == 0 ||
         strcmp(rule, "skolemize") == 0 ||
         strcmp(rule, "clausify") == 0 || strcmp(rule, "instantiation") == 0;
}

static int pc_tff_structural_step(PcTffCheck *check, const PcTffRecord *record,
                                   PcTffClause *out) {
  const PcGt *src = record->source;
  if (strcmp(src->kid[0]->functor, "constrained_superposition") == 0) {
    return pc_tff_uwa_superposition(check, record, out);
  }
  if (strcmp(src->kid[0]->functor, "theory_instantiation") == 0) {
    return pc_tff_partial(check, record, out);
  }
  if (strcmp(src->kid[0]->functor, "evaluation") == 0 ||
      strcmp(src->kid[0]->functor, "polynomial_evaluation") == 0) {
    return pc_tff_eval(check, record, out);
  }
  int superpose = strcmp(src->kid[0]->functor, "superposition") == 0;
  if (superpose || strcmp(src->kid[0]->functor, "demodulation") == 0) {
    return pc_tff_demod(check, record, out, superpose);
  }
  const PcGt *info = src->kid[1];
  const PcGt *parents = src->kid[2];
  if (!parents->is_list || parents->lossy || parents->nkid != 1) {
    return 0;
  }
  int index = pc_tff_checked_parent(check, parents->kid[0]);
  if (index < 0) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[index];
  I10Form *before = check->proof[index].formula;
  if (before == NULL) {
    before = pc_tff_normalized(check, parent->formula);
  }
  if (before == NULL) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  int cnf = strcmp(rule, "cnf_transformation") == 0;
  int clausify = cnf || strcmp(rule, "clausify") == 0;
  int nnf = strcmp(rule, "nnf_transformation") == 0;
  I10Form *expected = NULL;
  if (strcmp(rule, "negated_conjecture") == 0) {
    if (record->role != PC_ROLE_NEGCONJ || parent->role != PC_ROLE_CONJ ||
        !pc_tff_status(info, "cth") || info->nkid != 1) {
      return 0;
    }
    expected = pc_tff_negate_form(before);
  } else {
    if (record->role != PC_ROLE_PLAIN || parent->role == PC_ROLE_CONJ) {
      return 0;
    }
    if (check->mixed_euf && strcmp(rule, "skolemize") == 0) {
      return parent->role == PC_ROLE_NEGCONJ &&
             pc_tff_mixed_skolem_step(check, info, before, record->formula, out);
    }
    if (!check->mixed_predicates && !strcmp(rule, "skolemize") &&
        parent->role == PC_ROLE_NEGCONJ && pc_tff_group_candidate(before)) {
      if (!pc_tff_group_source(src)) {
        return 0;
      }
      expected = pc_tff_group_skolem(check, info, before);
    } else if (strcmp(rule, "skolemize") == 0 && pc_tff_status(info, "thm")) {
      if (parent->role != PC_ROLE_NEGCONJ || info->nkid != 1 ||
          before->kind != I10F_LIT || i10_free(before).n != 0) {
        return 0;
      }
      expected = before;
    } else if (strcmp(rule, "skolemize") == 0 || strcmp(rule, "skolemisation") == 0) {
      expected = pc_tff_skolemize(check, info, before);
    } else if (nnf) {
      if (!pc_tff_status(info, "thm") || info->nkid != 1) {
        return 0;
      }
      expected = before;
    } else if (clausify) {
      if ((!pc_tff_status(info, "thm") && !(cnf && pc_tff_status(info, "esa"))) || info->nkid != 1) {
        return 0;
      }
    } else if (!check->mixed_euf && !check->mixed_predicates && !strcmp(rule, "instantiation") &&
               pc_tff_status(info, "thm") && info->nkid == 1) {
      return pc_tff_group_source(src) && parent->role == PC_ROLE_PLAIN &&
             pc_tff_gt(parent->source, "inference", 3) &&
             pc_tff_gt(parent->source->kid[0], "skolemize", 0) &&
             pc_tff_prepare(check, record->formula, out, 1) &&
             pc_tff_group_instances(check, before, out->formula);
    } else {
      expected = pc_tff_instance(check, info, before);
    }
  }
  if ((!clausify && expected == NULL) || !pc_tff_prepare(check, record->formula, out, 1)) {
    return 0;
  }
  const I10Form *after = out->formula != NULL ? out->formula : pc_tff_normalized(check, record->formula);
  if (after == NULL) {
    return 0;
  }
  return clausify ? pc_tff_clausify(before, after) :
         pc_tff_same_formula(expected, after) ||
         (nnf && pc_tff_nnf_transformation(before, after, record->formula));
}
