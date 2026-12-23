// Lift a clausal TF0 proof through the identity interpretation of sort
// tags. Unresolved or conflicting sorts leave the original proof intact.
typedef struct {
  const char *sort;
  u32         parent;
} TffProofType;

typedef struct {
  u32         var;
  const char *sort;
} TffProofValue;

typedef struct {
  const char *name;
  const char *role;
  I10Form    *form;
  const char *source;
  size_t      source_len;
  I10Vec      witnesses;
  int         rec;
  const char *skolem_parent;
  const char *guard;
  const char *ins;
  const char *def;
  int         tag_axiom;
  int         omit;
} TffProofRecord;

typedef struct {
  I10Term *binding;
  u32      args;
  int      arity;
  u8       seen;
  u8       bound;
} TffProofSkolem;

// A function or predicate a definition of the proof introduces.
typedef struct {
  const char *name;
  u32         res;
  u32         args;
  int         arity;
  u8          pred;
} TffProofDef;

typedef struct {
  TeSym        sym;
  const char  *tfa;
  const TaNum *num;
} TffProofArith;

typedef struct {
  TffProofType   *types;
  TffProofSkolem *skolem;
  TffProofRecord *record;
  u32             count;
  u32             cap;
  u32             sk_base;
  I10StrMap       tags;
  I10StrMap       def;
  I10Vec          defs;
  I10StrMap       arith;
  I10Vec          arith_syms;
  I10StrSet       symbols;
  I10StrSet       guards;
  I10StrSet       ins;
} TffProof;

static _Noreturn void tff_proof_fail_at(int line) {
  i10_fail(I10_RC_INPUT, "cannot lift the clausal proof to TF0 (tff_proof.c:%d)", line);
}
#define tff_proof_fail() tff_proof_fail_at(__LINE__)

static u32 tff_proof_type_slots(TffProof *proof, u32 extra) {
  u32 start = proof->count;
  if (extra > UINT32_MAX - start) {
    tff_proof_fail();
  }
  u32 count = start + extra;
  if (count > proof->cap) {
    u32 cap = proof->cap > UINT32_MAX / 2u ? UINT32_MAX : 2u * proof->cap;
    if (cap < count) {
      cap = count;
    }
    if ((u64)cap * sizeof *proof->types > SIZE_MAX) {
      tff_proof_fail();
    }
    TffProofType *types = i10_alloc((size_t)cap * sizeof *types);
    if (start != 0u) {
      memcpy(types, proof->types, (size_t)start * sizeof *types);
    }
    proof->types = types;
    proof->cap = cap;
  }
  for (u32 i = start; i < count; i++) {
    proof->types[i].parent = i;
  }
  proof->count = count;
  return start;
}

static TffProofType *tff_proof_root(TffProof *proof, u32 id) {
  while (proof->types[id].parent != id) {
    u32 p = proof->types[id].parent;
    proof->types[id].parent = proof->types[p].parent;
    id = p;
  }
  return &proof->types[id];
}

static void tff_proof_same(TffProof *proof, TffProofValue a, TffProofValue b) {
  TffProofType *x = a.var ? tff_proof_root(proof, a.var) : NULL;
  TffProofType *y = b.var ? tff_proof_root(proof, b.var) : NULL;
  const char *s = x != NULL ? x->sort : a.sort;
  const char *t = y != NULL ? y->sort : b.sort;
  if (s != NULL && t != NULL && strcmp(s, t) != 0) {
    tff_proof_fail();
  }
  if (x != NULL) {
    x->sort = s != NULL ? s : t;
  }
  if (y != NULL) {
    y->sort = t != NULL ? t : s;
    if (x != NULL) {
      y->parent = x->parent;
    }
  }
}

static int tff_proof_is_skolem(const char *name) {
  size_t n = strlen(g_fof_sk_prefix);
  return strncmp(name, g_fof_sk_prefix, n) == 0 && isdigit((unsigned char)name[n]);
}

static u32 tff_proof_skolem(const char *name) {
  if (!tff_proof_is_skolem(name)) {
    tff_proof_fail();
  }
  char *end;
  unsigned long id = strtoul(name + strlen(g_fof_sk_prefix), &end, 10);
  if (*end != '\0' || id >= g_fol_skolem_next) {
    tff_proof_fail();
  }
  return (u32)id;
}

// A real numeral without a finite decimal, such as 1/3, as a quotient.
static I10Term *tff_proof_fraction(const TaNum *num) {
  char buf[48];
  I10Term *part[2];
  part[0] = i10_app(i10_symbol(i10_fmt("\x03%s.0", ta_i128_str(num->n, buf)), 0, 0), NULL, 0);
  part[1] = i10_app(i10_symbol(i10_fmt("\x03%s.0", ta_i128_str(num->d, buf)), 0, 0), NULL, 0);
  return i10_app(i10_symbol("\x03$quotient", 2, 0), part, 2);
}

static TffProofValue tff_proof_term(TffProof *proof, I10Term *term, int depth) {
  if (depth > 512 || cli_fe_late()) {
    tff_proof_fail();
  }
  if (term->var != NULL) {
    return (TffProofValue){(u32)term->var->id + 1u, NULL};
  }
  if (term->fun == NULL) {
    tff_proof_fail();
  }
  const char *name = term->fun->name->base;
  int tag = *i10_sm_slot(&proof->tags, name);
  if (tag != 0) {
    if (term->nargs != 1) {
      tff_proof_fail();
    }
    TffProofValue inner = tff_proof_term(proof, term->args[0], depth + 1);
    TffProofValue typed = {0, (const char *)g_te_bad.v[tag - 1]};
    tff_proof_same(proof, inner, typed);
    *term = *term->args[0];
    return typed;
  }
  int aix = *i10_sm_slot(&proof->arith, name);
  if (aix != 0) {
    const TffProofArith *a = proof->arith_syms.v[aix - 1];
    if (a->tfa == NULL && a->num != NULL && a->num->s == TA_REAL && term->nargs == 0) {
      *term = *tff_proof_fraction(a->num);
      return (TffProofValue){0, a->sym.res};
    }
    if (a->tfa == NULL || a->sym.nargs != term->nargs ||
        term->fun->pred != (strcmp(a->sym.res, "$o") == 0)) {
      tff_proof_fail();
    }
    for (int i = 0; i < a->sym.nargs; i++) {
      tff_proof_same(proof, tff_proof_term(proof, term->args[i], depth + 1),
                     (TffProofValue){0, a->sym.args[i]});
    }
    term->fun = i10_symbol(a->tfa, term->nargs, term->fun->pred);
    return (TffProofValue){0, a->sym.res};
  }
  const TeSym *sym = te_sym_find(name);
  if (sym == NULL) {
    if (term->fun->pred && term->nargs == 0 && i10_ss_has(&proof->guards, name)) {
      return (TffProofValue){0, "$o"};
    }
    if (i10_ss_has(&proof->ins, name)) {
      if (!term->fun->pred || term->nargs != 1) {
        tff_proof_fail();
      }
      tff_proof_same(proof, tff_proof_term(proof, term->args[0], depth + 1),
                     (TffProofValue){0, "$int"});
      return (TffProofValue){0, "$o"};
    }
    int dix = *i10_sm_slot(&proof->def, name);
    if (dix != 0) {
      const TffProofDef *d = proof->defs.v[dix - 1];
      if (d->arity != term->nargs || d->pred != (term->fun->pred != 0)) {
        tff_proof_fail();
      }
      for (int i = 0; i < d->arity; i++) {
        tff_proof_same(proof, tff_proof_term(proof, term->args[i], depth + 1),
                       (TffProofValue){d->args + (u32)i, NULL});
      }
      return d->pred ? (TffProofValue){0, "$o"} : (TffProofValue){d->res, NULL};
    }
    if (term->fun->pred) {
      tff_proof_fail();
    }
    u32 id = tff_proof_skolem(name);
    TffProofSkolem *sk = &proof->skolem[id];
    if (!sk->seen) {
      sk->seen = 1u;
      sk->arity = term->nargs;
      sk->args = tff_proof_type_slots(proof, (u32)term->nargs);
    }
    if (sk->arity != term->nargs) {
      tff_proof_fail();
    }
    for (int i = 0; i < sk->arity; i++) {
      tff_proof_same(proof, tff_proof_term(proof, term->args[i], depth + 1),
                     (TffProofValue){sk->args + (u32)i, NULL});
    }
    if (proof->record->rec >= 0) {
      const ProvRec *orig = &g_prov_rec[proof->record->rec];
      if (id >= orig->sk0 && id < orig->skn) {
        if (sk->binding != NULL && !i10_eq_term(sk->binding, term)) {
          tff_proof_fail();
        }
        sk->binding = term;
      }
    }
    return (TffProofValue){proof->sk_base + id, NULL};
  }
  if (sym->nargs != term->nargs || term->fun->pred != (strcmp(sym->res, "$o") == 0)) {
    tff_proof_fail();
  }
  i10_ss_add(&proof->symbols, name);
  for (int i = 0; i < sym->nargs; i++) {
    tff_proof_same(proof, tff_proof_term(proof, term->args[i], depth + 1),
                   (TffProofValue){0, sym->args[i]});
  }
  return (TffProofValue){0, sym->res};
}

