// Vampire 5.0.1's congruence closure decision procedure for AVATAR
// (DP/SimpleCongruenceClosure.cpp), which acc=on runs on the ground
// literals of each SAT model (Saturation/Splitter.cpp:331-381).
//
// Terms become constants by currying: a symbol is a constant, f(t1..tn)
// the name of the pair (..(f, t1).., tn); a predicate atom is curried the
// same way and equated with the constant TRUE or FALSE by its sign, and
// TRUE != FALSE is the first disequality.  Equalities merge classes
// (the smaller into the larger, one representative per class); a merge
// renames the pairs that use the absorbed representative, and a pair
// already named under its new arguments is congruent to that name.  Every
// merge adds an edge to a proof forest, rerooted at the absorbed side
// (makeProofRepresentant), labelled by the literal or by the congruence
// that caused it.  A violated disequality is a conflict; its core is the
// set of literals on the forest paths between the two sides, a congruence
// edge explained by the paths between the pairs' arguments
// (getUnsatCore).  $distinct is not modelled: the clausal engine has no
// such predicate.
//
// The structure persists across models: constants, pair names and use
// lists stay; reset forgets the classes, the forest and the literals.

typedef struct {
  u32 c1, c2;
  i32 lit;   // the literal (index) it stands for, -1 the built-in TRUE != FALSE, -2 congruence
} FolSccEq;

typedef struct {
  u32 *a;
  u32  n, cap;
} FolSccStk;

typedef struct FolSccS {
  u32        n, cap;            // constants 1..n-1
  u32       *pa, *pb;           // the pair a constant names, (0, 0) for a symbol
  u32       *repr, *pred;       // class representative (0: itself), proof predecessor
  FolSccEq  *prem;              // the premise of the edge to pred
  FolSccStk *cls, *use;         // class members, pairs using the constant
  u64       *sk;                // symbol key + 1 -> constant (open addressing)
  u32       *sv, scap, sn;
  u64       *pk;                // pair key -> name (0 empty)
  u32       *pv, pcap, pn;
  u64       *ok;                // the same for pairs met while a class has their key
  u32       *ov, ocap, on;
  FolSccEq  *pend, *neq, *unsat;
  u32        npend, cpend, nneq, cneq, nunsat, cunsat;
  u32        top, bot;          // TRUE and FALSE
  u32        etr_visits;
  u8         etr;               // fresh clause-local CC with rigid variables
  u8         rigid;             // a variable is a constant of its own
  u8         oom;
} FolScc;

static u8 fol_scc_push(FolScc *cc, FolSccStk *st, u32 x) {
  if (st->n >= st->cap) {
    u32 nc = st->cap ? 2u * st->cap : 4u;
    u32 *a = (u32 *)realloc(st->a, (size_t)nc * sizeof(u32));
    if (a == NULL) {
      cc->oom = 1u;
      return 0u;
    }
    st->a = a;
    st->cap = nc;
  }
  st->a[st->n++] = x;
  return 1u;
}

static u8 fol_scc_eq_push(FolScc *cc, FolSccEq **arr, u32 *n, u32 *cap, FolSccEq e) {
  if (*n >= *cap) {
    u32 nc = *cap ? 2u * *cap : 16u;
    FolSccEq *a = (FolSccEq *)realloc(*arr, (size_t)nc * sizeof(FolSccEq));
    if (a == NULL) {
      cc->oom = 1u;
      return 0u;
    }
    *arr = a;
    *cap = nc;
  }
  (*arr)[(*n)++] = e;
  return 1u;
}

