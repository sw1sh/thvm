// Vampire 5.0.1 Inferences/Cancellation.cpp:33-82,97-178. The sides
// are multisets of summands, not collected polynomials. In particular,
// X + 2*X < 2*X pairs X with 2*X before copying the remaining 2*X.

// Kernel/Theory.cpp:215-224,318-331. Smaller denominators precede
// larger ones. For equal absolute numerators the positive one comes first.
static u8 fol_cancel_precedes(FolArNum a, FolArNum b) {
  if (a.d != b.d) {
    return a.d < b.d;
  }
  fol_ar_i128 x = fol_ar_abs(a.n), y = fol_ar_abs(b.n);
  return x != y ? x < y : a.n > b.n;
}

static int fol_cancel_mono_cmp(const FolArMono *a, const FolArMono *b) {
  if (a->deg != b->deg) {
    return (a->deg < b->deg) ? -1 : 1;
  }
  for (u32 i = 0; i < a->deg; i++) {
    int c = fol_ar_tcmp(a->at[i], b->at[i], 0u);
    if (c != 0) {
      return c;
    }
  }
  return 0;
}

// p as a right-nested sum, the constant first, then by degree and atoms (its
// monomials sorted in place); 0 when a label is missing.
static Term fol_cancel_term(FolArPoly *p) {
  for (u32 i = 1u; i < p->n; i++) {
    FolArMono m = p->m[i];
    u32 j = i;
    while (j > 0u && fol_cancel_mono_cmp(&p->m[j - 1u], &m) > 0) {
      p->m[j] = p->m[j - 1u];
      j--;
    }
    p->m[j] = m;
  }
  if (p->n == 0u) {
    FolArNum zero = {p->s, 0, 1};
    return fol_ar_num_term(&zero);
  }
  Term t = 0;
  for (u32 i = p->n; i-- > 0u;) {
    const FolArMono *m = &p->m[i];
    Term f = 0;
    for (u32 j = m->deg; j-- > 0u;) {
      f = (f == 0) ? m->at[j] : fol_ar_app(FOL_AR_PROD, p->s, m->at[j], f);
      if (f == 0) {
        return 0;
      }
    }
    FolArNum c = m->c;
    c.s = p->s;
    if (f == 0) {
      f = fol_ar_num_term(&c);
    } else if (c.n == -1 && c.d == 1) {
      f = fol_ar_app(FOL_AR_NEG, p->s, f, 0);
    } else if (c.n != 1 || c.d != 1) {
      f = fol_ar_app(FOL_AR_PROD, p->s, fol_ar_num_term(&c), f);
    }
    if (f == 0) {
      return 0;
    }
    t = (t == 0) ? f : fol_ar_app(FOL_AR_SUM, p->s, f, t);
    if (t == 0) {
      return 0;
    }
  }
  return t;
}

// Kernel/PolynomialNormalizer.cpp:83-165,267-327. A sum inside a
// product stays one factor. Keep nested sums and applications opaque.
static u8 fol_cancel_factor(FolArMono *m, Term t, u32 depth) {
  if (depth > FOL_AR_DEPTH || (term_tag(t) != TAG_CTR && term_tag(t) != TAG_FVR)) {
    return 0u;
  }
  const FolArSym *op = fol_ar_sym_of(t);
  if (op) {
    if (op->s != m->c.s) {
      return 0u;
    }
    if (op->kind == FOL_AR_K_NUM) {
      const FolArNum *num = fol_ar_num_of(t);
      return term_ctr_n(t) == 0u && num && num->d > 0 && num->d <= FOL_AR_LIM &&
             num->n >= -FOL_AR_LIM && num->n <= FOL_AR_LIM && fol_ar_mul(&m->c, num, &m->c);
    }
    switch ((FolArOp)op->op) {
      case FOL_AR_PROD:
        return term_ctr_n(t) == 2u && fol_cancel_factor(m, term_ctr_at(t, 0u), depth + 1u) &&
               fol_cancel_factor(m, term_ctr_at(t, 1u), depth + 1u);
      case FOL_AR_NEG:
        m->c.n = -m->c.n;
        return term_ctr_n(t) == 1u && fol_cancel_factor(m, term_ctr_at(t, 0u), depth + 1u);
      case FOL_AR_SCALE:
        return fol_ar_mul(&m->c, &g_fol_ar_scale[op->num], &m->c) &&
               fol_cancel_factor(m, term_ctr_at(t, 0u), depth + 1u);
      case FOL_AR_SUM:
        if (term_ctr_n(t) != 2u) {
          return 0u;
        }
        break;
      default:
        return 0u;
    }
  }
  if (m->deg == FOL_AR_DEG) {
    return 0u;
  }
  u32 j = m->deg++;
  while (j && fol_ar_tcmp(t, m->at[j - 1u], 0u) < 0) {
    m->at[j] = m->at[j - 1u];
    j--;
  }
  m->at[j] = t;
  return !g_fol_ar_fail;
}

