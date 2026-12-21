// A standard finite interpretation of monomorphic THF. Each arrow
// denotes the *full* function space. A function's code in base |B|
// lists its values on A, least significant digit first. A size greater
// than THM_CAP is a sentinel, never a bound for universal quantification.
enum {
  THM_SORTS = 8, THM_TYPES = 512, THM_CAP = 65536, THM_OVER = THM_CAP + 1,
  THM_DEPTH = 384, THM_WORK = 1200000, THM_TRIALS = 2048
};
#define THM_UNKNOWN UINT32_MAX

typedef struct {
  u32 start, radix, cells, seen;
} ThmTable;

typedef struct {
  ThOriginalIndex index;
  ThTy *sort[THM_SORTS];
  int nsort;
  const ThOriginal *decl[THW_RECORDS], *def[THW_RECORDS];
  ThTm *goal;
  ThTm *axiom[THW_RECORDS];
  int nax;
  u8 mark[THW_RECORDS];
  u32 size[THM_TYPES], value[THW_RECORDS];
  ThmTable tables[THW_RECORDS];
  int fuel;
} ThModel;

static int thm_closed(ThModel *m, const ThTm *t, int depth) {
  if (depth >= THM_DEPTH || --m->fuel < 0) {
    return 0;
  }
  if (t->k == THK_CONST) {
    int i = t->c->id;
    if (!m->decl[i] || m->mark[i] == 1u) {
      return 0;
    }
    m->mark[i] = 1u;
    if (m->def[i] && !thm_closed(m, m->def[i]->formula->b, depth + 1)) {
      return 0;
    }
    m->mark[i] = 0u;
    return 1;
  }
  return (!t->a || thm_closed(m, t->a, depth + 1)) &&
         (!t->b || thm_closed(m, t->b, depth + 1));
}

static int thm_read(ThModel *m, const char *text) {
  g_th_node_limit = THW_NODES;
  thf_read_originals_bounded(text, &m->index, THW_BYTES, THW_RECORDS, 0);
  if (g_th_consts.n > THW_RECORDS || g_th_tys.n > THM_TYPES || g_th_polymorphic) {
    return 0;
  }
  m->sort[m->nsort++] = g_th_i;
  for (int i = 0; i < m->index.count; i++) {
    ThOriginal *r = &m->index.records[i];
    if (!strcmp(r->role, "type")) {
      if (!thw_word(r->symbol, 0) || !strncmp(r->symbol, "thfm_", 5u)) {
        return 0;
      }
      if (r->constant) {
        m->decl[r->constant->id] = r;
      } else if (r->sort && m->nsort < THM_SORTS) {
        m->sort[m->nsort++] = r->sort;
      } else {
        return 0;
      }
      continue;
    }
    ThVar *scope[THW_DEPTH];
    ThTm *f = r->formula;
    if (!f || !thw_scoped(f, scope, 0, 0)) {
      return 0;
    }
    if (!strcmp(r->role, "definition")) {
      if (f->k != THK_EQ || f->a->k != THK_CONST || f->a->ty != f->b->ty ||
          m->def[f->a->c->id]) {
        return 0;
      }
      m->def[f->a->c->id] = r;
      f->a->c->def = f->b;
    } else if (!strcmp(r->role, "axiom")) {
      m->axiom[m->nax++] = f;
    } else if (!strcmp(r->role, "conjecture") && !m->goal) {
      m->goal = f;
    } else {
      return 0;
    }
  }
  m->fuel = THW_NODES;
  for (int i = 0; i < m->nax; i++) {
    if (!thm_closed(m, m->axiom[i], 0)) {
      return 0;
    }
  }
  if (m->goal && !thm_closed(m, m->goal, 0)) {
    return 0;
  }
  // Install every definition, including ones the goal never reaches.
  // They must be total acyclic assignments over the primitive symbols.
  for (int i = 0; i < g_th_consts.n; i++) {
    if (!m->decl[i] || (m->def[i] && !thm_closed(m, m->def[i]->formula->a, 0))) {
      return 0;
    }
  }
  return m->index.count != 0;
}

