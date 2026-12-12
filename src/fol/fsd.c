// Both directions share the same inference (Inferences/ForwardSubsumptionDemodulation.cpp
// and Inferences/BackwardSubsumptionDemodulation.cpp).
// From C | l=r and Cθ | L[lθ] | D derive Cθ | L[rθ] | D. Both the rewrite
// site and the literal proving redundancy must be outside the matched Cθ.
typedef struct {
  CnfState        *s;
  const FolClause *target;
  const FolClause *side;
  u32              eq;
  u32              fuel;
  u32              nvars;
  FolSubst         subst;
  u8               used[FOL_MAX_LITS];
  u32              trail[FOL_MAX_VAR];
  u32              bound;
} CnfFsd;

static u8 cnf_fsd_visit(CnfFsd *m) {
  if (m->fuel == 0u || cnf_late_tick()) {
    m->fuel = 0u;
    return 0u;
  }
  m->fuel--;
  return 1u;
}

// Matching is one-way. An unbound side variable may have the same number
// as a target variable, but it does not denote that variable.
static u8 cnf_fsd_bound(Term t, const FolSubst *b, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) < FOL_MAX_VAR && b->bindings[term_ext(t)] != 0;
  }
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!cnf_fsd_bound(term_ctr_at(t, i), b, depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static Term cnf_replace_exact(Term t, Term what, Term by, u32 depth) {
  if (depth != 0u && kbo_eq(t, what)) {
    return by;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u) {
    return t;
  }
  if (depth >= CNF_TERM_MAX_DEPTH) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  Term buf[16];
  Term *args = n <= 16u ? buf : malloc(sizeof(Term) * (size_t)n);
  if (args == NULL) {
    return 0;
  }
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term old = term_ctr_at(t, i);
    args[i] = cnf_replace_exact(old, what, by, depth + 1u);
    if (args[i] == 0) {
      term_kids_release(args, buf);
      return 0;
    }
    changed |= args[i] != old;
  }
  Term result = changed ? term_new_ctr(term_ext(t), args, n) : t;
  term_kids_release(args, buf);
  return result;
}

static FolClause *cnf_fsd_at(CnfFsd *m, u32 lit, Term t) {
  Term eq = m->side->lits[m->eq].atom;
  for (u32 dir = 0; dir < 2u; dir++) {
    Term lhs = term_ctr_at(eq, dir), rhs = term_ctr_at(eq, 1u - dir);
    FolSubst b = m->subst;
    if (!fol_match(lhs, t, &b) || !cnf_fsd_bound(rhs, &b, 0u)) {
      continue;
    }
    u64 mark = HEAP_NEXT, gc = gc_count(), calls = cnf_kbo_call_count();
    Term by = fol_subst_apply(rhs, &b);
    if (cnf_compare(m->s, t, by) == KBO_GT) {
      FolLit instance = {term_new_ctr(FOL_LAB_EQ, (Term[]){t, by}, 2u), 0u};
      const FolClause *c = m->target;
      for (u32 i = 0; i < c->n_lits; i++) {
        if (m->used[i] || cnf_flr_cmp(m->s, &instance, &c->lits[i]) != KBO_LT) {
          continue;
        }
        Term atom = cnf_replace_exact(c->lits[lit].atom, t, by, 0u);
        FolClause *out = atom == 0 ? NULL : fol_clause_new(c->n_lits);
        if (out != NULL) {
          memcpy(out->lits, c->lits, c->n_lits * sizeof(FolLit));
          out->lits[lit].atom = atom;
          return out;
        }
        break;
      }
    }
    cnf_reclaim(mark, gc, calls);
  }
  return NULL;
}

static FolClause *cnf_fsd_search(CnfFsd *m, u32 lit, Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH || !cnf_fsd_visit(m)) {
    return NULL;
  }
  if (depth != 0u) {
    FolClause *hit = cnf_fsd_at(m, lit, t);
    if (hit != NULL) {
      return hit;
    }
  }
  for (u32 i = 0; i < term_ctr_n(t) && m->fuel; i++) {
    FolClause *hit = cnf_fsd_search(m, lit, term_ctr_at(t, i), depth + 1u);
    if (hit != NULL) {
      return hit;
    }
  }
  return NULL;
}

static u8 cnf_fsd_bind(CnfFsd *m, Term pattern, Term target, u8 swap) {
  FolSubst b = m->subst;
  if (!fol_match_atom(pattern, target, &b, swap)) {
    return 0u;
  }
  for (u32 i = 0; i < m->nvars; i++) {
    if (b.bindings[i] != 0 && m->subst.bindings[i] == 0) {
      m->trail[m->bound++] = i;
      m->subst.bindings[i] = b.bindings[i];
    }
  }
  return 1u;
}

