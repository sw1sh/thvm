static void pc_thf_trace(const char *format, ...) {
  if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
  }
}

#include "pc_thf_bind.c"
#include "pc_thf_unfold.c"
#include "pc_thf_eq_helper.c"
#include "pc_thf_tag_helper.c"
#include "pc_thf_avatar.c"
#include "pc_thf_predicate_helpers.c"

static u32 pc_thf_preflight_comprehension(const PcThfBindingProfile *profile, int negation,
                                           u8 *authenticated) {
  const char *kind = negation ? "negation" : "equality";
  const char *name = i10_fmt("%s_%s_o", negation ? "not" : "eq", profile->suffix);
  if (i10_ss_has(&g_th_names, name)) {
    pc_thf_trace("PCDBG THF %s helper refused: original name collision\n", kind);
    return PC_NOT_FOUND;
  }
  const u32 constructor = pc_lookup(name);
  if (constructor == PC_NOT_FOUND || profile->tag_lab == PC_NOT_FOUND ||
      profile->app_lab == PC_NOT_FOUND || pc_nskipped != 0 || pc_nstep > PC_THF_HELPER_STEPS) {
    pc_thf_trace("PCDBG THF %s helper refused: unsupported proof signature or bounds\n", kind);
    return PC_NOT_FOUND;
  }

  int remaining = PC_THF_HELPER_NODES;
  const PcStep *owner = NULL;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (!pc_thf_reserved_tree(profile, constructor, step->formula, 1, 0, &remaining)) {
      pc_thf_trace("PCDBG THF %s helper refused: reserved symbol or proof bounds\n", kind);
      return PC_NOT_FOUND;
    }
    for (int j = 0; j < step->n_new_syms; j++) {
      if (step->new_syms[j] == NULL) {
        pc_thf_trace("PCDBG THF %s helper refused: unread symbol claim\n", kind);
        return PC_NOT_FOUND;
      }
      const u32 declared = pc_lookup(step->new_syms[j]);
      if (declared == profile->app_lab ||
          (declared == profile->tag_lab &&
           (!step->exact_fof_definition || step->role != PC_ROLE_AXIOM))) {
        pc_thf_trace("PCDBG THF %s helper refused: conflicting reserved claim\n", kind);
        return PC_NOT_FOUND;
      }
      if (declared == constructor) {
        if (owner != NULL) {
          pc_thf_trace("PCDBG THF %s helper refused: duplicate constructor claim\n", kind);
          return PC_NOT_FOUND;
        }
        owner = step;
      }
    }
  }
  if (owner == NULL || !owner->exact_fof_definition || owner->open_fof ||
      owner->role != PC_ROLE_AXIOM) {
    pc_thf_trace("PCDBG THF %s helper refused: constructor attribution or shape\n", kind);
    return PC_NOT_FOUND;
  }
  int shape = negation ? pc_thf_negation_helper_shape(profile, constructor, owner->formula)
                       : pc_thf_eq_helper_shape(profile, constructor, owner->formula);
  if (!shape) {
    pc_thf_trace("PCDBG THF %s helper refused: constructor attribution or shape\n", kind);
    return PC_NOT_FOUND;
  }
  pc_thf_trace("PCDBG THF %s helper shape matched: %s\n", kind, owner->name);
  authenticated[owner - pc_steps] = 1u;
  return constructor;
}

// A product of the inhabited first-order sorts and the one predicate
// domain supplies total projections for every declared symbol. Do not
// admit function-valued results or domain types outside that model.
static int pc_thf_source_signature(const ThOriginalIndex *index,
                                    const PcThfBindingProfile *profile) {
  for (int i = 0; i < index->count; i++) {
    const ThConst *symbol = index->records[i].constant;
    if (symbol == NULL) {
      continue;
    }
    if (pc_curry_reserved(symbol->name)) {
      return 0;
    }
    const ThTy *type = symbol->ty;
    u32 arity = 0u;
    for (; type->fun; type = type->cod) {
      const ThTy *argument = type->dom;
      if (++arity > PC_THF_BIND_ARITY || argument == g_th_o ||
          (argument->fun && (profile->first_order || argument->dom != profile->tagged ||
                             argument->cod != g_th_o))) {
        return 0;
      }
    }
  }
  return 1;
}

#include "pc_thf_lambda.c"
#include "pc_thf_relation.c"

