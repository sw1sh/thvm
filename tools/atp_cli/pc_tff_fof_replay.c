#include "pc_tf1_erased.c"

// The erased certificate has one signature over the untyped domain.
// Keep its original symbols, generated sort tags and witnesses disjoint.
static int pc_erased_symbol(const char *name, u32 arity, int predicate) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  u32 label = pc_lookup(name);
  if (label == PC_NOT_FOUND) {
    return 1;
  }
  if (scope->count == (int)(sizeof scope->symbols / sizeof scope->symbols[0]) ||
      pc_thf_avatar_symbol(label) != NULL) {
    return 0;
  }
  scope->symbols[scope->count++] = (PcThfAvatarSymbol){label, arity, predicate};
  return 1;
}

static const char *const pc_erased_numerals[] = {
  "int_m3", "int_m2", "int_m1", "int_0", "int_1", "int_2", "int_3", "int_4", "int_5", "int_6",
  "int_7", "int_8", "int_9", "int_10", "int_11", "int_12", "int_13", "int_14", "int_15", "int_16"
};

// Use the checked arithmetic signature, including zero for normalized
// inequalities and exact reciprocals. Never decode a proof spelling.
static I10StrMap pc_erased_reals;

static int pc_erased_real_signature(void) {
  pc_erased_reals = (I10StrMap){0};
  for (int i = 0; i < g_ta_present[TA_REAL].n; i++) {
    const TaNum *num = g_ta_present[TA_REAL].v[i];
    for (int inverse = 0; inverse <= (num->n > 0); inverse++) {
      TaNum value = inverse ? (TaNum){TA_REAL, num->d, num->n} : *num;
      const char *internal = ta_num_name(&value);
      const char *name = te_fofname(internal);
      if (i10_sm_get(&pc_erased_reals, name)) {
        continue;
      }
      if (!pc_erased_symbol(name, 0u, 0)) {
        return 0;
      }
      *i10_sm_slot(&pc_erased_reals, name) = i10_sm_get(&g_ta_numix, internal);
    }
  }
  return g_te_tagfn.n == 0;
}

