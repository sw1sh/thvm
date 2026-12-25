// Ground literals modulo equality and linear arithmetic together: the part
// Z3 plays in Vampire's AVATAR under sas=z3 (SAT/Z3Interfacing.cpp).
//
// Congruence closure (scc.c) takes the equations and predicates, a simplex
// tableau (Dutertre and de Moura, "A Fast Linear-Arithmetic Solver for
// DPLL(T)", CAV 2006) the comparisons.  They share the arithmetic terms:
// two in one class are equal in the tableau, and two of equal value in the
// tableau that a congruence or a disequality tells apart are split into
// u < v, v < u and u = v (model-based combination, de Moura and Bjorner,
// SMT 2007).  An integer of fractional value is split at it.  Over the
// integers a bound is rounded once its row has coprime coefficients.
//
// A refutation is a tree of ground clauses, each an instance of one theory
// (FOL_INF_ARITH, FOL_INF_CC) or a resolvent of two, down to a clause of
// negated input literals.  Terms and values persist between calls, and rows
// while enough of them are in use; bounds and classes are those of one call.

#define FOL_SMT_NODES 400u      // search nodes of one call
#define FOL_SMT_PIVOTS 40000u
#define FOL_SMT_DEPTH  400u
#define FOL_SMT_CASES  12u      // case splits on a factor of a product, one call
#define FOL_SMT_ROUNDS 24u      // product lemmas at one search node
#define FOL_SMT_PRODUCTS 64u    // products compared in pairs
#define FOL_SMT_COEF   (((fol_ar_i128)1) << 90)

enum { FOL_SMT_INPUT, FOL_SMT_CONG, FOL_SMT_SAME, FOL_SMT_LESS, FOL_SMT_EQUAL,
       FOL_SMT_BELOW, FOL_SMT_ABOVE, FOL_SMT_LEMMA };

// c + k * epsilon.
typedef struct {
  FolArNum c, k;
} FolSmtVal;

typedef struct {
  u32         v;
  fol_ar_i128 a;
} FolSmtCell;

// The cells sum to 0; one of them is the basic variable.
typedef struct {
  FolSmtCell *c;
  u32         n, basic;
  u32         seen;       // the move that updated it last
} FolSmtRow;

// A monomial, or a linear form with its own row (deg 0).
typedef struct {
  Term        at[FOL_AR_DEG];
  u32         deg;
  FolSmtCell *def;
  u32         ndef;
  u32         row;        // its row + 1 while basic
  u8          integral;
  u8          out;        // a form whose row left the tableau
  int         s;          // its sort
  u32         live;       // the call that used it last
  FolSmtVal   val, bound[2];
  i32         why[2];     // the fact behind each bound, -1 for none
  u32        *occ, nocc, cocc;
} FolSmtVar;

// An arithmetic term is k * form + c; form ~0 for a number.
typedef struct {
  Term     t;
  u32      node, form, same, live;
  u32      in;               // key + 1 of the last atom that took it in
  u32     *kid, nkid;
  u8       arith, read;
  int      s;
  FolArNum k, c;
} FolSmtTerm;

// A literal's atom: the terms in it, and its own node when a predicate.
typedef struct {
  Term atom;
  u32 *sub, n;
  u32  self;              // term + 1 of the predicate atom
  u8   known;
} FolSmtAtom;

typedef struct {
  u8       kind;
  FolLit   lit;
  u32      a, b;
  FolArNum num;
  i32      lemma;         // the clause that proves it, -1 for a premise
} FolSmtFact;

// A clause of the refutation: literal 2 * fact, + 1 when negated.
typedef struct {
  u32 off, n;
  i32 pa, pb;
  u8  rule;
} FolSmtStep;

typedef struct {
  u32       v;
  u8        side;
  i32       why;
  FolSmtVal old;
} FolSmtUndo;

typedef struct {
  u64 h;
  u32 term;
} FolSmtKey;

typedef struct FolSmtS {
  FolScc     *cc;
  FolSmtVar  *var;
  u32         nvar, cvar;
  FolSmtRow  *row;
  u32         nrow, crow;
  FolSmtTerm *term;
  u32         nterm, cterm;
  FolSmtAtom *atom;
  u32         natom;
  u32        *node_term, *node_var, cnode;   // + 1
  u64        *fk, *tk;                       // linear forms, linear terms
  u32        *fv, *tv, fcap, tcap, nfk, ntk;
  u8         *head;                          // sort + 1 learned for a label
  u32         chead;
  u8          vsort[FOL_MAX_VAR];            // sort + 1 learned for a variable (cc->rigid)
  u32         call, nodes, pivots, late, moves, cases;
  u32         splits[4];                     // of an integer, a factor, a disequality, a congruence
  u64         clear;                         // hash of the last literals found consistent
  FolSmtFact *fact;
  u32         nfact, cfact;
  FolSmtStep *step;
  u32         nstep, cstep;
  u32        *lit, nlit, clit;
  FolSmtUndo *undo;
  u32         nundo, cundo;
  u32        *eqs, neqs, ceqs, eqs_in;       // facts for the closure, those it holds
  u32        *live, nlive, clive;            // terms of this call
  u32        *app, napp, capp;               // applications of this call
  FolSmtKey  *key;
  u32         ckey;
  u32        *cf, ncf, ccf;                  // facts of the last arithmetic conflict
  i32        *core;
  u32         ccore;
  i32         conf;                          // the last refuted clause
  u8          fail;
} FolSmt;

#define FOL_SMT_GROW(z, arr, cap, need)                                          \
  do {                                                                           \
    if ((need) > (cap)) {                                                        \
      u32   nc_ = (cap) ? 2u * (cap) : 64u;                                      \
      nc_       = nc_ < (need) ? (need) : nc_;                                   \
      void *na_ = realloc((arr), (size_t)nc_ * sizeof *(arr));                   \
      if (na_ == NULL) {                                                         \
        (z)->fail = 1u;                                                          \
      } else {                                                                   \
        (arr) = na_;                                                             \
        (cap) = nc_;                                                             \
      }                                                                          \
    }                                                                            \
  } while (0)

static FolSmt *fol_smt_new(void) {
  FolSmt *z = (FolSmt *)calloc(1, sizeof *z);
  if (z != NULL && (z->cc = fol_scc_new()) == NULL) {
    free(z);
    z = NULL;
  }
  return z;
}

static void fol_smt_free(FolSmt *z) {
  if (z == NULL) {
    return;
  }
  for (u32 i = 0u; i < z->nvar; i++) {
    free(z->var[i].def);
    free(z->var[i].occ);
  }
  for (u32 i = 0u; i < z->nrow; i++) {
    free(z->row[i].c);
  }
  for (u32 i = 0u; i < z->nterm; i++) {
    free(z->term[i].kid);
  }
  for (u32 i = 0u; i < z->natom; i++) {
    free(z->atom[i].sub);
  }
  fol_scc_free(z->cc);
  free(z->var);
  free(z->row);
  free(z->term);
  free(z->atom);
  free(z->node_term);
  free(z->node_var);
  free(z->fk);
  free(z->fv);
  free(z->tk);
  free(z->tv);
  free(z->head);
  free(z->fact);
  free(z->step);
  free(z->lit);
  free(z->undo);
  free(z->eqs);
  free(z->live);
  free(z->app);
  free(z->key);
  free(z->cf);
  free(z->core);
  free(z);
}

// --- values -------------------------------------------------------------------

static FolArNum fol_smt_num(fol_ar_i128 n) {
  return (FolArNum){0, n, 1};
}

static FolArNum fol_smt_add(FolArNum a, FolArNum b) {
  FolArNum r = fol_smt_num(0);
  if (a.d == 1 && b.d == 1 && fol_ar_abs(a.n) < FOL_SMT_COEF && fol_ar_abs(b.n) < FOL_SMT_COEF) {
    r.n = a.n + b.n;
    return r;
  }
  fol_ar_add(&a, &b, &r);
  return r;
}

static FolArNum fol_smt_mul(FolArNum a, FolArNum b) {
  FolArNum r = fol_smt_num(0);
  fol_ar_mul(&a, &b, &r);
  return r;
}

static FolArNum fol_smt_div(FolArNum a, FolArNum b) {
  FolArNum r = fol_smt_num(0);
  if (!fol_thi_div(&a, &b, 0, &r)) {
    g_fol_ar_fail = 1u;
  }
  return r;
}

static int fol_smt_num_cmp(FolArNum a, FolArNum b) {
  int c = fol_thi_cmp(&a, &b);
  if (c == 2) {
    g_fol_ar_fail = 1u;
    return 0;
  }
  return c;
}

static int fol_smt_cmp(const FolSmtVal *a, const FolSmtVal *b) {
  int c = fol_smt_num_cmp(a->c, b->c);
  return c != 0 ? c : fol_smt_num_cmp(a->k, b->k);
}

// a + q * b.
static FolSmtVal fol_smt_axpy(FolSmtVal a, FolArNum q, const FolSmtVal *b) {
  a.c = fol_smt_add(a.c, fol_smt_mul(q, b->c));
  a.k = fol_smt_add(a.k, fol_smt_mul(q, b->k));
  return a;
}

// --- rows ---------------------------------------------------------------------

static u32 fol_smt_find(const FolSmtRow *r, u32 v) {
  u32 lo = 0u, hi = r->n;
  while (lo < hi) {
    u32 mid = (lo + hi) / 2u;
    if (r->c[mid].v < v) {
      lo = mid + 1u;
    } else {
      hi = mid;
    }
  }
  return lo < r->n && r->c[lo].v == v ? lo : ~0u;
}

static void fol_smt_occurs(FolSmt *z, u32 v, u32 row) {
  FolSmtVar *x = &z->var[v];
  if (x->nocc > 0u && x->occ[x->nocc - 1u] == row) {
    return;
  }
  // Rows that dropped v stay listed until the list fills up.
  if (x->nocc == x->cocc && x->nocc > 0u) {
    u32 w = 0u;
    for (u32 i = 0u; i < x->nocc; i++) {
      u32 r = x->occ[i], seen = 0u;
      for (u32 j = 0u; j < w && !seen; j++) {
        seen = x->occ[j] == r;
      }
      if (!seen && fol_smt_find(&z->row[r], v) != ~0u) {
        x->occ[w++] = r;
      }
    }
    x->nocc = w;
  }
  FOL_SMT_GROW(z, x->occ, x->cocc, x->nocc + 1u + x->nocc / 2u);
  if (!z->fail) {
    x->occ[x->nocc++] = row;
  }
}

