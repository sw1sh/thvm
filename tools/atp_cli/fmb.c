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
//   stops without a verdict.  The SAT search polls the wall.  When the
//   input is monotone, a size not decided within FMB_SIZE_CONFLICTS is
//   passed by for the next one; once the budget stops the climb, the sizes
//   passed by are revisited with doubling budgets (fmb_revisit).
// * Sorts: past size 2, a multi-sorted search over inferred sorts (see
//   "multi-sorted search" below) sizes each sort apart.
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
#define FMB_MAX_COND    16u
#define FMB_MAX_N       64u
#define FMB_LIT_BUDGET  40e6
#define FMB_CELL_BUDGET 4e6
#define FMB_EVAL_BUDGET 400e6
#define FMB_SIZE_CONFLICTS 30000u
#define FMB_PROBE_CONFLICTS 256u
#define FMB_OPEN_MAX 64u
#define FMB_DEEP_N 9u
#define FMB_MS_MAX_SORTS 1023u
#define FMB_MS_FREE_SORTS 255u   // that may grow one by one
#define FMB_MS_WORDS     (FMB_MS_MAX_SORTS / 64u + 1u)
#define FMB_MAX_TAGS     255u

enum { FMB_K_PRED = 1, FMB_K_FUN = 2, FMB_K_EQ = 3, FMB_K_TRUE = 4 };

typedef struct {
  u32  lab;        // input label, absent on private predicates and constants
  u32  arity;
  u8   pred;
  u8   internal;
  u8   identity;   // a sort tag, read as the identity (fmb_untag)
  u16  tag;        // the tag of the symbol's result sort, by number from 1
  u32 *tab;        // SAT variable of each cell at the current size
  u32 *val;        // the model's table at the claimed size
} FmbSym;

typedef struct {
  FmbSym sym;
  u32    record, side;
} FmbElim;

// A positive equation before splitting: the slot it speaks of, whether a
// variable of it is naked, and the tag of its sort.
typedef struct {
  u32 sym, pos;
  u16 tag;
  u8  naked;
} FmbPeq;

typedef struct {
  u8  kind;
  u8  neg;
  u32 sym;                     // of an equation of variables its sort's tag
  u32 a[FMB_MAX_ARITY + 1u];   // variables: arguments, then a function's value
} FmbLit;

enum {
  FMB_RESUME_GROUND,
  FMB_RESUME_SOLVE,
  FMB_RESUME_VERIFY,
  FMB_RESUME_SORTS,
};

// Variables of a flat clause that differ pairwise in every instance.
typedef struct {
  u16 n, var;   // how many, and one of them
} FmbApart;

typedef struct {
  FmbSym *sym;
  u32     nsym, sym_cap;
  u64    *hkey;
  u32    *hval;                // symbol index + 1, 0 empty
  u32     hcap;
  u8      define;              // name ground equation sides before flattening
  u32    *def_slot, *def_word;
  u32     ndef, def_n, def_cap;
  FmbSym  cond[FMB_MAX_COND];
  u32     ncond, nguards;
  FmbElim *elim;
  u32     nelim;
  u32    *cl;                  // flat clauses: nvars, nlits, then literals
  u64     cl_n, cl_cap;
  u64    *cl_off;
  u32     ncl, cl_off_cap;
  FmbApart *apart;          // per clause (fmb_aparts), of the first napart
  u32     napart;
  Cdcl   *sat;
  u32     n;
  u32     start_n;             // first uniform size to solve
  u8      ratio10;             // constant symmetry prefix in tenths of the size
  u8      binary_cells;        // include off-diagonal entries in the symmetry order
  u8      uniform_only;        // all adjusted sorts share one carrier
  u8      probe;               // limit the initial grounding and uniform SAT work
  double  lits, cells;
  double  eval_pause;          // optional work limit for this evaluation
  int     stopped;             // the wall passed
  u32     cur_n;               // suspended size when resumable
  CdclLit cur_act;             // suspended size's totality assumption
  u8      resume_phase;        // next operation on the suspended size
  u8      resumable;           // suspended on the wall or the probe budget
  u8      ms_tried;            // 1 if multi-sorted pass already ran
  u8      peq_free;            // a positive equation of variables in no slot
  FmbPeq *peq;                 // fmb_note_peq
  u32     npeq, peq_cap;
  u32     ntags;               // the sort tags of typed input: labels, symbols + 1
  u32     tag_lab[FMB_MAX_TAGS], tag_sym[FMB_MAX_TAGS];
  u32     nopen;               // sizes passed by, ascending: fmb_revisit
  u32     open_n[FMB_OPEN_MAX];
  CdclLit open_act[FMB_OPEN_MAX];
  u64     open_budget[FMB_OPEN_MAX];
  u8      mono;                // fmb_monotone(), read at size 1
  u32     refuted_n;           // every size up to this one refuted
  u32    *cord;                // the constants in input order: fmb_const_order
  u32     ncord, cord_nsym;
  u16    *csort;               // the inferred sort of cord[k]
  u32    *cprev;               // the cord position of the previous constant of that sort
  u8      csorts;              // the constants span two sorts or more
} Fmb;

static Fmb g_fmb;
static int g_fmb_typed = 0;    // main.c: the input was typed (tff), erased to fof
static int g_fmb_declared = 0; // the search by declared sorts: FmbOptions
static u32 te_tag_labels(u32 *out, u32 cap);  // tff_erase.c
static char *g_fmb_decl = NULL;  // tff_erase.c: the typed input's symbols as declared, NUL-separated
static u32   g_fmb_ndecl = 0u, g_fmb_decl_len = 0u, g_fmb_decl_cap = 0u;
static int g_fmb_corrupt = 0;  // test hook: negate the found predicate tables before the check
static int g_fmb_pass = 0;     // test hook: pass every new size by unsolved
static int g_fmb_claimed = 0;  // embedded mode: verified finite model found
static int g_fmb_wall_stopped = 0;
static int g_fmb_ms_only = 0;  // a resumed slice runs the multi-sorted search alone
static int g_fmb_deep = 0;     // the last climb ended deep without a model (fmb_deep)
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

static void fmb_ms_free(void);

static int fmb_trace(void) {
  const char *e = getenv("THVM_FMB_TRACE");
  return e != NULL && e[0] != '\0' && e[0] != '0';
}

static Cdcl *fmb_cdcl_new(void) {
  Cdcl *solver = cdcl_new();
  const char *opt = getenv("THVM_FMB_CDCL_CHRONO");
  if (solver != NULL && opt != NULL && strcmp(opt, "1") == 0) {
    solver->chrono = 1u;
  }
  const char *reuse = getenv("THVM_FMB_CDCL_REUSE");
  if (solver != NULL && reuse != NULL && strcmp(reuse, "1") == 0) {
    solver->reuse = 1u;
  }
  return solver;
}

static void fmb_trace_cdcl(const Cdcl *solver, const char *phase) {
  const char *reuse = getenv("THVM_FMB_CDCL_REUSE");
  if (solver->reuse || (reuse != NULL && strcmp(reuse, "0") == 0)) {
    fprintf(stderr, "fmb cdcl %s reuse=%u restarts=%llu hits=%llu levels=%llu capped=%llu "
                    "decisions=%llu propagations=%llu\n",
            phase, (unsigned)solver->reuse, (unsigned long long)solver->restarts,
            (unsigned long long)solver->reuse_hits, (unsigned long long)solver->reuse_levels,
            (unsigned long long)solver->reuse_capped, (unsigned long long)solver->decisions,
            (unsigned long long)solver->propagations);
  }
  if (solver->chrono) {
    fprintf(stderr, "fmb cdcl %s chrono=1 decisions=%llu jumps=%llu\n", phase,
            (unsigned long long)solver->decisions, (unsigned long long)solver->chronos);
  }
}

static void fmb_reset(void) {
  fmb_ms_free();
  free(g_fmb.peq);
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    free(g_fmb.sym[i].tab);
    free(g_fmb.sym[i].val);
  }
  free(g_fmb.sym); free(g_fmb.hkey); free(g_fmb.hval);
  for (u32 i = 0; i < g_fmb.ncond; i++) {
    free(g_fmb.cond[i].val);
  }
  for (u32 i = 0; i < g_fmb.nelim; i++) {
    free(g_fmb.elim[i].sym.val);
  }
  free(g_fmb.elim);
  free(g_fmb.def_slot);
  free(g_fmb.def_word);
  free(g_fmb.cl); free(g_fmb.cl_off); free(g_fmb.apart);
  free(g_fmb.cord);
  free(g_fmb.csort);
  free(g_fmb.cprev);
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

static u32 fmb_new_sym(u32 lab, u32 arity, int pred, int internal) {
  if (!cdcl_grow((void **)&g_fmb.sym, &g_fmb.sym_cap, (u64)g_fmb.nsym + 1u, sizeof(FmbSym))) {
    tp_giveup("OOM in the finite model builder");
  }
  FmbSym *s = &g_fmb.sym[g_fmb.nsym];
  memset(s, 0, sizeof *s);
  s->lab = lab;
  s->arity = arity;
  s->pred = (u8)pred;
  s->internal = (u8)internal;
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

static int fmb_u64_cmp(const void *a, const void *b) {
  u64 x = *(const u64 *)a, y = *(const u64 *)b;
  return (x > y) - (x < y);
}

static void fmb_decl_reset(void) {
  g_fmb_ndecl = 0u;
  g_fmb_decl_len = 0u;
}

static void fmb_decl_add(const char *name) {
  u32 len = (u32)strlen(name) + 1u;
  if (g_fmb_decl_len + len > g_fmb_decl_cap) {
    u32 cap = 2u * (g_fmb_decl_len + len) + 4096u;
    char *b = (char *)realloc(g_fmb_decl, cap);
    if (b == NULL) {
      return;
    }
    g_fmb_decl = b;
    g_fmb_decl_cap = cap;
  }
  memcpy(g_fmb_decl + g_fmb_decl_len, name, len);
  g_fmb_decl_len += len;
  g_fmb_ndecl++;
}

fn u32 fmb_name_hash(const char *s) {
  u32 h = 2166136261u;
  for (; *s != '\0'; s++) {
    h = (h ^ (u8)*s) * 16777619u;
  }
  return h;
}

// A binary predicate whose ground facts form chains: no constant has two
// successors or two predecessors under it.  edge[3e..3e+2] is (predicate,
// from, to); the facts of other predicates are dropped, the rest keep
// their order as pairs (from, to).  The number kept, or 0xFFFFFFFF when
// memory runs out.
static u32 fmb_chain_facts(u32 *edge, u32 ne) {
  u32 ns = g_fmb.nsym;
  u32 *outc = (u32 *)calloc((size_t)ns + 1u, sizeof(u32));
  u32 *inc = (u32 *)calloc((size_t)ns + 1u, sizeof(u32));
  u8 *bad = (u8 *)calloc((size_t)ns + 1u, 1u);
  u64 *byp = (u64 *)malloc((size_t)ne * sizeof(u64));
  if (outc == NULL || inc == NULL || bad == NULL || byp == NULL) {
    free(outc);
    free(inc);
    free(bad);
    free(byp);
    return 0xFFFFFFFFu;
  }
  for (u32 e = 0; e < ne; e++) {
    byp[e] = ((u64)edge[3u * e] << 32) | e;
  }
  qsort(byp, ne, sizeof(u64), fmb_u64_cmp);
  for (u32 lo = 0, hi = 0; lo < ne; lo = hi) {
    u32 p = (u32)(byp[lo] >> 32);
    for (hi = lo; hi < ne && (u32)(byp[hi] >> 32) == p; hi++) {
      u32 e = (u32)byp[hi];
      if (++outc[edge[3u * e + 1u]] > 1u || ++inc[edge[3u * e + 2u]] > 1u) {
        bad[p] = 1u;
      }
    }
    for (u32 k = lo; k < hi; k++) {
      u32 e = (u32)byp[k];
      outc[edge[3u * e + 1u]] = 0u;
      inc[edge[3u * e + 2u]] = 0u;
    }
  }
  u32 k = 0u;
  for (u32 e = 0; e < ne; e++) {
    if (!bad[edge[3u * e]]) {
      u32 from = edge[3u * e + 1u], to = edge[3u * e + 2u];
      edge[2u * k] = from;
      edge[2u * k + 1u] = to;
      k++;
    }
  }
  free(outc);
  free(inc);
  free(bad);
  free(byp);
  return k;
}

// The constants of untyped input on ground binary facts p(c, d), c != d,
// of a predicate whose facts form chains (fmb_chain_facts), ranked breadth
// first along them: from each constant no fact enters, in the order of
// the text, then from those left (cycles).  The text of a bounded model
// checking problem may list its facts from the last state down: numbered
// as named, HWV042+2's climb ran against its chain of states and stopped
// at 11 elements; from constB0 on, the model at 16 takes 21 conflicts.
// Facts that branch are left alone: ordered along them, the KRS status
// constants slowed KRS198+1's model from 1.6 s to 3.0 s.  key[0..m) as
// fmb_const_rank makes it (rank << 32 | symbol); 0 when memory runs out.
static int fmb_fact_order(u64 *key, u32 m) {
  u32 ns = g_fmb.nsym, ne = 0u;
  u32 *edge = (u32 *)malloc(((size_t)g_fmb.ncl + 1u) * 3u * sizeof(u32));
  if (edge == NULL) {
    return 0;
  }
  for (u32 ci = 0; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    if (w[0] != 2u || w[1] != 3u) {
      continue;
    }
    u32 c[2] = { 0xFFFFFFFFu, 0xFFFFFFFFu }, pv[2] = { 0u, 0u }, ps = 0u;
    int npred = 0, ok = 1;
    u32 p = 2u;
    for (u32 i = 0; i < 3u && ok; i++) {
      u32 kind = w[p] & 0xFFu, neg = (w[p] >> 8) & 1u;
      const FmbSym *s = &g_fmb.sym[w[p + 1u]];
      if (kind == FMB_K_PRED && !neg && s->arity == 2u && npred == 0) {
        ps = w[p + 1u];
        pv[0] = w[p + 2u];
        pv[1] = w[p + 3u];
        npred = 1;
        p += 4u;
      } else if (kind == FMB_K_FUN && neg && s->arity == 0u && w[p + 2u] < 2u &&
                 c[w[p + 2u]] == 0xFFFFFFFFu) {
        c[w[p + 2u]] = w[p + 1u];
        p += 3u;
      } else {
        ok = 0;
      }
    }
    if (ok && npred && pv[0] != pv[1] && c[0] != 0xFFFFFFFFu && c[1] != 0xFFFFFFFFu) {
      edge[3u * ne] = ps;
      edge[3u * ne + 1u] = c[pv[0]];
      edge[3u * ne + 2u] = c[pv[1]];
      ne++;
    }
  }
  ne = (ne > 0u) ? fmb_chain_facts(edge, ne) : 0u;
  if (ne == 0u || ne == 0xFFFFFFFFu) {
    free(edge);
    return ne == 0u;
  }
  u32 *start = (u32 *)calloc((size_t)ns + 1u, sizeof(u32));
  u32 *fill = (u32 *)malloc(((size_t)ns + 1u) * sizeof(u32));
  u32 *indeg = (u32 *)calloc((size_t)ns + 1u, sizeof(u32));
  u32 *order = (u32 *)malloc(((size_t)ns + 1u) * sizeof(u32));
  u32 *adj = (u32 *)malloc((size_t)ne * sizeof(u32));
  u8 *seen = (u8 *)calloc((size_t)ns + 1u, 1u);
  int ok = start != NULL && fill != NULL && indeg != NULL && order != NULL && adj != NULL && seen != NULL;
  if (ok) {
    for (u32 e = 0; e < ne; e++) {
      start[edge[2u * e] + 1u]++;
      indeg[edge[2u * e + 1u]]++;
    }
    for (u32 i = 0; i < ns; i++) {
      start[i + 1u] += start[i];
      fill[i] = start[i];
    }
    for (u32 e = 0; e < ne; e++) {
      adj[fill[edge[2u * e]]++] = edge[2u * e + 1u];
    }
    qsort(key, m, sizeof(u64), fmb_u64_cmp);
    u32 nord = 0u;
    for (int pass = 0; pass < 2; pass++) {
      for (u32 k = 0; k < m; k++) {
        u32 i = (u32)key[k];
        if (seen[i] || (start[i + 1u] == start[i] && indeg[i] == 0u) || (pass == 0 && indeg[i] != 0u)) {
          continue;
        }
        u32 head = nord;
        order[nord++] = i;
        seen[i] = 1u;
        while (head < nord) {
          u32 x = order[head++];
          for (u32 j = start[x]; j < start[x + 1u]; j++) {
            if (!seen[adj[j]]) {
              seen[adj[j]] = 1u;
              order[nord++] = adj[j];
            }
          }
        }
      }
    }
    for (u32 r = 0; r < nord; r++) {
      fill[order[r]] = r;
    }
    for (u32 k = 0; k < m; k++) {
      u32 i = (u32)key[k];
      if (seen[i]) {
        key[k] = ((u64)(0x40000000u + fill[i]) << 32) | i;
      }
    }
  }
  free(edge);
  free(start);
  free(fill);
  free(indeg);
  free(order);
  free(adj);
  free(seen);
  return ok;
}

// The rank of each constant in the symmetry order, into key[]: on typed
// input its declaration, else its first occurrence in the text (the
// parser's symbol table order); Vampire's fmbsso=occurrence numbers the
// symbols the same way.  Untyped input's constants on ground binary facts
// come first, along them (fmb_fact_order).  Constants the input lacks
// (Skolem constants) come last.  0 when memory runs out.
static int fmb_const_rank(u64 *key, u32 *m) {
  u32 cap = 0u, *tab = NULL;
  if (g_fmb_typed && g_fmb_ndecl > 0u) {
    for (cap = 16u; cap < 2u * g_fmb_ndecl; cap *= 2u) {
    }
    tab = (u32 *)calloc(cap, sizeof(u32));
    if (tab == NULL) {
      return 0;
    }
    for (u32 off = 0, r = 0; r < g_fmb_ndecl; r++) {
      const char *nm = g_fmb_decl + off;
      u32 sl = fmb_name_hash(nm) & (cap - 1u);
      while (tab[sl] != 0u && strcmp(g_fmb_decl + tab[sl] - 1u, nm) != 0) {
        sl = (sl + 1u) & (cap - 1u);
      }
      if (tab[sl] == 0u) {
        tab[sl] = off + 1u;
      }
      off += (u32)strlen(nm) + 1u;
    }
  }
  *m = 0u;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    const FmbSym *sy = &g_fmb.sym[i];
    if (sy->pred || sy->arity != 0u) {
      continue;
    }
    int ix = sy->internal ? -1 : pc_ix_of(sy->lab);
    u32 rank = (ix >= 0) ? 0x80000000u + (u32)ix : 0xFFFFFFFFu;
    if (tab != NULL && ix >= 0) {
      u32 sl = fmb_name_hash(pc_sym[ix]) & (cap - 1u);
      while (tab[sl] != 0u) {
        if (strcmp(g_fmb_decl + tab[sl] - 1u, pc_sym[ix]) == 0) {
          rank = tab[sl] - 1u;
          break;
        }
        sl = (sl + 1u) & (cap - 1u);
      }
    }
    key[(*m)++] = ((u64)rank << 32) | i;
  }
  int ok = (tab != NULL) || fmb_fact_order(key, *m);
  free(tab);
  return ok;
}

