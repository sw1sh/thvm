// Instantiation-based reasoning for effectively propositional clause sets
// (no function symbol of positive arity, so the Herbrand universe is the
// finite set of constants): Inst-Gen after Ganzinger and Korovin, "New
// Directions in Instantiation-Based Theorem Proving" (LICS 2003), and
// Korovin, "iProver - an instantiation-based theorem prover for
// first-order logic" (IJCAR 2008).
//
// The clause set S starts as the input clauses.  Every clause enters the
// CDCL solver (src/cdcl/) as its ground abstraction, each variable mapped
// to one constant `bot` that no input mentions.  While the abstraction is
// satisfiable, each clause selects a literal true in the model; two
// selected literals of opposite sign whose atoms unify (renamed apart)
// add their clauses' instances under the unifier to S.  An unsatisfiable
// abstraction refutes S, hence the input: every member of S is an
// instance of an input clause.  A round that adds no instance saturates
// S.  When the full grounding over the constants fits the budget, S is
// that grounding instead, and a satisfiable solve is a Herbrand model.
//
// The full grounding instantiates a clause only where its negative
// literals on a fact predicate (one whose positive occurrences are all
// ground units) hold: elsewhere the clause is true in the least
// interpretation of the predicate, which any model of the rest extends to.
// Under equality the facts grow with the model's classes: an atom over the
// classes of a true fact atom is a fact too.
//
// Equality between constants is axiomatized, lazily: reflexivity, then
// transitivity and one substitution clause per predicate argument only
// when they are needed.  A full grounding repairs each model the solver
// returns by adding the ground instances it violates (model-guided, so
// the n^3 instances of transitivity over n constants are never all
// made); Inst-Gen adds the axioms when S saturates without them.  An
// equation and its mirror are one atom of the abstraction (as in the
// proof checker's propositional route), so symmetry needs no clause, and
// unification tries both orientations of an equation.
//
// The refutation is an unsatisfiable core of the abstraction (a solve
// under one selector per clause).  A model is the caller's to check
// (tools/atp_cli/epr.c evaluates the problem's formulas over the
// constants, quotiented by the model's equations).

// Each variable of a full grounding takes the constants of its inferred sort
// (src/fol/instgen_ranges.c).

// With FolIgOpts.terms the clauses may hold function terms, grounded over
// those terms alone (src/fol/instgen_terms.c).

#define IG_VAR   0x80000000u
#define IG_NONE  0xFFFFFFFFu
#define IG_PEQ   0u            // the equality predicate
#define IG_PTRUE 1u            // $true; $false is its negation

enum { FOL_IG_UNKNOWN = 0, FOL_IG_UNSAT = 1, FOL_IG_SAT = 2 };

typedef struct {
  int  (*poll)(void *);        // nonzero stops the run (unknown)
  void  *poll_arg;
  u32    lab_true, lab_false;  // labels of the $true / $false atoms
  double ground_lits;          // full grounding up to this many literals
  double lit_budget;           // literals of S before giving up
  u8     no_instgen;           // full grounding or nothing
  u8     no_ground;            // Inst-Gen or nothing
  const Term *terms;           // the ground terms to instantiate with, or NULL
  u32    nterms;
} FolIgOpts;

typedef struct {
  u32 lab;
  u32 arity;
} IgPred;

typedef struct {
  const FolClause *fc;         // the input clause, or an axiom's
  u32              nlits, nargs, nvars;
  u64              lit;        // offset in tl: pred << 1 | neg per literal
  u64              arg;        // offset in ta: the arguments in order
  u64              lo;         // offset in tlo: each literal's first argument
  u32              src;        // input index, or IG_NONE for an axiom
  u32              def, ndef;  // derived variables (src/fol/instgen_terms.c)
  u32              name;       // offset of the variables' names there
  u32              vs;         // offset in vsort: the variables' sorts
} IgTmpl;

typedef struct {
  u32 t;
  u32 nv;
  u64 arg;                     // offset in arg: tm[t].nargs words
  u64 gl;                      // offset in gl: literal at bot, IG_NONE: constant
  u32 sel;                     // selected literal, IG_NONE when none
  u32 gen;                     // selection generation
  u32 hash;
  u32 done;                    // the round that paired it
  u8  taut;                    // the abstraction holds outright
} IgCl;

typedef struct {
  u32 *d;
  u32  n, cap;
} IgVec;

typedef struct FolIg {
  FolIgOpts  o;
  struct IgTerms_ *terms;
  IgPred    *pred;
  u32        npred, pred_cap;
  u32       *ph;               // (label, arity) -> pred + 1
  u32        ph_cap;
  u32       *clab;             // constant -> label; bot has none
  u32        nconst, const_cap;
  u32       *ch;               // label -> constant + 1
  u32        ch_cap;
  u32        bot;
  u8         has_eq;
  u8         eq_lazy;          // transitivity and substitution not in S yet
  u32        ntm_in;           // input templates; the equality axioms follow
  u32        ax_refl, ax_trans;
  u32       *ax_sub;           // pred -> its first substitution template
  u8        *pfact;            // pred: positive occurrences all ground units
  double    *pnfact;           // pred: its ground unit clauses
  IgVec     *pfacts;           // pred: the atoms of its facts
  IgVec     *pguard;           // pred: (template, literal) of its guards
  u8        *afact;            // atom: a fact
  u32        afact_cap;
  u32       *dom;              // the constants but bot (bot alone if none)
  u32        ndom;
  u32        nsort;            // sorts of places and variables, 0: every range is dom
  u32       *range, *rangeo;   // the constants of each sort, and where they start
  u32       *vsort;            // variable of an input template -> sort
  u32       *place, *psort;    // pred -> its first place; place -> sort
  IgTmpl    *tm;
  u32        ntm, tm_cap;
  u32       *tl;
  u64        tl_n, tl_cap;
  u32       *ta;
  u64        ta_n, ta_cap;
  u32       *tlo;
  u64        tlo_n, tlo_cap;
  IgCl      *cl;
  u32        ncl, cl_cap;
  u32       *arg;
  u64        arg_n, arg_cap;
  u32       *gl;
  u64        gl_n, gl_cap;
  u32       *vh;               // variant table: clause + 1
  u32        vh_cap;
  u32       *ak;               // atom keys: pred, then the arguments
  u64        ak_n, ak_cap;
  u64       *aoff;
  u32       *ahv;
  u32        natoms, aoff_cap;
  u32       *ah;               // atom table: atom + 1
  u32        ah_cap;
  Cdcl      *sat;
  u32        nmodel;           // atoms the last model assigns
  u32        solves, simps;    // solves; those the preprocessing took over
  IgVec     *pidx;             // (pred, sign) -> clause, gen pairs
  IgVec     *occ;              // atom -> clauses selecting it
  u32        occ_cap, occ_n;
  signed char *mod;            // the model selections read: -1 unassigned
  u32        mod_cap, nmod;
  signed char *prev;           // mod as the selections last saw it
  u32        prev_cap, prev_n;
  u32        nsel;             // clauses that have selected a literal
  u32       *uf, *uc, *um;     // unification scratch
  u32        uf_cap;
  u32       *kb;               // key scratch
  u32        kb_cap;
  u64       *seen;             // fingerprints of the pairs unified, the instances made
  u32        seen_cap, seen_n;
  CdclLit   *lb;               // clause scratch
  u32        lb_cap;
  double     lits;             // literals of S
  int        status;
  const char *why;
  u8         full;             // S is the full grounding
  u8         over;             // the budget dropped an instance
  u32       *core;
  u32        ncore;
  u32        rounds;
} FolIg;

static int ig_grow(void **p, u64 *cap, u64 need, size_t sz) {
  if (need <= *cap) {
    return 1;
  }
  u64 ncap = (*cap == 0u) ? 64u : *cap;
  while (ncap < need) {
    ncap *= 2u;
  }
  void *np = realloc(*p, (size_t)ncap * sz);
  if (np == NULL) {
    return 0;
  }
  *p   = np;
  *cap = ncap;
  return 1;
}

static int ig_grow32(void **p, u32 *cap, u64 need, size_t sz) {
  u64 c = *cap;
  if (need > 0xFFFFFFFEull || !ig_grow(p, &c, need, sz)) {
    return 0;
  }
  *cap = (u32)c;
  return 1;
}

static int ig_vpush(IgVec *v, u32 x) {
  if (!ig_grow32((void **)&v->d, &v->cap, (u64)v->n + 1u, sizeof(u32))) {
    return 0;
  }
  v->d[v->n++] = x;
  return 1;
}

static u32 ig_hash(const u32 *k, u32 n) {
  u64 h = 0xcbf29ce484222325ull ^ n;
  for (u32 i = 0; i < n; i++) {
    h = (h ^ k[i]) * 0x100000001b3ull;
  }
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 33;
  return (u32)h;
}

static int ig_fail(FolIg *g, const char *why) {
  if (g->why == NULL) {
    g->why = why;
  }
  return 0;
}

// --- symbols -------------------------------------------------------------

// Open addressing over ids + 1; keyof(id) is the id's 2-word key.
static u32 ig_sym_find(const u32 *tab, u32 cap, const u32 *k, u32 kn,
                       const FolIg *g, int pred) {
  if (cap == 0u) {
    return IG_NONE;
  }
  for (u32 s = ig_hash(k, kn) & (cap - 1u);; s = (s + 1u) & (cap - 1u)) {
    u32 x = tab[s];
    if (x == 0u) {
      return IG_NONE;
    }
    x--;
    if (pred ? (g->pred[x].lab == k[0] && g->pred[x].arity == k[1]) : g->clab[x] == k[0]) {
      return x;
    }
  }
}

static int ig_sym_insert(u32 **tab, u32 *cap, u32 n, const FolIg *g, int pred) {
  if (2u * ((u64)n + 1u) > *cap) {
    u32  ncap = (*cap == 0u) ? 256u : 2u * *cap;
    u32 *nt   = (u32 *)calloc(ncap, sizeof(u32));
    if (nt == NULL) {
      return 0;
    }
    for (u32 x = 0; x <= n; x++) {
      if (!pred && x == g->bot) {
        continue;
      }
      u32 k[2] = { pred ? g->pred[x].lab : g->clab[x], pred ? g->pred[x].arity : 0u };
      for (u32 s = ig_hash(k, pred ? 2u : 1u) & (ncap - 1u);; s = (s + 1u) & (ncap - 1u)) {
        if (nt[s] == 0u) {
          nt[s] = x + 1u;
          break;
        }
      }
    }
    free(*tab);
    *tab = nt;
    *cap = ncap;
    return 1;
  }
  u32 k[2] = { pred ? g->pred[n].lab : g->clab[n], pred ? g->pred[n].arity : 0u };
  for (u32 s = ig_hash(k, pred ? 2u : 1u) & (*cap - 1u);; s = (s + 1u) & (*cap - 1u)) {
    if ((*tab)[s] == 0u) {
      (*tab)[s] = n + 1u;
      return 1;
    }
  }
}

