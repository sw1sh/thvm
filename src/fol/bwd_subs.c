// Vampire's backward subsumption and subsumption resolution over a
// substitution tree (vtree.c) of every literal of the clauses that simplify
// (BackwardSubsumptionIndex, Indexing/LiteralIndex.cpp:48-56).

typedef struct CnfBsHitS {
  u32 id, cut;   // the clause, and its literal the new one cuts: FOL_MAX_LITS subsumes it
} CnfBsHit;

static u8 cnf_vg_bs_on(const CnfState *s) {
  return (!s->bs_off || s->bsr) && cnf_vg_follows(s) && !s->vgen->bs_lost;
}

static void cnf_vg_bs_index(CnfState *s, CnfVgen *vg, u32 id, u8 add) {
  const FolClause *c = s->clauses[id];
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term atom = c->lits[i].atom;
    VtTree *t = term_tag(atom) != TAG_CTR ? NULL : cnf_vg_lit_tree(vg, CNF_VG_BS, atom, c->lits[i].sign, add);
    if (t != NULL && add) {
      fol_vt_insert_lit(vg->vt, t, atom, (VtEnt){ .num = vg->num[id], .id = id, .lit = i,
                                                  .made = cnf_vg_made(vg, c, i, add) });
    } else if (t != NULL) {
      fol_vt_remove_lit(vg->vt, t, atom, vg->num[id], id, i, 0u);
    }
  }
}

typedef struct {
  CnfState        *s;
  const FolClause *c;
  u32              id;
  u8               subsumes, cuts;
} CnfBsSeek;

// May new clause id simplify stored clause i backward?
static u8 cnf_bs_target(const CnfState *s, u32 id, u32 i) {
  if (i == id || s->clauses[i] == NULL || s->cstale[i] || cnf_vav_record(s, i) ||
      (s->vav_queue && !cnf_is_active((CnfState *)s, i)) || (s->discount && !s->cpicked[i])) {
    return 0u;
  }
  return cnf_aset_subset(s, s->cassume[id], s->cassume[i]) ||
         (s->avatar_on && (s->cpicked[id] || s->vav_queue) && cnf_is_active((CnfState *)s, id) &&
          cnf_is_active((CnfState *)s, i));
}

static void cnf_bs_seek(void *ctx, const VtEnt *e) {
  CnfBsSeek *k = (CnfBsSeek *)ctx;
  CnfState  *s = k->s;
  CnfVgen   *vg = s->vgen;
  if (cnf_late_tick()) {
    vg->vt->stop = 1u;
    return;
  }
  if (vg->fs_seen[e->id] == vg->fs_turn || !cnf_bs_target(s, k->id, e->id)) {
    return;
  }
  vg->fs_seen[e->id] = vg->fs_turn;
  const FolClause *old = s->clauses[e->id];
  u32 cut = FOL_MAX_LITS, nv = s->cnvars[k->id];
  if (k->c->n_lits == 1u) {
    cut = k->cuts ? e->lit : FOL_MAX_LITS;
  } else if (k->c->n_lits > old->n_lits) {
    return;
  } else if (!k->subsumes || !fol_subsumes_frozen_nv(k->c, old->lits, old->n_lits, nv)) {
    cut = k->cuts ? fol_subresolve_pivot(k->c, old->lits, old->n_lits, nv) : FOL_MAX_LITS;
    if (cut == FOL_MAX_LITS) {
      return;
    }
  }
  if (!vt_grow((void **)&vg->bs_hit, &vg->cap_bs, vg->n_bs + 1u, sizeof(CnfBsHit))) {
    vg->bs_lost = 1u;
    return;
  }
  vg->bs_hit[vg->n_bs++] = (CnfBsHit){e->id, cut};
}

// BackwardSubsumptionAndResolution::perform (Inferences/
// BackwardSubsumptionAndResolution.cpp:54-210): the instances of a unit, or
// of a longer clause's heaviest literal, then those of its complement.
static void cnf_bs_collect(CnfState *s, u32 id) {
  CnfVgen *vg = s->vgen;
  const FolClause *c = s->clauses[id];
  u8 bs = !s->bs_off, sr = s->bsr != 0u, unit = c->n_lits == 1u;
  vg->n_bs = 0u;
  if (vg->simp_last != ~0u && vg->simp_last != id) {
    cnf_vg_simp_enter(s, vg);
  }
  u32 lit = 0u, most = 0u;
  for (u32 i = 0u; !unit && i < c->n_lits; i++) {
    u32 w = cnf_fs_weight(c->lits[i].atom, 0u);
    if (w > most) {
      lit = i;
      most = w;
    }
  }
  Term atom = c->lits[lit].atom;
  if (term_tag(atom) != TAG_CTR || !cnf_fs_turn(s, vg)) {
    return;
  }
  CnfBsSeek k = { .s = s, .c = c, .id = id };
  u8 long_sr = sr && s->bsr != CNF_BSR_UNIT_ONLY;
  for (u32 pass = 0u; pass < 2u; pass++) {
    if (unit) {
      k.subsumes = pass == 0u;
      k.cuts     = pass == 1u;
      if (pass == 0u ? !bs : !sr) {
        continue;
      }
    } else {
      k.subsumes = pass == 0u && bs;
      k.cuts     = long_sr;
      if (pass == 0u ? s->bs_unit || !(bs || long_sr) : !long_sr) {
        continue;
      }
    }
    VtTree *t = cnf_vg_lit_tree(vg, CNF_VG_BS, atom, (u8)(c->lits[lit].sign ^ pass), 0u);
    if (t != NULL) {
      fol_vt_instances_lit(vg->vt, t, atom, cnf_bs_seek, &k);
    }
  }
}

// The simplifications apply last found first, as Vampire lists them.
static void cnf_vg_backward(CnfState *s, u32 id) {
  CnfVgen *vg = s->vgen;
  u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  cnf_bs_collect(s, id);
  cnf_reclaim(mark, gc_snap, kbo_snap);
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return;
  }
  u32       n   = vg->n_bs;
  CnfBsHit *hit = vg->bs_hit;
  vg->bs_hit = NULL;   // a replacement can simplify backward in turn
  vg->cap_bs = 0u;
  while (n-- > 0u && s->status == ATP_RUNNING && s->clauses[id] != NULL) {
    if (!cnf_bs_target(s, id, hit[n].id)) {
      continue;
    }
    if (hit[n].cut == FOL_MAX_LITS) {
      cnf_bsub_remove(s, id, hit[n].id);
    } else {
      cnf_bsr_cut(s, id, hit[n].id, hit[n].cut);
    }
  }
  free(hit);
}
