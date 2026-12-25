enum {
  PC_TFF_FOF_MAX_DEPTH = 96,
  PC_TFF_FOF_INPUT_DEPTH = 256,
  PC_TFF_FOF_MAX_NODES = 8192,
  // Original declarations and axioms have a separate budget from proof steps.
  PC_TFF_FOF_MAX_INPUTS = 2048,
  PC_TFF_FOF_INPUT_NODES = 32768,
  PC_ERASED_ORIGINALS = 49152,
  PC_ERASED_NODES = 2097152,
  PC_TFF_FOF_MAX_ARITY = 16,
};

static u8 pc_tff_fof_normalized[PC_ERASED_ORIGINALS];
// Each original in the normal form of earlier versions.
static I10Input pc_tff_fof_earlier[PC_ERASED_ORIGINALS];
static u8       pc_tff_fof_earlier_normalized[PC_ERASED_ORIGINALS];

typedef struct {
  I10Name *bound[PC_TFF_MAX_BINDERS];
  int      nodes;
  int      erased;
} PcTffFofInput;

static int pc_tff_fof_real(void) {
  return g_te_used.n == 1 && i10_ss_has(&g_te_used_set, "$real");
}

static int pc_tff_fof_name(const char *name, int record) {
  return strlen(name) < PC_NAME && te_word(name, record) &&
         strncmp(name, "int_", 4u) != 0 && strncmp(name, "tag_", 4u) != 0 &&
         (!pc_tff_fof_real() || strncmp(name, "real_", 5u) != 0);
}

