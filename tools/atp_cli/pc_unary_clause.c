static int pc_unary_equation(Term eq, Term a, Term b, RewriteSubst *sub) {
  Term left, right;
  if (!pc_plain_eq(eq, &left, &right)) {
    return 0;
  }
  return thvm_match(left, a, sub) && thvm_match(right, b, sub);
}

// An instance u = v | u = w entails u = v | v != w. Keep the two
// matches under one substitution, including both occurrences of u.
static int pc_unary_pair(const Term *in, const Term *out) {
  int neg;
  Term a[2], b[2];
  int i = term_ext(out[0]) == PC_LAB_NOT;
  if (!pc_plain_eq(out[i], a, a + 1) ||
      !pc_plain_eq(pc_lit_atom(out[1 - i], &neg), b, b + 1) || !neg) {
    return 0;
  }
  for (int j = 0; j < 2; j++) {
    for (int k = 0; k < 2; k++) {
      if (!kbo_eq(a[j], b[k])) {
        continue;
      }
      Term u = a[j ^ 1], v = a[j], w = b[k ^ 1];
      for (int order = 0; order < 2; order++) {
        for (int flip = 0; flip < 4; flip++) {
          RewriteSubst sub = {0};
          if (pc_unary_equation(in[order], flip & 1 ? v : u, flip & 1 ? u : v, &sub) &&
              pc_unary_equation(in[order ^ 1], flip & 2 ? w : u, flip & 2 ? u : w, &sub)) {
            return 1;
          }
        }
      }
    }
  }
  return 0;
}

// Solve the deleted disequalities first. Only the remaining matches
// have rigid variables, always on the right of a unification.
static int pc_unary_residue(const Term *in, const Term *out, int m,
                            const RewriteSubst *sub, int *budget) {
  if (--*budget < 0) {
    return 0;
  }
  if (m) {
    int neg;
    Term a = pc_lit_atom(*in, &neg), left, right;
    RewriteSubst trial = *sub;
    if (thvm_unify(*in, *out, &trial) &&
        pc_unary_residue(in + 1, out + 1, m - 1, &trial, budget)) {
      return 1;
    }
    int sign;
    Term b = pc_lit_atom(*out, &sign), x, y;
    if (neg == sign && pc_plain_eq(a, &left, &right) && pc_plain_eq(b, &x, &y)) {
      trial = *sub;
      if (thvm_unify(left, y, &trial) && thvm_unify(right, x, &trial) &&
          pc_unary_residue(in + 1, out + 1, m - 1, &trial, budget)) {
        return 1;
      }
    }
    return 0;
  }
  return 1;
}

static int pc_unary_resolve(const Term *in, int n, Term *rest, int kept, const Term *out,
                            int m, const RewriteSubst *sub, int *budget) {
  if (--*budget < 0 || kept + n < m) {
    return 0;
  }
  if (kept + n == m) {
    memcpy(rest + kept, in, (size_t)n * sizeof *rest);
    return pc_unary_residue(rest, out, m, sub, budget);
  }
  int neg;
  Term a = pc_lit_atom(*in, &neg), left, right;
  if (neg && pc_plain_eq(a, &left, &right)) {
    RewriteSubst trial = *sub;
    if (thvm_unify(left, right, &trial) &&
        pc_unary_resolve(in + 1, n - 1, rest, kept, out, m, &trial, budget)) {
      return 1;
    }
  }
  if (kept == m) {
    return 0;
  }
  rest[kept] = *in;
  return pc_unary_resolve(in + 1, n - 1, rest, kept + 1, out, m, sub, budget);
}

static int pc_unary_clause(const PcStep *st, Term parent) {
  int factor = !strcmp(st->rule_name, "factoring");
  int pair   = !strcmp(st->rule_name, "equality_factoring");
  int drop   = !strcmp(st->rule_name, "equality_resolution_with_deletion");
  int eqres  = !strcmp(st->rule_name, "equality_resolution");
  if (!(factor || pair || drop || eqres) || !pc_strict() || pc_tff_seen ||
      st->st_mask != (1u << PC_ST_THM) || st->n_ns_ann != 0 ||
      st->role != PC_ROLE_PLAIN || !st->native_source || st->n_parents != 1 ||
      st->par[0] < 0 || st->par_compound || st->open_fof ||
      pc_steps[st->par[0]].open_fof ||
      pc_steps[st->par[0]].role == PC_ROLE_CONJ) {
    return 0;
  }
  Term in[PC_SUP_LITS], out[PC_SUP_LITS];
  int n = 0, m = 0;
  if (pc_has_quant(parent) || pc_has_quant(st->formula) ||
      !pc_clause_lits(parent, in, &n) || !pc_clause_lits(st->formula, out, &m) || !m) {
    return 0;
  }
  if (pair) {
    return n == 2 && m == 2 && pc_unary_pair(in, out);
  }
  if (n <= m || pc_max_var(parent) > FOL_MAX_VAR || pc_max_var(st->formula) > FOL_MAX_VAR) {
    return 0;
  }
  if (factor || eqres) {
    return pc_factor_instance(in, n, out, m, eqres);
  }
  if (pc_max_var(parent) > REWRITE_MAX_VAR) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  for (int i = 0; i < m; i++) {
    out[i] = thvm_rename_vars(out[i], REWRITE_MAX_VAR);
  }
  RewriteSubst sub = {0};
  int budget = 2048;
  Term rest[PC_SUP_LITS];
  int ok = pc_unary_resolve(in, n, rest, 0, out, m, &sub, &budget);
  HEAP_NEXT = mark;
  return ok;
}
