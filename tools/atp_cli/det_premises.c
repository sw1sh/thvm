// Derive a small Horn problem by resolving propositional guards
// against cited input units. Unrelated or still guarded clauses are
// left to the portfolio. Only the derived rows enter detachment.
enum { DET_GUARDS = 4, DET_CLAUSE = DET_GUARDS + 3 };

typedef struct {
  int src, unit[DET_GUARDS];
  u32 n;
} DetOrigin;

typedef struct {
  FolClause **all;
  FolClause *rows[DET_INPUT], row[DET_INPUT];
  FolLit lit[DET_INPUT][3];
  DetOrigin from[DET_INPUT];
  int n;
} DetPremises;

static int det_guard_unit(FolClause **clauses, const int *units, u32 count, FolLit g) {
  for (u32 j = 0u; j < count; j++) {
    FolLit lit = clauses[units[j]]->lits[0];
    if (lit.sign != g.sign && term_ext(lit.atom) == term_ext(g.atom)) {
      return units[j];
    }
  }
  return -1;
}

static int det_strip(FolClause **clauses, int i, const int *units, u32 count,
                     DetOrigin *from, FolLit *out) {
  const FolClause *c = clauses[i];
  if (!c || !c->n_lits || c->n_lits > DET_CLAUSE) {
    return 0;
  }
  int n = 0;
  *from = (DetOrigin){.src = i};
  for (u32 j = 0u; j < c->n_lits; j++) {
    FolLit a = c->lits[j];
    if (det_arity(a.atom, 0u)) {
      int p = det_guard_unit(clauses, units, count, a);
      if (p < 0 || from->n == DET_GUARDS) {
        return 0;
      }
      from->unit[from->n++] = p;
    } else if (n == 3) {
      return 0;
    } else {
      out[n++] = a;
    }
  }
  return n;
}

// One ternary Horn clause over a unary predicate identifies the
// candidate language. The proof search checks its exact schema.
static int det_project(DetPremises *p, int count, int definitions, double end) {
  int units[DET_INPUT];
  u32 nu = 0u;
  for (int i = 0; i < count && nu < DET_INPUT; i++) {
    FolClause *c = p->all[i];
    if (c && c->n_lits == 1u && det_arity(c->lits[0].atom, 0u) &&
        pc_ix_of(term_ext(c->lits[0].atom)) >= 0) {
      units[nu++] = i;
    }
  }
  int rule = -1;
  u32 pred = 0u;
  for (int i = 0; i < count; i++) {
    FolClause *c = p->all[i];
    DetOrigin from;
    FolLit lit[3];
    if (!c || c->n_lits < 3u || det_strip(p->all, i, units, nu, &from, lit) != 3) {
      continue;
    }
    if (det_arity(lit[0].atom, 1u) && det_arity(lit[1].atom, 1u) &&
        det_arity(lit[2].atom, 1u) && term_ext(lit[0].atom) == term_ext(lit[1].atom) &&
        term_ext(lit[0].atom) == term_ext(lit[2].atom) &&
        lit[0].sign + lit[1].sign + lit[2].sign == 2) {
      rule = i;
      pred = term_ext(lit[0].atom);
      break;
    }
  }
  if (rule < 0) {
    return 0;
  }
  p->n = 0;
  int defs = 0;
  for (int i = 0; i < count; i++) {
    if (p->n == DET_INPUT || (!(i & 127) && cli_wall_now() >= end)) {
      return 0;
    }
    FolLit *lit = p->lit[p->n];
    int n = det_strip(p->all, i, units, nu, &p->from[p->n], lit);
    if (i != rule) {
      if (n != 1) {
        continue;
      }
      Term t = lit[0].atom;
      if (definitions && !lit[0].sign && fol_atom_is_eq(t)) {
        Term a = term_ctr_at(t, 0u), b = term_ctr_at(t, 1u);
        u32 lab;
        if (!cnf_is_func_def_side(a, b, &lab) && !cnf_is_func_def_side(b, a, &lab)) {
          continue;
        }
        defs++;
      } else if (!det_arity(t, 1u) || term_ext(t) != pred) {
        continue;
      }
    }
    p->row[p->n] = (FolClause){lit, (u32)n};
    p->rows[p->n] = &p->row[p->n];
    p->n++;
  }
  return (!definitions || defs) && p->n >= 3 && det_horn_input(p->rows, p->n);
}

static int det_resolve_guards(DetState *s, const DetPremises *p) {
  for (int i = 0; i < p->n; i++) {
    DetOrigin src = p->from[i];
    FolClause *clause = p->all[src.src];
    if (!unit_original(clause, src.src)) {
      return 0;
    }
    FolLit out[DET_CLAUSE];
    FolClause row = {out, clause->n_lits};
    memcpy(out, clause->lits, row.n_lits * sizeof *out);
    int id = -src.src - 1;
    for (u32 j = 0u; j < src.n; j++) {
      int q = src.unit[j];
      if (!unit_original(p->all[q], q)) {
        return 0;
      }
      u32 k = 0u;
      while (k < row.n_lits && !det_arity(out[k].atom, 0u)) {
        k++;
      }
      if (k == row.n_lits) {
        return 0;
      }
      row.n_lits--;
      memmove(out + k, out + k + 1u, (row.n_lits - k) * sizeof *out);
      id = unit_clause(s->fp, &s->steps, &row, "resolution", id, -q - 1);
      if (!id || det_late(s)) {
        return 0;
      }
    }
    s->ref[i] = id;
  }
  return 1;
}
