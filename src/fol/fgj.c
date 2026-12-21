// Forward ground joinability as Vampire decides it
// (Inferences/ForwardGroundJoinability.cpp:65-192): a positive unit equation
// is redundant when, under every total order of its variables, its two sides
// rewrite to one term by older unit equations.  The orders are not listed up
// front: a rewrite step that needs variables ordered splits the case at hand
// on exactly those pairs, and each other outcome starts over from the same
// equation under a longer partial ordering.

#define FOL_FGJ_TERMS 16u
#define FOL_FGJ_NODES 768u
#define FOL_FGJ_CONS  16u
#define FOL_FGJ_PVARS 8u
#define FOL_FGJ_ARITY 32u
#define FOL_FGJ_SEEN  64u
#define FOL_FGJ_HITS  256u
#define FOL_FGJ_DEPTH 64u
// ITERATION_LIMIT, Inferences/ForwardGroundJoinability.cpp:63.
#define FOL_FGJ_ITER  500u

// Kernel/PartialOrdering.hpp PoComp.
typedef enum {
  FGJ_UNK = 0,
  FGJ_GT,
  FGJ_EQ,
  FGJ_LT,
  FGJ_NGE,
  FGJ_NLE,
  FGJ_INC,
} FolFgjRel;

// A transitively closed relation on a few terms: rel[i][j] is term i against
// term j, and rel[j][i] its converse.
typedef struct {
  Term term[FOL_FGJ_TERMS];
  u8   rel[FOL_FGJ_TERMS][FOL_FGJ_TERMS];
  u8   n;
} FolFgjPo;

typedef struct {
  Term lhs, rhs;
  u8   rel;
} FolFgjCon;

typedef enum {
  FGJ_DATA = 0,
  FGJ_TERM,
  FGJ_POLY,
  FGJ_FWD,
} FolFgjTag;

// The leaves every diagram shares: a node index below FGJ_D_FIRST is its data.
enum { FGJ_D_FAIL = 0, FGJ_D_GT, FGJ_D_EQ, FGJ_D_LT, FGJ_D_RULE, FGJ_D_FIRST };

typedef struct {
  Term lhs, rhs;
  i64  base;
  Term var[FOL_FGJ_PVARS];
  i32  coef[FOL_FGJ_PVARS];
  u16  gt, eq, nge;
  u8   n_var;
  u8   tag;
} FolFgjNode;

typedef struct {
  const CnfState *s;
  u32             id, asum;
  u32             n_nodes, n_cons, iter, depth;
  u8              stop;
  FolFgjPo        out;
  FolFgjCon       cons[FOL_FGJ_CONS];
  FolFgjNode      nodes[FOL_FGJ_NODES];
} FolFgjCtx;

typedef struct {
  u16             b;
  const FolFgjPo *tr;
  const FolSubst *sub;
} FolFgjUp;

fn u8 fol_fgj_var(Term t) {
  return term_tag(t) == TAG_FVR ? 1u : 0u;
}

fn u8 fol_fgj_same(Term a, Term b) {
  return (a == b || kbo_eq(a, b)) ? 1u : 0u;
}

fn u8 fol_fgj_rev(u8 r) {
  switch (r) {
    case FGJ_GT:  return FGJ_LT;
    case FGJ_LT:  return FGJ_GT;
    case FGJ_NGE: return FGJ_NLE;
    case FGJ_NLE: return FGJ_NGE;
    default:      return r;
  }
}

fn u8 fol_fgj_of(KboCmp c) {
  switch (c) {
    case KBO_GT: return FGJ_GT;
    case KBO_EQ: return FGJ_EQ;
    case KBO_LT: return FGJ_LT;
    default:     return FGJ_UNK;
  }
}

// checkCompatibility, Kernel/PartialOrdering.cpp:77-128.
static u8 fol_fgj_merge(u8 old, u8 cur, u8 *out) {
  if (old == FGJ_UNK) {
    *out = cur;
    return 1u;
  }
  switch (cur) {
    case FGJ_GT:
      *out = FGJ_GT;
      return (old == FGJ_GT || old == FGJ_NLE) ? 1u : 0u;
    case FGJ_EQ:
      *out = FGJ_EQ;
      return old == FGJ_EQ ? 1u : 0u;
    case FGJ_LT:
      *out = FGJ_LT;
      return (old == FGJ_LT || old == FGJ_NGE) ? 1u : 0u;
    case FGJ_INC:
      *out = FGJ_INC;
      return (old == FGJ_INC || old == FGJ_NGE || old == FGJ_NLE) ? 1u : 0u;
    case FGJ_NGE:
      switch (old) {
        case FGJ_LT:
        case FGJ_INC:
        case FGJ_NGE:
          *out = old;
          return 1u;
        case FGJ_NLE:
          *out = FGJ_INC;
          return 1u;
        default:
          return 0u;
      }
    case FGJ_NLE:
      switch (old) {
        case FGJ_GT:
        case FGJ_INC:
        case FGJ_NLE:
          *out = old;
          return 1u;
        case FGJ_NGE:
          *out = FGJ_INC;
          return 1u;
        default:
          return 0u;
      }
    default:
      return 0u;
  }
}

