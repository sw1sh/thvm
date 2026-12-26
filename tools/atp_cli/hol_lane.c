// ===================================================================
// The higher-order search on THF input
// ===================================================================
//
// Reads the problem's thf records with thf_read.c, turns them into the
// normal terms of src/hol/ (no encoding: lambda terms, Booleans and function
// variables stay what they are) and runs the configurations of HOL_LANES in
// their slots. docs/ATP/higher_order_search.md.

enum { HOL_NODES = 12000000, HOL_BINDERS = 4096 };

typedef struct {
  Hol     *h;
  ThVar   *scope[HOL_BINDERS];
  int      n;
} HolRead;

static char *hol_lane_name(Hol *h, const char *s) {
  size_t n = strlen(s) + 1;
  char  *p = (char *)hol_alloc(h, n);
  memcpy(p, s, n);
  return p;
}

static HolTy hol_from_type(Hol *h, ThTy *t) {
  if (t->used == 0) {
    t->used = (int)(t->fun ? hol_type(h, hol_from_type(h, t->dom), hol_from_type(h, t->cod), NULL)
                    : t == g_th_o ? h->o
                                  : hol_type(h, 0, 0, hol_lane_name(h, t->name)));
  }
  return (HolTy)t->used;
}

static HolTm hol_from_const(Hol *h, ThConst *c) {
  if (c->seen == 0) {
    int choice = c->description_domain != NULL;
    if (choice && c->definite) {
      i10_fail(I10_RC_INPUT, "definite description");
    }
    c->seen = (int)hol_sym(h, hol_lane_name(h, c->name), hol_from_type(h, c->ty),
                           choice ? HOLS_CHOICE : HOLS_USER);
  }
  return h->sym[c->seen].tm;
}

static HolTm hol_from_term(HolRead *r, const ThTm *t) {
  Hol *h = r->h;
  if (h->over) {
    return h->tru;
  }
  switch (t->k) {
    case THK_VAR: {
      for (int i = r->n; i > 0; i--) {
        if (r->scope[i - 1] == t->v) {
          return hol_bv(h, (u32)(r->n - i), hol_from_type(h, t->v->ty));
        }
      }
      i10_fail(I10_RC_INPUT, "free variable %s", t->v->name);
    }
    case THK_CONST: {
      if (t->type_args != NULL) {
        i10_fail(I10_RC_INPUT, "polymorphic constant %s", t->c->name);
      }
      return hol_from_const(h, t->c);
    }
    case THK_APP: {
      HolTm f = hol_from_term(r, t->a);
      return hol_app(h, f, hol_from_term(r, t->b));
    }
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      if (r->n == HOL_BINDERS) {
        i10_fail(I10_RC_INPUT, "too many binders");
      }
      r->scope[r->n++] = t->v;
      HolTm b = hol_from_term(r, t->a);
      r->n--;
      HolTy ty = hol_from_type(h, t->v->ty);
      b = hol_lam(h, ty, b);
      return t->k == THK_LAM ? b
                             : hol_app(h, hol_logical(h, t->k == THK_ALL ? HOLS_PI : HOLS_SIGMA, ty), b);
    }
    case THK_NOT: {
      return hol_not(h, hol_from_term(r, t->a));
    }
    case THK_EQ: {
      HolTm a = hol_from_term(r, t->a);
      return hol_eq(h, a, hol_from_term(r, t->b));
    }
    case THK_TRUE: {
      return h->tru;
    }
    case THK_FALSE: {
      return h->fls;
    }
    case THK_BIN: {
      HolTm a = hol_from_term(r, t->a);
      HolTm b = hol_from_term(r, t->b);
      switch (t->op) {
        case THC_AND: {
          return hol_app2(h, h->conj, a, b);
        }
        case THC_OR: {
          return hol_app2(h, h->disj, a, b);
        }
        case THC_IMP: {
          return hol_app2(h, h->imp, a, b);
        }
        case THC_FOL: {
          return hol_app2(h, h->imp, b, a);
        }
        case THC_IFF: {
          return hol_app2(h, h->iff, a, b);
        }
        case THC_XOR: {
          return hol_not(h, hol_app2(h, h->iff, a, b));
        }
        case THC_NOR: {
          return hol_not(h, hol_app2(h, h->disj, a, b));
        }
        case THC_NAND: {
          return hol_not(h, hol_app2(h, h->conj, a, b));
        }
        default: {
          break;
        }
      }
      break;
    }
    default: {
      break;
    }
  }
  i10_fail(I10_RC_INPUT, "term outside the higher-order search");
}

