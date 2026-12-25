// Vampire 5.0.1's generating inferences in Vampire's order
// (THVM_FOL_VGEN, cnf_set_vgen).
//
// Vampire numbers a clause when it builds it, and its passive queues
// break ties between equal keys by that number.  For the clausal engine
// to activate clauses in Vampire's order it must build them in Vampire's
// order and number them alike.  This mode reproduces what fixes the
// numbers:
//
// - The given clause's literals are reordered as Vampire's selector
//   leaves them (Kernel/LiteralSelector.cpp:44-89, BestLiteralSelector.hpp
//   :60-75 and :125-205), and the given enters the generating indices
//   before it generates (SaturationAlgorithm.cpp:1097-1182).
// - The generating indices are Vampire's substitution trees
//   (src/fol/vtree.c): BinaryResolutionIndex holds the selected
//   non-equality literals, SuperpositionSubtermIndex the rewritable
//   subterms of selected literals, SuperpositionLHSIndex their usable
//   equation sides (Indexing/LiteralIndex.cpp:35-46,
//   Indexing/TermIndex.cpp:41-72).
// - The rules run in the order of Vampire's composite generating engine:
//   unit resulting resolution, extensionality, binary resolution, factoring,
//   superposition (forward, then backward), equality resolution,
//   equality factoring (SaturationAlgorithm.cpp:1445-1518).  Each meets
//   its partners in retrieval order.
// - A conclusion is built as Vampire builds it: its literal order;
//   variables numbered in order of first application
//   (Kernel/RobSubstitution.cpp:170-193, 480-521); equation sides in
//   TermSharing's order (Indexing/TermSharing.cpp:316-334, a term before
//   a variable, the older term first, the lower variable first);
//   superposition rewriting every occurrence in the whole clause
//   (Kernel/EqHelper.cpp:81-177 with sims=on), or in the rewritten
//   literal only under sims=off (Inferences/Superposition.cpp:378-413).
// - A conclusion takes the next number when it reaches forward
//   simplification, and the passive queues break ties by number.
//
// The term "age" TermSharing orders equation sides by is approximated
// by the order in which this file first builds or sees each term.

#define CNF_VG_OFF FOL_RENAME_OFFSET

typedef struct {
  u32    key;      // (predicate label * 8 + kind) * 2 + negative, ~0u: empty
  VtTree t;
} CnfVgSlot;

#include "term_ids.c"

// Partial redundancy (prc=on): the instances of a clause that a
// generating inference made redundant, each the tuple of its variables'
// values, flattened (CNF_VG_FUN | label, arity; a variable is its id).
#define CNF_VG_FUN 0x80000000u

typedef struct {
  u32 *tok;    u32 n, cap;
  u32 *start;  u32 nt, cap_t;
  u32  nv;
  u32  vars[];
} CnfVgPr;

// A clause waiting in the queue of its activation (cnf_vg_flush): a
// conclusion, or with `simp` what a simplification made of clause pb by
// clause pa (2: pb held all of pa's assumptions), or without `c` the
// stored clause pa, which comes back (cnf_vgen_back).  Its atoms
// are packed in CnfVgen.pk from `at`, or still on the heap
// (CNF_VG_UNPACKED).  It took its number `num` when built; `fd` is its
// last forward rewrite (CnfVgFd).
typedef struct {
  FolClause    *c;
  FolInference  rule;
  u64           num;
  u32           pa, pb, at;
  u32           fd;
  u8            simp;
  u8            imm;    // simplified as it enters the queue, which numbers it again (cnf_vg_immediate)
  u8            empty;  // to the empty clause
  u8            goal;   // the goal bits of the units that rewrote it (Inference::init2)
  u8            rw;     // a forward rewrite sent it back to the queue
  u64           raw;    // its number before that simplification
  u32           as;     // the assumptions of its premises
} CnfVgNew;

// In proof mode, one forward rewrite behind a queued clause: the clause
// before it (its atoms packed from `at`), the unit equation that
// rewrote it, and the rewrite before (CNF_VG_NO_FD: none).
typedef struct {
  u32 at, unit, prev;
  u32 n_lits;
  u32 signs;  // the sign of a unit, otherwise an offset into pk
} CnfVgFd;

#define CNF_VG_NO_FD 0xFFFFFFFFu
#define CNF_VG_UNPACKED   0xFFFFFFFFu
#define CNF_VG_PACK_DEPTH 1024u
#define CNF_VG_PACK_ARGS  32u
#define CNF_VG_PK_WORDS   4096u
_Static_assert(TAG_SHIFT == 56 && TAG_CTR > 1 && TAG_FVR > 1 &&
               EXT_MASK < (1u << 18) && CNF_VG_PACK_ARGS < 64u, "VGEN packed word layout");

#define CNF_VG_SHARE_SLOTS (1u << 16)
typedef struct {
  Term slot[CNF_VG_SHARE_SLOTS];
  u64  gc;
  u32  n;
  u16  added[256];
} CnfVgShare;

typedef struct {
  const FolClause *cl;   // NULL: empty
  Term             atom;
  u32              id, off, n;
  u8               lit;
  i8               side;
} CnfVgSubSlot;

typedef struct {
  CnfVgSubSlot *slot;
  u32           cap, n_used;
  Term         *pool;
  u32           n_pool, cap_pool;
  u64           gc;
} CnfVgSubs;

#define CNF_VG_SUBS_POOL (1u << 22)

typedef struct {
  Term t;
  u32  sz;   // positions in its subtree, itself included
  u64  h;    // equal terms hash equal
} CnfVgPos;

typedef struct {
  u32 prev[2], next[2];
  u32 pivot;   // one-based position of the positive variable equality
} CnfVgExt;

// The clauses built under one assumption, by number (SplitRecord::children),
// the ones that are gone included until the assumption leaves (cnf_vg_leave).
typedef struct {
  u64 *num;
  u32  n, cap;
} CnfVgKids;

// The stored clause that has a number of CnfVgKids, CNF_VG_NO_ID for none.
typedef struct {
  u64 num;
  u32 id;
} CnfVgBorn;

#define CNF_VG_NO_ID 0xFFFFFFFFu
#define CNF_VG_GONE  (1ull << 63)   // it deleted itself (cnf_vg_gone)

// The clauses parked for want of one assumption or while a clause under it
// holds them back, each with the number of its parking: a pair whose number
// is no longer the clause's (CnfVgHeld) is out of date.
typedef struct {
  u32 *id_no;
  u32  n, cap;
} CnfVgPark;

typedef struct {
  u32 at;     // one-based place in CnfState.parked, 0 for none
  u32 no;     // the number of its last parking
  u32 rank;   // cnf_vgen_model: in the list of its first assumption
} CnfVgHeld;

typedef struct CnfVgenS {
  FolVt      *vt;
  CnfVgSlot  *br;    u32 br_cap, br_n;
  VtTree      sub, lhs, bd;
  CnfVgExt   *ext;   u32 ext_cap, ext_head[2];
  u8          er;
  u64        *num;   u32 cap;
  u8         *in_simp;           // in the indexes of the clauses that simplify
  u8         *early;             // replaced as it entered the queue, on no other clause's account (cnf_vgen_shelve)
  u32         simp_last;         // stored last: it enters them when the next clause is stored
  struct FolCcS *fs;             // forward subsumption's clauses (fwd_subs.c)
  u32        *fs_seen; u32 cap_seen, fs_turn;  // the clauses this query has tried
  struct CnfBsHitS *bs_hit; u32 n_bs, cap_bs;  // what the new clause simplifies (bwd_subs.c)
  u8          bs_lost;
  CnfTermIds  lit_ids;
  const FolClause *fs_for;       // nothing subsumes it; fs_side cuts its literal fs_cut
  Term        fs_first;
  u32         fs_lits, fs_side, fs_cut;
  u8          fs_ns, fs_lost;
  u8        **ord;               // active clause: literal order after selection, then how each one's sides compared
  u8         *nsel;
  u8         *in;                // in the generating indices
  FolClause **cl;                // the clause it was indexed as
  u64         next, cur;
  u32         act, cidx, misc;   // see cnf_vgen_consider_raw
  u32         shuffle;          // randomTraversals on a portfolio repeat
  u32         selections;        // includes picks discarded before generation
  u64         cur_num;
  u32         snap_n;  u8 snap_ok;         // the conclusion cnf_consider got
  FolLit      snap[FOL_MAX_LITS];
  CnfTermIds  ids;
  u8          ids_given;         // the input's terms were numbered as they were read: its equations keep their sides
  VtEnt      *hit;   u32 n_hit, cap_hit;  // UINT32_MAX marks a failed collection
  Term       *tbuf;  u32 n_tbuf, cap_tbuf;
  CnfVgPos   *vpos;  u32 cap_vpos;       // cnf_vg_subterms_of: positions in visit order
  u32        *vtab;  u32 cap_vtab;       // cnf_vg_subterms_of: the kept positions by hash
  CnfVgSubs   subs;                   // indexed literals by side comparison
  u32        *post;  u32 n_post, cap_post;
  CnfVgNew   *pend;  u32 n_pend, cap_pend;
  u32       **pk;    u32 n_pk, n_pk_pages, cap_pk;
  u64         keep_below;        // immutable cells predating this activation
  CnfVgShare *share;
  u32         ren[FOL_MAX_VAR];
  u32         n_out;
  CnfVgPr   **pr;    u32 cap_pr;
  u32        *flat;  u32 n_flat, cap_flat;
  u8          follow_units;
  u8          prc;
  u8          raw;
  u8          flushing, turn;    // see cnf_vg_flush
  u8          turning;           // inside cnf_vg_turn
  CnfVgNew    cur_e;             // the queued clause taking its turn
  FolClause  *fd_for;            // its clause, until its rewrites are restored
  CnfVgFd    *fdl;   u32 n_fdl, cap_fdl;
  u8          generating;
  u8          quiet;   // cnf_trace_new skips a selected clause's replacement
  u8          entered; // cnf_vgen_entry ran
  u8         *waiting;  u32 n_waiting;  // an input before its entry turn
  u8          gen;     // the given clauses generate in Vampire's order (cnf_vgen_entry)
  u8          lost;    // 1 + FolLostWhy: a walker stopped in this inference (cnf_vg_emit)
  CnfVgKids  *kids;    u32 cap_kids, kids_next;  // the clauses under each assumption (cnf_vg_kids)
  CnfVgBorn  *born;    u32 n_born, cap_born;
  CnfVgPark  *park;    u32 cap_park, n_parks;    // by assumption (cnf_vg_hold)
  CnfVgHeld  *held;                              // by clause
  u32        *turned;  u32 cap_turned;           // cnf_vgen_model: when each assumption came and went
  u32        *bound;   u32 n_bound, cap_bound;   // the assumptions named since the last model
  u8          synced;                            // CnfState.model holds the selection but for those
  FolCt      *ct;      // forward demodulation's left sides (src/fol/ctree.c)
  u32        *uslot;   // a clause's first ueq slot in ct, CT_NONE when it has none
} CnfVgen;

static void cnf_vg_ext_index(CnfVgen *vg, u32 id, const FolClause *c, u8 add);

// Unit-resulting resolution runs in Vampire's order (src/fol/urr.c),
// except where a lane asks for the typed lifts of cnf_gen_urr.
static u8 cnf_vg_urr(const CnfState *s) {
  return s->urr_mode != 0u && !s->urr_sym && !s->urr_tags;
}
static void cnf_vg_model_lost(CnfState *s);
static void cnf_vg_back_turn(CnfState *s, CnfVgen *vg, u32 id);
static void cnf_vg_gone(CnfState *s, CnfVgen *vg, const CnfVgNew *e, u32 w);
static void cnf_vg_remove(CnfState *s, CnfVgen *vg, u32 id);
static void cnf_vg_free(CnfVgen *vg);
static void cnf_vg_fs_free(CnfVgen *vg);

static u8 cnf_vg_grow(CnfVgen *vg, u32 need) {
  if (need <= vg->cap) {
    return 1u;
  }
  u32 nc = vt_grow_cap(vg->cap ? vg->cap : 256u, need, sizeof(u64));
  if (nc == 0u) {
    goto refused;
  }
  u64 *nn = (u64 *)realloc(vg->num, (size_t)nc * sizeof(u64));
  if (nn == NULL) {
    goto refused;
  }
  vg->num = nn;
  u8 **no = (u8 **)realloc(vg->ord, (size_t)nc * sizeof(u8 *));
  if (no == NULL) {
    goto refused;
  }
  vg->ord = no;
  u8 *ns = (u8 *)realloc(vg->nsel, nc);
  if (ns == NULL) {
    goto refused;
  }
  vg->nsel = ns;
  u8 *ni = (u8 *)realloc(vg->in, nc);
  if (ni == NULL) {
    goto refused;
  }
  vg->in = ni;
  u8 *nb = (u8 *)realloc(vg->in_simp, nc);
  if (nb == NULL) {
    goto refused;
  }
  vg->in_simp = nb;
  u8 *ne = (u8 *)realloc(vg->early, nc);
  if (ne == NULL) {
    goto refused;
  }
  vg->early = ne;
  FolClause **ncl = (FolClause **)realloc(vg->cl, (size_t)nc * sizeof(FolClause *));
  if (ncl == NULL) {
    goto refused;
  }
  vg->cl = ncl;
  u32 *nu = (u32 *)realloc(vg->uslot, (size_t)nc * sizeof(u32));
  if (nu == NULL) {
    goto refused;
  }
  vg->uslot = nu;
  CnfVgHeld *nh = (CnfVgHeld *)realloc(vg->held, (size_t)nc * sizeof(CnfVgHeld));
  if (nh == NULL) {
    goto refused;
  }
  vg->held = nh;
  memset(nh + vg->cap, 0, (size_t)(nc - vg->cap) * sizeof(CnfVgHeld));
  for (u32 i = vg->cap; i < nc; i++) {
    vg->uslot[i] = CT_NONE;
    vg->num[i] = 0u;
    vg->ord[i] = NULL;
    vg->nsel[i] = 0u;
    vg->in[i] = 0u;
    vg->in_simp[i] = 0u;
    vg->early[i] = 0u;
    vg->cl[i] = NULL;
  }
  vg->cap = nc;
  return 1u;

refused:
  fol_lost(FOL_LOST_ALLOC);
  return 0u;
}

// DemodulationLHSIndex::handleClause (Indexing/TermIndex.cpp:122-147):
// a retained unit's left sides enter the code tree, which forward
// demodulation then asks in its order (cnf_vstep_find).
static void cnf_vgen_ct_insert(CnfState *s, u32 slot) {
  CnfVgen *vg = s->vgen;
  u32      id = s->ueq[slot];
  if (vg == NULL || vg->ct->oom || !cnf_vg_grow(vg, id + 1u)) {
    return;
  }
  if (vg->uslot[id] == CT_NONE) {
    vg->uslot[id] = slot;
  }
  if (!fol_ct_insert(vg->ct, s->ueq_lhs[slot], slot)) {
    fol_lost(FOL_LOST_ALLOC);
  }
}

static FolCt *cnf_vgen_ct(const CnfState *s) {
  return s->vgen != NULL ? s->vgen->ct : NULL;
}

fn void cnf_set_vgen(CnfState *s, u8 on) {
  if (s == NULL || (on != 0u) == (s->vgen != NULL)) {
    return;
  }
  if (!on) {
    cnf_vgen_free(s);
    return;
  }
  CnfVgen *vg = (CnfVgen *)calloc(1, sizeof(CnfVgen));
  if (vg == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return;
  }
  vg->vt = (FolVt *)calloc(1, sizeof(FolVt));
  if (vg->vt != NULL) {
    vg->ct = (FolCt *)calloc(1, sizeof(FolCt));
  }
  if (vg->ct == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    cnf_vg_free(vg);
    return;
  }
  if (!cnf_vg_grow(vg, s->cap > s->n ? s->cap : s->n + 1u)) {
    cnf_vg_free(vg);
    return;
  }
  vg->sub = (VtTree){ VT_NONE, 0u };
  vg->lhs = (VtTree){ VT_NONE, 0u };
  vg->bd = (VtTree){ VT_NONE, 0u };
  vg->simp_last = ~0u;
  vg->ct->entry = CT_NONE;
  const char *e = getenv("THVM_FOL_VGEN_UNIT");
  vg->follow_units = e != NULL && !strcmp(e, "1");
  e = getenv("THVM_FOL_PRC");
  vg->prc = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1u : 0u;
  for (u32 i = 0; i < s->n; i++) {
    vg->num[i] = ++vg->next;
  }
  s->vgen = vg;
  g_fol_eq_sym++;
  for (u32 k = 0; k < s->n_ueq; k++) {
    cnf_vgen_ct_insert(s, k);
  }
}

static void cnf_vg_free(CnfVgen *vg) {
  for (u32 i = 0; i < vg->n_pend; i++) {
    fol_clause_free(vg->pend[i].c);
  }
  for (u32 i = 0; i < vg->cap; i++) {
    free(vg->ord[i]);
  }
  for (u32 i = 0; i < vg->cap_pr; i++) {
    if (vg->pr[i] != NULL) {
      free(vg->pr[i]->tok);
      free(vg->pr[i]->start);
      free(vg->pr[i]);
    }
  }
  free(vg->pr); free(vg->flat);
  fol_vt_free(vg->vt);
  fol_ct_free(vg->ct);
  free(vg->uslot);
  free(vg->br); free(vg->num); free(vg->ord); free(vg->nsel); free(vg->in);
  cnf_term_ids_free(&vg->ids);
  free(vg->cl); free(vg->hit); free(vg->tbuf); free(vg->vpos); free(vg->vtab);
  free(vg->subs.slot); free(vg->subs.pool); free(vg->post);
  free(vg->ext);
  for (u32 i = 0u; i < vg->n_pk_pages; i++) {
    free(vg->pk[i]);
  }
  free(vg->pend); free(vg->pk); free(vg->in_simp); free(vg->early); free(vg->fdl); free(vg->waiting);
  cnf_vg_fs_free(vg);
  for (u32 i = 0u; i < vg->cap_kids; i++) {
    free(vg->kids[i].num);
  }
  free(vg->kids);
  for (u32 i = 0u; i < vg->cap_park; i++) {
    free(vg->park[i].id_no);
  }
  free(vg->park);
  free(vg->held);
  free(vg->turned);
  free(vg->bound);
  free(vg->born);
  free(vg->share);
  free(vg);
}

static void cnf_vgen_free(CnfState *s) {
  if (s->vgen == NULL) {
    return;
  }
  g_fol_eq_sym--;
  cnf_fdi_free(s);
  cnf_vg_free(s->vgen);
  s->vgen = NULL;
}

static u8 cnf_vgen_older(const CnfState *s, u32 a, u32 b) {
  const CnfVgen *vg = s->vgen;
  if (vg == NULL || a >= vg->cap || b >= vg->cap) {
    return (a < b) ? 1u : 0u;
  }
  return (vg->num[a] != vg->num[b]) ? (vg->num[a] < vg->num[b]) : (a < b);
}

// Numbers.  Vampire numbers a clause when it is built: an input in
// reading order, a given's conclusions in generation order, and every
// clause a simplification builds after them, in the order they are built
// (cnf_vg_flush takes the conclusions in Vampire's order).  Only their
// order matters here, so a number is the key
//   (activation, kind, index): kind 0 a conclusion, index its place in
//   the activation; kind 1 any other clause, index a running count;
// an input is numbered before any activation: by its entry, or as
// cnf_set_input_number says where that is not the order of the numbers.
#define CNF_VG_ACT(a)   ((u64)(a) << 40)
#define CNF_VG_KIND(k)  ((u64)(k) << 32)

// cnf_consider asks whether its conclusion takes one rewrite and goes
// back to the queue (cnf_turn_step).
// The number of a clause built now: under an activation after its
// conclusions (Vampire numbers a clause when it builds it).
static u64 cnf_vg_built(CnfVgen *vg) {
  return (vg->act == 0u) ? ++vg->next : (CNF_VG_ACT(vg->act) | CNF_VG_KIND(1u) | ++vg->misc);
}

static u8 cnf_vgen_turn(CnfState *s) {
  CnfVgen *vg = s->vgen;
  u8       turn = vg->turn;
  vg->turn = 0u;
  return turn;
}

// cnf_consider's entry: a new clause takes its number; one this file
// built keeps its variable numbering.

static u8 cnf_vgen_consider_raw(CnfState *s) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL) {
    return 0u;
  }
  u8 raw = vg->raw;
  vg->raw = 0u;
  if (raw) {
    vg->cur = vg->cur_num;
  } else {
    vg->snap_ok = 0u;
    vg->cur = cnf_vg_built(vg);
  }
  return raw;
}

// The conclusion cnf_consider gets.
static void cnf_vg_hand_over(CnfVgen *vg, const FolClause *c) {
  vg->snap_n = c->n_lits;
  for (u32 k = 0; k < c->n_lits; k++) {
    vg->snap[k] = c->lits[k];
  }
  vg->snap_ok = 1u;
}

// Did forward simplification replace the conclusion cnf_consider got?
static u8 cnf_vg_replaced(const CnfVgen *vg, const FolClause *c) {
  if (!vg->snap_ok) {
    return 0u;
  }
  if (c->n_lits != vg->snap_n) {
    return 1u;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    if (c->lits[i].atom != vg->snap[i].atom || c->lits[i].sign != vg->snap[i].sign) {
      return 1u;
    }
  }
  return 0u;
}

// --- term age (TermSharing ids) ---------------------------------------

static u32 cnf_vg_tid(CnfVgen *vg, Term t) {
  u64 h1, h2;
  u32 id = cnf_term_see(&vg->ids, NULL, t, &h1, &h2, 0u);
  return id ? id : cnf_term_ids_put(&vg->ids, h1, h2);
}

// The numbers the preprocessing gave the terms and the literals, before the
// first clause.
fn void cnf_vgen_take_ids(CnfState *s, CnfTermIds *ids, CnfTermIds *lits) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || ids->n == 0u || vg->ids.n != 0u) {
    return;
  }
  vg->ids = *ids;
  vg->ids_given = 1u;
  memset(ids, 0, sizeof *ids);
  cnf_term_ids_free(&vg->lit_ids);
  vg->lit_ids = *lits;
  memset(lits, 0, sizeof *lits);
}

fn void cnf_set_input_number(CnfState *s, u32 num, u32 last) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || vg->act != 0u) {
    return;
  }
  vg->cur = num;
  vg->snap_ok = 0u;
  if (vg->next < last) {
    vg->next = last;
  }
}

fn void cnf_set_late_symbols(CnfState *s, u32 from, u32 to) {
  if (s->vgen != NULL) {
    s->vgen->vt->late_lo = from;
    s->vgen->vt->late_hi = to;
  }
}

// A newly built term carries its complete hash and age. An external
// term is visited only when an enclosing term or equation needs it.
typedef struct {
  u64 h1, h2;
  u32 age;
  u8  known;
} CnfVgH;

// TermSharing::argNormGt orders variables by number, after constructors.
static u8 cnf_vg_norm_gt(CnfVgen *vg, Term a, Term b, u32 ta, u32 tb) {
  u8 va = (term_tag(a) == TAG_FVR), vb = (term_tag(b) == TAG_FVR);
  if (va != vb) {
    return va;
  }
  if (va) {
    return term_ext(a) > term_ext(b);
  }
  if (!ta) {
    ta = cnf_vg_tid(vg, a);
  }
  if (!tb) {
    tb = cnf_vg_tid(vg, b);
  }
  return ta > tb;
}