static u32 ig_pred(FolIg *g, u32 lab, u32 arity) {
  u32 k[2] = { lab, arity };
  u32 p = ig_sym_find(g->ph, g->ph_cap, k, 2u, g, 1);
  if (p != IG_NONE) {
    return p;
  }
  if (!ig_grow32((void **)&g->pred, &g->pred_cap, (u64)g->npred + 1u, sizeof(IgPred))) {
    return IG_NONE;
  }
  g->pred[g->npred] = (IgPred){ lab, arity };
  if (!ig_sym_insert(&g->ph, &g->ph_cap, g->npred, g, 1)) {
    return IG_NONE;
  }
  return g->npred++;
}

static u32 ig_const(FolIg *g, u32 lab) {
  u32 c = ig_sym_find(g->ch, g->ch_cap, &lab, 1u, g, 0);
  if (c != IG_NONE) {
    return c;
  }
  if (!ig_grow32((void **)&g->clab, &g->const_cap, (u64)g->nconst + 1u, sizeof(u32))) {
    return IG_NONE;
  }
  g->clab[g->nconst] = lab;
  if (!ig_sym_insert(&g->ch, &g->ch_cap, g->nconst, g, 0)) {
    return IG_NONE;
  }
  return g->nconst++;
}

// --- atoms ---------------------------------------------------------------

static u32 ig_atom_len(const FolIg *g, u32 pred) {
  return 1u + g->pred[pred].arity;
}

static int ig_atom_rehash(FolIg *g, u32 cap) {
  u32 *ns = (u32 *)calloc(cap, sizeof(u32));
  if (ns == NULL) {
    return 0;
  }
  for (u32 a = 0; a < g->natoms; a++) {
    for (u32 h = g->ahv[a] & (cap - 1u);; h = (h + 1u) & (cap - 1u)) {
      if (ns[h] == 0u) {
        ns[h] = a + 1u;
        break;
      }
    }
  }
  free(g->ah);
  g->ah     = ns;
  g->ah_cap = cap;
  return 1;
}

// The atom of key k (pred, arguments), created with its SAT variable when
// new; IG_NONE when memory runs out.
static u32 ig_atom(FolIg *g, const u32 *k, int create) {
  u32 n = ig_atom_len(g, k[0]);
  u32 h = ig_hash(k, n);
  if (g->ah_cap != 0u) {
    for (u32 s = h & (g->ah_cap - 1u);; s = (s + 1u) & (g->ah_cap - 1u)) {
      u32 a = g->ah[s];
      if (a == 0u) {
        break;
      }
      a--;
      if (g->ahv[a] == h && memcmp(g->ak + g->aoff[a], k, n * sizeof(u32)) == 0) {
        return a;
      }
    }
  }
  if (!create) {
    return IG_NONE;
  }
  if (2u * ((u64)g->natoms + 1u) > g->ah_cap &&
      !ig_atom_rehash(g, g->ah_cap == 0u ? 1024u : 2u * g->ah_cap)) {
    return IG_NONE;
  }
  u32 cap = g->aoff_cap;
  if (!ig_grow((void **)&g->ak, &g->ak_cap, g->ak_n + n, sizeof(u32)) ||
      !ig_grow32((void **)&g->aoff, &g->aoff_cap, (u64)g->natoms + 1u, sizeof(u64)) ||
      !ig_grow32((void **)&g->ahv, &cap, (u64)g->natoms + 1u, sizeof(u32))) {
    return IG_NONE;
  }
  if (cdcl_new_var(g->sat) == CDCL_NONE) {
    return IG_NONE;
  }
  u32 a = g->natoms++;
  memcpy(g->ak + g->ak_n, k, n * sizeof(u32));
  g->aoff[a] = g->ak_n;
  g->ahv[a]  = h;
  g->ak_n += n;
  for (u32 s = h & (g->ah_cap - 1u);; s = (s + 1u) & (g->ah_cap - 1u)) {
    if (g->ah[s] == 0u) {
      g->ah[s] = a + 1u;
      break;
    }
  }
  return a;
}

// The key of the literal of predicate pred at args[off..], its variables
// at bot; an equation's arguments are ordered.
static u32 *ig_key(FolIg *g, const u32 *args, u64 off, u32 pred) {
  u32 ar = g->pred[pred].arity;
  if (!ig_grow32((void **)&g->kb, &g->kb_cap, (u64)ar + 1u, sizeof(u32))) {
    return NULL;
  }
  g->kb[0] = pred;
  for (u32 j = 0; j < ar; j++) {
    u32 x = args[off + j];
    if (x & IG_VAR) {
      x = g->bot;
    }
    g->kb[1u + j] = x;
  }
  if (pred == IG_PEQ && g->kb[1] > g->kb[2]) {
    u32 x    = g->kb[1];
    g->kb[1] = g->kb[2];
    g->kb[2] = x;
  }
  return g->kb;
}

// --- clauses -------------------------------------------------------------

static const u32 *ig_cargs(const FolIg *g, u32 c) {
  return g->arg + g->cl[c].arg;
}

static int ig_variant_eq(const FolIg *g, u32 c, u32 t, const u32 *args) {
  return g->cl[c].t == t &&
         memcmp(ig_cargs(g, c), args, (size_t)g->tm[t].nargs * sizeof(u32)) == 0;
}

static int ig_variant_rehash(FolIg *g, u32 cap) {
  u32 *ns = (u32 *)calloc(cap, sizeof(u32));
  if (ns == NULL) {
    return 0;
  }
  for (u32 c = 0; c < g->ncl; c++) {
    for (u32 h = g->cl[c].hash & (cap - 1u);; h = (h + 1u) & (cap - 1u)) {
      if (ns[h] == 0u) {
        ns[h] = c + 1u;
        break;
      }
    }
  }
  free(g->vh);
  g->vh     = ns;
  g->vh_cap = cap;
  return 1;
}

// Is the clause (t, args) a tautology: a literal and its complement, or
// $true?  Arguments in canonical variable numbering compare directly.
static int ig_tautology(const FolIg *g, u32 t, const u32 *args) {
  const IgTmpl *tm = &g->tm[t];
  const u32    *hd = g->tl + tm->lit;
  u64 oi = 0;
  for (u32 i = 0; i < tm->nlits; i++) {
    u32 pi = hd[i] >> 1;
    u32 ai = g->pred[pi].arity;
    if (pi == IG_PTRUE && (hd[i] & 1u) == 0u) {
      return 1;
    }
    u64 oj = oi + ai;
    for (u32 j = i + 1u; j < tm->nlits; j++) {
      u32 pj = hd[j] >> 1;
      u32 aj = g->pred[pj].arity;
      if (pj == pi && ((hd[i] ^ hd[j]) & 1u) != 0u) {
        int same = memcmp(args + oi, args + oj, ai * sizeof(u32)) == 0;
        if (!same && pi == IG_PEQ) {
          same = args[oi] == args[oj + 1u] && args[oi + 1u] == args[oj];
        }
        if (same) {
          return 1;
        }
      }
      oj += aj;
    }
    oi += ai;
  }
  return 0;
}

// Add the clause (t, args) with nv variables (numbered in order of first
// occurrence) unless it is a tautology or (chk) a variant of a member
// added with chk: its abstraction enters the solver.  The new clause, or
// IG_NONE; *err set when memory or the budget ran out.
static u32 ig_add(FolIg *g, u32 t, const u32 *args, u32 nv, int *err, int chk) {
  const IgTmpl *tm = &g->tm[t];
  u32 h = ig_hash(args, tm->nargs) ^ (t * 0x9e3779b9u);
  if (chk && g->vh_cap != 0u) {
    for (u32 s = h & (g->vh_cap - 1u);; s = (s + 1u) & (g->vh_cap - 1u)) {
      u32 c = g->vh[s];
      if (c == 0u) {
        break;
      }
      if (g->cl[c - 1u].hash == h && ig_variant_eq(g, c - 1u, t, args)) {
        return IG_NONE;
      }
    }
  }
  if (ig_tautology(g, t, args)) {
    return IG_NONE;
  }
  if (g->lits + tm->nlits > g->o.lit_budget) {
    g->over = 1u;
    *err    = 1;
    return IG_NONE;
  }
  if (chk && 2u * ((u64)g->ncl + 1u) > g->vh_cap) {
    u32 cap = (g->vh_cap == 0u) ? 1024u : g->vh_cap;
    while (cap < 2u * ((u64)g->ncl + 1u)) {
      cap *= 2u;
    }
    if (!ig_variant_rehash(g, cap)) {
      *err = 1;
      return IG_NONE;
    }
  }
  if (!ig_grow32((void **)&g->cl, &g->cl_cap, (u64)g->ncl + 1u, sizeof(IgCl)) ||
      !ig_grow((void **)&g->arg, &g->arg_cap, g->arg_n + tm->nargs, sizeof(u32)) ||
      !ig_grow((void **)&g->gl, &g->gl_cap, g->gl_n + tm->nlits, sizeof(u32)) ||
      !ig_grow32((void **)&g->lb, &g->lb_cap, (u64)tm->nlits + 1u, sizeof(CdclLit))) {
    *err = 1;
    return IG_NONE;
  }
  u32 c = g->ncl;
  IgCl *cl = &g->cl[c];
  cl->t    = t;
  cl->nv   = nv;
  cl->arg  = g->arg_n;
  cl->gl   = g->gl_n;
  cl->sel  = IG_NONE;
  cl->gen  = 0u;
  cl->hash = h;
  cl->done = 0u;
  cl->taut = 0u;
  memcpy(g->arg + g->arg_n, args, (size_t)tm->nargs * sizeof(u32));
  g->arg_n += tm->nargs;
  const u32 *hd = g->tl + tm->lit;
  u32 *gl = g->gl + g->gl_n;
  u32  n  = 0u;
  u64  off = 0;
  for (u32 i = 0; i < tm->nlits; i++) {
    u32 p = hd[i] >> 1;
    u32 neg = hd[i] & 1u;
    if (p == IG_PTRUE) {
      gl[i] = IG_NONE;
      continue;
    }
    u32 *k = ig_key(g, g->arg + cl->arg, off, p);
    u32  a = (k != NULL) ? ig_atom(g, k, 1) : IG_NONE;
    if (a == IG_NONE) {
      *err = 1;
      return IG_NONE;
    }
    CdclLit l = cdcl_lit(a, (int)neg);
    gl[i] = l;
    int dup = 0;
    for (u32 j = 0; j < n; j++) {
      if (g->lb[j] == l) {
        dup = 1;
      } else if (g->lb[j] == (l ^ 1u)) {
        cl->taut = 1u;
      }
    }
    if (!dup) {
      g->lb[n++] = l;
    }
    off += g->pred[p].arity;
  }
  g->gl_n += tm->nlits;
  g->ncl++;
  g->lits += tm->nlits;
  for (u32 s = h & (g->vh_cap - 1u); chk; s = (s + 1u) & (g->vh_cap - 1u)) {
    if (g->vh[s] == 0u) {
      g->vh[s] = c + 1u;
      break;
    }
  }
  if (!cl->taut) {
    cdcl_add_clause(g->sat, g->lb, n);
    if (g->sat->oom) {
      *err = 1;
    }
  }
  return c;
}

// The instances of one template, built literal by literal.
typedef struct {
  u32  t;
  u32 *gl;                     // its guard literals
  u32  ng;
  u32  fix_lit, fix_atom;      // guard literal fix_lit takes fix_atom alone
  int  chk;
  u32 *asg;                    // variable -> constant, IG_NONE unbound
  u32 *bound;                  // the bindings to undo
  u32  nb;
  u32 *fv, *fx;                // the variables no guard binds
  u32 *args;
  u32  tick;
  u32  added;
  int  err;
} IgJoin;

