// Whether a typed clause follows from the clauses a step cites, whatever its
// rule is called. The conclusion's variables are fixed elements. A search
// proposes one instance of each cited clause; the step holds when the
// instances and the negated conclusion leave no literal standing under unit
// propagation, each conflict found by pc_tf0_theory.c. The search only
// proposes: a wrong instance cannot pass.

enum {
  PC_ST_PARENTS = 16,
  PC_ST_EXTRA   = 32,      // instances solved from a comparison
  PC_ST_WORK    = 400000,
  PC_ST_CHECKS  = 400,
  PC_ST_CLAUSES = 64,
};

typedef struct {
  PcThLit *lit;
  int      n;
  int      unit;       // the literal offered to the other clauses, or -1
} PcStClause;

typedef struct {
  I10Term  **value;    // of the clause variable with number base + i
  I10Name  **name;
  int        nvar, cap;
  int       *trail;
  int        ntrail;
  PcStClause goal;     // the conclusion
  PcStClause cl[PC_ST_PARENTS];
  int        ncl;
  int        work;
  int        checks;
  int        deep;
} PcStSearch;

// A pair of terms to make equal, or a literal to discharge.
typedef struct PcStGoal {
  I10Term               *a, *b;
  int                    cl, lit;
  const struct PcStGoal *next;
} PcStGoal;

static const long long pc_st_base = 1LL << 40;

static int pc_st_index(const PcStSearch *s, const I10Term *t) {
  long long i = t->var ? t->var->id - pc_st_base : -1;
  return i >= 0 && i < s->nvar ? (int)i : -1;
}

static I10Term *pc_st_deref(const PcStSearch *s, I10Term *t) {
  for (int i; (i = pc_st_index(s, t)) >= 0 && s->value[i];) {
    t = s->value[i];
  }
  return t;
}

static I10Term *pc_st_new_var(PcStSearch *s, const I10Name *like) {
  if (s->nvar == s->cap) {
    int cap = s->cap ? 2 * s->cap : 32;
    I10Term **value = i10_alloc((size_t)cap * sizeof *value);
    I10Name **name = i10_alloc((size_t)cap * sizeof *name);
    int *trail = i10_alloc((size_t)cap * sizeof *trail);
    if (s->nvar) {
      memcpy(value, s->value, (size_t)s->nvar * sizeof *value);
      memcpy(name, s->name, (size_t)s->nvar * sizeof *name);
      memcpy(trail, s->trail, (size_t)s->ntrail * sizeof *trail);
    }
    s->value = value;
    s->name = name;
    s->trail = trail;
    s->cap = cap;
  }
  I10Name *n = i10_alloc(sizeof *n);
  *n = *like;
  n->id = pc_st_base + s->nvar;
  s->name[s->nvar++] = n;
  return i10_var_term(n);
}

typedef struct {
  I10Vec from, to;
} PcStCopy;

static I10Term *pc_st_copy(PcStSearch *s, PcStCopy *c, I10Term *t) {
  if (t->var) {
    for (int i = 0; i < c->from.n; i++) {
      if (i10_cmp_name(c->from.v[i], t->var) == 0) {
        return c->to.v[i];
      }
    }
    i10_push(&c->from, t->var);
    i10_push(&c->to, pc_st_new_var(s, t->var));
    return c->to.v[c->to.n - 1];
  }
  if (!t->nargs) {
    return t;
  }
  I10Term **args = i10_alloc((size_t)t->nargs * sizeof *args);
  for (int i = 0; i < t->nargs; i++) {
    args[i] = pc_st_copy(s, c, t->args[i]);
  }
  I10Term *r = i10_app(t->fun, args, t->nargs);
  r->fool = t->fool;
  return r;
}

static I10Term *pc_st_apply(const PcStSearch *s, I10Term *t) {
  t = pc_st_deref(s, t);
  if (t->var || !t->nargs) {
    return t;
  }
  I10Term **args = i10_alloc((size_t)t->nargs * sizeof *args);
  for (int i = 0; i < t->nargs; i++) {
    args[i] = pc_st_apply(s, t->args[i]);
  }
  I10Term *r = i10_app(t->fun, args, t->nargs);
  r->fool = t->fool;
  return r;
}

