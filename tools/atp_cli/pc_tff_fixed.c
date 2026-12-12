// Negating the comparisons fixes each atom of a nonlinear equation to
// one integer. Check the equation at those values, including every factor.
static int pc_tff_fixed_tautology(const PcTffClause *clause) {
  if (clause->binder || clause->formula || clause->n < 3 || !(clause->n & 1)) {
    return 0;
  }
  enum { LOWER = 1, UPPER = 2, USED = 4 };
  PcTffOrder order = {.n = 1};
  TaNum values[PC_TFF_ORDER_VERTICES];
  u8 flags[PC_TFF_ORDER_VERTICES] = {0};
  const PcTffLit *eq = NULL;
  for (int i = 0; i < clause->n; i++) {
    const PcTffLit *lit = &clause->lits[i];
    if (lit->atom->eq) {
      if (eq || lit->neg) {
        return 0;
      }
      eq = lit;
      continue;
    }
    PcTffOrderEdge edge;
    if (!pc_tff_order_edge(*lit, &order, &edge) || (edge.from == 0) == (edge.to == 0)) {
      return 0;
    }
    // The edge states to - from <= weight, with vertex zero the origin.
    int v = edge.to ? edge.to : edge.from;
    u8 direction = edge.to ? UPPER : LOWER;
    ta_i128 k = edge.to ? edge.weight : -edge.weight;
    if ((flags[v] & direction) || (flags[v] && values[v].n != k) ||
        !ta_make(TA_INT, k, 1, &values[v])) {
      return 0;
    }
    flags[v] |= direction;
  }
  if (!eq) {
    return 0;
  }
  g_tn_fail = 0;
  const TnPoly *difference = pc_tff_difference_row(*eq, &order.atoms);
  if (!difference || g_tn_fail) {
    return 0;
  }
  int nonlinear = 0;
  TaNum sum = tn_num(TA_INT, 0);
  for (int i = 0; i < difference->n; i++) {
    const TnMono *m = difference->m[i];
    nonlinear |= m->n > 1;
    TaNum product = m->c;
    for (int j = 0; j < m->n; j++) {
      int v = pc_tff_order_vertex(&order, m->atoms[j]);
      if ((flags[v] & (LOWER | UPPER)) != (LOWER | UPPER)) {
        return 0;
      }
      flags[v] |= USED;
      product = tn_arith(TA_PROD, TA_INT, product, values[v]);
      if (g_tn_fail) {
        return 0;
      }
    }
    sum = tn_arith(TA_SUM, TA_INT, sum, product);
    if (g_tn_fail) {
      return 0;
    }
  }
  for (int v = 1; v < order.n; v++) {
    if (!(flags[v] & USED)) {
      return 0;
    }
  }
  return nonlinear && sum.n == 0;
}
