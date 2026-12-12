typedef struct {
  I10VSet  vars;
  I10Atom *equality;
  int      direction;
  int      single;
  I10Lit  *guard;
  I10Lit  *residual;
} PcTffDemod;

static int pc_tff_match_pattern(I10Term *pattern, I10Term *term, I10Subst *subst) {
  if (pattern->var != NULL) {
    for (int i = 0; i < subst->n; i++) {
      if (subst->from[i] == pattern->var) {
        if (subst->to[i] == NULL) {
          subst->to[i] = term;
        }
        return i10_eq_term(subst->to[i], term);
      }
    }
    return 0;
  }
  if (term->var != NULL || pattern->fun != term->fun || pattern->nargs != term->nargs) {
    return 0;
  }
  for (int i = 0; i < pattern->nargs; i++) {
    if (!pc_tff_match_pattern(pattern->args[i], term->args[i], subst)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_demod_instance(const PcTffDemod *step, I10Term *lhs, I10Term *rhs,
                                 I10Term *from, I10Term *to) {
  I10Term *values[PC_TFF_BINDINGS] = {0};
  I10Subst subst = {step->vars.v, values, step->vars.n};
  if (lhs->var != NULL || !pc_tff_match_pattern(lhs, from, &subst)) {
    return 0;
  }
  for (int i = 0; i < subst.n; i++) {
    if (values[i] == NULL) {
      return 0;
    }
  }
  if (step->guard != NULL) {
    I10Lit *instance = i10_subst_lit(step->guard, &subst);
    if (instance->neg != step->residual->neg || !tff_proof_eq_atom(instance->a, step->residual->a)) {
      return 0;
    }
  }
  return i10_eq_term(i10_subst_term(rhs, &subst), to);
}

static int pc_tff_demod_term(PcTffDemod *step, I10Term *before, I10Term *after) {
  if (i10_eq_term(before, after)) {
    return 1;
  }
  if (step->single && step->direction != 0) {
    return 0;
  }
  // Parallel rewrites can instantiate the same universal rule differently.
  I10Atom *eq = step->equality;
  if (step->direction >= 0 && pc_tff_demod_instance(step, eq->l, eq->r, before, after)) {
    step->direction = 1;
    return 1;
  }
  if ((!step->single || step->guard == NULL) && step->direction <= 0 &&
      pc_tff_demod_instance(step, eq->r, eq->l, before, after)) {
    step->direction = -1;
    return 1;
  }
  if (before->var != NULL || after->var != NULL || before->fun != after->fun ||
      before->nargs != after->nargs) {
    return 0;
  }
  for (int i = 0; i < before->nargs; i++) {
    if (!pc_tff_demod_term(step, before->args[i], after->args[i])) {
      return 0;
    }
  }
  return 1;
}

static I10VSet pc_tff_strip_universal(I10Form **body) {
  if ((*body)->kind != I10F_ALL) {
    return i10_vs_empty();
  }
  I10VSet vars = (*body)->vs;
  *body = (*body)->k[0];
  return vars;
}

static int pc_tff_integer_guard(const I10Form *guard) {
  return guard->kind == I10F_LIT && guard->lit->neg && !guard->lit->a->eq &&
         strcmp(guard->lit->a->l->fun->name->base, "\x03$less") == 0;
}

// A unit equation can specialize one target variable to a numeral.
// Recover the target substitution from the untouched guards and left
// side, then require exactly one rewrite on the instantiated right side.
static int pc_tff_specialize_rhs(I10Form *rule, I10VSet vars, I10Form *before, I10VSet from,
                                 I10Form *after, I10VSet to) {
  if (rule->kind != I10F_LIT || rule->lit->neg || !rule->lit->a->eq ||
      before->kind != I10F_OR || after->kind != I10F_OR || before->n != after->n ||
      before->n < 2 || before->n > PC_TFF_MAX_LITS || from.n != to.n + 1) {
    return 0;
  }
  I10Term *values[PC_TFF_BINDINGS] = {0};
  I10Subst subst = {from.v, values, from.n};
  int last = before->n - 1;
  for (int i = 0; i < last; i++) {
    I10Term *p = pc_tff_signed_less(before->k[i], 0);
    I10Term *q = pc_tff_signed_less(after->k[i], 0);
    if (p == NULL || q == NULL || !pc_tff_match_pattern(p, q, &subst)) {
      return 0;
    }
  }
  I10Form *a = before->k[last], *b = after->k[last];
  if (a->kind != I10F_LIT || b->kind != I10F_LIT || a->lit->neg || b->lit->neg ||
      !a->lit->a->eq || !b->lit->a->eq || !pc_tff_match_pattern(a->lit->a->l, b->lit->a->l, &subst)) {
    return 0;
  }
  int numerals = 0;
  u8 seen[PC_TFF_BINDINGS] = {0};
  for (int i = 0; i < from.n; i++) {
    TaNum number;
    if (values[i] == NULL) {
      return 0;
    }
    if (pc_tff_integer(values[i], &number)) {
      numerals++;
      continue;
    }
    int j = 0;
    while (j < to.n && values[i]->var != to.v[j]) {
      j++;
    }
    if (j == to.n || seen[j]) {
      return 0;
    }
    seen[j] = 1;
  }
  PcTffDemod step = {.vars = vars, .equality = rule->lit->a, .single = 1};
  return numerals == 1 &&
         pc_tff_demod_term(&step, i10_subst_term(a->lit->a->r, &subst), b->lit->a->r) &&
         step.direction != 0;
}

static int pc_tff_demod_formula(I10Form *rule, I10Form *before, I10Form *after, int superpose) {
  I10VSet vars = pc_tff_strip_universal(&rule);
  I10VSet from = pc_tff_strip_universal(&before);
  I10VSet to   = pc_tff_strip_universal(&after);
  if (vars.n > PC_TFF_BINDINGS || from.n > PC_TFF_BINDINGS) {
    return 0;
  }
  if (from.n != to.n) {
    return superpose && pc_tff_specialize_rhs(rule, vars, before, from, after, to);
  }
  I10Term *renamed[PC_TFF_BINDINGS];
  for (int i = 0; i < from.n; i++) {
    renamed[i] = i10_var_term(from.v[i]);
  }
  I10Subst renaming = {to.v, renamed, to.n};
  after = i10_subst_form(after, &renaming);
  PcTffDemod step = {.vars = vars, .single = superpose};
  if (superpose && rule->kind == I10F_OR) {
    // The source guard is instantiated at the selected occurrence. The
    // target guard follows it unchanged in the target binder scope.
    if (vars.n == 0 || from.n == 0 || rule->n != 2 || !pc_tff_integer_guard(rule->k[0]) ||
        before->kind != I10F_OR || before->n != 2 || before->k[1]->kind != I10F_LIT ||
        before->k[1]->lit->neg || after->kind != I10F_OR || after->n != 3 ||
        !pc_tff_integer_guard(after->k[0])) {
      return 0;
    }
    step.guard = rule->k[0]->lit;
    step.residual = after->k[0]->lit;
    rule = rule->k[1];
    after = i10_flist(I10F_OR, after->k + 1, 2);
  } else if (superpose && (from.n != 0 || before->kind != I10F_LIT)) {
    return 0;
  }
  if (rule->kind != I10F_LIT || rule->lit->neg || !rule->lit->a->eq) {
    return 0;
  }
  step.equality = rule->lit->a;
  if (!superpose && vars.n && !from.n && before->kind == I10F_LIT && after->kind == I10F_LIT &&
      before->lit->neg == after->lit->neg && !before->lit->a->eq && !after->lit->a->eq) {
    I10Term *a = before->lit->a->l, *b = after->lit->a->l;
    if (a->fun != b->fun || a->nargs != b->nargs) {
      return 0;
    }
    for (int i = 0; i < a->nargs; i++) {
      if (!pc_tff_demod_term(&step, a->args[i], b->args[i])) {
        return 0;
      }
    }
    return step.direction != 0;
  }
  if (before->kind == I10F_OR) {
    if (before->n < 2 || before->n > PC_TFF_MAX_LITS || after->kind != I10F_OR ||
        after->n != before->n) {
      return 0;
    }
    for (int i = 0; i < before->n - 1; i++) {
      I10Form *guard = before->k[i];
      if (!pc_tff_integer_guard(guard) && (superpose || !pc_tff_signed_less(guard, 0))) {
        return 0;
      }
      if (!pc_tff_same_formula(guard, after->k[i])) {
        I10Term *image = pc_tff_signed_less(after->k[i], guard->lit->neg);
        step.single = 1;
        if (superpose || !image || !pc_tff_demod_term(&step, guard->lit->a->l, image)) {
          return 0;
        }
      }
    }
    before = before->k[before->n - 1];
    after = after->k[after->n - 1];
  }
  if (before->kind != I10F_LIT || after->kind != I10F_LIT ||
      before->lit->neg != after->lit->neg || !before->lit->a->eq || !after->lit->a->eq) {
    return 0;
  }
  I10Atom *a = before->lit->a, *b = after->lit->a;
  if (step.direction) {
    return tff_proof_eq_atom(a, b);
  }
  if (pc_tff_demod_term(&step, a->l, b->l) && pc_tff_demod_term(&step, a->r, b->r) &&
      step.direction != 0) {
    return 1;
  }
  step.direction = 0;
  return !superpose && pc_tff_demod_term(&step, a->l, b->r) &&
         pc_tff_demod_term(&step, a->r, b->l) && step.direction != 0;
}

static int pc_tff_guarded_ground(PcTffCheck *check, const PcTffClause *clause) {
  if (!check->guards.n || clause->formula != NULL || clause->binder != NULL) {
    return 0;
  }
  for (int i = 0; i < clause->n; i++) {
    if (clause->lits[i].neg && pc_tff_guard_id(check, clause->lits[i])) {
      return 1;
    }
  }
  return 0;
}

// The cited equation must be universal commutativity of integer addition.
// Cancel unchanged signed literals first, since the clause may be reordered.
static int pc_tff_guard_demod(I10Form *rule, const PcTffClause *before, const PcTffClause *out) {
  I10VSet vars = pc_tff_strip_universal(&rule);
  if (vars.n != 2 || rule->kind != I10F_LIT || rule->lit->neg || !rule->lit->a->eq ||
      out->formula != NULL || out->binder != NULL || out->n != before->n) {
    return 0;
  }
  I10Term *lhs = rule->lit->a->l, *rhs = rule->lit->a->r;
  if (lhs->var || rhs->var || pc_tff_ring_op(lhs) != TA_SUM || pc_tff_ring_op(rhs) != TA_SUM ||
      lhs->args[0]->var == NULL || lhs->args[1]->var == NULL ||
      lhs->args[0]->var == lhs->args[1]->var ||
      lhs->args[0]->var != rhs->args[1]->var || lhs->args[1]->var != rhs->args[0]->var) {
    return 0;
  }
  u8 matched[PC_TFF_MAX_LITS] = {0};
  int changed = -1;
  for (int i = 0; i < before->n; i++) {
    int j = 0;
    while (j < out->n && (matched[j] || !pc_tff_same_lit(before->lits[i], out->lits[j], 0))) {
      j++;
    }
    if (j < out->n) {
      matched[j] = 1;
    } else if (changed < 0) {
      changed = i;
    } else {
      return 0;
    }
  }
  if (changed < 0) {
    return 0;
  }
  for (int j = 0; j < out->n; j++) {
    if (!matched[j]) {
      PcTffLit a = before->lits[changed], b = out->lits[j];
      PcTffDemod step = {.vars = vars, .equality = rule->lit->a, .single = 1};
      return a.neg == b.neg && a.atom->eq == b.atom->eq &&
             pc_tff_demod_term(&step, a.atom->l, b.atom->l) &&
             (!a.atom->eq || pc_tff_demod_term(&step, a.atom->r, b.atom->r)) && step.direction != 0;
    }
  }
  return 0;
}

#include "pc_tff_guard_superpose.c"
#include "pc_tff_unit_superpose.c"

// Rewrite a ground disequality, possibly under an AVATAR assumption.
// The same match must instantiate the source comparison and the value.
static int pc_tff_ground_diseq(PcTffCheck *check, I10Form *rule, const PcTffClause *before,
                               const PcTffClause *out, int superpose) {
  if (before->binder || before->formula || out->binder || out->formula ||
      before->n < 1 || before->n > 2 || out->n != before->n + superpose ||
      !before->lits[0].neg || !before->lits[0].atom->eq ||
      !out->lits[0].neg || !out->lits[0].atom->eq) {
    return 0;
  }
  if (before->n == 2 && (!before->lits[1].neg || !pc_tff_guard_id(check, before->lits[1]) ||
                        !pc_tff_same_lit(before->lits[1], out->lits[out->n - 1], 0))) {
    return 0;
  }
  PcTffDemod step = {.vars = pc_tff_strip_universal(&rule), .single = 1};
  if (step.vars.n < 1 || step.vars.n > PC_TFF_BINDINGS) {
    return 0;
  }
  I10Lit residual;
  if (superpose) {
    if (rule->kind != I10F_OR || rule->n != 2 || rule->k[0]->kind != I10F_LIT ||
        !pc_tff_signed_less(rule->k[0], rule->k[0]->lit->neg)) {
      return 0;
    }
    step.guard = rule->k[0]->lit;
    residual = (I10Lit){.a = out->lits[1].atom, .neg = out->lits[1].neg};
    step.residual = &residual;
    rule = rule->k[1];
  } else if (before->n != 2) {
    return 0;
  }
  if (rule->kind != I10F_LIT || rule->lit->neg || !rule->lit->a->eq) {
    return 0;
  }
  step.equality = rule->lit->a;
  I10Atom *a = before->lits[0].atom, *b = out->lits[0].atom;
  if (pc_tff_demod_term(&step, a->l, b->l) && pc_tff_demod_term(&step, a->r, b->r) &&
      step.direction) {
    return 1;
  }
  step.direction = 0;
  return pc_tff_demod_term(&step, a->l, b->r) && pc_tff_demod_term(&step, a->r, b->l) &&
         step.direction;
}

// The unchanged predicate fixes the sole target variable. The ground
// equation must then rewrite exactly one occurrence in the other predicate.
static int pc_tff_ground_predicate_step(PcTffCheck *check, const PcTffClause *eq,
                                        const PcTffClause *from, const PcTffClause *out) {
  if (eq->formula || eq->binder || eq->n != 1 || eq->lits[0].neg || !eq->lits[0].atom->eq ||
      from->formula || !from->binder || strcmp(from->binder->sort, "$int") || from->n != 2 ||
      out->formula || out->binder || out->n != 2) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    if (from->lits[i].atom->eq || out->lits[i].atom->eq || from->lits[i].neg != out->lits[i].neg) {
      return 0;
    }
  }
  for (int i = 0; i < 2; i++) {
    I10Term *value = pc_tff_witness(from->lits[i], out->lits[i], from->binder, 0, 0);
    if (!value || !pc_tff_sorted(check, value, "$int", NULL, 0, 0)) {
      continue;
    }
    PcTffClause instance;
    pc_tff_substitute(from, value, &instance);
    PcTffDemod step = {.single = 1, .equality = eq->lits[0].atom};
    if (pc_tff_demod_term(&step, instance.lits[1 - i].atom->l, out->lits[1 - i].atom->l) &&
        step.direction == 1) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_demod(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out, int superpose) {
  const PcGt *src = record->source;
  const PcGt *info = src->kid[1];
  const PcGt *parents = src->kid[2];
  if (record->role != PC_ROLE_PLAIN || !pc_tff_status(info, "thm") || info->nkid != 1 ||
      !parents->is_list || parents->lossy || parents->nkid != 2) {
    return 0;
  }
  I10Form *premise[2];
  const PcTffClause *clause[2];
  for (int i = 0; i < 2; i++) {
    int index = pc_tff_checked_parent(check, parents->kid[i]);
    if (index < 0) {
      return 0;
    }
    const PcTffRecord *parent = pc_tff_steps.v[index];
    clause[i] = &check->proof[index];
    if (parent->role == PC_ROLE_CONJ) {
      return 0;
    }
    premise[i] = pc_tff_normalized(check, parent->formula);
    if (premise[i] == NULL) {
      return 0;
    }
  }
  if (!pc_tff_prepare(check, record->formula, out, 1)) {
    return 0;
  }
  if (superpose && pc_tff_ground_predicate_step(check, clause[0], clause[1], out)) {
    return 1;
  }
  for (int i = 0; i < 2; i++) {
    if (pc_tff_ground_diseq(check, premise[1 - i], clause[i], out, superpose)) {
      return 1;
    }
    if (!superpose && pc_tff_guarded_ground(check, clause[i])) {
      return pc_tff_guard_demod(premise[1 - i], clause[i], out);
    }
  }
  I10Form *after = out->formula != NULL ? out->formula : pc_tff_normalized(check, record->formula);
  if (after == NULL) {
    return 0;
  }
  if (superpose && (pc_tff_guard_superpose(premise[0], premise[1], after) ||
                    pc_tff_guard_superpose(premise[1], premise[0], after) ||
                    pc_tff_unit_superpose(premise[0], premise[1], after) ||
                    pc_tff_unit_superpose(premise[1], premise[0], after))) {
    return 1;
  }
  if (pc_tff_demod_formula(premise[0], premise[1], after, superpose)) {
    return 1;
  }
  // A ground equality may be cited first when its partner is a
  // universally quantified equation instantiated at the rewrite site.
  return (!superpose || (premise[0]->kind == I10F_LIT && !premise[0]->lit->neg)) &&
         pc_tff_demod_formula(premise[1], premise[0], after, superpose);
}
