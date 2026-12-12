static int pc_tff_uwa_interpreted(I10Term *a, I10Term *b) {
  if (a->var != NULL || b->var != NULL) {
    return 0;
  }
  TaNum number;
  int x = pc_tff_integer(a, &number), y = pc_tff_integer(b, &number);
  return !(x && y) && (x || y || pc_tff_ring_op(a) >= 0 || pc_tff_ring_op(b) >= 0);
}

static int pc_tff_uwa_take(const PcTffClause *out, u8 *used, const I10Atom *atom, int neg) {
  for (int i = 0; i < out->n; i++) {
    PcTffLit lit = out->lits[i];
    if (used[i] || lit.neg != neg || atom->eq != lit.atom->eq) {
      continue;
    }
    if (tff_proof_eq_atom(atom, lit.atom) ||
        (atom->eq && i10_eq_term(atom->l, lit.atom->r) && i10_eq_term(atom->r, lit.atom->l))) {
      used[i] = 1;
      return 1;
    }
  }
  return 0;
}

// Superpose at a common application root. The matching arguments fix
// the substitution. One immediate clash remains as a negative equality.
static int pc_tff_uwa_root(I10VSet vars, I10Form **parts, int pivot,
                           I10Term *pattern, I10Term *replacement,
                           I10Term *ground, I10Term *other, const PcTffClause *out) {
  if (pattern->var != NULL || pattern->fun != ground->fun || pattern->nargs != ground->nargs ||
      pattern->nargs == 0 || pc_tff_ring_op(pattern) >= 0) {
    return 0;
  }
  I10Term *values[PC_TFF_BINDINGS] = {0};
  I10Subst subst = {vars.v, values, vars.n};
  int clash = -1;
  for (int i = 0; i < pattern->nargs; i++) {
    I10Term *x = pattern->args[i], *y = ground->args[i];
    if (x->var != NULL || x->fun == y->fun) {
      if (pc_tff_match_pattern(x, y, &subst)) {
        continue;
      }
      if (x->var == NULL) {
        return 0;
      }
    }
    if (clash >= 0) {
      return 0;
    }
    clash = i;
  }
  if (clash < 0) {
    return 0;
  }
  I10Name *kept = out->binder;
  for (int i = 0; i < vars.n; i++) {
    if (values[i] == NULL) {
      if (kept == NULL) {
        return 0;
      }
      values[i] = i10_var_term(kept);
      kept = NULL;
    }
  }
  I10Term *x = i10_subst_term(pattern->args[clash], &subst);
  I10Term *y = ground->args[clash];
  if (kept != NULL || x->fun == y->fun || !pc_tff_uwa_interpreted(x, y)) {
    return 0;
  }
  u8 used[PC_TFF_MAX_LITS] = {0};
  I10Term *result = i10_subst_term(replacement, &subst);
  if (!pc_tff_uwa_take(out, used, i10_atom(1, x, y), 1) ||
      !pc_tff_uwa_take(out, used, i10_atom(1, result, other), 0)) {
    return 0;
  }
  for (int i = 0; i < out->n - 1; i++) {
    if (i != pivot) {
      I10Lit *lit = i10_subst_lit(parts[i]->lit, &subst);
      if (!pc_tff_uwa_take(out, used, lit->a, lit->neg)) {
        return 0;
      }
    }
  }
  return 1;
}

static int pc_tff_uwa_clause(I10Form *source, I10Atom *unit, const PcTffClause *out) {
  I10VSet vars = pc_tff_strip_universal(&source);
  int n = source->kind == I10F_OR ? source->n : 1;
  I10Form **parts = source->kind == I10F_OR ? source->k : &source;
  if (n < 1 || n + 1 != out->n || vars.n > PC_TFF_BINDINGS) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    if (parts[i]->kind != I10F_LIT) {
      return 0;
    }
  }
  if (i10_free(source).n != vars.n) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    I10Lit *lit = parts[i]->lit;
    if (lit->neg || !lit->a->eq) {
      continue;
    }
    I10Term *sides[] = {lit->a->l, lit->a->r};
    I10Term *target[] = {unit->l, unit->r};
    for (int a = 0; a < 2; a++) {
      for (int b = 0; b < 2; b++) {
        if (pc_tff_uwa_root(vars, parts, i, sides[a], sides[1 - a],
                            target[b], target[1 - b], out)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

static int pc_tff_uwa_superposition(PcTffCheck *check, const PcTffRecord *record,
                                    PcTffClause *out) {
  const PcGt *info = record->source->kid[1], *parents = record->source->kid[2];
  if (record->role != PC_ROLE_PLAIN || !pc_tff_status(info, "thm") || info->nkid != 1 ||
      !parents->is_list || parents->lossy || parents->nkid != 2 ||
      !pc_tff_prepare(check, record->formula, out, 0)) {
    return 0;
  }
  int id[2];
  for (int i = 0; i < 2; i++) {
    id[i] = pc_tff_checked_parent(check, parents->kid[i]);
    if (id[i] < 0 || ((PcTffRecord *)pc_tff_steps.v[id[i]])->role == PC_ROLE_CONJ) {
      return 0;
    }
  }
  if (id[0] == id[1]) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    const PcTffClause *unit = &check->proof[id[i]];
    if (unit->formula != NULL || unit->binder != NULL) {
      continue;
    }
    PcTffClause residual = *out;
    int pivot = 0;
    if (unit->avatar_rule == PC_TFF_GUARD_COMPONENT) {
      // Remove only the assumption carried from the cited equation.
      pivot = unit->lits[0].neg;
      PcTffLit guard = unit->lits[1 - pivot];
      int j = 0;
      while (j < residual.n && !pc_tff_same_lit(guard, residual.lits[j], 0)) {
        j++;
      }
      if (j == residual.n || !guard.neg) {
        continue;
      }
      residual.n--;
      residual.lits[j] = residual.lits[residual.n];
    } else if (unit->n != 1) {
      continue;
    }
    if (unit->lits[pivot].neg || !unit->lits[pivot].atom->eq) {
      continue;
    }
    const PcTffRecord *parent = pc_tff_steps.v[id[1 - i]];
    I10Form *source = pc_tff_normalized(check, parent->formula);
    if (source != NULL && pc_tff_uwa_clause(source, unit->lits[pivot].atom, &residual)) {
      return 1;
    }
  }
  return 0;
}
