// ===================================================================
// The arithmetic decision's proof (TPTP TFA)
// ===================================================================
//
// When the decision (tff_valid.c) refutes the negated conjecture, under
// --proof its refutation is written as a TSTP derivation in the problem's
// words (numerals as written, $sum, $product, ...), in place of the
// engine's proof (g_cli_prepass_proof):
//
//   - the conjecture, its negation, and that in negation normal form with
//     its existential variables as Skolem constants and its defined
//     predicates unfolded (skolemize, bind(X, sk) for each constant);
//   - each axiom an instance comes from, its clause (clausify), the
//     instance (instantiation, bind(X, t) for each variable), and the
//     instance with its literals normalized, its false literals dropped and
//     its defined predicates unfolded (theory_normalization);
//   - the clauses of each formula (clausify), and each theory lemma, a
//     clause negating literals that arithmetic refutes together (introduced
//     as a tautology).  The decision refutes each lemma's literals again
//     with its steps recorded (tv_certify), and each case of that, the
//     lemma's literals with the split literals of the case, becomes a lemma
//     with a certificate: the cuts, products, squares and roundings it
//     derives and the integer combination of them and of its literals that
//     is a violated constant, after the equations it substitutes (integer
//     bounds' by antisymmetry, solved ones printed by equation, rewrites by
//     congruence).  Each split literal's three signs are a trichotomy
//     clause, and the zero sign of a disequation the case reads rewritten a
//     case clause of its own.  A lemma whose certificate fails its check
//     stays as it is;
//   - a chain of binary resolutions down to $false.  The SAT solver solves
//     those clauses again with its learned clauses logged; each follows
//     from the clauses before it by unit propagation, which is a chain of
//     resolutions, and so does the empty clause from all of them.  A
//     resolvent that repeats a literal is factored in a step of its own.
//     Only the steps the empty clause needs are written.
//
// An equation is one atom with its sides in either order (tv_atom_key), so
// a clause writes it the way round of its first occurrence.  Past a cap
// (TC_*) the proof is left to the engine.

#define TC_CNF    4096     // clauses of a formula
#define TC_CONFL  100000   // conflicts of the second solve

typedef struct TcCl {
  CdclLit       *l;
  int            n;
  int            form;   // the formula it is a clause of, or -1
  int            lemma;  // the lemma it negates (or a case of), or -1
  int            tri;    // a trichotomy: a split literal's three signs
  const TvCase  *cs;     // a lemma's case: its refutation
  I10Lit       **il;     // and by item, the literal of a HYP or SPLIT item
  long long     *f;      // and by item, the factor its row is of the item's own polynomial
  int            start;  // derived: the clause the chain starts from, else -1
  int           *res;    // derived: the clauses resolved with, in order
  int           *piv;    // and the variable of each
  int            nres;
  const char    *name;   // its record, once written
} TcCl;

static I10Vec    g_tc_out;      // the records (char *)
static int       g_tc_n;        // records named
static I10Vec    g_tc_bv;       // the bound variables (I10Name *), innermost last
static I10Vec    g_tc_bn;       // their names
static I10StrMap g_tc_skix;     // a free variable's id -> index + 1 in g_tc_skv
static I10Vec    g_tc_skv;      // the Skolem constants (I10Name *)
static I10Vec    g_tc_skn;      // their names
static I10StrSet g_tc_skfs;     // tv_skolem's symbols written
static I10Vec    g_tc_skf;
static I10StrMap g_tc_akey;     // an atom's key -> its variable + 1
static I10Vec    g_tc_atom;     // by variable, the atom (I10Atom *)
static I10Vec    g_tc_cl;       // the clauses (TcCl *): the formulas', the lemmas', then derived
static I10StrMap g_tc_rec;      // a formula, fact or input's key -> its record + 1 in g_tc_names
static I10Vec    g_tc_names;
static I10Vec   *g_tc_occ;      // by literal, the clauses holding it (int)
static int       g_tc_nocc;

static const char *tc_rec(const char *role, const char *form, const char *src) {
  const char *name = i10_fmt("tv%d", g_tc_n++);
  i10_push(&g_tc_out, (void *)i10_fmt("tff(%s, %s, %s, %s).", name, role, form, src));
  return name;
}

// The record for key, once made, else NULL.
static const char *tc_named(const char *key) {
  int ix = *i10_sm_slot(&g_tc_rec, key);
  return (ix > 0) ? (const char *)g_tc_names.v[ix - 1] : NULL;
}

static const char *tc_name_as(const char *key, const char *name) {
  i10_push(&g_tc_names, (void *)name);
  *i10_sm_slot(&g_tc_rec, key) = g_tc_names.n;
  return name;
}

// --- the problem's words ------------------------------------------------------

static const char *tc_word(const char *s) {
  int plain = islower((unsigned char)s[0]);
  for (const char *q = s; plain && *q != '\0'; q++) {
    plain = isalnum((unsigned char)*q) || *q == '_';
  }
  if (plain) {
    return s;
  }
  const char *t = "'";
  for (const char *q = s; *q != '\0'; q++) {
    t = i10_fmt((*q == '\'' || *q == '\\') ? "%s\\%c" : "%s%c", t, *q);
  }
  return i10_fmt("%s'", t);
}

static const char *tc_sort(const char *name) {
  return name[0] == '$' ? name : tc_word(name);
}

// A numeral as TPTP writes it: 3, 3/4, 0.75 ($quotient of two reals when a
// $real has no decimal form).
static const char *tc_num(const TaNum *x) {
  char nb[48], db[48];
  if (x->s == TA_INT) {
    return i10_fmt("%s", ta_i128_str(x->n, nb));
  }
  if (x->s == TA_RAT) {
    return i10_fmt("%s/%s", ta_i128_str(x->n, nb), ta_i128_str(x->d, db));
  }
  if (ta_abs(x->n) > TV_BIG || x->d > TV_BIG) {
    return (x->d == 1) ? i10_fmt("%s.0", ta_i128_str(x->n, nb))
                       : i10_fmt("$quotient(%s.0, %s.0)", ta_i128_str(x->n, nb), ta_i128_str(x->d, db));
  }
  long long d = (long long)x->d, scale = 1;
  int m = 0;
  for (int f = 2; f <= 5; f += 3) {
    int k = 0;
    while (d % f == 0) {
      d /= f;
      k++;
    }
    m = (k > m) ? k : m;
  }
  for (int i = 0; i < m && scale <= TV_BIG / 10; i++) {
    scale *= 10;
  }
  long long xn = (long long)x->n, xd = (long long)x->d;
  if (d != 1 || scale % xd != 0 || llabs(xn) > TV_BIG / scale) {
    return i10_fmt("$quotient(%lld.0, %lld.0)", xn, xd);
  }
  long long v = xn * (scale / xd);
  if (m == 0) {
    return i10_fmt("%lld.0", v);
  }
  return i10_fmt("%s%lld.%0*lld", (v < 0) ? "-" : "", llabs(v) / scale, m, llabs(v) % scale);
}

static const char *tc_op(const char *base) {
  const char *w = strchr(base, '_');
  for (int i = 0; w != NULL && i < TA_NOPS; i++) {
    if (strcmp(w + 1, k_ta_op[i].word) == 0) {
      return k_ta_op[i].tptp;
    }
  }
  return tc_word(base + 1);
}

// A variable's name: bound, its quantifier's; free, a Skolem constant of the
// negated conjecture.
static const char *tc_var(const I10Name *v) {
  for (int i = g_tc_bv.n - 1; i >= 0; i--) {
    if (((const I10Name *)g_tc_bv.v[i])->id == v->id) {
      return (const char *)g_tc_bn.v[i];
    }
  }
  int *slot = i10_sm_slot(&g_tc_skix, i10_fmt("%lld", v->id));
  if (*slot == 0) {
    i10_push(&g_tc_skv, (void *)v);
    i10_push(&g_tc_skn, (void *)te_fresh(i10_fmt("sk_%s", v->base)));
    *slot = g_tc_skv.n;
  }
  return (const char *)g_tc_skn.v[*slot - 1];
}

