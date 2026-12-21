// Vampire 5.0.1's function definition introduction, fdi=N
// (Inferences/DefinitionIntroduction.cpp, cnf_set_fdi), under Vampire's
// generation order (src/fol/vgen.c).
//
// Every clause entering the passive set (the index's handleClause on
// the passive container) offers its non-variable subterms, a literal's
// last argument first and a term before its arguments
// (Kernel/TermIterators.cpp:236-279), except those whose arguments are
// distinct variables.  A term joins the first entry of its functor whose
// least general generalisation (lgg) with it is not of that shape, which
// becomes the entry, and adds its weight; with no such entry it starts
// one.  An entry past the threshold leaves, and its lgg t, defined once,
// gets a fresh symbol sF: the unit sF(X..) = t, an axiom of age 0
// numbered when built.  Each given clause hands out the units built
// since the last one after its other conclusions: the engine is the
// composite's first, so its last (SaturationAlgorithm.cpp:1447-1449).
// The engine skips its own units, not their simplified forms.
//
// Terms live off the heap, flattened as cnf_vg_flatten does: a
// constructor as CNF_VG_FUN | label and its arity, a variable as its
// number.  The lgg builds its terms, so they take TermSharing ids then
// (cnf_fdi_see).

typedef struct {
  u32 *tok;
  u32  n;
  u32  weight;
} CnfFdiTerm;

typedef struct {
  CnfFdiTerm *e;
  u32         n, cap;
} CnfFdiBucket;

typedef struct {
  const u32 *body;  // owned by dset
  u32       *sf;    // sF(X..), flattened
  u64        num;
} CnfFdiDef;

typedef struct {
  u32 la, ln, ra, rn;
} CnfFdiPair;

typedef struct CnfFdiS {
  u32           threshold;
  u32         (*fresh)(void *ctx, u32 arity);
  void         *ctx;
  CnfFdiBucket *b;      u32 nb;
  CnfFdiTerm   *dset;   u32 n_dset, cap_dset;   // _defined
  u32          *dtab;   u32 cap_dtab;           // its hash table: index + 1
  CnfFdiDef    *def;    u32 n_def, cap_def;     // _definitions
  u32          *tmp;    u32 n_tmp, cap_tmp;     // the offered term
  u32          *gen;    u32 n_gen, cap_gen;     // an lgg
  CnfFdiPair    pair[FOL_MAX_VAR];  u32 n_pair;
  Term         *stk;    u32 cap_stk;
  u8           *def_in; u32 cap_def_in;         // input clauses that are definitions
  u8            lost;
} CnfFdi;

fn void cnf_set_fdi(CnfState *s, u32 threshold, u32 (*fresh)(void *ctx, u32 arity), void *ctx) {
  if (s == NULL || threshold == 0u || fresh == NULL || s->vgen == NULL || s->fdi != NULL) {
    return;
  }
  CnfFdi *f = (CnfFdi *)calloc(1, sizeof(CnfFdi));
  if (f == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return;
  }
  f->threshold = threshold;
  f->fresh     = fresh;
  f->ctx       = ctx;
  s->fdi       = f;
}

fn void cnf_fdi_definition(CnfState *s, u32 id) {
  CnfFdi *f = s != NULL ? s->fdi : NULL;
  if (f == NULL) {
    return;
  }
  u32 cap = f->cap_def_in;
  if (!vt_grow((void **)&f->def_in, &f->cap_def_in, id + 1u, 1u)) {
    fol_lost(FOL_LOST_ALLOC);
    return;
  }
  memset(f->def_in + cap, 0, f->cap_def_in - cap);
  f->def_in[id] = 1u;
}

