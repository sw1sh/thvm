// A learned clause priority for a clausal lane (FofPpCfg.net), included by sat.c:
// a small net over 122 numbers about the clause, its symbols and the problem, trained
// to tell the clauses of a proof from the others the search selected
// (docs/ATP/clause_net.md).  Its value orders the weight queue; the lane's age queue
// and the rest of the search stay.
//
// A clause is scored once, when stored.  The inputs are scored again at the first
// selection, when the goal's symbols and the numbers of the problem are complete.

#include "pri_net.h"

enum { CNF_PF_OWN = 21, CNF_PF_NFEAT = CNF_PF_OWN + 6, CNF_PF_TOKS = 2048, CNF_PF_FAR = 99, CNF_PF_ROUNDS = 12 };
enum { PNET_M = 50, PNET_LITS = 64 };
enum { PNET_RAW = 122, PNET_V1 = 96, PNET_FAR = 30, PNET_LAYERS = 4, PNET_WIDE = 512, PNET_GLITS = 48, PNET_GTOKS = 2048 };

// The net: layers of n[l] to n[l + 1] units, relu between them; input j is number idx[j] of
// cnf_px_all.  A row of w is one input's.
typedef struct {
  u32    m, layers, n[PNET_LAYERS + 1];
  u32    idx[PNET_RAW];
  float *mean, *istd, *w[PNET_LAYERS], *b[PNET_LAYERS];
  float *mem;                     // all of the above
} CnfPfNet;

// What the later clauses ask about clause id, kept when it is gone.
typedef struct {
  float anc;                      // clauses its derivation has, counted with repetition
  float ganc, eqs, peak;          // of these the goal inputs, the equality steps, the largest weight
  u16   gdist, depth, nlits, kids; // steps from a goal input; steps from the inputs
  u8    known, put;                // put: counted among the stored
} CnfPxId;

enum { PX_IN = 1u, PX_GOAL = 2u, PX_IN_POS = 4u, PX_IN_NEG = 8u, PX_GOAL_POS = 16u, PX_GOAL_NEG = 32u };

// The clause symbol by symbol, the literals in order and each term before its arguments.
struct CnfPfTok {
  u32   sym;     // the symbol, or the variable's number
  u16   kind;    // 0 variable, 1 function or constant, 2 predicate, 3 equality
  u16   neg;     // in a negative literal
  u16   lit;     // its literal
  u16   depth;   // 0 for the head of an atom
  u16   arity;
  float freq;    // occurrences in the input clauses
  float goal;    // occurrences in the goal inputs
  float level;   // input clauses between it and a goal symbol, CNF_PF_FAR out of reach
};

typedef struct {
  u32 freq, goal, level;
} CnfPfSym;

struct CnfPf {
  u8        ready;
  CnfPfNet  net;
  CnfPfSym *sym;                    // by label, nsym of them
  u32       nsym;
  // Symbols (label + 1) and variables (id | 1 << 31) by open addressing: the clause
  // that last counted each, and whether it is a goal symbol.
  u32      *key, *stamp;
  u8       *goal;
  u32       cap, used, epoch;
  float     glob[4];                // inputs, the share of units, of equality, goal inputs
  u32      *own;                    // until ready, the lane's keys by clause id
  u32       nown;
  struct CnfPfTok tok[CNF_PF_TOKS];
  // For the numbers after the first 50.
  CnfPxId  *px;
  u32       npx, sel, stored;
  u32      *hkey, *hval, hcap, hused;   // hashes of terms and symbol pairs, of shapes: flags, counts
  struct CnfPfTok *gtok;                // the goal's literals, symbol by symbol
  u32       gn, glits, gat[PNET_GLITS + 1];
  u32      *pcount, npcount;            // by predicate label, twice: positive and negative input literals
  float     pglob[6];
  float     sel_w, put_w;               // the mean weight of the clauses selected, stored
};

typedef struct {
  u32 weight, var_occ, vars, syms, goal_syms;
} CnfPfWalk;

