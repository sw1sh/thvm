// ===================================================================
// TPTP THF (TH0) to TF0: the applicative encoding of higher-order logic
// ===================================================================
//
// A problem of thf() records is translated to tff() text, which
// tff_erase.c then erases to fof() like any typed problem, so no later
// stage sees a higher-order term.  The steps, on the terms thf_read.c reads:
//   * a definition c = t (role definition, c not in t) is substituted into
//     the other records and dropped (kept when that grows past the cap);
//   * every term is put in beta-eta normal form;
//   * an equation of type $o becomes an equivalence, and an equation of a
//     function type with a lambda term on one side becomes the equation of
//     the two sides applied to a fresh variable, under ! (repeated while a
//     side is a lambda term), so that a definition c = ^ [X] : t reads
//     ! [X] : (c @ X = t);
//   * every lambda term left is lifted: ^ [Xs] : t with free variables Ys
//     becomes lamN @ Ys for a fresh constant lamN, defined by
//     ! [Ys, Xs] : (lamN @ Ys @ Xs = t), one per lambda term up to the names
//     of its variables;
//   * every type becomes a TF0 sort: $i, $o and the declared types are
//     themselves, a function type A > B is a fresh sort fn_A_B, and
//     application at that type is a fresh symbol app_A_B of sort
//     fn_A_B * A > B (a predicate when B is $o);
//   * a constant that is always applied to at least m arguments becomes a
//     first-order symbol of arity m, applied further through app;
//   * each function sort gets the axiom of functional extensionality,
//     ! [F, G] : ((! [X] : app(F, X) = app(G, X)) => F = G);
//   * with THVM_ATP_THF_PARTIAL (a phase of the in-process portfolio, the
//     thf-partial lane), an existential that clausal form would Skolemize
//     becomes a fresh constant thf_sk_N applied to the variables of its
//     scope when it or one of its partial applications has the type of a
//     bound variable (th_hosk), and a constant c of arity m whose partial
//     application to k < m arguments has such a type gets a symbol c_pak of
//     arity k, defined by ! [Xs] : (c_pak(X1..Xk) @ ... @ Xm = c(X1..Xm))
//     (th_put_partials), so that either can be a witness.
// Booleans in term position stay TX0, which tff_fool.c translates: $o has
// the two elements tt and ff there, which is Boolean extensionality.
// Each step holds in every Henkin model with extensionality (the
// Skolem functions of th_hosk in one with choice, TPTP's semantics), so a
// refutation of the translation refutes the problem; a model of the
// translation need not be one, so no THF problem is ever reported
// satisfiable (g_cli_thf).  Lifted lambda terms are cited in a proof as
// introduced(definition, ...), the extensionality axioms as
// introduced(theory_axiom, []), and a record that took a definition adds
// [definition_unfolding([...])] to its file() source, one with Skolem
// functions [new_symbols(skolem, [...])].
// docs/ATP/higher_order.md has the
// soundness argument.

// Beta normalization may copy terms: past this many term nodes the
// problem is refused as too large.
#define TH_NODE_MAX 4000000L

typedef struct ThEnv {
  const ThVar *from;
  ThTm *to;
  const struct ThEnv *next;
} ThEnv;

typedef struct ThDef {
  const char *tag;
  ThTm *f;
  ThConst *c;   // a lifted lambda term ^ [xs] : body as c @ fv; NULL otherwise
  ThTy *ty;
  I10Vec xs;
  I10Vec fv;
  ThTm *body;
} ThDef;

static long      g_th_nodes;
static long      g_th_node_limit = TH_NODE_MAX;
static int       g_thf_comprehension = 0;
static int       g_thf_partial = 0;  // th_hosk and th_put_partials (THVM_ATP_THF_PARTIAL)
static int       g_thf_npartial;     // Skolem functions and partial applications made
static int       g_thf_abstractions = 0;  // th_put_abstractions (THVM_ATP_THF_ABSTRACTIONS)
static int       g_thf_nabs;         // abstractions made (or, with the option off, due)
static int       g_th_too_large; // the node cap was hit
static int       g_th_unfold_on; // unfold definitions (off for the retry)
static int       g_th_nunfold;   // definitions unfolded
static I10Vec    g_th_defs;      // ThDef *, the lifted lambda terms' definitions
static I10StrMap g_th_lamkey;    // a lambda term's shape -> 1 + index into g_th_lams
static I10Vec    g_th_lams;      // ThConst *
static I10StrSet g_th_vnames;    // printed variable names
static I10StrMap g_th_vnext;     // base name -> the last suffix tried
static TpBuf     g_th_out;
static TpBuf     g_th_head;
static int       g_th_ndecl;
// The introduced records' citations, malloc'd: tff_erase.c resets the
// provenance table and frees the arena, so they are noted after it.
static char    **g_th_note_rec;
static char    **g_th_note_src;
static int       g_th_nnote;
static int       g_th_note_cap;

static void th_count(void) {
  if (++g_th_nodes > g_th_node_limit) {
    g_th_too_large = 1;
    i10_fail(I10_RC_INPUT, "the beta normal form is too large");
  }
}

static ThTm *th_copy(const ThTm *t, ThTm *a, ThTm *b) {
  th_count();
  ThTm *n = th_tm(t->k, t->ty);
  n->op = t->op;
  n->v = t->v;
  n->c = t->c;
  n->a = a;
  n->b = b;
  return n;
}

// t with the environment's variables replaced, every binder renamed.
static ThTm *th_subst(ThTm *t, const ThEnv *env) {
  switch (t->k) {
    case THK_VAR:
      for (const ThEnv *e = env; e != NULL; e = e->next) {
        if (e->from == t->v) {
          return e->to;
        }
      }
      return t;
    case THK_APP:
    case THK_NOT:
    case THK_BIN:
    case THK_EQ:
      return th_copy(t, th_subst(t->a, env), (t->b != NULL) ? th_subst(t->b, env) : NULL);
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      ThVar *nv = th_var_new(t->v->name, t->v->ty);
      ThEnv e = {t->v, th_var_tm(nv), env};
      ThTm *n = th_copy(t, th_subst(t->a, &e), NULL);
      n->v = nv;
      return n;
    }
    default:
      return t;
  }
}

static int th_occurs(const ThTm *t, const ThVar *v) {
  switch (t->k) {
    case THK_VAR:
      return t->v == v;
    case THK_APP:
    case THK_BIN:
    case THK_EQ:
      return th_occurs(t->a, v) || th_occurs(t->b, v);
    case THK_NOT:
    case THK_LAM:
    case THK_ALL:
    case THK_EX:
      return th_occurs(t->a, v);
    default:
      return 0;
  }
}

static ThTm *th_norm(ThTm *t);

static ThTm *th_beta(ThTm *f, ThTm *x) {
  if (f->k == THK_LAM) {
    ThEnv e = {f->v, x, NULL};
    return th_norm(th_subst(f->a, &e));
  }
  th_count();
  return th_app_raw(f, x);
}

// The beta-eta normal form of t.
static ThTm *th_norm(ThTm *t) {
  switch (t->k) {
    case THK_APP:
      return th_beta(th_norm(t->a), th_norm(t->b));
    case THK_LAM: {
      ThTm *body = th_norm(t->a);
      if (body->k == THK_APP && body->b->k == THK_VAR && body->b->v == t->v &&
          !th_occurs(body->a, t->v)) {
        return body->a;
      }
      return th_copy(t, body, NULL);
    }
    case THK_ALL:
    case THK_EX:
    case THK_NOT:
      return th_copy(t, th_norm(t->a), NULL);
    case THK_BIN:
    case THK_EQ:
      return th_copy(t, th_norm(t->a), th_norm(t->b));
    default:
      return t;
  }
}

// Equations of type $o become equivalences, and equations of a function
// type with a lambda side are taken pointwise; t is in normal form.
static ThTm *th_ext(ThTm *t, int comp) {
  switch (t->k) {
    case THK_EQ: {
      ThTm *a = t->a;
      ThTm *b = t->b;
      if (a->ty == g_th_o) {
        return th_bool(THK_BIN, th_ext(a, comp), th_ext(b, comp), THC_IFF);
      }
      if (a->ty->fun && (a->k == THK_LAM || b->k == THK_LAM)) {
        if (!comp || a->k == THK_CONST || b->k == THK_CONST) {
          ThVar *v = th_var_new("X", a->ty->dom);
          ThTm *x = th_var_tm(v);
          return th_bind(THK_ALL, v, th_ext(th_bool(THK_EQ, th_beta(a, x), th_beta(b, x), 0), comp));
        }
        return th_copy(t, th_ext(a, comp), th_ext(b, comp));
      }
      return th_copy(t, th_ext(a, comp), th_ext(b, comp));
    }
    case THK_APP:
    case THK_BIN:
      return th_copy(t, th_ext(t->a, comp), th_ext(t->b, comp));
    case THK_NOT:
    case THK_LAM:
    case THK_ALL:
    case THK_EX:
      return th_copy(t, th_ext(t->a, comp), NULL);
    default:
      return t;
  }
}

// --- lambda lifting ----------------------------------------------------------

