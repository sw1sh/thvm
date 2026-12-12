// ===================================================================
// Polymorphic typed input (TPTP TF1): types as terms, then tags
// ===================================================================
//
// A TF1 problem (ifeq10.c sets g_i10_tf1 when it reads a type constructor
// with arguments, a type variable or a !> type) is translated here, right
// after parsing, to a problem over the single sort $i, which the rest of
// tff_erase.c prints as FOF unchanged.  The translation is the polymorphic
// tag encoding of Blanchette, Boehme, Popescu and Smallbone ("Encoding
// Monomorphic and Polymorphic Types", LMCS 2016), with complete type
// arguments and the monotonicity calculus of tff_erase.c:
//   * a type becomes a term: a type constructor a function symbol, $i the
//     constant ty_i, a type variable a variable; a polymorphic symbol keeps
//     its type arguments as leading arguments, as TF1 writes them;
//   * a variable that is a whole side of a positive equation after
//     clausification (te_naked, as for TF0) becomes tag(T, X), T its type
//     as a term, tag one fresh binary function;
//   * every function f the formulas apply whose result type T unifies with
//     the type of a tagged variable gets the axiom tag(T, f(As, Xs)) =
//     f(As, Xs), and a tagged type that is an instance of no such T the
//     axiom ! [As] : ? [X] : tag(T, X) = X;
//   * a binder that can be existential, over a type that unifies with the
//     type of a tagged variable, is restricted to the fixed points of tag.
// A model of the problem gives one of the translation: read tag as the
// identity, grow every type to one infinite cardinality (each is now
// monotonic), and take a universe of that cardinality with a map onto the
// types that commutes with the type constructors.  So a refutation of the
// translation refutes the problem.  The converse fails: a model of the
// translation may witness a type quantifier by an element that is no type,
// so no model is ever claimed (g_cli_tf1). TX1 lowers FOOL before this
// encoding and guards every term binder to preserve the two-element
// Boolean domain and the arithmetic domains.

typedef struct T1Ctor {
  const char *name;
  int arity;
  I10Fun *fun;    // the constructor as a function, renamed at the end
} T1Ctor;

typedef struct T1Local T1Local;

typedef struct T1Sym {
  const char *name;
  I10Name **tv;
  int ntv;
  int nargs;
  I10Term **args;
  I10Term *res;   // NULL for a predicate
  I10Fun *fun;
  T1Local *local;
} T1Sym;

// A binding of the unifier: the variable v of side vs is t of side ts.
typedef struct T1Bind {
  const I10Name *v;
  int vs;
  const I10Term *t;
  int ts;
} T1Bind;

static I10StrMap g_t1_ctor;       // type constructor -> 1 + index into g_t1_ctors
static I10Vec    g_t1_ctors;      // T1Ctor *
static I10StrMap g_t1_sym;        // symbol -> 1 + index into g_t1_syms
static I10Vec    g_t1_syms;       // T1Sym *
static I10StrSet g_t1_names;      // symbol and record names, which new names avoid
static I10Vec    g_t1_funs;       // T1Sym * of the functions applied, as first met
static I10StrSet g_t1_funs_set;
static I10Vec    g_t1_naked;      // types of tagged variables, one per variant
static int       g_t1_naked_var;  // one of them is a type variable
static I10Fun   *g_t1_tag;
static T1Bind   *g_t1_ub;         // the unifier's bindings
static int       g_t1_ubn;
static int       g_t1_ubcap;
static int       g_t1_extended;
static I10Term  *g_t1_bool;
static I10Term  *g_t1_arith[TA_NSORTS];
static I10Term  *g_t1_true;
static I10Term  *g_t1_false;
static I10Vec    g_t1_defs;

static int t1_tvar(const I10Name *v) {
  return v->sort != NULL && strcmp(v->sort, "$tType") == 0;
}

static const char *t1_fresh(const char *base) {
  const char *n = base;
  while (i10_ss_has(&g_t1_names, n)) {
    n = i10_fmt("%s_", n);
  }
  i10_ss_add(&g_t1_names, n);
  i10_ss_add(&g_te_names, n);
  return n;
}

// --- types --------------------------------------------------------------

static T1Ctor *t1_ctor_find(const char *name) {
  int *slot = i10_sm_slot(&g_t1_ctor, name);
  return (*slot != 0) ? (T1Ctor *)g_t1_ctors.v[*slot - 1] : NULL;
}

static void t1_ctor_put(const char *name, int arity) {
  T1Ctor *c = t1_ctor_find(name);
  if (c != NULL) {
    if (c->arity != arity) {
      i10_fail(I10_RC_INPUT, "%s is declared with two types", name);
    }
    return;
  }
  c = (T1Ctor *)i10_alloc(sizeof(T1Ctor));
  c->name = name;
  c->arity = arity;
  c->fun = i10_fun_new(i10_name_fixed(name), arity, 0, &g_i10_ty_i);
  i10_push(&g_t1_ctors, c);
  *i10_sm_slot(&g_t1_ctor, name) = g_t1_ctors.n;
}