// What a against b and b against c say of a against c
// (the rules of Kernel/PartialOrdering.cpp:256-580).
static u8 fol_fgj_then(u8 ab, u8 bc) {
  if (ab == FGJ_UNK || bc == FGJ_UNK) {
    return FGJ_UNK;
  }
  if (ab == FGJ_EQ) {
    return bc;
  }
  if (bc == FGJ_EQ) {
    return ab;
  }
  switch (ab) {
    case FGJ_GT:
      return bc == FGJ_GT ? FGJ_GT : (bc == FGJ_NLE || bc == FGJ_INC) ? FGJ_NLE : FGJ_UNK;
    case FGJ_LT:
      return bc == FGJ_LT ? FGJ_LT : (bc == FGJ_NGE || bc == FGJ_INC) ? FGJ_NGE : FGJ_UNK;
    case FGJ_NLE:
      return bc == FGJ_GT ? FGJ_NLE : FGJ_UNK;
    case FGJ_NGE:
      return bc == FGJ_LT ? FGJ_NGE : FGJ_UNK;
    default:
      return bc == FGJ_GT ? FGJ_NLE : bc == FGJ_LT ? FGJ_NGE : FGJ_UNK;
  }
}

static u8 fol_fgj_put(FolFgjPo *po, u32 i, u32 j, u8 v, u8 *changed) {
  u8 nv;
  if (!fol_fgj_merge(po->rel[i][j], v, &nv)) {
    return 0u;
  }
  if (po->rel[i][j] != nv) {
    po->rel[i][j] = nv;
    po->rel[j][i] = fol_fgj_rev(nv);
    *changed = 1u;
  }
  return 1u;
}

// 0 when term i against term j cannot be `v` beside what the ordering holds.
static u8 fol_fgj_relate(FolFgjPo *po, u32 i, u32 j, u8 v) {
  u8 again = 0u;
  if (i == j) {
    return 1u;
  }
  if (!fol_fgj_put(po, i, j, v, &again)) {
    return 0u;
  }
  while (again) {
    again = 0u;
    for (u32 a = 0u; a < po->n; a++) {
      for (u32 b = 0u; b < po->n; b++) {
        if (a == b || po->rel[a][b] == FGJ_UNK) {
          continue;
        }
        for (u32 c = 0u; c < po->n; c++) {
          u8 r = (c == a || c == b) ? FGJ_UNK : fol_fgj_then(po->rel[a][b], po->rel[b][c]);
          if (r != FGJ_UNK && !fol_fgj_put(po, a, c, r, &again)) {
            return 0u;
          }
        }
      }
    }
  }
  return 1u;
}

static i32 fol_fgj_find(const FolFgjPo *po, Term t) {
  for (u32 i = 0u; i < po->n; i++) {
    if (fol_fgj_same(po->term[i], t)) {
      return (i32)i;
    }
  }
  return -1;
}

// getIdExt, Kernel/TermPartialOrdering.cpp:319-343: a term joins the ordering
// with every relation the term ordering already decides.
static i32 fol_fgj_add(FolFgjCtx *x, FolFgjPo *po, Term t) {
  i32 at = fol_fgj_find(po, t);
  if (at >= 0) {
    return at;
  }
  if (po->n == FOL_FGJ_TERMS) {
    x->stop = 1u;
    return -1;
  }
  u32 i = po->n++;
  po->term[i] = t;
  for (u32 e = 0u; e < i; e++) {
    u8 r = fol_fgj_of(cnf_compare(x->s, po->term[e], t));
    if (r != FGJ_UNK) {
      (void)fol_fgj_relate(po, e, i, r);
    }
  }
  return (i32)i;
}

static u8 fol_fgj_set(FolFgjCtx *x, FolFgjPo *po, Term lhs, Term rhs, u8 rel) {
  i32 a = fol_fgj_add(x, po, lhs);
  i32 b = fol_fgj_add(x, po, rhs);
  if (a < 0 || b < 0) {
    return 0u;
  }
  return fol_fgj_relate(po, (u32)a, (u32)b, rel);
}

// getOneExternal, Kernel/TermPartialOrdering.cpp:147-209: `t`, a term outside
// the ordering, against its term `idx`.
static u8 fol_fgj_outside(const FolFgjCtx *x, const FolFgjPo *po, Term t, u32 idx) {
  u8 res = FGJ_UNK;
  for (u32 e = 0u; e < po->n; e++) {
    u8 val = po->rel[e][idx];
    if (e == idx || val == FGJ_UNK) {
      continue;
    }
    switch (cnf_compare(x->s, t, po->term[e])) {
      case KBO_GT:
        if (val == FGJ_EQ || val == FGJ_GT) {
          (void)fol_fgj_merge(res, FGJ_GT, &res);
          return res;
        }
        if (val == FGJ_NLE || val == FGJ_INC) {
          (void)fol_fgj_merge(res, FGJ_NLE, &res);
          if (res == FGJ_INC) {
            return res;
          }
        }
        break;
      case KBO_EQ:
        return val;
      case KBO_LT:
        if (val == FGJ_EQ || val == FGJ_LT) {
          (void)fol_fgj_merge(res, FGJ_LT, &res);
          return res;
        }
        if (val == FGJ_NGE || val == FGJ_INC) {
          (void)fol_fgj_merge(res, FGJ_NGE, &res);
          if (res == FGJ_INC) {
            return res;
          }
        }
        break;
      default:
        break;
    }
  }
  return res;
}

