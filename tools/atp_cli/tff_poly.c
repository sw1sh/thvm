// ===================================================================
// Theory normalization of arithmetic (TPTP TFA): polynomials at input
// ===================================================================
//
// After evaluation (tff_erase.c's ta_rw), every term of an arithmetic sort
// is read as a polynomial, as Vampire's theory normalization and
// polynomial evaluation do: a sum of monomials, each a numeral coefficient
// times a product of atoms (variables and terms whose head is not $sum,
// $uminus or $product), atoms and monomials in a fixed order, like terms
// collected.  $to_rat and $to_real of an integer polynomial distribute,
// since they are ring homomorphisms.  An equation s = t keeps each
// nonconstant monomial of s - t with the side that contributes its
// surviving coefficient, so a definition f(X) = t stays a rewrite rule
// for f(X), and its numeral with the only side that has one (tn_sides).
// A comparison s < t becomes N < P, where t - s = P - N with P
// and N the monomials of positive and of negative coefficient (with
// monomials of one sign, each stays on the side it came from); the
// difference is divided by the gcd of its coefficients, one whose
// difference is a numeral is decided, and so is an integer equation whose
// constant the gcd does not divide.  A side left as it was, written as a
// sum of distinct monomials, keeps its order, so that an axiom and a
// conjecture written alike still match; every other one is rendered in the
// canonical order.  An existential with a solved form ? [X] : (X = t & F)
// becomes F[X := t].  So a conjecture that is a polynomial identity folds
// to $true; an axiom that is one stays as written, a rewrite rule the
// search may need, unless commutativity and associativity alone give it.
// Every step holds in the standard models, so a proof stays sound; a
// record the normalization changes is cited as
// inference(theory_normalization, [status(thm)], [file(...)]).  A product
// past TN_MAX monomials, or a coefficient past 64 bits, leaves its literal
// as it was.

#define TN_MAX 256

typedef struct TnMono {
  TaNum c;
  int n;               // atoms, with multiplicity, in key order
  I10Term **atoms;
  const char **keys;
  const char *key;     // the atom keys joined: the monomial without c
} TnMono;

typedef struct TnPoly {
  int s;
  int n;
  TnMono **m;          // in tn_mono_cmp order, no zero coefficient
} TnPoly;

static int g_tn_fail;      // the literal being normalized cannot be
static int g_tn_changed;   // the record being normalized changed

static I10Term *tn_term(const I10Term *t);
static I10Form *tn_form(const I10Form *f);

// The key of t at out, which is NULL to measure it. Returns its length.
static size_t tn_key_put(char *out, const I10Term *t) {
  if (t->var != NULL) {
    char id[24];
    size_t n = (size_t)snprintf(id, sizeof id, "?%lld", t->var->id);
    if (out != NULL) {
      memcpy(out, id, n);
    }
    return n;
  }
  size_t n = strlen(t->fun->name->base);
  if (out != NULL) {
    memcpy(out, t->fun->name->base, n);
  }
  for (int i = 0; i < t->nargs; i++) {
    if (out != NULL) {
      out[n] = (i > 0) ? ',' : '(';
    }
    n++;
    n += tn_key_put(out != NULL ? out + n : NULL, t->args[i]);
  }
  if (t->nargs > 0) {
    if (out != NULL) {
      out[n] = ')';
    }
    n++;
  }
  return n;
}

// A term's identity, the same for equal terms.
static const char *tn_key(const I10Term *t) {
  if (t->var == NULL && t->nargs == 0) {
    return t->fun->name->base;
  }
  char *key = (char *)i10_alloc(tn_key_put(NULL, t) + 1u);
  tn_key_put(key, t);
  return key;
}

// The arithmetic sort of a rewritten term, or -1.
static int tn_sort(const I10Term *t) {
  if (t->var != NULL) {
    return ta_sort_ix(te_var_sort(t->var));
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    return ta_num_of(t)->s;
  }
  if (name[0] == '\x02') {
    int code = *i10_sm_slot(&g_ta_code, name) - 1;
    return ta_op_res(code % TA_NOPS, code / TA_NOPS);
  }
  const TeSym *s = te_sym_find(name);
  return (s != NULL) ? ta_sort_ix(s->res) : -1;
}

