// --- finite model building (MACE style, after Paradox) --------------------
// Claessen and Sorensson, "New Techniques that Improve MACE-style Finite
// Model Finding" (CADE-19 workshop on model computation, 2003); Vampire's
// builder is Reger, Suda and Voronkov, "Finding Finite Models in
// Multi-Sorted First-Order Logic" (SAT 2016).  docs/ATP/finite_models.md
// has the design; in short:
//
// * Flattening: every clause of the clausified problem becomes one whose
//   literals are p(x..), f(x..) = y and x = y over variables only: a
//   non-variable subterm t is replaced by a fresh variable z and the
//   literal t != z is added (identical subterms share z), and a negative
//   x != y is removed by substituting y for x.
// * Clause splitting: variables are eliminated in min-degree order, the
//   literals that contain x leaving through a fresh predicate over the
//   variables they share with the rest, so a clause's ground instances
//   drop from n^v to a sum of n^vi over narrow parts.
// * Grounding over the domain {0..n-1}: a SAT variable per predicate cell
//   p(e..) and per function cell value f(e..) = d, functionality (at most
//   one value per cell) and totality (at least one, guarded by an
//   assumption literal of the size).  Sizes run n = 1, 2, ... in one
//   solver: going to n + 1 adds only the instances that mention the new
//   element, and the old totality clauses die with their assumption.
// * Symmetry: the least-number heuristic over the constants, c_i <= i and
//   c_i = d > 0 only if some earlier c_j = d - 1.
// * Budget: the ground literals and cells of the next size are counted
//   before it is built; past FMB_LIT_BUDGET / FMB_CELL_BUDGET the builder
//   stops without a verdict.  The SAT search polls the wall.
//
// A model is claimed only after every ORIGINAL record formula (as parsed,
// universally closed, the conjecture negated: g_oe_form) evaluates true
// in it by fmb_eval, quantifiers ranging over the domain and symbols read
// from the found tables -- independently of the encoding, so a slip in
// flattening, splitting, grounding or the solver can only lose a model,
// never claim a false one.  The one-element claim's refusals apply
// (fof_one_elt_claim), and typed, arithmetic and higher-order input is
// refused.

#define FMB_MAX_ARITY   64u
#define FMB_MAX_N       64u
#define FMB_LIT_BUDGET  40e6
#define FMB_CELL_BUDGET 4e6
#define FMB_EVAL_BUDGET 400e6

enum { FMB_K_PRED = 1, FMB_K_FUN = 2, FMB_K_EQ = 3, FMB_K_TRUE = 4 };

typedef struct {
  u32  lab;        // input label; splitting predicates have none
  u32  arity;
  u8   pred;
  u8   split;
  u32 *tab;        // SAT variable of each cell at the current size
  u32 *val;        // the model's table at the claimed size
} FmbSym;

typedef struct {
  u8  kind;
  u8  neg;
  u32 sym;
  u32 a[FMB_MAX_ARITY + 1u];   // variables: arguments, then a function's value
} FmbLit;

typedef struct {
  FmbSym *sym;
  u32     nsym, sym_cap;
  u64    *hkey;
  u32    *hval;                // symbol index + 1, 0 empty
  u32     hcap;
  u32    *cl;                  // flat clauses: nvars, nlits, then literals
  u64     cl_n, cl_cap;
  u64    *cl_off;
  u32     ncl, cl_off_cap;
  Cdcl   *sat;
  u32     n;
  double  lits, cells;
  int     stopped;             // the wall passed
  u32     cur_n;               // suspended size when resumable
  CdclLit cur_act;             // active assumption literal when in_solve
  u8      in_solve;            // 1 if paused inside cdcl_solve at cur_n
  u8      resumable;           // 1 if suspended on wall and ready to resume
  u8      ms_tried;            // 1 if multi-sorted pass already ran
} Fmb;

static Fmb g_fmb;
static int g_fmb_typed = 0;    // main.c: the input was typed (tff), erased to fof
static int g_fmb_corrupt = 0;  // test hook: negate the found predicate tables before the check
static int g_fmb_claimed = 0;  // embedded mode: verified finite model found
static int g_fmb_wall_stopped = 0;
static u8 *g_fmb_pure = NULL;  // pc_ix -> bit 0 pos, bit 1 neg (1 pure pos, 2 pure neg, 3 mixed)
static int g_fmb_pure_n = 0;

#ifndef THVM_TPTP_EMBEDDED
static int fmb_mode(void) {
  const char *e = getenv("THVM_ATP_FMB");
  return (e != NULL && e[0] == '0') ? 0 : 1;
}

// The fmb lane (--fmb-slice=2); with THVM_ATP_FMB=0 it gives up at once.
static int fmb_slice_mode(void) {
  const char *e = getenv("THVM_ATP_FMB_SLICE");
  return e != NULL && atoi(e) >= 2;
}
#endif

static void fmb_reset(void) {
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    free(g_fmb.sym[i].tab);
    free(g_fmb.sym[i].val);
  }
  free(g_fmb.sym); free(g_fmb.hkey); free(g_fmb.hval);
  free(g_fmb.cl); free(g_fmb.cl_off);
  cdcl_free(g_fmb.sat);
  memset(&g_fmb, 0, sizeof g_fmb);
}

static int fmb_poll(void *arg) {
  (void)arg;
  if (cli_fe_late()) {
    g_fmb.stopped = 1;
  }
  return g_fmb.stopped;
}

static double fmb_pow(double b, u32 e) {
  double r = 1.0;
  for (u32 i = 0; i < e; i++) {
    r *= b;
  }
  return r;
}

// --- symbols ---------------------------------------------------------------

static u32 fmb_new_sym(u32 lab, u32 arity, int pred, int split) {
  if (!cdcl_grow((void **)&g_fmb.sym, &g_fmb.sym_cap, (u64)g_fmb.nsym + 1u, sizeof(FmbSym))) {
    tp_giveup("OOM in the finite model builder");
  }
  FmbSym *s = &g_fmb.sym[g_fmb.nsym];
  memset(s, 0, sizeof *s);
  s->lab = lab;
  s->arity = arity;
  s->pred = (u8)pred;
  s->split = (u8)split;
  return g_fmb.nsym++;
}

static u32 fmb_sym(u32 lab, u32 arity, int pred) {
  u64 key = ((u64)lab << 24) | ((u64)arity << 1) | (u64)(pred != 0);
  if (2u * (g_fmb.nsym + 1u) > g_fmb.hcap) {
    u32 ncap = (g_fmb.hcap == 0u) ? 1024u : 2u * g_fmb.hcap;
    u64 *nk = (u64 *)calloc(ncap, sizeof(u64));
    u32 *nv = (u32 *)calloc(ncap, sizeof(u32));
    if (nk == NULL || nv == NULL) {
      tp_giveup("OOM in the finite model builder");
    }
    for (u32 h = 0; h < g_fmb.hcap; h++) {
      if (g_fmb.hval[h] == 0u) {
        continue;
      }
      u32 sl = (u32)((g_fmb.hkey[h] * 0x9E3779B97F4A7C15ull) >> 32) & (ncap - 1u);
      while (nv[sl] != 0u) {
        sl = (sl + 1u) & (ncap - 1u);
      }
      nk[sl] = g_fmb.hkey[h];
      nv[sl] = g_fmb.hval[h];
    }
    free(g_fmb.hkey);
    free(g_fmb.hval);
    g_fmb.hkey = nk;
    g_fmb.hval = nv;
    g_fmb.hcap = ncap;
  }
  u32 sl = (u32)((key * 0x9E3779B97F4A7C15ull) >> 32) & (g_fmb.hcap - 1u);
  while (g_fmb.hval[sl] != 0u) {
    if (g_fmb.hkey[sl] == key) {
      return g_fmb.hval[sl] - 1u;
    }
    sl = (sl + 1u) & (g_fmb.hcap - 1u);
  }
  u32 ix = fmb_new_sym(lab, arity, pred, 0);
  g_fmb.hkey[sl] = key;
  g_fmb.hval[sl] = ix + 1u;
  return ix;
}

// The symbol of an input label, or NULL when the clause set lacks it.
static FmbSym *fmb_find(u32 lab, u32 arity, int pred) {
  if (g_fmb.hcap == 0u) {
    return NULL;
  }
  u64 key = ((u64)lab << 24) | ((u64)arity << 1) | (u64)(pred != 0);
  u32 sl = (u32)((key * 0x9E3779B97F4A7C15ull) >> 32) & (g_fmb.hcap - 1u);
  while (g_fmb.hval[sl] != 0u) {
    if (g_fmb.hkey[sl] == key) {
      return &g_fmb.sym[g_fmb.hval[sl] - 1u];
    }
    sl = (sl + 1u) & (g_fmb.hcap - 1u);
  }
  return NULL;
}

fn u32 fmb_lit_nargs(const FmbLit *l) {
  switch (l->kind) {
    case FMB_K_PRED: return g_fmb.sym[l->sym].arity;
    case FMB_K_FUN:  return g_fmb.sym[l->sym].arity + 1u;
    case FMB_K_EQ:   return 2u;
    default:         return 0u;
  }
}

// --- flattening ------------------------------------------------------------

#define FMB_MAX_CLAUSE_LITS 512u
#define FMB_MAX_CLAUSE_VARS 256u
#define FMB_MAX_DEPTH       200u

typedef struct {
  FmbLit lit[FMB_MAX_CLAUSE_LITS];
  u32    nlit;
  u32    nvar;
  u32    vid[FMB_MAX_CLAUSE_VARS];   // input variable id of each local variable
  u32    nvid;
  Term   memo_t[FMB_MAX_CLAUSE_LITS];
  u32    memo_v[FMB_MAX_CLAUSE_LITS];
  u32    nmemo;
  const char *bad;                   // a shape the builder does not read
} FmbFlat;

static FmbFlat g_fmb_flat;

static int fmb_term_eq(Term a, Term b, u32 depth) {
  if (a == b) {
    return 1;
  }
  if (depth > FMB_MAX_DEPTH || term_tag(a) != term_tag(b) || term_ext(a) != term_ext(b)) {
    return 0;
  }
  if (term_tag(a) != TAG_CTR) {
    return 0;
  }
  u32 n = term_ctr_n(a);
  if (term_ctr_n(b) != n) {
    return 0;
  }
  for (u32 i = 0; i < n; i++) {
    if (!fmb_term_eq(term_ctr_at(a, i), term_ctr_at(b, i), depth + 1u)) {
      return 0;
    }
  }
  return 1;
}

static u32 fmb_new_var(FmbFlat *f) {
  if (f->nvar >= FMB_MAX_CLAUSE_VARS) {
    f->bad = "a flat clause past 256 variables";
    return 0u;
  }
  return f->nvar++;
}

static FmbLit *fmb_push_lit(FmbFlat *f) {
  if (f->nlit >= FMB_MAX_CLAUSE_LITS) {
    f->bad = "a flat clause past 512 literals";
    return NULL;
  }
  FmbLit *l = &f->lit[f->nlit++];
  memset(l, 0, sizeof *l);
  return l;
}

// The local variable naming term t; definitions f(..) != z join the clause.
static u32 fmb_flat_term(FmbFlat *f, Term t, u32 depth) {
  if (f->bad) {
    return 0u;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0; i < f->nvid; i++) {
      if (f->vid[i] == id) {
        return i;
      }
    }
    // Input variables take the first local numbers (fmb_flatten maps
    // them all before any definition is made).
    f->bad = "an unnoted variable";
    return 0u;
  }
  if (term_tag(t) != TAG_CTR || depth > FMB_MAX_DEPTH) {
    f->bad = "a non-symbol term or one past depth 200";
    return 0u;
  }
  for (u32 i = 0; i < f->nmemo; i++) {
    if (fmb_term_eq(f->memo_t[i], t, 0u)) {
      return f->memo_v[i];
    }
  }
  u32 k = term_ctr_n(t);
  if (k > FMB_MAX_ARITY) {
    f->bad = "a function past arity 16";
    return 0u;
  }
  u32 args[FMB_MAX_ARITY];
  for (u32 i = 0; i < k; i++) {
    args[i] = fmb_flat_term(f, term_ctr_at(t, i), depth + 1u);
  }
  u32 z = fmb_new_var(f);
  FmbLit *l = fmb_push_lit(f);
  if (f->bad) {
    return 0u;
  }
  l->kind = FMB_K_FUN;
  l->neg = 1u;
  l->sym = fmb_sym(term_ext(t), k, 0);
  memcpy(l->a, args, k * sizeof(u32));
  l->a[k] = z;
  if (f->nmemo < FMB_MAX_CLAUSE_LITS) {
    f->memo_t[f->nmemo] = t;
    f->memo_v[f->nmemo] = z;
    f->nmemo++;
  }
  return z;
}

static void fmb_note_vars(FmbFlat *f, Term t, u32 depth) {
  if (f->bad) {
    return;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0; i < f->nvid; i++) {
      if (f->vid[i] == id) {
        return;
      }
    }
    if (f->nvid >= FMB_MAX_CLAUSE_VARS) {
      f->bad = "a clause past 256 variables";
      return;
    }
    f->vid[f->nvid++] = id;
    f->nvar = f->nvid;
    return;
  }
  if (term_tag(t) != TAG_CTR || depth > FMB_MAX_DEPTH) {
    f->bad = "a non-symbol term or one past depth 200";
    return;
  }
  u32 k = term_ctr_n(t);
  for (u32 i = 0; i < k; i++) {
    fmb_note_vars(f, term_ctr_at(t, i), depth + 1u);
  }
}

static void fmb_flat_atom(FmbFlat *f, Term a, int neg) {
  if (term_tag(a) != TAG_CTR) {
    f->bad = "a non-symbol atom";
    return;
  }
  u32 lab = term_ext(a);
  u32 k = term_ctr_n(a);
  if (fol_atom_is_eq(a)) {
    Term s = term_ctr_at(a, 0u), t = term_ctr_at(a, 1u);
    if (term_tag(s) == TAG_FVR && term_tag(t) == TAG_FVR) {
      FmbLit *l = fmb_push_lit(f);
      if (l != NULL) {
        l->kind = FMB_K_EQ;
        l->neg = (u8)neg;
        l->a[0] = fmb_flat_term(f, s, 0u);
        l->a[1] = fmb_flat_term(f, t, 0u);
      }
      return;
    }
    if (term_tag(s) == TAG_FVR) {
      Term x = s;
      s = t;
      t = x;
    }
    if (term_tag(s) != TAG_CTR || term_ctr_n(s) > FMB_MAX_ARITY) {
      f->bad = "an equation side the builder does not read";
      return;
    }
    u32 y = fmb_flat_term(f, t, 0u);
    u32 ks = term_ctr_n(s);
    u32 args[FMB_MAX_ARITY];
    for (u32 i = 0; i < ks; i++) {
      args[i] = fmb_flat_term(f, term_ctr_at(s, i), 1u);
    }
    FmbLit *l = fmb_push_lit(f);
    if (f->bad) {
      return;
    }
    l->kind = FMB_K_FUN;
    l->neg = (u8)neg;
    l->sym = fmb_sym(term_ext(s), ks, 0);
    memcpy(l->a, args, ks * sizeof(u32));
    l->a[ks] = y;
    return;
  }
  if (lab == PC_LAB_TRUE || lab == PC_LAB_FALSE) {
    if (k != 0u) {
      f->bad = "$true or $false with arguments";
      return;
    }
    FmbLit *l = fmb_push_lit(f);
    if (l != NULL) {
      l->kind = FMB_K_TRUE;
      l->neg = (u8)(neg ^ (lab == PC_LAB_FALSE));
    }
    return;
  }
  if (fol_is_connective(lab)) {
    f->bad = "a connective atom";
    return;
  }
  int pix = pc_ix_of(lab);
  if (pix >= 0 && g_fmb_pure != NULL && pix < g_fmb_pure_n &&
      (g_fmb_pure[pix] == 1u || g_fmb_pure[pix] == 2u)) {
    FmbLit *l = fmb_push_lit(f);
    if (l != NULL) {
      l->kind = FMB_K_TRUE;
      l->neg = (u8)(neg ^ (g_fmb_pure[pix] == 2u));
    }
    return;
  }
  if (k > FMB_MAX_ARITY) {
    f->bad = "a predicate past the builder's arity bound";
    return;
  }
  u32 args[FMB_MAX_ARITY];
  for (u32 i = 0; i < k; i++) {
    args[i] = fmb_flat_term(f, term_ctr_at(a, i), 1u);
  }
  FmbLit *l = fmb_push_lit(f);
  if (f->bad) {
    return;
  }
  l->kind = FMB_K_PRED;
  l->neg = (u8)neg;
  l->sym = fmb_sym(lab, k, 1);
  memcpy(l->a, args, k * sizeof(u32));
}

