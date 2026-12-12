typedef struct {
  I10StrMap ids;
  I10StrMap last;
  u32 *symbols;
  u32 length;
  u32 capacity;
  u32 symbol_count;
  u32 visits;
  int record;  // Zero when collecting functions from the selected formulas.
  int equality;
  int functions_only;
} TffRelevance;

static void tff_relevance_form(const I10Form *f, TffRelevance *scan);

static void tff_relevance_symbol(const char *name, TffRelevance *scan) {
  int *id = i10_sm_slot(&scan->ids, name);
  if (*id == 0) {
    *id = (int)++scan->symbol_count;
  }
  if (scan->record == 0) {
    return;
  }
  int *last = i10_sm_slot(&scan->last, name);
  if (*last == scan->record) {
    return;
  }
  *last = scan->record;
  if (scan->length == scan->capacity) {
    scan->capacity = scan->capacity == 0 ? 256u : 2u * scan->capacity;
    u32 *next = i10_alloc((size_t)scan->capacity * sizeof(u32));
    if (scan->length > 0) {
      memcpy(next, scan->symbols, (size_t)scan->length * sizeof(u32));
    }
    scan->symbols = next;
  }
  scan->symbols[scan->length++] = (u32)(*id - 1);
}

static void tff_relevance_term(const I10Term *t, TffRelevance *scan) {
  if ((scan->visits++ & 255u) == 0) {
    cli_fe_check("typed premise selection");
  }
  if (t->fool == I10X_FORM) {
    tff_relevance_form(t->form, scan);
    return;
  }
  if (t->fool == I10X_LET) {
    for (int i = 0; i < t->let->n; i++) {
      tff_relevance_term(t->let->defs[i]->rhs, scan);
    }
    tff_relevance_term(t->let->body, scan);
    return;
  }
  int start = 0;
  if (t->fun != NULL) {
    const char *name = t->fun->name->base;
    if (scan->record == 0) {
      tff_relevance_symbol(name, scan);
    } else {
      if ((unsigned char)name[0] >= 32u && name[0] != '$') {
        tff_relevance_symbol(name, scan);
      }
      if (g_i10_tf1) {
        const T1Sym *s = t1_sym_find(name);
        start = s == NULL ? 0 : s->ntv;
      }
    }
  }
  for (int i = start; i < t->nargs; i++) {
    tff_relevance_term(t->args[i], scan);
  }
}

static void tff_relevance_form(const I10Form *f, TffRelevance *scan) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    if (scan->functions_only && !a->eq) {
      for (int i = 0; i < a->l->nargs; i++) {
        tff_relevance_term(a->l->args[i], scan);
      }
      return;
    }
    tff_relevance_term(a->l, scan);
    if (a->eq) {
      if (scan->equality) {
        tff_relevance_symbol("\x01=", scan);
      }
      tff_relevance_term(a->r, scan);
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    tff_relevance_form(f->k[i], scan);
  }
}

// Vampire Shell/Preprocess.cpp runs GoalGuessing before SInE. Use
// original units so generated sort tags and Skolems cannot seed selection.
static void tff_guess_goals(u8 *seeds, u32 count, u8 mode, u8 limit) {
  int top = mode == FOF_GTG_EXISTS_TOP || mode == FOF_GTG_EXISTS_ALL;
  int sym = limit && (mode == FOF_GTG_EXISTS_SYM || mode == FOF_GTG_EXISTS_ALL ||
                      mode == FOF_GTG_ALL);
  TffRelevance scan = {.functions_only = 1};
  u32 *ends = sym ? i10_alloc((size_t)count * sizeof(u32)) : NULL;
  for (u32 i = 0; i < count; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    const I10Form *f = in->f;
    if (strcmp(in->role, "hypothesis") == 0) {
      seeds[i] = 0;
    }
    if (top && (f->kind == I10F_EX ||
                (f->kind == I10F_NOT && f->k[0]->kind == I10F_ALL))) {
      seeds[i] = 1;
    }
    if (sym) {
      scan.record = (int)i + 1;
      tff_relevance_form(f, &scan);
      ends[i] = scan.length;
    }
  }
  if (!sym || !scan.length) {
    return;
  }
  u32 *uses = i10_alloc((size_t)scan.symbol_count * sizeof(u32));
  for (u32 p = 0; p < scan.length; p++) {
    if ((p & 1023u) == 0u) {
      cli_fe_check("typed goal guessing");
    }
    uses[scan.symbols[p]]++;
  }
  for (u32 i = 0, p = 0; i < count; i++) {
    for (; p < ends[i]; p++) {
      if (uses[scan.symbols[p]] <= limit) {
        seeds[i] = 1;
      }
    }
  }
}

