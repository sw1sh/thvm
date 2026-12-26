// Knuth-Bendix ordering on the applicative form of normal terms: every
// symbol, variable and binder weighs one. Beta reduction can turn a
// comparison around under a substitution for an applied variable, so users
// compare the instance again. With cfg->fluid at 2 an applied variable stands
// for any term: only a side that holds it too can be the larger one.

enum { HOL_LT = -1, HOL_SAME = 0, HOL_GT = 1, HOL_NC = 2 };

static void hol_balance(Hol *h, HolTm t, int d) {
  while (HN(t).nv != 0) {
    if (HK(t) == HOL_VAR) {
      h->bal[HN(t).a] += d;
      return;
    }
    if (HK(t) == HOL_APP) {
      hol_balance(h, HN(t).b, d);
    }
    t = HN(t).a;
  }
}

static int hol_lex(Hol *h, HolTm s, HolTm t) {
  if (s == t) {
    return HOL_SAME;
  }
  u32 ws = HN(s).weight;
  u32 wt = HN(t).weight;
  if (ws != wt) {
    return ws > wt ? HOL_GT : HOL_LT;
  }
  if (HK(s) == HOL_LAM && HK(t) == HOL_LAM) {
    return hol_lex(h, HN(s).a, HN(t).a);
  }
  HolTm hs = HN(s).head;
  HolTm ht = HN(t).head;
  if (hs != ht) {
    if (HK(hs) == HOL_VAR || HK(ht) == HOL_VAR) {
      return HOL_NC;
    }
    if (HK(hs) != HK(ht)) {
      return HK(hs) > HK(ht) ? HOL_GT : HOL_LT;
    }
    if (HK(hs) == HOL_SYM) {
      return HSYM(hs).prec > HSYM(ht).prec ? HOL_GT : HOL_LT;
    }
    if (HK(hs) == HOL_BV) {
      return HN(hs).a > HN(ht).a ? HOL_GT : HOL_LT;
    }
    return HOL_NC;
  }
  if (HN(s).nargs != HN(t).nargs) {
    return HN(s).nargs > HN(t).nargs ? HOL_GT : HOL_LT;
  }
  HolTm a[HOL_MAX_ARGS];
  HolTm b[HOL_MAX_ARGS];
  u32   n = hol_args(h, s, a);
  hol_args(h, t, b);
  for (u32 i = 0; i < n; i++) {
    if (a[i] != b[i]) {
      return hol_lex(h, a[i], b[i]);
    }
  }
  return HOL_NC;
}

static int hol_holds(Hol *h, HolTm s, HolTm t) {
  for (; s != t; s = HN(s).a) {
    if (HN(s).nv == 0 || (HK(s) != HOL_APP && HK(s) != HOL_LAM)) {
      return 0;
    }
    if (HK(s) == HOL_APP && hol_holds(h, HN(s).b, t)) {
      return 1;
    }
  }
  return 1;
}

// 1 when s holds every applied variable of t.
static int hol_covers(Hol *h, HolTm s, HolTm t) {
  for (; HN(t).nv != 0 && (HK(t) == HOL_APP || HK(t) == HOL_LAM); t = HN(t).a) {
    if (HK(t) == HOL_APP && HK(HN(t).head) == HOL_VAR) {
      return hol_holds(h, s, t);
    }
    if (HK(t) == HOL_APP && !hol_covers(h, s, HN(t).b)) {
      return 0;
    }
  }
  return 1;
}

static int hol_cmp(Hol *h, HolTm s, HolTm t) {
  if (s == t) {
    return HOL_SAME;
  }
  int gt = 1;
  int lt = 1;
  if (HN(s).nv != 0 || HN(t).nv != 0) {
    HolTm vars[256];
    u32   n = 0;
    int   over = h->over;
    hol_vars(h, s, vars, &n, 256);
    hol_vars(h, t, vars, &n, 256);
    if (h->over && !over) {
      h->over = 0;
      return HOL_NC;
    }
    for (u32 i = 0; i < n; i++) {
      h->bal[HN(vars[i]).a] = 0;
    }
    hol_balance(h, s, 1);
    hol_balance(h, t, -1);
    for (u32 i = 0; i < n; i++) {
      int b = h->bal[HN(vars[i]).a];
      gt &= b >= 0;
      lt &= b <= 0;
    }
  }
  int r = hol_lex(h, s, t);
  if (h->cfg != NULL && h->cfg->fluid > 1) {
    gt = gt && hol_covers(h, s, t);
    lt = lt && hol_covers(h, t, s);
  }
  return r == HOL_GT ? (gt ? HOL_GT : HOL_NC) : r == HOL_LT ? (lt ? HOL_LT : HOL_NC) : r;
}
