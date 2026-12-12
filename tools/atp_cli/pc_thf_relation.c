typedef struct {
  PcThfBindingProfile profile;
  const ThDef        *lambda[2];
  u32                 value[2];
  u32                 relation;
} PcThfRelation;

// The equality relation is the typed predicate-value equality, applied
// through the two projections for the original curried relation type.
static int pc_thf_relation_equality(const PcThfRelation *ctx, Term formula) {
  const PcThfBindingProfile *profile = &ctx->profile;
  Term x, y;
  Term iff = pc_thf_comprehension_matrix(formula, &x, &y);
  if (!iff) {
    return 0;
  }
  Term application = term_ctr_at(iff, 0u);
  Term equality = term_ctr_at(iff, 1u);
  if (!pc_thf_shape(application, profile->relation_apply[1], 2u) ||
      !pc_thf_is_var(term_ctr_at(application, 1u), y) ||
      !pc_thf_shape(equality, PC_LAB_EQ, 2u)) {
    return 0;
  }
  Term partial = term_ctr_at(application, 0u);
  return pc_thf_shape(partial, profile->relation_apply[0], 2u) &&
         pc_thf_shape(term_ctr_at(partial, 0u), ctx->relation, 0u) &&
         pc_thf_is_var(term_ctr_at(partial, 1u), x) &&
         pc_thf_helper_endpoint(term_ctr_at(equality, 0u), profile->predicate_tag, x) &&
         pc_thf_helper_endpoint(term_ctr_at(equality, 1u), profile->predicate_tag, y);
}

static u32 pc_thf_relation_helper(const PcThfRelation *ctx, const PcStep *step) {
  if (!step->exact_fof_definition || !step->erased_record || step->open_fof ||
      step->role != PC_ROLE_AXIOM || step->n_new_syms != 1 || step->new_syms[0] == NULL) {
    return 0u;
  }
  u32 label = pc_lookup(step->new_syms[0]);
  for (int j = 0; j < 2; j++) {
    if (label == ctx->value[j]) {
      PcThfBinder scope[PC_THF_BIND_DEPTH];
      return pc_thf_match_formula(&ctx->profile, ctx->lambda[j]->f, step->formula,
                                  scope, 0, 0, 0) ? 1u << j : 0u;
    }
  }
  if (label == ctx->relation) {
    return pc_thf_relation_equality(ctx, step->formula) ? 4u : 0u;
  }
  Term left, right;
  if (label != ctx->profile.predicate_tag || !pc_plain_eq(step->formula, &left, &right) ||
      !pc_thf_shape(left, label, 1u) || !term_eq_struct(term_ctr_at(left, 0u), right)) {
    return 0u;
  }
  for (int j = 0; j < 2; j++) {
    if (pc_thf_shape(right, ctx->value[j], 0u)) {
      return 8u << j;
    }
  }
  return 0u;
}

static int pc_thf_relation_records(const ThOriginalIndex *index, const ThOriginal *source,
                                   const PcThfRelation *ctx, const PcThfAvatarSymbol *reserved,
                                   int reserved_count, u8 *originals, u8 *authenticated) {
  int original_count = 0;
  u32 helpers = 0u;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int j = 0; j < step->n_new_syms; j++) {
      if (step->new_syms[j] == NULL) {
        return 0;
      }
      u32 label = pc_lookup(step->new_syms[j]);
      for (int k = 0; k < reserved_count; k++) {
        if (label == reserved[k].label &&
            (step->rule != R_INPUT || !step->exact_fof_definition)) {
          return 0;
        }
      }
    }
    if (step->rule != R_INPUT || step->exact_avatar_definition) {
      continue;
    }
    if (step->src_file[0] != '\0') {
      const ThOriginal *original = pc_thf_lambda_source(index, step);
      if (original == NULL || original->tag != source->tag || step->role != PC_ROLE_CONJ ||
          !pc_thf_bind_leaf(&ctx->profile, source, step->formula, 1)) {
        pc_thf_trace("PCDBG THF relation original binding refused: %s\n", step->name);
        return 0;
      }
      originals[i] = 1u;
      original_count++;
    } else {
      u32 helper = pc_thf_relation_helper(ctx, step);
      if (!helper || (helpers & helper)) {
        pc_thf_trace("PCDBG THF relation helper refused: %s\n", step->name);
        return 0;
      }
      helpers |= helper;
    }
    authenticated[i] = 1u;
  }
  return original_count == 1 && helpers == 31u;
}

