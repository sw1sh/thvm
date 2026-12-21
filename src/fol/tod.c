// Term ordering diagram of one demodulator, after Vampire's
// Kernel/TermOrderingDiagram.cpp: an unorientable equation l = r rewrites an
// instance only when l sigma is greater than r sigma, and the diagram decides
// that from sigma without building r sigma.
//
// Knuth-Bendix ordering (Kernel/TermOrderingDiagramKBO.cpp:22-106, evaluated
// as in Kernel/TermOrderingDiagram.cpp:103-136). Weights and variable counts
// are additive over a substitution, so both follow from sigma alone:
//
//   weight(l sigma) - weight(r sigma) = base + sum coef_v * weight(sigma v)
//   count(u, l sigma) - count(u, r sigma) = sum coef_v * count(u, sigma v)
//
// with coef_v = count(v, l) - count(v, r). The record keeps base and the
// nonzero coef_v, and what a weight tie means for the two top symbols. The
// answer is the one thvm_kbo gives on the built terms (kbo_lin_rek's table),
// and the right side is built only when the rule fires.
//
// Lexicographic path ordering (Kernel/TermOrderingDiagramLPO.cpp:21-120). A
// node compares a subterm s of l with a subterm t of r and leaves by one of
// three exits: greater, equal, or neither. A node is expanded the first time
// an evaluation reaches it:
//
//   s and t compare the same way under every substitution: straight to that exit;
//   s or t is a variable: a leaf, which compares the two instances;
//   s = f(..), t = f(..): the argument pairs in turn while they are equal; at
//     the first greater pair s must exceed the later arguments of t, at the
//     first other pair a later argument of s must reach t;
//   f above g: s must exceed every argument of t;
//   otherwise: an argument of s must reach t.
//
// A full node pool turns further nodes into leaves, which is always correct.
// A path through the diagram carries the outcomes needed to reach it
// (Kernel/TermPartialOrdering.cpp). These can decide a later leaf.

#define FOL_TOD_VARS  16u
#define FOL_TOD_DEPTH 256u
#define FOL_TOD_NODES 48u
#define FOL_TOD_ARITY 4u
#define FOL_TOD_NO    0u
#define FOL_TOD_YES   1u
#define FOL_TOD_ROOT  2u

typedef enum {
  FOL_TOD_UNBUILT = 0,
  FOL_TOD_FULL,
  FOL_TOD_NEVER,
  FOL_TOD_POLY,
  FOL_TOD_LPO,
} FolTodKind;

typedef enum {
  FOL_TOD_TERM = 0,
  FOL_TOD_LEAF,
  FOL_TOD_GOTO,
} FolTodNodeKind;

typedef struct {
  Term s, t;
  u16  gt, eq, nge;
  u8   kind;
  u8   via;        // 3 * predecessor + exit, or zero at the root
} FolTodNode;

_Static_assert(3u * FOL_TOD_NODES <= UINT8_MAX, "diagram paths fit in a byte");

typedef enum {
  FOL_TOD_TIE_NO = 0,
  FOL_TOD_TIE_GT,
  FOL_TOD_TIE_ARGS,
  FOL_TOD_TIE_FULL,
} FolTodTie;

typedef struct FolTod {
  const KboConfig *cfg;
  const LpoConfig *lpo;
  FolTodNode      *nodes;
  Term             lhs;
  u64              gc;
  i64              base;
  u16              var[FOL_TOD_VARS];
  i16              coef[FOL_TOD_VARS];
  u16              n_nodes;
  u16              root;
  u8               n;
  u8               kind;
  u8               tie;
} FolTod;

static u8 fol_tod_side(FolTod *d, Term t, i16 sign, u32 depth) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      u32 id = term_ext(t);
      for (u32 k = 0u; k < d->n; k++) {
        if (d->var[k] == id) {
          d->coef[k] = (i16)(d->coef[k] + sign);
          return 1u;
        }
      }
      if (d->n == FOL_TOD_VARS || id >= FOL_MAX_VAR) {
        return 0u;
      }
      d->var[d->n]  = (u16)id;
      d->coef[d->n] = sign;
      d->n++;
      return 1u;
    }
    case TAG_CTR: {
      if (depth == FOL_TOD_DEPTH) {
        return 0u;
      }
      d->base += (i64)sign * (i64)kbo_weight(d->cfg, t);
      u32 n = term_ctr_n(t);
      for (u32 i = 0u; i < n; i++) {
        if (!fol_tod_side(d, term_ctr_at(t, i), sign, depth + 1u)) {
          return 0u;
        }
      }
      return 1u;
    }
    default:
      return 0u;
  }
}

