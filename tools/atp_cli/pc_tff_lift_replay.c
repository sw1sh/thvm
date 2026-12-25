// A lifted proof may have a clausal refutation after a quantified goal.
// Check the typed signature before projecting any step. The erased checker
// must then reproduce *every* cited leaf from one sound input erasure.
typedef struct {
  const I10Decl *decl[PC_ERASED_NEWSYMS];
  int            count;
  int            introduced;
  I10StrMap      records;
  I10StrMap      guards;
  int            pending_guards;
  int            avatar;
  int            real;
} PcTffLift;

// Keep the exact arithmetic tree, including unevaluated ground subterms.
// Folding here would erase the distinction between a rewrite and its premise.
static I10Term *pc_tff_lift_term(I10Term *t) {
  if (t->var) {
    return t;
  }
  const char *name = t->fun->name->base;
  if (name[0] == '\x01') {
    TaNum num = ta_read_num(name + 1);
    return ta_num_term(&num);
  }
  I10Term **args = t->nargs ? i10_alloc((size_t)t->nargs * sizeof *args) : NULL;
  for (int i = 0; i < t->nargs; i++) {
    args[i] = pc_tff_lift_term(t->args[i]);
  }
  if (name[0] == '\x03') {
    int op = ta_op_ix(name + 1);
    int real = pc_tff_fof_real();
    if (op != TA_SUM && op != TA_LESS && !(real && (op == TA_PROD || op == TA_NEG))) {
      i10_fail(I10_RC_INPUT, "unsupported lifted arithmetic operation");
    }
    return ta_op_term(real ? TA_REAL : TA_INT, op, args, t->nargs);
  }
  return i10_app(t->fun, args, t->nargs);
}

static I10Form *pc_tff_lift_form(I10Form *f) {
  if (f->kind == I10F_LIT) {
    I10Atom *a = f->lit->a;
    if (!a->eq && f->lit->neg) {
      i10_fail(I10_RC_INPUT, "unsupported lifted negative atom");
    }
    I10Term *l = pc_tff_lift_term(a->l);
    I10Term *r = a->eq ? pc_tff_lift_term(a->r) : NULL;
    return i10_flit(i10_lit(f->lit->neg, i10_atom(a->eq, l, r)));
  }
  I10Form *out = i10_alloc(sizeof *out);
  *out = *f;
  if (f->n) {
    out->k = i10_alloc((size_t)f->n * sizeof *out->k);
    for (int i = 0; i < f->n; i++) {
      out->k[i] = pc_tff_lift_form(f->k[i]);
    }
  }
  return out;
}

static int pc_tff_lift_binders(const I10Form *f, PcTffLift *lift, const PcGt *info,
                                int *next, int negated_prefix, const I10Name *scope, int arity) {
  if (negated_prefix && (f->kind == I10F_EX || (f->kind == I10F_ALL && *next))) {
    return 0;
  }
  // A unary witness must depend on exactly one enclosing universal.
  if (!negated_prefix && f->kind == I10F_ALL) {
    if (!f->vs.n) {
      return 0;
    }
    arity += f->vs.n;
    scope = f->vs.v[0];
  }
  if (f->kind == (negated_prefix ? I10F_ALL : I10F_EX)) {
    for (int i = 0; i < f->vs.n; i++) {
      int j = (*next)++;
      if (j >= lift->count) {
        return 0;
      }
      const I10Name *var  = f->vs.v[i];
      const I10Decl *decl = lift->decl[j];
      const PcGt    *bind = info->kid[2 + j];
      if (!pc_tff_gt(bind, "bind", 2) || !pc_gt_thf_atom(bind->kid[0], var->base) ||
          !pc_tff_gt(bind->kid[1], decl->name, decl->nargs) || strcmp(var->sort, decl->res)) {
        return 0;
      }
      if (*bind->kid[0]->b == '\'' || *bind->kid[1]->b == '\'' || decl->nargs != arity) {
        return 0;
      }
      if (scope) {
        const PcGt *arg = bind->kid[1]->kid[0];
        if (*arg->b == '\'' || !pc_gt_thf_atom(arg, scope->base) ||
            strcmp(var->base, scope->base) == 0 || strcmp(scope->sort, decl->args[0])) {
          return 0;
        }
      }
    }
  }
  for (int i = 0; i < f->n; i++) {
    if (!pc_tff_lift_binders(f->k[i], lift, info, next, negated_prefix, scope, arity)) {
      return 0;
    }
  }
  return 1;
}