static I10Term *t1_bool_type(void) {
  if (g_t1_bool == NULL) {
    t1_ctor_put("$o", 0);
    g_t1_bool = i10_app(t1_ctor_find("$o")->fun, NULL, 0);
  }
  g_t1_extended = 1;
  return g_t1_bool;
}

static I10Term *t1_arith_type(int s) {
  if (g_t1_arith[s] == NULL) {
    t1_ctor_put(k_ta_sort[s], 0);
    g_t1_arith[s] = i10_app(t1_ctor_find(k_ta_sort[s])->fun, NULL, 0);
  }
  g_t1_extended = 1;
  g_cli_tfa = 1;
  return g_t1_arith[s];
}

static const char *t1_text(const I10Term *t) {
  if (t == NULL) {
    return "$o";
  }
  if (t->var != NULL) {
    return t->var->base;
  }
  const char *s = t->fun->name->base;
  for (int i = 0; i < t->nargs; i++) {
    s = i10_fmt("%s%c%s", s, (i == 0) ? '(' : ',', t1_text(t->args[i]));
  }
  return (t->nargs > 0) ? i10_fmt("%s)", s) : s;
}

static int t1_same(const I10Term *a, const I10Term *b) {
  if (a->var != NULL || b->var != NULL) {
    return a->var == b->var;
  }
  if (a->fun != b->fun) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!t1_same(a->args[i], b->args[i])) {
      return 0;
    }
  }
  return 1;
}

// t with each type variable tv[i] replaced by to[i].
static I10Term *t1_subst(I10Term *t, I10Name *const *tv, I10Term *const *to, int n) {
  if (t->var != NULL) {
    for (int i = 0; i < n; i++) {
      if (tv[i] == t->var) {
        return to[i];
      }
    }
    return t;
  }
  if (t->nargs == 0) {
    return t;
  }
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)t->nargs);
  for (int i = 0; i < t->nargs; i++) {
    a[i] = t1_subst(t->args[i], tv, to, n);
  }
  return i10_app(t->fun, a, t->nargs);
}

// A type as the parser read it (ifeq10.c's i10_tycon), its constructors
// checked and shared; what names the declaration or variable it types.
static I10Term *t1_type(const I10Term *t, const char *what) {
  if (t->var != NULL) {
    return (I10Term *)t;
  }
  const char *name = t->fun->name->base;
  if (t->nargs == 0 && strcmp(name, "$o") == 0) {
    return t1_bool_type();
  }
  int s = ta_sort_ix(name);
  if (t->nargs == 0 && s >= 0) {
    return t1_arith_type(s);
  }
  T1Ctor *c = t1_ctor_find(name);
  if (c == NULL) {
    i10_fail(I10_RC_INPUT, "%s: undeclared type %s", what, name);
  }
  if (c->arity != t->nargs) {
    i10_fail(I10_RC_INPUT, "%s: type %s takes %d arguments, not %d", what, name, c->arity,
             t->nargs);
  }
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < t->nargs; i++) {
    a[i] = t1_type(t->args[i], what);
  }
  return i10_app(c->fun, a, t->nargs);
}

// Type argument i of the application of sym, which the parser read as a
// term, as a type.
static I10Term *t1_type_arg(const I10Term *t, const char *sym, int i) {
  if (t->fool != I10X_PLAIN) {
    i10_fail(I10_RC_INPUT, "type argument %d of %s is not a type", i, sym);
  }
  if (t->var != NULL) {
    if (!t1_tvar(t->var)) {
      i10_fail(I10_RC_INPUT, "type argument %d of %s: %s is not a type", i, sym, t->var->base);
    }
    return (I10Term *)t;
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x03') {
    name++;
  }
  if (t->nargs == 0 && strcmp(name, "$o") == 0) {
    return t1_bool_type();
  }
  int s = ta_sort_ix(name);
  if (t->nargs == 0 && s >= 0) {
    return t1_arith_type(s);
  }
  T1Ctor *c = (name[0] != '\x01') ? t1_ctor_find(name) : NULL;
  if (c == NULL) {
    const char *what = i10_fmt("type argument %d of %s", i, sym);
    i10_fail(I10_RC_INPUT, "%s: %s is not a type", what, (name[0] == '\x01') ? name + 1 : name);
  }
  if (c->arity != t->nargs) {
    i10_fail(I10_RC_INPUT, "type argument %d of %s: type %s takes %d arguments, not %d", i, sym,
             name, c->arity, t->nargs);
  }
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int j = 0; j < t->nargs; j++) {
    a[j] = t1_type_arg(t->args[j], sym, i);
  }
  return i10_app(c->fun, a, t->nargs);
}

// --- symbols ------------------------------------------------------------

