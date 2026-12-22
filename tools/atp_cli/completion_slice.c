// A completion record can have many callers. Count the references in
// the actual certificate after aliases, folds and treatment steps have
// been emitted. Only earlier equations from this certificate may replace
// an inference. This leaves the engine's trace and its replay untouched.
enum {
  CLI_SLICE_KEEP, CLI_SLICE_RW, CLI_SLICE_OTHER, CLI_SLICE_CLOSE,
  CLI_SLICE_ROWS = 4096, CLI_SLICE_INDEX = 2 * CLI_SLICE_ROWS, CLI_SLICE_PASSES = 8
};

typedef struct {
  Term l, r;
  long offset;
  const char *line, *tail, *end;
  u32 a, b, users;
  char name[32];
  u8 negative, kind, removed, changed, dirty, retry, left, right;
  u8 ground, no_shrink, no_grow;
} CliSliceStep;

typedef struct {
  FILE *stream;
  char *text;
  size_t len;
  u64 epoch;
  u32 n;
  CliSliceStep step[CLI_SLICE_ROWS];
  LemmaLine index[CLI_SLICE_INDEX];
  u32 row[CLI_SLICE_INDEX];
} CliSlice;

static CliSlice *g_cli_slice;

static void cli_slice_discard(void) {
  CliSlice *g = g_cli_slice;
  if (g) {
    if (g->stream) {
      fclose(g->stream);
    }
    embedded_free_stream_buffer(g->text);
    free(g);
    g_cli_slice = NULL;
  }
}

static FILE *cli_slice_begin(FILE *dest) {
  CliSlice *g = calloc(1u, sizeof *g);
  if (!g) {
    return dest;
  }
  g->stream = open_memstream(&g->text, &g->len);
  if (!g->stream) {
    free(g);
    return dest;
  }
  g->epoch = gc_count();
  g_cli_slice = g;
  return g->stream;
}

// Associate the live terms with the exact output clause, even for
// auxiliary records that have no entry in the original trace.
static void cli_slice_mark(FILE *fp, Term l, Term r, u8 negative, u8 kind) {
  CliSlice *g = g_cli_slice;
  if (!g || g->n >= CLI_SLICE_ROWS) {
    return;
  }
  long at = ftell(fp);
  if (at < 0 || g->n + 1u >= CLI_SLICE_ROWS || gc_count() != g->epoch) {
    g->n = CLI_SLICE_ROWS;
    return;
  }
  g->step[++g->n] = (CliSliceStep){.l = l, .r = r, .offset = at, .negative = negative, .kind = kind};
}

static int cli_slice_parents(CliSlice *g, CliSliceStep *dst, const LemmaRec *rec, const char *nl) {
  if (!rec->par) {
    return 1;
  }
  if (rec->par_end >= nl || *rec->par_end != ']') {
    return 0;
  }
  u32 count = 0u;
  const char *p = rec->par, *s;
  size_t n;
  while (p < rec->par_end) {
    const char *end = lemma_arg_end(p);
    if (!lemma_next_parent(&p, rec->par_end, &s, &n) || s >= end) {
      return 0;
    }
    u32 h = lemma_find(g->index, CLI_SLICE_INDEX - 1u, s, n);
    u32 id = g->row[h];
    if (id) {
      g->step[id].users++;
    }
    if (dst) {
      if (!count) {
        dst->a = id;
      } else if (count == 1u) {
        dst->b = id;
      } else {
        dst->kind = CLI_SLICE_KEEP;
      }
    }
    count++;
  }
  return 1;
}

static void cli_slice_measure(CliSliceStep *r) {
  u32 a = atp_goal_size_capped(r->l, 256u, 1u);
  u32 b = atp_goal_size_capped(r->r, 256u, a);
  if (b > 256u) {
    r->l = 0;
    return;
  }
  r->left = (u8)(a - 1u);
  r->right = (u8)(b - a);
}

