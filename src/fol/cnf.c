// FOL formula -> CNF preprocessing pipeline.
//
// thvm's FOL clausal layer (src/fol/_.c) consumes FolClauses directly.
// Real-world FOL inputs are formulas with quantifiers + connectives.
// The pipeline:
//   1. NNF -- push negations down to atoms; eliminate `->` and `<->`.
//   2. Skolemize -- replace ∃-bound variables with Skolem functions
//      whose arguments are the enclosing ∀-bound variables.  After
//      this step every variable is implicitly universal.
//   3. Distribute ∨ over ∧ to reach clausal form.
//   4. Extract the conjunction-of-disjunctions as FolClause*.
//
// Formulas are encoded as Term trees with these reserved CTR labels.
// Predicate / function symbols live OUTSIDE this range (callers pick
// freely from labels < FOL_LAB_NOT).  Equality keeps the existing
// FOL_LAB_EQ = 0 convention.
//
// This tick lands NNF + the formula-label conventions; the rest of
// the pipeline (Skolemize, distribute, extract) follows in tick 8.

// Reserved labels.  Chosen high so they don't collide with typical
// user-picked predicate / function labels in tests (which sit in the
// low double-digit range).
#define FOL_LAB_NOT 0xFFF0u   // unary: ¬p
#define FOL_LAB_AND 0xFFF1u   // n-ary: p1 ∧ p2 ∧ ... ∧ pn
#define FOL_LAB_OR  0xFFF2u   // n-ary: p1 ∨ p2 ∨ ... ∨ pn
#define FOL_LAB_IMP 0xFFF3u   // binary: p -> q
#define FOL_LAB_IFF 0xFFF4u   // binary: p <-> q
#define FOL_LAB_ALL 0xFFF5u   // binary: (var, body), var = TAG_FVR
#define FOL_LAB_EX  0xFFF6u   // binary: (var, body)

fn u8 fol_is_connective(u32 label) {
  return (label >= FOL_LAB_NOT && label <= FOL_LAB_EX) ? 1u : 0u;
}

// Constructors -- pure thin wrappers over term_new_ctr.
fn Term fol_mk_not(Term p) {
  Term k[1] = { p };
  return term_new_ctr(FOL_LAB_NOT, k, 1u);
}
fn Term fol_mk_and(Term p, Term q) {
  Term k[2] = { p, q };
  return term_new_ctr(FOL_LAB_AND, k, 2u);
}
fn Term fol_mk_or(Term p, Term q) {
  Term k[2] = { p, q };
  return term_new_ctr(FOL_LAB_OR, k, 2u);
}
fn Term fol_mk_imp(Term p, Term q) {
  Term k[2] = { p, q };
  return term_new_ctr(FOL_LAB_IMP, k, 2u);
}
fn Term fol_mk_iff(Term p, Term q) {
  Term k[2] = { p, q };
  return term_new_ctr(FOL_LAB_IFF, k, 2u);
}
fn Term fol_mk_all(Term var, Term body) {
  Term k[2] = { var, body };
  return term_new_ctr(FOL_LAB_ALL, k, 2u);
}
fn Term fol_mk_ex(Term var, Term body) {
  Term k[2] = { var, body };
  return term_new_ctr(FOL_LAB_EX, k, 2u);
}

// === explicit work stacks ===========================================
//
// Every walker below that descends a FORMULA keeps its pending work in
// heap arrays: a formula's depth is its input nesting -- HWV061+1 is a
// 89k-conjunct chain under a 28k-binder prefix, 117k levels -- and one C
// frame per level overflowed the 8 MB stack.  Each walker owns its
// arrays (grown on demand, kept across calls; no walker re-enters
// itself).  Children are pushed in reverse so they are taken left to
// right: every allocation, Skolem label and Tseitin name comes out in
// the order of the recursive walkers these replace, as clang built
// them (left-to-right argument evaluation).

static void *fol_grow(void *a, u32 *cap, u32 need, size_t elt) {
  u32 ncap = (*cap == 0u) ? 256u : *cap;
  while (ncap <= need) {
    if (ncap > 0x40000000u) {
      thvm_fatal("thvm: out of memory in clausification");
    }
    ncap *= 2u;
  }
  void *na = fol_scratch_realloc(a, (size_t)ncap * elt);
  if (na == NULL) {
    thvm_fatal("thvm: out of memory in clausification");
  }
  *cap = ncap;
  return na;
}

#define FOL_RESERVE(arr, cap, need)                                  \
  do {                                                               \
    if ((need) >= (cap)) {                                           \
      (arr) = fol_grow((arr), &(cap), (need), sizeof *(arr));        \
    }                                                                \
  } while (0)

// A caller that bounds clausification by time installs a poll hook:
// the walkers call it once per 2^16 work items, and it abandons the
// clausification (it does not return) once its deadline has passed.
static void (*g_fol_poll)(void) = NULL;
static u32 g_fol_poll_tick = 0u;

// The tables of the variables in scope are empty between walks. A walk that
// was abandoned left its own entries: the next formula would read them.
static void fol_scopes_clear(void);

fn void fol_set_poll(void (*hook)(void)) {
  g_fol_poll = hook;
  fol_scopes_clear();
}

static inline void fol_poll(void) {
  if (((++g_fol_poll_tick) & 0xFFFFu) == 0u && g_fol_poll != NULL) {
    g_fol_poll();
  }
}

// Nesting depth of `t` (a leaf is 1), counted up to `cap`: the result
// is min(depth, cap).
typedef struct { Term t; u32 d; } FolDepthItem;
static FolDepthItem *g_fol_dep = NULL;
static u32           g_fol_dep_cap = 0u;

fn u32 fol_depth(Term t, u32 cap) {
  u32 n = 0u, best = 0u;
  FOL_RESERVE(g_fol_dep, g_fol_dep_cap, n);
  g_fol_dep[n++] = (FolDepthItem){ t, 1u };
  while (n > 0u && best < cap) {
    FolDepthItem it = g_fol_dep[--n];
    if (it.d > best) {
      best = it.d;
    }
    if (term_tag(it.t) != TAG_CTR) {
      continue;
    }
    u32 nk = term_ctr_n(it.t);
    for (u32 i = 0; i < nk; i++) {
      FOL_RESERVE(g_fol_dep, g_fol_dep_cap, n);
      g_fol_dep[n++] = (FolDepthItem){ term_ctr_at(it.t, i), it.d + 1u };
    }
  }
  return (best < cap) ? best : cap;
}

// === NNF ============================================================
//
// Push negations down to atoms; eliminate `->` and `<->`.  Returns a
// fresh Term tree whose only `¬` occurrences are on predicate atoms.
//
// Rewrite rules (applied recursively):
//   ¬¬p          -> p
//   ¬(p ∧ q)     -> ¬p ∨ ¬q
//   ¬(p ∨ q)     -> ¬p ∧ ¬q
//   ¬(p -> q)    -> p ∧ ¬q
//   ¬(p <-> q)   -> (p ∧ ¬q) ∨ (¬p ∧ q)
//   ¬(∀x.p)      -> ∃x.¬p
//   ¬(∃x.p)      -> ∀x.¬p
//   p -> q       -> ¬p ∨ q
//   p <-> q      -> (¬p ∨ q) ∧ (¬q ∨ p)
//   p ∧ q        -> nnf(p) ∧ nnf(q)
//   p ∨ q        -> nnf(p) ∨ nnf(q)
//   ∀x.p         -> ∀x.nnf(p)
//   ∃x.p         -> ∃x.nnf(p)
//
// `negate` selects positive (0) or negated (1) descent.  Atoms get
// wrapped in `¬` only when `negate == 1`.
//
// The extended NNF (ENNF, Vampire's Shell/NNF.cpp ennf) keeps the
// equivalences: p <-> q -> ennf(p) <-> ennf(q), and ¬(p <-> q) -> the
// exclusive or of ennf(p) and ennf(q), written ¬(ennf(p) <-> ennf(q)).
// Vampire's NNF (Shell/NNF.cpp nnf) writes the exclusive or as a
// conjunction, ¬(p <-> q) -> (p ∨ q) ∧ (¬p ∨ ¬q), as NewCNF expands it.
//
// The mirrored NNF is Vampire's with the arguments of every junction
// reversed: of a formula in Vampire's order (fol_vampire_order), the order
// Shell/CNF.cpp lists the clauses, and the literals of each, in.
//
// Post-order over an explicit stack: an EVAL task rewrites one node
// under its polarity, pushing the constructor task that joins its
// children's results; the results wait on a value stack.

enum { FOL_NNF_EVAL, FOL_NNF_AND, FOL_NNF_OR, FOL_NNF_ALL, FOL_NNF_EX, FOL_NNF_IFF, FOL_NNF_XOR };
enum { FOL_NNF_OURS, FOL_NNF_ENNF, FOL_NNF_VAMPIRE, FOL_NNF_MIRROR };

typedef struct { Term t; u8 op; u8 neg; } FolNnfTask;
static FolNnfTask *g_nnf_task = NULL;
static u32         g_nnf_task_cap = 0u;
static Term       *g_nnf_val = NULL;
static u32         g_nnf_val_cap = 0u;

static void fol_nnf_push(u32 *nt, Term t, u8 op, u8 neg) {
  FOL_RESERVE(g_nnf_task, g_nnf_task_cap, *nt);
  g_nnf_task[*nt] = (FolNnfTask){ t, op, neg };
  (*nt)++;
}

static void fol_nnf_val(u32 *nv, Term t) {
  FOL_RESERVE(g_nnf_val, g_nnf_val_cap, *nv);
  g_nnf_val[(*nv)++] = t;
}

static Term fol_nnf_walk(Term f, u64 visits, u8 mode) {
  u32 nt = 0u, nv = 0u;
  u32 first = mode == FOL_NNF_MIRROR ? 1u : 0u;
  fol_nnf_push(&nt, f, FOL_NNF_EVAL, 0u);
  while (nt > 0u && visits > 0u) {
    visits--;
    fol_poll();
    FolNnfTask k = g_nnf_task[--nt];
    switch (k.op) {
      case FOL_NNF_EVAL: {
        Term g = k.t;
        u8 neg = k.neg;
        if (term_tag(g) != TAG_CTR) {
          fol_nnf_val(&nv, neg ? fol_mk_not(g) : g);
          break;
        }
        u32 lab = term_ext(g);
        switch (lab) {
          case FOL_LAB_NOT:
            // ~p under `negate`: flip and descend.
            fol_nnf_push(&nt, term_ctr_at(g, 0u), FOL_NNF_EVAL, (u8)(neg ^ 1u));
            break;
          case FOL_LAB_AND:
          case FOL_LAB_OR: {
            // ~(p & q) -> ~p | ~q ;  ~(p | q) -> ~p & ~q
            u8 is_and = (u8)((lab == FOL_LAB_AND) ^ neg);
            fol_nnf_push(&nt, 0, is_and ? FOL_NNF_AND : FOL_NNF_OR, 0u);
            fol_nnf_push(&nt, term_ctr_at(g, first ^ 1u), FOL_NNF_EVAL, neg);
            fol_nnf_push(&nt, term_ctr_at(g, first), FOL_NNF_EVAL, neg);
            break;
          }
          case FOL_LAB_IMP:
            // p -> q  <=>  ~p | q
            // ~(p -> q)  <=>  p & ~q
            fol_nnf_push(&nt, 0, neg ? FOL_NNF_AND : FOL_NNF_OR, 0u);
            fol_nnf_push(&nt, term_ctr_at(g, first ^ 1u), FOL_NNF_EVAL, (u8)(neg ^ first));
            fol_nnf_push(&nt, term_ctr_at(g, first), FOL_NNF_EVAL, (u8)(neg ^ first ^ 1u));
            break;
          case FOL_LAB_IFF: {
            // p <-> q  <=>  (~p | q) & (p | ~q)
            // ~(p <-> q)  <=>  (p & ~q) | (~p & q), Vampire's (p | q) & (~p | ~q)
            Term p = term_ctr_at(g, 0u);
            Term q = term_ctr_at(g, 1u);
            if (mode == FOL_NNF_ENNF) {
              fol_nnf_push(&nt, 0, neg ? FOL_NNF_XOR : FOL_NNF_IFF, 0u);
              fol_nnf_push(&nt, q, FOL_NNF_EVAL, 0u);
              fol_nnf_push(&nt, p, FOL_NNF_EVAL, 0u);
              break;
            }
            if (mode == FOL_NNF_MIRROR) {
              // (p | ~q) & (q | ~p), or (~q | ~p) & (q | p)
              fol_nnf_push(&nt, 0, FOL_NNF_AND, 0u);
              fol_nnf_push(&nt, 0, FOL_NNF_OR, 0u);
              fol_nnf_push(&nt, p, FOL_NNF_EVAL, (u8)(neg ^ 1u));
              fol_nnf_push(&nt, q, FOL_NNF_EVAL, 0u);
              fol_nnf_push(&nt, 0, FOL_NNF_OR, 0u);
              fol_nnf_push(&nt, neg ? p : q, FOL_NNF_EVAL, 1u);
              fol_nnf_push(&nt, neg ? q : p, FOL_NNF_EVAL, neg);
              break;
            }
            if (mode == FOL_NNF_VAMPIRE && neg) {
              fol_nnf_push(&nt, 0, FOL_NNF_AND, 0u);
              fol_nnf_push(&nt, 0, FOL_NNF_OR, 0u);
              fol_nnf_push(&nt, q, FOL_NNF_EVAL, 1u);
              fol_nnf_push(&nt, p, FOL_NNF_EVAL, 1u);
              fol_nnf_push(&nt, 0, FOL_NNF_OR, 0u);
              fol_nnf_push(&nt, q, FOL_NNF_EVAL, 0u);
              fol_nnf_push(&nt, p, FOL_NNF_EVAL, 0u);
              break;
            }
            u8 outer = neg ? FOL_NNF_OR : FOL_NNF_AND;
            u8 inner = neg ? FOL_NNF_AND : FOL_NNF_OR;
            fol_nnf_push(&nt, 0, outer, 0u);
            fol_nnf_push(&nt, 0, inner, 0u);
            fol_nnf_push(&nt, q, FOL_NNF_EVAL, (u8)(neg ^ 1u));
            fol_nnf_push(&nt, p, FOL_NNF_EVAL, neg);
            fol_nnf_push(&nt, 0, inner, 0u);
            fol_nnf_push(&nt, q, FOL_NNF_EVAL, neg);
            fol_nnf_push(&nt, p, FOL_NNF_EVAL, (u8)(neg ^ 1u));
            break;
          }
          case FOL_LAB_ALL:
          case FOL_LAB_EX: {
            // ~(![x] p) -> ?[x] ~p ;  ~(?[x] p) -> ![x] ~p
            u8 is_all = (u8)((lab == FOL_LAB_ALL) ^ neg);
            fol_nnf_push(&nt, term_ctr_at(g, 0u), is_all ? FOL_NNF_ALL : FOL_NNF_EX, 0u);
            fol_nnf_push(&nt, term_ctr_at(g, 1u), FOL_NNF_EVAL, neg);
            break;
          }
          default:
            // Non-connective CTR: a predicate atom.  Wrap in ~ iff negate.
            fol_nnf_val(&nv, neg ? fol_mk_not(g) : g);
            break;
        }
        break;
      }
      case FOL_NNF_AND:
      case FOL_NNF_OR: {
        Term q = g_nnf_val[--nv];
        Term p = g_nnf_val[--nv];
        fol_nnf_val(&nv, (k.op == FOL_NNF_AND) ? fol_mk_and(p, q) : fol_mk_or(p, q));
        break;
      }
      case FOL_NNF_IFF:
      case FOL_NNF_XOR: {
        Term q = g_nnf_val[--nv];
        Term p = g_nnf_val[--nv];
        Term e = fol_mk_iff(p, q);
        fol_nnf_val(&nv, (k.op == FOL_NNF_XOR) ? fol_mk_not(e) : e);
        break;
      }
      default: {
        Term body = g_nnf_val[--nv];
        fol_nnf_val(&nv, (k.op == FOL_NNF_ALL) ? fol_mk_all(k.t, body)
                                                : fol_mk_ex(k.t, body));
        break;
      }
    }
  }
  return nt == 0u ? g_nnf_val[0] : 0;
}

fn Term fol_nnf_bounded(Term f, u64 visits) {
  return fol_nnf_walk(f, visits, FOL_NNF_OURS);
}

fn Term fol_nnf(Term f) {
  return fol_nnf_walk(f, UINT64_MAX, FOL_NNF_OURS);
}

fn Term fol_nnf_vampire_bounded(Term f, u64 visits) {
  return fol_nnf_walk(f, visits, FOL_NNF_VAMPIRE);
}

fn Term fol_nnf_vampire(Term f) {
  return fol_nnf_walk(f, UINT64_MAX, FOL_NNF_VAMPIRE);
}

fn Term fol_nnf_mirror_bounded(Term f, u64 visits) {
  return fol_nnf_walk(f, visits, FOL_NNF_MIRROR);
}

fn Term fol_nnf_mirror(Term f) {
  return fol_nnf_walk(f, UINT64_MAX, FOL_NNF_MIRROR);
}

fn Term fol_ennf(Term f) {
  return fol_nnf_walk(f, UINT64_MAX, FOL_NNF_ENNF);
}

// Vampire's FOF parser builds `a & b` as the junction of (b, a)
// (Parse/TPTP.cpp:3460-3466 calls makeJunction(con, f, popped), the
// formula read last first), so each run of one junction in the text
// reaches its clausifier reversed; an implication's disjunction keeps its
// order (Shell/NNF.cpp).  fol_vampire_order reverses the arguments of every
// conjunction and disjunction of f, which the namers then see in Vampire's
// order.  Post-order over explicit stacks, as fol_nnf_walk.
typedef struct { Term t; u8 build; } FolVoTask;
static FolVoTask *g_vo_task = NULL;
static u32        g_vo_task_cap = 0u;
static Term      *g_vo_val = NULL;
static u32        g_vo_val_cap = 0u;

fn Term fol_vampire_order(Term f) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_vo_task, g_vo_task_cap, nt);
  g_vo_task[nt++] = (FolVoTask){ f, 0u };
  while (nt > 0u) {
    fol_poll();
    FolVoTask k = g_vo_task[--nt];
    Term      t = k.t;
    u32       lab = term_tag(t) == TAG_CTR ? term_ext(t) : 0u;
    if (!fol_is_connective(lab)) {
      FOL_RESERVE(g_vo_val, g_vo_val_cap, nv);
      g_vo_val[nv++] = t;
      continue;
    }
    u32 n = term_ctr_n(t);
    if (!k.build) {
      FOL_RESERVE(g_vo_task, g_vo_task_cap, nt + n);
      g_vo_task[nt++] = (FolVoTask){ t, 1u };
      for (u32 i = n; i-- > 0u;) {
        g_vo_task[nt++] = (FolVoTask){ term_ctr_at(t, i), 0u };
      }
      continue;
    }
    Term kids[2];
    u8   rev = lab == FOL_LAB_AND || lab == FOL_LAB_OR;
    u8   same = !rev || n > 2u;
    nv -= n;
    if (n > 2u) {
      g_vo_val[nv++] = t;
      continue;
    }
    for (u32 i = 0; i < n; i++) {
      kids[i] = g_vo_val[nv + (rev ? n - 1u - i : i)];
      same = same && kids[i] == term_ctr_at(t, i);
    }
    FOL_RESERVE(g_vo_val, g_vo_val_cap, nv);
    g_vo_val[nv++] = same ? t : term_new_ctr(lab, kids, n);
  }
  return g_vo_val[0];
}