// Row r becomes x * r + y * p, divided by the gcd of its coefficients.
static void fol_smt_combine(FolSmt *z, u32 r, fol_ar_i128 x, const FolSmtRow *p, fol_ar_i128 y) {
  FolSmtRow  *q = &z->row[r];
  FolSmtCell *c = (FolSmtCell *)malloc((size_t)(q->n + p->n + 1u) * sizeof *c);
  if (c == NULL) {
    z->fail = 1u;
    return;
  }
  u32         n = 0u, i = 0u, j = 0u;
  fol_ar_i128 g = 0;
  while (i < q->n || j < p->n) {
    u32         v = i < q->n && (j == p->n || q->c[i].v <= p->c[j].v) ? q->c[i].v : p->c[j].v;
    fol_ar_i128 a = 0;
    u8          fresh = 1u;
    if (i < q->n && q->c[i].v == v) {
      a += x * q->c[i++].a;
      fresh = 0u;
    }
    if (j < p->n && p->c[j].v == v) {
      a += y * p->c[j++].a;
    }
    if (a == 0) {
      continue;
    }
    if (fol_ar_abs(a) > FOL_SMT_COEF) {
      z->fail = 1u;
      free(c);
      return;
    }
    if (g != 1) {
      g = fol_ar_gcd(a, g);
    }
    c[n++] = (FolSmtCell){v, a};
    if (fresh) {
      fol_smt_occurs(z, v, r);
    }
  }
  for (u32 k = 0u; g > 1 && k < n; k++) {
    c[k].a = fol_ar_quot(c[k].a, g);
  }
  free(q->c);
  q->c = c;
  q->n = n;
}

// Row r without variable v, by the row p that holds it.
static void fol_smt_eliminate(FolSmt *z, u32 r, u32 v, u32 p) {
  u32 i = fol_smt_find(&z->row[r], v), j = fol_smt_find(&z->row[p], v);
  if (i == ~0u || j == ~0u) {
    return;
  }
  fol_ar_i128 a = z->row[r].c[i].a, b = z->row[p].c[j].a, g = fol_ar_gcd(a, b);
  a = fol_ar_quot(a, g);
  b = fol_ar_quot(b, g);
  if (fol_ar_abs(a) > ((fol_ar_i128)1 << 34) || fol_ar_abs(b) > ((fol_ar_i128)1 << 34)) {
    z->fail = 1u;
    return;
  }
  fol_smt_combine(z, r, b, &z->row[p], -a);
}

static u32 fol_smt_var(FolSmt *z) {
  FOL_SMT_GROW(z, z->var, z->cvar, z->nvar + 1u);
  if (z->fail) {
    return 0u;
  }
  FolSmtVal zero = {fol_smt_num(0), fol_smt_num(0)};
  z->var[z->nvar] = (FolSmtVar){.val = zero, .bound = {zero, zero}, .why = {-1, -1}};
  return z->nvar++;
}

static void fol_smt_node_room(FolSmt *z, u32 node) {
  if (node >= z->cnode) {
    u32  cap = z->cnode ? z->cnode : 256u;
    while (cap <= node) {
      cap *= 2u;
    }
    u32 *t = (u32 *)realloc(z->node_term, (size_t)cap * sizeof *t);
    if (t != NULL) {
      z->node_term = t;
    }
    u32 *v = (u32 *)realloc(z->node_var, (size_t)cap * sizeof *v);
    if (v != NULL) {
      z->node_var = v;
    }
    if (t == NULL || v == NULL) {
      z->fail = 1u;
      return;
    }
    memset(z->node_term + z->cnode, 0, (size_t)(cap - z->cnode) * sizeof *t);
    memset(z->node_var + z->cnode, 0, (size_t)(cap - z->cnode) * sizeof *v);
    z->cnode = cap;
  }
}

// The variable of a monomial, its coefficient aside.
static u32 fol_smt_mono(FolSmt *z, const FolArMono *m, int s) {
  u32 node = 0u;
  for (u32 i = 0u; i < m->deg; i++) {
    u32 x = fol_scc_term(z->cc, m->at[i], 0u, 0u);
    node = i == 0u ? x : fol_scc_pair(z->cc, fol_scc_pair(z->cc, fol_scc_sym(z->cc, 3u), node), x);
    if (node == 0u) {
      z->fail = 1u;
      return 0u;
    }
  }
  fol_smt_node_room(z, node);
  if (z->fail) {
    return 0u;
  }
  if (z->node_var[node] == 0u) {
    u32 v = fol_smt_var(z);
    if (z->fail) {
      return 0u;
    }
    memcpy(z->var[v].at, m->at, sizeof m->at);
    z->var[v].deg = m->deg;
    z->var[v].s = s;
    z->node_var[node] = v + 1u;
  }
  u32 v = z->node_var[node] - 1u;
  z->var[v].integral |= s == FOL_AR_INT;
  return v;
}

static int fol_smt_cell_cmp(const void *a, const void *b) {
  u32 x = ((const FolSmtCell *)a)->v, y = ((const FolSmtCell *)b)->v;
  return (x > y) - (x < y);
}

// The row of form v, by its definition.
static void fol_smt_enter(FolSmt *z, u32 v) {
  u32 n = z->var[v].ndef;
  FOL_SMT_GROW(z, z->row, z->crow, z->nrow + 1u);
  FolSmtCell *c = (FolSmtCell *)malloc((size_t)(n + 1u) * sizeof *c);
  if (z->fail || c == NULL) {
    free(c);
    z->fail = 1u;
    return;
  }
  FolSmtVar        *x = &z->var[v];
  const FolSmtCell *def = x->def;
  u32               r = z->nrow++;
  memcpy(c, def, (size_t)n * sizeof *c);
  c[n] = (FolSmtCell){v, -1};
  z->row[r] = (FolSmtRow){c, n + 1u, v, 0u};
  x->row = r + 1u;
  x->out = 0u;
  x->val = (FolSmtVal){fol_smt_num(0), fol_smt_num(0)};
  for (u32 i = 0u; i < n; i++) {
    x->val = fol_smt_axpy(x->val, fol_smt_num(def[i].a), &z->var[def[i].v].val);
  }
  for (u32 i = 0u; i <= n; i++) {
    fol_smt_occurs(z, i < n ? def[i].v : v, r);
  }
  for (u32 i = 0u; i < n && !z->fail; i++) {
    if (z->var[def[i].v].row != 0u) {
      fol_smt_eliminate(z, r, def[i].v, z->var[def[i].v].row - 1u);
    }
  }
}

// Every pivot pays for every row.  Once most belong to forms the last call
// did not use, all go, and a form's row returns with its next use.
static void fol_smt_sweep(FolSmt *z) {
  u32 used = 0u;
  for (u32 v = 0u; v < z->nvar; v++) {
    used += z->var[v].ndef != 0u && !z->var[v].out && z->var[v].live + 1u >= z->call;
  }
  if (z->nrow <= 2u * used + 16u) {
    return;
  }
  for (u32 r = 0u; r < z->nrow; r++) {
    free(z->row[r].c);
  }
  z->nrow = 0u;
  for (u32 v = 0u; v < z->nvar; v++) {
    z->var[v].row = z->var[v].nocc = 0u;
    z->var[v].out = z->var[v].ndef != 0u;
  }
}

// p as k * form + c, the form a monomial or a row over coprime integers.
static u32 fol_smt_form(FolSmt *z, const FolArPoly *p, FolArNum *k, FolArNum *c) {
  FolSmtCell  cell[FOL_AR_MONOS];
  u32         n = 0u;
  fol_ar_i128 den = 1, g = 0;
  *c = fol_smt_num(0);
  *k = fol_smt_num(0);
  for (u32 i = 0u; i < p->n; i++) {
    if (p->m[i].deg == 0u) {
      *c = p->m[i].c;
      c->s = 0;
      continue;
    }
    fol_ar_i128 d = p->m[i].c.d;
    den = den / fol_ar_gcd(den, d) * d;
    if (den > ((fol_ar_i128)1 << 40)) {
      z->fail = 1u;
      return ~0u;
    }
  }
  for (u32 i = 0u; i < p->n; i++) {
    if (p->m[i].deg > 0u) {
      cell[n].v = fol_smt_mono(z, &p->m[i], p->s);
      cell[n].a = p->m[i].c.n * (den / p->m[i].c.d);
      g = fol_ar_gcd(cell[n].a, g);
      if (z->fail || fol_ar_abs(cell[n].a) > FOL_SMT_COEF) {
        z->fail = 1u;
        return ~0u;
      }
      n++;
    }
  }
  if (n == 0u) {
    return ~0u;
  }
  qsort(cell, n, sizeof *cell, fol_smt_cell_cmp);
  if (cell[0].a < 0) {
    g = -g;
  }
  u64 h = 0u;
  for (u32 i = 0u; i < n; i++) {
    cell[i].a /= g;
    h = cnf_mix64(h ^ cell[i].v) ^ cnf_mix64((u64)cell[i].a + 0x9E3779B97F4A7C15ull);
  }
  if (!fol_ar_make(0, g, den, k)) {
    z->fail = 1u;
    return ~0u;
  }
  if (n == 1u) {
    return cell[0].v;
  }
  for (h |= 1u;; h = cnf_mix64(h) | 1u) {
    u8  added;
    u32 v = fol_scc_lookup(z->cc, &z->fk, &z->fv, &z->fcap, &z->nfk, h, z->nvar, &added);
    if (z->cc->oom) {
      z->fail = 1u;
      return ~0u;
    }
    if (!added) {
      u8 same = z->var[v].ndef == n;
      for (u32 i = 0u; same && i < n; i++) {
        same = z->var[v].def[i].v == cell[i].v && z->var[v].def[i].a == cell[i].a;
      }
      if (same) {
        if (z->var[v].out) {
          fol_smt_enter(z, v);
        }
        return v;
      }
      continue;
    }
    fol_smt_var(z);
    FolSmtCell *def = (FolSmtCell *)malloc((size_t)n * sizeof *def);
    if (z->fail || def == NULL) {
      free(def);
      z->fail = 1u;
      return ~0u;
    }
    memcpy(def, cell, (size_t)n * sizeof *def);
    z->var[v].def = def;
    z->var[v].ndef = n;
    fol_smt_enter(z, v);
    return v;
  }
}

// --- simplex ------------------------------------------------------------------

// Nonbasic variable v moves by d, and every basic one with it.
static void fol_smt_move(FolSmt *z, u32 v, const FolSmtVal *d, u32 except) {
  z->var[v].val = fol_smt_axpy(z->var[v].val, fol_smt_num(1), d);
  z->moves++;
  for (u32 i = 0u; i < z->var[v].nocc; i++) {
    u32        r = z->var[v].occ[i];
    FolSmtRow *q = &z->row[r];
    u32        j = r == except || q->seen == z->moves ? ~0u : fol_smt_find(q, v);
    q->seen = z->moves;
    if (j == ~0u) {
      continue;
    }
    FolArNum c = fol_smt_div(fol_smt_num(-q->c[j].a), fol_smt_num(q->c[fol_smt_find(q, q->basic)].a));
    z->var[q->basic].val = fol_smt_axpy(z->var[q->basic].val, c, d);
  }
}