static void cnf_fdi_free(CnfState *s) {
  CnfFdi *f = s->fdi;
  if (f == NULL) {
    return;
  }
  for (u32 i = 0; i < f->nb; i++) {
    for (u32 k = 0; k < f->b[i].n; k++) {
      free(f->b[i].e[k].tok);
    }
    free(f->b[i].e);
  }
  for (u32 i = 0; i < f->n_dset; i++) {
    free(f->dset[i].tok);
  }
  for (u32 i = 0; i < f->n_def; i++) {
    free(f->def[i].sf);
  }
  free(f->b);
  free(f->def_in);
  free(f->dset);
  free(f->dtab);
  free(f->def);
  free(f->tmp);
  free(f->gen);
  free(f->stk);
  free(f);
  s->fdi = NULL;
}

static u8 cnf_fdi_push(u32 **x, u32 *n, u32 *cap, u32 w) {
  if (!vt_grow((void **)x, cap, *n + 1u, sizeof(u32))) {
    return 0u;
  }
  (*x)[(*n)++] = w;
  return 1u;
}

static u32 *cnf_fdi_dup(const u32 *x, u32 n) {
  u32 *d = (u32 *)malloc(sizeof(u32) * (n ? n : 1u));
  if (d != NULL) {
    memcpy(d, x, sizeof(u32) * n);
  }
  return d;
}

// t into f->tmp; its weight (Term::weight: one per symbol and variable).
static u8 cnf_fdi_flat(CnfFdi *f, Term t, u32 depth, u32 *weight) {
  if (term_tag(t) == TAG_FVR) {
    (*weight)++;
    return cnf_fdi_push(&f->tmp, &f->n_tmp, &f->cap_tmp, term_ext(t));
  }
  if (term_tag(t) != TAG_CTR || depth > 512u || f->n_tmp > (1u << 18)) {
    return 0u;
  }
  u32 n = term_ctr_n(t);
  (*weight)++;
  if (!cnf_fdi_push(&f->tmp, &f->n_tmp, &f->cap_tmp, CNF_VG_FUN | term_ext(t)) ||
      !cnf_fdi_push(&f->tmp, &f->n_tmp, &f->cap_tmp, n)) {
    return 0u;
  }
  for (u32 i = 0; i < n; i++) {
    if (!cnf_fdi_flat(f, term_ctr_at(t, i), depth + 1u, weight)) {
      return 0u;
    }
  }
  return 1u;
}

// cnf_vg_see over a flattened term from x[*at]: the same hashes, the
// same ids.
static void cnf_fdi_see(CnfVgen *vg, const u32 *x, u32 *at, u64 *h1, u64 *h2, u32 depth) {
  u32 w = x[(*at)++];
  if (!(w & CNF_VG_FUN)) {
    *h1 = cnf_vg_mix(0x1234567ull, w);
    *h2 = cnf_vg_mix(0x7654321ull, (u64)w * 31u);
    return;
  }
  u32 lab = w & ~CNF_VG_FUN, n = x[(*at)++];
  u64 a = cnf_vg_mix(0xABCDEFull, ((u64)lab << 8) ^ n);
  u64 b = cnf_vg_mix(0xFEDCBAull, ((u64)lab << 16) ^ (n * 7u));
  for (u32 i = 0; i < n; i++) {
    if (depth < 512u) {
      u64 c1, c2;
      cnf_fdi_see(vg, x, at, &c1, &c2, depth + 1u);
      a = cnf_vg_mix(a, c1);
      b = cnf_vg_mix(b ^ (u64)i, c2);
    } else {
      *at += cnf_vg_flat_len(x, ~0u, *at);
    }
  }
  *h1 = a;
  *h2 = b;
  cnf_vg_tid_put(vg, a, b);
}

static void cnf_fdi_see_term(CnfVgen *vg, const u32 *x) {
  u32 at = 0u;
  u64 h1, h2;
  cnf_fdi_see(vg, x, &at, &h1, &h2, 0u);
}

