// ===================================================================
// FOOL (TPTP TX0) to TF0: formulas as terms, $ite and $let
// ===================================================================
//
// The parsed records (ifeq10.c) may hold the term forms of FOOL; this pass
// rewrites them to TF0 before the type check of tff_erase.c, so that the
// arithmetic and the sort erasure there see plain TF0.  The translation is
// Kotelnikov, Kovacs, Reger and Voronkov's ("The Vampire and the FOOL",
// CPP 2016), with Vampire's naming, but formulas in term position are split
// out of their atoms instead of named by bool terms:
//   * $o as a sort becomes a fresh sort bool with constants tt != ff;
//   * a quantifier over $o variables is expanded over $true and $false (the
//     case split their FOOL paramodulation makes), so that no variable of
//     sort bool remains; one too large to expand keeps its variables, of sort
//     bool, with the axiom ! [X: bool] : (X = tt | X = ff), and a variable X
//     in formula position reads X = tt;
//   * a formula F in term position is split out of the atom A[F] around it:
//     (F & A[tt]) | (~F & A[ff]), F named by a fresh predicate unless it is
//     a literal, so that $o symbols stay predicates and no term of sort bool
//     but tt and ff remains; past TF_LIFT_MAX in one atom, F becomes bG(xs),
//     xs its free variables, defined by (F => bG(xs) = tt) & (~F => bG(xs) =
//     ff);
//   * an equation of $o terms is an equivalence (a term equation when both
//     sides are variables);
//   * $ite(c, a, b) in formula position reads (c => a) & (~c => b), c named
//     by a fresh predicate unless it is a literal; in term position it
//     becomes iG(xs), defined by (c => iG(xs) = a) & (~c => iG(xs) = b);
//   * $let(f(ys) := s, t) defines a fresh lG(xs, ys) = s (or <=> s) and
//     reads f(us) in t as lG(xs, us); $o parameters
//     are expanded like quantified variables; the parser split a tuple
//     binding into one binding per component.
// Each definition is an axiom record of its own, cited in a proof as
// introduced(definition, ...); the axioms of bool as theory axioms.
// docs/ATP/typed_first_order.md has the soundness argument.

enum { TF_TERM, TF_BOOL, TF_HOLDS };

// Expanding $o variables copies a formula once per truth assignment: at
// most this many nodes over the copies on one path.
#define TF_EXPAND_MAX 65536L

// Each formula split out of an atom doubles it: at most this many per atom.
#define TF_LIFT_MAX 3

// A $let symbol's translation: lG applied to the definition's free
// variables xs, then to the symbol's arguments.
typedef struct TfLet {
  I10Fun *g;
  I10VSet xs;
  I10Term *inline_rhs;
} TfLet;

// A $o variable bound to a truth value by an expansion.
typedef struct TfBind {
  const I10Name *v;
  int val;
} TfBind;

// A formula split out of the atom being translated: the atom holds the
// variable p where the formula was, c is the formula or its name.
typedef struct TfLift {
  I10Name *p;
  I10Form *c;
} TfLift;

static const char *g_tf_bool;     // the sort for $o, NULL until needed
static I10Fun     *g_tf_tt;
static I10Fun     *g_tf_ff;
static int         g_tf_active;   // the translation changed something
static int         g_tf_boolvar;  // a variable of sort bool remains
static I10Vec      g_tf_lifts;    // TfLift *, of the atoms being translated
static int         g_tf_frame;    // the innermost atom's first lift, or -1
static I10StrMap   g_tf_let;      // $let symbol -> 1 + index into g_tf_lets
static I10Vec      g_tf_lets;     // TfLet *
static I10Vec      g_tf_out;      // the translated records and definitions
static I10Vec      g_tf_ovars;    // the $o variables kept, sort bool at the end
static I10Vec      g_tf_env;      // TfBind *, innermost last
static long        g_tf_mult;     // the copies the expansions on the path make
static int         g_tf_n[3];     // bG, iG, lG numbering

static I10Term *tf_term(const I10Term *t);
static I10Term *tf_bool(const I10Term *t);
static I10Form *tf_holds(const I10Term *t);
static I10Form *tf_form(const I10Form *f);

static int tf_is_o(const char *s) {
  return strcmp(s, "$o") == 0;
}

