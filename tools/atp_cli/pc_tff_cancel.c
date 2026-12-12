// For each altered comparison the same polynomial must disappear from
// both sides, and only terms present on both sides may disappear.
static int pc_tff_cancel_has(const TnPoly *p, const TnMono *m) {
  for (int i = 0; i < p->n; i++) {
    if (tn_mono_cmp(p->m[i], m) == 0) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_cancel_atom(PcTffCheck *check, const I10Atom *a, const I10Atom *b) {
  if (a->eq != b->eq || (!a->eq && (!pc_tff_integer_less(a->l) || !pc_tff_integer_less(b->l)))) {
    return 0;
  }
  I10Term *terms[4] = {a->l, a->r, b->l, b->r};
  if (!a->eq) {
    terms[0] = a->l->args[0];
    terms[1] = a->l->args[1];
    terms[2] = b->l->args[0];
    terms[3] = b->l->args[1];
  }
  I10Vec atoms = {0};
  TnPoly *p[4];
  g_tn_fail = 0;
  for (int i = 0; i < 4; i++) {
    if (!pc_tff_sorted(check, terms[i], "$int", NULL, 0, 0)) {
      return 0;
    }
    p[i] = pc_tff_polynomial_with_atoms(terms[i], PC_TFF_POLY_GROUND, &atoms);
    if (!p[i] || g_tn_fail || p[i]->n > TN_MAX / 2) {
      return 0;
    }
  }
  TnPoly *lhs = tn_add(p[0], tn_scale(p[2], tn_num(TA_INT, -1)));
  TnPoly *rhs = tn_add(p[1], tn_scale(p[3], tn_num(TA_INT, -1)));
  if (!pc_tff_equal_polynomials(lhs, rhs) || !lhs->n) {
    return 0;
  }
  for (int i = 0; i < lhs->n; i++) {
    if (!pc_tff_cancel_has(p[0], lhs->m[i]) || !pc_tff_cancel_has(p[1], lhs->m[i])) {
      return 0;
    }
  }
  for (int i = 0; i < p[2]->n; i++) {
    if (pc_tff_cancel_has(p[3], p[2]->m[i])) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_cancel(PcTffCheck *check, const PcTffClause *before, const PcTffClause *out) {
  if (before->formula || before->binder || out->formula || out->binder || before->n != out->n) {
    return 0;
  }
  int changed = 0;
  for (int i = 0; i < out->n; i++) {
    PcTffLit a = before->lits[i], b = out->lits[i];
    if (pc_tff_same_lit(a, b, 0)) {
      continue;
    }
    if (a.neg != b.neg || !pc_tff_cancel_atom(check, a.atom, b.atom)) {
      return 0;
    }
    changed = 1;
  }
  return changed;
}