static const char *tc_term(const I10Term *t) {
  if (t->var != NULL) {
    return tc_var(t->var);
  }
  const char *b = t->fun->name->base;
  if (b[0] == '\x01' && ta_num_of(t) != NULL) {
    return tc_num(ta_num_of(t));
  }
  const char *s = (b[0] == '\x02') ? tc_op(b) : tc_word(b);
  for (int i = 0; i < g_tv_sk.n && t->nargs >= 0; i++) {
    if (strcmp((const char *)g_tv_sk.v[i], b) == 0 && !i10_ss_has(&g_tc_skfs, b)) {
      i10_ss_add(&g_tc_skfs, b);
      i10_push(&g_tc_skf, (void *)b);
    }
  }
  for (int i = 0; i < t->nargs; i++) {
    s = i10_fmt("%s%s%s", s, (i == 0) ? "(" : ", ", tc_term(t->args[i]));
  }
  return (t->nargs > 0) ? i10_fmt("%s)", s) : s;
}

static const char *tc_lit(const I10Lit *l) {
  const I10Atom *a = l->a;
  if (a->eq) {
    return i10_fmt("%s %s %s", tc_term(a->l), l->neg ? "!=" : "=", tc_term(a->r));
  }
  return l->neg ? i10_fmt("~ %s", tc_term(a->l)) : tc_term(a->l);
}

// The variables vs bound, each by its name unless another bound one has
// it: "X: sort, ...".
static const char *tc_bind(I10VSet vs) {
  const char *q = "";
  for (int i = 0; i < vs.n; i++) {
    const I10Name *v = vs.v[i];
    const char *nm = v->base;
    for (int j = 0; j < g_tc_bn.n; j++) {
      if (strcmp((const char *)g_tc_bn.v[j], nm) == 0) {
        nm = i10_fmt("%s_%lld", v->base, v->id);
        break;
      }
    }
    i10_push(&g_tc_bv, (void *)v);
    i10_push(&g_tc_bn, (void *)nm);
    q = i10_fmt("%s%s%s: %s", q, (i == 0) ? "" : ", ", nm, tc_sort(te_var_sort(v)));
  }
  return q;
}

static const char *tc_form(const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT:
      return tc_lit(f->lit);
    case I10F_NOT:
      return i10_fmt("~ (%s)", tc_form(f->k[0]));
    case I10F_AND:
    case I10F_OR: {
      if (f->n == 0) {
        return (f->kind == I10F_AND) ? "$true" : "$false";
      }
      if (f->n == 1) {
        return tc_form(f->k[0]);
      }
      const char *s = "(";
      for (int i = 0; i < f->n; i++) {
        s = i10_fmt("%s%s%s", s, (i == 0) ? "" : (f->kind == I10F_AND) ? " & " : " | ", tc_form(f->k[i]));
      }
      return i10_fmt("%s)", s);
    }
    case I10F_EQUIV:
      return i10_fmt("(%s <=> %s)", tc_form(f->k[0]), tc_form(f->k[1]));
    case I10F_CONN:
      return tc_form(i10_connective(f->conn, f->k[0], f->k[1]));
    default: {
      int n0 = g_tc_bv.n;
      const char *q = tc_bind(f->vs);
      const char *s = i10_fmt("%s [%s] : %s", (f->kind == I10F_ALL) ? "!" : "?", q, tc_form(f->k[0]));
      g_tc_bv.n = n0;
      g_tc_bn.n = n0;
      return s;
    }
  }
}

// --- clauses ------------------------------------------------------------------

static int tc_atom_var(const I10Atom *a) {
  int *slot = i10_sm_slot(&g_tc_akey, tv_atom_key(a));
  if (*slot == 0) {
    i10_push(&g_tc_atom, (void *)a);
    *slot = g_tc_atom.n;
  }
  return *slot - 1;
}

static const char *tc_code_lit(CdclLit x) {
  I10Lit l = {(int)(x & 1u), (I10Atom *)g_tc_atom.v[x >> 1]};
  return tc_lit(&l);
}

static const char *tc_clause_text(const CdclLit *l, int n) {
  if (n == 0) {
    return "$false";
  }
  const char *s = tc_code_lit(l[0]);
  for (int i = 1; i < n; i++) {
    s = i10_fmt("%s | %s", s, tc_code_lit(l[i]));
  }
  return (n > 1) ? i10_fmt("(%s)", s) : s;
}

// The literals ls as a clause, an atom's literal once; NULL when it holds
// both signs of one.
static TcCl *tc_clause(I10Lit *const *ls, int n, int neg) {
  TcCl *c = (TcCl *)i10_alloc(sizeof(TcCl));
  memset(c, 0, sizeof *c);
  c->l = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(n + 1));
  c->form = -1;
  c->lemma = -1;
  c->start = -1;
  for (int i = 0; i < n; i++) {
    CdclLit x = cdcl_lit((u32)tc_atom_var(ls[i]->a), ls[i]->neg != neg);
    int dup = 0;
    for (int j = 0; j < c->n; j++) {
      if ((c->l[j] ^ x) == 1u) {
        return NULL;
      }
      dup |= c->l[j] == x;
    }
    if (!dup) {
      c->l[c->n++] = x;
    }
  }
  return c;
}

// The clauses of f, a formula in negation normal form, into out (I10Vec *
// of I10Lit *): 0 past TC_CNF.
static int tc_cnf(const I10Form *f, I10Vec *out) {
  if (f->kind == I10F_LIT) {
    I10Vec *c = (I10Vec *)i10_alloc(sizeof(I10Vec));
    memset(c, 0, sizeof *c);
    i10_push(c, f->lit);
    i10_push(out, c);
    return 1;
  }
  if (f->kind == I10F_AND) {
    for (int i = 0; i < f->n; i++) {
      if (!tc_cnf(f->k[i], out) || out->n > TC_CNF) {
        return 0;
      }
    }
    return 1;
  }
  if (f->kind != I10F_OR) {
    return 0;
  }
  I10Vec acc = {NULL, 0, 0};
  I10Vec *e = (I10Vec *)i10_alloc(sizeof(I10Vec));
  memset(e, 0, sizeof *e);
  i10_push(&acc, e);
  for (int i = 0; i < f->n; i++) {
    I10Vec k = {NULL, 0, 0}, next = {NULL, 0, 0};
    if (!tc_cnf(f->k[i], &k) || (long)acc.n * k.n > TC_CNF) {
      return 0;
    }
    for (int x = 0; x < acc.n; x++) {
      for (int y = 0; y < k.n; y++) {
        const I10Vec *cx = (const I10Vec *)acc.v[x], *cy = (const I10Vec *)k.v[y];
        I10Vec *c = (I10Vec *)i10_alloc(sizeof(I10Vec));
        memset(c, 0, sizeof *c);
        for (int j = 0; j < cx->n; j++) {
          i10_push(c, cx->v[j]);
        }
        for (int j = 0; j < cy->n; j++) {
          i10_push(c, cy->v[j]);
        }
        i10_push(&next, c);
      }
    }
    acc = next;
  }
  for (int x = 0; x < acc.n; x++) {
    i10_push(out, acc.v[x]);
  }
  return out->n <= TC_CNF;
}

static void tc_add(TcCl *c) {
  int ix = g_tc_cl.n;
  i10_push(&g_tc_cl, c);
  for (int i = 0; i < c->n; i++) {
    int x = (int)c->l[i];
    if (x >= g_tc_nocc) {
      int m = 2 * x + 16;
      I10Vec *o = (I10Vec *)i10_alloc(sizeof(I10Vec) * (size_t)m);
      memset(o, 0, sizeof(I10Vec) * (size_t)m);
      if (g_tc_nocc > 0) {
        memcpy(o, g_tc_occ, sizeof(I10Vec) * (size_t)g_tc_nocc);
      }
      g_tc_occ = o;
      g_tc_nocc = m;
    }
    i10_push(&g_tc_occ[x], (void *)(intptr_t)ix);
  }
}

// --- the lemmas' certificates ----------------------------------------------------

static I10Atom *tc_less(int s, I10Term *a, I10Term *b) {
  I10Term *k[2] = {a, b};
  return i10_atom(0, ta_op_term(s, TA_LESS, k, 2), NULL);
}