// The operation of a theory symbol's application, or -1.
static int tn_op(const I10Term *t) {
  if (t->var != NULL || t->fun->name->base[0] != '\x02') {
    return -1;
  }
  return (*i10_sm_slot(&g_ta_code, t->fun->name->base) - 1) % TA_NOPS;
}

// Monomials by key, the constant one last.
static int tn_mono_cmp(const TnMono *a, const TnMono *b) {
  if ((a->n == 0) != (b->n == 0)) {
    return (a->n == 0) ? 1 : -1;
  }
  return strcmp(a->key, b->key);
}

static int tn_mono_qcmp(const void *a, const void *b) {
  return tn_mono_cmp(*(TnMono *const *)a, *(TnMono *const *)b);
}

static TnMono *tn_mono(TaNum c, I10Term **atoms, const char **keys, int n) {
  TnMono *m = (TnMono *)i10_alloc(sizeof(TnMono));
  m->c = c;
  m->n = n;
  m->atoms = atoms;
  m->keys = keys;
  const char *k = "";
  for (int i = 0; i < n; i++) {
    k = i10_fmt("%s%s%s", k, (i > 0) ? "*" : "", keys[i]);
  }
  m->key = k;
  return m;
}

static TnPoly *tn_new(int s, int cap) {
  TnPoly *p = (TnPoly *)i10_alloc(sizeof(TnPoly));
  p->s = s;
  p->m = (TnMono **)i10_alloc(sizeof(TnMono *) * (size_t)(cap > 0 ? cap : 1));
  return p;
}

static TaNum tn_num(int s, long long n) {
  TaNum x = {s, n, 1};
  return x;
}

static TnPoly *tn_const(int s, TaNum c) {
  TnPoly *p = tn_new(s, 1);
  if (c.n != 0) {
    p->m[p->n++] = tn_mono(c, NULL, NULL, 0);
  }
  return p;
}

static TnPoly *tn_atom_key(int s, I10Term *a, const char *key) {
  TnPoly *p = tn_new(s, 1);
  I10Term **as = (I10Term **)i10_alloc(sizeof(I10Term *));
  const char **ks = (const char **)i10_alloc(sizeof(char *));
  as[0] = a;
  ks[0] = key;
  p->m[p->n++] = tn_mono(tn_num(s, 1), as, ks, 1);
  return p;
}

static TnPoly *tn_atom(int s, I10Term *a) {
  return tn_atom_key(s, a, tn_key(a));
}

static TaNum tn_arith(int op, int s, TaNum a, TaNum b) {
  TaNum v[2] = {a, b}, r = tn_num(s, 0);
  if (!ta_eval(op, s, v, &r)) {
    g_tn_fail = 1;
  }
  return r;
}

// The monomials ms, sorted, with like ones collected.
static TnPoly *tn_collect(int s, TnMono **ms, int n) {
  qsort(ms, (size_t)n, sizeof(TnMono *), tn_mono_qcmp);
  TnPoly *p = tn_new(s, n);
  for (int i = 0; i < n; i++) {
    if (p->n > 0 && tn_mono_cmp(p->m[p->n - 1], ms[i]) == 0) {
      TnMono *last = p->m[p->n - 1];
      p->m[p->n - 1] = tn_mono(tn_arith(TA_SUM, s, last->c, ms[i]->c), last->atoms, last->keys,
                               last->n);
    } else {
      p->m[p->n++] = ms[i];
    }
  }
  int k = 0;
  for (int i = 0; i < p->n; i++) {
    if (p->m[i]->c.n != 0) {
      p->m[k++] = p->m[i];
    }
  }
  p->n = k;
  return p;
}

static TnPoly *tn_scale(const TnPoly *p, TaNum c) {
  TnMono **ms = (TnMono **)i10_alloc(sizeof(TnMono *) * (size_t)(p->n + 1));
  for (int i = 0; i < p->n; i++) {
    const TnMono *m = p->m[i];
    ms[i] = tn_mono(tn_arith(TA_PROD, p->s, m->c, c), m->atoms, m->keys, m->n);
  }
  return tn_collect(p->s, ms, p->n);
}