static int fmb_lit_same(const FmbLit *x, const FmbLit *y) {
  if (x->kind != y->kind || x->sym != y->sym) {
    return 0;
  }
  u32 n = fmb_lit_nargs(x);
  for (u32 i = 0; i < n; i++) {
    if (x->a[i] != y->a[i]) {
      return 0;
    }
  }
  return 1;
}

// Remove x != y by substitution, then false, duplicate and constant
// literals; 0 when the clause is a tautology.
static int fmb_simplify(FmbFlat *f) {
  for (;;) {
    int changed = 0;
    for (u32 i = 0; i < f->nlit; i++) {
      FmbLit *l = &f->lit[i];
      if (l->kind != FMB_K_EQ || !l->neg) {
        continue;
      }
      u32 x = l->a[0], y = l->a[1];
      f->lit[i] = f->lit[--f->nlit];
      if (x != y) {
        for (u32 j = 0; j < f->nlit; j++) {
          u32 n = fmb_lit_nargs(&f->lit[j]);
          for (u32 k = 0; k < n; k++) {
            if (f->lit[j].a[k] == x) {
              f->lit[j].a[k] = y;
            }
          }
        }
      }
      changed = 1;
      break;
    }
    if (!changed) {
      break;
    }
  }
  u32 m = 0;
  for (u32 i = 0; i < f->nlit; i++) {
    FmbLit *l = &f->lit[i];
    if (l->kind == FMB_K_TRUE) {
      if (!l->neg) {
        return 0;
      }
      continue;
    }
    if (l->kind == FMB_K_EQ && l->a[0] == l->a[1]) {
      return 0;
    }
    int drop = 0;
    for (u32 j = 0; j < m; j++) {
      if (fmb_lit_same(&f->lit[j], l)) {
        if (f->lit[j].neg != l->neg) {
          return 0;
        }
        drop = 1;
        break;
      }
    }
    if (!drop) {
      f->lit[m++] = *l;
    }
  }
  f->nlit = m;
  return 1;
}

// Variables of a literal subset as a bitset over the clause's variables.
typedef struct {
  u64 w[FMB_MAX_CLAUSE_VARS / 64u];
} FmbVset;

static void fmb_vset_lit(FmbVset *s, const FmbLit *l) {
  u32 n = fmb_lit_nargs(l);
  for (u32 k = 0; k < n; k++) {
    s->w[l->a[k] >> 6] |= 1ull << (l->a[k] & 63u);
  }
}

static u32 fmb_vset_count(const FmbVset *s) {
  u32 c = 0;
  for (u32 i = 0; i < FMB_MAX_CLAUSE_VARS / 64u; i++) {
    c += (u32)__builtin_popcountll(s->w[i]);
  }
  return c;
}

// Append a flat clause to the store, its variables renumbered densely.
static void fmb_store(const FmbLit *lits, u32 nl) {
  u32 map[FMB_MAX_CLAUSE_VARS];
  for (u32 i = 0; i < FMB_MAX_CLAUSE_VARS; i++) {
    map[i] = 0xFFFFFFFFu;
  }
  u32 nv = 0;
  u64 words = 2u;
  for (u32 i = 0; i < nl; i++) {
    words += 2u + fmb_lit_nargs(&lits[i]);
  }
  if (!cdcl_grow((void **)&g_fmb.cl_off, &g_fmb.cl_off_cap, (u64)g_fmb.ncl + 1u, sizeof(u64))) {
    tp_giveup("OOM in the finite model builder");
  }
  if (g_fmb.cl_n + words > g_fmb.cl_cap) {
    u64 ncap = (g_fmb.cl_cap == 0u) ? 65536u : 2u * g_fmb.cl_cap;
    while (ncap < g_fmb.cl_n + words) {
      ncap *= 2u;
    }
    u32 *nc = (u32 *)realloc(g_fmb.cl, (size_t)ncap * sizeof(u32));
    if (nc == NULL) {
      tp_giveup("OOM in the finite model builder");
    }
    g_fmb.cl = nc;
    g_fmb.cl_cap = ncap;
  }
  u64 at = g_fmb.cl_n;
  u32 *w = g_fmb.cl + at;
  u32 p = 2u;
  for (u32 i = 0; i < nl; i++) {
    const FmbLit *l = &lits[i];
    u32 n = fmb_lit_nargs(l);
    w[p++] = (u32)l->kind | ((u32)l->neg << 8);
    w[p++] = l->sym;
    for (u32 k = 0; k < n; k++) {
      u32 v = l->a[k];
      if (map[v] == 0xFFFFFFFFu) {
        map[v] = nv++;
      }
      w[p++] = map[v];
    }
  }
  w[0] = nv;
  w[1] = nl;
  g_fmb.cl_off[g_fmb.ncl++] = at;
  g_fmb.cl_n += p;
}

#define FMB_SPLIT_K 4.0

// Paradox's clause splitting, greedily: for each variable x the literals
// containing x form one part and the rest the other, joined by a fresh
// predicate over the variables they share; the cheapest split under
// FMB_SPLIT_K^vars is taken when it beats the clause, and both parts are
// split again.
static void fmb_split_store(FmbLit *lits, u32 nl, u32 depth) {
  FmbVset all;
  memset(&all, 0, sizeof all);
  for (u32 i = 0; i < nl; i++) {
    fmb_vset_lit(&all, &lits[i]);
  }
  u32 v = fmb_vset_count(&all);
  if (v <= 2u || nl < 2u || depth > 128u) {
    fmb_store(lits, nl);
    return;
  }
  double best = fmb_pow(FMB_SPLIT_K, v < 200u ? v : 200u);
  int best_x = -1;
  int best_lit = -1;
  for (u32 x = 0; x < FMB_MAX_CLAUSE_VARS; x++) {
    if (!(all.w[x >> 6] & (1ull << (x & 63u)))) {
      continue;
    }
    FmbVset sa, sb;
    memset(&sa, 0, sizeof sa);
    memset(&sb, 0, sizeof sb);
    u32 na = 0;
    for (u32 i = 0; i < nl; i++) {
      FmbVset li;
      memset(&li, 0, sizeof li);
      fmb_vset_lit(&li, &lits[i]);
      if (li.w[x >> 6] & (1ull << (x & 63u))) {
        fmb_vset_lit(&sa, &lits[i]);
        na++;
      } else {
        fmb_vset_lit(&sb, &lits[i]);
      }
    }
    if (na == nl) {
      continue;
    }
    u32 shared = 0;
    for (u32 i = 0; i < FMB_MAX_CLAUSE_VARS / 64u; i++) {
      shared += (u32)__builtin_popcountll(sa.w[i] & sb.w[i]);
    }
    if (shared > FMB_MAX_ARITY) {
      continue;
    }
    u32 va = fmb_vset_count(&sa), vb = fmb_vset_count(&sb);
    double cost = fmb_pow(FMB_SPLIT_K, va < 200u ? va : 200u) +
                  fmb_pow(FMB_SPLIT_K, vb < 200u ? vb : 200u);
    if (va < v && cost < best) {
      best = cost;
      best_x = (int)x;
    }
  }
  if (best_x < 0 && nl >= 3u && v > 4u) {
    for (u32 idx = 0; idx < nl; idx++) {
      FmbVset sa, sb;
      memset(&sa, 0, sizeof sa);
      memset(&sb, 0, sizeof sb);
      fmb_vset_lit(&sa, &lits[idx]);
      for (u32 i = 0; i < nl; i++) {
        if (i != idx) {
          fmb_vset_lit(&sb, &lits[i]);
        }
      }
      u32 shared = 0;
      for (u32 i = 0; i < FMB_MAX_CLAUSE_VARS / 64u; i++) {
        shared += (u32)__builtin_popcountll(sa.w[i] & sb.w[i]);
      }
      if (shared > FMB_MAX_ARITY) {
        continue;
      }
      u32 va = fmb_vset_count(&sa), vb = fmb_vset_count(&sb);
      double cost = fmb_pow(FMB_SPLIT_K, va < 200u ? va : 200u) +
                    fmb_pow(FMB_SPLIT_K, vb < 200u ? vb : 200u);
      if (va < v && vb < v && cost < best) {
        best = cost;
        best_lit = (int)idx;
      }
    }
  }
  int best_part = 0;
  u8 *part_a = NULL;
  if (best_x < 0 && best_lit < 0 && nl >= 4u && v > 6u) {
    // Greedy 2-partition: grow a half-clause from the smallest literal by adding
    // whichever remaining literal introduces the fewest new variables, keeping
    // the cut with minimum cost subject to shared <= FMB_MAX_ARITY.
    u8 *in_a = (u8 *)calloc(nl, 1u);
    u8 *best_in_a = (u8 *)calloc(nl, 1u);
    FmbVset *lvs = (FmbVset *)calloc(nl, sizeof(FmbVset));
    if (in_a != NULL && best_in_a != NULL && lvs != NULL) {
      u32 seed = 0u, seed_v = 0xFFFFFFFFu;
      for (u32 i = 0; i < nl; i++) {
        fmb_vset_lit(&lvs[i], &lits[i]);
        u32 lv = fmb_vset_count(&lvs[i]);
        if (lv < seed_v) {
          seed_v = lv;
          seed = i;
        }
      }
      in_a[seed] = 1u;
      FmbVset cur_a = lvs[seed];
      for (u32 step = 1u; step + 1u < nl; step++) {
        FmbVset cur_b;
        memset(&cur_b, 0, sizeof cur_b);
        for (u32 i = 0; i < nl; i++) {
          if (!in_a[i]) {
            for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
              cur_b.w[w] |= lvs[i].w[w];
            }
          }
        }
        u32 shared = 0u;
        for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
          shared += (u32)__builtin_popcountll(cur_a.w[w] & cur_b.w[w]);
        }
        if (shared <= FMB_MAX_ARITY) {
          u32 va = fmb_vset_count(&cur_a), vb = fmb_vset_count(&cur_b);
          double cost = fmb_pow(FMB_SPLIT_K, va < 200u ? va : 200u) +
                        fmb_pow(FMB_SPLIT_K, vb < 200u ? vb : 200u);
          if (va < v && vb < v && cost < best) {
            best = cost;
            best_part = 1;
            memcpy(best_in_a, in_a, nl);
          }
        }
        // Pick next unpicked literal adding the fewest new variables to cur_a.
        u32 next_i = nl, best_add = 0xFFFFFFFFu;
        for (u32 i = 0; i < nl; i++) {
          if (in_a[i]) {
            continue;
          }
          u32 add = 0u;
          for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
            add += (u32)__builtin_popcountll(lvs[i].w[w] & ~cur_a.w[w]);
          }
          if (add < best_add) {
            best_add = add;
            next_i = i;
          }
        }
        if (next_i == nl) {
          break;
        }
        in_a[next_i] = 1u;
        for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
          cur_a.w[w] |= lvs[next_i].w[w];
        }
      }
      if (best_part) {
        part_a = best_in_a;
        best_in_a = NULL;
      }
    }
    free(in_a);
    free(best_in_a);
    free(lvs);
  }
  if (best_x < 0 && best_lit < 0 && !best_part) {
    fmb_store(lits, nl);
    return;
  }
  FmbLit *pa = (FmbLit *)malloc((size_t)(nl + 1u) * sizeof(FmbLit));
  FmbLit *pb = (FmbLit *)malloc((size_t)(nl + 1u) * sizeof(FmbLit));
  if (pa == NULL || pb == NULL) {
    free(part_a);
    tp_giveup("OOM in the finite model builder");
  }
  u32 na = 0, nb = 0;
  FmbVset sa, sb;
  memset(&sa, 0, sizeof sa);
  memset(&sb, 0, sizeof sb);
  if (best_x >= 0) {
    u32 x = (u32)best_x;
    for (u32 i = 0; i < nl; i++) {
      FmbVset li;
      memset(&li, 0, sizeof li);
      fmb_vset_lit(&li, &lits[i]);
      if (li.w[x >> 6] & (1ull << (x & 63u))) {
        pa[na++] = lits[i];
        fmb_vset_lit(&sa, &lits[i]);
      } else {
        pb[nb++] = lits[i];
        fmb_vset_lit(&sb, &lits[i]);
      }
    }
  } else if (best_lit >= 0) {
    u32 idx = (u32)best_lit;
    pa[na++] = lits[idx];
    fmb_vset_lit(&sa, &lits[idx]);
    for (u32 i = 0; i < nl; i++) {
      if (i != idx) {
        pb[nb++] = lits[i];
        fmb_vset_lit(&sb, &lits[i]);
      }
    }
  } else {
    for (u32 i = 0; i < nl; i++) {
      if (part_a[i]) {
        pa[na++] = lits[i];
        fmb_vset_lit(&sa, &lits[i]);
      } else {
        pb[nb++] = lits[i];
        fmb_vset_lit(&sb, &lits[i]);
      }
    }
  }
  free(part_a);
  FmbLit q;
  memset(&q, 0, sizeof q);
  q.kind = FMB_K_PRED;
  u32 k = 0;
  for (u32 y = 0; y < FMB_MAX_CLAUSE_VARS && k < FMB_MAX_ARITY; y++) {
    u64 bit = 1ull << (y & 63u);
    if ((sa.w[y >> 6] & bit) && (sb.w[y >> 6] & bit)) {
      q.a[k++] = y;
    }
  }
  u32 shared = 0;
  for (u32 i = 0; i < FMB_MAX_CLAUSE_VARS / 64u; i++) {
    shared += (u32)__builtin_popcountll(sa.w[i] & sb.w[i]);
  }
  if (shared > FMB_MAX_ARITY) {
    free(pa);
    free(pb);
    fmb_store(lits, nl);
    return;
  }
  q.sym = fmb_new_sym(0xFFFFFFFFu, k, 1, 1);
  q.neg = 0u;
  pa[na++] = q;
  q.neg = 1u;
  pb[nb++] = q;
  fmb_split_store(pa, na, depth + 1u);
  fmb_split_store(pb, nb, depth + 1u);
  free(pa);
  free(pb);
}

