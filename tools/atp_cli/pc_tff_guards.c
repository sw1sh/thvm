// Publish a fresh Boolean name only after checking its closed body. Keep
// the body for component and split citations, never as an ordinary unit.
static int pc_tff_guard_id(PcTffCheck *check, PcTffLit lit) {
  I10Term *term = lit.atom->l;
  if (lit.atom->eq || term->var != NULL || term->fun == NULL || term->nargs != 0) {
    return 0;
  }
  return *i10_sm_slot(&check->guards, term->fun->name->base);
}

static int pc_tff_guard_definition(PcTffCheck *check, const PcTffRecord *record, int index) {
  const PcGt *src = record->source;
  I10Form *form = record->formula;
  if (!pc_tff_gt(src, "introduced", 3) || !pc_gt_single_definition(src, 1) ||
      form->kind != I10F_EQUIV || form->n != 2 || form->k[0]->kind != I10F_LIT) {
    return 0;
  }
  I10Lit *head = form->k[0]->lit;
  I10Term *term = head->a->l;
  if (head->neg || head->a->eq || term->var != NULL || term->fool != I10X_PLAIN ||
      term->fun == NULL || term->nargs != 0) {
    return 0;
  }
  const char *name = term->fun->name->base;
  int decl = *i10_sm_slot(&check->pending_guards, name);
  PcTffClause body = {0};
  if (!decl || pc_tff_type(check, name) != NULL ||
      !pc_tff_gt(src->kid[1]->kid[0]->kid[1]->kid[0], name, 0) ||
      !pc_tff_clause(check, form->k[1], &body) || body.n != (body.binder ? 2 : 1)) {
    return 0;
  }
  for (int i = 0; i < body.n; i++) {
    if (pc_tff_guard_id(check, body.lits[i])) {
      return 0;
    }
    if (body.binder) {
      // Both literals of the quantified component must share its one variable.
      I10Atom *atom = body.lits[i].atom;
      I10Vec vars = {0};
      i10_term_vars(atom->l, &vars);
      if (atom->eq) {
        i10_term_vars(atom->r, &vars);
      }
      if (!vars.n) {
        return 0;
      }
    }
  }
  body.formula = form;
  check->proof[index] = body;
  *i10_sm_slot(&check->fresh_types, name) = decl;
  *i10_sm_slot(&check->guards, name) = index + 1;
  check->introduced_count++;
  return 1;
}

static int pc_tff_guard_cited(PcTffCheck *check, const PcGt *citation, int id) {
  return id && pc_tff_gt(citation, ((PcTffRecord *)pc_tff_steps.v[id - 1])->name, 0) &&
         *i10_sm_slot(&check->checked, citation->functor) == id;
}

// A conditional equation may rewrite another component only under both
// assumptions. Strip exactly the two cited guards for the unit check.
static int pc_tff_component_demod(PcTffCheck *check, const PcTffClause *a,
                                  const PcTffClause *b, const PcTffClause *out) {
  if (a->avatar_rule != PC_TFF_GUARD_COMPONENT || b->avatar_rule != PC_TFF_GUARD_COMPONENT ||
      a->binder || b->binder || out->binder || a->n != 2 || b->n != 2 || out->n != 3) {
    return 0;
  }
  int i = pc_tff_guard_id(check, a->lits[0]) ? 0 : 1;
  int j = pc_tff_guard_id(check, b->lits[0]) ? 0 : 1;
  PcTffLit guards[] = {a->lits[i], b->lits[j], {0}};
  if (!guards[0].neg || !guards[1].neg || pc_tff_same_lit(guards[0], guards[1], 0)) {
    return 0;
  }
  PcTffClause left = {.n = 1, .lits = {a->lits[1 - i]}};
  PcTffClause right = {.n = 1, .lits = {b->lits[1 - j]}};
  for (int k = 0; k < out->n; k++) {
    if (!pc_tff_guard_id(check, out->lits[k])) {
      guards[2] = out->lits[k];
      PcTffClause unit = {.n = 1, .lits = {out->lits[k]}};
      return pc_tff_match_multiset(out, guards, 3, 0) &&
             (pc_tff_demodulate(&left, &right, &unit) || pc_tff_demodulate(&right, &left, &unit));
    }
  }
  return 0;
}

// Ground resolution may interleave the inherited guards with the remaining
// literals. Replace exactly one complementary pivot by the component's guard.
static int pc_tff_guard_resolution(PcTffCheck *check, const PcTffClause *component,
                                   const PcTffClause *parent, const PcTffClause *out) {
  if (component->avatar_rule != PC_TFF_GUARD_COMPONENT || component->n != 2 ||
      component->binder || parent->binder || out->binder || parent->n != out->n) {
    return 0;
  }
  int guard = pc_tff_guard_id(check, component->lits[0]) ? 0 : 1;
  PcTffLit pivot = component->lits[1 - guard];
  PcTffLit residual[PC_TFF_MAX_LITS];
  memcpy(residual, parent->lits, (size_t)parent->n * sizeof *residual);
  for (int i = 0; i < parent->n; i++) {
    if (pc_tff_opposite_pivots(pivot, parent->lits[i])) {
      residual[i] = component->lits[guard];
      if (pc_tff_match_multiset(out, residual, parent->n, 0)) {
        return 1;
      }
      residual[i] = parent->lits[i];
    }
  }
  return 0;
}