static u32 fol_scc_fresh(FolScc *cc) {
  if (cc->n >= cc->cap) {
    u32 nc = cc->cap ? 2u * cc->cap : 64u;
    u32       *pa   = (u32 *)realloc(cc->pa, (size_t)nc * sizeof(u32));
    if (pa != NULL) cc->pa = pa;
    u32       *pb   = (u32 *)realloc(cc->pb, (size_t)nc * sizeof(u32));
    if (pb != NULL) cc->pb = pb;
    u32       *rp   = (u32 *)realloc(cc->repr, (size_t)nc * sizeof(u32));
    if (rp != NULL) cc->repr = rp;
    u32       *pr   = (u32 *)realloc(cc->pred, (size_t)nc * sizeof(u32));
    if (pr != NULL) cc->pred = pr;
    FolSccEq  *pm   = (FolSccEq *)realloc(cc->prem, (size_t)nc * sizeof(FolSccEq));
    if (pm != NULL) cc->prem = pm;
    FolSccStk *cl   = (FolSccStk *)realloc(cc->cls, (size_t)nc * sizeof(FolSccStk));
    if (cl != NULL) cc->cls = cl;
    FolSccStk *us   = (FolSccStk *)realloc(cc->use, (size_t)nc * sizeof(FolSccStk));
    if (us != NULL) cc->use = us;
    if (pa == NULL || pb == NULL || rp == NULL || pr == NULL || pm == NULL || cl == NULL ||
        us == NULL) {
      cc->oom = 1u;
      return 0u;
    }
    memset(cc->cls + cc->cap, 0, (size_t)(nc - cc->cap) * sizeof(FolSccStk));
    memset(cc->use + cc->cap, 0, (size_t)(nc - cc->cap) * sizeof(FolSccStk));
    cc->cap = nc;
  }
  u32 c = cc->n++;
  cc->pa[c]   = 0u;
  cc->pb[c]   = 0u;
  cc->repr[c] = 0u;
  cc->pred[c] = 0u;
  cc->prem[c] = (FolSccEq){ 0u, 0u, -2 };
  cc->cls[c].n = 0u;
  cc->use[c].n = 0u;
  return c;
}

static FolScc *fol_scc_new(void) {
  FolScc *cc = (FolScc *)calloc(1, sizeof(FolScc));
  if (cc == NULL) {
    return NULL;
  }
  cc->n   = 1u;   // constant 0 is no constant
  cc->top = fol_scc_fresh(cc);
  cc->bot = fol_scc_fresh(cc);
  fol_scc_eq_push(cc, &cc->neq, &cc->nneq, &cc->cneq, (FolSccEq){ cc->top, cc->bot, -1 });
  return cc;
}

static void fol_scc_free(FolScc *cc) {
  if (cc == NULL) {
    return;
  }
  for (u32 c = 0; c < cc->cap; c++) {
    free(cc->cls[c].a);
    free(cc->use[c].a);
  }
  free(cc->pa);
  free(cc->pb);
  free(cc->repr);
  free(cc->pred);
  free(cc->prem);
  free(cc->cls);
  free(cc->use);
  free(cc->sk);
  free(cc->sv);
  free(cc->pk);
  free(cc->pv);
  free(cc->ok);
  free(cc->ov);
  free(cc->pend);
  free(cc->neq);
  free(cc->unsat);
  free(cc);
}

static u32 fol_scc_deref(const FolScc *cc, u32 c) {
  return cc->repr[c] ? cc->repr[c] : c;
}

// Open addressing on nonzero u64 keys: the slot of key, or of the empty
// slot where it goes.
static u32 fol_scc_slot(const u64 *keys, u32 cap, u64 key) {
  u32 i = (u32)(cnf_mix64(key) & (cap - 1u));
  while (keys[i] != 0u && keys[i] != key) {
    i = (i + 1u) & (cap - 1u);
  }
  return i;
}

static u8 fol_scc_rehash(FolScc *cc, u64 **keys, u32 **vals, u32 *cap, u32 ncap) {
  u64 *nk = (u64 *)calloc(ncap, sizeof(u64));
  u32 *nv = (u32 *)malloc((size_t)ncap * sizeof(u32));
  if (nk == NULL || nv == NULL) {
    free(nk);
    free(nv);
    cc->oom = 1u;
    return 0u;
  }
  for (u32 i = 0; i < *cap; i++) {
    if ((*keys)[i] != 0u) {
      u32 j = fol_scc_slot(nk, ncap, (*keys)[i]);
      nk[j] = (*keys)[i];
      nv[j] = (*vals)[i];
    }
  }
  free(*keys);
  free(*vals);
  *keys = nk;
  *vals = nv;
  *cap  = ncap;
  return 1u;
}