// Variable elimination before the partition search: the literals that
// contain x leave the clause with a fresh predicate over the variables they
// share with the rest, the x of least width first (min-degree order), until
// no elimination narrows the clause.  Each step removes x from the clause,
// so a chain of definitions narrows one variable at a time.
static void fmb_split_elim(FmbLit *lits, u32 nl, u32 depth) {
  FmbLit *cur = (FmbLit *)malloc((size_t)(nl + 1u) * sizeof(FmbLit));
  FmbLit *pa = (FmbLit *)malloc((size_t)(nl + 1u) * sizeof(FmbLit));
  FmbVset *lv = (FmbVset *)malloc((size_t)(nl + 1u) * sizeof(FmbVset));
  if (cur == NULL || pa == NULL || lv == NULL) {
    tp_giveup("OOM in the finite model builder");
  }
  memcpy(cur, lits, (size_t)nl * sizeof(FmbLit));
  u32 n = nl;
  for (;;) {
    FmbVset all;
    memset(&all, 0, sizeof all);
    for (u32 i = 0; i < n; i++) {
      memset(&lv[i], 0, sizeof lv[i]);
      fmb_vset_lit(&lv[i], &cur[i]);
      for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
        all.w[w] |= lv[i].w[w];
      }
    }
    u32 v = fmb_vset_count(&all);
    if (v <= 3u || n < 2u || depth > 256u) {
      break;
    }
    int best_x = -1;
    u32 best_va = 0, best_sh = 0;
    for (u32 x = 0; x < FMB_MAX_CLAUSE_VARS; x++) {
      u64 bit = 1ull << (x & 63u);
      if (!(all.w[x >> 6] & bit)) {
        continue;
      }
      FmbVset sa, sb;
      memset(&sa, 0, sizeof sa);
      memset(&sb, 0, sizeof sb);
      u32 na = 0;
      for (u32 i = 0; i < n; i++) {
        FmbVset *d = (lv[i].w[x >> 6] & bit) ? &sa : &sb;
        na += (d == &sa);
        for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
          d->w[w] |= lv[i].w[w];
        }
      }
      if (na == n) {
        continue;
      }
      u32 va = fmb_vset_count(&sa), sh = 0;
      for (u32 w = 0; w < FMB_MAX_CLAUSE_VARS / 64u; w++) {
        sh += (u32)__builtin_popcountll(sa.w[w] & sb.w[w]);
      }
      if (sh > FMB_MAX_ARITY || va >= v) {
        continue;
      }
      if (best_x < 0 || va < best_va || (va == best_va && sh < best_sh)) {
        best_x = (int)x;
        best_va = va;
        best_sh = sh;
      }
    }
    if (best_x < 0) {
      break;
    }
    u32 x = (u32)best_x;
    u64 bit = 1ull << (x & 63u);
    FmbVset sa, sb;
    memset(&sa, 0, sizeof sa);
    memset(&sb, 0, sizeof sb);
    u32 na = 0, nb = 0;
    for (u32 i = 0; i < n; i++) {
      if (lv[i].w[x >> 6] & bit) {
        pa[na++] = cur[i];
        fmb_vset_lit(&sa, &cur[i]);
      } else {
        cur[nb++] = cur[i];
        fmb_vset_lit(&sb, &cur[i]);
      }
    }
    FmbLit q;
    memset(&q, 0, sizeof q);
    q.kind = FMB_K_PRED;
    u32 k = 0;
    for (u32 y = 0; y < FMB_MAX_CLAUSE_VARS; y++) {
      u64 b = 1ull << (y & 63u);
      if ((sa.w[y >> 6] & b) && (sb.w[y >> 6] & b)) {
        q.a[k++] = y;
      }
    }
    q.sym = fmb_new_sym(0xFFFFFFFFu, k, 1, 1);
    q.neg = 0u;
    pa[na++] = q;
    q.neg = 1u;
    cur[nb++] = q;
    n = nb;
    fmb_split_elim(pa, na, depth + 1u);
  }
  fmb_split_store(cur, n, depth);
  free(cur);
  free(pa);
  free(lv);
}

// Flatten, simplify and split one input clause into the store; the reason
// when the clause has a shape the builder does not read, else NULL.
static const char *fmb_flatten(const FolClause *c) {
  FmbFlat *f = &g_fmb_flat;
  f->nlit = f->nvar = f->nvid = f->nmemo = 0u;
  f->bad = NULL;
  for (u32 j = 0; j < c->n_lits; j++) {
    fmb_note_vars(f, c->lits[j].atom, 0u);
  }
  for (u32 j = 0; j < c->n_lits && !f->bad; j++) {
    fmb_flat_atom(f, c->lits[j].atom, c->lits[j].sign != 0u);
  }
  if (f->bad) {
    return f->bad;
  }
  if (fmb_simplify(f)) {
    fmb_split_elim(f->lit, f->nlit, 0u);
  }
  return NULL;
}

// --- grounding -------------------------------------------------------------

fn u32 fmb_cells(const FmbSym *s, u32 n) {
  double c = fmb_pow((double)n, s->arity) * (s->pred ? 1.0 : (double)n);
  return (u32)c;
}

// The cost of going from size n - 1 to n: new ground literals and cells.
static void fmb_estimate(u32 n, double *lits, double *cells) {
  double l = 0.0, c = 0.0;
  for (u32 i = 0; i < g_fmb.ncl; i++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[i];
    double inst = fmb_pow((double)n, w[0]) - ((n > 1u) ? fmb_pow((double)(n - 1u), w[0]) : 0.0);
    if (w[0] == 0u) {
      inst = (n == 1u) ? 1.0 : 0.0;
    }
    l += inst * (double)w[1];
  }
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    const FmbSym *s = &g_fmb.sym[i];
    double cn = fmb_pow((double)n, s->arity);
    double co = (n > 1u) ? fmb_pow((double)(n - 1u), s->arity) : 0.0;
    if (s->pred) {
      c += cn - co;
    } else {
      c += cn * n - co * (n - 1u);
      l += (cn - co) * (double)n * (double)(n - 1u) + co * 2.0 * (double)(n - 1u);
      l += cn * (double)(n + 1u);
    }
  }
  *lits = l;
  *cells = c;
}

// Rebuild every symbol's cell table for size n, keeping the variables of
// the cells of size n - 1.
static int fmb_tables(u32 n) {
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    FmbSym *s = &g_fmb.sym[i];
    u32 vals = s->pred ? 1u : n;
    u32 ntup = (u32)fmb_pow((double)n, s->arity);
    u32 *nt = (u32 *)malloc(((size_t)ntup * vals + 1u) * sizeof(u32));
    if (nt == NULL) {
      return 0;
    }
    u32 e[FMB_MAX_ARITY];
    memset(e, 0, sizeof e);
    u32 ovals = s->pred ? 1u : n - 1u;
    for (u32 t = 0; t < ntup; t++) {
      int old = (n > 1u);
      u32 oix = 0;
      for (u32 k = 0; k < s->arity; k++) {
        if (e[k] == n - 1u) {
          old = 0;
        }
        oix = oix * (n - 1u) + e[k];
      }
      for (u32 d = 0; d < vals; d++) {
        u32 v;
        if (old && d < ovals) {
          v = s->tab[oix * ovals + d];
        } else {
          v = cdcl_new_var(g_fmb.sat);
          if (v == CDCL_NONE) {
            free(nt);
            return 0;
          }
        }
        nt[t * vals + d] = v;
      }
      for (u32 k = s->arity; k-- > 0;) {
        if (++e[k] < n) {
          break;
        }
        e[k] = 0;
      }
    }
    free(s->tab);
    s->tab = nt;
  }
  return 1;
}

static CdclLit *g_fmb_buf = NULL;
static u32      g_fmb_buf_cap = 0u;

static int fmb_add(const CdclLit *l, u32 n) {
  g_fmb.lits += n;
  cdcl_add_clause(g_fmb.sat, l, n);
  return !g_fmb.sat->oom;
}

// The instances of the stored clauses that mention element n - 1 (all of
// them at n = 1).  0 when memory or the wall stops it.
static int fmb_ground(u32 n) {
  if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, FMB_MAX_CLAUSE_LITS * 4u, sizeof(CdclLit))) {
    return 0;
  }
  u64 tick = 0;
  for (u32 ci = 0; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    u32 nv = w[0], nl = w[1];
    if (nv == 0u && n > 1u) {
      continue;
    }
    u32 e[FMB_MAX_CLAUSE_VARS];
    memset(e, 0, nv * sizeof(u32));
    for (;;) {
      int fresh = (n == 1u);
      for (u32 k = 0; k < nv && !fresh; k++) {
        if (e[k] == n - 1u) {
          fresh = 1;
        }
      }
      if (fresh) {
        if ((++tick & 0xFFFFu) == 0u && fmb_poll(NULL)) {
          return 0;
        }
        u32 m = 0, p = 2u;
        int sat = 0;
        for (u32 i = 0; i < nl; i++) {
          u32 kind = w[p] & 0xFFu, neg = (w[p] >> 8) & 1u;
          const FmbSym *s = &g_fmb.sym[w[p + 1u]];
          const u32 *a = w + p + 2u;
          switch (kind) {
            case FMB_K_PRED: {
              u32 ix = 0;
              for (u32 k = 0; k < s->arity; k++) {
                ix = ix * n + e[a[k]];
              }
              g_fmb_buf[m++] = cdcl_lit(s->tab[ix], (int)neg);
              p += 2u + s->arity;
              break;
            }
            case FMB_K_FUN: {
              u32 ix = 0;
              for (u32 k = 0; k < s->arity; k++) {
                ix = ix * n + e[a[k]];
              }
              g_fmb_buf[m++] = cdcl_lit(s->tab[ix * n + e[a[s->arity]]], (int)neg);
              p += 3u + s->arity;
              break;
            }
            case FMB_K_EQ: {
              if ((e[a[0]] == e[a[1]]) != (neg != 0u)) {
                sat = 1;
              }
              p += 4u;
              break;
            }
            default:
              p += 2u;
              break;
          }
        }
        if (!sat && !fmb_add(g_fmb_buf, m)) {
          return 0;
        }
        if (!g_fmb.sat->ok) {
          return 1;
        }
      }
      int done = 1;
      for (u32 k = nv; k-- > 0;) {
        if (++e[k] < n) {
          done = 0;
          break;
        }
        e[k] = 0;
      }
      if (done) {
        break;
      }
    }
  }
  return 1;
}

// Functionality for the cells and values new at size n, totality for
// every cell under the size's assumption, and the least-number heuristic
// for the constants against element n - 1.
static int fmb_axioms(u32 n, CdclLit act) {
  if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, (u64)n + FMB_MAX_CLAUSE_LITS + 2u, sizeof(CdclLit))) {
    return 0;
  }
  u32 nconst = 0;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    FmbSym *s = &g_fmb.sym[i];
    if (s->pred) {
      continue;
    }
    u32 ntup = (u32)fmb_pow((double)n, s->arity);
    u32 e[FMB_MAX_ARITY];
    memset(e, 0, sizeof e);
    for (u32 t = 0; t < ntup; t++) {
      int fresh = (n == 1u);
      for (u32 k = 0; k < s->arity; k++) {
        if (e[k] == n - 1u) {
          fresh = 1;
        }
      }
      const u32 *cell = s->tab + (size_t)t * n;
      for (u32 d2 = fresh ? 1u : n - 1u; d2 < n; d2++) {
        for (u32 d1 = 0; d1 < d2; d1++) {
          CdclLit b[2] = { cdcl_lit(cell[d1], 1), cdcl_lit(cell[d2], 1) };
          if (!fmb_add(b, 2u)) {
            return 0;
          }
        }
      }
      for (u32 d = 0; d < n; d++) {
        g_fmb_buf[d] = cdcl_lit(cell[d], 0);
      }
      g_fmb_buf[n] = act ^ 1u;
      if (!fmb_add(g_fmb_buf, n + 1u)) {
        return 0;
      }
      for (u32 k = s->arity; k-- > 0;) {
        if (++e[k] < n) {
          break;
        }
        e[k] = 0;
      }
    }
    if (s->arity != 0u) {
      continue;
    }
    // Constant number nconst: c_i = n-1 is out when i < n-1, and needs an
    // earlier constant at n-2 otherwise (the first 4n constants only).
    u32 ci = nconst++;
    if (n < 2u || ci > 4u * n + 8u) {
      continue;
    }
    if (ci < n - 1u) {
      CdclLit u = cdcl_lit(s->tab[n - 1u], 1);
      if (!fmb_add(&u, 1u)) {
        return 0;
      }
      continue;
    }
    if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, (u64)ci + 2u, sizeof(CdclLit))) {
      return 0;
    }
    u32 m = 0;
    g_fmb_buf[m++] = cdcl_lit(s->tab[n - 1u], 1);
    for (u32 j = 0; j < i; j++) {
      const FmbSym *r = &g_fmb.sym[j];
      if (!r->pred && r->arity == 0u) {
        g_fmb_buf[m++] = cdcl_lit(r->tab[n - 2u], 0);
      }
    }
    if (!fmb_add(g_fmb_buf, m)) {
      return 0;
    }
  }
  // Extend least-number symmetry breaking to unary (and diagonal binary)
  // function cells when few constants exist: for a fixed prefix ordering
  // c_0..c_{C-1}, f_0(0)..f_{U-1}(0), g_0(0,0).., f_0(1).., every cell t_k
  // with max argument A satisfies: t_k = d (for d >= A + 2) => some earlier
  // cell t_j (j < k) equals d - 1.
  if (n >= 3u && nconst <= 32u) {
    const u32 *cells[128];
    u32 ncells = 0u;
    for (u32 j = 0; j < g_fmb.nsym && ncells < 128u; j++) {
      const FmbSym *r = &g_fmb.sym[j];
      if (!r->pred && r->arity == 0u) {
        cells[ncells++] = r->tab;
      }
    }
    u32 nunary = 0u;
    for (u32 j = 0; j < g_fmb.nsym; j++) {
      if (!g_fmb.sym[j].pred && g_fmb.sym[j].arity == 1u) {
        nunary++;
      }
    }
    for (u32 a = 0; a + 2u < n && ncells < 128u; a++) {
      for (u32 j = 0; j < g_fmb.nsym && ncells < 128u; j++) {
        const FmbSym *r = &g_fmb.sym[j];
        if (r->pred || r->split) {
          continue;
        }
        const u32 *tab = NULL;
        if (r->arity == 1u) {
          tab = r->tab + (size_t)a * n;
        } else if (r->arity == 2u && nunary < 4u) {
          tab = r->tab + (size_t)(a * n + a) * n;
        }
        if (tab == NULL) {
          continue;
        }
        if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, (u64)ncells + 2u, sizeof(CdclLit))) {
          return 0;
        }
        u32 m = 0u;
        g_fmb_buf[m++] = cdcl_lit(tab[n - 1u], 1);
        for (u32 k = 0u; k < ncells; k++) {
          g_fmb_buf[m++] = cdcl_lit(cells[k][n - 2u], 0);
        }
        if (!fmb_add(g_fmb_buf, m)) {
          return 0;
        }
        cells[ncells++] = tab;
      }
    }
  }
  return 1;
}

// --- the check: original formulas over the found tables --------------------

typedef struct {
  Term f;
  u32  state;
  u32  var;
  i32  saved;
  u32  elt;
  int  left;
} FmbEvFrame;

typedef struct {
  Term t;
  u32  i;
} FmbTmFrame;