// The variable the lgg gives the disagreement pair (L[i..), R[j..)).
static u32 cnf_fdi_pair(CnfFdi *f, const u32 *L, u32 nl, u32 i, const u32 *R, u32 nr, u32 j,
                        u32 *li, u32 *rj) {
  u32 ln = cnf_vg_flat_len(L, nl, i), rn = cnf_vg_flat_len(R, nr, j);
  *li = ln;
  *rj = rn;
  for (u32 k = 0; k < f->n_pair; k++) {
    const CnfFdiPair *p = &f->pair[k];
    if (p->ln == ln && p->rn == rn && !memcmp(L + p->la, L + i, ln * sizeof(u32)) &&
        !memcmp(R + p->ra, R + j, rn * sizeof(u32))) {
      return k;
    }
  }
  if (f->n_pair == FOL_MAX_VAR) {
    return ~0u;
  }
  f->pair[f->n_pair] = (CnfFdiPair){ i, ln, j, rn };
  return f->n_pair++;
}

// lgg (DefinitionIntroduction.cpp:24-93) of the subterms at L[*i] and
// R[*j] onto f->gen: equal functors descend, any other pair is a variable.
static u8 cnf_fdi_lgg_at(CnfFdi *f, const u32 *L, u32 nl, u32 *i, const u32 *R, u32 nr, u32 *j) {
  if ((L[*i] & CNF_VG_FUN) && L[*i] == R[*j] && L[*i + 1u] == R[*j + 1u]) {
    u32 n = L[*i + 1u];
    if (!cnf_fdi_push(&f->gen, &f->n_gen, &f->cap_gen, L[*i]) ||
        !cnf_fdi_push(&f->gen, &f->n_gen, &f->cap_gen, n)) {
      return 0u;
    }
    *i += 2u;
    *j += 2u;
    for (u32 k = 0; k < n; k++) {
      if (!cnf_fdi_lgg_at(f, L, nl, i, R, nr, j)) {
        return 0u;
      }
    }
    return 1u;
  }
  u32 ln, rn;
  u32 v = cnf_fdi_pair(f, L, nl, *i, R, nr, *j, &ln, &rn);
  if (v == ~0u || !cnf_fdi_push(&f->gen, &f->n_gen, &f->cap_gen, v)) {
    return 0u;
  }
  *i += ln;
  *j += rn;
  return 1u;
}

// Term::allArgumentsAreVariables and getDistinctVars() == arity.
static u8 cnf_fdi_flat_shape(const u32 *x) {
  u32 n = x[1];
  for (u32 k = 0; k < n; k++) {
    u32 v = x[2u + k];
    if (v & CNF_VG_FUN) {
      return 0u;
    }
    for (u32 m = 0; m < k; m++) {
      if (x[2u + m] == v) {
        return 0u;
      }
    }
  }
  return 1u;
}

static u64 cnf_fdi_hash(const u32 *x, u32 n) {
  u64 h = 0x9E3779B97F4A7C15ull ^ n;
  for (u32 k = 0; k < n; k++) {
    h = cnf_vg_mix(h, x[k]);
  }
  return h;
}

// _defined.insert(t): 0 when t is in already.
static u8 cnf_fdi_define_once(CnfFdi *f, const u32 *x, u32 n) {
  if ((f->n_dset + 1u) * 2u > f->cap_dtab) {
    u32  nc = f->cap_dtab ? f->cap_dtab * 2u : 256u;
    u32 *t = (u32 *)calloc(nc, sizeof(u32));
    if (t == NULL) {
      return 0u;
    }
    for (u32 i = 0; i < f->n_dset; i++) {
      u32 h = (u32)cnf_fdi_hash(f->dset[i].tok, f->dset[i].n) & (nc - 1u);
      while (t[h] != 0u) {
        h = (h + 1u) & (nc - 1u);
      }
      t[h] = i + 1u;
    }
    free(f->dtab);
    f->dtab = t;
    f->cap_dtab = nc;
  }
  u32 h = (u32)cnf_fdi_hash(x, n) & (f->cap_dtab - 1u);
  while (f->dtab[h] != 0u) {
    const CnfFdiTerm *d = &f->dset[f->dtab[h] - 1u];
    if (d->n == n && !memcmp(d->tok, x, n * sizeof(u32))) {
      return 0u;
    }
    h = (h + 1u) & (f->cap_dtab - 1u);
  }
  u32 *copy = cnf_fdi_dup(x, n);
  if (copy == NULL ||
      !vt_grow((void **)&f->dset, &f->cap_dset, f->n_dset + 1u, sizeof(CnfFdiTerm))) {
    free(copy);
    return 0u;
  }
  f->dset[f->n_dset] = (CnfFdiTerm){ copy, n, 0u };
  f->dtab[h] = ++f->n_dset;
  return 1u;
}