// The sort of a term as parsed: $o for formulas and predicates.
static const char *tf_sort(const I10Term *t) {
  switch (t->fool) {
    case I10X_FORM:
      return "$o";
    case I10X_ITE:
      return tf_sort(t->args[1]);
    case I10X_LET:
      return tf_sort(t->let->body);
    case I10X_TUPLE:
      return "a tuple";
    default:
      break;
  }
  if (t->var != NULL) {
    return te_var_sort(t->var);
  }
  const char *name = t->fun->name->base;
  if (t->fun->pred) {
    return "$o";
  }
  if (name[0] == '\x01') {
    TaNum x;
    return ta_parse(name + 1, &x) ? k_ta_sort[x.s] : "$int";
  }
  if (name[0] == '\x03') {
    int op = ta_op_ix(name + 1);
    int s = (op >= 0 && t->nargs > 0) ? ta_sort_ix(tf_sort(t->args[0])) : -1;
    int r = (s >= 0) ? ta_op_res(op, s) : -1;
    return (r >= 0) ? k_ta_sort[r] : "$i";
  }
  const TeSym *s = te_sym_find(name);
  return (s != NULL) ? s->res : "$i";
}

static long tf_size_form(const I10Form *f);

static long tf_size_term(const I10Term *t) {
  long n = 1;
  switch (t->fool) {
    case I10X_FORM:
      return n + tf_size_form(t->form);
    case I10X_LET:
      for (int i = 0; i < t->let->n; i++) {
        n += tf_size_term(t->let->defs[i]->rhs);
      }
      return n + tf_size_term(t->let->body);
    default:
      break;
  }
  for (int i = 0; i < t->nargs; i++) {
    n += tf_size_term(t->args[i]);
  }
  return n;
}

static long tf_size_form(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    return 1 + tf_size_term(f->lit->a->l) + (f->lit->a->eq ? tf_size_term(f->lit->a->r) : 0);
  }
  long n = 1;
  for (int i = 0; i < f->n; i++) {
    n += tf_size_form(f->k[i]);
  }
  return n;
}

// The truth value an expansion binds v to, or -1.
static int tf_env(const I10Name *v) {
  for (int i = g_tf_env.n - 1; i >= 0; i--) {
    const TfBind *b = (const TfBind *)g_tf_env.v[i];
    if (b->v == v) {
      return b->val;
    }
  }
  return -1;
}

// Whether n $o variables over a body of size nodes can be expanded.
static int tf_expand_ok(int n, long size) {
  return n <= 8 && (size << n) <= TF_EXPAND_MAX / g_tf_mult;
}

// Binds the $o variables vs[i] with o[i] set to the bits of m, from bit 0.
static void tf_env_push(I10Name *const *vs, const int *o, int n, int m) {
  for (int i = 0, bit = 0; i < n; i++) {
    if (o[i]) {
      TfBind *b = (TfBind *)i10_alloc(sizeof(TfBind));
      b->v = vs[i];
      b->val = (m >> bit++) & 1;
      i10_push(&g_tf_env, b);
    }
  }
}

static void tf_need_bool(void) {
  if (g_tf_bool != NULL) {
    return;
  }
  g_tf_active = 1;
  g_tf_bool = te_fresh("bool");
  i10_ss_add(&g_te_sorts, g_tf_bool);
  const char *tt = te_fresh("tt");
  const char *ff = te_fresh("ff");
  TeSym *s = (TeSym *)i10_alloc(2 * sizeof(TeSym));
  s[0].name = tt;
  s[0].res = g_tf_bool;
  s[1].name = ff;
  s[1].res = g_tf_bool;
  te_sym_put(&s[0]);
  te_sym_put(&s[1]);
  g_tf_tt = i10_symbol(tt, 0, 0);
  g_tf_ff = i10_symbol(ff, 0, 0);
}

static const char *tf_vsort(const I10Name *v) {
  const char *s = te_var_sort(v);
  return tf_is_o(s) ? g_tf_bool : s;
}

// The $o variables among vs keep sort bool.
static void tf_keep_vars(I10Name *const *vs, int n) {
  for (int i = 0; i < n; i++) {
    if (tf_is_o(te_var_sort(vs[i]))) {
      tf_need_bool();
      g_tf_boolvar = 1;
      i10_push(&g_tf_ovars, vs[i]);
    }
  }
}

static I10Form *tf_eq(int neg, I10Term *l, I10Term *r) {
  return i10_flit(i10_lit(neg, i10_atom(1, l, r)));
}

static I10Form *tf_atom(I10Term *p) {
  return i10_flit(i10_lit(0, i10_atom(0, p, NULL)));
}

static I10Term *tf_truth(int v) {
  return i10_app(v ? g_tf_tt : g_tf_ff, NULL, 0);
}

static I10Form *tf_is_tt(I10Term *b) {
  return tf_eq(0, b, tf_truth(1));
}

static I10Form *tf_and(I10Form *a, I10Form *b) {
  return i10_f2(I10F_AND, 0, a, b);
}

static I10Form *tf_imp(I10Form *a, I10Form *b) {
  return i10_f2(I10F_CONN, I10C_IMPLIES, a, b);
}

