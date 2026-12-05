// ===================================================================
// TPTP THF (TH0) reader: thf() records to simply typed lambda terms
// ===================================================================
//
// The reader of the higher-order front end (thf_encode.c), on the
// preprocessed text (includes spliced, comments dropped).  It reads TH0:
// base types ($i, $o and declared $tType constants), function types A > B,
// typed constants, typed binders (! ? ^), application @, the connectives,
// = and != at any type, $true and $false, and the connectives as terms:
// (~), (&), (=) and the rest, !! and ?? (the quantifiers as functions).
// Each term is typed as it is read, and a connective used as a term is
// expanded to the lambda term it denotes, applied to the arguments it has:
// (&) @ A reads ^ [Y: $o] : (A & Y), !! @ F reads ! [X: t] : (F @ X).
// What lies outside TH0 is refused through i10_fail with the reason: TH1
// (!> and type variables), description (@-), products,
// numbers and arithmetic, $ite and $let, sequents, tuples and the
// non-classical logic records.

enum {
  THT_EOF, THT_ATOM, THT_VAR, THT_NUM, THT_DOLLAR, THT_DQ,
  THT_LP, THT_RP, THT_LB, THT_RB, THT_COMMA, THT_DOT, THT_COLON,
  THT_OR, THT_AND, THT_NOT, THT_IFF, THT_IMP, THT_FOL, THT_XOR, THT_NOR, THT_NAND,
  THT_EQ, THT_NEQ, THT_ALL, THT_EX, THT_LAM, THT_APPLY, THT_PI, THT_SIGMA,
  THT_GT, THT_STAR, THT_PLUS, THT_CHOICE, THT_DESC, THT_TH1, THT_OTHER
};

// Term kinds.  A formula is a term of type $o.  THK_CONN is a connective
// read as a term, before the application that expands it (th_apply).
enum {
  THK_VAR, THK_CONST, THK_APP, THK_LAM, THK_ALL, THK_EX, THK_NOT, THK_BIN,
  THK_EQ, THK_TRUE, THK_FALSE, THK_CONN
};

// Binary connectives (THK_BIN); <= reads as => with its sides swapped.
// THC_NEQ, THC_PI and THC_SIGMA only name connectives read as terms.
enum { THC_AND, THC_OR, THC_IMP, THC_IFF, THC_XOR, THC_NOR, THC_NAND, THC_FOL,
       THC_NOT, THC_EQ, THC_NEQ, THC_PI, THC_SIGMA };

typedef struct ThTy ThTy;
struct ThTy {
  int fun;
  const char *name;   // a base type's name
  ThTy *dom;
  ThTy *cod;
  int id;
  const char *sort;   // its TF0 sort, given at emission
  const char *app;    // a function type's application symbol, given at emission
  int used;           // the sort occurs in the translation
  struct ThConst *choice;
};

typedef struct ThVar {
  const char *name;
  ThTy *ty;
  const char *out;    // printed name, given at emission
} ThVar;

typedef struct ThConst {
  const char *name;
  ThTy *ty;
  int minar;          // fewest arguments it is applied to; -1 when unused
  int lam;            // a lifted lambda (thf_encode.c)
  struct ThTm *def;   // its definition, when unfolded (thf_encode.c)
  const char *deftag; // the definition's record
  int busy;
  int seen;           // unfolded into the record at hand
} ThConst;

typedef struct ThTm ThTm;
struct ThTm {
  int k;
  int op;             // THK_BIN, THK_CONN: THC_*
  ThTy *ty;
  ThVar *v;           // THK_VAR, and the binder of THK_LAM, THK_ALL, THK_EX
  ThConst *c;         // THK_CONST
  ThTm *a;            // THK_APP function; body; THK_NOT, THK_BIN, THK_EQ left side
  ThTm *b;            // THK_APP argument; THK_BIN, THK_EQ right side
};

typedef struct ThRec {
  const char *tag;
  const char *role;
  int conj;
  int drop;           // a definition unfolded everywhere (thf_encode.c)
  ThTm *f;
} ThRec;

typedef struct ThParser {
  const char *p;
  int line;
  int tok;
  const char *text;
  int nest;
} ThParser;