static FmbEvFrame *g_fmb_ev = NULL;
static u32         g_fmb_ev_cap = 0u;
static FmbTmFrame *g_fmb_tm = NULL;
static u32         g_fmb_tm_cap = 0u;
static u32        *g_fmb_tv = NULL;
static u32         g_fmb_tv_cap = 0u;
static i32        *g_fmb_env = NULL;
static u32         g_fmb_env_cap = 0u;
static FmbSym    **g_fmb_pc = NULL;   // pc symbol index -> its table, NULL: default

// A symbol's value at the argument tuple: element (function) or truth.
static u32 fmb_table(const FmbSym *s, const u32 *args, u32 k, u32 n) {
  if (s == NULL || s->val == NULL) {
    return 0u;
  }
  u32 ix = 0;
  for (u32 i = 0; i < k; i++) {
    ix = ix * n + args[i];
  }
  return s->val[ix];
}

// The element term t denotes, or 0xFFFFFFFF on a shape the check does not
// read.  Explicit stacks: any depth.
static u32 fmb_eval_term(Term t, u32 n, double *work) {
  u32 nt = 0, nv = 0;
  if (!cdcl_grow((void **)&g_fmb_tm, &g_fmb_tm_cap, 1u, sizeof(FmbTmFrame))) {
    return 0xFFFFFFFFu;
  }
  g_fmb_tm[nt++] = (FmbTmFrame){ t, 0u };
  while (nt > 0u) {
    FmbTmFrame *fr = &g_fmb_tm[nt - 1u];
    *work += 1.0;
    if (term_tag(fr->t) == TAG_FVR) {
      u32 id = term_ext(fr->t);
      if (id >= g_fmb_env_cap || g_fmb_env[id] < 0) {
        return 0xFFFFFFFFu;
      }
      if (!cdcl_grow((void **)&g_fmb_tv, &g_fmb_tv_cap, (u64)nv + 1u, sizeof(u32))) {
        return 0xFFFFFFFFu;
      }
      g_fmb_tv[nv++] = (u32)g_fmb_env[id];
      nt--;
      continue;
    }
    if (term_tag(fr->t) != TAG_CTR) {
      return 0xFFFFFFFFu;
    }
    u32 k = term_ctr_n(fr->t);
    if (fr->i < k) {
      Term c = term_ctr_at(fr->t, fr->i);
      fr->i++;
      if (!cdcl_grow((void **)&g_fmb_tm, &g_fmb_tm_cap, (u64)nt + 1u, sizeof(FmbTmFrame))) {
        return 0xFFFFFFFFu;
      }
      g_fmb_tm[nt++] = (FmbTmFrame){ c, 0u };
      continue;
    }
    int ix = pc_ix_of(term_ext(fr->t));
    if (ix < 0) {
      return 0xFFFFFFFFu;
    }
    u32 v = fmb_table(g_fmb_pc[ix], g_fmb_tv + nv - k, k, n);
    nv -= k;
    if (!cdcl_grow((void **)&g_fmb_tv, &g_fmb_tv_cap, (u64)nv + 1u, sizeof(u32))) {
      return 0xFFFFFFFFu;
    }
    g_fmb_tv[nv++] = v;
    nt--;
  }
  return g_fmb_tv[0];
}

// The truth of an atom under the environment: 1 / 0, -1 unreadable.
static int fmb_eval_atom(Term a, u32 n, double *work) {
  u32 lab = term_ext(a);
  u32 k = term_ctr_n(a);
  switch (lab) {
    case PC_LAB_TRUE:
      return (k == 0u) ? 1 : -1;
    case PC_LAB_FALSE:
      return (k == 0u) ? 0 : -1;
    case PC_LAB_EQ: {
      if (k != 2u) {
        return -1;
      }
      u32 x = fmb_eval_term(term_ctr_at(a, 0u), n, work);
      u32 y = fmb_eval_term(term_ctr_at(a, 1u), n, work);
      if (x == 0xFFFFFFFFu || y == 0xFFFFFFFFu) {
        return -1;
      }
      return x == y;
    }
    default: {
      int ix = pc_ix_of(lab);
      if (ix >= 0 && g_fmb_pure != NULL && ix < g_fmb_pure_n &&
          (g_fmb_pure[ix] == 1u || g_fmb_pure[ix] == 2u)) {
        int pv = (g_fmb_pure[ix] == 1u) ? 1 : 0;
        return g_fmb_corrupt ? !pv : pv;
      }
      if (ix < 0 || k > FMB_MAX_ARITY) {
        return -1;
      }
      u32 args[FMB_MAX_ARITY];
      for (u32 i = 0; i < k; i++) {
        args[i] = fmb_eval_term(term_ctr_at(a, i), n, work);
        if (args[i] == 0xFFFFFFFFu) {
          return -1;
        }
      }
      return (int)fmb_table(g_fmb_pc[ix], args, k, n);
    }
  }
}

// The truth of a closed formula in the model of size n: 1 / 0, -1 when it
// cannot be read or the work budget runs out.  Quantifiers range over the
// domain; connectives short-circuit.  Explicit stacks: any depth.
static int fmb_eval_flat(Term f, u32 n, double *work) {
  u32 nf = 0;
  int r = -1;
  if (!cdcl_grow((void **)&g_fmb_ev, &g_fmb_ev_cap, 1u, sizeof(FmbEvFrame))) {
    return -1;
  }
  g_fmb_ev[nf++] = (FmbEvFrame){ f, 0u, 0u, 0, 0u, 0 };
  while (nf > 0u) {
    if (*work > FMB_EVAL_BUDGET) {
      return -1;
    }
    FmbEvFrame *fr = &g_fmb_ev[nf - 1u];
    *work += 1.0;
    if (term_tag(fr->f) != TAG_CTR) {
      return -1;
    }
    u32 lab = term_ext(fr->f);
    Term child = 0;
    switch (lab) {
      case FOL_LAB_NOT:
        if (fr->state == 0u) {
          fr->state = 1u;
          child = term_ctr_at(fr->f, 0u);
        } else {
          r = (r < 0) ? -1 : !r;
          nf--;
        }
        break;
      case FOL_LAB_AND: case FOL_LAB_OR: case FOL_LAB_IMP: case FOL_LAB_IFF:
        if (fr->state == 0u) {
          fr->state = 1u;
          child = term_ctr_at(fr->f, 0u);
        } else if (fr->state == 1u) {
          if (r < 0) {
            return -1;
          }
          if ((lab == FOL_LAB_AND && !r) || (lab == FOL_LAB_OR && r)) {
            nf--;
          } else if (lab == FOL_LAB_IMP && !r) {
            r = 1;
            nf--;
          } else {
            fr->left = r;
            fr->state = 2u;
            child = term_ctr_at(fr->f, 1u);
          }
        } else {
          if (r < 0) {
            return -1;
          }
          if (lab == FOL_LAB_IFF) {
            r = (fr->left == r);
          }
          nf--;
        }
        break;
      case FOL_LAB_ALL: case FOL_LAB_EX: {
        int all = (lab == FOL_LAB_ALL);
        if (fr->state == 0u) {
          Term v = term_ctr_at(fr->f, 0u);
          if (term_tag(v) != TAG_FVR) {
            return -1;
          }
          u32 id = term_ext(v);
          if (id >= g_fmb_env_cap) {
            u32 old = g_fmb_env_cap;
            if (!cdcl_grow((void **)&g_fmb_env, &g_fmb_env_cap, (u64)id + 1u, sizeof(i32))) {
              return -1;
            }
            for (u32 i = old; i < g_fmb_env_cap; i++) {
              g_fmb_env[i] = -1;
            }
          }
          fr->var = id;
          fr->saved = g_fmb_env[id];
          fr->elt = 0u;
          fr->state = 1u;
          g_fmb_env[id] = 0;
          child = term_ctr_at(fr->f, 1u);
        } else {
          if (r < 0) {
            return -1;
          }
          if (all ? !r : r) {
            g_fmb_env[fr->var] = fr->saved;
            nf--;
          } else if (++fr->elt == n) {
            r = all ? 1 : 0;
            g_fmb_env[fr->var] = fr->saved;
            nf--;
          } else {
            g_fmb_env[fr->var] = (i32)fr->elt;
            child = term_ctr_at(fr->f, 1u);
          }
        }
        break;
      }
      default:
        r = fmb_eval_atom(fr->f, n, work);
        if (r < 0) {
          return -1;
        }
        nf--;
        break;
    }
    if (child != 0) {
      if (!cdcl_grow((void **)&g_fmb_ev, &g_fmb_ev_cap, (u64)nf + 1u, sizeof(FmbEvFrame))) {
        return -1;
      }
      g_fmb_ev[nf++] = (FmbEvFrame){ child, 0u, 0u, 0, 0u, 0 };
    }
  }
  return r;
}

// The same truth, faster: a block of like quantifiers over a conjunction
// (?) or disjunction (!) is searched by backtracking, each part tested as
// soon as the block variables it mentions are bound (a NLP conjecture
// binds 12 variables over 40 conjuncts: 6^12 bindings blind, a few
// hundred this way).  Recursive, so formulas past FMB_EVAL_DEPTH levels
// return -2 and take fmb_eval_flat.
#define FMB_EVAL_DEPTH 4000u
#define FMB_BLOCK_VARS 64u

typedef struct {
  Term f;
  u8   neg;
  u32  level;   // 1 + the last block variable it mentions; 0: none
} FmbPart;

typedef struct {
  Term f;       // the block's first quantifier
  u32  ids, k;  // block variables in g_fmb_bids
  u32  parts, np;
  Term body;
  u8   split;   // 0: no part structure (body evaluated whole)
} FmbBlock;

static FmbPart  *g_fmb_parts = NULL;
static u32       g_fmb_nparts = 0u, g_fmb_parts_cap = 0u;
static u32      *g_fmb_bids = NULL;
static u32       g_fmb_nbids = 0u, g_fmb_bids_cap = 0u;
static FmbBlock *g_fmb_blocks = NULL;
static u32       g_fmb_nblocks = 0u, g_fmb_blocks_cap = 0u;
static u32      *g_fmb_bhash = NULL;   // block index + 1 by Term
static u32       g_fmb_bhash_cap = 0u;

static void fmb_blocks_reset(void) {
  g_fmb_nparts = g_fmb_nbids = g_fmb_nblocks = 0u;
  if (g_fmb_bhash != NULL) {
    memset(g_fmb_bhash, 0, g_fmb_bhash_cap * sizeof(u32));
  }
}

// 1 + the index of the last block variable occurring free in t (formula
// or term), k when a binder inside rebinds one, or the walk is too deep.
static u32 fmb_part_level(Term t, const u32 *ids, u32 k, u32 depth) {
  if (depth > 200u) {
    return k;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = k; i-- > 0;) {
      if (ids[i] == id) {
        return i + 1u;
      }
    }
    return 0u;
  }
  if (term_tag(t) != TAG_CTR) {
    return k;
  }
  u32 lab = term_ext(t);
  u32 nk = term_ctr_n(t);
  u32 first = 0u, lv = 0u;
  if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
    Term v = term_ctr_at(t, 0u);
    for (u32 i = 0; i < k; i++) {
      if (term_tag(v) == TAG_FVR && ids[i] == term_ext(v)) {
        return k;
      }
    }
    first = 1u;
  }
  for (u32 i = first; i < nk; i++) {
    u32 c = fmb_part_level(term_ctr_at(t, i), ids, k, depth + 1u);
    if (c > lv) {
      lv = c;
    }
    if (lv == k) {
      break;
    }
  }
  return lv;
}

static int fmb_push_part(Term f, int neg) {
  if (!cdcl_grow((void **)&g_fmb_parts, &g_fmb_parts_cap, (u64)g_fmb_nparts + 1u, sizeof(FmbPart))) {
    return 0;
  }
  g_fmb_parts[g_fmb_nparts++] = (FmbPart){ f, (u8)neg, 0u };
  return 1;
}

// The parts of an AND chain (exists) or an OR / => chain (forall).
static int fmb_collect_parts(Term f, int exists, int neg, u32 depth) {
  if (depth < 200u && term_tag(f) == TAG_CTR) {
    u32 lab = term_ext(f);
    if (!neg && ((exists && lab == FOL_LAB_AND) || (!exists && lab == FOL_LAB_OR))) {
      return fmb_collect_parts(term_ctr_at(f, 0u), exists, 0, depth + 1u) &&
             fmb_collect_parts(term_ctr_at(f, 1u), exists, 0, depth + 1u);
    }
    if (!neg && !exists && lab == FOL_LAB_IMP) {
      return fmb_collect_parts(term_ctr_at(f, 0u), exists, 1, depth + 1u) &&
             fmb_collect_parts(term_ctr_at(f, 1u), exists, 0, depth + 1u);
    }
    if (lab == FOL_LAB_NOT) {
      return fmb_collect_parts(term_ctr_at(f, 0u), exists, !neg, depth + 1u);
    }
    if (neg && ((exists && lab == FOL_LAB_OR) || (!exists && lab == FOL_LAB_AND))) {
      return fmb_collect_parts(term_ctr_at(f, 0u), exists, 1, depth + 1u) &&
             fmb_collect_parts(term_ctr_at(f, 1u), exists, 1, depth + 1u);
    }
  }
  return fmb_push_part(f, neg);
}

static int fmb_part_cmp(const void *a, const void *b) {
  const FmbPart *x = (const FmbPart *)a, *y = (const FmbPart *)b;
  if (x->level != y->level) {
    return (x->level < y->level) ? -1 : 1;
  }
  return 0;
}

// The block that starts at quantifier f (built once, cached by term).
static const FmbBlock *fmb_block_of(Term f) {
  if (g_fmb_nblocks * 2u + 2u > g_fmb_bhash_cap) {
    u32 ncap = (g_fmb_bhash_cap == 0u) ? 1024u : 2u * g_fmb_bhash_cap;
    u32 *nh = (u32 *)calloc(ncap, sizeof(u32));
    if (nh == NULL) {
      return NULL;
    }
    for (u32 b = 0; b < g_fmb_nblocks; b++) {
      u32 sl = (u32)(((u64)g_fmb_blocks[b].f * 0x9E3779B97F4A7C15ull) >> 32) & (ncap - 1u);
      while (nh[sl] != 0u) {
        sl = (sl + 1u) & (ncap - 1u);
      }
      nh[sl] = b + 1u;
    }
    free(g_fmb_bhash);
    g_fmb_bhash = nh;
    g_fmb_bhash_cap = ncap;
  }
  u32 sl = (u32)(((u64)f * 0x9E3779B97F4A7C15ull) >> 32) & (g_fmb_bhash_cap - 1u);
  while (g_fmb_bhash[sl] != 0u) {
    if (g_fmb_blocks[g_fmb_bhash[sl] - 1u].f == f) {
      return &g_fmb_blocks[g_fmb_bhash[sl] - 1u];
    }
    sl = (sl + 1u) & (g_fmb_bhash_cap - 1u);
  }
  if (!cdcl_grow((void **)&g_fmb_blocks, &g_fmb_blocks_cap, (u64)g_fmb_nblocks + 1u, sizeof(FmbBlock)) ||
      !cdcl_grow((void **)&g_fmb_bids, &g_fmb_bids_cap, (u64)g_fmb_nbids + FMB_BLOCK_VARS, sizeof(u32))) {
    return NULL;
  }
  u32 lab = term_ext(f);
  FmbBlock b;
  memset(&b, 0, sizeof b);
  b.f = f;
  b.ids = g_fmb_nbids;
  Term g = f;
  int dup = 0;
  while (term_tag(g) == TAG_CTR && term_ext(g) == lab && b.k < FMB_BLOCK_VARS) {
    Term v = term_ctr_at(g, 0u);
    if (term_tag(v) != TAG_FVR) {
      return NULL;
    }
    for (u32 i = 0; i < b.k; i++) {
      if (g_fmb_bids[b.ids + i] == term_ext(v)) {
        dup = 1;
      }
    }
    if (dup) {
      break;
    }
    g_fmb_bids[b.ids + b.k++] = term_ext(v);
    g = term_ctr_at(g, 1u);
  }
  if (b.k == 0u) {
    return NULL;
  }
  b.body = g;
  g_fmb_nbids += b.k;
  b.parts = g_fmb_nparts;
  if (!fmb_collect_parts(g, lab == FOL_LAB_EX, 0, 0u)) {
    return NULL;
  }
  b.np = g_fmb_nparts - b.parts;
  for (u32 i = 0; i < b.np; i++) {
    FmbPart *pt = &g_fmb_parts[b.parts + i];
    pt->level = fmb_part_level(pt->f, g_fmb_bids + b.ids, b.k, 0u);
  }
  qsort(g_fmb_parts + b.parts, b.np, sizeof(FmbPart), fmb_part_cmp);
  b.split = 1u;
  g_fmb_blocks[g_fmb_nblocks] = b;
  g_fmb_bhash[sl] = g_fmb_nblocks + 1u;
  g_fmb_nblocks++;
  return &g_fmb_blocks[g_fmb_nblocks - 1u];
}