// getTwoExternal, Kernel/TermPartialOrdering.cpp:211-294.
static u8 fol_fgj_outside2(const FolFgjCtx *x, const FolFgjPo *po, Term t1, Term t2) {
  u8     res = FGJ_UNK;
  KboCmp c1[FOL_FGJ_TERMS], c2[FOL_FGJ_TERMS];
  for (u32 e = 0u; e < po->n; e++) {
    c1[e] = cnf_compare(x->s, t1, po->term[e]);
    c2[e] = cnf_compare(x->s, po->term[e], t2);
  }
  for (u32 e1 = 0u; e1 < po->n; e1++) {
    KboCmp r1 = c1[e1];
    if (r1 == KBO_UN) {
      continue;
    }
    for (u32 e2 = 0u; e2 < po->n; e2++) {
      KboCmp r2 = c2[e2];
      if (r2 == KBO_UN) {
        continue;
      }
      u8 r = e1 == e2 ? FGJ_EQ : po->rel[e1][e2];
      switch (r) {
        case FGJ_EQ:
          if (r1 == KBO_EQ) {
            (void)fol_fgj_merge(res, fol_fgj_of(r2), &res);
          } else if (r1 == KBO_GT && r2 != KBO_LT) {
            (void)fol_fgj_merge(res, FGJ_GT, &res);
          } else if (r1 == KBO_LT && r2 != KBO_GT) {
            (void)fol_fgj_merge(res, FGJ_LT, &res);
          }
          break;
        case FGJ_GT:
        case FGJ_NLE:
          if (r1 != KBO_LT && r2 != KBO_LT) {
            (void)fol_fgj_merge(res, r, &res);
          }
          break;
        case FGJ_LT:
        case FGJ_NGE:
          if (r1 != KBO_GT && r2 != KBO_GT) {
            (void)fol_fgj_merge(res, r, &res);
          }
          break;
        case FGJ_INC:
          if (r1 != KBO_GT && r2 != KBO_GT) {
            (void)fol_fgj_merge(res, FGJ_NGE, &res);
          }
          if (r1 != KBO_LT && r2 != KBO_LT) {
            (void)fol_fgj_merge(res, FGJ_NLE, &res);
          }
          break;
        default:
          break;
      }
    }
  }
  return res;
}

// TermPartialOrdering::get, Kernel/TermPartialOrdering.cpp:60-123: 1 with
// *res greater, equal, less or FGJ_INC (not greater or equal) when the
// ordering relates the two terms that far.
static u8 fol_fgj_get(const FolFgjCtx *x, const FolFgjPo *po, Term lhs, Term rhs, u8 *res) {
  if (fol_fgj_same(lhs, rhs)) {
    *res = FGJ_EQ;
    return 1u;
  }
  i32 a = fol_fgj_find(po, lhs);
  i32 b = fol_fgj_find(po, rhs);
  u8  v;
  if (a < 0 && b < 0) {
    v = fol_fgj_outside2(x, po, lhs, rhs);
  } else if (a < 0) {
    v = fol_fgj_outside(x, po, lhs, (u32)b);
  } else if (b < 0) {
    v = fol_fgj_rev(fol_fgj_outside(x, po, rhs, (u32)a));
  } else {
    v = po->rel[a][b];
  }
  if (v == FGJ_UNK || v == FGJ_NLE) {
    return 0u;
  }
  *res = (v == FGJ_NGE) ? FGJ_INC : v;
  return 1u;
}

static u16 fol_fgj_node(FolFgjCtx *x, Term lhs, Term rhs, u16 gt, u16 eq, u16 nge) {
  if (x->n_nodes == FOL_FGJ_NODES) {
    x->stop = 1u;
    return FGJ_D_FAIL;
  }
  FolFgjNode *n = &x->nodes[x->n_nodes];
  n->lhs = lhs;
  n->rhs = rhs;
  n->gt  = gt;
  n->eq  = eq;
  n->nge = nge;
  n->tag = FGJ_TERM;
  return (u16)x->n_nodes++;
}

static void fol_fgj_weigh(FolFgjCtx *x, FolFgjNode *n, Term t, i32 sign) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      for (u32 k = 0u; k < n->n_var; k++) {
        if (term_ext(n->var[k]) == term_ext(t)) {
          n->coef[k] += sign;
          return;
        }
      }
      if (n->n_var == FOL_FGJ_PVARS) {
        x->stop = 1u;
        return;
      }
      n->var[n->n_var]    = t;
      n->coef[n->n_var++] = sign;
      return;
    }
    case TAG_CTR: {
      n->base += (i64)sign * (i64)kbo_weight(x->s->cnf_kbo, t);
      u32 ar = term_ctr_n(t);
      for (u32 i = 0u; i < ar && !x->stop; i++) {
        fol_fgj_weigh(x, n, term_ctr_at(t, i), sign);
      }
      return;
    }
    default:
      x->stop = 1u;
      return;
  }
}

// Kernel/TermOrderingDiagramKBO.cpp:22-106: the weight difference as a
// polynomial node when it is not zero for certain, then the symbols, then the
// arguments from the left.
static void fol_fgj_kbo(FolFgjCtx *x, u16 b) {
  FolFgjNode *n = &x->nodes[b];
  Term lhs = n->lhs, rhs = n->rhs;
  u16  gt = n->gt, eq = n->eq, nge = n->nge;
  u8   weighed = 0u;
  n->base  = 0;
  n->n_var = 0u;
  fol_fgj_weigh(x, n, lhs, 1);
  fol_fgj_weigh(x, n, rhs, -1);
  for (u32 k = 0u; k < n->n_var;) {
    if (n->coef[k] == 0) {
      n->n_var--;
      n->var[k]  = n->var[n->n_var];
      n->coef[k] = n->coef[n->n_var];
      continue;
    }
    if (n->coef[k] < 0) {
      weighed = 1u;
    }
    k++;
  }
  if (n->base < 0) {
    weighed = 1u;
  }
  u16 tail = eq;
  if (term_ext(lhs) != term_ext(rhs)) {
    tail = kbo_prec(x->s->cnf_kbo, lhs) > kbo_prec(x->s->cnf_kbo, rhs) ? gt : nge;
  } else {
    for (u32 i = term_ctr_n(lhs); i-- > 0u;) {
      tail = fol_fgj_node(x, term_ctr_at(lhs, i), term_ctr_at(rhs, i), gt, tail, nge);
    }
  }
  if (weighed) {
    n->tag = FGJ_POLY;
    n->eq  = tail;
    return;
  }
  n->tag = FGJ_FWD;
  n->gt  = tail;
}

