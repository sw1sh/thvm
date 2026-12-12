// Ground Boolean arguments. The proof introduces fresh tt and ff as
// the two inputs of a unary Boolean function. Reconstruct the case split
// from the original argument before treating its two outputs as atoms.
enum { PC_TXF_SYMBOLS = 8, PC_TXF_COMPOSE_SYMBOLS = 16, PC_TXF_STEPS = 32 };

typedef struct {
  const I10Decl *decl[PC_TXF_COMPOSE_SYMBOLS];
  int            n, left, expanded;
} PcTxfSignature;

static int pc_txf_declared(const PcTxfSignature *sig, const I10Term *term) {
  if (!term || term->var || term->fool != I10X_PLAIN || !term->fun ||
      term->nargs != term->fun->arity) {
    return 0;
  }
  for (int i = 0; i < sig->n; i++) {
    if (sig->decl[i]->nargs == term->nargs &&
        !strcmp(sig->decl[i]->name, term->fun->name->base)) {
      return i + 1;
    }
  }
  return 0;
}

static int pc_txf_symbol(const PcTxfSignature *sig, const I10Term *term) {
  int id = pc_txf_declared(sig, term);
  return id && term->fun->pred ? 3 * (id - 1) + 1 : 0;
}

// Each symbol has a separate slot for a proposition, P(tt) and P(ff).
static int pc_txf_literal(const PcTxfSignature *sig, const I10Form *f) {
  int sign = 1;
  if (f->kind == I10F_NOT) {
    sign = -1;
    f = f->k[0];
  }
  if (f->kind != I10F_LIT || f->lit->neg || f->lit->a->eq) {
    return 0;
  }
  const I10Term *p = f->lit->a->l;
  int id = pc_txf_symbol(sig, p);
  if (!id || !p->nargs) {
    return sign * id;
  }
  const I10Term *arg = p->args[0];
  if (arg->var || arg->fool != I10X_PLAIN || !arg->fun || arg->fun->pred ||
      arg->nargs || arg->fun->arity) {
    return 0;
  }
  const char *name = arg->fun->name->base;
  return !strcmp(name, "tt") ? sign * (id + 1) : !strcmp(name, "ff") ? sign * (id + 2) : 0;
}

static int pc_txf_expansion(PcTxfSignature *sig, const I10Form *src, const I10Form *dst, int depth) {
  if (depth >= 24 || --sig->left < 0) {
    return 0;
  }
  if (src->kind == I10F_LIT && !src->lit->neg && !src->lit->a->eq) {
    const I10Term *p = src->lit->a->l;
    int id = pc_txf_symbol(sig, p);
    if (!id || !p->nargs) {
      return id && pc_txf_literal(sig, dst) == id;
    }
    int arg = pc_txf_symbol(sig, p->args[0]);
    if (!arg || p->args[0]->nargs || dst->kind != I10F_OR || dst->n != 2) {
      return 0;
    }
    for (int j = 0; j < 2; j++) {
      const I10Form *arm = dst->k[j];
      if (arm->kind != I10F_AND || arm->n != 2 ||
          pc_txf_literal(sig, arm->k[0]) != (j ? -arg : arg) ||
          pc_txf_literal(sig, arm->k[1]) != id + j + 1) {
        return 0;
      }
    }
    sig->expanded++;
    return 1;
  }
  if (src->kind != dst->kind || src->n != dst->n || src->n != (src->kind == I10F_NOT ? 1 : 2) ||
      !(src->kind == I10F_AND || src->kind == I10F_OR || src->kind == I10F_NOT ||
        (src->kind == I10F_CONN && src->conn == I10C_IMPLIES && dst->conn == I10C_IMPLIES))) {
    return 0;
  }
  for (int i = 0; i < src->n; i++) {
    if (!pc_txf_expansion(sig, src->k[i], dst->k[i], depth + 1)) {
      return 0;
    }
  }
  return 1;
}

