// --- the EPR lane: Inst-Gen and grounding to SAT ---------------------------
// On an effectively propositional clause set (no function symbol of
// positive arity), fol_instgen (src/fol/instgen.c) decides by
// instantiation and the CDCL solver.  Its answers reach the portfolio as
// the pre-pass's do:
//
// * Unsatisfiable: the proof is the conversion lineage of the input
//   clauses used, one `instantiate` record per ground instance in the
//   solver's unsatisfiable core (the variables left mapped to one
//   constant of the problem, which keeps the core unsatisfiable), the
//   equality axioms the core uses (premise-free theory steps), and one
//   $false record citing the instances; the checker decides that last
//   step by its propositional route (tools/proof_check.c).
// * Satisfiable: only after a full grounding, and only once the model
//   (the constants quotiented by its equations, each predicate read at
//   the representatives) makes every ORIGINAL record true (epr_eval,
//   quantifiers ranging over the classes), under the claim refusals of
//   the one-element and finite-model claims (fof_model_refusal).

#define EPR_GROUND_LITS 1e7
#define EPR_LIT_BUDGET  2e7
#define EPR_EVAL_BUDGET 3e8

static int epr_poll(void *arg) {
  (void)arg;
  return cli_fe_late();
}

// Which procedures a run may use: grounding to SAT where the grounding
// fits EPR_GROUND_LITS, Inst-Gen where it does not.
enum { EPR_GROUND = 1, EPR_INSTGEN = 2, EPR_BOTH = 3 };

static FolIgOpts epr_opts(int mode) {
  FolIgOpts o;
  memset(&o, 0, sizeof o);
  o.no_instgen  = (mode & EPR_INSTGEN) == 0;
  o.no_ground   = (mode & EPR_GROUND) == 0;
  o.poll        = epr_poll;
  o.lab_true    = PC_LAB_TRUE;
  o.lab_false   = PC_LAB_FALSE;
  const char *e = getenv("THVM_ATP_EPR_GROUND");
  o.ground_lits = (e != NULL) ? atof(e) : EPR_GROUND_LITS;
  o.lit_budget  = EPR_LIT_BUDGET;
  return o;
}

// --- the refutation ---------------------------------------------------------

typedef struct {
  FolIg *g;
  Term  *cterm;               // constant -> its term, made on demand
  Term   bot;                 // what the solver's bot prints as
} EprPrint;

static Term epr_const_term(EprPrint *p, u32 c) {
  if (c == p->g->bot) {
    return p->bot;
  }
  if (p->cterm[c] == 0) {
    p->cterm[c] = term_new_ctr(p->g->clab[c], NULL, 0u);
  }
  return p->cterm[c];
}

// A constant for bot: the problem's first, else a fresh name.
static Term epr_bot_term(const FolIg *g) {
  for (u32 c = 0; c < g->nconst; c++) {
    if (c != g->bot) {
      return term_new_ctr(g->clab[c], NULL, 0u);
    }
  }
  char name[32];
  for (u32 k = 0;; k++) {
    snprintf(name, sizeof name, k == 0u ? "epr_c" : "epr_c%u", k);
    if (pc_lookup(name) == PC_NOT_FOUND) {
      u32 lab = pc_intern(name);
      return (lab == PC_NOT_FOUND) ? 0 : term_new_ctr(lab, NULL, 0u);
    }
  }
}

// t with the variable names[v] at val[v].
static Term epr_subst(EprPrint *p, Term t, const u32 *names, const u32 *val, u32 nv) {
  if (term_tag(t) == TAG_FVR) {
    for (u32 v = 0; v < nv; v++) {
      if (names[v] == term_ext(t)) {
        return epr_const_term(p, val[v]);
      }
    }
    return p->bot;
  }
  u32  ar = term_ctr_n(t);
  Term kids[64];
  if (ar == 0u || ar > 64u) {
    return t;
  }
  for (u32 i = 0; i < ar; i++) {
    kids[i] = epr_subst(p, term_ctr_at(t, i), names, val, nv);
  }
  return term_new_ctr(term_ext(t), kids, ar);
}

