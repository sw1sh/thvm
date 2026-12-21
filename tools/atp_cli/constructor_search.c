// Count constructor symbols across a tuple of witnesses. Evaluate each
// ground subterm once and replay only the successful equality join.
enum {
  CE_INPUT = 512, CE_SYMBOLS = 256, CE_ARITY = 8, CE_VARS = 32, CE_COST = 32,
  CE_SLOTS = 1 + CE_SYMBOLS * (CE_ARITY + 1), CE_SORTS = CE_SLOTS + CE_INPUT,
  CE_NODES = 262144, CE_DEPTH = 256, CE_PRINT = 4096
};

typedef struct {
  u32 arity, rules;
  u8 seen;
} CeSymbol;

typedef struct {
  Term lhs, rhs;
  u32 next, vars, var[CE_VARS], slot[CE_VARS];
  u8 goal;
} CeRow;

typedef struct {
  u32 head, arg[CE_ARITY], normal, next, rule, link, size;
  Term term;
  int proof;
} CeNode;

typedef struct {
  CeSymbol sym[CE_SYMBOLS];
  CeRow row[CE_INPUT + 1u];
  u32 sort[CE_SORTS], list[CE_SORTS][CE_COST + 1u];
  u8 need[CE_SORTS];
  CeNode *node;
  u32 *index;
  u32 count, nodes, calls, trials, steps;
  u32 hit, left, right;
  u64 limit;
  double end;
  FILE *fp;
  int stop;
} CeState;

static int ce_late(CeState *s) {
  if (s->stop || cli_wall_now() >= s->end || embedded_abort_requested()) {
    s->stop = 1;
  }
  return s->stop;
}

static u32 ce_slot(u32 f) {
  return 1u + f * (CE_ARITY + 1u);
}

// Infer a sort for each result and argument. Sharing a variable joins
// its slots inside this clause only. Sorts restrict enumeration only.
static int ce_scan(CeState *s, CeRow *r, Term t, u32 slot, int pattern, int nested) {
  if (term_tag(t) == TAG_FVR) {
    u32 x = term_ext(t);
    if (x >= CE_VARS || (!pattern && !r->goal && !r->slot[x])) {
      return 0;
    }
    if (r->slot[x]) {
      fmb_uf_union(s->sort, slot, r->slot[x]);
    } else {
      r->slot[x] = slot;
      r->var[r->vars++] = x;
    }
    return 1;
  }
  u32 f = (u32)pc_ix_of(term_ext(t)), n = term_ctr_n(t);
  if (f >= CE_SYMBOLS || n > CE_ARITY ||
      (pattern && nested && s->sym[f].rules) ||
      (s->sym[f].seen && s->sym[f].arity != n)) {
    return 0;
  }
  s->sym[f].seen = 1u;
  s->sym[f].arity = n;
  fmb_uf_union(s->sort, slot, ce_slot(f));
  for (u32 j = 0u; j < n; j++) {
    if (!ce_scan(s, r, term_ctr_at(t, j), ce_slot(f) + 1u + j, pattern, 1)) {
      return 0;
    }
  }
  return 1;
}

static int ce_prepare(CeState *s, FolClause **clauses) {
  u32 left = FMB_FDE_NODES, goals = 0u;
  int split = 0;
  for (u32 i = s->count; i; i--) {
    const FolClause *c = clauses[i - 1u];
    if (!c || c->n_lits != 1u || !fol_atom_is_eq(c->lits[0].atom) ||
        term_ext(c->lits[0].atom) != FOL_LAB_EQ || !fmb_fde_fits(c->lits[0].atom, 0u, &left)) {
      return 0;
    }
    CeRow *r = &s->row[i];
    r->lhs = term_ctr_at(c->lits[0].atom, 0u);
    r->rhs = term_ctr_at(c->lits[0].atom, 1u);
    if (c->lits[0].sign) {
      r->goal = 1u;
      goals++;
      continue;
    }
    if (term_tag(r->lhs) != TAG_CTR || !term_ctr_n(r->lhs)) {
      return 0;
    }
    u32 f = (u32)pc_ix_of(term_ext(r->lhs));
    if (f >= CE_SYMBOLS) {
      return 0;
    }
    r->next = s->sym[f].rules;
    s->sym[f].rules = i;
    if (r->next && !split) {
      Term b = s->row[r->next].lhs;
      if (term_ctr_n(r->lhs) != term_ctr_n(b)) {
        return 0;
      }
      for (u32 j = 0u; j < term_ctr_n(b); j++) {
        Term x = term_ctr_at(r->lhs, j), y = term_ctr_at(b, j);
        if (term_tag(x) == TAG_CTR && term_tag(y) == TAG_CTR && term_ext(x) != term_ext(y)) {
          split = 1;
          break;
        }
      }
    }
  }
  if (!goals || !split) {
    return 0;
  }
  for (u32 i = 0u; i < CE_SORTS; i++) {
    s->sort[i] = i;
  }
  for (u32 i = 1u; i <= s->count; i++) {
    CeRow *r = &s->row[i];
    u32 slot = CE_SLOTS + i - 1u;
    if (!ce_scan(s, r, r->lhs, slot, !r->goal, 0) || !ce_scan(s, r, r->rhs, slot, 0, 0) ||
        !unit_original(clauses[i - 1u], (int)i - 1) || ce_late(s)) {
      return 0;
    }
  }
  for (u32 i = 1u; i < CE_SORTS; i++) {
    s->sort[i] = fmb_uf_find(s->sort, i);
  }
  return 1;
}

