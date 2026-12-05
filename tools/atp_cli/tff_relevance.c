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
} T1Relevance;

static void t1_relevance_form(const I10Form *f, T1Relevance *scan);

static void t1_relevance_symbol(const char *name, T1Relevance *scan) {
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

static void t1_relevance_term(const I10Term *t, T1Relevance *scan) {
  if ((scan->visits++ & 255u) == 0) {
    cli_fe_check("polymorphic premise selection");
  }
  if (t->fool == I10X_FORM) {
    t1_relevance_form(t->form, scan);
    return;
  }
  if (t->fool == I10X_LET) {
    for (int i = 0; i < t->let->n; i++) {
      t1_relevance_term(t->let->defs[i]->rhs, scan);
    }
    t1_relevance_term(t->let->body, scan);
    return;
  }
  int start = 0;
  if (t->fun != NULL) {
    const char *name = t->fun->name->base;
    if (scan->record == 0) {
      t1_relevance_symbol(name, scan);
    } else {
      if ((unsigned char)name[0] >= 32u && name[0] != '$') {
        t1_relevance_symbol(name, scan);
      }
      const T1Sym *s = t1_sym_find(name);
      start = s == NULL ? 0 : s->ntv;
    }
  }
  for (int i = start; i < t->nargs; i++) {
    t1_relevance_term(t->args[i], scan);
  }
}

static void t1_relevance_form(const I10Form *f, T1Relevance *scan) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    t1_relevance_term(a->l, scan);
    if (a->eq) {
      if (scan->equality) {
        t1_relevance_symbol("\x01=", scan);
      }
      t1_relevance_term(a->r, scan);
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    t1_relevance_form(f->k[i], scan);
  }
}

static u8 *t1_select_relevance(FofRelevance relevance) {
  u32 count = (u32)g_i10_inputs.n;
  u32 *offsets = i10_alloc(((size_t)count + 1u) * sizeof(u32));
  u8 *seeds = i10_alloc(count);
  T1Relevance scan = {.equality = relevance.sine != NULL};
  for (u32 i = 0; i < count; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    seeds[i] = strcmp(in->role, "axiom") != 0 && strcmp(in->role, "definition") != 0 &&
               strcmp(in->role, "plain") != 0;
    scan.record = (int)i + 1;
    t1_relevance_form(in->f, &scan);
    offsets[i + 1u] = scan.length;
  }
  AtpSineInput input = {offsets, scan.symbols, seeds, count, scan.symbol_count};
  u8 *keep = i10_alloc(count);
  int ok = relevance.sine != NULL
    ? atp_sine_select(&input, *relevance.sine, keep, fof_relevance_stop, NULL)
    : atp_mepo_select(&input, relevance.mepo_limit, keep, fof_relevance_stop, NULL);
  if (!ok) {
    cli_fe_check("polymorphic premise selection");
    i10_fail(I10_RC_INPUT, "out of memory in polymorphic premise selection");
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
  T1Relevance scan = {0};
  for (int i = 0; i < records->n; i++) {
    const I10Input *in = records->v[i];
    t1_relevance_form(in->f, &scan);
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