static int thm_sizes(ThModel *m, const u32 *sizes) {
  m->size[g_th_o->id] = 2u;
  for (int i = 0; i < m->nsort; i++) {
    if (sizes[i] < 1u || sizes[i] > 4u) {
      return 0;
    }
    m->size[m->sort[i]->id] = sizes[i];
  }
  for (int i = 0; i < g_th_tys.n; i++) {
    const ThTy *ty = g_th_tys.v[i];
    if (ty->open || ty->ctor || ty->param) {
      return 0;
    }
    if (ty->fun) {
      u32 n = m->size[ty->dom->id], base = m->size[ty->cod->id];
      u64 k = 1u;
      if (base > 1u) {
        for (u32 j = 0; j < n && k <= THM_CAP; j++) {
          k *= base;
        }
      }
      m->size[i] = k <= THM_CAP ? (u32)k : THM_OVER;
    }
    if (!m->size[i]) {
      return 0;
    }
  }
  return 1;
}

static int thm_work(ThModel *m, int depth) {
  return depth < THM_DEPTH && --m->fuel >= 0 && ((m->fuel & 511) || !cli_fe_late());
}

// Search by evaluating pending applications against closures. A lambda
// consumed by an application needs no table of its own.
typedef struct ThmEnv ThmEnv;
typedef struct {
  const ThTm *term;
  const ThmEnv *closure;
  u32 code;
} ThmValue;

struct ThmEnv {
  const ThVar *v;
  ThmValue value;
  const ThmEnv *outer;
};

typedef struct ThmArg {
  ThmValue value;
  const struct ThmArg *next;
} ThmArg;

static u32 thm_eval(ThModel *m, const ThTm *t, const ThmEnv *e, const ThmArg *args, int depth);

static u32 thm_apply(ThModel *m, const ThTy *ty, ThmValue v, const ThmArg *args, int depth,
                     ThmTable *table) {
  if (v.term) {
    return thm_eval(m, v.term, v.closure, args, depth + 1);
  }
  u32 value = v.code;
  u32 offset = 0u, span = table ? table->cells : 0u;
  while (args && (value || span)) {
    if (!ty->fun || m->size[ty->id] == THM_OVER) {
      return THM_UNKNOWN;
    }
    ThmValue arg = args->value;
    u32 index = arg.term ? thm_eval(m, arg.term, arg.closure, NULL, depth + 1) : arg.code;
    if (index >= m->size[ty->dom->id]) {
      return THM_UNKNOWN;
    }
    if (span) {
      span /= m->size[ty->dom->id];
      offset += span * index;
    }
    ty = ty->cod;
    u32 base = m->size[ty->id];
    for (u32 j = 0; j < index; j++) {
      value /= base;
    }
    value %= base;
    args = args->next;
  }
  if (span) {
    table->seen |= ((1u << span) - 1u) << offset;
  }
  return value;
}