static u8 cnf_pf_grow(struct CnfPf *m) {
  u32  cap   = m->cap != 0u ? 2u * m->cap : 256u;
  u32 *key   = (u32 *)calloc(cap, sizeof(u32));
  u32 *stamp = (u32 *)calloc(cap, sizeof(u32));
  u8  *goal  = (u8 *)calloc(cap, 1u);
  if (key == NULL || stamp == NULL || goal == NULL) {
    free(key);
    free(stamp);
    free(goal);
    return 0u;
  }
  for (u32 i = 0u; i < m->cap; i++) {
    if (m->key[i] == 0u) {
      continue;
    }
    u32 j = (m->key[i] * 2654435761u) & (cap - 1u);
    while (key[j] != 0u) {
      j = (j + 1u) & (cap - 1u);
    }
    key[j]   = m->key[i];
    stamp[j] = m->stamp[i];
    goal[j]  = m->goal[i];
  }
  free(m->key);
  free(m->stamp);
  free(m->goal);
  m->key   = key;
  m->stamp = stamp;
  m->goal  = goal;
  m->cap   = cap;
  return 1u;
}

// The slot of `key`, inserted when new; ~0u when the table cannot grow.
static u32 cnf_pf_slot(struct CnfPf *m, u32 key) {
  if (2u * (m->used + 1u) > m->cap && !cnf_pf_grow(m)) {
    return ~0u;
  }
  u32 j = (key * 2654435761u) & (m->cap - 1u);
  while (m->key[j] != key) {
    if (m->key[j] == 0u) {
      m->key[j] = key;
      m->used++;
      return j;
    }
    j = (j + 1u) & (m->cap - 1u);
  }
  return j;
}

static void cnf_pf_seen(struct CnfPf *m, u32 key, u8 var, CnfPfWalk *w) {
  u32 j = cnf_pf_slot(m, key);
  if (j == ~0u || m->stamp[j] == m->epoch) {
    return;
  }
  m->stamp[j] = m->epoch;
  if (var) {
    w->vars++;
  } else {
    w->syms++;
    w->goal_syms += m->goal[j];
  }
}

// Term t's height (a constant or a variable 1), counted into w.
static u32 cnf_pf_term(struct CnfPf *m, Term t, u32 depth, CnfPfWalk *w) {
  w->weight++;
  switch (term_tag(t)) {
    case TAG_FVR: {
      w->var_occ++;
      cnf_pf_seen(m, term_ext(t) | 0x80000000u, 1u, w);
      return 1u;
    }
    case TAG_CTR: {
      break;
    }
    default: {
      return 1u;
    }
  }
  if (depth >= CNF_TERM_MAX_DEPTH) {
    return 1u;
  }
  u32 lab = term_ext(t);
  if (!fol_label_is_eq(lab)) {
    cnf_pf_seen(m, lab + 1u, 0u, w);
  }
  u32 h = 0u;
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    u32 hi = cnf_pf_term(m, term_ctr_at(t, i), depth + 1u, w);
    if (hi > h) {
      h = hi;
    }
  }
  return h + 1u;
}

static void cnf_pf_goal_term(struct CnfPf *m, Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return;
  }
  u32 lab = term_ext(t);
  if (!fol_label_is_eq(lab)) {
    u32 j = cnf_pf_slot(m, lab + 1u);
    if (j != ~0u) {
      m->goal[j] = 1u;
    }
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    cnf_pf_goal_term(m, term_ctr_at(t, i), depth + 1u);
  }
}

// The symbols of clause `id` join the goal set when it is a goal input.
static void cnf_pf_goal_input(CnfState *s, u32 id) {
  const FolClause *c = cnf_clause_at(s, id);
  if (c == NULL || s->trace[id].rule != FOL_INF_INPUT || s->cgoal[id] == 0u) {
    return;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    cnf_pf_goal_term(s->pf, c->lits[i].atom, 0u);
  }
}