fn u32 fol_fgj_lpo_prec(const LpoConfig *cfg, Term t) {
  u32 lab = term_ext(t);
  return lab < cfg->n_labels ? cfg->precedence[lab] : 0u;
}

// Kernel/TermOrderingDiagramLPO.cpp:21-120.
static void fol_fgj_lpo(FolFgjCtx *x, u16 b) {
  FolFgjNode *n = &x->nodes[b];
  Term lhs = n->lhs, rhs = n->rhs;
  u16  gt = n->gt, eq = n->eq, nge = n->nge;
  u32  ns = term_ctr_n(lhs), nt = term_ctr_n(rhs);
  u32  ps = fol_fgj_lpo_prec(x->s->cnf_lpo, lhs), pt = fol_fgj_lpo_prec(x->s->cnf_lpo, rhs);
  u16  head;
  if (term_ext(lhs) == term_ext(rhs)) {
    u16 majo[FOL_FGJ_ARITY], alpha[FOL_FGJ_ARITY];
    if (ns == 0u || ns > FOL_FGJ_ARITY) {
      x->stop = 1u;
      return;
    }
    majo[0]  = gt;
    alpha[0] = nge;
    for (u32 i = 1u; i < ns; i++) {
      u32 arg  = ns - i;
      majo[i]  = fol_fgj_node(x, lhs, term_ctr_at(rhs, arg), majo[i - 1u], nge, nge);
      alpha[i] = fol_fgj_node(x, term_ctr_at(lhs, arg), rhs, gt, gt, alpha[i - 1u]);
    }
    head = eq;
    for (u32 i = ns; i-- > 0u;) {
      head = fol_fgj_node(x, term_ctr_at(lhs, i), term_ctr_at(rhs, i),
                          majo[ns - i - 1u], head, alpha[ns - i - 1u]);
    }
  } else if (ps > pt) {
    head = gt;
    for (u32 i = nt; i-- > 0u;) {
      head = fol_fgj_node(x, lhs, term_ctr_at(rhs, i), head, nge, nge);
    }
  } else if (ps < pt) {
    head = nge;
    for (u32 i = ns; i-- > 0u;) {
      head = fol_fgj_node(x, term_ctr_at(lhs, i), rhs, gt, gt, head);
    }
  } else {
    x->stop = 1u;
    return;
  }
  n->tag = FGJ_FWD;
  n->gt  = head;
}

// processPolyNode, Kernel/TermOrderingDiagram.cpp:275-345: the branch the
// polynomial takes once variables the trace equates are merged, -1 when its
// sign still depends on the variables.
static i32 fol_fgj_poly(const FolFgjCtx *x, const FolFgjNode *n, const FolFgjPo *tr) {
  Term var[FOL_FGJ_PVARS];
  i32  coef[FOL_FGJ_PVARS];
  u32  nv = n->n_var, pos = 0u, neg = 0u;
  memcpy(var, n->var, sizeof var);
  memcpy(coef, n->coef, sizeof coef);
  for (u32 i = 0u; i < nv;) {
    for (u32 j = i + 1u; j < nv;) {
      u8 r;
      if (tr->n != 0u && fol_fgj_get(x, tr, var[i], var[j], &r) && r == FGJ_EQ) {
        coef[i] += coef[j];
        nv--;
        var[j]  = var[nv];
        coef[j] = coef[nv];
        continue;
      }
      j++;
    }
    if (coef[i] == 0) {
      nv--;
      var[i]  = var[nv];
      coef[i] = coef[nv];
      continue;
    }
    if (coef[i] > 0) {
      pos++;
    } else {
      neg++;
    }
    i++;
  }
  if (n->base == 0 && pos == 0u && neg == 0u) {
    return n->eq;
  }
  if (n->base >= 0 && neg == 0u) {
    return n->gt;
  }
  if (n->base <= 0 && pos == 0u) {
    return n->nge;
  }
  return -1;
}

// processCurrentNode, Kernel/TermOrderingDiagram.cpp:186-237: down from `b`
// through every node the term ordering or the trace decides, to a leaf or to
// a node left open.
static u16 fol_fgj_settle(FolFgjCtx *x, u16 b, const FolFgjPo *tr) {
  while (!x->stop) {
    FolFgjNode *n = &x->nodes[b];
    switch (n->tag) {
      case FGJ_DATA:
        return b;
      case FGJ_FWD:
        b = n->gt;
        break;
      case FGJ_POLY: {
        i32 to = fol_fgj_poly(x, n, tr);
        if (to < 0) {
          return b;
        }
        b = (u16)to;
        break;
      }
      default: {
        KboCmp c = cnf_compare(x->s, n->lhs, n->rhs);
        if (c != KBO_UN) {
          b = c == KBO_GT ? n->gt : c == KBO_EQ ? n->eq : n->nge;
          break;
        }
        if (fol_fgj_var(n->lhs) || fol_fgj_var(n->rhs)) {
          u8 r;
          if (!fol_fgj_get(x, tr, n->lhs, n->rhs, &r)) {
            return b;
          }
          b = r == FGJ_GT ? n->gt : r == FGJ_EQ ? n->eq : n->nge;
          break;
        }
        if (x->s->cnf_lpo != NULL) {
          fol_fgj_lpo(x, b);
        } else {
          fol_fgj_kbo(x, b);
        }
        break;
      }
    }
  }
  return FGJ_D_FAIL;
}