static u32 thm_eval(ThModel *m, const ThTm *t, const ThmEnv *e, const ThmArg *args, int depth) {
  if (!thm_work(m, depth)) {
    return THM_UNKNOWN;
  }
  switch (t->k) {
    case THK_TRUE:  { return 1u; }
    case THK_FALSE: { return 0u; }
    case THK_VAR:
      for (; e; e = e->outer) {
        if (e->v == t->v) {
          return thm_apply(m, t->ty, e->value, args, depth, NULL);
        }
      }
      return THM_UNKNOWN;
    case THK_CONST:
      if (t->c->def) {
        return thm_eval(m, t->c->def, NULL, args, depth + 1);
      }
      return thm_apply(m, t->ty, (ThmValue){.code = m->value[t->c->id]}, args, depth,
                       &m->tables[t->c->id]);
    case THK_APP: {
      ThmArg arg = {{t->b, e, 0u}, args};
      return thm_eval(m, t->a, e, &arg, depth + 1);
    }
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      ThmEnv env = {.v = t->v, .outer = e};
      if (t->k == THK_LAM && args) {
        env.value = args->value;
        return thm_eval(m, t->a, &env, args->next, depth + 1);
      }
      u32 n = m->size[t->v->ty->id], base = m->size[t->a->ty->id];
      u32 value = 0u, place = 1u;
      if (t->k == THK_LAM) {
        if (base == 1u) {
          return 0u;
        }
        if (m->size[t->ty->id] == THM_OVER) {
          return THM_UNKNOWN;
        }
      }
      for (u32 j = 0; j < (n == THM_OVER ? 1u : n); j++) {
        env.value.code = j;
        u32 v = thm_eval(m, t->a, &env, NULL, depth + 1);
        if (v >= base) {
          return THM_UNKNOWN;
        }
        if (t->k == THK_LAM) {
          value += v * place;
          place *= base;
        } else if (v == (u32)(t->k == THK_EX)) {
          return v;
        }
      }
      if (n == THM_OVER) {
        return THM_UNKNOWN;
      }
      return t->k == THK_LAM ? value : (u32)(t->k == THK_ALL);
    }
    case THK_NOT: {
      u32 v = thm_eval(m, t->a, e, NULL, depth + 1);
      return v < 2u ? 1u - v : THM_UNKNOWN;
    }
    case THK_BIN:
    case THK_EQ: {
      u32 a = thm_eval(m, t->a, e, NULL, depth + 1);
      if (a == THM_UNKNOWN) {
        return THM_UNKNOWN;
      }
      if (t->k == THK_BIN) {
        if (t->op == THC_AND && !a) {
          return 0u;
        }
        if ((t->op == THC_IMP && !a) || (t->op == THC_OR && a)) {
          return 1u;
        }
      }
      u32 b = thm_eval(m, t->b, e, NULL, depth + 1);
      if (b == THM_UNKNOWN) {
        return THM_UNKNOWN;
      }
      if (t->k == THK_EQ || t->op == THC_IFF) {
        return a == b;
      }
      return t->op >= THC_AND && t->op <= THC_IMP ? b : THM_UNKNOWN;
    }
    default:
      return THM_UNKNOWN;
  }
}

// Replay on beta-normal terms, with only numerical environments. This
// path neither calls the closure evaluator nor enumerates assignments.
typedef struct ThmBind {
  const ThVar *var;
  u32 value;
  const struct ThmBind *prev;
} ThmBind;

static u32 thm_eval_table(ThModel *m, const ThTm *t, const ThmBind *e, int depth) {
  if (!thm_work(m, depth)) {
    return THM_UNKNOWN;
  }
  switch (t->k) {
    case THK_TRUE:  { return 1u; }
    case THK_FALSE: { return 0u; }
    case THK_CONST:
      return m->def[t->c->id] ? THM_UNKNOWN : m->value[t->c->id];
    case THK_VAR:
      for (; e; e = e->prev) {
        if (e->var == t->v) {
          return e->value;
        }
      }
      return THM_UNKNOWN;
    case THK_NOT: {
      u32 x = thm_eval_table(m, t->a, e, depth + 1);
      return x <= 1u ? !x : THM_UNKNOWN;
    }
    case THK_APP: {
      u32 f = thm_eval_table(m, t->a, e, depth + 1);
      if (f == 0u || f == THM_UNKNOWN) {
        return f;
      }
      u32 i = thm_eval_table(m, t->b, e, depth + 1);
      u32 radix = m->size[t->ty->id];
      if (i >= m->size[t->b->ty->id] || m->size[t->a->ty->id] == THM_OVER) {
        return THM_UNKNOWN;
      }
      u32 place = 1u;
      for (u32 j = 0u; j < i; j++) {
        place *= radix;
      }
      return (f / place) % radix;
    }
    case THK_LAM: {
      u32 radix = m->size[t->a->ty->id];
      if (m->size[t->ty->id] == THM_OVER) {
        return THM_UNKNOWN;
      }
      if (radix == 1u) {
        return 0u;
      }
      u32 y = 0u;
      for (u32 i = m->size[t->v->ty->id]; i > 0u; i--) {
        ThmBind b = {t->v, i - 1u, e};
        u32 v = thm_eval_table(m, t->a, &b, depth + 1);
        if (v >= radix) {
          return THM_UNKNOWN;
        }
        y = y * radix + v;
      }
      return y;
    }
    case THK_ALL:
    case THK_EX: {
      u32 n = m->size[t->v->ty->id];
      u32 result = t->k == THK_ALL;
      for (u32 i = 0; i < n; i++) {
        if (n == THM_OVER && i != 0u) {
          return THM_UNKNOWN;
        }
        ThmBind b = {t->v, i, e};
        u32 v = thm_eval_table(m, t->a, &b, depth + 1);
        if (v != result) {
          return v;
        }
      }
      return result;
    }
    case THK_EQ:
    case THK_BIN: {
      u32 x = thm_eval_table(m, t->a, e, depth + 1);
      if (x == THM_UNKNOWN) {
        return THM_UNKNOWN;
      }
      if (t->k == THK_BIN) {
        if (t->op == THC_IMP && x == 0u) {
          return 1u;
        }
        if ((t->op == THC_AND && x == 0u) || (t->op == THC_OR && x == 1u)) {
          return x;
        }
      }
      u32 y = thm_eval_table(m, t->b, e, depth + 1);
      if (y == THM_UNKNOWN) {
        return THM_UNKNOWN;
      }
      if (t->k == THK_EQ) {
        return x == y;
      }
      switch (t->op) {
        case THC_AND: { return x && y; }
        case THC_OR:  { return x || y; }
        case THC_IMP: { return !x || y; }
        case THC_IFF: { return x == y; }
        default:      { return THM_UNKNOWN; }
      }
    }
    default:
      return THM_UNKNOWN;
  }
}