// The FOF checker reconstructs the Skolem substitution from the ordered
// symbol list. Validate the redundant typed bind annotations before removal.
static const char *pc_tff_lift_skolem(PcTffLift *lift, const PcGt *src) {
  const PcGt *info = src->kid[1], *parents = src->kid[2];
  if (!info->is_list || info->lossy || info->nkid < 3 ||
      !parents->is_list || parents->lossy || parents->nkid != 1 ||
      !pc_gt_thf_atom(parents->kid[0], NULL) || !pc_tff_gt(info->kid[0], "status", 1) ||
      !pc_gt_thf_atom(info->kid[0]->kid[0], "esa") ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2) ||
      !pc_gt_thf_atom(info->kid[1]->kid[0], "skolem")) {
    return NULL;
  }
  const PcGt *names = info->kid[1]->kid[1];
  if (!names->is_list || names->lossy || info->nkid != 2 + names->nkid ||
      names->nkid > lift->count - lift->introduced || (!lift->real && names->nkid != lift->count)) {
    return NULL;
  }
  // Declarations precede the proof. Separate formulas can introduce
  // their tuples in a different order. Consume each declaration once.
  PcTffLift tuple = {.real = lift->real, .count = names->nkid};
  int cursor = 0;
  for (int i = 0; i < tuple.count; i++) {
    while (cursor < lift->count &&
           (!lift->decl[cursor] || !pc_gt_thf_atom(names->kid[i], lift->decl[cursor]->name))) {
      cursor++;
    }
    if (cursor == lift->count) {
      return NULL;
    }
    tuple.decl[i] = lift->decl[cursor];
    lift->decl[cursor++] = NULL;
  }
  int parent = i10_sm_get(&lift->records, parents->kid[0]->functor);
  if (!parent) {
    return NULL;
  }
  const PcTffRecord *premise = pc_tff_steps.v[parent - 1];
  const I10Form *body = premise->formula;
  int direct = premise->role == PC_ROLE_NEGCONJ;
  if (direct) {
    // The writer can combine negation normalization and Skolemization.
    if (!body || body->kind != I10F_NOT || body->k[0]->kind != I10F_ALL) {
      return NULL;
    }
    body = body->k[0];
  }
  int next = 0;
  if (!body || !pc_tff_lift_binders(body, &tuple, info, &next, direct, NULL, 0) ||
      next != tuple.count) {
    return NULL;
  }
  lift->introduced += tuple.count;
  return i10_fmt("inference(skolemisation,[status(esa),new_symbols(skolem,%s)],%s)",
                 i10_strn(names->b, names->e - names->b),
                 i10_strn(parents->b, parents->e - parents->b));
}

static int pc_tff_lift_clause(const I10Form *f) {
  if (f->kind == I10F_OR) {
    for (int i = 0; i < f->n; i++) {
      if (!pc_tff_lift_clause(f->k[i])) {
        return 0;
      }
    }
    return 1;
  }
  return f->kind == I10F_LIT || (f->kind == I10F_NOT && f->k[0]->kind == I10F_LIT);
}

static int pc_tff_lift_clause_rule(const char *rule, int avatar) {
  if (!strcmp(rule, "cnf_transformation") || !strcmp(rule, "superposition") ||
      !strcmp(rule, "evaluation") || !strcmp(rule, "demodulation") ||
      !strcmp(rule, "equality_resolution") || !strcmp(rule, "resolution") ||
      !strcmp(rule, "theory_tautology_sat_conflict")) {
    return 1;
  }
  return avatar && (!strcmp(rule, "avatar_component_clause") ||
                    !strcmp(rule, "avatar_split_clause") ||
                    !strcmp(rule, "avatar_contradiction_clause") ||
                    !strcmp(rule, "avatar_sat_refutation"));
}

static int pc_tff_lift_step(PcTffLift *lift, const PcTffRecord *record) {
  static const char *const roles[] = {"axiom", "conjecture", "negated_conjecture", "plain"};
  const PcGt *src = record->source;
  if (!src || !record->formula) {
    return 0;
  }
  int fof = lift->real ? pc_tff_source_file(src) != NULL : pc_tff_file(src);
  const char *source = i10_strn(src->b, src->e - src->b);
  const char *role;
  if (record->definition) {
    if (!lift->avatar || strcmp(src->functor, "introduced") || !pc_gt_single_definition(src, 1)) {
      return 0;
    }
    const char *name = src->kid[1]->kid[0]->kid[1]->kid[0]->functor;
    int *state = i10_sm_slot(&lift->guards, name);
    if (*state != 1) {
      return 0;
    }
    *state = 2;
    lift->pending_guards--;
    role = "definition";
    fof = 1;
  } else {
    if (record->role < PC_ROLE_AXIOM || record->role > PC_ROLE_PLAIN) {
      return 0;
    }
    role = roles[record->role];
  }
  if (!fof) {
    if (!pc_tff_gt(src, "inference", 3) || !pc_gt_thf_atom(src->kid[0], NULL)) {
      return 0;
    }
    const char *rule = src->kid[0]->functor;
    if (!strcmp(rule, "skolemisation")) {
      if (src->kid[1]->nkid == 1) {
        if (!pc_gt_thf_inference(src, "skolem", 0)) {
          return 0;
        }
      } else {
        source = pc_tff_lift_skolem(lift, src);
        if (!source) {
          return 0;
        }
      }
      fof = 1;
    } else if (!strcmp(rule, "negated_conjecture") || !strcmp(rule, "nnf_transformation")) {
      fof = 1;
    } else if (!pc_tff_lift_clause_rule(rule, lift->avatar) &&
               !(lift->real && (!strcmp(rule, "theory_instantiation") ||
                                !strcmp(rule, "factoring") ||
                                !strcmp(rule, "arithmetic_tautology")))) {
      return 0;
    }
  }
  PcTffFofInput input = {.nodes = PC_TFF_FOF_MAX_NODES};
  I10Form *body = record->formula;
  if (!pc_tff_fof_form(&input, body, 0, 0)) {
    return 0;
  }
  te_check_form(body);
  if (lift->real ? !pc_tff_fof_real() : i10_ss_has(&g_te_used_set, "$real")) {
    return 0;
  }
  if (!fof) {
    if (body->kind == I10F_ALL) {
      body = body->k[0];
    }
    if (!pc_tff_lift_clause(body) && !(lift->avatar && i10_is_true(body))) {
      return 0;
    }
  }
  I10Form *projected = pc_tff_lift_form(body);
  TpBuf rendered = {0};
  TeWalk walk = {.out = &rendered};
  te_walk(&walk, projected);
  if (!rendered.s) {
    return 0;
  }
  const char *text = i10_fmt("%s(%s,%s,%s,%s)", fof ? "fof" : "cnf", record->name,
                             role, rendered.s, source);
  free(rendered.s);
  int index = pc_nstep;
  if (!pc_parse_record(text) || pc_nstep != index + 1 || !pc_steps[index].erased_record) {
    return 0;
  }
  return 1;
}