static int pc_thf_reflexive_value(const ThOriginalIndex *index) {
  const ThOriginal *source = NULL;
  for (int i = 0; i < index->count; i++) {
    const ThOriginal *record = &index->records[i];
    if (strcmp(record->role, "definition") == 0) {
      return 0;
    }
    if (record->formula != NULL) {
      if (source != NULL || strcmp(record->role, "conjecture") != 0) {
        return 0;
      }
      source = record;
    }
  }
  if (source == NULL || pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped != 0) {
    return 0;
  }
  const ThTm *goal = source->formula;
  if (goal->k != THK_EQ || goal->a->k != THK_CONST || goal->b->k != THK_CONST ||
      goal->a->c != goal->b->c || goal->a->ty != goal->b->ty || !goal->a->ty->fun ||
      goal->a->c->type_arity || pc_curry_reserved(goal->a->c->name)) {
    return 0;
  }
  const u32 label = pc_lookup(goal->a->c->name);
  if (label == PC_NOT_FOUND) {
    return 0;
  }
  int owner = -1;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->rule != R_INPUT) {
      continue;
    }
    if (owner >= 0 || step->role != PC_ROLE_CONJ || !step->erased_record ||
        !step->exact_fof_file || step->thf_info || step->open_fof ||
        strcmp(step->src_file, pc_prob_directive) != 0 || strcmp(step->src_name, source->tag) != 0 ||
        !pc_thf_shape(step->formula, PC_LAB_EQ, 2u) ||
        !pc_thf_shape(term_ctr_at(step->formula, 0u), label, 0u) ||
        !pc_thf_shape(term_ctr_at(step->formula, 1u), label, 0u)) {
      return 0;
    }
    owner = i;
  }
  if (owner < 0) {
    return 0;
  }
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  scope->symbols[scope->count++] = (PcThfAvatarSymbol){label, 0u, 0};
  scope->first_order = 1;
  scope->reflexive_value = 1;
  scope->originals[owner] = 1u;
  scope->authenticated[owner] = 1u;
  return 1;
}

static void pc_thf_preflight_bindings(const ThOriginalIndex *index) {
  PcThfBindingProfile profile = {0};
  if (pc_nstep > PC_THF_HELPER_STEPS || !pc_thf_binding_profile(index, &profile) ||
      !pc_thf_source_signature(index, &profile)) {
    pc_thf_trace("PCDBG THF original bindings refused: unsupported erasure profile\n");
    return;
  }
  u8 originals[PC_THF_HELPER_STEPS] = {0};
  u8 authenticated[PC_THF_HELPER_STEPS] = {0};
  int cited = 0;
  int matched = 0;
  int app_bound = 0;
  int tag_bound = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->rule != R_INPUT || step->src_file[0] == '\0') {
      continue;
    }
    cited++;
    const ThOriginal *source = NULL;
    if (step->exact_fof_file && !step->open_fof &&
        strcmp(step->src_file, pc_prob_directive) == 0) {
      for (int j = 0; j < index->count; j++) {
        if (strcmp(index->records[j].tag, step->src_name) == 0) {
          source = &index->records[j];
          break;
        }
      }
    }
    if (source != NULL && (step->role == PC_ROLE_AXIOM || step->role == PC_ROLE_CONJ) &&
        pc_thf_bind_leaf(&profile, source, step->formula, step->role == PC_ROLE_CONJ)) {
      matched++;
      originals[i] = 1u;
      authenticated[i] = 1u;
      if (profile.app_lab != PC_NOT_FOUND && pc_has_label(step->formula, profile.app_lab)) {
        app_bound = 1;
      }
      if (profile.tag_lab != PC_NOT_FOUND && pc_has_label(step->formula, profile.tag_lab)) {
        tag_bound = 1;
      }
    } else {
      pc_thf_trace("PCDBG THF original binding refused: step=%s source=%s\n",
              step->name, step->src_name);
    }
  }
  pc_thf_trace("PCDBG THF original binding shapes matched=%d cited=%d\n", matched, cited);
  if (profile.first_order && matched && matched == cited) {
    pc_thf_avatar_prepare(index, &profile, PC_NOT_FOUND, PC_NOT_FOUND, originals, authenticated);
    return;
  }
  if (matched == cited && app_bound && tag_bound) {
    const u32 eq = pc_thf_preflight_comprehension(&profile, 0, authenticated);
    int tags = pc_thf_preflight_tag_helpers(index, &profile, authenticated);
    const u32 neg = pc_thf_preflight_comprehension(&profile, 1, authenticated);
    if (eq != PC_NOT_FOUND && tags && neg != PC_NOT_FOUND) {
      if (!pc_thf_avatar_prepare(index, &profile, eq, neg, originals, authenticated) ||
          !pc_thf_predicate_helpers(&profile)) {
        pc_thf_avatar_scope.count = 0;
      }
    }
  }
}

#include "pc_thf_include.c"
#include "pc_thf_projection.c"
#include "pc_thf_bool_value.c"
#include "pc_thf_rankone.c"
#include "pc_thf_rankone_erasure.c"