// Vampire's pure predicate replacement (Shell/PredicateDefinition.cpp,
// replacePurePredicates): an atom whose label drop() picks becomes lt where
// f uses it positively and lf where negatively, so f entails the result, and
// the constants fold away.  An argument that collapses to the junction it
// sits in goes behind the other arguments, as there.  f is in Vampire's
// order; the result is f itself when nothing is dropped, and 0 when a
// dropped atom sits under an equivalence.
typedef struct { Term t; u32 n; i8 pol; u8 build; } FolWpTask;
typedef struct { Term t; u8 changed; } FolWpVal;
static FolWpTask *g_wp_task = NULL;
static u32        g_wp_task_cap = 0u;
static FolWpVal  *g_wp_val = NULL;
static u32        g_wp_val_cap = 0u;
static Term      *g_wp_args = NULL;
static u32        g_wp_args_cap = 0u;
static Term      *g_wp_spine = NULL;
static u32        g_wp_spine_cap = 0u;

static u8 fol_has_label(Term t, u32 lab) {
  return (u8)(term_tag(t) == TAG_CTR && term_ext(t) == lab);
}

// The arguments of the run of junctions lab at t, behind g_wp_args[na].
static u32 fol_wp_spine(Term t, u32 lab, u32 na) {
  u32 ns = 0u;
  FOL_RESERVE(g_wp_spine, g_wp_spine_cap, ns);
  g_wp_spine[ns++] = t;
  while (ns > 0u) {
    Term x = g_wp_spine[--ns];
    if (!fol_has_label(x, lab)) {
      FOL_RESERVE(g_wp_args, g_wp_args_cap, na);
      g_wp_args[na++] = x;
      continue;
    }
    FOL_RESERVE(g_wp_spine, g_wp_spine_cap, ns + term_ctr_n(x));
    for (u32 i = term_ctr_n(x); i-- > 0u;) {
      g_wp_spine[ns++] = term_ctr_at(x, i);
    }
  }
  return na;
}

static Term fol_wp_junction(const FolWpVal *v, u32 n, u32 lab, Term T, Term F, u32 lt, u32 lf) {
  u8  is_or = lab == FOL_LAB_OR;
  u32 na = 0u;
  for (u32 i = 0; i < n; i++) {
    if (fol_has_label(v[i].t, is_or ? lt : lf)) {
      return is_or ? T : F;
    }
    if (!fol_has_label(v[i].t, is_or ? lf : lt) && !fol_has_label(v[i].t, lab)) {
      FOL_RESERVE(g_wp_args, g_wp_args_cap, na);
      g_wp_args[na++] = v[i].t;
    }
  }
  for (u32 i = n; i-- > 0u;) {
    if (fol_has_label(v[i].t, lab)) {
      na = fol_wp_spine(v[i].t, lab, na);
    }
  }
  if (na == 0u) {
    return is_or ? F : T;
  }
  Term r = g_wp_args[na - 1u];
  for (u32 i = na - 1u; i-- > 0u;) {
    r = is_or ? fol_mk_or(g_wp_args[i], r) : fol_mk_and(g_wp_args[i], r);
  }
  return r;
}

fn Term fol_weaken_preds(Term f, u8 (*drop)(const void *ctx, u32 lab), const void *ctx,
                         u32 lt, u32 lf) {
  u32  nt = 0u, nv = 0u;
  Term T = term_new_ctr(lt, NULL, 0u), F = term_new_ctr(lf, NULL, 0u);
  FOL_RESERVE(g_wp_task, g_wp_task_cap, nt);
  g_wp_task[nt++] = (FolWpTask){ f, 0u, 1, 0u };
  while (nt > 0u) {
    fol_poll();
    FolWpTask k = g_wp_task[--nt];
    Term      t = k.t;
    u32       lab = term_tag(t) == TAG_CTR ? term_ext(t) : 0u;
    if (!fol_is_connective(lab)) {
      u8 dropped = term_tag(t) == TAG_CTR && drop(ctx, lab);
      if (dropped && k.pol == 0) {
        return 0;
      }
      FOL_RESERVE(g_wp_val, g_wp_val_cap, nv);
      g_wp_val[nv++] = (FolWpVal){ !dropped ? t : k.pol > 0 ? T : F, dropped };
      continue;
    }
    if (!k.build) {
      u8  junction = lab == FOL_LAB_AND || lab == FOL_LAB_OR;
      u32 n = junction ? fol_wp_spine(t, lab, 0u) : 0u;
      if (!junction) {
        FOL_RESERVE(g_wp_args, g_wp_args_cap, 2u);
        for (u32 i = lab == FOL_LAB_ALL || lab == FOL_LAB_EX; i < term_ctr_n(t); i++) {
          g_wp_args[n++] = term_ctr_at(t, i);
        }
      }
      FOL_RESERVE(g_wp_task, g_wp_task_cap, nt + n);
      g_wp_task[nt++] = (FolWpTask){ t, n, k.pol, 1u };
      for (u32 i = n; i-- > 0u;) {
        i8 pol = lab == FOL_LAB_IFF ? 0
                     : lab == FOL_LAB_NOT || (lab == FOL_LAB_IMP && i == 0u) ? (i8)-k.pol : k.pol;
        g_wp_task[nt++] = (FolWpTask){ g_wp_args[i], 0u, pol, 0u };
      }
      continue;
    }
    nv -= k.n;
    const FolWpVal *v = &g_wp_val[nv];
    u8 changed = 0u;
    for (u32 i = 0; i < k.n; i++) {
      changed |= v[i].changed;
    }
    Term r = t;
    if (changed) {
      switch (lab) {
        case FOL_LAB_NOT:
          r = fol_has_label(v[0].t, lt) ? F : fol_has_label(v[0].t, lf) ? T : fol_mk_not(v[0].t);
          break;
        case FOL_LAB_IMP:
          if (fol_has_label(v[1].t, lt) || fol_has_label(v[0].t, lf)) {
            r = T;
          } else if (fol_has_label(v[0].t, lt)) {
            r = v[1].t;
          } else {
            r = fol_has_label(v[1].t, lf) ? fol_mk_not(v[0].t) : fol_mk_imp(v[0].t, v[1].t);
          }
          break;
        case FOL_LAB_ALL:
        case FOL_LAB_EX:
          r = v[0].t;
          if (!fol_has_label(r, lt) && !fol_has_label(r, lf)) {
            Term x = term_ctr_at(t, 0u);
            r = lab == FOL_LAB_ALL ? fol_mk_all(x, r) : fol_mk_ex(x, r);
          }
          break;
        default:
          r = fol_wp_junction(v, k.n, lab, T, F, lt, lf);
          break;
      }
    }
    FOL_RESERVE(g_wp_val, g_wp_val_cap, nv);
    g_wp_val[nv++] = (FolWpVal){ r, changed };
  }
  return g_wp_val[0].t;
}

// Vampire's Shell/SimplifyFalseTrue.cpp:66-310, which runs before its
// naming: the constants lt ($true) and lf ($false) fold away, leaving f
// free of them or exactly one of them.  An equivalence with a constant
// side becomes the other side or its negation; a quantifier over a
// constant is that constant.  Post-order over explicit stacks.
fn Term fol_simplify_true_false(Term f, u32 lt, u32 lf) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_vo_task, g_vo_task_cap, nt);
  g_vo_task[nt++] = (FolVoTask){ f, 0u };
  Term T = term_new_ctr(lt, NULL, 0u), F = term_new_ctr(lf, NULL, 0u);
  while (nt > 0u) {
    fol_poll();
    FolVoTask k = g_vo_task[--nt];
    Term      t = k.t;
    u32       lab = term_tag(t) == TAG_CTR ? term_ext(t) : 0u;
    if (!fol_is_connective(lab) || term_ctr_n(t) > 2u) {
      FOL_RESERVE(g_vo_val, g_vo_val_cap, nv);
      g_vo_val[nv++] = t;
      continue;
    }
    u32 n = term_ctr_n(t);
    if (!k.build) {
      FOL_RESERVE(g_vo_task, g_vo_task_cap, nt + n);
      g_vo_task[nt++] = (FolVoTask){ t, 1u };
      for (u32 i = n; i-- > 0u;) {
        g_vo_task[nt++] = (FolVoTask){ term_ctr_at(t, i), 0u };
      }
      continue;
    }
    nv -= n;
    Term a = g_vo_val[nv], b = n > 1u ? g_vo_val[nv + 1u] : 0;
    u8   at = term_tag(a) == TAG_CTR && term_ext(a) == lt && term_ctr_n(a) == 0u;
    u8   af = term_tag(a) == TAG_CTR && term_ext(a) == lf && term_ctr_n(a) == 0u;
    u8   bt = n > 1u && term_tag(b) == TAG_CTR && term_ext(b) == lt && term_ctr_n(b) == 0u;
    u8   bf = n > 1u && term_tag(b) == TAG_CTR && term_ext(b) == lf && term_ctr_n(b) == 0u;
    Term r = 0;
    switch (lab) {
      case FOL_LAB_NOT:
        r = at ? F : af ? T : 0;
        break;
      case FOL_LAB_AND:
        r = (af || bf) ? F : at ? b : bt ? a : 0;
        break;
      case FOL_LAB_OR:
        r = (at || bt) ? T : af ? b : bf ? a : 0;
        break;
      case FOL_LAB_IMP:
        r = (bt || af) ? T : at ? b : bf ? fol_mk_not(a) : 0;
        break;
      case FOL_LAB_IFF:
        if (af) {
          r = bf ? T : bt ? F : fol_mk_not(b);
        } else if (at) {
          r = b;
        } else if (bf) {
          r = fol_mk_not(a);
        } else if (bt) {
          r = a;
        }
        break;
      default:
        // A quantifier: the variable is a, the body b.
        r = (bt || bf) ? b : 0;
        break;
    }
    if (r == 0) {
      u8 same = a == term_ctr_at(t, 0u) && (n < 2u || b == term_ctr_at(t, 1u));
      Term kids[2] = { a, b };
      r = same ? t : term_new_ctr(lab, kids, n);
    }
    FOL_RESERVE(g_vo_val, g_vo_val_cap, nv);
    g_vo_val[nv++] = r;
  }
  return g_vo_val[0];
}

// === Skolemization ===================================================
//
// Replace every `∃y` with the Skolem term `sk_n(x1, ..., xk)` where
// x1..xk are the enclosing ∀-bound variables in scope.  After this
// step every variable is implicitly universal, so the `∀` wrappers
// also drop -- the result is a quantifier-free formula whose free
// variables are universally quantified at the outermost level.
//
// Fresh Skolem function symbols live at `FOL_LAB_SKOLEM_BASE +
// counter`, where the BASE sits well above the connective labels so
// they don't collide.  A global counter assigns them in increasing
// order; reset with fol_reset_skolem before each independent run.
//
// Caller convention: run `fol_nnf` first so the input has no `->` /
// `<->` connectives.  This Skolemizer handles `->` / `<->` defensively
// as well (it recurses through their args) -- correctness then depends
// on those subforms being NNF-equivalent.

// thvm CTR labels are encoded in EXT_MASK = 0x3FFFF (18 bits, max
// 262143).  Connectives live at 0xFFF0..0xFFF6 (~65520); user
// predicate labels typically take low values.  Skolems fit safely
// above the connectives but below the 18-bit ceiling.
// The Skolem and Tseitin families sit above the user labels; a caller
// with a signature past the connectives (fol_set_label_floor) moves both
// up before allocating any.
static u32 g_fol_lab_tseitin = 0x10000u;
static u32 g_fol_lab_skolem  = 0x20000u;
#define FOL_LAB_SKOLEM_BASE g_fol_lab_skolem

static u32 g_fol_skolem_next = 0u;
// Told each variable the Skolemization replaces and the term replacing it,
// and each binder the rectification renames (the finite model builder
// reads its witnesses from them).
static void (*g_fol_sk_note)(u32 var_id, Term sk) = NULL;
static void (*g_fol_rect_note)(u32 var_id, u32 renamed) = NULL;
// Set when a Skolem or Tseitin family runs out of labels (the CTR label
// field is 18 bits): a label past its range would alias an existing
// symbol, so the clausification must be abandoned, never wrapped.
static u8  g_fol_sk_out = 0u;
static u8  g_fol_ts_out = 0u;
// The definitions of the names a definitional clausification makes, kept
// for the proof, by the names' numbers.
static u8    g_fol_ts_keep    = 0u;
static Term *g_fol_ts_def     = NULL;
static u32   g_fol_ts_def_cap = 0u;

fn void fol_reset_skolem(void) { g_fol_skolem_next = 0u; g_fol_sk_out = 0u; }
fn u8   fol_labels_exhausted(void) { return (u8)(g_fol_sk_out | g_fol_ts_out); }

// Substitute `var_id` in `t` with `repl`; structure-shares unchanged
// subterms.  Local to this file to keep the Skolem path free of any
// thvm_subst_apply dependency (whose REWRITE_MAX_VAR cap would force
// the user to fit all formula vars under 256).  Post-order: a node is
// rebuilt, after its children, only when one of them changed.
typedef struct { Term t; u8 build; } FolVsTask;
static FolVsTask *g_vs_task = NULL;
static u32        g_vs_task_cap = 0u;
static Term      *g_vs_val = NULL;
static u32        g_vs_val_cap = 0u;

static Term fol_var_subst(Term t, u32 var_id, Term repl) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_vs_task, g_vs_task_cap, nt);
  g_vs_task[nt++] = (FolVsTask){ t, 0u };
  while (nt > 0u) {
    fol_poll();
    FolVsTask k = g_vs_task[--nt];
    Term x = k.t;
    if (k.build) {
      u32 n = term_ctr_n(x);
      u32 base = nv - n;
      u8 changed = 0u;
      for (u32 i = 0; i < n; i++) {
        if (g_vs_val[base + i] != term_ctr_at(x, i)) {
          changed = 1u;
        }
      }
      Term r = changed ? term_new_ctr(term_ext(x), g_vs_val + base, n) : x;
      nv = base;
      g_vs_val[nv++] = r;
      continue;
    }
    Term r = x;
    if (term_tag(x) == TAG_FVR) {
      if (term_ext(x) == var_id) {
        r = repl;
      }
    } else if (term_tag(x) == TAG_CTR) {
      // An inner quantifier over the SAME variable shadows it: the
      // substitution must not cross the binder (it would replace the
      // binder's own var slot with a non-variable term, wedging the
      // Skolemizer and leaving the quantifier in the "CNF").
      u32 lab = term_ext(x);
      u8 shadow = 0u;
      if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
        Term var = term_ctr_at(x, 0u);
        shadow = (term_tag(var) == TAG_FVR && term_ext(var) == var_id);
      }
      u32 n = term_ctr_n(x);
      if (!shadow && n > 0u) {
        FOL_RESERVE(g_vs_task, g_vs_task_cap, nt + n);
        g_vs_task[nt++] = (FolVsTask){ x, 1u };
        for (u32 i = n; i-- > 0u;) {
          g_vs_task[nt++] = (FolVsTask){ term_ctr_at(x, i), 0u };
        }
        continue;
      }
    }
    FOL_RESERVE(g_vs_val, g_vs_val_cap, nv);
    g_vs_val[nv++] = r;
  }
  return g_vs_val[0];
}

// Variable-id occurrence stamps shared by the Skolemizer and the
// Tseitin/chunking passes: stamp[id] == epoch marks id as seen in the
// current walk.  Grown on demand (a Coq-exported record binds 1300
// variables; a fixed table silently dropped the rest).
static u32 *g_fol_vstamp = NULL;
static u32  g_fol_vstamp_cap = 0u;
static u32  g_fol_vepoch = 0u;

static void fol_vstamp_fit(u32 id) {
  if (id < g_fol_vstamp_cap) return;
  u32 ncap = (g_fol_vstamp_cap == 0u) ? 1024u : g_fol_vstamp_cap;
  while (ncap <= id) ncap *= 2u;
  u32 *ns = (u32 *)fol_scratch_realloc(g_fol_vstamp, (size_t)ncap * sizeof(u32));
  if (ns == NULL) {
    thvm_fatal("thvm: out of memory in clausification");
  }
  memset(ns + g_fol_vstamp_cap, 0, (size_t)(ncap - g_fol_vstamp_cap) * sizeof(u32));
  g_fol_vstamp = ns;
  g_fol_vstamp_cap = ncap;
}

static void fol_vepoch_next(void) {
  if (++g_fol_vepoch == 0u) {
    if (g_fol_vstamp != NULL) memset(g_fol_vstamp, 0, (size_t)g_fol_vstamp_cap * sizeof(u32));
    g_fol_vepoch = 1u;
  }
}

// Stamp every variable id occurring in `t` (binders included).
static Term *g_fol_walk = NULL;
static u32   g_fol_walk_cap = 0u;

static void fol_stamp_vars(Term t) {
  u32 n = 0u;
  FOL_RESERVE(g_fol_walk, g_fol_walk_cap, n);
  g_fol_walk[n++] = t;
  while (n > 0u) {
    fol_poll();
    Term x = g_fol_walk[--n];
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      fol_vstamp_fit(id);
      g_fol_vstamp[id] = g_fol_vepoch;
    } else if (term_tag(x) == TAG_CTR) {
      u32 nk = term_ctr_n(x);
      FOL_RESERVE(g_fol_walk, g_fol_walk_cap, n + nk);
      for (u32 i = 0; i < nk; i++) {
        g_fol_walk[n++] = term_ctr_at(x, i);
      }
    }
  }
}

static u8 fol_var_stamped(u32 id) {
  return (id < g_fol_vstamp_cap && g_fol_vstamp[id] == g_fol_vepoch) ? 1u : 0u;
}

// The universal scope of the Skolemizer: one shared stack (a scope
// copy per binder was O(depth^2), and a fixed 256-slot copy returned
// the formula with its quantifiers still inside past that depth).
static Term *g_fol_sk_univ = NULL;
static u32   g_fol_sk_univ_cap = 0u;
static Term *g_fol_sk_args = NULL;
static u32   g_fol_sk_args_cap = 0u;

static void fol_sk_fit(Term **a, u32 *cap, u32 need) {
  if (need < *cap) return;
  u32 ncap = (*cap == 0u) ? 256u : *cap;
  while (ncap <= need) ncap *= 2u;
  Term *na = (Term *)fol_scratch_realloc(*a, (size_t)ncap * sizeof(Term));
  if (na == NULL) {
    thvm_fatal("thvm: out of memory in Skolemization");
  }
  *a = na;
  *cap = ncap;
}

// Pre-order over an explicit stack: an EVAL task carries its node and
// the depth of its universal scope (the prefix of g_fol_sk_univ it may
// read -- entries past it belong to finished siblings); the connective
// it keeps is rebuilt by a MK task over its children's results.
enum { FOL_SK_EVAL, FOL_SK_MK };

typedef struct { Term t; u32 n_univ; u32 lab; u8 op; } FolSkTask;
static FolSkTask *g_sk_task = NULL;
static u32        g_sk_task_cap = 0u;
static Term      *g_sk_val = NULL;
static u32        g_sk_val_cap = 0u;

static void fol_sk_push(u32 *nt, Term t, u32 n_univ, u32 lab, u8 op) {
  FOL_RESERVE(g_sk_task, g_sk_task_cap, *nt);
  g_sk_task[*nt] = (FolSkTask){ t, n_univ, lab, op };
  (*nt)++;
}

static void fol_sk_val(u32 *nv, Term t) {
  FOL_RESERVE(g_sk_val, g_sk_val_cap, *nv);
  g_sk_val[(*nv)++] = t;
}

