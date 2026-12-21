// lemma_share.c - the lemma exchange between the worker processes of a parallel portfolio
// (tptp_inproc --cores): one log in shared memory, mapped by the parent before it forks, to
// which every lane appends the unit equations that rewrote the most of its clauses and from
// which a starting lane takes the others' most used (the teamwork of Denzinger and Fuchs's
// distributed completion).  An entry is text over the problem's own symbol names, so each lane
// reads it into its own signature.
//
// With proofs on, an entry also carries the steps of the lemma's derivation that its producer
// has not logged before, renamed into the producer's namespace lm<process>x<lane>_.  A lane
// cites an imported lemma by that name, and a proof that cites one is preceded by the logged
// steps it needs, followed across producers.

#include <stdatomic.h>
#if !defined(_WIN32)
#include <sys/mman.h>
#endif

#define LEMMA_SEEN (1u << 20)

typedef struct {
  _Atomic u64 tail;              // bytes of data handed out
  u64         cap;               // bytes of data
  _Atomic u64 seen[LEMMA_SEEN];  // hashes of the published texts, 0 empty
  char        data[];
} LemmaLog;

// One entry: this header, then the equation, its name in proofs and its new derivation steps,
// each NUL-ended.  len is stored last, with release order: a reader that sees it sees the rest.
typedef struct {
  _Atomic u32 len;   // bytes of the whole entry, a multiple of 8; 0 while it is written
  u32         producer;
  u32         weight;
  u32         text_len;
  u32         name_len;
  u32         score;     // the producer's rewrites with it when published by use, else 0
} LemmaEntry;

static LemmaLog *g_lemma_log      = NULL;
static u32       g_lemma_producer = 0u;

// The log, shared with every process forked after this call; 0 if it cannot be mapped.
static int lemma_share_open(u64 bytes) {
#if defined(_WIN32)
  (void)bytes;
  return 0;
#else
  size_t total = sizeof(LemmaLog) + (size_t)bytes;
  void  *m     = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED) {
    return 0;
  }
  g_lemma_log      = (LemmaLog *)m;
  g_lemma_log->cap = bytes;
  return 1;
#endif
}

static void lemma_share_close(void) {
#if !defined(_WIN32)
  if (g_lemma_log != NULL) {
    munmap(g_lemma_log, sizeof(LemmaLog) + (size_t)g_lemma_log->cap);
  }
#endif
  g_lemma_log = NULL;
}

static u64 lemma_hash(const char *s, size_t n) {
  u64 h = 1469598103934665603ull;
  for (size_t i = 0; i < n; i++) {
    h = (h ^ (u8)s[i]) * 1099511628211ull;
  }
  return h != 0u ? h : 1u;
}

// 1 the first time the text is offered, by any process.
static int lemma_share_claim(const char *text) {
  u64 h = lemma_hash(text, strlen(text));
  for (u32 i = (u32)h & (LEMMA_SEEN - 1u), n = 0u; n < LEMMA_SEEN; i = (i + 1u) & (LEMMA_SEEN - 1u), n++) {
    u64 cur = atomic_load_explicit(&g_lemma_log->seen[i], memory_order_relaxed);
    if (cur == h) {
      return 0;
    }
    if (cur == 0u) {
      u64 expect = 0u;
      if (atomic_compare_exchange_strong(&g_lemma_log->seen[i], &expect, h)) {
        return 1;
      }
      if (expect == h) {
        return 0;
      }
    }
  }
  return 0;
}

// Appends a claimed lemma; 1 if it fit.
static int lemma_share_publish(const char *text, const char *name, const char *steps, u32 weight,
                               u32 score) {
  size_t tl  = strlen(text) + 1u;
  size_t nl  = strlen(name) + 1u;
  size_t sl  = strlen(steps) + 1u;
  u64    len = (sizeof(LemmaEntry) + tl + nl + sl + 7u) & ~(u64)7u;
  if (len > UINT32_MAX) {
    return 0;
  }
  u64 at = atomic_fetch_add_explicit(&g_lemma_log->tail, len, memory_order_relaxed);
  if (at + len > g_lemma_log->cap) {
    return 0;
  }
  LemmaEntry *e = (LemmaEntry *)(g_lemma_log->data + at);
  char       *b = (char *)(e + 1);
  e->producer   = g_lemma_producer;
  e->weight     = weight;
  e->score      = score;
  e->text_len   = (u32)tl;
  e->name_len   = (u32)nl;
  memcpy(b, text, tl);
  memcpy(b + tl, name, nl);
  memcpy(b + tl + nl, steps, sl);
  atomic_store_explicit(&e->len, (u32)len, memory_order_release);
  return 1;
}

