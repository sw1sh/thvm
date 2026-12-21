// A negative parent cites original clause -p-1. Positive parents name
// already emitted clauses.
enum { UNIT_PROOF_STEPS = 32768 };

static int unit_original(FolClause *clause, int i) {
  char *text = prov_clause_text(clause);
  int same = text && g_prov_cnf[i].text && !strcmp(text, g_prov_cnf[i].text);
  embedded_free(text);
  return same;
}

static void unit_ref(FILE *fp, int p) {
  if (p < 0) {
    fprintf(fp, "c%d", -p - 1);
  } else {
    fprintf(fp, "dt%d", p);
  }
}

static int unit_clause(FILE *fp, u32 *steps, const FolClause *c, const char *rule, int p, int q) {
  if (!p || *steps >= UNIT_PROOF_STEPS || (!(*steps & 31u) && ftell(fp) > (24 << 20)) ||
      (p < 0 && !prov_emit_input(fp, -p - 1)) || (q < 0 && !prov_emit_input(fp, -q - 1))) {
    return 0;
  }
  char *text = prov_clause_text(c);
  if (!text) {
    return 0;
  }
  fprintf(fp, "cnf(dt%u,plain,%s%s%s,inference(%s,[status(thm)],[", ++*steps,
          c->n_lits > 1u ? "(" : "", text, c->n_lits > 1u ? ")" : "", rule);
  embedded_free(text);
  unit_ref(fp, p);
  if (q) {
    fputc(',', fp);
    unit_ref(fp, q);
  }
  fputs("])).\n", fp);
  return (int)*steps;
}

static int unit_emit(FILE *fp, u32 *steps, Term eq, int negative, int p, int q) {
  FolLit lit = {.sign = (u8)negative, .atom = eq};
  FolClause c = {&lit, 1u};
  return eq ? unit_clause(fp, steps, &c, q ? "rw" : "instantiate", p, q) : 0;
}

static int unit_empty(FILE *fp, int p) {
  if (p <= 0) {
    return 0;
  }
  return fprintf(fp, "cnf(dt_end,plain,$false,inference(trivial_inequality_removal,"
                     "[status(thm)],[dt%d])).\n", p) > 0;
}