static PcThLit pc_st_literal(const PcStSearch *s, const PcThLit *l) {
  const I10Atom *a = l->atom;
  return (PcThLit){i10_atom(a->eq, pc_st_apply(s, a->l), a->eq ? pc_st_apply(s, a->r) : NULL),
                   l->neg};
}

static void pc_st_undo(PcStSearch *s, int mark) {
  while (s->ntrail > mark) {
    s->value[s->trail[--s->ntrail]] = NULL;
  }
}

static int pc_st_occurs(const PcStSearch *s, int v, I10Term *t) {
  t = pc_st_deref(s, t);
  if (t->var) {
    return pc_st_index(s, t) == v;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (pc_st_occurs(s, v, t->args[i])) {
      return 1;
    }
  }
  return 0;
}

static int pc_st_open(const PcStSearch *s, I10Term *t) {
  t = pc_st_deref(s, t);
  if (t->var) {
    return pc_st_index(s, t) >= 0;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (pc_st_open(s, t->args[i])) {
      return 1;
    }
  }
  return 0;
}

static int pc_st_bind(PcStSearch *s, int v, I10Term *t) {
  if (strcmp(te_var_sort(s->name[v]), te_check_term(t)) != 0 || pc_st_occurs(s, v, t)) {
    return 0;
  }
  s->value[v] = t;
  s->trail[s->ntrail++] = v;
  return 1;
}

static int pc_st_same(const PcStSearch *s, I10Term *a, I10Term *b) {
  a = pc_st_deref(s, a);
  b = pc_st_deref(s, b);
  if (a == b) {
    return 1;
  }
  if (a->var || b->var) {
    return a->var && b->var && i10_cmp_name(a->var, b->var) == 0;
  }
  if (a->nargs != b->nargs || i10_cmp_name(a->fun->name, b->fun->name) != 0) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_st_same(s, a->args[i], b->args[i])) {
      return 0;
    }
  }
  return 1;
}

static int pc_st_clash(const PcThLit *a, const PcThLit *b, const PcStSearch *s) {
  const I10Atom *x = a->atom, *y = b->atom;
  if (a->neg == b->neg || x->eq != y->eq) {
    return 0;
  }
  return x->eq ? (pc_st_same(s, x->l, y->l) && pc_st_same(s, x->r, y->r)) ||
                 (pc_st_same(s, x->l, y->r) && pc_st_same(s, x->r, y->l))
               : pc_st_same(s, x->l, y->l);
}

static int pc_st_op(const I10Term *t) {
  return !t->var && t->fun->name->base[0] == '\x03' ? ta_op_ix(t->fun->name->base + 1) : -1;
}

static int pc_st_arithmetic(const I10Term *t) {
  return !t->var && (t->fun->name->base[0] == '\x03' || t->fun->name->base[0] == '\x01');
}

static I10Term *pc_st_term(const char *op, I10Term *a, I10Term *b) {
  I10Term *args[2] = {a, b};
  return i10_app(i10_symbol(op, b ? 2 : 1, 0), args, b ? 2 : 1);
}

// Solves a = b for a variable of the sum a.
static int pc_st_invert(PcStSearch *s, I10Term *a, I10Term *b) {
  a = pc_st_deref(s, a);
  int v = pc_st_index(s, a);
  if (v >= 0) {
    return pc_st_bind(s, v, b);
  }
  int op = pc_st_op(a);
  if (op == TA_NEG) {
    return pc_st_invert(s, a->args[0], pc_st_term("\x03$uminus", b, NULL));
  }
  if (op != TA_SUM && op != TA_DIFF) {
    return 0;
  }
  for (int i = 0; i < 2; i++) {
    I10Term *x = a->args[i], *y = a->args[!i];
    int mark = s->ntrail;
    I10Term *minus = pc_st_term("\x03$uminus", op == TA_SUM ? y : b, NULL);
    if (pc_st_open(s, x) &&
        pc_st_invert(s, x, op == TA_SUM ? pc_st_term("\x03$sum", b, minus)
                           : i ? pc_st_term("\x03$sum", y, minus) : pc_st_term("\x03$sum", b, y))) {
      return 1;
    }
    pc_st_undo(s, mark);
  }
  return 0;
}

