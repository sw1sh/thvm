// Select one positive for a case split, or return -1 for the ordinary encoding.
typedef int (*FofChoosePositive)(FolClause *clause, int clause_index,
                                const int *positive_indices, int count);

typedef struct {
  int *negative;
  int  count;
  int  unit;
  Term lhs, rhs;
  int  uses_ifeq;
} FofEquationGoals;

static FofEquationGoals fof_encode_axioms(TpProblem *tp, FolClause **cls,
                                         const u8 *ccnj, int ncl, int or_mode,
                                         FofChoosePositive choose_positive) {
  Term  cond_l[FOL_WIDE_LITS], cond_r[FOL_WIDE_LITS];
  Term  pos_l[FOL_WIDE_LITS],  pos_r[FOL_WIDE_LITS];
  int   pos_src[FOL_WIDE_LITS];
  int  *neg_ix = (int *)malloc(((size_t)ncl + 1u) * sizeof(int));
  if (neg_ix == NULL) {
    tp_giveup("OOM in FOF front-end");
  }
  int n_neg_cls = 0;
  int any_ifeq = 0;
  int neg_unit = 0;
  Term neg_unit_l = 0, neg_unit_r = 0;
  g_fof_soft_oversize = 1;       // axiom-side: oversized encodings drop
  for (int c = 0; c < ncl; c++) {
    if ((c & 1023) == 0) {
      cli_fe_check("the FOF encoding");
    }
    FolClause *cl = cls[c];
    if (fol_is_tautology(cl)) {
      continue;
    }
    int npos = 0, nneg = 0, drop_clause = 0;
    for (u32 i = 0; i < cl->n_lits && !drop_clause; i++) {
      Term l, r;
      int v = fof_lit_classify(&cl->lits[i], &l, &r);
      if (v == FOF_LIT_DROP_CLAUSE) {
        drop_clause = 1;
      } else if (v == FOF_LIT_DROP_LIT) {
        continue;
      } else if (cl->lits[i].sign) {
        if (nneg >= (int)FOL_WIDE_LITS) {
          tp_giveup("FOF clause exceeds literal bound");
        }
        cond_l[nneg] = l;
        cond_r[nneg++] = r;
      } else {
        if (npos >= (int)FOL_WIDE_LITS) {
          tp_giveup("FOF clause exceeds literal bound");
        }
        pos_l[npos] = l;
        pos_r[npos] = r;
        pos_src[npos++] = (int)i;
      }
    }
    if (drop_clause) {
      continue;
    }
    g_cur_prov_kind = PROV_CNF;
    g_cur_prov_ix   = c;
    if (npos > 1) {
      if (or_mode == 0) {
        tp_giveup("FOF equationalization covers the Horn fragment only "
                  "(a clause has 2+ positive literals)");
      }
      int pick = choose_positive != NULL ? choose_positive(cl, c, pos_src, npos) : -1;
      if (nneg > 0) {
        any_ifeq = 1;
      }
      if (pick >= 0) {
        fof_emit_horn(tp, cond_l, cond_r, nneg, pos_l[pick], pos_r[pick], 0, ccnj[c]);
      } else {
        fof_emit_or(tp, cond_l, cond_r, nneg, pos_l, pos_r, npos, ccnj[c], or_mode == 2);
      }
      continue;
    }
    if (npos == 0 && nneg == 0) {
      // empty clause: the input is unsatisfiable outright
      g_cli_fof_trivial = 1;
      if (g_prov_trivial_cnf < 0) {
        g_prov_trivial_cnf = c;
      }
      continue;
    }
    if (npos == 0) {
      neg_ix[n_neg_cls++] = c;
      neg_unit = (nneg == 1);
      if (neg_unit) {
        neg_unit_l = cond_l[0];
        neg_unit_r = cond_r[0];
      }
      continue;
    }
    if (nneg > 0) {
      any_ifeq = 1;
    }
    fof_emit_horn(tp, cond_l, cond_r, nneg, pos_l[0], pos_r[0], 0, ccnj[c]);
  }
  g_fof_soft_oversize = 0;
  g_cur_prov_kind = PROV_NONE;
  g_cur_prov_ix   = 0;
  return (FofEquationGoals){neg_ix, n_neg_cls, neg_unit, neg_unit_l, neg_unit_r, any_ifeq};
}

static int fof_negative_pairs(const FolClause *cl, Term *lhs, Term *rhs) {
  int n = 0;
  for (u32 i = 0; i < cl->n_lits; i++) {
    Term l, r;
    if (fof_lit_classify(&cl->lits[i], &l, &r) == FOF_LIT_PAIR) {
      if (n >= (int)FOL_WIDE_LITS) {
        tp_giveup("FOF clause exceeds literal bound");
      }
      lhs[n] = l;
      rhs[n++] = r;
    }
  }
  return n;
}