static int pc_tff_guard_inherited(const PcTffClause *parent, PcTffLit guard) {
  for (int i = 0; i < parent->n; i++) {
    if (pc_tff_same_lit(parent->lits[i], guard, 0)) {
      return 1;
    }
  }
  return 0;
}

// A component for G <=> (forall X. C(X)) can introduce ~G | C(X).
// Its converse would need an existential witness.
static int pc_tff_guard_component(PcTffCheck *check, const PcGt *citation, PcTffClause *out) {
  for (int i = 0; i < out->n; i++) {
    PcTffLit guard = out->lits[i];
    int id = pc_tff_guard_id(check, guard);
    if (!pc_tff_guard_cited(check, citation, id)) {
      continue;
    }
    const PcTffClause *body = &check->proof[id - 1];
    if (!body->binder) {
      return !out->binder && out->n == 2 &&
             pc_tff_same_lit(out->lits[1 - i], body->lits[0], !guard.neg);
    }
    if (!out->binder || !guard.neg || out->n != body->n + 1) {
      return 0;
    }
    PcTffClause renamed;
    pc_tff_substitute(body, i10_var_term(out->binder), &renamed);
    renamed.lits[renamed.n++] = guard;
    return pc_tff_match_multiset(out, renamed.lits, renamed.n, 0);
  }
  return 0;
}

// Two names for opposite ground units cover the Boolean cases. Require
// the cited component to introduce one of those exact units. This only
// licenses the positive disjunction, never a contradiction clause.
static int pc_tff_guard_coverage(PcTffCheck *check, const PcTffClause *component,
                                const PcGt *parents, const PcTffClause *out) {
  if (component->avatar_rule != PC_TFF_GUARD_COMPONENT || component->binder ||
      component->n != 2 || parents->nkid != 3 || out->n != 2) {
    return 0;
  }
  PcTffLit units[2];
  int linked = 0;
  for (int i = 0; i < 2; i++) {
    PcTffLit guard = out->lits[i];
    int id = pc_tff_guard_id(check, guard);
    if (guard.neg || !pc_tff_guard_cited(check, parents->kid[i + 1], id) ||
        check->proof[id - 1].binder) {
      return 0;
    }
    units[i] = check->proof[id - 1].lits[0];
    guard.neg = 1;
    PcTffLit pair[] = {units[i], guard};
    linked |= pc_tff_match_multiset(component, pair, 2, 0);
  }
  return linked && pc_tff_same_lit(units[0], units[1], 1);
}

static int pc_tff_guard_inference(PcTffCheck *check, const char *rule, const PcGt *parents,
                                  PcTffClause *out) {
  if (out->n == 0) {
    return 0;
  }
  if (strcmp(rule, "avatar_component_clause") == 0) {
    if (parents->nkid != 1 || !pc_tff_guard_component(check, parents->kid[0], out)) {
      return 0;
    }
    out->avatar_rule = PC_TFF_GUARD_COMPONENT;
    return 1;
  }
  int first = pc_tff_parent(check, parents->kid[0]);
  if (first < 0 || out->binder || ((PcTffRecord *)pc_tff_steps.v[first])->role == PC_ROLE_CONJ) {
    return 0;
  }
  const PcTffClause *parent = &check->proof[first];
  int split = strcmp(rule, "avatar_split_clause") == 0;
  if (split ? parents->nkid < 2 : parents->nkid != 1) {
    return 0;
  }
  if (split && out->n == 1 && !check->mixed_predicates &&
      (parent->binder || parent->n != 1 || parents->nkid != 2)) {
    return 0;
  }
  if (split && pc_tff_guard_coverage(check, parent, parents, out)) {
    out->avatar_rule = PC_TFF_GUARD_SPLIT;
    return 1;
  }
  PcTffLit expanded[PC_TFF_MAX_LITS];
  I10StrSet seen = {0};
  int next = 1, n = 0, quantified = 0;
  for (int i = 0; i < out->n; i++) {
    int id = pc_tff_guard_id(check, out->lits[i]);
    if (!id || n == PC_TFF_MAX_LITS) {
      return 0;
    }
    const char *key = ((PcTffRecord *)pc_tff_steps.v[id - 1])->name;
    if (i10_ss_has(&seen, key)) {
      return 0;
    }
    i10_ss_add(&seen, key);
    if (pc_tff_guard_inherited(parent, out->lits[i])) {
      expanded[n++] = out->lits[i];
    } else {
      if (!split || out->lits[i].neg || next >= parents->nkid ||
          !pc_tff_guard_cited(check, parents->kid[next], id)) {
        return 0;
      }
      const PcTffClause *body = &check->proof[id - 1];
      if (body->binder) {
        // Only one component may contain the parent's variable. All other
        // disjuncts must be ground to commute with the universal binder.
        if (!parent->binder || quantified || n + body->n > PC_TFF_MAX_LITS) {
          return 0;
        }
        PcTffClause renamed;
        pc_tff_substitute(body, i10_var_term(parent->binder), &renamed);
        memcpy(expanded + n, renamed.lits, (size_t)renamed.n * sizeof *expanded);
        n += renamed.n;
        quantified = 1;
      } else {
        expanded[n++] = body->lits[0];
      }
      next++;
    }
  }
  if (next != parents->nkid || quantified != (parent->binder != NULL) ||
      !pc_tff_match_multiset(parent, expanded, n, 0)) {
    return 0;
  }
  out->avatar_rule = split ? PC_TFF_GUARD_SPLIT : PC_TFF_GUARD_CONFLICT;
  return 1;
}

