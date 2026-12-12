// Ground real arithmetic. Column zero is the constant, the other columns
// are structurally distinct ground terms in the checked real signature.
enum { PC_REAL_ATOMS = 8, PC_REAL_ROWS = 4 };

typedef struct {
  TaNum c[PC_REAL_ATOMS + 1];
  u32   used;
} PcRealRow;

typedef struct {
  Term atoms[PC_REAL_ATOMS];
  int  n;
} PcRealBasis;

static int pc_real_collect(PcRealBasis *basis, PcRealRow *row, Term t, TaNum scale) {
  if (term_tag(t) != TAG_CTR) {
    return 0;
  }
  if (pc_erased_app(t, pc_lookup("real_sum"), 2u)) {
    return pc_real_collect(basis, row, term_ctr_at(t, 0), scale) &&
           pc_real_collect(basis, row, term_ctr_at(t, 1), scale);
  }
  if (pc_erased_app(t, pc_lookup("real_neg"), 1u)) {
    scale.n = -scale.n;
    return pc_real_collect(basis, row, term_ctr_at(t, 0), scale);
  }
  int product = pc_erased_app(t, pc_lookup("real_product"), 2u);
  if (product) {
    for (u32 side = 0u; side < 2u; side++) {
      const TaNum *k = pc_erased_real_number(term_ctr_at(t, side));
      if (k) {
        TaNum scaled;
        return k->s == TA_REAL && ta_eval(TA_PROD, TA_REAL, (TaNum[]){scale, *k}, &scaled) &&
               pc_real_collect(basis, row, term_ctr_at(t, 1u - side), scaled);
      }
    }
    // Keep a nonlinear ground term opaque. Complementarity and asymmetry
    // of comparisons still apply to the value of the whole product.
  }
  const TaNum *num = pc_erased_real_number(t);
  int col = 0;
  if (num) {
    if (num->s != TA_REAL || !ta_eval(TA_PROD, TA_REAL, (TaNum[]){scale, *num}, &scale)) {
      return 0;
    }
  } else {
    int ix = pc_ix_of(term_ext(t));
    if (ix < 0 || (!product && !strncmp(pc_sym[ix], "real_", 5u))) {
      return 0;
    }
    int i = 0;
    while (i < basis->n && !kbo_eq(basis->atoms[i], t)) {
      i++;
    }
    if (i == basis->n) {
      if (i == PC_REAL_ATOMS) {
        return 0;
      }
      basis->atoms[basis->n++] = t;
    }
    col = i + 1;
  }
  return ta_eval(TA_SUM, TA_REAL, (TaNum[]){row->c[col], scale}, &row->c[col]);
}

static int pc_erased_real_linear(Term formula) {
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (pc_size_capped(formula, 257u) > 256u || pc_max_var(formula) ||
      !pc_clause_lits(formula, lits, &n) || n < 2 || n > PC_REAL_ROWS) {
    return 0;
  }
  PcRealBasis basis = {0};
  PcRealRow   rows[PC_REAL_ROWS], next[PC_REAL_ROWS] = {0};
  u32         all = (1u << n) - 1u;
  int         strict = 0;
  for (int i = 0; i < n; i++) {
    int neg;
    Term atom = pc_lit_atom(lits[i], &neg);
    rows[i].used = 1u << i;
    for (int j = 0; j <= PC_REAL_ATOMS; j++) {
      rows[i].c[j] = (TaNum){TA_REAL, 0, 1};
    }
    // Complements of a<b and ~(a<b) give a-b >= 0 and b-a > 0.
    strict |= neg;
    if (!pc_erased_app(atom, pc_lookup("real_less"), 2u) ||
        !pc_real_collect(&basis, &rows[i], term_ctr_at(atom, neg), (TaNum){TA_REAL, 1, 1}) ||
        !pc_real_collect(&basis, &rows[i], term_ctr_at(atom, 1 - neg), (TaNum){TA_REAL, -1, 1})) {
      return 0;
    }
  }
  // Eliminate by positive combinations only. With at most four rows,
  // unchanged rows plus all positive/negative pairs still fit in four rows.
  for (int k = basis.n; k > 0; k--) {
    int count = 0;
    for (int i = 0; i < n; i++) {
      TaNum pos = rows[i].c[k];
      if (pos.n == 0) {
        if (count == PC_REAL_ROWS) {
          return 0;
        }
        next[count++] = rows[i];
      }
      if (pos.n <= 0) {
        continue;
      }
      for (int j = 0; j < n; j++) {
        TaNum neg = rows[j].c[k];
        if (neg.n >= 0) {
          continue;
        }
        if (count == PC_REAL_ROWS) {
          return 0;
        }
        neg.n = -neg.n;
        PcRealRow *out = &next[count++];
        out->used = rows[i].used | rows[j].used;
        for (int c = 0; c < k; c++) {
          TaNum a, b;
          if (!ta_eval(TA_PROD, TA_REAL, (TaNum[]){neg, rows[i].c[c]}, &a) ||
              !ta_eval(TA_PROD, TA_REAL, (TaNum[]){pos, rows[j].c[c]}, &b) ||
              !ta_eval(TA_SUM, TA_REAL, (TaNum[]){a, b}, &out->c[c])) {
            return 0;
          }
        }
      }
    }
    n = count;
    memcpy(rows, next, (size_t)n * sizeof *rows);
  }
  for (int i = 0; i < n; i++) {
    ta_i128 constant = rows[i].c[0].n;
    if (rows[i].used == all && (constant < 0 || (constant == 0 && strict))) {
      return 1;
    }
  }
  return 0;
}
