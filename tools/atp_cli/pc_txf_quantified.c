// !X:$o. (P(a,X) => ~X) is true at X=false and reduces to
// ~P(a,true) at X=true. Expand a surrounding Boolean argument by cases.
// The proof has no quantifiers and can use the selectors only here.
static int pc_txf_quantified_profile(void) {
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const I10Decl *d = ((PcTffRecord *)pc_tff_inputs.v[i])->decl;
    if (d && d->nargs == 2 && !strcmp(d->args[1], "$o")) {
      return 1;
    }
  }
  return 0;
}

static const char *pc_txf_quantified_head(const I10Term *term) {
  if (!term || !term->fun || term->nargs != 2 || !term->args[0]->fun ||
      term->args[0]->nargs || term->args[0]->fool != I10X_PLAIN) {
    return NULL;
  }
  return i10_fmt("%s(%s", term->fun->name->base, term->args[0]->fun->name->base);
}

static const char *pc_txf_quantified_expand(const I10Input *in) {
  const I10Form *f = in->f;
  const char *outer = NULL;
  if (!in->conj) {
    const I10Term *app = pc_txf_split_atom(f);
    outer = pc_txf_quantified_head(app);
    if (!outer || app->args[1]->fool != I10X_FORM) {
      return NULL;
    }
    f = app->args[1]->form;
  }
  if (f->kind != I10F_ALL || f->vs.n != 1 || strcmp(f->vs.v[0]->sort, "$o")) {
    return NULL;
  }
  const I10Name *v = f->vs.v[0];
  f = f->k[0];
  if (!in->conj) {
    if (f->kind != I10F_CONN || f->conn != I10C_IMPLIES || f->n != 2 ||
        f->k[1]->kind != I10F_NOT) {
      return NULL;
    }
    const I10Term *rhs = pc_txf_split_atom(f->k[1]->k[0]);
    if (!rhs || rhs->var != v) {
      return NULL;
    }
    f = f->k[0];
  }
  const I10Term *app  = pc_txf_split_atom(f);
  const char    *head = pc_txf_quantified_head(app);
  if (!head || app->args[1]->var != v) {
    return NULL;
  }
  const char *test = i10_fmt("%s,tt)", head);
  if (in->conj) {
    return i10_fmt("(%s,ff) & %s)", head, test);
  }
  const char *yes = i10_fmt("%s,tt)", outer);
  const char *no  = i10_fmt("%s,ff)", outer);
  return i10_fmt("((~(%s) & %s) | (%s & %s))", test, yes, test, no);
}

static int pc_txf_quantified_prepare(PcTxfCaseFile *files) {
  if (pc_tff_inputs.n > 16 || pc_tff_steps.n > 128 || g_i10_decls.n || pc_tf1_original) {
    return 0;
  }
  pc_tff_fof_reset_erasure();
  if (!pc_txf_projection_declare((I10Vec){0}) || g_i10_inputs.n != 2 ||
      g_te_syms.n + 2 != pc_tff_inputs.n || i10_ss_has(&g_te_names, "tt") ||
      i10_ss_has(&g_te_names, "ff")) {
    return 0;
  }
  PcTxfProjection s = {.tree.nodes = 256};
  for (int i = 0; i < 2; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    if ((!in->conj && strcmp(in->role, "axiom")) || !pc_tff_fof_name(in->tag, 1) ||
        !pc_txf_projection_form(&s, in->f, 0, 0)) {
      return 0;
    }
    files[i].name    = in->tag;
    files[i].formula = pc_txf_quantified_expand(in);
    files[i].role    = in->conj ? PC_ROLE_CONJ : PC_ROLE_AXIOM;
    if (!files[i].formula) {
      return 0;
    }
  }
  // Give the proof its own selector sort. Keep the original argument
  // vector immutable and reject any collisions before adding guards.
  const char *selector = "\x04selector";
  for (int i = 0; i < g_te_syms.n; i++) {
    TeSym *d = g_te_syms.v[i];
    if (!pc_tff_fof_name(d->name, 0)) {
      return 0;
    }
    if (d->nargs == 2 && !strcmp(d->res, "$o") &&
        !strcmp(d->args[0], "$i") && !strcmp(d->args[1], "$o")) {
      d->args = i10_alloc(2 * sizeof *d->args);
      d->args[0] = "$i";
      d->args[1] = selector;
    } else if (d->nargs || strcmp(d->res, "$i")) {
      return 0;
    }
  }
  for (int i = 0; i < 2; i++) {
    TeSym *d = i10_alloc(sizeof *d);
    *d = (TeSym){.name = i ? "ff" : "tt", .res = selector};
    te_sym_put(d);
  }
  return 1;
}

static int pc_txf_quantified_proof(const I10Form *f, int depth) {
  if (!f || depth > 16 || f->kind == I10F_ALL || f->kind == I10F_EX) {
    return 0;
  }
  if (f->kind == I10F_LIT) {
    const I10Term *p = f->lit->a->l;
    if (f->lit->a->eq || !p->fun || !te_sym_find(p->fun->name->base)) {
      return 0;
    }
    for (int i = 0; i < p->nargs; i++) {
      const I10Term *t = p->args[i];
      if (!t->fun || t->nargs || !te_sym_find(t->fun->name->base)) {
        return 0;
      }
    }
    return 1;
  }
  for (int i = 0; i < f->n; i++) {
    if (!pc_txf_quantified_proof(f->k[i], depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_txf_quantified_finish(const PcTxfCaseFile *files, int count, u64 before_gc) {
  for (int i = 0; i < count; i++) {
    const TeSym *d = g_te_syms.v[i];
    if (!pc_erased_symbol(d->name, d->nargs, d->nargs == 2)) {
      return 0;
    }
  }
  PcTxfComposition chain = {0};
  if (!pc_txf_case_replay(&chain, files, 2, 0, before_gc)) {
    return 0;
  }
  pc_thf_trace("PCDBG TXF quantified selectors verified: 2 sources, %d records\n", pc_nstep);
  return 1;
}
