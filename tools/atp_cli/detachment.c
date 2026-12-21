// A disjunctive tableau for unit equations encoding theoremhood.
// Every successful branch builds a Hilbert proof from the input laws.
// Formula identity is structural. A proof index is filled only after
// the corresponding equation has been emitted.
enum {
  DET_INPUT = 96, DET_NODES = 16384, DET_MAP = 32768, DET_VISIT = 512,
  DET_DEPTH = 64, DET_SYMBOLS = 4096
};
enum { DET_CONTRACT, DET_WEAKEN, DET_SWAP, DET_LIFT, DET_LAWS };

typedef struct {
  Term term;
  u16 a, b;
  u32 size, seen;
  int proof, split;
} DetNode;

typedef struct {
  u32 test, theorem, postulate, neg, join;
  Term truth;
  int cond, mp, transfer, law[DET_LAWS];
  UnitDefinition def[DET_INPUT];
  u32 ndef;
  Term row[DET_INPUT];
  int ref[DET_INPUT], goal, count;
  DetNode node[DET_NODES];
  u16 map[DET_MAP];
  u32 n, epoch, calls, steps, cuts;
  u64 limit;
  double end;
  FILE *fp;
  int stop, shorten, horn;
} DetState;

static int det_late(DetState *s) {
  if (cli_wall_now() >= s->end || embedded_abort_requested()) {
    s->stop = 1;
  }
  return s->stop;
}

static int det_arity(Term t, u32 n) {
  return term_tag(t) == TAG_CTR && term_ctr_n(t) == n;
}

static Term det_build(DetState *s, u32 label, Term *args, u32 n) {
  if (s->stop || HEAP_NEXT + n + 4u >= s->limit) {
    s->stop = 1;
    return 0;
  }
  return term_new_ctr(label, args, n);
}

static Term det_unary(DetState *s, u32 label, Term x) {
  return det_build(s, label, &x, 1u);
}

static Term det_disj(DetState *s, Term x, Term y) {
  return det_build(s, s->join, (Term[]){x, y}, 2u);
}

static Term det_arrow(DetState *s, Term x, Term y) {
  return det_disj(s, det_unary(s, s->neg, x), y);
}

static Term det_guard(DetState *s, Term x, Term y) {
  return det_build(s, s->test, (Term[]){x, s->truth, y, s->truth}, 4u);
}

static Term det_eq(DetState *s, Term x) {
  return det_build(s, FOL_LAB_EQ, (Term[]){x, s->truth}, 2u);
}

static Term det_th(DetState *s, Term x) {
  return det_unary(s, s->theorem, x);
}

#include "det_horn.c"
#include "det_premises.c"

static int det_emit(DetState *s, Term eq, int negative, int p, int q) {
  if (s->stop || (!(s->steps & 31u) && det_late(s))) {
    return 0;
  }
  if (s->horn) {
    return det_horn_emit(s, eq, negative, q ? "rw" : "instantiate", p, q);
  }
  int id = unit_emit(s->fp, &s->steps, eq, negative, p, q);
  if (!id) {
    s->stop = 1;
  }
  return id;
}

// First rewrite the condition to truth, then use if(X,X,Y,Z) = Y.
static int det_release(DetState *s, Term body, int source, int fact) {
  if (!fact) {
    s->stop = 1;
    return 0;
  }
  if (s->horn) {
    return det_horn_emit(s, det_eq(s, body), 0, "resolution", source, fact);
  }
  Term hit = det_guard(s, s->truth, body);
  int p = det_emit(s, det_eq(s, hit), 0, source, fact);
  return det_emit(s, det_eq(s, body), 0, p, s->cond);
}

static int det_expand(DetState *s, int row, int negative) {
  for (u32 k = 0u; k < DET_INPUT; k++) {
    if (HEAP_NEXT + 4u * LD_SIZE >= s->limit || det_late(s)) {
      return 0;
    }
    int r = 0;
    Term a = unit_definition(s->def, s->ndef, s->row[row], &r);
    if (!r) {
      return 1;
    }
    u32 left = LD_SIZE;
    if (!a || !fmb_fde_fits(a, 0u, &left)) {
      return 0;
    }
    s->row[row] = a;
    s->ref[row] = det_emit(s, a, negative, s->ref[row], s->ref[r - 1]);
  }
  return 0;
}