// The text of an instance over ground terms: the clause with the values that
// the instance's argument words give its variables.
static char *epr_terms_text(EprPrint *p, u32 c) {
  const FolIg     *g  = p->g;
  const IgTmpl    *tm = &g->tm[g->cl[c].t];
  const FolClause *fc = tm->fc;
  const u32       *a  = g->arg + g->cl[c].arg;
  FolLit *lits = (FolLit *)malloc(((size_t)fc->n_lits + 1u) * sizeof(FolLit));
  u32    *val  = (u32 *)malloc(((size_t)tm->nvars + 1u) * sizeof(u32));
  char   *txt  = NULL;
  if (lits != NULL && val != NULL) {
    for (u32 v = 0; v < tm->nvars; v++) {
      val[v] = g->bot;
    }
    for (u32 k = 0; k < tm->nargs; k++) {
      u32 x = g->ta[tm->arg + k];
      if (x & IG_VAR) {
        val[x & ~IG_VAR] = a[k] & IG_VAR ? g->bot : a[k];
      }
    }
    for (u32 i = 0; i < fc->n_lits; i++) {
      lits[i].sign = fc->lits[i].sign;
      lits[i].atom = epr_subst(p, fc->lits[i].atom, g->terms->name + tm->name, val, tm->nvars);
    }
    FolClause tmp = { lits, fc->n_lits };
    txt = prov_clause_text(&tmp);
  }
  free(lits);
  free(val);
  return txt;
}

// The text of clause c of S, its variables at bot, literal by literal as
// its template's clause reads.
static char *epr_inst_text(EprPrint *p, u32 c) {
  if (p->g->terms != NULL) {
    return epr_terms_text(p, c);
  }
  const FolIg     *g  = p->g;
  const IgCl      *cl = &g->cl[c];
  const IgTmpl    *tm = &g->tm[cl->t];
  const FolClause *fc = tm->fc;
  const u32       *a  = g->arg + cl->arg;
  FolLit *lits = (FolLit *)malloc(((size_t)fc->n_lits + 1u) * sizeof(FolLit));
  Term   *kids = NULL;
  u32     kcap = 0u;
  if (lits == NULL) {
    return NULL;
  }
  u64 off = 0;
  for (u32 i = 0; i < fc->n_lits; i++) {
    Term at = fc->lits[i].atom;
    u32  ar = term_ctr_n(at);
    lits[i].sign = fc->lits[i].sign;
    if (ar == 0u) {
      lits[i].atom = at;
      continue;
    }
    if (!ig_grow32((void **)&kids, &kcap, ar, sizeof(Term))) {
      free(lits);
      return NULL;
    }
    for (u32 j = 0; j < ar; j++) {
      u32 x = a[off + j];
      kids[j] = epr_const_term(p, (x & IG_VAR) ? g->bot : x);
    }
    lits[i].atom = term_new_ctr(term_ext(at), kids, ar);
    off += ar;
  }
  FolClause tmp = { lits, fc->n_lits };
  char *txt = prov_clause_text(&tmp);
  free(kids);
  free(lits);
  return txt;
}

// A checked step cites at most PC_MAX_PARENTS records
// (tools/proof_check.c): a larger core closes through conjunctions of
// EPR_CHUNK of its clauses each.
#define EPR_CHUNK 1000u