static FolClause *cnf_fsd_context(CnfFsd *m, u32 pos) {
  if (pos == m->eq) {
    pos++;
  }
  const FolClause *c = m->target;
  if (pos == m->side->n_lits) {
    for (u32 j = 0; j < c->n_lits && m->fuel; j++) {
      if (!m->used[j]) {
        FolClause *hit = cnf_fsd_search(m, j, c->lits[j].atom, 0u);
        if (hit != NULL) {
          return hit;
        }
      }
    }
    return NULL;
  }
  FolLit p = m->side->lits[pos];
  u32 mark = m->bound;
  for (u32 j = 0; j < c->n_lits && cnf_fsd_visit(m); j++) {
    FolLit q = c->lits[j];
    if (m->used[j] || p.sign != q.sign || term_ext(p.atom) != term_ext(q.atom)) {
      continue;
    }
    u8 symmetric = fol_atom_is_eq(p.atom) && fol_atom_is_eq(q.atom);
    for (u8 sw = 0u; sw <= symmetric; sw++) {
      if (!cnf_fsd_bind(m, p.atom, q.atom, sw)) {
        continue;
      }
      m->used[j] = 1u;
      FolClause *hit = cnf_fsd_context(m, pos + 1u);
      if (hit != NULL) {
        return hit;
      }
      m->used[j] = 0u;
      while (m->bound > mark) {
        m->subst.bindings[m->trail[--m->bound]] = 0;
      }
    }
  }
  return NULL;
}

static u8 cnf_fsd_equation(FolLit l) {
  return !l.sign && fol_atom_is_eq(l.atom) && term_ext(l.atom) == FOL_LAB_EQ;
}

static FolClause *cnf_fsd_rewrite(CnfState *s, const FolClause *target, const FolClause *side) {
  if (side->n_lits < 2u || side->n_lits > target->n_lits || target->n_lits > FOL_MAX_LITS ||
      !cnf_has_ordering(s) || g_fol_tyeq_hi > g_fol_tyeq_lo) {
    return NULL;
  }
  CnfFsd m = {.s = s, .target = target, .side = side, .fuel = 65536u,
              .nvars = fol_clause_nvars(side)};
  for (m.eq = 0u; m.eq < side->n_lits && m.fuel; m.eq++) {
    if (cnf_fsd_equation(side->lits[m.eq])) {
      FolClause *hit = cnf_fsd_context(&m, 0u);
      if (hit != NULL) {
        return hit;
      }
    }
  }
  return NULL;
}

// A non-equation is always in the context. For an all-equation clause
// at least one positive equality remains after choosing the rewrite.
static u64 cnf_fsd_key(const FolClause *c) {
  if (c->n_lits < 2u) {
    return 0u;
  }
  u8 has_eq = 0u;
  u32 anchor = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    if (cnf_fsd_equation(c->lits[i])) {
      has_eq = 1u;
    } else {
      anchor = i;
    }
  }
  FolLit l = c->lits[anchor];
  return has_eq ? cnf_idx_key(l.atom, l.sign) : 0u;
}

static void cnf_fsd_activate(CnfState *s, u32 id) {
  if (!s->fsd || !s->idx_on) {
    return;
  }
  u64 key = cnf_fsd_key(s->clauses[id]);
  if (key && !cnf_idx_push(&s->idx_fsd, key, id)) {
    cnf_idx_disable(s);
  }
}

static FolClause *cnf_fsd_find(CnfState *s, const FolClause *c, u32 asum, u32 *premise) {
  if (c->n_lits < 2u || s->n_active == 0u || !cnf_has_ordering(s)) {
    return NULL;
  }
  u64 keys[FOL_MAX_LITS];
  u32 nkeys = 0u;
  for (u32 i = 0; i < (s->idx_on ? c->n_lits : 1u); i++) {
    FolIdxBucket *b = NULL;
    if (s->idx_on) {
      u64 key = cnf_idx_key(c->lits[i].atom, c->lits[i].sign);
      u32 j = 0u;
      while (j < nkeys && keys[j] != key) {
        j++;
      }
      if (j != nkeys) {
        continue;
      }
      keys[nkeys++] = key;
      b = cnf_idx_bucket(&s->idx_fsd, key, 0u);
      if (b == NULL) {
        continue;
      }
    }
    for (u32 k = 0; k < (b != NULL ? b->n : s->n_active); k++) {
      if (cnf_late_tick()) {
        return NULL;
      }
      u32 id = b != NULL ? (u32)b->ents[k] : s->active[k];
      const FolClause *side = s->clauses[id];
      if (side == NULL || side == c || s->cstale[id] ||
          !cnf_aset_subset(s, s->cassume[id], asum) || !cnf_is_active(s, id)) {
        continue;
      }
      FolClause *out = cnf_fsd_rewrite(s, c, side);
      if (out != NULL) {
        *premise = id;
        return out;
      }
    }
  }
  return NULL;
}