static int det_find(DetState *s, Term lhs) {
  Term target = det_eq(s, lhs);
  if (!target) {
    return 0;
  }
  for (int i = 0; i < s->count; i++) {
    RewriteSubst sub = {{0}};
    if (i != s->goal && thvm_match(s->row[i], target, &sub)) {
      return s->ref[i];
    }
  }
  return 0;
}

static int det_schema(DetState *s, Term f) {
  Term t = det_th(s, f);
  int p = det_find(s, t);
  if (p || !s->transfer) {
    return p;
  }
  Term a = det_unary(s, s->postulate, f);
  p = det_find(s, a);
  if (!p) {
    return 0;
  }
  if (!s->shorten) {
    p = det_emit(s, det_eq(s, a), 0, p, 0);
  }
  int q = det_emit(s, det_eq(s, det_guard(s, a, t)), 0, s->transfer, 0);
  return det_release(s, t, q, p);
}

// Recognize the definition i(x,y) = v(n(x),y). The operator names
// are arbitrary. A non-variable argument or a swapped variable changes
// the meaning of the implication.
static int det_signature(DetState *s, FolClause **clauses) {
  s->goal = -1;
  for (int i = 0; i < s->count; i++) {
    FolLit lit = clauses[i]->lits[0];
    int predicate = s->horn && !fol_atom_is_eq(lit.atom);
    if (predicate) {
      det_horn_connectives(s, clauses[i]);
      lit.atom = det_horn_row(s, clauses[i]);
      lit.sign = clauses[i]->n_lits == 1u && lit.sign;
      if (!lit.atom || s->stop) {
        return 0;
      }
    }
    u32 left = LD_SIZE;
    if (!fmb_fde_fits(lit.atom, 0u, &left)) {
      return 0;
    }
    s->row[i] = lit.atom;
    s->ref[i] = -i - 1;
    Term a = term_ctr_at(lit.atom, 0u), b = term_ctr_at(lit.atom, 1u);
    if (lit.sign) {
      if (s->goal >= 0 || !det_arity(a, 1u) || !det_arity(b, 0u) || !cnf_term_is_ground(a, 0u)) {
        return 0;
      }
      s->goal = i;
      s->theorem = term_ext(a);
      s->truth = b;
      continue;
    }
    if (predicate) {
      continue;
    }
    u32 cond = s->horn ? UINT32_MAX : fmb_conditional_axiom(clauses[i]);
    if (cond != UINT32_MAX) {
      s->test = cond;
      s->cond = -i - 1;
    }
    for (u32 j = 0u; j < 2u; j++) {
      Term l = j ? b : a, r = j ? a : b;
      u32 lab;
      if (!cnf_is_func_def_side(l, r, &lab)) {
        continue;
      }
      s->def[s->ndef++] = (UnitDefinition){l, r, i + 1};
      if (det_arity(l, 2u) && det_arity(r, 2u)) {
        Term neg = term_ctr_at(r, 0u);
        if (det_arity(neg, 1u) && term_ctr_at(neg, 0u) == term_ctr_at(l, 0u) &&
            term_ctr_at(r, 1u) == term_ctr_at(l, 1u)) {
          s->join = term_ext(r);
          s->neg = term_ext(neg);
        }
      }
      break;
    }
  }
  if ((!s->horn && !s->cond) || s->goal < 0) {
    return 0;
  }
  for (int i = 0; i < s->count; i++) {
    Term a = term_ctr_at(s->row[i], 0u);
    if (det_arity(a, 4u) && term_ext(a) == s->test) {
      Term first = term_ctr_at(a, 0u), then = term_ctr_at(a, 2u);
      if (det_arity(first, 1u) && det_arity(then, 1u) && term_ext(then) == s->theorem) {
        s->postulate = term_ext(first);
      }
    }
  }
  // An equation defining a primitive does not authorize replacing it
  // inside the proof language. Expand only auxiliary function symbols.
  u32 n = 0u;
  for (u32 i = 0u; i < s->ndef; i++) {
    u32 lab = term_ext(s->def[i].lhs);
    if (lab != s->neg && lab != s->join && lab != s->theorem &&
        lab != s->postulate && lab != s->test) {
      s->def[n++] = s->def[i];
    }
  }
  s->ndef = n;
  return 1;
}

