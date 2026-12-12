typedef struct {
  PcThfAvatarSymbol symbols[PC_AVATAR_SYMBOLS];
  int               count;
  u32               truth[2];
} PcThfRankOne;

static int pc_thf_rankone_symbol(PcThfRankOne *ctx, u32 label, u32 arity, int predicate) {
  for (int i = 0; i < ctx->count; i++) {
    const PcThfAvatarSymbol *symbol = &ctx->symbols[i];
    if (symbol->label == label) {
      return symbol->arity == arity && symbol->predicate == predicate;
    }
  }
  if (label == PC_NOT_FOUND || ctx->count == PC_AVATAR_SYMBOLS) {
    return 0;
  }
  ctx->symbols[ctx->count++] = (PcThfAvatarSymbol){label, arity, predicate};
  return 1;
}

static int pc_thf_rankone_term(PcThfRankOne *ctx, const ThTm *typed, Term erased,
                               const PcThfBinder *scope, int count, int depth,
                               const ThTm *boolean, u32 truth, int formula) {
  if (depth >= PC_THF_BIND_DEPTH || typed->ty->open) {
    return 0;
  }
  if ((typed->ty == g_th_o) != formula) {
    return !formula && typed == boolean && pc_thf_shape(erased, truth, 0u) &&
           pc_thf_rankone_symbol(ctx, truth, 0u, 0);
  }
  const ThTm *head = typed;
  const ThTm *apps[PC_THF_BIND_ARITY];
  int argc = 0;
  while (head->k == THK_APP) {
    if (argc == PC_THF_BIND_ARITY) {
      return 0;
    }
    apps[argc++] = head;
    head = head->a;
  }
  int direct = 0;
  if (head->k == THK_CONST) {
    direct = head->c->minar;
    if (head->c->type_arity || direct < 0 || direct > argc) {
      return 0;
    }
  } else if (head->k != THK_VAR) {
    return 0;
  }
  for (int j = 0; j < argc - direct; j++) {
    const ThTm *app = apps[j];
    u32 label = pc_lookup(th_app_name(app->a->ty));
    if (!pc_thf_shape(erased, label, 2u) ||
        !pc_thf_rankone_symbol(ctx, label, 2u, app->ty == g_th_o) ||
        !pc_thf_rankone_term(ctx, app->b, term_ctr_at(erased, 1u), scope, count,
                            depth + 1, boolean, truth, 0)) {
      return 0;
    }
    erased = term_ctr_at(erased, 0u);
  }
  if (head->k == THK_VAR) {
    return pc_thf_bound_var(erased, pc_thf_binder(scope, count, head->v));
  }
  u32 label = pc_lookup(head->c->name);
  const ThTy *result = direct ? apps[argc - direct]->ty : head->ty;
  if (!pc_thf_shape(erased, label, (u32)direct) ||
      !pc_thf_rankone_symbol(ctx, label, (u32)direct, result == g_th_o)) {
    return 0;
  }
  for (int j = 0; j < direct; j++) {
    if (!pc_thf_rankone_term(ctx, apps[argc - j - 1]->b, term_ctr_at(erased, (u32)j),
                            scope, count, depth + 1, boolean, truth, 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_thf_rankone_boolean(const ThTm *t, const ThTm **boolean, int depth) {
  if (depth >= PC_THF_BIND_DEPTH) {
    return 0;
  }
  if (t->k != THK_APP) {
    return t->k == THK_VAR || t->k == THK_CONST;
  }
  if (t->b->ty != g_th_o) {
    return pc_thf_rankone_boolean(t->a, boolean, depth + 1) &&
           pc_thf_rankone_boolean(t->b, boolean, depth + 1);
  }
  if (*boolean != NULL) {
    return 0;
  }
  *boolean = t->b;
  return pc_thf_rankone_boolean(t->a, boolean, depth + 1);
}

static int pc_thf_rankone_formula(PcThfRankOne *ctx, const ThTm *typed, Term erased,
                                  PcThfBinder *scope, int count, int depth);

static int pc_thf_rankone_equation(PcThfRankOne *ctx, const ThTm *typed, Term erased,
                                   PcThfBinder *scope, int count, int depth,
                                   const ThTm *boolean, u32 truth) {
  return pc_thf_shape(erased, PC_LAB_EQ, 2u) &&
         pc_thf_rankone_term(ctx, typed->a, term_ctr_at(erased, 0u), scope, count,
                             depth + 1, boolean, truth, 0) &&
         pc_thf_rankone_term(ctx, typed->b, term_ctr_at(erased, 1u), scope, count,
                             depth + 1, boolean, truth, 0);
}

static int pc_thf_rankone_equality(PcThfRankOne *ctx, const ThTm *typed, Term erased,
                                   PcThfBinder *scope, int count, int depth) {
  const ThTm *boolean = NULL;
  const ThTy *sort = typed->a->ty;
  if (sort == g_th_o || sort->fun || sort->open || typed->a->k == THK_VAR || typed->b->k == THK_VAR ||
      !pc_thf_rankone_boolean(typed->a, &boolean, depth + 1) ||
      !pc_thf_rankone_boolean(typed->b, &boolean, depth + 1)) {
    return 0;
  }
  if (boolean == NULL) {
    return pc_thf_rankone_equation(ctx, typed, erased, scope, count, depth, NULL, 0u);
  }
  if (!pc_thf_shape(erased, PC_LAB_OR, 2u)) {
    return 0;
  }
  for (int j = 0; j < 2; j++) {
    Term arm = term_ctr_at(erased, (u32)j);
    if (!pc_thf_shape(arm, PC_LAB_AND, 2u)) {
      return 0;
    }
    Term condition = term_ctr_at(arm, 0u);
    if (j != 0) {
      if (!pc_thf_shape(condition, PC_LAB_NOT, 1u)) {
        return 0;
      }
      condition = term_ctr_at(condition, 0u);
    }
    if (!pc_thf_rankone_formula(ctx, boolean, condition, scope, count, depth + 1) ||
        !pc_thf_rankone_equation(ctx, typed, term_ctr_at(arm, 1u), scope, count,
                                 depth + 1, boolean, ctx->truth[j])) {
      return 0;
    }
  }
  return 1;
}

static int pc_thf_rankone_formula(PcThfRankOne *ctx, const ThTm *typed, Term erased,
                                  PcThfBinder *scope, int count, int depth) {
  if (depth >= PC_THF_BIND_DEPTH || typed->ty != g_th_o) {
    return 0;
  }
  switch (typed->k) {
    case THK_TRUE:
      return pc_thf_shape(erased, PC_LAB_TRUE, 0u);
    case THK_FALSE:
      return pc_thf_shape(erased, PC_LAB_FALSE, 0u);
    case THK_NOT:
      return pc_thf_shape(erased, PC_LAB_NOT, 1u) &&
             pc_thf_rankone_formula(ctx, typed->a, term_ctr_at(erased, 0u), scope, count, depth + 1);
    case THK_EQ:
      return pc_thf_rankone_equality(ctx, typed, erased, scope, count, depth);
    case THK_BIN: {
      u32 label;
      switch (typed->op) {
        case THC_AND: label = PC_LAB_AND; break;
        case THC_OR: label = PC_LAB_OR; break;
        case THC_IMP: label = PC_LAB_IMP; break;
        case THC_IFF: label = PC_LAB_IFF; break;
        default: return 0;
      }
      return pc_thf_shape(erased, label, 2u) &&
             pc_thf_rankone_formula(ctx, typed->a, term_ctr_at(erased, 0u), scope, count, depth + 1) &&
             pc_thf_rankone_formula(ctx, typed->b, term_ctr_at(erased, 1u), scope, count, depth + 1);
    }
    case THK_ALL:
    case THK_EX: {
      if (typed->v->ty->open || typed->v->ty == g_th_o ||
          !pc_thf_shape(erased, typed->k == THK_ALL ? PC_LAB_ALL : PC_LAB_EX, 2u)) {
        return 0;
      }
      Term var = term_ctr_at(erased, 0u);
      if (term_tag(var) != TAG_FVR) {
        return 0;
      }
      for (int j = 0; j < count; j++) {
        if (scope[j].erased == term_ext(var)) {
          return 0;
        }
      }
      scope[count] = (PcThfBinder){.typed = typed->v, .erased = term_ext(var)};
      return pc_thf_rankone_formula(ctx, typed->a, term_ctr_at(erased, 1u), scope, count + 1, depth + 1);
    }
    case THK_APP:
    case THK_CONST:
      return pc_thf_rankone_term(ctx, typed, erased, scope, count, depth, NULL, 0u, 1);
    default:
      return 0;
  }
}

static int pc_thf_rankone_nodes(const ThTm *term, int *remaining, int depth) {
  if (term == NULL) {
    return 1;
  }
  if (depth >= PC_THF_BIND_DEPTH || (*remaining)-- <= 0) {
    return 0;
  }
  return pc_thf_rankone_nodes(term->a, remaining, depth + 1) &&
         pc_thf_rankone_nodes(term->b, remaining, depth + 1);
}

static int pc_thf_rankone_input_bound(void) {
  int remaining = 32768;
  for (int i = 0; i < g_th_recs.n; i++) {
    const ThRec *record = g_th_recs.v[i];
    if (!pc_thf_rankone_nodes(record->f, &remaining, 0)) {
      return 0;
    }
  }
  return 1;
}

// Each additional source is one concrete substitution in its original
// universally typed schema. Unfolding uses only original typed equations.
static void pc_thf_rankone_prepare(void) {
  g_th_node_limit = 1000000L;
  th_monomorphize();
  th_unfold(1);
  int previous_skolem = g_th_nskolem;
  g_th_nskolem = 0;
  for (int i = 0; i < g_th_recs.n; i++) {
    ThRec *record = g_th_recs.v[i];
    if (record->drop) {
      continue;
    }
    record->f = th_lift(th_ext(th_norm(record->f), 0));
    if (record->conj) {
      record->f = th_conj_skolem(record, record->f);
    }
    th_arity(record->f);
  }
  for (int i = 0; i < g_th_defs.n; i++) {
    const ThDef *lambda = g_th_defs.v[i];
    th_arity(lambda->f);
  }
  g_th_nskolem = previous_skolem;
}

static int pc_thf_rankone_leaf(PcThfRankOne *ctx, const PcStep *step) {
  const char *name = step->erased_long_name != NULL ? step->erased_long_name : step->src_name;
  int instance = pc_thf_type_instance(step);
  const char *role = step->role == PC_ROLE_CONJ ? "conjecture" :
                     step->erased_hypothesis ? "hypothesis" : "axiom";
  for (int i = 0; i < g_th_recs.n; i++) {
    const ThRec *record = g_th_recs.v[i];
    const char *original = record->origin != NULL ? record->origin : record->tag;
    if (record->drop || strcmp(record->role, role) || strcmp(original, name) ||
        (record->origin != NULL) != instance) {
      continue;
    }
    int count = ctx->count;
    PcThfBinder scope[PC_THF_BIND_DEPTH];
    if (pc_thf_rankone_formula(ctx, record->f, step->formula, scope, 0, 0)) {
      return 1;
    }
    ctx->count = count;
  }
  return 0;
}

static int pc_thf_rankone_erasure(void) {
  if (!pc_thf_rankone_input_bound()) {
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->n_new_syms || (step->rule == R_INPUT && step->src_file[0] == '\0')) {
      return 0;
    }
  }
  pc_thf_rankone_prepare();
  PcThfRankOne ctx = {0};
  const char *name[] = {"tt", "ff"};
  for (int j = 0; j < 2; j++) {
    ctx.truth[j] = i10_ss_has(&g_th_names, name[j]) ? PC_NOT_FOUND : pc_lookup(name[j]);
  }
  u8 originals[PC_THF_HELPER_STEPS] = {0};
  int matched = 0, instances = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->rule != R_INPUT) {
      continue;
    }
    if (!pc_thf_rankone_leaf(&ctx, step)) {
      pc_thf_trace("PCDBG TH1 erased source refused: %s\n", step->name);
      return 0;
    }
    originals[i] = 1u;
    matched++;
    instances += pc_thf_type_instance(step);
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  memcpy(scope->symbols, ctx.symbols, (size_t)ctx.count * sizeof *ctx.symbols);
  memcpy(scope->originals, originals, (size_t)pc_nstep);
  memcpy(scope->authenticated, originals, (size_t)pc_nstep);
  scope->count = ctx.count;
  scope->first_order = 1;
  scope->included_source = 1;
  for (int i = 0; i < pc_nstep; i++) {
    if (originals[i]) {
      pc_steps[i].erased_record = 1u;
    }
  }
  pc_thf_trace("PCDBG TH1 erased sources authenticated: %d originals, %d concrete instance%s\n",
               matched, instances, instances == 1 ? "" : "s");
  return 1;
}
