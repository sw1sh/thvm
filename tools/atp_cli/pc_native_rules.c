// The ProoVer profile checks semantic claims from other provers. For a
// native audit, reject unfamiliar untyped rule names before entailment.
static int pc_native_rule_name(const PcStep *st) {
  if (!st->simple_rule) {
    return 0;
  }
  if (st->rule != R_UNKNOWN) {
    return 1;
  }
  const char *name = st->rule_name;
  for (size_t i = 1; i < sizeof fof_inference_names / sizeof fof_inference_names[0]; i++) {
    if (!strcmp(name, fof_inference_names[i])) {
      return 1;
    }
  }
  for (size_t i = 1; i < sizeof VPP_RULE_NAME / sizeof VPP_RULE_NAME[0]; i++) {
    if (!strcmp(name, VPP_RULE_NAME[i])) {
      return 1;
    }
  }
  static const char *const other[] = {
    "avatar_component_clause", "avatar_contradiction_clause", "avatar_sat_refutation",
    "avatar_split_clause", "clausify", "cnf_transformation", "conjunction", "cp",
    "definition_half", "definition_unfolding", "ennf_transformation", "equality_axiom",
    "equality_encoding", "equality_proxy_replacement", "hyper_resolution", "instantiation",
    "nnf_transformation", "orient", "pure_predicate_removal", "rw", "sat_refutation", "skolemisation",
    "unused_predicate_definition_removal"
  };
  for (size_t i = 0; i < sizeof other / sizeof other[0]; i++) {
    if (!strcmp(name, other[i])) {
      return 1;
    }
  }
  return 0;
}

// A role or a status bit alone must never turn a positive copy of the
// conjecture into an assumption. Check every edge, including unused ones.
static int pc_native_claim(const PcStep *st) {
  if (st->rule == R_INPUT) {
    return st->role != PC_ROLE_CONJ || (!st->introduced && st->src_file[0]);
  }
  if (st->role == PC_ROLE_CONJ || st->par_compound) {
    return 0;
  }
  if (st->rule == R_NEGCONJ) {
    return st->role == PC_ROLE_NEGCONJ && st->st_mask == (1u << PC_ST_CTH) &&
           st->n_parents == 1 && st->par[0] >= 0 &&
           pc_steps[st->par[0]].role == PC_ROLE_CONJ;
  }
  if (st->st_mask != (1u << PC_ST_THM) && st->st_mask != (1u << PC_ST_ESA)) {
    return 0;
  }
  for (int k = 0; k < st->n_parents; k++) {
    if (st->par[k] < 0 || pc_steps[st->par[k]].role == PC_ROLE_CONJ) {
      return 0;
    }
  }
  return 1;
}

static int pc_native_close(const PcStep *st) {
  if (st->role != PC_ROLE_PLAIN || st->rule == R_INPUT || !pc_is_false(st->formula) ||
      !st->n_parents) {
    return 0;
  }
  const char *name = st->rule_name;
  // A literal empty clause has already reached false before the final
  // clausification record, which still carries the usual ESA status.
  if (st->st_mask == (1u << PC_ST_ESA) && !strcmp(name, "cnf_transformation") &&
      !st->n_ns_ann && st->n_parents == 1 && st->par[0] >= 0) {
    const PcStep *p = &pc_steps[st->par[0]];
    return p->role == PC_ROLE_PLAIN && !strcmp(p->rule_name, "nnf_transformation") &&
           p->st_mask == (1u << PC_ST_THM) && p->n_parents == 1 &&
           pc_completion_app(p->formula, PC_LAB_FALSE, 0u) && term_eq_struct(p->formula, st->formula);
  }
  if (st->st_mask != (1u << PC_ST_THM)) {
    return 0;
  }
  if (!strcmp(name, "resolution")) {
    return st->n_parents == 2;
  }
  if (!strcmp(name, "trivial_inequality_removal")) {
    Term p = pc_steps[st->par[0]].formula, l, r;
    return st->n_parents == 1 && pc_completion_app(p, PC_LAB_NOT, 1u) &&
           pc_plain_eq(term_ctr_at(p, 0), &l, &r) && term_eq_struct(l, r);
  }
  return strcmp(name, "orient") && strcmp(name, "cp") && strcmp(name, "rw");
}

static int pc_native_rules(void) {
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *st = &pc_steps[i];
    int source = st->native_source;
#ifndef THVM_ATP_CLI_NO_MAIN
    if (st->rule == R_INPUT && st->long_src && !st->bad_src && !pc_tff_seen &&
        !pc_thf_original_seen && pc_prob_state == 1) {
      source = pc_prob_find(st->long_src) >= 0;
    }
#endif
    if (!source || (st->rule != R_INPUT && !pc_native_rule_name(st))) {
      if (getenv("THVM_PROOFCHECK_DBG")) {
        fprintf(stderr, "PCDBG step=%s unsupported native inference %s\n", st->name, st->rule_name);
      }
      return 0;
    }
    if (pc_find(st->name) != i || !pc_native_claim(st)) {
      if (getenv("THVM_PROOFCHECK_DBG")) {
        fprintf(stderr, "PCDBG step=%s invalid native claim\n", st->name);
      }
      return 0;
    }
  }
  return pc_nstep > 0 && pc_native_close(&pc_steps[pc_nstep - 1]);
}