static int det_prepare(DetState *s, FolClause **clauses) {
  for (int i = 0; i < s->count; i++) {
    if (s->ref[i] < 0 && !unit_original(clauses[i], -s->ref[i] - 1)) {
      return 0;
    }
    Term a = term_ctr_at(s->row[i], 0u);
    if (term_tag(a) == TAG_CTR &&
        (term_ext(a) == s->theorem || term_ext(a) == s->test || term_ext(a) == s->postulate) &&
        !det_expand(s, i, i == s->goal)) {
      return 0;
    }
  }
  return !s->stop;
}

static int det_compile(DetState *s) {
  if (!s->join || !s->neg) {
    return 0;
  }
  Term x = term_new_fvr(0u), y = term_new_fvr(1u), z = term_new_fvr(2u);
  Term tx = det_th(s, x), ty = det_th(s, y);
  Term major = det_th(s, det_arrow(s, x, y));
  s->mp = det_find(s, det_guard(s, major, det_guard(s, tx, ty)));
  if (!s->mp) {
    return 0;
  }
  if (s->postulate) {
    s->transfer = det_find(s, det_guard(s, det_unary(s, s->postulate, x), tx));
  }
  s->law[DET_CONTRACT] = det_schema(s, det_arrow(s, det_disj(s, x, x), x));
  s->law[DET_WEAKEN] = det_schema(s, det_arrow(s, x, det_disj(s, y, x)));
  s->law[DET_SWAP] = det_schema(s, det_arrow(s, det_disj(s, x, y), det_disj(s, y, x)));
  Term context = det_arrow(s, det_disj(s, z, x), det_disj(s, z, y));
  s->law[DET_LIFT] = det_schema(s, det_arrow(s, det_arrow(s, x, y), context));
  for (u32 i = 0u; i < DET_LAWS; i++) {
    if (!s->law[i]) {
      return 0;
    }
  }
  return !s->stop;
}

static u16 det_node(DetState *s, u32 lab, u16 a, u16 b) {
  u32 key = (lab * 0x9e3779b9u + a * 0x31a32au + b * 0x210debu) & (DET_MAP - 1u);
  while (s->map[key]) {
    u16 i = s->map[key];
    DetNode *p = &s->node[i];
    if (p->a == a && p->b == b && term_ext(p->term) == lab) {
      return i;
    }
    key = (key + 1u) & (DET_MAP - 1u);
  }
  u32 size = 1u + s->node[a].size + s->node[b].size;
  if (s->stop || size > DET_SYMBOLS || s->n + 1u == DET_NODES) {
    s->stop = 1;
    return 0u;
  }
  Term args[2] = {s->node[a].term, s->node[b].term};
  Term t = det_build(s, lab, args, b ? 2u : a ? 1u : 0u);
  if (!t) {
    return 0u;
  }
  u16 i = ++s->n;
  s->map[key] = i;
  s->node[i] = (DetNode){.term = t, .a = a, .b = b, .size = size};
  return i;
}

static u16 det_read(DetState *s, Term t) {
  u32 lab = term_ext(t);
  if (det_arity(t, 0u)) {
    return det_node(s, lab, 0u, 0u);
  }
  if (lab == s->neg && det_arity(t, 1u)) {
    return det_node(s, lab, det_read(s, term_ctr_at(t, 0u)), 0u);
  }
  if (lab == s->join && det_arity(t, 2u)) {
    u16 a = det_read(s, term_ctr_at(t, 0u));
    u16 b = det_read(s, term_ctr_at(t, 1u));
    return det_node(s, lab, a, b);
  }
  s->stop = 1;
  return 0u;
}

static u16 det_not(DetState *s, u16 a) {
  return det_node(s, s->neg, a, 0u);
}

static u16 det_or(DetState *s, u16 a, u16 b) {
  return det_node(s, s->join, a, b);
}

static u16 det_imp(DetState *s, u16 a, u16 b) {
  return det_or(s, det_not(s, a), b);
}

static u16 det_axiom(DetState *s, u32 law, u16 f) {
  if (!s->node[f].proof && !s->stop) {
    // Facts are used as rewrite rules. The conditional in det_mp
    // supplies the instance at the occurrence being rewritten.
    if (s->shorten) {
      s->node[f].proof = s->law[law];
      return f;
    }
    u64 mark = HEAP_NEXT;
    Term atom = det_eq(s, det_th(s, s->node[f].term));
    s->node[f].proof = det_emit(s, atom, 0, s->law[law], 0);
    HEAP_NEXT = mark;
  }
  return f;
}

