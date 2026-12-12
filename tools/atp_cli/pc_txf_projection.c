// A refutation can use a first-order subset of a monomorphic problem
// with Boolean terms. Check the entire typed input before selecting any
// premises. No Boolean-argument formula can become an erased proof leaf.
enum { PC_TXF_LOCAL_DEPTH = 16, PC_TXF_LOCALS = 256 };

typedef struct {
  PcTffFofInput tree;
  const I10Fun *active[PC_TXF_LOCAL_DEPTH];
  I10StrSet     locals;
  int           level, ordinary;
} PcTxfProjection;

static int pc_txf_projection_input(void) {
  if (!pc_prob_direct_text || !pc_prob_full_tff || pc_tf1_original || pc_tff_steps.n ||
      !pc_nstep || pc_tff_inputs.n > PC_ERASED_ORIGINALS) {
    return 0;
  }
  int sort = 0, argument = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const I10Decl *d = ((PcTffRecord *)pc_tff_inputs.v[i])->decl;
    if (d) {
      sort |= d->is_sort;
      for (int j = 0; j < d->nargs; j++) {
        argument |= d->args[j] && !strcmp(d->args[j], "$o");
      }
    }
  }
  return sort && argument;
}

static int pc_txf_value_sort(const char *sort) {
  return sort && (!strcmp(sort, "$o") || !strcmp(sort, "$i") || i10_ss_has(&g_te_sorts, sort));
}

static int pc_txf_projection_form(PcTxfProjection *s, const I10Form *f, int n, int depth);

static const char *pc_txf_projection_term(PcTxfProjection *s, const I10Term *t, int n, int depth) {
  if (!t || depth >= PC_TFF_FOF_INPUT_DEPTH || --s->tree.nodes < 0) {
    return NULL;
  }
  switch (t->fool) {
    case I10X_FORM:
      s->ordinary = 0;
      return pc_txf_projection_form(s, t->form, n, depth + 1) ? "$o" : NULL;
    case I10X_ITE: {
      s->ordinary = 0;
      if (t->nargs != 3 || t->args[0]->fool != I10X_FORM ||
          !pc_txf_projection_term(s, t->args[0], n, depth + 1)) {
        return NULL;
      }
      const char *yes = pc_txf_projection_term(s, t->args[1], n, depth + 1);
      const char *no  = pc_txf_projection_term(s, t->args[2], n, depth + 1);
      return yes && no && !strcmp(yes, no) ? yes : NULL;
    }
    case I10X_LET: {
      s->ordinary = 0;
      if (!t->let || t->let->n != 1 || s->level == PC_TXF_LOCAL_DEPTH) {
        return NULL;
      }
      const I10LetDef *def = t->let->defs[0];
      const I10Fun    *sym = def->sym;
      if (def->nparams || !sym || sym->arity || sym->name->base[0] != '\x04' ||
          i10_ss_has(&s->locals, sym->name->base)) {
        return NULL;
      }
      const TeSym *decl = te_sym_find(sym->name->base);
      const char  *rhs  = pc_txf_projection_term(s, def->rhs, n, depth + 1);
      if (!decl || decl->nargs || !rhs || strcmp(rhs, decl->res)) {
        return NULL;
      }
      i10_ss_add(&s->locals, sym->name->base);
      s->active[s->level++] = sym;
      const char *result = pc_txf_projection_term(s, t->let->body, n, depth + 1);
      s->level--;
      return result;
    }
    case I10X_PLAIN:
      break;
    default:
      return NULL;
  }
  if (t->var) {
    for (int i = n - 1; i >= 0; i--) {
      if (!strcmp(s->tree.bound[i]->base, t->var->base)) {
        return s->tree.bound[i] == t->var ? t->var->sort : NULL;
      }
    }
    return NULL;
  }
  if (!t->fun || t->nargs != t->fun->arity) {
    return NULL;
  }
  const char *name = t->fun->name->base;
  if (*name == '\x04') {
    int i = 0;
    while (i < s->level && s->active[i] != t->fun) {
      i++;
    }
    if (i == s->level) {
      return NULL;
    }
  }
  const TeSym *d = te_sym_find(name);
  if (!d || d->nargs != t->nargs) {
    return NULL;
  }
  for (int i = 0; i < t->nargs; i++) {
    const char *arg = pc_txf_projection_term(s, t->args[i], n, depth + 1);
    if (!arg || strcmp(arg, d->args[i])) {
      return NULL;
    }
    if (!strcmp(arg, "$o")) {
      s->ordinary = 0;
    }
  }
  return d->res;
}