static Term cnf_vg_eq_atom_h(CnfVgen *vg, u32 label, Term a, Term b, u32 ta, u32 tb) {
  Term ab[2] = { a, b };
  if (cnf_vg_norm_gt(vg, a, b, ta, tb)) {
    ab[0] = b;
    ab[1] = a;
  }
  return term_new_ctr(label, ab, 2u);
}

static Term cnf_vg_eq_atom(CnfVgen *vg, u32 label, Term a, Term b) {
  return cnf_vg_eq_atom_h(vg, label, a, b, 0u, 0u);
}

// Insertion registers both sides, even if comparing them needs no ids.
static Term cnf_vg_norm_eq(CnfVgen *vg, Term at, u8 insert) {
  Term a = term_ctr_at(at, 0u), b = term_ctr_at(at, 1u);
  u32 ta = insert ? cnf_vg_tid(vg, a) : 0u;
  u32 tb = insert ? cnf_vg_tid(vg, b) : 0u;
  if (!cnf_vg_norm_gt(vg, a, b, ta, tb)) {
    return at;
  }
  Term ba[2] = { b, a };
  return term_new_ctr(term_ext(at), ba, 2u);
}

static void cnf_vgen_norm_lits(CnfState *s, FolClause *c) {
  CnfVgen *vg = s->vgen;
  for (u32 i = 0; vg != NULL && i < c->n_lits; i++) {
    Term at = c->lits[i].atom;
    if (fol_atom_is_eq(at)) {
      c->lits[i].atom = cnf_vg_norm_eq(vg, at, 0u);
    }
  }
}

static u32 cnf_vg_lit_number(CnfVgen *vg, const FolLit *l) {
  u64 h1, h2;
  return cnf_lit_see(&vg->ids, &vg->lit_ids, NULL, l->atom, l->sign, &h1, &h2);
}

// A new clause's literals are numbered as it is made, whatever becomes of it.
static void cnf_vg_see_lits(CnfVgen *vg, const FolClause *c) {
  for (u32 i = 0u; vg->ids_given && i < c->n_lits; i++) {
    cnf_vg_lit_number(vg, &c->lits[i]);
  }
}

// An index's leaf orders a clause's own entries by which literal was made
// first (Indexing/Index.hpp, asTuple).
static u32 cnf_vg_made(CnfVgen *vg, const FolClause *c, u32 li, u8 add) {
  return add && vg->ids_given && c->n_lits > 1u ? cnf_vg_lit_number(vg, &c->lits[li]) : 0u;
}

// Every clause entering the passive set: its number, and Vampire's side
// order on its equations.
static u32 cnf_vg_subterms_of(CnfVgen *vg, Term atom, KboCmp o);

// Vampire's backward demodulation index holds every non-variable subterm
// of the clauses that simplify, the passive ones too under Otter and LRS
// (DemodulationSubtermIndex::handleClause, Indexing/TermIndex.cpp:78-116):
// each literal's terms once, a term before its arguments and the last
// argument first. Discount uses the active set (Discount.cpp:25-28).
// Its active-axiom loader still needs the ordinary buckets before entry.
static u8 cnf_vg_bd_on(const CnfState *s) {
  return !s->proxy_only && s->bd_mode != 2u && (s->discount ? s->vgen->entered : s->otter_fd == 2u);
}

static void cnf_vg_bd_index(CnfState *s, CnfVgen *vg, u32 id, const FolClause *c, u8 add) {
  for (u32 li = 0; li < c->n_lits; li++) {
    Term a = c->lits[li].atom;
    if (term_tag(a) != TAG_CTR || (s->doe && !fol_atom_is_eq(a))) {
      continue;
    }
    u32 base = vg->n_tbuf;
    u32 m = cnf_vg_subterms_of(vg, a, KBO_UN);
    u32 made = cnf_vg_made(vg, c, li, add);
    for (u32 k = 0; k < m; k++) {
      Term t = vg->tbuf[base + m - 1u - k];
      if (add) {
        fol_vt_insert_term(vg->vt, &vg->bd, t, (VtEnt){ .num = vg->num[id], .id = id, .made = made,
                                                         .lit = li, .sub = k, .age = m - k });
      } else {
        fol_vt_remove_term(vg->vt, &vg->bd, t, vg->num[id], id, li, k);
      }
    }
    vg->n_tbuf = base;
  }
}

static void cnf_vg_simp_enter(CnfState *s, CnfVgen *vg);
// The literal trees: binary resolution's selected literals, for
// unit-resulting resolution the active units and every literal of the
// other active clauses, and forward and backward subsumption's (fwd_subs.c,
// bwd_subs.c).
enum { CNF_VG_BR = 0u, CNF_VG_UNIT = 1u, CNF_VG_NONUNIT = 2u, CNF_VG_FS_UNIT = 3u, CNF_VG_FS_LONG = 4u,
       CNF_VG_BS = 5u };
static VtTree *cnf_vg_lit_tree(CnfVgen *vg, u32 kind, Term atom, u8 neg, u8 create);
#include "clause_tree.c"
#include "fwd_subs.c"
#include "bwd_subs.c"

// The indexes of the clauses that simplify: backward demodulation's and
// forward and backward subsumption's.
static u8 cnf_vg_simp_on(const CnfState *s) {
  return cnf_vg_bd_on(s) || cnf_vg_fs_on(s) || cnf_vg_bs_on(s);
}

static void cnf_vg_simp(CnfState *s, CnfVgen *vg, u32 id, u8 add) {
  if (cnf_vg_bd_on(s)) {
    cnf_vg_bd_index(s, vg, id, s->clauses[id], add);
  }
  if (cnf_vg_fs_on(s)) {
    cnf_vg_fs_index(s, vg, id, add);
  }
  if (cnf_vg_bs_on(s)) {
    cnf_vg_bs_index(s, vg, id, add);
  }
  vg->in_simp[id] = add;
}

static void cnf_vgen_simp_active(CnfState *s, u32 id, u8 add) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || !s->discount || !cnf_vg_simp_on(s) || id >= vg->cap ||
      vg->in_simp[id] == add || s->clauses[id] == NULL) {
    return;
  }
  cnf_vg_simp(s, vg, id, add);
}

// A retained clause simplifies backward before it joins the clauses that
// simplify (SaturationAlgorithm.cpp:1183-1220), so it enters the indexes
// after its own targets left them.
static void cnf_vg_simp_enter(CnfState *s, CnfVgen *vg) {
  u32 id = vg->simp_last;
  vg->simp_last = ~0u;
  if (id == ~0u || s->clauses[id] == NULL) {
    return;
  }
  cnf_vg_simp(s, vg, id, 1u);
}

static void cnf_vgen_on_add(CnfState *s, u32 id, FolInference rule) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL) {
    return;
  }
  if (!cnf_vg_grow(vg, id + 1u)) {
    vg->cur = 0u;
    vg->snap_ok = 0u;
    return;
  }
  FolClause *c = s->clauses[id];
  if (vg->cur == 0u) {
    vg->num[id] = cnf_vg_built(vg);
  } else if (cnf_vg_replaced(vg, c)) {
    vg->num[id] = cnf_vg_built(vg);
  } else {
    vg->num[id] = vg->cur;
  }
  vg->cur = 0u;
  vg->snap_ok = 0u;
  vg->in[id] = 0u;
  if (s->proxy_only) {
    return;
  }
  // A component is made of its clause's own literals.
  u8 own_sides = vg->ids_given && (rule == FOL_INF_INPUT || rule == FOL_INF_SPLIT);
  for (u32 i = 0; !own_sides && i < c->n_lits; i++) {
    Term at = c->lits[i].atom;
    if (term_tag(at) != TAG_CTR) {
      continue;
    }
    if (fol_atom_is_eq(at)) {
      c->lits[i].atom = cnf_vg_norm_eq(vg, at, 1u);
    } else {
      for (u32 k = 0; k < term_ctr_n(at); k++) {
        cnf_vg_tid(vg, term_ctr_at(at, k));
      }
    }
  }
  for (u32 i = 0u; i < c->n_lits && (vg->ids_given || cnf_vg_fs_on(s)); i++) {
    cnf_vg_lit_number(vg, &c->lits[i]);
  }
  if (!s->discount && cnf_vg_simp_on(s) && vg->entered) {
    cnf_vg_simp_enter(s, vg);
    vg->simp_last = id;
  }
}

// --- applying a unifier -----------------------------------------------

// The argument array of a rebuilt node: buf up to 64, else the heap.
static Term *cnf_vg_args(Term *buf, u32 n) {
  return (n <= 64u) ? buf : (Term *)malloc((size_t)n * sizeof(Term));
}

static void cnf_vg_args_free(Term *a, const Term *buf) {
  if (a != buf) {
    free(a);
  }
}

static void cnf_vg_ren_reset(CnfVgen *vg) {
  for (u32 i = 0; i < FOL_MAX_VAR; i++) {
    vg->ren[i] = ~0u;
  }
  vg->n_out = 0u;
}

// RobSubstitution::apply: t with its variables offset by off, under sb;
// unbound variables are numbered in order of first application.  Past
// the depth bound, or at a variable past the binding table, the result
// is not the instance: vg->lost drops the conclusion.
// The id of a term built from a[0..n) under label lab, its arguments'
// hashes in ha (cnf_term_see's mix, one walk per node instead of one per
// enclosing term).
static void cnf_vg_built_h(CnfVgen *vg, u32 lab, const Term *a, CnfVgH *ha, u32 n, CnfVgH *h) {
  u64 x = cnf_term_mix(0xABCDEFull, ((u64)lab << 8) ^ n);
  u64 y = cnf_term_mix(0xFEDCBAull, ((u64)lab << 16) ^ (n * 7u));
  for (u32 i = 0; i < n; i++) {
    if (!ha[i].known) {
      cnf_term_see(&vg->ids, NULL, a[i], &ha[i].h1, &ha[i].h2, 1u);
    }
    x = cnf_term_mix(x, ha[i].h1);
    y = cnf_term_mix(y ^ (u64)i, ha[i].h2);
  }
  *h = (CnfVgH){ x, y, cnf_term_ids_put(&vg->ids, x, y), 1u };
}

static Term cnf_vg_ap_h(CnfVgen *vg, Term t, u32 off, const FolSubst *sb, u32 depth, CnfVgH *h) {
  h->known = 0u;
  h->age = 0u;
  if (depth >= 512u) {
    vg->lost = 1u + FOL_LOST_VGEN;
    return t;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 v = term_ext(t) + off;
    if (v >= FOL_MAX_VAR) {
      vg->lost = 1u + FOL_LOST_VARS;
      return t;
    }
    if (sb != NULL && sb->bindings[v] != 0) {
      return cnf_vg_ap_h(vg, sb->bindings[v], 0u, sb, depth + 1u, h);
    }
    if (vg->ren[v] == ~0u) {
      vg->ren[v] = vg->n_out++;
    }
    Term r = term_new_fvr(vg->ren[v]);
    cnf_term_see(&vg->ids, NULL, r, &h->h1, &h->h2, 0u);
    h->known = 1u;
    return r;
  }
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  u32 n = term_ctr_n(t);
  Term buf[64];
  Term *a = cnf_vg_args(buf, n);
  CnfVgH hbuf[64];
  CnfVgH *ha = (n <= 64u) ? hbuf : (CnfVgH *)malloc((size_t)n * sizeof(CnfVgH));
  if (a == NULL || ha == NULL) {
    vg->lost = 1u + FOL_LOST_ALLOC;
    if (a != NULL) {
      cnf_vg_args_free(a, buf);
    }
    if (ha != NULL && ha != hbuf) {
      free(ha);
    }
    return t;
  }
  u8 changed = 0u;
  for (u32 i = 0; i < n; i++) {
    Term child = term_ctr_at(t, i);
    a[i] = cnf_vg_ap_h(vg, child, off, sb, depth + 1u, &ha[i]);
    changed |= a[i] != child;
  }
  Term r = changed ? term_new_ctr(term_ext(t), a, n) : t;
  // Even an unchanged term takes its place in the application's id order.
  cnf_vg_built_h(vg, term_ext(t), a, ha, n, h);
  cnf_vg_args_free(a, buf);
  if (ha != hbuf) {
    free(ha);
  }
  return r;
}

static Term cnf_vg_ap(CnfVgen *vg, Term t, u32 off, const FolSubst *sb, u32 depth) {
  CnfVgH h;
  return cnf_vg_ap_h(vg, t, off, sb, depth, &h);
}

static FolLit cnf_vg_lit(CnfVgen *vg, FolLit l, u32 off, const FolSubst *sb) {
  Term at = l.atom;
  if (term_tag(at) != TAG_CTR) {
    return l;
  }
  u32 n = term_ctr_n(at);
  Term buf[64];
  Term *a = cnf_vg_args(buf, n);
  if (a == NULL) {
    vg->lost = 1u + FOL_LOST_ALLOC;
    return l;
  }
  u32 ages[2];
  for (u32 i = 0; i < n; i++) {
    CnfVgH hi;
    a[i] = cnf_vg_ap_h(vg, term_ctr_at(at, i), off, sb, 1u, &hi);
    if (i < 2u) {
      ages[i] = hi.age;
    }
  }
  FolLit r = { .atom = fol_atom_is_eq(at) ? cnf_vg_eq_atom_h(vg, term_ext(at), a[0], a[1], ages[0], ages[1])
                                          : term_new_ctr(term_ext(at), a, n),
               .sign = l.sign };
  cnf_vg_args_free(a, buf);
  return r;
}

// EqHelper::replace: every occurrence of what in t by by, outermost
// first; *mod reports a change.
static Term cnf_vg_replace_h(CnfVgen *vg, Term t, Term what, Term by, u8 *mod, u32 depth, CnfVgH *h) {
  h->known = 0u;
  h->age = 0u;
  if (kbo_eq(t, what)) {
    *mod = 1u;
    return by;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u) {
    return t;
  }
  u32 n = term_ctr_n(t);
  Term buf[64];
  Term *a = (depth > 512u) ? NULL : cnf_vg_args(buf, n);
  CnfVgH hbuf[64];
  CnfVgH *ha = (n <= 64u) ? hbuf : (CnfVgH *)malloc((size_t)n * sizeof(CnfVgH));
  if (a == NULL || ha == NULL) {
    vg->lost = 1u + (depth > 512u ? FOL_LOST_VGEN : FOL_LOST_ALLOC);
    if (a != NULL) {
      cnf_vg_args_free(a, buf);
    }
    if (ha != NULL && ha != hbuf) {
      free(ha);
    }
    return t;
  }
  u8 any = 0u;
  for (u32 i = 0; i < n; i++) {
    a[i] = cnf_vg_replace_h(vg, term_ctr_at(t, i), what, by, &any, depth + 1u, &ha[i]);
  }
  Term r = t;
  if (any) {
    *mod = 1u;
    r = term_new_ctr(term_ext(t), a, n);
    cnf_vg_built_h(vg, term_ext(t), a, ha, n, h);
  }
  cnf_vg_args_free(a, buf);
  if (ha != hbuf) {
    free(ha);
  }
  return r;
}

static FolLit cnf_vg_replace_lit(CnfVgen *vg, FolLit l, Term what, Term by) {
  Term at = l.atom;
  if (term_tag(at) != TAG_CTR) {
    return l;
  }
  u32 n = term_ctr_n(at);
  Term buf[64];
  Term *a = cnf_vg_args(buf, n);
  if (a == NULL) {
    vg->lost = 1u + FOL_LOST_ALLOC;
    return l;
  }
  u8 any = 0u;
  u32 ages[2];
  for (u32 i = 0; i < n; i++) {
    CnfVgH hi;
    a[i] = cnf_vg_replace_h(vg, term_ctr_at(at, i), what, by, &any, 1u, &hi);
    if (i < 2u) {
      ages[i] = hi.age;
    }
  }
  FolLit r = l;
  if (any) {
    r.atom = fol_atom_is_eq(at) ? cnf_vg_eq_atom_h(vg, term_ext(at), a[0], a[1], ages[0], ages[1])
                                : term_new_ctr(term_ext(at), a, n);
  }
  cnf_vg_args_free(a, buf);
  return r;
}

static u8 cnf_vg_contains(CnfVgen *vg, Term t, Term sub, u32 depth) {
  if (kbo_eq(t, sub)) {
    return 1u;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0u;
  }
  if (depth > 512u) {
    vg->lost = 1u + FOL_LOST_VGEN;
    return 0u;
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    if (cnf_vg_contains(vg, term_ctr_at(t, i), sub, depth + 1u)) {
      return 1u;
    }
  }
  return 0u;
}

static u8 cnf_vg_eq_taut(FolLit l) {
  return l.sign == 0u && fol_atom_is_eq(l.atom) &&
         kbo_eq(term_ctr_at(l.atom, 0), term_ctr_at(l.atom, 1));
}

static u8 cnf_vg_ge(KboCmp c) {
  return c == KBO_GT || c == KBO_EQ;
}

// --- partial redundancy -------------------------------------------------
//
// Shell/PartialRedundancyHandler.cpp with prc=on and its ordering,
// AVATAR and literal constraints off: when a positive unit resolves away
// a literal of a clause, or a unit equation rewrites a clause into a
// smaller one, that instance of the clause is recorded (tryInsert,
// :571-590); a later binary resolution or superposition whose unifier
// restricted to a premise is an instance of a recorded one is skipped
// (ConstraintIndex::check, :130-180).

static u8 cnf_vg_flat_push(CnfVgen *vg, u32 x) {
  if (!vt_grow((void **)&vg->flat, &vg->cap_flat, vg->n_flat + 1u, sizeof(u32))) {
    return 0u;
  }
  vg->flat[vg->n_flat++] = x;
  return 1u;
}

