// Unit-resulting resolution in Vampire's order (Inferences/URResolution.cpp):
// the literals of an active clause are resolved against active units, best
// literal first and breadth first, until all of them or all but one are gone.

// One partly resolved clause.  A resolved literal's atom is 0.
typedef struct CnfUrrItem {
  struct CnfUrrItem *next;   // the list of a level, then of the conclusions
  struct CnfUrrItem *up;     // the item this one was made from
  u32    refs;
  u32    base;               // the clause it started from
  u32    unit;               // the unit resolved to make it, or FOL_NO_PARENT
  u32    n;
  u8     all;                // no literal may stay
  u8     one;                // at most one literal has variables
  FolLit lits[];
} CnfUrrItem;

typedef struct {
  CnfUrrItem  *head;
  CnfUrrItem **tail;
  u32          n;
} CnfUrrList;

static void cnf_urr_drop(CnfUrrItem *it) {
  while (it != NULL && --it->refs == 0u) {
    CnfUrrItem *up = it->up;
    free(it);
    it = up;
  }
}

static void cnf_urr_push(CnfUrrList *l, CnfUrrItem *it) {
  it->next = NULL;
  *l->tail = it;
  l->tail  = &it->next;
  l->n++;
}

static CnfUrrItem *cnf_urr_copy(CnfUrrItem *up, u32 unit) {
  CnfUrrItem *it = (CnfUrrItem *)malloc(sizeof *it + (size_t)up->n * sizeof(FolLit));
  if (it == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return NULL;
  }
  memcpy(it, up, sizeof *it + (size_t)up->n * sizeof(FolLit));
  it->up   = up;
  it->unit = unit;
  it->refs = 1u;
  up->refs++;
  return it;
}

static void cnf_urr_one(CnfUrrItem *it) {
  u32 n = 0u;
  for (u32 i = 0u; i < it->n && n < 2u; i++) {
    n += it->lits[i].atom != 0u && !cnf_term_is_ground(it->lits[i].atom, 0u);
  }
  it->one = n <= 1u;
}

static CnfUrrItem *cnf_urr_item(CnfState *s, u32 id, const FolClause *c) {
  if (s->cnvars[id] > CNF_VG_OFF) {
    fol_lost(FOL_LOST_VARS);
    return NULL;
  }
  CnfUrrItem *it = (CnfUrrItem *)malloc(sizeof *it + (size_t)c->n_lits * sizeof(FolLit));
  if (it == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return NULL;
  }
  *it = (CnfUrrItem){ .refs = 1u, .base = id, .unit = FOL_NO_PARENT, .n = c->n_lits,
                      .all = s->urr_mode == 1u || c->n_lits < 2u };
  for (u32 i = 0u; i < c->n_lits; i++) {
    it->lits[i] = c->lits[s->vgen->ord[id][i]];
  }
  cnf_urr_one(it);
  return it;
}

static Term cnf_urr_swap(Term eq) {
  Term ba[2] = { term_ctr_at(eq, 1u), term_ctr_at(eq, 0u) };
  return term_new_ctr(term_ext(eq), ba, 2u);
}

// Literal k of `it` against literal `atom` of an active clause: the rest of
// the item under the unifier, NULL when there is none.
static CnfUrrItem *cnf_urr_step(CnfState *s, CnfUrrItem *it, u32 k, Term mine, Term atom, u32 unit) {
  CnfVgen *vg = s->vgen;
  FolSubst sb = {{0}};
  if (!fol_unify(mine, thvm_rename_vars(atom, CNF_VG_OFF), &sb)) {
    return NULL;
  }
  CnfUrrItem *r = cnf_urr_copy(it, unit);
  if (r == NULL) {
    return NULL;
  }
  r->lits[k].atom = 0u;
  if (r->one) {
    return r;
  }
  cnf_vg_ren_reset(vg);
  for (u32 i = 0u; i < r->n; i++) {
    if (r->lits[i].atom != 0u) {
      r->lits[i] = cnf_vg_lit(vg, r->lits[i], 0u, &sb);
    }
  }
  if (!vg->lost && vg->n_out > CNF_VG_OFF) {
    vg->lost = 1u + FOL_LOST_VARS;
  }
  if (vg->lost) {
    fol_lost((FolLostWhy)(vg->lost - 1u));
    vg->lost = 0u;
    cnf_urr_drop(r);
    return NULL;
  }
  cnf_urr_one(r);
  return r;
}

static void cnf_urr_first(void *ctx, const VtEnt *e) {
  CnfVgen *vg = (CnfVgen *)ctx;
  cnf_vg_hit(vg, e);
  vg->vt->stop = 1u;
}