// The sort of a sort-indexed equality written as a predicate, or NULL.
static const char *tff_proof_eq_sort(const I10Term *atom) {
  if (atom->fun == NULL || atom->nargs != 2) {
    return NULL;
  }
  for (int i = 0; i < g_te_native_neq; i++) {
    if (strcmp(atom->fun->name->base, g_te_native_eq[i]) == 0) {
      return (const char *)g_te_eq_sort.v[i];
    }
  }
  return NULL;
}

static I10Form *tff_proof_form(TffProof *proof, I10Form *form, int depth) {
  if (depth > 512 || cli_fe_late()) {
    tff_proof_fail();
  }
  if (form->kind == I10F_LIT) {
    I10Atom *a = form->lit->a;
    if (g_te_guards && !a->eq && a->l->fun != NULL) {
      int tag = *i10_sm_slot(&proof->tags, a->l->fun->name->base);
      if (tag != 0) {
        if (a->l->nargs != 1) {
          tff_proof_fail();
        }
        TffProofValue inner = tff_proof_term(proof, a->l->args[0], 0);
        tff_proof_same(proof, inner, (TffProofValue){0, (const char *)g_te_bad.v[tag - 1]});
        return form->lit->neg ? i10_ffalse() : i10_ftrue();
      }
    }
    const char *sort = a->eq ? NULL : tff_proof_eq_sort(a->l);
    if (sort != NULL) {
      a = i10_atom(1, a->l->args[0], a->l->args[1]);
      form = i10_flit(i10_lit(form->lit->neg, a));
      tff_proof_same(proof, tff_proof_term(proof, a->l, 0), (TffProofValue){0, sort});
    }
    int was_reflexive = a->eq && i10_eq_term(a->l, a->r);
    TffProofValue lhs = tff_proof_term(proof, a->l, 0);
    TffProofValue rhs = a->eq ? tff_proof_term(proof, a->r, 0)
                             : (TffProofValue){0, "$o"};
    tff_proof_same(proof, lhs, rhs);
    if (a->eq && !was_reflexive && i10_eq_term(a->l, a->r)) {
      return form->lit->neg ? i10_ffalse() : i10_ftrue();
    }
  }
  for (int i = 0; i < form->n; i++) {
    form->k[i] = tff_proof_form(proof, form->k[i], depth + 1);
  }
  return form;
}

// Propagate constants introduced by sort-tag erasure through the connectives.
static I10Form *tff_proof_fold(I10Form *f) {
  for (int i = 0; i < f->n; i++) {
    f->k[i] = tff_proof_fold(f->k[i]);
  }
  switch (f->kind) {
    case I10F_NOT:
      if (i10_is_true(f->k[0])) {
        return i10_ffalse();
      }
      if (i10_is_false(f->k[0])) {
        return i10_ftrue();
      }
      break;
    case I10F_AND:
    case I10F_OR: {
      int n = 0;
      for (int i = 0; i < f->n; i++) {
        I10Form *term = f->k[i];
        if (f->kind == I10F_AND ? i10_is_false(term) : i10_is_true(term)) {
          return term;
        }
        if (!(f->kind == I10F_AND ? i10_is_true(term) : i10_is_false(term))) {
          f->k[n++] = term;
        }
      }
      return n == 1 ? f->k[0] : i10_flist(f->kind, f->k, n);
    }
    case I10F_CONN:
      if (f->conn == I10C_IMPLIES && i10_is_true(f->k[0])) {
        return f->k[1];
      }
      break;
    default:
      break;
  }
  return f;
}

static void tff_proof_witnesses(TffProofRecord *rec, I10Form *parent) {
  if (parent->kind == I10F_EX) {
    for (int i = 0; i < parent->vs.n; i++) {
      I10Name *v = parent->vs.v[i];
      for (int j = 0; j < rec->witnesses.n; j++) {
        const I10Name *old = rec->witnesses.v[j];
        if (strcmp(v->base, old->base) == 0) {
          // The record binds each witness by the name of its variable.
          v->base = i10_fmt("%s_w%d", v->base, rec->witnesses.n);
          break;
        }
      }
      i10_push(&rec->witnesses, v);
    }
  }
  for (int i = 0; i < parent->n; i++) {
    tff_proof_witnesses(rec, parent->k[i]);
  }
}

// The sort of a plain equation between variables: the only sort the problem
// uses, or its arithmetic sort when the others write their equations as
// predicates.
static const char *tff_proof_plain_sort(void) {
  const char *sort = NULL;
  int others = 0;
  for (int i = 0; i < g_te_used.n; i++) {
    if (strcmp(g_te_used.v[i], "$o") != 0) {
      others += sort != NULL;
      sort = g_te_used.v[i];
    }
  }
  if (sort != NULL && others == 0) {
    return sort;
  }
  sort = NULL;
  for (int s = 0; s < TA_NSORTS; s++) {
    if (g_ta_theory[s]) {
      if (sort != NULL) {
        return NULL;
      }
      sort = k_ta_sort[s];
    }
  }
  return sort;
}

static void tff_proof_binders(TffProof *proof, I10Form *f) {
  for (int i = 0; i < f->n; i++) {
    tff_proof_binders(proof, f->k[i]);
  }
  if (f->kind != I10F_ALL && f->kind != I10F_EX) {
    return;
  }
  int n = 0;
  for (int i = 0; i < f->vs.n; i++) {
    I10Name *v = f->vs.v[i];
    TffProofType *type = tff_proof_root(proof, (u32)v->id + 1u);
    if (type->sort == NULL) {
      if (!i10_vs_has(i10_free(f->k[0]), v)) {
        continue;
      }
      type->sort = tff_proof_plain_sort();
    }
    v->sort = type->sort;
    if (v->sort == NULL || strcmp(v->sort, "$o") == 0) {
      tff_proof_fail();
    }
    f->vs.v[n++] = v;
  }
  f->vs.n = n;
  if (n == 0) {
    *f = *f->k[0];
  }
}

// A split name is a fresh Boolean constant defined by a closed component.
static const char *tff_proof_guard(TffProofRecord *rec) {
  I10Form *f = rec->form;
  if (strcmp(rec->role, "definition") != 0 || f->kind != I10F_EQUIV || f->n != 2 ||
      f->k[0]->kind != I10F_LIT || i10_free(f->k[1]).n != 0) {
    tff_proof_fail();
  }
  I10Lit *lit = f->k[0]->lit;
  I10Term *term = lit->a->l;
  if (lit->neg || lit->a->eq || term->fun == NULL || !term->fun->pred || term->nargs != 0) {
    tff_proof_fail();
  }
  const char *name = term->fun->name->base;
  const char *source = i10_fmt(", introduced(definition, [new_symbols(naming, [%s])], [avatar_definition]))", name);
  if (te_sym_find(name) != NULL || strlen(source) != rec->source_len ||
      memcmp(source, rec->source, rec->source_len) != 0) {
    tff_proof_fail();
  }
  return name;
}

// t is a symbol applied to distinct variables, all of those in free.
static int tff_proof_head(const I10Term *t, I10VSet free) {
  if (t->fun == NULL) {
    return 0;
  }
  for (int i = 0; i < t->nargs; i++) {
    if (t->args[i]->var == NULL) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (t->args[i]->var == t->args[j]->var) {
        return 0;
      }
    }
  }
  I10Vec vars = {0};
  i10_term_vars((I10Term *)t, &vars);
  return i10_vs_diff(free, i10_vs_of((I10Name **)vars.v, vars.n)).n == 0;
}