// The literal of split item x, given the literals hyp of its leaf.
static I10Lit *tc_split_lit(const TvItem *x, I10Lit **hyp) {
  if (x->a == 0) {
    const I10Atom *e = hyp[x->b]->a;
    int s = tn_sort(e->l);
    return i10_lit(0, (x->sign > 0) ? tc_less(s, e->r, e->l) : tc_less(s, e->l, e->r));
  }
  I10Term *t = (I10Term *)x->tb;
  int s = tn_sort(t);
  TaNum zero = tn_num(s, 0);
  I10Term *z = ta_num_term(&zero);
  return i10_lit(0, (x->sign > 0) ? tc_less(s, z, t) : (x->sign < 0) ? tc_less(s, t, z) : i10_atom(1, t, z));
}

// The trichotomy of split item x.
static TcCl *tc_trichotomy(const TvItem *x, I10Lit **hyp) {
  TvItem y = *x;
  I10Lit *ls[3];
  for (int i = 0; i < 3; i++) {
    y.sign = 1 - i;
    ls[i] = (y.sign == 0 && x->a == 0) ? i10_lit(0, hyp[x->b]->a) : tc_split_lit(&y, hyp);
  }
  TcCl *c = tc_clause(ls, 3, 0);
  if (c != NULL) {
    c->tri = 1;
  }
  return c;
}

static int tc_mul(long long a, long long b, long long *r) {
  return !__builtin_mul_overflow(a, b, r) && *r <= TV_BIG && *r >= -TV_BIG;
}

static void tc_used(const TvCase *cs, int j, char *used) {
  if (j < 0 || used[j]) {
    return;
  }
  used[j] = 1;
  const TvItem *x = (const TvItem *)cs->items.v[j];
  switch (x->kind) {
    case TV_I_HYP:
      tc_used(cs, (cs->src != NULL) ? cs->src[x->a] : -1, used);
      break;
    case TV_I_PROD:
    case TV_I_ANTI:
    case TV_I_CONG:
      tc_used(cs, x->a, used);
      tc_used(cs, x->b, used);
      break;
    case TV_I_TPROD:
      tc_used(cs, x->a, used);
      break;
    default:
      break;
  }
  for (int e = 0; x->c != NULL && e < x->c->n; e++) {
    tc_used(cs, x->c->it[e], used);
  }
}

// The items case cs refutes with: those of its final sum, and the
// derivations of its identity or pair's literals.
static void tc_case_used(const TvCase *cs, char *used) {
  for (int e = 0; cs->fin != NULL && e < cs->fin->n; e++) {
    tc_used(cs, cs->fin->it[e], used);
  }
  int leaf[3] = {cs->identity, cs->pair[0], cs->pair[1]};
  for (int i = 0; i < 3 && cs->src != NULL; i++) {
    tc_used(cs, (leaf[i] >= 0) ? cs->src[leaf[i]] : -1, used);
  }
}

// The item case cs's leaf literal i is derived by, or -1 (also for -2, the
// zero of a sign split).
static int tc_leaf_src(const TvCase *cs, int i) {
  return (cs->src != NULL && i >= 0) ? cs->src[i] : -1;
}

// --- the certificates checked again ---------------------------------------------
//
// Before a certificate is written, its steps are redone over the
// polynomials of its literals (tff_poly.c), not the rows the decision
// computed with, so that a wrong factor or orientation drops the
// certificate rather than reaching a checker.

// The polynomial a certificate reads literal l as, compared with 0 by *rel:
// $less(a, b) is b - a > 0, ~ $less(a, b) is a - b >= 0, a = b is a - b = 0.
static TnPoly *tc_lit_poly(const I10Lit *l, int *rel) {
  const I10Atom *a = l->a;
  const I10Term *x, *y;
  if (a->eq && !l->neg) {
    x = a->l;
    y = a->r;
    *rel = TV_EQ;
  } else if (!a->eq && tn_op(a->l) == TA_LESS) {
    x = a->l->args[l->neg ? 0 : 1];
    y = a->l->args[l->neg ? 1 : 0];
    *rel = l->neg ? TV_GE : TV_GT;
  } else {
    return NULL;
  }
  int s = tn_sort(x);
  return (s < 0) ? NULL : tn_add(tn_poly(x, s), tn_scale(tn_poly(y, s), tn_num(s, -1)));
}

// The combination k of the items' polynomials p (each multiplier times its
// item's factor f), of sort s, and in *rel the relation it has; NULL when
// an item is missing or an inequality has a negative multiplier.
static TnPoly *tc_comb_poly(const TvComb *k, const long long *f, TnPoly *const *p, const int *rel, int s,
                            int *r) {
  TnPoly *acc = tn_const(s, tn_num(s, 0));
  int eq = 1, strict = 0;
  for (int e = 0; e < k->n; e++) {
    int it = k->it[e];
    long long m = k->m[e] * f[it];
    if (p[it] == NULL || p[it]->s != s || (m < 0 && rel[it] != TV_EQ)) {
      return NULL;
    }
    eq &= rel[it] == TV_EQ;
    strict |= rel[it] == TV_GT && m > 0;
    acc = tn_add(acc, tn_scale(p[it], tn_num(s, m)));
  }
  *r = eq ? TV_EQ : strict ? TV_GT : TV_GE;
  return acc;
}

// p over d, its constant rounded down when floor; NULL when d does not
// divide a coefficient it must.
static TnPoly *tc_div(const TnPoly *p, long long d, int floor) {
  if (d <= 0) {
    return NULL;
  }
  TnMono **ms = (TnMono **)i10_alloc(sizeof(TnMono *) * (size_t)(p->n + 1));
  for (int i = 0; i < p->n; i++) {
    const TnMono *m = p->m[i];
    if (m->c.d != 1 || (m->c.n % d != 0 && (m->n > 0 || !floor))) {
      return NULL;
    }
    // A linear combination can exceed the width of its multipliers.
    TaNum coefficient = m->c;
    coefficient.n = ta_floor_div(coefficient.n, d);
    ms[i] = tn_mono(coefficient, m->atoms, m->keys, m->n);
  }
  return tn_collect(p->s, ms, p->n);
}

static int tc_is_const(const TnPoly *p, long long k) {
  if (p->n == 0) {
    return k == 0;
  }
  return p->n == 1 && p->m[0]->n == 0 && p->m[0]->c.d == 1 && p->m[0]->c.n == k;
}

// Literal i of case cs's leaf as printed: its derivation's (pl, by item),
// or literal i of the lemma (hyp).
static const I10Lit *tc_leaf_lit(const TvCase *cs, I10Lit **hyp, const I10Lit **pl, int i) {
  if (i == -2) {
    return cs->zero;
  }
  return (tc_leaf_src(cs, i) >= 0) ? pl[cs->src[i]] : hyp[i];
}

static int tc_same(const I10Term *a, const I10Term *b) {
  return strcmp(tn_key(a), tn_key(b)) == 0;
}

// The literal p with every occurrence of the left side of the equation e
// replaced by its right side; NULL when e is no equation.
static const I10Lit *tc_rewrite(const I10Lit *e, const I10Lit *p) {
  if (e == NULL || p == NULL || e->neg || !e->a->eq) {
    return NULL;
  }
  return tv_rewrite(p, tn_key(e->a->l), e->a->r);
}

