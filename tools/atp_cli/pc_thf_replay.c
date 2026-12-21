static int pc_thf_is_split(const PcThfSplitNames *splits, u32 label) {
  int ix = pc_ix_of(label);
  if (ix < 0 || ix >= splits->size) {
    return 0;
  }
  int owner = splits->owner[ix];
  return owner > 0 && pc_thf_avatar_scope.avatar[owner - 1];
}

// Every user label keeps one argument count and function/predicate role
// throughout the certificate. No user-defined symbol is added by an
// entailment step; the witness functions and the naming predicates
// have already been checked independently.
static int pc_thf_signature_tree(const PcThfSplitNames *splits, Term term, int formula,
                                  int depth, int *remaining) {
  int limit = PC_THF_BIND_DEPTH;
  if (pc_thf_avatar_scope.erased_tff) {
    limit = 640;
  } else if (pc_thf_avatar_scope.large_set) {
    limit = PC_THF_LARGE_SET_DEPTH;
  }
  // A prenex record may list the variables from hundreds of clauses.
  // Charge the prefix to the node budget without growing the C stack.
  if (!depth && formula && (pc_thf_avatar_scope.erased_tff || pc_thf_avatar_scope.tagged_set)) {
    u32 count = 0;
    while (term_tag(term) == TAG_CTR && term_ext(term) == PC_LAB_ALL) {
      if (*remaining == 0 || count++ == PC_MAX_RVARS ||
          term_ctr_n(term) != 2u || term_tag(term_ctr_at(term, 0u)) != TAG_FVR) {
        return 0;
      }
      (*remaining)--;
      term = term_ctr_at(term, 1u);
    }
  }
  if (depth == limit || *remaining == 0) {
    return 0;
  }
  (*remaining)--;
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
    case PC_LAB_ALL:
    case PC_LAB_EX:
      return formula && arity == 2u && term_tag(term_ctr_at(term, 0u)) == TAG_FVR &&
             pc_thf_signature_tree(splits, term_ctr_at(term, 1u), 1, depth + 1, remaining);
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
    default: {
      if (pc_thf_is_split(splits, label)) {
        return formula && arity == 0u;
      }
      const PcThfAvatarSymbol *symbol = pc_thf_avatar_symbol(label);
      if (symbol == NULL || symbol->predicate != formula || symbol->arity != arity) {
        return 0;
      }
      break;
    }
  }
  for (u32 j = 0u; j < arity; j++) {
    if (!pc_thf_signature_tree(splits, term_ctr_at(term, j), child_formula, depth + 1, remaining)) {
      return 0;
    }
  }
  return 1;
}

static int pc_thf_split_clause(const PcThfSplitNames *splits, Term formula) {
  Term lits[PC_SUP_LITS];
  int count = 0;
  if (!pc_clause_lits(formula, lits, &count) || count == 0) {
    return 0;
  }
  for (int j = 0; j < count; j++) {
    int neg;
    Term atom = pc_lit_atom(lits[j], &neg);
    if (term_ctr_n(atom) != 0u || !pc_thf_is_split(splits, term_ext(atom))) {
      return 0;
    }
  }
  return 1;
}

// The component can be one of two separately named opposite units.
// In that case the positive names cover both truth values of the atom.
static int pc_erased_complementary_split(const PcStep *step) {
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  if (!scope->erased_tff || step->n_parents != 3 || !scope->components[step->par[0]] ||
      !scope->avatar[step->par[1]] || !scope->avatar[step->par[2]]) {
    return 0;
  }
  const PcStep *component = &pc_steps[step->par[0]];
  if (component->par[0] != step->par[1] && component->par[0] != step->par[2]) {
    return 0;
  }
  Term names[PC_SUP_LITS];
  int n = 0;
  if (!pc_clause_lits(step->formula, names, &n) || n != 2) {
    return 0;
  }
  Term atoms[2];
  int signs[2];
  for (int j = 0; j < 2; j++) {
    PcFoldDef def;
    if (!pc_avatar_definition(pc_steps[step->par[j + 1]].formula, &def) ||
        term_ext(names[j]) != def.L || pc_max_var(def.body)) {
      return 0;
    }
    Term lits[PC_SUP_LITS];
    int count = 0;
    if (!pc_clause_lits(def.body, lits, &count) || count != 1) {
      return 0;
    }
    atoms[j] = pc_lit_atom(lits[0], &signs[j]);
  }
  return signs[0] != signs[1] && term_eq_struct(atoms[0], atoms[1]);
}