static u8 cnf_vg_flatten(CnfVgen *vg, Term t, u32 depth) {
  if (term_tag(t) == TAG_CTR && depth > 512u) {
    vg->lost = 1u + FOL_LOST_VGEN;
  }
  if (term_tag(t) != TAG_CTR || depth > 512u) {
    return cnf_vg_flat_push(vg, term_tag(t) == TAG_FVR ? term_ext(t) : 0x7FFFFFFFu);
  }
  u32 n = term_ctr_n(t);
  if (!cnf_vg_flat_push(vg, CNF_VG_FUN | term_ext(t)) || !cnf_vg_flat_push(vg, n)) {
    return 0u;
  }
  for (u32 i = 0; i < n; i++) {
    if (!cnf_vg_flatten(vg, term_ctr_at(t, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

// FnvHash (Lib/Hash.hpp) of a variable: FNV-1a over its four bytes.
static u32 cnf_vg_var_hash(u32 key) {
  u32 hash = 2166136261u;
  for (u32 b = 0; b < 4u; b++) {
    hash = (hash ^ ((key >> (8u * b)) & 255u)) * 16777619u;
  }
  return hash;
}

// Lib/DHMap.hpp and Lib/DHMultiset.hpp over variables: the second hash is
// the variable itself, and a full table grows even for a key it holds.
typedef struct {
  u32 cell[509];   // ~0 free
  u32 cap, step, n;
} CnfVgVarTable;

static void cnf_vg_var_table(CnfVgVarTable *t) {
  t->cap = t->step = t->n = 0u;
}

static u8 cnf_vg_var_insert(u32 *tab, u32 cap, u32 key) {
  u32 pos = cnf_vg_var_hash(key) % cap, step = key % cap;
  while (tab[pos] != ~0u) {
    if (tab[pos] == key) {
      return 0u;
    }
    pos = (pos + (step ? step : 1u)) % cap;
  }
  tab[pos] = key;
  return 1u;
}

static u8 cnf_vg_var_note(CnfVgVarTable *t, u32 key) {
  static const u32 cap[] = { 0u, 7u, 13u, 31u, 61u, 127u, 251u, 509u };
  static const u32 max[] = { 0u, 4u, 9u, 21u, 42u, 88u, 175u, 356u };
  if (t->n >= max[t->step]) {
    if (t->step + 1u >= sizeof cap / sizeof cap[0]) {
      return 0u;
    }
    u32 old[509], before = t->cap;
    memcpy(old, t->cell, before * sizeof(u32));
    t->cap = cap[++t->step];
    memset(t->cell, 0xff, t->cap * sizeof(u32));
    for (u32 k = 0; k < before; k++) {
      if (old[k] != ~0u) {
        cnf_vg_var_insert(t->cell, t->cap, old[k]);
      }
    }
  }
  t->n += cnf_vg_var_insert(t->cell, t->cap, key);
  return 1u;
}

// SortHelper::collectVariableSorts sees the leaves in reverse order.
static u32 cnf_vg_variables(const u32 *x, u32 n, u32 *out) {
  CnfVgVarTable t;
  cnf_vg_var_table(&t);
  for (u32 i = n; i-- > 1u;) {
    // Each function is followed by its arity. All other words are variables.
    if ((x[i] | x[i - 1u]) & CNF_VG_FUN) {
      continue;
    }
    if (!cnf_vg_var_note(&t, x[i]) || t.n > FOL_MAX_VAR) {
      return ~0u;
    }
  }
  u32 m = 0u;
  for (u32 k = 0; k < t.cap; k++) {
    if (t.cell[k] != ~0u) {
      out[m++] = t.cell[k];
    }
  }
  return m;
}

// ConstraintIndex (PartialRedundancyHandler.cpp:53-62,194-204) applies
// the premise variables in DHMap order. This also fixes the order of
// the unbound variables numbered while constructing the conclusion.
static CnfVgPr *cnf_vg_pr_new(CnfVgen *vg, u32 id, const FolClause *c) {
  const u8 *ord = id < vg->cap ? vg->ord[id] : NULL;
  vg->n_flat = 0u;
  // cnf_vg_variables walks backwards. Visit literals in selected order
  // and each literal's arguments right to left.
  for (u32 i = c->n_lits; i-- > 0u;) {
    if (!cnf_vg_flatten(vg, c->lits[ord ? ord[i] : i].atom, 0u)) {
      return NULL;
    }
  }
  u32 vars[FOL_MAX_VAR];
  u32 nv = cnf_vg_variables(vg->flat, vg->n_flat, vars);
  if (!nv || nv > FOL_MAX_VAR) {
    return NULL;
  }
  for (u32 i = 0; i < nv; i++) {
    if (vars[i] >= FOL_MAX_VAR) {
      return NULL;
    }
  }
  CnfVgPr *pr = (CnfVgPr *)calloc(1, sizeof(CnfVgPr) + nv * sizeof(u32));
  if (pr != NULL) {
    pr->nv = nv;
    memcpy(pr->vars, vars, nv * sizeof(u32));
  }
  return pr;
}

static u8 cnf_vg_tuple(CnfVgen *vg, const u32 *vars, u32 nv, u32 off, const FolSubst *sb) {
  vg->n_flat = 0u;
  for (u32 i = 0; i < nv; i++) {
    if (!cnf_vg_flatten(vg, cnf_vg_ap(vg, term_new_fvr(vars[i]), off, sb, 0u), 0u)) {
      vg->n_flat = 0u;
      return 0u;
    }
  }
  return 1u;
}

static u32 cnf_vg_flat_len(const u32 *x, u32 n, u32 j) {
  u32 j0 = j, need = 1u;
  while (need > 0u && j < n) {
    need--;
    if (x[j] & CNF_VG_FUN) {
      need += (j + 1u < n) ? x[j + 1u] : 0u;
      j += 2u;
    } else {
      j += 1u;
    }
  }
  return j - j0;
}

// Is the instance x[0..xn) an instance of the recorded tuple p[0..pn)?
static u8 cnf_vg_pr_match(const u32 *p, u32 pn, const u32 *x, u32 xn) {
  u32 bs[FOL_MAX_VAR], bl[FOL_MAX_VAR];
  for (u32 v = 0; v < FOL_MAX_VAR; v++) {
    bs[v] = ~0u;
  }
  u32 i = 0u, j = 0u;
  while (i < pn) {
    if (j >= xn) {
      return 0u;
    }
    if (p[i] & CNF_VG_FUN) {
      if (i + 1u >= pn || j + 1u >= xn || x[j] != p[i] || x[j + 1u] != p[i + 1u]) {
        return 0u;
      }
      i += 2u;
      j += 2u;
      continue;
    }
    u32 v = p[i];
    u32 len = cnf_vg_flat_len(x, xn, j);
    if (v >= FOL_MAX_VAR) {
      return 0u;
    }
    if (bs[v] == ~0u) {
      bs[v] = j;
      bl[v] = len;
    } else if (bl[v] != len || memcmp(&x[bs[v]], &x[j], (size_t)len * sizeof(u32)) != 0) {
      return 0u;
    }
    i += 1u;
    j += len;
  }
  return j == xn;
}

static u8 cnf_vg_pr_blocked(CnfVgen *vg, u32 id, u32 off, const FolSubst *sb) {
  if (!vg->prc || id >= vg->cap_pr || vg->pr[id] == NULL) {
    return 0u;
  }
  const CnfVgPr *pr = vg->pr[id];
  if (!cnf_vg_tuple(vg, pr->vars, pr->nv, off, sb)) {
    return 0u;
  }
  for (u32 k = 0; k < pr->nt; k++) {
    u32 a = pr->start[k], b = (k + 1u < pr->nt) ? pr->start[k + 1u] : pr->n;
    if (cnf_vg_pr_match(&pr->tok[a], b - a, vg->flat, vg->n_flat)) {
      return 1u;
    }
  }
  return 0u;
}

// tryInsert: record c's instance (bank off) as redundant, when the
// premise that made it so is an unconditional unit. Without split
// constraints a record would outlive the branch that justified it
// (PartialRedundancyHandler.cpp:579-586).
static void cnf_vg_pr_insert(CnfVgen *vg, u32 into, const FolClause *c, u32 off,
                             const FolSubst *sb, const FolClause *from, u32 assume) {
  if (!vg->prc || assume != 0u || from->n_lits != 1u) {
    return;
  }
  if (into >= vg->cap_pr) {
    u32 nc = vg->cap_pr ? vg->cap_pr : 256u;
    while (nc <= into) {
      nc *= 2u;
    }
    CnfVgPr **np = (CnfVgPr **)realloc(vg->pr, (size_t)nc * sizeof(CnfVgPr *));
    if (np == NULL) {
      return;
    }
    for (u32 i = vg->cap_pr; i < nc; i++) {
      np[i] = NULL;
    }
    vg->pr = np;
    vg->cap_pr = nc;
  }
  if (vg->pr[into] == NULL) {
    vg->pr[into] = cnf_vg_pr_new(vg, into, c);
    if (vg->pr[into] == NULL) {
      return;
    }
  }
  CnfVgPr *pr = vg->pr[into];
  if (!cnf_vg_tuple(vg, pr->vars, pr->nv, off, sb) ||
      !vt_grow((void **)&pr->start, &pr->cap_t, pr->nt + 1u, sizeof(u32)) ||
      !vt_grow((void **)&pr->tok, &pr->cap, pr->n + vg->n_flat, sizeof(u32))) {
    return;
  }
  pr->start[pr->nt++] = pr->n;
  memcpy(&pr->tok[pr->n], vg->flat, (size_t)vg->n_flat * sizeof(u32));
  pr->n += vg->n_flat;
}

static u8 cnf_vg_matches(Term pattern, Term inst, CnfVgen *vg) {
  vg->n_flat = 0u;
  if (!cnf_vg_flatten(vg, pattern, 0u)) {
    return 0u;
  }
  u32 pn = vg->n_flat;
  if (!cnf_vg_flatten(vg, inst, 0u)) {
    return 0u;
  }
  u32 *tmp = (u32 *)malloc((size_t)(vg->n_flat ? vg->n_flat : 1u) * sizeof(u32));
  if (tmp == NULL) {
    return 0u;
  }
  memcpy(tmp, vg->flat, (size_t)vg->n_flat * sizeof(u32));
  u8 r = cnf_vg_pr_match(tmp, pn, tmp + pn, vg->n_flat - pn);
  free(tmp);
  return r;
}

// insertSuperposition (:414-445) with compareWithSuperpositionPremise
// (:483-558); an ordering constraint, which these settings cannot
// record, blocks the insertion.
static void cnf_vg_pr_superposition(CnfState *s, CnfVgen *vg, u32 rw, const FolClause *rc,
                                    Term rw_term, Term rw_term_s, Term tgt_s, FolLit rw_lit_s,
                                    const FolClause *ec, u32 assume, Term lhs, KboCmp comp,
                                    u32 rw_off, const FolSubst *sb) {
  if (!vg->prc || ec->n_lits != 1u || comp != KBO_LT) {
    return;
  }
  u8 ok = 1u;
  if (fol_atom_is_eq(rw_lit_s.atom)) {
    Term a0 = term_ctr_at(rw_lit_s.atom, 0), a1 = term_ctr_at(rw_lit_s.atom, 1);
    u8 top0 = kbo_eq(rw_term_s, a0), top1 = kbo_eq(rw_term_s, a1);
    if (top0 || top1) {
      Term other = top0 ? a1 : a0;
      u8 can_rw = (rw_lit_s.sign == 0u && rc->n_lits == 1u);
      if (s->drc == CNF_DRC_OFF) {
        ok = 1u;
      } else if (s->drc != CNF_DRC_ENCOMPASS) {
        ok = cnf_compare(s, other, tgt_s) == KBO_GT;
      } else if (!can_rw) {
        ok = 1u;
      } else if (cnf_vg_matches(lhs, rw_term, vg)) {
        ok = !cnf_vg_matches(rw_term, lhs, vg) || cnf_compare(s, other, tgt_s) == KBO_GT;
      } else if (!cnf_vg_matches(rw_term, lhs, vg)) {
        ok = cnf_compare(s, rw_term_s, other) == KBO_GT && cnf_compare(s, other, tgt_s) == KBO_GT;
      } else {
        ok = 0u;
      }
    }
  }
  if (ok) {
    cnf_vg_pr_insert(vg, rw, rc, rw_off, sb, ec, assume);
  }
}

// --- literal order and the generating indices --------------------------

// EqHelper::getSubtermIterator (Kernel/EqHelper.cpp:180-232): the
// non-variable subterms NonVariableNonTypeIterator meets (a stack: last
// argument first), each first meeting kept, read back in reverse
// (UniquePersistentIterator, Lib/Metaiterators.hpp:687-733).  Fills
// vg->tbuf from n0 on and returns the count.
static u32 cnf_vg_tpush(CnfVgen *vg, Term t) {
  if (!vt_grow((void **)&vg->tbuf, &vg->cap_tbuf, vg->n_tbuf + 1u, sizeof(Term))) {
    return 0u;
  }
  vg->tbuf[vg->n_tbuf++] = t;
  return 1u;
}

static u32 cnf_vg_subterms_of(CnfVgen *vg, Term atom, KboCmp o) {
  u32 base = vg->n_tbuf;
  Term roots[2];
  u32 nr = 0u;
  Term *stk = NULL;
  u32 cap_stk = 0u;
  u32 n = (term_tag(atom) == TAG_CTR) ? term_ctr_n(atom) : 0u;
  if (fol_atom_is_eq(atom)) {
    Term a0 = term_ctr_at(atom, 0), a1 = term_ctr_at(atom, 1);
    if (o == KBO_UN) {
      for (u32 i = 0; i < 2u; i++) {
        Term x = term_ctr_at(atom, i);
        if (term_tag(x) == TAG_CTR) {
          roots[nr++] = x;
        }
      }
    } else {
      Term sel = (o == KBO_LT) ? a1 : a0;
      if (term_tag(sel) != TAG_CTR) {
        return 0u;
      }
      roots[nr++] = sel;
    }
    for (u32 i = 0; i < nr; i++) {
      if (!cnf_vg_tpush(vg, roots[i])) {
        goto refused;
      }
    }
  } else {
    for (u32 i = 0; i < n; i++) {
      Term x = term_ctr_at(atom, i);
      if (term_tag(x) == TAG_CTR && !cnf_vg_tpush(vg, x)) {
        goto refused;
      }
    }
  }
  // tbuf[base..stack_top) is the stack. Every position is laid out in the
  // visit order (a subterm's subtree right after it, its arguments right to
  // left) and hashed bottom-up; the kept subterms then go after the stack.
  u32 sp = vg->n_tbuf - base;
  if (sp == 0u) {
    return 0u;
  }
  if (!vt_grow((void **)&stk, &cap_stk, sp + 16u, sizeof(Term))) {
    goto refused;
  }
  memcpy(stk, &vg->tbuf[base], (size_t)sp * sizeof(Term));
  vg->n_tbuf = base;
  u32 np = 0u;
  while (sp > 0u) {
    Term t = stk[--sp];
    if (!vt_grow((void **)&vg->vpos, &vg->cap_vpos, np + 1u, sizeof(CnfVgPos))) {
      goto refused;
    }
    vg->vpos[np++].t = t;
    u32 m = term_ctr_n(t);
    if (!vt_grow((void **)&stk, &cap_stk, sp + m + 1u, sizeof(Term))) {
      goto refused;
    }
    for (u32 i = 0; i < m; i++) {
      Term x = term_ctr_at(t, i);
      if (term_tag(x) == TAG_CTR) {
        stk[sp++] = x;
      }
    }
  }
  free(stk);
  stk = NULL;
  CnfVgPos *ps = vg->vpos;
  for (u32 i = np; i-- > 0u;) {
    Term t = ps[i].t;
    u32 m = term_ctr_n(t);
    u64 h = cnf_term_mix(term_ext(t), m);
    u32 c = i + 1u;
    for (u32 j = m; j-- > 0u;) {
      Term x = term_ctr_at(t, j);
      if (term_tag(x) == TAG_CTR) {
        h = cnf_term_mix(h, ps[c].h);
        c += ps[c].sz;
      } else {
        h = cnf_term_mix(h, ((u64)term_ext(x) << 8) ^ term_tag(x));
      }
    }
    ps[i].sz = c - i;
    ps[i].h = h;
  }
  u32 tcap = 16u;
  while (tcap < 2u * np) {
    tcap *= 2u;
  }
  if (!vt_grow((void **)&vg->vtab, &vg->cap_vtab, tcap, sizeof(u32))) {
    goto refused;
  }
  memset(vg->vtab, 0, (size_t)tcap * sizeof(u32));
  // A repeated subterm's own subterms all came before it (the visit
  // finishes a term's subtree first): DemodulationSubtermIndex's right().
  for (u32 i = 0; i < np;) {
    u32 k = (u32)ps[i].h & (tcap - 1u);
    u8 seen = 0u;
    while (vg->vtab[k] != 0u && !seen) {
      u32 q = vg->vtab[k] - 1u;
      seen = ps[q].h == ps[i].h && kbo_eq(ps[q].t, ps[i].t);
      k = (k + 1u) & (tcap - 1u);
    }
    if (seen) {
      i += ps[i].sz;
      continue;
    }
    if (!cnf_vg_tpush(vg, ps[i].t)) {
      goto refused;
    }
    vg->vtab[k] = i + 1u;
    i++;
  }
  u32 cnt = vg->n_tbuf - base;
  for (u32 i = 0; i < cnt / 2u; i++) {
    Term tmp = vg->tbuf[base + i];
    vg->tbuf[base + i] = vg->tbuf[base + cnt - 1u - i];
    vg->tbuf[base + cnt - 1u - i] = tmp;
  }
  return cnt;

refused:
  free(stk);
  vg->n_tbuf = base;
  fol_lost(FOL_LOST_ALLOC);
  return 0u;
}

static KboCmp cnf_vg_sides(const CnfState *s, Term atom) {
  return fol_atom_is_eq(atom) ? cnf_compare(s, term_ctr_at(atom, 0), term_ctr_at(atom, 1)) : KBO_UN;
}

static u32 cnf_vg_subterms(const CnfState *s, CnfVgen *vg, Term atom) {
  return cnf_vg_subterms_of(vg, atom, cnf_vg_sides(s, atom));
}

// EqHelper::getSuperpositionLHSIterator with sfv=on (Kernel/EqHelper.cpp:
// 234-283): the sides of a positive equation not smaller than the other.
static u32 cnf_vg_lhs_of(FolLit l, u32 side[2], KboCmp o) {
  if (l.sign != 0u || !fol_atom_is_eq(l.atom)) {
    return 0u;
  }
  switch (o) {
    case KBO_UN: {
      side[0] = 0u;
      side[1] = 1u;
      return 2u;
    }
    case KBO_GT: {
      side[0] = 0u;
      return 1u;
    }
    case KBO_LT: {
      side[0] = 1u;
      return 1u;
    }
    default: {
      return 0u;
    }
  }
}

static u32 cnf_vg_lhs(const CnfState *s, FolLit l, u32 side[2]) {
  return cnf_vg_lhs_of(l, side, cnf_vg_sides(s, l.atom));
}

// Equality factoring still uses the unfiltered iterator (EqualityFactoring.cpp:183).
static u32 cnf_vg_sup_lhs_of(const CnfState *s, FolLit l, u32 side[2], KboCmp o) {
  u32 n = cnf_vg_lhs_of(l, side, o);
  if (!s->sfv_off) {
    return n;
  }
  u32 keep = 0u;
  for (u32 i = 0u; i < n; i++) {
    if (term_tag(term_ctr_at(l.atom, side[i])) != TAG_FVR) {
      side[keep++] = side[i];
    }
  }
  return keep;
}

static u32 cnf_vg_sup_lhs(const CnfState *s, FolLit l, u32 side[2]) {
  return cnf_vg_sup_lhs_of(s, l, side, cnf_vg_sides(s, l.atom));
}


static VtTree *cnf_vg_lit_tree(CnfVgen *vg, u32 kind, Term atom, u8 neg, u8 create) {
  u32 key = (term_ext(atom) * 8u + kind) * 2u + (neg ? 1u : 0u);
  if (create && (vg->br_n + 1u) * 2u > vg->br_cap) {
    u32 nc = vg->br_cap ? vg->br_cap * 2u : 64u;
    CnfVgSlot *t = (CnfVgSlot *)malloc((size_t)nc * sizeof(CnfVgSlot));
    if (t == NULL) {
      fol_lost(FOL_LOST_ALLOC);
      return NULL;
    }
    for (u32 i = 0; i < nc; i++) {
      t[i].key = ~0u;
    }
    for (u32 i = 0; i < vg->br_cap; i++) {
      if (vg->br[i].key == ~0u) {
        continue;
      }
      u32 h = (vg->br[i].key * 2654435761u) & (nc - 1u);
      while (t[h].key != ~0u) {
        h = (h + 1u) & (nc - 1u);
      }
      t[h] = vg->br[i];
    }
    free(vg->br);
    vg->br = t;
    vg->br_cap = nc;
  }
  if (vg->br_cap == 0u) {
    return NULL;
  }
  u32 h = (key * 2654435761u) & (vg->br_cap - 1u);
  while (vg->br[h].key != ~0u) {
    if (vg->br[h].key == key) {
      return &vg->br[h].t;
    }
    h = (h + 1u) & (vg->br_cap - 1u);
  }
  if (!create) {
    return NULL;
  }
  vg->br[h].key = key;
  vg->br[h].t = (VtTree){ VT_NONE, 0u };
  vg->br_n++;
  return &vg->br[h].t;
}

// The literal order Vampire's selector leaves: a single selected literal
// swapped to the front; several maximal ones moved to the front in
// clause order, the literals they displace put back into their places
// (BestLiteralSelector.hpp:160-195); all of them selected: no change.
static void cnf_vg_order(CnfState *s, u32 id, u8 *ord, u8 *nsel) {
  const FolClause *c = s->clauses[id];
  u32 n = c->n_lits;
  for (u32 i = 0; i < n; i++) {
    ord[i] = (u8)i;
  }
  if (n <= 1u) {
    *nsel = (u8)n;
    return;
  }
  cnf_elig_ensure(s, id);
  if (s->csel[id] == CNF_SEL_SET) {
    // ELiteralSelector.cpp:149-160 swaps each selected literal forward
    // in clause order. The marker denotes a set, never a literal index.
    u32 count = 0u;
    for (u32 i = 0u; i < n; i++) {
      if (cnf_elig(s, id, i)) {
        ord[i] = ord[count];
        ord[count++] = (u8)i;
      }
    }
    *nsel = (u8)count;
    return;
  }
  if (s->csel[id] != ~0u) {
    u32 b = s->csel[id];
    ord[0] = (u8)b;
    ord[b] = 0u;
    *nsel = 1u;
    return;
  }
  u8 maxs[FOL_MAX_LITS], rep[FOL_MAX_LITS];
  u32 k = 0u, nrep = 0u;
  for (u32 i = 0; i < n; i++) {
    if (cnf_elig(s, id, i)) {
      maxs[k++] = (u8)i;
    }
  }
  if (k == 0u || k == n) {
    *nsel = (u8)(k ? n : 1u);
    return;
  }
  if (k == 1u) {
    ord[0] = maxs[0];
    ord[maxs[0]] = 0u;
    *nsel = 1u;
    return;
  }
  // CompleteBestLiteralSelector puts a proper maximal subset in quality order.
  u8 startup = s->cnf_select == CNF_SELECT_LOOKAHEAD_11 && (s->cindexed[id] & CNF_LA_START);
  if (startup || cnf_vsel_complete(s)) {
    CnfSelection quality = startup ? CNF_SELECT_VAMP_1010 : cnf_vsel_quality(s);
    for (u32 i = 1u; i < k; i++) {
      u8 item = maxs[i];
      u32 j = i;
      while (j > 0u && cnf_vsel_cmp_as(s, quality, c->lits[maxs[j - 1u]], c->lits[item]) < 0) {
        maxs[j] = maxs[j - 1u];
        j--;
      }
      maxs[j] = item;
    }
  }
  u64 mset[(FOL_MAX_LITS + 64u) / 64u] = {0};
  for (u32 i = 0; i < k; i++) {
    mset[maxs[i] >> 6] |= 1ull << (maxs[i] & 63u);
  }
  for (u32 i = 0; i < k; i++) {
    if (!((mset[ord[i] >> 6] >> (ord[i] & 63u)) & 1ull)) {
      rep[nrep++] = ord[i];
    }
    ord[i] = maxs[i];
  }
  u32 j = k;
  while (nrep > 0u) {
    while (j < n && !((mset[ord[j] >> 6] >> (ord[j] & 63u)) & 1ull)) {
      j++;
    }
    if (j >= n) {
      break;
    }
    ord[j++] = rep[--nrep];
  }
  *nsel = (u8)k;
}

// The key sort of t, a side or a proper subterm of atom.
static u32 cnf_vg_sort(Term atom, Term t) {
  if (!fol_sorted()) {
    return 0u;
  }
  u32 sort = term_tag(t) == TAG_FVR ? term_ext(atom) : fol_head_sort(term_ext(t));
  if (sort == FOL_SORT_UNKNOWN) {
    fol_lost(FOL_LOST_SORT);
  }
  return sort;
}

// Insert (add) or remove the clause's selected literals in the three
// generating indices, in Vampire's handleClause order.
// A clause leaves with the comparisons it entered with: the ordering can
// answer differently later (thvm_lpo calls every pair incomparable past its
// wall deadline), and the entries to take out are the ones put in.
static void cnf_vg_index(CnfState *s, CnfVgen *vg, u32 id, const FolClause *c, u8 add) {
  if (vg->er && !s->proxy_only) {
    cnf_vg_ext_index(vg, id, c, add);
  }
  FolVt *vt = vg->vt;
  for (u32 q = 0u; cnf_vg_urr(s) && q < c->n_lits; q++) {
    u32 li = vg->ord[id][q];
    FolLit l = c->lits[li];
    VtTree *t = term_tag(l.atom) != TAG_CTR ? NULL :
                cnf_vg_lit_tree(vg, c->n_lits == 1u ? CNF_VG_UNIT : CNF_VG_NONUNIT, l.atom, l.sign, add);
    if (t != NULL && add) {
      fol_vt_insert_lit(vt, t, l.atom, (VtEnt){ .num = vg->num[id], .id = id,
                                                .made = cnf_vg_made(vg, c, li, add), .lit = li });
    } else if (t != NULL) {
      fol_vt_remove_lit(vt, t, l.atom, vg->num[id], id, li, 0u);
    }
  }
  i8 *sides = (i8 *)vg->ord[id] + c->n_lits;
  for (u32 q = 0; q < vg->nsel[id]; q++) {
    u32 li = vg->ord[id][q];
    FolLit l = c->lits[li];
    if (term_tag(l.atom) != TAG_CTR) {
      continue;
    }
    if (add) {
      sides[li] = (i8)cnf_vg_sides(s, l.atom);
    }
    KboCmp o = (KboCmp)sides[li];
    u32 made = cnf_vg_made(vg, c, li, add);
    if ((!s->proxy_only || !s->no_br) && !fol_atom_is_eq(l.atom)) {
      VtTree *t = cnf_vg_lit_tree(vg, CNF_VG_BR, l.atom, l.sign, add);
      if (t != NULL) {
        if (add) {
          fol_vt_insert_lit(vt, t, l.atom, (VtEnt){ .num = vg->num[id], .id = id, .made = made,
                                                    .lit = li });
        } else {
          fol_vt_remove_lit(vt, t, l.atom, vg->num[id], id, li, 0u);
        }
      }
    }
    if (s->proxy_only || (vg->er && !s->sup_on)) {
      continue;
    }
    u32 base = vg->n_tbuf;
    u32 m = cnf_vg_subterms_of(vg, l.atom, o);
    for (u32 k = 0; k < m; k++) {
      Term t = vg->tbuf[base + k];
      if (add) {
        fol_vt_insert_sorted(vt, &vg->sub, t, cnf_vg_sort(l.atom, t),
                             (VtEnt){ .num = vg->num[id], .id = id, .made = made,
                                      .lit = li, .sub = k, .age = cnf_vg_tid(vg, t) });
      } else {
        fol_vt_remove_sorted(vt, &vg->sub, t, cnf_vg_sort(l.atom, t), vg->num[id], id, li, k);
      }
    }
    vg->n_tbuf = base;
    u32 side[2];
    u32 ns = cnf_vg_sup_lhs_of(s, l, side, o);
    for (u32 k = 0; k < ns; k++) {
      Term t = term_ctr_at(l.atom, side[k]);
      if (add) {
        fol_vt_insert_sorted(vt, &vg->lhs, t, cnf_vg_sort(l.atom, t),
                             (VtEnt){ .num = vg->num[id], .id = id, .made = made,
                                      .lit = li, .sub = side[k], .age = cnf_vg_tid(vg, t) });
      } else {
        fol_vt_remove_sorted(vt, &vg->lhs, t, cnf_vg_sort(l.atom, t), vg->num[id], id, li, side[k]);
      }
    }
  }
}

typedef struct {
  CnfState *s;
  u32       n, cap;
} CnfVgCount;

static void cnf_vg_count(void *ctx, const VtEnt *e) {
  CnfVgCount *k = (CnfVgCount *)ctx;
  CnfState   *s = k->s;
  if (s->clauses[e->id] != NULL && !s->cstale[e->id] && cnf_is_active(s, e->id) && ++k->n > k->cap) {
    s->vgen->vt->stop = 1u;
  }
}

// The generating inferences a clause would take part in with l selected, or
// cap + 1 when there are more (GenIteratorIterator, Kernel/
// LookaheadLiteralSelector.cpp:46-140). An inference that is off has no index.
static u32 cnf_vg_inferences(CnfState *s, FolLit l, u32 cap) {
  CnfVgen   *vg = s->vgen;
  CnfVgCount k  = { s, 0u, cap };
  if (term_tag(l.atom) != TAG_CTR) {
    return 0u;
  }
  if (fol_atom_is_eq(l.atom) && l.sign) {
    FolSubst sb = {{0}};
    k.n = fol_unify(term_ctr_at(l.atom, 0u), term_ctr_at(l.atom, 1u), &sb);
  }
  VtTree *t = fol_atom_is_eq(l.atom) || s->no_br ? NULL :
              cnf_vg_lit_tree(vg, CNF_VG_BR, l.atom, (u8)(l.sign ^ 1u), 0u);
  if (t != NULL && k.n <= cap) {
    fol_vt_unify_lit(vg->vt, t, l.atom, cnf_vg_count, &k);
  }
  if (!s->sup_on || !cnf_has_ordering(s)) {
    return k.n;
  }
  KboCmp o = cnf_vg_sides(s, l.atom);
  u32    side[2], ns = cnf_vg_lhs_of(l, side, o);
  for (u32 i = 0u; i < ns && k.n <= cap; i++) {
    Term lhs = term_ctr_at(l.atom, side[i]);
    fol_vt_unify_sorted(vg->vt, &vg->sub, lhs, cnf_vg_sort(l.atom, lhs), cnf_vg_count, &k);
  }
  u32 base = vg->n_tbuf, m = k.n <= cap ? cnf_vg_subterms_of(vg, l.atom, o) : 0u;
  for (u32 i = 0u; i < m && k.n <= cap; i++) {
    Term t = vg->tbuf[base + i];
    fol_vt_unify_sorted(vg->vt, &vg->lhs, t, cnf_vg_sort(l.atom, t), cnf_vg_count, &k);
  }
  vg->n_tbuf = base;
  return k.n;
}

// cnf_activate_clause: the given's literal order, then the indices.
static void cnf_vgen_activate(CnfState *s, u32 id) {
  CnfVgen *vg = s->vgen;
  FolClause *c = s->clauses[id];
  if (vg == NULL || c == NULL || !cnf_vg_grow(vg, id + 1u) || vg->in[id]) {
    return;
  }
  u8 *ord = (u8 *)malloc(c->n_lits ? 2u * (size_t)c->n_lits : 1u);
  if (ord == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return;
  }
  free(vg->ord[id]);
  vg->ord[id] = ord;
  cnf_vg_order(s, id, vg->ord[id], &vg->nsel[id]);
  vg->cl[id] = c;
  vg->in[id] = 1u;
  cnf_vg_index(s, vg, id, c, 1u);
}

// The literal order of an active clause, selected literals first, for
// cnf_trace_given; NULL when the mode is off.
static const u8 *cnf_vgen_order(const CnfState *s, u32 id, u32 *nsel) {
  const CnfVgen *vg = s->vgen;
  if (vg == NULL || id >= vg->cap || !vg->in[id] || vg->ord[id] == NULL) {
    return NULL;
  }
  *nsel = vg->nsel[id];
  return vg->ord[id];
}

static void cnf_vg_remove(CnfState *s, CnfVgen *vg, u32 id) {
  if (!vg->in[id] || vg->cl[id] == NULL) {
    return;
  }
  cnf_vg_index(s, vg, id, vg->cl[id], 0u);
  vg->in[id] = 0u;
}

// An active clause leaves the indices, after the given's generation if it is
// running (SaturationAlgorithm.cpp:1160-1172).
static void cnf_vg_deactivate(CnfState *s, CnfVgen *vg, u32 id) {
  if (!vg->in[id]) {
    return;
  }
  if (vg->generating) {
    if (vt_grow((void **)&vg->post, &vg->cap_post, vg->n_post + 1u, sizeof(u32))) {
      vg->post[vg->n_post++] = id;
      return;
    }
    fol_lost(FOL_LOST_ALLOC);
  }
  cnf_vg_remove(s, vg, id);
}

fn u8 cnf_vg_holds(const CnfVgen *vg, u32 id, u32 no) {
  return vg->held[id].at != 0u && vg->held[id].no == no;
}

// Clause id leaves the parked ones.
static void cnf_vgen_unhold(CnfState *s, u32 id) {
  CnfVgHeld *held = s->vgen->held;
  if (id < s->vgen->cap && held[id].at != 0u) {
    u32 last = s->parked[--s->n_parked];
    s->parked[held[id].at - 1u] = last;
    held[last].at = held[id].at;
    held[id].at   = 0u;
  }
}

static u8 cnf_vg_park_push(CnfVgen *vg, u32 g, u32 id) {
  u32 cap = vg->cap_park;
  if (!vt_grow((void **)&vg->park, &vg->cap_park, g + 1u, sizeof(CnfVgPark))) {
    return 0u;
  }
  memset(vg->park + cap, 0, (size_t)(vg->cap_park - cap) * sizeof(CnfVgPark));
  CnfVgPark *p = &vg->park[g];
  if (2u * p->n + 2u > p->cap) {
    u32 keep = 0u;
    for (u32 i = 0u; i < p->n; i++) {
      if (cnf_vg_holds(vg, p->id_no[2u * i], p->id_no[2u * i + 1u])) {
        p->id_no[2u * keep]      = p->id_no[2u * i];
        p->id_no[2u * keep++ + 1u] = p->id_no[2u * i + 1u];
      }
    }
    p->n = keep;
    if (4u * keep + 2u > p->cap && !vt_grow((void **)&p->id_no, &p->cap, 4u * keep + 2u, sizeof(u32))) {
      return 0u;
    }
  }
  p->id_no[2u * p->n]      = id;
  p->id_no[2u * p->n++ + 1u] = vg->held[id].no;
  return 1u;
}

// The clause parked at place at - 1 waits for its assumptions and for
// clause by (~0u: none) to lose one.
static void cnf_vg_hold(CnfState *s, CnfVgen *vg, u32 at, u32 by) {
  u32 id = s->parked[at - 1u];
  if (!cnf_vg_grow(vg, id + 1u)) {
    cnf_vg_model_lost(s);
    return;
  }
  vg->held[id].at = at;
  vg->held[id].no = ++vg->n_parks;
  for (u32 k = 0u; k < 2u; k++) {
    u32        n   = 0u;
    u32        set = k == 0u ? s->cassume[id] : by != ~0u && by != id ? s->cassume[by] : 0u;
    const u32 *g   = cnf_aset_list(s, set, &n);
    for (u32 i = 0u; i < n; i++) {
      if (!cnf_vg_park_push(vg, g[i], id)) {
        cnf_vg_model_lost(s);
        return;
      }
    }
  }
}

// cnf_model_changed is about to go over the parked clauses, or has.
static void cnf_vgen_parked_again(CnfState *s, u8 before) {
  if (!cnf_vgen_back_on(s)) {
    return;
  }
  s->vgen->synced = 0u;
  for (u32 i = 0u; i < s->n_parked; i++) {
    s->vgen->held[s->parked[i]].at = before ? 0u : i + 1u;
  }
}

static void cnf_vgen_on_bind(CnfState *s, u32 g) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || !vg->synced) {
    return;
  }
  if (!vt_grow((void **)&vg->bound, &vg->cap_bound, vg->n_bound + 1u, sizeof(u32))) {
    vg->synced = 0u;
    return;
  }
  vg->bound[vg->n_bound++] = g;
}

// Clause id is parked, by clause `by` if that is one.  Vampire takes it out
// of every index there and then
// (SaturationAlgorithm::removeActiveOrPassiveClause), and the order of an
// index depends on what left it.
static void cnf_vgen_on_park(CnfState *s, u32 id, u32 by) {
  CnfVgen *vg = s->vgen;
  if (cnf_vgen_back_on(s)) {
    cnf_vg_hold(s, vg, s->n_parked, by);
  }
  if (!cnf_vgen_back_on(s) || id >= vg->cap) {
    cnf_vgen_simp_active(s, id, 0u);
    return;
  }
  if (vg->simp_last == id) {
    vg->simp_last = ~0u;
  } else if (vg->in_simp[id] && s->clauses[id] != NULL) {
    cnf_vg_simp(s, vg, id, 0u);
  }
  cnf_vg_deactivate(s, vg, id);
}

// cnf_retire
static void cnf_vgen_on_retire(CnfState *s, u32 id) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || id >= vg->cap) {
    return;
  }
  if (vg->held[id].at != 0u) {
    cnf_vgen_unhold(s, id);
    s->cstale[id]   = 0u;
    s->cpark_by[id] = ~0u;
  }
  for (u32 k = vg->uslot[id]; k != CT_NONE && k < s->n_ueq && s->ueq[k] == id; k++) {
    fol_ct_remove(vg->ct, k);
    if (vg->ct->oom) {
      fol_lost(FOL_LOST_ALLOC);
    }
  }
  vg->uslot[id] = CT_NONE;
  if (vg->simp_last == id) {
    vg->simp_last = ~0u;
  } else if (vg->in_simp[id] && s->clauses[id] != NULL) {
    cnf_vg_simp(s, vg, id, 0u);
  }
  cnf_vg_deactivate(s, vg, id);
}

// --- retrieval ----------------------------------------------------------

static void cnf_vg_hit(void *ctx, const VtEnt *e) {
  CnfVgen *vg = (CnfVgen *)ctx;
  if (vg->n_hit == UINT32_MAX) {
    return;
  }
  if (vt_grow((void **)&vg->hit, &vg->cap_hit, vg->n_hit + 1u, sizeof(VtEnt))) {
    vg->hit[vg->n_hit++] = *e;
  } else {
    vg->n_hit = UINT32_MAX;
  }
}

static VtEnt *cnf_vg_snap(CnfVgen *vg, u32 *nh) {
  *nh = 0u;
  if (vg->n_hit == UINT32_MAX) {
    fol_lost(FOL_LOST_ALLOC);
    return NULL;
  }
  if (vg->n_hit == 0u) {
    return NULL;
  }
  VtEnt *hits = (VtEnt *)malloc((size_t)vg->n_hit * sizeof(VtEnt));
  if (hits == NULL) {
    fol_lost(FOL_LOST_ALLOC);
    return NULL;
  }
  *nh = vg->n_hit;
  memcpy(hits, vg->hit, (size_t)*nh * sizeof(VtEnt));
  return hits;
}

// Each index names a subterm by its position in a literal. Superposition
// uses the stored side comparison and demodulation takes both sides in
// reverse order. A collection moves terms and invalidates every position.
// The atom distinguishes rewrites at the same clause address and id.
static void cnf_vg_subs_clear(CnfVgSubs *c) {
  memset(c->slot, 0, (size_t)c->cap * sizeof(CnfVgSubSlot));
  c->n_pool = 0u;
  c->n_used = 0u;
  c->gc = gc_count();
}

static const Term *cnf_vg_subs_get(CnfVgen *vg, const FolClause *cl, u32 id, u32 lit, KboCmp side, u32 *m) {
  CnfVgSubs *c = &vg->subs;
  if (c->slot == NULL || c->gc != gc_count() || 2u * (c->n_used + 1u) > c->cap ||
      c->n_pool > CNF_VG_SUBS_POOL) {
    u32 cap = c->cap == 0u ? 1024u : c->cap;
    while (2u * (c->n_used + 1u) > cap && c->n_pool <= CNF_VG_SUBS_POOL) {
      cap *= 2u;
    }
    if (cap != c->cap) {
      CnfVgSubSlot *ns = (CnfVgSubSlot *)realloc(c->slot, (size_t)cap * sizeof(CnfVgSubSlot));
      if (ns == NULL) {
        return NULL;
      }
      c->slot = ns;
      c->cap = cap;
    }
    cnf_vg_subs_clear(c);
  }
  Term atom = cl->lits[lit].atom;
  u32 key = id * 1024u + lit * 4u + (u32)side;
  u32 h = (u32)(((u64)key * 0x9E3779B97F4A7C15ull) >> 32) & (c->cap - 1u);
  for (; c->slot[h].cl != NULL; h = (h + 1u) & (c->cap - 1u)) {
    if (c->slot[h].cl == cl && c->slot[h].id == id && c->slot[h].lit == lit &&
        c->slot[h].side == side && c->slot[h].atom == atom) {
      *m = c->slot[h].n;
      return &c->pool[c->slot[h].off];
    }
  }
  u32 base = vg->n_tbuf;
  u32 n = cnf_vg_subterms_of(vg, atom, side);
  if (!vt_grow((void **)&c->pool, &c->cap_pool, c->n_pool + n + 1u, sizeof(Term))) {
    vg->n_tbuf = base;
    return NULL;
  }
  if (n) {
    memcpy(c->pool + c->n_pool, vg->tbuf + base, (size_t)n * sizeof(Term));
  }
  vg->n_tbuf = base;
  c->slot[h] = (CnfVgSubSlot){ cl, atom, id, c->n_pool, n, (u8)lit, (i8)side };
  c->n_pool += n;
  c->n_used++;
  *m = n;
  return &c->pool[c->slot[h].off];
}

// SuperpositionSubtermIndex::handleClause (Indexing/TermIndex.cpp:41-55).
static Term cnf_vg_subterm_at(CnfVgen *vg, const FolClause *cl, u32 id, u32 lit, u32 sub) {
  const i8 *sides = (const i8 *)vg->ord[id] + cl->n_lits;
  u32 n = 0u;
  const Term *terms = cnf_vg_subs_get(vg, cl, id, lit, (KboCmp)sides[lit], &n);
  if (!terms) {
    fol_lost(FOL_LOST_ALLOC);
    return 0;
  }
  return sub < n ? terms[sub] : 0;
}

// BackwardDemodulation::perform (Inferences/BackwardDemodulation.cpp:
// 162-190): the targets of the equation new_id in the order the index
// returns the instances of each left side, every clause rewritten once.
static u8 cnf_vgen_bdem(CnfState *s, u32 new_id, u32 dirs) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || !cnf_vg_bd_on(s)) {
    return 0u;
  }
  Term eq = s->clauses[new_id]->lits[0].atom;
  // The rule renamed apart from its targets, made at its first target, and
  // its ordering record (src/fol/tod.c) for one direction, made at the first
  // instance to compare.
  Term lhs[2] = { 0, 0 }, rhs[2] = { 0, 0 };
  FolTod tod;
  memset(&tod, 0, sizeof tod);
  for (u32 k = 0; k < 2u && s->status == ATP_RUNNING; k++) {
    if (!(dirs & (1u << k))) {
      continue;
    }
    tod.kind = FOL_TOD_UNBUILT;
    vg->n_hit = 0u;
    fol_vt_instances_term(vg->vt, &vg->bd, term_ctr_at(eq, k), cnf_vg_hit, vg);
    u32    nh;
    VtEnt *hits = cnf_vg_snap(vg, &nh);
    for (u32 h = 0; hits != NULL && h < nh && cnf_scan_running(s); h++) {
      u32              i = hits[h].id;
      const FolClause *old = s->clauses[i];
      if (i == new_id || old == NULL || hits[h].lit >= old->n_lits) {
        continue;
      }
      u32 m = 0u;
      const Term *terms = cnf_vg_subs_get(vg, old, i, hits[h].lit, KBO_UN, &m);
      if (terms == NULL) {
        fol_lost(FOL_LOST_ALLOC);
        break;
      }
      if (hits[h].sub < m) {
        if (lhs[k] == 0) {
          lhs[k] = thvm_rename_vars(term_ctr_at(eq, k), FOL_RENAME_OFFSET);
          rhs[k] = thvm_rename_vars(term_ctr_at(eq, 1u - k), FOL_RENAME_OFFSET);
        }
        g_cnf_rw_tod = s->tod_on ? &tod : NULL;
        cnf_bdem_at(s, new_id, lhs[k], rhs[k], i, hits[h].lit, terms[m - 1u - hits[h].sub]);
        g_cnf_rw_tod = NULL;
      }
    }
    free(hits);
  }
  free(tod.nodes);
  return 1u;
}

