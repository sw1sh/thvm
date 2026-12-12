#define PC_TFF_CERT_STEPS 64
#define PC_TFF_CERT_PRODUCT_DEGREE 8
#define PC_TFF_CERT_ROWS (PC_TFF_MAX_LITS + PC_TFF_CERT_STEPS)

typedef struct {
  TnPoly *poly;
  int     rel;
  int     used;
} PcTffRow;

typedef struct {
  I10StrMap ids;
  I10Vec    atoms;
  PcTffRow  rows[PC_TFF_CERT_ROWS];
  int       n;
} PcTffCertificate;

// The generator prints signed integer multipliers bounded by TV_BIG.
// Parse the complete span to reject quotes, suffixes and truncated values.
static int pc_tff_cert_number(const char *p, const char *end, long long *number) {
  int negative = p < end && *p == '-';
  p += negative;
  if (p == end || *p < '0' || *p > '9') {
    return 0;
  }
  long long value = 0;
  do {
    int digit = *p++ - '0';
    if (value > (TV_BIG - digit) / 10) {
      return 0;
    }
    value = value * 10 + digit;
  } while (p < end && *p >= '0' && *p <= '9');
  *number = negative ? -value : value;
  return pc_gt_ws(p) == end;
}

static int pc_tff_cert_scalar(const PcGt *g, long long *value) {
  return pc_tff_gt(g, NULL, 0) && pc_tff_cert_number(g->b, g->e, value);
}

// The general annotation parser deliberately discards parent details.
// Here the colon denotes a coefficient, so consume it from the saved span.
static int pc_tff_cert_weight(const PcGt *g, long long *value) {
  if (!g->lossy || g->is_list || g->nkid || *g->b == '\'' || *g->b == '"') {
    return 0;
  }
  const char *p = pc_gt_ws(g->b + strlen(g->functor));
  return p < g->e && *p == ':' && pc_tff_cert_number(pc_gt_ws(p + 1), g->e, value) && *value != 0;
}

