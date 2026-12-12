// Small typed clauses. Keep the permutation search bounded, with one
// renaming for the entire conclusion including all branch assumptions.
enum { PC_TFF_CL_WIDTH = 6, PC_TFF_CL_VARS = 4 };

typedef struct {
  I10VSet vars;
  I10Lit *lit[PC_TFF_CL_WIDTH];
  int     n;
} PcTffClausal;

static int pc_tff_cl_body(I10Form *body, PcTffClausal *cl) {
  if (!body) {
    return 0;
  }
  cl->vars = pc_tff_strip_universal(&body);
  cl->n = body->kind == I10F_OR ? body->n : 1;
  if (cl->vars.n > PC_TFF_CL_VARS || cl->n < 1 || cl->n > PC_TFF_CL_WIDTH) {
    return 0;
  }
  for (int i = 0; i < cl->n; i++) {
    I10Form *part = body->kind == I10F_OR ? body->k[i] : body;
    if (part->kind != I10F_LIT) {
      return 0;
    }
    cl->lit[i] = part->lit;
  }
  return i10_free(body).n == cl->vars.n;
}

static int pc_tff_cl_read(PcTffCheck *check, const PcTffRecord *record, PcTffClausal *cl) {
  return pc_tff_cl_body(pc_tff_normalized(check, record->formula), cl);
}

static int pc_tff_cl_atom(I10Atom *a, I10Atom *b, I10Subst *subst) {
  return a->eq == b->eq && pc_tff_match_pattern(a->l, b->l, subst) &&
         (!a->eq || pc_tff_match_pattern(a->r, b->r, subst));
}