// (c => g = a) & (~c => g = b), with a and b tt and ff: the definition of
// a formula's name.
static I10Form *tf_cases(I10Form *c, I10Term *g, I10Term *a, I10Term *b) {
  return tf_and(tf_imp(c, tf_eq(0, g, a)), tf_imp(i10_f1(I10F_NOT, c), tf_eq(0, g, b)));
}

static I10Term *tf_sub_term(I10Term *t, const I10Name *p, I10Term *r) {
  if (t->var != NULL) {
    return (t->var == p) ? r : t;
  }
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < t->nargs; i++) {
    a[i] = tf_sub_term(t->args[i], p, r);
  }
  return i10_app(t->fun, a, t->nargs);
}

// f with the variable p, bound nowhere in f, replaced by r.
static I10Form *tf_sub_form(I10Form *f, const I10Name *p, I10Term *r) {
  if (!i10_vs_has(i10_free(f), p)) {
    return f;
  }
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    I10Term *rr = a->eq ? tf_sub_term(a->r, p, r) : NULL;
    return i10_flit(i10_lit(f->lit->neg, i10_atom(a->eq, tf_sub_term(a->l, p, r), rr)));
  }
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  for (int i = 0; i < f->n; i++) {
    ks[i] = tf_sub_form(f->k[i], p, r);
  }
  I10Form *g = i10_flist(f->kind, ks, f->n);
  g->conn = f->conn;
  g->vs = f->vs;
  return g;
}

// Opens an atom, for the formulas its arguments hold; returns the frame to
// restore in tf_close.
static int tf_open(void) {
  int saved = g_tf_frame;
  g_tf_frame = g_tf_lifts.n;
  return saved;
}

// The atom a with the formulas split out of it, each by
// (c & a[p := tt]) | (~c & a[p := ff]).
static I10Form *tf_close(I10Form *a, int saved) {
  for (int i = g_tf_lifts.n - 1; i >= g_tf_frame; i--) {
    const TfLift *l = (const TfLift *)g_tf_lifts.v[i];
    I10Form *nc = (l->c->kind == I10F_NOT) ? l->c->k[0] : i10_f1(I10F_NOT, l->c);
    I10Form *ks[2] = {tf_and(l->c, tf_sub_form(a, l->p, tf_truth(1))),
                      tf_and(nc, tf_sub_form(a, l->p, tf_truth(0)))};
    a = i10_flist(I10F_OR, ks, 2);
  }
  g_tf_lifts.n = g_tf_frame;
  g_tf_frame = saved;
  return a;
}

// f with its constant parts folded, as tff_erase.c's ta_rw folds them.
static I10Form *tf_fold(I10Form *f) {
  switch (f->kind) {
    case I10F_LIT:
      return f;
    case I10F_NOT:
      return ta_not(tf_fold(f->k[0]));
    case I10F_AND:
    case I10F_OR: {
      int conj = (f->kind == I10F_AND);
      I10Vec ks = {NULL, 0, 0};
      for (int i = 0; i < f->n; i++) {
        I10Form *k = tf_fold(f->k[i]);
        if (conj ? i10_is_false(k) : i10_is_true(k)) {
          return k;
        }
        if (!ta_const(k)) {
          i10_push(&ks, k);
        }
      }
      if (ks.n == 0) {
        return ta_truth(conj);
      }
      return (ks.n == 1) ? (I10Form *)ks.v[0] : i10_flist(f->kind, (I10Form **)ks.v, ks.n);
    }
    case I10F_EQUIV:
      return ta_iff(tf_fold(f->k[0]), tf_fold(f->k[1]));
    case I10F_CONN:
      return ta_conn(f->conn, tf_fold(f->k[0]), tf_fold(f->k[1]));
    default: {
      I10Form *b = tf_fold(f->k[0]);
      return ta_const(b) ? b : i10_fq(f->kind, f->vs, b);
    }
  }
}

// A fresh symbol of sort res over the sorts of the variables xs and then ps.
static I10Fun *tf_fresh(int kind, I10VSet xs, I10Name *const *ps, int np, const char *res) {
  static const char *const k_prefix[3] = {"bG", "iG", "lG"};
  int n = xs.n + np;
  TeSym *s = (TeSym *)i10_alloc(sizeof(TeSym));
  s->name = te_fresh(i10_fmt("%s%d", k_prefix[kind], g_tf_n[kind]++));
  s->nargs = n;
  s->args = (const char **)i10_alloc(sizeof(char *) * (size_t)(n > 0 ? n : 1));
  for (int i = 0; i < xs.n; i++) {
    s->args[i] = tf_vsort(xs.v[i]);
  }
  for (int i = 0; i < np; i++) {
    s->args[xs.n + i] = tf_vsort(ps[i]);
  }
  s->res = res;
  te_sym_put(s);
  return i10_symbol(s->name, n, tf_is_o(res));
}