static const FolClause *cnf_vg_partner(const CnfState *s, const CnfVgen *vg, u32 id) {
  if (id >= vg->cap || vg->cl[id] == NULL || !vg->in[id]) {
    return NULL;
  }
  if (s->clauses[id] == NULL && !vg->generating) {
    return NULL;
  }
  if (s->vav_queue && s->cstale[id]) {
    return NULL;   // it left the search with an assumption or a simplifier
  }
  return vg->cl[id];
}

// --- conclusions --------------------------------------------------------

typedef struct {
  u32 n0;
  u64 mark, gc, kbo;
} CnfVgMark;

static CnfVgMark cnf_vg_mark(const CnfState *s) {
  return (CnfVgMark){ s->n, HEAP_NEXT, gc_count(), cnf_kbo_call_count() };
}

// Offsets stay valid across block growth. One rewrite batch can hold
// millions of words that earlier proof steps still cite.
fn u8 cnf_vg_pk_put(CnfVgen *vg, u32 word) {
  u32 at = vg->n_pk;
  if (at == CNF_VG_UNPACKED) {
    return 0u;
  }
  u32 page = at / CNF_VG_PK_WORDS;
  if (page == vg->n_pk_pages) {
    if (!vt_grow((void **)&vg->pk, &vg->cap_pk, page + 1u, sizeof(*vg->pk))) {
      return 0u;
    }
    vg->pk[page] = (u32 *)malloc(CNF_VG_PK_WORDS * sizeof(u32));
    if (vg->pk[page] == NULL) {
      return 0u;
    }
    vg->n_pk_pages++;
  }
  vg->pk[page][at % CNF_VG_PK_WORDS] = word;
  vg->n_pk++;
  return 1u;
}

fn u32 cnf_vg_pk_get(const CnfVgen *vg, u32 at) {
  return vg->pk[at / CNF_VG_PK_WORDS][at % CNF_VG_PK_WORDS];
}

// High byte 0: a temporary constructor (18-bit label, 6-bit arity).
// High byte 1: a variable. Other high bytes start a complete Term,
// including the original tag and all 38 bits of an older heap address.
static u8 cnf_vg_pack(CnfVgen *vg, Term t, u32 depth) {
  if (depth > CNF_VG_PACK_DEPTH) {
    return 0u;
  }
  switch (term_tag(t)) {
    case TAG_FVR:
      if (t == term_new_fvr(term_ext(t))) {
        return cnf_vg_pk_put(vg, (1u << 24) | term_ext(t));
      }
      break;
    case TAG_CTR:
      if (term_val(t) >= vg->keep_below) {
        u32 n = term_ctr_n(t);
        if (n > CNF_VG_PACK_ARGS || !cnf_vg_pk_put(vg, (term_ext(t) << 6) | n)) {
          return 0u;
        }
        for (u32 i = 0; i < n; i++) {
          if (!cnf_vg_pack(vg, term_ctr_at(t, i), depth + 1u)) {
            return 0u;
          }
        }
        return 1u;
      }
      break;
    default:
      return 0u;
  }
  return cnf_vg_pk_put(vg, (u32)(t >> 32)) && cnf_vg_pk_put(vg, (u32)t);
}

// The cache borrows immutable constructors. A discarded turn rolls back
// its heap allocations, so forget the slots it filled before reusing them.
static void cnf_vg_share_begin(CnfVgen *vg) {
  if (vg->share == NULL) {
    vg->share = calloc(1u, sizeof(CnfVgShare));
  }
  if (vg->share && vg->share->gc != gc_count()) {
    memset(vg->share->slot, 0, sizeof(vg->share->slot));
    vg->share->gc = gc_count();
  }
}

static void cnf_vg_share_end(CnfVgen *vg, u8 kept) {
  CnfVgShare *sh = vg->share;
  if (sh == NULL) {
    return;
  }
  if (!kept) {
    for (u32 i = 0u; i < sh->n; i++) {
      sh->slot[sh->added[i]] = 0u;
    }
  }
  sh->n = 0u;
}

static Term cnf_vg_unpack(CnfVgen *vg, u32 *at) {
  u32 word = cnf_vg_pk_get(vg, (*at)++);
  switch (word >> 24) {
    case 0u:
      break;
    case 1u:
      return term_new_fvr(word & EXT_MASK);
    default:
      return ((u64)word << 32) | cnf_vg_pk_get(vg, (*at)++);
  }
  u32 label = word >> 6;
  u32 n = word & 63u;
  Term kid[CNF_VG_PACK_ARGS];
  for (u32 i = 0; i < n; i++) {
    kid[i] = cnf_vg_unpack(vg, at);
  }
  CnfVgShare *sh = vg->share;
  if (sh != NULL) {
    u64 h = cnf_term_mix(label, n);
    for (u32 i = 0u; i < n; i++) {
      h = cnf_term_mix(h, kid[i]);
    }
    u32  k = (u32)(h >> 48);
    Term t = sh->slot[k];
    if (t && term_ext(t) == label && term_ctr_n(t) == n) {
      u32 i = 0u;
      while (i < n && heap_read(term_val(t) + 1u + i) == kid[i]) {
        i++;
      }
      if (i == n) {
        return t;
      }
    }
    if (sh->n < sizeof(sh->added) / sizeof(sh->added[0])) {
      sh->added[sh->n++] = (u16)k;
      sh->slot[k] = term_new_ctr(label, kid, n);
      return sh->slot[k];
    }
  }
  return term_new_ctr(label, kid, n);
}

static u32 cnf_vg_pack_clause(CnfVgen *vg, const FolClause *c) {
  u32 at = vg->n_pk;
  for (u32 i = 0; i < c->n_lits; i++) {
    if (!cnf_vg_pack(vg, c->lits[i].atom, 0u)) {
      vg->n_pk = at;
      return CNF_VG_UNPACKED;
    }
  }
  return at;
}

// The kinds of CnfVgNew.imm: Vampire builds a new clause on the way into the
// queue (doImmediateSimplification), an empty one, or evaluation has to tell.
enum { CNF_VG_NEW = 1, CNF_VG_NEW_EMPTY, CNF_VG_EVALUATE };

