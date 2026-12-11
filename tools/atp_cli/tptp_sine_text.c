// ===================================================================
// Premise selection on the TPTP text, for knowledge bases too large to read
// ===================================================================
//
// The clausifier gives each symbol an 18-bit term label and a solve
// allocates at most 1 GB, so OpenCyc's CSR002+4.ax (74 MB, 358k symbols)
// and CSR002+5.ax (477 MB) cannot be read whole.  Such a text is cut down
// before any formula is parsed, to records SInE selects
// (Shell/SineUtils.cpp): each record's symbols are read off its text in
// one pass, the records whose role is not one of Vampire's axiom roles
// (axiom, plain, definition; Parse/TPTP.cpp) seed the selection, and of
// the tolerances in TS_TOLERANCES and the depths the selection takes the
// largest that holds at most TP_SINE_TEXT_CAP records.  An include file
// of TP_HUGE_INCLUDE bytes or more is never copied into the problem text:
// tp_preprocess hands it over where it was read.  A selection that leaves
// a record out marks the solve (g_tp_text_pruned), and no Satisfiable or
// CounterSatisfiable claim stands then.

#define TP_HUGE_INCLUDE   ((size_t)64 << 20)
#define TP_SINE_TEXT_SYMS 150000u
#define TP_SINE_TEXT_CAP  30000u

static int g_tp_text_pruned = 0;

// One chunk of text: its records are scanned in place.  A chunk with
// `at` != SIZE_MAX is a deferred include body that belongs at offset
// `at` of chunk 0 (the problem text).
typedef struct {
  const char *s;
  size_t      at;
} TsChunk;

typedef struct {
  size_t lo, hi;
} TsRange;

typedef struct {
  u32 chunk;
  u32 start, end;   // the record's text, start .. end (its '.')
  u8  seed;         // not an axiom role: kept, seeds the selection
} TsRec;

// Symbols are told apart by a 64-bit hash of their spelling: a collision
// (about 1e-7 for a million symbols) only merges two symbols' triggers.
typedef struct {
  TsRec *rec;
  u32    nrec, caprec;
  u32   *off;       // nrec + 1 offsets into sym
  u32   *sym;
  u32    nsym, capsym;
  u64   *hkey;      // slot: hash, 0 empty
  u32   *hval;      // slot: symbol index
  u32    hcap, nsyms;
  u32   *stamp;     // per symbol: record index + 1 that last listed it
  u32    capstamp;
} TsScan;

static int ts_grow_table(TsScan *sc) {
  u32 cap = sc->hcap == 0u ? (1u << 16) : sc->hcap * 2u;
  u64 *hk = (u64 *)calloc(cap, sizeof(u64));
  u32 *hv = (u32 *)malloc((size_t)cap * sizeof(u32));
  if (hk == NULL || hv == NULL) {
    free(hk);
    free(hv);
    return 0;
  }
  for (u32 i = 0; i < sc->hcap; i++) {
    if (sc->hkey[i] == 0u) {
      continue;
    }
    u32 h = (u32)sc->hkey[i] & (cap - 1u);
    while (hk[h] != 0u) {
      h = (h + 1u) & (cap - 1u);
    }
    hk[h] = sc->hkey[i];
    hv[h] = sc->hval[i];
  }
  free(sc->hkey);
  free(sc->hval);
  sc->hkey = hk;
  sc->hval = hv;
  sc->hcap = cap;
  return 1;
}

// List the symbol of hash h in the current record, interned on first sight.
static int ts_note(TsScan *sc, u64 h) {
  h |= 1u;
  if (2u * (sc->nsyms + 1u) > sc->hcap && !ts_grow_table(sc)) {
    return 0;
  }
  u32 s = (u32)h & (sc->hcap - 1u);
  while (sc->hkey[s] != 0u && sc->hkey[s] != h) {
    s = (s + 1u) & (sc->hcap - 1u);
  }
  if (sc->hkey[s] == 0u) {
    sc->hkey[s] = h;
    sc->hval[s] = sc->nsyms++;
  }
  u32 id = sc->hval[s];
  if (id >= sc->capstamp) {
    u32 cap = sc->capstamp == 0u ? 65536u : sc->capstamp * 2u;
    u32 *st = (u32 *)realloc(sc->stamp, (size_t)cap * sizeof(u32));
    if (st == NULL) {
      return 0;
    }
    memset(st + sc->capstamp, 0, (size_t)(cap - sc->capstamp) * sizeof(u32));
    sc->stamp = st;
    sc->capstamp = cap;
  }
  if (sc->stamp[id] == sc->nrec + 1u) {
    return 1;
  }
  sc->stamp[id] = sc->nrec + 1u;
  if (sc->nsym >= sc->capsym) {
    u32 cap = sc->capsym == 0u ? 65536u : sc->capsym * 2u;
    u32 *ns = (u32 *)realloc(sc->sym, (size_t)cap * sizeof(u32));
    if (ns == NULL) {
      return 0;
    }
    sc->sym = ns;
    sc->capsym = cap;
  }
  sc->sym[sc->nsym++] = id;
  return 1;
}