// The Skolem term replacing an existentially bound variable whose body
// is `body`, over the first `n_univ` entries of the universal scope; 0
// once the Skolem label family is spent.
static Term fol_skolem_term(Term body, u32 n_univ, u8 tight) {
  if (FOL_LAB_SKOLEM_BASE + g_fol_skolem_next > (u32)EXT_MASK) {
    g_fol_sk_out = 1u;
    return 0;
  }
  u32 sk_label = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next;
  g_fol_skolem_next++;
  if (n_univ == 0u) {
    return term_new_ctr(sk_label, NULL, 0u);
  }
  if (!tight && n_univ <= REWRITE_MAX_ARITY) {
    return term_new_ctr(sk_label, g_fol_sk_univ, n_univ);
  }
  fol_vepoch_next();
  fol_stamp_vars(body);
  u32 na = 0u;
  for (u32 i = 0; i < n_univ; i++) {
    Term u = g_fol_sk_univ[i];
    if (term_tag(u) != TAG_FVR || !fol_var_stamped(term_ext(u))) {
      continue;
    }
    u32 dup = 0u;
    for (u32 j = 0; j < na && !dup; j++) {
      dup = (g_fol_sk_args[j] == u);
    }
    if (dup) {
      continue;
    }
    fol_sk_fit(&g_fol_sk_args, &g_fol_sk_args_cap, na);
    g_fol_sk_args[na++] = u;
  }
  return term_new_ctr(sk_label, na ? g_fol_sk_args : NULL, na);
}

// A run of consecutive existential binders is Skolemized at once: one
// substitution walk for the whole run instead of one per binder
// (HWV061+1: a 28k-binder prefix over a 327k-atom matrix, each binder's
// own walk over the rest -- quadratic; HWV086+1's 2.7k binders under 107
// universals stamped and substituted the growing body per binder).  The
// run is the longest chain whose variables are distinct and none a
// universal of the scope.  Then no binder's substitution reaches
// another's Skolem term (their arguments are universals of the scope),
// a binder inside the body shadows only its own variable, and past
// REWRITE_MAX_ARITY universals every binder of the run keeps the same
// arguments -- the universals the innermost body mentions (the chain's
// own binders add none, and an earlier Skolem term's arguments are
// among them) -- so the simultaneous substitution is the
// one-at-a-time one.  Its variables go to g_fol_run_vids.
static u32 *g_fol_run_vids = NULL;
static u32  g_fol_run_vids_cap = 0u;

static u32 fol_sk_run(Term g, u32 n_univ) {
  fol_vepoch_next();
  for (u32 i = 0; i < n_univ; i++) {
    Term u = g_fol_sk_univ[i];
    if (term_tag(u) == TAG_FVR) {
      fol_vstamp_fit(term_ext(u));
      g_fol_vstamp[term_ext(u)] = g_fol_vepoch;
    }
  }
  u32 k = 0u;
  while (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_EX) {
    Term var = term_ctr_at(g, 0u);
    if (term_tag(var) != TAG_FVR || fol_var_stamped(term_ext(var))) {
      break;
    }
    u32 id = term_ext(var);
    fol_vstamp_fit(id);
    g_fol_vstamp[id] = g_fol_vepoch;
    FOL_RESERVE(g_fol_run_vids, g_fol_run_vids_cap, k);
    g_fol_run_vids[k++] = id;
    g = term_ctr_at(g, 1u);
  }
  return k;
}

// The run's substitution: g_fol_run_map[id] is the Skolem term replacing
// variable `id` (0 = none).  Post-order like fol_var_subst; a binder of
// a run variable clears its entry for its subtree (restored after it).
static Term *g_fol_run_map = NULL;
static u32   g_fol_run_map_cap = 0u;

enum { FOL_VR_EVAL, FOL_VR_BUILD, FOL_VR_RESTORE };
typedef struct { Term t; u32 vid; u8 op; } FolVrTask;
static FolVrTask *g_vr_task = NULL;
static u32        g_vr_task_cap = 0u;

static void fol_run_map_fit(u32 id) {
  if (id < g_fol_run_map_cap) {
    return;
  }
  u32 old = g_fol_run_map_cap;
  g_fol_run_map = fol_grow(g_fol_run_map, &g_fol_run_map_cap, id, sizeof(Term));
  memset(g_fol_run_map + old, 0, (size_t)(g_fol_run_map_cap - old) * sizeof(Term));
}

static Term fol_var_subst_run(Term t) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_vr_task, g_vr_task_cap, nt);
  g_vr_task[nt++] = (FolVrTask){ t, 0u, FOL_VR_EVAL };
  while (nt > 0u) {
    fol_poll();
    FolVrTask k = g_vr_task[--nt];
    Term x = k.t;
    if (k.op == FOL_VR_RESTORE) {
      g_fol_run_map[k.vid] = x;
      continue;
    }
    if (k.op == FOL_VR_BUILD) {
      u32 n = term_ctr_n(x);
      u32 base = nv - n;
      u8 changed = 0u;
      for (u32 i = 0; i < n; i++) {
        if (g_vs_val[base + i] != term_ctr_at(x, i)) {
          changed = 1u;
        }
      }
      Term r = changed ? term_new_ctr(term_ext(x), g_vs_val + base, n) : x;
      nv = base;
      g_vs_val[nv++] = r;
      continue;
    }
    Term r = x;
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      if (id < g_fol_run_map_cap && g_fol_run_map[id] != 0) {
        r = g_fol_run_map[id];
      }
    } else if (term_tag(x) == TAG_CTR && term_ctr_n(x) > 0u) {
      u32 lab = term_ext(x);
      u32 n = term_ctr_n(x);
      FOL_RESERVE(g_vr_task, g_vr_task_cap, nt + n + 1u);
      if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
        Term var = term_ctr_at(x, 0u);
        u32 id = term_ext(var);
        if (term_tag(var) == TAG_FVR && id < g_fol_run_map_cap && g_fol_run_map[id] != 0) {
          g_vr_task[nt++] = (FolVrTask){ g_fol_run_map[id], id, FOL_VR_RESTORE };
          g_fol_run_map[id] = 0;
        }
      }
      g_vr_task[nt++] = (FolVrTask){ x, 0u, FOL_VR_BUILD };
      for (u32 i = n; i-- > 0u;) {
        g_vr_task[nt++] = (FolVrTask){ term_ctr_at(x, i), 0u, FOL_VR_EVAL };
      }
      continue;
    }
    FOL_RESERVE(g_vs_val, g_vs_val_cap, nv);
    g_vs_val[nv++] = r;
  }
  return g_vs_val[0];
}

// Rectification.  The Skolemizer drops every universal binder, so two
// binders of one variable id would merge into one variable: a nested
// or sibling rebinding (`(! [X] : p(X)) | (! [X] : q(X))`, one id under
// the name-keyed TPTP front end), a binder of an id that also occurs
// free, or the two copies NNF makes of an equivalence's side.  The
// merged clauses are weaker than the formula: a refutation of them is
// still sound, but their saturation no longer shows the formula
// satisfiable (LCL646+1.005 saturated).  A binder keeps its id unless
// the id occurs free or an earlier binder took it; then it binds a
// fresh id above every id of the formula.  Pass 1 stamps the free ids,
// with g_fol_run_map marking the ids in scope; pass 2 renames.
static Term fol_rectify(Term f) {
  fol_vepoch_next();
  u32 top = 0u, nt = 0u;
  FOL_RESERVE(g_vr_task, g_vr_task_cap, nt);
  g_vr_task[nt++] = (FolVrTask){ f, 0u, FOL_VR_EVAL };
  while (nt > 0u) {
    fol_poll();
    FolVrTask k = g_vr_task[--nt];
    Term x = k.t;
    if (k.op == FOL_VR_RESTORE) {
      g_fol_run_map[k.vid] = x;
      continue;
    }
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      top = (id > top) ? id : top;
      if (id >= g_fol_run_map_cap || g_fol_run_map[id] == 0) {
        fol_vstamp_fit(id);
        g_fol_vstamp[id] = g_fol_vepoch;
      }
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 n = term_ctr_n(x);
    u32 lab = term_ext(x);
    u32 first = 0u;
    FOL_RESERVE(g_vr_task, g_vr_task_cap, nt + n + 1u);
    if ((lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && n == 2u &&
        term_tag(term_ctr_at(x, 0u)) == TAG_FVR) {
      Term var = term_ctr_at(x, 0u);
      u32 id = term_ext(var);
      top = (id > top) ? id : top;
      fol_run_map_fit(id);
      g_vr_task[nt++] = (FolVrTask){ g_fol_run_map[id], id, FOL_VR_RESTORE };
      g_fol_run_map[id] = var;
      first = 1u;
    }
    for (u32 i = n; i-- > first;) {
      g_vr_task[nt++] = (FolVrTask){ term_ctr_at(x, i), 0u, FOL_VR_EVAL };
    }
  }
  u32 next = top + 1u, nv = 0u;
  g_vr_task[nt++] = (FolVrTask){ f, 0u, FOL_VR_EVAL };
  while (nt > 0u) {
    fol_poll();
    FolVrTask k = g_vr_task[--nt];
    Term x = k.t;
    if (k.op == FOL_VR_RESTORE) {
      g_fol_run_map[k.vid] = x;
      continue;
    }
    if (k.op == FOL_VR_BUILD) {
      u32 n = term_ctr_n(x);
      u32 base = nv - n;
      u8 changed = 0u;
      for (u32 i = 0; i < n; i++) {
        if (g_vs_val[base + i] != term_ctr_at(x, i)) {
          changed = 1u;
        }
      }
      Term r = changed ? term_new_ctr(term_ext(x), g_vs_val + base, n) : x;
      nv = base;
      g_vs_val[nv++] = r;
      continue;
    }
    Term r = x;
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      if (id < g_fol_run_map_cap && g_fol_run_map[id] != 0) {
        r = g_fol_run_map[id];
      }
    } else if (term_tag(x) == TAG_CTR && term_ctr_n(x) > 0u) {
      u32 lab = term_ext(x);
      u32 n = term_ctr_n(x);
      FOL_RESERVE(g_vr_task, g_vr_task_cap, nt + n + 2u);
      if ((lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && n == 2u &&
          term_tag(term_ctr_at(x, 0u)) == TAG_FVR) {
        u32 id = term_ext(term_ctr_at(x, 0u));
        if (!fol_var_stamped(id)) {
          fol_vstamp_fit(id);
          g_fol_vstamp[id] = g_fol_vepoch;
        } else if (next > (u32)EXT_MASK) {
          g_fol_sk_out = 1u;
        } else {
          fol_run_map_fit(id);
          g_vr_task[nt++] = (FolVrTask){ g_fol_run_map[id], id, FOL_VR_RESTORE };
          g_fol_run_map[id] = term_new_fvr(next++);
          if (g_fol_rect_note != NULL) {
            g_fol_rect_note(id, next - 1u);
          }
        }
      }
      g_vr_task[nt++] = (FolVrTask){ x, 0u, FOL_VR_BUILD };
      for (u32 i = n; i-- > 0u;) {
        g_vr_task[nt++] = (FolVrTask){ term_ctr_at(x, i), 0u, FOL_VR_EVAL };
      }
      continue;
    }
    FOL_RESERVE(g_vs_val, g_vs_val_cap, nv);
    g_vs_val[nv++] = r;
  }
  return g_vs_val[0];
}

// The variable each new one of the last fol_rectify_reading stands for.
static u32 *g_fol_read_from = NULL;
static u32  g_fol_read_cap = 0u, g_fol_read_n = 0u;

// Vampire's rectification (Shell/Rectify.cpp): every binder of the closed
// formula f takes the next number from 0 on, in reading order.
fn Term fol_rectify_reading(Term f) {
  u32 next = 0u, nt = 0u, nv = 0u;
  FOL_RESERVE(g_vr_task, g_vr_task_cap, nt);
  g_vr_task[nt++] = (FolVrTask){ f, 0u, FOL_VR_EVAL };
  while (nt > 0u) {
    fol_poll();
    FolVrTask k = g_vr_task[--nt];
    Term x = k.t;
    if (k.op == FOL_VR_RESTORE) {
      g_fol_run_map[k.vid] = x;
      continue;
    }
    u32 n = term_tag(x) == TAG_CTR ? term_ctr_n(x) : 0u;
    if (k.op == FOL_VR_BUILD) {
      u32 base = nv - n;
      u8  changed = 0u;
      for (u32 i = 0u; i < n; i++) {
        changed |= g_vs_val[base + i] != term_ctr_at(x, i);
      }
      Term r = changed ? term_new_ctr(term_ext(x), g_vs_val + base, n) : x;
      nv = base;
      g_vs_val[nv++] = r;
      continue;
    }
    if (n == 0u) {
      u32 id = term_ext(x);
      u8  bound = term_tag(x) == TAG_FVR && id < g_fol_run_map_cap && g_fol_run_map[id] != 0;
      FOL_RESERVE(g_vs_val, g_vs_val_cap, nv);
      g_vs_val[nv++] = bound ? g_fol_run_map[id] : x;
      continue;
    }
    FOL_RESERVE(g_vr_task, g_vr_task_cap, nt + n + 2u);
    u32 lab = term_ext(x);
    if ((lab == FOL_LAB_ALL || lab == FOL_LAB_EX) && n == 2u && term_tag(term_ctr_at(x, 0u)) == TAG_FVR) {
      u32 id = term_ext(term_ctr_at(x, 0u));
      fol_run_map_fit(id);
      g_vr_task[nt++] = (FolVrTask){ g_fol_run_map[id], id, FOL_VR_RESTORE };
      FOL_RESERVE(g_fol_read_from, g_fol_read_cap, next);
      g_fol_read_from[next] = id;
      g_fol_run_map[id] = term_new_fvr(next++);
    }
    g_vr_task[nt++] = (FolVrTask){ x, 0u, FOL_VR_BUILD };
    for (u32 i = n; i-- > 0u;) {
      g_vr_task[nt++] = (FolVrTask){ term_ctr_at(x, i), 0u, FOL_VR_EVAL };
    }
  }
  g_fol_read_n = next;
  return g_vs_val[0];
}

static Term fol_skolemize_impl(Term f, u8 tight) {
  f = fol_rectify(f);
  u32 nt = 0u, nv = 0u;
  fol_sk_push(&nt, f, 0u, 0u, FOL_SK_EVAL);
  while (nt > 0u) {
    fol_poll();
    FolSkTask k = g_sk_task[--nt];
    if (k.op == FOL_SK_MK) {
      if (k.lab == FOL_LAB_NOT) {
        Term a = g_sk_val[--nv];
        fol_sk_val(&nv, fol_mk_not(a));
      } else {
        Term kids[2];
        kids[1] = g_sk_val[--nv];
        kids[0] = g_sk_val[--nv];
        fol_sk_val(&nv, term_new_ctr(k.lab, kids, 2u));
      }
      continue;
    }
    Term g = k.t;
    u32 n_univ = k.n_univ;
    if (term_tag(g) != TAG_CTR) {
      fol_sk_val(&nv, g);
      continue;
    }
    u32 lab = term_ext(g);
    switch (lab) {
      case FOL_LAB_NOT:
        fol_sk_push(&nt, 0, 0u, lab, FOL_SK_MK);
        fol_sk_push(&nt, term_ctr_at(g, 0u), n_univ, 0u, FOL_SK_EVAL);
        break;
      case FOL_LAB_AND:
      case FOL_LAB_OR:
      case FOL_LAB_IMP:
      case FOL_LAB_IFF:
        fol_sk_push(&nt, 0, 0u, lab, FOL_SK_MK);
        fol_sk_push(&nt, term_ctr_at(g, 1u), n_univ, 0u, FOL_SK_EVAL);
        fol_sk_push(&nt, term_ctr_at(g, 0u), n_univ, 0u, FOL_SK_EVAL);
        break;
      case FOL_LAB_ALL:
        // Extend univ scope; drop the `!` -- everything stays implicit.
        fol_sk_fit(&g_fol_sk_univ, &g_fol_sk_univ_cap, n_univ);
        g_fol_sk_univ[n_univ] = term_ctr_at(g, 0u);
        fol_sk_push(&nt, term_ctr_at(g, 1u), n_univ + 1u, 0u, FOL_SK_EVAL);
        break;
      case FOL_LAB_EX: {
        u32 run = fol_sk_run(g, n_univ);
        if (run >= 2u &&
            FOL_LAB_SKOLEM_BASE + g_fol_skolem_next + (run - 1u) <= (u32)EXT_MASK) {
          Term inner = g;
          for (u32 i = 0; i < run; i++) {
            inner = term_ctr_at(inner, 1u);
          }
          const Term *args = g_fol_sk_univ;
          u32 na = n_univ;
          if ((tight && n_univ > 0u) || n_univ > REWRITE_MAX_ARITY) {
            fol_vepoch_next();
            fol_stamp_vars(inner);
            na = 0u;
            for (u32 i = 0; i < n_univ; i++) {
              Term u = g_fol_sk_univ[i];
              if (term_tag(u) != TAG_FVR || !fol_var_stamped(term_ext(u))) {
                continue;
              }
              u32 dup = 0u;
              for (u32 j = 0; j < na && !dup; j++) {
                dup = (g_fol_sk_args[j] == u);
              }
              if (!dup) {
                fol_sk_fit(&g_fol_sk_args, &g_fol_sk_args_cap, na);
                g_fol_sk_args[na++] = u;
              }
            }
            args = g_fol_sk_args;
          }
          for (u32 i = 0; i < run; i++) {
            u32 id = g_fol_run_vids[i];
            u32 sk_label = FOL_LAB_SKOLEM_BASE + g_fol_skolem_next;
            g_fol_skolem_next++;
            fol_run_map_fit(id);
            g_fol_run_map[id] = term_new_ctr(sk_label, na ? args : NULL, na);
            if (g_fol_sk_note != NULL) {
              g_fol_sk_note(id, g_fol_run_map[id]);
            }
          }
          Term substituted = fol_var_subst_run(inner);
          for (u32 i = 0; i < run; i++) {
            g_fol_run_map[g_fol_run_vids[i]] = 0;
          }
          fol_sk_push(&nt, substituted, n_univ, 0u, FOL_SK_EVAL);
          break;
        }
        Term var  = term_ctr_at(g, 0u);
        Term body = term_ctr_at(g, 1u);
        Term sk_term = (term_tag(var) == TAG_FVR) ? fol_skolem_term(body, n_univ, tight) : 0;
        if (sk_term == 0) {
          fol_sk_val(&nv, g);   // not a variable binder, or labels spent
          break;
        }
        if (g_fol_sk_note != NULL) {
          g_fol_sk_note(term_ext(var), sk_term);
        }
        Term substituted = fol_var_subst(body, term_ext(var), sk_term);
        fol_sk_push(&nt, substituted, n_univ, 0u, FOL_SK_EVAL);
        break;
      }
      default:
        // Atom / non-connective: returned unchanged.
        fol_sk_val(&nv, g);
        break;
    }
  }
  return g_sk_val[0];
}

fn Term fol_skolemize(Term f) {
  return fol_skolemize_impl(f, 0u);
}

fn Term fol_skolemize_min(Term f) {
  return fol_skolemize_impl(f, 1u);
}

// True iff `label` is a Skolem function symbol generated by the
// pipeline.  Useful for trace printers / proof reconstruction.
fn u8 fol_is_skolem(u32 label) {
  return (label >= FOL_LAB_SKOLEM_BASE) ? 1u : 0u;
}

// === CNF distribution ===============================================
//
// Take an NNF + skolemized formula (whose only connectives are AND,
// OR, NOT-on-atom) and rewrite it into a conjunction-of-disjunctions:
//
//   distribute(p ∧ q) = distribute(p) ∧ distribute(q)
//   distribute(p ∨ q) = or_cnf(distribute(p), distribute(q))
//   distribute(literal) = literal
//
// or_cnf joins two CNFs: (a ∧ b) ∨ y = (a ∨ y) ∧ (b ∨ y), then
// x ∨ (a ∧ b) = (x ∨ a) ∧ (x ∨ b), else x ∨ y.  Both sides are already
// distributed, so every result node is built once: distributing a
// joined side again rebuilds its AND spine per conjunct of the other,
// quadratic in the clause count (LCL681+1.015's 1590-clause, 109k-
// literal CNF exhausted a 2^30-cell term heap that way).
//
// Worst-case exponential in nested-OR depth -- the classical Tseitin
// alternative (intro auxiliary atoms) avoids that blowup but enlarges
// the signature; the FOF front end routes such records through it.

//
// One explicit stack runs both: DIST distributes a node, OR_CNF joins
// two distributed sides, JOIN pops the two sides a DIST of an OR left
// and schedules their OR_CNF, AND builds a conjunction of two results.
enum { FOL_DI_DIST, FOL_DI_OR_CNF, FOL_DI_JOIN, FOL_DI_AND };

typedef struct { Term x, y; u8 op; } FolDiTask;
static FolDiTask *g_di_task = NULL;
static u32        g_di_task_cap = 0u;
static Term      *g_di_val = NULL;
static u32        g_di_val_cap = 0u;

static void fol_di_push(u32 *nt, u8 op, Term x, Term y) {
  FOL_RESERVE(g_di_task, g_di_task_cap, *nt);
  g_di_task[*nt] = (FolDiTask){ x, y, op };
  (*nt)++;
}

static void fol_di_val(u32 *nv, Term t) {
  FOL_RESERVE(g_di_val, g_di_val_cap, *nv);
  g_di_val[(*nv)++] = t;
}

static u8 fol_is_and(Term t) {
  return (term_tag(t) == TAG_CTR && term_ext(t) == FOL_LAB_AND) ? 1u : 0u;
}

fn Term fol_distribute(Term f) {
  u32 nt = 0u, nv = 0u;
  fol_di_push(&nt, FOL_DI_DIST, f, 0);
  while (nt > 0u) {
    fol_poll();
    FolDiTask k = g_di_task[--nt];
    switch (k.op) {
      case FOL_DI_DIST: {
        u32 lab = (term_tag(k.x) == TAG_CTR) ? term_ext(k.x) : 0u;
        if (lab == FOL_LAB_AND || lab == FOL_LAB_OR) {
          fol_di_push(&nt, (lab == FOL_LAB_AND) ? FOL_DI_AND : FOL_DI_JOIN, 0, 0);
          fol_di_push(&nt, FOL_DI_DIST, term_ctr_at(k.x, 1u), 0);
          fol_di_push(&nt, FOL_DI_DIST, term_ctr_at(k.x, 0u), 0);
        } else {
          // NOT-on-atom or literal atom -- leave alone.
          fol_di_val(&nv, k.x);
        }
        break;
      }
      case FOL_DI_JOIN: {
        Term y = g_di_val[--nv];
        Term x = g_di_val[--nv];
        fol_di_push(&nt, FOL_DI_OR_CNF, x, y);
        break;
      }
      case FOL_DI_OR_CNF:
        if (fol_is_and(k.x)) {
          fol_di_push(&nt, FOL_DI_AND, 0, 0);
          fol_di_push(&nt, FOL_DI_OR_CNF, term_ctr_at(k.x, 1u), k.y);
          fol_di_push(&nt, FOL_DI_OR_CNF, term_ctr_at(k.x, 0u), k.y);
        } else if (fol_is_and(k.y)) {
          fol_di_push(&nt, FOL_DI_AND, 0, 0);
          fol_di_push(&nt, FOL_DI_OR_CNF, k.x, term_ctr_at(k.y, 1u));
          fol_di_push(&nt, FOL_DI_OR_CNF, k.x, term_ctr_at(k.y, 0u));
        } else {
          fol_di_val(&nv, fol_mk_or(k.x, k.y));
        }
        break;
      default: {
        Term q = g_di_val[--nv];
        Term p = g_di_val[--nv];
        fol_di_val(&nv, fol_mk_and(p, q));
        break;
      }
    }
  }
  return g_di_val[0];
}

// === clause extraction ==============================================
//
// Walk a fully-distributed (NNF + skolemized + distributed) formula
// and emit one FolClause per top-level disjunct.

// Append `lit` to the literals array, growing if needed.
static void fol_extract_lit(FolLit **lits, u32 *n, u32 *cap, FolLit lit) {
  if (*n >= *cap) {
    u32 ncap = (*cap == 0u) ? 8u : (*cap) * 2u;
    FolLit *grow = (FolLit *)realloc(*lits, (size_t)ncap * sizeof(FolLit));
    if (grow == NULL) return;
    *lits = grow;
    *cap = ncap;
  }
  (*lits)[*n] = lit;
  *n += 1u;
}

// Walk an OR subtree and append every literal into `*lits`, left to
// right.
static Term *g_eo_stk = NULL;
static u32   g_eo_stk_cap = 0u;

static void fol_extract_or(Term f, FolLit **lits, u32 *n, u32 *cap) {
  u32 ns = 0u;
  FOL_RESERVE(g_eo_stk, g_eo_stk_cap, ns);
  g_eo_stk[ns++] = f;
  while (ns > 0u) {
    fol_poll();
    Term g = g_eo_stk[--ns];
    if (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_OR) {
      FOL_RESERVE(g_eo_stk, g_eo_stk_cap, ns + 2u);
      g_eo_stk[ns++] = term_ctr_at(g, 1u);
      g_eo_stk[ns++] = term_ctr_at(g, 0u);
      continue;
    }
    FolLit lit;
    if (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_NOT) {
      lit.atom = term_ctr_at(g, 0u);
      lit.sign = 1u;
    } else {
      lit.atom = g;
      lit.sign = 0u;
    }
    fol_extract_lit(lits, n, cap, lit);
  }
}

static void fol_push_clause(FolClause ***out, u32 *n, u32 *cap, FolClause *c) {
  if (*n >= *cap) {
    u32 ncap = (*cap == 0u) ? 8u : (*cap) * 2u;
    FolClause **grow = (FolClause **)realloc(*out, (size_t)ncap * sizeof(FolClause *));
    if (grow == NULL) { fol_clause_free(c); return; }
    *out = grow;
    *cap = ncap;
  }
  (*out)[*n] = c;
  *n += 1u;
}

static void fol_push_lits(FolClause ***out, u32 *n, u32 *cap,
                          const FolLit *lits, u32 nl) {
  FolClause *c = fol_clause_new(nl);
  if (c == NULL) return;
  for (u32 i = 0; i < nl; i++) c->lits[i] = lits[i];
  fol_push_clause(out, n, cap, c);
}

static Term fol_fresh_aux(const Term *vars, u32 n_vars);   // Tseitin, below
static void fol_ts_define(Term name, Term body);
static Term fol_ts_close(Term body, Term name);
static Term fol_lits_formula(const FolLit *lits, u32 n);

// Distinct variables of a subformula (or of a chunked clause's shared
// part), first-occurrence order, in one shared growable list.
static Term *g_fol_ts_vars = NULL;
static u32   g_fol_ts_vars_cap = 0u;

// Append (once, first occurrence) every variable of `t` stamped in the
// current epoch; a taken variable's stamp is cleared.
static void fol_collect_shared(Term t, u32 *n) {
  u32 ns = 0u;
  FOL_RESERVE(g_fol_walk, g_fol_walk_cap, ns);
  g_fol_walk[ns++] = t;
  while (ns > 0u) {
    fol_poll();
    Term x = g_fol_walk[--ns];
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      if (!fol_var_stamped(id)) {
        continue;
      }
      g_fol_vstamp[id] = 0u;
      fol_sk_fit(&g_fol_ts_vars, &g_fol_ts_vars_cap, *n);
      g_fol_ts_vars[(*n)++] = x;
    } else if (term_tag(x) == TAG_CTR) {
      u32 nk = term_ctr_n(x);
      FOL_RESERVE(g_fol_walk, g_fol_walk_cap, ns + nk);
      for (u32 i = nk; i-- > 0u;) {
        g_fol_walk[ns++] = term_ctr_at(x, i);
      }
    }
  }
}