static T1Sym *t1_sym_find(const char *name) {
  int *slot = i10_sm_slot(&g_t1_sym, name);
  return (*slot != 0) ? (T1Sym *)g_t1_syms.v[*slot - 1] : NULL;
}

static void t1_sym_put(T1Sym *s) {
  i10_push(&g_t1_syms, s);
  *i10_sm_slot(&g_t1_sym, s->name) = g_t1_syms.n;
  i10_ss_add(&g_t1_names, s->name);
}

static void t1_note_fun(T1Sym *s) {
  if (!i10_ss_has(&g_t1_funs_set, s->name)) {
    i10_ss_add(&g_t1_funs_set, s->name);
    i10_push(&g_t1_funs, s);
  }
}

// Do a and b declare one type, their type variables matched by position?
static int t1_sym_same(const T1Sym *a, const T1Sym *b) {
  if (a->ntv != b->ntv || a->nargs != b->nargs || (a->res == NULL) != (b->res == NULL)) {
    return 0;
  }
  I10Term **to = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(a->ntv + 1));
  for (int i = 0; i < a->ntv; i++) {
    to[i] = i10_var_term(a->tv[i]);
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!t1_same(a->args[i], t1_subst(b->args[i], b->tv, to, b->ntv))) {
      return 0;
    }
  }
  return a->res == NULL || t1_same(a->res, t1_subst(b->res, b->tv, to, b->ntv));
}

static void t1_declare(void) {
  t1_ctor_put("$i", 0);
  for (int i = 0; i < g_i10_decls.n; i++) {
    const I10Decl *d = (const I10Decl *)g_i10_decls.v[i];
    i10_ss_add(&g_t1_names, d->tag);
    if (d->is_sort) {
      t1_ctor_put(d->name, d->tarity);
    }
  }
  for (int i = 0; i < g_i10_decls.n; i++) {
    const I10Decl *d = (const I10Decl *)g_i10_decls.v[i];
    if (d->is_sort) {
      continue;
    }
    T1Sym *s = (T1Sym *)i10_alloc(sizeof(T1Sym));
    s->name = d->name;
    s->tv = d->tv;
    s->ntv = d->ntv;
    s->nargs = d->nargs;
    s->args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(d->nargs + 1));
    for (int j = 0; j < d->nargs; j++) {
      s->args[j] = t1_type(d->targs[j], d->name);
    }
    s->res = (strcmp(d->res, "$o") == 0) ? NULL : t1_type(d->tres, d->name);
    const T1Sym *old = t1_sym_find(d->name);
    if (old == NULL) {
      t1_sym_put(s);
    } else if (!t1_sym_same(old, s)) {
      i10_fail(I10_RC_INPUT, "%s is declared with two types", d->name);
    }
  }
}

// The symbol of f, an undeclared one with TPTP's type $i^n > $i (or $o).
static T1Sym *t1_sym_of(const I10Fun *f) {
  T1Sym *s = t1_sym_find(f->name->base);
  if (s != NULL) {
    return s;
  }
  I10Term *i = i10_app(t1_ctor_find("$i")->fun, NULL, 0);
  s = (T1Sym *)i10_alloc(sizeof(T1Sym));
  s->name = f->name->base;
  s->nargs = f->arity;
  s->args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(f->arity + 1));
  for (int j = 0; j < f->arity; j++) {
    s->args[j] = i;
  }
  s->res = f->pred ? NULL : i;
  t1_sym_put(s);
  return s;
}

// --- the type check, with the type arguments read as types ---------------

static I10Term *t1_term(const I10Term *t, I10Term **ty);
static I10Form *t1_form(const I10Form *f);
static I10Term *t1_local_app(const T1Sym *s, I10Term **args);

typedef struct {
  I10Term **args;
  int op;
  int sort;
  int ground;
} T1Arithmetic;

static T1Arithmetic t1_arithmetic(const I10Term *t) {
  T1Arithmetic a = {.op = ta_check_op(t)};
  a.args = i10_alloc((size_t)t->nargs * sizeof(I10Term *));
  I10Term *domain;
  a.args[0] = t1_term(t->args[0], &domain);
  a.ground = ta_num_of(a.args[0]) != NULL;
  for (int i = 1; i < t->nargs; i++) {
    I10Term *type;
    a.args[i] = t1_term(t->args[i], &type);
    if (!t1_same(domain, type)) {
      i10_fail(I10_RC_INPUT, "%s on sorts %s and %s", k_ta_op[a.op].tptp, t1_text(domain), t1_text(type));
    }
    a.ground &= ta_num_of(a.args[i]) != NULL;
  }
  a.sort = ta_check_domain(a.op, t1_text(domain));
  return a;
}

static I10Form *t1_arithmetic_predicate(const I10Term *t) {
  T1Arithmetic a = t1_arithmetic(t);
  return ta_apply_predicate(a.op, a.sort, a.args, t->nargs, a.ground);
}

