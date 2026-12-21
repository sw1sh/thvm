// ===================================================================
// TPTP THF (TH0) reader: thf() records to simply typed lambda terms
// ===================================================================
//
// The reader of the higher-order front end (thf_encode.c), on the
// preprocessed text (includes spliced, comments dropped). It reads TH0 and
// rank-one TH1 schemata:
// base types ($i, $o and declared $tType constants), function types A > B,
// typed constants, typed binders (! ? ^), application @, the connectives,
// = and != at any type, $true and $false, and the connectives as terms:
// (~), (&), (=) and the rest, !! and ?? (the quantifiers as functions).
// Each term is typed as it is read, and a connective used as a term is
// expanded to the lambda term it denotes, applied to the arguments it has:
// (&) @ A reads ^ [Y: $o] : (A & Y), !! @ F reads ! [X: t] : (F @ X).
// The monomorphizer instantiates type parameters before the TH0 encoding.
// The choice (@+) and definite description (@-) binders take one variable.
// What lies outside this encoding is refused: products,
// numbers and arithmetic, $ite and $let, sequents, tuples and the
// non-classical logic records.

enum {
  THT_EOF, THT_ATOM, THT_VAR, THT_NUM, THT_DOLLAR, THT_DQ,
  THT_LP, THT_RP, THT_LB, THT_RB, THT_COMMA, THT_DOT, THT_COLON,
  THT_OR, THT_AND, THT_NOT, THT_IFF, THT_IMP, THT_FOL, THT_XOR, THT_NOR, THT_NAND,
  THT_EQ, THT_NEQ, THT_ALL, THT_EX, THT_LAM, THT_APPLY, THT_PI, THT_SIGMA,
  THT_GT, THT_STAR, THT_PLUS, THT_CHOICE, THT_DESC, THT_TH1, THT_POLY_EQ, THT_OTHER
};

// Term kinds.  A formula is a term of type $o.  THK_CONN is a connective
// read as a term, before the application that expands it (th_apply).
enum {
  THK_VAR, THK_CONST, THK_APP, THK_LAM, THK_ALL, THK_EX, THK_NOT, THK_BIN,
  THK_EQ, THK_TRUE, THK_FALSE, THK_CONN, THK_TYPE_ALL, THK_TYPE_LAM
};

// Binary connectives (THK_BIN); <= reads as => with its sides swapped.
// THC_NEQ, THC_PI and THC_SIGMA only name connectives read as terms.
enum { THC_AND, THC_OR, THC_IMP, THC_IFF, THC_XOR, THC_NOR, THC_NAND, THC_FOL,
       THC_NOT, THC_EQ, THC_NEQ, THC_PI, THC_SIGMA };

typedef struct ThTyCtor {
  int id;
  int arity;
} ThTyCtor;

typedef struct ThTy ThTy;
struct ThTy {
  int fun;
  int param;          // one-based index of a bound type variable
  int open;
  const char *name;   // a base type's name
  ThTy *dom;
  ThTy *cod;
  ThTyCtor *ctor;
  ThTy **args;
  int id;
  const char *sort;   // its TF0 sort, given at emission
  const char *app;    // a function type's application symbol, given at emission
  int used;           // the sort occurs in the translation
  int quant;          // a variable of the problem has this type (thf_encode.c)
  struct ThConst *choice;
  struct ThConst *description;
};

typedef struct ThVar {
  const char *name;
  ThTy *ty;
  int type_param;
  const char *out;    // printed name, given at emission
} ThVar;

typedef struct ThConst {
  const char *name;
  ThTy *ty;
  int type_arity;
  int id;
  ThTy *description_domain;
  int definite;
  I10Vec instances;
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
  ThTy **type_args;   // THK_CONST, if its head is a polymorphic scheme
  ThTm *a;            // THK_APP function; body; THK_NOT, THK_BIN, THK_EQ left side
  ThTm *b;            // THK_APP argument; THK_BIN, THK_EQ right side
};

typedef struct ThRec {
  const char *tag;
  const char *origin;
  const char *role;
  int conj;
  int drop;             // a definition unfolded everywhere (thf_encode.c)
  const char *unfolded; // the definitions it took, for its citation (thf_encode.c)
  const char *skolems;  // its higher-order Skolem symbols, for its citation
  ThTm *f;
} ThRec;

