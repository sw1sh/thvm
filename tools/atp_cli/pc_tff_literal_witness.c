// An existential literal, its negation and a ground witness instance.
// Only normalization may replace a closed side by a numeral.
typedef struct {
  I10VSet     from;
  I10VSet     to;
  const char *literal[2];
  int         sort, fold, remaining, used;
} PcTffWitnessMap;

static int pc_tff_witness_term(PcTffWitnessMap *map, const I10Term *a, const I10Term *b, int depth) {
  if (!a || !b || depth >= 12 || map->remaining <= 0 ||
      a->fool != I10X_PLAIN || b->fool != I10X_PLAIN) {
    return 0;
  }
  if (a->var) {
    map->remaining--;
    for (int i = 0; i < map->from.n; i++) {
      if (a->var == map->from.v[i]) {
        map->used |= 1 << i;
        if (map->to.n) {
          return b->var == map->to.v[i];
        }
        return !b->var && b->fun && !b->fun->pred && !b->nargs && !b->fun->arity &&
               b->fun->name->base[0] == '\x01' && !strcmp(b->fun->name->base + 1, map->literal[i]);
      }
    }
    return 0;
  }
  if (b->var || !a->fun || !b->fun || a->fun->pred || b->fun->pred ||
      a->nargs != a->fun->arity || b->nargs != b->fun->arity) {
    return 0;
  }
  TaNum x, y;
  if (map->fold && !depth && a->nargs && !b->nargs) {
    int one = 1;
    return pc_tff_fold_term(a, &x, 0, &map->remaining) && pc_tff_fold_term(b, &y, 0, &one) &&
           x.s == map->sort && y.s == x.s && x.n == y.n && x.d == y.d;
  }
  map->remaining--;
  if (a->nargs != b->nargs || strcmp(a->fun->name->base, b->fun->name->base)) {
    return 0;
  }
  if (!a->nargs) {
    const char *name = a->fun->name->base;
    return *name == '\x01' && pc_tff_fold_number(name + 1, &x) && x.s == map->sort;
  }
  int op = pc_tff_ring_op(a);
  if (op < 0 || a->nargs != k_ta_op[op].arity) {
    return 0;
  }
  for (int i = 0; i < a->nargs; i++) {
    if (!pc_tff_witness_term(map, a->args[i], b->args[i], depth + 1)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_witness_sides(const I10Form *body, const I10Term **sides) {
  if (body->kind != I10F_LIT || body->lit->neg) {
    return 0;
  }
  const I10Atom *a = body->lit->a;
  if (a->eq) {
    sides[0] = a->l;
    sides[1] = a->r;
    return 1;
  }
  const I10Term *p = a->l;
  if (p->var || p->fool != I10X_PLAIN || !p->fun || !p->fun->pred ||
      p->nargs != 2 || p->fun->arity != 2 || strcmp(p->fun->name->base, "\x03$less")) {
    return 0;
  }
  sides[0] = p->args[0];
  sides[1] = p->args[1];
  return 1;
}

static int pc_tff_witness_image(const I10Form *prior, const I10Form *next,
                                const PcGt *binds, int fold) {
  if (prior->kind != I10F_EX || prior->vs.n < 1 || prior->vs.n > 2 ||
      !prior->vs.v[0]->sort || (binds && binds->nkid != 1 + prior->vs.n)) {
    return 0;
  }
  PcTffWitnessMap map = {.from = prior->vs, .fold = fold, .remaining = 64,
                         .sort = ta_sort_ix(prior->vs.v[0]->sort)};
  if (map.sort < 0) {
    return 0;
  }
  if (!binds) {
    if (next->kind != I10F_EX || next->vs.n != map.from.n) {
      return 0;
    }
    map.to = next->vs;
    next = next->k[0];
  }
  for (int i = 0; i < map.from.n; i++) {
    const I10Name *v = map.from.v[i];
    if (!v->sort || ta_sort_ix(v->sort) != map.sort || (i && !strcmp(v->base, map.from.v[0]->base))) {
      return 0;
    }
    if (!binds) {
      const I10Name *w = map.to.v[i];
      if (!w->sort || strcmp(v->sort, w->sort) || strcmp(v->base, w->base)) {
        return 0;
      }
    } else {
      const PcGt *bind = binds->kid[i + 1];
      TaNum value;
      if (!pc_tff_gt(bind, "bind", 2) || *bind->b != 'b' ||
          !pc_tff_gt(bind->kid[0], v->base, 0) || *bind->kid[0]->b == '\'' ||
          !pc_tff_gt(bind->kid[1], NULL, 0) || *bind->kid[1]->b == '\'' ||
          !pc_tff_fold_number(bind->kid[1]->functor, &value) || value.s != map.sort) {
        return 0;
      }
      map.literal[i] = bind->kid[1]->functor;
    }
  }
  const I10Form *body = prior->k[0];
  const I10Term *a[2], *b[2];
  return pc_tff_witness_sides(body, a) && pc_tff_witness_sides(next, b) &&
         body->lit->a->eq == next->lit->a->eq &&
         pc_tff_witness_term(&map, a[0], b[0], 0) &&
         pc_tff_witness_term(&map, a[1], b[1], 0) &&
         map.used == (1 << map.from.n) - 1;
}

static int pc_tff_literal_witness(int debug) {
  static const int roles[] = {PC_ROLE_CONJ, PC_ROLE_NEGCONJ, PC_ROLE_PLAIN, PC_ROLE_PLAIN};
  static const char *const rules[] = {"theory_normalization", "negated_conjecture",
                                      "instantiation", "evaluation"};
  const PcTffRecord *input = pc_tff_inputs.v[0];
  const I10Form *prior = input->formula;
  if (!prior || input->source || input->role != PC_ROLE_CONJ || !pc_tff_mixed_spelling(input)) {
    return 0;
  }
  const char *previous = NULL;
  for (int i = 0; i < 4; i++) {
    const PcTffRecord *step = pc_tff_steps.v[i];
    const PcGt *src = step->source;
    if (!step->formula || step->role != roles[i] || !pc_tff_mixed_spelling(step) ||
        !pc_tff_gt(src, "inference", 3) || *src->b != 'i' || *src->e != ')' ||
        !pc_tff_gt(src->kid[0], rules[i], 0) || *src->kid[0]->b == '\'') {
      return 0;
    }
    for (int j = 0; j < i; j++) {
      if (!strcmp(step->name, ((PcTffRecord *)pc_tff_steps.v[j])->name)) {
        return 0;
      }
    }
    const PcGt *info = src->kid[1], *parents = src->kid[2];
    if (!pc_tff_status(info, i == 1 ? "cth" : "thm") || (i != 2 && info->nkid != 1) ||
        *info->kid[0]->b != 's' || *info->kid[0]->kid[0]->b == '\'' ||
        !parents->is_list || parents->lossy || parents->nkid != 1 ||
        (i && !pc_tff_gt(parents->kid[0], previous, 0))) {
      return 0;
    }
    const I10Form *f = step->formula;
    if (!i) {
      const PcGt *file = parents->kid[0];
      if (!pc_tff_file(file) || *file->b != 'f' || *file->kid[0]->b != '\'' ||
          strcmp(file->kid[0]->functor, pc_prob_directive) || !pc_tff_gt(file->kid[1], input->name, 0)) {
        return 0;
      }
    } else if (i < 3) {
      if (f->kind != I10F_NOT) {
        return 0;
      }
      f = f->k[0];
    }
    if (i < 3) {
      if (!pc_tff_witness_image(prior, f, i == 2 ? info : NULL, i == 0)) {
        return 0;
      }
      prior = f;
    } else if (!i10_is_false(f) || !pc_tff_fold_true(prior)) {
      return 0;
    }
    previous = step->name;
    if (debug) {
      fprintf(stderr, "PCDBG typed step=%s rule=%s verdict=VALID\n", step->name, rules[i]);
    }
  }
  if (debug) {
    fputs("PCDBG typed literal witness verified: 4 records\n", stderr);
  }
  return 1;
}
