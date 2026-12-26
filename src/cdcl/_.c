// A CDCL (conflict-driven clause learning) SAT solver after MiniSat
// (Een and Sorensson, "An Extensible SAT-solver", SAT 2003) with
// Glucose's literal block distance (Audemard and Simon, IJCAI 2009):
// two watched literals with blocking literals, first-UIP learning with
// recursive clause minimization, VSIDS over a binary heap, phase
// saving and Luby restarts.  A solve that lasts goes on as in Kissat and
// CaDiCaL (Biere et al., CAV 2024): binary clauses kept in the watch
// lists, a learnt-clause cleanup by LBD tiers and recent use, and two
// modes taking turns (src/cdcl/solve.c).  It solves under assumptions,
// and clauses may be added between solves, so one instance grows across
// the finite model builder's domain sizes (tools/atp_cli/fmb.c).
//
// A literal is 2 * var + 1 when negative.  Clauses live in one u32
// arena: a header word (size, learnt and deleted bits), the LBD with the
// count of its recent uses, the position of the last replacement watch,
// then the literals, then its id when the solver keeps a log; a clause is
// its offset.
// A reason clause keeps its implied literal at position 0, a binary one
// once cdcl_reason has read it.

#define CDCL_NONE     0xFFFFFFFFu
#define CDCL_HDR      3u
#define CDCL_LEARNT   0x80000000u
#define CDCL_DELETED  0x40000000u
#define CDCL_LEFT     0x20000000u   // not yet tried by cdcl_vivify
#define CDCL_SIZE     0x1FFFFFFFu
#define CDCL_BIN      0x80000000u   // in a blocker: the clause is binary
#define CDCL_GLUE     0x07FFFFFFu   // the LBD in its word, under the uses
#define CDCL_USED_MAX 31u

typedef u32 CdclLit;

typedef struct {
  u32     cref;
  CdclLit blocker;
} CdclWatch;

typedef struct {
  u64 rank;
  u32 x;
} CdclRank;

// An exponential moving average, corrected for its start (Kissat's
// smooth.c).
typedef struct {
  double value, biased, alpha, exp;
} CdclMean;

// The search of a solve: MiniSat's to begin with, then two modes in turns.
enum { CDCL_FIRST = 0, CDCL_FOCUSED, CDCL_STABLE };

#define CDCL_FIRST_CONFLICTS 1000u   // of a solve before the modes
#define CDCL_USAGE           128u    // LBDs counted apart

typedef struct {
  CdclWatch *w;
  u32        n, cap;
} CdclWatches;

// What every clause was derived from, for cdcl_core (src/cdcl/core.c). A
// clause's id is its number in the order the solver took it, problem and
// learnt clauses alike; its antecedents are clause ids, and CDCL_ROOT | v
// for the root assignment of v. Not for chronological backtracking.
#define CDCL_ROOT     0x80000000u
#define CDCL_LOG_MAX  (1u << 26)

typedef struct {
  u32 *ante;
  u32  n, cap;
  u32 *end;                    // by id: the end of its antecedents
  u32  nid, end_cap;
  u32 *unit;                   // by variable: the unit clause that fixed it
  u8  *cited;                  // by variable: a root the open clause cites
  u32  empty;                  // the id of the empty clause
  u8   lost;                   // past CDCL_LOG_MAX or out of memory
} CdclLog;