static TnPoly *tn_add(const TnPoly *p, const TnPoly *q) {
  TnMono **ms = (TnMono **)i10_alloc(sizeof(TnMono *) * (size_t)(p->n + q->n + 1));
  memcpy(ms, p->m, sizeof(TnMono *) * (size_t)p->n);
  memcpy(ms + p->n, q->m, sizeof(TnMono *) * (size_t)q->n);
  return tn_collect(p->s, ms, p->n + q->n);
}

static TnMono *tn_mono_mul(int s, const TnMono *a, const TnMono *b) {
  int n = a->n + b->n;
  I10Term **as = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(n + 1));
  const char **ks = (const char **)i10_alloc(sizeof(char *) * (size_t)(n + 1));
  for (int i = 0, j = 0, k = 0; k < n; k++) {
    if (j == b->n || (i < a->n && strcmp(a->keys[i], b->keys[j]) <= 0)) {
      as[k] = a->atoms[i];
      ks[k] = a->keys[i++];
    } else {
      as[k] = b->atoms[j];
      ks[k] = b->keys[j++];
    }
  }
  return tn_mono(tn_arith(TA_PROD, s, a->c, b->c), as, ks, n);
}

static TnPoly *tn_mul(const TnPoly *p, const TnPoly *q) {
  if ((long)p->n * q->n > TN_MAX) {
    g_tn_fail = 1;
    return tn_const(p->s, tn_num(p->s, 0));
  }
  TnMono **ms = (TnMono **)i10_alloc(sizeof(TnMono *) * (size_t)(p->n * q->n + 1));
  int k = 0;
  for (int i = 0; i < p->n; i++) {
    for (int j = 0; j < q->n; j++) {
      ms[k++] = tn_mono_mul(p->s, p->m[i], q->m[j]);
    }
  }
  return tn_collect(p->s, ms, k);
}

// $to_rat or $to_real (op) of a polynomial: each atom a becomes op(a).
static TnPoly *tn_cast(const TnPoly *p, int op) {
  int s = ta_op_res(op, p->s);
  TnMono **ms = (TnMono **)i10_alloc(sizeof(TnMono *) * (size_t)(p->n + 1));
  for (int i = 0; i < p->n; i++) {
    const TnMono *m = p->m[i];
    TnPoly *acc = tn_const(s, tn_num(s, 1));
    for (int j = 0; j < m->n; j++) {
      I10Term *a = m->atoms[j];
      acc = tn_mul(acc, tn_atom(s, ta_op_term(p->s, op, &a, 1)));
    }
    TaNum c = m->c;
    c.s = s;
    ms[i] = tn_mono_mul(s, tn_mono(c, NULL, NULL, 0), acc->m[0]);
  }
  return tn_collect(s, ms, p->n);
}

static TnPoly *tn_poly(const I10Term *t, int s) {
  if (t->var != NULL) {
    return tn_atom(s, (I10Term *)t);
  }
  const TaNum *x = ta_num_of(t);
  if (x != NULL) {
    return tn_const(s, *x);
  }
  int op = tn_op(t);
  switch (op) {
    case TA_SUM:
      return tn_add(tn_poly(t->args[0], s), tn_poly(t->args[1], s));
    case TA_NEG:
      return tn_scale(tn_poly(t->args[0], s), tn_num(s, -1));
    case TA_PROD:
      return tn_mul(tn_poly(t->args[0], s), tn_poly(t->args[1], s));
    case TA_TORAT:
    case TA_TOREAL: {
      int from = tn_sort(t->args[0]);
      if (from == TA_INT || (from == TA_RAT && op == TA_TOREAL)) {
        return tn_cast(tn_poly(t->args[0], from), op);
      }
      break;
    }
    default:
      break;
  }
  I10Term **args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < t->nargs; i++) {
    args[i] = tn_term(t->args[i]);
  }
  return tn_atom(s, i10_app(t->fun, args, t->nargs));
}

static I10Term *tn_render_mono(int s, const TnMono *m, int sign) {
  TaNum c = m->c;
  if (sign < 0) {
    c.n = -c.n;
  }
  if (m->n == 0) {
    return ta_num_term(&c);
  }
  I10Term *t = m->atoms[m->n - 1];
  for (int i = m->n - 2; i >= 0; i--) {
    I10Term *k[2] = {m->atoms[i], t};
    t = ta_op_term(s, TA_PROD, k, 2);
  }
  if (c.n == c.d) {
    return t;
  }
  if (c.n == -c.d) {
    return ta_op_term(s, TA_NEG, &t, 1);
  }
  I10Term *k[2] = {ta_num_term(&c), t};
  return ta_op_term(s, TA_PROD, k, 2);
}

