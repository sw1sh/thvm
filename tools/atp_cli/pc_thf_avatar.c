typedef struct {
  u32 label;
  u32 arity;
  int predicate;
} PcThfAvatarSymbol;

enum { PC_ERASED_STEPS = 40960, PC_AVATAR_SYMBOLS = 1024 };
_Static_assert(PC_AVATAR_SYMBOLS >= TH_ORIGINAL_MAX_RECORDS + 4, "THF signature capacity");
_Static_assert(PC_ERASED_STEPS >= PC_THF_HELPER_STEPS, "THF replay capacity");

typedef struct {
  PcThfAvatarSymbol symbols[PC_AVATAR_SYMBOLS];
  u8                originals[PC_ERASED_STEPS];
  u8                authenticated[PC_ERASED_STEPS];
  u8                named_cnf[PC_ERASED_STEPS];
  u8                avatar[PC_ERASED_STEPS];
  u8                components[PC_ERASED_STEPS];
  int               count;
  int               erased_tff;
  int               lifted;
  int               first_order;
  int               included_source;
  int               tagged_bool;
  int               tagged_set;
  int               large_set;
  int               reflexive_value;
  int               leading_owner;
  int               nleading;
  int               has_application;
  int               abstraction_owner;
  u32               application_label;
  u32               predicate_tag;
  u32               abstraction_value;
  u32               leading_labels[PC_THF_BIND_ARITY];
  CnfSmtInts        erased_ints;
  Term              int_operands[PC_MAX_NEWSYMS];
  int               n_int_operands;
  int               witness[PC_THF_LARGE_NEWSYMS];
  u32               witness_label[PC_THF_LARGE_NEWSYMS];
  int               nwitness;
} PcThfAvatarScope;

static PcThfAvatarScope pc_thf_avatar_scope;

static const char *pc_avatar_profile(void) {
  return pc_thf_avatar_scope.erased_tff ? "erased TFF" : "THF";
}

static void pc_thf_reset_avatar(void) {
  memset(&pc_thf_avatar_scope, 0, sizeof pc_thf_avatar_scope);
  pc_thf_original_seen = 0;
  pc_thf_projected = 0;
}

static int pc_thf_avatar_prepare(const ThOriginalIndex *index,
                                   const PcThfBindingProfile *profile, u32 eq, u32 neg,
                                   const u8 *originals, const u8 *authenticated) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  scope->lifted = profile->lifted;
  scope->first_order = profile->first_order;
  for (int i = 0; i < index->count; i++) {
    const ThConst *symbol = index->records[i].constant;
    if (symbol == NULL) {
      continue;
    }
    const u32 label = pc_lookup(symbol->name);
    if (label == PC_NOT_FOUND) {
      continue;
    }
    const ThTy *type = symbol->ty;
    u32 arity = 0u;
    while (type->fun && (!profile->lifted || arity < (u32)symbol->minar)) {
      arity++;
      type = type->cod;
    }
    if (profile->lifted && (arity != (u32)symbol->minar ||
                            (type->fun && !pc_thf_predicate_object(profile, type)))) {
      scope->count = 0;
      return 0;
    }
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){label, arity, type == g_th_o};
  }
  PcThfAvatarSymbol helpers[] = {
    {profile->tag_lab, 1u, 0}, {profile->app_lab, 2u, 1}, {eq, 1u, 0}, {neg, 1u, 0}
  };
  for (int j = 0; j < 4; j++) {
    if (helpers[j].label != PC_NOT_FOUND) {
      scope->symbols[scope->count++] = helpers[j];
    }
  }
  memcpy(scope->originals, originals, (size_t)pc_nstep);
  memcpy(scope->authenticated, authenticated, (size_t)pc_nstep);
  return 1;
}

static const PcThfAvatarSymbol *pc_thf_avatar_symbol(u32 label) {
  for (int i = 0; i < pc_thf_avatar_scope.count; i++) {
    if (pc_thf_avatar_scope.symbols[i].label == label) {
      return &pc_thf_avatar_scope.symbols[i];
    }
  }
  return NULL;
}