// The entries of tree `kind` that unify with the complement of l; an
// equation also asks with its sides exchanged (LiteralSubstitutionTree).
static VtEnt *cnf_urr_query(CnfVgen *vg, u32 kind, FolLit l, Term atom, u8 first, u32 *nh) {
  *nh = 0u;
  VtTree *t = cnf_vg_lit_tree(vg, kind, l.atom, (u8)(l.sign ^ 1u), 0u);
  if (t == NULL) {
    return NULL;
  }
  vg->n_hit = 0u;
  fol_vt_unify_lit(vg->vt, t, atom, first ? cnf_urr_first : cnf_vg_hit, vg);
  return cnf_vg_snap(vg, nh);
}

// The unresolved literal to take next moves to position k.
static void cnf_urr_best(CnfUrrItem *it, u32 k) {
  if (it->n - k == 1u) {
    return;
  }
  u32 best = k;
  i32 most = INT32_MIN;
  for (u32 i = k; i < it->n; i++) {
    Term a = it->lits[i].atom;
    i32  v = (i32)cnf_term_symcount(a) - (i32)cnf_vsel_distinct_vars(a);
    if (v > most) {
      most = v;
      best = i;
    }
  }
  FolLit l = it->lits[k];
  it->lits[k] = it->lits[best];
  it->lits[best] = l;
}

// One level of the search: every item leaves its literal k, once, or
// resolves it with each unit.  Outside urr=full an item with a single
// literal that has variables takes the first unit only.
static void cnf_urr_level(CnfState *s, CnfUrrList *level, u32 k) {
  CnfVgen    *vg = s->vgen;
  CnfUrrItem *it = level->head;
  *level = (CnfUrrList){ .tail = &level->head };
  while (it != NULL) {
    CnfUrrItem *next = it->next;
    if (cnf_scan_running(s)) {
      cnf_urr_best(it, k);
      if (!it->all) {
        CnfUrrItem *c = cnf_urr_copy(it, FOL_NO_PARENT);
        if (c != NULL) {
          c->all = 1u;
          cnf_urr_push(level, c);
        }
      }
      FolLit l = it->lits[k];
      u8 single = s->urr_mode != 2u && it->one, found = 0u;
      u32 sides = term_tag(l.atom) != TAG_CTR ? 0u : fol_atom_is_eq(l.atom) ? 2u : 1u;
      for (u32 side = 0u; side < sides && !found; side++) {
        Term mine = side ? cnf_urr_swap(l.atom) : l.atom;
        // The first entry can fail on a variable limit: then ask for all.
        for (u8 only = single;; only = 0u) {
          u32 nh;
          VtEnt *hits = cnf_urr_query(vg, CNF_VG_UNIT, l, mine, only, &nh);
          for (u32 h = 0u; h < nh && !found && cnf_scan_running(s); h++) {
            const FolClause *u = cnf_vg_partner(s, vg, hits[h].id);
            CnfUrrItem *r = u == NULL ? NULL : cnf_urr_step(s, it, k, mine, u->lits[0].atom, hits[h].id);
            if (r != NULL) {
              cnf_urr_push(level, r);
              found = single;
            }
          }
          free(hits);
          if (found || !only || nh == 0u) {
            break;
          }
        }
      }
    }
    cnf_urr_drop(it);
    it = next;
  }
}

// Every way to resolve the literals of `it` from position k on.
static void cnf_urr_expand(CnfState *s, CnfUrrItem *it, u32 k, CnfUrrList *done) {
  CnfUrrList level;
  level.head = NULL;
  level.tail = &level.head;
  level.n    = 0u;
  u32 n = it->n;
  cnf_urr_push(&level, it);
  for (; k < n && level.head != NULL; k++) {
    cnf_urr_level(s, &level, k);
  }
  for (CnfUrrItem *c = level.head; c != NULL;) {
    CnfUrrItem *next = c->next;
    cnf_urr_push(done, c);
    c = next;
  }
}

// A proof step for item `it`, made from premise `from`.
static i32 cnf_urr_record(CnfState *s, const CnfUrrItem *it, u32 from) {
  FolClause *c = fol_clause_new(it->n);
  if (c == NULL) {
    return -1;
  }
  u32 n = 0u;
  for (u32 i = 0u; i < it->n; i++) {
    if (it->lits[i].atom != 0u) {
      c->lits[n++] = it->lits[i];
    }
  }
  c->n_lits = n;
  s->fdi_hold = 1u;
  i32 id = cnf_urr_parent(s, c, FOL_INF_RESOLVE, from, it->unit);
  s->fdi_hold = 0u;
  fol_clause_free(c);
  return id;
}