static int fof_encode_goal(TpProblem *tp, FolClause **cls, const u8 *ccnj,
                           const FofEquationGoals *goals) {
  Term cond_l[FOL_WIDE_LITS], cond_r[FOL_WIDE_LITS];
  const int *neg_ix = goals->negative;
  int n_neg_cls = goals->count;
  int any_ifeq = goals->uses_ifeq;
  if (g_cli_fof_trivial || g_cli_fof_satref) {
    // Trivially unsatisfiable: a joinable goal (plus one dummy axiom so
    // the positive/negative shape gates pass) proves instantly.
    char tt[TP_NAME_LEN + 4];
    snprintf(tt, sizeof tt, "%s", g_fof_true_name);
    g_cur_prov_kind = g_prov_on ? PROV_HELPER : PROV_NONE;
    tp_fof_push(tp, tt, tt, 0, 0);
    if (g_prov_on) {
      g_cur_prov_kind = (g_prov_trivial_cnf >= 0) ? PROV_TRIVIAL_GOAL
                                                  : PROV_HELPER;
      g_cur_prov_ix = (g_prov_trivial_cnf >= 0) ? g_prov_trivial_cnf : 0;
    }
    tp_fof_push(tp, tt, tt, 1, 1);
  } else if (n_neg_cls == 1 && goals->unit) {
    // exactly one negative clause and it is a unit: the goal is direct
    static char lbuf[TP_SIDE_LEN * 4], rbuf[TP_SIDE_LEN * 4];
    FofVarScope sc; sc.n = 0;
    size_t lo = 0, ro = 0;
    fof_ser_term(goals->lhs, &sc, lbuf, sizeof lbuf, &lo);
    if (goals->rhs == 0) {
      fof_ser_emit(rbuf, sizeof rbuf, &ro, g_fof_true_name);
    } else {
      fof_ser_term(goals->rhs, &sc, rbuf, sizeof rbuf, &ro);
    }
    g_cur_prov_kind = PROV_CNF;
    g_cur_prov_ix   = neg_ix[0];
    tp_fof_push(tp, lbuf, rbuf, 1, 1);
  } else if (n_neg_cls >= 1) {
    // several negative clauses: refutation needs ANY of them, but the
    // engine proves multiple negative units as a CONJUNCTION -- funnel
    // each into a false-concluding rule and use the single ground goal.
    // Funnel rules are individually droppable when oversized: each is
    // one refutation PATH, and the ground goal below stays.
    any_ifeq = 1;
    g_fof_soft_oversize = 1;
    for (int k = 0; k < n_neg_cls; k++) {
      FolClause *cl = cls[neg_ix[k]];
      int nneg = fof_negative_pairs(cl, cond_l, cond_r);
      g_cur_prov_kind = PROV_CNF;
      g_cur_prov_ix   = neg_ix[k];
      fof_emit_horn(tp, cond_l, cond_r, nneg, 0, 0, 0, ccnj[neg_ix[k]]);
    }
    g_fof_soft_oversize = 0;
    if (g_prov_on) {
      g_prov_funnel = (int *)malloc(sizeof(int) * (size_t)n_neg_cls);
      if (g_prov_funnel != NULL) {
        for (int k = 0; k < n_neg_cls; k++) {
          g_prov_funnel[k] = neg_ix[k];
        }
        g_prov_nfunnel = n_neg_cls;
      }
    }
    char gl[TP_NAME_LEN], gr[TP_NAME_LEN];
    snprintf(gl, sizeof gl, "%s", g_fof_false_name);
    snprintf(gr, sizeof gr, "%s", g_fof_true_name);
    g_cur_prov_kind = g_prov_on ? PROV_FUNNEL_GOAL : PROV_NONE;
    g_cur_prov_ix   = 0;
    tp_fof_push(tp, gl, gr, 1, 1);
  } else {
    tp_giveup("no negative clause after clausification (nothing to refute)");
  }
  g_cur_prov_kind = PROV_NONE;
  g_cur_prov_ix   = 0;
  // Or-lane extras: every negative clause exports its content in
  // rewrite form (unit propagation over or-chains).  Gated on the
  // lane having fired so Horn problems stay byte-identical.
  if (g_fof_or_used && !g_cli_fof_trivial && !g_cli_fof_satref) {
    g_fof_soft_oversize = 1;   // redundant or-lane extras: droppable
    for (int k = 0; k < n_neg_cls; k++) {
      FolClause *cl = cls[neg_ix[k]];
      int nneg = fof_negative_pairs(cl, cond_l, cond_r);
      g_cur_prov_kind = PROV_CNF;
      g_cur_prov_ix   = neg_ix[k];
      fof_emit_neg_extra(tp, cond_l, cond_r, nneg, ccnj[neg_ix[k]]);
    }
    g_fof_soft_oversize = 0;
    g_cur_prov_kind = PROV_NONE;
    g_cur_prov_ix   = 0;
  }
  if (g_prov_on) {
    g_cur_prov_kind = PROV_HELPER;
  }
  if (g_fof_or_used && !g_cli_fof_trivial && !g_cli_fof_satref) {
    char hl[TP_NAME_LEN * 4 + 16];
    snprintf(hl, sizeof hl, "%s(%s,X0)", g_fof_or_name, g_fof_true_name);
    tp_fof_push(tp, hl, g_fof_true_name, 0, 0);
    snprintf(hl, sizeof hl, "%s(X0,%s)", g_fof_or_name, g_fof_true_name);
    tp_fof_push(tp, hl, g_fof_true_name, 0, 0);
    snprintf(hl, sizeof hl, "%s(%s,X0)", g_fof_or_name, g_fof_false_name);
    tp_fof_push(tp, hl, "X0", 0, 0);
    snprintf(hl, sizeof hl, "%s(X0,%s)", g_fof_or_name, g_fof_false_name);
    tp_fof_push(tp, hl, "X0", 0, 0);
    if (g_fof_eq_used) {
      snprintf(hl, sizeof hl, "%s(X0,X0)", g_fof_eq_name);
      tp_fof_push(tp, hl, g_fof_true_name, 0, 0);
      // bridge: a derived eq(s,t) -> true CP-resolves to s = t
      snprintf(hl, sizeof hl, "%s(%s(X0,X1),%s,X0,X1)",
               g_fof_ifeq_name, g_fof_eq_name, g_fof_true_name);
      tp_fof_push(tp, hl, "X1", 0, 0);
      any_ifeq = 1;
    }
    if (g_fof_not_used) {
      snprintf(hl, sizeof hl, "%s(%s)", g_fof_not_name, g_fof_true_name);
      tp_fof_push(tp, hl, g_fof_false_name, 0, 0);
      snprintf(hl, sizeof hl, "%s(%s)", g_fof_not_name, g_fof_false_name);
      tp_fof_push(tp, hl, g_fof_true_name, 0, 0);
      // bridge: a derived not(g) -> true CP-resolves to g = false
      snprintf(hl, sizeof hl, "%s(%s(X0),%s,X0,%s)",
               g_fof_ifeq_name, g_fof_not_name, g_fof_true_name,
               g_fof_false_name);
      tp_fof_push(tp, hl, g_fof_false_name, 0, 0);
      any_ifeq = 1;
    }
  }
  if (any_ifeq) {
    char dl[TP_NAME_LEN * 4 + 16];
    snprintf(dl, sizeof dl, "%s(X0,X0,X1,X2)", g_fof_ifeq_name);
    tp_fof_push(tp, dl, "X1", 0, 0);
  }
  // A goal with no axiom at all (a conjecture that evaluation of
  // arithmetic left alone, say ? [Y] : 3 = Y): one dummy axiom so the
  // positive/negative shape gates pass and the goal alone decides.
  int any_pos = 0;
  for (int i = 0; i < tp->n_cls && !any_pos; i++) {
    any_pos = !tp->cls[i].neg;
  }
  if (!any_pos && tp->n_cls > 0) {
    tp_fof_push(tp, g_fof_true_name, g_fof_true_name, 0, 0);
  }
  g_cur_prov_kind = PROV_NONE;
  g_cur_prov_ix   = 0;
  return any_ifeq;
}

static void fof_encode_signature(TpProblem *tp) {
  // Signature + variable table + the existential-goal flag, exactly as
  // tp_parse computes them.
  tp_syms_reset(tp);
  g_cli_goal_existential = 0;
  for (int i = 0; i < tp->n_cls; i++) {
    tp_scan_term(tp, tp->cls[i].lhs);
    tp_scan_term(tp, tp->cls[i].rhs);
    if (tp->cls[i].neg && !g_cli_goal_existential &&
        (tp_side_has_var(tp->cls[i].lhs) || tp_side_has_var(tp->cls[i].rhs))) {
      g_cli_goal_existential = 1;
    }
  }
}
