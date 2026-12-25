// A lane that follows Vampire clausifies the input formulas itself
// (FOF_CNF_VAMPIRE, FOF_CNF_VAMPIRE_NEW), as Vampire does once per strategy
// (Shell/Preprocess.cpp): goal guessing and SInE levels on every formula,
// SInE's choice among them, unused predicate definitions and pure predicates
// removed from the chosen ones, and only then clauses.  The phase's clauses
// stay as they are; the lane's own live until it ends.  g_oe_form then maps
// the lane's clauses to the formulas, and the proof records cite its steps.

// --- unused predicate definition removal on formulas -----------------------
// Shell/PredicateDefinition.cpp on the chosen formulas f[0..n), in Vampire's
// order: a definition keeps the half its other occurrences can use, or goes
// when there are none, and a predicate of one polarity becomes a constant.
// Both free further predicates.  The last definition of a predicate counts.

typedef struct {
  u32 occ[3];           // positive, negative, under an equivalence
  int def;              // the unit that defines it, or -1
  u8  cut, pure;        // was queued as a definition to cut, as a pure predicate
} FofUpPred;

typedef struct {
  FofUpPred *pred;
  u32       *cut, *pure, *from, *unit;   // from/unit: the units each predicate occurs in
  u32        n_cut, n_pure;
} FofUp;

static void fof_up_check(FofUp *u, u32 q) {
  FofUpPred *p = &u->pred[q];
  u8 one_sided = p->occ[0] == 0u || p->occ[1] == 0u;
  if (!p->cut && p->def >= 0 && p->occ[2] == 1u && one_sided) {
    p->cut = 1u;
    u->cut[u->n_cut++] = q;
  } else if (!p->pure && p->occ[2] == 0u && one_sided && p->occ[0] != p->occ[1]) {
    p->pure = 1u;
    u->pure[u->n_pure++] = q;
  }
}

