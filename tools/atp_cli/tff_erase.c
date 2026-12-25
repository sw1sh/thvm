// ===================================================================
// Typed first-order input (TPTP TF0): sort erasure by monotonicity
// ===================================================================
//
// A problem with tff() records is rewritten to fof() text before the FOF
// front end reads it (main.c), so no later stage sees a sort.  Erasing the
// sorts outright is unsound: with a sort of one element and a sort of two,
// the erased problem has no model while the typed one has.  The translation
// is Claessen, Lilliestrom and Smallbone's ("Sort It Out with Monotonicity",
// CADE 2011), with typing functions:
//   * a sort is monotonic when no variable of it is a whole side of a
//     positive equality after clausification.  The check reads polarity on
//     the formulas: a variable counts when its binder is universal in a copy
//     of the formula (equivalences expanded) where the equation is positive;
//   * a nonmonotonic sort s gets a fresh function tag_s.  Each such
//     occurrence X becomes tag_s(X); every function f of result sort s gets
//     the axiom tag_s(f(Xs)) = f(Xs); a binder over s that can be
//     existential is restricted to the fixed points tag_s(X) = X;
//   * then every sort is monotonic, and all of them are erased.
// A problem that uses one sort is erased as it is.
//
// Arithmetic (TFA): $int, $rat and $real are sorts too.  Before the analysis
// every formula is rewritten: ground arithmetic is evaluated, $difference,
// $lesseq, $greater and $greatereq become $sum, $uminus and $less, each
// arithmetic symbol becomes one symbol per sort (int_sum, rat_less, ...),
// each numeral a constant (int_5, rat_m13_4, ...), and $true and $false are
// folded away.  Every arithmetic term and literal then takes the normal
// form of tff_poly.c, and a conjecture that arithmetic decides becomes
// $true (tff_valid.c).  An arithmetic sort that keeps an operation gets the
// theory axioms of tff_arith.c and facts about its numerals; those axioms
// make it infinite in every model, so it is monotonic and never tagged.
// One that keeps only numerals and uninterpreted symbols is an ordinary
// sort.
//
// FOOL (TX0: formulas as terms, $ite, $let) is translated to TF0 first, by
// tff_fool.c, and polymorphism (TF1) to the one sort $i, by tff_tf1.c.  The
// parser (ifeq10.c) and the type checks refuse what is outside TF0, TFA, TX0
// and TF1.  docs/ATP/typed_first_order.md has the soundness argument.

typedef struct TeSym {
  const char *name;
  int nargs;
  const char **args;
  const char *res;
} TeSym;

typedef struct TeBind {
  const I10Name *v;
  int ex;
  int neg;
  int both;
} TeBind;

// A walk's position: the negations and the equivalence-like connectives on
// the path, the binders in scope, and the output (NULL in the analysis).
typedef struct TeWalk {
  I10Vec bind;
  int neg;
  int both;
  TpBuf *out;
  int typed_output;
  int sort_functions;
} TeWalk;

static I10StrMap g_te_sym;      // symbol name -> 1 + index into g_te_syms
static I10Vec    g_te_syms;     // TeSym *
static I10StrMap g_te_first;    // symbol name -> 1 + its place in Vampire's numbering
static int       g_te_nfirst;
static I10StrSet g_te_sorts;    // declared sorts
static I10StrSet g_te_names;    // every symbol, sort and record name
static I10Vec    g_te_used;     // sorts the formulas use
static I10StrSet g_te_used_set;
static I10Vec    g_te_funs;     // TeSym * of the functions the formulas use
static I10StrSet g_te_funs_set;
static I10Vec    g_te_bad;      // nonmonotonic sorts, as found
static I10StrSet g_te_bad_set;
static I10StrMap g_te_tag;      // nonmonotonic sort -> 1 + index into g_te_tagfn
static I10Vec    g_te_tagfn;
static int       g_tff_sort_guards = 0;   // 0=tags, 1=CLS guards, 2=native sort-indexed eq
static int       g_cli_tfa_trivial_sat = 0; // 1=Satisfiable, 2=CounterSatisfiable by exact arith model
static int       g_te_guards = 0;         // active guard-predicate mode for the current erase
static int       g_te_native = 0;         // active native sort-indexed equality mode
static I10StrMap g_te_eq_map;             // uninterpreted sort -> 1 + index into g_te_native_eq
static I10Vec    g_te_eq_sort;            // the sort of each g_te_native_eq
static int       g_te_free_naked = 0;     // pass-1 found an unbound naked equality variable
static TpBuf     g_te_out;
static u64       g_te_text;     // hash of the text read, the arithmetic decision's memo key
// Arithmetic: numerals (internal names \x01...) and theory symbols (\x02...)
// print under fresh names; g_ta_* describe what the rewritten formulas hold.
static I10StrMap g_te_fof;      // internal name -> 1 + index into g_te_fofname
static I10Vec    g_te_fofname;
static I10StrMap g_ta_code;     // theory symbol -> 1 + sort * TA_NOPS + op
static I10StrMap g_ta_numix;    // numeral -> 1 + index into g_ta_numv
static I10Vec    g_ta_numv;     // TaNum *
static int       g_ta_theory[TA_NSORTS];
static int       g_ta_has[TA_NSORTS][TA_NOPS];
static I10Vec    g_ta_present[TA_NSORTS];   // TaNum * the formulas hold
static I10StrSet g_ta_present_set;

typedef struct {
  const char *tag;
  const char *type[TA_NSORTS];
} TeArithmeticDomains;

static const char *te_var_sort(const I10Name *v) {
  return (v->sort != NULL) ? v->sort : "$i";
}

static void te_note(I10Vec *v, I10StrSet *set, const char *s) {
  if (!i10_ss_has(set, s)) {
    i10_ss_add(set, s);
    i10_push(v, (void *)s);
  }
}

static TeSym *te_sym_find(const char *name) {
  int *slot = i10_sm_slot(&g_te_sym, name);
  return (*slot != 0) ? (TeSym *)g_te_syms.v[*slot - 1] : NULL;
}

static void te_sym_put(TeSym *s) {
  i10_push(&g_te_syms, s);
  *i10_sm_slot(&g_te_sym, s->name) = g_te_syms.n;
  i10_ss_add(&g_te_names, s->name);
}

static int te_sort_ok(const char *s) {
  return strcmp(s, "$i") == 0 || ta_sort_ix(s) >= 0 || i10_ss_has(&g_te_sorts, s);
}

static int te_theory_sort(const char *s) {
  int ix = ta_sort_ix(s);
  return ix >= 0 && g_ta_theory[ix];
}

static void te_declare(void) {
  for (int i = 0; i < g_i10_decls.n; i++) {
    const I10Decl *d = (const I10Decl *)g_i10_decls.v[i];
    i10_ss_add(&g_te_names, d->tag);
    if (d->is_sort) {
      i10_ss_add(&g_te_sorts, d->name);
      i10_ss_add(&g_te_names, d->name);
    }
  }
  for (int i = 0; i < g_i10_decls.n; i++) {
    const I10Decl *d = (const I10Decl *)g_i10_decls.v[i];
    if (d->is_sort) {
      continue;
    }
    for (int j = 0; j < d->nargs; j++) {
      if (strcmp(d->args[j], "$o") != 0 && !te_sort_ok(d->args[j])) {
        i10_fail(I10_RC_INPUT, "%s: undeclared sort %s", d->name, d->args[j]);
      }
    }
    if (strcmp(d->res, "$o") != 0 && !te_sort_ok(d->res)) {
      i10_fail(I10_RC_INPUT, "%s: undeclared sort %s", d->name, d->res);
    }
    TeSym *old = te_sym_find(d->name);
    if (old != NULL) {
      int same = old->nargs == d->nargs && strcmp(old->res, d->res) == 0;
      for (int j = 0; same && j < d->nargs; j++) {
        same = strcmp(old->args[j], d->args[j]) == 0;
      }
      if (!same) {
        i10_fail(I10_RC_INPUT, "%s is declared with two types", d->name);
      }
      continue;
    }
    TeSym *s = (TeSym *)i10_alloc(sizeof(TeSym));
    s->name = d->name;
    s->nargs = d->nargs;
    s->args = d->args;
    s->res = d->res;
    te_sym_put(s);
  }
}

static const TeSym *te_sym_of(const I10Fun *f) {
  const char *name = f->name->base;
  TeSym *s = te_sym_find(name);
  if (s == NULL) {
    // TPTP's type for an undeclared symbol: $i^n > $i, or $i^n > $o.
    s = (TeSym *)i10_alloc(sizeof(TeSym));
    s->name = name;
    s->nargs = f->arity;
    s->args = (const char **)i10_alloc(sizeof(char *) * (size_t)(f->arity > 0 ? f->arity : 1));
    for (int i = 0; i < f->arity; i++) {
      s->args[i] = "$i";
    }
    s->res = f->pred ? "$o" : "$i";
    te_sym_put(s);
  }
  if (s->nargs != f->arity) {
    i10_fail(I10_RC_INPUT, "%s is declared with arity %d and used with arity %d",
             name, s->nargs, f->arity);
  }
  int pred = strcmp(s->res, "$o") == 0;
  if (f->pred && !pred) {
    i10_fail(I10_RC_INPUT, "%s of sort %s is used as a formula", name, s->res);
  }
  if (!f->pred && pred) {
    i10_fail(I10_RC_INPUT, "predicate %s is used as a term", name);
  }
  return s;
}

static const char *te_check_term(const I10Term *t);

static TaNum ta_read_num(const char *text) {
  TaNum x;
  if (!ta_parse(text, &x)) {
    i10_fail(I10_RC_INPUT, "numeral %s does not fit in 110 bits", text);
  }
  return x;
}

static int ta_check_op(const I10Term *t) {
  const char *name = t->fun->name->base;
  int op = ta_op_ix(name + 1);
  if (op < 0) {
    i10_fail(I10_RC_INPUT, "%s: $-symbols other than arithmetic, $ite and $let are outside %s",
             name + 1, g_i10_tf1 ? "TF1 and TX1" : "TF0, TFA and TX0");
  }
  const TaOp *d = &k_ta_op[op];
  name = d->tptp;
  if (d->pred != t->fun->pred) {
    i10_fail(I10_RC_INPUT, d->pred ? "%s is used as a term" : "%s is used as a formula", name);
  }
  if ((d->arity < 0) ? (t->nargs < 2) : (t->nargs != d->arity)) {
    i10_fail(I10_RC_INPUT, "%s takes %s%d arguments, not %d", name, (d->arity < 0) ? "at least " : "",
             (d->arity < 0) ? 2 : d->arity, t->nargs);
  }
  return op;
}

static int ta_check_domain(int op, const char *sort) {
  int s = ta_sort_ix(sort);
  if (s < 0 && op != TA_DISTINCT) {
    i10_fail(I10_RC_INPUT, "%s on sort %s, which is not arithmetic", k_ta_op[op].tptp, sort);
  }
  if (op == TA_QUOT && s == TA_INT) {
    i10_fail(I10_RC_INPUT, "$quotient is not defined on $int");
  }
  return s;
}

// The sort of an arithmetic application or numeral.
static const char *te_check_arith(const I10Term *t) {
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    return k_ta_sort[ta_read_num(name + 1).s];
  }
  int op = ta_check_op(t);
  const char *a0 = te_check_term(t->args[0]);
  for (int i = 1; i < t->nargs; i++) {
    const char *a = te_check_term(t->args[i]);
    if (strcmp(a, a0) != 0) {
      i10_fail(I10_RC_INPUT, "%s on sorts %s and %s", k_ta_op[op].tptp, a0, a);
    }
  }
  if (op == TA_DISTINCT) {
    return "$o";
  }
  int s = ta_check_domain(op, a0);
  int r = ta_op_res(op, s);
  return (r < 0) ? "$o" : k_ta_sort[r];
}

static const char *te_check_term(const I10Term *t) {
  if (t->var != NULL) {
    return te_var_sort(t->var);
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x03' || name[0] == '\x01') {
    const char *r = te_check_arith(t);
    if (strcmp(r, "$o") != 0) {
      te_note(&g_te_used, &g_te_used_set, r);
    }
    return r;
  }
  const TeSym *s = te_sym_of(t->fun);
  for (int i = 0; i < t->nargs; i++) {
    const char *a = te_check_term(t->args[i]);
    if (strcmp(a, s->args[i]) != 0) {
      i10_fail(I10_RC_INPUT, "argument %d of %s has sort %s, declared %s",
               i + 1, s->name, a, s->args[i]);
    }
  }
  if (!t->fun->pred) {
    te_note(&g_te_used, &g_te_used_set, s->res);
    if (!i10_ss_has(&g_te_funs_set, s->name)) {
      i10_ss_add(&g_te_funs_set, s->name);
      i10_push(&g_te_funs, (void *)s);
    }
  }
  return s->res;
}

static void te_check_form(const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      const char *l = te_check_term(a->l);
      if (a->eq) {
        const char *r = te_check_term(a->r);
        if (strcmp(l, r) != 0) {
          i10_fail(I10_RC_INPUT, "an equation between sorts %s and %s", l, r);
        }
      }
      return;
    }
    case I10F_ALL:
    case I10F_EX:
      for (int i = 0; i < f->vs.n; i++) {
        const char *s = te_var_sort(f->vs.v[i]);
        if (!te_sort_ok(s)) {
          i10_fail(I10_RC_INPUT, "variable %s: undeclared sort %s", f->vs.v[i]->base, s);
        }
        te_note(&g_te_used, &g_te_used_set, s);
      }
      break;
    default:
      break;
  }
  for (int i = 0; i < f->n; i++) {
    te_check_form(f->k[i]);
  }
}

// --- arithmetic: evaluation, normal forms, folding -------------------------

static const TaNum *ta_num_of(const I10Term *t) {
  if (t->var != NULL || t->fun->name->base[0] != '\x01') {
    return NULL;
  }
  int *slot = i10_sm_slot(&g_ta_numix, t->fun->name->base);
  return (*slot != 0) ? (const TaNum *)g_ta_numv.v[*slot - 1] : NULL;
}

// The internal name of numeral x: equal values of one sort share it.
static const char *ta_num_name(const TaNum *x) {
  char nb[48], db[48];
  const char *name = (x->d == 1)
                       ? i10_fmt("\x01%c%s", "iqr"[x->s], ta_i128_str(x->n, nb))
                       : i10_fmt("\x01%c%s/%s", "iqr"[x->s], ta_i128_str(x->n, nb),
                                 ta_i128_str(x->d, db));
  int *slot = i10_sm_slot(&g_ta_numix, name);
  if (*slot == 0) {
    TaNum *c = (TaNum *)i10_alloc(sizeof(TaNum));
    *c = *x;
    i10_push(&g_ta_numv, c);
    *slot = g_ta_numv.n;
  }
  return name;
}

// The numeral x as a constant.
static I10Term *ta_num_term(const TaNum *x) {
  return i10_app(i10_symbol(ta_num_name(x), 0, 0), NULL, 0);
}

static const char *ta_op_name(int s, int op) {
  const char *name = i10_fmt("\x02%s_%s", k_ta_word[s], k_ta_op[op].word);
  int *slot = i10_sm_slot(&g_ta_code, name);
  if (*slot == 0) {
    *slot = 1 + s * TA_NOPS + op;
  }
  return name;
}

static I10Fun *ta_op_fun(int s, int op, int nargs) {
  return i10_symbol(ta_op_name(s, op), nargs, k_ta_op[op].pred);
}

static I10Term *ta_op_term(int s, int op, I10Term **args, int n) {
  return i10_app(ta_op_fun(s, op, n), args, n);
}

static I10Form *ta_truth(int v) {
  return v ? i10_ftrue() : i10_ffalse();
}

static int ta_const(const I10Form *f) {
  return i10_is_true(f) || i10_is_false(f);
}

static I10Form *ta_not(I10Form *a) {
  return ta_const(a) ? ta_truth(i10_is_false(a)) : i10_f1(I10F_NOT, a);
}

static I10Form *ta_iff(I10Form *a, I10Form *b) {
  if (ta_const(a)) {
    return i10_is_true(a) ? b : ta_not(b);
  }
  if (ta_const(b)) {
    return i10_is_true(b) ? a : ta_not(a);
  }
  return i10_f2(I10F_EQUIV, 0, a, b);
}

// a conn b, folded; kept as written unless a side is constant.
static I10Form *ta_conn(int conn, I10Form *a, I10Form *b) {
  if (!ta_const(a) && !ta_const(b)) {
    return i10_f2(I10F_CONN, conn, a, b);
  }
  switch (conn) {
    case I10C_IMPLIES:
      return (i10_is_false(a) || i10_is_true(b)) ? i10_ftrue() : i10_is_true(a) ? b : ta_not(a);
    case I10C_FOLLOWS:
      return (i10_is_false(b) || i10_is_true(a)) ? i10_ftrue() : i10_is_true(b) ? a : ta_not(b);
    case I10C_XOR:
      return ta_not(ta_iff(a, b));
    case I10C_NOR:
      if (i10_is_true(a) || i10_is_true(b)) {
        return i10_ffalse();
      }
      return ta_not(i10_is_false(a) ? b : a);
    default:
      if (i10_is_false(a) || i10_is_false(b)) {
        return i10_ftrue();
      }
      return ta_not(i10_is_true(a) ? b : a);
  }
}

