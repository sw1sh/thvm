// Check a single parent instance. A child variable is rigid everywhere,
// including when its printed number is also a parent variable number.
static int pc_unary_drop(Term lit, const Term *out, int n, RewriteSubst *sub, int deletion) {
  if (deletion) {
    Term left, right;
    int  neg;
    if (!pc_plain_eq(pc_lit_atom(lit, &neg), &left, &right) || !neg) {
      return 0;
    }
    // A variable on the dropped side already has its image from the
    // other literals. The opposite side must match that same image.
    for (int i = 0; i < 2; i++) {
      Term v = i ? right : left;
      Term t = i ? left : right;
      if (term_tag(v) == TAG_FVR && term_ext(v) < REWRITE_MAX_VAR) {
        Term value = sub->bindings[term_ext(v)];
        RewriteSubst trial = *sub;
        if (value && thvm_match(t, value, &trial)) {
          return 1;
        }
      }
    }
    return 0;
  }
  return pc_lits_subsume(&lit, 0, 1, out, n, sub);
}

static int pc_unary_equation(Term eq, Term a, Term b, RewriteSubst *sub) {
  Term left, right;
  if (!pc_plain_eq(eq, &left, &right)) {
    return 0;
  }
  return thvm_match(left, a, sub) && thvm_match(right, b, sub);
}

static int pc_unary_match(Term in, Term out, RewriteSubst *sub) {
  RewriteSubst trial = *sub;
  if (thvm_match(in, out, &trial)) {
    *sub = trial;
    return 1;
  }
  int  ni, no;
  Term a = pc_lit_atom(in, &ni), b = pc_lit_atom(out, &no);
  Term left, right;
  return ni == no && pc_plain_eq(b, &left, &right) &&
         pc_unary_equation(a, right, left, sub);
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

static int pc_unary_clause(const PcStep *st, Term parent) {
  int factor = !strcmp(st->rule_name, "factoring");
  int pair   = !strcmp(st->rule_name, "equality_factoring");
  int drop   = !strcmp(st->rule_name, "equality_resolution_with_deletion");
  if (!(factor || pair || drop) || !pc_strict() || pc_tff_seen ||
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
  if (n != m + 1) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    RewriteSubst sub = {0};
    int j = 0;
    for (; j < m; j++) {
      if (!pc_unary_match(in[j + (j >= i)], out[j], &sub)) {
        break;
      }
    }
    if (j == m && pc_unary_drop(in[i], out, m, &sub, drop)) {
      return 1;
    }
  }
  return 0;
}
