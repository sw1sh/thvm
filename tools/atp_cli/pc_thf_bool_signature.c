static int pc_thf_bool_signature(const ThOriginalIndex *signature, PcThfBindingProfile *profile,
                                 int *remaining) {
  const char *names[] = {"tt", "ff"};
  for (int j = 0; j < 2; j++) {
    u32 label = pc_lookup(names[j]);
    if (label == PC_NOT_FOUND || i10_ss_has(&g_th_names, names[j])) {
      return 0;
    }
    profile->bool_labels[j] = label;
  }
  int predicates = 0;
  for (int i = 0; i < signature->count; i++) {
    const ThConst *symbol = signature->records[i].constant;
    const ThTy *type = symbol->ty;
    int arity = 0, bool_args = 0;
    if (pc_curry_reserved(symbol->name)) {
      return 0;
    }
    for (; type->fun; type = type->cod) {
      bool_args += type->dom == g_th_o;
      if (++arity > PC_THF_BIND_ARITY || type->dom->fun || bool_args > PC_THF_BOOL_ARGS) {
        return 0;
      }
    }
    if (bool_args != 0 && type != g_th_o) {
      return 0;
    }
    predicates += bool_args != 0;
  }
  if (!predicates) {
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int j = 0; j < step->n_new_syms; j++) {
      const char *name = step->new_syms[j];
      if (name == NULL || !strcmp(name, names[0]) || !strcmp(name, names[1])) {
        return 0;
      }
    }
  }
  profile->bool_work = remaining;
  return 1;
}

// A tagged carrier represents equality of typed projections. A raw
// equality can be used negatively because it implies equal projections.
static int pc_thf_bool_tag(const ThOriginalIndex *index, PcThfBindingProfile *profile) {
  int definitions = 0;
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *source = &index->records[i];
    if (!strcmp(source->role, "definition")) {
      definitions++;
    } else if (!pc_thf_eq_sort(source->formula, &profile->tagged, 0)) {
      return 0;
    }
  }
  if (profile->tagged == NULL) {
    return 1;
  }
  if (definitions || index->count > TH_ORIGINAL_MAX_RECORDS ||
      !pc_thf_tag_profile(profile) || profile->tag_lab == PC_NOT_FOUND ||
      profile->app_lab != PC_NOT_FOUND) {
    return 0;
  }
  profile->equality_free = 0;
  profile->first_order = 1;
  return 1;
}