static I10Vec    g_th_tys;      // ThTy *, by id
static I10StrMap g_th_tymap;    // base name or "dom>cod" ids -> 1 + id
static I10StrMap g_th_constmap; // constant name -> 1 + index into g_th_consts
static I10Vec    g_th_consts;   // ThConst *
static I10Vec    g_th_recs;     // ThRec *
static I10StrSet g_th_names;    // every record, constant and type name
static I10Vec    g_th_scope;    // ThVar *, innermost last
static ThTy     *g_th_i;
static ThTy     *g_th_o;

static _Noreturn void th_syntax(const ThParser *ps, const char *what) {
  i10_fail(I10_RC_INPUT, "%s:%d: %s", g_cli_probpath != NULL ? g_cli_probpath : "thf", ps->line,
           what);
}

static ThTy *th_ty_new(const char *key, int fun, const char *name, ThTy *dom, ThTy *cod) {
  int *slot = i10_sm_slot(&g_th_tymap, key);
  if (*slot != 0) {
    return (ThTy *)g_th_tys.v[*slot - 1];
  }
  ThTy *t = (ThTy *)i10_alloc(sizeof(ThTy));
  t->fun = fun;
  t->name = name;
  t->dom = dom;
  t->cod = cod;
  t->id = g_th_tys.n;
  i10_push(&g_th_tys, t);
  *i10_sm_slot(&g_th_tymap, key) = g_th_tys.n;
  return t;
}

static ThTy *th_ty_base(const char *name) {
  return th_ty_new(name, 0, name, NULL, NULL);
}

static ThTy *th_ty_fun(ThTy *dom, ThTy *cod) {
  return th_ty_new(i10_fmt("%d>%d", dom->id, cod->id), 1, NULL, dom, cod);
}

static int th_ty_declared(const char *name) {
  int *slot = i10_sm_slot(&g_th_tymap, name);
  return *slot != 0;
}

// --- lexer -----------------------------------------------------------------

static void th_lex(ThParser *ps) {
  const char *p = ps->p;
  for (;;) {
    while (*p != '\0' && isspace((unsigned char)*p)) {
      if (*p == '\n') {
        ps->line++;
      }
      p++;
    }
    if (*p == '%') {
      while (*p != '\0' && *p != '\n') {
        p++;
      }
      continue;
    }
    if (p[0] == '/' && p[1] == '*') {
      p += 2;
      while (*p != '\0' && !(p[0] == '*' && p[1] == '/')) {
        if (*p == '\n') {
          ps->line++;
        }
        p++;
      }
      if (*p != '\0') {
        p += 2;
      }
      continue;
    }
    break;
  }
  ps->text = NULL;
  const char *s = p;
  char c = *p;
  static const struct {
    const char *op;
    int tok;
  } k_ops[] = {
    {"<=>", THT_IFF}, {"<~>", THT_XOR}, {"@@+", THT_CHOICE}, {"@@-", THT_DESC},
    {"-->", THT_OTHER}, {"=>", THT_IMP}, {"<=", THT_FOL}, {"~|", THT_NOR}, {"~&", THT_NAND},
    {"!=", THT_NEQ}, {"!!", THT_PI}, {"??", THT_SIGMA}, {"!>", THT_TH1}, {"?*", THT_TH1},
    {"@+", THT_CHOICE}, {"@-", THT_DESC}, {"@=", THT_OTHER}, {":=", THT_OTHER},
    {"<<", THT_OTHER},
  };
  if (c == '\0') {
    ps->tok = THT_EOF;
  } else if (isalnum((unsigned char)c)) {
    while (i10_word_char(*p)) {
      p++;
    }
    ps->text = i10_strn(s, (size_t)(p - s));
    ps->tok = islower((unsigned char)c) ? THT_ATOM : isupper((unsigned char)c) ? THT_VAR : THT_NUM;
  } else if (c == '$') {
    while (*p == '$') {
      p++;
    }
    while (i10_word_char(*p)) {
      p++;
    }
    ps->text = i10_strn(s, (size_t)(p - s));
    ps->tok = THT_DOLLAR;
  } else if (c == '\'' || c == '"') {
    const char *e = p + 1;
    while (*e != '\0' && *e != c) {
      e += (*e == '\\' && e[1] != '\0') ? 2 : 1;
    }
    if (*e != c) {
      ps->p = e;
      th_syntax(ps, "unterminated quoted token");
    }
    char *buf = (char *)i10_alloc((size_t)(e - p));
    size_t n = 0;
    for (p++; p < e; p++) {
      if (*p == '\\' && p + 1 < e) {
        p++;
      }
      if (*p == '\n') {
        ps->line++;
      }
      buf[n++] = *p;
    }
    p = e + 1;
    buf[n] = '\0';
    ps->text = buf;
    ps->tok = (c == '\'') ? THT_ATOM : THT_DQ;
  } else {
    ps->tok = -1;
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++) {
      size_t n = strlen(k_ops[i].op);
      if (strncmp(p, k_ops[i].op, n) == 0) {
        p += n;
        ps->tok = k_ops[i].tok;
        ps->text = k_ops[i].op;
        break;
      }
    }
    if (ps->tok < 0) {
      p++;
      switch (c) {
        case '(': ps->tok = THT_LP; break;
        case ')': ps->tok = THT_RP; break;
        case '[': ps->tok = THT_LB; break;
        case ']': ps->tok = THT_RB; break;
        case ',': ps->tok = THT_COMMA; break;
        case '.': ps->tok = THT_DOT; break;
        case ':': ps->tok = THT_COLON; break;
        case '|': ps->tok = THT_OR; break;
        case '&': ps->tok = THT_AND; break;
        case '~': ps->tok = THT_NOT; break;
        case '=': ps->tok = THT_EQ; break;
        case '!': ps->tok = THT_ALL; break;
        case '?': ps->tok = THT_EX; break;
        case '^': ps->tok = THT_LAM; break;
        case '@': ps->tok = THT_APPLY; break;
        case '>': ps->tok = THT_GT; break;
        case '*': ps->tok = THT_STAR; break;
        case '+': ps->tok = THT_PLUS; break;
        default: ps->tok = THT_OTHER; break;
      }
    }
  }
  ps->p = p;
}