static I10Term *t1_app(const I10Term *t, I10Term **ty) {
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    TaNum num = ta_read_num(name + 1);
    *ty = t1_arith_type(num.s);
    return ta_num_term(&num);
  }
  if (name[0] == '\x03') {
    T1Arithmetic a = t1_arithmetic(t);
    if (k_ta_op[a.op].pred) {
      i10_fail(I10_RC_INPUT, "%s is used as a term", name + 1);
    }
    *ty = t1_arith_type(ta_op_res(a.op, a.sort));
    return ta_apply_function(a.op, a.sort, a.args, t->nargs, a.ground);
  }
  T1Sym *s = t1_sym_of(t->fun);
  if (t->nargs != s->ntv + s->nargs) {
    i10_fail(I10_RC_INPUT, "%s takes %d type and %d term arguments, not %d", name, s->ntv,
             s->nargs, t->nargs);
  }
  if ((s->res == NULL) != (t->fun->pred != 0)) {
    i10_fail(I10_RC_INPUT, (s->res == NULL) ? "predicate %s is used as a term"
                                            : "%s is used as a formula", name);
  }
  I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
  for (int i = 0; i < s->ntv; i++) {
    a[i] = t1_type_arg(t->args[i], name, i + 1);
  }
  for (int j = 0; j < s->nargs; j++) {
    I10Term *aty;
    a[s->ntv + j] = t1_term(t->args[s->ntv + j], &aty);
    I10Term *want = t1_subst(s->args[j], s->tv, a, s->ntv);
    if (!t1_same(aty, want)) {
      i10_fail(I10_RC_INPUT, "argument %d of %s has type %s, not %s", s->ntv + j + 1, name,
               t1_text(aty), t1_text(want));
    }
  }
  *ty = s->res == NULL ? NULL : t1_subst(s->res, s->tv, a, s->ntv);
  if (name[0] == '\x04') {
    if (s->local == NULL) {
      i10_fail(I10_RC_INPUT, "unbound local symbol in TX1");
    }
    if (*ty == NULL) {
      *ty = t1_bool_type();
    }
    return t1_local_app(s, a);
  }
  if (s->res != NULL) {
    s->fun = t->fun;
    t1_note_fun(s);
  }
  return i10_app(t->fun, a, t->nargs);
}

// A bound variable's type, as a term of the translation, in v->ty.
static void t1_bind(I10Name *v) {
  if (t1_tvar(v)) {
    return;
  }
  const char *what = i10_fmt("variable %s", v->base);
  if (v->ty != NULL) {
    v->ty = t1_type(v->ty, what);
    return;
  }
  const char *s = te_var_sort(v);
  v->ty = t1_type(i10_tycon(s, NULL, 0), what);
}

#include "tff_tx1.c"

static I10Form *t1_form(const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      I10Term *lt, *rt;
      if (!a->eq) {
        I10Form *body = t1_holds(a->l);
        if (!f->lit->neg) {
          return body;
        }
        return body->kind == I10F_LIT ? i10_flit(i10_lit(!body->lit->neg, body->lit->a))
                                      : i10_f1(I10F_NOT, body);
      }
      I10Term *l = t1_term(a->l, &lt);
      I10Term *r = t1_term(a->r, &rt);
      if (!t1_same(lt, rt)) {
        i10_fail(I10_RC_INPUT, "an equation between types %s and %s", t1_text(lt), t1_text(rt));
      }
      return ta_lit(l, f->lit->neg, r);
    }
    case I10F_ALL:
    case I10F_EX:
      for (int i = 0; i < f->vs.n; i++) {
        t1_bind(f->vs.v[i]);
      }
      break;
    default:
      break;
  }
  I10Form **ks = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1));
  for (int i = 0; i < f->n; i++) {
    ks[i] = t1_form(f->k[i]);
  }
  I10Form *g = i10_flist(f->kind, ks, f->n);
  g->conn = f->conn;
  g->vs = f->vs;
  return g;
}

// --- unification of types, their variables apart by side ------------------

static void t1_ub_push(const I10Name *v, int vs, const I10Term *t, int ts) {
  if (g_t1_ubn == g_t1_ubcap) {
    g_t1_ubcap = (g_t1_ubcap == 0) ? 64 : 2 * g_t1_ubcap;
    T1Bind *nb = i10_alloc(sizeof(T1Bind) * (size_t)g_t1_ubcap);
    if (g_t1_ubn > 0) {
      memcpy(nb, g_t1_ub, sizeof(T1Bind) * (size_t)g_t1_ubn);
    }
    g_t1_ub = nb;
  }
  T1Bind *b = &g_t1_ub[g_t1_ubn++];
  b->v = v;
  b->vs = vs;
  b->t = t;
  b->ts = ts;
}