// Literals per piece of a chunked wide clause.  WHY 8: an all-negative
// (goal) clause then chunks into Horn rules ~L1..~L7 | a1,
// ~a1 | ~L8..~L13 | a2, ... whose bodies the Horn release can join (it
// takes at most 8 conditions); 63-literal pieces were rules no Horn lane
// could use.
#define FOL_WIDE_PIECE 8u

// Chunk a disjunction into pieces of at most FOL_WIDE_PIECE literals,
// naming each remainder:
//   A | B  ~~>  { A | a(x),  ~a(x) | B },  x = vars(A) & vars(B).
// Sound: any model of A | B satisfies both with a(x) := !y B(x,y)
// (y = the rest of B's variables): where A fails, B holds for every
// y.  Resolving on a(x) gives A | B back.  The names come from the
// Tseitin family, so the proof layer declares them as definitions.
static void fol_append_pieces(FolClause ***out, u32 *n, u32 *cap,
                              const FolLit *lits, u32 nl) {
  FolLit buf[FOL_WIDE_PIECE];
  FolLit prev = { 0, 0u };
  u32 have_prev = 0u;
  u32 i = 0u;
  while (nl - i > FOL_WIDE_PIECE - have_prev) {
    u32 take = FOL_WIDE_PIECE - 1u - have_prev;
    u32 k = 0u;
    if (have_prev) buf[k++] = prev;
    for (u32 j = 0; j < take; j++) buf[k++] = lits[i + j];
    i += take;
    // Shared variables: those of everything so far that the rest uses.
    fol_vepoch_next();
    for (u32 j = i; j < nl; j++) fol_stamp_vars(lits[j].atom);
    u32 nv = 0u;
    for (u32 j = 0; j < i; j++) fol_collect_shared(lits[j].atom, &nv);
    Term aux = fol_fresh_aux(g_fol_ts_vars, nv);
    if (g_fol_ts_keep) {
      fol_ts_define(aux, fol_lits_formula(lits + i, nl - i));
    }
    buf[k++] = (FolLit){ .atom = aux, .sign = 0u };
    fol_push_lits(out, n, cap, buf, k);
    prev = (FolLit){ .atom = aux, .sign = 1u };
    have_prev = 1u;
  }
  u32 k = 0u;
  if (have_prev) buf[k++] = prev;
  for (; i < nl; i++) buf[k++] = lits[i];
  fol_push_lits(out, n, cap, buf, k);
}

// Variable-disjoint components of a clause: union-find over literal
// indices, a variable's first literal kept in g_fol_vowner (valid where
// g_fol_vstamp carries the current epoch).
static u32 *g_fol_vowner = NULL;
static u32  g_fol_vowner_cap = 0u;

static u32 fol_uf_find(u32 *par, u32 x) {
  while (par[x] != x) {
    par[x] = par[par[x]];
    x = par[x];
  }
  return x;
}

static void fol_comp_walk(Term t, u32 lit, u32 *par) {
  switch (term_tag(t)) {
    case TAG_FVR: {
      u32 id = term_ext(t);
      if (fol_var_stamped(id)) {
        u32 a = fol_uf_find(par, lit), b = fol_uf_find(par, g_fol_vowner[id]);
        if (a != b) par[a > b ? a : b] = (a > b) ? b : a;
        return;
      }
      fol_vstamp_fit(id);
      if (g_fol_vowner_cap < g_fol_vstamp_cap) {
        u32 *no = (u32 *)fol_scratch_realloc(g_fol_vowner, (size_t)g_fol_vstamp_cap * sizeof(u32));
        if (no == NULL) {
          thvm_fatal("thvm: out of memory in clausification");
        }
        g_fol_vowner = no;
        g_fol_vowner_cap = g_fol_vstamp_cap;
      }
      g_fol_vstamp[id] = g_fol_vepoch;
      g_fol_vowner[id] = lit;
      return;
    }
    case TAG_CTR: {
      u32 nk = term_ctr_n(t);
      for (u32 i = 0; i < nk; i++) fol_comp_walk(term_ctr_at(t, i), lit, par);
      return;
    }
    default: return;
  }
}

// A disjunction wider than FOL_WIDE_LITS (a 201-literal domain closure
// X = c1 | ... | X = c201; an 85-way negated existential conjecture)
// used to fail clause allocation and vanish -- the record then
// "clausified" to nothing.  Its variable-disjoint components C1..Cm
// (m >= 2) are named first, each by a fresh propositional atom:
//   C1 | ... | Cm  ~~>  { Cj | dj  (Cj all negative),  Cj | ~nj (else),
//                         ~d.. | n.. }
// Sound: with components sharing no variable, C1 | ... | Cm holds iff
// some !Cj holds; a model of the clause satisfies the named set with
// dj := ~!Cj and nj := !Cj, and resolving the top clause against the
// namings gives the clause back.  An all-negative component keeps its
// naming clause Horn (the body of dj), so a goal such as
// ~(?[X]:p1(X) & ... & ?[X]:p85(X)) becomes 85 one-condition rules and
// a propositional goal instead of one 85-condition join.  Every clause
// wider than FOL_WIDE_PIECE is then chunked (fol_append_pieces).
static u32 g_fol_wide_clauses = 0u;   // clauses wider than FOL_WIDE_LITS (FOFSTATS)
static u32 g_fol_wide_cut = FOL_WIDE_LITS;   // the width left whole

static void fol_append_wide(FolClause ***out, u32 *n, u32 *cap,
                            const FolLit *lits, u32 nl) {
  g_fol_wide_clauses += nl > FOL_WIDE_LITS;
  if (nl <= g_fol_wide_cut) {
    fol_push_lits(out, n, cap, lits, nl);
    return;
  }
  u32 *par = (u32 *)malloc((size_t)nl * sizeof(u32));
  u32 *start = (u32 *)calloc((size_t)nl + 1u, sizeof(u32));
  u32 *order = (u32 *)malloc((size_t)nl * sizeof(u32));
  FolLit *top = (FolLit *)malloc((size_t)nl * sizeof(FolLit));
  FolLit *comp = (FolLit *)malloc((size_t)(nl + 1u) * sizeof(FolLit));
  if (par == NULL || start == NULL || order == NULL || top == NULL || comp == NULL) {
    thvm_fatal("thvm: out of memory in clausification");
  }
  for (u32 i = 0; i < nl; i++) par[i] = i;
  fol_vepoch_next();
  for (u32 i = 0; i < nl; i++) fol_comp_walk(lits[i].atom, i, par);
  // Literals grouped by component root (its smallest literal index),
  // input order kept within one.
  for (u32 i = 0; i < nl; i++) par[i] = fol_uf_find(par, i);
  for (u32 i = 0; i < nl; i++) start[par[i] + 1u]++;
  for (u32 r = 0; r < nl; r++) start[r + 1u] += start[r];
  for (u32 i = 0; i < nl; i++) order[start[par[i]]++] = i;
  for (u32 r = nl; r > 0; r--) start[r] = start[r - 1u];
  start[0] = 0u;
  u32 m = 0u;
  for (u32 r = 0; r < nl; r++) {
    if (start[r + 1u] > start[r]) m++;
  }
  if (m < 2u) {
    fol_append_pieces(out, n, cap, lits, nl);
  } else {
    u32 nt = 0u;
    for (u32 r = 0; r < nl; r++) {
      u32 b = start[r], e = start[r + 1u];
      if (b == e) continue;
      u32 k = 0u;
      u8 all_neg = 1u;
      for (u32 q = b; q < e; q++) {
        comp[k++] = lits[order[q]];
        if (lits[order[q]].sign == 0u) all_neg = 0u;
      }
      Term aux = fol_fresh_aux(NULL, 0u);
      if (g_fol_ts_keep) {
        Term all = fol_ts_close(fol_lits_formula(comp, k), aux);
        fol_ts_define(aux, all_neg ? fol_mk_not(all) : all);
      }
      comp[k++] = (FolLit){ .atom = aux, .sign = all_neg ? 0u : 1u };
      top[nt++] = (FolLit){ .atom = aux, .sign = all_neg ? 1u : 0u };
      fol_append_pieces(out, n, cap, comp, k);
    }
    fol_append_pieces(out, n, cap, top, nt);
  }
  free(comp);
  free(top);
  free(order);
  free(start);
  free(par);
}

// Append a clause built from `or_root` to `*out`, growing as needed.
static void fol_append_clause(FolClause ***out, u32 *n, u32 *cap, Term or_root) {
  FolLit *lits = NULL;
  u32 nl = 0u, capl = 0u;
  fol_extract_or(or_root, &lits, &nl, &capl);
  fol_append_wide(out, n, cap, lits, nl);
  free(lits);
}

// Walk the AND-of-... tree and emit a clause per top-level disjunct,
// left to right.
static Term *g_ea_stk = NULL;
static u32   g_ea_stk_cap = 0u;

static void fol_extract_and(Term f, FolClause ***out, u32 *n, u32 *cap) {
  u32 ns = 0u;
  FOL_RESERVE(g_ea_stk, g_ea_stk_cap, ns);
  g_ea_stk[ns++] = f;
  while (ns > 0u) {
    fol_poll();
    Term g = g_ea_stk[--ns];
    if (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_AND) {
      FOL_RESERVE(g_ea_stk, g_ea_stk_cap, ns + 2u);
      g_ea_stk[ns++] = term_ctr_at(g, 1u);
      g_ea_stk[ns++] = term_ctr_at(g, 0u);
      continue;
    }
    fol_append_clause(out, n, cap, g);
  }
}

fn FolClause **fol_extract_clauses(Term cnf_formula, u32 *n_out) {
  if (n_out == NULL) return NULL;
  FolClause **out = NULL;
  u32 n = 0u, cap = 0u;
  fol_extract_and(cnf_formula, &out, &n, &cap);
  *n_out = n;
  return out;
}

// === end-to-end formula -> clauses ==================================
//
// One-shot: f -> NNF -> Skolem -> distribute -> extract.  Returns a
// heap-allocated array of `*n_out` FolClause*; caller owns each
// clause (free via fol_clause_free) and the array (free via free()).
// Resets the Skolem counter so each call is independent.
fn FolClause **fol_formula_to_clauses(Term f, u32 *n_out) {
  if (n_out == NULL) return NULL;
  fol_reset_skolem();
  Term nnf  = fol_nnf(f);
  Term sk   = fol_skolemize(nnf);
  Term cnf_ = fol_distribute(sk);
  return fol_extract_clauses(cnf_, n_out);
}

// === Tseitin structural CNF =========================================
//
// Naïve `fol_distribute` is O(exp) in nested-OR depth.  The Tseitin
// transformation produces a clause set whose size is linear in the
// input formula by introducing a fresh auxiliary atom for every
// compound subformula and encoding the equivalence `aux ↔ G` as a
// small set of clauses.
//
// Auxiliaries are predicates whose arguments are the FREE variables
// of the subformula they name -- so the aux properly captures the
// subformula's truth value at a particular variable binding.
//
// Caller must run fol_nnf + fol_skolemize first; this pass only
// handles ∧, ∨, ¬-on-atom, and atoms.

#define FOL_LAB_TSEITIN_BASE g_fol_lab_tseitin