// The problem as inputs of h: 0 when it holds something the search lacks or
// takes until end to read.
static int hol_load(Hol *h, const char *text, double end) {
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    if (g_tptp_trace) {
      fprintf(stderr, "hol: not read: %s\n", g_i10_msg);
    }
    i10_arena_free();
    return 0;
  }
  thf_read(text);
  if (g_th_polymorphic) {
    th_monomorphize();
  }
  HolRead *r = (HolRead *)i10_alloc(sizeof(HolRead));
  r->h = h;
  h->work_max = 20000000;
  for (int i = 0; i < g_th_recs.n; i++) {
    if ((i & 63) == 0 && cli_wall_now() >= end) {
      i10_fail(I10_RC_INPUT, "too large for the wall");
    }
    const ThRec *q    = (const ThRec *)g_th_recs.v[i];
    int          conj = strcmp(q->role, "conjecture") == 0;
    int          goal = conj || strcmp(q->role, "negated_conjecture") == 0 || strcmp(q->role, "hypothesis") == 0;
    r->n = 0;
    HolTm f  = hol_from_term(r, q->f);
    u32   in = hol_input(h, conj ? hol_not(h, f) : f,
                         hol_lane_name(h, q->origin != NULL ? q->origin : q->tag), goal,
                         strcmp(q->role, "definition") == 0);
    h->input[in].conjecture = (u8)conj;
    h->input[in].instance   = q->origin != NULL;
    h->input[in].role       = hol_lane_name(h, q->role);
    if (h->over) {
      i10_fail(I10_RC_INPUT, "terms too large");
    }
  }
  i10_arena_free();
  return 1;
}

static const HolCfg HOL_LANES[] = {
  {.name = "hol-base", .select = 1, .depth = 2, .unifiers = 4, .open = 1, .ext = 1, .prim = 1,
   .prim_max = 1, .flex = 1, .grow = 1, .cases = 1, .unfold = 2, .split = 1, .inverse = 1, .fluid = 1,
   .naming = 16, .age = 1, .weight = 4, .nongoal = 1.5f},
  {.name = "hol-deep", .select = 0, .depth = 4, .unifiers = 12, .open = 1, .ext = 1, .prim = 3,
   .prim_max = 2, .flex = 1, .cases = 1, .unfold = 2, .split = 1, .inverse = 1, .fluid = 1,
   .apply = 1, .naming = 16, .age = 1, .weight = 2, .nongoal = 1.0f},
  {.name = "hol-lazy", .select = 3, .depth = 2, .unifiers = 2, .cases = 1, .sine = 2, .split = 1,
   .apply = 1, .naming = 16, .age = 1, .weight = 8, .nongoal = 2.0f},
  {.name = "hol-abs", .select = 1, .depth = 2, .unifiers = 4, .open = 1, .prim = 2, .prim_max = 1,
   .cases = 1, .unfold = 1, .abstract = 1, .split = 1, .inverse = 1, .fluid = 1, .apply = 1,
   .naming = 16, .age = 1, .weight = 3, .nongoal = 1.0f},
  {.name = "hol-ground", .cases = 1, .unfold = 2, .ground = 1, .naming = 16, .age = 1, .weight = 1,
   .nongoal = 1.0f},
};

// Seconds of a wall of 15 s. Most proofs take a lane under 0.02 s.
typedef struct {
  const char *lane;
  float       sec;
} HolSlot;

// HOL_LAST is for the wall that is left when all else has run out of clauses.
typedef enum { HOL_OPENING, HOL_SECOND, HOL_THIRD, HOL_ROUNDS, HOL_LAST = HOL_ROUNDS, HOL_ALL } HolRound;

static const HolSlot HOL_SLOTS[HOL_ALL][8] = {
  {{"hol-base", 0.06f}, {"hol-abs", 0.05f}, {"hol-deep", 0.08f}, {"hol-lazy", 0.04f},
   {"hol-ground", 0.1f}},
  {{"hol-base", 0.35f}, {"hol-deep", 0.35f}, {"hol-abs", 0.35f}, {"hol-lazy,split=0", 0.35f},
   {"hol-ground", 0.3f}},
  {{"hol-abs,grow=1", 0.6f}, {"hol-deep", 0.6f}, {"hol-base,apply=1", 0.6f}, {"hol-lazy", 0.6f}},
  {{"hol-base,test=1", 0.6f}, {"hol-deep,fluid=2", 0.6f}, {"hol-deep,test=1", 0.6f}},
};

// With this many formulas only the lanes with premise selection get anywhere.
enum { HOL_LARGE = 256 };