typedef struct CdclS {
  u32          nvars, vcap;
  u32         *mem;            // clause arena
  u64          mem_n, mem_cap, mem_wasted, mem_limit;
  u32         *orig;           // problem clauses
  u32          norig, orig_cap;
  u32         *lrn;            // learnt clauses
  u32          nlrn, lrn_cap;
  CdclWatches *watches;        // by literal: clauses watching its negation
  signed char *assign;         // by var: -1 unassigned, 0 false, 1 true
  signed char *val;            // the same by literal
  u32         *level, *reason;
  u8          *phase;          // saved value
  u8          *seen;
  double      *act;
  double       var_inc;
  u32         *heap;           // VSIDS order, max activity first
  i32         *heap_pos;
  u32          heap_n;
  u32         *older, *newer;  // the variables as last bumped, a list
  u64         *stamp;          // by var: when it was
  u64          stamps;
  u32          oldest, newest;
  u32          pick;           // no unassigned variable is newer
  CdclLit     *trail;
  u32         *trail_lim;
  u32          trail_n, nlevels, qhead;
  CdclLit     *learnt;         // analyze scratch
  u32          learnt_n, learnt_cap;
  CdclLit     *stack, *toclear;
  u32          stack_n, toclear_n, stack_cap, toclear_cap;
  CdclLit     *block;          // cdcl_shrink's: the literals of one level
  u32          block_n, block_cap;
  u32         *ana;            // the variables of the analysis, to bump
  u32          ana_n, ana_cap;
  CdclRank    *rank;           // sorting scratch
  u32          rank_cap;
  u32         *lbd_stamp;      // by level
  u32          lbd_epoch;
  u8           ok;             // 0: unsatisfiable without assumptions
  u8           oom;
  u8           chrono;         // chronological backtracking past CDCL_CHRONO_LEVELS
  u8           reuse;          // reuse a decision prefix on Luby restarts
  u64          conflicts, decisions, propagations, chronos;
  u64          restarts, reuse_hits, reuse_levels, reuse_capped;
  double       max_learnts;
  u32          first;          // CDCL_FIRST_CONFLICTS
  u8           mode;
  u32          switches;       // of the mode, in this solve
  u64          ticks;          // cache lines the propagation read, about
  u64          mode_at, mode_ticks;  // the mode's end and its start
  u64          restart_at, reduce_at, rephase_at;
  u64          reductions, rephased, decided;
  u64          luby_u, luby_v; // the stable mode's restarts
  u64          probe_at, probes;
  u64          vivify_ticks, vivify_tried, vivified, subsumed;
  u64          walk_at, walks, walked;  // walked: those that found better values
  u64          shrunk;         // literals cdcl_shrink took out
  u64          merged;         // variables, by cdcl_congruence
  u64          factored;       // variables cdcl_factor added
  u32          ignore;         // the clause propagation leaves out, CDCL_NONE
  u8           probing;        // values are not saved
  CdclMean     fast, slow;     // LBDs in the focused mode
  CdclMean     rate[2];        // decisions to a conflict, focused and not
  u32          delay, delayed; // conflicts without bumping reasons
  u64          usage[2][CDCL_USAGE];  // uses of learnt clauses by LBD
  u32          tier1, tier2;
  signed char *target, *best;  // by var: the longest trails' values, -1 none
  u32          target_n, best_n;
  int        (*poll)(void *);  // nonzero stops the search (unknown)
  void        *poll_arg;
  void       (*learn)(void *, const CdclLit *, u32);  // each learnt or shortened clause, as made
  void        *learn_arg;
  signed char *model;          // by var, after a satisfiable solve
  CdclLog     *log;            // NULL: none kept
  CdclLit     *final;          // after an unsatisfiable solve under
  u32          final_n, final_cap;  // assumptions: the failed ones
} Cdcl;

fn u32 cdcl_var(CdclLit l) {
  return l >> 1;
}

fn CdclLit cdcl_lit(u32 v, int neg) {
  return 2u * v + (neg ? 1u : 0u);
}

fn int cdcl_val(const Cdcl *s, CdclLit l) {
  return s->val[l];
}

fn u32 *cdcl_clause(const Cdcl *s, u32 c) {
  return s->mem + c;
}

fn u32 cdcl_csize(const Cdcl *s, u32 c) {
  return s->mem[c] & CDCL_SIZE;
}

fn CdclLit *cdcl_clits(const Cdcl *s, u32 c) {
  return s->mem + c + CDCL_HDR;
}