// The entry at *cursor if it is complete, advancing *cursor past it; NULL at the end.
static const LemmaEntry *lemma_share_next(u64 *cursor) {
  u64 tail = atomic_load_explicit(&g_lemma_log->tail, memory_order_relaxed);
  if (tail > g_lemma_log->cap) {
    tail = g_lemma_log->cap;
  }
  if (*cursor + sizeof(LemmaEntry) > tail) {
    return NULL;
  }
  LemmaEntry *e   = (LemmaEntry *)(g_lemma_log->data + *cursor);
  u32         len = atomic_load_explicit(&e->len, memory_order_acquire);
  if (len == 0u) {
    return NULL;
  }
  *cursor += len;
  return e;
}

static const char *lemma_entry_text(const LemmaEntry *e) { return (const char *)(e + 1); }
static const char *lemma_entry_name(const LemmaEntry *e) { return lemma_entry_text(e) + e->text_len; }
static const char *lemma_entry_steps(const LemmaEntry *e) {
  return lemma_entry_name(e) + e->name_len;
}

// Frees an open_memstream buffer, which libc allocated whatever malloc means here.
static void lemma_stream_free(char *p) {
#ifdef THVM_TPTP_EMBEDDED
  embedded_free_stream_buffer(p);
#else
  free(p);
#endif
}

// --- TSTP records, as the proof printer writes them: one per line -------------------------

// The end of the argument starting at p: a ',' or a closing bracket at depth 0, or the line end.
static const char *lemma_arg_end(const char *p) {
  int d = 0;
  for (; *p != '\0' && *p != '\n'; p++) {
    char ch = *p;
    if (ch == '\'' || ch == '"') {
      for (p++; *p != '\0' && *p != '\n' && *p != ch; p++) {
        if (*p == '\\' && p[1] != '\0') {
          p++;
        }
      }
      if (*p != ch) {
        return p;
      }
    } else if (ch == '(' || ch == '[') {
      d++;
    } else if (ch == ')' || ch == ']') {
      if (d == 0) {
        return p;
      }
      d--;
    } else if (ch == ',' && d == 0) {
      return p;
    }
  }
  return p;
}

// The name of the record on this line and the list of parents its inference cites (empty
// when it cites none); 0 when the line is no record.
typedef struct {
  const char *name, *name_end, *par, *par_end;
} LemmaRec;

static int lemma_rec_parse(const char *line, LemmaRec *r) {
  const char *p = line;
  while (*p != '\0' && *p != '\n' && *p != '(') {
    p++;
  }
  if (*p != '(') {
    return 0;
  }
  r->name     = p + 1;
  r->name_end = lemma_arg_end(r->name);
  r->par = r->par_end = NULL;
  if (*r->name_end != ',') {
    return 0;
  }
  const char *q = lemma_arg_end(r->name_end + 1);  // the role
  if (*q != ',') {
    return 0;
  }
  q = lemma_arg_end(q + 1);  // the formula
  if (*q != ',') {
    return 0;
  }
  for (q++; *q == ' '; q++) {
  }
  if (strncmp(q, "inference(", 10) != 0) {
    return 1;
  }
  const char *a = lemma_arg_end(q + 10);  // the rule
  if (*a == ',') {
    a = lemma_arg_end(a + 1);  // the status and new symbols
  }
  if (*a != ',') {
    return 1;
  }
  for (a++; *a == ' '; a++) {
  }
  if (*a == '[') {
    r->par     = a + 1;
    r->par_end = lemma_arg_end(a + 1);
    while (*r->par_end == ',') {
      r->par_end = lemma_arg_end(r->par_end + 1);
    }
  }
  return 1;
}

static int lemma_is_ident(const char *s, size_t n) {
  if (n == 0u) {
    return 0;
  }
  for (size_t i = 0; i < n; i++) {
    if (!isalnum((unsigned char)s[i]) && s[i] != '_') {
      return 0;
    }
  }
  return 1;
}

// A name some producer's namespace already holds.
static int lemma_is_global(const char *s, size_t n) {
  return n > 2u && s[0] == 'l' && s[1] == 'm' && isdigit((unsigned char)s[2]);
}

// The next parent name in [*p, end), trimmed; 0 when none is left.
static int lemma_next_parent(const char **p, const char *end, const char **s, size_t *n) {
  while (*p < end) {
    const char *a = *p;
    const char *b = lemma_arg_end(a);
    if (b > end) {
      b = end;
    }
    *p = (b < end) ? b + 1 : end;
    while (a < b && *a == ' ') {
      a++;
    }
    const char *z = b;
    while (z > a && z[-1] == ' ') {
      z--;
    }
    if (lemma_is_ident(a, (size_t)(z - a))) {
      *s = a;
      *n = (size_t)(z - a);
      return 1;
    }
  }
  return 0;
}

