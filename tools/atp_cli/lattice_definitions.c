// Definitions can hide the entire lattice goal. Use the same definition
// test and simultaneous substitution as the clausal preprocessor, but
// retain one rewrite per occurrence for the ordinary equality checker.
enum { LD_DEFS = ALG_EQNS, LD_LEAVES = 8, LD_ARITY = 16, LD_SIZE = 512 };

typedef struct {
  Term lhs, rhs;
  int row;
} LdRule;

typedef struct {
  LdRule def[LD_DEFS];
  u32 ndef, nconst;
  u16 leaf[LD_LEAVES];
  u32 mask[LO_GROUND + ALG_OPS];
  u64 key[LO_GROUND + ALG_OPS];
} LdState;

static int ld_rules(LoState *s, LdState *d, FolClause **clauses, int n) {
  for (int i = 0; i < n; i++) {
    FolLit lit = clauses[i]->lits[0];
    u32 left = LD_SIZE;
    if (!fmb_fde_fits(lit.atom, 0u, &left)) {
      return 0;
    }
    if (lit.sign) {
      continue;
    }
    for (u32 j = 0u; j < 2u; j++) {
      Term a = term_ctr_at(lit.atom, j), b = term_ctr_at(lit.atom, 1u - j);
      u32 lab;
      if (!cnf_is_func_def_side(a, b, &lab) || lab == s->op[0] || lab == s->op[1]) {
        continue;
      }
      u32 k = 0u;
      while (k < d->ndef && term_ext(d->def[k].lhs) != lab) {
        k++;
      }
      if (k == d->ndef && k < LD_DEFS) {
        d->def[d->ndef++] = (LdRule){a, b, i + 1};
      }
      break;
    }
  }
  return 1;
}

// A changed child finishes this step. In particular two occurrences of
// the same application still get two separate justifications.
static Term ld_replace(const LdState *d, Term t, int *row) {
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  u32 n = term_ctr_n(t);
  if (!n || n > LD_ARITY) {
    return t;
  }
  Term args[LD_ARITY];
  for (u32 i = 0u; i < n; i++) {
    args[i] = term_ctr_at(t, i);
  }
  for (u32 i = 0u; i < n; i++) {
    args[i] = ld_replace(d, args[i], row);
    if (*row) {
      return args[i] ? term_new_ctr(term_ext(t), args, n) : 0;
    }
  }
  for (u32 k = 0u; k < d->ndef; k++) {
    LdRule r = d->def[k];
    if (term_ext(r.lhs) == term_ext(t) && term_ctr_n(r.lhs) == n) {
      u32 vars[LD_ARITY];
      for (u32 i = 0u; i < n; i++) {
        vars[i] = term_ext(term_ctr_at(r.lhs, i));
      }
      *row = r.row;
      return vpp_subst(r.rhs, vars, args, n);
    }
  }
  return t;
}

static int ld_unfold(LoState *s, const LdState *d, FolLit *lit, int row) {
  u64 cap = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  for (u32 j = 0u; j < ALG_OPS; j++) {
    // At most a path through the input and one copy of the definition
    // body are built. Each tree uses fewer than two cells per node.
    if (HEAP_NEXT + 4u * LD_SIZE > cap || lo_late(s)) {
      return 0;
    }
    int rule = 0;
    Term a = ld_replace(d, lit->atom, &rule);
    if (!rule) {
      return 1;
    }
    u32 left = LD_SIZE;
    if (!a || !fmb_fde_fits(a, 0u, &left) || s->steps == LO_STEPS ||
        !prov_emit_cnf(s->fp, row - 1) || !prov_emit_cnf(s->fp, rule - 1)) {
      return 0;
    }
    lit->atom = a;
    FolClause tmp = {lit, 1u};
    char *text = prov_clause_text(&tmp);
    if (!text) {
      return 0;
    }
    int prev = lo_source(s, row);
    fprintf(s->fp, "cnf(lo%u, plain, %s, inference(rw, [status(thm)], [", ++s->steps, text);
    embedded_free(text);
    lo_ref(s->fp, prev);
    fprintf(s->fp, ", c%d])).\n", rule - 1);
    s->expanded[row] = s->steps;
    if (ftell(s->fp) > (8 << 20)) {
      return 0;
    }
  }
  return 0;
}