// Keep the source order of independent lambdas while using the typed
// lifter for each definition.
static ThTm *pc_thf_relation_lift(ThTm *term) {
  if (term->k == THK_LAM) {
    return th_lift(term);
  }
  if (term->a == NULL) {
    return term;
  }
  ThTm *a = pc_thf_relation_lift(term->a);
  ThTm *b = term->b != NULL ? pc_thf_relation_lift(term->b) : NULL;
  return th_copy(term, a, b);
}

static int pc_thf_prepare_relation(const ThOriginalIndex *index, const ThOriginal *original) {
  int lambdas = 0, remaining = PC_THF_EXPAND_NODES;
  if (pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped ||
      !pc_thf_lambda_scan(original->formula, 0, &remaining, &lambdas) || lambdas != 2) {
    return 0;
  }
  const char *names[] = {"app_i_o", "tag_fn_i_o", "app_fi_ox_fi_ox_o", "app_fi_ox_o",
                         "eqr_fi_ox_fi_ox_o"};
  u32 labels[5];
  for (int i = 0; i < 5; i++) {
    labels[i] = pc_lookup(names[i]);
    if (labels[i] == PC_NOT_FOUND || i10_ss_has(&g_th_names, names[i])) {
      return 0;
    }
  }
  PcThfRelation ctx = {
    .profile = {.tag_lab = PC_NOT_FOUND, .app_lab = labels[0], .lifted = 1, .equality_free = 1,
                .app_domain = g_th_i, .predicate_tag = labels[1],
                .relation_type = original->formula->v->ty, .relation_apply = {labels[2], labels[3]}},
    .relation = labels[4],
  };
  if (!pc_thf_source_signature(index, &ctx.profile)) {
    return 0;
  }
  ThOriginal source = *original;
  source.formula = pc_thf_relation_lift(original->formula);
  if (g_th_defs.n != 2) {
    return 0;
  }
  th_arity(source.formula);
  for (int j = 0; j < 2; j++) {
    const ThDef *lambda = g_th_defs.v[j];
    ctx.lambda[j] = lambda;
    ctx.value[j] = pc_lookup(lambda->c->name);
    if (!pc_thf_direct_predicate(lambda->ty, g_th_i) || lambda->fv.n || lambda->xs.n != 1 ||
        lambda->c->minar != 0 || ctx.value[j] == PC_NOT_FOUND) {
      return 0;
    }
    th_arity(lambda->f);
  }
  PcThfAvatarSymbol reserved[] = {
    {labels[0], 2u, 1}, {labels[1], 1u, 0}, {labels[2], 2u, 0}, {labels[3], 2u, 1},
    {labels[4], 0u, 0}, {ctx.value[0], 0u, 0}, {ctx.value[1], 0u, 0},
  };
  const int count = (int)(sizeof reserved / sizeof reserved[0]);
  u8 originals[PC_THF_HELPER_STEPS] = {0};
  u8 authenticated[PC_THF_HELPER_STEPS] = {0};
  if (!pc_thf_relation_records(index, &source, &ctx, reserved, count, originals, authenticated) ||
      !pc_thf_avatar_prepare(index, &ctx.profile, PC_NOT_FOUND, PC_NOT_FOUND,
                             originals, authenticated)) {
    return 0;
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  if (scope->count + count - 1 > PC_AVATAR_SYMBOLS) {
    scope->count = 0;
    return 0;
  }
  for (int j = 1; j < count; j++) {
    scope->symbols[scope->count++] = reserved[j];
  }
  scope->included_source = 1;
  pc_thf_trace("PCDBG THF relation carrier authenticated: 2 closed lambdas, 2 tag identities\n");
  return 1;
}

static int pc_thf_relation_preflight(const ThOriginalIndex *index) {
  if (g_th_recs.n != 1) {
    return 0;
  }
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *source = &index->records[i];
    const ThTm *goal = source->formula;
    if (goal == NULL || goal->k != THK_EX || strcmp(source->role, "conjecture")) {
      continue;
    }
    const ThTy *type = goal->v->ty;
    if (!type->fun || !pc_thf_direct_predicate(type->dom, g_th_i) ||
        !type->cod->fun || type->cod->dom != type->dom || type->cod->cod != g_th_o) {
      return 0;
    }
    if (!pc_thf_prepare_relation(index, source)) {
      pc_thf_trace("PCDBG THF relation carrier refused\n");
    }
    return 1;
  }
  return 0;
}
