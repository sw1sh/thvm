// Integer quantifiers over a short range. ! [X: $int] : F is the conjunction
// of the values of F at the integers that can falsify it, and ? [X: $int] : F
// the disjunction of those at the integers that can satisfy it, so where F
// itself bounds X by numerals, as in
//
//   ! [B: $int] : ((~ $less(B,0) & $less(B,3)) => (p(B) <=> q(B))),
//
// the quantifier goes: p(0) <=> q(0), and so on. In a problem whose integers
// are only such variables and numerals no arithmetic is left, and the lanes
// for finite domains decide it. Where a term has an integer value the
// quantifier stays: p(f(c)) needs one instance, but every value of f(c)
// after an expansion.

// The integers from lo to hi, none when lo > hi.
typedef struct {
  long long lo, hi;
} TrSpan;

#define TR_END    (1ll << 60)   // stands for infinity
#define TR_VALUES 64            // the longest range taken apart
#define TR_ROOM   4096          // literals of one formula taken apart
#define TR_TOTAL  40000         // literals of a problem taken apart

static const TrSpan k_tr_all = {-TR_END, TR_END}, k_tr_none = {1, 0};

static TrSpan tr_both(TrSpan a, TrSpan b) {
  return (TrSpan){a.lo > b.lo ? a.lo : b.lo, a.hi < b.hi ? a.hi : b.hi};
}

static TrSpan tr_either(TrSpan a, TrSpan b) {
  if (a.lo > a.hi || b.lo > b.hi) {
    return a.lo > a.hi ? b : a;
  }
  return (TrSpan){a.lo < b.lo ? a.lo : b.lo, a.hi > b.hi ? a.hi : b.hi};
}

static int tr_numeral(const I10Term *t, long long *n) {
  TaNum x;
  if (t->var != NULL || t->fun->name->base[0] != '\x01' || !ta_parse(t->fun->name->base + 1, &x) ||
      x.s != TA_INT || x.n <= -TR_END || x.n >= TR_END) {
    return 0;
  }
  *n = (long long)x.n;
  return 1;
}

// The comparison of a literal as "l < r + shift", or 0.
static int tr_less(const I10Atom *a, const I10Term **l, const I10Term **r, int *shift) {
  if (a->eq || a->l->var != NULL || a->l->nargs != 2 || a->l->fun->name->base[0] != '\x03') {
    return 0;
  }
  int op = ta_op_ix(a->l->fun->name->base + 1);
  if (op != TA_LESS && op != TA_LESSEQ && op != TA_GREATER && op != TA_GREATEREQ) {
    return 0;
  }
  int turned = op == TA_GREATER || op == TA_GREATEREQ;
  *l = a->l->args[turned];
  *r = a->l->args[!turned];
  *shift = op == TA_LESSEQ || op == TA_GREATEREQ;
  return 1;
}

static TrSpan tr_span_lit(const I10Lit *lit, const I10Name *x, int value) {
  const I10Atom *a = lit->a;
  const I10Term *l, *r;
  long long n;
  int shift;
  value ^= lit->neg;
  if (a->eq) {
    l = a->l->var == x ? a->l : a->r;
    r = l == a->l ? a->r : a->l;
    return value && l->var == x && tr_numeral(r, &n) ? (TrSpan){n, n} : k_tr_all;
  }
  if (!tr_less(a, &l, &r, &shift)) {
    return k_tr_all;
  }
  if (l->var == x && tr_numeral(r, &n)) {
    return value ? (TrSpan){-TR_END, n + shift - 1} : (TrSpan){n + shift, TR_END};
  }
  if (r->var == x && tr_numeral(l, &n)) {
    return value ? (TrSpan){n - shift + 1, TR_END} : (TrSpan){-TR_END, n - shift};
  }
  return k_tr_all;
}

// A range that holds every integer x at which f can have the truth value.
static TrSpan tr_span(const I10Form *f, const I10Name *x, int value) {
  switch (f->kind) {
    case I10F_LIT:
      return tr_span_lit(f->lit, x, value);
    case I10F_NOT:
      return tr_span(f->k[0], x, !value);
    case I10F_AND:
    case I10F_OR: {
      int    all = (f->kind == I10F_AND) == value;
      TrSpan s = all ? k_tr_all : k_tr_none;
      for (int i = 0; i < f->n; i++) {
        TrSpan k = tr_span(f->k[i], x, value);
        s = all ? tr_both(s, k) : tr_either(s, k);
      }
      return s;
    }
    case I10F_CONN: {
      if (f->conn == I10C_XOR) {
        return k_tr_all;
      }
      // Each other one is a disjunction, of sides negated or not, or for ~|
      // the negation of one.
      int    na = f->conn == I10C_IMPLIES || f->conn == I10C_NAND;
      int    nb = f->conn == I10C_FOLLOWS || f->conn == I10C_NAND;
      int    v = value ^ (f->conn == I10C_NOR);
      TrSpan a = tr_span(f->k[0], x, v ^ na), b = tr_span(f->k[1], x, v ^ nb);
      return v ? tr_either(a, b) : tr_both(a, b);
    }
    case I10F_ALL:
    case I10F_EX:
      return tr_span(f->k[0], x, value);
    default:
      return k_tr_all;
  }
}

