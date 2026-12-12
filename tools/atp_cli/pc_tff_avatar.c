static int pc_tff_theory_arithmetic(const PcGt *citation) {
  return pc_tff_gt(citation, "theory", 1) && pc_tff_gt(citation->kid[0], "arithmetic", 0);
}

// A < B and C < D have identical differences when A + D = B + C.
static int pc_tff_same_bound(I10Term *a, I10Term *b) {
  if (strcmp(a->fun->name->base, "\x03$less") != 0 || a->fun != b->fun) {
    return 0;
  }
  I10Vec atoms = {0};
  TnPoly *sum[2];
  g_tn_fail = 0;
  for (int i = 0; i < 2; i++) {
    TnPoly *x = pc_tff_polynomial_with_atoms(a->args[i], PC_TFF_POLY_GROUND, &atoms);
    TnPoly *y = pc_tff_polynomial_with_atoms(b->args[1 - i], PC_TFF_POLY_GROUND, &atoms);
    if (g_tn_fail || x == NULL || y == NULL || x->n + y->n > TN_MAX) {
      return 0;
    }
    sum[i] = tn_add(x, y);
    if (g_tn_fail) {
      return 0;
    }
  }
  return pc_tff_equal_polynomials(sum[0], sum[1]);
}

#define PC_TFF_ORDER_VERTICES (2 * PC_TFF_MAX_LITS + 1)

typedef struct {
  int     from;
  int     to;
  ta_i128 weight;
} PcTffOrderEdge;

typedef struct {
  I10Vec   atoms;
  I10Term *vertex[PC_TFF_ORDER_VERTICES];
  int      n;
} PcTffOrder;

// Only surviving endpoints need vertices. Normalization can cancel other atoms.
static int pc_tff_order_vertex(PcTffOrder *order, I10Term *term) {
  for (int i = 1; i < order->n; i++) {
    if (i10_eq_term(order->vertex[i], term)) {
      return i;
    }
  }
  order->vertex[order->n] = term;
  return order->n++;
}

static int pc_tff_order_edge(PcTffLit lit, PcTffOrder *order, PcTffOrderEdge *edge) {
  I10Term *term = lit.atom->l;
  if (lit.atom->eq || strcmp(term->fun->name->base, "\x03$less") != 0) {
    return 0;
  }
  // Negating the literal gives x - y <= -1 for x < y, or y - x <= 0 otherwise.
  g_tn_fail = 0;
  TnPoly *lhs = pc_tff_polynomial_with_atoms(term->args[lit.neg ? 0 : 1], PC_TFF_POLY_GROUND, &order->atoms);
  TnPoly *rhs = pc_tff_polynomial_with_atoms(term->args[lit.neg ? 1 : 0], PC_TFF_POLY_GROUND, &order->atoms);
  if (g_tn_fail || lhs == NULL || rhs == NULL || lhs->n + rhs->n > TN_MAX) {
    return 0;
  }
  TnPoly *row = tn_add(lhs, tn_scale(rhs, tn_num(TA_INT, -1)));
  if (g_tn_fail) {
    return 0;
  }
  *edge = (PcTffOrderEdge){.weight = -lit.neg};
  for (int i = 0; i < row->n; i++) {
    const TnMono *m = row->m[i];
    if (m->n == 0) {
      edge->weight -= m->c.n;
    } else if (m->n == 1 && m->c.n == 1 && edge->to == 0) {
      edge->to = pc_tff_order_vertex(order, m->atoms[0]);
    } else if (m->n == 1 && m->c.n == -1 && edge->from == 0) {
      edge->from = pc_tff_order_vertex(order, m->atoms[0]);
    } else {
      return 0;
    }
  }
  return 1;
}

// A disjunction of disequalities and one equation encodes an implication.
// Check that adding the premise equations gives the conclusion exactly.
static int pc_tff_equality_sum(const PcTffClause *clause, int reversed) {
  if (clause->n < 2) {
    return 0;
  }
  I10Vec atoms = {0};
  int conclusions = 0;
  g_tn_fail = 0;
  TnPoly *zero = tn_const(TA_INT, tn_num(TA_INT, 0));
  TnPoly *sum[2] = {zero, zero};
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    if (!lit.atom->eq || (!lit.neg && ++conclusions > 1)) {
      return 0;
    }
    // Each premise contributes once with coefficient +1 or -1. Move the
    // conclusion to the opposite side of the accumulated identity.
    int forward = lit.neg && !(reversed & 1);
    if (lit.neg) {
      reversed >>= 1;
    }
    I10Term *sides[2] = {forward ? lit.atom->l : lit.atom->r,
                         forward ? lit.atom->r : lit.atom->l};
    for (int side = 0; side < 2; side++) {
      TnPoly *p = pc_tff_polynomial_with_atoms(sides[side], PC_TFF_POLY_NUMERIC, &atoms);
      if (p == NULL || g_tn_fail || sum[side]->n + p->n > TN_MAX) {
        return 0;
      }
      for (int j = 0; j < p->n; j++) {
        if (p->m[j]->n > 1) {
          return 0;
        }
      }
      sum[side] = tn_add(sum[side], p);
      if (g_tn_fail) {
        return 0;
      }
    }
  }
  return conclusions == 1 && pc_tff_equal_polynomials(sum[0], sum[1]);
}

