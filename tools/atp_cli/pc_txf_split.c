// A final Boolean argument of P can be expanded into the two cases
// P(...,tt) and P(...,ff). There is no equality in this fragment.
// An erased model can use two extra points for the selectors and map
// either back to any individual at ordinary argument positions.
static const I10Term *pc_txf_split_atom(const I10Form *f) {
  return f && f->kind == I10F_LIT && !f->lit->neg && !f->lit->a->eq ? f->lit->a->l : NULL;
}

static int pc_txf_split_input(void) {
  if (!pc_prob_direct_text || !pc_prob_full_tff || pc_tf1_original || pc_tff_steps.n ||
      !pc_nstep || g_i10_decls.n || pc_tff_inputs.n > 32) {
    return 0;
  }
  int n = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->decl) {
      continue;
    }
    const I10Form *f = r->formula;
    if (f && f->kind == I10F_ALL && f->n == 1) {
      f = f->k[0];
    }
    if (f && f->kind == I10F_CONN && f->n == 2) {
      f = f->k[0];
    }
    const I10Term *t = pc_txf_split_atom(f);
    if (!t || !t->fun || t->nargs < 1 || t->nargs > 2 || r->hypothesis || ++n > PC_TXF_CASE_FILES) {
      return 0;
    }
    int match = 0;
    for (int j = 0; j < pc_tff_inputs.n; j++) {
      const I10Decl *d = ((PcTffRecord *)pc_tff_inputs.v[j])->decl;
      if (d && d->nargs == t->nargs && !strcmp(d->name, t->fun->name->base) &&
          !strcmp(d->args[d->nargs - 1], "$o")) {
        match = 1;
      }
    }
    if (!match) {
      return 0;
    }
  }
  return n > 0;
}

static const char *pc_txf_split_plain(const I10Term *t, int depth) {
  if (!t || t->fool != I10X_PLAIN || depth > 8) {
    return NULL;
  }
  if (t->var) {
    return t->var->base;
  }
  const char  *name = t->fun->name->base;
  const TeSym *d    = te_sym_find(name);
  if (!t->nargs) {
    return name;
  }
  const char *arg[2];
  for (int i = 0; i < t->nargs; i++) {
    if (strcmp(d->args[i], "$i") || !(arg[i] = pc_txf_split_plain(t->args[i], depth + 1))) {
      return NULL;
    }
  }
  return t->nargs == 1 ? i10_fmt("%s(%s)", name, arg[0]) : i10_fmt("%s(%s,%s)", name, arg[0], arg[1]);
}

static const char *pc_txf_split_define(PcTxfComposition *chain, const I10Form *f, const char *v) {
  if (!f || f->n != 2 || chain->n == PC_TXF_COMPOSE_DEFS ||
      (f->kind != I10F_AND && !(f->kind == I10F_CONN && f->conn == I10C_IMPLIES))) {
    return NULL;
  }
  const char *left  = pc_txf_split_plain(pc_txf_split_atom(f->k[0]), 0);
  const char *right = pc_txf_split_plain(pc_txf_split_atom(f->k[1]), 0);
  const char *name  = i10_fmt("bG%d", chain->n);
  if (!left || !right || i10_ss_has(&g_te_names, name) || !pc_erased_symbol(name, v != NULL, 1)) {
    return NULL;
  }
  const char *atom = v ? i10_fmt("%s(%s)", name, v) : name;
  const char *op   = f->kind == I10F_AND ? "&" : "=>";
  const char *def  = i10_fmt("(%s <=> (%s %s %s))", atom, left, op, right);
  chain->symbol[chain->n]    = name;
  chain->formula[chain->n++] = v ? i10_fmt("! [%s] : %s", v, def) : def;
  return atom;
}