// Clause `id` in CNF_PF_OWN numbers that do not name its symbols; 0 when it is gone:
//
//   col  name         value
//   0    lits         literals
//   1    pos          positive literals
//   2    neg          negative literals
//   3    eq           equality literals
//   4    pos_eq       positive equality literals
//   5    ground       ground literals
//   6    weight       symbol weight (cweight: each symbol, variable and literal 1)
//   7    max_lit      the heaviest literal's part of the weight
//   8    depth        maximal term depth (a constant or a variable is 1)
//   9    var_occ      variable occurrences
//   10   vars         distinct variables
//   11   syms         distinct symbols, equality left out
//   12   goal_syms    of those, the symbols of the goal input clauses
//   13   age          derivation age (cage, the age queue's key)
//   14   rule         the inference that produced it (FolInference)
//   15   parents      its parents in the trace, 0 to 2
//   16   goal         descends from a negated conjecture (cgoal bit 1)
//   17   hyp          descends from a hypothesis marked apart (cgoal bit 2)
//   18   assumptions  the AVATAR assumptions it depends on
//   19   pri          its passive weight key (cpri, what cnf_pq_less compares)
//   20   sine         its SInE level (csine, 0 without s2a)
static u8 cnf_pf_features(const CnfState *s, u32 id, float *out) {
  const FolClause *c = (id < s->n) ? cnf_clause_at(s, id) : NULL;
  if (c == NULL) {
    return 0u;
  }
  struct CnfPf *m = s->pf;
  if (++m->epoch == 0u) {
    memset(m->stamp, 0, (size_t)m->cap * sizeof(u32));
    m->epoch = 1u;
  }
  CnfPfWalk w = {0};
  u32 pos = 0u, eq = 0u, pos_eq = 0u, ground = 0u, max_lit = 0u, depth = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    FolLit l  = c->lits[i];
    u32    w0 = w.weight, v0 = w.var_occ;
    u32    h  = cnf_pf_term(m, l.atom, 0u, &w);
    u8     e  = fol_atom_is_eq(l.atom);
    pos    += l.sign == 0u;
    eq     += e;
    pos_eq += e && l.sign == 0u;
    ground += w.var_occ == v0;
    if (1u + w.weight - w0 > max_lit) {
      max_lit = 1u + w.weight - w0;
    }
    if (h - 1u > depth) {
      depth = h - 1u;
    }
  }
  const FolTrace *t = &s->trace[id];
  u32 assumptions = 0u;
  (void)cnf_aset_list(s, s->cassume[id], &assumptions);
  out[0]  = (float)c->n_lits;
  out[1]  = (float)pos;
  out[2]  = (float)(c->n_lits - pos);
  out[3]  = (float)eq;
  out[4]  = (float)pos_eq;
  out[5]  = (float)ground;
  out[6]  = (float)s->cweight[id];
  out[7]  = (float)max_lit;
  out[8]  = (float)depth;
  out[9]  = (float)w.var_occ;
  out[10] = (float)w.vars;
  out[11] = (float)w.syms;
  out[12] = (float)w.goal_syms;
  out[13] = (float)s->cage[id];
  out[14] = (float)t->rule;
  out[15] = (float)((t->parent_a != FOL_NO_PARENT) + (t->parent_b != FOL_NO_PARENT));
  out[16] = (float)(s->cgoal[id] & 1u);
  out[17] = (float)((s->cgoal[id] >> 1) & 1u);
  out[18] = (float)assumptions;
  out[19] = (float)s->cpri[id];
  out[20] = (float)s->csine[id];
  return 1u;
}

static CnfPfSym *cnf_pf_sym(struct CnfPf *p, u32 lab) {
  if (lab >= p->nsym) {
    u32 n = p->nsym != 0u ? p->nsym : 1024u;
    while (n <= lab && n < (1u << 28)) {
      n *= 2u;
    }
    CnfPfSym *q = n > lab ? (CnfPfSym *)realloc(p->sym, (size_t)n * sizeof *q) : NULL;
    if (q == NULL) {
      return NULL;
    }
    for (u32 i = p->nsym; i < n; i++) {
      q[i] = (CnfPfSym){0u, 0u, CNF_PF_FAR};
    }
    p->sym  = q;
    p->nsym = n;
  }
  return &p->sym[lab];
}

