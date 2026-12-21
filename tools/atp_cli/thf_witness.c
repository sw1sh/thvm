// A leading existential can be witnessed by a constant already declared
// in the problem. Keep the instance in THF so replay can check its types
// and the entire substitution before erasing any function spaces.
enum {
  THW_VARS = 4, THW_TRIALS = 128, THW_BYTES = 32768, THW_RECORDS = 96,
  THW_PROOF = 196608, THW_DEPTH = 128, THW_NODES = 131072, THW_PATH = 192
};

typedef struct {
  ThOriginalIndex index;
  const ThOriginal *goal;
  ThTm *body;
  int n;
  ThVar *var[THW_VARS];
  ThConst *choice[THW_VARS];
  const ThOriginal *decl[THW_RECORDS], *def[THW_RECORDS];
  u8 used[THW_RECORDS];
} ThWitness;

static int thw_path(const char *s) {
  size_t n = strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-+^");
  return n > 0u && n < THW_PATH && !s[n];
}

static int thw_word(const char *s, int var) {
  if (!s || !(var ? isupper((unsigned char)*s) : islower((unsigned char)*s))) {
    return 0;
  }
  for (; *s; s++) {
    if (*s != '_' && !isalnum((unsigned char)*s)) {
      return 0;
    }
  }
  return 1;
}

// The printer keeps source names. A binder introduced by the reader for
// a connective may not shadow a free occurrence in its printed scope.
static int thw_scoped(const ThTm *t, ThVar **scope, int n, int depth) {
  if (depth >= THW_DEPTH) {
    return 0;
  }
  if (t->k == THK_VAR) {
    for (int i = n - 1; i >= 0; i--) {
      if (!strcmp(scope[i]->name, t->v->name)) {
        return scope[i] == t->v;
      }
    }
    return 0;
  }
  if (t->k == THK_ALL || t->k == THK_EX || t->k == THK_LAM) {
    if (!thw_word(t->v->name, 1)) {
      return 0;
    }
    scope[n++] = t->v;
  }
  return (!t->a || thw_scoped(t->a, scope, n, depth + 1)) &&
         (!t->b || thw_scoped(t->b, scope, n, depth + 1));
}

static int thw_read(ThWitness *w, const char *text) {
  g_th_node_limit = THW_NODES;
  thf_read_originals_bounded(text, &w->index, THW_BYTES, THW_RECORDS, 0);
  if (g_th_consts.n > THW_RECORDS || g_th_polymorphic) {
    return 0;
  }
  for (int i = 0; i < w->index.count; i++) {
    const ThOriginal *r = &w->index.records[i];
    ThVar *scope[THW_DEPTH];
    if (!thw_word(r->tag, 0) || (r->formula && !thw_scoped(r->formula, scope, 0, 0))) {
      return 0;
    }
    if (!strcmp(r->role, "type")) {
      if (!r->constant || !thw_word(r->constant->name, 0)) {
        return 0;
      }
      w->decl[r->constant->id] = r;
    } else if (!strcmp(r->role, "definition")) {
      ThTm *eq = r->formula;
      if (!eq || eq->k != THK_EQ || eq->a->k != THK_CONST || eq->a->ty != eq->b->ty) {
        return 0;
      }
      ThConst *c = eq->a->c;
      if (w->def[c->id]) {
        return 0;
      }
      w->def[c->id] = r;
    } else if (!strcmp(r->role, "conjecture")) {
      w->goal = r;
    }
  }
  if (!w->goal) {
    return 0;
  }
  w->body = w->goal->formula;
  int higher = 0;
  while (w->body->k == THK_EX) {
    ThVar *v = w->body->v;
    if (w->n == THW_VARS || !thw_word(v->name, 1)) {
      return 0;
    }
    for (int i = 0; i < w->n; i++) {
      if (!strcmp(v->name, w->var[i]->name)) {
        return 0;
      }
    }
    w->var[w->n++] = v;
    higher |= v->ty->fun;
    w->body = w->body->a;
  }
  return higher;
}

// Mark exactly the transitive dependencies of this instance, rejecting
// cyclic definitions and undeclared witnesses.
static int thw_mark(ThWitness *w, const ThTm *t, int depth, int *fuel) {
  if (depth >= THW_DEPTH || --*fuel < 0) {
    return 0;
  }
  if (t->k == THK_CONST) {
    int id = t->c->id;
    if (!w->decl[id] || w->used[id] == 1u) {
      return 0;
    }
    w->used[id] = 1u;
    if (w->def[id] && !thw_mark(w, w->def[id]->formula->b, depth + 1, fuel)) {
      return 0;
    }
    w->used[id] = 2u;
    return 1;
  }
  return (!t->a || thw_mark(w, t->a, depth + 1, fuel)) &&
         (!t->b || thw_mark(w, t->b, depth + 1, fuel));
}