static int cli_slice_read(CliSlice *g, double end) {
  if (g->n < 2u || g->n >= CLI_SLICE_ROWS || g->epoch != gc_count() ||
      g->len > (2u << 20u) || cli_wall_now() >= end || cli_emit_late()) {
    return 0;
  }
  u32 i = 1u, lines = 0u;
  for (const char *p = g->text; p < g->text + g->len;) {
    const char *nl = strchr(p, '\n');
    if (!nl || (!(++lines & 31u) && (cli_wall_now() >= end || cli_emit_late()))) {
      return 0;
    }
    CliSliceStep *r = i <= g->n && g->step[i].offset == p - g->text ? g->step + i : NULL;
    if (*p != '%' && p != nl) {
      LemmaRec rec;
      if (!lemma_rec_parse(p, &rec) || !cli_slice_parents(g, r, &rec, nl)) {
        return 0;
      }
      if (r) {
        size_t n = (size_t)(rec.name_end - rec.name);
        if (n >= sizeof r->name || !lemma_is_ident(rec.name, n)) {
          return 0;
        }
        u32 h = lemma_find(g->index, CLI_SLICE_INDEX - 1u, rec.name, n);
        if (g->row[h]) {
          return 0;
        }
        g->row[h] = i++;
        g->index[h].line = p;
        memcpy(r->name, rec.name, n);
        r->line = p;
        r->end = nl + 1;
        const char *role = lemma_arg_end(rec.name_end + 1);
        r->tail = lemma_arg_end(role + 1);
        if (r->tail >= nl || *r->tail != ',') {
          return 0;
        }
        if (!r->a) {
          r->kind = CLI_SLICE_KEEP;
        }
        cli_slice_measure(r);
      }
    }
    p = nl + 1;
  }
  return i == g->n + 1u;
}

// A parent drops out only when this step removes every remaining
// reference to it. A self-overlap can cite the same parent twice.
static int cli_slice_lost(const CliSliceStep *v, const CliSliceStep *r, u32 id, u32 x, u32 y) {
  return id && id != x && id != y && v[id].kind && v[id].users == 1u + (r->a == r->b);
}

static int cli_slice_gain(const CliSliceStep *v, const CliSliceStep *r, u32 x, u32 y) {
  int a = cli_slice_lost(v, r, r->a, x, y);
  int b = r->b != r->a && cli_slice_lost(v, r, r->b, x, y);
  if (!a && !b) {
    return 0;
  }
  int rw = (r->kind == CLI_SLICE_RW) + (a && v[r->a].kind == CLI_SLICE_RW) +
           (b && v[r->b].kind == CLI_SLICE_RW) - (y != 0u);
  // Maximize deleted rows, then saved rewrite records. Never trade
  // a critical pair for a rewrite if the rewrite count would rise.
  return rw < 0 ? 0 : (a + b) * 16 + rw * 2 + !y;
}

static void cli_slice_replace(CliSliceStep *v, CliSliceStep *r, u32 a, u32 b) {
  if (r->a) {
    v[r->a].users--;
  }
  if (r->b) {
    v[r->b].users--;
  }
  r->a = a;
  r->b = b;
  r->changed = 1u;
  if (a) {
    v[a].users++;
  }
  if (b) {
    v[b].users++;
  }
}

// Resolve a disequality directly when an earlier equation already
// proves the whole pair. Try the earliest reachable goal first.
static void cli_slice_close(CliSliceStep *v, u32 i, double end) {
  CliSliceStep *r = v + i;
  if (!v[r->a].negative || !v[r->a].kind || v[r->a].users != 1u) {
    return;
  }
  u32 path[CLI_RD_MAX], n = 0u;
  for (u32 j = v[r->a].a; j && v[j].negative && n < CLI_RD_MAX; j = v[j].a) {
    if (v[j].l) {
      path[n++] = j;
    }
  }
  while (n) {
    u32 x = path[--n];
    for (u32 y = 1u; y < i; y++) {
      if (!(y & 15u) && (cli_wall_now() >= end || cli_emit_late())) {
        return;
      }
      // Another goal may already have released its last use of y.
      if (!v[y].negative && (v[y].users || !v[y].kind) && v[y].l &&
          cli_pair_instance(v[y].l, v[y].r, v[x].l, v[x].r)) {
        cli_slice_replace(v, r, x, y);
        return;
      }
    }
  }
}

static int cli_slice_instance(Term x, Term y, u8 before, u8 after) {
  return before <= after && (term_tag(x) == TAG_FVR ||
         (term_tag(y) == TAG_CTR && term_ext(x) == term_ext(y)));
}