static u32 cnf_pf_walk(struct CnfPf *p, Term t, u32 n, u32 depth, u32 lit, u32 neg) {
  if (n >= CNF_PF_TOKS) {
    return n;
  }
  struct CnfPfTok *k = &p->tok[n];
  *k = (struct CnfPfTok){.sym = term_ext(t), .neg = (u16)neg, .lit = (u16)lit,
                         .depth = (u16)depth};
  if (term_tag(t) != TAG_CTR || depth >= CNF_TERM_MAX_DEPTH) {
    return n + 1u;
  }
  u32 lab  = term_ext(t);
  k->arity = (u16)term_ctr_n(t);
  k->kind  = depth != 0u ? 1u : fol_label_is_eq(lab) ? 3u : 2u;
  k->level = CNF_PF_FAR;
  if (k->kind != 3u && lab < p->nsym) {
    k->freq  = (float)p->sym[lab].freq;
    k->goal  = (float)p->sym[lab].goal;
    k->level = (float)p->sym[lab].level;
  }
  n++;
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    n = cnf_pf_walk(p, term_ctr_at(t, i), n, depth + 1u, lit, neg);
  }
  return n;
}

static u32 cnf_pf_toks(struct CnfPf *p, const FolClause *c) {
  u32 n = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    n = cnf_pf_walk(p, c->lits[i].atom, n, 0u, i, c->lits[i].sign);
  }
  return n;
}

// How often the inputs and the goal use each symbol, and its distance from the
// goal: symbols that share an input clause are one step apart.
static void cnf_pf_syms(CnfState *s) {
  struct CnfPf *p = s->pf;
  for (u32 round = 0u; round <= CNF_PF_ROUNDS; round++) {
    u8 moved = round == 0u;
    for (u32 id = 0u; id < s->n; id++) {
      const FolClause *c = cnf_clause_at(s, id);
      if (c == NULL || s->trace[id].rule != FOL_INF_INPUT) {
        continue;
      }
      u32 n = cnf_pf_toks(p, c), least = CNF_PF_FAR;
      for (u32 i = 0u; i < n; i++) {
        if (p->tok[i].kind == 0u || p->tok[i].kind == 3u) {
          continue;
        }
        CnfPfSym *y = cnf_pf_sym(p, p->tok[i].sym);
        if (y == NULL) {
          return;
        }
        if (round == 0u) {
          y->freq++;
          if (s->cgoal[id] != 0u) {
            y->goal++;
            y->level = 0u;
          }
        } else if (y->level < least) {
          least = y->level;
        }
      }
      if (round == 0u || least + 1u != round) {
        continue;
      }
      for (u32 i = 0u; i < n; i++) {
        if (p->tok[i].kind != 0u && p->tok[i].kind != 3u && p->sym[p->tok[i].sym].level > round) {
          p->sym[p->tok[i].sym].level = round;
          moved = 1u;
        }
      }
    }
    if (!moved) {
      return;
    }
  }
}

