// Vampire's forward subsumption and subsumption resolution. One query
// answers both: the first clause found subsumes the query or cuts one of its
// literals, also when it depends on splits the query does not. The clause
// tree (src/fol/clause_tree.c) finds it by default. Under cts=off the
// substitution trees of vtree.c do, and the matchers of src/fol/_.c check
// each clause, which many like literals do not slow down.

// A lane that simplifies in Vampire's order, by Vampire's indexes.
static u8 cnf_vg_follows(const CnfState *s) {
  const CnfVgen *vg = s->vgen;
  return vg != NULL && s->vq_on && (s->vav_queue || (s->ev_exact && !s->avatar_on)) &&
         vg->entered && !s->proxy_only && (s->discount || s->otter_fd == 2u);
}

static u8 cnf_vg_fs_on(const CnfState *s) {
  return !s->fs_off && cnf_vg_follows(s) && !s->vgen->fs_lost;
}

static u32 cnf_fs_weight(Term t, u32 depth) {
  u32 n = 1u;
  for (u32 i = 0u; term_tag(t) == TAG_CTR && i < term_ctr_n(t) && depth < CT_MAX_DEPTH; i++) {
    n += cnf_fs_weight(term_ctr_at(t, i), depth + 1u);
  }
  return n;
}

// FwSubsSimplifyingLiteralIndex (Indexing/LiteralIndex.cpp:59-69): a clause
// is found by its literal of the most weight less distinct variables, the
// younger of two alike.
static void cnf_vg_fs_long(CnfState *s, CnfVgen *vg, u32 id, u8 add) {
  const FolClause *c = s->clauses[id];
  u32 best = 0u, most = 0u, made = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    u32 number = c->n_lits > 1u ? cnf_vg_lit_number(vg, &c->lits[i]) : 0u;
    u32 rating = cnf_fs_weight(c->lits[i].atom, 0u) - cnf_vsel_distinct_vars(c->lits[i].atom);
    if (i == 0u || rating > most || (rating == most && number > made)) {
      best = i;
      most = rating;
      made = number;
    }
  }
  if (c->n_lits == 0u || term_tag(c->lits[best].atom) != TAG_CTR) {
    return;
  }
  VtTree *t = cnf_vg_lit_tree(vg, c->n_lits == 1u ? CNF_VG_FS_UNIT : CNF_VG_FS_LONG,
                              c->lits[best].atom, c->lits[best].sign, add);
  if (t != NULL && add) {
    fol_vt_insert_lit(vg->vt, t, c->lits[best].atom, (VtEnt){ .num = vg->num[id], .id = id, .made = made, .lit = best });
  } else if (t != NULL) {
    fol_vt_remove_lit(vg->vt, t, c->lits[best].atom, vg->num[id], id, best, 0u);
  }
}

