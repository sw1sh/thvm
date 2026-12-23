// Replay a typed refutation: original formulas, their clauses, consequences
// of the clauses in typed logic with arithmetic (pc_tf0_step.c), names for
// clauses, and a final contradiction, which may be propositional. Each step
// holds in every typed structure that satisfies its parents, once that
// interprets the symbols the proof introduces, so no sort needs a guard or a
// bound.

enum {
  PC_GROUND_VARS      = 4096,
  PC_GROUND_UNFOLD    = 16,
  PC_GROUND_REWRITE   = 100000,
  PC_GROUND_DEPTH     = 8192,
  PC_GROUND_WORK      = 200000000,
  PC_GROUND_EQS       = 64,
  PC_GROUND_CONFLICTS = 20000000,
};

// How a formula may use the variables of the formula it is compared with:
// renamed binder by binder, renamed with witnesses for the existential ones,
// or replaced by any term.
enum { PC_GROUND_EXACT, PC_GROUND_SKOLEM, PC_GROUND_INSTANCE };

enum { PC_GROUND_DECLARED = 1, PC_GROUND_USED, PC_GROUND_INTRODUCED };

typedef struct {
  I10Name       *var;
  I10Term       *value;
  const I10Form *scope;   // the existential formula of a witnessed variable
} PcGroundBind;

typedef struct {
  I10StrMap    checked;   // record name to index + 1
  I10StrMap    index;     // the same, before the record is checked
  I10StrMap    source;    // introduced symbol to the index + 1 of its record
  u8          *state;     // per record: 1 while it is checked, then 2
  I10StrMap    witness;   // symbol the proof declares to its state
  PcGroundBind bind[PC_GROUND_VARS];
  int          nbind;
  int          trail[PC_GROUND_VARS];
  int          ntrail;
  int          mode;
  int          iff;       // how x <=> y is printed (pc_ground_halves), or -1
  int          work;
  I10Vec       lits;      // literals of the clause to derive
  I10Vec       named;     // its other parts, which stood for names
} PcGround;

typedef struct {
  const I10Form *f;
  int            neg;
} PcGroundPart;

typedef struct PcGroundGoal {
  const I10Form             *f;
  int                        neg;
  int                        at;
  const struct PcGroundGoal *next;
} PcGroundGoal;

static int pc_st_follows(const I10Vec *parents, const I10Form *f);

static int pc_tf0_ground_profile(void) {
  if (pc_tff_steps.n < 2) {
    return 0;
  }
  const PcTffRecord *last = pc_tff_steps.v[pc_tff_steps.n - 1];
  return last->formula && pc_tff_gt(last->source, "inference", 3) &&
         pc_tff_gt(last->source->kid[0], "sat_refutation", 0);
}

// Whether f is $true (1) or $false (0) under a sign, -1 for another form.
static int pc_ground_const(const I10Form *f, int neg) {
  while (f->kind == I10F_NOT) {
    f = f->k[0];
    neg = !neg;
  }
  return i10_is_true(f) || i10_is_false(f) ? i10_is_true(f) ^ neg : -1;
}

// The outermost connective of f under a sign, as I10F_LIT, AND, OR, EQUIV,
// ALL or EX; -1 for a form this profile does not read. x <=> $true is x.
static int pc_ground_head(const I10Form **f, int *neg) {
  for (;;) {
    const I10Form *g = *f;
    if (g->kind == I10F_NOT) {
      *f = g->k[0];
      *neg = !*neg;
      continue;
    }
    if (g->kind != I10F_EQUIV) {
      break;
    }
    int left = pc_ground_const(g->k[0], 0), right = pc_ground_const(g->k[1], 0);
    if (left < 0 && right < 0) {
      break;
    }
    *f = left < 0 ? g->k[0] : g->k[1];
    *neg ^= !(left < 0 ? right : left);
  }
  switch ((*f)->kind) {
    case I10F_LIT:
    case I10F_EQUIV:
      return (*f)->kind;
    case I10F_ALL:
      return *neg ? I10F_EX : I10F_ALL;
    case I10F_EX:
      return *neg ? I10F_ALL : I10F_EX;
    case I10F_AND:
      return *neg ? I10F_OR : I10F_AND;
    case I10F_OR:
      return *neg ? I10F_AND : I10F_OR;
    case I10F_CONN:
      if ((*f)->conn == I10C_XOR) {
        *neg = !*neg;
        return I10F_EQUIV;
      }
      return ((*f)->conn == I10C_NOR) != *neg ? I10F_AND : I10F_OR;
    default:
      return -1;
  }
}

// The sign of child i of an AND or OR head.
static int pc_ground_sign(const I10Form *f, int neg, int i) {
  if (f->kind != I10F_CONN) {
    return neg;
  }
  int flip = f->conn == I10C_IMPLIES ? i == 0 : f->conn == I10C_FOLLOWS ? i == 1 : 1;
  return neg ^ flip;
}

static I10Form *pc_ground_not(I10Form *f) {
  int c = pc_ground_const(f, 0);
  return c < 0 ? i10_f1(I10F_NOT, f) : c ? i10_ffalse() : i10_ftrue();
}

// f without $true and $false below a connective or a quantifier (no domain is
// empty). A form that holds neither comes back as it is.
static I10Form *pc_ground_fold(const I10Form *f, int depth) {
  if (f->kind == I10F_LIT || f->n == 0 || depth > PC_GROUND_DEPTH) {
    return (I10Form *)f;
  }
  I10Form **k = i10_alloc((size_t)f->n * sizeof *k);
  int changed = 0, constant = -1;
  for (int i = 0; i < f->n; i++) {
    k[i] = pc_ground_fold(f->k[i], depth + 1);
    changed |= k[i] != f->k[i];
    constant = pc_ground_const(k[i], 0) >= 0 ? i : constant;
  }
  if (constant < 0) {
    I10Form *g = (I10Form *)f;
    if (changed) {
      g = i10_alloc(sizeof *g);
      *g = *f;
      g->k = k;
    }
    return g;
  }
  int value = pc_ground_const(k[constant], 0);
  if (f->kind == I10F_NOT) {
    return pc_ground_not(k[0]);
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    return value ? i10_ftrue() : i10_ffalse();
  }
  int xor = f->kind == I10F_CONN && f->conn == I10C_XOR;
  if (xor || f->kind == I10F_EQUIV) {
    return value != xor ? k[1 - constant] : pc_ground_not(k[1 - constant]);
  }
  int all = f->kind == I10F_AND || (f->kind == I10F_CONN && f->conn == I10C_NOR);
  int n = 0;
  for (int i = 0; i < f->n; i++) {
    I10Form *part = pc_ground_sign(f, 0, i) ? pc_ground_not(k[i]) : k[i];
    int c = pc_ground_const(part, 0);
    if (c == !all) {
      return all ? i10_ffalse() : i10_ftrue();
    }
    if (c < 0) {
      k[n++] = part;
    }
  }
  return n == 1 ? k[0] : i10_flist(all ? I10F_AND : I10F_OR, k, n);
}

// --- copies -------------------------------------------------------------------

typedef struct PcGroundMap {
  I10Name                  *from;
  I10Term                  *to;
  const struct PcGroundMap *next;
} PcGroundMap;

static long long pc_ground_names = 1LL << 50;

static I10Term *pc_ground_copy_term(I10Term *t, const PcGroundMap *m) {
  if (t->var) {
    for (; m; m = m->next) {
      if (i10_cmp_name(m->from, t->var) == 0) {
        return m->to;
      }
    }
    return t;
  }
  if (!t->nargs) {
    return t;
  }
  I10Term **args = i10_alloc((size_t)t->nargs * sizeof *args);
  for (int i = 0; i < t->nargs; i++) {
    args[i] = pc_ground_copy_term(t->args[i], m);
  }
  return i10_app(t->fun, args, t->nargs);
}

// f under the map, with new names for the variables it binds.
static I10Form *pc_ground_copy(const I10Form *f, const PcGroundMap *m) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return i10_flit(i10_lit(f->lit->neg, i10_atom(a->eq, pc_ground_copy_term(a->l, m),
                                                  a->eq ? pc_ground_copy_term(a->r, m) : NULL)));
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    I10Name **vs = i10_alloc((size_t)(f->vs.n + 1) * sizeof *vs);
    for (int i = 0; i < f->vs.n; i++) {
      vs[i] = i10_alloc(sizeof **vs);
      *vs[i] = *f->vs.v[i];
      vs[i]->id = ++pc_ground_names;
      PcGroundMap *e = i10_alloc(sizeof *e);
      *e = (PcGroundMap){f->vs.v[i], i10_var_term(vs[i]), m};
      m = e;
    }
    return i10_fq(f->kind, i10_vs_of(vs, f->vs.n), pc_ground_copy(f->k[0], m));
  }
  I10Form **k = i10_alloc((size_t)(f->n + 1) * sizeof *k);
  for (int i = 0; i < f->n; i++) {
    k[i] = pc_ground_copy(f->k[i], m);
  }
  I10Form *g = i10_flist(f->kind, k, f->n);
  g->conn = f->conn;
  return g;
}

