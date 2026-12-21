// The completion trace introduces an equality test over a fresh pair of
// truth values. A cited negative unit forces at least two elements in
// every model. Interpret eq as their characteristic function of equality.
// The helper leaves and the encoding are justified only as one extension.
enum { PC_E_LIMIT = 512, PC_E_VARS = 64 };

typedef struct {
  u32 eq, yes, no, cond;
} PcCompletion;

static int pc_completion_app(Term t, u32 label, u32 arity) {
  return term_tag(t) == TAG_CTR && term_ext(t) == label && term_ctr_n(t) == arity;
}

static int pc_completion_bound(const PcCompletion *s, Term t, int depth, int *budget) {
  if (depth >= 64 || --*budget < 0) {
    return 0;
  }
  if (term_tag(t) == TAG_FVR) {
    return term_ext(t) < PC_E_VARS;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) > 8u) {
    return 0;
  }
  u32 head = term_ext(t), n = term_ctr_n(t);
  if ((head == s->cond && n != 4u) || (head == s->eq && n != 2u) || ((head == s->yes || head == s->no) && n)) {
    return 0;
  }
  for (u32 j = 0u; j < n; j++) {
    if (!pc_completion_bound(s, term_ctr_at(t, j), depth + 1, budget)) {
      return 0;
    }
  }
  return 1;
}

// Compare one vector of sides with a single bijection, including variables
// shared between different arguments.
static int pc_completion_match(const Term *a, const Term *b, int n) {
  int ab[PC_E_VARS], ba[PC_E_VARS];
  for (int i = 0; i < PC_E_VARS; i++) {
    ab[i] = ba[i] = -1;
  }
  PcAlphaMatch m = {ab, ba, NULL, 0u};
  for (int i = 0; i < n; i++) {
    if (!pc_alpha_rec(a[i], b[i], &m, NULL)) {
      return 0;
    }
  }
  return 1;
}

static int pc_completion_helper(const PcCompletion *s, const PcStep *st) {
  Term f = st->formula, l, r;
  if (st->role == PC_ROLE_NEGCONJ && pc_completion_app(f, PC_LAB_NOT, 1u) &&
      pc_plain_eq(term_ctr_at(f, 0), &l, &r) && pc_completion_app(l, s->yes, 0u) &&
      pc_completion_app(r, s->no, 0u)) {
    return 2;
  }
  if (st->role != PC_ROLE_PLAIN || !pc_plain_eq(f, &l, &r)) {
    return 0;
  }
  if (pc_completion_app(l, s->cond, 4u)) {
    Term x = term_ctr_at(l, 0), y = term_ctr_at(l, 2), z = term_ctr_at(l, 3);
    return term_tag(x) == TAG_FVR && term_tag(y) == TAG_FVR && term_tag(z) == TAG_FVR &&
           term_ext(x) != term_ext(y) && term_ext(x) != term_ext(z) && term_ext(y) != term_ext(z) &&
           term_eq_struct(x, term_ctr_at(l, 1)) && term_eq_struct(y, r) ? 4 : 0;
  }
  if (pc_completion_app(l, s->eq, 2u) && pc_completion_app(r, s->yes, 0u) &&
      term_tag(term_ctr_at(l, 0)) == TAG_FVR && term_eq_struct(term_ctr_at(l, 0), term_ctr_at(l, 1))) {
    return 1;
  }
  return 0;
}

