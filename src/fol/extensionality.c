// Vampire's er=filter (Saturation/ExtensionalityClauseContainer.cpp:36-98).
// The positive variable equality need not be selected. Another equality
// on its sort disqualifies the clause, regardless of its sign.
static i32 cnf_vg_ext_pivot(const FolClause *c) {
  i32 pivot = -1;
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit l = c->lits[i];
    if (!l.sign && fol_atom_is_eq(l.atom)) {
      Term x = term_ctr_at(l.atom, 0u), y = term_ctr_at(l.atom, 1u);
      if (term_tag(x) == TAG_FVR && term_tag(y) == TAG_FVR) {
        if (pivot >= 0 || term_ext(x) == term_ext(y)) {
          return -1;
        }
        pivot = (i32)i;
      }
    }
  }
  if (pivot < 0 || c->n_lits < 2u) {
    return -1;
  }
  u32 sort = term_ext(c->lits[pivot].atom);
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term atom = c->lits[i].atom;
    if (i != (u32)pivot && fol_atom_is_eq(atom) && term_ext(atom) == sort) {
      return -1;
    }
  }
  return pivot;
}

// Two active lists, both indexed by clause number plus one. A typed
// clause can belong to both on different sorts. No heap pointers survive
// a collection here.
static void cnf_vg_ext_index(CnfVgen *vg, u32 id, const FolClause *c, u8 add) {
  if (add) {
    i32 pivot = cnf_vg_ext_pivot(c);
    u8 negative = 0u;
    for (u32 k = 0u; k < vg->nsel[id]; k++) {
      FolLit l = c->lits[vg->ord[id][k]];
      if (l.sign && fol_atom_is_eq(l.atom)) {
        negative = 1u;
        break;
      }
    }
    if (pivot < 0 && !negative) {
      return;
    }
    u32 old = vg->ext_cap;
    if (!vt_grow((void **)&vg->ext, &vg->ext_cap, id + 1u, sizeof *vg->ext)) {
      fol_lost(FOL_LOST_ALLOC);
      return;
    }
    if (old < vg->ext_cap) {
      memset(vg->ext + old, 0, (vg->ext_cap - old) * sizeof *vg->ext);
    }
    vg->ext[id].pivot = pivot + 1;
    for (u32 side = 0u; side < 2u; side++) {
      if (side ? !negative : pivot < 0) {
        continue;
      }
      u32 first = vg->ext_head[side];
      if (first) {
        vg->ext[first - 1u].prev[side] = id + 1u;
      }
      vg->ext[id].next[side] = first;
      vg->ext_head[side] = id + 1u;
    }
  } else if (id < vg->ext_cap) {
    for (u32 side = 0u; side < 2u; side++) {
      u32 prev = vg->ext[id].prev[side], next = vg->ext[id].next[side];
      if (prev) {
        vg->ext[prev - 1u].next[side] = next;
      } else if (vg->ext_head[side] == id + 1u) {
        vg->ext_head[side] = next;
      }
      if (next) {
        vg->ext[next - 1u].prev[side] = prev;
      }
    }
    vg->ext[id] = (CnfVgExt){0};
  }
}

// X = Y | C and s != t | D give both C[s,t] | D and C[t,s] | D.
// Inferences/ExtensionalityResolution.cpp:196-283. The two premises
// have disjoint variable banks, including variables outside the pivot.
static void cnf_vg_ext_pair(CnfState *s, u32 e, u32 d, u32 neg) {
  CnfVgen *vg = s->vgen;
  const FolClause *ec = cnf_vg_partner(s, vg, e);
  const FolClause *dc = cnf_vg_partner(s, vg, d);
  if (!ec || !dc || (s->sos_on == 1u && !cnf_goal(s, e) && !cnf_goal(s, d))) {
    return;
  }
  u32 pos = vg->ext[e].pivot - 1u;
  Term eq = ec->lits[pos].atom, neq = dc->lits[neg].atom;
  if (term_ext(eq) != term_ext(neq)) {
    return;
  }
  if (ec->n_lits + dc->n_lits - 2u > g_fol_lit_limit) {
    fol_lost(FOL_LOST_LITS);
    return;
  }
  u32 x = term_ext(term_ctr_at(eq, 0u)), y = term_ext(term_ctr_at(eq, 1u));
  if (x >= CNF_VG_OFF || y >= CNF_VG_OFF) {
    fol_lost(FOL_LOST_VARS);
    return;
  }
  for (u32 flip = 0u; flip < 2u; flip++) {
    CnfVgMark mark = cnf_vg_mark(s);
    FolSubst sub = {{0}};
    sub.bindings[x] = thvm_rename_vars(term_ctr_at(neq, flip), CNF_VG_OFF);
    sub.bindings[y] = thvm_rename_vars(term_ctr_at(neq, flip ^ 1u), CNF_VG_OFF);
    FolLit out[FOL_MAX_LITS];
    u32 n = 0u;
    cnf_vg_ren_reset(vg);
    for (u32 k = 0u; k < ec->n_lits; k++) {
      u32 j = vg->ord[e][k];
      if (j != pos) {
        out[n++] = cnf_vg_lit(vg, ec->lits[j], 0u, &sub);
      }
    }
    for (u32 k = 0u; k < dc->n_lits; k++) {
      u32 j = vg->ord[d][k];
      if (j != neg) {
        out[n++] = cnf_vg_lit(vg, dc->lits[j], CNF_VG_OFF, &sub);
      }
    }
    cnf_vg_emit(s, cnf_vg_clause(out, n), FOL_INF_RESOLVE, e, d, mark);
  }
}

static void fol_extensionality(CnfState *s, u32 g) {
  CnfVgen *vg = s->vgen;
  if (g >= vg->ext_cap) {
    return;
  }
  if (vg->ext[g].pivot) {
    for (u32 p = vg->ext_head[1]; p && cnf_scan_running(s); p = vg->ext[p - 1u].next[1]) {
      u32 d = p - 1u;
      for (u32 i = 0u; i < vg->nsel[d]; i++) {
        u32 neg = vg->ord[d][i];
        FolLit l = vg->cl[d]->lits[neg];
        if (l.sign && fol_atom_is_eq(l.atom)) {
          cnf_vg_ext_pair(s, g, d, neg);
        }
      }
    }
  }
  for (u32 i = 0u; vg->ext_head[0] && i < vg->nsel[g]; i++) {
    u32 neg = vg->ord[g][i];
    FolLit l = vg->cl[g]->lits[neg];
    if (l.sign && fol_atom_is_eq(l.atom)) {
      for (u32 p = vg->ext_head[0]; p && cnf_scan_running(s); p = vg->ext[p - 1u].next[0]) {
        cnf_vg_ext_pair(s, p - 1u, g, neg);
      }
    }
  }
}