#include "pc_txf_quantified.c"

static int pc_tff_lift_replay(void) {
  if (pc_tff_steps.n < 2 || pc_tff_steps.n > PC_THF_HELPER_STEPS || pc_nstep) {
    return 0;
  }
  const PcTffRecord *last = pc_tff_steps.v[pc_tff_steps.n - 1];
  if (!pc_tff_gt(last->source, "inference", 3) || !last->formula || !i10_is_false(last->formula)) {
    return 0;
  }
  const PcGt *rule = last->source->kid[0];
  int avatar = pc_gt_thf_atom(rule, "avatar_sat_refutation");
  if (!avatar && !pc_gt_thf_atom(rule, "resolution") && !pc_gt_thf_atom(rule, "equality_resolution")) {
    return 0;
  }
  if (setjmp(g_i10_jb) != 0) {
    pc_thf_trace("PCDBG lifted TFF refused: %s\n", g_i10_msg);
    return 0;
  }
  const I10Decl *first = ((PcTffRecord *)pc_tff_steps.v[0])->decl;
  int real = !first || (first->res && !strcmp(first->res, "$real"));
  int selectors = avatar && pc_txf_quantified_profile();
  PcTxfCaseFile files[2];
  if (selectors ? !pc_txf_quantified_prepare(files) :
      (!pc_tff_typecheck_fof(real) || (real && !pc_tff_fof_real()))) {
    return 0;
  }
  int original_count = g_te_syms.n;
  PcTffLift lift = {.avatar = avatar, .real = pc_tff_fof_real()};
  u64 before_gc = gc_count();
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *record = pc_tff_steps.v[i];
    if (!pc_tff_fof_name(record->name, 1) || i10_sm_get(&lift.records, record->name)) {
      return 0;
    }
    const I10Decl *d = record->decl;
    if (d) {
      if (selectors && (d->nargs || !d->res || strcmp(d->res, "$o"))) {
        return 0;
      }
      if (pc_nstep || record->source || d->is_sort || d->ntv || d->tarity ||
          !d->res || !pc_tff_fof_name(d->name, 0) || i10_ss_has(&g_te_names, d->name)) {
        return 0;
      }
      if (d->nargs && (d->nargs != 1 ||
          !(lift.real ? !strcmp(d->args[0], "$real") : i10_ss_has(&g_te_sorts, d->args[0])))) {
        return 0;
      }
      if (avatar && !d->nargs && strcmp(d->res, "$o") == 0) {
        *i10_sm_slot(&lift.guards, d->name) = 1;
        lift.pending_guards++;
      } else {
        int valid = lift.real ? !strcmp(d->res, "$real") : i10_ss_has(&g_te_sorts, d->res);
        if (!valid || lift.count == PC_ERASED_NEWSYMS) {
          return 0;
        }
        lift.decl[lift.count++] = d;
      }
      TeSym *s = i10_alloc(sizeof *s);
      *s = (TeSym){.name = d->name, .res = d->res, .nargs = d->nargs, .args = d->args};
      te_sym_put(s);
    } else if ((selectors && !pc_txf_quantified_proof(record->formula, 0)) ||
               !pc_tff_lift_step(&lift, record)) {
      pc_thf_trace("PCDBG lifted TFF refused record: %s\n", record->name);
      return 0;
    }
    *i10_sm_slot(&lift.records, record->name) = i + 1;
  }
  if (lift.count != lift.introduced || lift.pending_guards || before_gc != gc_count()) {
    return 0;
  }
  if (selectors) {
    return pc_txf_quantified_finish(files, original_count, before_gc);
  }
  if (!pc_tff_fof_replay()) {
    return 0;
  }
  pc_thf_trace("PCDBG lifted TFF verified: %d formulas, %d witness%s\n",
               pc_nstep, lift.count, lift.count == 1 ? "" : "es");
  return 1;
}