// The value under key, or val stored under it when it was absent (then
// *added is 1).  0 on allocation failure.
static u32 fol_scc_lookup(FolScc *cc, u64 **keys, u32 **vals, u32 *cap, u32 *n, u64 key,
                          u32 val, u8 *added) {
  *added = 0u;
  if (2u * (*n + 1u) > *cap && !fol_scc_rehash(cc, keys, vals, cap, *cap ? 2u * *cap : 64u)) {
    return 0u;
  }
  u32 i = fol_scc_slot(*keys, *cap, key);
  if ((*keys)[i] == key) {
    return (*vals)[i];
  }
  (*keys)[i] = key;
  (*vals)[i] = val;
  (*n)++;
  *added = 1u;
  return val;
}

static void fol_scc_set(FolScc *cc, u64 key, u32 val) {
  u32 i = fol_scc_slot(cc->pk, cc->pcap, key);
  cc->pv[i] = val;
}

static u64 fol_scc_pkey(u32 a, u32 b) {
  return ((u64)a << 32) | (u64)b;
}

// getSignatureConst: kind 0 a function, 1 a predicate, 2 another ground
// term (a number), keyed by the term itself.
static u32 fol_scc_sym(FolScc *cc, u64 key) {
  u8 added;
  u32 c = fol_scc_lookup(cc, &cc->sk, &cc->sv, &cc->scap, &cc->sn, key + 1u, ~0u, &added);
  if (!added) {
    return c;
  }
  u32 f = fol_scc_fresh(cc);
  if (f == 0u) {
    return 0u;
  }
  cc->sv[fol_scc_slot(cc->sk, cc->scap, key + 1u)] = f;
  return f;
}

// getPairName.  Once classes merge the table also names pairs by their
// representatives: a new pair whose key such a name has is another pair,
// congruent to it until the next reset.
static u32 fol_scc_pair(FolScc *cc, u32 a, u32 b) {
  if (a == 0u || b == 0u) {
    return 0u;
  }
  u8 added;
  u64 key = fol_scc_pkey(a, b);
  u32 c = fol_scc_lookup(cc, &cc->pk, &cc->pv, &cc->pcap, &cc->pn, key, ~0u, &added);
  u8 taken = !added && !cc->oom && (cc->pa[c] != a || cc->pb[c] != b);
  if (taken) {
    c = fol_scc_lookup(cc, &cc->ok, &cc->ov, &cc->ocap, &cc->on, key, ~0u, &added);
  }
  if (!added) {
    return c;
  }
  u32 f = fol_scc_fresh(cc);
  if (f == 0u) {
    return 0u;
  }
  if (taken) {
    cc->ov[fol_scc_slot(cc->ok, cc->ocap, key)] = f;
  } else {
    fol_scc_set(cc, key, f);
  }
  if (taken || cc->repr[a] != 0u || cc->repr[b] != 0u) {
    u64 sig = fol_scc_pkey(fol_scc_deref(cc, a), fol_scc_deref(cc, b));
    u32 o = fol_scc_lookup(cc, &cc->pk, &cc->pv, &cc->pcap, &cc->pn, sig, f, &added);
    if (!added && o != f) {
      fol_scc_eq_push(cc, &cc->pend, &cc->npend, &cc->cpend, (FolSccEq){o, f, -2});
    }
  }
  cc->pa[f] = a;
  cc->pb[f] = b;
  fol_scc_push(cc, &cc->use[a], f);
  if (cc->repr[a] != 0u) {
    fol_scc_push(cc, &cc->use[cc->repr[a]], f);
  }
  fol_scc_push(cc, &cc->use[b], f);
  if (cc->repr[b] != 0u) {
    fol_scc_push(cc, &cc->use[cc->repr[b]], f);
  }
  return f;
}

fn u8 fol_scc_etr_stop(FolScc *cc) {
  if (!cc->etr) {
    return 0u;
  }
  u32 visits = cc->etr_visits++;
  return visits >= 65536u || ((visits & 255u) == 0u && cnf_wall_fired());
}

