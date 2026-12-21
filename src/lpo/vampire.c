// thvm_lpo_vampire - Vampire 5.0.1's LPO (Kernel/LPO.cpp:42-200) for a
// total precedence, thvm_lpo otherwise: compare is clpo with cMA, cLMA,
// cAA and alpha, and the one-way test lpo with lexMAE and majo.  It keeps
// no memo and stops at the first argument that decides, where thvm_lpo
// memoizes every pair it visits: on large terms (LAT086-1 under Vampire's
// entry 77) the memo lookups cost more than the walk.  LPO is a function
// of the precedence, so both answer alike; equal precedences of distinct
// symbols (labels past the table), recursion past LV_DEPTH and the lane's
// deadline (lpo_deadline_fired) are left to thvm_lpo.

#define LV_DEPTH 512u

typedef struct {
  const LpoConfig *cfg;
  const FolSubst  *subst;
  u32              depth;
  u8               bail;
} LvCtx;

static LpoCmp lv_rev(LpoCmp r) {
  return r == LPO_GT ? LPO_LT : r == LPO_LT ? LPO_GT : r;
}

static u8 lv_enter(LvCtx *c) {
  if (++c->depth > LV_DEPTH || lpo_deadline_fired()) {
    c->bail = 1u;
  }
  return !c->bail;
}

static LpoCmp lv_prec(LvCtx *c, Term s, Term t) {
  if (term_tag(s) != TAG_CTR || term_tag(t) != TAG_CTR) {
    c->bail = 1u;
    return LPO_UN;
  }
  u32 a = term_ext(s), b = term_ext(t);
  if (a == b) {
    return LPO_EQ;
  }
  u32 pa = a < c->cfg->n_labels ? c->cfg->precedence[a] : 0u;
  u32 pb = b < c->cfg->n_labels ? c->cfg->precedence[b] : 0u;
  if (pa == pb) {
    c->bail = 1u;
    return LPO_UN;
  }
  return pa > pb ? LPO_GT : LPO_LT;
}

static LpoCmp lv_clpo(LvCtx *c, Term s, Term t);
static LpoCmp lv_lpo(LvCtx *c, Term s, Term t);

static LpoCmp lv_bound(LvCtx *c, Term s, Term t, u8 pending);

// SubstHelper.hpp:57-103. Each side is above the substitution until
// its first variable. Variables inside the image must stay untouched.
enum { LV_LEFT = 1u, LV_RIGHT = 2u, LV_BOTH = LV_LEFT | LV_RIGHT };

fn Term lv_binding(const FolSubst *subst, Term t) {
  u32 id = term_ext(t);
  return id < FOL_MAX_VAR && subst->bindings[id] ? subst->bindings[id] : t;
}

fn LpoCmp lv_dir(LvCtx *c, Term s, Term t, u8 pending) {
  return pending ? lv_bound(c, s, t, pending) : lv_lpo(c, s, t);
}

// Whether some argument of x from i on is >= t (alpha).
fn LpoCmp lv_alpha(LvCtx *c, Term x, u32 i, Term t, u8 pending) {
  u32 n = term_ctr_n(x);
  for (; i < n && !c->bail; i++) {
    if (lv_dir(c, term_ctr_at(x, i), t, pending) != LPO_UN) {
      return LPO_GT;
    }
  }
  return LPO_UN;
}

// s against the arguments of t from i on, s's head above t's (cMA).
static LpoCmp lv_cma(LvCtx *c, Term s, Term t, u32 i) {
  u32 n = term_ctr_n(t);
  for (; i < n && !c->bail; i++) {
    switch (lv_clpo(c, s, term_ctr_at(t, i))) {
      case LPO_EQ:
      case LPO_LT:
        return LPO_LT;
      case LPO_UN:
        return lv_rev(lv_alpha(c, t, i + 1u, s, 0u));
      default:
        break;
    }
  }
  return LPO_GT;
}

static LpoCmp lv_compare(LvCtx *c, Term s, Term t) {
  if (s == t) {
    return LPO_EQ;
  }
  if (term_tag(s) == TAG_FVR) {
    return lpo_var_occurs_in(t, term_ext(s)) ? LPO_LT : LPO_UN;
  }
  return lv_clpo(c, s, t);
}

