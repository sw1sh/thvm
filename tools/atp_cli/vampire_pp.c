// vampire_pp.c -- Vampire 5.0.1's preprocessing of a clause set, for the
// given-clause trace parity of docs/ATP/vampire_trace.md.
//
// The steps run in the order of Shell/Preprocess.cpp:73-460 on a
// clausified problem: SInE selection, unused predicate definition removal
// (pure predicates), function definition elimination, inequality
// splitting, equality resolution with deletion, general splitting, the Twee goal
// transformation and blocked clause elimination.  Each is a port of the Vampire file named at its
// function and keeps Vampire's unit list order and clause numbers: a
// clause the step creates takes the next number, as Clause::fromStack
// does, so the engine can take the clauses in Vampire's number order.
//
// Vampire orders the two sides of an equality by its term sharing
// (Kernel/Term.cpp:1534-1575, Indexing/TermSharing.cpp:316-332): a
// non-variable side first, two variables by number, two terms by the
// order the parser built them.  Inequality splitting and definition
// discovery read that order, so vpp_build numbers the terms and symbols
// of the input in the parser's order (Parse/TPTP.cpp, endTerm, adds a
// symbol when its term ends, after its arguments).

// thvm's ccnj values, and an axiom of the problem file itself where the lane
// tells it from an included one (Vampire's GoalAffinity)
enum { VPP_AXIOM = 0u, VPP_GOAL = 1u, VPP_ASSUMPTION = 2u, VPP_MAIN_AXIOM = 4u };

typedef struct {
  u8    ss;     // sine_selection: 0 off, 1 axioms, 2 included
  u32   sd;     // sine_depth, 0 unlimited
  float st;     // sine_tolerance: 1 strict, -1 unlimited
  u32   sgt;    // sine_generality_threshold
  u8    updr;   // unused_predicate_definition_removal
  u8    fde;    // function_definition_elimination: 0 none, 1 all, 2 unused
  u32   ins;    // inequality_splitting weight threshold, 0 off
  u8    erd;    // equality_resolution_with_deletion
  u8    gsp;    // general_splitting
  u8    tgt;    // twee_goal_transformation: 0 off, 1 ground, 2 full
  u8    bce;    // blocked_clause_elimination, set from the lane's own option
} VppCfg;

typedef struct {
  u32  (*fresh)(void *ctx, const char *name, u32 arity, u8 pred);   // a new symbol's label, 0 if the name is taken
  u8   (*protect)(void *ctx, u32 lab);   // interpreted or built-in: never removed or defined away
  u32  (*eq_lab)(void *ctx, u32 fun);    // the equality between terms headed by fun, ~0u unknown
  void  *ctx;
} VppHooks;

// A unit's derivation, for the proof: the input clause it descends from
// (src), the other premises the steps used (refs into Vpp.ref: an input
// clause >= 0, introduced definition k as -1 - k) and the last step's rule.
enum {
  VPP_RULE_NONE, VPP_RULE_FDE, VPP_RULE_INS, VPP_RULE_INS_NAME, VPP_RULE_ERD, VPP_RULE_TGT,
  VPP_RULE_TGT_DEF, VPP_RULE_DLR, VPP_RULE_TIR, VPP_RULE_GSP, VPP_RULE_GSP_COMPONENT
};
static const char *const VPP_RULE_NAME[] = {
  "", "function_definition_unfolding", "inequality_splitting",
  "inequality_splitting_name_introduction", "equality_resolution_with_deletion",
  "definition_folding", "function_definition", "duplicate_literal_removal",
  "trivial_inequality_removal", "general_splitting", "general_splitting_component"
};

typedef struct {
  FolClause *c;
  u32        num;       // Vampire's clause number: inputs by position, then creation order
  i32        src;       // the input clause it descends from, -1 if introduced
  u8         role;      // VPP_AXIOM, VPP_MAIN_AXIOM, VPP_ASSUMPTION or VPP_GOAL
  u8         cand;      // a SInE candidate (Shell/SineUtils.cpp:392-393)
  u8         changed;   // not the input clause as read
  u8         rule;      // VPP_RULE_* of the last step that changed it
  u32        ref_off, ref_n;
  u32        ent;       // its place in the order of entry into saturation
  u8         theory;    // a theory clause the reader added
} VppUnit;

// A symbol a step introduces, with its definition: inequality splitting's
// sP(X) <=> X != t, the Twee transformation's t = sF(X..), or a general
// splitting definition stored as the whole formula in t.
enum { VPP_INTRO_TGT, VPP_INTRO_INS, VPP_INTRO_GSP };
typedef struct {
  u32  sym;
  Term t;      // the split-out side, or the defined term
  Term def;    // tgt: sF(X..) over the variables of t
  u8   kind;
} VppIntro;

typedef struct {
  VppUnit  *u;
  u32       n, cap;
  u32       num_next;
  u8        seated;     // every equation stands in Vampire's side order
  u8        affinity;   // the units tell the axioms of the problem file from the included ones
  u32      *vnum;       // label -> Vampire symbol number + 1 (0 unnumbered)
  u8       *vpred;      // label -> 1 if numbered as a predicate
  i32      *tgt_intro;  // label -> TGT definition index + 1 (0 absent)
  u32       nlab;
  u32       npred, nfun;
  CnfTermIds ids;       // every term, as Vampire's sharing numbers them
  CnfTermIds lits;      // and every literal
  u32       fresh_next; // Signature::_nextFreshSymbolNumber
  VppHooks  hooks;
  u32       n_ins, n_erd, n_fde, n_pure, n_tgt, n_sine_out, n_entry, n_gsp, n_bce;
  VppIntro *intro;
  u32       nintro, intro_cap;
  i32      *ref;        // the units' premise lists, appended to
  u32       nref, ref_cap;
  u8        ref_lost;   // a premise list ran out of memory: no proof
} Vpp;

// --- terms -----------------------------------------------------------------

static u8 vpp_is_var(Term t) {
  return term_tag(t) == TAG_FVR;
}

static u32 vpp_mix(u32 h, u32 x) {
  h ^= x + 0x9e3779b9u + (h << 6) + (h >> 2);
  return h;
}

static u32 vpp_hash(Term t) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      return vpp_mix(0x51u, term_ext(t));
    }
    case TAG_CTR: {
      u32 h = vpp_mix(0xc7u, term_ext(t));
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++) {
        h = vpp_mix(h, vpp_hash(term_ctr_at(t, i)));
      }
      return h;
    }
    default: {
      return 0u;
    }
  }
}

static u8 vpp_eq(Term a, Term b) {
  if (a == b) {
    return 1u;
  }
  if (term_tag(a) != term_tag(b) || term_ext(a) != term_ext(b)) {
    return 0u;
  }
  if (term_tag(a) != TAG_CTR) {
    return term_tag(a) == TAG_FVR;
  }
  u32 n = term_ctr_n(a);
  if (n != term_ctr_n(b)) {
    return 0u;
  }
  for (u32 i = 0; i < n; i++) {
    if (!vpp_eq(term_ctr_at(a, i), term_ctr_at(b, i))) {
      return 0u;
    }
  }
  return 1u;
}

static u8 vpp_ground(Term t) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      return 0u;
    }
    case TAG_CTR: {
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++) {
        if (!vpp_ground(term_ctr_at(t, i))) {
          return 0u;
        }
      }
      return 1u;
    }
    default: {
      return 1u;
    }
  }
}

// Term::weight: one per symbol and variable occurrence.
static u32 vpp_weight(Term t) {
  if (term_tag(t) != TAG_CTR) {
    return 1u;
  }
  u32 w = 1u, n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    w += vpp_weight(term_ctr_at(t, i));
  }
  return w;
}

static u8 vpp_has_label(Term t, u32 lab) {
  if (term_tag(t) != TAG_CTR) {
    return 0u;
  }
  if (term_ext(t) == lab) {
    return 1u;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    if (vpp_has_label(term_ctr_at(t, i), lab)) {
      return 1u;
    }
  }
  return 0u;
}

static u8 vpp_has_var(Term t, u32 var) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      return term_ext(t) == var;
    }
    case TAG_CTR: {
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++) {
        if (vpp_has_var(term_ctr_at(t, i), var)) {
          return 1u;
        }
      }
      return 0u;
    }
    default: {
      return 0u;
    }
  }
}

// Simultaneous substitution. A zero result means no substitution was
// available, so the caller must keep or discard the entire candidate.
static Term vpp_subst(Term t, const u32 *vars, const Term *vals, u32 nv) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      for (u32 i = 0; i < nv; i++) {
        if (vars[i] == term_ext(t)) {
          return vals[i];
        }
      }
      return t;
    }
    case TAG_CTR: {
      u32 n = term_ctr_n(t);
      if (n == 0u) {
        return t;
      }
      Term  stack_kids[16];
      Term *kids = n <= 16u ? stack_kids : (Term *)malloc(sizeof(Term) * n);
      if (kids == NULL) {
        return 0;
      }
      u8 changed = 0u;
      for (u32 i = 0; i < n; i++) {
        Term a = term_ctr_at(t, i);
        kids[i] = vpp_subst(a, vars, vals, nv);
        if (kids[i] == 0) {
          if (kids != stack_kids) {
            free(kids);
          }
          return 0;
        }
        changed |= (u8)(kids[i] != a);
      }
      Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
      if (kids != stack_kids) {
        free(kids);
      }
      return r;
    }
    default: {
      return t;
    }
  }
}

// The distinct variables of t in left-to-right order (VariableIterator).
static void vpp_vars(Term t, u32 *vars, u32 *nv, u32 cap) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      for (u32 i = 0; i < *nv; i++) {
        if (vars[i] == term_ext(t)) {
          return;
        }
      }
      if (*nv < cap) {
        vars[(*nv)++] = term_ext(t);
      }
      return;
    }
    case TAG_CTR: {
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++) {
        vpp_vars(term_ctr_at(t, i), vars, nv, cap);
      }
      return;
    }
    default: {
      return;
    }
  }
}

static FolClause *vpp_clause_copy(const FolClause *c) {
  FolClause *d = fol_clause_new(c->n_lits);
  if (d == NULL) {
    return NULL;
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    d->lits[i] = c->lits[i];
  }
  return d;
}

// --- Vampire's numbering of symbols and terms ------------------------------

static u8 vpp_grow_labels(Vpp *v, u32 lab) {
  if (lab < v->nlab) {
    return 1u;
  }
  u32 ncap = v->nlab ? v->nlab : 1024u;
  while (ncap <= lab) {
    ncap *= 2u;
  }
  u32 *nn = (u32 *)realloc(v->vnum, sizeof(u32) * ncap);
  if (nn == NULL) {
    return 0u;
  }
  v->vnum = nn;
  u8 *np = (u8 *)realloc(v->vpred, ncap);
  if (np == NULL) {
    return 0u;
  }
  v->vpred = np;
  if (v->tgt_intro != NULL) {
    i32 *ni = (i32 *)realloc(v->tgt_intro, sizeof(i32) * ncap);
    if (ni == NULL) {
      return 0u;
    }
    v->tgt_intro = ni;
    memset(ni + v->nlab, 0, sizeof(i32) * (ncap - v->nlab));
  }
  memset(v->vnum + v->nlab, 0, sizeof(u32) * (ncap - v->nlab));
  memset(v->vpred + v->nlab, 0, ncap - v->nlab);
  v->nlab = ncap;
  return 1u;
}

// Signature::addPredicate / addFunction: the next number of the kind.
// Equality is predicate 0 (Kernel/Signature.cpp).
static void vpp_number_symbol(Vpp *v, u32 lab, u8 pred) {
  if (!vpp_grow_labels(v, lab) || v->vnum[lab] != 0u) {
    return;
  }
  if (pred && fol_label_is_eq(lab)) {
    v->vnum[lab] = 1u;
  } else {
    v->vnum[lab] = 1u + (pred ? v->npred++ : v->nfun++);
  }
  v->vpred[lab] = pred;
}

// The symbols a typed problem declares, 2 * label + 1 for a predicate, as
// the last load met them.  Vampire numbers them at their declarations.
static u32 *g_vpp_declared = NULL;
static u32  g_vpp_ndeclared = 0u, g_vpp_declared_cap = 0u;

static void vpp_declare(u32 lab, u8 pred) {
  if (g_vpp_ndeclared == g_vpp_declared_cap) {
    u32  cap = g_vpp_declared_cap != 0u ? 2u * g_vpp_declared_cap : 64u;
    u32 *p = (u32 *)realloc(g_vpp_declared, sizeof(u32) * cap);
    if (p == NULL) {
      return;
    }
    g_vpp_declared = p;
    g_vpp_declared_cap = cap;
  }
  g_vpp_declared[g_vpp_ndeclared++] = 2u * lab + (pred ? 1u : 0u);
}

// The numbers a problem starts from: equality, then what it declares.
static void vpp_number_start(Vpp *v) {
  v->npred = 1u;
  for (u32 i = 0u; i < g_vpp_ndeclared; i++) {
    vpp_number_symbol(v, g_vpp_declared[i] / 2u, g_vpp_declared[i] & 1u);
  }
}

static void vpp_number_function(void *v, u32 lab) {
  vpp_number_symbol((Vpp *)v, lab, 0u);
}

// The number of the term t under the values var of its variables, given now
// to every part of it that has none.
static u32 vpp_tid_under(Vpp *v, Term t, const CnfTermVal *var, u32 n_var) {
  CnfTermWalk w = {var, n_var, vpp_number_function, v};
  u64 h1, h2;
  return cnf_term_see(&v->ids, &w, t, &h1, &h2, 0u);
}

static u32 vpp_tid(Vpp *v, Term t) {
  return vpp_tid_under(v, t, NULL, 0u);
}

static void vpp_number_atom(Vpp *v, Term a) {
  if (term_tag(a) != TAG_CTR) {
    return;
  }
  u32 n = term_ctr_n(a);
  for (u32 j = 0; j < n; j++) {
    vpp_tid(v, term_ctr_at(a, j));
  }
  vpp_number_symbol(v, term_ext(a), 1u);
}

static void vpp_number_literal(Vpp *v, Term a, u8 sign, const CnfTermVal *var, u32 n_var) {
  CnfTermWalk w = {var, n_var, vpp_number_function, v};
  u64 h1, h2;
  if (term_tag(a) == TAG_CTR) {
    cnf_lit_see(&v->ids, &v->lits, &w, a, sign, &h1, &h2);
  }
}

// An atom as it is read: ~p is made of p, but a != b at once.
static void vpp_read_literal(Vpp *v, Term a, u8 sign) {
  vpp_number_atom(v, a);
  if (sign && !fol_atom_is_eq(a)) {
    vpp_number_literal(v, a, 0u, NULL, 0u);
  }
  vpp_number_literal(v, a, sign, NULL, 0u);
}

