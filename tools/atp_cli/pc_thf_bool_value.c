typedef struct {
  PcThfBindingProfile profile;
  u32                 scalar_apply;
  u32                 partial_apply;
  u32                 boolean_apply;
  u32                 truth[2];
  u32                 abbreviation;
} PcThfBoolValue;

static int pc_thf_scalar_function(const ThTy *type) {
  return type->fun && type->dom == g_th_i && type->cod == g_th_i;
}

static int pc_thf_bool_value_function(const ThTy *type) {
  return type->fun && type->dom == g_th_i &&
         pc_thf_direct_predicate(type->cod, g_th_o);
}

static int pc_thf_bool_value_term(const PcThfBoolValue *ctx, const ThTm *typed, Term erased,
                                  const PcThfBinder *scope, int count, int depth) {
  if (depth == PC_THF_BIND_DEPTH || typed->ty != g_th_i) {
    return 0;
  }
  if (typed->k != THK_APP) {
    return pc_thf_match_term(&ctx->profile, typed, erased, scope, count, depth);
  }
  return typed->a->k == THK_CONST && pc_thf_scalar_function(typed->a->ty) &&
         pc_thf_shape(erased, ctx->scalar_apply, 2u) &&
         pc_thf_shape(term_ctr_at(erased, 0u), pc_lookup(typed->a->c->name), 0u) &&
         pc_thf_bool_value_term(ctx, typed->b, term_ctr_at(erased, 1u), scope, count, depth + 1);
}

static int pc_thf_bool_value_branch(const PcThfBoolValue *ctx, const ThTm *typed, Term erased,
                                    u32 truth, const PcThfBinder *scope, int count) {
  const ThTm *partial = typed->a;
  if (!pc_thf_shape(erased, ctx->boolean_apply, 2u) ||
      !pc_thf_shape(term_ctr_at(erased, 1u), truth, 0u)) {
    return 0;
  }
  Term argument = term_ctr_at(erased, 0u);
  return pc_thf_shape(argument, ctx->partial_apply, 2u) &&
         pc_thf_shape(term_ctr_at(argument, 0u), pc_lookup(partial->a->c->name), 0u) &&
         pc_thf_bool_value_term(ctx, partial->b, term_ctr_at(argument, 1u), scope, count, 0);
}

// A Boolean-valued application is checked in its true and false arms.
// Its scalar argument and every curried application endpoint stay fixed.
static int pc_thf_bool_value_source(const PcThfBoolValue *ctx, const ThTm *typed, Term erased,
                                    int conjecture) {
  PcThfBinder scope[PC_THF_BIND_DEPTH];
  if (conjecture) {
    if (typed->k != THK_EX || typed->v->ty != g_th_i ||
        !pc_thf_shape(erased, PC_LAB_EX, 2u) || term_tag(term_ctr_at(erased, 0u)) != TAG_FVR) {
      return 0;
    }
    scope[0] = (PcThfBinder){.typed = typed->v, .erased = term_ext(term_ctr_at(erased, 0u))};
    typed = typed->a;
    erased = term_ctr_at(erased, 1u);
  }
  if (typed->k != THK_APP || typed->a->k != THK_APP || typed->a->a->k != THK_CONST ||
      !pc_thf_bool_value_function(typed->a->a->ty) ||
      !pc_thf_first_order_tree(typed->b, 0) || !pc_thf_shape(erased, PC_LAB_OR, 2u)) {
    return 0;
  }
  for (int j = 0; j < 2; j++) {
    Term arm = term_ctr_at(erased, (u32)j);
    if (!pc_thf_shape(arm, PC_LAB_AND, 2u)) {
      return 0;
    }
    Term guard = term_ctr_at(arm, 0u);
    if (j != 0) {
      if (!pc_thf_shape(guard, PC_LAB_NOT, 1u)) {
        return 0;
      }
      guard = term_ctr_at(guard, 0u);
    }
    int matched = conjecture ? pc_thf_match_formula(&ctx->profile, typed->b, guard,
                                                    scope, 1, 0, 0) :
                               pc_thf_shape(guard, ctx->abbreviation, 0u);
    if (!matched || !pc_thf_bool_value_branch(ctx, typed, term_ctr_at(arm, 1u),
                                             ctx->truth[j], scope, conjecture)) {
      return 0;
    }
  }
  return 1;
}

static int pc_thf_bool_value_signature(const ThOriginalIndex *index,
                                        PcThfAvatarSymbol *symbols, int *count) {
  for (int i = 0; i < index->count; i++) {
    const ThConst *symbol = index->records[i].constant;
    if (symbol == NULL) {
      continue;
    }
    u32 label = pc_lookup(symbol->name);
    if (label == PC_NOT_FOUND) {
      continue;
    }
    if (pc_curry_reserved(symbol->name)) {
      return 0;
    }
    const ThTy *type = symbol->ty;
    u32 arity = 0u;
    if (pc_thf_scalar_function(type) || pc_thf_bool_value_function(type)) {
      symbols[(*count)++] = (PcThfAvatarSymbol){label, 0u, 0};
      continue;
    }
    while (type->fun && type->dom == g_th_i && arity < PC_THF_BIND_ARITY) {
      type = type->cod;
      arity++;
    }
    if (type != g_th_o && (type != g_th_i || arity != 0u)) {
      return 0;
    }
    symbols[(*count)++] = (PcThfAvatarSymbol){label, arity, type == g_th_o};
  }
  return 1;
}