static void th_expect(ThParser *ps, int tok, const char *what) {
  if (ps->tok != tok) {
    th_syntax(ps, i10_fmt("expected %s", what));
  }
  th_lex(ps);
}

static void th_nest_in(ThParser *ps) {
  if (++ps->nest > I10_NEST_MAX) {
    th_syntax(ps, "nesting too deep");
  }
}

// --- types -----------------------------------------------------------------

static ThTy *th_p_type(ThParser *ps);

static ThTy *th_p_type_unit(ThParser *ps) {
  switch (ps->tok) {
    case THT_LP: {
      th_lex(ps);
      th_nest_in(ps);
      ThTy *t = th_p_type(ps);
      ps->nest--;
      th_expect(ps, THT_RP, "')' closing a type");
      return t;
    }
    case THT_DOLLAR: {
      const char *n = ps->text;
      th_lex(ps);
      if (strcmp(n, "$i") == 0) {
        return g_th_i;
      }
      if (strcmp(n, "$o") == 0) {
        return g_th_o;
      }
      th_syntax(ps, i10_fmt("type %s is outside TH0", n));
    }
    case THT_ATOM: {
      const char *n = ps->text;
      if (!th_ty_declared(n)) {
        th_syntax(ps, i10_fmt("undeclared type %s", n));
      }
      th_lex(ps);
      return th_ty_base(n);
    }
    case THT_TH1:
      th_syntax(ps, "polymorphic type (TH1)");
    case THT_VAR:
      th_syntax(ps, "type variable (TH1)");
    default:
      th_syntax(ps, "expected a type");
  }
}

static ThTy *th_p_type(ThParser *ps) {
  ThTy *t = th_p_type_unit(ps);
  if (ps->tok == THT_STAR || ps->tok == THT_PLUS) {
    th_syntax(ps, "product or sum type");
  }
  if (ps->tok != THT_GT) {
    return t;
  }
  th_lex(ps);
  th_nest_in(ps);
  ThTy *r = th_p_type(ps);
  ps->nest--;
  return th_ty_fun(t, r);
}