static const HolSlot HOL_LARGE_SLOTS[HOL_ALL][8] = {
  {{"hol-lazy,split=0", 0.2f}, {"hol-abs,sine=2", 0.15f}},
  {{"hol-lazy,split=0", 0.6f}},
};

#include "hol_proof.c"
#include "hol_ground.c"

static int hol_stop(double end) {
  return cli_wall_now() >= end || embedded_abort_requested();
}

// The problem of the current solve, read once for all its lanes.
static struct {
  Hol *h;
  u8   read;  // h is set, or the search cannot take the problem
} g_hol_problem;

static void hol_problem_free(void) {
  if (g_hol_problem.h != NULL) {
    hol_free(g_hol_problem.h);
  }
  memset(&g_hol_problem, 0, sizeof g_hol_problem);
}

static const Hol *hol_problem(const char *text, double end) {
  if (!g_hol_problem.read) {
    double t0 = cli_wall_now();
    Hol   *h  = hol_new(HOL_NODES);
    g_hol_problem.read = 1;
    if (hol_load(h, text, end)) {
      g_hol_problem.h = h;
    } else {
      hol_free(h);
    }
    if (g_tptp_trace) {
      fprintf(stderr, "hol: read in %.3f s\n", cli_wall_now() - t0);
    }
  }
  return g_hol_problem.h;
}

// The lane that starts over when c ran out of clauses: with atoms that have a
// variable at the head eligible beside larger ones, then with every rule.
static int hol_wider(HolCfg *c) {
  if (c->ground) {
    return 0;
  }
  if (!c->grow) {
    c->flex = c->grow = 1;
    return 1;
  }
  if (c->prim == 3 && c->prim_max > 1 && c->open && c->ext && c->apply) {
    return 0;
  }
  c->open = c->ext = c->fluid = c->apply = c->inverse = 1;
  c->prim     = 3;
  c->prim_max = 2;
  c->depth    = (u8)(c->depth + 2);
  c->unifiers = (u8)(c->unifiers < 85u ? 3u * c->unifiers : 255u);
  return 1;
}

static const char *hol_run_once(const Hol *problem, const HolCfg *cfg, double end, int *ended);

// One configuration on the problem: its status when refuted, or NULL.
static const char *hol_run_cfg(const Hol *problem, const HolCfg *cfg, double end) {
  if (problem == NULL) {
    return NULL;
  }
  HolCfg      c      = *cfg;
  int         ended  = 0;
  const char *status = hol_run_once(problem, &c, end, &ended);
  while (status == NULL && ended && !hol_stop(end) && hol_wider(&c)) {
    status = hol_run_once(problem, &c, end, &ended);
  }
  return status;
}

// The search of cfg; *ended when it ran out of clauses.
static const char *hol_run_once(const Hol *problem, const HolCfg *cfg, double end, int *ended) {
  double t0 = cli_wall_now();
  Hol   *h  = hol_copy(problem);
  h->stop   = hol_stop;
  h->instances = hol_ground;
  h->t_stop = end;
  h->cfg    = cfg;
  const char *trace = getenv("THVM_TPTP_TRACE");
  h->show = trace != NULL && atoi(trace) > 1;
  int conj  = 0;
  for (u32 i = 0; i < h->ninput; i++) {
    conj |= h->input[i].conjecture;
  }
  h->over = h->full;
  int r   = hol_search(h, cfg);
  *ended  = r == 0;
  if (g_tptp_trace) {
    fprintf(stderr,
            "tptp lane %-22s %6.3f.. %6.3f given %u clauses %u put %u unify %u rewrite %u dropped %u (%u) "
            "nodes %u split %u models %u%s r=%d\n",
            cfg->name, t0 - g_tptp_t0, cli_wall_now() - g_tptp_t0, h->ngiven, h->nclause, h->nput,
            h->nunify, h->nrewrite, h->ndropped, h->why, h->nnode, h->nsplit, h->nmodel,
            r == 0 ? " saturated" : "", r == 1);
  }
  if (r == 1) {
    snprintf(g_tptp_winner, sizeof g_tptp_winner, "%s", cfg->name);
    g_cli_thf            = 1;
    g_cli_fof_conjecture = conj;
  }
  if (r == 1 && g_cli_want_proof) {
    char *text = hol_proof(h);
    g_cli_prepass_proof = text != NULL ? embedded_copy_proof(text) : NULL;
  }
  hol_free(h);
  return r != 1 ? NULL : conj ? "Theorem" : "Unsatisfiable";
}