// The words clause c takes in the arena.
fn u32 cdcl_words(const Cdcl *s, u32 c) {
  return CDCL_HDR + cdcl_csize(s, c) + (s->log != NULL);
}

fn u32 cdcl_glue(const Cdcl *s, u32 c) {
  return s->mem[c + 1u] & CDCL_GLUE;
}

fn u32 cdcl_used(const Cdcl *s, u32 c) {
  return s->mem[c + 1u] / (CDCL_GLUE + 1u);
}

fn void cdcl_set_glue(Cdcl *s, u32 c, u32 glue, u32 used) {
  s->mem[c + 1u] = used * (CDCL_GLUE + 1u) + (glue < CDCL_GLUE ? glue : CDCL_GLUE);
}

// Grow *p (elements of size sz) to hold need entries; 0 on failure.
static int cdcl_grow(void **p, u32 *cap, u64 need, size_t sz) {
  if (need <= *cap) {
    return 1;
  }
  u64 ncap = (*cap == 0u) ? 16u : *cap;
  while (ncap < need) {
    ncap *= 2u;
  }
  if (ncap > 0xFFFFFFFFull) {
    return 0;
  }
  void *np = realloc(*p, (size_t)ncap * sz);
  if (np == NULL) {
    return 0;
  }
  *p = np;
  *cap = (u32)ncap;
  return 1;
}

// --- the log --------------------------------------------------------------

// Keep a log from here on: for a solver without clauses or variables.
static int cdcl_log_open(Cdcl *s) {
  s->log = (CdclLog *)calloc(1, sizeof(CdclLog));
  if (s->log == NULL) {
    return 0;
  }
  s->log->empty = CDCL_NONE;
  return 1;
}

static void cdcl_log_free(Cdcl *s) {
  if (s->log != NULL) {
    free(s->log->ante);
    free(s->log->end);
    free(s->log->unit);
    free(s->log->cited);
    free(s->log);
    s->log = NULL;
  }
}

static void cdcl_log_cite(CdclLog *g, u32 x) {
  if (g->lost) {
    return;
  }
  if (x & CDCL_ROOT) {
    if (g->cited[x & ~CDCL_ROOT]) {
      return;
    }
    g->cited[x & ~CDCL_ROOT] = 1u;
  }
  if (g->n >= CDCL_LOG_MAX || !cdcl_grow((void **)&g->ante, &g->cap, (u64)g->n + 1u, sizeof(u32))) {
    g->lost = 1u;
    return;
  }
  g->ante[g->n++] = x;
}

// Take back the citations of the open clause from the n-th on.
static void cdcl_log_cut(CdclLog *g, u32 n) {
  for (u32 i = n; i < g->n; i++) {
    if (g->ante[i] & CDCL_ROOT) {
      g->cited[g->ante[i] & ~CDCL_ROOT] = 0u;
    }
  }
  g->n = (n < g->n) ? n : g->n;
}

// The open clause cites clause c and the roots of its literals at level 0.
static void cdcl_log_use(Cdcl *s, u32 c) {
  u32 n = cdcl_csize(s, c);
  const CdclLit *l = cdcl_clits(s, c);
  cdcl_log_cite(s->log, l[n]);
  for (u32 i = 0; i < n; i++) {
    u32 v = cdcl_var(l[i]);
    if (s->level[v] == 0u && s->assign[v] >= 0) {
      cdcl_log_cite(s->log, CDCL_ROOT | v);
    }
  }
}

// Close the open clause: its id.
static u32 cdcl_log_close(CdclLog *g) {
  if (!g->lost) {
    u32 n = g->n;
    cdcl_log_cut(g, g->nid > 0u ? g->end[g->nid - 1u] : 0u);
    g->n = n;
  }
  if (g->lost || g->nid >= CDCL_ROOT ||
      !cdcl_grow((void **)&g->end, &g->end_cap, (u64)g->nid + 1u, sizeof(u32))) {
    g->lost = 1u;
    return 0u;
  }
  g->end[g->nid] = g->n;
  return g->nid++;
}

