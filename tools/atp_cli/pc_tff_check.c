#define PC_TFF_MAX_LITS 64

enum {
  PC_TFF_AVATAR_NONE, PC_TFF_AVATAR_SPLIT, PC_TFF_AVATAR_CONTRADICTION,
  PC_TFF_GUARD_COMPONENT, PC_TFF_GUARD_SPLIT, PC_TFF_GUARD_CONFLICT
};

typedef struct {
  I10Atom *atom;
  int      neg;
} PcTffLit;

typedef struct {
  PcTffLit    lits[PC_TFF_MAX_LITS];
  int         n;
  I10Name    *binder;
  I10Form    *formula;
  const char *axiom;
  int         avatar_rule;
} PcTffClause;

typedef struct {
  I10StrMap    types;
  I10StrMap    originals;
  I10StrMap    checked;
  I10StrMap    pending_types;
  I10StrMap    pending_guards;
  I10StrMap    guards;
  I10StrMap    pending_ins;
  I10StrMap    ins;
  I10StrMap    fresh_types;
  int          pending_count;
  int          introduced_count;
  int          allow_pending;
  int          allow_pending_ins;
  int          mixed_euf;
  int          mixed_predicates;
  int          ring_predicates;
  I10Atom     *truth;
  PcTffClause **inputs;
  PcTffClause *proof;
} PcTffCheck;

static int pc_tff_int_decl(const I10Decl *decl);
static int pc_tff_typecheck_originals(void);
static int pc_tf0_ground_profile(void);
static int pc_tf0_ground(int debug);
static int pc_tff_check_signature(int real, PcTffCheck *sorted);
static int pc_tff_scalar_file(const PcGt *src, const char *name, int normalized);