static u32 ce_node(CeState *s, u32 f, const u32 *arg) {
  if (s->stop || (!(++s->calls & 255u) && ce_late(s))) {
    return 0u;
  }
  u32 n = s->sym[f].arity, h = f + 1u, size = 1u;
  for (u32 j = 0u; j < n; j++) {
    h = h * 0x85ebca77u + arg[j];
    size += s->node[arg[j]].size;
  }
  h = (h * 0x9e3779b9u) & (2u * CE_NODES - 1u);
  while (s->index[h]) {
    CeNode *p = &s->node[s->index[h]];
    if (p->head == f && !memcmp(p->arg, arg, n * sizeof(u32))) {
      return s->index[h];
    }
    h = (h + 1u) & (2u * CE_NODES - 1u);
  }
  if (s->nodes + 1u >= CE_NODES) {
    s->stop = 1;
    return 0u;
  }
  u32 id = s->index[h] = ++s->nodes;
  CeNode *p = &s->node[id];
  *p = (CeNode){.head = f};
  memcpy(p->arg, arg, n * sizeof(u32));
  p->size = size > CE_PRINT ? CE_PRINT + 1u : size;
  return id;
}

static u32 ce_ground(CeState *s, Term t, const u32 *env) {
  if (term_tag(t) == TAG_FVR) {
    return env[term_ext(t)];
  }
  u32 arg[CE_ARITY];
  for (u32 j = 0u; j < term_ctr_n(t); j++) {
    arg[j] = ce_ground(s, term_ctr_at(t, j), env);
    if (!arg[j]) {
      return 0u;
    }
  }
  return ce_node(s, (u32)pc_ix_of(term_ext(t)), arg);
}

static int ce_match(CeState *s, Term t, u32 id, u32 *env) {
  if (term_tag(t) == TAG_FVR) {
    u32 x = term_ext(t);
    if (!env[x]) {
      env[x] = id;
    }
    return env[x] == id;
  }
  CeNode *p = &s->node[id];
  if (pc_lab_of((int)p->head) != term_ext(t)) {
    return 0;
  }
  for (u32 j = 0u; j < term_ctr_n(t); j++) {
    if (!ce_match(s, term_ctr_at(t, j), p->arg[j], env)) {
      return 0;
    }
  }
  return 1;
}

// A node records either a changed argument tuple or one rule at the root.
// A cycle or exhausted budget abandons the lane without making a claim.
static u32 ce_normal(CeState *s, u32 id, u32 depth) {
  CeNode *p = &s->node[id];
  if (!id || s->stop || depth > CE_DEPTH || p->normal == UINT32_MAX) {
    s->stop = 1;
    return 0u;
  }
  if (p->normal) {
    return p->normal;
  }
  p->normal = UINT32_MAX;
  u32 arg[CE_ARITY], changed = 0u;
  for (u32 j = 0u; j < s->sym[p->head].arity; j++) {
    arg[j] = ce_normal(s, p->arg[j], depth + 1u);
    if (!arg[j]) {
      return 0u;
    }
    changed |= arg[j] != p->arg[j];
  }
  if (changed) {
    p->next = ce_node(s, p->head, arg);
  } else {
    for (u32 i = s->sym[p->head].rules; i; i = s->row[i].next) {
      u32 env[CE_VARS] = {0};
      if (ce_match(s, s->row[i].lhs, id, env)) {
        p->rule = i;
        p->next = ce_ground(s, s->row[i].rhs, env);
        break;
      }
    }
  }
  p->normal = p->next ? ce_normal(s, p->next, depth + 1u) : id;
  return s->stop ? 0u : p->normal;
}