#include "instgen_terms.c"
#include "instgen_ranges.c"

// --- templates -----------------------------------------------------------

static u32 ig_tmpl_new(FolIg *g, const FolClause *fc, u32 src) {
  if (!ig_grow32((void **)&g->tm, &g->tm_cap, (u64)g->ntm + 1u, sizeof(IgTmpl))) {
    return IG_NONE;
  }
  IgTmpl *t = &g->tm[g->ntm];
  memset(t, 0, sizeof *t);
  t->fc  = fc;
  t->src = src;
  t->lit = g->tl_n;
  t->arg = g->ta_n;
  t->lo  = g->tlo_n;
  t->def  = g->terms != NULL ? g->terms->ndef : 0u;
  t->name = g->terms != NULL ? g->terms->nname : 0u;
  return g->ntm++;
}

// The literals of fc into template t; 0 when a literal is outside the
// fragment (a function term, a variable as an atom).
static int ig_tmpl_read(FolIg *g, u32 t, const FolClause *fc, u32 *vext, u32 *nvext) {
  *nvext = 0u;
  for (u32 i = 0; i < fc->n_lits; i++) {
    Term a   = fc->lits[i].atom;
    u32  neg = fc->lits[i].sign ? 1u : 0u;
    if (term_tag(a) != TAG_CTR) {
      return ig_fail(g, "an atom that is not an application");
    }
    u32 lab = term_ext(a);
    u32 ar  = term_ctr_n(a);
    u32 p;
    if (ar == 0u && (lab == g->o.lab_true || lab == g->o.lab_false)) {
      p   = IG_PTRUE;
      neg = neg ^ (lab == g->o.lab_false ? 1u : 0u);
    } else if (ar == 2u && fol_atom_is_eq(a)) {
      p = IG_PEQ;
      g->has_eq = 1u;
    } else {
      p = ig_pred(g, lab, ar);
    }
    if (p == IG_NONE ||
        !ig_grow((void **)&g->tl, &g->tl_cap, g->tl_n + 1u, sizeof(u32)) ||
        !ig_grow((void **)&g->tlo, &g->tlo_cap, g->tlo_n + 1u, sizeof(u32)) ||
        !ig_grow((void **)&g->ta, &g->ta_cap, g->ta_n + ar, sizeof(u32))) {
      return ig_fail(g, "out of memory");
    }
    g->tl[g->tl_n++]   = p << 1 | neg;
    g->tlo[g->tlo_n++] = g->tm[t].nargs;
    for (u32 j = 0; j < ar; j++) {
      Term x = term_ctr_at(a, j);
      u32  v;
      if (g->terms != NULL) {
        v = ig_term_word(g, t, x, vext, nvext);
        if (v == IG_NONE) {
          return ig_fail(g, "a term outside the fragment");
        }
      } else if (term_tag(x) == TAG_FVR) {
        u32 e = term_ext(x);
        v = IG_NONE;
        for (u32 k = 0; k < *nvext; k++) {
          if (vext[k] == e) {
            v = k;
            break;
          }
        }
        if (v == IG_NONE) {
          if (*nvext >= IG_VAR - 1u) {
            return ig_fail(g, "too many variables");
          }
          vext[*nvext] = e;
          v = (*nvext)++;
        }
        v |= IG_VAR;
      } else if (term_tag(x) == TAG_CTR && term_ctr_n(x) == 0u) {
        v = ig_const(g, term_ext(x));
        if (v == IG_NONE) {
          return ig_fail(g, "out of memory");
        }
      } else {
        return ig_fail(g, "a function term");
      }
      g->ta[g->ta_n++] = v;
    }
    g->tm[t].nargs += ar;
  }
  g->tm[t].nlits = fc->n_lits;
  g->tm[t].nvars = *nvext;
  return g->terms == NULL || ig_terms_close(g, t, vext);
}

// The template read back out: its clause has no instance over the terms.
static void ig_tmpl_drop(FolIg *g) {
  const IgTmpl *tm = &g->tm[--g->ntm];
  g->tl_n  = tm->lit;
  g->ta_n  = tm->arg;
  g->tlo_n = tm->lo;
  g->why   = NULL;
  g->terms->ndef    = tm->def;
  g->terms->nname   = tm->name;
  g->terms->outside = 0u;
}

static Term ig_var(u32 i) {
  return term_new_fvr(i);
}

// An axiom clause of n literals: (lab, sign, args) given by the caller.
static FolClause *ig_axiom_clause(u32 n) {
  FolClause *c = (FolClause *)calloc(1, sizeof(FolClause));
  FolLit    *l = (FolLit *)calloc(n, sizeof(FolLit));
  if (c == NULL || l == NULL) {
    free(c);
    free(l);
    return NULL;
  }
  c->lits   = l;
  c->n_lits = n;
  return c;
}

// Reflexivity, transitivity, and substitution into each argument of each
// predicate: x != y | ~p(.., x, ..) | p(.., y, ..).
static int ig_axioms(FolIg *g, u32 eq_lab) {
  u32 vext[64];
  u32 nv;
  FolClause *refl = ig_axiom_clause(1u);
  FolClause *tr   = ig_axiom_clause(3u);
  if (refl == NULL || tr == NULL) {
    return ig_fail(g, "out of memory");
  }
  Term xx[2] = { ig_var(0), ig_var(0) };
  refl->lits[0] = (FolLit){ term_new_ctr(eq_lab, xx, 2u), 0u };
  Term xy[2] = { ig_var(0), ig_var(1) };
  Term yz[2] = { ig_var(1), ig_var(2) };
  Term xz[2] = { ig_var(0), ig_var(2) };
  tr->lits[0] = (FolLit){ term_new_ctr(eq_lab, xy, 2u), 1u };
  tr->lits[1] = (FolLit){ term_new_ctr(eq_lab, yz, 2u), 1u };
  tr->lits[2] = (FolLit){ term_new_ctr(eq_lab, xz, 2u), 0u };
  FolClause *ax[2] = { refl, tr };
  for (u32 k = 0; k < 2u; k++) {
    u32 t = ig_tmpl_new(g, ax[k], IG_NONE);
    if (t == IG_NONE || !ig_tmpl_read(g, t, ax[k], vext, &nv)) {
      return ig_fail(g, "out of memory");
    }
  }
  g->ax_refl  = g->ntm - 2u;
  g->ax_trans = g->ntm - 1u;
  u32 np = g->npred;
  g->ax_sub = (u32 *)malloc(((size_t)np + 1u) * sizeof(u32));
  if (g->ax_sub == NULL) {
    return ig_fail(g, "out of memory");
  }
  Term *args = NULL;
  u32   acap = 0u;
  for (u32 p = 2; p < np; p++) {
    g->ax_sub[p] = g->ntm;
    u32 ar = g->pred[p].arity;
    if (!ig_grow32((void **)&args, &acap, (u64)ar + 1u, sizeof(Term))) {
      free(args);
      return ig_fail(g, "out of memory");
    }
    for (u32 i = 0; i < ar; i++) {
      FolClause *c = ig_axiom_clause(3u);
      if (c == NULL) {
        free(args);
        return ig_fail(g, "out of memory");
      }
      c->lits[0] = (FolLit){ term_new_ctr(eq_lab, xy, 2u), 1u };
      for (u32 j = 0; j < ar; j++) {
        args[j] = (j == i) ? ig_var(0) : ig_var(2u + j);
      }
      c->lits[1] = (FolLit){ term_new_ctr(g->pred[p].lab, args, ar), 1u };
      args[i] = ig_var(1);
      c->lits[2] = (FolLit){ term_new_ctr(g->pred[p].lab, args, ar), 0u };
      u32 t = ig_tmpl_new(g, c, IG_NONE);
      u32 *ve = (u32 *)malloc(((size_t)ar + 2u) * sizeof(u32));
      int ok = t != IG_NONE && ve != NULL && ig_tmpl_read(g, t, c, ve, &nv);
      free(ve);
      if (!ok) {
        free(args);
        return ig_fail(g, "out of memory");
      }
    }
  }
  free(args);
  return g->terms == NULL || ig_fun_axioms(g, eq_lab);
}

// --- selection -----------------------------------------------------------

static int ig_true(const FolIg *g, u32 l) {
  u32 v = cdcl_var(l);
  return v < g->nmod && (int)g->mod[v] == (int)((l & 1u) ^ 1u);
}

// The literal clause c selects in the current model: its previous one
// while it stays true, else the true literal with the fewest variables,
// negative first.
static u32 ig_choose(const FolIg *g, u32 c) {
  const IgCl   *cl = &g->cl[c];
  const IgTmpl *tm = &g->tm[cl->t];
  const u32    *gl = g->gl + cl->gl;
  if (cl->sel != IG_NONE && gl[cl->sel] != IG_NONE && ig_true(g, gl[cl->sel])) {
    return cl->sel;
  }
  const u32 *hd   = g->tl + tm->lit;
  const u32 *args = ig_cargs(g, c);
  u32 best = IG_NONE, bscore = IG_NONE;
  u64 off = 0;
  for (u32 i = 0; i < tm->nlits; i++) {
    u32 p  = hd[i] >> 1;
    u32 ar = g->pred[p].arity;
    if (gl[i] != IG_NONE && ig_true(g, gl[i])) {
      u32 nv = 0u;
      for (u32 j = 0; j < ar; j++) {
        nv += (args[off + j] & IG_VAR) ? 1u : 0u;
      }
      u32 score = nv * 2u + ((hd[i] & 1u) ? 0u : 1u);
      if (score < bscore) {
        bscore = score;
        best   = i;
      }
    }
    off += ar;
  }
  return best;
}

static u32 ig_lit_off(const FolIg *g, u32 t, u32 i) {
  return g->tlo[g->tm[t].lo + i];
}

// --- unification ---------------------------------------------------------

static u32 ig_find(FolIg *g, u32 x) {
  while (g->uf[x] != x) {
    g->uf[x] = g->uf[g->uf[x]];
    x = g->uf[x];
  }
  return x;
}

// Unify argument a (of side 0 when base == 0, else variables offset by
// base) with b; 0 on a clash of constants.
static int ig_unify_arg(FolIg *g, u32 a, u32 abase, u32 b, u32 bbase) {
  u32 ra = (a & IG_VAR) ? ig_find(g, (a & ~IG_VAR) + abase) : IG_NONE;
  u32 rb = (b & IG_VAR) ? ig_find(g, (b & ~IG_VAR) + bbase) : IG_NONE;
  u32 ca = (ra == IG_NONE) ? a : g->uc[ra];
  u32 cb = (rb == IG_NONE) ? b : g->uc[rb];
  if (ra != IG_NONE && rb != IG_NONE) {
    if (ra == rb) {
      return 1;
    }
    if (ca != IG_NONE && cb != IG_NONE && ca != cb) {
      return 0;
    }
    g->uf[ra] = rb;
    if (cb == IG_NONE) {
      g->uc[rb] = ca;
    }
    return 1;
  }
  if (ra == IG_NONE && rb == IG_NONE) {
    return ca == cb;
  }
  u32 r = (ra != IG_NONE) ? ra : rb;
  u32 k = (ra != IG_NONE) ? cb : ca;
  if (g->uc[r] != IG_NONE) {
    return g->uc[r] == k;
  }
  g->uc[r] = k;
  return 1;
}