static void cnf_vg_fs_index(CnfState *s, CnfVgen *vg, u32 id, u8 add) {
  const FolClause *c = s->clauses[id];
  u32 lit[FOL_MAX_LITS], number[FOL_MAX_LITS], weight[FOL_MAX_LITS];
  if (s->cts_off) {
    vg->fs_for = NULL;
    cnf_vg_fs_long(s, vg, id, add);
    return;
  }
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

// Whether stored clause id may simplify c, which depends on ca.
static u8 cnf_fs_may(CnfState *s, u32 id, const FolClause *c, u32 ca, u8 ns) {
  return s->clauses[id] != NULL && s->clauses[id] != c && !s->cstale[id] && !cnf_vav_record(s, id) &&
         (cnf_aset_subset(s, s->cassume[id], ca) ||
          (ns && s->avatar_on && cnf_aset_active(s, s->cassume[id])));
}

typedef struct {
  CnfState        *s;
  const FolClause *c;
  u32              ca, lit;
  u8               ns, cuts;   // cuts: the tree holds the complements of c's literals
  u32              by, cut;    // the clause that simplifies c, and the literal it cuts
  u8               subsumed;
} CnfFsSeek;

static void cnf_fs_seek_unit(void *ctx, const VtEnt *e) {
  CnfFsSeek *k = (CnfFsSeek *)ctx;
  if (k->by != FOL_NO_PARENT) {   // the equation read the other way round
    k->s->vgen->vt->stop = 1u;
  } else if (cnf_fs_may(k->s, e->id, k->c, k->ca, k->ns)) {
    k->by = e->id;
    k->cut = k->cuts ? k->lit : FOL_MAX_LITS;
    k->subsumed = !k->cuts;
    k->s->vgen->vt->stop = 1u;
  }
}

static void cnf_fs_seek_long(void *ctx, const VtEnt *e) {
  CnfFsSeek *k = (CnfFsSeek *)ctx;
  CnfState  *s = k->s;
  CnfVgen   *vg = s->vgen;
  const FolClause *a = s->clauses[e->id];
  if (k->subsumed || (k->cuts && k->by != FOL_NO_PARENT)) {
    vg->vt->stop = 1u;
    return;
  }
  if (vg->fs_seen[e->id] == vg->fs_turn || !cnf_fs_may(s, e->id, k->c, k->ca, k->ns) || cnf_late_tick()) {
    vg->vt->stop = g_cnf_late;
    return;
  }
  vg->fs_seen[e->id] = vg->fs_turn;
  if (a->n_lits > k->c->n_lits) {
    return;
  }
  if (!k->cuts && fol_subsumes_frozen_nv(a, k->c->lits, k->c->n_lits, s->cnvars[e->id])) {
    k->by = e->id;
    k->cut = FOL_MAX_LITS;
    k->subsumed = vg->vt->stop = 1u;
  } else if (s->fsr && k->by == FOL_NO_PARENT) {
    k->cut = fol_subresolve_pivot(a, k->c->lits, k->c->n_lits, s->cnvars[e->id]);
    k->by = k->cut != FOL_MAX_LITS ? e->id : FOL_NO_PARENT;
    vg->vt->stop = k->cuts && k->by != FOL_NO_PARENT;
  }
}

// A new round of clauses seen once.
static u8 cnf_fs_turn(CnfState *s, CnfVgen *vg) {
  u32 old = vg->cap_seen;
  if (!vt_grow((void **)&vg->fs_seen, &vg->cap_seen, s->n + 1u, sizeof(u32))) {
    vg->fs_lost = vg->bs_lost = 1u;
    return 0u;
  }
  memset(vg->fs_seen + old, 0, (size_t)(vg->cap_seen - old) * sizeof(u32));
  if (++vg->fs_turn == 0u) {
    memset(vg->fs_seen, 0, (size_t)vg->cap_seen * sizeof(u32));
    vg->fs_turn = 1u;
  }
  return 1u;
}

// ForwardSubsumptionAndResolution::perform (Inferences/
// ForwardSubsumptionAndResolution.cpp:64-210): a unit that subsumes, a longer
// clause that does or the first that cuts a literal, a unit that cuts, and
// a longer clause found by the literal it cuts.
static u32 cnf_fs_seek(CnfState *s, const FolClause *c, u32 ca, u8 ns, u32 *cut) {
  CnfVgen  *vg = s->vgen;
  CnfFsSeek k  = { .s = s, .c = c, .ca = ca, .ns = ns, .by = FOL_NO_PARENT, .cut = FOL_MAX_LITS };
  if (!cnf_fs_turn(s, vg)) {
    return FOL_NO_PARENT;
  }
  for (u32 step = 0u; step < (s->fsr ? 4u : 2u) && k.by == FOL_NO_PARENT; step++) {
    k.cuts = step >= 2u;
    for (u32 i = 0u; i < c->n_lits && !g_cnf_late && !k.subsumed && (!k.cuts || k.by == FOL_NO_PARENT); i++) {
      VtTree *t = term_tag(c->lits[i].atom) != TAG_CTR ? NULL :
                  cnf_vg_lit_tree(vg, step % 2u ? CNF_VG_FS_LONG : CNF_VG_FS_UNIT, c->lits[i].atom,
                                  c->lits[i].sign ^ k.cuts, 0u);
      k.lit = i;
      if (t != NULL) {
        fol_vt_generals_lit(vg->vt, t, c->lits[i].atom, step % 2u ? cnf_fs_seek_long : cnf_fs_seek_unit, &k);
      }
    }
  }
  *cut = k.cut;
  return k.by;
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
  if (s->cts_off) {
    return cnf_fs_seek(s, c, ca, ns, cut);
  }
  if (vg->fs == NULL || !fol_cc_begin(vg->fs, c->lits, c->n_lits, s->fsr != 0u)) {
    return FOL_NO_PARENT;
  }
  for (u32 id = fol_cc_next(vg->fs, &at); id != CT_NONE; id = fol_cc_next(vg->fs, &at)) {
    if (!cnf_fs_may(s, id, c, ca, ns)) {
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
  free(vg->fs_seen);
  free(vg->bs_hit);
  cnf_term_ids_free(&vg->lit_ids);
}