static int ld_pattern(LoState *s, LdState *d, FmbEquation *e, Term t, u32 depth) {
  if (depth > ALG_OPS) {
    return -1;
  }
  if (term_tag(t) == TAG_FVR) {
    return fmb_alg_slot(e, t);
  }
  if (term_tag(t) != TAG_CTR) {
    return -1;
  }
  if (term_ctr_n(t) == 0u) {
    u16 id = lo_term(s, term_ext(t) + 2u, 0u, 0u);
    u32 k = 0u;
    while (k < d->nconst && d->leaf[k] != id) {
      k++;
    }
    if (id >= LO_GROUND || k >= LD_LEAVES) {
      return -1;
    }
    if (k == d->nconst) {
      d->leaf[d->nconst++] = id;
      d->mask[id] = 1u << k;
      d->key[id] = term_ext(t) + 2u;
    }
    return fmb_alg_node(e, (u8)(k + 2u), 0, 0);
  }
  u32 f = term_ext(t) != s->op[0];
  if (term_ctr_n(t) != 2u || term_ext(t) != s->op[f]) {
    return -1;
  }
  int a = ld_pattern(s, d, e, term_ctr_at(t, 0u), depth + 1u);
  int b = ld_pattern(s, d, e, term_ctr_at(t, 1u), depth + 1u);
  return fmb_alg_node(e, (u8)f, a, b);
}

static int ld_compile(LoState *s, LdState *d, FolClause **clauses, int count) {
  if (!ld_rules(s, d, clauses, count)) {
    return 0;
  }
  s->nextra = 0u;
  s->goal_row = 0;
  for (int i = 0; i < count; i++) {
    u32 k = 0u;
    while (k < d->ndef && d->def[k].row != i + 1) {
      k++;
    }
    if (k < d->ndef) {
      continue;
    }
    FolLit lit = clauses[i]->lits[0];
    if (d->ndef && !ld_unfold(s, d, &lit, i + 1)) {
      return 0;
    }
    FmbEquation e = {0};
    int a = ld_pattern(s, d, &e, term_ctr_at(lit.atom, 0u), 0u);
    int b = ld_pattern(s, d, &e, term_ctr_at(lit.atom, 1u), 0u);
    if (a < 0 || b < 0) {
      continue;
    }
    e.lhs = (u8)a;
    e.rhs = (u8)b;
    if (lit.sign) {
      if (e.vars) {
        return 0;
      }
      s->goal_row = i + 1;
      s->goal = e;
    } else {
      int pure = 1;
      for (u32 j = 0u; j < e.count; j++) {
        pure &= e.node[j].op < 2u;
      }
      if (pure && !s->expanded[i + 1] && lo_basis(s, &e, i + 1)) {
        continue;
      }
      s->row[s->nextra] = i + 1;
      s->extra[s->nextra++] = e;
    }
  }
  return s->goal_row && d->nconst && (s->nextra || d->ndef);
}

static LoPair ld_apply(LoState *s, LdState *d, const FmbEquation *e, const u16 *args) {
  u16 v[ALG_VARS + ALG_OPS];
  for (u32 j = 0u; j < e->vars; j++) {
    v[j] = args[j];
  }
  for (u32 j = 0u; j < e->count; j++) {
    FmbAlgNode t = e->node[j];
    if (t.op >= 2u) {
      v[ALG_VARS + j] = d->leaf[t.op - 2u];
      continue;
    }
    u16 a = v[t.a], b = v[t.b];
    u16 z = lo_term(s, t.op, a, b);
    v[ALG_VARS + j] = z;
    d->mask[z] = d->mask[a] | d->mask[b];
    u64 l = d->key[a], r = d->key[b];
    u64 small = l < r ? l : r, big = l < r ? r : l;
    d->key[z] = (small * 0x9e3779b185ebca87ull + big * 0x65b6854b456521a7ull) ^ t.op;
  }
  return (LoPair){v[e->lhs], v[e->rhs]};
}