static I10Decl *pc_tff_type(PcTffCheck *check, const char *name) {
  int id = *i10_sm_slot(&check->types, name);
  if (id != 0) {
    return ((PcTffRecord *)pc_tff_inputs.v[id - 1])->decl;
  }
  id = *i10_sm_slot(&check->fresh_types, name);
  return id == 0 ? NULL : ((PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
}

static int pc_tff_integer(const I10Term *term, TaNum *num) {
  if (term->var != NULL || term->fun == NULL) {
    return 0;
  }
  const char *name = term->fun->name->base;
  return name[0] == '\x01' && ta_parse(name + 1, num) && num->s == TA_INT;
}

static int pc_tff_ring_op(const I10Term *term) {
  const char *name = term->fun->name->base;
  int op = name[0] == '\x03' ? ta_op_ix(name + 1) : -1;
  if (op == TA_SUM || op == TA_DIFF || op == TA_PROD || op == TA_NEG) {
    return op;
  }
  return -1;
}

static int pc_tff_value_sort(PcTffCheck *check, const char *name) {
  if (name == NULL) {
    return 0;
  }
  if (strcmp(name, "$int") == 0) {
    return 1;
  }
  if (!check->mixed_euf && !check->mixed_predicates) {
    return 0;
  }
  const I10Decl *decl = pc_tff_type(check, name);
  return decl && decl->is_sort;
}

static int pc_tff_sorted(PcTffCheck *check, const I10Term *term, const char *sort,
                         I10Name *const *bound, int n, int allow_nonstrict) {
  if (term->var != NULL) {
    for (int i = 0; i < n; i++) {
      if (term->var == bound[i]) {
        const char *expected = (check->mixed_euf || check->mixed_predicates) ? bound[i]->sort : "$int";
        return expected && strcmp(sort, expected) == 0;
      }
    }
    return 0;
  }
  if (term->fool != I10X_PLAIN || term->fun == NULL) {
    return 0;
  }
  const char *name = term->fun->name->base;
  if (name[0] == '\x01') {
    TaNum num;
    return term->nargs == 0 && strcmp(sort, "$int") == 0 && pc_tff_integer(term, &num);
  }
  const char *const *args = NULL;
  if (name[0] == '\x03') {
    if (check->mixed_euf || (check->mixed_predicates && strcmp(name, "\x03$less") != 0)) {
      return 0;
    }
    int op = pc_tff_ring_op(term);
    if (strcmp(name, "\x03$less") == 0) {
      op = TA_LESS;
    } else if (allow_nonstrict && strcmp(name, "\x03$greater") == 0) {
      op = TA_GREATER;
    } else if (allow_nonstrict && strcmp(name, "\x03$lesseq") == 0) {
      op = TA_LESSEQ;
    } else if (allow_nonstrict && strcmp(name, "\x03$greatereq") == 0) {
      op = TA_GREATEREQ;
    }
    const char *result = op == TA_LESS || op == TA_GREATER || op == TA_LESSEQ || op == TA_GREATEREQ
                       ? "$o" : "$int";
    if (op < 0 || term->nargs != k_ta_op[op].arity || strcmp(sort, result) != 0) {
      return 0;
    }
  } else {
    I10Decl *decl = pc_tff_type(check, name);
    if (decl == NULL && check->allow_pending) {
      int id = *i10_sm_slot(&check->pending_types, name);
      if (id != 0) {
        decl = ((PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
      }
    }
    if (decl == NULL && check->allow_pending_ins && strcmp(sort, "$o") == 0) {
      int id = *i10_sm_slot(&check->pending_ins, name);
      if (id != 0) {
        decl = ((PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
      }
    }
    if (decl == NULL || decl->is_sort ||
        (!check->mixed_euf && !check->mixed_predicates && !check->ring_predicates && !pc_tff_int_decl(decl)) ||
        decl->nargs != term->nargs || strcmp(decl->res, sort) != 0) {
      return 0;
    }
    args = decl->args;
  }
  for (int i = 0; i < term->nargs; i++) {
    if (!pc_tff_sorted(check, term->args[i], args ? args[i] : "$int", bound, n, allow_nonstrict)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_atom_sorted(PcTffCheck *check, const I10Atom *atom, I10Name *const *bound,
                              int n, int allow_nonstrict) {
  if (atom->eq) {
    const char *sort = "$int";
    if (check->mixed_euf || check->mixed_predicates) {
      const I10Term *left = atom->l;
      if (left->var) {
        sort = left->var->sort;
      } else if (left->fun && left->fun->name->base[0] != '\x01') {
        const I10Decl *decl = pc_tff_type(check, left->fun->name->base);
        sort = decl && !decl->is_sort ? decl->res : NULL;
      }
    }
    return pc_tff_value_sort(check, sort) &&
           pc_tff_sorted(check, atom->l, sort, bound, n, allow_nonstrict) &&
           pc_tff_sorted(check, atom->r, sort, bound, n, allow_nonstrict);
  }
  return !check->mixed_euf && pc_tff_sorted(check, atom->l, "$o", bound, n, allow_nonstrict);
}

#include "pc_tff_formula.c"

static int pc_tff_clause_body(PcTffCheck *check, const I10Form *form, PcTffClause *out,
                              I10Name *const *bound, int count) {
  if (form->kind == I10F_OR) {
    for (int i = 0; i < form->n; i++) {
      if (!pc_tff_clause_body(check, form->k[i], out, bound, count)) {
        return 0;
      }
    }
    return 1;
  }
  int neg = 0;
  while (form->kind == I10F_NOT) {
    neg = !neg;
    form = form->k[0];
  }
  if (form->kind != I10F_LIT || out->n == PC_TFF_MAX_LITS) {
    return 0;
  }
  I10Atom *atom = form->lit->a;
  if (!pc_tff_atom_sorted(check, atom, bound, count, 0)) {
    return 0;
  }
  out->lits[out->n++] = (PcTffLit){atom, neg != form->lit->neg};
  return 1;
}

static int pc_tff_clause(PcTffCheck *check, const I10Form *form, PcTffClause *out) {
  if (check->mixed_predicates && i10_is_true(form)) {
    out->lits[out->n++] = (PcTffLit){check->truth, 0};
    return 1;
  }
  if (form->kind == I10F_ALL) {
    if (form->vs.n != 1 || !pc_tff_value_sort(check, form->vs.v[0]->sort) ||
        (check->mixed_euf && strcmp(form->vs.v[0]->sort, "$int") != 0)) {
      return 0;
    }
    out->binder = form->vs.v[0];
    form = form->k[0];
  }
  return pc_tff_clause_body(check, form, out, &out->binder, out->binder != NULL);
}

static int pc_tff_prepare(PcTffCheck *check, const I10Form *formula, PcTffClause *out,
                            int allow_formula) {
  if (pc_tff_clause(check, formula, out)) {
    return 1;
  }
  *out = (PcTffClause){.formula = allow_formula ? pc_tff_normalized(check, formula) : NULL};
  return out->formula != NULL;
}

static int pc_tff_same_lit(PcTffLit a, PcTffLit b, int opposite) {
  return (a.neg != b.neg) == opposite && tff_proof_eq_atom(a.atom, b.atom);
}

// Clause bodies have no nested binders and every variable is the recorded binder.
static void pc_tff_substitute(const PcTffClause *before, I10Term *value, PcTffClause *after) {
  I10Name *binder = before->binder;
  I10Subst subst = {&binder, &value, 1};
  for (int i = 0; i < before->n; i++) {
    const PcTffLit lit = before->lits[i];
    I10Term *left = i10_subst_term(lit.atom->l, &subst);
    I10Term *right = lit.atom->eq ? i10_subst_term(lit.atom->r, &subst) : NULL;
    after->lits[i] = (PcTffLit){i10_atom(lit.atom->eq, left, right), lit.neg};
  }
  after->n = before->n;
  after->binder = NULL;
  after->formula = NULL;
  after->axiom = NULL;
  after->avatar_rule = PC_TFF_AVATAR_NONE;
}

static int pc_tff_same_clause(const PcTffClause *a, const PcTffClause *b) {
  if (a->n != b->n || (a->binder == NULL) != (b->binder == NULL)) {
    return 0;
  }
  PcTffClause renamed;
  if (a->binder != NULL && a->binder != b->binder) {
    if (strcmp(a->binder->sort, b->binder->sort) != 0) {
      return 0;
    }
    pc_tff_substitute(b, i10_var_term(a->binder), &renamed);
    b = &renamed;
  }
  for (int i = 0; i < a->n; i++) {
    if (!pc_tff_same_lit(a->lits[i], b->lits[i], 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_match_without(const PcTffClause *from, int skip, const PcTffLit *to) {
  for (int i = 0, j = 0; i < from->n; i++) {
    if (i != skip && !pc_tff_same_lit(from->lits[i], to[j++], 0)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_opposite_pivots(PcTffLit a, PcTffLit b) {
  if (a.neg == b.neg) {
    return 0;
  }
  // Generation can orient an equality differently from its input occurrence.
  return tff_proof_eq_atom(a.atom, b.atom) ||
         (a.atom->eq && b.atom->eq && i10_eq_term(a.atom->l, b.atom->r) &&
          i10_eq_term(a.atom->r, b.atom->l));
}

static int pc_tff_resolve_ground(const PcTffClause *left, const PcTffClause *right,
                                 const PcTffClause *out) {
  if (left->n == 0 || right->n == 0 || left->n + right->n != out->n + 2) {
    return 0;
  }
  for (int i = 0; i < left->n; i++) {
    if (!pc_tff_match_without(left, i, out->lits)) {
      continue;
    }
    for (int j = 0; j < right->n; j++) {
      if (pc_tff_opposite_pivots(left->lits[i], right->lits[j]) &&
          pc_tff_match_without(right, j, out->lits + left->n - 1)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_tff_factor_ground(const PcTffClause *from, const PcTffClause *out) {
  if (from->binder != NULL || out->binder != NULL || from->n <= out->n) {
    return 0;
  }
  int next = 0;
  for (int i = 0; i < from->n; i++) {
    if (next < out->n && pc_tff_same_lit(from->lits[i], out->lits[next], 0)) {
      next++;
      continue;
    }
    int j = 0;
    while (j < out->n && !pc_tff_same_lit(from->lits[i], out->lits[j], 0)) {
      j++;
    }
    if (j == out->n) {
      return 0;
    }
  }
  return next == out->n;
}

static int pc_tff_match_witness(I10Term *pattern, I10Term *ground, const I10Name *binder,
                                I10Term **witness, int numeral_only) {
  if (pattern->var != NULL) {
    TaNum num;
    if (pattern->var != binder || (numeral_only && !pc_tff_integer(ground, &num))) {
      return 0;
    }
    if (*witness == NULL) {
      *witness = ground;
    }
    return i10_eq_term(*witness, ground);
  }
  if (pattern->fun != ground->fun || pattern->nargs != ground->nargs) {
    return 0;
  }
  for (int i = 0; i < pattern->nargs; i++) {
    if (!pc_tff_match_witness(pattern->args[i], ground->args[i], binder, witness,
                              numeral_only)) {
      return 0;
    }
  }
  return 1;
}

static I10Term *pc_tff_witness(PcTffLit schema, PcTffLit ground, const I10Name *binder,
                              int opposite, int numeral_only) {
  I10Term *witness = NULL;
  if ((schema.neg != ground.neg) != opposite || schema.atom->eq != ground.atom->eq ||
      !pc_tff_match_witness(schema.atom->l, ground.atom->l, binder, &witness, numeral_only) ||
      (schema.atom->eq &&
       !pc_tff_match_witness(schema.atom->r, ground.atom->r, binder, &witness, numeral_only))) {
    return NULL;
  }
  return witness;
}

static int pc_tff_resolve(const PcTffClause *clause, const PcTffClause *unit,
                          const PcTffClause *out) {
  if (unit->binder != NULL || out->binder != NULL) {
    return 0;
  }
  if (clause->binder == NULL) {
    return pc_tff_resolve_ground(clause, unit, out);
  }
  if (unit->n != 1) {
    return 0;
  }
  for (int i = 0; i < clause->n; i++) {
    I10Term *value = pc_tff_witness(clause->lits[i], unit->lits[0], clause->binder, 1, 0);
    if (value != NULL) {
      PcTffClause instance;
      pc_tff_substitute(clause, value, &instance);
      if (pc_tff_resolve_ground(&instance, unit, out)) {
        return 1;
      }
    }
  }
  return 0;
}

enum { PC_TFF_POLY_NUMERIC, PC_TFF_POLY_GROUND, PC_TFF_POLY_BOUND };

static TnPoly *pc_tff_polynomial_with_atoms(I10Term *term, int mode, I10Vec *atoms) {
  if (term->var != NULL) {
    return mode == PC_TFF_POLY_BOUND ? tn_atom(TA_INT, term) : NULL;
  }
  TaNum num;
  if (pc_tff_integer(term, &num)) {
    return tn_const(TA_INT, num);
  }
  int op = pc_tff_ring_op(term);
  if (op < 0) {
    if (atoms != NULL) {
      // Use structural identities so quoted names cannot collide in monomial keys.
      int id = 0;
      while (id < atoms->n && !i10_eq_term(term, atoms->v[id])) {
        id++;
      }
      if (id == atoms->n) {
        if (atoms->n == TN_MAX) {
          return NULL;
        }
        i10_push(atoms, term);
      }
      return tn_atom_key(TA_INT, term, i10_fmt("%d", id));
    }
    if (mode == PC_TFF_POLY_GROUND && term->nargs == 0) {
      // A numeric symbol id gives unambiguous product keys even for quoted names.
      i10_force(term->fun->name);
      return tn_atom_key(TA_INT, term, i10_fmt("%lld", term->fun->name->id));
    }
    return NULL;
  }
  TnPoly *left = pc_tff_polynomial_with_atoms(term->args[0], mode, atoms);
  if (left == NULL || g_tn_fail) {
    return NULL;
  }
  if (op == TA_NEG) {
    return tn_scale(left, tn_num(TA_INT, -1));
  }
  TnPoly *right = pc_tff_polynomial_with_atoms(term->args[1], mode, atoms);
  if (right == NULL || g_tn_fail) {
    return NULL;
  }
  if (op == TA_PROD) {
    return tn_mul(left, right);
  }
  if (left->n + right->n > TN_MAX) {
    return NULL;
  }
  if (op == TA_DIFF) {
    right = tn_scale(right, tn_num(TA_INT, -1));
  }
  return tn_add(left, right);
}

static TnPoly *pc_tff_polynomial(I10Term *term, int mode) {
  return pc_tff_polynomial_with_atoms(term, mode, NULL);
}

static int pc_tff_equal_polynomials(const TnPoly *a, const TnPoly *b) {
  if (g_tn_fail || a == NULL || b == NULL || a->n != b->n) {
    return 0;
  }
  for (int i = 0; i < a->n; i++) {
    const TnMono *x = a->m[i], *y = b->m[i];
    if (tn_mono_cmp(x, y) != 0 || x->c.n != y->c.n || x->c.d != y->c.d) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_same_polynomial(I10Term *before, I10Term *after, int mode) {
  g_tn_fail = 0;
  TnPoly *a = pc_tff_polynomial(before, mode);
  TnPoly *b = pc_tff_polynomial(after, mode);
  return pc_tff_equal_polynomials(a, b);
}

static int pc_tff_input_polynomial(I10Term *a, I10Term *b) {
  // Both sides are already in the same binder scope. Keep uninterpreted
  // applications opaque and reuse their identities across the comparison.
  I10Vec atoms = {0};
  g_tn_fail = 0;
  TnPoly *left  = pc_tff_polynomial_with_atoms(a, PC_TFF_POLY_BOUND, &atoms);
  TnPoly *right = pc_tff_polynomial_with_atoms(b, PC_TFF_POLY_BOUND, &atoms);
  return pc_tff_equal_polynomials(left, right);
}

#include "pc_tff_gve.c"

static int pc_tff_constant(I10Term *term, ta_i128 *value) {
  g_tn_fail = 0;
  TnPoly *poly = pc_tff_polynomial(term, PC_TFF_POLY_NUMERIC);
  if (g_tn_fail || poly == NULL) {
    return 0;
  }
  *value = poly->n == 0 ? 0 : poly->m[0]->c.n;
  return 1;
}

static int pc_tff_irreflexive(PcTffLit lit) {
  I10Term *term = lit.atom->l;
  return !lit.neg && !lit.atom->eq && term->fun && term->nargs == 2 &&
         strcmp(term->fun->name->base, "\x03$less") == 0 &&
         i10_eq_term(term->args[0], term->args[1]);
}

static int pc_tff_false_less(PcTffLit lit) {
  I10Term *term = lit.atom->l;
  if (lit.atom->eq || strcmp(term->fun->name->base, "\x03$less") != 0) {
    return 0;
  }
  ta_i128 a, b;
  return pc_tff_constant(term->args[0], &a) && pc_tff_constant(term->args[1], &b) &&
         (a < b) == lit.neg;
}

static int pc_tff_drop_false_ground(const PcTffClause *before, const PcTffClause *out,
                                    int disequalities) {
  if (before->formula || out->formula || before->binder || out->binder ||
      !out->n || before->n <= out->n) {
    return 0;
  }
  int kept = 0;
  for (int i = 0; i < before->n; i++) {
    PcTffLit lit = before->lits[i];
    if (pc_tff_false_less(lit) ||
        (disequalities && lit.neg && lit.atom->eq && pc_tff_input_polynomial(lit.atom->l, lit.atom->r))) {
      continue;
    }
    if (kept == out->n || !pc_tff_same_lit(before->lits[i], out->lits[kept], 0)) {
      return 0;
    }
    kept++;
  }
  return kept == out->n;
}

static int pc_tff_theory_instance(const PcTffClause *schema, const PcTffClause *out,
                                  const char *name) {
  if (schema->axiom == NULL || schema->binder == NULL || out->binder != NULL || out->n != 1) {
    return 0;
  }
  // The lifted rule gives the witness in the surviving literal, without an annotation.
  for (int i = 0; i < schema->n; i++) {
    I10Term *value = pc_tff_witness(schema->lits[i], out->lits[0], schema->binder, 0, 1);
    if (value == NULL) {
      continue;
    }
    PcTffClause instance;
    pc_tff_substitute(schema, value, &instance);
    if (pc_tff_drop_false_ground(&instance, out, 0)) {
      if (getenv("THVM_PROOFCHECK_DBG") != NULL) {
        fprintf(stderr, "PCDBG typed witness step=%s original=%s binder=%s value=%s removed=%d\n",
                name, schema->axiom, schema->binder->base, value->fun->name->base + 1, instance.n - out->n);
      }
      return 1;
    }
  }
  return 0;
}

enum { PC_TFF_REWRITE, PC_TFF_EVALUATE, PC_TFF_POLYNOMIAL };

typedef struct {
  int      rule;
  I10Term *lhs;
  I10Term *rhs;
} PcTffRewrite;

static int pc_tff_match_term(I10Term *before, I10Term *after, const PcTffRewrite *rewrite) {
  if (rewrite->rule == PC_TFF_REWRITE) {
    if (i10_eq_term(before, rewrite->lhs)) {
      return i10_eq_term(after, rewrite->rhs);
    }
  } else {
    TaNum num;
    int symbolic = rewrite->rule == PC_TFF_POLYNOMIAL;
    if (i10_eq_term(before, after) ||
        ((symbolic || pc_tff_integer(after, &num)) && pc_tff_same_polynomial(before, after, symbolic))) {
      return 1;
    }
  }
  if (before->fun != after->fun || before->nargs != after->nargs) {
    return 0;
  }
  for (int i = 0; i < before->nargs; i++) {
    if (!pc_tff_match_term(before->args[i], after->args[i], rewrite)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_match_clause(const PcTffClause *before, const PcTffClause *after,
                               const PcTffRewrite *rewrite) {
  if (before->binder != NULL || after->binder != NULL || before->n != after->n) {
    return 0;
  }
  for (int i = 0; i < before->n; i++) {
    I10Atom *a = before->lits[i].atom, *b = after->lits[i].atom;
    if (before->lits[i].neg != after->lits[i].neg || a->eq != b->eq) {
      return 0;
    }
    if (a->eq) {
      if (!pc_tff_match_term(a->l, b->l, rewrite) || !pc_tff_match_term(a->r, b->r, rewrite)) {
        return 0;
      }
    } else {
      if (a->l->fun != b->l->fun || a->l->nargs != b->l->nargs) {
        return 0;
      }
      for (int j = 0; j < a->l->nargs; j++) {
        if (!pc_tff_match_term(a->l->args[j], b->l->args[j], rewrite)) {
          return 0;
        }
      }
    }
  }
  return 1;
}

static int pc_tff_demodulate(const PcTffClause *eq, const PcTffClause *before,
                              const PcTffClause *after) {
  if (eq->binder != NULL || eq->n != 1 || eq->lits[0].neg || !eq->lits[0].atom->eq ||
      pc_tff_same_clause(before, after)) {
    return 0;
  }
  I10Atom *atom = eq->lits[0].atom;
  PcTffRewrite lr = {PC_TFF_REWRITE, atom->l, atom->r};
  PcTffRewrite rl = {PC_TFF_REWRITE, atom->r, atom->l};
  if (pc_tff_match_clause(before, after, &lr) || pc_tff_match_clause(before, after, &rl)) {
    return 1;
  }
  if (after->n != 1 || !after->lits[0].atom->eq) {
    return 0;
  }
  PcTffClause oriented = *after;
  I10Atom *out = after->lits[0].atom;
  I10Atom flip = {.eq = 1, .l = out->r, .r = out->l};
  oriented.lits[0].atom = &flip;
  return !pc_tff_same_clause(before, &oriented) &&
         (pc_tff_match_clause(before, &oriented, &lr) || pc_tff_match_clause(before, &oriented, &rl));
}

static int pc_tff_checked_parent(PcTffCheck *check, const PcGt *citation) {
  if (!pc_tff_gt(citation, NULL, 0)) {
    return -1;
  }
  int index = *i10_sm_slot(&check->checked, citation->functor) - 1;
  if (index < 0 || ((PcTffRecord *)pc_tff_steps.v[index])->formula == NULL ||
      ((PcTffRecord *)pc_tff_steps.v[index])->definition) {
    return -1;
  }
  return index;
}

static int pc_tff_parent(PcTffCheck *check, const PcGt *citation) {
  int index = pc_tff_checked_parent(check, citation);
  return index >= 0 && check->proof[index].formula == NULL ? index : -1;
}

#include "pc_tff_avatar.c"
#include "pc_tff_congruence.c"
#include "pc_tff_fixed.c"
#include "pc_tff_product.c"
#include "pc_tff_order_conflict.c"
#include "pc_tff_derivation.c"
#include "pc_tff_clausal.c"
#include "pc_tff_ins.c"
#include "pc_tff_normalized_clause.c"

static int pc_tff_theory_axiom(const PcGt *src) {
  return pc_tff_gt(src, "introduced", 2) && pc_tff_gt(src->kid[0], "theory_axiom", 0) &&
         src->kid[1]->is_list && !src->kid[1]->lossy && src->kid[1]->nkid == 0;
}

static int pc_tff_integer_identity(const I10Form *form) {
  // Preparation checked the sorts and scopes. Inspect the original quantifiers.
  while (form->kind == I10F_ALL) {
    form = form->k[0];
  }
  if (form->kind != I10F_LIT || form->lit->neg || !form->lit->a->eq) {
    return 0;
  }
  const I10Atom *eq = form->lit->a;
  return pc_tff_same_polynomial(eq->l, eq->r, PC_TFF_POLY_BOUND);
}

static int pc_tff_arithmetic_lemma(const PcGt *src) {
  if (!pc_tff_gt(src, "introduced", 2) || !pc_tff_gt(src->kid[0], "tautology", 0)) {
    return 0;
  }
  const PcGt *info = src->kid[1];
  return info->is_list && !info->lossy && info->nkid == 1 &&
         pc_tff_gt(info->kid[0], "arithmetic_lemma", 0);
}

static int pc_tff_square_nonnegative(const PcTffClause *clause) {
  if (clause->binder != NULL || clause->n != 1 || !clause->lits[0].neg ||
      clause->lits[0].atom->eq) {
    return 0;
  }
  const I10Term *less = clause->lits[0].atom->l;
  if (strcmp(less->fun->name->base, "\x03$less") != 0) {
    return 0;
  }
  const I10Term *square = less->args[0];
  TaNum zero;
  return square->fun != NULL && pc_tff_ring_op(square) == TA_PROD &&
         i10_eq_term(square->args[0], square->args[1]) &&
         pc_tff_integer(less->args[1], &zero) && zero.n == 0;
}

static int pc_tff_exact_zero_or_one(const I10Term *term, int value) {
  TaNum number;
  return pc_tff_integer(term, &number) && number.n == value;
}

static int pc_tff_integer_less(const I10Term *term) {
  return term->fun != NULL && strcmp(term->fun->name->base, "\x03$less") == 0 &&
         term->nargs == 2;
}

#include "pc_tff_cancel.c"
#include "pc_tff_certificate.c"
#include "pc_tff_euf.c"
#include "pc_tff_predicate.c"

static int pc_tff_trichotomy_source(const PcGt *src) {
  return pc_tff_gt(src, "introduced", 2) && pc_tff_gt(src->kid[0], "tautology", 0) &&
         src->kid[1]->is_list && !src->kid[1]->lossy && src->kid[1]->nkid == 1 &&
         pc_tff_gt(src->kid[1]->kid[0], "trichotomy", 0);
}

static int pc_tff_constrained_unit(const PcTffClause *a, const PcTffClause *b,
                                   const PcTffClause *out) {
  if (a->n != 1 || b->n != 1 || out->n != 1 || out->binder || !out->lits[0].neg ||
      !out->lits[0].atom->eq || a->lits[0].atom->eq || b->lits[0].atom->eq ||
      a->lits[0].neg == b->lits[0].neg) {
    return 0;
  }
  if (a->binder) {
    const PcTffClause *tmp = a;
    a = b;
    b = tmp;
  }
  I10Term *left = a->lits[0].atom->l;
  I10Term *right = b->lits[0].atom->l;
  if (a->binder || !pc_tff_integer_less(left) || !pc_tff_integer_less(right)) {
    return 0;
  }
  // Instantiate the diagonal at the first ground argument. Under equality
  // of the one remaining pair the two premise literals must contradict.
  if (b->binder) {
    if (right->args[0]->var != b->binder || right->args[1]->var != b->binder) {
      return 0;
    }
    PcTffClause instance;
    pc_tff_substitute(b, left->args[0], &instance);
    right = instance.lits[0].atom->l;
  }
  int first_equal = i10_eq_term(left->args[0], right->args[0]);
  if (first_equal == i10_eq_term(left->args[1], right->args[1])) {
    return 0;
  }
  int mismatch = first_equal ? 1 : 0;
  I10Term *x = left->args[mismatch], *y = right->args[mismatch];
  if (!pc_tff_uwa_interpreted(x, y)) {
    return 0;
  }
  const I10Atom *eq = out->lits[0].atom;
  return (i10_eq_term(eq->l, x) && i10_eq_term(eq->r, y)) ||
         (i10_eq_term(eq->l, y) && i10_eq_term(eq->r, x));
}

// Recover the two original argument positions from a normalized comparison.
// A positive comparison reverses their order and a negated one adds one.
static int pc_tff_normalized_operands(PcTffLit before, PcTffLit after, I10Term **lhs, I10Term **rhs) {
  if (before.atom->eq || after.atom->eq || after.neg) {
    return 0;
  }
  I10Term *left = before.atom->l, *right = after.atom->l;
  if (!pc_tff_integer_less(left) || !pc_tff_integer_less(right) ||
      !pc_tff_exact_zero_or_one(right->args[0], 0)) {
    return 0;
  }
  I10Term *sum = right->args[1];
  if (sum->fun == NULL || pc_tff_ring_op(sum) != TA_SUM || sum->nargs != 2) {
    return 0;
  }
  I10Term *positive = sum->args[0];
  I10Term *minus = sum->args[1];
  if (minus->fun == NULL || pc_tff_ring_op(minus) != TA_NEG || minus->nargs != 1) {
    return 0;
  }
  if (!before.neg) {
    *lhs = minus->args[0];
    *rhs = positive;
    return 1;
  }
  if (!positive->fun || pc_tff_ring_op(positive) != TA_SUM || positive->nargs != 2 ||
      !pc_tff_exact_zero_or_one(positive->args[1], 1)) {
    return 0;
  }
  *lhs = positive->args[0];
  *rhs = minus->args[0];
  return 1;
}

#include "pc_tff_flatten.c"

static int pc_tff_normalize_inequalities(const PcTffClause *before, const PcTffClause *after) {
  if (before->n != after->n || (before->binder == NULL) != (after->binder == NULL)) {
    return 0;
  }
  PcTffClause renamed;
  if (before->binder != NULL && before->binder != after->binder) {
    pc_tff_substitute(before, i10_var_term(after->binder), &renamed);
    before = &renamed;
  }
  int changes = 0;
  for (int i = 0; i < before->n; i++) {
    if (!pc_tff_same_lit(before->lits[i], after->lits[i], 0)) {
      I10Term *lhs, *rhs;
      if (!pc_tff_normalized_operands(before->lits[i], after->lits[i], &lhs, &rhs) ||
          !i10_eq_term(lhs, before->lits[i].atom->l->args[0]) ||
          !i10_eq_term(rhs, before->lits[i].atom->l->args[1])) {
        return 0;
      }
      changes++;
    }
  }
  return changes > 0;
}

// A direct file citation may already print a closed integer expression
// as a numeral. Keep the defining symbol and equation orientation fixed.
static int pc_tff_folded_unit(const I10Form *a, const I10Form *b) {
  if (!a || !b || a->kind != I10F_LIT || b->kind != I10F_LIT || a->lit->neg || b->lit->neg ||
      !a->lit->a->eq || !b->lit->a->eq) {
    return 0;
  }
  I10Term *lhs = a->lit->a->l;
  TaNum number;
  ta_i128 value;
  return !lhs->var && !lhs->nargs && i10_eq_term(lhs, b->lit->a->l) &&
         pc_tff_integer(b->lit->a->r, &number) && pc_tff_constant(a->lit->a->r, &value) &&
         number.n == value;
}

// A normalized ground definition can simplify a polynomial argument
// under an opaque function. Keep the name and application head fixed.
static int pc_tff_normalized_application(const I10Form *a, const I10Form *b) {
  if (!a || !b || a->kind != I10F_LIT || b->kind != I10F_LIT || a->lit->neg || b->lit->neg ||
      !a->lit->a->eq || !b->lit->a->eq) {
    return 0;
  }
  I10Term *old[] = {a->lit->a->l, a->lit->a->r};
  I10Term *now[] = {b->lit->a->l, b->lit->a->r};
  for (int i = 0; i < 2; i++) {
    I10Term *f = old[i], *g = now[i], *name = old[1 - i];
    if (!name->var && !name->nargs && name->fun->name->base[0] != '\x01' &&
        i10_eq_term(name, now[1 - i]) && !f->var && !g->var && f->nargs &&
        f->fun == g->fun && f->fun->name->base[0] != '\x03' && f->nargs == g->nargs) {
      PcTffEval eval = {.work = PC_TFF_EVAL_WORK};
      return pc_tff_eval_term(&eval, f, g, 1, 0);
    }
  }
  return 0;
}

// A normalized conjecture is allowed only for a positive ground
// polynomial equality to zero. Preserve every signed coefficient.
static int pc_tff_zero_polynomial(const PcTffClause *a, const PcTffClause *b) {
  if (a->formula || b->formula || a->binder || b->binder || a->n != 1 || b->n != 1 ||
      a->lits[0].neg || b->lits[0].neg) {
    return 0;
  }
  I10Atom *x = a->lits[0].atom, *y = b->lits[0].atom;
  return x->eq && y->eq && pc_tff_exact_zero_or_one(x->r, 0) &&
         pc_tff_exact_zero_or_one(y->r, 0) && pc_tff_ring_op(x->l) >= 0 &&
         pc_tff_ring_op(y->l) >= 0 && pc_tff_same_polynomial(x->l, y->l, PC_TFF_POLY_GROUND);
}

// Is the record the input formula without its quantifiers over short integer
// ranges (tff_ranges.c)?
static int pc_tff_ranged(PcTffCheck *check, const PcTffRecord *original, const PcTffRecord *record) {
  I10Form *f = tr_ranges(original->formula);
  return f != original->formula && record->formula != NULL &&
         pc_tff_match_formula(pc_tff_normalized(check, f), pc_tff_normalized(check, record->formula),
                              PC_TFF_INPUT);
}

static int pc_tff_step(PcTffCheck *check, const PcTffRecord *record, PcTffClause *out) {
  const PcGt *src = record->source;
  if (pc_tff_theory_axiom(src)) {
    return record->role == PC_ROLE_AXIOM && pc_tff_integer_identity(record->formula);
  }
  const PcGt *file = pc_tff_source_file(src);
  if (file != NULL) {
    int normalized = file != src;
    if (strcmp(file->kid[0]->functor, pc_prob_directive) != 0 ||
        (normalized && record->role != PC_ROLE_AXIOM && record->role != PC_ROLE_CONJ)) {
      return 0;
    }
    int id = *i10_sm_slot(&check->originals, file->kid[1]->functor);
    if (id == 0) {
      return 0;
    }
    const PcTffRecord *original = pc_tff_inputs.v[id - 1];
    const PcTffClause *binding = check->inputs[id - 1];
    if (binding == NULL || original->formula == NULL || original->role != record->role) {
      return 0;
    }
    if (normalized && pc_tff_zero_polynomial(binding, out)) {
      if (*src->e != ')' || !pc_tff_scalar_file(src, original->name, 1)) {
        return 0;
      }
      if (record->role == PC_ROLE_AXIOM) {
        out->axiom = original->name;
      }
      return 1;
    }
    if (normalized && pc_tff_ranged(check, original, record)) {
      if (record->role == PC_ROLE_AXIOM) {
        out->axiom = original->name;
      }
      return 1;
    }
    if (normalized && record->role != PC_ROLE_AXIOM) {
      return 0;
    }
    if (normalized || binding->formula != NULL || out->formula != NULL ||
        !pc_tff_same_clause(binding, out)) {
      const I10Form *a = binding->formula != NULL ? binding->formula :
                         pc_tff_normalized(check, original->formula);
      const I10Form *b = out->formula != NULL ? out->formula :
                         pc_tff_normalized(check, record->formula);
      if (!pc_tff_match_formula(a, b, normalized ? PC_TFF_NORMALIZED_INPUT : PC_TFF_INPUT) &&
          (record->role != PC_ROLE_AXIOM ||
           !(normalized ? pc_tff_normalized_application(a, b) : pc_tff_folded_unit(a, b)))) {
        return 0;
      }
    }
    if (record->role == PC_ROLE_AXIOM) {
      out->axiom = original->name;
    }
    return 1;
  }
  if (pc_tff_flat_rule(src) || (out->formula && pc_tff_norm_rule(src))) {
    return pc_tff_flat_step(check, record, out);
  }
  if (out->formula != NULL) {
    return 0;
  }
  if (pc_tff_arithmetic_lemma(src)) {
    return record->role == PC_ROLE_PLAIN && pc_tff_square_nonnegative(out);
  }
  const PcGt *steps = pc_tff_certificate_steps(src);
  if (steps != NULL) {
    return record->role == PC_ROLE_PLAIN && pc_tff_certificate(out, steps);
  }
  if (pc_tff_trichotomy_source(src)) {
    return record->role == PC_ROLE_PLAIN && pc_tff_trichotomy(out);
  }
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0) ||
      !src->kid[1]->is_list || src->kid[1]->lossy || src->kid[1]->nkid != 1 ||
      !src->kid[2]->is_list || src->kid[2]->lossy || src->kid[2]->nkid == 0) {
    return 0;
  }
  const PcGt *info = src->kid[1]->kid[0];
  if (!pc_tff_gt(info, "status", 1) || !pc_tff_gt(info->kid[0], NULL, 0)) {
    return 0;
  }
  const PcGt *parents = src->kid[2];
  const char *rule = src->kid[0]->functor;
  const char *status = info->kid[0]->functor;
  int n = parents->nkid;
  if (strcmp(rule, "arithmetic_tautology") == 0) {
    return record->role == PC_ROLE_PLAIN && strcmp(status, "thm") == 0 && n == 1 &&
           pc_tff_theory_arithmetic(parents->kid[0]) &&
           (pc_tff_arithmetic_tautology(out) || pc_tff_integer_gap(out) ||
            pc_tff_fixed_tautology(out) || pc_tff_order_conflict(out) ||
            pc_tff_product_tautology(out));
  }
  if (strcmp(rule, "theory_tautology_sat_conflict") == 0) {
    return record->role == PC_ROLE_PLAIN && strcmp(status, "thm") == 0 && n == 1 &&
           pc_tff_gt(parents->kid[0], "theory", 1) &&
           pc_tff_gt(parents->kid[0]->kid[0], "equality", 0) &&
           (pc_tff_equality_axiom(out) || pc_tff_predicate_congruence(out) ||
            pc_tff_function_congruence(out));
  }
  if (strcmp(rule, "avatar_sat_refutation") == 0) {
    return record->role == PC_ROLE_PLAIN && strcmp(status, "thm") == 0 &&
           out->binder == NULL && out->n == 0 && pc_tff_avatar_close(check, parents);
  }
  if (check->guards.n && (strcmp(rule, "avatar_component_clause") == 0 ||
                          strcmp(rule, "avatar_split_clause") == 0 ||
                          strcmp(rule, "avatar_contradiction_clause") == 0)) {
    return record->role == PC_ROLE_PLAIN && strcmp(status, "thm") == 0 &&
           pc_tff_guard_inference(check, rule, parents, out);
  }
  if (strcmp(rule, "inequality_splitting") == 0 ||
      strcmp(rule, "inequality_splitting_name_introduction") == 0) {
    return record->role == PC_ROLE_PLAIN && strcmp(status, "thm") == 0 &&
           pc_tff_ins_inference(check, rule, parents, out);
  }
  int first = pc_tff_parent(check, parents->kid[0]);
  if (n > 2 || first < 0) {
    return 0;
  }
  const PcTffRecord *parent = pc_tff_steps.v[first];
  const PcTffClause *a = &check->proof[first];
  if (record->role != PC_ROLE_PLAIN || parent->role == PC_ROLE_CONJ) {
    return 0;
  }
  if (strcmp(rule, "nnf_transformation") == 0 || strcmp(rule, "cnf_transformation") == 0 ||
      strcmp(rule, "skolemisation") == 0) {
    if (n != 1 || (strcmp(status, "thm") != 0 && strcmp(status, "esa") != 0) ||
        !pc_tff_same_clause(a, out)) {
      return 0;
    }
    out->axiom = a->axiom;
    return 1;
  }
  if (n == 1 && strcmp(status, "thm") == 0) {
    if (strcmp(rule, "equality_resolution") == 0) {
      return !out->binder && out->n == 0 && !a->binder && a->n == 1 &&
             a->lits[0].neg && a->lits[0].atom->eq &&
             i10_eq_term(a->lits[0].atom->l, a->lits[0].atom->r);
    }
    if (strcmp(rule, "theory_normalization") == 0) {
      return parent->role == PC_ROLE_PLAIN && pc_tff_gt(parent->source, "inference", 3) &&
             pc_tff_gt(parent->source->kid[0], "instantiation", 0) &&
             (pc_tff_drop_false_ground(a, out, 0) || pc_tff_normalized_clause(a, out));
    }
    if (strcmp(rule, "factoring") == 0) {
      return pc_tff_factor_ground(a, out);
    }
    return pc_tff_avatar_step(rule, a, out);
  }
  if (n != 2 || strcmp(status, "thm") != 0) {
    return 0;
  }
  const PcGt *other = parents->kid[1];
  if (strcmp(rule, "cancellation") == 0) {
    return pc_tff_theory_arithmetic(other) && pc_tff_cancel(check, a, out);
  }
  if (strcmp(rule, "inequality_normalization") == 0) {
    return pc_tff_theory_arithmetic(other) && pc_tff_normalize_inequalities(a, out);
  }
  int polynomial = strcmp(rule, "polynomial_evaluation") == 0;
  int instantiate = strcmp(rule, "theory_instantiation") == 0;
  if (instantiate || polynomial || strcmp(rule, "evaluation") == 0) {
    if (!pc_tff_theory_arithmetic(other)) {
      return 0;
    }
    if (instantiate) {
      return pc_tff_theory_instance(a, out, record->name);
    }
    if (!polynomial && pc_tff_drop_false_ground(a, out, 1)) {
      return 1;
    }
    if (!polynomial && a->binder == NULL && a->n && out->binder == NULL && out->n == 0) {
      if (a->n == 1) {
        return pc_tff_false_less(a->lits[0]) || pc_tff_irreflexive(a->lits[0]);
      }
      for (int i = 0; i < a->n - 1; i++) {
        if (!pc_tff_false_less(a->lits[i])) {
          return 0;
        }
      }
      PcTffLit last = a->lits[a->n - 1];
      return pc_tff_false_less(last) ||
             (last.neg && last.atom->eq && pc_tff_input_polynomial(last.atom->l, last.atom->r));
    }
    PcTffRewrite rewrite = {.rule = polynomial ? PC_TFF_POLYNOMIAL : PC_TFF_EVALUATE};
    return pc_tff_match_clause(a, out, &rewrite) ||
           (polynomial && !a->binder && !out->binder && a->n == 1 && out->n == 1 &&
            !a->lits[0].neg && !out->lits[0].neg &&
            pc_tff_eval_offset(a->lits[0].atom, out->lits[0].atom));
  }
  int second = pc_tff_parent(check, other);
  if (second < 0 || ((PcTffRecord *)pc_tff_steps.v[second])->role == PC_ROLE_CONJ) {
    return 0;
  }
  const PcTffClause *b = &check->proof[second];
  if (strcmp(rule, "constrained_resolution") == 0) {
    return pc_tff_constrained_unit(a, b, out);
  }
  if (strcmp(rule, "resolution") == 0) {
    return pc_tff_resolve(a, b, out) || pc_tff_resolve(b, a, out) ||
           pc_tff_guard_resolution(check, a, b, out) || pc_tff_guard_resolution(check, b, a, out);
  }
  if (strcmp(rule, "demodulation") == 0) {
    return pc_tff_demodulate(a, b, out) || pc_tff_demodulate(b, a, out) ||
           pc_tff_component_demod(check, a, b, out);
  }
  return 0;
}

static int pc_tff_int_decl(const I10Decl *decl) {
  if (decl->is_sort || (strcmp(decl->res, "$int") != 0 && strcmp(decl->res, "$o") != 0)) {
    return 0;
  }
  for (int i = 0; i < decl->nargs; i++) {
    if (strcmp(decl->args[i], "$int") != 0) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_index_originals(PcTffCheck *check, int debug) {
  int conjectures = 0;
  int mixed = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *record = pc_tff_inputs.v[i];
    mixed |= record->decl != NULL && record->decl->is_sort;
  }
  // Validate all sorts and axioms before selecting the replay profile.
  // No relevance selection or rewriting runs here.
  if (mixed && !pc_tff_typecheck_originals()) {
    return 0;
  }
  // A fresh user-sort witness requires the separate equality checker.
  // Integer-only derivations can still cite a subset of a mixed input.
  if (mixed) {
    for (int i = 0; i < pc_tff_steps.n; i++) {
      const PcTffRecord *record = pc_tff_steps.v[i];
      const I10Decl *decl = record->decl;
      if (decl && !decl->is_sort && decl->res && !i10_builtin_sort(decl->res)) {
        check->mixed_euf = 1;
      }
    }
  }
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *record = pc_tff_inputs.v[i];
    int *name = i10_sm_slot(&check->originals, record->name);
    if (*name != 0 || record->source != NULL) {
      return 0;
    }
    *name = i + 1;
    if (record->decl != NULL) {
      int *symbol = i10_sm_slot(&check->types, record->decl->name);
      if (*symbol != 0 || (!mixed && !pc_tff_int_decl(record->decl))) {
        if (debug) {
          fprintf(stderr, "PCDBG typed original=%s verdict=UNKNOWN reason=type declaration\n", record->name);
        }
        return 0;
      }
      *symbol = i + 1;
    } else if (record->role == PC_ROLE_CONJ) {
      if (++conjectures > 1) {
        return 0;
      }
    } else if (record->role != PC_ROLE_AXIOM) {
      return 0;
    }
  }
  if (mixed && !check->mixed_euf) {
    for (int i = 0; i < pc_tff_inputs.n; i++) {
      const PcTffRecord *record = pc_tff_inputs.v[i];
      if (record->role == PC_ROLE_CONJ && !pc_tff_normalized(check, record->formula)) {
        // Keep user-sort goals out of the integer inference validators.
        check->mixed_predicates = 1;
        I10Fun *symbol = i10_fun_new(i10_name_var("$true", ++g_i10_counter), 0, 1, NULL);
        check->truth = i10_atom(0, i10_app(symbol, NULL, 0), NULL);
      }
    }
  }
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *record = pc_tff_inputs.v[i];
    check->inputs[i] = NULL;
    if (record->formula == NULL) {
      continue;
    }
    PcTffClause *input = i10_alloc(sizeof *input);
    if (pc_tff_prepare(check, record->formula, input, 1)) {
      check->inputs[i] = input;
    } else if (!mixed || record->role != PC_ROLE_AXIOM) {
      if (debug) {
        fprintf(stderr, "PCDBG typed original=%s verdict=UNKNOWN reason=clause or type\n", record->name);
      }
      return 0;
    }
  }
  return 1;
}

#include "pc_tff_real_witness.c"

static int pc_tff_mixed_step(PcTffCheck *check, const PcTffRecord *record, int i, int debug) {
  const I10Decl *decl = record->decl;
  if (decl) {
    I10StrMap *pending = check->mixed_euf ? &check->pending_types : &check->pending_guards;
    int valid_sort = check->mixed_euf ? pc_tff_value_sort(check, decl->res) :
                     decl->res && strcmp(decl->res, "$o") == 0;
    if (record->source || decl->is_sort || decl->ntv || decl->tarity || decl->nargs ||
        !te_word(decl->name, 0) || !valid_sort ||
        pc_tff_type(check, decl->name) || *i10_sm_slot(pending, decl->name)) {
      return 0;
    }
    *i10_sm_slot(pending, decl->name) = i + 1;
    check->pending_count++;
    return 1;
  }
  PcTffClause *out = &check->proof[i];
  *out = (PcTffClause){0};
  int valid = check->mixed_euf ? pc_tff_euf_rule(check, record, out) :
              pc_tff_predicate_step(check, record, i);
  if (debug) {
    const PcGt *src = record->source;
    const char *rule = pc_tff_gt(src, "inference", 3) ? src->kid[0]->functor :
                       src ? src->functor : "missing";
    fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=%s\n", record->name, rule,
            valid ? "VALID" : "UNKNOWN");
  }
  return valid;
}

#include "pc_tff_mixed_input.c"
#include "pc_tff_mixed_arithmetic.c"
#include "pc_tff_mixed_clausal.c"
#include "pc_tf0_sorted.c"
#include "pc_tff_shift_order.c"
#include "pc_tff_mixed_unit.c"
#include "pc_tff_early_fold.c"
#include "pc_tff_literal_witness.c"
#include "pc_txf_arguments.c"
#include "pc_txf_sorted.c"
#include "pc_txf_definition.c"
#include "pc_tff_instances.c"

static int pc_tff_descent_proof(void) {
  int mixed = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *record = pc_tff_inputs.v[i];
    if (record->decl && record->decl->is_sort) {
      mixed = 1;
      break;
    }
  }
  for (int i = 0; mixed && i < pc_tff_steps.n; i++) {
    const PcGt *src = ((PcTffRecord *)pc_tff_steps.v[i])->source;
    if (pc_tff_gt(src, "inference", 3) && pc_tff_gt(src->kid[0], "cancellation", 0)) {
      return 1;
    }
  }
  return mixed && pc_tff_instances_profile();
}

static int pc_tff_descent_check(int debug) {
  PcTffCheck check = {0};
  if (!pc_tff_mixed_input_init(&check)) {
    if (debug) {
      fprintf(stderr, "PCDBG typed descent refused original input\n");
    }
    return 0;
  }
  int closed = 0, witness = 0;
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *record = pc_tff_steps.v[i];
    const PcGt *src = record->source;
    if (closed || !pc_tff_mixed_spelling(record) || i10_sm_get(&check.checked, record->name)) {
      return 0;
    }
    int inference = pc_tff_gt(src, "inference", 3) && pc_tff_gt(src->kid[0], NULL, 0);
    const char *rule = inference ? src->kid[0]->functor : src ? src->functor : "type";
    PcTffClause *out = &check.proof[i];
    int ok = pc_tff_mixed_input_step(&check, record, i);
    if (ok < 0) {
      if (inference && (!strcmp(rule, "arithmetic_tautology") || !strcmp(rule, "cancellation"))) {
        ok = pc_tff_mixed_arithmetic(&check, record);
        if (ok) {
          out->formula = record->formula;
        }
      } else if (inference && (!strcmp(rule, "resolution") || !strcmp(rule, "superposition"))) {
        ok = pc_tff_mixed_clausal(&check, record, out);
      } else {
        ok = pc_tff_mixed_avatar(&check, record, i, out);
        closed = ok && inference && !strcmp(rule, "avatar_sat_refutation");
      }
    } else if (ok && inference && !strcmp(rule, "skolemisation")) {
      ok = ++witness == 1;
    }
    if (debug) {
      fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=%s\n", record->name, rule,
              ok ? "VALID" : "UNKNOWN");
    }
    if (!ok) {
      return 0;
    }
    *i10_sm_slot(&check.checked, record->name) = i + 1;
  }
  return closed && witness == 1 && check.pending_count == check.introduced_count;
}

#include "pc_tff_ring_predicates.c"

static int pc_tff_check_profiles(int descent) {
  if (setjmp(g_i10_jb) != 0) {
    return 0;
  }
  if (descent) {
    if (pc_tff_instances_profile()) {
      return pc_tff_instances_check(getenv("THVM_PROOFCHECK_DBG") != NULL);
    }
    return pc_tff_descent_check(getenv("THVM_PROOFCHECK_DBG") != NULL);
  }
  if (pc_tf0_ground_profile()) {
    return pc_tf0_ground(getenv("THVM_PROOFCHECK_DBG") != NULL);
  }
  if (!pc_prob_direct_text) {
    return pc_tff_ring_predicates(getenv("THVM_PROOFCHECK_DBG") != NULL);
  }
  if (pc_tff_mixed_unit_profile()) {
    return pc_tff_mixed_unit_check(getenv("THVM_PROOFCHECK_DBG") != NULL);
  }
  if (pc_tff_inputs.n == 1 && pc_tff_steps.n == 6) {
    const PcTffRecord *first = pc_tff_steps.v[0];
    if (first->formula && i10_is_true(first->formula)) {
      return pc_tff_early_fold(getenv("THVM_PROOFCHECK_DBG") != NULL);
    }
  }
  PcTffCheck check = {0};
  check.inputs = i10_alloc((size_t)pc_tff_inputs.n * sizeof *check.inputs);
  check.proof = i10_alloc((size_t)pc_tff_steps.n * sizeof *check.proof);
  int debug = getenv("THVM_PROOFCHECK_DBG") != NULL;
  if (pc_txf_arguments(debug) || pc_txf_sorted_replay(debug) || pc_txf_definition_replay(debug)) {
    return 1;
  }
  if (pc_tf0_sorted(debug) || pc_tff_shift_order(debug)) {
    return 1;
  }
  int scalar = pc_tff_scalar_implication(debug);
  if (scalar >= 0) {
    return scalar;
  }
  if (pc_tff_inputs.n == 1 && pc_tff_steps.n == 4) {
    I10Form *f = ((PcTffRecord *)pc_tff_inputs.v[0])->formula;
    const I10Term *sides[2];
    if (f && f->kind == I10F_EX && pc_tff_witness_sides(f->k[0], sides)) {
      return pc_tff_literal_witness(debug);
    }
    if (f && f->kind == I10F_EX && f->vs.n && f->vs.v[0]->sort &&
        strcmp(f->vs.v[0]->sort, "$real") == 0) {
      return pc_tff_real_witness(debug);
    }
  }
  if (!pc_tff_index_originals(&check, debug)) {
    return 0;
  }
  int closed = 0;
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *record = pc_tff_steps.v[i];
    int *name = i10_sm_slot(&check.checked, record->name);
    if (*name != 0) {
      return 0;
    }
    if (check.mixed_euf || check.mixed_predicates) {
      if (closed || !pc_tff_mixed_step(&check, record, i, debug)) {
        return 0;
      }
      closed = record->formula && !check.proof[i].formula && !check.proof[i].binder &&
               check.proof[i].n == 0 && record->role == PC_ROLE_PLAIN;
    } else if (record->decl != NULL) {
      const char *symbol = record->decl->name;
      const I10Decl *original = pc_tff_type(&check, symbol);
      if (record->source != NULL || !pc_tff_int_decl(record->decl) ||
          *i10_sm_slot(&check.pending_types, symbol) || *i10_sm_slot(&check.pending_guards, symbol) ||
          *i10_sm_slot(&check.pending_ins, symbol)) {
        return 0;
      }
      if (original != NULL) {
        if (!pc_tff_int_decl(original) || record->decl->nargs != original->nargs ||
            strcmp(record->decl->res, original->res) != 0) {
          return 0;
        }
      } else {
        if (record->decl->nargs > 1 &&
            (record->decl->nargs != PC_TFF_NESTED_ARITY || strcmp(record->decl->res, "$int") != 0)) {
          return 0;
        }
        I10StrMap *pending = &check.pending_types;
        if (strcmp(record->decl->res, "$o") == 0) {
          pending = record->decl->nargs == 1 ? &check.pending_ins : &check.pending_guards;
        }
        *i10_sm_slot(pending, symbol) = i + 1;
        check.pending_count++;
      }
    } else {
      int structural = !record->definition && pc_tff_structural_rule(&check, record->source);
      int allow_formula = pc_tff_source_file(record->source) != NULL || pc_tff_theory_axiom(record->source);
      // The proof printer may visit a theory lemma and its permutations
      // before the Skolem introduction. Only type-check those terms early.
      const PcGt *src = record->source;
      allow_formula |= pc_tff_flat_rule(src) || pc_tff_norm_rule(src);
      allow_formula |= pc_tff_gt(src, "inference", 3) && pc_tff_gt(src->kid[0], "resolution", 0);
      // Congruence is independent of the predicate's meaning. Only this
      // rule can use its declared signature before the definition.
      check.allow_pending_ins = pc_tff_gt(src, "inference", 3) &&
          pc_tff_gt(src->kid[0], "theory_tautology_sat_conflict", 0);
      check.allow_pending = pc_tff_gt(src, "inference", 3) &&
          (pc_tff_gt(src->kid[0], "arithmetic_tautology", 0) ||
           (pc_tff_gt(src->kid[0], "resolution", 0) && src->kid[2]->is_list && src->kid[2]->nkid == 1));
      if (!record->definition && !structural &&
          !pc_tff_prepare(&check, record->formula, &check.proof[i], allow_formula)) {
        if (debug) {
          fprintf(stderr, "PCDBG typed step=%s verdict=UNKNOWN reason=clause or type\n", record->name);
        }
        return 0;
      }
      check.allow_pending = 0;
      check.allow_pending_ins = 0;
      int valid;
      if (record->definition) {
        valid = pc_tff_gt(src, "introduced", 2) ? pc_tff_ins_definition(&check, record, i)
                                                : pc_tff_guard_definition(&check, record, i);
      } else if (structural) {
        valid = pc_tff_structural_step(&check, record, &check.proof[i]);
      } else {
        valid = pc_tff_step(&check, record, &check.proof[i]);
      }
      if (!valid) {
        valid = pc_tff_clausal(&check, record, &check.proof[i]);
      }
      if (debug) {
        const char *rule = pc_tff_gt(src, "inference", 3) ? src->kid[0]->functor :
                           pc_tff_theory_axiom(src) ? "theory_axiom" :
                           pc_tff_certificate_steps(src) ? "arithmetic_lemma" :
                           pc_tff_trichotomy_source(src) ? "trichotomy" :
                           pc_tff_arithmetic_lemma(src) ? "arithmetic_lemma" :
                           src != NULL ? src->functor : "missing";
        fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=%s\n", record->name, rule,
                valid ? "VALID" : "UNKNOWN");
      }
      if (!valid) {
        return 0;
      }
      closed = check.proof[i].formula == NULL && check.proof[i].binder == NULL &&
               check.proof[i].n == 0 && record->role == PC_ROLE_PLAIN;
    }
    *i10_sm_slot(&check.checked, record->name) = i + 1;
  }
  return closed && check.pending_count == check.introduced_count;
}

static void pc_tff_fof_reset_erasure(void);

static int pc_tff_check_steps(int debug) {
  if (setjmp(g_i10_jb) != 0) {
    if (debug) {
      fprintf(stderr, "PCDBG ground TF0 stopped: %s\n", g_i10_msg);
    }
    pc_tff_fof_reset_erasure();
    return 0;
  }
  if (pc_tf0_ground(debug)) {
    return 1;
  }
  // The profiles after this one start without declarations.
  pc_tff_fof_reset_erasure();
  return 0;
}

// The profiles for particular proof shapes, then every step on its own. The
// tests of a profile turn the second off.
static int pc_tff_check(int descent) {
  const char *steps = getenv("THVM_PROOFCHECK_STEPS");
  return pc_tff_check_profiles(descent) ||
         ((steps == NULL || strcmp(steps, "0") != 0) &&
          pc_tff_check_steps(getenv("THVM_PROOFCHECK_DBG") != NULL));
}