// Place the Tseitin family at `floor` (>= 0x10000, rounded up to 4096)
// and the Skolem family 0x10000 above it.  0 when no Skolem room would
// remain.  Only before the first Tseitin/Skolem label of a problem.
fn u8 fol_set_label_floor(u32 floor) {
  if (floor < 0x10000u) floor = 0x10000u;
  floor = (floor + 0xFFFu) & ~0xFFFu;
  if (floor + 0x10000u + 0x8000u > (u32)EXT_MASK) return 0u;
  g_fol_lab_tseitin = floor;
  g_fol_lab_skolem  = floor + 0x10000u;
  return 1u;
}

static u32 g_fol_tseitin_next = 0u;

fn void fol_reset_tseitin(void) { g_fol_tseitin_next = 0u; g_fol_ts_out = 0u; }

fn u8 fol_is_tseitin_aux(u32 label) {
  return (label >= FOL_LAB_TSEITIN_BASE && label < FOL_LAB_SKOLEM_BASE) ? 1u : 0u;
}

// The auxiliary predicate naming a subformula carries EVERY variable
// of it: a truncated argument list (the old 128-variable cap) makes
// `aux(v1..v128) <-> G(v1..v200)` assert that G ignores v129..v200 --
// a strengthening, i.e. unsound.

// First-occurrence order: pre-order, children left to right.
static void fol_collect_vars_rec(Term t, u32 *n) {
  u32 ns = 0u;
  FOL_RESERVE(g_fol_walk, g_fol_walk_cap, ns);
  g_fol_walk[ns++] = t;
  while (ns > 0u) {
    fol_poll();
    Term x = g_fol_walk[--ns];
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      if (fol_var_stamped(id)) {
        continue;
      }
      fol_vstamp_fit(id);
      g_fol_vstamp[id] = g_fol_vepoch;
      fol_sk_fit(&g_fol_ts_vars, &g_fol_ts_vars_cap, *n);
      g_fol_ts_vars[(*n)++] = x;
    } else if (term_tag(x) == TAG_CTR) {
      u32 nk = term_ctr_n(x);
      FOL_RESERVE(g_fol_walk, g_fol_walk_cap, ns + nk);
      for (u32 i = nk; i-- > 0u;) {
        g_fol_walk[ns++] = term_ctr_at(x, i);
      }
    }
  }
}

static u32 fol_collect_vars(Term t) {
  u32 n = 0u;
  fol_vepoch_next();
  fol_collect_vars_rec(t, &n);
  return n;
}

// Build a fresh auxiliary atom A_n(v1, ..., vk) from the var list.
static Term fol_fresh_aux(const Term *vars, u32 n_vars) {
  if (FOL_LAB_TSEITIN_BASE + g_fol_tseitin_next >= FOL_LAB_SKOLEM_BASE) {
    g_fol_ts_out = 1u;   // callers abandon the clause set
    return term_new_ctr(FOL_LAB_TSEITIN_BASE, NULL, 0u);
  }
  u32 label = FOL_LAB_TSEITIN_BASE + g_fol_tseitin_next;
  g_fol_tseitin_next++;
  return term_new_ctr(label, n_vars ? vars : NULL, n_vars);
}

static Term fol_lits_formula(const FolLit *lits, u32 n) {
  Term f = 0;
  for (u32 i = n; i-- > 0u;) {
    Term l = lits[i].sign ? fol_mk_not(lits[i].atom) : lits[i].atom;
    f = f == 0 ? l : fol_mk_or(l, f);
  }
  return f;
}

// ! [Y..] : body, for the variables Y.. of body that name lacks.
static Term fol_ts_close(Term body, Term name) {
  u32 n = fol_collect_vars(body);
  for (u32 i = n; i-- > 0u;) {
    u8 given = 0u;
    for (u32 j = 0u; j < term_ctr_n(name) && !given; j++) {
      given = term_ext(term_ctr_at(name, j)) == term_ext(g_fol_ts_vars[i]);
    }
    if (!given) {
      body = fol_mk_all(g_fol_ts_vars[i], body);
    }
  }
  return body;
}

// Keeps name(X..) <=> ! [Y..] : body for the proof.
static void fol_ts_define(Term name, Term body) {
  if (g_fol_ts_out) {
    return;
  }
  u32 k = term_ext(name) - FOL_LAB_TSEITIN_BASE;
  FOL_RESERVE(g_fol_ts_def, g_fol_ts_def_cap, k);
  g_fol_ts_def[k] = fol_mk_iff(name, fol_ts_close(body, name));
}

// === naming nested equivalences ======================================
//
// The NNF of p <-> q holds p and q twice, once per polarity, so n nested
// equivalences grow as 2^n (SYN007+1.014 nests 27).  When the NNF of f
// would hold more than `cap` atoms, fol_name_iff replaces each operand of
// an equivalence that is no literal and would hold more than 4 atoms by a
// fresh Tseitin atom d(X..) over the operand's free variables, inner
// operands first, and hands back the definitions ![X..] : (d(X..) <-> G)
// apart (innermost first).  f with the names, and the definitions, is
// satisfiable exactly when f is, and its NNF is linear in f.
typedef struct { Term t; u32 pos, neg; } FolNmVal;
typedef struct { Term t; u8 exit; } FolNmTask;
static FolNmTask *g_nm_task = NULL;
static u32        g_nm_task_cap = 0u;
static FolNmTask *g_nm_fv = NULL;       // fol_nm_free_vars' own stack
static u32        g_nm_fv_cap = 0u;
static FolNmVal  *g_nm_val = NULL;
static u32        g_nm_val_cap = 0u;
static Term      *g_nm_defs = NULL;
static u32        g_nm_defs_cap = 0u;
static u32       *g_nm_bound = NULL;    // per variable id: enclosing binders
static u32       *g_nm_seen = NULL;     // per variable id: epoch of the last collection
static u32        g_nm_var_cap = 0u;
static u32        g_nm_epoch = 0u;
static Term      *g_nm_vars = NULL;
static u32        g_nm_vars_cap = 0u;

static u32 fol_nm_add(u32 a, u32 b) {
  return (a > 0xFFFFFFFFu - b) ? 0xFFFFFFFFu : a + b;
}

static u8 fol_nm_connective(Term t) {
  if (term_tag(t) != TAG_CTR) {
    return 0u;
  }
  switch (term_ext(t)) {
    case FOL_LAB_NOT:
    case FOL_LAB_AND:
    case FOL_LAB_OR:
    case FOL_LAB_IMP:
    case FOL_LAB_IFF:
    case FOL_LAB_ALL:
    case FOL_LAB_EX:
      return 1u;
    default:
      return 0u;
  }
}

static u8 fol_nm_literal(Term t) {
  if (term_tag(t) == TAG_CTR && term_ext(t) == FOL_LAB_NOT) {
    t = term_ctr_at(t, 0u);
  }
  return !fol_nm_connective(t);
}

static void fol_nm_var_fit(u32 id) {
  if (id < g_nm_var_cap) {
    return;
  }
  u32 old = g_nm_var_cap;
  u32 cap = old;
  g_nm_bound = fol_grow(g_nm_bound, &cap, id, sizeof *g_nm_bound);
  cap = old;
  g_nm_seen = fol_grow(g_nm_seen, &cap, id, sizeof *g_nm_seen);
  memset(g_nm_bound + old, 0, (size_t)(cap - old) * sizeof *g_nm_bound);
  memset(g_nm_seen + old, 0, (size_t)(cap - old) * sizeof *g_nm_seen);
  g_nm_var_cap = cap;
}

// Read the variables right to left, as Vampire's iterator does.
static u8 g_nm_backward = 0u;

static void fol_scopes_clear(void) {
  if (g_fol_run_map != NULL) {
    memset(g_fol_run_map, 0, (size_t)g_fol_run_map_cap * sizeof *g_fol_run_map);
  }
  if (g_nm_bound != NULL) {
    memset(g_nm_bound, 0, (size_t)g_nm_var_cap * sizeof *g_nm_bound);
  }
  g_nm_backward = 0u;
}

// Tells an equation whose sides that iterator meets the other way round.
static u8 (*g_fol_eq_turned)(Term atom) = NULL;

// The free variables of g, first-occurrence order, into g_nm_vars.
static u32 fol_nm_free_vars(Term g) {
  u32 nt = 0u, nv = 0u;
  g_nm_epoch++;
  FOL_RESERVE(g_nm_fv, g_nm_fv_cap, nt);
  g_nm_fv[nt++] = (FolNmTask){ g, 0u };
  while (nt > 0u) {
    fol_poll();
    FolNmTask k = g_nm_fv[--nt];
    if (k.exit) {
      g_nm_bound[term_ext(k.t)]--;
      continue;
    }
    Term x = k.t;
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      fol_nm_var_fit(id);
      if (g_nm_bound[id] == 0u && g_nm_seen[id] != g_nm_epoch) {
        g_nm_seen[id] = g_nm_epoch;
        FOL_RESERVE(g_nm_vars, g_nm_vars_cap, nv);
        g_nm_vars[nv++] = x;
      }
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 nk = term_ctr_n(x);
    u32 first = 0u;
    if ((term_ext(x) == FOL_LAB_ALL || term_ext(x) == FOL_LAB_EX) && nk == 2u &&
        term_tag(term_ctr_at(x, 0u)) == TAG_FVR) {
      Term v = term_ctr_at(x, 0u);
      fol_nm_var_fit(term_ext(v));
      g_nm_bound[term_ext(v)]++;
      FOL_RESERVE(g_nm_fv, g_nm_fv_cap, nt + 1u);
      g_nm_fv[nt++] = (FolNmTask){ v, 1u };
      first = 1u;
    }
    FOL_RESERVE(g_nm_fv, g_nm_fv_cap, nt + nk);
    u8 back = g_nm_backward;
    if (back && g_fol_eq_turned != NULL && fol_atom_is_eq(x)) {
      back = !g_fol_eq_turned(x);
    }
    for (u32 i = nk; i-- > first;) {
      g_nm_fv[nt++] = (FolNmTask){ term_ctr_at(x, back ? nk - 1u - i + first : i), 0u };
    }
  }
  return nv;
}

// The definition atom for g; its definition goes to g_nm_defs.
static Term fol_nm_name(Term g, u32 *ndefs) {
  u32 n = fol_nm_free_vars(g);
  Term atom = fol_fresh_aux(g_nm_vars, n);
  Term def = fol_mk_iff(atom, g);
  for (u32 i = n; i-- > 0u;) {
    def = fol_mk_all(g_nm_vars[i], def);
  }
  FOL_RESERVE(g_nm_defs, g_nm_defs_cap, *ndefs);
  g_nm_defs[(*ndefs)++] = def;
  return atom;
}

// Post-order over f: the NNF atom counts (positive, negative) of every
// node, and with `name` set the rebuilt formula with its operands named.
static FolNmVal fol_nm_walk(Term f, u8 name, u32 *ndefs) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_nm_task, g_nm_task_cap, nt);
  g_nm_task[nt++] = (FolNmTask){ f, 0u };
  while (nt > 0u) {
    fol_poll();
    FolNmTask k = g_nm_task[--nt];
    Term x = k.t;
    if (!k.exit) {
      if (!fol_nm_connective(x)) {
        FOL_RESERVE(g_nm_val, g_nm_val_cap, nv);
        g_nm_val[nv++] = (FolNmVal){ x, 1u, 1u };
        continue;
      }
      u32 nk = term_ctr_n(x);
      u32 first = (term_ext(x) == FOL_LAB_ALL || term_ext(x) == FOL_LAB_EX) ? 1u : 0u;
      FOL_RESERVE(g_nm_task, g_nm_task_cap, nt + nk + 1u);
      g_nm_task[nt++] = (FolNmTask){ x, 1u };
      for (u32 i = nk; i-- > first;) {
        g_nm_task[nt++] = (FolNmTask){ term_ctr_at(x, i), 0u };
      }
      continue;
    }
    u32 lab = term_ext(x);
    u32 nk = term_ctr_n(x);
    u32 first = (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) ? 1u : 0u;
    FolNmVal *kv = &g_nm_val[nv - (nk - first)];
    FolNmVal out = { x, 0u, 0u };
    switch (lab) {
      case FOL_LAB_NOT:
        out.pos = kv[0].neg;
        out.neg = kv[0].pos;
        break;
      case FOL_LAB_IMP:
        out.pos = fol_nm_add(kv[0].neg, kv[1].pos);
        out.neg = fol_nm_add(kv[0].pos, kv[1].neg);
        break;
      case FOL_LAB_IFF:
        for (u32 i = 0; name && i < 2u; i++) {
          if (!fol_nm_literal(kv[i].t) && fol_nm_add(kv[i].pos, kv[i].neg) > 4u) {
            kv[i] = (FolNmVal){ fol_nm_name(kv[i].t, ndefs), 1u, 1u };
          }
        }
        out.pos = fol_nm_add(fol_nm_add(kv[0].pos, kv[0].neg), fol_nm_add(kv[1].pos, kv[1].neg));
        out.neg = out.pos;
        break;
      case FOL_LAB_ALL:
      case FOL_LAB_EX:
        out.pos = kv[0].pos;
        out.neg = kv[0].neg;
        break;
      default:
        for (u32 i = 0; i < nk; i++) {
          out.pos = fol_nm_add(out.pos, kv[i].pos);
          out.neg = fol_nm_add(out.neg, kv[i].neg);
        }
        break;
    }
    if (name) {
      Term kids[2];
      u32 nkids = 0u;
      if (first) {
        kids[nkids++] = term_ctr_at(x, 0u);
      }
      for (u32 i = 0; i < nk - first && nkids < 2u; i++) {
        kids[nkids++] = kv[i].t;
      }
      u8 same = nk <= 2u;
      for (u32 i = 0; same && i < nk; i++) {
        same = kids[i] == term_ctr_at(x, i);
      }
      if (nk <= 2u && !same) {
        out.t = term_new_ctr(lab, kids, nk);
      }
    }
    nv -= nk - first;
    FOL_RESERVE(g_nm_val, g_nm_val_cap, nv);
    g_nm_val[nv++] = out;
  }
  return g_nm_val[0];
}

fn Term fol_name_iff(Term f, u32 cap, Term **defs, u32 *ndefs) {
  *ndefs = 0u;
  *defs = NULL;
  FolNmVal v = fol_nm_walk(f, 0u, ndefs);
  if (v.pos <= cap) {
    return f;
  }
  v = fol_nm_walk(f, 1u, ndefs);
  *defs = g_nm_defs;
  return v.t;
}

// === Vampire's naming (Shell/Naming.cpp) =============================
//
// On the ENNF of f (fol_ennf), every subformula counts the clauses its
// CNF would have: pos as it stands, and under an equivalence neg as its
// negation.  A literal counts 1; a conjunction sums its arguments' pos
// and multiplies their neg, a disjunction the other way round; p <-> q
// counts negl*posr + negr*posl clauses, and its negation posl*posr +
// negl*negr.  Counts stop at the threshold T = nm + 1.  Bottom-up over
// each maximal run of one junction (the n-ary formula Vampire's
// flattening makes), while the counts reach T the argument with the
// largest count is replaced by a name (Naming::apply_iter, which
// Naming::apply runs, Naming.cpp:91; the recursive apply_sub it unrolls
// reads the same but for the equivalence noted below):
//   - a conjunction that is not on top: when sum >= T and the largest
//     pos > 1 (under an equivalence also when the product of the neg
//     reaches T);
//   - a disjunction: when the product of the pos >= T and the largest pos
//     > 1 (under an equivalence also when the sum of the neg reaches T);
//   - an equivalence or exclusive or: one side or both, by the rules of
//     the IFF case below.  With one side named, apply_iter returns as its
//     pos the neg it counted before the naming (Naming.cpp:594, 611:
//     r.resSub.pos = neg), where apply_sub returns the new neg; so
//     p <-> (q & ..) can be named again by the junction above it.
// A name is a fresh Tseitin atom d(X..) over the subformula's free
// variables.  Its definition ![X..] : (d(X..) <-> G) comes back in *defs
// (innermost first), and in *kept what the clause set needs of it: the
// definition itself under an equivalence, elsewhere the half
// ![X..] : (d(X..) -> G), since every other ENNF position is positive.
// When nothing is named f comes back unchanged and *ennf is 0.

enum { FOL_VN_TOP, FOL_VN_OTHER, FOL_VN_IFF };
enum { FOL_VN_EVAL, FOL_VN_JUNCTION, FOL_VN_EQUIV, FOL_VN_QUANT };

typedef struct { Term t; u32 n; u8 op, where; } FolVnTask;
static FolVnTask *g_vn_task = NULL;
static u32        g_vn_task_cap = 0u;
static FolNmVal  *g_vn_val = NULL;
static u32        g_vn_val_cap = 0u;
static Term      *g_vn_args = NULL;
static u32        g_vn_args_cap = 0u;
static Term      *g_vn_spine = NULL;
static u32        g_vn_spine_cap = 0u;
static Term      *g_vn_defs = NULL;
static u32        g_vn_defs_cap = 0u;
static Term      *g_vn_kept = NULL;
static u32        g_vn_kept_cap = 0u;
static u32        g_vn_ndefs = 0u;
static u32        g_vn_T = 9u;
static u8         g_vn_replay = 0u;

static u32 fol_vn_min(u32 a, u32 b) {
  return a < b ? a : b;
}

static Term fol_vn_name(Term g, u8 iff) {
  g_nm_backward = g_vn_replay;   // Kernel/FormulaVarIterator.cpp
  u32 n = fol_nm_free_vars(g);
  g_nm_backward = 0u;
  Term atom = fol_fresh_aux(g_nm_vars, n);
  Term def = fol_mk_iff(atom, g);
  Term kept = iff ? def : fol_mk_imp(atom, g);
  for (u32 i = n; i-- > 0u;) {
    def = fol_mk_all(g_nm_vars[i], def);
    kept = iff ? def : fol_mk_all(g_nm_vars[i], kept);
  }
  FOL_RESERVE(g_vn_defs, g_vn_defs_cap, g_vn_ndefs);
  FOL_RESERVE(g_vn_kept, g_vn_kept_cap, g_vn_ndefs);
  g_vn_defs[g_vn_ndefs] = def;
  g_vn_kept[g_vn_ndefs] = kept;
  g_vn_ndefs++;
  return atom;
}

// The maximal run of x's junction label: its arguments, left to right,
// into g_vn_args.
static u32 fol_vn_args(Term x) {
  u32 lab = term_ext(x), ns = 0u, na = 0u;
  FOL_RESERVE(g_vn_spine, g_vn_spine_cap, ns);
  g_vn_spine[ns++] = x;
  while (ns > 0u) {
    Term y = g_vn_spine[--ns];
    if (term_tag(y) == TAG_CTR && term_ext(y) == lab && term_ctr_n(y) == 2u) {
      FOL_RESERVE(g_vn_spine, g_vn_spine_cap, ns + 2u);
      g_vn_spine[ns++] = term_ctr_at(y, 1u);
      g_vn_spine[ns++] = term_ctr_at(y, 0u);
    } else {
      FOL_RESERVE(g_vn_args, g_vn_args_cap, na);
      g_vn_args[na++] = y;
    }
  }
  return na;
}

