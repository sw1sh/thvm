// The term comparisons known on one path through an ordering diagram.
// Demodulation uses its LPO directly. Forward ground joinability uses
// the active ordering of the saturation state.
#define FOL_TPO_TERMS 16u

typedef struct {
  const CnfState  *s;
  const LpoConfig *lpo;
  u8               stop;
} FolTpoCtx;

static KboCmp cnf_compare(const CnfState *s, Term lhs, Term rhs);

fn KboCmp fol_tpo_cmp(const FolTpoCtx *x, Term a, Term b) {
  return x->lpo == NULL ? cnf_compare(x->s, a, b) : (KboCmp)thvm_lpo_vampire(a, b, x->lpo);
}

// Kernel/PartialOrdering.hpp PoComp.
typedef enum {
  TPO_UNK = 0,
  TPO_GT,
  TPO_EQ,
  TPO_LT,
  TPO_NGE,
  TPO_NLE,
  TPO_INC,
} FolTpoRel;

// A transitively closed relation on a few terms: rel[i][j] is term i against
// term j, and rel[j][i] its converse.
typedef struct {
  Term term[FOL_TPO_TERMS];
  u8   rel[FOL_TPO_TERMS][FOL_TPO_TERMS];
  u8   n;
} FolTpo;

fn u8 fol_tpo_same(Term a, Term b) {
  return (a == b || kbo_eq(a, b)) ? 1u : 0u;
}

fn u8 fol_tpo_rev(u8 r) {
  switch (r) {
    case TPO_GT:  return TPO_LT;
    case TPO_LT:  return TPO_GT;
    case TPO_NGE: return TPO_NLE;
    case TPO_NLE: return TPO_NGE;
    default:      return r;
  }
}

fn u8 fol_tpo_of(KboCmp c) {
  switch (c) {
    case KBO_GT: return TPO_GT;
    case KBO_EQ: return TPO_EQ;
    case KBO_LT: return TPO_LT;
    default:     return TPO_UNK;
  }
}

