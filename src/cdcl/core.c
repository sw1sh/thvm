// cdcl_core: the clauses an unsatisfiable answer without assumptions rests
// on, from the solver's log (CdclLog, src/cdcl/_.c). used[] is by clause
// id, zeroed, nid long; every clause reached is marked, so the marked
// problem clauses are an unsatisfiable core. 0 when the log was lost.

static int cdcl_core(const Cdcl *s, u8 *used) {
  const CdclLog *g = s->log;
  if (g == NULL || g->lost || g->empty == CDCL_NONE) {
    return 0;
  }
  u8  *root = (u8 *)calloc((size_t)s->nvars + 1u, 1u);
  u32 *todo = NULL;
  u32  n = 0u, cap = 0u;
  int  ok = root != NULL && cdcl_push_scratch(&todo, &n, &cap, g->empty);
  while (ok && n > 0u) {
    u32 x = todo[--n];
    if (x & CDCL_ROOT) {
      u32 v = x & ~CDCL_ROOT;
      if (root[v]) {
        continue;
      }
      root[v] = 1u;
      u32 c = s->reason[v];
      if (c == CDCL_NONE) {
        ok = g->unit[v] != CDCL_NONE && cdcl_push_scratch(&todo, &n, &cap, g->unit[v]);
        continue;
      }
      u32 k = cdcl_csize(s, c);
      const CdclLit *l = cdcl_clits(s, c);
      ok = cdcl_push_scratch(&todo, &n, &cap, l[k]);
      for (u32 i = 0; i < k && ok; i++) {
        ok = cdcl_push_scratch(&todo, &n, &cap, CDCL_ROOT | cdcl_var(l[i]));
      }
      continue;
    }
    if (used[x]) {
      continue;
    }
    used[x] = 1u;
    for (u32 i = (x > 0u) ? g->end[x - 1u] : 0u; i < g->end[x] && ok; i++) {
      u32 y = g->ante[i];
      if ((y & CDCL_ROOT) ? !root[y & ~CDCL_ROOT] : !used[y]) {
        ok = cdcl_push_scratch(&todo, &n, &cap, y);
      }
    }
  }
  free(todo);
  free(root);
  return ok;
}
