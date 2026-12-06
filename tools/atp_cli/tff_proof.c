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

typedef struct {
  TeSym       sym;
  const char *tfa;
} TffProofArith;

typedef struct {
  TffProofType   *types;
  TffProofSkolem *skolem;
  TffProofRecord *record;
  u32             count;
  u32             cap;
  u32             sk_base;
  I10StrMap       tags;
  I10StrMap       arith;
  I10Vec          arith_syms;
  I10StrSet       symbols;
  I10StrSet       guards;
} TffProof;

static _Noreturn void tff_proof_fail(void) {
  i10_fail(I10_RC_INPUT, "cannot lift the clausal proof to TF0");
}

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

static u32 tff_proof_skolem(const char *name) {
  size_t n = strlen(g_fof_sk_prefix);
  if (strncmp(name, g_fof_sk_prefix, n) != 0 || !isdigit((unsigned char)name[n])) {
    tff_proof_fail();
  }
  char *end;
  unsigned long id = strtoul(name + n, &end, 10);
  if (*end != '\0' || id >= g_fol_skolem_next) {
    tff_proof_fail();
  }
  return (u32)id;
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

static I10Form *tff_proof_form(TffProof *proof, I10Form *form, int depth) {
  if (depth > 512 || cli_fe_late()) {
    tff_proof_fail();
  }
  if (form->kind == I10F_LIT) {
    I10Atom *a = form->lit->a;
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
          tff_proof_fail();
        }
      }
      i10_push(&rec->witnesses, v);
    }
  }
  for (int i = 0; i < parent->n; i++) {
    tff_proof_witnesses(rec, parent->k[i]);
  }
}