// If a goal measure m satisfies m(f(...,X,...)) = m(X) - k, k > 0,
// admit f as well as the goal signature. This is a premise filter only.
// Every original is still type-checked and a pruned search cannot certify SAT.
static int tff_descent_edge(const I10Term *lhs, const I10Term *rhs, TffRelevance *scan,
                            const u8 *goal, u8 *allowed) {
  if (!lhs->fun || lhs->nargs != 1 || !rhs->fun || rhs->nargs != 2) {
    return 0;
  }
  const char *op = rhs->fun->name->base;
  int diff = strcmp(op, "\x03$difference") == 0;
  if (!diff && strcmp(op, "\x03$sum") != 0) {
    return 0;
  }
  const I10Term *base = rhs->args[0], *step = rhs->args[1], *app = lhs->args[0];
  if (!app->fun || !app->nargs || !base->fun || base->nargs != 1 ||
      strcmp(base->fun->name->base, lhs->fun->name->base) || !base->args[0]->var ||
      !step->fun || step->nargs || step->fun->name->base[0] != '\x01') {
    return 0;
  }
  TaNum k;
  if (!ta_parse(step->fun->name->base + 1, &k) || k.s != TA_INT ||
      (diff ? k.n <= 0 : k.n >= 0)) {
    return 0;
  }
  int measure = i10_sm_get(&scan->ids, lhs->fun->name->base);
  int symbol = i10_sm_get(&scan->ids, app->fun->name->base);
  if (!measure || !symbol || !goal[measure - 1]) {
    return 0;
  }
  for (int i = 0; i < app->nargs; i++) {
    if (app->args[i]->var == base->args[0]->var) {
      allowed[symbol - 1] = 1;
      return 1;
    }
  }
  return 0;
}

static int tff_descent_symbols(const I10Form *f, TffRelevance *scan, const u8 *goal, u8 *allowed) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return a->eq && !f->lit->neg &&
           (tff_descent_edge(a->l, a->r, scan, goal, allowed) ||
            tff_descent_edge(a->r, a->l, scan, goal, allowed));
  }
  int found = 0;
  for (int i = 0; i < f->n; i++) {
    found |= tff_descent_symbols(f->k[i], scan, goal, allowed);
  }
  return found;
}

// Include a projection p of a goal constructor c if p(c(...,X,...)) = X.
static int tff_projection_edge(const I10Term *lhs, const I10Term *rhs, TffRelevance *scan,
                               const u8 *goal, u8 *allowed) {
  if (lhs->fun == NULL || lhs->nargs != 1 || rhs->var == NULL) {
    return 0;
  }
  const I10Term *app = lhs->args[0];
  if (app->fun == NULL || !app->nargs) {
    return 0;
  }
  int constructor = i10_sm_get(&scan->ids, app->fun->name->base);
  int projection  = i10_sm_get(&scan->ids, lhs->fun->name->base);
  if (!constructor || !projection || !goal[constructor - 1]) {
    return 0;
  }
  int match = 0;
  for (int i = 0; i < app->nargs; i++) {
    if (app->args[i]->var == NULL) {
      return 0;
    }
    match |= app->args[i]->var == rhs->var;
  }
  if (match) {
    allowed[projection - 1] = 1;
  }
  return match;
}

static int tff_projection_symbols(const I10Form *f, TffRelevance *scan, const u8 *goal, u8 *allowed) {
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  if (f->kind != I10F_LIT || f->lit->neg || !f->lit->a->eq) {
    return 0;
  }
  const I10Atom *a = f->lit->a;
  return tff_projection_edge(a->l, a->r, scan, goal, allowed) ||
         tff_projection_edge(a->r, a->l, scan, goal, allowed);
}