// The constants in the symmetry order (fmb_const_rank), the sequence of
// the least-number symmetry breaking.  The order decides how fast a model
// is found: the states of a bounded model checking problem (constB0 ..
// constB200 along nextState) in the order the clauses list them ran
// backwards, and a model at 13 elements took 6 s instead of 1 ms; on
// typed input the text lists them from constB200 down (HWV044_10) while
// declaring constB0 first.  NULL when memory runs out.
static const u32 *fmb_const_order(u32 *n) {
  if (g_fmb.cord == NULL || g_fmb.cord_nsym != g_fmb.nsym) {
    u64 *key = (u64 *)malloc(((size_t)g_fmb.nsym + 1u) * sizeof(u64));
    u32 *cord = (u32 *)realloc(g_fmb.cord, ((size_t)g_fmb.nsym + 1u) * sizeof(u32));
    if (cord != NULL) {
      g_fmb.cord = cord;
    }
    free(g_fmb.csort);
    free(g_fmb.cprev);
    g_fmb.csort = NULL;
    g_fmb.cprev = NULL;
    u32 m = 0u;
    if (key == NULL || cord == NULL || !fmb_const_rank(key, &m)) {
      free(key);
      g_fmb.cord_nsym = 0xFFFFFFFFu;
      return NULL;
    }
    qsort(key, m, sizeof(u64), fmb_u64_cmp);
    for (u32 k = 0; k < m; k++) {
      cord[k] = (u32)key[k];
    }
    free(key);
    g_fmb.cord = cord;
    g_fmb.ncord = m;
    g_fmb.cord_nsym = g_fmb.nsym;
  }
  *n = g_fmb.ncord;
  return g_fmb.cord;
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
  u16    vtag[FMB_MAX_CLAUSE_VARS];  // the tag it occurred under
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

// As in Vampire, FMB/DefinitionIntroduction.hpp:61-151, give ground
// arguments of literals one shared name per compound subterm. Names are
// private symbol indices, never parser labels. Only the original signature
// is used to evaluate a model or write its tables.
#define FMB_DEF_SLOTS 8192u

static void fmb_store(const FmbLit *lits, u32 nl);

// A flat definition name = func(c1,...,ck) needs only one variable for
// each distinct argument and one for the result. Every variable occurs
// in the function literal, so splitting cannot reduce the width.
static void fmb_def_emit(u32 name, u32 func, const u32 *arg, u32 k) {
  FmbLit lits[FMB_MAX_ARITY + 2u];
  u32    n = 0u;
  FmbLit app = {.kind = FMB_K_FUN, .neg = 1u, .sym = func};
  for (u32 j = 0; j < k; j++) {
    u32 v = 0u;
    while (v < n && lits[v].sym != arg[j]) {
      v++;
    }
    if (v == n) {
      lits[n++] = (FmbLit){.kind = FMB_K_FUN, .neg = 1u, .sym = arg[j], .a = {v}};
    }
    app.a[j] = v;
  }
  app.a[k] = n;
  lits[n] = app;
  lits[n + 1u] = (FmbLit){.kind = FMB_K_FUN, .sym = name, .a = {n}};
  fmb_store(lits, n + 2u);
}

// fmb_note_vars has already bounded the depth. Intern the ordered tuple
// (function, argument names) bottom up, without retaining heap terms.
static u32 fmb_def_intern(Term t) {
  u32 k = term_ctr_n(t);
  if (k > FMB_MAX_ARITY) {
    return UINT32_MAX;
  }
  if (k == 0u) {
    return fmb_sym(term_ext(t), 0u, 0);
  }
  u32 arg[FMB_MAX_ARITY];
  for (u32 j = 0; j < k; j++) {
    arg[j] = fmb_def_intern(term_ctr_at(t, j));
    if (arg[j] == UINT32_MAX) {
      return UINT32_MAX;
    }
  }
  u32 func = fmb_sym(term_ext(t), k, 0);
  u32 h  = func;
  for (u32 j = 0; j < k; j++) {
    h = (h ^ arg[j]) * 16777619u;
  }
  if (g_fmb.def_slot == NULL) {
    g_fmb.def_slot = (u32 *)calloc(FMB_DEF_SLOTS, sizeof(u32));
    if (g_fmb.def_slot == NULL) {
      tp_giveup("OOM in the finite model builder");
    }
  }
  u32 sl = (h ^ (h >> 16)) & (FMB_DEF_SLOTS - 1u);
  while (g_fmb.def_slot[sl] != 0u) {
    const u32 *w = g_fmb.def_word + g_fmb.def_slot[sl] - 1u;
    if (w[0] == func && memcmp(w + 2u, arg, k * sizeof(u32)) == 0) {
      return w[1];
    }
    sl = (sl + 1u) & (FMB_DEF_SLOTS - 1u);
  }
  if (g_fmb.ndef >= FMB_DEF_SLOTS / 2u) {
    return UINT32_MAX;
  }
  u32 off = g_fmb.def_n;
  if (!cdcl_grow((void **)&g_fmb.def_word, &g_fmb.def_cap, off + k + 2u, sizeof(u32))) {
    tp_giveup("OOM in the finite model builder");
  }
  u32 name = fmb_new_sym(UINT32_MAX, 0u, 0, 1);
  g_fmb.def_slot[sl] = off + 1u;
  u32 *w = g_fmb.def_word + off;
  w[0] = func;
  w[1] = name;
  memcpy(w + 2u, arg, k * sizeof(u32));
  g_fmb.def_n += k + 2u;
  g_fmb.ndef++;
  fmb_def_emit(name, func, arg, k);
  return name;
}

static u32 fmb_def_name(Term t) {
  if (!g_fmb.define || term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u || !atp_term_is_ground(t)) {
    return UINT32_MAX;
  }
  return fmb_def_intern(t);
}

// Typed input arrives with its sorts erased, the variables of a sort s that
// is not monotonic wrapped as tag_s(X), and tag_s(f(..)) = f(..) for every
// function into s (tff_erase.c).  The search by declared sorts keeps the
// sorts instead: a tag is the identity on its sort, which gets a size of its
// own, and the model reads tag_s outside the sort as its last element.
// Flattened as a function, tag_s(X) = tag_s(Y) would take four variables,
// not two.
static Term fmb_untag(FmbFlat *f, Term t) {
  u32 k = 0u;
  while (g_fmb.ntags != 0u && term_tag(t) == TAG_CTR && term_ctr_n(t) == 1u) {
    u32 i = 0u;
    while (i < g_fmb.ntags && g_fmb.tag_lab[i] != term_ext(t)) {
      i++;
    }
    if (i == g_fmb.ntags) {
      break;
    }
    k = i + 1u;
    if (g_fmb.tag_sym[i] == 0u) {
      u32 sym = fmb_sym(term_ext(t), 1u, 0);
      g_fmb.sym[sym].identity = 1u;
      g_fmb.sym[sym].tag = (u16)k;
      g_fmb.tag_sym[i] = sym + 1u;
    }
    t = term_ctr_at(t, 0u);
  }
  if (k != 0u && term_tag(t) == TAG_CTR && term_ctr_n(t) <= FMB_MAX_ARITY) {
    u32 sym = fmb_sym(term_ext(t), term_ctr_n(t), 0);
    g_fmb.sym[sym].tag = (u16)k;
  }
  for (u32 i = 0u; k != 0u && term_tag(t) == TAG_FVR && i < f->nvid; i++) {
    if (f->vid[i] == term_ext(t)) {
      f->vtag[i] = (u16)k;
    }
  }
  return t;
}

// The local variable naming term t; definitions f(..) != z join the clause.
static u32 fmb_flat_term(FmbFlat *f, Term t, u32 depth) {
  if (f->bad) {
    return 0u;
  }
  t = fmb_untag(f, t);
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
  u32 name = depth == 0u ? fmb_def_name(t) : UINT32_MAX;
  u32 k    = name == UINT32_MAX ? term_ctr_n(t) : 0u;
  if (k > FMB_MAX_ARITY) {
    f->bad = "a function past the builder's arity bound";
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
  l->sym = name == UINT32_MAX ? fmb_sym(term_ext(t), k, 0) : name;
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

// Inverse of the Horn encoding in ifeq10.c (i10_encode). The axiom
// q(X,X,Y,Z) = Y forces q(a,b,c,d) = d to imply a != b or c = d.
// When all uses have this form, choosing d off the diagonal gives the
// converse and removes a four-argument table from the SAT search.
static FmbSym *fmb_conditional(u32 lab) {
  for (u32 i = 0; i < g_fmb.ncond; i++) {
    if (g_fmb.cond[i].lab == lab) {
      return &g_fmb.cond[i];
    }
  }
  return NULL;
}

static u32 fmb_conditional_axiom(const FolClause *c) {
  if (c->lits[0].sign) {
    return UINT32_MAX;
  }
  Term a = c->lits[0].atom;
  Term s = term_ctr_at(a, 0u), t = term_ctr_at(a, 1u);
  if (term_tag(s) == TAG_FVR) {
    s = t;
    t = term_ctr_at(a, 0u);
  }
  if (term_tag(s) != TAG_CTR || term_ctr_n(s) != 4u || term_tag(t) != TAG_FVR) {
    return UINT32_MAX;
  }
  u32 v[4];
  for (u32 j = 0; j < 4u; j++) {
    Term u = term_ctr_at(s, j);
    if (term_tag(u) != TAG_FVR) {
      return UINT32_MAX;
    }
    v[j] = term_ext(u);
  }
  if (v[0] != v[1] || v[2] != term_ext(t) ||
      v[0] == v[2] || v[0] == v[3] || v[2] == v[3]) {
    return UINT32_MAX;
  }
  return term_ext(s);
}

static int fmb_conditional_head(Term s, Term t) {
  return term_tag(s) == TAG_CTR && term_ctr_n(s) == 4u &&
         fmb_conditional(term_ext(s)) != NULL && fmb_term_eq(term_ctr_at(s, 3u), t, 0u);
}

static void fmb_flat_eq(FmbFlat *f, Term s, Term t, int neg) {
  s = fmb_untag(f, s);
  t = fmb_untag(f, t);
  if (term_tag(s) == TAG_FVR && term_tag(t) == TAG_FVR) {
    FmbLit *l = fmb_push_lit(f);
    if (l != NULL) {
      l->kind = FMB_K_EQ;
      l->neg = (u8)neg;
      l->a[0] = fmb_flat_term(f, s, 0u);
      l->a[1] = fmb_flat_term(f, t, 0u);
      l->sym = f->vtag[l->a[0]] != 0u ? f->vtag[l->a[0]] : f->vtag[l->a[1]];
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
  u32 name = fmb_def_name(s);
  u32 y    = fmb_flat_term(f, t, 0u);
  u32 ks   = name == UINT32_MAX ? term_ctr_n(s) : 0u;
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
  l->sym = name == UINT32_MAX ? fmb_sym(term_ext(s), ks, 0) : name;
  memcpy(l->a, args, ks * sizeof(u32));
  l->a[ks] = y;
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
    if (!neg && g_fmb.ncond) {
      while (!f->bad) {
        if (!fmb_conditional_head(s, t)) {
          if (!fmb_conditional_head(t, s)) {
            break;
          }
          Term tmp = s;
          s = t;
          t = tmp;
        }
        fmb_flat_eq(f, term_ctr_at(s, 0u), term_ctr_at(s, 1u), 1);
        g_fmb.nguards++;
        s = term_ctr_at(s, 2u);
      }
    }
    if (!f->bad) {
      fmb_flat_eq(f, s, t, neg);
    }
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

// The first slot (argument or value position) of each symbol, nsym + 1
// entries, and the first variable of each flat clause, ncl + 1; 0 when
// there are no slots or too many to number.
static int fmb_slot_offsets(u32 *sym_off, u64 *cl_voff) {
  u64 nslots = 0u;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    sym_off[i] = (u32)nslots;
    nslots += g_fmb.sym[i].arity + (g_fmb.sym[i].pred ? 0u : 1u);
  }
  sym_off[g_fmb.nsym] = (u32)nslots;
  u64 nvt = 0u;
  for (u32 ci = 0; ci < g_fmb.ncl; ci++) {
    cl_voff[ci] = nvt;
    nvt += g_fmb.cl[g_fmb.cl_off[ci]];
  }
  cl_voff[g_fmb.ncl] = nvt;
  return nslots > 0u && nslots + nvt < 0x7FFFFFFFu;
}

// Sort inference over the flat clauses: the slots that one variable of a
// clause occupies, or that an equation x = y joins, fall into one sort
// (union-find over slots and variables).  The slots of a tag stand for its
// sort: a naked variable's sort joins them, for its elements are all of the
// sort's.  Fills slot_sort (one per slot)
// and var_sort (one per clause variable); *free_sort is the sort of the
// variables in no slot, 0xFFFFFFFF when there are none.  0 past
// the sorts a search can take or when memory runs out.
static int fmb_infer_sorts(const u32 *sym_off, const u64 *cl_voff, u16 *slot_sort, u16 *var_sort,
                           u32 *nsorts, u32 *free_sort) {
  u64 nslots = sym_off[g_fmb.nsym], nvt = cl_voff[g_fmb.ncl];
  u32 nn = (u32)(nslots + nvt);
  u32 *uf = (u32 *)malloc((size_t)nn * sizeof(u32));
  u16 *root_sort = (u16 *)malloc((size_t)nn * sizeof(u16));
  if (uf == NULL || root_sort == NULL) {
    free(uf);
    free(root_sort);
    return 0;
  }
  for (u32 i = 0; i < nn; i++) {
    uf[i] = i;
    root_sort[i] = 0xFFFFu;
  }
  for (u32 ci = 0; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    u32 base = (u32)(nslots + cl_voff[ci]);
    u32 p = 2u;
    for (u32 i = 0; i < w[1]; i++) {
      u32 kind = w[p] & 0xFFu, si = w[p + 1u];
      const u32 *a = w + p + 2u;
      switch (kind) {
        case FMB_K_PRED:
        case FMB_K_FUN: {
          u32 na = g_fmb.sym[si].arity + (kind == FMB_K_FUN ? 1u : 0u);
          for (u32 k = 0; k < na; k++) {
            fmb_uf_union(uf, base + a[k], sym_off[si] + k);
          }
          p += 2u + na;
          break;
        }
        case FMB_K_EQ:
          fmb_uf_union(uf, base + a[0], base + a[1]);
          if (si != 0u) {
            fmb_uf_union(uf, base + a[0], sym_off[g_fmb.tag_sym[si - 1u] - 1u]);
          }
          p += 4u;
          break;
        default:
          p += 2u;
          break;
      }
    }
  }
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    if (g_fmb.sym[i].identity) {
      fmb_uf_union(uf, sym_off[i], sym_off[i] + 1u);
    }
  }
  for (u32 i = 0; i < g_fmb.npeq; i++) {
    const FmbPeq *e = &g_fmb.peq[i];
    const FmbSym *sy = &g_fmb.sym[e->sym];
    u32 tag = (e->tag != 0u || e->pos != sy->arity) ? e->tag : sy->tag;   // read later in the input
    if (e->naked && tag != 0u) {
      fmb_uf_union(uf, sym_off[e->sym] + e->pos, sym_off[g_fmb.tag_sym[tag - 1u] - 1u]);
    }
  }
  u32 most = g_fmb_declared ? FMB_MS_MAX_SORTS : FMB_MS_FREE_SORTS;
  u32 ns = 0u, fs = 0xFFFFFFFFu;
  int ok = 1;
  for (u32 i = 0; i < nn && ok; i++) {
    u32 r = fmb_uf_find(uf, i);
    if (root_sort[r] == 0xFFFFu) {
      if (i >= nslots && fs != 0xFFFFFFFFu) {
        root_sort[r] = (u16)fs;
      } else if (ns >= most) {
        ok = 0;
        break;
      } else {
        if (i >= nslots) {
          fs = ns;
        }
        root_sort[r] = (u16)ns++;
      }
    }
    if (i < nslots) {
      slot_sort[i] = root_sort[r];
    } else {
      var_sort[i - nslots] = root_sort[r];
    }
  }
  free(uf);
  free(root_sort);
  *nsorts = ns;
  *free_sort = fs;
  return ok;
}

// The inferred sort of each constant of the symmetry order cord[0..m-1]
// and the position of the previous constant of that sort, for
// fmb_axioms; one sort for all when the inference fails.  0 when memory
// runs out.
static int fmb_const_chain(const u32 *cord, u32 m) {
  if (g_fmb.csort != NULL) {
    return 1;
  }
  u16 *cs = (u16 *)calloc((size_t)m + 1u, sizeof(u16));
  u32 *cp = (u32 *)malloc(((size_t)m + 1u) * sizeof(u32));
  u32 *sym_off = (u32 *)malloc(((size_t)g_fmb.nsym + 1u) * sizeof(u32));
  u64 *cl_voff = (u64 *)malloc(((size_t)g_fmb.ncl + 1u) * sizeof(u64));
  u16 *slot_sort = NULL, *var_sort = NULL;
  if (cs == NULL || cp == NULL || sym_off == NULL || cl_voff == NULL) {
    free(cs);
    free(cp);
    free(sym_off);
    free(cl_voff);
    return 0;
  }
  u32 ns = 0u, fs = 0u;
  int ok = fmb_slot_offsets(sym_off, cl_voff);
  if (ok) {
    slot_sort = (u16 *)malloc((size_t)sym_off[g_fmb.nsym] * sizeof(u16));
    var_sort = (u16 *)malloc(((size_t)cl_voff[g_fmb.ncl] + 1u) * sizeof(u16));
    ok = slot_sort != NULL && var_sort != NULL &&
         fmb_infer_sorts(sym_off, cl_voff, slot_sort, var_sort, &ns, &fs);
  }
  u32 last[FMB_MS_MAX_SORTS];
  for (u32 t = 0; t < FMB_MS_MAX_SORTS; t++) {
    last[t] = 0xFFFFFFFFu;
  }
  g_fmb.csorts = 0u;
  for (u32 k = 0; k < m; k++) {
    u16 srt = ok ? slot_sort[sym_off[cord[k]]] : 0u;
    cs[k] = srt;
    cp[k] = last[srt];
    last[srt] = k;
    g_fmb.csorts |= (u8)(srt != cs[0]);
  }
  free(sym_off);
  free(cl_voff);
  free(slot_sort);
  free(var_sort);
  g_fmb.csort = cs;
  g_fmb.cprev = cp;
  return 1;
}

// The positive equations of a flat clause before it is split, to g_fmb.peq.
static void fmb_note_peq(const FmbFlat *f) {
  u32 uf[FMB_MAX_CLAUSE_VARS], slot[FMB_MAX_CLAUSE_VARS][2];
  u8 def[FMB_MAX_CLAUSE_VARS];
  for (u32 v = 0; v < FMB_MAX_CLAUSE_VARS; v++) {
    uf[v] = v;
    slot[v][0] = 0xFFFFFFFFu;
    def[v] = 0u;
  }
  for (u32 i = 0; i < f->nlit; i++) {
    const FmbLit *l = &f->lit[i];
    if (l->kind == FMB_K_EQ) {
      fmb_uf_union(uf, l->a[0], l->a[1]);
    } else if (l->kind == FMB_K_FUN && l->neg) {
      def[l->a[g_fmb.sym[l->sym].arity]] = 1u;
    }
  }
  for (u32 i = 0; i < f->nlit; i++) {
    const FmbLit *l = &f->lit[i];
    if (l->kind != FMB_K_PRED && l->kind != FMB_K_FUN) {
      continue;
    }
    u32 na = g_fmb.sym[l->sym].arity + (l->kind == FMB_K_FUN ? 1u : 0u);
    for (u32 k = 0; k < na; k++) {
      u32 r = fmb_uf_find(uf, l->a[k]);
      if (slot[r][0] == 0xFFFFFFFFu) {
        slot[r][0] = l->sym;
        slot[r][1] = k;
      }
    }
  }
  for (u32 i = 0; i < f->nlit; i++) {
    const FmbLit *l = &f->lit[i];
    if (l->neg || (l->kind != FMB_K_FUN && l->kind != FMB_K_EQ)) {
      continue;
    }
    FmbPeq eq;
    if (l->kind == FMB_K_FUN) {
      const FmbSym *sy = &g_fmb.sym[l->sym];
      eq = (FmbPeq){.sym = l->sym, .pos = sy->arity, .tag = sy->tag, .naked = !def[l->a[sy->arity]]};
    } else {
      u32 r = fmb_uf_find(uf, l->a[0]);
      eq = (FmbPeq){.sym = slot[r][0], .pos = slot[r][1], .tag = (u16)l->sym,
                    .naked = !def[l->a[0]] || !def[l->a[1]]};
      if (eq.sym == 0xFFFFFFFFu && eq.tag != 0u) {
        eq.sym = g_fmb.tag_sym[eq.tag - 1u] - 1u;
        eq.pos = 0u;
      } else if (eq.sym == 0xFFFFFFFFu) {
        g_fmb.peq_free = 1u;
        continue;
      }
    }
    if (g_fmb.npeq >= (1u << 24) ||
        !cdcl_grow((void **)&g_fmb.peq, &g_fmb.peq_cap, (u64)g_fmb.npeq + 1u, sizeof(FmbPeq))) {
      g_fmb.peq_free = 1u;
      continue;
    }
    g_fmb.peq[g_fmb.npeq++] = eq;
  }
}

// Flatten, simplify and split one input clause into the store; the reason
// when the clause has a shape the builder does not read, else NULL.
static const char *fmb_flatten(const FolClause *c) {
  FmbFlat *f = &g_fmb_flat;
  f->nlit = f->nvar = f->nvid = f->nmemo = 0u;
  memset(f->vtag, 0, sizeof f->vtag);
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
    fmb_note_peq(f);
    fmb_split_elim(f->lit, f->nlit, 0u);
  }
  return NULL;
}

static const char *fmb_flatten_set(FolClause **cls, u32 ncl) {
  for (u32 i = 0; i < ncl; i++) {
    const FolClause *c = cls[i];
    if (c == NULL || (g_fmb.ncond && fmb_conditional(fmb_conditional_axiom(c)))) {
      continue;
    }
    const char *why = fmb_flatten(c);
    if (why != NULL) {
      return why;
    }
  }
  return NULL;
}

static const char *fmb_flatten_all(FolClause **cls, u32 ncl) {
  g_fmb.define = !g_fmb_typed;
  g_fmb.ntags = g_fmb_declared ? te_tag_labels(g_fmb.tag_lab, FMB_MAX_TAGS) : 0u;
  for (u32 i = 0; i < ncl && g_fmb.define; i++) {
    const FolClause *c = cls[i];
    if (c == NULL) {
      continue;
    }
    if (c->n_lits != 1u || !fol_atom_is_eq(c->lits[0].atom)) {
      g_fmb.define = 0;
      g_fmb.ncond = 0u;
      break;
    }
    u32 lab = fmb_conditional_axiom(c);
    if (lab != UINT32_MAX && g_fmb.ncond < FMB_MAX_COND && !fmb_conditional(lab)) {
      g_fmb.cond[g_fmb.ncond++] = (FmbSym){.lab = lab, .arity = 4u};
    }
  }
  const char *why = fmb_flatten_set(cls, ncl);
  for (u32 i = 0; i < g_fmb.ncond; i++) {
    // Any other occurrence registered an ordinary symbol. Restore the
    // unrestricted interpretation, including the original projection law.
    if (why != NULL || fmb_find(g_fmb.cond[i].lab, 4u, 0) != NULL) {
      fmb_reset();
      g_fmb.define = 1u;
      return fmb_flatten_set(cls, ncl);
    }
  }
  return why;
}

static Term fmb_record_body(u32 i) {
  Term f = g_oe_form[i].formula;
  while (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_ALL && term_ctr_n(f) == 2u) {
    f = term_ctr_at(f, 1u);
  }
  return f;
}

// Check the records before clausification. Resolution with deletion can
// produce a unit from a non-unit, so scanning the loaded clauses is too late.
static int fmb_unit_input(int count) {
  if (g_oe_nform == 0 || count != g_oe_nform) {
    return 0;
  }
  for (int i = 0; i < g_oe_nform; i++) {
    Term f = fmb_record_body((u32)i);
    if (term_tag(f) == TAG_CTR && term_ext(f) == FOL_LAB_NOT && term_ctr_n(f) == 1u) {
      f = term_ctr_at(f, 0u);
    }
    if (!fol_atom_is_eq(f)) {
      return 0;
    }
  }
  return 1;
}

#define FMB_FDE_CLAUSES 600u
#define FMB_FDE_NODES   8192u
#define FMB_FDE_RHS     128u

// Bound both the recursive preprocessing and the expanded terms passed
// to flattening. A shared subtree counts at every occurrence.
static int fmb_fde_fits(Term t, u32 depth, u32 *left) {
  if (*left == 0u || depth > FMB_MAX_DEPTH) {
    return 0;
  }
  (*left)--;
  if (term_tag(t) != TAG_CTR) {
    return term_tag(t) == TAG_FVR;
  }
  for (u32 j = 0; j < term_ctr_n(t); j++) {
    if (!fmb_fde_fits(term_ctr_at(t, j), depth + 1u, left)) {
      return 0;
    }
  }
  return 1;
}

// A pause may rewind the heap. Retain the source record in dependency
// order, never a pointer into the temporary clausification.
static u8 fmb_record_definition(void *ctx, u32 i, const VppDef *def) {
  u32 left = FMB_FDE_RHS;
  if (!fmb_fde_fits(def->rhs, 0u, &left) ||
      def->unit.src < 0 || def->unit.src >= g_oe_nform) {
    return 0u;
  }
  Term eq = fmb_record_body((u32)def->unit.src);
  if (!fol_atom_is_eq(eq)) {
    return 0u;
  }
  u32 k = term_ctr_n(def->lhs);
  for (u32 side = 0; side < 2u; side++) {
    Term lhs = term_ctr_at(eq, side);
    if (term_tag(lhs) != TAG_CTR || term_ext(lhs) != def->fun || term_ctr_n(lhs) != k) {
      continue;
    }
    for (u32 j = 0; j < k; j++) {
      if (term_tag(term_ctr_at(lhs, j)) != TAG_FVR) {
        return 0u;
      }
    }
    FmbElim *defs = (FmbElim *)ctx;
    defs[i] = (FmbElim){.sym = {.lab = def->fun, .arity = k},
                        .record = (u32)def->unit.src, .side = side};
    return 1u;
  }
  return 0u;
}

// Shell/Preprocess.cpp:308-312. Only the builder's own unit clausification
// has a one-to-one correspondence with the source records.
static int fmb_eliminate(FolClause **cls, u32 ncl) {
  if (g_fmb_typed || ncl > FMB_FDE_CLAUSES || !fmb_unit_input((int)ncl)) {
    return 0;
  }
  VppHooks hooks = { fof_vpp_fresh, fof_vpp_protect, fof_vpp_eq_lab, NULL };
  Vpp v = {.hooks = hooks};
  u32 left = FMB_FDE_NODES;
  int candidate = 0;
  for (u32 i = 0; i < ncl; i++) {
    const FolClause *c = cls[i];
    if (c == NULL || c->n_lits != 1u || !fol_atom_is_eq(c->lits[0].atom) ||
        !fmb_fde_fits(c->lits[0].atom, 0u, &left)) {
      return 0;
    }
    if (!candidate && !c->lits[0].sign) {
      Term a = term_ctr_at(c->lits[0].atom, 0u);
      Term b = term_ctr_at(c->lits[0].atom, 1u);
      candidate = (term_ctr_n(a) && vpp_defines(&v, a, b)) ||
                  (term_ctr_n(b) && vpp_defines(&v, b, a));
    }
  }
  u64 cap = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  // Each source occurrence copies at most one unfolded right side.
  // Each copied node costs one arity cell plus one cell per child.
  u64 reserve = (FMB_FDE_NODES - left) * 2u * (FMB_FDE_RHS + 1u);
  if (!candidate || HEAP_NEXT + reserve > cap || fmb_poll(NULL)) {
    return 0;
  }
  FmbElim *defs = (FmbElim *)calloc(ncl, sizeof(FmbElim));
  FolClause *kept[FMB_FDE_CLAUSES];
  u8 role[FMB_FDE_CLAUSES] = {0};
  int ok = 0;
  u64 base = HEAP_NEXT;
  if (defs != NULL && vpp_build(&v, cls, role, NULL, NULL, (int)ncl, &hooks) &&
      vpp_fde_all_record(&v, fmb_record_definition, defs) && v.n_fde != 0u) {
    left = 65536u;
    u32 i = 0u;
    for (; i < v.n; i++) {
      kept[i] = v.u[i].c;
      if (!fmb_fde_fits(kept[i]->lits[0].atom, 0u, &left)) {
        break;
      }
    }
    if (i == v.n && fmb_flatten_all(kept, v.n) == NULL) {
      g_fmb.elim = defs;
      g_fmb.nelim = v.n_fde;
      ok = 1;
    } else {
      fmb_reset();
    }
  }
  vpp_free(&v);
  HEAP_NEXT = base;
  if (!ok) {
    free(defs);
  }
  return ok;
}

// --- grounding -------------------------------------------------------------

fn u32 fmb_cells(const FmbSym *s, u32 n) {
  double c = fmb_pow((double)n, s->arity) * (s->pred ? 1.0 : (double)n);
  return (u32)c;
}

// The assignments of a flat clause's variables in order, without those that
// satisfy one of its equations between variables.
typedef struct {
  u32 e[FMB_MAX_CLAUSE_VARS];      // the values
  u32 size[FMB_MAX_CLAUSE_VARS];   // how many each variable has
  u32 nv, neq;
  struct {
    u16 lo, hi;                    // the variables, hi the later one
    u8  neg;
  } eq[FMB_MAX_CLAUSE_LITS];
  u32 tick;
  u8  late;                        // the wall ended the walk
} FmbWalk;

static void fmb_walk_clause(FmbWalk *g, const u32 *w) {
  g->nv  = w[0];
  g->neq = 0u;
  for (u32 i = 0u, p = 2u; i < w[1]; i++) {
    u32 kind = w[p] & 0xFFu;
    const u32 *a = w + p + 2u;
    if (kind == FMB_K_EQ) {
      g->eq[g->neq].lo    = (u16)(a[0] < a[1] ? a[0] : a[1]);
      g->eq[g->neq].hi    = (u16)(a[0] < a[1] ? a[1] : a[0]);
      g->eq[g->neq++].neg = (u8)((w[p] >> 8) & 1u);
    }
    p += kind == FMB_K_PRED ? 2u + g_fmb.sym[w[p + 1u]].arity
       : kind == FMB_K_FUN  ? 3u + g_fmb.sym[w[p + 1u]].arity
       : kind == FMB_K_EQ   ? 4u : 2u;
  }
}

// Variable *k takes its next value, or an earlier one does where it has
// none. The values behind it are the first ones.
static int fmb_walk_bump(FmbWalk *g, u32 *k) {
  for (u32 i = *k;; i--) {
    if (++g->e[i] < g->size[i]) {
      *k = i;
      return 1;
    }
    g->e[i] = 0u;
    if (i == 0u) {
      return 0;
    }
  }
}

// On to an assignment that leaves every equation open: 0 when there is none
// left, or at the wall. No equation among the variables before k holds.
static int fmb_walk_from(FmbWalk *g, u32 k) {
  while (k < g->nv) {
    u8 holds = 0u;
    for (u32 i = 0u; i < g->neq && !holds; i++) {
      holds = g->eq[i].hi == k && (g->e[g->eq[i].lo] == g->e[k]) != (g->eq[i].neg != 0u);
    }
    if (!holds) {
      k++;
      continue;
    }
    if ((++g->tick & 0xFFFFu) == 0u && fmb_poll(NULL)) {
      g->late = 1u;
      return 0;
    }
    if (!fmb_walk_bump(g, &k)) {
      return 0;
    }
  }
  return 1;
}

static int fmb_walk_first(FmbWalk *g) {
  memset(g->e, 0, g->nv * sizeof(u32));
  return fmb_walk_from(g, 0u);
}

static int fmb_walk_next(FmbWalk *g) {
  if ((++g->tick & 0xFFFFu) == 0u && fmb_poll(NULL)) {
    g->late = 1u;
    return 0;
  }
  u32 k = g->nv - 1u;
  return g->nv != 0u && fmb_walk_bump(g, &k) && fmb_walk_from(g, g->neq != 0u ? k : g->nv);
}

// A large set of variables that differ pairwise in every instance: their
// number, *var one of them. The other variables count as free.
static u32 fmb_apart(const FmbWalk *g, u32 *var) {
  u64 to[64] = {0ull};
  u32 best = 0u;
  *var = 0u;
  if (g->neq == 0u || g->nv > 64u) {
    return 0u;
  }
  for (u32 i = 0u; i < g->neq; i++) {
    if (!g->eq[i].neg && g->eq[i].lo != g->eq[i].hi) {
      to[g->eq[i].lo] |= 1ull << g->eq[i].hi;
      to[g->eq[i].hi] |= 1ull << g->eq[i].lo;
    }
  }
  for (u32 v = 0u; v < g->nv; v++) {
    u32 n = 1u;
    for (u64 m = to[v]; m != 0ull; n++) {
      m &= to[__builtin_ctzll(m)];
    }
    if (n > best) {
      best = n;
      *var = v;
    }
  }
  return best;
}

// fmb_apart of every clause, made once: NULL without memory.
static const FmbApart *fmb_aparts(void) {
  static FmbWalk g;
  if (g_fmb.apart != NULL && g_fmb.napart == g_fmb.ncl) {
    return g_fmb.apart;
  }
  free(g_fmb.apart);
  g_fmb.napart = g_fmb.ncl;
  g_fmb.apart  = (FmbApart *)calloc((size_t)g_fmb.ncl + 1u, sizeof(FmbApart));
  for (u32 i = 0u; g_fmb.apart != NULL && i < g_fmb.ncl; i++) {
    u32 var;
    fmb_walk_clause(&g, g_fmb.cl + g_fmb.cl_off[i]);
    g_fmb.apart[i].n   = (u16)fmb_apart(&g, &var);
    g_fmb.apart[i].var = (u16)var;
  }
  return g_fmb.apart;
}

// The factor that q pairwise different values of n leave of n^q.
static double fmb_apart_share(u32 q, u32 n) {
  double r = 1.0;
  for (u32 i = 1u; i < q; i++) {
    r *= i < n ? (double)(n - i) / (double)n : 0.0;
  }
  return r;
}

// The cost of going from size n - 1 to n: new ground literals and cells.
static void fmb_estimate(u32 n, double *lits, double *cells) {
  const FmbApart *apart = fmb_aparts();
  double l = 0.0, c = 0.0;
  for (u32 i = 0; i < g_fmb.ncl; i++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[i];
    u32 q = apart != NULL ? apart[i].n : 0u;
    double inst = fmb_pow((double)n, w[0]) * fmb_apart_share(q, n) -
                  ((n > 1u) ? fmb_pow((double)(n - 1u), w[0]) * fmb_apart_share(q, n - 1u) : 0.0);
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
  static FmbWalk g;
  const u32 *e = g.e;
  g.late = 0u;
  for (u32 k = 0u; k < FMB_MAX_CLAUSE_VARS; k++) {
    g.size[k] = n;
  }
  for (u32 ci = 0; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    u32 nv = w[0], nl = w[1];
    if (nv == 0u && n > 1u) {
      continue;
    }
    fmb_walk_clause(&g, w);
    for (int more = fmb_walk_first(&g); more; more = fmb_walk_next(&g)) {
      int fresh = (n == 1u);
      for (u32 k = 0; k < nv && !fresh; k++) {
        if (e[k] == n - 1u) {
          fresh = 1;
        }
      }
      if (fresh) {
        u32 m = 0, p = 2u;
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
              p += 4u;
              break;
            }
            default:
              p += 2u;
              break;
          }
        }
        if (!fmb_add(g_fmb_buf, m)) {
          return 0;
        }
        if (!g_fmb.sat->ok) {
          return 1;
        }
      }
    }
    if (g.late) {
      return 0;
    }
  }
  return 1;
}

#define FMB_ORDER_CELLS 128u

static int fmb_order_cell(u32 n, const u32 **cells, u32 *count, const u32 *tab) {
  if (*count == FMB_ORDER_CELLS) {
    return 1;
  }
  if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, (u64)*count + 2u, sizeof(CdclLit))) {
    return 0;
  }
  g_fmb_buf[0] = cdcl_lit(tab[n - 1u], 1);
  for (u32 k = 0u; k < *count; k++) {
    g_fmb_buf[k + 1u] = cdcl_lit(cells[k][n - 2u], 0);
  }
  if (!fmb_add(g_fmb_buf, *count + 1u)) {
    return 0;
  }
  cells[(*count)++] = tab;
  return 1;
}