static int pc_thf_avatar_body(Term term, int formula, int depth) {
  if (depth == PC_THF_BIND_DEPTH) {
    return 0;
  }
  if (term_tag(term) == TAG_FVR) {
    return !formula;
  }
  if (term_tag(term) != TAG_CTR) {
    return 0;
  }
  u32 label = term_ext(term);
  u32 arity = term_ctr_n(term);
  int child_formula = 0;
  switch (label) {
    case PC_LAB_TRUE:
      return pc_thf_avatar_scope.erased_tff && pc_tff_steps.n && formula && !arity;
    case PC_LAB_ALL:
      return formula && arity == 2u && term_tag(term_ctr_at(term, 0u)) == TAG_FVR &&
             pc_thf_avatar_body(term_ctr_at(term, 1u), 1, depth + 1);
    case PC_LAB_NOT:
      if (!formula || arity != 1u) {
        return 0;
      }
      child_formula = 1;
      break;
    case PC_LAB_OR:
      // A split name abbreviates a closed formula over checked symbols, so
      // a component of several literals is as conservative as a unit one.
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
    default: {
      const PcThfAvatarSymbol *symbol = pc_thf_avatar_symbol(label);
      if (symbol == NULL || symbol->predicate != formula || symbol->arity != arity) {
        return 0;
      }
      break;
    }
  }
  for (u32 j = 0u; j < arity; j++) {
    if (!pc_thf_avatar_body(term_ctr_at(term, j), child_formula, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

// A checked tuple can depend on the bound variables of its source,
// never on a split name or an unrelated witness declaration.
static int pc_thf_avatar_witness(int owner) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  const PcStep *step = &pc_steps[owner];
  const int limit = scope->large_set ? PC_THF_LARGE_NEWSYMS : PC_ERASED_NEWSYMS;
  if (!(step->erased_skolems || (scope->large_set && step->large_thf_skolems)) ||
      step->par_compound || step->n_parents != 1 ||
      step->n_ns_ann != 1 || step->n_new_syms < 1 || step->role != PC_ROLE_PLAIN ||
      step->n_new_syms > limit - scope->nwitness ||
      step->st_mask != (1u << PC_ST_ESA) || strcmp(step->rule_name, "skolemisation")) {
    return 0;
  }
  const PcStep *nnf = &pc_steps[step->par[0]];
  if (nnf->role != PC_ROLE_PLAIN || !nnf->exact_thf_inference || nnf->par_compound || nnf->n_parents != 1 ||
      nnf->n_new_syms != 0 || nnf->st_mask != (1u << PC_ST_THM) ||
      strcmp(nnf->rule_name, "nnf_transformation") != 0) {
    return 0;
  }
  const int origin_id = nnf->par[0];
  const PcStep *origin = &pc_steps[origin_id];
  const u64 before_gc = gc_count();
  if (scope->authenticated[origin_id]) {
    if (origin->role != PC_ROLE_AXIOM || origin->rule != R_INPUT) {
      return 0;
    }
  } else {
    const char *negation_why = "";
    if (!origin->exact_thf_inference || origin->par_compound || origin->n_parents != 1 ||
        origin->n_new_syms != 0 || origin->role != PC_ROLE_NEGCONJ ||
        origin->st_mask != (1u << PC_ST_CTH) || origin->rule != R_NEGCONJ ||
        !pc_thf_avatar_scope.originals[origin->par[0]] ||
        pc_steps[origin->par[0]].role != PC_ROLE_CONJ ||
        pc_check_negconj(origin, &negation_why) != PC_VALID || gc_count() != before_gc) {
      return 0;
    }
  }
  u32 labels[PC_THF_LARGE_NEWSYMS], arities[PC_THF_LARGE_NEWSYMS];
  for (int j = 0; j < step->n_new_syms; j++) {
    const char *why = "";
    u32 vars[PC_MAX_RVARS];
    int have = 0;
    u32 label = step->new_syms[j] ? pc_lookup(step->new_syms[j]) : PC_NOT_FOUND;
    if (label == PC_NOT_FOUND || pc_thf_avatar_symbol(label) ||
        pc_label_modes(step->formula, label) != 2 ||
        pc_sk_args(step->formula, label, vars, &arities[j], &have) < 0 || !have ||
        pc_sk_fresh(owner, label, 0, &why) != PC_VALID) {
      return 0;
    }
    labels[j] = label;
  }
  if (!pc_nnf_step_matches(origin->formula, nnf->formula) || gc_count() != before_gc ||
      !pc_skolem_step_matches(nnf->formula, step->formula, labels, (u32)step->n_new_syms) ||
      gc_count() != before_gc || scope->count + step->n_new_syms > PC_AVATAR_SYMBOLS) {
    return 0;
  }
  for (int j = 0; j < step->n_new_syms; j++) {
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){labels[j], arities[j], 0};
    scope->witness_label[scope->nwitness] = labels[j];
    scope->witness[scope->nwitness++] = owner;
  }
  scope->authenticated[owner] = 1u;
  pc_thf_trace("PCDBG THF AVATAR witness matched: %s\n", step->name);
  return 1;
}

static int pc_thf_witness_independent(Term body, u32 split) {
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  for (int j = 0; j < scope->nwitness; j++) {
    u32 label = scope->witness_label[j];
    if (pc_has_label(body, label) && !pc_cone_free_of(scope->witness[j], split)) {
      return 0;
    }
  }
  return 1;
}

typedef struct {
  int *owner;
  int  size;
  int  count;
} PcThfSplitNames;

// An annotation can introduce a name absent from its formula. Index
// claims separately from occurrences, retaining conflicts in either order.
static int pc_thf_index_claims(PcThfSplitNames *splits) {
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    for (int j = 0; j < step->n_new_syms; j++) {
      if (!step->new_syms[j]) {
        return 0;
      }
      int ix = pc_ix_of(pc_lookup(step->new_syms[j]));
      if (ix >= 0 && ix < splits->size) {
        int *owner = &splits->owner[ix];
        if (*owner != i + 1) {
          *owner = *owner ? -1 : i + 1;
        }
      }
    }
  }
  return 1;
}

static int pc_thf_application_claims(const PcThfSplitNames *splits) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  u32 reserved[] = {scope->application_label, scope->predicate_tag};
  for (int j = 0; j < 1 + (scope->predicate_tag != 0u); j++) {
    int label = pc_ix_of(reserved[j]);
    if (label < 0 || label >= splits->size || splits->owner[label] != 0) {
      return 0;
    }
  }
  if (scope->abstraction_owner != 0) {
    int value = pc_ix_of(scope->abstraction_value);
    if (value < 0 || value >= splits->size || splits->owner[value] != scope->abstraction_owner) {
      return 0;
    }
    int owner = scope->abstraction_owner - 1;
    scope->authenticated[owner] = 1u;
    pc_thf_trace("PCDBG THF abstraction checked: %s\n", pc_steps[owner].name);
  }
  return 1;
}