// Bounded Whitman comparison for a candidate outside the current
// diagram. A failed comparison simply leaves a possible instance.
static int ld_le(const LoState *s, u16 x, u16 y, u32 *left) {
  if (x == y) {
    return 1;
  }
  if (!*left) {
    return 0;
  }
  (*left)--;
  LoTerm a = s->term[x], b = s->term[y];
  if (a.op == 1u) {
    return ld_le(s, a.a, y, left) && ld_le(s, a.b, y, left);
  }
  if (b.op == 0u) {
    return ld_le(s, x, b.a, left) && ld_le(s, x, b.b, left);
  }
  return (!a.op && (ld_le(s, a.a, y, left) || ld_le(s, a.b, y, left))) ||
         (b.op == 1u && (ld_le(s, x, b.a, left) || ld_le(s, x, b.b, left)));
}

static void ld_try(LoState *s, LdState *d, u32 j, const u16 *args) {
  u32 before = s->n;
  LoPair p = ld_apply(s, d, &s->extra[j], args);
  int keep = s->n <= LO_GROUND;
  u32 left = 512u;
  if (ld_le(s, p.x, p.y, &left) && ld_le(s, p.y, p.x, &left)) {
    keep = 0;
  }
  // Suppress symmetric alternatives at selection only. Retained
  // instances and their proof steps keep the exact argument order.
  for (u32 k = 0u; keep && k < s->nf; k++) {
    LoPair e = s->fact[k];
    if ((d->key[e.x] == d->key[p.x] && d->key[e.y] == d->key[p.y]) ||
        (d->key[e.y] == d->key[p.x] && d->key[e.x] == d->key[p.y])) {
      keep = 0;
    }
  }
  if (keep) {
    lo_fact(s, p.x, p.y, s->row[j]);
  } else {
    while (s->n > before) {
      s->map[s->slot[--s->n]] = 0u;
    }
  }
}

// Start with distinct constants. Then allow a single binary subterm
// of the ground diagram in tuples covering the goal constants.
static int ld_search(LoState *s, FolClause **clauses, int count) {
  LdState d = {0};
  lo_reset(s);
  u64 base = HEAP_NEXT;
  int ok = ld_compile(s, &d, clauses, count);
  HEAP_NEXT = base;
  if (!ok || s->stop || s->n > LO_GROUND) {
    return 0;
  }
  s->goal_pair = ld_apply(s, &d, &s->goal, NULL);
  u32 goal = d.mask[s->goal_pair.x] | d.mask[s->goal_pair.y];
  for (u32 j = 0u; j < s->nextra; j++) {
    if (s->n > LO_GROUND) {
      return 0;
    }
    if (!s->extra[j].vars) {
      LoPair p = ld_apply(s, &d, &s->extra[j], NULL);
      lo_fact(s, p.x, p.y, s->row[j]);
    }
  }
  if (lo_close(s)) {
    return 1;
  }
  if (s->n > LO_FRONT) {
    return 0;
  }
  u16 pool[LO_FRONT];
  u32 n = d.nconst;
  memcpy(pool, d.leaf, n * sizeof(u16));
  for (u16 i = 0u; i < s->n; i++) {
    LoTerm t = s->term[i];
    if (t.op < 2u && s->term[t.a].op >= 2u && s->term[t.b].op >= 2u) {
      pool[n++] = i;
    }
  }
  for (u32 pass = 0u; pass < 2u; pass++) {
    for (u32 j = 0u; j < s->nextra; j++) {
      u32 m = s->extra[j].vars;
      if (!m) {
        continue;
      }
      for (u32 z = 0u; z < (pass ? (n - d.nconst) * m : 1u); z++) {
        u32 slot = pass ? z % m : m;
        u32 slots = ((1u << m) - 1u) & ~(1u << slot);
        u8 v[ALG_VARS] = {0};
        if (pass) {
          v[slot] = (u8)(d.nconst + z / m);
        }
        do {
          if (s->nf >= LO_FACTS || s->tried >= LO_ASSIGNMENTS ||
              (!(s->tried++ & 255u) && lo_late(s))) {
            return lo_close(s);
          }
          u32 used = 0u;
          u64 seen = 0u;
          u16 args[ALG_VARS];
          for (u32 k = 0u; k < m; k++) {
            args[k] = pool[v[k]];
            seen |= 1ull << v[k];
            used |= d.mask[args[k]];
          }
          if ((!pass || used == goal) && (u32)__builtin_popcountll(seen) == m) {
            ld_try(s, &d, j, args);
          }
        } while (fmb_alg_next(v, slots, d.nconst));
      }
    }
    if (lo_close(s)) {
      return 1;
    }
  }
  return 0;
}