static I10Term *tf_apply(I10Fun *g, I10VSet xs, I10Term **us, int nu) {
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(xs.n + nu + 1));
  for (int i = 0; i < xs.n; i++) {
    a[i] = i10_var_term(xs.v[i]);
  }
  for (int i = 0; i < nu; i++) {
    a[xs.n + i] = us[i];
  }
  return i10_app(g, a, xs.n + nu);
}

static void tf_record(const char *tag, I10Form *f, const char *src) {
  I10Input *in = (I10Input *)i10_alloc(sizeof(I10Input));
  in->tag = te_fresh(tag);
  in->role = "axiom";
  in->f = f;
  i10_push(&g_tf_out, in);
  prov_intro_note(in->tag, src);
}

// The definition of the fresh symbol g, an axiom record ! xs : body.
static void tf_define(const I10Fun *g, I10VSet xs, I10Form *body) {
  tf_record(i10_fmt("%s_def", g->name->base), (xs.n > 0) ? i10_fq(I10F_ALL, xs, body) : body,
            i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", g->name->base));
  g_tf_active = 1;
}

// A translated formula that is read twice: itself when it is a literal or
// constant, else a fresh predicate defined by it.
static I10Form *tf_name(I10Form *f) {
  const I10Form *l = (f->kind == I10F_NOT) ? f->k[0] : f;
  if (l->kind == I10F_LIT || ta_const(f)) {
    return f;
  }
  I10VSet xs = i10_free(f);
  I10Fun *g = tf_fresh(0, xs, NULL, 0, "$o");
  I10Form *gx = tf_atom(tf_apply(g, xs, NULL, 0));
  tf_define(g, xs, i10_f2(I10F_EQUIV, 0, gx, f));
  return gx;
}

static I10Term *tf_any(const I10Term *t) {
  return tf_is_o(tf_sort(t)) ? tf_bool(t) : tf_term(t);
}

static I10Term **tf_args(const I10Term *t) {
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < t->nargs; i++) {
    a[i] = tf_any(t->args[i]);
  }
  return a;
}

// h = t for a fresh variable h, the formulas in t split out: the body of a
// definition whose left side is not made yet.
static I10Form *tf_equate(I10Name *h, const I10Term *t) {
  int saved = tf_open();
  return tf_close(tf_eq(0, i10_var_term(h), tf_any(t)), saved);
}

// The free variables of f but the fresh h.
static I10VSet tf_free_but(I10Form *f, I10Name *h) {
  return i10_vs_diff(i10_free(f), i10_vs_of(&h, 1));
}

static const TfLet *tf_let_of(const I10Fun *f) {
  if (f->name->base[0] != '\x04') {
    return NULL;
  }
  int ix = *i10_sm_slot(&g_tf_let, f->name->base);
  return (const TfLet *)g_tf_lets.v[ix - 1];
}

// An application, its symbol a $let symbol's translation when it is one.
static I10Term *tf_app(const I10Term *t) {
  I10Term **a = tf_args(t);
  const TfLet *l = tf_let_of(t->fun);
  if (l != NULL && l->inline_rhs != NULL) {
    return l->inline_rhs;
  }
  return (l != NULL) ? tf_apply(l->g, l->xs, a, t->nargs) : i10_app(t->fun, a, t->nargs);
}

