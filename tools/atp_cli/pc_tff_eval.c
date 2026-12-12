enum { PC_TFF_EVAL_DEPTH = 96, PC_TFF_EVAL_WORK = 32768 };

typedef struct {
  I10Name *variable;
  I10Fun  *fun;
  int      nargs;
  TnPoly **args;
} PcTffEvalAtom;

typedef struct {
  I10VSet binders[2];
  I10Vec  atoms;
  int     work;
} PcTffEval;

static I10Name *pc_tff_eval_variable(const PcTffEval *eval, I10Name *var, int side) {
  for (int i = 0; i < eval->binders[side].n; i++) {
    if (var == eval->binders[side].v[i]) {
      return eval->binders[0].v[i];
    }
  }
  return NULL;
}

static TnPoly *pc_tff_eval_polynomial(PcTffEval *eval, I10Term *term, int side,
                                      int symbolic, int depth);

// Numbered atoms keep user symbol spelling out of monomial keys. Arguments
// of opaque applications are compared by exact integer polynomial identity.
static TnPoly *pc_tff_eval_atom(PcTffEval *eval, I10Term *term, int side, int depth) {
  I10Name *var = NULL;
  TnPoly **args = NULL;
  if (term->var != NULL) {
    var = pc_tff_eval_variable(eval, term->var, side);
    if (var == NULL) {
      return NULL;
    }
  } else if (term->nargs != 0) {
    args = i10_alloc((size_t)term->nargs * sizeof *args);
    for (int i = 0; i < term->nargs; i++) {
      args[i] = pc_tff_eval_polynomial(eval, term->args[i], side, 1, depth + 1);
      if (args[i] == NULL || g_tn_fail) {
        return NULL;
      }
    }
  }
  int id = 0;
  for (; id < eval->atoms.n; id++) {
    if (eval->work-- <= 0) {
      return NULL;
    }
    const PcTffEvalAtom *atom = eval->atoms.v[id];
    if (atom->variable != var || atom->fun != term->fun || atom->nargs != term->nargs) {
      continue;
    }
    int i = 0;
    while (i < term->nargs && pc_tff_equal_polynomials(atom->args[i], args[i])) {
      i++;
    }
    if (i == term->nargs) {
      break;
    }
  }
  if (id == eval->atoms.n) {
    if (id == TN_MAX) {
      return NULL;
    }
    PcTffEvalAtom *atom = i10_alloc(sizeof *atom);
    *atom = (PcTffEvalAtom){var, term->fun, term->nargs, args};
    i10_push(&eval->atoms, atom);
  }
  return tn_atom_key(TA_INT, term, i10_fmt("%d", id));
}

static TnPoly *pc_tff_eval_polynomial(PcTffEval *eval, I10Term *term, int side,
                                      int symbolic, int depth) {
  if (depth >= PC_TFF_EVAL_DEPTH || eval->work-- <= 0) {
    return NULL;
  }
  TaNum number;
  if (pc_tff_integer(term, &number)) {
    return tn_const(TA_INT, number);
  }
  int op = term->var == NULL ? pc_tff_ring_op(term) : -1;
  if (op < 0) {
    return symbolic ? pc_tff_eval_atom(eval, term, side, depth) : NULL;
  }
  TnPoly *a = pc_tff_eval_polynomial(eval, term->args[0], side, symbolic, depth + 1);
  if (a == NULL || g_tn_fail) {
    return NULL;
  }
  if (op == TA_NEG) {
    return tn_scale(a, tn_num(TA_INT, -1));
  }
  TnPoly *b = pc_tff_eval_polynomial(eval, term->args[1], side, symbolic, depth + 1);
  if (b == NULL || g_tn_fail) {
    return NULL;
  }
  if (op == TA_PROD) {
    return tn_mul(a, b);
  }
  if (a->n + b->n > TN_MAX) {
    return NULL;
  }
  if (op == TA_DIFF) {
    b = tn_scale(b, tn_num(TA_INT, -1));
  }
  return tn_add(a, b);
}

