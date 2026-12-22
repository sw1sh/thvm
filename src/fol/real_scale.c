// A bound k*A < t + k*B suggests t/k as a tolerance for A - B.
// Only the choice of instance uses that pattern. The new fact follows
// from positivity of t and k alone.
static const FolArNum *cnf_real_factor(Term product) {
  const FolArSym *op = fol_ar_sym_of(product);
  if (!op && term_tag(product) == TAG_CTR) {
    static const FolArNum one = {FOL_AR_REAL, 1, 1};
    return &one;
  }
  if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_PROD ||
      op->s != FOL_AR_REAL || term_ctr_n(product) != 2u) {
    return NULL;
  }
  const FolArNum *k = fol_ar_num_of(term_ctr_at(product, 0u));
  return k && k->s == FOL_AR_REAL && k->n > 0 && k->n != k->d ? k : NULL;
}

static const FolArNum *cnf_real_ratio(FolLit lit, Term t) {
  if (!cnf_real_less(lit)) {
    return NULL;
  }
  for (u32 side = 0u; side < 2u; side++) {
    Term sum = term_ctr_at(lit.atom, side);
    const FolArSym *op = fol_ar_sym_of(sum);
    if (!op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_SUM ||
        op->s != FOL_AR_REAL || term_ctr_n(sum) != 2u) {
      continue;
    }
    const FolArNum *a = cnf_real_factor(term_ctr_at(lit.atom, 1u - side));
    for (u32 i = 0u; a && i < 2u; i++) {
      if (term_eq_struct(term_ctr_at(sum, i), t)) {
        const FolArNum *b = cnf_real_factor(term_ctr_at(sum, 1u - i));
        if (b && fol_ar_num_same(a, b)) {
          return a;
        }
      }
    }
  }
  return NULL;
}

static u8 cnf_real_input(const CnfState *s, u32 id) {
  return s->clauses[id] && !s->cstale[id] && !s->cassume[id] &&
         s->trace[id].rule == FOL_INF_INPUT && s->clauses[id]->n_lits <= 8u;
}

typedef struct {
  FolClause *clause;
  u32        id;
} CnfRealInstance;

// Resolve a positive ground unit against a bare positivity guard.
// Retain partial instances and ground units for one more join.
static u32 cnf_real_instances(CnfState *s, u32 end, CnfRealInstance unit, u8 goal,
                              CnfRealInstance *keep, u32 *budget) {
  u32 n = 0u;
  Term zero = term_ctr_at(unit.clause->lits[0].atom, 0u);
  for (u32 i = 0u; i < end && *budget && s->status == ATP_RUNNING && !cnf_late_tick(); i++) {
    if (!cnf_real_input(s, i) || !!cnf_goal(s, i) != goal || !s->cnvars[i]) {
      continue;
    }
    const FolClause *c = s->clauses[i];
    for (u32 j = 0u; j < c->n_lits; j++) {
      FolLit lit = c->lits[j];
      if (!lit.sign || !cnf_real_less(lit) || !term_eq_struct(term_ctr_at(lit.atom, 0u), zero) ||
          term_tag(term_ctr_at(lit.atom, 1u)) != TAG_FVR) {
        continue;
      }
      (*budget)--;
      FolClause *d = fol_resolve(c, j, unit.clause, 0u);
      if (!d) {
        break;
      }
      u8 ground = 1u;
      for (u32 k = 0u; k < d->n_lits; k++) {
        ground &= cnf_term_is_ground(d->lits[k].atom, 0u);
      }
      if (ground && d->n_lits != 1u) {
        cnf_consider(s, d, FOL_INF_RESOLVE, i, unit.id);
      } else {
        i32 id = cnf_urr_parent(s, d, FOL_INF_RESOLVE, i, unit.id);
        if (id < 0) {
          fol_clause_free(d);
        } else {
          keep[n++] = (CnfRealInstance){d, (u32)id};
        }
      }
      break;
    }
  }
  return n;
}