static int pc_txf_projection_form(PcTxfProjection *s, const I10Form *f, int n, int depth) {
  if (!f || depth >= PC_TFF_FOF_INPUT_DEPTH || --s->tree.nodes < 0) {
    return 0;
  }
  switch (f->kind) {
    case I10F_LIT: {
      const I10Atom *a = f->lit->a;
      const char *left  = pc_txf_projection_term(s, a->l, n, depth + 1);
      const char *right = a->eq ? pc_txf_projection_term(s, a->r, n, depth + 1) : "$o";
      if (!left || !right || strcmp(left, right)) {
        return 0;
      }
      if (a->eq && !strcmp(left, "$o")) {
        s->ordinary = 0;
      }
      return 1;
    }
    case I10F_ALL:
    case I10F_EX:
      if (f->n != 1 || !f->vs.n || f->vs.n > PC_TFF_MAX_BINDERS - n) {
        return 0;
      }
      for (int i = 0; i < f->vs.n; i++) {
        I10Name *v = f->vs.v[i];
        if (v->ty || !pc_txf_value_sort(v->sort)) {
          return 0;
        }
        for (int j = 0; j < i; j++) {
          if (!strcmp(f->vs.v[j]->base, v->base)) {
            return 0;
          }
        }
        if (!strcmp(v->sort, "$o")) {
          s->ordinary = 0;
        }
        s->tree.bound[n++] = v;
      }
      break;
    case I10F_CONN:
      if (f->conn != I10C_IMPLIES && f->conn != I10C_FOLLOWS && f->conn != I10C_XOR) {
        return 0;
      }
      break;
    case I10F_EQUIV:
    case I10F_NOT:
    case I10F_OR:
    case I10F_AND:
      break;
    default:
      return 0;
  }
  for (int i = 0; i < f->n; i++) {
    if (!pc_txf_projection_form(s, f->k[i], n, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_txf_projection_declare(I10Vec locals) {
  if (locals.n > PC_TXF_LOCALS) {
    return 0;
  }
  // The reader registers local declarations separately, using a fresh
  // internal name for each scope. Preserve the declared result type.
  for (int i = 0; i < locals.n; i++) {
    I10Decl *d = locals.v[i];
    if (*d->name != '\x04' || d->is_sort || d->nargs || d->ntv || d->tarity) {
      return 0;
    }
    i10_push(&g_i10_decls, d);
  }
  I10StrSet labels = {0}, symbols = {0};
  int goals = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source || !te_word(r->name, 1) || strlen(r->name) > 4096 ||
        strpbrk(r->text, "'\"") || i10_ss_has(&labels, r->name)) {
      return 0;
    }
    i10_ss_add(&labels, r->name);
    i10_ss_add(&g_te_names, r->name);
    I10Decl *d = r->decl;
    if (d) {
      if (!te_word(d->name, 0) || strlen(d->name) >= PC_NAME || pc_curry_name(d->name) ||
          i10_ss_has(&symbols, d->name) || d->ntv || d->tarity ||
          d->nargs > PC_TFF_FOF_MAX_ARITY) {
        return 0;
      }
      i10_ss_add(&symbols, d->name);
      i10_push(&g_i10_decls, d);
    } else {
      int goal = r->role == PC_ROLE_CONJ;
      if (!r->formula || (goal ? ++goals > 1 : r->role != PC_ROLE_AXIOM && !r->hypothesis)) {
        return 0;
      }
      const char *role = goal ? "conjecture" : r->hypothesis ? "hypothesis" : "axiom";
      I10Input *in = i10_alloc(sizeof *in);
      *in = (I10Input){.tag = r->name, .role = role, .conj = goal, .f = r->formula};
      i10_push(&g_i10_inputs, in);
    }
  }
  te_declare();
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *d = g_te_syms.v[i];
    if (!pc_txf_value_sort(d->res)) {
      return 0;
    }
    for (int j = 0; j < d->nargs; j++) {
      if (!pc_txf_value_sort(d->args[j])) {
        return 0;
      }
    }
  }
  return goals == 1;
}

static int pc_txf_projection_prepare(void) {
  I10Vec locals = g_i10_decls;
  pc_tff_fof_reset_erasure();
  if (!pc_txf_projection_declare(locals)) {
    pc_thf_trace("PCDBG TXF projection declaration refused\n");
    return 0;
  }
  PcTxfProjection s = {.tree.nodes = PC_ERASED_NODES};
  u8 *ordinary = i10_alloc((size_t)g_i10_inputs.n);
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    s.ordinary = 1;
    if (!pc_txf_projection_form(&s, in->f, 0, 0)) {
      pc_thf_trace("PCDBG TXF projection type refused: %s nodes left=%d\n", in->tag, s.tree.nodes);
      return 0;
    }
    ordinary[i] = s.ordinary;
  }
  if (s.locals.n != locals.n) {
    return 0;
  }
  I10StrSet cited = {0};
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->exact_fof_file || step->erased_long_name) {
      i10_ss_add(&cited, step->erased_long_name ? step->erased_long_name : step->src_name);
    } else if (!step->exact_fof_definition && !step->erased_naming && !step->erased_skolems &&
               !step->exact_thf_inference) {
      return 0;
    }
    if (step->erased_theory || step->erased_normalization || step->erased_theory_axiom) {
      return 0;
    }
  }
  // Compute one conservative tag set over all ordinary formulas,
  // including uncited formulas that made a guard necessary in the proof.
  TeWalk walk = {0};
  PcTffFofInput subset = {.nodes = PC_ERASED_NODES};
  int kept = 0, goal = 0;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    if (ordinary[i]) {
      walk.neg = in->conj;
      te_walk(&walk, in->f);
    }
    if (!i10_ss_has(&cited, in->tag)) {
      continue;
    }
    if (!ordinary[i] || !pc_tff_fof_form(&subset, in->f, 0, 0)) {
      pc_thf_trace("PCDBG TXF projection leaf refused: %s\n", in->tag);
      return 0;
    }
    te_check_form(in->f);
    goal += in->conj;
    g_i10_inputs.v[kept++] = g_i10_inputs.v[i];
  }
  if (!goal || kept != cited.n || g_te_free_naked) {
    return 0;
  }
  g_i10_inputs.n = kept;
  te_allocate_tags();
  pc_thf_trace("PCDBG TXF projection checked=%d cited=%d locals=%d nodes=%d\n",
               pc_tff_inputs.n, kept, locals.n, PC_ERASED_NODES - s.tree.nodes);
  return 1;
}

static int pc_txf_projection_signature(void) {
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *d = g_te_syms.v[i];
    int ordinary = *d->name != '\x04';
    for (int j = 0; j < d->nargs; j++) {
      ordinary &= strcmp(d->args[j], "$o") != 0;
    }
    if (ordinary && !pc_erased_symbol(d->name, d->nargs, !strcmp(d->res, "$o"))) {
      return 0;
    }
  }
  for (int i = 0; i < g_te_tagfn.n; i++) {
    if (!pc_erased_symbol(g_te_tagfn.v[i], 1u, 0)) {
      return 0;
    }
  }
  return 1;
}
