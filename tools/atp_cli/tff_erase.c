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
// A problem that uses one sort is erased as it is.  The parser (ifeq10.c)
// and the type check below refuse what is outside TF0: arithmetic, TF1 and
// FOOL.  docs/ATP/typed_first_order.md has the soundness argument.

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
} TeWalk;

static I10StrMap g_te_sym;      // symbol name -> 1 + index into g_te_syms
static I10Vec    g_te_syms;     // TeSym *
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
static TpBuf     g_te_out;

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
  return strcmp(s, "$i") == 0 || i10_ss_has(&g_te_sorts, s);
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
      if (!te_sort_ok(d->args[j])) {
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
    i10_fail(I10_RC_INPUT, "predicate %s is used as a term: FOOL is outside TF0", name);
  }
  return s;
}

static const char *te_check_term(const I10Term *t) {
  if (t->var != NULL) {
    return te_var_sort(t->var);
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

// A symbol (or, with record set, a record) name as TPTP spells it: bare
// when it is a lower word (or a record's number), else single-quoted.
static void te_put_name(TpBuf *b, const char *s, int record) {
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

static void te_put_term(TeWalk *w, const I10Term *t) {
  if (w->out == NULL) {
    return;
  }
  if (t->var != NULL) {
    te_put(w, t->var->base);
    return;
  }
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

static void te_side(TeWalk *w, const I10Term *t, int ep) {
  if (t->var != NULL && te_naked(w, t->var, ep)) {
    const char *s = te_var_sort(t->var);
    if (w->out == NULL) {
      te_note(&g_te_bad, &g_te_bad_set, s);
      return;
    }
    const char *tag = te_tag_of(s);
    if (tag != NULL) {
      te_put_tagged(w, tag, t->var->base);
      return;
    }
  }
  te_put_term(w, t);
}

static void te_walk(TeWalk *w, const I10Form *f);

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
  }
  te_put(w, "] : ");
  int guards = 0;
  for (int i = 0; i < f->vs.n && may_ex && w->out != NULL; i++) {
    const char *tag = te_tag_of(te_var_sort(f->vs.v[i]));
    if (tag == NULL) {
      continue;
    }
    te_put(w, (guards > 0) ? " & " : ex ? "(" : "((");
    te_put_tagged(w, tag, f->vs.v[i]->base);
    te_put(w, " = ");
    te_put(w, f->vs.v[i]->base);
    guards++;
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
    prov_intro_note(rec, tag);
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
    const char *t = i10_fmt("%s(%s) = %s).\n", tag, app.s, app.s);
    tp_buf_put(b, t, strlen(t));
    free(app.s);
  }
  if (k == 0) {
    const char *rec = te_fresh(i10_fmt("%s_1", tag));
    prov_intro_note(rec, tag);
    tp_buf_put(b, "fof(", 4);
    te_put_name(b, rec, 1);
    const char *t = i10_fmt(", axiom, ? [X] : %s(X) = X).\n", tag);
    tp_buf_put(b, t, strlen(t));
  }
}

static void te_run(const char *text) {
  i10_parse_text(text, g_cli_probpath, NULL, 0);
  te_declare();
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    i10_ss_add(&g_te_names, in->tag);
    te_check_form(in->f);
  }
  TeWalk w;
  memset(&w, 0, sizeof w);
  if (g_te_used.n > 1) {
    for (int i = 0; i < g_i10_inputs.n; i++) {
      const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
      w.neg = in->conj;
      te_walk(&w, in->f);
    }
  }
  for (int i = 0; i < g_te_bad.n; i++) {
    const char *s = (const char *)g_te_bad.v[i];
    const char *base = (strcmp(s, "$i") == 0) ? "tag_i"
                       : te_word(s, 0) ? i10_fmt("tag_%s", s)
                                       : i10_fmt("tag_sort%d", i + 1);
    i10_push(&g_te_tagfn, (void *)te_fresh(base));
    *i10_sm_slot(&g_te_tag, s) = g_te_tagfn.n;
  }
  tp_buf_put(&g_te_out, "", 0);
  w.out = &g_te_out;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = (const I10Input *)g_i10_inputs.v[i];
    // A question is proved as a conjecture: the polarity read above.
    const char *role = (strcmp(in->role, "question") == 0) ? "conjecture" : in->role;
    tp_buf_put(&g_te_out, "fof(", 4);
    te_put_name(&g_te_out, in->tag, 1);
    tp_buf_put(&g_te_out, ", ", 2);
    tp_buf_put(&g_te_out, role, strlen(role));
    tp_buf_put(&g_te_out, ", ", 2);
    w.neg = in->conj;
    w.both = 0;
    w.bind.n = 0;
    te_walk(&w, in->f);
    tp_buf_put(&g_te_out, ").\n", 3);
  }
  for (int i = 0; i < g_te_bad.n; i++) {
    te_put_tag_axioms(&g_te_out, (const char *)g_te_bad.v[i], (const char *)g_te_tagfn.v[i]);
  }
}

// Is there a tff( record in the preprocessed (comment-free) text?
static int tff_has_record(const char *text) {
  for (const char *p = text; *p != '\0'; p++) {
    if (*p == '\'' || *p == '"') {
      const char *e = tp_quote_end(p);
      if (e == NULL) {
        return 0;
      }
      p = e;
      continue;
    }
    if (p[0] == 't' && p[1] == 'f' && p[2] == 'f' && p[3] == '(' &&
        (p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_'))) {
      return 1;
    }
  }
  return 0;
}

// The problem text with its tff records erased to fof (text is freed), or
// a give-up naming what is outside TF0.  The result is malloc'd.
static char *tff_erase(char *text) {
  i10_reset();
  prov_intro_reset();
  memset(&g_te_sym, 0, sizeof g_te_sym);
  memset(&g_te_syms, 0, sizeof g_te_syms);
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
  memset(&g_te_out, 0, sizeof g_te_out);
  g_i10_tff = 1;
  if (setjmp(g_i10_jb) != 0) {
    char why[sizeof g_i10_msg + 32];
    snprintf(why, sizeof why, "typed input: %s", g_i10_msg);
    g_i10_tff = 0;
    i10_arena_free();
    free(g_te_out.s);
    free(text);
    tp_giveup(why);
  }
  te_run(text);
  g_i10_tff = 0;
  i10_arena_free();
  free(text);
  return g_te_out.s;
}
