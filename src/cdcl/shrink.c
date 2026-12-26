// cdcl_shrink: of the learnt clause's literals of one level, those that a
// single assignment there implies give way to it (Fleury and Biere,
// "Efficient All-UIP Learned Clause Minimization", SAT 2021; Kissat's
// shrink.c). The reasons followed may bring in no literal of another level
// that the clause does not imply. Included from solve.c; not under chrono.

#define CDCL_BLOCK 4u                 // in seen[]: of the level at hand, implied by the literal sought

// The literal that stands for those of a level in s->rank[from..to), if there
// is one: CDCL_NONE otherwise. abstract is cdcl_redundant's.
static CdclLit cdcl_block_uip(Cdcl *s, u32 from, u32 to, u32 abstract) {
  u32 level = (u32)s->rank[from].rank, open = to - from, t = s->trail_lim[level];
  u32 cited = (s->log != NULL) ? s->log->n : 0u;
  int ok = 1;
  CdclLit uip = CDCL_NONE;
  s->block_n = 0u;
  for (u32 i = from; i < to && ok; i++) {
    s->seen[cdcl_var(s->rank[i].x)] |= CDCL_BLOCK;
    ok = cdcl_push_scratch(&s->block, &s->block_n, &s->block_cap, s->rank[i].x);
  }
  while (ok && uip == CDCL_NONE) {
    do {
      t--;
    } while (!(s->seen[cdcl_var(s->trail[t])] & CDCL_BLOCK));
    if (open == 1u) {
      uip = s->trail[t] ^ 1u;
      break;
    }
    u32 c = cdcl_reason(s, cdcl_var(s->trail[t]));
    if (c == CDCL_NONE) {
      break;
    }
    if (s->log != NULL) {
      cdcl_log_use(s, c);
    }
    u32 n = cdcl_csize(s, c), k = 1u;
    for (; k < n && ok; k++) {
      CdclLit l = cdcl_clits(s, c)[k];
      u32 v = cdcl_var(l);
      if (s->level[v] == 0u || (s->seen[v] & CDCL_BLOCK)) {
        continue;
      }
      if (s->level[v] == level) {
        s->seen[v] |= CDCL_BLOCK;
        ok = cdcl_push_scratch(&s->block, &s->block_n, &s->block_cap, l);
        open++;
      } else if (!(s->seen[v] & CDCL_SEEN) &&
                 (s->reason[v] == CDCL_NONE || !(cdcl_abstract_level(s, v) & abstract) ||
                  !cdcl_redundant(s, l, abstract))) {
        break;
      }
    }
    if (k < n) {
      break;
    }
    open--;
  }
  s->oom |= !ok;
  for (u32 i = 0; i < s->block_n; i++) {
    u32 v = cdcl_var(s->block[i]);
    s->seen[v] &= (u8)~CDCL_BLOCK;
    if (uip != CDCL_NONE && !(s->seen[v] & CDCL_SEEN)) {
      s->seen[v] |= CDCL_SEEN;
      s->oom |= !cdcl_push_scratch(&s->toclear, &s->toclear_n, &s->toclear_cap, s->block[i]);
    }
  }
  if (uip == CDCL_NONE) {
    if (s->log != NULL) {
      cdcl_log_cut(s->log, cited);
    }
    return CDCL_NONE;
  }
  s->oom |= !cdcl_mark_ana(s, cdcl_var(uip));
  return uip;
}

// Shorten learnt[] past its first literal, minimized before. 0 without memory.
static int cdcl_shrink(Cdcl *s, u32 abstract) {
  u32 n = s->learnt_n - 1u, m = 1u;
  if (n < 2u || cdcl_lbd(s, s->learnt + 1, n, n) == n) {
    return 1;
  }
  if (!cdcl_grow((void **)&s->rank, &s->rank_cap, n, sizeof(CdclRank))) {
    return 0;
  }
  for (u32 i = 0; i < n; i++) {
    s->rank[i] = (CdclRank){ s->level[cdcl_var(s->learnt[i + 1u])], s->learnt[i + 1u] };
  }
  qsort(s->rank, n, sizeof(CdclRank), cdcl_rank_cmp);
  for (u32 i = 0, j; i < n && !s->oom; i = j) {
    for (j = i + 1u; j < n && s->rank[j].rank == s->rank[i].rank; j++) {
    }
    CdclLit uip = (j - i > 1u) ? cdcl_block_uip(s, i, j, abstract) : CDCL_NONE;
    if (uip != CDCL_NONE) {
      s->learnt[m++] = uip;
      s->shrunk += j - i - 1u;
      continue;
    }
    for (; i < j; i++) {
      s->learnt[m++] = s->rank[i].x;
    }
  }
  s->learnt_n = m;
  return !s->oom;
}
