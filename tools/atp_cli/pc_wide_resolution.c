// Rename the second parent after the first. Child variables occupy
// positions outside the substitution bank and must stay rigid.
static int pc_residue_unify(Term a, Term b, int flip, FolSubst *sub) {
  if (!flip) {
    return fol_unify(a, b, sub);
  }
  Term l, r, x, y;
  return pc_plain_eq(a, &l, &r) && pc_plain_eq(b, &x, &y) &&
         fol_unify(l, y, sub) && fol_unify(r, x, sub);
}

// Each child occurrence must be covered. Multiple parent literals may
// cover one occurrence only when they become identical under the same
// substitution, up to orientation of equations.
static int pc_residue_match(const Term *rest, int n, const Term *out, int m, int i,
                            u8 *used, int needed, const FolSubst *sub, u32 *budget) {
  if (i == n) {
    return !needed;
  }
  int neg;
  Term a = pc_lit_atom(rest[i], &neg);
  for (int k = 0; k < m; k++) {
    int j = (i + k) % m;
    if (used[j] && n - i == needed) {
      continue;
    }
    if (!*budget) {
      return 0;
    }
    (*budget)--;
    int sign;
    Term b = pc_lit_atom(out[j], &sign);
    if (neg != sign || term_ext(a) != term_ext(b)) {
      continue;
    }
    for (int flip = 0; flip <= (term_ext(a) == PC_LAB_EQ); flip++) {
      FolSubst trial = *sub;
      if (pc_residue_unify(a, b, flip, &trial)) {
        u8 before = used[j];
        used[j] = 1u;
        if (pc_residue_match(rest, n, out, m, i + 1, used, needed - !before, &trial, budget)) {
          return 1;
        }
        used[j] = before;
      }
    }
  }
  return 0;
}

// A long path can contain many copies of one binary predicate.
// Start with the most structured literals, then visit neighbours
// before trying a new path with entirely unbound variables.
static int pc_residue_order(Term *rest, int n, const FolSubst *sub, u32 *budget) {
  struct {
    u32 vars[FOL_MAX_VAR], count, size;
  } info[PC_VARIANT_LITS];
  u8 known[FOL_MAX_VAR];
  for (u32 v = 0; v < FOL_MAX_VAR; v++) {
    known[v] = sub->bindings[v] != 0;
  }
  for (int i = 0; i < n; i++) {
    u32 before = *budget;
    info[i].count = 0;
    if (!pc_term_vars(rest[i], info[i].vars, &info[i].count, FOL_MAX_VAR, 0u, budget)) {
      return 0;
    }
    info[i].size = before - *budget - info[i].count;
  }
  int order[PC_VARIANT_LITS];
  for (int i = 0; i < n; i++) {
    order[i] = i;
  }
  for (int i = 0; i < n; i++) {
    u32 best = 0;
    int at = i;
    for (int k = i; k < n; k++) {
      int id = order[k];
      u32 score = info[id].size;
      for (u32 v = 0; v < info[id].count; v++) {
        score += 4u * known[info[id].vars[v]];
      }
      if (score > best) {
        best = score;
        at = k;
      }
    }
    int id = order[at];
    order[at] = order[i];
    order[i] = id;
    Term tmp = rest[at];
    rest[at] = rest[i];
    rest[i] = tmp;
    for (u32 v = 0; v < info[id].count; v++) {
      known[info[id].vars[v]] = 1u;
    }
  }
  return 1;
}

static int pc_residue(Term *rest, int n, const Term *out, int m,
                      const FolSubst *sub, u32 *budget) {
  u8 used[PC_VARIANT_LITS] = {0};
  return pc_residue_order(rest, n, sub, budget) &&
         pc_residue_match(rest, n, out, m, 0, used, m, sub, budget);
}

static int pc_factor_instance(const Term *in, int n, Term *out, int m, int eqres) {
  if (m >= n) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  for (int i = 0; i < m; i++) {
    out[i] = thvm_rename_vars(out[i], FOL_MAX_VAR);
  }
  int ok = 0;
  u32 budget = 1u << 16;
  for (int i = 0; i < (eqres ? n : 1) && budget && !ok; i++) {
    FolSubst sub = {0};
    if (eqres) {
      int neg;
      Term a = pc_lit_atom(in[i], &neg), left, right;
      if (!neg || !pc_plain_eq(a, &left, &right) || !fol_unify(left, right, &sub)) {
        continue;
      }
    }
    Term rest[PC_SUP_LITS];
    int len = 0;
    for (int k = 0; k < n; k++) {
      if (!eqres || k != i) {
        rest[len++] = in[k];
      }
    }
    ok = pc_residue(rest, len, out, m, &sub, &budget);
  }
  HEAP_NEXT = mark;
  return ok;
}

static int pc_wide_resolve(Term left, Term right, Term child) {
  Term a[PC_VARIANT_LITS], b[PC_VARIANT_LITS], out[PC_VARIANT_LITS];
  int na = 0, nb = 0, n = 0;
  if (!pc_variant_lits(left, a, &na) || !pc_variant_lits(right, b, &nb) ||
      !pc_clause_read(child, out, &n, PC_VARIANT_LITS, 1) || !na || !nb ||
      na + nb - 2 > PC_VARIANT_LITS || na + nb - 2 < n ||
      (!n && na + nb != 2)) {
    return 0;
  }
  u32 va = pc_max_var(left), vb = pc_max_var(right), vc = pc_max_var(child);
  if (va > FOL_MAX_VAR || vb > FOL_MAX_VAR - va || vc > FOL_MAX_VAR ||
      (n && na + nb - 1 <= PC_SUP_LITS && va + vb <= REWRITE_MAX_VAR && vc <= REWRITE_MAX_VAR)) {
    return 0;
  }
  u64 mark = HEAP_NEXT;
  for (int j = 0; j < nb; j++) {
    b[j] = thvm_rename_vars(b[j], va);
  }
  for (int i = 0; i < n; i++) {
    out[i] = thvm_rename_vars(out[i], FOL_MAX_VAR);
  }
  int ok = 0;
  u32 budget = 1u << 16;
  for (int i = 0; i < na && !ok && budget; i++) {
    int ni;
    Term x = pc_lit_atom(a[i], &ni);
    for (int j = 0; j < nb && !ok && budget; j++) {
      int nj;
      Term y = pc_lit_atom(b[j], &nj);
      if (ni == nj || term_ext(x) != term_ext(y)) {
        continue;
      }
      for (int flip = 0; flip <= (term_ext(x) == PC_LAB_EQ) && !ok && budget; flip++) {
        FolSubst sub = {0};
        if (!pc_residue_unify(x, y, flip, &sub)) {
          continue;
        }
        Term rest[PC_VARIANT_LITS];
        int len = 0;
        for (int k = 0; k < na; k++) {
          if (k != i) {
            rest[len++] = a[k];
          }
        }
        for (int k = 0; k < nb; k++) {
          if (k != j) {
            rest[len++] = b[k];
          }
        }
        ok = pc_residue(rest, len, out, n, &sub, &budget);
      }
    }
  }
  HEAP_NEXT = mark;
  return ok;
}