// The shape of a lambda term's body: bound variables by binding depth, free
// ones by first occurrence (collected into fv), constants by name.
static void th_key(TpBuf *b, const ThTm *t, I10Vec *bound, I10Vec *fv) {
  switch (t->k) {
    case THK_VAR: {
      for (int i = bound->n - 1; i >= 0; i--) {
        if (bound->v[i] == t->v) {
          const char *s = i10_fmt("b%d ", i);
          tp_buf_put(b, s, strlen(s));
          return;
        }
      }
      int i = 0;
      while (i < fv->n && fv->v[i] != t->v) {
        i++;
      }
      if (i == fv->n) {
        i10_push(fv, t->v);
      }
      const char *s = i10_fmt("f%d:%d ", i, t->v->ty->id);
      tp_buf_put(b, s, strlen(s));
      return;
    }
    case THK_CONST: {
      const char *s = i10_fmt("c%zu:%s ", strlen(t->c->name), t->c->name);
      tp_buf_put(b, s, strlen(s));
      return;
    }
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      const char *s = i10_fmt("q%d:%d(", t->k, t->v->ty->id);
      tp_buf_put(b, s, strlen(s));
      i10_push(bound, t->v);
      th_key(b, t->a, bound, fv);
      bound->n--;
      tp_buf_put(b, ")", 1);
      return;
    }
    default: {
      const char *s = i10_fmt("k%d:%d(", t->k, t->op);
      tp_buf_put(b, s, strlen(s));
      if (t->a != NULL) {
        th_key(b, t->a, bound, fv);
      }
      if (t->b != NULL) {
        th_key(b, t->b, bound, fv);
      }
      tp_buf_put(b, ")", 1);
      return;
    }
  }
}

static const char *th_fresh(const char *base) {
  const char *n = base;
  for (int k = 1; i10_ss_has(&g_th_names, n); k++) {
    n = i10_fmt("%s_%d", base, k);
  }
  i10_ss_add(&g_th_names, n);
  return n;
}

static void th_note(const char *rec, const char *src) {
  if (g_th_nnote >= g_th_note_cap) {
    int ncap = g_th_note_cap > 0 ? g_th_note_cap * 2 : 64;
    char **nr = (char **)realloc(g_th_note_rec, sizeof(char *) * (size_t)ncap);
    g_th_note_rec = nr != NULL ? nr : g_th_note_rec;
    char **ns = (char **)realloc(g_th_note_src, sizeof(char *) * (size_t)ncap);
    g_th_note_src = ns != NULL ? ns : g_th_note_src;
    if (nr == NULL || ns == NULL) {
      i10_fail(I10_RC_INPUT, "out of memory");
    }
    g_th_note_cap = ncap;
  }
  g_th_note_rec[g_th_nnote] = strdup(rec);
  g_th_note_src[g_th_nnote] = strdup(src);
  if (g_th_note_rec[g_th_nnote] == NULL || g_th_note_src[g_th_nnote] == NULL) {
    i10_fail(I10_RC_INPUT, "out of memory");
  }
  g_th_nnote++;
}

static ThTm *th_spine(ThTm *h, ThVar **xs, int n) {
  for (int i = 0; i < n; i++) {
    h = th_app_raw(h, th_var_tm(xs[i]));
  }
  return h;
}

static ThTm *th_lift(ThTm *t);

