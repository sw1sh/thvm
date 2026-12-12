// Closed Boolean equations. Each inner application gets its own fresh
// proposition, in postorder. Certificate order need not be dependency
// order, so reconstruct all definitions before authenticating any leaf.
enum { PC_TXF_COMPOSE_DEFS = 32, PC_TXF_COMPOSE_STEPS = 1024 };

typedef struct {
  const PcTxfSignature *sig;
  const char           *symbol[PC_TXF_COMPOSE_DEFS];
  const char           *formula[PC_TXF_COMPOSE_DEFS];
  int                   n;
} PcTxfComposition;

static const char *pc_txf_compose(PcTxfComposition *chain, const I10Term *term, int depth) {
  // The parser sees an equation side in term position. Use the actual
  // declared result and argument sorts, irrespective of its predicate bit.
  if (depth > PC_TXF_COMPOSE_DEFS || !pc_txf_declared(chain->sig, term)) {
    return NULL;
  }
  const char *name = term->fun->name->base;
  if (!term->nargs) {
    return depth ? name : NULL;
  }
  const char *arg = pc_txf_compose(chain, term->args[0], depth + 1);
  if (!arg) {
    return NULL;
  }
  const char *body = i10_fmt("((%s & %s(tt)) | (~%s & %s(ff)))", arg, name, arg, name);
  if (!depth) {
    return body;
  }
  if (chain->n == PC_TXF_COMPOSE_DEFS) {
    return NULL;
  }
  int index = chain->n++;
  const char *symbol = i10_fmt("bG%d", index);
  if (i10_ss_has(&g_te_names, symbol) || !pc_erased_symbol(symbol, 0u, 1)) {
    return NULL;
  }
  chain->symbol[index] = symbol;
  chain->formula[index] = i10_fmt("(%s <=> %s)", symbol, body);
  return symbol;
}

static int pc_txf_composition_rule(const PcStep *step) {
  static const char *const rules[] = {
    "negated_conjecture", "nnf_transformation", "skolemisation", "cnf_transformation",
    "resolution", "avatar_component_clause", "avatar_split_clause",
    "avatar_contradiction_clause", "avatar_sat_refutation"
  };
  if (!step->simple_rule || step->par_compound || step->erased_skolems ||
      (!step->erased_naming && (!step->exact_thf_inference || step->n_new_syms)) ||
      (step->role != PC_ROLE_PLAIN && step->role != PC_ROLE_NEGCONJ)) {
    return 0;
  }
  for (size_t i = 0; i < sizeof rules / sizeof rules[0]; i++) {
    if (!strcmp(step->rule_name, rules[i])) {
      return 1;
    }
  }
  return 0;
}

enum { PC_TXF_CASE_FILES = 4 };

typedef struct {
  const char *name;
  const char *formula;
  int         role;
} PcTxfCaseFile;

static int pc_txf_case_replay(const PcTxfComposition *chain, const PcTxfCaseFile *files,
                              int n, int quantified, u64 before_gc);

static int pc_txf_composition(const PcTxfSignature *sig, u64 before_gc) {
  const PcTffRecord *goal = pc_tff_inputs.v[sig->n];
  const I10Form *f = goal->formula;
  if (pc_nstep > PC_TXF_COMPOSE_STEPS || f->kind != I10F_LIT ||
      f->lit->neg || !f->lit->a->eq) {
    return 0;
  }
  pc_tff_fof_reset_erasure();
  for (int i = 0; i < sig->n; i++) {
    const I10Decl *decl = sig->decl[i];
    if (!pc_tff_fof_name(decl->name, 0) || pc_curry_name(decl->name) ||
        !pc_erased_symbol(decl->name, decl->nargs, 1)) {
      return 0;
    }
    i10_ss_add(&g_te_names, decl->name);
  }
  if (!pc_erased_symbol("tt", 0u, 0) || !pc_erased_symbol("ff", 0u, 0)) {
    return 0;
  }
  PcTxfComposition chain = {.sig = sig};
  const char *lhs = pc_txf_compose(&chain, f->lit->a->l, 0);
  const char *rhs = pc_txf_compose(&chain, f->lit->a->r, 0);
  if (!lhs || !rhs || !chain.n) {
    return 0;
  }
  PcTxfCaseFile file = {goal->name, i10_fmt("(%s <=> %s)", lhs, rhs), PC_ROLE_CONJ};
  if (!pc_txf_case_replay(&chain, &file, 1, 0, before_gc)) {
    return 0;
  }
  pc_thf_trace("PCDBG TXF Boolean composition verified: %d definitions\n", chain.n);
  return 1;
}

static int pc_txf_case_replay(const PcTxfComposition *chain, const PcTxfCaseFile *files,
                              int n, int quantified, u64 before_gc) {
  if (n < 1 || n > PC_TXF_CASE_FILES || pc_nstep > PC_TXF_COMPOSE_STEPS) {
    return 0;
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  scope->erased_tff = 1;
  u8 seen[PC_TXF_COMPOSE_DEFS] = {0};
  u8 cited[PC_TXF_CASE_FILES] = {0};
  int originals = 0, definitions = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (!step->erased_record || !step->ftext || !pc_tff_fof_name(step->name, 1) ||
        step->open_fof || step->thf_info || strlen(step->ftext) > 8192 ||
        strpbrk(step->ftext, "'\"") || !pc_erased_spellings(step->ftext) ||
        fol_depth(step->formula, 65u) > 64u || pc_max_var(step->formula) > (quantified ? 8u : 0u)) {
      return 0;
    }
    if (step->rule != R_INPUT) {
      if (!pc_txf_composition_rule(step)) {
        return 0;
      }
      continue;
    }
    if (step->exact_avatar_definition && step->avatar_definition) {
      continue;
    }
    const char *formula;
    if (step->exact_fof_file && !strcmp(step->src_file, pc_prob_directive)) {
      int j = 0;
      while (j < n && strcmp(step->src_name, files[j].name)) {
        j++;
      }
      if (j == n || cited[j] || step->role != files[j].role) {
        return 0;
      }
      cited[j] = 1u;
      formula = files[j].formula;
      scope->originals[i] = 1u;
      originals++;
    } else if (step->exact_fof_definition && step->role == PC_ROLE_AXIOM &&
               step->n_new_syms == 1 && step->new_syms[0]) {
      int j = 0;
      while (j < chain->n && strcmp(step->new_syms[0], chain->symbol[j])) {
        j++;
      }
      if (j == chain->n || seen[j]) {
        return 0;
      }
      seen[j] = 1u;
      definitions++;
      formula = chain->formula[j];
    } else {
      return 0;
    }
    PcParse parse;
    Term expected = pc_parse_read(formula, &parse);
    if (!expected || gc_count() != before_gc || !pc_alpha_eq(expected, step->formula)) {
      pc_thf_trace("PCDBG TXF Boolean composition refused: %s\n", step->name);
      return 0;
    }
    scope->authenticated[i] = 1u;
  }
  return originals == n && definitions == chain->n && pc_erased_finish(before_gc);
}