// The refutation from the core into the proof buffer; 0 when a record
// cannot be printed.
static int epr_emit(FolIg *g, FILE *out) {
  EprPrint p = { g, NULL, 0 };
  p.cterm = (Term *)calloc((size_t)g->nconst + 1u, sizeof(Term));
  u8 *leaf = (u8 *)calloc((size_t)g->ntm + 1u, 1u);
  char **names = (char **)calloc((size_t)g->ncore + 1u, sizeof(char *));
  char **texts = (char **)calloc((size_t)g->ncore + 1u, sizeof(char *));
  int chunked = g->ncore > EPR_CHUNK;
  int ok = p.cterm != NULL && leaf != NULL && names != NULL && texts != NULL;
  if (ok) {
    p.bot = epr_bot_term(g);
    ok = p.bot != 0;
    for (u32 i = 0; i < g->o.nterms; i++) {
      p.cterm[1u + i] = g->o.terms[i];
    }
  }
  for (u32 k = 0; ok && k < g->ncore; k++) {
    u32 c = g->core[k];
    u32 t = g->cl[c].t;
    const IgTmpl *tm = &g->tm[t];
    char parent[48];
    if (tm->src != IG_NONE) {
      snprintf(parent, sizeof parent, "c%u", tm->src);
      if (!leaf[t] && !prov_emit_cnf(out, (int)tm->src)) {
        char *txt = prov_clause_text(tm->fc);
        if (txt == NULL) {
          ok = 0;
          break;
        }
        snprintf(parent, sizeof parent, "epr_in%u", tm->src);
        fprintf(out, "cnf(%s, axiom, %s, file('%s')).\n", parent, txt, g_cli_probpath);
        free(txt);
        leaf[t] = 2u;
      } else if (leaf[t] == 2u) {
        snprintf(parent, sizeof parent, "epr_in%u", tm->src);
      }
      if (leaf[t] == 0u) {
        leaf[t] = 1u;
      }
    } else {
      snprintf(parent, sizeof parent, "epr_ax%u", t);
      if (!leaf[t]) {
        char *txt = prov_clause_text(tm->fc);
        if (txt == NULL) {
          ok = 0;
          break;
        }
        fprintf(out, "cnf(%s, plain, %s, inference(equality_axiom, [status(thm)], "
                     "[theory(equality)])).\n", parent, txt);
        free(txt);
        leaf[t] = 1u;
      }
    }
    if (tm->nvars == 0u) {
      names[k] = strdup(parent);
      texts[k] = chunked ? prov_clause_text(tm->fc) : NULL;
      ok = names[k] != NULL && (!chunked || texts[k] != NULL);
      continue;
    }
    char *txt = epr_inst_text(&p, c);
    if (txt == NULL) {
      ok = 0;
      break;
    }
    char nm[32];
    snprintf(nm, sizeof nm, "epr_g%u", c);
    fprintf(out, "cnf(%s, plain, %s, inference(instantiate, [status(thm)], [%s])).\n",
            nm, txt, parent);
    names[k] = strdup(nm);
    texts[k] = chunked ? txt : NULL;
    if (!chunked) {
      free(txt);
    }
    ok = names[k] != NULL;
  }
  u32 nk = 0u;
  for (u32 k0 = 0; ok && chunked && k0 < g->ncore; k0 += EPR_CHUNK, nk++) {
    u32 k1 = (k0 + EPR_CHUNK < g->ncore) ? k0 + EPR_CHUNK : g->ncore;
    fprintf(out, "fof(epr_k%u, plain, (", nk);
    for (u32 k = k0; k < k1; k++) {
      fprintf(out, "%s(%s)", k == k0 ? "" : " & ", texts[k]);
    }
    fputs("), inference(conjunction, [status(thm)], [", out);
    for (u32 k = k0; k < k1; k++) {
      fprintf(out, "%s%s", k == k0 ? "" : ", ", names[k]);
    }
    fputs("])).\n", out);
  }
  if (ok) {
    fputs("cnf(epr_refutation, plain, $false, inference(sat_refutation, "
          "[status(thm)], [", out);
    for (u32 k = 0; k < (chunked ? nk : g->ncore); k++) {
      if (chunked) {
        fprintf(out, "%sepr_k%u", k == 0u ? "" : ", ", k);
      } else {
        fprintf(out, "%s%s", k == 0u ? "" : ", ", names[k]);
      }
    }
    fputs("])).\n", out);
  }
  for (u32 k = 0; names != NULL && texts != NULL && k < g->ncore; k++) {
    free(names[k]);
    free(texts[k]);
  }
  free(names);
  free(texts);
  free(leaf);
  free(p.cterm);
  return ok;
}

