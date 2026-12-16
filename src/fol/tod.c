// Term ordering diagram of one demodulator under the Knuth-Bendix ordering,
// after Vampire's Kernel/TermOrderingDiagramKBO.cpp:22-106 and the evaluation
// in Kernel/TermOrderingDiagram.cpp:103-136.
//
// An unorientable equation l = r rewrites an instance only when l sigma is
// greater than r sigma. Weights and variable counts are additive over a
// substitution, so both follow from sigma alone:
//
//   weight(l sigma) - weight(r sigma) = base + sum coef_v * weight(sigma v)
//   count(u, l sigma) - count(u, r sigma) = sum coef_v * count(u, sigma v)
//
// with coef_v = count(v, l) - count(v, r). The record keeps base and the
// nonzero coef_v, and what a weight tie means for the two top symbols. The
// answer is the one thvm_kbo gives on the built terms (kbo_lin_rek's table),
// and the right side is built only when the rule fires.

#define FOL_TOD_VARS  6u
#define FOL_TOD_DEPTH 64u

typedef enum {
  FOL_TOD_UNBUILT = 0,
  FOL_TOD_FULL,
  FOL_TOD_NEVER,
  FOL_TOD_POLY,
} FolTodKind;

typedef enum {
  FOL_TOD_TIE_NO = 0,
  FOL_TOD_TIE_GT,
  FOL_TOD_TIE_ARGS,
  FOL_TOD_TIE_FULL,
} FolTodTie;

typedef struct FolTod {
  const KboConfig *cfg;
  i64              base;
  u16              var[FOL_TOD_VARS];
  i16              coef[FOL_TOD_VARS];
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
  memset(d, 0, sizeof *d);
  d->cfg  = cfg;
  d->kind = FOL_TOD_FULL;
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

// 1 when lhs under b is greater than rhs under b, 0 when it is not, and 2
// when the record cannot tell and the caller compares the built terms.
fn u8 fol_tod_gt(const FolTod *d, Term lhs, Term rhs, const FolSubst *b) {
  switch (d->kind) {
    case FOL_TOD_NEVER: return 0u;
    case FOL_TOD_POLY:  break;
    default:            return 2u;
  }
  if (!g_kbo_persist) {
    thvm_kbo_invalidate();
  } else if (d->cfg != g_kbo_last_cfg) {
    g_kbo_last_cfg = d->cfg;
    thvm_kbo_invalidate();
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
    int sign = d->coef[k] > 0 ? 1 : -1;
    for (int r = d->coef[k] * sign; r > 0; r--) {
      kbo_lin_addto(st, bound, sign, &phi);
    }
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
    KboCmp c = kbo_compare_core(fol_subst_apply(l, b), fol_subst_apply(r, b), d->cfg);
    if (c != KBO_EQ) {
      return c == KBO_GT ? 1u : 0u;
    }
  }
  return 0u;
}
