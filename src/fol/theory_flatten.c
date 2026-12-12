// Recursive, unshared theory flattening (Vampire Shell/TheoryFlattening.cpp).
// A literal L[t] becomes L[X] | t != X, with a fresh X for each mixed edge.
typedef struct {
  FolLit lits[FOL_MAX_LITS];
  u32    n, next, limit;
} FolFlatten;

static Term fol_flatten_children(FolFlatten *f, Term t, u8 interpreted, u8 keep, u32 depth) {
  if (depth > FOL_AR_DEPTH) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  Term buf[8];
  Term *kids = n <= 8u ? buf : malloc(sizeof(Term) * (size_t)n);
  if (!kids) {
    return 0;
  }
  u8 changed = 0u;
  Term result = 0;
  for (u32 i = 0u; i < n; i++) {
    Term child = term_ctr_at(t, i);
    kids[i] = child;
    if (term_tag(child) != TAG_CTR || fol_ar_num_of(child)) {
      continue;
    }
    u8 inner = fol_ar_sym_of(child) != NULL;
    u8 split = !keep && interpreted != inner;
    u32 slot = f->n;
    if (split) {
      if (f->n >= g_fol_lit_limit || f->next >= f->limit) {
        goto done;
      }
      f->n++;
      kids[i] = term_new_fvr(f->next++);
    }
    Term body = fol_flatten_children(f, child, inner, 0u, depth + 1u);
    if (!body) {
      goto done;
    }
    if (split) {
      Term eq = term_new_ctr(FOL_LAB_EQ, (Term[]){body, kids[i]}, 2u);
      f->lits[slot] = (FolLit){.atom = eq, .sign = 1u};
    } else {
      kids[i] = body;
    }
    changed |= kids[i] != child;
  }
  result = changed ? term_new_ctr(term_ext(t), kids, n) : t;
done:
  if (kids != buf) {
    free(kids);
  }
  return result;
}

static FolClause *fol_theory_flatten(const FolClause *c, u32 var_limit) {
  if (!fol_arith_on() || c->n_lits >= g_fol_lit_limit) {
    return NULL;
  }
  FolFlatten f;
  f.n = 0u;
  f.next = fol_clause_nvars(c);
  f.limit = var_limit && var_limit < FOL_RENAME_OFFSET ? var_limit : FOL_RENAME_OFFSET;
  u64 mark = HEAP_NEXT, gc = gc_count();
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (f.n >= g_fol_lit_limit) {
      goto skip;
    }
    Term atom = c->lits[i].atom;
    u32 slot = f.n++;
    f.lits[slot] = c->lits[i];
    if (term_tag(atom) != TAG_CTR) {
      continue;
    }
    u8 interpreted = fol_arith_pred(atom);
    u8 keep = 0u;
    if (fol_atom_is_eq(atom)) {
      Term l = term_ctr_at(atom, 0u), r = term_ctr_at(atom, 1u);
      interpreted = fol_ar_sym_of(l) || fol_ar_sym_of(r);
      keep = fol_ar_num_of(l) || fol_ar_num_of(r);
    }
    Term body = fol_flatten_children(&f, atom, interpreted, keep, 0u);
    if (!body) {
      goto skip;
    }
    f.lits[slot].atom = body;
  }
  if (f.n == c->n_lits) {
    return NULL;
  }
  FolClause *out = fol_clause_new(f.n);
  if (out) {
    memcpy(out->lits, f.lits, f.n * sizeof(FolLit));
    return out;
  }
skip:
  if (gc_count() == gc) {
    HEAP_NEXT = mark;
  }
  return NULL;
}

// A guard with an uninterpreted left side has no polynomial sort.
// Unification checks the occurs condition and substitutes in every survivor.
static FolClause *fol_flatten_eliminate(const FolClause *c) {
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    if (c->lits[i].sign && fol_atom_is_eq(a) && term_tag(term_ctr_at(a, 1u)) == TAG_FVR &&
        term_tag(term_ctr_at(a, 0u)) == TAG_CTR) {
      Term x = term_ctr_at(a, 1u);
      u8 used = 0u;
      for (u32 j = 0u; j < c->n_lits && !used; j++) {
        used = j != i && fol_ar_occurs(c->lits[j].atom, x, 0u);
      }
      if (!used) {
        continue;
      }
      FolClause *d = fol_reflex_resolve(c, i);
      if (d) {
        return d;
      }
    }
  }
  return NULL;
}