// The certificate of case cs of the lemma whose negated literals are hyp
// (by item, the literals il and factors f) holds.
static int tc_check(const TvCase *cs, I10Lit **hyp, I10Lit **il, const long long *f) {
  int ni = cs->items.n, s = -1;
  TnPoly **p = (TnPoly **)i10_alloc(sizeof(TnPoly *) * (size_t)(ni + 1));
  const I10Lit **pl = (const I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(ni + 1));
  int *rel = (int *)i10_alloc(sizeof(int) * (size_t)(ni + 1));
  char *used = (char *)i10_alloc((size_t)ni + 1);
  memset(used, 0, (size_t)ni + 1);
  tc_case_used(cs, used);
  g_tn_fail = 0;
  for (int j = 0; j < ni; j++) {
    const TvItem *x = (const TvItem *)cs->items.v[j];
    TnPoly *q = NULL;
    int r = TV_GE, cr = TV_EQ, ok = 1, loose = 0;
    p[j] = NULL;
    pl[j] = NULL;
    rel[j] = TV_GE;
    if (!used[j]) {
      continue;
    }
    switch (x->kind) {
      case TV_I_HYP:
      case TV_I_SPLIT:
        q = tc_lit_poly((x->kind == TV_I_HYP && cs->src != NULL && cs->src[x->a] >= 0) ? pl[cs->src[x->a]] : il[j],
                        &r);
        s = (s < 0 && q != NULL) ? q->s : s;
        break;
      case TV_I_CUT:
        q = (s == TA_INT) ? tc_comb_poly(x->c, f, p, rel, s, &cr) : NULL;
        q = (q != NULL && cr == TV_GT) ? tc_div(q, x->c->den, 0) : NULL;
        q = (q != NULL) ? tn_add(q, tn_const(s, tn_num(s, -1))) : NULL;
        break;
      case TV_I_ROUND:
        q = (s == TA_INT) ? tc_comb_poly(x->c, f, p, rel, s, &cr) : NULL;
        q = (q != NULL) ? tc_div(q, x->c->den, 1) : NULL;
        break;
      case TV_I_PROD:
        if (p[x->a] != NULL && p[x->b] != NULL && rel[x->a] != TV_EQ && rel[x->b] != TV_EQ) {
          q = tn_mul(p[x->a], p[x->b]);
          r = (rel[x->a] == TV_GT && rel[x->b] == TV_GT) ? TV_GT : TV_GE;
        }
        break;
      case TV_I_TPROD:
        if (p[x->a] != NULL && rel[x->a] == TV_EQ && tn_sort(x->tb) == s) {
          q = tn_mul(p[x->a], tn_poly(x->tb, s));
          r = TV_EQ;
        }
        break;
      case TV_I_SQ:
        s = (s < 0) ? tn_sort(x->ta) : s;
        if (s >= 0 && tn_sort(x->ta) == s && (x->tb == NULL || tn_sort(x->tb) == s)) {
          q = tn_poly(x->ta, s);
          if (x->tb != NULL) {
            q = tn_add(q, tn_scale(tn_poly(x->tb, s), tn_num(s, (x->sign > 0) ? 1 : -1)));
          }
          q = tn_mul(q, q);
        }
        break;
      case TV_I_LIT:
        loose = 1;
        pl[j] = hyp[x->a];
        q = tc_lit_poly(pl[j], &r);
        s = (s < 0 && q != NULL) ? q->s : s;
        break;
      case TV_I_ANTI:
        if (p[x->a] != NULL && p[x->b] != NULL && rel[x->a] != TV_GT && rel[x->b] != TV_GT &&
            p[x->a]->s == p[x->b]->s && tn_add(p[x->a], p[x->b])->n == 0) {
          q = p[x->a];
          r = TV_EQ;
        }
        break;
      case TV_I_EQN: {
        loose = 1;
        pl[j] = i10_lit(0, i10_atom(1, (I10Term *)x->ta, (I10Term *)x->tb));
        int es = tn_sort(x->ta);
        if (es >= 0) {
          q = tc_lit_poly(pl[j], &r);
          TnPoly *t = tc_comb_poly(x->c, f, p, rel, es, &cr);
          ok = q != NULL && t != NULL && cr == TV_EQ && x->c->den > 0 &&
               tn_add(t, tn_scale(q, tn_num(es, -x->c->den)))->n == 0;
        } else {
          const I10Lit *h = (x->c->n == 1) ? pl[x->c->it[0]] : NULL;
          long long m = (x->c->n == 1) ? x->c->m[0] * f[x->c->it[0]] : 0;
          ok = h != NULL && !h->neg && h->a->eq && x->c->den == 1 &&
               ((m == 1 && tc_same(h->a->l, x->ta) && tc_same(h->a->r, x->tb)) ||
                (m == -1 && tc_same(h->a->l, x->tb) && tc_same(h->a->r, x->ta)));
        }
        break;
      }
      case TV_I_CONG:
        loose = 1;
        pl[j] = tc_rewrite(pl[x->a], pl[x->b]);
        ok = pl[j] != NULL;
        q = ok ? tc_lit_poly(pl[j], &r) : NULL;
        break;
    }
    if (!ok || (!loose && (q == NULL || q->s != s))) {
      return 0;
    }
    p[j] = q;
    rel[j] = r;
  }
  if (cs->identity >= 0) {
    const I10Lit *h = tc_leaf_lit(cs, hyp, pl, cs->identity);
    if (h == NULL || !h->neg || !h->a->eq) {
      return 0;
    }
    const I10Lit *c = tv_canon_lit(h, NULL, NULL);
    int hs = tn_sort(h->a->l);
    return tc_same(c->a->l, c->a->r) ||
           (hs >= 0 && tn_add(tn_poly(h->a->l, hs), tn_scale(tn_poly(h->a->r, hs), tn_num(hs, -1)))->n == 0);
  }
  if (cs->pair[0] >= 0) {
    const I10Lit *a = tc_leaf_lit(cs, hyp, pl, cs->pair[0]), *b = tc_leaf_lit(cs, hyp, pl, cs->pair[1]);
    return a != NULL && b != NULL && a->neg != b->neg &&
           strcmp(tv_atom_key(tv_canon_lit(a, NULL, NULL)->a), tv_atom_key(tv_canon_lit(b, NULL, NULL)->a)) == 0;
  }
  if (cs->fin == NULL) {
    return 0;
  }
  int fr = TV_GE;
  long long k = cs->k;
  const TnPoly *t = (s >= 0) ? tc_comb_poly(cs->fin, f, p, rel, s, &fr) : NULL;
  return t != NULL && !g_tn_fail && tc_is_const(t, k) &&
         ((fr == TV_EQ) ? k != 0 : (fr == TV_GT) ? k <= 0 : k < 0);
}

// The clause of the zero sign of case cs's split of its leaf literal d, a
// disequation the leaf reads as e (not the lemma's literal): the lemma's
// literals and e's equation, refuted as complementary to d's derivation, so
// that the split's trichotomy resolves with it; NULL when that fails its
// check.
static TcCl *tc_zero(const TvCase *cs, const TcCl *cl, I10Lit **hyp, I10Lit **il, long long *f, int d,
                     const I10Lit *e, int i) {
  TvCase *z = (TvCase *)i10_alloc(sizeof(TvCase));
  *z = *cs;
  z->fin = NULL;
  z->identity = -1;
  z->pair[0] = d;
  z->pair[1] = -2;
  z->zero = i10_lit(0, e->a);
  if (!tc_check(z, hyp, il, f)) {
    return NULL;
  }
  I10Lit **ls = (I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(cl->n + 2));
  memcpy(ls, hyp, sizeof(I10Lit *) * (size_t)cl->n);
  ls[cl->n] = (I10Lit *)z->zero;
  TcCl *c = tc_clause(ls, cl->n + 1, 1);
  if (c != NULL) {
    c->lemma = i;
    c->cs = z;
    c->il = il;
    c->f = f;
  }
  return c;
}