#define TS_FNV0 1469598103934665603ull
#define TS_FNV(h, c) (((h) ^ (u8)(c)) * 1099511628211ull)

static int ts_word_char(char c) {
  return isalnum((unsigned char)c) || c == '_' || c == '$';
}

static int ts_role_is(const char *r, size_t n, const char *w) {
  return strlen(w) == n && memcmp(r, w, n) == 0;
}

// Scan the records of one chunk in one pass: kind(name, role, formula,
// annotations).  The symbols of a formula are its lower words, $-words
// but $true and $false, quoted atoms, distinct objects and numbers, and
// equality (= and !=, one symbol as Vampire counts it); variables and
// connectives are none.  A type record lists no symbols.  0 on OOM or at
// the wall, -1 on a record, quote or comment the text ends inside.
static int ts_scan_chunk(TsScan *sc, u32 chunk, const char *text) {
  const u64 eq = TS_FNV(TS_FNV0, '=');
  const char *p = text;
  for (u32 k = 0;; k++) {
    if ((k & 4095u) == 0u && cli_fe_late()) {
      return 0;
    }
    p = tp_skip_blank(p);
    if (*p == '\0') {
      return 1;
    }
    if (sc->nrec + 1u >= sc->caprec) {
      u32 cap = sc->caprec == 0u ? 65536u : sc->caprec * 2u;
      TsRec *nr = (TsRec *)realloc(sc->rec, (size_t)cap * sizeof(TsRec));
      if (nr != NULL) {
        sc->rec = nr;
      }
      u32 *no = (u32 *)realloc(sc->off, (size_t)(cap + 1u) * sizeof(u32));
      if (no != NULL) {
        sc->off = no;
      }
      if (nr == NULL || no == NULL) {
        return 0;
      }
      sc->caprec = cap;
    }
    TsRec *rec = &sc->rec[sc->nrec];
    rec->chunk = chunk;
    rec->start = (u32)(p - text);
    rec->seed = 1u;
    sc->off[sc->nrec] = sc->nsym;
    int depth = 0, field = 0, formula = 0;
    const char *role = NULL;
    for (;;) {
      char c = *p;
      if (c == '\0') {
        return -1;
      }
      if (c == '\'' || c == '"') {
        const char *q = tp_quote_end(p);
        if (q == NULL) {
          return -1;
        }
        if (formula) {
          const char *w = (c == '\'') ? p + 1 : p;
          const char *we = (c == '\'') ? q : q + 1;
          u64 h = TS_FNV0;
          for (const char *x = w; x < we; x++) {
            h = TS_FNV(h, *x);
          }
          if (we > w && !ts_note(sc, h)) {
            return 0;
          }
        }
        p = q + 1;
        continue;
      }
      if (c == '%') {
        while (*p != '\0' && *p != '\n') {
          p++;
        }
        continue;
      }
      if (c == '/' && p[1] == '*') {
        const char *q = strstr(p + 2, "*/");
        if (q == NULL) {
          return -1;
        }
        p = q + 2;
        continue;
      }
      if (c == '(' || c == '[') {
        depth++;
        p++;
        continue;
      }
      if (c == ')' || c == ']') {
        depth--;
        p++;
        continue;
      }
      if (c == ',' && depth == 1) {
        field++;
        if (field == 1) {
          role = p + 1;
        } else if (field == 2) {
          const char *r = role;
          const char *re = p;
          while (r < re && isspace((unsigned char)*r)) {
            r++;
          }
          while (re > r && isspace((unsigned char)re[-1])) {
            re--;
          }
          size_t rl = (size_t)(re - r);
          int axiom = ts_role_is(r, rl, "axiom") || ts_role_is(r, rl, "plain") ||
                      ts_role_is(r, rl, "definition");
          rec->seed = axiom ? 0u : 1u;
          formula = !ts_role_is(r, rl, "type");
        } else {
          formula = 0;
        }
        p++;
        continue;
      }
      if (c == '.' && depth == 0) {
        break;
      }
      if (!formula) {
        p++;
        continue;
      }
      if (c == '=') {
        if (p[1] == '>') {
          p += 2;
          continue;
        }
        if (!ts_note(sc, eq)) {
          return 0;
        }
        p++;
        continue;
      }
      if (c == '!' && p[1] == '=') {
        if (!ts_note(sc, eq)) {
          return 0;
        }
        p += 2;
        continue;
      }
      if (c == '<') {
        p += ((p[1] == '=' || p[1] == '~') && p[2] == '>') ? 3 : (p[1] == '=') ? 2 : 1;
        continue;
      }
      if (!ts_word_char(c)) {
        p++;
        continue;
      }
      const char *w = p;
      int num = isdigit((unsigned char)c);
      u64 h = TS_FNV0;
      while (ts_word_char(*p) || (num && *p == '.' && isdigit((unsigned char)p[1]))) {
        h = TS_FNV(h, *p);
        p++;
      }
      size_t n = (size_t)(p - w);
      if (isupper((unsigned char)*w) || *w == '_') {
        continue;
      }
      if ((n == 5u && memcmp(w, "$true", 5) == 0) || (n == 6u && memcmp(w, "$false", 6) == 0)) {
        continue;
      }
      if (!ts_note(sc, h)) {
        return 0;
      }
    }
    rec->end = (u32)(p - text);
    p++;
    sc->nrec++;
    sc->off[sc->nrec] = sc->nsym;
  }
}