// One binding of a $let, defined: lG over its free variables xs and its
// parameters, each $o parameter expanded when it can be.
static TfLet *tf_let_def(const I10LetDef *d) {
  const char *name = d->sym->name->base;
  const TeSym *s = te_sym_find(name);
  int o = tf_is_o(s->res);
  int np = d->nparams;
  if (np == 0 && !o && tf_size_term(d->rhs) <= 16) {
    int saved = tf_open();
    I10Term *ir = tf_term(d->rhs);
    if (g_tf_lifts.n == saved && tf_size_term(ir) <= 16) {
      TfLet *l = (TfLet *)i10_alloc(sizeof(TfLet));
      l->inline_rhs = ir;
      return l;
    }
    g_tf_lifts.n = saved;
  }
  int *po = (int *)i10_alloc(sizeof(int) * (size_t)(np + 1));
  int no = 0;
  for (int j = 0; j < np; j++) {
    po[j] = tf_is_o(te_var_sort(d->params[j]));
    no += po[j];
  }
  if (no > 0) {
    tf_need_bool();
  }
  int expand = no > 0 && tf_expand_ok(no, tf_size_term(d->rhs));
  if (no > 0 && !expand) {
    tf_keep_vars(d->params, np);
    no = 0;
  }
  int ncase = 1 << no;
  // Each case's body: the right side as a formula, or h = the right side.
  I10Form **fs = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)ncase);
  I10Name *h = i10_name_var("H", g_i10_counter++);
  I10VSet fv = i10_vs_empty();
  long mult = g_tf_mult;
  g_tf_mult *= ncase;
  for (int m = 0; m < ncase; m++) {
    int mark = g_tf_env.n;
    if (expand) {
      tf_env_push(d->params, po, np, m);
    }
    fs[m] = o ? tf_holds(d->rhs) : tf_equate(h, d->rhs);
    fv = i10_vs_union(fv, tf_free_but(fs[m], h));
    g_tf_env.n = mark;
  }
  g_tf_mult = mult;
  I10Vec kept = {NULL, 0, 0};
  for (int j = 0; j < np; j++) {
    if (!(expand && po[j])) {
      i10_push(&kept, d->params[j]);
    }
  }
  I10VSet ps = i10_vs_of((I10Name **)kept.v, kept.n);
  I10VSet xs = i10_vs_diff(fv, i10_vs_of(d->params, np));
  I10Fun *g = tf_fresh(2, xs, d->params, np, s->res);
  I10Form **bodies = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)ncase);
  for (int m = 0; m < ncase; m++) {
    I10Term **us = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(np + 1));
    for (int j = 0, bit = 0; j < np; j++) {
      us[j] = (expand && po[j]) ? tf_truth((m >> bit++) & 1) : i10_var_term(d->params[j]);
    }
    I10Term *lhs = tf_apply(g, xs, us, np);
    bodies[m] = o ? i10_f2(I10F_EQUIV, 0, tf_atom(lhs), fs[m]) : tf_sub_form(fs[m], h, lhs);
  }
  tf_define(g, i10_vs_union(xs, ps), (ncase == 1) ? bodies[0] : i10_flist(I10F_AND, bodies, ncase));
  TfLet *l = (TfLet *)i10_alloc(sizeof(TfLet));
  l->g = g;
  l->xs = xs;
  return l;
}

// The bindings of a $let, defined and put in scope; saved gets what they
// shadow, for tf_let_leave.
static void tf_let_enter(const I10Let *let, int *saved) {
  TfLet **made = (TfLet **)i10_alloc(sizeof(TfLet *) * (size_t)(let->n + 1));
  for (int i = 0; i < let->n; i++) {
    made[i] = tf_let_def(let->defs[i]);
  }
  for (int i = 0; i < let->n; i++) {
    i10_push(&g_tf_lets, made[i]);
    int *slot = i10_sm_slot(&g_tf_let, let->defs[i]->sym->name->base);
    saved[i] = *slot;
    *slot = g_tf_lets.n;
  }
}

static void tf_let_leave(const I10Let *let, const int *saved) {
  for (int i = let->n - 1; i >= 0; i--) {
    *i10_sm_slot(&g_tf_let, let->defs[i]->sym->name->base) = saved[i];
  }
}

static void *tf_let(const I10Let *let, int mode) {
  int *saved = (int *)i10_alloc(sizeof(int) * (size_t)(let->n + 1));
  tf_let_enter(let, saved);
  void *r = (mode == TF_HOLDS) ? (void *)tf_holds(let->body)
            : (mode == TF_BOOL) ? (void *)tf_bool(let->body) : (void *)tf_term(let->body);
  tf_let_leave(let, saved);
  return r;
}

static _Noreturn void tf_tuple(void) {
  i10_fail(I10_RC_INPUT, "a tuple outside a $let binding");
}

// A term of a sort other than $o.
static I10Term *tf_term(const I10Term *t) {
  switch (t->fool) {
    case I10X_ITE: {
      I10Form *c = tf_fold(tf_form(t->args[0]->form));
      if (ta_const(c)) {
        return tf_any(t->args[i10_is_true(c) ? 1 : 2]);
      }
      I10Name *h = i10_name_var("H", g_i10_counter++);
      I10Form *a = tf_equate(h, t->args[1]);
      I10Form *b = tf_equate(h, t->args[2]);
      I10VSet xs = i10_vs_union(i10_free(c), i10_vs_union(tf_free_but(a, h), tf_free_but(b, h)));
      I10Fun *g = tf_fresh(1, xs, NULL, 0, tf_sort(t->args[1]));
      I10Term *gx = tf_apply(g, xs, NULL, 0);
      tf_define(g, xs, tf_and(tf_imp(c, tf_sub_form(a, h, gx)),
                              tf_imp(i10_f1(I10F_NOT, c), tf_sub_form(b, h, gx))));
      return gx;
    }
    case I10X_LET:
      return (I10Term *)tf_let(t->let, TF_TERM);
    case I10X_TUPLE:
      tf_tuple();
    case I10X_FORM:
      return tf_bool(t);
    default:
      break;
  }
  return (t->var != NULL) ? (I10Term *)t : tf_app(t);
}

