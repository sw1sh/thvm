// Sorted first-order replay for small mixed TFF clauses. All symbols and
// source records are authenticated by the mixed checker. Substitutions
// and equality replacement stay on the typed input terms.

enum { PC_TFF_MCL_LITS = 8, PC_TFF_MCL_VARS = 8, PC_TFF_MCL_ARITY = 8,
       PC_TFF_MCL_DEPTH = 16, PC_TFF_MCL_NODES = 384, PC_TFF_MCL_WORK = 32768 };

typedef struct {
  I10Name *vars[PC_TFF_MCL_VARS];
  I10Lit  *lits[PC_TFF_MCL_LITS];
  int nvars, n;
} PcTffMixedClause;

static int pc_tff_mcl_term_bound(const I10Term *term, int depth, int *remaining) {
  if (!term || depth >= PC_TFF_MCL_DEPTH || (*remaining)-- <= 0 ||
      term->fool != I10X_PLAIN || term->nargs < 0 || term->nargs > PC_TFF_MCL_ARITY) {
    return 0;
  }
  for (int i = 0; i < term->nargs; i++) {
    if (!pc_tff_mcl_term_bound(term->args[i], depth + 1, remaining)) {
      return 0;
    }
  }
  return term->var != NULL || term->fun != NULL;
}