// Immediate simplification that needs no proof step.
static u8 cnf_vg_immediate(const CnfState *s, FolClause *r, u32 as) {
  u32 n = r->n_lits;
  if (as != 0u && cnf_vgen_back_on(s) && fol_clause_has_dup(r)) {
    return CNF_VG_NEW;   // a stored step (cnf_early_simp), as the clause may come back
  }
  fol_clause_dedup(r);
  if (cnf_find_trivial_ineq(r) != FOL_MAX_LITS) {
    return r->n_lits == 1u ? CNF_VG_NEW_EMPTY : CNF_VG_NEW;
  }
  if (r->n_lits != n) {
    return CNF_VG_NEW;
  }
  return s->ev_exact && fol_arith_on() ? CNF_VG_EVALUATE : 0u;
}

// c evaluated as it enters the queue. Its new terms and monomials are
// numbered here, which decides how later sums are written, so the clauses
// come in the queue's order. The step itself is made in the clause's turn.
static u8 cnf_vg_evaluate(CnfState *s, const FolClause *c) {
  u8           taut, imm = 0u;
  FolInference rule;
  FolClause   *was = NULL, *d = cnf_arith_simp(s, c, 0u, &taut, &rule);
  while (d != NULL) {
    imm = fol_clause_is_empty(d) ? CNF_VG_NEW_EMPTY : CNF_VG_NEW;
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
    cnf_vg_see_lits(s->vgen, d);
    fol_clause_free(was);
    was = d;
    d   = imm == CNF_VG_NEW ? cnf_arith_simp(s, d, 0u, &taut, &rule) : NULL;
  }
  fol_clause_free(was);
  return imm;
}

// The slot of number num, empty (num 0) when it has none.
static CnfVgBorn *cnf_vg_born_at(const CnfVgen *vg, u64 num) {
  u32 mask = vg->cap_born - 1u;
  u32 i = (u32)((num * 0x9E3779B97F4A7C15ull) >> 32) & mask;
  while (vg->born[i].num != 0u && vg->born[i].num != num) {
    i = (i + 1u) & mask;
  }
  return &vg->born[i];
}

// Only the numbers still in a list move to a new table.
static u8 cnf_vg_born_reserve(CnfVgen *vg) {
  if (vg->cap_born != 0u && 2u * vg->n_born < vg->cap_born) {
    return 1u;
  }
  u64 live = 0u;
  for (u32 g = 0u; g < vg->cap_kids; g++) {
    live += vg->kids[g].n;
  }
  u64 cap = 1024u;
  while (cap < 4u * live) {
    cap *= 2u;
  }
  CnfVgBorn *old = vg->born, *t = cap > 1u << 30 ? NULL : (CnfVgBorn *)calloc(cap, sizeof(CnfVgBorn));
  if (t == NULL) {
    return 0u;
  }
  CnfVgen was = *vg;
  vg->born     = t;
  vg->cap_born = (u32)cap;
  vg->n_born   = 0u;
  for (u32 g = 0u; old != NULL && g < vg->cap_kids; g++) {
    for (u32 i = 0u; i < vg->kids[g].n; i++) {
      u64        num = vg->kids[g].num[i] & ~CNF_VG_GONE;
      CnfVgBorn *to = cnf_vg_born_at(vg, num);
      vg->n_born += to->num == 0u;
      *to = (CnfVgBorn){ num, cnf_vg_born_at(&was, num)->id };
    }
  }
  free(old);
  return 1u;
}

static u8 cnf_vg_kids_reserve(CnfState *s, CnfVgen *vg) {
  if (s->n_guards <= vg->cap_kids) {
    return 1u;
  }
  u32 nc = vt_grow_cap(vg->cap_kids ? vg->cap_kids : 64u, s->n_guards, sizeof(CnfVgKids));
  CnfVgKids *nk = nc ? (CnfVgKids *)realloc(vg->kids, (size_t)nc * sizeof(CnfVgKids)) : NULL;
  if (nk == NULL) {
    cnf_vg_model_lost(s);
    return 0u;
  }
  memset(nk + vg->cap_kids, 0, (size_t)(nc - vg->cap_kids) * sizeof(CnfVgKids));
  vg->kids     = nk;
  vg->cap_kids = nc;
  return 1u;
}

// A clause numbered num is built under assumption set `as`
// (Splitter::assignClauseSplitSet).
static void cnf_vg_bear(CnfState *s, u32 as, u64 num) {
  if (as == 0u || as == ~0u || !cnf_vgen_back_on(s)) {
    return;
  }
  CnfVgen *vg = s->vgen;
  u32      n;
  const u32 *g = cnf_aset_list(s, as, &n);
  if (!cnf_vg_kids_reserve(s, vg)) {
    return;
  }
  if (!cnf_vg_born_reserve(vg)) {
    cnf_vg_model_lost(s);
    return;
  }
  for (u32 i = 0u; i < n; i++) {
    CnfVgKids *k = &vg->kids[g[i]];
    if (!vt_grow((void **)&k->num, &k->cap, k->n + 1u, sizeof(u64))) {
      cnf_vg_model_lost(s);
      return;
    }
    k->num[k->n++] = num;
  }
  CnfVgBorn *to = cnf_vg_born_at(vg, num);
  vg->n_born += to->num == 0u;
  *to = (CnfVgBorn){ num, CNF_VG_NO_ID };
}

// num 0: the next conclusion of this activation.
static u32 cnf_vg_assumes(CnfState *s, u32 pa, u32 pb) {
  return cnf_aset_union(s, pa != FOL_NO_PARENT ? s->cassume[pa] : 0u,
                        pb != FOL_NO_PARENT ? s->cassume[pb] : 0u);
}

static void cnf_vg_emit_num(CnfState *s, FolClause *r, FolInference rule, u32 pa, u32 pb,
                            CnfVgMark m, u64 num) {
  CnfVgen *vg = s->vgen;
  if (vg->lost) {
    fol_lost((FolLostWhy)(vg->lost - 1u));
    vg->lost = 0u;
    if (r != NULL) {
      fol_clause_free(r);
      r = NULL;
    }
  }
  if (r == NULL) {
    cnf_reclaim(m.mark, m.gc, m.kbo);
    return;
  }
  if (!vt_grow((void **)&vg->pend, &vg->cap_pend, vg->n_pend + 1u, sizeof(CnfVgNew))) {
    fol_lost(FOL_LOST_ALLOC);
    fol_clause_free(r);
    cnf_reclaim(m.mark, m.gc, m.kbo);
    return;
  }
  if (s->var_limit == 0u || fol_clause_nvars(r) <= s->var_limit) {
    cnf_trace_new(s, r, rule, pa, pb, FOL_NO_PARENT);
  }
  cnf_vg_see_lits(vg, r);
  u32 as  = cnf_vg_assumes(s, pa, pb);
  u8  imm = cnf_vg_immediate(s, r, as);
  u32 at  = cnf_vg_pack_clause(vg, r);
  if (at != CNF_VG_UNPACKED) {
    cnf_reclaim(m.mark, m.gc, m.kbo);
  }
  num = num != 0u ? num : (CNF_VG_ACT(vg->act) | ++vg->cidx);
  vg->pend[vg->n_pend++] = (CnfVgNew){ .c = r, .rule = rule, .pa = pa, .pb = pb, .num = num,
                                       .at = at, .fd = CNF_VG_NO_FD, .imm = imm, .as = as };
  cnf_vg_bear(s, as, num);
}

static void cnf_vg_emit(CnfState *s, FolClause *r, FolInference rule, u32 pa, u32 pb,
                        CnfVgMark m) {
  cnf_vg_emit_num(s, r, rule, pa, pb, m, 0u);
}

// A simplification by clause pa made d out of clause pb: d takes a number
// and goes to the end of the queue like any new clause
// (SaturationAlgorithm::addNewClause).  Discount builds its backward
// replacements before the activation; they wait below the given's
// conclusions on the stack (Discount.cpp:30-41).  0 with d untouched when
// no queue takes it.
static u8 cnf_vgen_requeue(CnfState *s, FolClause *d, FolInference rule, u32 pa, u32 pb,
                           u8 is_sub) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || (!vg->flushing && !(s->discount && vg->gen)) ||
      !vt_grow((void **)&vg->pend, &vg->cap_pend, vg->n_pend + 1u, sizeof(CnfVgNew))) {
    return 0u;
  }
  cnf_vg_see_lits(vg, d);
  u32 as  = cnf_vg_assumes(s, pa, pb);
  u8  imm = cnf_vg_immediate(s, d, as);
  u32 at  = cnf_vg_pack_clause(vg, d);
  if (at == CNF_VG_UNPACKED) {
    return 0u;
  }
  u64 num = cnf_vg_built(vg);
  vg->pend[vg->n_pend++] = (CnfVgNew){ .c = d, .rule = rule, .pa = pa, .pb = pb, .num = num,
                                       .at = at, .fd = CNF_VG_NO_FD, .simp = (u8)(1u + is_sub),
                                       .imm = imm, .as = as };
  cnf_vg_bear(s, as, num);
  return 1u;
}

// Under Vampire's AVATAR an empty clause takes the same way: it is one more
// clause of its assumptions, and the SAT solver sees it in its turn.
static u8 cnf_vgen_requeue_empty(CnfState *s, FolClause *d, FolInference rule, u32 pa, u32 pb,
                                 u8 is_sub) {
  return s->vav_queue && fol_clause_is_empty(d) && cnf_vgen_requeue(s, d, rule, pa, pb, is_sub);
}

// cnf_turn_step rewrote the queued clause c into d by `unit`: d goes to
// the end of the queue as a clause of its own, numbered now
// (SaturationAlgorithm.cpp:906-1036).  In proof mode c is kept, packed,
// for the chain of rewrites the stored clause cites.  0: d is lost.
static u8 cnf_vgen_step(CnfState *s, FolClause *c, FolClause *d, u32 unit) {
  CnfVgen *vg = s->vgen;
  u32      fd = vg->cur_e.fd;
  vg->fd_for = NULL;
  if (s->retain_dead) {
    u32 at = CNF_VG_UNPACKED;
    if (vt_grow((void **)&vg->fdl, &vg->cap_fdl, vg->n_fdl + 1u, sizeof(CnfVgFd))) {
      // The queue owns the packed input until the entire batch drains.
      at = vg->cur_e.at;
      if (at == CNF_VG_UNPACKED || !vg->snap_ok || cnf_vg_replaced(vg, c)) {
        at = cnf_vg_pack_clause(vg, c);
      }
    }
    if (at == CNF_VG_UNPACKED) {
      fol_clause_free(c);
      fol_clause_free(d);
      return 0u;
    }
    u32 signs = vg->n_pk;
    if (c->n_lits == 1u) {
      signs = c->lits[0].sign;
    } else {
      for (u32 j = 0u; j < c->n_lits; j++) {
        if (!cnf_vg_pk_put(vg, c->lits[j].sign)) {
          vg->n_pk = signs;
          fol_clause_free(c);
          fol_clause_free(d);
          return 0u;
        }
      }
    }
    vg->fdl[vg->n_fdl] = (CnfVgFd){ .at = at, .unit = unit, .prev = fd,
                                     .n_lits = c->n_lits, .signs = signs };
    fd = vg->n_fdl++;
  }
  CnfVgNew e = vg->cur_e;
  fol_clause_free(c);
  u32 at = CNF_VG_UNPACKED;
  e.as  = cnf_aset_union(s, e.as, s->cassume[unit]);
  e.imm = cnf_vg_immediate(s, d, e.as);
  if (vt_grow((void **)&vg->pend, &vg->cap_pend, vg->n_pend + 1u, sizeof(CnfVgNew))) {
    at = cnf_vg_pack_clause(vg, d);
  }
  if (at == CNF_VG_UNPACKED) {
    fol_clause_free(d);
    return 0u;
  }
  e.c    = d;
  e.at   = at;
  e.num  = cnf_vg_built(vg);
  e.fd   = fd;
  e.rw   = 1u;
  e.goal = (u8)(e.goal | (s->cgoal[unit] & ~CNF_THEORY_AXIOM));
  vg->pend[vg->n_pend++] = e;
  cnf_vg_bear(s, e.as, e.num);
  return 1u;
}

// c is about to be stored in its turn: the pending steps are its own.
static void cnf_vgen_fd_begin(CnfState *s, FolClause *c) {
  if (s->retain_dead && s->vgen != NULL && s->vgen->fd_for == c) {
    cnf_fd_clear_pending(s);
    cnf_vgen_fd_restore(s, c);
  }
}

// The rewrites behind the queued clause c, oldest first, become the
// pending steps that its store attaches (cnf_fd_attach).
static void cnf_vgen_fd_restore(CnfState *s, FolClause *c) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || vg->fd_for != c) {
    return;
  }
  vg->fd_for = NULL;
  u32 n = 0u;
  for (u32 k = vg->cur_e.fd; k != CNF_VG_NO_FD; k = vg->fdl[k].prev) {
    n++;
  }
  if (n == 0u) {
    return;
  }
  // The pending list is initially empty. Use its rule array to reverse
  // the links once, then fill it in the order the proof will cite.
  CnfFdRec *r = &s->fd_pend;
  if (!cnf_fd_reserve(s, n)) {
    return;
  }
  u32 k = vg->cur_e.fd;
  for (u32 i = n; i-- > 0u;) {
    r->rule[i] = k;
    k = vg->fdl[k].prev;
  }
  for (u32 i = 0u; i < n; i++) {
    const CnfVgFd *f = &vg->fdl[r->rule[i]];
    FolClause     *t = fol_clause_new(f->n_lits);
    if (t == NULL) {
      cnf_fd_clear_pending(s);
      s->status = ATP_ABORTED;
      return;
    }
    u32 at = f->at;
    for (u32 l = 0u; l < f->n_lits; l++) {
      t->lits[l].sign = f->n_lits == 1u ? (u8)f->signs : (u8)cnf_vg_pk_get(vg, f->signs + l);
      t->lits[l].atom = cnf_vg_unpack(vg, &at);
    }
    if (i == 0u) {
      r->pre = t;
    } else {
      r->mid[i - 1u] = t;
    }
    r->rule[i] = f->unit;
    r->n++;
  }
  s->fd_pend_final = c;
}

// LRS::poppedFromUnprocessed and shouldUpdateLimits (Saturation/LRS.cpp:
// 40-73): every clause off the unprocessed queue counts toward the next
// limit update, each 500th, each 51st while a limit holds, none before the
// eleventh activation.
static void cnf_vg_lrs_popped(CnfState *s) {
  u32 selections = s->vgen->selections;
  if (s->lrs_est == NULL || selections <= 10u) {
    return;
  }
  u32 cnt = ++s->lrs_pops;
  if (cnt != 500u && !(cnf_lrs_limited(s) && cnt > 50u)) {
    return;
  }
  s->lrs_pops = 0u;
  u32 reach;
  if (s->lrs_est(s->lrs_est_ctx, selections, &reach)) {
    cnf_lrs_tick(s, reach);
  }
}

// One queued clause's turn.  With `turn` (clauses wait behind it) a
// forward rewrite sends it back to the queue (cnf_vgen_step).
static void cnf_vg_turn(CnfState *s, CnfVgen *vg, const CnfVgNew *e, u8 turn) {
  if (e->c == NULL) {
    cnf_vg_back_turn(s, vg, e->pa);
    return;
  }
  FolClause *c = e->c;
  CnfVgMark  m = cnf_vg_mark(s);
  u32        at = e->at;
  if (s->discount) {
    cnf_vg_share_begin(vg);
  }
  for (u32 k = 0; k < c->n_lits && at != CNF_VG_UNPACKED; k++) {
    c->lits[k].atom = cnf_vg_unpack(vg, &at);
  }
  cnf_vg_hand_over(vg, c);
  vg->cur_e   = *e;
  vg->fd_for  = c;
  // A simplified clause is derived from the goal when either premise is
  // (Kernel/Inference.cpp:314-330): the units of its earlier turns count.
  u8 goal_saved = s->goal_next;
  s->goal_next |= e->goal;
  vg->turning = 1u;
  vg->cur      = 0u;
  vg->raw      = e->simp ? 2u : 1u;
  // Subsumption sees each rewrite before the next one is tried.
  vg->turn     = turn || s->vav_queue || (s->fsr && c->n_lits > 1u);
  vg->cur_num  = e->num;
  u32 first = s->n, target = e->pb;
  u8  is_sub = e->simp == 2u;
  cnf_consider(s, c, e->rule, e->pa, e->pb);
  vg->raw      = 0u;
  vg->turn     = 0u;
  if (is_sub && s->n > first && s->trace[first].parent_b == target) {
    cnf_retired_by(s, target, s->trace[first].parent_a, first);
  }
  vg->turning  = 0u;
  s->goal_next = goal_saved;
  vg->fd_for  = NULL;
  vg->cur     = 0u;
  vg->snap_ok = 0u;
  cnf_vg_share_end(vg, s->n != m.n0);
  cnf_reclaim_consider(s, m.n0, m.mark, m.gc, m.kbo);
}

// A forward rewrite inside a turn: its unit's goal bits pass to the result,
// which is no theory axiom when its unit is one.
static void cnf_vgen_goal_add(CnfState *s, u32 unit) {
  if (s->vgen != NULL && s->vgen->turning) {
    s->goal_next |= s->cgoal[unit] & ~CNF_THEORY_AXIOM;
  }
}

static u8 cnf_vgen_turning(const CnfState *s) {
  return s->vgen != NULL && s->vgen->turning;
}

// The queued clause as it was handed over: nothing simplified it since.
static u8 cnf_vgen_intact(const CnfState *s, const FolClause *c) {
  return s->vgen != NULL && s->vgen->snap_ok && !cnf_vg_replaced(s->vgen, c);
}

// The clause taking its turn lost a trivial literal, a stored step of its
// own: c goes on under the number the queue gave it.
static void cnf_vgen_turn_as(CnfState *s, const FolClause *c, FolInference rule, u32 pa) {
  CnfVgen *vg = s->vgen;
  vg->cur_e.rule = rule;
  vg->cur_e.pa   = pa;
  vg->cur_e.pb   = FOL_NO_PARENT;
  vg->cur_e.at   = CNF_VG_UNPACKED;
  vg->cur_e.fd   = CNF_VG_NO_FD;
  vg->cur_e.simp = 1u;
  vg->fd_for     = NULL;
  vg->cur        = vg->cur_e.num;
  cnf_vg_hand_over(vg, c);
}

// A lane-local xorshift32 stream. Zero keeps the unshuffled order.
fn u32 cnf_shuffle_pick(u32 *state, u32 n) {
  u32 x = *state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return (u32)(((u64)x * n) >> 32);
}

// Shuffle the conclusions of this turn together, keeping each clause's
// number, packed atoms and proof parents (SaturationAlgorithm.cpp:807-818).
// They enter the queue last first, and a clause that loses a literal there
// is a new one.
static void cnf_vg_queue_order(CnfState *s, CnfVgen *vg, u32 from) {
  CnfVgNew *e = vg->pend + from;
  u32       n = vg->n_pend - from, *state = &vg->shuffle;
  if (*state) {
    for (u32 i = n; i > 1u; i--) {
      u32 j = cnf_shuffle_pick(state, i);
      CnfVgNew t = e[j];
      e[j] = e[i - 1u];
      e[i - 1u] = t;
    }
  }
  for (u32 i = 0u; i + 1u < n - i; i++) {
    CnfVgNew t = e[i];
    e[i] = e[n - 1u - i];
    e[n - 1u - i] = t;
  }
  for (u32 i = 0u; i < n; i++) {
    FolClause *c = e[i].imm == CNF_VG_EVALUATE ? cnf_vav_copy(e[i].c) : NULL;
    if (c != NULL) {
      CnfVgMark m = cnf_vg_mark(s);
      u32       at = e[i].at;
      if (s->discount) {
        cnf_vg_share_begin(vg);
      }
      for (u32 k = 0u; k < c->n_lits && at != CNF_VG_UNPACKED; k++) {
        c->lits[k].atom = cnf_vg_unpack(vg, &at);
      }
      e[i].imm = cnf_vg_evaluate(s, c);
      fol_clause_free(c);
      cnf_vg_share_end(vg, 0u);
      cnf_reclaim(m.mark, m.gc, m.kbo);
    }
    if (e[i].imm) {
      e[i].raw   = e[i].num;
      e[i].num   = cnf_vg_built(vg);
      e[i].empty = e[i].imm == CNF_VG_NEW_EMPTY;
      e[i].imm   = 0u;
      cnf_vg_bear(s, e[i].as, e[i].num);
    }
  }
}

// The clauses waiting from `from` on enter the queue.  An empty one goes to
// the SAT solver there and then (SaturationAlgorithm::addUnprocessedClause).
static void cnf_vg_queue(CnfState *s, CnfVgen *vg, u32 from) {
  cnf_vg_queue_order(s, vg, from);
  u32 end = vg->n_pend, keep = from;
  for (u32 i = from; i < end; i++) {
    CnfVgNew e = vg->pend[i];
    if (e.c == NULL || !(e.empty || fol_clause_is_empty(e.c)) || !cnf_scan_running(s)) {
      vg->pend[keep++] = e;
      continue;
    }
    cnf_vg_gone(s, vg, &e, 0u);
    cnf_vg_turn(s, vg, &e, 0u);
  }
  if (keep < end) {
    memmove(vg->pend + keep, vg->pend + end, (size_t)(vg->n_pend - end) * sizeof(CnfVgNew));
    vg->n_pend -= end - keep;
  }
}

// Vampire's unprocessed queue.  It builds all of a given's conclusions,
// then moves them off a stack, the last one first, into a queue it
// simplifies from the front (SaturationAlgorithm::activate and
// newClausesToUnprocessed, Saturation/SaturationAlgorithm.cpp:1097-1172,
// 805-836).  Under Otter and LRS a retained clause simplifies at once
// (Saturation/Otter.cpp:46-69), so the order decides which of two
// clauses rewrites the other, and whether as a forward or as a backward
// simplification.  Every clause a simplification builds takes the same
// way, off the stack to the end of the queue: a forward replacement,
// one rewrite a turn (SaturationAlgorithm.cpp:906-1036; the last clause
// in the queue takes all of its rewrites at once, as nothing else would
// move before them), and the backward replacements a retained clause
// makes, the last built first.
static void cnf_vg_run(CnfState *s, CnfVgen *vg) {
  vg->flushing = 1u;
  for (u32 head = 0u; head < vg->n_pend; head++) {
    CnfVgNew e = vg->pend[head];
    if (!cnf_scan_running(s)) {
      fol_clause_free(e.c);
      continue;
    }
    u32 n0 = vg->n_pend;
    cnf_vg_lrs_popped(s);
    cnf_vg_turn(s, vg, &e, head + 1u < vg->n_pend);
    cnf_vg_queue(s, vg, n0);
  }
  vg->n_fdl = 0u;
  vg->n_pend = 0u;
  vg->n_pk = 0u;
  vg->keep_below = 0u;
  vg->flushing = 0u;
}

static void cnf_vg_flush(CnfState *s, CnfVgen *vg) {
  if (vg->flushing) {
    return;
  }
  vg->flushing = 1u;
  cnf_vg_queue(s, vg, 0u);
  cnf_vg_run(s, vg);
}