static int pc_erased_real_normalization(void) {
  if (pc_tff_fof_real()) {
    for (int i = 0; i < pc_nstep; i++) {
      if (pc_steps[i].erased_theory && !strcmp(pc_steps[i].rule_name, "inequality_normalization")) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_erased_signature(void) {
  if (pc_erased_real_normalization()) {
    // Register the three symbols a comparison may introduce using
    // the same typed signature builder as the authenticated leaves.
    I10Term *zero = ta_num_term(&(TaNum){TA_REAL, 0, 1});
    I10Term *neg  = ta_op_term(TA_REAL, TA_NEG, &zero, 1);
    ta_scan_term(ta_op_term(TA_REAL, TA_SUM, (I10Term *[]){zero, neg}, 2));
  }
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *sym = g_te_syms.v[i];
    const char *name = sym->name;
    if (pc_tff_mixed_real() && (name[0] == '\x01' || name[0] == '\x02')) {
      name = te_fofname(name);
    } else if (pc_tff_fof_real() && name[0] == '\x01') {
      continue;
    }
    if (pc_tff_fof_real() && name[0] == '\x02') {
      name = te_fofname(name);
    }
    if (!pc_erased_symbol(name, sym->nargs, strcmp(sym->res, "$o") == 0)) {
      return 0;
    }
  }
  if (pc_tf1_original) {
    // A type can appear only in the result of a fixed-point axiom.
    for (int i = 0; i < g_t1_ctors.n; i++) {
      const T1Ctor *ctor = g_t1_ctors.v[i];
      const char *name = ctor->fun->name->base;
      if (!te_sym_find(name) && !pc_erased_symbol(name, ctor->arity, 0)) {
        return 0;
      }
    }
    return 1;
  }
  if (pc_tff_fof_real()) {
    return pc_erased_real_signature();
  }
  for (int i = 0; i < g_te_tagfn.n; i++) {
    if (!pc_erased_symbol(g_te_tagfn.v[i], 1u, 0)) {
      return 0;
    }
  }
  if (pc_tff_mixed_real()) {
    return 1;
  }
  for (size_t i = 0; i < sizeof pc_erased_numerals / sizeof pc_erased_numerals[0]; i++) {
    if (!pc_erased_symbol(pc_erased_numerals[i], 0u, 0)) {
      return 0;
    }
  }
  return pc_erased_symbol("int_sum", 2u, 0) && pc_erased_symbol("int_neg", 1u, 0) &&
         pc_erased_symbol("int_product", 2u, 0) && pc_erased_symbol("int_less", 2u, 1);
}

static int pc_erased_ground_equation(Term formula);

// Only use universal arithmetic laws over the corresponding untagged domain.
static int pc_erased_theory_axiom(const PcStep *step) {
  static const char *const laws[] = {
    "! [X,Y] : int_sum(X,Y) = int_sum(Y,X)",
    "! [X,Y,Z] : int_sum(int_sum(X,Y),Z) = int_sum(X,int_sum(Y,Z))",
    "! [X] : int_sum(X,int_neg(X)) = int_0",
    "! [X] : int_sum(X,int_0) = X",
    "! [X,Y] : (int_less(X,Y) | int_less(Y,X) | X = Y)",
    "! [X,Y] : ~ (int_less(X,Y) & int_less(Y,X))",
    "! [X] : int_neg(int_neg(X)) = X",
    "! [X,Y] : int_neg(int_sum(X,Y)) = int_sum(int_neg(X),int_neg(Y))"
  };
  if (step->role != PC_ROLE_AXIOM || step->open_fof) {
    return 0;
  }
  if (pc_tff_fof_real()) {
    PcParse parse;
    Term expected = pc_parse_read("! [X] : ~ real_less(X,X)", &parse);
    return expected && pc_alpha_eq(expected, step->formula);
  }
  if (!i10_ss_has(&g_te_used_set, "$int") || te_tag_of("$int") != NULL) {
    return 0;
  }
  if (pc_erased_ground_equation(step->formula)) {
    return 1;
  }
  for (size_t i = 0; i < sizeof laws / sizeof laws[0]; i++) {
    PcParse parse;
    Term expected = pc_parse_read(laws[i], &parse);
    if (expected && pc_alpha_eq(expected, step->formula)) {
      return 1;
    }
  }
  return 0;
}

// Whether step is the original in, erased.
static int pc_erased_original(const PcStep *step, I10Input *in, int normalized, int iff,
                              const I10StrMap *uses) {
  if (step->erased_normalization != normalized || ta_const(in->f)) {
    return 0;
  }
  TpBuf rendered = {0};
  TeWalk walk = {.neg = in->conj, .out = &rendered};
  te_walk(&walk, te_iff_form(in, iff, uses));
  PcParse parse;
  Term expected = rendered.s == NULL ? 0 : pc_parse_read(rendered.s, &parse);
  free(rendered.s);
  return expected != 0 && pc_alpha_eq(expected, step->formula);
}

static int pc_erased_source(const PcStep *step, int iff, const I10StrMap *uses) {
  if (step->open_fof || step->thf_info != NULL ||
      strcmp(step->src_file, pc_prob_directive) != 0) {
    return 0;
  }
  for (int i = 0; i < g_i10_inputs.n; i++) {
    I10Input *in = g_i10_inputs.v[i];
    const char *name = step->erased_long_name ? step->erased_long_name : step->src_name;
    if (strcmp(in->tag, name) != 0) {
      continue;
    }
    int hypothesis = !strcmp(in->role, "hypothesis");
    int role = in->conj ? PC_ROLE_CONJ : hypothesis ? PC_ROLE_OTHER :
               !strcmp(in->role, "negated_conjecture") ? PC_ROLE_NEGCONJ : PC_ROLE_AXIOM;
    return hypothesis == step->erased_hypothesis && step->role == role &&
           (pc_erased_original(step, in, pc_tff_fof_normalized[i], iff, uses) ||
            (pc_tff_fof_earlier[i].f != NULL &&
             pc_erased_original(step, &pc_tff_fof_earlier[i], pc_tff_fof_earlier_normalized[i],
                                iff, uses)));
  }
  return 0;
}

// A fixed-point equation requires the actual result sort and one
// distinct universally bound variable per argument.
static int pc_erased_tag(const PcStep *step) {
  if (!step->exact_fof_definition || step->role != PC_ROLE_AXIOM || step->open_fof ||
      step->n_new_syms != 1 || step->new_syms[0] == NULL) {
    return 0;
  }
  Term vars[PC_TFF_FOF_MAX_ARITY];
  int n = 0;
  Term eq = step->formula;
  while (term_tag(eq) == TAG_CTR && term_ext(eq) == PC_LAB_ALL) {
    if (n == PC_TFF_FOF_MAX_ARITY) {
      return 0;
    }
    vars[n++] = term_ctr_at(eq, 0);
    eq = term_ctr_at(eq, 1);
  }
  Term left, right;
  if (!pc_plain_eq(eq, &left, &right) || term_tag(left) != TAG_CTR ||
      term_tag(right) != TAG_CTR || term_ctr_n(right) != (u32)n) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    if (term_ctr_at(right, i) != vars[i]) {
      return 0;
    }
  }
  if (pc_tf1_original) {
    return pc_tf1_tag(step, left, right, vars, n);
  }
  if (term_ctr_n(left) != 1u || !kbo_eq(term_ctr_at(left, 0), right)) {
    return 0;
  }
  for (int i = 0; i < g_te_funs.n; i++) {
    const TeSym *fun = g_te_funs.v[i];
    if (fun->nargs == n && pc_lookup(fun->name) == term_ext(right)) {
      const char *tag = te_tag_of(fun->res);
      return tag != NULL && strcmp(tag, step->new_syms[0]) == 0 &&
             pc_lookup(tag) == term_ext(left);
    }
  }
  return 0;
}

static void pc_erased_int_witnesses(Term t, const u32 *labels, int n, int depth) {
  if (depth >= PC_TFF_FOF_MAX_DEPTH || term_tag(t) != TAG_CTR) {
    return;
  }
  int comparison = term_ext(t) == pc_lookup("int_less");
  if ((comparison || term_ext(t) == PC_LAB_EQ) && term_ctr_n(t) == 2u) {
    for (u32 j = 0u; j < 2u; j++) {
      Term arg = term_ctr_at(t, j);
      if (!comparison) {
        Term sum = term_ctr_at(t, 1u - j);
        if (term_tag(arg) != TAG_CTR || term_ctr_n(arg) || term_tag(sum) != TAG_CTR ||
            term_ext(sum) != pc_lookup("int_sum") || term_ctr_n(sum) != 2u || pc_max_var(sum)) {
          continue;
        }
        Term one = term_ctr_at(sum, 1u);
        if (term_tag(one) != TAG_CTR || term_ext(one) != pc_lookup("int_1") || term_ctr_n(one)) {
          continue;
        }
        // In the authenticated typed formula, t = m + 1 fixes the
        // sort of both witnesses, even if m never occurs in a bound.
        Term base = term_ctr_at(sum, 0u);
        if (term_tag(base) == TAG_CTR && !term_ctr_n(base)) {
          for (int i = 0; i < n; i++) {
            if (term_ext(base) == labels[i]) {
              cnf_smt_int_add(&pc_thf_avatar_scope.erased_ints, labels[i], 0u);
            }
          }
        }
      }
      // An original comparison also fixes the sort of a ground
      // application such as length(A), but not that of its arguments.
      PcThfAvatarScope *scope = &pc_thf_avatar_scope;
      if (term_tag(arg) == TAG_CTR && term_ctr_n(arg) &&
          scope->n_int_operands < PC_MAX_NEWSYMS && !pc_max_var(arg)) {
        scope->int_operands[scope->n_int_operands++] = arg;
      }
      if (term_tag(arg) == TAG_CTR) {
        for (int i = 0; i < n; i++) {
          if (term_ext(arg) == labels[i]) {
            cnf_smt_int_add(&pc_thf_avatar_scope.erased_ints, labels[i], term_ctr_n(arg));
          }
        }
      }
    }
    return;
  }
  for (u32 j = 0u; j < term_ctr_n(t); j++) {
    pc_erased_int_witnesses(term_ctr_at(t, j), labels, n, depth + 1);
  }
}

// A closed definition may depend only on the current signature. Check
// the body before extending it, so neither recursion nor a later witness
// can supply a missing symbol.
static int pc_erased_predicate(const PcStep *step) {
  PcFoldDef def;
  if (step->open_fof || step->n_new_syms != 1 || !step->new_syms[0] ||
      !pc_fold_def(step->formula, &def)) {
    return 0;
  }
  const char *name = step->new_syms[0];
  if (!pc_tff_fof_name(name, 0) || pc_curry_name(name) ||
      i10_ss_has(&g_te_names, name) || pc_lookup(name) != def.L) {
    return 0;
  }
  Term matrix = step->formula;
  for (u32 i = 0u; i < def.n; i++) {
    if (term_tag(matrix) != TAG_CTR || term_ext(matrix) != PC_LAB_ALL ||
        !kbo_eq(term_ctr_at(matrix, 0), term_ctr_at(def.atom, i))) {
      return 0;
    }
    matrix = term_ctr_at(matrix, 1);
  }
  PcThfSplitNames empty = {0};
  int budget = PC_THF_HELPER_NODES;
  return term_ext(matrix) == PC_LAB_IFF &&
         pc_thf_signature_tree(&empty, def.body, 1, 0, &budget) &&
         pc_erased_symbol(name, def.n, 1);
}

static int pc_erased_fof_fold(const PcStep *step) {
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  if (!step->exact_thf_inference || step->role != PC_ROLE_PLAIN || step->par_compound ||
      step->n_parents < 1 || step->n_parents > 32 || step->n_new_syms ||
      step->st_mask != (1u << PC_ST_THM)) {
    return 0;
  }
  int p = step->par[0];
  const PcStep *source = &pc_steps[p];
  if (!scope->authenticated[p]) {
    return 0;
  }
  if (strcmp(step->rule_name, "definition_half") == 0) {
    return step->n_parents == 1 && source->erased_predicate &&
           pc_definition_half(source->formula, step->formula);
  }
  if (strcmp(step->rule_name, "ennf_transformation") == 0) {
    return step->n_parents == 1 && scope->originals[p] && source->role == PC_ROLE_AXIOM &&
           pc_ennf_step_matches(source->formula, step->formula);
  }
  if (strcmp(step->rule_name, "definition_folding") != 0 ||
      strcmp(source->rule_name, "ennf_transformation") != 0 || !source->erased_fof_fold) {
    return 0;
  }
  Term defs[31];
  for (int j = 1; j < step->n_parents; j++) {
    int index = step->par[j];
    const PcStep *def = &pc_steps[index];
    if (!scope->authenticated[index] || !def->erased_predicate ||
        !pc_has_label(step->formula, pc_lookup(def->new_syms[0]))) {
      return 0;
    }
    defs[j - 1] = def->formula;
  }
  return pc_fold_matches(source->formula, defs, (u32)step->n_parents - 1u, step->formula);
}

static int pc_erased_witness(const PcStep *step) {
  if (!step->erased_skolems || strcmp(step->rule_name, "skolemisation") != 0 ||
      step->st_mask != (1u << PC_ST_ESA) || step->n_parents != 1 || step->n_new_syms == 0 ||
      step->role != PC_ROLE_PLAIN) {
    return 0;
  }
  const PcStep *premise = &pc_steps[step->par[0]];
  int direct = pc_tff_steps.n && premise->role == PC_ROLE_NEGCONJ;
  if (!direct && (!premise->exact_thf_inference || !premise->erased_record ||
                  premise->role != PC_ROLE_PLAIN || premise->st_mask != (1u << PC_ST_THM) ||
                  premise->n_new_syms || strcmp(premise->rule_name, "nnf_transformation") ||
                  premise->n_parents != 1)) {
    return 0;
  }
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  int root = direct ? step->par[0] : premise->par[0];
  const PcStep *source = &pc_steps[root];
  if (scope->originals[root]) {
    if (source->role != PC_ROLE_AXIOM) {
      return 0;
    }
  } else if (source->erased_fof_fold) {
    if (!scope->authenticated[root]) {
      return 0;
    }
  } else if (strcmp(source->rule_name, "unused_predicate_definition_removal") == 0) {
    if (!source->exact_thf_inference || !source->erased_record || source->role != PC_ROLE_PLAIN ||
        source->st_mask != (1u << PC_ST_THM) || source->n_new_syms || source->n_parents != 1 ||
        !scope->originals[source->par[0]] || pc_steps[source->par[0]].role != PC_ROLE_AXIOM ||
        !pc_definition_half(pc_steps[source->par[0]].formula, source->formula)) {
      return 0;
    }
  } else {
    if (!source->exact_thf_inference || !source->erased_record || source->role != PC_ROLE_NEGCONJ ||
        source->st_mask != (1u << PC_ST_CTH) || source->n_new_syms ||
        strcmp(source->rule_name, "negated_conjecture") != 0 || source->n_parents != 1 ||
        !scope->originals[source->par[0]] || pc_steps[source->par[0]].role != PC_ROLE_CONJ) {
      return 0;
    }
  }

  u32 labels[PC_ERASED_NEWSYMS], arities[PC_ERASED_NEWSYMS];
  for (int i = 0; i < step->n_new_syms; i++) {
    const char *name = step->new_syms[i];
    if (name == NULL || !pc_tff_fof_name(name, 0) || pc_curry_name(name) ||
        i10_ss_has(&g_te_names, name)) {
      return 0;
    }
    labels[i] = pc_lookup(name);
    u32 vars[PC_MAX_RVARS];
    int have = 0;
    if (labels[i] == PC_NOT_FOUND || pc_thf_avatar_symbol(labels[i]) != NULL ||
        (pc_label_modes(step->formula, labels[i]) & 1) ||
        pc_sk_args(step->formula, labels[i], vars, &arities[i], &have) < 0 || !have) {
      return 0;
    }
  }
  if (!pc_skolem_step_matches(premise->formula, step->formula, labels, step->n_new_syms)) {
    return 0;
  }
  for (int i = 0; i < step->n_new_syms; i++) {
    if (!pc_erased_symbol(step->new_syms[i], arities[i], 0)) {
      return 0;
    }
  }
  if (!pc_tff_fof_real()) {
    pc_erased_int_witnesses(step->formula, labels, step->n_new_syms, 0);
  }
  return 1;
}

// Abstract each distinct ground application to its own integer constant.
// A tautology over independent constants remains true after substitution.
typedef struct {
  Term terms[PC_TFF_MAX_LITS];
  int n;
} PcErasedTerms;

static int pc_erased_numeral(Term t, int *value) {
  if (term_tag(t) != TAG_CTR || term_ctr_n(t)) {
    return 0;
  }
  if (pc_tff_mixed_real()) {
    return 1;
  }
  for (size_t i = 0; i < sizeof pc_erased_numerals / sizeof pc_erased_numerals[0]; i++) {
    if (term_ext(t) == pc_lookup(pc_erased_numerals[i])) {
      *value = (int)i - 3;
      return 1;
    }
  }
  return 0;
}

static I10Term *pc_erased_number(PcErasedTerms *terms, Term t) {
  if (term_tag(t) != TAG_CTR) {
    return NULL;
  }
  u32 label = term_ext(t);
  const char *op = label == pc_lookup("int_sum") ? "\x03$sum" :
                   label == pc_lookup("int_neg") ? "\x03$uminus" :
                   label == pc_lookup("int_product") ? "\x03$product" : NULL;
  if (op) {
    int n = label == pc_lookup("int_neg") ? 1 : 2;
    if (term_ctr_n(t) != (u32)n) {
      return NULL;
    }
    I10Term **args = i10_alloc(n * sizeof *args);
    for (int i = 0; i < n; i++) {
      args[i] = pc_erased_number(terms, term_ctr_at(t, i));
      if (args[i] == NULL) {
        return NULL;
      }
    }
    return i10_app(i10_symbol(op, n, 0), args, n);
  }
  int value;
  if (pc_erased_numeral(t, &value)) {
    return i10_app(i10_symbol(i10_fmt("\x01%d", value), 0, 0), NULL, 0);
  }
  int j = 0;
  while (j < terms->n && !kbo_eq(terms->terms[j], t)) {
    j++;
  }
  if (j == PC_TFF_MAX_LITS) {
    return NULL;
  }
  if (j == terms->n) {
    terms->terms[terms->n++] = t;
  }
  return i10_app(i10_symbol(i10_fmt("pc_value_%d", j), 0, 0), NULL, 0);
}

// A positive weighted sum of the complemented bounds must be strictly
// positive. Refute it by polynomial identity, using every bound and at
// most one equality in either orientation. Weights are all one, or all
// two except one bound of weight one.
static int pc_erased_order_sum(const PcTffClause *clause) {
  enum { MAX_ROWS = 7 };
  if (clause->n < 2 || clause->n > MAX_ROWS) {
    return 0;
  }
  I10Vec atoms = {0};
  const TnPoly *bounds[MAX_ROWS], *eq = NULL;
  int n = 0, strict = 0;
  g_tn_fail = 0;
  TnPoly *total = tn_const(TA_INT, tn_num(TA_INT, 0));
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    const TnPoly *row = pc_tff_difference_row(lit, &atoms);
    if (g_tn_fail || row == NULL || row->n == 0 || row->n > 3) {
      return 0;
    }
    if (lit.atom->eq) {
      if (!lit.neg || eq != NULL) {
        return 0;
      }
      eq = row;
    } else {
      strict |= lit.neg;
      bounds[n++] = row;
      total = pc_tff_product_add(total, row);
      if (total == NULL) {
        return 0;
      }
    }
  }
  if (!strict) {
    return 0;
  }
  for (int sign = 1; sign >= (eq ? -1 : 1); sign -= 2) {
    TnPoly *sum = eq ? pc_tff_product_add(total, tn_scale(eq, tn_num(TA_INT, sign))) : total;
    if (sum == NULL || g_tn_fail) {
      return 0;
    }
    if (sum->n == 0) {
      return 1;
    }
    TnPoly *twice = tn_scale(sum, tn_num(TA_INT, 2));
    for (int j = 0; j < n; j++) {
      if (pc_tff_equal_polynomials(twice, bounds[j])) {
        return 1;
      }
    }
  }
  return 0;
}

