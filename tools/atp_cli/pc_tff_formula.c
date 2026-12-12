#define PC_TFF_MAX_BINDERS 64

static I10Form *pc_tff_negate_form(I10Form *formula) {
  if (formula->kind == I10F_LIT) {
    return i10_flit(i10_lit(!formula->lit->neg, formula->lit->a));
  }
  return i10_nt(formula);
}

static I10Form *pc_tff_join_form(int kind, I10Form **kids, int n) {
  I10Vec flat = {0};
  for (int i = 0; i < n; i++) {
    I10Form *part = kids[i];
    if (part->kind == kind) {
      for (int j = 0; j < part->n; j++) {
        i10_push(&flat, part->k[j]);
      }
    } else {
      i10_push(&flat, part);
    }
  }
  return i10_flist(kind, (I10Form **)flat.v, flat.n);
}

static I10Form *pc_tff_normalized_form(PcTffCheck *check, const I10Form *formula,
                                        I10Name **bound, int n) {
  switch (formula->kind) {
    case I10F_LIT: {
      I10Lit *lit = formula->lit;
      I10Atom *atom = lit->a;
      if (!pc_tff_atom_sorted(check, atom, bound, n, 1)) {
        return NULL;
      }
      I10Term *term = atom->l;
      int greater = !atom->eq && !strcmp(term->fun->name->base, "\x03$greater");
      int reverse = greater || (!atom->eq && !strcmp(term->fun->name->base, "\x03$lesseq"));
      if (reverse || (!atom->eq && !strcmp(term->fun->name->base, "\x03$greatereq"))) {
        I10Term *args[] = {term->args[reverse], term->args[!reverse]};
        I10Term *strict = i10_app(i10_symbol("\x03$less", 2, 1), args, 2);
        return i10_flit(i10_lit(greater ? lit->neg : !lit->neg, i10_atom(0, strict, NULL)));
      }
      return i10_flit(lit);
    }
    case I10F_EX:
    case I10F_ALL: {
      I10VSet vars = formula->vs;
      if (vars.n == 0 || vars.n > PC_TFF_MAX_BINDERS - n) {
        return NULL;
      }
      for (int i = 0; i < vars.n; i++) {
        I10Name *var = vars.v[i];
        if (!pc_tff_value_sort(check, var->sort)) {
          return NULL;
        }
        for (int j = 0; j < n; j++) {
          if (strcmp(bound[j]->base, var->base) == 0) {
            return NULL;
          }
        }
        bound[n++] = var;
      }
      I10Form *body = pc_tff_normalized_form(check, formula->k[0], bound, n);
      if (body != NULL && formula->kind == I10F_EX) {
        // Use the negative universal form checked by the Skolem witness rule.
        return pc_tff_negate_form(i10_fq(I10F_ALL, vars, pc_tff_negate_form(body)));
      }
      return body != NULL ? i10_fq(I10F_ALL, vars, body) : NULL;
    }
    case I10F_CONN:
      if (formula->conn != I10C_IMPLIES) {
        return NULL;
      }
      break;
    case I10F_NOT:
    case I10F_AND:
    case I10F_OR:
    case I10F_EQUIV:
      break;
    default:
      return NULL;
  }
  I10Form **kids = i10_alloc((size_t)formula->n * sizeof *kids);
  for (int i = 0; i < formula->n; i++) {
    kids[i] = pc_tff_normalized_form(check, formula->k[i], bound, n);
    if (kids[i] == NULL) {
      return NULL;
    }
  }
  if (formula->kind == I10F_CONN) {
    kids[0] = pc_tff_negate_form(kids[0]);
    return pc_tff_join_form(I10F_OR, kids, 2);
  }
  if (formula->kind == I10F_NOT) {
    return pc_tff_negate_form(kids[0]);
  }
  if (formula->kind == I10F_AND || formula->kind == I10F_OR) {
    return pc_tff_join_form(formula->kind, kids, formula->n);
  }
  return i10_flist(formula->kind, kids, formula->n);
}

static I10Form *pc_tff_normalized(PcTffCheck *check, const I10Form *formula) {
  I10Name *bound[PC_TFF_MAX_BINDERS];
  return pc_tff_normalized_form(check, formula, bound, 0);
}

enum { PC_TFF_EXACT, PC_TFF_INPUT, PC_TFF_NORMALIZED_INPUT, PC_TFF_BOUND_CLAUSE, PC_TFF_RING_BOUND };