// Literals of a conclusion before its duplicates merge.
#define CNF_VG_RAW_LITS (2u * FOL_MAX_LITS)

static FolClause *cnf_vg_clause(FolLit *lits, u32 n) {
  if (n > g_fol_lit_limit) {
    u32 k = 0u;
    for (u32 i = 0u; i < n; i++) {
      u32 j = 0u;
      while (j < k && (lits[j].sign != lits[i].sign || !term_eq_struct(lits[j].atom, lits[i].atom))) {
        j++;
      }
      if (j == k) {
        lits[k++] = lits[i];
      }
    }
    n = k;
  }
  if (n > g_fol_lit_limit) {
    fol_lost(FOL_LOST_LITS);
    return NULL;
  }
  FolClause *r = fol_clause_new(n);
  if (r == NULL) {
    return NULL;
  }
  for (u32 i = 0; i < n; i++) {
    r->lits[i] = lits[i];
  }
  return r;
}

#include "extensionality.c"
#include "urr.c"

// Vampire asks the main selector's isBGComplete(), even for an axiom
// whose selected prefix was set by the separate total SOS selector.
static u8 cnf_vg_aftercheck(const CnfState *s, u32 id) {
  if (!s->lma || !s->vq_lit || !s->sup_on || s->vgen->nsel[id] <= 1u ||
      !cnf_has_ordering(s) || s->cnf_rpo || s->cnf_wpo) {
    return 0u;
  }
  switch (s->cnf_select) {
    case CNF_SELECT_NONE:
    case CNF_SELECT_VAMP_1:
    case CNF_SELECT_VAMP_2:
    case CNF_SELECT_VAMP_3:
    case CNF_SELECT_VAMP_4:
    case CNF_SELECT_VAMP_10:
    case CNF_SELECT_VAMP_10_BEST:
    case CNF_SELECT_LOOKAHEAD_11:
    case CNF_SELECT_SPASS_21:
    case CNF_SELECT_SPASS_22:
    case CNF_SELECT_E_30:
    case CNF_SELECT_E_31:
    case CNF_SELECT_E_32:
    case CNF_SELECT_E_33:
    case CNF_SELECT_E_34:
    case CNF_SELECT_E_35: {
      return 1u;
    }
    default: {
      return 0u;
    }
  }
}

// Append the surviving instances in selected order. Apply the removed
// literal first, with the same variable map as its competitors. Only
// binary resolution requires strictness for selection-positive ties.
static u8 cnf_vg_rest(CnfState *s, u32 id, const FolClause *c, u32 drop, u32 off,
                      const FolSubst *sb, u8 resolution, FolLit *out, u32 *no) {
  CnfVgen *vg = s->vgen;
  u32 check = cnf_vg_aftercheck(s, id) ? vg->nsel[id] : 0u;
  FolLit pivot = {0};
  if (check) {
    pivot = cnf_vg_lit(vg, c->lits[drop], off, sb);
  }
  for (u32 k = 0u; k < c->n_lits; k++) {
    u32 x = vg->ord[id][k];
    if (x == drop) {
      continue;
    }
    FolLit cur = cnf_vg_lit(vg, c->lits[x], off, sb);
    if (k < check) {
      KboCmp cmp = cnf_vlit_cmp(s, &cur, &pivot);
      if (cmp == KBO_GT || (resolution && cmp == KBO_EQ && !cnf_sel_sign(s, cur))) {
        return 0u;
      }
    }
    out[(*no)++] = cur;
  }
  return !vg->lost;
}

// BinaryResolution (Inferences/BinaryResolution.cpp:60-200): the given's
// selected non-equality literals against the complementary tree; the
// conclusion is the given's other literals, then the partner's.
static void cnf_vg_resolution(CnfState *s, CnfVgen *vg, u32 g, const FolClause *gc) {
  if (s->no_br) {
    return;
  }
  for (u32 q = 0; q < vg->nsel[g] && s->status == ATP_RUNNING; q++) {
    u32 li = vg->ord[g][q];
    FolLit L = gc->lits[li];
    if (term_tag(L.atom) != TAG_CTR || fol_atom_is_eq(L.atom)) {
      continue;
    }
    VtTree *t = cnf_vg_lit_tree(vg, CNF_VG_BR, L.atom, (u8)(L.sign ^ 1u), 0u);
    if (t == NULL) {
      continue;
    }
    vg->n_hit = 0u;
    fol_vt_unify_lit(vg->vt, t, L.atom, cnf_vg_hit, vg);
    u32 nh;
    VtEnt *hits = cnf_vg_snap(vg, &nh);
    if (hits == NULL) {
      continue;
    }
    for (u32 h = 0; h < nh && cnf_scan_running(s); h++) {
      u32 p = hits[h].id, pj = hits[h].lit;
      const FolClause *pc = cnf_vg_partner(s, vg, p);
      if (pc == NULL || (s->sos_on == 1u && !cnf_goal(s, g) && !cnf_goal(s, p))) {
        continue;
      }
      CnfVgMark m = cnf_vg_mark(s);
      FolSubst sb = {{0}};
      FolClause *r = NULL;
      if (fol_unify(L.atom, thvm_rename_vars(pc->lits[pj].atom, CNF_VG_OFF), &sb)) {
        FolLit out[CNF_VG_RAW_LITS];
        u32 no = 0u;
        cnf_vg_ren_reset(vg);
        // PartialRedundancyHandler::handleResolution (:446-479).
        u8 skip = !cnf_vg_rest(s, g, gc, li, 0u, &sb, 1u, out, &no) ||
                  !cnf_vg_rest(s, p, pc, pj, CNF_VG_OFF, &sb, 1u, out, &no) ||
                  cnf_vg_pr_blocked(vg, g, 0u, &sb) ||
                  cnf_vg_pr_blocked(vg, p, CNF_VG_OFF, &sb);
        if (!skip && pc->lits[pj].sign == 0u) {
          cnf_vg_pr_insert(vg, g, gc, 0u, &sb, pc, s->cassume[p]);
        } else if (!skip) {
          cnf_vg_pr_insert(vg, p, pc, CNF_VG_OFF, &sb, gc, s->cassume[g]);
        }
        r = skip ? NULL : cnf_vg_clause(out, no);
      }
      cnf_vg_emit(s, r, FOL_INF_RESOLVE, g, p, m);
    }
    free(hits);
  }
}

// Factoring (Inferences/Factoring.cpp:40-150): pairs (i, j), i selected,
// j after i; the factor keeps literal i and drops j.
static void cnf_vg_factoring(CnfState *s, CnfVgen *vg, u32 g, const FolClause *gc) {
  u32 n = gc->n_lits, ns = vg->nsel[g];
  if (n <= 1u || (s->sos_on == 1u && !cnf_goal(s, g))) {
    return;
  }
  if (ns == 1u && cnf_sel_sign(s, gc->lits[vg->ord[g][0]]) != 0u) {
    return;
  }
  for (u32 i = 0; i < ns && s->status == ATP_RUNNING; i++) {
    for (u32 j = i + 1u; j < n && s->status == ATP_RUNNING; j++) {
      FolLit l1 = gc->lits[vg->ord[g][i]], l2 = gc->lits[vg->ord[g][j]];
      if (fol_atom_is_eq(l1.atom) || l1.sign != l2.sign ||
          term_tag(l1.atom) != TAG_CTR || term_tag(l2.atom) != TAG_CTR ||
          term_ext(l1.atom) != term_ext(l2.atom) || cnf_sel_sign(s, l1) != 0u) {
        continue;
      }
      CnfVgMark m = cnf_vg_mark(s);
      FolSubst sb = {{0}};
      FolClause *r = NULL;
      if (fol_unify(l1.atom, l2.atom, &sb)) {
        FolLit out[FOL_MAX_LITS];
        u32 no = 0u;
        cnf_vg_ren_reset(vg);
        if (cnf_vg_rest(s, g, gc, vg->ord[g][j], 0u, &sb, 0u, out, &no)) {
          r = cnf_vg_clause(out, no);
        }
      }
      cnf_vg_emit(s, r, FOL_INF_FACTOR, g, FOL_NO_PARENT, m);
    }
  }
}

// Superposition::checkSuperpositionFromVariable
// (Inferences/Superposition.cpp:178-213).
static u8 cnf_vg_sfv_ok(CnfVgen *vg, const FolClause *ec, u32 eli, Term x) {
  for (u32 i = 0; i < ec->n_lits; i++) {
    if (i == eli) {
      continue;
    }
    Term at = ec->lits[i].atom;
    if (fol_atom_is_eq(at)) {
      for (u32 k = 0; k < 2u; k++) {
        Term a = term_ctr_at(at, k);
        if (term_tag(a) == TAG_CTR && cnf_vg_contains(vg, a, x, 0u)) {
          return 0u;
        }
      }
    } else if (cnf_vg_contains(vg, at, x, 0u)) {
      return 0u;
    }
  }
  return 1u;
}

// The weight of t under sb, the instance unbuilt
// (ResultSubstitution::getApplicationWeight).
static u32 cnf_vg_ap_weight(Term t, u32 off, const FolSubst *sb, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    u32 v = term_ext(t) + off;
    if (v < FOL_MAX_VAR && sb->bindings[v] != 0 && depth < 512u) {
      return cnf_vg_ap_weight(sb->bindings[v], 0u, sb, depth + 1u);
    }
    return 1u;
  }
  if (term_tag(t) != TAG_CTR || depth >= 512u) {
    return 1u;
  }
  u32 w = 1u, n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    w += cnf_vg_ap_weight(term_ctr_at(t, i), off, sb, depth + 1u);
  }
  return w;
}

// Occurrences of sub in t (Term::countSubtermOccurrences).
static u32 cnf_vg_occurrences(Term t, Term sub, u32 depth) {
  if (kbo_eq(t, sub)) {
    return 1u;
  }
  if (term_tag(t) != TAG_CTR || depth >= 512u) {
    return 0u;
  }
  u32 c = 0u, n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    c += cnf_vg_occurrences(term_ctr_at(t, i), sub, depth + 1u);
  }
  return c;
}

// Superposition::earlyWeightLimitCheck (Inferences/Superposition.cpp:
// 206-276): 1 when the conclusion is sure to be heavier than the weight
// limit, told from the premises and the weights of instances, unbuilt.
// Unsigned and wrapping, as Vampire's is.
static u8 cnf_vg_lrs_early(const CnfState *s, u32 cap, u8 goal, const FolClause *rc, u32 rli,
                           Term rw_term, u32 rw_off, const FolClause *ec, u32 eli,
                           Term lhs, Term tgt, u32 eq_off, const FolSubst *sb) {
  u32 rest = 0u;
  for (u32 i = 0; i < rc->n_lits; i++) {
    if (i != rli) {
      rest += cnf_term_symcount(rc->lits[i].atom);
    }
  }
  for (u32 i = 0; i < ec->n_lits; i++) {
    if (i != eli) {
      rest += cnf_term_symcount(ec->lits[i].atom);
    }
  }
  if (cnf_lrs_over_weight(s, cap, rest + cnf_term_symcount(tgt), goal)) {
    return 1u;
  }
  i64 bal = (i64)cnf_vg_ap_weight(tgt, eq_off, sb, 0u) - (i64)cnf_vg_ap_weight(lhs, eq_off, sb, 0u);
  Term rl = rc->lits[rli].atom;
  u32 rlw = cnf_term_symcount(rl);
  if (bal >= 0 && cnf_lrs_over_weight(s, cap, rest + (u32)((i64)rlw + bal), goal)) {
    return 1u;
  }
  u32 cnt = (bal == 0) ? 0u : cnf_vg_occurrences(rl, rw_term, 0u);
  if (cnt > 1u && cnf_lrs_over_weight(s, cap, rest + (u32)((i64)rlw + bal * (i64)cnt), goal)) {
    return 1u;
  }
  u32 fin = (u32)((i64)cnf_vg_ap_weight(rl, rw_off, sb, 0u) + bal * (i64)cnt);
  return cnf_lrs_over_weight(s, cap, rest + fin, goal);
}

// Superposition::performSuperposition (Inferences/Superposition.cpp:
// 284-520): eqClause's literal eli, side es, rewrites rwTerm in rwClause's
// literal rli.  eq_res: the equation is the retrieved side, bank CNF_VG_OFF.
static void cnf_vg_perform(CnfState *s, CnfVgen *vg,
                           u32 rw, const FolClause *rc, u32 rli, Term rw_term,
                           u32 eq, const FolClause *ec, u32 eli, u32 es, u8 eq_res) {
  u32 rw_off = eq_res ? 0u : CNF_VG_OFF, eq_off = eq_res ? CNF_VG_OFF : 0u;
  if (s->sos_on == 1u && !cnf_goal(s, rw) && !cnf_goal(s, eq)) {
    return;
  }
  Term eq_atom = ec->lits[eli].atom;
  Term lhs = term_ctr_at(eq_atom, es), tgt = term_ctr_at(eq_atom, 1u - es);
  if (term_tag(lhs) == TAG_FVR && !cnf_vg_sfv_ok(vg, ec, eli, lhs)) {
    return;
  }
  CnfVgMark m = cnf_vg_mark(s);
  FolSubst sb = {{0}};
  Term a = rw_off ? thvm_rename_vars(rw_term, rw_off) : rw_term;
  Term b = eq_off ? thvm_rename_vars(lhs, eq_off) : lhs;
  FolClause *r = NULL;
  if (fol_unify(a, b, &sb)) {
    cnf_vg_ren_reset(vg);
    // Under LRS, a conclusion past the age limit whose weight must pass the
    // weight limit is not built (Superposition.cpp:314-340).
    u8 goal = (u8)((s->cgoal[rw] | s->cgoal[eq]) & 1u);
    u32 cap = ~0u;
    if (cnf_lrs_vampire(s) && (!s->avatar_on || rc->n_lits + ec->n_lits == 2u)) {
      cap = cnf_lrs_paramod_cap(s, rw, eq);
    }
    u8 strike = cap != ~0u;
    if (strike && cnf_vg_lrs_early(s, cap, goal, rc, rli, rw_term, rw_off, ec, eli,
                                   lhs, tgt, eq_off, &sb)) {
      s->lrs_dropped++;
      cnf_vg_emit(s, NULL, FOL_INF_PARAMOD, rw, eq, m);
      return;
    }
    // PartialRedundancyHandler::checkSuperposition (:365-394).
    if (cnf_vg_pr_blocked(vg, eq, eq_off, &sb) || cnf_vg_pr_blocked(vg, rw, rw_off, &sb)) {
      cnf_vg_emit(s, NULL, FOL_INF_PARAMOD, rw, eq, m);
      return;
    }
    Term tgt_s = cnf_vg_ap(vg, tgt, eq_off, &sb, 0u);
    FolLit rw_lit_s = cnf_vg_lit(vg, rc->lits[rli], rw_off, &sb);
    Term rw_term_s = cnf_vg_ap(vg, rw_term, rw_off, &sb, 0u);
    KboCmp comp = cnf_compare(s, tgt_s, rw_term_s);
    u8 ok = !cnf_vg_ge(comp);
    if (ok && fol_atom_is_eq(rw_lit_s.atom)) {
      Term a0 = term_ctr_at(rw_lit_s.atom, 0), a1 = term_ctr_at(rw_lit_s.atom, 1);
      if (!cnf_vg_contains(vg, a0, rw_term_s, 0u)) {
        ok = !cnf_vg_ge(cnf_compare(s, a0, a1));
      } else if (!cnf_vg_contains(vg, a1, rw_term_s, 0u)) {
        ok = !cnf_vg_ge(cnf_compare(s, a1, a0));
      }
    }
    FolLit out[CNF_VG_RAW_LITS];
    u32 no = 0u;
    if (ok) {
      out[no++] = cnf_vg_replace_lit(vg, rw_lit_s, rw_term_s, tgt_s);
      if (cnf_vg_eq_taut(out[0])) {
        cnf_vg_pr_superposition(s, vg, rw, rc, rw_term, rw_term_s, tgt_s, rw_lit_s, ec,
                                s->cassume[eq], lhs, comp, rw_off, &sb);
        ok = 0u;
      }
    }
    Term lhs_s = ok ? cnf_vg_ap(vg, lhs, eq_off, &sb, 0u) : 0;
    u32 cw = (ok && strike) ? cnf_term_symcount(out[0].atom) : 0u;
    u32 rw_check = cnf_vg_aftercheck(s, rw) ? vg->nsel[rw] : 0u;
    for (u32 k = 0; ok && k < rc->n_lits; k++) {
      u32 x = vg->ord[rw][k];
      if (x == rli) {
        continue;
      }
      FolLit cur = cnf_vg_lit(vg, rc->lits[x], rw_off, &sb);
      if (!s->sims_off) {
        cur = cnf_vg_replace_lit(vg, cur, rw_term_s, tgt_s);
      }
      if (cnf_vg_eq_taut(cur)) {
        ok = 0u;
        break;
      }
      if (strike) {
        cw += cnf_term_symcount(cur.atom);
        if (cnf_lrs_over_weight(s, cap, cw, goal)) {
          s->lrs_dropped++;
          ok = 0u;
          break;
        }
      }
      if (k < rw_check && cnf_vlit_cmp(s, &cur, &rw_lit_s) == KBO_GT) {
        ok = 0u;
        break;
      }
      out[no++] = cur;
    }
    u32 eq_check = ok && cnf_vg_aftercheck(s, eq) ? vg->nsel[eq] : 0u;
    FolLit eq_lit_s = {0};
    if (eq_check) {
      eq_lit_s.atom = cnf_vg_eq_atom(vg, term_ext(ec->lits[eli].atom), lhs_s, tgt_s);
    }
    for (u32 k = 0; ok && k < ec->n_lits; k++) {
      u32 x = vg->ord[eq][k];
      if (x == eli) {
        continue;
      }
      FolLit cur = cnf_vg_lit(vg, ec->lits[x], eq_off, &sb);
      if (cnf_vg_eq_taut(cur)) {
        ok = 0u;
        break;
      }
      if (strike) {
        cw += cnf_term_symcount(cur.atom);
        if (cnf_lrs_over_weight(s, cap, cw, goal)) {
          s->lrs_dropped++;
          ok = 0u;
          break;
        }
      }
      if (k < eq_check && cnf_vg_ge(cnf_vlit_cmp(s, &cur, &eq_lit_s))) {
        ok = 0u;
        break;
      }
      out[no++] = cur;
    }
    if (ok) {
      cnf_vg_pr_superposition(s, vg, rw, rc, rw_term, rw_term_s, tgt_s, rw_lit_s, ec,
                              s->cassume[eq], lhs, comp, rw_off, &sb);
      // Substitution can create extra occurrences in the rewritten
      // literal (Superposition.cpp:481-492).
      if (strike && cnf_lrs_over_weight(s, cap, cw, goal)) {
        s->lrs_dropped++;
      } else {
        r = cnf_vg_clause(out, no);
      }
    }
  }
  cnf_vg_emit(s, r, FOL_INF_PARAMOD, rw, eq, m);
}

// Superposition::generateClauses (Inferences/Superposition.cpp:104-176):
// forward, the given's rewritable subterms against the LHS index; then
// backward, the given's equation sides against the subterm index,
// skipping the given itself.
static void cnf_vg_superposition(CnfState *s, CnfVgen *vg, u32 g, const FolClause *gc) {
  if (!s->sup_on || !cnf_has_ordering(s)) {
    return;
  }
  for (u32 q = 0; q < vg->nsel[g] && s->status == ATP_RUNNING; q++) {
    u32 li = vg->ord[g][q];
    Term at = gc->lits[li].atom;
    if (term_tag(at) != TAG_CTR) {
      continue;
    }
    vg->n_tbuf = 0u;
    u32 m = cnf_vg_subterms(s, vg, at);
    if (m == 0u) {
      continue;
    }
    Term *subs = (Term *)malloc((size_t)m * sizeof(Term));
    if (subs == NULL) {
      fol_lost(FOL_LOST_ALLOC);
      continue;
    }
    memcpy(subs, vg->tbuf, (size_t)m * sizeof(Term));
    for (u32 k = 0; k < m && s->status == ATP_RUNNING; k++) {
      vg->n_hit = 0u;
      fol_vt_unify_sorted(vg->vt, &vg->lhs, subs[k], cnf_vg_sort(at, subs[k]), cnf_vg_hit, vg);
      u32 nh;
      VtEnt *hits = cnf_vg_snap(vg, &nh);
      for (u32 h = 0; hits != NULL && h < nh && cnf_scan_running(s); h++) {
        const FolClause *ec = cnf_vg_partner(s, vg, hits[h].id);
        if (ec != NULL) {
          cnf_vg_perform(s, vg, g, gc, li, subs[k], hits[h].id, ec, hits[h].lit, hits[h].sub, 1u);
        }
      }
      free(hits);
    }
    free(subs);
  }
  for (u32 q = 0; q < vg->nsel[g] && s->status == ATP_RUNNING; q++) {
    u32 li = vg->ord[g][q];
    u32 side[2];
    u32 ns = cnf_vg_sup_lhs(s, gc->lits[li], side);
    for (u32 k = 0; k < ns && s->status == ATP_RUNNING; k++) {
      Term at = gc->lits[li].atom, lhs = term_ctr_at(at, side[k]);
      vg->n_hit = 0u;
      fol_vt_unify_sorted(vg->vt, &vg->sub, lhs, cnf_vg_sort(at, lhs), cnf_vg_hit, vg);
      u32 nh;
      VtEnt *hits = cnf_vg_snap(vg, &nh);
      for (u32 h = 0; hits != NULL && h < nh && cnf_scan_running(s); h++) {
        u32 p = hits[h].id;
        const FolClause *rc = cnf_vg_partner(s, vg, p);
        if (p == g || rc == NULL) {
          continue;
        }
        Term rw_term = cnf_vg_subterm_at(vg, rc, p, hits[h].lit, hits[h].sub);
        if (!rw_term) {
          continue;
        }
        cnf_vg_perform(s, vg, p, rc, hits[h].lit, rw_term, g, gc, li, side[k], 0u);
      }
      free(hits);
    }
  }
}

// EqualityResolution (Inferences/EqualityResolution.cpp:40-130).
static void cnf_vg_eq_resolution(CnfState *s, CnfVgen *vg, u32 g, const FolClause *gc) {
  if (s->sos_on == 1u && !cnf_goal(s, g)) {
    return;
  }
  for (u32 q = 0; q < vg->nsel[g] && s->status == ATP_RUNNING; q++) {
    u32 li = vg->ord[g][q];
    FolLit L = gc->lits[li];
    if (L.sign == 0u || !fol_atom_is_eq(L.atom)) {
      continue;
    }
    CnfVgMark m = cnf_vg_mark(s);
    FolSubst sb = {{0}};
    FolClause *r = NULL;
    if (fol_unify(term_ctr_at(L.atom, 0), term_ctr_at(L.atom, 1), &sb)) {
      FolLit out[FOL_MAX_LITS];
      u32 no = 0u;
      cnf_vg_ren_reset(vg);
      if (cnf_vg_rest(s, g, gc, li, 0u, &sb, 0u, out, &no)) {
        r = cnf_vg_clause(out, no);
      }
    }
    cnf_vg_emit(s, r, FOL_INF_REFLEX, g, FOL_NO_PARENT, m);
  }
}