// A lane by name, then any of its fields: hol-base,split=0,age=2.
static const HolCfg *hol_lane_by_name(const char *name) {
  static HolCfg cfg;
  static const struct {
    const char *name;
    size_t      at;
  } field[] = {
#define HOL_FIELD(f) {#f, offsetof(HolCfg, f)}
    HOL_FIELD(select),   HOL_FIELD(depth), HOL_FIELD(unifiers), HOL_FIELD(open),   HOL_FIELD(ext),
    HOL_FIELD(prim),     HOL_FIELD(prim_max), HOL_FIELD(flex),  HOL_FIELD(grow),   HOL_FIELD(cases),
    HOL_FIELD(unfold),   HOL_FIELD(abstract), HOL_FIELD(sine),  HOL_FIELD(support), HOL_FIELD(split), HOL_FIELD(ground),
    HOL_FIELD(inverse),  HOL_FIELD(fluid), HOL_FIELD(test), HOL_FIELD(apply),    HOL_FIELD(naming), HOL_FIELD(age),
    HOL_FIELD(weight),
#undef HOL_FIELD
  };
  size_t n = strcspn(name, ",");
  for (u32 i = 0; i < sizeof HOL_LANES / sizeof *HOL_LANES; i++) {
    if (strncmp(HOL_LANES[i].name, name, n) != 0 || HOL_LANES[i].name[n] != 0) {
      continue;
    }
    cfg = HOL_LANES[i];
    for (const char *p = name + n; *p == ','; p += strcspn(p, ",")) {
      size_t k = strcspn(++p, "=");
      u32    j = 0;
      while (j < sizeof field / sizeof *field &&
             (strncmp(field[j].name, p, k) != 0 || field[j].name[k] != 0)) {
        j++;
      }
      if (p[k] != '=') {
        return NULL;
      }
      if (j < sizeof field / sizeof *field) {
        ((u8 *)&cfg)[field[j].at] = (u8)atoi(p + k + 1);
      } else if (k == 7 && strncmp(p, "nongoal", k) == 0) {
        cfg.nongoal = (float)atof(p + k + 1);
      } else {
        return NULL;
      }
    }
    return &cfg;
  }
  return NULL;
}

static const HolSlot *hol_slots(const Hol *problem, HolRound round) {
  return problem->ninput >= HOL_LARGE ? HOL_LARGE_SLOTS[round] : HOL_SLOTS[round];
}

// The slots of a round in turn: the first proof's status, or NULL.
static const char *hol_run_round(HolRound round, const char *text, double wall, double deadline) {
  const char *status  = NULL;
  const Hol  *problem = hol_problem(text, fmin(deadline, cli_wall_now() + 0.1 * wall));
  if (problem == NULL) {
    return NULL;
  }
  for (const HolSlot *s = hol_slots(problem, round); s->lane != NULL && status == NULL && !hol_stop(deadline); s++) {
    status = hol_run_cfg(problem, hol_lane_by_name(s->lane), fmin(deadline, cli_wall_now() + s->sec * wall / 15.0));
  }
  return status;
}

// The names in the file() annotations of a proof as the problem spells them,
// or 0 when there are more than max.
typedef struct {
  const char *s;
  size_t      n;
} HolCite;

static u32 hol_cited(const char *proof, HolCite *cite, u32 max) {
  u32 n = 0;
  for (const char *p = strstr(proof, "file('"); p != NULL; p = strstr(p, "file('")) {
    for (p += 6; *p && *p != '\''; p++) {
      p += *p == '\\' && p[1];
    }
    p += *p == '\'';
    p += strspn(p, ", ");
    int         quoted = *p == '\'';
    const char *s      = p + quoted;
    for (p = s; *p && (quoted ? *p != '\'' : *p != ')' && *p != ','); p++) {
      p += quoted && *p == '\\' && p[1];
    }
    if (n == max) {
      return 0;
    }
    HolCite c    = {s, (size_t)(p - s)};
    int     slot = g_tp_nren != 0 && !quoted ? tp_ren_slot(s, c.n) : -1;
    if (slot >= 0 && g_tp_ren[slot].from != NULL) {
      c = (HolCite){g_tp_ren[slot].to, strlen(g_tp_ren[slot].to)};
      if (c.n > 1 && c.s[0] == '\'') {
        c = (HolCite){c.s + 1, c.n - 2};
      }
    }
    cite[n++] = c;
  }
  return n;
}