static u8 fol_cancel_read(FolArPoly *p, Term t, u32 depth) {
  if (depth > FOL_AR_DEPTH || p->n == FOL_AR_MONOS) {
    return 0u;
  }
  const FolArSym *op = fol_ar_sym_of(t);
  if (op && op->kind == FOL_AR_K_OP && op->op == FOL_AR_SUM) {
    return op->s == p->s && term_ctr_n(t) == 2u &&
           fol_cancel_read(p, term_ctr_at(t, 0u), depth + 1u) &&
           fol_cancel_read(p, term_ctr_at(t, 1u), depth + 1u);
  }
  FolArMono m = {.c = {p->s, 1, 1}};
  if (!fol_cancel_factor(&m, t, depth)) {
    return 0u;
  }
  // Kernel/Polynomial.hpp:733-734 compares like factors by numeric
  // coefficient, not by the precedence used to choose the residual.
  u32 j = p->n++;
  while (j) {
    const FolArMono *last = &p->m[j - 1u];
    int cmp = fol_cancel_mono_cmp(&m, last);
    if (!cmp) {
      fol_ar_i128 a, b;
      if (!fol_ar_mul_ok(m.c.n, last->c.d, &a) || !fol_ar_mul_ok(last->c.n, m.c.d, &b)) {
        return 0u;
      }
      cmp = (a > b) - (a < b);
    }
    if (cmp >= 0) {
      break;
    }
    p->m[j] = *last;
    j--;
  }
  p->m[j] = m;
  return !g_fol_ar_fail;
}

static u8 fol_cancel_merge(FolArPoly *l, FolArPoly *r) {
  u32 i = 0u, j = 0u, nl = 0u, nr = 0u;
  u8 changed = 0u;
  while (i < l->n && j < r->n) {
    int cmp = fol_cancel_mono_cmp(&l->m[i], &r->m[j]);
    if (cmp < 0) {
      l->m[nl++] = l->m[i++];
    } else if (cmp > 0) {
      r->m[nr++] = r->m[j++];
    } else {
      FolArNum a = l->m[i].c, b = r->m[j].c;
      if (!fol_ar_num_same(&a, &b)) {
        FolArNum x, y = b;
        y.n = -y.n;
        if (!fol_ar_add(&a, &y, &x)) {
          return 0u;
        }
        y = x;
        y.n = -y.n;
        u8 left  = fol_cancel_precedes(x, a);
        u8 right = fol_cancel_precedes(y, b);
        if (left != right ? right : fol_cancel_precedes(y, x)) {
          r->m[j].c = y;
          r->m[nr++] = r->m[j];
        } else {
          l->m[i].c = x;
          l->m[nl++] = l->m[i];
        }
      }
      changed = 1u;
      i++;
      j++;
    }
  }
  while (i < l->n) {
    l->m[nl++] = l->m[i++];
  }
  while (j < r->n) {
    r->m[nr++] = r->m[j++];
  }
  l->n = nl;
  r->n = nr;
  return changed && !g_fol_ar_fail;
}

static Term fol_cancel_atom(Term atom) {
  if (term_tag(atom) != TAG_CTR || term_ctr_n(atom) != 2u) {
    return 0;
  }
  Term a = term_ctr_at(atom, 0u), b = term_ctr_at(atom, 1u);
  const FolArSym *op = fol_ar_sym_of(atom);
  if (fol_atom_is_eq(atom)) {
    // In the erased signature require numeric sort evidence at a root.
    op = fol_ar_sym_of(a);
    if (!op) {
      op = fol_ar_sym_of(b);
    }
    if (!op) {
      return 0;
    }
  } else if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_LESS) {
    return 0;
  }
  if (op->s >= FOL_AR_NSORTS) {
    return 0;
  }
  FolArPoly l = {.s = op->s}, r = {.s = op->s};
  if (!fol_cancel_read(&l, a, 0u) || !fol_cancel_read(&r, b, 0u) || !fol_cancel_merge(&l, &r)) {
    return 0;
  }
  Term x = fol_ar_written(fol_cancel_term(&l));
  Term y = fol_ar_written(fol_cancel_term(&r));
  if (!x || !y || g_fol_ar_fail || (kbo_eq(x, a) && kbo_eq(y, b))) {
    return 0;
  }
  return term_new_ctr(term_ext(atom), (Term[]){x, y}, 2u);
}

static FolClause *fol_arith_cancel(const FolClause *c) {
  if (!c || !fol_arith_on()) {
    return NULL;
  }
  FolClause *out = NULL;
  for (u32 i = 0u; i < c->n_lits; i++) {
    g_fol_ar_fail = 0u;
    Term atom = fol_cancel_atom(c->lits[i].atom);
    g_fol_ar_fail = 0u;
    if (!atom) {
      continue;
    }
    if (!out) {
      out = fol_clause_new(c->n_lits);
      if (!out) {
        return NULL;
      }
      memcpy(out->lits, c->lits, (size_t)c->n_lits * sizeof(FolLit));
    }
    out->lits[i].atom = atom;
  }
  return out;
}