static Cdcl *cdcl_new(void) {
  Cdcl *s = (Cdcl *)calloc(1, sizeof(Cdcl));
  if (s == NULL) {
    return NULL;
  }
  s->ok = 1;
  s->var_inc = 1.0;
  s->oldest = s->newest = s->pick = CDCL_NONE;
  s->first = CDCL_FIRST_CONFLICTS;
  s->ignore = CDCL_NONE;
  s->tier1 = 2u;
  s->tier2 = 6u;
  s->max_learnts = 20000.0;
  s->mem_limit = (u64)1 << 31;
  return s;
}

static void cdcl_free(Cdcl *s) {
  if (s == NULL) {
    return;
  }
  for (u32 i = 0; i < 2u * s->vcap; i++) {
    free(s->watches[i].w);
  }
  cdcl_log_free(s);
  free(s->watches);
  free(s->mem); free(s->orig); free(s->lrn);
  free(s->assign); free(s->val); free(s->level); free(s->reason); free(s->phase);
  free(s->older); free(s->newer); free(s->stamp); free(s->ana); free(s->rank); free(s->block);
  free(s->target); free(s->best);
  free(s->seen); free(s->act); free(s->heap); free(s->heap_pos);
  free(s->trail); free(s->trail_lim); free(s->learnt); free(s->stack);
  free(s->toclear); free(s->lbd_stamp); free(s->model); free(s->final);
  free(s);
}

// --- VSIDS heap ----------------------------------------------------------

static void cdcl_heap_up(Cdcl *s, u32 i) {
  u32 v = s->heap[i];
  while (i > 0u) {
    u32 p = (i - 1u) >> 1;
    if (s->act[s->heap[p]] >= s->act[v]) {
      break;
    }
    s->heap[i] = s->heap[p];
    s->heap_pos[s->heap[i]] = (i32)i;
    i = p;
  }
  s->heap[i] = v;
  s->heap_pos[v] = (i32)i;
}

static void cdcl_heap_down(Cdcl *s, u32 i) {
  u32 v = s->heap[i];
  for (;;) {
    u32 c = 2u * i + 1u;
    if (c >= s->heap_n) {
      break;
    }
    if (c + 1u < s->heap_n && s->act[s->heap[c + 1u]] > s->act[s->heap[c]]) {
      c++;
    }
    if (s->act[s->heap[c]] <= s->act[v]) {
      break;
    }
    s->heap[i] = s->heap[c];
    s->heap_pos[s->heap[i]] = (i32)i;
    i = c;
  }
  s->heap[i] = v;
  s->heap_pos[v] = (i32)i;
}

static void cdcl_heap_insert(Cdcl *s, u32 v) {
  if (s->heap_pos[v] >= 0) {
    return;
  }
  s->heap[s->heap_n] = v;
  s->heap_pos[v] = (i32)s->heap_n;
  s->heap_n++;
  cdcl_heap_up(s, s->heap_n - 1u);
}

static u32 cdcl_heap_pop(Cdcl *s) {
  u32 v = s->heap[0];
  s->heap_pos[v] = -1;
  s->heap_n--;
  if (s->heap_n > 0u) {
    s->heap[0] = s->heap[s->heap_n];
    s->heap_pos[s->heap[0]] = 0;
    cdcl_heap_down(s, 0u);
  }
  return v;
}

static void cdcl_bump_var(Cdcl *s, u32 v) {
  s->act[v] += s->var_inc;
  if (s->act[v] > 1e100) {
    for (u32 i = 0; i < s->nvars; i++) {
      s->act[i] *= 1e-100;
    }
    s->var_inc *= 1e-100;
  }
  if (s->heap_pos[v] >= 0) {
    cdcl_heap_up(s, (u32)s->heap_pos[v]);
  }
}

