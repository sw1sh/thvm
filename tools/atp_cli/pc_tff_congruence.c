static int pc_tff_congruence_endpoints(const I10Atom *eq, I10Term *a, I10Term *b) {
  return (i10_eq_term(eq->l, a) && i10_eq_term(eq->r, b)) ||
         (i10_eq_term(eq->l, b) && i10_eq_term(eq->r, a));
}

// Reflexivity, symmetry or transitivity: the equations that the negative
// literals deny join the two sides of the only positive one.
static int pc_tff_equality_axiom(const PcTffClause *out) {
  const I10Atom *goal = NULL, *eq[2];
  int n = 0;
  for (int i = 0; i < out->n; i++) {
    PcTffLit l = out->lits[i];
    if (!l.atom->eq || (l.neg ? n == 2 : goal != NULL)) {
      return 0;
    }
    if (l.neg) {
      eq[n++] = l.atom;
    } else {
      goal = l.atom;
    }
  }
  if (goal == NULL) {
    return 0;
  }
  if (n < 2) {
    return n == 0 ? i10_eq_term(goal->l, goal->r)
                  : pc_tff_congruence_endpoints(eq[0], goal->l, goal->r);
  }
  for (int i = 0; i < 4; i++) {
    const I10Atom *near = eq[i & 1], *far = eq[1 - (i & 1)];
    I10Term *mid = i & 2 ? near->l : near->r;
    if (pc_tff_congruence_endpoints(near, goal->l, mid) &&
        pc_tff_congruence_endpoints(far, mid, goal->r)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_congruence_arguments(I10Term *a, I10Term *b, const I10Atom *eq) {
  if (a->var || b->var || a->fun != b->fun || a->nargs != b->nargs) {
    return 0;
  }
  int changes = 0;
  for (int i = 0; i < a->nargs; i++) {
    I10Term *x = a->args[i], *y = b->args[i];
    if (i10_eq_term(x, y)) {
      continue;
    }
    if (++changes > 1 || !pc_tff_congruence_endpoints(eq, x, y)) {
      return 0;
    }
  }
  return changes == 1;
}

// The negation of this clause asserts that two equal arguments give
// opposite truth values to otherwise identical predicate applications.
static int pc_tff_predicate_congruence(const PcTffClause *out) {
  if (out->binder || out->n != 3) {
    return 0;
  }
  I10Atom *eq = NULL;
  I10Term *pred[2] = {0};
  for (int i = 0; i < out->n; i++) {
    PcTffLit l = out->lits[i];
    if (l.atom->eq) {
      if (!l.neg || eq) {
        return 0;
      }
      eq = l.atom;
    } else {
      pred[l.neg] = l.atom->l;
    }
  }
  I10Term *a = pred[0], *b = pred[1];
  return eq && a && b && a->fun->name->base[0] != '\x03' &&
         pc_tff_congruence_arguments(a, b, eq);
}

// A ground conflict with two applications of the same function has
// negated premises f(...,a,...) = x, f(...,b,...) = y, and a = b.
// The sole positive literal must equate the two premise results.
static int pc_tff_function_congruence(const PcTffClause *out) {
  // A prepared clause without a binder already passed ground sort checks.
  if (out->binder || out->formula || out->n != 4) {
    return 0;
  }
  const I10Atom *positive = NULL, *negative[3];
  int n = 0;
  for (int i = 0; i < out->n; i++) {
    PcTffLit lit = out->lits[i];
    if (!lit.atom->eq) {
      return 0;
    }
    if (lit.neg) {
      if (n == 3) {
        return 0;
      }
      negative[n++] = lit.atom;
    } else {
      if (positive != NULL) {
        return 0;
      }
      positive = lit.atom;
    }
  }
  if (positive == NULL || n != 3) {
    return 0;
  }
  for (int input = 0; input < 3; input++) {
    const I10Atom *a = negative[(input + 1) % 3];
    const I10Atom *b = negative[(input + 2) % 3];
    I10Term *as[] = {a->l, a->r};
    I10Term *bs[] = {b->l, b->r};
    for (int i = 0; i < 2; i++) {
      for (int j = 0; j < 2; j++) {
        if (pc_tff_congruence_endpoints(positive, as[1 - i], bs[1 - j]) &&
            pc_tff_congruence_arguments(as[i], bs[j], negative[input])) {
          return 1;
        }
      }
    }
  }
  return 0;
}

// Difference for the complement of a clause literal, before the
// discrete step from a strict inequality to a non-strict bound.
static TnPoly *pc_tff_difference_row(PcTffLit lit, I10Vec *atoms) {
  I10Term *x = lit.atom->l, *y = lit.atom->r;
  if (!lit.atom->eq) {
    if (strcmp(x->fun->name->base, "\x03$less") != 0) {
      return NULL;
    }
    y = x->args[1 - lit.neg];
    x = x->args[lit.neg];
  }
  TnPoly *a = pc_tff_polynomial_with_atoms(x, PC_TFF_POLY_GROUND, atoms);
  TnPoly *b = pc_tff_polynomial_with_atoms(y, PC_TFF_POLY_GROUND, atoms);
  if (!a || !b || g_tn_fail || a->n + b->n > TN_MAX) {
    return NULL;
  }
  return tn_add(a, tn_scale(b, tn_num(TA_INT, -1)));
}

static TnPoly *pc_tff_gap_row(PcTffLit lit, I10Vec *atoms) {
  TnPoly *row = pc_tff_difference_row(lit, atoms);
  if (!row || g_tn_fail) {
    return NULL;
  }
  if (!lit.atom->eq && lit.neg) {
    // The complement of ~(x < y) requires y - x - 1 >= 0 over integers.
    if (row->n == TN_MAX) {
      return NULL;
    }
    row = tn_add(row, tn_const(TA_INT, tn_num(TA_INT, -1)));
  }
  return row;
}

// For premise E = 0 and conclusion D = 0 check D +/- E = 0. If two
// comparisons pin an integer endpoint, their complemented rows are
// B and -B, both nonnegative. Then D +/- E may equal either one.
static int pc_tff_exact_gap(const PcTffClause *clause) {
  if (clause->binder || clause->formula || (clause->n != 2 && clause->n != 4)) {
    return 0;
  }
  I10Vec atoms = {0};
  I10Term *endpoint = NULL;
  const TnPoly *eq[2] = {0}, *bounds[2];
  int nb = 0;
  g_tn_fail = 0;
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    if (!lit.atom->eq) {
      I10Term *less = lit.atom->l;
      if (nb == 2 || less->nargs != 2 || strcmp(less->fun->name->base, "\x03$less") != 0) {
        return 0;
      }
      TaNum num;
      int left_number = pc_tff_integer(less->args[0], &num);
      if (left_number == pc_tff_integer(less->args[1], &num)) {
        return 0;
      }
      I10Term *x = less->args[left_number ? 1 : 0];
      if (pc_tff_ring_op(x) >= 0 || (endpoint && !i10_eq_term(endpoint, x))) {
        return 0;
      }
      endpoint = x;
    }
    const TnPoly *row = pc_tff_gap_row(lit, &atoms);
    if (!row || g_tn_fail || row->n == 0 || row->n > 3) {
      return 0;
    }
    for (int j = 0; j < row->n; j++) {
      if (row->m[j]->n > 1 || row->m[j]->c.d != 1) {
        return 0;
      }
    }
    if (!lit.atom->eq) {
      bounds[nb++] = row;
    } else if (!eq[lit.neg] && row->n >= 2) {
      eq[lit.neg] = row;
    } else {
      return 0;
    }
  }
  if (!eq[0] || !eq[1]) {
    return 0;
  }
  if (nb && (nb != 2 || !pc_tff_equal_polynomials(bounds[0], tn_scale(bounds[1], tn_num(TA_INT, -1))))) {
    return 0;
  }
  for (int sign = -1; sign <= 1; sign += 2) {
    TnPoly *row = tn_add(eq[0], tn_scale(eq[1], tn_num(TA_INT, sign)));
    if (!row || g_tn_fail) {
      return 0;
    }
    if (nb ? pc_tff_equal_polynomials(row, bounds[0]) || pc_tff_equal_polynomials(row, bounds[1])
           : row->n == 0) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_strict_disequality(PcTffLit eq, PcTffLit cmp) {
  I10Term *less = cmp.atom->l;
  if (!eq.neg || !eq.atom->eq || !cmp.neg || cmp.atom->eq ||
      strcmp(less->fun->name->base, "\x03$less") != 0) {
    return 0;
  }
  return (i10_eq_term(eq.atom->l, less->args[0]) && i10_eq_term(eq.atom->r, less->args[1])) ||
         (i10_eq_term(eq.atom->l, less->args[1]) && i10_eq_term(eq.atom->r, less->args[0]));
}

static ta_i128 pc_tff_gap_modulus(const TnPoly *p) {
  ta_i128 g = 0;
  for (int i = 0; i < p->n; i++) {
    if (p->m[i]->c.d != 1) {
      return 0;
    }
    ta_i128 b = ta_abs(p->m[i]->c.n);
    while (b) {
      ta_i128 r = g % b;
      g = b;
      b = r;
    }
  }
  return g;
}

// Under the negated premises, D is a multiple of g because E = 0
// and every coefficient of D +/- E (constant included) is divisible
// by g. Bounds D + a >= 0 and -D + b >= 0 with a,b < g force D = 0.
static int pc_tff_integer_gap(const PcTffClause *clause) {
  if (clause->binder) {
    return 0;
  }
  if (clause->n == 2) {
    return pc_tff_strict_disequality(clause->lits[0], clause->lits[1]) ||
           pc_tff_strict_disequality(clause->lits[1], clause->lits[0]);
  }
  if (clause->n != 3 && clause->n != 4) {
    return 0;
  }
  I10Vec atoms = {0};
  TnPoly *eq[2] = {0}, *bounds[2];
  int nb = 0;
  g_tn_fail = 0;
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    TnPoly *p = pc_tff_gap_row(lit, &atoms);
    if (!p || g_tn_fail) {
      return 0;
    }
    if (lit.atom->eq && !eq[lit.neg]) {
      eq[lit.neg] = p;
    } else if (!lit.atom->eq && nb < 2) {
      bounds[nb++] = p;
    } else {
      return 0;
    }
  }
  if (!eq[0] || nb != 2 || !eq[0]->n) {
    return 0;
  }
  ta_i128 g = pc_tff_gap_modulus(eq[0]);
  if (eq[1]) {
    if (eq[0]->n + eq[1]->n > TN_MAX) {
      return 0;
    }
    for (int s = -1; s <= 1; s += 2) {
      TnPoly *row = tn_add(eq[0], tn_scale(eq[1], tn_num(TA_INT, s)));
      ta_i128 m = pc_tff_gap_modulus(row);
      if (m > g) {
        g = m;
      }
    }
  }
  if (!g || g_tn_fail) {
    return 0;
  }
  int directions = 0;
  for (int i = 0; i < 2; i++) {
    if (bounds[i]->n + eq[0]->n > TN_MAX) {
      return 0;
    }
    for (int j = 0; j < 2; j++) {
      TnPoly *rest = tn_add(bounds[i], tn_scale(eq[0], tn_num(TA_INT, j ? 1 : -1)));
      if (g_tn_fail) {
        return 0;
      }
      if (!rest->n || (rest->n == 1 && !rest->m[0]->n && rest->m[0]->c.d == 1 &&
                       rest->m[0]->c.n >= 0 && rest->m[0]->c.n < g)) {
        directions |= 1 << j;
      }
    }
  }
  return directions == 3;
}