// The conclusion of `it` joins the queue, its earlier steps as retired
// binary resolutions.
static void cnf_urr_conclude(CnfState *s, const CnfUrrItem *it, u64 num) {
  const CnfUrrItem *step[FOL_MAX_LITS];
  u32 n = 0u;
  for (const CnfUrrItem *p = it; p != NULL; p = p->up) {
    if (p->unit != FOL_NO_PARENT) {
      step[n++] = p;
    }
  }
  u32 from = it->base;
  while (n > 1u) {
    i32 id = cnf_urr_record(s, step[--n], from);
    if (id < 0) {
      fol_lost(FOL_LOST_ALLOC);
      return;
    }
    from = (u32)id;
  }
  CnfVgMark m = cnf_vg_mark(s);
  FolLit out[1];
  u32 no = 0u;
  cnf_vg_ren_reset(s->vgen);
  for (u32 i = 0u; i < it->n; i++) {
    if (it->lits[i].atom != 0u) {
      out[no++] = cnf_vg_lit(s->vgen, it->lits[i], 0u, NULL);
    }
  }
  cnf_vg_emit_num(s, cnf_vg_clause(out, no), FOL_INF_RESOLVE, from, step[0]->unit, m, num);
}

// The given's unit-resulting resolutions: from its own literals, and for a
// unit from every active clause holding a literal it resolves.  Vampire
// numbers them as it builds them and queues the last one first.
static void fol_urr(CnfState *s, u32 g, const FolClause *gc) {
  CnfVgen *vg = s->vgen;
  CnfVgMark m = cnf_vg_mark(s);
  CnfUrrList done;
  done.head = NULL;
  done.tail = &done.head;
  done.n    = 0u;
  CnfUrrItem *it = gc->n_lits ? cnf_urr_item(s, g, gc) : NULL;
  if (it != NULL) {
    cnf_urr_expand(s, it, 0u, &done);
  }
  FolLit l = gc->lits[0];
  u32 sides = gc->n_lits != 1u || term_tag(l.atom) != TAG_CTR ? 0u : fol_atom_is_eq(l.atom) ? 2u : 1u;
  for (u32 side = 0u; side < sides; side++) {
    Term mine = side ? cnf_urr_swap(l.atom) : l.atom;
    u32 nh;
    VtEnt *hits = cnf_urr_query(vg, CNF_VG_NONUNIT, l, mine, 0u, &nh);
    for (u32 h = 0u; h < nh && cnf_scan_running(s); h++) {
      const FolClause *c = cnf_vg_partner(s, vg, hits[h].id);
      it = c == NULL ? NULL : cnf_urr_item(s, hits[h].id, c);
      if (it == NULL) {
        continue;
      }
      u32 k = 0u;
      while (vg->ord[hits[h].id][k] != hits[h].lit) {
        k++;
      }
      FolLit t = it->lits[0];
      it->lits[0] = it->lits[k];
      it->lits[k] = t;
      Term theirs = it->lits[0].atom;
      if (side) {
        theirs = cnf_urr_swap(theirs);
      }
      CnfUrrItem *r = cnf_urr_step(s, it, 0u, theirs, l.atom, g);
      cnf_urr_drop(it);
      if (r != NULL) {
        cnf_urr_expand(s, r, 1u, &done);
      }
    }
    free(hits);
  }
  CnfUrrItem **all = (CnfUrrItem **)malloc((size_t)(done.n + 1u) * sizeof *all);
  if (all == NULL) {
    fol_lost(FOL_LOST_ALLOC);
  }
  u32 n = 0u, n0 = s->n, first = vg->cidx;
  for (it = done.head; it != NULL;) {
    CnfUrrItem *next = it->next;
    if (all != NULL) {
      all[n++] = it;
    } else {
      cnf_urr_drop(it);
    }
    it = next;
  }
  vg->cidx += n;
  u32 pend = vg->n_pend;
  while (n > 0u) {
    n--;
    if (cnf_scan_running(s)) {
      cnf_urr_conclude(s, all[n], CNF_VG_ACT(vg->act) | (first + n + 1u));
    }
    cnf_urr_drop(all[n]);
  }
  free(all);
  u8 packed = 1u;
  for (; pend < vg->n_pend; pend++) {
    packed &= vg->pend[pend].at != CNF_VG_UNPACKED;
  }
  if (packed) {
    cnf_reclaim_consider(s, n0, m.mark, m.gc, m.kbo);
  }
}
