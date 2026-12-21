// From V = t | R, with V absent from t and R, two different objects
// suffice to derive R. Resolve a positive predicate against the target
// first so that even a witness depending on V can disappear.
enum { ISO_VARS = 16, ISO_RULES = 512, ISO_BUCKETS = 257, ISO_GOALS = 5 };

typedef struct {
  Term eq, atom;
  int row;
  u32 var, next;
} IsoRule;

typedef struct {
  int source;
  Term a, b;
  const char *name;
} IsoPair;

typedef struct {
  FolClause **clauses;
  double end;
  IsoPair diff;
  u32 nrules, head[ISO_BUCKETS], work;
  IsoRule rules[ISO_RULES];
} IsoSearch;

typedef struct {
  const IsoRule *rule;
  RewriteSubst sub;
  u32 target;
} IsoStep;

static int iso_late(const IsoSearch *s) {
  return cli_wall_now() >= s->end || embedded_abort_requested();
}

static int iso_vars(Term t, u64 *m) {
  u32 left = 64u;
  u8 over = 0u;
  if (!fmb_fde_fits(t, 0u, &left)) {
    return 0;
  }
  fol_term_varmask(t, m, &over);
  return !over && (*m >> ISO_VARS) == 0u;
}

static const char *iso_object(Term t) {
  if (term_tag(t) != TAG_CTR || term_ctr_n(t)) {
    return NULL;
  }
  int ix = pc_ix_of(term_ext(t));
  if (ix < 0) {
    return NULL;
  }
  const char *name = pc_sym[ix];
  int slot = tp_ren_slot(name, strlen(name));
  if (slot < 0 || !g_tp_ren[slot].from) {
    return NULL;
  }
  const char *q = pc_object_end(g_tp_ren[slot].to);
  return q && !q[1] ? g_tp_ren[slot].to : NULL;
}

// Look only at terms in clauses. A token in a name, comment, source
// annotation or omitted include cannot supply an extra object.
static void iso_objects(IsoPair *p, Term t, u32 depth, u32 *left) {
  if (!*left || depth > 64u || term_tag(t) != TAG_CTR) {
    return;
  }
  (*left)--;
  const char *obj = iso_object(t);
  if (obj) {
    if (!p->a) {
      p->a = t;
      p->name = obj;
    } else if (term_ext(p->a) != term_ext(t) && strcmp(p->name, obj)) {
      p->b = t;
    }
  }
  for (u32 j = 0u; !p->b && *left && j < term_ctr_n(t); j++) {
    iso_objects(p, term_ctr_at(t, j), depth + 1u, left);
  }
}

static int iso_pair(IsoSearch *s, int n) {
  u32 left = 250000u;
  for (int i = 0; i < n; i++) {
    if (!(i & 255) && iso_late(s)) {
      break;
    }
    const FolClause *c = s->clauses[i];
    if (!c) {
      continue;
    }
    if (c->n_lits == 1u && c->lits[0].sign && fol_atom_is_eq(c->lits[0].atom)) {
      Term eq = c->lits[0].atom;
      u64 vars = 0u;
      if (iso_vars(eq, &vars) && !vars) {
        s->diff = (IsoPair){.source = -i - 1, .a = term_ctr_at(eq, 0u), .b = term_ctr_at(eq, 1u)};
        return 1;
      }
    }
    if (g_tp_nren) {
      for (u32 j = 0u; left && j < c->n_lits; j++) {
        Term a = c->lits[j].atom;
        if (term_tag(a) != TAG_CTR) {
          continue;
        }
        for (u32 k = 0u; left && k < term_ctr_n(a); k++) {
          iso_objects(&s->diff, term_ctr_at(a, k), 0u, &left);
          if (s->diff.b) {
            return 1;
          }
        }
      }
    }
  }
  return 0;
}

static int iso_variable(Term eq) {
  Term v = term_ctr_at(eq, 0u), t = term_ctr_at(eq, 1u);
  if (term_tag(t) == TAG_FVR) {
    Term temp = v;
    v = t;
    t = temp;
  }
  u64 vm = 0u;
  if (term_tag(v) != TAG_FVR || term_ext(v) >= ISO_VARS || term_tag(t) != TAG_CTR ||
      !iso_vars(t, &vm) || (vm & (1ull << term_ext(v)))) {
    return -1;
  }
  return (int)term_ext(v);
}