// thf(name, type, c: t) or thf(name, type, t: $tType), the typing maybe in
// parentheses.
static void th_p_typing(ThParser *ps) {
  int paren = 0;
  while (ps->tok == THT_LP) {
    th_lex(ps);
    paren++;
  }
  if (ps->tok != THT_ATOM) {
    th_syntax(ps, "expected a symbol in a type declaration");
  }
  const char *name = ps->text;
  th_lex(ps);
  th_expect(ps, THT_COLON, "':'");
  if (ps->tok == THT_DOLLAR && strcmp(ps->text, "$tType") == 0) {
    th_lex(ps);
    if (ps->tok == THT_GT) {
      th_syntax(ps, "type constructor (TH1)");
    }
    if (strcmp(name, "$i") != 0 && strcmp(name, "$o") != 0) {
      th_ty_base(name);
      i10_ss_add(&g_th_names, name);
    }
  } else {
    ThTy *t = th_p_type(ps);
    int *slot = i10_sm_slot(&g_th_constmap, name);
    if (*slot != 0) {
      ThConst *old = (ThConst *)g_th_consts.v[*slot - 1];
      if (old->ty != t) {
        th_syntax(ps, i10_fmt("%s declared with two types", name));
      }
    } else {
      ThConst *c = (ThConst *)i10_alloc(sizeof(ThConst));
      c->name = name;
      c->ty = t;
      c->minar = -1;
      i10_push(&g_th_consts, c);
      *i10_sm_slot(&g_th_constmap, name) = g_th_consts.n;
      i10_ss_add(&g_th_names, name);
    }
  }
  while (paren-- > 0) {
    th_expect(ps, THT_RP, "')'");
  }
}

// --- terms -----------------------------------------------------------------

static ThTm *th_tm(int k, ThTy *ty) {
  ThTm *t = (ThTm *)i10_alloc(sizeof(ThTm));
  t->k = k;
  t->ty = ty;
  return t;
}

static ThVar *th_var_new(const char *name, ThTy *ty) {
  ThVar *v = (ThVar *)i10_alloc(sizeof(ThVar));
  v->name = name;
  v->ty = ty;
  return v;
}

static ThTm *th_var_tm(ThVar *v) {
  ThTm *t = th_tm(THK_VAR, v->ty);
  t->v = v;
  return t;
}

static ThTm *th_const_tm(ThConst *c) {
  ThTm *t = th_tm(THK_CONST, c->ty);
  t->c = c;
  return t;
}

static ThTm *th_bool(int k, ThTm *a, ThTm *b, int op) {
  ThTm *t = th_tm(k, g_th_o);
  t->a = a;
  t->b = b;
  t->op = op;
  return t;
}

static ThTm *th_bind(int k, ThVar *v, ThTm *body) {
  ThTm *t = th_tm(k, (k == THK_LAM) ? th_ty_fun(v->ty, body->ty) : g_th_o);
  t->v = v;
  t->a = body;
  return t;
}

static ThTm *th_app_raw(ThTm *f, ThTm *x) {
  ThTm *t = th_tm(THK_APP, f->ty->cod);
  t->a = f;
  t->b = x;
  return t;
}

static ThTm *th_choice(ThVar *v, ThTm *predicate) {
  ThTy *domain = v->ty;
  if (domain->choice == NULL) {
    ThConst *c = (ThConst *)i10_alloc(sizeof(ThConst));
    c->name = i10_fmt("thf_choice_%d", domain->id);
    c->ty = th_ty_fun(predicate->ty, domain);
    c->minar = -1;
    domain->choice = c;
  }
  return th_app_raw(th_const_tm(domain->choice), predicate);
}

static void th_need_o(const ThTm *t) {
  if (t->ty != g_th_o) {
    i10_fail(I10_RC_INPUT, "ill-typed: a connective's operand is not of type $o");
  }
}

static ThTm *th_eq(ThTm *a, ThTm *b) {
  if (a->ty != b->ty) {
    i10_fail(I10_RC_INPUT, "ill-typed: the sides of an equation have different types");
  }
  return th_bool(THK_EQ, a, b, 0);
}

static ThTm *th_binop(int op, ThTm *a, ThTm *b) {
  th_need_o(a);
  th_need_o(b);
  if (op == THC_FOL) {
    return th_bool(THK_BIN, b, a, THC_IMP);
  }
  return th_bool(THK_BIN, a, b, op);
}

static ThTm *th_not(ThTm *a) {
  th_need_o(a);
  return th_bool(THK_NOT, a, NULL, 0);
}

static ThTm *th_conn_tm(int op) {
  ThTm *t = th_tm(THK_CONN, NULL);
  t->op = op;
  return t;
}

static ThTm *th_apply(ThTm *h, ThTm **args, int n);