// tryExtend, Kernel/TermOrderingDiagram.cpp:633-655.
static u8 fol_fgj_extend(FolFgjCtx *x, FolFgjPo *po, Term lhs, Term rhs, u8 rel) {
  u8 have;
  if (fol_fgj_get(x, po, lhs, rhs, &have) && have == rel) {
    return 1u;
  }
  if (!fol_fgj_set(x, po, lhs, rhs, rel)) {
    return 0u;
  }
  if (x->n_cons == FOL_FGJ_CONS) {
    x->stop = 1u;
    return 0u;
  }
  x->cons[x->n_cons++] = (FolFgjCon){ lhs, rhs, rel };
  return 1u;
}

static void fol_fgj_vars(FolFgjCtx *x, Term t, Term *vars, u32 *n) {
  if (term_tag(t) == TAG_FVR) {
    for (u32 k = 0u; k < *n; k++) {
      if (term_ext(vars[k]) == term_ext(t)) {
        return;
      }
    }
    if (*n == FOL_FGJ_TERMS) {
      x->stop = 1u;
      return;
    }
    vars[(*n)++] = t;
    return;
  }
  if (term_tag(t) != TAG_CTR) {
    x->stop = 1u;
    return;
  }
  u32 ar = term_ctr_n(t);
  for (u32 i = 0u; i < ar && !x->stop; i++) {
    fol_fgj_vars(x, term_ctr_at(t, i), vars, n);
  }
}

static u8 fol_fgj_single(FolFgjCtx *x, u16 b, const FolFgjPo *tr, const FolFgjPo *po,
                         const FolFgjUp *up);
static u8 fol_fgj_rule(FolFgjCtx *x, u16 b, const FolFgjPo *tr, const FolFgjPo *po,
                       const FolSubst *sub);

// One way out of an open node: the ordering of the variables grows by
// `cl crel cr`, which makes the node's comparison come out as `res`.
static u8 fol_fgj_branch(FolFgjCtx *x, u16 b, const FolFgjPo *tr, const FolFgjPo *po,
                         const FolFgjUp *up, Term cl, Term cr, u8 crel, u8 res) {
  const FolFgjNode *n = &x->nodes[b];
  u32      mark = x->n_cons;
  FolFgjPo ext  = *po;
  FolFgjPo next = *tr;
  if (fol_fgj_extend(x, &ext, cl, cr, crel) && fol_fgj_set(x, &next, n->lhs, n->rhs, res) &&
      fol_fgj_single(x, res == FGJ_GT ? n->gt : res == FGJ_EQ ? n->eq : n->nge, &next, &ext, up)) {
    return 1u;
  }
  x->n_cons = mark;
  return 0u;
}

// The traversal of one comparison of two terms of the clause
// (Kernel/TermOrderingDiagram.cpp:523-631): each outcome the ordering of the
// variables can still be extended to, in Vampire's order, handed to the rule
// diagram waiting on it.  1 as soon as one of them gets the rule through.
static u8 fol_fgj_single(FolFgjCtx *x, u16 b, const FolFgjPo *tr, const FolFgjPo *po,
                         const FolFgjUp *up) {
  b = fol_fgj_settle(x, b, tr);
  const FolFgjNode *n = &x->nodes[b];
  if (x->stop || n->tag == FGJ_POLY) {
    return 0u;
  }
  if (n->tag == FGJ_DATA) {
    const FolFgjNode *q = &x->nodes[up->b];
    FolFgjPo next = *up->tr;
    // The rule's diagram is not ground: its trace keeps "not greater or equal".
    u8 rel = b == FGJ_D_GT ? FGJ_GT : b == FGJ_D_EQ ? FGJ_EQ : FGJ_NGE;
    if (!fol_fgj_set(x, &next, q->lhs, q->rhs, rel)) {
      return 0u;
    }
    return fol_fgj_rule(x, b == FGJ_D_GT ? q->gt : b == FGJ_D_EQ ? q->eq : q->nge, &next, po,
                        up->sub);
  }
  Term vars[FOL_FGJ_TERMS];
  u32  nv = 0u;
  if (fol_fgj_var(n->lhs) && fol_fgj_var(n->rhs)) {
    return (fol_fgj_branch(x, b, tr, po, up, n->lhs, n->rhs, FGJ_LT, FGJ_LT) ||
            fol_fgj_branch(x, b, tr, po, up, n->lhs, n->rhs, FGJ_EQ, FGJ_EQ) ||
            fol_fgj_branch(x, b, tr, po, up, n->lhs, n->rhs, FGJ_GT, FGJ_GT)) ? 1u : 0u;
  }
  if (fol_fgj_var(n->lhs)) {
    fol_fgj_vars(x, n->rhs, vars, &nv);
    for (u32 i = nv; i-- > 0u && !x->stop;) {
      if (fol_fgj_branch(x, b, tr, po, up, n->lhs, vars[i], FGJ_EQ, FGJ_LT) ||
          fol_fgj_branch(x, b, tr, po, up, n->lhs, vars[i], FGJ_LT, FGJ_LT)) {
        return 1u;
      }
    }
    return 0u;
  }
  fol_fgj_vars(x, n->lhs, vars, &nv);
  for (u32 i = nv; i-- > 0u && !x->stop;) {
    if (fol_fgj_branch(x, b, tr, po, up, vars[i], n->rhs, FGJ_EQ, FGJ_GT) ||
        fol_fgj_branch(x, b, tr, po, up, vars[i], n->rhs, FGJ_GT, FGJ_GT)) {
      return 1u;
    }
  }
  return 0u;
}

