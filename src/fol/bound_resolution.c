typedef struct {
  Term        term;
  fol_ar_i128 endpoint;
  u8          lower;
} CnfIntBound;

static u8 cnf_int_bound(FolLit lit, CnfIntBound *out) {
  const FolArSym *op = fol_ar_sym_of(lit.atom);
  if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_LESS || op->s != FOL_AR_INT) {
    return 0u;
  }
  for (u32 j = 0u; j < 2u; j++) {
    const FolArNum *n = fol_ar_num_of(term_ctr_at(lit.atom, j));
    if (!n || n->s != FOL_AR_INT || n->d != 1) {
      continue;
    }
    out->term = term_ctr_at(lit.atom, 1u - j);
    out->lower = j == lit.sign;
    fol_ar_i128 delta = lit.sign ? 0 : (out->lower ? 1 : -1);
    return !fol_ar_sym_of(out->term) && !__builtin_add_overflow(n->n, delta, &out->endpoint);
  }
  return 0u;
}

// For U(t) and G(X) | A(X), an integer conflict between U(t) and
// G(t) proves ~G(t). Keep both resolutions and their assumptions.
static void cnf_bound_resolve(CnfState *s, u32 schema, u32 pivot, u32 unit, Term at) {
  FolLit from = s->clauses[unit]->lits[0];
  FolLit guard = s->clauses[schema]->lits[pivot];
  Term args[] = {term_ctr_at(guard.atom, 0u), term_ctr_at(guard.atom, 1u)};
  args[term_tag(args[0]) == TAG_FVR ? 0 : 1] = at;
  guard.atom = term_new_ctr(term_ext(guard.atom), args, 2u);
  if (term_eq_struct(from.atom, guard.atom)) {
    return;
  }
  from.sign ^= 1u;
  guard.sign ^= 1u;
  FolClause *lemma = fol_clause_new(2u);
  if (!lemma) {
    return;
  }
  lemma->lits[0] = from;
  lemma->lits[1] = guard;
  i32 id = cnf_add_clause_traced(s, lemma, FOL_INF_ARITH, FOL_NO_PARENT, FOL_NO_PARENT);
  if (id < 0) {
    fol_clause_free(lemma);
    return;
  }
  s->cpicked[id] = 1u;
  FolClause *bound = fol_clause_new(1u);
  if (!bound) {
    return;
  }
  bound->lits[0] = guard;
  i32 mid = cnf_add_clause_traced(s, bound, FOL_INF_RESOLVE, (u32)id, unit);
  if (mid < 0) {
    fol_clause_free(bound);
    return;
  }
  s->cpicked[mid] = 1u;
  FolClause *result = fol_resolve(s->clauses[schema], pivot, bound, 0u);
  cnf_consider(s, result, FOL_INF_RESOLVE, schema, (u32)mid);
}

static u8 cnf_real_less(FolLit lit) {
  const FolArSym *op = fol_ar_sym_of(lit.atom);
  return op && op->kind == FOL_AR_K_OP && op->op == FOL_AR_LESS &&
         op->s == FOL_AR_REAL && term_ctr_n(lit.atom) == 2u;
}

// In ~(a<X) | b<X | C, instantiating X with b removes the strict
// self-comparison. Reflect the argument positions for an upper bound.
static FolClause *cnf_real_endpoint(const FolClause *c) {
  if (c->n_lits < 2u || c->n_lits > 32u) {
    return NULL;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit pivot = c->lits[i];
    if (pivot.sign || !cnf_real_less(pivot)) {
      continue;
    }
    for (u32 side = 0u; side < 2u; side++) {
      Term x = term_ctr_at(pivot.atom, side);
      Term b = term_ctr_at(pivot.atom, 1u - side);
      if (term_tag(x) != TAG_FVR || fol_ar_occurs(b, x, 0u)) {
        continue;
      }
      u32 partner = FOL_NO_PARENT;
      for (u32 j = 0u; j < c->n_lits; j++) {
        FolLit lit = c->lits[j];
        if (j == i || !fol_ar_occurs(lit.atom, x, 0u)) {
          continue;
        }
        if (partner != FOL_NO_PARENT || !lit.sign || !cnf_real_less(lit) ||
            !term_eq_struct(term_ctr_at(lit.atom, side), x) ||
            fol_ar_occurs(term_ctr_at(lit.atom, 1u - side), x, 0u)) {
          partner = FOL_NO_PARENT;
          break;
        }
        partner = j;
      }
      if (partner == FOL_NO_PARENT) {
        continue;
      }
      FolClause *out = fol_clause_new(c->n_lits - 1u);
      if (!out) {
        return NULL;
      }
      for (u32 j = 0u, k = 0u; j < c->n_lits; j++) {
        if (j == i) {
          continue;
        }
        FolLit lit = c->lits[j];
        if (j == partner) {
          Term args[] = {term_ctr_at(lit.atom, 0u), term_ctr_at(lit.atom, 1u)};
          args[side] = b;
          lit.atom = term_new_ctr(term_ext(lit.atom), args, 2u);
        }
        out->lits[k++] = lit;
      }
      return out;
    }
  }
  return NULL;
}

#include "real_scale.c"

static void cnf_gen_bound_resolution(CnfState *s, u32 given) {
  if (s->bound_res == 3u) {
    u32 before = s->n;
    u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
    cnf_real_scale(s, given);
    cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
    return;
  }
  if (s->bound_res == 2u) {
    if (g_fol_ar_hooks.real_only && cnf_uwa_live(s, given) && s->cnvars[given] &&
        (!s->sos_on || s->cgoal[given])) {
      u32 before = s->n;
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      FolClause *out = cnf_real_endpoint(s->clauses[given]);
      cnf_consider(s, out, FOL_INF_THI, given, FOL_NO_PARENT);
      cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
    }
    return;
  }
  if (s->no_br || !g_fol_ar_hooks.integer_only || g_fol_tyeq_hi > g_fol_tyeq_lo ||
      !cnf_uwa_live(s, given)) {
    return;
  }
  u8 ground = !s->cnvars[given];
  if (s->clauses[given]->n_lits != (ground ? 1u : 2u) || s->cnvars[given] > 1u) {
    return;
  }
  u32 budget = CNF_SMT_FOCUS;
  u32 start = s->n_active > CNF_AR_CAND ? s->n_active - CNF_AR_CAND : 0u;
  for (u32 j = s->n_active; j-- > start && budget && cnf_uwa_live(s, given);) {
    u32 p = s->active[j];
    if (p == given || !cnf_uwa_live(s, p) || (s->sos_on && !s->cgoal[p] && !s->cgoal[given])) {
      continue;
    }
    u32 schema = ground ? p : given, unit = ground ? given : p;
    CnfIntBound a;
    if (s->cnvars[schema] != 1u || s->clauses[schema]->n_lits != 2u ||
        s->cnvars[unit] || s->clauses[unit]->n_lits != 1u ||
        !cnf_int_bound(s->clauses[unit]->lits[0], &a)) {
      continue;
    }
    for (u32 i = 0; i < 2u && budget && cnf_uwa_live(s, p) && cnf_uwa_live(s, given); i++) {
      CnfIntBound b;
      if (!cnf_int_bound(s->clauses[schema]->lits[i], &b) || term_tag(b.term) != TAG_FVR ||
          a.lower == b.lower || (a.lower ? a.endpoint <= b.endpoint : a.endpoint >= b.endpoint)) {
        continue;
      }
      u32 before = s->n;
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      cnf_bound_resolve(s, schema, i, unit, a.term);
      cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
      budget--;
    }
  }
}
