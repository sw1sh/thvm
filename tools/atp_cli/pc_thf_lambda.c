static int pc_thf_lambda_scan(const ThTm *term, int depth, int *remaining, int *count) {
  if (term == NULL) {
    return 1;
  }
  if (depth >= PC_THF_BIND_DEPTH || (*remaining)-- <= 0) {
    return 0;
  }
  if (term->k == THK_LAM) {
    (*count)++;
    if (*count > 2 || term->v->ty->fun || term->v->ty == g_th_o || term->a->ty != g_th_o) {
      return 0;
    }
  } else if (term->k == THK_APP && term->a->k == THK_LAM) {
    return 0;
  }
  return pc_thf_lambda_scan(term->a, depth + 1, remaining, count) &&
         pc_thf_lambda_scan(term->b, depth + 1, remaining, count);
}

static const ThOriginal *pc_thf_lambda_source(const ThOriginalIndex *index, const PcStep *step) {
  if (!step->erased_record || !step->exact_fof_file || step->open_fof || step->thf_info != NULL ||
      strcmp(step->src_file, pc_prob_directive) != 0 ||
      (step->role != PC_ROLE_AXIOM && step->role != PC_ROLE_CONJ)) {
    return NULL;
  }
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *original = &index->records[i];
    if (strcmp(original->tag, step->src_name) == 0) {
      return original;
    }
  }
  return NULL;
}

// The encoder cites its typed definition records here, even when the
// printed clausal derivation does not contain those records as parents.
static int pc_thf_lambda_instance(const PcThfBindingProfile *profile, const PcStep *step,
                                   const ThDef *closed, const ThDef *parameterized,
                                   const ThTm *equation) {
  if (step->role != PC_ROLE_AXIOM || !step->erased_record || !step->exact_thf_inference ||
      step->open_fof || step->par_compound || step->n_parents != 2 || step->n_new_syms ||
      step->st_mask != (1u << PC_ST_THM) ||
      strcmp(step->parents[0], closed->tag) != 0 || strcmp(step->parents[1], parameterized->tag) != 0 ||
      !pc_thf_shape(step->formula, PC_LAB_EQ, 2u)) {
    return 0;
  }
  return pc_thf_match_term(profile, equation->a, term_ctr_at(step->formula, 0u), NULL, 0, 0) &&
         pc_thf_match_term(profile, equation->b, term_ctr_at(step->formula, 1u), NULL, 0, 0);
}

static int pc_thf_lambda_records(const ThOriginalIndex *index, const PcThfBindingProfile *profile,
                                  const ThDef *closed, const ThDef *parameterized,
                                  const ThTm *equation, u8 *originals, u8 *authenticated,
                                  int *instance_step) {
  const ThDef *defs[] = {closed, parameterized};
  const PcStep *owners[2] = {0};
  int cited = 0, instances = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int d = 0; d < 2; d++) {
      const ThDef *definition = defs[d];
      if (strcmp(step->name, definition->tag) == 0) {
        return 0;
      }
      for (int j = 0; j < step->n_new_syms; j++) {
        const char *name = step->new_syms[j];
        if (name == NULL) {
          return 0;
        }
        if (strcmp(name, definition->c->name) != 0) {
          continue;
        }
        PcThfBinder scope[PC_THF_BIND_DEPTH];
        if (owners[d] || !step->erased_record || !step->exact_fof_definition ||
            step->role != PC_ROLE_AXIOM || step->open_fof || step->n_new_syms != 1 ||
            !pc_thf_match_formula(profile, definition->f, step->formula, scope, 0, 0, 0)) {
          pc_thf_trace("PCDBG THF lambda definition refused: %s\n", step->name);
          return 0;
        }
        owners[d] = step;
        authenticated[i] = 1u;
      }
    }
    if (step->rule == R_INPUT && step->src_file[0] != '\0') {
      const ThOriginal *original = pc_thf_lambda_source(index, step);
      if (original == NULL || !pc_thf_bind_leaf(profile, original, step->formula,
                                                step->role == PC_ROLE_CONJ)) {
        pc_thf_trace("PCDBG THF lambda source refused: %s\n", step->name);
        return 0;
      }
      cited++;
      originals[i] = 1u;
      authenticated[i] = 1u;
    }
    if (strcmp(step->rule_name, "lambda_instance") == 0) {
      if (++instances != 1 ||
          !pc_thf_lambda_instance(profile, step, closed, parameterized, equation)) {
        pc_thf_trace("PCDBG THF lambda instance refused: %s\n", step->name);
        return 0;
      }
      *instance_step = i;
      authenticated[i] = 1u;
    }
  }
  if (!owners[0] || !cited || instances != 1) {
    return 0;
  }
  pc_thf_trace("PCDBG THF lambda preflight matched: %d originals, %d emitted definitions, %d instance\n",
               cited, 1 + (owners[1] != NULL), instances);
  return 1;
}