// convertFO (kind 0) and convertFONonEquality (kind 1).
static u32 fol_scc_term(FolScc *cc, Term t, u32 kind, u32 depth) {
  if (depth >= CNF_TERM_MAX_DEPTH || cc->oom) {
    return 0u;
  }
  if (cc->etr) {
    // Limit expansion of shared subterms. Only this optional deletion
    // is skipped when conversion cannot finish.
    if (fol_scc_etr_stop(cc)) {
      return 0u;
    }
    if (term_tag(t) == TAG_FVR) {
      return fol_scc_sym(cc, ((u64)term_ext(t) << 2) | 3u);
    }
    if (term_tag(t) != TAG_CTR) {
      return 0u;
    }
  }
  if (term_tag(t) != TAG_CTR) {
    if (term_tag(t) == TAG_FVR) {
      return cc->rigid ? fol_scc_sym(cc, (((u64)term_ext(t) + 1u) << 2) | 3u) : 0u;
    }
    return fol_scc_sym(cc, ((u64)t << 2) | 2u);
  }
  u32 n = term_ctr_n(t);
  u32 kids[REWRITE_MAX_ARITY];
  if (n > REWRITE_MAX_ARITY) {
    return 0u;
  }
  for (u32 i = 0; i < n; i++) {
    kids[i] = fol_scc_term(cc, term_ctr_at(t, i), 0u, depth + 1u);
    if (kids[i] == 0u) {
      return 0u;
    }
  }
  // Keep different arities distinct even when a label is overloaded.
  u64 key = ((u64)term_ext(t) << 2) | kind;
  u32 c = fol_scc_sym(cc, ((u64)n << 32) | key);
  for (u32 i = 0; i < n && c != 0u; i++) {
    c = fol_scc_pair(cc, c, kids[i]);
  }
  return c;
}

// reset: classes, forest, literals and conflicts go; a use list keeps
// the pairs with the constant as an argument, once each, and the pair
// table the names of the pairs they name.
static void fol_scc_reset(FolScc *cc) {
  cc->oom = 0u;
  u8 *seen = (u8 *)calloc(cc->n, 1u);
  if (seen == NULL) {
    cc->oom = 1u;
    return;
  }
  for (u32 c = 1; c < cc->n; c++) {
    cc->repr[c] = 0u;
    cc->pred[c] = 0u;
    cc->prem[c] = (FolSccEq){ 0u, 0u, -2 };
    cc->cls[c].n = 0u;
    FolSccStk *u = &cc->use[c];
    for (u32 i = u->n; i-- > 0u;) {
      u32 p = u->a[i];
      if ((cc->pa[p] != c && cc->pb[p] != c) || seen[p]) {
        u->a[i] = u->a[--u->n];
        continue;
      }
      seen[p] = 1u;
    }
    for (u32 i = 0; i < u->n; i++) {
      seen[u->a[i]] = 0u;
    }
  }
  free(seen);
  for (u32 i = 0; i < cc->pcap; i++) {
    u32 f = cc->pv[i];
    if (cc->pk[i] != 0u && fol_scc_pkey(cc->pa[f], cc->pb[f]) != cc->pk[i]) {
      cc->pk[i] = 0u;
      cc->pn--;
    }
  }
  if (cc->pcap > 0u) {
    fol_scc_rehash(cc, &cc->pk, &cc->pv, &cc->pcap, cc->pcap);
  }
  for (u32 i = 0u; i < cc->ocap && cc->on > 0u; i++) {
    if (cc->ok[i] != 0u) {
      u8 added;
      fol_scc_lookup(cc, &cc->pk, &cc->pv, &cc->pcap, &cc->pn, cc->ok[i], cc->ov[i], &added);
      cc->ok[i] = 0u;
      cc->on--;
    }
  }
  cc->nneq   = 1u;
  cc->nunsat = 0u;
  cc->npend  = 0u;
}

// addLiteral returns whether the entire literal was admitted.
static u8 fol_scc_add(FolScc *cc, FolLit l, i32 idx) {
  if (fol_atom_is_eq(l.atom)) {
    u32 a = fol_scc_term(cc, term_ctr_at(l.atom, 0u), 0u, 1u);
    u32 b = fol_scc_term(cc, term_ctr_at(l.atom, 1u), 0u, 1u);
    if (a == 0u || b == 0u || cc->oom) {
      return 0u;
    }
    FolSccEq e = {a, b, idx};
    if (l.sign == 0u) {
      return fol_scc_eq_push(cc, &cc->pend, &cc->npend, &cc->cpend, e);
    }
    return fol_scc_eq_push(cc, &cc->neq, &cc->nneq, &cc->cneq, e);
  }
  u32 p = fol_scc_term(cc, l.atom, 1u, 0u);
  if (p == 0u || cc->oom) {
    return 0u;
  }
  return fol_scc_eq_push(cc, &cc->pend, &cc->npend, &cc->cpend,
                         (FolSccEq){p, l.sign ? cc->bot : cc->top, idx});
}