static int pc_ground_covers(const I10Term *t, I10VSet vars);

// The body of the definition ! [X...] : (p(X...) <=> F) for the atom a. A
// variable of F that p lacks has no value for a.
static I10Form *pc_ground_unfolded(const I10Form *def, const I10Atom *a) {
  while (def->kind == I10F_ALL) {
    def = def->k[0];
  }
  if (a->eq || def->kind != I10F_EQUIV || def->k[0]->kind != I10F_LIT || def->k[0]->lit->neg ||
      def->k[0]->lit->a->eq) {
    return NULL;
  }
  const I10Term *p = def->k[0]->lit->a->l;
  if (i10_cmp_name(p->fun->name, a->l->fun->name) != 0 || p->nargs != a->l->nargs) {
    return NULL;
  }
  for (int i = 0; i < p->nargs; i++) {
    if (!p->args[i]->var) {
      return NULL;
    }
  }
  if (!pc_ground_covers(p, i10_free(def->k[1]))) {
    return NULL;
  }
  const PcGroundMap *m = NULL;
  for (int i = 0; i < p->nargs; i++) {
    for (const PcGroundMap *e = m; e; e = e->next) {
      if (i10_cmp_name(e->from, p->args[i]->var) == 0) {
        return NULL;
      }
    }
    PcGroundMap *e = i10_alloc(sizeof *e);
    *e = (PcGroundMap){p->args[i]->var, a->l->args[i], m};
    m = e;
  }
  return pc_ground_copy(def->k[1], m);
}

// f with each atom that one of the definitions defs[1..] names replaced.
static I10Form *pc_ground_unfold(const I10Form *f, const I10Vec *defs, int depth) {
  if (f->kind == I10F_LIT) {
    for (int i = 1; i < defs->n && depth < PC_GROUND_UNFOLD; i++) {
      I10Form *body = pc_ground_unfolded(defs->v[i], f->lit->a);
      if (body) {
        body = pc_ground_unfold(body, defs, depth + 1);
        return f->lit->neg ? i10_f1(I10F_NOT, body) : body;
      }
    }
    return (I10Form *)f;
  }
  I10Form **k = i10_alloc((size_t)(f->n + 1) * sizeof *k);
  for (int i = 0; i < f->n; i++) {
    k[i] = pc_ground_unfold(f->k[i], defs, depth);
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    return i10_fq(f->kind, f->vs, k[0]);
  }
  I10Form *g = i10_flist(f->kind, k, f->n);
  g->conn = f->conn;
  return g;
}

// A cited equation f(X...) = t with every variable of t among the distinct X,
// as a rule for the symbol f of the problem or the proof.
typedef struct {
  const I10Term *head;
  I10Term       *body;
} PcGroundRule;

static int pc_ground_distinct(const I10Term *t) {
  for (int i = 0; i < t->nargs; i++) {
    if (!t->args[i]->var) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (i10_cmp_name(t->args[i]->var, t->args[j]->var) == 0) {
        return 0;
      }
    }
  }
  return 1;
}

static int pc_ground_rule(const I10Form *f, PcGroundRule *r) {
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  if (f->kind != I10F_LIT || f->lit->neg || !f->lit->a->eq) {
    return 0;
  }
  // A definition names its term on the right.
  for (int side = 0; side < 2; side++) {
    I10Term *head = side ? f->lit->a->l : f->lit->a->r, *body = side ? f->lit->a->r : f->lit->a->l;
    I10Vec   vars = {0};
    i10_term_vars(body, &vars);
    if (!head->var && te_sym_find(head->fun->name->base) && pc_ground_distinct(head) &&
        pc_ground_covers(head, i10_vs_of((I10Name **)vars.v, vars.n))) {
      *r = (PcGroundRule){head, body};
      return 1;
    }
  }
  return 0;
}

static I10Term *pc_ground_rewrite_term(const I10Vec *rules, I10Term *t, int *work) {
  if (t->var || --*work <= 0) {
    return t;
  }
  I10Term **args = i10_alloc((size_t)(t->nargs + 1) * sizeof *args);
  for (int i = 0; i < t->nargs; i++) {
    args[i] = pc_ground_rewrite_term(rules, t->args[i], work);
  }
  for (int i = 0; i < rules->n; i++) {
    const PcGroundRule *r = rules->v[i];
    if (r->head->nargs != t->nargs || i10_cmp_name(r->head->fun->name, t->fun->name) != 0) {
      continue;
    }
    const PcGroundMap *m = NULL;
    for (int j = 0; j < t->nargs; j++) {
      PcGroundMap *e = i10_alloc(sizeof *e);
      *e = (PcGroundMap){r->head->args[j]->var, args[j], m};
      m = e;
    }
    return pc_ground_rewrite_term(rules, pc_ground_copy_term(r->body, m), work);
  }
  return i10_app(t->fun, args, t->nargs);
}

static I10Form *pc_ground_rewrite(const I10Vec *rules, const I10Form *f, int *work) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return i10_flit(i10_lit(f->lit->neg,
                            i10_atom(a->eq, pc_ground_rewrite_term(rules, a->l, work),
                                     a->eq ? pc_ground_rewrite_term(rules, a->r, work) : NULL)));
  }
  I10Form **k = i10_alloc((size_t)(f->n + 1) * sizeof *k);
  for (int i = 0; i < f->n; i++) {
    k[i] = pc_ground_rewrite(rules, f->k[i], work);
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    return i10_fq(f->kind, f->vs, k[0]);
  }
  I10Form *g = i10_flist(f->kind, k, f->n);
  g->conn = f->conn;
  return g;
}

// f follows from the parents once the equations among them have replaced the
// symbols they define, in f and in the other parents.
static int pc_ground_rewritten(const I10Vec *parents, const I10Form *f) {
  I10Vec rules = {0}, rest = {0}, plain = {0};
  for (int i = 0; i < parents->n; i++) {
    PcGroundRule *r = i10_alloc(sizeof *r);
    int           ok = pc_ground_rule(parents->v[i], r);
    for (int j = 0; ok && j < rules.n; j++) {
      const PcGroundRule *o = rules.v[j];
      ok = i10_cmp_name(o->head->fun->name, r->head->fun->name) != 0;
    }
    i10_push(ok ? &rules : &rest, ok ? (void *)r : parents->v[i]);
  }
  int work = PC_GROUND_REWRITE;
  for (int i = 0; i < rest.n; i++) {
    i10_push(&plain, pc_ground_rewrite(&rules, rest.v[i], &work));
  }
  const I10Form *goal = pc_ground_rewrite(&rules, f, &work);
  return rules.n > 0 && work > 0 && pc_st_follows(&plain, goal);
}

// --- shapes -------------------------------------------------------------------

// Child i of f in the order of its parts: x <= y reads as y => x.
static int pc_ground_part(const I10Form *f, int i) {
  return f->kind == I10F_CONN && f->conn == I10C_FOLLOWS ? f->n - 1 - i : i;
}

// x <=> y under a sign as a conjunction of two clauses, or as a disjunction
// of two cases, with binders of their own. The bits of order pick the side
// printed first and the clause printed first. Its bit 2 is for the modes: a
// denied x <=> y prints as cases and only the others as clauses.
static void pc_ground_halves(const I10Form *f, int neg, int cases, int order, I10Form **side) {
  for (int i = 0; i < 2; i++) {
    I10Form *x = pc_ground_copy(f->k[0], NULL), *y = pc_ground_copy(f->k[1], NULL);
    int first = i ^ (order & 1);
    I10Form *p = first ? i10_f1(I10F_NOT, x) : x;
    I10Form *q = first ^ neg ^ cases ? y : i10_f1(I10F_NOT, y);
    I10Form *kids[] = {order & 2 ? q : p, order & 2 ? p : q};
    side[i] = i10_flist(cases ? I10F_AND : I10F_OR, kids, 2);
  }
}

static void pc_ground_parts(const I10Form *f, int neg, int kind, I10Vec *out) {
  const I10Form *g = f;
  int sign = neg;
  if (pc_ground_head(&g, &sign) == kind) {
    for (int i = 0; i < g->n; i++) {
      int k = pc_ground_part(g, i);
      pc_ground_parts(g->k[k], pc_ground_sign(g, sign, k), kind, out);
    }
    return;
  }
  PcGroundPart *part = i10_alloc(sizeof *part);
  *part = (PcGroundPart){g, sign};
  i10_push(out, part);
}

// A conjunction or disjunction that constants leave with one part is that part.
static int pc_ground_single(const I10Form **f, int *neg) {
  for (;;) {
    int kind = pc_ground_head(f, neg);
    if (kind != I10F_AND && kind != I10F_OR) {
      return kind;
    }
    I10Vec parts = {0};
    pc_ground_parts(*f, *neg, kind, &parts);
    if (parts.n != 1) {
      return kind;
    }
    const PcGroundPart *part = parts.v[0];
    *f = part->f;
    *neg = part->neg;
  }
}