enum { TH_ORIGINAL_MAX_BYTES = 16384, TH_ORIGINAL_MAX_RECORDS = 64,
       TH_ORIGINAL_INCLUDED_RECORDS = 96, TH_ORIGINAL_DIRECT_BYTES = 98304,
       TH_ORIGINAL_DIRECT_RECORDS = 384,
       TH_PROJECTION_BYTES = 262144, TH_PROJECTION_RECORDS = 1024, TH_PROJECTION_DEPTH = 512 };

typedef struct {
  const char *tag;
  const char *role;
  const char *symbol;
  ThTy       *sort;
  ThConst    *constant;
  ThTm       *formula;
} ThOriginal;

typedef struct {
  ThOriginal records[TH_PROJECTION_RECORDS];
  int        count;
} ThOriginalIndex;

typedef struct ThParser {
  const char *p;
  int line;
  int tok;
  const char *text;
  int nest;
  int indexed;
  int rank_one;
  int indexed_nesting_limit;
} ThParser;

static I10Vec    g_th_tys;      // ThTy *, by id
static I10StrMap g_th_tymap;    // base name or "dom>cod" ids -> 1 + id
static I10StrMap g_th_ctormap;
static I10Vec    g_th_ctors;
static I10StrMap g_th_constmap; // constant name -> 1 + index into g_th_consts
static I10Vec    g_th_consts;   // ThConst *
static I10Vec    g_th_recs;     // ThRec *
static I10StrSet g_th_names;    // every record, constant and type name
static I10Vec    g_th_scope;    // ThVar *, innermost last
static ThTy     *g_th_i;
static ThTy     *g_th_o;
static int       g_th_polymorphic;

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
  t->open = fun && (dom->open || cod->open);
  t->id = g_th_tys.n;
  i10_push(&g_th_tys, t);
  *i10_sm_slot(&g_th_tymap, key) = g_th_tys.n;
  return t;
}

static ThTy *th_ty_base(const char *name) {
  return th_ty_new(i10_fmt("b:%s", name), 0, name, NULL, NULL);
}

static ThTy *th_ty_fun(ThTy *dom, ThTy *cod) {
  return th_ty_new(i10_fmt("f:%d>%d", dom->id, cod->id), 1, NULL, dom, cod);
}

static int th_ty_declared(const char *name) {
  int *slot = i10_sm_slot(&g_th_tymap, i10_fmt("b:%s", name));
  return *slot != 0;
}

static ThTy *th_ty_param(int index) {
  ThTy *ty = th_ty_new(i10_fmt("v:%d", index), 0, NULL, NULL, NULL);
  ty->param = index + 1;
  ty->open = 1;
  return ty;
}

static ThTyCtor *th_ty_ctor(const char *name) {
  int index = *i10_sm_slot(&g_th_ctormap, name);
  return index == 0 ? NULL : (ThTyCtor *)g_th_ctors.v[index - 1];
}

enum { TH1_MAX_TYPE_ARITY = 64 };

static ThTy *th_ty_construct(ThTyCtor *ctor, ThTy *const *args) {
  char key[24 + 12 * TH1_MAX_TYPE_ARITY];
  int len = snprintf(key, sizeof key, "c:%d", ctor->id);
  for (int i = 0; i < ctor->arity; i++) {
    len += snprintf(key + len, sizeof key - (size_t)len, ":%d", args[i]->id);
  }
  ThTy *ty = th_ty_new(i10_strn(key, (size_t)len), 0, NULL, NULL, NULL);
  if (ty->ctor != NULL) {
    return ty;
  }
  ty->ctor = ctor;
  ty->args = i10_alloc((size_t)ctor->arity * sizeof(ThTy *));
  for (int i = 0; i < ctor->arity; i++) {
    ty->args[i] = args[i];
    ty->open |= args[i]->open;
  }
  return ty;
}

static ThTy *th_type_subst(ThTy *ty, ThTy *const *args) {
  if (!ty->open) {
    return ty;
  }
  if (ty->param != 0) {
    return args[ty->param - 1];
  }
  if (ty->fun) {
    ThTy *dom = th_type_subst(ty->dom, args);
    ThTy *cod = th_type_subst(ty->cod, args);
    return th_ty_fun(dom, cod);
  }
  ThTy **children = i10_alloc((size_t)ty->ctor->arity * sizeof(ThTy *));
  for (int i = 0; i < ty->ctor->arity; i++) {
    children[i] = th_type_subst(ty->args[i], args);
  }
  return th_ty_construct(ty->ctor, children);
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
      } else if (ps->indexed) {
        th_syntax(ps, "unterminated original comment");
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
    {"@+", THT_CHOICE}, {"@-", THT_DESC}, {"@=", THT_POLY_EQ}, {":=", THT_OTHER},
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
  if (++ps->nest > (ps->indexed ? ps->indexed_nesting_limit : I10_NEST_MAX)) {
    th_syntax(ps, "nesting too deep");
  }
}

