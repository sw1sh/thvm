// Project the one-condition Horn encoding back to predicate clauses.
// Neither the conditional nor the truth constant enters the source signature.
// A released rule is checked by matching a ground fact against its antecedent.
enum {
  PC_H_BAD, PC_H_AXIOM, PC_H_GOAL, PC_H_NEG, PC_H_NNF, PC_H_SK, PC_H_CNF,
  PC_H_SCHEMA, PC_H_FACT, PC_H_TARGET, PC_H_HELPER, PC_H_RELEASE, PC_H_ORIENT,
  PC_H_RW, PC_H_CLOSE, PC_H_LIMIT = 64
};

typedef struct {
  int  kind, goal, used;
  Term atom, head;
} PcHornRow;

static int pc_horn_bound(Term t, int depth, int *remaining) {
  if (depth >= 64 || --*remaining < 0) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) < REWRITE_MAX_VAR;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) > PC_TFF_FOF_MAX_ARITY) {
    return 0;
  }
  for (u32 j = 0u; j < term_ctr_n(t); j++) {
    if (!pc_horn_bound(term_ctr_at(t, j), depth + 1, remaining)) {
      return 0;
    }
  }
  return 1;
}

static int pc_horn_predicate(Term t) {
  const PcThfAvatarSymbol *sym = term_tag(t) == TAG_CTR ? pc_thf_avatar_symbol(term_ext(t)) : NULL;
  return sym && sym->predicate && sym->arity == term_ctr_n(t);
}

static int pc_horn_equation(Term f, int negative, Term *left) {
  int neg;
  Term right, eq = pc_lit_atom(f, &neg);
  return neg == negative && pc_plain_eq(eq, left, &right) &&
         pc_erased_app(right, pc_lookup("true"), 0u);
}

static int pc_horn_encoding(const PcStep *step, PcHornRow *row) {
  Term parent = pc_steps[step->par[0]].formula;
  if (!row->goal) {
    Term e;
    if (step->role != PC_ROLE_AXIOM || !pc_horn_equation(step->formula, 0, &e) ||
        !pc_erased_app(e, pc_lookup("ifeq"), 4u) ||
        !pc_erased_app(term_ctr_at(e, 1), pc_lookup("true"), 0u) ||
        !pc_erased_app(term_ctr_at(e, 3), pc_lookup("true"), 0u)) {
      return PC_H_BAD;
    }
    row->atom = term_ctr_at(e, 0);
    row->head = term_ctr_at(e, 2);
    // One bijection across both atoms, including any variables shared by them.
    return pc_horn_predicate(row->atom) && pc_horn_predicate(row->head) &&
           pc_alpha_eq(parent, fol_mk_or(fol_mk_not(row->atom), row->head))
             ? PC_H_SCHEMA : PC_H_BAD;
  }
  int neg;
  Term unit = pc_lit_atom(parent, &neg);
  if (step->role != PC_ROLE_NEGCONJ || !pc_horn_predicate(unit) || pc_max_var(unit) ||
      !pc_horn_equation(step->formula, neg, &row->atom) || !term_eq_struct(row->atom, unit)) {
    return PC_H_BAD;
  }
  return neg ? PC_H_TARGET : PC_H_FACT;
}