static const T1Bind *t1_ub_find(const I10Name *v, int vs) {
  for (int i = 0; i < g_t1_ubn; i++) {
    if (g_t1_ub[i].v == v && g_t1_ub[i].vs == vs) {
      return &g_t1_ub[i];
    }
  }
  return NULL;
}

static const I10Term *t1_deref(const I10Term *t, int *side) {
  while (t->var != NULL) {
    const T1Bind *b = t1_ub_find(t->var, *side);
    if (b == NULL) {
      break;
    }
    t = b->t;
    *side = b->ts;
  }
  return t;
}

static int t1_occurs(const I10Name *v, int vs, const I10Term *t, int ts) {
  t = t1_deref(t, &ts);
  if (t->var != NULL) {
    return t->var == v && ts == vs;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (t1_occurs(v, vs, t->args[i], ts)) {
      return 1;
    }
  }
  return 0;
}

static int t1_unify(const I10Term *a, int as, const I10Term *b, int bs) {
  a = t1_deref(a, &as);
  b = t1_deref(b, &bs);
  if (a->var != NULL && b->var == a->var && as == bs) {
    return 1;
  }
  if (a->var != NULL || b->var != NULL) {
    int x = (a->var != NULL);
    const I10Name *v = x ? a->var : b->var;
    int vs = x ? as : bs;
    if (t1_occurs(v, vs, x ? b : a, x ? bs : as)) {
      return 0;
    }
    t1_ub_push(v, vs, x ? b : a, x ? bs : as);
    return 1;
  }
  if (a->fun != b->fun) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!t1_unify(a->args[i], as, b->args[i], bs)) {
      return 0;
    }
  }
  return 1;
}

// Is t an instance of p, the variables of t held fixed?
static int t1_match(const I10Term *p, const I10Term *t) {
  if (p->var != NULL) {
    const T1Bind *b = t1_ub_find(p->var, 1);
    if (b != NULL) {
      return t1_same(b->t, t);
    }
    t1_ub_push(p->var, 1, t, 0);
    return 1;
  }
  if (t->var != NULL || p->fun != t->fun) {
    return 0;
  }
  for (int i = 0; i < p->nargs; i++) {
    if (!t1_match(p->args[i], t->args[i])) {
      return 0;
    }
  }
  return 1;
}

static int t1_instance(const I10Term *p, const I10Term *t) {
  g_t1_ubn = 0;
  return t1_match(p, t);
}

// Does type t unify with the type of a tagged variable?
static int t1_tagged_type(const I10Term *t) {
  if (g_t1_extended || (g_t1_naked_var && g_t1_naked.n > 0)) {
    return 1;
  }
  for (int i = 0; i < g_t1_naked.n; i++) {
    g_t1_ubn = 0;
    if (t1_unify(t, 0, (const I10Term *)g_t1_naked.v[i], 1)) {
      return 1;
    }
  }
  return 0;
}

static void t1_note_naked(I10Term *t) {
  for (int i = 0; i < g_t1_naked.n; i++) {
    const I10Term *u = (const I10Term *)g_t1_naked.v[i];
    if (t1_instance(u, t) && t1_instance(t, u)) {
      return;
    }
  }
  i10_push(&g_t1_naked, t);
  if (t->var != NULL) {
    g_t1_naked_var = 1;
  }
}

// --- tags and guards: the analysis (out 0), then the translation ---------

static I10Term *t1_tagged(I10Term *ty, I10Term *x) {
  I10Term *k[2] = {ty, x};
  return i10_app(g_t1_tag, k, 2);
}

static I10Form *t1_fixed(I10Name *v) {
  I10Term *x = i10_var_term(v);
  return i10_flit(i10_lit(0, i10_atom(1, t1_tagged(v->ty, x), x)));
}

// The side t of an equation of sign ep: tag(T, X) when t is a naked
// variable X of type T.
static I10Term *t1_side(TeWalk *w, I10Term *t, int ep, int out) {
  if (g_t1_extended || t->var == NULL || !te_naked(w, t->var, ep)) {
    return t;
  }
  if (!out) {
    t1_note_naked(t->var->ty);
    return t;
  }
  return t1_tagged(t->var->ty, t);
}

static I10Form *t1_walk(TeWalk *w, I10Form *f, int out);

static I10Form *t1_sub(TeWalk *w, I10Form *f, int neg, int both, int out) {
  w->neg += neg;
  w->both += both;
  I10Form *g = t1_walk(w, f, out);
  w->neg -= neg;
  w->both -= both;
  return g;
}

