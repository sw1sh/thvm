// Local declarations have private parser names, absent from the source
// record list. Only single, nonrecursive, nullary bindings are supported.
struct PcTx1Input {
  I10Vec       locals;
  I10StrMap    index;
  I10StrSet    seen;
  const I10Fun *active[PC_TFF_MAX_BINDERS];
  int          n;
};

static int pc_tx1_begin(PcTf1Original *input, I10Vec locals) {
  PcTx1Input *tx = i10_alloc(sizeof *tx);
  input->tx = tx;
  tx->locals = locals;
  for (int i = 0; i < locals.n; i++) {
    const I10Decl *d = locals.v[i];
    if (!d || d->name[0] != '\x04' || d->is_sort || d->ntv || d->nargs ||
        !d->tres || i10_sm_get(&tx->index, d->name)) {
      return 0;
    }
    *i10_sm_slot(&tx->index, d->name) = i + 1;
  }
  return 1;
}

static int pc_tx1_term(PcTf1Original *input, const I10Term *term, int n, int depth, int type) {
  PcTx1Input *tx = input->tx;
  if (type && term->fool != I10X_PLAIN) {
    return 0;
  }
  switch (term->fool) {
    case I10X_FORM:
      return term->form && pc_tf1_body(input, term->form, n, depth + 1);
    case I10X_ITE:
      return term->nargs == 3 && term->args[0]->fool == I10X_FORM &&
             pc_tf1_term(input, term->args[0], n, depth + 1, 0, 1) &&
             pc_tf1_term(input, term->args[1], n, depth + 1, 0, 0) &&
             pc_tf1_term(input, term->args[2], n, depth + 1, 0, 0);
    case I10X_LET: {
      if (!term->let || term->let->n != 1 || tx->n == PC_TFF_MAX_BINDERS) {
        return 0;
      }
      const I10LetDef *def = term->let->defs[0];
      const char *name = def->sym->name->base;
      int ix = i10_sm_get(&tx->index, name);
      if (!ix || def->nparams || i10_ss_has(&tx->seen, name)) {
        return 0;
      }
      const I10Decl *decl = tx->locals.v[ix - 1];
      if (!pc_tf1_term(input, decl->tres, n, depth + 1, 1, 0) ||
          !pc_tf1_term(input, def->rhs, n, depth + 1, 0, 0)) {
        return 0;
      }
      i10_ss_add(&tx->seen, name);
      tx->active[tx->n++] = def->sym;
      int ok = pc_tf1_term(input, term->let->body, n, depth + 1, 0, 0);
      tx->n--;
      return ok;
    }
    case I10X_PLAIN:
      break;
    default:
      return 0;
  }
  if (term->var) {
    for (int i = 0; i < n; i++) {
      if (input->tree.bound[i] == term->var) {
        return type == t1_tvar(term->var);
      }
    }
    return 0;
  }
  if (!term->fun) {
    return 0;
  }
  const char *name = term->fun->name->base;
  if (name[0] == '\x04') {
    for (int j = 0; j < tx->n; j++) {
      if (tx->active[j] == term->fun) {
        return !type && !term->nargs;
      }
    }
    return 0;
  }
  if (type && !term->nargs && (!strcmp(name, "$i") || !strcmp(name, "\003$i") ||
                               !strcmp(name, "$o") || !strcmp(name, "\003$o"))) {
    return 1;
  }
  int id = i10_sm_get(&input->decls, name);
  if (!id) {
    return 0;
  }
  const I10Decl *decl = ((const PcTffRecord *)pc_tff_inputs.v[id - 1])->decl;
  if (type != decl->is_sort || term->nargs != (type ? decl->tarity : decl->ntv + decl->nargs)) {
    return 0;
  }
  if (!type) {
    // The record reader infers predicate position before all declarations
    // are indexed. TX1 permits a function with a Boolean instance here.
    // Restore the declared kind. t1_holds checks the actual result sort.
    term->fun->pred = !strcmp(decl->res, "$o");
    term->fun->res = term->fun->pred ? NULL : &g_i10_ty_i;
  }
  for (int j = 0; j < term->nargs; j++) {
    if (!pc_tf1_term(input, term->args[j], n, depth + 1, type || j < decl->ntv, 0)) {
      return 0;
    }
  }
  return 1;
}

// Every generated definition is reconstructed even if its parent was
// filtered. Keep these out of the list authorized for file() citations.
static int pc_tx1_finish(void) {
  if (!g_t1_extended || !g_t1_defs.n || g_t1_defs.n > PC_ERASED_ORIGINALS) {
    return 0;
  }
  I10Vec all = g_i10_inputs;
  for (int i = 0; i < g_t1_defs.n; i++) {
    i10_push(&all, g_t1_defs.v[i]);
  }
  t1_name_types();
  t1_tag_inputs(all);
  for (int i = 0; i < all.n; i++) {
    const I10Input *in = all.v[i];
    t1_erase_binders(in->f);
    te_check_form(in->f);
  }
  g_i10_decls.n = 0;
  pc_thf_trace("PCDBG erased TX1 checked inputs=%d formulas=%d helpers=%d\n",
               pc_tff_inputs.n, g_i10_inputs.n, g_t1_defs.n);
  return g_te_used.n == 1 && i10_ss_has(&g_te_used_set, "$i");
}

// A nullary value is the left side in both branches of tf_cases or
// the single equation generated for a let. Compare the entire formula,
// including both conditions and right sides, against the fresh name.
static int pc_tx1_definition(const PcStep *step) {
  if (!pc_tf1_original || !g_t1_extended || !step->exact_fof_definition ||
      step->role != PC_ROLE_AXIOM || step->open_fof || step->n_new_syms != 1 ||
      !step->new_syms[0] || step->thf_info) {
    return 0;
  }
  for (int i = 0; i < g_t1_defs.n; i++) {
    const I10Input *in = g_t1_defs.v[i];
    const I10Form *eq = in->f;
    if (eq->kind == I10F_AND && eq->n == 2 && eq->k[0]->kind == I10F_CONN &&
        eq->k[0]->conn == I10C_IMPLIES && eq->k[0]->n == 2) {
      eq = eq->k[0]->k[1];
    }
    if (eq->kind != I10F_LIT || eq->lit->neg || !eq->lit->a->eq) {
      continue;
    }
    const I10Term *lhs = eq->lit->a->l;
    if (!lhs->fun || lhs->nargs || strcmp(lhs->fun->name->base, step->new_syms[0])) {
      continue;
    }
    TpBuf rendered = {0};
    TeWalk walk = {.out = &rendered};
    te_walk(&walk, in->f);
    PcParse parse;
    Term expected = rendered.s ? pc_parse_read(rendered.s, &parse) : 0;
    free(rendered.s);
    return expected && !pc_max_var(expected) && pc_alpha_eq(expected, step->formula);
  }
  return 0;
}

// These are ground congruence conflicts with no arithmetic interpretation.
// The caller has checked the exact status and theory(equality) source.
static int pc_tx1_conflict(Term formula) {
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (!pc_clause_lits(formula, lits, &n) || n < 2 || n > 16) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    int neg;
    Term a, b;
    if (!pc_plain_eq(pc_lit_atom(lits[i], &neg), &a, &b)) {
      return 0;
    }
  }
  return pc_cc_valid(formula);
}
