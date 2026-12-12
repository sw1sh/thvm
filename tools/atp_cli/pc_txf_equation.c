// For individual-valued functions over Booleans the selectors are
// syntax only. They never become individuals, variables or equations.
static int pc_txf_equation_fun(const PcTxfSort *sig, const I10Term *t) {
  if (!t || t->fool != I10X_PLAIN || t->var || !t->fun || t->fun->pred ||
      t->fun->arity != 1 || t->nargs != 1) {
    return 0;
  }
  for (int i = 0; i < sig->nsym; i++) {
    if (!strcmp(sig->symbols[i]->name, t->fun->name->base)) {
      return 1;
    }
  }
  return 0;
}

static I10Term *pc_txf_equation_at(I10Fun *fun, int bit) {
  I10Term *arg = i10_app(i10_symbol(bit ? "tt" : "ff", 0, 0), NULL, 0);
  return i10_app(fun, &arg, 1);
}

static I10Term *pc_txf_equation_value(const PcTxfSort *sig, const I10Term *t) {
  if (!pc_txf_equation_fun(sig, t) || t->args[0]->fool != I10X_FORM) {
    return NULL;
  }
  const I10Form *f = t->args[0]->form;
  return i10_is_true(f) || i10_is_false(f) ? pc_txf_equation_at(t->fun, i10_is_true(f)) : NULL;
}

static I10Form *pc_txf_equation_inputs(PcTxfSort *sig, I10Form **sources) {
  static const I10Decl tt = {.name = "tt", .res = "$i"};
  static const I10Decl ff = {.name = "ff", .res = "$i"};
  int pos = pc_tff_inputs.n - 1;
  if (pos < 1 || pos > 8) {
    return NULL;
  }
  for (int i = 0; i <= pos; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source || !pc_tff_mixed_spelling(r) || strpbrk(r->text, "'\"")) {
      return NULL;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(r->name, ((PcTffRecord *)pc_tff_inputs.v[j])->name)) {
        return NULL;
      }
    }
    if (i == pos) {
      break;
    }
    const I10Decl *d = r->decl;
    if (!d || d->is_sort || d->ntv || d->tarity || d->nargs != 1 ||
        strcmp(d->res, "$i") || strcmp(d->args[0], "$o") || !te_word(d->name, 0) ||
        !strcmp(d->name, "tt") || !strcmp(d->name, "ff")) {
      return NULL;
    }
    for (int j = 0; j < sig->nsym; j++) {
      if (!strcmp(sig->symbols[j]->name, d->name)) {
        return NULL;
      }
    }
    sig->symbols[sig->nsym++] = d;
  }
  const PcTffRecord *goal = pc_tff_inputs.v[pos];
  const I10Form *g = goal->formula;
  if (goal->role != PC_ROLE_CONJ || !g || g->kind != I10F_LIT || g->lit->neg || !g->lit->a->eq) {
    return NULL;
  }
  I10Term *left = g->lit->a->l, *rhs = pc_txf_equation_value(sig, g->lit->a->r);
  if (!rhs || !pc_txf_equation_fun(sig, left) || left->args[0]->fool != I10X_FORM) {
    return NULL;
  }
  const I10Form *cond = left->args[0]->form;
  if (cond->kind != I10F_LIT || !cond->lit->a->eq || cond->lit->neg) {
    return NULL;
  }
  I10Term *a = pc_txf_equation_value(sig, cond->lit->a->l);
  I10Term *b = pc_txf_equation_value(sig, cond->lit->a->r);
  if (!a || !b) {
    return NULL;
  }
  I10Form *test = i10_flit(i10_lit(0, i10_atom(1, a, b)));
  I10Form *arm[2];
  for (int i = 0; i < 2; i++) {
    I10Term *term = pc_txf_equation_at(left->fun, !i);
    I10Form *eq   = i10_flit(i10_lit(0, i10_atom(1, term, rhs)));
    arm[i] = i10_f2(I10F_AND, 0, i ? i10_f1(I10F_NOT, test) : test, eq);
  }
  I10Form *raw = i10_f2(I10F_OR, 0, arm[0], arm[1]);
  sig->sort = "$i";
  sig->symbols[sig->nsym++] = &tt;
  sig->symbols[sig->nsym++] = &ff;
  sources[pos] = pc_txf_sorted_read(sig, raw);
  return sources[pos] ? raw : NULL;
}

// The common reader has checked all symbol arities and kinds. Constrain
// each operand to F(tt) or F(ff), with no extension to quantifiers.
static int pc_txf_equation_syntax(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return a->eq && a->l->nargs == 1 && a->r->nargs == 1 &&
           !a->l->args[0]->nargs && !a->r->args[0]->nargs;
  }
  if (f->kind == I10F_NOT) {
    return pc_txf_equation_syntax(f->k[0]);
  }
  return (f->kind == I10F_AND || f->kind == I10F_OR) && f->n == 2 &&
         pc_txf_equation_syntax(f->k[0]) && pc_txf_equation_syntax(f->k[1]);
}

static int pc_txf_equation_reduce(const PcTffClausal *in, const PcTffClausal *out, int factor) {
  if (in->n != 2 || out->n != 1 || in->vars.n || out->vars.n) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    const I10Lit *keep = in->lit[i], *drop = in->lit[1 - i];
    int duplicate = keep->neg == drop->neg && tff_proof_eq_atom(keep->a, drop->a);
    int reflexive = drop->neg && drop->a->eq && i10_eq_term(drop->a->l, drop->a->r);
    if ((factor ? duplicate : reflexive) && keep->neg == out->lit[0]->neg &&
        tff_proof_eq_atom(keep->a, out->lit[0]->a)) {
      return 1;
    }
  }
  return 0;
}
