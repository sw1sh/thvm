// f(...a...)=x, f(...b...)=y and x!=y imply a!=b. Keep the
// orientations of the cited units. A direct endpoint needs no equation.
static i32 cnf_smt_fun_proof(CnfState *s, FolInference rule, u32 left, u32 right,
                             u32 distinct, FolLit neq) {
  u32 parents[4] = {FOL_NO_PARENT};
  u32 count = 1u;
  if (left != FOL_NO_PARENT) {
    parents[count++] = left;
  }
  if (right != FOL_NO_PARENT) {
    parents[count++] = right;
  }
  parents[count++] = distinct;
  FolLit lemma[4];
  for (u32 j = 1u; j < count; j++) {
    lemma[j - 1u] = s->clauses[parents[j]]->lits[0];
    lemma[j - 1u].sign ^= 1u;
  }
  lemma[count - 1u] = neq;
  u32 start = s->n;
  i32 prev = -1;
  for (u32 i = 0u; i < count; i++) {
    FolClause *c = fol_clause_new(count - i);
    if (c != NULL) {
      memcpy(c->lits, lemma + i, (count - i) * sizeof(FolLit));
      prev = cnf_add_clause_traced(s, c, i ? FOL_INF_RESOLVE : rule,
                                   i ? (u32)prev : FOL_NO_PARENT, parents[i]);
    }
    if (!c || prev < 0) {
      fol_clause_free(c);
      for (u32 j = start; j < s->n; j++) {
        cnf_retire(s, j);
      }
      return -1;
    }
    s->cpicked[prev] = 1u;
  }
  return prev;
}

typedef struct {
  Term app;
  Term value;
  u32  id;
} CnfSmtFun;

static int cnf_smt_int_has(const CnfSmtInts *names, u32 lab, u32 arity) {
  for (u32 i = 0; names && i < names->n; i++) {
    if (names->labels[i] == lab && names->arities[i] == arity) {
      return 1;
    }
  }
  return 0;
}

static void cnf_smt_int_add(CnfSmtInts *names, u32 lab, u32 arity) {
  if (names->n < sizeof names->labels / sizeof names->labels[0] && !cnf_smt_int_has(names, lab, arity)) {
    names->arities[names->n] = arity;
    names->labels[names->n++] = lab;
  }
}

// In a mixed signature the two applications supply an equality lemma
// only. Send just the typed integer fragment to the arithmetic solver.
static int cnf_smt_int_term(const CnfSmtInts *names, Term t, int depth) {
  if (depth > 4 || term_tag(t) != TAG_CTR) {
    return 0;
  }
  const FolArSym *op = fol_ar_sym_of(t);
  if (!op) {
    if (!term_ctr_n(t) && g_fol_ar_hooks.int_constant(term_ext(t))) {
      return 1;
    }
    return cnf_smt_int_has(names, term_ext(t), term_ctr_n(t)) && cnf_term_is_ground(t, 0u);
  }
  if (op->s != FOL_AR_INT) {
    return 0;
  }
  if (op->kind == FOL_AR_K_NUM) {
    return !term_ctr_n(t);
  }
  return op->op == FOL_AR_SUM && term_ctr_n(t) == 2u &&
         cnf_smt_int_term(names, term_ctr_at(t, 0), depth + 1) &&
         cnf_smt_int_term(names, term_ctr_at(t, 1), depth + 1);
}

static u32 cnf_smt_int_core(const CnfSmtInts *names, const FolLit *lits, u32 n, u32 *core) {
  if (!g_fol_ar_hooks.int_constant || !n || n > CNF_AR_CAND || !lits[0].sign ||
      !fol_atom_is_eq(lits[0].atom) ||
      !cnf_smt_int_term(names, term_ctr_at(lits[0].atom, 0), 0) ||
      !cnf_smt_int_term(names, term_ctr_at(lits[0].atom, 1), 0)) {
    return 0;
  }
  FolLit rows[CNF_AR_CAND];
  u32 map[CNF_AR_CAND], count = 1u;
  rows[0] = lits[0];
  map[0] = 0u;
  for (u32 j = 1u; j < n; j++) {
    Term atom = lits[j].atom;
    const FolArSym *op = fol_ar_sym_of(atom);
    if ((fol_atom_is_eq(atom) || (op && op->kind == FOL_AR_K_OP && op->s == FOL_AR_INT &&
                                  op->op == FOL_AR_LESS)) && term_ctr_n(atom) == 2u &&
        cnf_smt_int_term(names, term_ctr_at(atom, 0), 0) &&
        cnf_smt_int_term(names, term_ctr_at(atom, 1), 0)) {
      map[count] = j;
      rows[count++] = lits[j];
    }
  }
  u32 k = fol_arith_refute(rows, count, core);
  for (u32 j = 0; j < k; j++) {
    core[j] = map[core[j]];
  }
  return k;
}