static void fol_smt_pivot(FolSmt *z, u32 r, u32 v) {
  z->pivots++;
  z->var[z->row[r].basic].row = 0u;
  z->row[r].basic = v;
  z->var[v].row = r + 1u;
  u32 n = z->var[v].nocc;
  for (u32 i = 0u; i < n && !z->fail; i++) {
    if (z->var[v].occ[i] != r) {
      fol_smt_eliminate(z, z->var[v].occ[i], v, r);
    }
  }
  if (!z->fail) {
    z->var[v].nocc = 0u;
    fol_smt_occurs(z, v, r);
  }
}

static void fol_smt_blame(FolSmt *z, i32 fact) {
  for (u32 i = 0u; i < z->ncf; i++) {
    if (z->cf[i] == (u32)fact) {
      return;
    }
  }
  FOL_SMT_GROW(z, z->cf, z->ccf, z->ncf + 1u);
  if (!z->fail) {
    z->cf[z->ncf++] = (u32)fact;
  }
}

// Whether v may move up (side 1) or down (side 0) from its value.
static u8 fol_smt_free_side(const FolSmtVar *x, u32 side) {
  return x->why[side] < 0 || fol_smt_cmp(&x->val, &x->bound[side]) != 0;
}

// 1 when every bound holds, 0 with the facts of a conflict in cf, -1 when
// the work or the numbers ran out.
static int fol_smt_simplex(FolSmt *z) {
  for (;;) {
    if (z->fail || g_fol_ar_fail || z->pivots > FOL_SMT_PIVOTS ||
        ((z->pivots & 63u) == 63u && cnf_wall_fired())) {
      return -1;
    }
    u32 bad = ~0u, side = 0u;
    for (u32 r = 0u; r < z->nrow; r++) {
      const FolSmtVar *x = &z->var[z->row[r].basic];
      if (z->row[r].basic >= bad) {
        continue;
      }
      if (x->why[0] >= 0 && fol_smt_cmp(&x->val, &x->bound[0]) < 0) {
        bad = z->row[r].basic;
        side = 0u;
      } else if (x->why[1] >= 0 && fol_smt_cmp(&x->val, &x->bound[1]) > 0) {
        bad = z->row[r].basic;
        side = 1u;
      }
    }
    if (bad == ~0u) {
      return 1;
    }
    u32              r = z->var[bad].row - 1u;
    const FolSmtRow *q = &z->row[r];
    fol_ar_i128      b = q->c[fol_smt_find(q, bad)].a;
    u32              pick = ~0u;
    for (u32 i = 0u; i < q->n && pick == ~0u; i++) {
      u32 v = q->c[i].v;
      if (v != bad) {
        // bad = -(a / b) v + ...: up with v exactly when a / b < 0.
        u32 up = ((q->c[i].a < 0) != (b < 0)) == (side == 0u);
        pick = fol_smt_free_side(&z->var[v], up) ? v : ~0u;
      }
    }
    if (pick == ~0u) {
      z->ncf = 0u;
      fol_smt_blame(z, z->var[bad].why[side]);
      for (u32 i = 0u; i < q->n; i++) {
        u32 v = q->c[i].v;
        if (v != bad) {
          fol_smt_blame(z, z->var[v].why[((q->c[i].a < 0) != (b < 0)) == (side == 0u)]);
        }
      }
      return z->fail ? -1 : 0;
    }
    FolArNum  c = fol_smt_div(fol_smt_num(-b), fol_smt_num(q->c[fol_smt_find(q, pick)].a));
    FolSmtVal d = fol_smt_axpy(z->var[bad].bound[side], fol_smt_num(-1), &z->var[bad].val);
    FolSmtVal m = {fol_smt_mul(d.c, c), fol_smt_mul(d.k, c)};
    z->var[bad].val = z->var[bad].bound[side];
    fol_smt_move(z, pick, &m, r);
    fol_smt_pivot(z, r, pick);
  }
}

static int fol_smt_bound(FolSmt *z, u32 v, u32 side, const FolSmtVal *b, u32 fact) {
  FolSmtVar *x = &z->var[v];
  int        tighter = x->why[side] < 0 ? 1 : fol_smt_cmp(b, &x->bound[side]) * (side ? -1 : 1);
  if (tighter <= 0) {
    return 1;
  }
  if (x->why[1u - side] >= 0 && fol_smt_cmp(b, &x->bound[1u - side]) * (side ? -1 : 1) > 0) {
    z->ncf = 0u;
    fol_smt_blame(z, (i32)fact);
    fol_smt_blame(z, x->why[1u - side]);
    return 0;
  }
  FOL_SMT_GROW(z, z->undo, z->cundo, z->nundo + 1u);
  if (z->fail) {
    return -1;
  }
  z->undo[z->nundo++] = (FolSmtUndo){v, (u8)side, x->why[side], x->bound[side]};
  x->bound[side] = *b;
  x->why[side] = (i32)fact;
  if (x->row == 0u && fol_smt_cmp(&x->val, b) * (side ? -1 : 1) < 0) {
    FolSmtVal d = fol_smt_axpy(*b, fol_smt_num(-1), &x->val);
    fol_smt_move(z, v, &d, ~0u);
  }
  return z->fail || g_fol_ar_fail ? -1 : 1;
}

static void fol_smt_undo(FolSmt *z, u32 mark) {
  while (z->nundo > mark) {
    FolSmtUndo *u = &z->undo[--z->nundo];
    z->var[u->v].bound[u->side] = u->old;
    z->var[u->v].why[u->side] = u->why;
  }
}

static u8 fol_smt_integral(const FolSmt *z, u32 v) {
  const FolSmtVar *x = &z->var[v];
  if (x->deg > 0u) {
    return x->integral;
  }
  for (u32 i = 0u; i < x->ndef; i++) {
    if (!z->var[x->def[i].v].integral) {
      return 0u;
    }
  }
  return 1u;
}

static void fol_smt_live(FolSmt *z, u32 v) {
  if (z->var[v].out) {
    fol_smt_enter(z, v);
  }
  FolSmtVar *x = &z->var[v];
  x->live = z->call;
  for (u32 i = 0u; i < x->ndef; i++) {
    z->var[x->def[i].v].live = z->call;
  }
}

// p rel 0 from fact: 1 taken, 0 a conflict in cf, -1 out of numbers.
static int fol_smt_assert(FolSmt *z, const FolArPoly *p, u8 rel, u32 fact) {
  FolArNum k, c;
  u32      v = fol_smt_form(z, p, &k, &c);
  if (z->fail) {
    return -1;
  }
  if (v == ~0u) {
    if (fol_thi_holds(rel, &c)) {
      return 1;
    }
    z->ncf = 0u;
    fol_smt_blame(z, (i32)fact);
    return z->fail ? -1 : 0;
  }
  fol_smt_live(z, v);
  c.n = -c.n;
  FolSmtVal b = {fol_smt_div(c, k), fol_smt_num(0)};
  u8        whole = fol_smt_integral(z, v);
  if (rel == FOL_AR_REL_EQ) {
    if (whole && b.c.d != 1) {
      z->ncf = 0u;
      fol_smt_blame(z, (i32)fact);
      return z->fail ? -1 : 0;
    }
    int r = fol_smt_bound(z, v, 0u, &b, fact);
    return r == 1 ? fol_smt_bound(z, v, 1u, &b, fact) : r;
  }
  u32 side = k.n < 0;
  u8  strict = rel == FOL_AR_REL_GT;
  if (whole) {
    fol_ar_i128 n = side ? fol_thi_floor(&b.c) : fol_thi_ceil(&b.c);
    if (strict && b.c.d == 1) {
      n += side ? -1 : 1;
    }
    b.c = fol_smt_num(n);
  } else if (strict) {
    b.k = fol_smt_num(side ? -1 : 1);
  }
  return fol_smt_bound(z, v, side, &b, fact);
}

// --- terms --------------------------------------------------------------------

static int fol_smt_head_sort(const FolSmt *z, Term t) {
  u32 lab = term_ext(t);
  if (g_fol_ar_hooks.integer_only) {
    return FOL_AR_INT;
  }
  if (g_fol_ar_hooks.real_only) {
    return FOL_AR_REAL;
  }
  if (term_tag(t) == TAG_FVR) {
    return lab < FOL_MAX_VAR ? (int)z->vsort[lab] - 1 : -1;
  }
  if (g_fol_ar_hooks.int_result != NULL && g_fol_ar_hooks.int_result(lab)) {
    return FOL_AR_INT;
  }
  return lab < z->chead ? (int)z->head[lab] - 1 : -1;
}

// Whether that is news.
static u8 fol_smt_learn_sort(FolSmt *z, Term t, int s) {
  u32 lab = term_ext(t);
  if (s >= 0 && term_tag(t) == TAG_FVR && lab < FOL_MAX_VAR && z->vsort[lab] == 0u) {
    z->vsort[lab] = (u8)(s + 1);
    return 1u;
  }
  if (s < 0 || term_tag(t) != TAG_CTR || fol_ar_sym_of(t) != NULL) {
    return 0u;
  }
  if (lab >= z->chead) {
    u32 cap = z->chead ? z->chead : 256u;
    while (cap <= lab) {
      cap *= 2u;
    }
    u8 *h = (u8 *)realloc(z->head, cap);
    if (h == NULL) {
      z->fail = 1u;
      return 0u;
    }
    memset(h + z->chead, 0, cap - z->chead);
    z->head = h;
    z->chead = cap;
  }
  if (z->head[lab] != 0u) {
    return 0u;
  }
  z->head[lab] = (u8)(s + 1);
  return 1u;
}

// An operation names the sort of its arguments.
static void fol_smt_learn_args(FolSmt *z, Term t) {
  const FolArSym *y = fol_ar_sym_of(t);
  for (u32 k = 0u; y != NULL && y->kind == FOL_AR_K_OP && k < term_ctr_n(t); k++) {
    fol_smt_learn_sort(z, term_ctr_at(t, k), y->s);
  }
}

static int fol_smt_term_sort(const FolSmt *z, Term t) {
  const FolArSym *y = fol_ar_sym_of(t);
  if (y != NULL) {
    return y->kind == FOL_AR_K_OP && y->op >= FOL_AR_TOINT && y->op <= FOL_AR_TOREAL
             ? (int)y->op - FOL_AR_TOINT : y->s;
  }
  return fol_smt_head_sort(z, t);
}