// Lib/Hash.hpp hashes the variable's four bytes with FNV-1a, then
// uses the variable itself as the second hash.
static u8 cnf_fdi_insert(u32 *tab, u32 cap, u32 key) {
  u32 hash = 2166136261u;
  for (u32 b = 0; b < 4u; b++) {
    hash = (hash ^ ((key >> (8u * b)) & 255u)) * 16777619u;
  }
  u32 pos = hash % cap, step = key % cap;
  while (tab[pos] != ~0u) {
    if (tab[pos] == key) {
      return 0u;
    }
    pos = (pos + (step ? step : 1u)) % cap;
  }
  tab[pos] = key;
  return 1u;
}

// SortHelper::collectVariableSorts sees the leaves in reverse order.
// Lib/DHMap.hpp grows even on a duplicate insertion into a full table.
static u32 cnf_fdi_variables(const u32 *x, u32 n, u32 *out) {
  static const u32 cap[] = { 0u, 7u, 13u, 31u, 61u, 127u, 251u, 509u };
  static const u32 max[] = { 0u, 4u, 9u, 21u, 42u, 88u, 175u, 356u };
  u32 tab[509], old[509];
  u32 ci = 0u, size = 0u;
  for (u32 i = n; i-- > 1u;) {
    // Each function is followed by its arity. All other words are variables.
    if ((x[i] | x[i - 1u]) & CNF_VG_FUN) {
      continue;
    }
    if (size >= max[ci]) {
      if (ci + 1u >= sizeof cap / sizeof cap[0]) {
        return ~0u;
      }
      u32 before = cap[ci++];
      memcpy(old, tab, before * sizeof(u32));
      memset(tab, 0xff, cap[ci] * sizeof(u32));
      for (u32 k = 0; k < before; k++) {
        if (old[k] != ~0u) {
          cnf_fdi_insert(tab, cap[ci], old[k]);
        }
      }
    }
    size += cnf_fdi_insert(tab, cap[ci], x[i]);
    if (size > FOL_MAX_VAR) {
      return ~0u;
    }
  }
  u32 m = 0u;
  for (u32 k = 0; k < cap[ci]; k++) {
    if (tab[k] != ~0u) {
      out[m++] = tab[k];
    }
  }
  return m;
}

// introduceDefinitionFor (DefinitionIntroduction.cpp:97-143).
static void cnf_fdi_introduce(CnfState *s, CnfFdi *f, const u32 *x, u32 n) {
  if (!cnf_fdi_define_once(f, x, n)) {
    return;
  }
  u32 vars[FOL_MAX_VAR];
  u32 nv = cnf_fdi_variables(x, n, vars);
  if (nv == ~0u) {
    return;
  }
  u32 lab = f->fresh(f->ctx, nv);
  if (lab == 0u) {
    return;
  }
  u32 *sf = (u32 *)malloc(sizeof(u32) * (nv + 2u));
  if (sf == NULL ||
      !vt_grow((void **)&f->def, &f->cap_def, f->n_def + 1u, sizeof(CnfFdiDef))) {
    free(sf);
    fol_lost(FOL_LOST_ALLOC);
    return;
  }
  sf[0] = CNF_VG_FUN | lab;
  sf[1] = nv;
  memcpy(sf + 2, vars, nv * sizeof(u32));
  cnf_fdi_see_term(s->vgen, sf);
  const u32 *body = f->dset[f->n_dset - 1u].tok;
  f->def[f->n_def++] = (CnfFdiDef){ body, sf, cnf_vg_built(s->vgen) };
}