// Binds a variable of a comparison or an equation of numbers so that the
// literal is false.
static int pc_st_falsify(PcStSearch *s, const PcThLit *l) {
  const I10Atom *a = l->atom;
  int op = a->eq ? -1 : pc_st_op(a->l);
  if (a->eq ? ta_sort_ix(te_check_term(a->l)) < 0
            : op != TA_LESS && op != TA_LESSEQ && op != TA_GREATER && op != TA_GREATEREQ) {
    return 0;
  }
  // The literal as x < y or x <= y, or x = y. It is false for x = y + 1
  // when it holds for x = y, and for x = y or y = x + 1 otherwise.
  int flip = op == TA_GREATER || op == TA_GREATEREQ, eq = a->eq || op == TA_LESSEQ || op == TA_GREATEREQ;
  I10Term *x = a->eq ? a->l : a->l->args[flip], *y = a->eq ? a->r : a->l->args[!flip];
  if (eq != l->neg) {
    int sort = ta_sort_ix(te_check_term(x));
    const char *one = sort == TA_INT ? "\x01" "1" : sort == TA_RAT ? "\x01" "1/1" : "\x01" "1.0";
    I10Term **small = l->neg ? &x : &y;
    *small = pc_st_term("\x03$sum", *small, i10_app(i10_symbol(one, 0, 0), NULL, 0));
  }
  int mark = s->ntrail;
  if (pc_st_invert(s, x, y) || (pc_st_undo(s, mark), pc_st_invert(s, y, x))) {
    return 1;
  }
  pc_st_undo(s, mark);
  return 0;
}

// --- the check ----------------------------------------------------------------

static PcStClause pc_st_instance(const PcStSearch *s, const PcStClause *c) {
  PcStClause r = {i10_alloc((size_t)(c->n + 1) * sizeof *r.lit), c->n, 0};
  for (int j = 0; j < c->n; j++) {
    r.lit[j] = pc_st_literal(s, &c->lit[j]);
  }
  return r;
}

static int pc_st_open_atom(const PcStSearch *s, const I10Atom *a) {
  return pc_st_open(s, a->l) || (a->eq && pc_st_open(s, a->r));
}