// Whether t is of an arithmetic sort.
static u8 fol_smt_arith(Term t) {
  return fol_ar_sym_of(t) != NULL || term_tag(t) == TAG_FVR || !fol_sorted() ||
         fol_head_sort(term_ext(t)) == FOL_LAB_EQ;
}

// The term's index + 1; 0 when it cannot be read.
static u32 fol_smt_term(FolSmt *z, Term t, u32 kind, u32 depth) {
  if ((term_tag(t) != TAG_CTR && term_tag(t) != TAG_FVR) || depth >= CNF_TERM_MAX_DEPTH) {
    return 0u;
  }
  u32 node = fol_scc_term(z->cc, t, kind, 0u);
  if (node == 0u) {
    return 0u;
  }
  fol_smt_node_room(z, node);
  if (z->fail || z->node_term[node] != 0u) {
    return z->fail ? 0u : z->node_term[node];
  }
  u32  n = term_ctr_n(t);
  u32 *kid = (u32 *)malloc(((size_t)n + 1u) * sizeof *kid);
  for (u32 i = 0u; kid != NULL && i < n; i++) {
    u32 k = fol_smt_term(z, term_ctr_at(t, i), 0u, depth + 1u);
    if (k == 0u) {
      free(kid);
      return 0u;
    }
    kid[i] = k - 1u;
  }
  FOL_SMT_GROW(z, z->term, z->cterm, z->nterm + 1u);
  if (z->fail || kid == NULL) {
    free(kid);
    z->fail = 1u;
    return 0u;
  }
  u32 i = z->nterm++;
  z->term[i] = (FolSmtTerm){.t = t, .node = node, .same = i, .form = ~0u, .kid = kid, .nkid = n,
                            .arith = kind == 0u && fol_smt_arith(t), .s = -1};
  z->node_term[node] = i + 1u;
  return i + 1u;
}

static u64 fol_smt_num_key(const FolArNum *x) {
  return cnf_mix64((u64)x->n ^ cnf_mix64((u64)x->d));
}

// The arithmetic term read as k * form + c, once its sort is known.
static u8 fol_smt_read(FolSmt *z, u32 i) {
  FolSmtTerm *t = &z->term[i];
  if (!t->arith) {
    return 0u;
  }
  if (t->s < 0) {
    t->s = fol_smt_term_sort(z, t->t);
  }
  if (t->read) {
    if (t->form != ~0u && t->s == FOL_AR_INT && z->var[t->form].deg > 0u) {
      z->var[t->form].integral = 1u;
    }
    return 1u;
  }
  FolArPoly *p = (FolArPoly *)malloc(sizeof *p);
  if (p == NULL) {
    z->fail = 1u;
    return 0u;
  }
  p->s = t->s;
  p->n = 0u;
  FolArMono one = {.c = {0, 1, 1}, .deg = 0u};
  g_fol_ar_fail = 0u;
  fol_ar_acc(p, t->t, &one, 0u);
  if (g_fol_ar_fail) {
    g_fol_ar_fail = 0u;
    t->arith = 0u;
    free(p);
    return 0u;
  }
  t->form = fol_smt_form(z, p, &t->k, &t->c);
  free(p);
  if (z->fail) {
    return 0u;
  }
  t->read = 1u;
  u64 h = cnf_mix64(t->form) ^ fol_smt_num_key(&t->k) ^ (fol_smt_num_key(&t->c) << 1);
  for (h |= 1u;; h = cnf_mix64(h) | 1u) {
    u8          added;
    u32         o = fol_scc_lookup(z->cc, &z->tk, &z->tv, &z->tcap, &z->ntk, h, i, &added);
    FolSmtTerm *u = &z->term[o];
    if (added || z->cc->oom) {
      break;
    }
    if (u->form == t->form && u->s == t->s && fol_smt_num_cmp(u->k, t->k) == 0 &&
        fol_smt_num_cmp(u->c, t->c) == 0) {
      t->same = o;
      break;
    }
  }
  return 1u;
}

static void fol_smt_collect(FolSmt *z, FolSmtAtom *a, u32 *cap, u32 i) {
  u32 in = (u32)(a - z->atom) + 1u;
  if (z->term[i].in == in) {
    return;
  }
  z->term[i].in = in;
  FOL_SMT_GROW(z, a->sub, *cap, a->n + 1u);
  if (z->fail) {
    return;
  }
  a->sub[a->n++] = i;
  for (u32 k = 0u; k < z->term[i].nkid && !z->fail; k++) {
    fol_smt_collect(z, a, cap, z->term[i].kid[k]);
  }
}

// The atom under key, read on its first use.
static const FolSmtAtom *fol_smt_atom(FolSmt *z, Term atom, u32 key) {
  if (key >= z->natom) {
    u32         n = key + 1u + key / 2u;
    FolSmtAtom *a = (FolSmtAtom *)realloc(z->atom, (size_t)n * sizeof *a);
    if (a == NULL) {
      z->fail = 1u;
      return NULL;
    }
    memset(a + z->natom, 0, (size_t)(n - z->natom) * sizeof *a);
    z->atom = a;
    z->natom = n;
  }
  FolSmtAtom *a = &z->atom[key];
  if (a->known) {
    return a;
  }
  u32 cap = 0u;
  a->atom = atom;
  a->known = 1u;
  u8 split = fol_atom_is_eq(atom) || fol_arith_pred(atom);
  if (!split) {
    a->self = fol_smt_term(z, atom, 1u, 0u);
  }
  for (u32 i = 0u; i < term_ctr_n(atom) && !z->fail; i++) {
    u32 k = fol_smt_term(z, term_ctr_at(atom, i), 0u, 0u);
    if (k != 0u) {
      fol_smt_collect(z, a, &cap, k - 1u);
    }
  }
  return z->fail ? NULL : a;
}

// --- the refutation -----------------------------------------------------------

static u32 fol_smt_fact(FolSmt *z, FolSmtFact f) {
  FOL_SMT_GROW(z, z->fact, z->cfact, z->nfact + 1u);
  if (z->fail) {
    return 0u;
  }
  z->fact[z->nfact] = f;
  z->fact[z->nfact].lemma = -1;
  return z->nfact++;
}

static i32 fol_smt_step(FolSmt *z, u8 rule, const u32 *lits, u32 n, i32 pa, i32 pb) {
  FOL_SMT_GROW(z, z->step, z->cstep, z->nstep + 1u);
  FOL_SMT_GROW(z, z->lit, z->clit, z->nlit + n + 1u);
  if (z->fail) {
    return -1;
  }
  memcpy(z->lit + z->nlit, lits, (size_t)n * sizeof *lits);
  z->step[z->nstep] = (FolSmtStep){z->nlit, n, pa, pb, rule};
  z->nlit += n;
  return (i32)z->nstep++;
}

static u8 fol_smt_step_has(const FolSmt *z, i32 s, u32 lit) {
  const FolSmtStep *p = &z->step[s];
  for (u32 i = 0u; i < p->n; i++) {
    if (z->lit[p->off + i] == lit) {
      return 1u;
    }
  }
  return 0u;
}

// a holds literal 2 * fact + 1 and b its complement 2 * fact, or a as it is.
static i32 fol_smt_resolve(FolSmt *z, i32 a, i32 b, u32 fact) {
  if (a < 0 || b < 0 || !fol_smt_step_has(z, a, 2u * fact + 1u)) {
    return b < 0 ? -1 : a;
  }
  FolSmtStep p = z->step[a], q = z->step[b];
  u32       *l = (u32 *)malloc((size_t)(p.n + q.n + 1u) * sizeof *l), n = 0u;
  if (l == NULL) {
    z->fail = 1u;
    return -1;
  }
  for (u32 i = 0u; i < p.n; i++) {
    if (z->lit[p.off + i] != 2u * fact + 1u) {
      l[n++] = z->lit[p.off + i];
    }
  }
  for (u32 i = 0u; i < q.n; i++) {
    u32 x = z->lit[q.off + i];
    if (x != 2u * fact && !fol_smt_step_has(z, a, x)) {
      l[n++] = x;
    }
  }
  i32 r = fol_smt_step(z, FOL_INF_RESOLVE, l, n, a, b);
  free(l);
  return r;
}

static FolSmtFact fol_smt_pair(u8 kind, u32 a, u32 b) {
  return (FolSmtFact){.kind = kind, .a = a, .b = b};
}

// Whether fact f says that terms a and b are equal.
static u8 fol_smt_says(const FolSmt *z, u32 f, u32 a, u32 b) {
  const FolSmtFact *x = &z->fact[f];
  if (x->kind == FOL_SMT_INPUT) {
    if (x->lit.sign || !fol_atom_is_eq(x->lit.atom)) {
      return 0u;
    }
    Term l = term_ctr_at(x->lit.atom, 0u), r = term_ctr_at(x->lit.atom, 1u);
    Term s = z->term[a].t, t = z->term[b].t;
    return (kbo_eq(l, s) && kbo_eq(r, t)) || (kbo_eq(l, t) && kbo_eq(r, s));
  }
  return (x->kind == FOL_SMT_SAME || x->kind == FOL_SMT_EQUAL) &&
         ((x->a == a && x->b == b) || (x->a == b && x->b == a));
}

static u32 fol_smt_core(FolSmt *z, u32 k) {
  FOL_SMT_GROW(z, z->core, z->ccore, z->neqs + 1u);
  u32 n = z->fail ? 0u : fol_scc_core(z->cc, k, z->core, z->ccore);
  z->fail |= n == 0u;
  return n;
}

// The clause ~core, with fact added when it is no premise.
static i32 fol_smt_cong_step(FolSmt *z, u32 n, u32 goal) {
  u32 *l = (u32 *)malloc(((size_t)n + 1u) * sizeof *l);
  if (l == NULL) {
    z->fail = 1u;
    return -1;
  }
  for (u32 i = 0u; i < n; i++) {
    l[i] = 2u * (u32)z->core[i] + 1u;
  }
  if (goal != ~0u) {
    l[n] = 2u * goal;
  }
  i32 s = fol_smt_step(z, FOL_INF_CC, l, n + (goal != ~0u), -1, -1);
  free(l);
  return s;
}

// Resolves the facts that have a proof with it.
static i32 fol_smt_drop_proved(FolSmt *z, i32 s) {
  for (u32 i = 0u; s >= 0 && i < z->step[s].n;) {
    u32 x = z->lit[z->step[s].off + i], f = x / 2u;
    if ((x & 1u) && z->fact[f].kind == FOL_SMT_SAME && z->fact[f].lemma < 0) {
      u32 pos = x - 1u;
      z->fact[f].lemma = fol_smt_step(z, FOL_INF_ARITH, &pos, 1u, -1, -1);
    }
    if ((x & 1u) && z->fact[f].lemma >= 0) {
      s = fol_smt_resolve(z, s, z->fact[f].lemma, f);
      i = 0u;
    } else {
      i++;
    }
  }
  return s;
}

