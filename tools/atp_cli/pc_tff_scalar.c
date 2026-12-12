// Certificates that reduce an implication to A => A, or a quantified
// equality to true. Compute a*X+b over the declared sort with exact bounds.
typedef struct {
  TaNum a, b;
  int   used;
} PcTffLinear;

static int pc_tff_linear_term(const I10Term *term, const I10Name *v, int sort, int depth,
                              int *left, PcTffLinear *out) {
  if (!term || term->fool != I10X_PLAIN || depth >= 12 || --*left < 0) {
    return 0;
  }
  if (term->var) {
    *out = (PcTffLinear){{sort, 1, 1}, {sort, 0, 1}, 1};
    return term->var == v;
  }
  if (!term->fun || term->fun->pred || term->fun->arity != term->nargs) {
    return 0;
  }
  if (!term->nargs) {
    const char *name = term->fun->name->base;
    out->used = 0;
    out->a = (TaNum){sort, 0, 1};
    return *name == '\x01' && pc_tff_fold_number(name + 1, &out->b) && out->b.s == sort;
  }
  int op = pc_tff_ring_op(term);
  PcTffLinear x, y;
  if (op < 0 || term->nargs != k_ta_op[op].arity ||
      !pc_tff_linear_term(term->args[0], v, sort, depth + 1, left, &x)) {
    return 0;
  }
  if (op == TA_NEG) {
    *out = x;
    out->a.n = -x.a.n;
    out->b.n = -x.b.n;
    return 1;
  }
  if (!pc_tff_linear_term(term->args[1], v, sort, depth + 1, left, &y)) {
    return 0;
  }
  out->used = x.used || y.used;
  if (op == TA_PROD) {
    if (x.used && y.used) {
      return 0;
    }
    TaNum slope = x.used ? x.a : y.a;
    TaNum scale = x.used ? y.b : x.b;
    return pc_tff_fold_binary(op, slope, scale, &out->a) &&
           pc_tff_fold_binary(op, x.b, y.b, &out->b);
  }
  return pc_tff_fold_binary(op, x.a, y.a, &out->a) &&
         pc_tff_fold_binary(op, x.b, y.b, &out->b);
}

// With a target numeral, both directions of the equivalence to X=c
// require a nonzero slope. Testing just the displayed root is insufficient.
static int pc_tff_scalar_eq(const I10Form *f, const I10Name *v, int sort, const TaNum *root) {
  if (f->kind != I10F_LIT || f->lit->neg || !f->lit->a->eq) {
    return 0;
  }
  int left = 64;
  PcTffLinear x, y;
  TaNum a, b, ac, result;
  if (!pc_tff_linear_term(f->lit->a->l, v, sort, 0, &left, &x) ||
      !pc_tff_linear_term(f->lit->a->r, v, sort, 0, &left, &y) || !(x.used || y.used) ||
      !pc_tff_fold_binary(TA_DIFF, x.a, y.a, &a) || !pc_tff_fold_binary(TA_DIFF, x.b, y.b, &b)) {
    return 0;
  }
  if (!root) {
    return !a.n && !b.n;
  }
  return a.n && pc_tff_fold_binary(TA_PROD, a, *root, &ac) &&
         pc_tff_fold_binary(TA_SUM, ac, b, &result) && !result.n;
}

static int pc_tff_scalar_identity(const I10Form *f) {
  if (f->vs.n != 1 || !f->vs.v[0]->sort) {
    return 0;
  }
  const I10Name *v = f->vs.v[0];
  int sort = ta_sort_ix(v->sort);
  return sort >= 0 && pc_tff_scalar_eq(f->k[0], v, sort, NULL);
}

static int pc_tff_scalar_file(const PcGt *src, const char *name, int normalized) {
  const PcGt *file = pc_tff_source_file(src);
  if (!file || *file->b != 'f' || *file->kid[0]->b != '\'' ||
      strcmp(file->kid[0]->functor, pc_prob_directive) || !pc_tff_gt(file->kid[1], name, 0)) {
    return 0;
  }
  if (!normalized) {
    return file == src;
  }
  return file != src && *src->b == 'i' && *src->kid[0]->b == 't' &&
         *src->kid[1]->kid[0]->b == 's' && *src->kid[1]->kid[0]->kid[0]->b == 't';
}

typedef struct {
  const I10Name *var;
  const char    *symbol, *numeral;
  TaNum          root;
  int            sort;
} PcTffScalar;