// Unit propagation over the clauses at the current binding, from the negated
// conclusion. A variable without a value is some element of its sort; a
// clause also has the instances that make one of its comparisons false.
static int pc_st_holds(PcStSearch *s) {
  if (--s->checks < 0) {
    return 0;
  }
  int total = s->goal.n + s->ncl + PC_ST_EXTRA;
  PcThLit *unit = i10_alloc((size_t)(total + 1) * sizeof *unit);
  int n = 0, ncl = s->ncl;
  for (int i = 0; i < s->goal.n; i++) {
    unit[n++] = (PcThLit){s->goal.lit[i].atom, !s->goal.lit[i].neg};
  }
  PcStClause cl[PC_ST_PARENTS + PC_ST_EXTRA];
  for (int i = 0; i < ncl; i++) {
    cl[i] = pc_st_instance(s, &s->cl[i]);
  }
  for (int i = 0; i < ncl && ncl < PC_ST_PARENTS + PC_ST_EXTRA; i++) {
    for (int j = 0; j < cl[i].n && ncl < s->ncl + PC_ST_EXTRA; j++) {
      int mark = s->ntrail;
      if (pc_st_open_atom(s, cl[i].lit[j].atom) && pc_st_falsify(s, &cl[i].lit[j])) {
        cl[ncl++] = pc_st_instance(s, &cl[i]);
      }
      pc_st_undo(s, mark);
    }
  }
  if (pc_th_unsat(unit, n, s->deep)) {
    return 1;
  }
  for (int changed = 1; changed;) {
    changed = 0;
    for (int i = 0; i < ncl; i++) {
      if (cl[i].unit) {
        continue;
      }
      int left = 0;
      for (int j = 0; j < cl[i].n; j++) {
        int out = 0;
        for (int k = 0; k < n && !out; k++) {
          out = pc_st_clash(&cl[i].lit[j], &unit[k], s);
        }
        if (!out) {
          unit[n] = cl[i].lit[j];
          out = pc_th_unsat(unit, n + 1, s->deep);
        }
        if (!out) {
          cl[i].lit[left++] = cl[i].lit[j];
        }
      }
      cl[i].n = left;
      if (left == 0) {
        return 1;
      }
      if (left == 1) {
        unit[n++] = cl[i].lit[0];
        cl[i].unit = changed = 1;
        if (pc_th_unsat(unit, n, s->deep)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

// --- the search ---------------------------------------------------------------

static int pc_st_solve(PcStSearch *s, const PcStGoal *goal, int eqs, int loose);

static int pc_st_pair(PcStSearch *s, I10Term *a, I10Term *b, const PcStGoal *next, int eqs, int loose) {
  PcStGoal g = {a, b, -1, 0, next};
  int mark = s->ntrail;
  if (pc_st_solve(s, &g, eqs, loose)) {
    return 1;
  }
  pc_st_undo(s, mark);
  return 0;
}

// a and b in either orientation of an equation.
static int pc_st_atoms(PcStSearch *s, const I10Atom *a, const I10Atom *b, const PcStGoal *next,
                       int eqs, int loose) {
  if (a->eq != b->eq || (a->eq && strcmp(te_check_term(a->l), te_check_term(b->l)) != 0)) {
    return 0;
  }
  if (!a->eq) {
    return a->l->nargs == b->l->nargs && i10_cmp_name(a->l->fun->name, b->l->fun->name) == 0 &&
           pc_st_pair(s, a->l, b->l, next, eqs, loose);
  }
  PcStGoal right = {a->r, b->r, -1, 0, next}, left = {a->r, b->l, -1, 0, next};
  return pc_st_pair(s, a->l, b->l, &right, eqs, loose) ||
         pc_st_pair(s, a->l, b->r, &left, eqs, loose);
}

static int pc_st_equal(PcStSearch *s, const PcStGoal *g, int eqs, int loose) {
  I10Term *a = pc_st_deref(s, g->a), *b = pc_st_deref(s, g->b);
  if (pc_st_same(s, a, b)) {
    return pc_st_solve(s, g->next, eqs, loose);
  }
  int mark = s->ntrail, va = pc_st_index(s, a), vb = pc_st_index(s, b);
  if (va >= 0 || vb >= 0) {
    if ((va >= 0 ? pc_st_bind(s, va, b) : pc_st_bind(s, vb, a)) &&
        pc_st_solve(s, g->next, eqs, loose)) {
      return 1;
    }
    pc_st_undo(s, mark);
  } else if (!a->var && !b->var && a->nargs && a->nargs == b->nargs &&
             i10_cmp_name(a->fun->name, b->fun->name) == 0) {
    PcStGoal *args = i10_alloc((size_t)a->nargs * sizeof *args);
    for (int i = 0; i < a->nargs; i++) {
      args[i] = (PcStGoal){a->args[i], b->args[i], -1, 0,
                           i + 1 < a->nargs ? &args[i + 1] : g->next};
    }
    if (pc_st_solve(s, args, eqs, loose)) {
      return 1;
    }
    pc_st_undo(s, mark);
  }
  if (loose > 0 && (pc_st_arithmetic(a) || pc_st_arithmetic(b))) {
    if (pc_st_invert(s, a, b) || (pc_st_undo(s, mark), pc_st_invert(s, b, a))) {
      if (pc_st_solve(s, g->next, eqs, loose - 1)) {
        return 1;
      }
    }
    pc_st_undo(s, mark);
    if (pc_st_solve(s, g->next, eqs, loose - 1)) {
      return 1;
    }
    pc_st_undo(s, mark);
  }
  if (eqs <= 0) {
    return 0;
  }
  // a = l and r = b, for an equation l = r another clause offers or the
  // conclusion denies.
  for (int i = -s->goal.n; i < s->ncl; i++) {
    const PcThLit *l = i < 0 ? &s->goal.lit[-i - 1]
                       : s->cl[i].unit >= 0 ? &s->cl[i].lit[s->cl[i].unit] : NULL;
    if (!l || !l->atom->eq || l->neg != (i < 0)) {
      continue;
    }
    if (strcmp(te_check_term(l->atom->l), te_check_term(a)) != 0) {
      continue;
    }
    for (int side = 0; side < 2; side++) {
      I10Term *x = side ? l->atom->r : l->atom->l, *y = side ? l->atom->l : l->atom->r;
      I10Term *top = pc_st_deref(s, x);
      if (!a->var && !top->var && i10_cmp_name(a->fun->name, top->fun->name) != 0) {
        continue;
      }
      PcStGoal rest = {y, b, -1, 0, g->next};
      if (pc_st_pair(s, a, x, &rest, eqs - 1, loose)) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_st_discharge(PcStSearch *s, const PcStGoal *g, int eqs, int loose) {
  const PcThLit *l = &s->cl[g->cl].lit[g->lit];
  for (int i = 0; i < s->goal.n; i++) {
    if (s->goal.lit[i].neg == l->neg &&
        pc_st_atoms(s, l->atom, s->goal.lit[i].atom, g->next, eqs, loose)) {
      return 1;
    }
  }
  for (int i = 0; i < s->ncl; i++) {
    const PcThLit *u = s->cl[i].unit >= 0 && i != g->cl ? &s->cl[i].lit[s->cl[i].unit] : NULL;
    if (u && u->neg != l->neg && pc_st_atoms(s, l->atom, u->atom, g->next, eqs, loose)) {
      return 1;
    }
  }
  if (l->atom->eq && l->neg && pc_st_pair(s, l->atom->l, l->atom->r, g->next, eqs, loose)) {
    return 1;
  }
  // Leave an equation or a comparison to the check.
  return loose > 0 && (l->atom->eq || pc_st_arithmetic(l->atom->l)) &&
         pc_st_solve(s, g->next, eqs, loose - 1);
}

static int pc_st_solve(PcStSearch *s, const PcStGoal *goal, int eqs, int loose) {
  if (--s->work <= 0 || s->checks <= 0) {
    return 0;
  }
  if (!goal) {
    return pc_st_holds(s);
  }
  return goal->cl < 0 ? pc_st_equal(s, goal, eqs, loose) : pc_st_discharge(s, goal, eqs, loose);
}

static int pc_st_size(const I10Term *t) {
  int n = 1;
  for (int i = 0; i < t->nargs; i++) {
    n += pc_st_size(t->args[i]);
  }
  return n;
}

static int pc_st_weight(const PcThLit *l) {
  return pc_st_size(l->atom->l) + (l->atom->eq ? pc_st_size(l->atom->r) : 0);
}

// Every literal but the offered ones, the largest first.
static int pc_st_attempt(PcStSearch *s, int eqs, int loose) {
  int n = 0;
  for (int i = 0; i < s->ncl; i++) {
    n += s->cl[i].n;
  }
  PcStGoal *goals = i10_alloc((size_t)(n + 1) * sizeof *goals);
  int *weight = i10_alloc((size_t)(n + 1) * sizeof *weight);
  n = 0;
  for (int i = 0; i < s->ncl; i++) {
    for (int j = 0; j < s->cl[i].n; j++) {
      if (j == s->cl[i].unit) {
        continue;
      }
      int w = pc_st_weight(&s->cl[i].lit[j]), k = n++;
      for (; k > 0 && weight[k - 1] < w; k--) {
        goals[k] = goals[k - 1];
        weight[k] = weight[k - 1];
      }
      goals[k] = (PcStGoal){NULL, NULL, i, j, NULL};
      weight[k] = w;
    }
  }
  for (int i = 0; i + 1 < n; i++) {
    goals[i].next = &goals[i + 1];
  }
  if (pc_st_solve(s, n ? goals : NULL, eqs, loose)) {
    return 1;
  }
  pc_st_undo(s, 0);
  return 0;
}

// Clause at, except main, offers one literal.
static int pc_st_offers(PcStSearch *s, int at, int main, int eqs, int loose) {
  if (at == s->ncl) {
    return pc_st_attempt(s, eqs, loose);
  }
  PcStClause *c = &s->cl[at];
  c->unit = -1;
  if (at == main) {
    return pc_st_offers(s, at + 1, main, eqs, loose);
  }
  for (int i = 0; i < c->n && s->work > 0; i++) {
    c->unit = i;
    if (pc_st_offers(s, at + 1, main, eqs, loose)) {
      return 1;
    }
  }
  c->unit = -1;
  return 0;
}

// Variables keep their printed names through most one-parent steps.
static int pc_st_names(PcStSearch *s, const I10Vec *vars) {
  for (int i = 0; i < s->nvar; i++) {
    for (int j = 0; j < vars->n; j++) {
      I10Name *v = vars->v[j];
      if (!strcmp(v->base, s->name[i]->base) && !strcmp(te_var_sort(v), te_var_sort(s->name[i]))) {
        s->value[i] = i10_var_term(v);
        s->trail[s->ntrail++] = i;
        break;
      }
    }
  }
  int ok = pc_st_holds(s);
  pc_st_undo(s, 0);
  return ok;
}

static int pc_st_budgets(PcStSearch *s, int from, int checks) {
  static const int budget[][2] = {{0, 0}, {1, 0}, {1, 1}, {2, 2}, {4, 4}};
  for (int b = from; b < (int)(sizeof budget / sizeof *budget); b++) {
    for (int main = 0; main < s->ncl; main++) {
      s->work = PC_ST_WORK;
      s->checks = checks;
      if (pc_st_offers(s, 0, main, budget[b][0], budget[b][1])) {
        return 1;
      }
    }
  }
  return 0;
}

static int pc_st_copy_clause(PcStSearch *s, PcStClause c) {
  if (s->ncl == PC_ST_PARENTS) {
    return 0;
  }
  PcStCopy copy = {0};
  PcThLit *lit = i10_alloc((size_t)(c.n + 1) * sizeof *lit);
  for (int i = 0; i < c.n; i++) {
    const I10Atom *a = c.lit[i].atom;
    lit[i] = (PcThLit){i10_atom(a->eq, pc_st_copy(s, &copy, a->l),
                                a->eq ? pc_st_copy(s, &copy, a->r) : NULL), c.lit[i].neg};
  }
  s->cl[s->ncl++] = (PcStClause){lit, c.n, -1};
  return 1;
}

// Whether c is an equation with variables, under literals without any.
static int pc_st_rewrites(const PcStSearch *s, const PcStClause *c) {
  int equations = 0;
  for (int i = 0; i < c->n; i++) {
    if (pc_st_open_atom(s, c->lit[i].atom)) {
      if (!c->lit[i].atom->eq || c->lit[i].neg || equations++) {
        return 0;
      }
    }
  }
  return equations;
}

static int pc_st_search(PcStSearch *s) {
  if (s->ncl == 0) {
    for (s->deep = 0; s->deep < 2; s->deep++) {
      s->checks = 1;
      if (pc_st_holds(s)) {
        return 1;
      }
    }
    return 0;
  }
  I10Vec vars = {0};
  for (int i = 0; i < s->goal.n; i++) {
    i10_term_vars(s->goal.lit[i].atom->l, &vars);
    if (s->goal.lit[i].atom->eq) {
      i10_term_vars(s->goal.lit[i].atom->r, &vars);
    }
  }
  s->checks = PC_ST_CHECKS;
  if (pc_st_names(s, &vars) || pc_st_budgets(s, 0, PC_ST_CHECKS)) {
    return 1;
  }
  // A step may use an equation at several instances.
  int n = s->ncl;
  for (int copies = 0; copies < 2; copies++) {
    int before = s->ncl;
    for (int i = 0; i < n; i++) {
      if (pc_st_rewrites(s, &s->cl[i])) {
        pc_st_copy_clause(s, s->cl[i]);
      }
    }
    if (s->ncl > before && pc_st_budgets(s, 2, PC_ST_CHECKS)) {
      return 1;
    }
  }
  s->ncl = n;
  s->deep = 1;
  s->checks = 1;
  return pc_st_names(s, &vars) || pc_st_budgets(s, 2, 4);
}

// --- clauses ------------------------------------------------------------------

static int pc_st_lits(const I10Vec *parts, PcStClause *c) {
  *c = (PcStClause){i10_alloc((size_t)(parts->n + 1) * sizeof *c->lit), 0, -1};
  for (int i = 0; i < parts->n; i++) {
    const PcGroundPart *p = parts->v[i];
    if (p->f->kind != I10F_LIT) {
      return 0;
    }
    c->lit[c->n++] = (PcThLit){p->f->lit->a, p->f->lit->neg ^ p->neg};
  }
  return 1;
}

static int pc_st_read(const I10Form *f, PcStClause *c) {
  I10Vec parts;
  return pc_ground_clause(f, &parts) && pc_st_lits(&parts, c);
}

static I10Vec *pc_st_clauses(const I10Form *f, int neg, int *n);

static int pc_st_parent(PcStSearch *s, const I10Form *f) {
  int n;
  const I10Vec *clauses = pc_st_clauses(f, 0, &n);
  for (int i = 0; i < n; i++) {
    PcStClause c;
    if (!pc_st_lits(&clauses[i], &c) || !pc_st_copy_clause(s, c)) {
      return 0;
    }
  }
  return n >= 0;
}

// The two sides of name <=> F, with name an atom without arguments.
static int pc_st_naming(const I10Form *f, const I10Atom **name, const I10Form **body) {
  if (f->kind != I10F_EQUIV || f->k[0]->kind != I10F_LIT || f->k[0]->lit->neg ||
      f->k[0]->lit->a->eq || f->k[0]->lit->a->l->nargs) {
    return 0;
  }
  *name = f->k[0]->lit->a;
  *body = f->k[1];
  return 1;
}


static int pc_st_has(const PcStClause *c, const I10Atom *name, int neg) {
  for (int i = 0; i < c->n; i++) {
    const PcThLit *l = &c->lit[i];
    if (!l->atom->eq && l->neg == neg &&
        i10_cmp_name(l->atom->l->fun->name, name->l->fun->name) == 0) {
      return 1;
    }
  }
  return 0;
}

// name <=> F for a clause F. Where the conclusion has the name, F takes its
// place. Where it denies the name or a cited clause has it, ~name | F is a
// clause; where a cited clause denies it, so is name | ~L for each literal L
// of F, unless L has variables.
static int pc_st_name(PcStSearch *s, const I10Atom *name, const I10Form *body) {
  PcStClause f, all = {0};
  int clauses;
  pc_st_clauses(body, 0, &clauses);
  if (clauses == 0) {
    PcThLit unit = {(I10Atom *)name, 0};
    return pc_st_copy_clause(s, (PcStClause){&unit, 1, -1});
  }
  if (!pc_st_read(body, &f)) {
    return 0;
  }
  int down = pc_st_has(&s->goal, name, 1), up = 0;
  for (int i = 0; i < s->ncl; i++) {
    down |= pc_st_has(&s->cl[i], name, 0);
    up |= pc_st_has(&s->cl[i], name, 1);
  }
  if (pc_st_has(&s->goal, name, 0)) {
    all.lit = i10_alloc((size_t)(s->goal.n * (f.n + 1) + 1) * sizeof *all.lit);
    for (int i = 0; i < s->goal.n; i++) {
      PcStClause one = {&s->goal.lit[i], 1, -1};
      const PcStClause *from = pc_st_has(&one, name, 0) ? &f : &one;
      memcpy(all.lit + all.n, from->lit, (size_t)from->n * sizeof *all.lit);
      all.n += from->n;
    }
    s->goal = all;
  }
  PcThLit *lit = i10_alloc((size_t)(f.n + 1) * sizeof *lit);
  lit[0] = (PcThLit){(I10Atom *)name, 1};
  memcpy(lit + 1, f.lit, (size_t)f.n * sizeof *lit);
  if (down && !pc_st_copy_clause(s, (PcStClause){lit, f.n + 1, -1})) {
    return 0;
  }
  for (int i = 0; up && i < f.n; i++) {
    I10Vec vars = {0};
    i10_term_vars(f.lit[i].atom->l, &vars);
    if (f.lit[i].atom->eq) {
      i10_term_vars(f.lit[i].atom->r, &vars);
    }
    PcThLit pair[2] = {{(I10Atom *)name, 0}, {f.lit[i].atom, !f.lit[i].neg}};
    if (!vars.n && !pc_st_copy_clause(s, (PcStClause){pair, 2, -1})) {
      return 0;
    }
  }
  return 1;
}

static int pc_st_clause(const I10Vec *parents, const I10Vec *conclusion) {
  PcStSearch s = {0};
  if (!pc_st_lits(conclusion, &s.goal)) {
    return 0;
  }
  const I10Atom *name;
  const I10Form *body;
  for (int i = 0; i < parents->n; i++) {
    if (!pc_st_naming(parents->v[i], &name, &body) && !pc_st_parent(&s, parents->v[i])) {
      return 0;
    }
  }
  for (int i = 0; i < parents->n; i++) {
    if (pc_st_naming(parents->v[i], &name, &body) && !pc_st_name(&s, name, body)) {
      return 0;
    }
  }
  return pc_st_search(&s);
}

// The clauses of a universal formula, each a vector of parts. *n is -1 for a
// formula with an existential quantifier or too many clauses.
static I10Vec *pc_st_clauses(const I10Form *f, int neg, int *n) {
  I10Vec *out = i10_alloc(PC_ST_CLAUSES * sizeof *out);
  int kind = pc_ground_head(&f, &neg);
  if (kind == I10F_ALL) {
    return pc_st_clauses(f->k[0], neg, n);
  }
  if (kind == I10F_LIT) {
    PcGroundPart *part = i10_alloc(sizeof *part);
    *part = (PcGroundPart){f, neg};
    i10_push(&out[0], part);
    *n = 1;
    return out;
  }
  if (kind == I10F_EQUIV) {
    I10Form *x = f->k[0], *y = f->k[1];
    I10Form *one[] = {i10_f1(I10F_NOT, x), neg ? i10_f1(I10F_NOT, y) : y};
    I10Form *two[] = {x, neg ? y : i10_f1(I10F_NOT, y)};
    I10Form *both[] = {i10_flist(I10F_OR, one, 2), i10_flist(I10F_OR, two, 2)};
    return pc_st_clauses(i10_flist(I10F_AND, both, 2), 0, n);
  }
  *n = kind == I10F_AND ? 0 : kind == I10F_OR ? 1 : -1;
  for (int i = 0; i < f->n && *n >= 0; i++) {
    int m;
    I10Vec *part = pc_st_clauses(f->k[i], pc_ground_sign(f, neg, i), &m);
    int total = m < 0 ? -1 : kind == I10F_AND ? *n + m : *n * m;
    if (total < 0 || total > PC_ST_CLAUSES) {
      *n = -1;
      break;
    }
    if (kind == I10F_AND) {
      memcpy(out + *n, part, (size_t)m * sizeof *out);
    } else {
      I10Vec *all = i10_alloc(PC_ST_CLAUSES * sizeof *all);
      for (int j = 0; j < total; j++) {
        const I10Vec *x = &out[j / m], *y = &part[j % m];
        for (int k = 0; k < x->n + y->n; k++) {
          i10_push(&all[j], k < x->n ? x->v[k] : y->v[k - x->n]);
        }
      }
      out = all;
    }
    *n = total;
  }
  return out;
}

// Whether f holds wherever every formula of parents does.
static int pc_st_follows(const I10Vec *parents, const I10Form *f) {
  I10Mark mark = i10_mark();
  int n, ok;
  const I10Vec *clauses = pc_st_clauses(f, 0, &n);
  ok = n >= 0;
  for (int i = 0; i < n && ok; i++) {
    ok = pc_st_clause(parents, &clauses[i]);
  }
  i10_release(&mark);
  return ok;
}