static int pc_completion_extension(const PcCompletion *s, Term source, Term encoded) {
  Term l, r, a, b;
  if (!pc_plain_eq(encoded, &l, &r)) {
    return 0;
  }
  if (pc_completion_app(source, PC_LAB_NOT, 1u) && pc_plain_eq(term_ctr_at(source, 0), &a, &b) &&
      pc_completion_app(l, s->eq, 2u) && pc_completion_app(r, s->no, 0u) &&
      pc_completion_match((Term[]){a, b}, (Term[]){term_ctr_at(l, 0), term_ctr_at(l, 1)}, 2)) {
    return 3;
  }
  // Under the interpretation ifeq(x,y,t,e) = (x == y ? t : e),
  // each failed test must yield exactly the outer right-hand side.
  Term lits[PC_SUP_LITS], left[2 * PC_SUP_LITS], right[2 * PC_SUP_LITS];
  int n = 0, k = 0;
  if (!pc_clause_lits(source, lits, &n) || n < 2 || n > 8) {
    return 0;
  }
  for (int j = 0; j < n - 1; j++) {
    if (!pc_completion_app(lits[j], PC_LAB_NOT, 1u) ||
        !pc_plain_eq(term_ctr_at(lits[j], 0), &a, &b) ||
        !pc_completion_app(l, s->cond, 4u) || !term_eq_struct(term_ctr_at(l, 3), r)) {
      return 0;
    }
    left[k] = a;
    right[k++] = term_ctr_at(l, 0);
    left[k] = b;
    right[k++] = term_ctr_at(l, 1);
    l = term_ctr_at(l, 2);
  }
  if (!pc_plain_eq(lits[n - 1], &a, &b)) {
    return 0;
  }
  left[k] = a;
  right[k++] = l;
  left[k] = b;
  right[k++] = r;
  return pc_completion_match(left, right, k) ? 4 : 0;
}

// A disjunction of ground disequalities forces a domain of at least
// two elements. For fresh true and false, its conditional yields false
// exactly when every test succeeds. Both rows must cite that clause.
static int pc_completion_negative(const PcCompletion *s, Term source, const PcStep *st) {
  u32 yes = pc_lookup("true"), no = pc_lookup("false");
  Term lits[PC_SUP_LITS], a, b, l, r;
  int n = 0;
  if (s->cond == PC_NOT_FOUND || yes == PC_NOT_FOUND || no == PC_NOT_FOUND ||
      pc_label_in_prob(yes) || pc_label_in_prob(no) || pc_max_var(source) ||
      !pc_clause_lits(source, lits, &n) || n < 2 || n > 8) {
    return 0;
  }
  int goal = st->role == PC_ROLE_NEGCONJ;
  if (goal) {
    if (!pc_completion_app(st->formula, PC_LAB_NOT, 1u) ||
        !pc_plain_eq(term_ctr_at(st->formula, 0), &l, &r) ||
        !pc_completion_app(l, yes, 0u) || !pc_completion_app(r, no, 0u)) {
      return 0;
    }
  } else if ((st->role != PC_ROLE_PLAIN && st->role != PC_ROLE_AXIOM) ||
             !pc_plain_eq(st->formula, &l, &r) || !pc_completion_app(r, yes, 0u)) {
    return 0;
  }
  for (int j = 0; j < n; j++) {
    if (!pc_completion_app(lits[j], PC_LAB_NOT, 1u) ||
        !pc_plain_eq(term_ctr_at(lits[j], 0), &a, &b)) {
      return 0;
    }
    if (!goal) {
      if (!pc_completion_app(l, s->cond, 4u) || !term_eq_struct(term_ctr_at(l, 0), a) ||
          !term_eq_struct(term_ctr_at(l, 1), b) || !pc_completion_app(term_ctr_at(l, 3), yes, 0u)) {
        return 0;
      }
      l = term_ctr_at(l, 2);
    }
  }
  if (goal) {
    return 1;
  }
  return pc_completion_app(l, no, 0u) ? 2 : 0;
}

// A model of equality-free clauses can be duplicated if it is a
// singleton. Interpret predicate functions by two values on that domain,
// reserving the fresh constant true for the designated value. Predicates
// must be disjoint from term constructors throughout the original.
static int pc_completion_signature(Term t, int predicate, u8 *signature) {
  if (term_tag(t) == TAG_FVR) {
    return !predicate;
  }
  int ix = pc_ix_of(term_ext(t));
  if (ix < 0 || !islower((unsigned char)pc_sym[ix][0])) {
    return 0;
  }
  for (const char *p = pc_sym[ix] + 1; *p; p++) {
    if (*p != '_' && !isalnum((unsigned char)*p)) {
      return 0;
    }
  }
  u32 n = term_ctr_n(t);
  u8 key = (u8)(1u + 2u * n + predicate);
  if (signature[ix] && signature[ix] != key) {
    return 0;
  }
  signature[ix] = key;
  for (u32 j = 0u; j < n; j++) {
    if (!pc_completion_signature(term_ctr_at(t, j), 0, signature)) {
      return 0;
    }
  }
  return 1;
}

