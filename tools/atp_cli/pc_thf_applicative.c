// Predicate arguments read the same projection as application. Result
// values of the original scalar functions have the canonical embedding.
static int pc_thf_predicate_signature(const ThOriginalIndex *signature, int large_set) {
  int higher_order = 0;
  int bool_constructors = 0;
  for (int i = 0; i < signature->count; i++) {
    const ThConst *symbol = signature->records[i].constant;
    if (pc_curry_reserved(symbol->name)) {
      return 0;
    }
    const ThTy *type = symbol->ty;
    if (large_set && type->fun && type->dom == g_th_o && type->cod == g_th_i) {
      bool_constructors++;
      continue;
    }
    int arity = 0, predicates = 0;
    for (; type->fun; type = type->cod) {
      if (++arity > PC_THF_BIND_ARITY ||
          (type->dom != g_th_i && !pc_thf_direct_predicate(type->dom, g_th_i))) {
        return 0;
      }
      predicates += type->dom != g_th_i;
    }
    if (type != g_th_i && (type != g_th_o || predicates)) {
      return 0;
    }
    higher_order += predicates != 0;
  }
  return higher_order != 0 && (!large_set || bool_constructors == 1);
}

static int pc_thf_predicate_arguments(const ThOriginalIndex *signature,
                                      PcThfBindingProfile *profile) {
  const char *app = "app_i_o", *tag = "tag_fn_i_o";
  u32 application = pc_lookup(app), predicate_tag = pc_lookup(tag);
  if (!pc_thf_predicate_signature(signature, 0) ||
      application == PC_NOT_FOUND || predicate_tag == PC_NOT_FOUND ||
      i10_ss_has(&g_th_names, app) || i10_ss_has(&g_th_names, tag)) {
    return 0;
  }
  profile->app_domain = g_th_i;
  profile->app_lab = application;
  profile->predicate_tag = predicate_tag;
  profile->tagged = g_th_i;
  profile->equality_free = 0;
  return 1;
}

static int pc_thf_set_arguments(const ThOriginalIndex *signature, PcThfBindingProfile *profile) {
  const char *names[] = {"app_i_o", "app_i_i_o", "tag_i", "lam1", "ff", "tt"};
  int count = profile->large_set ? 6 : 5;
  u32 labels[6];
  for (int i = 0; i < count; i++) {
    labels[i] = pc_lookup(names[i]);
    if (labels[i] == PC_NOT_FOUND || i10_ss_has(&g_th_names, names[i])) {
      return 0;
    }
  }
  if (!pc_thf_predicate_signature(signature, profile->large_set)) {
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int j = 0; j < step->n_new_syms; j++) {
      if (step->new_syms[j] == NULL) {
        return 0;
      }
      u32 label = pc_lookup(step->new_syms[j]);
      for (int k = 0; k < count; k++) {
        if (label == labels[k]) {
          return 0;
        }
      }
    }
  }
  profile->app_domain = g_th_i;
  profile->app_lab = labels[0];
  profile->relation_type = th_ty_fun(g_th_i, th_ty_fun(g_th_i, g_th_o));
  profile->relation_apply[0] = labels[1];
  profile->relation_apply[1] = labels[0];
  profile->tagged = g_th_i;
  profile->tag_lab = labels[2];
  profile->tagged_set = 1;
  profile->constant_predicate = labels[3];
  if (profile->large_set) {
    profile->bool_labels[0] = labels[4];
    profile->bool_labels[1] = labels[5];
  } else {
    profile->false_value = labels[4];
  }
  profile->equality_free = 0;
  return 1;
}

static int pc_thf_application_leaf(PcThfBindingProfile *profile, const ThTm *formula) {
  if (pc_thf_first_order_tree(formula, 0)) {
    return 1;
  }
  const char *name = "app_i_o";
  u32 label = pc_lookup(name);
  if (label == PC_NOT_FOUND || i10_ss_has(&g_th_names, name) ||
      !pc_thf_direct_tree(formula, g_th_i, PC_THF_DIRECT_APP, 0)) {
    return 0;
  }
  profile->app_domain = g_th_i;
  profile->app_lab = label;
  return 1;
}

static int pc_thf_application_domain(const ThTm *term, const ThTy **domain, int depth) {
  if (term == NULL) {
    return 1;
  }
  if (depth == PC_THF_BIND_DEPTH) {
    return 0;
  }
  if (term->k == THK_ALL && term->v->ty->fun) {
    const ThTy *type = term->v->ty;
    if (type->dom->fun || type->dom == g_th_o || type->cod != g_th_o ||
        (*domain != NULL && *domain != type->dom)) {
      return 0;
    }
    *domain = type->dom;
  }
  return pc_thf_application_domain(term->a, domain, depth + 1) &&
         pc_thf_application_domain(term->b, domain, depth + 1);
}

