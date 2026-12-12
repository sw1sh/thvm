// A closed witness certificate needs no real-valued search or rounding.
// Keep this fragment separate from the integer clause calculus.
static int pc_tff_decimal(const I10Term *term, TaNum *value) {
  if (term == NULL || term->var || term->fool != I10X_PLAIN || term->fun == NULL ||
      term->nargs != 0 || term->fun->name->base[0] != '\x01') {
    return 0;
  }
  const char *text = term->fun->name->base + 1;
  const char *p = text + (*text == '-' || *text == '+');
  size_t whole = strspn(p, "0123456789");
  if (whole == 0 || p[whole] != '.') {
    return 0;
  }
  p += whole + 1;
  return *p && !p[strspn(p, "0123456789")] && ta_parse(text, value) && value->s == TA_REAL;
}

static int pc_tff_real_term(I10Term *term, I10VSet vars, TaNum *value) {
  if (term->var != NULL) {
    for (int i = 0; i < vars.n; i++) {
      if (term->var == vars.v[i]) {
        return value == NULL;
      }
    }
    return 0;
  }
  if (term->fool != I10X_PLAIN || term->fun == NULL) {
    return 0;
  }
  TaNum args[2];
  if (!term->nargs) {
    return pc_tff_decimal(term, value ? value : args);
  }
  int op = pc_tff_ring_op(term);
  if (term->nargs != 2 || (op != TA_SUM && op != TA_PROD)) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    if (!pc_tff_real_term(term->args[i], vars, value ? &args[i] : NULL)) {
      return 0;
    }
  }
  return value == NULL || ta_eval(op, TA_REAL, args, value);
}

// Convert only the input's non-strict comparisons to the printed form.
// With no variables in scope the entire conjunction must evaluate to true.
static I10Form *pc_tff_real_body(I10Form *f, I10VSet vars, int original) {
  if (f->kind == I10F_AND && f->n == 2) {
    I10Form *a = pc_tff_real_body(f->k[0], vars, original);
    I10Form *b = pc_tff_real_body(f->k[1], vars, original);
    return a && b ? i10_f2(I10F_AND, 0, a, b) : NULL;
  }
  int neg = f->kind == I10F_NOT;
  I10Form *atom = neg ? f->k[0] : f;
  if (atom->kind != I10F_LIT || atom->lit->neg || atom->lit->a->eq) {
    return NULL;
  }
  I10Term *p = atom->lit->a->l;
  if (p->var || p->fool != I10X_PLAIN || !p->fun) {
    return NULL;
  }
  TaNum args[2];
  const char *name = p->fun->name->base;
  if (!neg && p->nargs == 1 && strcmp(name, "\x03$is_int") == 0) {
    return pc_tff_real_term(p->args[0], vars, vars.n ? NULL : args) &&
           (vars.n || args[0].d == 1) ? f : NULL;
  }
  if (p->nargs != 2 || neg == original ||
      strcmp(name, original ? "\x03$lesseq" : "\x03$less") != 0) {
    return NULL;
  }
  for (int i = 0; i < 2; i++) {
    if (!pc_tff_real_term(p->args[i], vars, vars.n ? NULL : &args[i])) {
      return NULL;
    }
  }
  if (original) {
    I10Term *reversed[] = {p->args[1], p->args[0]};
    I10Term *less = i10_app(i10_symbol("\x03$less", 2, 1), reversed, 2);
    return i10_f1(I10F_NOT, i10_flit(i10_lit(0, i10_atom(0, less, NULL))));
  }
  if (!vars.n) {
    // Refuse an overflowing cross product instead of comparing doubles.
    ta_i128 x, y;
    if (!ta_mul_ok(args[0].n, args[1].d, &x) || !ta_mul_ok(args[1].n, args[0].d, &y) || x < y) {
      return NULL;
    }
  }
  return f;
}