// Set while the input is read for a lane that follows Vampire's search:
// ta_rw then only spells the operations as Shell/InterpretedNormalizer.cpp
// does, and leaves every value to the search's evaluation.
static int g_ta_as_written = 0;

static I10Form *ta_lit(I10Term *l, int neg, I10Term *r) {
  if (!g_ta_as_written && ta_num_of(l) != NULL && ta_num_of(r) != NULL) {
    return ta_truth((l->fun == r->fun) != neg);
  }
  return i10_flit(i10_lit(neg, i10_atom(1, l, r)));
}

static I10Form *ta_pred(int s, int op, I10Term *a, I10Term *b) {
  I10Term *k[2] = {a, b};
  return i10_flit(i10_lit(0, i10_atom(0, ta_op_term(s, op, k, (b != NULL) ? 2 : 1), NULL)));
}

static const char *ta_rw_term(const I10Term *t, I10Term **out);

// t's arguments rewritten into *args, which is t->args itself when that
// changes none of them; the first one's sort, and in *ground whether every
// one is a numeral.
static const char *ta_rw_args(const I10Term *t, I10Term ***args, int *ground) {
  *args = t->args;
  const char *a0 = NULL;
  *ground = 1;
  for (int i = 0; i < t->nargs; i++) {
    I10Term *x;
    const char *a = ta_rw_term(t->args[i], &x);
    if (x != t->args[i] && *args == t->args) {
      *args = (I10Term **)i10_alloc(sizeof(I10Term *) * (size_t)(t->nargs + 1));
      memcpy(*args, t->args, sizeof(I10Term *) * (size_t)i);
    }
    if (*args != t->args) {
      (*args)[i] = x;
    }
    if (i == 0) {
      a0 = a;
    }
    if (ta_num_of(x) == NULL) {
      *ground = 0;
    }
  }
  return a0;
}

static I10Term *ta_apply_function(int op, int s, I10Term **args, int n, int ground) {
  TaNum v[2], r;
  if (ground && !g_ta_as_written) {
    for (int i = 0; i < n; i++) {
      v[i] = *ta_num_of(args[i]);
    }
    if (ta_eval(op, s, v, &r)) {
      return ta_num_term(&r);
    }
  }
  int res = ta_op_res(op, s);
  switch (op) {
    case TA_DIFF: {
      const TaNum *b = g_ta_as_written ? NULL : ta_num_of(args[1]);
      TaNum nb;
      I10Term *k[2] = {args[0], NULL};
      k[1] = (b != NULL && ta_eval(TA_NEG, s, b, &nb)) ? ta_num_term(&nb)
                                                       : ta_op_term(s, TA_NEG, &args[1], 1);
      return ta_op_term(s, TA_SUM, k, 2);
    }
    case TA_FLOOR:
    case TA_CEIL:
    case TA_TRUNC:
    case TA_ROUND:
      // Rounding an integer is the identity.
      return (s == TA_INT) ? args[0] : ta_op_term(s, op, args, 1);
    case TA_QT:
    case TA_QF:
      if (g_ta_as_written && s != TA_INT) {
        I10Term *q = ta_op_term(s, TA_QUOT, args, 2);
        return ta_op_term(s, (op == TA_QT) ? TA_TRUNC : TA_FLOOR, &q, 1);
      }
      return ta_op_term(s, op, args, n);
    case TA_TOINT:
    case TA_TORAT:
    case TA_TOREAL:
      return (res == s) ? args[0] : ta_op_term(s, op, args, 1);
    default:
      return ta_op_term(s, op, args, n);
  }
}

static const char *ta_rw_term(const I10Term *t, I10Term **out) {
  if (t->var != NULL) {
    *out = (I10Term *)t;
    return te_var_sort(t->var);
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    TaNum x = ta_read_num(name + 1);
    *out = ta_num_term(&x);
    return k_ta_sort[x.s];
  }
  I10Term **args;
  int ground;
  const char *a0 = ta_rw_args(t, &args, &ground);
  if (name[0] != '\x03') {
    *out = (args == t->args) ? (I10Term *)t : i10_app(t->fun, args, t->nargs);
    return te_sym_find(name)->res;
  }
  int op = ta_op_ix(name + 1), s = ta_sort_ix(a0);
  *out = ta_apply_function(op, s, args, t->nargs, ground);
  return k_ta_sort[ta_op_res(op, s)];
}

static I10Form *ta_apply_predicate(int op, int s, I10Term **args, int n, int ground) {
  if (op == TA_DISTINCT) {
    I10Vec ks = {NULL, 0, 0};
    for (int i = 0; i < n; i++) {
      for (int j = i + 1; j < n; j++) {
        I10Form *ne = ta_lit(args[i], 1, args[j]);
        if (i10_is_false(ne)) {
          return ne;
        } else if (!i10_is_true(ne)) {
          i10_push(&ks, ne);
        }
      }
    }
    return (ks.n == 0) ? i10_ftrue() : (ks.n == 1) ? (I10Form *)ks.v[0]
                                                  : i10_flist(I10F_AND, (I10Form **)ks.v, ks.n);
  }
  if (ground && !g_ta_as_written) {
    TaNum v[2];
    for (int i = 0; i < n; i++) {
      v[i] = *ta_num_of(args[i]);
    }
    int d = ta_decide(op, v);
    if (d >= 0) {
      return ta_truth(d);
    }
  }
  switch (op) {
    case TA_LESS:
      return ta_pred(s, TA_LESS, args[0], args[1]);
    case TA_LESSEQ:
      return ta_not(ta_pred(s, TA_LESS, args[1], args[0]));
    case TA_GREATER:
      return ta_pred(s, TA_LESS, args[1], args[0]);
    case TA_GREATEREQ:
      return ta_not(ta_pred(s, TA_LESS, args[0], args[1]));
    case TA_ISINT:
      return (s == TA_INT) ? i10_ftrue() : ta_pred(s, op, args[0], NULL);
    default:
      return (s != TA_REAL) ? i10_ftrue() : ta_pred(s, op, args[0], NULL);
  }
}

// The literal lf rewritten: lf itself when that changes none of its terms.
static I10Form *ta_rw_lit(const I10Form *lf) {
  const I10Lit *lit = lf->lit;
  const I10Atom *a = lit->a;
  if (a->eq) {
    I10Term *l, *r;
    ta_rw_term(a->l, &l);
    ta_rw_term(a->r, &r);
    if (l == a->l && r == a->r && (ta_num_of(l) == NULL || ta_num_of(r) == NULL)) {
      return (I10Form *)lf;
    }
    return ta_lit(l, lit->neg, r);
  }
  const I10Term *p = a->l;
  const char *name = p->fun->name->base;
  I10Term **args;
  int ground;
  const char *a0 = ta_rw_args(p, &args, &ground);
  if (name[0] != '\x03' && args == p->args && !lit->neg) {
    return (I10Form *)lf;
  }
  I10Form *f = name[0] == '\x03'
    ? ta_apply_predicate(ta_op_ix(name + 1), ta_sort_ix(a0), args, p->nargs, ground)
    : i10_flit(i10_lit(0, (args == p->args) ? (I10Atom *)a
                                            : i10_atom(0, i10_app(p->fun, args, p->nargs), NULL)));
  return lit->neg ? ta_not(f) : f;
}

// f rewritten, sharing the subformulas that do not change.
static I10Form *ta_rw(const I10Form *f) {
  if (g_ta_as_written && f->kind != I10F_LIT) {
    // Vampire folds truth constants after SInE has counted the symbols.
    I10Form *g = NULL;
    for (int i = 0; i < f->n; i++) {
      I10Form *k = ta_rw(f->k[i]);
      if (k != f->k[i] && g == NULL) {
        g = (I10Form *)i10_alloc(sizeof *g);
        *g = *f;
        g->k = (I10Form **)i10_alloc((size_t)f->n * sizeof *g->k);
        memcpy(g->k, f->k, (size_t)f->n * sizeof *g->k);
      }
      if (g != NULL) {
        g->k[i] = k;
      }
    }
    return g != NULL ? g : (I10Form *)f;
  }
  switch (f->kind) {
    case I10F_LIT:
      return ta_rw_lit(f);
    case I10F_NOT: {
      I10Form *k = ta_rw(f->k[0]);
      return (k == f->k[0] && !ta_const(k)) ? (I10Form *)f : ta_not(k);
    }
    case I10F_AND:
    case I10F_OR: {
      int conj = (f->kind == I10F_AND), copied = 0;
      I10Vec ks = {NULL, 0, 0};
      for (int i = 0; i < f->n; i++) {
        I10Form *k = ta_rw(f->k[i]);
        if (conj ? i10_is_false(k) : i10_is_true(k)) {
          return k;
        }
        if (!copied && (k != f->k[i] || ta_const(k))) {
          copied = 1;
          for (int j = 0; j < i; j++) {
            i10_push(&ks, f->k[j]);
          }
        }
        if (copied && !ta_const(k)) {
          i10_push(&ks, k);
        }
      }
      if (!copied && f->n > 1) {
        return (I10Form *)f;
      }
      if (!copied && f->n == 1) {
        return f->k[0];
      }
      if (ks.n == 0) {
        return ta_truth(conj);
      }
      return (ks.n == 1) ? (I10Form *)ks.v[0] : i10_flist(f->kind, (I10Form **)ks.v, ks.n);
    }
    case I10F_EQUIV: {
      I10Form *a = ta_rw(f->k[0]), *b = ta_rw(f->k[1]);
      return (a == f->k[0] && b == f->k[1] && !ta_const(a) && !ta_const(b)) ? (I10Form *)f
                                                                           : ta_iff(a, b);
    }
    case I10F_CONN: {
      I10Form *a = ta_rw(f->k[0]), *b = ta_rw(f->k[1]);
      return (a == f->k[0] && b == f->k[1] && !ta_const(a) && !ta_const(b))
        ? (I10Form *)f
        : ta_conn(f->conn, a, b);
    }
    default: {
      I10Form *b = ta_rw(f->k[0]);
      return ta_const(b) ? b : (b == f->k[0]) ? (I10Form *)f : i10_fq(f->kind, f->vs, b);
    }
  }
}

static void te_note_fun(TeSym *s) {
  if (!i10_ss_has(&g_te_funs_set, s->name)) {
    i10_ss_add(&g_te_funs_set, s->name);
    i10_push(&g_te_funs, (void *)s);
  }
}

// What the rewritten formulas hold: the theory sorts and operations, the
// numerals, and a signature for each numeral and theory function.
static void ta_scan_term(const I10Term *t) {
  if (t->var != NULL) {
    return;
  }
  for (int i = 0; i < t->nargs; i++) {
    ta_scan_term(t->args[i]);
  }
  const char *name = t->fun->name->base;
  if (name[0] != '\x01' && name[0] != '\x02') {
    if (g_cli_tf1 && g_cli_tfa) {
      i10_ss_add(&g_te_names, name);
    }
    return;
  }
  TeSym *f = te_sym_find(name);
  if (f == NULL) {
    f = (TeSym *)i10_alloc(sizeof(TeSym));
    f->name = name;
    f->nargs = t->nargs;
    f->args = (const char **)i10_alloc(sizeof(char *) * (size_t)(t->nargs > 0 ? t->nargs : 1));
    if (name[0] == '\x01') {
      f->res = k_ta_sort[ta_num_of(t)->s];
    } else {
      int code = *i10_sm_slot(&g_ta_code, name) - 1;
      int s = code / TA_NOPS, r = ta_op_res(code % TA_NOPS, s);
      for (int i = 0; i < t->nargs; i++) {
        f->args[i] = k_ta_sort[s];
      }
      f->res = (r < 0) ? "$o" : k_ta_sort[r];
    }
    te_sym_put(f);
  }
  if (name[0] == '\x01') {
    const TaNum *x = ta_num_of(t);
    if (!i10_ss_has(&g_ta_present_set, name)) {
      i10_ss_add(&g_ta_present_set, name);
      i10_push(&g_ta_present[x->s], (void *)x);
    }
  } else {
    int code = *i10_sm_slot(&g_ta_code, name) - 1;
    g_ta_theory[code / TA_NOPS] = 1;
    g_ta_has[code / TA_NOPS][code % TA_NOPS] = 1;
  }
  if (f->res != NULL && strcmp(f->res, "$o") != 0) {
    te_note_fun(f);
  }
}

static void ta_scan_form(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    ta_scan_term(f->lit->a->l);
    if (f->lit->a->eq) {
      ta_scan_term(f->lit->a->r);
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    ta_scan_form(f->k[i]);
  }
}

// --- polarity -------------------------------------------------------------

static int te_pol(int neg, int both) {
  return (both > 0) ? 0 : (neg & 1) ? -1 : 1;
}

// Is v, a whole side of an equation of sign ep (1 for =, -1 for !=), a
// clause variable in a positive literal in some copy of the formula: is
// its binder universal where the equation is positive?
static int te_naked(const TeWalk *w, const I10Name *v, int ep) {
  const TeBind *b = NULL;
  for (int i = w->bind.n - 1; i >= 0 && b == NULL; i--) {
    if (((const TeBind *)w->bind.v[i])->v == v) {
      b = (const TeBind *)w->bind.v[i];
    }
  }
  if (b == NULL) {
    return te_pol(w->neg, w->both) * ep >= 0;
  }
  int bp = te_pol(b->neg, b->both);
  int rel = (w->both > b->both) ? 0 : (((w->neg - b->neg) & 1) ? -ep : ep);
  return b->ex ? (bp <= 0 && rel <= 0) : (bp >= 0 && rel >= 0);
}

// --- output -----------------------------------------------------------------

static void te_put(TeWalk *w, const char *s) {
  if (w->out != NULL) {
    tp_buf_put(w->out, s, strlen(s));
  }
}

static int te_word(const char *s, int first_digit) {
  if (!(islower((unsigned char)s[0]) || (first_digit && isdigit((unsigned char)s[0])))) {
    return 0;
  }
  for (const char *p = s; *p != '\0'; p++) {
    if (!i10_word_char(*p)) {
      return 0;
    }
  }
  return 1;
}

static const char *te_fresh(const char *base);

// The printed name of a numeral (int_5, rat_m13_4, ...) or theory symbol
// (int_sum, ...), fresh against the problem's names.
static const char *te_fofname(const char *internal) {
  int *slot = i10_sm_slot(&g_te_fof, internal);
  if (*slot == 0) {
    const char *base = internal + 1;
    if (internal[0] == '\x01') {
      const TaNum *x = (const TaNum *)g_ta_numv.v[*i10_sm_slot(&g_ta_numix, internal) - 1];
      char ab[48], db[48];
      ta_i128_abs_str(x->n, ab);
      base = (x->d == 1) ? i10_fmt("%s_%s%s", k_ta_word[x->s], (x->n < 0) ? "m" : "", ab)
                         : i10_fmt("%s_%s%s_%s", k_ta_word[x->s], (x->n < 0) ? "m" : "", ab,
                                   ta_i128_str(x->d, db));
    }
    i10_push(&g_te_fofname, (void *)te_fresh(base));
    *i10_sm_slot(&g_te_fof, internal) = g_te_fofname.n;
    slot = i10_sm_slot(&g_te_fof, internal);
  }
  return (const char *)g_te_fofname.v[*slot - 1];
}

// A symbol (or, with record set, a record) name as TPTP spells it: bare
// when it is a lower word (or a record's number), else single-quoted.
static void te_put_name(TpBuf *b, const char *s, int record) {
  if (s[0] == '\x03') {
    tp_buf_put(b, s + 1, strlen(s + 1));
    return;
  }
  if (s[0] == '\x01' || s[0] == '\x02') {
    s = te_fofname(s);
  }
  if (te_word(s, record)) {
    tp_buf_put(b, s, strlen(s));
    return;
  }
  tp_buf_put(b, "'", 1);
  for (const char *p = s; *p != '\0'; p++) {
    if (*p == '\'' || *p == '\\') {
      tp_buf_put(b, "\\", 1);
    }
    tp_buf_put(b, p, 1);
  }
  tp_buf_put(b, "'", 1);
}

static I10StrSet *g_te_put_sorts = NULL;  // collects the sorts printed

// A quoted name such as '$ki_world' is a sort of the problem.
static void te_put_type(TpBuf *out, const char *name) {
  if (g_te_put_sorts != NULL) {
    i10_ss_add(g_te_put_sorts, name);
  }
  if (i10_builtin_sort(name)) {
    tp_buf_put(out, name, strlen(name));
  } else {
    te_put_name(out, name, 0);
  }
}

static const char *te_tag_of(const char *sort);

// Vampire FMB/Monotonicity.cpp:307-327,376-390. For each projected
// sort the typed domain is the image of its unary function. Route every
// variable and every function result through it, including constants.
static void te_put_term(TeWalk *w, const I10Term *t) {
  if (w->out == NULL) {
    return;
  }
  const char *tag = NULL;
  if (w->sort_functions && (t->var != NULL || !t->fun->pred)) {
    const char *sort = t->var != NULL ? te_var_sort(t->var) : te_sym_of(t->fun)->res;
    tag = te_tag_of(sort);
    if (tag != NULL) {
      te_put(w, tag);
      te_put(w, "(");
    }
  }
  if (t->var != NULL) {
    te_put(w, t->var->base);
  } else {
    te_put_name(w->out, t->fun->name->base, 0);
    if (t->nargs > 0) {
      te_put(w, "(");
      for (int i = 0; i < t->nargs; i++) {
        if (i > 0) {
          te_put(w, ",");
        }
        te_put_term(w, t->args[i]);
      }
      te_put(w, ")");
    }
  }
  if (tag != NULL) {
    te_put(w, ")");
  }
}

