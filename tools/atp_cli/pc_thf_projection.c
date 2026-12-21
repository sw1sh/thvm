// Project a refutation only after independently binding every file
// citation to a closed first-order instance of the indexed THF source.
// Discarding other axioms is safe for a refutation, never for a model.
static int pc_thf_projection_claim(void) {
  if (!pc_nstep || pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped || pc_nprob) {
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *st = &pc_steps[i];
    if (st->projection_source && st->role == PC_ROLE_CONJ) {
      return 1;
    }
  }
  return 0;
}

static int pc_thf_projection(const ThOriginalIndex *index) {
  int retained = 0;
  for (int i = 0; i < pc_nstep; i++) {
    retained |= pc_steps[i].projection_source && pc_steps[i].role == PC_ROLE_OTHER;
  }
  if (!retained && index->count <= TH_ORIGINAL_INCLUDED_RECORDS) {
    return 0;
  }
  PcThfMacro ctx = {.remaining = PC_THF_LARGE_SET_MACRO_WORK,
                    .work_limit = PC_THF_LARGE_SET_MACRO_WORK,
                    .depth_limit = TH_PROJECTION_DEPTH, .predicate_arguments = 1};
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *src = &index->records[i];
    if (strcmp(src->role, "definition")) {
      continue;
    }
    const ThTm *eq = src->formula;
    if (!eq || eq->k != THK_EQ || eq->a->k != THK_CONST || eq->a->ty != eq->b->ty) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      const ThOriginal *prior = &index->records[j];
      if (!strcmp(prior->role, "definition") && prior->formula->a->c == eq->a->c) {
        return 0;
      }
    }
    if (th_project_def(eq->a, eq->b)) {
      if (ctx.count == PC_THF_LARGE_SET_MACROS) {
        return 0;
      }
      ctx.defs[ctx.count++] = src;
    }
  }
  if (!retained && !ctx.count) {
    return 0;
  }
  PcThfBindingProfile profile = {.first_order = 1, .individuals = 1, .tagged = g_th_i,
                                 .tag_lab = PC_NOT_FOUND, .app_lab = PC_NOT_FOUND};
  int goal = 0, leaves = 0;
  u8 cited[TH_PROJECTION_RECORDS] = {0};
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *st = &pc_steps[i];
    if (st->rule != R_INPUT) {
      continue;
    }
    if (st->introduced && (st->exact_fof_definition || st->exact_avatar_definition)) {
      continue;
    }
    if (!st->projection_source || st->open_fof || strcmp(st->src_file, pc_prob_directive)) {
      return 0;
    }
    const char *role = st->role == PC_ROLE_CONJ ? "conjecture" :
                       st->role == PC_ROLE_AXIOM ? "axiom" : "definition";
    int j = 0;
    while (j < index->count && strcmp(index->records[j].tag, st->src_name)) {
      j++;
    }
    if (j == index->count || cited[j] || strcmp(index->records[j].role, role)) {
      return 0;
    }
    cited[j] = 1;
    ThOriginal leaf = index->records[j];
    if (st->role == PC_ROLE_OTHER && pc_thf_macro_index(&ctx, leaf.formula->a->c) >= 0) {
      return 0;
    }
    ctx.used = 0;
    memset(ctx.seen, 0, sizeof ctx.seen);
    ThTm *expanded = pc_thf_macro_expand(&ctx, leaf.formula, 0);
    PcThfLeading none = {0};
    if (!expanded || !pc_thf_macro_citations(&ctx, st->thf_info, 0, &none)) {
      pc_thf_trace("PCDBG THF projection citations refused: %s\n", leaf.tag);
      return 0;
    }
    ThTm *normal = pc_thf_macro_normalize(&ctx, expanded, 0);
    if (!normal) {
      return 0;
    }
    leaf.formula = th_ext(normal, 0);
    if (!pc_thf_bind_leaf(&profile, &leaf, st->formula, st->role == PC_ROLE_CONJ)) {
      pc_thf_trace("PCDBG THF projection formula refused: %s\n", leaf.tag);
      return 0;
    }
    goal += st->role == PC_ROLE_CONJ;
    leaves++;
  }
  if (goal != 1) {
    return 0;
  }
  if (leaves > pc_prob_cap) {
    PcProb *records = realloc(pc_prob, (size_t)leaves * sizeof *records);
    if (!records) {
      return 0;
    }
    pc_prob = records;
    pc_prob_cap = leaves;
  }
  // The typed arena is about to be released. Root only the matched
  // first-order formulas for normal clause, freshness and goal checks.
  for (int i = 0; i < pc_nstep; i++) {
    PcStep *st = &pc_steps[i];
    if (st->rule == R_INPUT && st->projection_source) {
      PcProb *pr = &pc_prob[pc_nprob++];
      *pr = (PcProb){.role = st->role, .formula = st->formula};
      memcpy(pr->name, st->src_name, sizeof pr->name);
      st->native_source = 1;
    }
  }
  pc_thf_trace("PCDBG THF first-order projection authenticated: %d leaves\n", leaves);
  return 1;
}

// Keep the larger projection limits local to this attempt. Older typed
// profiles parse the original again with their own limits on a miss.
static int pc_thf_try_projection(const char *text) {
  if (setjmp(g_i10_jb) != 0) {
    pc_thf_trace("PCDBG THF projection refused: %s\n", g_i10_msg);
    return 0;
  }
  ThOriginalIndex index;
  thf_read_originals_bounded(text, &index, TH_PROJECTION_BYTES, TH_PROJECTION_RECORDS, 0);
  return pc_thf_projection(&index);
}
