// Constrained superposition at the root of a positive equality. A ground
// equation rewrites one application in the other premise. The remaining
// argument clash becomes a negative equality, never a successful match.
static u8 cnf_uwa_match(Term pattern, Term ground, FolSubst *subst, Term pair[2]) {
  if (term_tag(pattern) != TAG_CTR || term_tag(ground) != TAG_CTR ||
      term_ext(pattern) != term_ext(ground) || term_ctr_n(pattern) != term_ctr_n(ground) ||
      fol_arith_symbol(term_ext(pattern))) {
    return 0u;
  }
  u32 clash = ~0u;
  for (u32 j = 0; j < term_ctr_n(pattern); j++) {
    Term a = term_ctr_at(pattern, j), b = term_ctr_at(ground, j);
    if (term_tag(a) == TAG_FVR) {
      a = fol_subst_apply(a, subst);
    }
    if (term_tag(a) == TAG_CTR && term_tag(b) == TAG_CTR && term_ext(a) != term_ext(b)) {
      const FolArSym *x = fol_ar_sym_of(a), *y = fol_ar_sym_of(b);
      if (clash != ~0u || (!x && !y) || (x && y && x->kind == FOL_AR_K_NUM && y->kind == FOL_AR_K_NUM)) {
        return 0u;
      }
      clash = j;
    } else if (!fol_match(a, b, subst)) {
      return 0u;
    }
  }
  if (clash == ~0u) {
    return 0u;
  }
  // Later arguments can bind variables inside the suspended application.
  Term a = fol_subst_apply(term_ctr_at(pattern, clash), subst);
  Term b = term_ctr_at(ground, clash);
  u32 first = fol_ar_num_of(a) != NULL ? 0u : 1u;
  pair[first] = a;
  pair[1u - first] = b;
  return 1u;
}

static FolClause *cnf_uwa_conclusion(CnfState *s, u32 rw, u32 pivot,
                                     u32 side, Term lhs, Term rhs) {
  const FolClause *target = s->clauses[rw];
  Term eq = target->lits[pivot].atom;
  Term at = term_ctr_at(eq, side);
  FolSubst subst = {{0}};
  Term pair[2];
  if (!cnf_uwa_match(at, lhs, &subst, pair)) {
    return NULL;
  }
  Term redex = fol_subst_apply(at, &subst);
  Term other = fol_subst_apply(term_ctr_at(eq, 1u - side), &subst);
  if (cnf_vg_ge(cnf_compare(s, other, redex)) || cnf_vg_ge(cnf_compare(s, rhs, redex))) {
    return NULL;
  }
  u8 check = s->vgen && s->vgen->gen && rw < s->vgen->cap &&
             s->vgen->in[rw] && cnf_vg_aftercheck(s, rw);
  FolLit original = {0};
  if (check) {
    original.atom = fol_subst_apply(eq, &subst);
  }
  FolClause *r = fol_clause_new(target->n_lits + 1u);
  if (r == NULL) {
    return NULL;
  }
  u32 n = 0u;
  for (u32 i = 0; i < target->n_lits; i++) {
    if (i != pivot) {
      FolLit lit = target->lits[i];
      lit.atom = fol_subst_apply(lit.atom, &subst);
      if (check && cnf_elig(s, rw, i) && cnf_vlit_cmp(s, &lit, &original) == KBO_GT) {
        fol_clause_free(r);
        return NULL;
      }
      r->lits[n++] = lit;
    }
  }
  r->lits[n++] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, (Term[]){other, rhs}, 2u)};
  r->lits[n] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, pair, 2u), .sign = 1u};
  return r;
}

static u8 cnf_uwa_live(CnfState *s, u32 id) {
  return s->status == ATP_RUNNING && s->clauses[id] && !s->cstale[id] && cnf_is_active(s, id);
}

static u32 cnf_uwa_sides(CnfState *s, u32 id, u32 i) {
  const FolClause *c = s->clauses[id];
  if (c->lits[i].sign || !fol_atom_is_eq(c->lits[i].atom) || !cnf_elig(s, id, i)) {
    return 0u;
  }
  return cnf_paramod_dirs(s, c, i);
}

static void cnf_uwa_partner(CnfState *s, u32 g, u32 i, u32 side, u32 p, u8 source) {
  if (p == g || !cnf_uwa_live(s, p) || (s->sos_on && !s->cgoal[p] && !s->cgoal[g]) ||
      (!source && (s->cnvars[p] || s->clauses[p]->n_lits != 1u))) {
    return;
  }
  u32 eq = source ? g : p, rw = source ? p : g;
  u32 np = s->clauses[p]->n_lits;
  for (u32 k = 0; k < np && cnf_uwa_live(s, g) && cnf_uwa_live(s, p); k++) {
    u32 sides = cnf_uwa_sides(s, p, k);
    for (u32 d = 0; d < 2u && cnf_uwa_live(s, g) && cnf_uwa_live(s, p); d++) {
      if (!(sides & (1u << d))) {
        continue;
      }
      Term atom = s->clauses[eq]->lits[0].atom;
      u32 dir = source ? side : d;
      u32 before = s->n;
      u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
      FolClause *r = cnf_uwa_conclusion(s, rw, source ? k : i, source ? d : side,
                                         term_ctr_at(atom, dir), term_ctr_at(atom, 1u - dir));
      cnf_consider(s, r, FOL_INF_CONSTRAINED_SUPERPOSITION, rw, eq);
      cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
    }
  }
}

// Both premises have an eligible equality side with the same head. The
// head index retains clashes that a unification tree would filter out.
static void cnf_gen_uwa_sup(CnfState *s, u32 g) {
  if (!s->sup_on || !cnf_has_ordering(s) || !g_fol_ar_hooks.integer_only ||
      g_fol_tyeq_hi > g_fol_tyeq_lo || !cnf_uwa_live(s, g)) {
    return;
  }
  u8 source = !s->cnvars[g] && s->clauses[g]->n_lits == 1u;
  u32 ng = s->clauses[g]->n_lits;
  for (u32 i = 0; i < ng && cnf_uwa_live(s, g); i++) {
    u32 dirs = cnf_uwa_sides(s, g, i);
    for (u32 a = 0; a < 2u && cnf_uwa_live(s, g); a++) {
      if (!(dirs & (1u << a))) {
        continue;
      }
      Term root = term_ctr_at(s->clauses[g]->lits[i].atom, a);
      if (term_tag(root) != TAG_CTR || term_ctr_n(root) == 0u || fol_arith_symbol(term_ext(root))) {
        continue;
      }
      u64 key = 1ull + term_ext(root);
      u8 indexed = s->idx_on;
      const FolIdxBucket *b = indexed ? cnf_idx_bucket(&s->idx_peq_lhs, key, 0u) : NULL;
      u32 n = indexed ? (b ? b->n : 0u) : s->n_active;
      for (u32 j = 0; j < n && cnf_uwa_live(s, g); j++) {
        if (indexed) {
          b = cnf_idx_bucket(&s->idx_peq_lhs, key, 0u);
          if (!b || j >= b->n) {
            break;
          }
        }
        u32 p = indexed ? (u32)b->ents[j] : s->active[j];
        cnf_uwa_partner(s, g, i, a, p, source);
      }
    }
  }
}
