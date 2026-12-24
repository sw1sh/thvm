// Instantiate rank-one TH1 schemata before the simply typed encoding.
// A use of a polymorphic constant requests matching instances of axioms.
// Only the conclusions of universal type instantiations enter the solver.

enum { TH1_ROUNDS = 4, TH1_PER_AXIOM = 48, TH1_AXIOM_LIMIT = 4096 };

typedef struct {
  ThTy **args;
  ThConst *symbol;
} ThMonoUse;

typedef struct {
  ThRec *input;
  ThTm *body;
  int arity;
  I10Vec triggers;
  I10StrSet seen;
  int instances;
} ThMonoAxiom;

typedef struct ThMonoBinder {
  const ThVar *old;
  ThVar *new;
  const struct ThMonoBinder *next;
} ThMonoBinder;

static int th_type_match(ThTy *pattern, ThTy *ground, ThTy **args) {
  if (!pattern->open) {
    return pattern == ground;
  }
  if (pattern->param != 0) {
    ThTy **slot = &args[pattern->param - 1];
    if (*slot == NULL) {
      *slot = ground;
    }
    return *slot == ground;
  }
  if (pattern->fun) {
    return ground->fun && th_type_match(pattern->dom, ground->dom, args) &&
           th_type_match(pattern->cod, ground->cod, args);
  }
  if (pattern->ctor != ground->ctor) {
    return 0;
  }
  for (int i = 0; i < pattern->ctor->arity; i++) {
    if (!th_type_match(pattern->args[i], ground->args[i], args)) {
      return 0;
    }
  }
  return 1;
}

static ThConst *th_mono_symbol(const ThTm *t, ThTy *const *args) {
  ThConst *scheme = t->c;
  if (scheme->description_domain != NULL) {
    return th_description_const(th_type_subst(scheme->description_domain, args), scheme->definite);
  }
  int arity = scheme->type_arity;
  if (arity == 0) {
    return scheme;
  }
  ThTy *types[TH1_MAX_TYPE_ARITY];
  for (int i = 0; i < arity; i++) {
    types[i] = th_type_subst(t->type_args[i], args);
  }
  size_t size = (size_t)arity * sizeof(ThTy *);
  for (int i = 0; i < scheme->instances.n; i++) {
    ThMonoUse *use = scheme->instances.v[i];
    if (memcmp(types, use->args, size) == 0) {
      return use->symbol;
    }
  }
  ThConst *c = i10_alloc(sizeof(ThConst));
  c->name = th_fresh(i10_fmt("th1_symbol_%d_%d", scheme->id, scheme->instances.n));
  c->id = g_th_consts.n;
  c->ty = th_type_subst(scheme->ty, types);
  c->minar = -1;
  i10_push(&g_th_consts, c);
  ThMonoUse *use = i10_alloc(sizeof(ThMonoUse));
  use->args = i10_alloc(size);
  memcpy(use->args, types, size);
  use->symbol = c;
  i10_push(&scheme->instances, use);
  return c;
}

static ThTm *th_mono_term(const ThTm *t, ThTy *const *args, const ThMonoBinder *binders) {
  th_count();
  switch (t->k) {
    case THK_CONST:
      return th_const_tm(th_mono_symbol(t, args));
    case THK_VAR:
      for (const ThMonoBinder *b = binders; b != NULL; b = b->next) {
        if (b->old == t->v) {
          return th_var_tm(b->new);
        }
      }
      i10_fail(I10_RC_INPUT, "unbound variable in a TH1 instance");
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      ThVar *v = th_var_new(t->v->name, th_type_subst(t->v->ty, args));
      ThMonoBinder binder = {t->v, v, binders};
      return th_bind(t->k, v, th_mono_term(t->a, args, &binder));
    }
    default: {
      ThTm *n = th_tm(t->k, th_type_subst(t->ty, args));
      n->op = t->op;
      if (t->a != NULL) {
        n->a = th_mono_term(t->a, args, binders);
      }
      if (t->b != NULL) {
        n->b = th_mono_term(t->b, args, binders);
      }
      return n;
    }
  }
}

static void th_mono_triggers(const ThTm *t, I10Vec *triggers) {
  if (t->k == THK_TYPE_ALL || t->k == THK_TYPE_LAM) {
    i10_fail(I10_RC_INPUT, "type quantifiers must form an outer prefix");
  }
  if (th_bare_scheme(t)) {
    i10_fail(I10_RC_INPUT, "expected '@' before a type argument");
  }
  if (t->type_args != NULL) {
    i10_push(triggers, (void *)t);
  }
  if (t->a != NULL) {
    th_mono_triggers(t->a, triggers);
  }
  if (t->b != NULL) {
    th_mono_triggers(t->b, triggers);
  }
}