static void ts_scan_free(TsScan *sc) {
  free(sc->rec);
  free(sc->off);
  free(sc->sym);
  free(sc->hkey);
  free(sc->hval);
  free(sc->stamp);
}

// The trigger relation of SInE (Shell/SineUtils.cpp, updateDefRelation)
// for every tolerance at once: a symbol s of generality gen[s] triggers
// record r under tolerance t when gen[s] <= (u32)(rarest[r] * t), rarest[r]
// the generality of r's least general symbol.  adj lists the records of
// each symbol.
typedef struct {
  u32 *gen, *rarest, *adj_off, *adj, *level, *queue, *seen;
} TsRel;

static void ts_rel_free(TsRel *g) {
  free(g->gen);
  free(g->rarest);
  free(g->adj_off);
  free(g->adj);
  free(g->level);
  free(g->queue);
  free(g->seen);
}

static int ts_rel_build(const TsScan *sc, TsRel *g) {
  u32 n = sc->nrec;
  g->gen = (u32 *)calloc((size_t)sc->nsyms + 1u, sizeof(u32));
  g->rarest = (u32 *)malloc(((size_t)n + 1u) * sizeof(u32));
  g->adj_off = (u32 *)calloc((size_t)sc->nsyms + 2u, sizeof(u32));
  g->adj = (u32 *)malloc(((size_t)sc->nsym + 1u) * sizeof(u32));
  g->level = (u32 *)malloc(((size_t)n + 1u) * sizeof(u32));
  g->queue = (u32 *)malloc(((size_t)n + 1u) * sizeof(u32));
  g->seen = (u32 *)calloc((size_t)sc->nsyms + 1u, sizeof(u32));
  if (g->gen == NULL || g->rarest == NULL || g->adj_off == NULL ||
      g->adj == NULL || g->level == NULL || g->queue == NULL || g->seen == NULL) {
    return 0;
  }
  for (u32 i = 0; i < sc->nsym; i++) {
    g->gen[sc->sym[i]]++;
  }
  for (u32 s = 0; s < sc->nsyms; s++) {
    g->adj_off[s + 1u] = g->adj_off[s] + g->gen[s];
  }
  for (u32 r = 0; r < n; r++) {
    u32 rarest = UINT32_MAX;
    for (u32 i = sc->off[r]; i < sc->off[r + 1u]; i++) {
      u32 s = sc->sym[i];
      g->adj[g->adj_off[s]++] = r;
      if (g->gen[s] < rarest) {
        rarest = g->gen[s];
      }
    }
    g->rarest[r] = rarest;
  }
  for (u32 s = sc->nsyms; s > 0u; s--) {
    g->adj_off[s] = g->adj_off[s - 1u];
  }
  g->adj_off[0] = 0u;
  return 1;
}