static void vpp_number_clause(Vpp *v, const FolClause *c) {
  for (u32 i = 0; i < c->n_lits; i++) {
    vpp_read_literal(v, c->lits[i].atom, c->lits[i].sign);
  }
}

// The two sides of an equality in Vampire's argument order.
static void vpp_eq_sides(Vpp *v, Term atom, Term *a0, Term *a1) {
  Term x = term_ctr_at(atom, 0), y = term_ctr_at(atom, 1);
  u8   swap;
  if (vpp_is_var(x) != vpp_is_var(y)) {
    swap = vpp_is_var(x);
  } else if (vpp_is_var(x)) {
    swap = term_ext(x) > term_ext(y);
  } else {
    swap = vpp_tid(v, x) > vpp_tid(v, y);
  }
  *a0 = swap ? y : x;
  *a1 = swap ? x : y;
}

static void vpp_seat_clause(Vpp *v, FolClause *c) {
  for (u32 j = 0u; j < c->n_lits; j++) {
    Term at = c->lits[j].atom, side[2];
    if (!fol_atom_is_eq(at)) {
      continue;
    }
    vpp_eq_sides(v, at, &side[0], &side[1]);
    if (side[0] != term_ctr_at(at, 0u)) {
      c->lits[j].atom = term_new_ctr(term_ext(at), side, 2u);
    }
  }
}

// Clause c, which a step has just built by substitution: Vampire builds the
// left side of an equation first, so it has to stand there (vpp_seat_sides).
static void vpp_number_built(Vpp *v, FolClause *c) {
  if (!v->seated) {
    return;
  }
  for (u32 j = 0u; j < c->n_lits; j++) {
    vpp_number_atom(v, c->lits[j].atom);
    vpp_number_literal(v, c->lits[j].atom, c->lits[j].sign, NULL, 0u);
  }
  vpp_seat_clause(v, c);
}

// --- the unit list ---------------------------------------------------------

static u8 vpp_reserve(Vpp *v, u32 n) {
  if (n <= v->cap) {
    return 1u;
  }
  u32 ncap = v->cap ? v->cap : 256u;
  while (ncap < n) {
    ncap *= 2u;
  }
  VppUnit *nu = (VppUnit *)realloc(v->u, sizeof(VppUnit) * ncap);
  if (nu == NULL) {
    return 0u;
  }
  v->u = nu;
  v->cap = ncap;
  return 1u;
}

static inline u8 vpp_role_axiom(u8 role) {
  return role == VPP_AXIOM || role == VPP_MAIN_AXIOM;
}

static inline u8 vpp_role_level(u8 role) {
  return role == VPP_GOAL ? 3u : role == VPP_ASSUMPTION ? 2u : role == VPP_MAIN_AXIOM ? 1u : 0u;
}

// The goal affinity of an inference: the greatest of its premises'
// (Kernel/Inference.cpp, childAffinity).
static u8 vpp_role_max(u8 a, u8 b) {
  return vpp_role_level(a) >= vpp_role_level(b) ? a : b;
}

// Unit u's premises with refs[0..n) added, as a new range at the end of
// the pool.
static void vpp_unit_refs(Vpp *v, VppUnit *u, const i32 *refs, u32 n) {
  u32 need = v->nref + u->ref_n + n;
  if (need > v->ref_cap) {
    u32 ncap = v->ref_cap ? v->ref_cap : 256u;
    while (ncap < need) {
      ncap *= 2u;
    }
    i32 *nr = (i32 *)realloc(v->ref, sizeof(i32) * ncap);
    if (nr == NULL) {
      v->ref_lost = 1u;
      return;
    }
    v->ref = nr;
    v->ref_cap = ncap;
  }
  u32 off = v->nref, k = 0u;
  for (u32 i = 0; i < u->ref_n; i++) {
    v->ref[off + k++] = v->ref[u->ref_off + i];
  }
  for (u32 i = 0; i < n; i++) {
    u8 seen = 0u;
    for (u32 j = 0; j < k && !seen; j++) {
      seen = v->ref[off + j] == refs[i];
    }
    if (!seen) {
      v->ref[off + k++] = refs[i];
    }
  }
  v->nref = off + k;
  u->ref_off = off;
  u->ref_n = k;
}

// A unit for clause c, derived from unit `from` (or introduced, from = ~0)
// by rule.
static VppUnit vpp_unit_new(Vpp *v, FolClause *c, u32 from, u8 role, u8 rule) {
  VppUnit u = { c, v->num_next++, -1, role, 0u, 1u, rule, 0u, 0u };
  if (from != ~0u) {
    u.src = v->u[from].src;
    u.cand = v->u[from].cand;
    u.ref_off = v->u[from].ref_off;
    u.ref_n = v->u[from].ref_n;
  }
  return u;
}

// A new introduced symbol's definition; its index, or -1.
static i32 vpp_intro_new(Vpp *v, u32 sym, Term t, Term def, u8 kind) {
  if (v->nintro == v->intro_cap) {
    u32       ncap = v->intro_cap ? v->intro_cap * 2u : 16u;
    VppIntro *ni = (VppIntro *)realloc(v->intro, sizeof(VppIntro) * ncap);
    if (ni == NULL) {
      return -1;
    }
    v->intro = ni;
    v->intro_cap = ncap;
  }
  if (kind == VPP_INTRO_TGT) {
    if (!vpp_grow_labels(v, sym)) {
      return -1;
    }
    if (v->tgt_intro == NULL) {
      v->tgt_intro = (i32 *)calloc(v->nlab, sizeof(i32));
      if (v->tgt_intro == NULL) {
        return -1;
      }
    }
    v->tgt_intro[sym] = (i32)v->nintro + 1;
  }
  v->intro[v->nintro] = (VppIntro){ sym, t, def, kind };
  return (i32)v->nintro++;
}

static u32 vpp_fresh(Vpp *v, const char *prefix, u32 arity, u8 pred) {
  for (u32 tries = 0; tries < 1000000u; tries++) {
    char name[48];
    snprintf(name, sizeof name, "%s%u", prefix, v->fresh_next++);
    u32 lab = v->hooks.fresh(v->hooks.ctx, name, arity, pred);
    if (lab == ~0u) {
      return 0u;
    }
    if (lab != 0u) {
      vpp_number_symbol(v, lab, pred);
      return lab;
    }
  }
  return 0u;
}

static u8 vpp_protected(const Vpp *v, u32 lab) {
  return fol_label_is_eq(lab) || (v->hooks.protect != NULL && v->hooks.protect(v->hooks.ctx, lab));
}

// --- SInE (Shell/SineUtils.cpp:290-501) -----------------------------------

typedef struct {
  u32 *ids;
  u32  n;
} VppSyms;

static int vpp_u32_cmp(const void *a, const void *b) {
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  return x < y ? -1 : x > y;
}

static void vpp_sym_add(Vpp *v, u32 lab, u8 pred, u32 *buf, u32 *n, u32 cap) {
  vpp_number_symbol(v, lab, pred);
  u32 id = lab < v->nlab && v->vnum[lab] != 0u ? (v->vnum[lab] - 1u) * 3u + (pred ? 0u : 1u) : ~0u;
  for (u32 i = 0; i < *n; i++) {
    if (buf[i] == id) {
      return;
    }
  }
  if (*n < cap) {
    buf[(*n)++] = id;
  }
}

static void vpp_term_syms(Vpp *v, Term t, u32 *buf, u32 *n, u32 cap) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  vpp_sym_add(v, term_ext(t), 0u, buf, n, cap);
  u32 k = term_ctr_n(t);
  for (u32 i = 0; i < k; i++) {
    vpp_term_syms(v, term_ctr_at(t, i), buf, n, cap);
  }
}

// SineSymbolExtractor::extractSymIds: each symbol once, sorted by id
// (predicate number * 3, function number * 3 + 1).
static VppSyms vpp_unit_syms(Vpp *v, const FolClause *c) {
  u32 cap = 8u;
  for (u32 i = 0; i < c->n_lits; i++) {
    cap += vpp_weight(c->lits[i].atom);
  }
  u32 *buf = (u32 *)malloc(sizeof(u32) * cap);
  u32  n = 0u;
  if (buf == NULL) {
    return (VppSyms){ NULL, 0u };
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    Term a = c->lits[i].atom;
    if (term_tag(a) != TAG_CTR) {
      continue;
    }
    vpp_sym_add(v, term_ext(a), 1u, buf, &n, cap);
    u32 k = term_ctr_n(a);
    for (u32 j = 0; j < k; j++) {
      vpp_term_syms(v, term_ctr_at(a, j), buf, &n, cap);
    }
  }
  qsort(buf, n, sizeof(u32), vpp_u32_cmp);
  return (VppSyms){ buf, n };
}

// Shell/SineUtils.cpp:290-501. Keep the incidence lists independent of
// the tolerance, depth, generality threshold and choice of seed units.
typedef struct {
  VppSyms *syms;
  u32     *offset, *units, *least;
  u32      n, bound;
} VppSineIndex;

static void vpp_sine_release(VppSineIndex *x) {
  for (u32 i = 0u; i < x->n; i++) {
    free(x->syms[i].ids);
  }
  free(x->syms);
  free(x->offset);
  free(x->units);
  free(x->least);
  *x = (VppSineIndex){0};
}

fn u32 vpp_sine_gen(const VppSineIndex *x, u32 sym) {
  return x->offset[sym + 1u] - x->offset[sym];
}

static u8 vpp_sine_index(VppSineIndex *x, Vpp *v, FolClause **cls, u32 n) {
  x->syms = (VppSyms *)calloc(n ? n : 1u, sizeof(VppSyms));
  if (x->syms == NULL) {
    return 0u;
  }
  x->n = n;
  x->bound = 1u;
  u32 total = 0u;
  for (u32 i = 0u; i < n; i++) {
    VppSyms *s = &x->syms[i];
    *s = vpp_unit_syms(v, cls != NULL ? cls[i] : v->u[i].c);
    if (s->ids == NULL || total > UINT32_MAX - s->n) {
      return 0u;
    }
    total += s->n;
    if (s->n != 0u) {
      u32 last = s->ids[s->n - 1u];
      if (last == UINT32_MAX) {
        return 0u;
      }
      if (last >= x->bound) {
        x->bound = last + 1u;
      }
    }
  }
  x->offset = (u32 *)calloc((size_t)x->bound + 1u, sizeof(u32));
  x->units = (u32 *)malloc(sizeof(u32) * (total ? total : 1u));
  x->least = (u32 *)malloc(sizeof(u32) * (n ? n : 1u));
  if (x->offset == NULL || x->units == NULL || x->least == NULL) {
    return 0u;
  }
  for (u32 i = 0u; i < n; i++) {
    const VppSyms *s = &x->syms[i];
    for (u32 k = 0u; k < s->n; k++) {
      x->offset[s->ids[k]]++;
    }
  }
  for (u32 j = 1u; j <= x->bound; j++) {
    x->offset[j] += x->offset[j - 1u];
  }
  // Fill backwards so the most recent unit comes first in each list.
  for (u32 i = 0u; i < n; i++) {
    const VppSyms *s = &x->syms[i];
    for (u32 k = 0u; k < s->n; k++) {
      x->units[--x->offset[s->ids[k]]] = i;
    }
  }
  for (u32 i = 0u; i < n; i++) {
    const VppSyms *s = &x->syms[i];
    u32 least = UINT32_MAX;
    for (u32 k = 0u; k < s->n; k++) {
      u32 g = vpp_sine_gen(x, s->ids[k]);
      if (g < least) {
        least = g;
      }
    }
    x->least[i] = least;
  }
  return 1u;
}

fn u8 vpp_sine_trigger(const VppCfg *cfg, u32 gen, u32 least) {
  if (gen <= cfg->sgt || cfg->st == -1.0f) {
    return 1u;
  }
  if (cfg->st == 0.0f || cfg->st == 1.0f) {
    return gen == least;
  }
  return (float)gen <= (float)least * cfg->st;
}

// The selection order is also the breadth-first queue. Check a symbol's
// D-relation only when a selected unit first reaches it.
static int vpp_sine_select(const VppSineIndex *x, const VppUnit *input, const u8 *cand,
                           const VppCfg *cfg, u32 *order, u8 *sel) {
  u8 *seen = (u8 *)calloc(x->bound, 1u);
  if (seen == NULL) {
    return -1;
  }
  u32 no = 0u;
  for (u32 i = 0u; i < x->n; i++) {
    if (!(cand != NULL ? cand[i] : input[i].cand)) {
      sel[i] = 1u;
      order[no++] = i;
    }
  }
  u32 head = 0u;
  for (u32 depth = 0u; head < no && (!cfg->sd || depth < cfg->sd); depth++) {
    u32 end = no;
    while (head < end) {
      const VppSyms *s = &x->syms[order[head++]];
      for (u32 k = 0u; k < s->n; k++) {
        u32 sym = s->ids[k];
        if (seen[sym]) {
          continue;
        }
        seen[sym] = 1u;
        u32 gen = vpp_sine_gen(x, sym);
        for (u32 j = x->offset[sym]; j < x->offset[sym + 1u]; j++) {
          u32 du = x->units[j];
          if (!sel[du] && vpp_sine_trigger(cfg, gen, x->least[du])) {
            sel[du] = 1u;
            order[no++] = du;
          }
        }
      }
    }
  }
  free(seen);
  for (u32 i = 0u; i < x->n; i++) {
    if (!sel[i] && x->syms[i].n == 0u) {
      sel[i] = 1u;
      order[no++] = i;
    }
  }
  return (int)no;
}

static u8 vpp_sine(Vpp *v, const VppCfg *cfg) {
  VppSineIndex x = {0};
  u8 ok = vpp_sine_index(&x, v, NULL, v->n);
  u8 *sel = (u8 *)calloc(v->n ? v->n : 1u, 1u);
  u32 *order = (u32 *)malloc(sizeof(u32) * (v->n + 1u));
  int no = ok && sel != NULL && order != NULL
             ? vpp_sine_select(&x, v->u, NULL, cfg, order, sel) : -1;
  vpp_sine_release(&x);
  VppUnit *nu = no >= 0 ? (VppUnit *)malloc(sizeof(VppUnit) * (v->cap ? v->cap : 1u)) : NULL;
  if (nu != NULL) {
    for (int k = 0; k < no; k++) {
      nu[k] = v->u[order[k]];
    }
    for (u32 i = 0u; i < v->n; i++) {
      if (!sel[i]) {
        fol_clause_free(v->u[i].c);
      }
    }
    free(v->u);
    v->u = nu;
    v->n_sine_out = v->n - (u32)no;
    v->n = (u32)no;
  }
  free(sel);
  free(order);
  return nu != NULL;
}

// The largest label in t, counting its symbol occurrences into *nodes.
static u32 vpp_sine_max_label(Term t, u32 m, u32 *nodes) {
  if (term_tag(t) != TAG_CTR) {
    return m;
  }
  u32 lab = term_ext(t);
  if (lab > m) {
    m = lab;
  }
  (*nodes)++;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    m = vpp_sine_max_label(term_ctr_at(t, i), m, nodes);
  }
  return m;
}