// Lemma i (its clause cl) certified: a clause for each case of its
// refutation, with the case's certificate, and the trichotomy clause of
// each split literal (and the zero sign's clause of one read rewritten), in
// place of cl; 0 when it has no certificate.
static int tc_certify(const TcCl *cl, int i) {
  I10Lit **hyp = (I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(cl->n + 1));
  for (int j = 0; j < cl->n; j++) {
    hyp[j] = i10_lit(!(int)(cl->l[j] & 1u), (I10Atom *)g_tc_atom.v[cl->l[j] >> 1]);
  }
  TvCert *ct = tv_certify(hyp, cl->n);
  if (ct == NULL) {
    return 0;
  }
  I10Vec add = {NULL, 0, 0};
  I10StrSet tris;
  memset(&tris, 0, sizeof tris);
  for (int k = 0; k < ct->cases.n; k++) {
    const TvCase *cs = (const TvCase *)ct->cases.v[k];
    int ni = cs->items.n;
    I10Lit **il = (I10Lit **)i10_alloc(sizeof(I10Lit *) * (size_t)(ni + 1));
    long long *f = (long long *)i10_alloc(sizeof(long long) * (size_t)(ni + 1));
    I10Vec ls = {NULL, 0, 0};
    for (int j = 0; j < cl->n; j++) {
      i10_push(&ls, hyp[j]);
    }
    for (int j = 0; j < ni; j++) {
      const TvItem *x = (const TvItem *)cs->items.v[j];
      int ok = 1;
      switch (x->kind) {
        case TV_I_HYP: {
          // a derived literal's, or a lemma's with its sides turned round in
          // the leaf, row is of the other sign
          int d = (cs->src != NULL) ? cs->src[x->a] : -1;
          il[j] = (d >= 0) ? (I10Lit *)((const TvItem *)cs->items.v[d])->lit : hyp[x->a];
          f[j] = x->scale;
          int r;
          TnPoly *pp = (cs->canon != NULL) ? tc_lit_poly(il[j], &r) : NULL;
          TnPoly *pc = (pp != NULL) ? tc_lit_poly(cs->canon[x->a], &r) : NULL;
          if (pc != NULL && pp->n > 0 && pp->s == pc->s && tn_add(pp, pc)->n == 0) {
            f[j] = -x->scale;
          }
          break;
        }
        case TV_I_LIT:
          il[j] = hyp[x->a];
          f[j] = 1;
          break;
        case TV_I_SPLIT: {
          // a disequation of the leaf is split as the leaf read it; when that
          // is not the lemma's literal, its zero sign is a clause too
          I10Lit **lits = (cs->canon != NULL) ? cs->canon : hyp;
          int zero = x->a == 0 && cs->canon != NULL &&
                     (x->b >= cl->n || strcmp(tv_atom_key(lits[x->b]->a), tv_atom_key(hyp[x->b]->a)) != 0);
          I10Lit *l = tc_split_lit(x, lits);
          int av = tc_atom_var(l->a);   // before reading g_tc_atom.v, which it may move
          const I10Atom *a = (const I10Atom *)g_tc_atom.v[av];
          int flip = a->eq && strcmp(tn_key(a->l), tn_key(l->a->l)) != 0;
          il[j] = i10_lit(0, (I10Atom *)a);
          f[j] = flip ? -x->scale : x->scale;
          i10_push(&ls, il[j]);
          const char *key = tv_atom_key(l->a);
          if (!i10_ss_has(&tris, key)) {
            i10_ss_add(&tris, key);
            TcCl *t = tc_trichotomy(x, lits);
            if (t != NULL) {
              i10_push(&add, t);
            }
            TcCl *z = zero ? tc_zero(cs, cl, hyp, il, f, x->b, lits[x->b], i) : NULL;
            if (zero && z == NULL) {
              return 0;
            }
            if (z != NULL) {
              i10_push(&add, z);
            }
          }
          break;
        }
        case TV_I_PROD:
          ok = tc_mul(f[x->a], f[x->b], &f[j]);
          break;
        case TV_I_TPROD:
          f[j] = f[x->a];
          break;
        default:
          f[j] = 1;
          break;
      }
      for (int e = 0; ok && x->c != NULL && e < x->c->n; e++) {
        long long v;
        ok = tc_mul(x->c->m[e], f[x->c->it[e]], &v);
      }
      if (!ok) {
        return 0;
      }
    }
    for (int e = 0; cs->fin != NULL && e < cs->fin->n; e++) {
      long long v;
      if (!tc_mul(cs->fin->m[e], f[cs->fin->it[e]], &v)) {
        return 0;
      }
    }
    if (!tc_check(cs, hyp, il, f)) {
      fprintf(stderr, "FindProof: the certificate of a case of lemma %d fails its check\n", i);
      return 0;
    }
    TcCl *c = tc_clause((I10Lit *const *)ls.v, ls.n, 1);
    if (c != NULL) {
      c->lemma = i;
      c->cs = cs;
      c->il = il;
      c->f = f;
      i10_push(&add, c);
    }
  }
  for (int j = 0; j < add.n; j++) {
    tc_add((TcCl *)add.v[j]);
  }
  return 1;
}

// The names of a combination's items with their multipliers.
static const char *tc_comb(const TcCl *c, const TvComb *k, const char **nm) {
  const char *s = "";
  for (int e = 0; e < k->n; e++) {
    s = i10_fmt("%s%s%s:%lld", s, (e == 0) ? "" : ", ", nm[k->it[e]], k->m[e] * c->f[k->it[e]]);
  }
  return s;
}

// The certificate of a lemma's case c: its derived literals in order, each
// named, and how they and its literals (named h and their position in the
// clause, the literal of the case being the negation of the clause's)
// refute it.
static const char *tc_cert(const TcCl *c) {
  const TvCase *cs = c->cs;
  int ni = cs->items.n;
  char *used = (char *)i10_alloc((size_t)ni + 1);
  const char **nm = (const char **)i10_alloc(sizeof(char *) * (size_t)(ni + 1));
  tc_case_used(cs, used);
  int count[16] = {0};
  const char *s = "";
  for (int j = 0; j < ni; j++) {
    const TvItem *x = (const TvItem *)cs->items.v[j];
    if (x->kind == TV_I_HYP || x->kind == TV_I_SPLIT || x->kind == TV_I_LIT) {
      int d = (x->kind == TV_I_HYP && cs->src != NULL) ? cs->src[x->a] : -1;
      if (d >= 0) {
        nm[j] = nm[d];
        continue;
      }
      CdclLit l = cdcl_lit((u32)tc_atom_var(c->il[j]->a), !c->il[j]->neg);
      for (int p = 0; p < c->n; p++) {
        nm[j] = (c->l[p] == l) ? i10_fmt("h%d", p + 1) : nm[j];
      }
      continue;
    }
    if (!used[j]) {
      continue;
    }
    nm[j] = i10_fmt("%c%d", "hhcpqsrhaeg"[x->kind], ++count[x->kind]);
    const char *step = "";
    switch (x->kind) {
      case TV_I_CUT:
        step = i10_fmt("cut(%s, [%s], %lld)", nm[j], tc_comb(c, x->c, nm), x->c->den);
        break;
      case TV_I_ROUND:
        step = i10_fmt("rounding(%s, [%s], %lld)", nm[j], tc_comb(c, x->c, nm), x->c->den);
        break;
      case TV_I_PROD:
        step = i10_fmt("product(%s, %s, %s)", nm[j], nm[x->a], nm[x->b]);
        break;
      case TV_I_TPROD:
        step = i10_fmt("product(%s, %s, $fot(%s))", nm[j], nm[x->a], tc_term(x->tb));
        break;
      case TV_I_SQ: {
        const char *t = tc_term(x->ta);
        if (x->tb != NULL) {
          t = i10_fmt("%s(%s, %s)", (x->sign > 0) ? "$sum" : "$difference", t, tc_term(x->tb));
        }
        step = i10_fmt("square(%s, $fot(%s))", nm[j], t);
        break;
      }
      case TV_I_ANTI:
        step = i10_fmt("antisymmetry(%s, %s, %s)", nm[j], nm[x->a], nm[x->b]);
        break;
      case TV_I_EQN:
        step = i10_fmt("equation(%s, [%s], %lld, $fot(%s), $fot(%s))", nm[j], tc_comb(c, x->c, nm), x->c->den,
                       tc_term(x->ta), tc_term(x->tb));
        break;
      case TV_I_CONG:
        step = i10_fmt("congruence(%s, %s, %s)", nm[j], nm[x->a], nm[x->b]);
        break;
    }
    s = i10_fmt("%s%s, ", s, step);
  }
  // identity and pair are positions in the leaf's literals: a derived one's
  // step, or the lemma's, the clause's first ones.
  const char *in[3];
  int leaf[3] = {cs->identity, cs->pair[0], cs->pair[1]};
  for (int i = 0; i < 3; i++) {
    int d = tc_leaf_src(cs, leaf[i]);
    in[i] = (d >= 0) ? nm[d] : i10_fmt("h%d", leaf[i] + 1);
  }
  if (cs->zero != NULL) {
    CdclLit l = cdcl_lit((u32)tc_atom_var(cs->zero->a), !cs->zero->neg);
    for (int p = 0; p < c->n; p++) {
      in[2] = (c->l[p] == l) ? i10_fmt("h%d", p + 1) : in[2];
    }
  }
  if (cs->identity >= 0) {
    return i10_fmt("%sidentity(%s)", s, in[0]);
  }
  if (cs->pair[0] >= 0) {
    return i10_fmt("%scomplementary(%s, %s)", s, in[1], in[2]);
  }
  return i10_fmt("%ssum([%s], %lld)", s, tc_comb(c, cs->fin, nm), cs->k);
}