static int fmb_eval_rec(Term f, u32 n, double *work, u32 depth);

// Parts [from, to) of block b under the current environment: for exists,
// 0 when one is false; for forall, 1 when one is true; -1 unreadable.
static int fmb_eval_parts(u32 from, u32 to, int exists, u32 n, double *work, u32 depth) {
  for (u32 i = from; i < to; i++) {
    FmbPart pt = g_fmb_parts[i];
    int r = fmb_eval_rec(pt.f, n, work, depth + 1u);
    if (r < 0) {
      return r;
    }
    r ^= pt.neg;
    if (exists ? !r : r) {
      return exists ? 0 : 1;
    }
  }
  return exists ? 1 : 0;
}

static int fmb_eval_block(Term f, u32 n, double *work, u32 depth) {
  const FmbBlock *bp = fmb_block_of(f);
  if (bp == NULL) {
    return -1;
  }
  FmbBlock b = *bp;   // the arrays may move while inner blocks are built
  int exists = (term_ext(f) == FOL_LAB_EX);
  u32 lo[FMB_BLOCK_VARS + 2u];   // parts of level i: [lo[i], lo[i + 1])
  i32 saved[FMB_BLOCK_VARS];
  u32 val[FMB_BLOCK_VARS];
  u32 p = b.parts;
  for (u32 lv = 0; lv <= b.k; lv++) {
    lo[lv] = p;
    while (p < b.parts + b.np && g_fmb_parts[p].level == lv) {
      p++;
    }
  }
  lo[b.k + 1u] = b.parts + b.np;
  int r = fmb_eval_parts(lo[0], lo[1], exists, n, work, depth);
  if (r < 0 || r != exists) {
    return r;
  }
  for (u32 i = 0; i < b.k; i++) {
    u32 id = g_fmb_bids[b.ids + i];
    if (id >= g_fmb_env_cap) {
      u32 old = g_fmb_env_cap;
      if (!cdcl_grow((void **)&g_fmb_env, &g_fmb_env_cap, (u64)id + 1u, sizeof(i32))) {
        return -1;
      }
      for (u32 j = old; j < g_fmb_env_cap; j++) {
        g_fmb_env[j] = -1;
      }
    }
    saved[i] = g_fmb_env[id];
  }
  // Depth-first over the bindings; i is the variable being set.
  int result = exists ? 0 : 1;
  u32 i = 0;
  val[0] = 0u;
  for (;;) {
    if (*work > FMB_EVAL_BUDGET) {
      result = -1;
      break;
    }
    g_fmb_env[g_fmb_bids[b.ids + i]] = (i32)val[i];
    int ok = fmb_eval_parts(lo[i + 1u], lo[i + 2u], exists, n, work, depth);
    if (ok < 0) {
      result = ok;
      break;
    }
    // exists: ok = 1 means the parts so far hold, go deeper.
    // forall: ok = 1 means a part holds, this subtree is satisfied.
    int deeper = exists ? ok : !ok;
    if (deeper && i + 1u == b.k) {
      result = exists ? 1 : 0;
      break;
    }
    if (deeper) {
      i++;
      val[i] = 0u;
      continue;
    }
    while (++val[i] == n) {
      if (i == 0u) {
        break;
      }
      i--;
    }
    if (val[i] == n) {
      break;
    }
  }
  for (u32 j = 0; j < b.k; j++) {
    g_fmb_env[g_fmb_bids[b.ids + j]] = saved[j];
  }
  return result;
}

static int fmb_eval_rec(Term f, u32 n, double *work, u32 depth) {
  if (depth > FMB_EVAL_DEPTH) {
    return -2;
  }
  *work += 1.0;
  if (*work > FMB_EVAL_BUDGET || term_tag(f) != TAG_CTR) {
    return -1;
  }
  u32 lab = term_ext(f);
  switch (lab) {
    case FOL_LAB_NOT: {
      int r = fmb_eval_rec(term_ctr_at(f, 0u), n, work, depth + 1u);
      return (r < 0) ? r : !r;
    }
    case FOL_LAB_AND: case FOL_LAB_OR: case FOL_LAB_IMP: case FOL_LAB_IFF: {
      int a = fmb_eval_rec(term_ctr_at(f, 0u), n, work, depth + 1u);
      if (a < 0) {
        return a;
      }
      if ((lab == FOL_LAB_AND && !a) || (lab == FOL_LAB_OR && a)) {
        return a;
      }
      if (lab == FOL_LAB_IMP && !a) {
        return 1;
      }
      int b = fmb_eval_rec(term_ctr_at(f, 1u), n, work, depth + 1u);
      if (b < 0) {
        return b;
      }
      return (lab == FOL_LAB_IFF) ? (a == b) : b;
    }
    case FOL_LAB_ALL: case FOL_LAB_EX:
      return fmb_eval_block(f, n, work, depth);
    default:
      return fmb_eval_atom(f, n, work);
  }
}

static int fmb_eval(Term f, u32 n, double *work) {
  int r = fmb_eval_rec(f, n, work, 0u);
  return (r == -2) ? fmb_eval_flat(f, n, work) : r;
}

// --- the claim ---------------------------------------------------------------

static void fmb_elt(FILE *out, u32 e) {
  fprintf(out, "'fmb_$i_%u'", e + 1u);
}

static void fmb_args(FILE *out, const u32 *e, u32 k) {
  fputc('(', out);
  for (u32 i = 0; i < k; i++) {
    if (i > 0u) {
      fputc(',', out);
    }
    fmb_elt(out, e[i]);
  }
  fputc(')', out);
}

// Vampire 5's FiniteModel block for size n: the domain, then constants,
// functions, propositions and predicates, in the problem's own spelling.
static void fmb_print(FILE *out, u32 n, const u8 *skind, const u32 *sarity) {
  for (u32 e = 0; e < n; e++) {
    fprintf(out, "tff('declare_$i%u',type,", e + 1u);
    fmb_elt(out, e);
    fprintf(out, ":$i).\n");
  }
  fprintf(out, "tff('finite_domain_$i',axiom,\n      ! [X:$i] : (\n         ");
  for (u32 e = 0; e < n; e++) {
    fprintf(out, "%sX = ", e ? " | " : "");
    fmb_elt(out, e);
  }
  fprintf(out, "\n      ) ).\n\n");
  if (n > 1u) {
    fprintf(out, "tff('distinct_domain_$i',axiom,\n         ");
    int first = 1;
    for (u32 a = 0; a < n; a++) {
      for (u32 b = a + 1u; b < n; b++) {
        fprintf(out, "%s", first ? "" : " & ");
        fmb_elt(out, a);
        fprintf(out, " != ");
        fmb_elt(out, b);
        first = 0;
      }
    }
    fprintf(out, "\n).\n\n");
  }
  for (int pass = 0; pass < 4; pass++) {
    u8 kind = (pass < 2) ? 2u : 1u;
    for (int i = 0; i < pc_nsyms; i++) {
      if (skind[i] != kind || ((sarity[i] == 0u) != (pass % 2 == 0))) {
        continue;
      }
      const char *sp = fof_oe_spelling(pc_sym[i]);
      const FmbSym *s = g_fmb_pc[i];
      u32 k = sarity[i];
      fputs("tff(", out);
      fof_oe_prefixed(out, "declare_", sp);
      fprintf(out, ",type,%s: ", sp);
      if (k > 0u) {
        fputc('(', out);
        for (u32 j = 0; j < k; j++) {
          fprintf(out, "%s$i", j ? " * " : "");
        }
        fprintf(out, ") > ");
      }
      fprintf(out, "%s).\n", (kind == 2u) ? "$i" : "$o");
      if (kind == 1u && g_fmb_pure != NULL && i < g_fmb_pure_n &&
          (g_fmb_pure[i] == 1u || g_fmb_pure[i] == 2u)) {
        int pv = (g_fmb_pure[i] == 1u);
        if (k == 0u) {
          fputs("tff(", out);
          fof_oe_suffixed(out, sp, "_definition");
          fprintf(out, ",axiom,%s%s).\n", pv ? "" : "~", sp);
        } else {
          fputs("tff(", out);
          fof_oe_prefixed(out, "predicate_", sp);
          fprintf(out, ",axiom,! [");
          for (u32 j = 0; j < k; j++) {
            fprintf(out, "%sX%u: $i", j ? "," : "", j + 1u);
          }
          fprintf(out, "] : %s%s(", pv ? "" : "~", sp);
          for (u32 j = 0; j < k; j++) {
            fprintf(out, "%sX%u", j ? "," : "", j + 1u);
          }
          fprintf(out, ")).\n\n");
        }
        continue;
      }
      if (k == 0u) {
        fputs("tff(", out);
        fof_oe_suffixed(out, sp, "_definition");
        if (kind == 2u) {
          fprintf(out, ",axiom,%s = ", sp);
          fmb_elt(out, fmb_table(s, NULL, 0u, n));
          fprintf(out, ").\n");
        } else {
          fprintf(out, ",axiom,%s%s).\n", fmb_table(s, NULL, 0u, n) ? "" : "~", sp);
        }
        continue;
      }
      fputs("tff(", out);
      fof_oe_prefixed(out, (kind == 2u) ? "function_" : "predicate_", sp);
      fprintf(out, ",axiom,\n");
      u32 e[FMB_MAX_ARITY];
      memset(e, 0, sizeof e);
      u32 ntup = (u32)fmb_pow((double)n, k);
      for (u32 t = 0; t < ntup; t++) {
        fprintf(out, "         %s ", t ? "&" : " ");
        u32 v = fmb_table(s, e, k, n);
        if (kind == 2u) {
          fputs(sp, out);
          fmb_args(out, e, k);
          fprintf(out, " = ");
          fmb_elt(out, v);
        } else {
          fprintf(out, "%s%s", v ? "" : "~", sp);
          fmb_args(out, e, k);
        }
        fputc('\n', out);
        for (u32 j = k; j-- > 0;) {
          if (++e[j] < n) {
            break;
          }
          e[j] = 0;
        }
      }
      fprintf(out, "\n).\n\n");
    }
  }
}

typedef struct {
  Term t;
  u8   pol;
} FmbPolItem;

static void fmb_scan_pure(const u8 *skind) {
  free(g_fmb_pure);
  g_fmb_pure = NULL;
  g_fmb_pure_n = 0;
  if (pc_nsyms <= 0) {
    return;
  }
  u8 *mask = (u8 *)calloc((size_t)pc_nsyms, 1u);
  if (mask == NULL) {
    return;
  }
  FmbPolItem *stk = NULL;
  u32 n = 0u, cap = 0u;
  int oom = 0;
  for (int r = 0; r < g_oe_nform && !oom; r++) {
    if (!cdcl_grow((void **)&stk, &cap, (u64)n + 1u, sizeof(FmbPolItem))) {
      oom = 1;
      break;
    }
    stk[n++] = (FmbPolItem){ g_oe_form[r].formula, 0u };
    while (n > 0u && !oom) {
      FmbPolItem it = stk[--n];
      if (term_tag(it.t) != TAG_CTR) {
        continue;
      }
      u32 lab = term_ext(it.t);
      u32 nk = term_ctr_n(it.t);
      switch (lab) {
        case FOL_LAB_NOT:
          if (nk >= 1u) {
            if (!cdcl_grow((void **)&stk, &cap, (u64)n + 1u, sizeof(FmbPolItem))) { oom = 1; break; }
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 0u), (u8)(it.pol == 2u ? 2u : (it.pol ^ 1u)) };
          }
          break;
        case FOL_LAB_AND:
        case FOL_LAB_OR:
          if (nk >= 2u) {
            if (!cdcl_grow((void **)&stk, &cap, (u64)n + 2u, sizeof(FmbPolItem))) { oom = 1; break; }
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 0u), it.pol };
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 1u), it.pol };
          }
          break;
        case FOL_LAB_ALL:
        case FOL_LAB_EX:
          if (nk >= 2u) {
            if (!cdcl_grow((void **)&stk, &cap, (u64)n + 1u, sizeof(FmbPolItem))) { oom = 1; break; }
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 1u), it.pol };
          }
          break;
        case FOL_LAB_IMP:
          if (nk >= 2u) {
            if (!cdcl_grow((void **)&stk, &cap, (u64)n + 2u, sizeof(FmbPolItem))) { oom = 1; break; }
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 0u), (u8)(it.pol == 2u ? 2u : (it.pol ^ 1u)) };
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 1u), it.pol };
          }
          break;
        case FOL_LAB_IFF:
          if (nk >= 2u) {
            if (!cdcl_grow((void **)&stk, &cap, (u64)n + 2u, sizeof(FmbPolItem))) { oom = 1; break; }
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 0u), 2u };
            stk[n++] = (FmbPolItem){ term_ctr_at(it.t, 1u), 2u };
          }
          break;
        case PC_LAB_EQ:
        case PC_LAB_TRUE:
        case PC_LAB_FALSE:
          break;
        default: {
          int ix = pc_ix_of(lab);
          if (ix >= 0 && ix < pc_nsyms) {
            mask[ix] |= (it.pol == 0u) ? 1u : (it.pol == 1u) ? 2u : 3u;
          }
          break;
        }
      }
    }
  }
  free(stk);
  if (oom) {
    free(mask);
    return;
  }
  for (int i = 0; i < pc_nsyms; i++) {
    if (skind[i] != 1u) {
      mask[i] = 3u;
    }
  }
  g_fmb_pure = mask;
  g_fmb_pure_n = pc_nsyms;
}