static const char *te_tag_of(const char *sort) {
  int *slot = i10_sm_slot(&g_te_tag, sort);
  return (*slot != 0) ? (const char *)g_te_tagfn.v[*slot - 1] : NULL;
}

static void te_put_tagged(TeWalk *w, const char *tag, const char *var) {
  te_put(w, tag);
  te_put(w, "(");
  te_put(w, var);
  te_put(w, ")");
}

static int te_guard_mode(void) {
#ifndef THVM_TPTP_EMBEDDED
  const char *e = getenv("THVM_TFF_GUARDS");
  if (e != NULL && e[0] != '\0') {
    int v = atoi(e);
    return (v == 1 || v == 2) ? v : 0;
  }
#endif
  return (g_tff_sort_guards == 1 || g_tff_sort_guards == 2) ? g_tff_sort_guards : 0;
}

// Does bound variable `v` (under quantifier kind `ex` at polarity `bp`) occur
// as a whole side of a positive equality in some copy of `f`?
static int te_var_naked_in(const I10Form *f, const I10Name *v,
                           int ex, int bp, int rel_neg, int rel_both) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      if (!a->eq) {
        return 0;
      }
      if (a->l->var != v && a->r->var != v) {
        return 0;
      }
      int ep = f->lit->neg ? -1 : 1;
      int rel = rel_both ? 0 : (((rel_neg & 1) != 0) ? -ep : ep);
      return ex ? (bp <= 0 && rel <= 0) : (bp >= 0 && rel >= 0);
    }
    case I10F_NOT:
      return te_var_naked_in(f->k[0], v, ex, bp, rel_neg + 1, rel_both);
    case I10F_AND:
    case I10F_OR:
      for (int i = 0; i < f->n; i++) {
        if (te_var_naked_in(f->k[i], v, ex, bp, rel_neg, rel_both)) {
          return 1;
        }
      }
      return 0;
    case I10F_EQUIV:
      return te_var_naked_in(f->k[0], v, ex, bp, rel_neg, rel_both + 1) ||
             te_var_naked_in(f->k[1], v, ex, bp, rel_neg, rel_both + 1);
    case I10F_CONN:
      switch (f->conn) {
        case I10C_IMPLIES:
          return te_var_naked_in(f->k[0], v, ex, bp, rel_neg + 1, rel_both) ||
                 te_var_naked_in(f->k[1], v, ex, bp, rel_neg, rel_both);
        case I10C_FOLLOWS:
          return te_var_naked_in(f->k[1], v, ex, bp, rel_neg + 1, rel_both) ||
                 te_var_naked_in(f->k[0], v, ex, bp, rel_neg, rel_both);
        case I10C_XOR:
          return te_var_naked_in(f->k[0], v, ex, bp, rel_neg, rel_both + 1) ||
                 te_var_naked_in(f->k[1], v, ex, bp, rel_neg, rel_both + 1);
        default:
          return te_var_naked_in(f->k[0], v, ex, bp, rel_neg + 1, rel_both) ||
                 te_var_naked_in(f->k[1], v, ex, bp, rel_neg + 1, rel_both);
      }
    case I10F_ALL:
    case I10F_EX:
      for (int i = 0; i < f->vs.n; i++) {
        if (f->vs.v[i] == v) {
          return 0;   // shadowed by inner binder
        }
      }
      return te_var_naked_in(f->k[0], v, ex, bp, rel_neg, rel_both);
    default:
      return 0;
  }
}

static void te_side(TeWalk *w, const I10Term *t, int ep) {
  if (!w->sort_functions && !w->typed_output && t->var != NULL && !te_theory_sort(te_var_sort(t->var)) &&
      te_naked(w, t->var, ep)) {
    const char *s = te_var_sort(t->var);
    if (w->out == NULL) {
      int bound = 0;
      for (int i = w->bind.n - 1; i >= 0; i--) {
        if (((const TeBind *)w->bind.v[i])->v == t->var) {
          bound = 1;
          break;
        }
      }
      if (!bound) {
        g_te_free_naked = 1;
      }
      te_note(&g_te_bad, &g_te_bad_set, s);
      return;
    }
    if (!g_te_guards) {
      const char *tag = te_tag_of(s);
      if (tag != NULL) {
        te_put_tagged(w, tag, t->var->base);
        return;
      }
    }
  }
  te_put_term(w, t);
}

static void te_walk(TeWalk *w, const I10Form *f);

// Separate the two polarities only at the root of a universally closed
// axiom. Nested equivalences stay intact so output growth is linear.
static I10Form *te_axiom_iff(const I10Input *in) {
  if (in->conj || strcmp(in->role, "axiom")) {
    return NULL;
  }
  I10Form *f = in->f;
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  return f->kind == I10F_EQUIV ? f : NULL;
}

enum { TE_POS = 1, TE_NEG = 2, TE_MIXED = 3, TE_DEFINED = 4 };

static const char *te_iff_head(const I10Input *in, const I10Form *eq) {
  if (!eq || in->f->kind != I10F_ALL || in->f->k[0] != eq ||
      eq->k[0]->kind != I10F_LIT || eq->k[0]->lit->neg || eq->k[0]->lit->a->eq) {
    return NULL;
  }
  const I10Term *p = eq->k[0]->lit->a->l;
  if (p->nargs != in->f->vs.n || !p->fun->pred || p->fun->name->base[0] == '$' ||
      i10_sm_get(&g_ta_code, p->fun->name->base)) {
    return NULL;
  }
  for (int j = 0; j < p->nargs; j++) {
    if (p->args[j]->var != in->f->vs.v[j]) {
      return NULL;
    }
  }
  return p->fun->name->base;
}

static int te_flip_use(int use) {
  return use == TE_POS ? TE_NEG : use == TE_NEG ? TE_POS : TE_MIXED;
}

static void te_iff_scan(I10StrMap *uses, const I10Form *f, int use) {
  if (f->kind == I10F_LIT) {
    if (!f->lit->a->eq) {
      *i10_sm_slot(uses, f->lit->a->l->fun->name->base) |= f->lit->neg ? te_flip_use(use) : use;
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    int child = use;
    if (f->kind == I10F_EQUIV || (f->kind == I10F_CONN && f->conn == I10C_XOR)) {
      child = TE_MIXED;
    } else if (f->kind == I10F_NOT) {
      child = te_flip_use(use);
    } else if (f->kind == I10F_CONN) {
      int consequent = (f->conn == I10C_IMPLIES && i == 1) || (f->conn == I10C_FOLLOWS && i == 0);
      child = consequent ? use : te_flip_use(use);
    }
    te_iff_scan(uses, f->k[i], child);
  }
}

// Treat every definition body as mixed, including recursive occurrences.
// Only a unique head with one polarity elsewhere can lose a direction.
static I10StrMap te_iff_uses(void) {
  I10StrMap uses = {0};
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    const I10Form *eq = te_axiom_iff(in);
    const char *name = te_iff_head(in, eq);
    if (name) {
      int *flags = i10_sm_slot(&uses, name);
      *flags |= (*flags & TE_DEFINED) ? TE_MIXED : TE_DEFINED;
      te_iff_scan(&uses, eq->k[1], TE_MIXED);
    } else {
      te_iff_scan(&uses, in->f, in->conj ? TE_NEG : TE_POS);
    }
  }
  return uses;
}

static I10Form *te_iff_expand(I10Form *f, int use) {
  if (f->kind == I10F_ALL) {
    return i10_fq(I10F_ALL, f->vs, te_iff_expand(f->k[0], use));
  }
  I10Form *a = f->k[0];
  I10Form *b = f->k[1];
  if (use == (TE_DEFINED | TE_NEG)) {
    return i10_f2(I10F_CONN, I10C_IMPLIES, b, a);
  }
  I10Form *forward = i10_f2(I10F_CONN, I10C_IMPLIES, a, b);
  return use == (TE_DEFINED | TE_POS) ? forward :
         i10_f2(I10F_AND, 0, forward, i10_f2(I10F_CONN, I10C_IMPLIES, b, a));
}

static I10Form *te_iff_form(const I10Input *in, int mode, const I10StrMap *uses) {
  const I10Form *eq = mode ? te_axiom_iff(in) : NULL;
  if (!eq) {
    return in->f;
  }
  const char *name = mode == 2 ? te_iff_head(in, eq) : NULL;
  return te_iff_expand(in->f, name ? i10_sm_get(uses, name) : 0);
}

static void te_sub(TeWalk *w, const I10Form *f, int neg, int both) {
  w->neg += neg;
  w->both += both;
  te_walk(w, f);
  w->neg -= neg;
  w->both -= both;
}

static void te_bin(TeWalk *w, const I10Form *a, const char *op, const I10Form *b,
                   int neg_a, int neg_b, int both) {
  te_put(w, "(");
  te_sub(w, a, neg_a, both);
  te_put(w, op);
  te_sub(w, b, neg_b, both);
  te_put(w, ")");
}

static void te_quant(TeWalk *w, const I10Form *f) {
  int ex = (f->kind == I10F_EX);
  int bp = te_pol(w->neg, w->both);
  int may_ex = ex ? (bp >= 0) : (bp <= 0);
  int mark = w->bind.n;
  te_put(w, ex ? "(? [" : "(! [");
  for (int i = 0; i < f->vs.n; i++) {
    TeBind *b = (TeBind *)i10_alloc(sizeof(TeBind));
    b->v = f->vs.v[i];
    b->ex = ex;
    b->neg = w->neg;
    b->both = w->both;
    i10_push(&w->bind, b);
    if (i > 0) {
      te_put(w, ",");
    }
    te_put(w, f->vs.v[i]->base);
    if (w->typed_output) {
      te_put(w, ":");
      te_put_type(w->out, te_var_sort(f->vs.v[i]));
    }
  }
  te_put(w, "] : ");
  int guards = 0;
  for (int i = 0; !w->sort_functions && i < f->vs.n && !w->typed_output && w->out != NULL; i++) {
    const char *tag = te_tag_of(te_var_sort(f->vs.v[i]));
    if (tag == NULL) {
      continue;
    }
    if (g_te_guards) {
      if (!may_ex && !te_var_naked_in(f->k[0], f->vs.v[i], ex, bp, 0, 0)) {
        continue;
      }
      te_put(w, (guards > 0) ? " & " : ex ? "(" : "((");
      te_put_tagged(w, tag, f->vs.v[i]->base);
      guards++;
    } else if (may_ex) {
      te_put(w, (guards > 0) ? " & " : ex ? "(" : "((");
      int eq_ix = g_te_native ? *i10_sm_slot(&g_te_eq_map, te_var_sort(f->vs.v[i])) : 0;
      if (eq_ix > 0) {
        te_put(w, g_te_native_eq[eq_ix - 1]);
        te_put(w, "(");
        te_put_tagged(w, tag, f->vs.v[i]->base);
        te_put(w, ",");
        te_put(w, f->vs.v[i]->base);
        te_put(w, ")");
      } else {
        te_put_tagged(w, tag, f->vs.v[i]->base);
        te_put(w, " = ");
        te_put(w, f->vs.v[i]->base);
      }
      guards++;
    }
  }
  if (guards > 0) {
    te_put(w, ex ? " & " : ") => ");
  }
  te_walk(w, f->k[0]);
  if (guards > 0) {
    te_put(w, ")");
  }
  te_put(w, ")");
  w->bind.n = mark;
}

static void te_walk(TeWalk *w, const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      if (!a->eq) {
        te_put_term(w, a->l);
        return;
      }
      if (g_te_native && !w->typed_output && w->out != NULL) {
        const char *sort = (a->l->var != NULL) ? te_var_sort(a->l->var)
                                               : te_sym_of(a->l->fun)->res;
        int ix = *i10_sm_slot(&g_te_eq_map, sort);
        if (ix > 0) {
          int ep = f->lit->neg ? -1 : 1;
          if (f->lit->neg) {
            te_put(w, "~");
          }
          te_put(w, g_te_native_eq[ix - 1]);
          te_put(w, "(");
          te_side(w, a->l, ep);
          te_put(w, ",");
          te_side(w, a->r, ep);
          te_put(w, ")");
          return;
        }
      }
      int ep = f->lit->neg ? -1 : 1;
      te_side(w, a->l, ep);
      te_put(w, f->lit->neg ? " != " : " = ");
      te_side(w, a->r, ep);
      return;
    }
    case I10F_NOT:
      te_put(w, "~ (");
      te_sub(w, f->k[0], 1, 0);
      te_put(w, ")");
      return;
    case I10F_AND:
    case I10F_OR:
      if (f->n == 0) {
        te_put(w, (f->kind == I10F_AND) ? "$true" : "$false");
        return;
      }
      te_put(w, "(");
      for (int i = 0; i < f->n; i++) {
        if (i > 0) {
          te_put(w, (f->kind == I10F_AND) ? " & " : " | ");
        }
        te_sub(w, f->k[i], 0, 0);
      }
      te_put(w, ")");
      return;
    case I10F_EQUIV:
      te_bin(w, f->k[0], " <=> ", f->k[1], 0, 0, 1);
      return;
    case I10F_CONN:
      switch (f->conn) {
        case I10C_IMPLIES:
          te_bin(w, f->k[0], " => ", f->k[1], 1, 0, 0);
          return;
        case I10C_FOLLOWS:
          te_bin(w, f->k[1], " => ", f->k[0], 1, 0, 0);
          return;
        case I10C_XOR:
          te_put(w, "~ ");
          te_bin(w, f->k[0], " <=> ", f->k[1], 0, 0, 1);
          return;
        default:
          te_put(w, "~ ");
          te_bin(w, f->k[0], (f->conn == I10C_NOR) ? " | " : " & ", f->k[1], 1, 1, 0);
          return;
      }
    default:
      te_quant(w, f);
      return;
  }
}

static const char *te_fresh(const char *base) {
  const char *n = base;
  while (i10_ss_has(&g_te_names, n)) {
    n = i10_fmt("%s_", n);
  }
  i10_ss_add(&g_te_names, n);
  return n;
}

// With the parameters fixed, m(P, f(..., X)) = m(P, X) + k for a
// nonzero integer k gives infinitely many distinct values by iteration.
static const char *te_growth_sort(const I10Term *lhs, const I10Term *rhs) {
  if (!lhs->nargs || rhs->nargs != 2 ||
      i10_sm_get(&g_ta_code, rhs->fun->name->base) != 1 + TA_INT * TA_NOPS + TA_SUM) {
    return NULL;
  }
  int number = ta_num_of(rhs->args[0]) ? 0 : 1;
  const TaNum   *k = ta_num_of(rhs->args[number]);
  const I10Term *m = rhs->args[1 - number];
  if (!k || k->s != TA_INT || !k->n || m->nargs != lhs->nargs || m->fun != lhs->fun) {
    return NULL;
  }
  int last = m->nargs - 1;
  const I10Name *x = m->args[last]->var;
  const I10Term *step = lhs->args[last];
  if (!x || !step->nargs || step->args[step->nargs - 1]->var != x) {
    return NULL;
  }
  for (int i = 0; i < last; i++) {
    if (!m->args[i]->var || m->args[i]->var == x || lhs->args[i]->var != m->args[i]->var) {
      return NULL;
    }
  }
  const char *sort = te_var_sort(x);
  const TeSym *constructor = te_sym_find(step->fun->name->base);
  if (!constructor || strcmp(constructor->res, sort) || !i10_ss_has(&g_te_sorts, sort)) {
    return NULL;
  }
  return sort;
}

static void te_growth_seeds(const I10Form *f, I10Vec *queue, I10StrSet *matched) {
  if (f->kind == I10F_ALL || f->kind == I10F_AND) {
    for (int i = 0; i < f->n; i++) {
      te_growth_seeds(f->k[i], queue, matched);
    }
  } else if (f->kind == I10F_LIT && !f->lit->neg && f->lit->a->eq) {
    const I10Atom *eq = f->lit->a;
    const char *sort = te_growth_sort(eq->l, eq->r);
    if (!sort) {
      sort = te_growth_sort(eq->r, eq->l);
    }
    if (sort) {
      te_note(queue, matched, sort);
    }
  }
}