static PcGroundBind *pc_ground_bound(PcGround *s, I10Name *v) {
  for (int i = s->nbind - 1; i >= 0; i--) {
    if (i10_cmp_name(s->bind[i].var, v) == 0) {
      return &s->bind[i];
    }
  }
  return NULL;
}

static PcGroundBind *pc_ground_bind(PcGround *s, I10Name *v, const I10Form *scope) {
  if (s->nbind == PC_GROUND_VARS) {
    return NULL;
  }
  PcGroundBind *b = &s->bind[s->nbind++];
  *b = (PcGroundBind){v, NULL, scope};
  return b;
}

static void pc_ground_undo(PcGround *s, int mark) {
  while (s->ntrail > mark) {
    PcGroundBind *b = &s->bind[s->trail[--s->ntrail]];
    if (b->scope) {
      *i10_sm_slot(&s->witness, b->value->fun->name->base) = PC_GROUND_DECLARED;
    }
    b->value = NULL;
  }
}

static int pc_ground_assign(PcGround *s, PcGroundBind *b, I10Term *t) {
  if (strcmp(te_var_sort(b->var), te_check_term(t)) != 0) {
    return 0;
  }
  if (b->scope) {
    // A witness is a symbol of this step, for one variable of it.
    if (t->var) {
      return 0;
    }
    int *state = i10_sm_slot(&s->witness, t->fun->name->base);
    if (*state != PC_GROUND_DECLARED) {
      return 0;
    }
    *state = PC_GROUND_USED;
  } else if (s->mode == PC_GROUND_SKOLEM) {
    if (!t->var) {
      return 0;
    }
    for (int i = 0; i < s->nbind; i++) {
      const PcGroundBind *o = &s->bind[i];
      if (o->value && !o->scope && i10_cmp_name(o->value->var, t->var) == 0) {
        return 0;
      }
    }
  }
  b->value = t;
  s->trail[s->ntrail++] = (int)(b - s->bind);
  return 1;
}

static int pc_ground_match(PcGround *s, I10Term *a, I10Term *t) {
  if (--s->work <= 0) {
    return 0;
  }
  if (a->var) {
    PcGroundBind *b = pc_ground_bound(s, a->var);
    if (!b && s->mode == PC_GROUND_INSTANCE) {
      b = pc_ground_bind(s, a->var, NULL);
    }
    if (!b) {
      return 0;
    }
    if (b->value) {
      return i10_eq_term(b->value, t);
    }
    return s->mode != PC_GROUND_EXACT && pc_ground_assign(s, b, t);
  }
  if (t->var || a->nargs != t->nargs || i10_cmp_name(a->fun->name, t->fun->name) != 0) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_ground_match(s, a->args[i], t->args[i])) {
      return 0;
    }
  }
  return 1;
}

// Atom a at the current binding is atom t, an equation in the given
// orientation. A failed match leaves no binding behind.
static int pc_ground_atom(PcGround *s, const I10Atom *a, const I10Atom *t, int swap) {
  if (a->eq != t->eq || (swap && !a->eq)) {
    return 0;
  }
  int mark = s->ntrail;
  if (pc_ground_match(s, a->l, swap ? t->r : t->l) &&
      (!a->eq || pc_ground_match(s, a->r, swap ? t->l : t->r))) {
    return 1;
  }
  pc_ground_undo(s, mark);
  return 0;
}

// The parts of f under the connective kind, without the quantifiers around
// them. The variables of the formula to skolemize become bound.
static int pc_ground_open(PcGround *s, const I10Form *f, int neg, int kind, int bind, I10Vec *out) {
  int head = pc_ground_head(&f, &neg);
  if (s->mode == PC_GROUND_SKOLEM && (head == I10F_ALL || (bind && head == I10F_EX))) {
    for (int i = 0; bind && i < f->vs.n; i++) {
      if (pc_ground_bound(s, f->vs.v[i]) ||
          !pc_ground_bind(s, f->vs.v[i], head == I10F_EX ? f : NULL)) {
        return 0;
      }
    }
    return pc_ground_open(s, f->k[0], neg, kind, bind, out);
  }
  if (head == I10F_EQUIV && s->iff >= 0 && (s->iff < 4 || (kind == I10F_OR) == neg)) {
    I10Form *side[2];
    pc_ground_halves(f, neg, kind == I10F_OR, s->iff, side);
    return pc_ground_open(s, side[0], 0, kind, bind, out) &&
           pc_ground_open(s, side[1], 0, kind, bind, out);
  }
  if (head == kind) {
    for (int i = 0; i < f->n; i++) {
      int k = pc_ground_part(f, i);
      if (!pc_ground_open(s, f->k[k], pc_ground_sign(f, neg, k), kind, bind, out)) {
        return 0;
      }
    }
    return 1;
  }
  PcGroundPart *part = i10_alloc(sizeof *part);
  *part = (PcGroundPart){f, neg};
  i10_push(out, part);
  return head >= 0;
}

static int pc_ground_same(PcGround *s, const I10Form *a, int na, const I10Form *b, int nb, int depth);

// The parts of a from the i-th on are the unused parts of b, in any order.
static int pc_ground_same_parts(PcGround *s, const I10Vec *a, const I10Vec *b, u8 *used, int i,
                                int depth) {
  if (i == a->n) {
    return 1;
  }
  const PcGroundPart *x = a->v[i];
  for (int k = 0; k < b->n && s->work > 0; k++) {
    int j = (i + k) % b->n;
    if (used[j]) {
      continue;
    }
    const PcGroundPart *y = b->v[j];
    int mark = s->ntrail, bound = s->nbind;
    if (pc_ground_same(s, x->f, x->neg, y->f, y->neg, depth + 1)) {
      used[j] = 1;
      if (pc_ground_same_parts(s, a, b, used, i + 1, depth + 1)) {
        return 1;
      }
      used[j] = 0;
      // A match that binds nothing is as good as any other.
      if (s->ntrail == mark) {
        return 0;
      }
    }
    pc_ground_undo(s, mark);
    s->nbind = bound;
  }
  return 0;
}

// (x <=> y) under a sign against its two clauses or its two cases.
static int pc_ground_same_iff(PcGround *s, const I10Form *a, int na, const I10Form *b, int nb,
                              int kind, int depth) {
  for (int order = 0; order < 4; order++) {
    I10Form *side[2];
    pc_ground_halves(a, na, kind == I10F_OR, order, side);
    int mark = s->ntrail, bound = s->nbind;
    if (pc_ground_same(s, i10_flist(kind, side, 2), 0, b, nb, depth + 1)) {
      return 1;
    }
    pc_ground_undo(s, mark);
    s->nbind = bound;
  }
  return 0;
}

// b is a up to negation normal form, the names of bound variables, the side
// of an equation, the order of a conjunction or disjunction and, in the
// Skolem mode, prenex universal quantifiers and witnesses.
static int pc_ground_same(PcGround *s, const I10Form *a, int na, const I10Form *b, int nb, int depth) {
  if (--s->work <= 0 || depth > PC_GROUND_DEPTH) {
    return 0;
  }
  int ka = pc_ground_single(&a, &na), kb = pc_ground_single(&b, &nb);
  if (ka < 0 || kb < 0) {
    return 0;
  }
  if (s->mode == PC_GROUND_SKOLEM) {
    if (ka == I10F_ALL || ka == I10F_EX) {
      for (int i = 0; i < a->vs.n; i++) {
        if (pc_ground_bound(s, a->vs.v[i]) ||
            !pc_ground_bind(s, a->vs.v[i], ka == I10F_EX ? a : NULL)) {
          return 0;
        }
      }
      return pc_ground_same(s, a->k[0], na, b, nb, depth + 1);
    }
    if (kb == I10F_ALL) {
      return pc_ground_same(s, a, na, b->k[0], nb, depth + 1);
    }
    if (kb == I10F_EX || kb == I10F_EQUIV) {
      return 0;
    }
  }
  if (ka == I10F_EQUIV && (kb == I10F_AND || kb == I10F_OR)) {
    return pc_ground_same_iff(s, a, na, b, nb, kb, depth);
  }
  if (ka != kb) {
    return 0;
  }
  switch (ka) {
    case I10F_LIT: {
      const I10Lit *x = a->lit, *y = b->lit;
      return (x->neg ^ na) == (y->neg ^ nb) &&
             (pc_ground_atom(s, x->a, y->a, 0) || pc_ground_atom(s, x->a, y->a, 1));
    }
    case I10F_EQUIV:
      return na == nb && pc_ground_same(s, a->k[0], 0, b->k[0], 0, depth + 1) &&
             pc_ground_same(s, a->k[1], 0, b->k[1], 0, depth + 1);
    case I10F_ALL:
    case I10F_EX: {
      // One block may be printed as several.
      I10Vec va = {0}, vb = {0};
      int bound = s->nbind;
      do {
        for (int i = 0; i < a->vs.n; i++) {
          i10_push(&va, a->vs.v[i]);
        }
        a = a->k[0];
      } while (pc_ground_head(&a, &na) == ka);
      do {
        for (int i = 0; i < b->vs.n; i++) {
          i10_push(&vb, b->vs.v[i]);
        }
        b = b->k[0];
      } while (pc_ground_head(&b, &nb) == kb);
      if (va.n != vb.n) {
        return 0;
      }
      for (int i = 0; i < va.n; i++) {
        I10Name *x = va.v[i], *y = vb.v[i];
        PcGroundBind *bind = pc_ground_bound(s, x) ? NULL : pc_ground_bind(s, x, NULL);
        if (!bind || strcmp(te_var_sort(x), te_var_sort(y)) != 0) {
          return 0;
        }
        bind->value = i10_var_term(y);
      }
      int same = pc_ground_same(s, a, na, b, nb, depth + 1);
      s->nbind = bound;
      return same;
    }
    default: {
      I10Vec pa = {0}, pb = {0};
      if (!pc_ground_open(s, a, na, ka, 1, &pa) || !pc_ground_open(s, b, nb, kb, 0, &pb)) {
        return 0;
      }
      if (pa.n != pb.n) {
        return 0;
      }
      return pc_ground_same_parts(s, &pa, &pb, i10_alloc((size_t)pb.n + 1), 0, depth);
    }
  }
}