// The input shapes a claim refuses whatever the model, as for the
// one-element claim; NULL when none.  The signature of the records comes back
// in *skind / *sarity (fof_oe_sig_form).
static const char *fmb_refusal(const char *text, u8 **skind, u32 **sarity) {
  const char *why = fof_oe_text_refusal(text);
  if (why == NULL && g_oe_role_bad) {
    why = "role outside the axiom/conjecture family";
  }
  if (why == NULL && g_cli_tfa) {
    why = "arithmetic input (its sorts are infinite in every model)";
  }
  if (why == NULL && g_cli_tf1) {
    why = "polymorphic input (its models need not be TF1 models)";
  }
  if (why == NULL && g_cli_thf) {
    why = "higher-order input (its encoding is incomplete)";
  }
  if (why == NULL && g_te_native_neq != 0) {
    why = "native sort-indexed equality encoding";
  }
  free(*skind);
  free(*sarity);
  *skind = (u8 *)calloc((size_t)pc_nsyms + 1u, 1u);
  *sarity = (u32 *)calloc((size_t)pc_nsyms + 1u, sizeof(u32));
  free(g_fmb_pc);
  g_fmb_pc = (FmbSym **)calloc((size_t)pc_nsyms + 1u, sizeof(FmbSym *));
  if (*skind == NULL || *sarity == NULL || g_fmb_pc == NULL) {
    return "OOM";
  }
  for (int r = 0; why == NULL && r < g_oe_nform; r++) {
    if (!fof_oe_sig_form(g_oe_form[r].formula, *skind, *sarity)) {
      why = "symbol shape (arity clash, predicate used as function, ...)";
    }
  }
  if (why == NULL) {
    fmb_scan_pure(*skind);
  }
  for (int i = 0; why == NULL && i < pc_nsyms; i++) {
    if ((*skind)[i] == 0u) {
      continue;
    }
    const char *sp = fof_oe_spelling(pc_sym[i]);
    if (sp == NULL) {
      why = "number, distinct object or $-symbol";
    } else if (fof_oe_quote_alias(sp)) {
      why = "quoted atom aliasing a plain name";
    } else if ((*sarity)[i] > FMB_MAX_ARITY &&
               !((*skind)[i] == 1u && g_fmb_pure != NULL && i < g_fmb_pure_n &&
                 (g_fmb_pure[i] == 1u || g_fmb_pure[i] == 2u))) {
      why = "arity past the builder's bound";
    }
  }
  return why;
}

// Read the SAT model into tables, check every original record in it, and
// Verify pre-populated symbol tables s->val for domain size n against the
// original formulas and claim the model when every record evaluates true.
static void fmb_claim_tables(const char *text, u32 n) {
  u8 *skind = NULL;
  u32 *sarity = NULL;
  const char *why = fmb_refusal(text, &skind, &sarity);
  for (int i = 0; why == NULL && i < pc_nsyms; i++) {
    if (skind[i] != 0u) {
      g_fmb_pc[i] = fmb_find(pc_lab_of(i), sarity[i], skind[i] == 1u);
    }
  }
  double work = 0.0;
  fmb_blocks_reset();
  for (int r = 0; why == NULL && r < g_oe_nform; r++) {
    for (u32 i = 0; i < g_fmb_env_cap; i++) {
      g_fmb_env[i] = -1;
    }
    int t = fmb_eval(g_oe_form[r].formula, n, &work);
    if (t != 1) {
      why = (t == 0) ? "a record is false in the model" : "a record could not be evaluated";
    }
  }
  if (why != NULL) {
#ifndef THVM_TPTP_EMBEDDED
    fprintf(stderr, "FindProof: finite model of size %u not claimed: %s\n", n, why);
#endif
    free(skind);
    free(sarity);
    return;
  }
#ifdef THVM_TPTP_EMBEDDED
  if (!g_fmb_typed) {
    char *mbuf = NULL;
    size_t mlen = 0;
    FILE *ms = open_memstream(&mbuf, &mlen);
    if (ms != NULL) {
      fprintf(ms, "%% SZS output start FiniteModel for %s\n", g_cli_probpath);
      fmb_print(ms, n, skind, sarity);
      fprintf(ms, "%% SZS output end FiniteModel for %s\n", g_cli_probpath);
      if (fclose(ms) == 0 && mbuf != NULL) {
        g_cli_prepass_proof = embedded_copy_proof(mbuf);
      } else {
        embedded_free_stream_buffer(mbuf);
      }
    }
  }
  free(skind);
  free(sarity);
  g_fmb_claimed = 1;
  return;
#else
  printf("%% SZS status %s for %s\n",
         g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable", g_cli_probpath);
  if (!g_fmb_typed) {
    printf("%% SZS output start FiniteModel for %s\n", g_cli_probpath);
    fmb_print(stdout, n, skind, sarity);
    printf("%% SZS output end FiniteModel for %s\n", g_cli_probpath);
  }
  fflush(stdout);
  fprintf(stderr, "FindProof: finite model of size %u, %d record(s) evaluated true\n",
          n, g_oe_nform);
  exit(0);
#endif
}

// claim it (print, exit 0).  Returns, the claim refused, when a check fails.
static void fmb_claim(const char *text, u32 n) {
  const signed char *m = g_fmb.sat->model;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    FmbSym *s = &g_fmb.sym[i];
    u32 ntup = (u32)fmb_pow((double)n, s->arity);
    free(s->val);
    s->val = (u32 *)calloc((size_t)ntup + 1u, sizeof(u32));
    if (s->val == NULL) {
      return;
    }
    for (u32 t = 0; t < ntup; t++) {
      if (s->pred) {
        s->val[t] = (m[s->tab[t]] == 1) ? 1u : 0u;
        continue;
      }
      for (u32 d = 0; d < n; d++) {
        if (m[s->tab[(size_t)t * n + d]] == 1) {
          s->val[t] = d;
          break;
        }
      }
    }
    if (g_fmb_corrupt && s->pred) {
      for (u32 t = 0; t < ntup; t++) {
        s->val[t] = !s->val[t];
      }
    }
  }
  fmb_claim_tables(text, n);
}

// --- the builder's own clausification: miniscoping first -------------------
// The front end's clauses are made for refutation: a quantifier keeps its
// whole scope, so a Skolem function or a Tseitin name takes every variable
// around it (a NLP conjecture names its conjunction over 15 variables,
// n^15 cells).  For grounding, quantifiers are first pushed inward
// (miniscoping: !x over a conjunction and ?x over a disjunction
// distribute, and the parts of the other connective that do not mention
// x leave its scope), then the front end's Skolemization and
// clausification run on the result.  The labels and counters it takes are
// restored afterwards, and a heap or wall stop falls back to the front
// end's clauses.

#define FMB_MINI_DEPTH  2000u
#define FMB_MINI_CLAUSES 20000u

static jmp_buf g_fmb_jb;
static FolClause **g_fmb_mcls = NULL;
static u32         g_fmb_nmcls = 0u, g_fmb_mcls_cap = 0u;

static void fmb_fol_poll(void) {
  if (fmb_poll(NULL)) {
    longjmp(g_fmb_jb, 1);
  }
}

// 1 when variable id occurs free in t, 0 when not, -1 past the depth bound.
static int fmb_free_in(Term t, u32 id, u32 depth) {
  if (depth > FMB_MINI_DEPTH) {
    return -1;
  }
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) == id;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0;
  }
  u32 lab = term_ext(t);
  u32 nk = term_ctr_n(t);
  u32 first = 0u;
  if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
    Term v = term_ctr_at(t, 0u);
    if (term_tag(v) == TAG_FVR && term_ext(v) == id) {
      return 0;
    }
    first = 1u;
  }
  for (u32 i = first; i < nk; i++) {
    int r = fmb_free_in(term_ctr_at(t, i), id, depth + 1u);
    if (r != 0) {
      return r;
    }
  }
  return 0;
}

typedef struct {
  Term *v;
  u32   n, cap;
} FmbTerms;

static int fmb_chain(Term t, u32 lab, FmbTerms *out, u32 depth) {
  if (depth > FMB_MINI_DEPTH) {
    return 0;
  }
  if (term_tag(t) == TAG_CTR && term_ext(t) == lab) {
    return fmb_chain(term_ctr_at(t, 0u), lab, out, depth + 1u) &&
           fmb_chain(term_ctr_at(t, 1u), lab, out, depth + 1u);
  }
  if (!cdcl_grow((void **)&out->v, &out->cap, (u64)out->n + 1u, sizeof(Term))) {
    return 0;
  }
  out->v[out->n++] = t;
  return 1;
}

static Term fmb_join(u32 lab, const Term *v, u32 n) {
  Term r = v[n - 1u];
  for (u32 i = n - 1u; i-- > 0;) {
    Term k[2] = { v[i], r };
    r = term_new_ctr(lab, k, 2u);
  }
  return r;
}

// Quantifier q over x and body b, pushed as far in as it goes; 0 past
// the depth bound.
static Term fmb_push_q(u32 q, Term x, Term b, u32 depth) {
  int fr = fmb_free_in(b, term_ext(x), 0u);
  if (fr == 0) {
    return b;
  }
  Term k2[2] = { x, b };
  Term whole = term_new_ctr(q, k2, 2u);
  if (fr < 0 || depth > FMB_MINI_DEPTH || term_tag(b) != TAG_CTR) {
    return whole;
  }
  u32 dist = (q == FOL_LAB_ALL) ? FOL_LAB_AND : FOL_LAB_OR;
  u32 part = (q == FOL_LAB_ALL) ? FOL_LAB_OR : FOL_LAB_AND;
  u32 lab = term_ext(b);
  if (lab != dist && lab != part) {
    return whole;
  }
  FmbTerms c = { NULL, 0u, 0u };
  if (!fmb_chain(b, lab, &c, 0u)) {
    free(c.v);
    return whole;
  }
  Term r = whole;
  if (lab == dist) {
    for (u32 i = 0; i < c.n; i++) {
      c.v[i] = fmb_push_q(q, x, c.v[i], depth + 1u);
      if (c.v[i] == 0) {
        free(c.v);
        return 0;
      }
    }
    r = fmb_join(dist, c.v, c.n);
  } else {
    // Parts mentioning x first, the rest after: q x (with) op (rest).
    u32 m = 0;
    for (u32 i = 0; i < c.n; i++) {
      if (fmb_free_in(c.v[i], term_ext(x), 0u) != 0) {
        Term t = c.v[m];
        c.v[m++] = c.v[i];
        c.v[i] = t;
      }
    }
    if (m > 0u && m < c.n) {
      Term kq[2] = { x, fmb_join(part, c.v, m) };
      Term with = term_new_ctr(q, kq, 2u);
      Term rest = fmb_join(part, c.v + m, c.n - m);
      Term kk[2] = { with, rest };
      r = term_new_ctr(part, kk, 2u);
    }
  }
  free(c.v);
  return r;
}

// The miniscoped form of an NNF formula; 0 past the depth bound.
static Term fmb_mini(Term f, u32 depth) {
  if (depth > FMB_MINI_DEPTH) {
    return 0;
  }
  if (term_tag(f) != TAG_CTR) {
    return f;
  }
  u32 lab = term_ext(f);
  switch (lab) {
    case FOL_LAB_AND: case FOL_LAB_OR: {
      Term a = fmb_mini(term_ctr_at(f, 0u), depth + 1u);
      Term b = (a != 0) ? fmb_mini(term_ctr_at(f, 1u), depth + 1u) : 0;
      if (b == 0) {
        return 0;
      }
      Term k[2] = { a, b };
      return term_new_ctr(lab, k, 2u);
    }
    case FOL_LAB_ALL: case FOL_LAB_EX: {
      Term b = fmb_mini(term_ctr_at(f, 1u), depth + 1u);
      if (b == 0) {
        return 0;
      }
      return fmb_push_q(lab, term_ctr_at(f, 0u), b, depth + 1u);
    }
    default:
      return f;
  }
}

// The parser keys variables by name within a record, so ![X]: (p(X) |
// ?[X]: q(X)) binds one id twice; dropping the quantifiers would then
// merge the two X (a weaker clause set, so refutations stay sound, but a
// model of it need not be one of the record: LCL641+1.001's).  Every
// binder gets a fresh id here, above the record's own; 0 past the depth
// bound.
static i32 *g_fmb_ren = NULL;
static u32  g_fmb_ren_cap = 0u;
static u32  g_fmb_fresh = 0u;

static Term fmb_rename(Term t, u32 depth) {
  if (depth > FMB_MINI_DEPTH) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    return (id < g_fmb_ren_cap && g_fmb_ren[id] >= 0) ? term_new_fvr((u32)g_fmb_ren[id]) : t;
  }
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  u32 lab = term_ext(t);
  u32 nk = term_ctr_n(t);
  if (nk == 0u) {
    return t;
  }
  if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
    Term v = term_ctr_at(t, 0u);
    if (term_tag(v) != TAG_FVR) {
      return 0;
    }
    u32 id = term_ext(v);
    if (id >= g_fmb_ren_cap) {
      u32 old = g_fmb_ren_cap;
      if (!cdcl_grow((void **)&g_fmb_ren, &g_fmb_ren_cap, (u64)id + 1u, sizeof(i32))) {
        return 0;
      }
      for (u32 i = old; i < g_fmb_ren_cap; i++) {
        g_fmb_ren[i] = -1;
      }
    }
    i32 saved = g_fmb_ren[id];
    u32 nid = g_fmb_fresh++;
    g_fmb_ren[id] = (i32)nid;
    Term body = fmb_rename(term_ctr_at(t, 1u), depth + 1u);
    g_fmb_ren[id] = saved;
    if (body == 0) {
      return 0;
    }
    Term k[2] = { term_new_fvr(nid), body };
    return term_new_ctr(lab, k, 2u);
  }
  Term small[8];
  Term *kids = (nk <= 8u) ? small : (Term *)malloc(nk * sizeof(Term));
  if (kids == NULL) {
    return 0;
  }
  Term r = 1;
  for (u32 i = 0; i < nk && r != 0; i++) {
    kids[i] = fmb_rename(term_ctr_at(t, i), depth + 1u);
    if (kids[i] == 0) {
      r = 0;
    }
  }
  if (r != 0) {
    r = term_new_ctr(lab, kids, nk);
  }
  if (kids != small) {
    free(kids);
  }
  return r;
}

static void fmb_mcls_free(void) {
  for (u32 i = 0; i < g_fmb_nmcls; i++) {
    fol_clause_free(g_fmb_mcls[i]);
  }
  g_fmb_nmcls = 0u;
}

// Clausify the original records with miniscoping into g_fmb_mcls; 0 when
// it stopped (the heap, the wall, a label family, the clause bound).
static int fmb_clausify(void) {
  u32 sk0 = g_fol_skolem_next, ts0 = g_fol_tseitin_next, wide0 = g_fol_wide_clauses;
  u8 skout0 = g_fol_sk_out, tsout0 = g_fol_ts_out;
  jmp_buf *heap0 = thvm_heap_exhaust_jmp;
  volatile int ok = 1;
  fmb_mcls_free();
  thvm_heap_exhaust_jmp = &g_fmb_jb;
  if (setjmp(g_fmb_jb) != 0) {
    ok = 0;
  } else {
    fol_set_poll(fmb_fol_poll);
    for (int r = 0; r < g_oe_nform; r++) {
      for (u32 i = 0; i < g_fmb_ren_cap; i++) {
        g_fmb_ren[i] = -1;
      }
      g_fmb_fresh = pc_max_var(g_oe_form[r].formula) + 1u;
      Term apart = fmb_rename(g_oe_form[r].formula, 0u);
      if (apart == 0) {
        ok = 0;
        break;
      }
      Term nnf = fol_nnf(apart);
      Term mini = fmb_mini(nnf, 0u);
      Term sk = fol_skolemize_min((mini != 0) ? mini : nnf);
      u32 nc = 0;
      FolClause **recc = fol_pg_extract_clauses(sk, 2u, &nc);
      if (recc == NULL || fol_labels_exhausted() ||
          g_fmb_nmcls + nc > FMB_MINI_CLAUSES ||
          !cdcl_grow((void **)&g_fmb_mcls, &g_fmb_mcls_cap, (u64)g_fmb_nmcls + nc + 1u,
                     sizeof(FolClause *))) {
        if (recc != NULL) {
          for (u32 i = 0; i < nc; i++) {
            fol_clause_free(recc[i]);
          }
          free(recc);
        }
        ok = 0;
        break;
      }
      for (u32 i = 0; i < nc; i++) {
        g_fmb_mcls[g_fmb_nmcls++] = recc[i];
      }
      free(recc);
    }
  }
  fol_set_poll(NULL);
  thvm_heap_exhaust_jmp = heap0;
  thvm_heap_exhausted = 0;
  g_fol_skolem_next = sk0;
  g_fol_tseitin_next = ts0;
  g_fol_wide_clauses = wide0;
  g_fol_sk_out = skout0;
  g_fol_ts_out = tsout0;
  if (!ok) {
    fmb_mcls_free();
  }
  return ok;
}

