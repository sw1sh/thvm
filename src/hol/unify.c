// ===================================================================
// Bounded higher-order pre-unification
// ===================================================================
//
// A search over sets of constraints s = t below a context of bound
// variables, after Vukmirovic, Bentkamp and Nummelin ("Efficient full
// higher-order unification", LMCS 2021) and Vampire 5.1.2's
// Kernel/HOL/Unifier.cpp. Rigid pairs decompose, a variable applied to
// distinct bound variables is solved at once, and any other flexible-rigid
// pair branches: X a1 .. an = f b1 .. bm first the first-order way, X = f b1
// .. b(m-n) and the last n arguments equal, then over the imitation and the
// projections, each of which costs one unit of depth. At the depth limit, and for pairs of flexible terms,
// what is left becomes negative equations of the conclusion. With
// extensionality, so does a clash of two rigid terms of Boolean or function
// type below some symbol, and P a1 .. an against a truth value: the constant
// predicate solves that pair and the open condition keeps the others, as for
// F a = ite (P a) (G a) (H a) with ite true x y = x.

enum { HOL_CELLS = 8192, HOL_MAX_LEFT = 6, HOL_TRAIL = 4096 };

typedef struct {
  HolTm s, t;
  u32   ctx;
  u32   next;
} HolCell;

typedef struct {
  HolTy ty;
  u32   up;
} HolCtx;

typedef void (*HolEmit)(Hol *h, void *arg);

typedef struct HolUnify {
  HolCell cell[HOL_CELLS];
  HolCtx  ctx[HOL_CELLS];
  u32     ncell;
  u32     nctx;
  u32     held;        // pairs a branch leaves for the conclusion
  u32     nheld;
  u32     trail[HOL_TRAIL];
  u32     ntrail;
  u32     nextv;       // next fresh variable
  HolTm   left[2 * HOL_MAX_LEFT];
  u32     nleft;       // constraints left, as pairs of closed terms
  u32     nsol;
  u32     max_sol;
  u32     depth;
  u8      ext;         // clashes of Boolean and function type may stay
  u8      open;        // flexible-rigid pairs may stay at the depth limit
  HolEmit emit;
  void   *arg;
} HolUnify;

static void hol_u_bind(Hol *h, HolUnify *u, u32 v, HolTm t) {
  if (u->ntrail == HOL_TRAIL) {
    hol_over(h, __LINE__);
    return;
  }
  u->trail[u->ntrail++] = v;
  hol_bind(h, v, t);
}

static void hol_u_undo(Hol *h, HolUnify *u, u32 mark) {
  while (u->ntrail > mark) {
    hol_bind(h, u->trail[--u->ntrail], 0);
  }
}

static u32 hol_u_cell(Hol *h, HolUnify *u, HolTm s, HolTm t, u32 ctx, u32 next) {
  if (u->ncell == HOL_CELLS) {
    hol_over(h, __LINE__);
    return next;
  }
  u->cell[u->ncell] = (HolCell){s, t, ctx, next};
  return u->ncell++;
}

static HolTm hol_u_fresh(Hol *h, HolUnify *u, HolTy ty) {
  return hol_var(h, u->nextv++, ty);
}

// Rewrites a bound variable at the head until the head is free or rigid.
static HolTm hol_deref(Hol *h, HolTm t) {
  while (!h->over) {
    HolTm hd = HN(t).head;
    if (HK(hd) != HOL_VAR || h->bind[HN(hd).a] == 0) {
      break;
    }
    HolTm args[HOL_MAX_ARGS];
    u32   n = hol_args(h, t, args);
    t = h->bind[HN(hd).a];
    for (u32 i = 0; i < n; i++) {
      t = hol_app(h, t, args[i]);
    }
  }
  return t;
}