// The definition P(X,...) <=> F or f(X,...) = t of a symbol of the proof.
static const I10Term *tff_proof_def(const TffProofRecord *rec) {
  const I10Form *f = rec->form;
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  const I10Term *head[2] = {NULL, NULL};
  const char *kind = "naming";
  if (f->kind == I10F_EQUIV && f->n == 2 && f->k[0]->kind == I10F_LIT && !f->k[0]->lit->neg &&
      !f->k[0]->lit->a->eq) {
    head[0] = tff_proof_head(f->k[0]->lit->a->l, i10_free(f->k[1])) ? f->k[0]->lit->a->l : NULL;
  } else if (f->kind == I10F_LIT && !f->lit->neg && f->lit->a->eq) {
    kind = "definition";
    for (int side = 0; side < 2; side++) {
      I10Term *t = side ? f->lit->a->l : f->lit->a->r;
      I10Vec vars = {0};
      i10_term_vars(side ? f->lit->a->r : f->lit->a->l, &vars);
      head[side] = tff_proof_head(t, i10_vs_of((I10Name **)vars.v, vars.n)) ? t : NULL;
    }
  }
  for (int i = 0; i < 2; i++) {
    if (head[i] == NULL || te_sym_find(head[i]->fun->name->base) != NULL) {
      continue;
    }
    const char *source = i10_fmt(", introduced(definition, [new_symbols(%s, [%s])]))", kind,
                                 head[i]->fun->name->base);
    if (strlen(source) == rec->source_len && memcmp(source, rec->source, rec->source_len) == 0) {
      return head[i];
    }
  }
  return NULL;
}

static void tff_proof_define(TffProof *proof, const I10Term *head) {
  TffProofDef *d = i10_alloc(sizeof *d);
  d->name = head->fun->name->base;
  d->arity = head->nargs;
  d->pred = head->fun->pred != 0;
  d->res = tff_proof_type_slots(proof, (u32)head->nargs + 1u);
  d->args = d->res + 1u;
  i10_push(&proof->defs, d);
  *i10_sm_slot(&proof->def, d->name) = proof->defs.n;
}

// Inequality splitting defines P(X) <=> X != t for one closed integer term.
static const char *tff_proof_ins(const TffProofRecord *rec) {
  I10Form *f = rec->form;
  if (!g_cli_tfa || !i10_ss_has(&g_te_used_set, "$int") || strcmp(rec->role, "plain") != 0 ||
      f->kind != I10F_ALL || f->vs.n != 1 || f->n != 1) {
    tff_proof_fail();
  }
  I10Form *body = f->k[0];
  if (body->kind != I10F_EQUIV || body->n != 2 || body->k[0]->kind != I10F_LIT ||
      body->k[1]->kind != I10F_LIT) {
    tff_proof_fail();
  }
  I10Lit  *head = body->k[0]->lit;
  I10Lit  *neq  = body->k[1]->lit;
  I10Term *term = head->a->l;
  if (head->neg || head->a->eq || term->fun == NULL || !term->fun->pred || term->nargs != 1 ||
      term->args[0]->var != f->vs.v[0] || !neq->neg || !neq->a->eq || neq->a->l->var != f->vs.v[0]) {
    tff_proof_fail();
  }
  I10Vec vars = {0};
  i10_term_vars(neq->a->r, &vars);
  const char *name = term->fun->name->base;
  const char *source = i10_fmt(", introduced(definition, [new_symbols(definition, [%s])]))", name);
  if (vars.n || strncmp(name, "sP", 2) != 0 || !name[2] || name[2 + strspn(name + 2, "0123456789")] ||
      te_sym_find(name) != NULL || strlen(source) != rec->source_len ||
      memcmp(source, rec->source, rec->source_len) != 0) {
    tff_proof_fail();
  }
  return name;
}

// A generated tag fixed point becomes reflexive when the tag is erased.
static int tff_proof_tag_axiom(const TffProofRecord *rec) {
  if (strcmp(rec->role, "axiom") != 0) {
    return 0;
  }
  I10Form *f = rec->form;
  while (f->kind == I10F_ALL || (g_te_guards && f->kind == I10F_EX)) {
    f = f->k[0];
  }
  if (f->kind != I10F_LIT || f->lit->neg) {
    return 0;
  }
  I10Term *left = f->lit->a->l;
  if (g_te_guards) {
    if (f->lit->a->eq || left->fun == NULL || left->nargs != 1) {
      return 0;
    }
  } else {
    if (!f->lit->a->eq || left->fun == NULL || left->nargs != 1 ||
        !i10_eq_term(left->args[0], f->lit->a->r)) {
      return 0;
    }
  }
  const char *name = left->fun->name->base;
  int found = 0;
  for (int i = 0; i < g_te_tagfn.n; i++) {
    if (strcmp(name, g_te_tagfn.v[i]) == 0) {
      found = 1;
      break;
    }
  }
  if (!found) {
    return 0;
  }
  const char *source = i10_fmt(", introduced(definition, [new_symbols(definition, [%s])]))", name);
  return strlen(source) == rec->source_len && memcmp(source, rec->source, rec->source_len) == 0;
}

static int tff_proof_tgt_def(const TffProofRecord *rec) {
  if (rec->form == NULL || rec->form->kind != I10F_LIT || rec->form->lit->neg ||
      !rec->form->lit->a->eq || rec->form->lit->a->r->fun == NULL ||
      rec->form->lit->a->r->nargs != 0) {
    return 0;
  }
  const char *nm = rec->form->lit->a->r->fun->name->base;
  if (!tff_proof_is_skolem(nm)) {
    return 0;
  }
  const char *src = i10_fmt(", introduced(definition, [new_symbols(definition, [%s])]))", nm);
  return strlen(src) == rec->source_len && memcmp(src, rec->source, rec->source_len) == 0;
}

static int tff_proof_theory_axiom(const TffProofRecord *rec) {
  static const char source[] = ", introduced(theory_axiom, []))";
  return strcmp(rec->role, "axiom") == 0 &&
         rec->source_len == sizeof(source) - 1u &&
         memcmp(rec->source, source, sizeof(source) - 1u) == 0;
}

static const char *tff_proof_real_text(const TaNum *num) {
  if (num->d == 1) {
    char nb[48];
    return i10_fmt("\x03%s.0", ta_i128_str(num->n, nb));
  }
  ta_i128 d = num->d;
  int twos = 0, fives = 0;
  while ((d % 2) == 0) {
    d /= 2;
    twos++;
  }
  while ((d % 5) == 0) {
    d /= 5;
    fives++;
  }
  if (d != 1) {
    return NULL;
  }
  // The text holds at most 60 digits; a numeral the search computed
  // (1/2^100 halves to 100 places) can need more, and has no text then.
  int scale = twos > fives ? twos : fives;
  if (scale > 60) {
    return NULL;
  }
  ta_i128 v = ta_abs(num->n);
  for (int i = twos; i < scale; i++) {
    if (!ta_mul_ok(v, 2, &v)) {
      return NULL;
    }
  }
  for (int i = fives; i < scale; i++) {
    if (!ta_mul_ok(v, 5, &v)) {
      return NULL;
    }
  }
  char digits[64];
  int nd = 0;
  do {
    digits[nd++] = (char)('0' + (int)(v % 10));
    v /= 10;
  } while (v > 0 && nd < 60);
  if (v > 0) {
    return NULL;
  }
  char buf[80];
  int o = 0;
  buf[o++] = '\x03';
  if (num->n < 0) {
    buf[o++] = '-';
  }
  if (nd <= scale) {
    buf[o++] = '0';
    buf[o++] = '.';
    for (int i = 0; i < scale - nd; i++) {
      buf[o++] = '0';
    }
    for (int i = nd - 1; i >= 0; i--) {
      buf[o++] = digits[i];
    }
  } else {
    for (int i = nd - 1; i >= scale; i--) {
      buf[o++] = digits[i];
    }
    buf[o++] = '.';
    for (int i = scale - 1; i >= 0; i--) {
      buf[o++] = digits[i];
    }
  }
  buf[o] = '\0';
  return i10_fmt("%s", buf);
}

static void tff_proof_load_arith(TffProof *proof) {
  for (int i = 0; i < g_te_fof.cap; i++) {
    if (g_te_fof.key[i] == NULL || g_te_fof.val[i] == 0) {
      continue;
    }
    const char *internal = g_te_fof.key[i];
    const char *fof_name = g_te_fofname.v[g_te_fof.val[i] - 1];
    TffProofArith *a = i10_alloc(sizeof *a);
    a->sym.name = fof_name;
    if (internal[0] == '\x01') {
      const TaNum *num = g_ta_numv.v[*i10_sm_slot(&g_ta_numix, internal) - 1];
      a->num = num;
      a->sym.nargs = 0;
      a->sym.res = k_ta_sort[num->s];
      char nb[48], db[48];
      if (num->s == TA_INT) {
        a->tfa = i10_fmt("\x03%s", ta_i128_str(num->n, nb));
      } else if (num->s == TA_RAT) {
        a->tfa = i10_fmt("\x03%s/%s", ta_i128_str(num->n, nb), ta_i128_str(num->d, db));
      } else {
        a->tfa = tff_proof_real_text(num);
      }
    } else if (internal[0] == '\x02') {
      int code = *i10_sm_slot(&g_ta_code, internal) - 1;
      int s = code / TA_NOPS;
      int op_idx = code % TA_NOPS;
      const TaOp *op = &k_ta_op[op_idx];
      if (op->arity < 0) {
        continue;
      }
      int r = ta_op_res(op_idx, s);
      a->sym.nargs = op->arity;
      a->sym.args = i10_alloc((size_t)(op->arity > 0 ? op->arity : 1) * sizeof(const char *));
      for (int k = 0; k < op->arity; k++) {
        a->sym.args[k] = k_ta_sort[s];
      }
      a->sym.res = r < 0 ? "$o" : k_ta_sort[r];
      a->tfa = i10_fmt("\x03%s", op->tptp);
    } else {
      continue;
    }
    i10_push(&proof->arith_syms, a);
    *i10_sm_slot(&proof->arith, fof_name) = proof->arith_syms.n;
  }
}

