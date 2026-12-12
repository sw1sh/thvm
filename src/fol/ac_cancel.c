// Close complementary binary units modulo explicit associativity and
// commutativity. The negative sides end in the same variable, once each.
enum {
  CNF_AC_N = 8,
  // Two rotations per internal edge and three rewrites per adjacent swap.
  CNF_AC_MAX = 2 * (2 * (CNF_AC_N - 2) + 3 * CNF_AC_N * (CNF_AC_N - 1) / 2)
};

typedef struct {
  Term leaf[CNF_AC_N];
  u32  rot[CNF_AC_N];
  u32  n, nr;
} CnfAcShape;

typedef enum {
  CNF_AC_RIGHT, CNF_AC_LEFT, CNF_AC_COMM, CNF_AC_COMM_CHILD
} CnfAcKind;

typedef struct {
  u32       side, depth;
  CnfAcKind kind;
} CnfAcMove;

typedef struct {
  CnfAcMove moves[CNF_AC_MAX];
  u32       n;
} CnfAcPlan;

static u8 cnf_ac_binary(Term t, u32 op) {
  return prec_is_binop(t, NULL) && term_ext(t) == op;
}

// With a tail, (a*b)*tail needs one rotation at the current position
// on the right spine. Without a tail, a*b already starts at that position.
static u8 cnf_ac_shape(CnfAcShape *shape, Term t, u32 op, u8 tail) {
  if (shape->n >= CNF_AC_N) {
    return 0u;
  }
  if (term_tag(t) != TAG_CTR || term_ext(t) != op) {
    shape->leaf[shape->n++] = t;
    return 1u;
  }
  if (term_ctr_n(t) != 2u || shape->nr >= CNF_AC_N) {
    return 0u;
  }
  if (tail) {
    shape->rot[shape->nr++] = shape->n;
  }
  return cnf_ac_shape(shape, term_ctr_at(t, 0u), op, 1u) &&
         cnf_ac_shape(shape, term_ctr_at(t, 1u), op, tail);
}

static u8 cnf_ac_move(CnfAcPlan *p, u32 side, u32 depth, CnfAcKind kind) {
  if (p->n) {
    CnfAcMove last = p->moves[p->n - 1u];
    if (last.side == side && last.depth == depth &&
        ((last.kind == CNF_AC_RIGHT && kind == CNF_AC_LEFT) ||
         (last.kind == CNF_AC_LEFT && kind == CNF_AC_RIGHT))) {
      p->n--;
      return 1u;
    }
  }
  if (p->n >= CNF_AC_MAX || depth > CNF_AC_N - 2u) {
    return 0u;
  }
  p->moves[p->n++] = (CnfAcMove){side, depth, kind};
  return 1u;
}

static u8 cnf_ac_swap(CnfAcPlan *p, u32 side, u32 pos, u32 n) {
  if (pos + 2u == n) {
    return cnf_ac_move(p, side, pos, CNF_AC_COMM);
  }
  // a*(b*t) -> (a*b)*t -> (b*a)*t -> b*(a*t).
  return cnf_ac_move(p, side, pos, CNF_AC_LEFT) &&
         cnf_ac_move(p, side, pos, CNF_AC_COMM_CHILD) &&
         cnf_ac_move(p, side, pos, CNF_AC_RIGHT);
}

static u8 cnf_ac_plan(CnfAcPlan *p, Term pos, Term neg, u32 op) {
  Term suffix[CNF_AC_N];
  u32  ns = 0u;
  for (u32 side = 0u; side < 2u; side++) {
    CnfAcShape src = {0}, dst = {0};
    if (!cnf_ac_shape(&src, term_ctr_at(pos, side), op, 0u) ||
        !cnf_ac_shape(&dst, term_ctr_at(neg, side), op, 0u) ||
        dst.n < 2u || src.n < dst.n || !prec_is_fvr(dst.leaf[dst.n - 1u], 0u)) {
      return 0u;
    }
    u32 prefix = dst.n - 1u;
    if (side && src.n - prefix != ns) {
      return 0u;
    }
    for (u32 i = 0u; i < src.nr; i++) {
      if (!cnf_ac_move(p, side, src.rot[i], CNF_AC_RIGHT)) {
        return 0u;
      }
    }
    // Consume occurrences, using the first side's remaining order as
    // the witness for both sides.
    for (u32 i = 0u; i < (side ? src.n : prefix); i++) {
      Term wanted = i < prefix ? dst.leaf[i] : suffix[i - prefix];
      u32  j      = i;
      if (i < prefix && !cnf_term_is_ground(wanted, 0u)) {
        return 0u;
      }
      while (j < src.n && !kbo_eq(wanted, src.leaf[j])) {
        j++;
      }
      if (j == src.n) {
        return 0u;
      }
      while (j > i) {
        if (!cnf_ac_swap(p, side, j - 1u, src.n)) {
          return 0u;
        }
        src.leaf[j] = src.leaf[j - 1u];
        j--;
      }
      src.leaf[i] = wanted;
    }
    if (!side) {
      ns = src.n - prefix;
      memcpy(suffix, src.leaf + prefix, ns * sizeof(Term));
    }
    // X is last, so expanding it into a right-associated suffix leaves
    // every rotation position in the negative pattern unchanged.
    for (u32 i = dst.nr; i > 0u; i--) {
      if (!cnf_ac_move(p, side, dst.rot[i - 1u], CNF_AC_LEFT)) {
        return 0u;
      }
    }
  }
  return p->n != 0u;
}