// A connective read as a term, applied to the n arguments it has: missing
// arguments become lambda binders.
static ThTm *th_conn_apply(int op, ThTm **args, int n, int *used) {
  ThTm *x[2] = {NULL, NULL};
  int need = 2;
  switch (op) {
    case THC_NOT:
      need = 1;
      break;
    case THC_PI:
    case THC_SIGMA: {
      need = 1;
      if (n < 1) {
        i10_fail(I10_RC_INPUT, "!! or ?? without an argument (its type is unknown)");
      }
      ThTm *f = th_apply(args[0], NULL, 0);
      if (!f->ty->fun || f->ty->cod != g_th_o) {
        i10_fail(I10_RC_INPUT, "ill-typed: !! or ?? applied to a non-predicate");
      }
      ThVar *v = th_var_new("X", f->ty->dom);
      *used = 1;
      return th_bind(op == THC_PI ? THK_ALL : THK_EX, v, th_app_raw(f, th_var_tm(v)));
    }
    case THC_EQ:
    case THC_NEQ:
      if (n < 1) {
        i10_fail(I10_RC_INPUT, "(=) without arguments (its type is unknown)");
      }
      break;
    default:
      break;
  }
  ThVar *bv[2] = {NULL, NULL};
  for (int i = 0; i < need; i++) {
    if (i < n) {
      x[i] = th_apply(args[i], NULL, 0);
    } else {
      ThTy *ty = (op == THC_EQ || op == THC_NEQ) ? x[0]->ty : g_th_o;
      bv[i] = th_var_new(i == 0 ? "X" : "Y", ty);
      x[i] = th_var_tm(bv[i]);
    }
  }
  ThTm *body;
  switch (op) {
    case THC_NOT:
      body = th_not(x[0]);
      break;
    case THC_EQ:
      body = th_eq(x[0], x[1]);
      break;
    case THC_NEQ:
      body = th_not(th_eq(x[0], x[1]));
      break;
    default:
      body = th_binop(op, x[0], x[1]);
      break;
  }
  for (int i = need - 1; i >= 0; i--) {
    if (bv[i] != NULL) {
      body = th_bind(THK_LAM, bv[i], body);
    }
  }
  *used = (n < need) ? n : need;
  return body;
}

// h applied to args, type-checked; a connective head is expanded.
static ThTm *th_apply(ThTm *h, ThTm **args, int n) {
  int i = 0;
  if (h->k == THK_CONN) {
    h = th_conn_apply(h->op, args, n, &i);
  }
  for (; i < n; i++) {
    ThTm *x = th_apply(args[i], NULL, 0);
    if (!h->ty->fun || h->ty->dom != x->ty) {
      i10_fail(I10_RC_INPUT, "ill-typed application");
    }
    h = th_app_raw(h, x);
  }
  return h;
}

static ThTm *th_p_logic(ThParser *ps);
static ThTm *th_p_unit(ThParser *ps);

static int th_conn_op(int tok) {
  switch (tok) {
    case THT_AND: return THC_AND;
    case THT_OR: return THC_OR;
    case THT_IMP: return THC_IMP;
    case THT_FOL: return THC_FOL;
    case THT_IFF: return THC_IFF;
    case THT_XOR: return THC_XOR;
    case THT_NOR: return THC_NOR;
    case THT_NAND: return THC_NAND;
    case THT_NOT: return THC_NOT;
    case THT_EQ: return THC_EQ;
    case THT_NEQ: return THC_NEQ;
    default: return -1;
  }
}

static ThVar *th_scope_find(const char *name) {
  for (int i = g_th_scope.n - 1; i >= 0; i--) {
    ThVar *v = (ThVar *)g_th_scope.v[i];
    if (strcmp(v->name, name) == 0) {
      return v;
    }
  }
  return NULL;
}