// Descend through a single differing argument at each application.
// Stop at the first differing heads, which must pass the integer check.
static int cnf_smt_nested_diff(Term a, Term b, Term args[2]) {
  for (u32 depth = 0u; depth < 8u; depth++) {
    if (term_tag(a) != TAG_CTR || term_tag(b) != TAG_CTR ||
        fol_arith_symbol(term_ext(a)) || fol_label_is_eq(term_ext(a))) {
      return 0;
    }
    int diff = cnf_smt_pred_diff(a, b);
    if (diff < 0) {
      return 0;
    }
    a = term_ctr_at(a, diff);
    b = term_ctr_at(b, diff);
    if (term_ext(a) != term_ext(b)) {
      args[0] = a;
      args[1] = b;
      return 1;
    }
  }
  return 0;
}

#include "smt_chain.c"

static void cnf_smt_fun_window(CnfState *s, const u32 *rows, u32 n) {
  if (n < 3u || n >= CNF_AR_CAND || g_fol_lit_limit < 4u ||
      (!g_fol_ar_hooks.integer_only && (s->smt_fun < 3u || !g_fol_ar_hooks.int_constant)) ||
      g_fol_tyeq_hi > g_fol_tyeq_lo) {
    return;
  }
  FolLit lits[CNF_AR_CAND];
  u32 ids[CNF_AR_CAND], core[64];
  CnfSmtFun apps[2u * CNF_AR_CAND];
  u32 na = 0u;
  // Reserve row zero for the candidate. A positive equality can
  // provide an application on either side.
  for (u32 i = 0u; i < n; i++) {
    u32 id = rows[i];
    if (id >= s->n || !s->clauses[id] || s->clauses[id]->n_lits != 1u ||
        s->cnvars[id] || s->cstale[id] || !cnf_is_active(s, id)) {
      return;
    }
    FolLit lit = s->clauses[id]->lits[0];
    ids[i + 1u] = id;
    lits[i + 1u] = lit;
    if (lit.sign || !fol_atom_is_eq(lit.atom)) {
      continue;
    }
    for (u32 side = 0u; side < 2u; side++) {
      Term app = term_ctr_at(lit.atom, side);
      if (term_tag(app) == TAG_CTR && term_ctr_n(app) && !fol_label_is_eq(term_ext(app)) &&
          !fol_arith_symbol(term_ext(app))) {
        apps[na++] = (CnfSmtFun){app, term_ctr_at(lit.atom, 1u - side), id};
      }
    }
  }
  if (s->smt_fun >= 7u && na >= 2u && cnf_smt_chain(s, apps, na, lits, ids, n)) {
    return;
  }
  u32 attempts = 0u;
  u32 budget = CNF_AR_CAND * CNF_SMT_FOCUS;
  for (u32 i = 1u; i <= n && na >= (s->smt_fun >= 5u ? 1u : 2u); i++) {
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    if (!lits[i].sign || !fol_atom_is_eq(lits[i].atom)) {
      continue;
    }
    Term x = term_ctr_at(lits[i].atom, 0u), y = term_ctr_at(lits[i].atom, 1u);
    if (term_eq_struct(x, y)) {
      continue;
    }
    // Partition applications by the disequality endpoints. Bound the
    // total cross-products even for many repeated result values.
    u32 left[2u * CNF_AR_CAND], right[2u * CNF_AR_CAND], nl = 0u, nr = 0u;
    for (u32 j = 0u; j < na; j++) {
      if (term_eq_struct(apps[j].value, x)) {
        left[nl++] = j;
      } else if (term_eq_struct(apps[j].value, y)) {
        right[nr++] = j;
      }
    }
    // At most two entries per row, with the current negative row excluded.
    if (s->smt_fun >= 5u) {
      apps[na] = (CnfSmtFun){x, x, FOL_NO_PARENT};
      apps[na + 1u] = (CnfSmtFun){y, y, FOL_NO_PARENT};
      left[nl++] = na;
      right[nr++] = na + 1u;
    }
    for (u32 a = 0u; a < nl; a++) {
      const CnfSmtFun *p = &apps[left[a]];
      for (u32 b = 0u; b < nr; b++) {
        if (!budget--) {
          return;
        }
        const CnfSmtFun *q = &apps[right[b]];
        if (p->id == q->id) {
          continue;
        }
        Term args[2];
        if (p->id == FOL_NO_PARENT || q->id == FOL_NO_PARENT) {
          if (!cnf_smt_nested_diff(p->app, q->app, args)) {
            continue;
          }
        } else {
          int diff = cnf_smt_pred_diff(p->app, q->app);
          if (diff < 0) {
            continue;
          }
          args[0] = term_ctr_at(p->app, diff);
          args[1] = term_ctr_at(q->app, diff);
        }
        if (++attempts > CNF_SMT_FOCUS) {
          return;
        }
        u64 mark = HEAP_NEXT, gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
        lits[0] = (FolLit){.atom = term_new_ctr(FOL_LAB_EQ, args, 2u), .sign = 1u};
        u32 k = g_fol_ar_hooks.integer_only ? fol_arith_refute(lits, n + 1u, core)
                                            : cnf_smt_int_core(s->smt_ints, lits, n + 1u, core);
        u8 used = 0u;
        for (u32 j = 0u; j < k; j++) {
          used |= core[j] == 0u;
        }
        if (!used) {
          cnf_reclaim(mark, gc_snap, kbo_snap);
          // Shrinking can leave a conflict entirely among the model units.
          if (k && s->smt_fun == 2u) {
            cnf_arith_close(s, lits, ids, core, k, 1u);
            return;
          }
          continue;
        }
        u32 start = s->n;
        i32 id = cnf_smt_fun_proof(s, FOL_INF_CC, p->id, q->id, ids[i], lits[0]);
        if (id >= 0) {
          s->smt_nested_used |= p->id == FOL_NO_PARENT || q->id == FOL_NO_PARENT;
          ids[0] = (u32)id;
          cnf_arith_close(s, lits, ids, core, k, 1u);
        } else if (s->n == start) {
          // A retired prefix can still reference the candidate in corpse[].
          cnf_reclaim(mark, gc_snap, kbo_snap);
        }
        return;
      }
    }
  }
}