// --- types -----------------------------------------------------------------

static ThTy *th_p_type(ThParser *ps);
static ThVar *th_scope_find(const char *name);
static ThVar *th_var_new(const char *name, ThTy *ty);

static int th_is_kind(const ThParser *ps) {
  return ps->tok == THT_DOLLAR && strcmp(ps->text, "$tType") == 0;
}

static void th_push_type_param(ThParser *ps, const char *name) {
  int index = 0;
  for (int i = 0; i < g_th_scope.n; i++) {
    ThVar *v = g_th_scope.v[i];
    index += v->type_param;
    if (strcmp(v->name, name) == 0) {
      th_syntax(ps, "repeated type binder");
    }
  }
  if (index >= TH1_MAX_TYPE_ARITY) {
    th_syntax(ps, "too many type parameters");
  }
  ThVar *v = th_var_new(name, th_ty_param(index));
  v->type_param = 1;
  i10_push(&g_th_scope, v);
  g_th_polymorphic = 1;
}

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
      ThTyCtor *ctor = th_ty_ctor(n);
      if (ctor != NULL) {
        th_lex(ps);
        th_nest_in(ps);
        ThTy **args = i10_alloc((size_t)ctor->arity * sizeof(ThTy *));
        for (int i = 0; i < ctor->arity; i++) {
          th_expect(ps, THT_APPLY, "'@' before a type constructor argument");
          args[i] = th_p_type_unit(ps);
        }
        ps->nest--;
        return th_ty_construct(ctor, args);
      }
      if (!th_ty_declared(n)) {
        th_syntax(ps, i10_fmt("undeclared type %s", n));
      }
      th_lex(ps);
      return th_ty_base(n);
    }
    case THT_TH1:
      th_syntax(ps, "polymorphic type (TH1)");
    case THT_VAR: {
      ThVar *v = th_scope_find(ps->text);
      if (v == NULL || !v->type_param) {
        th_syntax(ps, "unbound type variable");
      }
      th_lex(ps);
      return v->ty;
    }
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

static void th_declare_type(ThParser *ps, const char *name) {
  int arity = 0;
  th_lex(ps);
  while (ps->tok == THT_GT) {
    th_lex(ps);
    if (!th_is_kind(ps) || arity == TH1_MAX_TYPE_ARITY) {
      th_syntax(ps, "expected a kind of the form $tType > ... > $tType");
    }
    arity++;
    th_lex(ps);
  }
  ThTyCtor *ctor = th_ty_ctor(name);
  if ((ctor != NULL && ctor->arity != arity) || (arity > 0 && th_ty_declared(name))) {
    th_syntax(ps, "type constructor declared with two arities");
  }
  if (arity == 0) {
    th_ty_base(name);
  } else if (ctor == NULL) {
    ctor = i10_alloc(sizeof(ThTyCtor));
    ctor->id = g_th_ctors.n;
    ctor->arity = arity;
    i10_push(&g_th_ctors, ctor);
    *i10_sm_slot(&g_th_ctormap, name) = g_th_ctors.n;
    g_th_polymorphic = 1;
  }
  i10_ss_add(&g_th_names, name);
}

static int th_p_scheme(ThParser *ps) {
  if (ps->tok != THT_TH1 || strcmp(ps->text, "!>") != 0) {
    return 0;
  }
  th_lex(ps);
  th_expect(ps, THT_LB, "'['");
  do {
    if (ps->tok != THT_VAR) {
      th_syntax(ps, "expected a type parameter");
    }
    const char *name = ps->text;
    th_lex(ps);
    th_expect(ps, THT_COLON, "':'");
    if (!th_is_kind(ps)) {
      th_syntax(ps, "a type parameter has kind $tType");
    }
    th_lex(ps);
    th_push_type_param(ps, name);
    if (ps->tok != THT_COMMA) {
      break;
    }
    th_lex(ps);
  } while (1);
  th_expect(ps, THT_RB, "']'");
  th_expect(ps, THT_COLON, "':'");
  return g_th_scope.n;
}

