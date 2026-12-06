static int tp_sym_name_cmp(const void *a, const void *b) {
  const TpSym *x = (const TpSym *)a, *y = (const TpSym *)b;
  return strcmp(x->name, y->name);
}

static void tp_pr_put(TpBuf *out, const char *text) {
  tp_buf_put(out, text, strlen(text));
}

// Waldmeister's KBO input uses alphabetical labels and descending
// precedence by ascending arity, then name. Keep the written and in-memory
// layouts identical so either route feeds completion the same terms.
static char *tp_emit_pr(const TpProblem *tp, const char *name) {
  TpBuf out = {0};
  TpSym *symbols = malloc(sizeof(TpSym) * ((size_t)tp->n_syms + 1u));
  if (symbols == NULL) {
    tp_giveup("OOM in .pr emission");
  }
  memcpy(symbols, tp->syms, sizeof(TpSym) * (size_t)tp->n_syms);
  qsort(symbols, (size_t)tp->n_syms, sizeof(TpSym), tp_sym_name_cmp);
  tp_pr_put(&out, "NAME          ");
  tp_pr_put(&out, name);
  tp_pr_put(&out, "\nMODE          PROOF\nSORTS         ANY\nSIGNATURE     ");
  for (int i = 0; i < tp->n_syms; i++) {
    if (i > 0) {
      tp_pr_put(&out, "              ");
    }
    tp_pr_put(&out, symbols[i].name);
    tp_pr_put(&out, ": ");
    for (int a = 0; a < symbols[i].arity; a++) {
      tp_pr_put(&out, "ANY ");
    }
    tp_pr_put(&out, "-> ANY\n");
  }
  tp_pr_put(&out, "ORDERING      KBO\n              ");
  for (int i = 0; i < tp->n_syms; i++) {
    if (i > 0) {
      tp_pr_put(&out, ", ");
    }
    tp_pr_put(&out, symbols[i].name);
    tp_pr_put(&out, "=1");
  }
  qsort(symbols, (size_t)tp->n_syms, sizeof(TpSym), tp_sym_cmp);
  tp_pr_put(&out, "\n              ");
  for (int i = 0; i < tp->n_syms; i++) {
    if (i > 0) {
      tp_pr_put(&out, " > ");
    }
    tp_pr_put(&out, symbols[i].name);
  }
  free(symbols);
  tp_pr_put(&out, "\nVARIABLES     ");
  for (int i = 0; i < tp->n_vars; i++) {
    if (i > 0) {
      tp_pr_put(&out, ", ");
    }
    tp_pr_put(&out, tp->vars[i]);
  }
  tp_pr_put(&out, ": ANY\n");
  for (int neg = 0; neg < 2; neg++) {
    tp_pr_put(&out, neg ? "CONCLUSION    " : "EQUATIONS     ");
    int first = 1;
    for (int i = 0; i < tp->n_cls; i++) {
      const TpClause *cl = &tp->cls[i];
      if ((cl->neg != 0) != neg) {
        continue;
      }
      if (!first) {
        tp_pr_put(&out, "              ");
      }
      tp_pr_put(&out, cl->lhs);
      tp_pr_put(&out, " = ");
      tp_pr_put(&out, cl->rhs);
      tp_pr_put(&out, "\n");
      first = 0;
    }
  }
  return out.s;
}