// A refutation of the first-order encoding names the formulas it needed. The
// lanes often refute those alone at once, and that proof is about the terms of
// the problem: 1 when it took the place of g_cli_prepass_proof. A proof that
// needed every formula is left alone, since the lanes have failed on those.
static int hol_reprove(const char *status, double deadline) {
  enum { CITES = 1024 };
  static HolCite cite[CITES];
  const Hol     *problem = g_hol_problem.h;
  const char    *proof   = g_cli_prepass_proof;
  if (problem == NULL || proof == NULL || strncmp(tp_skip_blank(proof), "thf(", 4) == 0 ||
      (strcmp(status, "Theorem") != 0 && strcmp(status, "Unsatisfiable") != 0)) {
    return 0;
  }
  double t0 = cli_wall_now();
  u32    n  = hol_cited(proof, cite, CITES);
  Hol   *h  = hol_copy(problem);
  u32    k  = 0;
  for (u32 i = 0; i < h->ninput; i++) {
    const HolInput *p    = &h->input[i];
    int             keep = p->conjecture || p->definition;
    for (u32 j = 0; j < n && !keep; j++) {
      keep = strncmp(p->name, cite[j].s, cite[j].n) == 0 && p->name[cite[j].n] == 0;
    }
    if (keep) {
      h->input[k++] = *p;
    }
  }
  h->ninput = k;
  const char *again = NULL;
  int         fewer = n != 0 && k < problem->ninput;
  for (const HolSlot *s = HOL_SLOTS[HOL_OPENING]; fewer && s->lane != NULL && again == NULL && !hol_stop(deadline); s++) {
    again = hol_run_cfg(h, hol_lane_by_name(s->lane), fmin(deadline, cli_wall_now() + s->sec));
  }
  hol_free(h);
  int done = again != NULL && strcmp(again, status) == 0 && g_cli_prepass_proof != proof &&
             g_cli_prepass_proof != NULL;
  if (g_tptp_trace) {
    fprintf(stderr, "hol: %s from %u of %u formula(s) in %.3f s\n", done ? "proved again" : "not proved again",
            k, problem->ninput, cli_wall_now() - t0);
  }
  return done;
}

// Seconds of a wall of 15 s that the rounds from `from` to `to` - 1 take.
static double hol_rounds_sec(HolRound from, HolRound to) {
  double sum = 0;
  for (int r = from; r < (int)to && g_hol_problem.h != NULL; r++) {
    for (const HolSlot *s = hol_slots(g_hol_problem.h, (HolRound)r); s->lane != NULL; s++) {
      sum += s->sec;
    }
  }
  return sum;
}

// Every slot again, its limit scaled so that they fill the wall: for a problem
// that no other lane can take or decide. One too large for the opening's share
// of the wall gets half of what is left to be read in.
static const char *hol_run_rest(const char *text, double deadline) {
  if (g_hol_problem.h == NULL) {
    g_hol_problem.read = 0;
    hol_problem(text, 0.5 * (cli_wall_now() + deadline));
  }
  const char *status = NULL;
  double      sum    = hol_rounds_sec(HOL_OPENING, HOL_ALL);
  double      wall   = sum > 0 ? 15.0 * (deadline - cli_wall_now()) / sum : 0;
  for (int r = HOL_OPENING; r < HOL_ALL && g_hol_problem.h != NULL && status == NULL; r++) {
    status = hol_run_round((HolRound)r, text, wall, deadline);
  }
  return status;
}

// THVM_TPTP_HOL=0 leaves the lanes out of the default schedule.
static int hol_wanted(void) {
  const char *e = getenv("THVM_TPTP_HOL");
  return e == NULL || strcmp(e, "0") != 0;
}

#ifndef THVM_TPTP_EMBEDDED
// Every slot in turn, or the lane that THVM_TPTP_LANE names (FindProof). A
// slice, or a run that asks for another search, has none.
static const char *hol_run_default(const char *text, double wall, double deadline) {
  if (!hol_wanted() || getenv("FINDPROOF_SLICE") != NULL || fmb_slice_mode() || epr_slice_mode() ||
      fof_sup_mode() > 0) {
    return NULL;
  }
  const char   *name   = getenv("THVM_TPTP_LANE");
  const HolCfg *only   = name != NULL ? hol_lane_by_name(name) : NULL;
  const char   *status = NULL;
  if (name != NULL) {
    status = only != NULL ? hol_run_cfg(hol_problem(text, deadline), only, deadline) : NULL;
  } else {
    for (int r = HOL_OPENING; r < HOL_ROUNDS && status == NULL; r++) {
      status = hol_run_round((HolRound)r, text, wall, deadline);
    }
  }
  hol_problem_free();
  return status;
}
#endif