// Require both inverse identities on the same pair of unary symbols.
// Mode 1 keeps only direct integer edges. Mode 2 follows the entire
// connected component after selection, independent of axiom order.
static int te_int_bijections(int mode) {
  if (!g_te_bad.n || !g_ta_theory[TA_INT] || i10_ss_has(&g_te_used_set, "$real") ||
      i10_ss_has(&g_te_used_set, "$rat")) {
    return 0;
  }
  I10StrMap pairs = {0}, heads = {0};
  typedef struct {
    const char *to;
    int         next;
  } Edge;
  Edge *edges = i10_alloc(((size_t)g_i10_inputs.n + 1) * sizeof *edges);
  int count = 0;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    const I10Form  *f  = in->f;
    if (in->conj || strcmp(in->role, "axiom") != 0 || f->kind != I10F_ALL || f->vs.n != 1 ||
        f->k[0]->kind != I10F_LIT || f->k[0]->lit->neg || !f->k[0]->lit->a->eq) {
      continue;
    }
    const I10Atom *eq = f->k[0]->lit->a;
    const I10Name *v = f->vs.v[0];
    const I10Term *a = eq->l->var == v ? eq->r : eq->r->var == v ? eq->l : NULL;
    if (!a || a->nargs != 1 || a->args[0]->nargs != 1 || a->args[0]->args[0]->var != v) {
      continue;
    }
    const TeSym *outer = te_sym_find(a->fun->name->base);
    const TeSym *inner = te_sym_find(a->args[0]->fun->name->base);
    if (!outer || !inner || outer->nargs != 1 || inner->nargs != 1) {
      continue;
    }
    const char *from = te_var_sort(v), *to = inner->res;
    int from_int = strcmp(from, "$int") == 0;
    int to_int   = strcmp(to, "$int") == 0;
    if (strcmp(from, to) == 0 || strcmp(inner->args[0], from) || strcmp(outer->args[0], to) ||
        strcmp(outer->res, from) || (!from_int && !i10_ss_has(&g_te_sorts, from)) ||
        (!to_int && !i10_ss_has(&g_te_sorts, to)) || (mode == 1 && !from_int && !to_int)) {
      continue;
    }
    int forward = strcmp(inner->name, outer->name) < 0;
    const char *a_name = forward ? inner->name : outer->name;
    const char *b_name = forward ? outer->name : inner->name;
    const char *key = i10_fmt("%zu:%s%s", strlen(a_name), a_name, b_name);
    int *mask = i10_sm_slot(&pairs, key);
    if (*mask == 3) {
      continue;
    }
    *mask |= forward ? 1 : 2;
    if (*mask == 3) {
      // Two distinct input equations pay for these two directed edges.
      int *head = i10_sm_slot(&heads, from);
      edges[++count] = (Edge){to, *head};
      *head = count;
      head = i10_sm_slot(&heads, to);
      edges[++count] = (Edge){from, *head};
      *head = count;
    }
  }
  I10Vec queue = {0};
  I10StrSet matched = {0};
  te_note(&queue, &matched, "$int");
  if (mode == 3) {
    for (int i = 0; i < g_i10_inputs.n; i++) {
      const I10Input *in = g_i10_inputs.v[i];
      if (!in->conj && !strcmp(in->role, "axiom")) {
        te_growth_seeds(in->f, &queue, &matched);
      }
    }
  }
  for (int i = 0; i < queue.n; i++) {
    for (int j = i10_sm_get(&heads, queue.v[i]); j; j = edges[j].next) {
      te_note(&queue, &matched, edges[j].to);
    }
  }
  I10Vec original = g_te_bad;
  g_te_bad = (I10Vec){0};
  g_te_bad_set = (I10StrSet){0};
  for (int i = 0; i < original.n; i++) {
    if (!i10_ss_has(&matched, original.v[i])) {
      te_note(&g_te_bad, &g_te_bad_set, original.v[i]);
    }
  }
  return original.n - g_te_bad.n;
}

static int te_native_sorts(void) {
  for (int i = 0; i < g_te_used.n; i++) {
    const char *s = (const char *)g_te_used.v[i];
    if (!te_theory_sort(s) && strcmp(s, "$o") != 0) {
      i10_push(&g_te_eq_sort, (void *)s);
      *i10_sm_slot(&g_te_eq_map, s) = g_te_eq_sort.n;
    }
  }
  if (g_te_eq_sort.n == 0) {
    return 0;
  }
  g_te_native_eq = (char **)calloc((size_t)g_te_eq_sort.n, sizeof(char *));
  if (g_te_native_eq == NULL) {
    i10_fail(I10_RC_INPUT, "out of memory");
  }
  g_te_native_neq = g_te_eq_sort.n;
  for (int i = 0; i < g_te_eq_sort.n; i++) {
    g_te_native_eq[i] = strdup(te_fresh(i10_fmt("thvm_eq_%d", i + 1)));
    if (g_te_native_eq[i] == NULL) {
      i10_fail(I10_RC_INPUT, "out of memory");
    }
  }
  return 1;
}

static void te_allocate_tags(void) {
  for (int i = 0; i < g_te_bad.n; i++) {
    const char *s = (const char *)g_te_bad.v[i];
    const char *base = (strcmp(s, "$i") == 0) ? "tag_i"
                       : te_word(s, 0) ? i10_fmt("tag_%s", s)
                                       : i10_fmt("tag_sort%d", i + 1);
    i10_push(&g_te_tagfn, (void *)te_fresh(base));
    *i10_sm_slot(&g_te_tag, s) = g_te_tagfn.n;
  }
}