// checkCompatibility, Kernel/PartialOrdering.cpp:77-128.
static u8 fol_tpo_merge(u8 old, u8 cur, u8 *out) {
  if (old == TPO_UNK) {
    *out = cur;
    return 1u;
  }
  switch (cur) {
    case TPO_GT:
      *out = TPO_GT;
      return (old == TPO_GT || old == TPO_NLE) ? 1u : 0u;
    case TPO_EQ:
      *out = TPO_EQ;
      return old == TPO_EQ ? 1u : 0u;
    case TPO_LT:
      *out = TPO_LT;
      return (old == TPO_LT || old == TPO_NGE) ? 1u : 0u;
    case TPO_INC:
      *out = TPO_INC;
      return (old == TPO_INC || old == TPO_NGE || old == TPO_NLE) ? 1u : 0u;
    case TPO_NGE:
      switch (old) {
        case TPO_LT:
        case TPO_INC:
        case TPO_NGE:
          *out = old;
          return 1u;
        case TPO_NLE:
          *out = TPO_INC;
          return 1u;
        default:
          return 0u;
      }
    case TPO_NLE:
      switch (old) {
        case TPO_GT:
        case TPO_INC:
        case TPO_NLE:
          *out = old;
          return 1u;
        case TPO_NGE:
          *out = TPO_INC;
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
static u8 fol_tpo_then(u8 ab, u8 bc) {
  if (ab == TPO_UNK || bc == TPO_UNK) {
    return TPO_UNK;
  }
  if (ab == TPO_EQ) {
    return bc;
  }
  if (bc == TPO_EQ) {
    return ab;
  }
  switch (ab) {
    case TPO_GT:
      return bc == TPO_GT ? TPO_GT : (bc == TPO_NLE || bc == TPO_INC) ? TPO_NLE : TPO_UNK;
    case TPO_LT:
      return bc == TPO_LT ? TPO_LT : (bc == TPO_NGE || bc == TPO_INC) ? TPO_NGE : TPO_UNK;
    case TPO_NLE:
      return bc == TPO_GT ? TPO_NLE : TPO_UNK;
    case TPO_NGE:
      return bc == TPO_LT ? TPO_NGE : TPO_UNK;
    default:
      return bc == TPO_GT ? TPO_NLE : bc == TPO_LT ? TPO_NGE : TPO_UNK;
  }
}

static u8 fol_tpo_put(FolTpo *po, u32 i, u32 j, u8 v, u8 *changed) {
  u8 nv;
  if (!fol_tpo_merge(po->rel[i][j], v, &nv)) {
    return 0u;
  }
  if (po->rel[i][j] != nv) {
    po->rel[i][j] = nv;
    po->rel[j][i] = fol_tpo_rev(nv);
    *changed = 1u;
  }
  return 1u;
}

// 0 when term i against term j cannot be `v` beside what the ordering holds.
static u8 fol_tpo_relate(FolTpo *po, u32 i, u32 j, u8 v) {
  u8 again = 0u;
  if (i == j) {
    return 1u;
  }
  if (!fol_tpo_put(po, i, j, v, &again)) {
    return 0u;
  }
  while (again) {
    again = 0u;
    for (u32 a = 0u; a < po->n; a++) {
      for (u32 b = 0u; b < po->n; b++) {
        if (a == b || po->rel[a][b] == TPO_UNK) {
          continue;
        }
        for (u32 c = 0u; c < po->n; c++) {
          u8 r = (c == a || c == b) ? TPO_UNK : fol_tpo_then(po->rel[a][b], po->rel[b][c]);
          if (r != TPO_UNK && !fol_tpo_put(po, a, c, r, &again)) {
            return 0u;
          }
        }
      }
    }
  }
  return 1u;
}

static i32 fol_tpo_find(const FolTpo *po, Term t) {
  for (u32 i = 0u; i < po->n; i++) {
    if (fol_tpo_same(po->term[i], t)) {
      return (i32)i;
    }
  }
  return -1;
}

// getIdExt, Kernel/TermPartialOrdering.cpp:319-343: a term joins the ordering
// with every relation the term ordering already decides.
static i32 fol_tpo_add(FolTpoCtx *x, FolTpo *po, Term t) {
  i32 at = fol_tpo_find(po, t);
  if (at >= 0) {
    return at;
  }
  if (po->n == FOL_TPO_TERMS) {
    x->stop = 1u;
    return -1;
  }
  u32 i = po->n++;
  po->term[i] = t;
  for (u32 e = 0u; e < i; e++) {
    u8 r = fol_tpo_of(fol_tpo_cmp(x, po->term[e], t));
    if (r != TPO_UNK) {
      (void)fol_tpo_relate(po, e, i, r);
    }
  }
  return (i32)i;
}

static u8 fol_tpo_set(FolTpoCtx *x, FolTpo *po, Term lhs, Term rhs, u8 rel) {
  i32 a = fol_tpo_add(x, po, lhs);
  i32 b = fol_tpo_add(x, po, rhs);
  if (a < 0 || b < 0) {
    return 0u;
  }
  return fol_tpo_relate(po, (u32)a, (u32)b, rel);
}

// getOneExternal, Kernel/TermPartialOrdering.cpp:147-209: `t`, a term outside
// the ordering, against its term `idx`.
static u8 fol_tpo_outside(const FolTpoCtx *x, const FolTpo *po, Term t, u32 idx) {
  u8 res = TPO_UNK;
  for (u32 e = 0u; e < po->n; e++) {
    u8 val = po->rel[e][idx];
    if (e == idx || val == TPO_UNK) {
      continue;
    }
    switch (fol_tpo_cmp(x, t, po->term[e])) {
      case KBO_GT:
        if (val == TPO_EQ || val == TPO_GT) {
          (void)fol_tpo_merge(res, TPO_GT, &res);
          return res;
        }
        if (val == TPO_NLE || val == TPO_INC) {
          (void)fol_tpo_merge(res, TPO_NLE, &res);
          if (res == TPO_INC) {
            return res;
          }
        }
        break;
      case KBO_EQ:
        return val;
      case KBO_LT:
        if (val == TPO_EQ || val == TPO_LT) {
          (void)fol_tpo_merge(res, TPO_LT, &res);
          return res;
        }
        if (val == TPO_NGE || val == TPO_INC) {
          (void)fol_tpo_merge(res, TPO_NGE, &res);
          if (res == TPO_INC) {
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
static u8 fol_tpo_outside2(const FolTpoCtx *x, const FolTpo *po, Term t1, Term t2) {
  u8     res = TPO_UNK;
  KboCmp c1[FOL_TPO_TERMS], c2[FOL_TPO_TERMS];
  for (u32 e = 0u; e < po->n; e++) {
    c1[e] = fol_tpo_cmp(x, t1, po->term[e]);
    c2[e] = fol_tpo_cmp(x, po->term[e], t2);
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
      u8 r = e1 == e2 ? TPO_EQ : po->rel[e1][e2];
      switch (r) {
        case TPO_EQ:
          if (r1 == KBO_EQ) {
            (void)fol_tpo_merge(res, fol_tpo_of(r2), &res);
          } else if (r1 == KBO_GT && r2 != KBO_LT) {
            (void)fol_tpo_merge(res, TPO_GT, &res);
          } else if (r1 == KBO_LT && r2 != KBO_GT) {
            (void)fol_tpo_merge(res, TPO_LT, &res);
          }
          break;
        case TPO_GT:
        case TPO_NLE:
          if (r1 != KBO_LT && r2 != KBO_LT) {
            (void)fol_tpo_merge(res, r, &res);
          }
          break;
        case TPO_LT:
        case TPO_NGE:
          if (r1 != KBO_GT && r2 != KBO_GT) {
            (void)fol_tpo_merge(res, r, &res);
          }
          break;
        case TPO_INC:
          if (r1 != KBO_GT && r2 != KBO_GT) {
            (void)fol_tpo_merge(res, TPO_NGE, &res);
          }
          if (r1 != KBO_LT && r2 != KBO_LT) {
            (void)fol_tpo_merge(res, TPO_NLE, &res);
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
// *res greater, equal, less or TPO_INC (not greater or equal) when the
// ordering relates the two terms that far.
static u8 fol_tpo_get(const FolTpoCtx *x, const FolTpo *po, Term lhs, Term rhs, u8 *res) {
  if (fol_tpo_same(lhs, rhs)) {
    *res = TPO_EQ;
    return 1u;
  }
  i32 a = fol_tpo_find(po, lhs);
  i32 b = fol_tpo_find(po, rhs);
  u8  v;
  if (a < 0 && b < 0) {
    v = fol_tpo_outside2(x, po, lhs, rhs);
  } else if (a < 0) {
    v = fol_tpo_outside(x, po, lhs, (u32)b);
  } else if (b < 0) {
    v = fol_tpo_rev(fol_tpo_outside(x, po, rhs, (u32)a));
  } else {
    v = po->rel[a][b];
  }
  if (v == TPO_UNK || v == TPO_NLE) {
    return 0u;
  }
  *res = (v == TPO_NGE) ? TPO_INC : v;
  return 1u;
}