static int epr_proof(FolIg *g) {
  g_cli_prepass_proof = NULL;
  prov_reset_emitted();
  char  *bufp = NULL;
  size_t plen = 0;
  FILE  *ms   = open_memstream(&bufp, &plen);
  if (ms == NULL) {
    return 0;
  }
  fprintf(ms, "%% SZS output start Proof for %s\n", g_cli_probpath);
  int ok = epr_emit(g, ms);
  fprintf(ms, "%% SZS output end Proof for %s\n", g_cli_probpath);
  fclose(ms);
  prepass_save_proof(bufp, ok, 1);
  return ok && g_cli_prepass_proof != NULL;
}

// --- the model check --------------------------------------------------------

typedef struct {
  FolIg  *g;
  u32    *rep;                 // constant -> its class's representative
  IgClassTab ct;               // predicate atoms by their classes
  u32    *home;                // the constants of each sort by representative, ascending
  u32    *dom;                 // the representatives
  u32     nd;
  u32    *env;                 // variable id -> element, IG_NONE unbound
  u32     env_cap;
  u32    *key;
  u32     key_cap;
  double  work;
  u8      stop;
} EprEval;

// The element term t denotes, or IG_NONE when it is not a variable or a
// constant.  A constant the clauses lost takes the first element.
static u32 epr_term(EprEval *e, Term t) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    return (id < e->env_cap) ? e->env[id] : IG_NONE;
  }
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) != 0u) {
    return IG_NONE;
  }
  u32 lab = term_ext(t);
  u32 c = ig_sym_find(e->g->ch, e->g->ch_cap, &lab, 1u, e->g, 0);
  return (c == IG_NONE) ? e->dom[0] : e->rep[c];
}

// The constant of place j of p that x is read at (src/fol/instgen_ranges.c):
// x where the place's sort has it, else the sort's first.
static u32 epr_home(const EprEval *e, u32 p, u32 j, u32 x) {
  const FolIg *g = e->g;
  if (g->nsort == 0u) {
    return x;
  }
  u32 s = g->psort[g->place[p] + j], lo = g->rangeo[s], hi = g->rangeo[s + 1u];
  while (lo < hi) {
    u32 mid = lo + (hi - lo) / 2u;
    if (e->home[mid] == x) {
      return x;
    }
    if (e->home[mid] < x) {
      lo = mid + 1u;
    } else {
      hi = mid;
    }
  }
  return e->home[g->rangeo[s]];
}

static int epr_atom(EprEval *e, Term a) {
  u32 lab = term_ext(a);
  u32 ar  = term_ctr_n(a);
  e->work += 1.0;
  if (ar == 0u && lab == PC_LAB_TRUE) {
    return 1;
  }
  if (ar == 0u && lab == PC_LAB_FALSE) {
    return 0;
  }
  if (lab >= PC_LAB_NOT && lab <= PC_LAB_EX) {
    return -1;
  }
  if (ar == 2u && (lab == PC_LAB_EQ || fol_label_is_eq(lab))) {
    u32 x = epr_term(e, term_ctr_at(a, 0u));
    u32 y = epr_term(e, term_ctr_at(a, 1u));
    return (x == IG_NONE || y == IG_NONE) ? -1 : (x == y);
  }
  u32 k[2] = { lab, ar };
  u32 p = ig_sym_find(e->g->ph, e->g->ph_cap, k, 2u, e->g, 1);
  if (p == IG_NONE) {
    return 0;
  }
  if (!ig_grow32((void **)&e->key, &e->key_cap, (u64)ar + 1u, sizeof(u32))) {
    return -1;
  }
  e->key[0] = p;
  for (u32 j = 0; j < ar; j++) {
    u32 x = epr_term(e, term_ctr_at(a, j));
    if (x == IG_NONE) {
      return -1;
    }
    e->key[1u + j] = epr_home(e, p, j, x);
  }
  u32 x = e->ct.slot[ig_class_slot(e->g, e->rep, &e->ct, e->key)];
  return (x != 0u && ig_model_true(e->g, x - 1u)) ? 1 : 0;
}