static int pc_tff_cert_combine(PcTffCertificate *cert, const PcGt *terms, PcTffRow *out) {
  if (!terms->is_list || terms->lossy || terms->nkid == 0 || terms->nkid > cert->n) {
    return 0;
  }
  u8 seen[PC_TFF_CERT_ROWS] = {0};
  out->poly = tn_const(TA_INT, tn_num(TA_INT, 0));
  out->rel = TV_EQ;
  for (int i = 0; i < terms->nkid; i++) {
    const PcGt *item = terms->kid[i];
    long long coefficient;
    if (!pc_tff_cert_weight(item, &coefficient)) {
      return 0;
    }
    int id = *i10_sm_slot(&cert->ids, item->functor) - 1;
    if (id < 0 || seen[id]) {
      return 0;
    }
    seen[id] = 1;
    PcTffRow *row = &cert->rows[id];
    if (!row->poly || (coefficient < 0 && row->rel != TV_EQ) ||
        row->poly->n + out->poly->n > TN_MAX) {
      return 0;
    }
    row->used = 1;
    if (row->rel != TV_EQ && out->rel != TV_GT) {
      out->rel = row->rel;
    }
    out->poly = tn_add(out->poly, tn_scale(row->poly, tn_num(TA_INT, coefficient)));
    if (g_tn_fail) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_cert_divide(PcTffRow *row, long long divisor, int cut) {
  if (divisor <= 0 || (cut && row->rel != TV_GT)) {
    return 0;
  }
  TnPoly *p = row->poly;
  TnPoly *q = tn_new(TA_INT, p->n);
  for (int i = 0; i < p->n; i++) {
    const TnMono *m = p->m[i];
    TaNum c = m->c;
    if (c.d != 1 || ((cut || m->n) && c.n % divisor != 0)) {
      return 0;
    }
    c.n = ta_floor_div(c.n, divisor);
    if (c.n != 0) {
      q->m[q->n++] = tn_mono(c, m->atoms, m->keys, m->n);
    }
  }
  if (cut) {
    if (q->n == TN_MAX) {
      return 0;
    }
    q = tn_add(q, tn_const(TA_INT, tn_num(TA_INT, -1)));
  }
  row->rel = TV_GE;
  row->poly = q;
  return !g_tn_fail;
}

static PcTffRow *pc_tff_cert_factor(PcTffCertificate *cert, const PcGt *ref) {
  if (!pc_tff_gt(ref, NULL, 0) || *ref->b == '\'') {
    return NULL;
  }
  int id = *i10_sm_slot(&cert->ids, ref->functor);
  if (!id || !cert->rows[id - 1].poly) {
    return NULL;
  }
  return &cert->rows[id - 1];
}

// Only admit a bare integer constant already checked in the lemma. Use
// the same atom index as its hypothesis rows, including inside products.
static TnPoly *pc_tff_cert_term(PcTffCertificate *cert, const PcGt *term) {
  if (!pc_tff_gt(term, "$fot", 1) || *term->b != '$') {
    return NULL;
  }
  const PcGt *symbol = term->kid[0];
  if (!pc_tff_gt(symbol, NULL, 0) || *symbol->b < 'a' || *symbol->b > 'z') {
    return NULL;
  }
  for (const char *p = symbol->functor; *p; p++) {
    if (*p != '_' && !isalnum((unsigned char)*p)) {
      return NULL;
    }
  }
  for (int i = 0; i < cert->atoms.n; i++) {
    I10Term *atom = cert->atoms.v[i];
    if (atom->nargs == 0 && strcmp(atom->fun->name->base, symbol->functor) == 0) {
      return tn_atom_key(TA_INT, atom, i10_fmt("%d", i));
    }
  }
  return NULL;
}

static int pc_tff_cert_degree(const TnPoly *poly) {
  int degree = 0;
  for (int i = 0; i < poly->n; i++) {
    if (poly->m[i]->n > degree) {
      degree = poly->m[i]->n;
    }
  }
  return degree;
}

// tff_cert.c, tc_check: TV_I_PROD and TV_I_TPROD. An arbitrary factor
// can multiply an equation only. Two strict bounds give a strict product.
static int pc_tff_cert_product(PcTffCertificate *cert, const PcGt *step, PcTffRow *row) {
  PcTffRow *a = pc_tff_cert_factor(cert, step->kid[1]);
  if (!a || *step->b == '\'') {
    return 0;
  }
  TnPoly *factor;
  if (a->rel == TV_EQ) {
    factor = pc_tff_cert_term(cert, step->kid[2]);
    if (!factor) {
      return 0;
    }
    row->rel = TV_EQ;
  } else {
    PcTffRow *b = pc_tff_cert_factor(cert, step->kid[2]);
    if (!b || b->rel == TV_EQ) {
      return 0;
    }
    factor = b->poly;
    b->used = 1;
    row->rel = a->rel == TV_GT && b->rel == TV_GT ? TV_GT : TV_GE;
  }
  // TN_MAX bounds monomial count. Repeated squaring can still double
  // the degree of a single monomial at each step.
  if (pc_tff_cert_degree(a->poly) + pc_tff_cert_degree(factor) > PC_TFF_CERT_PRODUCT_DEGREE) {
    return 0;
  }
  row->poly = tn_mul(a->poly, factor);
  a->used = 1;
  return !g_tn_fail;
}

static int pc_tff_cert_sum(PcTffCertificate *cert, const PcGt *sum) {
  PcTffRow result = {0};
  long long k;
  if (!pc_tff_gt(sum, "sum", 2) || !pc_tff_cert_scalar(sum->kid[1], &k) ||
      !pc_tff_cert_combine(cert, sum->kid[0], &result)) {
    return 0;
  }
  TnPoly *constant = tn_const(TA_INT, tn_num(TA_INT, k));
  return pc_tff_equal_polynomials(result.poly, constant) &&
         (result.rel == TV_EQ ? k != 0 : result.rel == TV_GT ? k <= 0 : k < 0);
}

static const PcGt *pc_tff_certificate_steps(const PcGt *src) {
  if (!pc_tff_gt(src, "introduced", 2) || !pc_tff_gt(src->kid[0], "tautology", 0)) {
    return NULL;
  }
  const PcGt *info = src->kid[1];
  if (!info->is_list || info->lossy || info->nkid != 2 ||
      !pc_tff_gt(info->kid[0], "arithmetic_lemma", 0) || !pc_tff_gt(info->kid[1], "certificate", 1)) {
    return NULL;
  }
  const PcGt *steps = info->kid[1]->kid[0];
  return steps->is_list && !steps->lossy && steps->nkid > 0 && steps->nkid <= PC_TFF_CERT_STEPS &&
         pc_tff_gt(steps->kid[steps->nkid - 1], "sum", 2) ? steps : NULL;
}

static int pc_tff_certificate(const PcTffClause *clause, const PcGt *steps) {
  if (clause->binder != NULL || clause->n == 0) {
    return 0;
  }
  PcTffCertificate cert = {0};
  g_tn_fail = 0;
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    PcTffRow *row = &cert.rows[i];
    *i10_sm_slot(&cert.ids, i10_fmt("h%d", i + 1)) = ++cert.n;
    // The complement of a positive equality is a disequality. It
    // cannot supply a linear row, even when present in a case split.
    if (lit.atom->eq && !lit.neg) {
      continue;
    }
    row->rel = lit.atom->eq ? TV_EQ : lit.neg ? TV_GT : TV_GE;
    row->poly = pc_tff_difference_row(lit, &cert.atoms);
    if (!row->poly || g_tn_fail) {
      return 0;
    }
  }
  int cuts = 0, rounds = 0, products = 0, equations = 0;
  for (int i = 0; i < steps->nkid - 1; i++) {
    const PcGt *step = steps->kid[i];
    PcTffRow *row = &cert.rows[cert.n];
    const char *name;
    if (pc_tff_gt(step, "product", 3)) {
      if (!pc_tff_cert_product(&cert, step, row)) {
        return 0;
      }
      name = row->rel == TV_EQ ? i10_fmt("q%d", ++equations) : i10_fmt("p%d", ++products);
    } else {
      int cut = pc_tff_gt(step, "cut", 3);
      if (!cut && !pc_tff_gt(step, "rounding", 3)) {
        return 0;
      }
      name = cut ? i10_fmt("c%d", ++cuts) : i10_fmt("r%d", ++rounds);
      long long divisor;
      if (!pc_tff_cert_scalar(step->kid[2], &divisor) || !pc_tff_cert_combine(&cert, step->kid[1], row) ||
          !pc_tff_cert_divide(row, divisor, cut)) {
        return 0;
      }
    }
    if (!pc_tff_gt(step->kid[0], name, 0) || *step->kid[0]->b == '\'') {
      return 0;
    }
    *i10_sm_slot(&cert.ids, name) = ++cert.n;
  }
  if (!pc_tff_cert_sum(&cert, steps->kid[steps->nkid - 1])) {
    return 0;
  }
  for (int i = clause->n; i < cert.n; i++) {
    if (!cert.rows[i].used) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_trichotomy(const PcTffClause *clause) {
  if (clause->n != 3 || clause->binder != NULL) {
    return 0;
  }
  I10Atom *eq = NULL;
  I10Term *a = NULL, *b = NULL;
  for (int i = 0; i < 3; i++) {
    PcTffLit lit = clause->lits[i];
    if (lit.neg) {
      return 0;
    }
    if (lit.atom->eq) {
      eq = lit.atom;
    } else if (pc_tff_integer_less(lit.atom->l)) {
      b = a;
      a = lit.atom->l;
    }
  }
  return eq && a && b && i10_eq_term(a->args[0], b->args[1]) &&
         i10_eq_term(a->args[1], b->args[0]) &&
         ((i10_eq_term(eq->l, a->args[0]) && i10_eq_term(eq->r, a->args[1])) ||
          (i10_eq_term(eq->l, b->args[0]) && i10_eq_term(eq->r, b->args[1])));
}