static const I10Term *pc_tff_scalar_arg(const I10Atom *a, const char *symbol) {
  const I10Term *p = a->l;
  if (a->eq || p->var || p->fool != I10X_PLAIN || !p->fun || !p->fun->pred ||
      p->nargs != 1 || p->fun->arity != 1 || strcmp(p->fun->name->base, symbol)) {
    return NULL;
  }
  return p->args[0];
}

// Check one occurrence of the normalized atom. In the quantified case
// the only ground substitute allowed is the declared Skolem constant.
static int pc_tff_scalar_atom(PcTffScalar *s, const I10Form *f, const I10Name *v, int neg) {
  if (neg && (!s->var || v)) {
    if (f->kind != I10F_NOT) {
      return 0;
    }
    neg = 0;
    f = f->k[0];
  }
  if (f->kind != I10F_LIT || f->lit->neg != neg) {
    return 0;
  }
  const I10Atom *a = f->lit->a;
  const I10Term *number;
  if (s->var) {
    const I10Term *x = a->l;
    if (!a->eq || x->fool != I10X_PLAIN ||
        (v ? x->var != v : x->var || !x->fun || x->fun->pred || x->nargs ||
                          x->fun->arity || strcmp(x->fun->name->base, s->symbol))) {
      return 0;
    }
    number = a->r;
  } else {
    number = pc_tff_scalar_arg(a, s->symbol);
  }
  if (!number || number->var || number->fool != I10X_PLAIN || !number->fun ||
      number->fun->pred || number->nargs || number->fun->arity) {
    return 0;
  }
  const char *name = number->fun->name->base;
  if (s->numeral) {
    return !strcmp(name, s->numeral);
  }
  s->numeral = name;
  return *name == '\x01' && pc_tff_fold_number(name + 1, &s->root) && s->root.s == s->sort;
}

static int pc_tff_scalar_origin(const PcTffScalar *s, const I10Form *imp) {
  int left = 64;
  for (int i = 0; i < 2; i++) {
    const I10Form *f = imp->k[i];
    if (s->var) {
      if (!pc_tff_scalar_eq(f, s->var, s->sort, &s->root)) {
        return 0;
      }
    } else {
      TaNum actual;
      if (f->kind != I10F_LIT || f->lit->neg ||
          !pc_tff_fold_term(pc_tff_scalar_arg(f->lit->a, s->symbol), &actual, 0, &left) ||
          actual.s != s->sort || actual.n != s->root.n || actual.d != s->root.d) {
        return 0;
      }
    }
  }
  return 1;
}

static int pc_tff_scalar_intro(const PcGt *info, const PcTffScalar *s) {
  if (info->nkid != 3 || !pc_tff_gt(info->kid[1], "new_symbols", 2) ||
      *info->kid[1]->b != 'n' || !pc_tff_gt(info->kid[1]->kid[0], "skolem", 0) ||
      *info->kid[1]->kid[0]->b != 's') {
    return 0;
  }
  const PcGt *names = info->kid[1]->kid[1], *bind = info->kid[2];
  return names->is_list && !names->lossy && names->nkid == 1 &&
         pc_tff_gt(names->kid[0], s->symbol, 0) && *names->kid[0]->b != '\'' &&
         pc_tff_gt(bind, "bind", 2) && *bind->b == 'b' &&
         pc_tff_gt(bind->kid[0], s->var->base, 0) && *bind->kid[0]->b != '\'' &&
         pc_tff_gt(bind->kid[1], s->symbol, 0) && *bind->kid[1]->b != '\'';
}