// The source tree is already bounded by the structural expansion check.
static int pc_txf_nnf(const PcTxfSignature *sig, const I10Form *from, const I10Form *to, int neg) {
  if (from->kind == I10F_NOT) {
    return pc_txf_nnf(sig, from->k[0], to, !neg);
  }
  if (from->kind == I10F_LIT) {
    int lit = pc_txf_literal(sig, from);
    return lit && pc_txf_literal(sig, to) == (neg ? -lit : lit);
  }
  int implies = from->kind == I10F_CONN && from->conn == I10C_IMPLIES;
  int kind = ((from->kind == I10F_OR || implies) != neg) ? I10F_OR : I10F_AND;
  return (implies || from->kind == I10F_AND || from->kind == I10F_OR) &&
         from->n == 2 && to->kind == kind && to->n == 2 &&
         pc_txf_nnf(sig, from->k[0], to->k[0], implies != neg) &&
         pc_txf_nnf(sig, from->k[1], to->k[1], neg);
}

typedef struct {
  int first, second;
} PcTxfPair;

// A unit is a conjunct. A binary clause can additionally arise by
// distributing an OR over two conjunctions and choosing one unit each.
static int pc_txf_extract(const PcTxfSignature *sig, const I10Form *f, int a, int b) {
  if (f->kind == I10F_AND) {
    return pc_txf_extract(sig, f->k[0], a, b) || pc_txf_extract(sig, f->k[1], a, b);
  }
  if (!b) {
    return pc_txf_literal(sig, f) == a;
  }
  return f->kind == I10F_OR &&
         ((pc_txf_extract(sig, f->k[0], a, 0) && pc_txf_extract(sig, f->k[1], b, 0)) ||
          (pc_txf_extract(sig, f->k[0], b, 0) && pc_txf_extract(sig, f->k[1], a, 0)));
}

static int pc_txf_resolve(PcTxfPair a, PcTxfPair b, PcTxfPair out) {
  if (b.second) {
    return !a.second && pc_txf_resolve(b, a, out);
  }
  return !out.second && ((a.first == -b.first && out.first == a.second) ||
                         (a.second == -b.first && out.first == a.first));
}

static int pc_txf_signature(PcTxfSignature *sig, int limit) {
  int m = pc_tff_inputs.n - 1;
  if (m < 2 || m > limit || m > PC_TXF_COMPOSE_SYMBOLS) {
    return 0;
  }
  *sig = (PcTxfSignature){.n = m, .left = 256};
  const PcTffRecord *goal = pc_tff_inputs.v[m];
  if (!goal->formula || goal->role != PC_ROLE_CONJ) {
    return 0;
  }
  for (int i = 0; i <= m; i++) {
    const PcTffRecord *r = pc_tff_inputs.v[i];
    if (r->source || !pc_tff_mixed_spelling(r) || strchr(r->text, '\'')) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(r->name, ((PcTffRecord *)pc_tff_inputs.v[j])->name)) {
        return 0;
      }
    }
    if (i == m) {
      break;
    }
    const I10Decl *d = r->decl;
    if (!d || d->is_sort || d->ntv || d->tarity || !te_word(d->name, 0) ||
        !strcmp(d->name, "tt") || !strcmp(d->name, "ff") ||
        !d->res || strcmp(d->res, "$o") || d->nargs > 1 ||
        (d->nargs && (!d->args[0] || strcmp(d->args[0], "$o")))) {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(d->name, sig->decl[j]->name)) {
        return 0;
      }
    }
    sig->decl[i] = d;
  }
  return 1;
}