// The clause that the facts in cf conflict, or give the fact goal: the
// closure proves the equations it lent.
static i32 fol_smt_arith_step(FolSmt *z, u32 goal) {
  u32  n = z->ncf;
  u32 *l = (u32 *)malloc(((size_t)n + 2u) * sizeof *l);
  i32 *why = (i32 *)malloc(((size_t)n + 1u) * sizeof *why);
  i32  s = -1;
  if (l == NULL || why == NULL) {
    z->fail = 1u;
    goto done;
  }
  u32 m = 0u;
  for (u32 i = 0u; i < n; i++) {
    u32 f = z->cf[i];
    i32 w = -1;
    if (z->fact[f].kind == FOL_SMT_CONG) {
      z->cc->nunsat = 0u;
      fol_scc_eq_push(z->cc, &z->cc->unsat, &z->cc->nunsat, &z->cc->cunsat,
                      (FolSccEq){z->term[z->fact[f].a].node, z->term[z->fact[f].b].node, -1});
      u32 k = fol_smt_core(z, 0u);
      if (z->fail) {
        goto done;
      }
      if (k == 1u && fol_smt_says(z, (u32)z->core[0], z->fact[f].a, z->fact[f].b)) {
        f = (u32)z->core[0];
      } else {
        w = fol_smt_cong_step(z, k, f);
      }
    }
    u8 seen = 0u;
    for (u32 j = 0u; j < m && !seen; j++) {
      seen = l[j] == 2u * f + 1u;
    }
    if (!seen) {
      why[m] = w;
      l[m++] = 2u * f + 1u;
    }
  }
  l[m] = 2u * goal;
  s = fol_smt_step(z, FOL_INF_ARITH, l, m + (goal != ~0u), -1, -1);
  for (u32 i = 0u; i < m && s >= 0; i++) {
    if (why[i] >= 0) {
      s = fol_smt_resolve(z, s, why[i], l[i] / 2u);
    }
  }
  s = fol_smt_drop_proved(z, s);
done:
  free(l);
  free(why);
  return z->fail ? -1 : s;
}

static void fol_smt_mono_of(const FolSmt *z, u32 v, FolArNum c, FolArMono *m) {
  *m = (FolArMono){.c = c, .deg = z->var[v].deg};
  memcpy(m->at, z->var[v].at, sizeof m->at);
}

// A monomial, or the sum that a form stands for.
static Term fol_smt_var_term(const FolSmt *z, u32 v, int s) {
  const FolSmtVar *x = &z->var[v];
  FolArMono        m;
  if (x->deg > 0u) {
    fol_smt_mono_of(z, v, (FolArNum){s, 1, 1}, &m);
    return fol_ar_mono_term(&m, s);
  }
  FolArPoly *p = (FolArPoly *)malloc(sizeof *p);
  if (p == NULL) {
    return 0;
  }
  p->s = s;
  p->n = 0u;
  for (u32 i = 0u; i < x->ndef; i++) {
    fol_smt_mono_of(z, x->def[i].v, (FolArNum){s, x->def[i].a, 1}, &m);
    fol_ar_add_mono(p, &m);
  }
  Term t = fol_ar_poly_term(p);
  free(p);
  return t;
}

static int fol_smt_var_sort(const FolSmt *z, u32 v) {
  const FolSmtVar *x = &z->var[z->var[v].deg > 0u ? v : z->var[v].def[0].v];
  return x->integral ? FOL_AR_INT : x->s;
}

// The literal of a fact, built on demand.
static FolLit fol_smt_fact_lit(FolSmt *z, u32 f) {
  FolSmtFact *x = &z->fact[f];
  if (x->kind == FOL_SMT_INPUT || x->lit.atom != 0) {
    return x->lit;
  }
  if (x->kind == FOL_SMT_BELOW || x->kind == FOL_SMT_ABOVE) {
    int      s = fol_smt_var_sort(z, x->a);
    FolArNum n = x->num;
    n.s = s;
    Term t = fol_smt_var_term(z, x->a, s), k = fol_ar_num_term(&n);
    x->lit.atom = t == 0 || k == 0 ? 0
                : x->kind == FOL_SMT_BELOW ? fol_ar_app(FOL_AR_LESS, s, t, k) : fol_ar_app(FOL_AR_LESS, s, k, t);
  } else {
    Term k[2] = {z->term[x->a].t, z->term[x->b].t};
    x->lit.atom = x->kind == FOL_SMT_LESS ? fol_ar_app(FOL_AR_LESS, z->term[x->a].s, k[0], k[1])
                                          : term_new_ctr(FOL_LAB_EQ, k, 2u);
  }
  z->fail |= x->lit.atom == 0;
  return x->lit;
}

// --- the search ---------------------------------------------------------------

// a - b rel 0.
static int fol_smt_assert_diff(FolSmt *z, u32 a, u32 b, u8 rel, u32 fact) {
  FolArPoly *p = (FolArPoly *)malloc(sizeof *p);
  if (p == NULL) {
    z->fail = 1u;
    return -1;
  }
  int s = z->term[a].s < 0 ? z->term[b].s : z->term[a].s;
  g_fol_ar_fail = 0u;
  // A sort that is only known to be arithmetic reads as the reals.
  int r = fol_ar_diff_in(p, z->term[a].t, z->term[b].t, s < 0 ? FOL_AR_REAL : s)
            ? fol_smt_assert(z, p, rel, fact) : -1;
  free(p);
  return r;
}

// Brings the closure to the facts in eqs and lends its equations to the
// tableau: 1, 0 with conf, or -1.
static int fol_smt_close(FolSmt *z) {
  FolScc *cc = z->cc;
  if (z->eqs_in > z->neqs) {
    fol_scc_reset(cc);
    z->eqs_in = 0u;
  }
  u8 grew = z->eqs_in < z->neqs || cc->npend > 0u;
  while (z->eqs_in < z->neqs) {
    u32               f = z->eqs[z->eqs_in++];
    const FolSmtFact *x = &z->fact[f];
    if (x->kind == FOL_SMT_INPUT) {
      fol_scc_add(cc, x->lit, (i32)f);
    } else {
      fol_scc_eq_push(cc, &cc->pend, &cc->npend, &cc->cpend,
                      (FolSccEq){z->term[x->a].node, z->term[x->b].node, (i32)f});
    }
  }
  if (!grew) {
    return 1;
  }
  cc->nunsat = 0u;
  u8 bad = fol_scc_unsat(cc);
  if (cc->oom) {
    z->fail = 1u;
    return -1;
  }
  if (bad) {
    u32 best = 0u, size = ~0u, n = cc->nunsat < 8u ? cc->nunsat : 8u;
    for (u32 k = 0u; k < n && !z->fail; k++) {
      u32 m = fol_smt_core(z, k);
      if (m < size) {
        size = m;
        best = k;
      }
    }
    u32 m = z->fail ? 0u : fol_smt_core(z, best);
    z->conf = z->fail ? -1 : fol_smt_drop_proved(z, fol_smt_cong_step(z, m, ~0u));
    return z->conf < 0 ? -1 : 0;
  }
  // One equation per class member, to the first member.
  u32 *first = (u32 *)calloc((size_t)cc->n + 1u, sizeof *first);
  if (first == NULL) {
    z->fail = 1u;
    return -1;
  }
  int r = 1;
  for (u32 i = 0u; i < z->nlive && r == 1; i++) {
    u32 t = z->live[i];
    if (!z->term[t].read) {
      continue;
    }
    u32 c = fol_scc_deref(cc, z->term[t].node);
    if (first[c] == 0u) {
      first[c] = t + 1u;
    } else if (z->term[first[c] - 1u].same != z->term[t].same) {
      u32 f = fol_smt_fact(z, fol_smt_pair(FOL_SMT_CONG, first[c] - 1u, t));
      r = z->fail ? -1 : fol_smt_assert_diff(z, first[c] - 1u, t, FOL_AR_REL_EQ, f);
    }
  }
  free(first);
  if (r == 0) {
    z->conf = fol_smt_arith_step(z, ~0u);
    r = z->conf < 0 ? -1 : 0;
  }
  return r;
}

static FolSmtVal fol_smt_value(const FolSmt *z, u32 t) {
  const FolSmtTerm *x = &z->term[t];
  FolSmtVal         v = {x->c, fol_smt_num(0)};
  return x->form == ~0u ? v : fol_smt_axpy(v, x->k, &z->var[x->form].val);
}

static u8 fol_smt_equal(const FolSmt *z, u32 a, u32 b) {
  FolSmtVal x = fol_smt_value(z, a), y = fol_smt_value(z, b);
  return fol_smt_cmp(&x, &y) == 0;
}

static int fol_smt_key_cmp(const void *a, const void *b) {
  const FolSmtKey *x = (const FolSmtKey *)a, *y = (const FolSmtKey *)b;
  return x->h != y->h ? (x->h > y->h) - (x->h < y->h) : (x->term > y->term) - (x->term < y->term);
}

// Two applications of one symbol in different classes whose arguments the
// model makes equal: *u and *v are arguments it only equates by value.
static u8 fol_smt_congruent(FolSmt *z, u32 *u, u32 *v) {
  FOL_SMT_GROW(z, z->key, z->ckey, z->napp + 1u);
  if (z->fail) {
    return 0u;
  }
  for (u32 i = 0u; i < z->napp; i++) {
    const FolSmtTerm *t = &z->term[z->app[i]];
    u64               h = cnf_mix64(((u64)term_ext(t->t) << 8) ^ t->nkid);
    for (u32 k = 0u; k < t->nkid; k++) {
      const FolSmtTerm *a = &z->term[t->kid[k]];
      if (a->read) {
        FolSmtVal x = fol_smt_value(z, t->kid[k]);
        h = cnf_mix64(h ^ fol_smt_num_key(&x.c) ^ (fol_smt_num_key(&x.k) << 1));
      } else {
        h = cnf_mix64(h ^ fol_scc_deref(z->cc, a->node));
      }
    }
    z->key[i] = (FolSmtKey){h, z->app[i]};
  }
  qsort(z->key, z->napp, sizeof *z->key, fol_smt_key_cmp);
  for (u32 i = 0u; i < z->napp; i++) {
    const FolSmtTerm *p = &z->term[z->key[i].term];
    for (u32 j = i + 1u; j < z->napp && z->key[j].h == z->key[i].h; j++) {
      const FolSmtTerm *q = &z->term[z->key[j].term];
      if (term_ext(p->t) != term_ext(q->t) || p->nkid != q->nkid ||
          fol_scc_deref(z->cc, p->node) == fol_scc_deref(z->cc, q->node)) {
        continue;
      }
      u32 a = ~0u, k = 0u;
      for (; k < p->nkid; k++) {
        const FolSmtTerm *x = &z->term[p->kid[k]], *y = &z->term[q->kid[k]];
        if (fol_scc_deref(z->cc, x->node) == fol_scc_deref(z->cc, y->node)) {
          continue;
        }
        if (!x->read || !y->read || (x->s < 0 && y->s < 0) ||
            !fol_smt_equal(z, p->kid[k], q->kid[k])) {
          break;
        }
        a = a == ~0u ? k : a;
      }
      if (k == p->nkid && a != ~0u) {
        *u = p->kid[a];
        *v = q->kid[a];
        // The two fill one argument place, so they share its sort.
        fol_smt_learn_sort(z, z->term[*u].t, z->term[*v].s);
        fol_smt_learn_sort(z, z->term[*v].t, z->term[*u].s);
        return fol_smt_read(z, *u) && fol_smt_read(z, *v) && z->term[*u].s >= 0 &&
               z->term[*v].s >= 0;
      }
    }
  }
  return 0u;
}