// The clause's symbols as SineSymbolExtractor ids (label * 2 + 1 for a
// predicate, label * 2 for a function; every equality is predicate 0, as
// in vpp_unit_syms), each once (stamp marks the ones seen for this clause).
static void vpp_sine_unit_syms(Term t, u8 pred, u32 *out, u32 *n, u32 *stamp, u32 mark) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  u32 lab = term_ext(t);
  u32 id  = (pred && fol_label_is_eq(lab) ? FOL_LAB_EQ : lab) * 2u + pred;
  if (stamp[id] != mark) {
    stamp[id] = mark;
    out[(*n)++] = id;
  }
  u32 k = term_ctr_n(t);
  for (u32 i = 0; i < k; i++) {
    vpp_sine_unit_syms(term_ctr_at(t, i), 0u, out, n, stamp, mark);
  }
}

// Vampire's sine_to_age levels: Shell/Preprocess.cpp runs SineSelector
// with justForSineLevels under s2a (tolerance s2at, generality threshold
// s2agt, no depth limit; Shell/SineUtils.cpp updateDefRelation and
// perform).  A clause that is not an axiom is level 0, an axiom the
// D-relation reaches in round k is level k, an unreached one keeps 255
// (Inference's uint8 default).  SaturationAlgorithm::addInputClause makes
// the level the clause's age.  Clauses keep leaves out (SInE dropped
// them) take no part.  A malloc'd per-clause array, NULL on OOM.
static u8 *vpp_sine_levels(FolClause **cls, const u8 *role, const u8 *keep, int ncl,
                           float tol, u32 sgt) {
  u32 maxlab = 0u, nocc = 0u;
  for (int c = 0; c < ncl; c++) {
    for (u32 i = 0; i < cls[c]->n_lits; i++) {
      maxlab = vpp_sine_max_label(cls[c]->lits[i].atom, maxlab, &nocc);
    }
  }
  u32  nid   = 2u * maxlab + 2u;
  u8  *lvl   = (u8 *)malloc((size_t)ncl + 1u);
  u32 *off   = (u32 *)malloc(sizeof(u32) * ((size_t)ncl + 1u));
  u32 *syms  = (u32 *)malloc(sizeof(u32) * ((size_t)nocc + 1u));
  u32 *stamp = (u32 *)calloc(nid, sizeof(u32));
  u32 *gen   = (u32 *)calloc(nid, sizeof(u32));
  u32 *doff  = (u32 *)calloc((size_t)nid + 1u, sizeof(u32));
  u32 *dunit = (u32 *)malloc(sizeof(u32) * ((size_t)nocc + 1u));
  u32 *queue = (u32 *)malloc(sizeof(u32) * ((size_t)ncl + 1u));
  u8  *used  = (u8 *)calloc(nid, 1u);
  u8  *trig  = (u8 *)malloc((size_t)nocc + 1u);
  if (lvl == NULL || off == NULL || syms == NULL || stamp == NULL || gen == NULL ||
      doff == NULL || dunit == NULL || queue == NULL || used == NULL || trig == NULL) {
    free(off); free(syms); free(stamp); free(gen); free(doff); free(dunit);
    free(queue); free(used); free(trig); free(lvl);
    return NULL;
  }
  u32 n = 0u;
  for (int c = 0; c < ncl; c++) {
    off[c] = n;
    for (u32 i = 0; i < cls[c]->n_lits && (keep == NULL || keep[c]); i++) {
      vpp_sine_unit_syms(cls[c]->lits[i].atom, 1u, syms, &n, stamp, (u32)c + 1u);
    }
    for (u32 k = off[c]; k < n; k++) {
      gen[syms[k]]++;
    }
  }
  off[ncl] = n;
  // updateDefRelation: an axiom is triggered by its least general symbols
  // (and, under a tolerance, every symbol up to that generality times it)
  // and always by the symbols at or under the generality threshold.
  u8 strict = tol == 1.0f || tol == 0.0f;
  for (int c = 0; c < ncl; c++) {
    u32 lv = ~0u;
    for (u32 k = off[c]; k < off[c + 1]; k++) {
      trig[k] = gen[syms[k]] <= sgt;
      if (gen[syms[k]] < lv) {
        lv = gen[syms[k]];
      }
    }
    u32 limit = strict ? lv : tol < 0.0f ? ~0u : (u32)(int)((float)lv * tol);
    for (u32 k = off[c]; k < off[c + 1]; k++) {
      u32 g = gen[syms[k]];
      if (!vpp_role_axiom(role[c])) {
        trig[k] = 0u;
      } else if (g > sgt && (strict ? g == lv : g <= limit)) {
        trig[k] = 1u;
      }
      doff[syms[k] + 1u] += trig[k];
    }
  }
  for (u32 i = 0; i < nid; i++) {
    doff[i + 1u] += doff[i];
  }
  memset(stamp, 0, sizeof(u32) * nid);
  for (int c = 0; c < ncl; c++) {
    for (u32 k = off[c]; k < off[c + 1]; k++) {
      if (trig[k]) {
        dunit[doff[syms[k]] + stamp[syms[k]]++] = (u32)c;
      }
    }
  }
  // perform: breadth first from the non-axioms over the D-relation; a
  // symbol's defining axioms are taken once.
  u32 qh = 0u, qt = 0u;
  for (int c = 0; c < ncl; c++) {
    u8 seed = !vpp_role_axiom(role[c]) && (keep == NULL || keep[c]);
    lvl[c] = seed ? 0u : 255u;
    if (seed) {
      queue[qt++] = (u32)c;
    }
  }
  while (qh < qt) {
    u32 c = queue[qh++];
    u8  next = lvl[c] < 254u ? (u8)(lvl[c] + 1u) : 254u;
    for (u32 k = off[c]; k < off[c + 1]; k++) {
      u32 sym = syms[k];
      if (used[sym]) {
        continue;
      }
      used[sym] = 1u;
      for (u32 j = doff[sym]; j < doff[sym + 1u]; j++) {
        u32 d = dunit[j];
        if (lvl[d] == 255u && vpp_role_axiom(role[d])) {
          lvl[d] = next;
          queue[qt++] = d;
        }
      }
    }
  }
  free(off); free(syms); free(stamp); free(gen); free(doff); free(dunit);
  free(queue); free(used); free(trig);
  return lvl;
}

// --- unused predicate definition removal (Shell/PredicateDefinition.cpp:336-358)
//
// On a clause set the step removes pure predicates: a predicate that
// occurs with one polarity only takes every clause it occurs in with it,
// until none is left (collectReplacements, replacePurePred).  The result
// does not depend on the removal order.

static u8 vpp_updr(Vpp *v) {
  u32  nl = v->nlab;
  u32 *pocc = (u32 *)calloc(nl ? nl : 1u, sizeof(u32));
  u32 *nocc = (u32 *)calloc(nl ? nl : 1u, sizeof(u32));
  u8  *dead = (u8 *)calloc(v->n ? v->n : 1u, 1u);
  u8  *pure = (u8 *)calloc(nl ? nl : 1u, 1u);
  if (pocc == NULL || nocc == NULL || dead == NULL || pure == NULL) {
    free(pocc);
    free(nocc);
    free(dead);
    free(pure);
    return 0u;
  }
  for (u32 i = 0; i < v->n; i++) {
    const FolClause *c = v->u[i].c;
    for (u32 j = 0; j < c->n_lits; j++) {
      Term a = c->lits[j].atom;
      u32  lab = term_tag(a) == TAG_CTR ? term_ext(a) : 0u;
      if (lab < nl) {
        (c->lits[j].sign ? nocc : pocc)[lab]++;
      }
    }
  }
  u8 grew = 1u;
  while (grew) {
    grew = 0u;
    for (u32 lab = 0; lab < nl; lab++) {
      if (!pure[lab] && ((pocc[lab] == 0u) != (nocc[lab] == 0u)) && !vpp_protected(v, lab)) {
        pure[lab] = 1u;
        grew = 1u;
      }
    }
    for (u32 i = 0; grew && i < v->n; i++) {
      if (dead[i]) {
        continue;
      }
      const FolClause *c = v->u[i].c;
      u8               hit = 0u;
      for (u32 j = 0; j < c->n_lits && !hit; j++) {
        Term a = c->lits[j].atom;
        hit = term_tag(a) == TAG_CTR && term_ext(a) < nl && pure[term_ext(a)];
      }
      if (!hit) {
        continue;
      }
      dead[i] = 1u;
      for (u32 j = 0; j < c->n_lits; j++) {
        Term a = c->lits[j].atom;
        u32  lab = term_tag(a) == TAG_CTR ? term_ext(a) : 0u;
        if (lab < nl) {
          (c->lits[j].sign ? nocc : pocc)[lab]--;
        }
      }
    }
  }
  u32 k = 0u;
  for (u32 i = 0; i < v->n; i++) {
    if (dead[i]) {
      fol_clause_free(v->u[i].c);
      v->n_pure++;
    } else {
      v->u[k++] = v->u[i];
    }
  }
  v->n = k;
  free(pocc);
  free(nocc);
  free(dead);
  free(pure);
  return 1u;
}

// --- function definition elimination (Shell/FunctionDefinition.cpp) -------

enum { VPP_DEF_UNTOUCHED, VPP_DEF_SAFE, VPP_DEF_LOOP, VPP_DEF_BLOCKED, VPP_DEF_UNFOLDED, VPP_DEF_REMOVED };

typedef struct {
  u32  fun;
  Term lhs, rhs;
  u8   mark;
  u8  *arg_occurs;   // per lhs argument: occurs in the unfolded rhs
  VppUnit unit;      // the definition clause
} VppDef;

// FunctionDefinition::defines (lines 821-905), first-order.
static u8 vpp_defines(Vpp *v, Term lhs, Term rhs) {
  if (vpp_is_var(lhs) || vpp_is_var(rhs) || term_tag(lhs) != TAG_CTR) {
    return 0u;
  }
  u32 f = term_ext(lhs);
  if (vpp_protected(v, f) || vpp_has_label(rhs, f)) {
    return 0u;
  }
  u32 n = term_ctr_n(lhs);
  if (n > 64u) {
    return 0u;  // vpp_unfold must map every argument of the definition
  }
  if (n == 0u) {
    return term_ctr_n(rhs) == 0u;
  }
  for (u32 i = 0; i < n; i++) {
    Term a = term_ctr_at(lhs, i);
    if (!vpp_is_var(a)) {
      return 0u;
    }
    for (u32 j = 0; j < i; j++) {
      if (term_ext(term_ctr_at(lhs, j)) == term_ext(a)) {
        return 0u;
      }
    }
  }
  u32 rv[256], nrv = 0u;
  vpp_vars(rhs, rv, &nrv, 256u);
  for (u32 k = 0; k < nrv; k++) {
    u8 found = 0u;
    for (u32 i = 0; i < n && !found; i++) {
      found = term_ext(term_ctr_at(lhs, i)) == rv[k];
    }
    if (!found) {
      return 0u;
    }
  }
  return 1u;
}

// FunctionDefinition::isFunctionDefinition (lines 761-804).
static u8 vpp_is_def(Vpp *v, const FolClause *c, Term *lhs, Term *rhs) {
  if (c->n_lits != 1u || c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom)) {
    return 0u;
  }
  Term a0, a1;
  vpp_eq_sides(v, c->lits[0].atom, &a0, &a1);
  if (vpp_is_var(a0) || vpp_is_var(a1)) {
    return 0u;
  }
  if (vpp_defines(v, a0, a1)) {
    *lhs = a0;
    *rhs = a1;
    return 1u;
  }
  if (vpp_defines(v, a1, a0)) {
    *lhs = a1;
    *rhs = a0;
    return 1u;
  }
  return 0u;
}

typedef struct {
  VppDef **by_fun;   // label -> definition
  u32      nl;
  Vpp     *v;
  i32     *used;     // the premises of the unfoldings since the last reset
  u32      nused, used_cap;
  u8       failed;   // definitions already removed, so abandon this pass
} VppDefs;

// The definition clause of def and its own premises join d's used list.
static void vpp_defs_use(VppDefs *d, const VppDef *def) {
  u32 need = d->nused + def->unit.ref_n + 1u;
  if (need > d->used_cap) {
    u32  ncap = d->used_cap ? d->used_cap : 16u;
    while (ncap < need) {
      ncap *= 2u;
    }
    i32 *nu = (i32 *)realloc(d->used, sizeof(i32) * ncap);
    if (nu == NULL) {
      d->v->ref_lost = 1u;
      return;
    }
    d->used = nu;
    d->used_cap = ncap;
  }
  if (def->unit.src >= 0) {
    d->used[d->nused++] = def->unit.src;
  }
  for (u32 i = 0; i < def->unit.ref_n; i++) {
    d->used[d->nused++] = d->v->ref[def->unit.ref_off + i];
  }
}

static VppDef *vpp_def_of(const VppDefs *d, Term t) {
  if (term_tag(t) != TAG_CTR || term_ext(t) >= d->nl) {
    return NULL;
  }
  VppDef *def = d->by_fun[term_ext(t)];
  return def != NULL && term_ctr_n(def->lhs) == term_ctr_n(t) ? def : NULL;
}

// The unfolded term: a defined symbol's occurrence becomes its right-hand
// side over the unfolded arguments (FunctionDefinition::applyDefinitions,
// lines 534-721; the right-hand sides are unfolded already).
static Term vpp_unfold(VppDefs *d, Term t, u8 *changed, u8 *role) {
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  VppDef *def = vpp_def_of(d, t);
  if (def != NULL && def->mark != VPP_DEF_BLOCKED) {
    u32  n = term_ctr_n(t);
    u32  vars[64];
    Term vals[64];
    u32  nv = 0u;
    for (u32 i = 0; i < n; i++) {
      if (def->arg_occurs == NULL || def->arg_occurs[i]) {
        vars[nv] = term_ext(term_ctr_at(def->lhs, i));
        vals[nv++] = vpp_unfold(d, term_ctr_at(t, i), changed, role);
      }
    }
    *changed = 1u;
    *role = vpp_role_max(*role, def->unit.role);
    vpp_defs_use(d, def);
    Term r = vpp_subst(def->rhs, vars, vals, nv);
    if (r == 0) {
      d->failed = 1u;
      return t;
    }
    return r;
  }
  u32 n = term_ctr_n(t);
  if (n == 0u) {
    return t;
  }
  Term  stack_kids[16];
  Term *kids = n <= 16u ? stack_kids : (Term *)malloc(sizeof(Term) * n);
  if (kids == NULL) {
    d->failed = 1u;
    return t;
  }
  u8 any = 0u;
  for (u32 i = 0; i < n; i++) {
    Term a = term_ctr_at(t, i);
    kids[i] = vpp_unfold(d, a, changed, role);
    any |= (u8)(kids[i] != a);
  }
  Term r = any ? term_new_ctr(term_ext(t), kids, n) : t;
  if (kids != stack_kids) {
    free(kids);
  }
  return r;
}