// ^ [Xs] : body as lamN @ Ys, lamN defined on first sight of its shape.
static ThTm *th_lift_lam(ThTm *t) {
  I10Vec xs;
  memset(&xs, 0, sizeof xs);
  ThTm *body = t;
  while (body->k == THK_LAM) {
    i10_push(&xs, body->v);
    body = body->a;
  }
  body = th_lift(body);
  TpBuf key;
  memset(&key, 0, sizeof key);
  I10Vec bound;
  memset(&bound, 0, sizeof bound);
  I10Vec fv;
  memset(&fv, 0, sizeof fv);
  for (int i = 0; i < xs.n; i++) {
    i10_push(&bound, xs.v[i]);
    const char *s = i10_fmt("x%d ", ((ThVar *)xs.v[i])->ty->id);
    tp_buf_put(&key, s, strlen(s));
  }
  th_key(&key, body, &bound, &fv);
  const char *k = i10_strn(key.s, key.n);
  free(key.s);
  int *slot = i10_sm_slot(&g_th_lamkey, k);
  ThConst *c;
  if (*slot != 0) {
    c = (ThConst *)g_th_lams.v[*slot - 1];
  } else {
    ThTy *ty = t->ty;
    for (int i = fv.n - 1; i >= 0; i--) {
      ty = th_ty_fun(((ThVar *)fv.v[i])->ty, ty);
    }
    c = (ThConst *)i10_alloc(sizeof(ThConst));
    c->name = th_fresh(i10_fmt("lam%d", g_th_lams.n + 1));
    c->ty = ty;
    c->minar = -1;
    c->lam = 1;
    i10_push(&g_th_lams, c);
    *i10_sm_slot(&g_th_lamkey, k) = g_th_lams.n;
    ThTm *lhs = th_spine(th_spine(th_const_tm(c), (ThVar **)fv.v, fv.n), (ThVar **)xs.v, xs.n);
    ThTm *f = (body->ty == g_th_o) ? th_bool(THK_BIN, lhs, body, THC_IFF)
                                   : th_bool(THK_EQ, lhs, body, 0);
    for (int i = xs.n - 1; i >= 0; i--) {
      f = th_bind(THK_ALL, (ThVar *)xs.v[i], f);
    }
    for (int i = fv.n - 1; i >= 0; i--) {
      f = th_bind(THK_ALL, (ThVar *)fv.v[i], f);
    }
    ThDef *d = (ThDef *)i10_alloc(sizeof(ThDef));
    d->tag = th_fresh(i10_fmt("%s_def", c->name));
    d->f = f;
    d->c = c;
    d->ty = t->ty;
    d->xs = xs;
    d->fv = fv;
    d->body = body;
    i10_push(&g_th_defs, d);
    th_note(d->tag, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", c->name));
  }
  return th_spine(th_const_tm(c), (ThVar **)fv.v, fv.n);
}

static ThTm *th_lift(ThTm *t) {
  switch (t->k) {
    case THK_LAM:
      return th_lift_lam(t);
    case THK_APP:
    case THK_BIN:
    case THK_EQ:
      return th_copy(t, th_lift(t->a), th_lift(t->b));
    case THK_NOT:
    case THK_ALL:
    case THK_EX:
      return th_copy(t, th_lift(t->a), NULL);
    default:
      return t;
  }
}

// The fewest arguments each constant is applied to.
static void th_arity(const ThTm *t) {
  switch (t->k) {
    case THK_APP:
    case THK_CONST: {
      int n = 0;
      const ThTm *h = t;
      while (h->k == THK_APP) {
        th_arity(h->b);
        h = h->a;
        n++;
      }
      if (h->k == THK_CONST) {
        if (h->c->minar < 0 || n < h->c->minar) {
          h->c->minar = n;
        }
      } else {
        th_arity(h);
      }
      return;
    }
    case THK_BIN:
    case THK_EQ:
      th_arity(t->a);
      th_arity(t->b);
      return;
    case THK_NOT:
    case THK_LAM:
    case THK_ALL:
    case THK_EX:
      th_arity(t->a);
      return;
    default:
      return;
  }
}

// --- emission ----------------------------------------------------------------

static void th_put(TpBuf *b, const char *s) {
  tp_buf_put(b, s, strlen(s));
}

static void th_put_name(TpBuf *b, const char *s, int record) {
  if (te_word(s, record)) {
    th_put(b, s);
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

static void th_mangle(TpBuf *b, const ThTy *t) {
  if (t->fun) {
    if (t->dom->fun) {
      th_put(b, "f");
      th_mangle(b, t->dom);
      th_put(b, "x");
    } else {
      th_mangle(b, t->dom);
    }
    th_put(b, "_");
    th_mangle(b, t->cod);
    return;
  }
  const char *s = (t->name[0] == '$') ? t->name + 1 : t->name;
  size_t n0 = b->n;
  for (const char *p = s; *p != '\0'; p++) {
    if (isalnum((unsigned char)*p)) {
      tp_buf_put(b, p, 1);
    }
  }
  if (b->n == n0) {
    th_put(b, "t");
  }
}

// The fresh name prefix_A_B of a function type, short or numbered.
static const char *th_ty_word(const char *prefix, const ThTy *t) {
  TpBuf b;
  memset(&b, 0, sizeof b);
  th_put(&b, prefix);
  th_mangle(&b, t);
  const char *s = (b.n <= 48) ? i10_strn(b.s, b.n) : i10_fmt("%s%d", prefix, t->id);
  free(b.s);
  return th_fresh(s);
}

static const char *th_sort(ThTy *t) {
  t->used = 1;
  if (!t->fun) {
    return t->name;
  }
  if (t->sort == NULL) {
    t->sort = th_ty_word("fn_", t);
  }
  return t->sort;
}

static void th_put_sort(TpBuf *b, ThTy *t) {
  const char *s = th_sort(t);
  if (s[0] == '$') {
    th_put(b, s);
  } else {
    th_put_name(b, s, 0);
  }
}

static const char *th_app_name(ThTy *t) {
  th_sort(t);
  if (t->app == NULL) {
    t->app = th_ty_word("app_", t);
  }
  return t->app;
}

static const char *th_vname(ThVar *v) {
  if (v->out == NULL) {
    const char *base = isupper((unsigned char)v->name[0]) ? v->name : "X";
    const char *n = base;
    if (i10_ss_has(&g_th_vnames, n)) {
      int *k = i10_sm_slot(&g_th_vnext, base);
      do {
        n = i10_fmt("%s%d", base, ++*k);
      } while (i10_ss_has(&g_th_vnames, n));
    }
    i10_ss_add(&g_th_vnames, n);
    v->out = n;
  }
  return v->out;
}

static void th_put_tm(TpBuf *b, const ThTm *t);

static void th_put_args(TpBuf *b, const ThTm *const *args, int n) {
  for (int i = 0; i < n; i++) {
    th_put(b, (i == 0) ? "(" : ", ");
    th_put_tm(b, args[i]);
  }
  th_put(b, ")");
}

// An application spine: the head's first-order arguments, then app.
static void th_put_spine(TpBuf *b, const ThTm *t) {
  int n = 0;
  for (const ThTm *h = t; h->k == THK_APP; h = h->a) {
    n++;
  }
  const ThTm **args = (const ThTm **)i10_alloc(sizeof(ThTm *) * (size_t)(n + 1));
  const ThTm *h = t;
  for (int i = n - 1; i >= 0; i--) {
    args[i] = h->b;
    h = h->a;
  }
  int m = 0;
  ThTy *ty = h->ty;
  if (h->k == THK_CONST) {
    m = h->c->minar;
    for (int i = 0; i < m; i++) {
      ty = ty->cod;
    }
  }
  for (int i = n - 1; i >= m; i--) {
    ThTy *f = ty;
    for (int j = m; j < i; j++) {
      f = f->cod;
    }
    th_put_name(b, th_app_name(f), 0);
    th_put(b, "(");
  }
  if (h->k == THK_CONST) {
    th_put_name(b, h->c->name, 0);
    if (m > 0) {
      th_put_args(b, args, m);
    }
  } else if (h->k == THK_VAR) {
    th_put(b, th_vname(h->v));
  } else {
    i10_fail(I10_RC_INPUT, "internal: an application of a formula");
  }
  for (int i = m; i < n; i++) {
    th_put(b, ", ");
    th_put_tm(b, args[i]);
    th_put(b, ")");
  }
}

static int g_thf_has_ho_var = 0;

static void th_put_tm(TpBuf *b, const ThTm *t) {
  static const char *const k_op[] = {" & ", " | ", " => ", " <=> ", " <~> ", " ~| ", " ~& "};
  switch (t->k) {
    case THK_VAR:
    case THK_CONST:
    case THK_APP:
      th_put_spine(b, t);
      return;
    case THK_TRUE:
      th_put(b, "$true");
      return;
    case THK_FALSE:
      th_put(b, "$false");
      return;
    case THK_NOT:
      th_put(b, "(~ ");
      th_put_tm(b, t->a);
      th_put(b, ")");
      return;
    case THK_BIN:
      th_put(b, "(");
      th_put_tm(b, t->a);
      th_put(b, k_op[t->op]);
      th_put_tm(b, t->b);
      th_put(b, ")");
      return;
    case THK_EQ:
      th_put(b, "(");
      th_put_tm(b, t->a);
      th_put(b, " = ");
      th_put_tm(b, t->b);
      th_put(b, ")");
      return;
    case THK_ALL:
    case THK_EX:
      if (t->v->ty != NULL && t->v->ty->fun) {
        g_thf_has_ho_var = 1;
      }
      th_put(b, (t->k == THK_ALL) ? "(! [" : "(? [");
      th_put(b, th_vname(t->v));
      th_put(b, ": ");
      th_put_sort(b, t->v->ty);
      th_put(b, "] : ");
      th_put_tm(b, t->a);
      th_put(b, ")");
      return;
    default:
      i10_fail(I10_RC_INPUT, "internal: a lambda term or connective left to print");
  }
}

static void th_put_rec(const char *tag, const char *role, const ThTm *f) {
  th_put(&g_th_out, "tff(");
  th_put_name(&g_th_out, tag, 1);
  th_put(&g_th_out, ", ");
  th_put(&g_th_out, role);
  th_put(&g_th_out, ", ");
  th_put_tm(&g_th_out, f);
  th_put(&g_th_out, ").\n");
}

static void th_put_decl(const char *name, int is_sort) {
  th_put(&g_th_head, "tff(");
  th_put(&g_th_head, th_fresh(i10_fmt("thf_type_%d", ++g_th_ndecl)));
  th_put(&g_th_head, ", type, ");
  th_put_name(&g_th_head, name, 0);
  th_put(&g_th_head, is_sort ? ": $tType).\n" : ": ");
}

// A symbol of the given sorts: (a1 * ... * an) > r, or r alone.
static void th_put_sig(ThTy **args, int n, ThTy *res) {
  if (n > 1) {
    th_put(&g_th_head, "(");
  }
  for (int i = 0; i < n; i++) {
    if (i > 0) {
      th_put(&g_th_head, " * ");
    }
    th_put_sort(&g_th_head, args[i]);
  }
  if (n > 1) {
    th_put(&g_th_head, ")");
  }
  if (n > 0) {
    th_put(&g_th_head, " > ");
  }
  th_put_sort(&g_th_head, res);
  th_put(&g_th_head, ").\n");
}

// Functional extensionality at the function type t.
static void th_put_ext(ThTy *t) {
  ThVar *f = th_var_new("F", t);
  ThVar *g = th_var_new("G", t);
  ThVar *x = th_var_new("X", t->dom);
  ThTm *fx = th_app_raw(th_var_tm(f), th_var_tm(x));
  ThTm *gx = th_app_raw(th_var_tm(g), th_var_tm(x));
  ThTm *pt = (t->cod == g_th_o) ? th_bool(THK_BIN, fx, gx, THC_IFF) : th_bool(THK_EQ, fx, gx, 0);
  ThTm *body = th_bool(THK_BIN, th_bind(THK_ALL, x, pt),
                       th_bool(THK_EQ, th_var_tm(f), th_var_tm(g), 0), THC_IMP);
  ThTm *ax = th_bind(THK_ALL, f, th_bind(THK_ALL, g, body));
  const char *tag = th_fresh(i10_fmt("extensionality_%s", th_sort(t)));
  th_put_rec(tag, "axiom", ax);
  th_note(tag, "introduced(theory_axiom, [])");
}

// Comprehension constants (enabled by --thf-comp / g_thf_comprehension).

// A comprehension constant: a fresh symbol of type ty, first-order at arity
// minar, and its definition ! [Xs] : (lhs = rhs), lhs the constant applied
// to xs (<=> when rhs is a formula).
static void th_put_comp(const char *prefix, ThTy *sort, ThTy *ty, int minar, ThVar **xs, int n,
                        ThTm *rhs) {
  ThConst *c = (ThConst *)i10_alloc(sizeof(ThConst));
  c->name = th_ty_word(prefix, sort);
  c->ty = ty;
  c->minar = minar;
  c->lam = 1;
  i10_push(&g_th_lams, c);
  ThTm *lhs = th_spine(th_const_tm(c), xs, n);
  ThTm *f = (rhs->ty == g_th_o) ? th_bool(THK_BIN, lhs, rhs, THC_IFF) : th_bool(THK_EQ, lhs, rhs, 0);
  for (int i = n - 1; i >= 0; i--) {
    f = th_bind(THK_ALL, xs[i], f);
  }
  const char *tag = th_fresh(i10_fmt("%s_def", c->name));
  th_put_rec(tag, "axiom", f);
  th_note(tag, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", c->name));
}

static ThTm *th_at(ThTm *f, ThTm *x) {
  return th_app_raw(f, x);
}

static ThTm *th_eqv(ThTm *a, ThTm *b) {
  return (a->ty == g_th_o) ? th_bool(THK_BIN, a, b, THC_IFF) : th_eq(a, b);
}

// Comprehension for the function types in use (THVM_ATP_THF_COMPREHENSION):
// constants for the lambda terms a higher-order variable most often needs,
// each defined like a lifted lambda term, so the encoding stays sound:
//   k_A_B(Y) = ^ [X: A] : Y            i_A_A = ^ [X: A] : X
//   kc = ^ [Y: B, X: A] : Y            (a used type B > A > B)
//   not_A_o(P) = ^ [X] : ~ P @ X      and_A_o(P, Q), or_A_o(P, Q) alike
//   eq_A_o(Y) = ^ [X] : X = Y          eqr = ^ [X, Y] : X = Y (A > A > $o)
static void th_put_comprehension(void) {
  I10Vec ts;
  memset(&ts, 0, sizeof ts);
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *t = (ThTy *)g_th_tys.v[i];
    if (t->fun && t->used) {
      i10_push(&ts, t);
    }
  }
  for (int i = 0; i < ts.n; i++) {
    ThTy *t = (ThTy *)ts.v[i];
    ThTy *a = t->dom;
    ThTy *b = t->cod;
    ThVar *x = th_var_new("X", a);
    ThVar *y = th_var_new("Y", b);
    ThVar *k_xs[2] = {y, x};
    th_put_comp("k_", t, th_ty_fun(b, t), 1, k_xs, 2, th_var_tm(y));
    if (a == b) {
      th_put_comp("i_", t, t, 0, &x, 1, th_var_tm(x));
    }
    if (b->fun && b->cod == a) {
      ThVar *x2 = th_var_new("X", b->dom);
      ThVar *kc_xs[2] = {x, x2};
      th_put_comp("kc_", t, t, 0, kc_xs, 2, th_var_tm(x));
    }
    if (b == g_th_o) {
      ThVar *p = th_var_new("P", t);
      ThVar *q = th_var_new("Q", t);
      ThTm *px = th_at(th_var_tm(p), th_var_tm(x));
      ThTm *qx = th_at(th_var_tm(q), th_var_tm(x));
      ThVar *n_xs[2] = {p, x};
      th_put_comp("not_", t, th_ty_fun(t, t), 1, n_xs, 2, th_not(px));
      ThVar *b_xs[3] = {p, q, x};
      th_put_comp("and_", t, th_ty_fun(t, th_ty_fun(t, t)), 2, b_xs, 3,
                  th_binop(THC_AND, px, qx));
      th_put_comp("or_", t, th_ty_fun(t, th_ty_fun(t, t)), 2, b_xs, 3, th_binop(THC_OR, px, qx));
      ThVar *ya = th_var_new("Y", a);
      ThVar *e_xs[2] = {ya, x};
      th_put_comp("eq_", t, th_ty_fun(a, t), 1, e_xs, 2, th_eqv(th_var_tm(x), th_var_tm(ya)));
    }
    if (b->fun && b->dom == a && b->cod == g_th_o) {
      ThVar *x2 = th_var_new("Y", a);
      ThVar *r_xs[2] = {x, x2};
      th_put_comp("eqr_", t, t, 0, r_xs, 2, th_eqv(th_var_tm(x), th_var_tm(x2)));
    }
  }
}

// The sorts of every symbol's declaration are in use.
static void th_mark_sigs(void) {
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *t = (ThTy *)g_th_tys.v[i];
    if (t->app != NULL) {
      th_sort(t->dom);
      th_sort(t->cod);
    }
  }
  for (int pass = 0; pass < 2; pass++) {
    const I10Vec *cs = (pass == 0) ? &g_th_consts : &g_th_lams;
    for (int i = 0; i < cs->n; i++) {
      const ThConst *c = (const ThConst *)cs->v[i];
      ThTy *ty = c->ty;
      if (c->minar < 0) {
        continue;
      }
      for (int j = 0; j < c->minar; j++) {
        th_sort(ty->dom);
        ty = ty->cod;
      }
      th_sort(ty);
    }
  }
}

static int th_mentions(const ThTm *t, const ThConst *c) {
  switch (t->k) {
    case THK_CONST:
      return t->c == c;
    case THK_APP:
    case THK_BIN:
    case THK_EQ:
      return th_mentions(t->a, c) || th_mentions(t->b, c);
    case THK_NOT:
    case THK_LAM:
    case THK_ALL:
    case THK_EX:
      return th_mentions(t->a, c);
    default:
      return 0;
  }
}

static I10Vec g_th_unfolded;    // ThConst *, unfolded into the record at hand

static ThTm *th_unfold_tm(ThTm *t) {
  switch (t->k) {
    case THK_CONST:
      if (t->c->def != NULL && !t->c->busy) {
        if (!t->c->seen) {
          t->c->seen = 1;
          i10_push(&g_th_unfolded, t->c);
        }
        t->c->busy = 1;
        ThTm *r = th_unfold_tm(t->c->def);
        t->c->busy = 0;
        return r;
      }
      return t;
    case THK_APP:
    case THK_BIN:
    case THK_EQ:
      // Record first use from left to right on every compiler.
      {
        ThTm *a = th_unfold_tm(t->a);
        return th_copy(t, a, th_unfold_tm(t->b));
      }
    case THK_NOT:
    case THK_LAM:
    case THK_ALL:
    case THK_EX:
      return th_copy(t, th_unfold_tm(t->a), NULL);
    default:
      return t;
  }
}

static const char *th_name_str(const char *s, int record) {
  TpBuf b;
  memset(&b, 0, sizeof b);
  th_put_name(&b, s, record);
  const char *r = i10_strn(b.s, b.n);
  free(b.s);
  return r;
}

#include "thf_mono.c"

// Unfold higher-order predicates and logical aliases. Preserve object
// functions as rewrite rules rather than expanding every occurrence.
static int th_project_def(const ThTm *lhs, const ThTm *rhs) {
  const ThTy *ty = lhs->ty;
  int ho = 0;
  while (ty->fun) {
    ho |= ty->dom->fun || ty->dom == g_th_o;
    ty = ty->cod;
  }
  int alias = rhs->k != THK_LAM && lhs->ty->fun;
  while (rhs->k == THK_LAM) {
    rhs = rhs->a;
  }
  return ty == g_th_o && (ho || rhs->k == THK_EQ || rhs->k == THK_NOT || alias);
}

static int th_individual_formula(const ThTm *t) {
  switch (t->k) {
    case THK_TRUE:
    case THK_FALSE:
      return 1;
    case THK_NOT:
      return th_individual_formula(t->a);
    case THK_ALL:
    case THK_EX:
      return t->v->ty == g_th_i && th_individual_formula(t->a);
    case THK_BIN:
      return th_individual_formula(t->a) && th_individual_formula(t->b);
    case THK_EQ:
      return t->a->ty == g_th_i && th_individual_formula(t->a) && th_individual_formula(t->b);
    case THK_VAR:
      return t->ty == g_th_i;
    case THK_CONST:
    case THK_APP:
      if (t->ty != g_th_i && t->ty != g_th_o) {
        return 0;
      }
      while (t->k == THK_APP) {
        if (t->b->ty != g_th_i || !th_individual_formula(t->b)) {
          return 0;
        }
        t = t->a;
      }
      return t->k == THK_CONST && !t->c->type_arity;
    default:
      return 0;
  }
}

// Definitions c = t (role definition, c a constant not in t, defined once)
// unfolded into every other record and dropped; a record that changed cites
// the definitions it took in its leaf's useful information.
static void th_unfold_plan(int enabled, int project) {
  if (!enabled) {
    return;
  }
  for (int i = 0; i < g_th_recs.n; i++) {
    ThRec *r = (ThRec *)g_th_recs.v[i];
    ThTm *f = r->f;
    if (strcmp(r->role, "definition") != 0 ||
        !(f->k == THK_EQ || (f->k == THK_BIN && f->op == THC_IFF))) {
      continue;
    }
    ThTm *lhs = f->a;
    ThTm *rhs = f->b;
    if (lhs->k != THK_CONST && rhs->k == THK_CONST) {
      lhs = f->b;
      rhs = f->a;
    }
    if (lhs->k != THK_CONST || lhs->c->def != NULL || th_mentions(rhs, lhs->c) ||
        (project && !th_project_def(lhs, rhs))) {
      continue;
    }
    lhs->c->def = rhs;
    lhs->c->deftag = r->origin == NULL ? r->tag : r->origin;
    r->drop = 1;
    g_th_nunfold++;
  }
  for (int i = 0; i < g_th_recs.n; i++) {
    ThRec *r = (ThRec *)g_th_recs.v[i];
    if (r->drop) {
      continue;
    }
    g_th_unfolded.n = 0;
    r->f = th_unfold_tm(r->f);
    if (g_th_unfolded.n == 0) {
      continue;
    }
    TpBuf b;
    memset(&b, 0, sizeof b);
    for (int j = 0; j < g_th_unfolded.n; j++) {
      ThConst *c = (ThConst *)g_th_unfolded.v[j];
      c->seen = 0;
      th_put(&b, (j > 0) ? ", " : "");
      th_put_name(&b, c->deftag, 1);
    }
    r->unfolded = i10_strn(b.s, b.n);
    free(b.s);
  }
}

static void th_unfold(int enabled) {
  th_unfold_plan(enabled, 0);
}

// A record's citation: its file() source, with the definitions it took, the
// type instantiation it is and the Skolem symbols it introduced.
static void th_note_rec(const ThRec *r) {
  if (r->unfolded == NULL && r->origin == NULL && r->skolems == NULL) {
    return;
  }
  const char *tag = th_name_str(r->tag, 1);
  const char *source = r->origin == NULL ? tag : th_name_str(r->origin, 1);
  const char *file = g_cli_probpath != NULL ? g_cli_probpath : "input";
  TpBuf b;
  memset(&b, 0, sizeof b);
  if (r->unfolded != NULL) {
    th_put(&b, "definition_unfolding([");
    th_put(&b, r->unfolded);
    th_put(&b, "])");
  } else if (r->origin != NULL) {
    th_put(&b, "type_instantiation");
  }
  if (r->skolems != NULL) {
    th_put(&b, (b.n > 0) ? ", new_symbols(skolem, [" : "new_symbols(skolem, [");
    th_put(&b, r->skolems);
    th_put(&b, "])");
  }
  th_note(tag, i10_fmt("file('%s', %s), [%.*s]", file, source, (int)b.n, b.s));
  free(b.s);
}

static void th_description_axiom(ThConst *description, ThTy *domain) {
  description->name = th_fresh(description->name);
  i10_push(&g_th_consts, description);
  ThVar *p = th_var_new("P", description->ty->dom);
  ThVar *x = th_var_new("X", domain);
  ThTm *witness = th_app_raw(th_const_tm(description), th_var_tm(p));
  ThTm *premise = th_app_raw(th_var_tm(p), th_var_tm(x));
  ThTm *conclusion;
  if (description->definite) {
    ThVar *y = th_var_new("Y", domain);
    ThTm *candidate = th_app_raw(th_var_tm(p), th_var_tm(y));
    ThTm *same = th_eq(th_var_tm(y), th_var_tm(x));
    ThTm *unique = th_bind(THK_ALL, y, th_bool(THK_BIN, candidate, same, THC_IMP));
    premise = th_bool(THK_BIN, premise, unique, THC_AND);
    conclusion = th_eq(witness, th_var_tm(x));
  } else {
    conclusion = th_app_raw(th_var_tm(p), witness);
  }
  ThTm *implication = th_bool(THK_BIN, premise, conclusion, THC_IMP);
  ThRec *r = (ThRec *)i10_alloc(sizeof(ThRec));
  r->tag = th_fresh(i10_fmt("%s_ax", description->name));
  r->role = "axiom";
  r->f = th_bind(THK_ALL, p, th_bind(THK_ALL, x, implication));
  i10_push(&g_th_recs, r);
  th_note(r->tag, i10_fmt("introduced(axiom_of_choice, [new_symbols(axiom_of_choice, [%s])])", description->name));
}

static void th_description_axioms(void) {
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *domain = g_th_tys.v[i];
    if (domain->open) {
      continue;
    }
    if (domain->choice != NULL) {
      th_description_axiom(domain->choice, domain);
    }
    if (domain->description != NULL) {
      th_description_axiom(domain->description, domain);
    }
  }
}

static int g_cli_thf_trivial_sat = 0;

static int th_tm_eq(const ThTm *x, const ThTm *y) {
  if (x == y) {
    return 1;
  }
  if (x == NULL || y == NULL || x->k != y->k || x->op != y->op) {
    return 0;
  }
  switch (x->k) {
    case THK_VAR:
      return x->v == y->v;
    case THK_CONST:
      return x->c == y->c;
    case THK_TRUE:
    case THK_FALSE:
      return 1;
    case THK_NOT:
      return th_tm_eq(x->a, y->a);
    case THK_APP:
    case THK_BIN:
    case THK_EQ:
      return th_tm_eq(x->a, y->a) && th_tm_eq(x->b, y->b);
    default:
      return 0;
  }
}

static int th_is_tautology(const ThTm *t, int depth) {
  if (t == NULL || depth > 64) {
    return 0;
  }
  switch (t->k) {
    case THK_TRUE:
      return 1;
    case THK_NOT:
      return t->a != NULL && t->a->k == THK_FALSE;
    case THK_EQ:
      return th_tm_eq(t->a, t->b);
    case THK_ALL:
    case THK_EX:
      return th_is_tautology(t->a, depth + 1);
    case THK_BIN:
      if (t->op == THC_AND) {
        return th_is_tautology(t->a, depth + 1) && th_is_tautology(t->b, depth + 1);
      }
      if (t->op == THC_OR) {
        if (th_is_tautology(t->a, depth + 1) || th_is_tautology(t->b, depth + 1)) {
          return 1;
        }
        if (t->a != NULL && t->a->k == THK_NOT && th_tm_eq(t->a->a, t->b)) {
          return 1;
        }
        if (t->b != NULL && t->b->k == THK_NOT && th_tm_eq(t->b->a, t->a)) {
          return 1;
        }
        return 0;
      }
      if (t->op == THC_IMP) {
        return th_tm_eq(t->a, t->b) || th_is_tautology(t->b, depth + 1) ||
               (t->a != NULL && t->a->k == THK_FALSE);
      }
      if (t->op == THC_IFF) {
        return th_tm_eq(t->a, t->b);
      }
      return 0;
    default:
      return 0;
  }
}

static int th_all_tautologies(void) {
  if (g_th_polymorphic || g_th_recs.n == 0) {
    return 0;
  }
  for (int i = 0; i < g_th_recs.n; i++) {
    const ThRec *r = (const ThRec *)g_th_recs.v[i];
    if (r->conj || r->role == NULL) {
      return 0;
    }
    if (strcmp(r->role, "axiom") != 0 && strcmp(r->role, "hypothesis") != 0 &&
        strcmp(r->role, "definition") != 0 && strcmp(r->role, "lemma") != 0 &&
        strcmp(r->role, "theorem") != 0 && strcmp(r->role, "plain") != 0) {
      return 0;
    }
    if (!th_is_tautology(r->f, 0)) {
      return 0;
    }
  }
  return 1;
}

static int g_th_nskolem = 0;

// The types of the problem's bound variables (ThTy.quant): the types at
// which a term can instantiate a variable.
static void th_mark_quant(const ThTm *t) {
  switch (t->k) {
    case THK_ALL:
    case THK_EX:
    case THK_LAM:
      t->v->ty->quant = 1;
      th_mark_quant(t->a);
      return;
    case THK_APP:
    case THK_BIN:
    case THK_EQ:
      th_mark_quant(t->a);
      th_mark_quant(t->b);
      return;
    case THK_NOT:
      th_mark_quant(t->a);
      return;
    default:
      return;
  }
}

static void th_mark_quants(void) {
  for (int i = 0; i < g_th_tys.n; i++) {
    ((ThTy *)g_th_tys.v[i])->quant = 0;
  }
  for (int i = 0; i < g_th_recs.n; i++) {
    const ThRec *r = (const ThRec *)g_th_recs.v[i];
    if (!r->drop) {
      th_mark_quant(r->f);
    }
  }
  for (int i = 0; i < g_th_defs.n; i++) {
    th_mark_quant(((ThDef *)g_th_defs.v[i])->f);
  }
}

// Does A1 > ... > An > B, applied to k < n arguments, have the type of a
// bound variable?
static int th_partial_quant(const ThTy *ty, int n) {
  for (int k = 0; k < n; k++) {
    if (ty->quant) {
      return 1;
    }
    ty = ty->cod;
  }
  return 0;
}

static void th_add_skolem(ThRec *r, const ThConst *sk) {
  const char *name = th_name_str(sk->name, 0);
  r->skolems = (r->skolems == NULL) ? name : i10_fmt("%s, %s", r->skolems, name);
}

// Higher-order Skolemization.  A quantifier that the clausal form
// Skolemizes (? in a positive position, ! in a negative one; a conjecture
// counts negated), with n >= 1 variables free in its scope, becomes
// sk @ X1 @ ... @ Xn for a fresh sk : A1 > ... > An > B, when sk applied to
// fewer than n arguments has the type of a bound variable: th_put_partials
// then makes that partial application a term the variable can take.  The
// Skolem function of ! [X] : ? [Y] : (r @ X @ Y) so witnesses
// ? [F] : ! [X] : (r @ X @ (F @ X)), which the clausal Skolemization of the
// encoding, a first-order symbol, cannot (SYN996^1).  Quantifiers under
// <=>, <~> or inside terms, and the rest, are left to the clausal form.
// Interpreting sk by the choice operator of a Henkin model with choice
// (TPTP's semantics: SYN996^1 is a theorem only with choice) keeps the
// record true.
static ThTm *th_hosk(ThRec *r, ThTm *t, int pol, I10Vec *scope) {
  switch (t->k) {
    case THK_NOT:
      return th_copy(t, th_hosk(r, t->a, -pol, scope), NULL);
    case THK_BIN:
      switch (t->op) {
        case THC_AND:
        case THC_OR:
          return th_copy(t, th_hosk(r, t->a, pol, scope), th_hosk(r, t->b, pol, scope));
        case THC_IMP:
          return th_copy(t, th_hosk(r, t->a, -pol, scope), th_hosk(r, t->b, pol, scope));
        case THC_NOR:
        case THC_NAND:
          return th_copy(t, th_hosk(r, t->a, -pol, scope), th_hosk(r, t->b, -pol, scope));
        default:
          return t;
      }
    case THK_ALL:
    case THK_EX: {
      if ((t->k == THK_EX) == (pol > 0)) {
        I10Vec deps;
        memset(&deps, 0, sizeof deps);
        for (int i = 0; i < scope->n; i++) {
          if (th_occurs(t->a, (ThVar *)scope->v[i])) {
            i10_push(&deps, scope->v[i]);
          }
        }
        ThTy *ty = t->v->ty;
        for (int i = deps.n - 1; i >= 0; i--) {
          ty = th_ty_fun(((ThVar *)deps.v[i])->ty, ty);
        }
        if (deps.n > 0 && th_partial_quant(ty, deps.n)) {
          ThConst *sk = (ThConst *)i10_alloc(sizeof(ThConst));
          sk->name = th_fresh(i10_fmt("thf_sk_%d", ++g_th_nskolem));
          sk->ty = ty;
          sk->minar = -1;
          sk->lam = 1;
          i10_push(&g_th_lams, sk);
          th_add_skolem(r, sk);
          g_thf_npartial++;
          ThEnv env = {t->v, th_spine(th_const_tm(sk), (ThVar **)deps.v, deps.n), NULL};
          return th_hosk(r, th_subst(t->a, &env), pol, scope);
        }
      }
      i10_push(scope, t->v);
      ThTm *body = th_hosk(r, t->a, pol, scope);
      scope->n--;
      return th_copy(t, body, NULL);
    }
    default:
      return t;
  }
}

// Skolemize leading function-typed universal quantifiers of a conjecture
// (! [F : A > B, ...] : body) into fresh THF constants before th_arity runs,
// so fully applied function parameters become direct first-order functions
// without app wrappers or function-extensionality axioms (e.g. SEV002^5).
static ThTm *th_conj_skolem(ThRec *r, ThTm *f) {
  ThTm *cur = f;
  while (cur != NULL && cur->k == THK_ALL && cur->v != NULL &&
         cur->v->ty != NULL && cur->v->ty->fun) {
    ThConst *sk = (ThConst *)i10_alloc(sizeof(ThConst));
    sk->name = th_fresh(i10_fmt("thf_csk_%d", ++g_th_nskolem));
    sk->ty = cur->v->ty;
    sk->minar = -1;
    sk->lam = 1;
    i10_push(&g_th_lams, sk);
    th_add_skolem(r, sk);
    ThEnv env = {cur->v, th_const_tm(sk), NULL};
    cur = th_subst(cur->a, &env);
  }
  return cur;
}

// Partial applications as terms.  A constant c : A1 > ... > An > B,
// first-order at arity m, gets for each k < m at which c @ X1 @ ... @ Xk
// has the type of a bound variable a symbol c_pak of c's type, first-order
// at arity k, defined by ! [X1..Xm] : (c_pak @ X1 @ ... @ Xm = c @ X1 @ ...
// @ Xm): c_pak(X1, ..., Xk) is that partial application as a value, which
// the variable can take (SYO266^5: ? [S] : ... (S @ X) ..., with S := cQ).
// It denotes c, so its definition holds in every model.  At most
// TH_PARTIAL_MAX of them, in the order of the constants.
#define TH_PARTIAL_MAX 256


static void th_put_partial(ThConst *c, int k) {
  ThVar **xs = (ThVar **)i10_alloc(sizeof(ThVar *) * (size_t)c->minar);
  ThTy *ty = c->ty;
  for (int j = 0; j < c->minar; j++) {
    xs[j] = th_var_new("X", ty->dom);
    ty = ty->cod;
  }
  ThConst *p = (ThConst *)i10_alloc(sizeof(ThConst));
  p->name = th_fresh(i10_fmt("%s_pa%d", c->name, k));
  p->ty = c->ty;
  p->minar = k;
  p->lam = 1;
  i10_push(&g_th_lams, p);
  ThTm *lhs = th_spine(th_const_tm(p), xs, c->minar);
  ThTm *rhs = th_spine(th_const_tm(c), xs, c->minar);
  ThTm *f = (ty == g_th_o) ? th_bool(THK_BIN, lhs, rhs, THC_IFF) : th_bool(THK_EQ, lhs, rhs, 0);
  for (int j = c->minar - 1; j >= 0; j--) {
    f = th_bind(THK_ALL, xs[j], f);
  }
  const char *tag = th_fresh(i10_fmt("%s_def", p->name));
  th_put_rec(tag, "axiom", f);
  th_note(tag, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])",
                       th_name_str(p->name, 0)));
}