// A deduction is the conditional rule instantiated at its actual
// premises, followed by two ordinary conditional eliminations.
static u16 det_mp(DetState *s, u16 major, u16 minor) {
  DetNode m = s->node[major], a = s->node[m.a];
  if (s->stop || !m.proof || !s->node[minor].proof || !m.b || a.b || a.a != minor) {
    s->stop = 1;
    return 0u;
  }
  DetNode *result = &s->node[m.b];
  if (!result->proof) {
    u64 mark = HEAP_NEXT;
    Term t = det_th(s, result->term);
    Term body = det_guard(s, det_th(s, s->node[minor].term), t);
    Term rule = det_guard(s, det_th(s, m.term), body);
    int p = det_emit(s, det_eq(s, rule), 0, s->mp, 0);
    p = det_release(s, body, p, m.proof);
    result->proof = det_release(s, t, p, s->node[minor].proof);
    HEAP_NEXT = mark;
    s->cuts++;
  }
  return m.b;
}

static u16 det_contract(DetState *s, u16 a) {
  return det_axiom(s, DET_CONTRACT, det_imp(s, det_or(s, a, a), a));
}

static u16 det_weaken(DetState *s, u16 a, u16 b) {
  return det_axiom(s, DET_WEAKEN, det_imp(s, a, det_or(s, b, a)));
}

static u16 det_swap(DetState *s, u16 a, u16 b) {
  return det_axiom(s, DET_SWAP, det_imp(s, det_or(s, a, b), det_or(s, b, a)));
}

static u16 det_lift(DetState *s, u16 context, u16 implication) {
  DetNode p = s->node[implication];
  u16 left = det_or(s, context, s->node[p.a].a);
  u16 right = det_or(s, context, p.b);
  u16 lifted = det_imp(s, left, right);
  u16 ax = det_axiom(s, DET_LIFT, det_imp(s, implication, lifted));
  return det_mp(s, ax, implication);
}

// Lift the second implication under the negated antecedent of the
// first. This gives transitivity without assuming it as an axiom.
static u16 det_compose(DetState *s, u16 first, u16 second) {
  return det_mp(s, det_lift(s, s->node[first].a, second), first);
}

static u16 det_identity(DetState *s, u16 a) {
  u16 f = det_imp(s, a, a);
  if (s->node[f].proof) {
    return f;
  }
  u16 weak = det_weaken(s, a, a);
  return det_compose(s, weak, det_contract(s, a));
}

// Given A -> T and B -> T, derive (A or B) -> T.
static u16 det_cases(DetState *s, u16 left, u16 right) {
  u16 a = s->node[s->node[left].a].a, t = s->node[left].b;
  u16 p = det_lift(s, a, right);
  p = det_compose(s, p, det_swap(s, a, t));
  p = det_compose(s, p, det_lift(s, t, left));
  return det_compose(s, p, det_contract(s, t));
}

// The choices in a disjunction, including those inside a pair of
// negations. Preserve intermediate formulas for complementary pairs.
static void det_collect(DetState *s, u16 t, u16 *list, u32 *count) {
  DetNode *p = &s->node[t];
  if (s->stop || p->seen == s->epoch) {
    return;
  }
  if (*count == DET_VISIT) {
    s->stop = 1;
    return;
  }
  p->seen = s->epoch;
  list[(*count)++] = t;
  if (p->b) {
    det_collect(s, p->a, list, count);
    det_collect(s, p->b, list, count);
  } else if (p->a && !s->node[p->a].b && s->node[p->a].a) {
    det_collect(s, s->node[p->a].a, list, count);
  }
}