static int pc_tff_arithmetic_tautology(const PcTffClause *clause) {
  if (clause->binder != NULL || clause->n == 0) {
    return 0;
  }
  if (clause->lits[0].atom->eq) {
    if (clause->n == 2 && pc_tff_opposite_pivots(clause->lits[0], clause->lits[1])) {
      return 1;
    }
    int orientations = clause->n == 3 ? 4 : 1;
    for (int mask = 0; mask < orientations; mask++) {
      if (pc_tff_equality_sum(clause, mask)) {
        return 1;
      }
    }
    return 0;
  }
  PcTffOrder order = {.n = 1};  // vertex zero is the constant origin
  PcTffOrderEdge edges[PC_TFF_MAX_LITS];
  for (int i = 0; i < clause->n; i++) {
    if (!pc_tff_order_edge(clause->lits[i], &order, &edges[i])) {
      return 0;
    }
  }
  // A negative cycle contradicts the conjunction of the negated literals.
  ta_i128 dist[PC_TFF_ORDER_VERTICES] = {0};
  for (int pass = 0; pass < order.n; pass++) {
    int changed = 0;
    for (int i = 0; i < clause->n; i++) {
      const PcTffOrderEdge *edge = &edges[i];
      ta_i128 next;
      if (__builtin_add_overflow(dist[edge->from], edge->weight, &next)) {
        return 0;
      }
      if (next < dist[edge->to]) {
        dist[edge->to] = next;
        changed = 1;
      }
    }
    if (!changed) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_match_multiset(const PcTffClause *clause, const PcTffLit *lits, int n, int opposite) {
  if (n != clause->n) {
    return 0;
  }
  u8 matched[PC_TFF_MAX_LITS] = {0};
  for (int i = 0; i < n; i++) {
    int j = 0;
    while (j < n && (matched[j] || !pc_tff_same_lit(clause->lits[j], lits[i], opposite))) {
      j++;
    }
    if (j == n) {
      return 0;
    }
    matched[j] = 1;
  }
  return 1;
}

#include "pc_tff_guards.c"

// Earlier typed certificates inline their ground component definitions.
static int pc_tff_avatar_step(const char *rule, const PcTffClause *parent, PcTffClause *out) {
  if (parent->binder != NULL || out->binder != NULL) {
    return 0;
  }
  if (strcmp(rule, "resolution") == 0) {
    return out->n > 0 && pc_tff_match_multiset(parent, out->lits, out->n, 0);
  }
  if (!pc_tff_same_clause(parent, out)) {
    return 0;
  }
  // After inlining a singleton component the split repeats its signed unit.
  if (strcmp(rule, "avatar_split_clause") == 0 && out->n > 0) {
    out->avatar_rule = PC_TFF_AVATAR_SPLIT;
    return 1;
  }
  if (strcmp(rule, "avatar_contradiction_clause") == 0 && out->n > 0) {
    out->avatar_rule = PC_TFF_AVATAR_CONTRADICTION;
    return 1;
  }
  return 0;
}

static int pc_tff_avatar_close(PcTffCheck *check, const PcGt *parents) {
  if (parents->nkid > PC_TFF_MAX_LITS + 1) {
    return 0;
  }
  if (check->guards.n) {
    return pc_tff_guard_close(check, parents, 1);
  }
  const PcTffClause *split = NULL;
  PcTffLit contradictions[PC_TFF_MAX_LITS + 1];
  I10StrSet cited = {0};
  int n = 0;
  for (int i = 0; i < parents->nkid; i++) {
    const PcGt *citation = parents->kid[i];
    int index = pc_tff_parent(check, citation);
    if (index < 0 || i10_ss_has(&cited, citation->functor)) {
      return 0;
    }
    i10_ss_add(&cited, citation->functor);
    const PcTffClause *clause = &check->proof[index];
    if (clause->avatar_rule == PC_TFF_AVATAR_SPLIT) {
      if (split != NULL) {
        return pc_tff_guard_close(check, parents, 0);
      }
      split = clause;
    } else if (clause->avatar_rule == PC_TFF_AVATAR_CONTRADICTION) {
      if (clause->n != 1) {
        return pc_tff_guard_close(check, parents, 0);
      }
      contradictions[n++] = clause->lits[0];
    } else {
      return 0;
    }
  }
  // Each cited unit must contradict a different component of the cited split.
  return split != NULL && pc_tff_match_multiset(split, contradictions, n, 1);
}