// The instance of clause c (its variables offset by base) under the
// current unifier into kb, canonically numbered; its variable count, or
// IG_NONE when it is a variant of c.
static u32 ig_inst(FolIg *g, u32 c, u32 base, u32 *out) {
  const IgCl *cl   = &g->cl[c];
  const u32  *args = ig_cargs(g, c);
  u32 n = g->tm[cl->t].nargs;
  for (u32 x = 0; x < cl->nv; x++) {
    g->um[ig_find(g, x + base)] = IG_NONE;
  }
  u32 nv = 0u;
  int proper = 0;
  for (u32 j = 0; j < n; j++) {
    u32 a = args[j];
    if (!(a & IG_VAR)) {
      out[j] = a;
      continue;
    }
    u32 r = ig_find(g, (a & ~IG_VAR) + base);
    if (g->uc[r] != IG_NONE) {
      out[j] = g->uc[r];
      proper = 1;
      continue;
    }
    if (g->um[r] == IG_NONE) {
      g->um[r] = nv++;
    }
    out[j] = g->um[r] | IG_VAR;
  }
  if (!proper && nv == cl->nv) {
    return IG_NONE;
  }
  return nv;
}

#define IG_SEEN_MAX (1u << 23)

// Whether the fingerprint h (odd) was seen before, recording it.  Past
// IG_SEEN_MAX it records nothing more and reports nothing seen.
static int ig_seen(FolIg *g, u64 h) {
  if (2u * ((u64)g->seen_n + 1u) > g->seen_cap) {
    if (g->seen_cap >= IG_SEEN_MAX) {
      return 0;
    }
    u32 ncap = (g->seen_cap == 0u) ? 4096u : 2u * g->seen_cap;
    u64 *nt = (u64 *)calloc(ncap, sizeof(u64));
    if (nt == NULL) {
      return 0;
    }
    for (u32 i = 0; i < g->seen_cap; i++) {
      u64 x = g->seen[i];
      if (x != 0u) {
        u32 s = (u32)(x >> 17) & (ncap - 1u);
        while (nt[s] != 0u) {
          s = (s + 1u) & (ncap - 1u);
        }
        nt[s] = x;
      }
    }
    free(g->seen);
    g->seen     = nt;
    g->seen_cap = ncap;
  }
  for (u32 s = (u32)(h >> 17) & (g->seen_cap - 1u);; s = (s + 1u) & (g->seen_cap - 1u)) {
    if (g->seen[s] == h) {
      return 1;
    }
    if (g->seen[s] == 0u) {
      g->seen[s] = h;
      g->seen_n++;
      return 0;
    }
  }
}

static u64 ig_mix(u64 h) {
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 33;
  h *= 0xc4ceb9fe1a85ec53ull;
  h ^= h >> 33;
  return h | 1u;
}

// Whether the pair of c's literal sc and d's literal sd (d's equation
// mirrored when flip) was unified before, recording it: its instances are
// in S already.  A fingerprint collision only skips a pair, which costs
// completeness, never soundness (Inst-Gen claims no model).
static int ig_tried(FolIg *g, u32 c, u32 sc, u32 d, u32 sd, int flip) {
  if (c > d) {
    u32 t = c;
    c = d;
    d = t;
    t = sc;
    sc = sd;
    sd = t;
  }
  u64 h = (((u64)c << 32) | d) * 0x9E3779B97F4A7C15ull;
  h ^= (((u64)sc << 33) | ((u64)sd << 1) | (u64)(flip != 0)) * 0xC2B2AE3D27D4EB4Full;
  return ig_seen(g, ig_mix(h));
}

// The fingerprint of the instance of c (its variables from base on) under
// the unifier: each variable's image, a constant or its class's rank among
// c's variables.  Every variable of c occurs in it, so the image fixes the
// instance up to renaming at nv words where the instance has nargs.  0
// when the instance is c itself.
static u64 ig_inst_key(FolIg *g, u32 c, u32 base) {
  u32 nv = g->cl[c].nv;
  for (u32 x = 0; x < nv; x++) {
    g->um[ig_find(g, x + base)] = IG_NONE;
  }
  u64 h = ((u64)c + 1u) * 0x9E3779B97F4A7C15ull;
  u32 k = 0u;
  for (u32 x = 0; x < nv; x++) {
    u32 r = ig_find(g, x + base);
    u32 v = g->uc[r];
    if (v == IG_NONE) {
      if (g->um[r] == IG_NONE) {
        g->um[r] = k++;
      }
      v = g->um[r] | IG_VAR;
    }
    h = (h ^ v) * 0x100000001b3ull;
  }
  return (k == nv) ? 0u : ig_mix(h);
}

// Unify the selected literals of c and d (renamed apart, the equation of
// d mirrored when flip) and add both instances.  New clauses counted in
// *added; 0 when memory or the budget ran out.
static int ig_pair(FolIg *g, u32 c, u32 d, int flip, u32 *added) {
  const IgCl *cc = &g->cl[c];
  const IgCl *dc = &g->cl[d];
  {
    // Two different constants at one position: no unifier.
    u32 pl = g->tl[g->tm[cc->t].lit + cc->sel] >> 1;
    u32 n  = g->pred[pl].arity;
    const u32 *xa = ig_cargs(g, c) + ig_lit_off(g, cc->t, cc->sel);
    const u32 *ya = ig_cargs(g, d) + ig_lit_off(g, dc->t, dc->sel);
    for (u32 j = 0; j < n; j++) {
      u32 x = xa[j], y = ya[flip ? (n - 1u - j) : j];
      if (!((x | y) & IG_VAR) && x != y) {
        return 1;
      }
    }
    if (ig_tried(g, c, cc->sel, d, dc->sel, flip)) {
      return 1;
    }
  }
  u32 nvc = cc->nv, nvd = dc->nv;
  u32 tot = nvc + nvd;
  if (tot + 1u > g->uf_cap) {
    u32 ncap = 2u * (tot + 1u);
    free(g->uf);
    free(g->uc);
    free(g->um);
    g->uf     = (u32 *)malloc((size_t)ncap * sizeof(u32));
    g->uc     = (u32 *)malloc((size_t)ncap * sizeof(u32));
    g->um     = (u32 *)malloc((size_t)ncap * sizeof(u32));
    g->uf_cap = (g->uf != NULL && g->uc != NULL && g->um != NULL) ? ncap : 0u;
    if (g->uf_cap == 0u) {
      return 0;
    }
  }
  for (u32 x = 0; x < tot; x++) {
    g->uf[x] = x;
    g->uc[x] = IG_NONE;
  }
  u32 pc = g->tl[g->tm[cc->t].lit + cc->sel] >> 1;
  u32 ar = g->pred[pc].arity;
  const u32 *ac = ig_cargs(g, c) + ig_lit_off(g, cc->t, cc->sel);
  const u32 *ad = ig_cargs(g, d) + ig_lit_off(g, dc->t, dc->sel);
  for (u32 j = 0; j < ar; j++) {
    u32 jd = flip ? (ar - 1u - j) : j;
    if (!ig_unify_arg(g, ac[j], 0u, ad[jd], nvc)) {
      return 1;
    }
  }
  // An instance made before (clauses with many literals over a few
  // variables repeat theirs across partners) is not rebuilt.
  u64 kc = ig_inst_key(g, c, 0u);
  u64 kd = ig_inst_key(g, d, nvc);
  int newc = kc != 0u && !ig_seen(g, kc);
  int newd = kd != 0u && !ig_seen(g, kd);
  if (!newc && !newd) {
    return 1;
  }
  u32 tc = cc->t, td = dc->t;
  u32 nc = g->tm[tc].nargs, nd = g->tm[td].nargs;
  if (!ig_grow32((void **)&g->kb, &g->kb_cap, (u64)nc + nd + 2u, sizeof(u32))) {
    return 0;
  }
  u32 *ic = g->kb;
  u32 *id = g->kb + nc + 1u;
  u32 vc = newc ? ig_inst(g, c, 0u, ic) : IG_NONE;
  u32 vd = newd ? ig_inst(g, d, nvc, id) : IG_NONE;
  // ig_add may move kb: copy the instances out first.
  u32 *buf = (u32 *)malloc(((size_t)nc + nd + 2u) * sizeof(u32));
  if (buf == NULL) {
    return 0;
  }
  memcpy(buf, ic, (size_t)(nc + nd + 1u) * sizeof(u32));
  int err = 0;
  if (vc != IG_NONE && ig_add(g, tc, buf, vc, &err, 1) != IG_NONE) {
    (*added)++;
  }
  if (!err && vd != IG_NONE && ig_add(g, td, buf + nc + 1u, vd, &err, 1) != IG_NONE) {
    (*added)++;
  }
  free(buf);
  return !err;
}

// --- the loop ------------------------------------------------------------

static int ig_late(FolIg *g) {
  return g->o.poll != NULL && g->o.poll(g->o.poll_arg);
}

// The solver's model, after a satisfiable solve, as the one selections
// read.
static int ig_mod_sync(FolIg *g) {
  u32 nv = g->sat->nvars;
  if (!ig_grow32((void **)&g->mod, &g->mod_cap, (u64)nv + 1u, 1u)) {
    return 0;
  }
  memcpy(g->mod, g->sat->model, nv);
  g->nmod = nv;
  return 1;
}

// Extend the model over the atoms made since the solve so that every
// clause from `from` on has a true literal; 0 when one has none (the
// solver must look again).  The other clauses keep their values: their
// atoms are all assigned.
static int ig_extend(FolIg *g, u32 from) {
  u32 nv = g->sat->nvars;
  if (nv > g->nmod) {
    if (!ig_grow32((void **)&g->mod, &g->mod_cap, (u64)nv + 1u, 1u)) {
      return 0;
    }
    memset(g->mod + g->nmod, -1, nv - g->nmod);
    g->nmod = nv;
  }
  for (u32 c = from; c < g->ncl; c++) {
    const IgCl *cl  = &g->cl[c];
    const u32  *gl  = g->gl + cl->gl;
    u32         n   = g->tm[cl->t].nlits;
    u32         lit = IG_NONE;
    int         sat = 0;
    for (u32 i = 0; i < n && !sat; i++) {
      if (gl[i] == IG_NONE) {
        continue;
      }
      if (g->mod[cdcl_var(gl[i])] < 0) {
        lit = (lit == IG_NONE) ? gl[i] : lit;
        continue;
      }
      sat = ig_true(g, gl[i]);
    }
    if (sat) {
      continue;
    }
    if (lit == IG_NONE) {
      return 0;
    }
    g->mod[cdcl_var(lit)] = (signed char)((lit & 1u) ^ 1u);
  }
  return 1;
}

// Clauses whose selected literal the model has made false choose again:
// pushed on dirty.
static int ig_unselect(FolIg *g, IgVec *dirty) {
  for (u32 a = 0; a < g->prev_n; a++) {
    if (g->prev[a] == g->mod[a]) {
      continue;
    }
    g->prev[a] = g->mod[a];
    IgVec *o = &g->occ[a];
    u32 keep = 0u;
    for (u32 k = 0; k < o->n; k++) {
      u32 c = o->d[k];
      const IgCl *cl = &g->cl[c];
      if (cl->sel == IG_NONE || cdcl_var(g->gl[cl->gl + cl->sel]) != a) {
        continue;
      }
      if (ig_true(g, g->gl[cl->gl + cl->sel])) {
        o->d[keep++] = c;
        continue;
      }
      g->cl[c].sel = IG_NONE;
      g->cl[c].gen++;
      if (!ig_vpush(dirty, c)) {
        return 0;
      }
    }
    o->n = keep;
  }
  return 1;
}