static I10Vec tff_proof_read(const char *text, I10StrMap *names) {
  I10Vec records = {0};
  I10Parser ps = {.p = text, .file = "clausal proof", .line = 1};
  i10_lex(&ps);
  while (ps.tok != I10T_EOF) {
    if (ps.tok != I10T_ATOM) {
      tff_proof_fail();
    }
    int cnf = strcmp(ps.text, "cnf") == 0;
    if (!cnf && strcmp(ps.text, "fof") != 0) {
      tff_proof_fail();
    }
    TffProofRecord *rec = i10_alloc(sizeof *rec);
    rec->rec = -1;
    i10_lex(&ps);
    i10_expect(&ps, I10T_LP, "'('");
    rec->name = ps.text;
    i10_expect(&ps, I10T_ATOM, "record name");
    i10_expect(&ps, I10T_COMMA, "','");
    rec->role = ps.text;
    i10_expect(&ps, I10T_ATOM, "role");
    i10_expect(&ps, I10T_COMMA, "','");
    I10Scope scope = {.cnf = cnf};
    g_i10_counter++;
    rec->form = i10_p_formula(&ps, &scope);
    if (cnf) {
      I10VSet vars = i10_free(rec->form);
      if (vars.n > 0) {
        rec->form = i10_fq(I10F_ALL, vars, rec->form);
      }
    }
    rec->source = ps.p - 1;
    i10_expect(&ps, I10T_COMMA, "','");
    int introduced = ps.tok == I10T_ATOM && strcmp(ps.text, "introduced") == 0;
    i10_skip_balanced(&ps);
    rec->source_len = (size_t)(ps.p - rec->source);
    if (introduced) {
      rec->tag_axiom = tff_proof_tag_axiom(rec);
      if (!rec->tag_axiom && !tff_proof_theory_axiom(rec) && !tff_proof_tgt_def(rec)) {
        const I10Term *head = tff_proof_def(rec);
        if (head != NULL) {
          rec->def = head->fun->name->base;
        } else if (rec->form->kind == I10F_ALL) {
          rec->ins = tff_proof_ins(rec);
          rec->role = "definition";
        } else {
          rec->guard = tff_proof_guard(rec);
        }
      }
    }
    i10_expect(&ps, I10T_RP, "')'");
    i10_expect(&ps, I10T_DOT, "'.'");
    i10_push(&records, rec);
    int *slot = i10_sm_slot(names, rec->name);
    if (*slot != 0) {
      tff_proof_fail();
    }
    *slot = records.n;
  }
  return records;
}

static void tff_proof_binds(TffProof *proof, TffProofRecord *r, const I10Vec *records,
                            I10StrMap *names) {
  if (tff_proof_tgt_def(r)) {
    u32 id = tff_proof_skolem(r->form->lit->a->r->fun->name->base);
    proof->skolem[id].bound = 1u;
    proof->skolem[id].binding = r->form->lit->a->r;
    return;
  }
  if (r->name[0] != 'f' || !isdigit((unsigned char)r->name[1])) {
    return;
  }
  char *suffix;
  unsigned long idx = strtoul(r->name + 1, &suffix, 10);
  if (strcmp(suffix, "_sk") != 0 || idx >= (unsigned long)g_prov_nrec) {
    return;
  }
  const ProvRec *orig = &g_prov_rec[idx];
  if (orig->sk0 == orig->skn) {
    return;
  }
  int parent = *i10_sm_slot(names, i10_fmt("f%lu_nnf", idx));
  if (parent == 0) {
    tff_proof_fail();
  }
  TffProofRecord *nnf = records->v[parent - 1];
  tff_proof_witnesses(r, nnf->form);
  if ((u32)r->witnesses.n != orig->skn - orig->sk0) {
    tff_proof_fail();
  }
  r->rec = (int)idx;
  r->skolem_parent = nnf->name;
  for (int k = 0; k < r->witnesses.n; k++) {
    const I10Name *v = r->witnesses.v[k];
    u32 id = orig->sk0 + (u32)k;
    proof->skolem[id].bound = 1u;
    tff_proof_same(proof, (TffProofValue){proof->sk_base + id, NULL},
                   (TffProofValue){(u32)v->id + 1u, NULL});
  }
}

static int tff_proof_has_quant(const I10Form *f) {
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    return 1;
  }
  for (int i = 0; i < f->n; i++) {
    if (tff_proof_has_quant(f->k[i])) {
      return 1;
    }
  }
  return 0;
}

static void tff_proof_direct_skolem(TffProof *proof, TffProofRecord *r,
                                   const I10Vec *records, I10StrMap *names) {
  if (r->rec < 0 || !g_prov_rec[r->rec].is_conj) {
    return;
  }
  const ProvRec *orig = &g_prov_rec[r->rec];
  for (u32 k = orig->sk0; k < orig->skn; k++) {
    if (proof->skolem[k].arity != 0) {
      return;
    }
  }
  int parent = *i10_sm_slot(names, i10_fmt("f%d_neg", r->rec));
  if (parent == 0) {
    return;
  }
  const TffProofRecord *negation = records->v[parent - 1];
  if (negation->form->kind != I10F_NOT) {
    return;
  }
  const I10Form *f = negation->form->k[0];
  int witness = 0;
  for (;;) {
    if (f->kind == I10F_ALL) {
      for (int v = 0; v < f->vs.n; v++, witness++) {
        if (witness >= r->witnesses.n) {
          return;
        }
        const I10Name *binding = r->witnesses.v[witness];
        if (strcmp(binding->base, f->vs.v[v]->base) != 0 ||
            strcmp(binding->sort, f->vs.v[v]->sort) != 0) {
          return;
        }
      }
      f = f->k[0];
    } else if (f->kind == I10F_CONN && f->conn == I10C_IMPLIES && !tff_proof_has_quant(f->k[0])) {
      f = f->k[1];
    } else {
      break;
    }
  }
  if (witness == r->witnesses.n) {
    int nnf = *i10_sm_slot(names, r->skolem_parent);
    ((TffProofRecord *)records->v[nnf - 1])->omit = 1;
    r->skolem_parent = negation->name;
  }
}

static int tff_proof_parent_span(const char *src, size_t len, size_t *open_pos, size_t *close_pos) {
  if (len < 16u || memcmp(src, ", inference(", 12u) != 0 ||
      src[len - 1u] != ')' || src[len - 2u] != ')' || src[len - 3u] != ']') {
    return 0;
  }
  int depth = 0;
  for (size_t i = len - 3u; i > 12u; i--) {
    if (src[i] == ']') {
      depth++;
    } else if (src[i] == '[') {
      depth--;
      if (depth == 0) {
        *open_pos = i;
        *close_pos = len - 3u;
        return 1;
      }
    }
  }
  return 0;
}

static void tff_proof_parse_parents(const char *src, size_t open_pos, size_t close_pos, I10Vec *out) {
  size_t i = open_pos + 1u;
  while (i < close_pos) {
    while (i < close_pos && (src[i] == ' ' || src[i] == '\t' || src[i] == ',')) {
      i++;
    }
    size_t start = i;
    while (i < close_pos && src[i] != ',') {
      i++;
    }
    size_t end = i;
    while (end > start && (src[end - 1u] == ' ' || src[end - 1u] == '\t')) {
      end--;
    }
    if (end > start) {
      i10_push(out, (void *)i10_fmt("%.*s", (int)(end - start), src + start));
    }
  }
}

static int tff_proof_cites_parent(const TffProofRecord *r, const char *parent) {
  size_t op = 0, cp = 0;
  if (!tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
    return 0;
  }
  I10Vec parents = {0};
  tff_proof_parse_parents(r->source, op, cp, &parents);
  for (int i = 0; i < parents.n; i++) {
    if (strcmp(parents.v[i], parent) == 0) {
      return 1;
    }
  }
  return 0;
}