static int pc_thf_lambda_preflight(ThOriginalIndex *index) {
  int count = 0, remaining = PC_THF_EXPAND_NODES;
  for (int i = 0; i < index->count; i++) {
    if (!pc_thf_lambda_scan(index->records[i].formula, 0, &remaining, &count)) {
      return 1;
    }
  }
  if (count == 0) {
    return 0;
  }
  PcThfBindingProfile profile = {.lifted = 1};
  if (!pc_strict()) {
    return 1;
  }
  if (count != 2 || pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped ||
      !pc_thf_binding_profile(index, &profile) || profile.tag_lab == PC_NOT_FOUND ||
      profile.app_lab == PC_NOT_FOUND || !pc_thf_source_signature(index, &profile)) {
    pc_thf_trace("PCDBG THF lambda preflight refused: unsupported source signature\n");
    return 1;
  }
  for (int i = 0; i < index->count; i++) {
    ThOriginal *record = &index->records[i];
    if (record->formula != NULL) {
      record->formula = th_lift(record->formula);
      th_arity(record->formula);
    }
  }
  if (g_th_defs.n != 2) {
    return 1;
  }
  const ThDef *parameterized = g_th_defs.v[0];
  const ThDef *closed = g_th_defs.v[1];
  if (!pc_thf_predicate_object(&profile, closed->ty) || parameterized->ty != closed->ty ||
      closed->xs.n != 1 || parameterized->xs.n != 1 || closed->fv.n != 0 ||
      parameterized->fv.n != 1 ||
      ((const ThVar *)parameterized->fv.v[0])->ty != closed->ty) {
    return 1;
  }
  th_arity(parameterized->f);
  th_arity(closed->f);
  th_lam_instances();
  if (g_th_defs.n != 3) {
    return 1;
  }
  const ThDef *instance = g_th_defs.v[2];
  const ThTm *equation = instance->f;
  if (equation->k != THK_EQ || equation->a->k != THK_CONST || equation->a->c != closed->c ||
      equation->b->k != THK_APP || equation->b->a->k != THK_CONST ||
      equation->b->a->c != parameterized->c || equation->b->b->k != THK_CONST ||
      equation->b->b->ty != closed->ty) {
    return 1;
  }
  u32 closed_label = pc_lookup(closed->c->name);
  u32 parameterized_label = pc_lookup(parameterized->c->name);
  if (closed_label == PC_NOT_FOUND || parameterized_label == PC_NOT_FOUND ||
      closed->c->minar != 0 || parameterized->c->minar != 1) {
    return 1;
  }
  u8 originals[PC_THF_HELPER_STEPS] = {0};
  u8 authenticated[PC_THF_HELPER_STEPS] = {0};
  int instance_step = -1;
  if (!pc_thf_lambda_records(index, &profile, closed, parameterized, equation,
                             originals, authenticated, &instance_step)) {
    pc_thf_trace("PCDBG THF lambda preflight refused: definition or instance attribution\n");
    return 1;
  }

  if (!pc_thf_avatar_prepare(index, &profile, PC_NOT_FOUND, PC_NOT_FOUND, originals, authenticated)) {
    return 1;
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  scope->symbols[scope->count++] = (PcThfAvatarSymbol){closed_label, 0u, 0};
  scope->symbols[scope->count++] = (PcThfAvatarSymbol){parameterized_label, 1u, 0};

  // The exact encoder citations were checked against typed definitions
  // and do not resolve to proof records. Index the result as a checked leaf.
  PcStep *step = &pc_steps[instance_step];
  for (int i = 0; i < step->n_parents; i++) {
    free(step->parents[i]);
    step->parents[i] = NULL;
  }
  step->n_parents = 0;
  step->rule = R_INPUT;
  return 1;
}
