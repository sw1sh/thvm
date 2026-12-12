static int pc_tff_gve_lit_witness(PcTffLit schema, PcTffLit ground, const I10Name *binder,
                                  int swap, I10Term **witness) {
  if (schema.neg != ground.neg || schema.atom->eq != ground.atom->eq ||
      (swap && !schema.atom->eq)) {
    return 0;
  }
  I10Term *left = swap ? ground.atom->r : ground.atom->l;
  I10Term *right = swap ? ground.atom->l : ground.atom->r;
  return pc_tff_match_witness(schema.atom->l, left, binder, witness, 0) &&
         (!schema.atom->eq || pc_tff_match_witness(schema.atom->r, right, binder, witness, 0));
}

static int pc_tff_gve_instance(const PcTffClause *schema, int skip, I10Term *witness,
                               const PcTffClause *out) {
  PcTffClause instance;
  pc_tff_substitute(schema, witness, &instance);
  for (int i = 0, j = 0; i < instance.n; i++) {
    if (i == skip) {
      continue;
    }
    PcTffLit a = instance.lits[i], b = out->lits[j++];
    if (!pc_tff_same_lit(a, b, 0) &&
        !(a.neg == b.neg && a.atom->eq && b.atom->eq &&
          i10_eq_term(a.atom->l, b.atom->r) && i10_eq_term(a.atom->r, b.atom->l))) {
      return 0;
    }
  }

  // At this instance the deleted disequality must be false in integer arithmetic.
  const I10Atom *pivot = instance.lits[skip].atom;
  I10Vec atoms = {0};
  g_tn_fail = 0;
  TnPoly *left = pc_tff_polynomial_with_atoms(pivot->l, 0, &atoms);
  TnPoly *right = pc_tff_polynomial_with_atoms(pivot->r, 0, &atoms);
  return pc_tff_equal_polynomials(left, right);
}

static int pc_tff_gaussian_eliminate(const PcTffClause *schema, const PcTffClause *out) {
  if (schema->binder == NULL || out->binder != NULL || schema->n != out->n + 1) {
    return 0;
  }
  for (int skip = 0; skip < schema->n; skip++) {
    PcTffLit pivot = schema->lits[skip];
    if (!pivot.neg || !pivot.atom->eq) {
      continue;
    }
    // Read the ground witness from the first surviving literal that contains it.
    for (int i = 0, j = 0; i < schema->n; i++) {
      if (i == skip) {
        continue;
      }
      PcTffLit a = schema->lits[i], b = out->lits[j++];
      I10Term *direct = NULL, *reversed = NULL;
      int match = pc_tff_gve_lit_witness(a, b, schema->binder, 0, &direct);
      int swap = pc_tff_gve_lit_witness(a, b, schema->binder, 1, &reversed);
      if ((match && direct != NULL && pc_tff_gve_instance(schema, skip, direct, out)) ||
          (swap && reversed != NULL && pc_tff_gve_instance(schema, skip, reversed, out))) {
        return 1;
      }
      if ((!match && !swap) || (match && direct != NULL) || (swap && reversed != NULL)) {
        break;
      }
    }
  }
  return 0;
}