// A binder: as te_quant reads it, and with its guards in the translation.
static I10Form *t1_quant(TeWalk *w, I10Form *f, int out) {
  int ex = (f->kind == I10F_EX);
  int bp = te_pol(w->neg, w->both);
  int guard = g_t1_extended || (ex ? (bp >= 0) : (bp <= 0));
  int mark = w->bind.n;
  for (int i = 0; i < f->vs.n; i++) {
    TeBind *b = (TeBind *)i10_alloc(sizeof(TeBind));
    b->v = f->vs.v[i];
    b->ex = ex;
    b->neg = w->neg;
    b->both = w->both;
    i10_push(&w->bind, b);
  }
  I10Form *body = t1_walk(w, f->k[0], out);
  w->bind.n = mark;
  if (!out) {
    return f;
  }
  I10Vec gs = {NULL, 0, 0};
  for (int i = 0; i < f->vs.n && guard; i++) {
    I10Name *v = f->vs.v[i];
    if (!t1_tvar(v) && t1_tagged_type(v->ty)) {
      i10_push(&gs, t1_fixed(v));
    }
  }
  if (gs.n > 0 && ex) {
    i10_push(&gs, body);
    body = i10_flist(I10F_AND, (I10Form **)gs.v, gs.n);
  } else if (gs.n > 0) {
    I10Form *g = (gs.n == 1) ? (I10Form *)gs.v[0] : i10_flist(I10F_AND, (I10Form **)gs.v, gs.n);
    body = i10_f2(I10F_CONN, I10C_IMPLIES, g, body);
  }
  return i10_fq(f->kind, f->vs, body);
}

// The polarity bookkeeping of te_walk; the analysis returns f itself.
static I10Form *t1_walk(TeWalk *w, I10Form *f, int out) {
  if (f->kind == I10F_LIT) {
    const I10Atom *at = f->lit->a;
    if (!at->eq) {
      return f;
    }
    int ep = f->lit->neg ? -1 : 1;
    I10Term *l = t1_side(w, at->l, ep, out);
    I10Term *r = t1_side(w, at->r, ep, out);
    return out ? i10_flit(i10_lit(f->lit->neg, i10_atom(1, l, r))) : f;
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    return t1_quant(w, f, out);
  }
  // The antecedent of => is negative, so are both sides of ~| and ~&; <=>
  // and <~> put both sides under both polarities.
  int c = f->conn;
  int conn = (f->kind == I10F_CONN);
  int both = (f->kind == I10F_EQUIV || (conn && c == I10C_XOR));
  I10Form **ks = out ? (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(f->n + 1)) : NULL;
  for (int i = 0; i < f->n; i++) {
    int neg = (f->kind == I10F_NOT) ||
              (conn && (c == I10C_NOR || c == I10C_NAND ||
                        (i == 0 && c == I10C_IMPLIES) || (i == 1 && c == I10C_FOLLOWS)));
    I10Form *k = t1_sub(w, f->k[i], neg, both, out);
    if (out) {
      ks[i] = k;
    }
  }
  if (!out) {
    return f;
  }
  I10Form *g = i10_flist(f->kind, ks, f->n);
  g->conn = c;
  return g;
}

// --- the tag axioms -------------------------------------------------------

static void t1_record(I10Vec *out, int *k, I10Form *f) {
  const char *tag = g_t1_tag->name->base;
  I10Input *in = (I10Input *)i10_alloc(sizeof(I10Input));
  in->tag = t1_fresh(i10_fmt("%s_%d", tag, ++*k));
  in->role = "axiom";
  in->f = f;
  i10_push(out, in);
  prov_intro_note(in->tag, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", tag));
}

static void t1_type_vars(const I10Term *t, I10Vec *acc) {
  if (t->var != NULL) {
    for (int i = 0; i < acc->n; i++) {
      if (acc->v[i] == t->var) {
        return;
      }
    }
    i10_push(acc, t->var);
    return;
  }
  for (int i = 0; i < t->nargs; i++) {
    t1_type_vars(t->args[i], acc);
  }
}

// tag(T, f(Ts, Xs)) = f(Ts, Xs) for every function applied whose result
// type T unifies with a tagged type; ! [Ts] : ? [X] : tag(T, X) = X for a
// tagged type T that is an instance of none of those result types.
static void t1_put_axioms(I10Vec *out) {
  int k = 0;
  for (int i = 0; i < g_t1_funs.n; i++) {
    const T1Sym *s = (const T1Sym *)g_t1_funs.v[i];
    if (!t1_tagged_type(s->res)) {
      continue;
    }
    int n = s->ntv + s->nargs;
    I10Name **vs = (I10Name **)i10_alloc(sizeof(I10Name *) * (size_t)(n + 1));
    I10Term **a = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(n + 1));
    for (int j = 0; j < n; j++) {
      int tv = (j < s->ntv);
      vs[j] = i10_name_var(i10_fmt("%c%d", tv ? 'T' : 'X', tv ? j + 1 : j - s->ntv + 1),
                           g_i10_counter++);
      a[j] = i10_var_term(vs[j]);
    }
    I10Term *fx = i10_app(s->fun, a, n);
    I10Term *ty = t1_subst(s->res, s->tv, a, s->ntv);
    I10Form *eq = i10_flit(i10_lit(0, i10_atom(1, t1_tagged(ty, fx), fx)));
    t1_record(out, &k, (n > 0) ? i10_fq(I10F_ALL, i10_vs_of(vs, n), eq) : eq);
  }
  if (g_t1_extended) {
    I10Name *t = i10_name_var("T", g_i10_counter++);
    I10Name *x = i10_name_var("X", g_i10_counter++);
    x->ty = i10_var_term(t);
    I10Form *some = i10_fq(I10F_EX, i10_vs_of(&x, 1), t1_fixed(x));
    t1_record(out, &k, i10_fq(I10F_ALL, i10_vs_of(&t, 1), some));
    return;
  }
  for (int i = 0; i < g_t1_naked.n; i++) {
    I10Term *t = (I10Term *)g_t1_naked.v[i];
    int covered = 0;
    for (int j = 0; j < g_t1_funs.n && !covered; j++) {
      covered = t1_instance(((const T1Sym *)g_t1_funs.v[j])->res, t);
    }
    if (covered) {
      continue;
    }
    I10Vec tv = {NULL, 0, 0};
    t1_type_vars(t, &tv);
    I10Name **vs = (I10Name **)i10_alloc(sizeof(I10Name *) * (size_t)(tv.n + 1));
    I10Term **to = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(tv.n + 1));
    for (int j = 0; j < tv.n; j++) {
      vs[j] = i10_name_var(i10_fmt("T%d", j + 1), g_i10_counter++);
      to[j] = i10_var_term(vs[j]);
    }
    I10Name *x = i10_name_var("X", g_i10_counter++);
    x->ty = t1_subst(t, (I10Name **)tv.v, to, tv.n);
    I10Form *f = i10_fq(I10F_EX, i10_vs_of(&x, 1), t1_fixed(x));
    t1_record(out, &k, (tv.n > 0) ? i10_fq(I10F_ALL, i10_vs_of(vs, tv.n), f) : f);
  }
}