static void th_put_partials(void) {
  I10Vec cs;
  memset(&cs, 0, sizeof cs);
  for (int i = 0; i < g_th_consts.n; i++) {
    i10_push(&cs, g_th_consts.v[i]);
  }
  for (int i = 0; i < g_th_lams.n; i++) {
    i10_push(&cs, g_th_lams.v[i]);
  }
  int n = 0;
  for (int i = 0; i < cs.n; i++) {
    ThConst *c = (ThConst *)cs.v[i];
    ThTy *ty = c->ty;
    for (int k = 0; k < c->minar && n < TH_PARTIAL_MAX; k++) {
      if (ty->quant) {
        th_put_partial(c, k);
        n++;
        g_thf_npartial++;
      }
      ty = ty->cod;
    }
  }
}

// --- instances among the lifted lambda terms -----------------------------------

// A lifted lambda term ^ [Xs] : bodyJ whose body is another's with its free
// variables Ys := ts, bodyK[Ys := ts] (no t mentioning an Xs), denotes the
// same function as lamK @ ts: ! [Zs] : (lamJ @ Zs = lamK @ ts), Zs the free
// variables of lamJ, holds in every extensional Henkin model.  The equation
// lets a lambda term of the conjecture meet an axiom's: ITP132^1's
// ^ [X] : (times @ (p @ X) @ X) is the instance P := p of an axiom's
// ^ [X] : (times @ (P @ X) @ X), whose lifted symbols lifting alone leaves
// apart.  Only when some t is not a variable: an instance that only
// identifies free variables (QUA004^1's lam7(X) = lam5(X, X)) bridged no
// gap measured and, as a rewrite rule, costs QUA004^1 its 2.9 s proof.  At
// most TH_LAMINST_MAX.
#define TH_LAMINST_MAX 256