// The typed reader decodes escapes while the FOF reader retains them.
// Only admit original spellings that the two readers agree on.
static int pc_tff_original_name(const char *name, int record) {
  if (pc_tff_fof_name(name, record)) {
    return 1;
  }
  int dollar = name[0] == '$' && islower((unsigned char)name[1]) &&
               !i10_builtin_sort(name) && strcmp(name, "$true") && strcmp(name, "$false") &&
               !i10_tff_pred(name) && ta_op_ix(name) < 0;
  if ((!dollar && !isalpha((unsigned char)name[0])) || strlen(name) > 4096 ||
      strncmp(name, "int_", 4u) == 0 || strncmp(name, "tag_", 4u) == 0 ||
      strncmp(name, "ap2:", 4u) == 0 || pc_curry_reserved(name)) {
    return 0;
  }
  for (const char *p = name; *p; p++) {
    if (!i10_word_char(*p) && !strchr("[],:()*>$", *p) && !(record && *p == '-')) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_fof_sort(const char *name, int real) {
  return name != NULL && strcmp(name, "$rat") != 0 && (real || strcmp(name, "$real") != 0) &&
         te_sort_ok(name);
}

static int pc_tff_fof_term(PcTffFofInput *input, const I10Term *term, int n, int depth, int predicate) {
  if (depth >= (input->erased ? 640 : PC_TFF_FOF_INPUT_DEPTH) || input->nodes-- <= 0 ||
      term->fool != I10X_PLAIN || term->nargs > PC_TFF_FOF_MAX_ARITY) {
    return 0;
  }
  if (term->var != NULL) {
    if (predicate) {
      return 0;
    }
    for (int i = 0; i < n; i++) {
      if (term->var == input->bound[i]) {
        return 1;
      }
    }
    return 0;
  }
  if (term->fun == NULL || term->fun->pred != predicate) {
    return 0;
  }
  const char *name = term->fun->name->base;
  if (name[0] == '\x01') {
    TaNum value;
    return term->nargs == 0 && !term->fun->pred &&
           (pc_tff_integer(term, &value) || pc_tff_decimal(term, &value));
  }
  if (name[0] == '\x03') {
    switch (ta_op_ix(name + 1)) {
      case TA_QUOT: {
        TaNum a, b;
        if (term->nargs != 2 || !pc_tff_decimal(term->args[0], &a) ||
            !pc_tff_decimal(term->args[1], &b) || !b.n ||
            !ta_eval(TA_QUOT, TA_REAL, (TaNum[]){a, b}, &a)) {
          return 0;
        }
        break;
      }
      case TA_SUM:
      case TA_DIFF:
      case TA_NEG:
      case TA_PROD:
      case TA_LESS:
      case TA_LESSEQ:
      case TA_GREATER:
      case TA_GREATEREQ:
        break;
      default:
        return 0;
    }
  } else {
    const TeSym *symbol = te_sym_find(name);
    if (symbol == NULL || term->nargs != symbol->nargs) {
      return 0;
    }
  }
  for (int i = 0; i < term->nargs; i++) {
    if (!pc_tff_fof_term(input, term->args[i], n, depth + 1, 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_fof_form(PcTffFofInput *input, const I10Form *form, int n, int depth) {
  if (depth >= (input->erased ? 640 : PC_TFF_FOF_INPUT_DEPTH) || input->nodes-- <= 0) {
    return 0;
  }
  switch (form->kind) {
    case I10F_LIT: {
      const I10Atom *atom = form->lit->a;
      return pc_tff_fof_term(input, atom->l, n, depth + 1, !atom->eq) &&
             (!atom->eq || pc_tff_fof_term(input, atom->r, n, depth + 1, 0));
    }
    case I10F_ALL:
    case I10F_EX:
      if (form->vs.n == 0 || form->vs.n > PC_TFF_MAX_BINDERS - n) {
        return 0;
      }
      for (int i = 0; i < form->vs.n; i++) {
        I10Name *var = form->vs.v[i];
        if (!pc_tff_fof_sort(var->sort, 1)) {
          return 0;
        }
        for (int j = 0; j < i; j++) {
          if (strcmp(form->vs.v[j]->base, var->base) == 0) {
            return 0;
          }
        }
        input->bound[n++] = var;
      }
      break;
    case I10F_CONN:
      if (form->conn != I10C_IMPLIES && form->conn != I10C_FOLLOWS && form->conn != I10C_XOR) {
        return 0;
      }
      break;
    case I10F_NOT:
    case I10F_AND:
    case I10F_OR:
    case I10F_EQUIV:
      break;
    default:
      return 0;
  }
  for (int i = 0; i < form->n; i++) {
    if (!pc_tff_fof_form(input, form->k[i], n, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static void pc_tff_fof_reset_erasure(void) {
  g_i10_decls = (I10Vec){0};
  g_i10_inputs = (I10Vec){0};
  g_te_sym = (I10StrMap){0};
  g_te_syms = (I10Vec){0};
  g_te_sorts = (I10StrSet){0};
  g_te_names = (I10StrSet){0};
  g_te_used = (I10Vec){0};
  g_te_used_set = (I10StrSet){0};
  g_te_funs = (I10Vec){0};
  g_te_funs_set = (I10StrSet){0};
  g_te_bad = (I10Vec){0};
  g_te_bad_set = (I10StrSet){0};
  g_te_tag = (I10StrMap){0};
  g_te_tagfn = (I10Vec){0};
  g_te_guards = 0;
  g_te_native = 0;
  g_te_free_naked = 0;
  g_te_fof = (I10StrMap){0};
  g_te_fofname = (I10Vec){0};
  g_ta_code = (I10StrMap){0};
  g_ta_numix = (I10StrMap){0};
  g_ta_numv = (I10Vec){0};
  memset(g_ta_theory, 0, sizeof g_ta_theory);
  memset(g_ta_has, 0, sizeof g_ta_has);
  memset(g_ta_present, 0, sizeof g_ta_present);
  g_ta_present_set = (I10StrSet){0};
  memset(pc_tff_fof_normalized, 0, sizeof pc_tff_fof_normalized);
  memset(pc_tff_fof_earlier, 0, sizeof pc_tff_fof_earlier);
  memset(pc_tff_fof_earlier_normalized, 0, sizeof pc_tff_fof_earlier_normalized);
}

// A library may repeat a common declaration or axiom in several
// whole includes. Accept it once only when the complete text agrees.
// Within one include or the local file the identifier must stay unique.
typedef struct {
  I10StrMap first;
  int      *last;
  u8       *local;
} PcErasedRecords;

static int pc_erased_record(PcErasedRecords *seen, int i) {
  const PcTffRecord *r = pc_tff_inputs.v[i];
  int *slot = i10_sm_slot(&seen->first, r->name);
  if (!*slot) {
    *slot = i + 1;
    return 1;
  }
  int j = *slot - 1;
  const PcTffRecord *first = pc_tff_inputs.v[j];
  if (pc_tff_steps.n || !pc_prob_full_tff || (!r->decl && r->role != PC_ROLE_AXIOM) ||
      (!r->include_group && !first->include_group) || r->include_group == first->include_group ||
      !first->text || !r->text || strcmp(first->text, r->text)) {
    return -1;
  }
  if (!seen->last) {
    seen->last = i10_alloc((size_t)pc_tff_inputs.n * sizeof *seen->last);
    seen->local = i10_alloc((size_t)pc_tff_inputs.n * sizeof *seen->local);
  }
  if (r->include_group) {
    if (r->include_group == seen->last[j]) {
      return -1;
    }
    seen->last[j] = r->include_group;
  } else {
    if (seen->local[j]) {
      return -1;
    }
    seen->local[j] = 1u;
  }
  return 0;
}

// A plain TF0 symbol can have an int_ prefix without denoting an
// arithmetic operation. Keep every interpreted spelling reserved.
static int pc_erased_int_spelling(const char *s) {
  return !strncmp(s, "int_", 4) && te_word(s, 0) && islower((unsigned char)s[4]) &&
         !(s[4] == 'm' && isdigit((unsigned char)s[5])) &&
         strcmp(s, "int_sum") && strcmp(s, "int_neg") &&
         strcmp(s, "int_product") && strcmp(s, "int_less");
}

static int pc_tff_fof_collect(int *int_prefix, PcTffCheck *sorted) {
  PcErasedRecords names = {0};
  I10StrSet symbols = {0};
  int conjectures = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *record = pc_tff_inputs.v[i];
    int fresh = pc_erased_record(&names, i);
    // A sorted proof uses the original symbols directly. An int_ or tag_
    // prefix cannot alias a generated name because there is no erasure.
    int direct_name = sorted && te_word(record->name, 0) && strlen(record->name) < PC_NAME;
    if (record->source || (!direct_name && !pc_tff_original_name(record->name, 1)) || fresh < 0) {
      pc_thf_trace("PCDBG erased TFF record refused: %d %.144s\n", i, record->name);
      return 0;
    }
    if (!fresh) {
      continue;
    }
    if (sorted) {
      if (record->definition || (!record->decl && (record->role != PC_ROLE_AXIOM || record->hypothesis))) {
        return 0;
      }
      *i10_sm_slot(&sorted->originals, record->name) = i + 1;
    }
    i10_ss_add(&g_te_names, record->name);
    if (record->decl != NULL) {
      I10Decl *decl = record->decl;
      int opaque = !pc_tff_steps.n && pc_erased_int_spelling(decl->name);
      *int_prefix |= opaque;
      int direct_symbol = sorted && te_word(decl->name, 0) && strlen(decl->name) < PC_NAME;
      if ((!opaque && !direct_symbol && !pc_tff_original_name(decl->name, 0)) ||
          i10_ss_has(&symbols, decl->name) ||
          decl->ntv != 0 || decl->tarity != 0 || decl->nargs > PC_TFF_FOF_MAX_ARITY) {
        pc_thf_trace("PCDBG erased TFF declaration refused: %d %.144s\n", i, decl->name);
        return 0;
      }
      if (sorted) {
        *i10_sm_slot(&sorted->types, decl->name) = i + 1;
      }
      i10_ss_add(&symbols, decl->name);
      i10_push(&g_i10_decls, decl);
      continue;
    }
    int conjecture = record->role == PC_ROLE_CONJ;
    if (record->formula == NULL ||
        (conjecture ? ++conjectures > 1 : record->role != PC_ROLE_AXIOM &&
                                          record->role != PC_ROLE_NEGCONJ && !record->hypothesis)) {
      pc_thf_trace("PCDBG erased TFF role refused: %d %.144s\n", i, record->name);
      return 0;
    }
    I10Input *in = i10_alloc(sizeof *in);
    const char *role = conjecture ? "conjecture" : record->hypothesis ? "hypothesis" :
                       record->role == PC_ROLE_NEGCONJ ? "negated_conjecture" : "axiom";
    *in = (I10Input){.tag = record->name, .role = role, .conj = conjecture, .f = record->formula};
    i10_push(&g_i10_inputs, in);
  }
  return g_i10_inputs.n != 0;
}

// Multiple arithmetic sorts can occur in an erased refutation without
// a single theory step. Treat their printed operations as uninterpreted
// functions, with separate names from the original declarations.
static int pc_tff_mixed_real(void) {
  return g_te_used.n > 1 && i10_ss_has(&g_te_used_set, "$real");
}

static int pc_tff_first_order_only(void) {
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *s = &pc_steps[i];
    if (s->erased_theory || s->erased_theory_axiom || s->erased_normalization ||
        !(s->exact_fof_file || !strcmp(s->rule_name, "negated_conjecture") ||
          !strcmp(s->rule_name, "nnf_transformation") || !strcmp(s->rule_name, "skolemisation") ||
          !strcmp(s->rule_name, "cnf_transformation") || !strcmp(s->rule_name, "demodulation") ||
          !strcmp(s->rule_name, "resolution"))) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_check_signature(int real, PcTffCheck *sorted) {
  int erased = !pc_tff_steps.n && pc_prob_full_tff && pc_nstep;
  int wide = erased || pc_tf0_ground_profile();
  int records = wide ? PC_ERASED_ORIGINALS : PC_TFF_FOF_MAX_INPUTS;
  int nodes = wide ? PC_ERASED_NODES : PC_TFF_FOF_INPUT_NODES;
  if (pc_tff_inputs.n == 0 || pc_tff_inputs.n > records) {
    pc_thf_trace("PCDBG erased TFF input record limit: %d\n", pc_tff_inputs.n);
    return 0;
  }
  pc_tff_fof_reset_erasure();
  int int_prefix = 0;
  if (!pc_tff_fof_collect(&int_prefix, sorted)) {
    return 0;
  }
  te_declare();
  for (int i = 0; i < g_i10_decls.n; i++) {
    const I10Decl *decl = g_i10_decls.v[i];
    if (decl->is_sort) {
      continue;
    }
    if (strcmp(decl->res, "$o") != 0 && !pc_tff_fof_sort(decl->res, real)) {
      return 0;
    }
    for (int j = 0; j < decl->nargs; j++) {
      if (!pc_tff_fof_sort(decl->args[j], real)) {
        return 0;
      }
    }
  }
  PcTffFofInput input = {.nodes = nodes, .erased = wide};
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    if (!pc_tff_fof_form(&input, in->f, 0, 0)) {
      if (input.nodes < 0) {
        pc_thf_trace("PCDBG erased TFF input node limit: %s\n", in->tag);
      } else {
        pc_thf_trace("PCDBG erased TFF syntax refused: %d %.144s\n", i, in->tag);
      }
      return 0;
    }
    te_check_form(in->f);
  }
  if (sorted) {
    return i10_ss_has(&g_te_used_set, "$int");
  }
  if (int_prefix && (i10_ss_has(&g_te_used_set, "$int") || i10_ss_has(&g_te_used_set, "$real"))) {
    return 0;
  }
  if (erased && pc_tff_mixed_real()) {
    if (!real || !pc_tff_first_order_only()) {
      return 0;
    }
    for (int i = 0; i < pc_tff_inputs.n; i++) {
      const PcTffRecord *r = pc_tff_inputs.v[i];
      if (!strncmp(r->name, "real_", 5) || (r->decl && !strncmp(r->decl->name, "real_", 5))) {
        return 0;
      }
    }
  } else if (i10_ss_has(&g_te_used_set, "$real")) {
    if (!real || !pc_tff_fof_real()) {
      return 0;
    }
    // Real arithmetic laws range over the entire erased domain. Reserve
    // their printed names even for unused declarations and quoted names.
    for (int i = 0; i < pc_tff_inputs.n; i++) {
      const PcTffRecord *record = pc_tff_inputs.v[i];
      const I10Decl *decl = record->decl;
      if (strncmp(record->name, "real_", 5u) == 0) {
        return 0;
      }
      if (!decl) {
        continue;
      }
      if (decl->is_sort || strncmp(decl->name, "real_", 5u) == 0 ||
          (strcmp(decl->res, "$o") != 0 && strcmp(decl->res, "$real") != 0)) {
        return 0;
      }
      for (int j = 0; j < decl->nargs; j++) {
        if (strcmp(decl->args[j], "$real") != 0) {
          return 0;
        }
      }
    }
  }
  pc_thf_trace("PCDBG erased TFF checked inputs=%d nodes=%d\n", pc_tff_inputs.n,
               nodes - input.nodes);
  return 1;
}

static int pc_tff_typecheck_fof(int real) {
  return pc_tff_check_signature(real, NULL);
}

static int pc_tff_typecheck_originals(void) {
  return pc_tff_typecheck_fof(0);
}

// Premise selection before erasure can remove the only formula that
// requires a sort tag. Keep all declarations and reserved names, and
// compute one tag assignment for the complete set of cited inputs.
enum { PC_TFF_ALL_GOALS = -3, PC_TFF_EXISTS_ALL = -2, PC_TFF_CITED = -1, PC_TFF_ALL = 0 }; // Positive values are SInE depths.

static int pc_tff_fof_select(int mode) {
  I10StrSet cited = {0};
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->exact_fof_file || step->erased_normalization || step->erased_long_name) {
      i10_ss_add(&cited, step->erased_long_name ? step->erased_long_name : step->src_name);
    }
  }
  int guess = mode == PC_TFF_EXISTS_ALL;
  int all = mode == PC_TFF_ALL_GOALS;
  const AtpSineOptions sine = {.tolerance = all ? 2.2f : 1.0f,
                               .depth = all ? 1u : mode > 0 ? (u32)mode : 0u,
                               .generality = guess ? 4u : 0u};
  FofRelevance relevance = {.sine = &sine, .gtgl = 1u,
                            .gtg = all ? FOF_GTG_ALL : guess ? FOF_GTG_EXISTS_ALL : FOF_GTG_OFF};
  const u8 *selected = mode == PC_TFF_CITED ? NULL : tff_select_relevance(relevance);
  int kept = 0;
  for (int i = 0; i < g_i10_inputs.n; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    int required = i10_ss_has(&cited, in->tag);
    if (required && selected && !selected[i]) {
      return 0;
    }
    if (selected ? selected[i] : required) {
      g_i10_inputs.v[kept++] = g_i10_inputs.v[i];
    }
  }
  if (!kept || kept == g_i10_inputs.n) {
    return 0;
  }
  const char *method = all ? "all goals" : guess ? "SInE exists_all" : selected ? "SInE" : "cited";
  pc_thf_trace("PCDBG erased TFF %s inputs=%d of %d\n", method, kept, g_i10_inputs.n);
  g_i10_inputs.n = kept;
  g_te_used = (I10Vec){0};
  g_te_used_set = (I10StrSet){0};
  g_te_funs = (I10Vec){0};
  g_te_funs_set = (I10StrSet){0};
  for (int i = 0; i < kept; i++) {
    const I10Input *in = g_i10_inputs.v[i];
    te_check_form(in->f);
  }
  return 1;
}

// The rewritten original in under the normal form asked for: 1 when that
// changes it.
static int pc_tff_fof_normal(I10Input *in, int by_sign) {
  I10Form *rewritten = in->f;
  g_tn_numeral_by_sign = by_sign;
  int changed = tn_normalize(in);
  g_tn_numeral_by_sign = 0;
  if (changed && !in->conj && i10_is_true(in->f)) {
    if (!i10_is_true(tf_fold(tn_ac_form(rewritten)))) {
      in->f = rewritten;
    }
    return 0;
  }
  return changed;
}

// Whether the original is read without its quantifiers over short integer
// ranges, as te_run reads it (tff_ranges.c).
static int pc_tff_fof_ranged = 0;

static int pc_tff_fof_prepare(int mode, int int_bijection, int simple) {
  if (!pc_tff_typecheck_fof(1)) {
    return 0;
  }
  if (mode != PC_TFF_ALL && !pc_tff_fof_select(mode)) {
    return 0;
  }
  int arithmetic = i10_ss_has(&g_te_used_set, "$int") || pc_tff_fof_real();
  int n = g_i10_inputs.n;
  I10Form **written = i10_alloc((size_t)(n + 1) * sizeof *written);
  for (int i = 0; i < n; i++) {
    written[i] = ((const I10Input *)g_i10_inputs.v[i])->f;
  }
  if (pc_tff_fof_ranged) {
    tr_apply();
  }
  for (int i = 0; i < n; i++) {
    I10Input *in = g_i10_inputs.v[i];
    u8 ranged = in->f != written[i];
    in->f = ta_rw(in->f);
    pc_tff_fof_earlier[i] = *in;
    pc_tff_fof_earlier_normalized[i] = ranged;
    pc_tff_fof_normalized[i] = ranged;
    if (arithmetic && !simple) {
      pc_tff_fof_earlier_normalized[i] |= (u8)pc_tff_fof_normal(&pc_tff_fof_earlier[i], 1);
      pc_tff_fof_normalized[i] |= (u8)pc_tff_fof_normal(in, 0);
    }
    ta_scan_form(in->f);
  }
  if (g_te_used.n > 1) {
    TeWalk walk = {0};
    for (int i = 0; i < g_i10_inputs.n; i++) {
      const I10Input *in = g_i10_inputs.v[i];
      if (!ta_const(in->f)) {
        walk.neg = in->conj;
        te_walk(&walk, in->f);
      }
    }
  }
  if (g_te_free_naked) {
    return 0;
  }
  if (int_bijection) {
    int removed = te_int_bijections(int_bijection);
    if (!removed) {
      return 0;
    }
    if (int_bijection == 3) {
      pc_thf_trace("PCDBG erased TFF infinite sorts=%d\n", removed);
    } else {
      pc_thf_trace("PCDBG erased TFF integer bijections=%d\n", removed);
    }
  }
  te_allocate_tags();
  for (int i = 0; i < g_te_bad.n; i++) {
    pc_thf_trace("PCDBG erased TFF sort=%s tag=%s\n", (const char *)g_te_bad.v[i],
                 (const char *)g_te_tagfn.v[i]);
  }
  return 1;
}