__extension__ typedef unsigned __int128 PcSplitMask;

// At a propagation fixed point, split on one still-open literal. Both
// branches must close within the shared node budget.
static int pc_erased_conflict(const PcSplitMask *positive, const PcSplitMask *negative, int count,
                              PcSplitMask yes, PcSplitMask no, int *remaining) {
  if (*remaining == 0) {
    return 0;
  }
  (*remaining)--;
  for (;;) {
    PcSplitMask before = yes | no;
    PcSplitMask pivot = 0u;
    for (int i = 0; i < count; i++) {
      if ((positive[i] & yes) || (negative[i] & no) || (positive[i] & negative[i])) {
        continue;
      }
      PcSplitMask open = (positive[i] | negative[i]) & ~(yes | no);
      if (!open) {
        return 1;
      }
      if (open & (open - 1u)) {
        if (!pivot) {
          pivot = open & (0u - open);
        }
        continue;
      }
      yes |= positive[i] & open;
      no |= negative[i] & open;
    }
    if ((yes | no) == before) {
      return pivot && pc_erased_conflict(positive, negative, count, yes | pivot, no, remaining) &&
             pc_erased_conflict(positive, negative, count, yes, no | pivot, remaining);
    }
  }
}

// Rebuild the Boolean problem solely from cited, authenticated clauses.
// A satisfiable or incomplete CDCL result never establishes a conflict.
static int pc_avatar_cdcl_conflict(const PcThfSplitNames *splits, const PcStep *step) {
  PcProp *p = calloc(1u, sizeof *p);
  if (!p) {
    return 0;
  }
  int valid = 0;
  for (int i = 0; i < step->n_parents; i++) {
    const PcStep *parent = &pc_steps[step->par[i]];
    int mark = p->nl, taut = 0;
    if ((strcmp(parent->rule_name, "avatar_split_clause") != 0 &&
         strcmp(parent->rule_name, "avatar_contradiction_clause") != 0) ||
        !pc_thf_split_clause(splits, parent->formula) ||
        !pc_prop_clause(p, parent->formula, 0, &taut) || taut ||
        !pc_prop_close(p, mark)) {
      goto done;
    }
  }
  p->start[p->nc] = p->nl;
  if (p->abstracted) {
    goto done;
  }
  int result = pc_prop_cdcl(p, 4096u);
  pc_thf_trace("PCDBG %s Boolean CDCL clauses=%d names=%d result=%d\n",
               pc_avatar_profile(), p->nc, p->nv, result);
  valid = result == 0;
  if (valid) {
    pc_thf_trace("PCDBG %s AVATAR final conflict checked: %d clauses over %d names (CDCL)\n",
                 pc_avatar_profile(), p->nc, p->nv);
  }
done:
  free(p);
  return valid;
}