static void cnf_ac_close(CnfState *s, const CnfAcPlan *p, u32 pos, u32 neg,
                         u32 assoc, u32 comm, u8 reverse) {
  // As in unit-resulting resolution, no collection point occurs inside
  // the inference. Reserve space for path copies and the closing rename.
  u64 limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  u64 mark  = HEAP_NEXT;
  if (mark >= limit || limit - mark < 512u * (p->n + 1u)) {
    return;
  }
  u64        gc_snap = gc_count(), kbo_snap = cnf_kbo_call_count();
  u32        before  = s->n;
  FolClause *chain[CNF_AC_MAX + 1u] = {s->clauses[pos]};
  FolClause *empty = NULL;
  u32        eq[CNF_AC_MAX], prev = pos;
  for (u32 i = 0u; i < p->n; i++) {
    CnfAcMove m = p->moves[i];
    u32       path[CNF_AC_N + 1u] = {m.side};
    u32       len = 1u;
    for (u32 j = 0u; j < m.depth; j++) {
      path[len++] = 1u;
    }
    if (m.kind == CNF_AC_COMM_CHILD) {
      path[len++] = 0u;
    }
    u8 rotate = m.kind == CNF_AC_RIGHT || m.kind == CNF_AC_LEFT;
    u8 swap   = rotate && (reverse != (m.kind == CNF_AC_LEFT));
    eq[i] = rotate ? assoc : comm;
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      goto done;
    }
    chain[i + 1u] = fol_paramodulate(s->clauses[eq[i]], 0u, swap, chain[i], 0u, path, len);
    if (!chain[i + 1u]) {
      goto done;
    }
  }
  empty = fol_resolve(chain[p->n], 0u, s->clauses[neg], 0u);
  if (!empty || empty->n_lits != 0u) {
    goto done;
  }
  for (u32 i = 0u; i < p->n; i++) {
    if (cnf_wall_fired()) {
      s->status = ATP_ABORTED;
      goto done;
    }
    i32 id = cnf_urr_parent(s, chain[i + 1u], FOL_INF_PARAMOD, eq[i], prev);
    if (id < 0) {
      goto done;
    }
    prev = (u32)id;
  }
  if (cnf_add_clause_traced(s, empty, FOL_INF_RESOLVE, prev, neg) >= 0) {
    empty     = NULL;
    s->status = ATP_PROVED;
  }
done:
  fol_clause_free(empty);
  for (u32 i = 1u; i <= p->n; i++) {
    fol_clause_free(chain[i]);
  }
  cnf_reclaim_consider(s, before, mark, gc_snap, kbo_snap);
}

static u8 cnf_ac_unit(const CnfState *s, u32 id) {
  const FolClause *c = s->clauses[id];
  return c && c->n_lits == 1u && s->cweight[id] <= 128u && !s->cstale[id] &&
         !s->cassume[id] && prec_is_binop(c->lits[0].atom, NULL);
}

static void cnf_ac_cancel(CnfState *s, u32 given) {
  if (!s->sup_on || s->sos_on || g_fol_tyeq_hi > g_fol_tyeq_lo || s->step >= 256u ||
      !cnf_ac_unit(s, given)) {
    return;
  }
  FolLit g = s->clauses[given]->lits[0];
  u32    op;
  if (fol_atom_is_eq(g.atom) || s->cnvars[given] != (g.sign ? 1u : 0u) ||
      !prec_is_binop(term_ctr_at(g.atom, 0u), &op) ||
      !cnf_ac_binary(term_ctr_at(g.atom, 1u), op)) {
    return;
  }
  u32 cap   = s->n < 64u ? s->n : 64u;
  u32 assoc = FOL_NO_PARENT, comm = FOL_NO_PARENT;
  u8  reverse = 0u;
  for (u32 id = 0u; id < cap; id++) {
    if (s->trace[id].rule != FOL_INF_INPUT || !cnf_ac_unit(s, id)) {
      continue;
    }
    FolLit lit = s->clauses[id]->lits[0];
    if (lit.sign || !fol_atom_is_eq(lit.atom)) {
      continue;
    }
    Term l = term_ctr_at(lit.atom, 0u);
    Term r = term_ctr_at(lit.atom, 1u);
    u32  f;
    if (prec_is_commutativity(l, r, &f) && f == op) {
      comm = id;
    } else if (prec_is_associativity(l, r, &f) && f == op) {
      assoc   = id;
      reverse = prec_assoc_dir(r, l, op);
    }
  }
  if (assoc == FOL_NO_PARENT || comm == FOL_NO_PARENT) {
    return;
  }
  for (u32 id = 0u; id < cap; id++) {
    if (!cnf_ac_unit(s, id)) {
      continue;
    }
    FolLit other = s->clauses[id]->lits[0];
    if (other.sign == g.sign || s->cnvars[id] != (other.sign ? 1u : 0u) ||
        term_ext(other.atom) != term_ext(g.atom)) {
      continue;
    }
    u32       pos  = g.sign ? id : given;
    u32       neg  = g.sign ? given : id;
    CnfAcPlan plan = {0};
    if (cnf_ac_plan(&plan, s->clauses[pos]->lits[0].atom, s->clauses[neg]->lits[0].atom, op)) {
      cnf_ac_close(s, &plan, pos, neg, assoc, comm, reverse);
      return;
    }
  }
}