// log2(1 + x), about 1e-3 off, for x >= 0.
static inline float cnf_pn_lg(float x) {
  union {
    float f;
    u32   u;
  } b = {1.0f + (x > 0 ? x : 0)};
  float e = (float)((int)(b.u >> 23) - 127);
  b.u     = (b.u & 0x7fffffu) | 0x3f800000u;
  float m = b.f;
  return e + 1.442695f * (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}

static void cnf_pn_features(const float *f, const struct CnfPfTok *t, u32 n, float *x) {
  float g = 0, ng = 0, rare = 0, once = 0, lf = 0;                    // symbols of the goal, others, by use
  float lev = 0, mlev = 0, l0 = 0, l1 = 0, l2 = 0, far = 0;           // their distance from the goal
  float con = 0, fun = 0, pg = 0, pn = 0, rep = 0, dep = 0, ar = 0;   // their kinds
  float nw = 0, vw = 0, sg = 0;
  float lit[PNET_LITS] = {0};
  u16   seen[256] = {0};
  for (u32 i = 0u; i < n; i++) {
    u32 h = ((t[i].sym * 2654435761u >> 24) ^ (t[i].kind == 0u ? 0x55u : 0u)) & 255u;
    rep += seen[h] != 0u;
    seen[h]++;
    dep += t[i].depth;
    if (t[i].lit < PNET_LITS) {
      lit[t[i].lit] += 1;
    }
    nw += t[i].neg != 0u;
    if (t[i].kind == 0u) {
      vw += t[i].depth;
      sg += 1;
      continue;
    }
    if (t[i].kind == 3u) {
      sg += 1;
      continue;
    }
    float q = t[i].freq, v = t[i].level < 12 ? t[i].level : 12;
    if (t[i].goal > 0) {
      g += 1;
      sg += 0.3f;
    } else {
      ng += 1;
      sg += 1;
    }
    rare += q < 3;
    once += q < 2;
    lf   += cnf_pn_lg(q);
    lev  += v;
    mlev  = mlev > v ? mlev : v;
    l0   += v < 1;
    l1   += v == 1;
    l2   += v == 2;
    far  += v > 2;
    if (t[i].kind == 2u) {
      pn += 1;
      pg += t[i].goal > 0;
    } else if (t[i].arity == 0u) {
      con += 1;
    } else {
      fun += 1;
    }
    ar = ar > t[i].arity ? ar : t[i].arity;
  }
  float a = 0, b = 0;   // the two longest literals
  for (int i = 0; i < PNET_LITS; i++) {
    if (lit[i] > a) {
      b = a;
      a = lit[i];
    } else if (lit[i] > b) {
      b = lit[i];
    }
  }
  const float y[PNET_M] = {
    f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13],
    f[15], f[16], f[17], f[18], f[19], f[20], f[21], 8 * f[22], 8 * f[23], f[24], f[25], f[26],
    g, ng, rare, once, lf, lev, mlev, l0, l1, l2, far, con, fun, pg, pn, rep, dep, ar, nw, vw,
    a, b, sg, sg * (f[16] != 0.0f ? 1.0f : 20.0f),
  };
  for (int i = 0; i < PNET_M; i++) {
    x[i] = cnf_pn_lg(y[i]);
  }
}

#include "pri_net_more.c"

// The net of pri_net.h: its arrays, one after the other in PNET_Q, as floats in mem.
static u8 cnf_pf_open(struct CnfPf *p) {
  CnfPfNet *q  = &p->net;
  float   **at[2u + 2u * PNET_LAYERS] = {&q->mean, &q->istd};
  size_t    n[2u + 2u * PNET_LAYERS], all = 0u;
  u32       k = 2u;
  q->m      = PNET_DIMS[0];
  q->layers = PNET_DIMS[1];
  n[0] = n[1] = q->m;
  memcpy(q->n, PNET_DIMS + 2, sizeof PNET_DIMS - 2u * sizeof *PNET_DIMS);
  for (u32 i = 0u; i < q->m; i++) {
    q->idx[i] = PNET_IDX[i];
  }
  for (u32 l = 0u; l < q->layers; l++, k += 2u) {
    at[k]      = &q->w[l];
    n[k]       = (size_t)q->n[l] * q->n[l + 1u];
    at[k + 1u] = &q->b[l];
    n[k + 1u]  = q->n[l + 1u];
  }
  for (u32 i = 0u; i < k; i++) {
    all += n[i];
  }
  _Static_assert(sizeof PNET_DIMS / sizeof *PNET_DIMS <= 3u + PNET_LAYERS, "the net has too many layers");
  if (all != sizeof PNET_Q / sizeof *PNET_Q || (q->mem = (float *)malloc(all * sizeof *q->mem)) == NULL) {
    return 0u;
  }
  float       *to   = q->mem;
  const short *from = PNET_Q;
  for (u32 i = 0u; i < k; i++) {
    *at[i] = to;
    for (size_t j = 0u; j < n[i]; j++) {
      *to++ = PNET_SCALE[i] * (float)*from++;
    }
  }
  return 1u;
}

static u32 cnf_pf_key(float v) {
  if (isnan(v)) {
    return UINT32_MAX;
  }
  v *= 64.0f;
  return v <= 0.0f ? 0u : v >= 4.0e9f ? 4000000000u : (u32)v;
}