static int pc_thf_leading_application(PcThfBindingProfile *profile, const ThTm *formula) {
  const ThTy *domain = NULL;
  if (!pc_thf_application_domain(formula, &domain, 0) || domain == NULL ||
      (profile->app_domain != NULL && profile->app_domain != domain) ||
      !pc_thf_direct_tree(formula, domain, PC_THF_DIRECT_APP, 0)) {
    return 0;
  }
  const char *suffix = domain == g_th_i ? "i" : domain->name;
  if (!islower((unsigned char)suffix[0]) || strlen(suffix) > 40u ||
      suffix[strspn(suffix, "abcdefghijklmnopqrstuvwxyz0123456789")] != '\0') {
    return 0;
  }
  const char *app = i10_fmt("app_%s_o", suffix);
  const char *tag = i10_fmt("tag_fn_%s_o", suffix);
  u32 application = pc_lookup(app), predicate_tag = pc_lookup(tag);
  if (application == PC_NOT_FOUND || predicate_tag == PC_NOT_FOUND ||
      i10_ss_has(&g_th_names, app) || i10_ss_has(&g_th_names, tag)) {
    return 0;
  }
  profile->app_domain = domain;
  profile->app_lab = application;
  profile->predicate_tag = predicate_tag;
  return 1;
}

static int pc_thf_abstraction_free(const ThTm *term, const ThVar **bound, int count,
                                  const ThVar **free_var, int *remaining, int depth) {
  if (term == NULL) {
    return 1;
  }
  if (depth == PC_THF_BIND_DEPTH || *remaining <= 0) {
    return 0;
  }
  (*remaining)--;
  if (term->k == THK_VAR) {
    for (int i = 0; i < count; i++) {
      if (term->v == bound[i]) {
        return 1;
      }
    }
    if (term->v->ty != g_th_i || (*free_var != NULL && *free_var != term->v)) {
      return 0;
    }
    *free_var = term->v;
  }
  if (term->k == THK_ALL || term->k == THK_EX) {
    bound[count++] = term->v;
  }
  return pc_thf_abstraction_free(term->a, bound, count, free_var, remaining, depth + 1) &&
         pc_thf_abstraction_free(term->b, bound, count, free_var, remaining, depth + 1);
}

static int pc_thf_abstraction_body(const PcThfBindingProfile *profile, const ThTm *term,
                                  Term body, u32 param, int *remaining, int depth) {
  if (term == NULL || depth == PC_THF_BIND_DEPTH || *remaining <= 0) {
    return 0;
  }
  (*remaining)--;
  if (term->ty == g_th_o) {
    const ThVar *bound[PC_THF_BIND_DEPTH];
    const ThVar *free_var = NULL;
    if (pc_thf_abstraction_free(term, bound, 0, &free_var, remaining, 0) && free_var != NULL) {
      PcThfBinder scope[PC_THF_BIND_DEPTH] = {{.typed = free_var, .erased = param}};
      if (pc_thf_match_formula(profile, term, body, scope, 1, 0, 1)) {
        return 1;
      }
    }
  }
  return pc_thf_abstraction_body(profile, term->a, body, param, remaining, depth + 1) ||
         pc_thf_abstraction_body(profile, term->b, body, param, remaining, depth + 1);
}

// The body comes from the typed goal before erasure. Its one free individual
// gives a predicate value in the source model by lambda abstraction.
static u32 pc_thf_abstraction(const PcThfBindingProfile *profile, const PcThfLeading *leading,
                              const ThTm *goal, int owner) {
  const PcStep *step = &pc_steps[owner];
  if (profile->app_domain != g_th_i || goal == NULL || leading->count == 0 || !step->erased_record ||
      step->open_fof || step->role != PC_ROLE_AXIOM || step->n_ns_ann != 1 ||
      step->ns_kind != PC_NS_DEFINITION || step->n_new_syms != 1 ||
      step->new_syms[0] == NULL || !pc_thf_shape(step->formula, PC_LAB_ALL, 2u)) {
    return PC_NOT_FOUND;
  }
  const char *name = step->new_syms[0];
  const u32 label = pc_lookup(name);
  if (!te_word(name, 0) || label == PC_NOT_FOUND || label == profile->app_lab ||
      i10_ss_has(&g_th_names, name) || pc_curry_reserved(name)) {
    return PC_NOT_FOUND;
  }
  for (int i = 0; i < leading->count; i++) {
    if (label == leading->labels[i]) {
      return PC_NOT_FOUND;
    }
  }
  Term param = term_ctr_at(step->formula, 0u);
  Term definition = term_ctr_at(step->formula, 1u);
  if (term_tag(param) != TAG_FVR || !pc_thf_shape(definition, PC_LAB_IFF, 2u)) {
    return PC_NOT_FOUND;
  }
  Term application = term_ctr_at(definition, 0u);
  Term body = term_ctr_at(definition, 1u);
  if (!pc_thf_shape(application, profile->app_lab, 2u) ||
      !pc_thf_shape(term_ctr_at(application, 0u), label, 0u) ||
      term_ctr_at(application, 1u) != param || pc_has_label(body, label)) {
    return PC_NOT_FOUND;
  }
  int remaining = PC_THF_MACRO_WORK;
  return pc_thf_abstraction_body(profile, goal, body, term_ext(param), &remaining, 0)
         ? label : PC_NOT_FOUND;
}