// Prove X -> T along the chosen path. For a double negation,
// commute the two disjuncts of (not A -> not A).
static u16 det_inject(DetState *s, u16 x, u16 t) {
  if (s->stop) {
    return 0u;
  }
  if (x == t) {
    return det_identity(s, x);
  }
  DetNode p = s->node[t];
  if (p.b) {
    for (u32 j = 0u; j < 2u; j++) {
      u16 y = j ? p.b : p.a;
      u16 prev = x == y ? 0u : det_inject(s, x, y);
      if (x != y && !prev) {
        continue;
      }
      u16 q = det_weaken(s, y, j ? p.a : p.b);
      if (!j) {
        q = det_compose(s, q, det_swap(s, p.b, p.a));
      }
      return prev ? det_compose(s, prev, q) : q;
    }
  } else if (p.a && !s->node[p.a].b && s->node[p.a].a) {
    u16 y = s->node[p.a].a;
    u16 prev = x == y ? 0u : det_inject(s, x, y);
    if (x == y || prev) {
      u16 id = det_identity(s, p.a);
      u16 q = det_mp(s, det_swap(s, t, p.a), id);
      return prev ? det_compose(s, prev, q) : q;
    }
  }
  return 0u;
}

static u16 det_search(DetState *s, u16 t, u32 depth) {
  if (depth >= DET_DEPTH || ++s->calls > DET_VISIT || det_late(s)) {
    return 0u;
  }
  if (s->node[t].proof) {
    return t;
  }
  DetNode root = s->node[t];
  if (root.b) {
    DetNode left = s->node[root.a];
    if (left.a && !left.b) {
      u16 direct = det_inject(s, left.a, root.b);
      if (direct) {
        return direct;
      }
    }
    // A negated disjunction already at the top needs no copy of
    // itself in the recursive goals. Solve just A -> C and B -> C.
    for (u32 j = 0u; j < 2u; j++) {
      u16 u = j ? root.b : root.a, c = j ? root.a : root.b;
      DetNode p = s->node[u];
      if (!p.a || p.b || p.split || !s->node[p.a].b) {
        continue;
      }
      DetNode q = s->node[p.a];
      u16 a = det_search(s, det_imp(s, q.a, c), depth + 1u);
      u16 b = a ? det_search(s, det_imp(s, q.b, c), depth + 1u) : 0u;
      if (!a || !b) {
        return 0u;
      }
      u16 f = det_cases(s, a, b);
      return j ? det_mp(s, det_swap(s, u, c), f) : f;
    }
  }
  u16 list[DET_VISIT], split = 0u;
  u32 n = 0u;
  s->epoch++;
  det_collect(s, t, list, &n);
  for (u32 i = 0u; i < n; i++) {
    DetNode p = s->node[list[i]];
    if (!p.a || p.b) {
      continue;
    }
    DetNode q = s->node[p.a];
    if (q.seen == s->epoch) {
      u16 id = det_identity(s, p.a);
      u16 l = det_inject(s, list[i], t);
      u16 r = det_inject(s, p.a, t);
      return det_mp(s, det_cases(s, l, r), id);
    }
    if (!split && q.b && !p.split) {
      split = list[i];
    }
  }
  if (!split || s->stop) {
    return 0u;
  }
  // With not (A or B) among the choices in T, recursively prove
  // A -> T and B -> T. Do not select the same choice again below it.
  DetNode q = s->node[s->node[split].a];
  s->node[split].split = 1;
  u16 a = det_search(s, det_imp(s, q.a, t), depth + 1u);
  u16 b = a ? det_search(s, det_imp(s, q.b, t), depth + 1u) : 0u;
  s->node[split].split = 0;
  if (!a || !b) {
    return 0u;
  }
  u16 p = det_cases(s, a, b);
  p = det_mp(s, det_swap(s, split, t), p);
  p = det_mp(s, det_lift(s, t, det_inject(s, split, t)), p);
  return det_mp(s, det_contract(s, t), p);
}

#include "detachment_chain.c"
#include "detachment_pair.c"
#include "detachment_monadic.c"

static int det_prove(DetState *s, FolClause **clauses) {
  if (!det_prepare(s, clauses)) {
    return 0;
  }
  Term goal = term_ctr_at(s->row[s->goal], 0u);
  int proof = 0;
  if (det_compile(s)) {
    u16 t = det_read(s, term_ctr_at(goal, 0u));
    if (t && det_search(s, t, 0u) == t) {
      proof = s->node[t].proof;
    }
  } else if (!s->stop) {
    proof = detachment_pair(s, goal);
    if (proof < 0) {
      proof = detachment_chain(s, goal);
    }
  }
  return proof;
}