static int thm_verify(ThModel *m) {
  for (int i = 0; i < g_th_consts.n; i++) {
    ThConst *c = g_th_consts.v[i];
    u32 count = m->size[c->ty->id];
    if (m->value[i] >= count || (m->value[i] && (m->def[i] || count == THM_OVER))) {
      return 0;
    }
  }
  int fuel = THW_NODES;
  m->fuel = 4 * THM_WORK;
  for (int i = 0; i < m->nax + (m->goal != NULL); i++) {
    ThTm *formula = i < m->nax ? m->axiom[i] : m->goal;
    ThTm *normal = thw_reduce(th_unfold_tm(formula), 0, &fuel);
    if (!normal || thm_eval_table(m, normal, NULL, 0) != (u32)(i < m->nax)) {
      return 0;
    }
  }
  return !cli_fe_late();
}

// Interpretations give both typed domain closures and the full equations.
// The integer tuple lets replay recover the model without doing a search.
static void thm_element(ThwText *b, const ThTy *ty, u32 x) {
  if (ty == g_th_o) {
    thw_put(b, x ? "$true" : "$false");
  } else {
    thw_put(b, i10_fmt(ty->fun ? "thfm_v%d_%u" : "thfm_fmb_%d_%u", ty->id, x));
  }
}

static int thm_tabulated(const ThModel *m, const ThTy *ty) {
  return m->size[ty->id] > 1u && m->size[ty->id] <= THM_CAP;
}

static void thm_table(ThwText *b, const ThModel *m, const char *name, const ThTy *type, u32 code) {
  const ThTy *end = type;
  int arity = 0;
  while (end->fun) {
    arity++;
    end = end->cod;
  }
  if (!thm_tabulated(m, type)) {
    if (code) {
      i10_fail(I10_RC_INPUT, "unsupported THF model table");
    }
    thw_put(b, i10_fmt("(%s = ", name));
    int k = 0;
    for (const ThTy *ty = type; ty->fun; ty = ty->cod) {
      thw_put(b, i10_fmt("(^ [V%d:", k++));
      thw_type(b, ty->dom);
      thw_put(b, "] : ");
    }
    thm_element(b, end, 0u);
    for (int j = 0; j <= arity; j++) {
      thw_put(b, ")");
    }
  } else {
    u32 count = 1u;
    for (const ThTy *ty = type; ty->fun; ty = ty->cod) {
      count *= m->size[ty->dom->id];
    }
    if (count > 1u) {
      thw_put(b, "(");
    }
    for (u32 j = 0; j < count; j++) {
      thw_put(b, j ? " & (" : "(");
      for (int h = 0; h < arity; h++) {
        thw_put(b, "(");
      }
      thw_put(b, name);
      u32 stride = count;
      for (const ThTy *ty = type; ty->fun; ty = ty->cod) {
        u32 width = m->size[ty->dom->id];
        stride /= width;
        thw_put(b, " @ ");
        thm_element(b, ty->dom, j / stride % width);
        thw_put(b, ")");
      }
      thw_put(b, " = ");
      thm_element(b, end, code % m->size[end->id]);
      code /= m->size[end->id];
      thw_put(b, ")");
    }
    if (count > 1u) {
      thw_put(b, ")");
    }
  }
}

