enum { PC_THF_BIND_DEPTH = 64, PC_THF_BIND_ARITY = 8 };

typedef struct {
  const ThTy *tagged;
  const char *suffix;
  u32         tag_lab;
  u32         app_lab;
  int         lifted;
  int         first_order;
} PcThfBindingProfile;

typedef struct {
  const ThVar *typed;
  u32          erased;
  int          negative;
} PcThfBinder;

static int pc_thf_shape(Term term, u32 label, u32 arity) {
  return term_tag(term) == TAG_CTR && term_ext(term) == label && term_ctr_n(term) == arity;
}

// The supported profile uses one tagged equality sort and a predicate sort
// over it. Leave other erasures to dedicated validators.
static int pc_thf_eq_sort(const ThTm *term, const ThTy **sort, int depth) {
  if (term == NULL) {
    return 1;
  }
  if (depth == PC_THF_BIND_DEPTH) {
    return 0;
  }
  if (term->k == THK_EQ) {
    const ThTy *side = term->a->ty;
    if (side->fun || side == g_th_o || (*sort != NULL && *sort != side)) {
      return 0;
    }
    *sort = side;
  }
  return pc_thf_eq_sort(term->a, sort, depth + 1) && pc_thf_eq_sort(term->b, sort, depth + 1);
}