// Return -1 outside the two implication profiles, leaving ordinary
// derivations to the general checker.
static int pc_tff_scalar_implication(int debug) {
  int quantified = pc_tff_inputs.n == 1 && pc_tff_steps.n == 7;
  if (!quantified && !(pc_tff_inputs.n == 2 && pc_tff_steps.n == 6)) {
    return -1;
  }
  const PcTffRecord *input = pc_tff_inputs.v[quantified ? 0 : 1];
  const PcTffRecord *type = quantified ? pc_tff_steps.v[0] : pc_tff_inputs.v[0];
  const PcTffRecord *first = pc_tff_steps.v[quantified];
  const I10Form *imp = input->formula;
  const I10Form *normalized = first->formula;
  if (!type->decl || !imp || !normalized) {
    return -1;
  }
  PcTffScalar s = {0};
  if (quantified) {
    if (imp->kind != I10F_ALL || imp->vs.n != 1 || normalized->kind != I10F_ALL) {
      return -1;
    }
    s.var = imp->vs.v[0];
    imp = imp->k[0];
    normalized = normalized->k[0];
  }
  if (imp->kind != I10F_CONN || imp->conn != I10C_IMPLIES || imp->n != 2 ||
      normalized->kind != I10F_OR || normalized->n != 2 || normalized->k[0]->kind != I10F_NOT) {
    return -1;
  }
  const I10Decl *decl = type->decl;
  s.symbol = decl->name;
  if (input->source || input->role != PC_ROLE_CONJ || !pc_tff_mixed_spelling(input) ||
      type->source || !pc_tff_mixed_spelling(type) || !strcmp(type->name, input->name) ||
      decl->is_sort || decl->ntv || decl->tarity || !te_word(s.symbol, 0) || !decl->res) {
    return 0;
  }
  if (quantified) {
    if (decl->nargs || !s.var->sort || strcmp(s.var->sort, decl->res)) {
      return 0;
    }
    s.sort = ta_sort_ix(decl->res);
  } else {
    if (decl->nargs != 1 || !decl->args[0] || strcmp(decl->res, "$o")) {
      return 0;
    }
    s.sort = ta_sort_ix(decl->args[0]);
  }
  if (s.sort < 0) {
    return 0;
  }
  static const char *const rules[] = {"theory_normalization", "negated_conjecture", "skolemize",
                                      "clausify", "clausify", "resolution"};
  static const int parent[] = {0, 0, 1, 2, 2, 3};
  const char *names[6];
  for (int i = 0; i < 6; i++) {
    const PcTffRecord *step = pc_tff_steps.v[i + quantified];
    const PcGt *src = step->source;
    const I10Form *f = step->formula;
    int role = !i ? PC_ROLE_CONJ : i == 1 ? PC_ROLE_NEGCONJ : PC_ROLE_PLAIN;
    if (!f || step->role != role || !pc_tff_mixed_spelling(step) || !src || *src->e != ')' ||
        (quantified && !strcmp(step->name, type->name))) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(step->name, names[j])) {
        return 0;
      }
    }
    names[i] = step->name;
    if (!i) {
      if (!pc_tff_scalar_file(src, input->name, quantified)) {
        return 0;
      }
    } else {
      if (!pc_tff_gt(src, "inference", 3) || *src->b != 'i' ||
          !pc_tff_gt(src->kid[0], rules[i], 0) || *src->kid[0]->b == '\'') {
        return 0;
      }
      const PcGt *info = src->kid[1], *from = src->kid[2];
      int skolem = quantified && i == 2;
      if (!pc_tff_status(info, i == 1 ? "cth" : skolem ? "esa" : "thm") ||
          *info->kid[0]->b != 's' || *info->kid[0]->kid[0]->b == '\'' ||
          (skolem ? !pc_tff_scalar_intro(info, &s) : info->nkid != 1) ||
          !from->is_list || from->lossy || from->nkid != (i == 5 ? 2 : 1) ||
          !pc_tff_gt(from->kid[0], names[parent[i]], 0) ||
          (i == 5 && !pc_tff_gt(from->kid[1], names[4], 0))) {
        return 0;
      }
    }
    if (i < 2) {
      if (i) {
        if (f->kind != I10F_NOT) {
          return 0;
        }
        f = f->k[0];
      }
      const I10Name *v = NULL;
      if (quantified) {
        if (f->kind != I10F_ALL || f->vs.n != 1 || !f->vs.v[0]->sort ||
            strcmp(f->vs.v[0]->sort, s.var->sort) || strcmp(f->vs.v[0]->base, s.var->base)) {
          return 0;
        }
        v = f->vs.v[0];
        f = f->k[0];
      }
      if (f->kind != I10F_OR || f->n != 2 ||
          !pc_tff_scalar_atom(&s, f->k[0], v, 1) || !pc_tff_scalar_atom(&s, f->k[1], v, 0) ||
          (!i && !pc_tff_scalar_origin(&s, imp))) {
        return 0;
      }
    } else if (i == 2) {
      if (f->kind != I10F_AND || f->n != 2 ||
          !pc_tff_scalar_atom(&s, f->k[0], NULL, 0) || !pc_tff_scalar_atom(&s, f->k[1], NULL, 1)) {
        return 0;
      }
    } else if (i < 5) {
      if (!pc_tff_scalar_atom(&s, f, NULL, i == 3)) {
        return 0;
      }
    } else if (!i10_is_false(f)) {
      return 0;
    }
    if (debug) {
      fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=VALID\n", step->name,
              !i && !quantified ? "file" : rules[i]);
    }
  }
  if (debug) {
    fputs("PCDBG typed scalar implication verified: 6 records\n", stderr);
  }
  return 1;
}
