// Match ground disequations against unit equations. A match with two
// different bindings for one variable needs an earlier proof that those
// bindings are equal. The final proof contains only ground instances.
enum { GJ_MAX_RULES = 128, GJ_MAX_PAIRS = 64, GJ_NAMES = 128, GJ_CHUNK = 192 };

typedef struct {
  Term a, b;
  int row;
} GjEdge;

typedef struct {
  GjEdge rule[GJ_MAX_RULES], eq[GJ_MAX_PAIRS];
  u32 nrules, count, work;
  double end;
  int stop;
} GjSearch;

typedef struct {
  Term term[GJ_NAMES], name[GJ_NAMES];
  FILE *fp;
  u64 limit;
  u32 names, fresh;
} GjProof;

static int gj_walk(GjSearch *s, Term a, Term b, u32 depth);

static int gj_bind(GjSearch *s, Term x, Term y, GjEdge r, u32 depth) {
  RewriteSubst l = {{0}}, h = {{0}};
  if (!thvm_match(r.a, x, &l) || !thvm_match(r.b, y, &h)) {
    return 0;
  }
  u32 mark = s->count;
  for (u32 j = 0u; j < REWRITE_MAX_VAR; j++) {
    Term u = l.bindings[j], v = h.bindings[j];
    if (u && v && !term_eq_struct(u, v) &&
        (u == x || v == y || !gj_walk(s, u, v, depth + 1u))) {
      s->count = mark;
      return 0;
    }
  }
  if (s->count >= GJ_MAX_PAIRS) {
    s->count = mark;
    return 0;
  }
  s->eq[s->count++] = (GjEdge){x, y, r.row};
  return 1;
}

static int gj_walk(GjSearch *s, Term a, Term b, u32 depth) {
  if (s->stop || depth >= 128u || (!(++s->work & 255u) &&
      (cli_wall_now() >= s->end || embedded_abort_requested()))) {
    s->stop = 1;
    return 0;
  }
  if (a == b) {
    return 1;
  }
  if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR) {
    return 0;
  }
  for (u32 j = 0u; j < s->count; j++) {
    GjEdge e = s->eq[j];
    if ((term_eq_struct(a, e.a) && term_eq_struct(b, e.b)) ||
        (term_eq_struct(b, e.a) && term_eq_struct(a, e.b))) {
      return 1;
    }
  }
  if (term_ext(a) == term_ext(b) && term_ctr_n(a) == term_ctr_n(b)) {
    u32 mark = s->count, j = 0u;
    while (j < term_ctr_n(a) && gj_walk(s, term_ctr_at(a, j), term_ctr_at(b, j), depth + 1u)) {
      j++;
    }
    if (j == term_ctr_n(a)) {
      return 1;
    }
    s->count = mark;
  }
  for (u32 i = 0u; i < s->nrules && !s->stop; i++) {
    GjEdge r = s->rule[i];
    for (u32 k = 0u; k < 2u; k++) {
      Term x = k ? b : a, y = k ? a : b;
      if ((term_tag(r.a) == TAG_CTR && term_ext(x) != term_ext(r.a)) ||
          (term_tag(r.b) == TAG_CTR && term_ext(y) != term_ext(r.b))) {
        continue;
      }
      if (gj_bind(s, x, y, r, depth)) {
        return 1;
      }
    }
  }
  return 0;
}

// Introduce a name only for a block still large after naming its
// children. Every definition is ground and uses only earlier names.
static Term gj_fold(GjProof *p, Term t, u32 depth) {
  u32 left = GJ_CHUNK;
  if (fmb_fde_fits(t, 0u, &left)) {
    return t;
  }
  for (u32 j = 0u; j < p->names; j++) {
    if (term_eq_struct(p->term[j], t)) {
      return p->name[j];
    }
  }
  if (depth >= 128u || term_tag(t) != TAG_CTR || term_ctr_n(t) > REWRITE_MAX_ARITY) {
    return 0;
  }
  Term arg[REWRITE_MAX_ARITY];
  u32 n = term_ctr_n(t);
  for (u32 j = 0u; j < n; j++) {
    arg[j] = gj_fold(p, term_ctr_at(t, j), depth + 1u);
    if (!arg[j]) {
      return 0;
    }
  }
  if (HEAP_NEXT + n + 16u >= p->limit) {
    return 0;
  }
  Term body = term_new_ctr(term_ext(t), arg, n);
  left = GJ_CHUNK;
  if (fmb_fde_fits(body, 0u, &left)) {
    return body;
  }
  if (p->names == GJ_NAMES) {
    return 0;
  }
  char name[32];
  do {
    if (p->fresh == 32768u) {
      return 0;
    }
    snprintf(name, sizeof name, "gj%u", p->fresh++);
  } while (pc_lookup(name) != PC_NOT_FOUND);
  u32 lab = pc_intern(name);
  if (lab == PC_NOT_FOUND || lab >= FOL_LAB_TSEITIN_BASE) {
    return 0;
  }
  Term def = term_new_ctr(lab, NULL, 0u);
  Term eq = term_new_ctr(FOL_LAB_EQ, (Term[]){def, body}, 2u);
  FolLit lit = {.atom = eq};
  char *text = prov_clause_text(&(FolClause){&lit, 1u});
  if (!text) {
    return 0;
  }
  fprintf(p->fp, "cnf(ga%u,axiom,%s,introduced(definition,[new_symbols(definition,[%s])])).\n",
          p->names, text, name);
  embedded_free(text);
  p->term[p->names] = t;
  p->name[p->names++] = def;
  return def;
}

