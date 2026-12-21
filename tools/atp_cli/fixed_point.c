// Derive a fixed point of an application F using the substitution and
// composition laws. Every head and every rule comes from an input clause.
enum { FIX_I, FIX_K, FIX_B, FIX_S, FIX_LAWS, FIX_GUARDS = 16 };

typedef struct {
  Term head;
  int row;
} FixedRule;

typedef struct {
  FixedRule law[FIX_LAWS];
  u32 app, steps;
  FolClause **clauses;
  FILE *fp;
} FixedPoint;

static int fixed_binary(Term t, u32 f) {
  return term_tag(t) == TAG_CTR && term_ext(t) == f && term_ctr_n(t) == 2u;
}

static int fixed_pair(Term t, u32 f, Term a, Term b) {
  return fixed_binary(t, f) && term_ctr_at(t, 0u) == a && term_ctr_at(t, 1u) == b;
}

static int fixed_law(Term lhs, Term rhs, u32 *app, Term *head) {
  if (term_tag(lhs) != TAG_CTR || term_ctr_n(lhs) != 2u) {
    return -1;
  }
  *app = term_ext(lhs);
  Term v[3];
  u32 n = 0u;
  while (fixed_binary(lhs, *app)) {
    if (n == 3u || term_tag(term_ctr_at(lhs, 1u)) != TAG_FVR) {
      return -1;
    }
    v[n++] = term_ctr_at(lhs, 1u);
    lhs = term_ctr_at(lhs, 0u);
  }
  *head = lhs;
  if (term_tag(lhs) != TAG_CTR) {
    return -1;
  }
  if (n == 1u && rhs == v[0]) {
    return FIX_I;
  }
  if (n == 2u && rhs == v[1] && v[0] != v[1]) {
    return FIX_K;
  }
  if (n != 3u || !fixed_binary(rhs, *app) || v[2] == v[1] || v[1] == v[0] || v[0] == v[2] ||
      !fixed_pair(term_ctr_at(rhs, 1u), *app, v[1], v[0])) {
    return -1;
  }
  Term l = term_ctr_at(rhs, 0u);
  if (l == v[2]) {
    return FIX_B;
  }
  return fixed_pair(l, *app, v[2], v[0]) ? FIX_S : -1;
}

// Use a single arbitrary parameter for the unused arguments of each
// head. The matcher below checks the actual instances, including any
// additional constraints shared by a head and an argument.
static Term fixed_head(Term t) {
  u32 size = 32u;
  if (!fmb_fde_fits(t, 0u, &size)) {
    return 0;
  }
  RewriteSubst sub;
  for (u32 j = 0u; j < REWRITE_MAX_VAR; j++) {
    sub.bindings[j] = term_new_fvr(0u);
  }
  return thvm_subst_apply_n(t, sub.bindings, REWRITE_MAX_VAR);
}

static Term fixed_op(u32 f, Term a, Term b) {
  return term_new_ctr(f, (Term[]){a, b}, 2u);
}

static Term fixed_instance(FixedPoint *s, int row, Term a, Term b) {
  if (!unit_original(s->clauses[row], row)) {
    return 0;
  }
  Term pattern = s->clauses[row]->lits[0].atom;
  for (u32 i = 0; i < 2u; i++) {
    Term eq = fixed_op(FOL_LAB_EQ, i ? b : a, i ? a : b);
    RewriteSubst sub = {{0}};
    if (thvm_match(pattern, eq, &sub)) {
      return eq;
    }
  }
  return 0;
}

static int fixed_instantiate(FixedPoint *s, int row, int neg, Term a, Term b) {
  Term eq = fixed_instance(s, row, a, b);
  return eq ? unit_emit(s->fp, &s->steps, eq, neg, -row - 1, 0) : 0;
}

static int fixed_rewrite(FixedPoint *s, int p, int law, Term a, Term b, Term lhs, Term rhs) {
  int row = s->law[law].row;
  if (!p || !fixed_instance(s, row, a, b)) {
    return 0;
  }
  return unit_emit(s->fp, &s->steps, fixed_op(FOL_LAB_EQ, lhs, rhs), 0, p, -row - 1);
}