// extendVarsGreater, Kernel/TermOrderingDiagram.cpp:47-57 and 657-675: the
// rule's own diagram (its sides as they stand), each open node answered by
// the comparison of that node's terms under the match.  1 with x->out and
// x->cons when some extension of `po` makes the left side the greater.
static u8 fol_fgj_rule(FolFgjCtx *x, u16 b, const FolFgjPo *tr, const FolFgjPo *po,
                       const FolSubst *sub) {
  b = fol_fgj_settle(x, b, tr);
  const FolFgjNode *n = &x->nodes[b];
  if (x->stop || n->tag == FGJ_POLY) {
    return 0u;
  }
  if (n->tag == FGJ_DATA) {
    if (b != FGJ_D_RULE) {
      return 0u;
    }
    x->out = *po;
    return 1u;
  }
  FolFgjPo none;
  FolFgjUp up = { b, tr, sub };
  u16 root = fol_fgj_node(x, fol_subst_apply(n->lhs, sub), fol_subst_apply(n->rhs, sub),
                          FGJ_D_GT, FGJ_D_EQ, FGJ_D_LT);
  memset(&none, 0, sizeof none);
  return fol_fgj_single(x, root, &none, po, &up);
}

static u8 fol_fgj_unbound(Term t) {
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) >= FOL_RENAME_OFFSET ? 1u : 0u;
  }
  if (term_tag(t) != TAG_CTR) {
    return 1u;
  }
  u32 ar = term_ctr_n(t);
  for (u32 i = 0u; i < ar; i++) {
    if (fol_fgj_unbound(term_ctr_at(t, i))) {
      return 1u;
    }
  }
  return 0u;
}

// One demodulator against subterm `t`: an older unit equation whose left side
// generalizes it (Inferences/ForwardGroundJoinability.cpp:121-177).
static u8 fol_fgj_usable(FolFgjCtx *x, u32 slot, Term t, const FolFgjPo *po, Term *by) {
  const CnfState *s = x->s;
  u32  cid = s->ueq[slot];
  Term lhs = s->ueq_lhs[slot], rhs = s->ueq_rhs[slot];
  // A split clause stays stored as the record its components came from;
  // Vampire's index holds the components only.
  if (s->clauses[cid] == NULL || s->cstale[cid] || cid == x->id ||
      (s->vgen != NULL && s->cpicked[cid] && !s->vgen->in[cid]) ||
      (x->id != FOL_NO_PARENT && !cnf_vgen_older(s, cid, x->id)) ||
      !cnf_aset_subset(s, s->cassume[cid], x->asum) ||
      term_tag(lhs) != TAG_CTR || term_ext(lhs) != term_ext(t)) {
    return 0u;
  }
  FolSubst sub = {{0}};
  if (!fol_match(lhs, t, &sub)) {
    return 0u;
  }
  Term out = fol_subst_apply(rhs, &sub);
  if (fol_fgj_unbound(out)) {
    return 0u;
  }
  FolFgjPo none;
  memset(&none, 0, sizeof none);
  x->n_nodes = FGJ_D_FIRST;
  x->n_cons  = 0u;
  if (!fol_fgj_rule(x, fol_fgj_node(x, lhs, rhs, FGJ_D_RULE, FGJ_D_FAIL, FGJ_D_FAIL), &none, po,
                    &sub)) {
    return 0u;
  }
  *by = out;
  return 1u;
}

static u8 fol_fgj_rewrite(FolFgjCtx *x, Term t, const FolFgjPo *po, Term *by) {
  const CnfState *s = x->s;
  u32 hits[FOL_FGJ_HITS];
  u32 nh = 0u;
  if (!cnf_demod_root_maybe(s, term_ext(t))) {
    return 0u;
  }
  FolDt *d = s->demod_dt;
  if (s->demod_dt_on && d != NULL && fol_dt_begin(d, s->n_ueq)) {
    fol_dt_generals(d, t, 0u);
    for (u32 h = 0u; h < d->n_hits && nh < FOL_FGJ_HITS; h++) {
      hits[nh++] = d->hits[h];
    }
    fol_dt_end(d);
  } else {
    for (u32 k = 0u; k < s->n_ueq && nh < FOL_FGJ_HITS; k++) {
      if (term_tag(s->ueq_lhs[k]) == TAG_CTR && term_ext(s->ueq_lhs[k]) == term_ext(t)) {
        hits[nh++] = k;
      }
    }
  }
  for (u32 i = 1u; i < nh; i++) {
    u32 v = hits[i], j = i;
    for (; j > 0u && hits[j - 1u] > v; j--) {
      hits[j] = hits[j - 1u];
    }
    hits[j] = v;
  }
  for (u32 i = 0u; i < nh && !x->stop; i++) {
    if (cnf_late_tick()) {
      x->stop = 1u;
      break;
    }
    if (fol_fgj_usable(x, hits[i], t, po, by)) {
      return 1u;
    }
  }
  return 0u;
}

static Term fol_fgj_replace(Term t, Term what, Term by) {
  if (fol_fgj_same(t, what)) {
    return by;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u) {
    return t;
  }
  u32   n = term_ctr_n(t);
  Term  stk[REWRITE_MAX_ARITY];
  Term *kids = term_kids_buf(stk, n);
  u8    changed = 0u;
  for (u32 i = 0u; i < n; i++) {
    Term orig = term_ctr_at(t, i);
    kids[i] = fol_fgj_replace(orig, what, by);
    if (kids[i] != orig) {
      changed = 1u;
    }
  }
  Term r = changed ? term_new_ctr(term_ext(t), kids, n) : t;
  term_kids_release(kids, stk);
  return r;
}