static void pc_ground_reset(PcGround *s, int mode) {
  s->mode = mode;
  s->iff = -1;
  s->nbind = s->ntrail = 0;
  s->work = PC_GROUND_WORK;
}

static int pc_ground_equal(PcGround *s, const I10Form *a, int na, const I10Form *b) {
  a = pc_ground_fold(a, 0);
  b = pc_ground_fold(b, 0);
  if (pc_ground_const(a, na) >= 0) {
    return pc_ground_const(a, na) == pc_ground_const(b, 0);
  }
  for (int iff = -1; iff < 8; iff++) {
    pc_ground_reset(s, PC_GROUND_EXACT);
    s->iff = iff;
    if (pc_ground_same(s, a, na, b, 0, 0)) {
      return 1;
    }
  }
  return 0;
}

// Each witness takes every variable its existential formula depends on: the
// universal ones free in it and those of the witnesses free in it.
static int pc_ground_witnesses(PcGround *s) {
  for (int i = 0; i < s->nbind; i++) {
    const PcGroundBind *e = &s->bind[i];
    if (!e->scope || !e->value) {
      continue;
    }
    I10VSet given = i10_vs_empty();
    for (int j = 0; j < e->value->nargs; j++) {
      if (e->value->args[j]->var) {
        given = i10_vs_union(given, i10_vs_of(&e->value->args[j]->var, 1));
      }
    }
    I10VSet need = i10_free((I10Form *)e->scope);
    for (int j = 0; j < need.n; j++) {
      const PcGroundBind *x = pc_ground_bound(s, need.v[j]);
      if (!x || !x->value) {
        return 0;
      }
      I10Vec vars = {0};
      i10_term_vars(x->value, &vars);
      if (i10_vs_diff(i10_vs_of((I10Name **)vars.v, vars.n), given).n) {
        return 0;
      }
    }
    *i10_sm_slot(&s->witness, e->value->fun->name->base) = PC_GROUND_INTRODUCED;
  }
  return 1;
}

static int pc_ground_skolem(PcGround *s, const I10Form *a, const I10Form *b) {
  for (int iff = -1; iff < 4; iff++) {
    pc_ground_reset(s, PC_GROUND_SKOLEM);
    s->iff = iff;
    if (pc_ground_same(s, a, 0, b, 0, 0)) {
      return pc_ground_witnesses(s);
    }
    pc_ground_undo(s, 0);
  }
  return 0;
}

// Whether the last match took a new symbol for a witness.
static int pc_ground_witnessed(const PcGround *s) {
  for (int i = 0; i < s->nbind; i++) {
    if (s->bind[i].scope && s->bind[i].value) {
      return 1;
    }
  }
  return 0;
}

// One instance of the goals, a disjunction, implies the clause: a
// conjunction needs one part that does, a disjunction needs all of them. A
// part of the clause that is no literal stands for a name.
static int pc_ground_implies(PcGround *s, const PcGroundGoal *goal, int depth) {
  if (!goal) {
    return 1;
  }
  if (--s->work <= 0 || depth > PC_GROUND_DEPTH) {
    return 0;
  }
  const I10Form *f = goal->f;
  int neg = goal->neg;
  for (int i = 0; i < s->named.n && !goal->at; i++) {
    const PcGroundPart *part = s->named.v[i];
    int mark = s->ntrail;
    if (pc_ground_same(s, f, neg, part->f, part->neg, depth + 1) &&
        pc_ground_implies(s, goal->next, depth + 1)) {
      return 1;
    }
    pc_ground_undo(s, mark);
  }
  switch (pc_ground_head(&f, &neg)) {
    case I10F_LIT: {
      int sign = f->lit->neg ^ neg, mark = s->ntrail;
      const I10Atom *a = f->lit->a;
      for (int i = 0; i < s->lits.n; i++) {
        const PcGroundPart *lit = s->lits.v[i];
        if ((lit->f->lit->neg ^ lit->neg) != sign) {
          continue;
        }
        for (int swap = 0; swap < 2; swap++) {
          if (pc_ground_atom(s, a, lit->f->lit->a, swap)) {
            if (pc_ground_implies(s, goal->next, depth + 1)) {
              return 1;
            }
            pc_ground_undo(s, mark);
          }
        }
      }
      return 0;
    }
    case I10F_ALL: {
      PcGroundGoal body = {f->k[0], neg, 0, goal->next};
      return pc_ground_implies(s, &body, depth + 1);
    }
    case I10F_EX: {
      // An unknown element: its new name equals no term of the clause, and
      // the binding is not on the trail, so no undo frees it.
      int mark = s->ntrail, bound = s->nbind;
      for (int i = 0; i < f->vs.n; i++) {
        PcGroundBind *bind = pc_ground_bind(s, f->vs.v[i], NULL);
        if (!bind) {
          return 0;
        }
        I10Name *name = i10_alloc(sizeof *name);
        *name = *f->vs.v[i];
        name->id = ++pc_ground_names;
        bind->value = i10_var_term(name);
      }
      PcGroundGoal body = {f->k[0], neg, 0, goal->next};
      if (pc_ground_implies(s, &body, depth + 1)) {
        return 1;
      }
      pc_ground_undo(s, mark);
      s->nbind = bound;
      return 0;
    }
    case I10F_AND: {
      int mark = s->ntrail;
      for (int i = 0; i < f->n; i++) {
        PcGroundGoal part = {f->k[i], pc_ground_sign(f, neg, i), 0, goal->next};
        if (pc_ground_implies(s, &part, depth + 1)) {
          return 1;
        }
        pc_ground_undo(s, mark);
      }
      return 0;
    }
    case I10F_OR: {
      if (goal->at == f->n) {
        return pc_ground_implies(s, goal->next, depth + 1);
      }
      PcGroundGoal rest = {goal->f, goal->neg, goal->at + 1, goal->next};
      PcGroundGoal part = {f->k[goal->at], pc_ground_sign(f, neg, goal->at), 0, &rest};
      return pc_ground_implies(s, &part, depth + 1);
    }
    case I10F_EQUIV: {
      int mark = s->ntrail;
      for (int i = 0; i < 2; i++) {
        PcGroundGoal right = {f->k[1], i ^ neg, 0, goal->next};
        PcGroundGoal left = {f->k[0], !i, 0, &right};
        if (pc_ground_implies(s, &left, depth + 1)) {
          return 1;
        }
        pc_ground_undo(s, mark);
      }
      return 0;
    }
    default:
      return 0;
  }
}

static int pc_ground_true(const I10Form *f) {
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  return i10_is_true(f);
}

// The literals of a universally quantified clause.
static int pc_ground_clause(const I10Form *f, I10Vec *lits) {
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  *lits = (I10Vec){0};
  pc_ground_parts(f, 0, I10F_OR, lits);
  for (int i = 0; i < lits->n; i++) {
    if (((PcGroundPart *)lits->v[i])->f->kind != I10F_LIT) {
      return 0;
    }
  }
  return 1;
}

static int pc_ground_instance(PcGround *s, const I10Form *a, const I10Form *b) {
  if (pc_ground_true(b)) {
    return 1;
  }
  if (!pc_ground_clause(b, &s->lits)) {
    return 0;
  }
  pc_ground_reset(s, PC_GROUND_INSTANCE);
  PcGroundGoal goal = {a, 0, 0, NULL};
  return pc_ground_implies(s, &goal, 0);
}