static int pc_tff_mcl_bound(const I10Form *form, int depth, int *remaining) {
  if (!form || depth >= PC_TFF_MCL_DEPTH || (*remaining)-- <= 0) {
    return 0;
  }
  if (form->kind == I10F_LIT) {
    const I10Atom *atom = form->lit->a;
    return pc_tff_mcl_term_bound(atom->l, 0, remaining) &&
           (!atom->eq || pc_tff_mcl_term_bound(atom->r, 0, remaining));
  }
  if (form->kind != I10F_ALL && form->kind != I10F_OR && form->kind != I10F_NOT) {
    return 0;
  }
  for (int i = 0; i < form->n; i++) {
    if (!pc_tff_mcl_bound(form->k[i], depth + 1, remaining)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_mcl_read(PcTffCheck *check, const I10Form *form, PcTffMixedClause *clause) {
  int remaining = PC_TFF_MCL_NODES;
  if (!pc_tff_mcl_bound(form, 0, &remaining)) {
    return 0;
  }
  I10Form *body = check->ring_predicates ? pc_tff_normalized(check, form)
                                         : pc_tff_mixed_normalized(check, form);
  if (!body) {
    return 0;
  }
  while (body->kind == I10F_ALL) {
    if (body->vs.n > PC_TFF_MCL_VARS - clause->nvars) {
      return 0;
    }
    memcpy(clause->vars + clause->nvars, body->vs.v, (size_t)body->vs.n * sizeof *clause->vars);
    clause->nvars += body->vs.n;
    body = body->k[0];
  }
  int n = body->kind == I10F_OR ? body->n : 1;
  if (n < 1 || n > PC_TFF_MCL_LITS || i10_free(body).n != clause->nvars) {
    return 0;
  }
  for (int i = 0; i < n; i++) {
    const I10Form *part = body->kind == I10F_OR ? body->k[i] : body;
    if (part->kind != I10F_LIT) {
      return 0;
    }
    clause->lits[i] = part->lit;
  }
  clause->n = n;
  return 1;
}

static void pc_tff_mcl_rename(PcTffMixedClause *clause) {
  I10Term *terms[PC_TFF_MCL_VARS];
  I10Name *vars[PC_TFF_MCL_VARS];
  I10Subst subst = {clause->vars, terms, clause->nvars};
  for (int i = 0; i < clause->nvars; i++) {
    const I10Name *old = clause->vars[i];
    vars[i] = i10_name_var(old->base, ++g_i10_counter);
    vars[i]->sort = old->sort;
    terms[i] = i10_var_term(vars[i]);
  }
  for (int i = 0; i < clause->n; i++) {
    clause->lits[i] = i10_subst_lit(clause->lits[i], &subst);
  }
  memcpy(clause->vars, vars, (size_t)clause->nvars * sizeof *vars);
}

typedef struct {
  I10Name *from[PC_TFF_MCL_VARS], *to[PC_TFF_MCL_VARS];
  int n;
} PcTffMixedRename;

static int pc_tff_mcl_same_sort(const char *a, const char *b) {
  return a && b && strcmp(a, b) == 0;
}

static int pc_tff_mcl_variant_term(const I10Term *a, const I10Term *b, PcTffMixedRename *map,
                                     int *work, int depth) {
  if (depth >= PC_TFF_MCL_DEPTH || *work <= 0) {
    return 0;
  }
  --*work;
  if (a->var || b->var) {
    if (!a->var || !b->var || !pc_tff_mcl_same_sort(a->var->sort, b->var->sort)) {
      return 0;
    }
    for (int i = 0; i < map->n; i++) {
      if (map->from[i] == a->var || map->to[i] == b->var) {
        return map->from[i] == a->var && map->to[i] == b->var;
      }
    }
    if (map->n == PC_TFF_MCL_VARS) {
      return 0;
    }
    map->from[map->n] = a->var;
    map->to[map->n++] = b->var;
    return 1;
  }
  if (a->fun != b->fun || a->nargs != b->nargs) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_tff_mcl_variant_term(a->args[i], b->args[i], map, work, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_mcl_permute(I10Lit *const *lits, const PcTffMixedClause *out, int next,
                                unsigned used, PcTffMixedRename map, int *work) {
  if (next == out->n) {
    return map.n == out->nvars;
  }
  const I10Lit *a = lits[next];
  for (int i = 0; i < out->n && *work > 0; i++) {
    const I10Lit *b = out->lits[i];
    if ((used & (1u << i)) || a->neg != b->neg || a->a->eq != b->a->eq) {
      continue;
    }
    for (int swap = 0; swap <= b->a->eq && *work > 0; swap++) {
      PcTffMixedRename trial = map;
      if (pc_tff_mcl_variant_term(a->a->l, swap ? b->a->r : b->a->l, &trial, work, 0) &&
          (!a->a->eq || pc_tff_mcl_variant_term(a->a->r, swap ? b->a->l : b->a->r, &trial, work, 0)) &&
          pc_tff_mcl_permute(lits, out, next + 1, used | (1u << i), trial, work)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_tff_mcl_same(I10Lit *const *lits, int n, const PcTffMixedClause *out, int *work) {
  return n == out->n && pc_tff_mcl_permute(lits, out, 0, 0u, (PcTffMixedRename){0}, work);
}

static const char *pc_tff_mcl_sort(PcTffCheck *check, const I10Term *term) {
  if (term->var) {
    return term->var->sort;
  }
  const char *name = term->fun->name->base;
  if (name[0] == '\x01' || pc_tff_ring_op(term) >= 0) {
    return "$int";
  }
  if (name[0] == '\x03') {
    return strcmp(name, "\x03$less") == 0 ? "$o" : NULL;
  }
  I10Decl *decl = pc_tff_type(check, name);
  return decl ? decl->res : NULL;
}

typedef struct {
  PcTffCheck *check;
  I10Name *vars[2 * PC_TFF_MCL_VARS];
  I10Term *value[2 * PC_TFF_MCL_VARS];
  int n;
  int *work;
} PcTffMixedUnify;

static PcTffMixedUnify pc_tff_mcl_subst(PcTffCheck *check, const PcTffMixedClause *a,
                                        const PcTffMixedClause *b, int *work) {
  PcTffMixedUnify unifier = {.check = check, .n = a->nvars + b->nvars, .work = work};
  memcpy(unifier.vars, a->vars, (size_t)a->nvars * sizeof *a->vars);
  memcpy(unifier.vars + a->nvars, b->vars, (size_t)b->nvars * sizeof *b->vars);
  return unifier;
}

static int pc_tff_mcl_slot(const PcTffMixedUnify *unifier, const I10Name *var) {
  for (int i = 0; i < unifier->n; i++) {
    if (unifier->vars[i] == var) {
      return i;
    }
  }
  return -1;
}

static I10Term *pc_tff_mcl_deref(const PcTffMixedUnify *unifier, I10Term *term) {
  for (int i = 0; i <= unifier->n; i++) {
    if (!term->var) {
      return term;
    }
    int var = pc_tff_mcl_slot(unifier, term->var);
    if (var < 0) {
      return NULL;
    }
    if (!unifier->value[var]) {
      return term;
    }
    term = unifier->value[var];
  }
  return NULL;
}

static int pc_tff_mcl_occurs(const PcTffMixedUnify *unifier, const I10Name *var,
                              I10Term *term, int depth) {
  if (depth >= PC_TFF_MCL_DEPTH || *unifier->work <= 0) {
    return 1;
  }
  --*unifier->work;
  term = pc_tff_mcl_deref(unifier, term);
  if (!term || term->var == var) {
    return 1;
  }
  for (int i = 0; i < term->nargs; i++) {
    if (pc_tff_mcl_occurs(unifier, var, term->args[i], depth + 1)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_mcl_unify(PcTffMixedUnify *unifier, I10Term *a, I10Term *b, int depth) {
  if (depth >= PC_TFF_MCL_DEPTH || *unifier->work <= 0) {
    return 0;
  }
  --*unifier->work;
  a = pc_tff_mcl_deref(unifier, a);
  b = pc_tff_mcl_deref(unifier, b);
  if (!a || !b || !pc_tff_mcl_same_sort(pc_tff_mcl_sort(unifier->check, a),
                                       pc_tff_mcl_sort(unifier->check, b))) {
    return 0;
  }
  if (a == b || (a->var && a->var == b->var)) {
    return 1;
  }
  if (a->var || b->var) {
    if (!a->var) {
      I10Term *tmp = a;
      a = b;
      b = tmp;
    }
    if (pc_tff_mcl_occurs(unifier, a->var, b, depth)) {
      return 0;
    }
    int slot = pc_tff_mcl_slot(unifier, a->var);
    if (slot < 0) {
      return 0;
    }
    unifier->value[slot] = b;
    return 1;
  }
  if (a->fun != b->fun || a->nargs != b->nargs) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_tff_mcl_unify(unifier, a->args[i], b->args[i], depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static I10Term *pc_tff_mcl_apply(const PcTffMixedUnify *unifier, I10Term *term, int depth) {
  if (depth >= PC_TFF_MCL_DEPTH || *unifier->work <= 0) {
    return NULL;
  }
  --*unifier->work;
  term = pc_tff_mcl_deref(unifier, term);
  if (!term || !term->nargs) {
    return term;
  }
  I10Term *kids[PC_TFF_MCL_ARITY];
  int changed = 0;
  for (int i = 0; i < term->nargs; i++) {
    kids[i] = pc_tff_mcl_apply(unifier, term->args[i], depth + 1);
    if (!kids[i]) {
      return NULL;
    }
    changed |= kids[i] != term->args[i];
  }
  return changed ? i10_app(term->fun, kids, term->nargs) : term;
}

static I10Lit *pc_tff_mcl_apply_lit(const PcTffMixedUnify *unifier, const I10Lit *lit) {
  I10Term *left = pc_tff_mcl_apply(unifier, lit->a->l, 0);
  I10Term *right = lit->a->eq ? pc_tff_mcl_apply(unifier, lit->a->r, 0) : NULL;
  return left && (!lit->a->eq || right) ? i10_lit(lit->neg, i10_atom(lit->a->eq, left, right)) : NULL;
}

static int pc_tff_mcl_collect(const PcTffMixedClause *a, int omit,
                               const PcTffMixedUnify *unifier, I10Lit **lits, int *n) {
  for (int i = 0; i < a->n; i++) {
    if (i != omit) {
      I10Lit *value = pc_tff_mcl_apply_lit(unifier, a->lits[i]);
      if (!value) {
        return 0;
      }
      lits[(*n)++] = value;
    }
  }
  return 1;
}

static int pc_tff_mcl_resolvent(I10Lit **lits, int n, const PcTffMixedClause *out, int *work) {
  if (n == out->n) {
    return pc_tff_mcl_same(lits, n, out, work);
  }
  int kept = 0;
  for (int i = 0; i < n; i++) {
    const I10Lit *lit = lits[i];
    int j = 0;
    for (; j < kept; j++) {
      const I10Lit *prev = lits[j];
      if (lit->neg == prev->neg &&
          (tff_proof_eq_atom(lit->a, prev->a) ||
           (lit->a->eq && prev->a->eq && i10_eq_term(lit->a->l, prev->a->r) &&
            i10_eq_term(lit->a->r, prev->a->l)))) {
        break;
      }
    }
    if (j == kept) {
      lits[kept++] = lits[i];
    }
  }
  return pc_tff_mcl_same(lits, kept, out, work);
}

static int pc_tff_mcl_resolve_ex(PcTffCheck *check, const PcTffMixedClause *a, const PcTffMixedClause *b,
                                   const PcTffMixedClause *out, int *work, int merge) {
  if (a->n + b->n < out->n + 2 || (!merge && a->n + b->n != out->n + 2)) {
    return 0;
  }
  for (int i = 0; i < a->n && *work > 0; i++) {
    for (int j = 0; j < b->n && *work > 0; j++) {
      const I10Lit *x = a->lits[i], *y = b->lits[j];
      if (x->neg == y->neg || x->a->eq != y->a->eq) {
        continue;
      }
      for (int swap = 0; swap <= y->a->eq && *work > 0; swap++) {
        PcTffMixedUnify unifier = pc_tff_mcl_subst(check, a, b, work);
        I10Lit *lits[2 * PC_TFF_MCL_LITS];
        int n = 0;
        if (pc_tff_mcl_unify(&unifier, x->a->l, swap ? y->a->r : y->a->l, 0) &&
            (!x->a->eq || pc_tff_mcl_unify(&unifier, x->a->r, swap ? y->a->l : y->a->r, 0)) &&
            pc_tff_mcl_collect(a, i, &unifier, lits, &n) &&
            pc_tff_mcl_collect(b, j, &unifier, lits, &n) &&
            pc_tff_mcl_resolvent(lits, n, out, work)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

static int pc_tff_mcl_resolve(PcTffCheck *check, const PcTffMixedClause *a, const PcTffMixedClause *b,
                                const PcTffMixedClause *out, int *work) {
  return pc_tff_mcl_resolve_ex(check, a, b, out, work, 0);
}

typedef struct {
  PcTffCheck *check;
  const PcTffMixedClause *equation, *target, *out;
  int i, j, side, lifted;
  I10Term *from, *to;
  int *work;
} PcTffMixedSuperpose;

static I10Term *pc_tff_mcl_replace(I10Term *term, const int *path, int length, I10Term *replacement) {
  if (length == 0) {
    return replacement;
  }
  I10Term *args[PC_TFF_MCL_ARITY];
  memcpy(args, term->args, (size_t)term->nargs * sizeof *args);
  args[path[0]] = pc_tff_mcl_replace(args[path[0]], path + 1, length - 1, replacement);
  return i10_app(term->fun, args, term->nargs);
}

static int pc_tff_mcl_superpose_at(const PcTffMixedSuperpose *step, I10Term *term,
                                    int *path, int depth) {
  if (depth >= PC_TFF_MCL_DEPTH || *step->work <= 0 || (term->var && !step->lifted)) {
    return 0;
  }
  --*step->work;
  const I10Lit *lit = step->target->lits[step->j];
  if (lit->a->eq || depth > 0) {
    PcTffMixedUnify unifier = pc_tff_mcl_subst(step->check, step->equation, step->target, step->work);
    if (pc_tff_mcl_unify(&unifier, step->from, term, 0)) {
      I10Term *root = step->side ? lit->a->r : lit->a->l;
      I10Term *change = pc_tff_mcl_replace(root, path, depth, step->to);
      I10Atom atom = {lit->a->eq, step->side ? lit->a->l : change, step->side ? change : lit->a->r};
      I10Lit replaced = {lit->neg, &atom};
      I10Lit *lits[PC_TFF_MCL_LITS];
      int n = 0;
      I10Lit *value = pc_tff_mcl_apply_lit(&unifier, &replaced);
      if (value && pc_tff_mcl_collect(step->equation, step->i, &unifier, lits, &n) &&
          pc_tff_mcl_collect(step->target, step->j, &unifier, lits, &n)) {
        lits[n++] = value;
        if (pc_tff_mcl_same(lits, n, step->out, step->work)) {
          return 1;
        }
      }
    }
  }
  for (int i = 0; i < term->nargs && *step->work > 0; i++) {
    path[depth] = i;
    if (pc_tff_mcl_superpose_at(step, term->args[i], path, depth + 1)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_mcl_superpose_ex(PcTffCheck *check, const PcTffMixedClause *a, const PcTffMixedClause *b,
                                    const PcTffMixedClause *out, int *work, int lifted) {
  if (a->n + b->n != out->n + 1) {
    return 0;
  }
  PcTffMixedSuperpose step = {.check = check, .equation = a, .target = b, .out = out,
                                .work = work, .lifted = lifted};
  for (step.i = 0; step.i < a->n && *work > 0; step.i++) {
    const I10Lit *eq = a->lits[step.i];
    if (eq->neg || !eq->a->eq) {
      continue;
    }
    for (int reverse = 0; reverse < 2; reverse++) {
      step.from = reverse ? eq->a->r : eq->a->l;
      step.to = reverse ? eq->a->l : eq->a->r;
      if (step.from->var && !lifted) {
        continue;
      }
      for (step.j = 0; step.j < b->n && *work > 0; step.j++) {
        const I10Atom *target = b->lits[step.j]->a;
        for (step.side = 0; step.side <= target->eq && *work > 0; step.side++) {
          int path[PC_TFF_MCL_DEPTH];
          if (pc_tff_mcl_superpose_at(&step, step.side ? target->r : target->l, path, 0)) {
            return 1;
          }
        }
      }
    }
  }
  return 0;
}

static int pc_tff_mcl_superpose(PcTffCheck *check, const PcTffMixedClause *a, const PcTffMixedClause *b,
                                  const PcTffMixedClause *out, int *work) {
  return pc_tff_mcl_superpose_ex(check, a, b, out, work, 0);
}

// The integer profile also encounters a reversed equation at the end of
// a unit chain. Use the same sorted unifier for that pivot and its
// superposition alternative. Keep all other integer rules unchanged.
static int pc_tff_cl_unit_pivot(PcTffCheck *check, const PcTffClausal *from,
                                const PcTffClausal *after, int resolve) {
  PcTffMixedClause clauses[3] = {0};
  int negative_unit = 0;
  for (int i = 0; i < 3; i++) {
    const PcTffClausal *src = i == 2 ? after : &from[i];
    if (i != 2 && src->n == 1 && src->lit[0]->neg && src->lit[0]->a->eq) {
      negative_unit = 1;
    }
    if (src->n > PC_TFF_MCL_LITS || src->vars.n > PC_TFF_MCL_VARS) {
      return 0;
    }
    int remaining = PC_TFF_MCL_NODES;
    for (int j = 0; j < src->n; j++) {
      const I10Atom *atom = src->lit[j]->a;
      if (!pc_tff_mcl_term_bound(atom->l, 0, &remaining) ||
          (atom->eq && !pc_tff_mcl_term_bound(atom->r, 0, &remaining))) {
        return 0;
      }
    }
    PcTffMixedClause *dst = &clauses[i];
    dst->n = src->n;
    dst->nvars = src->vars.n;
    if (dst->nvars) {
      memcpy(dst->vars, src->vars.v, (size_t)dst->nvars * sizeof *dst->vars);
    }
    memcpy(dst->lits, src->lit, (size_t)dst->n * sizeof *dst->lits);
    if (i != 2) {
      pc_tff_mcl_rename(dst);
    }
  }
  if (!negative_unit) {
    return 0;
  }
  int work = PC_TFF_MCL_WORK;
  PcTffMixedClause *a = &clauses[0], *b = &clauses[1], *out = &clauses[2];
  if (resolve) {
    return pc_tff_mcl_resolve(check, a, b, out, &work);
  }
  return a->n == 1 && b->n == 1 &&
         (pc_tff_mcl_superpose(check, a, b, out, &work) ||
          pc_tff_mcl_superpose(check, b, a, out, &work));
}

static const PcGt *pc_tff_mcl_parents(const PcTffRecord *record) {
  const PcGt *src = record->source;
  if (record->role != PC_ROLE_PLAIN || record->definition || !record->formula ||
      !pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0) ||
      !pc_tff_status(src->kid[1], "thm") || src->kid[1]->nkid != 1 || !pc_tff_group_source(src)) {
    return NULL;
  }
  const PcGt *parents = src->kid[2];
  return parents->is_list && !parents->lossy && parents->nkid > 0 &&
         parents->nkid <= PC_TFF_MCL_LITS + 1 ? parents : NULL;
}

static int pc_tff_mcl_parent(PcTffCheck *check, const PcGt *cite, PcTffMixedClause *clause) {
  int id = pc_tff_checked_parent(check, cite);
  if (id < 0) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[id];
  return parent->role != PC_ROLE_CONJ && pc_tff_mcl_read(check, parent->formula, clause);
}

static void pc_tff_mcl_publish(const PcTffMixedClause *clause, I10Form *formula,
                                int avatar, PcTffClause *out) {
  *out = (PcTffClause){.n = clause->n, .binder = clause->nvars == 1 ? clause->vars[0] : NULL,
                        .formula = formula, .avatar_rule = avatar};
  for (int i = 0; i < clause->n; i++) {
    out->lits[i] = (PcTffLit){clause->lits[i]->a, clause->lits[i]->neg};
  }
}

static int pc_tff_mixed_clausal(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  const PcGt *parents = pc_tff_mcl_parents(record);
  if (!parents || parents->nkid != 2) {
    return 0;
  }
  const char *rule = record->source->kid[0]->functor;
  int resolution = strcmp(rule, "resolution") == 0;
  if (!resolution && strcmp(rule, "superposition") != 0) {
    return 0;
  }
  PcTffMixedClause a = {0}, b = {0}, after = {0};
  if (!pc_tff_mcl_parent(check, parents->kid[0], &a) || !pc_tff_mcl_parent(check, parents->kid[1], &b) ||
      !pc_tff_mcl_read(check, record->formula, &after)) {
    return 0;
  }
  pc_tff_mcl_rename(&a);
  pc_tff_mcl_rename(&b);
  int work = PC_TFF_MCL_WORK;
  int valid = resolution ? pc_tff_mcl_resolve(check, &a, &b, &after, &work) :
              pc_tff_mcl_superpose(check, &a, &b, &after, &work) ||
              pc_tff_mcl_superpose(check, &b, &a, &after, &work);
  if (valid) {
    pc_tff_mcl_publish(&after, record->formula, PC_TFF_AVATAR_NONE, out);
  }
  return valid;
}

static int pc_tff_mcl_guard(const I10Lit *lit, PcTffCheck *check) {
  return pc_tff_guard_id(check, (PcTffLit){lit->a, lit->neg});
}

static int pc_tff_mcl_definition(PcTffCheck *check, const PcTffRecord *record, int index,
                                  PcTffClause *out) {
  const PcGt *src = record->source;
  I10Form *formula = record->formula;
  if (!formula || !pc_tff_gt(src, "introduced", 3) || !pc_gt_single_definition(src, 1) ||
      formula->kind != I10F_EQUIV ||
      formula->n != 2 || formula->k[0]->kind != I10F_LIT) {
    return 0;
  }
  const I10Lit *head = formula->k[0]->lit;
  I10Term *term = head->a->l;
  if (head->neg || head->a->eq || term->var || !term->fun || term->nargs ||
      term->fool != I10X_PLAIN) {
    return 0;
  }
  const char *name = term->fun->name->base;
  int id = *i10_sm_slot(&check->pending_guards, name);
  if (!id || id > index || pc_tff_type(check, name) || *i10_sm_slot(&check->guards, name) ||
      !pc_tff_gt(src->kid[1]->kid[0]->kid[1]->kid[0], name, 0)) {
    return 0;
  }
  const PcTffRecord *decl = pc_tff_steps.v[id - 1];
  PcTffMixedClause body = {0};
  if (!decl->decl || decl->decl->nargs || !pc_tff_mcl_same_sort(decl->decl->res, "$o") ||
      !pc_tff_mcl_read(check, formula->k[1], &body)) {
    return 0;
  }
  for (int i = 0; i < body.n; i++) {
    if (pc_tff_mcl_guard(body.lits[i], check)) {
      return 0;
    }
  }
  pc_tff_mcl_publish(&body, formula, PC_TFF_AVATAR_NONE, out);
  *i10_sm_slot(&check->fresh_types, name) = id;
  *i10_sm_slot(&check->guards, name) = index + 1;
  check->introduced_count++;
  return 1;
}

static int pc_tff_mcl_guard_body(PcTffCheck *check, const PcGt *cite, int id,
                                  PcTffMixedClause *body) {
  if (!pc_tff_guard_cited(check, cite, id)) {
    return 0;
  }
  const PcTffRecord *definition = pc_tff_steps.v[id - 1];
  if (!definition->definition || !definition->formula || definition->formula->kind != I10F_EQUIV) {
    return 0;
  }
  return pc_tff_mcl_read(check, definition->formula->k[1], body);
}

static int pc_tff_mcl_component(PcTffCheck *check, const PcGt *cite, const PcTffMixedClause *out) {
  int work = PC_TFF_MCL_WORK;
  for (int i = 0; i < out->n; i++) {
    I10Lit *guard = out->lits[i];
    int id = pc_tff_mcl_guard(guard, check);
    PcTffMixedClause body = {0};
    if (!guard->neg || !pc_tff_mcl_guard_body(check, cite, id, &body) ||
        body.n + 1 != out->n || body.nvars != out->nvars) {
      continue;
    }
    body.lits[body.n++] = guard;
    if (pc_tff_mcl_same(body.lits, body.n, out, &work)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_mcl_split(PcTffCheck *check, const PcGt *parents,
                              const PcTffMixedClause *source, const PcTffMixedClause *out) {
  I10Lit *expanded[PC_TFF_MCL_LITS];
  int seen[PC_TFF_MCL_LITS];
  int next = 1, n = 0, variables = 0;
  for (int i = 0; i < out->n; i++) {
    I10Lit *guard = out->lits[i];
    int id = pc_tff_mcl_guard(guard, check);
    if (!id) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (id == seen[j]) {
        return 0;
      }
    }
    seen[i] = id;
    if (guard->neg) {
      if (n == PC_TFF_MCL_LITS) {
        return 0;
      }
      expanded[n++] = guard;
      continue;
    }
    PcTffMixedClause body = {0};
    if (next >= parents->nkid || !pc_tff_mcl_guard_body(check, parents->kid[next++], id, &body) ||
        body.n > PC_TFF_MCL_LITS - n || body.nvars > PC_TFF_MCL_VARS - variables) {
      return 0;
    }
    pc_tff_mcl_rename(&body);
    memcpy(expanded + n, body.lits, (size_t)body.n * sizeof *expanded);
    n += body.n;
    variables += body.nvars;
  }
  // An injective global renaming makes the quantified components
  // variable-disjoint in the source. Thus their universal closures are
  // legitimate independent alternatives of the original disjunction.
  int work = PC_TFF_MCL_WORK;
  return next == parents->nkid && variables == source->nvars &&
         pc_tff_mcl_same(expanded, n, source, &work);
}

static int pc_tff_mixed_avatar(PcTffCheck *check, const PcTffRecord *record, int index,
                                 PcTffClause *out) {
  if (record->definition) {
    return pc_tff_mcl_definition(check, record, index, out);
  }
  const PcGt *parents = pc_tff_mcl_parents(record);
  if (!parents) {
    return 0;
  }
  const char *rule = record->source->kid[0]->functor;
  if (strcmp(rule, "avatar_sat_refutation") == 0) {
    if (!i10_is_false(record->formula) || !check->guards.n || !pc_tff_avatar_close(check, parents)) {
      return 0;
    }
    *out = (PcTffClause){0};
    return 1;
  }
  int component = strcmp(rule, "avatar_component_clause") == 0;
  int split = strcmp(rule, "avatar_split_clause") == 0;
  if ((!component && !split && strcmp(rule, "avatar_contradiction_clause") != 0) ||
      (split ? parents->nkid < 2 : parents->nkid != 1)) {
    return 0;
  }
  PcTffMixedClause after = {0};
  if (!pc_tff_mcl_read(check, record->formula, &after)) {
    return 0;
  }
  if (component) {
    if (!pc_tff_mcl_component(check, parents->kid[0], &after)) {
      return 0;
    }
    pc_tff_mcl_publish(&after, record->formula, PC_TFF_GUARD_COMPONENT, out);
    return 1;
  }
  PcTffMixedClause source = {0};
  if (after.nvars || !pc_tff_mcl_parent(check, parents->kid[0], &source)) {
    return 0;
  }
  if (split) {
    if (!pc_tff_mcl_split(check, parents, &source, &after)) {
      return 0;
    }
  } else {
    int work = PC_TFF_MCL_WORK;
    if (source.nvars || !pc_tff_mcl_same(source.lits, source.n, &after, &work)) {
      return 0;
    }
    for (int i = 0; i < after.n; i++) {
      if (!after.lits[i]->neg || !pc_tff_mcl_guard(after.lits[i], check)) {
        return 0;
      }
    }
  }
  // pc_tff_avatar_close consumes the previously validated ground guard clauses.
  pc_tff_mcl_publish(&after, NULL, split ? PC_TFF_GUARD_SPLIT : PC_TFF_GUARD_CONFLICT, out);
  return 1;
}
