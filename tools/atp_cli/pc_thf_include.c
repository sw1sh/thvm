enum { PC_THF_INCLUDES = 4, PC_THF_MACRO_WORK = 32768,
       PC_THF_LARGE_SET_MACRO_WORK = 65536, PC_THF_LARGE_SET_MACROS = 144,
       PC_THF_LARGE_SET_RECORDS = 288 };
_Static_assert(PC_THF_LARGE_SET_MACROS <= 256, "THF macro indices fit in a byte");

static int pc_thf_include_piece(const char *text) {
  for (const char *p = text; *p != '\0'; p++) {
    if (isspace((unsigned char)*p)) {
      continue;
    }
    if (*p == '%') {
      p = strchr(p, '\n');
      if (p == NULL) {
        return 1;
      }
      continue;
    }
    if (p[0] == '/' && p[1] == '*') {
      p = strstr(p + 2, "*/");
      if (p == NULL) {
        return 0;
      }
      p++;
      continue;
    }
    if (strncmp(p, "thf", 3u) != 0 || *tp_skip_blank(p + 3) != '(' ||
        (p = tp_record_end(p)) == NULL) {
      return 0;
    }
  }
  return 1;
}

// Only a leading list of whole includes followed by THF records is in
// this profile. The indexed reader rejects any nested or mixed record.
static int pc_thf_include_text(const char *text, const char *path, char *out, int *recognized) {
  TpInclude includes[PC_THF_INCLUDES];
  int count = 0;
  int whole = 1;
  const char *body = tp_skip_blank(text);
  while (tp_is_include(body)) {
    if (count == PC_THF_INCLUDES) {
      return 0;
    }
    TpInclude *inc = &includes[count++];
    const char *end = tp_include_parse(body, inc);
    if (end == NULL) {
      return 0;
    }
    whole &= !inc->sel;
    tp_include_free(inc);
    if (*end != '.') {
      return 0;
    }
    body = tp_skip_blank(end + 1);
  }
  if (count == 0 || strncmp(body, "thf", 3u) != 0 || *tp_skip_blank(body + 3) != '(') {
    return 0;
  }
  *recognized = 1;
  if (!whole) {
    return 0;
  }
  size_t used = 0u;
  for (int i = 0; i < count; i++) {
    if (used == TH_ORIGINAL_MAX_BYTES) {
      return 0;
    }
    size_t length = 0u;
    char *file = tp_resolve_include_limited(path, includes[i].file, &length,
                                          TH_ORIGINAL_MAX_BYTES - used - 1u);
    if (file == NULL || memchr(file, '\0', length) != NULL || !pc_thf_include_piece(file)) {
      free(file);
      return 0;
    }
    memcpy(out + used, file, length);
    free(file);
    used += length;
    out[used++] = '\n';
  }
  size_t length = strlen(body);
  if (length > TH_ORIGINAL_MAX_BYTES - used || !pc_thf_include_piece(body)) {
    return 0;
  }
  memcpy(out + used, body, length + 1u);
  return 1;
}

typedef struct {
  const ThOriginal *defs[PC_THF_LARGE_SET_MACROS];
  u8                active[PC_THF_LARGE_SET_MACROS];
  u8                seen[PC_THF_LARGE_SET_MACROS];
  u8                order[PC_THF_LARGE_SET_MACROS];
  int               count;
  int               used;
  int               remaining;
  int               depth_limit;
  int               work_limit;
  int               predicate_arguments;
} PcThfMacro;

typedef struct {
  const char *names[PC_THF_BIND_ARITY];
  u32         labels[PC_THF_BIND_ARITY];
  u32         arities[PC_THF_BIND_ARITY];
  int         count;
} PcThfLeading;

static int pc_thf_macro_index(const PcThfMacro *ctx, const ThConst *symbol) {
  for (int i = 0; i < ctx->count; i++) {
    if (ctx->defs[i]->formula->a->c == symbol) {
      return i;
    }
  }
  return -1;
}