// Yield the included THF source to the typed index alone. The regular
// loader must not re-read its includes as an unbounded FOF problem.
static int pc_thf_preflight(const char *text, size_t len, const char *path) {
  pc_thf_reset_avatar();
  static char expanded[TH_PROJECTION_BYTES + 1u];
  int included = 0;
  const char *first = tp_skip_blank(text);
  int projection = (tp_is_include(first) || !strncmp(first, "thf", 3u)) &&
                   len <= TH_PROJECTION_BYTES && pc_thf_projection_claim();
  const size_t include_limit = projection ? TH_PROJECTION_BYTES : TH_ORIGINAL_MAX_BYTES;
  if (tp_is_include(first) && len <= include_limit && memchr(text, '\0', len) == NULL) {
    if (!thf_include_text(text, path, expanded, include_limit, &included, 0)) {
      if (included) {
        pc_thf_original_seen = 1;
        pc_thf_trace("PCDBG THF included source refused\n");
      }
      return included;
    }
    text = expanded;
    len = strlen(text);
    first = tp_skip_blank(text);
  }
  if (strncmp(first, "thf", 3u) != 0 || *tp_skip_blank(first + 3) != '(') {
    if (included) {
      pc_thf_original_seen = 1;
      pc_thf_trace("PCDBG THF included source has no leading THF record\n");
    }
    return included;
  }
  pc_thf_original_seen = 1;
  if (projection && !g_i10_arena && !g_i10_nodes && !memchr(text, '\0', len)) {
    th_reset();
    int matched = pc_thf_try_projection(text);
    th_reset();
    if (matched) {
      pc_thf_projected = 1;
      return 1;
    }
  }
  const char *refusal = NULL;
  const size_t byte_limit = included ? TH_ORIGINAL_MAX_BYTES : TH_ORIGINAL_DIRECT_BYTES;
  if (len > byte_limit) {
    refusal = "original document too large";
  } else if (memchr(text, '\0', len) != NULL) {
    refusal = "embedded NUL in original document";
  } else if (g_i10_arena != NULL || g_i10_nodes != NULL) {
    refusal = "typed parser already active";
  }
  if (refusal != NULL) {
    pc_thf_trace("PCDBG THF original index refused: %s\n", refusal);
    return included;
  }

  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    pc_thf_trace("PCDBG THF original index refused: %s\n", g_i10_msg);
    th_reset();
    return included;
  }
  ThOriginalIndex index;
  if (included) {
    thf_read_originals_bounded(text, &index, TH_ORIGINAL_MAX_BYTES, TH_ORIGINAL_INCLUDED_RECORDS, 0);
    pc_thf_trace("PCDBG THF included original records=%d\n", index.count);
    if (!pc_thf_include_bindings(&index)) {
      pc_thf_trace("PCDBG THF included source authentication refused\n");
    }
    th_reset();
    return 1;
  }
  if (pc_thf_rankone_proof()) {
    thf_read_originals_bounded(text, &index, TH_ORIGINAL_DIRECT_BYTES, TH_ORIGINAL_DIRECT_RECORDS, 1);
    pc_thf_trace("PCDBG TH1 original index records=%d\n", index.count);
    if (!g_th_polymorphic || !pc_thf_rankone_citations(&index)) {
      pc_thf_trace("PCDBG TH1 original citations refused\n");
    } else if (!pc_thf_rankone_erasure()) {
      pc_thf_trace("PCDBG TH1 erased source authentication refused\n");
    }
    th_reset();
    return 0;
  }
  thf_read_originals(text, &index);
  pc_thf_trace("PCDBG THF original index records=%d declarations=%d formulas=%d\n",
          index.count, index.count - g_th_recs.n, g_th_recs.n);
  if (pc_thf_bool_value_preflight(&index)) {
    th_reset();
    return 0;
  }
  if (pc_thf_large_set_input(&index)) {
    if (!pc_thf_include_bindings(&index)) {
      pc_thf_trace("PCDBG THF large tagged set source refused\n");
    }
  } else if (index.count > TH_ORIGINAL_INCLUDED_RECORDS) {
    pc_thf_trace("PCDBG THF original exceeds the replay profile record bound\n");
  } else if (index.count <= TH_ORIGINAL_MAX_RECORDS && pc_thf_unfold(&index)) {
    if (!pc_thf_reflexive_value(&index) && !pc_thf_relation_preflight(&index) &&
        !pc_thf_lambda_preflight(&index)) {
      pc_thf_preflight_bindings(&index);
      if (pc_thf_avatar_scope.count == 0 && pc_lookup("tt") != PC_NOT_FOUND &&
          pc_lookup("ff") != PC_NOT_FOUND) {
        pc_thf_include_bindings(&index);
      }
    }
  } else if (pc_thf_include_bindings(&index)) {
    pc_thf_trace("PCDBG THF standalone expanded source authenticated\n");
  } else {
    pc_thf_trace("PCDBG THF definition unfolding refused\n");
  }
  th_reset();
  return 0;
}

#include "pc_thf_replay.c"
#include "pc_thf_witness.c"