static int pc_txf_arguments(int debug) {
  int n = pc_tff_steps.n;
  PcTxfSignature sig;
  if (n < 7 || n > PC_TXF_STEPS || !pc_txf_signature(&sig, PC_TXF_SYMBOLS)) {
    return 0;
  }
  const PcTffRecord *goal = pc_tff_inputs.v[sig.n];
  const PcTffRecord *steps[PC_TXF_STEPS];
  PcTxfPair clauses[PC_TXF_STEPS] = {0};
  unsigned used = 0;
  for (int i = 0; i < n; i++) {
    const PcTffRecord *r = pc_tff_steps.v[i];
    const PcGt *src = r->source;
    const I10Form *f = r->formula;
    int role = !i ? PC_ROLE_CONJ : i == 1 ? PC_ROLE_NEGCONJ : PC_ROLE_PLAIN;
    if (!f || r->role != role || !pc_tff_mixed_spelling(r) || !src || *src->e != ')') {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(steps[j]->name, r->name)) {
        return 0;
      }
    }
    steps[i] = r;
    if (!i) {
      if (!pc_tff_scalar_file(src, goal->name, 0) ||
          !pc_txf_expansion(&sig, goal->formula, f, 0) || !sig.expanded) {
        return 0;
      }
      continue;
    }
    if (!pc_tff_gt(src, "inference", 3) || *src->b != 'i' ||
        !pc_tff_gt(src->kid[0], NULL, 0) || *src->kid[0]->b == '\'') {
      return 0;
    }
    const char *rule = src->kid[0]->functor;
    const PcGt *info = src->kid[1], *from = src->kid[2];
    int resolve = i >= 4 && !strcmp(rule, "resolution");
    const char *status = i == 1 ? "cth" : i == 2 || resolve ? "thm" : "esa";
    if (!pc_tff_status(info, status) || info->nkid != 1 || *info->kid[0]->b != 's' ||
        *info->kid[0]->kid[0]->b == '\'' || !from->is_list || from->lossy ||
        from->nkid != 1 + resolve) {
      return 0;
    }
    int parents[2] = {0};
    for (int j = 0; j < from->nkid; j++) {
      int k = resolve ? 4 : i < 4 ? i - 1 : 3;
      while (resolve && k < i && !pc_tff_gt(from->kid[j], steps[k]->name, 0)) {
        k++;
      }
      if (k >= i || !pc_tff_gt(from->kid[j], steps[k]->name, 0)) {
        return 0;
      }
      parents[j] = k;
      used |= 1u << k;
    }
    if (i == 1) {
      if (strcmp(rule, "negated_conjecture") || f->kind != I10F_NOT ||
          !pc_txf_expansion(&sig, goal->formula, f->k[0], 0)) {
        return 0;
      }
    } else if (i == 2 || i == 3) {
      const I10Form *prior = steps[i - 1]->formula;
      if (strcmp(rule, i == 2 ? "nnf_transformation" : "skolemisation") ||
          !pc_txf_nnf(&sig, prior, f, 0)) {
        return 0;
      }
    } else {
      PcTxfPair *out = &clauses[i];
      if (i == n - 1) {
        if (!resolve || !i10_is_false(f)) {
          return 0;
        }
      } else if (f->kind == I10F_OR && f->n == 2) {
        out->first = pc_txf_literal(&sig, f->k[0]);
        out->second = pc_txf_literal(&sig, f->k[1]);
        if (!out->first || !out->second) {
          return 0;
        }
      } else if (!(out->first = pc_txf_literal(&sig, f))) {
        return 0;
      }
      if (resolve) {
        if (parents[0] == parents[1] ||
            !pc_txf_resolve(clauses[parents[0]], clauses[parents[1]], *out)) {
          return 0;
        }
      } else if (strcmp(rule, "cnf_transformation") ||
                 !pc_txf_extract(&sig, steps[3]->formula, out->first, out->second)) {
        return 0;
      }
    }
  }
  if (used != (1u << (n - 1)) - 1u) {
    return 0;
  }
  if (debug) {
    fprintf(stderr, "PCDBG typed Boolean arguments verified: %d records\n", n);
  }
  return 1;
}