typedef struct {
  const I10Vec *pv;  // the pattern's free variables, and what each matched
  ThTm **sub;
  I10Vec pb;         // bound variables of the pattern and the term, paired
  I10Vec tb;
} ThMatch;

static int th_occurs_any(const ThTm *t, const I10Vec *vs) {
  for (int i = 0; i < vs->n; i++) {
    if (th_occurs(t, (const ThVar *)vs->v[i])) {
      return 1;
    }
  }
  return 0;
}

static int th_match(ThMatch *m, const ThTm *p, ThTm *t) {
  if (p->ty != t->ty) {
    return 0;
  }
  switch (p->k) {
    case THK_VAR: {
      for (int i = m->pb.n - 1; i >= 0; i--) {
        if (m->pb.v[i] == p->v) {
          return t->k == THK_VAR && t->v == m->tb.v[i];
        }
      }
      for (int i = 0; i < m->pv->n; i++) {
        if (m->pv->v[i] == p->v) {
          if (m->sub[i] != NULL) {
            return th_tm_eq(m->sub[i], t);
          }
          if (th_occurs_any(t, &m->tb)) {
            return 0;
          }
          m->sub[i] = t;
          return 1;
        }
      }
      return 0;
    }
    case THK_CONST:
      return t->k == THK_CONST && t->c == p->c;
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      if (t->k != p->k || t->v->ty != p->v->ty) {
        return 0;
      }
      i10_push(&m->pb, p->v);
      i10_push(&m->tb, t->v);
      int ok = th_match(m, p->a, t->a);
      m->pb.n--;
      m->tb.n--;
      return ok;
    }
    default:
      if (t->k != p->k || t->op != p->op || (p->a == NULL) != (t->a == NULL) ||
          (p->b == NULL) != (t->b == NULL)) {
        return 0;
      }
      return (p->a == NULL || th_match(m, p->a, t->a)) &&
             (p->b == NULL || th_match(m, p->b, t->b));
  }
}

