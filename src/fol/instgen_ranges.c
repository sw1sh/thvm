// The constants each variable of a full grounding takes, by sort inference
// (Claessen and Sorensson, "New Techniques that Improve MACE-style Finite
// Model Finding", 2003).  Two argument places have one sort when a variable
// occurs in both, and a variable takes the constants that occur at the places
// of its sort alone, or any one constant where none does.
//
// The instances left out change nothing: map each constant that does not
// occur at a sort's places to one that does, and read an atom at the images.
// Every model of the instances made becomes one of all of them.  Under
// equality a constant joins the places it occurs at, and the two sides of an
// equation have one sort; a clause that equates a variable with something
// bounds the whole domain, and then no instance is left out.

static u32 ig_rep_find(u32 *rep, u32 x) {
  while (rep[x] != x) {
    rep[x] = rep[rep[x]];
    x = rep[x];
  }
  return x;
}

static void ig_rep_join(u32 *rep, u32 x, u32 y) {
  x = ig_rep_find(rep, x);
  y = ig_rep_find(rep, y);
  rep[(x > y) ? x : y] = (x > y) ? y : x;
}

static int ig_pair_cmp(const void *a, const void *b) {
  u64 x = *(const u64 *)a, y = *(const u64 *)b;
  return (x > y) - (x < y);
}

// A positive equation with a variable on a side.
static int ig_bounds_domain(const FolIg *g) {
  for (u32 t = 0; g->has_eq && t < g->ntm_in; t++) {
    const IgTmpl *tm = &g->tm[t];
    for (u32 i = 0; i < tm->nlits; i++) {
      const u32 *a = g->ta + tm->arg + g->tlo[tm->lo + i];
      if (g->tl[tm->lit + i] == IG_PEQ << 1 && ((a[0] | a[1]) & IG_VAR) != 0u) {
        return 1;
      }
    }
  }
  return 0;
}

// The sorts, where they leave an instance out: g->nsort stays 0 otherwise.
// 0 when memory runs out.
static int ig_ranges(FolIg *g) {
  u64 nplace = 0u, nvar = 0u;
  if (g->terms != NULL || ig_bounds_domain(g)) {
    return 1;
  }
  g->place = (u32 *)malloc(((size_t)g->npred + 1u) * sizeof(u32));
  if (g->place == NULL) {
    return 0;
  }
  for (u32 p = 0; p < g->npred; p++) {
    g->place[p] = (u32)nplace;
    nplace += p < 2u ? 0u : g->pred[p].arity;
  }
  for (u32 t = 0; t < g->ntm_in; t++) {
    g->tm[t].vs = (u32)nvar;
    nvar += g->tm[t].nvars;
  }
  // The nodes: places, constants, variables.
  u64  nn    = nplace + g->nconst + nvar;
  u32 *rep   = (nn < IG_NONE) ? (u32 *)malloc(((size_t)nn + 1u) * sizeof(u32)) : NULL;
  u32 *id    = (nn < IG_NONE) ? (u32 *)calloc((size_t)nn + 1u, sizeof(u32)) : NULL;
  u64 *pair  = (u64 *)malloc(((size_t)g->ta_n + (size_t)nn + 1u) * sizeof(u64));
  u32  np    = 0u, ns = 0u;
  int  ok    = rep != NULL && id != NULL && pair != NULL;
  for (u32 x = 0; ok && x < nn; x++) {
    rep[x] = x;
  }
  for (u32 pass = 0; ok && pass < 2u; pass++) {
    for (u32 t = 0; t < g->ntm_in; t++) {
      const IgTmpl *tm = &g->tm[t];
      for (u32 i = 0; i < tm->nlits; i++) {
        const u32 *a = g->ta + tm->arg + g->tlo[tm->lo + i];
        u32 p = g->tl[tm->lit + i] >> 1, first = 0u;
        for (u32 j = 0; j < g->pred[p].arity; j++) {
          u32 var  = a[j] & IG_VAR;
          u32 node = (u32)nplace + (var ? g->nconst + tm->vs + (a[j] & ~IG_VAR) : a[j]);
          u32 at   = p < 2u ? node : g->place[p] + j;
          if (pass == 0u) {
            if (var || g->has_eq) {
              ig_rep_join(rep, at, node);
            }
            if (p == IG_PEQ && j == 1u) {
              ig_rep_join(rep, first, node);
            }
            first = node;
          } else if (!var) {
            pair[np++] = (u64)ig_rep_find(rep, at) << 32 | a[j];
          }
        }
      }
    }
  }
  // A sort none of whose places holds a constant takes the first one.
  for (u32 k = 0; ok && k < np; k++) {
    id[pair[k] >> 32] = 1u;
  }
  for (u32 x = 0; ok && x < nn; x++) {
    u32 r = ig_rep_find(rep, x);
    if (!id[r] && (x < nplace || x >= nplace + g->nconst)) {
      id[r] = 1u;
      pair[np++] = (u64)r << 32 | g->dom[0];
    }
  }
  if (ok) {
    qsort(pair, np, sizeof *pair, ig_pair_cmp);
    g->range  = (u32 *)malloc(((size_t)np + 1u) * sizeof(u32));
    g->rangeo = (u32 *)malloc(((size_t)np + 2u) * sizeof(u32));
    g->vsort  = (u32 *)malloc(((size_t)nvar + 1u) * sizeof(u32));
    g->psort  = (u32 *)malloc(((size_t)nplace + 1u) * sizeof(u32));
    ok = g->range != NULL && g->rangeo != NULL && g->vsort != NULL && g->psort != NULL;
  }
  u32 n = 0u;
  for (u32 k = 0; ok && k < np; k++) {
    if (k > 0u && pair[k] == pair[k - 1u]) {
      continue;
    }
    if (k == 0u || pair[k] >> 32 != pair[k - 1u] >> 32) {
      g->rangeo[ns] = n;
      id[pair[k] >> 32] = ns++;
    }
    g->range[n++] = (u32)pair[k];
  }
  if (ok) {
    g->rangeo[ns] = n;
    for (u32 v = 0; v < nvar; v++) {
      g->vsort[v] = id[ig_rep_find(rep, (u32)nplace + g->nconst + v)];
    }
    for (u32 x = 0; x < nplace; x++) {
      g->psort[x] = id[ig_rep_find(rep, x)];
    }
    g->nsort = ns;
  }
  free(rep);
  free(id);
  free(pair);
  return ok;
}

// The constants variable v of template t takes, *n of them.
static const u32 *ig_range(const FolIg *g, u32 t, u32 v, u32 *n) {
  if (g->nsort == 0u || t >= g->ntm_in) {
    *n = g->ndom;
    return g->dom;
  }
  u32 s = g->vsort[g->tm[t].vs + v];
  *n = g->rangeo[s + 1u] - g->rangeo[s];
  return g->range + g->rangeo[s];
}