// --- the variables as last bumped -----------------------------------------

static void cdcl_queue_append(Cdcl *s, u32 v) {
  s->older[v] = s->newest;
  s->newer[v] = CDCL_NONE;
  if (s->newest == CDCL_NONE) {
    s->oldest = v;
  } else {
    s->newer[s->newest] = v;
  }
  s->newest = v;
  s->stamp[v] = ++s->stamps;
}

static void cdcl_queue_front(Cdcl *s, u32 v) {
  if (s->newest == v) {
    return;
  }
  u32 o = s->older[v], n = s->newer[v];
  if (o == CDCL_NONE) {
    s->oldest = n;
  } else {
    s->newer[o] = n;
  }
  s->older[n] = o;
  if (s->pick == v && s->assign[v] >= 0) {
    s->pick = (o != CDCL_NONE) ? o : n;
  }
  cdcl_queue_append(s, v);
  if (s->assign[v] < 0) {
    s->pick = v;
  }
}

// --- variables and clauses -----------------------------------------------

// *p, an array, to a size of bytes; 0 on failure, with the array as it was.
static int cdcl_widen(void *p, size_t bytes) {
  void *old;
  memcpy(&old, p, sizeof old);
  void *grown = realloc(old, bytes);
  if (grown == NULL) {
    return 0;
  }
  memcpy(p, &grown, sizeof grown);
  return 1;
}

// A fresh variable (its index), or CDCL_NONE when memory runs out.
static u32 cdcl_new_var(Cdcl *s) {
  if (s->nvars == s->vcap) {
    u32 ncap = (s->vcap == 0u) ? 1024u : 2u * s->vcap;
    size_t n = ncap;
    if (ncap < s->vcap || !cdcl_widen(&s->watches, 2u * n * sizeof(CdclWatches))) {
      s->oom = 1;
      return CDCL_NONE;
    }
    memset(s->watches + 2u * s->vcap, 0, 2u * (n - s->vcap) * sizeof(CdclWatches));
    int ok = cdcl_widen(&s->assign, n) && cdcl_widen(&s->val, 2u * n) &&
             cdcl_widen(&s->level, n * sizeof(u32)) && cdcl_widen(&s->reason, n * sizeof(u32)) &&
             cdcl_widen(&s->phase, n) && cdcl_widen(&s->seen, n) &&
             cdcl_widen(&s->act, n * sizeof(double)) &&
             cdcl_widen(&s->heap, n * sizeof(u32)) && cdcl_widen(&s->heap_pos, n * sizeof(i32)) &&
             cdcl_widen(&s->older, n * sizeof(u32)) && cdcl_widen(&s->newer, n * sizeof(u32)) &&
             cdcl_widen(&s->stamp, n * sizeof(u64)) &&
             cdcl_widen(&s->target, n) && cdcl_widen(&s->best, n) &&
             cdcl_widen(&s->trail, n * sizeof(CdclLit)) &&
             cdcl_widen(&s->trail_lim, (n + 1u) * sizeof(u32)) &&
             cdcl_widen(&s->lbd_stamp, (n + 1u) * sizeof(u32)) &&
             (s->log == NULL || (cdcl_widen(&s->log->unit, n * sizeof(u32)) &&
                                 cdcl_widen(&s->log->cited, n)));
    if (!ok) {
      s->oom = 1;
      return CDCL_NONE;
    }
    memset(s->lbd_stamp + s->vcap, 0, (n + 1u - s->vcap) * sizeof(u32));
    s->vcap = ncap;
  }
  u32 v = s->nvars++;
  s->assign[v] = -1;
  s->val[2u * v] = s->val[2u * v + 1u] = -1;
  s->target[v] = s->best[v] = -1;
  s->level[v] = 0u;
  s->reason[v] = CDCL_NONE;
  s->phase[v] = 0u;
  s->seen[v] = 0u;
  s->act[v] = 0.0;
  s->heap_pos[v] = -1;
  if (s->log != NULL) {
    s->log->unit[v]  = CDCL_NONE;
    s->log->cited[v] = 0u;
  }
  cdcl_heap_insert(s, v);
  cdcl_queue_append(s, v);
  s->pick = v;
  return v;
}