// The monomials of p whose coefficient has the sign sign (all when sign is
// 0), times sign, then the numeral c unless it is NULL, as a right-nested
// sum (0 when there is nothing).
static I10Term *tn_render(const TnPoly *p, int sign, const TaNum *c) {
  I10Term *t = (c != NULL) ? ta_num_term(c) : NULL;
  for (int i = p->n - 1; i >= 0; i--) {
    const TnMono *m = p->m[i];
    if (sign != 0 && (m->n == 0 || (m->c.n > 0) != (sign > 0))) {
      continue;
    }
    I10Term *r = tn_render_mono(p->s, m, sign < 0 ? -1 : 1);
    if (t == NULL) {
      t = r;
    } else {
      I10Term *k[2] = {r, t};
      t = ta_op_term(p->s, TA_SUM, k, 2);
    }
  }
  if (t == NULL) {
    TaNum z = tn_num(p->s, 0);
    t = ta_num_term(&z);
  }
  return t;
}

// t with its arithmetic subterms in canonical form: the atoms of the
// polynomials, so that equal atoms have one key.
static I10Term *tn_term(const I10Term *t) {
  int s = tn_sort(t);
  if (s >= 0) {
    return tn_render(tn_poly(t, s), 0, NULL);
  }
  if (t->var != NULL) {
    return (I10Term *)t;
  }
  I10Term **args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < t->nargs; i++) {
    args[i] = tn_term(t->args[i]);
  }
  return i10_app(t->fun, args, t->nargs);
}

// A monomial as written: numerals and atoms under $product, at most one
// $uminus on top.
static int tn_simple(const I10Term *t, int top) {
  switch (tn_op(t)) {
    case TA_NEG:
      return top && tn_simple(t->args[0], 0);
    case TA_PROD:
      return tn_simple(t->args[0], 0) && tn_simple(t->args[1], 0);
    case TA_SUM:
      return 0;
    case TA_TORAT:
    case TA_TOREAL:
      return tn_op(t->args[0]) < 0 && ta_num_of(t->args[0]) == NULL;
    default:
      return 1;
  }
}

// The summands of t when it is a sum of monomials as written, else -1.
static int tn_flat(const I10Term *t) {
  if (tn_op(t) == TA_SUM) {
    int a = tn_flat(t->args[0]), b = tn_flat(t->args[1]);
    return (a < 0 || b < 0) ? -1 : a + b;
  }
  return tn_simple(t, 1) ? 1 : -1;
}

static I10Term *tn_out(const I10Term *t);

// t as written, its atoms' arguments as tn_out writes them: t itself when
// that changes none of them.
static I10Term *tn_keep(const I10Term *t) {
  if (t->var != NULL || t->nargs == 0) {
    return (I10Term *)t;
  }
  I10Term **args = NULL;
  int op = tn_op(t);
  int shape = op == TA_SUM || op == TA_PROD || op == TA_NEG || op == TA_TORAT || op == TA_TOREAL;
  for (int i = 0; i < t->nargs; i++) {
    I10Term *a = shape ? tn_keep(t->args[i]) : tn_out(t->args[i]);
    if (a != t->args[i] && args == NULL) {
      args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
      memcpy(args, t->args, sizeof(I10Term *) * (size_t)i);
    }
    if (args != NULL) {
      args[i] = a;
    }
  }
  return (args == NULL) ? (I10Term *)t : i10_app(t->fun, args, t->nargs);
}

// t as a formula shows it: an arithmetic term in canonical form unless it
// is already a sum of distinct monomials, which keeps its order, so that an
// axiom and a conjecture written alike still match.
static I10Term *tn_out(const I10Term *t) {
  int s = tn_sort(t);
  if (s >= 0) {
    TnPoly *p = tn_poly(t, s);
    return (tn_flat(t) == p->n) ? tn_keep(t) : tn_render(p, 0, NULL);
  }
  return tn_keep(t);
}

