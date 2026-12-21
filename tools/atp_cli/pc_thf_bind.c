enum { PC_THF_BIND_DEPTH = 64, PC_THF_BIND_ARITY = 8,
       PC_THF_LARGE_SET_DEPTH = 192 };

typedef struct {
  const ThTy *tagged;
  const char *suffix;
  u32         tag_lab;
  u32         app_lab;
  int         lifted;
  int         first_order;
  int         individuals;
  int         equality_free;
  const ThTy *app_domain;
  u32         predicate_tag;
  const ThTy *relation_type;
  u32         relation_apply[2];
  u32         constant_predicate;
  u32         false_value;
  int         tagged_set;
  int         large_set;
  int        *bool_work;
  u32         bool_labels[2];
} PcThfBindingProfile;

typedef struct {
  const ThVar *typed;
  u32          erased;
  int          negative;
  int          guarded;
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

// For this fragment the product of the inhabited source sorts is a model
// of the direct erasure. Each symbol reads the projections it was typed for.
static int pc_thf_direct_predicate(const ThTy *type, const ThTy *domain) {
  return type->fun && type->dom == domain && type->cod == g_th_o;
}

static int pc_thf_direct_relation(const ThTy *type, const ThTy *domain) {
  return type->fun && type->dom == domain && pc_thf_direct_predicate(type->cod, domain);
}

static int pc_thf_truth_value(const ThTm *term) {
  return term->k == THK_FALSE || term->k == THK_TRUE;
}

static int pc_thf_constant_predicate(const ThTm *term, int value) {
  return term->k == THK_LAM && term->v->ty == g_th_i && term->a->k == (value ? THK_TRUE : THK_FALSE);
}

enum {
  PC_THF_DIRECT_APP = 1u,
  PC_THF_DIRECT_BOOL = 2u,
  PC_THF_DIRECT_PREDICATE = 4u,
  PC_THF_DIRECT_SET = 8u,
  PC_THF_DIRECT_LARGE_SET = 16u,
};

static int pc_thf_direct_variable_type(const ThTy *type, const ThTy *domain, u32 mode) {
  return ((mode & PC_THF_DIRECT_APP) && pc_thf_direct_predicate(type, domain)) ||
         ((mode & PC_THF_DIRECT_SET) && pc_thf_direct_relation(type, domain));
}

static int pc_thf_direct_tree(const ThTm *t, const ThTy *domain, u32 mode, int depth) {
  if (t == NULL) {
    return 1;
  }
  const int large = (mode & PC_THF_DIRECT_LARGE_SET) != 0u;
  if (depth == (large ? PC_THF_LARGE_SET_DEPTH : PC_THF_BIND_DEPTH)) {
    return 0;
  }
  switch (t->k) {
    case THK_TRUE:
    case THK_FALSE:
    case THK_CONST:
      return 1;
    case THK_VAR:
      return (!t->ty->fun && t->ty != g_th_o) ||
             pc_thf_direct_variable_type(t->ty, domain, mode);
    case THK_ALL:
    case THK_EX:
      if (t->v->ty == g_th_o || (t->v->ty->fun &&
          !(t->k == THK_ALL && pc_thf_direct_variable_type(t->v->ty, domain, mode)))) {
        return 0;
      }
      break;
    case THK_APP:
      if ((t->b->ty == g_th_o && !(mode & PC_THF_DIRECT_BOOL) &&
           !(large && t->a->k == THK_CONST && t->ty == g_th_i && pc_thf_truth_value(t->b))) ||
          (t->b->ty->fun && !((mode & PC_THF_DIRECT_PREDICATE) && t->b->k == THK_VAR &&
                             pc_thf_direct_predicate(t->b->ty, domain)) &&
                             !((mode & PC_THF_DIRECT_SET) && pc_thf_constant_predicate(t->b, large)))) {
        return 0;
      }
      break;
    case THK_LAM:
      return (mode & PC_THF_DIRECT_SET) && pc_thf_constant_predicate(t, large);
    case THK_NOT:
      break;
    case THK_EQ:
      if (!(mode & PC_THF_DIRECT_BOOL) &&
          !((mode & PC_THF_DIRECT_PREDICATE) && t->a->ty == g_th_i)) {
        return 0;
      }
      break;
    case THK_BIN:
      if (t->op != THC_AND && t->op != THC_OR && t->op != THC_IMP &&
          !((mode & (PC_THF_DIRECT_BOOL | PC_THF_DIRECT_SET)) && t->op == THC_IFF)) {
        return 0;
      }
      break;
    default:
      return 0;
  }
  return pc_thf_direct_tree(t->a, domain, mode, depth + 1) &&
         pc_thf_direct_tree(t->b, domain, mode, depth + 1);
}

static int pc_thf_first_order_tree(const ThTm *t, int depth) {
  return pc_thf_direct_tree(t, NULL, 0u, depth);
}

static int pc_thf_tag_profile(PcThfBindingProfile *profile) {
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

static int pc_thf_binding_profile(const ThOriginalIndex *index, PcThfBindingProfile *profile) {
  for (int i = 0; i < index->count; i++) {
    if (!pc_thf_eq_sort(index->records[i].formula, &profile->tagged, 0)) {
      return 0;
    }
  }
  if (profile->tagged == NULL) {
    if (profile->lifted) {
      return 0;
    }
    for (int i = 0; i < index->count; i++) {
      const ThOriginal *source = &index->records[i];
      if (strcmp(source->role, "definition") == 0 || !pc_thf_first_order_tree(source->formula, 0)) {
        return 0;
      }
    }
    profile->tag_lab = PC_NOT_FOUND;
    profile->app_lab = PC_NOT_FOUND;
    profile->first_order = 1;
    profile->equality_free = 1;
    return 1;
  }
  return pc_thf_tag_profile(profile);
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
  const ThTy *domain = profile->app_domain != NULL ? profile->app_domain : profile->tagged;
  return pc_thf_direct_predicate(type, domain);
}

static int pc_thf_match_depth(const PcThfBindingProfile *profile) {
  return profile->individuals ? TH_PROJECTION_DEPTH :
         profile->large_set ? PC_THF_LARGE_SET_DEPTH : PC_THF_BIND_DEPTH;
}

static int pc_thf_match_term(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                             const PcThfBinder *scope, int count, int depth) {
  if (depth == pc_thf_match_depth(profile) ||
      (profile->individuals && typed->ty != g_th_i && typed->ty != g_th_o)) {
    return 0;
  }
  if (profile->large_set && pc_thf_truth_value(typed)) {
    return pc_thf_shape(erased, profile->bool_labels[typed->k == THK_TRUE], 0u);
  }
  if (profile->tagged_set && pc_thf_constant_predicate(typed, profile->large_set)) {
    if (profile->large_set) {
      return pc_thf_shape(erased, profile->constant_predicate, 0u);
    }
    return pc_thf_shape(erased, profile->constant_predicate, 1u) &&
           pc_thf_shape(term_ctr_at(erased, 0u), profile->false_value, 0u);
  }
  const ThTm *head = typed;
  const ThTm *args[PC_THF_BIND_ARITY];
  u32 n = 0u;
  while (head->k == THK_APP) {
    if (n == PC_THF_BIND_ARITY || (profile->individuals && head->b->ty != g_th_i)) {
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
    if (n == 2u && head->ty == profile->relation_type &&
        pc_thf_shape(erased, profile->relation_apply[1], 2u)) {
      Term partial = term_ctr_at(erased, 0u);
      return pc_thf_shape(partial, profile->relation_apply[0], 2u) &&
             pc_thf_bound_var(term_ctr_at(partial, 0u), binder) &&
             pc_thf_match_term(profile, args[1], term_ctr_at(partial, 1u), scope, count, depth + 1) &&
             pc_thf_match_term(profile, args[0], term_ctr_at(erased, 1u), scope, count, depth + 1);
    }
    return n == 1u && pc_thf_predicate_object(profile, head->ty) &&
           pc_thf_shape(erased, profile->app_lab, 2u) &&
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
  if (typed->k != THK_VAR || profile->individuals) {
    return pc_thf_match_term(profile, typed, erased, scope, count, depth);
  }
  const PcThfBinder *binder = pc_thf_binder(scope, count, typed->v);
  if (profile->tagged_set) {
    return (pc_thf_shape(erased, profile->tag_lab, 1u) &&
            pc_thf_bound_var(term_ctr_at(erased, 0u), binder)) ||
           (binder != NULL && (negative == 1 || binder->guarded) && pc_thf_bound_var(erased, binder));
  }
  if (profile->bool_work != NULL && negative == 1 && pc_thf_bound_var(erased, binder)) {
    return 1;
  }
  if (profile->lifted && binder != NULL && binder->negative == 1 && negative == 1) {
    return pc_thf_bound_var(erased, binder);
  }
  return binder != NULL && !binder->negative && !negative &&
         pc_thf_shape(erased, profile->tag_lab, 1u) &&
         pc_thf_bound_var(term_ctr_at(erased, 0u), binder);
}

#include "pc_thf_bool.c"

static int pc_thf_match_formula(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                                PcThfBinder *scope, int count, int negative, int depth) {
  if (depth == pc_thf_match_depth(profile) ||
      typed->ty != g_th_o ||
      (profile->bool_work != NULL && --*profile->bool_work < 0)) {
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
          if (!profile->lifted && profile->bool_work == NULL && !profile->tagged_set &&
              !profile->individuals) {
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
      return typed->a->ty == profile->tagged && typed->b->ty == profile->tagged &&
             pc_thf_shape(erased, PC_LAB_EQ, 2u) &&
             pc_thf_match_eq_side(profile, typed->a, term_ctr_at(erased, 0u), scope, count,
                                   negative, depth + 1) &&
             pc_thf_match_eq_side(profile, typed->b, term_ctr_at(erased, 1u), scope, count,
                                   negative, depth + 1);
    case THK_ALL:
    case THK_EX: {
      const ThTy *type = typed->v->ty;
      const int exists = typed->k == THK_EX;
      const int set = profile->tagged_set;
      const int function = type == profile->relation_type ? exists != set :
        pc_thf_predicate_object(profile, type) &&
        (!profile->first_order || (profile->app_domain != NULL && !exists));
      if (count == PC_THF_BIND_DEPTH || type == g_th_o || (type->fun && !function) ||
          (profile->individuals && type != g_th_i) ||
          (exists && !profile->equality_free && !set && !profile->individuals) ||
          !pc_thf_shape(erased, exists ? PC_LAB_EX : PC_LAB_ALL, 2u)) {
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
      const int scalar_guard = type == profile->tagged && !profile->individuals &&
                               profile->predicate_tag == 0u;
      const int predicate_guard = profile->predicate_tag != 0u && pc_thf_direct_predicate(type, profile->app_domain);
      const int guarded = set ? scalar_guard && (exists ? negative != 1 : negative != 0) :
                                negative && (scalar_guard || predicate_guard);
      if (guarded) {
        if (!pc_thf_shape(body, exists ? PC_LAB_AND : PC_LAB_IMP, 2u)) {
          return 0;
        }
        Term guard = term_ctr_at(body, 0u);
        if (!pc_thf_shape(guard, PC_LAB_EQ, 2u)) {
          return 0;
        }
        Term tagged = term_ctr_at(guard, 0u);
        u32 label = predicate_guard ? profile->predicate_tag : profile->tag_lab;
        if (!pc_thf_shape(tagged, label, 1u) ||
            !pc_thf_bound_var(term_ctr_at(tagged, 0u), &scope[count]) ||
            !pc_thf_bound_var(term_ctr_at(guard, 1u), &scope[count])) {
          return 0;
        }
        body = term_ctr_at(body, 1u);
        scope[count].guarded = 1;
      }
      return pc_thf_match_formula(profile, typed->a, body, scope, count + 1, negative, depth + 1);
    }
    case THK_APP:
    case THK_CONST:
      return profile->bool_work != NULL
             ? pc_thf_bool_atom(profile, typed, erased, scope, count, negative, depth)
             : pc_thf_match_term(profile, typed, erased, scope, count, depth);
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