// The records that cite each name: a list per name, threaded through next.
typedef struct {
  I10StrMap head;
  int      *rec;
  int      *next;
  int       n;
  int       cap;
} TffProofCites;

static void tff_proof_cite(TffProofCites *c, const char *parent, int rec) {
  if (c->n + 1 >= c->cap) {
    int cap = c->cap ? 2 * c->cap : 1024;
    int *nr = i10_alloc((size_t)cap * sizeof *nr), *nn = i10_alloc((size_t)cap * sizeof *nn);
    if (c->n) {
      memcpy(nr, c->rec, (size_t)(c->n + 1) * sizeof *nr);
      memcpy(nn, c->next, (size_t)(c->n + 1) * sizeof *nn);
    }
    c->rec = nr;
    c->next = nn;
    c->cap = cap;
  }
  int *slot = i10_sm_slot(&c->head, parent);
  c->rec[++c->n] = rec;
  c->next[c->n] = *slot;
  *slot = c->n;
}

static TffProofCites tff_proof_cites(const I10Vec *records) {
  TffProofCites c = {0};
  for (int i = 0; i < records->n; i++) {
    const TffProofRecord *r = records->v[i];
    size_t op = 0, cp = 0;
    if (r->omit || !tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
      continue;
    }
    I10Vec parents = {0};
    tff_proof_parse_parents(r->source, op, cp, &parents);
    for (int j = 0; j < parents.n; j++) {
      tff_proof_cite(&c, parents.v[j], i);
    }
  }
  return c;
}

static void tff_proof_mark_skolems_term(const I10Term *t, unsigned char *live) {
  if (t->fun != NULL) {
    const char *name = t->fun->name->base;
    size_t plen = strlen(g_fof_sk_prefix);
    if (strncmp(name, g_fof_sk_prefix, plen) == 0 && name[plen] >= '0' && name[plen] <= '9') {
      char *end = NULL;
      unsigned long id = strtoul(name + plen, &end, 10);
      if (end != name + plen && *end == '\0' && id < g_fol_skolem_next) {
        live[id] = 1u;
      }
    }
    for (int i = 0; i < t->nargs; i++) {
      tff_proof_mark_skolems_term(t->args[i], live);
    }
  }
}

static void tff_proof_mark_skolems_form(const I10Form *f, unsigned char *live) {
  if (f->kind == I10F_LIT) {
    tff_proof_mark_skolems_term(f->lit->a->l, live);
    if (f->lit->a->eq) {
      tff_proof_mark_skolems_term(f->lit->a->r, live);
    }
    return;
  }
  for (int i = 0; i < f->n; i++) {
    tff_proof_mark_skolems_form(f->k[i], live);
  }
}

static int tff_proof_skolem_rec_id(const TffProofRecord *r, int *rec_out, const char **nnf_out) {
  if (r->rec >= 0) {
    *rec_out = r->rec;
    *nnf_out = r->skolem_parent;
    return 1;
  }
  if (r->source_len < 30u || memcmp(r->source, ", inference(skolemisation,", 26u) != 0) {
    return 0;
  }
  if (r->name[0] != 'f') {
    return 0;
  }
  char *end = NULL;
  long id = strtol(r->name + 1, &end, 10);
  if (end == r->name + 1 || strcmp(end, "_sk") != 0 || id < 0 || id >= g_prov_nrec) {
    return 0;
  }
  size_t op = 0, cp = 0;
  if (!tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
    return 0;
  }
  I10Vec parents = {0};
  tff_proof_parse_parents(r->source, op, cp, &parents);
  if (parents.n != 1) {
    return 0;
  }
  *rec_out = (int)id;
  *nnf_out = parents.v[0];
  return 1;
}

static void tff_proof_prune_dead_skolem(TffProof *proof, I10Vec *records, I10StrMap *names) {
  unsigned char *live = g_fol_skolem_next > 0u ? i10_alloc((size_t)g_fol_skolem_next) : NULL;
  if (live != NULL) {
    for (int i = 0; i < records->n; i++) {
      const TffProofRecord *r = records->v[i];
      if (!r->omit && r->rec < 0) {
        tff_proof_mark_skolems_form(r->form, live);
      }
    }
  }
  TffProofCites cites = {0};
  for (int i = 0; i < records->n; i++) {
    TffProofRecord *r = records->v[i];
    int rec_id = -1;
    const char *nnf_name = NULL;
    if (r->omit || !tff_proof_skolem_rec_id(r, &rec_id, &nnf_name)) {
      continue;
    }
    const ProvRec *orig = &g_prov_rec[rec_id];
    if (orig->is_conj) {
      continue;
    }
    int used = 0;
    if (live != NULL) {
      for (u32 k = orig->sk0; k < orig->skn; k++) {
        if (live[k]) {
          used = 1;
          break;
        }
      }
    }
    if (used) {
      continue;
    }
    const char *src_name = i10_fmt("f%d", rec_id);
    int src_ix = *i10_sm_slot(names, src_name);
    int nnf_ix = nnf_name != NULL ? *i10_sm_slot(names, nnf_name) : 0;
    if (src_ix == 0 || nnf_ix == 0) {
      continue;
    }
    if (cites.cap == 0) {
      cites = tff_proof_cites(records);
    }
    int ok = 1;
    for (int c = i10_sm_get(&cites.head, nnf_name); c != 0; c = cites.next[c]) {
      const TffProofRecord *q = records->v[cites.rec[c]];
      if (!q->omit && q != r && tff_proof_cites_parent(q, nnf_name)) {
        ok = 0;
        break;
      }
    }
    for (int c = i10_sm_get(&cites.head, r->name); ok && c != 0; c = cites.next[c]) {
      const TffProofRecord *q = records->v[cites.rec[c]];
      if (q->omit || q == r) {
        continue;
      }
      if (tff_proof_cites_parent(q, r->name)) {
        size_t op = 0, cp = 0;
        if (q->source_len < 32u || memcmp(q->source, ", inference(cnf_transformation,", 31u) != 0 ||
            !tff_proof_parent_span(q->source, q->source_len, &op, &cp)) {
          ok = 0;
          break;
        }
        I10Vec parents = {0};
        tff_proof_parse_parents(q->source, op, cp, &parents);
        if (parents.n != 1 || strcmp(parents.v[0], r->name) != 0) {
          ok = 0;
          break;
        }
      }
    }
    if (!ok) {
      continue;
    }
    r->omit = 1;
    ((TffProofRecord *)records->v[nnf_ix - 1])->omit = 1;
    for (u32 k = orig->sk0; k < orig->skn; k++) {
      proof->skolem[k].seen = 0;
    }
    const char *new_src = i10_fmt(", inference(cnf_transformation, [status(thm)], [%s]))", src_name);
    size_t new_len = strlen(new_src);
    for (int c = i10_sm_get(&cites.head, r->name); c != 0; c = cites.next[c]) {
      TffProofRecord *q = records->v[cites.rec[c]];
      if (!q->omit && tff_proof_cites_parent(q, r->name)) {
        q->source = new_src;
        q->source_len = new_len;
        tff_proof_cite(&cites, src_name, cites.rec[c]);
      }
    }
  }
}

typedef struct {
  I10Atom *atom;
  int      neg;
} TffProofGuardDef;

static int tff_proof_eq_atom(const I10Atom *a, const I10Atom *b) {
  if (a->eq != b->eq || !i10_eq_term(a->l, b->l)) {
    return 0;
  }
  return !a->eq || i10_eq_term(a->r, b->r);
}

static int tff_proof_extract_lit(const I10Form *f, I10StrMap *gmap, const I10Vec *gdefs,
                                 I10Atom **atom, int *neg) {
  int flip = 0;
  while (f->kind == I10F_NOT) {
    flip = !flip;
    f = f->k[0];
  }
  if (f->kind != I10F_LIT) {
    return 0;
  }
  flip ^= f->lit->neg;
  I10Atom *a = f->lit->a;
  if (gmap != NULL && !a->eq && a->l->fun != NULL && a->l->fun->pred && a->l->nargs == 0) {
    int ix = *i10_sm_slot(gmap, a->l->fun->name->base);
    if (ix != 0) {
      const TffProofGuardDef *d = gdefs->v[ix - 1];
      *atom = d->atom;
      *neg = flip ^ d->neg;
      return 1;
    }
  }
  *atom = a;
  *neg = flip;
  return 1;
}

static I10Form *tff_proof_make_lit(I10Atom *a, int neg) {
  if (a->eq) {
    return i10_flit(i10_lit(neg, a));
  }
  I10Form *pos = i10_flit(i10_lit(0, a));
  if (!neg) {
    return pos;
  }
  I10Form *n = i10_fnew(I10F_NOT);
  n->n = 1;
  n->k = i10_alloc(sizeof(I10Form *));
  n->k[0] = pos;
  return n;
}