static I10Vec *pc_st_clauses(const I10Form *f, int neg, int *n);

// An instance of a implies each clause of b. Parts of the same conjunction or
// disjunction are compared one by one.
static int pc_ground_instances(PcGround *s, const I10Form *a, const I10Form *b) {
  if (pc_ground_instance(s, a, b)) {
    return 1;
  }
  const I10Form *x = a, *y = b;
  int nx = 0, ny = 0, head = pc_ground_head(&x, &nx);
  if ((head == I10F_AND || head == I10F_OR) && head == pc_ground_head(&y, &ny) && x->n == y->n) {
    int same = 1;
    for (int i = 0; i < x->n && same; i++) {
      I10Form *p = x->k[i], *q = y->k[i];
      same = pc_ground_instances(s, pc_ground_sign(x, nx, i) ? i10_f1(I10F_NOT, p) : p,
                                 pc_ground_sign(y, ny, i) ? i10_f1(I10F_NOT, q) : q);
    }
    if (same) {
      return 1;
    }
  }
  int n;
  I10Vec *clauses = pc_st_clauses(b, 0, &n);
  for (int i = 0; i < n; i++) {
    s->lits = clauses[i];
    for (int j = 0; j < s->lits.n; j++) {
      const PcGroundPart *p = s->lits.v[j];
      // $true and $false are no literals.
      if (p->f->kind != I10F_LIT) {
        return 0;
      }
    }
    pc_ground_reset(s, PC_GROUND_INSTANCE);
    PcGroundGoal goal = {a, 0, 0, NULL};
    if (!pc_ground_implies(s, &goal, 0)) {
      return 0;
    }
  }
  return n > 0;
}

// The parts of a disjunction whose bound variables all differ. One with a
// quantifier inside is left out: the others must do.
static void pc_ground_disjuncts(PcGround *s, const I10Form *f, int neg) {
  int head = pc_ground_head(&f, &neg);
  if (head == I10F_ALL) {
    pc_ground_disjuncts(s, f->k[0], neg);
    return;
  }
  if (head == I10F_OR) {
    for (int i = 0; i < f->n; i++) {
      pc_ground_disjuncts(s, f->k[i], pc_ground_sign(f, neg, i));
    }
    return;
  }
  if (tff_proof_has_quant(f)) {
    return;
  }
  PcGroundPart *part = i10_alloc(sizeof *part);
  *part = (PcGroundPart){f, neg};
  i10_push(head == I10F_LIT ? &s->lits : &s->named, part);
}

// A clause with names of the clausification: one of the parents implies it
// with the names the others define written out.
static int pc_ground_named(PcGround *s, const I10Vec *parents, const I10Form *f) {
  int ok = 0;
  for (int i = 0; i < parents->n && !ok; i++) {
    I10Vec defs = {0};
    i10_push(&defs, parents->v[i]);
    for (int j = 0; j < parents->n; j++) {
      if (j != i) {
        i10_push(&defs, parents->v[j]);
      }
    }
    s->lits = s->named = (I10Vec){0};
    pc_ground_reset(s, PC_GROUND_INSTANCE);
    pc_ground_disjuncts(s, pc_ground_copy(pc_ground_unfold(f, &defs, 0), NULL), 0);
    PcGroundGoal goal = {pc_ground_unfold(parents->v[i], &defs, 0), 0, 0, NULL};
    ok = pc_ground_implies(s, &goal, 0);
  }
  s->named = (I10Vec){0};
  return ok;
}

// One implication of a universally quantified equivalence, its two sides in
// the order the low bit of way asks for; NULL for another formula.
static I10Form *pc_ground_half(const I10Form *f, int way) {
  if (f->kind == I10F_ALL) {
    I10Form *body = pc_ground_half(f->k[0], way);
    return body ? i10_fq(I10F_ALL, f->vs, body) : NULL;
  }
  if (f->kind != I10F_EQUIV) {
    return NULL;
  }
  I10Form *from = f->k[way >> 1], *to = f->k[!(way >> 1)];
  I10Form *kids[2];
  kids[way & 1] = i10_f1(I10F_NOT, from);
  kids[!(way & 1)] = to;
  return i10_flist(I10F_OR, kids, 2);
}

static int pc_ground_weakened(PcGround *s, const I10Form *a, const I10Form *b) {
  for (int way = 0; way < 4; way++) {
    I10Form *half = pc_ground_half(a, way);
    if (half && pc_ground_equal(s, half, 0, b)) {
      return 1;
    }
  }
  return pc_ground_true(b);
}

typedef struct {
  I10Term *t[2 * PC_GROUND_EQS];
  int      cls[2 * PC_GROUND_EQS];
  int      n;
} PcGroundClasses;

static int pc_ground_class(const PcGroundClasses *c, I10Term *t) {
  for (int i = 0; i < c->n; i++) {
    if (i10_eq_term(c->t[i], t)) {
      return c->cls[i];
    }
  }
  return -1;
}

static int pc_ground_joined(const PcGroundClasses *c, I10Term *a, I10Term *b) {
  int x = pc_ground_class(c, a);
  return (x >= 0 && x == pc_ground_class(c, b)) || i10_eq_term(a, b);
}

// A clause that holds in every structure with equality: its negated
// equations join the sides of an equation or the arguments of two atoms.
static int pc_ground_equality(const I10Form *f) {
  I10Vec lits;
  PcGroundClasses c = {0};
  if (!pc_ground_clause(f, &lits)) {
    return 0;
  }
  for (int i = 0; i < lits.n; i++) {
    const PcGroundPart *p = lits.v[i];
    const I10Atom *a = p->f->lit->a;
    if (!a->eq || !(p->f->lit->neg ^ p->neg)) {
      continue;
    }
    if (c.n > 2 * PC_GROUND_EQS - 2) {
      return 0;
    }
    I10Term *side[] = {a->l, a->r};
    int cls[2];
    for (int j = 0; j < 2; j++) {
      cls[j] = pc_ground_class(&c, side[j]);
      if (cls[j] < 0) {
        cls[j] = c.cls[c.n] = c.n;
        c.t[c.n++] = side[j];
      }
    }
    for (int j = 0; j < c.n; j++) {
      if (c.cls[j] == cls[1]) {
        c.cls[j] = cls[0];
      }
    }
  }
  for (int i = 0; i < lits.n; i++) {
    const PcGroundPart *p = lits.v[i];
    const I10Atom *a = p->f->lit->a;
    if (p->f->lit->neg ^ p->neg) {
      continue;
    }
    if (a->eq) {
      if (pc_ground_joined(&c, a->l, a->r)) {
        return 1;
      }
      continue;
    }
    for (int j = 0; j < lits.n; j++) {
      const PcGroundPart *q = lits.v[j];
      const I10Atom *b = q->f->lit->a;
      if (b->eq || !(q->f->lit->neg ^ q->neg) || a->l->nargs != b->l->nargs ||
          i10_cmp_name(a->l->fun->name, b->l->fun->name) != 0) {
        continue;
      }
      int k = 0;
      while (k < a->l->nargs && pc_ground_joined(&c, a->l->args[k], b->l->args[k])) {
        k++;
      }
      if (k == a->l->nargs) {
        return 1;
      }
    }
  }
  return 0;
}

// The conjunction of the cited formulas, in order.
static int pc_ground_conjunction(PcGround *s, const I10Form *f, const I10Vec *parents) {
  I10Vec parts = {0};
  pc_ground_parts(f, 0, I10F_AND, &parts);
  int at = 0;
  for (int i = 0; i < parents->n; i++) {
    I10Vec from = {0};
    pc_ground_parts(parents->v[i], 0, I10F_AND, &from);
    for (int j = 0; j < from.n; j++, at++) {
      if (at == parts.n) {
        return 0;
      }
      const PcGroundPart *x = from.v[j], *y = parts.v[at];
      pc_ground_reset(s, PC_GROUND_EXACT);
      if (!pc_ground_same(s, x->f, x->neg, y->f, y->neg, 0)) {
        return 0;
      }
    }
  }
  return at == parts.n;
}

static int pc_ground_text(TpBuf *out, const I10Term *t) {
  if (t->var) {
    return 0;
  }
  const char *name = t->fun->name->base;
  char head[48];
  int n = snprintf(head, sizeof head, "%zu:%d:", strlen(name), t->nargs);
  tp_buf_put(out, head, (size_t)n);
  tp_buf_put(out, name, strlen(name));
  for (int i = 0; i < t->nargs; i++) {
    if (!pc_ground_text(out, t->args[i])) {
      return 0;
    }
  }
  return 1;
}