// makeProofRepresentant: reverse the forest path from c to its root.
static void fol_scc_reroot(FolScc *cc, u32 c) {
  FolSccEq carry = { 0u, 0u, -2 };
  u32 prev = 0u;
  while (c != 0u) {
    u32 next = cc->pred[c];
    cc->pred[c] = prev;
    FolSccEq t = cc->prem[c];
    cc->prem[c] = carry;
    carry = t;
    prev = c;
    c = next;
  }
}

// propagate: the pending equalities, last added first.
static u8 fol_scc_propagate(FolScc *cc) {
  while (cc->npend > 0u && !cc->oom) {
    if (fol_scc_etr_stop(cc)) {
      return 0u;
    }
    FolSccEq e = cc->pend[--cc->npend];
    u32 ra = fol_scc_deref(cc, e.c1), rb = fol_scc_deref(cc, e.c2);
    if (ra == rb) {
      continue;
    }
    if (cc->cls[ra].n > cc->cls[rb].n) {
      u32 t = e.c1;
      e.c1 = e.c2;
      e.c2 = t;
      t = ra;
      ra = rb;
      rb = t;
    }
    // Only AVATAR needs an explanation forest for the conflict core.
    if (!cc->etr) {
      if (cc->pred[e.c1] != 0u) {
        fol_scc_reroot(cc, e.c1);
      }
      cc->pred[e.c1] = e.c2;
      cc->prem[e.c1] = e;
    }
    cc->repr[ra] = rb;
    fol_scc_push(cc, &cc->cls[rb], ra);
    for (u32 i = cc->cls[ra].n; i-- > 0u;) {
      if (fol_scc_etr_stop(cc)) {
        return 0u;
      }
      u32 m = cc->cls[ra].a[i];
      fol_scc_push(cc, &cc->cls[rb], m);
      cc->repr[m] = rb;
    }
    for (u32 i = cc->use[ra].n; i-- > 0u;) {
      if (fol_scc_etr_stop(cc)) {
        return 0u;
      }
      u32 up = cc->use[ra].a[i];
      u64 key = fol_scc_pkey(fol_scc_deref(cc, cc->pa[up]), fol_scc_deref(cc, cc->pb[up]));
      u8 added;
      u32 name = fol_scc_lookup(cc, &cc->pk, &cc->pv, &cc->pcap, &cc->pn, key, up, &added);
      if (cc->oom) {
        return 0u;
      }
      if (!added) {
        fol_scc_eq_push(cc, &cc->pend, &cc->npend, &cc->cpend, (FolSccEq){ name, up, -2 });
      } else {
        fol_scc_push(cc, &cc->use[rb], up);
      }
    }
  }
  return !cc->oom;
}

// getStatus(true): every violated disequality, in the order added.
static u8 fol_scc_unsat(FolScc *cc) {
  if (!fol_scc_propagate(cc)) {
    return 0u;
  }
  for (u32 i = 0; i < cc->nneq && !cc->oom; i++) {
    FolSccEq q = cc->neq[i];
    if (fol_scc_deref(cc, q.c1) == fol_scc_deref(cc, q.c2)) {
      fol_scc_eq_push(cc, &cc->unsat, &cc->nunsat, &cc->cunsat, q);
    }
  }
  return (!cc->oom && cc->nunsat > 0u) ? 1u : 0u;
}