// Copies [p, end) with every symbol Vampire's preprocessing introduced prefixed by pfx: the
// symbol is the lane's own, defined in its logged steps.
static void lemma_rename_syms(FILE *ms, const char *p, const char *end, const char *pfx) {
  while (p < end) {
    if (*p == '\'' || *p == '"') {
      const char *q = p + 1;
      while (q < end && *q != *p) {
        q += (*q == '\\' && q + 1 < end) ? 2 : 1;
      }
      q = (q < end) ? q + 1 : end;
      fwrite(p, 1, (size_t)(q - p), ms);
      p = q;
      continue;
    }
    if (!isalpha((unsigned char)*p)) {
      fputc(*p++, ms);
      continue;
    }
    const char *q = p;
    while (q < end && (isalnum((unsigned char)*q) || *q == '_')) {
      q++;
    }
    if (islower((unsigned char)*p)) {
      u32 lab = pc_lookup_n(p, (size_t)(q - p));
      if (lab != PC_NOT_FOUND && pc_vpp_introduced(lab)) {
        fputs(pfx, ms);
      }
    }
    fwrite(p, 1, (size_t)(q - p), ms);
    p = q;
  }
}

// The records of text with each record name and cited parent prefixed by pfx, but for the
// names of other namespaces; NULL on a line that is no record.
static char *lemma_rename(const char *text, const char *pfx) {
  char  *buf = NULL;
  size_t len = 0;
  FILE  *ms  = open_memstream(&buf, &len);
  if (ms == NULL) {
    return NULL;
  }
  int ok = 1;
  for (const char *line = text; ok && *line != '\0';) {
    const char *eol = strchr(line, '\n');
    if (eol == NULL) {
      eol = line + strlen(line);
    }
    LemmaRec r;
    if (!lemma_rec_parse(line, &r)) {
      ok = 0;
      break;
    }
    fwrite(line, 1, (size_t)(r.name - line), ms);
    if (!lemma_is_global(r.name, (size_t)(r.name_end - r.name))) {
      fputs(pfx, ms);
    }
    const char *at = r.name;
    if (r.par != NULL) {
      lemma_rename_syms(ms, at, r.par, pfx);
      at = r.par;
      const char *p = r.par, *s;
      size_t      n;
      while (lemma_next_parent(&p, r.par_end, &s, &n)) {
        fwrite(at, 1, (size_t)(s - at), ms);
        if (!lemma_is_global(s, n)) {
          fputs(pfx, ms);
        }
        fwrite(s, 1, n, ms);
        at = s + n;
      }
    }
    lemma_rename_syms(ms, at, eol, pfx);
    fputc('\n', ms);
    line = (*eol == '\n') ? eol + 1 : eol;
  }
  fclose(ms);
  if (!ok) {
    lemma_stream_free(buf);
    return NULL;
  }
  return buf;
}

// --- the lane side, for the clausal engine (src/fol/sat.c) --------------------------------
// A lane publishes each positive unit equation it activates with no assumptions over the
// problem's own symbols, and between steps adds as input clauses the others' lemmas up to
// g_lemma_maxw symbols.  Every lane's clause set extends the problem conservatively
// (definitions, Skolem functions, dropped clauses), so a lemma the problem entails keeps a
// refutation and a saturation sound in any lane.

static int  prepass_emit_logged(FILE *out, CnfState *s, u32 id, u8 *done, const int *id2cnf,
                                int map_cap, u8 *def_done);
static void prepass_lemma_vpp(const Vpp *v, FolClause **cls, int ncl, const int *id2unit,
                              int cap);
static void prepass_lemma_vpp_drop(void);
static int  prepass_lemma_vpp_input(u32 id);
static const char *prepass_name(const CnfState *s, u32 id, const int *id2cnf, int map_cap,
                                char *buf, size_t cap);
static void prov_reset_emitted(void);

static int        g_lemma_orig_nsyms = 0;     // symbols the problem's own records name
static CnfState  *g_lemma_s          = NULL;  // the lane sharing now
static CnfState  *g_lemma_owner      = NULL;  // the lane the per-clause arrays describe
static const int *g_lemma_id2cnf     = NULL;  // its proof map
static int        g_lemma_id2cap     = 0;
static char     **g_lemma_name       = NULL;  // per clause id: an imported lemma's name
static u8        *g_lemma_state      = NULL;  // per clause id: 1 derivation loggable, 2 not
static u8        *g_lemma_done       = NULL;  // per clause id: its step is in the log
static u32        g_lemma_cap        = 0u;
static u32       *g_lemma_cited      = NULL;  // imported lemmas the proof being printed cites
static u32        g_lemma_ncited     = 0u;
static u32        g_lemma_cited_cap  = 0u;
static u8         g_lemma_logging    = 0u;    // printing steps for the log, not a proof
static u8         g_lemma_broken     = 0u;    // a step print failed: the log may miss steps
static u64        g_lemma_cursor     = 0u;
static u32        g_lemma_maxw       = 0u;
static const LemmaEntry **g_lemma_pend = NULL;  // read, not yet imported
static u32        g_lemma_npend      = 0u;
static u32        g_lemma_pend_cap   = 0u;
static u32        g_lemma_every      = 0u;    // steps between imports
static u32        g_lemma_k          = 0u;    // lemmas per import, the lightest pending
static u32        g_lemma_next_step  = 0u;
static u32        g_lemma_lane       = 0u;    // lanes begun in this process
static char       g_lemma_pfx[32];
static u32        g_lemma_n_in       = 0u;    // lemmas this lane read, and published
static u32        g_lemma_n_out      = 0u;
static u32        g_lemma_n_given    = 0u;    // imported lemmas the lane gave
static double     g_lemma_sec        = 0.0;   // seconds the lane spent publishing and importing
static u32        g_lemma_start      = 0u;    // > 0: import that many once, as the lane starts
static u8         g_lemma_started    = 0u;
static u32       *g_lemma_uses       = NULL;  // per clause: the clauses it rewrote
static u32       *g_lemma_cand       = NULL;  // activated lemmas not published yet
static u32        g_lemma_ncand      = 0u;
static u32        g_lemma_cand_cap   = 0u;
static u32       *g_lemma_imp        = NULL;  // the imported ids
static u32        g_lemma_nimp       = 0u;
static u32        g_lemma_imp_cap    = 0u;