// --- the resolution chain -----------------------------------------------------

typedef struct TcProp {
  signed char *val;      // by variable: -1 unassigned, else the value of the positive literal
  int         *reason;   // by variable: the clause that implied it, -1 assumed
  CdclLit     *trail;
  int          nt;
} TcProp;

static int tc_value(const TcProp *p, CdclLit x) {
  int v = p->val[x >> 1];
  return (v < 0) ? -1 : (v == (int)!(x & 1u));
}

static void tc_assign(TcProp *p, CdclLit x, int reason) {
  p->val[x >> 1] = (signed char)!(x & 1u);
  p->reason[x >> 1] = reason;
  p->trail[p->nt++] = x;
}

// The clause c under p: 1 when one of its literals is true, else 0 with
// its one unassigned literal in *u (none: CDCL_NONE), -1 with two.
static int tc_status(const TcProp *p, const TcCl *c, CdclLit *u) {
  int open = 0;
  *u = CDCL_NONE;
  for (int i = 0; i < c->n; i++) {
    int v = tc_value(p, c->l[i]);
    if (v == 1) {
      return 1;
    }
    if (v < 0) {
      *u = c->l[i];
      open++;
    }
  }
  return (open > 1) ? -1 : 0;
}

// Unit propagation over the first n clauses: the index of a clause all of
// whose literals are false, or -1.
static int tc_propagate(TcProp *p, int n) {
  for (int i = 0; i < n; i++) {
    const TcCl *c = (const TcCl *)g_tc_cl.v[i];
    CdclLit u;
    if (c->n <= 1 && tc_status(p, c, &u) == 0) {
      if (u == CDCL_NONE) {
        return i;
      }
      tc_assign(p, u, i);
    }
  }
  for (int q = 0; q < p->nt; q++) {
    CdclLit f = p->trail[q] ^ 1u;
    if ((int)f >= g_tc_nocc) {
      continue;
    }
    const I10Vec *o = &g_tc_occ[f];
    for (int j = 0; j < o->n; j++) {
      int ci = (int)(intptr_t)o->v[j];
      if (ci >= n) {
        continue;
      }
      CdclLit u;
      if (tc_status(p, (const TcCl *)g_tc_cl.v[ci], &u) != 0) {
        continue;
      }
      if (u == CDCL_NONE) {
        return ci;
      }
      tc_assign(p, u, ci);
    }
  }
  return -1;
}

// The clause the conflict k proves: k resolved with the reasons of the
// trail's literals, the last first, a derived clause.
static TcCl *tc_derive(TcProp *p, int k) {
  int nv = g_tc_atom.n;
  char *in = (char *)i10_alloc((size_t)(2 * nv + 2));
  memset(in, 0, (size_t)(2 * nv + 2));
  const TcCl *kc = (const TcCl *)g_tc_cl.v[k];
  for (int i = 0; i < kc->n; i++) {
    in[kc->l[i]] = 1;
  }
  TcCl *d = (TcCl *)i10_alloc(sizeof(TcCl));
  memset(d, 0, sizeof *d);
  d->form = -1;
  d->lemma = -1;
  d->start = k;
  d->res = (int *)i10_alloc(sizeof(int) * (size_t)(p->nt + 1));
  d->piv = (int *)i10_alloc(sizeof(int) * (size_t)(p->nt + 1));
  for (int i = p->nt - 1; i >= 0; i--) {
    CdclLit x = p->trail[i];
    int v = (int)(x >> 1);
    if (p->reason[v] < 0 || !in[x ^ 1u]) {
      continue;
    }
    in[x ^ 1u] = 0;
    const TcCl *r = (const TcCl *)g_tc_cl.v[p->reason[v]];
    for (int j = 0; j < r->n; j++) {
      if (r->l[j] != x) {
        in[r->l[j]] = 1;
      }
    }
    d->res[d->nres] = p->reason[v];
    d->piv[d->nres++] = v;
  }
  d->l = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(2 * nv + 1));
  for (int x = 0; x < 2 * nv; x++) {
    if (in[x]) {
      d->l[d->n++] = (CdclLit)x;
    }
  }
  return d;
}

// The clause t (NULL: the empty clause) derived from the clauses before it
// by unit propagation; NULL when propagation does not refute its negation.
static TcCl *tc_rup(const CdclLit *t, int tn) {
  int nv = g_tc_atom.n;
  TcProp p;
  p.val = (signed char *)i10_alloc((size_t)nv + 1);
  memset(p.val, -1, (size_t)nv + 1);
  p.reason = (int *)i10_alloc(sizeof(int) * (size_t)(nv + 1));
  p.trail = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(nv + 1));
  p.nt = 0;
  for (int i = 0; i < tn; i++) {
    if (tc_value(&p, t[i] ^ 1u) < 0) {
      tc_assign(&p, t[i] ^ 1u, -1);
    }
  }
  int k = tc_propagate(&p, g_tc_cl.n);
  return (k < 0) ? NULL : tc_derive(&p, k);
}

typedef struct TcLog {
  I10Vec cls;   // the learned clauses (TcCl *)
} TcLog;

static void tc_learn(void *arg, const CdclLit *l, u32 n) {
  TcCl *c = (TcCl *)i10_alloc(sizeof(TcCl));
  memset(c, 0, sizeof *c);
  c->l = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(n + 1));
  memcpy(c->l, l, sizeof(CdclLit) * (size_t)n);
  c->n = (int)n;
  i10_push(&((TcLog *)arg)->cls, c);
}

// --- the records --------------------------------------------------------------

// The record of the input record tag (an axiom or definition), in the
// problem's words, cited as the decision cites it.
static const char *tc_input(const char *tag) {
  const char *key = i10_fmt("in %s", tag);
  const char *name = tc_named(key);
  if (name != NULL) {
    return name;
  }
  const I10Input *in = NULL;
  for (int i = 0; i < g_i10_inputs.n && in == NULL; i++) {
    const I10Input *x = (const I10Input *)g_i10_inputs.v[i];
    in = (strcmp(x->tag, tag) == 0) ? x : NULL;
  }
  const char *by = prov_intro_src(tag);
  by = (by != NULL) ? by : i10_fmt("file('%s', %s)", g_cli_probpath, tag);
  return tc_name_as(key, tc_rec("axiom", (in != NULL) ? tc_form(in->f) : "$true", by));
}

static const char *tc_defs(const I10Vec *defs) {
  const char *s = "";
  I10StrSet seen;
  memset(&seen, 0, sizeof seen);
  for (int i = 0; i < defs->n; i++) {
    const char *tag = (const char *)defs->v[i];
    if (!i10_ss_has(&seen, tag)) {
      i10_ss_add(&seen, tag);
      s = i10_fmt("%s, %s", s, tc_input(tag));
    }
  }
  return s;
}

// Fact f's clause, universally closed.
static const char *tc_closed(const TvFact *f) {
  int n0 = g_tc_bv.n;
  const char *q = tc_bind(f->vs);
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  for (int i = 0; i < f->n; i++) {
    ks[i] = i10_flit(f->lits[i]);
  }
  const char *body = tc_form(i10_flist(I10F_OR, ks, f->n));
  g_tc_bv.n = n0;
  g_tc_bn.n = n0;
  return (f->vs.n > 0) ? i10_fmt("! [%s] : %s", q, body) : body;
}

// The record of the clauses fact f's axiom Skolemizes into (those of its
// Skolem symbols), one record for all of them, since it introduces the
// symbols; *n is how many.
static const char *tc_skolemized(const TvFact *f, int *n) {
  I10Vec gs = {NULL, 0, 0};
  for (int k = 0; k < g_tv_facts.n; k++) {
    const TvFact *g = (const TvFact *)g_tv_facts.v[k];
    if (g->tag != NULL && f->tag != NULL && strcmp(g->tag, f->tag) == 0 && g->sk0 == f->sk0) {
      i10_push(&gs, (void *)g);
    }
  }
  *n = gs.n;
  const char *key = i10_fmt("skolem %s %d", f->tag, f->sk0);
  const char *name = tc_named(key);
  if (name != NULL) {
    return name;
  }
  const char *form = (gs.n == 1) ? tc_closed(f) : "", *sk = "";
  for (int i = 0; i < gs.n && gs.n > 1; i++) {
    form = i10_fmt("%s%s(%s)", form, (i == 0) ? "" : " & ", tc_closed((const TvFact *)gs.v[i]));
  }
  for (int i = f->sk0; i < f->sk1; i++) {
    sk = i10_fmt("%s%s%s", sk, (i == f->sk0) ? "" : ", ", (const char *)g_tv_sk.v[i]);
  }
  const char *in = tc_input(f->tag);
  return tc_name_as(key, tc_rec("plain", form, i10_fmt("inference(skolemize, [status(esa), new_symbols(skolem, "
                                                       "[%s])], [%s])", sk, in)));
}