// Every binder of f over the one sort $i.
static void t1_erase_binders(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    return;
  }
  for (int i = 0; i < f->vs.n && (f->kind == I10F_ALL || f->kind == I10F_EX); i++) {
    f->vs.v[i]->sort = NULL;
    f->vs.v[i]->ty = NULL;
  }
  for (int i = 0; i < f->n; i++) {
    t1_erase_binders(f->k[i]);
  }
}

static void t1_sync_arith_sorts(const I10Form *f) {
  if (f == NULL || f->kind == I10F_LIT) {
    return;
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    for (int i = 0; i < f->vs.n; i++) {
      I10Name *v = f->vs.v[i];
      if (!t1_tvar(v) && v->ty != NULL) {
        for (int s = 0; s < TA_NSORTS; s++) {
          if (g_t1_arith[s] != NULL && t1_same(v->ty, g_t1_arith[s])) {
            v->sort = k_ta_sort[s];
            break;
          }
        }
      }
    }
  }
  for (int i = 0; i < f->n; i++) {
    t1_sync_arith_sorts(f->k[i]);
  }
}

static int t1_has_tvar_quant(const I10Form *f) {
  if (f == NULL || f->kind == I10F_LIT) {
    return 0;
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    for (int i = 0; i < f->vs.n; i++) {
      if (t1_tvar(f->vs.v[i])) {
        return 1;
      }
    }
  }
  for (int i = 0; i < f->n; i++) {
    if (t1_has_tvar_quant(f->k[i])) {
      return 1;
    }
  }
  return 0;
}

// --- entry ------------------------------------------------------------------

#include "tff_relevance.c"

static void t1_begin_input(void) {
  memset(&g_t1_ctor, 0, sizeof g_t1_ctor);
  memset(&g_t1_ctors, 0, sizeof g_t1_ctors);
  memset(&g_t1_sym, 0, sizeof g_t1_sym);
  memset(&g_t1_syms, 0, sizeof g_t1_syms);
  memset(&g_t1_names, 0, sizeof g_t1_names);
  memset(&g_t1_funs, 0, sizeof g_t1_funs);
  memset(&g_t1_funs_set, 0, sizeof g_t1_funs_set);
  memset(&g_t1_naked, 0, sizeof g_t1_naked);
  g_t1_defs = (I10Vec){0};
  g_t1_extended = 0;
  g_t1_bool = g_t1_true = g_t1_false = NULL;
  memset(g_t1_arith, 0, sizeof g_t1_arith);
  g_t1_naked_var = 0;
  g_t1_ub = NULL;
  g_t1_ubn = g_t1_ubcap = 0;
  t1_declare();
  for (int i = 0; i < g_i10_inputs.n; i++) {
    i10_ss_add(&g_t1_names, ((const I10Input *)g_i10_inputs.v[i])->tag);
  }
  for (int i = 0; i < g_i10_funs.cap; i++) {
    if (g_i10_funs.slot[i] != NULL) {
      i10_ss_add(&g_t1_names, g_i10_funs.slot[i]->name->base);
    }
  }
}