// x's run rebuilt with arguments v[0..n), in x's own shape.
static Term fol_vn_rebuild(Term x, const FolNmVal *v, u32 n) {
  u8 same = 1u;
  u32 na = fol_vn_args(x);
  for (u32 i = 0; i < na && i < n && same; i++) {
    same = g_vn_args[i] == v[i].t;
  }
  if (same) {
    return x;
  }
  u32 lab = term_ext(x), ns = 0u, nv = 0u, ia = 0u;
  // Post-order over the run: a spine node is pushed twice, the second
  // time (tagged by a null slot before it) to join its two results.
  FOL_RESERVE(g_vn_spine, g_vn_spine_cap, ns);
  g_vn_spine[ns++] = x;
  while (ns > 0u) {
    Term y = g_vn_spine[--ns];
    if (y == 0) {
      Term spine = g_vn_spine[--ns];
      Term b = g_vn_args[--nv];
      Term a = g_vn_args[--nv];
      Term kids[2] = { a, b };
      g_vn_args[nv++] = (a == term_ctr_at(spine, 0u) && b == term_ctr_at(spine, 1u))
                          ? spine : term_new_ctr(lab, kids, 2u);
      continue;
    }
    if (term_tag(y) == TAG_CTR && term_ext(y) == lab && term_ctr_n(y) == 2u) {
      FOL_RESERVE(g_vn_spine, g_vn_spine_cap, ns + 4u);
      g_vn_spine[ns++] = y;
      g_vn_spine[ns++] = 0;
      g_vn_spine[ns++] = term_ctr_at(y, 1u);
      g_vn_spine[ns++] = term_ctr_at(y, 0u);
    } else {
      FOL_RESERVE(g_vn_args, g_vn_args_cap, nv);
      g_vn_args[nv++] = v[ia++].t;
    }
  }
  return g_vn_args[0];
}

// Naming::apply_iter's AND and OR cases over the run's arguments v[0..n).
static FolNmVal fol_vn_junction(Term x, FolNmVal *v, u32 n, u8 where) {
  u8 is_and = term_ext(x) == FOL_LAB_AND;
  u32 T = g_vn_T;
  FolNmVal out = { 0, 0u, 0u };
  for (;;) {
    fol_poll();
    u32 sum = 0u, prod = 1u, max_pos = 0u, max_neg = 0u, i_pos = 0u, i_neg = 0u;
    for (u32 i = 0; i < n; i++) {
      u32 c = v[i].pos;
      if (is_and) {
        sum = fol_vn_min(T, sum + c);
      } else {
        prod = fol_vn_min(T, prod * c);
      }
      if (c > max_pos) {
        max_pos = c;
        i_pos = i;
      }
      if (where == FOL_VN_IFF) {
        u32 d = v[i].neg;
        if (is_and) {
          prod = fol_vn_min(T, prod * d);
        } else {
          sum = fol_vn_min(T, sum + d);
        }
        if (d > max_neg) {
          max_neg = d;
          i_neg = i;
        }
      }
    }
    // The count that grows as the junction distributes, and the other.
    u32 grow = is_and ? sum : prod;
    u32 other = is_and ? prod : sum;
    u8 split = 0u;
    u8 open = is_and ? (where != FOL_VN_IFF || prod > 1u)
                     : (max_pos > 0u && (where != FOL_VN_IFF || prod > 1u));
    if (open) {
      if ((!is_and || where != FOL_VN_TOP) && max_pos > 1u && grow >= T) {
        split |= 1u;
      }
      if (where == FOL_VN_IFF && other >= T && max_neg > 1u) {
        split |= 2u;
      }
    }
    if (split == 0u || g_fol_ts_out) {
      out.t = fol_vn_rebuild(x, v, n);
      out.pos = grow;
      out.neg = other;
      return out;
    }
    u32 m = (split == 1u || (split == 3u && grow > other) || max_neg == 1u) ? i_pos : i_neg;
    v[m].t = fol_vn_name(v[m].t, where == FOL_VN_IFF);
    v[m].pos = 1u;
    v[m].neg = 1u;
  }
}

// Naming::apply_iter's IFF and XOR cases; v[0], v[1] count the two sides
// as they stand.
static FolNmVal fol_vn_equiv(Term x, FolNmVal *v, u8 where) {
  u8 xor = term_ext(x) == FOL_LAB_NOT;
  Term e = xor ? term_ctr_at(x, 0u) : x;
  u32 T = g_vn_T;
  // An exclusive or reads each side's counts the other way round.
  u32 posl = xor ? v[0].neg : v[0].pos, negl = xor ? v[0].pos : v[0].neg;
  u32 posr = xor ? v[1].neg : v[1].pos, negr = xor ? v[1].pos : v[1].neg;
  Term l = v[0].t, r = v[1].t;
  FolNmVal out = { 0, 0u, 0u };
  u8 done = 0u, left = 0u;
  if (where == FOL_VN_TOP && ((posl == 1u && posr == 1u) || (negl == 1u && negr == 1u))) {
    out.pos = fol_vn_min(T, posl > posr ? posl : posr);
    out.neg = out.pos;
    done = 1u;
  } else {
    out.pos = fol_vn_min(negl * posr + negr * posl, T);
    out.neg = fol_vn_min(posl * posr + negl * negr, T);
    if (out.pos < T) {
      if (where != FOL_VN_IFF || out.neg < T) {
        done = 1u;
      } else {
        left = posl * posr > negl * negr ? (posl >= posr) : (negl >= negr);
      }
    } else {
      left = negl * posr > negr * posl ? (negl >= posr) : (posl >= negr);
      if (left ? (posr + negr >= T) : (posl + negl >= T)) {
        l = fol_vn_name(l, 1u);
        r = fol_vn_name(r, 1u);
        out.pos = out.neg = 2u;
        done = 1u;
      }
    }
    if (!done) {
      u32 neg0 = out.neg;
      if (left) {
        l = fol_vn_name(l, 1u);
        out.neg = fol_vn_min(posr + negr, T);
      } else {
        r = fol_vn_name(r, 1u);
        out.neg = fol_vn_min(posl + negl, T);
      }
      out.pos = g_vn_replay ? neg0 : out.neg;
    }
  }
  if (l == term_ctr_at(e, 0u) && r == term_ctr_at(e, 1u)) {
    out.t = x;
  } else {
    Term ne = fol_mk_iff(l, r);
    out.t = xor ? fol_mk_not(ne) : ne;
  }
  return out;
}

static void fol_vn_push(u32 *nt, Term t, u32 n, u8 op, u8 where) {
  FOL_RESERVE(g_vn_task, g_vn_task_cap, *nt);
  g_vn_task[(*nt)++] = (FolVnTask){ t, n, op, where };
}

fn Term fol_name_vampire_opts(Term f, u32 nm, Term *ennf, Term **defs, Term **kept,
                              u32 *ndefs, u8 replay) {
  *ennf = 0;
  *defs = NULL;
  *kept = NULL;
  *ndefs = 0u;
  if (nm == 0u || nm > 32767u) {
    return f;
  }
  g_vn_T = nm + 1u;
  g_vn_replay = replay;
  g_vn_ndefs = 0u;
  u64 mark = HEAP_NEXT;
  Term e = fol_ennf(replay ? fol_vampire_order(f) : f);
  u32 nt = 0u, nv = 0u;
  fol_vn_push(&nt, e, 0u, FOL_VN_EVAL, FOL_VN_TOP);
  while (nt > 0u) {
    fol_poll();
    FolVnTask k = g_vn_task[--nt];
    Term x = k.t;
    switch (k.op) {
      case FOL_VN_EVAL: {
        u32 lab = term_tag(x) == TAG_CTR ? term_ext(x) : 0u;
        if (lab == FOL_LAB_AND || lab == FOL_LAB_OR) {
          u8 wk = (lab == FOL_LAB_OR && k.where == FOL_VN_TOP) ? FOL_VN_OTHER : k.where;
          u32 na = fol_vn_args(x);
          fol_vn_push(&nt, x, na, FOL_VN_JUNCTION, k.where);
          FOL_RESERVE(g_vn_task, g_vn_task_cap, nt + na);
          for (u32 i = na; i-- > 0u;) {
            g_vn_task[nt++] = (FolVnTask){ g_vn_args[i], 0u, FOL_VN_EVAL, wk };
          }
        } else if (lab == FOL_LAB_IFF ||
                   (lab == FOL_LAB_NOT && term_tag(term_ctr_at(x, 0u)) == TAG_CTR &&
                    term_ext(term_ctr_at(x, 0u)) == FOL_LAB_IFF)) {
          Term q = lab == FOL_LAB_IFF ? x : term_ctr_at(x, 0u);
          fol_vn_push(&nt, x, 2u, FOL_VN_EQUIV, k.where);
          fol_vn_push(&nt, term_ctr_at(q, 1u), 0u, FOL_VN_EVAL, FOL_VN_IFF);
          fol_vn_push(&nt, term_ctr_at(q, 0u), 0u, FOL_VN_EVAL, FOL_VN_IFF);
        } else if (lab == FOL_LAB_ALL || lab == FOL_LAB_EX) {
          fol_vn_push(&nt, x, 1u, FOL_VN_QUANT, k.where);
          fol_vn_push(&nt, term_ctr_at(x, 1u), 0u, FOL_VN_EVAL, k.where);
        } else {
          FOL_RESERVE(g_vn_val, g_vn_val_cap, nv);
          g_vn_val[nv++] = (FolNmVal){ x, 1u, 1u };
        }
        break;
      }
      case FOL_VN_JUNCTION: {
        FolNmVal out = fol_vn_junction(x, g_vn_val + nv - k.n, k.n, k.where);
        nv -= k.n;
        g_vn_val[nv++] = out;
        break;
      }
      case FOL_VN_EQUIV: {
        FolNmVal out = fol_vn_equiv(x, g_vn_val + nv - 2u, k.where);
        nv -= 2u;
        g_vn_val[nv++] = out;
        break;
      }
      default: {
        FolNmVal b = g_vn_val[nv - 1u];
        if (b.t != term_ctr_at(x, 1u)) {
          Term kids[2] = { term_ctr_at(x, 0u), b.t };
          b.t = term_new_ctr(term_ext(x), kids, 2u);
        } else {
          b.t = x;
        }
        g_vn_val[nv - 1u] = b;
        break;
      }
    }
  }
  if (g_vn_ndefs == 0u) {
    // Nothing named: the ENNF copy is garbage no other term refers to.
    HEAP_NEXT = mark;
    return f;
  }
  *ennf = e;
  *defs = g_vn_defs;
  *kept = g_vn_kept;
  *ndefs = g_vn_ndefs;
  return g_vn_val[0].t;
}

fn Term fol_name_vampire(Term f, u32 nm, Term *ennf, Term **defs, Term **kept, u32 *ndefs) {
  return fol_name_vampire_opts(f, nm, ennf, defs, kept, ndefs, 0u);
}


// === Vampire's NewCNF naming (Shell/NewCNF.cpp) ======================
//
// NewCNF clausifies the ENNF of a formula by expanding generalized
// clauses, disjunctions of signed subformulas, breadth first: a queue of
// subformulas, each with the generalized clauses that hold it
// (NewCNF.cpp:46-138).  Taken off the queue, a subformula held by more
// than nm of them (nm > 1) is named instead (NewCNF.cpp:94): every
// occurrence becomes a fresh atom d(X..) over its free variables, and the
// subformula comes back in ~d | G when it occurred positively and in
// d | ~G when negatively (nameSubformula, NewCNF.cpp:1234-1268).
// Otherwise a conjunction or disjunction (a maximal run of one junction,
// as Vampire's flattening makes it) replaces each occurrence by all its
// arguments or by one argument per clause, by the occurrence's sign
// (NewCNF.cpp:437-467); an equivalence or exclusive or by its two sides,
// in two clauses (469-492); a run of one quantifier by its body
// (1081-1129, Skolemizing aside); $true or $false (the labels
// supplied by the opt-in replay) drops each clause it holds true and leaves
// the others without it (processConstant, 603-614).  Like Vampire's ENNF
// (Shell/NNF.cpp:183-194), a negated constant is the other constant, one
// formula for all of them (Formula::falseFormula).  A clause drops a repeated literal or
// subformula and vanishes with a complementary pair (pushLiteral,
// NewCNF.hpp:229-270): literals compare by structure, an equation either
// way round (Indexing/TermSharing.cpp shares it so), other subformulas by
// identity.
//
// fol_name_newcnf replays that expansion to find the names, then folds
// the ENNF into them: the named formula, the definitions
// ![X..] : (d(X..) <-> G), and in *kept what the clause set takes of
// each: ![X..] : (d(X..) -> G) where G occurs positively,
// ![X..] : (G -> d(X..)) where negatively, the definition where both (as
// under an equivalence).  The definitions come innermost first, so a body
// names only earlier ones (NewCNF numbers its names outermost first).
// Distributed, the named formula and the kept parts give NewCNF's clauses
// up to the order of literals and clauses and the Skolem functions:
// NewCNF lets the copies of one existential under the same bindings
// share one.

enum { FOL_NC_LIT, FOL_NC_AND, FOL_NC_OR, FOL_NC_IFF, FOL_NC_XOR, FOL_NC_ALL, FOL_NC_EX,
       FOL_NC_CONST };
#define FOL_NC_NONE 0xFFFFFFFFu
// Generalized-clause literals the replay may make in all; past it the
// replay names nothing.
#define FOL_NC_POOL_MAX (1u << 22)

typedef struct { Term f; u32 slot; u8 sign, name; } FolNcLit;
typedef struct { u32 off, n; u8 valid; } FolNcGc;
typedef struct { u32 gc, pos, next; } FolNcOcc;
typedef struct {
  Term t;
  u32  hpos;            // its entry in g_nc_hash
  u32  head, size;      // occurrences, newest first; how many in valid clauses
  u32  vars, nvars;     // the name's arguments in g_nc_vars
  Term atom;
  u8   in_map, named, pol, seen;
} FolNcSlot;
typedef struct { Term t; u8 op, pol; } FolNcTask;

static FolNcLit  *g_nc_lit = NULL;
static u32        g_nc_lit_cap = 0u, g_nc_nlit = 0u;
static FolNcGc   *g_nc_gc = NULL;
static u32        g_nc_gc_cap = 0u, g_nc_ngc = 0u;
static FolNcOcc  *g_nc_occ = NULL;
static u32        g_nc_occ_cap = 0u, g_nc_nocc = 0u;
static FolNcSlot *g_nc_slot = NULL;
static u32        g_nc_slot_cap = 0u, g_nc_nslot = 0u;
static u32       *g_nc_hash = NULL;
static u32        g_nc_hash_cap = 0u;
static u32       *g_nc_queue = NULL;
static u32        g_nc_queue_cap = 0u;
static u32       *g_nc_names = NULL;
static u32        g_nc_names_cap = 0u;
static Term      *g_nc_args = NULL;
static u32        g_nc_args_cap = 0u;
static FolNcLit  *g_nc_ext = NULL;
static u32        g_nc_ext_cap = 0u;
static Term      *g_nc_vars = NULL;
static u32        g_nc_vars_cap = 0u;
static FolNcTask *g_nc_task = NULL;
static u32        g_nc_task_cap = 0u;
static Term      *g_nc_val = NULL;
static u32        g_nc_val_cap = 0u;
static Term      *g_nc_defs = NULL;
static u32        g_nc_defs_cap = 0u;
static Term      *g_nc_kept = NULL;
static u32        g_nc_kept_cap = 0u;
static u8         g_nc_full = 0u;
// What the replay named and Skolemized, in order: a slot or a variable.
typedef struct { u32 of; u8 name; } FolNcBorn;
static FolNcBorn *g_nc_born = NULL;
static u32        g_nc_born_cap = 0u, g_nc_nborn = 0u;
// The clauses NewCNF ends with, from the last replay that ran to the end.
static u32        g_fol_nc_clauses = 0u;
static u8         g_nc_done = 0u;
// This replay's $true and $false labels and its
// negations of them.
static u32        g_nc_lt = 0xFFFFFFFFu, g_nc_lf = 0xFFFFFFFFu;
static Term       g_nc_neg[2];

static u8 fol_nc_is_const(Term t) {
  return term_tag(t) == TAG_CTR && term_ctr_n(t) == 0u &&
         (term_ext(t) == g_nc_lt || term_ext(t) == g_nc_lf);
}

// t, or for a negated constant the other constant, one term per replay.
static Term fol_nc_canon(Term t) {
  if (term_tag(t) != TAG_CTR || term_ext(t) != FOL_LAB_NOT ||
      !fol_nc_is_const(term_ctr_at(t, 0u))) {
    return t;
  }
  u8 to_true = term_ext(term_ctr_at(t, 0u)) == g_nc_lf;
  if (g_nc_neg[to_true] == 0) {
    g_nc_neg[to_true] = term_new_ctr(to_true ? g_nc_lt : g_nc_lf, NULL, 0u);
  }
  return g_nc_neg[to_true];
}

static u32 fol_nc_kind(Term t) {
  if (term_tag(t) != TAG_CTR) {
    return FOL_NC_LIT;
  }
  if (fol_nc_is_const(t)) {
    return FOL_NC_CONST;
  }
  switch (term_ext(t)) {
    case FOL_LAB_AND: return FOL_NC_AND;
    case FOL_LAB_OR:  return FOL_NC_OR;
    case FOL_LAB_IFF: return FOL_NC_IFF;
    case FOL_LAB_ALL: return FOL_NC_ALL;
    case FOL_LAB_EX:  return FOL_NC_EX;
    case FOL_LAB_NOT: {
      Term a = term_ctr_at(t, 0u);
      return (term_tag(a) == TAG_CTR && term_ext(a) == FOL_LAB_IFF) ? FOL_NC_XOR : FOL_NC_LIT;
    }
    default:          return FOL_NC_LIT;
  }
}

static u32 fol_nc_hash_of(Term t) {
  u64 x = (u64)t * 0x9E3779B97F4A7C15ull;
  return (u32)(x >> 32);
}

static void fol_nc_hash_grow(void) {
  u32 cap = g_nc_hash_cap == 0u ? 1024u : 2u * g_nc_hash_cap;
  u32 *h = (u32 *)fol_scratch_realloc(g_nc_hash, (size_t)cap * sizeof(u32));
  if (h == NULL) {
    thvm_fatal("thvm: out of memory in clausification");
  }
  memset(h, 0xFF, (size_t)cap * sizeof(u32));
  for (u32 i = 0; i < g_nc_nslot; i++) {
    u32 j = fol_nc_hash_of(g_nc_slot[i].t) & (cap - 1u);
    while (h[j] != FOL_NC_NONE) {
      j = (j + 1u) & (cap - 1u);
    }
    h[j] = i;
    g_nc_slot[i].hpos = j;
  }
  g_nc_hash = h;
  g_nc_hash_cap = cap;
}

// The slot of subformula t, made when `make` is set; FOL_NC_NONE if absent.
static u32 fol_nc_slot(Term t, u8 make) {
  if (make && 2u * (g_nc_nslot + 1u) > g_nc_hash_cap) {
    fol_nc_hash_grow();
  }
  if (g_nc_hash_cap == 0u) {
    return FOL_NC_NONE;
  }
  u32 j = fol_nc_hash_of(t) & (g_nc_hash_cap - 1u);
  while (g_nc_hash[j] != FOL_NC_NONE) {
    if (g_nc_slot[g_nc_hash[j]].t == t) {
      return g_nc_hash[j];
    }
    j = (j + 1u) & (g_nc_hash_cap - 1u);
  }
  if (!make) {
    return FOL_NC_NONE;
  }
  FOL_RESERVE(g_nc_slot, g_nc_slot_cap, g_nc_nslot);
  g_nc_slot[g_nc_nslot] = (FolNcSlot){ .t = t, .hpos = j, .head = FOL_NC_NONE };
  g_nc_hash[j] = g_nc_nslot;
  return g_nc_nslot++;
}