// Vampire Inferences/EquationalTautologyRemoval.cpp:27-92. The complements
// must conflict by themselves, independent of any AVATAR assignment.
static u8 fol_scc_tautology(const FolClause *c) {
  if (c == NULL || c->n_lits < 2u || c->n_lits > FOL_MAX_LITS || c->lits == NULL) {
    return 0u;
  }
  u8 take[FOL_MAX_LITS] = {0};
  u8 neg_eq = 0u, target = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit l = c->lits[i];
    if (l.sign > 1u || term_tag(l.atom) != TAG_CTR || term_ctr_n(l.atom) > REWRITE_MAX_ARITY) {
      return 0u;
    }
    if (fol_label_is_eq(term_ext(l.atom))) {
      if (term_ctr_n(l.atom) != 2u) {
        return 0u;
      }
      take[i] = 1u;
      neg_eq |= l.sign;
      target |= !l.sign;
    }
  }
  if (!neg_eq) {
    return 0u;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit l = c->lits[i];
    if (fol_label_is_eq(term_ext(l.atom))) {
      continue;
    }
    for (u32 j = 0u; j < i; j++) {
      FolLit k = c->lits[j];
      if (l.sign != k.sign && term_ext(l.atom) == term_ext(k.atom) &&
          term_ctr_n(l.atom) == term_ctr_n(k.atom)) {
        take[i] = take[j] = target = 1u;
      }
    }
  }
  if (!target) {
    return 0u;
  }
  FolScc *cc = fol_scc_new();
  if (cc == NULL) {
    return 0u;
  }
  cc->etr = 1u;
  u8 ok = !cc->oom;
  for (u32 i = 0u; i < c->n_lits && ok; i++) {
    if (take[i]) {
      FolLit l = c->lits[i];
      l.sign ^= 1u;
      ok = fol_scc_add(cc, l, (i32)i);
    }
  }
  u8 taut = ok && !cc->oom && fol_scc_unsat(cc);
  fol_scc_free(cc);
  return taut;
}

static u32 fol_scc_depth(const FolScc *cc, u32 c) {
  u32 d = 0u;
  while (cc->pred[c] != 0u) {
    c = cc->pred[c];
    d++;
  }
  return d;
}

static u32 fol_scc_uf_root(u32 *uf, u32 x) {
  while (uf[x] != x) {
    uf[x] = uf[uf[x]];
    x = uf[x];
  }
  return x;
}

// getUnsatCore: the literals (indices into out, at most cap) that
// explain conflict k.  Returns their number, 0 when they do not fit.
static u32 fol_scc_core(FolScc *cc, u32 k, i32 *out, u32 cap) {
  FolSccEq ue = cc->unsat[k];
  u32 n = 0u;
  if (ue.lit >= 0 && n < cap) {
    out[n++] = ue.lit;
  }
  u32 *uf   = (u32 *)malloc((size_t)cc->n * sizeof(u32));
  u32 *todo = (u32 *)malloc(((size_t)cc->n + 1u) * 4u * sizeof(u32));
  u32 *path = (u32 *)malloc((size_t)cc->n * 2u * sizeof(u32));
  if (uf == NULL || todo == NULL || path == NULL) {
    free(uf);
    free(todo);
    free(path);
    cc->oom = 1u;
    return 0u;
  }
  for (u32 c = 0; c < cc->n; c++) {
    uf[c] = c;
  }
  u32 nt = 0u;
  todo[nt++] = ue.c1;
  todo[nt++] = ue.c2;
  while (nt > 0u) {
    u32 y = todo[--nt];
    u32 x = todo[--nt];
    if (fol_scc_uf_root(uf, x) == fol_scc_uf_root(uf, y)) {
      continue;
    }
    // collectUnifyingPath
    u32 np = 0u, d1 = fol_scc_depth(cc, x), d2 = fol_scc_depth(cc, y);
    if (d1 < d2) {
      u32 t = x;
      x = y;
      y = t;
      t = d1;
      d1 = d2;
      d2 = t;
    }
    for (; d1 > d2; d1--) {
      path[np++] = x;
      x = cc->pred[x];
    }
    while (x != y) {
      path[np++] = x;
      x = cc->pred[x];
      path[np++] = y;
      y = cc->pred[y];
    }
    while (np > 0u) {
      FolSccEq pr = cc->prem[path[--np]];
      if (fol_scc_uf_root(uf, pr.c1) == fol_scc_uf_root(uf, pr.c2)) {
        continue;
      }
      if (pr.lit >= 0) {
        if (n >= cap) {
          n = 0u;   // no core rather than a part of one
          goto done;
        }
        out[n++] = pr.lit;
      } else if (pr.lit == -2) {
        todo[nt++] = cc->pa[pr.c1];
        todo[nt++] = cc->pa[pr.c2];
        todo[nt++] = cc->pb[pr.c1];
        todo[nt++] = cc->pb[pr.c2];
      }
      uf[fol_scc_uf_root(uf, pr.c1)] = fol_scc_uf_root(uf, pr.c2);
    }
  }
done:
  free(uf);
  free(todo);
  free(path);
  return n;
}