// A mixed problem cannot in general be duplicated. A positive fact
// and a negative goal with the same predicate rule out a singleton.
// Require both to occur among the checked images of cited clauses.
static int pc_completion_predicates(u32 truth, u32 *denied) {
  u8 signature[PC_E_LIMIT * 4] = {0};
  if (truth == PC_NOT_FOUND || pc_label_in_prob(truth) || pc_nsyms > (int)sizeof signature) {
    return 0;
  }
  int goals = 0, mixed = 0;
  for (int i = 0; i < pc_nprob; i++) {
    Term lits[PC_SUP_LITS];
    int n = 0, positive = 0;
    int goal = pc_prob[i].role == PC_ROLE_NEGCONJ;
    if (!pc_prob[i].completion_cnf || !pc_clause_lits(pc_prob[i].formula, lits, &n) ||
        n < 1 || n > 8 || (goal && (n != 1 || ++goals > 1 || pc_max_var(lits[0])))) {
      return 0;
    }
    for (int j = 0; j < n; j++) {
      int neg;
      Term atom = pc_lit_atom(lits[j], &neg), a, b;
      positive += !neg;
      if (pc_plain_eq(atom, &a, &b)) {
        if (goal || !pc_completion_signature(a, 0, signature) ||
            !pc_completion_signature(b, 0, signature)) {
          return 0;
        }
        mixed = 1;
      } else if (!pc_completion_signature(atom, 1, signature)) {
        return 0;
      } else if (goal) {
        *denied = term_ext(atom);
      }
    }
    if (positive != !goal) {
      return 0;
    }
  }
  return goals == 1 ? 1 + mixed : 0;
}

static int pc_completion_atom(Term atom, Term a, Term b, u32 truth,
                              Term *source, Term *image, int *n) {
  Term l, r;
  if (pc_plain_eq(atom, &l, &r)) {
    source[*n] = r;
    image[(*n)++] = b;
  } else {
    if (!pc_completion_app(b, truth, 0u)) {
      return 0;
    }
    l = atom;
  }
  source[*n] = l;
  image[(*n)++] = a;
  return 1;
}

// Every failed condition yields the outer right-hand side. All tests
// and the unique positive literal share a single variable renaming.
static int pc_completion_horn(const PcCompletion *s, u32 truth, Term source, const PcStep *st) {
  Term lits[PC_SUP_LITS], atoms[16], image[16], head = 0, l, r;
  int n = 0, k = 0;
  int goal = st->role == PC_ROLE_NEGCONJ;
  if (!pc_clause_lits(source, lits, &n) || n < 1 || n > 8 ||
      (goal && (n != 1 || !pc_completion_app(lits[0], PC_LAB_NOT, 1u) ||
                !pc_completion_app(st->formula, PC_LAB_NOT, 1u))) ||
      (!goal && st->role != PC_ROLE_PLAIN && st->role != PC_ROLE_AXIOM) ||
      !pc_plain_eq(goal ? term_ctr_at(st->formula, 0) : st->formula, &l, &r)) {
    return 0;
  }
  Term a, b;
  if (n == 1 && pc_plain_eq(lits[0], &a, &b)) {
    return pc_completion_match((Term[]){a, b}, (Term[]){l, r}, 2) ||
           pc_completion_match((Term[]){a, b}, (Term[]){r, l}, 2) ? 2 : 0;
  }
  for (int j = 0; j < n; j++) {
    int neg;
    Term atom = pc_lit_atom(lits[j], &neg);
    if (!neg || goal) {
      if (head) {
        return 0;
      }
      head = atom;
      continue;
    }
    if (!pc_completion_app(l, s->cond, 4u) || !term_eq_struct(term_ctr_at(l, 3), r) ||
        !pc_completion_atom(atom, term_ctr_at(l, 0), term_ctr_at(l, 1), truth, atoms, image, &k)) {
      return 0;
    }
    l = term_ctr_at(l, 2);
  }
  if (!head || !pc_completion_atom(head, l, r, truth, atoms, image, &k) ||
      !pc_completion_match(atoms, image, k)) {
    return 0;
  }
  return goal ? 1 : n == 1 ? 2 : 4;
}