static u8 fol_tod_tie(const KboConfig *cfg, Term lhs, Term rhs) {
  if (term_tag(rhs) != TAG_CTR) {
    return FOL_TOD_TIE_FULL;
  }
  if (term_ext(lhs) != term_ext(rhs)) {
    return kbo_prec(cfg, lhs) > kbo_prec(cfg, rhs) ? FOL_TOD_TIE_GT : FOL_TOD_TIE_NO;
  }
  return term_ctr_n(lhs) == term_ctr_n(rhs) ? FOL_TOD_TIE_ARGS : FOL_TOD_TIE_NO;
}

fn void fol_tod(FolTod *d, const KboConfig *cfg, Term lhs, Term rhs) {
  FolTodNode *nodes = d->nodes;
  memset(d, 0, sizeof *d);
  d->nodes = nodes;
  d->cfg   = cfg;
  d->kind  = FOL_TOD_FULL;
  if (term_tag(lhs) != TAG_CTR || !fol_tod_side(d, lhs, 1, 0u)) {
    return;
  }
  u32 n_lhs = d->n;
  if (!fol_tod_side(d, rhs, -1, 0u)) {
    return;
  }
  // A variable of the right side alone stays unbound, so its count is negative.
  if (d->n > n_lhs) {
    d->kind = FOL_TOD_NEVER;
    return;
  }
  u16 var[FOL_TOD_VARS];
  i16 coef[FOL_TOD_VARS];
  u32 n = 0u;
  memcpy(var, d->var, sizeof var);
  memcpy(coef, d->coef, sizeof coef);
  for (u32 pass = 0u; pass < 2u; pass++) {
    for (u32 k = 0u; k < n_lhs; k++) {
      if (pass == 0u ? coef[k] > 0 : coef[k] < 0) {
        d->var[n]    = var[k];
        d->coef[n++] = coef[k];
      }
    }
  }
  d->n    = (u8)n;
  d->tie  = fol_tod_tie(cfg, lhs, rhs);
  d->kind = FOL_TOD_POLY;
}

// Only rule subterms recurse, bounded by fol_tod_side. Images use
// KBO's iterative walk even when a match supplies a very deep term.
static void fol_tod_kbo_add(KboLin *st, Term t, const FolSubst *b, int sign, long long *phi) {
  if (b == NULL || term_tag(t) == TAG_FVR) {
    kbo_lin_addto_walk(st, b ? fol_binding(b, t) : t, sign, phi);
    return;
  }
  *phi += (long long)sign * kbo_weight(st->cfg, t);
  u64 base;
  u32 n = kbo_ctr_children(t, &base);
  for (u32 i = 0u; i < n; i++) {
    fol_tod_kbo_add(st, heap_read(base + i), b, sign, phi);
  }
}

// TermOrderingDiagramKBO.cpp:73-105. Only equality can reach the
// next argument. A negative variable balance rules out both GT and EQ.
static KboCmp fol_tod_kbo_cmp(KboLin *st, Term s, Term t, const FolSubst *b, u8 pending) {
  pending = fol_bound_pair(b, &s, &t, pending);
  if (!pending) {
    return thvm_kbo_nomemo(s, t, st->cfg);
  }
  if (s == t && pending == FOL_BOTH) {
    return KBO_EQ;
  }
  long long phi = 0;
  fol_tod_kbo_add(st, s, pending & FOL_LEFT  ? b : NULL,  1, &phi);
  fol_tod_kbo_add(st, t, pending & FOL_RIGHT ? b : NULL, -1, &phi);
  KboCmp vars = kbo_lin_decide_clear(st);
  if (vars == KBO_LT || vars == KBO_UN || phi < 0) {
    return KBO_UN;
  }
  if (phi > 0 || term_tag(t) == TAG_FVR) {
    return KBO_GT;
  }
  if (term_tag(s) != TAG_CTR || term_tag(t) != TAG_CTR) {
    return KBO_UN;
  }
  if (term_ext(s) != term_ext(t)) {
    return kbo_prec(st->cfg, s) > kbo_prec(st->cfg, t) ? KBO_GT : KBO_UN;
  }
  u64 sb, tb;
  u32 n = kbo_ctr_children(s, &sb);
  if (n != kbo_ctr_children(t, &tb)) {
    return KBO_UN;
  }
  for (u32 i = 0u; i < n; i++) {
    KboCmp c = fol_tod_kbo_cmp(st, heap_read(sb + i), heap_read(tb + i), b, pending);
    if (c != KBO_EQ) {
      return c;
    }
  }
  return KBO_EQ;
}