// A midpoint can occur on one side with coefficient two and on the
// other through several bounds. Try weights 1 and 2 on every row,
// reversing only the single equation. Column zero is the constant.
static int pc_erased_linear_cut(const PcTffClause *clause) {
  enum { ROWS = 6, COLS = 8 };
  if (clause->n < 3 || clause->n > ROWS) {
    return 0;
  }
  I10Vec atoms = {0};
  ta_i128 rows[ROWS][COLS] = {0};
  int eq = -1;
  g_tn_fail = 0;
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    if (lit.atom->eq) {
      if (!lit.neg || eq >= 0) {
        return 0;
      }
      eq = i;
    }
    const TnPoly *p = pc_tff_gap_row(lit, &atoms);
    if (!p || g_tn_fail || !p->n || p->n > 4 || atoms.n >= COLS) {
      return 0;
    }
    for (int j = 0; j < p->n; j++) {
      const TnMono *m = p->m[j];
      if (m->n > 1 || m->c.d != 1) {
        return 0;
      }
      int col = 0;
      if (m->n) {
        while (col < atoms.n && !i10_eq_term(m->atoms[0], atoms.v[col])) {
          col++;
        }
        if (col == atoms.n) {
          return 0;
        }
        col++;
      }
      rows[i][col] = m->c.n;
    }
  }
  int combinations = 1 << (clause->n + (eq >= 0));
  for (int mask = 0; mask < combinations; mask++) {
    ta_i128 sum[COLS] = {0};
    for (int i = 0; i < clause->n; i++) {
      int weight = 1 + ((mask >> i) & 1);
      if (i == eq && (mask >> clause->n)) {
        weight = -weight;
      }
      for (int j = 0; j <= atoms.n; j++) {
        ta_i128 v;
        if (__builtin_mul_overflow(rows[i][j], weight, &v) ||
            __builtin_add_overflow(sum[j], v, &sum[j])) {
          return 0;
        }
      }
    }
    int contradiction = sum[0] < 0;
    for (int j = 1; j <= atoms.n; j++) {
      contradiction &= sum[j] == 0;
    }
    if (contradiction) {
      return 1;
    }
  }
  return 0;
}

// Complement each literal over the integers. Every bound contributes a
// nonnegative row, including the unit gap for a strict bound. A negative
// constant after adding signed zero rows contradicts the conjunction.
// On linear rows also try doubling one bound to cancel a coefficient of 2.
static int pc_erased_integer_cut(const PcTffClause *clause) {
  if (clause->n < 2 || clause->n > 4) {
    return 0;
  }
  I10Vec atoms = {0};
  const TnPoly *eq[2], *bound[4];
  int ne = 0, nb = 0, linear = 1;
  g_tn_fail = 0;
  TnPoly *bounds = tn_const(TA_INT, tn_num(TA_INT, 0));
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    const TnPoly *row = pc_tff_gap_row(lit, &atoms);
    if (g_tn_fail || row == NULL || row->n == 0 || row->n > 3) {
      return 0;
    }
    for (int j = 0; j < row->n; j++) {
      linear &= row->m[j]->n <= 1 && row->m[j]->c.d == 1;
    }
    if (lit.atom->eq) {
      if (!lit.neg || ne == 2) {
        return 0;
      }
      eq[ne++] = row;
    } else {
      bound[nb++] = row;
      bounds = pc_tff_product_add(bounds, row);
      if (bounds == NULL) {
        return 0;
      }
    }
  }
  if (!nb || (!ne && !linear)) {
    return 0;
  }
  for (int mask = 0; mask < (1 << ne); mask++) {
    TnPoly *sum = bounds;
    for (int i = 0; i < ne; i++) {
      int sign = (mask & (1 << i)) ? -1 : 1;
      sum = pc_tff_product_add(sum, tn_scale(eq[i], tn_num(TA_INT, sign)));
      if (sum == NULL) {
        return 0;
      }
    }
    int extra = linear && ne <= 1 ? nb : 0;
    for (int j = 0; j <= extra; j++) {
      const TnPoly *p = j ? pc_tff_product_add(sum, bound[j - 1]) : sum;
      if (p == NULL) {
        return 0;
      }
      if (p->n == 1 && p->m[0]->n == 0 && p->m[0]->c.d == 1 && p->m[0]->c.n < 0) {
        return 1;
      }
    }
  }
  return 0;
}

typedef struct {
  I10Vec   atoms;
  I10Atom *eq[5];
  int      n, orientation, used, work;
} PcErasedProduct;

// Orient ground equalities as definitions of individual atoms. Expand both
// sides without cancellation, retaining exact coefficients and multiplicities.
static TnPoly *pc_erased_product_expand(PcErasedProduct *p, I10Term *term, int path) {
  if (--p->work < 0 || term->var != NULL || g_tn_fail) {
    return NULL;
  }
  if (term->nargs != 0) {
    if (term->nargs != 2 || pc_tff_ring_op(term) != TA_PROD) {
      return NULL;
    }
    TnPoly *a = pc_erased_product_expand(p, term->args[0], path);
    TnPoly *b = pc_erased_product_expand(p, term->args[1], path);
    return a && b && !g_tn_fail ? tn_mul(a, b) : NULL;
  }
  TaNum num;
  if (!pc_tff_integer(term, &num)) {
    for (int i = 0; i < p->n; i++) {
      int bit = 1 << i;
      I10Atom *eq = p->eq[i];
      I10Term *key = (p->orientation & bit) ? eq->r : eq->l;
      if (!i10_eq_term(term, key)) {
        continue;
      }
      if (path & bit) {
        return NULL;
      }
      p->used |= bit;
      return pc_erased_product_expand(p, (p->orientation & bit) ? eq->l : eq->r, path | bit);
    }
  }
  return pc_tff_polynomial_with_atoms(term, PC_TFF_POLY_GROUND, &p->atoms);
}

static int pc_erased_product_equation(const PcTffClause *clause) {
  if (clause->n < 2 || clause->n > 6) {
    return 0;
  }
  PcErasedProduct p = {0};
  I10Atom *goal = NULL;
  int product = 0;
  for (int i = 0; i < clause->n; i++) {
    PcTffLit lit = clause->lits[i];
    if (!lit.atom->eq) {
      return 0;
    }
    product |= pc_tff_ring_op(lit.atom->l) == TA_PROD || pc_tff_ring_op(lit.atom->r) == TA_PROD;
    if (lit.neg && p.n < 5) {
      p.eq[p.n++] = lit.atom;
    } else if (!lit.neg && goal == NULL) {
      goal = lit.atom;
    } else {
      return 0;
    }
  }
  if (!product || !goal) {
    return 0;
  }
  int all = (1 << p.n) - 1;
  g_tn_fail = 0;
  for (p.orientation = 0; p.orientation <= all; p.orientation++) {
    p.used = 0;
    p.work = 64;
    TnPoly *left  = pc_erased_product_expand(&p, goal->l, 0);
    TnPoly *right = pc_erased_product_expand(&p, goal->r, 0);
    if (g_tn_fail) {
      return 0;
    }
    if (p.used == all && pc_tff_equal_polynomials(left, right)) {
      return 1;
    }
  }
  return 0;
}

static int pc_erased_int_constant(Term t) {
  return term_tag(t) == TAG_CTR && !term_ctr_n(t) &&
         (tff_arith_int_constant(term_ext(t)) ||
          cnf_smt_int_has(&pc_thf_avatar_scope.erased_ints, term_ext(t), 0u));
}

static int pc_erased_int_body(Term t, int depth) {
  if (depth > 4 || term_tag(t) != TAG_CTR) {
    return 0;
  }
  int value;
  if (!term_ctr_n(t)) {
    return pc_erased_int_constant(t) || pc_erased_numeral(t, &value);
  }
  const PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  for (int i = 0; i < scope->n_int_operands; i++) {
    if (term_eq_struct(t, scope->int_operands[i])) {
      return 1;
    }
  }
  if (!depth && term_ctr_n(t) == 1u && tff_arith_int_unary(term_ext(t))) {
    return pc_erased_int_body(term_ctr_at(t, 0), depth + 1);
  }
  return term_ctr_n(t) == 2u &&
         (term_ext(t) == pc_lookup("int_sum") || term_ext(t) == pc_lookup("int_product")) &&
         pc_erased_int_body(term_ctr_at(t, 0), depth + 1) &&
         pc_erased_int_body(term_ctr_at(t, 1), depth + 1);
}

static int pc_erased_int_index(Term t) {
  return pc_erased_int_constant(t) ||
         (term_tag(t) == TAG_CTR && term_ctr_n(t) &&
          cnf_smt_int_has(&pc_thf_avatar_scope.erased_ints, term_ext(t), term_ctr_n(t)));
}

// The complements give m <= i < t and t = m + 1. Over integers the
// only possible index is m. Require sort evidence for all three names.
static int pc_erased_index_gap(const Term *lits, int n) {
  if (n != 4) {
    return 0;
  }
  Term less[2] = {0}, eq[2] = {0};
  for (int j = 0; j < n; j++) {
    int neg;
    Term atom = pc_lit_atom(lits[j], &neg);
    if (term_ctr_n(atom) != 2u) {
      return 0;
    }
    if (term_ext(atom) == PC_LAB_EQ) {
      eq[neg] = atom;
    } else if (term_ext(atom) == pc_lookup("int_less")) {
      less[neg] = atom;
    }
  }
  if (!eq[0] || !eq[1] || !less[0] || !less[1]) {
    return 0;
  }
  Term i = term_ctr_at(less[0], 0), m = term_ctr_at(less[0], 1), t = term_ctr_at(less[1], 1);
  Term vars[] = {i, m, t};
  for (int j = 0; j < 3; j++) {
    if (!pc_erased_int_index(vars[j])) {
      return 0;
    }
  }
  u32 side = term_eq_struct(term_ctr_at(eq[1], 0), t) ? 0u : 1u;
  Term sum = term_ctr_at(eq[1], 1u - side);
  return term_eq_struct(term_ctr_at(less[1], 0), i) &&
         term_eq_struct(term_ctr_at(eq[1], side), t) &&
         term_ext(sum) == pc_lookup("int_sum") && term_ctr_n(sum) == 2u &&
         term_eq_struct(term_ctr_at(sum, 0), m) &&
         term_ext(term_ctr_at(sum, 1)) == pc_lookup("int_1") &&
         ((term_eq_struct(term_ctr_at(eq[0], 0), m) && term_eq_struct(term_ctr_at(eq[0], 1), i)) ||
          (term_eq_struct(term_ctr_at(eq[0], 0), i) && term_eq_struct(term_ctr_at(eq[0], 1), m)));
}