// Pick the left binding wherever possible. For a variable found only
// on the right, the right binding is the unconstrained witness.
static Term gj_instance(GjProof *p, GjEdge e, Term rule) {
  RewriteSubst l = {{0}}, h = {{0}};
  if (!thvm_match(term_ctr_at(rule, 0u), e.a, &l) ||
      !thvm_match(term_ctr_at(rule, 1u), e.b, &h)) {
    return 0;
  }
  for (u32 j = 0u; j < REWRITE_MAX_VAR; j++) {
    Term u = l.bindings[j] ? l.bindings[j] : h.bindings[j];
    if (u) {
      l.bindings[j] = gj_fold(p, u, 0u);
      if (!l.bindings[j]) {
        return 0;
      }
    }
  }
  if (HEAP_NEXT + 4096u >= p->limit) {
    return 0;
  }
  return thvm_subst_apply(rule, &l);
}

static int gj_proof(GjSearch *s, FolClause **clauses, int goal) {
  char *out = NULL;
  size_t len = 0u;
  FILE *fp = open_memstream(&out, &len);
  if (!fp) {
    return 0;
  }
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  int nsyms = pc_nsyms;
  GjProof p = {.fp = fp, .limit = limit};
  prov_reset_emitted();
  fprintf(fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
  int ok = prov_emit_input(fp, goal);
  u32 steps = 0u;
  for (u32 i = 0u; i < s->count && ok; i++) {
    GjEdge e = s->eq[i];
    if (HEAP_NEXT + 6u >= limit || cli_wall_now() >= s->end || embedded_abort_requested()) {
      ok = 0;
      break;
    }
    Term t = gj_instance(&p, e, clauses[e.row]->lits[0].atom);
    ok = unit_emit(fp, &steps, t, 0, -e.row - 1, 0) != 0;
  }
  if (ok) {
    fprintf(fp, "cnf(gj_end,plain,$false,inference(consequence,[status(thm)],[c%d", goal);
    for (u32 i = 0u; i < p.names; i++) {
      fprintf(fp, ",ga%u", i);
    }
    for (u32 i = 1u; i <= steps; i++) {
      fprintf(fp, ",dt%u", i);
    }
    fprintf(fp, "])).\n%% SZS output end Proof for %s\n", g_cli_probpath);
  }
  ok = ok && !ferror(fp);
  if (fclose(fp) != 0 || !out || !len || cli_wall_now() >= s->end || embedded_abort_requested()) {
    ok = 0;
  }
  prov_reset_emitted();
  pc_sym_truncate(nsyms);
  if (!ok) {
    embedded_free_stream_buffer(out);
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(out);
  return g_cli_prepass_proof != NULL;
}

static int ground_join(FolClause **clauses, int count, double end) {
  if (!g_prov_on || !g_prov_cnf || g_prov_ncnf != count || count < 2 || count > 2048) {
    return -1;
  }
  GjSearch s = {.end = end};
  for (int i = 0; i < count && s.nrules < GJ_MAX_RULES; i++) {
    FolClause *c = clauses[i];
    if (!c || c->n_lits != 1u || c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom)) {
      continue;
    }
    Term t = c->lits[0].atom;
    u32 left = 512u;
    if (term_ext(t) == FOL_LAB_EQ && fmb_fde_fits(t, 0u, &left) &&
        (g_prov_cnf[i].original_unit || unit_original(c, i))) {
      s.rule[s.nrules++] = (GjEdge){term_ctr_at(t, 0u), term_ctr_at(t, 1u), i};
    }
  }
  for (int i = 0; i < count && s.nrules && !s.stop; i++) {
    FolClause *c = clauses[i];
    if (!c || c->n_lits != 1u || !c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom)) {
      continue;
    }
    Term t = c->lits[0].atom;
    s.count = 0u;
    if (term_ext(t) == FOL_LAB_EQ && cnf_term_is_ground(t, 0u) &&
        gj_walk(&s, term_ctr_at(t, 0u), term_ctr_at(t, 1u), 0u) && s.count &&
        (g_prov_cnf[i].original_unit || unit_original(c, i))) {
      return gj_proof(&s, clauses, i);
    }
  }
  return 0;
}