// Functionality for the cells and values new at size n, totality for
// every cell under the size's assumption, and the least-number heuristic
// for the constants against element n - 1.
static int fmb_axioms(u32 n, CdclLit act) {
  if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, (u64)n + FMB_MAX_CLAUSE_LITS + 2u, sizeof(CdclLit))) {
    return 0;
  }
  u32 nconst = 0u;
  const u32 *cord = fmb_const_order(&nconst);
  if (cord == NULL || !fmb_const_chain(cord, nconst)) {
    return 0;
  }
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
  }
  // Constant number k of its inferred sort, in the symmetry order: c_k =
  // n-1 is out when k < n-1, and needs an earlier constant of the sort at
  // n-2 otherwise (the first 4n + 8 of each sort).  Each sort's constants
  // are numbered on their own, as the multi-sorted search does: a model
  // permuted within each sort stays a model of the flat clauses.  Numbered
  // as one sequence, the bit indices of HWV042-2 cut into its chain of
  // states, and the climb took 2.5 s to refute sizes 1 to 15.
  // Vampire FMB/FiniteModelBuilder.cpp:1261-1301. A longer prefix
  // admits new constants to the order, including at the older values.
  u32 prefix = (n * g_fmb.ratio10) / 10u;
  u32 prior = ((n - 1u) * g_fmb.ratio10) / 10u;
  u32 canonical = 0u;
  u32 kth[FMB_MS_MAX_SORTS];
  memset(kth, 0, sizeof kth);
  for (u32 ci = 0; n >= 2u && ci < nconst; ci++) {
    u32 k = kth[g_fmb.csort[ci]]++;
    if (k > 4u * n + 8u) {
      continue;
    }
    const FmbSym *s = &g_fmb.sym[cord[ci]];
    if (k < n - 1u) {
      CdclLit u = cdcl_lit(s->tab[n - 1u], 1);
      if (!fmb_add(&u, 1u)) {
        return 0;
      }
    }
    if (g_fmb.ratio10 && k >= prefix) {
      continue;
    }
    u32 first = g_fmb.ratio10 && k >= prior ? 1u : n - 1u;
    for (u32 d = first; d < n && d <= k; d++) {
      if (!cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap, (u64)k + 2u, sizeof(CdclLit))) {
        return 0;
      }
      g_fmb_buf[0] = cdcl_lit(s->tab[d], 1);
      u32 m = k;
      for (u32 j = g_fmb.cprev[ci]; j != 0xFFFFFFFFu; j = g_fmb.cprev[j]) {
        g_fmb_buf[m--] = cdcl_lit(g_fmb.sym[cord[j]].tab[d - 1u], 0);
      }
      if (!fmb_add(g_fmb_buf, k + 1u)) {
        return 0;
      }
      canonical++;
    }
  }
  if (g_fmb.ratio10 && fmb_trace()) {
    fprintf(stderr, "fmb constants size %u prefix %u canonical %u\n", n, prefix, canonical);
  }
  // Every cell with maximum argument A and value d >= A+2 must have
  // an earlier cell whose value is d-1. Number constants first, then
  // visit cells by increasing A, allocating the next unused number for
  // each unseen argument or result. Retain the same prefix at every size.
  if (n >= 3u && nconst <= 32u && !g_fmb.csorts) {
    const u32 *cells[FMB_ORDER_CELLS];
    u32 ncells = 0u;
    for (u32 j = 0; j < nconst; j++) {
      cells[ncells++] = g_fmb.sym[cord[j]].tab;
    }
    u32 offdiag = 0u;
    u32 nunary = 0u;
    for (u32 j = 0; j < g_fmb.nsym; j++) {
      if (!g_fmb.sym[j].pred && g_fmb.sym[j].arity == 1u) {
        nunary++;
      }
    }
    for (u32 a = 0; a + 2u < n && ncells < FMB_ORDER_CELLS; a++) {
      for (u32 j = 0; j < g_fmb.nsym && ncells < FMB_ORDER_CELLS; j++) {
        const FmbSym *r = &g_fmb.sym[j];
        if (r->pred || r->internal) {
          continue;
        }
        if (r->arity == 1u) {
          if (!fmb_order_cell(n, cells, &ncells, r->tab + (size_t)a * n)) {
            return 0;
          }
        } else if (r->arity == 2u && (nunary < 4u || g_fmb.binary_cells)) {
          if (!fmb_order_cell(n, cells, &ncells, r->tab + (size_t)(a * n + a) * n)) {
            return 0;
          }
          if (g_fmb.binary_cells) {
            u32 before = ncells;
            for (u32 b = 0; b < a && ncells < FMB_ORDER_CELLS; b++) {
              if (!fmb_order_cell(n, cells, &ncells, r->tab + (size_t)(b * n + a) * n) ||
                  !fmb_order_cell(n, cells, &ncells, r->tab + (size_t)(a * n + b) * n)) {
                return 0;
              }
            }
            offdiag += ncells - before;
          }
        }
      }
    }
    if (g_fmb.binary_cells && fmb_trace()) {
      fprintf(stderr, "fmb symmetry size %u offdiag %u\n", n, offdiag);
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

static int fmb_eval_tick(double *work) {
  *work += 1.0;
  return ((u64)*work & 0xFFFFu) == 0u &&
         (fmb_poll(NULL) || (g_fmb.eval_pause > 0.0 && *work >= g_fmb.eval_pause));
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
    if (fmb_eval_tick(work)) {
      return 0xFFFFFFFFu;
    }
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
    if (fmb_eval_tick(work) || term_tag(fr->f) != TAG_CTR) {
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

typedef struct {
  Term *v;
  u32   n, cap;
} FmbTerms;

static int fmb_push_term(FmbTerms *s, Term t) {
  if (!cdcl_grow((void **)&s->v, &s->cap, (u64)s->n + 1u, sizeof(Term))) {
    return 0;
  }
  s->v[s->n++] = t;
  return 1;
}

// The operands of a chain of the binary connective lab, left to right,
// appended to out; 0 when memory runs out.  An explicit stack: the parser
// nests a conjunction of k parts k deep.
static int fmb_chain(Term t, u32 lab, FmbTerms *out) {
  FmbTerms st = { NULL, 0u, 0u };
  int ok = fmb_push_term(&st, t);
  while (ok && st.n > 0u) {
    Term x = st.v[--st.n];
    if (term_tag(x) == TAG_CTR && term_ext(x) == lab && term_ctr_n(x) == 2u) {
      ok = fmb_push_term(&st, term_ctr_at(x, 1u)) && fmb_push_term(&st, term_ctr_at(x, 0u));
    } else {
      ok = fmb_push_term(out, x);
    }
  }
  free(st.v);
  return ok;
}

// Skolem witnesses of the builder's own clausification (fmb_clausify): a
// quantifier node of an original record, and the Skolem term that replaced
// its variable, its arguments read as the record's variable ids.  The
// evaluator tries that value first at the node; the order of the search
// changes, never its verdict.  A QBF in FOL (HWV071+1: 17 alternating
// blocks over 450 variables) is then read along one path per binding of
// its universals instead of searched.
typedef struct {
  Term node;
  u32  lab;
  u32  args, na;   // the arguments' variable ids, in g_fmb_wargs
} FmbWit;

static FmbWit *g_fmb_wit = NULL;
static u32     g_fmb_nwit = 0u, g_fmb_wit_cap = 0u;
static u32    *g_fmb_wargs = NULL;
static u32     g_fmb_nwargs = 0u, g_fmb_wargs_cap = 0u;
static u32    *g_fmb_whash = NULL;   // witness index + 1 by node
static u32     g_fmb_whash_cap = 0u;

static void fmb_wit_clear(void) {
  g_fmb_nwit = g_fmb_nwargs = 0u;
  if (g_fmb_whash != NULL) {
    memset(g_fmb_whash, 0, g_fmb_whash_cap * sizeof(u32));
  }
}

static u32 fmb_wit_slot(Term node, u32 cap) {
  return (u32)(((u64)node * 0x9E3779B97F4A7C15ull) >> 32) & (cap - 1u);
}

static const FmbWit *fmb_wit_find(Term node) {
  if (g_fmb_nwit == 0u) {
    return NULL;
  }
  u32 sl = fmb_wit_slot(node, g_fmb_whash_cap);
  while (g_fmb_whash[sl] != 0u) {
    if (g_fmb_wit[g_fmb_whash[sl] - 1u].node == node) {
      return &g_fmb_wit[g_fmb_whash[sl] - 1u];
    }
    sl = (sl + 1u) & (g_fmb_whash_cap - 1u);
  }
  return NULL;
}

// Keep the first witness of a node; 0 when memory runs out.
static int fmb_wit_add(Term node, u32 lab, const u32 *args, u32 na) {
  if (fmb_wit_find(node) != NULL) {
    return 1;
  }
  if (2u * (g_fmb_nwit + 1u) > g_fmb_whash_cap) {
    u32 ncap = (g_fmb_whash_cap == 0u) ? 1024u : 2u * g_fmb_whash_cap;
    u32 *nh = (u32 *)calloc(ncap, sizeof(u32));
    if (nh == NULL) {
      return 0;
    }
    for (u32 w = 0; w < g_fmb_nwit; w++) {
      u32 sl = fmb_wit_slot(g_fmb_wit[w].node, ncap);
      while (nh[sl] != 0u) {
        sl = (sl + 1u) & (ncap - 1u);
      }
      nh[sl] = w + 1u;
    }
    free(g_fmb_whash);
    g_fmb_whash = nh;
    g_fmb_whash_cap = ncap;
  }
  if (!cdcl_grow((void **)&g_fmb_wit, &g_fmb_wit_cap, (u64)g_fmb_nwit + 1u, sizeof(FmbWit)) ||
      !cdcl_grow((void **)&g_fmb_wargs, &g_fmb_wargs_cap, (u64)g_fmb_nwargs + na + 1u, sizeof(u32))) {
    return 0;
  }
  memcpy(g_fmb_wargs + g_fmb_nwargs, args, na * sizeof(u32));
  g_fmb_wit[g_fmb_nwit] = (FmbWit){ node, lab, g_fmb_nwargs, na };
  g_fmb_nwargs += na;
  u32 sl = fmb_wit_slot(node, g_fmb_whash_cap);
  while (g_fmb_whash[sl] != 0u) {
    sl = (sl + 1u) & (g_fmb_whash_cap - 1u);
  }
  g_fmb_whash[sl] = ++g_fmb_nwit;
  return 1;
}

// The value the witness of node gives under the environment, 0 when there
// is none or an argument is unbound.
static u32 fmb_witness(Term node, u32 n) {
  const FmbWit *w = fmb_wit_find(node);
  if (w == NULL || w->na > FMB_MAX_ARITY) {
    return 0u;
  }
  const FmbSym *s = fmb_find(w->lab, w->na, 0);
  if (s == NULL || s->val == NULL) {
    return 0u;
  }
  u32 args[FMB_MAX_ARITY];
  for (u32 i = 0; i < w->na; i++) {
    u32 id = g_fmb_wargs[w->args + i];
    i32 v = (id < g_fmb_env_cap) ? g_fmb_env[id] : -1;
    if (v < 0 || (u32)v >= n) {
      return 0u;
    }
    args[i] = (u32)v;
  }
  u32 v = fmb_table(s, args, w->na, n);
  return (v < n) ? v : 0u;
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
  u32  fids, nf;  // variables free in f, in g_fmb_fids; nf FMB_MEMO_OFF: not memoized
} FmbBlock;

// A block's truth depends only on its free variables: fmb_eval_block keeps
// it per binding of them, so a nest of quantifiers each over the last one's
// variable (a modal translation, LCL669+1.010) takes linear work, not n to
// the depth.  Keys pack each value in 6 bits (FMB_MAX_N is 64).
#define FMB_MEMO_FREE 10u
#define FMB_MEMO_OFF  0xFFFFFFFFu
#define FMB_MEMO_MAX  (1u << 20)

typedef struct {
  u64 key;
  u32 blk;      // block index + 1
  u32 gen;      // g_fmb_memo_gen when written: older entries are empty
  u32 val;
} FmbMemo;

static FmbPart  *g_fmb_parts = NULL;
static u32       g_fmb_nparts = 0u, g_fmb_parts_cap = 0u;
static u32      *g_fmb_bids = NULL;
static u32       g_fmb_nbids = 0u, g_fmb_bids_cap = 0u;
static Term     *g_fmb_bnodes = NULL;   // each block variable's quantifier node
static u32       g_fmb_bnodes_cap = 0u;
static FmbBlock *g_fmb_blocks = NULL;
static u32       g_fmb_nblocks = 0u, g_fmb_blocks_cap = 0u;
static u32      *g_fmb_bhash = NULL;   // block index + 1 by Term
static u32       g_fmb_bhash_cap = 0u;
static u32      *g_fmb_fids = NULL;
static u32       g_fmb_nfids = 0u, g_fmb_fids_cap = 0u;
static FmbMemo  *g_fmb_memo = NULL;    // open addressing, FMB_MEMO_MAX slots
static u32       g_fmb_nmemo = 0u, g_fmb_memo_gen = 1u;

static void fmb_blocks_reset(void) {
  g_fmb_nparts = g_fmb_nbids = g_fmb_nblocks = g_fmb_nfids = 0u;
  if (g_fmb_bhash != NULL) {
    memset(g_fmb_bhash, 0, g_fmb_bhash_cap * sizeof(u32));
  }
  if (g_fmb_nmemo > 0u && ++g_fmb_memo_gen == 0u) {
    memset(g_fmb_memo, 0, (size_t)FMB_MEMO_MAX * sizeof(FmbMemo));
    g_fmb_memo_gen = 1u;
  }
  g_fmb_nmemo = 0u;
}

// The variables free in t beyond the bound ones, appended to g_fmb_fids
// once each; 0 when there are more than FMB_MEMO_FREE, the walk is too
// deep, or memory runs out.
static int fmb_free_ids(Term t, u32 *bound, u32 nb, u32 from, u32 depth) {
  if (depth > 200u || nb >= 256u) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    for (u32 i = 0; i < nb; i++) {
      if (bound[i] == id) {
        return 1;
      }
    }
    for (u32 i = from; i < g_fmb_nfids; i++) {
      if (g_fmb_fids[i] == id) {
        return 1;
      }
    }
    if (g_fmb_nfids - from >= FMB_MEMO_FREE ||
        !cdcl_grow((void **)&g_fmb_fids, &g_fmb_fids_cap, (u64)g_fmb_nfids + 1u, sizeof(u32))) {
      return 0;
    }
    g_fmb_fids[g_fmb_nfids++] = id;
    return 1;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0;
  }
  u32 lab = term_ext(t);
  u32 nk = term_ctr_n(t);
  u32 first = 0u;
  if ((lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && nk == 2u) {
    Term v = term_ctr_at(t, 0u);
    if (term_tag(v) != TAG_FVR) {
      return 0;
    }
    bound[nb++] = term_ext(v);
    first = 1u;
  }
  for (u32 i = first; i < nk; i++) {
    if (!fmb_free_ids(term_ctr_at(t, i), bound, nb, from, depth + 1u)) {
      return 0;
    }
  }
  return 1;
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
      FmbTerms c = { NULL, 0u, 0u };
      int ok = fmb_chain(f, lab, &c);
      for (u32 i = 0; ok && i < c.n; i++) {
        ok = fmb_collect_parts(c.v[i], exists, 0, depth + 1u);
      }
      free(c.v);
      return ok;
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
      !cdcl_grow((void **)&g_fmb_bids, &g_fmb_bids_cap, (u64)g_fmb_nbids + FMB_BLOCK_VARS, sizeof(u32)) ||
      !cdcl_grow((void **)&g_fmb_bnodes, &g_fmb_bnodes_cap, (u64)g_fmb_nbids + FMB_BLOCK_VARS,
                 sizeof(Term))) {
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
    g_fmb_bnodes[b.ids + b.k] = g;
    g_fmb_bids[b.ids + b.k++] = term_ext(v);
    g = term_ctr_at(g, 1u);
  }
  if (b.k == 0u) {
    return NULL;
  }
  b.body = g;
  g_fmb_nbids += b.k;
  u32 bound[256];
  b.fids = g_fmb_nfids;
  b.nf = fmb_free_ids(f, bound, 0u, b.fids, 0u) ? g_fmb_nfids - b.fids : FMB_MEMO_OFF;
  if (b.nf == FMB_MEMO_OFF) {
    g_fmb_nfids = b.fids;
  }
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

static Term *g_fmb_cstk = NULL;
static u32   g_fmb_ncstk = 0u, g_fmb_cstk_cap = 0u;

static int fmb_cpush(Term t) {
  if (!cdcl_grow((void **)&g_fmb_cstk, &g_fmb_cstk_cap, (u64)g_fmb_ncstk + 1u, sizeof(Term))) {
    return 0;
  }
  g_fmb_cstk[g_fmb_ncstk++] = t;
  return 1;
}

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

static int fmb_eval_block_bound(const FmbBlock *bp, Term f, u32 n, double *work, u32 depth);

static int fmb_eval_block(Term f, u32 n, double *work, u32 depth) {
  const FmbBlock *bp = fmb_block_of(f);
  if (bp == NULL) {
    return -1;
  }
  u32 blk = (u32)(bp - g_fmb_blocks) + 1u;
  int memo = bp->nf != FMB_MEMO_OFF;
  u64 key = 0u;
  for (u32 i = 0; memo && i < bp->nf; i++) {
    u32 id = g_fmb_fids[bp->fids + i];
    i32 v = (id < g_fmb_env_cap) ? g_fmb_env[id] : -1;
    if (v < 0) {
      memo = 0;
    } else {
      key = (key << 6) | (u64)v;
    }
  }
  if (memo && g_fmb_memo == NULL) {
    g_fmb_memo = (FmbMemo *)calloc(FMB_MEMO_MAX, sizeof(FmbMemo));
    memo = g_fmb_memo != NULL;
  }
  u32 sl = 0u;
  if (memo) {
    sl = (u32)(((key ^ ((u64)blk << 40)) * 0x9E3779B97F4A7C15ull) >> 42) & (FMB_MEMO_MAX - 1u);
    while (g_fmb_memo[sl].gen == g_fmb_memo_gen) {
      if (g_fmb_memo[sl].blk == blk && g_fmb_memo[sl].key == key) {
        return (int)g_fmb_memo[sl].val;
      }
      sl = (sl + 1u) & (FMB_MEMO_MAX - 1u);
    }
  }
  int r = fmb_eval_block_bound(bp, f, n, work, depth);
  // The slot may be taken by now (inner blocks); a quarter of the table
  // stays empty so probing ends.
  if (memo && r >= 0 && g_fmb_nmemo < FMB_MEMO_MAX / 4u * 3u) {
    while (g_fmb_memo[sl].gen == g_fmb_memo_gen) {
      sl = (sl + 1u) & (FMB_MEMO_MAX - 1u);
    }
    g_fmb_memo[sl] = (FmbMemo){ key, blk, g_fmb_memo_gen, (u32)r };
    g_fmb_nmemo++;
  }
  return r;
}

static int fmb_eval_block_bound(const FmbBlock *bp, Term f, u32 n, double *work, u32 depth) {
  FmbBlock b = *bp;   // the arrays may move while inner blocks are built
  int exists = (term_ext(f) == FOL_LAB_EX);
  u32 lo[FMB_BLOCK_VARS + 2u];   // parts of level i: [lo[i], lo[i + 1])
  i32 saved[FMB_BLOCK_VARS];
  u32 val[FMB_BLOCK_VARS], wit[FMB_BLOCK_VARS], cnt[FMB_BLOCK_VARS];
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
  // Depth-first over the bindings; i is the variable being set, its values
  // tried from its witness on (cnt of them so far).
  int result = exists ? 0 : 1;
  u32 i = 0;
  wit[0] = fmb_witness(g_fmb_bnodes[b.ids], n);
  cnt[0] = 0u;
  val[0] = wit[0];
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
      wit[i] = fmb_witness(g_fmb_bnodes[b.ids + i], n);
      cnt[i] = 0u;
      val[i] = wit[i];
      continue;
    }
    while (++cnt[i] == n) {
      if (i == 0u) {
        break;
      }
      i--;
    }
    if (cnt[i] == n) {
      break;
    }
    val[i] = (wit[i] + cnt[i]) % n;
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
  if (fmb_eval_tick(work) || *work > FMB_EVAL_BUDGET || term_tag(f) != TAG_CTR) {
    return -1;
  }
  u32 lab = term_ext(f);
  switch (lab) {
    case FOL_LAB_NOT: {
      int r = fmb_eval_rec(term_ctr_at(f, 0u), n, work, depth + 1u);
      return (r < 0) ? r : !r;
    }
    case FOL_LAB_AND: case FOL_LAB_OR: {
      // A chain of one connective goes left to right on an explicit stack:
      // the parser nests a conjunction of k parts k deep.
      u32 base = g_fmb_ncstk;
      if (!fmb_cpush(f)) {
        return -1;
      }
      while (g_fmb_ncstk > base) {
        Term x = g_fmb_cstk[--g_fmb_ncstk];
        if (term_tag(x) == TAG_CTR && term_ext(x) == lab && term_ctr_n(x) == 2u) {
          if (fmb_eval_tick(work) || !fmb_cpush(term_ctr_at(x, 1u)) ||
              !fmb_cpush(term_ctr_at(x, 0u))) {
            g_fmb_ncstk = base;
            return -1;
          }
          continue;
        }
        int a = fmb_eval_rec(x, n, work, depth + 1u);
        if (a < 0 || (lab == FOL_LAB_AND && !a) || (lab == FOL_LAB_OR && a)) {
          g_fmb_ncstk = base;
          return a;
        }
      }
      return lab == FOL_LAB_AND;
    }
    case FOL_LAB_IMP: case FOL_LAB_IFF: {
      int a = fmb_eval_rec(term_ctr_at(f, 0u), n, work, depth + 1u);
      if (a < 0) {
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

// In row-major order an argument has no effect exactly when all n
// adjacent slices at its stride agree, for every preceding tuple.
// Small tables retain the ground format used by the table readers.
static u32 fmb_output_rows(const FmbSym *s, u32 n, u32 k, u8 *skip) {
  memset(skip, 0, k);
  double tuples = fmb_pow((double)n, k);
  if (tuples < 4096.0) {
    return (u32)tuples;
  }
  // An absent table always evaluates to zero. Its full tuple count
  // need not fit in an integer. Allocated tables fit the cell budget.
  if (s == NULL || s->val == NULL) {
    memset(skip, 1, k);
    return 1u;
  }
  u32 rows = 1u, stride = 1u;
  for (u32 j = k; j-- > 0u;) {
    u32 span = stride * n;
    skip[j] = 1u;
    for (u32 b = 0u; b < (u32)tuples; b += span) {
      if (memcmp(s->val + b, s->val + b + stride, (span - stride) * sizeof(u32)) != 0) {
        skip[j] = 0u;
        rows *= n;
        break;
      }
    }
    stride = span;
  }
  return rows;
}

static void fmb_print_table(FILE *out, const char *sp, const FmbSym *s, u8 kind, u32 k, u32 n) {
  u8 skip[FMB_MAX_ARITY];
  u32 e[FMB_MAX_ARITY] = {0};
  u32 rows = fmb_output_rows(s, n, k, skip);
  int quantified = 0;
  fputs("tff(", out);
  fof_oe_prefixed(out, kind == 2u ? "function_" : "predicate_", sp);
  fprintf(out, ",axiom,\n");
  for (u32 j = 0u; j < k; j++) {
    if (skip[j]) {
      fprintf(out, "%sX%u: $i", quantified ? "," : "      ! [", j + 1u);
      quantified = 1;
    }
  }
  if (quantified) {
    fputs("] : (\n", out);
  }
  for (u32 t = 0; t < rows; t++) {
    u32 v = fmb_table(s, e, k, n);
    fprintf(out, "         %s %s%s(", t ? "&" : " ", kind == 1u && !v ? "~" : "", sp);
    for (u32 j = 0; j < k; j++) {
      if (j) {
        fputc(',', out);
      }
      if (skip[j]) {
        fprintf(out, "X%u", j + 1u);
      } else {
        fmb_elt(out, e[j]);
      }
    }
    fputc(')', out);
    if (kind == 2u) {
      fputs(" = ", out);
      fmb_elt(out, v);
    }
    fputc('\n', out);
    for (u32 j = k; j-- > 0u;) {
      if (!skip[j] && ++e[j] < n) {
        break;
      }
      e[j] = 0u;
    }
  }
  fputs(quantified ? "      ) ).\n\n" : "\n).\n\n", out);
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
      fmb_print_table(out, sp, s, kind, k, n);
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
  fof_updr_constants(mask, pc_nsyms, skind);   // the clause-level cascade's predicates (fof_split.c)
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

static int fmb_eval_mini(Term f, u32 n, double *work);

// Expand the chosen conditionals for the ordinary evaluator and writer.
static int fmb_conditional_tables(u32 n) {
  u64 cells = (u64)n * n * n * n;
  if (cells * g_fmb.ncond > FMB_CELL_BUDGET) {
    return 0;
  }
  for (u32 i = 0; i < g_fmb.ncond; i++) {
    FmbSym *s = &g_fmb.cond[i];
    free(s->val);
    s->val = (u32 *)malloc(cells * sizeof(u32));
    if (s->val == NULL) {
      return 0;
    }
    u32 at = 0u;
    for (u32 a = 0; a < n; a++) {
      for (u32 b = 0; b < n; b++) {
        for (u32 c = 0; c < n; c++) {
          for (u32 d = 0; d < n; d++) {
            s->val[at++] = (a == b) ? c : d;
          }
        }
      }
    }
  }
  return 1;
}

// FiniteModelMultiSorted.cpp:1145ff. Materialize each eliminated table
// after its dependencies, using the source equation's argument order.
static int fmb_definition_tables(u32 n, double *work) {
  double cells = 0.0;
  for (u32 i = 0; i < g_fmb.nelim; i++) {
    FmbElim *def = &g_fmb.elim[i];
    FmbSym  *s = &def->sym;
    int ix = pc_ix_of(s->lab);
    double count = fmb_pow((double)n, s->arity);
    cells += count;
    if (ix < 0 || g_fmb_pc[ix] != NULL || cells > FMB_CELL_BUDGET || fmb_poll(NULL)) {
      return 0;
    }
    Term eq = fmb_record_body(def->record);
    Term lhs = term_ctr_at(eq, def->side);
    Term rhs = term_ctr_at(eq, 1u - def->side);
    u32 vars[FMB_MAX_ARITY];
    for (u32 j = 0; j < s->arity; j++) {
      vars[j] = term_ext(term_ctr_at(lhs, j));
      if (!cdcl_grow((void **)&g_fmb_env, &g_fmb_env_cap, (u64)vars[j] + 1u, sizeof(i32))) {
        return 0;
      }
    }
    for (u32 j = 0; j < g_fmb_env_cap; j++) {
      g_fmb_env[j] = -1;
    }
    free(s->val);
    s->val = (u32 *)malloc((size_t)count * sizeof(u32));
    if (s->val == NULL) {
      return 0;
    }
    for (u32 tuple = 0; tuple < (u32)count; tuple++) {
      u32 x = tuple;
      for (u32 j = s->arity; j > 0u; j--) {
        g_fmb_env[vars[j - 1u]] = (i32)(x % n);
        x /= n;
      }
      u32 val = fmb_eval_term(rhs, n, work);
      if (val >= n || *work > FMB_EVAL_BUDGET) {
        return 0;
      }
      s->val[tuple] = val;
    }
    g_fmb_pc[ix] = s;
  }
  return 1;
}

// The original form keeps the Skolem witnesses. Its miniscoped form can
// avoid a Cartesian product under a long quantifier prefix. Try each for
// one short interval before spending their remaining verification budgets.
static int fmb_eval_original(Term f, u32 n, double *work, double *mwork) {
  for (int pass = 0; pass < 2; pass++) {
    for (int mini = 0; mini < 2; mini++) {
      double *spent = mini ? mwork : work;
      if (*spent > FMB_EVAL_BUDGET) {
        continue;
      }
      for (u32 i = 0; i < g_fmb_env_cap; i++) {
        g_fmb_env[i] = -1;
      }
      double pause = pass ? 0.0 : *spent + 1048576.0;
      g_fmb.eval_pause = pause;
      int t = mini ? fmb_eval_mini(f, n, spent) : fmb_eval(f, n, spent);
      g_fmb.eval_pause = 0.0;
      if (t >= 0) {
        return t;
      }
      if (fmb_poll(NULL)) {
        return -1;
      }
      if (*spent <= FMB_EVAL_BUDGET && (!pause || *spent < pause)) {
        if (!mini) {
          return -1;
        }
        // No miniscoped form. The original still has its own budget.
        break;
      }
    }
  }
  return -1;
}

// Check all the original records before claiming the model.
static void fmb_claim_tables(const char *text, u32 n) {
  u8 *skind = NULL;
  u32 *sarity = NULL;
  const char *why = fmb_poll(NULL) ? "the wall during original-model evaluation"
                                  : fmb_refusal(text, &skind, &sarity);
  if (why == NULL && g_fmb.ncond && !fmb_conditional_tables(n)) {
    why = "conditional tables too large";
  }
  for (int i = 0; why == NULL && i < pc_nsyms; i++) {
    if (skind[i] != 0u) {
      g_fmb_pc[i] = fmb_find(pc_lab_of(i), sarity[i], skind[i] == 1u);
      if (g_fmb_pc[i] == NULL && skind[i] == 2u && sarity[i] == 4u) {
        g_fmb_pc[i] = fmb_conditional(pc_lab_of(i));
      }
    }
  }
  double work = 0.0, mwork = 0.0;
  if (why == NULL && g_fmb.nelim && !fmb_definition_tables(n, &work)) {
    why = "cannot reconstruct eliminated functions";
  }
  int trace = fmb_trace();
  fmb_blocks_reset();
  for (int r = 0; why == NULL && r < g_oe_nform; r++) {
    if (fmb_poll(NULL)) {
      break;
    }
    double before = work;
    double started = trace ? cli_wall_now() : 0.0;
    int t = fmb_eval_original(g_oe_form[r].formula, n, &work, &mwork);
    if (trace) {
      double elapsed = cli_wall_now() - started;
      if (elapsed > 0.05) {
        fprintf(stderr, "fmb eval record %d t=%d work %.0f mwork %.0f %.3f s\n",
                r, t, work - before, mwork, elapsed);
      }
    }
    if (t != 1) {
      why = (t == 0) ? "a record is false in the model" : "a record could not be evaluated";
    }
  }
  if (g_fmb.stopped || (why == NULL && fmb_poll(NULL))) {
    why = "the wall during original-model evaluation";
  }
  if (why != NULL) {
    if (!g_embedded_active) {
      fprintf(stderr, "FindProof: finite model of size %u not claimed: %s\n", n, why);
    }
    free(skind);
    free(sarity);
    return;
  }
  if (g_embedded_active) {
    if (trace && g_fmb.uniform_only) {
      fprintf(stderr, "fmb verified function size %u records %d\n", n, g_oe_nform);
    }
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
  }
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
}

// claim it (print, exit 0).  Returns, the claim refused, when a check fails.
// The model of size n read from the tables of size tn >= n.
static void fmb_claim(const char *text, u32 n, u32 tn) {
  const signed char *m = g_fmb.sat->model;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    FmbSym *s = &g_fmb.sym[i];
    u32 ntup = (u32)fmb_pow((double)n, s->arity);
    free(s->val);
    s->val = (u32 *)calloc((size_t)ntup + 1u, sizeof(u32));
    if (s->val == NULL) {
      return;
    }
    if (s->identity) {
      for (u32 t = 0; t < n; t++) {
        s->val[t] = t;
      }
      continue;
    }
    u32 e[FMB_MAX_ARITY];
    memset(e, 0, sizeof e);
    for (u32 t = 0; t < ntup; t++) {
      size_t ix = 0;
      for (u32 k = 0; k < s->arity; k++) {
        ix = ix * tn + e[k];
      }
      for (u32 k = s->arity; k-- > 0;) {
        if (++e[k] < n) {
          break;
        }
        e[k] = 0;
      }
      if (s->pred) {
        s->val[t] = (m[s->tab[ix]] == 1) ? 1u : 0u;
        continue;
      }
      for (u32 d = 0; d < n; d++) {
        if (m[s->tab[ix * tn + d]] == 1) {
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
#define FMB_NNF_MAX     1048576.0

static jmp_buf g_fmb_jb;
static FolClause **g_fmb_mcls = NULL;
static u32         g_fmb_nmcls = 0u, g_fmb_mcls_cap = 0u;

static void fmb_fol_poll(void) {
  if (fmb_poll(NULL)) {
    longjmp(g_fmb_jb, 1);
  }
}

// 1 when variable id occurs free in t, 0 when not, -1 when memory runs out.
static FmbTerms g_fmb_walk = { NULL, 0u, 0u };

static int fmb_free_in(Term t, u32 id) {
  FmbTerms *st = &g_fmb_walk;
  st->n = 0u;
  if (!fmb_push_term(st, t)) {
    return -1;
  }
  while (st->n > 0u) {
    Term x = st->v[--st->n];
    if (term_tag(x) == TAG_FVR) {
      if (term_ext(x) == id) {
        return 1;
      }
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(x);
    u32 nk = term_ctr_n(x);
    u32 first = 0u;
    if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
      Term v = term_ctr_at(x, 0u);
      if (term_tag(v) == TAG_FVR && term_ext(v) == id) {
        continue;
      }
      first = 1u;
    }
    for (u32 i = first; i < nk; i++) {
      if (!fmb_push_term(st, term_ctr_at(x, i))) {
        return -1;
      }
    }
  }
  return 0;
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
  int fr = fmb_free_in(b, term_ext(x));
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
  if (!fmb_chain(b, lab, &c)) {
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
      if (fmb_free_in(c.v[i], term_ext(x)) != 0) {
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
      FmbTerms c = { NULL, 0u, 0u };
      Term r = fmb_chain(f, lab, &c) ? 1 : 0;
      for (u32 i = 0; r != 0 && i < c.n; i++) {
        c.v[i] = fmb_mini(c.v[i], depth + 1u);
        r = c.v[i];
      }
      if (r != 0) {
        r = fmb_join(lab, c.v, c.n);
      }
      free(c.v);
      return r;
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
// bound.  Each fresh id keeps its quantifier node and its original id for
// the witnesses (g_fmb_wnode, g_fmb_worig).
static i32  *g_fmb_ren = NULL;
static u32   g_fmb_ren_cap = 0u;
static u32   g_fmb_fresh = 0u;
static Term *g_fmb_wnode = NULL;
static u32  *g_fmb_worig = NULL;
static u32   g_fmb_wnode_cap = 0u, g_fmb_worig_cap = 0u;

// The size of f in negation normal form, an equivalence counting its
// sides twice, at most cap.  Nested equivalences double at each level:
// SYN007+1.014 nests 27, 402 million atoms in normal form.  A chain of
// one connective (fmb_join nests it right-deep) is walked along its spine.
static double fmb_nnf_size(Term f, double cap) {
  double sum = 0.0;
  while (sum < cap) {
    if (term_tag(f) != TAG_CTR || !fol_is_connective(term_ext(f))) {
      sum += 1.0;
      break;
    }
    u32 lab = term_ext(f), nk = term_ctr_n(f);
    if ((lab == FOL_LAB_AND || lab == FOL_LAB_OR) && nk == 2u) {
      sum += 1.0 + fmb_nnf_size(term_ctr_at(f, 0u), cap);
      f = term_ctr_at(f, 1u);
      continue;
    }
    double part = 1.0;
    for (u32 i = (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) ? 1u : 0u; i < nk && part < cap; i++) {
      part += fmb_nnf_size(term_ctr_at(f, i), cap);
    }
    sum += (lab == FOL_LAB_IFF) ? 2.0 * part : part;
    break;
  }
  return (sum < cap) ? sum : cap;
}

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
    if (!cdcl_grow((void **)&g_fmb_wnode, &g_fmb_wnode_cap, (u64)nid + 1u, sizeof(Term)) ||
        !cdcl_grow((void **)&g_fmb_worig, &g_fmb_worig_cap, (u64)nid + 1u, sizeof(u32))) {
      return 0;
    }
    g_fmb_wnode[nid] = t;
    g_fmb_worig[nid] = id;
    g_fmb_ren[id] = (i32)nid;
    Term body = fmb_rename(term_ctr_at(t, 1u), depth + 1u);
    g_fmb_ren[id] = saved;
    if (body == 0) {
      return 0;
    }
    Term k[2] = { term_new_fvr(nid), body };
    return term_new_ctr(lab, k, 2u);
  }
  if ((lab == FOL_LAB_AND || lab == FOL_LAB_OR) && nk == 2u) {
    FmbTerms c = { NULL, 0u, 0u };
    Term r = fmb_chain(t, lab, &c) ? 1 : 0;
    for (u32 i = 0; r != 0 && i < c.n; i++) {
      c.v[i] = fmb_rename(c.v[i], depth + 1u);
      r = c.v[i];
    }
    if (r != 0) {
      r = fmb_join(lab, c.v, c.n);
    }
    free(c.v);
    return r;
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

// The variables the Skolemization of one record replaced, with their terms.
static u32  *g_fmb_skv = NULL;
static Term *g_fmb_skt = NULL;
static u32   g_fmb_nsk = 0u, g_fmb_skv_cap = 0u, g_fmb_skt_cap = 0u;

// A binder the rectification renamed (a quantifier the miniscoping
// distributed over a conjunction, or a copy the NNF made of an
// equivalence) keeps its node and original id under the new id.  The
// record's binders hold ids [g_fmb_wbase, g_fmb_fresh_hi).
static u32 g_fmb_wbase = 0u, g_fmb_fresh_hi = 0u;

static void fmb_rect_note(u32 var_id, u32 renamed) {
  if (!cdcl_grow((void **)&g_fmb_wnode, &g_fmb_wnode_cap, (u64)renamed + 1u, sizeof(Term)) ||
      !cdcl_grow((void **)&g_fmb_worig, &g_fmb_worig_cap, (u64)renamed + 1u, sizeof(u32))) {
    return;
  }
  for (u32 i = g_fmb_fresh_hi; i < renamed; i++) {
    g_fmb_wnode[i] = 0;
  }
  int known = var_id >= g_fmb_wbase && var_id < g_fmb_fresh_hi;
  g_fmb_wnode[renamed] = known ? g_fmb_wnode[var_id] : 0;
  g_fmb_worig[renamed] = known ? g_fmb_worig[var_id] : 0u;
  if (renamed + 1u > g_fmb_fresh_hi) {
    g_fmb_fresh_hi = renamed + 1u;
  }
}

static void fmb_sk_note(u32 var_id, Term sk) {
  if (cdcl_grow((void **)&g_fmb_skv, &g_fmb_skv_cap, (u64)g_fmb_nsk + 1u, sizeof(u32)) &&
      cdcl_grow((void **)&g_fmb_skt, &g_fmb_skt_cap, (u64)g_fmb_nsk + 1u, sizeof(Term))) {
    g_fmb_skv[g_fmb_nsk] = var_id;
    g_fmb_skt[g_fmb_nsk] = sk;
    g_fmb_nsk++;
  }
}

// The notes of a record whose fresh ids start at base, as witnesses of its
// quantifier nodes.  A variable or an argument outside the ids the record's
// binders took leaves its node without one.
static void fmb_sk_take(u32 base) {
  for (u32 k = 0; k < g_fmb_nsk; k++) {
    u32 v = g_fmb_skv[k];
    Term sk = g_fmb_skt[k];
    if (v < base || v >= g_fmb_fresh_hi || g_fmb_wnode[v] == 0 || term_tag(sk) != TAG_CTR ||
        term_ctr_n(sk) > FMB_MAX_ARITY) {
      continue;
    }
    u32 na = term_ctr_n(sk), args[FMB_MAX_ARITY];
    u32 i = 0;
    for (; i < na; i++) {
      Term a = term_ctr_at(sk, i);
      if (term_tag(a) != TAG_FVR || term_ext(a) < base || term_ext(a) >= g_fmb_fresh_hi ||
          g_fmb_wnode[term_ext(a)] == 0) {
        break;
      }
      args[i] = g_fmb_worig[term_ext(a)];
    }
    if (i == na && !fmb_wit_add(g_fmb_wnode[v], term_ext(sk), args, na)) {
      return;
    }
  }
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
  fmb_wit_clear();
  thvm_heap_exhaust_jmp = &g_fmb_jb;
  if (setjmp(g_fmb_jb) != 0) {
    ok = 0;
  } else {
    fol_set_poll(fmb_fol_poll);
    for (int r = 0; r < g_oe_nform; r++) {
      for (u32 i = 0; i < g_fmb_ren_cap; i++) {
        g_fmb_ren[i] = -1;
      }
      u32 base = pc_max_var(g_oe_form[r].formula) + 1u;
      g_fmb_fresh = base;
      Term apart = fmb_rename(g_oe_form[r].formula, 0u);
      if (apart == 0 || fmb_nnf_size(apart, FMB_NNF_MAX) >= FMB_NNF_MAX) {
        ok = 0;
        break;
      }
      Term nnf = fol_nnf(apart);
      Term mini = fmb_mini(nnf, 0u);
      g_fmb_nsk = 0u;
      g_fmb_wbase = base;
      g_fmb_fresh_hi = g_fmb_fresh;
      g_fol_sk_note = fmb_sk_note;
      g_fol_rect_note = fmb_rect_note;
      Term sk = fol_skolemize_min((mini != 0) ? mini : nnf);
      g_fol_sk_note = NULL;
      g_fol_rect_note = NULL;
      fmb_sk_take(base);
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
  g_fol_sk_note = NULL;
  g_fol_rect_note = NULL;
  thvm_heap_exhaust_jmp = heap0;
  thvm_heap_exhausted = 0;
  g_fol_skolem_next = sk0;
  g_fol_tseitin_next = ts0;
  g_fol_wide_clauses = wide0;
  g_fol_sk_out = skout0;
  g_fol_ts_out = tsout0;
  if (!ok) {
    fmb_mcls_free();
    fmb_wit_clear();
  }
  return ok;
}

// Record f read again with its binders apart, in negation normal form and
// miniscoped (fmb_rename, fol_nnf, fmb_mini): an equivalent formula whose
// quantifiers range over the parts that mention them.  SWW912+1's
// SEP_CLAUSES nests a seven-variable conjunction of nineteen parts under
// fourteen universal variables, past FMB_EVAL_BUDGET in a model of 2
// elements; miniscoped, each part binds only its own.  -1 when the heap
// runs out or the evaluation does not finish.
static int fmb_eval_mini(Term f, u32 n, double *work) {
  jmp_buf *heap0 = thvm_heap_exhaust_jmp;
  volatile int t = -1;
  thvm_heap_exhaust_jmp = &g_fmb_jb;
  if (setjmp(g_fmb_jb) == 0) {
    for (u32 i = 0; i < g_fmb_ren_cap; i++) {
      g_fmb_ren[i] = -1;
    }
    g_fmb_fresh = pc_max_var(f) + 1u;
    Term apart = fmb_rename(f, 0u);
    if (apart != 0 && fmb_nnf_size(apart, FMB_NNF_MAX) < FMB_NNF_MAX) {
      Term nnf = fol_nnf(apart);
      Term mini = fmb_mini(nnf, 0u);
      for (u32 i = 0; i < g_fmb_env_cap; i++) {
        g_fmb_env[i] = -1;
      }
      t = fmb_eval((mini != 0) ? mini : nnf, n, work);
    }
  }
  thvm_heap_exhaust_jmp = heap0;
  thvm_heap_exhausted = 0;
  return t;
}

// --- the driver --------------------------------------------------------------

static void fmb_free_all(void) {
  fmb_reset();
  fmb_mcls_free();
  free(g_fmb_decl);
  g_fmb_decl = NULL;
  g_fmb_ndecl = g_fmb_decl_len = g_fmb_decl_cap = 0u;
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
  free(g_fmb_bnodes);
  g_fmb_bnodes = NULL;
  g_fmb_bnodes_cap = 0u;
  free(g_fmb_cstk);
  g_fmb_cstk = NULL;
  g_fmb_ncstk = g_fmb_cstk_cap = 0u;
  free(g_fmb_walk.v);
  g_fmb_walk = (FmbTerms){ NULL, 0u, 0u };
  free(g_fmb_wit);
  g_fmb_wit = NULL;
  g_fmb_nwit = g_fmb_wit_cap = 0u;
  free(g_fmb_wargs);
  g_fmb_wargs = NULL;
  g_fmb_nwargs = g_fmb_wargs_cap = 0u;
  free(g_fmb_whash);
  g_fmb_whash = NULL;
  g_fmb_whash_cap = 0u;
  free(g_fmb_wnode);
  g_fmb_wnode = NULL;
  g_fmb_wnode_cap = 0u;
  free(g_fmb_worig);
  g_fmb_worig = NULL;
  g_fmb_worig_cap = 0u;
  free(g_fmb_skv);
  g_fmb_skv = NULL;
  g_fmb_skv_cap = 0u;
  free(g_fmb_skt);
  g_fmb_skt = NULL;
  g_fmb_skt_cap = 0u;
  g_fmb_nsk = 0u;
  free(g_fmb_blocks);
  g_fmb_blocks = NULL;
  g_fmb_nblocks = g_fmb_blocks_cap = 0u;
  free(g_fmb_bhash);
  g_fmb_bhash = NULL;
  g_fmb_bhash_cap = 0u;
  free(g_fmb_fids);
  g_fmb_fids = NULL;
  g_fmb_nfids = g_fmb_fids_cap = 0u;
  free(g_fmb_memo);
  g_fmb_memo = NULL;
  g_fmb_nmemo = 0u;
  g_fmb_memo_gen = 1u;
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

// --- multi-sorted search -----------------------------------------------------
// After Reger, Suda and Voronkov, "Finding Finite Models in Multi-Sorted
// First-Order Logic" (SAT 2016), over the flat clauses:
//
// * Sorts.  The argument and value positions of the symbols (slots) that
//   one variable of a clause occupies, or that an equation x = y joins,
//   fall into one sort.  A variable in no slot (x = y alone) takes the
//   free sort.  A model whose sorts all have size N is a model of size N
//   of the unsorted clauses.
// * Monotonicity (Claessen, Lilliestrom and Smallbone, "Sort It Out with
//   Monotonicity", CADE 2011): a sort is monotonic when no positive
//   equation of the flat clauses before splitting has a naked variable of
//   it, one that no f(..) != x of its clause defines.  Copying an element
//   of a monotonic sort keeps a model a model, so the sort may be smaller
//   than the domain; every other sort takes the largest size.
// * Bounds.  A sort that no function of arity one or more returns needs no
//   more elements than it has constants: the substructure the constants
//   generate is a model of the universal clauses.  When no positive
//   equation of the sort exists at all, splitting each constant's element
//   into a copy of its own keeps the model, so such a sort is fixed at its
//   constant count, constant i at element i.
// * Search.  Each size vector is grounded into a fresh solver; the
//   totality and symmetry clauses of sort s are guarded by an assumption
//   m_s.  An unsatisfiable solve's failed assumptions (its core) name the
//   sorts that must grow: restricting a model with larger sorts outside
//   the core to the current sizes falsifies only their totality, and a
//   model with smaller monotonic sorts in the core grows into one at the
//   current sizes, so no vector that agrees on those terms has a model (a
//   nogood).  Vectors are taken cheapest first by ground literals, and
//   only the core's sorts grow.  A solve past its conflict budget passes
//   its vector by unrefuted, growing every sort, and the budget doubles.
// * Declared sorts (FmbOptions.declared, Vampire's fmbas=group,
//   FMB/FiniteModelBuilder.cpp).  Typed input has one size per declared sort
//   instead, all monotonic ones sharing one, and an inferred sort is as large
//   as its declared sort or its bound, whichever is less.  None is fixed.
//   The cheapest vector comes first whatever the sum of its sizes, and a core
//   drops every size it can do without (fmb_ms_shrink).
// * Claim.  The model is spread over one domain of the largest size, each
//   smaller monotonic sort copying its last element, and checked by
//   fmb_claim_tables like any other.

#define FMB_MS_MAX_SIZE    255u
#define FMB_MS_QCAP        65536u
#define FMB_MS_NOGOODS     65536u
#define FMB_MS_LIT_BUDGET  20e6
#define FMB_MS_CELL_BUDGET 3e6
#define FMB_MS_EXPAND_MAX  16e6
#define FMB_MS_CONFLICTS   2000u
#define FMB_MS_GROUP_CONFLICTS 20000u
#define FMB_MS_OPEN_MAX    64u
#define FMB_MS_CONFLICT_COST 1000.0  // in ground clauses
#define FMB_MS_JUMP_CONFLICTS 100u
#define FMB_MS_SHRINK_CONFLICTS 100u
#define FMB_MS_CANON_MAX   128u

typedef struct {
  double cost;
  u32    ix;                 // the vector, seen + ix * ndim
} FmbMsQ;

typedef struct {
  u32 ix;                    // the refuted vector
  u64 core[FMB_MS_WORDS];
} FmbMsNogood;

// A vector past its budget, tried again with a larger one after twice as much
// other work.
typedef struct {
  u32    ix;
  u64    budget;
  double at;
} FmbMsOpen;

// The search grows sizes: one per inferred sort or, by declared sorts, one
// per tag with 0 for the monotonic sorts (dim).  mono, fixed and cap go by
// size, part by inferred sort.
typedef struct {
  u32          nsorts, ndim;
  u32         *sym_off;      // first slot of each symbol, nsym + 1 entries
  u16         *slot_sort;
  u64         *cl_voff;      // first variable of each clause in var_sort
  u16         *var_sort;
  u16          dim[FMB_MS_MAX_SORTS];
  u8           part[FMB_MS_MAX_SORTS];   // the most elements the sort takes of its size
  u8           mono[FMB_MS_MAX_SORTS];
  u8           fixed[FMB_MS_MAX_SORTS];
  u32          cap[FMB_MS_MAX_SORTS];
  u8           any_nonmono;
  FmbMsQ      *q;            // open vectors, a binary heap by cost
  u32          nq, qcap;
  u8          *seen;         // every vector queued, ndim bytes each
  u32          nseen, seen_cap;
  u32         *seen_h;       // seen index + 1
  u32          seen_hcap;
  FmbMsNogood *ng;
  u32          nng, ng_cap;
  u8           diag[FMB_MS_MAX_SORTS];  // the next vector whose sizes grow together
  u8           diag_on;
  double       spent[2];     // work, in ground clauses, on the queue
                             // and of that chain
  FmbMsOpen    open[FMB_MS_OPEN_MAX];
  u32          nopen;
  u8           done;         // the search space is spent
} FmbMs;

static FmbMs *g_fmb_ms = NULL;

static void fmb_ms_free(void) {
  FmbMs *ms = g_fmb_ms;
  if (ms == NULL) {
    return;
  }
  free(ms->sym_off);
  free(ms->slot_sort);
  free(ms->cl_voff);
  free(ms->var_sort);
  free(ms->q);
  free(ms->seen);
  free(ms->seen_h);
  free(ms->ng);
  free(ms);
  g_fmb_ms = NULL;
}

// The size of each inferred sort at size vector v.
static void fmb_ms_sizes(const FmbMs *ms, const u8 *v, u8 *sz) {
  for (u32 s = 0; s < ms->nsorts; s++) {
    u8 d = v[ms->dim[s]];
    sz[s] = d < ms->part[s] ? d : ms->part[s];
  }
}

// The ground literals and cells of size vector v.
static void fmb_ms_cost(const FmbMs *ms, const u8 *v, double *el, double *ec) {
  double l = 0.0, c = 0.0;
  u8 sz[FMB_MS_MAX_SORTS];
  fmb_ms_sizes(ms, v, sz);
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    const FmbSym *s = &g_fmb.sym[i];
    if (s->identity) {
      continue;
    }
    double nt = 1.0;
    for (u32 k = 0; k < s->arity; k++) {
      nt *= (double)sz[ms->slot_sort[ms->sym_off[i] + k]];
    }
    if (s->pred) {
      c += nt;
    } else {
      double rv = (double)sz[ms->slot_sort[ms->sym_off[i] + s->arity]];
      c += nt * rv;
      l += nt * rv * (rv + 1.0);
    }
  }
  const FmbApart *apart = fmb_aparts();
  for (u32 ci = 0; ci < g_fmb.ncl; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    const u16 *vs = ms->var_sort + ms->cl_voff[ci];
    double inst = 1.0;
    for (u32 v = 0; v < w[0]; v++) {
      inst *= (double)sz[vs[v]];
    }
    if (apart != NULL && apart[ci].n > 1u) {
      inst *= fmb_apart_share(apart[ci].n, sz[vs[apart[ci].var]]);
    }
    l += inst * (double)w[1];
  }
  *el = l;
  *ec = c;
}

// Every inferred sort that is not monotonic takes the largest size.
static void fmb_ms_normalize(const FmbMs *ms, u8 *sz) {
  if (!ms->any_nonmono || g_fmb_declared) {
    return;
  }
  u32 top = 1u;
  for (u32 s = 0; s < ms->ndim; s++) {
    top = (sz[s] > top) ? sz[s] : top;
  }
  for (u32 s = 0; s < ms->ndim; s++) {
    if (!ms->mono[s]) {
      sz[s] = (u8)top;
    }
  }
}

// A refuted vector that excludes sz too, or NULL.
static const FmbMsNogood *fmb_ms_excluded(const FmbMs *ms, const u8 *sz) {
  for (u32 g = 0; g < ms->nng; g++) {
    const FmbMsNogood *ng = &ms->ng[g];
    const u8 *r = ms->seen + (size_t)ng->ix * ms->ndim;
    int hit = 1;
    for (u32 s = 0; s < ms->ndim && hit; s++) {
      if ((ng->core[s >> 6] >> (s & 63u)) & 1u) {
        hit = ms->mono[s] ? (sz[s] <= r[s]) : (sz[s] == r[s]);
      } else if (!ms->mono[s]) {
        hit = (sz[s] >= r[s]);
      }
    }
    if (hit) {
      return ng;
    }
  }
  return NULL;
}

static u32 fmb_ms_hash(const FmbMs *ms, const u8 *sz) {
  u64 h = 1469598103934665603ull;
  for (u32 s = 0; s < ms->ndim; s++) {
    h = (h ^ sz[s]) * 1099511628211ull;
  }
  return (u32)(h >> 17);
}

// Where the index of sz + 1 belongs, 0 there when it is new; NULL when memory
// runs out.
static u32 *fmb_ms_slot(FmbMs *ms, const u8 *sz) {
  u32 ns = ms->ndim;
  if (2u * (ms->nseen + 1u) > ms->seen_hcap) {
    u32 ncap = (ms->seen_hcap == 0u) ? 1024u : 2u * ms->seen_hcap;
    u32 *nh = (u32 *)calloc(ncap, sizeof(u32));
    if (nh == NULL) {
      return NULL;
    }
    for (u32 i = 0; i < ms->nseen; i++) {
      u32 sl = fmb_ms_hash(ms, ms->seen + (size_t)i * ns) & (ncap - 1u);
      while (nh[sl] != 0u) {
        sl = (sl + 1u) & (ncap - 1u);
      }
      nh[sl] = i + 1u;
    }
    free(ms->seen_h);
    ms->seen_h = nh;
    ms->seen_hcap = ncap;
  }
  u32 sl = fmb_ms_hash(ms, sz) & (ms->seen_hcap - 1u);
  while (ms->seen_h[sl] != 0u) {
    if (memcmp(ms->seen + (size_t)(ms->seen_h[sl] - 1u) * ns, sz, ns) == 0) {
      break;
    }
    sl = (sl + 1u) & (ms->seen_hcap - 1u);
  }
  return &ms->seen_h[sl];
}

static int fmb_ms_see(FmbMs *ms, const u8 *sz, u32 *slot) {
  u32 ns = ms->ndim;
  if (!cdcl_grow((void **)&ms->seen, &ms->seen_cap, ((u64)ms->nseen + 1u) * ns, 1u)) {
    return 0;
  }
  memcpy(ms->seen + (size_t)ms->nseen * ns, sz, ns);
  *slot = ++ms->nseen;
  return 1;
}

// Queue sz unless it was queued before or is past the ground budget; 0
// when memory runs out.
static int fmb_ms_push(FmbMs *ms, const u8 *sz) {
  u32 ns = ms->ndim;
  u32 *slot = fmb_ms_slot(ms, sz);
  if (slot == NULL || *slot != 0u) {
    return slot != NULL;
  }
  double el = 0.0, ec = 0.0;
  fmb_ms_cost(ms, sz, &el, &ec);
  if (el > FMB_MS_LIT_BUDGET || ec > FMB_MS_CELL_BUDGET || ms->nq >= FMB_MS_QCAP) {
    return 1;
  }
  if (!cdcl_grow((void **)&ms->q, &ms->qcap, (u64)ms->nq + 1u, sizeof(FmbMsQ)) || !fmb_ms_see(ms, sz, slot)) {
    return 0;
  }
  u32 sum = 0u;
  for (u32 t = 0; t < ns; t++) {
    sum += ms->fixed[t] ? 0u : sz[t];
  }
  u32 i = ms->nq++;
  ms->q[i].cost = (g_fmb_declared ? 0.0 : (double)sum * 1e12) + el + 4.0 * ec;
  ms->q[i].ix = ms->nseen - 1u;
  while (i > 0u && ms->q[(i - 1u) / 2u].cost > ms->q[i].cost) {
    FmbMsQ t = ms->q[i];
    ms->q[i] = ms->q[(i - 1u) / 2u];
    ms->q[(i - 1u) / 2u] = t;
    i = (i - 1u) / 2u;
  }
  return 1;
}

static u32 fmb_ms_pop(FmbMs *ms) {
  u32 top = ms->q[0].ix;
  ms->q[0] = ms->q[--ms->nq];
  u32 i = 0;
  for (;;) {
    u32 l = 2u * i + 1u, r = l + 1u, m = i;
    if (l < ms->nq && ms->q[l].cost < ms->q[m].cost) {
      m = l;
    }
    if (r < ms->nq && ms->q[r].cost < ms->q[m].cost) {
      m = r;
    }
    if (m == i) {
      break;
    }
    FmbMsQ t = ms->q[i];
    ms->q[i] = ms->q[m];
    ms->q[m] = t;
    i = m;
  }
  return top;
}

fn u32 fmb_ms_step(u32 v, int jump) {
  return v + ((jump && v >= 4u) ? v / 4u : 1u);
}

// Queue the vectors a step larger in each size of core (inferred sorts that
// are not monotonic grow together, by one).  After a refutation within
// FMB_MS_JUMP_CONFLICTS a monotonic sort grows by a quarter: a model at a
// size passed over extends to the larger one.  HWV049_1 refutes every
// size below its model at 62 in a few conflicts each; grounding the sizes
// one apart took 2 s where one sort grows (HWV049_1) and found no model
// in 15 s where two do (HWV049_4).  Growing the core's sorts jointly found
// HWV049_4 in 0.7 s but overshot on ITP310_10 (31 sorts) into a vector
// that took 5.8 s to solve; the chain (fmb_ms_widen) does it for a third of
// the work.  0 when memory runs out.
static int fmb_ms_grow(FmbMs *ms, const u8 *sz, const u64 *core, int jump) {
  u8 next[FMB_MS_MAX_SORTS];
  int nm_done = 0;
  for (u32 s = 0; s < ms->ndim; s++) {
    if (!((core[s >> 6] >> (s & 63u)) & 1u) || ms->fixed[s] || sz[s] >= ms->cap[s]) {
      continue;
    }
    if (!ms->mono[s] && !g_fmb_declared) {
      if (nm_done) {
        continue;
      }
      nm_done = 1;
    }
    memcpy(next, sz, ms->ndim);
    u32 v = ms->mono[s] ? fmb_ms_step(sz[s], jump) : sz[s] + 1u;
    next[s] = (u8)((v < ms->cap[s]) ? v : ms->cap[s]);
    fmb_ms_normalize(ms, next);
    if (!fmb_ms_push(ms, next)) {
      return 0;
    }
  }
  return 1;
}

// The chain, one vector at a time from the first: every size of a refutation's
// core grows at once, 0 when none can.
static int fmb_ms_widen(FmbMs *ms, const u64 *core, int jump) {
  int grown = 0;
  for (u32 s = 0; s < ms->ndim; s++) {
    if (((core[s >> 6] >> (s & 63u)) & 1u) && !ms->fixed[s] && ms->diag[s] < ms->cap[s]) {
      u32 v = ms->mono[s] ? fmb_ms_step(ms->diag[s], jump) : ms->diag[s] + 1u;
      ms->diag[s] = (u8)((v < ms->cap[s]) ? v : ms->cap[s]);
      grown = 1;
    }
  }
  fmb_ms_normalize(ms, ms->diag);
  return grown;
}

// The chain's next vector that is not refuted, or 0xFFFFFFFF at its end.
static u32 fmb_ms_diagonal(FmbMs *ms) {
  const FmbMsNogood *ng;
  while ((ng = fmb_ms_excluded(ms, ms->diag)) != NULL) {
    if (!fmb_ms_widen(ms, ng->core, 1)) {
      return 0xFFFFFFFFu;
    }
  }
  double el = 0.0, ec = 0.0;
  fmb_ms_cost(ms, ms->diag, &el, &ec);
  u32 *slot = fmb_ms_slot(ms, ms->diag);
  if (el > FMB_MS_LIT_BUDGET || ec > FMB_MS_CELL_BUDGET || slot == NULL ||
      (*slot == 0u && !fmb_ms_see(ms, ms->diag, slot))) {
    return 0xFFFFFFFFu;
  }
  return *slot - 1u;
}

// The first undecided vector that is due, or any when nothing else is left:
// its index with *budget set, or 0xFFFFFFFF.
static u32 fmb_ms_due(FmbMs *ms, u64 *budget) {
  for (u32 i = 0; i < ms->nopen; i++) {
    if (ms->nq == 0u || ms->spent[0] + ms->spent[1] >= ms->open[i].at) {
      FmbMsOpen o = ms->open[i];
      memmove(ms->open + i, ms->open + i + 1u, (--ms->nopen - i) * sizeof(FmbMsOpen));
      *budget = o.budget;
      return o.ix;
    }
  }
  return 0xFFFFFFFFu;
}

// One size per declared sort, each inferred sort within its bound, all at 1.
static int fmb_ms_init_declared(FmbMs *ms, const u8 *mono, const u32 *bound) {
  ms->ndim = g_fmb.ntags + 1u;
  memset(ms->mono, 1, ms->ndim);
  for (u32 s = 0; s < ms->nsorts; s++) {
    u32 d = ms->dim[s];
    ms->part[s] = (u8)((bound[s] > 0u && mono[s] && bound[s] < FMB_MS_MAX_SIZE) ? bound[s] : FMB_MS_MAX_SIZE);
    ms->mono[d] &= mono[s];
    ms->cap[d] = ms->part[s] > ms->cap[d] ? ms->part[s] : ms->cap[d];
  }
  u8 v[FMB_MS_MAX_SORTS];
  memset(v, 1, ms->ndim);
  return fmb_ms_push(ms, v);
}

// Sorts, monotonicity, bounds and the fixed sorts, and the first vector
// queued; 0 when the clauses offer nothing the single-sorted search lacks
// (one open sort and nothing fixed) or a limit is passed.
static int fmb_ms_init(void) {
  fmb_ms_free();
  if (g_fmb.nsym == 0u || g_fmb.ncl == 0u || g_fmb.peq_free) {
    return 0;
  }
  FmbMs *ms = (FmbMs *)calloc(1u, sizeof(FmbMs));
  if (ms == NULL) {
    return 0;
  }
  g_fmb_ms = ms;
  ms->sym_off = (u32 *)malloc((size_t)(g_fmb.nsym + 1u) * sizeof(u32));
  ms->cl_voff = (u64 *)malloc((size_t)(g_fmb.ncl + 1u) * sizeof(u64));
  if (ms->sym_off == NULL || ms->cl_voff == NULL || !fmb_slot_offsets(ms->sym_off, ms->cl_voff)) {
    return 0;
  }
  u64 nslots = ms->sym_off[g_fmb.nsym], nvt = ms->cl_voff[g_fmb.ncl];
  ms->slot_sort = (u16 *)malloc((size_t)nslots * sizeof(u16));
  ms->var_sort = (u16 *)malloc((size_t)(nvt + 1u) * sizeof(u16));
  u32 ns = 0u, free_sort = 0xFFFFFFFFu;
  if (ms->slot_sort == NULL || ms->var_sort == NULL ||
      !fmb_infer_sorts(ms->sym_off, ms->cl_voff, ms->slot_sort, ms->var_sort, &ns, &free_sort)) {
    return 0;
  }
  ms->nsorts = ms->ndim = ns;
  u8 strong[FMB_MS_MAX_SORTS], has_fun[FMB_MS_MAX_SORTS];
  u32 nconst[FMB_MS_MAX_SORTS];
  for (u32 s = 0; s < ns; s++) {
    ms->mono[s] = 1u;
    strong[s] = 1u;
    has_fun[s] = 0u;
    nconst[s] = 0u;
    ms->dim[s] = g_fmb_declared ? 0u : (u16)s;
    ms->part[s] = FMB_MS_MAX_SIZE;
  }
  for (u32 i = 0; i < g_fmb.npeq; i++) {
    const FmbPeq *e = &g_fmb.peq[i];
    u32 s = ms->slot_sort[ms->sym_off[e->sym] + e->pos];
    strong[s] = 0u;
    if (e->naked) {
      ms->mono[s] = 0u;
    }
  }
  if (free_sort != 0xFFFFFFFFu) {
    strong[free_sort] = 0u;
  }
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    const FmbSym *sy = &g_fmb.sym[i];
    if (sy->pred) {
      continue;
    }
    u32 s = ms->slot_sort[ms->sym_off[i] + sy->arity];
    if (sy->tag != 0u) {
      ms->dim[s] = sy->tag;
    }
    if (sy->arity == 0u) {
      nconst[s]++;
    } else if (!sy->identity) {
      has_fun[s] = 1u;
    }
  }
  u32 bound[FMB_MS_MAX_SORTS];
  for (u32 s = 0; s < ns; s++) {
    bound[s] = (has_fun[s] || s == free_sort) ? 0u : (nconst[s] > 0u ? nconst[s] : 1u);
  }
  if (g_fmb_declared) {
    u8 mono[FMB_MS_MAX_SORTS];
    memcpy(mono, ms->mono, ns);
    return fmb_ms_init_declared(ms, mono, bound);
  }
  for (u32 s = 0; s < ns; s++) {
    ms->any_nonmono |= (u8)!ms->mono[s];
    ms->cap[s] = (bound[s] > 0u && ms->mono[s] && bound[s] < FMB_MS_MAX_SIZE) ? bound[s] : FMB_MS_MAX_SIZE;
  }
  // Fix the strongly monotonic bounded sorts, smallest first, while the
  // vector with them fixed and every other sort at 1 costs no more than a
  // quarter of the budget.
  u8 sz[FMB_MS_MAX_SORTS];
  for (u32 s = 0; s < ns; s++) {
    sz[s] = 1u;
  }
  for (;;) {
    u32 best = 0xFFFFFFFFu;
    for (u32 s = 0; s < ns; s++) {
      if (!ms->fixed[s] && strong[s] && ms->mono[s] && bound[s] > 1u && bound[s] <= FMB_MS_MAX_SIZE &&
          (best == 0xFFFFFFFFu || bound[s] < bound[best])) {
        best = s;
      }
    }
    if (best == 0xFFFFFFFFu) {
      break;
    }
    strong[best] = 0u;
    u8 trial[FMB_MS_MAX_SORTS];
    memcpy(trial, sz, ns);
    trial[best] = (u8)bound[best];
    fmb_ms_normalize(ms, trial);
    double el = 0.0, ec = 0.0;
    fmb_ms_cost(ms, trial, &el, &ec);
    if (el > 0.25 * FMB_MS_LIT_BUDGET || ec > 0.25 * FMB_MS_CELL_BUDGET) {
      continue;
    }
    ms->fixed[best] = 1u;
    memcpy(sz, trial, ns);
  }
  u32 open = 0u, fixed_big = 0u;
  for (u32 s = 0; s < ns; s++) {
    open += (u32)(!ms->fixed[s] && ms->mono[s] && ms->cap[s] > 1u);
    fixed_big += (u32)(ms->fixed[s] && bound[s] > 1u);
  }
  open += (u32)ms->any_nonmono;
  if (open < 2u && fixed_big == 0u) {
    return 0;
  }
  fmb_ms_normalize(ms, sz);
  return fmb_ms_push(ms, sz);
}

// Ground the flat clauses at the sorts' sizes sz into a fresh solver: cells,
// functionality, totality and constant symmetry, the last two guarded by
// the assumption mark[d] of the sort's size (CDCL_NONE for a fixed one).  NULL when
// memory or the wall stops it; base[i] is the first cell of symbol i.
static Cdcl *fmb_ms_ground(const FmbMs *ms, const u8 *sz, u32 *base, CdclLit *mark) {
  Cdcl *s = fmb_cdcl_new();
  if (s == NULL) {
    return NULL;
  }
  s->poll = fmb_poll;
  s->mem_limit = (u64)1 << 30;
  int ok = cdcl_grow((void **)&g_fmb_buf, &g_fmb_buf_cap,
                     (u64)FMB_MAX_CLAUSE_LITS * 4u + 16u + FMB_MS_MAX_SIZE + FMB_MS_CANON_MAX, sizeof(CdclLit));
  for (u32 t = 0; t < ms->ndim && ok; t++) {
    mark[t] = CDCL_NONE;
    if (!ms->fixed[t]) {
      u32 v = cdcl_new_var(s);
      ok = (v != CDCL_NONE);
      mark[t] = cdcl_lit(v, 0);
    }
  }
  for (u32 i = 0; i < g_fmb.nsym && ok; i++) {
    const FmbSym *sy = &g_fmb.sym[i];
    double nt = 1.0;
    for (u32 k = 0; k < sy->arity; k++) {
      nt *= (double)sz[ms->slot_sort[ms->sym_off[i] + k]];
    }
    u64 ncell = sy->identity ? 0u : (u64)nt * (sy->pred ? 1u : sz[ms->slot_sort[ms->sym_off[i] + sy->arity]]);
    base[i] = s->nvars;
    for (u64 j = 0; j < ncell && ok; j++) {
      ok = (cdcl_new_var(s) == base[i] + (u32)j);
    }
  }
  static FmbWalk g;
  const u32 *e = g.e;
  g.late = 0u;
  for (u32 ci = 0; ci < g_fmb.ncl && ok && s->ok; ci++) {
    const u32 *w = g_fmb.cl + g_fmb.cl_off[ci];
    u32 nv = w[0], nl = w[1];
    const u16 *vs = ms->var_sort + ms->cl_voff[ci];
    fmb_walk_clause(&g, w);
    for (u32 k = 0u; k < nv; k++) {
      g.size[k] = sz[vs[k]];
    }
    for (int more = fmb_walk_first(&g); more; more = fmb_walk_next(&g)) {
      u32 m = 0u, p = 2u;
      for (u32 i = 0; i < nl; i++) {
        u32 kind = w[p] & 0xFFu, neg = (w[p] >> 8) & 1u, si = w[p + 1u];
        const u32 *a = w + p + 2u;
        switch (kind) {
          case FMB_K_PRED:
          case FMB_K_FUN: {
            const FmbSym *sy = &g_fmb.sym[si];
            u32 ix = 0u;
            for (u32 k = 0; k < sy->arity; k++) {
              ix = ix * sz[ms->slot_sort[ms->sym_off[si] + k]] + e[a[k]];
            }
            if (kind == FMB_K_FUN) {
              ix = ix * sz[ms->slot_sort[ms->sym_off[si] + sy->arity]] + e[a[sy->arity]];
              p += 3u + sy->arity;
            } else {
              p += 2u + sy->arity;
            }
            g_fmb_buf[m++] = cdcl_lit(base[si] + ix, (int)neg);
            break;
          }
          case FMB_K_EQ:
            p += 4u;
            break;
          default:
            p += 2u;
            break;
        }
      }
      cdcl_add_clause(s, g_fmb_buf, m);
      if (s->oom || !s->ok) {
        break;
      }
    }
    ok = ok && !g.late;
  }
  u32 nconst[FMB_MS_MAX_SORTS];
  memset(nconst, 0, sizeof nconst);
  u32 *cst = (u32 *)malloc((size_t)ms->nsorts * FMB_MS_CANON_MAX * sizeof(u32));
  ok = ok && (cst != NULL);
  for (u32 i = 0; i < g_fmb.nsym && ok && s->ok && !s->oom; i++) {
    const FmbSym *sy = &g_fmb.sym[i];
    if (sy->pred || sy->identity) {
      continue;
    }
    u32 ntup = 1u;
    for (u32 k = 0; k < sy->arity; k++) {
      ntup *= sz[ms->slot_sort[ms->sym_off[i] + k]];
    }
    u32 rs = ms->slot_sort[ms->sym_off[i] + sy->arity], rv = sz[rs];
    CdclLit grows = mark[ms->dim[rs]];
    for (u32 t = 0; t < ntup && s->ok && !s->oom; t++) {
      u32 c0 = base[i] + t * rv;
      for (u32 d2 = 1u; d2 < rv; d2++) {
        for (u32 d1 = 0; d1 < d2; d1++) {
          CdclLit b[2] = {cdcl_lit(c0 + d1, 1), cdcl_lit(c0 + d2, 1)};
          cdcl_add_clause(s, b, 2u);
        }
      }
      u32 m = 0u;
      if (grows != CDCL_NONE) {
        g_fmb_buf[m++] = grows ^ 1u;
      }
      for (u32 d = 0; d < rv; d++) {
        g_fmb_buf[m++] = cdcl_lit(c0 + d, 0);
      }
      cdcl_add_clause(s, g_fmb_buf, m);
    }
  }
  // The k-th constant of a sort in the input order takes an element no
  // larger than k, and (for the first FMB_MS_CANON_MAX) element d > 0 only
  // when an earlier constant takes d - 1; a fixed sort's k-th constant is
  // element k.
  u32 ncord = 0u, canonical = 0u;
  const u32 *cord = fmb_const_order(&ncord);
  ok = ok && (cord != NULL);
  for (u32 ci = 0; ci < ncord && ok && s->ok && !s->oom; ci++) {
    u32 i = cord[ci];
    const FmbSym *sy = &g_fmb.sym[i];
    u32 rs = ms->slot_sort[ms->sym_off[i] + sy->arity], rv = sz[rs];
    u32 k = nconst[rs]++;
    if (k < FMB_MS_CANON_MAX) {
      cst[rs * FMB_MS_CANON_MAX + k] = i;
    }
    for (u32 d = 0; d < rv && s->ok; d++) {
      if (ms->fixed[ms->dim[rs]]) {
        CdclLit u = cdcl_lit(base[i] + d, d != k);
        cdcl_add_clause(s, &u, 1u);
        continue;
      }
      u32 m = 0u;
      g_fmb_buf[m++] = mark[ms->dim[rs]] ^ 1u;
      g_fmb_buf[m++] = cdcl_lit(base[i] + d, 1);
      if (d > k) {
        cdcl_add_clause(s, g_fmb_buf, m);
      } else if (d > 0u && k < FMB_MS_CANON_MAX &&
                 (!g_fmb.ratio10 || k < rv * g_fmb.ratio10 / 10u)) {
        canonical++;
        for (u32 j = 0; j < k; j++) {
          g_fmb_buf[m++] = cdcl_lit(base[cst[rs * FMB_MS_CANON_MAX + j]] + d - 1u, 0);
        }
        cdcl_add_clause(s, g_fmb_buf, m);
      }
    }
  }
  free(cst);
  if (g_fmb.ratio10 && fmb_trace()) {
    fprintf(stderr, "fmb ms constants ratio10 %u canonical %u\n", (unsigned)g_fmb.ratio10, canonical);
  }
  if (!ok || s->oom) {
    cdcl_free(s);
    return NULL;
  }
  return s;
}

// Spread the model of solver s at sz over one domain of the largest size N,
// a smaller sort's elements past its size reading as its last, and check
// it; 1 when claimed.
static int fmb_ms_claim(const FmbMs *ms, const u8 *sz, const Cdcl *s, const u32 *base, const char *text) {
  u32 n = 1u;
  u8 top[FMB_MS_MAX_SORTS];   // the elements of each declared sort
  memset(top, 1, sizeof top);
  for (u32 t = 0; t < ms->nsorts; t++) {
    n = (sz[t] > n) ? sz[t] : n;
    top[ms->dim[t]] = (sz[t] > top[ms->dim[t]]) ? sz[t] : top[ms->dim[t]];
  }
  double total = 0.0;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    if (!g_fmb.sym[i].internal) {
      total += fmb_pow((double)n, g_fmb.sym[i].arity);
    }
  }
  if (total > FMB_MS_EXPAND_MAX) {
    return 0;
  }
  int ok = 1;
  for (u32 i = 0; i < g_fmb.nsym && ok; i++) {
    FmbSym *sy = &g_fmb.sym[i];
    free(sy->val);
    sy->val = NULL;
    if (sy->internal) {
      continue;
    }
    u32 ntup = (u32)fmb_pow((double)n, sy->arity);
    sy->val = (u32 *)calloc((size_t)ntup + 1u, sizeof(u32));
    if (sy->val == NULL) {
      ok = 0;
      break;
    }
    if (sy->identity) {
      for (u32 t = 0; t < n; t++) {
        sy->val[t] = (t < top[sy->tag]) ? t : top[sy->tag] - 1u;
      }
      continue;
    }
    u32 e[FMB_MAX_ARITY];
    memset(e, 0, sizeof e);
    u32 rv = sy->pred ? 1u : sz[ms->slot_sort[ms->sym_off[i] + sy->arity]];
    for (u32 t = 0; t < ntup; t++) {
      u32 ix = 0u;
      for (u32 k = 0; k < sy->arity; k++) {
        u32 as = sz[ms->slot_sort[ms->sym_off[i] + k]];
        ix = ix * as + ((e[k] < as) ? e[k] : as - 1u);
      }
      if (sy->pred) {
        sy->val[t] = (s->model[base[i] + ix] == 1) ? 1u : 0u;
        if (g_fmb_corrupt) {
          sy->val[t] = !sy->val[t];
        }
      } else {
        for (u32 d = 0; d < rv; d++) {
          if (s->model[base[i] + ix * rv + d] == 1) {
            sy->val[t] = d;
            break;
          }
        }
      }
      for (u32 k = sy->arity; k-- > 0;) {
        if (++e[k] < n) {
          break;
        }
        e[k] = 0u;
      }
    }
  }
  if (ok) {
    fmb_claim_tables(text, n);
  }
  if (!g_fmb_claimed) {
    for (u32 i = 0; i < g_fmb.nsym; i++) {
      free(g_fmb.sym[i].val);
      g_fmb.sym[i].val = NULL;
    }
  }
  return g_fmb_claimed;
}

// The sizes of an unsatisfiable solve's failed assumptions.
static void fmb_ms_core(const FmbMs *ms, const Cdcl *s, const CdclLit *mark, u64 *core) {
  for (u32 j = 0; j < s->final_n; j++) {
    for (u32 t = 0; t < ms->ndim; t++) {
      if (mark[t] != CDCL_NONE && cdcl_var(mark[t]) == cdcl_var(s->final[j])) {
        core[t >> 6] |= 1ull << (t & 63u);
      }
    }
  }
}

// Drop from an unsatisfiable solve's failed assumptions those the refutation
// does not need: a solve costs little beside the grounding of one more vector.
static void fmb_ms_shrink(Cdcl *s) {
  CdclLit need[FMB_MS_MAX_SORTS], trial[FMB_MS_MAX_SORTS];
  u32 n = s->final_n;
  memcpy(need, s->final, n * sizeof(CdclLit));
  for (u32 i = 0; i < n && s->ok && !g_fmb.stopped;) {
    memcpy(trial, need, i * sizeof(CdclLit));
    memcpy(trial + i, need + i + 1u, (n - i - 1u) * sizeof(CdclLit));
    if (cdcl_solve(s, trial, n - 1u, FMB_MS_SHRINK_CONFLICTS) != 0) {
      i++;
      continue;
    }
    // The assumptions before i are needed still.
    u32 kept = 0u;
    for (u32 j = 0; j + 1u < n; j++) {
      int used = j < i;
      for (u32 k = 0; k < s->final_n && !used; k++) {
        used = cdcl_var(s->final[k]) == cdcl_var(trial[j]);
      }
      if (used) {
        need[kept++] = trial[j];
      }
    }
    n = kept;
  }
  s->final_n = s->ok ? n : 0u;
  memcpy(s->final, need, s->final_n * sizeof(CdclLit));
}

// Put a vector interrupted by the wall back at the head of the queue.
static void fmb_ms_requeue(FmbMs *ms, u32 ix) {
  if (!cdcl_grow((void **)&ms->q, &ms->qcap, (u64)ms->nq + 1u, sizeof(FmbMsQ))) {
    return;
  }
  u32 i = ms->nq++;
  ms->q[i].ix = ix;
  ms->q[i].cost = -1.0;
  while (i > 0u) {
    FmbMsQ t = ms->q[i];
    ms->q[i] = ms->q[(i - 1u) / 2u];
    ms->q[(i - 1u) / 2u] = t;
    i = (i - 1u) / 2u;
  }
}

static int fmb_ms_try_claim(FmbMs *ms, u32 ix, const u8 *sz, const Cdcl *s,
                            const u32 *base, const char *text) {
  if (fmb_ms_claim(ms, sz, s, base, text)) {
    return 1;
  }
  if (g_fmb.stopped) {
    fmb_ms_requeue(ms, ix);
  } else {
    ms->done = 1u;
  }
  return 0;
}

// Search the size vectors, cheapest first, until a model is claimed, the
// space is spent or the wall passes; the search state stays for a later
// call.  An early call (deep 0, the single-sorted loop past size 2) takes a
// share of the remaining wall: half when a sort is fixed, else 15% (45%
// for typed input), at most 1 s (5 s typed, 8 s with a fixed sort).
static int fmb_try_multisorted(const char *text, int deep) {
  if (g_fmb.uniform_only) {
    return 0;
  }
  if (!g_fmb.ms_tried) {
    g_fmb.ms_tried = 1u;
    if (!fmb_ms_init()) {
      fmb_ms_free();
      return 0;
    }
    if (g_fmb_ms->nseen != 0u && !g_fmb_declared) {
      memcpy(g_fmb_ms->diag, g_fmb_ms->seen, g_fmb_ms->ndim);
      g_fmb_ms->diag_on = 1u;
    }
  }
  FmbMs *ms = g_fmb_ms;
  if (ms == NULL || ms->done) {
    return 0;
  }
  double saved_wall = g_cli_fe_deadline;
  double now = cli_wall_now();
  if (!deep && saved_wall > 0.0 && saved_wall > now) {
    int fixed = 0;
    for (u32 t = 0; t < ms->ndim; t++) {
      fixed |= ms->fixed[t];
    }
    double frac = fixed ? 0.5 : (g_fmb_typed ? 0.45 : 0.15);
    double cap = fixed ? 8.0 : (g_fmb_typed ? 5.0 : 1.0);
    double slice = (saved_wall - now) * frac;
    g_cli_fe_deadline = now + ((slice > cap) ? cap : slice);
  }
  u32 *base = (u32 *)malloc((size_t)g_fmb.nsym * sizeof(u32));
  CdclLit mark[FMB_MS_MAX_SORTS];
  u8 v[FMB_MS_MAX_SORTS], sz[FMB_MS_MAX_SORTS];
  int claimed = 0;
  int trace = fmb_trace();
  while (base != NULL && !claimed && ms->nq + ms->nopen > 0u && !fmb_poll(NULL)) {
    u64 budget = g_fmb_declared ? FMB_MS_GROUP_CONFLICTS : FMB_MS_CONFLICTS;
    u32 ix = fmb_ms_due(ms, &budget);
    int along = ix == 0xFFFFFFFFu && ms->diag_on && ms->spent[1] <= 0.5 * ms->spent[0];
    if (along) {
      ix = fmb_ms_diagonal(ms);
      if (ix == 0xFFFFFFFFu) {
        ms->diag_on = 0u;
        continue;
      }
    } else if (ix == 0xFFFFFFFFu) {
      ix = fmb_ms_pop(ms);
    }
    memcpy(v, ms->seen + (size_t)ix * ms->ndim, ms->ndim);
    if (!along && fmb_ms_excluded(ms, v) != NULL) {
      continue;
    }
    fmb_ms_sizes(ms, v, sz);
    double started = trace ? cli_wall_now() : 0.0;
    Cdcl *s = fmb_ms_ground(ms, sz, base, mark);
    if (s == NULL) {
      if (g_fmb.stopped) {
        fmb_ms_requeue(ms, ix);
      }
      break;
    }
    CdclLit as[FMB_MS_MAX_SORTS];
    u32 na = 0u;
    for (u32 t = 0; t < ms->ndim; t++) {
      if (mark[t] != CDCL_NONE) {
        as[na++] = mark[t];
      }
    }
    double solving = trace ? cli_wall_now() : 0.0;
    int r = s->ok ? cdcl_solve_simp(s, as, na, budget) : 0;
    if (trace) {
      fprintf(stderr, "fmb ms %u:", ms->ndim);
      for (u32 t = 0; t < ms->ndim; t++) {
        if (v[t] > 1u) {
          fprintf(stderr, " %u=%u", t, (u32)v[t]);
        }
      }
      fprintf(stderr, " ground %.3f solve %.3f conflicts %llu vars %u clauses %u r=%d\n",
              solving - started, cli_wall_now() - solving,
              (unsigned long long)s->conflicts, s->nvars, s->norig, r);
      fmb_trace_cdcl(s, "multisorted");
    }
    u64 core[FMB_MS_WORDS] = {0u}, conflicts = s->conflicts;
    if (r == 0 && s->ok && g_fmb_declared) {
      fmb_ms_shrink(s);
    }
    if (r == 1) {
      claimed = fmb_ms_try_claim(ms, ix, sz, s, base, text);
    } else if (r == 0) {
      fmb_ms_core(ms, s, mark, core);
      if (ms->nng < FMB_MS_NOGOODS &&
          cdcl_grow((void **)&ms->ng, &ms->ng_cap, (u64)ms->nng + 1u, sizeof(FmbMsNogood))) {
        ms->ng[ms->nng].ix = ix;
        memcpy(ms->ng[ms->nng].core, core, sizeof core);
        ms->nng++;
      }
      if (!fmb_ms_grow(ms, v, core, conflicts <= FMB_MS_JUMP_CONFLICTS)) {
        ms->done = 1u;
      }
      if (along && !fmb_ms_widen(ms, core, conflicts <= FMB_MS_JUMP_CONFLICTS)) {
        ms->diag_on = 0u;
      }
    } else if (!g_fmb.stopped && !s->oom) {
      ms->diag_on &= (u8)!along;
      for (u32 t = 0; t < ms->ndim; t++) {
        core[t >> 6] |= 1ull << (t & 63u);
      }
      if (ms->nopen < FMB_MS_OPEN_MAX) {
        ms->open[ms->nopen++] = (FmbMsOpen){ix, 4u * budget, ms->spent[0] + ms->spent[1] + 9.0 * FMB_MS_CONFLICT_COST * (double)budget};
      }
      if (!fmb_ms_grow(ms, v, core, 0)) {
        ms->done = 1u;
      }
    } else if (g_fmb.stopped) {
      fmb_ms_requeue(ms, ix);
    }
    ms->spent[along] += (double)s->norig + FMB_MS_CONFLICT_COST * (double)conflicts;
    cdcl_free(s);
  }
  if (ms->nq + ms->nopen == 0u) {
    ms->done = 1u;
  }
  free(base);
  g_cli_fe_deadline = saved_wall;
  if (!claimed && !cli_fe_late()) {
    g_fmb.stopped = 0;
  }
  return claimed;
}

// The multi-sorted search has vectors left and fixed a sort at its
// constant count, past the size the climb has reached when ahead: the KRS
// status constants take 19 elements with the climb at 9, where most
// theorems fix a sort of 2 to 5 below it.
static int fmb_ms_fixed(int ahead) {
  if (g_fmb_ms == NULL || g_fmb_ms->done) {
    return 0;
  }
  for (u32 t = 0; t < g_fmb_ms->ndim; t++) {
    if (g_fmb_ms->fixed[t] && (!ahead || g_fmb_ms->cap[t] > g_fmb.cur_n)) {
      return 1;
    }
  }
  return 0;
}

// A portfolio gives the multi-sorted search a slice of its own at once
// (fmb_resume_ms).
static int fmb_ms_promising(void) {
  return fmb_ms_fixed(1);
}

// No positive equation with a naked variable: a model of one size extends
// to every larger size, and the instances of the larger elements are
// satisfiable beside a smaller size's model (Claessen, Lilliestrom and
// Smallbone 2011).
static int fmb_monotone(void) {
  if (g_fmb.peq_free) {
    return 0;
  }
  for (u32 i = 0; i < g_fmb.npeq; i++) {
    if (g_fmb.peq[i].naked) {
      return 0;
    }
  }
  return 1;
}

static void fmb_close(u32 i) {
  CdclLit off = g_fmb.open_act[i] ^ 1u;
  cdcl_add_clause(g_fmb.sat, &off, 1u);
  g_fmb.nopen--;
  for (u32 j = i; j < g_fmb.nopen; j++) {
    g_fmb.open_n[j] = g_fmb.open_n[j + 1u];
    g_fmb.open_act[j] = g_fmb.open_act[j + 1u];
    g_fmb.open_budget[j] = g_fmb.open_budget[j + 1u];
  }
}

// Solve the sizes passed by, smallest first, each budget doubling when it
// runs out; tn is the tables' size.  1 when a model was claimed, -1 when
// one was refused, 0 when none is left or the wall passed.
static int fmb_revisit(const char *text, u32 tn) {
  int trace = fmb_trace();
  while (g_fmb.nopen > 0u && g_fmb.sat->ok) {
    double started = trace ? cli_wall_now() : 0.0;
    u64 conflicts = g_fmb.sat->conflicts;
    int r = cdcl_solve_simp(g_fmb.sat, &g_fmb.open_act[0], 1u, g_fmb.open_budget[0]);
    if (trace) {
      fprintf(stderr, "fmb revisit %u solve %.3f conflicts %llu r=%d\n", g_fmb.open_n[0],
              cli_wall_now() - started, (unsigned long long)(g_fmb.sat->conflicts - conflicts), r);
      fmb_trace_cdcl(g_fmb.sat, "revisit");
    }
    switch (r) {
      case 1:
        fmb_claim(text, g_fmb.open_n[0], tn);
        if (!g_fmb_claimed && g_fmb.stopped) {
          return 0;
        }
        return g_fmb_claimed ? 1 : -1;
      case 0:
        fmb_close(0u);
        break;
      default:
        if (g_fmb.stopped || g_fmb.sat->oom) {
          return 0;
        }
        g_fmb.open_budget[0] *= 2u;
        break;
    }
  }
  return 0;
}

// A climb of non-monotone input that refuted every size up to FMB_DEEP_N
// and past its constants, with no multi-sorted vector left: a late slot
// would add a size or two, each a solve over millions of ground literals
// (docs/ATP/finite_models.md).
static int fmb_deep(void) {
  if (g_fmb.sat == NULL || g_fmb.mono || (g_fmb_ms != NULL && !g_fmb_ms->done)) {
    return 0;
  }
  u32 nconst = 0;
  for (u32 i = 0; i < g_fmb.nsym; i++) {
    nconst += (u32)(!g_fmb.sym[i].pred && g_fmb.sym[i].arity == 0u);
  }
  return g_fmb.refuted_n >= FMB_DEEP_N && g_fmb.refuted_n >= nconst;
}

// A wall inside grounding leaves a partial uniform table. The other
// search creates a fresh solver for each vector and can still proceed.
static int fmb_pause_sorts(u32 n) {
  if (!g_fmb.stopped || g_fmb.sat->oom || !g_fmb.ms_tried ||
      !g_fmb_ms || g_fmb_ms->done || !g_fmb_ms->nq) {
    return 0;
  }
  g_fmb.cur_n = n - 1u;
  g_fmb.resume_phase = FMB_RESUME_SORTS;
  if (fmb_trace()) {
    fprintf(stderr, "fmb keep sorts at incomplete size %u\n", n);
  }
  return 1;
}

static int fmb_loop(const char *text, u32 n, u8 phase, CdclLit act, int keep_on_wall) {
  const char *why = NULL;
  int trace = fmb_trace();
  int can_resume = 0;
  // After a probe, try the deferred multi-sorted search if size two
  // was refuted. Later resumptions lead with it only for a fixed sort
  // or typed input, where a short first slot may have cut it off.
  int partial = phase == FMB_RESUME_SORTS;
  int only_ms = partial || g_fmb_ms_only;
  int try_ms = partial || g_fmb_declared || (g_fmb.ms_tried ? fmb_ms_fixed(0) || g_fmb_typed : g_fmb.refuted_n >= 2u);
  int ms_claimed = try_ms && !fmb_poll(NULL) && fmb_try_multisorted(text, only_ms || g_fmb_declared);
  if (!ms_claimed && (only_ms || (g_fmb_declared && g_fmb_ms != NULL))) {
    why = g_fmb.stopped ? "the wall" : "multi-sorted search finished";
    can_resume = !partial || (g_fmb.stopped && !g_fmb_ms->done);
  }
  while (why == NULL && !ms_claimed) {
    double started = trace ? cli_wall_now() : 0.0;
    if (phase == FMB_RESUME_GROUND) {
      n++;
      double el = 0.0, ec = 0.0;
      fmb_estimate(n, &el, &ec);
      if (g_fmb.probe && (g_fmb.sat->conflicts >= FMB_PROBE_CONFLICTS ||
                          g_fmb.lits + el + g_fmb.cells + ec > 65536.0)) {
        if (trace) {
          fprintf(stderr, "fmb probe pause %u literals %.0f cells %.0f\n", n,
                  g_fmb.lits + el, g_fmb.cells + ec);
        }
        why = "probe budget";
        can_resume = 1;
        g_fmb.cur_n = n - 1u;
        g_fmb.resume_phase = FMB_RESUME_GROUND;
        break;
      }
      const char *bound = n > FMB_MAX_N ? "size" :
                          g_fmb.lits + el > FMB_LIT_BUDGET ? "ground-literals" :
                          g_fmb.cells + ec > FMB_CELL_BUDGET ? "table-cells" : NULL;
      if (bound != NULL) {
        if (trace) {
          fprintf(stderr, "fmb bound %u %s literals %.0f cells %.0f\n", n, bound,
                  g_fmb.lits + el, g_fmb.cells + ec);
        }
        if (g_fmb.start_n > 1u && n <= g_fmb.start_n) {
          why = "start size exceeds grounding budget";
          break;
        }
        if (g_fmb.nopen > 0u && !fmb_poll(NULL)) {
          // The sizes passed by take the rest, half of it while the
          // multi-sorted search has vectors left.
          double saved = g_cli_fe_deadline, now = cli_wall_now();
          int ms_left = !g_fmb.uniform_only &&
                        (!g_fmb.ms_tried || (g_fmb_ms != NULL && !g_fmb_ms->done));
          if (ms_left && saved > now) {
            g_cli_fe_deadline = now + 0.5 * (saved - now);
          }
          int rv = fmb_revisit(text, n - 1u);
          g_cli_fe_deadline = saved;
          if (!cli_fe_late() && !g_fmb.sat->oom) {
            g_fmb.stopped = 0;
          }
          if (rv != 0) {
            why = (rv > 0) ? NULL : "model refused";
            break;
          }
        }
        if (!fmb_poll(NULL)) {
          fmb_try_multisorted(text, 1);
          if (g_fmb_claimed) {
            break;
          }
        }
        // What the multi-sorted search leaves goes back to the sizes
        // passed by.
        if (g_fmb.nopen > 0u && !fmb_poll(NULL)) {
          int rv = fmb_revisit(text, n - 1u);
          if (rv != 0) {
            why = (rv > 0) ? NULL : "model refused";
            break;
          }
        }
        if (!g_fmb.sat->ok) {
          why = "no model of any size from here on";
        } else if (g_fmb.nopen > 0u && g_fmb.stopped && !g_fmb.sat->oom) {
          // A resumed slice comes back here, to the same open sizes.
          why = "the wall";
          can_resume = 1;
          g_fmb.cur_n = n - 1u;
          g_fmb.resume_phase = FMB_RESUME_GROUND;
        } else {
          why = "ground clause budget";
        }
        break;
      }
      if (fmb_poll(NULL)) {
        why = "the wall";
        can_resume = 1;
        g_fmb.cur_n = n - 1u;
        g_fmb.resume_phase = FMB_RESUME_GROUND;
        break;
      }
      g_fmb.cells += ec;
      u32 actv = cdcl_new_var(g_fmb.sat);
      if (actv == CDCL_NONE || !fmb_tables(n)) {
        why = "OOM";
        break;
      }
      act = cdcl_lit(actv, 0);
      if (n == 1u) {
        g_fmb.mono = (u8)fmb_monotone();
      }
      if (!fmb_ground(n) || !fmb_axioms(n, act)) {
        can_resume = keep_on_wall && fmb_pause_sorts(n);
        why = g_fmb.stopped ? "the wall" : "OOM";
        break;
      }
      if (n < g_fmb.start_n) {
        // The larger tables extend these instances. Close only this size's totality.
        CdclLit off = act ^ 1u;
        if (!cdcl_add_clause(g_fmb.sat, &off, 1u)) {
          why = g_fmb.sat->oom ? "OOM" : "no model of any size from here on";
          break;
        }
        if (trace) {
          fprintf(stderr, "fmb skip %u ground %.3f vars %u clauses %u\n",
                  n, cli_wall_now() - started, g_fmb.sat->nvars, g_fmb.sat->norig);
        }
        continue;
      }
    }
    int r = 1;
    if (phase != FMB_RESUME_VERIFY) {
      // A monotone input loses nothing by passing a size: a model of it
      // extends to every larger one (and fmb_revisit still tries it).
      u64 budget = (g_fmb.mono && g_fmb.nopen < FMB_OPEN_MAX) ? FMB_SIZE_CONFLICTS : 0u;
      double solving = trace ? cli_wall_now() : 0.0;
      u64 conflicts = g_fmb.sat->conflicts;
      if (g_fmb.probe) {
        budget = FMB_PROBE_CONFLICTS - conflicts;
      }
      r = !g_fmb.sat->ok ? 0 : (g_fmb_pass && budget != 0u) ? -1 : cdcl_solve_simp(g_fmb.sat, &act, 1u, budget);
      if (trace) {
        fprintf(stderr, "fmb size %u ground %.3f solve %.3f conflicts %llu vars %u clauses %u r=%d\n", n,
                solving - started, cli_wall_now() - solving, (unsigned long long)(g_fmb.sat->conflicts - conflicts),
                g_fmb.sat->nvars, g_fmb.sat->norig, r);
        fmb_trace_cdcl(g_fmb.sat, "uniform");
      }
      if (r < 0 && g_fmb.probe && !g_fmb.stopped && !g_fmb.sat->oom &&
          g_fmb.sat->conflicts >= FMB_PROBE_CONFLICTS) {
        // A probe pause leaves this size current even for nonmonotone
        // inputs. The main slot continues with the same assumption.
        if (trace) {
          fprintf(stderr, "fmb probe pause %u conflicts %llu\n", n,
                  (unsigned long long)g_fmb.sat->conflicts);
        }
        why = "probe budget";
        can_resume = 1;
        g_fmb.cur_n = n;
        g_fmb.cur_act = act;
        g_fmb.resume_phase = FMB_RESUME_SOLVE;
        break;
      }
    }
    phase = FMB_RESUME_GROUND;
    if (r == 1) {
      fmb_claim(text, n, n);
      if (g_fmb_claimed) {
        break;
      }
      if (!g_fmb.stopped) {
        why = "model refused";
        break;
      }
    }
    if (r == 1 || (r < 0 && (g_fmb.stopped || g_fmb.sat->oom))) {
      if (g_fmb.stopped && !g_fmb.sat->oom) {
        why = "the wall";
        can_resume = 1;
        g_fmb.cur_n = n;
        g_fmb.cur_act = act;
        g_fmb.resume_phase = r == 1 ? FMB_RESUME_VERIFY : FMB_RESUME_SOLVE;
      } else {
        why = g_fmb.stopped ? "the wall" : "OOM";
      }
      break;
    }
    if (r < 0) {
      // Pass the size by unrefuted: its totality assumption stays open.
      g_fmb.open_n[g_fmb.nopen] = n;
      g_fmb.open_act[g_fmb.nopen] = act;
      g_fmb.open_budget[g_fmb.nopen] = 2u * FMB_SIZE_CONFLICTS;
      g_fmb.nopen++;
    } else {
      if (!g_fmb.sat->ok) {
        why = "no model of any size from here on";
        break;
      }
      if (g_fmb.start_n == 1u) {
        g_fmb.refuted_n = n;
      }
      CdclLit off = act ^ 1u;
      cdcl_add_clause(g_fmb.sat, &off, 1u);
      while (g_fmb.nopen > 0u && g_fmb.mono) {
        fmb_close(0u);
      }
      if (n == 2u && !g_fmb.probe && !g_fmb.ms_tried && !fmb_poll(NULL)) {
        if (fmb_try_multisorted(text, 0)) {
          break;
        }
      }
    }
  }
  int claimed = g_fmb_claimed;
  if (!claimed && g_fmb.stopped) {
    g_fmb_wall_stopped = 1;
  }
  g_fmb_deep = !claimed && fmb_deep();
  if (!claimed && keep_on_wall && can_resume) {
    g_fmb.resumable = 1u;
    return 0;
  }
  if (!g_embedded_active) {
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
  }
  fmb_reset();
  free(g_fmb_pure);
  g_fmb_pure = NULL;
  g_fmb_pure_n = 0;
  return claimed;
}

typedef struct {
  u32 start_n;
  u8  uniform_only;
  u8  declared;       // typed input: the search by declared sorts alone
  u8  frontend;
  u8  binary_cells;
  u8  ratio10;
  u8  probe;
} FmbOptions;

// Search sizes 1, 2, ... until a model is claimed, the budget or the wall
// stops it, or no size can have one.  When keep_on_wall is set and the run
// pauses cleanly on the wall, g_fmb stays live for fmb_resume().
static int fmb_run_ex(FolClause **cls, int ncl, const char *text, int keep_on_wall,
                      FmbOptions opts) {
  fmb_reset();
  g_fmb_claimed = 0;
  g_fmb_wall_stopped = 0;
  g_fmb_deep = 0;
  u8 *skind = NULL;
  u32 *sarity = NULL;
  const char *why = fmb_refusal(text, &skind, &sarity);
  free(skind);
  free(sarity);
  if (why != NULL) {
    if (!g_embedded_active) {
      fprintf(stderr, "FindProof: finite model builder not run: a claim would be refused: %s\n", why);
    }
    return 0;
  }
  g_fmb_declared = opts.declared && g_fmb_typed;
  int trace = fmb_trace();
  double started = trace ? cli_wall_now() : 0.0;
  // Miniscoping clausifies the original formulas with a fixed PG threshold.
  // An explicit clausifier has already supplied the clauses to flatten.
  int mini = !opts.frontend && ncl <= (int)FMB_MINI_CLAUSES && fmb_clausify();
  double flattening = trace ? cli_wall_now() : 0.0;
  u32 miniscoped_clauses = mini ? g_fmb_nmcls : 0u;
  if (mini && !fmb_eliminate(g_fmb_mcls, g_fmb_nmcls)) {
    why = fmb_flatten_all(g_fmb_mcls, g_fmb_nmcls);
  }
  fmb_mcls_free();
  if (!mini || why != NULL) {
    if (!g_embedded_active) {
      fprintf(stderr, "FindProof: finite model builder: the front end's clauses (%s)\n",
              mini ? why : "the miniscoped clausification stopped");
    }
    fmb_reset();
    why = fmb_flatten_all(cls, (u32)ncl);
  }
  if (trace) {
    if (g_fmb.nelim != 0u) {
      fprintf(stderr, "fmb eliminated %u functions\n", g_fmb.nelim);
    }
    if (g_fmb.ncond != 0u) {
      fprintf(stderr, "fmb conditionals %u guards %u\n", g_fmb.ncond, g_fmb.nguards);
    }
    if (g_fmb.ndef != 0u) {
      fprintf(stderr, "fmb ground definitions %u\n", g_fmb.ndef);
    }
    if (opts.frontend) {
      fprintf(stderr, "fmb frontend %d clauses\n", ncl);
    }
    fprintf(stderr, "fmb setup clausify %.3f (%u clauses) flatten %.3f (%u flat)\n",
            flattening - started, opts.frontend ? (u32)ncl : miniscoped_clauses, cli_wall_now() - flattening, g_fmb.ncl);
  }
  if (why != NULL) {
    fmb_reset();
    free(g_fmb_pure);
    g_fmb_pure = NULL;
    g_fmb_pure_n = 0;
    return 0;
  }
  g_fmb.sat = fmb_cdcl_new();
  if (g_fmb.sat == NULL) {
    fmb_reset();
    free(g_fmb_pure);
    g_fmb_pure = NULL;
    g_fmb_pure_n = 0;
    return 0;
  }
  g_fmb.sat->poll = fmb_poll;
  g_fmb.sat->mem_limit = (u64)200u << 20;
  g_fmb.start_n = opts.start_n;
  g_fmb.uniform_only = opts.uniform_only;
  g_fmb.binary_cells = opts.binary_cells;
  g_fmb.ratio10 = opts.ratio10;
  g_fmb.probe = opts.probe;
  if (trace) {
    fprintf(stderr, "fmb start %u\n", opts.start_n);
  }
  return fmb_loop(text, 0u, FMB_RESUME_GROUND, CDCL_NONE, keep_on_wall);
}

static int fmb_resume(const char *text, int keep_on_wall) {
  if (!g_fmb.resumable || g_fmb.sat == NULL) {
    return 0;
  }
  if (g_fmb.probe) {
    g_fmb.probe = 0u;
    g_fmb_wall_stopped = 0;
  }
  g_fmb.resumable = 0u;
  g_fmb.stopped = 0;
  return fmb_loop(text, g_fmb.cur_n, g_fmb.resume_phase, g_fmb.cur_act, keep_on_wall);
}

// The multi-sorted search alone over the slice; the builder stays
// resumable unless it claims.
static int fmb_resume_ms(const char *text) {
  g_fmb_ms_only = 1;
  int claimed = fmb_resume(text, 1);
  g_fmb_ms_only = 0;
  return claimed;
}

static int fmb_run(FolClause **cls, int ncl, const char *text) {
  return fmb_run_ex(cls, ncl, text, 0, (FmbOptions){.start_n = 1u});
}

// Input whose models a claim refuses whatever they are: arithmetic (TFA),
// polymorphic (TF1), higher-order (THF), or native sort-indexed equality.
// Monotyped TF0/TX0 under tag erasure is equisatisfiable (docs/ATP/typed_first_order.md).
static int fmb_input_refused(void) {
  return g_cli_tfa || g_cli_tf1 || g_cli_thf || g_te_native_neq != 0;
}

#ifdef THVM_TPTP_PORTFOLIO
#include "fmb_algebra.c"
#include "fmb_lattice.c"
#include "fmb_action.c"
#include "fmb_quasigroup.c"
#endif

// A problem past the label range (tp_fof_load) is still decided when
// every record is true once every atom is: fof and cnf records with no
// negation, no equality and no $-symbol, none a conjecture.  Their
// formulas build atoms with conjunction, disjunction and quantifiers,
// which keep truth, so any domain and any reading of the function
// symbols make a model with every predicate true.  The MeSH and SUMO fact
// bases of MED011+1 and NLP263+1 (0.6 and 1 million ground facts over 0.3
// and 0.4 million names) are of that shape, past the 0.15 million labels
// a symbol may take.  1 when the text is.
static int fmb_positive_text(const char *text) {
  static const char *roles[] = { "axiom", "hypothesis", "definition", "assumption", "lemma",
                                 "theorem", "corollary", "negated_conjecture", "plain", NULL };
  const char *p = text;
  int nrec = 0;
  for (;;) {
    while (isspace((unsigned char)*p) || *p == '%' || (*p == '/' && p[1] == '*')) {
      if (*p == '%') {
        while (*p != '\0' && *p != '\n') {
          p++;
        }
      } else if (*p == '/') {
        const char *e = strstr(p + 2, "*/");
        if (e == NULL) {
          return 0;
        }
        p = e + 2;
      } else {
        p++;
      }
    }
    if (*p == '\0') {
      return nrec > 0;
    }
    if (!((p[0] == 'f' && p[1] == 'o' && p[2] == 'f') || (p[0] == 'c' && p[1] == 'n' && p[2] == 'f'))) {
      return 0;
    }
    p += 3;
    while (isspace((unsigned char)*p)) {
      p++;
    }
    if (*p != '(') {
      return 0;
    }
    p++;
    int depth = 1, field = 0;
    const char *role = NULL;
    size_t rlen = 0u;
    while (depth > 0) {
      char c = *p;
      if (c == '\0') {
        return 0;
      }
      if (c == '%') {
        while (*p != '\0' && *p != '\n') {
          p++;
        }
        continue;
      }
      if (c == '/' && p[1] == '*') {
        const char *e = strstr(p + 2, "*/");
        if (e == NULL) {
          return 0;
        }
        p = e + 2;
        continue;
      }
      if (c == '\'' || c == '"') {
        p++;
        while (*p != '\0' && *p != c) {
          if (*p == '\\' && p[1] != '\0') {
            p++;
          }
          p++;
        }
        if (*p == '\0') {
          return 0;
        }
        p++;
        continue;
      }
      if (c == '(' || c == '[') {
        depth++;
      } else if (c == ')' || c == ']') {
        depth--;
      } else if (c == ',' && depth == 1) {
        field++;
      } else if (field == 1 && depth == 1 && (isalnum((unsigned char)c) || c == '_')) {
        if (role != NULL && role + rlen != p) {
          return 0;
        }
        if (role == NULL) {
          role = p;
        }
        rlen++;
      } else if (field == 2 && (c == '~' || c == '=' || c == '$')) {
        return 0;
      }
      p++;
    }
    int ok = 0;
    for (int k = 0; roles[k] != NULL && !ok; k++) {
      ok = role != NULL && strlen(roles[k]) == rlen && memcmp(role, roles[k], rlen) == 0;
    }
    while (isspace((unsigned char)*p)) {
      p++;
    }
    if (!ok || field < 2 || *p != '.') {
      return 0;
    }
    p++;
    nrec++;
  }
}

// The answer for a positive problem past the label range: 1, with the
// status printed and the process ended in the CLI, the flag set for the
// portfolio in process; 0 when the text is not positive.
static int fmb_positive_claim(const char *text) {
  if (fmb_input_refused() || g_cli_relevance_pruned || g_fof_split_child || !fmb_positive_text(text)) {
    return 0;
  }
  g_fmb_positive_sat = 1;
  if (g_embedded_active) {
    return 1;
  }
  if (g_cli_szs_wanted) {
    printf("%% SZS status Satisfiable for %s\n", g_cli_probpath);
  }
  fflush(stdout);
  fprintf(stderr, "FindProof: past the label range, every record is true when every atom is\n");
  exit(0);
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