// A rewrite site must fit both faces of its rule. A side without
// a site must be an instance of the source under the same substitution.
static int cli_slice_pair(Term l, Term r, u8 from, u8 to, u8 no_shrink, u8 no_grow,
                          const CliSliceStep *src, Term x, Term y, u8 left, u8 right) {
  // Instantiating the host can add symbols. Only a ground host gives
  // the upper bound when the rule cannot grow either side.
  if ((no_shrink && (src->left > left || src->right > right ||
                     src->left + src->right + to > left + right + from)) ||
      (no_grow && src->ground && (src->left < left || src->right < right ||
                                  src->left + src->right + to < left + right + from))) {
    return 0;
  }
  int a = from <= src->left && to <= left && term_tag(src->l) == TAG_CTR;
  int b = from <= src->right && to <= right && term_tag(src->r) == TAG_CTR;
  return (a || b) && (a || cli_slice_instance(src->l, x, src->left, left)) &&
         (b || cli_slice_instance(src->r, y, src->right, right)) &&
         pc_demod_pair(l, r, src->l, src->r, x, y);
}

static int cli_slice_direction(Term l, Term r, u8 from, u8 to, u8 no_shrink, u8 no_grow,
                               const CliSliceStep *src, const CliSliceStep *dst) {
  return term_tag(l) == TAG_CTR &&
         (cli_slice_pair(l, r, from, to, no_shrink, no_grow, src,
                         dst->l, dst->r, dst->left, dst->right) ||
          cli_slice_pair(l, r, from, to, no_shrink, no_grow, src,
                         dst->r, dst->l, dst->right, dst->left));
}

static int cli_slice_rewrite(const CliSliceStep *rule, const CliSliceStep *src,
                             const CliSliceStep *dst) {
  return cli_slice_direction(rule->l, rule->r, rule->left, rule->right,
                             rule->no_shrink, rule->no_grow, src, dst) ||
         cli_slice_direction(rule->r, rule->l, rule->right, rule->left,
                             rule->no_grow, rule->no_shrink, src, dst);
}

// With neutral set, a rewrite may cite a single parent even if no record
// drops out.
static void cli_slice_shorten(CliSliceStep *v, u32 i, double end, u32 inputs, int neutral,
                              int (*abort_requested)(void)) {
  CliSliceStep *r = v + i;
  neutral = neutral && r->kind == CLI_SLICE_RW;
  int upper = r->l ? cli_slice_gain(v, r, 0u, 0u) : 0;
  if (r->l && !upper) {
    upper = neutral;
  }
  if (!upper) {
    return;
  }
  // Order traces look farther back for axioms and instantiations.
  // Restrict the more expensive two-parent search to nearby hosts.
  enum { LIMIT = 20 };
  u32 limit = inputs ? LIMIT : 16u;
  u32 id[LIMIT] = {i}, n = 1u;
  for (u32 j = 0u; j < n && n < limit; j++) {
    const CliSliceStep *s = v + id[j];
    for (u32 side = 0u; side < 2u && n < limit; side++) {
      u32 x = side ? s->b : s->a;
      if (!x) {
        continue;
      }
      u32 k = 1u;
      while (k < n && id[k] != x) {
        k++;
      }
      if (k == n) {
        id[n++] = x;
      }
    }
  }
  u32 rules[LIMIT], count = 0u;
  for (u32 h = n; h-- > 1u;) {
    u32 y = id[h];
    if ((!inputs || y <= inputs) && v[y].l && !v[y].negative) {
      rules[count++] = y;
    }
  }
  int gain = 0;
  u32 best = 0u, rule = 0u;
  for (u32 k = n; k-- > 1u;) {
    u32 x = id[k];
    const CliSliceStep *a = v + x;
    if (!a->l || a->negative != r->negative) {
      continue;
    }
    if (cli_wall_now() >= end || abort_requested()) {
      return;
    }
    int g = cli_slice_gain(v, r, x, 0u);
    if (!g) {
      g = neutral;
    }
    if (!r->negative && g > gain &&
        ((cli_slice_instance(a->l, r->l, a->left, r->left) &&
          cli_slice_instance(a->r, r->r, a->right, r->right)) ||
         (cli_slice_instance(a->l, r->r, a->left, r->right) &&
          cli_slice_instance(a->r, r->l, a->right, r->left))) &&
        cli_pair_instance(a->l, a->r, r->l, r->r)) {
      gain = g;
      best = x;
      rule = 0u;
      if (gain == upper) {
        break;
      }
    }
    if (inputs && k > 8u) {
      continue;
    }
    for (u32 h = 0u; h < count; h++) {
      u32 y = rules[h];
      if (x == y) {
        continue;
      }
      g = cli_slice_gain(v, r, x, y);
      if (g > gain && cli_slice_rewrite(v + y, a, r)) {
        gain = g;
        best = x;
        rule = y;
      }
      // All input rules have the same cost for a fixed host.
      if (inputs && g <= gain) {
        break;
      }
    }
  }
  if (best && cli_wall_now() < end && !abort_requested()) {
    cli_slice_replace(v, r, best, rule);
    r->kind = rule ? CLI_SLICE_RW : CLI_SLICE_OTHER;
  }
}