// 1 when lhs under b is greater than rhs under b, 0 when it is not, and 2
// when the record cannot tell and the caller compares the built terms.
fn u8 fol_tod_gt(const FolTod *d, Term lhs, Term rhs, const FolSubst *b) {
  switch (d->kind) {
    case FOL_TOD_NEVER: return 0u;
    case FOL_TOD_POLY:  break;
    default:            return 2u;
  }
  KboLin *st = &g_kbo_st;
  st->cfg       = d->cfg;
  st->n_touched = 0u;
  long long phi = d->base;
  for (u32 k = 0u; k < d->n; k++) {
    Term bound = b->bindings[d->var[k]];
    if (bound == 0) {
      kbo_lin_clear(st);
      return 2u;
    }
    kbo_lin_addto_walk(st, bound, d->coef[k], &phi);
  }
  KboCmp vars = kbo_lin_decide_clear(st);
  if (vars == KBO_LT || vars == KBO_UN || phi < 0) {
    return 0u;
  }
  if (phi > 0) {
    return 1u;
  }
  switch (d->tie) {
    case FOL_TOD_TIE_GT:   return 1u;
    case FOL_TOD_TIE_FULL: return 2u;
    case FOL_TOD_TIE_ARGS: break;
    default:               return 0u;
  }
  // The first argument pair whose instances differ decides.
  u32 n = term_ctr_n(lhs);
  for (u32 i = 0u; i < n; i++) {
    Term l = term_ctr_at(lhs, i), r = term_ctr_at(rhs, i);
    if (l == r) {
      continue;
    }
    KboCmp c = fol_tod_kbo_cmp(st, l, r, b, FOL_BOTH);
    if (c != KBO_EQ) {
      return c == KBO_GT ? 1u : 0u;
    }
  }
  return 0u;
}

fn void fol_tod_lpo(FolTod *d, const LpoConfig *cfg, Term lhs, Term rhs) {
  FolTodNode *nodes = d->nodes;
  memset(d, 0, sizeof *d);
  d->kind = FOL_TOD_FULL;
  if (nodes == NULL) {
    nodes = (FolTodNode *)malloc(FOL_TOD_NODES * sizeof(FolTodNode));
  }
  if (nodes == NULL) {
    return;
  }
  d->nodes   = nodes;
  d->lpo     = cfg;
  d->lhs     = lhs;
  d->gc      = gc_count();
  d->n_nodes = FOL_TOD_ROOT + 1u;
  d->root    = FOL_TOD_ROOT;
  nodes[FOL_TOD_ROOT] =
      (FolTodNode){lhs, rhs, FOL_TOD_YES, FOL_TOD_NO, FOL_TOD_NO, FOL_TOD_TERM, 0u};
  d->kind = FOL_TOD_LPO;
}

static u16 fol_tod_node(FolTod *d, Term s, Term t, u16 gt, u16 eq, u16 nge) {
  d->nodes[d->n_nodes] = (FolTodNode){s, t, gt, eq, nge, FOL_TOD_TERM, 0u};
  return d->n_nodes++;
}

// s must exceed the arguments of t from `from` on: the entry of that chain.
static u16 fol_tod_exceeds(FolTod *d, Term s, Term t, u32 from, u16 gt, u16 nge) {
  u16 next = gt;
  for (u32 j = term_ctr_n(t); j > from; j--) {
    next = fol_tod_node(d, s, term_ctr_at(t, j - 1u), next, nge, nge);
  }
  return next;
}

// An argument of s from `from` on must reach t.
static u16 fol_tod_reaches(FolTod *d, Term s, Term t, u32 from, u16 gt, u16 nge) {
  u16 next = nge;
  for (u32 k = term_ctr_n(s); k > from; k--) {
    next = fol_tod_node(d, term_ctr_at(s, k - 1u), t, gt, gt, next);
  }
  return next;
}

// A fresh expansion is a tree up to its exits into older continuations.
// Record only internal edges. An older continuation can also be reached
// from other paths, so the expansion must leave its facts alone.
static void fol_tod_trace(FolTod *d, u32 first, u16 to, u8 via) {
  if (to < first || !d->lpo->total) {
    return;
  }
  d->nodes[to].via = via;
  for (u32 i = first; i < d->n_nodes; i++) {
    FolTodNode *n = &d->nodes[i];
    u16 next[] = {n->gt, n->eq, n->nge};
    for (u32 k = 0u; k < 3u; k++) {
      if (next[k] >= first) {
        d->nodes[next[k]].via = (u8)(3u * i + k);
      }
    }
  }
}