static int pc_tff_cl_permute(I10Lit **lits, const PcTffClausal *out, int next, unsigned used,
                             I10Subst *rename) {
  if (next == out->n) {
    for (int i = 0; i < rename->n; i++) {
      I10Term *term = rename->to[i];
      if (!term || !term->var) {
        return 0;
      }
      for (int j = 0; j < i; j++) {
        if (rename->to[j]->var == term->var) {
          return 0;
        }
      }
    }
    return 1;
  }
  for (int i = 0; i < out->n; i++) {
    if ((used & (1u << i)) || lits[next]->neg != out->lit[i]->neg) {
      continue;
    }
    I10Term *images[PC_TFF_CL_VARS];
    memcpy(images, rename->to, (size_t)rename->n * sizeof *images);
    I10Subst trial = {rename->from, images, rename->n};
    if (pc_tff_cl_atom(lits[next]->a, out->lit[i]->a, &trial) &&
        pc_tff_cl_permute(lits, out, next + 1, used | (1u << i), &trial)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_cl_result(I10Lit **lits, int n, const PcTffClausal *out) {
  if (n != out->n) {
    return 0;
  }
  I10Vec names = {0};
  for (int i = 0; i < n; i++) {
    i10_lit_vars(lits[i], &names);
  }
  I10VSet vars = i10_vs_of((I10Name **)names.v, names.n);
  I10Term *images[PC_TFF_CL_VARS] = {0};
  I10Subst rename = {vars.v, images, vars.n};
  return vars.n == out->vars.n && pc_tff_cl_permute(lits, out, 0, 0u, &rename);
}

// Each side can supply a variable for a different position. Apply both
// substitutions simultaneously and recheck the complete pivot. Chained
// bindings that would need a further substitution remain unsupported.
static int pc_tff_cl_pivot(I10Term *a, I10Term *b, I10Subst *sa, I10Subst *sb) {
  if (a->var) {
    return pc_tff_match_pattern(a, b, sa);
  }
  if (b->var) {
    return pc_tff_match_pattern(b, a, sb);
  }
  if (a->fun != b->fun || a->nargs != b->nargs) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_tff_cl_pivot(a->args[i], b->args[i], sa, sb)) {
      return 0;
    }
  }
  return 1;
}

static void pc_tff_cl_complete(I10Subst *subst) {
  for (int k = 0; k < subst->n; k++) {
    if (!subst->to[k]) {
      subst->to[k] = i10_var_term(subst->from[k]);
    }
  }
}

static int pc_tff_cl_resolve(const PcTffClausal *a, const PcTffClausal *b,
                             const PcTffClausal *out) {
  if (a->n + b->n != out->n + 2) {
    return 0;
  }
  for (int i = 0; i < a->n; i++) {
    for (int j = 0; j < b->n; j++) {
      I10Term *left[PC_TFF_CL_VARS] = {0}, *right[PC_TFF_CL_VARS] = {0};
      I10Subst sa = {a->vars.v, left, a->vars.n};
      I10Subst sb = {b->vars.v, right, b->vars.n};
      I10Atom *x = a->lit[i]->a, *y = b->lit[j]->a;
      if (a->lit[i]->neg == b->lit[j]->neg || x->eq != y->eq ||
          !pc_tff_cl_pivot(x->l, y->l, &sa, &sb) ||
          (x->eq && !pc_tff_cl_pivot(x->r, y->r, &sa, &sb))) {
        continue;
      }
      pc_tff_cl_complete(&sa);
      pc_tff_cl_complete(&sb);
      if (!tff_proof_eq_atom(i10_subst_lit(a->lit[i], &sa)->a, i10_subst_lit(b->lit[j], &sb)->a)) {
        continue;
      }
      I10Lit *lits[PC_TFF_CL_WIDTH];
      int n = 0;
      for (int k = 0; k < a->n; k++) {
        if (k != i) {
          lits[n++] = i10_subst_lit(a->lit[k], &sa);
        }
      }
      for (int k = 0; k < b->n; k++) {
        if (k != j) {
          lits[n++] = i10_subst_lit(b->lit[k], &sb);
        }
      }
      if (pc_tff_cl_result(lits, n, out)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_tff_cl_evaluate(const PcTffClausal *a, const PcTffClausal *out) {
  if (a->vars.n || a->n != out->n + 1) {
    return 0;
  }
  for (int i = 0; i < a->n; i++) {
    I10Lit  *lit = a->lit[i];
    I10Term *t   = lit->a->l;
    if (lit->neg || lit->a->eq || strcmp(t->fun->name->base, "\x03$less") != 0 ||
        !i10_eq_term(t->args[0], t->args[1])) {
      continue;
    }
    I10Lit *lits[PC_TFF_CL_WIDTH];
    int n = 0;
    for (int j = 0; j < a->n; j++) {
      if (j != i) {
        lits[n++] = a->lit[j];
      }
    }
    if (pc_tff_cl_result(lits, n, out)) {
      return 1;
    }
  }
  return 0;
}

// Rewrite a single application of a binary projection under a side literal.
// Its arguments instantiate both the replacement and the side literal.
static I10Term *pc_tff_cl_project(I10Term *term, I10Atom *eq, I10Subst *subst, int depth) {
  if (term->var || depth > 4 || term->nargs > 4) {
    return NULL;
  }
  if (term->fun == eq->l->fun) {
    if (!pc_tff_match_pattern(eq->l, term, subst)) {
      return NULL;
    }
    return i10_subst_term(eq->r, subst);
  }
  for (int i = 0; i < term->nargs; i++) {
    I10Term *child = pc_tff_cl_project(term->args[i], eq, subst, depth + 1);
    if (child) {
      I10Term *args[4];
      memcpy(args, term->args, (size_t)term->nargs * sizeof *args);
      args[i] = child;
      return i10_app(term->fun, args, term->nargs);
    }
  }
  return NULL;
}

static int pc_tff_cl_superpose(const PcTffClausal *a, const PcTffClausal *b,
                               const PcTffClausal *out) {
  if (a->n != 2 || a->vars.n != 2 || b->n != 2) {
    return 0;
  }
  int index = a->lit[0]->a->eq ? 0 : 1;
  I10Atom *eq = a->lit[index]->a;
  I10Lit *side = a->lit[1 - index];
  if (a->lit[index]->neg || !eq->eq || eq->l->var || eq->l->nargs != 2 ||
      !eq->l->args[0]->var || !eq->l->args[1]->var ||
      eq->l->args[0]->var == eq->l->args[1]->var || !eq->r->var ||
      side->a->eq || side->neg || strcmp(side->a->l->fun->name->base, "\x03$less") != 0) {
    return 0;
  }
  for (int i = 0; i < b->n; i++) {
    I10Term *images[2] = {0};
    I10Subst subst = {a->vars.v, images, 2};
    I10Lit *target = b->lit[i];
    I10Term *left = pc_tff_cl_project(target->a->l, eq, &subst, 0);
    if (!left) {
      continue;
    }
    I10Lit *changed = i10_lit(target->neg, i10_atom(target->a->eq, left, target->a->r));
    I10Lit *guard = i10_subst_lit(side, &subst);
    I10Lit *lits[] = {guard, b->lit[1 - i], changed};
    int duplicate = changed->neg == guard->neg && tff_proof_eq_atom(changed->a, guard->a);
    if (pc_tff_cl_result(lits, 3 - duplicate, out)) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_cl_unit_pivot(PcTffCheck *check, const PcTffClausal *from,
                                const PcTffClausal *after, int resolve);

static int pc_tff_clausal(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  const PcGt *src = record->source;
  if (record->role != PC_ROLE_PLAIN || record->definition || !record->formula ||
      !pc_tff_gt(src, "inference", 3) || !pc_tff_status(src->kid[1], "thm") ||
      src->kid[1]->nkid != 1) {
    return 0;
  }
  const PcGt *parents = src->kid[2];
  int resolve = pc_tff_gt(src->kid[0], "resolution", 0);
  int evaluate = pc_tff_gt(src->kid[0], "evaluation", 0);
  if ((!resolve && !evaluate && !pc_tff_gt(src->kid[0], "superposition", 0)) ||
      !parents->is_list || parents->lossy || parents->nkid != 2 ||
      (evaluate && !pc_tff_theory_arithmetic(parents->kid[1]))) {
    return 0;
  }
  PcTffClausal from[2], after = {0};
  for (int i = 0; i < (evaluate ? 1 : 2); i++) {
    int id = pc_tff_checked_parent(check, parents->kid[i]);
    if (id < 0) {
      return 0;
    }
    const PcTffRecord *parent = pc_tff_steps.v[id];
    if (parent->role == PC_ROLE_CONJ || !pc_tff_cl_read(check, parent, &from[i])) {
      return 0;
    }
  }
  PcTffClause candidate = {0};
  if (!pc_tff_prepare(check, record->formula, &candidate, 1) ||
      (!(resolve && i10_is_false(record->formula)) && !pc_tff_cl_read(check, record, &after))) {
    return 0;
  }
  int valid = evaluate ? pc_tff_cl_evaluate(&from[0], &after) :
              resolve ? (after.n && (pc_tff_cl_resolve(&from[0], &from[1], &after) ||
                                     pc_tff_cl_resolve(&from[1], &from[0], &after))) :
                        pc_tff_cl_superpose(&from[0], &from[1], &after);
  if (!valid && !evaluate) {
    valid = pc_tff_cl_unit_pivot(check, from, &after, resolve);
  }
  if (valid) {
    *out = candidate;
  }
  return valid;
}