// Direct file records may print x-y as x+(-y) and unary minus on
// a numeral as a signed numeral, even inside an application.
static int pc_tff_input_term(I10Term *a, I10Term *b) {
  if (a->var != NULL || b->var != NULL) {
    return a->var != NULL && a->var == b->var;
  }
  if (pc_tff_ring_op(a) == TA_NEG && pc_tff_ring_op(b) != TA_NEG) {
    TaNum x, y, minus;
    return pc_tff_integer(a->args[0], &x) && pc_tff_integer(b, &y) &&
           ta_eval(TA_NEG, TA_INT, &x, &minus) && minus.n == y.n;
  }
  if (pc_tff_ring_op(a) == TA_DIFF && pc_tff_ring_op(b) == TA_SUM) {
    I10Term *sub = a->args[1], *neg = b->args[1];
    if (!pc_tff_input_term(a->args[0], b->args[0])) {
      return 0;
    }
    if (neg->var == NULL && pc_tff_ring_op(neg) == TA_NEG) {
      return pc_tff_input_term(sub, neg->args[0]);
    }
    TaNum x, y, minus;
    return pc_tff_integer(sub, &x) && pc_tff_integer(neg, &y) &&
           ta_eval(TA_NEG, TA_INT, &x, &minus) && minus.n == y.n;
  }
  if (a->nargs != b->nargs || i10_cmp_name(a->fun->name, b->fun->name) != 0) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_tff_input_term(a->args[i], b->args[i])) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_input_polynomial(I10Term *a, I10Term *b);
static int pc_tff_same_bound(I10Term *a, I10Term *b);

// A = B - k can be printed as A + k = B under the same binder.
static int pc_tff_moved_offset(const I10Atom *before, const I10Atom *after) {
  I10Term *diff = before->r, *sum = after->l;
  TaNum k;
  return !diff->var && !sum->var && pc_tff_ring_op(diff) == TA_DIFF &&
         pc_tff_ring_op(sum) == TA_SUM && pc_tff_integer(diff->args[1], &k) &&
         i10_eq_term(diff->args[1], sum->args[1]) &&
         i10_eq_term(before->l, sum->args[0]) && i10_eq_term(diff->args[0], after->r);
}

static I10Term *pc_tff_signed_less(const I10Form *form, int neg) {
  if (form->kind != I10F_LIT || form->lit->neg != neg || form->lit->a->eq) {
    return NULL;
  }
  I10Term *term = form->lit->a->l;
  return term->fun != NULL && strcmp(term->fun->name->base, "\x03$less") == 0 ? term : NULL;
}

// For the quotient bounds guarded by X >= 0, move the unit offset from
// X - 1 <= T to X <= T + 1 in the same conjunct position.
static int pc_tff_quant_bound(const I10Form *a, const I10Form *b, I10Subst renaming) {
  if (a->n != 2 || a->k[1]->kind != I10F_AND || a->k[1]->n != 2 ||
      b->k[1]->kind != I10F_AND || b->k[1]->n != 2) {
    return 0;
  }
  I10Term *guard = pc_tff_signed_less(a->k[0], 0);
  I10Term *kept = pc_tff_signed_less(b->k[0], 0);
  I10Name *x = renaming.from[0];
  TaNum zero, one;
  if (guard == NULL || kept == NULL || guard->args[0]->var != x ||
      !pc_tff_integer(guard->args[1], &zero) || zero.n != 0 ||
      !i10_eq_term(i10_subst_term(guard, &renaming), kept)) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    I10Term *lower = pc_tff_signed_less(a->k[1]->k[i], 1);
    I10Term *upper = pc_tff_signed_less(a->k[1]->k[1 - i], 1);
    I10Term *shift = pc_tff_signed_less(b->k[1]->k[i], 1);
    I10Term *same = pc_tff_signed_less(b->k[1]->k[1 - i], 1);
    if (lower == NULL || upper == NULL || shift == NULL || same == NULL) {
      return 0;
    }
    I10Term *diff = lower->args[1], *sum = shift->args[0];
    if (upper->args[0]->var == x && i10_eq_term(lower->args[0], upper->args[1]) &&
        i10_eq_term(i10_subst_term(upper, &renaming), same) &&
        diff->var == NULL && pc_tff_ring_op(diff) == TA_DIFF && diff->args[0]->var == x &&
        pc_tff_integer(diff->args[1], &one) && one.n == 1 &&
        sum->var == NULL && pc_tff_ring_op(sum) == TA_SUM &&
        i10_eq_term(sum->args[0], same->args[1]) && i10_eq_term(sum->args[1], diff->args[1]) &&
        shift->args[1]->var == renaming.to[0]->var) {
      return 1;
    }
  }
  return 0;
}

static int pc_tff_ring_difference(I10Term *a, I10Term *b, int unit) {
  I10Fun *diff = i10_symbol("\x03$difference", 2, 0);
  I10Term *lhs = i10_app(diff, a->args, 2);
  I10Term *rhs = i10_app(diff, b->args, 2);
  if (unit) {
    I10Term *one = i10_app(i10_symbol("\x01" "1", 0, 0), NULL, 0);
    rhs = i10_app(i10_symbol("\x03$sum", 2, 0), (I10Term *[]){rhs, one}, 2);
  }
  return pc_tff_input_polynomial(lhs, rhs);
}

