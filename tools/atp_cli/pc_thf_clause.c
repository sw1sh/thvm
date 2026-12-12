// Strict THF replay uses only the cited clauses. Every negative split
// assumption in the conclusion must come from a parent, and every parent
// assumption must survive the inference.
static int pc_thf_clause(const PcThfSplitNames *splits, const PcStep *step, PcGuardSplit *out) {
  const int literal_limit = pc_thf_guarded_leading(&pc_thf_avatar_scope) ? 9 : 8;
  if (step->role != PC_ROLE_PLAIN || !step->erased_record ||
      pc_max_var(step->formula) > REWRITE_MAX_VAR / 2 || !pc_guard_split(step->formula, out) ||
      out->taut || out->nl > literal_limit || out->ng > PC_SUP_LITS) {
    return 0;
  }
  int guards = 0;
  for (int i = 0; i < out->ng; i++) {
    int sign = out->g[i];
    u32 label = (u32)(sign < 0 ? -sign : sign);
    if (pc_thf_avatar_scope.included_source) {
      const PcThfAvatarSymbol *symbol = pc_thf_avatar_symbol(label);
      if (symbol != NULL && symbol->predicate && symbol->arity == 0u) {
        if (out->nl == literal_limit) {
          return 0;
        }
        Term atom = term_new_ctr(label, NULL, 0u);
        out->lit[out->nl++] = sign < 0 ? fol_mk_not(atom) : atom;
        continue;
      }
    }
    if (sign >= 0 || !pc_thf_is_split(splits, label)) {
      return 0;
    }
    for (int j = 0; j < guards; j++) {
      if (sign == out->g[j]) {
        return 0;
      }
    }
    out->g[guards++] = sign;
  }
  out->ng = guards;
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

// A ground equality can use the same projection identity at both
// endpoints with a different substitution at each endpoint.
static int pc_thf_demodulate_endpoints(const PcGuardSplit *unit, const PcGuardSplit *target,
                                       const PcGuardSplit *out) {
  Term pattern[2], from[2], to[2];
  if (unit->ng || unit->nl != 1 || target->nl != 1 || out->nl != 1 ||
      pc_max_var(target->lit[0]) ||
      !pc_plain_eq(unit->lit[0], &pattern[0], &pattern[1]) ||
      !pc_plain_eq(target->lit[0], &from[0], &from[1]) ||
      !pc_plain_eq(out->lit[0], &to[0], &to[1])) {
    return 0;
  }
  for (int side = 0; side < 2; side++) {
    Term head = pattern[side];
    if (term_tag(head) != TAG_CTR || term_ctr_n(head) != 1u ||
        !term_eq_struct(term_ctr_at(head, 0u), pattern[1 - side])) {
      continue;
    }
    Term stripped[2];
    for (int j = 0; j < 2; j++) {
      RewriteSubst sub = {0};
      if (!thvm_match(head, from[j], &sub)) {
        return 0;
      }
      stripped[j] = term_ctr_at(from[j], 0u);
    }
    return (term_eq_struct(stripped[0], to[0]) && term_eq_struct(stripped[1], to[1])) ||
           (term_eq_struct(stripped[0], to[1]) && term_eq_struct(stripped[1], to[0]));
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
    return (!strcmp(step->rule_name, "equality_resolution") ||
            (pc_thf_avatar_scope.tagged_bool &&
             !strcmp(step->rule_name, "equality_resolution_with_deletion"))) &&
           pc_thf_remove_disequality(&a, &c);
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
  if (demod && pc_thf_avatar_scope.tagged_bool &&
      (pc_thf_demodulate_endpoints(&a, &b, &c) || pc_thf_demodulate_endpoints(&b, &a, &c))) {
    pc_thf_trace("PCDBG THF demodulation matched both endpoints: %s\n", step->name);
    return 1;
  }
  // Vampire-order generation can replace every occurrence of the
  // selected subterm across the target clause with one substitution.
  int single_site = pc_thf_avatar_scope.first_order && !demod;
  return pc_clause_rewrite(a.lit, a.nl, b.lit, b.nl, c.lit, c.nl, single_site) == PC_VALID;
}