// Check only cited clauses over authenticated split names.
static int pc_thf_final_conflict(const PcThfSplitNames *splits, const PcStep *step) {
  enum { EXHAUSTIVE_NAMES = 12, MAX_CLOSING_NAMES = 8 * sizeof(PcSplitMask),
         MAX_CLOSING_CLAUSES = 128 };
  u32 names[MAX_CLOSING_NAMES];
  PcSplitMask positive[MAX_CLOSING_CLAUSES] = {0};
  PcSplitMask negative[MAX_CLOSING_CLAUSES] = {0};
  u32 n = 0u;
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  int ordinary = !scope->erased_tff && !scope->lifted;
  int limit = scope->erased_tff ? PC_ERASED_CLOSE_LIMIT :
              (ordinary || scope->tagged_bool) ? MAX_CLOSING_CLAUSES : 32;
  if (step->n_parents < 1 || step->n_parents > limit) {
    return 0;
  }
  if (pc_thf_avatar_scope.erased_tff &&
      (step->n_parents > MAX_CLOSING_CLAUSES || splits->count > (int)MAX_CLOSING_NAMES)) {
    return pc_avatar_cdcl_conflict(splits, step);
  }
  for (int i = 0; i < step->n_parents; i++) {
    const PcStep *parent = &pc_steps[step->par[i]];
    Term lits[PC_SUP_LITS];
    int count = 0;
    if ((strcmp(parent->rule_name, "avatar_split_clause") != 0 &&
         strcmp(parent->rule_name, "avatar_contradiction_clause") != 0) ||
        !pc_clause_lits(parent->formula, lits, &count) || count == 0) {
      return 0;
    }
    for (int j = 0; j < count; j++) {
      int neg;
      Term atom = pc_lit_atom(lits[j], &neg);
      u32 label = term_ext(atom);
      if (term_ctr_n(atom) != 0u || !pc_thf_is_split(splits, label)) {
        return 0;
      }
      u32 k = 0u;
      while (k < n && names[k] != label) {
        k++;
      }
      if (k == n) {
        if (n == MAX_CLOSING_NAMES) {
          return 0;
        }
        names[n++] = label;
      }
      if (neg) {
        negative[i] |= (PcSplitMask)1 << k;
      } else {
        positive[i] |= (PcSplitMask)1 << k;
      }
    }
  }
  if (n > EXHAUSTIVE_NAMES) {
    if (ordinary || scope->tagged_bool || pc_thf_guarded_leading(scope)) {
      return pc_avatar_cdcl_conflict(splits, step);
    }
    int remaining = 4096;
    if (!pc_erased_conflict(positive, negative, step->n_parents, 0u, 0u, &remaining)) {
      return 0;
    }
    pc_thf_trace("PCDBG %s Boolean search nodes=%d\n", pc_avatar_profile(), 4096 - remaining);
  } else {
    for (u64 assignment = 0u; assignment < (1ull << n); assignment++) {
      int i = 0;
      while (i < step->n_parents && ((positive[i] & assignment) || (negative[i] & ~assignment))) {
        i++;
      }
      if (i == step->n_parents) {
        return 0;
      }
    }
  }
  pc_thf_trace("PCDBG %s AVATAR final conflict checked: %d clauses over %u names\n",
               pc_avatar_profile(), step->n_parents, n);
  return 1;
}

static int pc_erased_theory(const PcStep *step);
static int pc_erased_deduplicate(Term parent, Term conclusion);
static int pc_erased_fold(const PcStep *step);
static int pc_erased_demodulate(const PcStep *step);

// A universal axiom may bind more variables inside each conjunct.
static int pc_erased_axiom_clause(Term parent, Term clause) {
  Term body = pc_strip_forall(parent);
  if (fol_is_and(body)) {
    return pc_erased_axiom_clause(term_ctr_at(body, 0), clause) ||
           pc_erased_axiom_clause(term_ctr_at(body, 1), clause);
  }
  if (pc_cnf_step_matches(body, clause)) {
    return 1;
  }
  if (!pc_has_quant(body)) {
    return 0;
  }
  // An existential under a negative antecedent becomes universal.
  // Rectify the nested scopes before clause comparison, without witnesses.
  u64 mark = HEAP_NEXT;
  u32 saved_next = g_fol_skolem_next;
  u8 saved_out = g_fol_sk_out;
  int matches = 0;
  Term normal = fol_nnf_bounded(pc_close(parent), 65536u);
  if (normal) {
    fol_reset_skolem();
    Term matrix = fol_skolemize(normal);
    matches = !g_fol_sk_out && !g_fol_skolem_next &&
              pc_clause_variant(pc_strip_forall(matrix), pc_strip_forall(clause));
  }
  g_fol_skolem_next = saved_next;
  g_fol_sk_out = saved_out;
  HEAP_NEXT = mark;
  return matches;
}