static int pc_completion_original(const PcStep *st) {
  if (strcmp(st->src_file, pc_prob_directive) || pc_nameless(st->src_name)) {
    return 0;
  }
  int j = pc_prob_find(st->src_name);
  if (j < 0 || !pc_prob[j].completion_cnf || st->role != pc_prob[j].role ||
      !pc_alpha_eq(pc_prob[j].formula, st->formula)) {
    return 0;
  }
  for (int k = j + 1; k < pc_nprob; k++) {
    if (!strcmp(pc_prob[k].name, st->src_name)) {
      return 0;
    }
  }
  return 1;
}

// A goal rewrite can already cite inconsistent parents. Check one
// changed site directly, before the general consequence check.
static int pc_completion_site(Term before, Term after, Term l, Term r) {
  while (!term_eq_struct(before, after)) {
    if (pc_pair_instance(before, after, l, r)) {
      return 1;
    }
    if (term_tag(before) != TAG_CTR || term_tag(after) != TAG_CTR ||
        term_ext(before) != term_ext(after) || term_ctr_n(before) != term_ctr_n(after)) {
      return 0;
    }
    u32 n = term_ctr_n(before), pos = n;
    for (u32 j = 0u; j < n; j++) {
      if (!term_eq_struct(term_ctr_at(before, j), term_ctr_at(after, j))) {
        if (pos != n) {
          return 0;
        }
        pos = j;
      }
    }
    if (pos == n) {
      return 0;
    }
    before = term_ctr_at(before, pos);
    after = term_ctr_at(after, pos);
  }
  return 0;
}

static int pc_completion_goal_rw(Term before, Term rule, Term after) {
  Term a, b, l, r, x, y;
  if (!pc_completion_app(before, PC_LAB_NOT, 1u) || !pc_completion_app(after, PC_LAB_NOT, 1u) ||
      !pc_plain_eq(term_ctr_at(before, 0), &a, &b) || !pc_plain_eq(term_ctr_at(after, 0), &x, &y) ||
      !pc_plain_eq(rule, &l, &r) || pc_max_var(before) || pc_max_var(after)) {
    return 0;
  }
  return (term_eq_struct(a, x) && pc_completion_site(b, y, l, r)) ||
         (term_eq_struct(a, y) && pc_completion_site(b, x, l, r)) ||
         (term_eq_struct(b, x) && pc_completion_site(a, y, l, r)) ||
         (term_eq_struct(b, y) && pc_completion_site(a, x, l, r));
}

