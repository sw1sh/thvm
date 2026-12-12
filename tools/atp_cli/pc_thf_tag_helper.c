// Look up the original signature for tag(f(Xs)) = f(Xs). Every
// argument must be a different universal binder. Direct Boolean
// erasure can project other declared first-order input sorts.
static int pc_thf_tag_target(const ThOriginalIndex *index, const PcThfBindingProfile *profile,
                             Term term) {
  Term bound[PC_THF_BIND_ARITY];
  u32 count = 0u;
  while (pc_thf_shape(term, PC_LAB_ALL, 2u)) {
    if (count == PC_THF_BIND_ARITY) {
      return -1;
    }
    Term var = term_ctr_at(term, 0u);
    if (term_tag(var) != TAG_FVR) {
      return -1;
    }
    for (u32 j = 0u; j < count; j++) {
      if (pc_thf_is_var(var, bound[j])) {
        return -1;
      }
    }
    bound[count++] = var;
    term = term_ctr_at(term, 1u);
  }
  if (!pc_thf_shape(term, PC_LAB_EQ, 2u)) {
    return -1;
  }
  Term tag = term_ctr_at(term, 0u);
  if (!pc_thf_shape(tag, profile->tag_lab, 1u)) {
    return -1;
  }
  Term left = term_ctr_at(tag, 0u);
  Term right = term_ctr_at(term, 1u);
  if (term_tag(left) != TAG_CTR || term_ctr_n(left) != count ||
      !pc_thf_shape(right, term_ext(left), count)) {
    return -1;
  }
  for (u32 j = 0u; j < count; j++) {
    if (!pc_thf_is_var(term_ctr_at(left, j), bound[j]) ||
        !pc_thf_is_var(term_ctr_at(right, j), bound[j])) {
      return -1;
    }
  }

  for (int i = 0; i < index->count; i++) {
    const ThConst *symbol = index->records[i].constant;
    if (symbol == NULL || pc_lookup(symbol->name) != term_ext(left)) {
      continue;
    }
    const ThTy *type = symbol->ty;
    u32 arity = 0u;
    while (type->fun && (type->dom == profile->tagged ||
           (profile->bool_work != NULL && !type->dom->fun && type->dom != g_th_o))) {
      arity++;
      type = type->cod;
    }
    return type == profile->tagged && arity == count ? i : -1;
  }
  return -1;
}

static int pc_thf_preflight_tag_helpers(const ThOriginalIndex *index,
                                         const PcThfBindingProfile *profile, u8 *authenticated) {
  if (profile->tag_lab == PC_NOT_FOUND || pc_nskipped != 0 || pc_nstep > PC_THF_HELPER_STEPS) {
    pc_thf_trace("PCDBG THF tag helpers refused: unsupported proof signature or bounds\n");
    return 0;
  }
  int remaining = PC_THF_HELPER_NODES;
  for (int i = 0; i < pc_nstep; i++) {
    if (!pc_thf_reserved_tree(profile, PC_NOT_FOUND, pc_steps[i].formula, 1, 0, &remaining)) {
      pc_thf_trace("PCDBG THF tag helpers refused: reserved symbol or proof bounds\n");
      return 0;
    }
  }

  u8 claimed[TH_ORIGINAL_MAX_RECORDS] = {0};
  int count = 0;
  int matched = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int j = 0; j < step->n_new_syms; j++) {
      if (step->new_syms[j] == NULL) {
        pc_thf_trace("PCDBG THF tag helpers refused: unread symbol claim\n");
        return 0;
      }
      const u32 label = pc_lookup(step->new_syms[j]);
      if (label == profile->app_lab) {
        pc_thf_trace("PCDBG THF tag helpers refused: conflicting reserved claim\n");
        return 0;
      }
      if (label != profile->tag_lab) {
        continue;
      }
      count++;
      int source = step->exact_fof_definition && !step->open_fof && step->role == PC_ROLE_AXIOM
                 ? pc_thf_tag_target(index, profile, step->formula) : -1;
      if (source < 0 || claimed[source]) {
        pc_thf_trace("PCDBG THF tag helper refused: step=%s\n", step->name);
        continue;
      }
      claimed[source] = 1u;
      authenticated[i] = 1u;
      matched++;
      pc_thf_trace("PCDBG THF tag helper shape matched: %s source=%s\n",
              step->name, index->records[source].tag);
    }
  }
  pc_thf_trace("PCDBG THF tag helper shapes matched=%d claims=%d\n", matched, count);
  return count > 0 && matched == count;
}