static I10Form *tff_proof_sub_guards(I10Form *f, I10StrMap *gmap, const I10Vec *gdefs) {
  if (f->kind == I10F_LIT) {
    I10Atom *a = f->lit->a;
    if (!a->eq && a->l->fun != NULL && a->l->fun->pred && a->l->nargs == 0) {
      int ix = *i10_sm_slot(gmap, a->l->fun->name->base);
      if (ix != 0) {
        const TffProofGuardDef *d = gdefs->v[ix - 1];
        return tff_proof_make_lit(d->atom, f->lit->neg ^ d->neg);
      }
    }
    return f;
  }
  if (f->kind == I10F_NOT) {
    I10Form *sub = tff_proof_sub_guards(f->k[0], gmap, gdefs);
    if (sub->kind == I10F_NOT) {
      return sub->k[0];
    }
    if (sub->kind == I10F_LIT && sub->lit->a->eq) {
      return i10_flit(i10_lit(!sub->lit->neg, sub->lit->a));
    }
    f->k[0] = sub;
    return f;
  }
  for (int i = 0; i < f->n; i++) {
    f->k[i] = tff_proof_sub_guards(f->k[i], gmap, gdefs);
  }
  return f;
}

static void tff_proof_inline_avatar(TffProof *proof, I10Vec *records) {
  I10StrMap gmap = {0};
  I10Vec gdefs = {0};
  I10StrSet omitted = {0};
  for (int i = 0; i < records->n; i++) {
    const TffProofRecord *r = records->v[i];
    if (r->omit || r->guard == NULL) {
      continue;
    }
    I10Atom *a = NULL;
    int neg = 0;
    if (!tff_proof_extract_lit(r->form->k[1], NULL, NULL, &a, &neg)) {
      return;
    }
    if (!a->eq && a->l->fun != NULL && a->l->fun->pred && a->l->nargs == 0 &&
        i10_ss_has(&proof->guards, a->l->fun->name->base)) {
      return;
    }
    TffProofGuardDef *d = i10_alloc(sizeof *d);
    d->atom = a;
    d->neg = neg;
    i10_push(&gdefs, d);
    *i10_sm_slot(&gmap, r->guard) = gdefs.n;
    i10_ss_add(&omitted, r->name);
  }
  if (gdefs.n == 0) {
    return;
  }
  for (int i = 0; i < records->n; i++) {
    const TffProofRecord *r = records->v[i];
    if (r->omit || r->guard != NULL) {
      continue;
    }
    if (r->source_len > 36u && memcmp(r->source, ", inference(avatar_component_clause,", 36u) == 0) {
      size_t op = 0, cp = 0;
      if (!tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
        return;
      }
      I10Vec parents = {0};
      tff_proof_parse_parents(r->source, op, cp, &parents);
      if (parents.n != 1 || !i10_ss_has(&omitted, parents.v[0])) {
        return;
      }
      if (r->form->kind != I10F_OR || r->form->n != 2) {
        return;
      }
      I10Atom *a0 = NULL, *a1 = NULL;
      int n0 = 0, n1 = 0;
      if (!tff_proof_extract_lit(r->form->k[0], &gmap, &gdefs, &a0, &n0) ||
          !tff_proof_extract_lit(r->form->k[1], &gmap, &gdefs, &a1, &n1) ||
          n0 == n1 || !tff_proof_eq_atom(a0, a1)) {
        return;
      }
      i10_ss_add(&omitted, r->name);
    }
  }
  for (int i = 0; i < records->n; i++) {
    const TffProofRecord *r = records->v[i];
    if (r->omit || i10_ss_has(&omitted, r->name)) {
      continue;
    }
    if (r->rec >= 0 && r->skolem_parent != NULL && i10_ss_has(&omitted, r->skolem_parent)) {
      return;
    }
    size_t op = 0, cp = 0;
    if (tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
      I10Vec parents = {0};
      tff_proof_parse_parents(r->source, op, cp, &parents);
      if (parents.n > 0) {
        int kept = 0;
        for (int p = 0; p < parents.n; p++) {
          if (!i10_ss_has(&omitted, parents.v[p])) {
            kept++;
          }
        }
        if (kept == 0) {
          return;
        }
      }
    }
  }
  for (int i = 0; i < records->n; i++) {
    TffProofRecord *r = records->v[i];
    if (r->omit) {
      continue;
    }
    if (i10_ss_has(&omitted, r->name)) {
      r->omit = 1;
      r->guard = NULL;
      continue;
    }
    r->form = tff_proof_sub_guards(r->form, &gmap, &gdefs);
    size_t op = 0, cp = 0;
    if (tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
      I10Vec parents = {0};
      tff_proof_parse_parents(r->source, op, cp, &parents);
      int dropped = 0;
      for (int p = 0; p < parents.n; p++) {
        if (i10_ss_has(&omitted, parents.v[p])) {
          dropped = 1;
          break;
        }
      }
      if (dropped) {
        size_t need = (op + 1u) + (r->source_len - cp) + 1u;
        int kept = 0;
        for (int p = 0; p < parents.n; p++) {
          if (!i10_ss_has(&omitted, parents.v[p])) {
            need += strlen(parents.v[p]) + (kept ? 2u : 0u);
            kept++;
          }
        }
        char *ns = i10_alloc(need);
        size_t pos = 0;
        memcpy(ns + pos, r->source, op + 1u);
        pos += op + 1u;
        int first = 1;
        for (int p = 0; p < parents.n; p++) {
          if (i10_ss_has(&omitted, parents.v[p])) {
            continue;
          }
          if (!first) {
            ns[pos++] = ',';
            ns[pos++] = ' ';
          }
          first = 0;
          size_t plen = strlen(parents.v[p]);
          memcpy(ns + pos, parents.v[p], plen);
          pos += plen;
        }
        memcpy(ns + pos, r->source + cp, r->source_len - cp);
        pos += r->source_len - cp;
        ns[pos] = '\0';
        r->source = ns;
        r->source_len = pos;
      }
    }
  }
}

static void tff_proof_text(TpBuf *out, const char *s) {
  tp_buf_put(out, s, strlen(s));
}

static int tff_proof_match_lit(const I10Form *a, const I10Form *b, int opposite) {
  I10Atom *x, *y;
  int nx, ny;
  return tff_proof_extract_lit(a, NULL, NULL, &x, &nx) &&
         tff_proof_extract_lit(b, NULL, NULL, &y, &ny) &&
         (nx != ny) == opposite && tff_proof_eq_atom(x, y);
}

static int tff_proof_clause_lits(I10Form *f, I10Form **lits, int *n, int depth) {
  if (*n >= (int)FOL_MAX_LITS || depth >= (int)FOL_MAX_LITS) {
    return 0;
  }
  if (f->kind == I10F_OR) {
    for (int i = 0; i < f->n; i++) {
      if (!tff_proof_clause_lits(f->k[i], lits, n, depth + 1)) {
        return 0;
      }
    }
    return f->n > 0;
  }
  I10Atom *atom;
  int neg;
  if (!tff_proof_extract_lit(f, NULL, NULL, &atom, &neg)) {
    return 0;
  }
  lits[(*n)++] = f;
  return 1;
}

// cnf_consider removes duplicates before storing the conclusion. Recover
// the ground resolvent only when that deletion explains the entire change.
static I10Form *tff_proof_before_factor(const TffProofRecord *r, const I10Vec *records,
                                        I10StrMap *names, int index) {
  static const char prefix[] = ", inference(resolution, [status(thm)], ";
  size_t op, cp;
  if (r->source_len < sizeof prefix || memcmp(r->source, prefix, sizeof prefix - 1) ||
      !tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
    return NULL;
  }
  I10Vec parents = {0};
  tff_proof_parse_parents(r->source, op, cp, &parents);
  if (parents.n != 2) {
    return NULL;
  }
  I10Form *sides[2][FOL_MAX_LITS], *result[FOL_MAX_LITS], *raw[FOL_MAX_LITS];
  int count[2] = {0}, width = 0;
  for (int p = 0; p < 2; p++) {
    int id = *i10_sm_slot(names, parents.v[p]);
    if (id <= 0 || id > index) {
      return NULL;
    }
    const TffProofRecord *parent = records->v[id - 1];
    if (parent->omit || parent->form->kind != I10F_OR ||
        !tff_proof_clause_lits(parent->form, sides[p], &count[p], 0)) {
      return NULL;
    }
  }
  int size = count[0] + count[1] - 2;
  if (size > (int)FOL_MAX_LITS || !tff_proof_clause_lits(r->form, result, &width, 0) ||
      width >= size) {
    return NULL;
  }
  for (int i = 0; i < count[0]; i++) {
    for (int j = 0; j < count[1]; j++) {
      if (!tff_proof_match_lit(sides[0][i], sides[1][j], 1)) {
        continue;
      }
      int n = 0, seen = 0;
      for (int p = 0; p < 2; p++) {
        for (int k = 0; k < count[p]; k++) {
          if (k == (p ? j : i)) {
            continue;
          }
          I10Form *lit = sides[p][k];
          raw[n++] = lit;
          int h = 0;
          while (h < seen && !tff_proof_match_lit(lit, result[h], 0)) {
            h++;
          }
          if (h == seen) {
            if (seen == width || !tff_proof_match_lit(lit, result[seen], 0)) {
              return NULL;
            }
            seen++;
          }
        }
      }
      return seen == width ? i10_flist(I10F_OR, raw, n) : NULL;
    }
  }
  return NULL;
}