static int pc_thf_bool_value_preflight(const ThOriginalIndex *index) {
  if (pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped) {
    return 0;
  }
  const char *names[] = {"app_i_i", "app_i_o_o", "app_o_o", "tt", "ff"};
  u32 labels[5];
  for (int i = 0; i < 5; i++) {
    labels[i] = pc_lookup(names[i]);
    if (labels[i] == PC_NOT_FOUND || i10_ss_has(&g_th_names, names[i])) {
      return 0;
    }
  }
  const ThOriginal *source[2] = {0};
  int leaves[2] = {-1, -1}, owner = -1;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->rule != R_INPUT || step->exact_avatar_definition) {
      continue;
    }
    if (step->src_file[0] != '\0') {
      const ThOriginal *original = pc_thf_lambda_source(index, step);
      int goal = step->role == PC_ROLE_CONJ;
      if (original == NULL || original->formula == NULL || leaves[goal] >= 0 ||
          strcmp(original->role, goal ? "conjecture" : "axiom")) {
        return 0;
      }
      source[goal] = original;
      leaves[goal] = i;
    } else {
      if (owner >= 0 || !step->exact_fof_definition || !step->erased_record || step->open_fof ||
          step->role != PC_ROLE_AXIOM || step->n_new_syms != 1 || step->new_syms[0] == NULL) {
        return 0;
      }
      owner = i;
    }
  }
  if (source[0] == NULL || source[1] == NULL || owner < 0 || source[0]->formula->k != THK_APP) {
    return 0;
  }
  const PcStep *definition = &pc_steps[owner];
  const char *name = definition->new_syms[0];
  u32 abbreviation = pc_lookup(name);
  if (abbreviation == PC_NOT_FOUND || i10_ss_has(&g_th_names, name) ||
      !te_word(name, 0) || pc_curry_reserved(name)) {
    return 0;
  }
  for (int i = 0; i < 5; i++) {
    if (abbreviation == labels[i]) {
      return 0;
    }
  }
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int j = 0; j < step->n_new_syms; j++) {
      if (step->new_syms[j] == NULL) {
        return 0;
      }
      u32 label = pc_lookup(step->new_syms[j]);
      if (label == abbreviation && i != owner) {
        return 0;
      }
      for (int k = 0; k < 5; k++) {
        if (label == labels[k]) {
          return 0;
        }
      }
    }
  }
  PcThfBoolValue ctx = {
    .profile = {.tag_lab = PC_NOT_FOUND, .app_lab = PC_NOT_FOUND, .first_order = 1,
                .equality_free = 1},
    .scalar_apply = labels[0], .partial_apply = labels[1], .boolean_apply = labels[2],
    .truth = {labels[3], labels[4]}, .abbreviation = abbreviation,
  };
  Term formula = definition->formula;
  const ThTm *guard = source[0]->formula->b;
  PcThfBinder scope[PC_THF_BIND_DEPTH];
  if (!pc_thf_shape(formula, PC_LAB_IFF, 2u) ||
      !pc_thf_shape(term_ctr_at(formula, 0u), abbreviation, 0u) ||
      pc_max_var(term_ctr_at(formula, 1u)) || !pc_thf_first_order_tree(guard, 0) ||
      !pc_thf_match_formula(&ctx.profile, guard, term_ctr_at(formula, 1u), scope, 0, 0, 0)) {
    pc_thf_trace("PCDBG THF Boolean value abbreviation refused: %s\n", definition->name);
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    const PcStep *step = &pc_steps[leaves[i]];
    if (!pc_thf_bool_value_source(&ctx, source[i]->formula, step->formula, i)) {
      pc_thf_trace("PCDBG THF Boolean value source refused: %s\n", step->name);
      return 0;
    }
  }
  PcThfAvatarSymbol symbols[TH_ORIGINAL_DIRECT_RECORDS + 6] = {
    {labels[0], 2u, 0}, {labels[1], 2u, 0}, {labels[2], 2u, 1},
    {labels[3], 0u, 0}, {labels[4], 0u, 0}, {abbreviation, 0u, 1},
  };
  int count = 6;
  if (!pc_thf_bool_value_signature(index, symbols, &count) || count > PC_AVATAR_SYMBOLS) {
    return 0;
  }
  PcThfAvatarScope *avatar = &pc_thf_avatar_scope;
  memcpy(avatar->symbols, symbols, (size_t)count * sizeof *symbols);
  avatar->count = count;
  avatar->first_order = 1;
  avatar->included_source = 1;
  for (int i = 0; i < 2; i++) {
    avatar->originals[leaves[i]] = 1u;
    avatar->authenticated[leaves[i]] = 1u;
  }
  avatar->authenticated[owner] = 1u;
  pc_thf_trace("PCDBG THF Boolean value sources authenticated: 2 originals and a ground abbreviation\n");
  return 1;
}