// The clauses on dirty and those from g->nsel on choose a literal true in
// the model; dirty keeps them all.
static int ig_select(FolIg *g, IgVec *dirty) {
  u32 nv = g->sat->nvars;
  if (nv > g->occ_n) {
    if (!ig_grow32((void **)&g->occ, &g->occ_cap, (u64)nv + 1u, sizeof(IgVec))) {
      return 0;
    }
    memset(g->occ + g->occ_n, 0, (size_t)(nv - g->occ_n) * sizeof(IgVec));
    g->occ_n = nv;
  }
  for (u32 c = g->nsel; c < g->ncl; c++) {
    if (!ig_vpush(dirty, c)) {
      return 0;
    }
  }
  g->nsel = g->ncl;
  for (u32 k = 0; k < dirty->n; k++) {
    u32 c   = dirty->d[k];
    u32 sel = ig_choose(g, c);
    if (sel == IG_NONE) {
      // The abstraction is a tautology made of $true-free literals only
      // when the solver left it out; any literal will do.
      sel = 0u;
    }
    IgCl *cl = &g->cl[c];
    cl->sel = sel;
    cl->gen++;
    u32 l = g->gl[cl->gl + sel];
    u32 p = g->tl[g->tm[cl->t].lit + sel];
    if ((l != IG_NONE && !ig_vpush(&g->occ[cdcl_var(l)], c)) ||
        !ig_vpush(&g->pidx[p], c) || !ig_vpush(&g->pidx[p], cl->gen)) {
      return 0;
    }
  }
  if (!ig_grow32((void **)&g->prev, &g->prev_cap, (u64)g->nmod + 1u, 1u)) {
    return 0;
  }
  memcpy(g->prev + g->prev_n, g->mod + g->prev_n, g->nmod - g->prev_n);
  g->prev_n = g->nmod;
  return 1;
}

// Pair each dirty clause with every clause whose selection is its
// selected literal's complement.
static int ig_round(FolIg *g, const IgVec *dirty, u32 *added) {
  for (u32 k = 0; k < dirty->n; k++) {
    if ((k & 63u) == 0u && ig_late(g)) {
      return ig_fail(g, "the wall");
    }
    u32 c  = dirty->d[k];
    u32 hd = g->tl[g->tm[g->cl[c].t].lit + g->cl[c].sel];
    g->cl[c].done = g->rounds;
    if ((hd >> 1) == IG_PTRUE) {
      continue;
    }
    IgVec *ix = &g->pidx[hd ^ 1u];
    u32 w = 0u;
    for (u32 e = 0; e + 1u < ix->n; e += 2u) {
      u32 d = ix->d[e];
      if (g->cl[d].gen != ix->d[e + 1u]) {
        continue;
      }
      ix->d[w++] = d;
      ix->d[w++] = ix->d[e + 1u];
      if (d == c || g->cl[d].done == g->rounds) {
        continue;
      }
      if (!ig_pair(g, c, d, 0, added)) {
        return 0;
      }
      if ((hd >> 1) == IG_PEQ && !ig_pair(g, c, d, 1, added)) {
        return 0;
      }
    }
    ix->n = w;
  }
  return 1;
}

#define IG_PLAIN 4096u

// The clauses of S that are not tautologies in the abstraction; NULL when
// memory runs out.
static u32 *ig_members(const FolIg *g, u32 *n) {
  u32 *in = (u32 *)malloc(((size_t)g->ncl + 1u) * sizeof(u32));
  *n = 0u;
  for (u32 c = 0; in != NULL && c < g->ncl; c++) {
    if (!g->cl[c].taut) {
      in[(*n)++] = c;
    }
  }
  return in;
}

// The abstraction of clause c into the scratch g->lb: its length.
static u32 ig_abstract(FolIg *g, u32 c) {
  const IgCl *cl = &g->cl[c];
  const u32  *gl = g->gl + cl->gl;
  u32 n = 0u;
  for (u32 i = 0; i < g->tm[cl->t].nlits; i++) {
    if (gl[i] != IG_NONE) {
      g->lb[n++] = gl[i];
    }
  }
  return n;
}

// S through the preprocessing (src/cdcl/simp.c): 1 with the model in
// g->sat, 0 with the core in g->core unless it was lost, -1 when the wall
// passed, -2 when S is too large for it.
static int ig_simp(FolIg *g) {
  u32 n = 0u;
  u32 *in = ig_members(g, &n);
  CdclSimp *p = cdcl_simp_new(g->natoms);
  signed char *model = (signed char *)calloc((size_t)g->sat->nvars + 1u, 1u);
  int ok = in != NULL && p != NULL && model != NULL && g->lits <= CDCL_SIMP_LITS;
  for (u32 k = 0; k < n && ok; k++) {
    ok = cdcl_simp_add(p, g->lb, ig_abstract(g, in[k]));
  }
  int r = -2;
  if (ok) {
    p->poll     = g->o.poll;
    p->poll_arg = g->o.poll_arg;
    r = cdcl_simp(p, 0u);
    r = p->oom ? -2 : r;
  }
  if (r == 1) {
    memcpy(model, p->model, g->natoms);
    free(g->sat->model);
    g->sat->model = model;
    model = NULL;
  } else if (r == 0 && p->core != NULL) {
    for (u32 k = 0; k < n; k++) {
      if (p->core[k]) {
        in[g->ncore++] = in[k];
      }
    }
    g->core = in;
    in = NULL;
  }
  free(in);
  free(model);
  cdcl_simp_free(p);
  return r;
}

static int ig_solve(FolIg *g) {
  g->sat->poll     = g->o.poll;
  g->sat->poll_arg = g->o.poll_arg;
  // Inst-Gen adds instances under each model; a full grounding is mostly
  // decided by one solve, so a hard one is worth preprocessing.
  u64 budget    = g->full ? (u64)IG_PLAIN << (g->simps < 12u ? g->simps : 12u) : 0u;
  u64 conflicts = g->sat->conflicts;
  int r = cdcl_solve(g->sat, NULL, 0u, budget);
  if (r < 0 && budget != 0u && !g->sat->oom && g->sat->conflicts - conflicts >= budget) {
    g->simps++;
    r = ig_simp(g);
    if (r < -1) {
      r = cdcl_solve(g->sat, NULL, 0u, 0u);
    }
  }
  g->nmodel = (r == 1) ? g->sat->nvars : 0u;
  g->solves++;
  return r;
}

static void ig_set(FolIg *g, int status, const char *why) {
  g->status = status;
  if (why != NULL) {
    g->why = why;
  }
}

// --- full grounding ------------------------------------------------------

// Fact predicates: every positive occurrence of the predicate in the input
// is a ground unit clause (none at all: the predicate is false in the
// least interpretation).  Equality and $true are never fact predicates.
static int ig_fact_scan(FolIg *g) {
  u32 np = g->npred;
  g->pfact  = (u8 *)calloc((size_t)np + 1u, 1u);
  g->pnfact = (double *)calloc((size_t)np + 1u, sizeof(double));
  g->pfacts = (IgVec *)calloc((size_t)np + 1u, sizeof(IgVec));
  g->pguard = (IgVec *)calloc((size_t)np + 1u, sizeof(IgVec));
  if (g->pfact == NULL || g->pnfact == NULL || g->pfacts == NULL || g->pguard == NULL) {
    return 0;
  }
  for (u32 p = 2; p < np; p++) {
    g->pfact[p] = 1u;
  }
  for (u32 t = 0; t < g->ntm_in; t++) {
    const IgTmpl *tm = &g->tm[t];
    const u32    *hd = g->tl + tm->lit;
    for (u32 i = 0; i < tm->nlits; i++) {
      u32 p = hd[i] >> 1;
      if ((hd[i] & 1u) != 0u || p < 2u) {
        continue;
      }
      if (tm->nlits == 1u && tm->nvars == 0u) {
        g->pnfact[p] += 1.0;
      } else {
        g->pfact[p] = 0u;
      }
    }
  }
  return 1;
}

static int ig_is_fact_tmpl(const FolIg *g, u32 t) {
  const IgTmpl *tm = &g->tm[t];
  u32 hd = g->tl[tm->lit];
  return t < g->ntm_in && tm->nlits == 1u && tm->nvars == 0u && (hd & 1u) == 0u &&
         (hd >> 1) >= 2u && g->pfact[hd >> 1];
}

static int ig_is_guard(const FolIg *g, u32 hd) {
  return (hd & 1u) != 0u && (hd >> 1) >= 2u && g->pfact[hd >> 1];
}

// The literals of the full grounding of template t, its guards joined
// over the facts: an upper bound.
static double ig_tmpl_ground_size(const FolIg *g, u32 t, u8 *cov) {
  const IgTmpl *tm = &g->tm[t];
  if (ig_is_fact_tmpl(g, t)) {
    return 1.0;
  }
  const u32 *hd = g->tl + tm->lit;
  const u32 *ta = g->ta + tm->arg;
  memset(cov, 0, (size_t)tm->nvars + 1u);
  double prod = tm->ndef != 0u ? ig_terms_size(g, tm, cov) : 1.0;
  for (u32 i = 0; i < tm->nlits; i++) {
    if (!ig_is_guard(g, hd[i])) {
      continue;
    }
    u32 off = ig_lit_off(g, t, i);
    u32 ar  = g->pred[hd[i] >> 1].arity;
    int vars = 0, open = 0;
    for (u32 j = 0; j < ar; j++) {
      if (ta[off + j] & IG_VAR) {
        vars = 1;
        open |= !cov[ta[off + j] & ~IG_VAR];
      }
    }
    if (vars && !open) {
      continue;
    }
    if (!vars) {
      if (g->pnfact[hd[i] >> 1] == 0.0) {
        return 0.0;
      }
      continue;
    }
    prod *= g->pnfact[hd[i] >> 1];
    for (u32 j = 0; j < ar; j++) {
      if (ta[off + j] & IG_VAR) {
        cov[ta[off + j] & ~IG_VAR] = 1u;
      }
    }
  }
  double full = tm->nlits, rest = tm->nlits * prod;
  for (u32 v = 0; v < tm->nvars; v++) {
    u32 n;
    ig_range(g, t, v, &n);
    full *= n;
    if (!cov[v]) {
      rest *= n;
    }
  }
  return (rest < full) ? rest : full;
}

static double ig_ground_size(const FolIg *g) {
  u32 mv = 0u;
  for (u32 t = 0; t < g->ntm; t++) {
    mv = (g->tm[t].nvars > mv) ? g->tm[t].nvars : mv;
  }
  u8 *cov = (u8 *)malloc((size_t)mv + 1u);
  if (cov == NULL) {
    return 1e300;
  }
  double s = 0.0;
  for (u32 t = 0; t < g->ntm_in; t++) {
    s += ig_tmpl_ground_size(g, t, cov);
  }
  if (g->has_eq) {
    s += g->ndom;
  }
  free(cov);
  return s;
}

