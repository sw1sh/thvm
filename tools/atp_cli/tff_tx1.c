// Lower the term forms of FOOL with their full TF1 types. The definitions
// are emitted before the guard pass, together with the original formulas.

struct T1Local {
  I10Fun *symbol;
  I10VSet vars;
  const I10LetDef *source;
  I10Term *inline_rhs;
};

static int t1_term_size(const I10Term *t, int limit) {
  if (t == NULL || limit <= 0) {
    return 1;
  }
  int n = 1;
  for (int i = 0; i < t->nargs && n <= limit; i++) {
    n += t1_term_size(t->args[i], limit - n + 1);
  }
  return n;
}

static void t1_type_vars(const I10Term *t, I10Vec *acc);

static int t1_is_bool(const I10Term *type) {
  return type != NULL && g_t1_bool != NULL && type->var == NULL && type->fun == g_t1_bool->fun;
}

static T1Sym *t1_aux_symbol(const char *prefix, I10VSet vars, I10Term *type, I10VSet *ordered) {
  T1Sym *s = i10_alloc(sizeof(T1Sym));
  s->name = t1_fresh(i10_fmt("%s%d", prefix, g_t1_defs.n));
  s->res = type;
  s->tv = i10_alloc((size_t)(vars.n + 1) * sizeof(I10Name *));
  s->args = i10_alloc((size_t)(vars.n + 1) * sizeof(I10Term *));
  I10Name **names = i10_alloc((size_t)(vars.n + 1) * sizeof(I10Name *));
  for (int i = 0; i < vars.n; i++) {
    if (t1_tvar(vars.v[i])) {
      s->tv[s->ntv] = vars.v[i];
      names[s->ntv++] = vars.v[i];
    }
  }
  for (int i = 0; i < vars.n; i++) {
    if (!t1_tvar(vars.v[i])) {
      s->args[s->nargs] = vars.v[i]->ty;
      names[s->ntv + s->nargs++] = vars.v[i];
    }
  }
  ordered->n = vars.n;
  ordered->v = names;
  s->fun = i10_symbol(s->name, vars.n, 0);
  t1_note_fun(s);
  return s;
}

static void t1_aux_record(const char *name, I10Form *f, const char *source) {
  I10Input *in = i10_alloc(sizeof(I10Input));
  in->tag = t1_fresh(name);
  in->role = "axiom";
  in->f = f;
  i10_push(&g_t1_defs, in);
  prov_intro_note(in->tag, source);
}