static ta_i128 tn_gcd(ta_i128 a, ta_i128 b) {
  a = (a < 0) ? -a : a;
  b = (b < 0) ? -b : b;
  while (b != 0) {
    ta_i128 t = a % b;
    a = b;
    b = t;
  }
  return a;
}

// p divided by a positive number: for $int the gcd of its coefficients, for
// $rat and $real the size of its first one.
static TnPoly *tn_primitive(const TnPoly *p) {
  TaNum f;
  if (p->s != TA_INT) {
    TaNum c = p->m[0]->c;
    return ta_make(p->s, c.d, (c.n < 0) ? -c.n : c.n, &f) ? tn_scale(p, f) : (TnPoly *)p;
  }
  ta_i128 g = 0;
  for (int i = 0; i < p->n; i++) {
    g = tn_gcd(g, p->m[i]->c.n);
  }
  return (g > 1 && ta_make(p->s, 1, g, &f)) ? tn_scale(p, f) : (TnPoly *)p;
}

// The sign of m's coefficient in p, or 0.
static int tn_coef_sign(const TnPoly *p, const TnMono *m) {
  for (int i = 0; i < p->n; i++) {
    if (tn_mono_cmp(p->m[i], m) == 0) {
      return (p->m[i]->c.n > 0) ? 1 : (p->m[i]->c.n < 0) ? -1 : 0;
    }
  }
  return 0;
}

// Earlier versions gave the numeral of an equation the side of its sign. The
// checker still reads their proofs (pc_tff_fof_normal).
static int g_tn_numeral_by_sign;

static int tn_has_numeral(const TnPoly *p) {
  return p->n > 0 && p->m[p->n - 1]->n == 0;
}

// d = L - R as the two sides L and R.  With monomials of both signs, and
// unless keep, L holds the positive ones and R the negative ones, negated:
// the canonical form.  Otherwise each monomial stays on the side it came
// from, l (whose polynomial is pl) or the other, so f(X) = -X keeps its
// shape.  The numeral goes to a side without other monomials; else, with
// keep, it stays with the only side (pl or pr) that has one, so that
// f(X) = g(X) - 1 stays a rewrite rule for f(X); else its sign decides.
static void tn_sides(const TnPoly *d, const TnPoly *pl, const TnPoly *pr, int keep,
                     TnPoly **lp, TnPoly **rp) {
  int np = 0, nn = 0;
  for (int i = 0; i < d->n; i++) {
    if (d->m[i]->n > 0) {
      np += d->m[i]->c.n > 0;
      nn += d->m[i]->c.n < 0;
    }
  }
  int canon = !keep && np > 0 && nn > 0;
  TnPoly *l = tn_new(d->s, d->n), *r = tn_new(d->s, d->n);
  const TnMono *k = NULL;
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    if (m->n == 0) {
      k = m;
      continue;
    }
    long long o = canon ? 0 : tn_coef_sign(pl, m);
    int left = canon ? (m->c.n > 0) : (o != 0 && (o > 0) == (m->c.n > 0));
    if (left) {
      l->m[l->n++] = (TnMono *)m;
    } else {
      TaNum c = m->c;
      c.n = -c.n;
      r->m[r->n++] = tn_mono(c, m->atoms, m->keys, m->n);
    }
  }
  if (k != NULL) {
    int kl = tn_has_numeral(pl), kr = tn_has_numeral(pr);
    int stays = keep && !g_tn_numeral_by_sign && kl != kr;
    int on_l = (r->n > 0) && (l->n == 0 || (stays ? kl : k->c.n > 0));
    TaNum c = k->c;
    if (!on_l) {
      c.n = -c.n;
    }
    TnPoly *side = on_l ? l : r;
    side->m[side->n++] = tn_mono(c, NULL, NULL, 0);
  }
  *lp = l;
  *rp = r;
}

static int tn_same(const TnPoly *p, const TnPoly *q) {
  if (p->n != q->n) {
    return 0;
  }
  for (int i = 0; i < p->n; i++) {
    if (tn_mono_cmp(p->m[i], q->m[i]) != 0 || p->m[i]->c.n != q->m[i]->c.n ||
        p->m[i]->c.d != q->m[i]->c.d) {
      return 0;
    }
  }
  return 1;
}