// SInE under tolerance tol from the seeds (and the records without
// symbols), level[] receiving each record's depth (UINT32_MAX unreached).
// It stops once more than `cap` records are reached; *depth_out receives
// the deepest level complete within the cap (0 when the seeds alone
// exceed it).  `pass` (1, 2, ...) stamps the symbols visited.  0 at the
// wall.
static int ts_levels(const TsScan *sc, TsRel *g, float tol, u32 cap, u32 pass,
                     u32 *depth_out) {
  u32 tail = 0;
  for (u32 r = 0; r < sc->nrec; r++) {
    g->level[r] = UINT32_MAX;
    if (sc->rec[r].seed || sc->off[r] == sc->off[r + 1u]) {
      g->level[r] = 0u;
      g->queue[tail++] = r;
    }
  }
  u32 head = 0, depth = 0;
  *depth_out = 0u;
  while (head < tail) {
    if ((head & 1023u) == 0u && cli_fe_late()) {
      return 0;
    }
    u32 r = g->queue[head++];
    if (g->level[r] > depth) {
      if (tail > cap) {
        return 1;
      }
      depth = g->level[r];
      *depth_out = depth;
    }
    for (u32 i = sc->off[r]; i < sc->off[r + 1u]; i++) {
      u32 s = sc->sym[i];
      if (g->seen[s] == pass) {
        continue;
      }
      g->seen[s] = pass;
      for (u32 k = g->adj_off[s]; k < g->adj_off[s + 1u]; k++) {
        u32 o = g->adj[k];
        if (g->level[o] == UINT32_MAX && g->gen[s] <= (u32)((float)g->rarest[o] * tol)) {
          g->level[o] = g->level[r] + 1u;
          g->queue[tail++] = o;
        }
      }
    }
  }
  if (tail <= cap) {
    *depth_out = UINT32_MAX;
  }
  return 1;
}

static const float TS_TOLERANCES[] = {1.0f, 1.5f, 2.0f, 3.0f, 5.0f};

// The selection: of the tolerances and depths, the one whose selection
// holds the most records within `cap` (the first tolerance's depth 1 when
// none fits).  NULL on OOM or at the wall.
static u8 *ts_select(const TsScan *sc, u32 cap) {
  TsRel g = {0};
  u8 *keep = (u8 *)malloc((size_t)sc->nrec + 1u);
  if (keep == NULL || !ts_rel_build(sc, &g)) {
    free(keep);
    ts_rel_free(&g);
    return NULL;
  }
  u32 ntol = (u32)(sizeof TS_TOLERANCES / sizeof TS_TOLERANCES[0]);
  u32 best_t = 0, best_depth = 1u, best_n = 0u;
  for (u32 t = 0; t < ntol; t++) {
    u32 depth;
    if (!ts_levels(sc, &g, TS_TOLERANCES[t], cap, t + 1u, &depth)) {
      free(keep);
      ts_rel_free(&g);
      return NULL;
    }
    u32 total = 0;
    for (u32 r = 0; r < sc->nrec; r++) {
      total += g.level[r] <= depth && g.level[r] != UINT32_MAX;
    }
    if (depth >= 1u && total > best_n) {
      best_n = total;
      best_t = t;
      best_depth = depth;
    }
  }
  u32 depth;
  if (!ts_levels(sc, &g, TS_TOLERANCES[best_t], best_n > 0u ? cap : UINT32_MAX, ntol + 1u,
                 &depth)) {
    free(keep);
    ts_rel_free(&g);
    return NULL;
  }
  for (u32 r = 0; r < sc->nrec; r++) {
    keep[r] = g.level[r] <= best_depth && g.level[r] != UINT32_MAX;
  }
  ts_rel_free(&g);
  return keep;
}