static void t1_aux_definition(const T1Sym *s, I10VSet vars, I10Form *body) {
  I10Form *definition = vars.n > 0 ? i10_fq(I10F_ALL, i10_vs_of(vars.v, vars.n), body) : body;
  t1_aux_record(i10_fmt("%s_def", s->name), definition,
                i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", s->name));
}

static I10Term *t1_truth(int positive) {
  if (g_t1_true == NULL) {
    I10Term *bool_type = t1_bool_type();
    I10VSet empty = i10_vs_empty();
    I10VSet ignored;
    T1Sym *yes = t1_aux_symbol("tx_true", empty, bool_type, &ignored);
    T1Sym *no = t1_aux_symbol("tx_false", empty, bool_type, &ignored);
    g_t1_true = i10_app(yes->fun, NULL, 0);
    g_t1_false = i10_app(no->fun, NULL, 0);
  }
  return positive ? g_t1_true : g_t1_false;
}

static I10VSet t1_dependencies(I10VSet vars, I10Term *result) {
  I10Vec tv = {0};
  for (int i = 0; i < vars.n; i++) {
    if (!t1_tvar(vars.v[i])) {
      t1_type_vars(vars.v[i]->ty, &tv);
    }
  }
  if (result != NULL) {
    t1_type_vars(result, &tv);
  }
  return i10_vs_union(vars, i10_vs_of((I10Name **)tv.v, tv.n));
}

static I10VSet t1_term_dependencies(I10Term *t) {
  I10Vec vars = {0};
  i10_term_vars(t, &vars);
  return t1_dependencies(i10_vs_of((I10Name **)vars.v, vars.n), NULL);
}

// A type variable can be free through a term binder even when the formula
// has no explicit occurrence of the type argument.
static I10VSet t1_formula_dependencies(I10Form *f) {
  if (f->kind == I10F_LIT) {
    return t1_dependencies(i10_free(f), NULL);
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    I10VSet vars = i10_vs_union(t1_formula_dependencies(f->k[0]), t1_dependencies(f->vs, NULL));
    return i10_vs_diff(vars, f->vs);
  }
  I10VSet vars = i10_vs_empty();
  for (int i = 0; i < f->n; i++) {
    vars = i10_vs_union(vars, t1_formula_dependencies(f->k[i]));
  }
  return vars;
}

static I10Term *t1_case_value(I10Form *condition, I10Term *yes, I10Term *no, I10Term *type) {
  if (ta_const(condition)) {
    return i10_is_true(condition) ? yes : no;
  }
  I10VSet vars = i10_vs_union(t1_formula_dependencies(condition),
                            i10_vs_union(t1_term_dependencies(yes), t1_term_dependencies(no)));
  vars = t1_dependencies(vars, type);
  I10VSet ordered;
  T1Sym *g = t1_aux_symbol("tx_value", vars, type, &ordered);
  I10Term *value = tf_apply(g->fun, ordered, NULL, 0);
  t1_aux_definition(g, ordered, tf_cases(condition, value, yes, no));
  return value;
}

static I10Term *t1_formula_value(I10Form *formula) {
  I10Term *yes = t1_truth(1);
  I10Term *no = t1_truth(0);
  return t1_case_value(formula, yes, no, g_t1_bool);
}

static I10Term *t1_local_app(const T1Sym *s, I10Term **args) {
  const T1Local *local = s->local;
  if (local->inline_rhs != NULL) {
    return local->inline_rhs;
  }
  const I10LetDef *def = local->source;
  I10Term **out = i10_alloc((size_t)(local->vars.n + 1) * sizeof(I10Term *));
  for (int i = 0; i < local->vars.n; i++) {
    I10Name *v = local->vars.v[i];
    int j = 0;
    while (j < def->nparams && def->params[j] != v) {
      j++;
    }
    out[i] = j == def->nparams ? i10_var_term(v) : args[j];
  }
  return i10_app(local->symbol, out, local->vars.n);
}

static void t1_let_definition(const I10LetDef *def) {
  T1Sym *s = t1_sym_of(def->sym);
  if (s->local != NULL) {
    return;
  }
  for (int i = 0; i < def->nparams; i++) {
    t1_bind(def->params[i]);
  }
  I10Term *rhs_type;
  I10Term *rhs = t1_term(def->rhs, &rhs_type);
  I10Term *type = s->res != NULL ? s->res : t1_bool_type();
  if (!t1_same(rhs_type, type)) {
    i10_fail(I10_RC_INPUT, "$let definition has type %s, expected %s", t1_text(rhs_type), t1_text(type));
  }
  if (def->nparams == 0 && s->res != NULL && !t1_is_bool(type) &&
      t1_term_size(rhs, 16) <= 16) {
    T1Local *local = i10_alloc(sizeof(T1Local));
    local->source = def;
    local->inline_rhs = rhs;
    s->local = local;
    return;
  }
  I10VSet params = i10_vs_of(def->params, def->nparams);
  I10VSet vars = t1_dependencies(i10_vs_union(params, t1_term_dependencies(rhs)), type);
  I10VSet ordered;
  T1Sym *g = t1_aux_symbol("tx_let", vars, type, &ordered);
  I10Term *lhs = tf_apply(g->fun, ordered, NULL, 0);
  t1_aux_definition(g, ordered, tf_eq(0, lhs, rhs));
  T1Local *local = i10_alloc(sizeof(T1Local));
  local->symbol = g->fun;
  local->vars = ordered;
  local->source = def;
  s->local = local;
}

static void t1_let_definitions(const I10Let *let) {
  g_t1_extended = 1;
  for (int i = 0; i < let->n; i++) {
    t1_let_definition(let->defs[i]);
  }
}

static I10Term *t1_term(const I10Term *t, I10Term **type) {
  switch (t->fool) {
    case I10X_FORM: {
      I10Term *value = t1_formula_value(t1_form(t->form));
      *type = g_t1_bool;
      return value;
    }
    case I10X_ITE: {
      g_t1_extended = 1;
      I10Form *c = t1_form(t->args[0]->form);
      I10Term *a = t1_term(t->args[1], type);
      I10Term *other;
      I10Term *b = t1_term(t->args[2], &other);
      if (!t1_same(*type, other)) {
        i10_fail(I10_RC_INPUT, "$ite branches have types %s and %s", t1_text(*type), t1_text(other));
      }
      return t1_case_value(c, a, b, *type);
    }
    case I10X_LET:
      t1_let_definitions(t->let);
      return t1_term(t->let->body, type);
    case I10X_TUPLE:
      tf_tuple();
    default:
      break;
  }
  if (t->var != NULL) {
    if (t1_tvar(t->var)) {
      i10_fail(I10_RC_INPUT, "type variable %s is used as a term", t->var->base);
    }
    *type = t->var->ty;
    return (I10Term *)t;
  }
  if (t->fun->pred && t->fun->name->base[0] == '\x03') {
    I10Form *formula = t1_arithmetic_predicate(t);
    *type = t1_bool_type();
    return t1_formula_value(formula);
  }
  I10Term *term = t1_app(t, type);
  if (*type == NULL) {
    *type = t1_bool_type();
    return t1_formula_value(tf_atom(term));
  }
  return term;
}

static I10Form *t1_holds(const I10Term *t) {
  switch (t->fool) {
    case I10X_FORM:
      return t1_form(t->form);
    case I10X_LET:
      t1_let_definitions(t->let);
      return t1_holds(t->let->body);
    case I10X_ITE: {
      I10Form *condition = t1_form(t->args[0]->form);
      I10Form *yes = t1_holds(t->args[1]);
      I10Form *no = t1_holds(t->args[2]);
      if (ta_const(condition)) {
        return i10_is_true(condition) ? yes : no;
      }
      if (condition->kind != I10F_LIT) {
        // Share the condition so nested conditionals do not expand twice at each level.
        I10Term *value = t1_formula_value(condition);
        condition = tf_eq(0, value, t1_truth(1));
      }
      return tf_and(tf_imp(condition, yes), tf_imp(i10_f1(I10F_NOT, condition), no));
    }
    default:
      break;
  }
  if (t->fun != NULL && t->fun->pred && t->fun->name->base[0] == '\x03') {
    return t1_arithmetic_predicate(t);
  }
  I10Term *type;
  I10Term *value = (t->fool == I10X_PLAIN && t->var == NULL) ? t1_app(t, &type) : t1_term(t, &type);
  if (type == NULL) {
    return tf_atom(value);
  }
  if (!t1_is_bool(type)) {
    i10_fail(I10_RC_INPUT, "a term of type %s is used as a formula", t1_text(type));
  }
  return tf_eq(0, value, t1_truth(1));
}

static void t1_bool_domain(void) {
  if (g_t1_bool == NULL) {
    return;
  }
  I10Term *yes = t1_truth(1);
  I10Term *no = t1_truth(0);
  I10Name *v = i10_name_var("B", g_i10_counter++);
  v->ty = g_t1_bool;
  I10Term *b = i10_var_term(v);
  I10Form *range = i10_f2(I10F_OR, 0, tf_eq(0, b, yes), tf_eq(0, b, no));
  t1_aux_record("tx_bool_distinct", tf_eq(1, yes, no), "introduced(theory_axiom, [])");
  t1_aux_record("tx_bool_exhaustive", i10_fq(I10F_ALL, i10_vs_of(&v, 1), range),
                "introduced(theory_axiom, [])");
}
