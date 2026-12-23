// Vampire's forward subsumption and subsumption resolution over the clause
// tree (src/fol/clause_tree.c). One query answers both: the first clause
// found subsumes the query or cuts one of its literals, also when it
// depends on splits the query does not.

static u8 cnf_vg_fs_on(const CnfState *s) {
  const CnfVgen *vg = s->vgen;
  return vg != NULL && s->vq_on && s->vav_queue && vg->entered && !vg->fs_lost && !s->fs_off &&
         !s->proxy_only && (s->discount || s->otter_fd == 2u);
}

static u32 cnf_fs_weight(Term t, u32 depth) {
  u32 n = 1u;
  for (u32 i = 0u; term_tag(t) == TAG_CTR && i < term_ctr_n(t) && depth < CT_MAX_DEPTH; i++) {
    n += cnf_fs_weight(term_ctr_at(t, i), depth + 1u);
  }
  return n;
}

static void cnf_vg_fs_index(CnfState *s, CnfVgen *vg, u32 id, u8 add) {
  const FolClause *c = s->clauses[id];
  u32 lit[FOL_MAX_LITS], number[FOL_MAX_LITS], weight[FOL_MAX_LITS];
  if (vg->fs == NULL) {
    vg->fs = fol_cc_new();
    vg->fs_lost = vg->fs == NULL;
  }
  if (c->n_lits == 0u || c->n_lits > FOL_MAX_LITS || vg->fs_lost) {
    return;
  }
  vg->fs_for = NULL;
  if (!add) {
    fol_cc_remove(vg->fs, id);
    vg->fs_lost = vg->fs->t.oom;
    return;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    number[i] = cnf_vg_lit_number(vg, &c->lits[i]);
    weight[i] = cnf_fs_weight(c->lits[i].atom, 0u);
    u32 k = i;
    for (; k > 0u && (weight[lit[k - 1u]] < weight[i] ||
                      (weight[lit[k - 1u]] == weight[i] && number[lit[k - 1u]] > number[i])); k--) {
      lit[k] = lit[k - 1u];
    }
    lit[k] = i;
  }
  vg->fs_lost = !fol_cc_insert(vg->fs, c->lits, lit, c->n_lits, id);
}

// The first clause that simplifies c, FOL_NO_PARENT without one; with cut
// FOL_MAX_LITS it subsumes c, else it cuts that literal. ns allows a clause
// that holds assumptions c lacks.
static u32 cnf_fs_query(CnfState *s, const FolClause *c, u32 ca, u8 ns, u32 *cut) {
  CnfVgen *vg = s->vgen;
  u32      at;
  *cut = FOL_MAX_LITS;
  if (vg->simp_last != ~0u) {
    cnf_vg_simp_enter(s, vg);
  }
  if (vg->fs == NULL || !fol_cc_begin(vg->fs, c->lits, c->n_lits, s->fsr != 0u)) {
    return FOL_NO_PARENT;
  }
  for (u32 id = fol_cc_next(vg->fs, &at); id != CT_NONE; id = fol_cc_next(vg->fs, &at)) {
    if (s->clauses[id] == NULL || s->clauses[id] == c || s->cstale[id] || cnf_vav_record(s, id) ||
        !(cnf_aset_subset(s, s->cassume[id], ca) ||
          (ns && s->avatar_on && cnf_aset_active(s, s->cassume[id])))) {
      continue;
    }
    *cut = at != CT_NONE ? at : FOL_MAX_LITS;
    return id;
  }
  vg->fs_lost |= vg->fs->t.oom;
  return FOL_NO_PARENT;
}

// The clause that subsumes c. One that cuts a literal instead is kept for
// the call of cnf_fs_cutter that follows.
static u32 cnf_fs_subsumer(CnfState *s, const FolClause *c, u32 ca, u8 ns) {
  CnfVgen *vg = s->vgen;
  u32      id = cnf_fs_query(s, c, ca, ns, &vg->fs_cut);
  vg->fs_for = NULL;
  if (id != FOL_NO_PARENT && vg->fs_cut == FOL_MAX_LITS) {
    return id;
  }
  if (c->n_lits != 0u && !g_cnf_late) {
    vg->fs_for   = c;
    vg->fs_first = c->lits[0].atom;
    vg->fs_lits  = c->n_lits;
    vg->fs_ns    = ns;
    vg->fs_side  = id;
  }
  return FOL_NO_PARENT;
}

static u32 cnf_fs_cutter(CnfState *s, const FolClause *c, u32 ca, u8 ns, u32 *cut) {
  CnfVgen *vg = s->vgen;
  if (vg->fs_for == c && vg->simp_last == ~0u && vg->fs_first == c->lits[0].atom &&
      vg->fs_lits == c->n_lits && vg->fs_ns == ns) {
    vg->fs_for = NULL;
    *cut = vg->fs_cut;
    return vg->fs_side;
  }
  u32 id = cnf_fs_query(s, c, ca, ns, cut);
  return *cut != FOL_MAX_LITS ? id : FOL_NO_PARENT;
}

static void cnf_vg_fs_free(CnfVgen *vg) {
  fol_cc_free(vg->fs);
  cnf_term_ids_free(&vg->lit_ids);
}