static LpoCmp lv_clpo(LvCtx *c, Term s, Term t) {
  if (term_tag(t) == TAG_FVR) {
    return lpo_var_occurs_in(s, term_ext(t)) ? LPO_GT : LPO_UN;
  }
  if (!lv_enter(c)) {
    return LPO_UN;
  }
  LpoCmp r = LPO_UN;
  switch (lv_prec(c, s, t)) {
    case LPO_EQ: {
      u32 n = term_ctr_n(s), i = 0u;
      r = LPO_EQ;
      for (; i < n && r == LPO_EQ && !c->bail; i++) {
        r = lv_compare(c, term_ctr_at(s, i), term_ctr_at(t, i));
      }
      if (r == LPO_GT) {
        r = lv_cma(c, s, t, i);
      } else if (r == LPO_LT) {
        r = lv_rev(lv_cma(c, t, s, i));
      } else if (r == LPO_UN) {
        r = lv_alpha(c, s, i, t, 0u) == LPO_GT ? LPO_GT : lv_rev(lv_alpha(c, t, i, s, 0u));
      }
      break;
    }
    case LPO_GT:
      r = lv_cma(c, s, t, 0u);
      break;
    case LPO_LT:
      r = lv_rev(lv_cma(c, t, s, 0u));
      break;
    default:
      break;
  }
  c->depth--;
  return r;
}

// Whether s > t or s = t (lpo): LPO_GT, LPO_EQ or LPO_UN.
fn LpoCmp lv_lpo_at(LvCtx *c, Term s, Term t, u8 pending) {
  if (s == t && (pending == 0u || pending == LV_BOTH)) {
    return LPO_EQ;
  }
  if (term_tag(s) == TAG_FVR) {
    return LPO_UN;
  }
  if (term_tag(t) == TAG_FVR) {
    if (!(pending & LV_LEFT)) {
      return lpo_var_occurs_in(s, term_ext(t)) ? LPO_GT : LPO_UN;
    }
    if (term_tag(s) != TAG_CTR || !lv_enter(c)) {
      return LPO_UN;
    }
    LpoCmp hit = lv_alpha(c, s, 0u, t, LV_LEFT);
    c->depth--;
    return hit;
  }
  if (!lv_enter(c)) {
    return LPO_UN;
  }
  LpoCmp r = LPO_UN;
  switch (lv_prec(c, s, t)) {
    case LPO_EQ: {
      u32 n = term_ctr_n(s), i = 0u;
      r = LPO_EQ;
      for (; i < n && r == LPO_EQ && !c->bail; i++) {
        r = lv_dir(c, term_ctr_at(s, i), term_ctr_at(t, i), pending);
      }
      if (r == LPO_GT) {
        u32 m = term_ctr_n(t);
        for (u32 j = i; j < m && r == LPO_GT && !c->bail; j++) {
          if (lv_dir(c, s, term_ctr_at(t, j), pending) != LPO_GT) {
            r = LPO_UN;
          }
        }
      } else if (r == LPO_UN) {
        r = lv_alpha(c, s, i, t, pending);
      }
      break;
    }
    case LPO_GT: {
      u32 m = term_ctr_n(t);
      r = LPO_GT;
      for (u32 j = 0u; j < m && r == LPO_GT && !c->bail; j++) {
        if (lv_dir(c, s, term_ctr_at(t, j), pending) != LPO_GT) {
          r = LPO_UN;
        }
      }
      break;
    }
    case LPO_LT:
      r = lv_alpha(c, s, 0u, t, pending);
      break;
    default:
      break;
  }
  c->depth--;
  return r;
}

static LpoCmp lv_lpo(LvCtx *c, Term s, Term t) {
  return lv_lpo_at(c, s, t, 0u);
}

static LpoCmp lv_bound(LvCtx *c, Term s, Term t, u8 pending) {
  if ((pending & LV_LEFT) && term_tag(s) == TAG_FVR) {
    s = lv_binding(c->subst, s);
    pending &= ~LV_LEFT;
  }
  if ((pending & LV_RIGHT) && term_tag(t) == TAG_FVR) {
    t = lv_binding(c->subst, t);
    pending &= ~LV_RIGHT;
  }
  return pending ? lv_lpo_at(c, s, t, pending) : lv_lpo(c, s, t);
}

fn LpoCmp thvm_lpo_vampire(Term s, Term t, const LpoConfig *cfg) {
  if (!cfg->total) {
    return thvm_lpo(s, t, cfg);
  }
  LvCtx c = { .cfg = cfg, .depth = 0u, .bail = 0u };
  LpoCmp r = lv_compare(&c, s, t);
  return c.bail ? thvm_lpo(s, t, cfg) : r;
}