static int cdcl_watch(Cdcl *s, CdclLit l, u32 c, CdclLit blocker) {
  CdclWatches *ws = &s->watches[l];
  if (!cdcl_grow((void **)&ws->w, &ws->cap, (u64)ws->n + 1u, sizeof(CdclWatch))) {
    s->oom = 1;
    return 0;
  }
  ws->w[ws->n++] = (CdclWatch){ c, blocker };
  return 1;
}

static int cdcl_attach(Cdcl *s, u32 c) {
  CdclLit *l = cdcl_clits(s, c);
  u32 bin = (cdcl_csize(s, c) == 2u) ? CDCL_BIN : 0u;
  return cdcl_watch(s, l[0] ^ 1u, c, l[1] | bin) && cdcl_watch(s, l[1] ^ 1u, c, l[0] | bin);
}

// A new clause in the arena (n >= 2 literals), unattached. It closes the
// log's open clause.
static u32 cdcl_alloc(Cdcl *s, const CdclLit *lits, u32 n, int learnt) {
  u64 need = s->mem_n + CDCL_HDR + n + (s->log != NULL);
  if (need > s->mem_limit) {
    s->oom = 1;
    return CDCL_NONE;
  }
  if (need > s->mem_cap) {
    u64 ncap = (s->mem_cap == 0u) ? 65536u : s->mem_cap;
    while (ncap < need) {
      ncap *= 2u;
    }
    u32 *nm = (u32 *)realloc(s->mem, (size_t)ncap * sizeof(u32));
    if (nm == NULL) {
      s->oom = 1;
      return CDCL_NONE;
    }
    s->mem = nm;
    s->mem_cap = ncap;
  }
  u32 c = (u32)s->mem_n;
  s->mem[c] = n | (learnt ? CDCL_LEARNT : 0u);
  s->mem[c + 1u] = 0u;
  s->mem[c + 2u] = 2u;
  memcpy(s->mem + c + CDCL_HDR, lits, n * sizeof(CdclLit));
  if (s->log != NULL) {
    s->mem[c + CDCL_HDR + n] = cdcl_log_close(s->log);
  }
  s->mem_n = need;
  return c;
}

static void cdcl_assign(Cdcl *s, CdclLit l, u32 from, u32 lvl) {
  u32 v = cdcl_var(l);
  s->assign[v] = (signed char)((l & 1u) ^ 1u);
  s->val[l] = 1;
  s->val[l ^ 1u] = 0;
  s->level[v] = lvl;
  s->reason[v] = from;
  s->trail[s->trail_n++] = l;
}

static void cdcl_enqueue(Cdcl *s, CdclLit l, u32 from) {
  cdcl_assign(s, l, from, s->nlevels);
}

// The level an implication by clause c (implied literal first) takes: its
// other literals' highest, which under chronological backtracking may be
// below the current level (Nadel and Ryvchin, SAT 2018).
static u32 cdcl_implied_level(const Cdcl *s, u32 c) {
  if (!s->chrono) {
    return s->nlevels;
  }
  u32 n = cdcl_csize(s, c), lvl = 0u;
  const CdclLit *l = cdcl_clits(s, c);
  for (u32 k = 1; k < n; k++) {
    u32 x = s->level[cdcl_var(l[k])];
    lvl = (x > lvl) ? x : lvl;
  }
  return lvl;
}