// DefinitionIntroduction::process(Term*) (:145-171) for f->tmp.
static void cnf_fdi_term(CnfState *s, CnfFdi *f, u32 weight) {
  u32 lab = f->tmp[0] & ~CNF_VG_FUN;
  if (lab >= f->nb) {
    u32 old = f->nb;
    if (!vt_grow((void **)&f->b, &f->nb, lab + 1u, sizeof(CnfFdiBucket))) {
      fol_lost(FOL_LOST_ALLOC);
      return;
    }
    memset(f->b + old, 0, sizeof(CnfFdiBucket) * (f->nb - old));
  }
  CnfFdiBucket *b = &f->b[lab];
  for (u32 k = 0; k < b->n; k++) {
    if ((k & 255u) == 255u && cnf_wall_fired()) {
      return;
    }
    CnfFdiTerm *e = &b->e[k];
    if (e->tok[1] != f->tmp[1]) {
      continue;
    }
    if (e->n != f->n_tmp || memcmp(e->tok, f->tmp, e->n * sizeof(u32)) != 0) {
      f->n_gen = 0u;
      f->n_pair = 0u;
      u32 i = 0u, j = 0u;
      if (!cnf_fdi_lgg_at(f, e->tok, e->n, &i, f->tmp, f->n_tmp, &j)) {
        f->lost = 1u;
        return;
      }
      cnf_fdi_see_term(s->vgen, f->gen);
      if (cnf_fdi_flat_shape(f->gen)) {
        continue;
      }
      // A generalisation replaces subtrees by single variables, so it fits.
      memcpy(e->tok, f->gen, f->n_gen * sizeof(u32));
      e->n = f->n_gen;
    }
    e->weight += weight;
    if (e->weight > f->threshold) {
      cnf_fdi_introduce(s, f, e->tok, e->n);
      free(e->tok);
      b->e[k] = b->e[--b->n];
    }
    return;
  }
  u32 *t = cnf_fdi_dup(f->tmp, f->n_tmp);
  if (t == NULL || !vt_grow((void **)&b->e, &b->cap, b->n + 1u, sizeof(CnfFdiTerm))) {
    free(t);
    fol_lost(FOL_LOST_ALLOC);
    return;
  }
  b->e[b->n++] = (CnfFdiTerm){ t, f->n_tmp, weight };
}