// The type of a symbol of the proof, from its argument sorts args on.
static void tff_proof_type(TpBuf *out, TffProof *proof, u32 args, int arity, const char *res) {
  if (arity > 1) {
    tff_proof_text(out, "(");
  }
  for (int i = 0; i < arity; i++) {
    const char *arg = tff_proof_root(proof, args + (u32)i)->sort;
    if (arg == NULL || strcmp(arg, "$o") == 0) {
      tff_proof_fail();
    }
    if (i != 0) {
      tff_proof_text(out, "*");
    }
    te_put_type(out, arg);
  }
  if (arity != 0) {
    tff_proof_text(out, arity == 1 ? ">" : ")>");
  }
  te_put_type(out, res);
  tff_proof_text(out, ").\n");
}

// The sorts of the problem that the proof's types and binders name.
static void tff_proof_sorts(TpBuf *out, const I10StrSet *printed) {
#ifndef THVM_TPTP_EMBEDDED
  g_te_put_sorts = NULL;
  for (int i = 0; i < g_te_used.n; i++) {
    const char *sort = g_te_used.v[i];
    if (!i10_builtin_sort(sort) && i10_ss_has(printed, sort)) {
      tff_proof_text(out, i10_fmt("tff(proof_sort_%d,type,", i));
      te_put_type(out, sort);
      tff_proof_text(out, ":$tType).\n");
    }
  }
#else
  (void)out;
  (void)printed;
#endif
}

static void tff_proof_signature(TpBuf *out, TffProof *proof) {
#ifndef THVM_TPTP_EMBEDDED
  for (int i = 0; i < g_te_syms.n; i++) {
    const TeSym *sym = g_te_syms.v[i];
    if (!i10_ss_has(&proof->symbols, sym->name)) {
      continue;
    }
    tff_proof_text(out, i10_fmt("tff(proof_symbol_%d,type,", i));
    te_put_name(out, sym->name, 0);
    tff_proof_text(out, ":");
    if (sym->nargs == 1) {
      te_put_type(out, sym->args[0]);
      tff_proof_text(out, ">");
    } else if (sym->nargs > 1) {
      tff_proof_text(out, "(");
      for (int j = 0; j < sym->nargs; j++) {
        if (j != 0) {
          tff_proof_text(out, "*");
        }
        te_put_type(out, sym->args[j]);
      }
      tff_proof_text(out, ")>");
    }
    te_put_type(out, sym->res);
    tff_proof_text(out, ").\n");
  }
#endif
  for (u32 i = 0; i < g_fol_skolem_next; i++) {
    const TffProofSkolem *sk = &proof->skolem[i];
    if (!sk->seen) {
      continue;
    }
    if (!sk->bound || sk->binding == NULL) {
      tff_proof_fail();
    }
    const char *sort = tff_proof_root(proof, proof->sk_base + i)->sort;
    if (sort == NULL || strcmp(sort, "$o") == 0) {
      tff_proof_fail();
    }
    tff_proof_text(out, i10_fmt("tff(proof_witness_%u,type,%s%u:", i, g_fof_sk_prefix, i));
    tff_proof_type(out, proof, sk->args, sk->arity, sort);
  }
  for (int i = 0; i < proof->defs.n; i++) {
    const TffProofDef *d = proof->defs.v[i];
    const char *sort = d->pred ? "$o" : tff_proof_root(proof, d->res)->sort;
    if (sort == NULL || (!d->pred && strcmp(sort, "$o") == 0)) {
      tff_proof_fail();
    }
    tff_proof_text(out, i10_fmt("tff(proof_definition_%d,type,", i));
    te_put_name(out, d->name, 0);
    tff_proof_text(out, ":");
    tff_proof_type(out, proof, d->args, d->arity, sort);
  }
}

// A component may be visited before the input that introduced its
// witness. Move the introduction and its ancestors ahead of the guard,
// preserving the original indices for citations and auxiliary names.
static int *tff_proof_guard_order(const I10Vec *records, I10StrMap *names) {
  if (!g_fol_skolem_next) {
    return NULL;
  }
  unsigned char *used = NULL;
  unsigned char *early = NULL;
  for (int i = 0; i < records->n; i++) {
    const TffProofRecord *r = records->v[i];
    if (r->omit) {
      continue;
    }
    if (r->guard != NULL) {
      if (used == NULL) {
        used = i10_alloc(g_fol_skolem_next);
      }
      tff_proof_mark_skolems_form(r->form, used);
    } else if (used != NULL) {
      int id;
      const char *parent;
      if (tff_proof_skolem_rec_id(r, &id, &parent)) {
        const ProvRec *orig = &g_prov_rec[id];
        for (u32 k = orig->sk0; k < orig->skn; k++) {
          if (used[k]) {
            if (early == NULL) {
              early = i10_alloc((size_t)records->n);
            }
            early[i] = 1u;
            break;
          }
        }
      }
    }
  }
  if (early == NULL) {
    return NULL;
  }
  int count = 0;
  for (int i = records->n - 1; i >= 0; i--) {
    if (!early[i]) {
      continue;
    }
    count++;
    const TffProofRecord *r = records->v[i];
    I10Vec parents = {0};
    size_t op, cp;
    if (r->rec >= 0) {
      i10_push(&parents, (void *)r->skolem_parent);
    } else if (tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
      tff_proof_parse_parents(r->source, op, cp, &parents);
    }
    for (int j = 0; j < parents.n; j++) {
      int id = *i10_sm_slot(names, parents.v[j]);
      if (id > 0 && id <= i) {
        early[id - 1] = 1u;
      }
    }
  }
  int *order = i10_alloc((size_t)records->n * sizeof *order);
  int first = 0;
  for (int i = 0; i < records->n; i++) {
    order[early[i] ? first++ : count++] = i;
  }
  return order;
}

static TpBuf g_tff_proof_out;

// Removing a tag can turn a superposition premise into a truth
// constant. Keep that premise in the clausal certificate.
static int tff_proof_lost_pivot(TffProof *proof, const I10Vec *records, const I10StrMap *names) {
  const TffProofRecord *last = records->v[records->n - 1];
  static const char root[] = ", inference(equality_resolution,";
  static const char res[] = ", inference(resolution,";
  static const char sat[] = ", inference(avatar_sat_refutation,";
  int branch = last->source_len >= sizeof sat - 1 && !memcmp(last->source, sat, sizeof sat - 1);
  static const char rule[] = ", inference(superposition,";
  if (!branch && (proof->guards.n ||
      ((last->source_len < sizeof root - 1 || memcmp(last->source, root, sizeof root - 1)) &&
       (last->source_len < sizeof res - 1 || memcmp(last->source, res, sizeof res - 1))))) {
    return 0;
  }
  for (int i = 0; i < records->n; i++) {
    const TffProofRecord *r = records->v[i];
    size_t op, cp;
    if (r->source_len < sizeof rule - 1 || memcmp(r->source, rule, sizeof rule - 1) ||
        !tff_proof_parent_span(r->source, r->source_len, &op, &cp)) {
      continue;
    }
    // In a split proof either parent may supply a tag fixed point.
    // Require an explicit component guard on the derived equality.
    if (branch) {
      int equality = 0, guard = 0;
      for (int k = 0; r->form->kind == I10F_OR && k < r->form->n; k++) {
        I10Atom *a = NULL;
        int neg = 0;
        if (!tff_proof_extract_lit(r->form->k[k], NULL, NULL, &a, &neg)) {
          continue;
        }
        if (a->eq) {
          equality = 1;
        } else if (a->l->fun && a->l->fun->pred && !a->l->nargs &&
                   i10_ss_has(&proof->guards, a->l->fun->name->base)) {
          guard = 1;
        }
      }
      if (!equality || !guard) {
        continue;
      }
    }
    I10Vec parents = {0};
    tff_proof_parse_parents(r->source, op, cp, &parents);
    for (int j = 0; j < parents.n; j++) {
      int id = i10_sm_get(names, parents.v[j]);
      if (id > 0 && id <= i) {
        const TffProofRecord *parent = records->v[id - 1];
        I10Form *pivot = parent->form;
        // The typed predicate checker accepts a true second parent
        // when projection copies the entire first ground equation.
        if (j == 1 && parents.n == 2 && i10_is_true(pivot) && r->form->kind == I10F_LIT &&
            !r->form->lit->neg && r->form->lit->a->eq) {
          int first = i10_sm_get(names, parents.v[0]);
          if (first > 0 && first <= i) {
            I10Form *from = ((TffProofRecord *)records->v[first - 1])->form;
            if (from->kind == I10F_LIT && !from->lit->neg && from->lit->a->eq &&
                i10_eq_term(from->lit->a->l, r->form->lit->a->l) &&
                i10_eq_term(from->lit->a->r, r->form->lit->a->r)) {
              continue;
            }
          }
        }
        while (pivot->kind == I10F_ALL) {
          pivot = pivot->k[0];
        }
        if (i10_is_true(pivot) || i10_is_false(pivot)) {
          return 1;
        }
      }
    }
  }
  return 0;
}