static int pc_tff_real_scope(I10Form *f) {
  if (f->kind != I10F_EX || f->vs.n < 1 || f->vs.n > PC_TFF_BINDINGS) {
    return 0;
  }
  for (int i = 0; i < f->vs.n; i++) {
    I10Name *v = f->vs.v[i];
    if (!v->sort || strcmp(v->sort, "$real") != 0) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (strcmp(v->base, f->vs.v[j]->base) == 0) {
        return 0;
      }
    }
  }
  return 1;
}

// No nested quantifiers occur in this fragment. Match by binder position
// for the two existential formulas, then by the explicit real witnesses.
static I10Form *pc_tff_real_image(I10Form *prior, I10VSet vars, I10Form *f, const PcGt *binds) {
  I10Term *values[PC_TFF_BINDINGS];
  I10VSet next = i10_vs_empty();
  if (binds == NULL) {
    if (!pc_tff_real_scope(f) || f->vs.n != vars.n) {
      return NULL;
    }
    next = f->vs;
    f = f->k[0];
    for (int i = 0; i < vars.n; i++) {
      values[i] = i10_var_term(next.v[i]);
    }
  } else {
    for (int i = 0; i < vars.n; i++) {
      const PcGt *binding = binds->kid[i + 1];
      TaNum number;
      values[i] = pc_tff_bound_term(binding, vars.v[i]);
      if (!pc_tff_decimal(values[i], &number) || !pc_tff_gt(binding->kid[1], NULL, 0)) {
        return NULL;
      }
    }
  }
  I10Form *body = pc_tff_real_body(f, next, 0);
  I10Subst subst = {vars.v, values, vars.n};
  return body && pc_tff_same_form_scoped(prior, body, subst, PC_TFF_EXACT) ? body : NULL;
}

static int pc_tff_real_witness(int debug) {
  const PcTffRecord *input = pc_tff_inputs.v[0];
  const int roles[] = {PC_ROLE_CONJ, PC_ROLE_NEGCONJ, PC_ROLE_PLAIN, PC_ROLE_PLAIN};
  const char *rules[] = {"theory_normalization", "negated_conjecture", "instantiation", "evaluation"};
  if (input->role != PC_ROLE_CONJ || input->source != NULL || !pc_tff_real_scope(input->formula)) {
    return 0;
  }
  I10VSet vars = input->formula->vs;
  I10Form *prior = pc_tff_real_body(input->formula->k[0], vars, 1);
  if (!prior) {
    return 0;
  }
  const char *previous = NULL;
  for (int i = 0; i < 4; i++) {
    const PcTffRecord *rec = pc_tff_steps.v[i];
    const PcGt *src = rec->source;
    if (rec->role != roles[i] || rec->formula == NULL ||
        !pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], rules[i], 0)) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (strcmp(rec->name, ((PcTffRecord *)pc_tff_steps.v[j])->name) == 0) {
        return 0;
      }
    }
    const PcGt *info = src->kid[1], *parents = src->kid[2];
    if (!pc_tff_status(info, i == 1 ? "cth" : "thm") || info->nkid != 1 + (i == 2 ? vars.n : 0) ||
        !parents->is_list || parents->lossy || parents->nkid != 1 ||
        (i && !pc_tff_gt(parents->kid[0], previous, 0))) {
      return 0;
    }
    I10Form *f = rec->formula;
    if (i == 0) {
      const PcGt *file = pc_tff_source_file(src);
      if (!file || strcmp(file->kid[0]->functor, pc_prob_directive) != 0 ||
          strcmp(file->kid[1]->functor, input->name) != 0) {
        return 0;
      }
    } else if (i == 1 || i == 2) {
      if (f->kind != I10F_NOT) {
        return 0;
      }
      f = f->k[0];
    }
    if (i < 3) {
      prior = pc_tff_real_image(prior, vars, f, i == 2 ? info : NULL);
      if (!prior) {
        return 0;
      }
      if (i < 2) {
        vars = f->vs;
      }
    } else if (f->kind != I10F_OR || f->n != 0) {
      return 0;
    }
    if (debug) {
      fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=VALID\n", rec->name, rules[i]);
    }
    previous = rec->name;
  }
  return 1;
}