// The solver variable of a ground atom, -1 for t = t, -2 for a variable.
static int pc_ground_atom_id(Cdcl *c, I10StrMap *atoms, const I10Atom *a) {
  TpBuf text = {0};
  int id = -2;
  if (a->eq && i10_eq_term(a->l, a->r)) {
    return -1;
  }
  int swap = a->eq && i10_cmp_term(a->l, a->r) > 0;
  tp_buf_put(&text, a->eq ? "=" : "p", 1u);
  if (pc_ground_text(&text, swap ? a->r : a->l) &&
      (!a->eq || pc_ground_text(&text, swap ? a->l : a->r))) {
    id = i10_sm_get(atoms, text.s) - 1;
    if (id < 0) {
      u32 v = cdcl_new_var(c);
      if (v == CDCL_NONE) {
        id = -2;
      } else {
        id = (int)v;
        *i10_sm_slot(atoms, i10_strn(text.s, strlen(text.s))) = id + 1;
      }
    }
  }
  free(text.s);
  return id;
}

static int pc_ground_refuted(const I10Vec *parents) {
  Cdcl *c = cdcl_new();
  I10StrMap atoms = {0};
  if (!c) {
    return 0;
  }
  int closed = 0;
  for (int i = 0; i < parents->n; i++) {
    I10Vec clauses = {0};
    pc_ground_parts(parents->v[i], 0, I10F_AND, &clauses);
    for (int j = 0; j < clauses.n && c->ok; j++) {
      const PcGroundPart *clause = clauses.v[j];
      I10Vec lits = {0};
      pc_ground_parts(clause->f, clause->neg, I10F_OR, &lits);
      CdclLit *out = i10_alloc((size_t)(lits.n + 1) * sizeof *out);
      u32 n = 0u;
      int holds = 0;
      for (int k = 0; k < lits.n; k++) {
        const PcGroundPart *p = lits.v[k];
        if (p->f->kind != I10F_LIT) {
          goto done;
        }
        int neg = p->f->lit->neg ^ p->neg;
        int id = pc_ground_atom_id(c, &atoms, p->f->lit->a);
        if (id < -1) {
          goto done;
        }
        if (id < 0) {
          holds |= !neg;
        } else {
          out[n++] = cdcl_lit((u32)id, neg);
        }
      }
      if (!holds) {
        cdcl_add_clause(c, out, n);
      }
      if (c->oom) {
        goto done;
      }
    }
  }
  closed = !c->ok || cdcl_solve(c, NULL, 0u, PC_GROUND_CONFLICTS) == 0;
done:
  cdcl_free(c);
  return closed;
}

// The arithmetic normal form of f. It orders a sum by the names of the
// variables, so they are named anew, in the order of their binders.
static I10Form *pc_ground_normal(I10Form *f, int by_sign) {
  I10Input in = {.f = ta_rw(pc_ground_copy(f, NULL))};
  g_tn_numeral_by_sign = by_sign;
  tn_normalize(&in);
  g_tn_numeral_by_sign = 0;
  return in.f;
}

// The leaf f stands for the original o: they are equal up to arithmetic
// normal form. A leaf that says it is normalized may also be an assumption
// that follows from the original, or a conjecture that implies it.
static int pc_ground_normalized(PcGround *s, I10Form *o, I10Form *f, int conjecture, int declared) {
  for (int by_sign = 0; by_sign < 2; by_sign++) {
    if (pc_ground_equal(s, pc_ground_normal(o, by_sign), 0, pc_ground_normal(f, by_sign))) {
      return 1;
    }
  }
  if (!declared) {
    return 0;
  }
  I10Vec from = {0};
  i10_push(&from, conjecture ? f : o);
  return pc_st_follows(&from, conjecture ? o : f);
}

// f without the binders of variables it does not have.
static I10Form *pc_ground_used(I10Form *f) {
  if (f->kind == I10F_LIT) {
    return f;
  }
  I10Form **k = i10_alloc((size_t)(f->n + 1) * sizeof *k);
  for (int i = 0; i < f->n; i++) {
    k[i] = pc_ground_used(f->k[i]);
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    I10VSet free = i10_free(k[0]), vs = i10_vs_empty();
    for (int i = 0; i < f->vs.n; i++) {
      if (i10_vs_has(free, f->vs.v[i])) {
        vs = i10_vs_union(vs, i10_vs_of(&f->vs.v[i], 1));
      }
    }
    return vs.n ? i10_fq(f->kind, vs, k[0]) : k[0];
  }
  I10Form *g = i10_flist(f->kind, k, f->n);
  g->conn = f->conn;
  return g;
}

// The original formula a leaf cites, with its role and up to normal form. An
// axiom may be one direction of the original equivalence.
static int pc_ground_leaf(PcGround *s, const PcTffRecord *r) {
  const PcGt *file = pc_tff_source_file(r->source);
  int declared = file != r->source;
  if (strcmp(file->kid[0]->functor, pc_prob_directive) != 0) {
    return 0;
  }
  const char *name = file->kid[1]->functor;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *o = pc_tff_inputs.v[i];
    // A hypothesis is an assumption like an axiom.
    if (!o->formula || strcmp(o->name, name) != 0 ||
        (o->role != r->role && !(o->hypothesis && r->role == PC_ROLE_AXIOM))) {
      continue;
    }
    if (pc_ground_equal(s, o->formula, 0, r->formula) ||
        (r->role == PC_ROLE_AXIOM && pc_ground_weakened(s, o->formula, r->formula)) ||
        pc_ground_normalized(s, pc_ground_used(o->formula), pc_ground_used(r->formula),
                             r->role == PC_ROLE_CONJ, declared)) {
      return 1;
    }
  }
  return 0;
}

static int pc_ground_introduced(const PcGround *s, const I10Term *t) {
  if (t->var) {
    return 1;
  }
  int state = i10_sm_get(&s->witness, t->fun->name->base);
  if (state && state != PC_GROUND_INTRODUCED) {
    return 0;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (!pc_ground_introduced(s, t->args[i])) {
      return 0;
    }
  }
  return 1;
}

static int pc_ground_symbols(const PcGround *s, const I10Form *f) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return pc_ground_introduced(s, a->l) && (!a->eq || pc_ground_introduced(s, a->r));
  }
  for (int i = 0; i < f->n; i++) {
    if (!pc_ground_symbols(s, f->k[i])) {
      return 0;
    }
  }
  return 1;
}

// A proof may repeat a declaration of the problem, or declare a witness.
static int pc_ground_declare(PcGround *s, const PcTffRecord *r) {
  const I10Decl *d = r->decl;
  if (r->source || d->ntv || d->tarity) {
    return 0;
  }
  if (d->is_sort) {
    return i10_ss_has(&g_te_sorts, d->name);
  }
  const TeSym *known = te_sym_find(d->name);
  if (known) {
    int same = !i10_sm_get(&s->witness, d->name) && known->nargs == d->nargs &&
               !strcmp(known->res, d->res);
    for (int i = 0; same && i < d->nargs; i++) {
      same = !strcmp(known->args[i], d->args[i]);
    }
    return same;
  }
  if (i10_ss_has(&g_te_names, d->name) || (strcmp(d->res, "$o") != 0 && !te_sort_ok(d->res))) {
    return 0;
  }
  for (int i = 0; i < d->nargs; i++) {
    if (!te_sort_ok(d->args[i])) {
      return 0;
    }
  }
  TeSym *sym = i10_alloc(sizeof *sym);
  *sym = (TeSym){.name = d->name, .res = d->res, .nargs = d->nargs, .args = d->args};
  te_sym_put(sym);
  *i10_sm_slot(&s->witness, d->name) = PC_GROUND_DECLARED;
  return 1;
}

// Takes the declared symbol the source introduces, which f must not have.
static int pc_ground_fresh(PcGround *s, const PcGt *src, const char *kind, const I10Term *t) {
  const PcGt *info = src->kid[1];
  const PcGt *intro = info->is_list && info->nkid ? info->kid[0] : NULL;
  if (t->var || info->lossy || !pc_tff_gt(intro, "new_symbols", 2) ||
      !pc_tff_gt(intro->kid[0], kind, 0) || !intro->kid[1]->is_list || intro->kid[1]->lossy ||
      intro->kid[1]->nkid != 1 || !pc_tff_gt(intro->kid[1]->kid[0], t->fun->name->base, 0)) {
    return 0;
  }
  return pc_ground_distinct(t) &&
         i10_sm_get(&s->witness, t->fun->name->base) == PC_GROUND_DECLARED;
}

static int pc_ground_covers(const I10Term *t, I10VSet vars) {
  I10VSet given = i10_vs_empty();
  for (int i = 0; i < t->nargs; i++) {
    given = i10_vs_union(given, i10_vs_of(&t->args[i]->var, 1));
  }
  return i10_vs_diff(vars, given).n == 0;
}