static void cnf_real_chain(CnfState *s, u32 end, CnfRealInstance seed) {
  CnfRealInstance left[CNF_SMT_FOCUS], right[CNF_SMT_FOCUS];
  u32 budget = CNF_SMT_FOCUS;
  u32 nl = cnf_real_instances(s, end, seed, 0u, left, &budget);
  u32 nr = 0u;
  budget = CNF_SMT_FOCUS;
  for (u32 i = 0u; i < nl && budget && s->status == ATP_RUNNING; i++) {
    const FolClause *c = left[i].clause;
    if (c->n_lits == 1u && !c->lits[0].sign && cnf_real_less(c->lits[0]) &&
        cnf_term_is_ground(c->lits[0].atom, 0u) &&
        term_eq_struct(term_ctr_at(c->lits[0].atom, 0u),
                       term_ctr_at(seed.clause->lits[0].atom, 0u))) {
      nr += cnf_real_instances(s, end, left[i], 1u, right + nr, &budget);
    }
  }
  budget = CNF_SMT_FOCUS;
  for (u32 i = 0u; i < nr && budget && s->status == ATP_RUNNING; i++) {
    const FolClause *u = right[i].clause;
    if (u->n_lits != 1u || !cnf_term_is_ground(u->lits[0].atom, 0u)) {
      continue;
    }
    for (u32 j = 0u; j < nl && budget && s->status == ATP_RUNNING; j++) {
      const FolClause *c = left[j].clause;
      for (u32 k = 0u; k < c->n_lits && budget && s->status == ATP_RUNNING && !cnf_late_tick(); k++) {
        FolClause *d = fol_resolve(c, k, u, 0u);
        if (d) {
          cnf_consider(s, d, FOL_INF_RESOLVE, left[j].id, right[i].id);
          budget--;
        }
      }
    }
  }
  for (u32 i = 0u; i < nl; i++) {
    fol_clause_free(left[i].clause);
  }
  for (u32 i = 0u; i < nr; i++) {
    fol_clause_free(right[i].clause);
  }
}

static void cnf_real_scale(CnfState *s, u32 given) {
  if (!g_fol_ar_hooks.real_only || s->no_br || !cnf_uwa_live(s, given) ||
      !cnf_real_input(s, given) || !cnf_goal(s, given) || s->cnvars[given] ||
      s->clauses[given]->n_lits != 1u) {
    return;
  }
  FolLit from = s->clauses[given]->lits[0];
  if (from.sign || !cnf_real_less(from)) {
    return;
  }
  Term zero = term_ctr_at(from.atom, 0u), t = term_ctr_at(from.atom, 1u);
  const FolArNum *z = fol_ar_num_of(zero);
  if (!z || z->s != FOL_AR_REAL || z->n || fol_ar_num_of(t)) {
    return;
  }
  u32 end = s->n < CNF_AR_CAND ? s->n : CNF_AR_CAND;
  for (u32 i = 0u; i < end && !cnf_late_tick(); i++) {
    if (!cnf_real_input(s, i) || !cnf_goal(s, i)) {
      continue;
    }
    const FolClause *c = s->clauses[i];
    for (u32 j = 0u; j < c->n_lits; j++) {
      const FolArNum *factor = cnf_real_ratio(c->lits[j], t);
      if (!factor) {
        continue;
      }
      if (factor->n == factor->d) {
        cnf_real_chain(s, end, (CnfRealInstance){s->clauses[given], given});
        return;
      }
      FolArNum inverse = {FOL_AR_REAL, factor->d, factor->n};
      Term scaled = fol_ar_app(FOL_AR_PROD, FOL_AR_REAL, fol_ar_num_term(&inverse), t);
      Term atom = fol_ar_app(FOL_AR_LESS, FOL_AR_REAL, zero, scaled);
      if (!atom) {
        return;
      }
      FolLit lits[] = {{from.atom, 1u}, {atom, 0u}};
      FolClause lemma = {lits, 2u}, seed = {lits + 1, 1u};
      i32 id = cnf_urr_parent(s, &lemma, FOL_INF_ARITH, FOL_NO_PARENT, FOL_NO_PARENT);
      if (id >= 0) {
        i32 mid = cnf_urr_parent(s, &seed, FOL_INF_RESOLVE, (u32)id, given);
        if (mid >= 0) {
          cnf_real_chain(s, end, (CnfRealInstance){&seed, (u32)mid});
        }
      }
      return;
    }
  }
}