// One predicate factor inside a single clause. The first unequal arguments
// must give a single acyclic binding. Keep the same variable bank for both
// literals and apply the binding to every survivor, including side literals.
static int pc_thf_predicate_factor(Term parent, Term conclusion) {
  Term lits[PC_SUP_LITS], after[PC_SUP_LITS];
  int n = 0, m = 0;
  u32 vars[32], nvars = 0u, budget = 512u;
  if (!pc_clause_lits(parent, lits, &n) || n < 2 || n > 8 ||
      !pc_clause_lits(conclusion, after, &m) || m != n - 1 ||
      pc_max_var(parent) > REWRITE_MAX_VAR || pc_max_var(conclusion) > REWRITE_MAX_VAR ||
      !pc_term_vars(parent, vars, &nvars, 32u, 0u, &budget)) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    int neg;
    Term a = pc_lit_atom(lits[i], &neg);
    const PcThfAvatarSymbol *sym = pc_thf_avatar_symbol(term_ext(a));
    if (!sym || !sym->predicate || !sym->arity) {
      continue;
    }
    for (int j = i + 1; j < n; j++) {
      int other;
      Term b = pc_lit_atom(lits[j], &other);
      if (neg != other || term_ext(a) != term_ext(b) || term_ctr_n(a) != term_ctr_n(b)) {
        continue;
      }
      u32 arg = 0u;
      while (arg < term_ctr_n(a) && term_eq_struct(term_ctr_at(a, arg), term_ctr_at(b, arg))) {
        arg++;
      }
      if (arg == term_ctr_n(a)) {
        continue;
      }
      Term x = term_ctr_at(a, arg), y = term_ctr_at(b, arg);
      RewriteSubst sub = {{0}};
      if ((term_tag(x) != TAG_FVR && term_tag(y) != TAG_FVR) || !thvm_unify(x, y, &sub) ||
          !term_eq_struct(thvm_subst_apply(a, &sub), thvm_subst_apply(b, &sub))) {
        continue;
      }
      Term result = 0;
      for (int k = 0; k < n; k++) {
        if (k != j) {
          Term lit = thvm_subst_apply(lits[k], &sub);
          result = result ? fol_mk_or(result, lit) : lit;
        }
      }
      if (pc_clause_variant(result, conclusion)) {
        return 1;
      }
    }
  }
  return 0;
}

#include "pc_thf_clause.c"