static ThTm *pc_thf_macro_expand(PcThfMacro *ctx, ThTm *t, int depth) {
  if (depth >= ctx->depth_limit || ctx->remaining-- <= 0) {
    return NULL;
  }
  if (t->k == THK_CONST) {
    int i = pc_thf_macro_index(ctx, t->c);
    if (i < 0) {
      return t;
    }
    if (ctx->active[i]) {
      return NULL;
    }
    if (!ctx->seen[i]) {
      ctx->seen[i] = 1u;
      ctx->order[ctx->used++] = (u8)i;
    }
    ctx->active[i] = 1u;
    ThTm *body = pc_thf_macro_expand(ctx, ctx->defs[i]->formula->b, depth + 1);
    ctx->active[i] = 0u;
    return body;
  }
  if (t->a == NULL) {
    return t;
  }
  ThTm *a = pc_thf_macro_expand(ctx, t->a, depth + 1);
  ThTm *b = t->b == NULL ? NULL : pc_thf_macro_expand(ctx, t->b, depth + 1);
  return (a == NULL || (t->b != NULL && b == NULL)) ? NULL : th_copy(t, a, b);
}

static int pc_thf_macro_truth(const ThTm *t) {
  return t->k == THK_TRUE ? 1 : t->k == THK_FALSE ? 0 : -1;
}

static ThTm *pc_thf_macro_not(ThTm *a) {
  int value = pc_thf_macro_truth(a);
  return value < 0 ? th_not(a) : th_bool(value ? THK_FALSE : THK_TRUE, NULL, NULL, 0);
}

static ThTm *pc_thf_macro_connective(int op, ThTm *a, ThTm *b) {
  int av = pc_thf_macro_truth(a), bv = pc_thf_macro_truth(b);
  if (av >= 0 || bv >= 0) {
    switch (op) {
      case THC_AND:
        return av == 0 ? a : bv == 0 ? b : av == 1 ? b : a;
      case THC_OR:
        return av == 1 ? a : bv == 1 ? b : av == 0 ? b : a;
      case THC_IMP:
        return av == 0 ? th_bool(THK_TRUE, NULL, NULL, 0) :
               av == 1 || bv == 1 ? b : pc_thf_macro_not(a);
      case THC_IFF:
        return av == 1 ? b : bv == 1 ? a : pc_thf_macro_not(av == 0 ? b : a);
      default:
        break;
    }
  }
  return th_binop(op, a, b);
}

static ThTm *pc_thf_macro_normalize(PcThfMacro *ctx, ThTm *t, int depth) {
  if (depth >= ctx->depth_limit || ctx->remaining-- <= 0 || g_th_nodes > ctx->work_limit) {
    return NULL;
  }
  if (t->a == NULL) {
    return t;
  }
  const int quantified = t->k == THK_ALL || t->k == THK_EX;
  if (ctx->predicate_arguments && quantified && t->v->ty == g_th_o) {
    ThTm *branches[2];
    for (int j = 0; j < 2; j++) {
      ThTm *value = th_bool(j ? THK_TRUE : THK_FALSE, NULL, NULL, 0);
      ThEnv env = {t->v, value, NULL};
      branches[j] = pc_thf_macro_normalize(ctx, th_subst(t->a, &env), depth + 1);
      if (branches[j] == NULL) {
        return NULL;
      }
    }
    return pc_thf_macro_connective(t->k == THK_ALL ? THC_AND : THC_OR, branches[0], branches[1]);
  }
  ThTm *a = pc_thf_macro_normalize(ctx, t->a, depth + 1);
  ThTm *b = t->b == NULL ? NULL : pc_thf_macro_normalize(ctx, t->b, depth + 1);
  if (a == NULL || (t->b != NULL && b == NULL)) {
    return NULL;
  }
  if (t->k == THK_APP && a->k == THK_LAM) {
    ThEnv env = {a->v, b, NULL};
    return pc_thf_macro_normalize(ctx, th_subst(a->a, &env), depth + 1);
  }
  if (t->k == THK_LAM && a->k == THK_APP && a->b->k == THK_VAR &&
      a->b->v == t->v && !th_occurs(a->a, t->v)) {
    return a->a;
  }
  if (ctx->predicate_arguments) {
    if (t->k == THK_BIN) {
      return pc_thf_macro_connective(t->op, a, b);
    }
    if (t->k == THK_NOT) {
      return pc_thf_macro_not(a);
    }
    if (quantified && pc_thf_macro_truth(a) >= 0) {
      return a;
    }
  }
  return th_copy(t, a, b);
}