static FolClause *vpp_unfold_clause(VppDefs *d, const FolClause *c, u8 *role) {
  u8         changed = 0u;
  FolClause *r = vpp_clause_copy(c);
  if (r == NULL) {
    d->failed = 1u;
    return NULL;
  }
  for (u32 i = 0; i < r->n_lits; i++) {
    Term a = r->lits[i].atom;
    if (term_tag(a) != TAG_CTR || term_ctr_n(a) == 0u) {
      continue;
    }
    u32   n = term_ctr_n(a);
    Term  stack_kids[16];
    Term *kids = n <= 16u ? stack_kids : (Term *)malloc(sizeof(Term) * n);
    if (kids == NULL) {
      d->failed = 1u;
      break;
    }
    u8 any = 0u;
    for (u32 j = 0; j < n; j++) {
      Term x = term_ctr_at(a, j);
      kids[j] = vpp_unfold(d, x, &changed, role);
      any |= (u8)(kids[j] != x);
    }
    if (any) {
      r->lits[i].atom = term_new_ctr(term_ext(a), kids, n);
    }
    if (kids != stack_kids) {
      free(kids);
    }
  }
  if (d->failed || !changed) {
    fol_clause_free(r);
    return NULL;
  }
  return r;
}

// FunctionDefinition::assignArgOccursData (lines 461-526): which lhs
// arguments occur in the rhs once the safe definitions in it unfold.
static void vpp_arg_occurs_walk(const VppDefs *d, VppDef *upd, Term t) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      u32 n = term_ctr_n(upd->lhs);
      for (u32 i = 0; i < n; i++) {
        if (term_ext(term_ctr_at(upd->lhs, i)) == term_ext(t)) {
          upd->arg_occurs[i] = 1u;
        }
      }
      return;
    }
    case TAG_CTR: {
      VppDef *def = vpp_def_of(d, t);
      if (def != NULL && def->mark == VPP_DEF_BLOCKED) {
        def = NULL;
      }
      u32 n = term_ctr_n(t);
      for (u32 i = 0; i < n; i++) {
        if (def == NULL || def->arg_occurs == NULL || def->arg_occurs[i]) {
          vpp_arg_occurs_walk(d, upd, term_ctr_at(t, i));
        }
      }
      return;
    }
    default: {
      return;
    }
  }
}

static void vpp_arg_occurs(const VppDefs *d, VppDef *upd) {
  u32 n = term_ctr_n(upd->lhs);
  if (n == 0u) {
    return;
  }
  upd->arg_occurs = (u8 *)calloc(n, 1u);
  if (upd->arg_occurs != NULL) {
    vpp_arg_occurs_walk(d, upd, upd->rhs);
  }
}

// FunctionDefinition::checkDefinitions (lines 363-454): a depth-first
// walk from a definition through the right-hand sides it uses.  A
// definition whose walk returns to itself is blocked (kept as a clause);
// the others become safe, each after the definitions its rhs uses.
typedef struct {
  Term     term;   // the current-level term, 0 for none
  u32      next;   // its next argument to visit
  VppDef  *checking;
  VppDef  *argdef;
} VppDefFrame;

static void vpp_check_defs(VppDefs *d, VppDef *def0, VppDef ***safe, u32 *nsafe,
                           VppDef ***blocked, u32 *nblocked) {
  VppDefFrame *st = NULL;
  u32          sn = 0u, scap = 0u;
  Term         t = def0->lhs;
  u8           t_empty = 0u;
  for (;;) {
    if (t_empty) {
      VppDefFrame f = st[--sn];
      if (f.checking != NULL && f.checking->mark == VPP_DEF_LOOP) {
        vpp_arg_occurs(d, f.checking);
        (*safe)[(*nsafe)++] = f.checking;
        f.checking->mark = VPP_DEF_SAFE;
      }
    } else if (term_tag(t) == TAG_CTR) {
      Term    trm = t;
      VppDef *checked = NULL;
      for (;;) {
        VppDef *dd = vpp_def_of(d, trm);
        if (dd != NULL && dd->mark == VPP_DEF_BLOCKED) {
          dd = NULL;
        }
        if (term_ctr_n(trm) > 0u || checked != NULL) {
          if (sn == scap) {
            scap = scap ? scap * 2u : 16u;
            VppDefFrame *ns = (VppDefFrame *)realloc(st, sizeof(VppDefFrame) * scap);
            if (ns == NULL) {
              d->failed = 1u;
              free(st);
              return;
            }
            st = ns;
          }
          st[sn++] = (VppDefFrame){ trm, 0u, checked, dd };
        }
        if (dd == NULL) {
          break;
        }
        if (dd->mark == VPP_DEF_UNTOUCHED) {
          dd->mark = VPP_DEF_LOOP;
          trm = dd->rhs;
          checked = dd;
          continue;
        }
        if (dd->mark == VPP_DEF_LOOP) {
          VppDef *back;
          do {
            back = st[--sn].checking;
          } while (back == NULL);
          back->mark = VPP_DEF_BLOCKED;
          if (sn > 0u) {
            st[sn - 1u].argdef = NULL;
          }
          (*blocked)[(*nblocked)++] = back;
        }
        break;
      }
    }
    // The next argument: the cursor on top of the stack advances, skipping
    // the arguments a safe definition drops.
    if (sn == 0u) {
      break;
    }
    VppDefFrame *f = &st[sn - 1u];
    u32          n = term_ctr_n(f->term);
    if (f->argdef != NULL && f->argdef->arg_occurs != NULL) {
      while (f->next < n && !f->argdef->arg_occurs[f->next]) {
        f->next++;
      }
    }
    if (f->next < n) {
      t = term_ctr_at(f->term, f->next++);
      t_empty = 0u;
    } else {
      t_empty = 1u;
    }
  }
  free(st);
}

static void vpp_defs_free(VppDefs *d, VppDef **all, u32 nall) {
  for (u32 i = 0; i < nall; i++) {
    free(all[i]->arg_occurs);
    free(all[i]);
  }
  free(d->by_fun);
  free(d->used);
}

// Collect the definitions in list order, one per symbol, out of the list.
static u32 vpp_collect_defs(Vpp *v, VppDefs *d, VppDef **all) {
  u32 nall = 0u, k = 0u;
  for (u32 i = 0; i < v->n; i++) {
    Term lhs, rhs;
    if (vpp_is_def(v, v->u[i].c, &lhs, &rhs) && term_ext(lhs) < d->nl &&
        d->by_fun[term_ext(lhs)] == NULL) {
      VppDef *def = (VppDef *)calloc(1u, sizeof(VppDef));
      if (def != NULL) {
        *def = (VppDef){ term_ext(lhs), lhs, rhs, VPP_DEF_UNTOUCHED, NULL, v->u[i] };
        d->by_fun[def->fun] = def;
        all[nall++] = def;
        continue;
      }
    }
    v->u[k++] = v->u[i];
  }
  v->n = k;
  return nall;
}

// FunctionDefinition::removeAllDefinitions (lines 242-361).
static u8 vpp_fde_all_record(Vpp *v, u8 (*record)(void *, u32, const VppDef *), void *ctx) {
  VppDefs  d = { (VppDef **)calloc(v->nlab ? v->nlab : 1u, sizeof(VppDef *)), v->nlab, v,
                 NULL, 0u, 0u, 0u };
  VppDef **all = (VppDef **)malloc(sizeof(VppDef *) * (v->n + 1u));
  VppDef **safe = (VppDef **)malloc(sizeof(VppDef *) * (v->n + 1u));
  VppDef **blocked = (VppDef **)malloc(sizeof(VppDef *) * (v->n + 1u));
  if (d.by_fun == NULL || all == NULL || safe == NULL || blocked == NULL) {
    free(d.by_fun);
    free(all);
    free(safe);
    free(blocked);
    return 0u;
  }
  u32 nall = vpp_collect_defs(v, &d, all);
  u32 nsafe = 0u, nblocked = 0u;
  // Vampire walks its DHMap of definitions; the symbol order stands in.
  for (u32 lab = 0; lab < d.nl && nall > 0u && !d.failed; lab++) {
    VppDef *def = d.by_fun[lab];
    if (def != NULL && def->mark == VPP_DEF_UNTOUCHED) {
      vpp_check_defs(&d, def, &safe, &nsafe, &blocked, &nblocked);
    }
  }
  // Blocked definitions go back to the front of the list.
  u32 nb = 0u;
  for (u32 i = 0; i < nblocked; i++) {
    nb += blocked[i]->mark == VPP_DEF_BLOCKED;
  }
  if (nb > 0u && vpp_reserve(v, v->n + nb)) {
    memmove(v->u + nb, v->u, sizeof(VppUnit) * v->n);
    for (u32 i = 0, k = 0u; i < nblocked; i++) {
      VppDef *def = blocked[i];
      if (def->mark != VPP_DEF_BLOCKED) {
        continue;
      }
      v->u[k++] = def->unit;
      def->unit.c = NULL;
      d.by_fun[def->fun] = NULL;
    }
    v->n += nb;
  }
  for (u32 i = 0; i < nsafe && !d.failed; i++) {
    VppDef *def = safe[i];
    def->mark = VPP_DEF_BLOCKED;
    u8   changed = 0u;
    u8   role = def->unit.role;
    d.nused = 0u;
    Term rhs = vpp_unfold(&d, def->rhs, &changed, &role);
    if (d.failed) {
      break;
    }
    if (changed) {
      def->rhs = rhs;
      if (v->seated) {
        vpp_tid(v, rhs);
      }
      v->num_next++;
      vpp_unit_refs(v, &def->unit, d.used, d.nused);
    }
    def->unit.role = role;
    def->mark = VPP_DEF_UNFOLDED;
    if (record != NULL && !record(ctx, i, def)) {
      d.failed = 1u;
      break;
    }
    v->n_fde++;
  }
  for (u32 i = 0; i < v->n && !d.failed; i++) {
    u8         role = v->u[i].role;
    d.nused = 0u;
    FolClause *r = vpp_unfold_clause(&d, v->u[i].c, &role);
    if (r != NULL) {
      fol_clause_free(v->u[i].c);
      vpp_number_built(v, r);
      v->u[i] = vpp_unit_new(v, r, i, role, VPP_RULE_FDE);
      vpp_unit_refs(v, &v->u[i], d.used, d.nused);
    }
  }
  for (u32 i = 0; i < nall; i++) {
    fol_clause_free(all[i]->unit.c);
  }
  vpp_defs_free(&d, all, nall);
  free(all);
  free(safe);
  free(blocked);
  return !d.failed;
}

static u8 vpp_fde_all(Vpp *v) {
  return vpp_fde_all_record(v, NULL, NULL);
}

static void vpp_count_funs(Term t, u32 *occ, u32 nl, int add) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  if (term_ext(t) < nl) {
    occ[term_ext(t)] = (u32)((int)occ[term_ext(t)] + add);
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    vpp_count_funs(term_ctr_at(t, i), occ, nl, add);
  }
}

// FunctionDefinition::removeUnusedDefinitions (lines 139-218): a
// definition of a symbol used nowhere else goes, transitively; the
// definitions that stay return to the front of the list.
static u8 vpp_fde_unused(Vpp *v) {
  u32      nl = v->nlab;
  VppDefs  d = { (VppDef **)calloc(nl ? nl : 1u, sizeof(VppDef *)), nl, v, NULL, 0u, 0u, 0u };
  VppDef **all = (VppDef **)malloc(sizeof(VppDef *) * (v->n + 1u));
  u32     *occ = (u32 *)calloc(nl ? nl : 1u, sizeof(u32));
  VppDef **todo = (VppDef **)malloc(sizeof(VppDef *) * (v->n + 1u));
  if (d.by_fun == NULL || all == NULL || occ == NULL || todo == NULL) {
    free(d.by_fun);
    free(all);
    free(occ);
    free(todo);
    return 0u;
  }
  for (u32 i = 0; i < v->n; i++) {
    const FolClause *c = v->u[i].c;
    for (u32 j = 0; j < c->n_lits; j++) {
      Term a = c->lits[j].atom;
      for (u32 k = 0; term_tag(a) == TAG_CTR && k < term_ctr_n(a); k++) {
        vpp_count_funs(term_ctr_at(a, k), occ, nl, 1);
      }
    }
  }
  u32 nall = vpp_collect_defs(v, &d, all);
  u32 nt = 0u;
  for (u32 i = 0; i < nall; i++) {
    if (occ[all[i]->fun] == 1u) {
      todo[nt++] = all[i];
    }
  }
  while (nt > 0u) {
    VppDef *def = todo[--nt];
    def->mark = VPP_DEF_REMOVED;
    Term a = def->unit.c->lits[0].atom;
    for (u32 k = 0; k < 2u; k++) {
      vpp_count_funs(term_ctr_at(a, k), occ, nl, -1);
    }
    for (u32 j = 0; j < nall; j++) {
      VppDef *o = all[j];
      if (o->mark == VPP_DEF_UNTOUCHED && occ[o->fun] == 1u && vpp_has_label(a, o->fun)) {
        u8 queued = 0u;
        for (u32 q = 0; q < nt && !queued; q++) {
          queued = todo[q] == o;
        }
        if (!queued) {
          todo[nt++] = o;
        }
      }
    }
  }
  u32 keep = 0u;
  for (u32 i = 0; i < nall; i++) {
    keep += all[i]->mark != VPP_DEF_REMOVED;
  }
  if (keep > 0u && vpp_reserve(v, v->n + keep)) {
    memmove(v->u + keep, v->u, sizeof(VppUnit) * v->n);
    for (u32 i = 0, k = 0u; i < nall; i++) {
      if (all[i]->mark != VPP_DEF_REMOVED) {
        v->u[k++] = all[i]->unit;
        all[i]->unit.c = NULL;
      }
    }
    v->n += keep;
  }
  for (u32 i = 0; i < nall; i++) {
    if (all[i]->unit.c != NULL) {
      v->n_fde++;
      fol_clause_free(all[i]->unit.c);
    }
  }
  vpp_defs_free(&d, all, nall);
  free(all);
  free(occ);
  free(todo);
  return 1u;
}

// --- inequality splitting (Shell/InequalitySplitting.cpp:56-213) ----------

static u8 vpp_ins_side(Term t, u32 thr) {
  return term_tag(t) == TAG_CTR && vpp_ground(t) && vpp_weight(t) >= thr;
}

static u8 vpp_ins_lit(FolLit l, u32 thr) {
  return l.sign && fol_atom_is_eq(l.atom) &&
         (vpp_ins_side(term_ctr_at(l.atom, 0), thr) || vpp_ins_side(term_ctr_at(l.atom, 1), thr));
}