static int fol_smt_search(FolSmt *z, u32 depth);

// One alternative of a split: 1 and -1 end the search, 0 leaves conf.
static int fol_smt_try(FolSmt *z, u32 f, u32 depth) {
  FolSmtFact *x = &z->fact[f];
  u32         mark = z->nundo, neqs = z->neqs;
  int         r = 1;
  if (x->kind == FOL_SMT_BELOW || x->kind == FOL_SMT_ABOVE) {
    u32       side = x->kind == FOL_SMT_BELOW;
    u8        whole = fol_smt_integral(z, x->a);
    FolArNum  step = fol_smt_num(side ? -1 : 1);
    FolSmtVal b = {whole ? fol_smt_add(x->num, step) : x->num, whole ? fol_smt_num(0) : step};
    r = fol_smt_bound(z, x->a, side, &b, f);
  } else if (x->kind == FOL_SMT_LESS) {
    r = fol_smt_assert_diff(z, x->b, x->a, FOL_AR_REL_GT, f);
  } else if (x->kind == FOL_SMT_LEMMA) {
    FolSmtVal b = {x->num, fol_smt_num(0)};
    r = fol_smt_bound(z, x->a, 0u, &b, f);
    r = r == 1 ? fol_smt_bound(z, x->a, 1u, &b, f) : r;
  } else {
    FOL_SMT_GROW(z, z->eqs, z->ceqs, z->neqs + 1u);
    if (z->fail) {
      return -1;
    }
    z->eqs[z->neqs++] = f;
  }
  if (r == 0) {
    z->conf = fol_smt_arith_step(z, ~0u);
    r = z->conf < 0 ? -1 : 0;
  } else if (r == 1) {
    r = fol_smt_search(z, depth + 1u);
  }
  if (r == 0) {
    fol_smt_undo(z, mark);
    if (z->neqs > neqs) {
      z->neqs = neqs;
      if (fol_smt_close(z) != 1) {
        r = -1;
      }
    }
  }
  return r;
}

// --- products -----------------------------------------------------------------
//
// A product x * y is one unknown of the tableau.  Where the model gives it
// another value than its factors do, a lemma the model breaks is added: the
// product of a bound on x and one on y, or of x - a and x - b for a square;
// with x fixed the product is linear.  x may be a difference u - v, where
// u * y and v * y stand in another order than their factors do.  Failing
// that the search splits on the sign of a factor, on the order of u and v,
// or on the value of an integer factor.

// (x0 - x1) * y = m0 - m1, with x1 = m1 = ~0 for one product.
typedef struct {
  u32 m[2], x[2], y;
  u32 f;                 // the variable of x0 - x1
} FolSmtProd;

// The best bound of v on side: its own, or what its row gives; the facts
// behind it in cf.
static u8 fol_smt_implied(FolSmt *z, u32 v, u32 side, FolArNum *b) {
  const FolSmtVar *x = &z->var[v];
  u8               own = x->why[side] >= 0;
  z->ncf = 0u;
  if (x->row != 0u) {
    const FolSmtRow *q = &z->row[x->row - 1u];
    fol_ar_i128      d = q->c[fol_smt_find(q, v)].a;
    FolArNum         sum = fol_smt_num(0);
    u32              i = 0u;
    for (; i < q->n; i++) {
      if (q->c[i].v == v) {
        continue;
      }
      const FolSmtVar *y = &z->var[q->c[i].v];
      u32              up = ((q->c[i].a < 0) != (d < 0)) == (side == 1u);
      if (y->why[up] < 0) {
        break;
      }
      FolArNum k = fol_smt_div(fol_smt_num(-q->c[i].a), fol_smt_num(d));
      sum = fol_smt_add(sum, fol_smt_mul(k, y->bound[up].c));
      fol_smt_blame(z, y->why[up]);
    }
    if (i == q->n && fol_smt_integral(z, v)) {
      sum = fol_smt_num(side ? fol_thi_floor(&sum) : fol_thi_ceil(&sum));
    }
    if (i == q->n && (!own || fol_smt_num_cmp(sum, x->bound[side].c) * (side ? -1 : 1) > 0)) {
      *b = sum;
      return !z->fail && !g_fol_ar_fail;
    }
  }
  z->ncf = 0u;
  if (own) {
    fol_smt_blame(z, x->why[side]);
    *b = x->bound[side].c;
  }
  return own && !z->fail && !g_fol_ar_fail;
}

static u32 fol_smt_lemma_fact(FolSmt *z, Term atom, u8 sign) {
  z->fail |= atom == 0;
  return fol_smt_fact(z, (FolSmtFact){.kind = FOL_SMT_LEMMA, .lit = {.atom = atom, .sign = sign}});
}

// The fact v >= b, or v <= b, from the facts in cf.
static u32 fol_smt_bound_fact(FolSmt *z, u32 v, u32 side, FolArNum b, int s) {
  b.s = s;
  Term t = fol_smt_var_term(z, v, s), k = fol_ar_num_term(&b);
  Term a = t == 0 || k == 0 ? 0 : fol_ar_app(FOL_AR_LESS, s, side ? k : t, side ? t : k);
  if (a != 0 && z->ncf == 1u && z->fact[z->cf[0]].kind != FOL_SMT_CONG) {
    FolLit l = fol_smt_fact_lit(z, z->cf[0]);
    if (l.sign && kbo_eq(l.atom, a)) {
      return z->cf[0];
    }
  }
  u32 f = fol_smt_lemma_fact(z, a, 1u);
  if (!z->fail) {
    i32 lemma = fol_smt_arith_step(z, f);
    z->fact[f].lemma = lemma;
    z->fail |= lemma < 0;
  }
  return f;
}

// Adds p rel 0 (rel >= or =) with the nonlinear lemma that n premises give
// it: 2 added, 0 a conflict in conf, -1.
static int fol_smt_product_lemma(FolSmt *z, FolArPoly *p, u8 rel, const u32 *prem, u32 n) {
  FolArNum zero = {p->s, 0, 1};
  Term     t = fol_ar_poly_term(p), o = fol_ar_num_term(&zero);
  Term     k[2] = {t, o};
  Term     a = t == 0 || o == 0 ? 0
             : rel == FOL_AR_REL_EQ ? term_new_ctr(FOL_LAB_EQ, k, 2u) : fol_ar_app(FOL_AR_LESS, p->s, t, o);
  u32      f = fol_smt_lemma_fact(z, a, rel != FOL_AR_REL_EQ);
  u32      l[3];
  for (u32 i = 0u; i < n; i++) {
    l[i] = 2u * prem[i] + 1u;
  }
  l[n] = 2u * f;
  if (z->fail) {
    return -1;
  }
  z->fact[f].lemma = fol_smt_drop_proved(z, fol_smt_step(z, FOL_INF_ARITH, l, n + 1u, -1, -1));
  int r = z->fact[f].lemma < 0 ? -1 : fol_smt_assert(z, p, rel, f);
  if (r == 0) {
    z->conf = fol_smt_arith_step(z, ~0u);
    return z->conf < 0 ? -1 : 0;
  }
  return r == 1 ? 2 : r;
}

static FolArNum fol_smt_neg(FolArNum a) {
  a.n = -a.n;
  return a;
}

// c0 * (m0 - m1) + c1 * (x0 - x1) + c2 * y + c3.
static void fol_smt_plane(const FolSmt *z, FolArPoly *p, int s, const FolSmtProd *q, const FolArNum *c) {
  const u32      v[6] = {q->m[0], q->m[1], q->x[0], q->x[1], q->y, ~0u};
  const FolArNum k[6] = {c[0], fol_smt_neg(c[0]), c[1], fol_smt_neg(c[1]), c[2], c[3]};
  p->s = s;
  p->n = 0u;
  for (u32 i = 0u; i < 6u; i++) {
    FolArMono m = {.c = k[i], .deg = 0u};
    if (v[i] != ~0u) {
      fol_smt_mono_of(z, v[i], k[i], &m);
    } else if (i < 5u) {
      continue;
    }
    m.c.s = s;
    fol_ar_add_mono(p, &m);
  }
}