// The side t, whose polynomial is p, as the normal form gives it the
// polynomial q: as written when that is q already, else rendered.
static I10Term *tn_side(const I10Term *t, const TnPoly *p, const TnPoly *q) {
  return (tn_same(p, q) && tn_flat(t) == p->n) ? tn_keep(t) : tn_render(q, 0, NULL);
}

// The literal l = r (or l != r) of arithmetic sort s, normalized.
static I10Form *tn_eq(int neg, const I10Term *l, const I10Term *r, int s) {
  TnPoly *pl = tn_poly(l, s), *pr = tn_poly(r, s);
  TnPoly *d = tn_add(pl, tn_scale(pr, tn_num(s, -1)));
  if (d->n == 0 || (d->n == 1 && d->m[0]->n == 0)) {
    return ta_truth((d->n == 0) != neg);
  }
  d = tn_primitive(d);
  if (s == TA_INT) {
    // c + (g times an integer) = 0 has no solution unless g divides c.
    const TnMono *last = d->m[d->n - 1];
    if (last->n == 0) {
      long long g = 0;
      for (int i = 0; i < d->n - 1; i++) {
        g = tn_gcd(g, d->m[i]->c.n);
      }
      if (g > 1 && last->c.n % g != 0) {
        return ta_truth(neg);
      }
    }
  }
  TnPoly *lp, *rp;
  tn_sides(d, pl, pr, 1, &lp, &rp);
  if (!tn_same(pl, lp) || !tn_same(pr, rp)) {
    return i10_flit(i10_lit(neg, i10_atom(1, tn_render(lp, 0, NULL), tn_render(rp, 0, NULL))));
  }
  return i10_flit(i10_lit(neg, i10_atom(1, tn_side(l, pl, lp), tn_side(r, rp, rp))));
}

// a < b over sort s, normalized: N < P for b - a = P - N.
static I10Form *tn_less(const I10Term *a, const I10Term *b, int s) {
  TnPoly *pb = tn_poly(b, s);
  TnPoly *d = tn_add(pb, tn_scale(tn_poly(a, s), tn_num(s, -1)));
  if (d->n == 0 || (d->n == 1 && d->m[0]->n == 0)) {
    return ta_truth(d->n == 1 && d->m[0]->c.n > 0);
  }
  d = tn_primitive(d);
  TnPoly *pp, *np, *pa = tn_poly(a, s);
  tn_sides(d, pb, pa, 0, &pp, &np);
  if (!tn_same(pa, np) || !tn_same(pb, pp)) {
    return ta_pred(s, TA_LESS, tn_render(np, 0, NULL), tn_render(pp, 0, NULL));
  }
  return ta_pred(s, TA_LESS, tn_side(a, pa, np), tn_side(b, pb, pp));
}

static const char *tn_lit_key(int neg, const I10Atom *a) {
  return i10_fmt("%d%s=%s", neg, tn_key(a->l), a->eq ? tn_key(a->r) : "");
}

// The key of a literal or a negated one, or NULL.
static const char *tn_form_key(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    return tn_lit_key(f->lit->neg, f->lit->a);
  }
  if (f->kind == I10F_NOT && f->k[0]->kind == I10F_LIT) {
    return tn_lit_key(!f->k[0]->lit->neg, f->k[0]->lit->a);
  }
  return NULL;
}

static I10Form *tn_lit_read(const I10Form *lf) {
  const I10Lit *lit = lf->lit;
  const I10Atom *a = lit->a;
  I10Form *f;
  g_tn_fail = 0;
  if (a->eq) {
    int s = tn_sort(a->l);
    if (s >= 0) {
      f = tn_eq(lit->neg, a->l, a->r, s);
    } else {
      I10Term *l = tn_out(a->l), *r = tn_out(a->r);
      if (l == a->l && r == a->r) {
        return (I10Form *)lf;
      }
      f = i10_flit(i10_lit(lit->neg, i10_atom(1, l, r)));
    }
  } else if (tn_op(a->l) == TA_LESS) {
    f = tn_less(a->l->args[0], a->l->args[1], tn_sort(a->l->args[0]));
    f = lit->neg ? ta_not(f) : f;
  } else {
    I10Term *p = tn_out(a->l);
    if (p == a->l) {
      return (I10Form *)lf;
    }
    f = i10_flit(i10_lit(lit->neg, i10_atom(0, p, NULL)));
  }
  if (g_tn_fail) {
    return (I10Form *)lf;
  }
  const char *k = tn_form_key(f);
  if (k != NULL && strcmp(k, tn_lit_key(lit->neg, lit->a)) == 0) {
    return (I10Form *)lf;
  }
  g_tn_changed = 1;
  return f;
}

