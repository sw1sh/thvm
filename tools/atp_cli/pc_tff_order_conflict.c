// Negate the clause. Each disequality gives an undirected equality,
// ~less(x,y) gives x < y and less(x,y) gives y <= x. Require a single
// closed path through every cited edge, starting with a strict one.
static int pc_tff_order_path(const PcTffClause *clause, int left, I10Term *from, I10Term *end) {
  if (!left) {
    return i10_eq_term(from, end);
  }
  for (int i = 0; i < clause->n; i++) {
    if (!(left & (1 << i))) {
      continue;
    }
    PcTffLit lit = clause->lits[i];
    I10Atom *atom = lit.atom;
    I10Term *a = atom->eq ? atom->l : atom->l->args[!lit.neg];
    I10Term *b = atom->eq ? atom->r : atom->l->args[lit.neg];
    int rest = left ^ (1 << i);
    if ((i10_eq_term(from, a) && pc_tff_order_path(clause, rest, b, end)) ||
        (atom->eq && i10_eq_term(from, b) && pc_tff_order_path(clause, rest, a, end))) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_order_conflict(const PcTffClause *clause) {
  if (clause->binder || clause->formula || clause->n < 2 || clause->n > 4) {
    return 0;
  }
  int strict = -1, equalities = 0;
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    if (lit.atom->eq) {
      if (!lit.neg || ++equalities > 2) {
        return 0;
      }
    } else if (strcmp(lit.atom->l->fun->name->base, "\x03$less") != 0) {
      return 0;
    } else if (lit.neg) {
      strict = i;
    }
  }
  if (!equalities || strict < 0) {
    return 0;
  }
  I10Term *edge = clause->lits[strict].atom->l;
  int rest = ((1 << clause->n) - 1) ^ (1 << strict);
  return pc_tff_order_path(clause, rest, edge->args[1], edge->args[0]);
}