// thf(name, type, c: t) or thf(name, type, t: $tType).
static void th_p_typing(ThParser *ps, ThOriginal *original) {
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
  if (ps->tok == THT_LP) {
    ThParser look = *ps;
    int extra = 0;
    while (look.tok == THT_LP) {
      th_lex(&look);
      extra++;
    }
    if (th_is_kind(&look) || look.tok == THT_TH1) {
      *ps = look;
      paren += extra;
    }
  }
  if (original != NULL) {
    original->symbol = name;
  }
  if (th_is_kind(ps)) {
    th_declare_type(ps, name);
    if (original != NULL && !g_th_polymorphic) {
      original->sort = th_ty_base(name);
    }
  } else {
    g_th_scope.n = 0;
    int type_arity = th_p_scheme(ps);
    ThTy *t = th_p_type(ps);
    g_th_scope.n = 0;
    int *slot = i10_sm_slot(&g_th_constmap, name);
    if (*slot != 0) {
      ThConst *old = (ThConst *)g_th_consts.v[*slot - 1];
      if (old->ty != t || old->type_arity != type_arity) {
        th_syntax(ps, i10_fmt("%s declared with two types", name));
      }
    } else {
      ThConst *c = (ThConst *)i10_alloc(sizeof(ThConst));
      c->name = name;
      c->ty = t;
      c->type_arity = type_arity;
      c->id = g_th_consts.n;
      c->minar = -1;
      i10_push(&g_th_consts, c);
      *i10_sm_slot(&g_th_constmap, name) = g_th_consts.n;
      i10_ss_add(&g_th_names, name);
    }
    if (original != NULL) {
      original->constant = g_th_consts.v[*i10_sm_slot(&g_th_constmap, name) - 1];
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

static ThTm *th_poly_tm(ThConst *c, ThTy **args) {
  ThTm *t = th_tm(THK_CONST, th_type_subst(c->ty, args));
  t->c = c;
  t->type_args = args;
  return t;
}

static int th_bare_scheme(const ThTm *t) {
  return t->k == THK_CONST && t->c->type_arity != 0 && t->type_args == NULL;
}

static ThTm *th_bool(int k, ThTm *a, ThTm *b, int op) {
  ThTm *t = th_tm(k, g_th_o);
  t->a = a;
  t->b = b;
  t->op = op;
  return t;
}

static ThTm *th_bind(int k, ThVar *v, ThTm *body) {
  ThTy *ty = g_th_o;
  if (k == THK_LAM) {
    ty = th_ty_fun(v->ty, body->ty);
  } else if (k == THK_TYPE_LAM) {
    ty = body->ty;
  }
  ThTm *t = th_tm(k, ty);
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

static ThConst *th_description_const(ThTy *domain, int definite) {
  ThConst **slot = definite ? &domain->description : &domain->choice;
  if (*slot == NULL) {
    ThConst *c = (ThConst *)i10_alloc(sizeof(ThConst));
    const char *name = definite ? "description" : "choice";
    c->name = i10_fmt("thf_%s_%d", name, domain->id);
    c->ty = th_ty_fun(th_ty_fun(domain, g_th_o), domain);
    c->minar = -1;
    c->description_domain = domain;
    c->definite = definite;
    *slot = c;
  }
  return *slot;
}

static void th_need_o(const ThTm *t) {
  if (t->ty != g_th_o || t->k == THK_TYPE_LAM || th_bare_scheme(t)) {
    i10_fail(I10_RC_INPUT, "ill-typed: a connective's operand is not of type $o");
  }
}

static ThTm *th_poly_def(ThConst *head, ThTm *body) {
  int n = head->type_arity;
  ThVar *params[TH1_MAX_TYPE_ARITY];
  ThTy **args = i10_alloc((size_t)n * sizeof(ThTy *));
  for (int i = 0; i < n; i++) {
    if (body->k != THK_TYPE_LAM) {
      i10_fail(I10_RC_INPUT, "polymorphic definition has too few type binders");
    }
    params[i] = body->v;
    args[i] = body->v->ty;
    body = body->a;
  }
  ThTm *lhs = th_poly_tm(head, args);
  if (body->k == THK_TYPE_LAM || lhs->ty != body->ty) {
    i10_fail(I10_RC_INPUT, "ill-typed polymorphic definition");
  }
  ThTm *eq = th_bool(THK_EQ, lhs, body, 0);
  for (int i = n - 1; i >= 0; i--) {
    eq = th_bind(THK_TYPE_ALL, params[i], eq);
  }
  return eq;
}

static ThTm *th_eq(ThTm *a, ThTm *b) {
  if (th_bare_scheme(a) && b->k == THK_TYPE_LAM) {
    return th_poly_def(a->c, b);
  }
  if (th_bare_scheme(b) && a->k == THK_TYPE_LAM) {
    return th_poly_def(b->c, a);
  }
  if (th_bare_scheme(a) || th_bare_scheme(b)) {
    i10_fail(I10_RC_INPUT, "expected '@' before a type argument");
  }
  if (a->k == THK_TYPE_LAM || b->k == THK_TYPE_LAM) {
    i10_fail(I10_RC_INPUT, "type abstraction outside a polymorphic definition");
  }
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
    if (!h->ty->fun || h->ty->dom != x->ty || th_bare_scheme(h) || th_bare_scheme(x) ||
        h->k == THK_TYPE_LAM || x->k == THK_TYPE_LAM) {
      i10_fail(I10_RC_INPUT, "ill-typed application");
    }
    h = th_app_raw(h, x);
  }
  return h;
}

static ThTm *th_p_logic(ThParser *ps);
static ThTm *th_p_unit(ThParser *ps);
static ThTm *th_typed_conn(int op, ThTy *ty);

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
          if (ps->indexed) {
            th_syntax(ps, "connective as a term in the original profile");
          }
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
      ThConst *c = g_th_consts.v[*slot - 1];
      th_lex(ps);
      if (c->type_arity == 0 || ps->tok != THT_APPLY) {
        return th_const_tm(c);
      }
      ThTy **args = i10_alloc((size_t)c->type_arity * sizeof(ThTy *));
      for (int i = 0; i < c->type_arity; i++) {
        th_expect(ps, THT_APPLY, "'@' before a type argument");
        args[i] = th_p_type_unit(ps);
      }
      return th_poly_tm(c, args);
    }
    case THT_VAR: {
      ThVar *v = th_scope_find(ps->text);
      if (v == NULL || v->type_param) {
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
      if (ps->indexed) {
        th_syntax(ps, "quantifier as a term in the original profile");
      }
      th_lex(ps);
      return th_conn_tm(THC_PI);
    case THT_SIGMA:
      if (ps->indexed) {
        th_syntax(ps, "quantifier as a term in the original profile");
      }
      th_lex(ps);
      return th_conn_tm(THC_SIGMA);
    case THT_POLY_EQ:
      if (ps->indexed) {
        th_syntax(ps, "equality as a term in the original profile");
      }
      th_lex(ps);
      th_expect(ps, THT_APPLY, "'@' before an equality type");
      return th_typed_conn(THC_EQ, th_p_type_unit(ps));
    case THT_CHOICE:
    case THT_DESC: {
      if (ps->indexed) {
        th_syntax(ps, "choice or description in the original profile");
      }
      int definite = ps->tok == THT_DESC;
      if (ps->text[1] == '@') {
        th_lex(ps);
        th_expect(ps, THT_APPLY, "'@' before a description type");
        return th_const_tm(th_description_const(th_p_type_unit(ps), definite));
      }
      th_syntax(ps, "choice or description in term position");
    }
    case THT_NUM:
      th_syntax(ps, "number (arithmetic)");
    case THT_DQ:
      th_syntax(ps, "distinct object");
    default:
      th_syntax(ps, "expected a term");
  }
}

static ThTm *th_p_quant(ThParser *ps) {
  if (ps->indexed && ps->tok != THT_ALL && ps->tok != THT_EX && ps->tok != THT_LAM &&
      !(ps->rank_one && ps->tok == THT_TH1)) {
    th_syntax(ps, "unsupported binder in the original profile");
  }
  int definite = ps->tok == THT_DESC;
  int description = ps->tok == THT_CHOICE || definite;
  int types_only = ps->tok == THT_TH1;
  int kind = (ps->tok == THT_ALL || types_only) ? THK_ALL : (ps->tok == THT_EX) ? THK_EX : THK_LAM;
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
    if (ps->indexed && ps->tok != THT_COLON) {
      th_syntax(ps, "expected an explicit binder type");
    }
    if (ps->tok == THT_COLON) {
      th_lex(ps);
      if (th_is_kind(ps)) {
        if (description || kind == THK_EX) {
          th_syntax(ps, "existential type quantification is outside the encoding");
        }
        ty = NULL;
        th_lex(ps);
      } else {
        ty = th_p_type(ps);
      }
    }
    if (ty == NULL) {
      th_push_type_param(ps, name);
    } else {
      if (types_only) {
        th_syntax(ps, "a type parameter has kind $tType");
      }
      i10_push(&g_th_scope, th_var_new(name, ty));
    }
    if (ps->tok != THT_COMMA) {
      break;
    }
    th_lex(ps);
  }
  if (description && g_th_scope.n != base + 1) {
    th_syntax(ps, definite ? "description binds one variable" : "choice binds one variable");
  }
  th_expect(ps, THT_RB, "']'");
  th_expect(ps, THT_COLON, "':'");
  th_nest_in(ps);
  ThTm *body = th_apply(th_p_unit(ps), NULL, 0);
  ps->nest--;
  if (kind != THK_LAM || description) {
    th_need_o(body);
  }
  for (int i = g_th_scope.n - 1; i >= base; i--) {
    ThVar *v = g_th_scope.v[i];
    int binder = v->type_param ? (kind == THK_LAM ? THK_TYPE_LAM : THK_TYPE_ALL) : kind;
    body = th_bind(binder, v, body);
  }
  ThVar *first = (ThVar *)g_th_scope.v[base];
  g_th_scope.n = base;
  if (description) {
    return th_app_raw(th_const_tm(th_description_const(first->ty, definite)), body);
  }
  return body;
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
      return th_p_quant(ps);
    case THT_CHOICE:
    case THT_DESC:
      if (ps->text[1] != '@') {
        return th_p_quant(ps);
      }
      break;
    case THT_TH1:
      if (strcmp(ps->text, "!>") == 0) {
        return th_p_quant(ps);
      }
      th_syntax(ps, "existential type quantification is outside the encoding");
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

static int th_next_is_type(ThParser look) {
  th_lex(&look);
  while (look.tok == THT_LP) {
    th_lex(&look);
  }
  if (look.tok == THT_VAR) {
    ThVar *v = th_scope_find(look.text);
    return v != NULL && v->type_param;
  }
  if (look.tok == THT_DOLLAR) {
    return strcmp(look.text, "$i") == 0 || strcmp(look.text, "$o") == 0;
  }
  return look.tok == THT_ATOM && *i10_sm_slot(&g_th_constmap, look.text) == 0 &&
         (th_ty_declared(look.text) || th_ty_ctor(look.text) != NULL);
}

static ThTm *th_typed_conn(int op, ThTy *ty) {
  ThVar *x = th_var_new("X", ty);
  if (op == THC_PI || op == THC_SIGMA) {
    ThVar *p = th_var_new("P", th_ty_fun(ty, g_th_o));
    ThTm *atom = th_app_raw(th_var_tm(p), th_var_tm(x));
    return th_bind(THK_LAM, p, th_bind(op == THC_PI ? THK_ALL : THK_EX, x, atom));
  }
  ThVar *y = th_var_new("Y", ty);
  ThTm *eq = th_eq(th_var_tm(x), th_var_tm(y));
  return th_bind(THK_LAM, x, th_bind(THK_LAM, y, op == THC_NEQ ? th_not(eq) : eq));
}

static ThTm *th_p_apply_head(ThParser *ps) {
  if (ps->indexed && ps->tok == THT_LP) {
    ThParser look = *ps;
    th_lex(&look);
    if (look.tok == THT_NOT) {
      th_lex(&look);
      if (look.tok == THT_RP) {
        th_lex(&look);
        if (look.tok == THT_APPLY) {
          *ps = look;
          return th_conn_tm(THC_NOT);
        }
      }
    }
  }
  return th_p_unit(ps);
}

// A unit and the arguments it is applied to; an equation after an
// application takes another application as its right side.
static ThTm *th_p_apply(ThParser *ps) {
  ThTm *h = th_p_apply_head(ps);
  if (ps->tok != THT_APPLY) {
    return th_apply(h, NULL, 0);
  }
  if (h->k == THK_CONN && (h->op == THC_EQ || h->op == THC_NEQ || h->op == THC_PI || h->op == THC_SIGMA) &&
      th_next_is_type(*ps)) {
    th_lex(ps);
    h = th_typed_conn(h->op, th_p_type_unit(ps));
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
    if (ps->indexed) {
      th_nest_in(ps);
    }
    t = th_eq(t, th_p_apply(ps));
    if (ps->indexed) {
      ps->nest--;
    }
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
static void thf_read_originals_bounded(const char *text, ThOriginalIndex *index,
                                       size_t byte_limit, int record_limit, int rank_one) {
  g_th_i = th_ty_base("$i");
  g_th_o = th_ty_base("$o");
  ThParser ps;
  memset(&ps, 0, sizeof ps);
  ps.p = text;
  ps.line = 1;
  ps.indexed = index != NULL;
  ps.rank_one = rank_one;
  if (index != NULL) {
    size_t size = 0u;
    while (size <= byte_limit && text[size] != '\0') {
      size++;
    }
    if (size > byte_limit) {
      th_syntax(&ps, "original document too large");
    }
    ps.indexed_nesting_limit = size > TH_ORIGINAL_MAX_BYTES ? 160 : 64;
    if (record_limit == TH_PROJECTION_RECORDS) {
      ps.indexed_nesting_limit = TH_PROJECTION_DEPTH;
    }
    *index = (ThOriginalIndex){0};
  }
  int conjectures = 0;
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
    ThOriginal *original = NULL;
    if (index != NULL) {
      if (index->count == record_limit || index->count == TH_PROJECTION_RECORDS) {
        th_syntax(&ps, "too many original records");
      }
      size_t tag_size = strlen(tag);
      int full_name = ps.rank_one && tag_size <= 4096u && islower((unsigned char)tag[0]) &&
                      tag[strspn(tag, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")] == '\0';
      if ((tag_size >= 96u && !full_name) ||
          (ps.tok == THT_NUM && tag[strspn(tag, "0123456789")] != '\0')) {
        th_syntax(&ps, "unsupported original record name");
      }
      for (int i = 0; i < index->count; i++) {
        if (strcmp(index->records[i].tag, tag) == 0) {
          th_syntax(&ps, "duplicate original record name");
        }
      }
      original = &index->records[index->count];
      original->tag = tag;
    }
    i10_ss_add(&g_th_names, tag);
    th_lex(&ps);
    th_expect(&ps, THT_COMMA, "','");
    if (ps.tok != THT_ATOM) {
      th_syntax(&ps, "expected a role");
    }
    const char *role = ps.text;
    th_lex(&ps);
    th_expect(&ps, THT_COMMA, "','");
    if (original != NULL) {
      original->role = role;
      if (strcmp(role, "type") != 0 && strcmp(role, "axiom") != 0 && strcmp(role, "definition") != 0 &&
          strcmp(role, "conjecture") != 0 && !(ps.rank_one && !strcmp(role, "hypothesis"))) {
        th_syntax(&ps, "unsupported original record role");
      }
      if (strcmp(role, "conjecture") == 0 && ++conjectures > 1) {
        th_syntax(&ps, "multiple original conjectures");
      }
    }
    if (strcmp(role, "type") == 0) {
      th_p_typing(&ps, original);
      if (original != NULL) {
        for (int i = 0; i < index->count; i++) {
          const char *prior = index->records[i].symbol;
          if (prior != NULL && strcmp(prior, original->symbol) == 0) {
            th_syntax(&ps, "duplicate original type declaration");
          }
        }
      }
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
      if (original != NULL) {
        original->formula = f;
      }
    }
    if (original != NULL && g_th_polymorphic && !ps.rank_one) {
      th_syntax(&ps, "polymorphism in the original profile");
    }
    if (ps.tok == THT_COMMA) {
      if (original != NULL) {
        th_syntax(&ps, "annotation in the original profile");
      }
      th_lex(&ps);
      th_skip_balanced(&ps);
      if (ps.tok == THT_COMMA) {
        th_lex(&ps);
        th_skip_balanced(&ps);
      }
    }
    th_expect(&ps, THT_RP, "')'");
    th_expect(&ps, THT_DOT, "'.'");
    if (index != NULL) {
      index->count++;
    }
  }
  if (index != NULL && g_th_recs.n == 0) {
    th_syntax(&ps, "no original formulas");
  }
}

static void thf_read_originals(const char *text, ThOriginalIndex *index) {
  thf_read_originals_bounded(text, index, TH_ORIGINAL_DIRECT_BYTES, TH_ORIGINAL_DIRECT_RECORDS, 0);
}

static void thf_read(const char *text) {
  thf_read_originals(text, NULL);
}
