// Vampire Inferences/InnerRewriting.cpp. The retained disequality makes
// the two terms equal whenever the other literals matter. Their variables
// belong to this clause, so matching a more general term would be unsound.
static FolClause *cnf_irw_once(CnfState *s, const FolClause *c, u8 *taut) {
  *taut = 0u;
  if (!s->irw || c == NULL || c->n_lits < 2u || !cnf_has_ordering(s) ||
      g_fol_tyeq_hi > g_fol_tyeq_lo || fol_arith_on()) {
    return NULL;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit pivot = c->lits[i];
    if (!pivot.sign || !fol_atom_is_eq(pivot.atom) || term_ext(pivot.atom) != FOL_LAB_EQ) {
      continue;
    }
    Term a = term_ctr_at(pivot.atom, 0u), b = term_ctr_at(pivot.atom, 1u);
    KboCmp cmp = cnf_compare(s, a, b);
    if (cmp != KBO_GT && cmp != KBO_LT) {
      continue;
    }
    Term lhs = cmp == KBO_GT ? a : b;
    Term rhs = cmp == KBO_GT ? b : a;
    FolClause *d = NULL;
    u64 mark = HEAP_NEXT, gc = gc_count(), calls = cnf_kbo_call_count();
    for (u32 j = 0u; j < c->n_lits; j++) {
      if (j == i) {
        continue;
      }
      FolLit lit = c->lits[j];
      Term atom = cnf_late_tick() ? 0 : cnf_replace_exact(lit.atom, lhs, rhs, 0u);
      if (atom == 0) {
        goto discard;
      }
      if (atom == lit.atom) {
        continue;
      }
      if (!lit.sign && fol_atom_is_eq(atom) && kbo_eq(term_ctr_at(atom, 0u), term_ctr_at(atom, 1u))) {
        *taut = 1u;
        goto discard;
      }
      if (d == NULL) {
        d = fol_clause_new(c->n_lits);
        if (d == NULL) {
          goto discard;
        }
        memcpy(d->lits, c->lits, c->n_lits * sizeof(FolLit));
      }
      d->lits[j].atom = atom;
    }
    if (d != NULL) {
      return d;
    }
    continue;
discard:
    fol_clause_free(d);
    cnf_reclaim(mark, gc, calls);
    return NULL;
  }
  return NULL;
}

// Store one parent per rewrite. Never retire a source before the new
// record exists. The pivot survives, so removing newly trivial negative
// equalities cannot yield an empty clause.
static u8 cnf_irw_finish(CnfState *s, u32 *pid, FolClause *d, u8 taut) {
  FolInference rule = FOL_INF_IRW;
  u32 steps = 0u;
  while (d != NULL || taut) {
    u32 id = *pid;
    if (taut || cnf_tautology(s, d)) {
      fol_clause_free(d);
      cnf_retire(s, id);
      return 1u;
    }
    fol_clause_canon_vars(d);
    fol_clause_dedup(d);
    i32 next = cnf_add_aged(s, d, rule, id, FOL_NO_PARENT, id);
    if (next < 0) {
      fol_clause_free(d);
      return 0u;
    }
    u32 rid = (u32)next;
    s->cpicked[rid] = s->cpicked[id];
    cnf_trace_new(s, d, rule, id, FOL_NO_PARENT, rid);
    cnf_retire(s, id);
    cnf_retired_by(s, id, rid, FOL_NO_PARENT);
    *pid = rid;
    steps += rule == FOL_INF_IRW;
    u32 ti = cnf_find_trivial_ineq(d);
    if (ti != FOL_MAX_LITS && d->n_lits > 1u) {
      rule = FOL_INF_REFLEX;
      d = cnf_drop_lit_copy(d, ti);
    } else if (steps < CNF_DEMOD_BUDGET) {
      rule = FOL_INF_IRW;
      d = cnf_irw_once(s, d, &taut);
    } else {
      break;
    }
  }
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  return 0u;
}

static u8 cnf_irw_selected(CnfState *s, u32 *pid) {
  u32 id = *pid;
  if (s->status != ATP_RUNNING || s->clauses[id] == NULL || s->cguard[id] ||
      (s->cindexed[id] & 2u) || s->cstale[id] || !cnf_is_active(s, id)) {
    return 0u;
  }
  u8 taut;
  FolClause *d = cnf_irw_once(s, s->clauses[id], &taut);
  return cnf_irw_finish(s, pid, d, taut);
}

// -2 leaves the normal store path untouched. Input maps need the original
// ID even when AVATAR splits the last replacement into components.
static i32 cnf_irw_admit(CnfState *s, FolClause *c, FolInference rule,
                         u32 parent_a, u32 parent_b, u8 goal) {
  u8 taut;
  FolClause *d = cnf_irw_once(s, c, &taut);
  if (d == NULL && !taut) {
    if (g_cnf_late) {
      s->status = ATP_ABORTED;
      g_cnf_age_of = FOL_NO_PARENT;
      return -1;
    }
    return -2;
  }
  s->goal_next = goal;
  i32 orig = cnf_add_clause_traced(s, c, rule, parent_a, parent_b);
  s->goal_next = 0u;
  if (orig < 0) {
    fol_clause_free(d);
    return -1;
  }
  u32 id = (u32)orig;
  if (!cnf_irw_finish(s, &id, d, taut) && s->avatar_on && !s->sac) {
    cnf_given_split(s, id);
  }
  return orig;
}