// From Q(X) | Q(F X) and its negative counterpart, substitute the
// fixed point in each and contract the duplicate literal after rewriting.
static int fixed_polarity(FixedPoint *s, int row, int neg, Term a, Term b, int proof) {
  FolClause *c = s->clauses[row];
  if (!unit_original(c, row) || !prov_emit_input(s->fp, row)) {
    return 0;
  }
  u32 pred = term_ext(c->lits[0].atom);
  Term p = term_new_ctr(pred, &a, 1u);
  Term q = term_new_ctr(pred, &b, 1u);
  for (int i = 0; i < 2; i++) {
    FolLit lit[2] = {{.sign = (u8)neg, .atom = i ? q : p}, {.sign = (u8)neg, .atom = i ? p : q}};
    RewriteSubst sub = {{0}};
    if (!thvm_match(c->lits[0].atom, lit[0].atom, &sub) ||
        !thvm_match(c->lits[1].atom, lit[1].atom, &sub)) {
      continue;
    }
    FolClause inst = {lit, 2u}, unit = {&lit[i], 1u};
    char *text = prov_clause_text(&inst);
    char *result = prov_clause_text(&unit);
    if (text && result) {
      fprintf(s->fp, "cnf(fp%d,plain,%s,inference(instantiate,[status(thm)],[c%d])).\n"
                     "cnf(fq%d,plain,%s,inference(consequence,[status(thm)],[fp%d,dt%d])).\n",
              neg, text, row, neg, result, neg, proof);
    }
    int ok = text && result;
    embedded_free(text);
    embedded_free(result);
    return ok;
  }
  return 0;
}

static int fixed_prove(FixedPoint *s, Term f, int first, int second) {
  u32 a = s->app;
  Term sub = s->law[FIX_S].head, comp = s->law[FIX_B].head;
  Term id = s->law[FIX_I].head, k = s->law[FIX_K].head;
  // R = S (B F) I, hence R R = (B F R) (I R) = F (R (I R)) = F (R R).
  // If I is unavailable, the same construction works with S K K.
  if (!id) {
    id = fixed_op(a, fixed_op(a, sub, k), k);
  }
  Term bf = fixed_op(a, comp, f);
  Term r = fixed_op(a, fixed_op(a, sub, bf), id);
  Term rr = fixed_op(a, r, r), tgt = fixed_op(a, f, rr);
  Term ir = fixed_op(a, id, r);
  Term unfolded = fixed_op(a, fixed_op(a, bf, r), ir);
  Term via = fixed_op(a, f, fixed_op(a, r, ir));
  int p = fixed_instantiate(s, s->law[FIX_S].row, 0, rr, unfolded);
  p = fixed_rewrite(s, p, FIX_B, unfolded, via, rr, via);
  if (!s->law[FIX_I].head) {
    Term kr = fixed_op(a, k, r);
    Term kkr = fixed_op(a, kr, kr);
    Term mid = fixed_op(a, f, fixed_op(a, r, kkr));
    p = fixed_rewrite(s, p, FIX_S, ir, kkr, rr, mid);
    p = fixed_rewrite(s, p, FIX_K, kkr, r, rr, tgt);
  } else {
    p = fixed_rewrite(s, p, FIX_I, ir, r, rr, tgt);
  }
  if (!p) {
    return 0;
  }
  if (second < 0) {
    int neg = fixed_instantiate(s, first, 1, rr, tgt);
    return neg && unit_empty(s->fp, unit_emit(s->fp, &s->steps,
                                              fixed_op(FOL_LAB_EQ, rr, rr), 1, neg, p));
  }
  return fixed_polarity(s, first, 0, rr, tgt, p) && fixed_polarity(s, second, 1, rr, tgt, p) &&
         fprintf(s->fp, "cnf(fp_end,plain,$false,inference(resolution,[status(thm)],[fq0,fq1])).\n") > 0;
}

static int fixed_rules(FixedPoint *s, int count) {
  struct {
    u32 app;
    FixedRule law[FIX_LAWS];
  } group[FIX_GUARDS] = {0};
  int groups = 0;
  for (int i = 0; i < count; i++) {
    FolClause *c = s->clauses[i];
    if (!c || c->n_lits != 1u || c->lits[0].sign || !fol_atom_is_eq(c->lits[0].atom)) {
      continue;
    }
    Term t = c->lits[0].atom;
    for (u32 j = 0; j < 2u; j++) {
      u32 app;
      Term head;
      int kind = fixed_law(term_ctr_at(t, j), term_ctr_at(t, 1u - j), &app, &head);
      if (kind < 0) {
        continue;
      }
      int k = 0;
      while (k < groups && group[k].app != app) {
        k++;
      }
      if (k == groups) {
        if (groups == FIX_GUARDS) {
          continue;
        }
        group[groups++].app = app;
      }
      FixedRule *laws = group[k].law;
      if (!laws[kind].head) {
        laws[kind] = (FixedRule){fixed_head(head), i};
      }
      if (laws[FIX_S].head && laws[FIX_B].head && (laws[FIX_I].head || laws[FIX_K].head)) {
        s->app = app;
        memcpy(s->law, laws, sizeof s->law);
        return 1;
      }
    }
  }
  return 0;
}

