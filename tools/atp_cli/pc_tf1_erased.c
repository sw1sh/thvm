// Admit pure polymorphic input only for the erased refutation route.
// Check the entire original before projecting file leaves. Never import
// proof signatures or a proof-directed selection.
// Source syntax has an independent budget from proof binders. HOL4
// ITP061_7.ax has 68 variables in one list, ITP036_7.ax depth 360.
enum { PC_TF1_INPUT_BINDERS = 512, PC_TF1_INPUT_DEPTH = 512 };
typedef struct PcTx1Input PcTx1Input;
typedef struct {
  PcTx1Input     *tx;
  I10StrMap      decls;
  struct {
    I10Name *bound[PC_TF1_INPUT_BINDERS];
    int      nodes;
  } tree;
} PcTf1Original;

static int pc_tf1_word(const char *s, int record) {
  // Original record names are kept in full. Only proof citations and
  // function names use the fixed-width proof parser.
  return (record || strlen(s) < PC_NAME) && te_word(s, record) && !pc_curry_name(s);
}

static int pc_tf1_body(PcTf1Original *input, const I10Form *form, int n, int depth);
static int pc_tf1_term(PcTf1Original *input, const I10Term *term, int n, int depth,
                       int type, int pred);

#include "pc_tx1_erased.c"

