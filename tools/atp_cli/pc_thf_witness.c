// Replay one cited tuple, never the existential search. The THF macro
// checker expands definitions and normalizes applications independently
// of the search's pointwise conversion.
typedef struct PcThwBind {
  const ThVar *a, *b;
  const struct PcThwBind *outer;
} PcThwBind;

static int pc_thw_alpha(const ThTm *a, const ThTm *b, const PcThwBind *env, int depth) {
  if (depth >= THW_DEPTH || a->k != b->k || a->ty != b->ty || a->op != b->op) {
    return 0;
  }
  switch (a->k) {
    case THK_VAR:
      for (const PcThwBind *e = env; e; e = e->outer) {
        if (e->a == a->v || e->b == b->v) {
          return e->a == a->v && e->b == b->v;
        }
      }
      return a->v == b->v;
    case THK_CONST:
      return a->c == b->c;
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      PcThwBind next = {a->v, b->v, env};
      return a->v->ty == b->v->ty && pc_thw_alpha(a->a, b->a, &next, depth + 1);
    }
    case THK_BIN:
    case THK_APP:
    case THK_EQ:
      return pc_thw_alpha(a->a, b->a, env, depth + 1) &&
             pc_thw_alpha(a->b, b->b, env, depth + 1);
    case THK_NOT:
      return pc_thw_alpha(a->a, b->a, env, depth + 1);
    case THK_TRUE:
    case THK_FALSE:
      return 1;
    default:
      return 0;
  }
}

static int pc_thw_true(const ThTm *t) {
  if (t->k == THK_ALL) {
    return pc_thw_true(t->a);
  }
  if (t->k == THK_BIN && t->op == THC_AND) {
    return pc_thw_true(t->a) && pc_thw_true(t->b);
  }
  if (t->k == THK_EQ || (t->k == THK_BIN && t->op == THC_IFF)) {
    return pc_thw_alpha(t->a, t->b, NULL, 0);
  }
  return t->k == THK_TRUE;
}

static int pc_thw_replay(const char *text, const char *path, const char *proof) {
  ThWitness *w = i10_alloc(sizeof *w);
  if (!thw_read(w, text)) {
    return 0;
  }
  const char *binds = strstr(proof, "[thwn:[");
  if (!binds) {
    return 0;
  }
  binds += strlen("[thwn:[");
  for (int j = 0; j < w->n; j++) {
    for (int i = 0; i < g_th_consts.n; i++) {
      ThConst *c = g_th_consts.v[i];
      if (c->ty != w->var[j]->ty) {
        continue;
      }
      const char *claim = i10_fmt("%sbind(%s,$thf(%s))", j ? "," : "", w->var[j]->name, c->name);
      if (!strncmp(binds, claim, strlen(claim))) {
        w->choice[j] = c;
        binds += strlen(claim);
        break;
      }
    }
    if (!w->choice[j]) {
      return 0;
    }
  }
  ThTm *inst = thw_instance(w);
  if (!inst) {
    return 0;
  }
  const char *expected = thw_records(w, inst, path);
  size_t n = strlen(expected);
  if (strncmp(proof, expected, n) || *tp_skip_blank(proof + n)) {
    return 0;
  }
  PcThfMacro ctx = {.remaining = THW_NODES, .depth_limit = THW_DEPTH, .work_limit = THW_NODES};
  for (int i = 0; i < g_th_consts.n; i++) {
    if (w->used[i] && w->def[i]) {
      ctx.defs[ctx.count++] = w->def[i];
    }
  }
  ThTm *expanded = pc_thf_macro_expand(&ctx, inst, 0);
  if (!expanded || ctx.used != ctx.count) {
    return 0;
  }
  ThTm *nf = pc_thf_macro_normalize(&ctx, expanded, 0);
  return nf && pc_thw_true(nf);
}

static int pc_thm_values(const char **p, u32 *out, int n) {
  for (int i = 0; i < n; i++) {
    if (i && *(*p)++ != ',') {
      return 0;
    }
    u32 x = 0u;
    if (!isdigit((unsigned char)**p)) {
      return 0;
    }
    do {
      x = x * 10u + (u32)(*(*p)++ - '0');
      if (x >= THM_CAP) {
        return 0;
      }
    } while (isdigit((unsigned char)**p));
    out[i] = x;
  }
  return !strncmp(*p, "])", 2u);
}

static int pc_thm_replay(const char *text, const char *path, const char *proof) {
  ThModel *m = i10_alloc(sizeof *m);
  const char *p = strstr(proof, ",sizes([");
  if (!p || !thm_read(m, text)) {
    return 0;
  }
  p += strlen(",sizes([");
  u32 sizes[THM_SORTS];
  if (!pc_thm_values(&p, sizes, m->nsort) || !thm_sizes(m, sizes) ||
      strncmp(p, "]),values([", strlen("]),values(["))) {
    return 0;
  }
  p += strlen("]),values([");
  if (!pc_thm_values(&p, m->value, g_th_consts.n) || !thm_verify(m)) {
    return 0;
  }
  const char *expected = thm_records(m, path);
  size_t n = strlen(expected);
  return !strncmp(proof, expected, n) && !*tp_skip_blank(proof + n);
}

static int pc_thw_read(const char *text, const char *path, const char *proof, int model) {
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    th_reset();
    return 0;
  }
  int valid = model ? pc_thm_replay(text, path, proof) : pc_thw_replay(text, path, proof);
  th_reset();
  return valid;
}

static int pc_thf_direct(const char *proof, int model) {
  const char *key = model ? ",creator(findproof,[source('" : ",file('";
  const char *file = strstr(proof, key);
  if (!file || strlen(proof) > THW_PROOF || g_i10_arena || g_i10_nodes) {
    return 0;
  }
  file += strlen(key);
  const char *end = strchr(file, '\'');
  if (!end || end - file >= THW_PATH) {
    return 0;
  }
  char path[THW_PATH];
  memcpy(path, file, (size_t)(end - file));
  path[end - file] = '\0';
  if (!thw_path(path)) {
    return 0;
  }
  char local[sizeof pc_proof_dir + THW_PATH + 2];
  const char *where = path;
  size_t len = 0u;
  char *source = NULL;
  if (path[0] != '/' && pc_proof_dir[0]) {
    snprintf(local, sizeof local, "%s/%s", pc_proof_dir, path);
    source = tp_read_file_limited(local, &len, THW_BYTES);
    where = local;
  }
  if (!source && len != SIZE_MAX) {
    source = tp_read_file_limited(path, &len, THW_BYTES);
    where = path;
  }
  if (!source || memchr(source, '\0', len)) {
    free(source);
    return 0;
  }
  char expanded[THW_BYTES + 1];
  const char *text = thf_flat_source(source, where, expanded, THW_BYTES);
  int valid = text && pc_thw_read(text, path, proof, model);
  free(source);
  return valid && (g_pc_deadline <= 0.0 || pc_wall_now() < g_pc_deadline);
}
