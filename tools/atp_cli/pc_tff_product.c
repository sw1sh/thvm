typedef struct {
  I10Vec       atoms;
  const TnPoly *ineq[5];
  const TnPoly *eq[2];
  u8            strict[5];
  int           ne;
} PcTffProductRows;

static int pc_tff_product_term(const I10Term *term, int *work, int depth) {
  if (term == NULL || term->var != NULL || term->fun == NULL || --*work < 0 || depth == 48) {
    return 0;
  }
  for (int i = 0; i < term->nargs; i++) {
    if (!pc_tff_product_term(term->args[i], work, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static TnPoly *pc_tff_product_add(const TnPoly *a, const TnPoly *b) {
  if (g_tn_fail || a == NULL || b == NULL || a->n + b->n > TN_MAX) {
    return NULL;
  }
  TnPoly *sum = tn_add(a, b);
  return g_tn_fail ? NULL : sum;
}

static const TnMono *pc_tff_product_mono(const TnPoly *p, int degree, long long coeff) {
  for (int i = 0; i < p->n; i++) {
    const TnMono *m = p->m[i];
    if (m->n == degree && m->c.n == coeff && m->c.d == 1) {
      return m;
    }
  }
  return NULL;
}

static I10Term *pc_tff_product_linear_head(const TnPoly *row, I10Term *tail, long long coeff) {
  const TnMono *head = pc_tff_product_mono(row, 1, 1);
  const TnMono *rest = pc_tff_product_mono(row, 1, coeff);
  return row->n == 2 && head != NULL && rest != NULL && i10_eq_term(rest->atoms[0], tail)
         ? head->atoms[0] : NULL;
}

static int pc_tff_product_three(const PcTffProductRows *rows) {
  const TnPoly *factors[2];
  const TnPoly *negative = NULL;
  int nf = 0;
  for (int i = 0; i < 3; i++) {
    const TnPoly *row = rows->ineq[i];
    if (row->n == 1 && pc_tff_product_mono(row, 1, 1) != NULL && nf < 2) {
      factors[nf++] = row;
    } else if (row->n == 1 && rows->strict[i] && negative == NULL &&
               pc_tff_product_mono(row, 2, -1) != NULL) {
      negative = row;
    } else {
      return 0;
    }
  }
  if (nf != 2 || negative == NULL ||
      i10_eq_term(factors[0]->m[0]->atoms[0], factors[1]->m[0]->atoms[0])) {
    return 0;
  }
  // The product of two nonnegative factors cannot be strictly negative.
  TnPoly *sum = pc_tff_product_add(tn_mul(factors[0], factors[1]), negative);
  return sum != NULL && sum->n == 0;
}

// A direct row needs no equality. An aliased row may use one cited equation
// in either orientation, but must recover the same polynomial exactly.
static const TnPoly *pc_tff_product_alias(const PcTffProductRows *rows, const TnPoly *row,
                                         const TnPoly *expected, I10Term *tail, long long coeff,
                                         I10Term *const base[4], I10Term **alias, u8 *used) {
  if (pc_tff_equal_polynomials(row, expected)) {
    return row;
  }
  I10Term *name = pc_tff_product_linear_head(row, tail, coeff);
  if (name == NULL) {
    return NULL;
  }
  for (int i = 0; i < 4; i++) {
    if (i10_eq_term(name, base[i])) {
      return NULL;
    }
  }
  for (int i = 0; i < rows->ne && !g_tn_fail; i++) {
    u8 bit = (u8)(1u << i);
    if (*used & bit) {
      continue;
    }
    for (long long sign = 1; sign >= -1; sign -= 2) {
      TnPoly *adjusted = pc_tff_product_add(row, tn_scale(rows->eq[i], tn_num(TA_INT, sign)));
      if (pc_tff_equal_polynomials(adjusted, expected)) {
        *used |= bit;
        *alias = name;
        return adjusted;
      }
    }
  }
  return NULL;
}

static int pc_tff_product_identity(PcTffProductRows *rows, int factor, int lower, int upper,
                                   I10Term *const base[4]) {
  I10Term *y = base[0], *q = base[1], *m = base[2], *x = base[3];
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < i; j++) {
      if (i10_eq_term(base[i], base[j])) {
        return 0;
      }
    }
  }
  int remaining[2], n = 0;
  for (int i = 0; i < 5; i++) {
    if (i != factor && i != lower && i != upper) {
      remaining[n++] = i;
    }
  }
  const TnPoly *py = rows->ineq[factor];
  const TnPoly *pq = pc_tff_polynomial_with_atoms(q, PC_TFF_POLY_GROUND, &rows->atoms);
  const TnPoly *pm = pc_tff_polynomial_with_atoms(m, PC_TFF_POLY_GROUND, &rows->atoms);
  const TnPoly *px = pc_tff_polynomial_with_atoms(x, PC_TFF_POLY_GROUND, &rows->atoms);
  if (g_tn_fail || pq == NULL || pm == NULL || px == NULL) {
    return 0;
  }
  TnPoly *bridge = pc_tff_product_add(pc_tff_product_add(pq, py), tn_scale(pm, tn_num(TA_INT, -2)));
  TnPoly *square = pc_tff_product_add(tn_mul(py, py), tn_scale(px, tn_num(TA_INT, -1)));
  for (int i = 0; i < 2 && !g_tn_fail; i++) {
    int strict = remaining[i], support = remaining[1 - i];
    if (!rows->strict[strict]) {
      continue;
    }
    u8 used = 0u;
    I10Term *u = NULL, *t = NULL;
    const TnPoly *c = pc_tff_product_alias(rows, rows->ineq[strict], square, x, -1, base, &u, &used);
    const TnPoly *b = pc_tff_product_alias(rows, rows->ineq[support], bridge, m, -2, base, &t, &used);
    if (b == NULL || c == NULL || used != (1u << rows->ne) - 1u ||
        (u != NULL && t != NULL && i10_eq_term(u, t))) {
      continue;
    }
    // y * [2(m-y) + (q+y-2m)] + (y*y-x) + (x-y*q) = 0.
    // Every summand is nonnegative, and y*y-x is strictly positive.
    TnPoly *a = pc_tff_product_add(tn_scale(rows->ineq[upper], tn_num(TA_INT, 2)), b);
    if (a == NULL) {
      return 0;
    }
    TnPoly *sum = pc_tff_product_add(tn_mul(py, a), c);
    sum = pc_tff_product_add(sum, rows->ineq[lower]);
    if (sum != NULL && sum->n == 0) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_product_five(PcTffProductRows *rows) {
  for (int factor = 0; factor < 5; factor++) {
    const TnPoly *py = rows->ineq[factor];
    const TnMono *ym = pc_tff_product_mono(py, 1, 1);
    if (py->n != 1 || ym == NULL) {
      continue;
    }
    I10Term *y = ym->atoms[0];
    for (int lower = 0; lower < 5; lower++) {
      const TnPoly *bound = rows->ineq[lower];
      const TnMono *xm = pc_tff_product_mono(bound, 1, 1);
      const TnMono *product = pc_tff_product_mono(bound, 2, -1);
      if (lower == factor || bound->n != 2 || xm == NULL || product == NULL) {
        continue;
      }
      I10Term *q = NULL;
      if (i10_eq_term(y, product->atoms[0])) {
        q = product->atoms[1];
      } else if (i10_eq_term(y, product->atoms[1])) {
        q = product->atoms[0];
      }
      if (q == NULL) {
        continue;
      }
      for (int upper = 0; upper < 5 && !g_tn_fail; upper++) {
        if (upper == factor || upper == lower) {
          continue;
        }
        I10Term *m = pc_tff_product_linear_head(rows->ineq[upper], y, -1);
        I10Term *base[] = {y, q, m, xm->atoms[0]};
        if (m != NULL && pc_tff_product_identity(rows, factor, lower, upper, base)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

static int pc_tff_product_tautology(const PcTffClause *out) {
  if (out->binder != NULL || out->formula != NULL || (out->n != 3 && (out->n < 5 || out->n > 7))) {
    return 0;
  }
  PcTffProductRows rows = {0};
  int ni = 0, work = 512;
  g_tn_fail = 0;
  for (int i = 0; i < out->n; i++) {
    PcTffLit lit = out->lits[i];
    if (!pc_tff_product_term(lit.atom->l, &work, 0) ||
        (lit.atom->eq && !pc_tff_product_term(lit.atom->r, &work, 0))) {
      return 0;
    }
    if (lit.atom->eq) {
      if (!lit.neg || rows.ne == 2) {
        return 0;
      }
    } else if (ni == 5 || lit.atom->l->nargs != 2 ||
               strcmp(lit.atom->l->fun->name->base, "\x03$less") != 0) {
      return 0;
    }
    const TnPoly *p = pc_tff_difference_row(lit, &rows.atoms);
    if (g_tn_fail || p == NULL || p->n == 0 || p->n > 3) {
      return 0;
    }
    for (int j = 0; j < p->n; j++) {
      if (p->m[j]->n > 2) {
        return 0;
      }
    }
    if (lit.atom->eq) {
      rows.eq[rows.ne++] = p;
    } else {
      rows.strict[ni] = lit.neg;
      rows.ineq[ni++] = p;
    }
  }
  return ni == 3 && rows.ne == 0 ? pc_tff_product_three(&rows) :
         ni == 5 && pc_tff_product_five(&rows);
}