static void iso_rule(IsoSearch *s, int row, Term eq, Term atom) {
  if (s->nrules == ISO_RULES || !fol_atom_is_eq(eq) || fol_atom_is_eq(atom) ||
      term_tag(atom) != TAG_CTR || term_ctr_n(atom) > REWRITE_MAX_ARITY) {
    return;
  }
  int v = iso_variable(eq);
  u64 vm = 0u;
  if (v < 0 || !iso_vars(atom, &vm)) {
    return;
  }
  u32 h = term_ext(atom) % ISO_BUCKETS;
  s->rules[s->nrules] = (IsoRule){eq, atom, row, (u32)v, s->head[h]};
  s->head[h] = ++s->nrules;
}

// Every target variable is rigid except a variable occurring only once
// in the remaining clause. It can take the entire opposing argument.
static int iso_drop(IsoSearch *s, FolClause c, u32 j, IsoStep *step) {
  Term b = c.lits[j].atom;
  u32 arity = term_ctr_n(b);
  u32 head = s->head[term_ext(b) % ISO_BUCKETS];
  if (!head || arity > REWRITE_MAX_ARITY) {
    return 0;
  }
  u64 used = 0u;
  u32 free_arg = 0u;
  for (u32 i = 0; i < c.n_lits; i++) {
    if (j != i && !iso_vars(c.lits[i].atom, &used)) {
      return 0;
    }
  }
  for (u32 k = 0; k < arity; k++) {
    Term t = term_ctr_at(b, k);
    if (term_tag(t) != TAG_FVR) {
      continue;
    }
    u64 other = used;
    for (u32 q = 0; q < arity; q++) {
      if (q != k && !iso_vars(term_ctr_at(b, q), &other)) {
        return 0;
      }
    }
    if (!(other & (1ull << term_ext(t)))) {
      free_arg |= 1u << k;
    }
  }
  for (u32 id = head; id; id = s->rules[id - 1u].next) {
    const IsoRule *r = s->rules + id - 1u;
    if ((++s->work & 255u) == 0u && iso_late(s)) {
      return 0;
    }
    if (term_ext(r->atom) != term_ext(b) || term_ctr_n(r->atom) != arity) {
      continue;
    }
    RewriteSubst sub = {{0}};
    u32 k = 0u;
    for (; k < arity; k++) {
      if (!(free_arg & (1u << k)) &&
          !thvm_match(term_ctr_at(r->atom, k), term_ctr_at(b, k), &sub)) {
        break;
      }
    }
    if (k == arity && !sub.bindings[r->var]) {
      *step = (IsoStep){r, sub, j};
      return 1;
    }
  }
  return 0;
}

static void iso_remove(FolClause *c, u32 j) {
  c->n_lits--;
  memmove(c->lits + j, c->lits + j + 1u, (c->n_lits - j) * sizeof(FolLit));
}

static int iso_derive(IsoSearch *s, int row, IsoStep *steps, FILE *fp) {
  IsoPair p = s->diff;
  u32 serial = 0u;
  if (p.source) {
    int i = -p.source - 1;
    if (!unit_original(s->clauses[i], i)) {
      return 0;
    }
  } else {
    fprintf(fp, "fof(dt%u,axiom,(%s != %s),introduced(theory,[distinctness_axiom],[])).\n",
            ++serial, pc_sym[pc_ix_of(term_ext(p.a))], pc_sym[pc_ix_of(term_ext(p.b))]);
    p.source = (int)serial;
  }
  if (!steps) {
    Term eq = s->clauses[row]->lits[0].atom;
    int pos = -row - 1;
    if (iso_variable(eq) >= 0) {
      Term pair = term_new_ctr(FOL_LAB_EQ, (Term[]){p.a, p.b}, 2u);
      FolLit lit = {.atom = pair};
      pos = unit_clause(fp, &serial, &(FolClause){&lit, 1u}, "superposition", pos, pos);
    }
    return unit_clause(fp, &serial, &(FolClause){0}, "resolution", pos, p.source) != 0;
  }
  FolLit tmp[ISO_GOALS];
  FolClause c = {tmp, s->clauses[row]->n_lits};
  memcpy(tmp, s->clauses[row]->lits, c.n_lits * sizeof *tmp);
  int parent = -row - 1;
  for (u32 k = 0; c.n_lits; k++) {
    IsoStep *step = steps + k;
    const IsoRule *r = step->rule;
    u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
    if (HEAP_NEXT + 4096u >= limit || iso_late(s) || !unit_original(s->clauses[r->row], r->row)) {
      return 0;
    }
    for (u32 v = 0; v < ISO_VARS; v++) {
      if (!step->sub.bindings[v]) {
        step->sub.bindings[v] = v == r->var ? term_new_fvr(ISO_VARS) : p.a;
      }
    }
    u32 j = step->target;
    tmp[j] = (FolLit){.atom = thvm_subst_apply(r->eq, &step->sub)};
    int eq = unit_clause(fp, &serial, &c, "resolution", parent, -r->row - 1);
    if (!eq) {
      return 0;
    }
    // Superpose at t in a renamed copy. Its two independent variables
    // become the two witnesses, and the duplicate residues factor.
    tmp[j].atom = term_new_ctr(FOL_LAB_EQ, (Term[]){p.a, p.b}, 2u);
    int pair = unit_clause(fp, &serial, &c, "superposition", eq, eq);
    iso_remove(&c, j);
    parent = unit_clause(fp, &serial, &c, "resolution", pair, p.source);
    if (!parent) {
      return 0;
    }
  }
  return 1;
}