static int epr_eval(EprEval *e, Term f, u32 depth);

// Bind variable id to x; the previous binding.
static u32 epr_bind(EprEval *e, u32 id, u32 x) {
  if (id >= e->env_cap) {
    u32 old = e->env_cap;
    if (!ig_grow32((void **)&e->env, &e->env_cap, (u64)id + 1u, sizeof(u32))) {
      e->stop = 1u;
      return IG_NONE;
    }
    for (u32 i = old; i < e->env_cap; i++) {
      e->env[i] = IG_NONE;
    }
  }
  u32 prev = e->env[id];
  e->env[id] = x;
  return prev;
}

typedef struct {
  Term *part;
  u32  *lvl;
  u32   n, cap;
} EprParts;

// The parts of f under the n-ary connective lab, flattened.
static int epr_parts(EprParts *ps, Term f, u32 lab) {
  if (term_tag(f) == TAG_CTR && term_ext(f) == lab) {
    for (u32 i = 0; i < term_ctr_n(f); i++) {
      if (!epr_parts(ps, term_ctr_at(f, i), lab)) {
        return 0;
      }
    }
    return 1;
  }
  u32 cap = ps->cap;
  if (!ig_grow32((void **)&ps->part, &ps->cap, (u64)ps->n + 1u, sizeof(Term)) ||
      !ig_grow32((void **)&ps->lvl, &cap, (u64)ps->n + 1u, sizeof(u32))) {
    return 0;
  }
  ps->part[ps->n++] = f;
  return 1;
}

// 1 + the last of the block's variables vars[0..k) that t mentions.
static u32 epr_level(Term t, const u32 *vars, u32 k, u32 depth) {
  if (depth > 4000u) {
    return k;
  }
  if (term_tag(t) == TAG_FVR) {
    for (u32 i = k; i-- > 0u;) {
      if (vars[i] == term_ext(t)) {
        return i + 1u;
      }
    }
    return 0u;
  }
  if (term_tag(t) != TAG_CTR) {
    return 0u;
  }
  u32 m = 0u;
  for (u32 i = 0; i < term_ctr_n(t) && m < k; i++) {
    u32 l = epr_level(term_ctr_at(t, i), vars, k, depth + 1u);
    if (l > m) {
      m = l;
    }
  }
  return m;
}

// A block of like quantifiers over vars[0..k): all = 1 searches for a
// binding falsifying every part (of a disjunction), all = 0 for one
// satisfying every part (of a conjunction), each part tried as soon as
// the variables it mentions are bound.
static int epr_block(EprEval *e, const EprParts *ps, const u32 *vars, u32 k, int all,
                     u32 d, u32 depth) {
  for (u32 i = 0; i < ps->n; i++) {
    if (ps->lvl[i] != d) {
      continue;
    }
    int r = epr_eval(e, ps->part[i], depth + 1u);
    if (r < 0) {
      return -1;
    }
    if (all ? r : !r) {
      return all ? 1 : 0;
    }
  }
  if (d == k) {
    return all ? 0 : 1;
  }
  for (u32 x = 0; x < e->nd; x++) {
    u32 prev = epr_bind(e, vars[d], e->dom[x]);
    if (e->stop) {
      return -1;
    }
    int r = epr_block(e, ps, vars, k, all, d + 1u, depth);
    e->env[vars[d]] = prev;
    if (r < 0) {
      return -1;
    }
    if (all ? !r : r) {
      return all ? 0 : 1;
    }
  }
  return all ? 1 : 0;
}

