// Internally use the same nested conditions as equational detachment.
// Only original Horn clauses, their instances, rewrites and binary
// resolutions reach the certificate. No encoding becomes a premise.
static int det_horn_input(FolClause **clauses, int n) {
  int goals = 0, rules = 0;
  u32 predicates[3u * DET_INPUT], np = 0u, functions[DET_INPUT], nf = 0u;
  for (int i = 0; i < n; i++) {
    FolClause *c = clauses[i];
    if (!c || !c->n_lits || c->n_lits > 3u) {
      return 0;
    }
    if (c->n_lits == 1u && !c->lits[0].sign && fol_atom_is_eq(c->lits[0].atom)) {
      Term a = term_ctr_at(c->lits[0].atom, 0u);
      Term b = term_ctr_at(c->lits[0].atom, 1u);
      u32 lab;
      if (!cnf_is_func_def_side(a, b, &lab) && !cnf_is_func_def_side(b, a, &lab)) {
        return 0;
      }
      functions[nf++] = lab;
      continue;
    }
    u32 pos = 0u;
    for (u32 j = 0u; j < c->n_lits; j++) {
      Term t = c->lits[j].atom;
      if (!det_arity(t, 1u) || pc_ix_of(term_ext(t)) < 0) {
        return 0;
      }
      predicates[np++] = term_ext(t);
      pos += !c->lits[j].sign;
    }
    if (!pos && c->n_lits == 1u) {
      goals++;
    } else if (pos != 1u) {
      return 0;
    }
    rules += c->n_lits == 3u;
  }
  // Definitions rewrite terms, never the outer predicate.
  for (u32 i = 0u; i < nf; i++) {
    for (u32 j = 0u; j < np; j++) {
      if (functions[i] == predicates[j]) {
        return 0;
      }
    }
  }
  return goals == 1 && rules > 0;
}

// A nested binary/unary argument can be implication in expanded
// form. det_compile checks the exact inference and all four laws.
static void det_horn_connectives(DetState *s, const FolClause *c) {
  if (c->n_lits != 3u || s->join) {
    return;
  }
  for (u32 j = 0u; j < 3u; j++) {
    Term atom = c->lits[j].atom;
    if (c->lits[j].sign && det_arity(atom, 1u)) {
      Term t = term_ctr_at(atom, 0u);
      if (det_arity(t, 2u) && det_arity(term_ctr_at(t, 0u), 1u)) {
        s->join = term_ext(t);
        s->neg = term_ext(term_ctr_at(t, 0u));
        return;
      }
    }
  }
}

static Term det_horn_row(DetState *s, const FolClause *c) {
  if (c->n_lits == 1u) {
    return det_eq(s, c->lits[0].atom);
  }
  Term head = 0, premise[2];
  u32 n = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (c->lits[i].sign) {
      premise[n++] = c->lits[i].atom;
    } else {
      head = c->lits[i].atom;
    }
  }
  if (n == 2u && term_tag(term_ctr_at(premise[0], 0u)) == TAG_FVR) {
    Term x = premise[0];
    premise[0] = premise[1];
    premise[1] = x;
  }
  while (n > 0u) {
    head = det_guard(s, premise[--n], head);
  }
  return det_eq(s, head);
}

static int det_horn_emit(DetState *s, Term eq, int negative, const char *rule, int p, int q) {
  if (s->stop || !eq || !det_arity(eq, 2u) || term_ext(eq) != FOL_LAB_EQ ||
      term_ctr_at(eq, 1u) != s->truth) {
    s->stop = 1;
    return 0;
  }
  Term body = term_ctr_at(eq, 0u);
  FolLit lits[3];
  u32 n = 0u;
  while (det_arity(body, 4u) && term_ext(body) == s->test) {
    Term a = term_ctr_at(body, 0u);
    if (negative || n == 2u || !det_arity(a, 1u) ||
        term_ctr_at(body, 1u) != s->truth || term_ctr_at(body, 3u) != s->truth) {
      s->stop = 1;
      return 0;
    }
    lits[n++] = (FolLit){.atom = a, .sign = 1u};
    body = term_ctr_at(body, 2u);
  }
  if (!det_arity(body, 1u)) {
    s->stop = 1;
    return 0;
  }
  lits[n++] = (FolLit){.atom = body, .sign = (u8)negative};
  FolClause c = {lits, n};
  int id = unit_clause(s->fp, &s->steps, &c, rule, p, q);
  if (!id) {
    s->stop = 1;
  }
  return id;
}