static int lemma_grow(u32 n) {
  if (n <= g_lemma_cap) {
    return 1;
  }
  u32 cap = g_lemma_cap != 0u ? g_lemma_cap : 1024u;
  while (cap < n) {
    cap *= 2u;
  }
  char **nm = (char **)realloc(g_lemma_name, cap * sizeof *nm);
  if (nm == NULL) {
    return 0;
  }
  g_lemma_name = nm;
  u8 *st = (u8 *)realloc(g_lemma_state, cap);
  if (st == NULL) {
    return 0;
  }
  g_lemma_state = st;
  u8 *dn = (u8 *)realloc(g_lemma_done, cap);
  if (dn == NULL) {
    return 0;
  }
  g_lemma_done = dn;
  u32 *us = (u32 *)realloc(g_lemma_uses, cap * sizeof *us);
  if (us == NULL) {
    return 0;
  }
  g_lemma_uses = us;
  memset(us + g_lemma_cap, 0, (cap - g_lemma_cap) * sizeof *us);
  memset(nm + g_lemma_cap, 0, (cap - g_lemma_cap) * sizeof *nm);
  memset(st + g_lemma_cap, 0, cap - g_lemma_cap);
  memset(dn + g_lemma_cap, 0, cap - g_lemma_cap);
  g_lemma_cap = cap;
  return 1;
}

// Drops the per-clause arrays: a new lane starts.
static void lemma_share_forget(void) {
  for (u32 i = 0u; i < g_lemma_cap; i++) {
    free(g_lemma_name[i]);
  }
  free(g_lemma_name);
  free(g_lemma_state);
  free(g_lemma_done);
  free(g_lemma_uses);
  g_lemma_uses   = NULL;
  g_lemma_ncand  = 0u;
  g_lemma_name   = NULL;
  g_lemma_state  = NULL;
  g_lemma_done   = NULL;
  g_lemma_cap    = 0u;
  g_lemma_owner  = NULL;
  g_lemma_s      = NULL;
  g_lemma_ncited = 0u;
  prepass_lemma_vpp(NULL, NULL, 0, NULL, 0);
}

// Forgets the per-clause arrays without freeing them: the solve's allocations were released
// at once (embedded_alloc_reset).
static void lemma_share_drop(void) {
  g_lemma_name      = NULL;
  g_lemma_state     = NULL;
  g_lemma_done      = NULL;
  g_lemma_cap       = 0u;
  g_lemma_cited     = NULL;
  g_lemma_cited_cap = 0u;
  g_lemma_ncited    = 0u;
  g_lemma_pend      = NULL;
  g_lemma_pend_cap  = 0u;
  g_lemma_npend     = 0u;
  g_lemma_imp       = NULL;
  g_lemma_imp_cap   = 0u;
  g_lemma_uses      = NULL;
  g_lemma_cand      = NULL;
  g_lemma_cand_cap  = 0u;
  g_lemma_ncand     = 0u;
  g_lemma_nimp      = 0u;
  g_lemma_owner     = NULL;
  g_lemma_s         = NULL;
  prepass_lemma_vpp_drop();
}

// The name a proof gives clause id of s when the lane imported it; NULL otherwise.
static const char *lemma_name_of(const CnfState *s, u32 id) {
  return (s == g_lemma_owner && id < g_lemma_cap) ? g_lemma_name[id] : NULL;
}

// The proof printer reached imported clause id.
static void lemma_share_cite(u32 id) {
  if (g_lemma_logging) {
    return;
  }
  if (g_lemma_ncited >= g_lemma_cited_cap) {
    u32  cap = g_lemma_cited_cap != 0u ? 2u * g_lemma_cited_cap : 64u;
    u32 *c   = (u32 *)realloc(g_lemma_cited, cap * sizeof *c);
    if (c == NULL) {
      return;
    }
    g_lemma_cited     = c;
    g_lemma_cited_cap = cap;
  }
  g_lemma_cited[g_lemma_ncited++] = id;
}

static u8 lemma_orig_lab(u32 lab) {
  int ix = pc_ix_of(lab);
  return ix >= 0 && ix < g_lemma_orig_nsyms && !pc_vpp_introduced(lab);
}