static ThTm *thw_instance(ThWitness *w) {
  ThEnv env[THW_VARS];
  memset(w->used, 0, sizeof w->used);
  for (int i = 0; i < w->n; i++) {
    ThConst *c = w->choice[i];
    if (!c || c->ty != w->var[i]->ty || !w->decl[c->id]) {
      return NULL;
    }
    env[i] = (ThEnv){w->var[i], th_const_tm(c), i ? &env[i - 1] : NULL};
  }
  ThTm *t = th_subst(w->body, &env[w->n - 1]);
  int fuel = THW_NODES / 2;
  return thw_mark(w, t, 0, &fuel) ? t : NULL;
}

typedef struct {
  char *data;
  size_t n;
} ThwText;

static void thw_put(ThwText *b, const char *s) {
  size_t n = strlen(s);
  if (n >= THW_PROOF - b->n) {
    i10_fail(I10_RC_INPUT, "large THF witness proof");
  }
  memcpy(b->data + b->n, s, n + 1u);
  b->n += n;
}

static void thw_type(ThwText *b, const ThTy *ty) {
  if (ty->fun) {
    thw_put(b, "(");
    thw_type(b, ty->dom);
    thw_put(b, " > ");
    thw_type(b, ty->cod);
    thw_put(b, ")");
  } else if (ty == g_th_i || ty == g_th_o ||
             (!ty->open && !ty->ctor && thw_word(ty->name, 0))) {
    thw_put(b, ty->name);
  } else {
    i10_fail(I10_RC_INPUT, "unsupported THF witness type");
  }
}

static void thw_term(ThwText *b, const ThTm *t) {
  switch (t->k) {
    case THK_TRUE:
    case THK_FALSE:
      thw_put(b, t->k == THK_TRUE ? "$true" : "$false");
      return;
    case THK_VAR:
      thw_put(b, t->v->name);
      return;
    case THK_CONST:
      thw_put(b, t->c->name);
      return;
    case THK_APP:
    case THK_EQ:
    case THK_BIN: {
      static const char *const ops[] = {" & ", " | ", " => ", " <=> "};
      if (t->k == THK_BIN && (t->op < THC_AND || t->op > THC_IFF)) {
        i10_fail(I10_RC_INPUT, "unsupported THF witness connective");
      }
      thw_put(b, "(");
      thw_term(b, t->a);
      thw_put(b, t->k == THK_APP ? " @ " : t->k == THK_EQ ? " = " : ops[t->op]);
      thw_term(b, t->b);
      thw_put(b, ")");
      return;
    }
    case THK_NOT:
      thw_put(b, "(~ ");
      thw_term(b, t->a);
      thw_put(b, ")");
      return;
    case THK_EX:
    case THK_ALL:
    case THK_LAM:
      if (!thw_word(t->v->name, 1)) {
        i10_fail(I10_RC_INPUT, "unsupported THF witness binder");
      }
      thw_put(b, t->k == THK_EX ? "(? [" : t->k == THK_ALL ? "(! [" : "(^ [");
      thw_put(b, t->v->name);
      thw_put(b, ":");
      thw_type(b, t->v->ty);
      thw_put(b, "] : ");
      thw_term(b, t->a);
      thw_put(b, ")");
      return;
    default:
      i10_fail(I10_RC_INPUT, "unsupported THF witness term");
  }
}

// The proof is canonical given a witness tuple. Every type and definition
// is a file leaf. Bindings belong to the negated conjecture parent.
static const char *thw_records(const ThWitness *w, const ThTm *inst, const char *path) {
  ThwText b = {.data = i10_alloc(THW_PROOF)};
  for (int i = 0; i < g_th_consts.n; i++) {
    int declare = w->used[i];
    for (int j = 0; j < w->n; j++) {
      declare |= w->choice[j]->id == i;
    }
    if (declare) {
      const ThOriginal *r = w->decl[i];
      thw_put(&b, i10_fmt("thf(thwt%d,type,%s:", i, r->constant->name));
      thw_type(&b, r->constant->ty);
      thw_put(&b, i10_fmt(",file('%s',%s)).\n", path, r->tag));
    }
  }
  for (int i = 0; i < g_th_consts.n; i++) {
    if (w->used[i] && w->def[i]) {
      const ThOriginal *r = w->def[i];
      thw_put(&b, i10_fmt("thf(thwd%d,definition,", i));
      thw_term(&b, r->formula);
      thw_put(&b, i10_fmt(",file('%s',%s)).\n", path, r->tag));
    }
  }
  thw_put(&b, "thf(thwc,conjecture,");
  thw_term(&b, w->goal->formula);
  thw_put(&b, i10_fmt(",file('%s',%s)).\n", path, w->goal->tag));
  thw_put(&b, "thf(thwn,negated_conjecture,(~ ");
  thw_term(&b, w->goal->formula);
  thw_put(&b, "),inference(negated_conjecture,[status(cth)],[thwc])).\n");
  thw_put(&b, "thf(thwi,plain,(~ ");
  thw_term(&b, inst);
  thw_put(&b, "),inference(instantiation,[status(thm)],[thwn:[");
  for (int i = 0; i < w->n; i++) {
    thw_put(&b, i10_fmt("%sbind(%s,$thf(%s))", i ? "," : "", w->var[i]->name, w->choice[i]->name));
  }
  thw_put(&b, "]])).\n");
  thw_put(&b, "thf(thwz,plain,$false,inference(beta_eta_simplification,[status(thm)],[thwi");
  for (int i = 0; i < g_th_consts.n; i++) {
    if (w->used[i] && w->def[i]) {
      thw_put(&b, i10_fmt(",thwd%d", i));
    }
  }
  thw_put(&b, "])).\n");
  return b.data;
}