// The first rewrite of the equation l0 = l1 under `po`: subterms in the order
// of Vampire's NonVariableNonTypeIterator (a term, then its arguments from the
// last), each distinct subterm once.
static u8 fol_fgj_step(FolFgjCtx *x, Term l0, Term l1, const FolFgjPo *po, Term *n0, Term *n1) {
  Term stack[FOL_FGJ_SEEN], seen[FOL_FGJ_SEEN];
  u32  ns = 0u, n_seen = 0u;
  if (term_tag(l0) == TAG_CTR) {
    stack[ns++] = l0;
  }
  if (term_tag(l1) == TAG_CTR) {
    stack[ns++] = l1;
  }
  while (ns > 0u && !x->stop) {
    Term t = stack[--ns], by;
    u8   dup = 0u;
    for (u32 k = 0u; k < n_seen && !dup; k++) {
      dup = fol_fgj_same(seen[k], t);
    }
    if (dup) {
      continue;
    }
    if (n_seen < FOL_FGJ_SEEN) {
      seen[n_seen++] = t;
    }
    u32 ar = term_ctr_n(t);
    for (u32 i = 0u; i < ar; i++) {
      Term kid = term_ctr_at(t, i);
      if (term_tag(kid) != TAG_CTR) {
        continue;
      }
      if (ns == FOL_FGJ_SEEN) {
        x->stop = 1u;
        return 0u;
      }
      stack[ns++] = kid;
    }
    if (fol_fgj_rewrite(x, t, po, &by)) {
      *n0 = fol_fgj_replace(l0, t, by);
      *n1 = fol_fgj_replace(l1, t, by);
      return 1u;
    }
  }
  return 0u;
}