// Every instance of j->t under its bindings, the unbound variables over
// their ranges.
static void ig_emit(FolIg *g, IgJoin *j) {
  const IgTmpl *tm = &g->tm[j->t];
  const u32    *ta = g->ta + tm->arg;
  u32 nf = 0u, n;
  for (u32 v = 0; v < tm->nvars; v++) {
    if (j->asg[v] == IG_NONE) {
      j->fv[nf]   = v;
      j->fx[nf++] = 0u;
      j->asg[v]   = ig_range(g, j->t, v, &n)[0];
    }
  }
  for (;;) {
    for (u32 k = 0; k < tm->nargs; k++) {
      j->args[k] = (ta[k] & IG_VAR) ? j->asg[ta[k] & ~IG_VAR] : ta[k];
    }
    if (ig_add(g, j->t, j->args, 0u, &j->err, j->chk) != IG_NONE) {
      j->added++;
    }
    if (j->err) {
      break;
    }
    if ((++j->tick & 1023u) == 0u && ig_late(g)) {
      ig_fail(g, "the wall");
      j->err = 1;
      break;
    }
    u32 k = 0u;
    for (; k < nf; k++) {
      const u32 *d = ig_range(g, j->t, j->fv[k], &n);
      j->fx[k] = (j->fx[k] + 1u == n) ? 0u : j->fx[k] + 1u;
      j->asg[j->fv[k]] = d[j->fx[k]];
      if (j->fx[k] != 0u) {
        break;
      }
    }
    if (k == nf) {
      break;
    }
  }
  for (u32 k = 0; k < nf; k++) {
    j->asg[j->fv[k]] = IG_NONE;
  }
}

// Bind guard d onward to facts, then emit.
static void ig_join(FolIg *g, IgJoin *j, u32 d) {
  if (j->err) {
    return;
  }
  if (d == j->ng) {
    ig_emit(g, j);
    return;
  }
  const IgTmpl *tm = &g->tm[j->t];
  u32 i  = j->gl[d];
  u32 p  = g->tl[tm->lit + i] >> 1;
  u32 ar = g->pred[p].arity;
  const u32 *la = g->ta + tm->arg + ig_lit_off(g, j->t, i);
  if (i != j->fix_lit) {
    u32 q = 0;
    if (!ig_grow32((void **)&g->kb, &g->kb_cap, (u64)ar + 1u, sizeof(u32))) {
      j->err = 1;
      return;
    }
    g->kb[0] = p;
    while (q < ar && (!(la[q] & IG_VAR) || j->asg[la[q] & ~IG_VAR] != IG_NONE)) {
      g->kb[1u + q] = (la[q] & IG_VAR) ? j->asg[la[q] & ~IG_VAR] : la[q];
      q++;
    }
    if (q == ar) {
      u32 a = ig_atom(g, g->kb, 0);
      if (a != IG_NONE && ig_fact(g, a)) {
        ig_join(g, j, d + 1u);
      }
      return;
    }
  }
  u32 one = j->fix_atom;
  const u32 *cand = (i == j->fix_lit) ? &one : g->pfacts[p].d;
  u32 nc = (i == j->fix_lit) ? 1u : g->pfacts[p].n;
  for (u32 e = 0; e < nc && !j->err; e++) {
    if ((++j->tick & 1023u) == 0u && ig_late(g)) {
      ig_fail(g, "the wall");
      j->err = 1;
      break;
    }
    const u32 *k  = g->ak + g->aoff[cand[e]] + 1u;
    u32        b0 = j->nb;
    int        ok = 1;
    for (u32 q = 0; q < ar && ok; q++) {
      u32 x = la[q];
      if (!(x & IG_VAR)) {
        ok = (x == k[q]);
        continue;
      }
      u32 v = x & ~IG_VAR;
      if (j->asg[v] == IG_NONE) {
        j->asg[v] = k[q];
        j->bound[j->nb++] = v;
      } else {
        ok = (j->asg[v] == k[q]);
      }
    }
    if (ok) {
      ig_join(g, j, d + 1u);
    }
    while (j->nb > b0) {
      j->asg[j->bound[--j->nb]] = IG_NONE;
    }
  }
}

// The instances of template t whose guards hold (with fix_lit on the fact
// fix_atom when not IG_NONE); the number added, *err on failure.
static u32 ig_ground_tmpl(FolIg *g, u32 t, int chk, u32 fix_lit, u32 fix_atom, int *err) {
  const IgTmpl *tm = &g->tm[t];
  u32 nv = tm->nvars;
  IgJoin j;
  memset(&j, 0, sizeof j);
  j.t        = t;
  j.fix_lit  = fix_lit;
  j.fix_atom = fix_atom;
  j.chk      = chk;
  j.gl    = (u32 *)malloc(((size_t)tm->nlits + 1u) * sizeof(u32));
  j.asg   = (u32 *)malloc(((size_t)nv + 1u) * sizeof(u32));
  j.bound = (u32 *)malloc(((size_t)nv + 1u) * sizeof(u32));
  j.fv    = (u32 *)malloc(((size_t)nv + 1u) * sizeof(u32));
  j.fx    = (u32 *)malloc(((size_t)nv + 1u) * sizeof(u32));
  j.args  = (u32 *)malloc(((size_t)tm->nargs + 1u) * sizeof(u32));
  if (j.gl == NULL || j.asg == NULL || j.bound == NULL || j.fv == NULL || j.fx == NULL ||
      j.args == NULL) {
    j.err = 1;
  }
  for (u32 i = 0; !j.err && i < tm->nlits; i++) {
    if (ig_is_guard(g, g->tl[tm->lit + i])) {
      j.gl[j.ng++] = i;
    }
  }
  for (u32 v = 0; !j.err && v < nv; v++) {
    j.asg[v] = IG_NONE;
  }
  if (!j.err && tm->ndef != 0u) {
    ig_terms_join(g, &j, 0u);
  } else if (!j.err) {
    ig_join(g, &j, 0u);
  }
  free(j.gl);
  free(j.asg);
  free(j.bound);
  free(j.fv);
  free(j.fx);
  free(j.args);
  *err |= j.err;
  return j.added;
}

static int ig_set_fact(FolIg *g, u32 a) {
  if (a >= g->afact_cap) {
    u32 old = g->afact_cap;
    if (!ig_grow32((void **)&g->afact, &g->afact_cap, (u64)a + 1u, 1u)) {
      return 0;
    }
    memset(g->afact + old, 0, g->afact_cap - old);
  }
  if (g->afact[a]) {
    return 1;
  }
  g->afact[a] = 1u;
  return ig_vpush(&g->pfacts[g->ak[g->aoff[a]]], a);
}

static int ig_fact(const FolIg *g, u32 a) {
  return a < g->afact_cap && g->afact[a];
}

// The full grounding: the facts, then every other input clause where its
// guards hold, then reflexivity over the domain.
static int ig_ground_all(FolIg *g) {
  int err = 0;
  for (u32 t = 0; t < g->ntm_in && !err; t++) {
    if (!ig_is_fact_tmpl(g, t)) {
      continue;
    }
    u32 c = ig_add(g, t, g->ta + g->tm[t].arg, 0u, &err, 0);
    if (c != IG_NONE && !ig_set_fact(g, cdcl_var(g->gl[g->cl[c].gl]))) {
      err = 1;
    }
  }
  for (u32 t = 0; t < g->ntm_in && !err; t++) {
    if (ig_is_fact_tmpl(g, t)) {
      continue;
    }
    const IgTmpl *tm = &g->tm[t];
    for (u32 i = 0; i < tm->nlits && !err; i++) {
      u32 hd = g->tl[tm->lit + i];
      if (ig_is_guard(g, hd) &&
          (!ig_vpush(&g->pguard[hd >> 1], t) || !ig_vpush(&g->pguard[hd >> 1], i))) {
        err = 1;
      }
    }
    if (!err) {
      ig_ground_tmpl(g, t, 0, IG_NONE, IG_NONE, &err);
    }
  }
  if (!err && g->has_eq) {
    ig_ground_tmpl(g, g->ax_refl, 1, IG_NONE, IG_NONE, &err);
  }
  return !err;
}

// --- equality classes ----------------------------------------------------

// Atoms made after the last solve are false.
static int ig_model_true(const FolIg *g, u32 a) {
  return a < g->nmodel && g->sat->model[a] == 1;
}

// The model's equality classes: rep[c] is the least constant equal to c.
// 1 when some class has two constants.
static int ig_classes(const FolIg *g, u32 *rep) {
  int merged = 0;
  for (u32 c = 0; c < g->nconst; c++) {
    rep[c] = c;
  }
  for (u32 a = 0; a < g->natoms; a++) {
    const u32 *k = g->ak + g->aoff[a];
    if (k[0] != IG_PEQ || k[1] == k[2] || !ig_model_true(g, a)) {
      continue;
    }
    u32 x = ig_rep_find(rep, k[1]), y = ig_rep_find(rep, k[2]);
    if (x != y) {
      rep[(x > y) ? x : y] = (x > y) ? y : x;
      merged = 1;
    }
  }
  for (u32 c = 0; c < g->nconst; c++) {
    rep[c] = ig_rep_find(rep, c);
  }
  return merged;
}

// Predicate atoms grouped by their arguments' classes: slot -> first atom
// + 1.
typedef struct {
  u32 *slot;
  u32  cap;
} IgClassTab;

static u32 ig_class_hash(const FolIg *g, const u32 *rep, const u32 *k) {
  u64 h = 0xcbf29ce484222325ull ^ k[0];
  for (u32 j = 0; j < g->pred[k[0]].arity; j++) {
    h = (h ^ rep[k[1u + j]]) * 0x100000001b3ull;
  }
  h ^= h >> 33;
  h *= 0xff51afd7ed558ccdull;
  h ^= h >> 33;
  return (u32)h;
}

// The slot of key k's class (empty when none of its atoms is listed).
static u32 ig_class_slot(const FolIg *g, const u32 *rep, const IgClassTab *ct, const u32 *k) {
  for (u32 s = ig_class_hash(g, rep, k) & (ct->cap - 1u);; s = (s + 1u) & (ct->cap - 1u)) {
    u32 x = ct->slot[s];
    if (x == 0u) {
      return s;
    }
    const u32 *m = g->ak + g->aoff[x - 1u];
    if (m[0] != k[0]) {
      continue;
    }
    u32 j = 0u;
    while (j < g->pred[k[0]].arity && rep[m[1u + j]] == rep[k[1u + j]]) {
      j++;
    }
    if (j == g->pred[k[0]].arity) {
      return s;
    }
  }
}

static int ig_class_tab_new(const FolIg *g, IgClassTab *ct) {
  ct->cap = 1024u;
  while (ct->cap < 2u * (u64)g->natoms + 2u) {
    ct->cap *= 2u;
  }
  ct->slot = (u32 *)calloc(ct->cap, sizeof(u32));
  return ct->slot != NULL;
}

// --- the equality repair -------------------------------------------------