// DefinitionIntroduction::process(Clause*) (:173-190) for stored clause id.
static void cnf_fdi_passive(CnfState *s, u32 id) {
  CnfFdi *f = s->fdi;
  if (f == NULL || s->clauses[id] == NULL || (id < f->cap_def_in && f->def_in[id])) {
    return;
  }
  const FolClause *c = s->clauses[id];
  u32 walked = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    Term at = c->lits[i].atom;
    if (term_tag(at) != TAG_CTR) {
      continue;
    }
    u32 sp = 0u;
    for (u32 k = 0; k < term_ctr_n(at); k++) {
      Term a = term_ctr_at(at, k);
      if (term_tag(a) == TAG_CTR) {
        if (!vt_grow((void **)&f->stk, &f->cap_stk, sp + 1u, sizeof(Term))) {
          fol_lost(FOL_LOST_ALLOC);
          return;
        }
        f->stk[sp++] = a;
      }
    }
    while (sp > 0u) {
      if ((++walked & 255u) == 0u && cnf_wall_fired()) {
        return;
      }
      Term t = f->stk[--sp];
      u32  n = term_ctr_n(t);
      u8   flat = 1u;
      for (u32 k = 0; k < n; k++) {
        Term a = term_ctr_at(t, k);
        if (term_tag(a) == TAG_CTR) {
          flat = 0u;
          if (!vt_grow((void **)&f->stk, &f->cap_stk, sp + 1u, sizeof(Term))) {
            fol_lost(FOL_LOST_ALLOC);
            return;
          }
          f->stk[sp++] = a;
        } else if (term_tag(a) != TAG_FVR) {
          flat = 0u;
        }
        for (u32 m = 0; flat && m < k; m++) {
          flat = term_ext(term_ctr_at(t, m)) != term_ext(a);
        }
      }
      if (flat) {
        continue;
      }
      u32 weight = 0u;
      f->n_tmp = 0u;
      if (cnf_fdi_flat(f, t, 0u, &weight)) {
        cnf_fdi_term(s, f, weight);
      }
    }
  }
  if (f->lost) {
    f->lost = 0u;
    fol_lost(FOL_LOST_VGEN);
  }
}

// One of the engine's own units, stored as built.
static u8 cnf_fdi_own(const CnfState *s, const FolClause *c, FolInference rule) {
  const CnfVgen *vg = s->vgen;
  return rule == FOL_INF_FDEF && vg != NULL && vg->turning && !vg->cur_e.rw &&
         !cnf_vg_replaced(vg, c);
}

// A stored clause enters the passive set, unless it waits for its entry
// turn (cnf_vgen_entry) or only records a proof step.
static void cnf_fdi_on_add(CnfState *s, u32 id, u8 own) {
  if (s->fdi == NULL || own || s->fdi_hold || !s->vgen->entered) {
    return;
  }
  cnf_fdi_passive(s, id);
}

static Term cnf_fdi_build(const u32 *x, u32 *at) {
  u32 w = x[(*at)++];
  if (!(w & CNF_VG_FUN)) {
    return term_new_fvr(w);
  }
  u32   n = x[(*at)++];
  Term  buf[64];
  Term *a = cnf_vg_args(buf, n);
  if (a == NULL) {
    return 0;
  }
  for (u32 i = 0; i < n; i++) {
    a[i] = cnf_fdi_build(x, at);
    if (a[i] == 0) {
      cnf_vg_args_free(a, buf);
      return 0;
    }
  }
  Term t = term_new_ctr(w & ~CNF_VG_FUN, a, n);
  cnf_vg_args_free(a, buf);
  return t;
}

// generateClauses (DefinitionIntroduction.hpp:41-43): the units built
// since the last given clause join its conclusions, in the order built.
static void cnf_fdi_generate(CnfState *s) {
  CnfFdi  *f = s->fdi;
  CnfVgen *vg = s->vgen;
  for (u32 i = 0; i < f->n_def; i++) {
    CnfFdiDef *d = &f->def[i];
    CnfVgMark  m = cnf_vg_mark(s);
    u32        at = 0u, as = 0u;
    Term       t = cnf_fdi_build(d->body, &at);
    Term       sf = cnf_fdi_build(d->sf, &as);
    FolClause *r = fol_clause_new(1u);
    if (r == NULL || t == 0 || sf == 0) {
      fol_clause_free(r);
      fol_lost(FOL_LOST_ALLOC);
      cnf_reclaim(m.mark, m.gc, m.kbo);
      continue;
    }
    r->lits[0].atom = cnf_vg_eq_atom(vg, sf, t);
    r->lits[0].sign = 0u;
    cnf_vg_emit_num(s, r, FOL_INF_FDEF, FOL_NO_PARENT, FOL_NO_PARENT, m, d->num);
  }
  for (u32 i = 0; i < f->n_def; i++) {
    free(f->def[i].sf);
  }
  f->n_def = 0u;
}