static void ce_trial(CeState *s, u32 i, const u32 *args) {
  CeRow *r = &s->row[i];
  u32 env[CE_VARS] = {0};
  for (u32 j = 0u; j < r->vars; j++) {
    env[r->var[j]] = args[j];
  }
  s->trials++;
  u32 lhs = ce_ground(s, r->lhs, env);
  u32 rhs = ce_ground(s, r->rhs, env);
  u32 a = ce_normal(s, lhs, 0u);
  u32 b = ce_normal(s, rhs, 0u);
  if (a && a == b && !s->stop) {
    s->hit = i;
    s->left = lhs;
    s->right = rhs;
  }
}

// Enumerate either a constructor's arguments (row zero) or a goal's
// variables. A term of size n uses only lists already built at sizes < n.
static void ce_tuple(CeState *s, u32 row, u32 f, u32 j, u32 left, u32 *args) {
  if (s->hit || s->stop || (!(++s->calls & 255u) && ce_late(s))) {
    return;
  }
  CeRow *r = &s->row[row];
  u32 n = row ? r->vars : s->sym[f].arity;
  if (j == n) {
    if (left) {
      return;
    }
    if (row) {
      ce_trial(s, row, args);
    } else {
      u32 id = ce_node(s, f, args);
      if (id) {
        u32 *head = &s->list[s->sort[ce_slot(f)]][s->node[id].size];
        s->node[id].link = *head;
        *head = id;
      }
    }
    return;
  }
  u32 remaining = n - j - 1u;
  if (left <= remaining) {
    return;
  }
  u32 sort = s->sort[row ? r->slot[r->var[j]] : ce_slot(f) + 1u + j];
  for (u32 m = remaining ? 1u : left; m <= left - remaining && m <= CE_COST; m++) {
    for (u32 a = s->list[sort][m]; a; a = s->node[a].link) {
      args[j] = a;
      ce_tuple(s, row, f, j + 1u, left - m, args);
      if (s->hit || s->stop) {
        return;
      }
    }
  }
}

static void ce_search(CeState *s) {
  u32 args[CE_VARS];
  int variable = 0;
  for (u32 i = 1u; i <= s->count; i++) {
    CeRow *r = &s->row[i];
    if (!r->goal) {
      continue;
    }
    if (!r->vars) {
      ce_trial(s, i, args);
      if (s->hit || s->stop) {
        return;
      }
    }
    for (u32 j = 0u; j < r->vars; j++) {
      s->need[s->sort[r->slot[r->var[j]]]] = 1u;
      variable = 1;
    }
  }
  if (!variable) {
    return;
  }
  int changed;
  do {
    changed = 0;
    for (u32 f = 0u; f < CE_SYMBOLS; f++) {
      if (!s->sym[f].seen || s->sym[f].rules || !s->need[s->sort[ce_slot(f)]]) {
        continue;
      }
      for (u32 j = 0u; j < s->sym[f].arity; j++) {
        u32 sort = s->sort[ce_slot(f) + 1u + j];
        changed |= !s->need[sort];
        s->need[sort] = 1u;
      }
    }
  } while (changed);
  for (u32 extra = 0u; extra < CE_COST && !ce_late(s); extra++) {
    for (u32 f = 0u; f < CE_SYMBOLS; f++) {
      if (s->sym[f].seen && !s->sym[f].rules && s->need[s->sort[ce_slot(f)]]) {
        ce_tuple(s, 0u, f, 0u, extra, args);
      }
    }
    for (u32 i = 1u; i <= s->count; i++) {
      CeRow *r = &s->row[i];
      if (r->goal && r->vars) {
        ce_tuple(s, i, 0u, 0u, r->vars + extra, args);
        if (s->hit || s->stop) {
          return;
        }
      }
    }
  }
}

static Term ce_term(CeState *s, u32 id) {
  CeNode *p = &s->node[id];
  if (p->term) {
    return p->term;
  }
  if (!id || p->size > CE_PRINT || s->stop) {
    return 0;
  }
  Term arg[CE_ARITY];
  u32 n = s->sym[p->head].arity;
  for (u32 j = 0u; j < n; j++) {
    arg[j] = ce_term(s, p->arg[j]);
    if (!arg[j]) {
      return 0;
    }
  }
  if (HEAP_NEXT + n + 4u >= s->limit) {
    return 0;
  }
  p->term = term_new_ctr(pc_lab_of((int)p->head), arg, n);
  return p->term;
}

