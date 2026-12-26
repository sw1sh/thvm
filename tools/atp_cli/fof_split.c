// ===================================================================
// k-bounded ground case splitting (AVATAR-lite, --fof-split)
// ===================================================================
//
// SOUNDNESS.  Let S = H u {D_1..D_m} be the clausified set with H
// Horn and each D_j = N_j v P_j1 v ... v P_jw -- N_j the negative
// literals, every P_ji positive and GROUND.  A branch b picks one
// positive per or-clause: S_b = H u {N_j v P_jb(j) : all j}.  Each
// branch clause keeps ONE positive, so S_b is Horn; and every branch
// clause entails its or-clause (fewer disjuncts), so S_b |= S: a
// branch is a STRENGTHENING, and one refuted branch alone proves
// nothing.  Exhaustiveness is where groundness enters: take M |= S
// and any j.  Either M |= P_ji for some i -- a truth value
// independent of the clause's universally quantified variables,
// exactly because P_ji is ground -- and then M |= all(N_j v P_ji);
// or M falsifies every P_ji, forcing M |= all(N_j), and then M
// satisfies EVERY branch clause of D_j.  Either way M satisfies some
// branch clause of every D_j simultaneously, i.e. M |= S_b for some
// b.  Contrapositive: all branches unsatisfiable => S unsatisfiable.
// (For a NON-ground positive the first case breaks: M may satisfy
// different disjuncts at different instances, satisfying D_j while
// falsifying every universally quantified branch clause.  The AGT
// trichotomy axiom less(X,Y) | less(Y,X) | X = Y is exactly such a
// clause -- the gate detects it and the lane exits.)
//
// MECHANICS.  The parent detects the shape during pass B, skips the
// clausal pre-pass, and (from main, after the Horn-release early
// exits) runs one child process per branch SEQUENTIALLY, each with
// remaining-wall / branches-left: the run_schedule re-exec pattern,
// so every knob env inherits; THVM_ATP_FOF_BRANCH carries the picks.
// A child re-clausifies identically, emits each or-clause as the
// Horn clause (negatives + picked positive) -- the pure-Horn lanes
// then get the whole problem -- and exits 0 only on refutation.  The
// first open branch short-circuits the case analysis to GaveUp.
//
// PROVENANCE (--proof).  A child's branch-clause leaves cite an
// avatar-shaped assumption chain (prov_src_citation PROV_SPLIT):
//   fof(spl<j>_<i>, definition, (spl<j>_<i> <=> <P_ji>),
//       introduced(definition, [new_symbols(naming, [spl<j>_<i>])],
//                  [avatar_definition])).
//   cnf(c<k>s<i>, plain, <branch clause>,
//       inference(avatar_split_clause, [status(thm)],
//                 [c<k>, spl<j>_<i>])).
// and the parent stitches the child Proof blocks, renames each
// branch's terminal record br<b>_*, then closes the DAG with the
// split clauses over the spl names, one avatar_contradiction_clause
// per branch, and a final avatar_sat_refutation $false -- the
// Vampire record shapes, checkable by tools/casc/proof_dag_check.py.

#define FOF_SPLIT_MAX_OR   8    // detection cap (--fof-split-k <= this)
#define FOF_SPLIT_MAX_POS  8    // per-or-clause width cap
#define FOF_SPLIT_MAX_BR   64   // branch-product cap

#include <float.h>
#include <limits.h>

typedef struct {
  int   cnf_ix;                      // clausified-clause index (c<k>)
  int   width;                       // positive-literal count
  char *pi_text[FOF_SPLIT_MAX_POS];  // ground positive texts  (--proof)
} FofSplitOr;
static FofSplitOr g_fof_split_or[FOF_SPLIT_MAX_OR];
static int g_fof_split_nor     = 0;  // or-clauses seen (or-ordinal)
static int g_fof_split_unfit   = 0;  // a shape gate failed
static int g_fof_split_pending = 0;  // parent: orchestrate after load
static int g_fof_split_child   = 0;  // THVM_ATP_FOF_BRANCH present
static int g_fof_split_choice[FOF_SPLIT_MAX_OR];
static int g_fof_split_nchoice = 0;

static int fof_split_mode(void) {
  const char *e = getenv("THVM_ATP_FOF_SPLIT");
  return (e == NULL || *e == '\0') ? 0 : atoi(e);
}

static int fof_split_k(void) {
  const char *e = getenv("THVM_ATP_FOF_SPLIT_K");
  int k = (e != NULL && *e != '\0') ? atoi(e) : 4;
  if (k < 1) k = 1;
  if (k > FOF_SPLIT_MAX_OR) k = FOF_SPLIT_MAX_OR;
  return k;
}

static u8 fof_term_is_ground(Term t) {
  if (term_tag(t) == TAG_FVR) return 0u;
  if (term_tag(t) != TAG_CTR) return 1u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++)
    if (!fof_term_is_ground(term_ctr_at(t, i))) return 0u;
  return 1u;
}

// Child init: parse THVM_ATP_FOF_BRANCH ("i0,i1,..." -- the picked
// positive per or-clause, in pass-B scan order).
static void fof_split_read_branch(void) {
  const char *b = getenv("THVM_ATP_FOF_BRANCH");
  g_fof_split_child = (b != NULL && *b != '\0');
  g_fof_split_nchoice = 0;
  if (!g_fof_split_child) return;
  const char *p = b;
  while (*p != '\0' && g_fof_split_nchoice < FOF_SPLIT_MAX_OR) {
    g_fof_split_choice[g_fof_split_nchoice++] = atoi(p);
    const char *cma = strchr(p, ',');
    if (cma == NULL) break;
    p = cma + 1;
  }
}

// Branch-clause text: the or-clause's (classified) negative literals
// plus the picked positive -- prov_clause_text on a synthetic clause.
static char *fof_split_branch_text(FolClause *cl, int pos_lit) {
  FolLit lits[FOL_WIDE_LITS];
  u32 n = 0;
  for (u32 i = 0; i < cl->n_lits; i++) {
    if (cl->lits[i].sign != 1u) continue;
    Term l, r;
    if (fof_lit_classify(&cl->lits[i], &l, &r) != FOF_LIT_PAIR) continue;
    if (n < FOL_WIDE_LITS) lits[n++] = cl->lits[i];
  }
  if (n < FOL_WIDE_LITS) lits[n++] = cl->lits[pos_lit];
  FolClause tmp = { lits, n };
  return prov_clause_text(&tmp);
}

// Parent-side scan, called per or-clause during pass B: record the
// stash and evaluate the shape gates (width cap, GROUND positives).
// pos_src maps the classified positive index to the clause's literal.
static void fof_split_scan_or(FolClause *cl, int cnf_ix,
                              const int *pos_src, int npos) {
  if (g_fof_split_nor >= FOF_SPLIT_MAX_OR || npos > FOF_SPLIT_MAX_POS) {
    g_fof_split_unfit = 1;
    return;
  }
  FofSplitOr *so = &g_fof_split_or[g_fof_split_nor];
  memset(so, 0, sizeof *so);
  so->cnf_ix = cnf_ix;
  so->width = npos;
  for (int i = 0; i < npos; i++) {
    const FolLit *pl = &cl->lits[pos_src[i]];
    if (!fof_term_is_ground(pl->atom)) { g_fof_split_unfit = 1; return; }
    if (g_cli_want_proof) {
      FolLit one = *pl;
      FolClause tmp = { &one, 1u };
      so->pi_text[i] = prov_clause_text(&tmp);
    }
  }
  g_fof_split_nor++;
}

// A provenance table twice as long.  Without the memory for it the lane ends,
// and the table and its counts stay as they are.
static void *prov_table_grow(void *table, int *cap, int first, size_t size) {
  int   n = *cap == 0 ? first : 2 * *cap;
  void *t = realloc(table, (size_t)n * size);
  if (t == NULL) {
    tp_giveup("out of memory for the provenance records");
  }
  *cap = n;
  return t;
}

// --- avatar-shaped branch-assumption provenance (--proof) ------------
typedef struct {
  int   cnf_ix, orj, pick;
  char *pi_text;   // the picked ground positive
  char *br_text;   // the branch clause (negatives + picked positive)
  int   emitted;
} ProvSplit;
static ProvSplit *g_prov_split = NULL;
static int g_prov_nsplit = 0, g_prov_split_cap = 0;

static int prov_split_new(FolClause *cl, int cnf_ix, int orj,
                          int pick, int pos_lit) {
  if (g_prov_nsplit >= g_prov_split_cap) {
    g_prov_split = prov_table_grow(g_prov_split, &g_prov_split_cap, 8, sizeof *g_prov_split);
  }
  ProvSplit *sp = &g_prov_split[g_prov_nsplit];
  memset(sp, 0, sizeof *sp);
  sp->cnf_ix = cnf_ix;
  sp->orj    = orj;
  sp->pick   = pick;
  FolLit one = cl->lits[pos_lit];
  FolClause tmp = { &one, 1u };
  sp->pi_text = prov_clause_text(&tmp);
  sp->br_text = fof_split_branch_text(cl, pos_lit);
  if (sp->pi_text == NULL || sp->br_text == NULL) return -1;
  return g_prov_nsplit++;
}

// --- capture (called from tp_fof_load) --------------------------------
static int prov_rec_new(const char *name, size_t name_len,
                        const char *role, const char *text, int src_cnf) {
  if (g_prov_nrec >= g_prov_rec_cap) {
    g_prov_rec = prov_table_grow(g_prov_rec, &g_prov_rec_cap, 256, sizeof *g_prov_rec);
  }
  ProvRec *r = &g_prov_rec[g_prov_nrec];
  memset(r, 0, sizeof *r);
  r->name = prov_strdup_norm(name, name_len);
  r->role = strdup(role);
  r->text = prov_strdup_norm(text, strlen(text));
  r->src_cnf = src_cnf;
  return g_prov_nrec++;
}

static void prov_rec_stage(int rec, int is_conj, Term orig_f, Term nnf, Term sk,
                           u32 sk0, u32 skn, u32 ts0, u32 tsn, int tseitin) {
  if (rec < 0 || rec >= g_prov_nrec) return;
  ProvRec *r = &g_prov_rec[rec];
  r->is_conj = is_conj;
  r->t_orig = orig_f;
  r->t_nnf = nnf;
  r->t_sk  = sk;
  r->sk0 = sk0; r->skn = skn;
  r->ts0 = ts0; r->tsn = tsn;
  r->tseitin = tseitin;
  r->ts = g_fol_ts_keep && tsn > ts0 ? (ProvName *)calloc(tsn - ts0, sizeof *r->ts) : NULL;
  for (u32 s = ts0; r->ts != NULL && s < tsn; s++) {
    r->ts[s - ts0].t = g_fol_ts_def[s];
  }
}

// The names of the record's variable ids 0 .. nv-1, from the parse's pc_vname,
// in one block.
static void prov_rec_names(int rec, char *const *names, int nv) {
  if (rec < 0 || rec >= g_prov_nrec || names == NULL || nv <= 0) {
    return;
  }
  size_t bytes = 0u;
  for (int i = 0; i < nv; i++) {
    bytes += names[i] != NULL ? strlen(names[i]) + 1u : 0u;
  }
  char **to = malloc((size_t)nv * sizeof *to + bytes);
  if (to == NULL) {
    return;
  }
  char *at = (char *)(to + nv);
  for (int i = 0; i < nv; i++) {
    to[i] = NULL;
    if (names[i] != NULL) {
      size_t n = strlen(names[i]) + 1u;
      to[i] = memcpy(at, names[i], n);
      at += n;
    }
  }
  g_prov_rec[rec].vnames = to;
  g_prov_rec[rec].nv     = nv;
}

// A definition or a half made from record `of` keeps its variables, so it
// shares their names: copies outlived every lane that clausifies for itself.
static void prov_rec_names_of(int rec, int of) {
  if (rec >= 0 && rec < g_prov_nrec) {
    g_prov_rec[rec].vnames = g_prov_rec[of].vnames;
    g_prov_rec[rec].nv     = g_prov_rec[of].nv;
  }
}

// Compare the parsed input before its handles expire. A CNF unit has
// already been universally closed by the reader.
static u8 prov_original_unit(int rec, const FolClause *clause) {
  if (rec < 0 || rec >= g_prov_nrec || clause == NULL || clause->n_lits != 1u ||
      g_prov_lift != NULL || g_te_native_neq != 0) {
    return 0u;
  }
  const ProvRec *r = &g_prov_rec[rec];
  if (!r->src_cnf || r->is_conj || r->pd_on || r->pd_parent || r->nm_sym || r->nm_ndef ||
      r->sk0 != r->skn || r->ts0 != r->tsn || r->name == NULL || !r->name[0] ||
      r->role == NULL || r->text == NULL || prov_intro_at(r->name, r->input) != NULL) {
    return 0u;
  }
  Term f = r->t_orig;
  while (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_ALL && term_ctr_n(f) == 2u) {
    f = term_ctr_at(f, 1u);
  }
  u8 neg = term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_NOT && term_ctr_n(f) == 1u;
  if (neg) {
    f = term_ctr_at(f, 0u);
  }
  return fol_atom_is_eq(f) && cnf_la_variant((FolLit){f, neg}, clause->lits[0]);
}

// The text of clause c of the load, and of pre, the clause before equality
// resolution with deletion (fof_erd_inputs), when not NULL.
static void prov_serialize_cnf(int c, const FolClause *clause, const FolClause *pre) {
  ProvCnf *p = &g_prov_cnf[c];
  p->text = prov_clause_text(clause);
  if (pre != NULL) {
    p->pre = prov_clause_text(pre);
    if (p->pre == NULL) {
      p->text = NULL;
    }
  } else if (cli_shorten_proof() || !p->text) {
    // A large unit may exceed the serializer. A checked original
    // record can still serve as its exact CNF leaf.
    p->original_unit = prov_original_unit(p->rec, clause);
  }
}

// The texts of a record's formulas while its stage terms live; own_text says
// the record alone holds its text.
static void prov_serialize_rec(ProvRec *pr, u8 own_text) {
  if ((g_te_native_neq > 0 || pr->nm_sym != 0u || pr->pd_parent != 0) && pr->t_orig != 0) {
    char *orig_txt = prov_formula_text(pr->t_orig, pr);
    if (orig_txt != NULL || pr->nm_sym != 0u || pr->pd_parent != 0) {
      if (own_text) {
        free(pr->text);
      }
      pr->text = orig_txt;
    }
  }
  if (pr->t_pd != 0) {
    pr->pd = prov_formula_text(pr->t_pd, pr);
  }
  if (pr->t_named != 0) {
    pr->named = prov_formula_text(pr->t_named, pr);
  }
  if (pr->t_ennf != 0) {
    pr->ennf = prov_formula_text(pr->t_ennf, pr);
  }
  if (pr->t_nnf != 0) {
    pr->nnf = prov_formula_text(pr->t_nnf, pr);
  }
  if (pr->t_sk != 0 && pr->t_sk != pr->t_nnf) {
    pr->sk = prov_formula_text(pr->t_sk, pr);
  }
  for (u32 i = 0u; pr->ts != NULL && i < pr->tsn - pr->ts0; i++) {
    if (pr->ts[i].t != 0) {
      pr->ts[i].text = prov_formula_text(pr->ts[i].t, pr);
      pr->ts[i].t = 0;
    }
  }
  pr->t_orig = pr->t_nnf = pr->t_sk = pr->t_named = pr->t_pd = pr->t_ennf = 0;
}

// Pass-B serialization: fresh symbol names are final, stage terms
// still live.  Fills the per-record formula texts and the per-clause
// CNF texts (g_prov_cnf parallels the load-time cls[] array).
static void prov_serialize_all(FolClause **cls, const int *cls_rec, int ncl,
                               FolClause *const *erd_pre) {
  g_prov_cnf = (ProvCnf *)calloc((size_t)(ncl + 1), sizeof(ProvCnf));
  if (g_prov_cnf == NULL) { g_prov_on = 0; return; }
  g_prov_ncnf = ncl;
  for (int c = 0; c < ncl; c++) {
    g_prov_cnf[c].rec = (cls_rec != NULL) ? cls_rec[c] : -1;
    prov_serialize_cnf(c, cls[c], erd_pre != NULL ? erd_pre[c] : NULL);
  }
  for (int r = 0; r < g_prov_nrec; r++) {
    prov_serialize_rec(&g_prov_rec[r], 1u);
  }
}

// The texts a lane that clausified the formulas itself owes (fof_lane.c).
static void fof_lane_fill_cnf(int k);
static void fof_lane_fill_rec(int rec);

// --- transform capture (def-unfold / equals-goal) ----------------------
static int prov_def_new(const TpClause *cl) {
  if (g_prov_ndef >= g_prov_def_cap) {
    g_prov_def = prov_table_grow(g_prov_def, &g_prov_def_cap, 16, sizeof *g_prov_def);
  }
  ProvDef *d = &g_prov_def[g_prov_ndef];
  memset(d, 0, sizeof *d);
  d->lhs = strdup(cl->lhs);
  d->rhs = strdup(cl->rhs);
  d->kind = cl->prov_kind;
  d->ix   = cl->prov_ix;
  return g_prov_ndef++;
}

static int prov_unf_new(const TpClause *cl) {
  if (g_prov_nunf >= g_prov_unf_cap) {
    g_prov_unf = prov_table_grow(g_prov_unf, &g_prov_unf_cap, 64, sizeof *g_prov_unf);
  }
  ProvUnf *u = &g_prov_unf[g_prov_nunf];
  memset(u, 0, sizeof *u);
  u->lhs = strdup(cl->lhs);
  u->rhs = strdup(cl->rhs);
  u->neg = cl->neg;
  u->kind = cl->prov_kind;
  u->ix   = cl->prov_ix;
  return g_prov_nunf++;
}

static void prov_unf_add_def(int unf, int def) {
  if (unf < 0 || unf >= g_prov_nunf || def < 0) return;
  ProvUnf *u = &g_prov_unf[unf];
  for (int i = 0; i < u->n_defs; i++) if (u->defs[i] == def) return;
  if (u->n_defs < (int)(sizeof u->defs / sizeof u->defs[0]))
    u->defs[u->n_defs++] = def;
}

static int prov_eqg_new(const TpClause *cl) {
  if (g_prov_neqg >= g_prov_eqg_cap) {
    g_prov_eqg = prov_table_grow(g_prov_eqg, &g_prov_eqg_cap, 16, sizeof *g_prov_eqg);
  }
  ProvEqg *e = &g_prov_eqg[g_prov_neqg];
  memset(e, 0, sizeof *e);
  e->lhs = strdup(cl->lhs);
  e->rhs = strdup(cl->rhs);
  e->kind = cl->prov_kind;
  e->ix   = cl->prov_ix;
  return g_prov_neqg++;
}

// --- conversion-chain emission -----------------------------------------
// prov_emit_rec prints the record's fof chain (once); prov_rec_last
// names the chain's last node.  prov_emit_cnf adds the cnf record.
// All return 0 when the capture is incomplete (serialization failed),
// in which case the caller falls back to the legacy file() citation.

static void prov_rec_last(const ProvRec *r, int rec, char *buf, size_t cap) {
  if (r->sk != NULL)       snprintf(buf, cap, "f%d_sk", rec);
  else if (r->nnf != NULL) snprintf(buf, cap, "f%d_nnf", rec);
  else if (r->is_conj)     snprintf(buf, cap, "f%d_neg", rec);
  else                     snprintf(buf, cap, "f%d", rec);
}

// The Skolem functions from..to-1 that text mentions, as its new symbols. The
// one of a variable the formula never uses is not among them.
static int prov_emit_skolems(FILE *fp, const char *text, u32 from, u32 to) {
  u8 *seen = (u8 *)calloc(to - from, 1u);
  if (seen == NULL) {
    return 0;
  }
  size_t      np = strlen(g_fof_sk_prefix);
  const char *sep = ", new_symbols(skolem, [";
  for (const char *p = strstr(text, g_fof_sk_prefix); p != NULL; p = strstr(p, g_fof_sk_prefix)) {
    u8 start = p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
    p += np;
    if (start && isdigit((unsigned char)*p)) {
      char         *end;
      unsigned long s = strtoul(p, &end, 10);
      if (s >= from && s < to && !isalnum((unsigned char)*end) && *end != '_') {
        seen[s - from] = 1u;
      }
      p = end;
    }
  }
  for (u32 s = from; s < to; s++) {
    if (seen[s - from]) {
      fprintf(fp, "%s%s%u", sep, g_fof_sk_prefix, s);
      sep = ",";
    }
  }
  if (sep[1] == '\0') {
    fprintf(fp, "])");
  }
  free(seen);
  return 1;
}

static int prov_emit_rec(FILE *fp, int rec) {
  if (rec < 0 || rec >= g_prov_nrec) return 0;
  fof_lane_fill_rec(rec);
  ProvRec *r = &g_prov_rec[rec];
  if (r->text == NULL || r->name == NULL || r->role == NULL) return 0;
  if (!r->src_cnf && r->nnf == NULL) return 0;
  if (r->emitted) return 1;
  r->emitted = 1;
  const char *form = r->src_cnf ? "cnf" : "fof";
  const char *intro = prov_intro_at(r->name, r->input);
  if (r->nm_sym != 0u) {
    // A definition's body names the group's earlier definitions.
    for (int q = r->nm_first; q < rec; q++) {
      if (!prov_emit_rec(fp, q)) return 0;
    }
    fprintf(fp, "fof(f%d, plain, %s, introduced(definition, "
                "[new_symbols(naming, [%s%u])])).\n",
            rec, r->text, g_fof_def_prefix, r->nm_sym - 1u);
  } else if (r->pd_parent != 0) {
    if (!prov_emit_rec(fp, r->pd_parent - 1)) return 0;
    fprintf(fp, "fof(f%d, plain, %s, inference(unused_predicate_definition_removal, "
                "[status(thm)], [f%d])).\n",
            rec, r->text, r->pd_parent - 1);
  } else if (intro != NULL) {
    fprintf(fp, "%s(f%d, %s, %s, %s).\n", form, rec, r->role, r->text, intro);
  } else {
    fprintf(fp, "%s(f%d, %s, %s, file('%s', %s)).\n",
            form, rec, r->role, r->text, g_cli_probpath,
            (r->name[0] != '\0') ? r->name : "unknown");
  }
  char prev[32];
  snprintf(prev, sizeof prev, "f%d", rec);
  if (r->is_conj) {
    fprintf(fp, "fof(f%d_neg, negated_conjecture, ~(%s), "
                "inference(negated_conjecture, [status(cth)], [%s])).\n",
            rec, r->text, prev);
    snprintf(prev, sizeof prev, "f%d_neg", rec);
  }
  if (r->pd_on) {
    if (r->pd == NULL) return 0;
    fprintf(fp, "fof(f%d_pd, plain, %s, inference(%s, [status(thm)], [%s])).\n", rec, r->pd,
            r->pd_naming ? "definition_half"
            : r->pd_on == 2 ? "pure_predicate_removal" : "unused_predicate_definition_removal", prev);
    snprintf(prev, sizeof prev, "f%d_pd", rec);
  }
  if (r->ennf != NULL) {
    fprintf(fp, "fof(f%d_ennf, plain, %s, inference(ennf_transformation, [status(thm)], [%s])).\n",
            rec, r->ennf, prev);
    snprintf(prev, sizeof prev, "f%d_ennf", rec);
  }
  if (r->nm_ndef > 0) {
    if (r->named == NULL) return 0;
    for (int q = r->nm_def0; q < r->nm_def0 + r->nm_ndef; q++) {
      if (!prov_emit_rec(fp, q)) return 0;
    }
    fprintf(fp, "fof(f%d_nm, plain, %s, inference(definition_folding, [status(thm)], [%s",
            rec, r->named, prev);
    for (int q = r->nm_def0; q < r->nm_def0 + r->nm_ndef; q++) {
      fprintf(fp, ", f%d", q);
    }
    fprintf(fp, "])).\n");
    snprintf(prev, sizeof prev, "f%d_nm", rec);
  }
  if (r->nnf != NULL) {
    fprintf(fp, "fof(f%d_nnf, plain, %s, "
                "inference(nnf_transformation, [status(thm)], [%s])).\n",
            rec, r->nnf, prev);
    snprintf(prev, sizeof prev, "f%d_nnf", rec);
  }
  if (r->sk != NULL) {
    fprintf(fp, "fof(f%d_sk, plain, %s, "
                "inference(skolemisation, [status(esa)",
            rec, r->sk);
    if (r->skn > r->sk0 && !prov_emit_skolems(fp, r->sk, r->sk0, r->skn)) return 0;
    fprintf(fp, "], [%s])).\n", prev);
  }
  return 1;
}

// A Tseitin definition symbol is NEW exactly once: on the first emitted
// record that mentions it.  Printing the record's whole [ts0,tsn) range on
// every clause it clausified into (the pre-2026-07-31 behaviour) repeated an
// identical 38-name list across all 8 CSR021+1 clauses and declared def36 as
// "new" on records that only USE it -- a checker verifying new-symbol
// freshness sees the symbol already in scope and rejects the annotation.
// `g_prov_newsym_seen` is the per-problem declared set; reset in tp_fof_load.
static unsigned char *g_prov_newsym_seen = NULL;
static u32            g_prov_newsym_cap  = 0;

static void prov_def_reset(void) {
  free(g_prov_newsym_seen);
  g_prov_newsym_seen = NULL;
  g_prov_newsym_cap  = 0;
}

// Claim `idx` for the record being emitted; 0 once some earlier record has.
static int prov_def_claim(u32 idx) {
  if (idx >= g_prov_newsym_cap) {
    u32 ncap = (g_prov_newsym_cap == 0u) ? 64u : g_prov_newsym_cap;
    while (idx >= ncap) ncap *= 2u;
    unsigned char *n = (unsigned char *)realloc(g_prov_newsym_seen, ncap);
    if (n == NULL) return 0;
    memset(n + g_prov_newsym_cap, 0, ncap - g_prov_newsym_cap);
    g_prov_newsym_seen = n;
    g_prov_newsym_cap  = ncap;
  }
  if (g_prov_newsym_seen[idx]) return 0;
  g_prov_newsym_seen[idx] = 1u;
  return 1;
}

// Does `text` mention <def_prefix><idx> as a whole token?  The trailing
// digit check keeps def3 from matching inside def36.
static int prov_def_mentions(const char *text, u32 idx) {
  char name[TP_NAME_LEN + 16];
  int  n = snprintf(name, sizeof name, "%s%u", g_fof_def_prefix, idx);
  if (n <= 0) return 0;
  for (const char *p = strstr(text, name); p != NULL;
       p = strstr(p + 1, name)) {
    char before = (p == text) ? '\0' : p[-1];
    char after  = p[n];
    if ((before == '\0' || (!isalnum((unsigned char)before) && before != '_'))
        && !isdigit((unsigned char)after)) {
      return 1;
    }
  }
  return 0;
}

// A typed proof defines the names of a clausification in steps of their own
// and cites those a clause has.  1 asks for them, 2 says some were printed.
static int g_prov_defs = 0;

// The definitions of rec's names in text, and of the names in those.
static int prov_emit_names(FILE *fp, int rec, const char *text) {
  ProvRec *r = &g_prov_rec[rec];
  for (u32 s = r->ts0; s < r->tsn; s++) {
    ProvName *d = &r->ts[s - r->ts0];
    if (d->emitted || !prov_def_mentions(text, s)) {
      continue;
    }
    d->emitted = 1;
    if (d->text == NULL || !prov_emit_names(fp, rec, d->text)) {
      return 0;
    }
    fprintf(fp, "fof(f%d_n%u, plain, %s, introduced(definition, "
                "[new_symbols(naming, [%s%u])])).\n",
            rec, s, d->text, g_fof_def_prefix, s);
    g_prov_defs = 2;
  }
  return 1;
}

static int prov_emit_cnf(FILE *fp, int k) {
  if (g_prov_cnf == NULL || k < 0 || k >= g_prov_ncnf) return 0;
  fof_lane_fill_cnf(k);
  ProvCnf *c = &g_prov_cnf[k];
  if (c->text == NULL) return 0;
  if (!prov_emit_rec(fp, c->rec)) return 0;
  if (c->emitted) return 1;
  c->emitted = 1;
  ProvRec *r = &g_prov_rec[c->rec];
  char last[32];
  prov_rec_last(r, c->rec, last, sizeof last);
  // A clause equality resolution with deletion changed is the cnf
  // record c<k>_pre and the resolution step c<k> after it.
  const char *ctext = (c->pre != NULL) ? c->pre : c->text;
  u8 defs = g_prov_defs != 0 && r->ts != NULL;
  if (defs && !prov_emit_names(fp, c->rec, ctext)) {
    return 0;
  }
  fprintf(fp, "cnf(c%d%s, plain, %s, inference(cnf_transformation, "
              "[status(%s)", k, (c->pre != NULL) ? "_pre" : "", ctext, defs ? "thm" : "esa");
  if (!defs && r->tseitin && r->tsn > r->ts0) {
    // Declare only the definitions THIS clause introduces: mentioned here,
    // and not already declared by an earlier-emitted clause.
    u32 first = 1u;
    for (u32 s = r->ts0; s < r->tsn; s++) {
      if (!prov_def_mentions(ctext, s)) continue;
      if (!prov_def_claim(s)) continue;
      fprintf(fp, "%s%s%u", first ? ", new_symbols(definition, [" : ",",
              g_fof_def_prefix, s);
      first = 0u;
    }
    if (!first) fprintf(fp, "])");
  }
  fprintf(fp, "], [%s", last);
  for (u32 s = r->ts0; defs && s < r->tsn; s++) {
    if (prov_def_mentions(ctext, s)) {
      fprintf(fp, ", f%d_n%u", c->rec, s);
    }
  }
  fprintf(fp, "])).\n");
  if (c->pre != NULL) {
    fprintf(fp, "cnf(c%d, plain, %s, inference(equality_resolution_with_deletion, "
                "[status(thm)], [c%d_pre])).\n", k, c->text, k);
  }
  return 1;
}

// Encodings still need their explicit transformation parents. Only direct
// uses of the clause can refer to an unchanged input under its c<k> name.
static int prov_emit_input(FILE *fp, int k) {
  if (g_prov_cnf != NULL && k >= 0 && k < g_prov_ncnf) {
    fof_lane_fill_cnf(k);
  }
  if (g_prov_cnf == NULL || k < 0 || k >= g_prov_ncnf || !g_prov_cnf[k].original_unit) {
    return prov_emit_cnf(fp, k);
  }
  ProvCnf *c = &g_prov_cnf[k];
  if (!c->emitted) {
    const ProvRec *r = &g_prov_rec[c->rec];
    fprintf(fp, "cnf(c%d, %s, %s, file('%s', %s)).\n", k, r->role, r->text,
            g_cli_probpath, r->name);
    c->emitted = 1;
  }
  return 1;
}

// Emit the source citation for one provenance-carrying unit into
// `src` (including the leading ", " and closing ")).\n"), printing
// whatever chain records it cites to `fp` first.  `neg` picks the
// disequation rendering for the emitted virtual leaves.  Returns 0
// (caller falls back to file()) when the chain is unavailable.
static int prov_src_citation(FILE *fp, int kind, int ix, char *src, size_t cap);

static int prov_emit_unf(FILE *fp, int ix) {
  if (g_prov_unf == NULL || ix < 0 || ix >= g_prov_nunf) return 0;
  ProvUnf *u = &g_prov_unf[ix];
  if (u->lhs == NULL || u->rhs == NULL) return 0;
  char inner[512];
  if (!u->emitted) {
    // Emit the pre-unfold clause and every definition used, each with
    // its OWN provenance source (file() for verbatim problem clauses).
    if (!prov_src_citation(fp, u->kind, u->ix, inner, sizeof inner)) return 0;
    fprintf(fp, "cnf(u%d, %s, %s %s %s%s", ix,
            u->neg ? "negated_conjecture" : "axiom",
            u->lhs, u->neg ? "!=" : "=", u->rhs, inner);
    for (int i = 0; i < u->n_defs; i++) {
      ProvDef *d = &g_prov_def[u->defs[i]];
      if (d->emitted) continue;
      if (d->lhs == NULL || d->rhs == NULL) return 0;
      if (!prov_src_citation(fp, d->kind, d->ix, inner, sizeof inner)) return 0;
      fprintf(fp, "cnf(d%d, axiom, %s = %s%s", u->defs[i], d->lhs, d->rhs, inner);
      d->emitted = 1;
    }
    u->emitted = 1;
  }
  return 1;
}

#ifndef THVM_TPTP_EMBEDDED
// --- Horn-release chain emission (PROV_HORN) ---------------------------
// A released unit the refutation cites materializes its derivation
// cone: every ancestor release as a cnf(h<k>, ...) hyper_resolution
// record and every input clause used (rule / fact / definitional-
// expansion axiom) as a cnf(hi<j>, ...) record with its own
// conversion-chain source.  Truncated records never reach here (the
// append pass excludes them from engine input), so a 0 return is a
// hard capture bug, not a fallback path.

static int prov_emit_hpc(FILE *fp, int j) {
  if (g_hpc == NULL || j < 0 || j >= g_hpc_n) return 0;
  HProvCls *pc = &g_hpc[j];
  if (pc->trunc || pc->l == NULL || pc->r == NULL) return 0;
  if (pc->emitted) return 1;
  char inner[512];
  if (!prov_src_citation(fp, pc->kind, pc->ix, inner, sizeof inner)) return 0;
  fprintf(fp, "cnf(hi%d, %s, %s = %s%s", j,
          pc->conj ? "negated_conjecture" : "axiom", pc->l, pc->r, inner);
  pc->emitted = 1;
  return 1;
}

// The parent list of release k: "hi<rule>, <facts...>, hi<defs...>,
// hi<dispatchers...>" -- the reducer ifeqN(X,X,Y[,Z]) = Y is applied
// implicitly by every decoded modus-ponens step, and the checker's
// entailment discharge needs it among the cited parents.
static int prov_horn_plist(int k, char *buf, size_t cap) {
  const HPr *p = &g_hpr[k];
  size_t o = (size_t)snprintf(buf, cap, "hi%d", p->rule);
  for (int i = 0; i < p->nf + p->nd && o + 16 < cap; i++) {
    int e = g_hpp[p->po + i];
    if (i >= p->nf)   o += (size_t)snprintf(buf + o, cap - o, ", hi%d", e);
    else if (e >= 0)  o += (size_t)snprintf(buf + o, cap - o, ", h%d", e);
    else              o += (size_t)snprintf(buf + o, cap - o, ", hi%d", ~e);
  }
  for (int i = 0; i < g_horn_disp_hpc_n && o + 16 < cap; i++)
    o += (size_t)snprintf(buf + o, cap - o, ", hi%d", g_horn_disp_hpc[i]);
  return o + 16 < cap;
}

// Emit the input-clause records one release's derivation cites (its
// rule, its input-fact parents, its defs, the dispatcher reducers).
static int prov_emit_horn_hpcs(FILE *fp, const HPr *p) {
  if (!prov_emit_hpc(fp, p->rule)) return 0;
  for (int i = 0; i < p->nf + p->nd; i++) {
    int e = g_hpp[p->po + i];
    int hj = (i >= p->nf) ? e : (e >= 0 ? -1 : ~e);
    if (hj >= 0 && !prov_emit_hpc(fp, hj)) return 0;
  }
  for (int i = 0; i < g_horn_disp_hpc_n; i++)
    if (!prov_emit_hpc(fp, g_horn_disp_hpc[i])) return 0;
  return 1;
}

// Push release e onto the emission worklist unless already emitted.
// Returns 1 pushed, 0 already emitted, -1 invalid record.
static int prov_horn_push(int e, int *sp, int **stk, int *cap) {
  if (!horn_prov_ok(e)) return -1;
  if (g_hpr[e].emitted) return 0;
  if (*sp >= *cap) {
    *cap = (*cap == 0) ? (1 << 12) : *cap * 2;
    *stk = (int *)realloc(*stk, (size_t)*cap * sizeof(int));
    if (*stk == NULL) return -1;
  }
  (*stk)[(*sp)++] = e;
  return 1;
}

// Emit every record release k's derivation cites (its ancestors, NOT a
// record for k itself -- the caller's record plays that role).
// Iterative DFS: the release chains run thousands of steps deep.
static int prov_emit_horn_cone(FILE *fp, int k) {
  if (!horn_prov_ok(k)) return 0;
  static int *stk = NULL; static int stk_cap = 0;
  int sp = 0;
  const HPr *pk = &g_hpr[k];
  for (int i = 0; i < pk->nf; i++) {
    int e = g_hpp[pk->po + i];
    if (e >= 0 && prov_horn_push(e, &sp, &stk, &stk_cap) < 0) return 0;
  }
  while (sp > 0) {
    int j = stk[sp - 1];
    if (g_hpr[j].emitted) { sp--; continue; }
    const HPr *p = &g_hpr[j];
    int pending = 0;
    for (int i = 0; i < p->nf; i++) {
      int e = g_hpp[p->po + i];
      if (e < 0) continue;
      int st = prov_horn_push(e, &sp, &stk, &stk_cap);
      if (st < 0) return 0;
      pending += st;
    }
    if (pending) continue;
    // Parents ready (no pushes happened, so j is still the stack top):
    // input-clause records first, then this hyper-resolution record.
    if (!prov_emit_horn_hpcs(fp, p)) return 0;
    char plist[768];
    if (!prov_horn_plist(j, plist, sizeof plist)) return 0;
    if (p->l == NULL || p->r == NULL) return 0;
    fprintf(fp, "cnf(h%d, plain, %s = %s, inference(hyper_resolution, "
                "[status(thm)], [%s])).\n", j, p->l, p->r, plist);
    g_hpr[j].emitted = 1;
    sp--;
  }
  return prov_emit_horn_hpcs(fp, pk);
}

#endif

static int prov_src_citation(FILE *fp, int kind, int ix, char *src, size_t cap) {
  switch (kind) {
  case PROV_NONE:
    snprintf(src, cap, ", file('%s')).\n", g_cli_probpath);
    return 1;
  case PROV_HELPER:
    snprintf(src, cap, ", introduced(definition)).\n");
    return 1;
  case PROV_CNF:
    if (!prov_emit_cnf(fp, ix)) return 0;
    snprintf(src, cap,
             ", inference(equality_encoding, [status(esa)], [c%d])).\n", ix);
    return 1;
  case PROV_UNFOLD: {
    if (!prov_emit_unf(fp, ix)) return 0;
    ProvUnf *u = &g_prov_unf[ix];
    size_t o = (size_t)snprintf(src, cap,
        ", inference(definition_unfolding, [status(thm)], [u%d", ix);
    for (int i = 0; i < u->n_defs && o + 16 < cap; i++)
      o += (size_t)snprintf(src + o, cap - o, ", d%d", u->defs[i]);
    if (o + 8 >= cap) return 0;
    snprintf(src + o, cap - o, "])).\n");
    return 1;
  }
  case PROV_EQGOAL: {
    if (g_prov_eqg == NULL || ix < 0 || ix >= g_prov_neqg) return 0;
    ProvEqg *e = &g_prov_eqg[ix];
    if (e->lhs == NULL || e->rhs == NULL) return 0;
    if (!e->emitted) {
      char inner[512];
      if (!prov_src_citation(fp, e->kind, e->ix, inner, sizeof inner)) return 0;
      fprintf(fp, "cnf(eg%d, negated_conjecture, %s != %s%s",
              ix, e->lhs, e->rhs, inner);
      e->emitted = 1;
    }
    snprintf(src, cap,
             ", inference(equality_encoding, [status(esa)], [eg%d])).\n", ix);
    return 1;
  }
  case PROV_FUNNEL_GOAL: {
    if (g_prov_funnel == NULL || g_prov_nfunnel == 0) return 0;
    size_t o = (size_t)snprintf(src, cap,
        ", inference(equality_encoding, [status(esa)], [");
    for (int i = 0; i < g_prov_nfunnel; i++) {
      if (!prov_emit_cnf(fp, g_prov_funnel[i])) return 0;
      if (o + 16 >= cap) return 0;
      o += (size_t)snprintf(src + o, cap - o, "%sc%d",
                            (i > 0) ? ", " : "", g_prov_funnel[i]);
    }
    if (o + 8 >= cap) return 0;
    snprintf(src + o, cap - o, "])).\n");
    return 1;
  }
  case PROV_TRIVIAL_GOAL:
    if (!prov_emit_cnf(fp, ix)) return 0;
    snprintf(src, cap,
             ", inference(equality_encoding, [status(esa)], [c%d])).\n", ix);
    return 1;
#ifndef THVM_TPTP_EMBEDDED
  case PROV_HORN: {
    // Released unit: print its ancestor cone, then cite its own
    // hyper-resolution step directly on the leaf record.
    if (!prov_emit_horn_cone(fp, ix)) return 0;
    char plist[768];
    if (!prov_horn_plist(ix, plist, sizeof plist)) return 0;
    size_t o = (size_t)snprintf(src, cap,
        ", inference(hyper_resolution, [status(thm)], [%s])).\n", plist);
    return o + 1 < cap;
  }
#endif
  case PROV_SPLIT: {
    // fof-split branch clause: the or-clause's conversion chain, the
    // avatar definition naming the picked ground positive, and the
    // branch clause as an avatar_split_clause -- the encoded unit
    // then cites the ASSUMPTION record, never the or-clause directly
    // (a branch clause is a strengthening, not a consequence).
    if (g_prov_split == NULL || ix < 0 || ix >= g_prov_nsplit) return 0;
    ProvSplit *sp = &g_prov_split[ix];
    if (sp->pi_text == NULL || sp->br_text == NULL) return 0;
    if (!prov_emit_cnf(fp, sp->cnf_ix)) return 0;
    if (!sp->emitted) {
      fprintf(fp, "fof(spl%d_%d, definition, (spl%d_%d <=> (%s)), "
                  "introduced(definition, [new_symbols(naming, "
                  "[spl%d_%d])], [avatar_definition])).\n",
              sp->orj, sp->pick, sp->orj, sp->pick, sp->pi_text,
              sp->orj, sp->pick);
      fprintf(fp, "cnf(c%ds%d, plain, %s, "
                  "inference(avatar_split_clause, [status(thm)], "
                  "[c%d, spl%d_%d])).\n",
              sp->cnf_ix, sp->pick, sp->br_text, sp->cnf_ix,
              sp->orj, sp->pick);
      sp->emitted = 1;
    }
    snprintf(src, cap,
             ", inference(equality_encoding, [status(esa)], [c%ds%d])).\n",
             sp->cnf_ix, sp->pick);
    return 1;
  }
  default:
    return 0;
  }
}

// --- final-unit leaf table ---------------------------------------------
// Built from the TpProblem AFTER every content transform + canon,
// i.e. the strings the .pr carries.  An engine-trace axiom leaf prints
// back to one of these (either orientation) up to variable names: the
// engine prints a variable as <prefix><id>, while a unit kept without
// the canonical presentation (--canon-input=0) keeps its producer's
// names (V0, V1, ... for a Horn release).
typedef struct { char *l, *r, *key; int neg; int kind, ix; } ProvLeaf;
static ProvLeaf *g_prov_leaf = NULL;
static int g_prov_nleaf = 0;

// l = r with variables renamed by first occurrence across both sides
// (malloc'd, NULL on overflow).
static char *prov_alpha_key(const char *l, const char *r) {
  static char map[TP_CANON_MAX_CVARS][TP_NAME_LEN];
  size_t cap = 4 * (strlen(l) + strlen(r)) + 64;
  char *k = (char *)malloc(cap);
  if (k == NULL) return NULL;
  int nm = 0;
  if (!tp_canon_rewrite(l, k, cap, map, &nm, "\x01")) { free(k); return NULL; }
  size_t o = strlen(k);
  k[o++] = '=';
  if (!tp_canon_rewrite(r, k + o, cap - o, map, &nm, "\x01")) { free(k); return NULL; }
  return k;
}

static void prov_build_leaf_table(const TpProblem *tp) {
  if (g_prov_leaf != NULL) {
    for (int i = 0; i < g_prov_nleaf; i++) {
      free(g_prov_leaf[i].l);
      free(g_prov_leaf[i].r);
      free(g_prov_leaf[i].key);
    }
    free(g_prov_leaf);
    g_prov_leaf = NULL;
  }
  g_prov_nleaf = 0;
  int n = 0;
  for (int i = 0; i < tp->n_cls; i++)
    if (tp->cls[i].prov_kind != PROV_NONE) n++;
  if (n == 0) return;
  g_prov_leaf = (ProvLeaf *)calloc((size_t)n, sizeof(ProvLeaf));
  if (g_prov_leaf == NULL) return;
  for (int i = 0; i < tp->n_cls; i++) {
    const TpClause *cl = &tp->cls[i];
    if (cl->prov_kind == PROV_NONE) continue;
    ProvLeaf *pl = &g_prov_leaf[g_prov_nleaf];
    pl->l = strdup(cl->lhs);
    pl->r = strdup(cl->rhs);
    pl->key = prov_alpha_key(cl->lhs, cl->rhs);
    pl->neg = cl->neg;
    pl->kind = cl->prov_kind;
    pl->ix = cl->prov_ix;
    if (pl->l != NULL && pl->r != NULL) g_prov_nleaf++;
  }
}

static const ProvLeaf *prov_leaf_find(const char *l, const char *r, int neg) {
  for (int i = 0; i < g_prov_nleaf; i++) {
    const ProvLeaf *pl = &g_prov_leaf[i];
    if (pl->neg != neg) continue;
    if ((strcmp(pl->l, l) == 0 && strcmp(pl->r, r) == 0) ||
        (strcmp(pl->l, r) == 0 && strcmp(pl->r, l) == 0))
      return pl;
  }
  char *klr = prov_alpha_key(l, r);
  char *krl = prov_alpha_key(r, l);
  const ProvLeaf *hit = NULL;
  if (klr != NULL && krl != NULL) {
    for (int i = 0; i < g_prov_nleaf && hit == NULL; i++) {
      const ProvLeaf *pl = &g_prov_leaf[i];
      if (pl->neg != neg || pl->key == NULL) continue;
      if (strcmp(pl->key, klr) == 0 || strcmp(pl->key, krl) == 0) hit = pl;
    }
  }
  free(klr);
  free(krl);
  return hit;
}

// A failed emission attempt may have printed chain records into a
// discarded stream; clear the dedup flags so a later (real) emission
// re-prints every record it cites.
static void prov_reset_emitted(void) {
  for (int i = 0; i < g_prov_nrec; i++) {
    g_prov_rec[i].emitted = 0;
    for (u32 s = 0u; g_prov_rec[i].ts != NULL && s < g_prov_rec[i].tsn - g_prov_rec[i].ts0; s++) {
      g_prov_rec[i].ts[s].emitted = 0;
    }
  }
  for (int i = 0; i < g_prov_ncnf; i++) g_prov_cnf[i].emitted = 0;
  for (int i = 0; i < g_prov_nunf; i++) g_prov_unf[i].emitted = 0;
  for (int i = 0; i < g_prov_ndef; i++) g_prov_def[i].emitted = 0;
  for (int i = 0; i < g_prov_neqg; i++) g_prov_eqg[i].emitted = 0;
#ifndef THVM_TPTP_EMBEDDED
  for (int i = 0; i < g_hpc_n; i++) g_hpc[i].emitted = 0;
  for (int i = 0; i < g_hpr_n; i++) g_hpr[i].emitted = 0;
#endif
  for (int i = 0; i < g_prov_nsplit; i++) g_prov_split[i].emitted = 0;
}

// --- clausal pre-pass refutation emission ------------------------------
// When the FOF clausal pre-pass (bounded resolution saturation on the
// ORIGINAL clauses) derives the empty clause under --proof, its
// refutation is the honest solution output: conversion chains for the
// input clauses used, then the recorded resolution steps, ending at
// $false.  Stashed here (the pre-pass runs before stdout rerouting);
// main prints it with the SZS status and skips the engine.
static char *g_cli_prepass_proof = NULL;

// The lane's equality proxies (Vampire ep), one for the plain equality and
// one per sort with an equality of its own: the labels g_ep_lab (0 when off)
// onward, the equality each stands for, and, per engine id, whether the
// input is a clause whose equalities they replaced or one of their axioms.
enum { FOF_EP_NONE, FOF_EP_REPLACED, FOF_EP_AXIOM };
#define FOF_EP_MAX 64u
static u32 g_ep_lab = 0u;
static u32 g_ep_n = 0u;
static u32 g_ep_eq[FOF_EP_MAX];
static u8 *g_ep_kind = NULL;
static u32 g_ep_cap = 0u;
static u8  g_ep_lost = 0u;      // a mark could not be stored: no proof
static u64 g_ep_def_done = 0u;  // by proxy
// The proof of a problem with arithmetic shows each proxy as the equality it
// stands for: a replaced input is then the clause read, and an axiom a
// tautology of equality.
static u8  g_ep_hidden = 0u;

// The proxy of the literal's predicate: its number, or g_ep_n.
static u32 fof_ep_of(Term a) {
  u32 k = term_tag(a) == TAG_CTR && g_ep_lab != 0u ? term_ext(a) - g_ep_lab : g_ep_n;
  return k < g_ep_n ? k : g_ep_n;
}

static Term fof_ep_shown(Term a) {
  u32 k = fof_ep_of(a);
  if (k == g_ep_n || !g_ep_hidden) {
    return a;
  }
  Term kids[2] = { term_ctr_at(a, 0), term_ctr_at(a, 1) };
  return term_new_ctr(g_ep_eq[k], kids, 2u);
}

static u8 fof_ep_kind(u32 id) {
  u8 kind = id < g_ep_cap ? g_ep_kind[id] : FOF_EP_NONE;
  return kind == FOF_EP_REPLACED && g_ep_hidden ? FOF_EP_NONE : kind;
}

static const char *prepass_name(const CnfState *s, u32 id, const int *id2cnf,
                                int map_cap, char *buf, size_t cap) {
  const char *lemma = lemma_name_of(s, id);
  if (lemma != NULL) {
    snprintf(buf, cap, "%s", lemma);
  } else if (s->trace[id].rule == FOL_INF_INPUT && id2cnf != NULL &&
             id < (u32)map_cap && id2cnf[id] >= 0 && fof_ep_kind(id) == FOF_EP_NONE) {
    snprintf(buf, cap, "c%d", id2cnf[id]);
  } else {
    snprintf(buf, cap, "p%u", id);
  }
  return buf;
}

// Assumption tail: the ~spl<g> disjuncts a conditional clause carries
// (the Vampire presentation of an AVATAR-conditional clause).
static void prepass_emit_tail(FILE *out, const CnfState *s, u32 asum) {
  u32 n;
  const u32 *g = cnf_aset_list(s, asum, &n);
  for (u32 i = 0; i < n; i++) {
    fprintf(out, " | ~spl%u", g[i]);
  }
}

// The literals of set x, each as spl<g> (or ~spl<g> when neg), joined by
// " | " after *first.
static void prepass_emit_guards(FILE *out, const CnfState *s, u32 x, int neg,
                                int *first) {
  u32 n;
  const u32 *g = cnf_aset_list(s, x, &n);
  for (u32 i = 0; i < n; i++) {
    fprintf(out, "%s%sspl%u", *first ? "" : " | ", neg ? "~" : "", g[i]);
    *first = 0;
  }
}

// Marks the variables of `t`. 0: one is past FOL_MAX_VAR.
static u8 prepass_mark_vars(Term t, u8 *seen) {
  if (term_tag(t) == TAG_FVR) {
    if (term_ext(t) >= FOL_MAX_VAR) {
      return 0u;
    }
    seen[term_ext(t)] = 1u;
    return 1u;
  }
  for (u32 i = 0; term_tag(t) == TAG_CTR && i < term_ctr_n(t); i++) {
    if (!prepass_mark_vars(term_ctr_at(t, i), seen)) {
      return 0u;
    }
  }
  return 1u;
}

// The avatar_definition leaf for guard g (once, def_done-deduped), the
// component universally closed:
//   fof(sdef<g>, definition, (spl<g> <=> (! [X..] : (<component>))), ...).
static int prepass_emit_def(FILE *out, CnfState *s, u32 g, u8 *def_done) {
  if (def_done[g]) return 1;
  const FolClause *comp = cnf_clause_at(s, s->guard_comp[g]);
  if (comp == NULL) return 1;   // unretrievable component: the def stays
                                // un-emitted and citations skip it
  u8 seen[FOL_MAX_VAR] = {0};
  for (u32 i = 0; i < comp->n_lits; i++) {
    if (!prepass_mark_vars(comp->lits[i].atom, seen)) {
      return 0;
    }
  }
  char *txt = prov_clause_text(comp);
  if (txt == NULL) return 0;
  fprintf(out, "fof(sdef%u, definition, (spl%u <=> (", g, g);
  u32 bound = 0u;
  for (u32 v = 0; v < FOL_MAX_VAR; v++) {
    if (seen[v]) {
      fprintf(out, "%sX%u", bound++ == 0u ? "! [" : ",", v);
    }
  }
  if (bound != 0u) {
    fprintf(out, "] : (%s)", txt);
  } else {
    fputs(txt, out);
  }
  fprintf(out, ")), introduced(definition, [new_symbols(naming, [spl%u])], "
               "[avatar_definition])).\n", g);
  free(txt);
  def_done[g] = 1;
  return 1;
}

static int prepass_emit_vpp(FILE *out, CnfState *s, u32 id, u8 before_proxy);

// The definition of proxy k, once; its name goes to nm.
static int prepass_emit_ep_def(FILE *out, u32 k, char *nm, size_t cap) {
  char lab[TP_NAME_LEN + 16], eq[TP_NAME_LEN + 16];
  if (k == 0u) {
    snprintf(nm, cap, "eqproxy_def");
  } else {
    snprintf(nm, cap, "eqproxy_def%u", k);
  }
  if (g_ep_def_done >> k & 1u) {
    return 1;
  }
  if (!prov_sym_name(g_ep_lab + k, lab, sizeof lab)) {
    return 0;
  }
  if (g_ep_eq[k] == FOL_LAB_EQ) {
    fprintf(out, "fof(%s, definition, (! [X0,X1] : (%s(X0,X1) <=> X0 = X1)), ", nm, lab);
  } else if (prov_sym_name(g_ep_eq[k], eq, sizeof eq)) {
    fprintf(out, "fof(%s, definition, (! [X0,X1] : (%s(X0,X1) <=> %s(X0,X1))), ", nm, lab, eq);
  } else {
    return 0;
  }
  fprintf(out, "introduced(definition, [new_symbols(naming, [%s])])).\n", lab);
  g_ep_def_done |= 1ull << k;
  return 1;
}

// c with the equalities of the proxies from number k on; the caller frees it.
static FolClause *fof_ep_undo(const FolClause *c, u32 k) {
  FolClause *d = cnf_clause_copy(c);
  for (u32 j = 0u; d != NULL && j < d->n_lits; j++) {
    Term a = d->lits[j].atom;
    u32  p = fof_ep_of(a);
    if (p < g_ep_n && p >= k) {
      Term kids[2] = { term_ctr_at(a, 0), term_ctr_at(a, 1) };
      d->lits[j].atom = term_new_ctr(g_ep_eq[p], kids, 2u);
    }
  }
  return d;
}

// An input of the equality proxies: an axiom that a proxy's definition
// implies, or a replaced input derived from the clause read and the
// definitions, one proxy a step.
static int prepass_emit_ep(FILE *out, CnfState *s, u32 id, u8 kind,
                           const int *id2cnf, int map_cap) {
  const FolClause *c = cnf_clause_at(s, id);
  char nm[32], src[32];
  u64  uses = 0u;
  for (u32 j = 0u; j < c->n_lits; j++) {
    u32 k = fof_ep_of(c->lits[j].atom);
    uses |= k < g_ep_n ? 1ull << k : 0u;
  }
  if (uses == 0u) {
    return 0;
  }
  if (kind == FOF_EP_AXIOM && g_ep_hidden) {
    char *txt = prov_clause_text(c);
    if (txt != NULL) {
      fprintf(out, "cnf(p%u, plain, %s, inference(theory_tautology_sat_conflict, [status(thm)], "
                   "[theory(equality)])).\n", id, txt);
    }
    free(txt);
    return txt != NULL;
  }
  if (kind == FOF_EP_AXIOM) {
    char *txt = prov_clause_text(c);
    int   ok = txt != NULL && prepass_emit_ep_def(out, (u32)__builtin_ctzll(uses), nm, sizeof nm);
    if (ok) {
      fprintf(out, "cnf(p%u, plain, %s, inference(equality_proxy_axiom, [status(thm)], [%s])).\n", id, txt, nm);
    }
    free(txt);
    return ok;
  }
  int k = (id2cnf != NULL && id < (u32)map_cap) ? id2cnf[id] : -1;
  if (k >= 0 && prov_emit_cnf(out, k)) {
    snprintf(src, sizeof src, "c%d", k);
  } else if (k == -1 && prepass_emit_vpp(out, s, id, 1u)) {
    snprintf(src, sizeof src, "p%u_pre", id);
  } else {
    return 0;
  }
  for (u32 p = 0u; p < g_ep_n; p++) {
    if (!(uses >> p & 1u)) {
      continue;
    }
    FolClause *d = fof_ep_undo(c, p + 1u);
    char      *txt = d == NULL ? NULL : prov_clause_text(d);
    int        ok = txt != NULL && prepass_emit_ep_def(out, p, nm, sizeof nm);
    char       to[32];
    if (uses >> p == 1u) {
      snprintf(to, sizeof to, "p%u", id);
    } else {
      snprintf(to, sizeof to, "p%u_ep%u", id, p);
    }
    if (ok) {
      fprintf(out, "cnf(%s, plain, %s, inference(equality_proxy_replacement, [status(thm)], [%s, %s])).\n",
              to, txt, src, nm);
    }
    free(txt);
    fol_clause_free(d);
    if (!ok) {
      return 0;
    }
    memcpy(src, to, sizeof src);
  }
  return 1;
}

// The clauses Vampire's preprocessing (vampire_pp.c) rewrote or
// introduced, while a lane's refutation prints: per engine input clause id
// its unit in v (-1 for an input clause as read).
struct FofVppPrf {
  const Vpp  *v;
  FolClause **cls;          // the lane's input clauses, the units' sources
  const int  *id2unit;
  int         cap;
  u8         *intro_done;
  u8         *src_done;     // per input clause: c<k> printed
};
static struct FofVppPrf g_fof_vpp_prf;

// The same for the lane sharing lemmas (tools/atp_cli/lemma_share.c), with flags of its own
// for the steps already in the lemma log.
static struct FofVppPrf g_lemma_vpp;

static void prepass_lemma_vpp(const Vpp *v, FolClause **cls, int ncl, const int *id2unit,
                              int cap) {
  free(g_lemma_vpp.intro_done);
  free(g_lemma_vpp.src_done);
  memset(&g_lemma_vpp, 0, sizeof g_lemma_vpp);
  if (v == NULL || id2unit == NULL) {
    return;
  }
  g_lemma_vpp.intro_done = (u8 *)calloc((size_t)v->nintro + 1u, 1u);
  g_lemma_vpp.src_done   = (u8 *)calloc((size_t)ncl + 1u, 1u);
  if (g_lemma_vpp.intro_done != NULL && g_lemma_vpp.src_done != NULL) {
    g_lemma_vpp.v       = v;
    g_lemma_vpp.cls     = cls;
    g_lemma_vpp.id2unit = id2unit;
    g_lemma_vpp.cap     = cap;
  }
}

static void prepass_lemma_vpp_drop(void) {
  memset(&g_lemma_vpp, 0, sizeof g_lemma_vpp);
}

// Input clause id is one preprocessing rewrote or introduced, with a derivation to print.
static int prepass_lemma_vpp_input(u32 id) {
  const Vpp *v = g_lemma_vpp.v;
  return v != NULL && !v->ref_lost && id < (u32)g_lemma_vpp.cap && g_lemma_vpp.id2unit[id] >= 0 &&
         (u32)g_lemma_vpp.id2unit[id] < v->n;
}

// An input clause a vpp unit cites, as c<k>: its conversion lineage, or a
// file() leaf when that is not captured.
static int prepass_emit_vpp_src(FILE *out, int k) {
  if (g_fof_vpp_prf.src_done[k]) {
    return 1;
  }
  g_fof_vpp_prf.src_done[k] = 1u;
  if (prov_emit_input(out, k)) {
    return 1;
  }
  if (g_ep_lab != 0u) {
    return 0;
  }
  char *txt = prov_clause_text(g_fof_vpp_prf.cls[k]);
  if (txt == NULL) {
    return 0;
  }
  fprintf(out, "cnf(c%d, axiom, %s, file('%s')).\n", k, txt, g_cli_probpath);
  free(txt);
  return 1;
}

// Introduced definition k as the leaf vppi<k>: inequality splitting's
// ![X0] : (sP(X0) <=> X0 != t), the Twee transformation's t = sF(X..),
// or a general splitting definition.
static int prepass_emit_vpp_intro(FILE *out, u32 k) {
  if (g_fof_vpp_prf.intro_done[k]) {
    return 1;
  }
  g_fof_vpp_prf.intro_done[k] = 1u;
  const VppIntro *in = &g_fof_vpp_prf.v->intro[k];
  // The definitions of the symbols its term holds come first.
  for (u32 j = 0; in->kind != VPP_INTRO_INS && j < k; j++) {
    const VppIntro *o = &g_fof_vpp_prf.v->intro[j];
    if ((in->kind == VPP_INTRO_GSP || o->kind == VPP_INTRO_TGT) &&
        vpp_has_label(in->t, o->sym) && !prepass_emit_vpp_intro(out, j)) {
      return 0;
    }
  }
  char nm[PC_NAME + 16];
  if (!prov_sym_name(in->sym, nm, sizeof nm)) {
    return 0;
  }
  if (in->kind == VPP_INTRO_GSP) {
    char *txt = prov_formula_text(in->t, NULL);
    if (txt == NULL) {
      return 0;
    }
    fprintf(out, "fof(vppi%u, plain, %s, introduced(definition, [new_symbols(naming, [%s])])).\n",
            k, txt, nm);
    free(txt);
    return 1;
  }
  if (in->kind == VPP_INTRO_INS) {
    FolLit     l = { term_new_ctr(FOL_LAB_EQ, (Term[]){ term_new_fvr(0u), in->t }, 2u), 1u };
    FolClause  one = { &l, 1u };
    char      *txt = prov_clause_text(&one);
    if (txt == NULL) {
      return 0;
    }
    fprintf(out, "fof(vppi%u, plain, ![X0] : (%s(X0) <=> %s), introduced(definition, "
                 "[new_symbols(definition, [%s])])).\n", k, nm, txt, nm);
    free(txt);
    return 1;
  }
  FolLit     l = { term_new_ctr(FOL_LAB_EQ, (Term[]){ in->t, in->def }, 2u), 0u };
  FolClause  one = { &l, 1u };
  char      *txt = prov_clause_text(&one);
  if (txt == NULL) {
    return 0;
  }
  fprintf(out, "cnf(vppi%u, plain, %s, introduced(definition, [new_symbols(definition, [%s])])).\n",
          k, txt, nm);
  free(txt);
  return 1;
}

// A clause vpp rewrote or introduced: its premises (the input clause it
// descends from, the definitions and introduced symbols its steps used),
// then the clause itself, entailed by them.
static int prepass_emit_vpp(FILE *out, CnfState *s, u32 id, u8 before_proxy) {
  const Vpp *v = g_fof_vpp_prf.v;
  if (v == NULL || v->ref_lost || id >= (u32)g_fof_vpp_prf.cap) {
    return 0;
  }
  int ui = g_fof_vpp_prf.id2unit[id];
  if (ui < 0 || (u32)ui >= v->n) {
    return 0;
  }
  const VppUnit *u = &v->u[ui];
  if (u->src >= 0 && !prepass_emit_vpp_src(out, u->src)) {
    return 0;
  }
  for (u32 i = 0; i < u->ref_n; i++) {
    i32 r = v->ref[u->ref_off + i];
    if (!(r >= 0 ? prepass_emit_vpp_src(out, r) : prepass_emit_vpp_intro(out, (u32)(-1 - r)))) {
      return 0;
    }
  }
  // A proxy replacement needs the actual preprocessing conclusion as
  // its parent, with both its original literals and its derivation.
  char *txt = prov_clause_text(before_proxy ? u->c : cnf_clause_at(s, id));
  if (txt == NULL) {
    return 0;
  }
  fprintf(out, "cnf(p%u%s, plain, %s, inference(%s, [status(thm)], [", id,
          before_proxy ? "_pre" : "", txt, VPP_RULE_NAME[u->rule]);
  free(txt);
  const char *sep = "";
  if (u->src >= 0) {
    fprintf(out, "c%d", u->src);
    sep = ", ";
  }
  for (u32 i = 0; i < u->ref_n; i++) {
    i32 r = v->ref[u->ref_off + i];
    if (r >= 0) {
      fprintf(out, "%sc%d", sep, r);
    } else {
      fprintf(out, "%svppi%d", sep, -1 - r);
    }
    sep = ", ";
  }
  fputs("])).\n", out);
  return 1;
}

static const char *const fof_inference_names[] = {
  "input", "resolution", "factoring", "superposition",
  "equality_resolution", "equality_factoring", "demodulation",
  "split", "tautology", "evaluation", "gaussian_variable_elimination",
  "arithmetic_tautology", "theory_tautology_sat_conflict", "theory_instantiation",
  "polynomial_evaluation", "inequality_normalization", "subsumption_demodulation", "global_subsumption",
  "inner_rewriting", "constrained_resolution", "constrained_superposition", "theory_flattening",
  "cancellation", "function_definition" };

// The name of the symbol a function definition sF(X..) = t introduces.
static int fof_fdi_symbol(const FolClause *c, char *nm, size_t cap) {
  if (c->n_lits != 1u || c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom)) {
    return 0;
  }
  // A nested definition may have an older introduced symbol on the other side.
  u32 lab = 0u;
  for (u32 k = 0; k < 2u; k++) {
    Term t = term_ctr_at(c->lits[0].atom, k);
    if (term_tag(t) == TAG_CTR && term_ext(t) > lab && pc_vpp_introduced(term_ext(t)) &&
        !cnf_term_has_label(term_ctr_at(c->lits[0].atom, 1u - k), term_ext(t))) {
      lab = term_ext(t);
    }
  }
  return lab != 0u && prov_sym_name(lab, nm, cap);
}

enum { CLI_UNIT_STEPS = 32 };

typedef struct {
  CnfFdRec   trace;
  FolTrace   direct;
  u32        rule[CLI_UNIT_STEPS];
  FolClause *mid[CLI_UNIT_STEPS - 1];
} FofFdPath;

static int fof_fd_unit(const FolClause *c) {
  return c && c->n_lits == 1u && fol_atom_is_eq(c->lits[0].atom) &&
         term_ext(c->lits[0].atom) == FOL_LAB_EQ &&
         atp_goal_size_capped(c->lits[0].atom, 256u, 0u) <= 256u;
}

static int fof_fd_step(const FolClause *rule, const FolClause *src, const FolClause *dst) {
  if (src->lits[0].sign != dst->lits[0].sign) {
    return 0;
  }
  Term eq = rule->lits[0].atom, a = src->lits[0].atom, b = dst->lits[0].atom;
  return pc_demod_eq(term_ctr_at(eq, 0u), term_ctr_at(eq, 1u),
                     term_ctr_at(a, 0u), term_ctr_at(a, 1u),
                     term_ctr_at(b, 0u), term_ctr_at(b, 1u));
}

static int cli_unit_has_rule(const AtpRederiveStep *rules, u32 nr, u32 id) {
  for (u32 j = 0u; j < nr; j++) {
    if (rules[j].eq == id) {
      return 1;
    }
  }
  return 0;
}

// Both writers know a path through these equation pairs. The field eq
// names the original incoming rule, or the rule itself in the rule list.
static u32 cli_unit_path(const AtpRederiveStep *row, u32 n,
                         const AtpRederiveStep *rule, u32 nr,
                         u32 *next, u32 *via, double end) {
  u32 cost[CLI_UNIT_STEPS + 1], probes = 0u;
  cost[n] = 0u;
  for (u32 i = n; i-- > 0u;) {
    next[i] = i + 1u;
    via[i] = row[i + 1u].eq;
    cost[i] = cost[i + 1u] + 1u;
    for (u32 j = n; j > i + 1u && cost[i] > 1u; j--) {
      if (cost[j] + 1u >= cost[i]) {
        continue;
      }
      for (u32 k = 0u; k < nr; k++) {
        if (!(probes++ & 31u) && (cli_wall_now() >= end || embedded_abort_requested())) {
          return 0u;
        }
        if (pc_demod_eq(rule[k].l, rule[k].r, row[i].l, row[i].r, row[j].l, row[j].r)) {
          next[i] = j;
          via[i] = rule[k].eq;
          cost[i] = cost[j] + 1u;
          break;
        }
      }
    }
  }
  return cost[0];
}

static AtpRederiveStep fof_fd_pair(const FolClause *c, u32 rule) {
  Term eq = c->lits[0].atom;
  return (AtpRederiveStep){term_ctr_at(eq, 0u), term_ctr_at(eq, 1u), rule};
}

static int fof_fd_unconditional(const CnfState *s, u32 id) {
  return id < s->n && (!s->cassume || !s->cassume[id]) && (!s->cguard || !s->cguard[id]);
}

// A simplification can undo part of the generating inference. Test the
// stored conclusion against its two parents before emitting either one.
static int fof_fd_direct(const CnfState *s, u32 id, const AtpRederiveStep *rules, u32 nr,
                         const FolClause *dst, FolTrace *direct, double end) {
  const FolTrace *t = &s->trace[id];
  if ((t->rule != FOL_INF_DEMOD && t->rule != FOL_INF_PARAMOD) ||
      !fof_fd_unconditional(s, t->parent_a) || !fof_fd_unconditional(s, t->parent_b)) {
    return 0;
  }
  const u32 parent[2] = {t->parent_a, t->parent_b};
  for (u32 side = 0u; side < 2u; side++) {
    const FolClause *src = cnf_clause_at(s, parent[side]);
    if (!fof_fd_unit(src)) {
      continue;
    }
    for (u32 j = 0u; j <= nr; j++) {
      u32 r = j ? rules[j - 1u].eq : parent[1u - side];
      const FolClause *eq = cnf_clause_at(s, r);
      if (r == parent[side] || (j && r == parent[1u - side]) ||
          (!j && (!fof_fd_unit(eq) || eq->lits[0].sign))) {
        continue;
      }
      if (!(j & 15u) && (cli_wall_now() >= end || embedded_abort_requested())) {
        return 0;
      }
      if (fof_fd_step(eq, src, dst)) {
        *direct = (FolTrace){FOL_INF_DEMOD, parent[side], r};
        return 1;
      }
    }
  }
  return 0;
}

// Shortest subsequence of the recorded states. A shortcut may use only a
// rule in this very chain. NULL means the initial step alone now suffices.
static const CnfFdRec *fof_short_fd(const CnfState *s, u32 id, const CnfFdRec *fd,
                                   FofFdPath *path, double end) {
  if (!fd->n || fd->n > CLI_UNIT_STEPS || !fof_fd_unconditional(s, id) ||
      cli_wall_now() >= end || embedded_abort_requested()) {
    return fd;
  }
  u32 n = fd->n, nr = 0u;
  AtpRederiveStep row[CLI_UNIT_STEPS + 1], rules[CLI_UNIT_STEPS];
  const FolClause *dst = cnf_clause_at(s, id);
  if (!fof_fd_unit(dst)) {
    return fd;
  }
  row[n] = fof_fd_pair(dst, fd->rule[n - 1u]);
  for (u32 i = 0u; i < n; i++) {
    const FolClause *src = i ? fd->mid[i - 1u] : fd->pre;
    if (!fof_fd_unit(src) || src->lits[0].sign != dst->lits[0].sign) {
      return fd;
    }
    row[i] = fof_fd_pair(src, i ? fd->rule[i - 1u] : 0u);
    u32 r = fd->rule[i];
    if (!cli_unit_has_rule(rules, nr, r)) {
      const FolClause *q = cnf_clause_at(s, r);
      if (!fof_fd_unconditional(s, r) || !fof_fd_unit(q) || q->lits[0].sign) {
        return fd;
      }
      rules[nr++] = fof_fd_pair(q, r);
    }
  }
  if (s->trace && fof_fd_direct(s, id, rules, nr, dst, &path->direct, end)) {
    return NULL;
  }
  if (n == 1u) {
    return fd;
  }
  u32 next[CLI_UNIT_STEPS], via[CLI_UNIT_STEPS];
  u32 cost = cli_unit_path(row, n, rules, nr, next, via, end);
  if (!cost) {
    return fd;
  }
  // Only fold prefixes of the chosen path, using its rules. Reviving a
  // skipped rule could pull a longer derivation back into the proof.
  u32 start = 0u;
  FolTrace direct = {0};
  if (s->trace && cost > 1u) {
    u32 chain[CLI_UNIT_STEPS], length = 0u;
    nr = 0u;
    for (u32 j = 0u; j < n; j = next[j]) {
      chain[length++] = j;
      if (!cli_unit_has_rule(rules, nr, via[j])) {
        rules[nr++].eq = via[j];
      }
    }
    while (length > 1u) {
      u32 j = chain[--length];
      if (fof_fd_direct(s, id, rules, nr, fd->mid[j - 1u], &direct, end)) {
        start = j;
        break;
      }
    }
    if (cli_wall_now() >= end || embedded_abort_requested()) {
      return fd;
    }
    if (start) {
      path->direct = direct;
    }
  }
  if (!start && cost == n) {
    return fd;
  }
  u32 length = 0u;
  for (u32 i = start; i < n; i = next[i]) {
    if (length) {
      path->mid[length - 1u] = fd->mid[i - 1u];
    }
    path->rule[length++] = via[i];
  }
  path->trace = (CnfFdRec){start ? fd->mid[start - 1u] : fd->pre, length, length, path->rule, path->mid};
  return &path->trace;
}

static double cli_short_end(double now, double remaining) {
  if (remaining <= 0.002) {
    return 0.0;
  }
  return now + fmin(0.010, (remaining - 0.002) * 0.1);
}

static double fof_short_end(void) {
  if (!cli_shorten_proof()) {
    return 0.0;
  }
  double now = cli_wall_now();
  return cli_short_end(now, g_cli_fe_deadline > 0.0 ? g_cli_fe_deadline - now : 1.0);
}

static int prepass_emit_c(FILE *out, CnfState *s, u32 id, u8 *done,
                          const int *id2cnf, int map_cap, u8 *def_done, u32 depth, double end) {
#ifdef THVM_TPTP_EMBEDDED
  if (depth > 512 || cli_fe_late()) {
    return 0;
  }
#endif
  if (id == FOL_NO_PARENT || id >= s->n || done[id]) return 1;
  done[id] = 1;
  const FolTrace *t = &s->trace[id];
  const FolClause *c = cnf_clause_at(s, id);
  if (t->rule == FOL_INF_INPUT) {
    // Another lane's lemma: its logged steps precede the proof (lemma_share_closure).
    if (lemma_name_of(s, id) != NULL) {
      lemma_share_cite(id);
      return 1;
    }
    if (fof_ep_kind(id) != FOF_EP_NONE) {
      return prepass_emit_ep(out, s, id, fof_ep_kind(id), id2cnf, map_cap);
    }
    int k = (id2cnf != NULL && id < (u32)map_cap) ? id2cnf[id] : -1;
    if (k <= -2) {
      for (u32 j = 0u; j < id; j++) {
        if ((int)j < map_cap && id2cnf[j] <= -2 && !done[j]) {
          u32 dep_lab = FOL_LAB_SKOLEM_BASE + (u32)(-2 - id2cnf[j]);
          if (cnf_clause_has_label(c, dep_lab)) {
            if (!prepass_emit_c(out, s, j, done, id2cnf, map_cap, def_done, depth + 1u, end)) {
              return 0;
            }
          }
        }
      }
      u32 sk_id = (u32)(-2 - k);
      char *txt = prov_clause_text(c);
      if (txt == NULL) return 0;
      fprintf(out,
              "cnf(p%u, plain, %s, introduced(definition, "
              "[new_symbols(definition, [%s%u])])).\n",
              id, txt, g_fof_sk_prefix, sk_id);
      free(txt);
      return 1;
    }
    if (k >= 0 && prov_emit_input(out, k)) return 1;
    if (k == -1 && g_fof_vpp_prf.v != NULL && (int)id < g_fof_vpp_prf.cap &&
        g_fof_vpp_prf.id2unit[id] >= 0) {
      return prepass_emit_vpp(out, s, id, 0u);
    }
    if (g_ep_lab != 0u) {
      return 0;
    }
    // Capture incomplete for this record: cite the file directly so
    // the DAG stays closed (validator-visible degradation, never an
    // aborted proof).
    char *txt = prov_clause_text(c);
    if (txt == NULL) return 0;
    fprintf(out, "cnf(p%u, axiom, %s, file('%s')).\n",
            id, txt, g_cli_probpath);
    free(txt);
    return 1;
  }
  if (t->rule == FOL_INF_SPLIT) {
    // AVATAR component intro: guarded by spl<g>, justified by the
    // guard's definition alone (a_g -> component); the case analysis
    // over the original clause lives in the avatar_split_clause
    // records the closing block emits.
    u32 g = (u32)s->cguard[id] - 1u;
    if (!prepass_emit_def(out, s, g, def_done)) return 0;
    char *txt = prov_clause_text(c);
    if (txt == NULL) return 0;
    fprintf(out, "cnf(p%u, plain, (%s | ~spl%u), "
                 "inference(avatar_component_clause, [status(thm)], "
                 "[sdef%u])).\n", id, txt, g, g);
    free(txt);
    return 1;
  }
  if (t->rule == FOL_INF_AVATAR_NEG) {
    if (!prepass_emit_c(out, s, t->parent_a, done, id2cnf, map_cap, def_done, depth + 1, end)) {
      return 0;
    }
    u32 g = (t->parent_b < s->n && s->cguard[t->parent_b] > 0u)
              ? (u32)s->cguard[t->parent_b] - 1u : 0u;
    if (!prepass_emit_def(out, s, g, def_done)) return 0;
    char *txt = prov_clause_text(c);
    if (txt == NULL) return 0;
    fprintf(out, "cnf(p%u, plain, (%s), "
                 "inference(avatar_contradiction_clause, [status(thm)], "
                 "[p%u, sdef%u])).\n", id, txt, t->parent_a, g);
    free(txt);
    return 1;
  }
  const CnfFdRec *fd = cnf_fdrec_at(s, id);
  FofFdPath path;
  if (end > 0.0 && fd != NULL && fd->pre != NULL) {
    path.direct = *t;
    fd = fof_short_fd(s, id, fd, &path, end);
    t = &path.direct;
  }
  if (!prepass_emit_c(out, s, t->parent_a, done, id2cnf, map_cap, def_done, depth + 1, end)) {
    return 0;
  }
  if (!prepass_emit_c(out, s, t->parent_b, done, id2cnf, map_cap, def_done, depth + 1, end)) {
    return 0;
  }
  const CnfGsRow *gs = cnf_gs_proof(s, id);
  if (t->rule == FOL_INF_GS && gs == NULL) {
    return 0;
  }
  for (u32 j = 0u; gs != NULL && j < gs->nparents; j++) {
    if (!prepass_emit_c(out, s, gs->parents[j], done, id2cnf, map_cap, def_done, depth + 1, end)) {
      return 0;
    }
  }
  const char *rule = (u32)t->rule < sizeof fof_inference_names / sizeof fof_inference_names[0]
                         ? fof_inference_names[t->rule] : "unknown";
  u32 asum = (s->cassume != NULL) ? s->cassume[id] : 0u;
  char na[64];
  // Forward demodulation normalized the inference's conclusion before
  // it was stored: the inference record carries the RAW conclusion,
  // then one demodulation record per rewrite cites its unit equation.
  if (fd != NULL && fd->n > 0u && fd->pre != NULL) {
    for (u32 k = 0; k < fd->n; k++) {
      if (!prepass_emit_c(out, s, fd->rule[k], done, id2cnf, map_cap, def_done, depth + 1, end)) {
        return 0;
      }
    }
  }
  u32 nfd = (fd != NULL && fd->pre != NULL) ? fd->n : 0u;
  for (u32 k = 0; k <= nfd; k++) {
    const FolClause *cc = (k == nfd) ? c : (k == 0u ? fd->pre : fd->mid[k - 1u]);
    char *txt = prov_clause_text(cc);
    if (txt == NULL) return 0;
    if (k == nfd) fprintf(out, "cnf(p%u, plain, ", id);
    else fprintf(out, "cnf(p%u_f%u, plain, ", id, k);
    if (asum != 0u) {
      fprintf(out, "(%s", txt);
      prepass_emit_tail(out, s, asum);
      fputs(")", out);
    } else {
      fputs(txt, out);
    }
    free(txt);
    if (k > 0u) {
      fprintf(out, ", inference(demodulation, [status(thm)], [p%u_f%u, %s])).\n",
              id, k - 1u,
              prepass_name(s, fd->rule[k - 1u], id2cnf, map_cap, na, sizeof na));
      continue;
    }
    if (t->rule == FOL_INF_FDEF) {
      char sf[PC_NAME + 16];
      if (!fof_fdi_symbol(cc, sf, sizeof sf)) {
        return 0;
      }
      fprintf(out, ", introduced(definition, [new_symbols(definition, [%s])])).\n", sf);
      continue;
    }
    fprintf(out, ", inference(%s, [status(thm)], [", rule);
    int first = 1;
    if (t->parent_a != FOL_NO_PARENT && t->parent_a < s->n) {
      fputs(prepass_name(s, t->parent_a, id2cnf, map_cap, na, sizeof na), out);
      first = 0;
    }
    if (t->parent_b != FOL_NO_PARENT && t->parent_b < s->n) {
      if (!first) fputs(", ", out);
      fputs(prepass_name(s, t->parent_b, id2cnf, map_cap, na, sizeof na), out);
      first = 0;
    }
    for (u32 j = 0u; gs != NULL && j < gs->nparents; j++) {
      fputs(", ", out);
      fputs(prepass_name(s, gs->parents[j], id2cnf, map_cap, na, sizeof na), out);
    }
    if (t->rule == FOL_INF_EVAL || t->rule == FOL_INF_GVE || t->rule == FOL_INF_ARITH ||
        t->rule == FOL_INF_THI || t->rule == FOL_INF_POLYEVAL || t->rule == FOL_INF_CANCEL ||
        t->rule == FOL_INF_NORM_INEQ || t->rule == FOL_INF_THEORY_FLATTENING) {
      fputs(first ? "theory(arithmetic)" : ", theory(arithmetic)", out);
    } else if (t->rule == FOL_INF_CC) {
      fputs(first ? "theory(equality)" : ", theory(equality)", out);
    }
    fputs("])).\n", out);
  }
  return 1;
}

// The steps of id's derivation for the lemma log: prepass_emit_c under the lane's logging
// preprocessing context.
static int prepass_emit_logged(FILE *out, CnfState *s, u32 id, u8 *done, const int *id2cnf,
                               int map_cap, u8 *def_done) {
  struct FofVppPrf save = g_fof_vpp_prf;
  g_fof_vpp_prf = g_lemma_vpp;
  int ok = prepass_emit_c(out, s, id, done, id2cnf, map_cap, def_done, 0u, 0.0);
  g_lemma_vpp   = g_fof_vpp_prf;
  g_fof_vpp_prf = save;
  return ok;
}

// --- the AVATAR closing core ---------------------------------------
// The closing family as the engine's guard clauses: split record e is
// ~neg | pos, branch contradiction r (record n_split + r) is ~mask.
// Record c into lits (guard g is CDCL variable g); its length.
static u32 pp_core_clause(const CnfState *s, u32 c, CdclLit *lits) {
  u32 pos = 0u, neg;
  if (c < s->n_split) {
    pos = s->split_pos[c];
    neg = s->split_neg[c];
  } else {
    neg = s->refut_mask[c - s->n_split];
  }
  u32 np, nn, k = 0u;
  const u32 *gp = cnf_aset_list(s, pos, &np);
  const u32 *gn = cnf_aset_list(s, neg, &nn);
  for (u32 i = 0; i < np; i++) {
    lits[k++] = cdcl_lit(gp[i], 0);
  }
  for (u32 i = 0; i < nn; i++) {
    lits[k++] = cdcl_lit(gn[i], 1);
  }
  return k;
}

// An unsatisfiable subset of the closing family.  Record c enters a
// CDCL instance as (record v ~sel_c); a solve under every selector
// fails on a subset of them (the analyzed final conflict), and deletion
// then drops each record whose removal keeps the rest unsatisfiable,
// while the solves fit a conflict budget and a wall of PP_CORE_WALL, at
// most half of what the lane has left (the proof is printed in the
// rest; a late lane prints none): every core along the way is
// unsatisfiable, so a stop only leaves it less small.  The deletion pass
// is a solve per record under all the others; SWV424-1.200's 3716
// records took 38 s of it past a 2 s lane.  NULL (cite every record) on
// allocation failure or when the family does not test unsatisfiable.
#define PP_CORE_CONFLICTS 2000000u
#define PP_CORE_WALL      2.0
static double g_pp_core_end = 0.0;
static int pp_core_late(void *arg) {
  (void)arg;
  return cli_fe_late() || cli_wall_now() >= g_pp_core_end;
}

// Match each record with only one remaining guard to that guard and
// remove the guard everywhere. Every matched guard must occur again in
// a later record. If one record remains unmatched, these paths all lead
// to it, so shifting along a path matches any single deletion.
static int pp_core_matching(const CnfState *s, const CdclLit *failed, u32 count,
                            CdclLit *lits, CdclLit *queue) {
  if (!count || count - 1u > s->n_guards || pp_core_late(NULL)) {
    return 0;
  }
  typedef struct {
    u32 left, guard_xor;
  } Row;
  Row *rows = (Row *)calloc(count, sizeof(Row));
  u32 *off  = (u32 *)calloc((size_t)s->n_guards + 1u, sizeof(u32));
  u32 *uses = NULL;
  int ok = 0;
  if (!rows || !off) {
    goto done;
  }
  u32 tail = 0u, total = 0u;
  for (u32 i = 0u; i < count; i++) {
    if ((i & 1023u) == 0u && pp_core_late(NULL)) {
      goto done;
    }
    u32 c = cdcl_var(failed[i]) - s->n_guards;
    u32 n = pp_core_clause(s, c, lits);
    if (n > UINT32_MAX - total) {
      goto done;
    }
    total += n;
    rows[i].left = n;
    for (u32 j = 0u; j < n; j++) {
      u32 g = cdcl_var(lits[j]);
      rows[i].guard_xor ^= g;
      off[g]++;
    }
    if (n == 1u) {
      queue[tail++] = i;
    }
  }
  u32 guards = 0u, end = 0u;
  for (u32 g = 0u; g < s->n_guards; g++) {
    if ((g & 1023u) == 0u && pp_core_late(NULL)) {
      goto done;
    }
    if (off[g] == 1u) {
      goto done;
    }
    guards += off[g] != 0u;
    end += off[g];
    off[g] = end;
  }
  if (guards != count - 1u) {
    goto done;
  }
  off[s->n_guards] = end;
  uses = (u32 *)calloc((size_t)total + 1u, sizeof(u32));
  if (!uses) {
    goto done;
  }
  for (u32 i = 0u; i < count; i++) {
    if ((i & 1023u) == 0u && pp_core_late(NULL)) {
      goto done;
    }
    u32 c = cdcl_var(failed[i]) - s->n_guards;
    u32 n = pp_core_clause(s, c, lits);
    for (u32 j = 0u; j < n; j++) {
      uses[--off[cdcl_var(lits[j])]] = i;
    }
  }
  u32 matched = 0u;
  for (u32 head = 0u; head < tail; head++) {
    if ((head & 1023u) == 0u && pp_core_late(NULL)) {
      goto done;
    }
    Row *row = &rows[queue[head]];
    if (!row->left) {
      continue;
    }
    // XOR cancels each removed index, leaving the last guard.
    u32 g = row->guard_xor;
    matched++;
    for (u32 j = off[g]; j < off[g + 1u]; j++) {
      u32 i = uses[j];
      rows[i].guard_xor ^= g;
      if (--rows[i].left == 1u) {
        queue[tail++] = i;
      }
    }
  }
  ok = matched == count - 1u;
done:
  free(uses);
  free(off);
  free(rows);
  return ok;
}

// Every subsequent deletion test uses a subset of the failed selectors.
// Set the other selectors false at level zero, satisfying their clauses.
// Guards absent from the retained clauses can then take either value.
static int pp_core_pin_unused(const CnfState *s, Cdcl *sat, const u8 *on, CdclLit *lits) {
  u8 *used = (u8 *)calloc((size_t)s->n_guards + 1u, 1u);
  if (used == NULL) {
    return 0;
  }
  int ok = 0;
  for (u32 c = 0u; c < s->n_split + s->n_refut; c++) {
    if ((c & 1023u) == 0u && pp_core_late(NULL)) {
      goto done;
    }
    if (on[c]) {
      u32 n = pp_core_clause(s, c, lits);
      for (u32 j = 0u; j < n; j++) {
        used[cdcl_var(lits[j])] = 1u;
      }
    } else {
      CdclLit off = cdcl_lit(s->n_guards + c, 1u);
      if (!cdcl_add_clause(sat, &off, 1u)) {
        goto done;
      }
    }
  }
  for (u32 g = 0u; g < s->n_guards; g++) {
    if ((g & 1023u) == 0u && pp_core_late(NULL)) {
      goto done;
    }
    if (!used[g]) {
      CdclLit off = cdcl_lit(g, 1u);
      if (!cdcl_add_clause(sat, &off, 1u)) {
        goto done;
      }
    }
  }
  ok = 1;
done:
  free(used);
  return ok;
}

static u8 *pp_avatar_core(const CnfState *s) {
  u32 n = s->n_split + s->n_refut;
  if (n == 0u) {
    return NULL;
  }
  u32 width = 1u;
  for (u32 c = 0; c < n; c++) {
    u32 pos = (c < s->n_split) ? s->split_pos[c] : 0u;
    u32 neg = (c < s->n_split) ? s->split_neg[c] : s->refut_mask[c - s->n_split];
    u32 np, nn;
    cnf_aset_list(s, pos, &np);
    cnf_aset_list(s, neg, &nn);
    if (np + nn + 1u > width) {
      width = np + nn + 1u;
    }
  }
  Cdcl    *sat  = cdcl_new();
  u8      *on   = (u8 *)calloc((size_t)n, 1);
  CdclLit *lits = (CdclLit *)malloc((size_t)width * sizeof(CdclLit));
  CdclLit *as   = (CdclLit *)malloc((size_t)n * sizeof(CdclLit));
  u8      *core = NULL;
  if (sat == NULL || on == NULL || lits == NULL || as == NULL) {
    goto done;
  }
  double now  = cli_wall_now();
  double span = PP_CORE_WALL;
  if (g_cli_fe_deadline > 0.0 && 0.5 * (g_cli_fe_deadline - now) < span) {
    span = 0.5 * (g_cli_fe_deadline - now);
  }
  g_pp_core_end = now + span;
  sat->poll     = pp_core_late;
  for (u32 v = 0; v < s->n_guards + n; v++) {
    if (cdcl_new_var(sat) == CDCL_NONE) {
      goto done;
    }
  }
  for (u32 c = 0; c < n; c++) {
    u32 k = pp_core_clause(s, c, lits);
    lits[k++] = cdcl_lit(s->n_guards + c, 1);
    if (!cdcl_add_clause(sat, lits, k) && sat->oom) {
      goto done;
    }
    as[c] = cdcl_lit(s->n_guards + c, 0);
  }
  u64 budget = PP_CORE_CONFLICTS;
  u64 c0 = sat->conflicts;
  if (cdcl_solve(sat, as, n, budget) != 0 || sat->final_n == 0u) {
    goto done;
  }
  for (u32 i = 0; i < sat->final_n; i++) {
    on[cdcl_var(sat->final[i]) - s->n_guards] = 1u;
  }
  // On this fresh solver, propagation alone gives a minimal core.
  // Each record before the failed selector in this core forced a distinct guard.
  // Deleting that last record leaves a matching to those guards. For
  // any other deletion, shift the matching along its implication path
  // to the last record. Each survivor can satisfy its own matched literal.
  if ((sat->conflicts == 0u && sat->decisions == 0u) ||
      pp_core_matching(s, sat->final, sat->final_n, lits, as)) {
    goto retain;
  }
  if (sat->final_n < n && !pp_core_pin_unused(s, sat, on, lits)) {
    goto retain;
  }
  for (u32 c = 0; c < n; c++) {
    u64 used = sat->conflicts - c0;
    if (used >= budget || pp_core_late(NULL)) {
      break;
    }
    if (!on[c]) {
      continue;
    }
    u32 na = 0u;
    for (u32 d = 0; d < n; d++) {
      if (on[d] && d != c) {
        as[na++] = cdcl_lit(s->n_guards + d, 0);
      }
    }
    int r = cdcl_solve(sat, as, na, budget - used);
    if (r == 0 && sat->final_n > 0u) {
      memset(on, 0, (size_t)n);
      for (u32 i = 0; i < sat->final_n; i++) {
        on[cdcl_var(sat->final[i]) - s->n_guards] = 1u;
      }
    }
  }
retain:
  core = on;
  on = NULL;
done:
  cdcl_free(sat);
  free(on);
  free(lits);
  free(as);
  return core;
}

// The AVATAR closing block: the branch refutations of an unsatisfiable
// core of the closing family as avatar_contradiction_clause records,
// its split events as avatar_split_clause records (citing the split
// original + the guard definitions), and the terminal
// avatar_sat_refutation $false citing them -- the engine's CDCL solve showed
// the whole family unsatisfiable, pp_avatar_core shrinks it to what the
// refutation needs (every record when the core cannot be computed).
static int prepass_emit_avatar(FILE *out, CnfState *s, u8 *done,
                               const int *id2cnf, int map_cap, u8 *def_done) {
  char na[64];
  u8  *core = pp_avatar_core(s);
  int  ok   = 0;
  for (u32 r = 0; r < s->n_refut; r++) {
    if (core != NULL && !core[s->n_split + r]) continue;
    if (!prepass_emit_c(out, s, s->refut_id[r], done, id2cnf, map_cap, def_done, 0, 0.0)) {
      goto finish;
    }
    fprintf(out, "cnf(sct%u, plain, (", r);
    int first = 1;
    prepass_emit_guards(out, s, s->refut_mask[r], 1, &first);
    fprintf(out, "), inference(avatar_contradiction_clause, [status(thm)], "
                 "[p%u])).\n", s->refut_id[r]);
  }
  for (u32 e = 0; e < s->n_split; e++) {
    if (core != NULL && !core[e]) continue;
    if (!prepass_emit_c(out, s, s->split_orig[e], done, id2cnf, map_cap, def_done, 0, 0.0)) {
      goto finish;
    }
    u32 np, nn = 0u;
    const u32 *gp = cnf_aset_list(s, s->split_pos[e], &np);
    // A theory conflict names its literals by both signs:
    // the definitions of the negated names are premises too.
    const u32 *gn = (s->cindexed[s->split_orig[e]] & CNF_THEORY_CONFLICT)
                      ? cnf_aset_list(s, s->split_neg[e], &nn) : NULL;
    for (u32 i = 0; i < np + nn; i++) {
      u32 g = (i < np) ? gp[i] : gn[i - np];
      if (s->guard_comp[g] < s->n && !prepass_emit_def(out, s, g, def_done)) goto finish;
    }
    fprintf(out, "cnf(ssp%u, plain, (", e);
    int first = 1;
    prepass_emit_guards(out, s, s->split_neg[e], 1, &first);
    prepass_emit_guards(out, s, s->split_pos[e], 0, &first);
    fprintf(out, "), inference(avatar_split_clause, [status(thm)], [%s",
            prepass_name(s, s->split_orig[e], id2cnf, map_cap, na, sizeof na));
    for (u32 i = 0; i < np + nn; i++) {
      u32 g = (i < np) ? gp[i] : gn[i - np];
      if (def_done[g]) fprintf(out, ", sdef%u", g);
    }
    fputs("])).\n", out);
  }
  fputs("cnf(sat_ref, plain, $false, "
        "inference(avatar_sat_refutation, [status(thm)], [", out);
  {
    int first = 1;
    for (u32 e = 0; e < s->n_split; e++) {
      if (core != NULL && !core[e]) continue;
      fprintf(out, "%sssp%u", first ? "" : ", ", e);
      first = 0;
    }
    for (u32 r = 0; r < s->n_refut; r++) {
      if (core != NULL && !core[s->n_split + r]) continue;
      fprintf(out, "%ssct%u", first ? "" : ", ", r);
      first = 0;
    }
  }
  fputs("])).\n", out);
  ok = 1;
finish:
  free(core);
  return ok;
}

// 1 when the proof is typed.
static int prepass_save_proof(char *text, int ok, int lift) {
  if (!ok || text == NULL) {
    embedded_free_stream_buffer(text);
    prov_reset_emitted();
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(text);
  if (lift && g_prov_lift != NULL && g_cli_prepass_proof != NULL) {
    char *typed = g_prov_lift(g_cli_prepass_proof);
    if (typed != NULL) {
      free(g_cli_prepass_proof);
      g_cli_prepass_proof = typed;
      return 1;
    }
  }
  return 0;
}

static int prepass_print_proof(CnfState *s, const int *id2cnf, int map_cap) {
  // The outright root: an empty clause with EMPTY assumptions.  When
  // only conditional empties exist, the refutation is the AVATAR SAT
  // closure over the recorded guard theory.
  u32 root = ~0u;
  for (u32 i = 0; i < s->n; i++) {
    const FolClause *c = cnf_clause_at(s, i);
    if (c != NULL && c->n_lits == 0u &&
        (s->cassume == NULL || s->cassume[i] == 0u)) { root = i; break; }
  }
  // The avatar block claims the recorded guard theory is UNSAT --
  // only the engine's own solver closure (ATP_PROVED) justifies that.
  // Congruence closure conflicts (acc=on) can close it without a
  // branch refutation.
  u8 avatar = (root == ~0u && (s->n_refut > 0u || s->n_split > 0u) &&
               s->status == ATP_PROVED) ? 1u : 0u;
  if ((root == ~0u && !avatar) || g_ep_lost) return 0;
  char *bufp = NULL;
  size_t plen = 0;
  FILE *ms = open_memstream(&bufp, &plen);
  if (ms == NULL) return 0;
  u8 *done = (u8 *)calloc(s->n, 1u);
  u8 *def_done = (u8 *)calloc((size_t)s->n_guards + 1u, 1u);
  int ok = (done != NULL && def_done != NULL);
  g_ep_def_done = 0u;
  if (ok) {
    // The lane's own steps go after those of the lemmas it imported from other lanes.
    char  *own  = NULL;
    size_t olen = 0;
    FILE  *os   = open_memstream(&own, &olen);
    g_lemma_ncited = 0u;
    ok = os != NULL &&
         (avatar ? prepass_emit_avatar(os, s, done, id2cnf, map_cap, def_done)
                 : prepass_emit_c(os, s, root, done, id2cnf, map_cap, def_done, 0, fof_short_end()));
    if (os != NULL) {
      fclose(os);
    }
    fprintf(ms, "%% SZS output start Proof for %s\n", g_cli_probpath);
    ok = ok && lemma_share_closure(ms);
    if (own != NULL) {
      fputs(own, ms);
    }
    lemma_stream_free(own);
    fprintf(ms, "%% SZS output end Proof for %s\n", g_cli_probpath);
  }
  fclose(ms);
  free(done);
  free(def_done);
  // Keep the explicit component premises of nested congruence resolutions.
  return prepass_save_proof(bufp, ok, !s->smt_nested_used);
}

static void prepass_emit_proof(CnfState *s, const int *id2cnf, int map_cap) {
  g_prov_defs = g_prov_lift != NULL && !s->smt_nested_used;
  if (!prepass_print_proof(s, id2cnf, map_cap) && g_prov_defs == 2) {
    // An erased proof names what it needs in its clauses.
    free(g_cli_prepass_proof);
    g_cli_prepass_proof = NULL;
    g_prov_defs = 0;
    prov_reset_emitted();
    prepass_print_proof(s, id2cnf, map_cap);
  }
  g_prov_defs = 0;
}

// --- distribution blow-up guard ------------------------------------------
// Bottom-up count over the AND/OR skeleton of an NNF+Skolemized formula
// (explicit stacks, any depth): a literal counts 1, AND sums, OR sums
// (`mul_or` 0) or multiplies (`mul_or` 1), every node saturating at
// `sat` once past `cap`.
typedef struct { Term t; u32 lab; u8 join; } FofCountTask;
static FofCountTask *g_fcnt_task = NULL;
static u32           g_fcnt_task_cap = 0u;
static u32          *g_fcnt_val = NULL;
static u32           g_fcnt_val_cap = 0u;

static u32 fof_skeleton_count(Term f, u32 cap, u32 sat, int mul_or) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_fcnt_task, g_fcnt_task_cap, nt);
  g_fcnt_task[nt++] = (FofCountTask){ f, 0u, 0u };
  while (nt > 0u) {
    fol_poll();
    FofCountTask k = g_fcnt_task[--nt];
    if (k.join) {
      u64 b = g_fcnt_val[--nv];
      u64 a = g_fcnt_val[--nv];
      u64 v = (k.lab == FOL_LAB_OR && mul_or) ? a * b : a + b;
      g_fcnt_val[nv++] = (v > (u64)cap) ? sat : (u32)v;
      continue;
    }
    u32 lab = (term_tag(k.t) == TAG_CTR) ? term_ext(k.t) : 0u;
    if (lab == FOL_LAB_AND || lab == FOL_LAB_OR) {
      FOL_RESERVE(g_fcnt_task, g_fcnt_task_cap, nt + 2u);
      g_fcnt_task[nt++] = (FofCountTask){ 0, lab, 1u };
      g_fcnt_task[nt++] = (FofCountTask){ term_ctr_at(k.t, 1u), 0u, 0u };
      g_fcnt_task[nt++] = (FofCountTask){ term_ctr_at(k.t, 0u), 0u, 0u };
      continue;
    }
    FOL_RESERVE(g_fcnt_val, g_fcnt_val_cap, nv);
    g_fcnt_val[nv++] = 1u;
  }
  return g_fcnt_val[0];
}

// Estimate the naive-distribution clause count of an NNF+Skolemized
// formula: a literal counts 1, AND sums, OR multiplies.  Saturates at
// cap + 1 so callers compare against the bound without overflow.
static u32 fof_cnf_estimate(Term f, u32 cap) {
  return fof_skeleton_count(f, cap, cap + 1u, 1);
}
static u32 fof_distrib_bound(void) {
  const char *e = getenv("THVM_ATP_FOF_DISTRIB");
  if (e != NULL && atoi(e) > 0) return (u32)atoi(e);
  return 512u;
}
static int g_fof_nm_override = -1;
static u32 fof_naming_threshold_of(int override) {
  if (override >= 0) {
    return (u32)override;
  }
  const char *e = getenv("THVM_ATP_FOF_NM");
  if (e != NULL) {
    int v = atoi(e);
    return (v >= 0) ? (u32)v : 8u;
  }
  return 8u;
}
static u32 fof_naming_threshold(void) {
  return fof_naming_threshold_of(g_fof_nm_override);
}
// Literal occurrences of an NNF+Skolemized formula (saturating at cap).
static u32 fof_atom_count(Term f, u32 cap) {
  return fof_skeleton_count(f, cap, cap, 0);
}
// Distribute unless it BLOWS UP: past the bound AND past twice the
// formula's literal count.  A big conjunction (or one disjunct over a big
// conjunction: p(X) => q1(X) & ... & q10000(X)) distributes into as many
// clauses as it has conjuncts -- linear -- and naming its every node
// instead ran the 27MB BIO knowledge base out of Tseitin labels.
static int fof_route_tseitin(Term sk, u32 bound) {
  if (fof_cnf_estimate(sk, bound) <= bound) return 0;
  u32 atoms = fof_atom_count(sk, 0x3FFFFFFFu);
  u32 cap = (atoms > bound / 2u) ? 2u * atoms : bound;
  return fof_cnf_estimate(sk, cap) > cap;
}
static int g_fof_tseitin_recs = 0;   // records clausified definitionally

// A record's NNF above this many atoms has its nested equivalences
// named (fol_name_iff); SYN007+1.014's would hold 402,653,182.
#define FOF_IFF_NAME_ATOMS (1u << 16)

// The clausifier.  FOF_CNF_PG: definitional CNF at the naming threshold
// (fol_pg_extract_clauses).  FOF_CNF_NAMING: Vampire's naming before
// Skolemization (fol_name_vampire, Shell/Naming.cpp), then the same.
// FOF_CNF_NEWCNF: Vampire's NewCNF (fol_name_newcnf, Shell/NewCNF.cpp),
// the named pieces distributed. THVM_ATP_FOF_VNM=1 or 2 selects the
// corresponding mode for the input load.  FOF_CNF_VAMPIRE and
// FOF_CNF_VAMPIRE_NEW also read the junctions in Vampire's order and emit
// the clauses in the order of its unit list (Shell/Preprocess.cpp).
enum { FOF_CNF_PG, FOF_CNF_NAMING, FOF_CNF_NEWCNF, FOF_CNF_VAMPIRE, FOF_CNF_VAMPIRE_NEW };
static int g_fof_cnf_override = -1;
static u8 g_fof_erd_off = 0u;
static int g_fof_n_erd = 0;  // clauses the load changed by equality resolution with deletion
static u8 g_fof_updr_off = 0u;
static int fof_cnf_mode_of(int override) {
  if (override >= 0) {
    return override;
  }
  const char *e = getenv("THVM_ATP_FOF_VNM");
  int v = e != NULL ? atoi(e) : 0;
  return v == 1 ? FOF_CNF_NAMING : v == 2 ? FOF_CNF_NEWCNF : FOF_CNF_PG;
}
static int fof_cnf_mode(void) {
  return fof_cnf_mode_of(g_fof_cnf_override);
}

// One formula's clauses: NNF, Skolemization, then definitional or
// distributive CNF.  NULL when the clausifier fails.
static void fof_lane_unit(Term nnf, Term read);
static u8 fof_newcnf_on(void);

static FolClause **fof_clausify_one(Term f, Term *nnf, Term *sk, u32 *nc, int *ts) {
  int mode = fof_cnf_mode();
  if (mode >= FOF_CNF_VAMPIRE) {
    Term raw = fol_nnf_mirror(f);
    *nnf = fol_rectify_reading(raw);
    *sk = fol_skolemize_min(*nnf);
    if (!fof_newcnf_on()) {
      fof_lane_unit(raw, *nnf);
    }
  } else {
    *nnf = mode == FOF_CNF_PG ? fol_nnf(f) : fol_nnf_vampire(f);
    *sk = fol_skolemize_min(*nnf);
  }
  u32 ts0 = g_fol_tseitin_next;
  u32 nm = fof_naming_threshold();
  FolClause **recc;
  *ts = 0;
  g_fol_ts_keep = g_prov_on && g_prov_lift != NULL;
  if (nm > 0u && (mode == FOF_CNF_PG || mode == FOF_CNF_NAMING)) {
    recc = fol_pg_extract_clauses(*sk, nm, nc);
    if (g_fol_tseitin_next > ts0) {
      g_fof_tseitin_recs++;
      *ts = 1;
    }
  } else if (fof_route_tseitin(*sk, fof_distrib_bound())) {
    recc = fol_tseitin_extract_clauses(*sk, nc);
    g_fof_tseitin_recs++;
    *ts = 1;
  } else {
    recc = fol_extract_clauses(fol_distribute(*sk), nc);
    if (g_fol_tseitin_next > ts0) {
      *ts = 1;
    }
  }
  return recc;
}

// --- clausal pre-pass SInE cone -------------------------------------------
// Large non-Horn knowledge bases (the AGT/CSR/MED FOF families run to
// thousands of clauses) swamp the bounded saturation before it ever
// touches the conjecture.  This is tp_sine_pass's trigger discipline
// (generality threshold gt=1 with the rare-cap rc=64 fresh-constant
// fix, tolerance ladder at full trigger depth) replayed at the
// FolClause level over the CLAUSIFIED set, so the pre-pass saturates
// the goal-relevant cone instead of the whole KB.  gen(lab) = number
// of clauses whose literals contain symbol label lab (predicates and
// functions alike; the equality label and the encoding glue are hubs
// and never trigger, exactly as SInE intends).  Conjecture-descended
// clauses (ccnj) plus all-negative clauses (the negated-conjecture
// shape when no role survived) seed the reached set; a clause joins
// when some reached symbol triggers it.  Dropping clauses only
// SHRINKS the saturation input -- a subset refutation is still a
// refutation, and the pre-pass never reports saturation as a result,
// so a cone miss just means giving up the pre-pass wall sooner and
// falling through to the equational lanes (an honest GaveUp).
// Returns a keep[] mask, or NULL for "keep everything" (off, OOM, or
// no seed).
enum { FSINE_CS = 48 };   // per-clause dedup'd symbol-list cap

static void fof_sine_clause_syms(Term t, u32 *lst, int *n) {
  if (term_tag(t) != TAG_CTR) return;
  u32 lab = term_ext(t);
  if (!(g_te_native_neq > 0 && fol_label_is_eq(lab))) {
    u8 seen = 0;
    for (int k = 0; k < *n; k++)
      if (lst[k] == lab) { seen = 1; break; }
    if (!seen && *n < (int)FSINE_CS) lst[(*n)++] = lab;
  }
  u32 nn = term_ctr_n(t);
  for (u32 i = 0; i < nn; i++) fof_sine_clause_syms(term_ctr_at(t, i), lst, n);
}

static struct {
  u64        gen;
  FolClause **cls;
  const u8  *ccnj;
  int        ncl;
  int        thr;
  u32        n_labels;
  FolClause *c0;
  FolClause *c_last;
  u8        *keep;
  u8         valid;
  u8         saturated;
} g_fof_sine_cone_cache;

static struct {
  u64        gen;
  FolClause **cls;
  const u8  *ccnj;
  int        ncl;
  u32        n_labels;
  FolClause *c0;
  FolClause *c_last;
  u8        *lvl;
  u8         valid;
} g_fof_sine_lvl_cache;

static struct {
  u64   gen;
  u32   count;
  u32   ns;
  u8    ignore_eq;
  u8    source_only;
  u32  *offsets;
  u32  *symbols;
  u8    valid;
} g_fof_frel_cache;

static u64 g_fof_sine_gen = 1u;

static struct {
  const u8 *base;
  u8       *formulas;
  u8       *clauses;
  u8        mode;
  u8        limit;
  u8        unary;
} g_fof_gtg_cache;

static void fof_sine_cache_invalidate(void) {
  g_fof_sine_gen++;
  free(g_fof_sine_cone_cache.keep);
  memset(&g_fof_sine_cone_cache, 0, sizeof g_fof_sine_cone_cache);
  free(g_fof_sine_lvl_cache.lvl);
  memset(&g_fof_sine_lvl_cache, 0, sizeof g_fof_sine_lvl_cache);
  free(g_fof_frel_cache.offsets);
  free(g_fof_frel_cache.symbols);
  memset(&g_fof_frel_cache, 0, sizeof g_fof_frel_cache);
  free(g_fof_gtg_cache.formulas);
  free(g_fof_gtg_cache.clauses);
  memset(&g_fof_gtg_cache, 0, sizeof g_fof_gtg_cache);
}

static u8 *fof_sine_cone(FolClause **cls, const u8 *ccnj, int ncl, int thr) {
  u32 n_labels = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next + 1u;
  FolClause *c0 = (ncl > 0) ? cls[0] : NULL;
  FolClause *c_last = (ncl > 0) ? cls[ncl - 1] : NULL;
  if (g_fof_sine_cone_cache.valid &&
      g_fof_sine_cone_cache.gen == g_fof_sine_gen &&
      g_fof_sine_cone_cache.cls == cls &&
      g_fof_sine_cone_cache.ccnj == ccnj &&
      g_fof_sine_cone_cache.ncl == ncl &&
      g_fof_sine_cone_cache.thr == thr &&
      g_fof_sine_cone_cache.n_labels == n_labels &&
      g_fof_sine_cone_cache.c0 == c0 &&
      g_fof_sine_cone_cache.c_last == c_last) {
    if (g_fof_sine_cone_cache.keep == NULL || g_fof_sine_cone_cache.saturated) {
      return NULL;
    }
    u8 *copy = (u8 *)malloc((size_t)ncl);
    if (copy != NULL) {
      memcpy(copy, g_fof_sine_cone_cache.keep, (size_t)ncl);
    }
    return copy;
  }
  u32 (*csym)[FSINE_CS] = malloc((size_t)ncl * sizeof *csym);
  int *csym_n = calloc((size_t)ncl, sizeof(int));
  u32 *gen    = calloc((size_t)n_labels, sizeof(u32));
  u8  *reach  = malloc((size_t)n_labels);
  u8  *keep   = malloc((size_t)ncl);
  u8  *seed   = calloc((size_t)ncl, 1u);
  if (csym == NULL || csym_n == NULL || gen == NULL || reach == NULL ||
      keep == NULL || seed == NULL) {
    free(csym); free(csym_n); free(gen); free(reach); free(keep); free(seed);
    return NULL;
  }
  int n_seed = 0;
  for (int c = 0; c < ncl; c++) {
    for (u32 i = 0; i < cls[c]->n_lits; i++)
      fof_sine_clause_syms(cls[c]->lits[i].atom, csym[c], &csym_n[c]);
    for (int k = 0; k < csym_n[c]; k++) gen[csym[c][k]]++;
    u8 sd = ccnj[c];
    if (!sd && cls[c]->n_lits > 0u) {
      sd = 1u;
      for (u32 i = 0; i < cls[c]->n_lits && sd; i++)
        if (!cls[c]->lits[i].sign) sd = 0u;
    }
    seed[c] = sd;
    n_seed += sd;
  }
  if (n_seed == 0) {   // nothing goal-shaped to grow from: keep everything
    free(csym); free(csym_n); free(gen); free(reach); free(keep); free(seed);
    return NULL;
  }
  // Tolerance-first ladder at full trigger depth (no rounds cuts: the
  // pre-pass has no hard capacity cap, and depth amputation is what
  // loses the 15+-trigger CSR-style chains).  First cone at or under
  // the threshold wins; when even tol=1.0 stays over, the LOOSEST cone
  // (tol=1.5) stands -- the pre-pass has no capacity cap to fit, so
  // past the threshold the only cost of width is speed, while
  // over-tightening PROVABLY loses refutations (CSR201's tol=1.0 cone
  // saturates in half the wall guard: the miss is then certain for
  // that lane, where the wider cone keeps the search alive).
  const u32 gt = 1u, rc = 64u;
  const double tols[3] = { 1.5, 1.2, 1.0 };
  u8 *keep15 = NULL;   // the tol=1.5 cone, kept as the no-fit fallback
  int kept = ncl;
  double tol_used = tols[0];
  for (int a = 0; a < 3; a++) {
    double tol = tols[a];
    memset(keep, 0, (size_t)ncl);
    memset(reach, 0, (size_t)n_labels);
    for (int c = 0; c < ncl; c++) {
      if (!seed[c]) continue;
      keep[c] = 1u;
      for (int k = 0; k < csym_n[c]; k++) reach[csym[c][k]] = 1u;
    }
    for (int rd = 0; rd < 64; rd++) {
      u8 grew = 0;
      for (int c = 0; c < ncl; c++) {
        if (keep[c]) continue;
        u32 min_all = 0xffffffffu, min_ex = 0xffffffffu;
        for (int k = 0; k < csym_n[c]; k++) {
          u32 g = gen[csym[c][k]];
          if (g < min_all) min_all = g;
          if (g > gt && g < min_ex) min_ex = g;
        }
        u32 mingen = (min_ex <= rc) ? min_ex : min_all;
        u8 hit = 0;
        for (int k = 0; k < csym_n[c] && !hit; k++) {
          u32 sy = csym[c][k];
          if (!reach[sy]) continue;
          if (gen[sy] <= gt || (double)gen[sy] <= tol * (double)mingen) hit = 1;
        }
        if (hit) {
          keep[c] = 1u;
          grew = 1u;
          for (int k = 0; k < csym_n[c]; k++) reach[csym[c][k]] = 1u;
        }
      }
      if (!grew) break;
    }
    kept = 0;
    for (int c = 0; c < ncl; c++) kept += keep[c];
    tol_used = tol;
    if (kept <= thr) break;
    if (a == 0) {
      keep15 = malloc((size_t)ncl);
      if (keep15 != NULL) memcpy(keep15, keep, (size_t)ncl);
    }
  }
  if (kept > thr && keep15 != NULL) {   // no fit: the loosest cone stands
    memcpy(keep, keep15, (size_t)ncl);
    kept = 0;
    for (int c = 0; c < ncl; c++) kept += keep[c];
    tol_used = tols[0];
  }
  free(keep15);
  fprintf(stderr, "FindProof: FOF pre-pass SInE: %d/%d clause(s) "
          "(tol=%.2f gt=%u rc=%u)\n", kept, ncl, tol_used, gt, rc);
  free(csym); free(csym_n); free(gen); free(reach); free(seed);
  free(g_fof_sine_cone_cache.keep);
  g_fof_sine_cone_cache.keep = NULL;
  if (kept >= ncl) {
    free(keep);
    g_fof_sine_cone_cache.gen = g_fof_sine_gen;
    g_fof_sine_cone_cache.cls = cls;
    g_fof_sine_cone_cache.ccnj = ccnj;
    g_fof_sine_cone_cache.ncl = ncl;
    g_fof_sine_cone_cache.thr = thr;
    g_fof_sine_cone_cache.n_labels = n_labels;
    g_fof_sine_cone_cache.c0 = c0;
    g_fof_sine_cone_cache.c_last = c_last;
    g_fof_sine_cone_cache.valid = 1u;
    g_fof_sine_cone_cache.saturated = 0u;
    return NULL;
  }
  g_fof_sine_cone_cache.keep = (u8 *)malloc((size_t)ncl);
  if (g_fof_sine_cone_cache.keep != NULL) {
    memcpy(g_fof_sine_cone_cache.keep, keep, (size_t)ncl);
    g_fof_sine_cone_cache.gen = g_fof_sine_gen;
    g_fof_sine_cone_cache.cls = cls;
    g_fof_sine_cone_cache.ccnj = ccnj;
    g_fof_sine_cone_cache.ncl = ncl;
    g_fof_sine_cone_cache.thr = thr;
    g_fof_sine_cone_cache.n_labels = n_labels;
    g_fof_sine_cone_cache.c0 = c0;
    g_fof_sine_cone_cache.c_last = c_last;
    g_fof_sine_cone_cache.valid = 1u;
    g_fof_sine_cone_cache.saturated = 0u;
  } else {
    g_fof_sine_cone_cache.valid = 0u;
  }
  return keep;
}

// s2a (Vampire sine_to_age): per-SYMBOL SInE level over the clausified
// set, seeded from the conjecture (explicit ccnj or all-negative)
// clauses.  Level 0 = a conjecture symbol; k = k D-relation steps away;
// ATP_REL_LEVEL_REMOTE = goal-unreachable.  Same generality-triggered
// trigger as fof_sine_cone, but records the round each symbol is first
// reached instead of a keep set.  Returns a malloc'd label-indexed table
// (caller frees) with *out_n entries; NULL on OOM or when nothing is
// goal-shaped to seed from.  Feeds cnf_set_sine_levels for the age lane.
static u8 *fof_sine_sym_levels(FolClause **cls, const u8 *ccnj, int ncl,
                               u32 *out_n) {
  u32 n_labels = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next + 1u;
  FolClause *c0 = (ncl > 0) ? cls[0] : NULL;
  FolClause *c_last = (ncl > 0) ? cls[ncl - 1] : NULL;
  if (g_fof_sine_lvl_cache.valid &&
      g_fof_sine_lvl_cache.gen == g_fof_sine_gen &&
      g_fof_sine_lvl_cache.cls == cls &&
      g_fof_sine_lvl_cache.ccnj == ccnj &&
      g_fof_sine_lvl_cache.ncl == ncl &&
      g_fof_sine_lvl_cache.n_labels == n_labels &&
      g_fof_sine_lvl_cache.c0 == c0 &&
      g_fof_sine_lvl_cache.c_last == c_last) {
    if (g_fof_sine_lvl_cache.lvl == NULL) {
      return NULL;
    }
    u8 *copy = (u8 *)malloc((size_t)n_labels);
    if (copy != NULL) {
      memcpy(copy, g_fof_sine_lvl_cache.lvl, (size_t)n_labels);
      *out_n = n_labels;
    }
    return copy;
  }
  u32 (*csym)[FSINE_CS] = malloc((size_t)ncl * sizeof *csym);
  int *csym_n = calloc((size_t)ncl, sizeof(int));
  u32 *gen    = calloc((size_t)n_labels, sizeof(u32));
  u8  *reach  = calloc((size_t)n_labels, 1u);
  u8  *lvl    = malloc((size_t)n_labels);
  if (csym == NULL || csym_n == NULL || gen == NULL || reach == NULL ||
      lvl == NULL) {
    free(csym); free(csym_n); free(gen); free(reach); free(lvl);
    return NULL;
  }
  for (u32 i = 0; i < n_labels; i++) lvl[i] = ATP_REL_LEVEL_REMOTE;
  for (int c = 0; c < ncl; c++) {
    for (u32 i = 0; i < cls[c]->n_lits; i++)
      fof_sine_clause_syms(cls[c]->lits[i].atom, csym[c], &csym_n[c]);
    for (int k = 0; k < csym_n[c]; k++) gen[csym[c][k]]++;
  }
  int n_seed = 0;
  for (int c = 0; c < ncl; c++) {
    u8 sd = ccnj[c];
    if (!sd && cls[c]->n_lits > 0u) {
      sd = 1u;
      for (u32 i = 0; i < cls[c]->n_lits && sd; i++)
        if (!cls[c]->lits[i].sign) sd = 0u;
    }
    if (!sd) continue;
    n_seed++;
    for (int k = 0; k < csym_n[c]; k++) {
      if (lvl[csym[c][k]] == ATP_REL_LEVEL_REMOTE) lvl[csym[c][k]] = 0u;
      reach[csym[c][k]] = 1u;
    }
  }
  if (n_seed == 0) {
    free(csym); free(csym_n); free(gen); free(reach); free(lvl);
    return NULL;
  }
  const u32 gt = 1u, rc = 64u;
  const double tol = 1.5;
  for (int rd = 0; rd < 64; rd++) {
    u8 grew = 0;
    for (int c = 0; c < ncl; c++) {
      u32 min_all = 0xffffffffu, min_ex = 0xffffffffu;
      for (int k = 0; k < csym_n[c]; k++) {
        u32 g = gen[csym[c][k]];
        if (g < min_all) min_all = g;
        if (g > gt && g < min_ex) min_ex = g;
      }
      u32 mingen = (min_ex <= rc) ? min_ex : min_all;
      u8 hit = 0;
      for (int k = 0; k < csym_n[c] && !hit; k++) {
        u32 sy = csym[c][k];
        if (!reach[sy]) continue;
        if (gen[sy] <= gt || (double)gen[sy] <= tol * (double)mingen) hit = 1;
      }
      if (!hit) continue;
      for (int k = 0; k < csym_n[c]; k++) {
        u32 sy = csym[c][k];
        if (lvl[sy] == ATP_REL_LEVEL_REMOTE) {
          lvl[sy] = (u8)(rd + 1);
          reach[sy] = 1u;
          grew = 1u;
        }
      }
    }
    if (!grew) break;
  }
  free(csym); free(csym_n); free(gen); free(reach);
  free(g_fof_sine_lvl_cache.lvl);
  g_fof_sine_lvl_cache.lvl = (u8 *)malloc((size_t)n_labels);
  if (g_fof_sine_lvl_cache.lvl != NULL) {
    memcpy(g_fof_sine_lvl_cache.lvl, lvl, (size_t)n_labels);
    g_fof_sine_lvl_cache.gen = g_fof_sine_gen;
    g_fof_sine_lvl_cache.cls = cls;
    g_fof_sine_lvl_cache.ccnj = ccnj;
    g_fof_sine_lvl_cache.ncl = ncl;
    g_fof_sine_lvl_cache.n_labels = n_labels;
    g_fof_sine_lvl_cache.c0 = c0;
    g_fof_sine_lvl_cache.c_last = c_last;
    g_fof_sine_lvl_cache.valid = 1u;
  } else {
    g_fof_sine_lvl_cache.valid = 0u;
  }
  *out_n = n_labels;
  return lvl;
}

// Symbol precedences, Vampire's sp values (Shell/Options.hpp SymbolPrecedence): greater last.
enum {
  FOF_SP_OCCURRENCE, FOF_SP_FREQUENCY, FOF_SP_REVERSE_FREQUENCY,
  FOF_SP_ARITY, FOF_SP_REVERSE_ARITY, FOF_SP_UNARY_FIRST, FOF_SP_UNARY_FREQUENCY,
  FOF_SP_CONST_MAX, FOF_SP_CONST_MIN, FOF_SP_CONST_FREQUENCY, FOF_SP_WEIGHTED_FREQUENCY,
  FOF_SP_REVERSE_WEIGHTED_FREQUENCY
};

enum {
  FOF_SPB_NONE, FOF_SPB_GOAL, FOF_SPB_UNITS, FOF_SPB_GOAL_THEN_UNITS,
  FOF_SPB_NON_INTRO, FOF_SPB_INTRO
};

static u8 fof_intro_boost(long sp, long boost) {
  // Kernel/Ordering.cpp bypasses BoostWrapper for occurrence order.
  return sp != FOF_SP_OCCURRENCE && (boost == FOF_SPB_INTRO || boost == FOF_SPB_NON_INTRO);
}

static u8 fof_symbol_introduced(u32 lab) {
  // The reserved naming range includes the equality proxy, installed
  // after ranking. Ground goal definitions use fresh Skolem labels.
  return fol_is_tseitin_aux(lab) || pc_vpp_introduced(lab) ||
         (lab >= FOL_LAB_SKOLEM_BASE && lab - FOL_LAB_SKOLEM_BASE < g_fol_skolem_next);
}

typedef struct {
  int lpo;
  int precedence;
  int boost;
} FofOrder;

typedef struct {
  u32 frequency;
  u32 wfrequency;   // each occurrence counted as often as its clause has literals
  u32 arity;
  u8  groups;
} FofSymbolStats;

enum { FOF_SYMBOL_IN_UNIT = 1u, FOF_SYMBOL_IN_GOAL = 2u, FOF_SYMBOL_IN_INPUT = 4u, FOF_SYMBOL_PRED = 8u };

// The input clauses a preprocessed clause set came from, with their goal flags.
typedef struct {
  FolClause **clauses;
  const u8   *goals;
  int         count;
} FofInput;

typedef struct {
  FofSymbolStats *stats;
  u64            *used;
  u32             labels;
} FofCensus;

static void fof_census_free(FofCensus *c) {
  free(c->stats);
  free(c->used);
}

fn u32 fof_census_next(const FofCensus *c, u32 start) {
  if (start >= c->labels) {
    return c->labels;
  }
  u32 w = start >> 6;
  u64 bits = c->used[w] & (~0ull << (start & 63u));
  while (bits == 0u) {
    if (++w * 64u >= c->labels) {
      return c->labels;
    }
    bits = c->used[w];
  }
  return w * 64u + (u32)__builtin_ctzll(bits);
}

// The input retains its arities and membership flags after preprocessing.
// Usage counts come only from the final clauses (Shell/Property.cpp:106-116,
// 684-686). A bit marks every initialized row in the sparse label range.
static void fof_census_term(FofCensus *c, Term term, u8 groups, u32 w) {
  if (term_tag(term) != TAG_CTR) {
    return;
  }
  u32 label = term_ext(term);
  u32 arity = term_ctr_n(term);
  if (label < c->labels && !(g_te_native_neq > 0 && fol_label_is_eq(label))) {
    FofSymbolStats *s = &c->stats[label];
    u64 bit = 1ull << (label & 63u);
    if (!(c->used[label >> 6] & bit)) {
      c->used[label >> 6] |= bit;
      *s = (FofSymbolStats){0};
    }
    if (!(groups & FOF_SYMBOL_IN_INPUT)) {
      s->frequency++;
      s->wfrequency += w;
      s->arity = arity;
    } else if (s->frequency == 0u) {
      s->arity = arity;
    }
    s->groups |= groups;
  }
  for (u32 i = 0u; i < arity; i++) {
    fof_census_term(c, term_ctr_at(term, i), groups & ~FOF_SYMBOL_PRED, w);
  }
}

static u8 fof_census(FofCensus *c, FolClause **clauses, const u8 *goals, int count,
                     const FofInput *input, u32 n_labels) {
  c->stats = (FofSymbolStats *)malloc(sizeof(*c->stats) * (size_t)n_labels);
  c->used = (u64 *)calloc(((size_t)n_labels + 63u) / 64u, sizeof(u64));
  c->labels = n_labels;
  if (c->stats == NULL || c->used == NULL) {
    fof_census_free(c);
    return 0u;
  }
  for (int i = 0; i < count + (input != NULL ? input->count : 0); i++) {
    const FolClause *cl = i < count ? clauses[i] : input->clauses[i - count];
    u8 groups = FOF_SYMBOL_PRED;
    if (i >= count) {
      groups |= FOF_SYMBOL_IN_INPUT;
    }
    if (i < count ? goals != NULL && goals[i] : input->goals[i - count]) {
      groups |= FOF_SYMBOL_IN_GOAL;
    }
    if (cl->n_lits == 1u) {
      groups |= FOF_SYMBOL_IN_UNIT;
    }
    for (u32 j = 0u; j < cl->n_lits; j++) {
      fof_census_term(c, cl->lits[j].atom, groups, cl->n_lits);
    }
  }
  return 1u;
}

static int fof_u64_cmp(const void *a, const void *b) {
  u64 x = *(const u64 *)a;
  u64 y = *(const u64 *)b;
  return (x > y) - (x < y);
}

// Sort by membership tier, primary precedence, then the symbol's age: its
// label, but the names of preprocessing (sF<n>, sP<n>), which the reader's
// table holds, are younger than the Skolem and naming symbols above it.
static void fof_symbol_precedence_seeded(FolClause **clauses, const u8 *goals, int count,
                                         const FofInput *input, long precedence, long boost,
                                         u32 *ranks, u32 n_labels, u32 shuffle) {
  const u32 label_mask = (1u << 24) - 1u;
  if ((!shuffle && precedence == FOF_SP_OCCURRENCE && !pc_vpp_any_introduced(n_labels) &&
       (boost == FOF_SPB_NONE || boost == FOF_SPB_INTRO || boost == FOF_SPB_NON_INTRO)) ||
      n_labels == 0u || n_labels > label_mask) {
    return;
  }
  FofCensus c;
  if (!fof_census(&c, clauses, goals, count, input, n_labels)) {
    return;
  }
  u64 *keys = (u64 *)malloc((size_t)n_labels * sizeof(*keys));
  if (keys == NULL) {
    fof_census_free(&c);
    return;
  }
  u8 mask = 0u;
  switch (boost) {
    case FOF_SPB_GOAL: mask = FOF_SYMBOL_IN_GOAL; break;
    case FOF_SPB_UNITS: mask = FOF_SYMBOL_IN_UNIT; break;
    case FOF_SPB_GOAL_THEN_UNITS: mask = FOF_SYMBOL_IN_GOAL | FOF_SYMBOL_IN_UNIT; break;
    default: break;
  }
  // Consecutive labels with the same tier and primary key are already
  // a sorted run. Store the end in the first rank slot until expansion.
  u64 prev = UINT64_MAX;
  u32 start = 0u, nruns = 0u;
  const FofSymbolStats zero = {0};
  u8 intro = fof_intro_boost(precedence, boost);
  u32 next = 0u;
  for (u32 i = 0u; i < n_labels;) {
    if (i >= next) {
      next = fof_census_next(&c, i);
    }
    const FofSymbolStats *s = i == next ? &c.stats[i] : &zero;
    u32 primary = 0u;
    u32 a = s->arity > 0x7FFFu ? 0x7FFFu : s->arity;
    u32 rare = 0xFFFFu - (s->frequency > 0xFFFFu ? 0xFFFFu : s->frequency);
    switch (precedence) {
      case FOF_SP_FREQUENCY: primary = UINT32_MAX - s->frequency; break;
      case FOF_SP_REVERSE_FREQUENCY: primary = s->frequency; break;
      case FOF_SP_ARITY: primary = s->arity; break;
      case FOF_SP_REVERSE_ARITY: primary = UINT32_MAX - s->arity; break;
      // Unary symbols greatest, the rest by arity, ties rare symbols greater.
      case FOF_SP_UNARY_FIRST: primary = ((a == 1u ? 0xFFFFu : a) << 16) | rare; break;
      // Unary symbols greatest, then rare symbols greater.
      case FOF_SP_UNARY_FREQUENCY: primary = ((a == 1u ? 1u : 0u) << 16) | rare; break;
      // Constants greatest, the rest by arity.
      case FOF_SP_CONST_MAX: primary = ((a == 0u ? 1u : 0u) << 16) | a; break;
      // Constants least, the rest by reverse arity.
      case FOF_SP_CONST_MIN: primary = ((a == 0u ? 0u : 1u) << 16) | (0x7FFFu - a); break;
      // Constants least, the rest rare symbols greater.
      case FOF_SP_CONST_FREQUENCY: primary = ((a == 0u ? 0u : 1u) << 16) | rare; break;
      case FOF_SP_WEIGHTED_FREQUENCY: primary = UINT32_MAX - s->wfrequency; break;
      case FOF_SP_REVERSE_WEIGHTED_FREQUENCY: primary = s->wfrequency; break;
      default: break;
    }
    u64 tier = s->groups & mask;
    if (intro) {
      tier = fof_symbol_introduced(i) == (boost == FOF_SPB_INTRO);
    }
    u64 key = (tier << 57) | ((u64)primary << 25) | ((u64)(pc_vpp_introduced(i) != 0) << 24);
    if (key != prev) {
      ranks[start] = i;
      start = i;
      prev = key;
      keys[nruns++] = key | i;
    }
    // Only the introduction boost can distinguish two absent labels.
    i = !intro && i < next ? next : i + 1u;
  }
  ranks[start] = n_labels;
  qsort(keys, nruns, sizeof(*keys), fof_u64_cmp);
  // Vampire randomizes the initial permutation before sorting
  // (Kernel/Ordering.cpp:740-780). Permute only occupied ranks within
  // each equal key, even when a gap separates two runs of that key.
  u32 *ties = shuffle ? (u32 *)malloc((size_t)n_labels * sizeof(*ties)) : NULL;
  u32 tied = 0u;
  u32 rank = 0u;
  for (u32 i = 0; i < nruns; i++) {
    u32 first = keys[i] & label_mask;
    u32 end = ranks[first];
    for (u32 j = first; j < end; j++) {
      ranks[j] = rank++;
    }
    if (ties != NULL) {
      for (u32 j = fof_census_next(&c, first); j < end; j = fof_census_next(&c, j + 1u)) {
        ties[tied++] = j;
      }
      if (i + 1u == nruns || (keys[i + 1u] >> 25) != (keys[i] >> 25)) {
        for (u32 n = tied; n > 1u; n--) {
          u32 j = ties[cnf_shuffle_pick(&shuffle, n)];
          u32 k = ties[n - 1u];
          u32 t = ranks[k];
          ranks[k] = ranks[j];
          ranks[j] = t;
        }
        tied = 0u;
      }
    }
  }
  free(ties);
  fof_census_free(&c);
  free(keys);
}

static void fof_symbol_precedence(FolClause **clauses, const u8 *goals, int count,
                                  const FofInput *input, long precedence, long boost,
                                  u32 *ranks, u32 n_labels) {
  fof_symbol_precedence_seeded(clauses, goals, count, input, precedence, boost, ranks, n_labels, 0u);
}

enum {
  FOF_KWS_CONSTANT = 0,
  FOF_KWS_ARITY = 1,
  FOF_KWS_INV_ARITY = 2,
  FOF_KWS_ARITY_SQUARED = 3,
  FOF_KWS_PRECEDENCE = 4,
  FOF_KWS_INV_PRECEDENCE = 5,
  FOF_KWS_FREQUENCY = 6,
  FOF_KWS_INV_FREQUENCY = 7,
  FOF_KWS_INV_ARITY_SQUARED = 8,
  FOF_KWS_FREQUENCY_UNIT_TAGS = 9,
};

// Assign admissible KBO symbol weights (all >= var_weight == 1) according to
// Vampire's kbo_weight_generation_scheme (kws).  Under exact as it does over
// its signature, which still holds the symbols preprocessing removed: the
// predicates and the numerals weigh 1 whatever the scheme (Kernel/KBO.hpp:35,
// KboSpecialWeights::tryGetWeight).
static void fof_kbo_weights(FolClause **clauses, int count, const FofInput *input, u8 apart, u8 exact,
                            u8 kws, const u32 *prec, u32 *weights, u32 n_labels) {
  if (kws == FOF_KWS_CONSTANT || n_labels == 0u) return;
  u8 by_rank = kws == FOF_KWS_PRECEDENCE || kws == FOF_KWS_INV_PRECEDENCE;
  FofCensus c;
  if (!fof_census(&c, clauses, NULL, count, by_rank || exact ? input : NULL, n_labels)) {
    return;
  }
  FofSymbolStats *stats = c.stats;
  if (by_rank) {
    // Compact rank over the symbols of the final and the input clauses, so
    // weights stay bounded and strictly monotonic with precedence (inv:
    // antitonic). Functions and predicates are ranked apart.
    // Over a part of the problem they keep one joint rank: apart, the ranks
    // of the few symbols seen come out so low that a definition's constant
    // outweighs the term it names.
    u64 *keys = (u64 *)malloc((size_t)(n_labels + 1u) * sizeof(*keys));
    for (u32 kind = 0u; keys != NULL && kind < (apart ? 2u : 1u); kind++) {
      u32 k = 0u;
      for (u32 i = fof_census_next(&c, 0u); i < n_labels; i = fof_census_next(&c, i + 1u)) {
        if (!apart || !!(stats[i].groups & FOF_SYMBOL_PRED) == kind) {
          keys[k++] = ((u64)prec[i] << 32) | (u64)i;
        }
      }
      qsort(keys, k, sizeof(*keys), fof_u64_cmp);
      for (u32 r = 0u; r < k; r++) {
        u32 sym = (u32)(keys[r] & 0xFFFFFFFFu);
        if (!exact || (kind == 0u && !fol_arith_numeral(sym))) {
          weights[sym] = kws == FOF_KWS_PRECEDENCE ? r + 1u : k - r;
        }
      }
    }
    free(keys);
    fof_census_free(&c);
    return;
  }
  u32 max_arity = 0u;
  u32 max_freq = 0u;
  for (u32 i = fof_census_next(&c, 0u); i < n_labels; i = fof_census_next(&c, i + 1u)) {
    if (exact && (stats[i].groups & FOF_SYMBOL_PRED)) {
      continue;
    }
    if ((exact || stats[i].frequency > 0u) && stats[i].arity > max_arity) {
      max_arity = stats[i].arity;
    }
    if (stats[i].frequency > max_freq) {
      max_freq = stats[i].frequency;
    }
  }
  for (u32 i = fof_census_next(&c, 0u); i < n_labels; i = fof_census_next(&c, i + 1u)) {
    if (exact ? (stats[i].groups & FOF_SYMBOL_PRED) || fol_arith_numeral(i) : stats[i].frequency == 0u) {
      continue;
    }
    u32 a = stats[i].arity;
    switch (kws) {
      case FOF_KWS_ARITY:             weights[i] = a + 1u; break;
      case FOF_KWS_INV_ARITY:         weights[i] = (max_arity - a) + 1u; break;
      case FOF_KWS_ARITY_SQUARED:     weights[i] = a * a + 1u; break;
      case FOF_KWS_INV_ARITY_SQUARED: weights[i] = (max_arity * max_arity - a * a) + 1u; break;
      case FOF_KWS_FREQUENCY_UNIT_TAGS:
      case FOF_KWS_FREQUENCY:         weights[i] = stats[i].frequency + (stats[i].frequency == 0u); break;
      case FOF_KWS_INV_FREQUENCY:     weights[i] = (max_freq - stats[i].frequency) + 1u; break;
      default: break;
    }
  }
  fof_census_free(&c);
}

static void fof_mark_functions(Term term, u8 *is_fn, u32 n_labels) {
  if (term_tag(term) != TAG_CTR) {
    return;
  }
  u32 label = term_ext(term);
  u32 arity = term_ctr_n(term);
  if (label < n_labels) {
    is_fn[label] = arity != 0u ? 2u : 1u;
  }
  for (u32 i = 0; i < arity; i++) {
    fof_mark_functions(term_ctr_at(term, i), is_fn, n_labels);
  }
}

// Vampire's kbo_max_zero (Kernel/KBO.cpp:614-636 zeroWeightForMaximalFunc): the
// precedence-maximal function symbol gets weight 0 unless it is a constant.  Predicates
// keep their weights; the function symbols are the ones under an atom.
// Vampire takes the maximum over its whole signature, which still holds the
// symbols preprocessing removed (the input's), so a removed maximum takes the zero.
static void fof_kbo_max_zero(FolClause **clauses, int count, const FofInput *input,
                             const u32 *prec, u32 *weights, u32 n_labels) {
  u8 *is_fn = (u8 *)calloc(n_labels, 1u);
  if (is_fn == NULL) {
    return;
  }
  for (int i = 0; i < count + (input != NULL ? input->count : 0); i++) {
    const FolClause *clause = i < count ? clauses[i] : input->clauses[i - count];
    for (u32 j = 0; j < clause->n_lits; j++) {
      Term atom = clause->lits[j].atom;
      if (term_tag(atom) != TAG_CTR) {
        continue;
      }
      for (u32 a = 0; a < term_ctr_n(atom); a++) {
        fof_mark_functions(term_ctr_at(atom, a), is_fn, n_labels);
      }
    }
  }
  u32 max_l = n_labels;
  for (u32 i = 0; i < n_labels; i++) {
    if (is_fn[i] != 0u && (max_l == n_labels || prec[i] > prec[max_l])) {
      max_l = i;
    }
  }
  if (max_l < n_labels && is_fn[max_l] == 2u) {
    weights[max_l] = 0u;
  }
  free(is_fn);
}

// Floor on the pre-pass share of the remaining wall (fof_prepass_run).
static double g_fof_pp_min_frac = 0.0;
// The last pre-pass's setup time (entry to the first given clause) and step count.
static double g_fof_pp_enter     = 0.0;
static double g_fof_pp_work_enter = 0.0;
static double g_fof_pp_setup_sec = 0.0;
static double g_fof_pp_search_sec = 0.0;   // limit on the search after the setup, 0 = none
static u32    g_fof_pp_steps     = 0u;

enum {
  FOF_SOS_DISABLED = -1, FOF_SOS_PASSIVE_AXIOMS = 1,
  FOF_SOS_ACTIVE_AXIOMS = 2, FOF_SOS_ACTIVE_ALL = 3,
  FOF_SOS_ACTIVE_THEORY = 4, FOF_SOS_ACTIVE_THEORY_ALL = 5
};

enum {
  FOF_GTG_OFF, FOF_GTG_ALL, FOF_GTG_EXISTS_TOP, FOF_GTG_EXISTS_ALL, FOF_GTG_EXISTS_SYM,
  FOF_GTG_POSITION
};

// The input as Vampire's preprocessing leaves it: the numbers of a formula's
// clauses, the sides of every equation and the goal affinity of an axiom.
#define FOF_VORDER_INPUT 2

// One clausal saturation's configuration.  The pre-pass reads it from
// the THVM_FOL_* knobs (fof_pp_cfg_env); the superposition lane sets one
// per attempt (FOF_SUP_SCHEDULE).
typedef struct {
  const char *name;
  int    select;      // CnfSelection
  u32    lsd;         // lookahead startup selections
  u8     lma, lma_explicit;
  int    avatar;      // cnf_set_avatar: 0 off, 1 every clause, 2 scoped
  u8     cdcl_chrono; // chronological backtracking for the guard solver
  u8     sac;         // cnf_set_sac: 1 AVATAR split at activation (Vampire -sac on)
  int    lrs;         // limited-resource strategy
  u8     lftc;
  u8     lftc_explicit;
  float  lrs_horizon; // Vampire's sil/i: the LRS estimate runs to this multiple of the wall (0 = 1)
  u8     lrs_retroactive; // retire eligible passive clauses when the cap tightens
  u8     lrs_joint;   // forecast the union of age and weight coverage
  u8     lrs_weight_only;
  u8     lrs_admission; // drop out-of-reach normalized conclusions before storing them
  long   sp, spb;     // FOF_SP and FOF_SPB precedence modes
  long   s2a;         // sine_to_age coefficient, 0 off
  u8     s2a_formula; // formula SInE levels as input ages
  u8     s2pl;        // predicate levels: 1 prefers near triggers, 2 distant
  u8     s2a_source; // omit typed erasure artifacts from formula levels
  u8     s2a_naming;  // start naming definitions at the unreached SInE level
  u8     max_lits;    // generated-clause width, 0 uses the default
  u8     max_vars;    // reject oversize clauses when nonzero
  float  s2at;        // sine_to_age_tolerance (0 = Vampire's 1)
  u32    s2agt;       // sine_to_age_generality_threshold
  u32    slsq;        // sine_level_split_queue cutoff, 0 off
  CnfSqCfg sq_pos, sq_sine, sq_avatar, sq_theory, sq_ground_unit;
  u32    theory_d;
  u8     nicw;        // add AVATAR assumptions to clause selection weight
  int    sup;         // cnf_set_sup: the superposition calculus
  int    discount;    // cnf_set_discount: only active clauses simplify
  u32    awr_age;     // age:weight ratio, 0:0 = the engine's age_ratio
  u32    awr_wt;
  int    goal_tier;   // -1 = the engine default (THVM_FOL_GOAL_TIER)
  long   sine;        // SInE cone above this many clauses, -1 off
  double share;       // pre-pass: share of the remaining wall;
                      // lane attempt: weight of its slice of the lane
  int    lpo;         // LPO over the precedence instead of KBO
  int    predicate_cone;
  const AtpSineOptions *formula_sine;
  u32    formula_mepo;
  int    fsr;         // 0 off, 1 all attempts, 2 Discount attempts only
  u8     bsr;         // backward subsumption resolution (CNF_BSR_*)
  u8     urr;         // URR: 0 off, 1 ec_only, 2 full, 3 on
  u8     der;         // 1 destructive equality resolution (X != t | C => C{X->t})
  u8     erd_off;     // skip equality resolution with deletion when loading inputs
  u8     updr_off;    // keep both predicate definition halves and pure predicates
  u8     cond;        // 1 clause condensation (factor to subsuming subclause)
  u8     etr;         // equational tautology removal
  u8     bce;         // 1 blocked clause elimination before saturation
  u8     no_br;       // 1 disable binary resolution (use with URR, Vampire -br off)
  u8     rev_pol;     // 1 reverse polarity of non-equality literals in selection
  u8     kws;         // KBO weight scheme (FOF_KWS_*)
  u8     kmz;         // give weight 0 to a maximal nonconstant function
  u8     age_depth;   // 1 derivation-depth age queue ((age, pri, id) min-heap)
  u8     otter_fsr;   // forward subsumption resolution with passive side clauses
  u8     split_entry; // AVATAR splits the inputs on their entry turns, simplified (needs vorder)
  u8     otter_fd;    // 1 retained passive units, 2 also normalize backward replacements
  u8     fd_mode;     // forward demodulation: 0 all, 1 preordered, 2 off
  u8     bd_mode;     // backward demodulation: 0 all, 1 preordered, 2 off
  u8     fgj;         // 1 forward ground joinability redundancy check
  u8     context_subsumption;
  u8     emit_saturation;
  u32    nwc100;      // non-goal weight coefficient x100 (0 = engine default)
  u8     rnwc;        // require a goal function in a goal descendant
  u32    fdi;         // Vampire's function definition introduction threshold, 0 off (needs VGEN)
  u8     input_eq_resolution;
  int    sos;         // 0 engine default, or an explicit FOF_SOS mode
  u8     sos_units;   // add positive units sharing a goal constant to support
  u8     unfold_defs; // 1 unfold non-recursive function definitions before saturation
  u8     fde;         // 1 only the function definition unfolding (Vampire fde=all)
  u8     tgt;         // 1 Twee goal transformation: ground goal subterm definitions
  u8     lcm;         // Vampire's literal comparison mode under vq (cnf_set_lcm)
  u8     drc;         // demodulation redundancy check (CnfDrc): 1 encompass, 2 off, 3 Vampire's ordering
  u8     doe;         // 1 demodulate equational literals only
  u8     bs_off;      // 1 no backward subsumption (Vampire's default bs=off)
  u8     bs_unit;     // 1 only units subsume backward
  u8     fs_off;      // 1 no forward subsumption (Vampire fs=off, which needs fsr=0)
  u8     cts_off;     // 1 forward subsumption without Vampire's clause tree (Vampire cts=off)
  u8     cn;          // 1 Vampire's AVATAR tries single literals of its components (Vampire cn=on)
  u8     er;          // 1 filtered extensionality resolution under VGEN
  u8     prc;         // 1 record redundant instances under the Vampire generation order
  u8     sims_off;    // 1 superposition leaves the side literals (Vampire sims=off; under vgen)
  u8     sfv_off;     // 1 exclude variable superposition sources
  u8     flr;         // 1 forward literal rewriting (Vampire flr=on)
  u8     fsd;
  u8     bsd;
  u8     gs;
  u8     irw;
  u8     vavatar;     // 1 Vampire's AVATAR (cnf_set_vavatar) with the options below
  u8     vav_queue;   // a model change queues the clauses it brings back (needs vorder)
  u8     vav_thaw_fs; // forward subsumption on AVATAR restoration
  u8     vav_pick_fs; // forward subsumption on guarded Otter selection
  u8     vav_fsr;     // conditional forward subsumption resolution at generation
  u8     alpa;        // 0 none, 1 true, 2 false
  u8     aac_none;    // 1 Vampire aac=none: no complementary ground components
  u8     amm_off;     // 1 Vampire amm=off: no model minimizer
  u8     anc;         // Vampire anc: 0 known, 1 none, 2 all_dependent, 3 all
  u8     acc;         // 1 Vampire acc=on: congruence closure on the model's ground units
  u8     add;         // 1 Vampire add=on: delete deactivated component children
  u8     vq;          // 1 Vampire's passive container and literal ordering (cnf_set_vq mode 1)
  u8     ep;          // Vampire's equality proxy: 0 off, 1 R, 2 RS, 3 RST, 4 RSTC
  u32    shuffle;     // repeat seed, zero for the first pass
  u8     vorder;      // 1 Vampire's passive container and generation order (fof_lane_vampire_order),
                      // FOF_VORDER_INPUT its order of the input too
  u8     vgen, vgen_explicit;
  u8     hyp_assume;  // 1 hypothesis records are assumptions, no goal clauses (as THVM_FOL_HYP_GOAL=0)
  u8     cnf;         // the lane's clausifier: 0 the load's, else 1 + FOF_CNF_* at naming
                      // threshold nm (the problem is loaded again, tptp_portfolio.c)
  int    nm;
  VppCfg vpp;         // Vampire's preprocessing steps (vampire_pp.c)
  VppSineCache *sine_cache;
  u8     gtg;         // goal guessing mode (FOF_GTG_*)
  u8     gtgl;        // symbol limit in formulas
  u8     gtgl_explicit; // an explicit zero disables symbol-based guesses
  u8     thi;         // 0 off, 1 all, 2 strong, 3 neg_eq, 4 overlap
  u8     thitd;       // a clause that thi finds true in arithmetic leaves
  u8     sstl;        // age limit of what theory axioms alone give, 0 none
  u8     smt;         // model-level arithmetic in AVATAR
  u8     smt_pred;
  u8     smt_fun;
  u8     smt_fixed;
  u8     smt_product;
  u8     bound_res;
  u8     ac_cancel;
  u8     tha;         // lane theory axioms: 0 phase, 1 off, 2 order and successor
  u8     ev;          // 0 simple, 1 force, 2 cautious, 3 cautious with reduction
  u8     theory_flattening;
  u8     canc;
  u8     gve;
  u8     ev_offset;
  u8     ev_keep;
  u8     norm_ineq;
  u8     pum;         // -(s + t) as -s + -t, with vorder = FOF_VORDER_INPUT
  u8     uwa_unit;
  u8     uwa_sup;
  u8     sel_untag;
  u8     urr_sym;
  u8     urr_tags;
  u8     int_bijection;
  u8     tfa_simple;
  u8     tfa_descent;
  u8     tf0_projection;
  u8     tfa_iff;
  u8     sorts;             // of an isolated typed lane: 0 equality per sort, 1 tags, 2 guards
  u8     net;               // the learned clause priority orders the weight queue (cnf_set_pri_net)
  AtpSineOptions tfa_fsine; // isolated TFA lane, before sort erasure, zero tolerance disables
} FofPpCfg;

static int fof_sq_bool(const char *v, u8 *out) {
  if (strcmp(v, "on") == 0 || strcmp(v, "true") == 0 || strcmp(v, "1") == 0) {
    *out = 1u;
    return 1;
  }
  if (strcmp(v, "off") == 0 || strcmp(v, "false") == 0 || strcmp(v, "0") == 0) {
    *out = 0u;
    return 1;
  }
  return 0;
}

static int fof_sq_set(FofPpCfg *c, const char *key, const char *val) {
  if (strcmp(key, "nicw") == 0) {
    return fof_sq_bool(val, &c->nicw);
  }
  if (strcmp(key, "thsqd") == 0) {
    char *end;
    unsigned long d = strtoul(val, &end, 10);
    if (*val < '0' || *val > '9' || *end != '\0' || d == 0u || d > INT32_MAX) {
      return 0;
    }
    c->theory_d = (u32)d;
    return 1;
  }
  CnfSqCfg *q = strncmp(key, "plsq", 4) == 0 ? &c->sq_pos
                : strncmp(key, "slsq", 4) == 0 ? &c->sq_sine
                : strncmp(key, "avsq", 4) == 0 ? &c->sq_avatar
                : strncmp(key, "thsq", 4) == 0 ? &c->sq_theory
                : strncmp(key, "gusq", 4) == 0 ? &c->sq_ground_unit
                : NULL;
  if (q == NULL) {
    return 0;
  }
  const char *suffix = key + 4;
  if (*suffix == '\0') {
    return fof_sq_bool(val, &q->on);
  }
  if (strcmp(suffix, "l") == 0) {
    u8 layered;
    if (!fof_sq_bool(val, &layered)) {
      return 0;
    }
    q->layered = layered ? 1u : 2u;
    return 1;
  }
  if (strcmp(suffix, "c") != 0 && strcmp(suffix, "r") != 0) {
    return 0;
  }
  CnfSqCfg next = *q;
  const char *p = val;
  u8 n = 0u;
  for (;;) {
    char *end;
    if (n == CNF_SQ_MAX || *p == '\0') {
      return 0;
    }
    if (*suffix == 'c') {
      float x = strtof(p, &end);
      if (!isfinite(x)) {
        return 0;
      }
      next.cut[n] = x;
    } else {
      unsigned long x = strtoul(p, &end, 10);
      if (*p < '0' || *p > '9' || x == 0u || x > INT32_MAX) {
        return 0;
      }
      next.ratio[n] = (u32)x;
    }
    if (end == p || (*end != '\0' && *end != ',' && *end != '/')) {
      return 0;
    }
    n++;
    if (*end == '\0') {
      break;
    }
    p = end + 1;
  }
  if (*suffix == 'c') {
    next.ncut = n;
  } else {
    next.nratio = n;
  }
  *q = next;
  return 1;
}

static void fof_sq_env(FofPpCfg *c) {
  const char *env = getenv("THVM_FOL_SQ");
  if (env == NULL || *env == '\0') {
    return;
  }
  char buf[1024];
  if (strlen(env) >= sizeof buf) {
    tp_giveup("fol-sq options exceed the lane bound");
    return;
  }
  memcpy(buf, env, strlen(env) + 1u);
  for (char *kv = buf, *next = NULL; kv != NULL; kv = next) {
    next = strchr(kv, ':');
    if (next != NULL) {
      *next++ = '\0';
    }
    char *eq = strchr(kv, '=');
    if (eq == NULL) {
      tp_giveup("fol-sq expects key=value options");
      return;
    }
    *eq = '\0';
    if (!fof_sq_set(c, kv, eq + 1)) {
      tp_giveup("invalid fol-sq option");
      return;
    }
  }
}

static const FofPpCfg FOF_PREPASS = {
  .name = "pre-pass", .select = CNF_SELECT_NEGATIVE,
  .goal_tier = -1, .sine = 512, .share = 1.0,
};

typedef struct {
  u32 mepo_limit;
  const AtpSineOptions *sine;
  u8 int_bijection;
  u8 tfa_simple;
  u8 tfa_descent;
  u8 tf0_projection;
  u8 tfa_iff;
  u8 gtg;
  u8 gtgl;
} FofRelevance;

static const AtpSineOptions FOF_SINE_DEFAULT = {3.0f, 2u, 8u, 0u, 0u};

static long fof_env_long(const char *name, long dflt) {
  const char *e = getenv(name);
  return (e != NULL && e[0] != '\0') ? atol(e) : dflt;
}

static u8 fof_bsr_env(u8 fallback) {
  long mode = fof_env_long("THVM_FOL_BSR", fallback);
  return mode == CNF_BSR_UNIT_ONLY ? CNF_BSR_UNIT_ONLY : (u8)(mode != CNF_BSR_OFF);
}

// Vampire's preprocessing (vampire_pp.c): THVM_FOL_VPP=1 takes Vampire's
// defaults (updr on, fde=all, erd on); each option's knob overrides them.
static void fof_vpp_env(VppCfg *p) {
  if (fof_env_long("THVM_FOL_VPP", 0) != 0) {
    p->updr = 1u;
    p->fde = 1u;
    p->erd = 1u;
  }
  if (getenv("THVM_FOL_UPDR") != NULL) {
    p->updr = fof_env_long("THVM_FOL_UPDR", 0) != 0;
  }
  if (getenv("THVM_FOL_FDE") != NULL) {
    long fde = fof_env_long("THVM_FOL_FDE", 0);
    p->fde = (fde == 1 || fde == 2) ? (u8)fde : 0u;
  }
  if (getenv("THVM_FOL_INS") != NULL) {
    long ins = fof_env_long("THVM_FOL_INS", 0);
    p->ins = ins > 0 ? (u32)ins : 0u;
  }
  if (getenv("THVM_FOL_ERD") != NULL) {
    p->erd = fof_env_long("THVM_FOL_ERD", 0) != 0;
  }
  if (getenv("THVM_FOL_GSP") != NULL) {
    p->gsp = fof_env_long("THVM_FOL_GSP", 0) != 0;
  }
  if (getenv("THVM_FOL_VTGT") != NULL) {
    long tgt = fof_env_long("THVM_FOL_VTGT", 0);
    p->tgt = (tgt == 1 || tgt == 2) ? (u8)tgt : 0u;
  }
  if (getenv("THVM_FOL_SS") != NULL) {
    long ss = fof_env_long("THVM_FOL_SS", 0);
    p->ss = (ss == 1 || ss == 2) ? (u8)ss : 0u;
  }
  long sd = fof_env_long("THVM_FOL_SD", (long)p->sd);
  p->sd = sd > 0 ? (u32)sd : 0u;
  long sgt = fof_env_long("THVM_FOL_SGT", (long)p->sgt);
  p->sgt = sgt > 0 ? (u32)sgt : 0u;
  const char *st = getenv("THVM_FOL_ST");
  p->st = (st != NULL && st[0] != '\0') ? (float)atof(st) : (p->st != 0.0f ? p->st : 1.0f);
}

static long fof_order_option(const char *env, const char *flag, long maximum) {
  const char *value = getenv(env);
  if (value == NULL || *value == '\0') {
    return -1;
  }
  char *end;
  long parsed = strtol(value, &end, 10);
  if (value[0] < '0' || value[0] > '9' || *end != '\0' || parsed < 0 || parsed > maximum) {
    char why[96];
    snprintf(why, sizeof why, "%s must be an integer from 0 to %ld", flag, maximum);
    tp_giveup(why);
    return -1;
  }
  return parsed;
}

static void fof_selection_env(FofPpCfg *c) {
  c->select = (int)fof_env_long("THVM_FOL_SELECT", c->select);
  long delay = fof_order_option("THVM_FOL_LSD", "fol-lsd", INT_MAX);
  if (delay >= 0) {
    c->lsd = (u32)delay;
  }
  long lma = fof_order_option("THVM_FOL_LMA", "fol-lma", 1);
  if (lma >= 0) {
    c->lma = (u8)lma;
    c->lma_explicit = 1u;
  }
}

static void fof_gtg_env(FofPpCfg *c) {
  long mode  = fof_order_option("THVM_FOL_GTG", "fol-gtg", FOF_GTG_POSITION);
  long limit = fof_order_option("THVM_FOL_GTGL", "fol-gtgl", UINT8_MAX);
  if (mode >= 0) {
    c->gtg = (u8)mode;
  }
  if (limit >= 0) {
    c->gtgl = (u8)limit;
    c->gtgl_explicit = 1u;
  }
}

static FofOrder fof_order_env(void) {
  return (FofOrder){
    .lpo = (int)fof_order_option("THVM_FOL_LPO", "fol-lpo", 1),
    .precedence = (int)fof_order_option("THVM_FOL_SP", "fol-sp", FOF_SP_REVERSE_WEIGHTED_FREQUENCY),
    .boost = (int)fof_order_option("THVM_FOL_SPB", "fol-spb", FOF_SPB_INTRO),
  };
}

static void fof_apply_order(FofPpCfg *cfg, const FofOrder *order) {
  if (order == NULL) {
    return;
  }
  if (order->lpo >= 0) {
    cfg->lpo = order->lpo;
  }
  if (order->precedence >= 0) {
    cfg->sp = order->precedence;
  }
  if (order->boost >= 0) {
    cfg->spb = order->boost;
  }
}

#ifndef THVM_TPTP_EMBEDDED
static void fof_apply_cli_overrides(FofPpCfg *c) {
  fof_selection_env(c);
  if (getenv("THVM_FOL_AVATAR") != NULL) {
    c->avatar = (int)fof_env_long("THVM_FOL_AVATAR", c->avatar);
  }
  if (getenv("THVM_FOL_SAC") != NULL) {
    c->sac = fof_env_long("THVM_FOL_SAC", c->sac) != 0;
  }
  if (getenv("THVM_FOL_LRS") != NULL) {
    c->lrs = fof_env_long("THVM_FOL_LRS", c->lrs) != 0;
  }
  if (getenv("THVM_FOL_DISCOUNT") != NULL) {
    c->discount = fof_env_long("THVM_FOL_DISCOUNT", c->discount) != 0;
  }
  if (getenv("THVM_FOL_GOAL_TIER") != NULL) {
    c->goal_tier = (int)fof_env_long("THVM_FOL_GOAL_TIER", c->goal_tier);
  }
  if (getenv("THVM_FOL_UNFOLD_DEFS") != NULL) {
    c->unfold_defs = fof_env_long("THVM_FOL_UNFOLD_DEFS", c->unfold_defs) != 0;
  }
  if (getenv("THVM_FOL_TGT") != NULL) {
    long tv = fof_env_long("THVM_FOL_TGT", c->tgt);
    c->tgt = (tv == 2) ? 2u : (tv != 0 ? 1u : 0u);
  }
  if (getenv("THVM_FOL_EP") != NULL) {
    long ev = fof_env_long("THVM_FOL_EP", c->ep);
    c->ep = (ev >= 0 && ev <= 4) ? (u8)ev : 0u;
  }
  if (getenv("THVM_FOL_SLSQ") != NULL) {
    long sv = fof_env_long("THVM_FOL_SLSQ", (long)c->slsq);
    c->slsq = sv > 0 ? (u32)sv : 0u;
  }
  c->bsr = fof_bsr_env(c->bsr);
  if (getenv("THVM_FOL_URR") != NULL) {
    long urr = fof_env_long("THVM_FOL_URR", c->urr);
    c->urr = (urr >= 1 && urr <= 3) ? (u8)urr : 0u;
  }
  if (getenv("THVM_FOL_DER") != NULL) {
    c->der = fof_env_long("THVM_FOL_DER", c->der) != 0;
  }
  if (getenv("THVM_FOL_COND") != NULL) {
    c->cond = fof_env_long("THVM_FOL_COND", c->cond) != 0;
  }
  if (getenv("THVM_FOL_BCE") != NULL) {
    c->bce = fof_env_long("THVM_FOL_BCE", c->bce) != 0;
  }
  if (getenv("THVM_ATP_S2A") != NULL) {
    c->s2a = fof_env_long("THVM_ATP_S2A", c->s2a);
  }
  if (getenv("THVM_ATP_S2AT") != NULL) {
    c->s2at = (float)atof(getenv("THVM_ATP_S2AT"));
  }
  if (getenv("THVM_ATP_S2AGT") != NULL) {
    c->s2agt = (u32)fof_env_long("THVM_ATP_S2AGT", (long)c->s2agt);
  }
  if (getenv("THVM_FOL_BR") != NULL) {
    c->no_br = fof_env_long("THVM_FOL_BR", 1) == 0;
  }
  if (getenv("THVM_FOL_REV_POL") != NULL) {
    c->rev_pol = fof_env_long("THVM_FOL_REV_POL", c->rev_pol) != 0;
  }
  if (getenv("THVM_FOL_KWS") != NULL) {
    long kws = fof_env_long("THVM_FOL_KWS", c->kws);
    if (kws >= 0 && kws <= FOF_KWS_INV_ARITY_SQUARED) c->kws = (u8)kws;
  }
  if (getenv("THVM_FOL_AGE_DEPTH") != NULL) {
    c->age_depth = fof_env_long("THVM_FOL_AGE_DEPTH", c->age_depth) != 0;
  }
  if (getenv("THVM_FOL_FD") != NULL) {
    long fd = fof_env_long("THVM_FOL_FD", c->fd_mode);
    if (fd >= 0 && fd <= 2) c->fd_mode = (u8)fd;
  }
  if (getenv("THVM_FOL_BD") != NULL) {
    long bd = fof_env_long("THVM_FOL_BD", c->bd_mode);
    if (bd >= 0 && bd <= 2) c->bd_mode = (u8)bd;
  }
  const char *awr = getenv("THVM_FOL_AWR");
  unsigned a = 0, w = 0;
  if (awr != NULL && sscanf(awr, "%u:%u", &a, &w) == 2) {
    c->awr_age = a;
    c->awr_wt = w;
  }
  if (getenv("THVM_ATP_FOF_SINE") != NULL) {
    long v = fof_env_long("THVM_ATP_FOF_SINE", 1);
    c->sine = (v == 0) ? -1 : (v > 1) ? v : c->sine;
  }
  fof_vpp_env(&c->vpp);
  fof_gtg_env(c);
  fof_sq_env(c);
}
#endif

// THVM_FOL_TRACE_GIVEN prints symbols as the problem spells them: the
// reader's stand-ins for quoted and long names map back (tp_ren_note).
static int fof_trace_sym_name(u32 lab, char *nm, size_t cap) {
  if (!prov_sym_name(lab, nm, cap)) {
    return 0;
  }
  if (g_tp_ren_cap != 0u) {
    int sl = tp_ren_slot(nm, strlen(nm));
    if (sl >= 0 && g_tp_ren[sl].from != NULL) {
      snprintf(nm, cap, "%s", g_tp_ren[sl].to);
    }
  }
  return 1;
}

// THVM_FOL_TRACE_GIVEN also prints the precedence the clausal ordering
// uses, smallest first, predicates and functions apart, as `name/arity`
// with the KBO weight after a colon: Vampire's --show_ordering lists.
static void fof_trace_precedence(const CnfState *s, FolClause **clauses, int count, const u32 *prec,
                                 const u32 *weights, u32 n_labels) {
  const char *e = getenv("THVM_FOL_TRACE_GIVEN");
  if (e == NULL || e[0] == '\0' || e[0] == '0') {
    return;
  }
  FofCensus c;
  if (!fof_census(&c, clauses, NULL, count, NULL, n_labels)) {
    return;
  }
  FofSymbolStats *stats = c.stats;
  u64 *keys = (u64 *)malloc((size_t)n_labels * sizeof(*keys));
  if (keys != NULL) {
    for (u32 kind = 0; kind < 2u; kind++) {
      u32 k = 0u;
      for (u32 i = fof_census_next(&c, 0u); i < n_labels; i = fof_census_next(&c, i + 1u)) {
        if (!!(stats[i].groups & FOF_SYMBOL_PRED) == (kind == 0u) && !fol_label_is_eq(i)) {
          keys[k++] = ((u64)prec[i] << 32) | i;
        }
      }
      qsort(keys, k, sizeof(*keys), fof_u64_cmp);
      fputs(kind == 0u ? "[TG] predicates:" : "[TG] functions:", stderr);
      for (u32 r = 0; r < k; r++) {
        u32 lab = (u32)(keys[r] & 0xFFFFFFFFu);
        char nm[256];
        if (!fof_trace_sym_name(lab, nm, sizeof nm)) {
          snprintf(nm, sizeof nm, "s%u", lab);
        }
        fprintf(stderr, " %s/%u:%u", nm, stats[lab].arity, weights[lab]);
      }
      fputc('\n', stderr);
      if (kind == 0u && s->s2pl_mode) {
        fprintf(stderr, "[TG] predicate SInE bound=%u mode=%u", s->s2pl_bound, s->s2pl_mode);
        for (u32 r = 0; r < k; r++) {
          u32 lab = (u32)keys[r];
          char nm[256];
          if (!fof_trace_sym_name(lab, nm, sizeof nm)) {
            snprintf(nm, sizeof nm, "s%u", lab);
          }
          fprintf(stderr, " %s:%u", nm, cnf_s2pl_level(s, lab));
        }
        fputc('\n', stderr);
      }
    }
  }
  fof_census_free(&c);
  free(keys);
}

static void fof_pp_cfg_env(FofPpCfg *c) {
  *c = FOF_PREPASS;
  fof_selection_env(c);
  c->avatar = (int)fof_env_long("THVM_FOL_AVATAR", 0);
  c->sac = fof_env_long("THVM_FOL_SAC", 0) != 0;
  c->lrs = fof_env_long("THVM_FOL_LRS", 0) != 0;
  c->s2a = fof_env_long("THVM_ATP_S2A", 0);
  c->s2at = (getenv("THVM_ATP_S2AT") != NULL) ? (float)atof(getenv("THVM_ATP_S2AT")) : 0.0f;
  c->s2agt = (u32)fof_env_long("THVM_ATP_S2AGT", 0);
  long slsq = fof_env_long("THVM_FOL_SLSQ", 0);
  c->slsq = slsq > 0 ? (u32)slsq : 0u;
  c->sup = fof_env_long("THVM_FOL_SUP", 0) != 0;
  c->discount = fof_env_long("THVM_FOL_DISCOUNT", 0) != 0;
  c->unfold_defs = fof_env_long("THVM_FOL_UNFOLD_DEFS", 0) != 0;
  c->tgt = fof_env_long("THVM_FOL_TGT", 0) != 0;
  long ep = fof_env_long("THVM_FOL_EP", 0);
  c->ep = (ep >= 0 && ep <= 4) ? (u8)ep : 0u;
  c->bsr = fof_bsr_env(CNF_BSR_OFF);
  long urr = fof_env_long("THVM_FOL_URR", 0);
  c->urr = (urr >= 1 && urr <= 3) ? (u8)urr : 0u;
  c->der = fof_env_long("THVM_FOL_DER", 0) != 0;
  c->no_br = fof_env_long("THVM_FOL_BR", 1) == 0;
  c->rev_pol = fof_env_long("THVM_FOL_REV_POL", 0) != 0;
  long kws = fof_env_long("THVM_FOL_KWS", 0);
  c->kws = (kws >= 0 && kws <= FOF_KWS_INV_ARITY_SQUARED) ? (u8)kws : 0u;
  c->age_depth = fof_env_long("THVM_FOL_AGE_DEPTH", 0) != 0;
  long fd = fof_env_long("THVM_FOL_FD", 0);
  c->fd_mode = (fd >= 0 && fd <= 2) ? (u8)fd : 0u;
  long bd = fof_env_long("THVM_FOL_BD", 0);
  c->bd_mode = (bd >= 0 && bd <= 2) ? (u8)bd : 0u;
  FofOrder order = fof_order_env();
  fof_apply_order(c, &order);
  const char *awr = getenv("THVM_FOL_AWR");
  unsigned a = 0, w = 0;
  if (awr != NULL && sscanf(awr, "%u:%u", &a, &w) == 2) {
    c->awr_age = a;
    c->awr_wt = w;
  }
  // SInE cone over the clausified set (THVM_ATP_FOF_SINE): default ON
  // above 512 clauses, =0 off, N>1 sets the threshold.
  long v = fof_env_long("THVM_ATP_FOF_SINE", 1);
  c->sine = (v == 0) ? -1 : (v > 1) ? v : c->sine;
  fof_vpp_env(&c->vpp);
  fof_gtg_env(c);
  fof_sq_env(c);
  // THVM_ATP_FOF_SAT_WALL: the pre-pass share of the REMAINING wall,
  // percent (default 60 -- the historical guard).  95+ hands the whole
  // slice wall to the clausal saturation: the pure-saturation lanes,
  // where the equational hand-off after the guard would only re-cover
  // the unit-resulting fragment anyway.
  long p = fof_env_long("THVM_ATP_FOF_SAT_WALL", 60);
  c->share = (p > 0 && p <= 100) ? (double)p / 100.0 : 0.6;
}

// --- saturation: the Satisfiable / CounterSatisfiable answer ------------
// A pre-pass run that drains its passive set answers for the problem
// when the calculus ran complete and lost nothing
// (cnf_saturation_complete), the state held every clause of the
// clausified problem read as the calculus reads it (`whole`: no SInE
// cone, no clause left out, no $true/$false atom), and the clause set
// means what the problem means (g_fof_claim_why, set by tp_fof_load:
// fof_claim_refusal).  The saturated set then has a model, and since
// the clausification is equisatisfiable (a model of the clauses is one
// of the formulas: NNF, Skolemization, Tseitin definitions and named
// chunks), so do the axioms with the negated conjecture.
// docs/ATP/saturation.md has the argument.
static const char *g_fof_claim_why = "the front end has not run";

// A saturated branch has a clause set to display even when it has no
// finite model. Keep the whole block or none of it. Split branches would
// also need the Boolean interpretation, so leave those to model search, and
// sorted clauses their types.
static void fof_emit_saturation(const CnfState *s) {
  if (s->n_guards != 0u || s->n_split != 0u || g_ep_lab != 0u || fol_sorted()) {
    return;
  }
  char *buf = NULL;
  size_t len = 0u;
  FILE *out = open_memstream(&buf, &len);
  if (out == NULL) {
    return;
  }
  int ok = fprintf(out, "%% SZS output start Saturation for %s\n", g_cli_probpath) >= 0;
  size_t bytes = 0u;
  for (u32 j = 0u; ok && j < s->n_active; j++) {
    u32 id = s->active[j];
    const FolClause *c = s->clauses[id];
    if (c == NULL || s->cstale[id]) {
      continue;
    }
    if (s->cassume[id] != 0u || c->n_lits == 0u || cli_fe_late()) {
      ok = 0;
      break;
    }
    char *text = prov_clause_text(c);
    if (text == NULL) {
      ok = 0;
      break;
    }
    int n = fprintf(out, "cnf(sat_%u, plain, (%s)).\n", id, text);
    free(text);
    ok = n > 0 && (bytes += (size_t)n) <= 16u * 1024u * 1024u;
  }
  if (ok) {
    ok = fprintf(out, "%% SZS output end Saturation for %s\n", g_cli_probpath) >= 0;
  }
  if (fclose(out) != 0) {
    ok = 0;
  }
  prepass_save_proof(buf, ok && bytes != 0u, 0);
}

static int fof_sat_claim(const CnfState *s, u8 whole, u32 steps,
                          double secs) {
  const char *why = g_fof_claim_why;
  if (why == NULL && g_fof_split_child) {
    why = "fof-split branch";
  }
  if (why == NULL && !whole) {
    why = "the pre-pass held part of the clause set";
  }
  if (why == NULL) {
    why = cnf_saturation_gap(s);
  }
  if (why != NULL) {
    if (!g_embedded_active || cnf_vav_tracing()) {
      fprintf(stderr, "FindProof: saturation not claimed: %s\n", why);
    }
    return 0;
  }
  if (g_embedded_active) {
    return 1;
  }
  if (g_cli_szs_wanted) {
    printf("%% SZS status %s for %s\n",
           g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable",
           g_cli_probpath);
  }
  fflush(stdout);
  fprintf(stderr, "FindProof: FOF clausal pre-pass: saturated in %u "
          "step(s), %.1fs, %u clause(s) stored\n", steps, secs, s->n);
  exit(0);
}

// --- clausal Twee goal transformation (--fol-tgt=1) -----------------------
// Collect distinct ground compound subterms occurring in goal clauses (as
// arguments of equality or predicate atoms, never predicate atoms themselves)
// in bottom-up order. Each subterm t gets a fresh constant sk_k and
// unit definition t = sk_k. Its precedence is minimal by default.

enum { FOF_TGT_MAX = 256 };

static int fof_tgt_term_eq(Term a, Term b, u32 depth) {
  if (a == b) {
    return 1;
  }
  if (depth > 64u || term_tag(a) != term_tag(b)) {
    return 0;
  }
  if (term_tag(a) != TAG_CTR) {
    return 0;
  }
  u32 n = term_ctr_n(a);
  if (term_ext(a) != term_ext(b) || n != term_ctr_n(b)) {
    return 0;
  }
  for (u32 i = 0; i < n; i++) {
    if (!fof_tgt_term_eq(term_ctr_at(a, i), term_ctr_at(b, i), depth + 1u)) {
      return 0;
    }
  }
  return 1;
}

static void tff_native_sorts(FolClause **cls, int ncl);

static u32 fof_tgt_eq_lab_for(u32 lab) {
  if (!fol_sorted()) {
    return FOL_LAB_EQ;
  }
  u32 sort = fol_head_sort(lab);
  return (sort == FOL_SORT_UNKNOWN) ? PC_NOT_FOUND : sort;
}

// Returns 1 if t is ground (contains no TAG_FVR) within depth cap.
static int fof_tgt_collect_term(Term t, Term *out, u32 *out_eq, u32 *nout, u32 depth) {
  if (depth > 64u) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    return 0;
  }
  if (term_tag(t) != TAG_CTR) {
    return 1;
  }
  u32 lab = term_ext(t);
  if (fol_label_is_eq(lab) || lab == PC_LAB_TRUE || lab == PC_LAB_FALSE) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  int ground = 1;
  for (u32 i = 0; i < n; i++) {
    if (!fof_tgt_collect_term(term_ctr_at(t, i), out, out_eq, nout, depth + 1u)) {
      ground = 0;
    }
  }
  if (!ground || n == 0u || *nout >= FOF_TGT_MAX) {
    return ground;
  }
  u32 eq_lab = fof_tgt_eq_lab_for(lab);
  if (eq_lab == PC_NOT_FOUND) {
    return ground;
  }
  for (u32 i = 0; i < *nout; i++) {
    if (fof_tgt_term_eq(t, out[i], 0u)) {
      return 1;
    }
  }
  out[*nout] = t;
  out_eq[*nout] = eq_lab;
  (*nout)++;
  return 1;
}

static Term fof_tgt_fold_sub(Term t, const Term *tgt_terms, const u32 *tgt_lab,
                             u32 k, u32 depth) {
  if (depth > 64u || term_tag(t) != TAG_CTR) {
    return t;
  }
  for (u32 j = 0u; j < k; j++) {
    if (fof_tgt_term_eq(t, tgt_terms[j], 0u)) {
      return term_new_ctr(tgt_lab[j], NULL, 0u);
    }
  }
  u32 n = term_ctr_n(t);
  if (n == 0u || n > 64u) {
    return t;
  }
  Term kids[64];
  int changed = 0;
  for (u32 i = 0u; i < n; i++) {
    Term a = term_ctr_at(t, i);
    Term b = fof_tgt_fold_sub(a, tgt_terms, tgt_lab, k, depth + 1u);
    if (b != a) {
      changed = 1;
    }
    kids[i] = b;
  }
  return changed ? term_new_ctr(term_ext(t), kids, n) : t;
}

static u32 fof_tgt_collect(FolClause **cls, const u8 *ccnj, const u8 *sine_keep,
                           int ncl, Term *out, u32 *out_eq) {
  int has_pos_eq = 0;
  for (int i = 0; i < ncl && !has_pos_eq; i++) {
    if (sine_keep != NULL && !sine_keep[i]) {
      continue;
    }
    for (u32 j = 0; j < cls[i]->n_lits; j++) {
      Term a = cls[i]->lits[j].atom;
      if (!cls[i]->lits[j].sign && fol_atom_is_eq(a)) {
        has_pos_eq = 1;
        break;
      }
    }
  }
  if (!has_pos_eq) {
    return 0u;
  }
  u32 nout = 0u;
  for (int i = 0; i < ncl && nout < FOF_TGT_MAX; i++) {
    if (!ccnj[i] || (sine_keep != NULL && !sine_keep[i])) {
      continue;
    }
    for (u32 j = 0; j < cls[i]->n_lits && nout < FOF_TGT_MAX; j++) {
      Term a = cls[i]->lits[j].atom;
      if (term_tag(a) != TAG_CTR) {
        continue;
      }
      u32 n = term_ctr_n(a);
      for (u32 k = 0; k < n && nout < FOF_TGT_MAX; k++) {
        fof_tgt_collect_term(term_ctr_at(a, k), out, out_eq, &nout, 0u);
      }
    }
  }
  return nout;
}

// --- clausal-saturation pre-pass ------------------------------------------
// Non-Horn refutations regularly need case analysis (paramodulation
// from equality literals inside multi-literal clauses; PUZ001+1's
// suspect elimination is the canonical shape), and NO equational
// encoding hands that to a completion engine -- the or-lane's unit
// propagation covers only the unit-resulting fragment.  The binary
// already carries the ProoVer checker's first-order saturation
// (resolution + factoring + paramodulation, src/fol cnf_run), so
// when the or-lane fired the ORIGINAL clause set first gets a
// bounded slice of it.  A derived empty clause is a genuine
// refutation of axioms + negated conjecture -- every inference of
// the calculus preserves models, so reporting Theorem is sound.  A
// saturation answers Satisfiable / CounterSatisfiable when
// fof_sat_claim's conditions hold; any other outcome (cap, wall)
// falls through to the equational lane and the usual GaveUp
// discipline.
// THVM_ATP_FOF_SAT = step budget (default wall-governed, 0 disables).
// `ccnj` marks conjecture-descended records: those clauses (and their
// inference descendants, tracked inside the engine) get the pick-best
// goal bonus.
static u8 *fof_unused_prop_def_mask(int ncl, const u8 *sine_keep);

// --- the equality proxy (Vampire ep) ------------------------------------
// Shell/EqualityProxy.cpp: every equality literal s = t of the input
// becomes sQ(s,t) for a fresh predicate sQ of its sort, defined by
// sQ(X,Y) <=> X = Y, with its reflexivity (R), symmetry (S, under RS and later) and
// transitivity (T, under RST and RSTC) axioms, and under RSTC the
// congruence axioms of the clauses' symbols.  A refutation of the result
// refutes the input; a saturation is not reported.

// The equalities of the lane's clauses, each to get a proxy, in the order
// they occur in: 0 when there is none, or too many.  The congruence axioms
// know no argument sorts, so they need the plain equality alone.
static u8 fof_ep_wanted(FolClause **cls, int ncl, const u8 *sine_keep, u8 ep) {
  g_ep_n = 0u;
  for (int i = 0; i < ncl; i++) {
    if (sine_keep != NULL && !sine_keep[i]) {
      continue;
    }
    for (u32 j = 0; j < cls[i]->n_lits; j++) {
      Term a = cls[i]->lits[j].atom;
      if (!fol_atom_is_eq(a)) {
        continue;
      }
      u32 k = 0u;
      while (k < g_ep_n && g_ep_eq[k] != term_ext(a)) {
        k++;
      }
      if (k < g_ep_n) {
        continue;
      }
      if (k == FOF_EP_MAX || (ep == 4u && term_ext(a) != FOL_LAB_EQ)) {
        g_ep_n = 0u;
        return 0u;
      }
      g_ep_eq[g_ep_n++] = term_ext(a);
    }
  }
  return g_ep_n != 0u;
}

static void fof_ep_mark(i32 cid, u8 kind) {
  if (cid < 0) {
    return;
  }
  if ((u32)cid >= g_ep_cap) {
    u32 nc = 2u * (u32)cid + 64u;
    u8 *nk = (u8 *)realloc(g_ep_kind, nc);
    if (nk == NULL) {
      g_ep_lost = 1u;
      return;
    }
    memset(nk + g_ep_cap, 0, nc - g_ep_cap);
    g_ep_kind = nk;
    g_ep_cap = nc;
  }
  g_ep_kind[cid] = kind;
}

// Replace the equality literals of c by proxy literals; whether any was.
static u8 fof_ep_replace(FolClause *c) {
  u8 hit = 0u;
  for (u32 j = 0; j < c->n_lits; j++) {
    Term a = c->lits[j].atom;
    for (u32 k = 0u; k < g_ep_n && fol_atom_is_eq(a); k++) {
      if (term_ext(a) == g_ep_eq[k]) {
        Term kids[2] = { term_ctr_at(a, 0), term_ctr_at(a, 1) };
        c->lits[j].atom = term_new_ctr(g_ep_lab + k, kids, 2u);
        hit = 1u;
        break;
      }
    }
  }
  return hit;
}

// Axiom 0 (R) sQ(X,X), 1 (S) ~sQ(X,Y) | sQ(Y,X), 2 (T)
// ~sQ(X,Y) | ~sQ(Y,Z) | sQ(X,Z).
static FolClause *fof_ep_axiom(u32 proxy, u32 which) {
  Term v[3] = { term_new_fvr(0u), term_new_fvr(1u), term_new_fvr(2u) };
  static const u8 shape[3][3][3] = {
    { { 0, 0, 0 } },
    { { 1, 0, 1 }, { 0, 1, 0 } },
    { { 1, 0, 1 }, { 1, 1, 2 }, { 0, 0, 2 } },
  };
  FolClause *c = fol_clause_new(which + 1u);
  if (c == NULL) {
    return NULL;
  }
  for (u32 j = 0; j <= which; j++) {
    Term kids[2] = { v[shape[which][j][1]], v[shape[which][j][2]] };
    c->lits[j].atom = term_new_ctr(g_ep_lab + proxy, kids, 2u);
    c->lits[j].sign = shape[which][j][0];
  }
  return c;
}

// Congruence (RSTC, Shell/EqualityProxyMono.cpp:191-243): for each symbol
// of arity n > 0 the clauses use, a function f gets
//   ~sQ(X0,X1) | ... | ~sQ(X2n-2,X2n-1) | sQ(f(X0,X2,..),f(X1,X3,..))
// and a predicate p gets ~sQ(X0,X1) | ... | ~p(X0,X2,..) | p(X1,X3,..).
// General splitting's predicates have none (GeneralSplitting.cpp:229).
typedef struct {
  u64 key;     // Vampire's symbol number, else past them by label
  u32 lab;
  u32 n;
  u8  pred;
} FofEpSym;

typedef struct {
  FofEpSym *v;
  u32       n, cap;
  u8        lost;
} FofEpSyms;

static void fof_ep_sym_add(FofEpSyms *a, const Vpp *v, u32 lab, u32 n, u8 pred) {
  if (n == 0u || lab < PC_LAB_BASE || fol_label_is_eq(lab) || fol_arith_symbol(lab)) {
    return;
  }
  if (a->n == a->cap) {
    u32 nc = a->cap ? 2u * a->cap : 64u;
    FofEpSym *nv = (FofEpSym *)realloc(a->v, nc * sizeof *nv);
    if (nv == NULL) {
      a->lost = 1u;
      return;
    }
    a->v = nv;
    a->cap = nc;
  }
  u32 num = (v != NULL && lab < v->nlab) ? v->vnum[lab] : 0u;
  a->v[a->n++] = (FofEpSym){ num != 0u ? num - 1u : (1ull << 32) + lab, lab, n, pred };
}

static void fof_ep_term_syms(FofEpSyms *a, const Vpp *v, Term t) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  fof_ep_sym_add(a, v, term_ext(t), term_ctr_n(t), 0u);
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    fof_ep_term_syms(a, v, term_ctr_at(t, i));
  }
}

// Predicates first, each kind by Vampire's number, highest first: Vampire
// pushes each axiom to the front of the unit list in ascending order.
static int fof_ep_sym_cmp(const void *x, const void *y) {
  const FofEpSym *a = (const FofEpSym *)x, *b = (const FofEpSym *)y;
  if (a->pred != b->pred) {
    return a->pred ? -1 : 1;
  }
  if (a->key != b->key) {
    return a->key > b->key ? -1 : 1;
  }
  return a->n != b->n ? (a->n > b->n ? -1 : 1) : 0;
}

static FolClause *fof_ep_congruence(const FofEpSym *e) {
  FolClause *c = fol_clause_new(e->n + (e->pred ? 2u : 1u));
  if (c == NULL) {
    return NULL;
  }
  Term *x = (Term *)malloc(2u * e->n * sizeof(Term));
  if (x == NULL) {
    fol_clause_free(c);
    return NULL;
  }
  for (u32 i = 0; i < e->n; i++) {
    Term kids[2] = { term_new_fvr(2u * i), term_new_fvr(2u * i + 1u) };
    c->lits[i].atom = term_new_ctr(g_ep_lab, kids, 2u);
    c->lits[i].sign = 1u;
    x[i] = kids[0];
    x[e->n + i] = kids[1];
  }
  Term t1 = term_new_ctr(e->lab, x, e->n);
  Term t2 = term_new_ctr(e->lab, x + e->n, e->n);
  free(x);
  if (e->pred) {
    c->lits[e->n] = (FolLit){ .atom = t1, .sign = 1u };
    c->lits[e->n + 1u] = (FolLit){ .atom = t2, .sign = 0u };
  } else {
    Term kids[2] = { t1, t2 };
    c->lits[e->n] = (FolLit){ .atom = term_new_ctr(g_ep_lab, kids, 2u), .sign = 0u };
  }
  return c;
}

// The congruence axioms of the symbols of the kept clauses, in Vampire's
// order; 0 when one could not be built.
static int fof_ep_congruences(FolClause **cls, int ncl, const u8 *sine_keep,
                              const Vpp *v, FolClause ***out, u32 *nout) {
  FofEpSyms a = {0};
  for (int i = 0; i < ncl; i++) {
    if (sine_keep != NULL && !sine_keep[i]) {
      continue;
    }
    for (u32 j = 0; j < cls[i]->n_lits; j++) {
      Term at = cls[i]->lits[j].atom;
      if (term_tag(at) != TAG_CTR) {
        continue;
      }
      fof_ep_sym_add(&a, v, term_ext(at), term_ctr_n(at), 1u);
      for (u32 k = 0; k < term_ctr_n(at); k++) {
        fof_ep_term_syms(&a, v, term_ctr_at(at, k));
      }
    }
  }
  for (u32 k = 0; v != NULL && k < v->nintro; k++) {
    if (v->intro[k].kind != VPP_INTRO_GSP) {
      continue;
    }
    for (u32 i = 0; i < a.n; i++) {
      if (a.v[i].lab == v->intro[k].sym) {
        a.v[i].n = 0u;
      }
    }
  }
  qsort(a.v, a.n, sizeof *a.v, fof_ep_sym_cmp);
  FolClause **r = (FolClause **)malloc((a.n + 1u) * sizeof *r);
  u32 m = 0u;
  int ok = !a.lost && r != NULL;
  for (u32 i = 0; ok && i < a.n; i++) {
    const FofEpSym *e = &a.v[i], *p = &a.v[i > 0u ? i - 1u : 0u];
    if (e->n == 0u || (i > 0u && e->pred == p->pred && e->lab == p->lab && e->n == p->n)) {
      continue;
    }
    r[m] = fof_ep_congruence(e);
    ok = r[m++] != NULL;
  }
  free(a.v);
  if (!ok) {
    for (u32 i = 0; r != NULL && i < m; i++) {
      fol_clause_free(r[i]);
    }
    free(r);
    return 0;
  }
  *out = r;
  *nout = m;
  return 1;
}

// Drop the lane's proxies: their marks, and the Tseitin labels they took.
static void fof_ep_end(u32 ts_mark) {
  if (g_ep_lab != 0u && g_fol_tseitin_next == ts_mark + g_ep_n) {
    g_fol_tseitin_next = ts_mark;
  }
  free(g_ep_kind);
  g_ep_kind = NULL;
  g_ep_cap = 0u;
  g_ep_lab = 0u;
}

// --- pure predicates (Vampire updr, clause level) --------------------------
// A predicate that occurs with one polarity only among the live clauses is
// pure: its clauses go, and that can leave more predicates pure.  The
// clauses left mention no removed predicate, and each removed clause has a
// literal of a predicate pure when it went, so a model of the rest that
// gives every removed predicate the constant value of its polarity models
// all clauses: the rest is satisfiable exactly when they are, and a
// saturation of it still answers.  Equality, the truth constants and the
// arithmetic predicates stay.
typedef struct {
  u8  *drop;    // per clause: removed by the cascade
  u8  *val;     // per label: 1 (true) or 2 (false) for a removed predicate
  u32  nlab;
  u32  ndrop;
} FofUpdr;

static void fof_updr_free(FofUpdr *u) {
  free(u->drop);
  free(u->val);
  *u = (FofUpdr){0};
}

static u8 fof_updr_protected(u32 lab) {
  return lab < PC_LAB_BASE || fol_label_is_eq(lab) || fol_arith_symbol(lab);
}

// The cascade over the clauses without skip[c]; the number removed.
static u32 fof_updr(FolClause **cls, int ncl, const u8 *skip, FofUpdr *u) {
  *u = (FofUpdr){0};
  u32 nlab = 0u;
  u64 nocc = 0u;
  for (int c = 0; c < ncl; c++) {
    if (skip != NULL && skip[c]) {
      continue;
    }
    for (u32 j = 0; j < cls[c]->n_lits; j++) {
      Term a = cls[c]->lits[j].atom;
      if (term_tag(a) == TAG_CTR && !fof_updr_protected(term_ext(a))) {
        nlab = term_ext(a) >= nlab ? term_ext(a) + 1u : nlab;
        nocc++;
      }
    }
  }
  if (nocc == 0u || nlab > (1u << 22) || nocc >= 0xFFFFFFFFull) {
    return 0u;
  }
  u32 *cnt = (u32 *)calloc(2u * (size_t)nlab, sizeof(u32));
  u32 *start = (u32 *)calloc((size_t)nlab + 1u, sizeof(u32));
  u32 *fill = (u32 *)malloc(((size_t)nlab + 1u) * sizeof(u32));
  u32 *occ = (u32 *)malloc((size_t)nocc * sizeof(u32));
  u32 *queue = (u32 *)malloc((size_t)nlab * sizeof(u32));
  u8 *drop = (u8 *)calloc((size_t)ncl + 1u, 1u);
  u8 *val = (u8 *)calloc((size_t)nlab, 1u);
  u32 ndrop = 0u;
  if (cnt == NULL || start == NULL || fill == NULL || occ == NULL || queue == NULL ||
      drop == NULL || val == NULL) {
    goto done;
  }
  for (int c = 0; c < ncl; c++) {
    if (skip != NULL && skip[c]) {
      continue;
    }
    for (u32 j = 0; j < cls[c]->n_lits; j++) {
      Term a = cls[c]->lits[j].atom;
      if (term_tag(a) == TAG_CTR && !fof_updr_protected(term_ext(a))) {
        cnt[2u * term_ext(a) + (cls[c]->lits[j].sign ? 1u : 0u)]++;
        start[term_ext(a) + 1u]++;
      }
    }
  }
  for (u32 l = 0; l < nlab; l++) {
    start[l + 1u] += start[l];
  }
  memcpy(fill, start, ((size_t)nlab + 1u) * sizeof(u32));
  for (int c = 0; c < ncl; c++) {
    if (skip != NULL && skip[c]) {
      continue;
    }
    for (u32 j = 0; j < cls[c]->n_lits; j++) {
      Term a = cls[c]->lits[j].atom;
      if (term_tag(a) == TAG_CTR && !fof_updr_protected(term_ext(a))) {
        occ[fill[term_ext(a)]++] = (u32)c;
      }
    }
  }
  u32 nq = 0u;
  for (u32 l = 0; l < nlab; l++) {
    if ((cnt[2u * l] == 0u) != (cnt[2u * l + 1u] == 0u)) {
      val[l] = cnt[2u * l] != 0u ? 1u : 2u;
      queue[nq++] = l;
    }
  }
  while (nq > 0u) {
    u32 l = queue[--nq];
    for (u32 k = start[l]; k < start[l + 1u]; k++) {
      u32 c = occ[k];
      if (drop[c]) {
        continue;
      }
      drop[c] = 1u;
      ndrop++;
      for (u32 j = 0; j < cls[c]->n_lits; j++) {
        Term a = cls[c]->lits[j].atom;
        if (term_tag(a) != TAG_CTR || fof_updr_protected(term_ext(a))) {
          continue;
        }
        u32 m = term_ext(a);
        cnt[2u * m + (cls[c]->lits[j].sign ? 1u : 0u)]--;
        if (val[m] == 0u && (cnt[2u * m] == 0u) != (cnt[2u * m + 1u] == 0u)) {
          val[m] = cnt[2u * m] != 0u ? 1u : 2u;
          queue[nq++] = m;
        }
      }
    }
  }
done:
  free(cnt);
  free(start);
  free(fill);
  free(occ);
  free(queue);
  if (ndrop == 0u) {
    free(drop);
    free(val);
    return 0u;
  }
  *u = (FofUpdr){drop, val, nlab, ndrop};
  return ndrop;
}

// The removed predicates of the whole clause set (tp_fof_load), for the
// finite model builder: it reads each as the constant of its polarity
// (fof_updr_constants).
static FofUpdr g_fof_updr = {0};

// The lane mask of the clause set tp_fof_load returned: per clause, left
// out of the given-clause lanes (the other half of a definition, or a
// definition that goes).  A lane reads it only for that very array.
typedef struct {
  u8         *drop;
  FolClause **cls;
  int         ncl;
} FofPd;
static FofPd g_fof_pd = {0};

static const u8 *fof_pd_mask(FolClause *const *cls, int ncl) {
  return (g_fof_pd.drop != NULL && g_fof_pd.cls == cls && g_fof_pd.ncl == ncl) ? g_fof_pd.drop
                                                                                : NULL;
}

// Mark in mask (per symbol index, fmb_scan_pure's encoding: 1 true, 2
// false) the predicates of skind 1 the cascade removed.
static void fof_updr_constants(u8 *mask, int n, const u8 *skind) {
  for (int i = 0; i < n && g_fof_updr.val != NULL; i++) {
    u32 lab = pc_lab_of(i);
    if (skind[i] == 1u && lab < g_fof_updr.nlab && g_fof_updr.val[lab] != 0u) {
      mask[i] = g_fof_updr.val[lab];
    }
  }
}

// What Vampire's preprocessing (vampire_pp.c) made of the input clauses:
// per clause the input clause it is (-1 when it was rewritten or
// introduced) and Vampire's clause number, and how many SInE left out.
typedef struct {
  const i32  *src;
  const u32  *num;
  u32         dropped;
  Vpp        *v;      // the units, whose derivations a proof prints
  FolClause **cls;    // the input clauses their sources index
  int         ncl;
  const u8   *cnj;    // which input clauses are goals
} FofVppMap;

// The SInE level of preprocessed unit i: the least of its premises'
// (Kernel/Inference.cpp:293-336), 255 for one that nothing derives.
static u8 fof_unit_level(const Vpp *v, int i, const u8 *levels) {
  const VppUnit *u = &v->u[i];
  u8 level = u->src < 0 ? UINT8_MAX : levels[u->src];
  for (u32 k = 0u; k < u->ref_n; k++) {
    i32 r = v->ref[u->ref_off + k];
    level = (r >= 0 && levels[r] < level) ? levels[r] : level;
  }
  return level;
}

typedef struct {
  u8 *ages;
  u8 *predicates;   // by label, then n_names of the introduced ones
  u32 n_labels;
  u32 n_names;
  u8 bound;
} FofSineLevels;

static FofSineLevels fof_formula_sine_levels(int ncl, const FofPpCfg *cfg, const u8 *guessed,
                                             const Vpp *v);
static u8 *fof_formula_theory_sources(int ncl);

// A lane's .vorder runs Vampire's passive container (mode 2: without its
// literal ordering, so a saturation still answers) and generation order
// unless THVM_FOL_VQ or THVM_FOL_VGEN say otherwise. Explicit .vq and
// .vgen settings override the corresponding choice for this lane.
static void fof_lane_vampire_order(CnfState *s, const FofPpCfg *cfg) {
  if (cfg->vq) {
    cnf_set_vq(s, 1u);
  } else if (cfg->vorder && getenv("THVM_FOL_VQ") == NULL) {
    cnf_set_vq(s, 2u);
  }
  if (cfg->vgen_explicit) {
    cnf_set_vgen(s, cfg->vgen);
  } else if (cfg->vorder && getenv("THVM_FOL_VGEN") == NULL) {
    cnf_set_vgen(s, 1u);
  }
  if (s->vgen != NULL) {
    s->vgen->shuffle = cfg->shuffle;
    s->vgen->er = cfg->er;
  }
  if (cfg->prc && s->vgen != NULL && getenv("THVM_FOL_PRC") == NULL) {
    s->vgen->prc = 1u;
  }
}

// Vampire Saturation/LRS.cpp counts setup toward the threshold but
// estimates throughput from saturation alone. Omission keeps the native
// one-second warmup. A skipped estimate must leave the current caps alone.
// The estimate runs to horizon times the guard: a strategy's simulated
// instruction limit (sil) stands in for its instruction limit (i) there.
static u8 fof_lrs_estimate(int pct, double setup, double elapsed, double guard, double horizon,
                           u32 step, u32 *reach) {
  if (elapsed <= 0.0 || elapsed >= guard) {
    return 0u;
  }
  double limit = horizon > 0.0 ? guard * horizon : guard;
  if (pct < 0 ? elapsed <= 1.0 : (setup + elapsed) * 100.0 < (setup + limit) * pct) {
    return 0u;
  }
  if (elapsed >= limit) {
    return 0u;
  }
  double remaining = ((double)step / elapsed) * (limit - elapsed);
  *reach = remaining >= 4294967295.0 ? ~0u : (u32)remaining;
  return 1u;
}

// The estimate as the engine asks for it when a clause leaves the
// unprocessed queue (Vampire order, cnf_vg_lrs_popped).
typedef struct {
  int    lftc;
  double setup, w0, guard, horizon;
  u32   *first_update;
} FofLrsCtx;

static u8 fof_lrs_pop_estimate(void *ctx, u32 step, u32 *reach) {
  FofLrsCtx *x = (FofLrsCtx *)ctx;
  if (!fof_lrs_estimate(x->lftc, x->setup, cli_work_now() - x->w0, x->guard, x->horizon, step,
                        reach)) {
    return 0u;
  }
  if (*x->first_update == 0u) {
    *x->first_update = step;
  }
  return 1u;
}

static int fof_smt_int_successor(Term t) {
  const FolArSym *op = fol_ar_sym_of(t);
  if (!op || op->kind != FOL_AR_K_OP || op->s != FOL_AR_INT ||
      op->op != FOL_AR_SUM || term_ctr_n(t) != 2u || !cnf_term_is_ground(t, 0u)) {
    return 0;
  }
  const FolArNum *one = fol_ar_num_of(term_ctr_at(t, 1u));
  return one && one->s == FOL_AR_INT && one->n == 1 && one->d == 1;
}

// Only the original clausification supplies sort evidence. The upper
// endpoint may occur in a successor equation before any comparison.
static void fof_smt_int_witnesses(CnfSmtInts *names, FolClause **cls, int ncl, int applications) {
  for (int i = 0; i < ncl; i++) {
    for (u32 j = 0; j < cls[i]->n_lits; j++) {
      Term atom = cls[i]->lits[j].atom;
      const FolArSym *op = fol_ar_sym_of(atom);
      int comparison = op && op->kind == FOL_AR_K_OP && op->s == FOL_AR_INT && op->op == FOL_AR_LESS;
      if ((!comparison && !(applications && fol_atom_is_eq(atom))) || term_ctr_n(atom) != 2u) {
        continue;
      }
      for (u32 k = 0; k < 2u; k++) {
        Term t = term_ctr_at(atom, k);
        if (!comparison && (term_tag(t) != TAG_CTR || term_ctr_n(t) ||
                            !fof_smt_int_successor(term_ctr_at(atom, 1u - k)))) {
          continue;
        }
        if (term_tag(t) == TAG_CTR && (applications || !term_ctr_n(t)) && term_ext(t) >= FOL_LAB_SKOLEM_BASE &&
            term_ext(t) - FOL_LAB_SKOLEM_BASE < g_fol_skolem_next) {
          cnf_smt_int_add(names, term_ext(t), term_ctr_n(t));
        }
      }
    }
  }
}

// Ground definitions arrive inside out. Labels may be reused by the
// next lane, so only this lane's actual introductions can extend names.
static void fof_smt_int_definitions(CnfSmtInts *names, const Vpp *v, int results) {
  for (u32 j = 0; j < v->nintro; j++) {
    const VppIntro *intro = &v->intro[j];
    if (intro->kind != VPP_INTRO_TGT || term_tag(intro->def) != TAG_CTR ||
        term_ctr_n(intro->def) || term_ext(intro->def) != intro->sym ||
        term_tag(intro->t) != TAG_CTR) {
      continue;
    }
    Term body = intro->t;
    if (cnf_smt_int_term(names, body, 0) ||
        (results && term_ctr_n(body) == 1u && g_fol_ar_hooks.int_result &&
         g_fol_ar_hooks.int_result(term_ext(body)) && cnf_term_is_ground(body, 0u)) ||
        (term_ctr_n(body) == 1u && g_fol_ar_hooks.int_unary &&
         g_fol_ar_hooks.int_unary(term_ext(body)) &&
         cnf_smt_int_term(names, term_ctr_at(body, 0), 0))) {
      cnf_smt_int_add(names, intro->sym, 0u);
    }
  }
}

static void tff_selection_tags(CnfState *s);
static void tff_unit_tag_weights(u32 *weights, u32 count);

// Vampire's fdi symbols: Signature::addFreshFunction's next free sF<n>
// on the counter the preprocessing left (Kernel/Signature.cpp:809-829),
// above every symbol of the ordering in the precedence
// (Kernel/Ordering.cpp:413-418) and of weight 1 (Kernel/KBO.cpp:942,
// 1046-1055).
typedef struct {
  u32 *w, *p;
  u32  n_labels, prec, next;
} FofFdi;

static u32 fof_fdi_fresh(void *ctx, u32 arity) {
  FofFdi *f = (FofFdi *)ctx;
  (void)arity;
  for (u32 tries = 0; tries < 1000000u; tries++) {
    char name[48];
    snprintf(name, sizeof name, "sF%u", f->next++);
    if (pc_lookup(name) != PC_NOT_FOUND) {
      continue;
    }
    u32 lab = pc_intern(name);
    if (lab >= f->n_labels || lab >= FOL_LAB_TSEITIN_BASE) {
      return 0u;
    }
    pc_vpp_symbols[lab >> 6] |= 1ull << (lab & 63u);
    f->w[lab] = 1u;
    f->p[lab] = f->prec++;
    return lab;
  }
  return 0u;
}

static int fof_clausal_prepass_body(FolClause **cls, const u8 *ccnj, int ncl,
                                    const u8 *sine_keep, u32 budget,
                                    const FofPpCfg *cfg, AtpStatus *st_out,
                                    const FofVppMap *vm, const u8 *guessed,
                                    const u8 *support) {
  CnfState *s = cnf_init(budget);
  lemma_share_forget();
  if (s == NULL) return 0;
  if (cfg->net != 0u && !cnf_set_pri_net(s)) {
    cnf_free(s);
    return 0;
  }
  if (!cnf_set_passive_queues_theory(s, &cfg->sq_pos, &cfg->sq_sine, &cfg->sq_avatar,
                                     &cfg->sq_theory, &cfg->sq_ground_unit, cfg->theory_d, cfg->nicw)) {
    cnf_free(s);
    return 0;
  }
  FofSineLevels sine = {0};
  if (cfg->s2pl || cfg->s2a_formula || cfg->sq_sine.on) {
    sine = fof_formula_sine_levels(vm != NULL ? vm->ncl : ncl, cfg, guessed,
                                   vm != NULL ? vm->v : NULL);
  }
  if (cfg->s2pl) {
    if (sine.predicates == NULL || cfg->lcm || s->lcm) {
      free(sine.ages);
      free(sine.predicates);
      cnf_free(s);
      return 0;
    }
    cnf_set_s2pl(s, sine.predicates, sine.n_labels, sine.bound, cfg->s2pl);
    cnf_set_s2pl_names(s, FOL_LAB_TSEITIN_BASE, sine.predicates + sine.n_labels, sine.n_names);
  }
  cnf_set_queue_sine(s, UINT8_MAX);
  cnf_set_trace_namer(fof_trace_sym_name);
  u64 heap_mark = HEAP_NEXT;
  u64 heap_cap = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  u64 heap_lim = heap_cap - (heap_cap >> 2);
  u8 poll_input = g_embedded_active || cfg->input_eq_resolution;
  if (poll_input) {
    cnf_set_wall_deadline(g_cli_fe_deadline - cli_wall_now());
  }
  // Literal selection (THVM_FOL_SELECT): default first-negative, the
  // historical hardwired policy.  0 = none (pure ordered-maximal),
  // 2 = first-positive, 3 = largest-negative -- the selection-
  // diversity lever the fof-sel* slices race.
  cnf_set_select(s, (CnfSelection)cfg->select);
  if (g_cli_tfa && !g_cli_tf1 && !g_cli_thf) {
    s->sel_untag = cfg->sel_untag && cfg->select == CNF_SELECT_VAMP_1010;
    s->urr_tags = cfg->urr_tags;
    if (s->sel_untag || s->urr_tags) {
      tff_selection_tags(s);
    }
  }
  s->la_delay = cfg->lsd;
  if (cfg->lma_explicit) {
    s->lma = cfg->lma;
  }
  s->etr = cfg->etr;
  s->var_limit = cfg->max_vars;
  // AVATAR component splitting: OFF by default -- the 240s pod
  // A/B showed default-ON costs net solves (-8/+3 vs the unsplit
  // prepass; splitting reshapes search on problems the plain prepass
  // already wins).  It runs as its own portfolio slice (fof-avatar)
  // instead, the same discipline as every other lane: new mechanisms
  // join the schedule, they do not move a winning default.
  // THVM_FOL_AVATAR=1 splits every stored clause, =2 scopes the guard
  // spend to input + conjecture-descended clauses (see sat.c).
  cnf_set_avatar(s, (u8)cfg->avatar);
  s->sat_chrono = cfg->cdcl_chrono;
  long sac = !g_embedded_active && getenv("THVM_FOL_SAC") != NULL
               ? fof_env_long("THVM_FOL_SAC", 0) : cfg->sac;
  cnf_set_sac(s, (u8)(sac != 0));
  // Limited-resource strategy (THVM_FOL_LRS): discard passive clauses
  // the observed pick rate says cannot be reached before the wall
  // guard (Vampire's lrs saturation shape).  Off by default; the
  // fof-lrs slice turns it on.  The run loop below feeds the estimate
  // via cnf_lrs_tick.
  if (cfg->lrs) {
    cnf_set_lrs(s, 1u);
    s->lrs_retroactive = cfg->lrs_retroactive;
    s->lrs_joint = cfg->lrs_joint;
    s->lrs_weight_only = cfg->lrs_weight_only;
    s->lrs_admission = cfg->lrs_admission;
  }
  cnf_set_sup(s, (u8)cfg->sup);
  cnf_set_discount(s, (u8)cfg->discount);
  s->context_subsumption = cfg->context_subsumption;
  s->otter_fd = s->discount ? 0u : cfg->otter_fd;
  s->otter_fsr = cfg->otter_fsr && !s->discount;
  s->split_entry = cfg->split_entry;
  long sos_mode = fof_env_long("THVM_FOL_SOS", 0);
  if (cfg->sos != 0 && (g_embedded_active || getenv("THVM_FOL_SOS") == NULL)) {
    sos_mode = cfg->sos;
    // Vampire only makes the axioms active. A definition it introduces is
    // no goal clause and still acts on them.
    int marks = cfg->vorder == 2u ? FOF_SOS_ACTIVE_AXIOMS : FOF_SOS_ACTIVE_THEORY;
    s->sos_on = sos_mode >= marks ? 2u : sos_mode > 0;
  }
  long fsr = !g_embedded_active && getenv("THVM_FOL_FSR") != NULL
               ? fof_env_long("THVM_FOL_FSR", 0) : cfg->fsr;
  cnf_set_fsr(s, (u8)(fsr == 1 || (fsr == 2 && cfg->discount)));
  u8 kws_mode = cfg->kws;
  if (g_embedded_active) {
    cnf_set_bsr(s, cfg->bsr);
    cnf_set_urr(s, cfg->urr);
    s->urr_sym = cfg->urr_sym;
    cnf_set_der(s, cfg->der);
    cnf_set_cond(s, cfg->cond);
    cnf_set_bce(s, cfg->bce);
    cnf_set_no_br(s, cfg->no_br);
    cnf_set_rev_pol(s, cfg->rev_pol);
    cnf_set_age_depth(s, cfg->age_depth);
    cnf_set_fd(s, cfg->fd_mode);
    cnf_set_bd(s, cfg->bd_mode);
    cnf_set_fgj(s, cfg->fgj);
    if (cfg->nwc100 != 0u) {
      cnf_set_nwc100(s, cfg->nwc100);
    }
  } else {
    long urr = (getenv("THVM_FOL_URR") != NULL) ? fof_env_long("THVM_FOL_URR", 0) : cfg->urr;
    long der = (getenv("THVM_FOL_DER") != NULL) ? fof_env_long("THVM_FOL_DER", 0) : cfg->der;
    long cond = (getenv("THVM_FOL_COND") != NULL) ? fof_env_long("THVM_FOL_COND", 0) : cfg->cond;
    long bce = (getenv("THVM_FOL_BCE") != NULL) ? fof_env_long("THVM_FOL_BCE", 0) : cfg->bce;
    long no_br = (getenv("THVM_FOL_BR") != NULL) ? (fof_env_long("THVM_FOL_BR", 1) == 0) : cfg->no_br;
    long rev_pol = (getenv("THVM_FOL_REV_POL") != NULL) ? fof_env_long("THVM_FOL_REV_POL", 0) : cfg->rev_pol;
    long kws_env = (getenv("THVM_FOL_KWS") != NULL) ? fof_env_long("THVM_FOL_KWS", 0) : cfg->kws;
    long age_depth = (getenv("THVM_FOL_AGE_DEPTH") != NULL) ? fof_env_long("THVM_FOL_AGE_DEPTH", 0) : cfg->age_depth;
    long fd_env = (getenv("THVM_FOL_FD") != NULL) ? fof_env_long("THVM_FOL_FD", 0) : cfg->fd_mode;
    long bd_env = (getenv("THVM_FOL_BD") != NULL) ? fof_env_long("THVM_FOL_BD", 0) : cfg->bd_mode;
    kws_mode = (kws_env >= 0 && kws_env <= FOF_KWS_INV_ARITY_SQUARED) ? (u8)kws_env : 0u;
    cnf_set_bsr(s, fof_bsr_env(cfg->bsr));
    cnf_set_urr(s, (urr >= 1 && urr <= 3) ? (u8)urr : 0u);
    cnf_set_der(s, (u8)(der != 0));
    cnf_set_cond(s, (u8)(cond != 0));
    cnf_set_bce(s, (u8)(bce != 0));
    cnf_set_no_br(s, (u8)(no_br != 0));
    cnf_set_rev_pol(s, (u8)(rev_pol != 0));
    cnf_set_age_depth(s, (u8)(age_depth != 0));
    cnf_set_fd(s, (fd_env >= 0 && fd_env <= 2) ? (u8)fd_env : 0u);
    cnf_set_bd(s, (bd_env >= 0 && bd_env <= 2) ? (u8)bd_env : 0u);
    cnf_set_fgj(s, (u8)(cfg->fgj != 0));
    if (getenv("THVM_FOL_NWC") == NULL && cfg->nwc100 != 0u) {
      cnf_set_nwc100(s, cfg->nwc100);
    }
  }
  cnf_set_awr(s, cfg->awr_age, cfg->awr_wt);
  fof_lane_vampire_order(s, cfg);
  if (s->lrs_joint == 2u && !s->vq_on && getenv("THVM_FOL_VQ") == NULL) {
    cnf_set_vq(s, 2u);
  }
  if (cfg->lcm) cnf_set_lcm(s, cfg->lcm);
  if (cfg->drc) s->drc = cfg->drc;
  if (cfg->doe) s->doe = 1u;
  if (cfg->bs_off) s->bs_off = 1u;
  if (cfg->bs_unit) {
    s->bs_unit = 1u;
  }
  if (cfg->fs_off) s->fs_off = 1u;
  s->cts_off = cfg->cts_off;
  if (cfg->sims_off) s->sims_off = 1u;
  if (cfg->sfv_off) {
    s->sfv_off = 1u;
  }
  if (cfg->flr) s->flr = 1u;
  if (cfg->fsd) {
    s->fsd = 1u;
  }
  if (cfg->bsd) {
    s->bsd = 1u;
  }
  if (cfg->gs) {
    s->gs_on = 1u;
  }
  if (cfg->irw) {
    s->irw = 1u;
  }
  if (cfg->thi) {
    cnf_set_thi(s, cfg->thi);
    s->thi_drop = cfg->thitd;
  }
  CnfSmtInts smt_ints;
  if (cfg->smt) {
    cnf_set_smt(s, cfg->smt);
    s->smt_pred = cfg->smt_pred;
    s->smt_fun = cfg->smt_fun;
    if (s->smt_fun >= 4u && !g_fol_ar_hooks.integer_only && g_fol_ar_hooks.int_constant) {
      smt_ints.n = 0u;
      fof_smt_int_witnesses(&smt_ints, vm ? vm->cls : cls, vm ? vm->ncl : ncl, s->smt_fun >= 5u);
      if (vm) {
        fof_smt_int_definitions(&smt_ints, vm->v, s->smt_fun == 8u);
      }
      s->smt_ints = &smt_ints;
    }
    s->smt_fixed = cfg->smt_fixed;
    s->smt_product = cfg->smt_product;
  }
  if (cfg->ev) {
    cnf_set_ev(s, cfg->ev);
    s->ev_offset = cfg->ev_offset;
  }
  s->theory_flattening = cfg->theory_flattening && g_cli_tfa && !g_cli_tf1 && !g_cli_thf;
  if (g_cli_tfa && !g_cli_tf1 && !g_cli_thf) {
    s->canc = cfg->canc;
  }
  s->gve = cfg->gve;
  s->ev_exact = s->keep_vars = cfg->vorder == FOF_VORDER_INPUT;
  s->norm_ineq = cfg->norm_ineq;
  s->pum = s->ev_exact && cfg->pum;
  s->ev_keep = cfg->ev_keep;
  s->uwa_unit = cfg->uwa_unit;
  s->uwa_sup = cfg->uwa_sup;
  s->bound_res = cfg->bound_res;
  s->ac_cancel = cfg->ac_cancel;
  if (cfg->vavatar && getenv("THVM_FOL_VAVATAR") == NULL) {
    static const char *anc[] = { "known", "none", "all_dependent", "all" };
    char spec[96];
    snprintf(spec, sizeof spec, "1:aac=%s:amm=%s:anc=%s:acc=%s:add=%s", cfg->aac_none ? "none" : "ground",
             cfg->amm_off ? "off" : "on", anc[cfg->anc & 3u], cfg->acc ? "on" : "off",
             cfg->add == 2u ? "large" : cfg->add ? "on" : "off");
    cnf_set_vavatar(s, spec);
    s->vav_alpa = cfg->alpa;
    s->vav_cleave = cfg->cn;
    s->vav_fsr = cfg->vav_fsr;
    s->vav_queue = cfg->vav_queue;
    s->vav_thaw_fs = cfg->vav_thaw_fs;
    s->vav_pick_fs = cfg->vav_pick_fs;
  }
  if (cfg->goal_tier >= 0) s->goal_tier = (u32)cfg->goal_tier;
  // --proof: keep backward-subsumed clauses printable and remember
  // which CNF record each input clause id maps to, so a refutation
  // here emits the full conversion-lineage proof.  The engine id
  // space outgrows ncl under AVATAR splitting (each split original
  // and each fresh component takes an id): the map grows as inputs
  // land.
  int id2cap = 2 * ncl + 1;
  int *id2cnf = NULL;
  int *id2unit = NULL;
  int  id2ucap = id2cap;
  if (g_cli_want_proof) {
    cnf_set_retain_dead(s);
    id2cnf = (int *)malloc(sizeof(int) * (size_t)id2cap);
    if (id2cnf != NULL)
      for (int i = 0; i < id2cap; i++) id2cnf[i] = -1;
    if (vm != NULL && vm->v != NULL) {
      id2unit = (int *)malloc(sizeof(int) * (size_t)id2cap);
      if (id2unit != NULL)
        for (int i = 0; i < id2cap; i++) id2unit[i] = -1;
    }
  }
  // Attach a KBO (all weights 1, precedence = label) so demodulation
  // is ordering-gated; without one the engine demodulates naively and
  // equality-heavy sets rewrite-storm the term heap.
  u32 sk_mark = g_fol_skolem_next;
  Term tgt_terms[FOF_TGT_MAX];
  u32  tgt_eq[FOF_TGT_MAX];
  u32  tgt_sk[FOF_TGT_MAX];
  u32  tgt_lab[FOF_TGT_MAX];
  i32  tgt_cids[FOF_TGT_MAX];
  u32  n_tgt = 0u;
  u32  n_tgt_added = 0u;
  int  tgt_on = cfg->tgt != 0u;
#ifndef THVM_TPTP_EMBEDDED
  if (!tgt_on && fof_env_long("THVM_FOL_TGT", 0) != 0) {
    tgt_on = 1;
  }
#endif
  if (tgt_on) {
    u32 ncand = fof_tgt_collect(cls, ccnj, sine_keep, ncl, tgt_terms, tgt_eq);
    for (u32 k = 0; k < ncand; k++) {
      if (FOL_LAB_SKOLEM_BASE + g_fol_skolem_next > (u32)EXT_MASK) {
        break;
      }
      tgt_sk[n_tgt] = g_fol_skolem_next++;
      tgt_lab[n_tgt] = FOL_LAB_SKOLEM_BASE + tgt_sk[n_tgt];
      if (fol_sorted()) {
        fol_set_head_sort(tgt_lab[n_tgt], tgt_eq[n_tgt]);
      }
      n_tgt++;
    }
  }
  u32 n_labels = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next + 1u;
  FofFdi fdi;
  u32 *kbo_w = (u32 *)malloc(sizeof(u32) * (size_t)n_labels);
  u32 *kbo_p = (u32 *)malloc(sizeof(u32) * (size_t)n_labels);
  KboConfig kbo = { .weights = kbo_w, .precedence = kbo_p,
                    .n_labels = n_labels, .var_weight = 1u };
  LpoConfig lpo = { .precedence = kbo_p, .n_labels = n_labels, .total = 1u };
  if (kbo_w != NULL && kbo_p != NULL) {
    for (u32 i = 0; i < n_labels; i++) { kbo_w[i] = 1u; kbo_p[i] = i; }
    FofInput        input_set = { vm != NULL ? vm->cls : NULL, vm != NULL ? vm->cnj : NULL,
                                  vm != NULL ? vm->ncl : 0 };
    // A typed lane that selects axioms before sort erasure hands over a part
    // of the problem, which is no census of the signature.
    u8              whole = cfg->tfa_fsine.tolerance == 0.0f;
    const FofInput *input = (whole && vm != NULL && vm->cnj != NULL) ? &input_set : NULL;
    if (cfg->rnwc && s->vq_on && cnf_nwc_init(s, n_labels)) {
      for (int i = 0; i < ncl; i++) {
        if (ccnj != NULL && (ccnj[i] & 1u)) {
          cnf_nwc_mark(s, cls[i]);
        }
      }
      if (input != NULL) {
        for (int i = 0; i < input->count; i++) {
          if (input->goals[i] & 1u) {
            cnf_nwc_mark(s, input->clauses[i]);
          }
        }
      }
    }
    fof_symbol_precedence_seeded(cls, ccnj, ncl, input, cfg->sp, cfg->spb, kbo_p, n_labels,
                                 cfg->shuffle);
    if (n_tgt > 0u && cfg->tgt == 1u && !fof_intro_boost(cfg->sp, cfg->spb)) {
      for (u32 i = 0; i < n_labels; i++) {
        kbo_p[i] += n_tgt;
      }
      for (u32 k = 0; k < n_tgt; k++) {
        kbo_p[tgt_lab[k]] = k;
      }
    }
    fol_arith_order(kbo_p, n_labels, cfg->vorder == FOF_VORDER_INPUT);
    fof_kbo_weights(cls, ncl, input, whole, whole && cfg->vorder == FOF_VORDER_INPUT, kws_mode,
                    kbo_p, kbo_w, n_labels);
    if (kws_mode == FOF_KWS_FREQUENCY_UNIT_TAGS && g_cli_tfa && !g_cli_tf1 && !g_cli_thf) {
      tff_unit_tag_weights(kbo_w, n_labels);
    }
    if (cfg->kmz) {
      fof_kbo_max_zero(cls, ncl, input, kbo_p, kbo_w, n_labels);
    }
    if (n_tgt > 0u && cfg->tgt == 1u) {
      for (u32 k = 0; k < n_tgt; k++) {
        kbo_w[tgt_lab[k]] = 1u;
      }
    }
    cnf_set_kbo(s, &kbo);
    if (cfg->lpo) {
      cnf_set_lpo(s, &lpo);
    }
    fof_trace_precedence(s, cls, ncl, kbo_p, kbo_w, n_labels);
    if (cfg->fdi != 0u && !g_cli_tfa && !g_cli_tf1 && !g_cli_thf && !g_te_native_neq) {
      fdi = (FofFdi){ kbo_w, kbo_p, n_labels, 0u, vm != NULL && vm->v != NULL ? vm->v->fresh_next : 0u };
      for (u32 i = 0; i < n_labels; i++) {
        if (kbo_p[i] >= fdi.prec) {
          fdi.prec = kbo_p[i] + 1u;
        }
      }
      cnf_set_fdi(s, cfg->fdi, fof_fdi_fresh, &fdi);
    }
  }
  // Persist the KBO per-term weight/hash memo across the whole pre-pass
  // instead of the "safe default" of invalidating it on every single
  // thvm_kbo() call.  cnf_rewrite_once re-walks every literal against
  // every active unit rule to fixpoint (forward + backward demod), so
  // the same subterms recur across thousands of comparisons per step on
  // a wide clause set.  Safe here: the pre-pass term heap is a pure bump
  // arena for its own duration (see the "bump pointer rolls back
  // afterwards" comment below), terms are immutable once built, and
  // cnf_reclaim (sat.c) already bumps the epoch at every point a
  // discarded allocation's cell range could be reused (gated on
  // g_cnf_kbo_calls having moved since the mark -- see cnf_reclaim's
  // header comment), so a Term ID is never silently reinterpreted while
  // an epoch is still live.  Turned back off before returning so no
  // other caller (proof_check.c, tests) inherits persistence it doesn't
  // manage invalidation for.  Force a fresh epoch on entry: `&kbo` is a
  // stack address that a SInE-cone retry's second _once call could
  // coincidentally share with the first, and thvm_kbo()'s cfg-pointer-
  // change check alone must not be the only thing standing between this
  // call and a stale table.
  thvm_kbo_set_persist(1u);
  thvm_kbo_invalidate();
  thvm_lpo_set_persist(1u);
  thvm_lpo_invalidate();
  // s2a (Vampire sine_to_age): compute the per-symbol SInE level table
  // over the input clauses and arm the cnf age lane so goal-distant
  // clauses are postponed.  THVM_ATP_S2A=<coeff> (0/unset = off).
  // Under Vampire's passive container the levels are Vampire's: each
  // input clause takes its SInE level as its age (vpp_sine_levels).
  u8 *s2a_age = NULL;
  u8 s2a_original = 0u;
  if (cfg->s2a_formula) {
    s2a_age = sine.ages;
    s2a_original = (u8)(s2a_age != NULL && vm != NULL);
    if (s2a_age == NULL) {
      s2a_age = vpp_sine_levels(cls, ccnj, NULL, ncl, cfg->s2at, cfg->s2agt);
    }
    if (s2a_age != NULL) {
      cnf_set_age_depth(s, 1u);
    }
  } else if (cfg->s2a > 0 && s->vq_on) {
    s2a_original = vm != NULL;
    s2a_age = vm != NULL ? vpp_sine_levels(vm->cls, vm->cnj, NULL, vm->ncl, cfg->s2at, cfg->s2agt)
                         : vpp_sine_levels(cls, ccnj, sine_keep, ncl, cfg->s2at, cfg->s2agt);
  } else if (cfg->s2a > 0) {
    u32 nlab = 0;
    u8 *lvl = fof_sine_sym_levels(cls, ccnj, ncl, &nlab);
    if (lvl != NULL) {
      cnf_set_sine_levels(s, lvl, nlab, (u32)cfg->s2a);
      free(lvl);
    }
  }
  u8 *queue_levels = NULL;
  u8 queue_original = 0u;
  if (cfg->sq_sine.on) {
    queue_levels = sine.ages;
    queue_original = (u8)(queue_levels != NULL && vm != NULL);
    if (queue_levels == NULL && vm != NULL) {
      queue_original = 1u;
      queue_levels = vpp_sine_levels(vm->cls, vm->cnj, NULL, vm->ncl, cfg->s2at, cfg->s2agt);
    } else if (queue_levels == NULL) {
      queue_levels = vpp_sine_levels(cls, ccnj, sine_keep, ncl, cfg->s2at, cfg->s2agt);
    }
  }
  // Whether the state holds the whole clause set, every atom read as
  // the calculus reads it: the condition for a saturation to answer
  // for the problem (fof_sat_claim).
  s->sos_all = !s->sos_on ? 0u : sos_mode == FOF_SOS_ACTIVE_ALL ? 1u : sos_mode == FOF_SOS_ACTIVE_THEORY_ALL ? 2u : 0u;
  s->theory_age = s->ev_exact ? cfg->sstl : 0u;
  int active_theory = s->sos_on && (sos_mode == FOF_SOS_ACTIVE_THEORY || sos_mode == FOF_SOS_ACTIVE_THEORY_ALL);
  int active_axioms = s->sos_on && (sos_mode == FOF_SOS_ACTIVE_AXIOMS || sos_mode == FOF_SOS_ACTIVE_ALL);
  u8 whole = 1u;
  for (u32 k = 0; k < n_tgt && s->status == ATP_RUNNING; k++) {
    if (HEAP_NEXT + 128u >= heap_lim) {
      break;
    }
    FolClause *dc = fol_clause_new(1u);
    if (dc == NULL) {
      break;
    }
    Term folded = fof_tgt_fold_sub(tgt_terms[k], tgt_terms, tgt_lab, k, 0u);
    Term sk_const = term_new_ctr(tgt_lab[k], NULL, 0u);
    Term eq_kids[2] = { folded, sk_const };
    dc->lits[0].atom = term_new_ctr(tgt_eq[k], eq_kids, 2u);
    dc->lits[0].sign = 0u;
    i32 cid = cnf_add_clause_goal(s, dc, 1u);
    tgt_cids[n_tgt_added++] = cid;
    if (id2cnf != NULL && cid >= id2cap) {
      int nc = 2 * cid + 1;
      int *nm = (int *)realloc(id2cnf, sizeof(int) * (size_t)nc);
      if (nm != NULL) {
        for (int j = id2cap; j < nc; j++) nm[j] = -1;
        id2cnf = nm;
        id2cap = nc;
      }
    }
    if (id2cnf != NULL && cid >= 0 && cid < id2cap) {
      id2cnf[cid] = -2 - (int)tgt_sk[k];
    }
  }
  // A lane left by a long jump keeps its marks; they are not this lane's.
  u32 ts_mark = g_fol_tseitin_next;
  g_ep_lab = 0u;
  g_ep_kind = NULL;
  g_ep_cap = 0u;
  g_ep_lost = 0u;
  // Vampire numbers the clauses it replaces (from ep_first on) and then the
  // axioms after the other inputs (Shell/EqualityProxy.cpp).
  u32 ep_first = 0u, ep_last = 0u;
  if (cfg->ep != 0u && cfg->ep <= 4u && s->status == ATP_RUNNING &&
      FOL_LAB_TSEITIN_BASE + g_fol_tseitin_next + FOF_EP_MAX < FOL_LAB_SKOLEM_BASE &&
      fof_ep_wanted(cls, ncl, sine_keep, cfg->ep)) {
    FolClause **cong = NULL;
    u32 ncong = 0u;
    g_ep_lab = FOL_LAB_TSEITIN_BASE + g_fol_tseitin_next;
    g_fol_tseitin_next += g_ep_n;
    g_ep_lost = g_cli_want_proof && id2cnf == NULL;
    g_ep_hidden = g_prov_lift != NULL && fol_arith_on();
    // SaturationAlgorithm.hpp:60-64. Proxy replacement removes the last
    // source of native equality on uninterpreted inputs.
    s->proxy_only = s->n == 0u && !fol_arith_on();
    whole = 0u;
    if (cfg->ep == 4u && !fof_ep_congruences(cls, ncl, sine_keep, vm != NULL ? vm->v : NULL, &cong, &ncong)) {
      s->status = ATP_ABORTED;
    }
    // Vampire pushes the axioms to the front of the unit list: T, S, R of
    // each sort, then the congruences.
    u32 kinds = cfg->ep < 3u ? cfg->ep : 3u;
    u32 local = g_ep_n * kinds, total = local + ncong;
    if (s->ev_exact && vm != NULL && vm->v != NULL) {
      for (int i = 0; i < ncl; i++) {
        ep_first = vm->num[i] >= ep_first ? vm->num[i] + 1u : ep_first;
      }
      ep_last = ep_first + 2u * vm->v->n + total;
      // The axioms belong to no formula, so SInE puts them farthest away.
      cnf_set_input_age(s, s2a_age != NULL ? UINT8_MAX : 0u);
    }
    for (u32 i = 0u; i < total; i++) {
      FolClause *ax = i >= local ? cong[i - local] : s->status == ATP_RUNNING
                    ? fof_ep_axiom(i / kinds, kinds - 1u - i % kinds) : NULL;
      if (ax == NULL || s->status != ATP_RUNNING) {
        fol_clause_free(ax);
        continue;
      }
      if (ep_last != 0u) {
        cnf_set_input_number(s, ep_last - i, ep_last);
      }
      u8  marks = ep_last != 0u ? CNF_MAIN_AXIOM : 0u;
      i32 cid = active_axioms ? cnf_add_active_axiom(s, ax) : cnf_add_clause_goal(s, ax, marks);
      if (cid >= 0) {
        s->cgoal[cid] |= marks;
      }
      if (id2cnf != NULL) {
        fof_ep_mark(cid, FOF_EP_AXIOM);
      }
    }
    cnf_set_input_age(s, 0u);
    free(cong);
  }
  int unfold_on = cfg->unfold_defs != 0;
#ifndef THVM_TPTP_EMBEDDED
  if (!unfold_on && fof_env_long("THVM_FOL_UNFOLD_DEFS", 0) != 0) {
    unfold_on = 1;
  }
#endif
  u8 vorder = vm != NULL && vm->v != NULL;
  u32 *entry_ids = (vorder || cfg->shuffle) && ncl > 0
                     ? (u32 *)malloc(sizeof(u32) * (size_t)ncl) : NULL;
  for (int i = 0; entry_ids != NULL && i < ncl; i++) {
    entry_ids[i] = ~0u;
  }
  u8 *skip_cl = !cfg->updr_off && unfold_on && vm == NULL
                   ? fof_unused_prop_def_mask(ncl, sine_keep) : NULL;
  if (vm != NULL && vm->dropped > 0u) {
    whole = 0u;
  }
  // The halves fof_pd_records cut away: as with the pure predicates, the
  // rest is satisfiable exactly when the whole set is.
  const u8 *pd_drop = !cfg->updr_off && vm == NULL ? fof_pd_mask(cls, ncl) : NULL;
  FofUpdr updr = {0};
  if (!cfg->updr_off) {
    u8 *out = NULL;
    if (sine_keep != NULL || skip_cl != NULL || pd_drop != NULL) {
      out = (u8 *)calloc((size_t)ncl + 1u, 1u);
      for (int i = 0; out != NULL && i < ncl; i++) {
        out[i] = (u8)((sine_keep != NULL && !sine_keep[i]) || (skip_cl != NULL && skip_cl[i]) ||
                      (pd_drop != NULL && pd_drop[i]));
      }
    }
    if (out != NULL || (sine_keep == NULL && skip_cl == NULL && pd_drop == NULL)) {
      fof_updr(cls, ncl, out, &updr);
    }
    free(out);
  }
  int theory_ncl = vm != NULL ? vm->ncl : ncl;
  u8 *theory_sources = cfg->sq_theory.on || active_theory || (s->ev_exact && fol_arith_on())
    ? fof_formula_theory_sources(theory_ncl) : NULL;
  if (vm != NULL && cfg->vorder == FOF_VORDER_INPUT) {
    cnf_vgen_take_ids(s, &vm->v->ids, &vm->v->lits);
    // Preprocessing and search name symbols after the Skolem symbols.
    if (g_lemma_orig_nsyms > 0) {
      cnf_set_late_symbols(s, pc_lab_of(g_lemma_orig_nsyms), FOL_LAB_SKOLEM_BASE);
    }
  }
  // The clauses that start active come in list order (vpp_order_for_engine).
  u32 last_number = ep_last;
  for (int i = 0; s->ev_exact && vm != NULL && (active_axioms || active_theory) && i < ncl; i++) {
    last_number = vm->num[i] > last_number ? vm->num[i] : last_number;
  }
  for (int i = 0; i < ncl; i++) {
    if (poll_input && cli_fe_late()) {
      s->status = ATP_ABORTED;
      break;
    }
    if ((sine_keep != NULL && !sine_keep[i]) ||
        (skip_cl != NULL && skip_cl[i])) {   // outside the cone / unused def
      whole = 0u;
      continue;
    }
    if ((updr.drop != NULL && updr.drop[i]) || (pd_drop != NULL && pd_drop[i])) {
      continue;
    }
    // A truth constant keeps a saturation from claiming a model: a clause
    // of false constants alone stays as atoms below.
    for (u32 j = 0; j < cls[i]->n_lits; j++) {
      Term a = cls[i]->lits[j].atom;
      if (term_tag(a) == TAG_CTR &&
          (term_ext(a) == PC_LAB_TRUE || term_ext(a) == PC_LAB_FALSE)) {
        whole = 0u;
      }
    }
    FolClause *c = fol_clause_new(cls[i]->n_lits);
    if (c == NULL) {
      free(skip_cl);
      free(entry_ids);
      if (queue_levels != s2a_age) {
        free(queue_levels);
      }
      free(s2a_age);
      free(theory_sources);
      fof_updr_free(&updr);
      fof_ep_end(ts_mark);
      thvm_kbo_set_persist(0u);   // restore the safe per-call default
      thvm_lpo_set_persist(0u);
      cnf_set_wall_deadline(0.0);
      fol_arith_order(NULL, 0u, 0u);
      free(kbo_w);
      free(kbo_p);
      cnf_free(s);
      free(sine.predicates);
      free(id2cnf);
      free(id2unit);
      HEAP_NEXT = heap_mark;
      g_fol_skolem_next = sk_mark;
      return 0;
    }
    // The calculus reads $true/$false as atoms: drop the false literals
    // ($false, ~$true) of a clause that keeps another literal, and leave
    // out a clause with a true one ($true, ~$false), which is valid.
    u32 kept = 0u;
    u8 valid = 0u;
    for (u32 j = 0; j < cls[i]->n_lits; j++) {
      FolLit l = cls[i]->lits[j];
      u32 lab = (term_tag(l.atom) == TAG_CTR) ? term_ext(l.atom) : 0u;
      if (lab == PC_LAB_TRUE || lab == PC_LAB_FALSE) {
        valid |= (u8)((lab == PC_LAB_TRUE) == (l.sign == 0u));
        continue;
      }
      c->lits[kept++] = l;
    }
    if (kept == 0u) {
      for (u32 j = 0; j < cls[i]->n_lits; j++) c->lits[j] = cls[i]->lits[j];
      kept = cls[i]->n_lits;
    }
    c->n_lits = kept;
    // A tautology (the A | ~A the clausifier leaves from an equivalence)
    // is valid, so leaving it out keeps the set whole.
    if (valid || cnf_tautology(s, c)) {
      fol_clause_free(c);
      continue;
    }
    if (s->var_limit != 0u) {
      fol_clause_canon_vars(c);
      if (cnf_reject_vars(s, c)) {
        fol_clause_free(c);
        whole = 0u;
        continue;
      }
    }
    u8 ep_hit = g_ep_lab != 0u && fof_ep_replace(c);
    u32 age = s2a_age == NULL ? 0u : s2a_original ? fof_unit_level(vm->v, i, s2a_age) : s2a_age[i];
    u8 level = queue_levels == NULL ? UINT8_MAX
             : queue_original ? fof_unit_level(vm->v, i, queue_levels) : queue_levels[i];
    u8 goal = ccnj[i];
    if (!goal && support != NULL && support[i]) {
      goal = 1u;
    }
    // The definition of the proxy is a premise of each replaced clause.
    u8 main_axiom = (vm != NULL && vm->v->u[i].role == VPP_MAIN_AXIOM) || (ep_hit && ep_last != 0u);
    u8 marks = (u8)(goal | (main_axiom ? CNF_MAIN_AXIOM : 0u));
    vpp_trace_final(c, vm != NULL ? vm->num[i] : (u32)i + 1u, goal,
                    cfg->s2a_formula && s2a_age != NULL ? (int)age : -1,
                    queue_levels != NULL ? (int)level : -1);
    int theory_src = -1;
    u8 theory_axiom = 0u;
    if (theory_sources != NULL) {
      // The proof map omits rewritten records, but Vpp retains their main source.
      theory_src = vm == NULL ? i : vm->v->u[i].src;
      if (theory_src >= 0 && theory_src < theory_ncl) {
        theory_axiom = theory_sources[theory_src];
      }
      marks |= theory_axiom && s->ev_exact ? CNF_THEORY_AXIOM : 0u;
    }
    if (cfg->sq_theory.on) {
      cnf_set_queue_theory_source(s, theory_axiom);
    }
    cnf_set_queue_sine(s, level);
    cnf_set_input_age(s, age);
    u8 active = (active_axioms && !goal) || (active_theory && theory_axiom);
    i32 cid, original;
    u32 before = s->n;
    if (last_number != 0u) {
      u32 ent = vm->v->u[i].ent;
      u32 at  = active ? ent : 2u * vm->v->n - ent;
      cnf_set_input_number(s, ep_hit && ep_last != 0u ? ep_first + at : vm->num[i], last_number);
    }
    if ((s->theory_flattening || (s->norm_ineq && s->ev_mode == 0u && !s->ev_exact) ||
         (s->ev_exact && active && !theory_axiom)) && fol_arith_on()) {
      cid = cnf_add_normalized_input(s, c, marks, active, &original);
    } else {
      cid = active ? cnf_add_active_axiom(s, c) : cnf_add_clause_goal(s, c, marks);
      original = cid;
    }
    if (active && cid >= 0) {
      s->cgoal[cid] |= marks & (CNF_MAIN_AXIOM | CNF_THEORY_AXIOM);
    }
    if (vm != NULL && cid >= 0 && vm->v->u[i].rule == VPP_RULE_TGT_DEF) {
      cnf_fdi_definition(s, (u32)cid);
    }
    if (entry_ids != NULL && cid >= 0) {
      u32 pos = vorder ? vm->v->u[i].ent : (u32)i;
      if (pos < (u32)ncl) {
        entry_ids[pos] = (u32)cid;
      }
    }
    if (last_number != 0u) {
      cnf_set_input_number(s, 0u, last_number);
    }
    cnf_set_input_age(s, 0u);
    cnf_set_queue_sine(s, UINT8_MAX);
    if (cfg->sq_theory.on) {
      cnf_set_queue_theory_source(s, 0u);
      if (original >= 0 && s->sq != NULL && s->sq->trace) {
        fprintf(stderr, "[TSQ] input id=%d source=%d theory=%u rewritten=%u\n",
                original, theory_src, (unsigned)theory_axiom,
                vm != NULL ? (unsigned)vm->v->u[i].changed : 0u);
      }
    }
    if (cid < 0) {
      whole = 0u;
    }
    // AVATAR can reuse a previous split. Keep that record's own source
    // and literal order when the proxy proof cites the stored clause.
    if (g_ep_lab != 0u && original >= 0 && (u32)original < before) {
      original = -1;
    }
    if (ep_hit && id2cnf != NULL) {
      fof_ep_mark(original, FOF_EP_REPLACED);
    }
    if (id2cnf != NULL && original >= id2cap) {
      int nc = 2 * original + 1;
      int *nm = (int *)realloc(id2cnf, sizeof(int) * (size_t)nc);
      if (nm != NULL) {
        for (int k = id2cap; k < nc; k++) nm[k] = -1;
        id2cnf = nm;
        id2cap = nc;
      }
    }
    if (id2cnf != NULL && original >= 0 && original < id2cap) id2cnf[original] = vm != NULL ? vm->src[i] : i;
    if (id2unit != NULL && original >= id2ucap) {
      int  nc = 2 * original + 1;
      int *nu = (int *)realloc(id2unit, sizeof(int) * (size_t)nc);
      if (nu != NULL) {
        for (int k = id2ucap; k < nc; k++) nu[k] = -1;
        id2unit = nu;
        id2ucap = nc;
      }
    }
    if (id2unit != NULL && original >= 0 && original < id2ucap && vm->src[i] < 0) id2unit[original] = i;
    if (s->status != ATP_RUNNING) {
      break;
    }
    if (cfg->input_eq_resolution && cid >= 0 && HEAP_NEXT < heap_lim) {
      cnf_seed_equality_resolution(s, (u32)cid);
      if (s->status != ATP_RUNNING) break;
    }
  }
  if (entry_ids != NULL) {
    u32 n_entry = 0u;
    for (int i = 0; i < ncl; i++) {
      if (entry_ids[i] != ~0u) {
        entry_ids[n_entry++] = entry_ids[i];
      }
    }
    if (!vorder && cfg->shuffle) {
      u32 state = cfg->shuffle;
      for (u32 n = n_entry; n > 1u; n--) {
        u32 j = cnf_shuffle_pick(&state, n);
        u32 t = entry_ids[j];
        entry_ids[j] = entry_ids[n - 1u];
        entry_ids[n - 1u] = t;
      }
    }
    cnf_set_entry_order(s, entry_ids, n_entry);
    free(entry_ids);
  }
  free(skip_cl);
  if (queue_levels != s2a_age) {
    free(queue_levels);
  }
  free(s2a_age);
  free(theory_sources);
  fof_updr_free(&updr);
  if (s->status == ATP_RUNNING && n_tgt_added > 0u && HEAP_NEXT < heap_lim) {
    cnf_fold_tgt_defs(s, tgt_cids, n_tgt_added);
  }
  if (s->status == ATP_RUNNING && s->der && HEAP_NEXT < heap_lim) {
    cnf_der_inputs(s);
  }
  if (s->status == ATP_RUNNING && s->cond_on && HEAP_NEXT < heap_lim) {
    cnf_condense_inputs(s);
  }
  // Vampire's preprocessing has a pass of its own for it (vpp_bce).
  if (s->status == ATP_RUNNING && s->bce_on && vm == NULL && HEAP_NEXT < heap_lim) {
    cnf_bce_inputs(s);
  }
  // Under Vampire's preprocessing the definitions were unfolded there,
  // before inequality splitting and the Twee goal transformation, whose
  // definitions stay.
  if (s->status == ATP_RUNNING && unfold_on && HEAP_NEXT < heap_lim) {
    cnf_unit_prop_inputs(s);
    if (!cfg->updr_off && s->status == ATP_RUNNING && HEAP_NEXT < heap_lim) {
      if (cnf_pure_elim_inputs(s) > 0u) {
        whole = 0u;
      }
    }
    if (s->status == ATP_RUNNING && vm == NULL && HEAP_NEXT < heap_lim) {
      cnf_unfold_definitions(s);
    }
  } else if (s->status == ATP_RUNNING && cfg->fde && vm == NULL && HEAP_NEXT < heap_lim) {
    cnf_unfold_definitions(s);
  }
  if (s->status == ATP_RUNNING && cfg->slsq > 0u &&
      (s->sq == NULL || !(cfg->sq_pos.on || cfg->sq_sine.on ||
                          cfg->sq_avatar.on || cfg->sq_theory.on || cfg->sq_ground_unit.on))) {
    cnf_arm_slsq(s, cfg->slsq);
  }
  // cnf_run with a wall guard and a heap guard: paramodulation storms
  // can flood the term arena (PUZ001+1 burned the whole 134M-cell
  // heap inside the step budget before ordered paramod landed).  The
  // bump pointer rolls back afterwards -- the pre-pass retains
  // nothing on the term heap (clause structs are malloc'd and freed).
  //
  // Wall: this pre-pass is the ONLY complete engine a non-Horn
  // problem gets (the or-lane equational encoding after it covers
  // just the unit-resulting fragment), and the call site gates on
  // non-Horn -- so it may spend up to 60% of the REMAINING --wall
  // rather than a token fixed slice.
  double wall_frac = cfg->share;
  if (wall_frac < g_fof_pp_min_frac) wall_frac = g_fof_pp_min_frac;
  // The guard is a WORK budget: the share of the wall left at the start,
  // spent on the work clock (cli_work_now), so the saturation stops at
  // the same step under any load -- its LRS reach estimate reads the
  // same clock.  The run's wall deadline stays the hard stop, between
  // steps and inside one.
  double wall_left = g_cli_wall_sec - (cli_wall_now() - g_cli_main_t0);
  if (g_fof_pp_search_sec > 0.0) {
    wall_left = fmin(wall_left, g_fof_pp_search_sec);
  }
  double wall_guard = wall_frac * wall_left;
  if (wall_guard < 0.0) wall_guard = 0.0;
  double t0 = cli_wall_now();
  double w0 = cli_work_now();
  if (g_fof_pp_setup_sec == 0.0) {
    g_fof_pp_setup_sec = t0 - g_fof_pp_enter;
  }
  // Arm the single-step self-abort so ONE long cnf_step (a giant backward-
  // subsumption sweep, a conclusion flood) trips ATP_ABORTED at the guard
  // instead of overrunning this between-steps poll (GEO340 burned 45s+ in
  // one step).  Disarmed after the loop so no later cnf caller inherits it.
  // No wall left: no step at all (a zero guard would leave it disarmed).
  const char *tripped = NULL;
  if (wall_left <= 0.0 || wall_guard <= 0.0) {
    tripped = "wall";
    s->status = ATP_ABORTED;
  }
  cnf_set_work_deadline(wall_guard);
  cnf_set_wall_deadline(wall_left);
  u32 lrs_next = 256u;
  int lftc = cfg->lftc_explicit ? cfg->lftc : -1;
  double lrs_setup = lftc >= 0 ? w0 - g_fof_pp_work_enter : 0.0;
  u32 first_update = 0u;
  FofLrsCtx lrs_ctx = { lftc, lrs_setup, w0, wall_guard, cfg->lrs_horizon, &first_update };
  if (s->lrs_on && s->lrs_joint == 2u && s->vgen != NULL) {
    s->lrs_est     = fof_lrs_pop_estimate;
    s->lrs_est_ctx = &lrs_ctx;
  }
  // The lemma exchange of a parallel portfolio; the equality-proxy encoding reads no plain
  // equation.
  if (g_ep_lab == 0u && g_lemma_log != NULL) {
    prepass_lemma_vpp(vm != NULL ? vm->v : NULL, vm != NULL ? vm->cls : NULL,
                      vm != NULL ? vm->ncl : 0, id2unit, id2ucap);
    lemma_share_begin(s, id2cnf, id2cap);
  }
  while (s->status == ATP_RUNNING) {
    if (cnf_step(s) != ATP_RUNNING) break;
    lemma_share_poll(s);
    if (cli_work_now() - w0 > wall_guard) { tripped = "work"; break; }
    if (cli_wall_now() - t0 > wall_left) { tripped = "wall"; break; }
    if (HEAP_NEXT > heap_lim) { tripped = "heap"; break; }
    // The watermark walk is O(passive), so sample every 256 steps.
    if (s->lrs_on && s->lrs_est == NULL && s->step >= lrs_next) {
      lrs_next = s->step + 256u;
      u32 reach;
      if (fof_lrs_estimate(lftc, lrs_setup, cli_work_now() - w0, wall_guard, cfg->lrs_horizon,
                           s->step, &reach)) {
        cnf_lrs_tick(s, reach);
        if (first_update == 0u) {
          first_update = s->step;
        }
      }
    }
  }
  lemma_share_stop();
  cnf_set_work_deadline(0.0);   // disarm: no other cnf caller inherits them
  cnf_set_wall_deadline(0.0);
  s->lrs_est     = NULL;
  s->lrs_est_ctx = NULL;
  // A single-step self-abort breaks the loop with ATP_ABORTED and no
  // tripped tag; label it by the bound that fired (already passed).
  if (tripped == NULL && s->status == ATP_ABORTED) {
    if (cli_work_now() - w0 > wall_guard) tripped = "work";
    else if (cli_wall_now() - t0 > wall_left) tripped = "wall";
  }
  thvm_kbo_set_persist(0u);   // restore the safe per-call default
  thvm_lpo_set_persist(0u);
  AtpStatus st = s->status;
  u32 steps = s->step;
  g_fof_pp_steps += steps;
  u32 nstore = s->n;
  u32 nguard = s->n_guards;
  u32 nrefut = s->n_refut;
  u32 nmodel = s->n_models;
  u32 nparked = s->n_parked;
  u32 nsplit = s->n_split;
  u32 nunk = s->n_sat_unknown;
  u32 ndropped = s->lrs_dropped;
  if (lftc >= 0 && getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "[LRS] %s lftc=%d first_update=%u steps=%u\n", cfg->name, lftc, first_update, s->step);
  }
  if (s->lrs_joint == 2u && getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "tptp clausal LRS %s: weight_only=%u retroactive=%u admission=%u vq=%u guards=%u\n",
            cfg->name, s->lrs_weight_only, s->lrs_retroactive, s->lrs_admission,
            s->vq_on, nguard);
  }
  if (s->lrs_retroactive && getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "tptp clausal LRS %s: retired=%u dropped=%u\n",
            cfg->name, s->lrs_retroactive_dropped, ndropped);
  }
  if ((s->lrs_joint || s->lrs_admission) && getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "tptp clausal LRS %s: admission=%u dropped=%u stored=%u\n",
            cfg->name, s->lrs_admission_dropped, ndropped, nstore);
  }
  if (cfg->cdcl_chrono && s->sat != NULL && getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "tptp cdcl %s chrono=%u conflicts=%llu chronological=%llu\n",
            cfg->name, (unsigned)s->sat->chrono, (unsigned long long)s->sat->conflicts,
            (unsigned long long)s->sat->chronos);
  }
  // Refutation under --proof: stash the full conversion-lineage +
  // resolution proof BEFORE the state (and its term-heap slice) dies.
  if ((st == ATP_PROVED || st == ATP_REFUTED) && g_cli_want_proof) {
    if (id2unit != NULL) {
      g_fof_vpp_prf.v = vm->v;
      g_fof_vpp_prf.cls = vm->cls;
      g_fof_vpp_prf.id2unit = id2unit;
      g_fof_vpp_prf.cap = id2ucap;
      g_fof_vpp_prf.intro_done = (u8 *)calloc((size_t)vm->v->nintro + 1u, 1u);
      g_fof_vpp_prf.src_done = (u8 *)calloc((size_t)vm->ncl + 1u, 1u);
      if (g_fof_vpp_prf.intro_done == NULL || g_fof_vpp_prf.src_done == NULL) {
        g_fof_vpp_prf.v = NULL;
      }
    }
    prepass_emit_proof(s, id2cnf, id2cap);
    free(g_fof_vpp_prf.intro_done);
    free(g_fof_vpp_prf.src_done);
    memset(&g_fof_vpp_prf, 0, sizeof g_fof_vpp_prf);
  }
  free(id2cnf);
  free(id2unit);
  fof_ep_end(ts_mark);
  // THVM_ATP_FOF_SAT_DEBUG=1: dump the live clause set (diagnosis of
  // spurious saturation -- a theorem must never reach QUEUE_EMPTY).
  {
    const char *dbg = getenv("THVM_ATP_FOF_SAT_DEBUG");
    if (dbg != NULL && dbg[0] != '0') {
      fprintf(stderr, "pre-pass clause store (n=%u):\n", s->n);
      for (u32 i = 0; i < s->n; i++) {
        if (s->clauses[i] == NULL) continue;
        fprintf(stderr, "  [w=%u%s] ", s->cweight[i],
                s->cpicked[i] ? " given" : "");
        cnf_print_clause_line(s, i, stderr);
      }
    }
  }
  int sat = st == ATP_QUEUE_EMPTY && fof_sat_claim(s, whole, steps, cli_wall_now() - t0);
  if (sat && cfg->emit_saturation) {
    fof_emit_saturation(s);
  }
  cnf_free(s);
  free(sine.predicates);
  fol_arith_order(NULL, 0u, 0u);
  free(kbo_w); free(kbo_p);
  HEAP_NEXT = heap_mark;
  if (st_out != NULL) *st_out = st;
  if (sat) {
    g_fol_skolem_next = sk_mark;
    return 2;
  }
  if (st == ATP_PROVED || st == ATP_REFUTED) {
    if (!g_embedded_active) {
      fprintf(stderr, "FindProof: FOF clausal %s: refuted in %u "
              "step(s), %.1fs", cfg->name, steps, cli_wall_now() - t0);
      if (nrefut > 0u)
        fprintf(stderr, " (avatar: %u guard(s), %u split(s), %u branch "
                "refutation(s), %u model move(s), %u guard solve(s) given "
                "up)", nguard, nsplit, nrefut, nmodel, nunk);
      fprintf(stderr, "\n");
    }
    return 1;
  }
  g_fol_skolem_next = sk_mark;
  if (!g_embedded_active) {
    if (tripped == NULL)
      tripped = (st == ATP_ABORTED) ? "steps" :
                (st == ATP_QUEUE_EMPTY) ? "saturated" : "engine";
    fprintf(stderr, "FindProof: FOF clausal %s: undecided "
            "(%u step(s), %u clause(s), %.1fs, %s-bounded, guard %.1fs",
            cfg->name, steps, nstore, cli_wall_now() - t0, tripped, wall_guard);
    if (nguard > 0u)
      fprintf(stderr, "; avatar %u guard(s), %u split(s), %u branch "
              "refutation(s), %u model move(s), %u parked, %u guard "
              "solve(s) given up", nguard, nsplit, nrefut, nmodel, nparked,
              nunk);
    if (ndropped > 0u)
      fprintf(stderr, "; lrs %u discarded", ndropped);
    fprintf(stderr, ")\n");
  } else if (getenv("THVM_TPTP_TRACE") != NULL) {
    if (tripped == NULL) {
      tripped = (st == ATP_ABORTED) ? "steps" : (st == ATP_QUEUE_EMPTY) ? "saturated" : "engine";
    }
    fprintf(stderr, "tptp lane %s: undecided, %u clause(s), %s-bounded\n",
            cfg->name, nstore, tripped);
  }
  return 0;
}

// --- Vampire's preprocessing (vampire_pp.c) --------------------------------
// The symbols it introduces (sP<n>, sF<n>) enter the reader's table; a
// later attempt in the same lane reuses the symbol, and a lane that gives
// up drops them (pc_sym_truncate).
static u32 fof_vpp_fresh(void *ctx, const char *name, u32 arity, u8 pred) {
  (void)ctx;
  (void)arity;
  (void)pred;
  u32 lab = pc_lookup(name);
  if (lab != PC_NOT_FOUND) {
    return pc_vpp_introduced(lab) ? lab : 0u;
  }
  lab = pc_intern(name);
  if (lab == PC_NOT_FOUND) {
    return ~0u;
  }
  pc_vpp_symbols[lab >> 6] |= 1ull << (lab & 63u);
  return lab;
}

// Vampire's protected and interpreted symbols: never pure, never defined.
static u8 fof_vpp_protect(void *ctx, u32 lab) {
  (void)ctx;
  return lab < PC_LAB_BASE || fol_arith_symbol(lab);
}

static u32 fof_vpp_eq_lab(void *ctx, u32 fun) {
  (void)ctx;
  return fof_tgt_eq_lab_for(fun);
}

static u8 *fof_vpp_candidates(const u8 *ccnj, int ncl, u8 ss, const u8 *guessed);
static int fof_vpp_sine_build(Vpp *v, FolClause **cls, const u8 *ccnj, const u8 *cand,
                              const u8 *mask, int ncl, const u8 *guessed,
                              const VppHooks *hooks, const VppCfg *cfg);

// Whether the pre-pass puts the axioms into the active set at once (the
// sos_mode of fof_clausal_prepass_body).
static u8 fof_vpp_sos_axioms(const FofPpCfg *cfg) {
  long sos = cfg->sos;
#ifndef THVM_TPTP_EMBEDDED
  if (getenv("THVM_FOL_SOS") != NULL) {
    sos = fof_env_long("THVM_FOL_SOS", 0);
  }
#endif
  return sos == FOF_SOS_ACTIVE_AXIOMS || sos == FOF_SOS_ACTIVE_ALL ? VPP_SOS_AXIOMS
       : sos == FOF_SOS_ACTIVE_THEORY || sos == FOF_SOS_ACTIVE_THEORY_ALL ? VPP_SOS_THEORY : VPP_SOS_OFF;
}

static u8 *fof_sos_units(FolClause **cls, int ncl);

static u8 *fof_hyp_marks(const u8 *ccnj, int ncl, const u8 *guessed, u8 affinity);

static u8 fof_vpp_formulas(int ncl);
static void fof_vpp_formula_numbers(Vpp *v, int ncl, u8 whole);
static void fof_vpp_theory(Vpp *v, int ncl);
static int fof_lane_build(Vpp *v, FolClause **cls, const u8 *ccnj, const u8 *cand, int ncl,
                          const VppHooks *hooks);

// The preprocessing on clauses runs where a lane asks for one of its steps,
// and for the clauses a lane made of the formulas itself.
static u8 fof_vpp_runs(const FofPpCfg *cfg, int ncl) {
  return vpp_active(&cfg->vpp) || (cfg->vorder == FOF_VORDER_INPUT && fof_vpp_formulas(ncl));
}

static int fof_clausal_prepass_marked(FolClause **cls, const u8 *ccnj, int ncl,
                                      const u8 *sine_keep, u32 budget,
                                      const FofPpCfg *cfg, AtpStatus *st_out, const u8 *guessed,
                                      u8 affinity) {
  if (!fof_vpp_runs(cfg, ncl)) {
    u8 *support = cfg->sos_units ? fof_sos_units(cls, ncl) : NULL;
    if (cfg->sos_units && support == NULL) {
      return 0;
    }
    int result = fof_clausal_prepass_body(cls, ccnj, ncl, sine_keep, budget, cfg,
                                           st_out, NULL, guessed, support);
    free(support);
    return result;
  }
  u8 *cand = fof_vpp_candidates(ccnj, ncl, cfg->vpp.ss, guessed);
  if (cand == NULL) {
    return 0;
  }
  // Vampire with updr never sees the halves of the definitions it cuts;
  // without updr it reads both halves, which together say what the
  // definition says.
  const u8 *pd_drop = cfg->vpp.updr ? fof_pd_mask(cls, ncl) : NULL;
  u8       *keep = NULL;
  if (pd_drop != NULL) {
    keep = (u8 *)malloc((size_t)ncl + 1u);
    if (keep == NULL) {
      free(cand);
      return 0;
    }
    for (int i = 0; i < ncl; i++) {
      keep[i] = (u8)((sine_keep == NULL || sine_keep[i]) && !pd_drop[i]);
    }
  }
  // Vampire's fde=all, the lane's definition unfolding, runs there.
  VppCfg vc = cfg->vpp;
  if (vc.fde == 0u && (cfg->unfold_defs || cfg->fde)) {
    vc.fde = 1u;
  }
  vc.bce = g_embedded_active ? cfg->bce : fof_env_long("THVM_FOL_BCE", cfg->bce) != 0;
  u64      heap_mark = HEAP_NEXT;
  VppHooks hooks = { fof_vpp_fresh, fof_vpp_protect, fof_vpp_eq_lab, NULL };
  Vpp      v;
  int      ok = fof_lane_build(&v, cls, ccnj, cand, ncl, &hooks);
  if (ok >= 0) {
    vc.ss = 0u;
  } else if (vc.ss && cfg->sine_cache != NULL && keep == NULL && sine_keep == NULL) {
    ok = vpp_sine_build(cfg->sine_cache, &v, cls, ccnj, cand, (u32)ncl, &hooks, &vc);
    vc.ss = 0u;
  } else {
    const u8 *mask = keep != NULL ? keep : sine_keep;
    int       built = vc.ss ? fof_vpp_sine_build(&v, cls, ccnj, cand, mask, ncl, guessed, &hooks, &vc) : -1;
    if (built >= 0) {
      ok = built;
      vc.ss = 0u;
    } else {
      ok = vpp_build(&v, cls, ccnj, cand, mask, ncl, &hooks);
    }
  }
  v.affinity = affinity;
  if (ok) {
    fof_vpp_theory(&v, ncl);
  }
  if (ok && cfg->vorder == FOF_VORDER_INPUT) {
    fof_vpp_formula_numbers(&v, ncl, (int)cfg->cnf - 1 == FOF_CNF_VAMPIRE_NEW);
    vpp_seat_sides(&v);
  }
  // For a cached selection start from the selected units. The cache
  // itself and the source clauses are shared by all runs of this worker.
  u32 state = cfg->shuffle;
  if (ok && state) {
    vpp_shuffle(&v, &state);
  }
  ok = ok && vpp_run(&v, &vc);
  if (ok && state) {
    vpp_shuffle(&v, &state);
  }
  free(cand);
  free(keep);
  FolClause **vcls = ok ? (FolClause **)malloc(sizeof(FolClause *) * (v.n + 1u)) : NULL;
  u8         *vccnj = ok ? (u8 *)malloc(v.n + 1u) : NULL;
  i32        *vsrc = ok ? (i32 *)malloc(sizeof(i32) * (v.n + 1u)) : NULL;
  u32        *vnum = ok ? (u32 *)malloc(sizeof(u32) * (v.n + 1u)) : NULL;
  int         r = 0;
  if (vcls != NULL && vccnj != NULL && vsrc != NULL && vnum != NULL &&
      vpp_order_for_engine(&v, fof_vpp_sos_axioms(cfg))) {
    if (cfg->vorder == FOF_VORDER_INPUT) {
      vpp_seat_sides(&v);
    }
    for (u32 i = 0; i < v.n; i++) {
      vcls[i] = v.u[i].c;
      vccnj[i] = v.u[i].role & 3u;
      vsrc[i] = v.u[i].changed ? -1 : v.u[i].src;
      vnum[i] = v.u[i].num;
    }
    if (!g_embedded_active) {
      fprintf(stderr, "FindProof: Vampire preprocessing: %d -> %u clause(s) (sine -%u, "
              "pure -%u, fde %u, ins %u, erd %u, gsp %u, tgt %u, blocked -%u, entry %u)\n", ncl, v.n,
              v.n_sine_out, v.n_pure, v.n_fde, v.n_ins, v.n_erd, v.n_gsp, v.n_tgt, v.n_bce,
              v.n_entry);
    } else if (cfg->vpp.gsp && getenv("THVM_TPTP_TRACE") != NULL) {
      fprintf(stderr, "tptp general splitting: %u split(s)\n", v.n_gsp);
    }
    u32 dropped = v.n_sine_out;
    for (int i = 0; sine_keep != NULL && i < ncl; i++) {
      dropped += sine_keep[i] == 0u;
    }
    FofVppMap vm = { vsrc, vnum, dropped, &v, cls, ncl, ccnj };
    r = fof_clausal_prepass_body(vcls, vccnj, (int)v.n, NULL, budget, cfg, st_out, &vm, guessed, NULL);
  }
  free(vcls);
  free(vccnj);
  free(vsrc);
  free(vnum);
  vpp_free(&v);
  HEAP_NEXT = heap_mark;
  return r;
}

static int fof_clausal_prepass_once(FolClause **cls, const u8 *ccnj, int ncl,
                                    const u8 *sine_keep, u32 budget,
                                    const FofPpCfg *cfg, AtpStatus *st_out, const u8 *guessed) {
  u8  levels = cfg->vorder == FOF_VORDER_INPUT && fof_vpp_runs(cfg, ncl);
  u8 *marks = cfg->hyp_assume ? fof_hyp_marks(ccnj, ncl, guessed, levels) : NULL;
  int r = fof_clausal_prepass_marked(cls, marks != NULL ? marks : ccnj, ncl, sine_keep, budget,
                                     cfg, st_out, guessed, marks != NULL && levels);
  free(marks);
  return r;
}

// --- one-element-model satisfiability gate --------------------------------
// A clause set satisfiable in the ONE-ELEMENT interpretation is
// satisfiable, full stop -- no lane may claim a refutation.  In that
// interpretation every equality atom is TRUE (both sides denote the
// single element): a positive equality literal satisfies its clause
// outright, a negative one is false and drops; what remains is boolean
// satisfiability over the PREDICATE symbols (each collapses to one
// truth value).  This is exactly the model the eq/true/false
// equational encoding cannot see -- the encoding is faithful only
// where true != false, so a collapse-satisfiable input (CAT015-3:
// `X = Y | there_exists(X) | there_exists(Y)` against
// `~there_exists(Z)`) lets the or-tables derive a spurious refutation
// (caught by the 2026-07-19 full-library soundness sweep).  Deciding
// here, BEFORE any lane runs, is sound for every lane at once, and
// costs a tiny DPLL: the sets are minute after equality filtering.
// Budgeted; budget exhaustion returns "not shown satisfiable" (lanes
// proceed) -- the guard must never block real proving on a timeout.
// The search is DPLL with unit propagation over literal-occurrence
// lists: the knowledge-base FOF sets (10k-100k clauses) are Horn-heavy,
// where propagation alone decides, and the old per-node rescan of every
// clause was quadratic there (it only ever ran below a 4096-predicate
// cap).  Any complete procedure returns the same verdict; the budget
// (decisions plus literal visits) only bounds when it may give up.
// $true / $false literals take their fixed value (the clausifier keeps
// them as atoms; read as free predicates, `p => $false` plus `p` came
// out "satisfiable").  A bare-variable or connective atom is a
// clausification the model cannot read: no verdict (pass B gives up on
// those shapes anyway).  On success the assignment is kept in
// g_oe_key / g_oe_val for fof_one_elt_claim.
static u64         *g_oe_key = NULL;   // predicate label of each gate variable
static signed char *g_oe_val = NULL;   // its value; -1: left open (no clause reached the search)
static int          g_oe_nvar = 0;

// DPLL over the gate's clauses: 1 satisfiable (the full assignment in
// model[0..nvar)), 0 unsatisfiable, -1 budget spent.
static int fof_one_elt_solve(int nvar, int ncl, const int *cl_off,
                             const int *cl_len, const int *lv, const int *lp,
                             signed char *model) {
  int nlit = (ncl > 0) ? cl_off[ncl - 1] + cl_len[ncl - 1] : 0;
  int *occ_start = (int *)calloc((size_t)nvar + 1u, sizeof(int));
  int *occ = (int *)malloc(((size_t)nlit + 1u) * sizeof(int));
  int *lit_cl = (int *)malloc(((size_t)nlit + 1u) * sizeof(int));
  int *nsat = (int *)calloc((size_t)ncl + 1u, sizeof(int));
  int *nfalse = (int *)calloc((size_t)ncl + 1u, sizeof(int));
  signed char *asg = (signed char *)malloc((size_t)nvar + 1u);
  int *trail = (int *)malloc(((size_t)nvar + 1u) * sizeof(int));
  int *dec_pos = (int *)malloc(((size_t)nvar + 1u) * sizeof(int));  // trail index of each decision
  signed char *dec_flipped = (signed char *)malloc((size_t)nvar + 1u);
  // Between two decisions a clause turns unit at most once: the queue
  // never holds more than one entry per clause plus the decision.
  int *queue = (int *)malloc(((size_t)ncl + (size_t)nvar + 2u) * sizeof(int));
  if (occ_start == NULL || occ == NULL || lit_cl == NULL || nsat == NULL ||
      nfalse == NULL || asg == NULL || trail == NULL || dec_pos == NULL ||
      dec_flipped == NULL || queue == NULL) tp_giveup("OOM in FOF front-end");
  for (int c = 0; c < ncl; c++)
    for (int k = 0; k < cl_len[c]; k++) {
      lit_cl[cl_off[c] + k] = c;
      occ_start[lv[cl_off[c] + k] + 1]++;
    }
  for (int v = 0; v < nvar; v++) occ_start[v + 1] += occ_start[v];
  {
    int *fill = (int *)malloc(((size_t)nvar + 1u) * sizeof(int));
    if (fill == NULL) tp_giveup("OOM in FOF front-end");
    memcpy(fill, occ_start, ((size_t)nvar + 1u) * sizeof(int));
    for (int li = 0; li < nlit; li++) occ[fill[lv[li]]++] = li;
    free(fill);
  }
  memset(asg, -1, (size_t)nvar + 1u);
  int ntrail = 0, ndec = 0, qh = 0, qt = 0, next_var = 0, verdict = -1;
  long work = 0, decisions = 0;
  int late = 0;   // the wall passed: stop as at the budget (no verdict)
  const long work_cap = 400000000L, dec_cap = 1000000L;
  // Unit clauses seed the queue (a literal is queued as var*2+value).
  for (int c = 0; c < ncl; c++)
    if (cl_len[c] == 1) queue[qt++] = lv[cl_off[c]] * 2 + lp[cl_off[c]];
  for (;;) {
    // Propagate the queue; a conflict sets `conflict`.
    int conflict = 0;
    while (qh < qt && !conflict) {
      int v = queue[qh] >> 1, val = queue[qh] & 1;
      qh++;
      if (asg[v] >= 0) { if (asg[v] != val) conflict = 1; continue; }
      asg[v] = (signed char)val;
      trail[ntrail++] = v;
      // Every occurrence is counted even past a conflict: the undo on
      // backtrack reverses all of them.
      for (int o = occ_start[v]; o < occ_start[v + 1]; o++) {
        int li = occ[o], c = lit_cl[li];
        work++;
        if ((work & 0xFFFFF) == 0 && cli_fe_late()) late = 1;
        if (lp[li] == val) { nsat[c]++; continue; }
        nfalse[c]++;
        if (nsat[c] > 0 || conflict) continue;
        if (nfalse[c] == cl_len[c]) { conflict = 1; continue; }
        if (nfalse[c] == cl_len[c] - 1) {
          for (int k = 0; k < cl_len[c]; k++) {
            int lk = cl_off[c] + k;
            work++;
            if (asg[lv[lk]] < 0) { queue[qt++] = lv[lk] * 2 + lp[lk]; break; }
          }
        }
      }
    }
    if (work > work_cap || decisions > dec_cap || late) break;   // unknown
    if (conflict) {
      // Backtrack to the latest decision whose other value is untried.
      int resumed = 0;
      while (ndec > 0 && !resumed) {
        int d = ndec - 1;
        int dv = trail[dec_pos[d]];
        int dval = asg[dv];
        while (ntrail > dec_pos[d]) {          // undo down to the decision
          int u = trail[--ntrail];
          int uval = asg[u];
          for (int o = occ_start[u]; o < occ_start[u + 1]; o++) {
            int li = occ[o], c = lit_cl[li];
            if (lp[li] == uval) nsat[c]--; else nfalse[c]--;
          }
          asg[u] = -1;
        }
        qh = qt = 0;
        if (!dec_flipped[d]) {
          dec_flipped[d] = 1;
          queue[qt++] = dv * 2 + (1 - dval);
          resumed = 1;
        } else {
          ndec--;
        }
      }
      if (!resumed) { verdict = 0; break; }       // refuted at level 0
      next_var = 0;
      continue;
    }
    while (next_var < nvar && asg[next_var] >= 0) { next_var++; work++; }
    if (next_var >= nvar) { verdict = 1; break; }  // every variable set
    decisions++;
    dec_pos[ndec] = ntrail;
    dec_flipped[ndec] = 0;
    ndec++;
    qh = qt = 0;
    queue[qt++] = next_var * 2 + 0;
  }
  if (verdict == 1) memcpy(model, asg, (size_t)nvar);
  free(occ_start); free(occ); free(lit_cl); free(nsat); free(nfalse);
  free(asg); free(trail); free(dec_pos); free(dec_flipped); free(queue);
  return verdict;
}

// 1 is a model, 0 rules one out, and -1 is an inconclusive search.
static int fof_one_elt_sat(FolClause **cls, int ncl) {
  // Tables sized by the input (a fixed 4096-predicate / 65536-literal
  // table returned "not shown satisfiable" past it -- the gate then
  // silently skipped the big problems); predicate keys hashed.
  size_t lit_cap = 1024, cls_cap = (size_t)ncl + 1;
  int *cl_off = (int *)malloc(cls_cap * sizeof(int));
  int *cl_len = (int *)malloc(cls_cap * sizeof(int));
  int *lv = (int *)malloc(lit_cap * sizeof(int));
  int *lp = (int *)malloc(lit_cap * sizeof(int));
  u32 hcap = 1024u;
  u64 *hkey = (u64 *)malloc(hcap * sizeof(u64));
  int *hvar = (int *)malloc(hcap * sizeof(int));
  if (cl_off == NULL || cl_len == NULL || lv == NULL || lp == NULL ||
      hkey == NULL || hvar == NULL) tp_giveup("OOM in FOF front-end");
  for (u32 h = 0; h < hcap; h++) hvar[h] = -1;
  int nvar = 0, nlit = 0, nout = 0, verdict = -1;
  g_oe_nvar = 0;
  for (int i = 0; i < ncl && verdict < 0; i++) {
    const FolClause *c = cls[i];
    if (c == NULL) continue;
    int off = nlit, len = 0, sat = 0;
    for (u32 j = 0; j < c->n_lits && !sat; j++) {
      Term a = c->lits[j].atom;
      int pos = (c->lits[j].sign == 0u);
      if (term_tag(a) != TAG_CTR) { verdict = 0; break; }   // no verdict
      if (fol_atom_is_eq(a)) {
        if (pos) sat = 1;                      // positive eq: true
        continue;                              // negative eq: drops
      }
      u32 lab = term_ext(a);
      if (lab == PC_LAB_TRUE || lab == PC_LAB_FALSE) {
        if (pos == (lab == PC_LAB_TRUE)) sat = 1;
        continue;
      }
      if (fol_is_connective(lab)) { verdict = 0; break; }  // no verdict
      u64 key = (u64)lab;
      if (2u * (u32)(nvar + 1) > hcap) {
        u32 ncap = 2u * hcap;
        u64 *nk = (u64 *)malloc(ncap * sizeof(u64));
        int *nv = (int *)malloc(ncap * sizeof(int));
        if (nk == NULL || nv == NULL) tp_giveup("OOM in FOF front-end");
        for (u32 h = 0; h < ncap; h++) nv[h] = -1;
        for (u32 h = 0; h < hcap; h++) {
          if (hvar[h] < 0) continue;
          u32 sl = (u32)((hkey[h] * 0x9E3779B97F4A7C15ull) >> 32) & (ncap - 1u);
          while (nv[sl] >= 0) sl = (sl + 1u) & (ncap - 1u);
          nk[sl] = hkey[h];
          nv[sl] = hvar[h];
        }
        free(hkey); free(hvar);
        hkey = nk; hvar = nv; hcap = ncap;
      }
      u32 sl = (u32)((key * 0x9E3779B97F4A7C15ull) >> 32) & (hcap - 1u);
      while (hvar[sl] >= 0 && hkey[sl] != key) sl = (sl + 1u) & (hcap - 1u);
      if (hvar[sl] < 0) { hkey[sl] = key; hvar[sl] = nvar++; }
      if ((size_t)nlit >= lit_cap) {
        lit_cap *= 2;
        lv = (int *)realloc(lv, lit_cap * sizeof(int));
        lp = (int *)realloc(lp, lit_cap * sizeof(int));
        if (lv == NULL || lp == NULL) tp_giveup("OOM in FOF front-end");
      }
      lv[nlit] = hvar[sl]; lp[nlit] = pos;
      nlit++; len++;
    }
    if (verdict >= 0) break;
    if (sat) { nlit = off; continue; }
    if (len == 0) verdict = 0;   // clause false in the one-element model
    else { cl_off[nout] = off; cl_len[nout] = len; nout++; }
  }
  signed char *model = NULL;
  if (verdict < 0) {
    model = (signed char *)malloc((size_t)nvar + 1u);
    if (model == NULL) tp_giveup("OOM in FOF front-end");
    memset(model, -1, (size_t)nvar + 1u);
    if (nout == 0) {
      verdict = 1;
    } else {
      verdict = fof_one_elt_solve(nvar, nout, cl_off, cl_len, lv, lp, model);
    }
  }
  if (verdict == 1) {
    // The assignment for fof_one_elt_claim: variable hvar[h] is the
    // predicate label hkey[h].
    u64 *keys = (u64 *)malloc(((size_t)nvar + 1u) * sizeof(u64));
    if (keys == NULL) tp_giveup("OOM in FOF front-end");
    for (u32 h = 0; h < hcap; h++)
      if (hvar[h] >= 0) keys[hvar[h]] = hkey[h];
    free(g_oe_key); free(g_oe_val);
    g_oe_key = keys;
    g_oe_val = model;
    g_oe_nvar = nvar;
    model = NULL;
  }
  free(model);
  free(cl_off); free(cl_len); free(lv); free(lp); free(hkey); free(hvar);
  return verdict;
}

// --- one-element model: the Satisfiable / CounterSatisfiable answer ------
// SOUNDNESS.  In a one-element domain {e} every term denotes e, so an
// atom p(t..) reads one truth bit per predicate symbol, s = t is true,
// and a quantifier is its body.  The gate's clause set comes from NNF
// (equivalence), Skolemization, Tseitin definitions aux <-> G and the
// chunking of a clause wider than FOL_WIDE_LITS (named pieces and
// components: resolving on the names gives the clause back) -- a model
// of the result, restricted to the input signature, is a model of the
// input; in {e} every Skolem function maps to e -- and naive
// distribution (equivalence).  So its assignment, restricted to the
// problem's predicates, is a model of the problem.  The claim does not
// rest on that argument alone: an allocation failure in the clausifier
// drops a clause while the record's others survive (so did a clause wider
// than FOL_WIDE_LITS before the extractor chunked it: the gate then read
// the Theorems LCL662+1.010 and LCL668+1.015 as satisfiable), so every
// ORIGINAL record formula -- as parsed, universally closed, the
// conjecture negated -- is re-evaluated under the assignment (predicates
// the search left open read false) and one false formula withdraws the
// claim.  Input shapes that read differently from the TPTP semantics
// withdraw it too: numbers and distinct objects (interpreted as distinct
// values; the unquoting pass renames the non-identifier ones to fresh
// constants, and the rename table still names them), $-symbols, a name
// used at two arities or as both predicate and function, a stand-in
// spelled as a quoted lower word (the unquoting pass strips those
// quotes: 'w' IS w), records the scanner does not read (typed records,
// unexpanded nested include(), a comment preprocessing left), and roles
// outside the axiom/conjecture family.  Output: Vampire's FiniteModel
// form (tff declarations, finite_domain, one definition per symbol),
// every input symbol in the problem's own spelling.
typedef struct {
  Term formula;
  int  clause_end;
  int  provenance;
  u8   seed;
  u8   in_main;
  u8   vampire_axiom;   // Vampire reads the role as an axiom (Parse/TPTP.cpp:1298-1307), a SInE candidate
  u8   hypothesis;
  u8   assumption;       // hypothesis, theorem or lemma (Vampire Parse/TPTP.cpp)
  u8   theory_axiom;     // record generated by the typed theory translation
  u32  tag_label;        // fresh unary tag defined by this record, or zero
  u8   is_conj;          // the conjecture, negated in formula
  u8   conj_mark;        // the goal mark of its clauses
} FofInputRecord;

// Read the tag from trusted erasure definitions while the parsed formula
// is available. The typed reader may have freed its arena without --proof.
static u32 fof_tag_definition(Term f, const char *intro) {
  static const char prefix[] = "introduced(definition, [new_symbols(definition, [";
  if (intro == NULL || strncmp(intro, prefix, sizeof prefix - 1u) != 0) {
    return 0u;
  }
  while (term_tag(f) == TAG_CTR && (term_ext(f) == FOL_LAB_ALL || term_ext(f) == FOL_LAB_EX)) {
    f = term_ctr_at(f, 1u);
  }
  if (term_tag(f) != TAG_CTR || term_ext(f) != FOL_LAB_EQ) {
    return 0u;
  }
  Term lhs = term_ctr_at(f, 0u);
  if (term_tag(lhs) != TAG_CTR || term_ctr_n(lhs) != 1u) {
    return 0u;
  }
  return term_ext(lhs);
}

static FofInputRecord *g_oe_form = NULL;

static int g_ta_as_written;

static int fof_vampire_axiom(u32 i) {
  return g_oe_form[i].theory_axiom && g_ta_as_written;
}

// Vampire selects among its theory axioms as among the input's.
static int fof_sine_generated(u32 i) {
  return g_oe_form[i].tag_label || (g_oe_form[i].theory_axiom && !g_ta_as_written);
}

static u8   *g_oe_nmdef = NULL;   // clause-indexed naming definition flags, 1 and 2 in turn
static int   g_oe_nform = 0;
static int   g_oe_cap = 0;
static int   g_oe_role_bad = 0;    // a role outside the axiom/conjecture family

// The SInE candidates of Vampire's preprocessing: Vampire's axioms
// (ss=axioms) or the included records (ss=included), read off the
// records when they index the clauses.  Under goal guessing (gtg) the
// assumptions are candidates too and the guessed goals are not
// (Shell/SineUtils.cpp:392-393).
// The goal marks with the clauses of hypothesis records marked 2, as the
// reader marks them under THVM_FOL_HYP_GOAL=0, but those goal guessing
// took for goals (Vampire guesses after reading, Shell/Preprocess.cpp:128,
// over every unit, GoalGuessing.cpp:62-87). NULL without the records.
static u8 *fof_hyp_marks(const u8 *ccnj, int ncl, const u8 *guessed, u8 affinity) {
  if (g_oe_nform <= 0 || g_oe_form[g_oe_nform - 1].clause_end != ncl) {
    return NULL;
  }
  u8 *marks = (u8 *)malloc((size_t)ncl + 1u);
  if (marks == NULL) {
    return NULL;
  }
  memcpy(marks, ccnj, (size_t)ncl);
  for (int r = 0, start = 0; r < g_oe_nform; r++) {
    u8 demote = g_oe_form[r].hypothesis && (guessed == NULL || !guessed[r]);
    u8 near = affinity && g_oe_form[r].vampire_axiom && g_oe_form[r].in_main;
    for (int c = start; (demote || near) && c < g_oe_form[r].clause_end; c++) {
      if (marks[c] == 1u && demote) {
        marks[c] = 2u;
      } else if (marks[c] == 0u && near) {
        marks[c] = VPP_MAIN_AXIOM;
      }
    }
    start = g_oe_form[r].clause_end;
  }
  return marks;
}

// SInE selects among the units whose goal affinity is below its threshold
// (Shell/SineUtils.cpp), ssat=assumption or, for ss == 2, ssat=axiom: the
// axioms, or only the included ones.  A guessed goal is no axiom any more.
static u8 fof_vpp_record_candidate(int r, u8 ss, const u8 *guessed) {
  const FofInputRecord *record = &g_oe_form[r];
  if (!record->vampire_axiom || (guessed != NULL && guessed[r])) {
    return 0u;
  }
  return (u8)(ss != 2u || !record->in_main);
}

static u8 *fof_vpp_candidates(const u8 *ccnj, int ncl, u8 ss, const u8 *guessed) {
  u8 *cand = (u8 *)calloc((size_t)ncl + 1u, 1u);
  if (cand == NULL) {
    return NULL;
  }
  if (g_oe_nform > 0 && g_oe_form[g_oe_nform - 1].clause_end == ncl) {
    for (int r = 0, start = 0; r < g_oe_nform; r++) {
      u8 axiom = fof_vpp_record_candidate(r, ss, guessed);
      for (int c = start; c < g_oe_form[r].clause_end; c++) {
        cand[c] = axiom;
      }
      start = g_oe_form[r].clause_end;
    }
  } else {
    for (int c = 0; c < ncl; c++) {
      cand[c] = ss == 2u ? 0u : (u8)(ccnj[c] == 0u);
    }
  }
  return cand;
}

static u8 fof_vpp_parsed(int r) {
  int prov = g_oe_form[r].provenance;
  return (u8)(prov >= 0 && g_prov_rec[prov].src_cnf != 0);
}

// Whether a clause of the input comes from a formula, with the map at hand.
static u8 fof_vpp_formulas(int ncl) {
  if (g_oe_nform > 0 && g_oe_form[g_oe_nform - 1].clause_end == ncl) {
    for (int r = 0; r < g_oe_nform; r++) {
      if (!fof_vpp_parsed(r)) {
        return 1u;
      }
    }
  }
  return 0u;
}

// The units that are theory clauses of the typed translation.
static void fof_vpp_theory(Vpp *v, int ncl) {
  u8 *source = g_cli_tfa ? fof_formula_theory_sources(ncl) : NULL;
  for (u32 i = 0u; source != NULL && i < v->n; i++) {
    v->u[i].theory = v->u[i].src >= 0 && source[v->u[i].src];
  }
  free(source);
}

static int fof_vpp_later_source(const void *a, const void *b) {
  i32 x = (*(VppUnit *const *)a)->src, y = (*(VppUnit *const *)b)->src;
  return (x < y) - (x > y);
}

// Vampire makes its theory clauses before any formula is clausified, each
// in front of the ones before it: the last in the input is the first made.
static u32 fof_vpp_theory_numbers(Vpp *v, u32 next) {
  VppUnit **made = (VppUnit **)malloc(sizeof(VppUnit *) * ((size_t)v->n + 1u));
  u32       n = 0u;
  for (u32 i = 0u; made != NULL && i < v->n; i++) {
    if (v->u[i].theory) {
      made[n++] = &v->u[i];
    }
  }
  if (n > 1u) {
    qsort(made, n, sizeof *made, fof_vpp_later_source);
  }
  for (u32 i = 0u; i < n; i++) {
    made[i]->num = next++;
  }
  free(made);
  return next;
}

// Vampire numbers a formula's clauses, and a naming definition's, as CNF::clausify makes them, after every
// parsed unit, and its unit list holds them in the opposite order
// (Shell/Preprocess.cpp, clausify, pops them off a stack).  The clausifier
// here emits the list order, so the numbers run backwards inside a formula.
// NewCNF makes a formula's clauses and its names' in one go (whole).
static void fof_vpp_formula_numbers(Vpp *v, int ncl, u8 whole) {
  if (!fof_vpp_formulas(ncl)) {
    return;
  }
  u32 *form = (u32 *)malloc(sizeof(u32) * ((size_t)ncl + 1u));
  if (form == NULL) {
    return;
  }
  for (int r = 0, c = 0; r < g_oe_nform; r++) {
    u8 parsed = fof_vpp_parsed(r);
    for (; c < g_oe_form[r].clause_end; c++) {
      form[c] = parsed || g_oe_form[r].theory_axiom ? 0u
              : 4u * ((u32)r + 1u) + (g_oe_nmdef != NULL && !whole ? g_oe_nmdef[c] : 0u);
    }
  }
  u32 next = fof_vpp_theory_numbers(v, (u32)ncl + 1u);
  for (u32 i = 0u, end; i < v->n; i = end) {
    u32 r = form[v->u[i].src];
    end = i + 1u;
    if (r == 0u) {
      continue;
    }
    while (end < v->n && form[v->u[end].src] == r) {
      end++;
    }
    for (u32 k = end; k > i; k--) {
      v->u[k - 1u].num = next++;
    }
  }
  v->num_next = next;
  free(form);
}

// The atoms of a formula, in reading order. $true and $false are none: they
// name no symbol (SineUtils.cpp:206-208).
static int fof_formula_atoms(Term t, FolLit **lits, u32 *n, u32 *cap, u32 depth) {
  if (term_tag(t) != TAG_CTR || term_ext(t) == PC_LAB_TRUE || term_ext(t) == PC_LAB_FALSE) {
    return 1;
  }
  if (depth > 512u) {
    return 0;
  }
  if (!fol_is_connective(term_ext(t))) {
    if (*n == *cap) {
      u32     ncap = *cap != 0u ? 2u * *cap : 1024u;
      FolLit *grown = (FolLit *)realloc(*lits, sizeof(FolLit) * (size_t)ncap);
      if (grown == NULL) {
        return 0;
      }
      *lits = grown;
      *cap = ncap;
    }
    (*lits)[(*n)++] = (FolLit){.atom = t};
    return 1;
  }
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    if (!fof_formula_atoms(term_ctr_at(t, i), lits, n, cap, depth + 1u)) {
      return 0;
    }
  }
  return 1;
}

// SInE reads the input formulas, before clausification (Vampire
// Shell/Preprocess.cpp): a symbol's generality counts the formulas that hold
// it, and no Skolem symbol exists yet. Each formula is one unit, its atoms.
// taken[] gets the formulas SInE takes, in that order. Their number, or -1.
static int fof_vpp_formula_select(const VppCfg *cfg, const u8 *guessed, u32 *taken) {
  u32        count = (u32)g_oe_nform, n = 0u, cap = 0u;
  FolLit    *lits = NULL;
  FolClause *unit = (FolClause *)calloc((size_t)count + 1u, sizeof(FolClause));
  FolClause **units = (FolClause **)malloc(sizeof(FolClause *) * ((size_t)count + 1u));
  u32       *from = (u32 *)calloc((size_t)count + 1u, sizeof(u32));
  u8        *cand = (u8 *)malloc((size_t)count + 1u);
  u8        *sel = (u8 *)calloc((size_t)count + 1u, 1u);
  Vpp          numbers = {0};
  VppSineIndex index = {0};
  int          no = -1;
  if (unit == NULL || units == NULL || from == NULL || cand == NULL || sel == NULL) {
    goto done;
  }
  vpp_number_start(&numbers);
  for (u32 r = 0u; r < count; r++) {
    if (((r & 255u) == 0u && cli_fe_late()) ||
        (!fof_sine_generated(r) && !fof_formula_atoms(g_oe_form[r].formula, &lits, &n, &cap, 0u))) {
      goto done;
    }
    from[r + 1u] = n;
  }
  for (u32 r = 0u; r < count; r++) {
    unit[r] = (FolClause){.lits = lits != NULL ? lits + from[r] : NULL, .n_lits = from[r + 1u] - from[r]};
    units[r] = &unit[r];
    cand[r] = fof_vpp_record_candidate((int)r, cfg->ss, guessed);
    vpp_number_clause(&numbers, units[r]);
  }
  if (!vpp_sine_index(&index, &numbers, units, count)) {
    goto done;
  }
  no = vpp_sine_select(&index, NULL, cand, cfg, taken, sel);
done:
  vpp_sine_release(&index);
  vpp_free(&numbers);
  free(sel);
  free(cand);
  free(from);
  free(units);
  free(unit);
  free(lits);
  return no;
}

// *order gets the clauses of the formulas SInE keeps, formula by formula, and
// fresh[] marks the clauses that come from a formula. Their number, or -1.
static int fof_vpp_formula_sine(const VppCfg *cfg, const u8 *guessed, u32 *order, u8 *fresh) {
  u32 *taken = (u32 *)malloc(sizeof(u32) * ((size_t)g_oe_nform + 1u));
  int  no = taken != NULL ? fof_vpp_formula_select(cfg, guessed, taken) : -1;
  int  kept = no < 0 ? -1 : 0;
  for (int k = 0; k < no; k++) {
    u32 r = taken[k];
    u8  parsed = fof_vpp_parsed((int)r);
    for (int c = r != 0u ? g_oe_form[r - 1u].clause_end : 0; c < g_oe_form[r].clause_end; c++) {
      fresh[c] = (u8)!parsed;
      order[kept++] = (u32)c;
    }
  }
  free(taken);
  return kept;
}

// vpp_build from SInE's choice among the input formulas, limited to the
// clauses of mask when given. -1 when the formulas cannot be read (no map
// from clauses to formulas, or one nested too deep): count the clauses then.
static int fof_vpp_sine_build(Vpp *v, FolClause **cls, const u8 *ccnj, const u8 *cand,
                              const u8 *mask, int ncl, const u8 *guessed,
                              const VppHooks *hooks, const VppCfg *cfg) {
  if (g_oe_nform <= 0 || g_oe_form[g_oe_nform - 1].clause_end != ncl) {
    return -1;
  }
  memset(v, 0, sizeof *v);
  u32 *order = (u32 *)malloc(sizeof(u32) * ((size_t)ncl + 1u));
  u8  *fresh = (u8 *)calloc((size_t)ncl + 1u, 1u);
  int  taken = order != NULL && fresh != NULL
                 ? fof_vpp_formula_sine(cfg, guessed, order, fresh) : -1;
  int  n_order = 0;
  for (int k = 0; k < taken; k++) {
    if (mask == NULL || mask[order[k]]) {
      order[n_order++] = order[k];
    }
  }
  int ok = taken < 0 ? -1 : vpp_build_ordered(v, cls, ccnj, cand, fresh, order, n_order, ncl, hooks);
  if (ok > 0) {
    v->n_sine_out = (u32)(ncl - taken);
  }
  free(order);
  free(fresh);
  return ok;
}

static int fof_oe_role_ok(const char *role) {
  static const char *ok[] = {
    "axiom", "hypothesis", "definition", "assumption", "lemma", "theorem",
    "corollary", "conjecture", "negated_conjecture", "plain", NULL };
  for (int i = 0; ok[i] != NULL; i++) {
    if (strcmp(role, ok[i]) == 0) return 1;
  }
  return 0;
}

// Truth of an original formula: 1 / 0, -1 when it cannot be read.
// Post-order over explicit stacks (the formula as parsed, any depth).
typedef struct { Term f; u32 lab; u8 join; } FofOeTask;
static FofOeTask *g_oe_task = NULL;
static u32        g_oe_task_cap = 0u;
static int       *g_oe_vals = NULL;
static u32        g_oe_vals_cap = 0u;

static int fof_oe_eval(Term f, const signed char *pval) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_oe_task, g_oe_task_cap, nt);
  g_oe_task[nt++] = (FofOeTask){ f, 0u, 0u };
  while (nt > 0u) {
    FofOeTask k = g_oe_task[--nt];
    int r;
    if (k.join) {
      if (k.lab == FOL_LAB_NOT) {
        int a = g_oe_vals[--nv];
        r = (a < 0) ? -1 : !a;
      } else {
        int b = g_oe_vals[--nv];
        int a = g_oe_vals[--nv];
        if (a < 0 || b < 0) {
          r = -1;
        } else if (k.lab == FOL_LAB_AND) {
          r = a && b;
        } else if (k.lab == FOL_LAB_OR) {
          r = a || b;
        } else if (k.lab == FOL_LAB_IMP) {
          r = !a || b;
        } else {
          r = (a == b);
        }
      }
    } else if (term_tag(k.f) != TAG_CTR) {
      r = -1;
    } else {
      u32 lab = term_ext(k.f);
      switch (lab) {
        case FOL_LAB_NOT:
        case FOL_LAB_AND: case FOL_LAB_OR: case FOL_LAB_IMP: case FOL_LAB_IFF:
          FOL_RESERVE(g_oe_task, g_oe_task_cap, nt + 2u);
          g_oe_task[nt++] = (FofOeTask){ 0, lab, 1u };
          if (lab != FOL_LAB_NOT) {
            g_oe_task[nt++] = (FofOeTask){ term_ctr_at(k.f, 1u), 0u, 0u };
          }
          g_oe_task[nt++] = (FofOeTask){ term_ctr_at(k.f, 0u), 0u, 0u };
          continue;
        case FOL_LAB_ALL: case FOL_LAB_EX:
          g_oe_task[nt++] = (FofOeTask){ term_ctr_at(k.f, 1u), 0u, 0u };
          continue;
        case PC_LAB_TRUE:  r = (term_ctr_n(k.f) == 0u) ? 1 : -1; break;
        case PC_LAB_FALSE: r = (term_ctr_n(k.f) == 0u) ? 0 : -1; break;
        case PC_LAB_EQ:    r = (term_ctr_n(k.f) == 2u) ? 1 : -1; break;
        default: {
          if (fol_label_is_eq(lab)) {
            r = (term_ctr_n(k.f) == 2u) ? 1 : -1;
            break;
          }
          int ix = pc_ix_of(lab);
          r = (ix < 0) ? -1 : pval[ix];
          break;
        }
      }
    }
    FOL_RESERVE(g_oe_vals, g_oe_vals_cap, nv);
    g_oe_vals[nv++] = r;
  }
  return g_oe_vals[0];
}

// Signature of the original formulas: kind 1 = predicate, 2 = function.
// 0 on a shape the model cannot print (clash, non-symbol subterm).
static int fof_oe_note(u32 lab, u8 kind, u32 arity, u8 *skind, u32 *sarity) {
  int i = pc_ix_of(lab);
  if (i < 0) return 0;
  if (skind[i] == 0u) { skind[i] = kind; sarity[i] = arity; return 1; }
  return skind[i] == kind && sarity[i] == arity;
}

// One walk over formula and term positions (explicit stack, any depth),
// stopping at the first shape it cannot print.
typedef struct { Term t; u8 is_term; } FofSigItem;
static FofSigItem *g_oe_sig = NULL;
static u32         g_oe_sig_cap = 0u;

static int fof_oe_sig_form(Term f, u8 *skind, u32 *sarity) {
  u32 n = 0u;
  FOL_RESERVE(g_oe_sig, g_oe_sig_cap, n);
  g_oe_sig[n++] = (FofSigItem){ f, 0u };
  while (n > 0u) {
    FofSigItem it = g_oe_sig[--n];
    Term x = it.t;
    if (it.is_term && term_tag(x) == TAG_FVR) {
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      return 0;
    }
    u32 lab = term_ext(x);
    u32 nk = term_ctr_n(x);
    u8 kids_are_terms = 1u;
    u32 first = 0u;
    if (it.is_term) {
      if (!fof_oe_note(lab, 2u, nk, skind, sarity)) {
        return 0;
      }
    } else {
      switch (lab) {
        case FOL_LAB_NOT:
        case FOL_LAB_AND: case FOL_LAB_OR: case FOL_LAB_IMP: case FOL_LAB_IFF:
          kids_are_terms = 0u;
          nk = (lab == FOL_LAB_NOT) ? 1u : 2u;
          break;
        case FOL_LAB_ALL: case FOL_LAB_EX:
          kids_are_terms = 0u;
          first = 1u;
          nk = 2u;
          break;
        case PC_LAB_TRUE: case PC_LAB_FALSE:
          if (nk != 0u) {
            return 0;
          }
          break;
        case PC_LAB_EQ:
          if (nk != 2u) {
            return 0;
          }
          break;
        default:
          if (fol_label_is_eq(lab)) {
            if (nk != 2u) {
              return 0;
            }
            break;
          }
          if (!fof_oe_note(lab, 1u, nk, skind, sarity)) {
            return 0;
          }
          break;
      }
    }
    FOL_RESERVE(g_oe_sig, g_oe_sig_cap, n + nk);
    for (u32 i = nk; i-- > first;) {
      g_oe_sig[n++] = (FofSigItem){ term_ctr_at(x, i), kids_are_terms };
    }
  }
  return 1;
}

static int fof_oe_lower_word(const char *s, size_t n) {
  if (n == 0 || !islower((unsigned char)s[0])) return 0;
  for (size_t i = 1; i < n; i++) {
    if (!isalnum((unsigned char)s[i]) && s[i] != '_') return 0;
  }
  return 1;
}

// The problem's own spelling of an interned name (undoes the quoted-atom
// and long-name stand-ins); NULL when the name is not a TPTP functor --
// a number or $-symbol, or the stand-in of a distinct object or number:
// the unquoting pass renames "text", -1, 2.5 and 1/3 to fresh constants
// (dob<n> / num<n>), whose original spelling the rename table keeps.
static const char *fof_oe_spelling(const char *nm) {
  if (!fof_oe_lower_word(nm, strlen(nm))) return NULL;
  int slot = tp_ren_slot(nm, strlen(nm));
  if (slot < 0 || g_tp_ren[slot].from == NULL) return nm;
  const char *to = g_tp_ren[slot].to;
  if (to[0] == '\'' || fof_oe_lower_word(to, strlen(to))) return to;
  return NULL;
}

// A quoted atom 'w' with w a lower word IS the functor w (TPTP BNF).  The
// unquoting pass strips those quotes, so a stand-in spelled 'w' next to a
// plain w would be one symbol read as two.
static int fof_oe_quote_alias(const char *sp) {
  if (sp[0] != '\'') return 0;
  size_t n = strlen(sp);
  if (n < 2 || sp[n - 1] != '\'') return 1;
  const char *w = sp + 1;
  size_t wl = n - 2;
  if (!fof_oe_lower_word(w, wl)) return 0;
  if (wl >= TP_NAME_LEN) return 1;
  char buf[TP_NAME_LEN];
  memcpy(buf, w, wl);
  buf[wl] = '\0';
  return pc_lookup(buf) != PC_NOT_FOUND;
}

// Text the record scanner reads as the problem: a comment, quote or
// record kind it does not handle means the parsed formulas may not be
// the problem's, and a premise selection (tp_sine_text, tff_erase's
// relevance filter) left records out.  A distinct object anywhere in the
// input refuses: the unquoting pass renames each to a fresh constant, and
// the rename table (main.c keeps it on every TPTP run) names it.
static const char *fof_oe_text_refusal(const char *text) {
  if (g_tp_text_pruned || g_cli_relevance_pruned) return "premise selection removed input records";
  if (!g_tp_ren_on) return "input renames not recorded";
  if (strchr(text, '\'') != NULL) return "quoted text left after unquoting";
  if (strchr(text, '"') != NULL) return "distinct object";
  for (u32 i = 0; i < g_tp_ren_cap; i++) {
    if (g_tp_ren[i].from != NULL && g_tp_ren[i].to[0] == '"') return "distinct object";
  }
  if (strchr(text, '%') != NULL) return "trailing comment";
  if (strstr(text, "/*") != NULL) return "block comment";
  static const char *kinds[] = { "include(", "tff(", "thf(", "tcf(", "tpi(", NULL };
  for (int k = 0; kinds[k] != NULL; k++) {
    size_t kl = strlen(kinds[k]);
    for (const char *q = text; (q = strstr(q, kinds[k])) != NULL; q += kl) {
      if (q == text || !(isalnum((unsigned char)q[-1]) || q[-1] == '_'))
        return "unread record kind";
    }
  }
  return NULL;
}

// Every Satisfiable / CounterSatisfiable claim rests on the parsed
// formulas meaning what the problem means: the text and roles read in
// full, one kind and arity per symbol, no number, distinct object or
// $-symbol (TPTP interprets those; the clauses read them as plain
// constants), no arithmetic (its theory axioms are incomplete), no
// polymorphic (TF1) or higher-order (TH0) input (their translations are
// not model-preserving).  NULL when the input passes; skind / sarity
// (pc_nsyms + 1 entries, zeroed) receive the signature.
static const char *fof_claim_refusal(const char *text, u8 *skind,
                                     u32 *sarity) {
  const char *why = fof_oe_text_refusal(text);
  if (why == NULL && g_oe_role_bad) {
    why = "role outside the axiom/conjecture family";
  }
  if (why == NULL && g_cli_tfa) {
    why = "arithmetic input (its theory axioms are incomplete)";
  }
  if (why == NULL && g_cli_tf1) {
    why = "polymorphic input (its models need not be TF1 models)";
  }
  if (why == NULL && g_cli_thf) {
    why = "higher-order input (its encoding is incomplete)";
  }
  for (int r = 0; why == NULL && r < g_oe_nform; r++) {
    if (!fof_oe_sig_form(g_oe_form[r].formula, skind, sarity)) {
      why = "symbol shape (arity clash, predicate used as function, ...)";
    }
  }
  for (int i = 0; why == NULL && i < pc_nsyms; i++) {
    if (skind[i] == 0u) {
      continue;
    }
    const char *sp = fof_oe_spelling(pc_sym[i]);
    if (sp == NULL) {
      why = "number, distinct object or $-symbol";
    } else if (fof_oe_quote_alias(sp)) {
      why = "quoted atom aliasing a plain name";
    }
  }
  return why;
}

// A model read off the clauses has one domain. Clauses with an equality for
// each sort (tff_erase.c) may only have models with one for each, which a
// saturated set shows without naming them.
static const char *fof_model_refusal(const char *text, u8 *skind, u32 *sarity) {
  const char *why = fof_claim_refusal(text, skind, sarity);
  return why == NULL && g_te_native_neq > 0 ? "native typed equality encoding" : why;
}

// Vampire-style declaration / definition names: prefix + name, quoted
// when the name is.
static void fof_oe_prefixed(FILE *out, const char *prefix, const char *sp) {
  if (sp[0] == '\'') fprintf(out, "'%s%s", prefix, sp + 1);
  else fprintf(out, "%s%s", prefix, sp);
}
static void fof_oe_suffixed(FILE *out, const char *sp, const char *suffix) {
  size_t n = strlen(sp);
  if (sp[0] == '\'') fprintf(out, "%.*s%s'", (int)(n - 1), sp, suffix);
  else fprintf(out, "%s%s", sp, suffix);
}

#define FOF_OE_ELT "'fmb_$i_1'"

static void fof_oe_args(FILE *out, u32 n) {
  fputc('(', out);
  for (u32 k = 0; k < n; k++) fprintf(out, "%s" FOF_OE_ELT, k ? "," : "");
  fputc(')', out);
}

static void fof_oe_print(FILE *out, const u8 *skind, const u32 *sarity,
                         const signed char *pval) {
  fprintf(out, "tff('declare_$i1',type," FOF_OE_ELT ":$i).\n");
  fprintf(out, "tff('finite_domain_$i',axiom,\n"
               "      ! [X:$i] : (\n"
               "         X = " FOF_OE_ELT "\n"
               "      ) ).\n\n");
  // constants, functions, propositions, predicates (Vampire's order)
  for (int pass = 0; pass < 4; pass++) {
    u8 kind = (pass < 2) ? 2u : 1u;
    for (int i = 0; i < pc_nsyms; i++) {
      if (skind[i] != kind || ((sarity[i] == 0u) != (pass % 2 == 0))) continue;
      const char *sp = fof_oe_spelling(pc_sym[i]);
      u32 n = sarity[i];
      fputs("tff(", out);
      fof_oe_prefixed(out, "declare_", sp);
      fprintf(out, ",type,%s: ", sp);
      if (n > 0u) {
        fputc('(', out);
        for (u32 k = 0; k < n; k++) fprintf(out, "%s$i", k ? " * " : "");
        fprintf(out, ") > ");
      }
      fprintf(out, "%s).\n", (kind == 2u) ? "$i" : "$o");
      if (n == 0u) {
        fputs("tff(", out);
        fof_oe_suffixed(out, sp, "_definition");
        if (kind == 2u) fprintf(out, ",axiom,%s = " FOF_OE_ELT ").\n", sp);
        else fprintf(out, ",axiom,%s%s).\n", pval[i] ? "" : "~", sp);
        continue;
      }
      fputs("tff(", out);
      fof_oe_prefixed(out, (kind == 2u) ? "function_" : "predicate_", sp);
      fprintf(out, ",axiom,\n           ");
      if (kind == 2u) {
        fputs(sp, out);
        fof_oe_args(out, n);
        fprintf(out, " = " FOF_OE_ELT "\n");
      } else {
        fprintf(out, "%s%s", pval[i] ? "" : "~", sp);
        fof_oe_args(out, n);
        fputc('\n', out);
      }
      fprintf(out, "\n).\n\n");
    }
  }
}

// Claim the gate's one-element model: print the SZS status and the
// FiniteModel block and exit 0 (the schedule's winner signal).  Returns
// (lanes proceed to the old give-up) when any check refuses the claim.
#ifndef THVM_TPTP_EMBEDDED
static void fof_one_elt_claim(const char *text) {
  const char *why = NULL;
  u8 *skind = (u8 *)calloc((size_t)pc_nsyms + 1u, 1u);
  u32 *sarity = (u32 *)calloc((size_t)pc_nsyms + 1u, sizeof(u32));
  signed char *pval = (signed char *)calloc((size_t)pc_nsyms + 1u, 1u);
  if (skind == NULL || sarity == NULL || pval == NULL) {
    why = "OOM";
  } else {
    why = fof_model_refusal(text, skind, sarity);
  }
  if (why == NULL) {
    for (int k = 0; k < g_oe_nvar; k++) {
      u64 key = g_oe_key[k];
      int ix = (key <= 0xFFFFFFFFull) ? pc_ix_of((u32)key) : -1;
      if (ix >= 0 && g_oe_val[k] == 1) pval[ix] = 1;
    }
    for (int r = 0; why == NULL && r < g_oe_nform; r++) {
      if (fof_oe_eval(g_oe_form[r].formula, pval) != 1)
        why = "a record is false under the clause-level model";
    }
  }
  if (why != NULL) {
    fprintf(stderr, "FindProof: one-element model not claimed: %s\n", why);
    free(skind); free(sarity); free(pval);
    return;
  }
  int npred = 0, nfun = 0;
  for (int i = 0; i < pc_nsyms; i++) {
    if (skind[i] == 1u) npred++;
    else if (skind[i] == 2u) nfun++;
  }
  printf("%% SZS status %s for %s\n",
         g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable",
         g_cli_probpath);
  printf("%% SZS output start FiniteModel for %s\n", g_cli_probpath);
  fof_oe_print(stdout, skind, sarity, pval);
  printf("%% SZS output end FiniteModel for %s\n", g_cli_probpath);
  fflush(stdout);
  fprintf(stderr, "FindProof: one-element model: %d predicate(s), "
          "%d function(s), %d record(s) re-evaluated true\n",
          npred, nfun, g_oe_nform);
  exit(0);
}
#endif
static int fof_one_elt_claim_embedded(const char *text) {
  const char *why = NULL;
  u8 *skind = (u8 *)calloc((size_t)pc_nsyms + 1u, 1u);
  u32 *sarity = (u32 *)calloc((size_t)pc_nsyms + 1u, sizeof(u32));
  signed char *pval = (signed char *)calloc((size_t)pc_nsyms + 1u, 1u);
  if (skind == NULL || sarity == NULL || pval == NULL) {
    why = "OOM";
  } else {
    why = fof_model_refusal(text, skind, sarity);
  }
  if (why == NULL) {
    for (int k = 0; k < g_oe_nvar; k++) {
      u64 key = g_oe_key[k];
      int ix = (key <= 0xFFFFFFFFull) ? pc_ix_of((u32)key) : -1;
      if (ix >= 0 && g_oe_val[k] == 1) {
        pval[ix] = 1;
      }
    }
    for (int r = 0; why == NULL && r < g_oe_nform; r++) {
      if (fof_oe_eval(g_oe_form[r].formula, pval) != 1) {
        why = "a record is false under the clause-level model";
      }
    }
  }
  if (why != NULL) {
    free(skind);
    free(sarity);
    free(pval);
    return 0;
  }
  char *mbuf = NULL;
  size_t mlen = 0;
  FILE *ms = open_memstream(&mbuf, &mlen);
  if (ms != NULL) {
    fprintf(ms, "%% SZS output start FiniteModel for %s\n", g_cli_probpath);
    fof_oe_print(ms, skind, sarity, pval);
    fprintf(ms, "%% SZS output end FiniteModel for %s\n", g_cli_probpath);
    if (fclose(ms) == 0 && mbuf != NULL) {
      g_cli_prepass_proof = embedded_copy_proof(mbuf);
    } else {
      embedded_free_stream_buffer(mbuf);
    }
  }
  free(skind);
  free(sarity);
  free(pval);
  return 1;
}

typedef struct {
  u32 *seen;
  u32 *symbols;
  u32  length;
  u32  stamp;
  u32  visits;
  int  ignore_eq;
  const u8 *tags;
} FofRelevanceScan;

static int fof_relevance_scan(Term t, FofRelevanceScan *scan, u32 depth) {
  if (term_tag(t) != TAG_CTR) {
    return 1;
  }
  if (depth > 512 || ((scan->visits++ & 255u) == 0 && cli_fe_late())) {
    return 0;
  }
  u32 lab = term_ext(t);
  u8  eq = fol_label_is_eq(lab);   // the equalities of all sorts are one symbol
  int ix = eq ? (scan->ignore_eq ? -1 : pc_nsyms) : pc_ix_of(lab);
  if (scan->tags != NULL) {
    if (eq) {
      Term lhs = term_ctr_at(t, 0u);
      int  tag = term_tag(lhs) == TAG_CTR ? pc_ix_of(term_ext(lhs)) : -1;
      if (tag >= 0 && scan->tags[tag] && term_ctr_n(lhs) == 1u &&
          term_ctr_at(lhs, 0u) == term_ctr_at(t, 1u)) {
        return 1;
      }
    } else if (ix >= 0 && scan->tags[ix]) {
      ix = -1;
    }
  }
  if (ix >= 0 && scan->seen[ix] != scan->stamp) {
    if (scan->length == UINT32_MAX) {
      return 0;
    }
    scan->seen[ix] = scan->stamp;
    if (scan->symbols != NULL) {
      scan->symbols[scan->length] = (u32)ix;
    }
    scan->length++;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!fof_relevance_scan(term_ctr_at(t, i), scan, depth + 1u)) {
      return 0;
    }
  }
  return 1;
}

static int fof_relevance_stop(void *context) {
  (void)context;
  return cli_fe_late();
}

static u8 *fof_unused_prop_def_mask(int ncl, const u8 *sine_keep) {
  if (g_oe_nform <= 0 || g_oe_form[g_oe_nform - 1].clause_end != ncl ||
      pc_nsyms <= 0) {
    return NULL;
  }
  u32 count = (u32)g_oe_nform;
  u32 ns = (u32)pc_nsyms + 1u;
  u32 *seen = (u32 *)calloc(ns, sizeof(u32));
  u32 *rec_cnt = (u32 *)calloc(ns, sizeof(u32));
  u8 *skip = NULL;
  if (seen == NULL || rec_cnt == NULL) {
    free(seen);
    free(rec_cnt);
    return NULL;
  }
  int start = 0;
  for (u32 r = 0u; r < count; r++) {
    int end = g_oe_form[r].clause_end;
    int active = 0;
    for (int c = start; c < end; c++) {
      if (sine_keep == NULL || sine_keep[c]) {
        active = 1;
        break;
      }
    }
    start = end;
    if (!active) {
      continue;
    }
    FofRelevanceScan scan = {.seen = seen, .stamp = r + 1u, .ignore_eq = 1};
    if (!fof_relevance_scan(g_oe_form[r].formula, &scan, 0u)) {
      free(seen);
      free(rec_cnt);
      return NULL;
    }
    for (u32 ix = 0u; ix < (u32)pc_nsyms; ix++) {
      if (seen[ix] == r + 1u) {
        rec_cnt[ix]++;
      }
    }
  }
  start = 0;
  for (u32 r = 0u; r < count; r++) {
    int end = g_oe_form[r].clause_end;
    Term f = g_oe_form[r].formula;
    if (!g_oe_form[r].seed && term_tag(f) == TAG_CTR &&
        term_ext(f) == PC_LAB_IFF && term_ctr_n(f) == 2u) {
      Term lhs = term_ctr_at(f, 0u);
      Term rhs = term_ctr_at(f, 1u);
      int drop = 0;
      if (term_tag(lhs) == TAG_CTR && term_ctr_n(lhs) == 0u) {
        int ix = pc_ix_of(term_ext(lhs));
        if (ix >= 0 && rec_cnt[ix] == 1u && !cnf_term_has_label(rhs, term_ext(lhs))) {
          drop = 1;
        }
      } else if (term_tag(rhs) == TAG_CTR && term_ctr_n(rhs) == 0u) {
        int ix = pc_ix_of(term_ext(rhs));
        if (ix >= 0 && rec_cnt[ix] == 1u && !cnf_term_has_label(lhs, term_ext(rhs))) {
          drop = 1;
        }
      }
      if (drop) {
        if (skip == NULL) {
          skip = (u8 *)calloc((size_t)ncl, 1u);
          if (skip == NULL) {
            break;
          }
        }
        for (int c = start; c < end; c++) {
          skip[c] = 1u;
        }
      }
    }
    start = end;
  }
  free(seen);
  free(rec_cnt);
  return skip;
}

// --- goal guessing (Vampire gtg, Shell/GoalGuessing.cpp) -------------------
fn u8 fof_gtg_limit(const FofPpCfg *cfg) {
  return cfg->gtgl_explicit || cfg->gtgl != 0u ? cfg->gtgl : 1u;
}

// Vampire marks a unit that looks like a goal as a negated conjecture
// (GoalGuessing.cpp:54-117): with exists_top one whose top is an
// existential or a negated universal, with exists_sym one holding a
// function symbol that at most gtgl units use (Vampire counts a symbol
// once per unit, Shell/Property.cpp:240-249); exists_all checks both and
// all is exists_sym.  position marks the last unit read, but Vampire
// records it only after reading SMT-LIB (Unit::onParsingEnd,
// Shell/UIHelper.cpp:212), so on TPTP it marks nothing.  Whatever the
// mode, SInE takes an assumption (a hypothesis, theorem or lemma,
// Parse/TPTP.cpp:1320) as a candidate instead of a seed
// (Shell/SineUtils.cpp:392-393).

typedef struct {
  u32 *seen, *uses;
  int  sum[3], neg[3], differ;   // of $int, $rat, $real, and the rows of the differences
  u32  stamp;
  u32  limit;   // guess_the_goal_limit
  u8   count;   // 1: count each symbol's formulas; 0: look for a symbol of at most limit formulas
  u8   found;
  u8   unary;
} FofGtgScan;

static void fof_gtg_see(FofGtgScan *g, int ix) {
  if (g->seen[ix] == g->stamp) {
    return;
  }
  g->seen[ix] = g->stamp;
  if (g->count) {
    g->uses[ix]++;
  } else if (g->uses[ix] <= g->limit) {
    g->found = 1u;
  }
}

// The function symbols of t, an atom's argument (Vampire's TermFunIterator
// past the predicate).  Vampire guesses before it writes a - b as a + -b
// (Shell/Preprocess.cpp), so such a term is a difference.
static int fof_gtg_term(Term t, FofGtgScan *g, u32 depth) {
  if (term_tag(t) != TAG_CTR) {
    return 1;
  }
  if (depth > 512) {
    return 0;
  }
  g->unary |= term_ctr_n(t) == 1u;
  int ix = pc_ix_of(term_ext(t));
  for (int s = 0; ix >= 0 && s < 3; s++) {
    Term b = ix == g->sum[s] ? term_ctr_at(t, 1u) : 0;
    if (b != 0 && term_tag(b) == TAG_CTR && pc_ix_of(term_ext(b)) == g->neg[s]) {
      fof_gtg_see(g, g->differ + s);
      return fof_gtg_term(term_ctr_at(t, 0u), g, depth + 1u) &&
             fof_gtg_term(term_ctr_at(b, 0u), g, depth + 1u);
    }
  }
  if (ix >= 0) {
    fof_gtg_see(g, ix);
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (!fof_gtg_term(term_ctr_at(t, i), g, depth + 1u)) {
      return 0;
    }
  }
  return 1;
}

static int fof_gtg_formula(Term f, FofGtgScan *g, u32 depth) {
  if (term_tag(f) != TAG_CTR) {
    return 1;
  }
  if (depth > 512) {
    return 0;
  }
  u32 lab = term_ext(f);
  u32 first = 0u;
  if (fol_is_connective(lab)) {
    first = (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) ? 1u : 0u;
  }
  for (u32 i = first; i < term_ctr_n(f); i++) {
    Term a = term_ctr_at(f, i);
    if (!(fol_is_connective(lab) ? fof_gtg_formula(a, g, depth + 1u) : fof_gtg_term(a, g, depth + 1u))) {
      return 0;
    }
  }
  return 1;
}

// Per formula record, 1 when goal guessing in mode with the given symbol
// limit marks it a goal; NULL when a record cannot be read.
static u8 *fof_gtg_marks(u8 mode, u32 gtgl, u8 *unary) {
  if (unary != NULL) {
    *unary = 0u;
  }
  u32 count = (u32)g_oe_nform;
  u8 *mark = (u8 *)calloc((size_t)count + 1u, 1u);
  if (mark == NULL) {
    return NULL;
  }
  u8 top = mode == FOF_GTG_EXISTS_TOP || mode == FOF_GTG_EXISTS_ALL;
  u8 sym = mode == FOF_GTG_EXISTS_SYM || mode == FOF_GTG_EXISTS_ALL || mode == FOF_GTG_ALL;
  for (u32 i = 0; top && i < count; i++) {
    Term f = g_oe_form[i].formula;
    u32  lab = term_tag(f) == TAG_CTR ? term_ext(f) : 0u;
    if (lab == FOL_LAB_EX ||
        (lab == FOL_LAB_NOT && term_tag(term_ctr_at(f, 0u)) == TAG_CTR &&
         term_ext(term_ctr_at(f, 0u)) == FOL_LAB_ALL)) {
      mark[i] = 1u;
    }
  }
  if (!sym || gtgl == 0u) {
    return mark;
  }
  static const char *const sums[3] = {"int_sum", "rat_sum", "real_sum"};
  static const char *const negs[3] = {"int_neg", "rat_neg", "real_neg"};
  u32 ns = (u32)pc_nsyms + 4u;
  FofGtgScan g = {.seen = calloc(ns, sizeof(u32)), .uses = calloc(ns, sizeof(u32)),
                  .differ = pc_nsyms + 1, .limit = gtgl};
  for (int s = 0; s < 3; s++) {
    u32 sum = pc_lookup(sums[s]), neg = pc_lookup(negs[s]);
    u8  both = g_cli_tfa && sum != PC_NOT_FOUND && neg != PC_NOT_FOUND;
    g.sum[s] = both ? pc_ix_of(sum) : -1;
    g.neg[s] = both ? pc_ix_of(neg) : -1;
  }
  int ok = g.seen != NULL && g.uses != NULL;
  for (u8 pass = 0u; ok && pass < 2u; pass++) {
    g.count = (u8)(pass == 0u);
    for (u32 i = 0; ok && i < count; i++) {
      if (fof_vampire_axiom(i)) {
        continue;   // Vampire adds these after it has guessed (Shell/Preprocess.cpp:128-147)
      }
      g.stamp++;
      g.found = 0u;
      ok = fof_gtg_formula(g_oe_form[i].formula, &g, 0u);
      if (g.found) {
        mark[i] = 1u;
      }
    }
  }
  free(g.seen);
  free(g.uses);
  if (!ok) {
    free(mark);
    return NULL;
  }
  if (unary != NULL) {
    *unary = g.unary;
  }
  return mark;
}

static int fof_guess_goals(u8 *seeds, u32 count, const u8 *guessed, u8 legacy_mode) {
  u8 *legacy = NULL;
  if (guessed == NULL) {
    if (legacy_mode == FOF_GTG_OFF) {
      return 1;
    }
    legacy = fof_gtg_marks(legacy_mode, 1u, NULL);
    if (legacy == NULL) {
      return 0;
    }
  }
  for (u32 i = 0; i < count; i++) {
    const FofInputRecord *record = &g_oe_form[i];
    seeds[i] = guessed != NULL ? (u8)(guessed[i] || (seeds[i] && !record->assumption))
                               : (u8)(legacy[i] || (seeds[i] && !record->hypothesis));
  }
  free(legacy);
  return 1;
}

// Keep the goal mask alive for the SInE caches keyed by its address.
static int fof_gtg_prepare(const u8 *ccnj, int ncl, u8 mode, u8 limit) {
  if (g_fof_gtg_cache.base == ccnj &&
      g_fof_gtg_cache.mode == mode && g_fof_gtg_cache.limit == limit) {
    return 1;
  }
  if (g_fof_gtg_cache.clauses != NULL) {
    fof_sine_cache_invalidate();
  }
  u8 *guessed = fof_gtg_marks(mode, limit, &g_fof_gtg_cache.unary);
  u8 *goals = malloc((size_t)ncl);
  if (guessed == NULL || goals == NULL) {
    free(guessed);
    free(goals);
    return 0;
  }
  for (int r = 0, start = 0; r < g_oe_nform; r++) {
    int end = g_oe_form[r].clause_end;
    for (int c = start; c < end; c++) {
      goals[c] = guessed[r] ? 1u : ccnj[c];
    }
    start = end;
  }
  g_fof_gtg_cache.base = ccnj;
  g_fof_gtg_cache.formulas = guessed;
  g_fof_gtg_cache.clauses = goals;
  g_fof_gtg_cache.mode = mode;
  g_fof_gtg_cache.limit = limit;
  return 1;
}

// The symbols of each formula record, each listed once (equality too
// unless ignore_eq), the input of SInE and MePo.  Kept in
// g_fof_frel_cache for the load; 0 when the scan stops or memory runs out.
static int fof_formula_symbols(u32 count, u8 ignore_eq, u8 source_only,
                               const u32 **offsets_out, const u32 **symbols_out) {
  u32 ns = (u32)pc_nsyms + 1u;
  if (g_fof_frel_cache.valid && g_fof_frel_cache.gen == g_fof_sine_gen &&
      g_fof_frel_cache.count == count && g_fof_frel_cache.ns == ns &&
      g_fof_frel_cache.ignore_eq == ignore_eq && g_fof_frel_cache.source_only == source_only) {
    *offsets_out = g_fof_frel_cache.offsets;
    *symbols_out = g_fof_frel_cache.symbols;
    return 1;
  }
  u32 *offsets = calloc((size_t)count + 1u, sizeof(u32));
  u32 *seen = calloc(ns, sizeof(u32));
  u32 *symbols = NULL;
  int ok = 0;
  u8 *tags = source_only ? calloc(ns, 1u) : NULL;
  if (offsets == NULL || seen == NULL || (source_only && tags == NULL)) {
    goto done;
  }
  if (source_only) {
    for (u32 i = 0; i < count; i++) {
      int ix = pc_ix_of(g_oe_form[i].tag_label);
      if (ix >= 0) {
        tags[ix] = 1u;
      }
    }
  }
  FofRelevanceScan scan = {.seen = seen, .ignore_eq = ignore_eq, .tags = tags};
  for (u32 i = 0; i < count; i++) {
    scan.stamp = i + 1u;
    if (!(source_only && fof_sine_generated(i)) &&
        !fof_relevance_scan(g_oe_form[i].formula, &scan, 0u)) {
      goto done;
    }
    offsets[i + 1u] = scan.length;
  }
  symbols = malloc(((size_t)scan.length + 1u) * sizeof(u32));
  if (symbols == NULL) {
    goto done;
  }
  memset(seen, 0, (size_t)ns * sizeof(u32));
  scan = (FofRelevanceScan){.seen = seen, .symbols = symbols, .ignore_eq = ignore_eq, .tags = tags};
  for (u32 i = 0; i < count; i++) {
    scan.stamp = i + 1u;
    if (!(source_only && fof_sine_generated(i)) &&
        !fof_relevance_scan(g_oe_form[i].formula, &scan, 0u)) {
      goto done;
    }
  }
  free(g_fof_frel_cache.offsets);
  free(g_fof_frel_cache.symbols);
  g_fof_frel_cache.gen = g_fof_sine_gen;
  g_fof_frel_cache.count = count;
  g_fof_frel_cache.ns = ns;
  g_fof_frel_cache.ignore_eq = ignore_eq;
  g_fof_frel_cache.source_only = source_only;
  g_fof_frel_cache.offsets = offsets;
  g_fof_frel_cache.symbols = symbols;
  g_fof_frel_cache.valid = 1u;
  *offsets_out = offsets;
  *symbols_out = symbols;
  offsets = NULL;
  symbols = NULL;
  ok = 1;
done:
  free(tags);
  free(offsets);
  free(symbols);
  free(seen);
  return ok;
}

static u8 *fof_formula_relevance(int ncl, u32 mepo_limit,
                                 const AtpSineOptions *sine, const u8 *guessed) {
  u32 count = (u32)g_oe_nform;
  if (count == 0 || g_oe_form[count - 1u].clause_end != ncl) {
    return NULL;
  }
  u32 ns = (u32)pc_nsyms + 1u;
  const u32 *offsets = NULL;
  const u32 *symbols = NULL;
  u8 *seeds = malloc(count);
  u8 *selected = malloc(count);
  u8 *clauses = NULL;
  if (seeds == NULL || selected == NULL) {
    goto done;
  }
  for (u32 i = 0; i < count; i++) {
    seeds[i] = (u8)(g_oe_form[i].seed ||
                    (sine != NULL && sine->included_only && g_oe_form[i].in_main));
  }
  if (mepo_limit == 0 && sine != NULL) {
    const u8 *marks = sine->included_only ? NULL : guessed;
    if (!fof_guess_goals(seeds, count, marks, sine->goal_guess)) {
      goto done;
    }
  }
  if (!fof_formula_symbols(count, (u8)(mepo_limit != 0), 0u, &offsets, &symbols)) {
    goto done;
  }
  AtpSineInput input = {offsets, symbols, seeds, count, ns};
  int ok = mepo_limit != 0
    ? atp_mepo_select(&input, mepo_limit, selected, fof_relevance_stop, NULL)
    : atp_sine_select(&input, *sine, selected, fof_relevance_stop, NULL);
  if (!ok) {
    goto done;
  }
  clauses = malloc((size_t)ncl);
  if (clauses == NULL) {
    goto done;
  }
  int start = 0;
  int kept = 0;
  const char *method = mepo_limit != 0 ? "MePo" : "SInE";
  for (u32 i = 0; i < count; i++) {
    FofInputRecord r = g_oe_form[i];
    int width = r.clause_end - start;
    memset(clauses + start, selected[i], (size_t)width);
    kept += selected[i] ? width : 0;
    if (selected[i] && g_cli_verbose && r.provenance >= 0) {
      fprintf(stderr, "FindProof: %s kept %s\n", method, g_prov_rec[r.provenance].name);
    }
    start = r.clause_end;
  }
  fprintf(stderr, "FindProof: formula %s: %d/%d clause(s)\n", method, kept, ncl);
  if (kept == 0) {
    free(clauses);
    clauses = NULL;
  }
done:
  free(selected);
  free(seeds);
  return clauses;
}

static u8 *fof_formula_theory_sources(int ncl) {
  int count = g_oe_nform;
  if (count == 0 || g_oe_form[count - 1].clause_end != ncl) {
    return NULL;
  }
  u8 *source = malloc((size_t)ncl);
  if (source != NULL) {
    for (int i = 0, start = 0; i < count; i++) {
      int end = g_oe_form[i].clause_end;
      memset(source + start, g_oe_form[i].theory_axiom, (size_t)(end - start));
      start = end;
    }
  }
  return source;
}

// The parser interns by spelling. Predicate levels need one role and
// arity per label, so do not feed a conflicting signature to the ordering.
// The role of each symbol (fof_oe_note), or NULL.
static u8 *fof_sine_signature(u32 count) {
  u8 *kind = calloc((size_t)pc_nsyms + 1u, 1u);
  u32 *arity = calloc((size_t)pc_nsyms + 1u, sizeof(u32));
  int ok = kind != NULL && arity != NULL;
  for (u32 i = 0; ok && i < count; i++) {
    ok = !cli_fe_late() && fof_oe_sig_form(g_oe_form[i].formula, kind, arity);
  }
  free(arity);
  if (!ok) {
    free(kind);
    return NULL;
  }
  return kind;
}

// Vampire numbers a predicate p, a function f and a sort 3p, 3f + 1 and
// 3s + 2 for SInE, but decodes the level map's keys as if they were 2p
// and 2f + 1 (Shell/SineUtils.cpp:48-142). Predicate p so gets the level of
// the symbol numbered 2p, or the bound when there is none. Its strategies
// were fitted with these levels. Equality is predicate 0. The predicates
// introduced later have the next numbers: *names gets those of the first
// *n_names, all others have the bound.  General splitting's have labels of
// the parser's and their numbers in v, the lane's preprocessing.
static int fof_sine_vampire_levels(u8 *raw, const u8 *kind, const Vpp *v, u8 **names,
                                   u32 *n_names) {
  // Symbol 2p is a predicate or a function of the input only below last.
  u32  n = (u32)pc_nsyms, last = 3u * (n + 1u) / 2u + 1u, np = 1u, nf = 0u;
  u32 *pred = malloc(((size_t)n + 1u) * sizeof(u32)), *fun = malloc(((size_t)n + 1u) * sizeof(u32));
  u8  *level = calloc((size_t)n + 1u, 1u), *late = calloc(last, 1u);
  int  ok = pred != NULL && fun != NULL && level != NULL && late != NULL;
  if (ok) {
    pred[0] = n;
    for (u32 i = 0; i < n; i++) {
      if (kind[i] == 1u) {
        pred[np++] = i;
      } else if (kind[i] == 2u) {
        fun[nf++] = i;
      }
    }
    for (u32 p = 1u; p < last; p++) {
      u32 role = 2u * p % 3u, at = 2u * p / 3u;
      u8 *to = p < np ? &level[pred[p]] : &late[p - np];
      if (role == 0u && at < np) {
        *to = raw[pred[at]];
      } else if (role == 1u && at < nf) {
        *to = raw[fun[at]];
      }
    }
    for (u32 i = 0; v != NULL && i < n; i++) {
      u32 lab = pc_lab_of((int)i);
      if (kind[i] == 0u && lab < v->nlab && v->vpred[lab] && pc_vpp_introduced(lab)) {
        u32 p = v->vnum[lab] - 1u;
        level[i] = p >= np && p < last ? late[p - np] : 0u;
      }
    }
    memcpy(raw, level, n);
    *names = late;
    *n_names = last - np;
    late = NULL;
  }
  free(late);
  free(level);
  free(fun);
  free(pred);
  return ok;
}

// A clause inherits the SInE level of its input formula, computed over
// every formula before relevance filtering (Vampire Shell/Preprocess.cpp).
static FofSineLevels fof_formula_sine_levels(int ncl, const FofPpCfg *cfg, const u8 *guessed,
                                             const Vpp *v) {
  FofSineLevels out = {0};
  u32 count = (u32)g_oe_nform;
  if (count == 0u || g_oe_form[count - 1u].clause_end != ncl) {
    return out;
  }
  u8 *kind = cfg->s2pl ? fof_sine_signature(count) : NULL;
  if (cfg->s2pl && kind == NULL) {
    const char *trace = getenv("THVM_FOL_TRACE_GIVEN");
    if (trace != NULL && trace[0] != '\0' && trace[0] != '0') {
      fputs("[TG] predicate SInE skipped: unsupported signature or resource limit\n", stderr);
    }
    return out;
  }
  const u32 *offsets = NULL;
  const u32 *symbols = NULL;
  int need_ages = cfg->s2a_formula || cfg->sq_sine.on;
  u8 *seeds  = malloc(count);
  u8 *levels = need_ages ? malloc(count) : NULL;
  u8 *ages   = need_ages ? malloc((size_t)ncl + 1u) : NULL;
  u8 *raw    = cfg->s2pl ? malloc((size_t)pc_nsyms + 1u) : NULL;
  int ok = seeds != NULL && (!need_ages || (levels != NULL && ages != NULL)) &&
           (!cfg->s2pl || raw != NULL) &&
           fof_formula_symbols(count, 0u, cfg->s2a_source, &offsets, &symbols);
  if (ok) {
    for (u32 i = 0; i < count; i++) {
      seeds[i] = (u8)!g_oe_form[i].vampire_axiom;
    }
    u8 mode = cfg->formula_sine != NULL ? cfg->formula_sine->goal_guess : FOF_GTG_OFF;
    ok = fof_guess_goals(seeds, count, guessed, mode);
  }
  if (ok) {
    float tolerance = cfg->s2at == 0.0f ? 1.0f : cfg->s2at;
    AtpSineInput input = {offsets, symbols, seeds, count, (u32)pc_nsyms + 1u};
    ok = atp_sine_levels_with_symbols(&input, tolerance, cfg->s2agt, levels, raw,
                                      &out.bound, fof_relevance_stop, NULL);
  }
  u8 *names = NULL;
  if (ok && raw != NULL && cfg->vorder == 2u) {
    ok = fof_sine_vampire_levels(raw, kind, v, &names, &out.n_names);
  }
  free(kind);
  if (ok && raw != NULL) {
    // User labels skip the reserved range. Equality has its own fixed rank.
    out.n_labels = pc_nsyms ? pc_lab_of(pc_nsyms - 1) + 1u : 1u;
    out.predicates = calloc((size_t)out.n_labels + out.n_names + 1u, 1u);
    ok = out.predicates != NULL;
    if (ok && names != NULL) {
      memcpy(out.predicates + out.n_labels, names, out.n_names);
    }
    for (int i = 0; ok && i < pc_nsyms; i++) {
      out.predicates[pc_lab_of(i)] = raw[i];
    }
  }
  free(names);
  free(raw);
  for (u32 i = 0, start = 0; ok && need_ages && i < count; i++) {
    u32 end = (u32)g_oe_form[i].clause_end;
    u8 level = cfg->s2a_source && fof_sine_generated(i) ? UINT8_MAX : levels[i];
    memset(ages + start, level, end - start);
    start = end;
  }
  free(levels);
  free(seeds);
  if (!ok) {
    free(ages);
    return (FofSineLevels){0};
  }
  if (ages != NULL && cfg->s2a_naming && g_oe_nmdef != NULL) {
    for (int i = 0; i < ncl; i++) {
      if (g_oe_nmdef[i]) {
        ages[i] = UINT8_MAX;
      }
    }
  }
  out.ages = ages;
  return out;
}

// A short search on the conjecture clauses and the premises that share
// one of their predicate heads. Equality and fresh clausifier names
// do not identify a relevant predicate.
static u8 *fof_goal_predicate_cone(FolClause **cls, const u8 *ccnj, int ncl) {
  u8 *goal = (u8 *)calloc(FOL_LAB_TSEITIN_BASE, 1u);
  u8 *keep = (u8 *)calloc((size_t)ncl, 1u);
  if (goal == NULL || keep == NULL) {
    free(goal);
    free(keep);
    return NULL;
  }
  for (int c = 0; c < ncl; c++) {
    if (!ccnj[c]) {
      continue;
    }
    for (u32 j = 0; j < cls[c]->n_lits; j++) {
      Term atom = cls[c]->lits[j].atom;
      if (term_tag(atom) != TAG_CTR || fol_atom_is_eq(atom)) {
        continue;
      }
      u32 label = term_ext(atom);
      if (label < FOL_LAB_TSEITIN_BASE && label != PC_LAB_TRUE && label != PC_LAB_FALSE) {
        goal[label] = 1u;
      }
    }
  }
  int selected = 0, premises = 0;
  for (int c = 0; c < ncl; c++) {
    if (ccnj[c]) {
      keep[c] = 1u;
      selected++;
      continue;
    }
    for (u32 j = 0; j < cls[c]->n_lits; j++) {
      Term atom = cls[c]->lits[j].atom;
      if (term_tag(atom) == TAG_CTR && term_ext(atom) < FOL_LAB_TSEITIN_BASE &&
          goal[term_ext(atom)]) {
        keep[c] = 1u;
        selected++;
        premises++;
        break;
      }
    }
  }
  free(goal);
  if (premises == 0 || selected == ncl) {
    free(keep);
    return NULL;
  }
  fprintf(stderr, "FindProof: goal predicate cone: %d/%d clause(s)\n", selected, ncl);
  return keep;
}

// Look below the atom, since a propositional letter is not an individual.
// Count only input symbols. Skolem constants are local to the clausifier.
static u8 fof_sos_constant(Term t, u8 *seen, u8 collect, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth > 128u) {
    return 0u;
  }
  u32 n = term_ctr_n(t);
  if (!n && depth) {
    int k = pc_ix_of(term_ext(t));
    if (k >= 0) {
      if (collect) {
        seen[k] = 1u;
      }
      return seen[k];
    }
  }
  for (u32 j = 0u; j < n; j++) {
    if (fof_sos_constant(term_ctr_at(t, j), seen, collect, depth + 1u) && !collect) {
      return 1u;
    }
  }
  return 0u;
}

// Extra support controls admission only. Keep the original goal mask for
// relevance, ordering, ages and proof provenance. No transitive expansion.
static u8 *fof_sos_units(FolClause **cls, int ncl) {
  if (g_oe_nform <= 0 || g_oe_form[g_oe_nform - 1].clause_end != ncl) {
    return NULL;
  }
  u8 *seen = calloc((size_t)pc_nsyms + 1u, 1u);
  u8 *add = calloc((size_t)ncl + 1u, 1u);
  if (seen == NULL || add == NULL) {
    free(seen);
    free(add);
    return NULL;
  }
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0, c = 0; i < g_oe_nform; i++) {
      const FofInputRecord *r = &g_oe_form[i];
      if ((i & 255) == 0) {
        cli_fe_check("set of support");
      }
      if (fof_sine_generated(i) ||
          (pass ? !r->vampire_axiom : !r->seed || r->assumption)) {
        c = r->clause_end;
        continue;
      }
      for (; c < r->clause_end; c++) {
        const FolClause *cl = cls[c];
        if (!pass) {
          for (u32 j = 0u; j < cl->n_lits; j++) {
            fof_sos_constant(cl->lits[j].atom, seen, 1u, 0u);
          }
        } else if (cl->n_lits == 1u && !cl->lits[0].sign && !(g_oe_nmdef && g_oe_nmdef[c])) {
          add[c] = fof_sos_constant(cl->lits[0].atom, seen, 0u, 0u);
        }
      }
    }
  }
  free(seen);
  return add;
}

static int fof_lane_clausifies(const FofPpCfg *cfg, int ncl);
static int fof_lane_prepass(const FofPpCfg *cfg, u32 budget, const u8 *guessed);

static int fof_clausal_prepass(FolClause **cls, const u8 *ccnj, int ncl,
                               const FofPpCfg *cfg) {
  g_fof_pp_enter = cli_wall_now();
  if (cfg->lftc_explicit) {
    g_fof_pp_work_enter = cli_work_now();
  }
  // Step budget: wall-governed by default (cnf_init(0) = 1<<30 steps;
  // the 60%-of-remaining-wall guard + the heap guard in _once are the
  // real bounds -- a fixed step cap predates the indexing speedups and
  // bound SYN938+1 at 0.5s of a 36s guard).  THVM_ATP_FOF_SAT: N > 0
  // caps the steps exactly, 0 (or negative) disables the pre-pass.
  u32 budget = 0u;
  {
    const char *e = getenv("THVM_ATP_FOF_SAT");
    if (e != NULL) {
      long v = atol(e);
      if (v <= 0) return 0;
      budget = (u32)v;
    }
  }
  const u8 *guessed = NULL;
  if (cfg->gtg != FOF_GTG_OFF && ncl > 0 &&
      g_oe_nform > 0 && g_oe_form[g_oe_nform - 1].clause_end == ncl) {
    u8 limit = fof_gtg_limit(cfg);
    if (!fof_gtg_prepare(ccnj, ncl, cfg->gtg, limit)) {
      return 0;
    }
    ccnj = g_fof_gtg_cache.clauses;
    guessed = g_fof_gtg_cache.formulas;
  }
  if (fof_lane_clausifies(cfg, ncl)) {
    return fof_lane_prepass(cfg, budget, guessed);
  }
  // SInE cone over the clausified set.  Only the pre-pass input
  // shrinks; the equational lanes downstream still see the full clause
  // set.
  u8 *sine_keep = NULL;
  if (cfg->predicate_cone) {
    sine_keep = fof_goal_predicate_cone(cls, ccnj, ncl);
    if (sine_keep == NULL) {
      return 0;
    }
  } else if (cfg->formula_sine || cfg->formula_mepo) {
    sine_keep = fof_formula_relevance(ncl, cfg->formula_mepo, cfg->formula_sine, guessed);
    if (sine_keep == NULL) {
      return 0;
    }
  } else if (cfg->sine >= 0 && ncl > cfg->sine && !vpp_active(&cfg->vpp)) {
    sine_keep = fof_sine_cone(cls, ccnj, ncl, (int)cfg->sine);
  }
  AtpStatus st = ATP_RUNNING;
  int r = fof_clausal_prepass_once(cls, ccnj, ncl, sine_keep, budget, cfg, &st, guessed);
  // A SATURATED cone is a PROVEN miss for that subset (no refutation
  // exists from it) with wall to spare -- the one outcome where more
  // axioms are known to be the fix.  Retry once on the full set under
  // whatever 60%-of-remaining guard is left; every other undecided
  // outcome (steps/wall/heap) falls through as before.
  if (r == 0 && sine_keep != NULL && !cfg->predicate_cone &&
      !cfg->formula_sine && !cfg->formula_mepo && st == ATP_QUEUE_EMPTY) {
    if (g_fof_sine_cone_cache.valid && g_fof_sine_cone_cache.cls == cls &&
        g_fof_sine_cone_cache.ncl == ncl && g_fof_sine_cone_cache.thr == (int)cfg->sine) {
      g_fof_sine_cone_cache.saturated = 1u;
    }
    fprintf(stderr, "FindProof: FOF pre-pass SInE cone saturated; "
            "retrying on the full clause set\n");
    r = fof_clausal_prepass_once(cls, ccnj, ncl, NULL, budget, cfg, &st, guessed);
  }
  free(sine_keep);
  return r;
}

// The superposition lane (--fof-sup): the clausal engine in the
// superposition calculus with the Discount loop, run on non-Horn input
// the way Vampire runs a CNF/FOF problem -- a schedule of short attempts
// that differ in literal selection, symbol precedence, clause choice and
// AVATAR splitting.  The attempts split the slice's wall in proportion to
// their shares, the last one taking what is left.  Selection: 0 none, 1
// first negative, 3 largest negative.  Measured on the 28-problem
// gap list (Vampire under 1.3 s, every FindProof lane GaveUp at 120 s),
// 20 s per attempt alone: AVATAR is what wins the propositional-heavy
// non-Horn shapes (SWC028-1 0.0 s, SYN645-1 0.2 s, SYN488-1 2.1-6.6 s);
// sup-av-max alone takes SEU026+1 (2.6 s), sup-goal alone LCL504+1.
static const FofPpCfg FOF_SUP_SCHEDULE[] = {
  // These lanes historically ranked common symbols ahead of rare ones.
  {.name = "sup-av-max", .select = 0, .avatar = 1, .sp = FOF_SP_REVERSE_FREQUENCY,
   .sup = 1, .discount = 1, .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = 512, .share = 0.10},
  {.name = "sup-av", .select = 1, .avatar = 1,
   .sup = 1, .discount = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.10},
  {.name = "sup-av-goal", .select = 3, .avatar = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .spb = FOF_SPB_GOAL,
   .sup = 1, .discount = 1, .awr_age = 1, .awr_wt = 5, .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "sup-goal", .select = 3, .sp = FOF_SP_REVERSE_FREQUENCY, .spb = FOF_SPB_GOAL,
   .sup = 1, .discount = 1, .awr_age = 1, .awr_wt = 5, .goal_tier = 1, .sine = 512, .share = 0.08},
};
// Orthogonal Vampire-derived clausal superposition portfolio (--fof-sup-only=vamp):
// preserves all 15 baseline regimes plus sos+sac without diluting slice shares.
static const FofPpCfg FOF_SUP_VAMP[] = {
  {.name = "vamp-lrg", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .unfold_defs = 1, .awr_age = 3, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.10},
  {.name = "vamp-n10", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.09},
  {.name = "vamp-n10w", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .awr_age = 1, .awr_wt = 50, .nwc100 = 200u,
   .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-urr", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .bsr = 1, .der = 1, .urr = 2, .awr_age = 3, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.09},
  {.name = "vamp-sos", .select = CNF_SELECT_NEG_LARGEST, .avatar = 0, .sup = 1,
   .discount = 1, .fsr = 1, .der = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-sos-sac", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .fsr = 1, .der = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .awr_age = 1, .awr_wt = 4,
   .goal_tier = -1, .sine = 512, .share = 0.07},
  {.name = "vamp-lpo", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 0, .sup = 1,
   .discount = 0, .lpo = 1, .sp = FOF_SP_ARITY, .fsr = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.09},
  {.name = "vamp-lpo-av", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .lpo = 1, .sp = FOF_SP_ARITY, .fsr = 1,
   .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-lpo-sac", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL, .fsr = 1,
   .age_depth = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.06},
  {.name = "vamp-lpo-n10", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
   .discount = 1, .lpo = 1, .spb = FOF_SPB_GOAL, .fsr = 1,
   .awr_age = 2, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.07},
  {.name = "vamp-lpo-rev", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
   .discount = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .sos = FOF_SOS_ACTIVE_ALL, .rev_pol = 1,
   .fsr = 1, .awr_age = 5, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.05},
  {.name = "vamp-pre", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .fd_mode = 1, .bd_mode = 1, .awr_age = 1, .awr_wt = 10,
   .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-pre0", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 0, .sup = 1,
   .discount = 1, .fsr = 1, .fd_mode = 1, .bd_mode = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.07},
  {.name = "vamp-rev", .select = CNF_SELECT_LARGEST, .avatar = 0, .sup = 1,
   .discount = 1, .fsr = 1, .rev_pol = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.07},
  {.name = "vamp-sat0", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 0, .sup = 1,
   .discount = 1, .sp = FOF_SP_FREQUENCY, .fsr = 1, .unfold_defs = 1,
   .awr_age = 1, .awr_wt = 2, .goal_tier = -1, .sine = -1, .share = 0.04},
  {.name = "vamp-sat", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
   .discount = 0, .kws = FOF_KWS_PRECEDENCE, .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 4,
   .goal_tier = -1, .sine = -1, .share = 0.08},
};
static const AtpSineOptions FOF_SINE_X_SD20 = {1.0f, 20u, 8u, 0u, 0u};
// Additional orthogonal Vampire 5.0.1 CASC slices (Vampire -s 10, LPO+arity, LPO+nwc+FGJ, BCE, URR, slsq, tgt).
static const FofPpCfg FOF_SUP_VAMP_XTRA[] = {
  {.name = "vamp-x-s10", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.12},
  {.name = "vamp-x-lpo-arity", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .lpo = 1, .sp = FOF_SP_ARITY, .fsr = 1, .der = 1,
   .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = 512, .share = 0.12},
  {.name = "vamp-x-lpo-nwc", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .lpo = 1, .sp = FOF_SP_FREQUENCY, .spb = FOF_SPB_GOAL_THEN_UNITS,
   .nwc100 = 500u, .s2a = 10000, .fgj = 1, .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 4,
   .goal_tier = -1, .sine = 512, .share = 0.11},
  {.name = "vamp-x-urrs2a", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .sp = FOF_SP_OCCURRENCE, .fsr = 1, .der = 1, .urr = 2, .no_br = 1,
   .s2a = 10000, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.11},
  {.name = "vamp-x-urrlpo", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lpo = 1, .fsr = 1, .der = 1, .urr = 1, .no_br = 1,
   .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.09},
  {.name = "vamp-x-fgj", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1,
   .discount = 1, .sp = FOF_SP_ARITY, .fgj = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-x-bce", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 0, .sp = FOF_SP_OCCURRENCE, .bce = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-x-ott-lpo", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 0, .lpo = 1, .sp = FOF_SP_ARITY, .spb = FOF_SPB_GOAL_THEN_UNITS,
   .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.09},
  {.name = "vamp-x-sos-prec", .select = CNF_SELECT_NEG_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .kws = FOF_KWS_PRECEDENCE,
   .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.08},
  {.name = "vamp-x-rev", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .rev_pol = 1, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = 512, .share = 0.07},
  {.name = "vamp-x-nosup", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 0,
   .discount = 1, .lrs = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2, .fd_mode = 2,
   .fsr = 1, .der = 1, .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.06},
  {.name = "vamp-x-slsq", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1,
   .discount = 1, .lrs = 1, .s2a = 10000, .slsq = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.06},
  {.name = "vamp-x-tgt", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
   .discount = 1, .sp = FOF_SP_REVERSE_FREQUENCY, .tgt = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1024, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_SD20, .share = 0.07},
  {.name = "vamp-x-urr-sac", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .urr = 2, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1, .share = 0.08},
  {.name = "vamp-x-sat-bce", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 0, .sup = 1,
   .discount = 0, .bce = 1, .bd_mode = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.07},
};
static const AtpSineOptions FOF_SINE_X_SD1  = {1.0f, 1u,  0u, 0u, 0u};
static const AtpSineOptions FOF_SINE_X_SD2  = {1.0f, 2u,  0u, 0u, 0u};
static const AtpSineOptions FOF_SINE_X_SGT4 = {1.0f, 0u,  4u, 0u, 0u};
static const AtpSineOptions FOF_SINE_X_ST3  = {3.0f, 1u,  0u, 0u, 0u};
static const AtpSineOptions FOF_SINE_X_ST5  = {5.0f, 3u,  0u, 0u, 0u};
// Formula-SInE Vampire 5.0.1 CASC super-winners for FOF, THF, TF0, TF1.
static const FofPpCfg FOF_SUP_SINE_XTRA[] = {
  {.name = "vamp-sx-s10", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .s2a = 10000, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_ST3, .share = 0.18},
  {.name = "vamp-sx-sossac", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_SD1, .share = 0.16},
  {.name = "vamp-sx-thf", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .lrs = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .fde = 1u, .formula_sine = &FOF_SINE_X_SD2, .share = 0.16},
  {.name = "vamp-sx-lrsrev", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .rev_pol = 1, .fsr = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_SD20, .share = 0.14},
  {.name = "vamp-sx-lpo", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .lpo = 1, .sp = FOF_SP_ARITY, .fsr = 1, .der = 1,
   .awr_age = 2, .awr_wt = 3, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_SGT4, .share = 0.14},
  {.name = "vamp-sx-sos", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_SD2, .share = 0.12},
  {.name = "vamp-sx-slsq", .select = CNF_SELECT_VAMP_10, .avatar = 0, .sup = 1,
   .discount = 1, .lrs = 1, .s2a = 10000, .slsq = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_X_ST5, .share = 0.10},
};
// Vampire 5.0.1 tha=off slices for TFA and TXF arithmetic problems.
static const FofPpCfg FOF_SUP_TFA_NOAX[] = {
  {.name = "tfa-tgt", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .tgt = 1, .spb = FOF_SPB_UNITS, .kws = FOF_KWS_PRECEDENCE,
   .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.34},
  {.name = "tfa-lpo-sos", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .lpo = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .urr = 2,
   .fsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.28},
  {.name = "tfa-n10", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .s2a = 10000, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.20},
  {.name = "tfa-lpo", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .lpo = 1, .fsr = 1, .der = 1,
   .awr_age = 16, .awr_wt = 1, .goal_tier = -1, .sine = 512, .share = 0.18},
};
// TFA stage lists, by attempt name with their shares of the stage: the
// attempts of FOF_SUP_VAMP and FOF_SUP_TFA_NOAX that a per-attempt sweep of
// the TFA problems found strongest on each encoding, where the full lists
// give them too short a slice (docs/ATP/typed_first_order.md).
typedef struct {
  const char *name;
  double      share;
} FofPick;
static const FofPick FOF_SUP_TFA_AX2[] = {   // --tfa-axioms=2
  {"vamp-lpo-sac", 0.4}, {"vamp-lpo-rev", 0.3}, {"vamp-sos", 0.3},
};
static const FofPick FOF_SUP_TFA_NAT[] = {   // --tff-guards=2 --tfa-axioms=1
  {"tfa-lpo-sos", 0.35}, {"vamp-lpo-sac", 0.35}, {"tfa-lpo", 0.30},
};

// The picked attempts in order, each with its pick's share; out holds n.
static size_t fof_sup_picks(const FofPick *picks, size_t n, FofPpCfg *out) {
  const FofPpCfg *lists[2] = {FOF_SUP_VAMP, FOF_SUP_TFA_NOAX};
  size_t sizes[2] = {sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0],
                     sizeof FOF_SUP_TFA_NOAX / sizeof FOF_SUP_TFA_NOAX[0]};
  size_t m = 0;
  for (size_t i = 0; i < n; i++) {
    const FofPpCfg *hit = NULL;
    for (size_t l = 0; l < 2u && hit == NULL; l++) {
      for (size_t k = 0; k < sizes[l] && hit == NULL; k++) {
        if (strcmp(lists[l][k].name, picks[i].name) == 0) {
          hit = &lists[l][k];
        }
      }
    }
    if (hit != NULL) {
      out[m] = *hit;
      out[m].share = picks[i].share;
      m++;
    }
  }
  return m;
}
// Dedicated EPR / ground schedule matching Vampire 5.0.1 CASC EPR slices.
static const FofPpCfg FOF_SUP_EPR[] = {
  {.name = "epr-n10", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.28},
  {.name = "epr-bce", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .sp = FOF_SP_OCCURRENCE, .bce = 1, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.20},
  {.name = "epr-prec", .select = CNF_SELECT_VAMP_2, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .kws = FOF_KWS_PRECEDENCE, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .share = 0.14},
  {.name = "epr-urr-sac", .select = CNF_SELECT_MAXIMAL_NEG, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .urr = 2, .fsr = 1, .der = 1,
   .awr_age = 1, .awr_wt = 128, .goal_tier = -1, .sine = -1, .share = 0.12},
  {.name = "epr-ott-21", .select = CNF_SELECT_NEG_LARGEST, .avatar = 0, .sup = 1,
   .discount = 0, .fsr = 0, .der = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.10},
  {.name = "epr-dis-sac", .select = CNF_SELECT_VAMP_10, .avatar = 1, .sac = 1, .sup = 1,
   .discount = 1, .fsr = 1, .bsr = 1, .der = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.08},
  {.name = "epr-lpo", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .lrs = 1, .lpo = 1, .fsr = 0, .der = 1, .awr_age = 1, .awr_wt = 16,
   .goal_tier = -1, .sine = -1, .share = 0.06},
};
// Formula-SInE multi-strategy Vampire portfolio (--fof-sup-only=vamp-sine):
// prunes large axiom sets at formula level once (tol=1.0, depth=20, gt=8),
// then races complementary derivation-depth age-queue strategies in-process.
static const FofPpCfg FOF_SUP_VAMP_SINE[] = {
  {.name = "vamp-s-n10", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .age_depth = 1, .awr_age = 1, .awr_wt = 4,
   .goal_tier = -1, .sine = -1, .share = 0.18},
  {.name = "vamp-s-sos", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 0, .sup = 1,
   .discount = 1, .sos = FOF_SOS_ACTIVE_AXIOMS, .fsr = 1, .unfold_defs = 1,
   .awr_age = 1, .awr_wt = 1, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .share = 0.18},
  {.name = "vamp-s-rev", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .rev_pol = 1, .age_depth = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.20},
  {.name = "vamp-s-lrg", .select = CNF_SELECT_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .unfold_defs = 1, .age_depth = 1, .awr_age = 3, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.12},
  {.name = "vamp-s-urr", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .urr = 2, .no_br = 1, .age_depth = 1, .awr_age = 1, .awr_wt = 1,
   .goal_tier = -1, .sine = -1, .share = 0.22},
  {.name = "vamp-s-n10w", .select = CNF_SELECT_NEG_EQ_LARGEST_ANY, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .age_depth = 1, .awr_age = 1, .awr_wt = 50, .nwc100 = 200u,
   .goal_tier = -1, .sine = -1, .share = 0.10},
};
static const AtpSineOptions FOF_SINE_URR1 = {1.5f, 1u, 0u, 0u, 0u};
static const AtpSineOptions FOF_SINE_URR2 = {2.2f, 1u, 8u, 0u, 0u};
static const FofPpCfg FOF_SUP_SINE_URR[] = {
  {.name = "vamp-urr1", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .der = 1, .urr = 2, .no_br = 1, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .awr_age = 1, .awr_wt = 4, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_URR1, .share = 0.50},
  {.name = "vamp-urr2", .select = CNF_SELECT_NEG_EQ_LARGEST, .avatar = 1, .sup = 1,
   .discount = 1, .fsr = 1, .der = 1, .urr = 2, .no_br = 1, .sos = FOF_SOS_ACTIVE_AXIOMS,
   .awr_age = 1, .awr_wt = 16, .goal_tier = -1, .sine = -1, .input_eq_resolution = 1u,
   .formula_sine = &FOF_SINE_URR2, .share = 0.50},
};
static const FofPpCfg FOF_SUP_PREDICATES = {
  .name = "sup-pred", .select = CNF_SELECT_NONE, .avatar = 1, .sup = 1,
  .discount = 1, .awr_age = 1, .awr_wt = 4, .goal_tier = -1,
  .sine = -1, .share = 1.0, .predicate_cone = 1,
};
static const FofPpCfg FOF_SUP_SINE = {
  .name = "sup-sine", .select = CNF_SELECT_NONE, .avatar = 1, .sup = 1,
  .discount = 1, .awr_age = 1, .awr_wt = 4, .goal_tier = -1,
  .sine = -1, .share = 1.0, .input_eq_resolution = 1u,
};

enum { FOF_MEPO_DEFAULT_LIMIT = 32 };

static int fof_relevance_run(FolClause **cls, const u8 *ccnj, int ncl,
                             FofRelevance relevance, int fsr, int sos, const FofOrder *order) {
  FofPpCfg cfg = FOF_SUP_SINE;
  cfg.name = relevance.mepo_limit > 0 ? "sup-mepo" : "sup-sine";
  if (!g_cli_relevance_ranked) {
    cfg.formula_sine = relevance.sine;
    cfg.formula_mepo = relevance.mepo_limit;
  }
  cfg.fsr = fsr;
  cfg.sos = sos;
  fof_apply_order(&cfg, order);
#ifndef THVM_TPTP_EMBEDDED
  fof_apply_cli_overrides(&cfg);
#endif
  return fof_clausal_prepass(cls, ccnj, ncl, &cfg);
}

static int fof_sup_mode(void) {
  return (int)fof_env_long("THVM_ATP_FOF_SUP", 0);
}

static u32 fof_uint_option(const char *env, const char *flag, u32 fallback, u32 minimum) {
  const char *value = getenv(env);
  if (value == NULL) {
    return fallback;
  }
  char *end;
  unsigned long long parsed = strtoull(value, &end, 10);
  if (value[0] < '0' || value[0] > '9' || *end != '\0' ||
      parsed < minimum || parsed > UINT32_MAX) {
    char why[128];
    snprintf(why, sizeof why, "%s must be an integer from %u to 4294967295", flag, minimum);
    tp_giveup(why);
    return 0;
  }
  return (u32)parsed;
}

static int fof_sine_tolerance_ok(double tol) {
  return tol == -1.0 || (tol >= 1.0 && tol <= FLT_MAX);
}

static FofRelevance fof_requested_relevance(AtpSineOptions *sine) {
  const char *only = getenv("THVM_ATP_FOF_SUP_ONLY");
  FofRelevance result = {0};
  if (only == NULL || fof_sup_mode() <= 0) {
    return result;
  }
  if (strcmp(only, "sup-mepo") == 0) {
    result.mepo_limit = fof_uint_option("THVM_ATP_FOF_MEPO_LIMIT", "fof-mepo-limit",
                                       FOF_MEPO_DEFAULT_LIMIT, 1u);
  } else if (strcmp(only, "sup-sine") == 0 || strcmp(only, "vamp-sine") == 0) {
    *sine = (strcmp(only, "vamp-sine") == 0)
              ? (AtpSineOptions){.tolerance = 1.0f, .depth = 20u, .generality = 8u}
              : FOF_SINE_DEFAULT;
    const char *value = getenv("THVM_ATP_FORMULA_SINE_TOLERANCE");
    if (value != NULL) {
      char *end;
      double tolerance = strtod(value, &end);
      if (*end != '\0' || !fof_sine_tolerance_ok(tolerance)) {
        tp_giveup("formula-sine-tolerance must be -1 or a finite number at least 1");
      }
      sine->tolerance = (float)tolerance;
    }
    sine->depth = fof_uint_option("THVM_ATP_FORMULA_SINE_DEPTH", "formula-sine-depth",
                                  sine->depth, 0u);
    sine->generality = fof_uint_option("THVM_ATP_FORMULA_SINE_GENERALITY", "formula-sine-generality",
                                       sine->generality, 0u);
    sine->included_only = (u8)(fof_env_long("THVM_ATP_FORMULA_SINE_INCLUDED", 0) != 0);
    long gtg = fof_env_long("THVM_ATP_FORMULA_SINE_GTG", 0);
    if (gtg < FOF_GTG_OFF || gtg > FOF_GTG_POSITION) {
      tp_giveup("formula-sine-gtg must be 0 (off) to 5 (position)");
    }
    sine->goal_guess = (u8)gtg;
    result.sine = sine;
  }
  return result;
}

static int fof_sup_run(FolClause **cls, const u8 *ccnj, int ncl) {
  // THVM_ATP_FOF_SUP_ONLY=<name>: one attempt alone, with the whole wall;
  // =env: one attempt the THVM_FOL_* knobs configure (the tuning entry).
  const char *only = getenv("THVM_ATP_FOF_SUP_ONLY");
  FofOrder order = fof_order_env();
  if (only != NULL && strcmp(only, FOF_SUP_PREDICATES.name) == 0) {
    FofPpCfg cfg = FOF_SUP_PREDICATES;
    fof_apply_order(&cfg, &order);
    return fof_clausal_prepass(cls, ccnj, ncl, &cfg);
  }
  AtpSineOptions sine;
  FofRelevance relevance = fof_requested_relevance(&sine);
  int is_vamp_sine = (only != NULL && strcmp(only, "vamp-sine") == 0);
  if (!is_vamp_sine && (relevance.sine != NULL || relevance.mepo_limit > 0)) {
    long fsr = fof_env_long("THVM_FOL_FSR", 0);
    return fof_relevance_run(cls, ccnj, ncl, relevance, fsr == 1 || fsr == 2 ? (int)fsr : 0, 0, &order);
  }
  if (only != NULL && strcmp(only, "env") == 0) {
    FofPpCfg c;
    fof_pp_cfg_env(&c);
    c.name = "env";
    c.share = 1.0;
    return fof_clausal_prepass(cls, ccnj, ncl, &c);
  }
  const FofPpCfg *sched = FOF_SUP_SCHEDULE;
  int n = (int)(sizeof FOF_SUP_SCHEDULE / sizeof FOF_SUP_SCHEDULE[0]);
  int is_vamp = 0;
  FofPpCfg picked[4];
  if (is_vamp_sine) {
    sched = FOF_SUP_VAMP_SINE;
    n = (int)(sizeof FOF_SUP_VAMP_SINE / sizeof FOF_SUP_VAMP_SINE[0]);
    only = NULL;
    is_vamp = 1;
  } else if (only != NULL && strcmp(only, "vamp-urr-sine") == 0) {
    sched = FOF_SUP_SINE_URR;
    n = (int)(sizeof FOF_SUP_SINE_URR / sizeof FOF_SUP_SINE_URR[0]);
    only = NULL;
    is_vamp = 1;
  } else if (only != NULL && strcmp(only, "vamp") == 0) {
    sched = FOF_SUP_VAMP;
    n = (int)(sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0]);
    only = NULL;
    is_vamp = 1;
  } else if (only != NULL && strcmp(only, "tfa") == 0) {
    sched = FOF_SUP_TFA_NOAX;
    n = (int)(sizeof FOF_SUP_TFA_NOAX / sizeof FOF_SUP_TFA_NOAX[0]);
    only = NULL;
    is_vamp = 1;
  } else if (only != NULL && (strcmp(only, "tfa-ax2") == 0 || strcmp(only, "tfa-nat") == 0)) {
    n = only[4] == 'n'
        ? (int)fof_sup_picks(FOF_SUP_TFA_NAT, sizeof FOF_SUP_TFA_NAT / sizeof FOF_SUP_TFA_NAT[0], picked)
        : (int)fof_sup_picks(FOF_SUP_TFA_AX2, sizeof FOF_SUP_TFA_AX2 / sizeof FOF_SUP_TFA_AX2[0], picked);
    sched = picked;
    only = NULL;
    is_vamp = 1;
  } else if (only != NULL && strncmp(only, "tfa-", 4) == 0) {
    sched = FOF_SUP_TFA_NOAX;
    n = (int)(sizeof FOF_SUP_TFA_NOAX / sizeof FOF_SUP_TFA_NOAX[0]);
    is_vamp = 1;
  } else if (only != NULL && strcmp(only, "epr") == 0) {
    sched = FOF_SUP_EPR;
    n = (int)(sizeof FOF_SUP_EPR / sizeof FOF_SUP_EPR[0]);
    only = NULL;
    is_vamp = 1;
  } else if (only != NULL && strncmp(only, "vamp-", 5) == 0) {
    sched = FOF_SUP_VAMP;
    n = (int)(sizeof FOF_SUP_VAMP / sizeof FOF_SUP_VAMP[0]);
    is_vamp = 1;
  }
  double wall0 = g_cli_wall_sec - (cli_wall_now() - g_cli_main_t0);
  double total = 0.0;
  for (int k = 0; k < n; k++) {
    total += sched[k].share;
  }
  double min_left = is_vamp ? 0.05 : 0.5;
  for (int k = 0; k < n; k++) {
    FofPpCfg c = sched[k];
    if (only != NULL && strcmp(only, c.name) != 0) continue;
    double left = g_cli_wall_sec - (cli_wall_now() - g_cli_main_t0);
    if (left < min_left) break;
    double want = (only != NULL) ? left : c.share / total * wall0;
    c.share = (want < left && k + 1 < n) ? want / left : 1.0;
    if (is_vamp_sine && !g_cli_relevance_ranked) {
      c.formula_sine = relevance.sine;
    }
    fof_apply_order(&c, &order);
#ifndef THVM_TPTP_EMBEDDED
    if (only != NULL) {
      fof_apply_cli_overrides(&c);
    }
#endif
    if (fof_clausal_prepass(cls, ccnj, ncl, &c)) return 1;
  }
  return 0;
}

#ifndef THVM_TPTP_EMBEDDED
// --- deferred pre-pass ---------------------------------------------------
static FolClause **g_fof_pp_cls = NULL;
static u8         *g_fof_pp_ccnj = NULL;
static int         g_fof_pp_ncl = 0;
static int         g_fof_pp_pending = 0;
static jmp_buf     g_fof_pp_oom_jb;

static void cli_proof_write(FILE *out, const char *text, size_t len);   // szs.c

static int fof_prepass_enabled(void) {
  const char *e = getenv("THVM_ATP_FOF_SAT");
  return !(e != NULL && atol(e) <= 0);
}

// Run the deferred pre-pass (once) with at least `min_frac` of the
// remaining wall; releases the clause set.  1 = refuted.
static int fof_prepass_run(double min_frac) {
  if (!g_fof_pp_pending) return 0;
  g_fof_pp_pending = 0;
  g_tp_giveup_hook = NULL;
  thvm_heap_exhausted = 0;
  thvm_heap_exhaust_jmp = &g_fof_pp_oom_jb;
  if (setjmp(g_fof_pp_oom_jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    tp_giveup("FOF clausification exhausted the term heap "
              "(raise --heap-cells)");
  }
  g_fof_pp_min_frac = min_frac;
  FofPpCfg cfg;
  fof_pp_cfg_env(&cfg);
  int r = fof_clausal_prepass(g_fof_pp_cls, g_fof_pp_ccnj, g_fof_pp_ncl, &cfg);
  g_fof_pp_min_frac = 0.0;
  thvm_heap_exhaust_jmp = NULL;
  for (int c = 0; c < g_fof_pp_ncl; c++) fol_clause_free(g_fof_pp_cls[c]);
  free(g_fof_pp_cls); free(g_fof_pp_ccnj);
  g_fof_pp_cls = NULL; g_fof_pp_ccnj = NULL; g_fof_pp_ncl = 0;
  if (r) g_cli_fof_satref = 1;
  return r;
}

// The pre-pass refutation IS the result: status line (+ the recorded
// proof under --proof), as main prints it for a front-end win.
static void fof_prepass_report(void) {
  if (g_cli_szs_wanted)
    printf("%% SZS status %s for %s\n",
           g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable", g_cli_probpath);
  if (g_cli_want_proof && g_cli_prepass_proof != NULL)
    cli_proof_write(stdout, g_cli_prepass_proof, strlen(g_cli_prepass_proof));
  fflush(stdout);
}

static void fof_prepass_fallback(void) {
  if (fof_prepass_run(0.95)) {
    fof_prepass_report();
    exit(0);
  }
}

// The superposition lane on the clausified set, ahead of any encoding:
// the attempt schedule takes the whole slice, and a refutation is the
// slice's answer.  At level 2 Horn input, the equational lanes' fragment,
// exits fast instead, freeing the slot.
static void fof_sup_lane(FolClause **cls, const u8 *ccnj, int ncl, int oe_sat) {
  int nonhorn = 0;
  for (int c = 0; c < ncl; c++) {
    if (cls[c]->n_lits == 0u) {
      return;   // an empty clause: pass B decides the input outright
    }
    if (fol_is_tautology(cls[c])) {
      continue;
    }
    u32 npos = 0u;
    for (u32 i = 0; i < cls[c]->n_lits; i++) {
      npos += (cls[c]->lits[i].sign == 0u);
    }
    nonhorn |= (npos > 1u);
  }
  if (!nonhorn && fof_sup_mode() == 2) {
    tp_giveup(TP_GATE_SUP_HORN);
  }
  if (oe_sat) {
    tp_giveup("satisfiable in the one-element interpretation");
  }
  thvm_heap_exhausted = 0;
  thvm_heap_exhaust_jmp = &g_fof_pp_oom_jb;
  if (setjmp(g_fof_pp_oom_jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    tp_giveup("the clausal search exhausted the term heap "
              "(raise --heap-cells)");
  }
  int r = fof_sup_run(cls, ccnj, ncl);
  thvm_heap_exhaust_jmp = NULL;
  if (!r) {
    tp_giveup("sup slice: no refutation");
  }
  g_cli_fof_satref = 1;
  fof_prepass_report();
  exit(0);
}

#endif

static void fof_trivial_proof(void) {
  char *bufp = NULL;
  size_t plen = 0;
  FILE *ms = open_memstream(&bufp, &plen);
  if (ms != NULL) {
    fprintf(ms, "%% SZS output start Proof for %s\n", g_cli_probpath);
    int ok = prov_emit_cnf(ms, g_prov_trivial_cnf);
    if (ok && g_prov_cnf[g_prov_trivial_cnf].text != NULL &&
        strcmp(g_prov_cnf[g_prov_trivial_cnf].text, "$false") != 0)
      fprintf(ms, "cnf(refute_0, plain, $false, "
                  "inference(evaluation, [status(thm)], [c%d])).\n",
              g_prov_trivial_cnf);
    fprintf(ms, "%% SZS output end Proof for %s\n", g_cli_probpath);
    fclose(ms);
    prepass_save_proof(bufp, ok, 1);
  }
}

// --- the front-end ------------------------------------------------------
// Next fof( / cnf( record keyword at an identifier boundary, scanning
// forward from p (quote-aware); NULL at the end.  One pass over the
// text in total -- the old per-record strstr for BOTH keywords rescanned
// the rest of a fof-only file for "cnf(" every record (quadratic: 25k
// records x 27MB on the BIO knowledge base).
static const char *fof_next_record(const char *text, const char *p, int *is_cnf) {
  for (; *p != '\0'; p++) {
    if (*p == '\'' || *p == '"') {
      const char *e = tp_quote_end(p);
      if (e == NULL) return NULL;
      p = e;
      continue;
    }
    if ((p[0] == 'f' && p[1] == 'o' && p[2] == 'f' && p[3] == '(') ||
        (p[0] == 'c' && p[1] == 'n' && p[2] == 'f' && p[3] == '(')) {
      if (p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')) {
        *is_cnf = (p[0] == 'c');
        return p;
      }
    }
  }
  return NULL;
}

// Clausified-clause arrays, grown together.
static void fof_cls_reserve(FolClause ***cls, u8 **ccnj, int **cls_rec,
                            int *cap, int need) {
  if (need < *cap) return;
  int ncap = (*cap == 0) ? 4096 : *cap;
  while (ncap <= need) ncap *= 2;
  // Each array is stored as it grows: the lane that gives up frees them.
  FolClause **nc = (FolClause **)realloc(*cls, (size_t)ncap * sizeof(FolClause *));
  if (nc == NULL) {
    tp_giveup("OOM in FOF front-end");
  }
  *cls = nc;
  u8 *nj = (u8 *)realloc(*ccnj, (size_t)ncap);
  if (nj == NULL) {
    tp_giveup("OOM in FOF front-end");
  }
  *ccnj = nj;
  if (cls_rec != NULL && *cls_rec != NULL) {
    int *nr = (int *)realloc(*cls_rec, (size_t)ncap * sizeof(int));
    if (nr == NULL) tp_giveup("OOM in FOF front-end");
    *cls_rec = nr;
  }
  *cap = ncap;
}

// --- equality resolution with deletion (Vampire erd) ----------------------
// Vampire's default preprocessing (Shell/EqResWithDeletion.cpp) on every
// input clause: X != t | C with X not in t becomes C{X->t}, until no such
// literal is left.  The two are equivalent, so a saturation still answers
// for the problem.  A clause is never emptied: X != t alone stays for the
// saturation to refute.  pre[c], when pre is not NULL, keeps clause c as
// it was, for the proof's cnf record ahead of the erd step.  Returns how
// many clauses changed.
static int fof_erd_inputs(FolClause **cls, int ncl, FolClause **pre) {
  int changed = 0;
  for (int c = 0; c < ncl; c++) {
    int did = 0;
    for (;;) {
      FolClause *cl = cls[c];
      u32        var = 0u, hit = cl->n_lits;
      Term       val = 0;
      for (u32 j = 0; cl->n_lits > 1u && j < cl->n_lits && hit == cl->n_lits; j++) {
        FolLit l = cl->lits[j];
        if (!l.sign || !fol_atom_is_eq(l.atom)) {
          continue;
        }
        Term t0 = term_ctr_at(l.atom, 0u);
        Term t1 = term_ctr_at(l.atom, 1u);
        if (vpp_is_var(t0) && !vpp_has_var(t1, term_ext(t0))) {
          var = term_ext(t0);
          val = t1;
          hit = j;
        } else if (vpp_is_var(t1) && !vpp_has_var(t0, term_ext(t1))) {
          var = term_ext(t1);
          val = t0;
          hit = j;
        }
      }
      if (hit == cl->n_lits) {
        break;
      }
      FolClause *r = vpp_erd_result(cl, hit, var, val);
      if (r == NULL) {
        break;
      }
      if (pre != NULL && pre[c] == NULL) {
        pre[c] = cl;
      } else {
        fol_clause_free(cl);
      }
      cls[c] = r;
      did = 1;
    }
    changed += did;
  }
  return changed;
}

// --- unused predicate definitions (Vampire updr) ---------------------------
// Vampire removes a definition ![X..]: (p(X..) <=> F) of a predicate that no
// other unit uses (Shell/PredicateDefinition.cpp: p's arguments are distinct
// variables, F does not use p and has no other free variable), and repeats
// while a removal leaves another definition unused.  Here the removal
// decides whether a problem is unit-equational: the records go only when
// every clause left is a unit equation, and the in-process portfolio then
// runs its unit-equality schedule (KLE100+1's leq).  A definition of an
// otherwise unused predicate is a conservative extension, so a refutation
// or a saturation of the rest answers for the problem.
typedef struct { Term t; u8 exit; } FofUdTask;
static FofUdTask *g_ud_task = NULL;
static u32        g_ud_task_cap = 0u;
static int        g_fof_udefs_dropped = 0;

// The distinct predicates of formula f (symbol indices, stamped `mark` in
// seen[]) appended to *list; -1 on OOM.
static int fof_ud_preds(Term f, u32 *seen, u32 mark, u32 **list, u32 *n, u32 *cap) {
  u32 nt = 0u;
  FOL_RESERVE(g_ud_task, g_ud_task_cap, nt);
  g_ud_task[nt++] = (FofUdTask){f, 0u};
  while (nt > 0u) {
    Term x = g_ud_task[--nt].t;
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(x);
    if (fol_is_connective(lab)) {
      u32 first = (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) ? 1u : 0u;
      u32 k = term_ctr_n(x);
      FOL_RESERVE(g_ud_task, g_ud_task_cap, nt + k);
      for (u32 i = first; i < k; i++) {
        g_ud_task[nt++] = (FofUdTask){term_ctr_at(x, i), 0u};
      }
      continue;
    }
    int ix = fol_label_is_eq(lab) ? -1 : pc_ix_of(lab);
    if (ix < 0 || seen[ix] == mark) {
      continue;
    }
    seen[ix] = mark;
    if (*n >= *cap) {
      u32 ncap = (*cap == 0u) ? 16u : 2u * *cap;
      u32 *nl = (u32 *)realloc(*list, (size_t)ncap * sizeof(u32));
      if (nl == NULL) {
        return -1;
      }
      *list = nl;
      *cap = ncap;
    }
    (*list)[(*n)++] = (u32)ix;
  }
  return 0;
}

// Per variable id: the mark of the head arguments, and how many binders
// of the walk in progress bind it.  Kept, like the clausifier's tables,
// in fol_scratch_realloc memory: an in-process reload resets the solve's
// allocator under tp_fof_load.
static u32 *g_ud_argv = NULL;
static u32 *g_ud_bound = NULL;
static u32  g_ud_vcap = 0u;
// The stamp fof_ud_head writes into g_ud_argv.  The table outlives each
// caller and each solve, so a stamp is never reused.
static u32  g_ud_mark = 0u;

static int fof_ud_fit(u32 id) {
  if (id < g_ud_vcap) {
    return 1;
  }
  u32 ncap = (g_ud_vcap == 0u) ? 256u : g_ud_vcap;
  while (ncap <= id) {
    ncap *= 2u;
  }
  u32 *na = (u32 *)fol_scratch_realloc(g_ud_argv, (size_t)ncap * sizeof(u32));
  if (na == NULL) {
    return 0;
  }
  g_ud_argv = na;
  u32 *nb = (u32 *)fol_scratch_realloc(g_ud_bound, (size_t)ncap * sizeof(u32));
  if (nb == NULL) {
    return 0;
  }
  g_ud_bound = nb;
  memset(g_ud_argv + g_ud_vcap, 0, (size_t)(ncap - g_ud_vcap) * sizeof(u32));
  memset(g_ud_bound + g_ud_vcap, 0, (size_t)(ncap - g_ud_vcap) * sizeof(u32));
  g_ud_vcap = ncap;
  return 1;
}

// Does F (the side of the equivalence that is not the head) have a free
// variable that is no head argument (g_ud_argv[id] != mark)?  1 also on OOM.
static int fof_ud_extra_free(Term rhs, u32 mark) {
  u32 nt = 0u;
  FOL_RESERVE(g_ud_task, g_ud_task_cap, nt);
  g_ud_task[nt++] = (FofUdTask){rhs, 0u};
  int extra = 0;
  while (nt > 0u) {
    FofUdTask k = g_ud_task[--nt];
    Term x = k.t;
    if (k.exit) {
      g_ud_bound[term_ext(term_ctr_at(x, 0u))]--;
      continue;
    }
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      if (!fof_ud_fit(id) || (g_ud_bound[id] == 0u && g_ud_argv[id] != mark)) {
        extra = 1;
      }
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(x);
    u32 n = term_ctr_n(x);
    u32 first = 0u;
    if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
      Term v = term_ctr_at(x, 0u);
      if (term_tag(v) != TAG_FVR || !fof_ud_fit(term_ext(v))) {
        extra = 1;
        continue;
      }
      g_ud_bound[term_ext(v)]++;
      FOL_RESERVE(g_ud_task, g_ud_task_cap, nt + 1u);
      g_ud_task[nt++] = (FofUdTask){x, 1u};
      first = 1u;
    }
    FOL_RESERVE(g_ud_task, g_ud_task_cap, nt + n);
    for (u32 i = n; i-- > first;) {
      g_ud_task[nt++] = (FofUdTask){term_ctr_at(x, i), 0u};
    }
  }
  return extra;
}

// The head predicate (symbol index) when f is a definition in Vampire's
// sense (PredicateDefinition::scan, tryGetDef): ![X..]: (L <=> F) or
// (F <=> L), L the literal p(X..) or ~p(X..) over distinct variables, p
// not in F, F's free variables among the X..; else -1.  *side_out is the
// equivalence argument L is, *neg_out 1 when L is negative.
static int fof_ud_head(Term f, u32 *seen, u32 *seen_mark, u32 *side_out, u8 *neg_out) {
  while (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_ALL) {
    f = term_ctr_at(f, 1u);
  }
  if (term_tag(f) != TAG_CTR || term_ext(f) != FOL_LAB_IFF) {
    return -1;
  }
  for (u32 side = 0u; side < 2u; side++) {
    Term head = term_ctr_at(f, side);
    Term rhs = term_ctr_at(f, 1u - side);
    u8 neg = 0u;
    if (term_tag(head) == TAG_CTR && term_ext(head) == FOL_LAB_NOT) {
      head = term_ctr_at(head, 0u);
      neg = 1u;
    }
    if (term_tag(head) != TAG_CTR || fol_is_connective(term_ext(head)) ||
        fof_updr_protected(term_ext(head))) {
      continue;
    }
    int p = pc_ix_of(term_ext(head));
    if (p < 0) {
      continue;
    }
    u32 mark = ++g_ud_mark;
    int args_ok = 1;
    for (u32 i = 0u; i < term_ctr_n(head) && args_ok; i++) {
      Term a = term_ctr_at(head, i);
      if (term_tag(a) != TAG_FVR || !fof_ud_fit(term_ext(a)) ||
          g_ud_argv[term_ext(a)] == mark) {
        args_ok = 0;
      } else {
        g_ud_argv[term_ext(a)] = mark;
      }
    }
    if (!args_ok) {
      continue;
    }
    (*seen_mark)++;
    u32 *list = NULL, n = 0u, cap = 0u;
    int bad = fof_ud_preds(rhs, seen, *seen_mark, &list, &n, &cap) < 0;
    free(list);
    if (!bad && seen[p] != *seen_mark && !fof_ud_extra_free(rhs, mark)) {
      if (side_out != NULL) {
        *side_out = side;
      }
      if (neg_out != NULL) {
        *neg_out = neg;
      }
      return p;
    }
  }
  return -1;
}

// Remove the unused predicate definitions when that leaves only unit
// equations; the clause arrays are compacted in place.  Returns the new
// clause count.
static int fof_drop_unused_defs_ueq(FolClause **cls, u8 *ccnj, int *cls_rec, u8 *lane_drop,
                                    int ncl) {
  g_fof_udefs_dropped = 0;
  if (g_fof_updr_off) {
    return ncl;
  }
  int nform = g_oe_nform;
  if (nform <= 0 || g_oe_form[nform - 1].clause_end != ncl || pc_nsyms <= 0) {
    return ncl;
  }
  int nonueq = 0;
  for (int c = 0; c < ncl; c++) {
    nonueq += !(cls[c]->n_lits == 1u && fol_atom_is_eq(cls[c]->lits[0].atom));
  }
  if (nonueq == 0) {
    return ncl;
  }
  u32 ns = (u32)pc_nsyms;
  u32 *seen = (u32 *)calloc(ns, sizeof(u32));
  u32 *rec_cnt = (u32 *)calloc(ns, sizeof(u32));
  int *def_of = (int *)malloc((size_t)ns * sizeof(int));
  int *head_of = (int *)malloc((size_t)nform * sizeof(int));
  u8 *drop = (u8 *)calloc((size_t)nform, 1u);
  int *work = (int *)malloc((size_t)nform * sizeof(int));
  u32 *list = NULL, nl = 0u, lcap = 0u;
  int out = ncl;
  if (seen == NULL || rec_cnt == NULL || def_of == NULL || head_of == NULL || drop == NULL ||
      work == NULL) {
    goto done;
  }
  for (u32 i = 0u; i < ns; i++) {
    def_of[i] = -1;
  }
  u32 seen_mark = 0u;
  // Every record that leaves a clause other than a unit equation has to
  // go, so it has to be the one definition of its head; a definition
  // always leaves a clause with its head predicate.
  for (int r = 0, start = 0; r < nform; r++) {
    int end = g_oe_form[r].clause_end;
    head_of[r] = -1;
    for (int c = start; c < end; c++) {
      if (!(cls[c]->n_lits == 1u && fol_atom_is_eq(cls[c]->lits[0].atom))) {
        int p = fof_ud_head(g_oe_form[r].formula, seen, &seen_mark, NULL, NULL);
        if (p < 0 || def_of[p] >= 0) {
          goto done;
        }
        def_of[p] = r;
        head_of[r] = p;
        break;
      }
    }
    start = end;
  }
  for (int r = 0; r < nform; r++) {
    seen_mark++;
    nl = 0u;
    if (fof_ud_preds(g_oe_form[r].formula, seen, seen_mark, &list, &nl, &lcap) < 0) {
      goto done;
    }
    for (u32 i = 0u; i < nl; i++) {
      rec_cnt[list[i]]++;
    }
  }
  int nw = 0;
  for (int r = 0; r < nform; r++) {
    if (head_of[r] >= 0 && rec_cnt[head_of[r]] == 1u) {
      work[nw++] = r;
      drop[r] = 1u;
    }
  }
  int ndrop = 0;
  while (nw > 0) {
    int r = work[--nw];
    ndrop++;
    seen_mark++;
    nl = 0u;
    if (fof_ud_preds(g_oe_form[r].formula, seen, seen_mark, &list, &nl, &lcap) < 0) {
      goto done;
    }
    for (u32 i = 0u; i < nl; i++) {
      u32 q = list[i];
      rec_cnt[q]--;
      int d = def_of[q];
      if (rec_cnt[q] == 1u && d >= 0 && !drop[d]) {
        drop[d] = 1u;
        work[nw++] = d;
      }
    }
  }
  if (ndrop == 0) {
    goto done;
  }
  for (int r = 0, start = 0; r < nform; r++) {
    int end = g_oe_form[r].clause_end;
    for (int c = start; c < end && !drop[r]; c++) {
      if (!(cls[c]->n_lits == 1u && fol_atom_is_eq(cls[c]->lits[0].atom))) {
        goto done;
      }
    }
    start = end;
  }
  int k = 0;
  for (int r = 0, start = 0; r < nform; r++) {
    int end = g_oe_form[r].clause_end;
    for (int c = start; c < end; c++) {
      if (drop[r]) {
        fol_clause_free(cls[c]);
        continue;
      }
      cls[k] = cls[c];
      ccnj[k] = ccnj[c];
      if (cls_rec != NULL) {
        cls_rec[k] = cls_rec[c];
      }
      if (lane_drop != NULL) {
        lane_drop[k] = lane_drop[c];
      }
      if (g_oe_nmdef != NULL) {
        g_oe_nmdef[k] = g_oe_nmdef[c];
      }
      k++;
    }
    start = end;
    g_oe_form[r].clause_end = k;
  }
  g_fof_udefs_dropped = ndrop;
  out = k;
done:
  free(seen);
  free(rec_cnt);
  free(def_of);
  free(head_of);
  free(drop);
  free(work);
  free(list);
  return out;
}

// --- predicate definitions by polarity (Vampire updr) ----------------------
// Vampire's unused predicate definition removal on the formulas, before
// clausification (Shell/PredicateDefinition.cpp: scan, tryGetDef,
// PredData::isEliminable, eliminatePredicateDefinition, makeImplFromDef).
// An occurrence under an equivalence counts for both polarities.  When the
// one such occurrence of p is the head of its definition (fof_ud_head) and
// p occurs elsewhere with at most one polarity, the definition keeps only
// the half that polarity can use: F => p when p occurs only negatively,
// p => F when only positively; and it goes when p occurs nowhere else.  The
// body then counts with the half's polarity, which can free the body's own
// predicates (PUZ077+1's westof, then duewest and vert, then west and
// north).  The kept half follows from the definition, and a model of the
// rest extends to p by p := F, which keeps the one-polarity occurrences
// true, so a saturation still answers.  The given-clause lanes clausify the
// kept half alone (PUZ077+1: 203 clauses and no Skolem function where both
// halves give 884 clauses and 73 Skolem functions of up to 2 arguments);
// every other consumer reads the other half too, so the clause set as a
// whole says what the input says and a finite model of it is one of the
// input's.

typedef struct {
  Term kept;    // the half the given-clause lanes keep, 0 when the record stays whole
  Term other;   // the other half
  u8   gone;    // a definition of a predicate used nowhere else: the lanes leave it out
} FofPdRec;

typedef struct { Term t; i32 pol; } FofPdTask;
static FofPdTask *g_pd_task = NULL;
static u32        g_pd_task_cap = 0u;

// Add `add` to cnt[3 * symbol + {0 positive, 1 negative, 2 both}] for every
// predicate atom of f, at polarity pol.
static void fof_pd_count(Term f, i32 pol, i32 add, u32 *cnt) {
  u32 nt = 0u;
  FOL_RESERVE(g_pd_task, g_pd_task_cap, nt);
  g_pd_task[nt++] = (FofPdTask){f, pol};
  while (nt > 0u) {
    FofPdTask k = g_pd_task[--nt];
    Term x = k.t;
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(x);
    if (!fol_is_connective(lab)) {
      int ix = fof_updr_protected(lab) ? -1 : pc_ix_of(lab);
      if (ix >= 0) {
        cnt[3u * (u32)ix + (k.pol > 0 ? 0u : k.pol < 0 ? 1u : 2u)] += (u32)add;
      }
      continue;
    }
    u32 n = term_ctr_n(x);
    FOL_RESERVE(g_pd_task, g_pd_task_cap, nt + n);
    switch (lab) {
      case FOL_LAB_NOT:
        g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, 0u), -k.pol};
        break;
      case FOL_LAB_IMP:
        g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, 0u), -k.pol};
        g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, 1u), k.pol};
        break;
      case FOL_LAB_IFF:
        g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, 0u), 0};
        g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, 1u), 0};
        break;
      case FOL_LAB_ALL:
      case FOL_LAB_EX:
        g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, 1u), k.pol};
        break;
      default:
        for (u32 i = 0; i < n; i++) {
          g_pd_task[nt++] = (FofPdTask){term_ctr_at(x, i), k.pol};
        }
        break;
    }
  }
}

// The two halves of the definition f, ![X..]: (A <=> B) with the head at
// argument `side`: ![X..]: (head => body) and ![X..]: (body => head), the
// first one into *kept when head_first.
static void fof_pd_halves(Term f, u32 side, u8 head_first, Term *kept, Term *other) {
  u32 nv = 0u;
  Term g = f;
  while (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_ALL) {
    nv++;
    g = term_ctr_at(g, 1u);
  }
  Term head = term_ctr_at(g, side);
  Term body = term_ctr_at(g, 1u - side);
  Term a = fol_mk_imp(head, body);
  Term b = fol_mk_imp(body, head);
  Term *vars = (Term *)malloc(sizeof(Term) * (nv + 1u));
  if (vars == NULL) {
    tp_giveup("OOM in FOF front-end");
  }
  g = f;
  for (u32 i = 0; i < nv; i++) {
    vars[i] = term_ctr_at(g, 0u);
    g = term_ctr_at(g, 1u);
  }
  for (u32 i = nv; i-- > 0u;) {
    a = fol_mk_all(vars[i], a);
    b = fol_mk_all(vars[i], b);
  }
  free(vars);
  *kept = head_first ? a : b;
  *other = head_first ? b : a;
}

// Per formula of f[0..n), what the given-clause lanes keep of it; NULL
// when every formula stays whole.  *nhalf and *ngone count the definitions
// cut to a half and left out.
static FofPdRec *fof_pd_records(const Term *f, int n, int *nhalf, int *ngone) {
  *nhalf = *ngone = 0;
  u32 ns = (pc_nsyms > 0) ? (u32)pc_nsyms : 0u;
  if (n <= 0 || ns == 0u) {
    return NULL;
  }
  u32 *cnt = (u32 *)calloc(3u * (size_t)ns, sizeof(u32));
  int *def_of = (int *)malloc((size_t)ns * sizeof(int));
  u8 *enq = (u8 *)calloc((size_t)ns, 1u);
  u32 *stack = (u32 *)malloc((size_t)ns * sizeof(u32));
  u32 *seen = (u32 *)calloc((size_t)ns, sizeof(u32));
  u32 *side = (u32 *)calloc((size_t)n, sizeof(u32));
  u8 *neg = (u8 *)calloc((size_t)n, 1u);
  u32 *list = NULL, nl = 0u, lcap = 0u;
  FofPdRec *res = NULL;
  if (cnt == NULL || def_of == NULL || enq == NULL || stack == NULL || seen == NULL ||
      side == NULL || neg == NULL) {
    goto done;
  }
  for (u32 q = 0; q < ns; q++) {
    def_of[q] = -1;
  }
  for (int r = 0; r < n; r++) {
    fof_pd_count(f[r], 1, 1, cnt);
  }
  u32 seen_mark = 0u;
  int ndef = 0;
  for (int r = 0; r < n; r++) {
    int q = fof_ud_head(f[r], seen, &seen_mark, &side[r], &neg[r]);
    if (q >= 0 && def_of[q] < 0) {
      def_of[q] = r;
      ndef++;
    }
  }
  if (ndef == 0) {
    goto done;
  }
#define FOF_PD_ELIMINABLE(q)                                                \
  (def_of[q] >= 0 && cnt[3u * (q) + 2u] == 1u &&                            \
   (cnt[3u * (q)] == 0u || cnt[3u * (q) + 1u] == 0u))
  u32 nst = 0u;
  for (u32 q = 0; q < ns; q++) {
    if (FOF_PD_ELIMINABLE(q)) {
      enq[q] = 1u;
      stack[nst++] = q;
    }
  }
  while (nst > 0u) {
    u32 q = stack[--nst];
    enq[q] = 0u;
    if (!FOF_PD_ELIMINABLE(q)) {
      continue;
    }
    int r = def_of[q];
    def_of[q] = -1;
    if (res == NULL) {
      res = (FofPdRec *)calloc((size_t)n, sizeof(FofPdRec));
      if (res == NULL) {
        goto done;
      }
    }
    fof_pd_count(f[r], 1, -1, cnt);
    if (cnt[3u * q] == 0u && cnt[3u * q + 1u] == 0u) {
      res[r].gone = 1u;
      (*ngone)++;
    } else {
      u8 fwd = cnt[3u * q + 1u] == 0u;
      fof_pd_halves(f[r], side[r], (u8)(fwd != neg[r]), &res[r].kept, &res[r].other);
      fof_pd_count(res[r].kept, 1, 1, cnt);
      (*nhalf)++;
    }
    seen_mark++;
    nl = 0u;
    if (fof_ud_preds(f[r], seen, seen_mark, &list, &nl, &lcap) < 0) {
      break;
    }
    for (u32 i = 0; i < nl; i++) {
      u32 m = list[i];
      if (!enq[m] && FOF_PD_ELIMINABLE(m)) {
        enq[m] = 1u;
        stack[nst++] = m;
      }
    }
  }
#undef FOF_PD_ELIMINABLE
done:
  free(cnt);
  free(def_of);
  free(enq);
  free(stack);
  free(seen);
  free(side);
  free(neg);
  free(list);
  if (res != NULL && *nhalf == 0 && *ngone == 0) {
    free(res);
    res = NULL;
  }
  return res;
}

// A record as pass A1 of tp_fof_load read it.
typedef struct {
  Term        f, orig;     // the formula to refute from (a conjecture negated) and as read
  const char *body;        // the record's text, its name first
  size_t      nm_len;
  int         rec_ix;      // provenance record, -1 without --proof
  u32         n_rec;
  int         is_conj, conj_mark;
  char        role[32];
} FofRead;

// The clausified set as pass A2 grows it.
typedef struct {
  FolClause **cls;
  u8         *ccnj;
  int        *cls_rec;
  int         cap, ncl;
  u8         *drop;        // per clause: left out of the given-clause lanes (fof_pd_records)
  int         drop_cap;
  u8         *nmdef;
  int         nmdef_cap;
} FofSink;

static u8 fof_pg_naming_definition(const FolClause *c, u32 start, u32 end) {
  for (u32 i = 0; i < c->n_lits; i++) {
    FolLit lit = c->lits[i];
    if (lit.sign && term_tag(lit.atom) == TAG_CTR) {
      u32 aux = term_ext(lit.atom) - FOL_LAB_TSEITIN_BASE;
      if (aux >= start && aux < end) {
        return 1u;
      }
    }
  }
  return 0u;
}

static u32 fof_newcnf_part(FolClause **cls, u32 n);
static void fof_newcnf_arrange(FofSink *s, int first, const FofRead *q);

// Clausify g0, a formula of record q, into the sink.  Nested equivalences
// whose NNF would explode are named first (fol_name_iff); each definition
// is clausified as a formula of its own.  rec is the provenance record g0's
// clauses cite (-1 none), staged with is_conj and orig; t_pd, when set, is
// g0 as fof_pd_records cut it from the record's formula.  drop marks the
// clauses as left out of the given-clause lanes.
static void fof_sink_formula(FofSink *s, const FofRead *q, Term g0, int rec, int is_conj,
                             Term orig, Term t_pd, u8 drop) {
  Term *nm_def = NULL, *nm_kept = NULL, ennf = 0;
  u32 n_nm = 0u;
  u32 nm_ts0 = g_fol_tseitin_next;
  int mode = fof_cnf_mode();
  u32 nm = fof_naming_threshold();
  Term named = g0;
  int first = s->ncl;
  u8 vampire = mode >= FOF_CNF_VAMPIRE;
  u8 replay = vampire || fof_env_long("THVM_ATP_FOF_NAMING_REPLAY", 0) != 0;
  if (mode == FOF_CNF_NEWCNF || mode == FOF_CNF_VAMPIRE_NEW) {
    named = fol_name_newcnf_opts(g0, nm, &ennf, &nm_def, &nm_kept, &n_nm,
                                replay, PC_LAB_TRUE, PC_LAB_FALSE);
  } else if ((mode == FOF_CNF_NAMING || mode == FOF_CNF_VAMPIRE) && nm > 0u) {
    Term gv = replay ? fol_simplify_true_false(g0, PC_LAB_TRUE, PC_LAB_FALSE) : g0;
    named = fol_name_vampire_opts(gv, nm, &ennf, &nm_def, &nm_kept, &n_nm, replay);
  }
  if (n_nm == 0u) {
    named = fol_name_iff(g0, FOF_IFF_NAME_ATOMS, &nm_def, &n_nm);
    ennf = 0;
    nm_kept = NULL;
  } else {
    vampire = 0u;   // the names were read in Vampire's order already
  }
  if (n_nm > 0u && (g_cli_verbose || getenv("THVM_TPTP_TRACE") != NULL)) {
    fprintf(stderr, "TPTP: record %.*s: %u subformula(s) named\n",
            (int)(q->nm_len < 96 ? q->nm_len : 96), q->body, n_nm);
  }
  int nm_first = g_prov_nrec;
  for (u32 k = 1u; rec >= 0 && g_prov_on && k <= n_nm; k++) {
    char dname[32];
    int dn = snprintf(dname, sizeof dname, "nm%u", nm_ts0 + k - 1u);
    prov_rec_new(dname, (size_t)dn, "plain", "", 0);
  }
  // Vampire's unit list holds a formula's definitions before it, the last
  // one first (Naming::introduceDefinition, Preprocess::naming).
  for (u32 at = 0; at <= n_nm; at++) {
    u32 k = mode >= FOF_CNF_VAMPIRE ? n_nm - at : at;
    Term g = (k == 0u) ? named : nm_kept != NULL ? nm_kept[k - 1u] : nm_def[k - 1u];
    if (vampire) {
      g = fol_vampire_order(g);
    }
    u32 sk0 = g_fol_skolem_next;
    u32 ts0 = g_fol_tseitin_next;
    Term nnf = 0, sk = 0;
    u32 nc = 0;
    int rec_tseitin = 0;
    FolClause **recc = fof_clausify_one(g, &nnf, &sk, &nc, &rec_tseitin);
    if (fol_labels_exhausted()) {
      char why[160];
      snprintf(why, sizeof why, "clausification exhausted the Skolem/definition "
               "label space (%u Skolem, %u definition labels)",
               g_fol_skolem_next, g_fol_tseitin_next);
      tp_giveup(why);
    }
    if (recc == NULL) {
      char why[256];
      snprintf(why, sizeof why, "clausification failed (record %.*s%s)",
               (int)(q->nm_len < 96 ? q->nm_len : 96), q->body,
               rec_tseitin ? ", Tseitin" : "");
      tp_giveup(why);
    }
    if (fof_newcnf_on()) {
      nc = fof_newcnf_part(recc, nc);
    }
    int crec = rec;
    if (rec >= 0 && k == 0u) {
      prov_rec_stage(rec, is_conj, orig, nnf, sk, sk0, g_fol_skolem_next,
                     ts0, g_fol_tseitin_next, rec_tseitin);
      if (t_pd != 0) {
        g_prov_rec[rec].t_pd = t_pd;
        g_prov_rec[rec].pd_on = 1;
      }
      if (n_nm > 0u) {
        g_prov_rec[rec].t_named = named;
        g_prov_rec[rec].t_ennf = ennf;
        g_prov_rec[rec].nm_def0 = nm_first;
        g_prov_rec[rec].nm_ndef = (int)n_nm;
      }
    } else if (rec >= 0 && g_prov_on) {
      crec = nm_first + (int)k - 1;
      if (crec < g_prov_nrec) {
        prov_rec_stage(crec, 0, nm_def[k - 1u], nnf, sk, sk0, g_fol_skolem_next,
                       ts0, g_fol_tseitin_next, rec_tseitin);
        prov_rec_names_of(crec, rec);
        g_prov_rec[crec].nm_sym = nm_ts0 + k;
        g_prov_rec[crec].nm_first = nm_first;
        if (nm_kept != NULL && nm_kept[k - 1u] != nm_def[k - 1u]) {
          g_prov_rec[crec].t_pd = nm_kept[k - 1u];
          g_prov_rec[crec].pd_on = 1;
          g_prov_rec[crec].pd_naming = 1;
        }
      }
    }
    int pg_named = rec_tseitin && nm > 0u && (mode == FOF_CNF_PG || mode == FOF_CNF_NAMING);
    for (u32 i = 0; i < nc; i++) {
      fof_cls_reserve(&s->cls, &s->ccnj, &s->cls_rec, &s->cap, s->ncl);
      if ((drop || s->drop != NULL) && s->drop_cap < s->cap) {
        u8 *nd = (u8 *)realloc(s->drop, (size_t)s->cap);
        if (nd == NULL) tp_giveup("OOM in FOF front-end");
        memset(nd + s->drop_cap, 0, (size_t)(s->cap - s->drop_cap));
        s->drop = nd;
        s->drop_cap = s->cap;
      }
      s->cls[s->ncl] = recc[i];
      s->ccnj[s->ncl] = (u8)q->conj_mark;
      if (s->cls_rec != NULL) s->cls_rec[s->ncl] = crec;
      if (s->drop != NULL) s->drop[s->ncl] = drop;
      // A PG definition contains the negation of its fresh auxiliary predicate.
      u8 nmdef = k > 0u || (pg_named && fof_pg_naming_definition(recc[i], ts0, g_fol_tseitin_next));
      if ((nmdef || s->nmdef != NULL) && s->nmdef_cap < s->cap) {
        u8 *defs = realloc(s->nmdef, (size_t)s->cap);
        if (defs == NULL) {
          tp_giveup("OOM in FOF front-end");
        }
        memset(defs + s->nmdef_cap, 0, (size_t)(s->cap - s->nmdef_cap));
        s->nmdef = defs;
        s->nmdef_cap = s->cap;
      }
      if (nmdef) {
        s->nmdef[s->ncl] = (u8)(1u + (k & 1u));   // apart from the next definition's
      }
      s->ncl++;
    }
    free(recc);
  }
  if (fof_newcnf_on()) {
    fof_newcnf_arrange(s, first, q);
  }
}

static jmp_buf g_fof_oom_jb;

// Clausification abandons at the wall: the fol walkers' poll hook jumps
// to tp_fof_load's recovery point, which gives up.
static int g_fof_wall_hit = 0;

static void fof_fe_poll(void) {
  if (cli_fe_late()) {
    g_fof_wall_hit = 1;
    longjmp(g_fof_oom_jb, 1);
  }
}

#include "fof_lane.c"

// Upper bound on the distinct symbols of the text: every distinct word
// that is not a variable (record names and role words included).  Only
// consulted when the text could hold more symbols than the default
// label range.
static int fof_symbol_bound(const char *text) {
  size_t len = strlen(text);
  if (len < 2u * (size_t)PC_MAX_SYMS) return 0;
  u32 cap = 1u << 18;
  const char **key = NULL;
  u32 *klen = NULL;
  int n = 0;
  for (;;) {
    key = (const char **)calloc(cap, sizeof(char *));
    klen = (u32 *)calloc(cap, sizeof(u32));
    if (key == NULL || klen == NULL) tp_giveup("OOM in FOF front-end");
    n = 0;
    int full = 0;
    int depth = 0, field = 0;
    for (const char *p = text; *p != '\0' && !full; ) {
      if (*p == '%') {
        while (*p != '\0' && *p != '\n') p++;
        continue;
      }
      if (*p == '\'' || *p == '"') {
        char q = *p++;
        const char *w = p;
        while (*p != '\0' && *p != q) {
          if (*p == '\\' && p[1] != '\0') p++;
          p++;
        }
        u32 l = (u32)(p - w);
        if (*p == q) p++;
        if (q == '\'' && depth > 0 && field == 2 && l > 0u) {
          u32 sl = (u32)(tp_name_hash(w, l) & (cap - 1u));
          while (key[sl] != NULL && !(klen[sl] == l && memcmp(key[sl], w, l) == 0))
            sl = (sl + 1u) & (cap - 1u);
          if (key[sl] == NULL) {
            key[sl] = w; klen[sl] = l; n++;
            if (2u * (u32)n > cap) full = 1;
          }
        }
        continue;
      }
      // A bracket nests like a parenthesis: the comma of ![X,Y] does not
      // end the formula field.
      if (*p == '(' || *p == '[') {
        if (depth == 0) field = 0;
        depth++;
        p++;
        continue;
      }
      if (*p == ')' || *p == ']') {
        if (depth > 0) depth--;
        p++;
        continue;
      }
      if (*p == ',' && depth == 1) {
        field++;
        p++;
        continue;
      }
      if (!(isalnum((unsigned char)*p) || *p == '_' || *p == '$')) { p++; continue; }
      const char *w = p;
      while (isalnum((unsigned char)*p) || *p == '_' || *p == '$') p++;
      if (depth == 0 || field != 2) continue;   // skip record kind/name/role/annotations
      if (isupper((unsigned char)*w) || *w == '_') continue;   // variable
      u32 l = (u32)(p - w);
      u32 sl = (u32)(tp_name_hash(w, l) & (cap - 1u));
      while (key[sl] != NULL && !(klen[sl] == l && memcmp(key[sl], w, l) == 0))
        sl = (sl + 1u) & (cap - 1u);
      if (key[sl] == NULL) {
        key[sl] = w; klen[sl] = l; n++;
        if (2u * (u32)n > cap) full = 1;
      }
    }
    free(key); free(klen);
    if (!full) break;
    cap *= 2u;
  }
  return n;
}

#include "fof_equations.c"

#ifndef THVM_TPTP_EMBEDDED
static int fof_choose_branch_positive(FolClause *cl, int c, const int *pos_src, int npos) {
  if (!g_fof_split_child) {
    if (fof_split_mode() > 0) {
      fof_split_scan_or(cl, c, pos_src, npos);
    }
    return -1;
  }
  int j = g_fof_split_nor++;
  if (j >= g_fof_split_nchoice) {
    tp_giveup("fof-split branch: or-clause count drifted");
  }
  int pick = g_fof_split_choice[j];
  if (pick < 0 || pick >= npos) {
    tp_giveup("fof-split branch: pick out of range");
  }
  if (g_prov_on) {
    int six = prov_split_new(cl, c, j, pick, pos_src[pick]);
    g_cur_prov_kind = (six >= 0) ? PROV_SPLIT : PROV_NONE;
    g_cur_prov_ix   = (six >= 0) ? six : 0;
  }
  return pick;
}
#endif

// Set by the typed front end (tff_erase.c) for a problem with
// arithmetic: registers its interpreted symbols with src/fol/arith.c
// once the clause set is interned.  Consumed by the next tp_fof_load.
static void (*g_fof_arith_attach)(void) = NULL;

// Set when the problem is past the label range and positive
// (fmb_positive_claim, tools/atp_cli/fmb.c): Satisfiable without a parse.
static int g_fmb_positive_sat = 0;
static int fmb_positive_claim(const char *text);

#ifndef THVM_TPTP_EMBEDDED
static void fmb_lane(FolClause **cls, int ncl, const char *text);
static void epr_lane(FolClause **cls, int ncl, const char *text);
#endif

// The portfolio takes the clauses directly. A standalone completion
// process passes a destination for the equational encoding instead.
static void tp_fof_load_raw(TpProblem *tp, const char *text, FolClause ***clauses,
                            u8 **goals_out, int *count) {
  if (tp != NULL) {
    thvm_init();
  }
  g_cli_fof_applied = 1;
  g_fmb_positive_sat = 0;
  pc_sym_reset();
  fol_set_tyeq_range(0u, 0u);
  fol_arith_reset();
  void (*arith_attach)(void) = g_fof_arith_attach;
  g_fof_arith_attach = NULL;
  if (g_te_native_neq > 0) {
    u32 lo = PC_NOT_FOUND;
    for (int i = 0; i < g_te_native_neq; i++) {
      u32 lab = pc_intern(g_te_native_eq[i]);
      if (i == 0) lo = lab;
    }
    if (lo != PC_NOT_FOUND && g_te_native_neq < PC_LOW_SYMS) {
      fol_set_tyeq_range(lo, lo + (u32)g_te_native_neq);
    }
  }
  g_vpp_ndeclared = 0u;
  for (int i = 0; i < g_te_norder; i++) {
    vpp_declare(pc_intern(g_te_order[i].name), g_te_order[i].pred);
  }
  fol_reset_skolem();
  fol_reset_tseitin();   // aux labels run per-problem, across records
  free(g_fof_pd.drop);
  g_fof_pd = (FofPd){0};
  prov_def_reset();      // definition symbols are declared once per problem
  g_fof_or_used = g_fof_eq_used = g_fof_not_used = 0;
  g_fof_or_ncl = g_fof_tseitin_recs = 0;
  g_fof_split_nor = g_fof_split_unfit = g_fof_split_pending = 0;
#ifndef THVM_TPTP_EMBEDDED
  if (tp != NULL) {
    fof_split_read_branch();
  }
#endif
  // A signature past the default label range (the BIO knowledge base:
  // ~81k symbols) takes labels above the connectives; the Skolem and
  // Tseitin families move up past them first.
  {
    int nsym = fof_symbol_bound(text);
    if (nsym > PC_MAX_SYMS - 256) {
      nsym += 256;
      u32 floor = (nsym > PC_LOW_SYMS)
                    ? PC_LAB_EXT + (u32)(nsym - PC_LOW_SYMS) : 0x10000u;
      if (!pc_sym_extend(nsym) || !fol_set_label_floor(floor)) {
        if (fmb_positive_claim(text)) {
          if (tp == NULL) {
            *clauses = NULL;
            *goals_out = NULL;
            *count = 0;
          }
          return;
        }
        tp_giveup("problem exceeds symbol bound");
      }
    }
  }
  thvm_heap_exhausted = 0;
  thvm_heap_exhaust_jmp = &g_fof_oom_jb;
  g_fof_wall_hit = 0;
  if (setjmp(g_fof_oom_jb) != 0) {
    thvm_heap_exhaust_jmp = NULL;
    fol_set_poll(NULL);
    if (g_fof_wall_hit) {
      tp_giveup("FOF clausification reached the wall");
    }
    tp_giveup("FOF clausification exhausted the term heap "
              "(raise --heap-cells)");
  }
  fol_set_poll(fof_fe_poll);

  // Pass A: parse every record (A1), then clausify (A2).  Terms persist
  // (no engine session runs before serialization, so nothing moves the
  // heap).
  FolClause **cls = NULL;
  u8 *ccnj = NULL;
  int cls_cap = 0;
  if (g_fof_gtg_cache.clauses != NULL) {
    fof_sine_cache_invalidate();
  }
  g_oe_nform = 0;
  free(g_oe_nmdef);
  g_oe_nmdef = NULL;
  g_oe_role_bad = 0;
  // --proof: conversion-lineage capture (record chain + per-clause
  // source-record map for the emitted cnf(c<k>, ...) layer).
  g_prov_on = g_cli_want_proof;
  int *cls_rec = NULL;
  if (g_prov_on) {
    cls_rec = (int *)malloc(sizeof(int));
    if (cls_rec == NULL) g_prov_on = 0;
  }
  int ncl = 0;
  int n_conjectures = 0;
  // Pass A1: parse every record.
  FofRead *rd = NULL;
  int nrd = 0, rd_cap = 0;
  const char *p = text;
  for (u32 n_rec = 0;; n_rec++) {
    if ((n_rec & 63u) == 0u) {
      cli_fe_check("FOF clausification");
    }
    int rec_is_cnf = 0;
    const char *rec = fof_next_record(text, p, &rec_is_cnf);
    if (rec == NULL) break;
    p = rec + 4;
    int depth = 1;
    const char *body = p;
    while (*p != '\0' && depth > 0) {
      if (*p == '\'' || *p == '"') {
        const char *e = tp_quote_end(p);
        p = (e != NULL) ? e + 1 : p + strlen(p);
        continue;
      }
      if (*p == '(') depth++;
      else if (*p == ')') depth--;
      p++;
    }
    if (depth != 0) tp_giveup("unbalanced parentheses in TPTP record");
    size_t blen = (size_t)(p - body - 1);
    // split off role (arg 2) and formula (arg 3) at top-level commas;
    // trailing annotation args are legal and ignored.
    int d = 0, commas = 0;
    const char *role = NULL, *form = NULL;
    size_t role_len = 0, form_len = 0;
    for (size_t i = 0; i < blen; i++) {
      char c = body[i];
      if (c == '(' || c == '[') d++;
      else if (c == ')' || c == ']') d--;
      else if (c == ',' && d == 0) {
        commas++;
        if (commas == 1) role = body + i + 1;
        else if (commas == 2) {
          role_len = (size_t)(body + i - role);
          form = body + i + 1;
          form_len = blen - i - 1;
        } else if (commas == 3) {
          form_len = (size_t)(body + i - form);
          break;
        }
      }
    }
    if (form == NULL) tp_giveup("malformed TPTP record (need name, role, formula)");
    if (commas == 2) form_len = blen - (size_t)(form - body);
    // The name ends at the comma before the role, untrimmed: fof(n, role, ...).
    size_t nm_len = (size_t)(role - 1 - body);
    while (role_len > 0 && isspace((unsigned char)*role)) { role++; role_len--; }
    while (role_len > 0 && isspace((unsigned char)role[role_len - 1])) role_len--;
    char rolebuf[32];
    snprintf(rolebuf, sizeof rolebuf, "%.*s",
             (int)(role_len < 31 ? role_len : 31), role);
    char *fbuf = (char *)malloc(form_len + 1);
    if (fbuf == NULL) tp_giveup("OOM in FOF front-end");
    memcpy(fbuf, form, form_len);
    fbuf[form_len] = '\0';
    int rec_ix = -1;
    if (g_prov_on) {
      rec_ix = prov_rec_new(body, nm_len, rolebuf, fbuf, rec_is_cnf);
      if (rec_ix >= 0) {
        g_prov_rec[rec_ix].input = n_rec + 1u;
      }
    }
    PcParse scope;
    Term f = pc_parse_formula(fbuf, &scope);
    free(fbuf);
    if (f == 0) {
      char why[256];
      snprintf(why, sizeof why, "cannot parse a TPTP formula (record %.*s: %s)",
               (int)(nm_len < 96 ? nm_len : 96), body,
               pc_err != NULL ? pc_err : "syntax");
      tp_giveup(why);
    }
    if (pc_nsyms >= pc_sym_limit - 1) tp_giveup("problem exceeds symbol bound");
    int is_conj = (strcmp(rolebuf, "conjecture") == 0);
    // THVM_FOL_HYP_GOAL=0: a hypothesis is marked 2, apart from the
    // conjecture, as Vampire reads it: an assumption, whose descendants
    // are no goal clauses (Kernel/Inference.hpp:826) yet stay in the set
    // of support.
    int conj_mark = (is_conj || strcmp(rolebuf, "negated_conjecture") == 0) ? 1
                    : strcmp(rolebuf, "hypothesis") != 0              ? 0
                    : fof_env_long("THVM_FOL_HYP_GOAL", 1) != 0       ? 1 : 2;
    if (is_conj) {
      if (++n_conjectures > 1) tp_giveup("multiple conjecture records");
      g_cli_fof_conjecture = 1;
    }
    f = pc_close(f);                     // TPTP: free variables are universal
    Term orig_f = f;
    if (is_conj) f = fol_mk_not(f);      // refutation: negate the conjecture
    if (!fof_oe_role_ok(rolebuf)) g_oe_role_bad = 1;
    if (rec_ix >= 0) prov_rec_names(rec_ix, pc_vname, scope.nv);
    if (nrd >= rd_cap) {
      rd_cap = (rd_cap == 0) ? 1024 : 2 * rd_cap;
      FofRead *nr = (FofRead *)realloc(rd, sizeof *rd * (size_t)rd_cap);
      if (nr == NULL) tp_giveup("OOM in FOF front-end");
      rd = nr;
    }
    rd[nrd] = (FofRead){f, orig_f, body, nm_len, rec_ix, n_rec, is_conj, conj_mark, {0}};
    memcpy(rd[nrd].role, rolebuf, sizeof rd[nrd].role);
    nrd++;
  }
  g_lemma_orig_nsyms = pc_nsyms;
  // Pass A2: the definitions by polarity over every formula, then the
  // clauses.  Clausify WITHOUT resetting the Skolem counter (fresh across
  // records).
  int pd_half = 0, pd_gone = 0;
  FofPdRec *pd = NULL;
  if (!g_fof_updr_off) {
    Term *rd_f = malloc(sizeof(Term) * ((size_t)nrd + 1u));
    if (rd_f == NULL) {
      tp_giveup("OOM in FOF front-end");
    }
    for (int i = 0; i < nrd; i++) {
      rd_f[i] = rd[i].f;
    }
    pd = fof_pd_records(rd_f, nrd, &pd_half, &pd_gone);
    free(rd_f);
  }
  if (pd != NULL && (g_cli_verbose || getenv("THVM_TPTP_TRACE") != NULL)) {
    fprintf(stderr, "TPTP: predicate definitions by polarity: %d cut to a half, %d left "
            "out of the given-clause lanes\n", pd_half, pd_gone);
  }
  FofSink sink = {.cls = cls, .ccnj = ccnj, .cls_rec = cls_rec, .cap = cls_cap};
  for (int i = 0; i < nrd; i++) {
    if ((i & 63) == 0) cli_fe_check("FOF clausification");
    const FofRead *q = &rd[i];
    if (g_oe_nform >= g_oe_cap) {
      int ncap = (g_oe_cap == 0) ? 1024 : 2 * g_oe_cap;
      FofInputRecord *nf = realloc(g_oe_form, sizeof *nf * (size_t)ncap);
      if (nf == NULL) tp_giveup("OOM in FOF front-end");
      g_oe_form = nf;
      g_oe_cap = ncap;
    }
    u8 sine_seed = strcmp(q->role, "axiom") != 0 && strcmp(q->role, "definition") != 0 &&
                   strcmp(q->role, "lemma") != 0 && strcmp(q->role, "theorem") != 0 &&
                   strcmp(q->role, "corollary") != 0 && strcmp(q->role, "plain") != 0;
    Term kept = (pd != NULL) ? pd[i].kept : 0;
    fof_sink_formula(&sink, q, kept != 0 ? kept : q->f, q->rec_ix, q->is_conj, q->orig, kept,
                     (u8)(pd != NULL && pd[i].gone));
    if (kept != 0) {
      int drec = -1;
      if (q->rec_ix >= 0 && g_prov_on) {
        char dname[32];
        int dn = snprintf(dname, sizeof dname, "pd%d", q->rec_ix);
        drec = prov_rec_new(dname, (size_t)dn, "plain", "", 0);
        if (drec >= 0) {
          g_prov_rec[drec].pd_parent = q->rec_ix + 1;
          prov_rec_names_of(drec, q->rec_ix);
        }
      }
      fof_sink_formula(&sink, q, pd[i].other, drec, 0, pd[i].other, 0, 1u);
    }
    u8 vampire_axiom = strcmp(q->role, "axiom") == 0 || strcmp(q->role, "plain") == 0 ||
                       strcmp(q->role, "definition") == 0;
    u8 hypothesis = strcmp(q->role, "hypothesis") == 0;
    u8 assumption = hypothesis || strcmp(q->role, "theorem") == 0 || strcmp(q->role, "lemma") == 0;
    const char *intro = g_prov_nintro > 0 ? prov_intro_source_n(q->body, q->nm_len) : NULL;
    u8 theory_axiom = intro != NULL && strcmp(intro, "introduced(theory_axiom, [])") == 0;
    g_oe_form[g_oe_nform++] = (FofInputRecord){q->f, sink.ncl, q->rec_ix, sine_seed,
                                               tp_rec_in_main(q->n_rec), vampire_axiom,
                                               hypothesis, assumption, theory_axiom,
                                               fof_tag_definition(q->f, intro), (u8)q->is_conj,
                                               (u8)q->conj_mark};
  }
  free(pd);
  free(rd);
  cls = sink.cls;
  ccnj = sink.ccnj;
  cls_rec = sink.cls_rec;
  cls_cap = sink.cap;
  ncl = sink.ncl;
  u8 *pd_drop = sink.drop;
  g_oe_nmdef = sink.nmdef;
  fol_set_poll(NULL);
  if (ncl == 0) tp_giveup("no TPTP records parsed");
  ncl = fof_drop_unused_defs_ueq(cls, ccnj, cls_rec, pd_drop, ncl);
  if (g_fof_udefs_dropped > 0 && (g_cli_verbose || getenv("THVM_TPTP_TRACE") != NULL)) {
    fprintf(stderr, "TPTP: %d unused predicate definition(s) removed: unit equalities left\n",
            g_fof_udefs_dropped);
  }
  FolClause **erd_pre = NULL;
  if (!g_fof_erd_off && g_prov_on) {
    erd_pre = calloc((size_t)ncl + 1u, sizeof(FolClause *));
    if (erd_pre == NULL) {
      tp_giveup("OOM in FOF front-end");
    }
  }
  int n_erd = g_fof_erd_off ? 0 : fof_erd_inputs(cls, ncl, erd_pre);
  g_fof_n_erd = n_erd;
  if (n_erd > 0 && (g_cli_verbose || getenv("THVM_TPTP_TRACE") != NULL)) {
    fprintf(stderr, "TPTP: equality resolution with deletion on %d clause(s)\n", n_erd);
  }
  fof_updr_free(&g_fof_updr);
  if (fof_updr(cls, ncl, NULL, &g_fof_updr) > 0u && !g_fof_updr_off &&
      (g_cli_verbose || getenv("THVM_TPTP_TRACE") != NULL)) {
    fprintf(stderr, "TPTP: pure predicates remove %u clause(s)\n", g_fof_updr.ndrop);
  }
  g_fof_pd = (FofPd){pd_drop, cls, ncl};
  {
    u8 *skind = (u8 *)calloc((size_t)pc_nsyms + 1u, 1u);
    u32 *sarity = (u32 *)calloc((size_t)pc_nsyms + 1u, sizeof(u32));
    g_fof_claim_why = (skind == NULL || sarity == NULL)
                        ? "OOM" : fof_claim_refusal(text, skind, sarity);
    free(skind);
    free(sarity);
  }

#ifndef THVM_TPTP_EMBEDDED
  int oe_sat = 0;
  if (tp != NULL) {
    // --fof-stats: front-end-only probe.  Report, per clausified set,
    // how many clauses have >= 2 variable-disjoint literal components
    // (the AVATAR-lite split shapes) and exit -- no engine, no encoding.
    if (getenv("THVM_ATP_FOF_STATS") != NULL) {
      int wide = 0, nonhorn = 0, split = 0, split_nonhorn = 0;
      int split_input_guards = 0;
      u32 max_comp = 1u;
      for (int c = 0; c < ncl; c++) {
        if (cls[c]->n_lits < 2u) continue;
        wide++;
        int npos = 0;
        for (u32 i = 0; i < cls[c]->n_lits; i++)
          if (!cls[c]->lits[i].sign) npos++;
        if (npos >= 2) nonhorn++;
        u32 m = fol_components(cls[c], NULL, NULL);
        if (m < 2u) continue;
        split++;
        split_input_guards += (int)m;
        if (npos >= 2) split_nonhorn++;
        if (m > max_comp) max_comp = m;
      }
      printf("FOFSTATS file=%s ncl=%d wide=%d nonhorn=%d split=%d "
             "split_nonhorn=%d input_guards=%d max_comp=%u tseitin=%d "
             "chunked=%u\n",
             g_cli_probpath, ncl, wide, nonhorn, split,
             split_nonhorn, split_input_guards, max_comp, g_fof_tseitin_recs,
             g_fol_wide_clauses);
      fflush(stdout);
      exit(0);
    }

    // One-element-model gate on the full clause set, before any encoding
    // (see fof_one_elt_sat).  A verified model IS the answer
    // (fof_one_elt_claim prints it and exits 0); a refused claim still
    // gives up after pass B, as before.  Split children inherit the
    // parent's verdict path.
    oe_sat = !g_fof_split_child && fof_one_elt_sat(cls, ncl) == 1;
    if (oe_sat) fof_one_elt_claim(text);
    if (getenv("THVM_ATP_ONE_ELT_PROBE") != NULL) {
      char why[160];
      snprintf(why, sizeof why, "one-element probe: %s (%d record(s) via "
               "Tseitin)",
               oe_sat ? "model found, claim refused" : "no one-element model",
               g_fof_tseitin_recs);
      tp_giveup(why);
    }
    // The fmb lane: finite models of size 1, 2, ... (fmb.c).
    fmb_lane(cls, ncl, text);
  }

#endif

  if (arith_attach != NULL) {
    arith_attach();
  }
  if (fol_sorted() || g_cli_tfa) {
    tff_native_sorts(cls, ncl);
  }
  // Fresh names: the pc_intern table now holds every problem symbol.
  fof_fresh_const(g_fof_true_name, sizeof g_fof_true_name);
  fof_fresh_const(g_fof_false_name, sizeof g_fof_false_name);
  fof_fresh_const(g_fof_ifeq_name, sizeof g_fof_ifeq_name);
  fof_fresh_const(g_fof_or_name, sizeof g_fof_or_name);
  fof_fresh_const(g_fof_eq_name, sizeof g_fof_eq_name);
  fof_fresh_const(g_fof_not_name, sizeof g_fof_not_name);
  fof_fresh_prefix(g_fof_sk_prefix, sizeof g_fof_sk_prefix);
  fof_fresh_prefix(g_fof_def_prefix, sizeof g_fof_def_prefix);

  // Conversion-lineage serialization: fresh symbol-family prefixes are
  // final and the stage terms are still live.
  if (g_prov_on) prov_serialize_all(cls, cls_rec, ncl, erd_pre);
  if (erd_pre != NULL) {
    for (int c = 0; c < ncl; c++) {
      if (erd_pre[c] != NULL) fol_clause_free(erd_pre[c]);
    }
    free(erd_pre);
  }
  free(cls_rec);
  if (tp == NULL) {
    for (int c = 0; c < ncl; c++) {
      cli_fe_check("trivial clausal refutation");
      int empty = 1;
      for (u32 j = 0; j < cls[c]->n_lits; j++) {
        const FolLit *l = &cls[c]->lits[j];
        u32 lab = (term_tag(l->atom) == TAG_CTR) ? term_ext(l->atom) : 0u;
        if (!(lab == PC_LAB_TRUE && l->sign) && !(lab == PC_LAB_FALSE && !l->sign)) {
          empty = 0;
          break;
        }
      }
      if (empty) {
        g_cli_fof_trivial = 1;
        g_prov_trivial_cnf = c;
        fof_trivial_proof();
        break;
      }
    }
    *clauses = cls;
    *goals_out = ccnj;
    *count = ncl;
    thvm_heap_exhaust_jmp = g_tp_giveup_trap;
    return;
  }
#ifndef THVM_TPTP_EMBEDDED
  // The epr lane (epr.c), its proofs citing the lineage just recorded.
  epr_lane(cls, ncl, text);
  if (fof_sup_mode() > 0 && !g_fof_split_child) {
    fof_sup_lane(cls, ccnj, ncl, oe_sat);
  }

  FofEquationGoals goals = fof_encode_axioms(tp, cls, ccnj, ncl, fof_or_mode(),
                                             fof_choose_branch_positive);
  // One-element-model gate (decided before pass B): a set satisfiable
  // in the one-element interpretation is satisfiable -- give up before
  // ANY lane can run an encoding that would spuriously refute it.
  if (oe_sat) tp_giveup("satisfiable in the one-element interpretation");
  // fof-split fitness (parent): Horn except 1..k or-clauses, every
  // positive ground, branch product bounded.  A fitting shape hands
  // the whole wall to the branch orchestration in main -- including
  // the pre-pass slice below.
  if (!g_fof_split_child && fof_split_mode() > 0 && !g_cli_fof_trivial &&
      !g_fof_split_unfit &&
      g_fof_split_nor >= 1 && g_fof_split_nor <= fof_split_k()) {
    long prod = 1;
    for (int j = 0; j < g_fof_split_nor; j++) {
      prod *= g_fof_split_or[j].width;
      if (prod > FOF_SPLIT_MAX_BR) break;
    }
    if (prod >= 2 && prod <= FOF_SPLIT_MAX_BR) g_fof_split_pending = 1;
  }
  if (g_fof_split_child && g_fof_split_nor != g_fof_split_nchoice)
    tp_giveup("fof-split branch: or-clause count drifted");
  if (!g_fof_split_child && fof_split_mode() >= 2 && !g_fof_split_pending &&
      !g_cli_fof_trivial)
    tp_giveup("fof-split slice: no k-bounded ground or-split");
  // Non-Horn input: bounded clausal saturation on the original
  // clauses (case analysis lives there, not in any equational
  // encoding).  Under --proof a win emits the recorded resolution
  // refutation with its conversion lineage (prepass_emit_proof).
  // DEFERRED: main runs it (fof_prepass_run) once the encoding is built
  // and curried, with its usual share of the wall; a give-up before that
  // point -- no negative clause, an unrepresentable goal, a curried goal
  // past the side buffer, no negated conjecture -- runs it through the
  // tp_giveup hook with the whole remaining wall instead of ending the
  // lane with the wall unspent.
  int defer_prepass = (g_fof_or_ncl > 0 && !g_cli_fof_trivial &&
                       !g_fof_split_pending && fof_prepass_enabled());
  if (defer_prepass) {
    g_fof_pp_cls = cls;
    g_fof_pp_ccnj = ccnj;
    g_fof_pp_ncl = ncl;
    g_fof_pp_pending = 1;
    g_tp_giveup_hook = fof_prepass_fallback;
  }
  if (g_cli_fof_trivial && g_cli_want_proof && g_prov_trivial_cnf >= 0 &&
      g_cli_prepass_proof == NULL && g_prov_cnf != NULL) {
    // Clausification itself derived $false: the whole proof is that
    // record's conversion chain (plus an explicit terminal $false
    // when the clause text is a $true/$false literal simplification).
    fof_trivial_proof();
  }
  int any_ifeq = fof_encode_goal(tp, cls, ccnj, &goals);
  if (!defer_prepass) {
    for (int c = 0; c < ncl; c++) fol_clause_free(cls[c]);
    free(cls); free(ccnj);
  }
  free(goals.negative);
  thvm_heap_exhaust_jmp = NULL;
  fof_encode_signature(tp);
  char orinfo[64] = "";
  if (g_fof_or_ncl > 0)
    snprintf(orinfo, sizeof orinfo, ", %d or-encoded", g_fof_or_ncl);
  char tsinfo[64] = "";
  if (g_fof_tseitin_recs > 0)
    snprintf(tsinfo, sizeof tsinfo, ", %d record(s) via Tseitin",
             g_fof_tseitin_recs);
  char drinfo[64] = "";
  if (g_fof_dropped_n > 0)
    snprintf(drinfo, sizeof drinfo, ", %d oversized clause(s) dropped",
             g_fof_dropped_n);
  fprintf(stderr, "FindProof: FOF/clausal front-end: %d clause(s) -> %d unit "
          "equation(s)%s%s%s%s%s\n", ncl, tp->n_cls,
          any_ifeq ? " (ifeq encoding)" : "",
          orinfo, tsinfo, drinfo,
          g_cli_fof_conjecture ? ", conjecture negated" : "");
#endif
}

#ifndef THVM_TPTP_EMBEDDED
static void tp_fof_load(TpProblem *tp, const char *text) {
  tp_fof_load_raw(tp, text, NULL, NULL, NULL);
}
#endif