static int pc_tff_same_form_scoped(const I10Form *a, const I10Form *b, I10Subst renaming,
                                    int mode) {
  if (a->kind != b->kind || a->n != b->n || a->kind == I10F_CONN || a->kind == I10F_EX) {
    return 0;
  }
  if (a->kind == I10F_LIT) {
    I10Lit *am = i10_subst_lit(a->lit, &renaming);
    I10Atom *left = am->a, *right = b->lit->a;
    if (am->neg != b->lit->neg || left->eq != right->eq) {
      return 0;
    }
    if (mode == PC_TFF_RING_BOUND) {
      return tff_proof_eq_atom(left, right) ||
             (!left->eq && left->l->fun == right->l->fun &&
              !strcmp(left->l->fun->name->base, "\x03$less") &&
              pc_tff_ring_difference(left->l, right->l, 0));
    }
    if (mode == PC_TFF_BOUND_CLAUSE) {
      return tff_proof_eq_atom(left, right) || (!left->eq && pc_tff_same_bound(left->l, right->l));
    }
    if (mode == PC_TFF_NORMALIZED_INPUT) {
      if (!left->eq && renaming.n == 0) {
        return pc_tff_same_bound(left->l, right->l);
      }
      return !am->neg && left->eq &&
             ((i10_eq_term(left->l, right->l) && pc_tff_input_polynomial(left->r, right->r)) ||
              (renaming.n == 1 && pc_tff_moved_offset(left, right)));
    }
    if (mode == PC_TFF_INPUT) {
      return pc_tff_input_term(left->l, right->l) &&
             (!left->eq || pc_tff_input_term(left->r, right->r));
    }
    return tff_proof_eq_atom(left, right);
  }
  if (mode == PC_TFF_BOUND_CLAUSE) {
    return 0;
  }
  // A piecewise definition can expand both right sides independently.
  // Match the guard and head in each branch under the same binder map.
  if (mode == PC_TFF_NORMALIZED_INPUT && a->kind == I10F_AND && a->n == 2 && renaming.n == 1) {
    for (int i = 0; i < 2; i++) {
      const I10Form *p = a->k[i], *q = b->k[i];
      if (p->kind != I10F_OR || q->kind != I10F_OR || p->n != 2 || q->n != 2 ||
          !pc_tff_signed_less(p->k[0], i) ||
          !pc_tff_same_form_scoped(p->k[0], q->k[0], renaming, PC_TFF_EXACT) ||
          p->k[1]->kind != I10F_LIT || !p->k[1]->lit->a->eq ||
          !pc_tff_same_form_scoped(p->k[1], q->k[1], renaming, PC_TFF_NORMALIZED_INPUT)) {
        return 0;
      }
    }
    return 1;
  }
  if (mode == PC_TFF_NORMALIZED_INPUT && a->kind == I10F_OR && renaming.n == 1) {
    return pc_tff_quant_bound(a, b, renaming);
  }
  if (mode == PC_TFF_NORMALIZED_INPUT && a->kind == I10F_OR && renaming.n == 0) {
    mode = PC_TFF_BOUND_CLAUSE;
  } else if (mode == PC_TFF_NORMALIZED_INPUT && a->kind != I10F_ALL) {
    return 0;
  }
  if (a->kind == I10F_ALL) {
    if (a->vs.n != b->vs.n || a->vs.n > PC_TFF_MAX_BINDERS - renaming.n) {
      return 0;
    }
    for (int i = 0; i < a->vs.n; i++) {
      I10Name *from = a->vs.v[i], *to = b->vs.v[i];
      if (from->sort == NULL || to->sort == NULL || strcmp(from->sort, to->sort) != 0) {
        return 0;
      }
      renaming.from[renaming.n] = from;
      renaming.to[renaming.n++] = i10_var_term(to);
    }
  }
  for (int i = 0; i < a->n; i++) {
    if (!pc_tff_same_form_scoped(a->k[i], b->k[i], renaming, mode)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_match_formula(const I10Form *a, const I10Form *b, int mode) {
  I10Name *from[PC_TFF_MAX_BINDERS];
  I10Term *to[PC_TFF_MAX_BINDERS];
  return a != NULL && b != NULL && pc_tff_same_form_scoped(a, b, (I10Subst){from, to, 0}, mode);
}

static int pc_tff_same_formula(const I10Form *a, const I10Form *b) {
  return pc_tff_match_formula(a, b, PC_TFF_EXACT);
}