static Term pc_erased_table_atom(Term lit, u32 label, int sign) {
  int neg;
  Term atom = pc_lit_atom(lit, &neg);
  return neg == sign && term_ext(atom) == label && term_ctr_n(atom) == 2u ? atom : 0;
}

static Term pc_erased_table_index(const Term *lits, int *size) {
  u32 less = pc_lookup("int_less");
  Term lo = pc_erased_table_atom(lits[0], less, 0);
  Term hi = pc_erased_table_atom(lits[1], less, 1);
  int zero;
  if (!lo || !hi || !pc_erased_numeral(term_ctr_at(lo, 1), &zero) || zero != 0 ||
      !pc_erased_numeral(term_ctr_at(hi, 1), size) || *size < 2 || *size > 16) {
    return 0;
  }
  Term index = term_ctr_at(lo, 0);
  return pc_erased_int_index(index) && term_eq_struct(index, term_ctr_at(hi, 0)) ? index : 0;
}

// Compare the entire read with F(i), including all fixed siblings. There
// must be just one position where i becomes the row number or the other index.
static int pc_erased_table_match(Term pattern, Term actual, Term i, Term other, int row,
                                 int depth, int *holes) {
  if (depth >= PC_TFF_FOF_MAX_DEPTH || term_tag(pattern) != TAG_CTR || term_tag(actual) != TAG_CTR) {
    return 0;
  }
  if (term_eq_struct(pattern, i)) {
    int number;
    if (!depth || depth > 8 || *holes) {
      return 0;
    }
    *holes = 1;
    return other ? term_eq_struct(actual, other) : pc_erased_numeral(actual, &number) && number == row;
  }
  if (term_ext(pattern) != term_ext(actual) || term_ctr_n(pattern) != term_ctr_n(actual)) {
    return 0;
  }
  for (u32 j = 0u; j < term_ctr_n(pattern); j++) {
    if (!pc_erased_table_match(term_ctr_at(pattern, j), term_ctr_at(actual, j),
                               i, other, row, depth + 1, holes)) {
      return 0;
    }
  }
  return 1;
}

static int pc_erased_table_reads(Term pattern, Term actual, Term i, Term other, int row) {
  int holes = 0;
  return pc_erased_table_match(pattern, actual, i, other, row, 0, &holes) && holes == 1;
}

// Complementing the guards places each integer index in [0,N). In
// ascending order the last N literals supply every value of the read.
static int pc_erased_table(const Term *lits, int n) {
  if (n < 5 || n > 22) {
    return 0;
  }
  int size;
  Term i = pc_erased_table_index(lits, &size);
  if (!i || (n != size + 3 && n != size + 6)) {
    return 0;
  }
  int injective = n == size + 6;
  Term read;
  if (injective) {
    int count;
    Term j = pc_erased_table_index(lits + 2, &count);
    Term eq = pc_erased_table_atom(lits[4], PC_LAB_EQ, 0);
    Term ne = pc_erased_table_atom(lits[5], PC_LAB_EQ, 1);
    if (!j || count != size || term_eq_struct(i, j) || !eq || !ne ||
        !((term_eq_struct(term_ctr_at(eq, 0), i) && term_eq_struct(term_ctr_at(eq, 1), j)) ||
          (term_eq_struct(term_ctr_at(eq, 1), i) && term_eq_struct(term_ctr_at(eq, 0), j)))) {
      return 0;
    }
    read = term_ctr_at(ne, 0);
    if (!pc_erased_table_reads(read, term_ctr_at(ne, 1), i, j, -1)) {
      read = term_ctr_at(ne, 1);
      if (!pc_erased_table_reads(read, term_ctr_at(ne, 0), i, j, -1)) {
        return 0;
      }
    }
  } else {
    int neg, bound;
    Term atom = pc_lit_atom(lits[2], &neg);
    if (term_ext(atom) != pc_lookup("int_less") || term_ctr_n(atom) != 2u ||
        !pc_erased_numeral(term_ctr_at(atom, 1), &bound) || bound != (neg ? 0 : size)) {
      return 0;
    }
    read = term_ctr_at(atom, 0);
  }
  if (term_tag(read) != TAG_CTR || term_ctr_n(read) != 1u || !tff_arith_int_result(term_ext(read))) {
    return 0;
  }
  u32 used = 0u;
  for (int k = 0; k < size; k++) {
    Term ne = pc_erased_table_atom(lits[n - size + k], PC_LAB_EQ, 1);
    if (!ne) {
      return 0;
    }
    int value;
    u32 side = pc_erased_numeral(term_ctr_at(ne, 0), &value) ? 0u : 1u;
    if ((side && !pc_erased_numeral(term_ctr_at(ne, 1), &value)) || value < 0 || value >= size ||
        (injective && (used & (1u << value))) ||
        !pc_erased_table_reads(read, term_ctr_at(ne, 1u - side), i, 0, k)) {
      return 0;
    }
    used |= 1u << value;
  }
  return 1;
}

static int pc_erased_tautology(Term formula) {
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (pc_max_var(formula) != 0u || !pc_clause_lits(formula, lits, &n) ||
      n < 1 || n > PC_TFF_MAX_LITS) {
    return 0;
  }
  if (pc_erased_index_gap(lits, n) || pc_erased_table(lits, n)) {
    return 1;
  }
  PcErasedTerms terms = {0};
  PcTffClause clause = {.n = n};
  int typed = 1;
  for (int i = 0; i < n; i++) {
    int neg;
    Term atom = pc_lit_atom(lits[i], &neg);
    int eq = term_ext(atom) == PC_LAB_EQ;
    if (term_ctr_n(atom) != 2u || (!eq && term_ext(atom) != pc_lookup("int_less"))) {
      return 0;
    }
    I10Term **args = i10_alloc(2 * sizeof *args);
    for (int j = 0; j < 2; j++) {
      typed &= pc_erased_int_body(term_ctr_at(atom, j), 0);
      args[j] = pc_erased_number(&terms, term_ctr_at(atom, j));
      if (args[j] == NULL) {
        return 0;
      }
    }
    I10Atom *a = eq ? i10_atom(1, args[0], args[1])
                    : i10_atom(0, i10_app(i10_symbol("\x03$less", 2, 1), args, 2), NULL);
    clause.lits[i] = (PcTffLit){a, neg};
  }
  return pc_tff_arithmetic_tautology(&clause) || pc_erased_order_sum(&clause) ||
         pc_tff_product_tautology(&clause) || pc_tff_trichotomy(&clause) ||
         pc_erased_integer_cut(&clause) || pc_erased_product_equation(&clause) ||
         pc_tff_exact_gap(&clause) ||
         (typed && (pc_erased_linear_cut(&clause) || (n == 3 && pc_tff_integer_gap(&clause))));
}

// Treat implicit CNF variable IDs as shared indeterminates. Each opaque
// function keeps its signature and the normalized polynomial of each argument.
static I10Term *pc_erased_poly_term(Term term, int depth, int *work, int *ring) {
  if (depth >= 48 || --*work < 0) {
    return NULL;
  }
  u32 label = term_ext(term);
  if (term_tag(term) == TAG_FVR) {
    if (label >= PC_TFF_MAX_BINDERS) {
      return NULL;
    }
    return i10_app(i10_symbol(i10_fmt("\x05poly_var_%u", label), 0, 0), NULL, 0);
  }
  if (term_tag(term) != TAG_CTR) {
    return NULL;
  }
  const PcThfAvatarSymbol *sym = pc_thf_avatar_symbol(label);
  u32 n = term_ctr_n(term);
  if (sym == NULL || sym->predicate || sym->arity != n || n > PC_TFF_FOF_MAX_ARITY) {
    return NULL;
  }
  int number;
  if (pc_erased_numeral(term, &number)) {
    return i10_app(i10_symbol(i10_fmt("\x01%d", number), 0, 0), NULL, 0);
  }
  const char *name = label == pc_lookup("int_sum") ? "\x03$sum" :
                     label == pc_lookup("int_product") ? "\x03$product" :
                     label == pc_lookup("int_neg") ? "\x03$uminus" : NULL;
  if (name != NULL) {
    *ring = 1;
  } else {
    name = i10_fmt("\x05poly_fn_%u", label);
  }
  I10Term *args[PC_TFF_FOF_MAX_ARITY];
  for (u32 i = 0u; i < n; i++) {
    args[i] = pc_erased_poly_term(term_ctr_at(term, i), depth + 1, work, ring);
    if (args[i] == NULL) {
      return NULL;
    }
  }
  return i10_app(i10_symbol(name, (int)n, 0), args, (int)n);
}

static TnPoly *pc_erased_poly_difference(PcTffEval *eval, Term a, Term b, int *work, int *ring) {
  I10Term *left = pc_erased_poly_term(a, 0, work, ring);
  I10Term *right = pc_erased_poly_term(b, 0, work, ring);
  if (left == NULL || right == NULL) {
    return NULL;
  }
  TnPoly *p = pc_tff_eval_polynomial(eval, left, 0, 1, 0);
  TnPoly *q = pc_tff_eval_polynomial(eval, right, 0, 1, 0);
  if (g_tn_fail || p == NULL || q == NULL) {
    return NULL;
  }
  return pc_tff_product_add(p, tn_scale(q, tn_num(TA_INT, -1)));
}

// Follow the sole changed argument down to a commuted integer offset.
// A variable must also occur as an operand of a retained comparison.
static int pc_erased_offset_swap(Term a, Term b, const Term *lits, int count, int changed) {
  u32 sum = pc_lookup("int_sum"), less = pc_lookup("int_less");
  for (int depth = 0; depth < 48; depth++) {
    if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR || term_ext(a) != term_ext(b) ||
        term_ctr_n(a) != term_ctr_n(b)) {
      return 0;
    }
    if (depth && term_ext(a) == sum && term_ctr_n(a) == 2u) {
      Term x = term_ctr_at(a, 0), k = term_ctr_at(a, 1);
      int value;
      if (pc_erased_numeral(k, &value) && term_eq_struct(k, term_ctr_at(b, 0)) &&
          term_eq_struct(x, term_ctr_at(b, 1))) {
        if (term_tag(x) != TAG_FVR) {
          return pc_erased_int_constant(x);
        }
        for (int i = 0; i < count; i++) {
          int neg;
          Term atom = pc_lit_atom(lits[i], &neg);
          if (i != changed && term_tag(atom) == TAG_CTR && term_ext(atom) == less &&
              term_ctr_n(atom) == 2u && (term_eq_struct(x, term_ctr_at(atom, 0)) ||
                                         term_eq_struct(x, term_ctr_at(atom, 1)))) {
            return 1;
          }
        }
        return 0;
      }
    }
    u32 pos = ~0u;
    for (u32 j = 0u; j < term_ctr_n(a); j++) {
      if (!term_eq_struct(term_ctr_at(a, j), term_ctr_at(b, j))) {
        if (pos != ~0u) {
          return 0;
        }
        pos = j;
      }
    }
    if (pos == ~0u) {
      return 0;
    }
    a = term_ctr_at(a, pos);
    b = term_ctr_at(b, pos);
  }
  return 0;
}