// The axioms making every function of a nonmonotonic sort s a fixed point
// of tag_s; with no function of sort s, a fixed point exists.
static void te_put_tag_axioms(TpBuf *b, const char *s, const char *tag) {
  int k = 0;
  for (int i = 0; i < g_te_funs.n; i++) {
    const TeSym *f = (const TeSym *)g_te_funs.v[i];
    if (strcmp(f->res, s) != 0) {
      continue;
    }
    TpBuf app = {0};
    tp_buf_put(&app, "", 0);
    te_put_name(&app, f->name, 0);
    for (int j = 0; j < f->nargs; j++) {
      char v[24];
      snprintf(v, sizeof v, "%sX%d", (j == 0) ? "(" : ",", j + 1);
      tp_buf_put(&app, v, strlen(v));
    }
    if (f->nargs > 0) {
      tp_buf_put(&app, ")", 1);
    }
    const char *rec = te_fresh(i10_fmt("%s_%d", tag, ++k));
    prov_intro_note(rec, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", tag));
    tp_buf_put(b, "fof(", 4);
    te_put_name(b, rec, 1);
    tp_buf_put(b, ", axiom, ", 9);
    if (f->nargs > 0) {
      tp_buf_put(b, "! [", 3);
      for (int j = 0; j < f->nargs; j++) {
        char v[24];
        snprintf(v, sizeof v, "%sX%d", (j == 0) ? "" : ",", j + 1);
        tp_buf_put(b, v, strlen(v));
      }
      tp_buf_put(b, "] : ", 4);
    }
    int eq_ix = g_te_native ? *i10_sm_slot(&g_te_eq_map, s) : 0;
    const char *t = g_te_guards ? i10_fmt("%s(%s)).\n", tag, app.s)
                    : (eq_ix > 0) ? i10_fmt("%s(%s(%s),%s)).\n", g_te_native_eq[eq_ix - 1],
                                            tag, app.s, app.s)
                                  : i10_fmt("%s(%s) = %s).\n", tag, app.s, app.s);
    tp_buf_put(b, t, strlen(t));
    free(app.s);
  }
  if (k == 0) {
    const char *rec = te_fresh(i10_fmt("%s_1", tag));
    prov_intro_note(rec, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", tag));
    tp_buf_put(b, "fof(", 4);
    te_put_name(b, rec, 1);
    int eq_ix = g_te_native ? *i10_sm_slot(&g_te_eq_map, s) : 0;
    const char *t = g_te_guards ? i10_fmt(", axiom, ? [X] : %s(X)).\n", tag)
                    : (eq_ix > 0) ? i10_fmt(", axiom, ? [X] : %s(%s(X),X)).\n",
                                            g_te_native_eq[eq_ix - 1], tag)
                                  : i10_fmt(", axiom, ? [X] : %s(X) = X).\n", tag);
    tp_buf_put(b, t, strlen(t));
  }
}

// --- theory axioms and numeral facts ----------------------------------------

static const char *ta_name_num(int s, long long n) {
  TaNum x = {s, n, 1};
  return te_fofname(ta_num_term(&x)->fun->name->base);
}

static const char *ta_name_op(int s, int op) {
  return te_fofname(ta_op_fun(s, op, k_ta_op[op].arity)->name->base);
}

static void ta_put_record(TpBuf *b, const char *base, const char *body) {
  const char *rec = te_fresh(base);
  prov_intro_note(rec, "introduced(theory_axiom, [])");
  tp_buf_put(b, "fof(", 4);
  te_put_name(b, rec, 1);
  tp_buf_put(b, ", axiom, ", 9);
  tp_buf_put(b, body, strlen(body));
  tp_buf_put(b, ").\n", 3);
}

// The arithmetic schemas quantify over the numeric domain. In a
// polymorphic encoding that domain is the fixed points of tag(type, X).
static const char *ta_guard_schema(TpBuf *body, const char *text, const char *tag,
                                   const char *type) {
  const char *open = strchr(text, '[');
  const char *close = strchr(open, ']');
  tp_buf_put(body, text, (size_t)(close - text + 1));
  tp_buf_put(body, " : ((", 5);
  for (const char *v = open + 1; v < close;) {
    const char *end = v;
    while (end < close && *end != ',') {
      end++;
    }
    if (v != open + 1) {
      tp_buf_put(body, " & ", 3);
    }
    int n = (int)(end - v);
    const char *guard = i10_fmt("%s(%s,%.*s) = %.*s", tag, type, n, v, n, v);
    tp_buf_put(body, guard, strlen(guard));
    v = end + 1;
  }
  tp_buf_put(body, ") => (", 6);
  return tp_skip_blank(strchr(close, ':') + 1);
}

// Arithmetic theory axiom mode: 0 = all (default), 1 = order/successor only,
// 2 = none (ground evaluation only, Vampire -tha off). From TFA_AS_WRITTEN
// on, the input is read as Vampire reads it, with its theory clauses under
// theory_axioms=on, some and off.
enum { TFA_AS_WRITTEN = 3, TFA_AS_WRITTEN_SOME, TFA_AS_WRITTEN_NONE };
static int g_tfa_axiom_mode = 0;
static int g_ta_mode = 0;   // the mode of the translation under way (te_run)

static int ta_axiom_mode(void) {
#ifndef THVM_TPTP_EMBEDDED
  const char *e = getenv("THVM_TFA_AXIOMS");
  if (e != NULL && e[0] != '\0') {
    int v = atoi(e);
    if (v >= 0 && v <= TFA_AS_WRITTEN_NONE) {
      return v;
    }
  }
#endif
  return g_tfa_axiom_mode;
}

// The text of theory axiom ax over sort s, its symbols filled in.
static void ta_put_axiom(TpBuf *b, int s, const TaAxiom *ax, const TeArithmeticDomains *domains) {
  TpBuf body = {0};
  tp_buf_put(&body, "", 0);
  const char *text = ax->text;
  if (domains != NULL && domains->tag != NULL) {
    text = ta_guard_schema(&body, text, domains->tag, domains->type[s]);
  }
  for (const char *p = text; *p != '\0';) {
    if (*p != '{') {
      tp_buf_put(&body, p, 1);
      p++;
      continue;
    }
    const char *e = strchr(p, '}');
    size_t kl = (size_t)(e - p - 1);
    const char *nm = NULL;
    if (kl == 1 && (p[1] == '0' || p[1] == '1')) {
      nm = ta_name_num(s, p[1] - '0');
    }
    for (size_t k = 0; nm == NULL && k < sizeof k_ta_keys / sizeof k_ta_keys[0]; k++) {
      if (strlen(k_ta_keys[k].key) == kl && strncmp(k_ta_keys[k].key, p + 1, kl) == 0) {
        nm = ta_name_op(s, k_ta_keys[k].op);
      }
    }
    tp_buf_put(&body, nm, strlen(nm));
    p = e + 1;
  }
  if (domains != NULL && domains->tag != NULL) {
    tp_buf_put(&body, "))", 2);
  }
  ta_put_record(b, i10_fmt("%s_%s", k_ta_word[s], ax->name), body.s);
  free(body.s);
}

// Vampire pushes each theory clause in front of the units, so the last one
// added is the first unit of the problem.
static void ta_put_vampire_axioms(TpBuf *b) {
  int mode = g_ta_mode;
  for (int s = TA_NSORTS - 1; s >= 0 && mode != TFA_AS_WRITTEN_NONE; s--) {
    const int *h = g_ta_has[s];
    int integer = s == TA_INT;
    int div = integer && (h[TA_QE] || h[TA_RE] || h[TA_ABS]);
    int quot = !integer && h[TA_QUOT];
    int rounds = !integer && (h[TA_FLOOR] || h[TA_CEIL] || h[TA_TRUNC] || h[TA_ROUND]);
    int need[TA_VNEED_COUNT] = {
      [TA_VNEED_GROUP] = h[TA_SUM] || h[TA_NEG] || h[TA_LESS] || h[TA_PROD] || quot || rounds || div,
      [TA_VNEED_MUL] = h[TA_PROD] || quot || div || (s == TA_RAT && h[TA_ROUND]),
      [TA_VNEED_ABS] = div,
      [TA_VNEED_DIV] = div,
      [TA_VNEED_QUOT] = quot,
      [TA_VNEED_FLOOR] = !integer && (h[TA_FLOOR] || h[TA_ROUND]),
      [TA_VNEED_CEIL] = !integer && (h[TA_CEIL] || h[TA_ROUND]),
      [TA_VNEED_TRUNC] = !integer && h[TA_TRUNC],
    };
    need[TA_VNEED_INT] = integer && need[TA_VNEED_GROUP];
    for (int i = (int)(sizeof k_ta_vampire_axioms / sizeof k_ta_vampire_axioms[0]) - 1; i >= 0; i--) {
      const TaVampireAxiom *ax = &k_ta_vampire_axioms[i];
      if (need[ax->axiom.need] && (mode == TFA_AS_WRITTEN || ax->cheap)) {
        ta_put_axiom(b, s, &ax->axiom, NULL);
      }
    }
  }
}

static void ta_put_axioms(TpBuf *b, int s, const TeArithmeticDomains *domains) {
  int mode = g_ta_mode;
  if (mode == 2) {
    return;
  }
  const int *h = g_ta_has[s];
  int need[TA_NEED_ABS + 1];
  memset(need, 0, sizeof need);
  need[TA_NEED_ORDER] = 1;
  need[TA_NEED_INT] = (s == TA_INT);
  if (mode == 0) {
    need[TA_NEED_CORE] = 1;
    need[TA_NEED_QUOT] = h[TA_QUOT];
    need[TA_NEED_QE] = h[TA_QE] || h[TA_RE];
    need[TA_NEED_QT] = h[TA_QT] || h[TA_RT];
    need[TA_NEED_QF] = h[TA_QF] || h[TA_RF];
    need[TA_NEED_MUL] = h[TA_PROD] || need[TA_NEED_QUOT] || need[TA_NEED_QE] ||
                        need[TA_NEED_QT] || need[TA_NEED_QF];
    need[TA_NEED_FLOOR] = h[TA_FLOOR];
    need[TA_NEED_CEIL] = h[TA_CEIL];
    need[TA_NEED_TRUNC] = h[TA_TRUNC];
    need[TA_NEED_ABS] = h[TA_ABS];
  }
  for (size_t i = 0; i < sizeof k_ta_axioms / sizeof k_ta_axioms[0]; i++) {
    const TaAxiom *ax = &k_ta_axioms[i];
    if (!need[ax->need]) {
      continue;
    }
    ta_put_axiom(b, s, ax, domains);
  }
}

static void ta_put_arith_ranges(TpBuf *b, const TeArithmeticDomains *domains) {
  for (int i = 0; i < g_te_fof.cap; i++) {
    if (g_te_fof.key[i] == NULL || g_te_fof.val[i] == 0) {
      continue;
    }
    const char *internal = g_te_fof.key[i];
    const char *name = g_te_fofname.v[g_te_fof.val[i] - 1];
    const char *application = name;
    const char *quant = "";
    int sort;
    if (internal[0] == '\x01') {
      const TaNum *num = g_ta_numv.v[*i10_sm_slot(&g_ta_numix, internal) - 1];
      sort = num->s;
    } else {
      int code = *i10_sm_slot(&g_ta_code, internal) - 1;
      const TaOp *op = &k_ta_op[code % TA_NOPS];
      if (op->pred) {
        continue;
      }
      sort = ta_op_res(code % TA_NOPS, code / TA_NOPS);
      application = i10_fmt("%s(%s)", name, op->arity == 1 ? "X" : "X,Y");
      quant = op->arity == 1 ? "! [X] : " : "! [X,Y] : ";
    }
    const char *body = i10_fmt("%s%s(%s,%s) = %s", quant, domains->tag, domains->type[sort],
                               application, application);
    ta_put_record(b, i10_fmt("range_%s", name), body);
  }
}

static const char *ta_fofnum(const TaNum *x) {
  return te_fofname(ta_num_term(x)->fun->name->base);
}

static void ta_put_fact(TpBuf *b, int s, int *k, const char *body) {
  ta_put_record(b, i10_fmt("%s_value_%d", k_ta_word[s], ++*k), body);
}

static int ta_cmp_v(const void *a, const void *b) {
  return ta_cmp(*(const TaNum *const *)a, *(const TaNum *const *)b);
}

static int ta_in(const I10StrSet *set, const TaNum *x) {
  return i10_ss_has(set, ta_num_term(x)->fun->name->base);
}

// Facts about the numerals of theory sort s: those the formulas hold, 0, 1
// and their negations, in their order, with the successor of each that has
// one among them and the negation of each positive one; for up to 16
// numerals, every sum (and product) among them.
static void ta_put_facts(TpBuf *b, int s) {
  I10Vec ns = {NULL, 0, 0};
  I10StrSet set = {NULL, 0, 0};
  TaNum base[2] = {{s, 0, 1}, {s, 1, 1}};
  for (int pass = 0; pass < 3; pass++) {
    int n0 = ns.n;
    int m = (pass == 0) ? 2 : (pass == 1) ? g_ta_present[s].n : n0;
    for (int i = 0; i < m; i++) {
      TaNum x = (pass == 0) ? base[i] : *(const TaNum *)((pass == 1) ? g_ta_present[s].v[i] : ns.v[i]);
      if (pass == 2 && !ta_eval(TA_NEG, s, &x, &x)) {
        continue;
      }
      const char *nm = ta_num_term(&x)->fun->name->base;
      if (!i10_ss_has(&set, nm)) {
        i10_ss_add(&set, nm);
        i10_push(&ns, g_ta_numv.v[*i10_sm_slot(&g_ta_numix, nm) - 1]);
      }
    }
    if (pass == 1 && s == TA_INT && g_ta_present[s].n > 0 && g_ta_present[s].n <= 6) {
      if (g_ta_has[s][TA_PROD] && ns.n < 8) {
        TaNum two = {s, 2, 1};
        const char *nm = ta_num_term(&two)->fun->name->base;
        if (!i10_ss_has(&set, nm)) {
          i10_ss_add(&set, nm);
          i10_push(&ns, g_ta_numv.v[*i10_sm_slot(&g_ta_numix, nm) - 1]);
        }
      }
      qsort(ns.v, (size_t)ns.n, sizeof(void *), ta_cmp_v);
      int n_orig = ns.n;
      for (int i = 0; i + 1 < n_orig && ns.n < 8; i++) {
        const TaNum *a = (const TaNum *)ns.v[i];
        const TaNum *c = (const TaNum *)ns.v[i + 1];
        if (a->d == 1 && c->d == 1 && c->n > a->n + 1 && c->n - a->n <= 4) {
          for (long long v = a->n + 1; v < c->n && ns.n < 8; v++) {
            TaNum mid = {s, v, 1};
            const char *nm = ta_num_term(&mid)->fun->name->base;
            if (!i10_ss_has(&set, nm)) {
              i10_ss_add(&set, nm);
              i10_push(&ns, g_ta_numv.v[*i10_sm_slot(&g_ta_numix, nm) - 1]);
            }
          }
        }
      }
    }
  }
  qsort(ns.v, (size_t)ns.n, sizeof(void *), ta_cmp_v);
  const char *lt = ta_name_op(s, TA_LESS), *sum = ta_name_op(s, TA_SUM), *neg = ta_name_op(s, TA_NEG);
  const TaNum one = {s, 1, 1};
  int         k   = 0;
  for (int i = 0; i < ns.n; i++) {
    const TaNum *x  = (const TaNum *)ns.v[i];
    const char  *xn = ta_fofnum(x);
    TaNum        y;
    if (i + 1 < ns.n) {
      ta_put_fact(b, s, &k, i10_fmt("%s(%s,%s)", lt, xn, ta_fofnum(ns.v[i + 1])));
    }
    if (x->n != 0 && ta_eval(TA_SUM, s, (TaNum[]){*x, one}, &y) && ta_in(&set, &y)) {
      ta_put_fact(b, s, &k, i10_fmt("%s(%s,%s) = %s", sum, xn, ta_name_num(s, 1), ta_fofnum(&y)));
    }
    if (x->n > 0 && ta_eval(TA_NEG, s, x, &y)) {
      ta_put_fact(b, s, &k, i10_fmt("%s(%s) = %s", neg, xn, ta_fofnum(&y)));
    }
  }
  if (ns.n > 16) {
    return;
  }
  for (int op = 0; op < 2; op++) {
    if (op == 1 && !g_ta_has[s][TA_PROD]) {
      continue;
    }
    const char *f = (op == 0) ? sum : ta_name_op(s, TA_PROD);
    for (int i = 0; i < ns.n; i++) {
      for (int j = i; j < ns.n; j++) {
        TaNum a[2] = {*(const TaNum *)ns.v[i], *(const TaNum *)ns.v[j]}, y;
        if (a[0].n == 0 || a[1].n == 0 || ta_cmp(&a[0], &one) == 0 || ta_cmp(&a[1], &one) == 0 ||
            !ta_eval((op == 0) ? TA_SUM : TA_PROD, s, a, &y) || !ta_in(&set, &y)) {
          continue;
        }
        ta_put_fact(b, s, &k, i10_fmt("%s(%s,%s) = %s", f, ta_fofnum(&a[0]), ta_fofnum(&a[1]),
                                      ta_fofnum(&y)));
      }
    }
  }
}

static void ta_put_distinct_facts(TpBuf *b, int s) {
  I10Vec ns = {NULL, 0, 0};
  I10StrSet set = {NULL, 0, 0};
  TaNum base[2] = {{s, 0, 1}, {s, 1, 1}};
  for (int pass = 0; pass < 2; pass++) {
    int m = (pass == 0) ? 2 : g_ta_present[s].n;
    for (int i = 0; i < m; i++) {
      TaNum x = (pass == 0) ? base[i] : *(const TaNum *)g_ta_present[s].v[i];
      const char *nm = ta_num_term(&x)->fun->name->base;
      if (!i10_ss_has(&set, nm)) {
        i10_ss_add(&set, nm);
        i10_push(&ns, g_ta_numv.v[*i10_sm_slot(&g_ta_numix, nm) - 1]);
      }
    }
  }
  qsort(ns.v, (size_t)ns.n, sizeof(void *), ta_cmp_v);
  int k = 0;
  int lim = (ns.n < 16) ? ns.n : 16;
  for (int i = 0; i < lim; i++) {
    for (int j = i + 1; j < lim; j++) {
      ta_put_fact(b, s, &k, i10_fmt("%s != %s", ta_fofnum(ns.v[i]), ta_fofnum(ns.v[j])));
    }
  }
}

// The records written so far, each at the start of a line.
static u32 te_records(const TpBuf *b) {
  u32 n = 0u;
  for (const char *p = b->s; p != NULL && *p != '\0'; p = strchr(p, '\n')) {
    p += *p == '\n';
    n += strncmp(p, "fof(", 4u) == 0;
  }
  return n;
}

// The marks of the included records follow the formulas into the text written,
// whose formula records start at number first; every record the translation
// adds belongs to the problem, as Vampire's theory axioms do.
static void te_carry_included(u32 first) {
  if (!g_tp_has_inc) {
    return;
  }
  u32 n = te_records(&g_te_out), k = first;
  u8 *marks = (u32)g_i10_seq == g_tp_nrec_main ? (u8 *)malloc((size_t)n + 1u) : NULL;
  if (marks != NULL) {
    memset(marks, 1, (size_t)n + 1u);
    for (int i = 0; i < g_i10_inputs.n; i++) {
      const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
      if (in->conj || !i10_is_true(in->f) || g_ta_as_written) {
        marks[k++] = in->seq == 0 ? 1u : g_tp_rec_in_main[in->seq - 1];
      }
    }
  }
  free(g_tp_rec_in_main);
  g_tp_rec_in_main = marks;
  g_tp_nrec_main = marks != NULL ? n : 0u;
  g_tp_has_inc = marks != NULL;
}

// The caller drops true axioms before numbering the emitted records.
static void te_put_const(TpBuf *b, const I10Input *in, const char *role) {
  tp_buf_put(b, "fof(", 4);
  te_put_name(b, in->tag, 1);
  const char *t = i10_fmt(", %s, %s).\n", role, i10_is_true(in->f) ? "$true" : "$false");
  tp_buf_put(b, t, strlen(t));
}

static void tf_run(int *record_end);
static I10Form *tf_sub_form(I10Form *f, const I10Name *p, I10Term *r);
static I10Form *ta_rw(const I10Form *f);
static const char *tc_num(const TaNum *x);                  // tff_cert.c
static char *tc_witness_proof(const I10Form *conj, const I10Form *inst, const char *binds, const char *src);
static void tf1_run(FofRelevance relevance, TeArithmeticDomains *domains);
static u8 *tff_select_relevance(FofRelevance relevance);
static void tr_apply(void);
static void tn_record(I10Input *in);
static int tn_normalize(I10Input *in);
static void tv_reset(void);
static void tv_setup(void);
static void tv_record(I10Input *in, int norm);
static int  tv_refute_axioms(void);

static void te_keep_records(const u8 *keep, const int *ends, int count) {
  int to = 0;
  for (int i = 0, from = 0; i < count; i++) {
    // Keep different premise sets apart in the arithmetic failure memo.
    g_te_text = (g_te_text ^ keep[i]) * 1099511628211ull;
    if (keep[i]) {
      for (int j = from; j < ends[i]; j++) {
        g_i10_inputs.v[to++] = g_i10_inputs.v[j];
      }
    } else {
      g_cli_relevance_pruned = 1;
    }
    from = ends[i];
  }
  // The shared Boolean axioms follow the original records and their definitions.
  for (int j = count == 0 ? 0 : ends[count - 1]; j < g_i10_inputs.n; j++) {
    g_i10_inputs.v[to++] = g_i10_inputs.v[j];
  }
  g_i10_inputs.n = to;
}

// --- exact pure-arithmetic countermodel search ------------------------------
// When a monotyped TFA problem uses only arithmetic operations, numerals,
// 0-arity arithmetic constants, and an existential witness prefix (existential
// quantifiers in axioms, universal quantifiers in the conjecture), an exact
// evaluation over (Z, Q, R) that makes every axiom true and the conjecture
// false with zero undefined operations is a sound model.

enum { TA_CM_MAX_VARS = 16, TA_CM_MAX_FORMS = 256, TA_CM_MAX_POOL = 64, TA_CM_ROOTS = 64, TA_CM_SOLVES = 256 };

typedef struct TaCm {
  int         nvars;
  int         var_is_const[TA_CM_MAX_VARS];
  long long   var_id[TA_CM_MAX_VARS];
  I10Name    *var_nm[TA_CM_MAX_VARS];
  const char *var_name[TA_CM_MAX_VARS];
  int         var_sort[TA_CM_MAX_VARS];
  TaNum       val[TA_CM_MAX_VARS];
  int         nforms;
  const I10Form *forms[TA_CM_MAX_FORMS];
  int         want[TA_CM_MAX_FORMS];
  int         nnums[TA_NSORTS];
  TaNum       nums[TA_NSORTS][TA_CM_MAX_POOL];
  int         nsolves;
} TaCm;

static int ta_cm_add_pool(TaCm *cm, int s, TaNum x) {
  if (cm->nnums[s] >= TA_CM_MAX_POOL) {
    return 0;
  }
  x.s = s;
  for (int i = 0; i < cm->nnums[s]; i++) {
    if (cm->nums[s][i].n == x.n && cm->nums[s][i].d == x.d) {
      return 0;
    }
  }
  cm->nums[s][cm->nnums[s]++] = x;
  return 1;
}

static void ta_cm_note_num(TaCm *cm, TaNum x) {
  int s = x.s;
  ta_cm_add_pool(cm, s, x);
  TaNum one = {s, 1, 1}, two = {s, 2, 1}, t, pair[2];
  pair[0] = x;
  pair[1] = one;
  if (ta_eval(TA_SUM, s, pair, &t)) {
    ta_cm_add_pool(cm, s, t);
  }
  if (ta_eval(TA_DIFF, s, pair, &t)) {
    ta_cm_add_pool(cm, s, t);
  }
  if (ta_eval(TA_NEG, s, &x, &t)) {
    ta_cm_add_pool(cm, s, t);
  }
  pair[1] = two;
  if (ta_eval(TA_PROD, s, pair, &t)) {
    ta_cm_add_pool(cm, s, t);
  }
  if (s != TA_INT) {
    if (ta_eval(TA_QUOT, s, pair, &t)) {
      ta_cm_add_pool(cm, s, t);
    }
  } else if ((x.n & 1LL) == 0LL) {
    if (ta_make(TA_INT, x.n / 2LL, 1, &t)) {
      ta_cm_add_pool(cm, TA_INT, t);
    }
  }
}

static int ta_cm_find_var(const TaCm *cm, long long id) {
  for (int i = 0; i < cm->nvars; i++) {
    if (!cm->var_is_const[i] && cm->var_id[i] == id) {
      return i;
    }
  }
  return -1;
}

static int ta_cm_find_const(const TaCm *cm, const char *name) {
  for (int i = 0; i < cm->nvars; i++) {
    if (cm->var_is_const[i] && strcmp(cm->var_name[i], name) == 0) {
      return i;
    }
  }
  return -1;
}

static int ta_cm_eval_ground(const I10Term *t, TaNum *out) {
  if (t->var != NULL) {
    return 0;
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    return ta_parse(name + 1, out);
  }
  if (name[0] != '\x03') {
    return 0;
  }
  int op = ta_op_ix(name + 1);
  if (op < 0 || k_ta_op[op].pred || t->nargs < 1 || t->nargs > 2) {
    return 0;
  }
  TaNum v[2];
  for (int i = 0; i < t->nargs; i++) {
    if (!ta_cm_eval_ground(t->args[i], &v[i])) {
      return 0;
    }
  }
  return ta_eval(op, v[0].s, v, out);
}

static int ta_cm_scan_term(TaCm *cm, const I10Term *t) {
  if (t->var != NULL) {
    return ta_cm_find_var(cm, t->var->id) >= 0;
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    TaNum x;
    if (!ta_parse(name + 1, &x)) {
      return 0;
    }
    ta_cm_note_num(cm, x);
    return 1;
  }
  if (name[0] == '\x03') {
    int op = ta_op_ix(name + 1);
    if (op < 0 || (op == TA_DISTINCT && t->nargs > 32)) {
      return 0;
    }
    for (int i = 0; i < t->nargs; i++) {
      if (!ta_cm_scan_term(cm, t->args[i])) {
        return 0;
      }
    }
    if (!k_ta_op[op].pred) {
      TaNum gv;
      if (ta_cm_eval_ground(t, &gv)) {
        ta_cm_note_num(cm, gv);
      }
    }
    return 1;
  }
  if (t->nargs != 0 || t->fun->pred) {
    return 0;
  }
  const TeSym *sym = te_sym_find(name);
  if (sym == NULL) {
    return 0;
  }
  int s = ta_sort_ix(sym->res);
  if (s < 0) {
    return 0;
  }
  if (ta_cm_find_const(cm, name) < 0) {
    if (cm->nvars >= TA_CM_MAX_VARS) {
      return 0;
    }
    int k = cm->nvars++;
    cm->var_is_const[k] = 1;
    cm->var_name[k] = name;
    cm->var_sort[k] = s;
  }
  return 1;
}

static int ta_cm_scan_qf(TaCm *cm, const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      if (a->eq) {
        return ta_cm_scan_term(cm, a->l) && ta_cm_scan_term(cm, a->r);
      }
      if (a->l->var != NULL || a->l->fun->name->base[0] != '\x03') {
        return 0;
      }
      return ta_cm_scan_term(cm, a->l);
    }
    case I10F_NOT:
    case I10F_AND:
    case I10F_OR:
    case I10F_EQUIV:
    case I10F_CONN:
      for (int i = 0; i < f->n; i++) {
        if (!ta_cm_scan_qf(cm, f->k[i])) {
          return 0;
        }
      }
      return 1;
    default:
      return 0;
  }
}

static int ta_cm_strip(TaCm *cm, const I10Form *f, int want) {
  switch (f->kind) {
    case I10F_ALL:
      if (want != 0) {
        return 0;
      }
      for (int i = 0; i < f->vs.n; i++) {
        int s = ta_sort_ix(te_var_sort(f->vs.v[i]));
        if (s < 0 || ta_cm_find_var(cm, f->vs.v[i]->id) >= 0 || cm->nvars >= TA_CM_MAX_VARS) {
          return 0;
        }
        int k = cm->nvars++;
        cm->var_is_const[k] = 0;
        cm->var_id[k] = f->vs.v[i]->id;
        cm->var_nm[k] = f->vs.v[i];
        cm->var_sort[k] = s;
      }
      return ta_cm_strip(cm, f->k[0], 0);
    case I10F_EX:
      if (want != 1) {
        return 0;
      }
      for (int i = 0; i < f->vs.n; i++) {
        int s = ta_sort_ix(te_var_sort(f->vs.v[i]));
        if (s < 0 || ta_cm_find_var(cm, f->vs.v[i]->id) >= 0 || cm->nvars >= TA_CM_MAX_VARS) {
          return 0;
        }
        int k = cm->nvars++;
        cm->var_is_const[k] = 0;
        cm->var_id[k] = f->vs.v[i]->id;
        cm->var_nm[k] = f->vs.v[i];
        cm->var_sort[k] = s;
      }
      return ta_cm_strip(cm, f->k[0], 1);
    case I10F_NOT:
      return ta_cm_strip(cm, f->k[0], want ^ 1);
    case I10F_AND:
      if (want == 1 && f->n > 0) {
        for (int i = 0; i < f->n; i++) {
          if (!ta_cm_strip(cm, f->k[i], 1)) {
            return 0;
          }
        }
        return 1;
      }
      break;
    case I10F_OR:
      if (want == 0 && f->n > 0) {
        for (int i = 0; i < f->n; i++) {
          if (!ta_cm_strip(cm, f->k[i], 0)) {
            return 0;
          }
        }
        return 1;
      }
      break;
    case I10F_CONN:
      if (want == 0 && f->conn == I10C_IMPLIES) {
        return ta_cm_strip(cm, f->k[0], 1) && ta_cm_strip(cm, f->k[1], 0);
      }
      if (want == 0 && f->conn == I10C_FOLLOWS) {
        return ta_cm_strip(cm, f->k[1], 1) && ta_cm_strip(cm, f->k[0], 0);
      }
      break;
    default:
      break;
  }
  if (cm->nforms >= TA_CM_MAX_FORMS || !ta_cm_scan_qf(cm, f)) {
    return 0;
  }
  cm->forms[cm->nforms] = f;
  cm->want[cm->nforms] = want;
  cm->nforms++;
  return 1;
}

