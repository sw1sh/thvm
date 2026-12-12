// Strict THF replay uses only the cited clauses. Every negative split
// assumption in the conclusion must come from a parent, and every parent
// assumption must survive the inference.
static int pc_thf_clause(const PcThfSplitNames *splits, const PcStep *step, PcGuardSplit *out) {
  if (step->role != PC_ROLE_PLAIN || !step->erased_record ||
      pc_max_var(step->formula) > REWRITE_MAX_VAR / 2 || !pc_guard_split(step->formula, out) ||
      out->taut || out->nl > 8 || out->ng > PC_SUP_LITS) {
    return 0;
  }
  for (int i = 0; i < out->ng; i++) {
    if (out->g[i] >= 0 || !pc_thf_is_split(splits, (u32)-out->g[i])) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (out->g[i] == out->g[j]) {
        return 0;
      }
    }
  }
  return 1;
}

static int pc_thf_guard_union(const PcGuardSplit *a, const PcGuardSplit *b, const PcGuardSplit *c) {
  u32 seen = 0u;
  const PcGuardSplit *parents[] = {a, b};
  for (int k = 0; k < 2; k++) {
    for (int i = 0; i < parents[k]->ng; i++) {
      int j = 0;
      while (j < c->ng && c->g[j] != parents[k]->g[i]) {
        j++;
      }
      if (j == c->ng) {
        return 0;
      }
      seen |= 1u << j;
    }
  }
  return __builtin_popcount(seen) == c->ng;
}

static int pc_thf_contradiction(const PcThfSplitNames *splits, const PcStep *step) {
  if (!step->erased_record || step->role != PC_ROLE_PLAIN ||
      step->n_parents < 1 || step->n_parents > 2) {
    return 0;
  }
  int source = step->par[0], definition = -1;
  if (step->n_parents == 2) {
    int k = pc_thf_avatar_scope.avatar[source] ? 0 : 1;
    source = step->par[1 - k];
    definition = step->par[k];
  }
  PcGuardSplit premise = {0};
  if (!pc_thf_clause(splits, &pc_steps[source], &premise) || premise.nl || !premise.ng) {
    return 0;
  }
  if (definition < 0) {
    PcGuardSplit clause = {0}, empty = {0};
    return pc_thf_split_clause(splits, step->formula) && pc_thf_clause(splits, step, &clause) &&
           pc_thf_guard_union(&premise, &empty, &clause);
  }
  PcFoldDef def;
  if (!pc_thf_avatar_scope.avatar[definition] || premise.ng != 1 ||
      !pc_avatar_definition(pc_steps[definition].formula, &def) ||
      term_ext(def.atom) != (u32)-premise.g[0] || pc_max_var(def.body)) {
    return 0;
  }
  int neg;
  Term atom = pc_lit_atom(def.body, &neg);
  return term_eq_struct(neg ? atom : fol_mk_not(atom), step->formula);
}

static int pc_thf_remove_disequality(const PcGuardSplit *a, const PcGuardSplit *c) {
  if (a->nl != c->nl + 1) {
    return 0;
  }
  for (int i = 0; i < a->nl; i++) {
    int neg;
    Term atom = pc_lit_atom(a->lit[i], &neg), left, right;
    RewriteSubst sub = {0};
    if (!neg || !pc_plain_eq(atom, &left, &right) || !thvm_unify(left, right, &sub)) {
      continue;
    }
    Term result[PC_SUP_LITS];
    int n = 0;
    for (int j = 0; j < a->nl; j++) {
      if (j != i) {
        result[n++] = thvm_unify_apply(a->lit[j], &sub);
      }
    }
    if (pc_lits_subsume0(result, n, c->lit, c->nl)) {
      return 1;
    }
  }
  return 0;
}

static int pc_thf_infer_clause(const PcThfSplitNames *splits, const PcStep *step) {
  PcGuardSplit a = {0}, b = {0}, c = {0};
  if (step->n_parents < 1 || step->n_parents > 2 ||
      !pc_thf_clause(splits, &pc_steps[step->par[0]], &a) || !a.nl ||
      (step->n_parents == 2 && (!pc_thf_clause(splits, &pc_steps[step->par[1]], &b) || !b.nl)) ||
      !pc_thf_clause(splits, step, &c) || !pc_thf_guard_union(&a, &b, &c)) {
    return 0;
  }
  if (step->n_parents == 1) {
    return !strcmp(step->rule_name, "equality_resolution") && pc_thf_remove_disequality(&a, &c);
  }
  if (!strcmp(step->rule_name, "resolution")) {
    if (c.nl > a.nl + b.nl - 2) {
      return 0;
    }
    return pc_clause_res(a.lit, a.nl, b.lit, b.nl, c.lit, c.nl) == PC_VALID;
  }
  int demod = !strcmp(step->rule_name, "demodulation");
  if ((!demod && strcmp(step->rule_name, "superposition")) || c.nl > a.nl + b.nl - 1 ||
      (demod && a.nl != 1 && b.nl != 1)) {
    return 0;
  }
  // Vampire-order generation can replace every occurrence of the
  // selected subterm across the target clause with one substitution.
  int single_site = pc_thf_avatar_scope.first_order && !demod;
  return pc_clause_rewrite(a.lit, a.nl, b.lit, b.nl, c.lit, c.nl, single_site) == PC_VALID;
}