// The literal lf normalized: lf itself when that changes none of its terms.
// Its polynomials go then: a large input has 100000 literals.
static I10Form *tn_lit(const I10Form *lf) {
  I10Mark m = i10_mark();
  I10Form *f = tn_lit_read(lf);
  if (f == lf) {
    i10_release(&m);
  }
  return f;
}

static int tn_occurs(const I10Term *t, const I10Name *x) {
  if (t->var != NULL) {
    return t->var == x;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (tn_occurs(t->args[i], x)) {
      return 1;
    }
  }
  return 0;
}

// The solution t of the equation l = r for the variable x: the other side
// when x is one, else when x is a monomial of l - r (with coefficient +-1
// for $int) and occurs in no other one.
static I10Term *tn_solve(const I10Atom *a, const I10Name *x) {
  for (int side = 0; side < 2; side++) {
    const I10Term *v = side ? a->r : a->l, *t = side ? a->l : a->r;
    if (v->var == x && !tn_occurs(t, x)) {
      return (I10Term *)t;
    }
  }
  int s = tn_sort(a->l);
  if (s < 0) {
    return NULL;
  }
  g_tn_fail = 0;
  TnPoly *d = tn_add(tn_poly(a->l, s), tn_scale(tn_poly(a->r, s), tn_num(s, -1)));
  const TnMono *mx = NULL;
  TnPoly *rest = tn_new(s, d->n);
  for (int i = 0; i < d->n; i++) {
    const TnMono *m = d->m[i];
    if (m->n == 1 && m->atoms[0]->var == x && mx == NULL) {
      mx = m;
      continue;
    }
    for (int j = 0; j < m->n; j++) {
      if (tn_occurs(m->atoms[j], x)) {
        return NULL;
      }
    }
    rest->m[rest->n++] = d->m[i];
  }
  TaNum f;
  if (mx == NULL || g_tn_fail || (s == TA_INT && mx->c.n != 1 && mx->c.n != -1) ||
      !ta_make(s, -(ta_i128)mx->c.d, mx->c.n, &f)) {
    return NULL;
  }
  rest = tn_scale(rest, f);
  return g_tn_fail ? NULL : tn_render(rest, 0, NULL);
}

// ? [X] : (X = t & F) is F[X := t]: the one-point rule, for an equation
// solved for X as tn_solve does.
static I10Form *tn_one_point(I10Form *f) {
  I10Form *body = f->k[0];
  int n = (body->kind == I10F_AND) ? body->n : 1;
  I10Form **ks = (body->kind == I10F_AND) ? body->k : &body;
  for (int i = 0; i < n; i++) {
    const I10Form *k = ks[i];
    if (k->kind != I10F_LIT || k->lit->neg || !k->lit->a->eq) {
      continue;
    }
    for (int v = 0; v < f->vs.n; v++) {
      I10Name *x = f->vs.v[v];
      I10Term *t = tn_solve(k->lit->a, x);
      if (t == NULL) {
        continue;
      }
      I10Form **rest = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(n + 1));
      int m = 0;
      for (int j = 0; j < n; j++) {
        if (j != i) {
          rest[m++] = tf_sub_form(ks[j], x, t);
        }
      }
      I10Form *b = (m == 0) ? i10_ftrue() : (m == 1) ? rest[0] : i10_flist(I10F_AND, rest, m);
      I10VSet vs = i10_vs_diff(f->vs, i10_vs_of(&x, 1));
      g_tn_changed = 1;
      return tn_form((vs.n > 0) ? i10_fq(I10F_EX, vs, b) : b);
    }
  }
  return f;
}

