// A CDCL (conflict-driven clause learning) SAT solver after MiniSat
// (Een and Sorensson, "An Extensible SAT-solver", SAT 2003) with
// Glucose's literal block distance (Audemard and Simon, IJCAI 2009):
// two watched literals with blocking literals, first-UIP learning with
// recursive clause minimization, VSIDS over a binary heap, phase
// saving, Luby restarts and a learnt-clause database cleanup by LBD
// and activity.  It solves under assumptions, and clauses may be added
// between solves, so one instance grows across the finite model
// builder's domain sizes (tools/atp_cli/fmb.c).
//
// A literal is 2 * var + 1 when negative.  Clauses live in one u32
// arena: a header word (size, learnt and deleted bits), the LBD, the
// activity (float bits), then the literals, then its id when the solver
// keeps a log; a clause is its offset.
// A reason clause keeps its implied literal at position 0.

#define CDCL_NONE     0xFFFFFFFFu
#define CDCL_HDR      3u
#define CDCL_LEARNT   0x80000000u
#define CDCL_DELETED  0x40000000u
#define CDCL_SIZE     0x3FFFFFFFu

typedef u32 CdclLit;

typedef struct {
  u32     cref;
  CdclLit blocker;
} CdclWatch;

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
  u32         *level, *reason;
  u8          *phase;          // saved value
  u8          *seen;
  double      *act;
  double       var_inc, cla_inc;
  u32         *heap;           // VSIDS order, max activity first
  i32         *heap_pos;
  u32          heap_n;
  CdclLit     *trail;
  u32         *trail_lim;
  u32          trail_n, nlevels, qhead;
  CdclLit     *learnt;         // analyze scratch
  u32          learnt_n, learnt_cap;
  CdclLit     *stack, *toclear;
  u32          stack_n, toclear_n, stack_cap, toclear_cap;
  u32         *lbd_stamp;      // by level
  u32          lbd_epoch;
  u8           ok;             // 0: unsatisfiable without assumptions
  u8           oom;
  u8           chrono;         // chronological backtracking past CDCL_CHRONO_LEVELS
  u8           reuse;          // reuse a decision prefix on Luby restarts
  u64          conflicts, decisions, propagations, chronos;
  u64          restarts, reuse_hits, reuse_levels, reuse_capped;
  double       max_learnts;
  int        (*poll)(void *);  // nonzero stops the search (unknown)
  void        *poll_arg;
  void       (*learn)(void *, const CdclLit *, u32);  // each learnt clause, as learnt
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
  signed char a = s->assign[l >> 1];
  return (a < 0) ? -1 : (a ^ (int)(l & 1u));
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

fn float cdcl_cact(const Cdcl *s, u32 c) {
  float f;
  memcpy(&f, &s->mem[c + 2u], sizeof f);
  return f;
}