static int pc_thf_macro_citations(const PcThfMacro *ctx, const char *s, int conjecture,
                                  PcThfLeading *leading) {
  if (s == NULL) {
    return ctx->used == 0;
  }
  if (strlen(s) > TH_ORIGINAL_MAX_BYTES) {
    return 0;
  }
  PcGt *info = pc_gt_parse(&s, 0);
  int ok = 0;
  const int unfolded = ctx->used != 0;
  if (info == NULL || *pc_gt_ws(s) != '\0' || info->lossy || !info->is_list ||
      info->nkid == 0 || info->nkid < unfolded || info->nkid > unfolded + conjecture) {
    goto done;
  }
  if (unfolded) {
    const PcGt *call = info->kid[0];
    if (call->lossy || call->is_list || call->nkid != 1 ||
        strcmp(call->functor, "definition_unfolding") != 0) {
      goto done;
    }
    const PcGt *list = call->kid[0];
    if (!list->is_list || list->lossy || list->nkid != ctx->used) {
      goto done;
    }
    for (int i = 0; i < ctx->used; i++) {
      if (!pc_gt_thf_atom(list->kid[i], ctx->defs[ctx->order[i]]->tag)) {
        goto done;
      }
    }
  }
  if (info->nkid > unfolded) {
    const PcGt *call = info->kid[unfolded];
    if (call->lossy || call->is_list || call->nkid != 2 ||
        strcmp(call->functor, "new_symbols") != 0 || !pc_gt_thf_atom(call->kid[0], "skolem")) {
      goto done;
    }
    const PcGt *list = call->kid[1];
    if (!list->is_list || list->lossy || list->nkid == 0 || list->nkid > PC_THF_BIND_ARITY) {
      goto done;
    }
    for (int i = 0; i < list->nkid; i++) {
      const PcGt *atom = list->kid[i];
      if (!pc_gt_thf_atom(atom, NULL) || !te_word(atom->functor, 0) ||
          i10_ss_has(&g_th_names, atom->functor) || pc_curry_reserved(atom->functor)) {
        goto done;
      }
      u32 label = pc_lookup(atom->functor);
      if (label == PC_NOT_FOUND) {
        goto done;
      }
      for (int j = 0; j < i; j++) {
        if (leading->labels[j] == label) {
          goto done;
        }
      }
      leading->names[i] = i10_strn(atom->functor, strlen(atom->functor));
      leading->labels[i] = label;
    }
    leading->count = list->nkid;
  }
  ok = 1;
done:
  pc_gt_free(info);
  return ok;
}

static ThTm *pc_thf_leading_predicates(ThTm *formula, PcThfLeading *leading) {
  for (int i = 0; i < leading->count; i++) {
    if (formula->k != THK_ALL || !formula->v->ty->fun || g_th_nodes > PC_THF_MACRO_WORK) {
      return NULL;
    }
    const ThTy *result = formula->v->ty;
    u32 arity = 0u;
    while (result->fun) {
      if (result->dom->fun || result->dom == g_th_o || ++arity > PC_THF_BIND_ARITY) {
        return NULL;
      }
      result = result->cod;
    }
    if (result != g_th_o) {
      return NULL;
    }
    leading->arities[i] = arity;
    ThConst *symbol = i10_alloc(sizeof(ThConst));
    *symbol = (ThConst){.name = leading->names[i], .ty = formula->v->ty, .minar = (int)arity};
    ThEnv env = {formula->v, th_const_tm(symbol), NULL};
    formula = th_subst(formula->a, &env);
  }
  return formula;
}

#include "pc_thf_applicative.c"
#include "pc_thf_bool_signature.c"

static int pc_thf_large_set_input(const ThOriginalIndex *index) {
  return index->count > TH_ORIGINAL_INCLUDED_RECORDS && index->count <= PC_THF_LARGE_SET_RECORDS &&
         pc_lookup("app_i_i_o") != PC_NOT_FOUND && pc_lookup("app_i_o") != PC_NOT_FOUND &&
         pc_lookup("tag_i") != PC_NOT_FOUND && pc_lookup("tt") != PC_NOT_FOUND &&
         pc_lookup("ff") != PC_NOT_FOUND && pc_lookup("lam1") != PC_NOT_FOUND;
}