// The truth value of a $o term that is $true, $false or an expanded
// variable, or -1.
static int tf_const_of(const I10Term *t) {
  if (t->fool == I10X_FORM) {
    return i10_is_true(t->form) ? 1 : i10_is_false(t->form) ? 0 : -1;
  }
  return (t->fool == I10X_PLAIN && t->var != NULL) ? tf_env(t->var) : -1;
}

// Is t, of sort $o, a bool term already: a variable?
static int tf_boolish(const I10Term *t) {
  return t->fool == I10X_PLAIN && t->var != NULL;
}

// A term of sort $o, as a term of sort bool: a formula is split out of the
// atom being translated when it can be.
static I10Term *tf_bool(const I10Term *t) {
  tf_need_bool();
  int v = tf_const_of(t);
  if (v >= 0) {
    return tf_truth(v);
  }
  switch (t->fool) {
    case I10X_LET:
      return (I10Term *)tf_let(t->let, TF_BOOL);
    case I10X_TUPLE:
      tf_tuple();
    default:
      break;
  }
  if (tf_boolish(t)) {
    return (I10Term *)t;
  }
  I10Form *f = tf_fold(tf_holds(t));
  if (ta_const(f)) {
    return tf_truth(i10_is_true(f));
  }
  g_tf_active = 1;
  if (g_tf_frame >= 0 && g_tf_lifts.n - g_tf_frame < TF_LIFT_MAX) {
    TfLift *l = (TfLift *)i10_alloc(sizeof(TfLift));
    l->p = i10_name_var("P", g_i10_counter++);
    l->c = tf_name(f);
    i10_push(&g_tf_lifts, l);
    return i10_var_term(l->p);
  }
  I10VSet xs = i10_free(f);
  I10Fun *g = tf_fresh(0, xs, NULL, 0, g_tf_bool);
  I10Term *gx = tf_apply(g, xs, NULL, 0);
  tf_define(g, xs, tf_cases(f, gx, tf_truth(1), tf_truth(0)));
  return gx;
}

// A $ite's condition, named by a fresh predicate unless it is a literal,
// since the formula reading holds it twice.
static I10Form *tf_cond(const I10Form *c) {
  return tf_name(tf_fold(tf_form(c)));
}

// A term of sort $o, as a formula.
static I10Form *tf_holds(const I10Term *t) {
  int v = tf_const_of(t);
  if (v >= 0) {
    return ta_truth(v);
  }
  switch (t->fool) {
    case I10X_FORM:
      return tf_form(t->form);
    case I10X_ITE: {
      g_tf_active = 1;
      I10Form *c = tf_cond(t->args[0]->form);
      if (ta_const(c)) {
        return tf_holds(t->args[i10_is_true(c) ? 1 : 2]);
      }
      I10Form *a = tf_holds(t->args[1]);
      return tf_and(tf_imp(c, a), tf_imp(i10_f1(I10F_NOT, c), tf_holds(t->args[2])));
    }
    case I10X_LET:
      return (I10Form *)tf_let(t->let, TF_HOLDS);
    case I10X_TUPLE:
      tf_tuple();
    default:
      break;
  }
  const char *s = tf_sort(t);
  if (!tf_is_o(s)) {
    if (t->var != NULL) {
      i10_fail(I10_RC_INPUT, "variable %s of sort %s is used as a formula", t->var->base, s);
    }
    const char *name = t->fun->name->base;
    if (name[0] == '\x01') {
      i10_fail(I10_RC_INPUT, "the number %s is used as a formula", name + 1);
    }
    if (name[0] == '\x03') {
      i10_fail(I10_RC_INPUT, "%s is used as a formula", name + 1);
    }
    i10_fail(I10_RC_INPUT, "%s of sort %s is used as a formula", name, s);
  }
  if (tf_boolish(t)) {
    return tf_is_tt(tf_bool(t));
  }
  int saved = tf_open();
  return tf_close(tf_atom(tf_app(t)), saved);
}

// An equation of $o terms: s = $true is s, s = $false is ~s, an equation of
// variables stays one, any other is an equivalence.
static I10Form *tf_o_equation(int neg, const I10Term *l, const I10Term *r) {
  g_tf_active = 1;
  int cl = tf_const_of(l);
  int cr = tf_const_of(r);
  I10Form *g;
  if (cr >= 0 || cl >= 0) {
    g = tf_holds((cr >= 0) ? l : r);
    if ((cr >= 0 ? cr : cl) == 0) {
      g = i10_f1(I10F_NOT, g);
    }
  } else if (tf_boolish(l) && tf_boolish(r)) {
    return tf_eq(neg, tf_bool(l), tf_bool(r));
  } else {
    I10Form *a = tf_holds(l);
    g = i10_f2(I10F_EQUIV, 0, a, tf_holds(r));
  }
  return neg ? i10_f1(I10F_NOT, g) : g;
}