// m's sub holds room for dk's free variables.
static int th_lam_instance(ThMatch *m, const ThDef *dj, const ThDef *dk) {
  if (dk->ty != dj->ty || dk->xs.n != dj->xs.n || dk->fv.n == 0) {
    return 0;
  }
  m->pv = &dk->fv;
  memset(m->sub, 0, sizeof(ThTm *) * (size_t)dk->fv.n);
  m->pb.n = 0;
  m->tb.n = 0;
  for (int i = 0; i < dk->xs.n; i++) {
    if (((ThVar *)dk->xs.v[i])->ty != ((ThVar *)dj->xs.v[i])->ty) {
      return 0;
    }
    i10_push(&m->pb, dk->xs.v[i]);
    i10_push(&m->tb, dj->xs.v[i]);
  }
  if (!th_match(m, dk->body, dj->body)) {
    return 0;
  }
  int term = 0;
  for (int i = 0; i < dk->fv.n && !term; i++) {
    term = m->sub[i]->k != THK_VAR;
  }
  if (!term) {
    return 0;
  }
  ThTm *rhs = th_const_tm(dk->c);
  for (int i = 0; i < dk->fv.n; i++) {
    rhs = th_app_raw(rhs, m->sub[i]);
  }
  ThTm *lhs = th_spine(th_const_tm(dj->c), (ThVar **)dj->fv.v, dj->fv.n);
  ThTm *f = th_bool(THK_EQ, lhs, rhs, 0);
  for (int i = dj->fv.n - 1; i >= 0; i--) {
    f = th_bind(THK_ALL, (ThVar *)dj->fv.v[i], f);
  }
  ThDef *d = (ThDef *)i10_alloc(sizeof(ThDef));
  d->tag = th_fresh(i10_fmt("%s_%s", dj->c->name, dk->c->name));
  d->f = f;
  i10_push(&g_th_defs, d);
  th_note(d->tag, i10_fmt("inference(lambda_instance, [status(thm)], [%s, %s])", dj->tag, dk->tag));
  return 1;
}

