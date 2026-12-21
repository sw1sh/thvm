// A proof from a cited subset of the axioms is a proof from their
// union. For a single large, flat FOF include or a large, flat CNF
// original, retain the named records and check the rest for duplicate
// citations and symbol collisions.
enum {
  PC_STREAM_BYTES = 512 << 20, PC_STREAM_RECORD = 128 << 10,
  PC_STREAM_KEEP = 1 << 20, PC_STREAM_SLOTS = PC_IMPORT_LIMIT * 2
};

typedef struct {
  int slot[PC_STREAM_SLOTS];
  u8 seen[PC_STREAM_SLOTS];
  int symbols;
  u8 present[PC_MAX_SYMS];
  size_t kept;
} PcStream;

static int pc_stream_proof(void) {
  return !pc_tff_seen && pc_nstep > 0 && pc_nstep <= PC_IMPORT_LIMIT && !pc_nskipped &&
         pc_nsyms <= PC_MAX_SYMS && pc_ap2_lab == PC_NOT_FOUND;
}

static const char *pc_stream_local(const char *text, size_t len) {
  if (!pc_stream_proof() || pc_prob_full_tff || len > PC_STREAM_KEEP ||
      !tp_is_include(tp_skip_blank(text))) {
    return NULL;
  }
  TpInclude inc;
  const char *p = tp_include_parse(text, &inc);
  int whole = p && *p == '.' && !inc.sel;
  tp_include_free(&inc);
  if (!whole) {
    return NULL;
  }
  const char *local = tp_skip_blank(p + 1);
  return !strncmp(local, "fof", 3) ? local : NULL;
}

static u32 pc_stream_slot(PcStream *s, const char *name, size_t len) {
  u32 h = pc_strhash_n(name, len) % PC_STREAM_SLOTS;
  while (s->slot[h]) {
    const char *label = pc_steps[s->slot[h] - 1].src_name;
    if (strlen(label) == len && !memcmp(label, name, len)) {
      break;
    }
    h = (h + 1u) % PC_STREAM_SLOTS;
  }
  return h;
}

// The role a cited record must declare, or NULL for a step that cannot
// import one.
static const char *pc_stream_role(const PcStep *st, int cnf) {
  if (st->role == PC_ROLE_AXIOM) {
    return "axiom";
  }
  if (!cnf) {
    return st->role == PC_ROLE_CONJ ? "conjecture" : NULL;
  }
  return st->role == PC_ROLE_NEGCONJ ? "negated_conjecture" :
         st->erased_hypothesis ? "hypothesis" : NULL;
}

static int pc_stream_names(PcStream *s, int cnf) {
  int named = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *st = &pc_steps[i];
    if (!st->native_source || st->par_compound || st->open_fof) {
      return 0;
    }
    if (st->rule != R_INPUT || st->introduced) {
      continue;
    }
    int exact = cnf ? st->completion_source == PC_E_FILE : st->exact_fof_file && !st->thf_info;
    if (!exact || strcmp(st->src_file, pc_prob_directive) || !st->src_name[0] ||
        !strcmp(st->src_name, "unknown") || !pc_stream_role(st, cnf)) {
      return 0;
    }
    u32 h = pc_stream_slot(s, st->src_name, strlen(st->src_name));
    if (s->slot[h] && pc_steps[s->slot[h] - 1].role != st->role) {
      return 0;
    }
    s->slot[h] = i + 1;
    named += st->role != PC_ROLE_CONJ;
  }
  return named > 0;
}

static int pc_stream_word(const char *rec, PcTok t, const char *word) {
  return t.kind == K_IDENT && t.len == strlen(word) && !memcmp(rec + t.off, word, t.len);
}

enum { PC_STREAM_INCLUDED, PC_STREAM_LOCAL, PC_STREAM_GOAL, PC_STREAM_CNF };

static int pc_stream_record(PcStream *s, char *rec, size_t len, int kind) {
  int cnf = kind == PC_STREAM_CNF;
  int whole = kind == PC_STREAM_LOCAL || kind == PC_STREAM_GOAL;
  int n = pc_lex(rec);
  const PcTok *t = pc_toks;
  if (n < 8 || !pc_stream_word(rec, t[0], cnf ? "cnf" : "fof") || t[1].kind != K_LP ||
      (t[2].kind != K_IDENT && t[2].kind != K_STR) || !t[2].len || t[2].len >= PC_NAME ||
      t[3].kind != K_COMMA || t[5].kind != K_COMMA || t[n - 1].kind != K_RP) {
    return 0;
  }
  const char *role = kind == PC_STREAM_GOAL ? "conjecture" : "axiom";
  if (cnf && !pc_stream_word(rec, t[4], role)) {
    role = pc_stream_word(rec, t[4], "hypothesis") ? "hypothesis" : "negated_conjecture";
  }
  if (!pc_stream_word(rec, t[4], role)) {
    return 0;
  }
  u32 h = pc_stream_slot(s, rec + t[2].off, t[2].len);
  int cited = s->slot[h] != 0;
  if (cited) {
    if (s->seen[h] || strcmp(role, pc_stream_role(&pc_steps[s->slot[h] - 1], cnf))) {
      return 0;
    }
    s->seen[h] = 1u;
  }
  u8 stack[512];
  u32 depth = 0u;
  for (int i = 6; i < n - 1; i++) {
    int k = t[i].kind;
    if (k == K_LP || k == K_LB) {
      if (depth == sizeof stack) {
        return 0;
      }
      stack[depth++] = k == K_LP ? K_RP : K_RB;
    } else if (k == K_RP || k == K_RB) {
      if (!depth || stack[--depth] != k) {
        return 0;
      }
    } else if (k == K_COMMA && !depth) {
      return 0;
    } else if (!cited && !whole && (k == K_IDENT || k == K_STR)) {
      // Only a name already in the proof can be mistaken for fresh.
      // The proof may read the atom unquoted even if the original did not.
      int ix = pc_ix_of(pc_lookup_n(rec + t[i].off, t[i].len));
      if (ix >= 0 && ix < s->symbols) {
        s->present[ix] = 1u;
      }
    }
  }
  if (depth) {
    return 0;
  }
  if (!cited && !whole) {
    return 1;
  }
  s->kept += len;
  return s->kept <= PC_STREAM_KEEP && pc_parse_problem_record(rec, kind == PC_STREAM_INCLUDED);
}

