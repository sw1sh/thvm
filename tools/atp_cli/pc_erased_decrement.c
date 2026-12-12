// A guarded decrement compares F(U) + k with d, for negative k and
// nonnegative d. F must have a declared integer result. Preserve the
// side of a strict comparison, but allow symmetry of a disequality.
static int pc_erased_decrement_pair(Term before, Term after, Term *from, Term *to) {
  int neg_a, neg_b;
  Term a = pc_lit_atom(before, &neg_a);
  Term b = pc_lit_atom(after, &neg_b);
  if (!neg_a || !neg_b || (!pc_erased_app(a, pc_lookup("int_less"), 2u) &&
                           !pc_erased_app(a, PC_LAB_EQ, 2u)) ||
      !pc_erased_app(b, term_ext(a), 2u)) {
    return 0;
  }
  int d, k, result;
  u32 i = pc_erased_numeral(term_ctr_at(a, 0), &d) ? 1u : 0u;
  u32 j = pc_erased_numeral(term_ctr_at(b, 0), &result) ? 1u : 0u;
  Term sum = term_ctr_at(a, i);
  if ((i != j && term_ext(a) != PC_LAB_EQ) ||
      !pc_erased_numeral(term_ctr_at(a, 1u - i), &d) || d < 0 ||
      !pc_erased_numeral(term_ctr_at(b, 1u - j), &result) ||
      !pc_erased_app(sum, pc_lookup("int_sum"), 2u)) {
    return 0;
  }
  u32 side = pc_erased_numeral(term_ctr_at(sum, 0), &k) ? 1u : 0u;
  Term base = term_ctr_at(sum, side);
  // pc_erased_numeral only recognizes integers from -3 through 16.
  if (!pc_erased_numeral(term_ctr_at(sum, 1u - side), &k) || k >= 0 || result != d - k ||
      term_tag(base) != TAG_CTR || term_ctr_n(base) != 1u ||
      !tff_arith_int_result(term_ext(base))) {
    return 0;
  }
  *from = base;
  *to   = term_ctr_at(b, j);
  return 1;
}

static int pc_erased_decrement(const PcStep *parent, Term conclusion) {
  Term before[PC_SUP_LITS], after[PC_SUP_LITS];
  int nb = 0, na = 0;
  if (parent->role != PC_ROLE_PLAIN || !i10_ss_has(&g_te_used_set, "$int") || te_tag_of("$int") ||
      !pc_clause_lits(parent->formula, before, &nb) || !pc_clause_lits(conclusion, after, &na) ||
      nb != na || nb > 32) {
    return 0;
  }
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  for (u32 j = 0u; j < PC_MAX_RVARS; j++) {
    ab[j] = ba[j] = -1;
  }
  PcAlphaMatch match = {ab, ba, NULL, 0u};
  int changed = 0;
  for (int i = 0; i < nb; i++) {
    Term left = before[i], right = after[i];
    if (pc_erased_decrement_pair(before[i], after[i], &left, &right) && ++changed > 1) {
      return 0;
    }
    if (!pc_alpha_rec(left, right, &match, NULL)) {
      return 0;
    }
  }
  return changed == 1;
}