static int ta_cm_eval_term(const TaCm *cm, const I10Term *t, TaNum *out) {
  if (t->var != NULL) {
    int k = ta_cm_find_var(cm, t->var->id);
    if (k < 0) {
      return 0;
    }
    *out = cm->val[k];
    return 1;
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    return ta_parse(name + 1, out);
  }
  if (name[0] != '\x03') {
    int k = ta_cm_find_const(cm, name);
    if (k < 0) {
      return 0;
    }
    *out = cm->val[k];
    return 1;
  }
  int op = ta_op_ix(name + 1);
  TaNum v[2];
  for (int i = 0; i < t->nargs; i++) {
    if (!ta_cm_eval_term(cm, t->args[i], &v[i])) {
      return 0;
    }
  }
  if (!ta_eval(op, v[0].s, v, out)) {
    return 0;
  }
  if (ta_abs(out->n) > TA_I128_LIM || out->d > TA_I128_LIM) {
    return 0;
  }
  return 1;
}

// Kleene 3-valued evaluation: 0=false, 1=true, -1=unknown (e.g. div-by-zero).
static int ta_cm_eval_form(const TaCm *cm, const I10Form *f) {
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      int r;
      if (a->eq) {
        TaNum lv, rv;
        if (!ta_cm_eval_term(cm, a->l, &lv) || !ta_cm_eval_term(cm, a->r, &rv)) {
          return -1;
        }
        r = (ta_cmp(&lv, &rv) == 0) ? 1 : 0;
      } else {
        const I10Term *p = a->l;
        int op = ta_op_ix(p->fun->name->base + 1);
        if (op == TA_DISTINCT) {
          TaNum v[32];
          for (int i = 0; i < p->nargs; i++) {
            if (!ta_cm_eval_term(cm, p->args[i], &v[i])) {
              return -1;
            }
          }
          r = 1;
          for (int i = 0; i < p->nargs && r; i++) {
            for (int j = i + 1; j < p->nargs; j++) {
              if (ta_cmp(&v[i], &v[j]) == 0) {
                r = 0;
                break;
              }
            }
          }
        } else {
          TaNum v[2];
          for (int i = 0; i < p->nargs; i++) {
            if (!ta_cm_eval_term(cm, p->args[i], &v[i])) {
              return -1;
            }
          }
          r = ta_decide(op, v);
          if (r < 0) {
            return -1;
          }
        }
      }
      return f->lit->neg ? (r ^ 1) : r;
    }
    case I10F_NOT: {
      int x = ta_cm_eval_form(cm, f->k[0]);
      return (x < 0) ? -1 : (x ^ 1);
    }
    case I10F_AND: {
      int unk = 0;
      for (int i = 0; i < f->n; i++) {
        int x = ta_cm_eval_form(cm, f->k[i]);
        if (x == 0) {
          return 0;
        }
        if (x < 0) {
          unk = 1;
        }
      }
      return unk ? -1 : 1;
    }
    case I10F_OR: {
      int unk = 0;
      for (int i = 0; i < f->n; i++) {
        int x = ta_cm_eval_form(cm, f->k[i]);
        if (x == 1) {
          return 1;
        }
        if (x < 0) {
          unk = 1;
        }
      }
      return unk ? -1 : 0;
    }
    case I10F_EQUIV: {
      int a = ta_cm_eval_form(cm, f->k[0]);
      int b = ta_cm_eval_form(cm, f->k[1]);
      return (a < 0 || b < 0) ? -1 : (a == b ? 1 : 0);
    }
    case I10F_CONN: {
      int a = ta_cm_eval_form(cm, f->k[0]);
      int b = ta_cm_eval_form(cm, f->k[1]);
      switch (f->conn) {
        case I10C_IMPLIES:
          if (a == 0 || b == 1) {
            return 1;
          }
          return (a < 0 || b < 0) ? -1 : 0;
        case I10C_FOLLOWS:
          if (b == 0 || a == 1) {
            return 1;
          }
          return (a < 0 || b < 0) ? -1 : 0;
        case I10C_XOR:
          return (a < 0 || b < 0) ? -1 : (a != b ? 1 : 0);
        case I10C_NOR:
          if (a == 1 || b == 1) {
            return 0;
          }
          return (a < 0 || b < 0) ? -1 : 1;
        default: // I10C_NAND
          if (a == 0 || b == 0) {
            return 1;
          }
          return (a < 0 || b < 0) ? -1 : 0;
      }
    }
    default:
      return -1;
  }
}

static int ta_cm_holds(const TaCm *cm) {
  for (int i = 0; i < cm->nforms; i++) {
    if (ta_cm_eval_form(cm, cm->forms[i]) != cm->want[i]) {
      return 0;
    }
  }
  return 1;
}

static int ta_cm_role_ok(const char *role, int conj) {
  if (conj) {
    return strcmp(role, "conjecture") == 0 || strcmp(role, "question") == 0;
  }
  return strcmp(role, "axiom") == 0 || strcmp(role, "hypothesis") == 0 ||
         strcmp(role, "definition") == 0 || strcmp(role, "assumption") == 0 ||
         strcmp(role, "lemma") == 0 || strcmp(role, "theorem") == 0 ||
         strcmp(role, "plain") == 0;
}

static void ta_cm_atoms(const I10Form *f, const I10Atom **as, int *na) {
  switch (f->kind) {
    case I10F_LIT:
      if (*na < TA_CM_ROOTS) {
        as[(*na)++] = f->lit->a;
      }
      return;
    case I10F_NOT:
      ta_cm_atoms(f->k[0], as, na);
      return;
    case I10F_AND:
    case I10F_OR:
      for (int i = 0; i < f->n; i++) {
        ta_cm_atoms(f->k[i], as, na);
      }
      return;
    case I10F_EQUIV:
    case I10F_CONN:
      ta_cm_atoms(f->k[0], as, na);
      ta_cm_atoms(f->k[1], as, na);
      return;
    default:
      return;
  }
}

// The root of l - r in the last variable, when the other variables' values
// make it linear there (checked at 0, 1 and 2) with a nonzero slope.
static int ta_cm_root(TaCm *cm, const I10Term *l, const I10Term *r, TaNum *root) {
  int   k = cm->nvars - 1;
  TaNum g[3];
  for (int x = 0; x < 3; x++) {
    TaNum lr[2];
    if (!ta_make(cm->var_sort[k], x, 1, &cm->val[k]) || !ta_cm_eval_term(cm, l, &lr[0]) ||
        !ta_cm_eval_term(cm, r, &lr[1]) || !ta_eval(TA_DIFF, TA_RAT, lr, &g[x])) {
      return 0;
    }
  }
  TaNum d[2], q[2];
  if (!ta_eval(TA_DIFF, TA_RAT, (TaNum[]){g[1], g[0]}, &d[0]) ||
      !ta_eval(TA_DIFF, TA_RAT, (TaNum[]){g[2], g[1]}, &d[1]) || ta_cmp(&d[0], &d[1]) != 0 || d[0].n == 0) {
    return 0;
  }
  q[1] = d[0];
  return ta_eval(TA_NEG, TA_RAT, &g[0], &q[0]) && ta_eval(TA_QUOT, TA_RAT, q, root);
}

// A value of the last variable that makes every form as wanted, among the
// roots of its literals' sides with the other variables fixed: a literal
// linear in it keeps its truth between two roots, so the roots, the points
// between and beyond them (for an integer, the integers next to each root)
// meet every way of satisfying such literals. Each value is checked whole,
// so a literal that is not linear only costs candidates.
static int ta_cm_solve_last(TaCm *cm) {
  if (cm->nvars == 0 || cm->nsolves++ >= TA_CM_SOLVES) {
    return 0;
  }
  const I10Atom *as[TA_CM_ROOTS];
  TaNum          roots[TA_CM_ROOTS];
  int            na = 0, nr = 0, k = cm->nvars - 1, s = cm->var_sort[k];
  for (int i = 0; i < cm->nforms; i++) {
    ta_cm_atoms(cm->forms[i], as, &na);
  }
  for (int i = 0; i < na; i++) {
    const I10Term *l = as[i]->l, *r = as[i]->r;
    if (!as[i]->eq) {
      int op = ta_op_ix(l->fun->name->base + 1);
      if (op < TA_LESS || op > TA_GREATEREQ || l->nargs != 2) {
        continue;
      }
      r = l->args[1];
      l = l->args[0];
    }
    TaNum x;
    if (!ta_cm_root(cm, l, r, &x)) {
      continue;
    }
    int j = nr;
    while (j > 0 && ta_cmp(&roots[j - 1], &x) > 0) {
      j--;
    }
    if (j > 0 && ta_cmp(&roots[j - 1], &x) == 0) {
      continue;
    }
    memmove(&roots[j + 1], &roots[j], sizeof(TaNum) * (size_t)(nr - j));
    roots[j] = x;
    nr++;
  }
  TaNum one = {TA_RAT, 1, 1}, two = {TA_RAT, 2, 1};
  for (int i = 0; i < nr; i++) {
    if (s == TA_INT) {
      ta_i128 f = roots[i].n / roots[i].d - ((roots[i].n % roots[i].d) < 0);
      for (ta_i128 v = f - 1; v <= f + 2; v++) {
        if (ta_make(TA_INT, v, 1, &cm->val[k]) && ta_cm_holds(cm)) {
          return 1;
        }
      }
      continue;
    }
    TaNum c[4];
    int   nc = 0;
    c[nc++] = roots[i];
    if (i + 1 < nr) {
      TaNum sum;
      nc += ta_eval(TA_SUM, TA_RAT, (TaNum[]){roots[i], roots[i + 1]}, &sum) &&
            ta_eval(TA_QUOT, TA_RAT, (TaNum[]){sum, two}, &c[nc]);
    }
    if (i == 0) {
      nc += ta_eval(TA_DIFF, TA_RAT, (TaNum[]){roots[i], one}, &c[nc]);
    }
    if (i + 1 == nr) {
      nc += ta_eval(TA_SUM, TA_RAT, (TaNum[]){roots[i], one}, &c[nc]);
    }
    for (int j = 0; j < nc; j++) {
      cm->val[k]   = c[j];
      cm->val[k].s = s;
      if (ta_cm_holds(cm)) {
        return 1;
      }
    }
  }
  return 0;
}

static int ta_cm_grid(TaCm *cm, int depth, int limit) {
  if (depth == cm->nvars) {
    return ta_cm_holds(cm);
  }
  int s = cm->var_sort[depth];
  int n = cm->nnums[s] < limit ? cm->nnums[s] : limit;
  for (int i = 0; i < n; i++) {
    cm->val[depth] = cm->nums[s][i];
    if (ta_cm_grid(cm, depth + 1, limit)) {
      return 1;
    }
  }
  return depth == cm->nvars - 1 && ta_cm_solve_last(cm);
}

static int ta_find_countermodel(void) {
  if (g_i10_inputs.n == 0) {
    return 0;
  }
  TaCm cm;
  memset(&cm, 0, sizeof cm);
  static const long long k_seed_ints[] = {0, 1, -1, 2, -2, 3, -3};
  for (int s = 0; s < TA_NSORTS; s++) {
    for (size_t i = 0; i < sizeof k_seed_ints / sizeof k_seed_ints[0]; i++) {
      ta_cm_add_pool(&cm, s, (TaNum){s, k_seed_ints[i], 1});
    }
  }
  int n_conj = 0;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    if (!ta_cm_role_ok(in->role, in->conj)) {
      return 0;
    }
    if (in->conj) {
      n_conj++;
      if (n_conj > 1) {
        return 0;
      }
    }
    if (!ta_cm_strip(&cm, in->f, in->conj ? 0 : 1)) {
      return 0;
    }
  }
  static const long long k_more_ints[] = {4, -4, 5, -5, 6, -6, 7, -7, 8, -8, 10, -10, 12, -12, 16, -16, 100, -100};
  static const long long k_fracs[][2] = {{1, 2}, {-1, 2}, {1, 3}, {-1, 3}, {2, 3}, {-2, 3}, {3, 2}, {-3, 2}, {1, 4}, {-1, 4}};
  for (int s = 0; s < TA_NSORTS; s++) {
    for (size_t i = 0; i < sizeof k_more_ints / sizeof k_more_ints[0]; i++) {
      ta_cm_add_pool(&cm, s, (TaNum){s, k_more_ints[i], 1});
    }
    if (s != TA_INT) {
      for (size_t i = 0; i < sizeof k_fracs / sizeof k_fracs[0]; i++) {
        ta_cm_add_pool(&cm, s, (TaNum){s, k_fracs[i][0], k_fracs[i][1]});
      }
    }
  }
  int found = 0;
  if (cm.nvars == 0) {
    found = ta_cm_holds(&cm);
  } else if (cm.nvars == 1) {
    found = ta_cm_grid(&cm, 0, TA_CM_MAX_POOL);
  } else if (cm.nvars == 2) {
    found = ta_cm_grid(&cm, 0, 40);
  } else if (cm.nvars == 3) {
    found = ta_cm_grid(&cm, 0, 14);
  } else if (cm.nvars == 4) {
    found = ta_cm_grid(&cm, 0, 7);
  }
  if (!found && cm.nvars >= 1) {
    u64 rng = 0x9e3779b97f4a7c15ull ^ g_te_text;
    for (int trial = 0; trial < 8192; trial++) {
      for (int k = 0; k < cm.nvars; k++) {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        int s = cm.var_sort[k];
        if ((rng & 7u) == 0u) {
          long long num = (long long)(rng % 101u) - 50LL;
          long long den = (s == TA_INT) ? 1LL : (long long)((rng >> 8) % 6u) + 1LL;
          ta_make(s, num, den, &cm.val[k]);
        } else {
          cm.val[k] = cm.nums[s][rng % (u64)cm.nnums[s]];
        }
      }
      if (ta_cm_holds(&cm)) {
        found = 1;
        break;
      }
    }
  }
  return found ? (n_conj > 0 ? 2 : 1) : 0;
}

// Prove pure-arithmetic existential conjectures ? [X1..Xk] : phi(X1..Xk)
// directly by finding an exact 128-bit arithmetic witness (w1..wk) that makes
// phi evaluate to true with zero undefined operations.
static void ta_prove_existentials(void) {
  static const long long k_seed_ints[] = {0, 1, -1, 2, -2, 3, -3, 4, -4, 5, -5, 6, -6, 7, -7, 8, -8, 10, -10, 12, -12, 16, -16, 100, -100};
  static const long long k_fracs[][2] = {{1, 2}, {-1, 2}, {1, 3}, {-1, 3}, {2, 3}, {-2, 3}, {3, 2}, {-3, 2}, {1, 4}, {-1, 4}};
  for (int i = 0; i < g_i10_inputs.n; i++) {
    I10Input *in = (I10Input *)g_i10_inputs.v[i];
    if (!in->conj || ta_const(in->f)) {
      continue;
    }
    if (strcmp(in->role, "conjecture") != 0 && strcmp(in->role, "question") != 0) {
      continue;
    }
    TaCm cm;
    memset(&cm, 0, sizeof cm);
    if (!ta_cm_strip(&cm, in->f, 1) || cm.nvars <= 0) {
      continue;
    }
    int has_const = 0;
    for (int k = 0; k < cm.nvars; k++) {
      if (cm.var_is_const[k]) {
        has_const = 1;
        break;
      }
    }
    if (has_const) {
      continue;
    }
    for (int s = 0; s < TA_NSORTS; s++) {
      for (size_t j = 0; j < sizeof k_seed_ints / sizeof k_seed_ints[0]; j++) {
        ta_cm_add_pool(&cm, s, (TaNum){s, k_seed_ints[j], 1});
      }
      if (s != TA_INT) {
        for (size_t j = 0; j < sizeof k_fracs / sizeof k_fracs[0]; j++) {
          ta_cm_add_pool(&cm, s, (TaNum){s, k_fracs[j][0], k_fracs[j][1]});
        }
      }
    }
    int found = 0;
    if (cm.nvars == 1) {
      found = ta_cm_grid(&cm, 0, TA_CM_MAX_POOL);
    } else if (cm.nvars == 2) {
      found = ta_cm_grid(&cm, 0, 40);
    } else if (cm.nvars == 3) {
      found = ta_cm_grid(&cm, 0, 14);
    } else if (cm.nvars == 4) {
      found = ta_cm_grid(&cm, 0, 7);
    }
    if (!found) {
      u64 rng = 0x517cc1b727220a95ull ^ g_te_text;
      for (int trial = 0; trial < 4096; trial++) {
        for (int k = 0; k < cm.nvars; k++) {
          rng ^= rng << 13;
          rng ^= rng >> 7;
          rng ^= rng << 17;
          int s = cm.var_sort[k];
          if ((rng & 7u) == 0u) {
            long long num = (long long)(rng % 201u) - 100LL;
            long long den = (s == TA_INT) ? 1LL : (long long)((rng >> 8) % 6u) + 1LL;
            ta_make(s, num, den, &cm.val[k]);
          } else {
            cm.val[k] = cm.nums[s][rng % (u64)cm.nnums[s]];
          }
        }
        if (ta_cm_holds(&cm)) {
          found = 1;
          break;
        }
      }
    }
    if (found) {
      if (g_cli_want_proof && g_cli_prepass_proof == NULL) {
        // The proof: the negated conjecture's instance at the witness,
        // evaluated (the forms rewritten first, so that the witness's
        // numerals stay unevaluated in it).
        I10Form   **ks    = (I10Form **)i10_alloc(sizeof(I10Form *) * (size_t)(cm.nforms + 1));
        const char *binds = "";
        for (int f = 0; f < cm.nforms; f++) {
          I10Form *g = ta_rw(cm.forms[f]);
          for (int k = 0; k < cm.nvars; k++) {
            g = tf_sub_form(g, cm.var_nm[k], ta_num_term(&cm.val[k]));
          }
          ks[f] = cm.want[f] ? g : i10_f1(I10F_NOT, g);
        }
        for (int k = 0; k < cm.nvars; k++) {
          binds = i10_fmt("%s, bind(%s, %s)", binds, cm.var_nm[k]->base, tc_num(&cm.val[k]));
        }
        I10Form    *inst = (cm.nforms == 1) ? ks[0] : i10_flist(I10F_AND, ks, cm.nforms);
        I10Form    *conj = ta_rw(in->f);
        const char *file = i10_fmt("file('%s', %s)", g_cli_probpath, in->tag);
        g_cli_prepass_proof = tc_witness_proof(
            conj, inst, binds,
            (conj == in->f) ? file : i10_fmt("inference(theory_normalization, [status(thm)], [%s])", file));
      }
      const char *src = i10_fmt("inference(arithmetic_decision, [status(thm)], [file('%s', %s)])",
                                g_cli_probpath, in->tag);
      in->arithmetic_source = src;
      in->f = i10_ftrue();
    }
  }
}