static int pc_tff_eval_term(PcTffEval *eval, I10Term *a, I10Term *b, int poly, int depth) {
  if (depth >= PC_TFF_EVAL_DEPTH || eval->work-- <= 0) {
    return 0;
  }
  g_tn_fail = 0;
  if (poly) {
    TnPoly *left = pc_tff_eval_polynomial(eval, a, 0, 1, depth);
    return left != NULL && !g_tn_fail &&
           pc_tff_equal_polynomials(left, pc_tff_eval_polynomial(eval, b, 1, 1, depth));
  }
  TaNum number;
  if (!a->var && pc_tff_ring_op(a) == TA_SUM) {
    for (int i = 0; i < 2; i++) {
      if (pc_tff_integer(a->args[i], &number) && !number.n &&
          pc_tff_eval_term(eval, a->args[1 - i], b, 0, depth + 1)) {
        return 1;
      }
    }
  }
  if (pc_tff_integer(b, &number)) {
    const TnPoly *value = pc_tff_eval_polynomial(eval, a, 0, 0, depth);
    return value != NULL && !g_tn_fail &&
           (value->n == 0 ? number.n == 0 :
            value->n == 1 && value->m[0]->n == 0 && value->m[0]->c.n == number.n);
  }
  if (a->var != NULL || b->var != NULL) {
    return a->var != NULL && b->var != NULL && a->var == pc_tff_eval_variable(eval, b->var, 1);
  }
  if (a->fun != b->fun || a->nargs != b->nargs) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_tff_eval_term(eval, a->args[i], b->args[i], 0, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_eval_literal(PcTffEval *eval, const I10Form *a, const I10Form *b, int poly) {
  if (a->kind != I10F_LIT || b->kind != I10F_LIT || a->lit->neg != b->lit->neg) {
    return 0;
  }
  const I10Atom *left = a->lit->a, *right = b->lit->a;
  if (left->eq != right->eq) {
    return 0;
  }
  if (left->eq) {
    return pc_tff_eval_term(eval, left->l, right->l, poly, 0) &&
           pc_tff_eval_term(eval, left->r, right->r, poly, 0);
  }
  I10Term *p = left->l, *q = right->l;
  if (p->fun != q->fun || p->nargs != q->nargs) {
    return 0;
  }
  for (int i = 0; i < p->nargs; i++) {
    if (!pc_tff_eval_term(eval, p->args[i], q->args[i], poly, 0)) {
      return 0;
    }
  }
  return 1;
}

// Reorienting a guarded equation can reorder its binders. The function
// arguments determine one renaming for the value and every signed guard.
static int pc_tff_eval_guard_equation(I10Form *before, I10Form *after) {
  PcTffGuardEquation a = {0}, b = {0};
  if (!pc_tff_guard_equation(before, &a) || !pc_tff_guard_equation(after, &b) ||
      a.head->fun != b.head->fun || a.count != b.count) {
    return 0;
  }
  PcTffEval eval = {.work = PC_TFF_EVAL_WORK, .binders = {{a.vars, 2}, {b.vars, 2}}};
  if (!pc_tff_eval_term(&eval, a.value, b.value, 1, 0)) {
    return 0;
  }
  for (int i = 0; i < a.count; i++) {
    I10Lit *x = a.guards[i], *y = b.guards[i];
    if (x->neg != y->neg ||
        !pc_tff_eval_term(&eval, x->a->l->args[0], y->a->l->args[0], 1, 0) ||
        !pc_tff_eval_term(&eval, x->a->l->args[1], y->a->l->args[1], 1, 0)) {
      return 0;
    }
  }
  return 1;
}

// On aligned positive unit equalities, cancel c from c+A = d+B.
// Both tails must survive verbatim, including arguments of opaque symbols.
static int pc_tff_eval_offset(const I10Atom *before, const I10Atom *after) {
  TaNum c[2];
  if (!before->eq || !after->eq || before->l->var || before->r->var ||
      pc_tff_ring_op(before->l) != TA_SUM || pc_tff_ring_op(before->r) != TA_SUM ||
      !pc_tff_integer(before->l->args[0], &c[0]) || !pc_tff_integer(before->r->args[0], &c[1])) {
    return 0;
  }
  I10Term *tail[2] = {before->l->args[1], before->r->args[1]};
  I10Term *result[2] = {after->l, after->r};
  for (int i = 0; i < 2; i++) {
    TaNum args[2] = {c[1 - i], c[i]}, delta;
    if (!ta_eval(TA_DIFF, TA_INT, args, &delta)) {
      return 0;
    }
    for (int j = 0; j < 2; j++) {
      if (!i10_eq_term(tail[i], result[j])) {
        continue;
      }
      I10Term *rhs = result[1 - j];
      if (delta.n != 0) {
        TaNum k;
        if (rhs->var || pc_tff_ring_op(rhs) != TA_SUM ||
            !pc_tff_integer(rhs->args[0], &k) || k.n != delta.n) {
          continue;
        }
        rhs = rhs->args[1];
      }
      if (i10_eq_term(tail[1 - i], rhs)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_tff_eval_formula(const I10Form *before, const I10Form *after, int poly) {
  PcTffEval eval = {.work = PC_TFF_EVAL_WORK};
  if (before->kind == I10F_ALL) {
    if (after->kind != I10F_ALL || before->vs.n != after->vs.n ||
        before->vs.n > PC_TFF_MAX_BINDERS) {
      return 0;
    }
    eval.binders[0] = before->vs;
    eval.binders[1] = after->vs;
    before = before->k[0];
    after = after->k[0];
  }
  if (!poly && eval.binders[0].n == 0 && before->kind == I10F_LIT &&
      before->lit->neg && before->lit->a->eq && after->kind == I10F_OR && after->n == 0) {
    return pc_tff_eval_term(&eval, before->lit->a->l, before->lit->a->r, 1, 0);
  }
  if (before->kind == I10F_OR) {
    if (!poly && eval.binders[0].n && before->n <= PC_TFF_MAX_LITS &&
        after->kind == I10F_OR && after->n >= 2 && before->n == after->n + 1) {
      int dropped = 0;
      for (int i = 0; i < before->n; i++) {
        const I10Form *lit = before->k[i];
        if (!dropped && lit->kind == I10F_LIT &&
            pc_tff_false_less((PcTffLit){lit->lit->a, lit->lit->neg})) {
          dropped = 1;
        } else if (i - dropped >= after->n ||
                   !pc_tff_eval_literal(&eval, lit, after->k[i - dropped], 0)) {
          return 0;
        }
      }
      return dropped;
    }
    if (before->n == 0 || before->n > PC_TFF_MAX_LITS ||
        after->kind != I10F_OR || before->n != after->n) {
      return 0;
    }
    for (int i = 0; i < before->n; i++) {
      if (!pc_tff_eval_literal(&eval, before->k[i], after->k[i], poly)) {
        return 0;
      }
    }
    return 1;
  }
  if (pc_tff_eval_literal(&eval, before, after, poly)) {
    return 1;
  }
  if (poly && before->kind == I10F_LIT && after->kind == I10F_LIT &&
      !before->lit->neg && !after->lit->neg && before->lit->a->eq && after->lit->a->eq) {
    I10Atom *a = before->lit->a, *b = after->lit->a;
    if (eval.binders[0].n) {
      if (pc_tff_eval_term(&eval, a->l, b->r, 1, 0) && pc_tff_eval_term(&eval, a->r, b->l, 1, 0)) {
        return 1;
      }
      I10Term *values[PC_TFF_MAX_BINDERS];
      I10Subst rename = {eval.binders[0].v, values, eval.binders[0].n};
      for (int i = 0; i < rename.n; i++) {
        values[i] = i10_var_term(eval.binders[1].v[i]);
      }
      a = i10_subst_lit(before->lit, &rename)->a;
    }
    return pc_tff_eval_offset(a, b);
  }
  return 0;
}

static int pc_tff_guarded_eval(PcTffCheck *check, const PcTffClause *clause) {
  if (pc_tff_guarded_ground(check, clause)) {
    for (int i = 0; i < clause->n; i++) {
      if (clause->lits[i].atom->eq) {
        return 1;
      }
    }
  }
  return 0;
}

// A false disequality disappears only when its two polynomials agree.
// A positive equation can instead be reoriented during numeric folding.
static int pc_tff_eval_guard_clause(const PcTffClause *before, const PcTffClause *out) {
  PcTffRewrite rewrite = {.rule = PC_TFF_EVALUATE};
  if (out->formula != NULL || out->binder != NULL) {
    return 0;
  }
  if (before->n == out->n + 1 && before->lits[0].neg && before->lits[0].atom->eq) {
    PcTffEval eval = {.work = PC_TFF_EVAL_WORK};
    I10Atom *eq = before->lits[0].atom;
    return pc_tff_match_multiset(out, before->lits + 1, out->n, 0) &&
           pc_tff_eval_term(&eval, eq->l, eq->r, 1, 0);
  }
  if (before->n != out->n) {
    return 0;
  }
  if (pc_tff_match_clause(before, out, &rewrite)) {
    return 1;
  }
  PcTffClause oriented = *out;
  for (int i = 0; i < out->n; i++) {
    I10Atom *eq = out->lits[i].atom;
    if (eq->eq && !out->lits[i].neg) {
      I10Atom flipped = {.eq = 1, .l = eq->r, .r = eq->l};
      oriented.lits[i].atom = &flipped;
      if (!pc_tff_same_clause(before, &oriented) && pc_tff_match_clause(before, &oriented, &rewrite)) {
        return 1;
      }
      oriented.lits[i].atom = eq;
    }
  }
  return 0;
}

static int pc_tff_eval(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  const PcGt *src = record->source;
  const PcGt *info = src->kid[1];
  const PcGt *parents = src->kid[2];
  int poly = pc_tff_gt(src->kid[0], "polynomial_evaluation", 0);
  if ((!poly && !pc_tff_gt(src->kid[0], "evaluation", 0)) ||
      record->role != PC_ROLE_PLAIN || !pc_tff_status(info, "thm") || info->nkid != 1 ||
      !parents->is_list || parents->lossy || parents->nkid != 2 ||
      !pc_tff_theory_arithmetic(parents->kid[1])) {
    return 0;
  }
  int index = pc_tff_checked_parent(check, parents->kid[0]);
  if (index < 0) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[index];
  if (parent->role == PC_ROLE_CONJ || !pc_tff_prepare(check, record->formula, out, 1)) {
    return 0;
  }
  if (!poly && pc_tff_guarded_eval(check, &check->proof[index])) {
    return pc_tff_eval_guard_clause(&check->proof[index], out);
  }
  I10Form *before = check->proof[index].formula;
  if (before == NULL) {
    before = pc_tff_normalized(check, parent->formula);
  }
  I10Form *after = out->formula;
  if (after == NULL) {
    after = pc_tff_normalized(check, record->formula);
  }
  return before && after && (pc_tff_eval_formula(before, after, poly) ||
                             (poly && pc_tff_eval_guard_equation(before, after)));
}
