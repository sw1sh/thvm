static int pc_thf_match_formula(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                                PcThfBinder *scope, int count, int negative, int depth);

enum { PC_THF_BOOL_ARGS = 3 };

typedef struct {
  const ThTm *arg[PC_THF_BIND_ARITY];
  u32         value[PC_THF_BIND_ARITY];
  u32         label;
  u32         arity;
} PcThfBoolAtom;

static int pc_thf_bool_cases(const PcThfBindingProfile *profile, PcThfBoolAtom *atom, u32 pos,
                             Term erased, PcThfBinder *scope, int count, int negative, int depth) {
  if (depth >= PC_THF_BIND_DEPTH || --*profile->bool_work < 0) {
    return 0;
  }
  while (pos < atom->arity && atom->arg[pos]->ty != g_th_o) {
    pos++;
  }
  if (pos == atom->arity) {
    if (!pc_thf_shape(erased, atom->label, atom->arity)) {
      return 0;
    }
    for (u32 j = 0u; j < atom->arity; j++) {
      Term arg = term_ctr_at(erased, j);
      if (atom->arg[j]->ty == g_th_o ? !pc_thf_shape(arg, atom->value[j], 0u) :
          !pc_thf_match_term(profile, atom->arg[j], arg, scope, count, depth + 1)) {
        return 0;
      }
    }
    return 1;
  }
  if (!pc_thf_shape(erased, PC_LAB_OR, 2u)) {
    return 0;
  }
  for (u32 j = 0u; j < 2u; j++) {
    Term arm = term_ctr_at(erased, j);
    if (!pc_thf_shape(arm, PC_LAB_AND, 2u)) {
      return 0;
    }
    Term condition = term_ctr_at(arm, 0u);
    if (j != 0u) {
      if (!pc_thf_shape(condition, PC_LAB_NOT, 1u)) {
        return 0;
      }
      condition = term_ctr_at(condition, 0u);
    }
    atom->value[pos] = profile->bool_labels[j];
    if (!pc_thf_match_formula(profile, atom->arg[pos], condition, scope, count,
                              j == 0u ? negative : pc_thf_flip_polarity(negative), depth + 1) ||
        !pc_thf_bool_cases(profile, atom, pos + 1u, term_ctr_at(arm, 1u), scope,
                          count, negative, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_thf_bool_atom(const PcThfBindingProfile *profile, const ThTm *typed, Term erased,
                            PcThfBinder *scope, int count, int negative, int depth) {
  PcThfBoolAtom atom = {0};
  const ThTm *head = typed;
  while (head->k == THK_APP) {
    if (atom.arity == PC_THF_BIND_ARITY) {
      return 0;
    }
    atom.arg[atom.arity++] = head->b;
    head = head->a;
  }
  if (head->k != THK_CONST || head->c->type_arity) {
    return 0;
  }
  atom.label = pc_lookup(head->c->name);
  for (u32 j = 0u; j < atom.arity / 2u; j++) {
    u32 right = atom.arity - 1u - j;
    const ThTm *arg = atom.arg[j];
    atom.arg[j] = atom.arg[right];
    atom.arg[right] = arg;
  }
  return pc_thf_bool_cases(profile, &atom, 0u, erased, scope, count, negative, depth);
}