// Vampire numbers a symbol where its parser first builds it
// (Parse/TPTP.cpp): a declared one at its declaration, a numeral or an
// operation of the text at its first use, arguments first.
static void te_first(const char *name) {
  int *slot = i10_sm_slot(&g_te_first, name);
  if (*slot == 0) {
    *slot = ++g_te_nfirst;
  }
}

// Gives t's sort.
static const char *te_first_term(const I10Term *t) {
  if (t->var != NULL) {
    return te_var_sort(t->var);
  }
  const char *a0 = NULL;
  for (int i = 0; i < t->nargs; i++) {
    const char *a = te_first_term(t->args[i]);
    a0 = i == 0 ? a : a0;
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    TaNum x = ta_read_num(name + 1);
    te_first(ta_num_name(&x));
    return k_ta_sort[x.s];
  }
  if (name[0] != '\x03') {
    te_first(name);
    return te_sym_find(name)->res;
  }
  int op = ta_op_ix(name + 1), s = ta_sort_ix(a0);
  if (op == TA_DISTINCT || s < 0) {
    return "$o";
  }
  te_first(ta_op_name(s, op));
  int r = ta_op_res(op, s);
  return r < 0 ? "$o" : k_ta_sort[r];
}

static void te_first_form(const I10Form *f) {
  if (f->kind == I10F_LIT) {
    te_first_term(f->lit->a->l);
    if (f->lit->a->eq) {
      te_first_term(f->lit->a->r);
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    te_first_form(f->k[i]);
  }
}

static void te_first_uses(void) {
  int d = 0;
  for (int i = 0; i <= g_i10_inputs.n; i++) {
    const I10Input *in = i < g_i10_inputs.n ? (const I10Input *)g_i10_inputs.v[i] : NULL;
    for (; d < g_i10_decls.n; d++) {
      const I10Decl *decl = (const I10Decl *)g_i10_decls.v[d];
      if (in != NULL && decl->seq > in->seq) {
        break;
      }
      if (!decl->is_sort) {
        te_first(decl->name);
      }
    }
    if (in != NULL) {
      te_first_form(in->f);
    }
  }
}

static void te_prepare_monotyped(FofRelevance relevance) {
  int count = g_i10_inputs.n;
  int *ends = NULL;
  const u8 *keep = NULL;
  if (!g_cli_tf1 && (relevance.mepo_limit > 0 || relevance.sine != NULL ||
                     relevance.tfa_descent || relevance.tf0_projection)) {
    keep = tff_select_relevance(relevance);
    if (keep != NULL) {
      ends = i10_alloc((size_t)count * sizeof(int));
      g_cli_relevance_ranked = 1;
    }
  }
  te_declare();
  tf_run(ends);
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    te_check_form(in->f);
  }
  if (keep != NULL) {
    te_keep_records(keep, ends, count);
  }
  if (keep != NULL && g_cli_relevance_pruned) {
    g_te_used = (I10Vec){0};
    g_te_used_set = (I10StrSet){0};
    g_te_funs = (I10Vec){0};
    g_te_funs_set = (I10StrSet){0};
    for (int i = 0; i < g_i10_inputs.n; i++) {
      const I10Input *in = g_i10_inputs.v[i];
      te_check_form(in->f);
    }
  }
  for (int s = 0; s < TA_NSORTS; s++) {
    if (i10_ss_has(&g_te_used_set, k_ta_sort[s])) {
      g_cli_tfa = 1;
    }
  }
  // Keep abstract subterms available to demodulation with simple evaluation
  // (Vampire Shell/Options.cpp:1417-1425). Ground folding still runs.
  int simple = relevance.tfa_simple && !g_cli_tf1 && !g_cli_thf;
  if (g_ta_as_written || !(g_cli_tfa || g_cli_tf1 || g_cli_thf)) {
    te_first_uses();
  }
  if (g_ta_as_written && g_cli_tfa) {
    for (int i = 0; i < g_i10_inputs.n; i++) {
      I10Input *in = (I10Input *)g_i10_inputs.v[i];
      in->f = ta_rw(in->f);
    }
    return;
  }
  if (g_cli_tfa && !g_cli_tf1 && !g_cli_thf) {
    tr_apply();
  }
  if (g_cli_tfa && !g_cli_tf1 && !g_cli_thf && !g_cli_relevance_pruned && keep == NULL) {
    g_cli_tfa_trivial_sat = ta_find_countermodel();
  }
  if (g_cli_tfa && !g_cli_tfa_trivial_sat && !g_cli_tf1 && !g_cli_thf) {
    ta_prove_existentials();
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    I10Input *in = (I10Input *)g_i10_inputs.v[i];
    in->f = ta_rw(in->f);
    if (g_cli_tfa && !simple && !in->conj) {
      const char *by = in->arithmetic_source;
      tn_record(in);
      in->arithmetic_source = in->arithmetic_source != NULL ? in->arithmetic_source : by;
    }
  }
  if (g_cli_tfa && !simple && !g_cli_tfa_trivial_sat) {
    tv_setup();
    int has_conj = 0;
    for (int i = 0; i < g_i10_inputs.n; i++) {
      I10Input *in = (I10Input *)g_i10_inputs.v[i];
      if (in->conj) {
        has_conj = 1;
        tv_record(in, tn_normalize(in));
      }
    }
    if (!has_conj && g_i10_inputs.n > 0) {
      tv_refute_axioms();
    }
  }
}

// Where an operation that the text does not hold comes after the others:
// Shell/InterpretedNormalizer.cpp names, before the theory axioms are added,
// the ones it writes the text's operations with.
static int te_late_place(const char *name) {
  int code = i10_sm_get(&g_ta_code, name) - 1;
  if (code < 0) {
    return 0;
  }
  int s = code / TA_NOPS;
  switch (code % TA_NOPS) {
    case TA_SUM:
      return 1 + 2 * s;
    case TA_NEG:
      return 2 + 2 * s;
    case TA_QUOT:
      return 10 + 3 * s;
    case TA_TRUNC:
      return 11 + 3 * s;
    case TA_FLOOR:
      return 12 + 3 * s;
    default:
      return 20 + s;
  }
}

typedef struct {
  int          place, scan;
  const TeSym *sym;
} TePlace;

static int te_place_cmp(const void *a, const void *b) {
  const TePlace *x = (const TePlace *)a, *y = (const TePlace *)b;
  return x->place != y->place ? (x->place > y->place) - (x->place < y->place)
                              : (x->scan > y->scan) - (x->scan < y->scan);
}

static void te_symbol_order(void) {
  // A larger signature keeps the text's order: the loader raises the label
  // limit only after these names are in.
  if (g_te_syms.n > PC_MAX_SYMS / 2) {
    return;
  }
  TePlace *at = (TePlace *)i10_alloc(((size_t)g_te_syms.n + 1u) * sizeof *at);
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *sym = (const TeSym *)g_te_syms.v[i];
    int          first = i10_sm_get(&g_te_first, sym->name);
    at[i] = (TePlace){first != 0 ? first : g_te_nfirst + 1 + te_late_place(sym->name), i, sym};
  }
  qsort(at, (size_t)g_te_syms.n, sizeof *at, te_place_cmp);
  g_te_order = (TeDeclared *)calloc((size_t)g_te_syms.n + 1u, sizeof *g_te_order);
  for (int i = 0; g_te_order != NULL && i < g_te_syms.n; i++) {
    const TeSym *sym = at[i].sym;
    TpBuf b = {0};
    te_put_name(&b, sym->name, 0);
    char *name = strndup(b.s, b.n);
    free(b.s);
    if (name == NULL) {
      return;
    }
    g_te_order[g_te_norder++] = (TeDeclared){name, strcmp(sym->res, "$o") == 0};
  }
}

// Out of line, so that none of its locals lives in tff_erase's frame across
// the setjmp there.
__attribute__((noinline)) static void te_run(const char *text, FofRelevance relevance,
                                            int *projection_count) {
  g_te_text = tp_name_hash(text, strlen(text));
  i10_parse_text(text, g_cli_probpath, NULL, 0);
  g_ta_mode = ta_axiom_mode();
  if (g_ta_mode >= TFA_AS_WRITTEN && (g_i10_tf1 || g_cli_thf)) {
    g_ta_mode -= TFA_AS_WRITTEN;
  }
  g_ta_as_written = g_ta_mode >= TFA_AS_WRITTEN;
  TeArithmeticDomains domains = {0};
  if (g_i10_tf1) {
    tf1_run(relevance, &domains);
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    i10_ss_add(&g_te_names, in->tag);
  }
  if (domains.tag == NULL) {
    te_prepare_monotyped(relevance);
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    ta_scan_form(((I10Input *)g_i10_inputs.v[i])->f);
  }
  TeWalk w;
  memset(&w, 0, sizeof w);
  int gmode = te_guard_mode();
  if (projection_count != NULL && (gmode || g_cli_tfa || g_cli_tf1 || g_cli_thf ||
                                   domains.tag != NULL || g_cli_relevance_ranked)) {
    i10_fail(I10_RC_INPUT, "sort functions require an unpruned TF0 finite-model lane");
  }
  if (g_te_used.n > 1 || projection_count != NULL) {
    for (int i = 0; i < g_i10_inputs.n; i++) {
      const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
      if (!ta_const(in->f)) {
        w.neg = in->conj;
        te_walk(&w, in->f);
      }
    }
  }
  // Many-sorted search: an equality per uninterpreted sort, no tags. The
  // arithmetic sorts are infinite, so they share the plain equality.
  if (gmode == 2 && domains.tag == NULL && g_te_used.n > 1) {
    g_te_native = te_native_sorts();
  }
  if (g_te_native) {
    g_te_guards = 0;
    g_te_bad.n = 0;
  } else {
    g_te_guards = (gmode == 1 && !g_te_free_naked && domains.tag == NULL) ? 1 : 0;
  }
  if (relevance.int_bijection && domains.tag == NULL && !g_cli_tf1 && !g_cli_thf) {
    te_int_bijections(relevance.int_bijection);
  }
  te_allocate_tags();
  if (projection_count != NULL) {
    *projection_count = g_te_bad.n;
    w.sort_functions = 1;
  }
  tp_buf_put(&g_te_out, "", 0);
  w.out = &g_te_out;
  if (g_ta_as_written || !(g_cli_tfa || g_cli_tf1 || g_cli_thf)) {
    te_symbol_order();
  }
  if (g_ta_as_written) {
    ta_put_vampire_axioms(&g_te_out);
  }
  int iff = g_cli_tf1 || g_cli_thf ? 0 : relevance.tfa_iff;
  I10StrMap uses = iff == 2 ? te_iff_uses() : (I10StrMap){0};
  u32 emitted = 0, first = te_records(&g_te_out);
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    if (!in->conj && i10_is_true(in->f) && !g_ta_as_written) {
      continue;
    }
    emitted++;
    if (in->arithmetic_source != NULL) {
      prov_intro_note_at(in->tag, in->arithmetic_source, emitted);
    }
    // A question is proved as a conjecture: the polarity read above.
    const char *role = (strcmp(in->role, "question") == 0) ? "conjecture" : in->role;
    if (ta_const(in->f)) {
      te_put_const(&g_te_out, in, role);
      continue;
    }
    tp_buf_put(&g_te_out, "fof(", 4);
    te_put_name(&g_te_out, in->tag, 1);
    tp_buf_put(&g_te_out, ", ", 2);
    tp_buf_put(&g_te_out, role, strlen(role));
    tp_buf_put(&g_te_out, ", ", 2);
    w.neg = in->conj;
    w.both = 0;
    w.bind.n = 0;
    te_walk(&w, te_iff_form(in, iff, &uses));
    tp_buf_put(&g_te_out, ").\n", 3);
  }
  for (int s = 0; s < TA_NSORTS && !g_ta_as_written; s++) {
    if (g_ta_theory[s] || domains.type[s] != NULL) {
      ta_put_axioms(&g_te_out, s, &domains);
      if (g_ta_mode == 0) {
        ta_put_facts(&g_te_out, s);
      } else {
        ta_put_distinct_facts(&g_te_out, s);
      }
    } else if (i10_ss_has(&g_te_used_set, k_ta_sort[s])) {
      ta_put_distinct_facts(&g_te_out, s);
    }
  }
  if (domains.tag != NULL) {
    ta_put_arith_ranges(&g_te_out, &domains);
  }
  for (int i = 0; !w.sort_functions && i < g_te_bad.n; i++) {
    te_put_tag_axioms(&g_te_out, (const char *)g_te_bad.v[i], (const char *)g_te_tagfn.v[i]);
  }
  te_carry_included(first);
}

// Both typed record kinds use the same reader and type erasure.
static int tff_has_record(const char *text) {
  if (strstr(text, "tff") == NULL && strstr(text, "tcf") == NULL) {
    return 0;
  }
  for (const char *p = tp_skip_blank(text); *p != '\0'; p = tp_skip_blank(p + 1)) {
    if ((strncmp(p, "tff", 3u) == 0 || strncmp(p, "tcf", 3u) == 0) &&
        *tp_skip_blank(p + 3) == '(') {
      return 1;
    }
    p = tp_record_end(p);
    if (p == NULL) {
      return 0;
    }
  }
  return 0;
}

// --- the clausal engine's arithmetic (src/fol/arith.c) ---------------------

static int tff_arith_fol_op(int op) {
  switch (op) {
    case TA_SUM:    return FOL_AR_SUM;
    case TA_NEG:    return FOL_AR_NEG;
    case TA_PROD:   return FOL_AR_PROD;
    case TA_QUOT:   return FOL_AR_QUOT;
    case TA_QE:     return FOL_AR_QE;
    case TA_QT:     return FOL_AR_QT;
    case TA_QF:     return FOL_AR_QF;
    case TA_RE:     return FOL_AR_RE;
    case TA_RT:     return FOL_AR_RT;
    case TA_RF:     return FOL_AR_RF;
    case TA_ABS:    return FOL_AR_ABS;
    case TA_FLOOR:  return FOL_AR_FLOOR;
    case TA_CEIL:   return FOL_AR_CEIL;
    case TA_TRUNC:  return FOL_AR_TRUNC;
    case TA_ROUND:  return FOL_AR_ROUND;
    case TA_TOINT:  return FOL_AR_TOINT;
    case TA_TORAT:  return FOL_AR_TORAT;
    case TA_TOREAL: return FOL_AR_TOREAL;
    case TA_LESS:   return FOL_AR_LESS;
    case TA_ISINT:  return FOL_AR_ISINT;
    case TA_ISRAT:  return FOL_AR_ISRAT;
    default:        return -1;
  }
}

static int tff_arith_ta_op(FolArOp op) {
  for (int i = 0; i < TA_NOPS; i++) {
    if (tff_arith_fol_op(i) == (int)op) {
      return i;
    }
  }
  return -1;
}

static int tff_arith_value(FolArOp op, int s, const FolArNum *args, FolArNum *out) {
  int ta = tff_arith_ta_op(op);
  if (ta < 0 || k_ta_op[ta].arity < 1 || k_ta_op[ta].arity > 2) {
    return 0;
  }
  TaNum a[2], r;
  for (int i = 0; i < k_ta_op[ta].arity; i++) {
    a[i] = (TaNum){.s = args[i].s, .n = args[i].n, .d = args[i].d};
  }
  if (!ta_eval(ta, s, a, &r)) {
    return 0;
  }
  *out = (FolArNum){.s = r.s, .n = r.n, .d = r.d};
  return 1;
}