static int pc_native_avatar_step(int i, const PcThfSplitNames *splits, const char **why) {
  const PcStep *step = &pc_steps[i];
  const char *rule = step->rule_name;
  const int count = step->n_parents;
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  if (scope->erased_tff && step->erased_theory) {
    *why = "theory consequence or evaluation failed";
    return pc_erased_theory(step);
  }
  if (scope->named_cnf[i]) {
    return 1;
  }
  if (step->erased_skolems || (scope->large_set && step->large_thf_skolems) ||
      (scope->erased_tff && step->erased_fof_fold)) {
    return scope->authenticated[i];
  }
  if (step->rule == R_INPUT) {
    *why = "original or introduced record lacks authentication";
    return scope->authenticated[i];
  }
  *why = "unsupported inference or attribution";
  if (!step->exact_thf_inference || step->par_compound || count == 0) {
    return 0;
  }
  const int negates_goal = strcmp(rule, "negated_conjecture") == 0;
  if (step->role == PC_ROLE_CONJ || (step->role == PC_ROLE_NEGCONJ && !negates_goal)) {
    *why = "derived conjecture role requires the checked negation rule";
    return 0;
  }
  for (int j = 0; j < count; j++) {
    if (pc_steps[step->par[j]].role == PC_ROLE_CONJ && !negates_goal) {
      *why = "positive conjecture cited outside the checked negation rule";
      return 0;
    }
  }
  Term first = pc_steps[step->par[0]].formula;
  if (negates_goal) {
    return count == 1 && step->n_new_syms == 0 && step->st_mask == (1u << PC_ST_CTH) &&
           step->role == PC_ROLE_NEGCONJ && scope->originals[step->par[0]] &&
           pc_steps[step->par[0]].role == PC_ROLE_CONJ &&
           (scope->erased_tff ? pc_check_negconj(step, why) == PC_VALID
                              : pc_alpha_eq(fol_mk_not(first), step->formula));
  }
  if (strcmp(rule, "skolemisation") == 0) {
    if (count != 1 || step->st_mask != (1u << PC_ST_ESA)) {
      return 0;
    }
    *why = "Skolem witness or prenex transformation is unverified";
    return step->n_new_syms == 0 && pc_prenex_step_matches(first, step->formula);
  }
  if (step->n_new_syms != 0) {
    return 0;
  }
  if (strcmp(rule, "cnf_transformation") == 0) {
    *why = "conclusion is not a distributed clause of its parent";
    if (scope->erased_tff && pc_tff_steps.n && pc_is_true(step->formula)) {
      return count == 1 && step->st_mask == (1u << PC_ST_ESA) &&
             scope->authenticated[step->par[0]] && pc_steps[step->par[0]].erased_skolems;
    }
    int axiom = scope->erased_tff && pc_tff_steps.n && count == 1 && scope->originals[step->par[0]] &&
                pc_steps[step->par[0]].role == PC_ROLE_AXIOM;
    if (axiom) {
      return step->st_mask == (1u << PC_ST_THM) && pc_erased_axiom_clause(first, step->formula);
    }
    return count == 1 && step->st_mask == (1u << PC_ST_ESA) &&
           pc_cnf_step_matches(first, step->formula);
  }
  if (step->st_mask != (1u << PC_ST_THM)) {
    return 0;
  }
  if (!scope->erased_tff && !strcmp(rule, "factoring")) {
    *why = "expected one same-sign predicate factor of the cited clause";
    const PcStep *parent = &pc_steps[step->par[0]];
    return count == 1 && parent->role == PC_ROLE_PLAIN && step->role == PC_ROLE_PLAIN &&
           parent->erased_record && step->erased_record &&
           (!strcmp(parent->rule_name, "cnf_transformation") || pc_thf_guarded_leading(scope)) &&
           pc_thf_predicate_factor(first, step->formula);
  }
  if (scope->erased_tff && pc_tff_steps.n && strcmp(rule, "factoring") == 0) {
    *why = "expected exact repeated ground literals in the cited resolvent";
    const PcStep *parent = &pc_steps[step->par[0]];
    return count == 1 && parent->role == PC_ROLE_PLAIN && step->role == PC_ROLE_PLAIN &&
           !strcmp(parent->rule_name, "resolution") && !pc_max_var(first) &&
           pc_erased_deduplicate(first, step->formula);
  }
  if (scope->erased_tff && strcmp(rule, "duplicate_literal_removal") == 0) {
    *why = "expected the parent clause with exact duplicates removed";
    if (count > 1) {
      return pc_erased_fold(step);
    }
    return pc_steps[step->par[0]].role == PC_ROLE_PLAIN && step->role == PC_ROLE_PLAIN &&
           pc_erased_deduplicate(first, step->formula);
  }
  if (scope->erased_tff && strcmp(rule, "unused_predicate_definition_removal") == 0) {
    *why = "implication is not a half of the original equivalence";
    return count == 1 && scope->originals[step->par[0]] &&
           pc_steps[step->par[0]].role == PC_ROLE_AXIOM && pc_definition_half(first, step->formula);
  }
  if (scope->erased_tff && (strcmp(rule, "function_definition") == 0 ||
                            strcmp(rule, "function_definition_unfolding") == 0 ||
                            strcmp(rule, "definition_folding") == 0)) {
    *why = "ground definition or cited substitution does not match";
    return pc_erased_fold(step);
  }
  if (strcmp(rule, "nnf_transformation") == 0) {
    *why = "conclusion is not the scope-preserving normal form";
    return count == 1 && pc_nnf_step_matches(first, step->formula);
  }
  if (strcmp(rule, "avatar_component_clause") == 0) {
    *why = "component is not supported by its named definition";
    return scope->components[i];
  }
  if (strcmp(rule, "avatar_split_clause") == 0) {
    Term parents[32];
    if (count < 2 || count > (int)(sizeof parents / sizeof parents[0])) {
      return 0;
    }
    int source_count = 0, source = -1;
    for (int j = 0; j < count; j++) {
      int p = step->par[j];
      parents[j] = pc_steps[p].formula;
      if (!scope->avatar[p]) {
        source = j;
        source_count++;
        if (pc_steps[p].rule == R_INPUT) {
          return 0;
        }
      }
    }
    *why = "split is not supported by its named definitions and source clause";
    if (source_count == 1 && count == 2 && pc_is_true(parents[source])) {
      Term atom;
      return pc_lifted_true_definition(parents[1 - source], &atom) &&
             term_eq_struct(atom, step->formula);
    }
    return source_count == 1 && pc_thf_split_clause(splits, step->formula) &&
           (pc_avatar_split_matches(parents, count, step->formula) ||
            pc_erased_complementary_split(step));
  }
  if (strcmp(rule, "avatar_sat_refutation") == 0) {
    if (i != pc_nstep - 1 || !pc_is_false(step->formula)) {
      return 0;
    }
    *why = "cited AVATAR clauses do not establish a bounded Boolean contradiction";
    return pc_thf_final_conflict(splits, step);
  }
  if (strcmp(rule, "avatar_contradiction_clause") == 0) {
    if (!scope->erased_tff) {
      *why = "expected the exact conflict guards or the negation of the cited component";
      return pc_thf_contradiction(splits, step);
    }
    if (count == 1) {
      return pc_thf_split_clause(splits, step->formula) && pc_check_entail(step, why) == PC_VALID;
    }
    // Project the conflict through its checked naming equivalence.
    return count == 2 && (scope->avatar[step->par[0]] != scope->avatar[step->par[1]]) &&
           pc_check_entail(step, why) == PC_VALID;
  }
  if ((scope->erased_tff || scope->first_order) &&
      i == pc_nstep - 1 && strcmp(rule, "resolution") == 0) {
    *why = "closing resolution requires two complementary unifiable units";
    if (count != 2 || step->role != PC_ROLE_PLAIN) {
      return 0;
    }
    Term units[2];
    for (int j = 0; j < 2; j++) {
      const PcStep *parent = &pc_steps[step->par[j]];
      Term lits[PC_SUP_LITS];
      int n = 0;
      if (parent->role != PC_ROLE_PLAIN || pc_max_var(parent->formula) > REWRITE_MAX_VAR / 2 ||
          !pc_clause_lits(parent->formula, lits, &n) || n != 1) {
        return 0;
      }
      if (splits->count != 0) {
        PcGuardSplit clause = {0};
        if (!pc_thf_clause(splits, parent, &clause) || clause.ng != 0 || clause.nl != 1) {
          return 0;
        }
      }
      units[j] = lits[0];
    }
    return pc_clause_res(units, 1, units + 1, 1, NULL, 0) == PC_VALID;
  }
  if (!scope->erased_tff) {
    *why = "clausal inference or inherited split assumptions do not match";
    return pc_thf_infer_clause(splits, step);
  }
  // Superposition into a projected fixed-point guard leaves the
  // equality unchanged and adds exactly the component's assumption.
  if (scope->erased_tff && pc_tff_steps.n && count == 2 && !strcmp(rule, "superposition") &&
      pc_is_true(pc_steps[step->par[1]].formula)) {
    int pivot = step->par[1];
    Term guard, lits[PC_SUP_LITS];
    int n = 0;
    if (!pc_clause_lits(first, lits, &n)) {
      return 0;
    }
    int equalities = 0;
    for (int j = 0; j < n; j++) {
      equalities += term_ext(lits[j]) == PC_LAB_EQ;
    }
    return equalities == 1 && scope->components[pivot] &&
           pc_lifted_true_definition(pc_steps[pc_steps[pivot].par[0]].formula, &guard) &&
           pc_clause_variant(fol_mk_or(first, fol_mk_not(guard)), step->formula);
  }
  if (scope->erased_tff && count == 2 && strcmp(rule, "demodulation") == 0 &&
      pc_erased_demodulate(step)) {
    return 1;
  }
  if ((count == 2 && (strcmp(rule, "resolution") == 0 || strcmp(rule, "superposition") == 0 ||
                      strcmp(rule, "demodulation") == 0)) ||
      (count == 1 && (strcmp(rule, "equality_resolution") == 0 ||
                      (scope->erased_tff && strcmp(rule, "equality_resolution_with_deletion") == 0)))) {
    return pc_check_entail(step, why) == PC_VALID;
  }
  return 0;
}