static void ts_put_record(TpBuf *buf, const char *s, const TsRec *x, int included,
                          TsRange *rng, u32 *nrng) {
  size_t lo = buf->n;
  tp_buf_put(buf, s + x->start, (size_t)(x->end - x->start + 1u));
  tp_buf_put(buf, "\n", 1);
  if (!included) {
    return;
  }
  if (*nrng > 0u && rng[*nrng - 1u].hi == lo) {
    rng[*nrng - 1u].hi = buf->n;
  } else {
    rng[(*nrng)++] = (TsRange){lo, buf->n};
  }
}

// Select the records of chunks[0..nchunk) (chunk 0 the problem text with
// its include ranges inc[0..ninc), the others deferred include bodies)
// when a deferred body exists or the text holds more than `max_syms`
// symbols.  On a selection, *out receives the new problem text (the
// selected records in order, each deferred body's at its offset of chunk
// 0) and *inc_out / *ninc_out its include ranges, and 1 is returned; 0
// leaves the text as it is; -1 is a failure (OOM, the wall), -2 a text
// without a record to select from (no conjecture, hypothesis or other
// non-axiom role), -3 a record, quote or comment that the text ends inside
// when a deferred include body is part of it; without one, malformed text
// is left to the parser.
static int tp_sine_text(const TsChunk *chunks, u32 nchunk, const TsRange *inc, u32 ninc,
                        u32 max_syms, u32 cap, char **out, TsRange **inc_out, u32 *ninc_out) {
  TsScan sc = {0};
  int rc = -1;
  u8 *keep = NULL;
  double t0 = cli_wall_now();
  // Malformed text is left to the parser, which says where it fails.
  for (u32 c = 0; c < nchunk; c++) {
    int ok = ts_scan_chunk(&sc, c, chunks[c].s);
    if (ok <= 0) {
      rc = ok == 0 ? -1 : nchunk == 1u ? 0 : -3;
      goto done;
    }
  }
  if (nchunk == 1u && sc.nsyms <= max_syms) {
    rc = 0;
    goto done;
  }
  u32 nseed = 0;
  for (u32 r = 0; r < sc.nrec; r++) {
    nseed += sc.rec[r].seed;
  }
  if (nseed == 0u) {
    rc = -2;
    goto done;
  }
  double t1 = cli_wall_now();
  keep = ts_select(&sc, cap);
  if (keep == NULL) {
    goto done;
  }
  double t2 = cli_wall_now();
  TpBuf buf = {0};
  tp_buf_put(&buf, "", 0);
  TsRange *rng = (TsRange *)malloc(((size_t)sc.nrec + 1u) * sizeof(TsRange));
  if (rng == NULL) {
    free(buf.s);
    goto done;
  }
  u32 nrng = 0, kept = 0, ic = 0, r0 = 0;
  // Chunk 0's records in order; a deferred body's selection goes where its
  // include stood, before the first record past that offset.
  for (u32 c = 1; c <= nchunk; c++) {
    size_t at = (c < nchunk) ? chunks[c].at : SIZE_MAX;
    for (; r0 < sc.nrec && sc.rec[r0].chunk == 0u && sc.rec[r0].start < at; r0++) {
      if (!keep[r0]) {
        continue;
      }
      const TsRec *x = &sc.rec[r0];
      while (ic < ninc && inc[ic].hi <= x->start) {
        ic++;
      }
      ts_put_record(&buf, chunks[0].s, x, ic < ninc && x->start >= inc[ic].lo, rng, &nrng);
      kept++;
    }
    if (c == nchunk) {
      break;
    }
    for (u32 r = 0; r < sc.nrec; r++) {
      if (sc.rec[r].chunk == c && keep[r]) {
        ts_put_record(&buf, chunks[c].s, &sc.rec[r], 1, rng, &nrng);
        kept++;
      }
    }
  }
  if (kept < sc.nrec) {
    g_tp_text_pruned = 1;
    g_cli_sine_applied = 1;
  }
  if (g_cli_verbose || getenv("THVM_TPTP_TRACE") != NULL) {
    fprintf(stderr, "TPTP text SInE: %u/%u record(s), %u symbol(s), scan %.3f s, select %.3f s\n",
            kept, sc.nrec, sc.nsyms, t1 - t0, t2 - t1);
  }
  tp_blank_comments(buf.s);
  *out = buf.s;
  *inc_out = rng;
  *ninc_out = nrng;
  rc = 1;
done:
  free(keep);
  ts_scan_free(&sc);
  return rc;
}