// The lemma that the bounds b of the two factors of q give and the model
// breaks: 1 none, 2 added, 0, -1.
static int fol_smt_bound_lemma(FolSmt *z, FolArPoly *p, int s, const FolSmtProd *q, FolArNum b[2][2], u8 has[2][2]) {
  const u32 v[2] = {q->f, q->y};
  FolArNum  x = z->var[q->f].val.c, y = z->var[q->y].val.c, w = z->var[q->m[0]].val.c, t;
  if (q->m[1] != ~0u) {
    w = fol_smt_add(w, fol_smt_neg(z->var[q->m[1]].val.c));
  }
  for (u32 i = 0u; i < 2u; i++) {
    for (u32 side = 0u; side < 2u; side++) {
      has[i][side] = fol_smt_implied(z, v[i], side, &b[i][side]);
    }
  }
  if (z->fail || g_fol_ar_fail) {
    return -1;
  }
  for (u32 i = 0u; i < 2u; i++) {
    if (has[i][0] && has[i][1] && fol_smt_num_cmp(b[i][0], b[i][1]) == 0) {
      FolArNum c[4] = {fol_smt_num(1), fol_smt_num(0), fol_smt_num(0), fol_smt_num(0)};
      c[2u - i] = fol_smt_neg(b[i][0]);
      u32 prem[2];
      for (u32 side = 0u; side < 2u; side++) {
        fol_smt_implied(z, v[i], side, &t);
        prem[side] = fol_smt_bound_fact(z, v[i], side, b[i][0], s);
      }
      fol_smt_plane(z, p, s, q, c);
      return z->fail ? -1 : fol_smt_product_lemma(z, p, FOL_AR_REL_EQ, prem, 2u);
    }
  }
  for (u32 g = 0u; g < 4u; g++) {
    u32 i = g & 1u, j = g >> 1;
    if (!has[0][i] || !has[1][j]) {
      continue;
    }
    // (x - bx) (y - by), or its negation when one of them is an upper bound.
    FolArNum sg = fol_smt_num(i == j ? 1 : -1);
    FolArNum c[4] = {sg, fol_smt_neg(fol_smt_mul(sg, b[1][j])), fol_smt_neg(fol_smt_mul(sg, b[0][i])),
                     fol_smt_mul(sg, fol_smt_mul(b[0][i], b[1][j]))};
    FolArNum at = fol_smt_add(fol_smt_add(fol_smt_mul(c[0], w), fol_smt_mul(c[1], x)),
                              fol_smt_add(fol_smt_mul(c[2], y), c[3]));
    if (at.n < 0) {
      u32 prem[2];
      fol_smt_implied(z, v[0], i, &t);
      prem[0] = fol_smt_bound_fact(z, v[0], i, b[0][i], s);
      fol_smt_implied(z, v[1], j, &t);
      prem[1] = fol_smt_bound_fact(z, v[1], j, b[1][j], s);
      fol_smt_plane(z, p, s, q, c);
      return z->fail ? -1 : fol_smt_product_lemma(z, p, FOL_AR_REL_GE, prem, prem[0] == prem[1] ? 1u : 2u);
    }
  }
  return 1;
}

// Whether bounds b leave the sign of a factor open.
static u8 fol_smt_sign_open(const FolArNum *b, const u8 *has) {
  return (!has[0] || b[0].n < 0) && (!has[1] || b[1].n > 0);
}

enum { FOL_SMT_CUT_VALUE = 1u, FOL_SMT_CUT_ORDER, FOL_SMT_CUT_SIGN };

// One lemma for product m: 1 none is broken, 2 added, 0, -1; *cut is what
// to split when only that is left, by *rank at its value or at zero.
static int fol_smt_product(FolSmt *z, FolArPoly *p, u32 m, u32 *cut, u32 *rank) {
  int       s = z->var[m].integral ? FOL_AR_INT : z->var[m].s;
  FolArMono one, rest;
  fol_smt_mono_of(z, m, fol_smt_num(1), &one);
  rest = one;
  one.deg = 1u;
  rest.deg--;
  memmove(rest.at, rest.at + 1, (size_t)rest.deg * sizeof *rest.at);
  FolSmtProd q = {.m = {m, ~0u}, .x = {fol_smt_mono(z, &one, s), ~0u}};
  q.f = q.x[0];
  q.y = z->fail ? 0u : fol_smt_mono(z, &rest, s);
  if (z->fail) {
    return -1;
  }
  const u32 v[2] = {q.f, q.y};
  z->var[v[0]].live = z->var[v[1]].live = z->call;
  FolArNum x = z->var[v[0]].val.c, w = z->var[m].val.c;
  if (fol_smt_num_cmp(w, fol_smt_mul(x, z->var[v[1]].val.c)) == 0) {
    return 1;
  }
  FolArNum b[2][2];
  u8       has[2][2];
  int      r = fol_smt_bound_lemma(z, p, s, &q, b, has);
  if (r != 1) {
    return r;
  }
  if (v[0] == v[1]) {
    // (x - a) (x - a') >= 0 for a' = a, or the next integer.
    FolArNum a = s == FOL_AR_INT ? fol_smt_num(fol_thi_floor(&x)) : x;
    FolArNum o = s == FOL_AR_INT ? fol_smt_add(a, fol_smt_num(1)) : a;
    FolArNum c[4] = {fol_smt_num(1), fol_smt_neg(fol_smt_add(a, o)), fol_smt_num(0), fol_smt_mul(a, o)};
    FolArNum at = fol_smt_add(fol_smt_add(w, fol_smt_mul(c[1], x)), c[3]);
    if (at.n < 0) {
      fol_smt_plane(z, p, s, &q, c);
      return fol_smt_product_lemma(z, p, FOL_AR_REL_GE, NULL, 0u);
    }
  }
  for (u32 i = 0u; i < 2u; i++) {
    if (fol_smt_sign_open(b[i], has[i]) && *rank < FOL_SMT_CUT_SIGN) {
      *cut = v[i];
      *rank = FOL_SMT_CUT_SIGN;
    } else if (s == FOL_AR_INT && z->var[v[i]].val.c.d == 1 && *rank < FOL_SMT_CUT_VALUE) {
      *cut = v[i];
      *rank = FOL_SMT_CUT_VALUE;
    }
  }
  return 1;
}

static int fol_smt_sign(FolArNum a) {
  return (a.n > 0) - (a.n < 0);
}

// Products m0 = u * y and m1 = v * y, the sign of y known, that stand in
// another order in the model than u and v: as fol_smt_product.
static int fol_smt_order(FolSmt *z, FolArPoly *p, u32 m0, u32 m1, u32 *cut, u32 *rank) {
  int       s = z->var[m0].integral ? FOL_AR_INT : z->var[m0].s;
  FolArMono a, b;
  fol_smt_mono_of(z, m0, fol_smt_num(1), &a);
  fol_smt_mono_of(z, m1, fol_smt_num(1), &b);
  for (u32 k = 0u; k < 4u; k++) {
    u32 i = k & 1u, j = k >> 1;
    if (!kbo_eq(a.at[i], b.at[j]) || kbo_eq(a.at[1u - i], b.at[1u - j])) {
      continue;
    }
    FolArMono y = {.c = a.c, .deg = 1u, .at = {a.at[i]}};
    FolArMono u = {.c = a.c, .deg = 1u, .at = {a.at[1u - i]}}, v = {.c = a.c, .deg = 1u, .at = {b.at[1u - j]}};
    FolSmtProd q = {.m = {m0, m1}, .y = fol_smt_mono(z, &y, s)};
    q.x[0] = z->fail ? 0u : fol_smt_mono(z, &u, s);
    q.x[1] = z->fail ? 0u : fol_smt_mono(z, &v, s);
    if (z->fail) {
      return -1;
    }
    FolArNum d = fol_smt_add(z->var[q.x[0]].val.c, fol_smt_neg(z->var[q.x[1]].val.c));
    FolArNum w = fol_smt_add(z->var[m0].val.c, fol_smt_neg(z->var[m1].val.c)), g;
    int      side = fol_smt_sign(z->var[q.y].val.c);
    if (side == 0) {
      // Zero in this model: the bounds of y may still leave it one sign.
      side = fol_smt_implied(z, q.y, 0u, &g) && g.n >= 0 ? 1 : fol_smt_implied(z, q.y, 1u, &g) && g.n <= 0 ? -1 : 0;
    }
    if (side == 0 || fol_smt_sign(d) * side == fol_smt_sign(w) ||
        !fol_smt_implied(z, q.y, side < 0, &g) || fol_smt_sign(g) * side < 0) {
      continue;
    }
    p->s = s;
    p->n = 0u;
    u.c.s = v.c.s = s;
    v.c.n = -1;
    fol_ar_add_mono(p, &u);
    fol_ar_add_mono(p, &v);
    FolArNum c;
    q.f = fol_smt_form(z, p, &g, &c);
    if (z->fail || q.f == ~0u) {
      return -1;
    }
    if (g.n < 0) {
      q = (FolSmtProd){{m1, m0}, {q.x[1], q.x[0]}, q.y, q.f};
    }
    fol_smt_live(z, q.f);
    FolArNum lim[2][2];
    u8       has[2][2];
    int      r = fol_smt_bound_lemma(z, p, s, &q, lim, has);
    if (r != 1) {
      return r;
    }
    if (fol_smt_sign_open(lim[0], has[0]) && *rank < FOL_SMT_CUT_ORDER) {
      *cut = q.f;
      *rank = FOL_SMT_CUT_ORDER;
    }
  }
  return 1;
}

static int fol_smt_split(FolSmt *z, const u32 *alt, u32 n, i32 given, u32 depth);

// The products of this call: 1 nothing to do, 2 lemmas added, 3 the
// search went on in a split and *res is its result, 0, -1.
static int fol_smt_products(FolSmt *z, u32 depth, int *res) {
  u32        cut = ~0u, rank = 0u, two[FOL_SMT_PRODUCTS], n = 0u;
  int        r = 1;
  FolArPoly *p = NULL;
  for (u32 v = 0u; v < z->nvar && (r == 1 || r == 2); v++) {
    if (z->var[v].deg < 2u || z->var[v].live != z->call) {
      continue;
    }
    if (p == NULL && (p = (FolArPoly *)malloc(sizeof *p)) == NULL) {
      return -1;
    }
    if (z->var[v].deg == 2u && n < FOL_SMT_PRODUCTS) {
      two[n++] = v;
    }
    int q = fol_smt_product(z, p, v, &cut, &rank);
    r = q == 1 ? r : q;
  }
  for (u32 i = 1u; i < n && r == 1; i++) {
    for (u32 j = 0u; j < i && r == 1; j++) {
      r = fol_smt_order(z, p, two[j], two[i], &cut, &rank);
    }
  }
  free(p);
  if (r != 1 || cut == ~0u || z->cases >= FOL_SMT_CASES) {
    return r;
  }
  z->cases++;
  z->splits[1]++;
  FolArNum a = rank == FOL_SMT_CUT_VALUE ? z->var[cut].val.c : fol_smt_num(0), o = a;
  int      s = fol_smt_var_sort(z, cut);
  o.s = s;
  Term k[2] = {fol_smt_var_term(z, cut, s), fol_ar_num_term(&o)};
  u32  alt[3];
  alt[0] = fol_smt_fact(z, (FolSmtFact){.kind = FOL_SMT_BELOW, .a = cut, .num = a});
  alt[1] = fol_smt_fact(z, (FolSmtFact){.kind = FOL_SMT_ABOVE, .a = cut, .num = a});
  alt[2] = fol_smt_lemma_fact(z, k[0] == 0 || k[1] == 0 ? 0 : term_new_ctr(FOL_LAB_EQ, k, 2u), 0u);
  if (z->fail) {
    return -1;
  }
  z->fact[alt[2]].a = cut;
  z->fact[alt[2]].num = a;
  *res = fol_smt_split(z, alt, 3u, -1, depth);
  return 3;
}