// Fresh leading predicates are available in the checked negation and in
// an authenticated conservative definition built from the same typed goal.
static int pc_thf_guarded_leading(const PcThfAvatarScope *scope) {
  return scope->nleading != 0 && scope->predicate_tag != 0u;
}

static int pc_thf_leading_scope(const PcThfSplitNames *splits) {
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  const int owner = scope->leading_owner;
  for (int j = 0; j < scope->nleading; j++) {
    int label = pc_ix_of(scope->leading_labels[j]);
    if (label < 0 || label >= splits->size || splits->owner[label] != 0) {
      return 0;
    }
  }
  u8 scoped[PC_THF_HELPER_STEPS] = {0};
  int negations = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    scoped[i] = scope->abstraction_owner == i + 1 ||
                (pc_thf_guarded_leading(scope) && scope->avatar[i]);
    if (step->rule == R_NEGCONJ && step->role == PC_ROLE_NEGCONJ &&
        step->exact_thf_inference && !step->par_compound && step->n_parents == 1 &&
        step->par[0] == owner && step->n_new_syms == 0 && step->st_mask == (1u << PC_ST_CTH)) {
      scoped[i] = 1u;
      negations++;
    }
    for (int j = 0; !scoped[i] && j < step->n_parents; j++) {
      scoped[i] = scoped[step->par[j]];
    }
    if (i == owner || scoped[i]) {
      continue;
    }
    for (int j = 0; j < scope->nleading; j++) {
      if (pc_step_has(i, scope->leading_labels[j])) {
        pc_thf_trace("PCDBG THF leading predicate scope refused: %s\n", step->name);
        return 0;
      }
    }
  }
  if (negations != 1) {
    return 0;
  }
  pc_thf_trace("PCDBG THF leading predicate claims checked: %s (%d symbols)\n",
               pc_steps[owner].name, scope->nleading);
  return 1;
}

static int pc_erased_named_cnf(int owner);

static int pc_thf_check_named_cnf(const PcThfSplitNames *splits) {
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (!step->erased_naming) {
      continue;
    }
    for (int j = 0; j < step->n_new_syms; j++) {
      int label = pc_ix_of(pc_lookup(step->new_syms[j]));
      if (label < 0 || label >= splits->size || splits->owner[label] != i + 1) {
        return 0;
      }
    }
    if (!pc_erased_named_cnf(i)) {
      pc_thf_trace("PCDBG THF named CNF refused: %s\n", step->name);
      return 0;
    }
  }
  return 1;
}