// t with the loose indices idx[0..n-1] (below d binders) bound by n new
// lambdas; *bad is 1 when another loose index occurs only below a variable's
// arguments and 2 when it occurs rigidly.
static HolTm hol_abstract(Hol *h, HolTm t, const u32 *idx, u32 n, u32 d, int flex, int *bad) {
  if (HN(t).loose <= d || *bad == 2) {
    return t;
  }
  switch (HK(t)) {
    case HOL_BV: {
      u32 j = HN(t).a - d;
      for (u32 k = 0; k < n; k++) {
        if (idx[k] == j) {
          return hol_bv(h, d + n - 1 - k, HN(t).ty);
        }
      }
      *bad = flex && *bad != 2 ? 1 : 2;
      return t;
    }
    case HOL_APP: {
      int   fx = flex || HK(HN(t).head) == HOL_VAR;
      HolTm f  = hol_abstract(h, HN(t).a, idx, n, d, fx, bad);
      return hol_app(h, f, hol_abstract(h, HN(t).b, idx, n, d, fx, bad));
    }
    case HOL_LAM: {
      return hol_lam(h, h->type[HN(t).ty].dom, hol_abstract(h, HN(t).a, idx, n, d + 1, flex, bad));
    }
    default: {
      return t;
    }
  }
}

// Binds the head of s when its arguments are distinct bound variables:
// 1 bound, 0 no such case, -1 no solution.
static int hol_u_pattern(Hol *h, HolUnify *u, HolTm s, HolTm t) {
  HolTm args[HOL_MAX_ARGS];
  u32   idx[HOL_MAX_ARGS];
  u32   n = hol_args(h, s, args);
  for (u32 i = 0; i < n; i++) {
    HolTm a = hol_sub(h, args[i]);
    if (HK(a) != HOL_BV) {
      return 0;
    }
    idx[i] = HN(a).a;
    for (u32 j = 0; j < i; j++) {
      if (idx[j] == idx[i]) {
        return 0;
      }
    }
  }
  t = hol_sub(h, t);
  if (h->over) {
    return -1;
  }
  int occ = hol_occurs(h, t, HN(HN(s).head).a);
  if (occ != 0) {
    return occ == 2 && HK(HN(t).head) != HOL_VAR ? -1 : 0;
  }
  int   bad = 0;
  HolTm b   = hol_abstract(h, t, idx, n, 0, 0, &bad);
  if (bad != 0 || h->over) {
    return bad == 2 || h->over ? -1 : 0;
  }
  for (u32 i = n; i > 0; i--) {
    b = hol_lam(h, HN(args[i - 1]).ty, b);
  }
  hol_u_bind(h, u, HN(HN(s).head).a, b);
  return 1;
}

// \x1 .. xn. head (H1 x1 .. xn) .. (Hk x1 .. xn), the xi of the types of
// flex's arguments; the head is a closed term, or the argument number proj.
static HolTm hol_general(Hol *h, HolUnify *u, HolTm head, int proj, const HolTm *args, u32 n, u32 k) {
  HolTm t = proj >= 0 ? hol_bv(h, n - 1 - (u32)proj, HN(args[proj]).ty) : head;
  for (u32 j = 0; j < k; j++) {
    HolTy ty = h->type[HN(t).ty].dom;
    for (u32 i = n; i > 0; i--) {
      ty = hol_type(h, HN(args[i - 1]).ty, ty, NULL);
    }
    HolTm x = hol_u_fresh(h, u, ty);
    for (u32 i = 0; i < n; i++) {
      x = hol_app(h, x, hol_bv(h, n - 1 - i, HN(args[i]).ty));
    }
    t = hol_app(h, t, x);
  }
  for (u32 i = n; i > 0; i--) {
    t = hol_lam(h, HN(args[i - 1]).ty, t);
  }
  return t;
}

static HolTm hol_u_close(Hol *h, const HolUnify *u, HolTm t, u32 ctx) {
  t = hol_sub(h, t);
  for (; ctx != 0; ctx = u->ctx[ctx].up) {
    t = hol_lam(h, u->ctx[ctx].ty, t);
  }
  return t;
}

