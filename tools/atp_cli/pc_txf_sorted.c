// One uninterpreted individual sort. An uncited Boolean axiom is checked
// independently and never enters the clause or substitution machinery.
enum { PC_TXF_SORT_LIMIT = 32, PC_TXF_SORT_WIDTH = 3, PC_TXF_SORT_VARS = 4 };

typedef struct {
  const char    *sort;
  const I10Decl *symbols[PC_TXF_SORT_LIMIT];
  const I10Name *vars[PC_TXF_SORT_VARS];
  int            nsym, nvar, quantifiers, left;
} PcTxfSort;

static int pc_txf_sorted_term(PcTxfSort *sig, const I10Term *term, int pred, int depth) {
  if (!term || term->fool != I10X_PLAIN || depth >= 24 || --sig->left < 0) {
    return 0;
  }
  if (term->var) {
    for (int i = 0; i < sig->nvar; i++) {
      if (term->var == sig->vars[i]) {
        return !pred;
      }
    }
    return 0;
  }
  if (!term->fun || term->fun->pred != pred || term->fun->arity != term->nargs) {
    return 0;
  }
  const char *name = term->fun->name->base;
  int i = 0;
  while (i < sig->nsym && strcmp(sig->symbols[i]->name, name)) {
    i++;
  }
  if (i == sig->nsym || sig->symbols[i]->nargs != term->nargs ||
      (!strcmp(sig->symbols[i]->res, "$o")) != pred) {
    return 0;
  }
  for (int j = 0; j < term->nargs; j++) {
    if (!pc_txf_sorted_term(sig, term->args[j], 0, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

// Eliminate implication and combine adjacent conjunctions or disjunctions.
// Nested universals are type checked but cannot be used as clause sources.
static I10Form *pc_txf_sorted_form(PcTxfSort *sig, I10Form *f, int depth) {
  if (!f || depth >= 24 || --sig->left < 0) {
    return NULL;
  }
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      return pc_txf_sorted_term(sig, a->l, !a->eq, depth + 1) &&
             (!a->eq || pc_txf_sorted_term(sig, a->r, 0, depth + 1)) ? f : NULL;
    }
    case I10F_ALL: {
      int mark = sig->nvar;
      if (f->vs.n < 1 || f->vs.n > PC_TXF_SORT_VARS - mark) {
        return NULL;
      }
      sig->quantifiers++;
      for (int i = 0; i < f->vs.n; i++) {
        const I10Name *v = f->vs.v[i];
        if (!v->sort || v->ty || strcmp(v->sort, sig->sort)) {
          return NULL;
        }
        for (int j = 0; j < sig->nvar; j++) {
          if (!strcmp(v->base, sig->vars[j]->base)) {
            return NULL;
          }
        }
        sig->vars[sig->nvar++] = v;
      }
      I10Form *body = pc_txf_sorted_form(sig, f->k[0], depth + 1);
      sig->nvar = mark;
      return body ? i10_fq(I10F_ALL, f->vs, body) : NULL;
    }
    case I10F_NOT: {
      I10Form *body = pc_txf_sorted_form(sig, f->k[0], depth + 1);
      return body ? pc_tff_negate_form(body) : NULL;
    }
    case I10F_AND:
    case I10F_OR:
    case I10F_CONN: {
      if (f->n != 2 || (f->kind == I10F_CONN && f->conn != I10C_IMPLIES)) {
        return NULL;
      }
      I10Form *parts[2];
      for (int i = 0; i < 2; i++) {
        parts[i] = pc_txf_sorted_form(sig, f->k[i], depth + 1);
        if (!parts[i]) {
          return NULL;
        }
      }
      if (f->kind == I10F_CONN) {
        parts[0] = pc_tff_negate_form(parts[0]);
        return pc_tff_join_form(I10F_OR, parts, 2);
      }
      return pc_tff_join_form(f->kind, parts, 2);
    }
    default:
      return NULL;
  }
}

static I10Form *pc_txf_sorted_read(PcTxfSort *sig, I10Form *f) {
  sig->quantifiers = 0;
  sig->left = 256;
  return pc_txf_sorted_form(sig, f, 0);
}

static int pc_txf_sorted_originals(PcTxfSort *sig, I10Form **sources) {
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source || !pc_tff_mixed_spelling(r) || strchr(r->text, '\'')) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(r->name, ((PcTffRecord *)pc_tff_inputs.v[j])->name)) {
        return 0;
      }
    }
    const I10Decl *d = r->decl;
    if (!d) {
      continue;
    }
    if (!te_word(d->name, 0) || d->ntv || d->tarity || d->nargs > 3 || !d->res) {
      return 0;
    }
    for (int j = 0; j < sig->nsym; j++) {
      if (!strcmp(d->name, sig->symbols[j]->name)) {
        return 0;
      }
    }
    if (d->is_sort) {
      if (sig->sort || d->nargs || strcmp(d->res, "$tType")) {
        return 0;
      }
      sig->sort = d->name;
    } else {
      sig->symbols[sig->nsym++] = d;
    }
  }
  if (!sig->sort || !sig->nsym) {
    return 0;
  }
  for (int i = 0; i < sig->nsym; i++) {
    const I10Decl *d = sig->symbols[i];
    if (!strcmp(d->name, sig->sort) || (strcmp(d->res, "$o") && strcmp(d->res, sig->sort))) {
      return 0;
    }
    for (int j = 0; j < d->nargs; j++) {
      if (!d->args[j] || strcmp(d->args[j], sig->sort)) {
        return 0;
      }
    }
  }
  int boolean = 0, goals = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    I10Form *f = r->formula;
    if (r->decl) {
      continue;
    }
    if (!f || (r->role != PC_ROLE_AXIOM && r->role != PC_ROLE_CONJ)) {
      return 0;
    }
    if (f->kind == I10F_ALL && f->vs.n && f->vs.v[0]->sort && !strcmp(f->vs.v[0]->sort, "$o")) {
      if (r->role != PC_ROLE_AXIOM || !pc_txf_boolean(r)) {
        return 0;
      }
      boolean++;
      continue;
    }
    I10Form *body = pc_txf_sorted_read(sig, f);
    if (!body || (r->role == PC_ROLE_CONJ && (++goals > 1 || sig->quantifiers))) {
      return 0;
    }
    if (sig->quantifiers == (f->kind == I10F_ALL)) {
      sources[i] = body;
    }
  }
  return goals == 1 && boolean;
}