static void tff_proof_binders(TffProof *proof, I10Form *f) {
  if (f->kind == I10F_ALL || f->kind == I10F_EX) {
    for (int i = 0; i < f->vs.n; i++) {
      I10Name *v = f->vs.v[i];
      v->sort = tff_proof_root(proof, (u32)v->id + 1u)->sort;
      if (v->sort == NULL || strcmp(v->sort, "$o") == 0) {
        tff_proof_fail();
      }
    }
  }
  for (int i = 0; i < f->n; i++) {
    tff_proof_binders(proof, f->k[i]);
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

// A generated tag fixed point becomes reflexive when the tag is erased.
static int tff_proof_tag_axiom(const TffProofRecord *rec) {
  if (strcmp(rec->role, "axiom") != 0) {
    return 0;
  }
  I10Form *f = rec->form;
  while (f->kind == I10F_ALL) {
    f = f->k[0];
  }
  if (f->kind != I10F_LIT || f->lit->neg || !f->lit->a->eq) {
    return 0;
  }
  I10Term *left = f->lit->a->l;
  if (left->fun == NULL || left->nargs != 1 || !i10_eq_term(left->args[0], f->lit->a->r)) {
    return 0;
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

static int tff_proof_theory_axiom(const TffProofRecord *rec) {
  static const char source[] = ", introduced(theory_axiom, []))";
  return strcmp(rec->role, "axiom") == 0 &&
         rec->source_len == sizeof(source) - 1u &&
         memcmp(rec->source, source, sizeof(source) - 1u) == 0;
}

static const char *tff_proof_real_text(const TaNum *num) {
  if (num->d == 1) {
    return i10_fmt("\x03%lld.0", num->n);
  }
  long long d = num->d;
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
  int scale = twos > fives ? twos : fives;
  ta_i128 v = ta_abs(num->n);
  for (int i = twos; i < scale; i++) {
    v *= 2;
  }
  for (int i = fives; i < scale; i++) {
    v *= 5;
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
      a->sym.nargs = 0;
      a->sym.res = k_ta_sort[num->s];
      if (num->s == TA_INT) {
        a->tfa = i10_fmt("\x03%lld", num->n);
      } else if (num->s == TA_RAT) {
        a->tfa = i10_fmt("\x03%lld/%lld", num->n, num->d);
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
      if (!rec->tag_axiom && !tff_proof_theory_axiom(rec)) {
        rec->guard = tff_proof_guard(rec);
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
  while (f->kind == I10F_ALL) {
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
  }
  if (witness == r->witnesses.n) {
    int nnf = *i10_sm_slot(names, r->skolem_parent);
    ((TffProofRecord *)records->v[nnf - 1])->omit = 1;
    r->skolem_parent = negation->name;
  }
}

static void tff_proof_text(TpBuf *out, const char *s) {
  tp_buf_put(out, s, strlen(s));
}

static void tff_proof_signature(TpBuf *out, TffProof *proof) {
#ifndef THVM_TPTP_EMBEDDED
  for (int i = 0; i < g_te_used.n; i++) {
    const char *sort = g_te_used.v[i];
    if (sort[0] != '$') {
      tff_proof_text(out, i10_fmt("tff(proof_sort_%d,type,", i));
      te_put_type(out, sort);
      tff_proof_text(out, ":$tType).\n");
    }
  }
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
    if (sk->arity > 1) {
      tff_proof_text(out, "(");
    }
    for (int j = 0; j < sk->arity; j++) {
      const char *arg = tff_proof_root(proof, sk->args + (u32)j)->sort;
      if (arg == NULL || strcmp(arg, "$o") == 0) {
        tff_proof_fail();
      }
      if (j != 0) {
        tff_proof_text(out, "*");
      }
      te_put_type(out, arg);
    }
    if (sk->arity != 0) {
      tff_proof_text(out, sk->arity == 1 ? ">" : ")>");
    }
    te_put_type(out, sort);
    tff_proof_text(out, ").\n");
  }
}

static TpBuf g_tff_proof_out;

static char *tff_proof_lift(const char *text) {
  if (g_tp_nren != 0 || cli_fe_late()) {
    return NULL;
  }
  if (setjmp(g_i10_jb) != 0) {
    if (g_cli_verbose || getenv("THVM_ATP_VERBOSE") != NULL) {
      fprintf(stderr, "FindProof: typed proof: %s\n", g_i10_msg);
    }
    free(g_tff_proof_out.s);
    g_tff_proof_out = (TpBuf){0};
    return NULL;
  }
  I10StrMap names = {0};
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
  for (int i = 0; i < records.n; i++) {
    const TffProofRecord *r = records.v[i];
    if (r->guard != NULL) {
      if (i10_ss_has(&proof.guards, r->guard) || *i10_sm_slot(&proof.tags, r->guard) != 0 ||
          *i10_sm_slot(&proof.arith, r->guard) != 0) {
        tff_proof_fail();
      }
      i10_ss_add(&proof.guards, r->guard);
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
  for (int i = 0; i < records.n; i++) {
    tff_proof_direct_skolem(&proof, records.v[i], &records, &names);
  }
  const char *body = strchr(text, '\n');
  const char *end = strstr(text, "% SZS output end");
  if (body == NULL || end == NULL || end < body) {
    tff_proof_fail();
  }
  TpBuf *out = &g_tff_proof_out;
  tp_buf_put(out, text, (size_t)(body + 1 - text));
  tff_proof_signature(out, &proof);
  for (int i = 0; i < records.n; i++) {
    const TffProofRecord *r = records.v[i];
    if (r->guard != NULL) {
      tff_proof_text(out, i10_fmt("tff(proof_guard_%d,type,", i));
      te_put_name(out, r->guard, 0);
      tff_proof_text(out, ":$o).\n");
    }
  }
  TeWalk w = {.out = out, .typed_output = 1};
  for (int i = 0; i < records.n; i++) {
    const TffProofRecord *r = records.v[i];
    if (r->omit) {
      continue;
    }
    tff_proof_text(out, "tff(");
    te_put_name(out, r->name, 1);
    tff_proof_text(out, i10_fmt(", %s, ", r->tag_axiom ? "plain" : r->role));
    te_walk(&w, r->form);
    if (r->rec >= 0) {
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
      while (f->kind == I10F_ALL) {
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
  char *lifted = out->s;
  *out = (TpBuf){0};
  return lifted;
}