static const char *pc_txf_split_cases(PcTxfComposition *chain, const I10Form *f, const char *v) {
  const I10Term *t = pc_txf_split_atom(f);
  if (!t || !t->fun || !t->nargs) {
    return NULL;
  }
  const char  *name = t->fun->name->base;
  const TeSym *d    = te_sym_find(name);
  if (strcmp(d->args[d->nargs - 1], "$o")) {
    return NULL;
  }
  const char *prefix = "";
  if (t->nargs == 2) {
    const char *arg = pc_txf_split_plain(t->args[0], 0);
    if (!arg) {
      return NULL;
    }
    prefix = i10_fmt("%s,", arg);
  }
  const char    *yes = i10_fmt("%s(%stt)", name, prefix);
  const char    *no  = i10_fmt("%s(%sff)", name, prefix);
  const I10Term *arg = t->args[t->nargs - 1];
  if (arg->fool == I10X_FORM && (i10_is_true(arg->form) || i10_is_false(arg->form))) {
    return i10_is_true(arg->form) ? yes : no;
  }
  const char *b = arg->fool == I10X_FORM ? pc_txf_split_define(chain, arg->form, v) :
                                           pc_txf_split_plain(arg, 0);
  return b ? i10_fmt("((%s & %s) | (~(%s) & %s))", b, yes, b, no) : NULL;
}

static int pc_txf_split(u64 before_gc) {
  pc_tff_fof_reset_erasure();
  if (!pc_txf_projection_declare((I10Vec){0}) || i10_ss_has(&g_te_names, "tt") ||
      i10_ss_has(&g_te_names, "ff") || !pc_erased_symbol("tt", 0u, 0) ||
      !pc_erased_symbol("ff", 0u, 0)) {
    return 0;
  }
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *d = g_te_syms.v[i];
    int pred = !strcmp(d->res, "$o");
    if (d->nargs > 2 || (!pred && strcmp(d->res, "$i")) || !pc_tff_fof_name(d->name, 0) ||
        !pc_erased_symbol(d->name, d->nargs, pred)) {
      return 0;
    }
    for (int j = 0; j < d->nargs; j++) {
      if (strcmp(d->args[j], "$i") && !(pred && j == d->nargs - 1 && !strcmp(d->args[j], "$o"))) {
        return 0;
      }
    }
  }
  PcTxfProjection  s = {.tree.nodes = 512};
  PcTxfComposition chain = {0};
  PcTxfCaseFile    files[PC_TXF_CASE_FILES];
  int quantified = 0;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    const I10Form  *f  = in->f;
    if (!pc_tff_fof_name(in->tag, 1) || !pc_txf_projection_form(&s, f, 0, 0)) {
      return 0;
    }
    const char *v = NULL;
    if (f->kind == I10F_ALL) {
      if (f->vs.n != 1 || strcmp(f->vs.v[0]->sort, "$i")) {
        return 0;
      }
      v = f->vs.v[0]->base;
      if (!isupper((unsigned char)*v) || strlen(v) >= PC_NAME) {
        return 0;
      }
      quantified = 1;
      f = f->k[0];
    }
    const char *body;
    if (f->kind == I10F_CONN && f->conn == I10C_IMPLIES && f->n == 2) {
      const char *left  = pc_txf_split_cases(&chain, f->k[0], v);
      const char *right = pc_txf_split_cases(&chain, f->k[1], v);
      body = left && right ? i10_fmt("(%s => %s)", left, right) : NULL;
    } else {
      body = pc_txf_split_cases(&chain, f, v);
    }
    if (!body || strlen(body) > 8192) {
      return 0;
    }
    files[i].name    = in->tag;
    files[i].formula = v ? i10_fmt("! [%s] : %s", v, body) : body;
    files[i].role    = in->conj ? PC_ROLE_CONJ : PC_ROLE_AXIOM;
  }
  if (!chain.n || !pc_txf_case_replay(&chain, files, g_i10_inputs.n, quantified, before_gc)) {
    return 0;
  }
  pc_thf_trace("PCDBG TXF case split verified: %d sources, %d definitions\n", g_i10_inputs.n, chain.n);
  return 1;
}
