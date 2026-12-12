// Match the printed clause in order. A mixed edge consumes the next
// disequality before descending into its left side, so a nested guard
// cannot refer back to its own variable or to a sibling abstraction.
typedef struct {
  PcAlphaMatch vars;
  Term before[PC_SUP_LITS], after[PC_SUP_LITS];
  int nb, na, next, work, replaced;
  u32 variable;
  Term replacement;
  u32 sum, product, negative, less;
} PcErasedFlat;

enum { PC_FLAT_OPAQUE, PC_FLAT_ARITH, PC_FLAT_NUMERAL };

static int pc_erased_flat_kind(const PcErasedFlat *m, Term t) {
  int value;
  if (pc_erased_numeral(t, &value)) {
    return PC_FLAT_NUMERAL;
  }
  if (pc_erased_app(t, m->sum, 2u) || pc_erased_app(t, m->product, 2u) ||
      pc_erased_app(t, m->negative, 1u)) {
    return PC_FLAT_ARITH;
  }
  return PC_FLAT_OPAQUE;
}

static int pc_erased_flat_term(PcErasedFlat *m, Term before, Term after, int context, int depth) {
  if (depth >= PC_TFF_FOF_MAX_DEPTH || --m->work < 0) {
    return 0;
  }
  if (m->replacement && term_tag(before) == TAG_FVR && term_ext(before) == m->variable) {
    m->replaced++;
    before = m->replacement;
  }
  if (term_tag(before) == TAG_FVR) {
    return pc_alpha_rec(before, after, &m->vars, NULL);
  }
  if (term_tag(before) != TAG_CTR) {
    return 0;
  }
  int kind = m->replacement ? PC_FLAT_OPAQUE : pc_erased_flat_kind(m, before);
  if (!m->replacement && context != PC_FLAT_NUMERAL && kind != PC_FLAT_NUMERAL && context != kind) {
    if (m->next == m->na || term_tag(after) != TAG_FVR || m->vars.ba[term_ext(after)] != -1) {
      return 0;
    }
    int neg;
    Term left, right;
    Term guard = pc_lit_atom(m->after[m->next++], &neg);
    if (!neg || !pc_plain_eq(guard, &left, &right) || right != after) {
      return 0;
    }
    // Reserve this name even against original variables first seen later.
    m->vars.ba[term_ext(after)] = -2;
    after = left;
  }
  u32 n = term_ctr_n(before);
  if (!pc_erased_app(after, term_ext(before), n)) {
    return 0;
  }
  for (u32 j = 0u; j < n; j++) {
    if (!pc_erased_flat_term(m, term_ctr_at(before, j), term_ctr_at(after, j), kind, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_erased_flat_match(PcErasedFlat *m, int omit) {
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  for (u32 j = 0u; j < PC_MAX_RVARS; j++) {
    ab[j] = ba[j] = -1;
  }
  m->vars = (PcAlphaMatch){ab, ba, NULL, 0u};
  m->next = 0;
  m->replaced = 0;
  for (int i = 0; i < m->nb; i++) {
    if (i == omit) {
      continue;
    }
    if (m->next == m->na) {
      return 0;
    }
    int neg, sign;
    Term atom = pc_lit_atom(m->before[i], &neg);
    Term other = pc_lit_atom(m->after[m->next++], &sign);
    u32 n = term_ctr_n(atom);
    if (neg != sign || !pc_erased_app(other, term_ext(atom), n)) {
      return 0;
    }
    int context = pc_erased_app(atom, m->less, 2u);
    Term a, b;
    if (omit < 0 && pc_plain_eq(atom, &a, &b)) {
      // A numeral on either side exempts both direct children only.
      int left = pc_erased_flat_kind(m, a), right = pc_erased_flat_kind(m, b);
      context = left > right ? left : right;
    }
    for (u32 j = 0u; j < n; j++) {
      if (!pc_erased_flat_term(m, term_ctr_at(atom, j), term_ctr_at(other, j), context, 0)) {
        return 0;
      }
    }
  }
  return m->next == m->na && (omit < 0 || m->replaced == 1);
}

static int pc_erased_flatten(const PcStep *parent, Term conclusion, int flatten) {
  PcErasedFlat m = {.work = PC_TFF_FOF_MAX_NODES, .sum = pc_lookup("int_sum"),
                    .product = pc_lookup("int_product"), .negative = pc_lookup("int_neg"),
                    .less = pc_lookup("int_less")};
  if (parent->role != PC_ROLE_PLAIN || parent->rule == R_INPUT ||
      pc_max_var(parent->formula) > PC_MAX_RVARS || pc_max_var(conclusion) > PC_MAX_RVARS ||
      !pc_clause_lits(parent->formula, m.before, &m.nb) ||
      !pc_clause_lits(conclusion, m.after, &m.na)) {
    return 0;
  }
  if (flatten) {
    return m.na > m.nb && pc_erased_flat_match(&m, -1);
  }
  if (m.nb != m.na + 1) {
    return 0;
  }
  for (int i = 0; i < m.nb && m.work > 0; i++) {
    int neg;
    Term var, atom = pc_lit_atom(m.before[i], &neg);
    if (!neg || !pc_plain_eq(atom, &m.replacement, &var) ||
        term_tag(m.replacement) != TAG_CTR || term_tag(var) != TAG_FVR) {
      continue;
    }
    m.variable = term_ext(var);
    if (!pc_var_free_in(m.replacement, m.variable) && pc_erased_flat_match(&m, i)) {
      return 1;
    }
  }
  return 0;
}