static int ce_emit(CeState *s, u32 a, u32 b, int negative, int p, int q) {
  if (ce_late(s) || s->node[a].size + s->node[b].size > CE_PRINT) {
    return 0;
  }
  Term left = ce_term(s, a), right = ce_term(s, b);
  if (!left || !right || HEAP_NEXT + 6u >= s->limit) {
    return 0;
  }
  Term eq = term_new_ctr(FOL_LAB_EQ, (Term[]){left, right}, 2u);
  return unit_emit(s->fp, &s->steps, eq, negative, p, q);
}

// Advance by one certified rewrite. A root computation used in more
// than one context has a single proof of t = normal(t).
static u32 ce_step(CeState *s, u32 id, int *citation, u32 depth) {
  if (depth > CE_DEPTH || ce_late(s)) {
    return 0u;
  }
  CeNode *p = &s->node[id];
  u32 normal = ce_normal(s, id, 0u);
  if (!normal || normal == id) {
    return 0u;
  }
  if (!p->rule) {
    u32 args[CE_ARITY];
    u32 n = s->sym[p->head].arity;
    memcpy(args, p->arg, n * sizeof(u32));
    for (u32 j = 0u; j < n; j++) {
      if (s->node[args[j]].normal != args[j]) {
        args[j] = ce_step(s, args[j], citation, depth + 1u);
        return args[j] ? ce_node(s, p->head, args) : 0u;
      }
    }
    return 0u;
  }
  if (!p->proof) {
    u32 t = p->next;
    int parent = -(int)p->rule;
    if (t != normal) {
      parent = ce_emit(s, id, t, 0, parent, 0);
    }
    while (parent && t != normal) {
      int rule = 0;
      t = ce_step(s, t, &rule, depth + 1u);
      if (!t || !rule) {
        return 0u;
      }
      parent = ce_emit(s, id, t, 0, parent, rule);
    }
    p->proof = parent;
  }
  *citation = p->proof;
  return p->proof ? normal : 0u;
}

static int ce_replay(CeState *s) {
  u32 side[2] = {s->left, s->right};
  int parent = ce_emit(s, side[0], side[1], 1, -(int)s->hit, 0);
  for (u32 j = 0u; j < 2u; j++) {
    u32 normal = s->node[side[j]].normal;
    while (parent && side[0] != side[1] && side[j] != normal) {
      int rule = 0;
      side[j] = ce_step(s, side[j], &rule, 0u);
      if (!side[j] || !rule) {
        return 0;
      }
      parent = ce_emit(s, side[0], side[1], 1, parent, rule);
    }
  }
  return side[0] == side[1] && unit_empty(s->fp, parent);
}

static int constructor_search(FolClause **clauses, int count, double end) {
  if (count < 3 || count > CE_INPUT || !g_prov_on || !g_prov_cnf || g_prov_ncnf != count ||
      pc_nsyms > CE_SYMBOLS || g_fmb_typed) {
    return -1;
  }
  CeState *s = embedded_calloc(1u, sizeof *s);
  if (!s) {
    return 0;
  }
  s->end = end;
  s->count = (u32)count;
  s->limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  if (!ce_prepare(s, clauses)) {
    embedded_free(s);
    return -1;
  }
  s->node = embedded_malloc(CE_NODES * sizeof *s->node);
  s->index = embedded_calloc(2u * CE_NODES, sizeof *s->index);
  if (s->node && s->index) {
    ce_search(s);
  }
  char *out = NULL;
  size_t len = 0u;
  int ok = 0;
  if (s->hit && !ce_late(s) && (s->fp = open_memstream(&out, &len))) {
    prov_reset_emitted();
    fprintf(s->fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
    ok = ce_replay(s);
    fprintf(s->fp, "%% SZS output end Proof for %s\n", g_cli_probpath);
    ok = ok && !ferror(s->fp);
    if (fclose(s->fp) != 0 || !out || !len || ce_late(s)) {
      ok = 0;
    }
    prov_reset_emitted();
  }
  if (g_tptp_trace) {
    fprintf(stderr, "constructor: %u trials, %u nodes, %u steps, %zu bytes\n",
            s->trials, s->nodes, s->steps, len);
  }
  embedded_free(s->node);
  embedded_free(s->index);
  embedded_free(s);
  if (!ok) {
    embedded_free_stream_buffer(out);
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(out);
  return g_cli_prepass_proof != NULL;
}