// makeEqual, Inferences/ForwardGroundJoinability.cpp:262-301: the variable
// pairs that make two terms of one shape the same term.
static u8 fol_fgj_shape(FolFgjCtx *x, Term a, Term b, FolFgjCon *cons, u32 *n) {
  if (fol_fgj_var(a) != fol_fgj_var(b)) {
    return 0u;
  }
  if (fol_fgj_var(a)) {
    if (term_ext(a) == term_ext(b)) {
      return 1u;
    }
    if (*n == FOL_FGJ_CONS) {
      x->stop = 1u;
      return 0u;
    }
    cons[(*n)++] = (FolFgjCon){ a, b, FGJ_EQ };
    return 1u;
  }
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR || term_ext(a) != term_ext(b) ||
      term_ctr_n(a) != term_ctr_n(b)) {
    return 0u;
  }
  u32 ar = term_ctr_n(a);
  for (u32 i = 0u; i < ar; i++) {
    if (!fol_fgj_shape(x, term_ctr_at(a, i), term_ctr_at(b, i), cons, n)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 fol_fgj_solve(FolFgjCtx *x, Term l0, Term l1, const FolFgjPo *po);

static const u8 FOL_FGJ_CASES[3] = { FGJ_GT, FGJ_EQ, FGJ_LT };

// RedundancyCheck::next, Inferences/ForwardGroundJoinability.cpp:203-260, for
// the equalities of fol_fgj_shape: the case where they all hold is done, and
// every other case returns to l0 = l1.  2 when the ordering as it came in
// already rules one of them out, so the equation has to be rewritten.
static u8 fol_fgj_equal(FolFgjCtx *x, Term l0, Term l1, const FolFgjPo *po,
                        const FolFgjCon *cons, u32 n, u32 i, u8 moved) {
  for (; i < n; i++) {
    u8 r;
    if (!fol_fgj_get(x, po, cons[i].lhs, cons[i].rhs, &r)) {
      break;
    }
    if (r != FGJ_EQ) {
      return moved ? fol_fgj_solve(x, l0, l1, po) : 2u;
    }
  }
  if (i == n) {
    return 1u;
  }
  for (u32 k = 0u; k < 3u; k++) {
    FolFgjPo ext = *po;
    if (!fol_fgj_set(x, &ext, cons[i].lhs, cons[i].rhs, FOL_FGJ_CASES[k])) {
      if (x->stop) {
        return 0u;
      }
      continue;
    }
    u8 ok = FOL_FGJ_CASES[k] == FGJ_EQ ? fol_fgj_equal(x, l0, l1, &ext, cons, n, i + 1u, 1u)
                                       : fol_fgj_solve(x, l0, l1, &ext);
    if (ok != 1u) {
      return 0u;
    }
  }
  return 1u;
}

// The same for the constraints a rewrite step needed: where they hold the
// equation goes on as n0 = n1, anywhere else it returns to l0 = l1.
static u8 fol_fgj_follow(FolFgjCtx *x, Term l0, Term l1, const FolFgjPo *po,
                         const FolFgjCon *cons, u32 n, u32 i, Term n0, Term n1) {
  for (; i < n; i++) {
    u8 r;
    if (!fol_fgj_get(x, po, cons[i].lhs, cons[i].rhs, &r)) {
      break;
    }
    if (r != cons[i].rel) {
      return fol_fgj_solve(x, l0, l1, po);
    }
  }
  if (i == n) {
    return fol_fgj_same(n0, n1) ? 1u : fol_fgj_solve(x, n0, n1, po);
  }
  for (u32 k = 0u; k < 3u; k++) {
    FolFgjPo ext = *po;
    if (!fol_fgj_set(x, &ext, cons[i].lhs, cons[i].rhs, FOL_FGJ_CASES[k])) {
      if (x->stop) {
        return 0u;
      }
      continue;
    }
    u8 ok = FOL_FGJ_CASES[k] == cons[i].rel
              ? fol_fgj_follow(x, l0, l1, &ext, cons, n, i + 1u, n0, n1)
              : fol_fgj_solve(x, l0, l1, &ext);
    if (ok != 1u) {
      return 0u;
    }
  }
  return 1u;
}

// 1 when l0 = l1 is joinable under every total order extending `po`.
static u8 fol_fgj_solve(FolFgjCtx *x, Term l0, Term l1, const FolFgjPo *po) {
  FolFgjCon cons[FOL_FGJ_CONS];
  u8        r = 0u;
  if (++x->depth > FOL_FGJ_DEPTH) {
    x->stop = 1u;
  }
  while (!x->stop && x->iter++ <= FOL_FGJ_ITER && !cnf_late_tick()) {
    u32  n = 0u;
    Term n0, n1;
    if (fol_fgj_shape(x, l0, l1, cons, &n)) {
      r = fol_fgj_equal(x, l0, l1, po, cons, n, 0u, 0u);
      if (r != 2u) {
        break;
      }
      r = 0u;
    }
    if (x->stop || !fol_fgj_step(x, l0, l1, po, &n0, &n1)) {
      break;
    }
    if (x->n_cons != 0u) {
      n = x->n_cons;
      memcpy(cons, x->cons, n * sizeof *cons);
      r = fol_fgj_follow(x, l0, l1, po, cons, n, 0u, n0, n1);
      break;
    }
    if (fol_fgj_same(n0, n1)) {
      r = 1u;
      break;
    }
    l0 = n0;
    l1 = n1;
  }
  x->depth--;
  return r;
}

// 1 when the unit equation `c` is ground joinable by the unit equations older
// than it.  `id` is its clause id, FOL_NO_PARENT for a clause not stored yet
// (every stored equation is older).
static u8 fol_fgj(const CnfState *s, const FolClause *c, u32 id, u32 asum) {
  if (c == NULL || c->n_lits != 1u || c->lits[0].sign != 0u || !fol_atom_is_eq(c->lits[0].atom) ||
      s->n_ueq == 0u || s->cnf_wpo != NULL || s->cnf_rpo != NULL ||
      (s->cnf_kbo == NULL && s->cnf_lpo == NULL)) {
    return 0u;
  }
  Term l0 = term_ctr_at(c->lits[0].atom, 0u), l1 = term_ctr_at(c->lits[0].atom, 1u);
  if (fol_fgj_same(l0, l1)) {
    return 1u;
  }
  FolFgjCtx *x = (FolFgjCtx *)malloc(sizeof *x);
  if (x == NULL) {
    return 0u;
  }
  x->s     = s;
  x->id    = id;
  x->asum  = asum;
  x->iter  = 0u;
  x->depth = 0u;
  x->stop  = 0u;
  for (u32 k = 0u; k < FGJ_D_FIRST; k++) {
    x->nodes[k].tag = FGJ_DATA;
  }
  x->n_nodes = FGJ_D_FIRST;
  x->n_cons  = 0u;
  u64      mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  FolFgjPo po;
  memset(&po, 0, sizeof po);
  u8 hit = (fol_fgj_solve(x, l0, l1, &po) == 1u && !x->stop && !g_cnf_late) ? 1u : 0u;
  cnf_reclaim(mark, gc_snap, kbo_snap);
  free(x);
  return hit;
}

// A unit instance a = b inside a common context is strictly smaller than
// the enclosing equation in every ground instance. Both sides of the
// rule must match under one substitution, regardless of orientation.
static u8 fol_fgj_instance(const CnfState *s, u32 id, Term a, Term b) {
  if (term_tag(a) != TAG_CTR || !cnf_demod_root_maybe(s, term_ext(a))) {
    return 0u;
  }
  FolDt *d = s->demod_dt;
  u8 indexed = s->demod_dt_on && d != NULL && fol_dt_begin(d, s->n_ueq);
  if (indexed) {
    fol_dt_generals(d, a, 0u);
  }
  u32 n = indexed ? d->n_hits : s->n_ueq;
  u8 hit = 0u;
  for (u32 j = 0; j < n && !hit; j++) {
    if (cnf_late_tick()) {
      break;
    }
    u32 k = indexed ? d->hits[j] : j;
    u32 i = s->ueq[k];
    if (i == id || s->clauses[i] == NULL || s->cstale[i] || s->cassume[i] != 0u ||
        i >= s->vgen->cap || !s->vgen->in[i] ||
        term_ext(s->clauses[i]->lits[0].atom) != FOL_LAB_EQ) {
      continue;
    }
    FolSubst sub = {{0}};
    hit = fol_match(s->ueq_lhs[k], a, &sub) && fol_match(s->ueq_rhs[k], b, &sub);
  }
  if (indexed) {
    fol_dt_end(d);
  }
  return hit;
}

static u8 fol_fgj_congruent(const CnfState *s, u32 id, Term a, Term b, u32 depth) {
  if (depth > FOL_FGJ_DEPTH || cnf_late_tick()) {
    return 0u;
  }
  if (fol_fgj_same(a, b)) {
    return 1u;
  }
  if (depth && (fol_fgj_instance(s, id, a, b) || fol_fgj_instance(s, id, b, a))) {
    return 1u;
  }
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR ||
      term_ext(a) != term_ext(b) || term_ctr_n(a) != term_ctr_n(b)) {
    return 0u;
  }
  for (u32 i = 0; i < term_ctr_n(a); i++) {
    if (!fol_fgj_congruent(s, id, term_ctr_at(a, i), term_ctr_at(b, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

static u8 fol_fgj_context(const CnfState *s, const FolClause *c, u32 id) {
  if (s->vgen == NULL || s->avatar_on || c->n_lits != 1u || c->lits[0].sign) {
    return 0u;
  }
  Term eq = c->lits[0].atom;
  return fol_atom_is_eq(eq) && term_ext(eq) == FOL_LAB_EQ &&
         fol_fgj_congruent(s, id, term_ctr_at(eq, 0u), term_ctr_at(eq, 1u), 0u);
}