// TermOrderingDiagram.cpp:239-270,354-385. A failed forward test on
// open terms establishes only NGE. Reconstruct the path once, when
// the variable comparison first becomes reachable.
static u8 fol_tod_implied(const FolTod *d, const FolTodNode *n, u16 *to) {
  static const u8 rels[] = {TPO_GT, TPO_EQ, TPO_NGE};
  FolTpoCtx order = {.lpo = d->lpo};
  FolTpo po = {0};
  for (u8 via = n->via; via != 0u;) {
    const FolTodNode *prev = &d->nodes[via / 3u];
    if (!fol_tpo_set(&order, &po, prev->s, prev->t, rels[via % 3u])) {
      return 0u;
    }
    via = prev->via;
  }
  u8 rel;
  if (!fol_tpo_get(&order, &po, n->s, n->t, &rel)) {
    return 0u;
  }
  *to = rel == TPO_GT ? n->gt : rel == TPO_EQ ? n->eq : n->nge;
  return 1u;
}

static void fol_tod_expand(FolTod *d, u32 at) {
  FolTodNode n = d->nodes[at];
  u16        to;
  switch (thvm_lpo_vampire(n.s, n.t, d->lpo)) {
    case LPO_GT: to = n.gt; break;
    case LPO_EQ: to = n.eq; break;
    case LPO_LT: to = n.nge; break;
    default: {
      if (n.via && (term_tag(n.s) == TAG_FVR || term_tag(n.t) == TAG_FVR) &&
          fol_tod_implied(d, &n, &to)) {
        break;
      }
      u32 ns = term_tag(n.s) == TAG_CTR ? term_ctr_n(n.s) : 0u;
      u32 nt = term_tag(n.t) == TAG_CTR ? term_ctr_n(n.t) : 0u;
      if (term_tag(n.s) != TAG_CTR || term_tag(n.t) != TAG_CTR || ns > FOL_TOD_ARITY ||
          nt > FOL_TOD_ARITY || d->n_nodes + FOL_TOD_ARITY * FOL_TOD_ARITY > FOL_TOD_NODES) {
        d->nodes[at].kind = FOL_TOD_LEAF;
        return;
      }
      u32 first = d->n_nodes;
      u32 ls = term_ext(n.s), lt = term_ext(n.t);
      u32 ps = ls < d->lpo->n_labels ? d->lpo->precedence[ls] : 0u;
      u32 pt = lt < d->lpo->n_labels ? d->lpo->precedence[lt] : 0u;
      if (ls == lt && ns == nt) {
        to = n.eq;
        for (u32 i = ns; i > 0u; i--) {
          u16 more = fol_tod_exceeds(d, n.s, n.t, i, n.gt, n.nge);
          u16 some = fol_tod_reaches(d, n.s, n.t, i, n.gt, n.nge);
          to = fol_tod_node(d, term_ctr_at(n.s, i - 1u), term_ctr_at(n.t, i - 1u), more, to, some);
        }
      } else if (ps > pt) {
        to = fol_tod_exceeds(d, n.s, n.t, 0u, n.gt, n.nge);
      } else {
        to = fol_tod_reaches(d, n.s, n.t, 0u, n.gt, n.nge);
      }
      fol_tod_trace(d, first, to, n.via);
      break;
    }
  }
  d->nodes[at].kind = FOL_TOD_GOTO;
  d->nodes[at].gt   = to;
}

// TermOrderingDiagram.cpp:99-101, LPO.cpp:76-79. The less and incomparable
// cases share one exit, so only the forward comparison is needed here.
static LpoCmp fol_tod_lpo_leaf(Term s, Term t, const FolSubst *b, const LpoConfig *cfg) {
  if (cfg->total) {
    LvCtx c = {.cfg = cfg, .subst = b};
    LpoCmp r = lv_bound(&c, s, t, FOL_BOTH);
    if (!c.bail) {
      return r;
    }
  }
  Term l = fol_subst_apply(s, b);
  Term r = fol_subst_apply(t, b);
  return thvm_lpo(l, r, cfg);
}

fn u8 fol_tod_lpo_gt(FolTod *d, const FolSubst *b) {
  if (d->kind != FOL_TOD_LPO) {
    return 2u;
  }
  // A branch points straight to the next unresolved comparison after its
  // first traversal. Keep the forwarding node for other incoming branches.
  u16 *edge = &d->root;
  while (*edge > FOL_TOD_YES) {
    FolTodNode *n = &d->nodes[*edge];
    switch (n->kind) {
      case FOL_TOD_TERM:
        fol_tod_expand(d, *edge);
        break;
      case FOL_TOD_GOTO:
        *edge = n->gt;
        break;
      default:
        switch (fol_tod_lpo_leaf(n->s, n->t, b, d->lpo)) {
          case LPO_GT: edge = &n->gt; break;
          case LPO_EQ: edge = &n->eq; break;
          default:     edge = &n->nge; break;
        }
        break;
    }
  }
  return (u8)*edge;
}