// name(X...) <=> F or name(X...) = t, for a declared symbol no record has
// used. F and t have introduced symbols and the variables X only.
static int pc_ground_definition(PcGround *s, const PcTffRecord *r) {
  const I10Form *f = r->formula;
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  const I10Term *name = NULL;
  int ok = 0;
  if (f->kind == I10F_EQUIV && f->k[0]->kind == I10F_LIT && !f->k[0]->lit->neg &&
      !f->k[0]->lit->a->eq) {
    name = f->k[0]->lit->a->l;
    ok = pc_ground_fresh(s, r->source, "naming", name) && pc_ground_symbols(s, f->k[1]) &&
         pc_ground_covers(name, i10_free(f->k[1]));
  } else if (f->kind == I10F_LIT && !f->lit->neg && f->lit->a->eq) {
    for (int side = 0; side < 2 && !ok; side++) {
      const I10Atom *a = f->lit->a;
      I10Term *body = side ? a->l : a->r;
      I10Vec vars = {0};
      i10_term_vars(body, &vars);
      name = side ? a->r : a->l;
      ok = pc_ground_fresh(s, r->source, "definition", name) && pc_ground_introduced(s, body) &&
           pc_ground_covers(name, i10_vs_of((I10Name **)vars.v, vars.n));
    }
  }
  if (ok) {
    *i10_sm_slot(&s->witness, name->fun->name->base) = PC_GROUND_INTRODUCED;
  }
  return ok;
}

// A formula that holds in every structure.
static int pc_ground_lemma(const PcTffRecord *r) {
  I10Vec none = {0}, parts;
  if (pc_ground_true(r->formula) || pc_ground_equality(r->formula) ||
      pc_st_follows(&none, r->formula)) {
    return 1;
  }
  const PcGt *steps = pc_tff_certificate_steps(r->source);
  if (!steps || !pc_ground_clause(r->formula, &parts) || parts.n > PC_TFF_MAX_LITS) {
    return 0;
  }
  PcTffClause *c = i10_alloc(sizeof *c);
  for (int i = 0; i < parts.n; i++) {
    const PcGroundPart *p = parts.v[i];
    c->lits[c->n++] = (PcTffLit){p->f->lit->a, p->f->lit->neg ^ p->neg};
  }
  return pc_tff_certificate(c, steps);
}

static int pc_ground_infer(PcGround *s, const PcTffRecord *r) {
  const PcGt *src = r->source;
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], NULL, 0)) {
    return 0;
  }
  const char *rule = src->kid[0]->functor;
  const PcGt *info = src->kid[1], *cited = src->kid[2];
  if (!cited->is_list || cited->lossy || !cited->nkid) {
    return 0;
  }
  if (!strcmp(rule, "equality_axiom")) {
    return r->role == PC_ROLE_PLAIN && pc_tff_status(info, "thm") && pc_ground_equality(r->formula);
  }
  I10Vec parents = {0};
  int goals = 0;
  for (int i = 0; i < cited->nkid; i++) {
    if (pc_tff_gt(cited->kid[i], "theory", 1)) {
      continue;
    }
    int id = pc_tff_gt(cited->kid[i], NULL, 0) ? i10_sm_get(&s->checked, cited->kid[i]->functor) : 0;
    const PcTffRecord *parent = id ? pc_tff_steps.v[id - 1] : NULL;
    if (!parent || !parent->formula) {
      return 0;
    }
    goals += parent->role == PC_ROLE_CONJ;
    i10_push(&parents, parent->formula);
  }
  if (!parents.n) {
    return r->role == PC_ROLE_PLAIN && pc_tff_status(info, "thm") && pc_ground_lemma(r);
  }
  const I10Form *from = parents.v[0];
  if (!strcmp(rule, "negated_conjecture")) {
    return goals == 1 && parents.n == 1 && r->role == PC_ROLE_NEGCONJ &&
           pc_tff_status(info, "cth") && pc_ground_equal(s, from, 1, r->formula);
  }
  if (goals || r->role != PC_ROLE_PLAIN) {
    return 0;
  }
  if (!strcmp(rule, "skolemisation") || !strcmp(rule, "skolemize")) {
    // A formula about a new symbol does not follow from its parent.
    return pc_ground_skolem(s, pc_ground_unfold(from, &parents, 0), r->formula) &&
           (pc_tff_status(info, "esa") || (pc_tff_status(info, "thm") && !pc_ground_witnessed(s)));
  }
  if (!strcmp(rule, "cnf_transformation")) {
    if (!pc_tff_status(info, "thm") && (parents.n > 1 || !pc_tff_status(info, "esa"))) {
      return 0;
    }
    return (parents.n > 1 ? pc_ground_named(s, &parents, r->formula)
                          : pc_ground_instances(s, from, r->formula)) ||
           pc_st_follows(&parents, r->formula);
  }
  if (!pc_tff_status(info, "thm")) {
    return 0;
  }
  if (!strcmp(rule, "nnf_transformation") || !strcmp(rule, "ennf_transformation")) {
    return parents.n == 1 && pc_ground_equal(s, from, 0, r->formula);
  }
  if (!strcmp(rule, "unused_predicate_definition_removal") || !strcmp(rule, "definition_half")) {
    return parents.n == 1 && pc_ground_weakened(s, from, r->formula);
  }
  if (!strcmp(rule, "conjunction")) {
    return pc_ground_conjunction(s, r->formula, &parents);
  }
  if (!strcmp(rule, "sat_refutation") || !strcmp(rule, "avatar_sat_refutation")) {
    return i10_is_false(r->formula) && pc_ground_refuted(&parents);
  }
  if (parents.n == 1 && (!strcmp(rule, "instantiate") || !strcmp(rule, "instantiation") ||
                         !strcmp(rule, "clausify")) &&
      pc_ground_instances(s, from, r->formula)) {
    return 1;
  }
  if (!strcmp(rule, "definition_folding") && parents.n > 1 &&
      pc_ground_equal(s, from, 0, pc_ground_unfold(r->formula, &parents, 0))) {
    return 1;
  }
  // A step from many equations names or unfolds terms with them.
  return (parents.n > 2 && pc_ground_rewritten(&parents, r->formula)) ||
         pc_st_follows(&parents, r->formula);
}