static void fol_nc_queue(u32 s, u32 *qn) {
  g_nc_slot[s].in_map = 1u;
  g_nc_slot[s].head = FOL_NC_NONE;
  g_nc_slot[s].size = 0u;
  FOL_RESERVE(g_nc_queue, g_nc_queue_cap, *qn);
  g_nc_queue[(*qn)++] = s;
}

// enqueue (NewCNF.hpp:595-618) with no occurrences: a literal is not
// queued, a subformula already queued keeps its place.
static void fol_nc_enqueue(Term t, u32 *qn) {
  t = fol_nc_canon(t);
  if (fol_nc_kind(t) == FOL_NC_LIT) {
    return;
  }
  u32 s = fol_nc_slot(t, 1u);
  if (!g_nc_slot[s].in_map) {
    fol_nc_queue(s, qn);
  }
}

// The generalized literal of subformula t under sign: a literal by its
// atom (a negated one with the sign flipped), else t's slot.
static FolNcLit fol_nc_genlit(Term t, u8 sign) {
  t = fol_nc_canon(t);
  if (fol_nc_kind(t) == FOL_NC_LIT) {
    if (term_tag(t) == TAG_CTR && term_ext(t) == FOL_LAB_NOT) {
      return (FolNcLit){ term_ctr_at(t, 0u), FOL_NC_NONE, (u8)(sign ^ 1u), 0u };
    }
    return (FolNcLit){ t, FOL_NC_NONE, sign, 0u };
  }
  return (FolNcLit){ t, fol_nc_slot(t, 1u), sign, 0u };
}

static u8 fol_nc_atom_eq(Term a, Term b) {
  if (kbo_eq(a, b)) {
    return 1u;
  }
  return term_tag(a) == TAG_CTR && term_tag(b) == TAG_CTR && term_ext(a) == term_ext(b) &&
         term_ctr_n(a) == 2u && term_ctr_n(b) == 2u && fol_atom_is_eq(a) &&
         kbo_eq(term_ctr_at(a, 0u), term_ctr_at(b, 1u)) &&
         kbo_eq(term_ctr_at(a, 1u), term_ctr_at(b, 0u));
}

// pushLiteral onto the clause under construction at g_nc_lit[off..]:
// 0 when it makes the clause a tautology.
static u8 fol_nc_push(u32 off, FolNcLit gl) {
  for (u32 i = off; i < g_nc_nlit; i++) {
    FolNcLit o = g_nc_lit[i];
    u8 same = (gl.slot == FOL_NC_NONE)
                ? (o.slot == FOL_NC_NONE && fol_nc_atom_eq(o.f, gl.f))
                : (o.slot == gl.slot && o.name == gl.name);
    if (same) {
      return o.sign == gl.sign;
    }
  }
  if (g_nc_nlit >= FOL_NC_POOL_MAX) {
    g_nc_full = 1u;
    return 1u;
  }
  FOL_RESERVE(g_nc_lit, g_nc_lit_cap, g_nc_nlit);
  g_nc_lit[g_nc_nlit++] = gl;
  return 1u;
}

static void fol_nc_add_occ(u32 s, u32 gc, u32 pos) {
  FOL_RESERVE(g_nc_occ, g_nc_occ_cap, g_nc_nocc);
  g_nc_occ[g_nc_nocc] = (FolNcOcc){ gc, pos, g_nc_slot[s].head };
  g_nc_slot[s].head = g_nc_nocc++;
  g_nc_slot[s].size++;
}

// The clause built at g_nc_lit[off..] joins the set, its queued
// subformulas noting the occurrences; a tautology is dropped.
static void fol_nc_finish(u32 off, u8 valid) {
  if (!valid || g_nc_full) {
    g_nc_nlit = off;
    return;
  }
  FOL_RESERVE(g_nc_gc, g_nc_gc_cap, g_nc_ngc);
  u32 gc = g_nc_ngc++;
  g_nc_gc[gc] = (FolNcGc){ off, g_nc_nlit - off, 1u };
  for (u32 i = off; i < g_nc_nlit; i++) {
    FolNcLit l = g_nc_lit[i];
    if (l.slot != FOL_NC_NONE && !l.name && g_nc_slot[l.slot].in_map) {
      fol_nc_add_occ(l.slot, gc, i - off);
    }
  }
}

// introduceGenClause over the literals gl[0..n).
static void fol_nc_introduce(const FolNcLit *gl, u32 n) {
  u32 off = g_nc_nlit;
  u8 valid = 1u;
  for (u32 i = 0; i < n && valid; i++) {
    valid = fol_nc_push(off, gl[i]);
  }
  fol_nc_finish(off, valid);
}

// introduceExtendedGenClause: clause gc with the literal at pos replaced
// by gl[0..n).
static void fol_nc_extend(u32 gc, u32 pos, const FolNcLit *gl, u32 n) {
  u32 off = g_nc_nlit;
  u8 valid = 1u;
  u32 goff = g_nc_gc[gc].off, gn = g_nc_gc[gc].n;
  for (u32 i = 0; i < gn && valid; i++) {
    if (i == pos) {
      for (u32 k = 0; k < n && valid; k++) {
        valid = fol_nc_push(off, gl[k]);
      }
    } else {
      valid = fol_nc_push(off, g_nc_lit[goff + i]);
    }
  }
  fol_nc_finish(off, valid);
}

// pop (NewCNF.hpp:534-553): the clause leaves the set, and every queued
// subformula in it loses the occurrence.
static void fol_nc_pop(u32 gc) {
  g_nc_gc[gc].valid = 0u;
  u32 off = g_nc_gc[gc].off, n = g_nc_gc[gc].n;
  for (u32 i = 0; i < n; i++) {
    FolNcLit l = g_nc_lit[off + i];
    if (l.slot != FOL_NC_NONE && !l.name && g_nc_slot[l.slot].in_map) {
      g_nc_slot[l.slot].size--;
    }
  }
}

// The arguments of a junction run, left to right, into g_nc_args.
static u32 fol_nc_run_args(Term x) {
  u32 lab = term_ext(x), na = 0u, ns = 0u;
  FOL_RESERVE(g_vn_spine, g_vn_spine_cap, ns);
  g_vn_spine[ns++] = x;
  while (ns > 0u) {
    Term y = g_vn_spine[--ns];
    if (term_tag(y) == TAG_CTR && term_ext(y) == lab && term_ctr_n(y) == 2u) {
      FOL_RESERVE(g_vn_spine, g_vn_spine_cap, ns + 2u);
      g_vn_spine[ns++] = term_ctr_at(y, 1u);
      g_vn_spine[ns++] = term_ctr_at(y, 0u);
    } else {
      FOL_RESERVE(g_nc_args, g_nc_args_cap, na);
      g_nc_args[na++] = y;
    }
  }
  return na;
}

// The body under a run of one quantifier.
static Term fol_nc_body(Term x) {
  u32 lab = term_ext(x);
  while (term_tag(x) == TAG_CTR && term_ext(x) == lab && term_ctr_n(x) == 2u) {
    x = term_ctr_at(x, 1u);
  }
  return x;
}

static void fol_nc_bear(u32 of, u8 name) {
  FOL_RESERVE(g_nc_born, g_nc_born_cap, g_nc_nborn);
  g_nc_born[g_nc_nborn++] = (FolNcBorn){ of, name };
}

// The sign of occurrence o, or 2 when its clause has left the set.
static u8 fol_nc_occ_sign(u32 o) {
  FolNcOcc occ = g_nc_occ[o];
  if (!g_nc_gc[occ.gc].valid) {
    return 2u;
  }
  return g_nc_lit[g_nc_gc[occ.gc].off + occ.pos].sign;
}

// One subformula off the queue, with its occurrence list `head`
// (process, NewCNF.cpp:437-492 and 1081-1129).
static void fol_nc_process(u32 s, u32 head, u32 *qn) {
  Term g = g_nc_slot[s].t;
  u32 kind = fol_nc_kind(g);
  switch (kind) {
    case FOL_NC_AND:
    case FOL_NC_OR: {
      u32 na = fol_nc_run_args(g);
      for (u32 i = 0; i < na; i++) {
        fol_nc_enqueue(g_nc_args[i], qn);
      }
      u8 fsign = kind == FOL_NC_OR ? 0u : 1u;
      for (u32 o = head; o != FOL_NC_NONE && !g_nc_full; o = g_nc_occ[o].next) {
        u8 sign = fol_nc_occ_sign(o);
        if (sign == 2u) {
          continue;
        }
        FolNcOcc occ = g_nc_occ[o];
        fol_nc_pop(occ.gc);
        FOL_RESERVE(g_nc_ext, g_nc_ext_cap, na);
        for (u32 i = 0; i < na; i++) {   // pushed onto a list, so the last argument first
          g_nc_ext[i] = fol_nc_genlit(g_nc_args[na - 1u - i], sign);
        }
        if (sign == fsign) {
          fol_nc_extend(occ.gc, occ.pos, g_nc_ext, na);
        } else {
          for (u32 i = 0; i < na; i++) {
            fol_nc_extend(occ.gc, occ.pos, g_nc_ext + i, 1u);
          }
        }
      }
      break;
    }
    case FOL_NC_IFF:
    case FOL_NC_XOR: {
      Term e = kind == FOL_NC_XOR ? term_ctr_at(g, 0u) : g;
      Term l = term_ctr_at(e, 0u), r = term_ctr_at(e, 1u);
      fol_nc_enqueue(l, qn);
      fol_nc_enqueue(r, qn);
      u8 fsign = kind == FOL_NC_IFF ? 0u : 1u;
      for (u32 o = head; o != FOL_NC_NONE && !g_nc_full; o = g_nc_occ[o].next) {
        u8 sign = fol_nc_occ_sign(o);
        if (sign == 2u) {
          continue;
        }
        FolNcOcc occ = g_nc_occ[o];
        fol_nc_pop(occ.gc);
        for (u32 ls = 1u; ls <= 1u; ls--) {
          u8 rs = fsign == sign ? (u8)(ls ^ 1u) : (u8)ls;
          FolNcLit two[2] = { fol_nc_genlit(l, (u8)ls), fol_nc_genlit(r, rs) };
          fol_nc_extend(occ.gc, occ.pos, two, 2u);
        }
      }
      break;
    }
    case FOL_NC_ALL:
    case FOL_NC_EX: {
      // The body takes over the occurrences in place.
      Term body = fol_nc_canon(fol_nc_body(g));
      u32 b = FOL_NC_NONE;
      if (fol_nc_kind(body) != FOL_NC_LIT) {
        b = fol_nc_slot(body, 1u);
        if (!g_nc_slot[b].in_map) {
          fol_nc_queue(b, qn);
        }
      }
      u32 last = FOL_NC_NONE, size = 0u;
      u8  skolem = 0u;
      for (u32 o = head; o != FOL_NC_NONE; o = g_nc_occ[o].next) {
        u8 sign = fol_nc_occ_sign(o);
        if (sign == 2u) {
          continue;
        }
        FolNcOcc occ = g_nc_occ[o];
        g_nc_lit[g_nc_gc[occ.gc].off + occ.pos] = fol_nc_genlit(body, sign);
        skolem |= (u8)((sign == 0u) == (kind == FOL_NC_EX));
        last = o;
        size++;
      }
      if (b != FOL_NC_NONE && last != FOL_NC_NONE) {
        g_nc_occ[last].next = g_nc_slot[b].head;
        g_nc_slot[b].head = head;
        g_nc_slot[b].size += size;
      }
      for (Term x = g; skolem && x != fol_nc_body(g); x = term_ctr_at(x, 1u)) {
        fol_nc_bear(term_ext(term_ctr_at(x, 0u)), 0u);
      }
      break;
    }
    case FOL_NC_CONST: {
      u8 is_true = term_ext(g) == g_nc_lt;
      for (u32 o = head; o != FOL_NC_NONE && !g_nc_full; o = g_nc_occ[o].next) {
        u8 sign = fol_nc_occ_sign(o);
        if (sign == 2u) {
          continue;
        }
        FolNcOcc occ = g_nc_occ[o];
        fol_nc_pop(occ.gc);
        if (is_true != (sign == 0u)) {
          fol_nc_extend(occ.gc, occ.pos, NULL, 0u);
        }
      }
      break;
    }
    default:
      break;
  }
}

// nameSubformula: the occurrences take the name, the subformula comes
// back under it in the polarities it occurred in.
static void fol_nc_name(u32 s, u32 head, u32 *qn) {
  u8 pol = 0u;
  for (u32 o = head; o != FOL_NC_NONE; o = g_nc_occ[o].next) {
    u8 sign = fol_nc_occ_sign(o);
    if (sign == 2u) {
      continue;
    }
    pol |= sign ? 2u : 1u;
    FolNcOcc occ = g_nc_occ[o];
    g_nc_lit[g_nc_gc[occ.gc].off + occ.pos].name = 1u;
  }
  g_nc_slot[s].named = 1u;
  g_nc_slot[s].pol = pol;
  fol_nc_bear(s, 1u);
  Term g = g_nc_slot[s].t;
  fol_nc_enqueue(g, qn);
  for (u32 sign = 1u; sign <= 1u; sign--) {
    if (pol & (sign ? 2u : 1u)) {
      FolNcLit two[2] = { { g, s, (u8)(sign ^ 1u), 1u }, { g, s, (u8)sign, 0u } };
      fol_nc_introduce(two, 2u);
    }
  }
}

// x with its named subformulas (x itself too unless skip_root) replaced
// by their atoms.
enum { FOL_NC_EVAL, FOL_NC_MK };
static Term fol_nc_fold(Term x, u8 skip_root) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_nc_task, g_nc_task_cap, nt);
  g_nc_task[nt++] = (FolNcTask){ x, FOL_NC_EVAL, 0u };
  u8 root = skip_root;
  while (nt > 0u) {
    fol_poll();
    FolNcTask k = g_nc_task[--nt];
    Term y = k.t;
    if (k.op == FOL_NC_MK) {
      u32 n = term_ctr_n(y);
      u32 first = (term_ext(y) == FOL_LAB_ALL || term_ext(y) == FOL_LAB_EX) ? 1u : 0u;
      Term kids[2];
      u8 same = 1u;
      for (u32 i = n; i-- > first;) {
        kids[i] = g_nc_val[--nv];
        same &= (u8)(kids[i] == term_ctr_at(y, i));
      }
      if (first) {
        kids[0] = term_ctr_at(y, 0u);
      }
      FOL_RESERVE(g_nc_val, g_nc_val_cap, nv);
      g_nc_val[nv++] = same ? y : term_new_ctr(term_ext(y), kids, n);
      continue;
    }
    if (!root) {
      u32 s = fol_nc_slot(y, 0u);
      if (s != FOL_NC_NONE && g_nc_slot[s].named) {
        FOL_RESERVE(g_nc_val, g_nc_val_cap, nv);
        g_nc_val[nv++] = g_nc_slot[s].atom;
        continue;
      }
    }
    root = 0u;
    if (!fol_nm_connective(y) || term_ctr_n(y) > 2u) {
      FOL_RESERVE(g_nc_val, g_nc_val_cap, nv);
      g_nc_val[nv++] = y;
      continue;
    }
    u32 n = term_ctr_n(y);
    u32 first = (term_ext(y) == FOL_LAB_ALL || term_ext(y) == FOL_LAB_EX) ? 1u : 0u;
    FOL_RESERVE(g_nc_task, g_nc_task_cap, nt + n + 1u);
    g_nc_task[nt++] = (FolNcTask){ y, FOL_NC_MK, 0u };
    for (u32 i = n; i-- > first;) {
      g_nc_task[nt++] = (FolNcTask){ term_ctr_at(y, i), FOL_NC_EVAL, 0u };
    }
  }
  return g_nc_val[0];
}

// The names' atoms, innermost first (post-order over e), each named
// subformula's polarities in e joined into its pol; their order goes to
// g_nc_names and the count comes back.
static u32 fol_nc_alloc_names(Term e) {
  u32 nt = 0u, nn = 0u, nvars = 0u;
  FOL_RESERVE(g_nc_task, g_nc_task_cap, nt);
  g_nc_task[nt++] = (FolNcTask){ e, FOL_NC_EVAL, 1u };
  while (nt > 0u && !g_fol_ts_out) {
    fol_poll();
    FolNcTask k = g_nc_task[--nt];
    Term y = k.t;
    u32 s = fol_nc_slot(y, 0u);
    if (k.op == FOL_NC_MK) {
      g_nm_backward = g_nc_lt != UINT32_MAX;   // the replay
      u32 n = fol_nm_free_vars(y);
      g_nm_backward = 0u;
      FOL_RESERVE(g_nc_vars, g_nc_vars_cap, nvars + n);
      for (u32 i = 0; i < n; i++) {
        g_nc_vars[nvars + i] = g_nm_vars[i];
      }
      g_nc_slot[s].vars = nvars;
      g_nc_slot[s].nvars = n;
      g_nc_slot[s].atom = fol_fresh_aux(g_nm_vars, n);
      nvars += n;
      FOL_RESERVE(g_nc_names, g_nc_names_cap, nn);
      g_nc_names[nn++] = s;
      continue;
    }
    u8 pol = k.pol;
    if (s != FOL_NC_NONE && g_nc_slot[s].named) {
      FolNcSlot *sl = &g_nc_slot[s];
      if (sl->seen && (k.pol & ~sl->pol) == 0u) {
        continue;
      }
      sl->pol |= k.pol;
      if (!sl->seen) {
        sl->seen = 1u;
        FOL_RESERVE(g_nc_task, g_nc_task_cap, nt);
        g_nc_task[nt++] = (FolNcTask){ y, FOL_NC_MK, 0u };
      }
      pol = sl->pol;
    }
    if (!fol_nm_connective(y)) {
      continue;
    }
    u32 n = term_ctr_n(y);
    u32 first = (term_ext(y) == FOL_LAB_ALL || term_ext(y) == FOL_LAB_EX) ? 1u : 0u;
    if (term_ext(y) == FOL_LAB_IFF) {
      pol = 3u;
    }
    FOL_RESERVE(g_nc_task, g_nc_task_cap, nt + n);
    for (u32 i = n; i-- > first;) {
      g_nc_task[nt++] = (FolNcTask){ term_ctr_at(y, i), FOL_NC_EVAL, pol };
    }
  }
  return nn;
}