// 1 while the search may go on.
static int hol_u_solve(Hol *h, HolUnify *u, u32 cons, u32 depth) {
  u32 wait = 0;
  u32 kept = 0;
  u32 nkept = 0;
  u32 seen = h->stamp;
  for (;;) {
    if (cons == 0) {
      if (wait == 0 || seen == h->stamp) {
        break;
      }
      cons = wait;
      wait = 0;
      seen = h->stamp;
    }
    int     top = cons == 1;
    HolCell c   = u->cell[cons];
    cons = c.next;
    if (h->over || ++h->work > h->work_max) {
      hol_over(h, __LINE__);
      return 0;
    }
    HolTm s = hol_deref(h, c.s);
    HolTm t = hol_deref(h, c.t);
    if (s == t) {
      continue;
    }
    if (HK(s) == HOL_LAM || HK(t) == HOL_LAM) {
      HolTy dom = h->type[HN(s).ty].dom;
      if (u->nctx == HOL_CELLS) {
        hol_over(h, __LINE__);
        return 0;
      }
      u->ctx[u->nctx] = (HolCtx){dom, c.ctx};
      HolTm x = hol_bv(h, 0, dom);
      s = HK(s) == HOL_LAM ? HN(s).a : hol_app(h, hol_shift(h, s, 1, 0), x);
      t = HK(t) == HOL_LAM ? HN(t).a : hol_app(h, hol_shift(h, t, 1, 0), x);
      cons = hol_u_cell(h, u, s, t, u->nctx++, cons);
      continue;
    }
    HolTm hs = HN(s).head;
    HolTm ht = HN(t).head;
    int   fs = HK(hs) == HOL_VAR;
    int   ft = HK(ht) == HOL_VAR;
    if (!fs && !ft) {
      if (hs == ht && HN(s).nargs == HN(t).nargs) {
        while (HK(s) == HOL_APP) {
          cons = hol_u_cell(h, u, HN(s).b, HN(t).b, c.ctx, cons);
          s = HN(s).a;
          t = HN(t).a;
        }
        continue;
      }
      if (u->ext && !top && nkept < HOL_MAX_LEFT && (HN(s).ty == h->o || HARROW(HN(s).ty))) {
        kept = hol_u_cell(h, u, s, t, c.ctx, kept);
        nkept++;
        continue;
      }
      return 1;
    }
    if (fs) {
      int r = hol_u_pattern(h, u, s, t);
      if (r != 0) {
        if (r < 0) {
          return !h->over;
        }
        continue;
      }
    }
    if (ft) {
      int r = hol_u_pattern(h, u, t, s);
      if (r != 0) {
        if (r < 0) {
          return !h->over;
        }
        continue;
      }
    }
    wait = hol_u_cell(h, u, s, t, c.ctx, wait);
  }
  u32 pick = 0;
  u32 nwait = 0;
  for (u32 c = wait; c != 0; c = u->cell[c].next) {
    int fs = HK(HN(u->cell[c].s).head) == HOL_VAR;
    int ft = HK(HN(u->cell[c].t).head) == HOL_VAR;
    if (pick == 0 && !(fs && ft)) {
      pick = c;
    }
    nwait++;
  }
  if (pick == 0 || depth >= u->depth) {
    if (nwait + nkept + u->nheld > HOL_MAX_LEFT || (pick != 0 && !u->open)) {
      return 1;
    }
    u->nleft = 0;
    u32 from[3] = {kept, wait, u->held};
    for (int k = 0; k < 3; k++) {
      for (u32 c = from[k]; c != 0; c = u->cell[c].next) {
        u->left[2 * u->nleft]     = hol_u_close(h, u, u->cell[c].s, u->cell[c].ctx);
        u->left[2 * u->nleft + 1] = hol_u_close(h, u, u->cell[c].t, u->cell[c].ctx);
        u->nleft++;
      }
    }
    if (h->over) {
      return 0;
    }
    u->emit(h, u->arg);
    return ++u->nsol < u->max_sol && !h->over;
  }
  HolTm s = u->cell[pick].s;
  HolTm t = u->cell[pick].t;
  if (HK(HN(s).head) != HOL_VAR) {
    HolTm x = s;
    s = t;
    t = x;
  }
  for (u32 c = kept; c != 0; c = u->cell[c].next) {
    wait = hol_u_cell(h, u, u->cell[c].s, u->cell[c].t, u->cell[c].ctx, wait);
  }
  HolTm args[HOL_MAX_ARGS];
  u32   n    = hol_args(h, s, args);
  HolTm rig  = HN(t).head;
  u32   mark = u->ntrail;
  u32   next = u->nextv;
  u32   cell = u->ncell;
  u32   nctx = u->nctx;
  if (u->ext && n > 0 && (t == h->tru || t == h->fls) && u->nheld < HOL_MAX_LEFT) {
    u32 held = u->held;
    u32 rest = 0;
    for (u32 c = wait; c != 0; c = u->cell[c].next) {
      if (c != pick) {
        rest = hol_u_cell(h, u, u->cell[c].s, u->cell[c].t, u->cell[c].ctx, rest);
      }
    }
    u->held = hol_u_cell(h, u, s, t, u->cell[pick].ctx, held);
    u->nheld++;
    int more = hol_u_solve(h, u, rest, depth);
    hol_u_undo(h, u, mark);
    u->held = held;
    u->nheld--;
    u->nextv = next;
    u->ncell = cell;
    u->nctx  = nctx;
    if (!more) {
      return 0;
    }
  }
  for (int j = h->cfg->apply ? -2 : -1; j < (int)n; j++) {
    HolTm b;
    if (j == -2) {
      b = t;
      for (u32 i = 0; i < n && HK(b) == HOL_APP; i++) {
        b = HN(b).a;
      }
      b = hol_sub(h, b);
      if (n == 0 || HN(b).ty != HN(HN(s).head).ty || HN(b).loose != 0 ||
          hol_occurs(h, b, HN(HN(s).head).a)) {
        continue;
      }
    } else if (j < 0) {
      if (HK(rig) != HOL_SYM) {
        continue;
      }
      b = hol_general(h, u, rig, -1, args, n, HN(t).nargs);
    } else {
      HolTm a  = hol_deref(h, args[j]);
      HolTm ha = HK(a) == HOL_LAM ? 0 : HN(a).head;
      if (ha != 0 && HK(ha) == HOL_SYM && ha != rig) {
        continue;
      }
      HolTy ty = HN(args[j]).ty;
      u32   k  = 0;
      while (ty != HN(s).ty && HARROW(ty)) {
        ty = h->type[ty].cod;
        k++;
      }
      if (ty != HN(s).ty) {
        continue;
      }
      b = hol_general(h, u, 0, j, args, n, k);
    }
    if (h->over) {
      return 0;
    }
    hol_u_bind(h, u, HN(HN(s).head).a, b);
    int more = hol_u_solve(h, u, wait, j == -2 ? depth : depth + 1);
    hol_u_undo(h, u, mark);
    u->nextv = next;
    u->ncell = cell;
    u->nctx  = nctx;
    if (!more) {
      return 0;
    }
  }
  return 1;
}