static int epr_quant(EprEval *e, Term f, u32 depth) {
  u32 lab = term_ext(f);
  int all = (lab == FOL_LAB_ALL);
  u32 *vars = NULL;
  u32  k = 0u, cap = 0u;
  Term body = f;
  while (term_tag(body) == TAG_CTR && term_ext(body) == lab && term_ctr_n(body) == 2u) {
    Term v = term_ctr_at(body, 0u);
    if (term_tag(v) != TAG_FVR || !ig_grow32((void **)&vars, &cap, (u64)k + 1u, sizeof(u32))) {
      free(vars);
      return -1;
    }
    vars[k++] = term_ext(v);
    body = term_ctr_at(body, 1u);
  }
  EprParts ps = { NULL, NULL, 0u, 0u };
  int r = -1;
  if (epr_parts(&ps, body, all ? FOL_LAB_OR : FOL_LAB_AND)) {
    for (u32 i = 0; i < ps.n; i++) {
      ps.lvl[i] = epr_level(ps.part[i], vars, k, 0u);
    }
    r = epr_block(e, &ps, vars, k, all, 0u, depth);
  }
  free(ps.part);
  free(ps.lvl);
  free(vars);
  return r;
}

// The truth of f in the model: 1 / 0, -1 when it cannot be read or the
// budget or the wall ran out.
static int epr_eval(EprEval *e, Term f, u32 depth) {
  if (depth > 4000u || e->stop || term_tag(f) != TAG_CTR) {
    return -1;
  }
  if (e->work > EPR_EVAL_BUDGET || ((u64)e->work & 0xFFFFu) == 0u) {
    if (e->work > EPR_EVAL_BUDGET || cli_fe_late()) {
      e->stop = 1u;
      return -1;
    }
  }
  u32 lab = term_ext(f);
  u32 n   = term_ctr_n(f);
  switch (lab) {
    case FOL_LAB_NOT: {
      int r = epr_eval(e, term_ctr_at(f, 0u), depth + 1u);
      return (r < 0) ? -1 : !r;
    }
    case FOL_LAB_AND:
    case FOL_LAB_OR: {
      int any = 0, unk = 0;
      for (u32 i = 0; i < n; i++) {
        int r = epr_eval(e, term_ctr_at(f, i), depth + 1u);
        if (r < 0) {
          unk = 1;
        } else if ((lab == FOL_LAB_OR) == (r == 1)) {
          any = 1;
          break;
        }
      }
      if (any) {
        return (lab == FOL_LAB_OR) ? 1 : 0;
      }
      return unk ? -1 : (lab == FOL_LAB_AND);
    }
    case FOL_LAB_IMP:
    case FOL_LAB_IFF: {
      int a = epr_eval(e, term_ctr_at(f, 0u), depth + 1u);
      if (a < 0) {
        return -1;
      }
      if (lab == FOL_LAB_IMP && !a) {
        return 1;
      }
      int b = epr_eval(e, term_ctr_at(f, 1u), depth + 1u);
      if (b < 0) {
        return -1;
      }
      return (lab == FOL_LAB_IMP) ? b : (a == b);
    }
    case FOL_LAB_ALL:
    case FOL_LAB_EX:
      return epr_quant(e, f, depth);
    default:
      return epr_atom(e, f);
  }
}

static int epr_u32_cmp(const void *a, const void *b) {
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  return (x > y) - (x < y);
}