static int pc_horn_step(int i, PcHornRow *rows) {
  const PcStep *step = &pc_steps[i];
  const char *rule = step->rule_name;
  Term f = step->formula;
  PcHornRow *out = &rows[i];
  if (step->exact_fof_file) {
    // All file leaves have already matched the full typed erasure.
    pc_thf_avatar_scope.originals[i] = 1u;
    return step->role == PC_ROLE_CONJ ? PC_H_GOAL : PC_H_AXIOM;
  }
  if (step->erased_ifeq) {
    PcParse parse;
    Term expected = pc_parse_read("ifeq(A,A,B,C) = B", &parse);
    return expected && pc_alpha_eq(expected, f) ? PC_H_HELPER : PC_H_BAD;
  }
  int n = step->n_parents;
  if ((!step->exact_thf_inference && !step->erased_skolems) || n < 1 || n > 3 ||
      (step->erased_skolems && strcmp(rule, "skolemisation")) ||
      (step->n_new_syms && !step->erased_skolems)) {
    return PC_H_BAD;
  }
  for (int j = 0; j < n; j++) {
    rows[step->par[j]].used = 1;
  }
  const PcHornRow *a = &rows[step->par[0]];
  Term parent = pc_steps[step->par[0]].formula;
  out->goal = a->goal;
  if (n == 1 && a->kind == PC_H_GOAL && !strcmp(rule, "negated_conjecture") &&
      step->role == PC_ROLE_NEGCONJ && step->st_mask == (1u << PC_ST_CTH)) {
    out->goal = 1;
    return pc_alpha_eq(fol_mk_not(parent), f) ? PC_H_NEG : PC_H_BAD;
  }
  if (n == 1 && step->st_mask == (1u << PC_ST_ESA)) {
    if (a->kind == PC_H_CNF && !strcmp(rule, "equality_encoding")) {
      return pc_horn_encoding(step, out);
    }
    if (step->role != PC_ROLE_PLAIN) {
      return PC_H_BAD;
    }
    if (a->kind == PC_H_NNF && !strcmp(rule, "skolemisation")) {
      if (step->erased_skolems) {
        if (!out->goal || !pc_erased_witness(step) || pc_max_var(f)) {
          return PC_H_BAD;
        }
        // Both goal units must descend from this very witness tuple.
        out->goal = i + 1;
      } else if (out->goal || !pc_prenex_step_matches(parent, f)) {
        return PC_H_BAD;
      }
      return PC_H_SK;
    }
    if (a->kind == PC_H_SK && !strcmp(rule, "cnf_transformation") &&
        pc_cnf_step_matches(parent, f)) {
      return PC_H_CNF;
    }
    return PC_H_BAD;
  }
  if (step->role != PC_ROLE_PLAIN || step->st_mask != (1u << PC_ST_THM)) {
    return PC_H_BAD;
  }
  if (n == 1 && (a->kind == PC_H_AXIOM || a->kind == PC_H_NEG) &&
      !strcmp(rule, "nnf_transformation") && pc_nnf_step_matches(parent, f)) {
    return PC_H_NNF;
  }
  RewriteSubst sub = {{0}};
  if (n == 3 && a->kind == PC_H_SCHEMA && !strcmp(rule, "hyper_resolution")) {
    const PcHornRow *fact = &rows[step->par[1]];
    if (fact->kind != PC_H_FACT || rows[step->par[2]].kind != PC_H_HELPER ||
        !pc_horn_equation(f, 0, &out->atom) || !thvm_match(a->atom, fact->atom, &sub)) {
      return PC_H_BAD;
    }
    out->goal = fact->goal;
    return pc_alpha_eq(thvm_subst_apply(a->head, &sub), out->atom) ? PC_H_RELEASE : PC_H_BAD;
  }
  if (n == 1 && a->kind == PC_H_RELEASE && !strcmp(rule, "orient") &&
      pc_horn_equation(f, 0, &out->atom) && pc_alpha_eq(a->atom, out->atom)) {
    return PC_H_ORIENT;
  }
  if (n == 2 && a->kind == PC_H_TARGET && !strcmp(rule, "rw")) {
    const PcHornRow *unit = &rows[step->par[1]];
    Term left;
    return unit->kind == PC_H_ORIENT && unit->goal == a->goal &&
           pc_horn_equation(f, 1, &left) && pc_erased_app(left, pc_lookup("true"), 0u) &&
           thvm_match(unit->atom, a->atom, &sub) ? PC_H_RW : PC_H_BAD;
  }
  return n == 1 && a->kind == PC_H_RW && !strcmp(rule, "trivial_inequality_removal") &&
         pc_erased_app(f, PC_LAB_FALSE, 0u) ? PC_H_CLOSE : PC_H_BAD;
}

static int pc_erased_horn_replay(u64 before_gc) {
  if (pc_nstep < 1 || pc_nstep > PC_H_LIMIT || pc_nskipped || pc_tff_steps.n ||
      !pc_tff_seen || pc_prob_state != 1 || !pc_prob_direct_text ||
      g_te_used.n != 1 || g_te_bad.n || i10_ss_has(&g_te_used_set, "$int") ||
      pc_tff_fof_real() || i10_ss_has(&g_te_names, "ifeq") || i10_ss_has(&g_te_names, "true") ||
      pc_lookup("ifeq") == PC_NOT_FOUND || pc_lookup("true") == PC_NOT_FOUND) {
    return 0;
  }
  PcHornRow rows[PC_H_LIMIT] = {0};
  PcThfSplitNames empty = {0};
  int budget = PC_TFF_FOF_MAX_NODES;
  pc_index_steps();
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if ((!step->erased_record && !step->erased_ifeq) || !pc_tff_fof_name(step->name, 1) ||
        pc_find(step->name) != i || step->open_fof || step->par_compound ||
        !pc_horn_bound(step->formula, 0, &budget)) {
      return 0;
    }
  }
  const char *why = "";
  int bad = -1;
  if (!pc_check_structure(&why, &bad) || pc_dangling || !pc_topo ||
      !pc_check_conj_premise(&why, &bad)) {
    return 0;
  }
  int remaining = PC_TFF_FOF_MAX_NODES;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (gc_count() != before_gc || (g_pc_deadline > 0.0 && pc_wall_now() >= g_pc_deadline)) {
      return 0;
    }
    int kind = pc_horn_step(i, rows);
    // Encoded records have a different signature: a source predicate is
    // reified only in the positions checked above, never as a data term.
    if (gc_count() != before_gc || pc_thf_avatar_symbol(pc_lookup("ifeq")) ||
        pc_thf_avatar_symbol(pc_lookup("true")) ||
        (kind > PC_H_BAD && kind <= PC_H_CNF &&
         !pc_thf_signature_tree(&empty, step->formula, 1, 0, &remaining))) {
      kind = PC_H_BAD;
    }
    const char *rule = step->exact_fof_file ? "file" : step->introduced ? "introduced" : step->rule_name;
    pc_thf_trace("PCDBG erased TFF step=%s rule=%s verdict=%s\n",
                 step->name, rule, kind ? "VALID" : "UNKNOWN");
    if (kind == PC_H_BAD) {
      return 0;
    }
    rows[i].kind = kind;
  }
  for (int i = 0; i + 1 < pc_nstep; i++) {
    if (!rows[i].used) {
      return 0;
    }
  }
  if (rows[pc_nstep - 1].kind != PC_H_CLOSE) {
    return 0;
  }
  pc_thf_trace("PCDBG erased TFF verified: %d records\n", pc_nstep);
  return 1;
}