static int pc_thf_binding_profile(const ThOriginalIndex *index, PcThfBindingProfile *profile) {
  for (int i = 0; i < index->count; i++) {
    if (!pc_thf_eq_sort(index->records[i].formula, &profile->tagged, 0)) {
      return 0;
    }
  }
  if (profile->tagged == NULL) {
    return 0;
  }
  const char *name = profile->tagged == g_th_i ? "i" : profile->tagged->name;
  if (!islower((unsigned char)name[0]) ||
      name[strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789")] != '\0' ||
      strlen(name) > 40u) {
    return 0;
  }
  const char *tag = i10_fmt("tag_%s", name);
  const char *app = i10_fmt("app_%s_o", name);
  if (i10_ss_has(&g_th_names, tag) || i10_ss_has(&g_th_names, app)) {
    return 0;
  }
  profile->suffix = name;
  profile->tag_lab = pc_lookup(tag);
  profile->app_lab = pc_lookup(app);
  profile->first_order = !profile->lifted && profile->tag_lab == PC_NOT_FOUND &&
                         profile->app_lab == PC_NOT_FOUND;
  return 1;
}

static const PcThfBinder *pc_thf_binder(const PcThfBinder *scope, int count, const ThVar *v) {
  for (int i = count - 1; i >= 0; i--) {
    if (scope[i].typed == v) {
      return &scope[i];
    }
  }
  return NULL;
}

static int pc_thf_bound_var(Term term, const PcThfBinder *binder) {
  return binder != NULL && term_tag(term) == TAG_FVR && term_ext(term) == binder->erased;
}

static int pc_thf_predicate_object(const PcThfBindingProfile *profile, const ThTy *type) {
  return type->fun && type->dom == profile->tagged && type->cod == g_th_o;
}

static int pc_thf_match_term(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                             const PcThfBinder *scope, int count, int depth) {
  if (depth == PC_THF_BIND_DEPTH) {
    return 0;
  }
  const ThTm *head = typed;
  const ThTm *args[PC_THF_BIND_ARITY];
  u32 n = 0u;
  while (head->k == THK_APP) {
    if (n == PC_THF_BIND_ARITY) {
      return 0;
    }
    args[n++] = head->b;
    head = head->a;
  }
  if (head->k == THK_VAR) {
    const PcThfBinder *binder = pc_thf_binder(scope, count, head->v);
    if (n == 0u) {
      return pc_thf_bound_var(erased, binder);
    }
    return n == 1u && head->ty->fun && head->ty->dom == profile->tagged &&
           head->ty->cod == g_th_o && pc_thf_shape(erased, profile->app_lab, 2u) &&
           pc_thf_bound_var(term_ctr_at(erased, 0u), binder) &&
           pc_thf_match_term(profile, args[0], term_ctr_at(erased, 1u), scope, count, depth + 1);
  }
  if (head->k != THK_CONST || head->c->type_arity != 0) {
    return 0;
  }
  if (profile->lifted) {
    int arity = head->c->minar;
    if (arity < 0) {
      return 0;
    }
    if (n == (u32)arity + 1u) {
      return pc_thf_predicate_object(profile, typed->a->ty) &&
             pc_thf_shape(erased, profile->app_lab, 2u) &&
             pc_thf_match_term(profile, typed->a, term_ctr_at(erased, 0u), scope, count, depth + 1) &&
             pc_thf_match_term(profile, typed->b, term_ctr_at(erased, 1u), scope, count, depth + 1);
    }
    if (n != (u32)arity || (typed->ty->fun && !pc_thf_predicate_object(profile, typed->ty))) {
      return 0;
    }
  } else if (typed->ty->fun) {
    return 0;
  }
  if (!pc_thf_shape(erased, pc_lookup(head->c->name), n)) {
    return 0;
  }
  for (u32 j = 0u; j < n; j++) {
    if (!pc_thf_match_term(profile, args[n - 1u - j], term_ctr_at(erased, j), scope, count,
                            depth + 1)) {
      return 0;
    }
  }
  return 1;
}

enum { PC_THF_BOTH = 2 };

static int pc_thf_flip_polarity(int negative) {
  return negative == PC_THF_BOTH ? PC_THF_BOTH : !negative;
}

static int pc_thf_match_eq_side(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                                const PcThfBinder *scope, int count, int negative, int depth) {
  if (typed->k != THK_VAR) {
    return pc_thf_match_term(profile, typed, erased, scope, count, depth);
  }
  const PcThfBinder *binder = pc_thf_binder(scope, count, typed->v);
  if (profile->lifted && binder != NULL && binder->negative == 1 && negative == 1) {
    return pc_thf_bound_var(erased, binder);
  }
  return binder != NULL && !binder->negative && !negative &&
         pc_thf_shape(erased, profile->tag_lab, 1u) &&
         pc_thf_bound_var(term_ctr_at(erased, 0u), binder);
}

static int pc_thf_match_formula(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                                PcThfBinder *scope, int count, int negative, int depth) {
  if (depth == PC_THF_BIND_DEPTH || typed->ty != g_th_o) {
    return 0;
  }
  switch (typed->k) {
    case THK_TRUE:
      return pc_thf_shape(erased, PC_LAB_TRUE, 0u);
    case THK_FALSE:
      return pc_thf_shape(erased, PC_LAB_FALSE, 0u);
    case THK_NOT:
      return pc_thf_shape(erased, PC_LAB_NOT, 1u) &&
             pc_thf_match_formula(profile, typed->a, term_ctr_at(erased, 0u), scope, count,
                                   pc_thf_flip_polarity(negative), depth + 1);
    case THK_BIN: {
      u32 label;
      int left_negative = negative;
      switch (typed->op) {
        case THC_AND: label = PC_LAB_AND; break;
        case THC_OR: label = PC_LAB_OR; break;
        case THC_IMP: label = PC_LAB_IMP; left_negative = pc_thf_flip_polarity(negative); break;
        case THC_IFF:
          if (!profile->lifted) {
            return 0;
          }
          label = PC_LAB_IFF;
          left_negative = negative = PC_THF_BOTH;
          break;
        default: return 0;
      }
      return pc_thf_shape(erased, label, 2u) &&
             pc_thf_match_formula(profile, typed->a, term_ctr_at(erased, 0u), scope, count,
                                   left_negative, depth + 1) &&
             pc_thf_match_formula(profile, typed->b, term_ctr_at(erased, 1u), scope, count,
                                   negative, depth + 1);
    }
    case THK_EQ:
      return typed->a->ty == profile->tagged && pc_thf_shape(erased, PC_LAB_EQ, 2u) &&
             pc_thf_match_eq_side(profile, typed->a, term_ctr_at(erased, 0u), scope, count,
                                   negative, depth + 1) &&
             pc_thf_match_eq_side(profile, typed->b, term_ctr_at(erased, 1u), scope, count,
                                   negative, depth + 1);
    case THK_ALL: {
      const ThTy *type = typed->v->ty;
      if (type == g_th_o || (type->fun && (profile->first_order || type->dom != profile->tagged ||
                                            type->cod != g_th_o)) ||
          !pc_thf_shape(erased, PC_LAB_ALL, 2u)) {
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
      scope[count] = (PcThfBinder){.typed = typed->v, .erased = term_ext(var), .negative = negative};
      Term body = term_ctr_at(erased, 1u);
      if (negative && type == profile->tagged) {
        if (!pc_thf_shape(body, PC_LAB_IMP, 2u)) {
          return 0;
        }
        Term guard = term_ctr_at(body, 0u);
        if (!pc_thf_shape(guard, PC_LAB_EQ, 2u)) {
          return 0;
        }
        Term tagged = term_ctr_at(guard, 0u);
        if (!pc_thf_shape(tagged, profile->tag_lab, 1u) ||
            !pc_thf_bound_var(term_ctr_at(tagged, 0u), &scope[count]) ||
            !pc_thf_bound_var(term_ctr_at(guard, 1u), &scope[count])) {
          return 0;
        }
        body = term_ctr_at(body, 1u);
      }
      return pc_thf_match_formula(profile, typed->a, body, scope, count + 1, negative, depth + 1);
    }
    case THK_APP:
    case THK_CONST:
      return pc_thf_match_term(profile, typed, erased, scope, count, depth);
    default:
      return 0;
  }
}

static int pc_thf_bind_leaf(const PcThfBindingProfile *profile, const ThOriginal *source,
                            Term erased, int conjecture) {
  PcThfBinder scope[PC_THF_BIND_DEPTH];
  return source->formula != NULL &&
         (strcmp(source->role, "conjecture") == 0) == conjecture &&
         pc_thf_match_formula(profile, source->formula, erased, scope, 0, conjecture, 0);
}