static u8 *tff_signature_select(TffRelevance *scan, const u32 *offsets, const u8 *seeds,
                                u32 count, int projection) {
  if (!scan->symbol_count) {
    return NULL;
  }
  u8 *goal = i10_alloc(scan->symbol_count);
  for (u32 i = 0; i < count; i++) {
    if (seeds[i]) {
      for (u32 p = offsets[i]; p < offsets[i + 1]; p++) {
        goal[scan->symbols[p]] = 1;
      }
    }
  }
  u8 *allowed = i10_alloc(scan->symbol_count);
  memcpy(allowed, goal, scan->symbol_count);
  int found = 0;
  for (u32 i = 0; i < count; i++) {
    if (!seeds[i]) {
      cli_fe_check("typed signature selection");
      const I10Input *in = g_i10_inputs.v[i];
      found |= projection ? tff_projection_symbols(in->f, scan, goal, allowed)
                          : tff_descent_symbols(in->f, scan, goal, allowed);
    }
  }
  if (!found) {
    return NULL;
  }
  u8 *keep = i10_alloc(count);
  u32 kept = 0;
  for (u32 i = 0; i < count; i++) {
    keep[i] = 1;
    for (u32 p = offsets[i]; p < offsets[i + 1]; p++) {
      if (!allowed[scan->symbols[p]]) {
        keep[i] = 0;
        break;
      }
    }
    kept += keep[i];
  }
  if (g_cli_verbose) {
    fprintf(stderr, "FindProof: typed %s: %u/%u input record(s)\n",
            projection ? "projection" : "descent", kept, count);
  }
  return kept < count ? keep : NULL;
}

static u8 *tff_select_relevance(FofRelevance relevance) {
  u32 count = (u32)g_i10_inputs.n;
  u32 *offsets = i10_alloc(((size_t)count + 1u) * sizeof(u32));
  u8 *seeds = i10_alloc(count);
  TffRelevance scan = {.equality = relevance.sine != NULL};
  for (u32 i = 0; i < count; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    seeds[i] = strcmp(in->role, "axiom") != 0 && strcmp(in->role, "definition") != 0 &&
               strcmp(in->role, "lemma") != 0 && strcmp(in->role, "theorem") != 0 &&
               strcmp(in->role, "corollary") != 0 && strcmp(in->role, "plain") != 0;
    scan.record = (int)i + 1;
    tff_relevance_form(in->f, &scan);
    offsets[i + 1u] = scan.length;
  }
  if (relevance.tfa_descent || relevance.tf0_projection) {
    return tff_signature_select(&scan, offsets, seeds, count, relevance.tf0_projection);
  }
  if (relevance.gtg != FOF_GTG_OFF && relevance.sine != NULL) {
    tff_guess_goals(seeds, count, relevance.gtg, relevance.gtgl);
  }
  AtpSineInput input = {offsets, scan.symbols, seeds, count, scan.symbol_count};
  u8 *keep = i10_alloc(count);
  int ok = relevance.sine != NULL
    ? atp_sine_select(&input, *relevance.sine, keep, fof_relevance_stop, NULL)
    : atp_mepo_select(&input, relevance.mepo_limit, keep, fof_relevance_stop, NULL);
  if (!ok) {
    cli_fe_check("typed premise selection");
    i10_fail(I10_RC_INPUT, "out of memory in typed premise selection");
  }
  if (g_cli_verbose) {
    const char *method = relevance.sine != NULL ? "SInE" : "MePo";
    u32 kept = 0;
    for (u32 i = 0; i < count; i++) {
      if (keep[i]) {
        const I10Input *in = g_i10_inputs.v[i];
        fprintf(stderr, "FindProof: typed %s kept %s\n", method, in->tag);
        kept++;
      }
    }
    fprintf(stderr, "FindProof: typed %s: %u/%u input record(s)\n", method, kept, count);
  }
  return keep;
}

static void t1_filter_functions(const I10Vec *records) {
  TffRelevance scan = {0};
  for (int i = 0; i < records->n; i++) {
    const I10Input *in = records->v[i];
    tff_relevance_form(in->f, &scan);
  }
  int n = 0;
  for (int i = 0; i < g_t1_funs.n; i++) {
    const T1Sym *s = g_t1_funs.v[i];
    if (*i10_sm_slot(&scan.ids, s->name) != 0) {
      g_t1_funs.v[n++] = g_t1_funs.v[i];
    }
  }
  g_t1_funs.n = n;
}