static void th_mono_instance(ThMonoAxiom *ax, ThTy *const *args, int *total) {
  if (ax->instances >= TH1_PER_AXIOM || *total >= TH1_AXIOM_LIMIT) {
    return;
  }
  char key[12 * TH1_MAX_TYPE_ARITY + 1];
  int len = 0;
  for (int i = 0; i < ax->arity; i++) {
    len += snprintf(key + len, sizeof key - (size_t)len, ":%d", args[i]->id);
  }
  if (i10_ss_has(&ax->seen, key)) {
    return;
  }
  i10_ss_add(&ax->seen, i10_strn(key, (size_t)len));
  ThRec *r = i10_alloc(sizeof(ThRec));
  *r = *ax->input;
  r->origin = r->tag;
  r->tag = th_fresh(i10_fmt("th1_instance_%d", *total));
  r->f = th_mono_term(ax->body, args, NULL);
  i10_push(&g_th_recs, r);
  ax->instances++;
  (*total)++;
}

static int th_mono_match_use(const ThTm *trigger, const ThMonoUse *use, ThTy **args) {
  for (int i = 0; i < trigger->c->type_arity; i++) {
    if (!th_type_match(trigger->type_args[i], use->args[i], args)) {
      return 0;
    }
  }
  return 1;
}

static void th_mono_fill(ThMonoAxiom *ax, ThTy **seed, int types, int *total) {
  ThTy *args[TH1_MAX_TYPE_ARITY];
  for (int j = 0; j < types && ax->instances < TH1_PER_AXIOM && *total < TH1_AXIOM_LIMIT; j++) {
    ThTy *ty = g_th_tys.v[j];
    if (ty->open) {
      continue;
    }
    for (int k = 0; k < ax->arity; k++) {
      args[k] = seed[k] == NULL ? ty : seed[k];
    }
    th_mono_instance(ax, args, total);
  }
}

static void th_mono_demand(ThMonoAxiom *ax, int types, int fill, int *total) {
  for (int i = 0; i < ax->triggers.n && ax->instances < TH1_PER_AXIOM && *total < TH1_AXIOM_LIMIT; i++) {
    const ThTm *trigger = ax->triggers.v[i];
    I10Vec uses = trigger->c->instances;
    for (int j = 0; j < uses.n && ax->instances < TH1_PER_AXIOM && *total < TH1_AXIOM_LIMIT; j++) {
      if ((j & 255) == 0 && cli_fe_late()) {
        i10_fail(I10_RC_INPUT, "TH1 instantiation reached the wall");
      }
      ThTy *args[TH1_MAX_TYPE_ARITY] = {0};
      if (!th_mono_match_use(trigger, uses.v[j], args)) {
        continue;
      }
      int full = 1;
      for (int k = 0; k < ax->arity; k++) {
        full &= args[k] != NULL;
      }
      if (full) {
        th_mono_instance(ax, args, total);
      } else if (fill) {
        th_mono_fill(ax, args, types, total);
      }
    }
  }
}

static void th_monomorphize(void) {
  I10Vec input = g_th_recs;
  I10Vec axiom = {0};
  g_th_recs = (I10Vec){0};
  for (int i = 0; i < input.n; i++) {
    ThRec *r = input.v[i];
    ThMonoAxiom *ax = i10_alloc(sizeof(ThMonoAxiom));
    ax->input = r;
    ax->body = r->f;
    while (ax->body->k == THK_TYPE_ALL) {
      ax->arity++;
      ax->body = ax->body->a;
    }
    th_mono_triggers(ax->body, &ax->triggers);
    if (ax->arity == 0 || r->conj) {
      ThTy *args[TH1_MAX_TYPE_ARITY] = {0};
      for (int j = 0; j < ax->arity; j++) {
        args[j] = th_ty_base(th_fresh(i10_fmt("th1_general_%d_%d", i, j)));
      }
      r->f = th_mono_term(ax->body, args, NULL);
      i10_push(&g_th_recs, r);
    } else {
      i10_push(&axiom, ax);
    }
  }

  int total = 0;
  if (g_th_recs.n == 0) {
    ThTy *args[TH1_MAX_TYPE_ARITY];
    for (int i = 0; i < TH1_MAX_TYPE_ARITY; i++) {
      args[i] = g_th_i;
    }
    for (int i = 0; i < axiom.n && total < TH1_AXIOM_LIMIT; i++) {
      th_mono_instance(axiom.v[i], args, &total);
    }
  }
  for (int round = 0; round < TH1_ROUNDS && total < TH1_AXIOM_LIMIT; round++) {
    int before = total;
    int types = g_th_tys.n;
    for (int i = 0; i < axiom.n; i++) {
      th_mono_demand(axiom.v[i], types, 0, &total);
    }
    for (int i = 0; i < axiom.n; i++) {
      ThMonoAxiom *ax = axiom.v[i];
      if (ax->triggers.n == 0) {
        ThTy *empty[TH1_MAX_TYPE_ARITY] = {0};
        th_mono_fill(ax, empty, types, &total);
      } else if (ax->instances == 0) {
        th_mono_demand(ax, types, 1, &total);
      }
    }
    if (total == before) {
      break;
    }
  }
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *ty = g_th_tys.v[i];
    if (ty->ctor != NULL && !ty->open) {
      ty->name = th_fresh(i10_fmt("th1_sort_%d", ty->id));
    }
  }
}