static int iso_proof(IsoSearch *s, int row, IsoStep *steps) {
  if (iso_late(s) || !unit_original(s->clauses[row], row)) {
    return 0;
  }
  char *out = NULL;
  size_t len = 0;
  FILE *fp = open_memstream(&out, &len);
  if (!fp) {
    return 0;
  }
  prov_reset_emitted();
  fprintf(fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
  int ok = iso_derive(s, row, steps, fp);
  fprintf(fp, "%% SZS output end Proof for %s\n", g_cli_probpath);
  ok = ok && !ferror(fp);
  if (fclose(fp) || !out || !len || iso_late(s)) {
    ok = 0;
  }
  prov_reset_emitted();
  if (!ok) {
    embedded_free_stream_buffer(out);
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(out);
  return g_cli_prepass_proof != NULL;
}

static int iso_target(IsoSearch *s, int row) {
  FolClause *target = s->clauses[row];
  if (!target || !target->n_lits || target->n_lits > ISO_GOALS) {
    return 0;
  }
  FolLit tmp[ISO_GOALS];
  FolClause c = {tmp, target->n_lits};
  u64 vars = 0u;
  for (u32 j = 0; j < c.n_lits; j++) {
    FolLit a = target->lits[j];
    if (!a.sign || term_tag(a.atom) != TAG_CTR || fol_atom_is_eq(a.atom) ||
        !s->head[term_ext(a.atom) % ISO_BUCKETS] || !iso_vars(a.atom, &vars)) {
      return 0;
    }
    tmp[j] = a;
  }
  IsoStep steps[ISO_GOALS];
  for (u32 k = 0; c.n_lits; k++) {
    u32 j = 0u;
    for (; j < c.n_lits && !iso_drop(s, c, j, &steps[k]); j++) {}
    if (j == c.n_lits) {
      return 0;
    }
    iso_remove(&c, j);
  }
  return iso_proof(s, row, steps);
}

static int isolated(FolClause **clauses, int n, double end) {
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  if (n < 1 || !g_prov_on || !g_prov_cnf || g_prov_ncnf != n || HEAP_NEXT + 4096u >= limit) {
    return -1;
  }
  IsoSearch s = {.clauses = clauses, .end = end};
  int unit = -1;
  for (int i = 0; i < n && s.nrules < ISO_RULES; i++) {
    if (!(i & 255) && iso_late(&s)) {
      return -1;
    }
    const FolClause *c = clauses[i];
    if (c && c->n_lits == 2u && !c->lits[0].sign && !c->lits[1].sign) {
      iso_rule(&s, i, c->lits[0].atom, c->lits[1].atom);
      iso_rule(&s, i, c->lits[1].atom, c->lits[0].atom);
    } else if (g_tp_nren && c && c->n_lits == 1u && !c->lits[0].sign &&
               fol_atom_is_eq(c->lits[0].atom)) {
      Term eq = c->lits[0].atom;
      Term a = term_ctr_at(eq, 0u), b = term_ctr_at(eq, 1u);
      if (iso_variable(eq) >= 0 ||
          (term_tag(a) == TAG_FVR && term_tag(b) == TAG_FVR && term_ext(a) != term_ext(b))) {
        unit = i;
      } else {
        const char *x = iso_object(a), *y = iso_object(b);
        if (x && y && strcmp(x, y)) {
          s.diff = (IsoPair){.a = a, .b = b};
          return iso_proof(&s, i, NULL);
        }
      }
    }
  }
  if ((!s.nrules && unit < 0) || !iso_pair(&s, n)) {
    return -1;
  }
  if (unit >= 0) {
    return iso_proof(&s, unit, NULL);
  }
  for (int i = 0; i < n; i++) {
    if (!(i & 63) && iso_late(&s)) {
      break;
    }
    if (iso_target(&s, i)) {
      return 1;
    }
  }
  return 0;
}