static Term fixed_operator(u32 app, Term x, Term y) {
  if (term_tag(x) == TAG_FVR && fixed_binary(y, app) && term_ctr_at(y, 1u) == x) {
    Term op = term_ctr_at(y, 0u);
    return term_tag(op) == TAG_CTR ? op : 0;
  }
  return 0;
}

static int fixed_guard(FixedPoint *s, int count, double end) {
  struct {
    u32 pred;
    Term f;
    int row[2];
  } guard[FIX_GUARDS];
  int ng = 0, tried = 0;
  for (int i = 0; i < count; i++) {
    if (!(i & 255) && (cli_wall_now() >= end || embedded_abort_requested())) {
      return 0;
    }
    FolClause *c = s->clauses[i];
    if (!c || !c->n_lits || c->n_lits > 2u) {
      continue;
    }
    Term a = c->lits[0].atom, x, y;
    if (c->n_lits == 1u) {
      if (!c->lits[0].sign || !fol_atom_is_eq(a)) {
        continue;
      }
      x = term_ctr_at(a, 0u);
      y = term_ctr_at(a, 1u);
    } else {
      Term b = c->lits[1].atom;
      if (c->lits[0].sign != c->lits[1].sign || term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR ||
          term_ext(a) != term_ext(b) || term_ctr_n(a) != 1u || term_ctr_n(b) != 1u) {
        continue;
      }
      x = term_ctr_at(a, 0u);
      y = term_ctr_at(b, 0u);
    }
    Term op = fixed_operator(s->app, x, y);
    if (!op) {
      op = fixed_operator(s->app, y, x);
    }
    if (!op) {
      continue;
    }
    if (c->n_lits == 1u) {
      Term f = fixed_head(op);
      return f && fixed_prove(s, f, i, -1);
    }
    if (++tried > 2 * FIX_GUARDS) {
      break;
    }
    if (ng >= FIX_GUARDS) {
      continue;
    }
    Term f = fixed_head(op);
    if (!f) {
      continue;
    }
    int j = 0;
    while (j < ng && (guard[j].pred != term_ext(a) || !term_eq_struct(guard[j].f, f))) {
      j++;
    }
    if (j == ng) {
      guard[j].pred = term_ext(a);
      guard[j].f = f;
      guard[j].row[0] = guard[j].row[1] = -1;
      ng++;
    }
    guard[j].row[c->lits[0].sign != 0u] = i;
    if (guard[j].row[0] >= 0 && guard[j].row[1] >= 0) {
      return fixed_prove(s, f, guard[j].row[0], guard[j].row[1]);
    }
  }
  return 0;
}

static int fixed_point(FolClause **clauses, int count, double end) {
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  if (count < 4 || count > 32768 || !g_prov_on || !g_prov_cnf || g_prov_ncnf != count ||
      HEAP_NEXT + 65536u >= limit) {
    return -1;
  }
  FixedPoint s = {.clauses = clauses};
  if (!fixed_rules(&s, count)) {
    return -1;
  }
  char *out = NULL;
  size_t len = 0u;
  s.fp = open_memstream(&out, &len);
  if (!s.fp) {
    return 0;
  }
  prov_reset_emitted();
  fprintf(s.fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
  int ok = fixed_guard(&s, count, end);
  fprintf(s.fp, "%% SZS output end Proof for %s\n", g_cli_probpath);
  ok = ok && !ferror(s.fp);
  if (fclose(s.fp) != 0 || !out || !len || cli_wall_now() >= end || embedded_abort_requested()) {
    ok = 0;
  }
  prov_reset_emitted();
  if (!ok) {
    embedded_free_stream_buffer(out);
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(out);
  return g_cli_prepass_proof != NULL;
}