static int pc_ground_scope_term(const I10Vec *bound, const I10Term *t, int predicate, int depth) {
  if (depth > PC_GROUND_DEPTH || t->fool != I10X_PLAIN) {
    return 0;
  }
  if (t->var) {
    for (int i = bound->n - 1; i >= 0 && !predicate; i--) {
      if (bound->v[i] == t->var) {
        return 1;
      }
    }
    return 0;
  }
  if (!t->fun || t->fun->pred != predicate) {
    return 0;
  }
  const char *name = t->fun->name->base;
  TaNum value;
  if (name[0] == '\x01') {
    return t->nargs == 0 && !predicate && ta_parse(name + 1, &value);
  }
  const TeSym *sym = name[0] == '\x03' ? NULL : te_sym_find(name);
  if (name[0] == '\x03' ? ta_op_ix(name + 1) < 0 : !sym || sym->nargs != t->nargs) {
    return 0;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (!pc_ground_scope_term(bound, t->args[i], 0, depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_ground_scope(I10Vec *bound, const I10Form *f, int depth) {
  int n = bound->n;
  if (depth > PC_GROUND_DEPTH || f->kind < I10F_LIT || f->kind > I10F_CONN) {
    return 0;
  }
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return pc_ground_scope_term(bound, a->l, !a->eq, depth) &&
           (!a->eq || pc_ground_scope_term(bound, a->r, 0, depth));
  }
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    for (int i = 0; i < f->vs.n; i++) {
      for (int j = 0; j < i; j++) {
        if (!strcmp(f->vs.v[i]->base, f->vs.v[j]->base)) {
          return 0;
        }
      }
      if (!te_sort_ok(te_var_sort(f->vs.v[i]))) {
        return 0;
      }
      i10_push(bound, f->vs.v[i]);
    }
  }
  for (int i = 0; i < f->n; i++) {
    if (!pc_ground_scope(bound, f->k[i], depth + 1)) {
      return 0;
    }
  }
  bound->n = n;
  return 1;
}

// Checks the scopes and sorts of f.
static int pc_ground_read(const I10Form *f) {
  I10Vec bound = {0};
  if (!pc_ground_scope(&bound, f, 0)) {
    return 0;
  }
  te_check_form(f);
  return 1;
}

// Whether f has a Boolean where a first-order formula has a term.
static int pc_ground_boolean_term(const I10Term *t, int depth) {
  if (depth > PC_GROUND_DEPTH || t->fool != I10X_PLAIN) {
    return 1;
  }
  if (t->var) {
    return strcmp(te_var_sort(t->var), "$o") == 0;
  }
  const TeSym *sym = te_sym_find(t->fun->name->base);
  for (int i = 0; sym != NULL && i < sym->nargs; i++) {
    if (strcmp(sym->args[i], "$o") == 0) {
      return 1;
    }
  }
  for (int i = 0; i < t->nargs; i++) {
    if (pc_ground_boolean_term(t->args[i], depth + 1)) {
      return 1;
    }
  }
  return 0;
}

static int pc_ground_boolean(const I10Form *f, int depth) {
  if (depth > PC_GROUND_DEPTH || f->kind < I10F_LIT || f->kind > I10F_CONN) {
    return 1;
  }
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return pc_ground_boolean_term(a->l, depth) || (a->eq && pc_ground_boolean_term(a->r, depth));
  }
  for (int i = 0; i < f->n; i++) {
    if (pc_ground_boolean(f->k[i], depth + 1)) {
      return 1;
    }
  }
  return 0;
}

// Whether two files declare a symbol alike. One file declares it once.
static int pc_ground_same_decl(const PcTffRecord *first, const PcTffRecord *r) {
  const I10Decl *a = first->decl, *b = r->decl;
  int same = first->include_group != r->include_group && a->is_sort == b->is_sort &&
             a->nargs == b->nargs && (a->is_sort || strcmp(a->res, b->res) == 0);
  for (int i = 0; same && !a->is_sort && i < a->nargs; i++) {
    same = strcmp(a->args[i], b->args[i]) == 0;
  }
  return same;
}

// Declares the symbols of the problem and checks its formulas. A library that
// two includes bring in gives a symbol its type twice. A formula with Booleans
// as terms does not pass pc_ground_scope_term, which matters only when the
// proof cites it.
static int pc_ground_originals(void) {
  if (!pc_tff_inputs.n) {
    return 0;
  }
  pc_tff_fof_reset_erasure();
  PcErasedRecords names = {0};
  I10StrMap symbols = {0};
  int goals = 0;
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source) {
      return 0;
    }
    // The text of a file included twice. Other formulas may share a name.
    if (pc_erased_record(&names, i) == 0) {
      continue;
    }
    i10_ss_add(&g_te_names, r->name);
    if (r->decl) {
      int *first = i10_sm_slot(&symbols, r->decl->name);
      if (r->decl->ntv || r->decl->tarity ||
          (*first && !pc_ground_same_decl(pc_tff_inputs.v[*first - 1], r))) {
        pc_thf_trace("PCDBG ground TF0 refused the type of %s\n", r->decl->name);
        return 0;
      }
      if (!*first) {
        i10_push(&g_i10_decls, r->decl);
        *first = i + 1;
      }
    } else if (!r->formula || (goals += r->role == PC_ROLE_CONJ) > 1) {
      return 0;
    }
  }
  te_declare();
  for (int i = 0; i < g_i10_decls.n; i++) {
    const I10Decl *d = g_i10_decls.v[i];
    int ok = d->is_sort || !strcmp(d->res, "$o") || te_sort_ok(d->res);
    for (int j = 0; ok && !d->is_sort && j < d->nargs; j++) {
      ok = te_sort_ok(d->args[j]) || strcmp(d->args[j], "$o") == 0;
    }
    if (!ok) {
      pc_thf_trace("PCDBG ground TF0 refused the sorts of %s\n", d->name);
      return 0;
    }
  }
  I10StrSet cited = {0};
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcGt *file = pc_tff_source_file(((const PcTffRecord *)pc_tff_steps.v[i])->source);
    if (file != NULL) {
      i10_ss_add(&cited, file->kid[1]->functor);
    }
  }
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    int read = r->formula && (i10_ss_has(&cited, r->name) || !pc_ground_boolean(r->formula, 0));
    if (read && !pc_ground_read(r->formula)) {
      pc_thf_trace("PCDBG ground TF0 refused the formula %s\n", r->name);
      return 0;
    }
  }
  return 1;
}

static int pc_ground_step(PcGround *s, const PcTffRecord *r) {
  if (!r->formula || !r->source) {
    return 0;
  }
  if (!pc_ground_read(r->formula)) {
    return 0;
  }
  int ok;
  int introduced = pc_tff_gt(r->source, "introduced", 2) || pc_tff_gt(r->source, "introduced", 3);
  if (introduced && pc_tff_gt(r->source->kid[0], "definition", 0)) {
    ok = pc_ground_definition(s, r);
  } else if (introduced) {
    ok = r->role != PC_ROLE_CONJ && r->role != PC_ROLE_NEGCONJ && pc_ground_lemma(r);
  } else if (r->definition) {
    ok = 0;
  } else if (pc_tff_source_file(r->source)) {
    ok = pc_ground_leaf(s, r);
  } else {
    ok = pc_ground_infer(s, r);
  }
  return ok && pc_ground_symbols(s, r->formula);
}

// Notes the symbols the source of record i says it introduces.
static void pc_ground_sources(PcGround *s, const PcGt *g, int i, int depth) {
  if (!g || depth > 4) {
    return;
  }
  if (pc_tff_gt(g, "new_symbols", 2) && g->kid[1]->is_list) {
    for (int j = 0; j < g->kid[1]->nkid; j++) {
      if (pc_tff_gt(g->kid[1]->kid[j], NULL, 0)) {
        *i10_sm_slot(&s->source, g->kid[1]->kid[j]->functor) = i + 1;
      }
    }
    return;
  }
  for (int j = 0; j < g->nkid; j++) {
    pc_ground_sources(s, g->kid[j], i, depth + 1);
  }
}

static int pc_ground_visit(PcGround *s, int i, int debug);

static int pc_ground_visit_term(PcGround *s, const I10Term *t, int i, int debug) {
  if (t->var) {
    return 1;
  }
  int id = i10_sm_get(&s->source, t->fun->name->base);
  if (id && id != i + 1 && !pc_ground_visit(s, id - 1, debug)) {
    return 0;
  }
  for (int j = 0; j < t->nargs; j++) {
    if (!pc_ground_visit_term(s, t->args[j], i, debug)) {
      return 0;
    }
  }
  return 1;
}

static int pc_ground_visit_form(PcGround *s, const I10Form *f, int i, int debug) {
  if (f->kind == I10F_LIT) {
    const I10Atom *a = f->lit->a;
    return pc_ground_visit_term(s, a->l, i, debug) &&
           (!a->eq || pc_ground_visit_term(s, a->r, i, debug));
  }
  for (int j = 0; j < f->n; j++) {
    if (!pc_ground_visit_form(s, f->k[j], i, debug)) {
      return 0;
    }
  }
  return 1;
}

// Checks record i after the records it cites and those that introduce its
// symbols: a proof may name a clause of a witness before the witness.
static int pc_ground_visit(PcGround *s, int i, int debug) {
  const PcTffRecord *r = pc_tff_steps.v[i];
  if (s->state[i]) {
    return s->state[i] == 2;
  }
  s->state[i] = 1;
  const PcGt *src = r->source;
  const PcGt *cited = pc_tff_gt(src, "inference", 3) && src->kid[2]->is_list ? src->kid[2] : NULL;
  for (int j = 0; cited && j < cited->nkid; j++) {
    int id = pc_tff_gt(cited->kid[j], NULL, 0) ? i10_sm_get(&s->index, cited->kid[j]->functor) : 0;
    if (id && !pc_ground_visit(s, id - 1, debug)) {
      return 0;
    }
  }
  if ((r->formula && !pc_ground_visit_form(s, r->formula, i, debug)) || !pc_ground_step(s, r)) {
    if (debug) {
      fprintf(stderr, "PCDBG ground TF0 refused record: %s\n", r->name);
    }
    return 0;
  }
  s->state[i] = 2;
  *i10_sm_slot(&s->checked, r->name) = i + 1;
  return 1;
}

static int pc_tf0_ground(int debug) {
  if (pc_tff_steps.n < 2 || !pc_ground_originals()) {
    if (debug) {
      fprintf(stderr, "PCDBG ground TF0 refused the problem\n");
    }
    return 0;
  }
  PcGround s = {.state = i10_alloc((size_t)pc_tff_steps.n)};
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    int *name = i10_sm_slot(&s.index, r->name);
    if (*name || (r->decl && !pc_ground_declare(&s, r))) {
      if (debug) {
        fprintf(stderr, "PCDBG ground TF0 refused record: %s\n", r->name);
      }
      return 0;
    }
    *name = i + 1;
    s.state[i] = r->decl ? 2 : 0;
    pc_ground_sources(&s, r->source, i, 0);
  }
  // A symbol that no record says it introduces stands for any value.
  for (int i = 0; i < pc_tff_steps.n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    if (r->decl && !i10_sm_get(&s.source, r->decl->name) &&
        i10_sm_get(&s.witness, r->decl->name) == PC_GROUND_DECLARED) {
      *i10_sm_slot(&s.witness, r->decl->name) = PC_GROUND_INTRODUCED;
    }
  }
  for (int i = 0; i < pc_tff_steps.n; i++) {
    if (!pc_ground_visit(&s, i, debug)) {
      return 0;
    }
  }
  const PcTffRecord *last = pc_tff_steps.v[pc_tff_steps.n - 1];
  if (!last->formula || !i10_is_false(last->formula) || last->role != PC_ROLE_PLAIN) {
    if (debug) {
      fprintf(stderr, "PCDBG ground TF0 refused the last record: %s\n", last->name);
    }
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG ground TF0 verified: %d originals, %d records\n",
            pc_tff_inputs.n, pc_tff_steps.n);
  }
  return 1;
}