// Calls emit(arg) for each unifier found of s and t, the bindings in
// h->bind and the constraints left in u->left.
static void hol_unify(Hol *h, HolUnify *u, HolTm s, HolTm t, u32 nextv, HolEmit emit, void *arg) {
  u->ncell = u->nctx = 1;
  u->ntrail = 0;
  u->held   = u->nheld = 0;
  u->nextv  = nextv;
  u->nsol   = u->nleft = 0;
  u->emit   = emit;
  u->arg    = arg;
  hol_u_solve(h, u, hol_u_cell(h, u, s, t, 0, 0), 0);
  hol_u_undo(h, u, 0);
}

// 1 when two terms cannot unify for a rigid clash near the top.
static int hol_clash(Hol *h, HolTm s, HolTm t, int ext, int depth) {
  if (s == t || HK(s) == HOL_LAM || HK(t) == HOL_LAM) {
    return 0;
  }
  HolTm hs = HN(s).head;
  HolTm ht = HN(t).head;
  if (HK(hs) == HOL_VAR || HK(ht) == HOL_VAR || HK(hs) == HOL_LAM || HK(ht) == HOL_LAM) {
    return 0;
  }
  if (hs != ht || HN(s).nargs != HN(t).nargs) {
    return !(ext && depth > 0 && (HN(s).ty == h->o || HARROW(HN(s).ty)));
  }
  if (depth == 3) {
    return 0;
  }
  while (HK(s) == HOL_APP) {
    if (HN(HN(s).b).ty == HN(HN(t).b).ty && hol_clash(h, HN(s).b, HN(t).b, ext, depth + 1)) {
      return 1;
    }
    s = HN(s).a;
    t = HN(t).a;
  }
  return 0;
}