// Every original record true in the model of g's last solve: 1; 0 when
// one is false, -1 when one cannot be read in time.  A predicate holds of a tuple of classes when its atom over them does
// (the repaired model gives every atom over the same classes one value);
// atoms the grounding never made at the places' own constants are false.
static int epr_check(FolIg *g) {
  EprEval e;
  memset(&e, 0, sizeof e);
  e.g   = g;
  e.rep = (u32 *)malloc(((size_t)g->nconst + 1u) * sizeof(u32));
  e.dom = (u32 *)malloc(((size_t)g->nconst + 1u) * sizeof(u32));
  u32 nr = g->nsort != 0u ? g->rangeo[g->nsort] : 0u;
  e.home = (u32 *)malloc(((size_t)nr + 1u) * sizeof(u32));
  if (e.rep == NULL || e.dom == NULL || e.home == NULL || g->sat->model == NULL || g_oe_nform <= 0 ||
      !ig_class_tab_new(g, &e.ct)) {
    free(e.rep);
    free(e.dom);
    free(e.home);
    free(e.ct.slot);
    return -1;
  }
  ig_classes(g, e.rep);
  for (u32 k = 0; k < nr; k++) {
    e.home[k] = e.rep[g->range[k]];
  }
  for (u32 s = 0; s < g->nsort; s++) {
    qsort(e.home + g->rangeo[s], g->rangeo[s + 1u] - g->rangeo[s], sizeof(u32), epr_u32_cmp);
  }
  for (u32 a = 0; a < g->natoms; a++) {
    const u32 *k = g->ak + g->aoff[a];
    if (k[0] < 2u) {
      continue;
    }
    u32 s = ig_class_slot(g, e.rep, &e.ct, k);
    if (e.ct.slot[s] == 0u) {
      e.ct.slot[s] = a + 1u;
    }
  }
  for (u32 c = 0; c < g->nconst; c++) {
    if ((c != g->bot || g->nconst == 1u) && e.rep[c] == c) {
      e.dom[e.nd++] = c;
    }
  }
  int ok = (e.nd > 0u) ? 1 : -1;
  for (int r = 0; ok == 1 && r < g_oe_nform; r++) {
    ok = epr_eval(&e, g_oe_form[r].formula, 0u);
  }
  free(e.rep);
  free(e.dom);
  free(e.home);
  free(e.env);
  free(e.key);
  free(e.ct.slot);
  return ok;
}

// --- the lane ---------------------------------------------------------------

static const char *g_epr_why = NULL;

// Decide cls[0..ncl), the whole clausified problem, by the procedures of
// mode: 1 refuted (with the proof under --proof), 2 a model checked
// against the records of text, else 0 with g_epr_why.
static int epr_run(FolClause **cls, int ncl, const char *text, int mode) {
  // The instances range over every constant, whatever its sort.
  if (fol_sorted()) {
    g_epr_why = "sorted equality";
    return 0;
  }
  FolIgOpts o = epr_opts(mode);
  FolIg *g = fol_instgen(cls, (u32)ncl, &o);
  int r = 0;
  if (g == NULL) {
    g_epr_why = "out of memory";
    return 0;
  }
  g_epr_why = g->why;
  if (g->status == FOL_IG_UNSAT) {
    r = (!g_cli_want_proof || epr_proof(g)) ? 1 : 0;
    if (r == 0) {
      g_epr_why = "the refutation could not be printed";
    }
  } else if (g->status == FOL_IG_SAT && !g->full) {
    g_epr_why = "saturated without a full grounding (no model to check)";
  } else if (g->status == FOL_IG_SAT) {
    u8  *skind  = (u8 *)calloc((size_t)pc_nsyms + 1u, 1u);
    u32 *sarity = (u32 *)calloc((size_t)pc_nsyms + 1u, sizeof(u32));
    const char *why = (skind == NULL || sarity == NULL) ? "out of memory"
                      : (text == NULL) ? "no problem text"
                      : fof_model_refusal(text, skind, sarity);
    int ck = (why == NULL) ? epr_check(g) : 1;
    if (ck == 0) {
      why = "a record is not true in the model";
    } else if (ck < 0) {
      why = "the model check stopped (the wall or its budget)";
    }
    free(skind);
    free(sarity);
    g_epr_why = why;
    r = (why == NULL) ? 2 : 0;
  }
  if (getenv("THVM_ATP_VERBOSE") != NULL) {
    fprintf(stderr, "EPR: %s by %s, %u clause(s), %u atom(s), %u round(s), %u solve(s), core %u%s%s\n",
            r == 1 ? "refuted" : r == 2 ? "model" : "undecided",
            g->full ? "grounding" : "Inst-Gen", g->ncl, g->natoms, g->rounds, g->solves,
            g->ncore, g_epr_why != NULL ? ": " : "",
            g_epr_why != NULL ? g_epr_why : "");
  }
  fol_ig_free(g);
  return r;
}