static char *tff_proof_lift(const char *text) {
  if (cli_fe_late()) {
    return NULL;
  }
  if (setjmp(g_i10_jb) != 0) {
    if (g_cli_verbose || getenv("THVM_ATP_VERBOSE") != NULL) {
      fprintf(stderr, "FindProof: typed proof: %s\n", g_i10_msg);
    }
    free(g_tff_proof_out.s);
    g_tff_proof_out = (TpBuf){0};
    g_te_put_sorts  = NULL;
    return NULL;
  }
  I10StrMap names = {0};
  if (g_tp_nren != 0) {
    TpBuf plain = {0};
    tp_unrename_text(&plain, text, strlen(text));
    char *own = i10_alloc(plain.n + 1);
    memcpy(own, plain.s, plain.n + 1);
    free(plain.s);
    text = own;
  }
  I10Vec records = tff_proof_read(text, &names);
  if (records.n == 0) {
    return NULL;
  }
  TffProof proof = {.sk_base = (u32)g_i10_counter + 2u};
  if (g_fol_skolem_next > UINT32_MAX - proof.sk_base) {
    tff_proof_fail();
  }
  tff_proof_type_slots(&proof, proof.sk_base + g_fol_skolem_next);
  proof.skolem = i10_alloc((size_t)g_fol_skolem_next * sizeof *proof.skolem);
  for (int i = 0; i < g_te_tagfn.n; i++) {
    *i10_sm_slot(&proof.tags, g_te_tagfn.v[i]) = i + 1;
  }
  if (g_cli_tfa) {
    tff_proof_load_arith(&proof);
  }
  // Predicate congruence can precede the definition in the proof traversal.
  for (int i = 0; i < records.n; i++) {
    const TffProofRecord *r = records.v[i];
    const char *name = r->ins != NULL ? r->ins : r->def != NULL ? r->def : r->guard;
    if (name != NULL) {
      if (i10_ss_has(&proof.guards, name) || *i10_sm_slot(&proof.def, name) != 0 || i10_ss_has(&proof.ins, name) ||
          *i10_sm_slot(&proof.tags, name) != 0 || *i10_sm_slot(&proof.arith, name) != 0) {
        tff_proof_fail();
      }
      if (r->def != NULL) {
        tff_proof_define(&proof, tff_proof_def(r));
      } else {
        i10_ss_add(r->ins != NULL ? &proof.ins : &proof.guards, name);
      }
    }
  }
  for (int i = 0; i < records.n; i++) {
    TffProofRecord *r = records.v[i];
    proof.record = r;
    tff_proof_binds(&proof, r, &records, &names);
    r->form = tff_proof_form(&proof, r->form, 0);
  }
  for (int i = 0; i < records.n; i++) {
    TffProofRecord *r = records.v[i];
    tff_proof_binders(&proof, r->form);
    r->form = tff_proof_fold(r->form);
  }
  if (g_te_tagfn.n && !g_te_guards && !proof.ins.n &&
      tff_proof_lost_pivot(&proof, &records, &names)) {
    tff_proof_fail();
  }
  for (int i = 0; i < records.n; i++) {
    tff_proof_direct_skolem(&proof, records.v[i], &records, &names);
  }
  tff_proof_prune_dead_skolem(&proof, &records, &names);
  tff_proof_inline_avatar(&proof, &records);
  const char *body = strchr(text, '\n');
  const char *end = strstr(text, "% SZS output end");
  if (body == NULL || end == NULL || end < body) {
    tff_proof_fail();
  }
  TpBuf *out = &g_tff_proof_out;
  I10StrSet printed = {0};
  g_te_put_sorts = &printed;
  tff_proof_signature(out, &proof);
  for (int i = 0; i < records.n; i++) {
    const TffProofRecord *r = records.v[i];
    if (r->guard != NULL) {
      tff_proof_text(out, i10_fmt("tff(proof_guard_%d,type,", i));
      te_put_name(out, r->guard, 0);
      tff_proof_text(out, ":$o).\n");
    } else if (r->ins != NULL) {
      tff_proof_text(out, i10_fmt("tff(proof_ins_%d,type,", i));
      te_put_name(out, r->ins, 0);
      tff_proof_text(out, ":$int>$o).\n");
    }
  }
  TeWalk w = {.out = out, .typed_output = 1};
  const int *order = tff_proof_guard_order(&records, &names);
  for (int pos = 0; pos < records.n; pos++) {
    int i = order != NULL ? order[pos] : pos;
    const TffProofRecord *r = records.v[i];
    if (r->omit) {
      continue;
    }
    I10Form *raw = tff_proof_before_factor(r, &records, &names, i);
    const char *extra = NULL;
    if (raw != NULL) {
      extra = i10_fmt("proof_resolvent_%d", i);
      if (*i10_sm_slot(&names, extra) != 0) {
        tff_proof_fail();
      }
      tff_proof_text(out, i10_fmt("tff(%s, plain, ", extra));
      te_walk(&w, raw);
      tp_buf_put(out, r->source, r->source_len);
      tff_proof_text(out, ".\n");
    }
    tff_proof_text(out, "tff(");
    te_put_name(out, r->name, 1);
    tff_proof_text(out, i10_fmt(", %s, ", r->tag_axiom ? "plain" : r->role));
    te_walk(&w, r->form);
    if (extra != NULL) {
      tff_proof_text(out, i10_fmt(", inference(factoring, [status(thm)], [%s]))", extra));
    } else if (r->rec >= 0) {
      const ProvRec *orig = &g_prov_rec[r->rec];
      tff_proof_text(out, ", inference(skolemisation, [status(esa), new_symbols(skolem, [");
      for (u32 k = orig->sk0; k < orig->skn; k++) {
        tff_proof_text(out, i10_fmt("%s%s%u", k == orig->sk0 ? "" : ",", g_fof_sk_prefix, k));
      }
      tff_proof_text(out, "])");
      for (int k = 0; k < r->witnesses.n; k++) {
        const I10Name *v = r->witnesses.v[k];
        u32 id = orig->sk0 + (u32)k;
        tff_proof_text(out, i10_fmt(", bind(%s,", v->base));
        if (proof.skolem[id].binding != NULL) {
          te_put_term(&w, proof.skolem[id].binding);
        } else {
          tff_proof_text(out, i10_fmt("%s%u", g_fof_sk_prefix, id));
        }
        tff_proof_text(out, ")");
      }
      tff_proof_text(out, i10_fmt("], [%s]))", r->skolem_parent));
    } else if (r->tag_axiom) {
      const I10Form *f = r->form;
      while (f->kind == I10F_ALL || (g_te_guards && f->kind == I10F_EX)) {
        f = f->k[0];
      }
      if (!i10_is_true(f)) {
        tff_proof_fail();
      }
      tff_proof_text(out, ", introduced(tautology, []))");
    } else {
      tp_buf_put(out, r->source, r->source_len);
    }
    tff_proof_text(out, ".\n");
  }
  tff_proof_text(out, end);
  TpBuf lifted = {0};
  tp_buf_put(&lifted, text, (size_t)(body + 1 - text));
  tff_proof_sorts(&lifted, &printed);
  tp_buf_put(&lifted, out->s, out->n);
  g_te_put_sorts = NULL;
  free(out->s);
  *out = (TpBuf){0};
  return lifted.s;
}