// EqualityFactoring (Inferences/EqualityFactoring.cpp:40-200): a
// selected positive equation's usable side against each side of every
// other positive equation.
static void cnf_vg_eq_factoring(CnfState *s, CnfVgen *vg, u32 g, const FolClause *gc) {
  if (s->sos_on == 1u && !cnf_goal(s, g)) {
    return;
  }
  u32 n = gc->n_lits;
  for (u32 q = 0; q < vg->nsel[g] && s->status == ATP_RUNNING; q++) {
    u32 si = vg->ord[g][q];
    FolLit sl = gc->lits[si];
    u32 side[2];
    u32 ns = cnf_vg_lhs(s, sl, side);
    for (u32 a = 0; a < ns && s->status == ATP_RUNNING; a++) {
      Term s_lhs = term_ctr_at(sl.atom, side[a]), s_rhs = term_ctr_at(sl.atom, 1u - side[a]);
      for (u32 k = 0; k < n && s->status == ATP_RUNNING; k++) {
        u32 fi = vg->ord[g][k];
        FolLit fl = gc->lits[fi];
        if (fi == si || fl.sign != 0u || !fol_atom_is_eq(fl.atom) ||
            term_ext(sl.atom) != term_ext(fl.atom)) {
          continue;
        }
        for (u32 b = 0; b < 2u && s->status == ATP_RUNNING; b++) {
          Term f_lhs = term_ctr_at(fl.atom, b), f_rhs = term_ctr_at(fl.atom, 1u - b);
          CnfVgMark m = cnf_vg_mark(s);
          FolSubst sb = {{0}};
          FolClause *r = NULL;
          if (fol_unify(s_lhs, f_lhs, &sb)) {
            cnf_vg_ren_reset(vg);
            Term s_lhs_s = cnf_vg_ap(vg, s_lhs, 0u, &sb, 0u);
            Term s_rhs_s = cnf_vg_ap(vg, s_rhs, 0u, &sb, 0u);
            u8 ok = !cnf_vg_ge(cnf_compare(s, s_rhs_s, s_lhs_s));
            Term f_rhs_s = 0;
            if (ok) {
              f_rhs_s = cnf_vg_ap(vg, f_rhs, 0u, &sb, 0u);
              ok = !cnf_vg_ge(cnf_compare(s, f_rhs_s, s_lhs_s));
            }
            if (ok) {
              FolLit out[FOL_MAX_LITS];
              u32 no = 0u;
              out[no++] = (FolLit){ .atom = cnf_vg_eq_atom(vg, term_ext(sl.atom), s_rhs_s, f_rhs_s), .sign = 1u };
              if (cnf_vg_rest(s, g, gc, si, 0u, &sb, 0u, out, &no)) {
                r = cnf_vg_clause(out, no);
              }
            }
          }
          cnf_vg_emit(s, r, FOL_INF_EQ_FACTOR, g, FOL_NO_PARENT, m);
        }
      }
    }
  }
}

// Vampire's entry (SaturationAlgorithm::init, newClausesToUnprocessed):
// the input clauses reach forward simplification off the _newClauses
// stack, the last one first, so an input goes when an input after it
// subsumes it, and of two variants the earlier one goes.  Under Otter a
// retained clause also simplifies the stored ones backward
// (Otter::onClauseRetained), subsumption only when backward subsumption
// is on.  Under Discount only active clauses simplify, and under sos the
// axioms enter active unsimplified, so nothing goes then (nor when a
// caller made clauses active itself).  The inputs not
// reached yet, and provenance-only records (cpicked, standing for their
// components), are parked (cstale) while the pass runs: no subsumer.
// Whether an input clause holds an equation.
static u8 cnf_vg_input_eq(const CnfState *s) {
  for (u32 i = 0; i < s->n; i++) {
    const FolClause *c = s->clauses[i];
    for (u32 k = 0; c != NULL && k < c->n_lits; k++) {
      if (fol_atom_is_eq(c->lits[k].atom)) {
        return 1u;
      }
    }
  }
  return 0u;
}

// An input clause also meets demodulation on its way to the passive
// container (Saturation/SaturationAlgorithm.cpp:1186-1213): one rewrite
// by a clause that entered before it (ForwardDemodulation::perform,
// here cnf_vstep) sends the replacement to the queue behind the inputs,
// 1 when it did.  When the input stays, Otter's onClauseRetained lets it
// rewrite the others (Saturation/Otter.cpp:64-69, cnf_vg_entry_turn).
// Clauses still to enter are parked, so no rule of theirs applies.
static u8 cnf_vgen_entry_rewrite(CnfState *s, u32 id) {
  cnf_otter_sync(s);
  FolClause *c = s->clauses[id];
  u32        best = ~0u;
  u64        mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolClause *d = cnf_vstep(s, c, s->cassume[id], &best);
  if (d != NULL && cnf_aset_subset(s, s->cassume[s->ueq[best]], s->cassume[id])) {
    cnf_bdem_replace(s, s->ueq[best], id, c, d, 1u, s->n, mark, gc_snap, kbo_snap);
    return 1u;
  }
  if (d != NULL) {
    fol_clause_free(d);
  }
  cnf_reclaim(mark, gc_snap, kbo_snap);
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  return 0u;
}

// The replacement d of entering input id waits behind the other inputs.
// 1 when it does, or when time ran out.
static u8 cnf_vg_entry_put(CnfState *s, u32 id, FolClause *d, FolInference rule, u32 side,
                           u64 mark, u64 gc_snap, u64 kbo_snap) {
  if (g_cnf_late) {
    fol_clause_free(d);
    s->status = ATP_ABORTED;
    return 1u;
  }
  if (d == NULL) {
    return 0u;
  }
  if (!cnf_vgen_requeue(s, d, rule, side, id, 1u)) {
    fol_clause_free(d);
    return 0u;
  }
  cnf_trace_new(s, d, rule, side, id, FOL_NO_PARENT);
  cnf_retire(s, id);
  cnf_reclaim(mark, gc_snap, kbo_snap);
  return 1u;
}

// Subsumption resolution of an entering input. The shorter clause waits
// behind the other inputs like any replacement (forwardSimplify, addNewClause).
static u8 cnf_vgen_entry_fsr(CnfState *s, u32 id) {
  if (!s->fsr) {
    return 0u;
  }
  u64          mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32          side = FOL_NO_PARENT;
  CnfClauseSig sig;
  cnf_stored_sig(s, id, &sig);
  FolClause *d = cnf_fsr_shorten_ex(s, s->clauses[id], s->cassume[id], &side, 0u, &sig);
  return cnf_vg_entry_put(s, id, d, FOL_INF_RESOLVE, side, mark, gc_snap, kbo_snap);
}

// Subsumption demodulation and literal rewriting of an entering input,
// behind demodulation as for every new clause (cnf_simplify_new).
static u8 cnf_vgen_entry_rest(CnfState *s, u32 id) {
  u64          mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32          side = FOL_NO_PARENT;
  FolInference rule = FOL_INF_FSD;
  FolClause   *d    = s->fsd ? cnf_fsd_find(s, s->clauses[id], s->cassume[id], &side) : NULL;
  if (d == NULL && s->flr && !g_cnf_late) {
    rule = FOL_INF_RESOLVE;
    d    = cnf_flr_rewrite(s, s->clauses[id], id, s->cassume[id], &side);
  }
  cnf_settle_vars(s, d);
  return cnf_vg_entry_put(s, id, d, rule, side, mark, gc_snap, kbo_snap);
}

// Vampire splits a clause as it leaves the unprocessed queue, simplified
// (SaturationAlgorithm.cpp:912-990): the inputs are stored whole until then.
static u8 cnf_split_waits(const CnfState *s) {
  return s->split_entry && s->vgen != NULL && !s->vgen->entered;
}

// An input waiting for its entry turn is in no demodulation index yet:
// a clause joins them when it is retained (addToPassive).
static u8 cnf_vgen_waiting(const CnfState *s, u32 id) {
  const CnfVgen *vg = s->vgen;
  return vg != NULL && id < vg->n_waiting && vg->waiting[id];
}

// A clause stored before the entry joins the indexes of the clauses that
// simplify, unless it waits for its entry turn (hid 2).
static void cnf_vg_simp_fill(CnfState *s, CnfVgen *vg, const u8 *hid) {
  if (!cnf_vg_simp_on(s)) {
    return;
  }
  if (s->discount) {
    for (u32 k = 0; k < s->n_active; k++) {
      u32 id = s->active[k];
      if (s->cpicked[id] && !s->cstale[id]) {
        cnf_vgen_simp_active(s, id, 1u);
      }
    }
    return;
  }
  for (u32 i = 0; i < s->n; i++) {
    if (s->clauses[i] != NULL && !vg->in_simp[i] && (hid == NULL || hid[i] != 2u)) {
      cnf_vg_simp(s, vg, i, 1u);
    }
  }
}

// Vampire's immediate simplification of an entering input by arithmetic
// (SaturationAlgorithm::doImmediateSimplification): the clause that takes
// its turn instead of i, or FOL_NO_PARENT when none does.
// A theory clause stays as it was added (InterpretedEvaluation::simplify).
static u32 cnf_vg_entry_evaluate(CnfState *s, u32 i) {
  while (s->status == ATP_RUNNING && !(s->cgoal[i] & CNF_THEORY_AXIOM)) {
    u8           taut = 0u;
    FolInference rule;
    FolClause   *d = cnf_arith_simp(s, s->clauses[i], 0u, &taut, &rule);
    if (d == NULL && !taut) {
      return i;
    }
    if (d != NULL) {
      cnf_settle_vars(s, d);
      fol_clause_dedup(d);
    }
    if (taut || cnf_tautology(s, d)) {
      fol_clause_free(d);
      cnf_retire(s, i);
      return FOL_NO_PARENT;
    }
    if (fol_clause_is_empty(d)) {
      cnf_empty_derived(s, d, rule, i, FOL_NO_PARENT);
      return FOL_NO_PARENT;
    }
    i32 id = cnf_add_aged(s, d, rule, i, FOL_NO_PARENT, i);
    if (id < 0) {
      fol_clause_free(d);
      return i;
    }
    cnf_retire(s, i);
    i = (u32)id;
  }
  return i;
}

// The inputs join the unprocessed queue, evaluated, before the first of them
// leaves it (SaturationAlgorithm::newClausesToUnprocessed).
static void cnf_vg_evaluate_inputs(CnfState *s) {
  u32  n = s->n, n_order = s->n_entry_order, m = 0u;
  u8  *seen  = (u8 *)calloc((size_t)n + 1u, 1u);
  u32 *order = (u32 *)malloc(((size_t)n + 1u) * sizeof *order);
  if (seen == NULL || order == NULL) {
    free(seen);
    free(order);
    return;
  }
  for (u32 k = 0u; k < n_order + n; k++) {
    u32 i = k < n_order ? s->entry_order[k] : n_order + n - 1u - k;
    if (i >= n || seen[i]) {
      continue;
    }
    seen[i] = 1u;
    if (s->clauses[i] != NULL && !s->cpicked[i] && !s->cstale[i] && s->cassume[i] == 0u) {
      i = cnf_vg_entry_evaluate(s, i);
    }
    if (i != FOL_NO_PARENT) {
      order[m++] = i;
    }
  }
  free(seen);
  free(s->entry_order);
  s->entry_order   = order;
  s->n_entry_order = m;
}

static void cnf_vg_entry_turn(CnfState *s, CnfVgen *vg, u32 i);

// An input that the clauses it meets on its entry turn simplify: 1 when it
// left, for good or to the queue behind the other inputs.
static u8 cnf_vg_entry_simplify(CnfState *s, u32 i, u8 demod) {
  return cnf_vgen_entry_fsr(s, i) || (demod && cnf_vgen_entry_rewrite(s, i)) ||
         cnf_vgen_entry_rest(s, i);
}

// Under Discount only active clauses simplify, so an input splits on its
// entry turn and meets no clause but the active axioms of a set of support.
static void cnf_vg_split_inputs(CnfState *s) {
  CnfVgen *vg = s->vgen;
  u32 n = s->n, n_order = s->n_entry_order;
  u8  sos = s->sos_on && s->n_active != 0u, split = !s->sac && s->avatar_on;
  u8 *seen = s->split_entry ? (u8 *)calloc((size_t)n + 1u, 1u) : NULL;
  if (seen == NULL) {
    return;
  }
  vg->flushing = 1u;
  for (u32 k = 0u; k < n_order + n && s->status == ATP_RUNNING; k++) {
    u32 i = k < n_order ? s->entry_order[k] : n_order + n - 1u - k;
    if (i >= n || seen[i]) {
      continue;
    }
    seen[i] = 1u;
    if (s->clauses[i] == NULL || s->cpicked[i] || s->cstale[i] || s->cassume[i] != 0u) {
      continue;
    }
    if (cnf_tautology(s, s->clauses[i]) ||
        (sos && cnf_is_subsumed_ex(s, s->clauses[i], 0u, 0u, NULL, NULL))) {
      cnf_retire(s, i);
      continue;
    }
    u32 n0 = vg->n_pend;
    if (sos && cnf_vg_entry_simplify(s, i, 1u)) {
      cnf_vg_queue(s, vg, n0);
    } else if (split) {
      (void)cnf_given_split(s, i);
    }
  }
  free(seen);
  cnf_vg_run(s, vg);
}

static void cnf_vgen_entry(CnfState *s) {
  CnfVgen *vg = s->vgen;
  vg->entered = 1u;
  for (u32 at = 1u; at <= s->n_parked && cnf_vgen_back_on(s); at++) {
    cnf_vg_hold(s, vg, at, s->cpark_by[s->parked[at - 1u]]);
  }
  // Vampire's generating inferences are its superposition calculus. Under
  // the engine's other calculi (no superposition, or no ordering) the
  // given clauses of a problem with equations generate as without VGEN:
  // Vampire's would skip every paramodulation, and a saturation would
  // claim a model of an unsatisfiable problem.
  // A lane that follows Vampire (vorder=2) or sets er keeps equality
  // resolution and factoring alone, as Vampire does under sup=off
  // (SaturationAlgorithm.cpp:1436-1451). Such a lane can only refute
  // (cnf_saturation_gap).
  vg->gen = ((s->sup_on || vg->er || s->ev_exact) && cnf_has_ordering(s)) || !cnf_vg_input_eq(s);
  if (s->ev_exact && fol_arith_on()) {
    cnf_vg_evaluate_inputs(s);
  }
  // Set-of-support axioms are active before the entry and stay live
  // through it (addInputSOSClause, SaturationAlgorithm.cpp:643-690); the
  // other inputs still take their turn.
  if (s->discount || (s->n_active != 0u && !s->sos_on) || s->n == 0u) {
    cnf_vg_split_inputs(s);
    cnf_vg_simp_fill(s, vg, NULL);
    if (s->fdi != NULL) {
      for (u32 i = 0; i < s->n; i++) {
        if (s->clauses[i] != NULL && !s->cpicked[i]) {
          cnf_fdi_passive(s, i);
        }
      }
    }
    return;
  }
  u32 n = s->n;
  u8 *hid = (u8 *)calloc(n, 1u);
  if (hid == NULL) {
    cnf_vg_simp_fill(s, vg, NULL);
    return;
  }
  for (u32 i = 0; i < n; i++) {
    if (s->sos_on && s->cpicked[i] && cnf_is_active(s, i)) {
      continue;
    }
    if (s->clauses[i] != NULL && !s->cstale[i] &&
        (s->cpicked[i] || (s->cassume[i] == 0u && (s->split_entry || s->ev_exact ||
                                                   s->trace[i].rule == FOL_INF_INPUT)))) {
      s->cstale[i] = 1u;
      hid[i] = s->cpicked[i] ? 1u : 2u;
    }
  }
  cnf_vg_simp_fill(s, vg, hid);
  vg->waiting = (u8 *)calloc(n, 1u);
  vg->n_waiting = (vg->waiting != NULL) ? n : 0u;
  for (u32 i = 0; i < vg->n_waiting; i++) {
    vg->waiting[i] = (hid[i] == 2u);
  }
  // The given order first, then what it leaves out, last stored first.
  // An input joins the backward demodulation index after its own
  // backward pass; the replacements that pass builds wait in the queue
  // behind the inputs, the last built first (doUnprocessedLoop,
  // SaturationAlgorithm.cpp:1186-1213).
  u32 n_order = s->n_entry_order;
  vg->flushing = 1u;
  for (u32 k = 0u; k < n_order + n && s->status == ATP_RUNNING; k++) {
    u32 i = k < n_order ? s->entry_order[k] : n_order + n - 1u - k;
    if (i >= n || hid[i] != 2u || s->clauses[i] == NULL) {
      continue;
    }
    hid[i] = 0u;
    u32 n0 = vg->n_pend;
    cnf_vg_entry_turn(s, vg, i);
    cnf_vg_queue(s, vg, n0);
  }
  for (u32 i = 0; i < n; i++) {
    if (hid[i]) {
      s->cstale[i] = 0u;
    }
  }
  free(hid);
  free(vg->waiting);
  vg->waiting = NULL;
  vg->n_waiting = 0u;
  cnf_vg_run(s, vg);
}

// One input clause's turn in the entry (cnf_vgen_entry).
static void cnf_vg_entry_turn(CnfState *s, CnfVgen *vg, u32 i) {
  if ((s->split_entry && cnf_tautology(s, s->clauses[i])) ||
      cnf_is_subsumed_ex(s, s->clauses[i], 0u, 0u, NULL, NULL)) {
    cnf_retire(s, i);
  }
  s->cstale[i] = 0u;
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
  }
  if (s->split_entry && s->status == ATP_RUNNING && s->clauses[i] != NULL &&
      (cnf_vg_entry_simplify(s, i, s->otter_fd == 2u) || (!s->sac && cnf_given_split(s, i)))) {
    if (i < vg->n_waiting) {
      vg->waiting[i] = 0u;
    }
    return;
  }
  if (s->status == ATP_RUNNING && s->clauses[i] != NULL) {
    cnf_backward_clauses(s, i, s->split_entry);
  }
  if (s->split_entry && s->status == ATP_RUNNING && s->clauses[i] != NULL) {
    cnf_backward_subdemod(s, i);
  }
  if (s->otter_fd == 2u && s->status == ATP_RUNNING && s->clauses[i] != NULL &&
      (s->split_entry || !cnf_vgen_entry_rewrite(s, i))) {
    cnf_backward_demod(s, i);
  }
  if (i < vg->n_waiting) {
    vg->waiting[i] = 0u;
  }
  if (s->clauses[i] == NULL) {
    return;
  }
  if (s->otter_fd == 2u) {
    cnf_otter_admit(s, i);
  }
  if (cnf_vg_simp_on(s) && !vg->in_simp[i]) {
    cnf_vg_simp(s, vg, i, 1u);
  }
  cnf_fdi_passive(s, i);
}

// Vampire's Discount selection (Saturation/Discount.cpp:41-50,
// SaturationAlgorithm.cpp:906-957): the selected clause meets forward
// subsumption and subsumption resolution, registered last and so run
// first (SaturationAlgorithm.cpp:1652-1654), then forward demodulation
// (1639), one rewrite. A replacement goes back to the unprocessed clauses
// (addNewClause, here cnf_consider) and so to passive, and nothing is
// activated. Returns 1 when the given is not activated.  Under Vampire's
// AVATAR a premise may hold assumptions the clause lacks: the clause
// then waits parked until they leave the model (Splitter::
// onClauseReduction, Saturation/Splitter.cpp:1314-1380).
static u8 cnf_vgen_select(CnfState *s, u32 id) {
  FolClause *c = s->clauses[id];
  u32 asum = s->cassume[id];
  u8 ns = (s->vav_on && s->n_guards > 0u) ? 1u : 0u;
  CnfClauseSig sig;
  cnf_stored_sig(s, id, &sig);
  u8 picked = s->cpicked[id];
  s->cpicked[id] = 0u;
  s->cstale[id] = 1u;
  u32 sub_by = FOL_NO_PARENT;
  u8 sub = cnf_is_subsumed_ex(s, c, asum, ns, &sub_by, &sig);
  s->cstale[id] = 0u;
  s->cpicked[id] = picked;
  if (g_cnf_late) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  if (sub && sub_by == FOL_NO_PARENT) {
    cnf_retire(s, id);
    return 1u;
  }
  if (sub && cnf_park_by(s, id, sub_by)) {
    return 1u;
  }
  FolClause *d = NULL;
  FolInference rule = FOL_INF_RESOLVE;
  u32 side = FOL_NO_PARENT;
  if (s->fsr) {
    d = cnf_fsr_shorten_ex(s, c, asum, &side, ns, &sig);
  }
  if (d == NULL && !g_cnf_late && s->n_ueq > 0u) {
    u32 best = ~0u;
    d = cnf_vstep_ex(s, c, asum, &best, ns);
    if (d != NULL) {
      rule = FOL_INF_DEMOD;
      side = s->ueq[best];
    }
  }
  if (g_cnf_late) {
    if (d != NULL) {
      fol_clause_free(d);
    }
    s->status = ATP_ABORTED;
    return 1u;
  }
  if (d == NULL) {
    return 0u;
  }
  if (side == FOL_NO_PARENT || cnf_aset_subset(s, s->cassume[side], asum)) {
    cnf_retire(s, id);
  } else if (!cnf_park_by(s, id, side)) {
    fol_clause_free(d);
    return 0u;
  }
  if (cnf_vgen_requeue(s, d, rule, side, id, s->clauses[id] == NULL)) {
    cnf_vg_flush(s, s->vgen);
    return 1u;
  }
  s->vgen->quiet = 1u;
  cnf_consider(s, d, rule, side, id);
  s->vgen->quiet = 0u;
  return 1u;
}

// --- a new model under Vampire's AVATAR ---------------------------------

static u8 cnf_vgen_back_on(const CnfState *s) {
  return s->vav_queue && s->avatar_on && s->vgen != NULL && s->vgen->entered;
}

// The next stored clause takes the number of clause id.
static void cnf_vgen_number_as(CnfState *s, u32 id) {
  if (cnf_vgen_back_on(s)) {
    s->vgen->cur     = s->vgen->num[id];
    s->vgen->snap_ok = 0u;
  }
}

// A clause that came back and is selected again generates again.
static u8 cnf_vgen_reactivate(CnfState *s, u32 id) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || !s->vav_queue || id >= vg->cap || vg->in[id]) {
    return 0u;
  }
  cnf_vgen_activate(s, id);
  return 1u;
}

static void cnf_vg_model_lost(CnfState *s) {
  fol_lost(FOL_LOST_ALLOC);
  s->status = ATP_ABORTED;
}

// Match the clauses stored since the last model with their numbers in the
// lists of their assumptions; a component starts the list of its own.  One
// that is not active, a component named since, waits until the model selects
// it.
static u8 cnf_vg_kids(CnfState *s, CnfVgen *vg) {
  if (!cnf_vg_kids_reserve(s, vg)) {
    return 0u;
  }
  for (; vg->kids_next < s->n; vg->kids_next++) {
    u32 id = vg->kids_next;
    if (s->clauses[id] == NULL || !s->cassume[id] || cnf_vav_record(s, id)) {
      continue;
    }
    if (vg->cap_born == 0u || cnf_vg_born_at(vg, vg->num[id])->num == 0u) {
      cnf_vg_bear(s, s->cassume[id], vg->num[id]);
      if (s->status != ATP_RUNNING) {
        return 0u;
      }
    }
    cnf_vg_born_at(vg, vg->num[id])->id = id;
    if (!cnf_is_active(s, id) && !cnf_park(s, id)) {
      cnf_vg_model_lost(s);
      return 0u;
    }
  }
  return 1u;
}