// Undo the levels above lvl, latest assignment first (the order the
// decision heap's ties follow).  Under chronological backtracking a
// literal assigned at or below lvl may sit above the level's start on the
// trail: it stays assigned and moves down, and propagation resumes from
// there (CaDiCaL's backtrack.cpp).
static void cdcl_cancel(Cdcl *s, u32 lvl) {
  if (s->nlevels <= lvl) {
    return;
  }
  u32 kept = 0u;
  for (u32 i = s->trail_n; i-- > s->trail_lim[lvl];) {
    u32 v = cdcl_var(s->trail[i]);
    if (s->chrono && s->level[v] <= lvl) {
      kept++;
      continue;
    }
    if (!s->probing) {
      s->phase[v] = (u8)s->assign[v];
    }
    s->assign[v] = -1;
    s->val[2u * v] = s->val[2u * v + 1u] = -1;
    s->reason[v] = CDCL_NONE;
    if (s->stamp[v] > s->stamp[s->pick]) {
      s->pick = v;
    }
    if (s->mode != CDCL_FOCUSED) {
      cdcl_heap_insert(s, v);
    }
  }
  u32 j = s->trail_lim[lvl];
  for (u32 i = j; kept > 0u && i < s->trail_n; i++) {
    CdclLit l = s->trail[i];
    if (s->assign[cdcl_var(l)] >= 0) {
      s->trail[j++] = l;
      kept--;
    }
  }
  s->trail_n = j;
  s->qhead = s->trail_lim[lvl];
  s->nlevels = lvl;
}

// Finish each watch list before polling. An interrupted root trail resumes
// at qhead, while cdcl_cancel rewinds an interrupted assumption. A binary
// clause is read off its watch; in a longer one the search for another
// watch starts where the last one ended (Gent, JAIR 2013), and a true
// literal found there becomes the blocker, the watch staying (CaDiCaL's
// propagate.cpp).
static int cdcl_propagate_until(Cdcl *s, u64 *work, u32 *conflict) {
  const signed char *val = s->val;
  const u32 ignore = s->ignore;
  u64 ticks = 0u;
  int go = 1;
  *conflict = CDCL_NONE;
  while (go && *conflict == CDCL_NONE && s->qhead < s->trail_n) {
    CdclLit p = s->trail[s->qhead++];
    CdclLit falsel = p ^ 1u;
    CdclWatches *ws = &s->watches[p];
    s->propagations++;
    ticks += 1u + ws->n / 8u;
    if (work != NULL) {
      *work += 1ull + ws->n;
    }
    if (ws->n == 0u) {
      continue;
    }
    CdclWatch *i = ws->w, *j = ws->w, *end = ws->w + ws->n;
    while (i != end) {
      CdclWatch w = *j++ = *i++;
      CdclLit blocker = w.blocker & ~CDCL_BIN;
      if (val[blocker] == 1) {
        continue;
      }
      if (w.blocker & CDCL_BIN) {
        if (val[blocker] == 0) {
          *conflict = w.cref;
          break;
        }
        cdcl_assign(s, blocker, w.cref, s->chrono ? s->level[cdcl_var(p)] : s->nlevels);
        continue;
      }
      if (w.cref == ignore) {
        continue;
      }
      u32 *m = s->mem + w.cref;
      ticks++;
      if (m[0] & CDCL_DELETED) {
        j--;
        continue;
      }
      CdclLit *l = m + CDCL_HDR;
      CdclLit first = l[0] ^ l[1] ^ falsel;
      if (val[first] == 1) {
        j[-1].blocker = first;
        continue;
      }
      u32 n = m[0] & CDCL_SIZE, from = m[2], k = from;
      while (k < n && val[l[k]] == 0) {
        k++;
      }
      if (k == n) {
        for (k = 2u; k < from && val[l[k]] == 0; k++) {
        }
        k = (k < from) ? k : n;
      }
      if (k < n) {
        CdclLit r = l[k];
        m[2] = k;
        if (val[r] == 1) {
          j[-1].blocker = r;
          continue;
        }
        // r is neither p nor its negation: another list, so the pointers
        // into this one stay valid.
        if (!cdcl_watch(s, r ^ 1u, w.cref, first)) {
          go = 0;
          break;
        }
        l[0] = first;
        l[1] = r;
        l[k] = falsel;
        j--;
        continue;
      }
      l[0] = first;
      l[1] = falsel;
      if (val[first] == 0) {
        *conflict = w.cref;
        break;
      }
      cdcl_assign(s, first, w.cref, cdcl_implied_level(s, w.cref));
    }
    if (i != j) {
      while (i != end) {
        *j++ = *i++;
      }
      ws->n = (u32)(j - ws->w);
    }
    if (*conflict != CDCL_NONE) {
      s->qhead = s->trail_n;
    } else if (work != NULL && *work >= 65536u) {
      *work = 0u;
      go = go && !s->poll(s->poll_arg);
    }
  }
  s->ticks += ticks;
  return go;
}

