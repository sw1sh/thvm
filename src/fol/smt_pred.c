// Opposite instances of a predicate that agree everywhere but one
// argument imply a disequality. Record the equality lemma and both
// resolutions only when arithmetic actually needs that disequality.
static i32 cnf_smt_pred_proof(CnfState *s, u32 pos, u32 neg, FolLit neq) {
  FolLit lemma[] = {{.atom = s->clauses[pos]->lits[0].atom, .sign = 1u},
                    {.atom = s->clauses[neg]->lits[0].atom}, neq};
  u32 parents[] = {FOL_NO_PARENT, pos, neg};
  i32 prev = -1;
  for (u32 i = 0u; i < 3u; i++) {
    FolClause *c = fol_clause_new(3u - i);
    if (!c) {
      return -1;
    }
    memcpy(c->lits, lemma + i, (3u - i) * sizeof(FolLit));
    prev = cnf_add_clause_traced(s, c, i ? FOL_INF_RESOLVE : FOL_INF_CC,
                                 i ? (u32)prev : FOL_NO_PARENT, parents[i]);
    if (prev < 0) {
      fol_clause_free(c);
      return -1;
    }
    s->cpicked[prev] = 1u;
  }
  return prev;
}

static int cnf_smt_pred_diff(Term a, Term b) {
  if (term_ext(a) != term_ext(b) || term_ctr_n(a) != term_ctr_n(b)) {
    return -1;
  }
  int mismatch = -1;
  for (u32 i = 0; i < term_ctr_n(a); i++) {
    if (!term_eq_struct(term_ctr_at(a, i), term_ctr_at(b, i))) {
      if (mismatch >= 0) {
        return -1;
      }
      mismatch = (int)i;
    }
  }
  return mismatch;
}

static void cnf_smt_pred(CnfState *s, const u32 *predicates, u32 np, const u32 *rows, u32 n) {
  FolLit lits[CNF_AR_CAND];
  u32 ids[CNF_AR_CAND], core[64];
  for (u32 i = 0u; i < n; i++) {
    ids[i + 1u] = rows[i];
    lits[i + 1u] = s->clauses[rows[i]]->lits[0];
  }
  u32 attempts = 0u;
  for (u32 i = 0u; i < np; i++) {
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    u32 pos = predicates[i];
    FolLit a = s->clauses[pos]->lits[0];
    if (a.sign) {
      continue;
    }
    for (u32 j = 0u; j < np; j++) {
      u32 neg = predicates[j];
      FolLit b = s->clauses[neg]->lits[0];
      int diff = b.sign ? cnf_smt_pred_diff(a.atom, b.atom) : -1;
      if (diff < 0) {
        continue;
      }
      if (++attempts > CNF_SMT_FOCUS) {
        return;
      }
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      Term args[] = {term_ctr_at(a.atom, diff), term_ctr_at(b.atom, diff)};
      lits[0] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, args, 2u), .sign = 1u};
      u32 k = fol_arith_refute(lits, n + 1u, core);
      u8 used = 0u;
      for (u32 m = 0u; m < k; m++) {
        used |= core[m] == 0u;
      }
      if (!used) {
        cnf_reclaim(mark, gc_snap, kbo_snap);
        if (k) {
          cnf_arith_close(s, lits, ids, core, k, 1u);
          return;
        }
        continue;
      }
      i32 id = cnf_smt_pred_proof(s, pos, neg, lits[0]);
      if (id >= 0) {
        ids[0] = (u32)id;
        cnf_arith_close(s, lits, ids, core, k, 1u);
      }
      return;
    }
  }
}
