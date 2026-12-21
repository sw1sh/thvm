// Match a ground disequation against equations. A match with two
// different bindings for one variable needs an earlier proof that those
// bindings are equal. The final proof contains only ground instances.
enum { GJ_MAX_RULES = 128, GJ_MAX_PAIRS = 64, GJ_NAMES = 128, GJ_CHUNK = 192 };

typedef struct {
  Term a, b;
  int row;
  u8 choice;
} GjEdge;

typedef struct {
  Term name, body;
  int row;
  u8 used;
} GjAlias;

typedef struct {
  GjEdge rule[GJ_MAX_RULES], eq[GJ_MAX_PAIRS];
  GjAlias alias[GJ_MAX_RULES];
  u32 nrules, count, work, nalias;
  double end;
  int stop;
} GjSearch;

typedef struct {
  Term term[GJ_NAMES], name[GJ_NAMES];
  FILE *fp;
  u64 limit;
  u32 names, fresh;
} GjProof;

// Expose one application at a time. Even mutually recursive ground
// equations need no global expansion. The final conflict cites them.
static Term gj_open(GjSearch *s, Term t) {
  if (term_tag(t) == TAG_CTR && term_ctr_n(t) == 0u) {
    for (u32 j = 0u; j < s->nalias; j++) {
      if (term_ext(s->alias[j].name) == term_ext(t)) {
        s->alias[j].used = 1u;
        return s->alias[j].body;
      }
    }
  }
  return t;
}

static int gj_match(GjSearch *s, Term pattern, Term t, RewriteSubst *sub) {
  if (!s->nalias || term_tag(pattern) != TAG_CTR || !term_ctr_n(pattern)) {
    return thvm_match(pattern, t, sub);
  }
  t = gj_open(s, t);
  if (term_tag(t) != TAG_CTR || term_ext(t) != term_ext(pattern) ||
      term_ctr_n(t) != term_ctr_n(pattern)) {
    return 0;
  }
  for (u32 i = 0u; i < term_ctr_n(pattern); i++) {
    if (!gj_match(s, term_ctr_at(pattern, i), term_ctr_at(t, i), sub)) {
      return 0;
    }
  }
  return 1;
}

static int gj_walk(GjSearch *s, Term a, Term b, u32 depth);