static int pc_txf_same_shape(const I10Form *a, const I10Form *b) {
  if (a->kind != b->kind || a->n != b->n || (a->kind == I10F_CONN && a->conn != b->conn)) {
    return 0;
  }
  for (int i = 0; i < a->n; i++) {
    if (!pc_txf_same_shape(a->k[i], b->k[i])) {
      return 0;
    }
  }
  return 1;
}

#include "pc_txf_equation.c"

static int pc_txf_sorted_file(I10Form **sources, const PcTffRecord *r, I10Form *after,
                              const I10Form *expanded) {
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *origin = pc_tff_inputs.v[i];
    if (sources[i] && r->role == origin->role && pc_tff_scalar_file(r->source, origin->name, 0)) {
      return pc_txf_same_shape(expanded ? expanded : origin->formula, r->formula) &&
             pc_tff_same_formula(sources[i], after);
    }
  }
  return 0;
}

static int pc_txf_sorted_cnf(I10Form *prior, const I10Form *after) {
  I10VSet vars = pc_tff_strip_universal(&prior);
  int work = PC_TFF_NNF_WORK;
  I10Form *nnf = pc_tff_nnf_tree(prior, 0, &work);
  if (!nnf) {
    return 0;
  }
  int count = nnf->kind == I10F_AND ? nnf->n : 1;
  for (int i = 0; i < count; i++) {
    I10Form *item = nnf->kind == I10F_AND ? nnf->k[i] : nnf;
    if (pc_tff_same_formula(vars.n ? i10_fq(I10F_ALL, vars, item) : item, after)) {
      return 1;
    }
  }
  return 0;
}

static int pc_txf_clause_syntax(const I10Form *f) {
  if (f->kind == I10F_OR) {
    return f->n == 2 && pc_txf_clause_syntax(f->k[0]) && pc_txf_clause_syntax(f->k[1]);
  }
  return f->kind == I10F_LIT || (f->kind == I10F_NOT && f->k[0]->kind == I10F_LIT);
}