static ThTm *th_p_unitary(ThParser *ps) {
  switch (ps->tok) {
    case THT_LP: {
      th_lex(ps);
      int op = th_conn_op(ps->tok);
      if (op >= 0) {
        ThParser look = *ps;
        th_lex(&look);
        if (look.tok == THT_RP) {
          *ps = look;
          th_lex(ps);
          return th_conn_tm(op);
        }
      }
      th_nest_in(ps);
      ThTm *t = th_p_logic(ps);
      ps->nest--;
      th_expect(ps, THT_RP, "')'");
      return t;
    }
    case THT_ATOM: {
      int *slot = i10_sm_slot(&g_th_constmap, ps->text);
      if (*slot == 0) {
        th_syntax(ps, i10_fmt("undeclared symbol %s", ps->text));
      }
      th_lex(ps);
      return th_const_tm((ThConst *)g_th_consts.v[*slot - 1]);
    }
    case THT_VAR: {
      ThVar *v = th_scope_find(ps->text);
      if (v == NULL) {
        th_syntax(ps, i10_fmt("free variable %s", ps->text));
      }
      th_lex(ps);
      return th_var_tm(v);
    }
    case THT_DOLLAR: {
      const char *n = ps->text;
      th_lex(ps);
      if (strcmp(n, "$true") == 0) {
        return th_tm(THK_TRUE, g_th_o);
      }
      if (strcmp(n, "$false") == 0) {
        return th_tm(THK_FALSE, g_th_o);
      }
      th_syntax(ps, i10_fmt("%s is outside TH0", n));
    }
    case THT_PI:
      th_lex(ps);
      return th_conn_tm(THC_PI);
    case THT_SIGMA:
      th_lex(ps);
      return th_conn_tm(THC_SIGMA);
    case THT_CHOICE:
    case THT_DESC:
      th_syntax(ps, "choice or description in term position");
    case THT_NUM:
      th_syntax(ps, "number (arithmetic)");
    case THT_DQ:
      th_syntax(ps, "distinct object");
    default:
      th_syntax(ps, "expected a term");
  }
}

static ThTm *th_p_quant(ThParser *ps) {
  int choice = ps->tok == THT_CHOICE;
  int kind = (ps->tok == THT_ALL) ? THK_ALL : (ps->tok == THT_EX) ? THK_EX : THK_LAM;
  th_lex(ps);
  th_expect(ps, THT_LB, "'['");
  int base = g_th_scope.n;
  for (;;) {
    if (ps->tok != THT_VAR) {
      th_syntax(ps, "expected a variable");
    }
    const char *name = ps->text;
    th_lex(ps);
    ThTy *ty = g_th_i;
    if (ps->tok == THT_COLON) {
      th_lex(ps);
      if (ps->tok == THT_DOLLAR && strcmp(ps->text, "$tType") == 0) {
        th_syntax(ps, "type variable (TH1)");
      }
      ty = th_p_type(ps);
    }
    i10_push(&g_th_scope, th_var_new(name, ty));
    if (ps->tok != THT_COMMA) {
      break;
    }
    th_lex(ps);
  }
  if (choice && g_th_scope.n != base + 1) {
    th_syntax(ps, "choice binds one variable");
  }
  th_expect(ps, THT_RB, "']'");
  th_expect(ps, THT_COLON, "':'");
  th_nest_in(ps);
  ThTm *body = th_apply(th_p_unit(ps), NULL, 0);
  ps->nest--;
  if (kind != THK_LAM || choice) {
    th_need_o(body);
  }
  for (int i = g_th_scope.n - 1; i >= base; i--) {
    body = th_bind(kind, (ThVar *)g_th_scope.v[i], body);
  }
  ThVar *first = (ThVar *)g_th_scope.v[base];
  g_th_scope.n = base;
  return choice ? th_choice(first, body) : body;
}

// A unit: a negation, a quantified formula, or a unitary term with maybe an
// equation to another.
static ThTm *th_p_unit(ThParser *ps) {
  switch (ps->tok) {
    case THT_NOT: {
      th_lex(ps);
      th_nest_in(ps);
      ThTm *a = th_apply(th_p_unit(ps), NULL, 0);
      ps->nest--;
      return th_not(a);
    }
    case THT_ALL:
    case THT_EX:
    case THT_LAM:
    case THT_CHOICE:
      return th_p_quant(ps);
    case THT_DESC:
      th_syntax(ps, "definite description (@-)");
    case THT_TH1:
      th_syntax(ps, "type quantifier (TH1)");
    default:
      break;
  }
  ThTm *u = th_p_unitary(ps);
  if (ps->tok == THT_EQ || ps->tok == THT_NEQ) {
    int neq = (ps->tok == THT_NEQ);
    th_lex(ps);
    ThTm *r = th_apply(th_p_unitary(ps), NULL, 0);
    u = th_eq(th_apply(u, NULL, 0), r);
    if (neq) {
      u = th_not(u);
    }
  }
  return u;
}

// A unit and the arguments it is applied to; an equation after an
// application takes another application as its right side.
static ThTm *th_p_apply(ThParser *ps) {
  ThTm *h = th_p_unit(ps);
  if (ps->tok != THT_APPLY) {
    return th_apply(h, NULL, 0);
  }
  I10Vec args;
  memset(&args, 0, sizeof args);
  while (ps->tok == THT_APPLY) {
    th_lex(ps);
    i10_push(&args, th_p_unit(ps));
  }
  ThTm *t = th_apply(h, (ThTm **)args.v, args.n);
  if (ps->tok == THT_EQ || ps->tok == THT_NEQ) {
    int neq = (ps->tok == THT_NEQ);
    th_lex(ps);
    t = th_eq(t, th_p_apply(ps));
    if (neq) {
      t = th_not(t);
    }
  }
  return t;
}