static long tr_size(const I10Form *f) {
  long n = f->kind == I10F_LIT;
  for (int i = 0; i < f->n; i++) {
    n += tr_size(f->k[i]);
  }
  return n;
}

// f with its comparisons and equations of integer numerals decided.
static I10Form *tr_decide(I10Form *f) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    const I10Term *l = a->l, *r = a->r;
    long long m, n;
    int shift = 0;
    if ((a->eq || tr_less(a, &l, &r, &shift)) && tr_numeral(l, &m) && tr_numeral(r, &n)) {
      return ta_truth((a->eq ? m == n : m < n + shift) != f->lit->neg);
    }
    return f;
  }
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  int same = 1;
  for (int i = 0; i < f->n; i++) {
    ks[i] = tr_decide(f->k[i]);
    same &= ks[i] == f->k[i];
  }
  if (same) {
    return f;
  }
  I10Form *g = i10_flist(f->kind, ks, f->n);
  g->conn = f->conn;
  g->vs = f->vs;
  return g;
}

static I10Form *tr_form(I10Form *f, long *room);

// The quantifier f without its variable number at, whose values are s.
static I10Form *tr_instances(const I10Form *f, int at, TrSpan s, long *room) {
  I10VSet rest = {(I10Name **)i10_alloc(sizeof(I10Name *) * (size_t)f->vs.n), 0};
  for (int i = 0; i < f->vs.n; i++) {
    if (i != at) {
      rest.v[rest.n++] = f->vs.v[i];
    }
  }
  I10Vec ks = {NULL, 0, 0};
  for (long long n = s.lo; n <= s.hi; n++) {
    I10Term *t = i10_app(i10_symbol(i10_fmt("\x01%lld", n), 0, 0), NULL, 0);
    i10_push(&ks, tf_fold(tr_decide(tf_sub_form(f->k[0], f->vs.v[at], t))));
  }
  I10Form *g = tf_fold(i10_flist(f->kind == I10F_ALL ? I10F_AND : I10F_OR, (I10Form **)ks.v, ks.n));
  return tr_form(rest.n > 0 && !ta_const(g) ? i10_fq(f->kind, rest, g) : g, room);
}

// f without its integer quantifiers over a short range, the outer ones
// first, since their values can bound an inner one.
static I10Form *tr_form(I10Form *f, long *room) {
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    long size = tr_size(f->k[0]);
    for (int i = 0; i < f->vs.n; i++) {
      if (strcmp(te_var_sort(f->vs.v[i]), "$int") != 0) {
        continue;
      }
      TrSpan s = tr_span(f->k[0], f->vs.v[i], f->kind == I10F_EX);
      if (s.lo > s.hi) {
        return ta_truth(f->kind == I10F_ALL);
      }
      if (s.hi - s.lo < TR_VALUES && size * (s.hi - s.lo) <= *room) {
        *room -= size * (s.hi - s.lo);
        return tr_instances(f, i, s, room);
      }
    }
  }
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  int same = 1;
  for (int i = 0; i < f->n; i++) {
    ks[i] = tr_form(f->k[i], room);
    same &= ks[i] == f->k[i];
  }
  if (same) {
    return f;
  }
  I10Form *g = i10_flist(f->kind, ks, f->n);
  g->conn = f->conn;
  g->vs = f->vs;
  return tf_fold(g);
}

static I10Form *tr_ranges(I10Form *f) {
  long room = TR_ROOM;
  return tr_form(f, &room);
}

// Has the term an integer value that is no numeral, or an operation in it?
static int tr_term_valued(const I10Term *t) {
  if (t->var != NULL || t->fun->name->base[0] == '\x01') {
    return 0;
  }
  const TeSym *sym = te_sym_find(t->fun->name->base);
  if (sym == NULL ? t->fun->name->base[0] == '\x03' : strcmp(sym->res, "$int") == 0) {
    return 1;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (tr_term_valued(t->args[i])) {
      return 1;
    }
  }
  return 0;
}

static int tr_valued(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    if (a->eq) {
      return tr_term_valued(a->l) || tr_term_valued(a->r);
    }
    for (int i = 0; i < a->l->nargs; i++) {
      if (tr_term_valued(a->l->args[i])) {
        return 1;
      }
    }
    return 0;
  }
  for (int i = 0; i < f->n; i++) {
    if (tr_valued(f->k[i])) {
      return 1;
    }
  }
  return 0;
}

static void tr_apply(void) {
  int n = g_i10_inputs.n;
  long total = 0;
  for (int i = 0; i < n; i++) {
    if (tr_valued(((const I10Input *)g_i10_inputs.v[i])->f)) {
      return;
    }
  }
  I10Form **g = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(n + 1));
  for (int i = 0; i < n && total <= TR_TOTAL; i++) {
    I10Form *f = ((const I10Input *)g_i10_inputs.v[i])->f;
    g[i] = tr_ranges(f);
    total += g[i] != f ? tr_size(g[i]) : 0;
  }
  for (int i = 0; i < n && total <= TR_TOTAL; i++) {
    I10Input *in = (I10Input *)g_i10_inputs.v[i];
    if (g[i] != in->f && in->arithmetic_source == NULL && prov_intro_at(in->tag, 0) == NULL) {
      in->arithmetic_source = i10_fmt("inference(theory_normalization, [status(thm)], "
                                      "[file('%s', %s)])", g_cli_probpath, in->tag);
    }
    in->f = g[i];
  }
}
