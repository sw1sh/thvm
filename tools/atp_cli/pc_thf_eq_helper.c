enum { PC_THF_HELPER_STEPS = 512, PC_THF_HELPER_NODES = 32768 };

static int pc_thf_is_var(Term term, Term bound) {
  return term_tag(term) == TAG_FVR && term_ext(term) == term_ext(bound);
}

static int pc_thf_helper_endpoint(Term term, u32 label, Term bound) {
  return pc_thf_shape(term, label, 1u) && pc_thf_is_var(term_ctr_at(term, 0u), bound);
}

static Term pc_thf_comprehension_matrix(Term term, Term *outer, Term *inner) {
  if (!pc_thf_shape(term, PC_LAB_ALL, 2u)) {
    return 0;
  }
  *outer = term_ctr_at(term, 0u);
  Term all = term_ctr_at(term, 1u);
  if (term_tag(*outer) != TAG_FVR || !pc_thf_shape(all, PC_LAB_ALL, 2u)) {
    return 0;
  }
  *inner = term_ctr_at(all, 0u);
  Term body = term_ctr_at(all, 1u);
  if (term_tag(*inner) != TAG_FVR || term_ext(*inner) == term_ext(*outer) ||
      !pc_thf_shape(body, PC_LAB_IFF, 2u)) {
    return 0;
  }
  return body;
}

static int pc_thf_constructor_application(const PcThfBindingProfile *profile, u32 constructor,
                                           Term application, Term first, Term argument) {
  return pc_thf_shape(application, profile->app_lab, 2u) &&
         pc_thf_helper_endpoint(term_ctr_at(application, 0u), constructor, first) &&
         pc_thf_is_var(term_ctr_at(application, 1u), argument);
}

// The equality constructor denotes lambda X. X = Y. The model
// extension compares the embedded Nat endpoints through tag.
static int pc_thf_eq_helper_shape(const PcThfBindingProfile *profile, u32 constructor, Term term) {
  Term y;
  Term x;
  Term body = pc_thf_comprehension_matrix(term, &y, &x);
  if (body == 0 || !pc_thf_constructor_application(profile, constructor,
                                                     term_ctr_at(body, 0u), y, x)) {
    return 0;
  }
  Term equality = term_ctr_at(body, 1u);
  return pc_thf_shape(equality, PC_LAB_EQ, 2u) &&
         pc_thf_helper_endpoint(term_ctr_at(equality, 0u), profile->tag_lab, x) &&
         pc_thf_helper_endpoint(term_ctr_at(equality, 1u), profile->tag_lab, y);
}

// The negation constructor denotes lambda X. not (P X).
static int pc_thf_negation_helper_shape(const PcThfBindingProfile *profile, u32 constructor,
                                        Term term) {
  Term p;
  Term x;
  Term body = pc_thf_comprehension_matrix(term, &p, &x);
  if (body == 0 || !pc_thf_constructor_application(profile, constructor,
                                                     term_ctr_at(body, 0u), p, x)) {
    return 0;
  }
  Term negation = term_ctr_at(body, 1u);
  if (!pc_thf_shape(negation, PC_LAB_NOT, 1u)) {
    return 0;
  }
  Term application = term_ctr_at(negation, 0u);
  return pc_thf_shape(application, profile->app_lab, 2u) &&
         pc_thf_is_var(term_ctr_at(application, 0u), p) &&
         pc_thf_is_var(term_ctr_at(application, 1u), x);
}

static int pc_thf_reserved_tree(const PcThfBindingProfile *profile, u32 constructor,
                                Term term, int formula, int depth, int *remaining) {
  if (depth == PC_THF_BIND_DEPTH || *remaining == 0) {
    return 0;
  }
  (*remaining)--;
  if (term_tag(term) == TAG_FVR) {
    return !formula;
  }
  if (term_tag(term) != TAG_CTR) {
    return 0;
  }
  const u32 label = term_ext(term);
  const u32 arity = term_ctr_n(term);
  if ((label == profile->app_lab && (!formula || arity != 2u)) ||
      ((label == profile->tag_lab || label == constructor) && (formula || arity != 1u))) {
    return 0;
  }
  int child_formula = 0;
  switch (label) {
    case PC_LAB_ALL:
    case PC_LAB_EX:
      return formula && arity == 2u && term_tag(term_ctr_at(term, 0u)) == TAG_FVR &&
             pc_thf_reserved_tree(profile, constructor, term_ctr_at(term, 1u), 1,
                                    depth + 1, remaining);
    case PC_LAB_NOT:
      if (!formula || arity != 1u) {
        return 0;
      }
      child_formula = 1;
      break;
    case PC_LAB_AND:
    case PC_LAB_OR:
    case PC_LAB_IMP:
    case PC_LAB_IFF:
      if (!formula || arity != 2u) {
        return 0;
      }
      child_formula = 1;
      break;
    case PC_LAB_EQ:
      if (!formula || arity != 2u) {
        return 0;
      }
      break;
    case PC_LAB_TRUE:
    case PC_LAB_FALSE:
      return formula && arity == 0u;
    default:
      break;
  }
  for (u32 j = 0u; j < arity; j++) {
    if (!pc_thf_reserved_tree(profile, constructor, term_ctr_at(term, j), child_formula,
                              depth + 1, remaining)) {
      return 0;
    }
  }
  return 1;
}