// The clause of fact k with its variables bound, and the names it binds
// them by.
static const char *tc_fact(int k, const char ***names) {
  const TvFact *f = (const TvFact *)g_tv_facts.v[k];
  const char *key = i10_fmt("fact %d", k);
  const char *name = tc_named(key);
  if (name == NULL) {
    int n = 0;
    const char *from = (f->tag == NULL) ? tc_named("neg_conj")
                       : (f->sk1 > f->sk0) ? tc_skolemized(f, &n) : tc_input(f->tag);
    if (from == NULL) {
      from = tc_named("conjecture");
    }
    name = (n == 1) ? from : tc_rec("plain", tc_closed(f), i10_fmt("inference(clausify, [status(thm)], [%s])", from));
    name = tc_name_as(key, name);
  }
  int n0 = g_tc_bv.n;
  (void)tc_bind(f->vs);
  *names = (const char **)i10_alloc(sizeof(char *) * (size_t)(f->vs.n + 1));
  for (int i = 0; i < f->vs.n; i++) {
    (*names)[i] = (const char *)g_tc_bn.v[n0 + i];
  }
  g_tc_bv.n = n0;
  g_tc_bn.n = n0;
  return name;
}

// The record of formula i of the pass, with the records it follows from.
static const char *tc_formula(int i, const I10Input *in, const char *src) {
  const char *key = i10_fmt("form %d", i);
  const char *name = tc_named(key);
  if (name != NULL) {
    return name;
  }
  const I10Form *f = (const I10Form *)g_tv_fs.v[i];
  const TvProv *pv = (const TvProv *)g_tv_fprov.v[i];
  switch (pv->kind) {
    case TV_P_CONJ: {
      const char *c = tc_name_as("conjecture", tc_rec("conjecture", tc_form(in->f), src));
      const char *nc = tc_name_as("neg_conj", tc_rec("negated_conjecture", i10_fmt("~ (%s)", tc_form(in->f)),
                              i10_fmt("inference(negated_conjecture, [status(cth)], [%s])", c)));
      int sk0 = g_tc_skv.n;
      const char *body = tc_form((pv->pre != NULL) ? pv->pre : f);
      const char *sks = "", *binds = "";
      for (int j = sk0; j < g_tc_skv.n; j++) {
        const char *sk = (const char *)g_tc_skn.v[j];
        sks = i10_fmt("%s%s%s", sks, (j == sk0) ? "" : ", ", sk);
        binds = i10_fmt("%s, bind(%s, %s)", binds, ((const I10Name *)g_tc_skv.v[j])->base, sk);
      }
      const char *info = (g_tc_skv.n > sk0) ? i10_fmt("status(esa), new_symbols(skolem, [%s])%s", sks, binds)
                                           : "status(thm)";
      name = tc_rec("plain", body, i10_fmt("inference(skolemize, [%s], [%s%s])", info, nc, tc_defs(&pv->defs)));
      if (pv->pre != NULL) {
        name = tc_rec("plain", tc_form(f), i10_fmt("inference(instantiation, [status(thm)], [%s])", name));
      }
      break;
    }
    case TV_P_INST: {
      const TvFact *fa = (const TvFact *)g_tv_facts.v[pv->k];
      const char **vn;
      const char *fact = tc_fact(pv->k, &vn);
      const char *binds = "";
      I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(fa->n + 1));
      for (int c = 0; c < fa->n; c++) {
        I10Term *l = fa->lits[c]->a->l, *r = fa->lits[c]->a->r;
        for (int v = 0; v < fa->vs.n; v++) {
          l = tf_sub_term(l, fa->vs.v[v], pv->bind[v]);
          r = (r != NULL) ? tf_sub_term(r, fa->vs.v[v], pv->bind[v]) : NULL;
        }
        ks[c] = i10_flit(i10_lit(fa->lits[c]->neg, i10_atom(fa->lits[c]->a->eq, l, r)));
      }
      for (int v = 0; v < fa->vs.n; v++) {
        binds = i10_fmt("%s, bind(%s, %s)", binds, vn[v], tc_term(pv->bind[v]));
      }
      const char *raw = tc_form(i10_flist(I10F_OR, ks, fa->n)), *body = tc_form(f);
      name = (fa->vs.n == 0) ? fact
                             : tc_rec("plain", raw, i10_fmt("inference(instantiation, [status(thm)%s], [%s])",
                                                            binds, fact));
      if (strcmp(raw, body) != 0 || pv->defs.n > 0) {
        name = tc_rec("plain", body, i10_fmt("inference(theory_normalization, [status(thm)], [%s%s])", name,
                                             tc_defs(&pv->defs)));
      }
      break;
    }
  }
  return tc_name_as(key, name);
}

static const char *tc_write(int ci, const I10Input *in, const char *src, u32 depth);

// The records of a derived clause's chain: each resolution, and a factoring
// after one whose resolvent repeats a literal.
static const char *tc_write_chain(TcCl *d, const I10Input *in, const char *src, u32 depth) {
  const char *cur = tc_write(d->start, in, src, depth);
  const TcCl *k = (const TcCl *)g_tc_cl.v[d->start];
  I10Vec lits = {NULL, 0, 0};
  for (int i = 0; i < k->n; i++) {
    i10_push(&lits, (void *)(intptr_t)k->l[i]);
  }
  for (int s = 0; s < d->nres; s++) {
    const TcCl *r = (const TcCl *)g_tc_cl.v[d->res[s]];
    const char *other = tc_write(d->res[s], in, src, depth);
    I10Vec next = {NULL, 0, 0};
    for (int i = 0; i < lits.n; i++) {
      if ((int)((CdclLit)(intptr_t)lits.v[i] >> 1) != d->piv[s]) {
        i10_push(&next, lits.v[i]);
      }
    }
    for (int i = 0; i < r->n; i++) {
      if ((int)(r->l[i] >> 1) != d->piv[s]) {
        i10_push(&next, (void *)(intptr_t)r->l[i]);
      }
    }
    CdclLit *a = (CdclLit *)i10_alloc(sizeof(CdclLit) * (size_t)(next.n + 1));
    int n = 0, m = 0;
    for (int i = 0; i < next.n; i++) {
      a[n++] = (CdclLit)(intptr_t)next.v[i];
    }
    cur = tc_rec("plain", tc_clause_text(a, n), i10_fmt("inference(resolution, [status(thm)], [%s, %s])", cur, other));
    lits.n = 0;
    for (int i = 0; i < n; i++) {
      int dup = 0;
      for (int j = 0; j < m; j++) {
        dup |= a[j] == a[i];
      }
      if (!dup) {
        a[m++] = a[i];
        i10_push(&lits, (void *)(intptr_t)a[i]);
      }
    }
    if (m < n) {
      cur = tc_rec("plain", tc_clause_text(a, m), i10_fmt("inference(factoring, [status(thm)], [%s])", cur));
    }
  }
  return cur;
}

// The record of clause ci, with the records it follows from.
static const char *tc_write(int ci, const I10Input *in, const char *src, u32 depth) {
#ifdef THVM_TPTP_EMBEDDED
  cli_fe_check("arithmetic proof emission");
  if (depth > 512) {
    tp_giveup("arithmetic proof nesting exceeds the output bound");
  }
#endif
  TcCl *c = (TcCl *)g_tc_cl.v[ci];
  if (c->name != NULL) {
    return c->name;
  }
  const char *text = tc_clause_text(c->l, c->n);
  if (c->start >= 0) {
    c->name = tc_write_chain(c, in, src, depth + 1);
  } else if (c->tri) {
    c->name = tc_rec("plain", text, "introduced(tautology, [trichotomy])");
  } else if (c->lemma >= 0) {
    const char *how = (c->cs != NULL) ? i10_fmt(", certificate([%s])", tc_cert(c)) : "";
    c->name = tc_rec("plain", text, i10_fmt("introduced(tautology, [arithmetic_lemma%s])", how));
  } else {
    const char *f = tc_formula(c->form, in, src);
    const char *ftext = tc_form((const I10Form *)g_tv_fs.v[c->form]);
    c->name = (strcmp(ftext, text) == 0) ? f
                                         : tc_rec("plain", text, i10_fmt("inference(clausify, [status(thm)], [%s])", f));
  }
  return c->name;
}