static int tff_arith_truth(FolArOp op, int s, const FolArNum *args) {
  (void)s;
  int ta = tff_arith_ta_op(op);
  if (ta < 0 || k_ta_op[ta].arity < 1 || k_ta_op[ta].arity > 2) {
    return -1;
  }
  TaNum a[2];
  for (int i = 0; i < k_ta_op[ta].arity; i++) {
    a[i] = (TaNum){.s = args[i].s, .n = args[i].n, .d = args[i].d};
  }
  return ta_decide(ta, a);
}

// The label of a theory symbol new to the clause set, by its internal
// name: printed fresh against the problem's names, so the typed proof
// lift reads it back.  0 when the name is taken or the arena gives out.
static u32 tff_arith_intern(const TaNum *num, int s, int op) {
  if (setjmp(g_i10_jb) != 0) {
    return 0u;
  }
  const char *internal = (num != NULL) ? ta_num_name(num) : ta_op_name(s, op);
  const char *name = te_fofname(internal);
  if (pc_lookup(name) != PC_NOT_FOUND) {
    return 0u;
  }
  u32 lab = pc_intern(name);
  return (lab == PC_NOT_FOUND) ? 0u : lab;
}

static u32 tff_arith_numeral(const FolArNum *x) {
  if (x->s < 0 || x->s >= TA_NSORTS) {
    return 0u;
  }
  TaNum t = {.s = x->s, .n = x->n, .d = x->d};
  u32 lab = tff_arith_intern(&t, 0, 0);
  if (lab != 0u) {
    fol_arith_num(lab, x);
  }
  return lab;
}

static u32 tff_arith_operation(FolArOp op, int s) {
  int ta = tff_arith_ta_op(op);
  if (ta < 0 || s < 0 || s >= TA_NSORTS) {
    return 0u;
  }
  u32 lab = tff_arith_intern(NULL, s, ta);
  if (lab != 0u) {
    fol_arith_op(lab, s, op);
  }
  return lab;
}

// The label of "k times": named "product(k", so that a term under it is
// printed as the product k * t (prov_open).
static u32 tff_arith_scale(const FolArNum *k) {
  if (k->s < 0 || k->s >= TA_NSORTS) {
    return 0u;
  }
  if (setjmp(g_i10_jb) != 0) {
    return 0u;
  }
  TaNum t = {.s = k->s, .n = k->n, .d = k->d};
  const char *num = te_fofname(ta_num_name(&t));
  const char *name = i10_fmt("%s(%s", te_fofname(ta_op_name(k->s, TA_PROD)), num);
  u32 lab = strlen(name) > TP_NAME_LEN ? PC_NOT_FOUND : pc_intern(name);
  if (lab == PC_NOT_FOUND) {
    return 0u;
  }
  fol_arith_scale(lab, k);
  return lab;
}

// The declaration behind a label, found through the reader's stand-in for a
// quoted or over-long name (tp_unquote_names, tp_shorten_names).
static const TeSym *tff_arith_decl(u32 lab) {
  int ix = pc_ix_of(lab);
  if (ix < 0) {
    return NULL;
  }
  const char *name = pc_sym[ix];
  int id = i10_sm_get(&g_te_sym, name);
  int slot = (id == 0) ? tp_ren_slot(name, strlen(name)) : -1;
  if (slot >= 0 && g_tp_ren[slot].from != NULL) {
    const char *to = g_tp_ren[slot].to;
    size_t n = strlen(to), k = 0;
    char *bare = (char *)malloc(n + 1u);
    if (bare == NULL) {
      return NULL;
    }
    int quoted = to[0] == '\'';
    for (size_t i = quoted ? 1u : 0u; i + (quoted ? 1u : 0u) < n; i++) {
      i += (quoted && to[i] == '\\') ? 1u : 0u;
      bare[k++] = to[i];
    }
    bare[k] = '\0';
    id = i10_sm_get(&g_te_sym, bare);
    free(bare);
  }
  return id ? g_te_syms.v[id - 1] : NULL;
}

// The equality label of terms of sort s, or FOL_SORT_UNKNOWN.
static u32 te_sort_eq(const char *s) {
  int ix = i10_sm_get(&g_te_eq_map, s);
  if (ix > 0) {
    return pc_lookup(g_te_native_eq[ix - 1]);
  }
  return te_theory_sort(s) ? FOL_LAB_EQ : FOL_SORT_UNKNOWN;
}

typedef struct {
  const TeSym **syms;     // by reader index
  u8           *theory;   // by reader index: an interpreted symbol
  int           n;
} TeSortWalk;

// 1 + the arithmetic sort s, 0 for another (fol_set_number_sorts).
static u32 te_number_sort(const char *s) {
  return te_theory_sort(s) ? (u32)ta_sort_ix(s) + 1u : 0u;
}

// The sort of t is that of the position it stands in, which names it for a
// symbol without a declaration (a Skolem function): the label sort, and
// number, that of a number.
static void te_sort_walk(const TeSortWalk *w, Term t, u32 sort, u32 number, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth > CNF_TERM_MAX_DEPTH) {
    return;
  }
  u32 lab = term_ext(t);
  if (fol_sorted() && sort != FOL_SORT_UNKNOWN && fol_head_sort(lab) == FOL_SORT_UNKNOWN) {
    fol_set_head_sort(lab, sort);
  }
  if (number != 0u && number <= FOL_AR_NSORTS && fol_ar_sym_of(t) == NULL && fol_number_sorts(lab) == 0u) {
    fol_set_number_sorts(lab, (u64)number << FOL_NUM_VALUE);
  }
  int ix = pc_ix_of(lab);
  const TeSym *f = (ix >= 0 && ix < w->n) ? w->syms[ix] : NULL;
  u8 theory = ix >= 0 && ix < w->n && w->theory[ix];
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    u32 kid = fol_label_is_eq(lab) ? lab
              : theory ? FOL_LAB_EQ
              : (f != NULL && (int)i < f->nargs) ? te_sort_eq(f->args[i]) : FOL_SORT_UNKNOWN;
    u32 num = f != NULL && (int)i < f->nargs ? te_number_sort(f->args[i])
              : pn_arg_at(t, i, &(PnVars){{0}}) + 1u;
    te_sort_walk(w, term_ctr_at(t, i), kid, num, depth + 1u);
  }
}

static void tff_native_sorts(FolClause **cls, int ncl) {
  TeSortWalk w = {
    .syms   = (const TeSym **)calloc((size_t)pc_nsyms + 1u, sizeof(TeSym *)),
    .theory = (u8 *)calloc((size_t)pc_nsyms + 1u, 1u),
    .n      = pc_nsyms,
  };
  if (w.syms == NULL || w.theory == NULL) {
    tp_giveup("out of memory");
  }
  for (int i = 0; i < g_te_fof.cap; i++) {
    if (g_te_fof.key[i] != NULL && g_te_fof.val[i] != 0) {
      u32 lab = pc_lookup((const char *)g_te_fofname.v[g_te_fof.val[i] - 1]);
      int ix = (lab == PC_NOT_FOUND) ? -1 : pc_ix_of(lab);
      if (ix >= 0) {
        w.theory[ix] = 1u;
        if (fol_sorted()) {
          fol_set_head_sort(lab, FOL_LAB_EQ);
        }
      }
    }
  }
  for (int i = 0; i < pc_nsyms; i++) {
    const TeSym *f = w.theory[i] ? NULL : tff_arith_decl(pc_lab_of(i));
    if (f != NULL) {
      w.syms[i] = f;
      u64 sorts = FOL_NUM_DECLARED | (u64)te_number_sort(f->res) << FOL_NUM_VALUE;
      for (int j = 0; j < f->nargs && j < (int)FOL_NUM_ARGS; j++) {
        sorts |= (u64)te_number_sort(f->args[j]) << (2 * j);
      }
      fol_set_number_sorts(pc_lab_of(i), sorts);
      if (fol_sorted() && strcmp(f->res, "$o") != 0) {
        fol_set_head_sort(pc_lab_of(i), te_sort_eq(f->res));
      }
    }
  }
  for (int c = 0; c < ncl; c++) {
    for (u32 j = 0; j < cls[c]->n_lits; j++) {
      te_sort_walk(&w, cls[c]->lits[j].atom, FOL_SORT_UNKNOWN, 0u, 0u);
    }
  }
  free(w.syms);
  free(w.theory);
}

static int tff_arith_int_constant(u32 lab) {
  const TeSym *sym = tff_arith_decl(lab);
  return sym && !sym->nargs && strcmp(sym->res, "$int") == 0;
}

static int tff_arith_int_unary(u32 lab) {
  const TeSym *sym = tff_arith_decl(lab);
  return sym && sym->nargs == 1 && strcmp(sym->args[0], "$int") == 0 &&
         strcmp(sym->res, "$int") == 0;
}

static int tff_arith_int_result(u32 lab) {
  const TeSym *sym = tff_arith_decl(lab);
  return sym && sym->nargs == 1 && strcmp(sym->res, "$int") == 0;
}

// A frequent sort tag can orient tag(X) = t(X) toward a larger term.
// Only the fresh labels from this erasure receive unit weight.
static void tff_unit_tag_weights(u32 *weights, u32 count) {
  if (g_te_guards) {
    return;
  }
  for (int i = 0; i < g_te_tagfn.n; i++) {
    u32 label = pc_lookup(g_te_tagfn.v[i]);
    if (label != PC_NOT_FOUND && label < count) {
      weights[label] = 1u;
    }
  }
}

// The labels of the sort tags the problem's text holds; their number, 0
// past cap.
static u32 te_tag_labels(u32 *out, u32 cap) {
  u32 n = 0u;
  for (int i = 0; !g_te_guards && i < g_te_tagfn.n; i++) {
    u32 label = pc_lookup(g_te_tagfn.v[i]);
    if (label != PC_NOT_FOUND && n == cap) {
      return 0u;
    }
    if (label != PC_NOT_FOUND) {
      out[n++] = label;
    }
  }
  return n;
}

static int te_tag_label(u32 lab) {
  int ix = g_te_guards ? -1 : pc_ix_of(lab);
  for (int i = 0; ix >= 0 && i < g_te_tagfn.n; i++) {
    if (strcmp(pc_sym[ix], g_te_tagfn.v[i]) == 0) {
      return 1;
    }
  }
  return 0;
}

static void tff_selection_tags(CnfState *s) {
  if (g_te_guards || !g_te_tagfn.n) {
    return;
  }
  s->sel_tags = malloc((size_t)g_te_tagfn.n * sizeof *s->sel_tags);
  if (s->sel_tags == NULL) {
    return;
  }
  for (int i = 0; i < g_te_tagfn.n; i++) {
    u32 label = pc_lookup(g_te_tagfn.v[i]);
    if (label != PC_NOT_FOUND) {
      s->sel_tags[s->n_sel_tags++] = label;
    }
  }
}

// Registers the erased numerals and theory symbols the clause set holds
// (run by tp_fof_load once it interned them).
static void tff_arith_attach(void) {
  for (int i = 0; i < g_te_fof.cap; i++) {
    if (g_te_fof.key[i] == NULL || g_te_fof.val[i] == 0) {
      continue;
    }
    const char *internal = g_te_fof.key[i];
    u32 lab = pc_lookup((const char *)g_te_fofname.v[g_te_fof.val[i] - 1]);
    if (lab == PC_NOT_FOUND) {
      continue;
    }
    if (internal[0] == '\x01') {
      int slot = *i10_sm_slot(&g_ta_numix, internal);
      if (slot == 0) {
        continue;
      }
      const TaNum *num = (const TaNum *)g_ta_numv.v[slot - 1];
      FolArNum x = {.s = num->s, .n = num->n, .d = num->d};
      fol_arith_num(lab, &x);
    } else if (internal[0] == '\x02') {
      int code = *i10_sm_slot(&g_ta_code, internal) - 1;
      int op = (code >= 0) ? tff_arith_fol_op(code % TA_NOPS) : -1;
      if (op >= 0) {
        fol_arith_op(lab, code / TA_NOPS, (FolArOp)op);
      }
    }
  }
  FolArHooks hooks = {
    .value     = tff_arith_value,
    .truth     = tff_arith_truth,
    .numeral   = tff_arith_numeral,
    .operation = tff_arith_operation,
    .scale     = tff_arith_scale,
    .int_constant = !g_cli_tf1 && !g_cli_thf ? tff_arith_int_constant : NULL,
    .int_unary = !g_cli_tf1 && !g_cli_thf ? tff_arith_int_unary : NULL,
    .int_result = !g_cli_tf1 && !g_cli_thf ? tff_arith_int_result : NULL,
    .integer_only = !g_cli_tf1 && !g_cli_thf && g_te_used.n == 1 &&
                    strcmp(g_te_used.v[0], "$int") == 0,
    .real_only = !g_cli_tf1 && !g_cli_thf && g_te_used.n == 1 &&
                 strcmp(g_te_used.v[0], "$real") == 0,
  };
  fol_arith_set_hooks(&hooks);
}

#include "tff_proof.c"

// Set by tests that read the translated records after the erasure.
static int g_te_keep_nodes;

// fmb.c: the declarations, in order, for the finite model builder's symmetry.
static void fmb_decl_reset(void);
static void fmb_decl_add(const char *name);

// The problem text with its tff records erased to fof (text is freed), or
// a give-up naming what is outside TF0.  The result is malloc'd.
static char *tff_erase_mode(char *text, FofRelevance relevance, int *projection_count) {
  g_prov_lift = NULL;
  g_fof_arith_attach = NULL;
  i10_reset();
  tv_reset();
  prov_intro_reset();
  memset(&g_te_sym, 0, sizeof g_te_sym);
  memset(&g_te_syms, 0, sizeof g_te_syms);
  memset(&g_te_first, 0, sizeof g_te_first);
  g_te_nfirst = 0;
  memset(&g_te_sorts, 0, sizeof g_te_sorts);
  memset(&g_te_names, 0, sizeof g_te_names);
  memset(&g_te_used, 0, sizeof g_te_used);
  memset(&g_te_used_set, 0, sizeof g_te_used_set);
  memset(&g_te_funs, 0, sizeof g_te_funs);
  memset(&g_te_funs_set, 0, sizeof g_te_funs_set);
  memset(&g_te_bad, 0, sizeof g_te_bad);
  memset(&g_te_bad_set, 0, sizeof g_te_bad_set);
  memset(&g_te_tag, 0, sizeof g_te_tag);
  memset(&g_te_tagfn, 0, sizeof g_te_tagfn);
  g_te_guards = 0;
  g_te_native = 0;
  memset(&g_te_eq_map, 0, sizeof g_te_eq_map);
  memset(&g_te_eq_sort, 0, sizeof g_te_eq_sort);
  tff_native_reset();
  g_te_free_naked = 0;
  memset(&g_te_out, 0, sizeof g_te_out);
  memset(&g_te_fof, 0, sizeof g_te_fof);
  memset(&g_te_fofname, 0, sizeof g_te_fofname);
  memset(&g_ta_code, 0, sizeof g_ta_code);
  memset(&g_ta_numix, 0, sizeof g_ta_numix);
  memset(&g_ta_numv, 0, sizeof g_ta_numv);
  memset(g_ta_theory, 0, sizeof g_ta_theory);
  memset(g_ta_has, 0, sizeof g_ta_has);
  memset(g_ta_present, 0, sizeof g_ta_present);
  memset(&g_ta_present_set, 0, sizeof g_ta_present_set);
  g_cli_tfa = 0;
  g_cli_tfa_trivial_sat = 0;
  g_cli_tf1 = 0;
  g_cli_relevance_ranked = 0;
  g_cli_relevance_pruned = 0;
  g_i10_tff = 1;
  if (setjmp(g_i10_jb) != 0) {
    char why[sizeof g_i10_msg + 32];
    snprintf(why, sizeof why, "typed input: %s", g_i10_msg);
    g_i10_nodes_apart = 0;
    g_i10_tff = 0;
    tff_native_reset();
    i10_arena_free();
    free(g_te_out.s);
    free(text);
    tp_giveup(why);
  }
  g_i10_nodes_apart = 1;
  te_run(text, relevance, projection_count);
  g_i10_nodes_apart = 0;
  g_i10_tff = 0;
  fmb_decl_reset();
  for (int k = 0; k < g_te_syms.n; k++) {
    fmb_decl_add(((const TeSym *)g_te_syms.v[k])->name);
  }
  int typed_proof = !g_cli_tf1 && !g_cli_thf;
#ifndef THVM_TPTP_EMBEDDED
  const char *option = getenv("THVM_ATP_TYPED_PROOF");
  typed_proof &= option == NULL || strcmp(option, "0") != 0;
#endif
  if (projection_count == NULL && typed_proof && g_cli_want_proof && !g_cli_tfa_trivial_sat) {
    g_prov_lift = tff_proof_lift;
  }
  // The engine's arithmetic names its new numerals in the arena.
  if (g_cli_tfa && !g_cli_tfa_trivial_sat) {
    g_fof_arith_attach = tff_arith_attach;
  }
  if (g_prov_lift == NULL && g_fof_arith_attach == NULL && !g_te_native) {
    i10_arena_free();
  } else if (!g_cli_tf1 && !g_te_keep_nodes) {
    // The records are written out; the search and the proof lift read
    // only the symbols and tables (TF1's names hold their types as terms).
    i10_nodes_free();
  }
  free(text);
  return g_te_out.s;
}

static char *tff_erase_relevance(char *text, FofRelevance relevance) {
  return tff_erase_mode(text, relevance, NULL);
}

static char *tff_erase(char *text) {
  return tff_erase_relevance(text, (FofRelevance){0});
}