static int pc_thf_include_bindings(const ThOriginalIndex *index) {
  const int large_set = pc_thf_large_set_input(index);
  if ((!large_set && index->count > TH_ORIGINAL_INCLUDED_RECORDS) ||
      pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped != 0) {
    return 0;
  }
  int work = large_set ? PC_THF_LARGE_SET_MACRO_WORK : PC_THF_MACRO_WORK;
  PcThfMacro ctx = {.remaining = work, .work_limit = work,
                    .depth_limit = large_set ? PC_THF_LARGE_SET_DEPTH : PC_THF_BIND_DEPTH};
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *record = &index->records[i];
    if (strcmp(record->role, "definition") == 0) {
      const ThTm *eq = record->formula;
      if (eq == NULL || eq->k != THK_EQ || eq->a->k != THK_CONST || eq->a->ty != eq->b->ty ||
          ctx.count == PC_THF_LARGE_SET_MACROS || pc_thf_macro_index(&ctx, eq->a->c) >= 0) {
        return 0;
      }
      ctx.defs[ctx.count++] = record;
    }
  }
  ThOriginalIndex signature = {0};
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *record = &index->records[i];
    if (record->constant != NULL && pc_lookup(record->constant->name) != PC_NOT_FOUND) {
      if (pc_thf_macro_index(&ctx, record->constant) >= 0) {
        return 0;
      }
      signature.records[signature.count++] = *record;
    }
  }
  PcThfBindingProfile profile = {.tag_lab = PC_NOT_FOUND, .app_lab = PC_NOT_FOUND,
                                .first_order = 1, .equality_free = 1, .large_set = large_set};
  int bool_work = PC_THF_MACRO_WORK;
  if (large_set) {
    if (!pc_thf_set_arguments(&signature, &profile)) {
      return 0;
    }
  } else if (!pc_thf_source_signature(&signature, &profile)) {
    if (pc_thf_bool_signature(&signature, &profile, &bool_work)) {
      if (!pc_thf_bool_tag(index, &profile)) {
        return 0;
      }
    } else if (!pc_thf_predicate_arguments(&signature, &profile) &&
               !pc_thf_set_arguments(&signature, &profile)) {
      return 0;
    }
  }
  const int tagged_bool = profile.bool_work != NULL && profile.tagged != NULL;
  const int tagged_set = profile.tagged_set;
  ctx.predicate_arguments = profile.predicate_tag != 0u || tagged_set;

  u8 originals[PC_THF_HELPER_STEPS] = {0};
  PcThfLeading leading = {0};
  const ThTm *leading_goal = NULL;
  int abstraction = -1;
  int leading_owner = -1;
  int conjectures = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->rule != R_INPUT) {
      continue;
    }
    if (step->exact_avatar_definition && step->src_file[0] == '\0') {
      continue;
    }
    if (step->exact_fof_definition && step->src_file[0] == '\0') {
      if (tagged_bool && step->n_new_syms == 1 && step->new_syms[0] != NULL &&
          pc_lookup(step->new_syms[0]) == profile.tag_lab) {
        continue;
      }
      if (abstraction >= 0) {
        return 0;
      }
      abstraction = i;
      continue;
    }
    if ((!step->exact_fof_file && !step->thf_info) || step->open_fof ||
        (step->role != PC_ROLE_CONJ && step->role != PC_ROLE_AXIOM) ||
        strcmp(step->src_file, pc_prob_directive) != 0) {
      return 0;
    }
    const ThOriginal *source = NULL;
    for (int j = 0; j < index->count; j++) {
      if (strcmp(index->records[j].tag, step->src_name) == 0) {
        source = &index->records[j];
        break;
      }
    }
    int conjecture = step->role == PC_ROLE_CONJ;
    if (source == NULL || source->formula == NULL ||
        strcmp(source->role, conjecture ? "conjecture" : "axiom") != 0) {
      return 0;
    }
    memset(ctx.seen, 0, sizeof ctx.seen);
    ctx.used = 0;
    ThTm *expanded = pc_thf_macro_expand(&ctx, source->formula, 0);
    PcThfLeading claim = {0};
    if (expanded == NULL || !pc_thf_macro_citations(&ctx, step->thf_info, conjecture, &claim)) {
      pc_thf_trace("PCDBG THF included source citations refused: %s\n", source->tag);
      return 0;
    }
    ThOriginal leaf = *source;
    leaf.formula = pc_thf_macro_normalize(&ctx, expanded, 0);
    if (leaf.formula != NULL && claim.count != 0) {
      if (ctx.predicate_arguments) {
        return 0;
      }
      leaf.formula = pc_thf_leading_predicates(leaf.formula, &claim);
      leading = claim;
      leading_goal = leaf.formula;
      leading_owner = i;
    }
    u32 mode = profile.bool_work != NULL ? PC_THF_DIRECT_BOOL :
               ctx.predicate_arguments ? PC_THF_DIRECT_APP | PC_THF_DIRECT_PREDICATE : 0u;
    if (tagged_set) {
      mode |= PC_THF_DIRECT_SET;
    }
    if (large_set) {
      mode |= PC_THF_DIRECT_LARGE_SET;
    }
    int leading_carrier = claim.count != 0 && g_th_recs.n == 1 && signature.count == 0 &&
                          !pc_thf_first_order_tree(leaf.formula, 0);
    if (leaf.formula == NULL ||
        !(mode ? pc_thf_direct_tree(leaf.formula, profile.app_domain, mode, 0) :
          leading_carrier ? pc_thf_leading_application(&profile, leaf.formula) :
                            pc_thf_application_leaf(&profile, leaf.formula)) ||
        !pc_thf_bind_leaf(&profile, &leaf, step->formula, conjecture)) {
      pc_thf_trace("PCDBG THF included source binding refused: %s\n", source->tag);
      return 0;
    }
    originals[i] = 1u;
    conjectures += conjecture;
  }
  u32 value = PC_NOT_FOUND;
  if (abstraction >= 0) {
    if (large_set) {
      return 0;
    }
    value = pc_thf_abstraction(&profile, &leading, leading_goal, abstraction);
    if (value == PC_NOT_FOUND) {
      pc_thf_trace("PCDBG THF abstraction refused: %s\n", pc_steps[abstraction].name);
      return 0;
    }
  }
  u8 authenticated[PC_THF_HELPER_STEPS];
  memcpy(authenticated, originals, sizeof authenticated);
  if (conjectures != 1 || (tagged_bool &&
      !pc_thf_preflight_tag_helpers(&signature, &profile, authenticated)) ||
      !pc_thf_avatar_prepare(&signature, &profile, PC_NOT_FOUND, PC_NOT_FOUND,
                             originals, authenticated)) {
    return 0;
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  int bool_values = profile.bool_work != NULL || large_set ? 2 : 0;
  int set_symbols = tagged_set ? large_set ? 2 : 3 : 0;
  if (scope->count + leading.count + (abstraction >= 0) + bool_values +
      (profile.predicate_tag != 0u) + set_symbols > PC_AVATAR_SYMBOLS) {
    scope->count = 0;
    return 0;
  }
  for (int j = 0; j < bool_values; j++) {
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){profile.bool_labels[j], 0u, 0};
  }
  if (profile.bool_work != NULL) {
    pc_thf_trace("PCDBG THF Boolean predicate arguments authenticated\n");
  }
  if (profile.predicate_tag != 0u) {
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){profile.predicate_tag, 1u, 0};
    pc_thf_trace("PCDBG THF %s authenticated\n",
                 ctx.predicate_arguments ? "predicate arguments" : "predicate carrier");
  }
  if (tagged_set) {
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){profile.relation_apply[0], 2u, 0};
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){profile.constant_predicate, large_set ? 0u : 1u, 0};
    if (!large_set) {
      scope->symbols[scope->count++] = (PcThfAvatarSymbol){profile.false_value, 0u, 0};
    }
    pc_thf_trace("PCDBG THF tagged set source authenticated\n");
  }
  scope->included_source = 1;
  scope->tagged_bool = tagged_bool;
  scope->tagged_set = tagged_set;
  scope->large_set = large_set;
  scope->predicate_tag = profile.predicate_tag;
  scope->leading_owner = leading_owner;
  scope->nleading = leading.count;
  scope->has_application = profile.app_domain != NULL;
  scope->application_label = profile.app_lab;
  if (abstraction >= 0) {
    scope->abstraction_owner = abstraction + 1;
    scope->abstraction_value = value;
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){value, 0u, 0};
  }
  for (int i = 0; i < leading.count; i++) {
    if (pc_thf_avatar_symbol(leading.labels[i]) != NULL) {
      pc_thf_trace("PCDBG THF leading predicate name refused: %s\n", leading.names[i]);
      scope->count = 0;
      return 0;
    }
    scope->leading_labels[i] = leading.labels[i];
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){leading.labels[i], leading.arities[i], 1};
  }
  for (int i = 0; i < pc_nstep; i++) {
    if (originals[i]) {
      pc_steps[i].erased_record = 1u;
    }
  }
  return 1;
}