static void t1_name_types(void) {
  // The type constructors take their names once every symbol is known.
  for (int i = 0; i < g_t1_ctors.n; i++) {
    T1Ctor *c = (T1Ctor *)g_t1_ctors.v[i];
    const char *name = strcmp(c->name, "$i") == 0 ? "ty_i" : strcmp(c->name, "$o") == 0 ? "ty_o" : c->name;
    int arith = ta_sort_ix(c->name);
    if (arith >= 0) {
      name = i10_fmt("ty_%s", k_ta_word[arith]);
    }
    c->fun->name = i10_name_fixed(t1_fresh(name));
  }
  g_t1_tag = i10_fun_new(i10_name_fixed(t1_fresh("tag")), 2, 0, &g_i10_ty_i);
}

static void t1_tag_inputs(I10Vec out) {
  TeWalk w;
  memset(&w, 0, sizeof w);
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < out.n; i++) {
      I10Input *in = (I10Input *)out.v[i];
      w.neg = in->conj;
      w.both = 0;
      w.bind.n = 0;
      I10Form *f = t1_walk(&w, in->f, pass);
      if (pass == 1) {
        in->f = f;
      }
    }
  }
}

static void tf1_run(FofRelevance relevance, TeArithmeticDomains *domains) {
  t1_begin_input();
  const u8 *keep = (relevance.sine != NULL || relevance.mepo_limit > 0)
    ? tff_select_relevance(relevance) : NULL;
  g_cli_relevance_ranked = keep != NULL;
  I10Vec out = {0};
  I10Vec defs = {0};
  for (int i = 0; i < g_i10_inputs.n; i++) {
    I10Input *in = (I10Input *)i10_alloc(sizeof(I10Input));
    *in = *(const I10Input *)g_i10_inputs.v[i];
    int start = g_t1_defs.n;
    in->f = t1_form(in->f);
    if (keep != NULL && !keep[i]) {
      g_cli_relevance_pruned = 1;
      continue;
    }
    i10_push(&out, in);
    if (keep != NULL) {
      for (int j = start; j < g_t1_defs.n; j++) {
        i10_push(&defs, g_t1_defs.v[j]);
      }
    }
  }
  int start = g_t1_defs.n;
  t1_bool_domain();
  if (keep == NULL) {
    defs = g_t1_defs;
  } else {
    for (int i = start; i < g_t1_defs.n; i++) {
      i10_push(&defs, g_t1_defs.v[i]);
    }
  }
  for (int i = 0; i < defs.n; i++) {
    i10_push(&out, defs.v[i]);
  }
  if (keep != NULL) {
    t1_filter_functions(&out);
  }
  t1_name_types();
  if (g_cli_tfa) {
    domains->tag = g_t1_tag->name->base;
    for (int s = 0; s < TA_NSORTS; s++) {
      if (g_t1_arith[s] != NULL) {
        domains->type[s] = g_t1_arith[s]->fun->name->base;
      }
    }
    I10Vec mono = {0};
    I10Vec mono_orig = {0};
    for (int i = 0; i < out.n; i++) {
      I10Input *orig = (I10Input *)out.v[i];
      t1_sync_arith_sorts(orig->f);
      if (!t1_has_tvar_quant(orig->f)) {
        I10Input *copy = (I10Input *)i10_alloc(sizeof(I10Input));
        *copy = *orig;
        if (!copy->conj) {
          tn_record(copy);
          orig->arithmetic_source = copy->arithmetic_source;
        }
        i10_push(&mono, copy);
        i10_push(&mono_orig, orig);
      }
    }
    if (mono.n > 0) {
      I10Vec saved_inputs = g_i10_inputs;
      g_i10_inputs = mono;
      tv_setup();
      int has_conj = 0;
      for (int i = 0; i < mono.n; i++) {
        I10Input *in = (I10Input *)mono.v[i];
        if (in->conj) {
          has_conj = 1;
          tv_record(in, tn_normalize(in));
          ((I10Input *)mono_orig.v[i])->arithmetic_source = in->arithmetic_source;
          if (i10_is_true(in->f)) {
            ((I10Input *)mono_orig.v[i])->f = in->f;
          }
        }
      }
      if (!has_conj) {
        int before = g_i10_inputs.n;
        if (tv_refute_axioms() && g_i10_inputs.n > before) {
          i10_push(&out, g_i10_inputs.v[g_i10_inputs.n - 1]);
        }
      }
      g_i10_inputs = saved_inputs;
    }
  }
  t1_tag_inputs(out);
  t1_put_axioms(&out);
  if (g_t1_extended) {
    tf_unique_names(&out);
  }
  for (int i = 0; i < out.n; i++) {
    t1_erase_binders(((const I10Input *)out.v[i])->f);
  }
  g_i10_inputs = out;
  g_i10_decls.n = 0;
  g_cli_tf1 = 1;
}