// Transitivity along the path x = v0, v1, .., vk = y of true equations:
// v0 != vj | vj != vj+1 | v0 = vj+1 for each j.
static void ig_repair_trans(FolIg *g, const u32 *path, u32 n, u32 *added, int *err) {
  for (u32 j = 1; j + 1u < n && !*err; j++) {
    u32 args[6] = { path[0], path[j], path[j], path[j + 1u], path[0], path[j + 1u] };
    if (ig_add(g, g->ax_trans, args, 0u, err, 1) != IG_NONE) {
      (*added)++;
    }
  }
}

// Substitution from p(s) to p(t), one argument at a time.
static void ig_repair_sub(FolIg *g, const u32 *s, const u32 *t, u32 *added, int *err) {
  u32 p  = s[0];
  u32 ar = g->pred[p].arity;
  u32 *args = (u32 *)malloc((2u * (size_t)ar + 2u) * sizeof(u32));
  if (args == NULL) {
    *err = 1;
    return;
  }
  memcpy(args + 2u, s + 1u, ar * sizeof(u32));
  for (u32 i = 0; i < ar && !*err; i++) {
    if (args[2u + i] == t[1u + i]) {
      continue;
    }
    args[0] = args[2u + i];
    args[1] = t[1u + i];
    memcpy(args + 2u + ar, args + 2u, ar * sizeof(u32));
    args[2u + ar + i] = t[1u + i];
    if (ig_add(g, g->ax_sub[p] + i, args, 0u, err, 1) != IG_NONE) {
      (*added)++;
    }
    args[2u + i] = t[1u + i];
  }
  free(args);
}

// The ground equality axioms the model violates: an equation false between
// two constants of one class (transitivity along a path of true ones), two
// atoms of a predicate over the same classes with different values
// (substitution).  The number added; 0 with *err clear when the model is
// a model of equality.
static u32 ig_congruence(FolIg *g, int *err) {
  u32 nc = g->nconst;
  u32 *rep = (u32 *)malloc(((size_t)nc + 1u) * sizeof(u32));
  if (rep == NULL) {
    *err = 1;
    return 0u;
  }
  u32 added = 0u;
  if (!ig_classes(g, rep)) {
    free(rep);
    return 0u;
  }
  u32 natoms = g->natoms;
  u32 *deg  = (u32 *)calloc((size_t)nc + 2u, sizeof(u32));
  u32 *par  = (u32 *)malloc(((size_t)nc + 1u) * sizeof(u32));
  u32 *seen = (u32 *)calloc((size_t)nc + 1u, sizeof(u32));
  u32 *que  = (u32 *)malloc(((size_t)nc + 1u) * sizeof(u32));
  u32 *adj  = NULL;
  IgClassTab ct = { NULL, 0u };
  if (deg == NULL || par == NULL || seen == NULL || que == NULL) {
    *err = 1;
  }
  u32 ne = 0u;
  for (u32 a = 0; !*err && a < natoms; a++) {
    const u32 *k = g->ak + g->aoff[a];
    if (k[0] == IG_PEQ && k[1] != k[2] && ig_model_true(g, a)) {
      deg[k[1] + 1u]++;
      deg[k[2] + 1u]++;
      ne += 2u;
    }
  }
  if (!*err) {
    adj = (u32 *)malloc(((size_t)ne + 1u) * sizeof(u32));
    *err = adj == NULL;
  }
  if (!*err) {
    for (u32 c = 0; c < nc; c++) {
      deg[c + 1u] += deg[c];
    }
    u32 *fill = par;
    memcpy(fill, deg, (size_t)nc * sizeof(u32));
    for (u32 a = 0; a < natoms; a++) {
      const u32 *k = g->ak + g->aoff[a];
      if (k[0] == IG_PEQ && k[1] != k[2] && ig_model_true(g, a)) {
        adj[fill[k[1]]++] = k[2];
        adj[fill[k[2]]++] = k[1];
      }
    }
  }
  u32 stamp = 0u;
  for (u32 a = 0; !*err && a < natoms; a++) {
    const u32 *k = g->ak + g->aoff[a];
    if (k[0] != IG_PEQ || k[1] == k[2] || rep[k[1]] != rep[k[2]] || ig_model_true(g, a)) {
      continue;
    }
    u32 x = k[1], y = k[2];
    stamp++;
    u32 qh = 0u, qt = 0u;
    que[qt++] = x;
    seen[x] = stamp;
    par[x]  = IG_NONE;
    while (qh < qt && seen[y] != stamp) {
      u32 u = que[qh++];
      for (u32 e = deg[u]; e < deg[u + 1u]; e++) {
        u32 w = adj[e];
        if (seen[w] != stamp) {
          seen[w] = stamp;
          par[w]  = u;
          que[qt++] = w;
        }
      }
    }
    if (seen[y] != stamp) {
      continue;
    }
    u32 n = 0u;
    for (u32 w = y; w != IG_NONE; w = par[w]) {
      que[n++] = w;
    }
    for (u32 i = 0; i < n / 2u; i++) {
      u32 tmp = que[i];
      que[i] = que[n - 1u - i];
      que[n - 1u - i] = tmp;
    }
    ig_repair_trans(g, que, n, &added, err);
  }
  if (!*err && !ig_class_tab_new(g, &ct)) {
    *err = 1;
  }
  for (u32 a = 0; !*err && a < natoms; a++) {
    if (g->ak[g->aoff[a]] < 2u) {
      continue;
    }
    u32 s = ig_class_slot(g, rep, &ct, g->ak + g->aoff[a]);
    if (ct.slot[s] == 0u) {
      ct.slot[s] = a + 1u;
      continue;
    }
    u32 b = ct.slot[s] - 1u;
    if (ig_model_true(g, a) == ig_model_true(g, b)) {
      continue;
    }
    u32 from = ig_model_true(g, a) ? a : b, to = ig_model_true(g, a) ? b : a;
    u32 ar = g->pred[g->ak[g->aoff[a]]].arity;
    u32 *ks = (u32 *)malloc((2u * (size_t)ar + 2u) * sizeof(u32));
    if (ks == NULL) {
      *err = 1;
      break;
    }
    memcpy(ks, g->ak + g->aoff[from], ((size_t)ar + 1u) * sizeof(u32));
    memcpy(ks + ar + 1u, g->ak + g->aoff[to], ((size_t)ar + 1u) * sizeof(u32));
    ig_repair_sub(g, ks, ks + ar + 1u, &added, err);
    free(ks);
  }
  if (!*err && g->terms != NULL) {
    ig_repair_fun(g, rep, &added, err);
  }
  free(ct.slot);
  free(rep);
  free(deg);
  free(par);
  free(seen);
  free(que);
  free(adj);
  return added;
}

// Make atom a (of a fact predicate) a fact and ground the clauses it
// guards at it.
static u32 ig_grow_fact(FolIg *g, u32 a, int *err) {
  u32 added = 0u;
  if (ig_fact(g, a)) {
    return 0u;
  }
  if (!ig_set_fact(g, a)) {
    *err = 1;
    return 0u;
  }
  const IgVec *gv = &g->pguard[g->ak[g->aoff[a]]];
  for (u32 e = 0; e + 1u < gv->n && !*err; e += 2u) {
    added += ig_ground_tmpl(g, gv->d[e], 1, gv->d[e + 1u], a, err);
  }
  return added;
}

#define IG_CLASS_TUPLES 100000u

// The least interpretation of a fact predicate, closed under the
// repaired model's equality: every atom over the classes of a true one is
// a fact too, and the clauses it guards are grounded at it.
static u32 ig_new_facts(FolIg *g, int *err) {
  u32 nc  = g->nconst;
  u32 *rep = (u32 *)malloc(((size_t)nc + 1u) * sizeof(u32));
  u32 *mo  = (u32 *)calloc((size_t)nc + 2u, sizeof(u32));
  u32 *mem = (u32 *)malloc(((size_t)nc + 1u) * sizeof(u32));
  u32 *key = NULL, *ix = NULL;
  u32 added = 0u, kcap = 0u;
  if (rep == NULL || mo == NULL || mem == NULL) {
    *err = 1;
  }
  if (!*err) {
    ig_classes(g, rep);
    for (u32 c = 0; c < nc; c++) {
      mo[rep[c] + 1u]++;
    }
    for (u32 c = 0; c < nc; c++) {
      mo[c + 1u] += mo[c];
    }
    u32 *fill = mem;
    u32 *pos  = (u32 *)malloc(((size_t)nc + 1u) * sizeof(u32));
    if (pos == NULL) {
      *err = 1;
    } else {
      memcpy(pos, mo, (size_t)nc * sizeof(u32));
      for (u32 c = 0; c < nc; c++) {
        fill[pos[rep[c]]++] = c;
      }
      free(pos);
    }
  }
  u32 na = g->natoms;
  for (u32 a = 0; a < na && !*err; a++) {
    u32 p = g->ak[g->aoff[a]];
    if (p < 2u || !g->pfact[p] || !ig_model_true(g, a)) {
      continue;
    }
    added += ig_grow_fact(g, a, err);
    u32 ar = g->pred[p].arity;
    double tuples = 1.0;
    for (u32 j = 0; j < ar; j++) {
      u32 r = rep[g->ak[g->aoff[a] + 1u + j]];
      tuples *= mo[r + 1u] - mo[r];
    }
    if (tuples <= 1.0 || *err) {
      continue;
    }
    if (tuples > IG_CLASS_TUPLES) {
      ig_fail(g, "an equality class too large to ground");
      *err = 1;
      break;
    }
    if (!ig_grow32((void **)&key, &kcap, 2u * (u64)ar + 2u, sizeof(u32))) {
      *err = 1;
      break;
    }
    ix = key + ar + 1u;
    const u32 *ka = g->ak + g->aoff[a];
    u32 base[64];
    if (ar > 64u) {
      continue;
    }
    for (u32 j = 0; j < ar; j++) {
      base[j] = rep[ka[1u + j]];
      ix[j]   = 0u;
    }
    for (;;) {
      key[0] = p;
      for (u32 j = 0; j < ar; j++) {
        key[1u + j] = mem[mo[base[j]] + ix[j]];
      }
      u32 b = ig_atom(g, key, 1);
      if (b == IG_NONE) {
        *err = 1;
        break;
      }
      added += ig_grow_fact(g, b, err);
      if (*err) {
        break;
      }
      u32 j = 0u;
      while (j < ar && ++ix[j] == mo[base[j] + 1u] - mo[base[j]]) {
        ix[j++] = 0u;
      }
      if (j == ar) {
        break;
      }
    }
  }
  free(rep);
  free(mo);
  free(mem);
  free(key);
  return added;
}

// The equality axioms beyond reflexivity into S, with their variables.
static int ig_eq_axioms_in(FolIg *g) {
  int err = 0;
  for (u32 t = g->ax_trans; t < g->ntm && !err; t++) {
    ig_add(g, t, g->ta + g->tm[t].arg, g->tm[t].nvars, &err, 1);
  }
  g->eq_lazy = 0u;
  return !err;
}