#include "smt_table.c"

// Parent and component copies can crowd earlier applications out of
// the model window. Keep one current citation per signed ground fact.
static u32 cnf_smt_distinct(CnfState *s, u32 *out) {
  u32 slots[2u * CNF_AR_CAND] = {0};
  u32 count = 0u, scanned = 0u;
  for (u32 j = s->n_smt_units; j-- > 0u && count < CNF_AR_CAND - 1u;) {
    if (++scanned > 4u * CNF_AR_CAND) {
      break;
    }
    const CnfSmtUnit *entry = &s->smt_units[j];
    u32 id = entry->id;
    if (entry->predicate || !s->clauses[id] || s->cstale[id] || !cnf_is_active(s, id)) {
      continue;
    }
    FolLit lit = s->clauses[id]->lits[0];
    u32 mask = 2u * CNF_AR_CAND - 1u;
    u32 h = (u32)(cnf_atom_shape_hash(lit.atom) ^ lit.sign) & mask;
    while (slots[h]) {
      FolLit other = s->clauses[out[slots[h] - 1u]]->lits[0];
      if (other.sign == lit.sign && cnf_atom_eq_sym(other.atom, lit.atom)) {
        break;
      }
      h = (h + 1u) & mask;
    }
    if (!slots[h]) {
      out[count++] = id;
      slots[h] = count;
    }
  }
  return count;
}

static void cnf_smt_fun(CnfState *s, const u32 *recent, u32 n) {
  if (s->smt_fun == 8u && n == CNF_AR_CAND - 1u) {
    u32 distinct[CNF_AR_CAND - 1u];
    u32 count = cnf_smt_distinct(s, distinct);
    cnf_smt_fun_window(s, distinct, count);
    return;
  }
  u32 before = s->smt_conflicts;
  if (s->smt_fun == 6u) {
    cnf_smt_table(s, recent, n);
    if (s->status != ATP_RUNNING || s->smt_conflicts != before) {
      return;
    }
  }
  cnf_smt_fun_window(s, recent, n);
  if ((s->smt_fun != 2u && s->smt_fun != 6u) || n != CNF_AR_CAND - 1u || s->n_smt_units <= n ||
      s->status != ATP_RUNNING || s->smt_conflicts != before) {
    return;
  }
  // Pair early equations and bounds with recent applications. The unit
  // index is in insertion order, while recent is newest first.
  u32 mixed[CNF_AR_CAND - 1u], count = 0u;
  // A table can straddle the start of the recent window. Retain the
  // entire early half even if only its first row has fallen out.
  u32 stop = s->smt_fun == 6u ? n - CNF_AR_CAND / 2u - 1u : n - 1u;
  for (u32 j = 0u; j < s->n_smt_units && count < CNF_AR_CAND / 2u; j++) {
    const CnfSmtUnit *unit = &s->smt_units[j];
    u32 id = unit->id;
    if (id >= recent[stop]) {
      break;
    }
    if ((j & 255u) == 0u && cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      return;
    }
    if (!unit->predicate && s->clauses[id] && !s->cstale[id] && cnf_is_active(s, id)) {
      mixed[count++] = id;
    }
  }
  if (count) {
    memcpy(mixed + count, recent, (n - count) * sizeof *mixed);
    if (s->smt_fun == 6u) {
      cnf_smt_table(s, mixed, n);
    } else {
      cnf_smt_fun_window(s, mixed, n);
    }
  }
}