// The predicate atoms of f in reading order: add 1 to their counts, or take 1
// off and queue what that frees.  With add 0, unit is noted for each instead.
static void fof_up_count(FofUp *u, Term f, int add, u32 unit, u32 *seen) {
  u32 nt = 0u;
  FOL_RESERVE(g_pd_task, g_pd_task_cap, nt);
  g_pd_task[nt++] = (FofPdTask){f, 1};
  while (nt > 0u) {
    FofPdTask k = g_pd_task[--nt];
    if (term_tag(k.t) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(k.t);
    if (!fol_is_connective(lab)) {
      int q = fof_updr_protected(lab) ? -1 : pc_ix_of(lab);
      if (q < 0) {
        continue;
      }
      if (add == 0) {
        if (seen[q] != unit + 1u) {
          seen[q] = unit + 1u;
          if (u->unit != NULL) {
            u->unit[u->from[q]] = unit;
          }
          u->from[q]++;
        }
        continue;
      }
      u->pred[q].occ[k.pol > 0 ? 0 : k.pol < 0 ? 1 : 2] += (u32)add;
      if (add < 0) {
        fof_up_check(u, (u32)q);
      }
      continue;
    }
    u32 n = term_ctr_n(k.t);
    FOL_RESERVE(g_pd_task, g_pd_task_cap, nt + n);
    for (u32 i = n; i-- > (u32)(lab == FOL_LAB_ALL || lab == FOL_LAB_EX);) {
      i32 pol = lab == FOL_LAB_IFF ? 0
                : lab == FOL_LAB_NOT || (lab == FOL_LAB_IMP && i == 0u) ? -k.pol : k.pol;
      g_pd_task[nt++] = (FofPdTask){term_ctr_at(k.t, i), pol};
    }
  }
}

// Cut the definition of q in *f to the half q's other occurrences can use.
// 0 when *f no longer has that shape (makeImplFromDef).
static int fof_up_half(const FofUp *u, u32 q, Term *f) {
  Term g = *f;
  while (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_ALL) {
    g = term_ctr_at(g, 1u);
  }
  if (term_tag(g) != TAG_CTR || term_ext(g) != FOL_LAB_IFF) {
    return 0;
  }
  for (u32 side = 0u; side < 2u; side++) {
    Term head = term_ctr_at(g, side);
    u8   neg = term_tag(head) == TAG_CTR && term_ext(head) == FOL_LAB_NOT;
    if (neg) {
      head = term_ctr_at(head, 0u);
    }
    if (term_tag(head) == TAG_CTR && term_ext(head) == pc_lab_of((int)q)) {
      u8   forward = u->pred[q].occ[1] == 0u;
      Term other;
      fof_pd_halves(*f, side, (u8)(forward != neg), f, &other);
      return 1;
    }
  }
  return 0;
}

static u8 fof_up_drops(const void *ctx, u32 lab) {
  return lab == *(const u32 *)ctx;
}

// f[i] becomes what is left of formula i, 0 when nothing is, and cut[i] gets
// 1 for a definition cut to a half, 2 for a pure predicate.  0 when the
// memory runs out.
static int fof_up_run(Term *f, u8 *cut, u32 n) {
  u32  ns = (u32)pc_nsyms;
  FofUp u = {.pred = (FofUpPred *)calloc((size_t)ns + 1u, sizeof(FofUpPred)),
             .cut = (u32 *)malloc(sizeof(u32) * ((size_t)ns + 1u)),
             .pure = (u32 *)malloc(sizeof(u32) * ((size_t)ns + 1u)),
             .from = (u32 *)calloc((size_t)ns + 2u, sizeof(u32))};
  u32 *seen = (u32 *)calloc((size_t)ns + 1u, sizeof(u32));
  int  ok = u.pred != NULL && u.cut != NULL && u.pure != NULL && u.from != NULL && seen != NULL;
  if (!ok) {
    goto done;
  }
  for (u32 q = 0u; q < ns; q++) {
    u.pred[q].def = -1;
  }
  for (u32 i = 0u; i < n; i++) {
    fof_up_count(&u, f[i], 0, i, seen);
  }
  u32 total = 0u;
  for (u32 q = 0u; q <= ns; q++) {
    u32 c = u.from[q];
    u.from[q] = total;
    total += c;
  }
  u.unit = (u32 *)malloc(sizeof(u32) * ((size_t)total + 1u));
  if (u.unit == NULL) {
    ok = 0;
    goto done;
  }
  memset(seen, 0, sizeof(u32) * (size_t)ns);
  for (u32 i = 0u; i < n; i++) {
    fof_up_count(&u, f[i], 0, i, seen);
  }
  for (u32 q = ns; q > 0u; q--) {
    u.from[q] = u.from[q - 1u];
  }
  u.from[0] = 0u;
  memset(seen, 0, sizeof(u32) * (size_t)ns);
  u32 mark = 0u;
  for (u32 i = 0u; i < n; i++) {
    fof_up_count(&u, f[i], 1, i, NULL);
    int q = fof_ud_head(f[i], seen, &mark, NULL, NULL);
    if (q >= 0) {
      u.pred[q].def = (int)i;
    }
  }
  for (u32 q = 0u; q < ns; q++) {
    fof_up_check(&u, q);
  }
  while (u.n_cut > 0u || u.n_pure > 0u) {
    while (u.n_cut > 0u) {
      u32  q = u.cut[--u.n_cut];
      u32  i = (u32)u.pred[q].def;
      Term old = f[i], half = old;
      u.pred[q].def = -1;
      if (old == 0) {
        continue;
      }
      if (u.pred[q].occ[0] == 0u && u.pred[q].occ[1] == 0u) {
        half = 0;
      } else if (!fof_up_half(&u, q, &half)) {
        continue;
      } else {
        fof_up_count(&u, half, 1, i, NULL);
      }
      f[i] = half;
      cut[i] |= 1u;
      fof_up_count(&u, old, -1, i, NULL);
    }
    while (u.n_pure > 0u) {
      u32 q = u.pure[--u.n_pure], lab = pc_lab_of((int)q);
      for (u32 k = u.from[q]; k < u.from[q + 1u]; k++) {
        u32  i = u.unit[k];
        Term old = f[i];
        Term left = old != 0 ? fol_weaken_preds(old, fof_up_drops, &lab, PC_LAB_TRUE, PC_LAB_FALSE) : 0;
        if (left == old || left == 0) {
          continue;
        }
        u8 gone = term_tag(left) == TAG_CTR && term_ext(left) == PC_LAB_TRUE;
        if (!gone) {
          fof_up_count(&u, left, 1, i, NULL);
        }
        f[i] = gone ? 0 : left;
        cut[i] |= 2u;
        fof_up_count(&u, old, -1, i, NULL);
      }
    }
  }
done:
  free(u.pred);
  free(u.cut);
  free(u.pure);
  free(u.from);
  free(u.unit);
  free(seen);
  return ok;
}

// --- the terms in Vampire's order --------------------------------------------
// Its sharing numbers a term when the term is first built: by the parser,
// formula by formula; by rectification, which renames the variables; by
// Skolemization, which builds a Skolem term at its quantifier and then the
// literals under it. An equation is rebuilt side by side in the order it had.

typedef struct { Term t; u32 var; CnfTermVal old; u8 back, neg; } FofTermTask;

static FofTermTask *g_ft_task = NULL;
static u32          g_ft_task_cap = 0u;

typedef struct {
  Vpp         num;        // the numbers
  CnfTermVal *var;        // what each variable in scope stands for
  u32         n_var;
  Term       *sk;         // the Skolem terms of the formula at hand, in order
  u32        *sk_var;     // the variable each stands for
  u32         n_sk, sk_cap;
  // Under NewCNF, the hashes of the literals of the formula's clauses so far,
  // and the first Skolem term of the part at hand.
  u64        *nc_lit;
  u32         nc_nlit, nc_lit_cap, nc_n, nc_sk;
  u8          nc_on, nc_lost;
  u8          lost;
} FofTerms;

static FofTerms *g_fof_terms = NULL;

static void fof_terms_free(FofTerms *T) {
  vpp_free(&T->num);
  free(T->var);
  free(T->sk);
  free(T->sk_var);
  free(T->nc_lit);
  memset(T, 0, sizeof *T);
}

static u8 fof_terms_fit(FofTerms *T, u32 id) {
  if (id < T->n_var) {
    return 1u;
  }
  u32 cap = 2u * id + 64u;
  CnfTermVal *var = (CnfTermVal *)realloc(T->var, sizeof(CnfTermVal) * cap);
  if (var == NULL) {
    T->lost = 1u;
    return 0u;
  }
  memset(var + T->n_var, 0, sizeof(CnfTermVal) * (cap - T->n_var));
  T->var   = var;
  T->n_var = cap;
  return 1u;
}

static void fof_terms_note_sk(u32 var, Term sk) {
  FofTerms *T = g_fof_terms;
  if (T->n_sk == T->sk_cap) {
    u32   cap = T->sk_cap ? 2u * T->sk_cap : 64u;
    Term *a = (Term *)realloc(T->sk, sizeof(Term) * cap);
    T->sk = a != NULL ? a : T->sk;
    u32  *v = (u32 *)realloc(T->sk_var, sizeof(u32) * cap);
    T->sk_var = v != NULL ? v : T->sk_var;
    if (a == NULL || v == NULL) {
      T->lost = 1u;
      return;
    }
    T->sk_cap = cap;
  }
  T->sk[T->n_sk] = sk;
  T->sk_var[T->n_sk++] = var;
}

static CnfTermVal fof_terms_variable(u32 id) {
  return (CnfTermVal){cnf_term_mix(0x1234567ull, id), cnf_term_mix(0x7654321ull, (u64)id * 31u), 0u, 1u};
}

static void fof_terms_atom(FofTerms *T, Term a, u8 neg) {
  if (term_tag(a) != TAG_CTR) {
    return;
  }
  u32 n = term_ctr_n(a);
  if (n == 2u && fol_atom_is_eq(a)) {
    Term side[2];
    vpp_eq_sides(&T->num, a, &side[0], &side[1]);
    vpp_tid_under(&T->num, side[0], T->var, T->n_var);
    vpp_tid_under(&T->num, side[1], T->var, T->n_var);
  }
  vpp_number_literal(&T->num, a, neg, T->var, T->n_var);
}

enum { FOF_TERMS_READ, FOF_TERMS_THEORY, FOF_TERMS_RECTIFY, FOF_TERMS_ENNF, FOF_TERMS_NNF, FOF_TERMS_SKOLEM };

// The atoms of f in reading order. Rectification gives every binder the next
// number; Skolemization gives an existential one its Skolem term. A literal
// is negative under a negation, or in ENNF by its polarity, which stops at an
// equivalence.
static void fof_terms_walk(FofTerms *T, Term f, u8 pass) {
  u32 nt = 0u, binders = 0u, taken = 0u;
  FOL_RESERVE(g_ft_task, g_ft_task_cap, nt);
  g_ft_task[nt++] = (FofTermTask){.t = f};
  while (nt > 0u && !T->lost) {
    fol_poll();
    FofTermTask k = g_ft_task[--nt];
    if (k.back) {
      T->var[k.var] = k.old;
      continue;
    }
    if (term_tag(k.t) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(k.t);
    if (!fol_is_connective(lab)) {
      if (pass == FOF_TERMS_READ) {
        vpp_read_literal(&T->num, k.t, k.neg);
      } else if (pass == FOF_TERMS_THEORY) {
        vpp_number_atom(&T->num, k.t);
        vpp_number_literal(&T->num, k.t, k.neg, NULL, 0u);
      } else {
        fof_terms_atom(T, k.t, k.neg);
      }
      continue;
    }
    u32 n = term_ctr_n(k.t), first = 0u;
    FOL_RESERVE(g_ft_task, g_ft_task_cap, nt + n + 1u);
    if ((lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && n == 2u && term_tag(term_ctr_at(k.t, 0u)) == TAG_FVR) {
      u32 id = term_ext(term_ctr_at(k.t, 0u));
      first = 1u;
      if ((pass == FOF_TERMS_RECTIFY || pass == FOF_TERMS_SKOLEM) && fof_terms_fit(T, id)) {
        g_ft_task[nt++] = (FofTermTask){.var = id, .old = T->var[id], .back = 1u};
        T->var[id].set = 0u;
        if (pass == FOF_TERMS_RECTIFY) {
          T->var[id] = fof_terms_variable(binders++);
        } else if (lab == FOL_LAB_EX && taken < T->n_sk) {
          CnfTermWalk w = {NULL, 0u, vpp_number_function, &T->num};
          CnfTermVal  val = {.set = 1u};
          val.id = cnf_term_see(&T->num.ids, &w, T->sk[taken++], &val.h1, &val.h2, 0u);
          T->var[id] = val;
        }
      }
    }
    u8 flips = lab == FOL_LAB_NOT;
    u8 keeps = flips || (pass == FOF_TERMS_ENNF && lab != FOL_LAB_IFF);
    for (u32 i = n; i-- > first;) {
      u8 turn = flips || (pass == FOF_TERMS_ENNF && lab == FOL_LAB_IMP && i == 0u);
      g_ft_task[nt++] = (FofTermTask){.t = term_ctr_at(k.t, i), .neg = (keeps ? k.neg : 0u) ^ turn};
    }
  }
}

// A unit's normal form as it was and as Skolemization read it, rectified again
// (Shell/Skolem.cpp:56).
static void fof_lane_unit(Term nnf, Term read) {
  FofTerms *T = g_fof_terms;
  if (T == NULL) {
    return;
  }
  fof_terms_walk(T, nnf, FOF_TERMS_NNF);
  if (read != nnf) {
    fof_terms_walk(T, nnf, FOF_TERMS_RECTIFY);
  }
  if (T->n_sk > 0u) {
    fof_terms_walk(T, read, FOF_TERMS_SKOLEM);
  }
  T->n_sk = 0u;
}

// --- NewCNF's clauses in its order -------------------------------------------
// NewCNF expands a formula and its names in one list of clauses and applies
// the Skolem terms at the end (Shell/NewCNF.cpp).  Here the same clauses come
// out of normal form, Skolemization and distribution, whose steps the proof
// shows.  Read in the formula's own variables, a Skolem term as the variable
// it stands for, they are the clauses of the replay (fol_newcnf_clauses),
// which knows their order, that of their literals, and the order in which the
// names, Skolem terms and literals are built.

static u8 fof_newcnf_on(void) {
  return g_fof_terms != NULL && g_fof_terms->nc_on;
}

static u64 fof_newcnf_mix(u64 x) {
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

// The hash of t, with the Skolem terms from T->sk[sk0] on read as variables.
static u64 fof_newcnf_hash(const FofTerms *T, u32 sk0, Term t, u32 depth) {
  u32 lab = term_ext(t), leaf = term_tag(t) == TAG_FVR;
  u32 at = !leaf && sk0 < T->n_sk ? sk0 + (lab - term_ext(T->sk[sk0])) : T->n_sk;
  if (at >= sk0 && at < T->n_sk) {
    lab = T->sk_var[at];
    leaf = 1u;
  }
  u32 n = leaf ? 0u : term_ctr_n(t);
  u64 h = fof_newcnf_mix((((u64)lab << 32) | (n << 1) | leaf) + 1u);
  for (u32 i = 0u; i < n && depth < 512u; i++) {
    h = fof_newcnf_mix(h ^ fof_newcnf_hash(T, sk0, term_ctr_at(t, i), depth + 1u));
  }
  return h;
}

// A literal's hash, its sign in the lowest bit; an equation has no left side.
static u64 fof_newcnf_literal(const FofTerms *T, u32 sk0, FolLit l) {
  u64 h = fol_atom_is_eq(l.atom)
            ? fof_newcnf_mix(fof_newcnf_hash(T, sk0, term_ctr_at(l.atom, 0u), 0u) +
                             fof_newcnf_hash(T, sk0, term_ctr_at(l.atom, 1u), 0u))
            : fof_newcnf_hash(T, sk0, l.atom, 0u);
  return (h & ~(u64)1u) | (l.sign != 0u);
}

// Whether two variables of c stand for one of the formula.  A clause takes one
// copy of what an equivalence doubles, so none should.  mark is all below i.
static u8 fof_newcnf_merges(const FolClause *c, u32 *mark, u32 i) {
  fol_vepoch_next();
  for (u32 j = 0u; j < c->n_lits; j++) {
    fol_stamp_vars(c->lits[j].atom);
  }
  for (u32 v = 0u; v < g_fol_read_n; v++) {
    if (fol_var_stamped(v)) {
      if (mark[g_fol_read_from[v]] == i) {
        return 1u;
      }
      mark[g_fol_read_from[v]] = i;
    }
  }
  return 0u;
}

// The clauses of one part, a name's or the formula's, as fof_clausify_one just
// made them: put in the formula's variables, the hashes of their literals noted.
// Repeated literals and tautologies go, as in GenClause::pushLiteral.  Their number.
static u32 fof_newcnf_part(FolClause **cls, u32 n) {
  FofTerms *T = g_fof_terms;
  u32  top = 0u, sk0 = T->nc_sk;
  u8   same = 1u;
  for (u32 v = 0u; v < g_fol_read_n; v++) {
    top  = g_fol_read_from[v] > top ? g_fol_read_from[v] : top;
    same = same && g_fol_read_from[v] == v;
  }
  u32 *mark = (u32 *)calloc((size_t)top + 1u, sizeof(u32));
  for (u32 i = 0u; i < n && !same; i++) {
    T->nc_lost |= mark == NULL || fof_newcnf_merges(cls[i], mark, i + 1u);
  }
  free(mark);
  if (T->nc_lost) {
    return n;
  }
  for (u32 v = 0u; v < g_fol_read_n && !same; v++) {
    fol_run_map_fit(v);
    g_fol_run_map[v] = term_new_fvr(g_fol_read_from[v]);
  }
  for (u32 j = sk0; j < T->n_sk; j++) {
    T->sk[j] = same ? T->sk[j] : fol_var_subst_run(T->sk[j]);
    T->sk_var[j] = g_fol_read_from[T->sk_var[j]];
  }
  u32 kept = 0u;
  for (u32 i = 0u; i < n; i++) {
    FolClause *c = cls[i];
    if (T->nc_nlit + c->n_lits > T->nc_lit_cap) {
      u32  cap = 2u * (T->nc_nlit + c->n_lits);
      u64 *a = (u64 *)realloc(T->nc_lit, sizeof(u64) * cap);
      if (a == NULL) {
        tp_giveup("OOM in FOF front-end");
      }
      T->nc_lit = a;
      T->nc_lit_cap = cap;
    }
    u64 *lit = T->nc_lit + T->nc_nlit;
    u32  nl = 0u;
    u8   valid = 1u;
    for (u32 j = 0u; j < c->n_lits && valid; j++) {
      FolLit l = c->lits[j];
      l.atom = same ? l.atom : fol_var_subst_run(l.atom);
      u64 h = fof_newcnf_literal(T, sk0, l);
      u32 k = 0u;
      while (k < nl && (lit[k] | 1u) != (h | 1u)) {
        k++;
      }
      valid = k == nl || lit[k] == h;
      if (k == nl) {
        lit[nl] = h;
        c->lits[nl++] = l;
      }
    }
    if (valid) {
      c->n_lits = nl;
      T->nc_nlit += nl;
      cls[kept++] = c;
    } else {
      fol_clause_free(c);
    }
  }
  for (u32 v = 0u; v < g_fol_read_n && !same; v++) {
    g_fol_run_map[v] = 0;
  }
  T->nc_n += kept;
  T->nc_sk = T->n_sk;
  return kept;
}

typedef struct { u64 key; u32 at, from; u8 used; } FofNewCnfKey;

static int fof_newcnf_key_cmp(const void *a, const void *b) {
  const FofNewCnfKey *x = (const FofNewCnfKey *)a, *y = (const FofNewCnfKey *)b;
  return x->key != y->key ? (x->key < y->key ? -1 : 1) : x->at < y->at ? -1 : x->at > y->at;
}

static u64 fof_newcnf_key(const u64 *lit, u32 n) {
  u64 key = n;
  for (u32 i = 0u; i < n; i++) {
    key += fof_newcnf_mix(lit[i]);
  }
  return key;
}

static void fof_newcnf_permute(void *a, size_t size, const FofNewCnfKey **to, u32 n, void *room) {
  if (a == NULL) {
    return;
  }
  for (u32 i = 0u; i < n; i++) {
    memcpy((char *)room + size * i, (const char *)a + size * to[i]->at, size);
  }
  memcpy(a, room, size * n);
}

// The clauses s->cls[first..] of the formula as the replay has them.
static u8 fof_newcnf_order(FofTerms *T, FofSink *s, int first) {
  u32         n = (u32)(s->ncl - first), nw = 0u, wide = 0u;
  FolClause **want = T->nc_lost || T->nc_n != n ? NULL : fol_newcnf_clauses(&nw);
  for (u32 i = 0u; i < nw; i++) {
    wide = want[i]->n_lits > wide ? want[i]->n_lits : wide;
  }
  FofNewCnfKey  *key = (FofNewCnfKey *)calloc((size_t)n + 1u, sizeof(FofNewCnfKey));
  const FofNewCnfKey **to = (const FofNewCnfKey **)malloc(sizeof(FofNewCnfKey *) * ((size_t)n + 1u));
  FolClause    **room = (FolClause **)malloc(sizeof(FolClause *) * ((size_t)n + 1u));
  u64           *lit = (u64 *)malloc(sizeof(u64) * ((size_t)wide + 1u));
  u8             ok = want != NULL && nw == n && key != NULL && to != NULL && room != NULL && lit != NULL;
  for (u32 i = 0u, at = 0u; ok && i < n; i++) {
    u32 nl = s->cls[first + (int)i]->n_lits;
    key[i] = (FofNewCnfKey){fof_newcnf_key(T->nc_lit + at, nl), i, at, 0u};
    at += nl;
  }
  if (ok) {
    qsort(key, n, sizeof *key, fof_newcnf_key_cmp);
  }
  for (u32 i = 0u; ok && i < n; i++) {
    for (u32 j = 0u; j < want[i]->n_lits; j++) {
      lit[j] = fof_newcnf_literal(T, T->n_sk, want[i]->lits[j]);
    }
    u64 k = fof_newcnf_key(lit, want[i]->n_lits);
    u32 lo = 0u, hi = n;
    while (lo < hi) {
      u32 mid = lo + (hi - lo) / 2u;
      if (key[mid].key < k) {
        lo = mid + 1u;
      } else {
        hi = mid;
      }
    }
    while (lo < n && key[lo].key == k && key[lo].used) {
      lo++;
    }
    ok = lo < n && key[lo].key == k;
    if (ok) {
      key[lo].used = 1u;
      to[i] = &key[lo];
    }
  }
  for (u32 i = 0u; ok && i < n; i++) {
    FolClause *c = s->cls[first + (int)to[i]->at];
    u64       *have = T->nc_lit + to[i]->from;
    for (u32 j = 0u; j < c->n_lits; j++) {
      u64 h = fof_newcnf_literal(T, T->n_sk, want[i]->lits[j]);
      u32 q = j;
      while (q < c->n_lits && have[q] != h) {
        q++;
      }
      ok = ok && q < c->n_lits;
      if (q < c->n_lits) {
        FolLit l = c->lits[q];
        c->lits[q] = c->lits[j];
        c->lits[j] = l;
        have[q] = have[j];
        have[j] = h;
      }
    }
  }
  if (ok) {
    fof_newcnf_permute(s->cls + first, sizeof(FolClause *), to, n, room);
    fof_newcnf_permute(s->cls_rec != NULL ? s->cls_rec + first : NULL, sizeof(int), to, n, room);
    fof_newcnf_permute(s->drop != NULL ? s->drop + first : NULL, 1u, to, n, room);
    fof_newcnf_permute(s->nmdef != NULL ? s->nmdef + first : NULL, 1u, to, n, room);
  }
  for (u32 i = 0u; i < nw; i++) {
    fol_clause_free(want[i]);
  }
  free(want);
  free(key);
  free(to);
  free(room);
  free(lit);
  return ok;
}

// The formula's clauses, all in s->cls[first..] now, put in NewCNF's order, and
// what it builds numbered: the names and Skolem terms as it makes them, then
// the literals, the last clause first.
static void fof_newcnf_arrange(FofSink *s, int first, const FofRead *q) {
  FofTerms *T = g_fof_terms;
  u8        ok = fof_newcnf_order(T, s, first);
  if (!ok && getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "TPTP: record %.*s: NewCNF's clauses not matched (%d, the replay %u)\n",
            (int)(q->nm_len < 96 ? q->nm_len : 96), q->body, s->ncl - first, g_fol_nc_clauses);
  }
  for (u32 b = 0u; ok && b < g_nc_nborn; b++) {
    if (g_nc_born[b].name) {
      Term atom = g_nc_slot[g_nc_born[b].of].atom;
      vpp_number_symbol(&T->num, term_ext(atom), 1u);
      vpp_number_literal(&T->num, atom, 0u, NULL, 0u);
      continue;
    }
    for (u32 j = 0u; j < T->n_sk; j++) {
      if (T->sk_var[j] == g_nc_born[b].of) {
        vpp_tid(&T->num, T->sk[j]);
      }
    }
  }
  for (int i = s->ncl; i-- > first;) {
    const FolClause *c = s->cls[i];
    for (u32 j = c->n_lits; j-- > 0u;) {
      fof_terms_atom(T, c->lits[j].atom, 0u);
      if (c->lits[j].sign) {
        fof_terms_atom(T, c->lits[j].atom, 1u);
      }
    }
  }
  T->n_sk = T->nc_n = T->nc_nlit = T->nc_sk = 0u;
  T->nc_lost = 0u;
}

// Whether Vampire holds the sides of this equation the other way round.
static u8 fof_terms_turned(Term atom) {
  Term side[2];
  vpp_eq_sides(&g_fof_terms->num, atom, &side[0], &side[1]);
  return side[0] != term_ctr_at(atom, 0u);
}

// --- the lane's clauses ------------------------------------------------------

typedef struct {
  FofSink         sink;         // the clauses, in the order of the chosen formulas
  FolClause     **cls;          // the same formula by formula, as g_oe_form lists them
  u8             *ccnj, *fresh, *nmdef;
  int            *cls_rec;
  u32            *order;        // positions in cls, in the order of the chosen formulas
  int             ncl;
  u32             n_out;        // formulas SInE left out
  // The formulas chosen, what is left of each in the text's order, and how it
  // was cut: 1 to one half of a definition, 2 by a pure predicate.
  u32            *taken, n_taken;
  Term           *read, *left;
  u8             *cut;
  // The phase's state behind the lane's.
  u8              open;
  FofInputRecord *form, *form0;
  u8             *nmdef0;
  ProvRec        *rec, *rec0;
  int             nrec0, reccap0;
  ProvCnf        *cnf, *cnf0;
  int             ncnf0;
  u32             sk0, ts0;
  FofTerms        terms;
} FofLane;

// The lane whose clauses the proof records describe, texts made on demand.
static FofLane *g_fof_lane = NULL;

// Whether a lane reads the input's formulas itself.
static int fof_lane_clausifies(const FofPpCfg *cfg, int ncl) {
  return cfg->cnf > FOF_CNF_VAMPIRE && cfg->vorder == FOF_VORDER_INPUT && cfg->formula_sine == NULL &&
         cfg->formula_mepo == 0u && !cfg->predicate_cone && fof_vpp_formulas(ncl);
}

static void fof_lane_fill_cnf(int k) {
  if (g_fof_lane != NULL && g_prov_cnf == g_fof_lane->cnf && g_prov_cnf[k].text == NULL) {
    prov_serialize_cnf(k, g_fof_lane->cls[k], NULL);
  }
}

static void fof_lane_fill_rec(int rec) {
  if (g_fof_lane != NULL && g_prov_rec == g_fof_lane->rec) {
    prov_serialize_rec(&g_prov_rec[rec], 0u);
  }
}

// The phase's records with the steps of its clausification taken out.
static int fof_lane_records(FofLane *L) {
  L->rec0    = g_prov_rec;
  L->nrec0   = g_prov_nrec;
  L->reccap0 = g_prov_rec_cap;
  if (!g_prov_on) {
    return 1;
  }
  int cap = g_prov_nrec + 256;
  ProvRec *copy = (ProvRec *)malloc(sizeof(ProvRec) * (size_t)cap);
  if (copy == NULL) {
    return 0;
  }
  for (int i = 0; i < g_prov_nrec; i++) {
    const ProvRec *r = &g_prov_rec[i];
    copy[i] = (ProvRec){.name = r->name, .role = r->role, .text = r->text, .input = r->input,
                        .is_conj = r->is_conj, .src_cnf = r->src_cnf, .vnames = r->vnames, .nv = r->nv};
  }
  g_prov_rec     = copy;
  g_prov_rec_cap = cap;
  return 1;
}

static int fof_lane_choose(FofLane *L, const FofPpCfg *cfg, const u8 *guessed) {
  u32 count = (u32)g_oe_nform;
  L->taken = (u32 *)malloc(sizeof(u32) * ((size_t)count + 1u));
  L->read  = (Term *)malloc(sizeof(Term) * ((size_t)count + 1u));
  L->left  = (Term *)malloc(sizeof(Term) * ((size_t)count + 1u));
  L->cut   = (u8 *)calloc((size_t)count + 1u, 1u);
  if (L->taken == NULL || L->read == NULL || L->left == NULL || L->cut == NULL) {
    return 0;
  }
  if (cfg->vpp.ss) {
    int n = fof_vpp_formula_select(&cfg->vpp, guessed, L->taken);
    if (n < 0) {
      return 0;
    }
    L->n_taken = (u32)n;
    L->n_out   = count - L->n_taken;
  } else {
    for (u32 r = 0u; r < count; r++) {
      L->taken[r] = r;
    }
    L->n_taken = count;
  }
  vpp_number_start(&L->terms.num);
  for (u32 r = 0u; r < count; r++) {
    if (!fof_vampire_axiom(r)) {
      fof_terms_walk(&L->terms, g_oe_form[r].formula, FOF_TERMS_READ);
    }
  }
  // Vampire makes its theory axioms of literals, each put before the last.
  for (u32 r = count; r-- > 0u;) {
    if (fof_vampire_axiom(r)) {
      fof_terms_walk(&L->terms, g_oe_form[r].formula, FOF_TERMS_THEORY);
    }
  }
  u32 kept = 0u;
  for (u32 k = 0u; k < L->n_taken; k++) {
    u32  r = L->taken[k];
    Term f = g_oe_form[r].formula, read = f;
    if (!fof_vpp_parsed((int)r)) {
      read = fol_rectify_reading(f);
      if (read != f) {
        fof_terms_walk(&L->terms, f, FOF_TERMS_RECTIFY);
      }
      // Shell/SimplifyFalseTrue.cpp, after SInE.
      Term left = fol_simplify_true_false(read, PC_LAB_TRUE, PC_LAB_FALSE);
      read = !g_oe_form[r].is_conj || fol_has_label(left, FOL_LAB_NOT) ? left : read;
    }
    if (!fol_has_label(read, PC_LAB_TRUE)) {
      L->taken[kept] = r;
      L->read[kept] = L->left[kept] = read;
      kept++;
    }
  }
  L->n_taken = kept;
  if (!cfg->vpp.updr) {
    return 1;
  }
  for (u32 k = 0u; k < L->n_taken; k++) {
    L->left[k] = fol_vampire_order(L->left[k]);
  }
  if (!fof_up_run(L->left, L->cut, L->n_taken)) {
    return 0;
  }
  for (u32 k = 0u; k < L->n_taken; k++) {
    if (L->cut[k] == 0u) {
      L->left[k] = L->read[k];
    } else if (L->left[k] != 0) {
      L->left[k] = fol_vampire_order(L->left[k]);
    }
  }
  return 1;
}

// Clause list and maps of the lane, formula by formula in the text's order.
static int fof_lane_lay_out(FofLane *L, const int *start, const u8 *guessed) {
  u32 count = (u32)g_oe_nform;
  int n = L->sink.ncl;
  L->ncl     = n;
  L->form    = (FofInputRecord *)malloc(sizeof(FofInputRecord) * ((size_t)count + 1u));
  L->cls     = (FolClause **)malloc(sizeof(FolClause *) * ((size_t)n + 1u));
  L->ccnj    = (u8 *)malloc((size_t)n + 1u);
  L->fresh   = (u8 *)malloc((size_t)n + 1u);
  L->nmdef   = (u8 *)calloc((size_t)n + 1u, 1u);
  L->order   = (u32 *)malloc(sizeof(u32) * ((size_t)n + 1u));
  L->cls_rec = (int *)malloc(sizeof(int) * ((size_t)n + 1u));
  int *place = (int *)malloc(sizeof(int) * ((size_t)count + 1u));
  if (L->form == NULL || L->cls == NULL || L->ccnj == NULL || L->fresh == NULL || L->nmdef == NULL ||
      L->order == NULL || L->cls_rec == NULL || place == NULL) {
    free(place);
    return 0;
  }
  for (u32 r = 0u; r < count; r++) {
    place[r] = -1;
  }
  for (u32 k = 0u; k < L->n_taken; k++) {
    place[L->taken[k]] = (int)k;
  }
  int at = 0;
  for (u32 r = 0u; r < count; r++) {
    L->form[r] = g_oe_form[r];
    int k = place[r];
    for (int c = k >= 0 ? start[k] : 0, end = k >= 0 ? start[k + 1] : 0; c < end; c++, at++) {
      L->cls[at]     = L->sink.cls[c];
      L->ccnj[at]    = guessed != NULL && guessed[r] ? 1u : L->form[r].conj_mark;
      L->fresh[at]   = (u8)!fof_vpp_parsed((int)r);
      L->nmdef[at]   = L->sink.nmdef != NULL ? L->sink.nmdef[c] : 0u;
      L->cls_rec[at] = L->sink.cls_rec != NULL ? L->sink.cls_rec[c] : -1;
      L->order[c]    = (u32)at;
    }
    L->form[r].clause_end = at;
  }
  free(place);
  return 1;
}

// A give-up or the wall in here ends the lane.
static int fof_lane_open(FofLane *L, const FofPpCfg *cfg, const u8 *guessed) {
  jmp_buf *giveup = g_tp_giveup_trap, *exhaust = thvm_heap_exhaust_jmp;
  int nm0 = g_fof_nm_override, cnf0 = g_fof_cnf_override;
  volatile int ok = 0;
  int *volatile start = NULL;
  L->sk0 = g_fol_skolem_next;
  L->ts0 = g_fol_tseitin_next;
  g_tp_giveup_trap = thvm_heap_exhaust_jmp = &g_fof_oom_jb;
  g_fof_wall_hit = 0;
  if (setjmp(g_fof_oom_jb) == 0) {
    fol_set_poll(fof_fe_poll);
    g_fof_nm_override  = cfg->nm;
    g_fof_cnf_override = (int)cfg->cnf - 1;
    ok = fof_lane_records(L) && fof_lane_choose(L, cfg, guessed);
    start = ok ? (int *)malloc(sizeof(int) * ((size_t)L->n_taken + 1u)) : NULL;
    ok = start != NULL;
    g_fof_terms     = &L->terms;
    g_fol_sk_note   = fof_terms_note_sk;
    g_fol_eq_turned = fof_terms_turned;
    if (ok && g_prov_on) {
      L->sink.cls_rec = (int *)malloc(sizeof(int));
    }
    for (u32 k = 0u; ok && k < L->n_taken; k++) {
      if (L->left[k] != 0 && !fof_vpp_parsed((int)L->taken[k])) {
        fof_terms_walk(&L->terms, L->cut[k] != 0u ? L->left[k] : L->read[k], FOF_TERMS_ENNF);
      }
    }
    for (u32 k = 0u; ok && k < L->n_taken; k++) {
      if ((k & 63u) == 0u) {
        cli_fe_check("the lane's clausification");
      }
      start[k] = L->sink.ncl;
      const FofInputRecord *r = &g_oe_form[L->taken[k]];
      if (L->left[k] == 0) {
        continue;
      }
      const char *name = r->provenance >= 0 && g_prov_on ? g_prov_rec[r->provenance].name : "";
      Term    f = L->read[k], orig = r->is_conj ? term_ctr_at(f, 0u) : f;
      L->terms.nc_on = g_fof_cnf_override == FOF_CNF_VAMPIRE_NEW && !r->theory_axiom &&
                       !fof_vpp_parsed((int)L->taken[k]);
      FofRead q = {.f = f, .orig = orig, .body = name, .nm_len = strlen(name),
                   .rec_ix = g_prov_on ? r->provenance : -1, .is_conj = r->is_conj, .conj_mark = r->conj_mark};
      fof_sink_formula(&L->sink, &q, L->left[k], q.rec_ix, q.is_conj, orig,
                       L->cut[k] != 0u ? L->left[k] : 0, 0u);
      if (L->cut[k] > 1u && q.rec_ix >= 0) {
        g_prov_rec[q.rec_ix].pd_on = 2;
      }
    }
    if (ok) {
      start[L->n_taken] = L->sink.ncl;
      ok = fof_lane_lay_out(L, start, guessed);
    }
    if (ok && g_prov_on) {
      L->cnf = (ProvCnf *)calloc((size_t)L->ncl + 1u, sizeof(ProvCnf));
      ok = L->cnf != NULL;
      for (int c = 0; ok && c < L->ncl; c++) {
        L->cnf[c].rec = L->cls_rec[c];
      }
    }
    if (ok && (fol_sorted() || g_cli_tfa)) {
      tff_native_sorts(L->cls, L->ncl);
    }
  } else {
    ok = 0;
  }
  free(start);
  g_fof_terms     = NULL;
  g_fol_sk_note   = NULL;
  g_fol_eq_turned = NULL;
  fol_set_poll(NULL);
  g_fof_nm_override  = nm0;
  g_fof_cnf_override = cnf0;
  g_tp_giveup_trap = giveup;
  thvm_heap_exhaust_jmp = exhaust;
  thvm_heap_exhausted = 0;
  L->form0  = g_oe_form;
  L->nmdef0 = g_oe_nmdef;
  L->cnf0   = g_prov_cnf;
  L->ncnf0  = g_prov_ncnf;
  L->rec    = g_prov_rec;
  if (ok) {
    g_oe_form   = L->form;
    g_oe_nmdef  = L->nmdef;
    if (g_prov_on) {
      g_prov_cnf  = L->cnf;
      g_prov_ncnf = L->ncl;
    }
    g_fof_lane = L;
    g_fof_sine_gen++;
  }
  return ok;
}

// Back to the phase's clauses.  A refutation keeps the lane's proof records.
static void fof_lane_close(FofLane *L, int refuted) {
  g_fof_lane = NULL;
  g_fof_sine_gen++;
  g_oe_form  = L->form0;
  g_oe_nmdef = L->nmdef0;
  if (!refuted) {
    for (int i = L->nrec0; g_prov_rec != L->rec0 && i < g_prov_nrec; i++) {
      free(g_prov_rec[i].name);
      free(g_prov_rec[i].role);
      free(g_prov_rec[i].text);
    }
    for (int i = 0; g_prov_rec != L->rec0 && i < g_prov_nrec; i++) {
      free(g_prov_rec[i].ts);
    }
    if (g_prov_rec != L->rec0) {
      free(g_prov_rec);
    }
    g_prov_rec     = L->rec0;
    g_prov_nrec    = L->nrec0;
    g_prov_rec_cap = L->reccap0;
    g_prov_cnf     = L->cnf0;
    g_prov_ncnf    = L->ncnf0;
    free(L->cnf);
    for (u32 s = L->sk0; fol_sorted() && s < g_fol_skolem_next; s++) {
      fol_set_head_sort(FOL_LAB_SKOLEM_BASE + s, FOL_SORT_UNKNOWN);
    }
    g_fol_skolem_next  = L->sk0;
    g_fol_tseitin_next = L->ts0;
  }
  for (int c = 0; c < L->sink.ncl; c++) {
    fol_clause_free(L->sink.cls[c]);
  }
  free(L->sink.cls);
  free(L->sink.ccnj);
  free(L->sink.cls_rec);
  free(L->sink.drop);
  free(L->sink.nmdef);
  free(L->form);
  free(L->cls);
  free(L->ccnj);
  free(L->fresh);
  free(L->nmdef);
  free(L->order);
  free(L->cls_rec);
  free(L->taken);
  free(L->read);
  free(L->left);
  free(L->cut);
  fof_terms_free(&L->terms);
}

// The preprocessing's units from the lane's clauses, or -1 without a lane.
static int fof_lane_build(Vpp *v, FolClause **cls, const u8 *ccnj, const u8 *cand, int ncl,
                          const VppHooks *hooks) {
  FofLane *L = g_fof_lane;
  if (L == NULL) {
    return -1;
  }
  *v = L->terms.num;
  v->hooks = *hooks;
  memset(&L->terms.num, 0, sizeof L->terms.num);
  int ok = vpp_add_ordered(v, cls, ccnj, cand, L->fresh, L->order, ncl, ncl);
  v->n_sine_out = L->n_out;
  return ok;
}

static u8 fof_lane_names_function(Term f) {
  if (term_tag(f) != TAG_CTR) {
    return 0u;
  }
  u8 inner = fol_is_connective(term_ext(f));
  for (u32 i = 0u; i < term_ctr_n(f); i++) {
    Term k = term_ctr_at(f, i);
    if (inner ? fof_lane_names_function(k) : term_tag(k) == TAG_CTR) {
      return 1u;
    }
  }
  return 0u;
}

// The input's formulas while a lane runs that does without some of Vampire's
// theory axioms: without all of them (tha=1), or without those that name a
// function (tha=2), which are the ones Vampire does not count as cheap.
typedef struct {
  FofInputRecord *form0, *form;
  u8             *guessed;
  int             nform0;
} FofLaneTheory;

static int fof_lane_theory_open(FofLaneTheory *t, const FofPpCfg *cfg, const u8 **guessed) {
  *t = (FofLaneTheory){.form0 = g_oe_form, .nform0 = g_oe_nform};
  int n = 0;
  for (int r = 0; r < g_oe_nform && cfg->tha != 0u; r++) {
    n += fof_vampire_axiom((u32)r) && (cfg->tha == 1u || fof_lane_names_function(g_oe_form[r].formula));
  }
  if (n == 0) {
    return 1;
  }
  t->form    = (FofInputRecord *)malloc(sizeof(FofInputRecord) * (size_t)(g_oe_nform - n + 1));
  t->guessed = *guessed != NULL ? (u8 *)malloc((size_t)(g_oe_nform - n) + 1u) : NULL;
  if (t->form == NULL || (*guessed != NULL && t->guessed == NULL)) {
    return 0;
  }
  n = 0;
  for (int r = 0; r < g_oe_nform; r++) {
    if (fof_vampire_axiom((u32)r) && (cfg->tha == 1u || fof_lane_names_function(g_oe_form[r].formula))) {
      continue;
    }
    if (t->guessed != NULL) {
      t->guessed[n] = (*guessed)[r];
    }
    t->form[n++] = g_oe_form[r];
  }
  g_oe_form  = t->form;
  g_oe_nform = n;
  g_fof_sine_gen++;
  *guessed = t->guessed;
  return 1;
}

static void fof_lane_theory_close(FofLaneTheory *t) {
  if (t->form != NULL) {
    g_oe_form  = t->form0;
    g_oe_nform = t->nform0;
    g_fof_sine_gen++;
  }
  free(t->form);
  free(t->guessed);
}

static int fof_lane_prepass(const FofPpCfg *cfg, u32 budget, const u8 *guessed) {
  FofLane       L = {0};
  FofLaneTheory theory;
  FofPpCfg  own = *cfg;
  AtpStatus st = ATP_RUNNING;
  u64       heap_mark = HEAP_NEXT;
  double    t0 = cli_wall_now();
  int       r = 0;
  own.vpp.ss   = 0u;
  own.vpp.updr = 0u;
  own.sine_cache = NULL;
  if (cfg->s2a > 0) {
    own.s2a_formula = 1u;
    own.s2a_naming = own.s2a_source = 0u;
  }
  int told = fof_lane_theory_open(&theory, cfg, &guessed);
  int open = told && fof_lane_open(&L, cfg, guessed);
  if (getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "tptp lane clauses: %u of %d formula(s), %d clause(s), %.3f s%s\n", L.n_taken,
            g_oe_nform, L.ncl, cli_wall_now() - t0, open ? "" : ", given up");
  }
  if (open) {
    r = fof_clausal_prepass_once(L.cls, L.ccnj, L.ncl, NULL, budget, &own, &st, guessed);
  }
  if (told) {
    fof_lane_close(&L, r == 1);
  }
  fof_lane_theory_close(&theory);
  HEAP_NEXT = heap_mark;
  return r;
}