// A quantifier, its $o variables expanded over $true and $false when the
// copies fit.
static I10Form *tf_quant(const I10Form *f) {
  int n = f->vs.n;
  int *o = (int *)i10_alloc(sizeof(int) * (size_t)(n + 1));
  int no = 0;
  for (int i = 0; i < n; i++) {
    o[i] = tf_is_o(te_var_sort(f->vs.v[i]));
    no += o[i];
  }
  if (no == 0 || !tf_expand_ok(no, tf_size_form(f->k[0]))) {
    tf_keep_vars(f->vs.v, n);
    I10Form *b = tf_form(f->k[0]);
    return (b == f->k[0]) ? (I10Form *)f : i10_fq(f->kind, f->vs, b);
  }
  g_tf_active = 1;
  int ncase = 1 << no;
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)ncase);
  long mult = g_tf_mult;
  g_tf_mult *= ncase;
  for (int m = 0; m < ncase; m++) {
    int mark = g_tf_env.n;
    tf_env_push(f->vs.v, o, n, m);
    ks[m] = tf_form(f->k[0]);
    g_tf_env.n = mark;
  }
  g_tf_mult = mult;
  I10Form *body = i10_flist((f->kind == I10F_ALL) ? I10F_AND : I10F_OR, ks, ncase);
  I10Vec rest = {NULL, 0, 0};
  for (int i = 0; i < n; i++) {
    if (!o[i]) {
      i10_push(&rest, f->vs.v[i]);
    }
  }
  return (rest.n > 0) ? i10_fq(f->kind, i10_vs_of((I10Name **)rest.v, rest.n), body) : body;
}

// Whether tf_any(t) is t as it is: no FOOL construct, $o argument or
// variable, or $let symbol in it.
static int tf_plain(const I10Term *t) {
  if (t->fool != I10X_PLAIN || tf_is_o(tf_sort(t))) {
    return 0;
  }
  if (t->var != NULL) {
    return 1;
  }
  if (tf_let_of(t->fun) != NULL) {
    return 0;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (!tf_plain(t->args[i])) {
      return 0;
    }
  }
  return 1;
}

// Whether tf_holds(p) is the atom p as it is.
static int tf_plain_atom(const I10Term *p) {
  if (p->fool != I10X_PLAIN || p->var != NULL || !tf_is_o(tf_sort(p)) || tf_let_of(p->fun) != NULL) {
    return 0;
  }
  for (int i = 0; i < p->nargs; i++) {
    if (!tf_plain(p->args[i])) {
      return 0;
    }
  }
  return 1;
}

// f translated, sharing the subformulas the translation leaves as they are.
static I10Form *tf_form(const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      if (!a->eq) {
        if (tf_plain_atom(a->l)) {
          return f->lit->neg ? i10_f1(I10F_NOT, i10_flit(i10_lit(0, (I10Atom *)a))) : (I10Form *)f;
        }
        I10Form *g = tf_holds(a->l);
        return f->lit->neg ? i10_f1(I10F_NOT, g) : g;
      }
      if (tf_is_o(tf_sort(a->l))) {
        return tf_o_equation(f->lit->neg, a->l, a->r);
      }
      if (tf_plain(a->l) && tf_plain(a->r)) {
        return (I10Form *)f;
      }
      int saved = tf_open();
      I10Term *l = tf_any(a->l);
      return tf_close(tf_eq(f->lit->neg, l, tf_any(a->r)), saved);
    }
    case I10F_ALL:
    case I10F_EX:
      return tf_quant(f);
    default: {
      I10Form **ks = NULL;
      for (int i = 0; i < f->n; i++) {
        I10Form *k = tf_form(f->k[i]);
        if (k != f->k[i] && ks == NULL) {
          ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
          memcpy(ks, f->k, sizeof(I10Form *) * (size_t)i);
        }
        if (ks != NULL) {
          ks[i] = k;
        }
      }
      if (ks == NULL) {
        return (I10Form *)f;
      }
      I10Form *g = i10_flist(f->kind, ks, f->n);
      g->conn = f->conn;
      return g;
    }
  }
}

// --- distinct variables of one record get distinct names --------------------

static void tf_uniq_name(I10Name *v, I10StrMap *seen, I10Vec *owner, I10StrSet *all) {
  if (seen == NULL) {
    i10_ss_add(all, v->base);
    return;
  }
  int *slot = i10_sm_slot(seen, v->base);
  if (*slot != 0 && owner->v[*slot - 1] == v) {
    return;
  }
  if (*slot != 0) {
    const char *n = v->base;
    for (int k = 1; i10_ss_has(all, n); k++) {
      n = i10_fmt("%s_%d", v->base, k);
    }
    i10_ss_add(all, n);
    v->base = n;
    slot = i10_sm_slot(seen, n);
  }
  i10_push(owner, v);
  *slot = owner->n;
}