static void thm_map(ThwText *b, const ThModel *m, const ThConst *c) {
  const ThTy *end = c->ty;
  while (end->fun) {
    end = end->cod;
  }
  const char *kind = end == g_th_o ? "predicate" : c->ty->fun ? "function" : "constant";
  thw_put(b, i10_fmt("thf(thfm_%s_%s,interpretation-mappings,", kind, c->name));
  if (m->def[c->id]) {
    thw_term(b, m->def[c->id]->formula);
  } else {
    thm_table(b, m, c->name, c->ty, m->value[c->id]);
  }
  thw_put(b, ").\n");
}

// Every higher-order argument of a nontrivial table has at most 16
// possible values. Name each function once and give its complete table.
// Types are interned after their subtypes, so references point backwards.
static void thm_arguments(ThwText *b, const ThModel *m) {
  u8 needed[THM_TYPES] = {0};
  for (int i = 0; i < g_th_consts.n; i++) {
    ThConst *c = g_th_consts.v[i];
    if (!m->def[i] && thm_tabulated(m, c->ty)) {
      for (const ThTy *t = c->ty; t->fun; t = t->cod) {
        needed[t->dom->id] = t->dom->fun;
      }
    }
  }
  for (int i = g_th_tys.n - 1; i >= 0; i--) {
    if (needed[i] && m->size[i] > 1u) {
      for (const ThTy *t = g_th_tys.v[i]; t->fun; t = t->cod) {
        needed[t->dom->id] = t->dom->fun;
      }
    }
  }
  for (int i = 0; i < g_th_tys.n; i++) {
    if (!needed[i]) {
      continue;
    }
    const ThTy *ty = g_th_tys.v[i];
    for (u32 j = 0; j < m->size[i]; j++) {
      const char *name = i10_fmt("thfm_v%d_%u", i, j);
      thw_put(b, i10_fmt("thf(thfm_at%d_%u,type,%s:", i, j, name));
      thw_type(b, ty);
      thw_put(b, ").\n");
      thw_put(b, i10_fmt("thf(thfm_av%d_%u,interpretation-mappings,", i, j));
      thm_table(b, m, name, ty, j);
      thw_put(b, ").\n");
    }
  }
}