static u8 vpp_ins(Vpp *v, u32 thr) {
  VppUnit *defs = NULL;
  u32      nd = 0u, dcap = 0u;
  for (u32 i = 0; i < v->n; i++) {
    FolClause *c = v->u[i].c;
    u32        first = c->n_lits;
    for (u32 j = 0; j < c->n_lits && first == c->n_lits; j++) {
      if (vpp_ins_lit(c->lits[j], thr)) {
        first = j;
      }
    }
    if (first == c->n_lits) {
      continue;
    }
    FolClause *r = vpp_clause_copy(c);
    i32       *refs = (i32 *)malloc(sizeof(i32) * (c->n_lits + 1u));
    u32        nrefs = 0u;
    if (r == NULL || refs == NULL) {
      fol_clause_free(r);
      free(refs);
      continue;
    }
    for (u32 j = first; j < c->n_lits; j++) {
      if (!vpp_ins_lit(c->lits[j], thr)) {
        continue;
      }
      Term a0, a1;
      vpp_eq_sides(v, c->lits[j].atom, &a0, &a1);
      Term s = a1, t = a0;
      if (!vpp_ins_side(a0, thr)) {
        s = a0;
        t = a1;
      }
      u32        p = vpp_fresh(v, "sP", 1u, 1u);
      FolClause *dc = fol_clause_new(1u);
      i32        k = p != 0u && dc != NULL ? vpp_intro_new(v, p, t, 0, VPP_INTRO_INS) : -1;
      if (k < 0) {
        fol_clause_free(dc);
        continue;
      }
      dc->lits[0].atom = term_new_ctr(p, &t, 1u);
      dc->lits[0].sign = 1u;
      if (nd == dcap) {
        dcap = dcap ? dcap * 2u : 16u;
        VppUnit *nu = (VppUnit *)realloc(defs, sizeof(VppUnit) * dcap);
        if (nu == NULL) {
          fol_clause_free(dc);
          continue;
        }
        defs = nu;
      }
      i32 ref = -1 - k;
      defs[nd] = vpp_unit_new(v, dc, ~0u, v->u[i].role, VPP_RULE_INS_NAME);
      vpp_unit_refs(v, &defs[nd++], &ref, 1u);
      refs[nrefs++] = ref;
      r->lits[j].atom = term_new_ctr(p, &s, 1u);
      r->lits[j].sign = 0u;
      v->n_ins++;
    }
    fol_clause_free(c);
    v->u[i] = vpp_unit_new(v, r, i, v->u[i].role, VPP_RULE_INS);
    vpp_unit_refs(v, &v->u[i], refs, nrefs);
    free(refs);
  }
  // The definitions go in before the last unit, the latest first
  // (List::DelIterator::insert at the end of the walk).
  if (nd > 0u && vpp_reserve(v, v->n + nd)) {
    VppUnit last = v->u[v->n - 1u];
    for (u32 k = 0; k < nd; k++) {
      v->u[v->n - 1u + k] = defs[nd - 1u - k];
    }
    v->u[v->n - 1u + nd] = last;
    v->n += nd;
  }
  free(defs);
  return 1u;
}

// --- equality resolution with deletion (Shell/EqResWithDeletion.cpp:32-105)

static u8 vpp_erd_lit(Vpp *v, FolLit l, u32 *var, Term *val) {
  if (!l.sign || !fol_atom_is_eq(l.atom)) {
    return 0u;
  }
  Term t0, t1;
  vpp_eq_sides(v, l.atom, &t0, &t1);
  if (vpp_is_var(t0) && !vpp_has_var(t1, term_ext(t0))) {
    *var = term_ext(t0);
    *val = t1;
    return 1u;
  }
  if (vpp_is_var(t1) && !vpp_has_var(t0, term_ext(t1))) {
    *var = term_ext(t1);
    *val = t0;
    return 1u;
  }
  return 0u;
}

// Only publish the deletion once every surviving literal was substituted.
// The candidate's terms are private until then, including across retries.
static FolClause *vpp_erd_result(const FolClause *c, u32 hit, u32 var, Term val) {
  FolClause *r = fol_clause_new(c->n_lits - 1u);
  if (r == NULL) {
    return NULL;
  }
  u64 mark = HEAP_NEXT;
  for (u32 j = 0u, k = 0u; j < c->n_lits; j++) {
    if (j == hit) {
      continue;
    }
    Term atom = vpp_subst(c->lits[j].atom, &var, &val, 1u);
    if (atom == 0) {
      fol_clause_free(r);
      HEAP_NEXT = mark;
      return NULL;
    }
    r->lits[k++] = (FolLit){atom, c->lits[j].sign};
  }
  return r;
}

// Whether the scan of the input finds a literal the pass can resolve. Vampire
// scans before it unfolds definitions (Shell/Preprocess.cpp:426), so a set
// where only an unfolding makes one keeps it.
static u8 vpp_erd_any(Vpp *v) {
  for (u32 i = 0; i < v->n; i++) {
    for (u32 j = 0; j < v->u[i].c->n_lits; j++) {
      u32  var;
      Term val;
      if (vpp_erd_lit(v, v->u[i].c->lits[j], &var, &val)) {
        return 1u;
      }
    }
  }
  return 0u;
}

static u8 vpp_erd(Vpp *v) {
  for (u32 i = 0; i < v->n; i++) {
    for (;;) {
      FolClause *c = v->u[i].c;
      u32        var = 0u, hit = c->n_lits;
      Term       val = 0;
      for (u32 j = 0; j < c->n_lits && hit == c->n_lits; j++) {
        if (vpp_erd_lit(v, c->lits[j], &var, &val)) {
          hit = j;
        }
      }
      if (hit == c->n_lits) {
        break;
      }
      FolClause *r = vpp_erd_result(c, hit, var, val);
      if (r == NULL) {
        break;
      }
      fol_clause_free(c);
      vpp_number_built(v, r);
      v->u[i] = vpp_unit_new(v, r, i, v->u[i].role, VPP_RULE_ERD);
      v->n_erd++;
    }
  }
  return 1u;
}

// --- general splitting (Shell/GeneralSplitting.cpp:47-263) -----------------
//
// The variables of a clause make a graph, with an edge between two that
// share a literal.  While a variable x has fewer neighbours than there are
// other variables (the graph is not complete), the literals with x leave in
// a clause of their own, L(x,Y) | p(Y) over a fresh predicate p of x's
// neighbours Y, and the rest, R(Y,Z) | ~p(Y), is split again.  The first
// variable of least degree and the order of Y are those of Vampire's hash
// tables (VppVarSet, CnfVgVarTable).
// A split clause leaves the list, and its units go to the front as
// apply(UnitList*&) pushes them: the last clause's first, each clause's
// last remainder before its components, the later component first.  Each
// split takes two clause numbers, the component's and the remainder's.

#define VPP_GSP_VARS 256u

static u32 vpp_gsp_index(const u32 *vars, u32 nv, u32 var) {
  for (u32 i = 0; i < nv; i++) {
    if (vars[i] == var) {
      return i;
    }
  }
  return nv;
}

// Set<unsigned, FnvHash> (Lib/Set.hpp): linear probing in 31 cells, twice as
// many once four fifths are full, even when the key inserted is there.
typedef struct {
  u32 cell[496];   // the variable plus one, 0 free
  u32 cap, n;
} VppVarSet;

static void vpp_set_insert(VppVarSet *s, u32 var) {
  if (s->n >= 4u * s->cap / 5u && 2u * s->cap <= 496u) {
    VppVarSet old = *s;
    *s = (VppVarSet){.cap = 2u * old.cap};
    for (u32 i = 0; i < old.cap; i++) {
      if (old.cell[i] != 0u) {
        vpp_set_insert(s, old.cell[i] - 1u);
      }
    }
  }
  u32 code = cnf_vg_var_hash(var), at = (code < 2u ? 2u : code) % s->cap;
  while (s->cell[at] != 0u) {
    if (s->cell[at] == var + 1u) {
      return;
    }
    at = (at + 1u) % s->cap;
  }
  s->cell[at] = var + 1u;
  s->n++;
}

static void vpp_set_term(VppVarSet *s, Term t) {
  if (term_tag(t) == TAG_FVR) {
    vpp_set_insert(s, term_ext(t));
    return;
  }
  for (u32 i = 0; term_tag(t) == TAG_CTR && i < term_ctr_n(t); i++) {
    vpp_set_term(s, term_ctr_at(t, i));
  }
}

// GeneralSplitting::apply(Clause*&, UnitList*&) on c: 1 with the component
// and the remainder, 0 when the graph is complete or c is too small.
static u8 vpp_gsp_split(Vpp *v, const FolClause *c, FolClause **comp, FolClause **rem,
                        u32 *lab, u32 *xv) {
  u32 vars[VPP_GSP_VARS], lv[VPP_GSP_VARS], deg[VPP_GSP_VARS];
  u8  adj[VPP_GSP_VARS * VPP_GSP_VARS];
  if (c->n_lits <= 1u) {
    return 0u;
  }
  u32 nv = 0u;
  for (u32 j = 0; j < c->n_lits; j++) {
    vpp_vars(c->lits[j].atom, vars, &nv, VPP_GSP_VARS);
  }
  if (nv <= 1u || nv >= VPP_GSP_VARS) {
    return 0u;
  }
  memset(adj, 0, (size_t)nv * nv);
  memset(deg, 0, sizeof(u32) * nv);
  VppVarSet all = {.cap = 31u};
  CnfVgVarTable degrees;
  cnf_vg_var_table(&degrees);
  for (u32 j = 0; j < c->n_lits; j++) {
    VppVarSet lit = {.cap = 31u};
    vpp_set_term(&lit, c->lits[j].atom);
    u32 nl = 0u;
    for (u32 i = 0; i < lit.cap; i++) {
      if (lit.cell[i] != 0u) {
        lv[nl++] = lit.cell[i] - 1u;
      }
    }
    for (u32 a = 0; a < nl; a++) {
      vpp_set_insert(&all, lv[a]);
      u32 ia = vpp_gsp_index(vars, nv, lv[a]);
      for (u32 b = a + 1u; b < nl; b++) {
        u32 ib = vpp_gsp_index(vars, nv, lv[b]);
        if (!adj[ia * nv + ib]) {
          adj[ia * nv + ib] = adj[ib * nv + ia] = 1u;
          deg[ia]++;
          deg[ib]++;
          cnf_vg_var_note(&degrees, lv[a]);
          cnf_vg_var_note(&degrees, lv[b]);
        }
      }
    }
  }
  u32 min = nv - 1u, x = nv;
  for (u32 i = 0; i < all.cap; i++) {
    u32 k = all.cell[i] != 0u ? vpp_gsp_index(vars, nv, all.cell[i] - 1u) : nv;
    if (k < nv && deg[k] < min) {
      min = deg[k];
      x = k;
    }
  }
  if (x == nv) {
    return 0u;
  }
  u32 nm = 0u;
  for (u32 j = 0; j < c->n_lits; j++) {
    nm += vpp_has_var(c->lits[j].atom, vars[x]);
  }
  Term args[VPP_GSP_VARS];
  u32  na = 0u;
  for (u32 i = 0; i < degrees.cap; i++) {
    u32 k = degrees.cell[i] != ~0u ? vpp_gsp_index(vars, nv, degrees.cell[i]) : nv;
    if (k < nv && adj[x * nv + k]) {
      args[na++] = term_new_fvr(vars[k]);
    }
  }
  u32 p = vpp_fresh(v, "sP", na, 1u);
  if (p == 0u) {
    return 0u;
  }
  FolClause *cc = fol_clause_new(nm + 1u);
  FolClause *rc = fol_clause_new(c->n_lits - nm + 1u);
  if (cc == NULL || rc == NULL) {
    fol_clause_free(cc);
    fol_clause_free(rc);
    return 0u;
  }
  u32 ic = 0u, ir = 0u;
  for (u32 j = 0; j < c->n_lits; j++) {
    if (vpp_has_var(c->lits[j].atom, vars[x])) {
      cc->lits[ic++] = c->lits[j];
    } else {
      rc->lits[ir++] = c->lits[j];
    }
  }
  Term py = term_new_ctr(p, na > 0u ? args : NULL, na);
  cc->lits[ic] = (FolLit){ .atom = py, .sign = 0u };
  rc->lits[ir] = (FolLit){ .atom = py, .sign = 1u };
  *comp = cc;
  *rem = rc;
  *lab = p;
  *xv = vars[x];
  return 1u;
}

static i32 vpp_gsp_define(Vpp *v, const FolClause *component, u32 pred, u32 var) {
  Term disj = 0;
  for (u32 j = 0; j + 1u < component->n_lits; j++) {
    FolLit l = component->lits[j];
    Term atom = l.sign ? fol_mk_not(l.atom) : l.atom;
    disj = disj == 0 ? atom : fol_mk_or(disj, atom);
  }
  Term head = component->lits[component->n_lits - 1u].atom;
  Term body = fol_mk_ex(term_new_fvr(var), fol_mk_not(disj));
  return vpp_intro_new(v, pred, fol_mk_iff(head, body), 0, VPP_INTRO_GSP);
}

static u8 vpp_gsp(Vpp *v) {
  VppUnit *output = NULL;
  u32 nout = 0u, out_cap = 0u, kept = 0u;
  for (u32 i = 0; i < v->n; i++) {
    VppUnit u = v->u[i];
    u32 start = nout;
    for (;;) {
      FolClause *component, *remainder;
      u32 pred, var;
      if (!vpp_gsp_split(v, u.c, &component, &remainder, &pred, &var)) {
        break;
      }
      if (nout + 2u > out_cap) {
        u32 cap = out_cap ? out_cap * 2u : 64u;
        VppUnit *units = realloc(output, (size_t)cap * sizeof(VppUnit));
        if (units == NULL) {
          fol_clause_free(component);
          fol_clause_free(remainder);
          break;
        }
        output = units;
        out_cap = cap;
      }
      i32 intro = vpp_gsp_define(v, component, pred, var);
      if (intro < 0) {
        fol_clause_free(component);
        fol_clause_free(remainder);
        break;
      }
      i32 ref = -1 - intro;
      VppUnit cu = vpp_unit_new(v, component, ~0u, u.role, VPP_RULE_GSP_COMPONENT);
      cu.cand = u.cand;
      vpp_unit_refs(v, &cu, &ref, 1u);
      output[nout++] = cu;
      fol_clause_free(u.c);
      u.c = remainder;
      u.num = v->num_next++;
      u.changed = 1u;
      u.rule = VPP_RULE_GSP;
      vpp_unit_refs(v, &u, &ref, 1u);
      v->n_gsp++;
    }
    if (nout == start) {
      v->u[kept++] = u;
    } else {
      output[nout++] = u;
    }
  }
  v->n = kept;
  if (nout != 0u && !vpp_reserve(v, kept + nout)) {
    for (u32 i = 0; i < nout; i++) {
      fol_clause_free(output[i].c);
    }
    free(output);
    return 0u;
  }
  if (nout != 0u) {
    memmove(v->u + nout, v->u, (size_t)kept * sizeof(VppUnit));
    for (u32 i = 0; i < nout; i++) {
      v->u[i] = output[nout - 1u - i];
    }
    v->n += nout;
  }
  free(output);
  return 1u;
}