// Keep an incomplete record, quote or leading comment across a read.
// The ordinary TPTP splitter still determines each record boundary.
static int pc_stream_read(PcStream *s, TpOversizedFile file, char *buf, int kind) {
  size_t left = file.bytes, tail = 0u;
  while (left) {
    if (g_pc_deadline > 0.0 && pc_wall_now() >= g_pc_deadline) {
      return 0;
    }
    size_t take = left < PC_STREAM_RECORD ? left : PC_STREAM_RECORD;
    if (fread(buf + tail, 1, take, file.fp) != take || memchr(buf + tail, '\0', take)) {
      return 0;
    }
    left -= take;
    char *end = buf + tail + take;
    *end = '\0';
    char *p = buf;
    while (*p) {
      if (isspace((unsigned char)*p)) {
        p++;
        continue;
      }
      if (*p == '%') {
        char *nl = strchr(p, '\n');
        if (!nl) {
          if (!left) {
            p = end;
          }
          break;
        }
        p = nl + 1;
        continue;
      }
      if (p[0] == '/' && p[1] == '*') {
        char *close = strstr(p + 2, "*/");
        if (!close) {
          break;
        }
        p = close + 2;
        continue;
      }
      char *dot = (char *)tp_record_end(p);
      if (!dot) {
        break;
      }
      if (dot - p >= PC_STREAM_RECORD) {
        return 0;
      }
      *dot = '\0';
      tp_blank_comments(p);
      if (!pc_stream_record(s, p, (size_t)(dot - p), kind)) {
        return 0;
      }
      p = dot + 1;
    }
    tail = (size_t)(end - p);
    if (tail >= PC_STREAM_RECORD) {
      return 0;
    }
    memmove(buf, p, tail);
  }
  return !tail && fgetc(file.fp) == EOF && !ferror(file.fp);
}

// Retain the complete local theory, with one final conjecture. Its
// names share the collision and freshness checks of the streamed file.
static int pc_stream_locals(PcStream *s, const char *p, char *buf) {
  while (*p) {
    const char *end = tp_record_end(p);
    if (!end || end - p >= PC_STREAM_RECORD) {
      return 0;
    }
    size_t n = (size_t)(end - p);
    memcpy(buf, p, n);
    buf[n] = '\0';
    p = tp_skip_blank(end + 1);
    if (!pc_stream_record(s, buf, n, *p ? PC_STREAM_LOCAL : PC_STREAM_GOAL)) {
      return 0;
    }
  }
  return 1;
}

// Scan the oversized include of a FOF problem whose other records are
// `local`, or an oversized CNF original with no local text.
static int pc_stream_problem(TpOversizedFile file, const char *local, size_t len) {
  int cnf = !local;
  if (file.bytes <= PC_ORIGINAL_BYTES || file.bytes > PC_STREAM_BYTES - len ||
      pc_nprob || pc_prob_unparsed != 1) {
    return 0;
  }
  PcStream *s = (PcStream *)calloc(1u, sizeof *s);
  char *buf = (char *)malloc(2u * PC_STREAM_RECORD + 1u);
  if (!s || !buf) {
    free(s);
    free(buf);
    return 0;
  }
  s->symbols = pc_nsyms;
  int ok = pc_stream_names(s, cnf) && (cnf || pc_stream_locals(s, local, buf)) &&
           pc_stream_read(s, file, buf, cnf ? PC_STREAM_CNF : PC_STREAM_INCLUDED) &&
           pc_ap2_lab == PC_NOT_FOUND;
  for (int i = 0; ok && i < PC_STREAM_SLOTS; i++) {
    if (s->slot[i] && !s->seen[i]) {
      ok = 0;
    }
  }
  // Reject a proof symbol present only in omitted formulas. The ordinary
  // freshness checks can then rely on the retained symbol occurrences.
  int *retained = ok ? (int *)calloc((size_t)pc_nsyms + 1u, sizeof *retained) : NULL;
  int unused = 0;
  ok = ok && retained;
  for (int j = 0; ok && j < pc_nprob; j++) {
    pc_collect_labels(pc_prob[j].formula, retained, 1, NULL, &unused, 0);
  }
  for (int i = 0; ok && i < s->symbols; i++) {
    // Objects use private interned names. Require a retained occurrence.
    ok = retained[i] || (!s->present[i] && pc_sym[i][0] != '\001');
  }
  free(retained);
  if (!ok) {
    pc_prob_clear();
  } else if (getenv("THVM_PROOFCHECK_DBG")) {
    fprintf(stderr, "PCDBG streamed %s bytes=%zu retained=%zu records=%d\n",
            cnf ? "CNF" : "FOF", file.bytes, s->kept, pc_nprob);
  }
  free(buf);
  free(s);
  return ok;
}