static void cnf_pf_set(CnfState *s, u32 id) {
  const FolTrace *t = &s->trace[id];
  float           f[CNF_PF_NFEAT];
  if (!s->pf->ready) {
    if (id >= s->pf->nown) {
      u32 *own = (u32 *)realloc(s->pf->own, (size_t)s->cap * sizeof(u32));
      if (own == NULL) {
        return;
      }
      s->pf->own  = own;
      s->pf->nown = s->cap;
    }
    s->pf->own[id] = s->cpri[id];
  }
  cnf_pf_goal_input(s, id);
  if (!cnf_pf_features(s, id, f)) {
    return;
  }
  memcpy(f + CNF_PF_OWN, s->pf->glob, sizeof s->pf->glob);
  f[CNF_PF_OWN + 4] = t->parent_a != FOL_NO_PARENT ? (float)s->cweight[t->parent_a] : 0.0f;
  f[CNF_PF_OWN + 5] = t->parent_b != FOL_NO_PARENT ? (float)s->cweight[t->parent_b] : 0.0f;
  u32 n = cnf_pf_toks(s->pf, cnf_clause_at(s, id));
  float x[PNET_RAW], v;
  cnf_px_all(s, id, f, n, x);
  v = cnf_pf_net(s->pf, x);
  s->cpri[id] = cnf_pf_key(100000.0f - 1000.0f * v);
}

// Before the first selection: the problem's own numbers, then every key and
// both heaps again.
static void cnf_pf_start(CnfState *s) {
  struct CnfPf *p = s->pf;
  if (p->ready) {
    return;
  }
  if (s->sq != NULL || s->lrs_on) {   // no split queues, no limited resources
    s->status = ATP_ABORTED;
    return;
  }
  u32 n = 0u, unit = 0u, eq = 0u, goal = 0u;
  u8  changed = 0u;
  p->ready = 1u;
  for (u32 id = 0u; id < s->n; id++) {
    const FolClause *c = cnf_clause_at(s, id);
    if (c == NULL || s->trace[id].rule != FOL_INF_INPUT) {
      continue;
    }
    u8 e = 0u;
    for (u32 i = 0u; i < c->n_lits; i++) {
      e |= fol_atom_is_eq(c->lits[i].atom);
    }
    n++;
    unit += c->n_lits == 1u;
    eq   += e;
    goal += s->cgoal[id] != 0u;
    cnf_pf_goal_input(s, id);
  }
  p->glob[0] = (float)n;
  p->glob[1] = n != 0u ? (float)unit / (float)n : 0.0f;
  p->glob[2] = n != 0u ? (float)eq / (float)n : 0.0f;
  p->glob[3] = (float)goal;
  cnf_pf_syms(s);
  cnf_px_inputs(s);
  cnf_px_problem(s);
  for (u32 id = 0u; id < s->n; id++) {
    if (cnf_clause_at(s, id) != NULL && id < p->nown) {
      s->cpri[id] = p->own[id];
      cnf_pf_set(s, id);
      changed |= s->cpri[id] != cnf_pf_key((float)p->own[id]);
    }
  }
  // The lane's heaps are not quite in order here: goal flags, which break
  // ties, change after a push.  Unchanged keys keep them as they are.
  if (!changed) {
    return;
  }
  u32 k = s->n_pheap;
  s->n_pheap = 0u;
  for (u32 i = 0u; i < k; i++) {
    cnf_pq_push(s, s->pheap[i]);
  }
  k = s->n_apq;
  s->n_apq = 0u;
  for (u32 i = 0u; i < k; i++) {
    cnf_apq_push(s, s->apq[i]);
  }
}

// Arm it before the first clause.
fn u8 cnf_set_pri_net(CnfState *s) {
  if (s == NULL || s->n != 0u || s->pf != NULL) {
    return 0u;
  }
  s->pf = (struct CnfPf *)calloc(1u, sizeof *s->pf);
  if (s->pf == NULL || !cnf_pf_grow(s->pf) || !cnf_pf_open(s->pf)) {
    return 0u;
  }
  return 1u;
}

static void cnf_pf_free(CnfState *s) {
  if (s->pf != NULL) {
    free(s->pf->own);
    free(s->pf->px);
    free(s->pf->hkey);
    free(s->pf->hval);
    free(s->pf->net.mem);
    free(s->pf->gtok);
    free(s->pf->pcount);
    free(s->pf->sym);
    free(s->pf->key);
    free(s->pf->stamp);
    free(s->pf->goal);
    free(s->pf);
    s->pf = NULL;
  }
}