// --- the Twee goal transformation (Shell/TweeGoalTransformation.cpp:51-221)

typedef struct {
  Term key;      // the defined term, its variables renamed X0, X1, ...
  u32  hash;
  u32  sym;      // 0: not worth a definition
  i32  intro;    // its Vpp.intro index
} VppTgtDef;

typedef struct {
  VppTgtDef *d;
  u32        n, cap;
  u32       *slot;    // definition index + 1 (0 empty)
  u32        slot_cap;
  VppUnit   *units;   // the definitions, in creation order
  u32        nu, ucap;
  u8         ground_only;
  u8         used;
  i32       *uses;   // the definitions the current clause's rewrite cites
  u32        nuses, uses_cap;
} VppTgt;

static void vpp_tgt_deps(const Vpp *v, Term t, i32 k, i32 *deps, u32 *count) {
  if (term_tag(t) != TAG_CTR) {
    return;
  }
  u32 lab = term_ext(t);
  i32 dep = lab < v->nlab ? v->tgt_intro[lab] - 1 : -1;
  if (dep >= 0 && dep < k) {
    u32 i = 0u;
    while (i < *count && deps[i] != dep) {
      i++;
    }
    if (i == *count) {
      deps[(*count)++] = dep;
    }
  }
  for (u32 i = 0; i < term_ctr_n(t); i++) {
    vpp_tgt_deps(v, term_ctr_at(t, i), k, deps, count);
  }
}

static void vpp_tgt_cite(Vpp *v, VppTgt *g, i32 k) {
  i32 ref = -1 - k;
  for (u32 i = 0; i < g->nuses; i++) {
    if (g->uses[i] == ref) {
      return;
    }
  }
  i32  stack_deps[32];
  u32  weight = vpp_weight(v->intro[k].t);
  i32 *deps = weight <= 32u ? stack_deps : (i32 *)malloc(sizeof(i32) * weight);
  if (deps == NULL) {
    v->ref_lost = 1u;
    return;
  }
  u32 count = 0u;
  vpp_tgt_deps(v, v->intro[k].t, k, deps, &count);
  // Cite dependencies in definition order for replay.
  for (u32 i = 1u; i < count; i++) {
    i32 dep = deps[i];
    u32 j = i;
    while (j > 0u && deps[j - 1u] > dep) {
      deps[j] = deps[j - 1u];
      j--;
    }
    deps[j] = dep;
  }
  for (u32 i = 0u; i < count; i++) {
    vpp_tgt_cite(v, g, deps[i]);
  }
  if (deps != stack_deps) {
    free(deps);
  }
  if (g->nuses == g->uses_cap) {
    u32  ncap = g->uses_cap ? g->uses_cap * 2u : 16u;
    i32 *nu = (i32 *)realloc(g->uses, sizeof(i32) * ncap);
    if (nu == NULL) {
      v->ref_lost = 1u;
      return;
    }
    g->uses = nu;
    g->uses_cap = ncap;
  }
  g->uses[g->nuses++] = ref;
}

static i32 vpp_tgt_find(const VppTgt *g, Term key, u32 hash) {
  if (g->slot_cap == 0u) {
    return -1;
  }
  u32 mask = g->slot_cap - 1u;
  for (u32 h = hash & mask; g->slot[h] != 0u; h = (h + 1u) & mask) {
    u32 i = g->slot[h] - 1u;
    if (g->d[i].hash == hash && vpp_eq(g->d[i].key, key)) {
      return (i32)i;
    }
  }
  return -1;
}

static void vpp_tgt_index(u32 *slot, u32 cap, u32 hash, u32 index) {
  u32 mask = cap - 1u;
  u32 h = hash & mask;
  while (slot[h] != 0u) {
    h = (h + 1u) & mask;
  }
  slot[h] = index + 1u;
}

static u8 vpp_tgt_reserve(VppTgt *g) {
  if (g->n == g->cap) {
    u32        ncap = g->cap ? g->cap * 2u : 16u;
    VppTgtDef *nd = (VppTgtDef *)realloc(g->d, sizeof(VppTgtDef) * ncap);
    if (nd == NULL) {
      return 0u;
    }
    g->d = nd;
    g->cap = ncap;
  }
  if (g->n >= g->slot_cap / 2u) {
    u32  ncap = g->slot_cap ? g->slot_cap * 2u : 64u;
    u32 *slot = (u32 *)calloc(ncap, sizeof(u32));
    if (slot == NULL) {
      return 0u;
    }
    for (u32 i = 0u; i < g->n; i++) {
      vpp_tgt_index(slot, ncap, g->d[i].hash, i);
    }
    free(g->slot);
    g->slot = slot;
    g->slot_cap = ncap;
  }
  return 1u;
}

static void vpp_tgt_add(VppTgt *g, VppTgtDef def) {
  g->d[g->n] = def;
  vpp_tgt_index(g->slot, g->slot_cap, def.hash, g->n);
  g->n++;
}

static Term vpp_tgt_term(Vpp *v, VppTgt *g, Term t);

static Term vpp_tgt_args(Vpp *v, VppTgt *g, Term t) {
  u32 n = term_ctr_n(t);
  if (n == 0u) {
    return t;
  }
  Term  stack_kids[16];
  Term *kids = n <= 16u ? stack_kids : (Term *)malloc(sizeof(Term) * n);
  if (kids == NULL) {
    return t;
  }
  u8 any = 0u;
  for (u32 i = 0; i < n; i++) {
    Term a = term_ctr_at(t, i);
    kids[i] = vpp_tgt_term(v, g, a);
    any |= (u8)(kids[i] != a);
  }
  Term r = any ? term_new_ctr(term_ext(t), kids, n) : t;
  if (kids != stack_kids) {
    free(kids);
  }
  return r;
}

// An equation's sides in the order Vampire's literal holds them, which is
// the order the transformation reaches them in. The atom keeps its own.
static Term vpp_tgt_equation(Vpp *v, VppTgt *g, Term t) {
  Term a0, a1;
  vpp_eq_sides(v, t, &a0, &a1);
  u8   swap = a0 != term_ctr_at(t, 0);
  Term r0 = vpp_tgt_term(v, g, a0);
  Term r1 = vpp_tgt_term(v, g, a1);
  if (r0 == a0 && r1 == a1) {
    return t;
  }
  Term kids[2] = { swap ? r1 : r0, swap ? r0 : r1 };
  return term_new_ctr(term_ext(t), kids, 2u);
}

// Definizator::transformSubterm on the term with its arguments transformed.
static Term vpp_tgt_term(Vpp *v, VppTgt *g, Term t) {
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  t = vpp_tgt_args(v, g, t);
  u8 ground = vpp_ground(t);
  if (term_ctr_n(t) == 0u || (!ground && g->ground_only)) {
    return t;
  }
  u32 vars[65], nv = 0u;
  vpp_vars(t, vars, &nv, 65u);
  if (nv > 64u) {
    return t;
  }
  Term key = t;
  if (!ground) {
    Term vals[64];
    for (u32 i = 0; i < nv; i++) {
      vals[i] = term_new_fvr(i);
    }
    u64 mark = HEAP_NEXT;
    key = vpp_subst(t, vars, vals, nv);
    if (key == 0) {
      HEAP_NEXT = mark;
      return t;
    }
  }
  u32 hash = vpp_hash(key);
  i32 at = vpp_tgt_find(g, key, hash);
  if (at >= 0) {
    const VppTgtDef *def = &g->d[at];
    if (def->sym == 0u) {
      return t;
    }
    Term args[64];
    for (u32 k = 0; k < nv; k++) {
      args[k] = term_new_fvr(vars[k]);
    }
    g->used = 1u;
    vpp_tgt_cite(v, g, def->intro);
    return term_new_ctr(def->sym, args, nv);
  }
  if (!vpp_tgt_reserve(g)) {
    return t;
  }
  u32 eq = v->hooks.eq_lab != NULL ? v->hooks.eq_lab(v->hooks.ctx, term_ext(t)) : FOL_LAB_EQ;
  if (vpp_weight(t) <= nv + 1u || eq == ~0u) {
    vpp_tgt_add(g, (VppTgtDef){ key, hash, 0u, -1 });
    return t;
  }
  u32        sym = vpp_fresh(v, "sF", nv, 0u);
  FolClause *dc = fol_clause_new(1u);
  if (sym == 0u || dc == NULL) {
    fol_clause_free(dc);
    return t;
  }
  Term args[64];
  for (u32 k = 0; k < nv; k++) {
    args[k] = term_new_fvr(vars[k]);
  }
  Term res = term_new_ctr(sym, args, nv);
  i32  k = vpp_intro_new(v, sym, t, res, VPP_INTRO_TGT);
  if (k < 0) {
    fol_clause_free(dc);
    return t;
  }
  Term sides[2] = { t, res };
  if (fol_sorted()) {
    fol_set_head_sort(sym, eq);
  }
  dc->lits[0].atom = term_new_ctr(eq, sides, 2u);
  dc->lits[0].sign = 0u;
  if (g->nu == g->ucap) {
    g->ucap = g->ucap ? g->ucap * 2u : 16u;
    VppUnit *nu = (VppUnit *)realloc(g->units, sizeof(VppUnit) * g->ucap);
    if (nu == NULL) {
      fol_clause_free(dc);
      return t;
    }
    g->units = nu;
  }
  i32 ref = -1 - k;
  g->units[g->nu] = vpp_unit_new(v, dc, ~0u, v->affinity ? VPP_MAIN_AXIOM : VPP_AXIOM, VPP_RULE_TGT_DEF);
  vpp_unit_refs(v, &g->units[g->nu++], &ref, 1u);
  vpp_tgt_add(g, (VppTgtDef){ key, hash, sym, k });
  g->used = 1u;
  vpp_tgt_cite(v, g, k);
  v->n_tgt++;
  return res;
}

static u8 vpp_tgt(Vpp *v, u8 ground_only) {
  VppTgt g = { .ground_only = ground_only };
  for (u32 i = 0; i < v->n; i++) {
    if (v->u[i].role != VPP_GOAL) {
      continue;
    }
    FolClause *c = v->u[i].c;
    FolClause *r = vpp_clause_copy(c);
    if (r == NULL) {
      continue;
    }
    g.used = 0u;
    g.nuses = 0u;
    for (u32 j = 0; j < r->n_lits; j++) {
      Term a = r->lits[j].atom;
      if (term_tag(a) == TAG_CTR) {
        u8 equation = fol_atom_is_eq(a) && term_ctr_n(a) == 2u;
        r->lits[j].atom = equation ? vpp_tgt_equation(v, &g, a) : vpp_tgt_args(v, &g, a);
      }
    }
    if (!g.used) {
      fol_clause_free(r);
      continue;
    }
    fol_clause_free(c);
    v->u[i] = vpp_unit_new(v, r, i, VPP_GOAL, VPP_RULE_TGT);
    vpp_unit_refs(v, &v->u[i], g.uses, g.nuses);
  }
  // Problem::addUnits puts the pushed list of definitions, the latest
  // first, in front of the units.
  if (g.nu > 0u && vpp_reserve(v, v->n + g.nu)) {
    memmove(v->u + g.nu, v->u, sizeof(VppUnit) * v->n);
    for (u32 k = 0; k < g.nu; k++) {
      v->u[k] = g.units[g.nu - 1u - k];
    }
    v->n += g.nu;
  }
  free(g.d);
  free(g.slot);
  free(g.units);
  free(g.uses);
  return 1u;
}

// --- the input's entry into saturation ----------------------------------
//
// SaturationAlgorithm::init adds the input clauses in list order
// (Saturation/SaturationAlgorithm.cpp:698-713).  An axiom under sos=on
// goes through the immediate simplifiers at once (addInputSOSClause,
// lines 643-665); the other clauses wait on the _newClauses stack and meet
// them when newClausesToUnprocessed pops it, the last one first (lines
// 805-822).  Of the simplifiers createISE puts first (lines 1786-1793),
// duplicate literal removal and trivial inequality removal rewrite a
// first-order clause, each into a new clause; tautologies are left to
// the engine's insertion, which drops them.

static u8 vpp_lit_same(FolLit a, FolLit b) {
  if (a.sign != b.sign) {
    return 0u;
  }
  if (vpp_eq(a.atom, b.atom)) {
    return 1u;
  }
  return fol_atom_is_eq(a.atom) && fol_atom_is_eq(b.atom) &&
         term_ext(a.atom) == term_ext(b.atom) &&
         vpp_eq(term_ctr_at(a.atom, 0), term_ctr_at(b.atom, 1)) &&
         vpp_eq(term_ctr_at(a.atom, 1), term_ctr_at(b.atom, 0));
}

// DuplicateLiteralRemovalISE::simplify (Inferences/InferenceEngine.cpp:
// 306-394): the later copies go.
static FolClause *vpp_dlr(const FolClause *c) {
  u32 dup = 0u;
  for (u32 i = 1; i < c->n_lits; i++) {
    for (u32 j = 0; j < i; j++) {
      if (vpp_lit_same(c->lits[i], c->lits[j])) {
        dup++;
        break;
      }
    }
  }
  if (dup == 0u) {
    return NULL;
  }
  FolClause *r = fol_clause_new(c->n_lits - dup);
  if (r == NULL) {
    return NULL;
  }
  for (u32 i = 0, k = 0u; i < c->n_lits; i++) {
    u8 seen = 0u;
    for (u32 j = 0; j < i && !seen; j++) {
      seen = vpp_lit_same(c->lits[i], c->lits[j]);
    }
    if (!seen) {
      r->lits[k++] = c->lits[i];
    }
  }
  return r;
}

// TrivialInequalitiesRemovalISE::simplify (lines 448-483): s != s goes.
static u8 vpp_trivial_ineq(FolLit l) {
  return l.sign && fol_atom_is_eq(l.atom) && vpp_eq(term_ctr_at(l.atom, 0), term_ctr_at(l.atom, 1));
}

static FolClause *vpp_tir(const FolClause *c) {
  u32 n = 0u;
  for (u32 i = 0; i < c->n_lits; i++) {
    n += !vpp_trivial_ineq(c->lits[i]);
  }
  if (n == c->n_lits) {
    return NULL;
  }
  FolClause *r = fol_clause_new(n);
  if (r == NULL) {
    return NULL;
  }
  for (u32 i = 0, k = 0u; i < c->n_lits; i++) {
    if (!vpp_trivial_ineq(c->lits[i])) {
      r->lits[k++] = c->lits[i];
    }
  }
  return r;
}