static void tf_uniq_term(const I10Term *t, I10StrMap *seen, I10Vec *owner, I10StrSet *all) {
  if (t->var != NULL) {
    tf_uniq_name(t->var, seen, owner, all);
    return;
  }
  for (int i = 0; i < t->nargs; i++) {
    tf_uniq_term(t->args[i], seen, owner, all);
  }
}

// With seen NULL, collects every variable name into all; else renames the
// variables of the record f apart, against all: a $let body can bring a
// definition's variable under a binder of the same name.
static void tf_uniq_form(const I10Form *f, I10StrMap *seen, I10Vec *owner, I10StrSet *all) {
  if (f->kind == I10F_LIT) {
    tf_uniq_term(f->lit->a->l, seen, owner, all);
    if (f->lit->a->eq) {
      tf_uniq_term(f->lit->a->r, seen, owner, all);
    }
    return;
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    for (int i = 0; i < f->vs.n; i++) {
      tf_uniq_name(f->vs.v[i], seen, owner, all);
    }
  }
  for (int i = 0; i < f->n; i++) {
    tf_uniq_form(f->k[i], seen, owner, all);
  }
}

static void tf_unique_names(const I10Vec *records) {
  I10StrSet all = {0};
  for (int i = 0; i < records->n; i++) {
    tf_uniq_form(((const I10Input *)records->v[i])->f, NULL, NULL, &all);
  }
  for (int i = 0; i < records->n; i++) {
    I10StrMap seen = {0};
    I10Vec owner = {0};
    tf_uniq_form(((const I10Input *)records->v[i])->f, &seen, &owner, &all);
  }
}

// --- entry -------------------------------------------------------------------

static void tf_run(int *record_end) {
  g_tf_bool = NULL;
  g_tf_tt = NULL;
  g_tf_ff = NULL;
  g_tf_active = 0;
  g_tf_boolvar = 0;
  g_tf_mult = 1;
  g_tf_frame = -1;
  memset(&g_tf_lifts, 0, sizeof g_tf_lifts);
  memset(&g_tf_let, 0, sizeof g_tf_let);
  memset(&g_tf_lets, 0, sizeof g_tf_lets);
  memset(&g_tf_out, 0, sizeof g_tf_out);
  memset(&g_tf_ovars, 0, sizeof g_tf_ovars);
  memset(&g_tf_env, 0, sizeof g_tf_env);
  memset(g_tf_n, 0, sizeof g_tf_n);
  // Fresh names avoid the undeclared symbols too.
  for (int i = 0; i < g_i10_funs.cap; i++) {
    if (g_i10_funs.slot[i] != NULL) {
      i10_ss_add(&g_te_names, g_i10_funs.slot[i]->name->base);
    }
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    i10_ss_add(&g_te_names, ((const I10Input *)g_i10_inputs.v[i])->tag);
  }
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *s = (const TeSym *)g_te_syms.v[i];
    for (int j = 0; j < s->nargs; j++) {
      if (tf_is_o(s->args[j])) {
        tf_need_bool();
      }
    }
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    I10Input *out = (I10Input *)i10_alloc(sizeof(I10Input));
    *out = *in;
    out->f = tf_form(in->f);
    i10_push(&g_tf_out, out);
    if (record_end != NULL) {
      record_end[i] = g_tf_out.n;
    }
  }
  if (g_tf_bool != NULL) {
    for (int i = 0; i < g_tf_ovars.n; i++) {
      ((I10Name *)g_tf_ovars.v[i])->sort = g_tf_bool;
    }
    for (int i = 0; i < g_te_syms.n; i++) {
      TeSym *s = (TeSym *)g_te_syms.v[i];
      for (int j = 0; j < s->nargs; j++) {
        if (tf_is_o(s->args[j])) {
          s->args[j] = g_tf_bool;
        }
      }
    }
    tf_record("bool_distinct", tf_eq(1, tf_truth(1), tf_truth(0)), "introduced(theory_axiom, [])");
    if (g_tf_boolvar) {
      I10Name *x = i10_name_var("X", g_i10_counter++);
      x->sort = g_tf_bool;
      I10Form *ks[2] = {tf_eq(0, i10_var_term(x), tf_truth(1)),
                        tf_eq(0, i10_var_term(x), tf_truth(0))};
      tf_record("bool_exhaustive", i10_fq(I10F_ALL, i10_vs_of(&x, 1), i10_flist(I10F_OR, ks, 2)),
                "introduced(theory_axiom, [])");
    }
  }
  g_i10_inputs = g_tf_out;
  if (g_tf_active) {
    tf_unique_names(&g_i10_inputs);
  }
}