// The parser separates the declaration type grammar from term syntax.
// Within formulas a leading type argument is parsed as a term. Recover
// its kind from the declared polymorphic arity before checking types.
static int pc_tf1_term(PcTf1Original *input, const I10Term *term, int n, int depth,
                       int type, int pred) {
  int limit = input->tx ? PC_TFF_FOF_INPUT_DEPTH : PC_TF1_INPUT_DEPTH;
  if (!term || depth >= limit || input->tree.nodes-- <= 0 ||
      term->nargs > PC_TFF_FOF_MAX_ARITY) {
    return 0;
  }
  if (input->tx) {
    return pc_tx1_term(input, term, n, depth, type);
  }
  if (term->fool != I10X_PLAIN) {
    return 0;
  }
  if (term->var) {
    // Match i10_scope_find and the strict FOF parser. A shadowed
    // occurrence must have the identity of the innermost binder.
    for (int i = n; i-- > 0;) {
      const I10Name *v = input->tree.bound[i];
      if (!strcmp(v->base, term->var->base)) {
        return v == term->var && !pred && type == t1_tvar(v);
      }
    }
    return 0;
  }
  if (!term->fun || term->fun->pred != pred) {
    return 0;
  }
  const char *name = term->fun->name->base;
  if (type && !term->nargs && (!strcmp(name, "$i") || !strcmp(name, "\003$i"))) {
    return 1;
  }
  int id = i10_sm_get(&input->decls, name);
  if (!id) {
    return 0;
  }
  const I10Decl *decl = ((const PcTffRecord *)pc_tff_inputs.v[id - 1])->decl;
  if (type != decl->is_sort || (type ? term->nargs != decl->tarity :
      term->nargs != decl->ntv + decl->nargs || pred != !strcmp(decl->res, "$o"))) {
    return 0;
  }
  for (int j = 0; j < term->nargs; j++) {
    if (!pc_tf1_term(input, term->args[j], n, depth + 1, type || j < decl->ntv, 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tf1_bind(PcTf1Original *input, I10Name *var, int n, int first, int depth) {
  if (!input->tx && input->tree.nodes-- <= 0) {
    return 0;
  }
  for (int j = 0; j < n; j++) {
    const I10Name *outer = input->tree.bound[j];
    if (!strcmp(outer->base, var->base) &&
        (input->tx || j >= first || t1_tvar(var) || t1_tvar(outer) || outer == var)) {
      return 0;
    }
  }
  if (!t1_tvar(var)) {
    if (var->ty) {
      if (!pc_tf1_term(input, var->ty, n, depth, 1, 0)) {
        return 0;
      }
    } else if (var->sort && strcmp(var->sort, "$i") &&
               !(input->tx && !strcmp(var->sort, "$o"))) {
      int id = i10_sm_get(&input->decls, var->sort);
      if (!id) {
        return 0;
      }
      const I10Decl *d = ((const PcTffRecord *)pc_tff_inputs.v[id - 1])->decl;
      if (!d->is_sort || d->tarity) {
        return 0;
      }
    }
  }
  input->tree.bound[n] = var;
  return 1;
}

static int pc_tf1_body(PcTf1Original *input, const I10Form *form, int n, int depth) {
  int limit = input->tx ? PC_TFF_FOF_INPUT_DEPTH : PC_TF1_INPUT_DEPTH;
  if (depth >= limit || input->tree.nodes-- <= 0) {
    return 0;
  }
  if (form->kind == I10F_LIT) {
    const I10Atom *a = form->lit->a;
    return pc_tf1_term(input, a->l, n, depth + 1, 0, !a->eq) &&
           (!a->eq || pc_tf1_term(input, a->r, n, depth + 1, 0, 0));
  }
  if (form->kind == I10F_ALL || form->kind == I10F_EX) {
    int first = n;
    int max_vars = input->tx ? PC_TFF_MAX_BINDERS : PC_TF1_INPUT_BINDERS;
    if (form->vs.n == 0 || form->vs.n > max_vars - n) {
      return 0;
    }
    for (int j = 0; j < form->vs.n; j++) {
      I10Name *var = form->vs.v[j];
      if ((form->kind == I10F_EX && t1_tvar(var)) ||
          !pc_tf1_bind(input, var, n, first, input->tx ? 0 : depth + 1)) {
        return 0;
      }
      n++;
    }
  }
  for (int i = 0; i < form->n; i++) {
    if (!pc_tf1_body(input, form->k[i], n, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tf1_decl(PcTf1Original *input, const I10Decl *decl) {
  if (decl->is_sort) {
    return decl->tarity <= PC_TFF_FOF_MAX_ARITY;
  }
  if (decl->ntv + decl->nargs > PC_TFF_FOF_MAX_ARITY) {
    return 0;
  }
  for (int j = 0; j < decl->ntv; j++) {
    if (!t1_tvar(decl->tv[j]) || !pc_tf1_bind(input, decl->tv[j], j, 0, 0)) {
      return 0;
    }
  }
  for (int j = 0; j < decl->nargs; j++) {
    if (!pc_tf1_term(input, decl->targs[j], decl->ntv, 0, 1, 0)) {
      return 0;
    }
  }
  return !strcmp(decl->res, "$o") || pc_tf1_term(input, decl->tres, decl->ntv, 0, 1, 0);
}

// tff_tf1.c:t1_put_axioms substitutes precisely the leading type
// parameters of f in its declared result type, even inside constructors.
static int pc_tf1_result_type(const T1Sym *fun, const I10Term *type, const Term *vars, Term actual) {
  if (type->var) {
    for (int j = 0; j < fun->ntv; j++) {
      if (type->var == fun->tv[j]) {
        return actual == vars[j];
      }
    }
    return 0;
  }
  if (term_tag(actual) != TAG_CTR || term_ext(actual) != pc_lookup(type->fun->name->base) ||
      term_ctr_n(actual) != (u32)type->nargs) {
    return 0;
  }
  for (int j = 0; j < type->nargs; j++) {
    if (!pc_tf1_result_type(fun, type->args[j], vars, term_ctr_at(actual, j))) {
      return 0;
    }
  }
  return 1;
}

// The caller has checked that right is f(V1,...,Vn), in binder order.
static int pc_tf1_tag(const PcStep *step, Term left, Term right, const Term *vars, int n) {
  const char *tag = g_t1_tag->name->base;
  if (strcmp(step->new_syms[0], tag) || term_ctr_n(left) != 2u ||
      term_ext(left) != pc_lookup(tag) || !kbo_eq(term_ctr_at(left, 1), right)) {
    return 0;
  }
  for (int i = 0; i < g_t1_funs.n; i++) {
    const T1Sym *fun = g_t1_funs.v[i];
    if (fun->ntv + fun->nargs == n && pc_lookup(fun->name) == term_ext(right)) {
      return fun->res && t1_tagged_type(fun->res) &&
             pc_tf1_result_type(fun, fun->res, vars, term_ctr_at(left, 0));
    }
  }
  return 0;
}

static int pc_tf1_prepare(void) {
  if (!pc_prob_full_tff || pc_tff_steps.n ||
      !pc_tff_inputs.n || pc_tff_inputs.n > PC_ERASED_ORIGINALS) {
    pc_thf_trace("PCDBG erased TF1 input profile refused: %d records\n", pc_tff_inputs.n);
    return 0;
  }
  I10Vec locals = g_i10_decls;
  if (locals.n > PC_ERASED_ORIGINALS) {
    return 0;
  }
  int files = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if ((step->erased_theory && (!locals.n ||
         strcmp(step->rule_name, "theory_tautology_sat_conflict"))) ||
        step->erased_theory_axiom || step->erased_normalization || step->erased_ifeq) {
      return 0;
    }
    files += step->exact_fof_file || step->erased_long_name;
  }
  if (!files) {
    return 0;
  }
  pc_tff_fof_reset_erasure();
  PcTf1Original input = {.tree.nodes = PC_ERASED_NODES};
  PcErasedRecords records = {0};
  int goals = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    int fresh = pc_erased_record(&records, i);
    if (r->source || !pc_tf1_word(r->name, 1) || fresh < 0) {
      pc_thf_trace("PCDBG erased TF1 record refused: %.160s\n", r->name);
      return 0;
    }
    if (!fresh) {
      continue;
    }
    i10_ss_add(&g_te_names, r->name);
    if (r->decl) {
      const char *name = r->decl->name;
      if (!pc_tf1_word(name, 0) || i10_sm_get(&input.decls, name)) {
        pc_thf_trace("PCDBG erased TF1 symbol refused: %.160s\n", name);
        return 0;
      }
      *i10_sm_slot(&input.decls, name) = i + 1;
      i10_ss_add(&g_te_names, name);
      i10_push(&g_i10_decls, r->decl);
    } else {
      int goal = r->role == PC_ROLE_CONJ;
      if (!r->formula || (goal ? ++goals > 1 : r->role != PC_ROLE_AXIOM && !r->hypothesis)) {
        return 0;
      }
      I10Input *in = i10_alloc(sizeof *in);
      const char *role = goal ? "conjecture" : r->hypothesis ? "hypothesis" : "axiom";
      *in = (I10Input){.tag = r->name, .role = role, .conj = goal, .f = r->formula};
      i10_push(&g_i10_inputs, in);
    }
  }
  if (locals.n && !pc_tx1_begin(&input, locals)) {
    pc_thf_trace("PCDBG erased TX1 local declarations refused\n");
    return 0;
  }
  for (int i = 0; i < g_i10_decls.n; i++) {
    if (!pc_tf1_decl(&input, g_i10_decls.v[i])) {
      pc_thf_trace("PCDBG erased TF1 declaration refused: %d\n", i);
      return 0;
    }
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    if (!pc_tf1_body(&input, in->f, 0, 0)) {
      pc_thf_trace("PCDBG erased TF1 syntax refused: %.160s remaining=%d\n", in->tag, input.tree.nodes);
      return 0;
    }
  }
  // t1_form checks all symbol instantiations and both sides of each
  // equality. Use the complete signature for fresh constructor names
  // and a single polarity analysis for every cited leaf.
  if (input.tx) {
    if (input.tx->seen.n != locals.n) {
      return 0;
    }
    for (int j = 0; j < locals.n; j++) {
      i10_push(&g_i10_decls, locals.v[j]);
    }
  }
  t1_begin_input();
  int declared = g_t1_syms.n;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    I10Input *in = g_i10_inputs.v[i];
    in->f = t1_form(in->f);
  }
  if (input.tx) {
    return declared == g_t1_syms.n && pc_tx1_finish();
  }
  if (g_t1_extended || g_t1_defs.n || g_t1_syms.n != input.decls.n - (g_t1_ctors.n - 1)) {
    return 0;
  }
  t1_name_types();
  t1_tag_inputs(g_i10_inputs);
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    t1_erase_binders(in->f);
    te_check_form(in->f);
  }
  g_i10_decls.n = 0;
  pc_thf_trace("PCDBG erased TF1 checked inputs=%d formulas=%d nodes=%d\n",
               pc_tff_inputs.n, g_i10_inputs.n, PC_ERASED_NODES - input.tree.nodes);
  return g_te_used.n == 1 && i10_ss_has(&g_te_used_set, "$i");
}