// Installing a clause between solves cannot suspend unit propagation.
static u32 cdcl_propagate(Cdcl *s) {
  u32 conflict;
  cdcl_propagate_until(s, NULL, &conflict);
  return conflict;
}

// Clause confl is false at the root: no model without assumptions.
static void cdcl_refuted(Cdcl *s, u32 confl) {
  s->ok = 0;
  if (s->log != NULL) {
    cdcl_log_use(s, confl);
    s->log->empty = cdcl_log_close(s->log);
  }
}

// Add a problem clause (any time no search is running).  0 when the
// clause set became unsatisfiable without assumptions or memory ran out.
static int cdcl_add_clause(Cdcl *s, const CdclLit *lits, u32 n) {
  if (!s->ok || s->oom) {
    return 0;
  }
  cdcl_cancel(s, 0u);
  if (!cdcl_grow((void **)&s->learnt, &s->learnt_cap, (u64)n + 1u, sizeof(CdclLit))) {
    s->oom = 1;
    return 0;
  }
  u32 m = 0;
  u32 cited = (s->log != NULL) ? s->log->n : 0u;
  for (u32 i = 0; i < n; i++) {
    CdclLit l = lits[i];
    int v = cdcl_val(s, l);
    if (v == 1) {
      if (s->log != NULL) {
        cdcl_log_cut(s->log, cited);
      }
      return 1;
    }
    if (v == 0) {
      if (s->log != NULL) {
        cdcl_log_cite(s->log, CDCL_ROOT | cdcl_var(l));
      }
      continue;
    }
    int dup = 0;
    for (u32 k = 0; k < m; k++) {
      if (s->learnt[k] == l) {
        dup = 1;
        break;
      }
      if (s->learnt[k] == (l ^ 1u)) {
        if (s->log != NULL) {
          cdcl_log_cut(s->log, cited);
        }
        return 1;
      }
    }
    if (!dup) {
      s->learnt[m++] = l;
    }
  }
  if (m == 0u) {
    if (s->log != NULL) {
      s->log->empty = cdcl_log_close(s->log);
    }
    s->ok = 0;
    return 0;
  }
  if (m == 1u) {
    if (s->log != NULL) {
      s->log->unit[cdcl_var(s->learnt[0])] = cdcl_log_close(s->log);
    }
    cdcl_enqueue(s, s->learnt[0], CDCL_NONE);
    u32 confl = cdcl_propagate(s);
    if (confl != CDCL_NONE) {
      cdcl_refuted(s, confl);
      return 0;
    }
    return 1;
  }
  u32 c = cdcl_alloc(s, s->learnt, m, 0);
  if (c == CDCL_NONE || !cdcl_grow((void **)&s->orig, &s->orig_cap, (u64)s->norig + 1u, sizeof(u32))) {
    s->oom = 1;
    return 0;
  }
  s->orig[s->norig++] = c;
  return cdcl_attach(s, c);
}
