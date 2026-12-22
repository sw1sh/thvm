// Follow two equal integer indices through named ground applications.
// Search forward, then derive disequalities backwards from the last read.
#define CNF_SMT_CHAIN_DEPTH 3u
typedef struct {
  const CnfSmtFun *apps;
  const FolLit    *lits;
  const u32       *ids;
  u32              na, n, budget;
  u32              bound[2];
  u8               successor;
  u32              rows[CNF_SMT_CHAIN_DEPTH][2];
  Term             pair[CNF_SMT_CHAIN_DEPTH + 1u][2];
} CnfSmtChain;

static Term cnf_smt_chain_other(FolLit l, Term x) {
  if (!fol_atom_is_eq(l.atom)) {
    return 0;
  }
  Term a = term_ctr_at(l.atom, 0u), b = term_ctr_at(l.atom, 1u);
  return term_eq_struct(a, x) ? b : term_eq_struct(b, x) ? a : 0;
}

static void cnf_smt_chain_close(CnfState *s, CnfSmtChain *c, u32 depth, u32 distinct, u32 alias) {
  u32 start = s->n;
  i32 prev = (i32)distinct;
  FolLit neq = {0};
  for (u32 j = depth + 1u; j-- > 0u;) {
    if (j == depth && alias == FOL_NO_PARENT) {
      continue;
    }
    u32 a = j == depth ? alias : c->rows[j][0];
    u32 b = j == depth ? FOL_NO_PARENT : c->rows[j][1];
    u32 eq = fol_sorted() ? fol_head_sort(term_ext(c->pair[j][0])) : FOL_LAB_EQ;
    neq = (FolLit){.atom = (eq == FOL_SORT_UNKNOWN) ? 0 : term_new_ctr(eq, c->pair[j], 2u), .sign = 1u};
    FolInference rule = j == depth && c->successor ? FOL_INF_ARITH : FOL_INF_CC;
    prev = (neq.atom == 0) ? -1 : cnf_smt_fun_proof(s, rule, a, b, (u32)prev, neq);
    if (prev < 0) {
      for (u32 k = start; k < s->n; k++) {
        if (s->clauses[k]) {
          cnf_retire(s, k);
        }
      }
      return;
    }
  }
  u32 i = c->bound[0], j = c->bound[1];
  FolLit lits[] = {c->lits[i], c->lits[j], neq};
  u32 ids[] = {c->ids[i], c->ids[j], (u32)prev};
  const char *trace = getenv("THVM_FOL_TRACE_GIVEN");
  if (trace && trace[0] && trace[0] != '0') {
    fprintf(stderr, "[TG] model congruence chain: step=%u model=%u bounds=%u,%u",
            s->step, s->model_epoch, ids[0], ids[1]);
    for (u32 j = 0u; j < depth; j++) {
      fprintf(stderr, " apps=%u,%u", c->rows[j][0], c->rows[j][1]);
    }
    if (alias != FOL_NO_PARENT) {
      fprintf(stderr, c->successor ? " successor=%u" : " alias=%u", alias);
    }
    fprintf(stderr, " distinct=%u result=%u\n", distinct, ids[2]);
  }
  s->smt_nested_used = 1u;
  cnf_arith_close(s, lits, ids, (u32[]){0u, 1u, 2u}, 3u, 1u);
}

// x = z + 1 and not(z < y) imply x != y.
static u8 cnf_smt_chain_successor(CnfState *s, CnfSmtChain *c, u32 depth) {
  Term *pair = c->pair[depth];
  if (!g_fol_ar_hooks.integer_only && (!cnf_smt_int_term(s->smt_ints, pair[0], 0) ||
                                       !cnf_smt_int_term(s->smt_ints, pair[1], 0))) {
    return 0u;
  }
  for (u32 i = 1u; i <= c->n; i++) {
    Term atom = c->lits[i].atom;
    if (c->lits[i].sign || !fol_atom_is_eq(atom)) {
      continue;
    }
    for (u32 side = 0u; side < 2u; side++) {
      Term sum = cnf_smt_chain_other(c->lits[i], pair[side]);
      const FolArSym *op = sum ? fol_ar_sym_of(sum) : NULL;
      if (!op || op->kind != FOL_AR_K_OP || op->s != FOL_AR_INT ||
          op->op != FOL_AR_SUM || term_ctr_n(sum) != 2u) {
        continue;
      }
      Term z = term_ctr_at(sum, 0u);
      const FolArNum *one = fol_ar_num_of(term_ctr_at(sum, 1u));
      if (!one || one->s != FOL_AR_INT || one->n != 1 || one->d != 1 ||
          (!g_fol_ar_hooks.integer_only && !cnf_smt_int_term(s->smt_ints, z, 0))) {
        continue;
      }
      for (u32 j = 1u; j <= c->n; j++) {
        Term less = c->lits[j].atom;
        if (c->lits[j].sign && term_ext(less) == term_ext(c->lits[c->bound[0]].atom) &&
            term_ctr_n(less) == 2u && term_eq_struct(term_ctr_at(less, 0u), z) &&
            term_eq_struct(term_ctr_at(less, 1u), pair[1u - side])) {
          c->successor = 1u;
          cnf_smt_chain_close(s, c, depth, c->ids[j], c->ids[i]);
          return 1u;
        }
      }
    }
  }
  return 0u;
}