// No new permissions on a partial match. File imports, ordinary clauses,
// orientations, critical pairs, rewrites and the closing step still go
// through the usual strict checks independently.
static void pc_completion_prepare(void) {
  if (!pc_strict() || pc_nskipped || pc_dangling || pc_tff_seen ||
      pc_prob_state != 1 || pc_prob_unparsed || pc_nprob < 1 || pc_nprob > PC_E_LIMIT ||
      pc_nstep < 1 || pc_nstep > PC_E_LIMIT) {
    return;
  }
  PcCompletion s = {pc_lookup("eq"), pc_lookup("etrue"), pc_lookup("efalse"), pc_lookup("ifeq")};
  if (s.cond != PC_NOT_FOUND) {
    if (s.eq != PC_NOT_FOUND || s.yes != PC_NOT_FOUND || s.no != PC_NOT_FOUND ||
        pc_label_in_prob(s.cond)) {
      return;
    }
  } else if (s.eq == PC_NOT_FOUND || s.yes == PC_NOT_FOUND || s.no == PC_NOT_FOUND ||
             pc_label_in_prob(s.eq) || pc_label_in_prob(s.yes) || pc_label_in_prob(s.no)) {
    return;
  }
  int budget = 32768, helpers = 0, encoded = 0;
  u8 accept[PC_E_LIMIT] = {0};
  for (int i = 0; i < pc_nprob; i++) {
    if (!pc_completion_bound(&s, pc_prob[i].formula, 0, &budget)) {
      return;
    }
  }
  u32 truth = pc_lookup("true");
  u32 denied = PC_NOT_FOUND;
  int horn = s.cond != PC_NOT_FOUND ? pc_completion_predicates(truth, &denied) : 0;
  int witness = 0;
  int images = 0, negative = 0, neg_parent = -1;
  u8 equation[PC_E_LIMIT] = {0};
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *st = &pc_steps[i];
    Term f = st->formula;
    if (!pc_completion_bound(&s, f, 0, &budget) || st->open_fof || st->par_compound) {
      return;
    }
    if (st->completion_source == PC_E_FILE) {
      if (!pc_completion_original(st)) {
        return;
      }
      continue;
    }
    if (st->completion_source == PC_E_NAMED) {
      // Ground subterm aliases are still checked by pc_check_definition.
      Term a, b;
      if (s.cond == PC_NOT_FOUND || st->role != PC_ROLE_AXIOM || !pc_plain_eq(f, &a, &b) ||
          pc_max_var(f) || st->n_new_syms != 1) {
        return;
      }
      u32 label = pc_lookup(st->new_syms[0]);
      if (label == PC_NOT_FOUND || label == s.cond || label == truth || label == pc_lookup("false")) {
        return;
      }
      equation[i] = 1u;
      continue;
    }
    if (st->completion_source == PC_E_BARE) {
      int helper = pc_completion_helper(&s, st);
      if (!helper || (helpers & helper)) {
        return;
      }
      helpers |= helper;
      equation[i] = 1u;
      accept[i] = 1u;
      continue;
    }
    if (st->completion_source != PC_E_INFER || st->n_parents < 1 || st->n_parents > 2) {
      return;
    }
    for (int k = 0; k < st->n_parents; k++) {
      if (st->par[k] < 0 || st->par[k] >= i) {
        return;
      }
    }
    const PcStep *p = &pc_steps[st->par[0]];
    const char *rule = st->rule_name;
    int nnf = !strcmp(rule, "nnf_transformation");
    int sk = !strcmp(rule, "skolemisation");
    int cnf = !strcmp(rule, "cnf_transformation");
    if (nnf || sk || cnf) {
      int n = 0, m = 0;
      Term before[PC_SUP_LITS], after[PC_SUP_LITS];
      if (st->role != PC_ROLE_PLAIN || st->n_parents != 1 ||
          st->status != (nnf ? PC_ST_THM : PC_ST_ESA) ||
          (nnf && p->completion_source != PC_E_FILE) ||
          (sk && strcmp(p->rule_name, "nnf_transformation")) ||
          (cnf && strcmp(p->rule_name, "nnf_transformation") && strcmp(p->rule_name, "skolemisation")) ||
          !pc_clause_lits(pc_strip_forall(p->formula), before, &n) ||
          !pc_clause_lits(pc_strip_forall(f), after, &m) || n != m ||
          !pc_completion_match(before, after, n)) {
        return;
      }
      continue;
    }
    if (!horn && !strcmp(rule, "equality_resolution_with_deletion") &&
        !strcmp(p->rule_name, "cnf_transformation") && pc_unary_clause(st, p->formula)) {
      continue;
    }
    if (!strcmp(rule, "equality_encoding")) {
      if (st->n_parents != 1 || st->status != PC_ST_ESA ||
          (strcmp(p->rule_name, "cnf_transformation") &&
           strcmp(p->rule_name, "equality_resolution_with_deletion"))) {
        return;
      }
      if (horn) {
        int image = pc_completion_horn(&s, truth, p->formula, st);
        if (!image || (image == 1 && (images & 1))) {
          return;
        }
        if (image == 2 && term_ext(p->formula) == denied) {
          witness = 1;
        }
        images |= image;
        equation[i] = 1u;
        accept[i] = 1u;
        continue;
      }
      int kind = pc_completion_extension(&s, p->formula, f);
      if (kind) {
        if (st->role != PC_ROLE_PLAIN || (encoded && (kind != 4 || encoded != kind))) {
          return;
        }
        encoded = kind;
        accept[i] = 1u;
      } else {
        Term a, b, l, r;
        int part = pc_completion_negative(&s, p->formula, st);
        if (part) {
          if ((negative & part) || (negative && neg_parent != st->par[0])) {
            return;
          }
          neg_parent = st->par[0];
          negative |= part;
          encoded = 4;
          accept[i] = 1u;
          continue;
        }
        if (st->role == PC_ROLE_NEGCONJ && s.cond != PC_NOT_FOUND &&
            pc_completion_app(f, PC_LAB_NOT, 1u) && pc_plain_eq(term_ctr_at(f, 0), &l, &r) &&
            pc_completion_app(p->formula, PC_LAB_NOT, 1u) &&
            pc_plain_eq(term_ctr_at(p->formula, 0), &a, &b) &&
            (pc_alpha_eq(p->formula, f) ||
             pc_completion_match((Term[]){a,b}, (Term[]){r,l}, 2))) {
          continue;
        }
        if ((st->role != PC_ROLE_PLAIN && !(st->role == PC_ROLE_AXIOM && s.cond != PC_NOT_FOUND)) ||
            !pc_plain_eq(p->formula, &a, &b) ||
            !pc_plain_eq(f, &l, &r) ||
            (!pc_alpha_eq(p->formula, f) &&
             !pc_completion_match((Term[]){a,b}, (Term[]){r,l}, 2))) {
          return;
        }
      }
      continue;
    }
    if (st->status != PC_ST_THM || st->role != PC_ROLE_PLAIN) {
      return;
    }
    if (horn) {
      for (int k = 0; k < st->n_parents; k++) {
        if (!equation[st->par[k]]) {
          return;
        }
      }
      Term l, r;
      equation[i] = pc_plain_eq(f, &l, &r) ||
                    (pc_completion_app(f, PC_LAB_NOT, 1u) && pc_plain_eq(term_ctr_at(f, 0), &l, &r));
      if (!equation[i] && strcmp(rule, "trivial_inequality_removal")) {
        return;
      }
    }
    if (!strcmp(rule, "orient")) {
      Term a, b, l, r;
      if (st->n_parents != 1 || !pc_plain_eq(p->formula, &a, &b) || !pc_plain_eq(f, &l, &r) ||
          (!pc_alpha_eq(p->formula, f) && !pc_completion_match((Term[]){a,b}, (Term[]){r,l}, 2))) {
        return;
      }
    } else if (!strcmp(rule, "cp") || !strcmp(rule, "rw")) {
      if (horn && st->n_parents == 2) {
        Term q = pc_steps[st->par[1]].formula;
        if ((pc_completion_app(f, PC_LAB_NOT, 1u) || pc_completion_app(p->formula, PC_LAB_NOT, 1u) ||
             pc_completion_app(q, PC_LAB_NOT, 1u)) &&
            (strcmp(rule, "rw") || !pc_completion_goal_rw(p->formula, q, f))) {
          return;
        }
      }
      // A one-parent rewrite closes a chain by copying its last result.
      if (st->n_parents != 2 && (strcmp(rule, "rw") || !term_eq_struct(p->formula, f))) {
        return;
      }
    } else if (!strcmp(rule, "trivial_inequality_removal")) {
      Term l, r;
      if (i != pc_nstep - 1 || st->n_parents != 1 || !pc_completion_app(f, PC_LAB_FALSE, 0u) ||
          !pc_completion_app(p->formula, PC_LAB_NOT, 1u) ||
          !pc_plain_eq(term_ctr_at(p->formula, 0), &l, &r) || !term_eq_struct(l, r)) {
        return;
      }
    } else {
      return;
    }
  }
  if ((!negative || negative == 3) &&
      (horn ? images == 7 && helpers == 4 && (horn == 1 || witness) : encoded && helpers == encoded) &&
      !strcmp(pc_steps[pc_nstep - 1].rule_name, "trivial_inequality_removal")) {
    for (int i = 0; i < pc_nstep; i++) {
      pc_steps[i].completion_checked = accept[i];
      pc_steps[i].completion_values = negative == 3 && pc_steps[i].completion_source == PC_E_NAMED;
    }
  }
}