// Solve, then generate instances under the model, extending it over the
// new clauses while it can, so a solve is needed only when an instance is
// false in it.
static int ig_loop(FolIg *g) {
  IgVec dirty = { NULL, 0u, 0u };
  for (;;) {
    int r = ig_solve(g);
    if (r == 0) {
      ig_set(g, FOL_IG_UNSAT, NULL);
      break;
    }
    if (r < 0) {
      ig_set(g, FOL_IG_UNKNOWN, g->sat->oom ? "the solver ran out of memory" : "the wall");
      break;
    }
    if (g->full) {
      int err = 0;
      u32 added = g->has_eq ? ig_congruence(g, &err) : 0u;
      if (!err && added == 0u && g->has_eq) {
        added = ig_new_facts(g, &err);
      }
      if (err) {
        ig_set(g, FOL_IG_UNKNOWN, g->over ? "the instance budget" : (g->why ? g->why : "out of memory"));
        break;
      }
      if (added > 0u) {
        g->rounds++;
        continue;
      }
      ig_set(g, FOL_IG_SAT, NULL);
      break;
    }
    dirty.n = 0u;
    int ok = ig_mod_sync(g) && ig_unselect(g, &dirty) && ig_select(g, &dirty);
    u32 added = 0u;
    while (ok) {
      g->rounds++;
      u32 n0 = g->ncl;
      added = 0u;
      ok = ig_round(g, &dirty, &added);
      if (!ok || added == 0u || !ig_extend(g, n0)) {
        break;
      }
      dirty.n = 0u;
      ok = ig_select(g, &dirty);
    }
    if (!ok) {
      ig_set(g, FOL_IG_UNKNOWN, g->over ? "the instance budget" : (g->why ? g->why : "out of memory"));
      break;
    }
    if (added > 0u) {
      continue;
    }
    if (g->eq_lazy) {
      if (!ig_eq_axioms_in(g)) {
        ig_set(g, FOL_IG_UNKNOWN, g->over ? "the instance budget" : "out of memory");
        break;
      }
      continue;
    }
    ig_set(g, FOL_IG_SAT, "saturated");
    break;
  }
  free(dirty.d);
  return g->status;
}

// --- the unsatisfiable core ----------------------------------------------

// The clauses of an unsatisfiable core of S's abstraction: a solve under
// one selector per clause keeps the selectors of its final conflict, and
// repeating it on the core while it shrinks keeps the smaller one.
static int ig_core(FolIg *g) {
  u32  nin = 0u;
  u32 *in  = ig_members(g, &nin);
  if (in == NULL) {
    return 0;
  }
  int ok = 0;
  for (u32 pass = 0; pass < 4u; pass++) {
    Cdcl    *s  = cdcl_new();
    CdclLit *as = (CdclLit *)malloc(((size_t)nin + 1u) * sizeof(CdclLit));
    if (s == NULL || as == NULL) {
      cdcl_free(s);
      free(as);
      break;
    }
    s->poll     = g->o.poll;
    s->poll_arg = g->o.poll_arg;
    int good = 1;
    for (u32 a = 0; a < g->natoms + nin && good; a++) {
      good = cdcl_new_var(s) != CDCL_NONE;
    }
    for (u32 k = 0; k < nin && good; k++) {
      u32 n = ig_abstract(g, in[k]);
      g->lb[n++] = cdcl_lit(g->natoms + k, 1);
      cdcl_add_clause(s, g->lb, n);
      as[k] = cdcl_lit(g->natoms + k, 0);
      good = !s->oom;
    }
    int r = good ? cdcl_solve(s, as, nin, 0u) : -1;
    u32 nout = 0u;
    if (r == 0 && s->final_n > 0u) {
      u8 *mark = (u8 *)calloc((size_t)nin + 1u, 1u);
      if (mark != NULL) {
        for (u32 i = 0; i < s->final_n; i++) {
          mark[cdcl_var(s->final[i]) - g->natoms] = 1u;
        }
        for (u32 k = 0; k < nin; k++) {
          if (mark[k]) {
            in[nout++] = in[k];
          }
        }
        free(mark);
      }
    } else if (r == 0) {
      // Unsatisfiable without any selector: cannot happen while every
      // clause carries one, but then all of S is the core.
      nout = nin;
    }
    cdcl_free(s);
    free(as);
    if (nout == 0u) {
      break;
    }
    ok = 1;
    int again = (u64)nout * 10u < (u64)nin * 9u;
    nin = nout;
    if (!again || ig_late(g)) {
      break;
    }
  }
  if (!ok) {
    free(in);
    return 0;
  }
  g->core  = in;
  g->ncore = nin;
  return 1;
}

// --- entry ---------------------------------------------------------------

static void fol_ig_free(FolIg *g) {
  if (g == NULL) {
    return;
  }
  for (u32 t = 0; t < g->ntm; t++) {
    if (g->tm[t].src == IG_NONE && g->tm[t].fc != NULL) {
      free(g->tm[t].fc->lits);
      free((void *)g->tm[t].fc);
    }
  }
  for (u32 i = 0; g->pidx != NULL && i < 2u * g->npred; i++) {
    free(g->pidx[i].d);
  }
  for (u32 p = 0; p < g->npred; p++) {
    if (g->pfacts != NULL) {
      free(g->pfacts[p].d);
    }
    if (g->pguard != NULL) {
      free(g->pguard[p].d);
    }
  }
  for (u32 a = 0; a < g->occ_n; a++) {
    free(g->occ[a].d);
  }
  free(g->pred);
  free(g->ph);
  free(g->clab);
  free(g->ch);
  free(g->tlo);
  free(g->tm);
  free(g->tl);
  free(g->ta);
  free(g->cl);
  free(g->arg);
  free(g->gl);
  free(g->vh);
  free(g->ak);
  free(g->aoff);
  free(g->ahv);
  free(g->ah);
  cdcl_free(g->sat);
  free(g->pidx);
  free(g->occ);
  free(g->prev);
  free(g->mod);
  free(g->uf);
  free(g->uc);
  free(g->um);
  free(g->kb);
  free(g->lb);
  free(g->core);
  free(g->ax_sub);
  free(g->seen);
  free(g->pfact);
  free(g->pnfact);
  free(g->pfacts);
  free(g->afact);
  free(g->pguard);
  free(g->dom);
  free(g->range);
  free(g->rangeo);
  free(g->vsort);
  free(g->place);
  free(g->psort);
  if (g->terms != NULL) {
    ig_terms_free(g->terms);
    free(g->terms);
  }
  free(g);
}

// Decide the clause set cls[0..ncl): the state with status FOL_IG_UNSAT
// (core[] holds an unsatisfiable set of instances), FOL_IG_SAT (the
// abstraction's model: a Herbrand model when full is set, else S
// saturated), or FOL_IG_UNKNOWN with why.  NULL when memory runs out.
static FolIg *fol_instgen(FolClause **cls, u32 ncl, const FolIgOpts *o) {
  FolIg *g = (FolIg *)calloc(1, sizeof(FolIg));
  if (g == NULL) {
    return NULL;
  }
  g->o   = *o;
  g->sat = cdcl_new();
  if (g->sat == NULL ||
      !ig_grow32((void **)&g->pred, &g->pred_cap, 2u, sizeof(IgPred)) ||
      !ig_grow32((void **)&g->clab, &g->const_cap, 1u, sizeof(u32))) {
    fol_ig_free(g);
    return NULL;
  }
  g->pred[IG_PEQ]   = (IgPred){ FOL_LAB_EQ, 2u };
  g->pred[IG_PTRUE] = (IgPred){ IG_NONE, 0u };
  g->npred   = 2u;
  g->bot     = 0u;
  g->clab[0] = IG_NONE;
  g->nconst  = 1u;
  g->ax_refl = g->ax_trans = IG_NONE;
  u32 eq_lab = FOL_LAB_EQ;
  u32 maxv = 0u;
  for (u32 i = 0; i < ncl; i++) {
    u32 nl = (cls[i] != NULL) ? cls[i]->n_lits : 0u;
    maxv += 2u * nl;
    for (u32 j = 0; j < nl; j++) {
      Term a = cls[i]->lits[j].atom;
      maxv += (term_tag(a) != TAG_CTR) ? 0u : g->o.terms != NULL ? ig_term_size(a) : term_ctr_n(a);
      if (term_tag(a) == TAG_CTR && term_ctr_n(a) == 2u && fol_atom_is_eq(a)) {
        eq_lab = term_ext(a);
      }
    }
  }
  u32 *vext = (u32 *)malloc(((size_t)maxv + 1u) * sizeof(u32));
  if (vext == NULL) {
    fol_ig_free(g);
    return NULL;
  }
  int ok = 1;
  if (g->o.terms != NULL) {
    g->terms = (IgTerms *)calloc(1, sizeof(IgTerms));
    ok = g->terms != NULL && ig_terms_new(g, g->terms);
  }
  for (u32 i = 0; i < ncl && ok; i++) {
    if (cls[i] == NULL) {
      continue;
    }
    u32 nv = 0u;
    u32 t  = ig_tmpl_new(g, cls[i], i);
    ok = t != IG_NONE && ig_tmpl_read(g, t, cls[i], vext, &nv);
    if (!ok && g->terms != NULL && g->terms->outside) {
      ig_tmpl_drop(g);
      ok = 1;
    }
  }
  free(vext);
  g->ntm_in = g->ntm;
  if (ok && g->has_eq) {
    ok = ig_axioms(g, eq_lab);
  }
  if (ok) {
    g->dom = (u32 *)malloc(((size_t)g->nconst + 1u) * sizeof(u32));
    ok = g->dom != NULL;
  }
  for (u32 c = 0; ok && c < g->nconst; c++) {
    if (c != g->bot) {
      g->dom[g->ndom++] = c;
    }
  }
  if (ok && g->ndom == 0u) {
    g->dom[g->ndom++] = g->bot;
  }
  if (ok) {
    g->pidx = (IgVec *)calloc(2u * (size_t)g->npred, sizeof(IgVec));
    ok = g->pidx != NULL && ig_fact_scan(g) && ig_ranges(g);
  }
  if (!ok) {
    ig_set(g, FOL_IG_UNKNOWN, g->why != NULL ? g->why : "out of memory");
    return g;
  }
  if (ig_ground_size(g) <= g->o.ground_lits && g->o.no_ground) {
    ig_set(g, FOL_IG_UNKNOWN, "the grounding is within its budget");
    return g;
  } else if (ig_ground_size(g) <= g->o.ground_lits) {
    g->full = 1u;
    if (!ig_ground_all(g)) {
      ig_set(g, FOL_IG_UNKNOWN, g->over ? "the instance budget" : (g->why ? g->why : "out of memory"));
      return g;
    }
  } else if (g->o.no_instgen) {
    ig_set(g, FOL_IG_UNKNOWN, "the grounding is past its budget");
    return g;
  } else {
    u32 nt = g->has_eq ? g->ax_refl + 1u : g->ntm_in;
    for (u32 t = 0; t < nt && ok; t++) {
      int err = 0;
      ig_add(g, t, g->ta + g->tm[t].arg, g->tm[t].nvars, &err, 1);
      ok = !err;
    }
    g->eq_lazy = g->has_eq;
    if (!ok) {
      ig_set(g, FOL_IG_UNKNOWN, g->over ? "the instance budget" : "out of memory");
      return g;
    }
  }
  if (ig_loop(g) == FOL_IG_UNSAT && g->core == NULL) {
    // The core solver holds S a second time: release the first one (a
    // refutation reads no model) before it, where the in-process
    // portfolio caps a solve's allocations at 1 GB.
    cdcl_free(g->sat);
    g->sat = NULL;
    if (!ig_core(g)) {
      ig_set(g, FOL_IG_UNKNOWN, "no core within the wall or the memory");
    }
  }
  return g;
}