static u8 cnf_smt_chain_walk(CnfState *s, CnfSmtChain *c, u32 depth) {
  Term *pair = c->pair[depth];
  if (cnf_wall_fired()) {
    s->status = ATP_ABORTED;
    return 1u;
  }
  if (depth) {
    for (u32 i = 1u; i <= c->n; i++) {
      if (!c->lits[i].sign || !fol_atom_is_eq(c->lits[i].atom)) {
        continue;
      }
      for (u32 side = 0u; side < 2u; side++) {
        Term other = cnf_smt_chain_other(c->lits[i], pair[side]);
        if (!other) {
          continue;
        }
        Term target = pair[1u - side];
        if (term_eq_struct(other, target)) {
          cnf_smt_chain_close(s, c, depth, c->ids[i], FOL_NO_PARENT);
          return 1u;
        }
        for (u32 k = 1u; k <= c->n; k++) {
          Term value = c->lits[k].sign ? 0 : cnf_smt_chain_other(c->lits[k], target);
          if (value && term_eq_struct(value, other)) {
            cnf_smt_chain_close(s, c, depth, c->ids[i], c->ids[k]);
            return 1u;
          }
        }
      }
    }
  }
  if (depth && s->smt_fun == 8u && cnf_smt_chain_successor(s, c, depth)) {
    return 1u;
  }
  if (depth == CNF_SMT_CHAIN_DEPTH) {
    return 0u;
  }
  for (u32 i = 0u; i < c->na; i++) {
    const CnfSmtFun *a = &c->apps[i];
    u8 hit = 0u;
    for (u32 k = 0u; k < term_ctr_n(a->app); k++) {
      Term arg = term_ctr_at(a->app, k);
      if (term_eq_struct(arg, pair[0]) || term_eq_struct(arg, pair[1])) {
        hit = 1u;
        break;
      }
    }
    if (!hit) {
      continue;
    }
    for (u32 j = i + 1u; j < c->na; j++) {
      if (!c->budget) {
        return 0u;
      }
      c->budget--;
      const CnfSmtFun *b = &c->apps[j];
      if (a->id == b->id || term_ext(a->app) != term_ext(b->app)) {
        continue;
      }
      int k = cnf_smt_pred_diff(a->app, b->app);
      if (k < 0 || term_eq_struct(a->value, b->value)) {
        continue;
      }
      Term x = term_ctr_at(a->app, k), y = term_ctr_at(b->app, k);
      if (!(term_eq_struct(x, pair[0]) && term_eq_struct(y, pair[1])) &&
          !(term_eq_struct(y, pair[0]) && term_eq_struct(x, pair[1]))) {
        continue;
      }
      c->rows[depth][0] = a->id;
      c->rows[depth][1] = b->id;
      c->pair[depth + 1u][0] = a->value;
      c->pair[depth + 1u][1] = b->value;
      if (cnf_smt_chain_walk(s, c, depth + 1u)) {
        return 1u;
      }
    }
  }
  return 0u;
}

static u8 cnf_smt_chain(CnfState *s, const CnfSmtFun *apps, u32 na,
                        const FolLit *lits, const u32 *ids, u32 n) {
  CnfSmtChain chain = {.apps = apps, .na = na, .lits = lits, .ids = ids,
                       .n = n, .budget = CNF_AR_CAND * CNF_AR_CAND};
  for (u32 i = 1u; i < n && chain.budget; i++) {
    Term a = lits[i].atom;
    const FolArSym *op = fol_ar_sym_of(a);
    if (!lits[i].sign || !op || op->kind != FOL_AR_K_OP || op->op != FOL_AR_LESS ||
        op->s != FOL_AR_INT || term_ctr_n(a) != 2u) {
      continue;
    }
    Term x = term_ctr_at(a, 0u), y = term_ctr_at(a, 1u);
    if (term_eq_struct(x, y) || (!g_fol_ar_hooks.integer_only &&
        (!cnf_smt_int_term(s->smt_ints, x, 0) || !cnf_smt_int_term(s->smt_ints, y, 0)))) {
      continue;
    }
    for (u32 j = i + 1u; j <= n; j++) {
      Term b = lits[j].atom;
      if (!lits[j].sign || term_ext(b) != term_ext(a) || term_ctr_n(b) != 2u ||
          !term_eq_struct(x, term_ctr_at(b, 1u)) || !term_eq_struct(y, term_ctr_at(b, 0u))) {
        continue;
      }
      chain.bound[0] = i;
      chain.bound[1] = j;
      chain.pair[0][0] = x;
      chain.pair[0][1] = y;
      if (cnf_smt_chain_walk(s, &chain, 0u)) {
        return 1u;
      }
      break;
    }
  }
  return 0u;
}