// f normalized, sharing the subformulas that do not change. Those are marked:
// the one-point rule normalizes the rest of a formula once for each variable it
// removes, and program verifiers nest hundreds of such quantifiers.
static I10Form *tn_form(const I10Form *f) {
  if (f->normal) {
    return (I10Form *)f;
  }
  if (f->kind == I10F_LIT) {
    I10Form *g = tn_lit(f);
    g->normal = g == f;
    return g;
  }
  I10Form **ks = NULL;
  int normal = 1;
  for (int i = 0; i < f->n; i++) {
    I10Form *k = tn_form(f->k[i]);
    normal &= k->normal;
    if (k != f->k[i] && ks == NULL) {
      ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
      memcpy(ks, f->k, sizeof(I10Form *) * (size_t)i);
    }
    if (ks != NULL) {
      ks[i] = k;
    }
  }
  I10Form *g = (I10Form *)f;
  if (ks != NULL) {
    g = i10_flist(f->kind, ks, f->n);
    g->conn = f->conn;
    g->vs = f->vs;
  }
  I10Form *r = (g->kind == I10F_EX) ? tn_one_point(g) : g;
  if (r == g) {
    g->normal = normal;
  }
  return r;
}

// The record in normalized: 1 when that changes it.
static int tn_normalize(I10Input *in) {
  g_tn_changed = 0;
  I10Form *f = tn_form(in->f);
  if (g_tn_changed) {
    in->f = tf_fold(f);
  }
  return g_tn_changed;
}

static int tn_str_qcmp(const void *a, const void *b) {
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static const char *tn_ac_key(const I10Term *t);

// The keys of the arguments of the nest of fun at t, into keys.
static void tn_ac_flat(const I10Term *t, const char *fun, I10Vec *keys) {
  if (t->var == NULL && strcmp(t->fun->name->base, fun) == 0) {
    for (int i = 0; i < t->nargs; i++) {
      tn_ac_flat(t->args[i], fun, keys);
    }
    return;
  }
  i10_push(keys, (void *)tn_ac_key(t));
}

// The key of t up to the order and grouping of the arguments of $sum and
// $product.
static const char *tn_ac_key(const I10Term *t) {
  if (t->var != NULL || t->nargs == 0) {
    return tn_key(t);
  }
  I10Vec keys = {NULL, 0, 0};
  int op = tn_op(t);
  if (op == TA_SUM || op == TA_PROD) {
    tn_ac_flat(t, t->fun->name->base, &keys);
    qsort(keys.v, (size_t)keys.n, sizeof(void *), tn_str_qcmp);
  } else {
    for (int i = 0; i < t->nargs; i++) {
      i10_push(&keys, (void *)tn_ac_key(t->args[i]));
    }
  }
  const char *k = i10_fmt("%s(", t->fun->name->base);
  for (int i = 0; i < keys.n; i++) {
    k = i10_fmt("%s%s%s", k, (i > 0) ? "," : "", (const char *)keys.v[i]);
  }
  return i10_fmt("%s)", k);
}

// f with every equation decided whose sides commutativity and
// associativity of $sum and $product make equal.
static I10Form *tn_ac_form(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    if (a->eq && strcmp(tn_ac_key(a->l), tn_ac_key(a->r)) == 0) {
      return f->lit->neg ? i10_ffalse() : i10_ftrue();
    }
    return (I10Form *)f;
  }
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  for (int i = 0; i < f->n; i++) {
    ks[i] = tn_ac_form(f->k[i]);
  }
  I10Form *g = i10_flist(f->kind, ks, f->n);
  g->conn = f->conn;
  g->vs = f->vs;
  return g;
}

// The axiom in normalized, with a citation of its input record when that
// changes it.  One that normalizes to $true, an identity of arithmetic, is
// kept as written, since the search may use it as a rewrite rule, unless
// commutativity and associativity alone give it: the theory axioms hold
// those, and a guarded copy only slows the search.
static void tn_record(I10Input *in) {
  I10Form *was = in->f;
  in->arithmetic_source = NULL;
  if (!tn_normalize(in)) {
    return;
  }
  if (i10_is_true(in->f)) {
    in->f = i10_is_true(tf_fold(tn_ac_form(was))) ? in->f : was;
    return;
  }
  if (prov_intro_at(in->tag, 0) == NULL) {
    in->arithmetic_source = i10_fmt("inference(theory_normalization, [status(thm)], "
                                    "[file('%s', %s)])", g_cli_probpath, in->tag);
  }
}