// A shorter derivation changes the ancestors its descendants can reach.
// Releasing a reference can also make a shared row removable.
// Propagate both changes forwards before the next backwards scan.
// Order traces then get one sweep of neutral edits and one to use what it
// released. An earlier neutral edit could keep a record that is about to drop.
static void cli_slice_reduce_steps(CliSliceStep *v, u32 n, double end, u32 inputs,
                                   int (*abort_requested)(void)) {
  u32 passes = CLI_SLICE_PASSES + (inputs ? 2u : 0u);
  for (u32 pass = 0u; pass < passes; pass++) {
    int neutral = pass == CLI_SLICE_PASSES;
    for (u32 i = 1u; i <= n; i++) {
      CliSliceStep *r = v + i;
      if (!pass && !r->users && r->kind != CLI_SLICE_CLOSE) {
        r->kind = CLI_SLICE_KEEP;
      }
      r->retry = !pass || neutral || r->dirty || v[r->a].retry || v[r->b].retry;
      r->dirty = 0u;
    }
    int changed = 0;
    for (u32 i = n; i; i--) {
      CliSliceStep *r = v + i;
      if (!r->kind || r->removed || (pass && r->kind == CLI_SLICE_CLOSE)) {
        continue;
      }
      u32 a = r->a, b = r->b;
      // Finish releasing dead rows even when the shared budget expires.
      if (!r->users && r->kind != CLI_SLICE_CLOSE) {
        cli_slice_replace(v, r, 0u, 0u);
        r->removed = 1u;
      } else if (r->retry && cli_wall_now() < end && !abort_requested()) {
        if (r->kind == CLI_SLICE_CLOSE) {
          cli_slice_close(v, i, end);
        } else {
          cli_slice_shorten(v, i, end, inputs, neutral, abort_requested);
        }
      }
      if (a != r->a || b != r->b) {
        changed = 1;
        r->dirty = 1u;
        if (v[a].kind && v[a].users <= 2u) {
          v[a].dirty = 1u;
        }
        if (v[b].kind && v[b].users <= 2u) {
          v[b].dirty = 1u;
        }
      }
    }
    if (cli_wall_now() >= end || abort_requested() ||
        (!changed && (!inputs || pass >= CLI_SLICE_PASSES))) {
      break;
    }
    if (!changed) {
      pass = CLI_SLICE_PASSES - 1u;
    }
  }
}

static void cli_slice_reduce(CliSlice *g, double end) {
  cli_slice_reduce_steps(g->step, g->n, end, 0u, cli_emit_late);
}

static void cli_slice_write(FILE *dest, CliSlice *g, double end) {
  const char *pos = g->text;
  if (cli_slice_read(g, end)) {
    cli_slice_reduce(g, end);
    for (u32 i = 1u; i <= g->n; i++) {
      const CliSliceStep *r = g->step + i;
      if (!r->changed) {
        continue;
      }
      const char *stop = r->removed ? r->line : r->tail;
      fwrite(pos, 1, (size_t)(stop - pos), dest);
      if (!r->removed) {
        const char *rule = r->kind == CLI_SLICE_CLOSE ? "resolution" : r->b ? "rw" : "instantiate";
        fprintf(dest, ", inference(%s, [status(thm)], [%s", rule, g->step[r->a].name);
        if (r->b) {
          fprintf(dest, ", %s", g->step[r->b].name);
        }
        fputs("])).\n", dest);
      }
      pos = r->end;
    }
  }
  fwrite(pos, 1, (size_t)(g->text + g->len - pos), dest);
}

static int cli_slice_finish(FILE *dest, double end) {
  CliSlice *g = g_cli_slice;
  if (g) {
    int ok = !ferror(g->stream);
    ok = fclose(g->stream) == 0 && g->text && ok;
    g->stream = NULL;
    if (ok) {
      cli_slice_write(dest, g, end);
    }
    cli_slice_discard();
    if (!ok) {
      return 0;
    }
  }
  return !ferror(dest);
}