// Unit equality into one immediate argument of a positive predicate.
// Both substitutions must make the chosen subterms identical, and all
// other argument positions receive exactly the target substitution.
static int pc_txf_sorted_superpose(const PcTffClausal *eq, const PcTffClausal *into,
                                   const PcTffClausal *out) {
  if (eq->n != 1 || into->n != 1 || out->n != 1 || eq->lit[0]->neg || into->lit[0]->neg ||
      !eq->lit[0]->a->eq || into->lit[0]->a->eq) {
    return 0;
  }
  I10Atom *e = eq->lit[0]->a;
  I10Term *p = into->lit[0]->a->l;
  for (int dir = 0; dir < 2; dir++) {
    I10Term *lhs = dir ? e->r : e->l, *rhs = dir ? e->l : e->r;
    for (int j = 0; j < p->nargs; j++) {
      I10Term *a[PC_TFF_CL_VARS] = {0}, *b[PC_TFF_CL_VARS] = {0};
      I10Subst sa = {eq->vars.v, a, eq->vars.n}, sb = {into->vars.v, b, into->vars.n};
      if (lhs->var || p->args[j]->var || !pc_tff_cl_pivot(lhs, p->args[j], &sa, &sb)) {
        continue;
      }
      pc_tff_cl_complete(&sa);
      pc_tff_cl_complete(&sb);
      I10Term *inst = i10_subst_term(p, &sb);
      if (!i10_eq_term(i10_subst_term(lhs, &sa), inst->args[j])) {
        continue;
      }
      I10Term *args[3];
      memcpy(args, inst->args, (size_t)p->nargs * sizeof *args);
      args[j] = i10_subst_term(rhs, &sa);
      I10Lit *lit = i10_lit(0, i10_atom(0, i10_app(p->fun, args, p->nargs), NULL));
      if (pc_tff_cl_result(&lit, 1, out)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_txf_sorted_demod(const PcTffClausal *eq, const PcTffClausal *into,
                               const PcTffClausal *out) {
  if (eq->n != 1 || into->n != 1 || out->n != 1 || eq->vars.n || into->vars.n || out->vars.n ||
      eq->lit[0]->neg || !into->lit[0]->neg || !out->lit[0]->neg) {
    return 0;
  }
  I10Atom *e = eq->lit[0]->a, *a = into->lit[0]->a, *b = out->lit[0]->a;
  if (!e->eq || !a->eq || !b->eq || i10_eq_term(e->l, e->r)) {
    return 0;
  }
  for (int dir = 0; dir < 2; dir++) {
    I10Term *old = dir ? e->r : e->l, *next = dir ? e->l : e->r;
    if ((i10_eq_term(old, a->l) && i10_eq_term(next, b->l) && i10_eq_term(a->r, b->r)) ||
        (i10_eq_term(old, a->r) && i10_eq_term(next, b->r) && i10_eq_term(a->l, b->l))) {
      return 1;
    }
  }
  return 0;
}

enum { TXF_AXIOM, TXF_GOAL, TXF_NEG, TXF_NNF, TXF_SK, TXF_CLAUSE };

typedef struct {
  const I10Form *raw;
  I10Form      *form;
  PcTffClausal  clause;
  int           kind;
} PcTxfSortedStep;

static int pc_txf_sorted_infer(const PcTffRecord *r, PcTxfSortedStep *out,
                               const PcTxfSortedStep *a, const PcTxfSortedStep *b, int expanded) {
  const PcGt *src = r->source;
  const char *rule = src->kid[0]->functor;
  const PcGt *info = src->kid[1];
  I10Form *f = out->form;
  if (!strcmp(rule, "negated_conjecture")) {
    out->kind = TXF_NEG;
    return !b && a->kind == TXF_GOAL && r->role == PC_ROLE_NEGCONJ &&
           pc_tff_status(info, "cth") && r->formula->kind == I10F_NOT &&
           pc_txf_same_shape(a->raw, r->formula->k[0]) &&
           pc_tff_same_formula(pc_tff_negate_form(a->form), f);
  }
  if (r->role != PC_ROLE_PLAIN) {
    return 0;
  }
  if (!strcmp(rule, "nnf_transformation")) {
    out->kind = TXF_NNF;
    return !b && (a->kind == TXF_NEG || a->kind == TXF_AXIOM) && pc_tff_status(info, "thm") &&
           pc_tff_nnf_transformation(a->form, f, r->formula);
  }
  if (!strcmp(rule, "skolemisation")) {
    out->kind = TXF_SK;
    return !b && a->kind == TXF_NNF && pc_tff_status(info, "esa") &&
           a->form->kind != I10F_ALL && pc_txf_same_shape(a->raw, r->formula) &&
           pc_tff_same_formula(a->form, f);
  }
  out->kind = TXF_CLAUSE;
  PcTffClausal *cl = &out->clause;
  if (!i10_is_false(f)) {
    const I10Form *raw = r->formula;
    if (!pc_txf_clause_syntax(raw->kind == I10F_ALL ? raw->k[0] : raw) ||
        !pc_tff_cl_body(f, cl) || cl->n > PC_TXF_SORT_WIDTH) {
      return 0;
    }
  }
  if (!strcmp(rule, "cnf_transformation")) {
    return !b && cl->n && (a->kind == TXF_AXIOM || a->kind == TXF_NNF || a->kind == TXF_SK) &&
           pc_tff_status(info, a->kind == TXF_AXIOM ? "thm" : "esa") &&
           pc_txf_sorted_cnf(a->form, f);
  }
  if (a->kind != TXF_CLAUSE || !pc_tff_status(info, "thm")) {
    return 0;
  }
  const PcTffClausal *x = &a->clause;
  if (expanded && !b && cl->n && (!strcmp(rule, "factoring") || !strcmp(rule, "equality_resolution"))) {
    return pc_txf_equation_reduce(x, cl, !strcmp(rule, "factoring"));
  }
  if (!strcmp(rule, "equality_resolution")) {
    return !b && !cl->n && !x->vars.n && x->n == 1 && x->lit[0]->neg &&
           x->lit[0]->a->eq && i10_eq_term(x->lit[0]->a->l, x->lit[0]->a->r);
  }
  if (!b || b->kind != TXF_CLAUSE || a == b) {
    return 0;
  }
  const PcTffClausal *y = &b->clause;
  if (!strcmp(rule, "resolution")) {
    return pc_tff_cl_resolve(x, y, cl) || pc_tff_cl_resolve(y, x, cl);
  }
  if (!strcmp(rule, "superposition")) {
    return pc_txf_sorted_superpose(x, y, cl);
  }
  return !strcmp(rule, "demodulation") && pc_txf_sorted_demod(x, y, cl);
}

static int pc_txf_sorted_replay(int debug) {
  int n = pc_tff_steps.n;
  if (pc_tff_inputs.n < 2 || pc_tff_inputs.n > PC_TXF_SORT_LIMIT || n < 4 || n > PC_TXF_SORT_LIMIT) {
    return 0;
  }
  PcTxfSort sig = {0};
  I10Form *sources[PC_TXF_SORT_LIMIT] = {0};
  I10Form *expanded = NULL;
  if (pc_tff_inputs.n < 4 || !pc_txf_sorted_originals(&sig, sources)) {
    sig = (PcTxfSort){0};
    memset(sources, 0, sizeof sources);
    expanded = pc_txf_equation_inputs(&sig, sources);
    if (!expanded) {
      return 0;
    }
  }
  PcTxfSortedStep steps[PC_TXF_SORT_LIMIT] = {0};
  unsigned used = 0;
  int goals = 0;
  for (int i = 0; i < n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    const PcGt *src = r->source;
    if (!r->formula || !src || *src->e != ')' || !pc_tff_mixed_spelling(r) ||
        i10_is_false(r->formula) != (i == n - 1)) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(r->name, ((PcTffRecord *)pc_tff_steps.v[j])->name)) {
        return 0;
      }
    }
    PcTxfSortedStep *out = &steps[i];
    out->raw = r->formula;
    if (i == n - 1) {
      out->form = r->formula;
    } else {
      out->form = pc_txf_sorted_read(&sig, r->formula);
      if (!out->form || sig.quantifiers != (r->formula->kind == I10F_ALL) ||
          (expanded && !pc_txf_equation_syntax(r->formula))) {
        return 0;
      }
    }
    if (pc_tff_file(src)) {
      if (!pc_txf_sorted_file(sources, r, out->form, expanded)) {
        return 0;
      }
      out->kind = r->role == PC_ROLE_CONJ ? TXF_GOAL : TXF_AXIOM;
      goals += out->kind == TXF_GOAL;
      continue;
    }
    if (!pc_tff_gt(src, "inference", 3) || *src->b != 'i' ||
        !pc_tff_gt(src->kid[0], NULL, 0) || *src->kid[0]->b == '\'') {
      return 0;
    }
    const PcGt *info = src->kid[1], *parents = src->kid[2];
    if (!info->is_list || info->lossy || info->nkid != 1 ||
        !pc_tff_gt(info->kid[0], "status", 1) || *info->kid[0]->b != 's' ||
        *info->kid[0]->kid[0]->b == '\'' || !parents->is_list || parents->lossy ||
        parents->nkid < 1 || parents->nkid > 2) {
      return 0;
    }
    PcTxfSortedStep *from[2] = {0};
    for (int j = 0; j < parents->nkid; j++) {
      for (int k = 0; k < i; k++) {
        const PcTffRecord *p = pc_tff_steps.v[k];
        if (pc_tff_gt(parents->kid[j], p->name, 0)) {
          from[j] = &steps[k];
          used |= 1u << k;
          break;
        }
      }
      if (!from[j]) {
        return 0;
      }
    }
    if (!pc_txf_sorted_infer(r, out, from[0], from[1], expanded != NULL)) {
      if (debug) {
        fprintf(stderr, "PCDBG sorted step=%s rule=%s verdict=UNKNOWN\n", r->name, src->kid[0]->functor);
      }
      return 0;
    }
  }
  if (goals != 1 || used != (1u << (n - 1)) - 1u || steps[n - 1].kind != TXF_CLAUSE) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG %s verified: %d records\n",
            expanded ? "TXF Boolean equation" : "typed sorted clauses", n);
  }
  return 1;
}