// run(arg) until slice_end, its term heap released: its result, or 0 when it
// was cut short.
static int epr_trapped(int (*run)(void *), void *arg, double slice_end, double deadline, u64 heap_base) {
  if (slice_end > deadline) {
    slice_end = deadline;
  }
  if (slice_end <= cli_wall_now() || embedded_abort_requested()) {
    return 0;
  }
  double   saved_fe      = g_cli_fe_deadline;
  jmp_buf *saved_giveup  = g_tp_giveup_trap;
  jmp_buf *saved_exhaust = thvm_heap_exhaust_jmp;
  jmp_buf  jb;
  g_cli_fe_deadline = slice_end;
  g_tp_giveup_trap = thvm_heap_exhaust_jmp = &jb;
  thvm_heap_exhausted = 0;
  int r = 0;
  if (setjmp(jb) == 0) {
    r = run(arg);
  } else {
    g_cli_prepass_proof = NULL;
    prov_reset_emitted();
  }
  thvm_heap_exhausted = 0;
  g_embedded_oom = 0;
  g_tp_giveup_trap = saved_giveup;
  thvm_heap_exhaust_jmp = saved_exhaust;
  g_cli_fe_deadline = saved_fe;
  HEAP_NEXT = heap_base;
  return r;
}

typedef struct {
  FolClause **cls;
  int         ncl;
  const char *text;
  int         mode;
} EprCall;

static int epr_call(void *arg) {
  const EprCall *c = (const EprCall *)arg;
  return epr_run(c->cls, c->ncl, c->text, c->mode);
}

// The lane in the in-process portfolio (tools/atp_cli/tptp_portfolio.c):
// epr_run by the procedures of mode. Without text no model is claimed.
static int epr_slice(FolClause **cls, int ncl, const char *text, int mode, double slice_end,
                     double deadline, u64 heap_base) {
  EprCall c = { cls, ncl, text, mode };
  return epr_trapped(epr_call, &c, slice_end, deadline, heap_base);
}

#ifndef THVM_TPTP_EMBEDDED
static int epr_slice_mode(void) {
  const char *e = getenv("THVM_ATP_EPR_SLICE");
  return e != NULL && atoi(e) >= 2;
}

// The epr lane (--epr-slice=2): the procedure alone over the whole wall,
// then give up.  Called by tp_fof_load once the clauses carry their
// conversion lineage.
static void epr_lane(FolClause **cls, int ncl, const char *text) {
  if (!epr_slice_mode() || g_fof_split_child) {
    return;
  }
  g_tp_giveup_hook = NULL;
  int r = epr_run(cls, ncl, text, EPR_BOTH);
  if (r == 0) {
    char why[200];
    snprintf(why, sizeof why, "EPR: %s", g_epr_why != NULL ? g_epr_why : "undecided");
    tp_giveup(why);
  }
  if (g_cli_szs_wanted) {
    printf("%% SZS status %s for %s\n",
           r == 1 ? (g_cli_fof_conjecture ? "Theorem" : "Unsatisfiable")
                  : (g_cli_fof_conjecture ? "CounterSatisfiable" : "Satisfiable"),
           g_cli_probpath);
  }
  if (r == 1 && g_cli_want_proof && g_cli_prepass_proof != NULL) {
    cli_proof_write(stdout, g_cli_prepass_proof, strlen(g_cli_prepass_proof));
  }
  fflush(stdout);
  exit(0);
}
#endif