static void th_lam_instances(void) {
  int n = g_th_defs.n;
  int nfv = 0;
  for (int i = 0; i < n; i++) {
    const ThDef *d = (const ThDef *)g_th_defs.v[i];
    if (d->c != NULL && d->fv.n > nfv) {
      nfv = d->fv.n;
    }
  }
  if (nfv == 0) {
    return;
  }
  ThMatch m;
  memset(&m, 0, sizeof m);
  m.sub = (ThTm **)i10_alloc(sizeof(ThTm *) * (size_t)nfv);
  int made = 0;
  for (int j = 0; j < n && made < TH_LAMINST_MAX; j++) {
    const ThDef *dj = (const ThDef *)g_th_defs.v[j];
    for (int k = 0; dj->c != NULL && k < n && made < TH_LAMINST_MAX; k++) {
      const ThDef *dk = (const ThDef *)g_th_defs.v[k];
      if (k != j && dk->c != NULL) {
        made += th_lam_instance(&m, dj, dk);
      }
    }
  }
}

// Abstractions of the conjecture's formulas as terms
// (THVM_ATP_THF_ABSTRACTIONS).  A predicate variable often takes a formula of
// the problem abstracted over some of its variables: a closure or induction
// proof instantiates Xp := ^ [X, Y] : ((r @ X @ Y) | (X = Y)), the formula
// the conjecture states of its X and Y (SEV074^5), or an induction the
// statement of its conclusion about its variable (ANA129^1).  For each
// subformula psi of the conjecture (atoms and equations included) and each
// type A1 > ... > An > $o (n <= TH_ABS_ARGS) of a bound variable, every
// choice of distinct free
// variables X1..Xn of psi of those types gets a symbol absK of arity m,
// defined by ! [Y1..Ym, X1..Xn] : (absK(Y1, ..., Ym) @ X1 @ ... @ Xn <=> psi)
// for the other free variables Ys of psi: it denotes the lambda term
// ^ [Ys, Xs] : psi, so its definition holds in every Henkin model, like a
// lifted lambda term's.  One per shape, at most TH_ABS_MAX, none that is
// the head of an atom up to eta.
#define TH_ABS_MAX  64
#define TH_ABS_ARGS 3

typedef struct {
  I10StrSet seen;
  I10Vec    preds;  // ThTy *: the predicate types of bound variables
  int       n;
  int       dry;    // count them only
} ThAbs;

// psi is h @ ... @ X1 @ ... @ Xn: its abstraction is h itself, up to eta.
static int th_abs_eta(const ThTm *psi, ThVar **xs, int n) {
  for (int i = n - 1; i >= 0; i--) {
    if (psi->k != THK_APP || psi->b->k != THK_VAR || psi->b->v != xs[i]) {
      return 0;
    }
    psi = psi->a;
  }
  return 1;
}

static void th_put_abs(ThAbs *a, ThTm *psi, ThVar **xs, int n) {
  if (th_abs_eta(psi, xs, n)) {
    return;
  }
  TpBuf key;
  memset(&key, 0, sizeof key);
  I10Vec bound;
  memset(&bound, 0, sizeof bound);
  I10Vec ys;
  memset(&ys, 0, sizeof ys);
  for (int i = 0; i < n; i++) {
    i10_push(&bound, xs[i]);
    const char *s = i10_fmt("x%d ", xs[i]->ty->id);
    tp_buf_put(&key, s, strlen(s));
  }
  th_key(&key, psi, &bound, &ys);
  const char *k = i10_strn(key.s, key.n);
  free(key.s);
  if (i10_ss_has(&a->seen, k)) {
    return;
  }
  i10_ss_add(&a->seen, k);
  if (a->dry) {
    a->n++;
    return;
  }
  ThTy *ty = psi->ty;
  for (int i = n - 1; i >= 0; i--) {
    ty = th_ty_fun(xs[i]->ty, ty);
  }
  for (int i = ys.n - 1; i >= 0; i--) {
    ty = th_ty_fun(((ThVar *)ys.v[i])->ty, ty);
  }
  ThConst *c = (ThConst *)i10_alloc(sizeof(ThConst));
  c->name = th_fresh(i10_fmt("abs%d", ++a->n));
  c->ty = ty;
  c->minar = ys.n;
  c->lam = 1;
  i10_push(&g_th_lams, c);
  ThTm *lhs = th_spine(th_spine(th_const_tm(c), (ThVar **)ys.v, ys.n), xs, n);
  ThTm *f = th_bool(THK_BIN, lhs, psi, THC_IFF);
  for (int i = n - 1; i >= 0; i--) {
    f = th_bind(THK_ALL, xs[i], f);
  }
  for (int i = ys.n - 1; i >= 0; i--) {
    f = th_bind(THK_ALL, (ThVar *)ys.v[i], f);
  }
  const char *tag = th_fresh(i10_fmt("%s_def", c->name));
  th_put_rec(tag, "axiom", f);
  th_note(tag, i10_fmt("introduced(definition, [new_symbols(definition, [%s])])", c->name));
}

// Every choice of distinct variables of fv for the argument types of pt.
static void th_abs_choose(ThAbs *a, ThTm *psi, const I10Vec *fv, const ThTy *pt, ThVar **xs,
                          int k) {
  if (!pt->fun) {
    th_put_abs(a, psi, xs, k);
    return;
  }
  for (int i = 0; i < fv->n && a->n < TH_ABS_MAX; i++) {
    ThVar *v = (ThVar *)fv->v[i];
    int taken = v->ty != pt->dom;
    for (int j = 0; j < k && !taken; j++) {
      taken = xs[j] == v;
    }
    if (!taken) {
      xs[k] = v;
      th_abs_choose(a, psi, fv, pt->cod, xs, k + 1);
    }
  }
}

static void th_abs_walk(ThAbs *a, ThTm *t) {
  switch (t->k) {
    case THK_NOT:
    case THK_BIN:
    case THK_ALL:
    case THK_EX:
    case THK_EQ:
    case THK_APP:
      break;
    default:
      return;
  }
  TpBuf key;
  memset(&key, 0, sizeof key);
  I10Vec bound;
  memset(&bound, 0, sizeof bound);
  I10Vec fv;
  memset(&fv, 0, sizeof fv);
  th_key(&key, t, &bound, &fv);
  free(key.s);
  for (int i = 0; i < a->preds.n && a->n < TH_ABS_MAX; i++) {
    ThVar *xs[TH_ABS_ARGS];
    th_abs_choose(a, t, &fv, (const ThTy *)a->preds.v[i], xs, 0);
  }
  switch (t->k) {
    case THK_NOT:
    case THK_ALL:
    case THK_EX:
      th_abs_walk(a, t->a);
      break;
    case THK_EQ:
      if (t->a->ty != g_th_o) {
        break;
      }
      th_abs_walk(a, t->a);
      th_abs_walk(a, t->b);
      break;
    case THK_BIN:
      th_abs_walk(a, t->a);
      th_abs_walk(a, t->b);
      break;
    default:
      break;
  }
}

static void th_put_abstractions(int dry) {
  ThAbs a;
  memset(&a, 0, sizeof a);
  a.dry = dry;
  th_mark_quants();
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *t = (ThTy *)g_th_tys.v[i];
    const ThTy *r = t;
    int n = 0;
    while (r->fun && n <= TH_ABS_ARGS) {
      r = r->cod;
      n++;
    }
    if (t->quant && t->fun && n <= TH_ABS_ARGS && r == g_th_o) {
      i10_push(&a.preds, t);
    }
  }
  if (a.preds.n == 0) {
    return;
  }
  for (int i = 0; i < g_th_recs.n && a.n < TH_ABS_MAX; i++) {
    ThRec *r = (ThRec *)g_th_recs.v[i];
    if (!r->drop && strcmp(r->role, "conjecture") == 0) {
      th_abs_walk(&a, r->f);
    }
  }
  g_thf_nabs = a.n;
}