// --- the driver --------------------------------------------------------------

static void fmb_free_all(void) {
  fmb_reset();
  fmb_mcls_free();
  free(g_fmb_mcls);
  g_fmb_mcls = NULL;
  g_fmb_mcls_cap = 0u;
  free(g_fmb_pure);
  g_fmb_pure = NULL;
  g_fmb_pure_n = 0;
  free(g_fmb_buf);
  g_fmb_buf = NULL;
  g_fmb_buf_cap = 0u;
  free(g_fmb_ev);
  g_fmb_ev = NULL;
  g_fmb_ev_cap = 0u;
  free(g_fmb_tm);
  g_fmb_tm = NULL;
  g_fmb_tm_cap = 0u;
  free(g_fmb_tv);
  g_fmb_tv = NULL;
  g_fmb_tv_cap = 0u;
  free(g_fmb_env);
  g_fmb_env = NULL;
  g_fmb_env_cap = 0u;
  free(g_fmb_pc);
  g_fmb_pc = NULL;
  free(g_fmb_parts);
  g_fmb_parts = NULL;
  g_fmb_nparts = g_fmb_parts_cap = 0u;
  free(g_fmb_bids);
  g_fmb_bids = NULL;
  g_fmb_nbids = g_fmb_bids_cap = 0u;
  free(g_fmb_blocks);
  g_fmb_blocks = NULL;
  g_fmb_nblocks = g_fmb_blocks_cap = 0u;
  free(g_fmb_bhash);
  g_fmb_bhash = NULL;
  g_fmb_bhash_cap = 0u;
  free(g_fmb_ren);
  g_fmb_ren = NULL;
  g_fmb_ren_cap = 0u;
  g_fmb_fresh = 0u;
  g_fmb_typed = 0;
  g_fmb_claimed = 0;
  free(g_fmb_pure);
  g_fmb_pure = NULL;
  g_fmb_pure_n = 0;
}

// --- Claessen-Sorensson multi-sorted finite model search -------------------

#define FMB_MS_MAX_SORTS 32u
#define FMB_MS_MAX_SIZE  24u
#define FMB_MS_MAX_Q     384u

static u32 fmb_uf_find(u32 *uf, u32 x) {
  while (uf[x] != x) {
    uf[x] = uf[uf[x]];
    x = uf[x];
  }
  return x;
}

static void fmb_uf_union(u32 *uf, u32 a, u32 b) {
  a = fmb_uf_find(uf, a);
  b = fmb_uf_find(uf, b);
  if (a != b) {
    if (a < b) {
      uf[b] = a;
    } else {
      uf[a] = b;
    }
  }
}

typedef struct {
  u8     sz[FMB_MS_MAX_SORTS];
  double cost;
} FmbMsNode;

static int fmb_try_multisorted(const char *text, int deep) {
  if (g_fmb.nsym == 0u || g_fmb.ncl == 0u) {
    return 0;
  }
  u32 *sym_off = (u32 *)malloc((size_t)(g_fmb.nsym + 1u) * sizeof(u32));
  if (sym_off == NULL) {
    return 0;
  }
  u32 nslots = 0u;
  for (u32 i = 0u; i < g_fmb.nsym; i++) {
    sym_off[i] = nslots;
    nslots += g_fmb.sym[i].arity + (g_fmb.sym[i].pred ? 0u : 1u);
  }
  sym_off[g_fmb.nsym] = nslots;
  if (nslots < 2u || nslots > 16384u) {
    free(sym_off);
    return 0;
  }
  u32 *uf = (u32 *)malloc((size_t)nslots * sizeof(u32));
  if (uf == NULL) {
    free(sym_off);
    return 0;
  }
  for (u32 i = 0u; i < nslots; i++) {
    uf[i] = i;
  }
  // Unify slots sharing a variable in any clause or equated by FMB_K_EQ.
  for (u32 ci = 0u; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    u32 nv = w[0], nl = w[1];
    i32 vslot[FMB_MAX_CLAUSE_VARS];
    for (u32 v = 0u; v < nv; v++) {
      vslot[v] = -1;
    }
    u32 p = 2u;
    for (u32 i = 0u; i < nl; i++) {
      u32 kind = w[p] & 0xFFu;
      u32 si = w[p + 1u];
      const u32 *a = w + p + 2u;
      if (kind == FMB_K_PRED || kind == FMB_K_FUN) {
        const FmbSym *s = &g_fmb.sym[si];
        u32 na = s->arity + ((kind == FMB_K_FUN) ? 1u : 0u);
        for (u32 k = 0u; k < na; k++) {
          u32 sl = sym_off[si] + k;
          u32 v = a[k];
          if (vslot[v] < 0) {
            vslot[v] = (i32)sl;
          } else {
            fmb_uf_union(uf, (u32)vslot[v], sl);
          }
        }
        p += 2u + na;
      } else if (kind == FMB_K_EQ) {
        p += 4u;
      } else {
        p += 2u;
      }
    }
    for (int pass = 0; pass < 2; pass++) {
      p = 2u;
      for (u32 i = 0u; i < nl; i++) {
        u32 kind = w[p] & 0xFFu;
        u32 si = w[p + 1u];
        const u32 *a = w + p + 2u;
        if (kind == FMB_K_PRED) {
          p += 2u + g_fmb.sym[si].arity;
        } else if (kind == FMB_K_FUN) {
          p += 3u + g_fmb.sym[si].arity;
        } else if (kind == FMB_K_EQ) {
          i32 s0 = vslot[a[0]], s1 = vslot[a[1]];
          if (s0 >= 0 && s1 >= 0) {
            fmb_uf_union(uf, (u32)s0, (u32)s1);
          } else if (s0 >= 0) {
            vslot[a[1]] = s0;
          } else if (s1 >= 0) {
            vslot[a[0]] = s1;
          }
          p += 4u;
        } else {
          p += 2u;
        }
      }
    }
  }
  u32 *slot_sort = (u32 *)malloc((size_t)nslots * sizeof(u32));
  u32 root_map[FMB_MS_MAX_SORTS];
  u32 nsorts = 0u;
  int too_many = 0;
  if (slot_sort == NULL) {
    free(uf);
    free(sym_off);
    return 0;
  }
  for (u32 i = 0u; i < nslots; i++) {
    u32 r = fmb_uf_find(uf, i);
    u32 found = nsorts;
    for (u32 j = 0u; j < nsorts; j++) {
      if (root_map[j] == r) {
        found = j;
        break;
      }
    }
    if (found == nsorts) {
      if (nsorts >= FMB_MS_MAX_SORTS) {
        too_many = 1;
        break;
      }
      root_map[nsorts++] = r;
    }
    slot_sort[i] = found;
  }
  free(uf);
  if (too_many || nsorts < 2u) {
    free(slot_sort);
    free(sym_off);
    return 0;
  }
  // Mark non-monotonic sorts (those with any positive variable equality x = y)
  // and record each clause's variable sorts.
  u8 nonmono[FMB_MS_MAX_SORTS];
  memset(nonmono, 0, sizeof nonmono);
  u8 *cl_vsort = (u8 *)malloc((size_t)g_fmb.ncl * FMB_MAX_CLAUSE_VARS);
  if (cl_vsort == NULL) {
    free(slot_sort);
    free(sym_off);
    return 0;
  }
  for (u32 ci = 0u; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    u32 nv = w[0], nl = w[1];
    u8 *vs = cl_vsort + (size_t)ci * FMB_MAX_CLAUSE_VARS;
    memset(vs, 0xFF, nv);
    u32 p = 2u;
    for (u32 i = 0u; i < nl; i++) {
      u32 kind = w[p] & 0xFFu;
      u32 si = w[p + 1u];
      const u32 *a = w + p + 2u;
      if (kind == FMB_K_PRED || kind == FMB_K_FUN) {
        const FmbSym *s = &g_fmb.sym[si];
        u32 na = s->arity + ((kind == FMB_K_FUN) ? 1u : 0u);
        for (u32 k = 0u; k < na; k++) {
          vs[a[k]] = (u8)slot_sort[sym_off[si] + k];
        }
        p += 2u + na;
      } else if (kind == FMB_K_EQ) {
        p += 4u;
      } else {
        p += 2u;
      }
    }
    for (int pass = 0; pass < 2; pass++) {
      p = 2u;
      for (u32 i = 0u; i < nl; i++) {
        u32 kind = w[p] & 0xFFu, neg = (w[p] >> 8) & 1u;
        u32 si = w[p + 1u];
        const u32 *a = w + p + 2u;
        if (kind == FMB_K_PRED) {
          p += 2u + g_fmb.sym[si].arity;
        } else if (kind == FMB_K_FUN) {
          p += 3u + g_fmb.sym[si].arity;
        } else if (kind == FMB_K_EQ) {
          if (vs[a[0]] != 0xFFu && vs[a[1]] == 0xFFu) {
            vs[a[1]] = vs[a[0]];
          } else if (vs[a[1]] != 0xFFu && vs[a[0]] == 0xFFu) {
            vs[a[0]] = vs[a[1]];
          }
          if (!neg && vs[a[0]] < nsorts) {
            nonmono[vs[a[0]]] = 1u;
          }
          p += 4u;
        } else {
          p += 2u;
        }
      }
    }
    for (u32 v = 0u; v < nv; v++) {
      if (vs[v] == 0xFFu) {
        vs[v] = 0u;
      }
    }
  }
  int has_mono = 0;
  for (u32 sr = 0u; sr < nsorts; sr++) {
    if (!nonmono[sr]) {
      has_mono = 1;
    }
  }
  if (!has_mono) {
    free(cl_vsort);
    free(slot_sort);
    free(sym_off);
    return 0;
  }
  // Cap early multi-sorted search to 15% of remaining FMB wall (at most 1.0s)
  // for untyped problems, or 45% (at most 5.0s) for typed (TFN) problems;
  // deep fallback after single-sorted hits ground clause budget uses the remaining wall.
  double saved_wall = g_cli_fe_deadline;
  double now = cli_wall_now();
  if (!deep && saved_wall > 0.0 && saved_wall > now) {
    double frac = g_fmb_typed ? 0.45 : 0.15;
    double cap = g_fmb_typed ? 5.0 : 1.0;
    double slice = (saved_wall - now) * frac;
    if (slice > cap) {
      slice = cap;
    }
    g_cli_fe_deadline = now + slice;
  }
  FmbMsNode seen[FMB_MS_MAX_Q];
  u8 done[FMB_MS_MAX_Q];
  u32 nseen = 0u;
  memset(done, 0, sizeof done);
  // Seed with (1, 1, ..., 1) already tried or cheap neighbors with one sort = 2.
  {
    FmbMsNode init;
    memset(&init, 0, sizeof init);
    for (u32 sr = 0u; sr < nsorts; sr++) {
      init.sz[sr] = 1u;
    }
    init.cost = 1.0;
    seen[nseen++] = init;
  }
  u32 **mtab = (u32 **)calloc(g_fmb.nsym, sizeof(u32 *));
  int claimed = 0;
  u32 max_iter = (deep || g_fmb_typed) ? 256u : 32u;
  double max_el = (deep || g_fmb_typed) ? 12000000.0 : 1500000.0;
  double max_ec = (deep || g_fmb_typed) ? 1000000.0 : 120000.0;
  for (u32 iter = 0u; iter < max_iter && !claimed && !fmb_poll(NULL) && mtab != NULL; iter++) {
    u32 best_i = FMB_MS_MAX_Q;
    for (u32 i = 0u; i < nseen; i++) {
      if (!done[i] && (best_i == FMB_MS_MAX_Q || seen[i].cost < seen[best_i].cost)) {
        best_i = i;
      }
    }
    if (best_i == FMB_MS_MAX_Q) {
      break;
    }
    done[best_i] = 1u;
    const u8 *sz = seen[best_i].sz;
    u32 max_sz = 1u;
    for (u32 sr = 0u; sr < nsorts; sr++) {
      if (sz[sr] > max_sz) {
        max_sz = sz[sr];
      }
    }
    // Enqueue single-step neighbors (keeping non-monotonic sorts at max_sz).
    for (u32 sr = 0u; sr < nsorts && nseen < FMB_MS_MAX_Q; sr++) {
      if (sz[sr] >= FMB_MS_MAX_SIZE) {
        continue;
      }
      u8 next[FMB_MS_MAX_SORTS];
      memcpy(next, sz, sizeof next);
      next[sr]++;
      u32 nmax = (next[sr] > max_sz) ? next[sr] : max_sz;
      for (u32 j = 0u; j < nsorts; j++) {
        if (nonmono[j] && next[j] < nmax) {
          next[j] = (u8)nmax;
        }
      }
      int dup = 0;
      for (u32 i = 0u; i < nseen; i++) {
        if (memcmp(seen[i].sz, next, nsorts) == 0) {
          dup = 1;
          break;
        }
      }
      if (dup) {
        continue;
      }
      double el = 0.0, ec = 0.0;
      for (u32 i = 0u; i < g_fmb.nsym; i++) {
        const FmbSym *s = &g_fmb.sym[i];
        double nt = 1.0;
        for (u32 k = 0u; k < s->arity; k++) {
          nt *= (double)next[slot_sort[sym_off[i] + k]];
        }
        u32 rv = s->pred ? 1u : next[slot_sort[sym_off[i] + s->arity]];
        ec += nt * (double)rv;
      }
      for (u32 ci = 0u; ci < g_fmb.ncl; ci++) {
        const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
        const u8 *vs = cl_vsort + (size_t)ci * FMB_MAX_CLAUSE_VARS;
        double inst = 1.0;
        for (u32 v = 0u; v < w[0]; v++) {
          inst *= (double)next[vs[v]];
        }
        el += inst * (double)w[1];
      }
      if (el <= max_el && ec <= max_ec) {
        FmbMsNode nd;
        memcpy(nd.sz, next, sizeof next);
        nd.cost = el + 4.0 * ec;
        seen[nseen++] = nd;
      }
    }
    // Skip uniform tuples (single-sorted fmb_loop handles those incrementally).
    int uniform = 1;
    for (u32 sr = 1u; sr < nsorts; sr++) {
      if (sz[sr] != sz[0]) {
        uniform = 0;
        break;
      }
    }
    if (uniform) {
      continue;
    }
    Cdcl *msat = cdcl_new();
    if (msat == NULL) {
      break;
    }
    msat->poll = fmb_poll;
    msat->mem_limit = (u64)100u << 20;
    int ok = cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, FMB_MAX_CLAUSE_LITS * 4u + 16u, sizeof(CdclLit));
    for (u32 i = 0u; i < g_fmb.nsym; i++) {
      mtab[i] = NULL;
    }
    for (u32 i = 0u; i < g_fmb.nsym && ok; i++) {
      const FmbSym *s = &g_fmb.sym[i];
      u32 ntup = 1u;
      for (u32 k = 0u; k < s->arity; k++) {
        ntup *= sz[slot_sort[sym_off[i] + k]];
      }
      u32 vals = s->pred ? 1u : sz[slot_sort[sym_off[i] + s->arity]];
      mtab[i] = (u32 *)malloc(((size_t)ntup * vals + 1u) * sizeof(u32));
      if (mtab[i] == NULL) {
        ok = 0;
        break;
      }
      for (size_t j = 0u; j < (size_t)ntup * vals; j++) {
        u32 v = cdcl_new_var(msat);
        if (v == CDCL_NONE) {
          ok = 0;
          break;
        }
        mtab[i][j] = v;
      }
    }
    // Ground clauses over mixed-radix sort sizes.
    u64 tick = 0u;
    for (u32 ci = 0u; ci < g_fmb.ncl && ok && msat->ok; ci++) {
      const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
      u32 nv = w[0], nl = w[1];
      const u8 *vs = cl_vsort + (size_t)ci * FMB_MAX_CLAUSE_VARS;
      u32 e[FMB_MAX_CLAUSE_VARS];
      memset(e, 0, nv * sizeof(u32));
      for (;;) {
        if ((++tick & 0xFFFFu) == 0u && fmb_poll(NULL)) {
          ok = 0;
          break;
        }
        u32 m = 0u, p = 2u;
        int sat = 0;
        for (u32 i = 0u; i < nl; i++) {
          u32 kind = w[p] & 0xFFu, neg = (w[p] >> 8) & 1u;
          u32 si = w[p + 1u];
          const FmbSym *s = &g_fmb.sym[si];
          const u32 *a = w + p + 2u;
          switch (kind) {
            case FMB_K_PRED: {
              u32 ix = 0u;
              for (u32 k = 0u; k < s->arity; k++) {
                ix = ix * sz[slot_sort[sym_off[si] + k]] + e[a[k]];
              }
              g_fmb_buf[m++] = cdcl_lit(mtab[si][ix], (int)neg);
              p += 2u + s->arity;
              break;
            }
            case FMB_K_FUN: {
              u32 ix = 0u;
              for (u32 k = 0u; k < s->arity; k++) {
                ix = ix * sz[slot_sort[sym_off[si] + k]] + e[a[k]];
              }
              u32 rsz = sz[slot_sort[sym_off[si] + s->arity]];
              g_fmb_buf[m++] = cdcl_lit(mtab[si][(size_t)ix * rsz + e[a[s->arity]]], (int)neg);
              p += 3u + s->arity;
              break;
            }
            case FMB_K_EQ: {
              if ((e[a[0]] == e[a[1]]) != (neg != 0u)) {
                sat = 1;
              }
              p += 4u;
              break;
            }
            default:
              p += 2u;
              break;
          }
        }
        if (!sat) {
          cdcl_add_clause(msat, g_fmb_buf, m);
          if (msat->oom) {
            ok = 0;
            break;
          }
        }
        if (!msat->ok) {
          break;
        }
        int end = 1;
        for (u32 k = nv; k-- > 0;) {
          if (++e[k] < sz[vs[k]]) {
            end = 0;
            break;
          }
          e[k] = 0u;
        }
        if (end) {
          break;
        }
      }
    }
    // Functionality, totality, and per-sort constant symmetry breaking.
    u32 nconst[FMB_MS_MAX_SORTS];
    memset(nconst, 0, sizeof nconst);
    for (u32 i = 0u; i < g_fmb.nsym && ok && msat->ok; i++) {
      const FmbSym *s = &g_fmb.sym[i];
      if (s->pred) {
        continue;
      }
      u32 ntup = 1u;
      for (u32 k = 0u; k < s->arity; k++) {
        ntup *= sz[slot_sort[sym_off[i] + k]];
      }
      u32 rsr = slot_sort[sym_off[i] + s->arity];
      u32 rsz = sz[rsr];
      for (u32 t = 0u; t < ntup && ok && msat->ok; t++) {
        const u32 *cell = mtab[i] + (size_t)t * rsz;
        for (u32 d2 = 1u; d2 < rsz; d2++) {
          for (u32 d1 = 0u; d1 < d2; d1++) {
            CdclLit b[2] = { cdcl_lit(cell[d1], 1), cdcl_lit(cell[d2], 1) };
            cdcl_add_clause(msat, b, 2u);
          }
        }
        for (u32 d = 0u; d < rsz; d++) {
          g_fmb_buf[d] = cdcl_lit(cell[d], 0);
        }
        cdcl_add_clause(msat, g_fmb_buf, rsz);
        if (msat->oom) {
          ok = 0;
        }
      }
      if (s->arity == 0u && ok && msat->ok) {
        u32 ci = nconst[rsr]++;
        for (u32 d = ci + 1u; d < rsz; d++) {
          CdclLit u = cdcl_lit(mtab[i][d], 1);
          cdcl_add_clause(msat, &u, 1u);
        }
      }
    }
    int r = (ok && msat->ok) ? cdcl_solve(msat, NULL, 0u, 0u) : 0;
    if (r == 1) {
      // Expand multi-sorted model to single domain of size max_sz by cloning
      // the last element of each monotonic sort, then verify via fmb_claim_tables.
      u32 max_ar = 0u;
      for (u32 i = 0u; i < g_fmb.nsym; i++) {
        if (g_fmb.sym[i].arity > max_ar) {
          max_ar = g_fmb.sym[i].arity;
        }
      }
      if (fmb_pow((double)max_sz, max_ar) <= 200000.0) {
        int vok = 1;
        for (u32 i = 0u; i < g_fmb.nsym && vok; i++) {
          FmbSym *s = &g_fmb.sym[i];
          u32 ntup = (u32)fmb_pow((double)max_sz, s->arity);
          free(s->val);
          s->val = (u32 *)calloc((size_t)ntup + 1u, sizeof(u32));
          if (s->val == NULL) {
            vok = 0;
            break;
          }
          u32 e[FMB_MAX_ARITY];
          memset(e, 0, sizeof e);
          u32 rsz = s->pred ? 1u : sz[slot_sort[sym_off[i] + s->arity]];
          for (u32 t = 0u; t < ntup; t++) {
            u32 mix = 0u;
            for (u32 k = 0u; k < s->arity; k++) {
              u32 asz = sz[slot_sort[sym_off[i] + k]];
              u32 clamped = (e[k] < asz) ? e[k] : (asz - 1u);
              mix = mix * asz + clamped;
            }
            if (s->pred) {
              s->val[t] = (msat->model[mtab[i][mix]] == 1) ? 1u : 0u;
            } else {
              for (u32 d = 0u; d < rsz; d++) {
                if (msat->model[mtab[i][(size_t)mix * rsz + d]] == 1) {
                  s->val[t] = d;
                  break;
                }
              }
            }
            for (u32 k = s->arity; k-- > 0;) {
              if (++e[k] < max_sz) {
                break;
              }
              e[k] = 0u;
            }
          }
        }
        if (vok) {
          fmb_claim_tables(text, max_sz);
          claimed = g_fmb_claimed;
        }
        if (!claimed) {
          for (u32 i = 0u; i < g_fmb.nsym; i++) {
            free(g_fmb.sym[i].val);
            g_fmb.sym[i].val = NULL;
          }
        }
      }
    }
    for (u32 i = 0u; i < g_fmb.nsym; i++) {
      free(mtab[i]);
    }
    cdcl_free(msat);
  }
  free(mtab);
  free(cl_vsort);
  free(slot_sort);
  free(sym_off);
  g_cli_fe_deadline = saved_wall;
  g_fmb.stopped = 0;
  return claimed;
}