// 1 when every symbol of t is one of the problem's own and the size stays in bounds.
static u8 lemma_term_ok(Term t, u32 *w) {
  if (++*w > g_lemma_maxw) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    return 1;
  }
  if (term_tag(t) != TAG_CTR || !lemma_orig_lab(term_ext(t))) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (!lemma_term_ok(term_ctr_at(t, i), w)) {
      return 0;
    }
  }
  return 1;
}

// The symbols a logged step may hold: the problem's own and those Vampire's preprocessing
// introduced in this lane, which the log renames into the lane's namespace.
static u8 lemma_step_lab(u32 lab) {
  return lab == PC_LAB_EQ || lemma_orig_lab(lab) || (pc_ix_of(lab) >= 0 && pc_vpp_introduced(lab));
}

static u8 lemma_syms_ok(Term t, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    return 1;
  }
  if (depth > 4096u || term_tag(t) != TAG_CTR || !lemma_step_lab(term_ext(t))) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0u; i < n; i++) {
    if (!lemma_syms_ok(term_ctr_at(t, i), depth + 1u)) {
      return 0;
    }
  }
  return 1;
}

static u8 lemma_clause_ok(const FolClause *c) {
  if (c == NULL) {
    return 0;
  }
  for (u32 i = 0u; i < c->n_lits; i++) {
    if (!lemma_syms_ok(c->lits[i].atom, 0u)) {
      return 0;
    }
  }
  return 1;
}

// 1 when every clause of id's derivation is over the problem's own symbols with no
// assumptions, from problem clauses and imported lemmas: steps any proof can take over.
static u8 lemma_deriv_ok(CnfState *s, u32 id, u32 depth) {
  if (id == FOL_NO_PARENT || id >= s->n || g_lemma_name[id] != NULL) {
    return 1;
  }
  if (g_lemma_state[id] != 0u) {
    return g_lemma_state[id] == 1u;
  }
  if (depth > 400u) {
    return 0;
  }
  const FolTrace  *t  = &s->trace[id];
  const FolClause *c  = cnf_clause_at(s, id);
  u8               ok = s->cassume[id] == 0u && lemma_clause_ok(c);
  if (ok && t->rule == FOL_INF_INPUT) {
    int k = (g_lemma_id2cnf != NULL && (int)id < g_lemma_id2cap) ? g_lemma_id2cnf[id] : -2;
    ok    = k >= 0 || (k == -1 && prepass_lemma_vpp_input(id));
  } else if (ok) {
    ok = t->rule != FOL_INF_SPLIT && t->rule != FOL_INF_AVATAR_NEG && t->rule != FOL_INF_FDEF &&
         lemma_deriv_ok(s, t->parent_a, depth + 1u) && lemma_deriv_ok(s, t->parent_b, depth + 1u);
    const CnfGsRow *gs = ok ? cnf_gs_proof(s, id) : NULL;
    if (ok && t->rule == FOL_INF_GS && gs == NULL) {
      ok = 0;
    }
    for (u32 j = 0u; ok && gs != NULL && j < gs->nparents; j++) {
      ok = lemma_deriv_ok(s, gs->parents[j], depth + 1u);
    }
    const CnfFdRec *fd = ok ? cnf_fdrec_at(s, id) : NULL;
    if (fd != NULL && fd->n > 0u && fd->pre != NULL) {
      ok = lemma_clause_ok(fd->pre);
      for (u32 k = 0u; ok && k < fd->n; k++) {
        ok = lemma_deriv_ok(s, fd->rule[k], depth + 1u) &&
             (k + 1u == fd->n || lemma_clause_ok(fd->mid[k]));
      }
    }
  }
  g_lemma_state[id] = ok ? 1u : 2u;
  return ok;
}

// The steps of id's derivation not yet in the log, renamed into this lane's namespace.
static char *lemma_steps(CnfState *s, u32 id) {
  char  *buf      = NULL;
  size_t len      = 0;
  FILE  *ms       = open_memstream(&buf, &len);
  u8    *def_done = (u8 *)calloc((size_t)s->n_guards + 1u, 1u);
  int    ok       = ms != NULL && def_done != NULL;
  if (ok) {
    g_lemma_logging = 1u;
    prov_reset_emitted();
    ok = prepass_emit_logged(ms, s, id, g_lemma_done, g_lemma_id2cnf, g_lemma_id2cap, def_done);
    prov_reset_emitted();
    g_lemma_logging = 0u;
  }
  if (ms != NULL) {
    fclose(ms);
  }
  free(def_done);
  char *out = ok ? lemma_rename(buf != NULL ? buf : "", g_lemma_pfx) : NULL;
  if (out == NULL) {
    g_lemma_broken = 1u;
  }
  lemma_stream_free(buf);
  return out;
}

static void lemma_publish_at(CnfState *s, u32 id, u32 w, u32 score);

