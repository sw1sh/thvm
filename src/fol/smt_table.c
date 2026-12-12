// Refute a bad read or an equal pair of reads at distinct indices in
// [0,N). All N ground equations must hold in this same AVATAR model.
enum { CNF_SMT_TABLE_MAX = 16 };

static int cnf_smt_table_num(Term t) {
  const FolArNum *num = fol_ar_num_of(t);
  if (!num || num->s != FOL_AR_INT || num->d != 1 || num->n < 0 ||
      num->n > CNF_SMT_TABLE_MAX || term_ctr_n(t)) {
    return -1;
  }
  return (int)num->n;
}

static int cnf_smt_table_less(Term atom) {
  const FolArSym *op = fol_ar_sym_of(atom);
  return op && op->kind == FOL_AR_K_OP && op->s == FOL_AR_INT && op->op == FOL_AR_LESS;
}

static int cnf_smt_table_index(const CnfState *s, Term t) {
  return term_tag(t) == TAG_CTR && !fol_arith_symbol(term_ext(t)) &&
         ((!term_ctr_n(t) && g_fol_ar_hooks.int_constant(term_ext(t))) ||
          cnf_smt_int_has(s->smt_ints, term_ext(t), term_ctr_n(t)));
}

static int cnf_smt_table_bounds(const FolLit *lits, u32 n, Term index, int size, u32 *pair) {
  pair[0] = pair[1] = n;
  for (u32 j = 0u; j < n; j++) {
    Term atom = lits[j].atom;
    if (!cnf_smt_table_less(atom) || !term_eq_struct(term_ctr_at(atom, 0), index)) {
      continue;
    }
    int bound = cnf_smt_table_num(term_ctr_at(atom, 1));
    if (lits[j].sign && !bound) {
      pair[0] = j;
    } else if (!lits[j].sign && bound >= 2 && (!size || size == bound)) {
      pair[1] = j;
      size = bound;
    }
  }
  return pair[0] < n && pair[1] < n ? size : 0;
}

static int cnf_smt_table_occurrences(Term t, Term index, u32 depth) {
  if (depth >= 96u) {
    return 2;
  }
  if (term_eq_struct(t, index)) {
    return 1;
  }
  int count = 0;
  for (u32 j = 0u; j < term_ctr_n(t) && count < 2; j++) {
    count += cnf_smt_table_occurrences(term_ctr_at(t, j), index, depth + 1u);
  }
  return count;
}

static int cnf_smt_table_rows(const FolLit *lits, u32 n, Term read, Term index, int size,
                              int injective, u32 *rows) {
  u32 seen = 0u, values = 0u;
  for (u32 j = 0u; j < n; j++) {
    Term atom = lits[j].atom;
    if (lits[j].sign || !fol_atom_is_eq(atom)) {
      continue;
    }
    for (u32 side = 0u; side < 2u; side++) {
      int value = cnf_smt_table_num(term_ctr_at(atom, side));
      Term args[2];
      if (value < 0 || value >= size ||
          !cnf_smt_nested_diff(read, term_ctr_at(atom, 1u - side), args) ||
          !term_eq_struct(args[0], index)) {
        continue;
      }
      int key = cnf_smt_table_num(args[1]);
      if (key < 0 || key >= size || (seen & (1u << key)) ||
          (injective && (values & (1u << value)))) {
        continue;
      }
      rows[key] = j;
      seen |= 1u << key;
      values |= 1u << value;
    }
  }
  return seen == (1u << size) - 1u;
}

static void cnf_smt_table(CnfState *s, const u32 *ids, u32 n) {
  if (n < 5u || !g_fol_ar_hooks.int_result || !g_fol_ar_hooks.int_constant ||
      g_fol_tyeq_hi > g_fol_tyeq_lo) {
    return;
  }
  FolLit lits[CNF_AR_CAND];
  for (u32 i = 0u; i < n; i++) {
    lits[i] = s->clauses[ids[i]]->lits[0];
  }
  u32 budget = CNF_SMT_FOCUS;
  for (u32 i = 0u; i < n; i++) {
    Term atom = lits[i].atom;
    int injective = fol_atom_is_eq(atom) && !lits[i].sign;
    if (!injective && !cnf_smt_table_less(atom)) {
      continue;
    }
    Term read = term_ctr_at(atom, 0), other = term_ctr_at(atom, 1);
    if (term_ctr_n(read) != 1u || !g_fol_ar_hooks.int_result(term_ext(read))) {
      continue;
    }
    Term index[2];
    int bound = cnf_smt_table_num(other);
    if (injective) {
      if (!cnf_smt_nested_diff(read, other, index) ||
          !cnf_smt_table_index(s, index[0]) || !cnf_smt_table_index(s, index[1])) {
        continue;
      }
    } else if (lits[i].sign ? bound < 2 : bound != 0) {
      continue;
    }
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    // A range violation identifies the unknown index by comparison
    // with row zero. An injectivity violation supplies both indices.
    for (u32 j = 0u; j < n; j++) {
      Term eq = lits[j].atom;
      if (!fol_atom_is_eq(eq) || lits[j].sign != injective) {
        continue;
      }
      Term x = term_ctr_at(eq, 0), y = term_ctr_at(eq, 1);
      if (injective) {
        if (!((term_eq_struct(index[0], x) && term_eq_struct(index[1], y)) ||
              (term_eq_struct(index[0], y) && term_eq_struct(index[1], x)))) {
          continue;
        }
      } else {
        Term row = cnf_smt_table_num(x) >= 0 ? y : x;
        if (!cnf_smt_nested_diff(read, row, index) || cnf_smt_table_num(index[1]) != 0 ||
            !cnf_smt_table_index(s, index[0])) {
          continue;
        }
      }
      if (!budget--) {
        return;
      }
      u32 core[6 + CNF_SMT_TABLE_MAX];
      u32 prefix = injective ? 6u : 3u;
      int size = cnf_smt_table_bounds(lits, n, index[0], bound > 0 ? bound : 0, core);
      if (!size || prefix + size > g_fol_lit_limit ||
          (injective && !cnf_smt_table_bounds(lits, n, index[1], size, core + 2)) ||
          cnf_smt_table_occurrences(read, index[0], 0u) != 1 ||
          !cnf_smt_table_rows(lits, n, read, index[0], size, injective, core + prefix)) {
        continue;
      }
      if (injective) {
        core[4] = j;
      }
      core[prefix - 1u] = i;
      u32 before = s->smt_conflicts;
      cnf_arith_close(s, lits, ids, core, prefix + size, 1u);
      s->smt_nested_used |= s->smt_conflicts != before;
      return;
    }
  }
}