static const char *thm_records(const ThModel *m, const char *path) {
  ThwText b = {.data = i10_alloc(THW_PROOF)};
  for (int i = 1; i < m->nsort; i++) {
    thw_put(&b, i10_fmt("thf(thfm_sort%d,type,%s:$tType).\n", i, m->sort[i]->name));
  }
  for (int i = 0; i < m->nsort; i++) {
    ThTy *ty = m->sort[i];
    u32 n = m->size[ty->id];
    for (u32 j = 0; j < n; j++) {
      thw_put(&b, i10_fmt("thf(thfm_d%d_%u,type,", i, j));
      thm_element(&b, ty, j);
      thw_put(&b, i10_fmt(":%s", ty->name));
      if (!i && !j) {
        thw_put(&b, i10_fmt(",creator(findproof,[source('%s'),sizes([", path));
        for (int k = 0; k < m->nsort; k++) {
          thw_put(&b, i10_fmt("%s%u", k ? "," : "", m->size[m->sort[k]->id]));
        }
        thw_put(&b, "]),values([");
        for (int k = 0; k < g_th_consts.n; k++) {
          thw_put(&b, i10_fmt("%s%u", k ? "," : "", m->value[k]));
        }
        thw_put(&b, "])])");
      }
      thw_put(&b, ").\n");
    }
    thw_put(&b, i10_fmt("thf(thfm_domain%d,interpretation-domains,((! [X:%s] : (", i, ty->name));
    for (u32 j = 0; j < n; j++) {
      thw_put(&b, j ? " | (X = " : "(X = ");
      thm_element(&b, ty, j);
      thw_put(&b, ")");
    }
    thw_put(&b, "))");
    for (u32 j = 1; j < n; j++) {
      for (u32 k = 0; k < j; k++) {
        thw_put(&b, " & (");
        thm_element(&b, ty, j);
        thw_put(&b, " != ");
        thm_element(&b, ty, k);
        thw_put(&b, ")");
      }
    }
    thw_put(&b, ")).\n");
  }
  for (int i = 0; i < g_th_consts.n; i++) {
    ThConst *c = g_th_consts.v[i];
    thw_put(&b, i10_fmt("thf(thfm_t%d,type,%s:", i, c->name));
    thw_type(&b, c->ty);
    thw_put(&b, ").\n");
  }
  thm_arguments(&b, m);
  for (int i = 0; i < g_th_consts.n; i++) {
    thm_map(&b, m, g_th_consts.v[i]);
  }
  return b.data;
}

// Refine one finite structure by ruling out the observations that made
// an axiom false or the conjecture true. Each failed evaluation reads a
// subset of the function tables. An uninspected cell is free to change.
enum { THM_CELLS = 16 };

static int thm_stop(void *unused) {
  (void)unused;
  return cli_fe_late();
}

static int thm_cells(ThModel *m, Cdcl *sat) {
  memset(m->tables, 0, sizeof m->tables);
  memset(m->value, 0, sizeof m->value);
  for (int i = 0; i < g_th_consts.n; i++) {
    ThConst *c = g_th_consts.v[i];
    if (m->def[i] || !thm_tabulated(m, c->ty)) {
      continue;
    }
    const ThTy *ty = c->ty;
    u32 count = 1u;
    while (ty->fun) {
      count *= m->size[ty->dom->id];
      ty = ty->cod;
    }
    u32 radix = m->size[ty->id];
    if (count > THM_CELLS || radix < 2u || radix > 4u) {
      return 0;
    }
    m->tables[i] = (ThmTable){.start = sat->nvars, .radix = radix, .cells = count};
    for (u32 j = 0; j < count; j++) {
      if (radix == 2u) {
        if (cdcl_new_var(sat) == CDCL_NONE) {
          return 0;
        }
        continue;
      }
      CdclLit row[4];
      for (u32 d = 0; d < radix; d++) {
        u32 v = cdcl_new_var(sat);
        if (v == CDCL_NONE) {
          return 0;
        }
        row[d] = cdcl_lit(v, 0);
        for (u32 k = 0; k < d; k++) {
          CdclLit disjoint[2] = {row[k] ^ 1u, row[d] ^ 1u};
          if (!cdcl_add_clause(sat, disjoint, 2u)) {
            return 0;
          }
        }
      }
      if (!cdcl_add_clause(sat, row, radix)) {
        return 0;
      }
    }
  }
  return 1;
}

static int thm_assign(ThModel *m, const Cdcl *sat) {
  for (int i = 0; i < g_th_consts.n; i++) {
    const ThmTable *q = &m->tables[i];
    u32 code = 0u;
    for (u32 j = q->cells; j > 0u; j--) {
      u32 d = 0u;
      if (q->radix == 2u) {
        d = sat->model[q->start + j - 1u] == 1;
      } else {
        u32 base = q->start + (j - 1u) * q->radix;
        while (d < q->radix && sat->model[base + d] != 1) {
          d++;
        }
        if (d == q->radix) {
          return 0;
        }
      }
      code = code * q->radix + d;
    }
    m->value[i] = code;
  }
  return 1;
}