static int pc_thf_avatar_owned(const PcThfSplitNames *splits, int owner, u32 label) {
  int sym = pc_ix_of(label);
  if (sym < 0 || sym >= splits->size || splits->owner[sym] != owner + 1 ||
      pc_thf_avatar_symbol(label) != NULL) {
    return 0;
  }
  int indexed = pc_thf_avatar_scope.erased_tff && pc_occ_built &&
                label >= PC_LAB_BASE && label - PC_LAB_BASE < (u32)pc_occ_ns;
  u32 ix = label - PC_LAB_BASE;
  int start = indexed ? pc_occ_start[ix] : 0;
  int end = indexed ? pc_occ_start[ix + 1u] : pc_nstep;
  for (int k = start; k < end; k++) {
    const PcStep *step = &pc_steps[indexed ? pc_occ_rec[k] : k];
    if (!pc_label_const_only(step->formula, label) || (pc_label_modes(step->formula, label) & 2)) {
      return 0;
    }
  }
  return 1;
}

// Removing sort tags can simplify a lifted component to true.
static int pc_lifted_true_definition(Term definition, Term *atom) {
  PcFoldDef def;
  if (!pc_thf_avatar_scope.erased_tff || !pc_tff_steps.n ||
      !pc_avatar_definition(definition, &def) || !pc_is_true(def.body)) {
    return 0;
  }
  *atom = def.atom;
  return 1;
}

static int pc_thf_preflight_avatar(PcThfSplitNames *splits) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  int limit = scope->erased_tff ? PC_ERASED_STEPS : PC_THF_HELPER_STEPS;
  if (scope->count == 0 || pc_nstep > limit || pc_dangling || pc_nskipped != 0 ||
      !pc_thf_index_claims(splits)) {
    return 0;
  }
  if ((scope->has_application && !pc_thf_application_claims(splits)) ||
      (scope->nleading != 0 && !pc_thf_guarded_leading(scope) && !pc_thf_leading_scope(splits))) {
    return 0;
  }
  const u64 before_gc = gc_count();
  if (!scope->erased_tff) {
    for (int i = 0; i < pc_nstep; i++) {
      if (pc_steps[i].ns_kind == PC_NS_SKOLEM && !pc_thf_avatar_witness(i)) {
        pc_thf_trace("PCDBG THF AVATAR witness refused: %s\n", pc_steps[i].name);
        return 0;
      }
    }
  }
  if (gc_count() != before_gc) {
    return 0;
  }
  if (scope->included_source && (!pc_thf_check_named_cnf(splits) || gc_count() != before_gc)) {
    return 0;
  }
  int definitions = 0;
  int confirmed = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (!step->avatar_definition) {
      continue;
    }
    definitions++;
    const u32 label = step->n_new_syms == 1 && step->new_syms[0] != NULL
                    ? pc_lookup(step->new_syms[0]) : PC_NOT_FOUND;
    PcFoldDef def;
    if (label == PC_NOT_FOUND ||
        !step->exact_avatar_definition || step->open_fof ||
        !pc_avatar_definition(step->formula, &def) || def.L != label ||
        !pc_thf_avatar_owned(splits, i, label) ||
        !pc_thf_avatar_body(def.body, 1, 0) || !pc_thf_witness_independent(def.body, label)) {
      pc_thf_trace("PCDBG %s AVATAR definition refused: %s\n", pc_avatar_profile(), step->name);
      continue;
    }
    scope->avatar[i] = 1u;
    scope->authenticated[i] = 1u;
    confirmed++;
  }
  pc_thf_trace("PCDBG %s AVATAR definition shapes matched=%d claims=%d\n",
               pc_avatar_profile(), confirmed, definitions);

  if (pc_thf_guarded_leading(scope) && (confirmed != definitions || !pc_thf_leading_scope(splits))) {
    return 0;
  }
  int components = 0;
  int checked = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (strcmp(step->rule_name, "avatar_component_clause") != 0) {
      continue;
    }
    components++;
    int matched = 0;
    if (!step->par_compound && step->n_parents == 1 &&
        step->st_mask == (1u << PC_ST_THM) && scope->avatar[step->par[0]]) {
      Term definition = pc_steps[step->par[0]].formula;
      Term atom;
      matched = pc_is_true(step->formula) ? pc_lifted_true_definition(definition, &atom)
                                          : pc_avatar_component_matches(definition, step->formula);
    }
    if (gc_count() != before_gc) {
      return 0;
    }
    if (!matched) {
      pc_thf_trace("PCDBG %s AVATAR component refused: %s\n", pc_avatar_profile(), step->name);
      continue;
    }
    scope->components[i] = 1u;
    checked++;
  }
  pc_thf_trace("PCDBG %s AVATAR component shapes matched=%d claims=%d\n",
               pc_avatar_profile(), checked, components);
  splits->count = confirmed;
  return confirmed == definitions && checked == components;
}