static int det_finish(DetState *s, int source, int proof) {
  if (!proof || s->stop) {
    return 0;
  }
  if (s->horn) {
    FolClause empty = {0};
    return unit_clause(s->fp, &s->steps, &empty, "resolution", source, proof) > 0;
  }
  int p = det_emit(s, det_eq(s, s->truth), 1, source, proof);
  return unit_empty(s->fp, p) && !s->stop;
}

static int det_run(FolClause **clauses, int count, double end, int goal, int ground, int horn,
                   const DetPremises *premises) {
  DetState *s = embedded_calloc(1u, sizeof *s);
  if (!s) {
    return 0;
  }
  s->count = count;
  s->end = end;
  s->shorten = cli_shorten_proof();
  s->limit = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  s->goal = goal;
  s->horn = horn;
  if (horn) {
    s->test = PC_LAB_IMP;
    s->truth = det_build(s, PC_LAB_TRUE, NULL, 0u);
  }
  if (!ground && !det_signature(s, clauses)) {
    embedded_free(s);
    return -1;
  }
  char *out = NULL;
  size_t len = 0u;
  s->fp = open_memstream(&out, &len);
  if (!s->fp) {
    embedded_free(s);
    return 0;
  }
  prov_reset_emitted();
  fprintf(s->fp, "%% SZS output start Proof for %s\n", g_cli_probpath);
  int proof = 0;
  if (!premises || det_resolve_guards(s, premises)) {
    proof = ground ? detachment_monadic(s, clauses) : det_prove(s, clauses);
  }
  int ok = det_finish(s, ground ? -goal - 1 : s->ref[s->goal], proof);
  fprintf(s->fp, "%% SZS output end Proof for %s\n", g_cli_probpath);
  ok = ok && !ferror(s->fp);
  if (fclose(s->fp) != 0 || !out || !len || det_late(s)) {
    ok = 0;
  }
  if (g_tptp_trace) {
    fprintf(stderr, "%s: %u calls, %u formulas, %u deductions, %u steps, %zu bytes\n",
            horn ? "horn-detachment" : "detachment", s->calls, s->n, s->cuts, s->steps, len);
  }
  prov_reset_emitted();
  embedded_free(s);
  if (!ok) {
    embedded_free_stream_buffer(out);
    return 0;
  }
  g_cli_prepass_proof = embedded_copy_proof(out);
  return g_cli_prepass_proof != NULL;
}

static int det_horn(FolClause **clauses, int count, double end) {
  if (count < 3 || count > 2048 || !g_prov_on || !g_prov_cnf || g_prov_ncnf != count) {
    return -1;
  }
  if (count <= DET_INPUT && det_horn_input(clauses, count)) {
    return det_run(clauses, count, end, -1, 0, 1, NULL);
  }
  DetPremises p = {.all = clauses};
  int tried = 0;
  for (int defs = 1; defs >= 0; defs--) {
    if (!det_project(&p, count, defs, end)) {
      continue;
    }
    u64 mark = HEAP_NEXT;
    double now = cli_wall_now();
    double cut = defs ? now + 0.25 * (end - now) : end;
    int result = det_run(p.rows, p.n, cut, -1, 0, 1, &p);
    HEAP_NEXT = mark;
    tried = 1;
    if (result > 0) {
      return 1;
    }
  }
  return tried ? 0 : -1;
}

static int detachment(FolClause **clauses, int count, double end) {
  if (count < 4 || count > DM_LIMIT || !g_prov_on || !g_prov_cnf || g_prov_ncnf != count) {
    return -1;
  }
  // Most unit problems contain no conditional.
  int eligible = 0, goal = -1, ground = 0;
  for (int i = 0; i < count; i++) {
    if (!clauses[i] || clauses[i]->n_lits != 1u || !fol_atom_is_eq(clauses[i]->lits[0].atom)) {
      return -1;
    }
    FolLit lit = clauses[i]->lits[0];
    if (lit.sign) {
      if (goal >= 0) {
        return -1;
      }
      goal = i;
      ground = det_arity(term_ctr_at(lit.atom, 0u), 0u) && det_arity(term_ctr_at(lit.atom, 1u), 0u);
    }
    if (!eligible && fmb_conditional_axiom(clauses[i]) != UINT32_MAX) {
      eligible = 1;
    }
  }
  if (!eligible || goal < 0 || (!ground && count > DET_INPUT)) {
    return -1;
  }
  return det_run(clauses, count, end, goal, ground, 0, NULL);
}