static double lemma_now(void) {
  struct timespec t;
  timespec_get(&t, TIME_UTC);
  return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

// Publishes active lemma id of weight w unless another lane did, with its new steps.
static void lemma_publish(CnfState *s, u32 id, u32 w, u32 score) {
  double t0 = lemma_now();
  lemma_publish_at(s, id, w, score);
  g_lemma_sec += lemma_now() - t0;
}

static void lemma_publish_at(CnfState *s, u32 id, u32 w, u32 score) {
  if (g_cli_want_proof && !lemma_deriv_ok(s, id, 0u)) {
    return;
  }
  char *txt = prov_clause_text(s->clauses[id]);
  if (txt == NULL) {
    return;
  }
  if (lemma_share_claim(txt)) {
    char  nm[32], name[64];
    char *steps = g_cli_want_proof ? lemma_steps(s, id) : NULL;
    snprintf(name, sizeof name, "%s%s", g_lemma_pfx,
             prepass_name(s, id, g_lemma_id2cnf, g_lemma_id2cap, nm, sizeof nm));
    if ((steps != NULL || !g_cli_want_proof) &&
        lemma_share_publish(txt, name, steps != NULL ? steps : "", w, score)) {
      g_lemma_n_out++;
    }
    lemma_stream_free(steps);
  }
  free(txt);
}

// An activated unit equation over the problem's own symbols waits to be judged by its use.
static void lemma_on_activate(CnfState *s, u32 id) {
  if (s != g_lemma_s || g_lemma_broken || !lemma_grow(s->n) || g_lemma_name[id] != NULL ||
      s->cassume[id] != 0u) {
    return;
  }
  const FolClause *c = s->clauses[id];
  if (c == NULL || c->n_lits != 1u || c->lits[0].sign != 0u) {
    return;
  }
  Term a = c->lits[0].atom;
  u32  w = 0u;
  if (term_tag(a) != TAG_CTR || term_ext(a) != PC_LAB_EQ ||
      !lemma_term_ok(term_ctr_at(a, 0u), &w) || !lemma_term_ok(term_ctr_at(a, 1u), &w)) {
    return;
  }
  if (g_lemma_ncand >= g_lemma_cand_cap) {
    u32  cap = g_lemma_cand_cap != 0u ? 2u * g_lemma_cand_cap : 256u;
    u32 *p   = (u32 *)realloc(g_lemma_cand, cap * sizeof *p);
    if (p == NULL) {
      return;
    }
    g_lemma_cand     = p;
    g_lemma_cand_cap = cap;
  }
  g_lemma_cand[g_lemma_ncand++] = id;
}

// Counts a rewrite by unit equation id of the lane.
static void lemma_on_use(const CnfState *s, u32 id) {
  if (s == g_lemma_s && id < g_lemma_cap) {
    g_lemma_uses[id]++;
  }
}

// Publishes the lane's K live candidates that rewrote the most clauses, as the referee of
// Denzinger and Fuchs's teamwork judges a result by its use.
static void lemma_publish_used(CnfState *s) {
  for (u32 k = 0u; k < g_lemma_k; k++) {
    u32 best = ~0u, bu = 0u;
    for (u32 i = 0u; i < g_lemma_ncand; i++) {
      u32 id = g_lemma_cand[i];
      if (s->clauses[id] == NULL) {
        g_lemma_cand[i--] = g_lemma_cand[--g_lemma_ncand];
        continue;
      }
      if (g_lemma_uses[id] > bu) {
        best = i;
        bu   = g_lemma_uses[id];
      }
    }
    if (best == ~0u) {
      return;
    }
    u32 id = g_lemma_cand[best];
    g_lemma_cand[best] = g_lemma_cand[--g_lemma_ncand];
    const FolClause *c = s->clauses[id];
    u32              w = 0u;
    Term             a = c->lits[0].atom;
    (void)lemma_term_ok(term_ctr_at(a, 0u), &w);
    (void)lemma_term_ok(term_ctr_at(a, 1u), &w);
    lemma_publish(s, id, w, bu);
  }
}

// Imports e unless the lane already knows it (cnf_known); 1 if imported.
static int lemma_take(CnfState *s, const LemmaEntry *e) {
  const char *text = lemma_entry_text(e);
  if (e->weight > g_lemma_maxw) {
    return 0;
  }
  // Every name must already be one of the problem's own: the parser would intern a new one.
  int nt = pc_lex(text);
  if (nt < 0) {
    return 0;
  }
  for (int i = 0; i < nt; i++) {
    const PcTok *t = &pc_toks[i];
    if (t->kind == K_STR) {
      return 0;
    }
    if (t->kind == K_IDENT) {
      u32 lab = pc_lookup_n(text + t->off, t->len);
      if (lab == PC_NOT_FOUND || !lemma_orig_lab(lab)) {
        return 0;
      }
    }
  }
  PcParse scope;
  Term    f = pc_parse_formula(text, &scope);
  if (f == 0 || term_tag(f) != TAG_CTR || term_ext(f) != PC_LAB_EQ) {
    return 0;
  }
  FolClause *c = fol_clause_new(1u);
  c->lits[0].atom = f;
  c->lits[0].sign = 0u;
  if (cnf_known(s, c)) {
    fol_clause_free(c);
    return 0;
  }
  // The lemma enters as of the lane's present age: an older one would jump the age queue.
  cnf_set_input_age(s, s->n_active > 0u ? s->cage[s->active[s->n_active - 1u]] : 0u);
  i32 id = cnf_add_clause_goal(s, c, 0u);
  cnf_set_input_age(s, 0u);
  if (id < 0 || !lemma_grow(s->n)) {
    return 0;
  }
  g_lemma_name[id] = strdup(lemma_entry_name(e));
  g_lemma_n_in++;
  if (g_lemma_nimp >= g_lemma_imp_cap) {
    u32  cap = g_lemma_imp_cap != 0u ? 2u * g_lemma_imp_cap : 256u;
    u32 *p   = (u32 *)realloc(g_lemma_imp, cap * sizeof *p);
    if (p == NULL) {
      return 1;
    }
    g_lemma_imp     = p;
    g_lemma_imp_cap = cap;
  }
  g_lemma_imp[g_lemma_nimp++] = (u32)id;
  return 1;
}

// Shares s's lemmas from here on when the portfolio opened a log; id2cnf maps its input
// clauses to the problem's, as the proof printer reads it.
static void lemma_share_begin(CnfState *s, const int *id2cnf, int id2cap) {
  if (g_lemma_log == NULL) {
    return;
  }
  const char *e   = getenv("THVM_ATP_SHARE_MAXW");
  g_lemma_maxw    = e != NULL ? (u32)strtoul(e, NULL, 10) : 16u;
  e               = getenv("THVM_ATP_SHARE_EVERY");
  g_lemma_every   = e != NULL ? (u32)strtoul(e, NULL, 10) : 256u;
  e               = getenv("THVM_ATP_SHARE_K");
  g_lemma_k       = e != NULL ? (u32)strtoul(e, NULL, 10) : 4u;
  g_lemma_ncand   = 0u;
  g_cnf_use_hook  = lemma_on_use;
  g_lemma_nimp    = 0u;
  g_lemma_n_given = 0u;
  g_lemma_sec     = 0.0;
  e               = getenv("THVM_ATP_SHARE_START");
  g_lemma_start   = e != NULL ? (u32)strtoul(e, NULL, 10) : 16u;
  g_lemma_started = 0u;
  g_lemma_npend   = 0u;
  g_lemma_next_step = g_lemma_start > 0u ? 1u : g_lemma_every;
  g_lemma_s       = s;
  g_lemma_owner   = s;
  g_lemma_id2cnf  = id2cnf;
  g_lemma_id2cap  = id2cap;
  g_lemma_cursor  = 0u;
  g_lemma_n_in    = 0u;
  g_lemma_n_out   = 0u;
  g_lemma_broken  = 0u;
  g_lemma_ncited  = 0u;
  snprintf(g_lemma_pfx, sizeof g_lemma_pfx, "lm%ux%u_", g_lemma_producer, ++g_lemma_lane);
  g_cnf_activate_hook = lemma_on_activate;
}

// Between steps: the lemmas published since the last call.  Not before the first step, which
// takes the inputs present then as the problem's.
static void lemma_poll_at(CnfState *s);

static void lemma_share_poll(CnfState *s) {
  if (s != g_lemma_s || s->step == 0u || s->step < g_lemma_next_step) {
    return;
  }
  g_lemma_next_step = s->step + g_lemma_every;
  double t0 = lemma_now();
  lemma_poll_at(s);
  g_lemma_sec += lemma_now() - t0;
}

static void lemma_poll_at(CnfState *s) {
  lemma_publish_used(s);
  // A lane that takes its lemmas as it starts searches on undisturbed.
  if (g_lemma_start > 0u && g_lemma_started) {
    return;
  }
  g_lemma_started = 1u;
  u32 want        = g_lemma_start > 0u ? g_lemma_start : g_lemma_k;
  const LemmaEntry *e;
  while ((e = lemma_share_next(&g_lemma_cursor)) != NULL) {
    if (e->producer == g_lemma_producer || e->weight > g_lemma_maxw) {
      continue;
    }
    if (g_lemma_npend >= g_lemma_pend_cap) {
      u32                cap = g_lemma_pend_cap != 0u ? 2u * g_lemma_pend_cap : 256u;
      const LemmaEntry **p   = (const LemmaEntry **)realloc((void *)g_lemma_pend, cap * sizeof *p);
      if (p == NULL) {
        break;
      }
      g_lemma_pend     = p;
      g_lemma_pend_cap = cap;
    }
    g_lemma_pend[g_lemma_npend++] = e;
  }
  // The pending lemmas the lane does not know yet, K of them, probing at most 8K: the most used
  // first, then the lightest.
  for (u32 k = 0u, probes = 0u; k < want && probes < 8u * want && g_lemma_npend > 0u;
       probes++) {
    u32 best = 0u;
    for (u32 i = 1u; i < g_lemma_npend; i++) {
      const LemmaEntry *a = g_lemma_pend[i], *b = g_lemma_pend[best];
      if (a->score > b->score || (a->score == b->score && a->weight < b->weight)) {
        best = i;
      }
    }
    e                    = g_lemma_pend[best];
    g_lemma_pend[best]   = g_lemma_pend[--g_lemma_npend];
    k += (u32)lemma_take(s, e);
  }
}

// The search ended; the names stay for the proof.
static void lemma_share_stop(void) {
  if (g_lemma_s != NULL) {
    for (u32 i = 0u; i < g_lemma_nimp; i++) {
      g_lemma_n_given += g_lemma_s->cpicked[g_lemma_imp[i]] != 0u;
    }
  }
  g_cnf_use_hook      = NULL;
  g_lemma_s           = NULL;
  g_cnf_activate_hook = NULL;
}

// --- the logged steps a proof cites -------------------------------------------------------

typedef struct {
  const char *line;
  u8          need;
} LemmaLine;

static u32 lemma_find(const LemmaLine *ix, u32 mask, const char *s, size_t n) {
  for (u32 h = (u32)lemma_hash(s, n) & mask;; h = (h + 1u) & mask) {
    if (ix[h].line == NULL) {
      return h;
    }
    LemmaRec r;
    lemma_rec_parse(ix[h].line, &r);
    if ((size_t)(r.name_end - r.name) == n && memcmp(r.name, s, n) == 0) {
      return h;
    }
  }
}

// Prints the logged steps the imported lemmas cited since the lane began need, in log order;
// 0 when one is missing.
static int lemma_share_closure(FILE *out) {
  if (g_lemma_ncited == 0u || g_lemma_log == NULL) {
    return 1;
  }
  u32               nlines = 0u;
  u64               cur    = 0u;
  const LemmaEntry *e;
  while ((e = lemma_share_next(&cur)) != NULL) {
    for (const char *p = lemma_entry_steps(e); *p != '\0'; p++) {
      nlines += (*p == '\n');
    }
  }
  u32 cap = 64u;
  while (cap < 2u * nlines + 2u) {
    cap *= 2u;
  }
  LemmaLine *ix    = (LemmaLine *)calloc(cap, sizeof *ix);
  u32       *stack = (u32 *)malloc((size_t)(nlines + g_lemma_ncited + 1u) * sizeof *stack);
  if (ix == NULL || stack == NULL) {
    free(ix);
    free(stack);
    return 0;
  }
  u64 end = cur;
  cur     = 0u;
  while (cur < end && (e = lemma_share_next(&cur)) != NULL) {
    for (const char *p = lemma_entry_steps(e); *p != '\0';) {
      LemmaRec r;
      if (lemma_rec_parse(p, &r)) {
        u32 h = lemma_find(ix, cap - 1u, r.name, (size_t)(r.name_end - r.name));
        if (ix[h].line == NULL) {
          ix[h].line = p;
        }
      }
      const char *eol = strchr(p, '\n');
      p = (eol != NULL) ? eol + 1 : p + strlen(p);
    }
  }
  int ok = 1;
  u32 sp = 0u;
  for (u32 i = 0u; ok && i < g_lemma_ncited; i++) {
    const char *nm = g_lemma_name[g_lemma_cited[i]];
    u32         h  = lemma_find(ix, cap - 1u, nm, strlen(nm));
    ok             = ix[h].line != NULL;
    if (ok && !ix[h].need) {
      ix[h].need    = 1u;
      stack[sp++] = h;
    }
  }
  while (ok && sp > 0u) {
    LemmaRec r;
    lemma_rec_parse(ix[stack[--sp]].line, &r);
    const char *p = r.par, *s;
    size_t      n;
    while (ok && r.par != NULL && lemma_next_parent(&p, r.par_end, &s, &n)) {
      u32 h = lemma_find(ix, cap - 1u, s, n);
      ok    = ix[h].line != NULL;
      if (ok && !ix[h].need) {
        ix[h].need    = 1u;
        stack[sp++] = h;
      }
    }
  }
  if (ok) {
    cur = 0u;
    while (cur < end && (e = lemma_share_next(&cur)) != NULL) {
      for (const char *p = lemma_entry_steps(e); *p != '\0';) {
        const char *eol = strchr(p, '\n');
        size_t      n   = (eol != NULL) ? (size_t)(eol - p) : strlen(p);
        LemmaRec    r;
        if (lemma_rec_parse(p, &r)) {
          u32 h = lemma_find(ix, cap - 1u, r.name, (size_t)(r.name_end - r.name));
          if (ix[h].line == p && ix[h].need) {
            fwrite(p, 1, n, out);
            fputc('\n', out);
          }
        }
        p += n + (eol != NULL);
      }
    }
  }
  free(ix);
  free(stack);
  return ok;
}
