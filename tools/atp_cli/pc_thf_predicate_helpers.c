// At the predicate sort A > $o, the constant functions and negation are
// predicates. Extensionality compares their projections on tagged A only.
// The sort erasure makes every function of that sort a fixed point of its
// tag (te_put_tag_axioms in tff_erase.c), so a proof may also cite the law
// for the equality comprehension eq_A_o, whose definition the caller has
// authenticated. All the laws hold where every tag is the identity, so a
// proof may cite any of the fixed-point laws.
// See th_put_comprehension and th_put_ext in thf_encode.c.
static int pc_thf_predicate_helpers(const PcThfBindingProfile *profile) {
  PcThfAvatarScope *scope = &pc_thf_avatar_scope;
  const char *suffix = profile->suffix;
  const char *app    = i10_fmt("app_%s_o", suffix);
  const char *tag    = i10_fmt("tag_%s", suffix);
  const char *pred   = i10_fmt("tag_fn_%s_o", suffix);
  const char *konst  = i10_fmt("k_%s_o", suffix);
  const char *neg    = i10_fmt("not_%s_o", suffix);
  const char *eqc    = i10_fmt("eq_%s_o", suffix);
  const char *names[] = {konst, pred, "tt", "ff"};
  const char *laws[] = {
    i10_fmt("(! [X] : ~%s(%s(ff),X)) & (! [Y] : %s(%s(tt),Y))", app, konst, app, konst),
    i10_fmt("! [X] : %s(%s(X)) = %s(X)", pred, konst, konst),
    i10_fmt("! [X] : %s(%s(X)) = %s(X)", pred, neg, neg),
    i10_fmt("! [F,G] : ((! [X] : (%s(X) = X => (%s(F,X) <=> %s(G,X)))) => %s(F) = %s(G))",
            tag, app, app, pred, pred),
    i10_fmt("! [X] : %s(%s(X)) = %s(X)", pred, eqc, eqc)
  };
  const u32 equality = pc_lookup(eqc);
  u32 labels[4];
  for (int j = 0; j < 4; j++) {
    labels[j] = pc_lookup(names[j]);
  }
  if (labels[0] == PC_NOT_FOUND && labels[1] == PC_NOT_FOUND) {
    return 1;
  }
  if (scope->count + 4 > PC_AVATAR_SYMBOLS) {
    return 0;
  }
  for (int j = 0; j < 4; j++) {
    if (labels[j] == PC_NOT_FOUND || i10_ss_has(&g_th_names, names[j]) ||
        pc_thf_avatar_symbol(labels[j])) {
      return 0;
    }
  }
  Term expected[5];
  for (int j = 0; j < 5; j++) {
    PcParse parse;
    expected[j] = pc_parse_read(laws[j], &parse);
    if (!expected[j]) {
      return 0;
    }
  }
  int seen[5] = {0};
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    int kind = step->erased_theory_axiom ? 3 : -1;
    for (int j = 0; j < step->n_new_syms; j++) {
      if (!step->new_syms[j]) {
        return 0;
      }
      u32 label = pc_lookup(step->new_syms[j]);
      if (label == labels[2] || label == labels[3]) {
        return 0;
      }
      if (label == labels[0] || label == labels[1]) {
        if (!step->exact_fof_definition || step->n_new_syms != 1) {
          return 0;
        }
        kind = label == labels[0]                          ? 0
             : pc_has_label(step->formula, labels[0])       ? 1
             : equality != PC_NOT_FOUND &&
               pc_has_label(step->formula, equality)        ? 4
                                                            : 2;
      }
    }
    if (kind < 0) {
      continue;
    }
    if (seen[kind] || step->open_fof || step->role != PC_ROLE_AXIOM ||
        !step->erased_record || !pc_alpha_eq(expected[kind], step->formula)) {
      pc_thf_trace("PCDBG THF predicate helper refused: %s\n", step->name);
      return 0;
    }
    seen[kind] = 1;
    scope->authenticated[i] = 1u;
  }
  // The constant functions' definition and extensionality are required;
  // each fixed-point law is optional, as every subset of them holds there.
  if (!seen[0] || !seen[3]) {
    return 0;
  }
  for (int j = 0; j < 4; j++) {
    scope->symbols[scope->count++] = (PcThfAvatarSymbol){labels[j], j < 2 ? 1u : 0u, 0};
  }
  return 1;
}