// Vampire's weight of clause id, which counts no literal for itself.
static u32 cnf_vg_weight(const CnfState *s, u32 id) {
  u16 lc = s->clitcnt[id];
  return s->cweight[id] - ((u32)(lc >> 8) + (u32)(lc & 0xffu));
}

// Does clause id leave for good with its assumption?  Under add=large one
// heavier than each component it depends on does (Splitter.cpp:1360-1376).
static u8 cnf_vg_unworthy(const CnfState *s, u32 id) {
  if (!s->vav_delete || s->cguard[id]) {
    return 0u;
  }
  u32 n, w = cnf_vg_weight(s, id);
  const u32 *g = cnf_aset_list(s, s->cassume[id], &n);
  for (u32 i = 0u; s->vav_delete == 2u && i < n; i++) {
    if (s->guard_comp[g[i]] < s->n && w <= cnf_vg_weight(s, s->guard_comp[g[i]])) {
      return 0u;
    }
  }
  return 1u;
}

// Splitter::removeComponents (Splitter.cpp:1653-1684) for assumption g: the
// last clause first, and the list's last one moves into the place of one
// that is gone.
static void cnf_vg_leave(CnfState *s, CnfVgen *vg, u32 g) {
  CnfVgKids *k = &vg->kids[g];
  for (u32 i = k->n; i-- > 0u;) {
    if (k->num[i] & CNF_VG_GONE) {
      continue;
    }
    u32 id = cnf_vg_born_at(vg, k->num[i])->id;
    u8  live = id != CNF_VG_NO_ID && s->clauses[id] != NULL && !cnf_vav_record(s, id);
    if (live && cnf_vg_unworthy(s, id)) {
      cnf_retire(s, id);
      s->vav_deleted++;
      live = 0u;
    }
    if (!live) {
      if (id == CNF_VG_NO_ID || s->cguard[id] != g + 1u) {
        k->num[i] = k->num[--k->n];
      }
      continue;
    }
    if (s->cstale[id]) {
      s->cpark_by[id] = ~0u;   // what simplified it no longer holds it back
    } else if (!cnf_park(s, id)) {
      cnf_vg_model_lost(s);
      return;
    }
  }
}

// The queued clause e of weight w is a tautology or empty.  No other clause
// made it redundant, so Vampire keeps it in the lists of its assumptions.
static void cnf_vg_gone(CnfState *s, CnfVgen *vg, const CnfVgNew *e, u32 w) {
  if (!cnf_vgen_back_on(s) || e->as == 0u || s->vav_delete == 1u) {
    return;
  }
  u32 n;
  const u32 *g = cnf_aset_list(s, e->as, &n);
  u8 worthy = s->vav_delete == 0u;
  for (u32 i = 0u; i < n && !worthy; i++) {
    worthy = s->guard_comp[g[i]] < s->n && w <= cnf_vg_weight(s, s->guard_comp[g[i]]);
  }
  for (u32 i = 0u; i < n && worthy; i++) {
    CnfVgKids *k = &vg->kids[g[i]];
    u32 j = k->n;
    while (j > 0u && k->num[j - 1u] != e->num) {
      j--;
    }
    if (j > 0u) {
      k->num[j - 1u] |= CNF_VG_GONE;
    }
  }
}

static void cnf_vgen_gone(CnfState *s, const FolClause *c) {
  if (s->vgen->turning) {
    cnf_vg_gone(s, s->vgen, &s->vgen->cur_e, cnf_clause_weight(c) - c->n_lits);
  }
}

// One simplification that Vampire makes as a clause enters its queue
// (doImmediateSimplification): NULL when none applies.  With `dup` a clause
// may still hold a literal twice.
static FolClause *cnf_early_simp(const CnfState *s, const FolClause *c, u8 dup, u8 *taut,
                                 FolInference *rule) {
  FolClause *d;
  *taut = 0u;
  if (dup && fol_clause_has_dup(c)) {
    *rule = FOL_INF_FACTOR;
    d = cnf_vav_copy(c);
    if (d != NULL) {
      fol_clause_dedup(d);
    }
    return d;
  }
  u32 ti = cnf_find_trivial_ineq(c);
  *rule = FOL_INF_REFLEX;
  if (ti != FOL_MAX_LITS) {
    return cnf_drop_lit_copy(s, c, ti);
  }
  if (!s->ev_exact || !fol_arith_on()) {
    return NULL;
  }
  d = cnf_arith_simp(s, c, 0u, taut, rule);
  if (d != NULL) {
    cnf_settle_vars(s, d);
    fol_clause_dedup(d);
  }
  return d;
}

static FolClause *cnf_vgen_early(const CnfState *s, const FolClause *c, u8 *taut,
                                 FolInference *rule) {
  if (c->n_lits == 1u && !s->vav_queue && !s->ev_exact) {
    *taut = 0u;
    return NULL;   // cnf_consider_ready refutes it without a stored step
  }
  return cnf_early_simp(s, c, s->vgen->cur_e.as != 0u, taut, rule);
}

typedef struct {
  u64 k1, k2;
  u32 no, id;
} CnfVgBack;

static int cnf_vg_back_cmp(const void *a, const void *b) {
  const CnfVgBack *x = (const CnfVgBack *)a, *y = (const CnfVgBack *)b;
  if (x->k1 != y->k1) {
    return (x->k1 > y->k1) ? 1 : -1;
  }
  if (x->k2 != y->k2) {
    return (x->k2 > y->k2) ? 1 : -1;
  }
  return (x->no > y->no) - (x->no < y->no);
}

// Stored clause id left the search without another clause making it
// redundant: it split, or (`early`) was simplified on its own as it entered
// the queue (Splitter::onClauseReduction returns at once without premises).
// Vampire keeps it among the clauses of its assumptions, so it comes back
// with them, to split or simplify anew.  0: it goes for good.
static u8 cnf_vgen_shelve(CnfState *s, u32 id, u8 early) {
  CnfVgen *vg = s->vgen;
  if (!cnf_vgen_back_on(s) || !s->cassume[id] || cnf_vg_unworthy(s, id) ||
      (early && !vg->early[id] && vg->cur_e.raw == 0u)) {
    return 0u;
  }
  if (early && !vg->early[id]) {
    vg->num[id]   = vg->cur_e.raw;
    vg->cur_e.raw = 0u;
  }
  vg->early[id]  = early;
  s->cpicked[id] = 1u;
  s->cstale[id]  = 0u;
  return cnf_park_by(s, id, id);
}

// It is replaced again on its way back into the queue.
static void cnf_vg_early_back(CnfState *s, CnfVgen *vg, u32 id) {
  FolInference rule;
  u8           taut;
  FolClause   *d = cnf_early_simp(s, s->clauses[id], 1u, &taut, &rule);
  if (d == NULL) {
    return;
  }
  u32 as  = s->cassume[id];
  u8  imm = cnf_vg_immediate(s, d, as);
  if (imm == CNF_VG_EVALUATE) {
    imm = cnf_vg_evaluate(s, d);
  }
  u32 at  = cnf_vg_pack_clause(vg, d);
  if (at == CNF_VG_UNPACKED || !cnf_vgen_shelve(s, id, 1u)) {
    fol_lost(FOL_LOST_ALLOC);
    fol_clause_free(d);
    return;
  }
  u64 num = cnf_vg_built(vg);
  vg->pend[vg->n_pend++] = (CnfVgNew){ .c = d, .rule = rule, .pa = id, .pb = FOL_NO_PARENT,
                                       .num = num, .at = at, .fd = CNF_VG_NO_FD, .simp = 1u, .as = as,
                                       .empty = imm == CNF_VG_NEW_EMPTY || fol_clause_is_empty(d) };
  cnf_vg_bear(s, as, num);
}

// Arithmetic leaves a theory axiom as it is, but not its split component, which
// Vampire no longer counts as one: a commutative law is gone under ev=1.
static u8 cnf_vg_axiom_part(const CnfState *s, u32 id) {
  const FolTrace *t = &s->trace[id];
  if (!s->ev_exact || !fol_arith_on() || t->rule != FOL_INF_SPLIT || t->parent_a == FOL_NO_PARENT ||
      !(s->cgoal[t->parent_a] & CNF_THEORY_AXIOM)) {
    return 0u;
  }
  FolInference rule;
  u8           taut;
  FolClause   *d = cnf_early_simp(s, s->clauses[id], 1u, &taut, &rule);
  taut |= d != NULL;
  fol_clause_free(d);
  return taut;
}

// Clause id waits in the queue, out of the search until its turn.
static void cnf_vgen_back(CnfState *s, u32 id) {
  CnfVgen *vg = s->vgen;
  if (!cnf_vgen_back_on(s)) {
    return;
  }
  if (!vt_grow((void **)&vg->pend, &vg->cap_pend, vg->n_pend + 1u, sizeof(CnfVgNew))) {
    cnf_vg_model_lost(s);
    return;
  }
  cnf_trace_back(s, id);
  vg->early[id] |= cnf_vg_axiom_part(s, id);
  if (vg->early[id] && s->status == ATP_RUNNING) {
    cnf_vg_early_back(s, vg, id);
    return;
  }
  s->cstale[id]   = 1u;
  s->cpark_by[id] = ~0u;
  vg->pend[vg->n_pend++] = (CnfVgNew){ .c = NULL, .pa = id, .pb = FOL_NO_PARENT, .num = vg->num[id],
                                       .at = CNF_VG_UNPACKED, .fd = CNF_VG_NO_FD };
}

// A clause that comes back takes a turn as a new one does: forward
// simplification, the split, backward simplification, then passive.
static void cnf_vg_back_turn(CnfState *s, CnfVgen *vg, u32 id) {
  if (s->clauses[id] == NULL) {
    return;
  }
  cnf_vg_remove(s, vg, id);
  s->cpicked[id]   = 0u;
  s->cstale[id]    = 0u;
  s->cindexed[id] &= (u8)~CNF_VAV_NONSPLIT;
  if (cnf_lrs_discard(s, id)) {
    return;
  }
  cnf_otter_sync(s);
  if (cnf_vgen_select(s, id) || s->status != ATP_RUNNING) {
    return;
  }
  if (!s->sac && cnf_given_split(s, id)) {
    return;
  }
  if (!s->discount) {
    // The clause retained before this one is in the index by now, and this
    // one joins it anew behind it.
    if (cnf_vg_simp_on(s)) {
      cnf_vg_simp_enter(s, vg);
      if (vg->in_simp[id]) {
        cnf_vg_simp(s, vg, id, 0u);
      }
      vg->simp_last = id;
    }
    if (!s->bs_off) {
      cnf_backward_subsume(s, id);
    }
    if (s->bsr && s->status == ATP_RUNNING) {
      cnf_backward_subresolve(s, id);
    }
    if (s->bsd && s->status == ATP_RUNNING) {
      cnf_backward_subdemod(s, id);
    }
    if (s->status == ATP_RUNNING) {
      cnf_backward_demod(s, id);
    }
  }
  cnf_pq_push(s, id);
  if (s->age_depth || s->s2a_coeff > 0u) {
    cnf_apq_push(s, id);
  }
  if (!vt_grow((void **)&s->passive, &s->cap_passive, s->n_passive + 1u, sizeof(u32))) {
    cnf_vg_model_lost(s);
    return;
  }
  s->passive[s->n_passive++] = id;
  if (s->sq != NULL && !cnf_sq_pend(s, id)) {
    cnf_sq_disable(s);
  }
  cnf_fdi_passive(s, id);
}

// Splitter::onAllProcessed (Splitter.cpp:725-762): the clauses under an
// assumption that left go out, active ones too.  Then clauses come back
// through the queue: first those of each new assumption, in the order they
// were built (a stack iterator starts at the top, and so does the queue's
// stack), a clause with several at the first of them; then those that a
// departed clause had simplified, the highest level first, a clause with
// several at the lowest, and the first one simplified first.
static void cnf_vgen_model(CnfState *s, const u32 *add, u32 nadd,
                           const u32 *rem, u32 nrem) {
  CnfVgen *vg = s->vgen;
  if ((nadd | nrem) == 0u || !cnf_vg_kids(s, vg)) {
    return;
  }
  // For each assumption 1 + its place in add, and 1 + its level if it left;
  // all zero between calls.
  u32 old = vg->cap_turned;
  if (!vt_grow((void **)&vg->turned, &vg->cap_turned, 2u * s->n_guards, sizeof(u32))) {
    cnf_vg_model_lost(s);
    return;
  }
  memset(vg->turned + old, 0, (size_t)(vg->cap_turned - old) * sizeof(u32));
  u32 *turned = vg->turned;
  for (u32 i = 0u; i < nrem && s->status == ATP_RUNNING; i++) {
    turned[2u * rem[i] + 1u] = s->vav_name[rem[i]] + 1u;
    cnf_vg_leave(s, vg, rem[i]);
  }
  // An assumption named since the last model may hold another value than the
  // selection without a change of the latter.
  u32  n_new = vg->synced ? vg->n_bound : s->n_guards, n_turn = 0u;
  u32 *turn  = (u32 *)malloc(((size_t)n_new + nadd + nrem + 1u) * sizeof(u32));
  for (u32 i = 0u; i < n_new && turn != NULL; i++) {
    u32 g = vg->synced ? vg->bound[i] : i, l = s->vav_name[g];
    if (l != ~0u && s->model[g] != s->vav_sel[l]) {
      s->model[g]    = s->vav_sel[l];
      turn[n_turn++] = g;
    }
  }
  vg->n_bound = 0u;
  vg->synced  = 1u;
  for (u32 i = 0u; i < nadd + nrem && turn != NULL; i++) {
    u32 g = i < nadd ? add[i] : rem[i - nadd];
    s->model[g]    = i < nadd;
    turn[n_turn++] = g;
  }
  s->model_epoch++;
  s->n_models++;
  for (u32 i = 0u; i < nadd && s->status == ATP_RUNNING; i++) {
    u32 g = add[i], comp = s->guard_comp[g];
    turned[2u * g] = i + 1u;
    if (comp < s->n && s->clauses[comp] == NULL) {
      cnf_vav_readd(s, g);
    }
  }
  // The components stored again are the first clauses of their assumptions.
  u32        n_back = vg->n_pend;
  size_t     room   = (size_t)n_back + 1u;
  CnfVgBack *back   = NULL;
  if (turn != NULL && s->status == ATP_RUNNING && cnf_vg_kids(s, vg)) {
    for (u32 i = 0u; i < n_turn; i++) {
      room += turn[i] < vg->cap_park ? vg->park[turn[i]].n : 0u;
    }
    back = (CnfVgBack *)malloc(room * sizeof(CnfVgBack));
  }
  if (back == NULL) {
    cnf_vg_model_lost(s);
    free(turn);
    return;
  }
  for (u32 i = nadd; i-- > 0u;) {
    const CnfVgKids *k = &vg->kids[add[i]];
    for (u32 j = 0u; j < k->n; j++) {
      u32 id = cnf_vg_born_at(vg, k->num[j] & ~CNF_VG_GONE)->id;
      if (id != CNF_VG_NO_ID) {
        vg->held[id].rank = j;
      }
    }
  }
  for (u32 i = 0u; i < n_back; i++) {
    u32 id = vg->pend[i].pa;
    back[i] = (CnfVgBack){ turned[2u * (s->cguard[id] - 1u)], vg->held[id].rank, i, id };
  }
  vg->n_pend = 0u;
  u32 first_no = n_back;
  for (u32 t = 0u; t < n_turn; t++) {
    CnfVgPark *p = turn[t] < vg->cap_park ? &vg->park[turn[t]] : NULL;
    u32        keep = 0u;
    for (u32 i = 0u; p != NULL && i < p->n; i++) {
      u32 id = p->id_no[2u * i], no = p->id_no[2u * i + 1u], by = s->cpark_by[id], n;
      if (!cnf_vg_holds(vg, id, no)) {
        continue;
      }
      if (!cnf_is_active(s, id) || (by != ~0u && cnf_aset_active(s, s->cassume[by]))) {
        p->id_no[2u * keep]      = id;
        p->id_no[2u * keep++ + 1u] = no;
        continue;
      }
      const u32 *g = cnf_aset_list(s, s->cassume[by != ~0u ? by : id], &n);
      u32 first = ~0u;
      for (u32 k = 0u; k < n; k++) {
        u32 at = turned[2u * g[k] + (by != ~0u)];
        first = (at != 0u && at < first) ? at : first;
      }
      back[n_back++] = (by != ~0u) ? (CnfVgBack){ (1ull << 32) + ~first, no, 0u, id }
                                   : (CnfVgBack){ first, first != ~0u ? vg->held[id].rank : vg->num[id],
                                                  first_no + no, id };
      cnf_vgen_unhold(s, id);
    }
    if (p != NULL) {
      p->n = keep;
    }
  }
  free(turn);
  for (u32 i = 0u; i < nadd; i++) {
    const CnfVgKids *k = &vg->kids[add[i]];
    turned[2u * add[i]] = 0u;
    for (u32 j = 0u; j < k->n; j++) {
      u32 id = cnf_vg_born_at(vg, k->num[j] & ~CNF_VG_GONE)->id;
      if (id != CNF_VG_NO_ID) {
        vg->held[id].rank = 0u;
      }
    }
  }
  for (u32 i = 0u; i < nrem; i++) {
    turned[2u * rem[i] + 1u] = 0u;
  }
  qsort(back, n_back, sizeof(CnfVgBack), cnf_vg_back_cmp);
  for (u32 i = 0u; i < n_back; i++) {
    cnf_vgen_back(s, back[i].id);
  }
  free(back);
  cnf_vg_run(s, vg);
}

// A branch change during generation can keep a fresh unit from ever
// reaching selection. Follow only the original batch, after releasing
// the generating indices. Resolution preserves the unit's assumptions
// even if another inference has already moved the SAT model.
static void cnf_vg_follow_units(CnfState *s, u32 first) {
  if (!s->avatar_on || s->vav_on || !s->discount || s->no_br || !s->idx_on ||
      !s->idx_res_valid || s->status != ATP_RUNNING) {
    return;
  }
  u32 end = s->n, visits = 1024u, emits = 8u;
  for (u32 id = first; id < end && visits && emits; id++) {
    visits--;
    const FolClause *u = s->clauses[id];
    if (!u || u->n_lits != 1u || !s->cassume[id] || s->cpicked[id] || s->cstale[id] ||
        s->trace[id].rule != FOL_INF_RESOLVE || s->cnvars[id] > FOL_RENAME_OFFSET ||
        term_tag(u->lits[0].atom) != TAG_CTR || fol_atom_is_eq(u->lits[0].atom)) {
      continue;
    }
    FolLit lit = u->lits[0];
    u64 key = cnf_idx_key(lit.atom, (u8)(1u - lit.sign));
    const FolIdxBucket *b = cnf_idx_bucket(&s->idx_res, key, 0u);
    u32 count = b ? b->n : 0u;
    for (u32 k = 0u; k < count && visits && emits; k++) {
      visits--;
      if (cnf_late_tick()) {
        s->status = ATP_ABORTED;
        return;
      }
      b = cnf_idx_bucket(&s->idx_res, key, 0u);
      if (!b || k >= b->n || !s->clauses[id] || s->cstale[id]) {
        break;
      }
      u32 p = (u32)(b->ents[k] >> 8), li = (u32)b->ents[k] & 255u;
      const FolClause *a = s->clauses[p];
      if (!a || p >= first || !(s->cindexed[p] & 2u) || s->cstale[p] || s->cassume[p] ||
          li >= a->n_lits || a->n_lits > 2u || s->cnvars[p] > FOL_RENAME_OFFSET ||
          (s->sos_on == 1u && !cnf_goal(s, id) && !cnf_goal(s, p)) ||
          cnf_urr_arg0_clash(lit.atom, a->lits[li].atom)) {
        continue;
      }
      if (a->n_lits == 2u && (lit.sign || s->cnvars[id] || a->lits[1u - li].sign ||
                             !fol_atom_is_eq(a->lits[1u - li].atom))) {
        continue;
      }
      CnfVgMark mark = cnf_vg_mark(s);
      FolClause *r = fol_resolve(u, 0u, a, li);
      if (r && (!r->n_lits || cnf_term_is_ground(r->lits[0].atom, 0u))) {
        emits--;
        if (cnf_vav_tracing()) {
          fprintf(stderr, "[TG] guarded-unit: id:%u side:%u lits:%u step:%u\n",
                  id, p, r->n_lits, s->step);
        }
        cnf_consider(s, r, FOL_INF_RESOLVE, id, p);
      } else if (r) {
        fol_clause_free(r);
      }
      cnf_reclaim_consider(s, mark.n0, mark.mark, mark.gc, mark.kbo);
      if (s->status != ATP_RUNNING || !s->idx_on || !s->idx_res_valid) {
        return;
      }
    }
  }
}

// The given's conclusions, in Vampire's rule order.
static void cnf_vgen_generate(CnfState *s, u32 g) {
  CnfVgen *vg = s->vgen;
  if (vg == NULL || g >= vg->cap || !vg->in[g]) {
    return;
  }
  const FolClause *gc = vg->cl[g];
  u32 first = s->n;
  // This queue drains within cnf_step, before any collection. Each
  // inference and each simplification only reclaims its own suffix.
  vg->keep_below = HEAP_NEXT;
  vg->generating = 1u;
  vg->n_post = 0u;
  vg->cur = 0u;
  vg->act++;
  vg->cidx = 0u;
  if (vg->er && !s->proxy_only) {
    fol_extensionality(s, g);
  }
  if (s->status == ATP_RUNNING && cnf_vg_urr(s)) {
    fol_urr(s, g, gc);
  }
  if (s->status == ATP_RUNNING) {
    cnf_vg_resolution(s, vg, g, gc);
  }
  if (s->status == ATP_RUNNING) {
    cnf_vg_factoring(s, vg, g, gc);
  }
  if (!s->proxy_only) {
    if (s->status == ATP_RUNNING && s->sup_on) {
      cnf_vg_superposition(s, vg, g, gc);
    }
    if (s->status == ATP_RUNNING) {
      cnf_vg_eq_resolution(s, vg, g, gc);
    }
    if (s->status == ATP_RUNNING) {
      cnf_vg_eq_factoring(s, vg, g, gc);
    }
  }
  if (s->status == ATP_RUNNING && s->fdi != NULL) {
    cnf_fdi_generate(s);
  }
  vg->generating = 0u;
  if (vg->lost) {
    fol_lost((FolLostWhy)(vg->lost - 1u));
    vg->lost = 0u;
  }
  for (u32 i = 0; i < vg->n_post; i++) {
    cnf_vg_remove(s, vg, vg->post[i]);
  }
  vg->n_post = 0u;
  vg->cur = 0u;
  cnf_vg_flush(s, vg);
  vg->cur = 0u;
  if (vg->follow_units) {
    cnf_vg_follow_units(s, first);
  }
}