static void vpp_entry_one(Vpp *v, u32 i) {
  for (;;) {
    u8         rule = VPP_RULE_DLR;
    FolClause *r = vpp_dlr(v->u[i].c);
    if (r == NULL) {
      rule = VPP_RULE_TIR;
      r = vpp_tir(v->u[i].c);
    }
    if (r == NULL) {
      return;
    }
    fol_clause_free(v->u[i].c);
    v->u[i] = vpp_unit_new(v, r, i, v->u[i].role, rule);
    v->n_entry++;
  }
}

// The clauses that enter saturation active: under sos=on the axioms, under
// sos=theory the theory clauses (SaturationAlgorithm::addInputClause).
enum { VPP_SOS_OFF, VPP_SOS_AXIOMS, VPP_SOS_THEORY };

static u8 vpp_in_sos(const VppUnit *u, u8 sos) {
  return sos == VPP_SOS_THEORY ? u->theory : (u8)(sos != VPP_SOS_OFF && vpp_role_axiom(u->role));
}

static u8 vpp_entry(Vpp *v, u8 sos) {
  u32 ent = 0u;
  for (u32 i = 0; i < v->n; i++) {
    if (vpp_in_sos(&v->u[i], sos)) {
      vpp_entry_one(v, i);
      v->u[i].ent = ent++;
    }
  }
  for (u32 i = v->n; i > 0u; i--) {
    if (!vpp_in_sos(&v->u[i - 1u], sos)) {
      vpp_entry_one(v, i - 1u);
      v->u[i - 1u].ent = ent++;
    }
  }
  return 1u;
}

// --- blocked clause elimination (Shell/BlockedClauseElimination.cpp) -------
//
// A clause is blocked on one of its literals when resolving that literal with
// every other clause gives tautologies only; it goes, and the clauses that
// waited for it are looked at again, until none is blocked (Kiesl, Suda,
// Seidl, Tompits and Biere, "Blocked Clauses in First-Order Logic", LPAR
// 2017).  Vampire takes the literals with the fewest partners first.  The
// clauses left do not depend on that order.  With positive equations the
// arguments of the two literals are taken as equal instead of unified.

#define VPP_BCE_END (~0u)

typedef struct {
  u32 unit, lit;
  u32 from;    // the partners before this one are done with
  u32 next;    // the next literal that waits for the same clause
} VppBlock;

typedef struct {
  u8        eq;      // the clauses hold a positive equation
  u32       nvar;    // above every variable of the clauses
  Term     *bind;    // 2 * nvar bindings, the partner's variables above
  FolLit   *lit;     // the literals seen in one test
  u32       cap;
  Term     *key, *val;   // equal arguments: key[i] reads as val[i]
  u32       nkey;
  i32      *root;    // the arguments of both literals, as a union-find
  u32       args;
  i64       var;     // the greatest variable given out
  u32      *name;    // the partner's variables under new names, + 1
} VppBce;

static u8 vpp_lit_opposite(FolLit a, FolLit b) {
  b.sign ^= 1u;
  return vpp_lit_same(a, b);
}

static u32 vpp_max_var(Term t) {
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) + 1u;
  }
  u32 m = 0u, n = term_tag(t) == TAG_CTR ? term_ctr_n(t) : 0u;
  for (u32 i = 0u; i < n; i++) {
    u32 k = vpp_max_var(term_ctr_at(t, i));
    m = k > m ? k : m;
  }
  return m;
}

static i32 vpp_bce_root(const VppBce *b, i32 i) {
  while (b->root[i] >= 0) {
    i = b->root[i];
  }
  return i;
}

static void vpp_bce_join(VppBce *b, i32 i, i32 j) {
  i = vpp_bce_root(b, i);
  j = vpp_bce_root(b, j);
  if (i != j) {
    b->root[i > j ? i : j] = i > j ? j : i;
  }
}

static void vpp_bce_key(VppBce *b, Term key, Term val) {
  for (u32 i = 0u; i < b->nkey; i++) {
    if (vpp_eq(b->key[i], key)) {
      return;
    }
  }
  b->key[b->nkey] = key;
  b->val[b->nkey++] = val;
}

// The arguments of atom `at` and the ground ones of `other` read as the
// first argument they equal; the classes of `at` start at place `off`.
static void vpp_bce_keys(VppBce *b, Term first, Term at, u32 off, Term other, u32 n) {
  b->nkey = 0u;
  for (u32 i = 0u; i < n; i++) {
    vpp_bce_key(b, term_ctr_at(at, i),
                term_ctr_at(first, (u32)vpp_bce_root(b, (i32)(off + i))));
  }
  for (u32 i = 0u; i < n; i++) {
    if (vpp_ground(term_ctr_at(other, i))) {
      vpp_bce_key(b, term_ctr_at(other, i),
                  term_ctr_at(first, (u32)vpp_bce_root(b, (i32)(n - off + i))));
    }
  }
}

// t with the keys replaced from the top.  A key that stands for itself is
// walked into, as Kernel/TermTransformer.cpp does.  0 when out of memory.
static Term vpp_bce_read(VppBce *b, Term t, u8 partner) {
  u8 kept = 0u;
  for (u32 i = 0u; i < b->nkey; i++) {
    if (vpp_eq(b->key[i], t)) {
      if (!vpp_eq(b->val[i], t)) {
        return b->val[i];
      }
      kept = 1u;
      break;
    }
  }
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    if (kept) {
      return t;
    }
    if (!partner) {
      b->var = (i64)id > b->var ? (i64)id : b->var;
      return t;
    }
    if (b->name[id] == 0u) {
      b->name[id] = (u32)++b->var + 1u;
    }
    return term_new_fvr(b->name[id] - 1u);
  }
  u32 n = term_tag(t) == TAG_CTR ? term_ctr_n(t) : 0u;
  if (n == 0u) {
    return t;
  }
  Term  near[16];
  Term *kids = n <= 16u ? near : (Term *)malloc(sizeof(Term) * n);
  if (kids == NULL) {
    return 0;
  }
  u8 changed = 0u, ok = 1u;
  for (u32 i = 0u; i < n && ok; i++) {
    Term a = term_ctr_at(t, i);
    kids[i] = vpp_bce_read(b, a, partner);
    ok = kids[i] != 0;
    changed |= (u8)(kids[i] != a);
  }
  Term r = !ok ? 0 : changed ? term_new_ctr(term_ext(t), kids, n) : t;
  if (kids != near) {
    free(kids);
  }
  return r;
}

// resolvesToTautologyEq: literals of c and d that could resolve in the same
// step as c's literal i and d's literal j are left out.
static u8 vpp_bce_taut_eq(VppBce *b, const FolClause *c, u32 i, const FolClause *d, u32 j) {
  Term a = c->lits[i].atom, p = d->lits[j].atom;
  u32  n = term_ctr_n(a), m = 0u;
  u8   taut = 0u;
  for (u32 k = 0u; k < 2u * n; k++) {
    b->root[k] = -1;
  }
  b->var = -1;
  for (u32 k = 0u; k < n; k++) {
    i64 top = (i64)vpp_max_var(term_ctr_at(a, k)) - 1;
    b->var = top > b->var ? top : b->var;
    for (u32 l = 0u; l < k; l++) {
      if (vpp_eq(term_ctr_at(a, l), term_ctr_at(a, k))) {
        vpp_bce_join(b, (i32)k, (i32)l);
        break;
      }
    }
  }
  for (u32 k = 0u; k < n; k++) {
    for (u32 l = 0u; l < k; l++) {
      if (vpp_eq(term_ctr_at(p, l), term_ctr_at(p, k))) {
        vpp_bce_join(b, (i32)(n + k), (i32)(n + l));
        break;
      }
    }
    vpp_bce_join(b, (i32)k, (i32)(n + k));
  }
  memset(b->name, 0, sizeof(u32) * b->nvar);
  for (u32 side = 0u; side < 2u && !taut; side++) {
    const FolClause *e = side ? d : c;
    FolLit           cut = side ? d->lits[j] : c->lits[i];
    vpp_bce_keys(b, a, side ? p : a, side ? n : 0u, side ? a : p, n);
    for (u32 k = 0u; k < e->n_lits && !taut; k++) {
      FolLit l = e->lits[k];
      if (term_ext(l.atom) == term_ext(cut.atom) && l.sign == cut.sign) {
        continue;
      }
      // Only the arguments are read: an atom is never a key.
      l.atom = vpp_bce_read(b, l.atom, (u8)side);
      if (l.atom == 0) {
        return 0u;
      }
      taut = !l.sign && fol_atom_is_eq(l.atom) &&
             vpp_eq(term_ctr_at(l.atom, 0u), term_ctr_at(l.atom, 1u));
      for (u32 q = 0u; q < m && !taut; q++) {
        taut = vpp_lit_opposite(b->lit[q], l);
      }
      b->lit[m++] = l;
    }
  }
  return taut;
}

// Whether two literals of the pair, the resolved one of d aside, are of one
// predicate and opposite signs: without it no instance is a tautology.
static u8 vpp_bce_clash(const FolClause *c, const FolClause *d, u32 j) {
  for (u32 k = 0u; k < d->n_lits; k++) {
    u32 lab = term_ext(d->lits[k].atom);
    for (u32 l = 0u; l < k; l++) {
      if (term_ext(d->lits[l].atom) == lab && d->lits[l].sign != d->lits[k].sign) {
        return 1u;
      }
    }
    for (u32 l = 0u; l < c->n_lits && k != j; l++) {
      if (term_ext(c->lits[l].atom) == lab && c->lits[l].sign != d->lits[k].sign) {
        return 1u;
      }
    }
  }
  for (u32 k = 0u; k < c->n_lits; k++) {
    for (u32 l = 0u; l < k; l++) {
      if (term_ext(c->lits[l].atom) == term_ext(c->lits[k].atom) &&
          c->lits[l].sign != c->lits[k].sign) {
        return 1u;
      }
    }
  }
  return 0u;
}

// resolvesToTautologyUn: the unified pair.  An opposite pair across the two
// clauses counts unless d's literal could resolve in the same step.
static u8 vpp_bce_taut_unify(VppBce *b, const FolClause *c, u32 i, const FolClause *d, u32 j) {
  u32 cap = 2u * b->nvar, m = c->n_lits;
  memset(b->bind, 0, sizeof(Term) * cap);
  if (!thvm_unify_n(c->lits[i].atom, fol_rename_term(d->lits[j].atom, b->nvar), b->bind, cap)) {
    return 1u;
  }
  if (!vpp_bce_clash(c, d, j)) {
    return 0u;
  }
  for (u32 k = 0u; k < m; k++) {
    FolLit l = {thvm_unify_apply_n(c->lits[k].atom, b->bind, cap), c->lits[k].sign};
    for (u32 q = 0u; q < k; q++) {
      if (vpp_lit_opposite(b->lit[q], l)) {
        return 1u;
      }
    }
    b->lit[k] = l;
  }
  Term cut = b->lit[i].atom;
  for (u32 k = 0u; k < d->n_lits; k++) {
    Term   a = fol_rename_term(d->lits[k].atom, b->nvar);
    FolLit l = {thvm_unify_apply_n(a, b->bind, cap), d->lits[k].sign};
    for (u32 q = m; q < m + k; q++) {
      if (vpp_lit_opposite(b->lit[q], l)) {
        return 1u;
      }
    }
    b->lit[m + k] = l;
    if (vpp_lit_same(d->lits[k], d->lits[j])) {
      continue;
    }
    for (u32 q = 0u; q < m; q++) {
      if (!vpp_lit_opposite(b->lit[q], l)) {
        continue;
      }
      if (term_ext(l.atom) != term_ext(cut)) {
        return 1u;
      }
      Term *bind = (Term *)calloc(cap, sizeof(Term));
      if (bind == NULL) {
        return 0u;
      }
      u8 meets = thvm_unify_n(cut, l.atom, bind, cap);
      free(bind);
      if (!meets) {
        return 1u;
      }
      break;
    }
  }
  return 0u;
}

static u8 vpp_bce_taut(VppBce *b, const FolClause *c, u32 i, const FolClause *d, u32 j) {
  u64 mark = HEAP_NEXT;
  u8  taut = b->eq ? vpp_bce_taut_eq(b, c, i, d, j) : vpp_bce_taut_unify(b, c, i, d, j);
  HEAP_NEXT = mark;
  return taut;
}

static u8 vpp_bce_indexed(const Vpp *v, Term atom) {
  if (term_tag(atom) != TAG_CTR || term_ext(atom) >= v->nlab || vpp_protected(v, term_ext(atom))) {
    return 0u;
  }
  for (u32 k = 0u; k < v->nintro; k++) {
    if (v->intro[k].kind == VPP_INTRO_INS && v->intro[k].sym == term_ext(atom)) {
      return 0u;
    }
  }
  return 1u;
}

static const u32 *g_vpp_bce_partners = NULL;

static int vpp_bce_cmp(const void *x, const void *y) {
  u32 a = *(const u32 *)x, b = *(const u32 *)y;
  u32 p = g_vpp_bce_partners[a], q = g_vpp_bce_partners[b];
  return p != q ? (p < q ? 1 : -1) : a < b ? 1 : a > b ? -1 : 0;
}