static ThTm *th_p_logic(ThParser *ps) {
  ThTm *l = th_p_apply(ps);
  int op = th_conn_op(ps->tok);
  switch (op) {
    case THC_IFF:
    case THC_IMP:
    case THC_FOL:
    case THC_XOR:
    case THC_NOR:
    case THC_NAND: {
      th_lex(ps);
      return th_binop(op, l, th_p_apply(ps));
    }
    case THC_AND:
    case THC_OR: {
      int tok = ps->tok;
      while (ps->tok == tok) {
        th_lex(ps);
        l = th_binop(op, l, th_p_apply(ps));
      }
      return l;
    }
    default:
      return l;
  }
}

static void th_skip_balanced(ThParser *ps) {
  int depth = 0;
  for (;;) {
    switch (ps->tok) {
      case THT_EOF:
        th_syntax(ps, "unexpected end of input");
      case THT_LP:
      case THT_LB:
        depth++;
        break;
      case THT_RP:
      case THT_RB:
        if (depth == 0) {
          return;
        }
        depth--;
        break;
      case THT_COMMA:
        if (depth == 0) {
          return;
        }
        break;
      default:
        break;
    }
    th_lex(ps);
  }
}

// The records of text into g_th_recs; type declarations into the type and
// constant tables.
static void thf_read(const char *text) {
  g_th_i = th_ty_base("$i");
  g_th_o = th_ty_base("$o");
  ThParser ps;
  memset(&ps, 0, sizeof ps);
  ps.p = text;
  ps.line = 1;
  th_lex(&ps);
  while (ps.tok != THT_EOF) {
    if (ps.tok != THT_ATOM) {
      th_syntax(&ps, "expected a record");
    }
    if (strcmp(ps.text, "thf") != 0) {
      th_syntax(&ps, i10_fmt("a %s record beside thf records", ps.text));
    }
    th_lex(&ps);
    th_expect(&ps, THT_LP, "'('");
    if (ps.tok != THT_ATOM && ps.tok != THT_NUM) {
      th_syntax(&ps, "expected a record name");
    }
    const char *tag = ps.text;
    i10_ss_add(&g_th_names, tag);
    th_lex(&ps);
    th_expect(&ps, THT_COMMA, "','");
    if (ps.tok != THT_ATOM) {
      th_syntax(&ps, "expected a role");
    }
    const char *role = ps.text;
    th_lex(&ps);
    th_expect(&ps, THT_COMMA, "','");
    if (strcmp(role, "type") == 0) {
      th_p_typing(&ps);
    } else {
      int conj = 0;
      if (strcmp(role, "conjecture") == 0 || strcmp(role, "question") == 0) {
        conj = 1;
        role = "conjecture";
      } else if (strcmp(role, "corollary") == 0 || strcmp(role, "plain") == 0) {
        role = "axiom";
      } else if (strcmp(role, "axiom") != 0 && strcmp(role, "hypothesis") != 0 &&
                 strcmp(role, "definition") != 0 && strcmp(role, "assumption") != 0 &&
                 strcmp(role, "lemma") != 0 && strcmp(role, "theorem") != 0 &&
                 strcmp(role, "negated_conjecture") != 0) {
        th_syntax(&ps, i10_fmt("unsupported role '%s'", role));
      }
      g_th_scope.n = 0;
      ThTm *f = th_apply(th_p_logic(&ps), NULL, 0);
      th_need_o(f);
      ThRec *r = (ThRec *)i10_alloc(sizeof(ThRec));
      r->tag = tag;
      r->role = role;
      r->conj = conj;
      r->f = f;
      i10_push(&g_th_recs, r);
    }
    if (ps.tok == THT_COMMA) {
      th_lex(&ps);
      th_skip_balanced(&ps);
      if (ps.tok == THT_COMMA) {
        th_lex(&ps);
        th_skip_balanced(&ps);
      }
    }
    th_expect(&ps, THT_RP, "')'");
    th_expect(&ps, THT_DOT, "'.'");
  }
}