#define PC_TFF_GUARD_DEPTH 16

typedef struct {
  int width[PC_TFF_MAX_LITS + 1];
  int lits[PC_TFF_MAX_LITS + 1][PC_TFF_MAX_LITS];
  signed char *values;
  // Each cited clause forces at most one assignment along a branch.
  int trail[PC_TFF_MAX_LITS + 1 + PC_TFF_GUARD_DEPTH];
  int used;
  int n;
  int budget;
} PcTffGuardSat;

// Only a contradiction proves a branch. Satisfiable and exhausted branches
// both leave the certificate unverified. Siblings share the inspection limit.
static int pc_tff_guard_refuted(PcTffGuardSat *sat, int depth) {
  int pivot, changed;
  do {
    pivot = 0;
    changed = 0;
    for (int i = 0; i < sat->n; i++) {
      int open = 0, unit = 0;
      for (int j = 0; j < sat->width[i]; j++) {
        if (!sat->budget) {
          return 0;
        }
        sat->budget--;
        int lit = sat->lits[i][j];
        int val = sat->values[abs(lit)];
        if (val == (lit < 0 ? -1 : 1)) {
          open = -1;
          break;
        }
        if (!val) {
          open++;
          unit = lit;
        }
      }
      if (open == 0) {
        return 1;
      }
      if (open == 1) {
        sat->trail[sat->used++] = abs(unit);
        sat->values[abs(unit)] = unit < 0 ? -1 : 1;
        changed = 1;
      } else if (open > 1 && !pivot) {
        pivot = abs(unit);
      }
    }
  } while (changed);
  if (!pivot || !depth) {
    return 0;
  }
  int mark = sat->used;
  for (int sign = 1; sign >= -1; sign -= 2) {
    sat->trail[sat->used++] = pivot;
    sat->values[pivot] = (signed char)sign;
    if (!pc_tff_guard_refuted(sat, depth - 1)) {
      return 0;
    }
    while (sat->used > mark) {
      sat->values[sat->trail[--sat->used]] = 0;
    }
  }
  return 1;
}

// Only checked, explicitly cited split and conflict clauses enter the search.
static int pc_tff_guard_close(PcTffCheck *check, const PcGt *parents, int named) {
  PcTffGuardSat sat = {.n = parents->nkid, .budget = 1 << 20};
  I10StrSet seen = {0};
  int splits = 0;
  I10Vec atoms = {0};
  for (int i = 0; i < parents->nkid; i++) {
    const PcGt *citation = parents->kid[i];
    int id = pc_tff_parent(check, citation);
    if (id < 0 || i10_ss_has(&seen, citation->functor)) {
      return 0;
    }
    i10_ss_add(&seen, citation->functor);
    const PcTffClause *clause = &check->proof[id];
    int rule = clause->avatar_rule;
    if (rule == (named ? PC_TFF_GUARD_SPLIT : PC_TFF_AVATAR_SPLIT)) {
      splits++;
    } else if (rule != (named ? PC_TFF_GUARD_CONFLICT : PC_TFF_AVATAR_CONTRADICTION)) {
      return 0;
    }
    sat.width[i] = clause->n;
    for (int j = 0; j < clause->n; j++) {
      PcTffLit lit = clause->lits[j];
      int var;
      if (named) {
        var = pc_tff_guard_id(check, lit);
        if (!var) {
          return 0;
        }
      } else {
        // Inlined components have no names. Share only identical ground atoms.
        int k = 0;
        while (k < atoms.n && !tff_proof_eq_atom(atoms.v[k], lit.atom)) {
          k++;
        }
        if (k == PC_TFF_MAX_LITS) {
          return 0;
        }
        if (k == atoms.n) {
          i10_push(&atoms, lit.atom);
        }
        var = k + 1;
      }
      sat.lits[i][j] = lit.neg ? -var : var;
    }
  }
  if (!splits || splits == parents->nkid) {
    return 0;
  }
  int count = named ? pc_tff_steps.n : atoms.n;
  sat.values = i10_alloc((size_t)(count + 1) * sizeof *sat.values);
  return pc_tff_guard_refuted(&sat, named ? PC_TFF_GUARD_DEPTH : 0);
}