static int fol_smt_split(FolSmt *z, const u32 *alt, u32 n, i32 given, u32 depth) {
  u32 lits[4];
  for (u32 i = 0u; i < n; i++) {
    lits[i] = 2u * alt[i];
  }
  // The input disequality given refutes the case of equality.
  if (given >= 0) {
    lits[n] = 2u * (u32)given + 1u;
  }
  i32 s = fol_smt_step(z, FOL_INF_ARITH, lits, n + (given >= 0), -1, -1);
  for (u32 i = 0u; i < n; i++) {
    int r = fol_smt_try(z, alt[i], depth);
    if (r != 0) {
      return r;
    }
    if (!fol_smt_step_has(z, z->conf, 2u * alt[i] + 1u)) {
      return 0;
    }
    s = fol_smt_resolve(z, z->conf, s, alt[i]);
    if (s < 0) {
      return -1;
    }
  }
  z->conf = s;
  return 0;
}

static int fol_smt_search(FolSmt *z, u32 depth) {
  if (z->nodes++ >= FOL_SMT_NODES || depth >= FOL_SMT_DEPTH) {
    z->late++;
    return -1;
  }
  int r = fol_smt_close(z);
  if (r != 1) {
    return r;
  }
  u32 rounds = 0u;
again:
  r = fol_smt_simplex(z);
  if (r == 0) {
    z->conf = fol_smt_arith_step(z, ~0u);
    return z->conf < 0 ? -1 : 0;
  }
  if (r < 0) {
    return r;
  }
  u32 alt[3];
  for (u32 q = 0u; q < z->nrow; q++) {
    u32              v = z->row[q].basic;
    const FolSmtVar *x = &z->var[v];
    if (x->deg == 0u || !x->integral || x->live != z->call || x->val.c.d == 1) {
      continue;
    }
    fol_ar_i128 n = fol_thi_floor(&x->val.c);
    alt[0] = fol_smt_fact(z, (FolSmtFact){.kind = FOL_SMT_BELOW, .a = v, .num = fol_smt_num(n + 1)});
    alt[1] = fol_smt_fact(z, (FolSmtFact){.kind = FOL_SMT_ABOVE, .a = v, .num = fol_smt_num(n)});
    z->splits[0]++;
    return z->fail ? -1 : fol_smt_split(z, alt, 2u, -1, depth);
  }
  if (rounds++ < FOL_SMT_ROUNDS) {
    int res = 1;
    r = fol_smt_products(z, depth, &res);
    if (r == 2) {
      goto again;
    }
    if (r != 1) {
      return r == 3 ? res : r;
    }
  }
  u32 u = 0u, v = 0u;
  i32 given = -1;
  for (u32 i = 0u; i < z->neqs && given < 0; i++) {
    const FolSmtFact *x = &z->fact[z->eqs[i]];
    if (x->kind == FOL_SMT_INPUT && x->lit.sign && fol_atom_is_eq(x->lit.atom) && x->b != 0u &&
        z->term[x->a].read && z->term[x->b - 1u].read && z->term[x->a].s >= 0 &&
        fol_smt_equal(z, x->a, x->b - 1u)) {
      given = (i32)z->eqs[i];
      u = x->a;
      v = x->b - 1u;
    }
  }
  if (given < 0 && !fol_smt_congruent(z, &u, &v)) {
    return z->fail || g_fol_ar_fail ? -1 : 1;
  }
  z->splits[given >= 0 ? 2 : 3]++;
  alt[0] = fol_smt_fact(z, fol_smt_pair(FOL_SMT_LESS, u, v));
  alt[1] = fol_smt_fact(z, fol_smt_pair(FOL_SMT_LESS, v, u));
  alt[2] = given >= 0 ? 0u : fol_smt_fact(z, fol_smt_pair(FOL_SMT_EQUAL, u, v));
  return z->fail ? -1 : fol_smt_split(z, alt, given >= 0 ? 2u : 3u, given, depth);
}

// Whether congruence of t is more than what its linear form says.
static u8 fol_smt_opaque(const FolSmtTerm *t) {
  const FolArSym *y = fol_ar_sym_of(t->t);
  if (t->nkid == 0u || y == NULL) {
    return t->nkid > 0u;
  }
  if (y->op == FOL_AR_PROD || y->op == FOL_AR_QUOT) {
    return fol_ar_num_of(term_ctr_at(t->t, 1u)) == NULL &&
           (y->op == FOL_AR_QUOT || fol_ar_num_of(term_ctr_at(t->t, 0u)) == NULL);
  }
  return y->op != FOL_AR_SUM && y->op != FOL_AR_NEG && y->op != FOL_AR_SCALE;
}

static void fol_smt_use(FolSmt *z, u32 t) {
  FolSmtTerm *x = &z->term[t];
  if (x->live == z->call) {
    return;
  }
  x->live = z->call;
  FOL_SMT_GROW(z, z->live, z->clive, z->nlive + 1u);
  FOL_SMT_GROW(z, z->app, z->capp, z->napp + 1u);
  if (z->fail) {
    return;
  }
  z->live[z->nlive++] = t;
  if (fol_smt_opaque(x)) {
    z->app[z->napp++] = t;
  }
}

// Ground literals lits[0..n), the atom of lits[i] under key keys[i]: 1 no
// conflict, 0 refuted (conf is the clause), -1 undecided.
static int fol_smt_check(FolSmt *z, const FolLit *lits, const u32 *keys, u32 n) {
  z->call++;
  z->nodes = z->pivots = z->cases = 0u;
  memset(z->splits, 0, sizeof z->splits);
  z->nfact = z->nstep = z->nlit = z->nundo = z->neqs = z->nlive = z->napp = 0u;
  fol_scc_reset(z->cc);
  z->eqs_in = 0u;
  z->conf = -1;
  g_fol_ar_fail = 0u;
  for (u32 v = 0u; v < z->nvar; v++) {
    z->var[v].why[0] = z->var[v].why[1] = -1;
  }
  fol_smt_sweep(z);
  for (u32 i = 0u; i < n && !z->fail; i++) {
    const FolSmtAtom *a = fol_smt_atom(z, lits[i].atom, keys[i]);
    for (u32 k = 0u; a != NULL && k < a->n; k++) {
      fol_smt_use(z, a->sub[k]);
    }
    if (a != NULL && a->self != 0u) {
      fol_smt_use(z, a->self - 1u);
    }
  }
  // Every sort is known before the first term is read: operations name
  // them, equations carry them on.
  for (u32 i = 0u; i < n && !z->fail; i++) {
    fol_smt_learn_args(z, lits[i].atom);
  }
  for (u32 i = 0u; i < z->nlive && !z->fail; i++) {
    fol_smt_learn_args(z, z->term[z->live[i]].t);
  }
  for (u8 news = 1u; news && !z->fail;) {
    news = 0u;
    for (u32 i = 0u; i < n; i++) {
      Term t = lits[i].atom;
      if (fol_atom_is_eq(t) && fol_smt_arith(term_ctr_at(t, 0u))) {
        Term l = term_ctr_at(t, 0u), r = term_ctr_at(t, 1u);
        news |= fol_smt_learn_sort(z, l, fol_smt_term_sort(z, r));
        news |= fol_smt_learn_sort(z, r, fol_smt_term_sort(z, l));
      }
    }
  }
  for (u32 i = 0u; i < z->nlive && !z->fail; i++) {
    if (fol_smt_read(z, z->live[i]) && z->term[z->live[i]].form != ~0u) {
      fol_smt_live(z, z->term[z->live[i]].form);
    }
  }
  FOL_SMT_GROW(z, z->eqs, z->ceqs, n + z->nlive + 1u);
  FolArPoly *p = (FolArPoly *)malloc(sizeof *p);
  int        r = z->fail || p == NULL ? -1 : 1;
  for (u32 i = 0u; i < n && r == 1; i++) {
    u32 f = fol_smt_fact(z, (FolSmtFact){.kind = FOL_SMT_INPUT, .lit = lits[i]});
    if (z->fail) {
      r = -1;
    } else if (!fol_arith_pred(lits[i].atom)) {
      if (fol_atom_is_eq(lits[i].atom)) {
        u32 a = fol_smt_term(z, term_ctr_at(lits[i].atom, 0u), 0u, 0u);
        u32 b = fol_smt_term(z, term_ctr_at(lits[i].atom, 1u), 0u, 0u);
        z->fact[f].a = a != 0u ? a - 1u : 0u;
        z->fact[f].b = a != 0u ? b : 0u;
      }
      z->eqs[z->neqs++] = f;
    }
  }
  for (u32 i = 0u; i < z->nlive && r == 1; i++) {
    u32 t = z->live[i];
    if (z->term[t].read && z->term[t].same != t) {
      u32 f = fol_smt_fact(z, fol_smt_pair(FOL_SMT_SAME, t, z->term[t].same));
      z->eqs[z->neqs++] = f;
      r = z->fail ? -1 : 1;
    }
  }
  for (u32 i = 0u; i < n && r == 1; i++) {
    u8 rel;
    if (fol_arith_pred(lits[i].atom) && fol_ar_lit_poly(lits[i], p, &rel) == 2) {
      r = fol_smt_assert(z, p, rel, i);
      if (r == 0) {
        z->conf = fol_smt_arith_step(z, ~0u);
        r = z->conf < 0 ? -1 : 0;
      }
    }
  }
  free(p);
  if (r == 1) {
    r = fol_smt_search(z, 0u);
  }
  z->fail |= g_fol_ar_fail;
  return z->fail ? -1 : r;
}

// Whether the literals that theory instantiation takes from c are true in
// arithmetic by themselves: their negations have no model with c's variables
// as constants (InstanceFn, Inferences/TheoryInstAndSimp.cpp).
static u8 fol_smt_tautology(const FolClause *c, u8 mode) {
  if (c == NULL || mode == 0u || mode > 4u || !fol_arith_on() || c->n_lits > FOL_MAX_LITS) {
    return 0u;
  }
  u8     pure[FOL_MAX_LITS], sel[FOL_MAX_LITS];
  FolLit lits[FOL_MAX_LITS];
  u32    keys[FOL_MAX_LITS], n = 0u;
  for (u32 i = 0u; i < c->n_lits; i++) {
    pure[i] = fol_ar_pure(c->lits[i]);
  }
  if (fol_thi_select(c, mode, pure, sel) == 0u) {
    return 0u;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (sel[i]) {
      lits[n] = c->lits[i];
      lits[n].sign ^= 1u;
      keys[n] = n;
      n++;
    }
  }
  FolSmt *z = fol_smt_new();
  if (z == NULL) {
    return 0u;
  }
  z->cc->rigid = 1u;
  u8 valid = fol_smt_check(z, lits, keys, n) == 0;
  fol_smt_free(z);
  return valid;
}