static int pc_erased_polynomial(const PcStep *parent, const PcStep *step) {
  Term before[PC_SUP_LITS], after[PC_SUP_LITS];
  int nb = 0, na = 0;
  if (parent->role != PC_ROLE_PLAIN || !pc_clause_lits(parent->formula, before, &nb) ||
      !pc_clause_lits(step->formula, after, &na) || nb != na || nb == 0) {
    return 0;
  }
  int changed = -1;
  for (int i = 0; i < nb; i++) {
    if (!term_eq_struct(before[i], after[i])) {
      if (changed >= 0) {
        return 0;
      }
      changed = i;
    }
  }
  if (changed < 0) {
    return 0;
  }
  int signs[2];
  Term old_atom = pc_lit_atom(before[changed], &signs[0]);
  Term new_atom = pc_lit_atom(after[changed], &signs[1]);
  Term old_l, old_r, new_l, new_r;
  if (signs[0] != signs[1]) {
    return 0;
  }
  if (!pc_plain_eq(old_atom, &old_l, &old_r)) {
    return pc_erased_offset_swap(old_atom, new_atom, before, nb, changed);
  }
  if (!pc_plain_eq(new_atom, &new_l, &new_r)) {
    return 0;
  }
  PcTffEval eval = {.work = PC_TFF_EVAL_WORK};
  int work = 512, ring = 0;
  g_tn_fail = 0;
  TnPoly *old = pc_erased_poly_difference(&eval, old_l, old_r, &work, &ring);
  TnPoly *new = pc_erased_poly_difference(&eval, new_l, new_r, &work, &ring);
  if (!ring || g_tn_fail || old == NULL || new == NULL) {
    return 0;
  }
  // An equality and its disequality both retain their meaning when its
  // difference is negated. Every other signed literal was kept exactly.
  return pc_tff_equal_polynomials(old, new) ||
         pc_tff_equal_polynomials(old, tn_scale(new, tn_num(TA_INT, -1)));
}

typedef struct {
  u32 sum, product, negative, less;
  int work, overflow, ground_only;
} PcErasedEval;

static int pc_erased_eval_integer(Term term, PcErasedEval *eval, int depth, TaNum *out) {
  if (depth >= 48 || --eval->work < 0 || eval->overflow || term_tag(term) != TAG_CTR) {
    return 0;
  }
  int numeral;
  if (pc_erased_numeral(term, &numeral)) {
    *out = tn_num(TA_INT, numeral);
    return 1;
  }
  u32 label = term_ext(term), n = term_ctr_n(term);
  int op = label == eval->sum && n == 2u ? TA_SUM :
           label == eval->product && n == 2u ? TA_PROD :
           label == eval->negative && n == 1u ? TA_NEG : -1;
  if (op < 0) {
    return 0;
  }
  TaNum args[2];
  for (u32 i = 0u; i < n; i++) {
    if (!pc_erased_eval_integer(term_ctr_at(term, i), eval, depth + 1, &args[i])) {
      return 0;
    }
  }
  if (!ta_eval(op, TA_INT, args, out)) {
    eval->overflow = 1;
    return 0;
  }
  return 1;
}

static int pc_erased_ground_equation(Term formula) {
  Term left, right;
  TaNum a, b;
  PcErasedEval eval = {.sum = pc_lookup("int_sum"), .product = pc_lookup("int_product"),
                       .negative = pc_lookup("int_neg"), .work = 512};
  return pc_plain_eq(formula, &left, &right) &&
         pc_erased_eval_integer(left, &eval, 0, &a) &&
         pc_erased_eval_integer(right, &eval, 0, &b) && a.n == b.n;
}