// The decided pass's refutation of the conjecture in (cited as src) as the
// text of a TSTP proof, or NULL past a cap.
#ifdef THVM_TPTP_EMBEDDED
static int tc_deadline_poll(void *arg) {
  (void)arg;
  return cli_fe_late();
}
#endif

static void tc_reset(void) {
  memset(&g_tc_out, 0, sizeof g_tc_out);
  memset(&g_tc_bv, 0, sizeof g_tc_bv);
  memset(&g_tc_bn, 0, sizeof g_tc_bn);
  memset(&g_tc_skix, 0, sizeof g_tc_skix);
  memset(&g_tc_skv, 0, sizeof g_tc_skv);
  memset(&g_tc_skn, 0, sizeof g_tc_skn);
  memset(&g_tc_skfs, 0, sizeof g_tc_skfs);
  memset(&g_tc_skf, 0, sizeof g_tc_skf);
  memset(&g_tc_akey, 0, sizeof g_tc_akey);
  memset(&g_tc_atom, 0, sizeof g_tc_atom);
  memset(&g_tc_cl, 0, sizeof g_tc_cl);
  memset(&g_tc_rec, 0, sizeof g_tc_rec);
  memset(&g_tc_names, 0, sizeof g_tc_names);
  g_tc_occ = NULL;
  g_tc_nocc = 0;
  g_tc_n = 0;
}

// The proof of the conjecture conj by a witness (ta_prove_existentials):
// conj, its negation, the negation's instance inst at the witness (binds
// its bind(X, value) items), and that instance evaluated to $false.
static char *tc_witness_proof(const I10Form *conj, const I10Form *inst, const char *binds, const char *src) {
  tc_reset();
  const char *c = tc_rec("conjecture", tc_form(conj), src);
  const char *n = tc_rec("negated_conjecture", i10_fmt("~ (%s)", tc_form(conj)),
                         i10_fmt("inference(negated_conjecture, [status(cth)], [%s])", c));
  const char *i = tc_rec("plain", i10_fmt("~ (%s)", tc_form(inst)),
                         i10_fmt("inference(instantiation, [status(thm)%s], [%s])", binds, n));
  tc_rec("plain", "$false", i10_fmt("inference(evaluation, [status(thm)], [%s])", i));
  const char *body = "";
  for (int k = 0; k < g_tc_out.n; k++) {
    body = i10_fmt("%s%s\n", body, (const char *)g_tc_out.v[k]);
  }
  return strdup(i10_fmt("%% SZS output start Proof for %s\n%s%% SZS output end Proof for %s\n", g_cli_probpath,
                        body, g_cli_probpath));
}

static char *tc_proof(const I10Input *in, const char *src) {
  tc_reset();
  const char *last = NULL;
  for (int i = 0; i < g_tv_fs.n; i++) {
#ifdef THVM_TPTP_EMBEDDED
    cli_fe_check("arithmetic certificate");
#endif
    // The negated conjecture's record first, so that it introduces every
    // Skolem constant the instances use.
    if (((const TvProv *)g_tv_fprov.v[i])->kind == TV_P_CONJ) {
      tc_formula(i, in, src);
    }
  }
  if (g_tv_false != NULL) {
    // An instance false outright: its normalization is the refutation.
    I10Form *ff = i10_ffalse();
    i10_push(&g_tv_fs, ff);
    i10_push(&g_tv_fprov, (void *)g_tv_false);
    last = tc_formula(g_tv_fs.n - 1, in, src);
  } else {
    for (int i = 0; i < g_tv_fs.n; i++) {
#ifdef THVM_TPTP_EMBEDDED
    cli_fe_check("arithmetic certificate");
#endif
      I10Vec cs = {NULL, 0, 0};
      if (!tc_cnf((const I10Form *)g_tv_fs.v[i], &cs)) {
        return NULL;
      }
      for (int j = 0; j < cs.n; j++) {
        const I10Vec *c = (const I10Vec *)cs.v[j];
        TcCl *cl = tc_clause((I10Lit *const *)c->v, c->n, 0);
        if (cl != NULL) {
          cl->form = i;
          tc_add(cl);
        }
      }
    }
    for (int i = 0; i < g_tv_lemma.n; i++) {
#ifdef THVM_TPTP_EMBEDDED
    cli_fe_check("arithmetic certificate");
#endif
      const I10Vec *v = (const I10Vec *)g_tv_lemma.v[i];
      TcCl *cl = tc_clause((I10Lit *const *)v->v, v->n, 1);
      if (cl != NULL && !tc_certify(cl, i)) {
        cl->lemma = i;
        tc_add(cl);
      }
    }
    Cdcl *s = cdcl_new();
    if (s == NULL) {
      return NULL;
    }
#ifdef THVM_TPTP_EMBEDDED
    s->poll = tc_deadline_poll;
#endif
    for (int v = 0; v < g_tc_atom.n; v++) {
      cdcl_new_var(s);
    }
    for (int i = 0; i < g_tc_cl.n; i++) {
      const TcCl *c = (const TcCl *)g_tc_cl.v[i];
      cdcl_add_clause(s, c->l, (u32)c->n);
    }
    TcLog log;
    memset(&log, 0, sizeof log);
    s->learn = tc_learn;
    s->learn_arg = &log;
    int r = cdcl_solve(s, NULL, 0, TC_CONFL);
    cdcl_free(s);
    if (r != 0) {
      return NULL;
    }
    for (int i = 0; i < log.cls.n; i++) {
#ifdef THVM_TPTP_EMBEDDED
    cli_fe_check("arithmetic certificate");
#endif
      const TcCl *t = (const TcCl *)log.cls.v[i];
      TcCl *d = tc_rup(t->l, t->n);
      if (d == NULL) {
        return NULL;
      }
      tc_add(d);
    }
    TcCl *e = tc_rup(NULL, 0);
    if (e == NULL || e->n != 0) {
      return NULL;
    }
    tc_add(e);
    last = tc_write(g_tc_cl.n - 1, in, src, 0);
  }
  (void)last;
  const char *types = "";
  for (int i = 0; i < g_tc_skv.n; i++) {
    const char *n = (const char *)g_tc_skn.v[i];
    const char *sort = te_var_sort((const I10Name *)g_tc_skv.v[i]);
    types = i10_fmt("%stff(%s_type, type, %s: %s).\n", types, n, n, tc_sort(sort));
  }
  for (int i = 0; i < g_tc_skf.n; i++) {
    const TeSym *y = te_sym_find((const char *)g_tc_skf.v[i]);
    if (y == NULL) {
      continue;
    }
    const char *a = "";
    for (int j = 0; j < y->nargs; j++) {
      a = i10_fmt("%s%s%s", a, (j == 0) ? "" : " * ", tc_sort(y->args[j]));
    }
    const char *res = tc_sort(y->res);
    const char *ty = (y->nargs == 0) ? res : (y->nargs == 1) ? i10_fmt("%s > %s", a, res)
                                                             : i10_fmt("(%s) > %s", a, res);
    types = i10_fmt("%stff(%s_type, type, %s: %s).\n", types, y->name, y->name, ty);
  }
  const char *body = "";
  for (int i = 0; i < g_tc_out.n; i++) {
#ifdef THVM_TPTP_EMBEDDED
    cli_fe_check("arithmetic certificate");
#endif
    body = i10_fmt("%s%s\n", body, (const char *)g_tc_out.v[i]);
  }
  return strdup(i10_fmt("%% SZS output start Proof for %s\n%s%s%% SZS output end Proof for %s\n", g_cli_probpath,
                        types, body, g_cli_probpath));
}
