// One ordered universal clause. The first slots rename the original
// binders, and every new guard reserves one distinct slot after them.
typedef struct {
  I10VSet            vars;
  I10Name           *image[PC_TFF_MAX_BINDERS];
  int                slots;
  const PcTffClause *after;
  int                next;
  I10Name           *pivot;
  I10Term           *value;
  int                flatten;
  int                replaced;
  int               *work;
} PcTffFlatWalk;

static int pc_tff_flat_rule(const PcGt *src) {
  return pc_tff_gt(src, "inference", 3) &&
         (pc_tff_gt(src->kid[0], "theory_flattening", 0) ||
          pc_tff_gt(src->kid[0], "gaussian_variable_elimination", 0));
}

static int pc_tff_norm_rule(const PcGt *src) {
  return pc_tff_gt(src, "inference", 3) && pc_tff_gt(src->kid[0], "inequality_normalization", 0);
}

static int pc_tff_flat_read(PcTffCheck *check, I10Form *form, I10VSet *vars, PcTffClause *body) {
  *vars = pc_tff_strip_universal(&form);
  if (vars->n > PC_TFF_MAX_BINDERS) {
    return 0;
  }
  for (int i = 0; i < vars->n; i++) {
    I10Name *var = vars->v[i];
    if (!var->sort || strcmp(var->sort, "$int") != 0) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (strcmp(var->base, vars->v[j]->base) == 0) {
        return 0;
      }
    }
  }
  return pc_tff_clause_body(check, form, body, vars->v, vars->n) && body->n &&
         i10_free(form).n == vars->n;
}

static int pc_tff_flat_bind(PcTffFlatWalk *walk, int slot, I10Name *name) {
  if (!name || slot >= walk->slots) {
    return 0;
  }
  if (walk->image[slot]) {
    return walk->image[slot] == name;
  }
  for (int i = 0; i < walk->slots; i++) {
    if (walk->image[i] == name) {
      return 0;
    }
  }
  walk->image[slot] = name;
  return 1;
}

static int pc_tff_flat_number(const I10Term *term) {
  return !term->var && term->fun->name->base[0] == '\x01';
}

static int pc_tff_flat_interpreted(const I10Term *term) {
  return !term->var && term->fun->name->base[0] == '\x03';
}