static int thm_refine(ThModel *m, Cdcl *sat) {
  CdclLit clause[THW_RECORDS * THM_CELLS];
  u32 n = 0;
  for (int i = 0; i < g_th_consts.n; i++) {
    const ThmTable *q = &m->tables[i];
    u32 code = m->value[i];
    for (u32 j = 0; j < q->cells; j++) {
      u32 d = code % q->radix;
      code /= q->radix;
      if (q->seen & (1u << j)) {
        clause[n++] = q->radix == 2u ? cdcl_lit(q->start + j, (int)d)
                                     : cdcl_lit(q->start + j * q->radix + d, 1);
      }
    }
  }
  return n && cdcl_add_clause(sat, clause, n);
}

static int thm_search(ThModel *m, Cdcl *sat) {
  if (!thm_cells(m, sat)) {
    return 0;
  }
  m->fuel = THM_WORK;
  for (int n = 0; n < THM_TRIALS && m->fuel > 0 && !cli_fe_late(); n++) {
    if (sat->nvars && (cdcl_solve(sat, NULL, 0u, 2048u) != 1 || !thm_assign(m, sat))) {
      return 0;
    }
    int yes = 1;
    for (int j = 0; j < m->nax + (m->goal != NULL); j++) {
      for (int k = 0; k < g_th_consts.n; k++) {
        m->tables[k].seen = 0u;
      }
      ThTm *t = j < m->nax ? m->axiom[j] : m->goal;
      u32 v = thm_eval(m, t, NULL, NULL, 0);
      if (v != (u32)(j < m->nax)) {
        if (v == THM_UNKNOWN || !thm_refine(m, sat)) {
          return 0;
        }
        yes = 0;
        break;
      }
    }
    if (yes) {
      return 1;
    }
  }
  return 0;
}

static int thm_try(ThModel *m) {
  Cdcl *sat = cdcl_new();
  if (!sat) {
    return 0;
  }
  sat->mem_limit = (u64)32 << 20;
  sat->poll = thm_stop;
  int ok = thm_search(m, sat);
  cdcl_free(sat);
  return ok && thm_verify(m);
}

static char *thm_find(const char *text, const char *path, int *counter) {
  ThModel *m = i10_alloc(sizeof *m);
  if (!thm_read(m, text)) {
    return NULL;
  }
  for (u32 n = 1; n <= 4u && !cli_fe_late(); n++) {
    int mixed = n > 1u && m->nsort > 1;
    for (int s = 0; s <= (mixed ? m->nsort : 0); s++) {
      u32 sizes[THM_SORTS];
      for (int j = 0; j < m->nsort; j++) {
        sizes[j] = !s || s - 1 == j ? n : 1u;
      }
      if (!thm_sizes(m, sizes)) {
        return NULL;
      }
      if (thm_try(m)) {
        *counter = m->goal != NULL;
        const char *model = thm_records(m, path);
        return strdup(i10_fmt("%% SZS output start FiniteModel for %s\n%s%% SZS output end FiniteModel for %s\n",
                               path, model, path));
      }
    }
  }
  return NULL;
}

static char *thf_model(const char *text, const char *path, int *counter) {
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    th_reset();
    return NULL;
  }
  char *out = thm_find(text, path, counter);
  th_reset();
  return out;
}

#undef THM_UNKNOWN

// Read from the original text. The generic preprocessor may have done
// relevance selection or expanded only the first directive on a line.
static char *thf_direct(const char *text, const char *path, int *model, int *counter) {
  char *raw = strdup(text);
  char *flat = malloc(THW_BYTES + 1u);
  char *result = NULL;
  const char *src = raw && flat ? thf_flat_source(raw, path, flat, THW_BYTES) : NULL;
  if (src && !cli_fe_late()) {
    const char *goal = strstr(src, "conjecture");
    if (goal && strchr(goal, '?')) {
      result = thf_witness(src, path);
    }
    if (!result && !cli_fe_late()) {
      result = thf_model(src, path, counter);
      *model = result != NULL;
    }
  }
  free(flat);
  free(raw);
  return result;
}