// Limit visits as well as allocations. Substituting a normalized
// argument can double the depth before the next beta contraction.
static ThTm *thw_reduce(ThTm *t, int depth, int *fuel) {
  if (depth >= THW_DEPTH || --*fuel < 0 ||
      (!(*fuel & 255) && cli_fe_late())) {
    return NULL;
  }
  if (!t->a) {
    return t;
  }
  ThTm *a = thw_reduce(t->a, depth + 1, fuel);
  if (!a) {
    return NULL;
  }
  ThTm *b = t->b ? thw_reduce(t->b, depth + 1, fuel) : NULL;
  if (t->b && !b) {
    return NULL;
  }
  if (t->k == THK_APP && a->k == THK_LAM) {
    ThEnv env = {a->v, b, NULL};
    return thw_reduce(th_subst(a->a, &env), depth + 1, fuel);
  }
  if (t->k == THK_LAM && a->k == THK_APP && a->b->k == THK_VAR &&
      a->b->v == t->v && !th_occurs(a->a, t->v)) {
    return a->a;
  }
  return th_copy(t, a, b);
}

// Compare normal abstractions at the same fresh arguments. Replay uses
// a bijection on their binders instead.
static int thw_same(ThTm *a, ThTm *b) {
  while (a->k == THK_LAM && b->k == THK_LAM && a->v->ty == b->v->ty) {
    ThTm *x = th_var_tm(th_var_new("X", a->v->ty));
    ThEnv ax = {a->v, x, NULL}, bx = {b->v, x, NULL};
    a = th_subst(a->a, &ax);
    b = th_subst(b->a, &bx);
  }
  return th_tm_eq(a, b);
}

static int thw_reflexive(const ThTm *t, int depth) {
  if (depth >= THW_DEPTH || cli_fe_late()) {
    return 0;
  }
  switch (t->k) {
    case THK_TRUE:
      return 1;
    case THK_ALL:
      return thw_reflexive(t->a, depth + 1);
    case THK_EQ:
      return thw_same(t->a, t->b);
    case THK_BIN:
      if (t->op == THC_AND) {
        return thw_reflexive(t->a, depth + 1) && thw_reflexive(t->b, depth + 1);
      }
      return t->op == THC_IFF && thw_same(t->a, t->b);
    default:
      return 0;
  }
}

static ThTm *thw_search(ThWitness *w, int at, int *left) {
  if (!*left || cli_fe_late()) {
    return NULL;
  }
  if (at == w->n) {
    (*left)--;
    ThTm *inst = thw_instance(w);
    if (!inst) {
      return NULL;
    }
    int fuel = THW_NODES / 2;
    ThTm *nf = thw_reduce(th_unfold_tm(inst), 0, &fuel);
    return nf && thw_reflexive(nf, 0) ? inst : NULL;
  }
  for (int i = 0; i < g_th_consts.n && *left; i++) {
    ThConst *c = g_th_consts.v[i];
    if (c->ty == w->var[at]->ty) {
      w->choice[at] = c;
      ThTm *inst = thw_search(w, at + 1, left);
      if (inst) {
        return inst;
      }
    }
  }
  return NULL;
}

static char *thw_prove(const char *text, const char *path) {
  ThWitness *w = i10_alloc(sizeof *w);
  if (!thw_read(w, text)) {
    return NULL;
  }
  for (int i = 0; i < g_th_consts.n; i++) {
    if (w->def[i]) {
      w->def[i]->formula->a->c->def = w->def[i]->formula->b;
    }
  }
  for (int j = 0; j < w->n; j++) {
    int available = 0;
    for (int i = 0; i < g_th_consts.n; i++) {
      available |= ((ThConst *)g_th_consts.v[i])->ty == w->var[j]->ty;
    }
    if (!available) {
      return NULL;
    }
  }
  int left = THW_TRIALS;
  ThTm *inst = thw_search(w, 0, &left);
  if (!inst) {
    return NULL;
  }
  const char *proof = thw_records(w, inst, path);
  return strdup(i10_fmt("%% SZS output start Proof for %s\n%s%% SZS output end Proof for %s\n",
                        path, proof, path));
}

static char *thf_witness(const char *text, const char *path) {
  if (!thw_path(path) || strlen(text) > THW_BYTES) {
    return NULL;
  }
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    th_reset();
    return NULL;
  }
  char *proof = thw_prove(text, path);
  th_reset();
  return proof;
}