fn void cdcl_set_cact(Cdcl *s, u32 c, float f) {
  memcpy(&s->mem[c + 2u], &f, sizeof f);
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
  s->cla_inc = 1.0;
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
  free(s->assign); free(s->level); free(s->reason); free(s->phase);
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

static void cdcl_bump_clause(Cdcl *s, u32 c) {
  float a = cdcl_cact(s, c) + (float)s->cla_inc;
  cdcl_set_cact(s, c, a);
  if (a > 1e20f) {
    for (u32 i = 0; i < s->nlrn; i++) {
      cdcl_set_cact(s, s->lrn[i], cdcl_cact(s, s->lrn[i]) * 1e-20f);
    }
    s->cla_inc *= 1e-20;
  }
}

// --- variables and clauses -----------------------------------------------

// A fresh variable (its index), or CDCL_NONE when memory runs out.
static u32 cdcl_new_var(Cdcl *s) {
  if (s->nvars == s->vcap) {
    u32 ncap = (s->vcap == 0u) ? 1024u : 2u * s->vcap;
    if (ncap < s->vcap) {
      s->oom = 1;
      return CDCL_NONE;
    }
    CdclWatches *nw = (CdclWatches *)realloc(s->watches, 2u * (size_t)ncap * sizeof(CdclWatches));
    if (nw == NULL) {
      s->oom = 1;
      return CDCL_NONE;
    }
    memset(nw + 2u * s->vcap, 0, 2u * (size_t)(ncap - s->vcap) * sizeof(CdclWatches));
    s->watches = nw;
    void *a[11];
    a[0] = realloc(s->assign, ncap);
    a[1] = realloc(s->level, ncap * sizeof(u32));
    a[2] = realloc(s->reason, ncap * sizeof(u32));
    a[3] = realloc(s->phase, ncap);
    a[4] = realloc(s->seen, ncap);
    a[5] = realloc(s->act, ncap * sizeof(double));
    a[6] = realloc(s->heap, ncap * sizeof(u32));
    a[7] = realloc(s->heap_pos, ncap * sizeof(i32));
    a[8] = realloc(s->trail, ncap * sizeof(CdclLit));
    a[9] = realloc(s->trail_lim, (ncap + 1u) * sizeof(u32));
    a[10] = realloc(s->lbd_stamp, (ncap + 1u) * sizeof(u32));
    int bad = 0;
    for (int i = 0; i < 11; i++) {
      if (a[i] == NULL) {
        bad = 1;
      }
    }
    if (a[0] != NULL) { s->assign = (signed char *)a[0]; }
    if (a[1] != NULL) { s->level = (u32 *)a[1]; }
    if (a[2] != NULL) { s->reason = (u32 *)a[2]; }
    if (a[3] != NULL) { s->phase = (u8 *)a[3]; }
    if (a[4] != NULL) { s->seen = (u8 *)a[4]; }
    if (a[5] != NULL) { s->act = (double *)a[5]; }
    if (a[6] != NULL) { s->heap = (u32 *)a[6]; }
    if (a[7] != NULL) { s->heap_pos = (i32 *)a[7]; }
    if (a[8] != NULL) { s->trail = (CdclLit *)a[8]; }
    if (a[9] != NULL) { s->trail_lim = (u32 *)a[9]; }
    if (a[10] != NULL) {
      s->lbd_stamp = (u32 *)a[10];
      memset(s->lbd_stamp + s->vcap, 0, (size_t)(ncap + 1u - s->vcap) * sizeof(u32));
    }
    if (s->log != NULL) {
      u32 *unit  = (u32 *)realloc(s->log->unit, ncap * sizeof(u32));
      u8  *cited = (u8 *)realloc(s->log->cited, ncap);
      s->log->unit  = (unit != NULL) ? unit : s->log->unit;
      s->log->cited = (cited != NULL) ? cited : s->log->cited;
      bad |= unit == NULL || cited == NULL;
    }
    if (bad) {
      s->oom = 1;
      return CDCL_NONE;
    }
    s->vcap = ncap;
  }
  u32 v = s->nvars++;
  s->assign[v] = -1;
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
  return cdcl_watch(s, l[0] ^ 1u, c, l[1]) && cdcl_watch(s, l[1] ^ 1u, c, l[0]);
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
  s->mem[c + 2u] = 0u;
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
    s->phase[v] = (u8)s->assign[v];
    s->assign[v] = -1;
    s->reason[v] = CDCL_NONE;
    cdcl_heap_insert(s, v);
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
// at qhead, while cdcl_cancel rewinds an interrupted assumption.
static int cdcl_propagate_until(Cdcl *s, u64 *work, u32 *conflict) {
  *conflict = CDCL_NONE;
  while (s->qhead < s->trail_n) {
    CdclLit p = s->trail[s->qhead++];
    CdclLit falsel = p ^ 1u;
    CdclWatches *ws = &s->watches[p];
    CdclWatch *i = ws->w, *j = ws->w, *end = ws->w + ws->n;
    s->propagations++;
    if (work != NULL) {
      *work += 1ull + ws->n;
    }
    while (i != end) {
      CdclLit blocker = i->blocker;
      if (cdcl_val(s, blocker) == 1) {
        *j++ = *i++;
        continue;
      }
      u32 c = i->cref;
      u32 hdr = s->mem[c];
      if (hdr & CDCL_DELETED) {
        i++;
        continue;
      }
      CdclLit *l = cdcl_clits(s, c);
      if (l[0] == falsel) {
        l[0] = l[1];
        l[1] = falsel;
      }
      i++;
      CdclLit first = l[0];
      CdclWatch w = { c, first };
      if (first != blocker && cdcl_val(s, first) == 1) {
        *j++ = w;
        continue;
      }
      u32 n = hdr & CDCL_SIZE;
      int moved = 0;
      for (u32 k = 2; k < n; k++) {
        if (cdcl_val(s, l[k]) != 0) {
          l[1] = l[k];
          l[k] = falsel;
          // l[1] is neither p nor its negation: another list, so the
          // pointers into this one stay valid.
          if (!cdcl_watch(s, l[1] ^ 1u, c, first)) {
            while (i != end) {
              *j++ = *i++;
            }
            ws->n = (u32)(j - ws->w);
            return 0;
          }
          moved = 1;
          break;
        }
      }
      if (moved) {
        continue;
      }
      *j++ = w;
      if (cdcl_val(s, first) == 0) {
        *conflict = c;
        s->qhead = s->trail_n;
        while (i != end) {
          *j++ = *i++;
        }
      } else {
        cdcl_assign(s, first, c, cdcl_implied_level(s, c));
      }
    }
    ws->n = (u32)(j - ws->w);
    if (*conflict != CDCL_NONE) {
      break;
    }
    if (work != NULL && *work >= 65536u) {
      *work = 0u;
      if (s->poll(s->poll_arg)) {
        return 0;
      }
    }
  }
  return 1;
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