static int fmb_loop(const char *text, u32 n, int resuming_solve, CdclLit act, int keep_on_wall) {
  const char *why = NULL;
  int can_resume = 0;
  while (why == NULL) {
    if (!resuming_solve) {
      n++;
      double el = 0.0, ec = 0.0;
      fmb_estimate(n, &el, &ec);
      if (n > FMB_MAX_N || g_fmb.lits + el > FMB_LIT_BUDGET || g_fmb.cells + ec > FMB_CELL_BUDGET) {
        if (!fmb_poll(NULL)) {
          fmb_try_multisorted(text, 1);
          if (g_fmb_claimed) {
            break;
          }
        }
        why = "ground clause budget";
        break;
      }
      if (fmb_poll(NULL)) {
        why = "the wall";
        can_resume = 1;
        g_fmb.cur_n = n - 1u;
        g_fmb.in_solve = 0u;
        break;
      }
      g_fmb.cells += ec;
      u32 actv = cdcl_new_var(g_fmb.sat);
      if (actv == CDCL_NONE || !fmb_tables(n)) {
        why = "OOM";
        break;
      }
      act = cdcl_lit(actv, 0);
      if (!fmb_ground(n) || !fmb_axioms(n, act)) {
        why = g_fmb.stopped ? "the wall" : "OOM";
        break;
      }
    }
    resuming_solve = 0;
    int r = g_fmb.sat->ok ? cdcl_solve(g_fmb.sat, &act, 1u, 0u) : 0;
    if (r == 1) {
      fmb_claim(text, n);
      if (g_fmb_claimed) {
        break;
      }
      why = "model refused";
      break;
    }
    if (r < 0) {
      if (g_fmb.stopped && !g_fmb.sat->oom) {
        why = "the wall";
        can_resume = 1;
        g_fmb.cur_n = n;
        g_fmb.cur_act = act;
        g_fmb.in_solve = 1u;
      } else {
        why = g_fmb.stopped ? "the wall" : "OOM";
      }
      break;
    }
    if (!g_fmb.sat->ok) {
      why = "no model of any size from here on";
      break;
    }
    CdclLit off = act ^ 1u;
    cdcl_add_clause(g_fmb.sat, &off, 1u);
    if (n == 2u && !g_fmb.ms_tried && !fmb_poll(NULL)) {
      g_fmb.ms_tried = 1u;
      if (fmb_try_multisorted(text, 0)) {
        break;
      }
    }
  }
  int claimed = g_fmb_claimed;
  if (!claimed && g_fmb.stopped) {
    g_fmb_wall_stopped = 1;
  }
  if (!claimed && keep_on_wall && can_resume) {
    g_fmb.resumable = 1u;
    return 0;
  }
#ifndef THVM_TPTP_EMBEDDED
  u32 maxv = 0;
  for (u32 i = 0; i < g_fmb.ncl; i++) {
    u32 v = g_fmb.cl[g_fmb.cl_off[i]];
    maxv = (v > maxv) ? v : maxv;
  }
  fprintf(stderr, "FindProof: finite model builder stopped at size %u: %s "
          "(%u flat clause(s) of up to %u variables, %.0f ground literal(s), "
          "%llu conflict(s))\n",
          n, why != NULL ? why : "claimed", g_fmb.ncl, maxv, g_fmb.lits,
          (unsigned long long)(g_fmb.sat != NULL ? g_fmb.sat->conflicts : 0u));
#endif
  fmb_reset();
  free(g_fmb_pure);
  g_fmb_pure = NULL;
  g_fmb_pure_n = 0;
  return claimed;
}

// Search sizes 1, 2, ... until a model is claimed, the budget or the wall
// stops it, or no size can have one.  When keep_on_wall is set and the run
// pauses cleanly on the wall, g_fmb stays live for fmb_resume().
static int fmb_run_ex(FolClause **cls, int ncl, const char *text, int keep_on_wall) {
  fmb_reset();
  g_fmb_claimed = 0;
  g_fmb_wall_stopped = 0;
  u8 *skind = NULL;
  u32 *sarity = NULL;
  const char *why = fmb_refusal(text, &skind, &sarity);
  free(skind);
  free(sarity);
  if (why != NULL) {
#ifndef THVM_TPTP_EMBEDDED
    fprintf(stderr, "FindProof: finite model builder not run: a claim would be refused: %s\n", why);
#endif
    return 0;
  }
  int mini = (ncl <= (int)FMB_MINI_CLAUSES) && fmb_clausify();
  for (u32 i = 0; mini && i < g_fmb_nmcls && why == NULL; i++) {
    why = fmb_flatten(g_fmb_mcls[i]);
  }
  fmb_mcls_free();
  if (!mini || why != NULL) {
#ifndef THVM_TPTP_EMBEDDED
    fprintf(stderr, "FindProof: finite model builder: the front end's clauses (%s)\n",
            mini ? why : "the miniscoped clausification stopped");
#endif
    fmb_reset();
    why = NULL;
    for (int i = 0; i < ncl && why == NULL; i++) {
      if (cls[i] != NULL) {
        why = fmb_flatten(cls[i]);
      }
    }
  }
  if (why != NULL) {
    fmb_reset();
    free(g_fmb_pure);
    g_fmb_pure = NULL;
    g_fmb_pure_n = 0;
    return 0;
  }
  g_fmb.sat = cdcl_new();
  if (g_fmb.sat == NULL) {
    fmb_reset();
    free(g_fmb_pure);
    g_fmb_pure = NULL;
    g_fmb_pure_n = 0;
    return 0;
  }
  g_fmb.sat->poll = fmb_poll;
  g_fmb.sat->mem_limit = (u64)200u << 20;
  return fmb_loop(text, 0u, 0, CDCL_NONE, keep_on_wall);
}

static int fmb_resume(const char *text, int keep_on_wall) {
  if (!g_fmb.resumable || g_fmb.sat == NULL) {
    return 0;
  }
  g_fmb.resumable = 0u;
  g_fmb.stopped = 0;
  return fmb_loop(text, g_fmb.cur_n, (int)g_fmb.in_solve, g_fmb.cur_act, keep_on_wall);
}

static int fmb_run(FolClause **cls, int ncl, const char *text) {
  return fmb_run_ex(cls, ncl, text, 0);
}

// Input whose models a claim refuses whatever they are: arithmetic (TFA),
// polymorphic (TF1), higher-order (THF), or native sort-indexed equality.
// Monotyped TF0/TX0 under tag erasure is equisatisfiable (docs/ATP/typed_first_order.md).
static int fmb_input_refused(void) {
  return g_cli_tfa || g_cli_tf1 || g_cli_thf || g_te_native_neq != 0;
}

#ifndef THVM_TPTP_EMBEDDED
// The fmb slot of a concurrent schedule (run_schedule): a tenth of the
// wall, between 1 and 15 seconds.
static double fmb_slot_sec(double wall) {
  double b = 0.1 * wall;
  if (b < 1.0) {
    b = 1.0;
  }
  if (b > 15.0) {
    b = 15.0;
  }
  return b;
}

// Called by tp_fof_load after the one-element gate on the full clause set:
// the fmb lane runs the builder over its whole wall, then gives up.
static void fmb_lane(FolClause **cls, int ncl, const char *text) {
  if (!fmb_slice_mode() || g_fof_split_child) {
    return;
  }
  g_tp_giveup_hook = NULL;
  if (!fmb_mode()) {
    tp_giveup("finite model builder: off");
  }
  if (fmb_input_refused()) {
    tp_giveup("finite model builder: typed, arithmetic or higher-order input");
  }
  fmb_run(cls, ncl, text);
  tp_giveup("finite model builder: no model");
}
#endif