static int pc_erased_eval_term(Term before, Term after, PcErasedEval *eval, int depth) {
  if (depth >= 48 || --eval->work < 0 || eval->overflow) {
    return 0;
  }
  if (term_eq_struct(before, after)) {
    return 1;
  }
  if (term_tag(before) != TAG_CTR || term_tag(after) != TAG_CTR) {
    return 0;
  }
  int numeral;
  TaNum value;
  if (pc_erased_numeral(after, &numeral) &&
      pc_erased_eval_integer(before, eval, depth, &value) && value.n == numeral) {
    return 1;
  }
  u32 label = term_ext(before), n = term_ctr_n(before);
  if (!eval->ground_only && n == 2u && (label == eval->sum || label == eval->product)) {
    for (u32 i = 0u; i < 2u; i++) {
      if (pc_erased_numeral(term_ctr_at(before, i), &numeral) &&
          numeral == (label == eval->product ? 1 : 0) &&
          pc_erased_eval_term(term_ctr_at(before, 1u - i), after, eval, depth + 1)) {
        return 1;
      }
    }
  }
  if (label != term_ext(after) || n != term_ctr_n(after)) {
    return 0;
  }
  for (u32 i = 0u; i < n; i++) {
    if (!pc_erased_eval_term(term_ctr_at(before, i), term_ctr_at(after, i), eval, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

// Under an ordinary predicate only closed integer terms may fold.
// Keep the sign, predicate, argument positions and surrounding terms.
static int pc_erased_eval_literal(Term before, Term after, PcErasedEval *eval) {
  int before_neg, after_neg;
  Term a = pc_lit_atom(before, &before_neg);
  Term b = pc_lit_atom(after, &after_neg);
  u32 label = term_ext(a);
  if (before_neg != after_neg || term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR ||
      label != term_ext(b) || term_ctr_n(a) != term_ctr_n(b)) {
    return 0;
  }
  u32 n = term_ctr_n(a);
  eval->ground_only = label != PC_LAB_EQ && label != eval->less;
  if (eval->ground_only) {
    const PcThfAvatarSymbol *sym = pc_thf_avatar_symbol(label);
    if (!sym || !sym->predicate || sym->arity != n ||
        !i10_ss_has(&g_te_used_set, "$int") || te_tag_of("$int") != NULL) {
      return 0;
    }
  } else if (n != 2u) {
    return 0;
  }
  for (u32 j = 0; j < n; j++) {
    if (!pc_erased_eval_term(term_ctr_at(a, j), term_ctr_at(b, j), eval, 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_erased_eval_false(Term lit, PcErasedEval *eval) {
  int neg;
  Term atom = pc_lit_atom(lit, &neg);
  u32 label = term_ext(atom);
  if (neg && label == PC_LAB_EQ && term_ctr_n(atom) == 2u &&
      term_eq_struct(term_ctr_at(atom, 0), term_ctr_at(atom, 1))) {
    return 1;
  }
  if (!neg && label == eval->less && term_ctr_n(atom) == 2u) {
    Term left = term_ctr_at(atom, 0);
    if (!pc_max_var(left) && term_eq_struct(left, term_ctr_at(atom, 1)) && pc_erased_int_body(left, 0)) {
      return 1;
    }
  }
  TaNum a, b;
  if ((label != PC_LAB_EQ && label != eval->less) || term_ctr_n(atom) != 2u ||
      !pc_erased_eval_integer(term_ctr_at(atom, 0), eval, 0, &a) ||
      !pc_erased_eval_integer(term_ctr_at(atom, 1), eval, 0, &b)) {
    return 0;
  }
  return neg == (label == PC_LAB_EQ ? a.n == b.n : a.n < b.n);
}

// This writer may leave a false literal explicitly in the disjunction.
static int pc_erased_eval_lits(Term term, Term *lits, int *n) {
  if (pc_is_false(term)) {
    return 1;
  }
  if (term_tag(term) == TAG_CTR && term_ext(term) == PC_LAB_OR && term_ctr_n(term) == 2u) {
    return pc_erased_eval_lits(term_ctr_at(term, 0), lits, n) &&
           pc_erased_eval_lits(term_ctr_at(term, 1), lits, n);
  }
  return pc_clause_lits(term, lits, n);
}

static int pc_erased_eval_clause(Term parent, Term conclusion) {
  Term before[PC_SUP_LITS], after[PC_SUP_LITS];
  int nb = 0, na = 0;
  if (!pc_erased_eval_lits(parent, before, &nb) || !pc_erased_eval_lits(conclusion, after, &na) ||
      nb == 0 || na > nb) {
    return 0;
  }
  PcErasedEval eval = {.sum = pc_lookup("int_sum"), .product = pc_lookup("int_product"),
                       .negative = pc_lookup("int_neg"), .less = pc_lookup("int_less"), .work = 4096};
  int changed = 0, j = 0;
  for (int i = 0; i < nb; i++) {
    if (j < na && term_eq_struct(before[i], after[j])) {
      j++;
      continue;
    }
    changed = 1;
    if (pc_erased_eval_false(before[i], &eval)) {
      continue;
    }
    if (j == na || !pc_erased_eval_literal(before[i], after[j], &eval)) {
      return 0;
    }
    j++;
  }
  return changed && j == na && eval.work >= 0 && !eval.overflow;
}

// Preserve the full application tree for the same congruence check
// used on typed records. Abstracting applications would lose the pivot.
static int pc_erased_congruence(Term formula) {
  Term lits[PC_SUP_LITS];
  int n = 0, ring = 0, work = 512;
  if (!pc_clause_lits(formula, lits, &n) || n > 4) {
    return 0;
  }
  PcTffClause clause = {.n = n};
  for (int i = 0; i < n; i++) {
    int neg;
    Term a, b;
    if (!pc_plain_eq(pc_lit_atom(lits[i], &neg), &a, &b)) {
      return 0;
    }
    I10Term *left = pc_erased_poly_term(a, 0, &work, &ring);
    I10Term *right = pc_erased_poly_term(b, 0, &work, &ring);
    if (!left || !right) {
      return 0;
    }
    clause.lits[i] = (PcTffLit){i10_atom(1, left, right), neg};
  }
  if (pc_tff_equality_axiom(&clause)) {
    return 1;
  }
  if (pc_max_var(formula) || n < 3) {
    return 0;
  }
  if (n == 3) {
    // The SAT conflict writer can emit the implied equation first.
    // Close the complements of all three literals in their actual order.
    int negatives = clause.lits[0].neg + clause.lits[1].neg + clause.lits[2].neg;
    return negatives == 2 && pc_cc_valid(formula);
  }
  return pc_tff_function_congruence(&clause);
}

static int pc_erased_app(Term t, u32 lab, u32 arity) {
  return term_tag(t) == TAG_CTR && term_ext(t) == lab && term_ctr_n(t) == arity;
}

#include "pc_erased_flatten.c"
#include "pc_erased_decrement.c"

// Contract before renaming. Unifiable literals need not be duplicates.
static int pc_erased_deduplicate(Term parent, Term conclusion) {
  Term lits[PC_SUP_LITS], result = 0;
  int n = 0, kept = 0;
  if (!pc_clause_lits(parent, lits, &n)) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    int j = 0;
    while (j < kept && !term_eq_struct(lits[j], lits[i])) {
      j++;
    }
    if (j == kept) {
      lits[kept++] = lits[i];
      result = result ? fol_mk_or(result, lits[i]) : lits[i];
    }
  }
  return kept < n && pc_clause_variant(result, conclusion);
}

// The writer renumbers variables after normalization. Match every
// comparison and every untouched literal under one clause-wide bijection.
static int pc_erased_norm_ineq(const PcStep *parent, Term conclusion) {
  Term before[PC_SUP_LITS], after[PC_SUP_LITS];
  int nb = 0, na = 0;
  if (parent->role != PC_ROLE_PLAIN ||
      (strcmp(parent->rule_name, "cnf_transformation") != 0 &&
       strcmp(parent->rule_name, "theory_flattening") != 0 &&
       strcmp(parent->rule_name, "equality_resolution_with_deletion") != 0) ||
      !pc_clause_lits(parent->formula, before, &nb) ||
      !pc_clause_lits(conclusion, after, &na) || nb != na) {
    return 0;
  }
  static int ab[PC_MAX_RVARS], ba[PC_MAX_RVARS];
  for (u32 j = 0u; j < PC_MAX_RVARS; j++) {
    ab[j] = ba[j] = -1;
  }
  PcAlphaMatch match = {ab, ba, NULL, 0u};
  int real  = pc_tff_fof_real();
  u32 less  = pc_lookup(real ? "real_less" : "int_less");
  u32 sum   = pc_lookup(real ? "real_sum" : "int_sum");
  u32 minus = pc_lookup(real ? "real_neg" : "int_neg");
  u32 zero  = pc_lookup(real ? "real_0" : "int_0");
  u32 one   = pc_lookup("int_1");
  int changed = 0;
  for (int j = 0; j < nb; j++) {
    int neg;
    Term atom  = pc_lit_atom(before[j], &neg);
    int  shift = neg && !real;
    if (!pc_erased_app(atom, less, 2u) ||
        (!shift && pc_erased_app(term_ctr_at(atom, 0), zero, 0u))) {
      if (!pc_alpha_rec(before[j], after[j], &match, NULL)) {
        return 0;
      }
      continue;
    }
    int sign;
    Term result = pc_lit_atom(after[j], &sign);
    if (sign != (real && neg) || !pc_erased_app(result, less, 2u) ||
        !pc_erased_app(term_ctr_at(result, 0), zero, 0u)) {
      return 0;
    }
    Term diff = term_ctr_at(result, 1);
    if (!pc_erased_app(diff, sum, 2u) || !pc_erased_app(term_ctr_at(diff, 1), minus, 1u)) {
      return 0;
    }
    Term addend = term_ctr_at(diff, 0);
    if (shift) {
      if (!pc_erased_app(addend, sum, 2u) || !pc_erased_app(term_ctr_at(addend, 1), one, 0u)) {
        return 0;
      }
      addend = term_ctr_at(addend, 0);
    }
    if (!pc_alpha_rec(term_ctr_at(atom, 1 - shift), addend, &match, NULL) ||
        !pc_alpha_rec(term_ctr_at(atom, shift), term_ctr_at(term_ctr_at(diff, 1), 0), &match, NULL)) {
      return 0;
    }
    changed = 1;
  }
  return changed;
}

static const TaNum *pc_erased_real_number(Term term) {
  if (term_tag(term) != TAG_CTR || term_ctr_n(term)) {
    return NULL;
  }
  int ix = pc_ix_of(term_ext(term));
  int id = ix < 0 ? 0 : i10_sm_get(&pc_erased_reals, pc_sym[ix]);
  return id ? g_ta_numv.v[id - 1] : NULL;
}

#include "pc_erased_real_linear.c"

// An isolated variable can falsify either polarity over the unbounded
// reals. For a shared one substitute the endpoint into every survivor.
static int pc_erased_real_endpoint(const PcStep *parent, Term conclusion, int isolated) {
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (parent->role != PC_ROLE_PLAIN || !pc_clause_lits(parent->formula, lits, &n) || n < 2) {
    return 0;
  }
  u32 less = pc_lookup("real_less");
  for (int i = 0; i < n; i++) {
    int negative;
    Term pivot = pc_lit_atom(lits[i], &negative);
    if ((!isolated && negative) || !pc_erased_app(pivot, less, 2u)) {
      continue;
    }
    for (u32 side = 0; side < 2u; side++) {
      Term x = term_ctr_at(pivot, side);
      Term b = term_ctr_at(pivot, 1u - side);
      if (term_tag(x) != TAG_FVR || pc_var_free_in(b, term_ext(x))) {
        continue;
      }
      Term rest = 0;
      int paired = 0;
      for (int j = 0; j < n; j++) {
        if (i == j) {
          continue;
        }
        int neg;
        Term atom = pc_lit_atom(lits[j], &neg);
        paired |= neg && pc_erased_app(atom, less, 2u) && kbo_eq(term_ctr_at(atom, side), x);
        rest = rest ? fol_mk_or(rest, lits[j]) : lits[j];
      }
      if (isolated) {
        if (!pc_var_free_in(rest, term_ext(x)) && pc_clause_variant(rest, conclusion)) {
          return 1;
        }
      } else if (paired && pc_clause_variant(pc_subst_var(rest, term_ext(x), b), conclusion)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_erased_theory(const PcStep *step) {
  if (step->role != PC_ROLE_PLAIN) {
    return 0;
  }
  if (strcmp(step->rule_name, "inequality_normalization") == 0) {
    return step->n_parents == 1 && pc_erased_norm_ineq(&pc_steps[step->par[0]], step->formula);
  }
  if (pc_tff_fof_real()) {
    if (!strcmp(step->rule_name, "theory_tautology_sat_conflict")) {
      return step->n_parents == 0 && pc_erased_congruence(step->formula);
    }
    int eval = !strcmp(step->rule_name, "evaluation");
    if (eval || !strcmp(step->rule_name, "theory_instantiation")) {
      return step->n_parents == 1 &&
             pc_erased_real_endpoint(&pc_steps[step->par[0]], step->formula, eval);
    }
    return !strcmp(step->rule_name, "arithmetic_tautology") &&
           step->n_parents == 0 && pc_erased_real_linear(step->formula);
  }
  if (!strcmp(step->rule_name, "cancellation")) {
    return step->n_parents == 1 && pc_erased_decrement(&pc_steps[step->par[0]], step->formula);
  }
  int flatten = strcmp(step->rule_name, "theory_flattening") == 0;
  if (flatten || strcmp(step->rule_name, "gaussian_variable_elimination") == 0) {
    return step->n_parents == 1 && pc_erased_flatten(&pc_steps[step->par[0]], step->formula, flatten);
  }
  if (strcmp(step->rule_name, "arithmetic_tautology") == 0) {
    return step->n_parents == 0 && pc_erased_tautology(step->formula);
  }
  if (strcmp(step->rule_name, "theory_tautology_sat_conflict") == 0) {
    if (pc_tf1_original && g_t1_extended) {
      return step->n_parents == 0 && pc_tx1_conflict(step->formula);
    }
    return step->n_parents == 0 && pc_erased_congruence(step->formula);
  }
  if (strcmp(step->rule_name, "polynomial_evaluation") == 0) {
    return step->n_parents == 1 && pc_erased_polynomial(&pc_steps[step->par[0]], step);
  }
  if (strcmp(step->rule_name, "evaluation") != 0 || step->n_parents != 1) {
    return 0;
  }
  const PcStep *parent = &pc_steps[step->par[0]];
  if (parent->role == PC_ROLE_PLAIN && pc_erased_eval_clause(parent->formula, step->formula)) {
    return 1;
  }
  Term lits[PC_SUP_LITS];
  int n = 0;
  if (parent->role != PC_ROLE_PLAIN || !pc_clause_lits(parent->formula, lits, &n) || n < 2) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    int neg;
    Term atom = pc_lit_atom(lits[i], &neg);
    if (neg) {
      if (!pc_erased_tautology(atom)) {
        continue;
      }
    } else {
      Term a, b;
      int x, y;
      if (!pc_plain_eq(atom, &a, &b) || !pc_erased_numeral(a, &x) ||
          !pc_erased_numeral(b, &y) || x == y) {
        continue;
      }
    }
    Term rest = 0;
    for (int j = 0; j < n; j++) {
      if (j != i) {
        rest = rest == 0 ? lits[j] : fol_mk_or(rest, lits[j]);
      }
    }
    if (pc_clause_variant(rest, step->formula)) {
      return 1;
    }
  }
  return 0;
}

// prepass_emit_vpp_intro prints body = fresh constant, after any
// introductions used in body. A guard may mention the name earlier.
// Register it only after checking body against the smaller signature.
static int pc_erased_definition(const PcStep *step) {
  Term body, constant;
  if (!step->erased_definition || step->n_new_syms != 1 || !step->new_syms[0] ||
      !pc_plain_eq(step->formula, &body, &constant) ||
      term_tag(constant) != TAG_CTR || term_ctr_n(constant) != 0u ||
      term_tag(body) != TAG_CTR || term_ctr_n(body) == 0u) {
    return 0;
  }
  const char *name = step->new_syms[0];
  if (!pc_tff_fof_name(name, 0) || pc_curry_name(name) || i10_ss_has(&g_te_names, name) ||
      pc_lookup(name) != term_ext(constant) ||
      !pc_thf_avatar_body(body, 0, 0) || pc_max_var(body) ||
      !pc_erased_symbol(name, 0u, 0)) {
    return 0;
  }
  if (pc_erased_int_body(body, 0)) {
    cnf_smt_int_add(&pc_thf_avatar_scope.erased_ints, term_ext(constant), 0u);
  }
  return 1;
}

// vpp_defines permits a ground alias only between constants. The
// certificate has no orientation annotation. Require one side to be
// eliminated globally and replay that direction on the entire clause.
static int pc_erased_eliminated(Term symbol, Term before, Term after) {
  int value;
  return !pc_erased_numeral(symbol, &value) && pc_has_label(before, term_ext(symbol)) &&
         !pc_has_label(after, term_ext(symbol));
}

// One unit f(X) = t(X) can rewrite several different instances in a
// single record. Each occurrence supplies its own argument. Variables
// in the target clause keep one renaming across all the rewrites.
static Term pc_erased_expand_unary(Term t, u32 label, Term body, int *sites) {
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  if (term_ext(t) == label) {
    if (term_ctr_n(t) != 1 || ++*sites > 32) {
      return 0;
    }
    return pc_subst_var(body, 0, term_ctr_at(t, 0));
  }
  u32 n = term_ctr_n(t);
  if (n > PC_TFF_FOF_MAX_ARITY) {
    return 0;
  }
  Term kids[PC_TFF_FOF_MAX_ARITY];
  int changed = 0;
  for (u32 j = 0; j < n; j++) {
    Term child = term_ctr_at(t, j);
    kids[j] = pc_erased_expand_unary(child, label, body, sites);
    if (!kids[j]) {
      return 0;
    }
    changed |= kids[j] != child;
  }
  return changed ? term_new_ctr(term_ext(t), kids, n) : t;
}

static int pc_erased_demodulate(const PcStep *step) {
  const PcStep *eq = &pc_steps[step->par[0]];
  const PcStep *clause = &pc_steps[step->par[1]];
  Term sides[2], lits[PC_SUP_LITS];
  int n = 0;
  if (step->role != PC_ROLE_PLAIN || eq->role != PC_ROLE_PLAIN || clause->role != PC_ROLE_PLAIN ||
      !pc_plain_eq(eq->formula, &sides[0], &sides[1]) || pc_max_var(eq->formula) != 1 ||
      pc_size_capped(eq->formula, 257u) > 256u || !pc_clause_lits(clause->formula, lits, &n)) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    Term head = sides[i], body = sides[1 - i];
    if (term_tag(head) != TAG_CTR || term_ctr_n(head) != 1 ||
        term_tag(term_ctr_at(head, 0)) != TAG_FVR || pc_has_label(body, term_ext(head)) ||
        pc_has_label(step->formula, term_ext(head))) {
      continue;
    }
    int sites = 0;
    u64 gc = gc_count();
    Term expanded = pc_erased_expand_unary(clause->formula, term_ext(head), body, &sites);
    if (gc != gc_count()) {
      return 0;
    }
    if (expanded && sites && pc_alpha_eq(expanded, step->formula)) {
      pc_thf_trace("PCDBG erased TFF unary demodulation step=%s sites=%d\n", step->name, sites);
      return 1;
    }
  }
  return 0;
}

// A flat, nonrecursive definition can expand multiple unary applications. Match
// the complete clause modulo one consistent renaming of its variables.
static int pc_erased_unfold(Term before, Term after, Term head, Term body) {
  if (term_tag(head) != TAG_CTR || !term_ctr_n(head) || term_ctr_n(head) > 32u ||
      pc_max_var(body) > term_ctr_n(head) || pc_has_label(body, term_ext(head)) ||
      pc_has_label(after, term_ext(head))) {
    return 0;
  }
  u32 seen = 0u;
  for (u32 j = 0u; j < term_ctr_n(head); j++) {
    Term x = term_ctr_at(head, j);
    if (term_tag(x) != TAG_FVR || term_ext(x) >= term_ctr_n(head) || (seen & (1u << term_ext(x)))) {
      return 0;
    }
    seen |= 1u << term_ext(x);
  }
  u64 before_gc = gc_count();
  if (term_ctr_n(head) == 1u && pc_size_capped(body, 257u) <= 256u) {
    int sites = 0;
    Term result = pc_erased_expand_unary(before, term_ext(head), body, &sites);
    return gc_count() == before_gc && result && sites && pc_alpha_eq(result, after);
  }
  PcRwSet expanded = {0};
  pc_rewrite_all(before, head, body, &expanded);
  return gc_count() == before_gc && expanded.n == 1 && pc_alpha_eq(expanded.out[0], after);
}

// Function definition elimination precedes goal folding. The printer
// cites the original CNF units first and then the introductions. Each
// substitution must change the clause, including in separate literals.
static int pc_erased_fold(const PcStep *step) {
  const int copy = strcmp(step->rule_name, "function_definition") == 0;
  const int contract = strcmp(step->rule_name, "duplicate_literal_removal") == 0;
  const int count = step->n_parents;
  if (step->role != PC_ROLE_PLAIN || (copy ? count != 1 : count < 2)) {
    return 0;
  }
  const PcStep *source = &pc_steps[step->par[0]];
  if (copy) {
    return source->erased_definition && pc_thf_avatar_scope.authenticated[step->par[0]] &&
           term_eq_struct(source->formula, step->formula);
  }
  Term expected = source->formula;
  if (source->role != PC_ROLE_PLAIN ||
      (strcmp(source->rule_name, "cnf_transformation") != 0 &&
       strcmp(source->rule_name, "equality_resolution_with_deletion") != 0)) {
    return 0;
  }
  u64 before_gc = gc_count();
  int introduced = 0;
  for (int j = 1; j < count; j++) {
    int index = step->par[j];
    const PcStep *def = &pc_steps[index];
    Term body, constant;
    if (!pc_plain_eq(def->formula, &body, &constant)) {
      return 0;
    }
    if (def->erased_definition) {
      if (!pc_thf_avatar_scope.authenticated[index]) {
        return 0;
      }
      introduced = 1;
    } else {
      if (contract || introduced || def->role != PC_ROLE_PLAIN || strcmp(def->rule_name, "cnf_transformation") != 0) {
        return 0;
      }
      if (count == 2 && strcmp(step->rule_name, "function_definition_unfolding") == 0 &&
          ((term_tag(body) == TAG_CTR && term_ctr_n(body)) ||
           (term_tag(constant) == TAG_CTR && term_ctr_n(constant)))) {
        // The printer preserves the input equation order, including
        // definitions whose flat application is on the right.
        return pc_erased_unfold(expected, step->formula, body, constant) ||
               (gc_count() == before_gc && pc_erased_unfold(expected, step->formula, constant, body));
      }
      if (term_tag(body) != TAG_CTR || term_ctr_n(body) != 0u ||
          term_tag(constant) != TAG_CTR || term_ctr_n(constant) != 0u) {
        return 0;
      }
      int forward = pc_erased_eliminated(body, expected, step->formula);
      int reverse = pc_erased_eliminated(constant, expected, step->formula);
      if (forward == reverse) {
        return 0;
      }
      if (reverse) {
        Term tmp = body;
        body = constant;
        constant = tmp;
      }
    }
    Term folded = pc_replace_all(expected, body, constant);
    if (gc_count() != before_gc || folded == expected) {
      return 0;
    }
    expected = folded;
  }
  // The writer can attach the ground definitions to the contraction
  // itself. Every cited introduction must have changed the clause.
  if (contract) {
    return introduced && pc_erased_deduplicate(expected, step->formula);
  }
  return introduced == (strcmp(step->rule_name, "definition_folding") == 0) &&
         pc_alpha_eq(expected, step->formula);
}

// AVATAR can mention a fresh predicate before its introducing clause.
// Reconstruct all of its clauses together before registering the name.
static int pc_erased_named_cnf(int owner) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  if (scope->named_cnf[owner]) {
    return 1;
  }
  const PcStep *step = &pc_steps[owner];
  if (step->n_parents != 1 || step->par_compound) {
    return 0;
  }
  int parent = step->par[0];
  const PcStep *source = &pc_steps[parent];
  if (source->role != PC_ROLE_PLAIN || strcmp(source->rule_name, "skolemisation") != 0 ||
      pc_cnf_est(pc_strip_forall(source->formula)) > 4096.0) {
    return 0;
  }

  // Linked naming clauses can mention several names. Use one injective
  // renaming for all definitions with this source.
  enum { MAX_NAMES = 128 };
  u32 labels[MAX_NAMES], arities[MAX_NAMES], vars[PC_MAX_RVARS];
  const char *names[MAX_NAMES];
  int owners[MAX_NAMES], group[PC_DEFCNF_GROUP], n = 0, nn = 0;
  char prefix[32];
  long first = -1;
  for (int j = 0; j < pc_nstep; j++) {
    const PcStep *c = &pc_steps[j];
    if (!c->erased_naming || c->n_parents != 1 || c->par[0] != parent) {
      continue;
    }
    for (int q = 0; q < c->n_new_syms; q++) {
      const char *name = c->new_syms[q];
      if (!name || nn == MAX_NAMES || !pc_tff_fof_name(name, 0) || pc_curry_name(name) ||
          (scope->erased_tff && i10_ss_has(&g_te_names, name))) {
        return 0;
      }
      u32 label = pc_lookup(name), arity = 0u;
      int have = 0;
      if (label == PC_NOT_FOUND || pc_thf_avatar_symbol(label) ||
          pc_has_label(source->formula, label) ||
          pc_sk_args(c->formula, label, vars, &arity, &have) < 0 || !have) {
        return 0;
      }
      char stem[32];
      long number = pc_name_number(label, stem, sizeof stem);
      if (number < 0 || (nn && strcmp(stem, prefix) != 0)) {
        return 0;
      }
      if (nn == 0) {
        strcpy(prefix, stem);
      }
      for (int k = 0; k < nn; k++) {
        if (label == labels[k]) {
          return 0;
        }
      }
      if (first < 0 || number < first) {
        first = number;
      }
      owners[nn] = j;
      names[nn] = name;
      labels[nn] = label;
      arities[nn++] = arity;
    }
  }
  for (int j = 0; j < pc_nstep; j++) {
    const PcStep *c = &pc_steps[j];
    if (strcmp(c->rule_name, "cnf_transformation") != 0) {
      continue;
    }
    int mentions = 0;
    for (int k = 0; k < nn; k++) {
      if (pc_has_label(c->formula, labels[k])) {
        // prov_emit_cnf declares every fresh name on its first emitted clause.
        if (j < owners[k]) {
          return 0;
        }
        mentions = 1;
      }
    }
    if (!mentions) {
      continue;
    }
    if (c->role != PC_ROLE_PLAIN || c->par_compound || c->n_parents != 1 ||
        c->par[0] != parent || c->st_mask != (1u << PC_ST_ESA) || n == PC_DEFCNF_GROUP ||
        (!c->erased_naming && (!c->exact_thf_inference || c->n_new_syms))) {
      return 0;
    }
    group[n++] = j;
  }
  if (!n || !nn || !pc_defcnf_replay_matches(parent, prefix, labels, nn, first, group, n)) {
    return 0;
  }
  for (int k = 0; k < nn; k++) {
    if (!pc_erased_symbol(names[k], arities[k], 1)) {
      return 0;
    }
    pc_thf_trace("PCDBG %s named CNF parent=%s name=%s arity=%u clauses=%d\n",
                 pc_avatar_profile(), source->name, names[k], arities[k], n);
  }
  for (int j = 0; j < n; j++) {
    scope->named_cnf[group[j]] = 1u;
  }
  return 1;
}

static const PcStep *pc_erased_source_mismatch(int iff) {
  I10StrMap uses = iff == 2 ? te_iff_uses() : (I10StrMap){0};
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if ((step->exact_fof_file || step->erased_normalization || step->erased_long_name) &&
        !pc_erased_source(step, iff, &uses)) {
      return step;
    }
  }
  return NULL;
}

#include "pc_erased_horn.c"

// A quoted user symbol that starts with '$' must remain quoted in
// the erased proof. Only the two truth constants are interpreted here.
static int pc_erased_spellings(const char *p) {
  while (*p) {
    if (*p == '\'' || *p == '"') {
      p = tp_quote_end(p);
      if (!p) {
        return 0;
      }
    } else if (*p == '$') {
      size_t n = !strncmp(p, "$true", 5) ? 5 : !strncmp(p, "$false", 6) ? 6 : 0;
      if (!n || i10_word_char(p[n]) || p[n] == '$') {
        return 0;
      }
      p += n - 1;
    }
    p++;
  }
  return 1;
}

static int pc_erased_finish(u64 before_gc);

#include "pc_txf_composition.c"
#include "pc_txf_projection.c"
#include "pc_txf_split.c"

// The first source that no reading of the original gives, NULL when one
// reading gives them all; mismatch is that source for the plain reading.
static const PcStep *pc_tff_fof_reading(const PcStep *mismatch) {
  int tagged = g_te_bad.n != 0;
  // Simple evaluation prints direct file leaves even for terms that
  // would normally be collected into polynomials. Retry the whole input.
  int simple = mismatch && mismatch->exact_fof_file &&
               (i10_ss_has(&g_te_used_set, "$int") || pc_erased_real_normalization());
  if (simple) {
    for (int mode = 0; mode <= (tagged ? 3 : 0); mode++) {
      if ((pc_tff_fof_prepare(PC_TFF_ALL, mode, 1) && !pc_erased_source_mismatch(0)) ||
          (mode == 3 && pc_tff_fof_prepare(2, mode, 1) && !pc_erased_source_mismatch(0))) {
        pc_thf_trace("PCDBG erased TFF simple evaluation bijection=%d\n", mode);
        mismatch = NULL;
        break;
      }
    }
  }
  // Reconstruct both polarities from the typed axioms before checking
  // any split leaf. All leaves must use the same definition policy.
  if (mismatch && tagged && simple) {
    const int selections[] = {PC_TFF_ALL, 2};
    for (int i = 0; mismatch && i < 2; i++) {
      if (!pc_tff_fof_prepare(selections[i], 0, 1)) {
        continue;
      }
      for (int iff = 1; iff <= 2; iff++) {
        if (!pc_erased_source_mismatch(iff)) {
          pc_thf_trace("PCDBG erased TFF split equivalences=%d selection=%d\n", iff, selections[i]);
          mismatch = NULL;
          break;
        }
      }
    }
  }
  if (mismatch && tagged && pc_tff_fof_prepare(PC_TFF_CITED, 0, 0)) {
    mismatch = pc_erased_source_mismatch(0);
  }
  // A depth-one selection with guessed goals can keep uncited axioms
  // that affect sort tags. Recheck all citations under one assignment.
  if (mismatch && tagged && pc_tff_fof_prepare(PC_TFF_ALL_GOALS, 0, 0)) {
    mismatch = pc_erased_source_mismatch(0);
  }
  // Inverse or growth axioms can justify erasure without being resolution
  // parents. Require the laws and every cited leaf within one selection.
  for (int mode = 1; mismatch && tagged && mode <= 3; mode++) {
    if (!pc_tff_fof_prepare(PC_TFF_ALL, mode, 0)) {
      continue;
    }
    if (!pc_erased_source_mismatch(0) ||
        (pc_tff_fof_prepare(2, mode, 0) && !pc_erased_source_mismatch(0))) {
      mismatch = NULL;
    }
  }
  // A deeper SInE selection may retain the projection laws without
  // either integer inverse. Authenticate every leaf again with tags.
  if (mismatch && tagged && pc_tff_fof_prepare(3, 0, 0)) {
    const PcStep *selected = pc_erased_source_mismatch(0);
    if (!selected) {
      mismatch = NULL;
    } else {
      pc_thf_trace("PCDBG erased TFF depth 3 source refused: %s\n", selected->name);
    }
  }
  // Goal guessing changes the retained formulas and hence tag numbers.
  // Reconstruct one complete assignment and require every source to match.
  if (mismatch && tagged && pc_tff_fof_prepare(PC_TFF_EXISTS_ALL, 0, 0)) {
    mismatch = pc_erased_source_mismatch(0);
  }
  return mismatch;
}

static int pc_tff_fof_replay(void) {
  if (pc_nstep > PC_ERASED_STEPS) {
    pc_thf_trace("PCDBG erased TFF proof record limit: %d\n", pc_nstep);
    return 0;
  }
  if (setjmp(g_i10_jb) != 0) {
    pc_thf_trace("PCDBG erased TFF input refused: %s\n", g_i10_msg);
    return 0;
  }
  pc_tff_fof_ranged = 0;
  u64 before_gc = gc_count();
  if (pc_txf_split_input()) {
    return pc_txf_split(before_gc);
  }
  PcTxfSignature sig;
  if (!pc_tf1_original && !pc_tff_steps.n && pc_txf_signature(&sig, PC_TXF_COMPOSE_SYMBOLS)) {
    for (int i = 0; i < sig.n; i++) {
      if (sig.decl[i]->nargs == 1) {
        return pc_txf_composition(&sig, before_gc);
      }
    }
  }
  int projected = pc_txf_projection_input();
  if (!(projected ? pc_txf_projection_prepare() :
        pc_tf1_original ? pc_tf1_prepare() : pc_tff_fof_prepare(PC_TFF_ALL, 0, 0))) {
    pc_thf_trace("PCDBG erased TFF original signature refused\n");
    return 0;
  }
  // Authenticate every file leaf before registering any proof symbol.
  // Never combine leaves from different erasures of the problem.
  const PcStep *full_mismatch = pc_erased_source_mismatch(0);
  if (projected && full_mismatch) {
    pc_thf_trace("PCDBG TXF projection source refused: %s\n", full_mismatch->name);
    return 0;
  }
  if (pc_tf1_original && full_mismatch) {
    pc_thf_trace("PCDBG erased TF1 source refused: %s\n", full_mismatch->name);
    return 0;
  }
  const PcStep *mismatch = pc_tff_fof_reading(full_mismatch);
  // The search may have taken the quantifiers over short ranges apart.
  if (mismatch && !projected && !pc_tf1_original) {
    pc_tff_fof_ranged = 1;
    if (pc_tff_fof_prepare(PC_TFF_ALL, 0, 0) && !pc_tff_fof_reading(pc_erased_source_mismatch(0))) {
      pc_thf_trace("PCDBG erased TFF integer ranges\n");
      mismatch = NULL;
    }
    pc_tff_fof_ranged = 0;
  }
  if (mismatch) {
    if (mismatch != full_mismatch) {
      pc_thf_trace("PCDBG erased TFF source refused: %s (full input)\n", full_mismatch->name);
    }
    pc_thf_trace("PCDBG erased TFF source refused: %s\n", mismatch->name);
    return 0;
  }
  if (!(projected ? pc_txf_projection_signature() : pc_erased_signature())) {
    pc_thf_trace("PCDBG erased TFF original signature refused\n");
    return 0;
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  scope->erased_tff = 1;
  if (pc_nstep && !pc_tff_steps.n &&
      !strcmp(pc_steps[pc_nstep - 1].rule_name, "trivial_inequality_removal")) {
    return !full_mismatch && pc_erased_horn_replay(before_gc);
  }
  for (int i = 0; i < pc_nstep; i++) {
    PcStep *step = &pc_steps[i];
    if (!step->erased_record || !step->ftext || !pc_erased_spellings(step->ftext) ||
        !pc_tff_fof_name(step->name, 1) ||
        (step->rule != R_INPUT && !step->erased_normalization && step->role != PC_ROLE_PLAIN &&
         step->role != PC_ROLE_NEGCONJ)) {
      return 0;
    }
    if (step->exact_fof_file || step->erased_normalization || step->erased_long_name) {
      // An original with this role is an assumption, not a negated goal.
      if (step->erased_hypothesis || step->role == PC_ROLE_NEGCONJ) {
        step->role = PC_ROLE_AXIOM;
      }
      step->rule = R_INPUT;
      step->par_compound = 0;
      scope->authenticated[i] = 1u;
      scope->originals[i] = 1u;
    } else if (step->erased_theory_axiom) {
      if (!pc_erased_theory_axiom(step)) {
        pc_thf_trace("PCDBG erased TFF theory axiom refused: %s\n", step->name);
        return 0;
      }
      scope->authenticated[i] = 1u;
    } else if (step->exact_fof_definition) {
      if (!pc_erased_tag(step) && !pc_tx1_definition(step)) {
        pc_thf_trace("PCDBG erased TFF tag refused: %s\n", step->name);
        return 0;
      }
      scope->authenticated[i] = 1u;
    } else if (step->erased_theory) {
      step->par_compound = 0;
    }
  }
  return pc_erased_finish(before_gc);
}

static int pc_erased_finish(u64 before_gc) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  pc_index_steps();
  pc_sym_index_build();
  pc_pending_build();
  const char *why = "";
  int bad = -1;
  if (!pc_check_structure(&why, &bad) || pc_dangling || !pc_topo ||
      !pc_check_conj_premise(&why, &bad)) {
    pc_thf_trace("PCDBG erased TFF structure refused: %s\n", why);
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->erased_predicate || step->erased_fof_fold) {
      if (!(step->erased_predicate ? pc_erased_predicate(step) : pc_erased_fof_fold(step))) {
        pc_thf_trace("PCDBG erased TFF predicate fold refused: %s\n", step->name);
        return 0;
      }
      scope->authenticated[i] = 1u;
    }
  }
  int witnesses = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->ns_kind == PC_NS_SKOLEM) {
      witnesses += step->n_new_syms;
      if (witnesses > PC_ERASED_NEWSYMS || !pc_erased_witness(step)) {
        pc_thf_trace("PCDBG erased TFF Skolem tuple refused: %s\n", step->name);
        return 0;
      }
      scope->authenticated[i] = 1u;
    }
  }
  // The checked witness tuples are independent of every ground definition.
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->erased_definition) {
      if (!pc_erased_definition(step)) {
        pc_thf_trace("PCDBG erased TFF ground definition refused: %s\n", step->name);
        return 0;
      }
      scope->authenticated[i] = 1u;
    }
  }
  for (int i = 0; i < pc_nstep; i++) {
    if (pc_steps[i].erased_naming && !pc_erased_named_cnf(i)) {
      pc_thf_trace("PCDBG erased TFF named CNF refused: %s\n", pc_steps[i].name);
      return 0;
    }
  }
  return gc_count() == before_gc && pc_native_avatar_replay();
}