static int gj_bind(GjSearch *s, Term x, Term y, GjEdge r, u32 depth) {
  RewriteSubst l = {{0}}, h = {{0}};
  if (!gj_match(s, r.a, x, &l) || !gj_match(s, r.b, y, &h)) {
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
  s->eq[s->count++] = (GjEdge){x, y, r.row, r.choice};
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
  a = gj_open(s, a);
  b = gj_open(s, b);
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
static Term gj_fold(GjProof *p, Term t, u32 depth, int keep_head) {
  u32 left = GJ_CHUNK;
  if (fmb_fde_fits(t, 0u, &left)) {
    return t;
  }
  for (u32 j = 0u; !keep_head && j < p->names; j++) {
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
    arg[j] = gj_fold(p, term_ctr_at(t, j), depth + 1u, 0);
    if (!arg[j]) {
      return 0;
    }
  }
  if (HEAP_NEXT + n + 16u >= p->limit) {
    return 0;
  }
  Term body = term_new_ctr(term_ext(t), arg, n);
  left = GJ_CHUNK;
  if (keep_head || fmb_fde_fits(body, 0u, &left)) {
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
static int gj_instance(GjProof *p, GjSearch *s, GjEdge e, FolClause *input, u32 *steps) {
  u32 k = e.choice ? e.choice - 1u : 0u;
  Term rule = input->lits[k].atom;
  RewriteSubst l = {{0}}, h = {{0}};
  if (!gj_match(s, term_ctr_at(rule, 0u), e.a, &l) ||
      !gj_match(s, term_ctr_at(rule, 1u), e.b, &h)) {
    return 0;
  }
  for (u32 j = 0u; j < REWRITE_MAX_VAR; j++) {
    Term u = l.bindings[j] ? l.bindings[j] : h.bindings[j];
    if (u) {
      // Keep the outer application visible to the congruence test.
      l.bindings[j] = gj_fold(p, e.choice ? gj_open(s, u) : u, 0u, e.choice);
      if (!l.bindings[j]) {
        return 0;
      }
    }
  }
  if (HEAP_NEXT + 4096u >= p->limit) {
    return 0;
  }
  Term target = thvm_subst_apply(rule, &l);
  if (!e.choice) {
    return unit_emit(p->fp, steps, target, 0, -e.row - 1, 0);
  }
  // From (G | E) infer E only when congruence proves G implies E.
  Term guard = thvm_subst_apply(input->lits[1u - k].atom, &l);
  FolLit pair[2];
  pair[k] = (FolLit){.atom = target};
  pair[1u - k] = (FolLit){.atom = guard, .sign = 1u};
  if (!cnf_term_is_ground(guard, 0u) || !cnf_term_is_ground(target, 0u) ||
      !fol_scc_tautology(&(FolClause){pair, 2u})) {
    return 0;
  }
  pair[1u - k].sign = 0u;
  int row = unit_clause(p->fp, steps, &(FolClause){pair, 2u}, "instantiate", -e.row - 1, 0);
  return row ? unit_clause(p->fp, steps, &(FolClause){pair + k, 1u}, "consequence", row, 0) : 0;
}

static int gj_proof(GjSearch *s, FolClause **clauses, int goal, int horn, Term denial) {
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
  int source = -goal - 1;
  if (ok && horn >= 0) {
    FolLit lit = {.atom = denial, .sign = 1u};
    source = unit_clause(fp, &steps, &(FolClause){&lit, 1u}, "resolution", source, -horn - 1);
    ok = source != 0;
  }
  int parent[GJ_MAX_PAIRS];
  for (u32 i = 0u; i < s->count && ok; i++) {
    GjEdge e = s->eq[i];
    if (HEAP_NEXT + 6u >= limit || cli_wall_now() >= s->end || embedded_abort_requested()) {
      ok = 0;
      break;
    }
    parent[i] = gj_instance(&p, s, e, clauses[e.row], &steps);
    ok = parent[i] != 0;
  }
  for (u32 i = 0u; ok && i < s->nalias; i++) {
    if (s->alias[i].used) {
      ok = prov_emit_input(fp, s->alias[i].row);
    }
  }
  if (ok) {
    fputs("cnf(gj_end,plain,$false,inference(consequence,[status(thm)],[", fp);
    unit_ref(fp, source);
    for (u32 i = 0u; i < p.names; i++) {
      fprintf(fp, ",ga%u", i);
    }
    for (u32 i = 0u; i < s->nalias; i++) {
      if (s->alias[i].used) {
        fprintf(fp, ",c%d", s->alias[i].row);
      }
    }
    for (u32 i = 0u; i < s->count; i++) {
      fprintf(fp, ",dt%d", parent[i]);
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

// A denied predicate can expose a ground disequation by resolution.
// Rewrite each application once per sweep. The two sides need not
// have normal forms.
static Term gj_sweep(GjSearch *s, Term t, u64 limit, u32 depth) {
  if (term_tag(t) != TAG_CTR || depth > 64u || term_ctr_n(t) > REWRITE_MAX_ARITY ||
      ++s->work > 32768u || (!(s->work & 63u) &&
      (cli_wall_now() >= s->end || embedded_abort_requested()))) {
    return 0;
  }
  u32 n = term_ctr_n(t);
  if (!n || s->count == GJ_MAX_PAIRS) {
    return t;
  }
  Term kids[REWRITE_MAX_ARITY];
  int changed = 0;
  for (u32 j = 0u; j < n; j++) {
    Term u = term_ctr_at(t, j);
    kids[j] = gj_sweep(s, u, limit, depth + 1u);
    if (!kids[j]) {
      return 0;
    }
    changed |= kids[j] != u;
  }
  if (HEAP_NEXT + 4096u >= limit) {
    return 0;
  }
  if (changed) {
    t = term_new_ctr(term_ext(t), kids, n);
  }
  for (u32 j = 0u; j < s->count; j++) {
    if (term_eq_struct(s->eq[j].a, t)) {
      return s->eq[j].b;
    }
  }
  for (u32 j = 0u; j < s->nrules && s->count < GJ_MAX_PAIRS; j++) {
    GjEdge rule = s->rule[j];
    if (rule.choice || term_tag(rule.a) != TAG_CTR || term_ext(rule.a) != term_ext(t)) {
      continue;
    }
    RewriteSubst sub = {{0}};
    if (!thvm_match(rule.a, t, &sub)) {
      continue;
    }
    u64 mark = HEAP_NEXT;
    Term rhs = thvm_subst_apply(rule.b, &sub);
    u32 budget = 2048u;
    if (!fmb_fde_fits(rhs, 0u, &budget) || !cnf_term_is_ground(rhs, 0u) || term_eq_struct(t, rhs)) {
      HEAP_NEXT = mark;
      continue;
    }
    s->eq[s->count++] = (GjEdge){t, rhs, rule.row, 0u};
    return rhs;
  }
  return t;
}

static int gj_reductions(GjSearch *s, Term denied, u64 limit) {
  Term a = term_ctr_at(denied, 0u), b = term_ctr_at(denied, 1u);
  FolLit test[GJ_MAX_PAIRS + 1u] = {{.atom = denied}};
  s->count = 0u;
  for (u32 k = 0u; k < GJ_MAX_PAIRS && s->count < GJ_MAX_PAIRS; k++) {
    u32 start = s->count;
    Term x = gj_sweep(s, a, limit, 0u);
    Term y = x ? gj_sweep(s, b, limit, 0u) : 0;
    if (!y || (x == a && y == b) || HEAP_NEXT + 4096u >= limit ||
        cli_wall_now() >= s->end || embedded_abort_requested()) {
      break;
    }
    // Intern all terms before merging classes. A later instance may
    // introduce another parent of an already merged pair.
    for (u32 j = start; j < s->count; j++) {
      Term sides[] = {s->eq[j].a, s->eq[j].b};
      test[j + 1u] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, sides, 2u), .sign = 1u};
    }
    if (s->count > start && fol_scc_tautology(&(FolClause){test, s->count + 1u})) {
      return 1;
    }
    a = x;
    b = y;
  }
  return 0;
}

static int gj_horn(GjSearch *s, FolClause **clauses, int count) {
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  s->nalias = s->work = 0u;
  for (int i = 0; i < count; i++) {
    FolClause *goal = clauses[i];
    if (!goal || goal->n_lits != 1u || !goal->lits[0].sign || fol_atom_is_eq(goal->lits[0].atom)) {
      continue;
    }
    Term atom = goal->lits[0].atom;
    u32 left = 512u;
    if (!fmb_fde_fits(atom, 0u, &left) || !cnf_term_is_ground(atom, 0u) ||
        !(g_prov_cnf[i].original_unit || unit_original(goal, i))) {
      continue;
    }
    for (int j = 0; j < count; j++) {
      FolClause *c = clauses[j];
      if (!c || c->n_lits != 2u) {
        continue;
      }
      u32 k = c->lits[0].sign ? 1u : 0u;
      FolLit pos = c->lits[k], neg = c->lits[1u - k];
      left = 512u;
      RewriteSubst sub = {{0}};
      if (pos.sign || !neg.sign || term_ext(neg.atom) != FOL_LAB_EQ ||
          !fmb_fde_fits(pos.atom, 0u, &left) || !fmb_fde_fits(neg.atom, 0u, &left) ||
          !thvm_match(pos.atom, atom, &sub) || !unit_original(c, j)) {
        continue;
      }
      if (HEAP_NEXT + 4096u >= limit || cli_wall_now() >= s->end || embedded_abort_requested()) {
        return 0;
      }
      u64 mark = HEAP_NEXT;
      Term denied = thvm_subst_apply(neg.atom, &sub);
      left = 2048u;
      int ok = fmb_fde_fits(denied, 0u, &left) && cnf_term_is_ground(denied, 0u) &&
               gj_reductions(s, denied, limit) && gj_proof(s, clauses, i, j, denied);
      HEAP_NEXT = mark;
      if (ok) {
        return 1;
      }
    }
  }
  return 0;
}

static int ground_join(FolClause **clauses, int count, double end) {
  if (!g_prov_on || !g_prov_cnf || g_prov_ncnf != count || count < 2 || count > 2048) {
    return -1;
  }
  GjSearch s = {.end = end};
  for (int i = 0; i < count && s.nrules < GJ_MAX_RULES; i++) {
    FolClause *c = clauses[i];
    if (!c || (c->n_lits != 1u && c->n_lits != 2u)) {
      continue;
    }
    u32 left = 512u, k = 0u;
    if (c->n_lits == 2u) {
      // The guard is a positive equation between variables. Both
      // variables must receive ground values from the matched side.
      while (k < 2u) {
        FolLit g = c->lits[1u - k];
        if (!g.sign && term_ext(g.atom) == FOL_LAB_EQ &&
            term_tag(term_ctr_at(g.atom, 0u)) == TAG_FVR &&
            term_tag(term_ctr_at(g.atom, 1u)) == TAG_FVR) {
          break;
        }
        k++;
      }
      if (k == 2u) {
        continue;
      }
    }
    Term t = c->lits[k].atom;
    if (c->lits[k].sign || term_ext(t) != FOL_LAB_EQ || !fmb_fde_fits(t, 0u, &left) ||
        !(g_prov_cnf[i].original_unit || unit_original(c, i))) {
      continue;
    }
    Term a = term_ctr_at(t, 0u), b = term_ctr_at(t, 1u);
    u8 choice = c->n_lits == 2u ? (u8)(k + 1u) : 0u;
    s.rule[s.nrules++] = (GjEdge){a, b, i, choice};
    if (!choice && term_tag(a) == TAG_CTR && term_tag(b) == TAG_CTR &&
        (!term_ctr_n(a) != !term_ctr_n(b)) && cnf_term_is_ground(t, 0u)) {
      s.alias[s.nalias++] = term_ctr_n(a) ? (GjAlias){b, a, i, 0u} : (GjAlias){a, b, i, 0u};
    }
  }
  for (int i = 0; i < count && s.nrules && !s.stop; i++) {
    FolClause *c = clauses[i];
    if (!c || c->n_lits != 1u || !c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom)) {
      continue;
    }
    Term t = c->lits[0].atom;
    s.count = 0u;
    for (u32 j = 0u; j < s.nalias; j++) {
      s.alias[j].used = 0u;
    }
    if (term_ext(t) == FOL_LAB_EQ && cnf_term_is_ground(t, 0u) &&
        gj_walk(&s, term_ctr_at(t, 0u), term_ctr_at(t, 1u), 0u) && s.count &&
        (g_prov_cnf[i].original_unit || unit_original(c, i))) {
      return gj_proof(&s, clauses, i, -1, 0);
    }
  }
  return count <= 64 && s.nrules && !s.stop ? gj_horn(&s, clauses, count) : 0;
}