static u8 vpp_bce(Vpp *v) {
  VppBce b = {0};
  u32    total = 0u, widest = 0u;
  for (u32 i = 0u; i < v->n; i++) {
    const FolClause *c = v->u[i].c;
    total += c->n_lits;
    widest = c->n_lits > widest ? c->n_lits : widest;
    for (u32 j = 0u; j < c->n_lits; j++) {
      Term a = c->lits[j].atom;
      if (term_tag(a) != TAG_CTR) {
        return 1u;   // an atom the pass cannot read
      }
      u32 k = vpp_max_var(a), n = term_ctr_n(a);
      b.nvar = k > b.nvar ? k : b.nvar;
      b.args = n > b.args ? n : b.args;
      b.eq |= (u8)(!c->lits[j].sign && fol_atom_is_eq(a));
    }
  }
  if (total == 0u) {
    return 1u;
  }
  b.nvar++;
  // The literals of each predicate and sign, in the order of the clauses.
  u32       nk = 2u * v->nlab, nc = 0u, todo = 0u, ticks = 0u;
  u32      *start = (u32 *)calloc((size_t)nk + 2u, sizeof(u32));
  u32      *of = (u32 *)malloc(sizeof(u32) * total);
  u32      *work = (u32 *)malloc(sizeof(u32) * total);
  u32      *partners = (u32 *)malloc(sizeof(u32) * total);
  u32      *wait = (u32 *)malloc(sizeof(u32) * (v->n + 1u));
  u8       *gone = (u8 *)calloc(v->n + 1u, 1u);
  VppBlock *cand = (VppBlock *)malloc(sizeof(VppBlock) * total);
  b.bind = (Term *)malloc(sizeof(Term) * 2u * b.nvar);
  b.name = (u32 *)malloc(sizeof(u32) * b.nvar);
  b.lit = (FolLit *)malloc(sizeof(FolLit) * 2u * (widest + 1u));
  b.key = (Term *)malloc(sizeof(Term) * 2u * (b.args + 1u));
  b.val = (Term *)malloc(sizeof(Term) * 2u * (b.args + 1u));
  b.root = (i32 *)malloc(sizeof(i32) * 2u * (b.args + 1u));
  u8 ok = start != NULL && of != NULL && work != NULL && partners != NULL && wait != NULL &&
          gone != NULL && cand != NULL && b.bind != NULL && b.name != NULL && b.lit != NULL &&
          b.key != NULL && b.val != NULL && b.root != NULL;
  for (u32 i = 0u; ok && i < v->n; i++) {
    const FolClause *c = v->u[i].c;
    wait[i] = VPP_BCE_END;
    for (u32 j = 0u; j < c->n_lits; j++) {
      if (vpp_bce_indexed(v, c->lits[j].atom)) {
        start[2u * term_ext(c->lits[j].atom) + c->lits[j].sign + 2u]++;
        cand[nc++] = (VppBlock){i, j, 0u, VPP_BCE_END};
      }
    }
  }
  for (u32 k = 0u; ok && k < nk; k++) {
    start[k + 2u] += start[k + 1u];
  }
  for (u32 k = 0u; ok && k < nc; k++) {
    FolLit l = v->u[cand[k].unit].c->lits[cand[k].lit];
    of[start[2u * term_ext(l.atom) + l.sign + 1u]++] = k;
  }
  for (u32 k = 0u; ok && k < nc; k++) {
    FolLit l = v->u[cand[k].unit].c->lits[cand[k].lit];
    u32    key = 2u * term_ext(l.atom) + (l.sign ^ 1u);
    partners[k] = start[key + 1u] - start[key];
    work[todo++] = k;
  }
  if (ok) {
    g_vpp_bce_partners = partners;
    qsort(work, todo, sizeof(u32), vpp_bce_cmp);
  }
  while (ok && todo > 0u) {
    VppBlock *w = &cand[work[--todo]];
    if (gone[w->unit]) {
      continue;
    }
    const FolClause *c = v->u[w->unit].c;
    FolLit           l = c->lits[w->lit];
    u32              key = 2u * term_ext(l.atom) + (l.sign ^ 1u);
    u32              n = start[key + 1u] - start[key];
    u8               waits = 0u;
    for (u32 e = w->from; e < n && !waits; e++) {
      const VppBlock *p = &cand[of[start[key] + e]];
      if (p->unit == w->unit || gone[p->unit]) {
        continue;
      }
      if ((++ticks & 255u) == 0u && cnf_wall_fired()) {
        todo = 0u;
        waits = 1u;
        break;
      }
      if (!vpp_bce_taut(&b, c, w->lit, v->u[p->unit].c, p->lit)) {
        w->from = e + 1u;
        w->next = wait[p->unit];
        wait[p->unit] = (u32)(w - cand);
        waits = 1u;
      }
    }
    if (waits) {
      continue;
    }
    gone[w->unit] = 1u;
    v->n_bce++;
    for (u32 k = wait[w->unit]; k != VPP_BCE_END; k = cand[k].next) {
      work[todo++] = k;
    }
  }
  if (ok && v->n_bce > 0u) {
    u32 k = 0u;
    for (u32 i = 0u; i < v->n; i++) {
      if (gone[i]) {
        fol_clause_free(v->u[i].c);
      } else {
        v->u[k++] = v->u[i];
      }
    }
    v->n = k;
  }
  free(start);
  free(of);
  free(work);
  free(partners);
  free(wait);
  free(gone);
  free(cand);
  free(b.bind);
  free(b.name);
  free(b.lit);
  free(b.key);
  free(b.val);
  free(b.root);
  return 1u;
}

// --- the pipeline -----------------------------------------------------------

static void vpp_free(Vpp *v) {
  for (u32 i = 0; i < v->n; i++) {
    fol_clause_free(v->u[i].c);
  }
  free(v->u);
  free(v->vnum);
  free(v->vpred);
  free(v->tgt_intro);
  cnf_term_ids_free(&v->ids);
  cnf_term_ids_free(&v->lits);
  free(v->intro);
  free(v->ref);
  memset(v, 0, sizeof *v);
}

static u8 vpp_add_input(Vpp *v, const FolClause *input, u32 i, u8 role, u8 cand) {
  FolClause *c = vpp_clause_copy(input);
  if (c == NULL) {
    return 0u;
  }
  v->u[v->n++] = (VppUnit){c, i + 1u, (i32)i, role, cand, 0u, VPP_RULE_NONE, 0u, 0u};
  return 1u;
}

// One loaded problem. Only the original clauses contribute term numbers.
// New definitions, candidate masks and selection order belong to the lane.
typedef struct {
  Vpp          numbers;
  VppSineIndex index;
  FolClause  **clauses;
  u64          gc;
} VppSineCache;

static void vpp_sine_cache_free(VppSineCache *cache) {
  vpp_sine_release(&cache->index);
  vpp_free(&cache->numbers);
  cache->clauses = NULL;
}

static u8 vpp_copy_numbers(Vpp *v, const Vpp *src) {
  if (src->nlab != 0u) {
    v->vnum = (u32 *)malloc(sizeof(u32) * src->nlab);
    v->vpred = (u8 *)malloc(src->nlab);
    if (v->vnum == NULL || v->vpred == NULL) {
      return 0u;
    }
    memcpy(v->vnum, src->vnum, sizeof(u32) * src->nlab);
    memcpy(v->vpred, src->vpred, src->nlab);
    v->nlab = src->nlab;
  }
  if (!cnf_term_ids_copy(&v->ids, &src->ids) || !cnf_term_ids_copy(&v->lits, &src->lits)) {
    return 0u;
  }
  v->npred = src->npred;
  v->nfun = src->nfun;
  return 1u;
}

static u8 vpp_sine_build(VppSineCache *cache, Vpp *v, FolClause **cls, const u8 *role,
                         const u8 *cand, u32 n, const VppHooks *hooks, const VppCfg *cfg) {
  *v = (Vpp){.hooks = *hooks, .num_next = n + 1u};
  if (cache->clauses != cls || cache->index.n != n || cache->gc != gc_count()) {
    vpp_sine_cache_free(cache);
    vpp_number_start(&cache->numbers);
    for (u32 i = 0u; i < n; i++) {
      vpp_number_clause(&cache->numbers, cls[i]);
    }
    if (!vpp_sine_index(&cache->index, &cache->numbers, cls, n)) {
      vpp_sine_cache_free(cache);
      return 0u;
    }
    cache->clauses = cls;
    cache->gc = gc_count();
  }
  u8  *sel = (u8 *)calloc(n ? n : 1u, 1u);
  u32 *order = (u32 *)malloc(sizeof(u32) * (n + 1u));
  int no = sel != NULL && order != NULL
             ? vpp_sine_select(&cache->index, NULL, cand, cfg, order, sel) : -1;
  free(sel);
  u8 ok = no >= 0 && vpp_reserve(v, (u32)no + 1u) && vpp_copy_numbers(v, &cache->numbers);
  for (int j = 0; ok && j < no; j++) {
    u32 i = order[j];
    ok = vpp_add_input(v, cls[i], i, role[i], cand[i]);
  }
  free(order);
  if (ok) {
    v->n_sine_out = n - (u32)no;
  }
  return ok;
}

// The units of the input clauses keep[i] selects (all when keep is NULL),
// numbered in the parser's order.  cand[i] marks the SInE candidates.
static u8 vpp_build(Vpp *v, FolClause **cls, const u8 *role, const u8 *cand,
                    const u8 *keep, int ncl, const VppHooks *hooks) {
  memset(v, 0, sizeof *v);
  v->hooks = *hooks;
  if (!vpp_reserve(v, (u32)ncl + 1u)) {
    return 0u;
  }
  vpp_number_start(v);
  for (int i = 0; i < ncl; i++) {
    vpp_number_clause(v, cls[i]);
  }
  for (int i = 0; i < ncl; i++) {
    if (keep != NULL && !keep[i]) {
      continue;
    }
    if (!vpp_add_input(v, cls[i], (u32)i, role[i], cand != NULL ? cand[i] : 0u)) {
      return 0u;
    }
  }
  v->num_next = (u32)ncl + 1u;
  return 1u;
}

// The units of the clauses order[0 .. n_order). A clause of a formula is
// numbered as clausification reaches it, after every parsed clause
// (fresh[i]); a cnf input keeps its number.
static u8 vpp_add_ordered(Vpp *v, FolClause **cls, const u8 *role, const u8 *cand,
                          const u8 *fresh, const u32 *order, int n_order, int ncl) {
  if (!vpp_reserve(v, (u32)n_order + 1u)) {
    return 0u;
  }
  v->num_next = (u32)ncl + 1u;
  for (int k = 0; k < n_order; k++) {
    u32 i = order[k];
    if (!vpp_add_input(v, cls[i], i, role[i], cand[i])) {
      return 0u;
    }
    if (fresh[i]) {
      v->u[v->n - 1u].num = v->num_next++;
    }
  }
  return 1u;
}

// As vpp_build over the clauses order[0 .. n_order) of the input alone.
static u8 vpp_build_ordered(Vpp *v, FolClause **cls, const u8 *role, const u8 *cand,
                            const u8 *fresh, const u32 *order, int n_order, int ncl,
                            const VppHooks *hooks) {
  memset(v, 0, sizeof *v);
  v->hooks = *hooks;
  vpp_number_start(v);
  for (int i = 0; i < ncl; i++) {
    vpp_number_clause(v, cls[i]);
  }
  return vpp_add_ordered(v, cls, role, cand, fresh, order, n_order, ncl);
}

// Every equation in Vampire's side order, terms a step left unnumbered first.
static void vpp_seat_sides(Vpp *v) {
  for (u32 i = 0u; i < v->n; i++) {
    vpp_number_clause(v, v->u[i].c);
  }
  for (u32 i = 0u; i < v->n; i++) {
    vpp_seat_clause(v, v->u[i].c);
  }
  v->seated = 1u;
}

// Preprocess::preprocess's steps on a clause set, in its order.
// Clause numbers and original source positions travel with the unit.
static void vpp_shuffle(Vpp *v, u32 *state) {
  for (u32 n = v->n; n > 1u; n--) {
    u32 j = cnf_shuffle_pick(state, n);
    VppUnit t = v->u[j];
    v->u[j] = v->u[n - 1u];
    v->u[n - 1u] = t;
  }
}

static u8 vpp_run(Vpp *v, const VppCfg *cfg) {
  u8 ok = 1u;
  if (ok && cfg->ss != 0u) {
    ok = vpp_sine(v, cfg);
  }
  u8 erd = (u8)(ok && cfg->erd && vpp_erd_any(v));
  if (ok && cfg->updr) {
    ok = vpp_updr(v);
  }
  if (ok && cfg->fde == 1u) {
    ok = vpp_fde_all(v);
  }
  if (ok && cfg->fde == 2u) {
    ok = vpp_fde_unused(v);
  }
  if (ok && cfg->ins > 0u) {
    ok = vpp_ins(v, cfg->ins);
  }
  if (ok && erd) {
    ok = vpp_erd(v);
  }
  if (ok && cfg->gsp) {
    ok = vpp_gsp(v);
  }
  if (ok && cfg->tgt != 0u) {
    ok = vpp_tgt(v, cfg->tgt == 1u);
  }
  if (ok && cfg->bce) {
    ok = vpp_bce(v);
  }
  return ok;
}

static int vpp_num_cmp(const void *a, const void *b) {
  u32 x = ((const VppUnit *)a)->num, y = ((const VppUnit *)b)->num;
  return x < y ? -1 : x > y;
}

// The units in Vampire's clause number order, the order its passive
// container breaks ties in.
static void vpp_sort_by_number(Vpp *v) {
  qsort(v->u, v->n, sizeof(VppUnit), vpp_num_cmp);
}

// The units' entry into saturation (vpp_entry) and the order the engine
// takes them in.  SaturationAlgorithm::init
// adds the input clauses in list order (Saturation/SaturationAlgorithm.cpp:
// 698-713); one that vpp_in_sos names is activated at once (addInputClause,
// lines 594-611), the other clauses reach the passive container, whose
// ties go by clause number.  So the active ones come first in list order,
// then the rest by number.
static u8 vpp_order_for_engine(Vpp *v, u8 sos) {
  if (!vpp_entry(v, sos)) {
    return 0u;
  }
  if (!sos) {
    vpp_sort_by_number(v);
    return 1u;
  }
  VppUnit *rest = (VppUnit *)malloc(sizeof(VppUnit) * (v->n + 1u));
  if (rest == NULL) {
    return 0u;
  }
  u32 na = 0u, nr = 0u;
  for (u32 i = 0; i < v->n; i++) {
    if (vpp_in_sos(&v->u[i], sos)) {
      v->u[na++] = v->u[i];
    } else {
      rest[nr++] = v->u[i];
    }
  }
  qsort(rest, nr, sizeof(VppUnit), vpp_num_cmp);
  memcpy(v->u + na, rest, sizeof(VppUnit) * nr);
  free(rest);
  return 1u;
}

static u8 vpp_active(const VppCfg *cfg) {
  return cfg->ss != 0u || cfg->updr || cfg->fde != 0u || cfg->ins > 0u || cfg->erd || cfg->gsp ||
         cfg->tgt != 0u;
}

// One "[TP] final: N. <clause> {goal:G}" line per clause the engine
// receives, in the layout of Vampire's --show_preprocessing "[PP] final:"
// lines (THVM_FOL_TRACE_GIVEN; tools/vampire_align/align.py --input).
static void vpp_trace_final(const FolClause *c, u32 num, u8 role, int age, int sine) {
  if (g_cnf_trace_given < 0) {
    const char *e = getenv("THVM_FOL_TRACE_GIVEN");
    g_cnf_trace_given = (e != NULL && e[0] != '\0' && e[0] != '0') ? 1 : 0;
  }
  if (!g_cnf_trace_given) {
    return;
  }
  fprintf(stderr, "[TP] final: %u. ", num);
  if (c->n_lits == 0u) {
    fputs("$false", stderr);
  }
  for (u32 i = 0; i < c->n_lits; i++) {
    fputs(i > 0u ? " | " : "", stderr);
    cnf_trace_lit(c->lits[i], stderr);
  }
  fprintf(stderr, " {goal:%u", role == VPP_GOAL ? 1u : 0u);
  if (age >= 0) {
    fprintf(stderr, ",age:%d", age);
  }
  if (sine >= 0) {
    fprintf(stderr, ",sine:%d", sine);
  }
  fputs("}\n", stderr);
}