__attribute__((noinline)) static void th_run(const char *text, int project) {
  thf_read(text);
  if (project && g_th_polymorphic) {
    i10_fail(I10_RC_INPUT, "first-order projection requires monomorphic types");
  }
  if (g_th_polymorphic) {
    th_monomorphize();
  }
  if (g_th_recs.n == 0) {
    i10_fail(I10_RC_INPUT, "no formula records");
  }
  if (th_all_tautologies()) {
    g_cli_thf_trivial_sat = 1;
  }
  th_description_axioms();
  th_unfold_plan(g_th_unfold_on, project);
  g_th_nskolem = 0;
  int partial = g_thf_partial;
  {
    const char *e = getenv("THVM_ATP_THF_PARTIAL");
    if (e != NULL && e[0] != '\0') {
      partial = e[0] != '0';
    }
  }
  const char *ce = getenv("THVM_ATP_THF_COMP");
  int comp = g_thf_comprehension || (ce != NULL && ce[0] != '\0' && ce[0] != '0');
  int targets = 0;
  for (int i = 0; i < g_th_recs.n; i++) {
    ThRec *r = (ThRec *)g_th_recs.v[i];
    if (!r->drop) {
      ThTm *nf = th_ext(th_norm(r->f), comp);
      if (project) {
        if (!th_individual_formula(nf)) {
          if (r->conj || !strcmp(r->role, "negated_conjecture")) {
            i10_fail(I10_RC_INPUT, "higher-order goal in first-order projection");
          }
          r->drop = 1;
          continue;
        }
        targets += r->conj;
        r->f = nf;
        continue;
      }
      r->f = th_lift(nf);
      if (strcmp(r->role, "conjecture") == 0) {
        r->f = th_conj_skolem(r, r->f);
      }
    }
  }
  if (project && (targets != 1 || !g_th_nunfold)) {
    i10_fail(I10_RC_INPUT, "first-order projection needs definitions and one conjecture");
  }
  th_lam_instances();
  if (partial) {
    th_mark_quants();
    I10Vec scope;
    memset(&scope, 0, sizeof scope);
    for (int i = 0; i < g_th_recs.n; i++) {
      ThRec *r = (ThRec *)g_th_recs.v[i];
      if (!r->drop) {
        r->f = th_hosk(r, r->f, strcmp(r->role, "conjecture") == 0 ? -1 : 1, &scope);
      }
    }
    th_mark_quants();
  }
  for (int i = 0; i < g_th_recs.n; i++) {
    const ThRec *r = (const ThRec *)g_th_recs.v[i];
    if (!r->drop) {
      th_arity(r->f);
    }
  }
  for (int i = 0; i < g_th_defs.n; i++) {
    th_arity(((ThDef *)g_th_defs.v[i])->f);
  }
  for (int i = 0; i < g_th_recs.n; i++) {
    const ThRec *r = (const ThRec *)g_th_recs.v[i];
    if (!r->drop) {
      th_note_rec(r);
      th_put_rec(r->tag, r->role, r->f);
    }
  }
  for (int i = 0; i < g_th_defs.n; i++) {
    const ThDef *d = (const ThDef *)g_th_defs.v[i];
    th_put_rec(d->tag, "axiom", d->f);
  }
  int problem_ho_var = g_thf_has_ho_var;
  if (partial) {
    th_put_partials();
  }
  {
    const char *e = getenv("THVM_ATP_THF_COMPREHENSION");
    if (g_thf_comprehension || (e != NULL && e[0] != '\0' && e[0] != '0')) {
      th_put_comprehension();
    }
    e = getenv("THVM_ATP_THF_ABSTRACTIONS");
    th_put_abstractions(!g_thf_abstractions && (e == NULL || e[0] == '\0' || e[0] == '0'));
  }
  // Every function sort in use gets extensionality, which may use more.
  I10StrSet done;
  memset(&done, 0, sizeof done);
  for (int changed = 1; changed;) {
    changed = 0;
    th_mark_sigs();
    for (int i = 0; i < g_th_tys.n; i++) {
      ThTy *t = (ThTy *)g_th_tys.v[i];
      const char *key = i10_fmt("%d", t->id);
      if (t->fun && t->used && !i10_ss_has(&done, key)) {
        i10_ss_add(&done, key);
        th_put_ext(t);
        changed = 1;
      }
    }
  }
  g_thf_has_ho_var = problem_ho_var;
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *t = (ThTy *)g_th_tys.v[i];
    if (t->used && (t->fun || t->name[0] != '$')) {
      th_put_decl(th_sort(t), 1);
    }
  }
  for (int i = 0; i < g_th_tys.n; i++) {
    ThTy *t = (ThTy *)g_th_tys.v[i];
    if (t->app != NULL) {
      ThTy *args[2] = {t, t->dom};
      th_put_decl(t->app, 0);
      th_put_sig(args, 2, t->cod);
    }
  }
  I10Vec all;
  memset(&all, 0, sizeof all);
  for (int i = 0; i < g_th_consts.n; i++) {
    i10_push(&all, g_th_consts.v[i]);
  }
  for (int i = 0; i < g_th_lams.n; i++) {
    i10_push(&all, g_th_lams.v[i]);
  }
  for (int i = 0; i < all.n; i++) {
    const ThConst *c = (const ThConst *)all.v[i];
    if (c->minar < 0) {
      continue;
    }
    ThTy **args = (ThTy **)i10_alloc(sizeof(ThTy *) * (size_t)(c->minar + 1));
    ThTy *ty = c->ty;
    for (int j = 0; j < c->minar; j++) {
      args[j] = ty->dom;
      ty = ty->cod;
    }
    th_put_decl(c->name, 0);
    th_put_sig(args, c->minar, ty);
  }
}

// Is there a thf( record in the preprocessed (comment-free) text?
static int thf_has_record(const char *text) {
  if (strstr(text, "thf(") == NULL) {
    return 0;
  }
  for (const char *p = text; *p != '\0'; p++) {
    if (*p == '\'' || *p == '"') {
      const char *e = tp_quote_end(p);
      if (e == NULL) {
        return 0;
      }
      p = e;
      continue;
    }
    if (p[0] == 't' && p[1] == 'h' && p[2] == 'f' && p[3] == '(' &&
        (p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_'))) {
      return 1;
    }
  }
  return 0;
}

static void th_reset(void) {
  i10_reset();
  g_th_nodes     = 0;
  g_th_node_limit = TH_NODE_MAX;
  g_th_too_large = 0;
  g_th_nunfold   = 0;
  g_thf_npartial = 0;
  g_thf_nabs     = 0;
  g_cli_thf_trivial_sat = 0;
  memset(&g_th_tys, 0, sizeof g_th_tys);
  memset(&g_th_tymap, 0, sizeof g_th_tymap);
  memset(&g_th_ctormap, 0, sizeof g_th_ctormap);
  memset(&g_th_ctors, 0, sizeof g_th_ctors);
  memset(&g_th_constmap, 0, sizeof g_th_constmap);
  memset(&g_th_consts, 0, sizeof g_th_consts);
  memset(&g_th_recs, 0, sizeof g_th_recs);
  memset(&g_th_names, 0, sizeof g_th_names);
  memset(&g_th_scope, 0, sizeof g_th_scope);
  g_th_polymorphic = 0;
  memset(&g_th_defs, 0, sizeof g_th_defs);
  memset(&g_th_lamkey, 0, sizeof g_th_lamkey);
  memset(&g_th_lams, 0, sizeof g_th_lams);
  memset(&g_th_vnames, 0, sizeof g_th_vnames);
  memset(&g_th_vnext, 0, sizeof g_th_vnext);
  memset(&g_th_unfolded, 0, sizeof g_th_unfolded);
  memset(&g_th_out, 0, sizeof g_th_out);
  memset(&g_th_head, 0, sizeof g_th_head);
  g_th_ndecl = 0;
  for (int i = 0; i < g_th_nnote; i++) {
    free(g_th_note_rec[i]);
    free(g_th_note_src[i]);
  }
  g_th_nnote = 0;
}

// The problem's tff() translation (text is freed), or a give-up naming what
// is outside TH0.  When unfolding the definitions makes a term too large, the
// encoding is redone with the definitions kept as axioms.  The result is
// malloc'd.
static char *thf_encode_tff_mode(char *text, int project) {
  g_th_unfold_on = 1;
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    i10_arena_free();
    free(g_th_out.s);
    free(g_th_head.s);
    if (project || !(g_th_too_large && g_th_unfold_on && g_th_nunfold > 0)) {
      char why[sizeof g_i10_msg + 32];
      snprintf(why, sizeof why, "higher-order input: %s", g_i10_msg);
      free(text);
      tp_giveup(why);
    }
    g_th_unfold_on = 0;
    th_reset();
  }
  th_run(text, project);
  i10_arena_free();
  free(text);
  tp_buf_put(&g_th_head, "", 0);
  if (g_th_out.s != NULL) {
    tp_buf_put(&g_th_head, g_th_out.s, g_th_out.n);
  }
  free(g_th_out.s);
  return g_th_head.s;
}

static char *thf_encode_tff(char *text) {
  return thf_encode_tff_mode(text, 0);
}

// The problem with its thf records encoded in TF0 and erased to fof (text
// is freed), or a give-up.  The result is malloc'd.
static char *thf_encode_mode(char *text, int project) {
  g_cli_thf = 1;
  char *out = tff_erase(thf_encode_tff_mode(text, project));
  for (int i = 0; i < g_th_nnote; i++) {
    prov_intro_note(g_th_note_rec[i], g_th_note_src[i]);
  }
  return out;
}

static char *thf_encode(char *text) {
  return thf_encode_mode(text, 0);
}

#include "thf_include.c"
#include "thf_witness.c"
#include "thf_model.c"