static int pc_thf_replay_indexed(PcThfSplitNames *splits) {
  const u64 proof_gc = gc_count();
  if (!pc_thf_preflight_avatar(splits) || gc_count() != proof_gc) {
    return 0;
  }

  int remaining = pc_thf_avatar_scope.erased_tff ? 524288 : PC_THF_HELPER_NODES;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (pc_find(step->name) != i || step->open_fof ||
        ((pc_thf_avatar_scope.lifted || pc_thf_avatar_scope.first_order) && !step->erased_record) ||
        !pc_thf_signature_tree(splits, step->formula, 1, 0, &remaining)) {
      pc_thf_trace("PCDBG %s native replay refused record: %s\n", pc_avatar_profile(), step->name);
      return 0;
    }
  }

  const PcStep *root = &pc_steps[pc_nstep - 1];
  const int reflexive = pc_thf_avatar_scope.reflexive_value;
  int direct = (pc_thf_avatar_scope.erased_tff || reflexive) && splits->count == 0 &&
               strcmp(root->rule_name, "equality_resolution") == 0;
  if (reflexive && !direct) {
    return 0;
  }
  if (direct) {
    Term left, right;
    int neg;
    if (root->n_parents != 1 || root->role != PC_ROLE_PLAIN ||
        pc_steps[root->par[0]].role != PC_ROLE_PLAIN ||
        !pc_plain_eq(pc_lit_atom(pc_steps[root->par[0]].formula, &neg), &left, &right) ||
        !neg || !kbo_eq(left, right)) {
      return 0;
    }
    if (reflexive && !pc_thf_shape(left, pc_thf_avatar_scope.symbols[0].label, 0u)) {
      return 0;
    }
  }
  int units = (pc_thf_avatar_scope.first_order ||
               (pc_thf_avatar_scope.erased_tff && splits->count == 0)) &&
              strcmp(root->rule_name, "resolution") == 0;
  if (!pc_is_false(root->formula) ||
      (!direct && !units && strcmp(root->rule_name, "avatar_sat_refutation") != 0)) {
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    if (g_pc_deadline > 0.0 && pc_wall_now() >= g_pc_deadline) {
      return 0;
    }
    const u64 mark = thvm_atp_heap_checkpoint();
    const char *why = "";
    pc_refute_clock = 0.0;
    pc_refute_steps = 0u;
    g_pc_cur_idx = i;
    const int valid = pc_native_avatar_step(i, splits, &why);
    g_pc_cur_idx = -1;
    if (gc_count() != proof_gc) {
      // The integer authentication table is bound to this parse. A
      // relocation or reparse needs to reconstruct it before any verdict.
      return 0;
    }
    thvm_atp_heap_reset(mark);
    if (pc_thf_avatar_scope.erased_tff) {
      const PcStep *step = &pc_steps[i];
      const char *rule = step->introduced ? "introduced" :
                         step->exact_fof_file ? "file" : step->rule_name;
      pc_thf_trace("PCDBG erased TFF step=%s rule=%s verdict=%s\n",
                   step->name, rule, valid ? "VALID" : "UNKNOWN");
    }
    if (!valid) {
      pc_thf_trace("PCDBG %s native replay refused: %s (%s)\n", pc_avatar_profile(),
                   pc_steps[i].name, why);
      return 0;
    }
  }
  pc_thf_trace("PCDBG %s verified: %d records\n",
               pc_thf_avatar_scope.erased_tff ? "erased TFF" : "THF native replay", pc_nstep);
  return 1;
}

static int pc_native_avatar_replay(void) {
  int limit = pc_thf_avatar_scope.erased_tff ? PC_ERASED_STEPS : PC_THF_HELPER_STEPS;
  if (pc_nstep == 0 || pc_nstep > limit || pc_nskipped != 0 || pc_dangling ||
      !pc_topo || pc_tff_seen != pc_thf_avatar_scope.erased_tff ||
      pc_prob_state != 1 || pc_thf_avatar_scope.count == 0 ||
      (!pc_prob_direct_text && !(pc_thf_avatar_scope.erased_tff && pc_prob_full_tff &&
                                 !pc_prob_unparsed && !pc_tff_steps.n))) {
    return 0;
  }
  PcThfSplitNames splits = {.size = pc_nsyms};
  splits.owner = calloc((size_t)splits.size + 1u, sizeof *splits.owner);
  if (!splits.owner) {
    return 0;
  }
  int valid = pc_thf_replay_indexed(&splits);
  free(splits.owner);
  return valid;
}

static int pc_thf_native_replay(void) {
  return !pc_thf_avatar_scope.erased_tff && pc_native_avatar_replay();
}