fn Term fol_name_newcnf_opts(Term f, u32 nm, Term *ennf, Term **defs, Term **kept,
                             u32 *ndefs, u8 replay, u32 lt, u32 lf) {
  *ennf = 0;
  *defs = NULL;
  *kept = NULL;
  *ndefs = 0u;
  g_fol_nc_clauses = 0u;
  g_nc_done = 0u;
  if (nm <= 1u && !replay) {
    return f;
  }
  u64 mark = HEAP_NEXT;
  Term e = fol_ennf(replay ? fol_vampire_order(f) : f);
  g_nc_lt = replay ? lt : UINT32_MAX;
  g_nc_lf = replay ? lf : UINT32_MAX;
  for (u32 i = 0; i < g_nc_nslot; i++) {
    g_nc_hash[g_nc_slot[i].hpos] = FOL_NC_NONE;
  }
  g_nc_nlit = g_nc_ngc = g_nc_nocc = g_nc_nslot = g_nc_nborn = 0u;
  g_nc_full = 0u;
  g_nc_neg[0] = g_nc_neg[1] = 0;
  u32 qn = 0u, qh = 0u, nnamed = 0u;
  fol_nc_enqueue(e, &qn);
  FolNcLit top = fol_nc_genlit(e, 0u);
  fol_nc_introduce(&top, 1u);
  while (qh < qn && !g_nc_full) {
    fol_poll();
    u32 s = g_nc_queue[qh++];
    u32 head = g_nc_slot[s].head, size = g_nc_slot[s].size;
    g_nc_slot[s].head = FOL_NC_NONE;
    g_nc_slot[s].size = 0u;
    g_nc_slot[s].in_map = 0u;
    if (nm > 1u && size > nm) {
      fol_nc_name(s, head, &qn);
      nnamed++;
    } else {
      fol_nc_process(s, head, &qn);
    }
  }
  if (g_nc_full) {
    HEAP_NEXT = mark;
    return f;
  }
  for (u32 i = 0; i < g_nc_ngc; i++) {
    g_fol_nc_clauses += g_nc_gc[i].valid;
  }
  g_nc_done = nnamed == 0u;
  if (nnamed == 0u) {
    HEAP_NEXT = mark;
    return f;
  }
  u32 nn = fol_nc_alloc_names(e);
  if (g_fol_ts_out) {
    return f;
  }
  FOL_RESERVE(g_nc_defs, g_nc_defs_cap, nn);
  FOL_RESERVE(g_nc_kept, g_nc_kept_cap, nn);
  for (u32 k = 0; k < nn; k++) {
    u32 s = g_nc_names[k];
    Term body = fol_nc_fold(g_nc_slot[s].t, 1u);
    const FolNcSlot *sl = &g_nc_slot[s];
    Term def = fol_mk_iff(sl->atom, body);
    Term kp = sl->pol == 3u ? def : sl->pol == 1u ? fol_mk_imp(sl->atom, body)
                                                  : fol_mk_imp(body, sl->atom);
    for (u32 i = sl->nvars; i-- > 0u;) {
      Term v = g_nc_vars[sl->vars + i];
      def = fol_mk_all(v, def);
      kp = sl->pol == 3u ? def : fol_mk_all(v, kp);
    }
    g_nc_defs[k] = def;
    g_nc_kept[k] = kp;
  }
  *ennf = e;
  *defs = g_nc_defs;
  *kept = g_nc_kept;
  *ndefs = nn;
  g_nc_done = 1u;
  return fol_nc_fold(e, 0u);
}

// The clauses the last replay ended with, before Skolemization, in the order
// of Vampire's unit list: the oldest first, the literals of each turned round
// (toClauses, NewCNF.cpp; newCnf, Shell/Preprocess.cpp).  NULL when it did not
// run to its end or a clause is too wide.  The caller frees them.
fn FolClause **fol_newcnf_clauses(u32 *n) {
  *n = 0u;
  if (!g_nc_done) {
    return NULL;
  }
  FolClause **out = (FolClause **)malloc(sizeof(FolClause *) * ((size_t)g_fol_nc_clauses + 1u));
  for (u32 i = 0u; out != NULL && i < g_nc_ngc; i++) {
    FolNcGc gc = g_nc_gc[i];
    if (!gc.valid) {
      continue;
    }
    FolClause *c = gc.n <= g_fol_lit_limit ? fol_clause_new(gc.n) : NULL;
    if (c == NULL) {
      while (*n > 0u) {
        fol_clause_free(out[--*n]);
      }
      free(out);
      return NULL;
    }
    for (u32 j = 0u; j < gc.n; j++) {
      FolNcLit l = g_nc_lit[gc.off + j];
      c->lits[gc.n - 1u - j] = (FolLit){ .atom = l.name ? g_nc_slot[l.slot].atom : l.f, .sign = l.sign };
    }
    out[(*n)++] = c;
  }
  return out;
}

fn Term fol_name_newcnf(Term f, u32 nm, Term *ennf, Term **defs, Term **kept, u32 *ndefs) {
  return fol_name_newcnf_opts(f, nm, ennf, defs, kept, ndefs, 0u, 0u, 0u);
}


// Append a clause from a literal list (literals are copied).
static void fol_tseitin_emit(FolClause ***out, u32 *n, u32 *cap,
                             const FolLit *lits, u32 nl) {
  FolClause *c = fol_clause_new(nl);
  if (c == NULL) return;
  for (u32 i = 0; i < nl; i++) c->lits[i] = lits[i];
  if (*n >= *cap) {
    u32 ncap = (*cap == 0u) ? 8u : (*cap) * 2u;
    FolClause **grow = (FolClause **)realloc(*out, (size_t)ncap * sizeof(FolClause *));
    if (grow == NULL) { fol_clause_free(c); return; }
    *out = grow;
    *cap = ncap;
  }
  (*out)[*n] = c;
  *n += 1u;
}

// Decompose `f` into a "name" literal that's equisatisfiable with f.
// For an atom or ¬-atom, the literal IS the name (no aux needed).
// For a compound (∧ or ∨), introduce an auxiliary atom, emit the
// encoding clauses for aux <-> f, and return aux as the name.  The
// compounds are named in post-order (left subformula, right
// subformula, then the node), over an explicit stack.
typedef struct { Term f; u8 name; } FolTsTask;
static FolTsTask *g_ts_task = NULL;
static u32        g_ts_task_cap = 0u;
static FolLit    *g_ts_val = NULL;
static u32        g_ts_val_cap = 0u;

static FolLit fol_tseitin_name(Term f, FolLit name_b, FolLit name_c,
                               FolClause ***out, u32 *n, u32 *cap);

static FolLit fol_tseitin_rec(Term f, FolClause ***out, u32 *n, u32 *cap) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_ts_task, g_ts_task_cap, nt);
  g_ts_task[nt++] = (FolTsTask){ f, 0u };
  while (nt > 0u) {
    fol_poll();
    FolTsTask k = g_ts_task[--nt];
    Term g = k.f;
    FolLit r;
    if (k.name) {
      FolLit name_c = g_ts_val[--nv];
      FolLit name_b = g_ts_val[--nv];
      r = fol_tseitin_name(g, name_b, name_c, out, n, cap);
    } else if (term_tag(g) == TAG_CTR && term_ext(g) == FOL_LAB_NOT) {
      // ~atom case.
      r = (FolLit){ .atom = term_ctr_at(g, 0u), .sign = 1u };
    } else if (term_tag(g) != TAG_CTR || !fol_is_connective(term_ext(g))) {
      // Pure atom (any non-connective CTR or FVR).
      r = (FolLit){ .atom = g, .sign = 0u };
    } else {
      FOL_RESERVE(g_ts_task, g_ts_task_cap, nt + 2u);
      g_ts_task[nt++] = (FolTsTask){ g, 1u };
      g_ts_task[nt++] = (FolTsTask){ term_ctr_at(g, 1u), 0u };
      g_ts_task[nt++] = (FolTsTask){ term_ctr_at(g, 0u), 0u };
      continue;
    }
    FOL_RESERVE(g_ts_val, g_ts_val_cap, nv);
    g_ts_val[nv++] = r;
  }
  return g_ts_val[0];
}

// Name the compound `f` whose children are named `name_b`, `name_c`.
static FolLit fol_tseitin_name(Term f, FolLit name_b, FolLit name_c,
                               FolClause ***out, u32 *n, u32 *cap) {
  u32 lab = term_ext(f);
  u32 n_vars = fol_collect_vars(f);
  Term aux = fol_fresh_aux(g_fol_ts_vars, n_vars);
  if (g_fol_ts_keep) {
    fol_ts_define(aux, f);
  }

  FolLit neg_aux = { .atom = aux, .sign = 1u };
  FolLit pos_aux = { .atom = aux, .sign = 0u };
  FolLit neg_b   = { .atom = name_b.atom, .sign = (u8)(name_b.sign ^ 1u) };
  FolLit neg_c   = { .atom = name_c.atom, .sign = (u8)(name_c.sign ^ 1u) };

  if (lab == FOL_LAB_AND) {
    // aux ↔ B ∧ C
    //   ¬aux ∨ B            ¬aux ∨ C            ¬B ∨ ¬C ∨ aux
    FolLit c1[2] = { neg_aux, name_b };
    FolLit c2[2] = { neg_aux, name_c };
    FolLit c3[3] = { neg_b,  neg_c, pos_aux };
    fol_tseitin_emit(out, n, cap, c1, 2);
    fol_tseitin_emit(out, n, cap, c2, 2);
    fol_tseitin_emit(out, n, cap, c3, 3);
  } else {                     // FOL_LAB_OR
    // aux ↔ B ∨ C
    //   ¬aux ∨ B ∨ C        ¬B ∨ aux            ¬C ∨ aux
    FolLit c1[3] = { neg_aux, name_b, name_c };
    FolLit c2[2] = { neg_b, pos_aux };
    FolLit c3[2] = { neg_c, pos_aux };
    fol_tseitin_emit(out, n, cap, c1, 3);
    fol_tseitin_emit(out, n, cap, c2, 2);
    fol_tseitin_emit(out, n, cap, c3, 2);
  }
  return pos_aux;
}

fn FolClause **fol_tseitin_extract_clauses(Term nnf_skolemized, u32 *n_out) {
  if (n_out == NULL) return NULL;
  // Counter reset is the CALLER's job (the thvm.h contract): a
  // multi-record problem resets once and lets the counter run across
  // records so aux labels never collide between formulas.
  FolClause **out = NULL;
  u32 n = 0u, cap = 0u;
  FolLit root = fol_tseitin_rec(nnf_skolemized, &out, &n, &cap);
  // Assert the root: emit `{ root }` as a unit clause.
  fol_tseitin_emit(&out, &n, &cap, &root, 1u);
  *n_out = n;
  return out;
}

// End-to-end Tseitin pipeline: f -> NNF -> Skolem -> Tseitin CNF.
// Drop-in replacement for fol_formula_to_clauses on
// deeply-nested formulas where naïve distribute blows up.
fn FolClause **fol_formula_to_clauses_tseitin(Term f, u32 *n_out) {
  if (n_out == NULL) return NULL;
  fol_reset_skolem();
  fol_reset_tseitin();
  Term nnf = fol_nnf(f);
  Term sk  = fol_skolemize(nnf);
  return fol_tseitin_extract_clauses(sk, n_out);
}

// === Polarity-aware definitional CNF (Plaisted-Greenbaum / Vampire nm) ===
//
// In a quantifier-free NNF formula every subformula has positive polarity:
// naming a conjunctive disjunct D in R | D with aux(shared) => D emits only
// the one-way definition clauses (~aux(shared) | C_r) and replaces D by aux.
// Naming fires only when distributing an OR exceeds threshold `nm`.

typedef struct { Term t; u8 op; } FolPgEstTask;
static FolPgEstTask *g_pge_task = NULL;
static u32           g_pge_task_cap = 0u;
static u32          *g_pge_val = NULL;
static u32           g_pge_val_cap = 0u;

static u32 fol_pg_est(Term f, u32 cap) {
  u32 nt = 0u, nv = 0u;
  FOL_RESERVE(g_pge_task, g_pge_task_cap, nt);
  g_pge_task[nt++] = (FolPgEstTask){ f, 0u };
  while (nt > 0u) {
    fol_poll();
    FolPgEstTask k = g_pge_task[--nt];
    if (k.op == 0u) {
      u32 lab = (term_tag(k.t) == TAG_CTR) ? term_ext(k.t) : 0u;
      if (lab == FOL_LAB_AND || lab == FOL_LAB_OR) {
        FOL_RESERVE(g_pge_task, g_pge_task_cap, nt + 3u);
        g_pge_task[nt++] = (FolPgEstTask){ 0, (lab == FOL_LAB_AND) ? 1u : 2u };
        g_pge_task[nt++] = (FolPgEstTask){ term_ctr_at(k.t, 1u), 0u };
        g_pge_task[nt++] = (FolPgEstTask){ term_ctr_at(k.t, 0u), 0u };
      } else {
        FOL_RESERVE(g_pge_val, g_pge_val_cap, nv);
        g_pge_val[nv++] = 1u;
      }
    } else {
      u32 b = g_pge_val[--nv];
      u32 a = g_pge_val[--nv];
      u64 r = (k.op == 1u) ? ((u64)a + (u64)b) : ((u64)a * (u64)b);
      g_pge_val[nv++] = (r > (u64)cap) ? cap : (u32)r;
    }
  }
  return g_pge_val[0];
}

static Term   *g_pg_work = NULL;
static u32     g_pg_work_cap = 0u;
static Term   *g_pg_or = NULL;
static u32     g_pg_or_cap = 0u;
static Term   *g_pg_disj = NULL;
static u32     g_pg_disj_cap = 0u;
static u32    *g_pg_est_arr = NULL;
static u32     g_pg_est_cap = 0u;
static Term   *g_pg_and = NULL;
static u32     g_pg_and_cap = 0u;
static Term   *g_pg_conj = NULL;
static u32     g_pg_conj_cap = 0u;
static FolLit *g_pg_lits = NULL;
static u32     g_pg_lits_cap = 0u;

fn FolClause **fol_pg_extract_clauses(Term nnf_skolemized, u32 nm, u32 *n_out) {
  if (n_out == NULL) {
    return NULL;
  }
  if (nm == 0u) {
    nm = 8u;
  }
  FolClause **out = NULL;
  u32 n = 0u, cap = 0u;
  u32 nw = 0u;
  FOL_RESERVE(g_pg_work, g_pg_work_cap, nw);
  g_pg_work[nw++] = nnf_skolemized;
  while (nw > 0u && !g_fol_ts_out) {
    fol_poll();
    Term g = g_pg_work[--nw];
    if (fol_is_and(g)) {
      FOL_RESERVE(g_pg_work, g_pg_work_cap, nw + 2u);
      g_pg_work[nw++] = term_ctr_at(g, 1u);
      g_pg_work[nw++] = term_ctr_at(g, 0u);
      continue;
    }
    // Flatten top-level OR spine into g_pg_disj[0..k-1].
    u32 no = 0u, k = 0u;
    FOL_RESERVE(g_pg_or, g_pg_or_cap, no);
    g_pg_or[no++] = g;
    while (no > 0u) {
      fol_poll();
      Term x = g_pg_or[--no];
      if (term_tag(x) == TAG_CTR && term_ext(x) == FOL_LAB_OR) {
        FOL_RESERVE(g_pg_or, g_pg_or_cap, no + 2u);
        g_pg_or[no++] = term_ctr_at(x, 1u);
        g_pg_or[no++] = term_ctr_at(x, 0u);
      } else {
        FOL_RESERVE(g_pg_disj, g_pg_disj_cap, k);
        g_pg_disj[k++] = x;
      }
    }
    FOL_RESERVE(g_pg_est_arr, g_pg_est_cap, k);
    u32 n_conj = 0u;
    u32 prod = 1u;
    for (u32 i = 0u; i < k; i++) {
      if (fol_is_and(g_pg_disj[i])) {
        u32 e = fol_pg_est(g_pg_disj[i], nm + 1u);
        if (e < 2u) {
          e = 2u;
        }
        g_pg_est_arr[i] = e;
        n_conj++;
        u64 p = (u64)prod * (u64)e;
        prod = (p > (u64)nm) ? (nm + 1u) : (u32)p;
      } else {
        g_pg_est_arr[i] = 1u;
      }
    }
    while (((n_conj >= 2u && prod > nm) ||
            (n_conj == 1u && k > 3u && prod > nm)) && !g_fol_ts_out) {
      u32 best = 0u, best_e = 0u;
      for (u32 i = 0u; i < k; i++) {
        if (g_pg_est_arr[i] > best_e) {
          best_e = g_pg_est_arr[i];
          best = i;
        }
      }
      Term sub = g_pg_disj[best];
      fol_vepoch_next();
      for (u32 i = 0u; i < k; i++) {
        if (i != best) {
          fol_stamp_vars(g_pg_disj[i]);
        }
      }
      u32 nv = 0u;
      fol_collect_shared(sub, &nv);
      Term aux = fol_fresh_aux(g_fol_ts_vars, nv);
      if (g_fol_ts_out) {
        break;
      }
      if (g_fol_ts_keep) {
        fol_ts_define(aux, sub);
      }
      Term neg_aux = fol_mk_not(aux);
      u32 n_and = 0u, n_c = 0u;
      FOL_RESERVE(g_pg_and, g_pg_and_cap, n_and);
      g_pg_and[n_and++] = sub;
      while (n_and > 0u) {
        fol_poll();
        Term x = g_pg_and[--n_and];
        if (fol_is_and(x)) {
          FOL_RESERVE(g_pg_and, g_pg_and_cap, n_and + 2u);
          g_pg_and[n_and++] = term_ctr_at(x, 1u);
          g_pg_and[n_and++] = term_ctr_at(x, 0u);
        } else {
          FOL_RESERVE(g_pg_conj, g_pg_conj_cap, n_c);
          g_pg_conj[n_c++] = x;
        }
      }
      for (u32 r = n_c; r-- > 0u;) {
        FOL_RESERVE(g_pg_work, g_pg_work_cap, nw);
        g_pg_work[nw++] = fol_mk_or(neg_aux, g_pg_conj[r]);
      }
      g_pg_disj[best] = aux;
      g_pg_est_arr[best] = 1u;
      n_conj--;
      prod = 1u;
      for (u32 i = 0u; i < k; i++) {
        if (g_pg_est_arr[i] > 1u) {
          u64 p = (u64)prod * (u64)g_pg_est_arr[i];
          prod = (p > (u64)nm) ? (nm + 1u) : (u32)p;
        }
      }
    }
    if (g_fol_ts_out) {
      break;
    }
    if (n_conj == 0u) {
      FOL_RESERVE(g_pg_lits, g_pg_lits_cap, k);
      for (u32 i = 0u; i < k; i++) {
        Term d = g_pg_disj[i];
        if (term_tag(d) == TAG_CTR && term_ext(d) == FOL_LAB_NOT) {
          g_pg_lits[i] = (FolLit){ .atom = term_ctr_at(d, 0u), .sign = 1u };
        } else {
          g_pg_lits[i] = (FolLit){ .atom = d, .sign = 0u };
        }
      }
      fol_append_wide(&out, &n, &cap, g_pg_lits, k);
    } else if (n_conj == 1u) {
      u32 cj = 0u;
      for (u32 i = 0u; i < k; i++) {
        if (g_pg_est_arr[i] > 1u) {
          cj = i;
          break;
        }
      }
      Term rem = 0;
      for (u32 i = 0u; i < k; i++) {
        if (i == cj) {
          continue;
        }
        rem = (rem == 0) ? g_pg_disj[i] : fol_mk_or(rem, g_pg_disj[i]);
      }
      u32 n_and = 0u, n_c = 0u;
      FOL_RESERVE(g_pg_and, g_pg_and_cap, n_and);
      g_pg_and[n_and++] = g_pg_disj[cj];
      while (n_and > 0u) {
        fol_poll();
        Term x = g_pg_and[--n_and];
        if (fol_is_and(x)) {
          FOL_RESERVE(g_pg_and, g_pg_and_cap, n_and + 2u);
          g_pg_and[n_and++] = term_ctr_at(x, 1u);
          g_pg_and[n_and++] = term_ctr_at(x, 0u);
        } else {
          FOL_RESERVE(g_pg_conj, g_pg_conj_cap, n_c);
          g_pg_conj[n_c++] = x;
        }
      }
      for (u32 r = n_c; r-- > 0u;) {
        FOL_RESERVE(g_pg_work, g_pg_work_cap, nw);
        g_pg_work[nw++] = (rem == 0) ? g_pg_conj[r] : fol_mk_or(rem, g_pg_conj[r]);
      }
    } else {
      Term or_tree = g_pg_disj[0];
      for (u32 i = 1u; i < k; i++) {
        or_tree = fol_mk_or(or_tree, g_pg_disj[i]);
      }
      Term dist = fol_distribute(or_tree);
      fol_extract_and(dist, &out, &n, &cap);
    }
  }
  *n_out = n;
  return out;
}