// Walk the source tree once. On a head change, consume the next guard
// immediately and compare its left side with this same source subtree.
// Only an original variable can occur at a source-variable position.
static int pc_tff_flat_term(PcTffFlatWalk *walk, I10Term *from, I10Term *to, int parent, int depth) {
  if (depth > 96 || --*walk->work < 0) {
    return 0;
  }
  if (from->var) {
    if (from->var == walk->pivot) {
      walk->replaced = 1;
      return pc_tff_flat_term(walk, walk->value, to, -1, depth + 1);
    }
    for (int i = 0; i < walk->vars.n; i++) {
      if (walk->vars.v[i] == from->var) {
        return pc_tff_flat_bind(walk, i, to->var);
      }
    }
    return 0;
  }
  int op = pc_tff_flat_interpreted(from);
  if (walk->flatten && parent >= 0 && parent != op && !pc_tff_flat_number(from)) {
    if (walk->next >= walk->after->n || walk->slots == PC_TFF_MAX_BINDERS) {
      return 0;
    }
    PcTffLit guard = walk->after->lits[walk->next++];
    int fresh = walk->slots++;
    if (!guard.neg || !guard.atom->eq || !pc_tff_flat_bind(walk, fresh, to->var) ||
        guard.atom->r->var != to->var) {
      return 0;
    }
    to = guard.atom->l;
  }
  if (to->var || from->fun != to->fun || from->nargs != to->nargs) {
    return 0;
  }
  for (int i = 0; i < from->nargs; i++) {
    if (!pc_tff_flat_term(walk, from->args[i], to->args[i], op, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_flat_match(PcTffFlatWalk *walk, const PcTffClause *before, int skip) {
  for (int i = 0; i < before->n; i++) {
    if (i == skip) {
      continue;
    }
    if (walk->next >= walk->after->n) {
      return 0;
    }
    PcTffLit a = before->lits[i];
    PcTffLit b = walk->after->lits[walk->next++];
    if (a.neg != b.neg || a.atom->eq != b.atom->eq) {
      return 0;
    }
    // A numeric equality retains both direct children. Their arguments
    // are still checked in the context of each child's own head.
    int parent = -1;
    if (a.atom->eq && !pc_tff_flat_number(a.atom->l) && !pc_tff_flat_number(a.atom->r)) {
      parent = pc_tff_flat_interpreted(a.atom->l) || pc_tff_flat_interpreted(a.atom->r);
    }
    if (!pc_tff_flat_term(walk, a.atom->l, b.atom->l, parent, 0) ||
        (a.atom->eq && !pc_tff_flat_term(walk, a.atom->r, b.atom->r, parent, 0))) {
      return 0;
    }
  }
  return walk->next == walk->after->n;
}

// The printer numbers variables in order of first occurrence. Check
// normalized operands and all untouched literals with one bijection.
static int pc_tff_flat_normalize(PcTffFlatWalk *walk, const PcTffClause *before) {
  if (before->n != walk->after->n) {
    return 0;
  }
  int changes = 0;
  for (int i = 0; i < before->n; i++) {
    PcTffLit a = before->lits[i], b = walk->after->lits[i];
    I10Term *lhs, *rhs;
    if (!a.atom->eq && pc_tff_integer_less(a.atom->l) &&
        (a.neg || !pc_tff_exact_zero_or_one(a.atom->l->args[0], 0))) {
      if (!pc_tff_normalized_operands(a, b, &lhs, &rhs) ||
          !pc_tff_flat_term(walk, a.atom->l->args[0], lhs, -1, 0) ||
          !pc_tff_flat_term(walk, a.atom->l->args[1], rhs, -1, 0)) {
        return 0;
      }
      changes++;
    } else if (a.neg != b.neg || a.atom->eq != b.atom->eq ||
               !pc_tff_flat_term(walk, a.atom->l, b.atom->l, -1, 0) ||
               (a.atom->eq && !pc_tff_flat_term(walk, a.atom->r, b.atom->r, -1, 0))) {
      return 0;
    }
  }
  return changes > 0;
}

static int pc_tff_flat_step(PcTffCheck *check, const PcTffRecord *record, const PcTffClause *out) {
  const PcGt *src = record->source;
  const PcGt *parents = src->kid[2];
  if (record->role != PC_ROLE_PLAIN || !pc_tff_status(src->kid[1], "thm") ||
      src->kid[1]->nkid != 1 || !parents->is_list || parents->lossy || parents->nkid != 2 ||
      !pc_tff_theory_arithmetic(parents->kid[1])) {
    return 0;
  }
  int id = pc_tff_checked_parent(check, parents->kid[0]);
  if (id < 0) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[id];
  if (parent->role == PC_ROLE_CONJ || check->mixed_euf) {
    return 0;
  }
  int flatten = pc_tff_gt(src->kid[0], "theory_flattening", 0);
  if (!flatten && check->proof[id].binder && !out->binder && !out->formula &&
      !pc_tff_flat_rule(parent->source)) {
    return pc_tff_gaussian_eliminate(&check->proof[id], out);
  }
  I10VSet from, to;
  PcTffClause before = {0}, after = {0};
  if (!pc_tff_flat_read(check, parent->formula, &from, &before) ||
      !pc_tff_flat_read(check, record->formula, &to, &after)) {
    return 0;
  }
  int work = 32768;
  PcTffFlatWalk start = {.vars = from, .slots = from.n, .after = &after, .work = &work};
  if (pc_tff_norm_rule(src)) {
    return from.n == to.n && pc_tff_gt(parent->source, "inference", 3) &&
           pc_tff_gt(parent->source->kid[0], "theory_flattening", 0) &&
           pc_tff_flat_normalize(&start, &before);
  }
  if (flatten) {
    start.flatten = 1;
    return to.n > from.n && to.n - from.n == after.n - before.n &&
           pc_tff_flat_match(&start, &before, -1);
  }
  if (from.n != to.n + 1 || before.n != after.n + 1) {
    return 0;
  }
  for (int i = 0; i < before.n && work > 0; i++) {
    PcTffLit guard = before.lits[i];
    if (!guard.neg || !guard.atom->eq || !guard.atom->r->var || guard.atom->l->var) {
      continue;
    }
    PcTffFlatWalk trial = start;
    trial.pivot = guard.atom->r->var;
    trial.value = guard.atom->l;
    I10Vec vars = {0};
    i10_term_vars(trial.value, &vars);
    if (!i10_vs_has(i10_vs_of((I10Name **)vars.v, vars.n), trial.pivot) &&
        pc_tff_flat_match(&trial, &before, i) && trial.replaced) {
      return 1;
    }
  }
  return 0;
}
