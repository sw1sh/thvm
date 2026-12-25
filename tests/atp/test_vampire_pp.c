// test_vampire_pp.c -- Vampire's preprocessing of a clause set
// (tools/atp_cli/vampire_pp.c): each step's result, unit list order and
// clause numbers on small inputs.

#include "../../src/thvm.c"

// Refuse the selected 18-argument buffer, including inside a wider
// traversal, and check that its parent's 17-argument buffer is released.
static u32   fail_wide_at;
static void *wide_parent;
static u8    fail_next_growth;
static u8    fail_next_buffer;

static void *test_vpp_realloc(void *ptr, size_t size) {
  if (fail_next_growth) {
    fail_next_growth = 0u;
    return NULL;
  }
  return realloc(ptr, size);
}

static void *wide_malloc(size_t size) {
  if (fail_next_buffer) {
    fail_next_buffer = 0u;
    return NULL;
  }
  if (fail_wide_at && size == 18u * sizeof(Term) && --fail_wide_at == 0u) {
    return NULL;
  }
  void *p = malloc(size);
  if (fail_wide_at && size == 17u * sizeof(Term)) {
    wide_parent = p;
  }
  return p;
}

static void wide_free(void *p) {
  if (p == wide_parent) {
    wide_parent = NULL;
  }
  free(p);
}

#define malloc wide_malloc
#define free wide_free
#define realloc test_vpp_realloc
#include "../../tools/atp_cli/vampire_pp.c"
#undef realloc
#undef free
#undef malloc
#include "../test.h"

#define L_EQ  0u
#define P_P   10u
#define P_Q   11u
#define P_R   12u
#define P_W   13u
#define P_W2  14u
#define L_A   20u
#define L_B   21u
#define L_C   22u
#define L_F   23u
#define L_G   24u
#define L_D   25u
#define L_H   26u

static u32 g_fresh_next = 500u;

static u32 t_fresh(void *ctx, const char *name, u32 arity, u8 pred) {
  (void)ctx;
  (void)name;
  (void)arity;
  (void)pred;
  return g_fresh_next++;
}

static u8 t_protect(void *ctx, u32 lab) {
  (void)ctx;
  return lab < P_P;
}

static const VppHooks HOOKS = { t_fresh, t_protect, NULL, NULL };

static Term k(u32 lab) {
  return term_new_ctr(lab, NULL, 0);
}

static Term v(u32 id) {
  return term_new_fvr(id);
}

static Term f1(u32 lab, Term x) {
  Term a[1] = { x };
  return term_new_ctr(lab, a, 1);
}

static Term f2(u32 lab, Term x, Term y) {
  Term a[2] = { x, y };
  return term_new_ctr(lab, a, 2);
}

static FolLit pos(Term a) {
  return (FolLit){ .atom = a, .sign = 0u };
}

static FolLit neg(Term a) {
  return (FolLit){ .atom = a, .sign = 1u };
}

static FolClause *cl1(FolLit a) {
  FolClause *c = fol_clause_new(1);
  c->lits[0] = a;
  return c;
}

static FolClause *cl2(FolLit a, FolLit b) {
  FolClause *c = fol_clause_new(2);
  c->lits[0] = a;
  c->lits[1] = b;
  return c;
}

static u8 same(Term a, Term b) {
  return vpp_eq(a, b);
}

static void build(Vpp *vp, FolClause **cls, const u8 *role, const u8 *cand, int n) {
  CHECK(vpp_build(vp, cls, role, cand, NULL, n, &HOOKS));
  for (int i = 0; i < n; i++) {
    fol_clause_free(cls[i]);
  }
}

// Whether clauses over p, q (unary), r (binary) and the constants a and b
// have a model of one or two elements.
static u32 model_value(Term t, const u32 *var, u32 consts) {
  return vpp_is_var(t) ? var[term_ext(t)] : consts >> (term_ext(t) - L_A) & 1u;
}

static u8 model_lit(FolLit l, const u32 *var, u32 consts, u32 table) {
  u32 lab = term_ext(l.atom), x = model_value(term_ctr_at(l.atom, 0u), var, consts);
  u32 y = term_ctr_n(l.atom) > 1u ? model_value(term_ctr_at(l.atom, 1u), var, consts) : 0u;
  u32 holds = lab == L_EQ ? x == y
            : lab == P_R  ? table >> (4u + 2u * x + y) & 1u : table >> (2u * (lab - P_P) + x) & 1u;
  return (u8)(holds != l.sign);
}

static u8 model_clause(const FolClause *c, u32 size, u32 consts, u32 table) {
  for (u32 at = 0u; at < size * size * size; at++) {
    u32 var[3] = {at % size, at / size % size, at / size / size % size};
    u8  holds = 0u;
    for (u32 j = 0u; j < c->n_lits && !holds; j++) {
      holds = model_lit(c->lits[j], var, consts, table);
    }
    if (!holds) {
      return 0u;
    }
  }
  return 1u;
}

static u8 has_model(const Vpp *vp) {
  for (u32 size = 1u; size <= 2u; size++) {
    for (u32 consts = 0u; consts < (size == 1u ? 1u : 4u); consts++) {
      for (u32 table = 0u; table < 256u; table++) {
        u32 i = 0u;
        while (i < vp->n && model_clause(vp->u[i].c, size, consts, table)) {
          i++;
        }
        if (i == vp->n) {
          return 1u;
        }
      }
    }
  }
  return 0u;
}

int main(void) {
  thvm_init();

  TEST_BEGIN("vpp/shuffled-entry-keeps-input-identities");
  {
    Vpp vp;
    FolClause *input[9];
    u8 roles[9];
    for (u32 i = 0u; i < 9u; i++) {
      input[i] = cl1(pos(k(P_P + i)));
      roles[i] = i % 3u == 0u ? VPP_GOAL : VPP_AXIOM;
    }
    build(&vp, input, roles, NULL, 9);
    u32 seed = 59u;
    vpp_shuffle(&vp, &seed);
    CHECK(vpp_order_for_engine(&vp, 0u));
    u32 seen = 0u;
    u8 changed = 0u;
    for (u32 i = 0u; i < 9u; i++) {
      VppUnit u = vp.u[i];
      CHECK_EQ(u.num, i + 1u);
      CHECK_EQ(u.src, (i32)i);
      CHECK_EQ(u.role, roles[i]);
      CHECK_EQ(term_ext(u.c->lits[0].atom), P_P + i);
      seen |= 1u << (u.ent & 31u);
      changed |= u.ent != 8u - i;
    }
    CHECK_EQ(seen, 511u);
    CHECK(changed);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/term-numbering-postorder-hashes");
  {
    Vpp vp = {0};
    Term shared = f1(L_F, v(0));
    Term constant = k(L_A);
    Term nested = f2(L_G, shared, constant);
    Term root = f2(L_H, nested, shared);
    CHECK_EQ(vpp_tid(&vp, root), 4u);
    CHECK_EQ(vpp_tid(&vp, shared), 1u);
    CHECK_EQ(vpp_tid(&vp, constant), 2u);
    CHECK_EQ(vpp_tid(&vp, nested), 3u);
    CHECK_EQ(vpp_tid(&vp, v(0)), 0u);
    CHECK_EQ(vp.ids.n, 4u);
    // Under another naming the variable is the term it stands for.
    CnfTermVal val[2] = {{0}, {.set = 1u}};
    val[1].id = cnf_term_see(&vp.ids, NULL, constant, &val[1].h1, &val[1].h2, 0u);
    CHECK_EQ(vpp_tid_under(&vp, f2(L_G, shared, v(1)), val, 2u), 3u);
    CHECK_EQ(vp.ids.n, 4u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/sides-in-the-order-the-terms-were-built");
  {
    Term fa = f1(L_F, k(L_A)), fb = f1(L_F, k(L_B)), later = f1(L_F, k(L_C));
    FolClause *cls[] = {
      cl1(pos(f1(P_P, fb))),
      cl2(pos(f2(L_EQ, fa, fb)), neg(f2(L_EQ, v(0), fa))),
      cl2(neg(f2(L_EQ, v(1), v(0))), pos(f2(L_EQ, fb, later)))
    };
    u8 role[] = {VPP_MAIN_AXIOM, VPP_AXIOM, VPP_GOAL};
    Vpp vp;
    build(&vp, cls, role, NULL, 3);
    vpp_seat_sides(&vp);
    CHECK(same(vp.u[1].c->lits[0].atom, f2(L_EQ, fb, fa)));
    CHECK(same(vp.u[1].c->lits[1].atom, f2(L_EQ, fa, v(0))));
    CHECK(same(vp.u[2].c->lits[0].atom, f2(L_EQ, v(0), v(1))));
    CHECK(same(vp.u[2].c->lits[1].atom, f2(L_EQ, fb, later)));
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/goal-affinity-levels");
  {
    // CONJECTURE, ASSUMPTION, AXIOM, DISTANT_AXIOM (Kernel/Inference.hpp).
    u8 role[] = {VPP_GOAL, VPP_ASSUMPTION, VPP_MAIN_AXIOM, VPP_AXIOM};
    for (u32 i = 0u; i < 4u; i++) {
      CHECK_EQ(vpp_role_level(role[i]), 3u - i);
      CHECK_EQ(vpp_role_axiom(role[i]), i > 1u);
      for (u32 j = 0u; j < 4u; j++) {
        CHECK_EQ(vpp_role_max(role[i], role[j]), role[i < j ? i : j]);
      }
    }
  }

  TEST_BEGIN("vpp/erd-substitutes-and-repeats");
  {
    // X != f(a) | Y != X | q(X,Y)  ->  q(f(a),f(a)) in two rounds;
    // X != X | p(X) stays.
    FolClause *c0 = fol_clause_new(3);
    c0->lits[0] = neg(f2(L_EQ, v(0), f1(L_F, k(L_A))));
    c0->lits[1] = neg(f2(L_EQ, v(1), v(0)));
    c0->lits[2] = pos(f2(P_Q, v(0), v(1)));
    FolClause *cls[2] = { c0, cl2(neg(f2(L_EQ, v(0), v(0))), pos(f1(P_P, v(0)))) };
    u8  role[2] = { VPP_AXIOM, VPP_AXIOM };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    CHECK(vpp_erd(&vp));
    CHECK_EQ(vp.n, 2u);
    CHECK_EQ(vp.n_erd, 2u);
    CHECK_EQ(vp.u[0].c->n_lits, 1u);
    Term fa = f1(L_F, k(L_A));
    CHECK(same(vp.u[0].c->lits[0].atom, f2(P_Q, fa, fa)));
    CHECK_EQ(vp.u[0].num, 4u);
    CHECK_EQ(vp.u[1].c->n_lits, 2u);
    CHECK_EQ(vp.u[1].num, 2u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/erd-builds-the-left-side-first");
  for (u8 seated = 0u; seated < 2u; seated++) {
    // f(X) = g(X,a) | X != b with g(X,a) built before f(X): f(b) and g(b,a)
    // follow in that order, whichever way round the text has the equation.
    Term fx = f1(L_F, v(0)), gx = f2(L_G, v(0), k(L_A));
    FolClause *cls[2] = {cl1(pos(f1(P_P, gx))),
                         cl2(pos(f2(L_EQ, fx, gx)), neg(f2(L_EQ, v(0), k(L_B))))};
    u8  role[2] = {VPP_AXIOM, VPP_AXIOM};
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    if (seated) {
      vpp_seat_sides(&vp);
    }
    CHECK(vpp_erd(&vp));
    CHECK_EQ(vp.n_erd, 1u);
    vpp_seat_sides(&vp);
    Term fb = f1(L_F, k(L_B)), gb = f2(L_G, k(L_B), k(L_A));
    CHECK(same(vp.u[1].c->lits[0].atom, seated ? f2(L_EQ, gb, fb) : f2(L_EQ, fb, gb)));
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/erd-retains-literal-on-nested-allocation-failure");
  {
    Term args[18];
    for (u32 i = 0u; i < 18u; i++) {
      args[i] = v(0);
    }
    args[16] = term_new_ctr(L_G, args, 18u);
    Term wide = term_new_ctr(P_Q, args, 17u);
    Term a = k(L_A);
    FolClause *input = fol_clause_new(3u);
    input->lits[0] = neg(f2(L_EQ, v(0), a));
    input->lits[1] = pos(f1(P_P, v(0)));
    input->lits[2] = pos(wide);
    Vpp vp;
    build(&vp, &input, (u8[]){VPP_AXIOM}, NULL, 1);
    FolClause *original = vp.u[0].c;
    Term equality = original->lits[0].atom;
    u64 mark = HEAP_NEXT;
    for (u32 i = 0u; i < 3u; i++) {
      fail_wide_at = 1u;
      CHECK(vpp_erd(&vp));
      CHECK_EQ(fail_wide_at, 0u);
      CHECK(wide_parent == NULL);
      CHECK_EQ(HEAP_NEXT, mark);
      CHECK_EQ(vp.n_erd, 0u);
      CHECK_EQ(vp.u[0].num, 1u);
      CHECK_EQ(vp.u[0].rule, VPP_RULE_NONE);
      CHECK(vp.u[0].c == original && original->n_lits == 3u &&
            original->lits[0].sign && original->lits[0].atom == equality &&
            original->lits[2].atom == wide);
    }
    CHECK(vpp_erd(&vp));
    CHECK_EQ(vp.n_erd, 1u);
    CHECK_EQ(vp.u[0].rule, VPP_RULE_ERD);
    CHECK_EQ(vp.u[0].c->n_lits, 2u);
    CHECK(same(vp.u[0].c->lits[0].atom, f1(P_P, a)));
    Term nested = term_ctr_at(vp.u[0].c->lits[1].atom, 16u);
    CHECK_EQ(term_ctr_n(nested), 18u);
    for (u32 i = 0u; i < 18u; i++) {
      CHECK(same(term_ctr_at(nested, i), a));
    }
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/failed-substitution-in-definition-and-tgt-key");
  {
    Term args[18];
    for (u32 i = 0u; i < 18u; i++) {
      args[i] = v(3);
    }
    Term rhs = term_new_ctr(L_G, args, 18u);
    FolClause *cls[] = {
      cl1(pos(f2(L_EQ, f1(L_F, v(3)), rhs))),
      cl1(neg(f1(P_P, f1(L_F, k(L_A)))))
    };
    Vpp vp;
    build(&vp, cls, (u8[]){VPP_AXIOM, VPP_GOAL}, NULL, 2);
    // The first allocation visits the RHS, the second substitutes into it.
    fail_wide_at = 2u;
    CHECK(!vpp_run(&vp, &(VppCfg){.fde = 1u}));
    CHECK_EQ(fail_wide_at, 0u);
    vpp_free(&vp);

    FolClause *goal = cl1(neg(f1(P_P, rhs)));
    build(&vp, &goal, (u8[]){VPP_GOAL}, NULL, 1);
    fail_wide_at = 2u;
    CHECK(vpp_run(&vp, &(VppCfg){.tgt = 2u}));
    CHECK_EQ(fail_wide_at, 0u);
    CHECK_EQ(vp.n_tgt, 0u);
    CHECK_EQ(vp.nintro, 0u);
    CHECK_EQ(vp.u[0].rule, VPP_RULE_NONE);
    CHECK(same(vp.u[0].c->lits[0].atom, f1(P_P, rhs)));
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/fde-substitution-boundaries");
  {
    Vpp vp;
    Term args[65];
    for (u32 i = 0u; i < 65u; i++) {
      args[i] = v(i);
    }
    Term lhs = term_new_ctr(L_F, args, 65u);
    Term rhs = term_new_ctr(L_G, args, 65u);
    FolClause *def = cl1(pos(f2(L_EQ, lhs, rhs)));
    build(&vp, &def, (u8[]){VPP_AXIOM}, NULL, 1);
    CHECK(vpp_fde_all(&vp));
    CHECK_EQ(vp.n_fde, 0u);
    CHECK_EQ(vp.n, 1u);
    vpp_free(&vp);

    Term unary = f1(P_P, f1(L_F, k(L_A)));
    for (u8 fail = 0; fail <= 1u; fail++) {
      FolClause *cls[] = {
        cl1(pos(f2(L_EQ, f2(L_F, v(0), v(1)), f2(L_G, v(1), v(1))))),
        cl1(neg(unary))
      };
      build(&vp, cls, (u8[]){VPP_AXIOM, VPP_GOAL}, NULL, 2);
      fail_next_growth = fail;
      CHECK_EQ(vpp_fde_all(&vp), !fail);
      CHECK_EQ(fail_next_growth, 0u);
      if (!fail) {
        CHECK_EQ(vp.n, 1u);
        CHECK(same(vp.u[0].c->lits[0].atom, unary));
      }
      vpp_free(&vp);
    }
  }

  TEST_BEGIN("vpp/ins-names-ground-sides");
  {
    // f(a) != b | p(a) with threshold 1: arg0 f(a) (built before b) is
    // splittable, so the clause becomes sP(b) | p(a) and the definition
    // ~sP(f(a)) goes in before the last unit.
    FolClause *cls[2] = {
      cl2(neg(f2(L_EQ, f1(L_F, k(L_A)), k(L_B))), pos(f1(P_P, k(L_A)))),
      cl1(pos(f1(P_Q, v(0)))),
    };
    u8  role[2] = { VPP_GOAL, VPP_AXIOM };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    CHECK(vpp_ins(&vp, 1u));
    CHECK_EQ(vp.n, 3u);
    CHECK_EQ(vp.n_ins, 1u);
    u32 sp = term_ext(vp.u[1].c->lits[0].atom);
    CHECK(vp.u[1].c->lits[0].sign == 1u);
    CHECK(same(vp.u[1].c->lits[0].atom, f1(sp, f1(L_F, k(L_A)))));
    CHECK_EQ(vp.u[1].role, (u8)VPP_GOAL);
    CHECK_EQ(vp.u[1].num, 3u);
    CHECK(vp.u[0].c->lits[0].sign == 0u);
    CHECK(same(vp.u[0].c->lits[0].atom, f1(sp, k(L_B))));
    CHECK_EQ(vp.u[0].num, 4u);
    CHECK_EQ(vp.u[2].num, 2u);
    // The proof's premises: the rewritten clause descends from clause 0
    // and the definition sP(X) <=> X != f(a); the name ~sP(f(a)) from
    // the definition alone.
    CHECK_EQ(vp.nintro, 1u);
    CHECK(vp.intro[0].kind == VPP_INTRO_INS && vp.intro[0].sym == sp &&
          same(vp.intro[0].t, f1(L_F, k(L_A))));
    CHECK_EQ(vp.u[0].rule, (u8)VPP_RULE_INS);
    CHECK_EQ(vp.u[0].src, 0);
    CHECK_EQ(vp.u[0].ref_n, 1u);
    CHECK_EQ(vp.ref[vp.u[0].ref_off], -1);
    CHECK_EQ(vp.u[1].rule, (u8)VPP_RULE_INS_NAME);
    CHECK_EQ(vp.u[1].src, -1);
    CHECK_EQ(vp.u[1].ref_n, 1u);
    CHECK_EQ(vp.ref[vp.u[1].ref_off], -1);
    vpp_sort_by_number(&vp);
    CHECK_EQ(vp.u[0].num, 2u);
    CHECK_EQ(vp.u[2].num, 4u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/gsp-splits-by-the-variable-graph");
  {
    // p(X,Y) | q(Y,Z) | r(Z,W): X and W have one neighbour of three, and
    // the hash set lists Z, W, X, Y, so r(Z,W) | sP0(Z) leaves; then Z in
    // p(X,Y) | q(Y,Z) | ~sP0(Z), so q(Y,Z) | ~sP0(Z) | sP1(Y) leaves;
    // p(X,Y) | ~sP1(Y) is complete.
    // The clause after it is ground and stays.  The units go to the front,
    // the last remainder first; each split numbers its component, then
    // its remainder.
    FolClause *c0 = fol_clause_new(3);
    c0->lits[0] = pos(f2(P_P, v(0), v(1)));
    c0->lits[1] = pos(f2(P_Q, v(1), v(2)));
    c0->lits[2] = pos(f2(P_R, v(2), v(3)));
    FolClause *cls[2] = { c0, cl2(pos(f1(P_P, k(L_A))), neg(f1(P_Q, k(L_B)))) };
    u8  role[2] = { VPP_GOAL, VPP_AXIOM };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    CHECK(vpp_gsp(&vp));
    CHECK_EQ(vp.n, 4u);
    CHECK_EQ(vp.n_gsp, 2u);
    u32 s0 = vp.intro[0].sym, s1 = vp.intro[1].sym;
    CHECK_EQ(vp.u[0].src, 0);
    CHECK_EQ(vp.u[0].ref_n, 2u);
    CHECK_EQ(vp.u[1].src, -1);
    CHECK_EQ(vp.u[1].ref_n, 1u);
    // rem2 p(X,Y) | ~sP1(Y)
    CHECK_EQ(vp.u[0].c->n_lits, 2u);
    CHECK(same(vp.u[0].c->lits[0].atom, f2(P_P, v(0), v(1))));
    CHECK(vp.u[0].c->lits[1].sign == 1u && same(vp.u[0].c->lits[1].atom, f1(s1, v(1))));
    CHECK_EQ(vp.u[0].rule, (u8)VPP_RULE_GSP);
    CHECK_EQ(vp.u[0].num, 6u);
    // comp2 q(Y,Z) | ~sP0(Z) | sP1(Y)
    CHECK_EQ(vp.u[1].c->n_lits, 3u);
    CHECK(same(vp.u[1].c->lits[0].atom, f2(P_Q, v(1), v(2))));
    CHECK(vp.u[1].c->lits[1].sign == 1u && same(vp.u[1].c->lits[1].atom, f1(s0, v(2))));
    CHECK(vp.u[1].c->lits[2].sign == 0u && same(vp.u[1].c->lits[2].atom, f1(s1, v(1))));
    CHECK_EQ(vp.u[1].rule, (u8)VPP_RULE_GSP_COMPONENT);
    CHECK_EQ(vp.u[1].num, 5u);
    // comp1 r(Z,W) | sP0(Z)
    CHECK_EQ(vp.u[2].c->n_lits, 2u);
    CHECK(same(vp.u[2].c->lits[0].atom, f2(P_R, v(2), v(3))));
    CHECK(same(vp.u[2].c->lits[1].atom, f1(s0, v(2))) && vp.u[2].c->lits[1].sign == 0u);
    CHECK_EQ(vp.u[2].rule, (u8)VPP_RULE_GSP_COMPONENT);
    CHECK_EQ(vp.u[2].num, 3u);
    CHECK_EQ(vp.u[2].role, (u8)VPP_GOAL);
    CHECK_EQ(vp.u[3].rule, (u8)VPP_RULE_NONE);
    CHECK_EQ(vp.u[3].num, 2u);
    CHECK_EQ(vp.u[3].changed, 0u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/gsp-name-arguments");
  {
    // p(X,g(Y,Z)) | q(Y,W) | r(Z,W): X and W have two neighbours, W comes
    // first, and the name lists Z before Y.
    FolClause *c0 = fol_clause_new(3);
    c0->lits[0] = pos(f2(P_P, v(0), f2(L_G, v(1), v(2))));
    c0->lits[1] = pos(f2(P_Q, v(1), v(3)));
    c0->lits[2] = pos(f2(P_R, v(2), v(3)));
    FolClause *cls[1] = { c0 };
    u8  role[1] = { VPP_AXIOM };
    Vpp vp;
    build(&vp, cls, role, NULL, 1);
    CHECK(vpp_gsp(&vp));
    CHECK_EQ(vp.n, 2u);
    u32 s0 = vp.intro[0].sym;
    CHECK_EQ(vp.u[1].c->n_lits, 3u);
    CHECK(same(vp.u[1].c->lits[2].atom, f2(s0, v(2), v(1))));
    CHECK_EQ(vp.u[0].c->n_lits, 2u);
    CHECK(same(vp.u[0].c->lits[1].atom, f2(s0, v(2), v(1))));
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/gsp-isolated-variable");
  {
    // p(X) | q(Y): X shares no literal, so p(X) | sP() and q(Y) | ~sP().
    FolClause *cls[1] = { cl2(pos(f1(P_P, v(0))), pos(f1(P_Q, v(1)))) };
    u8  role[1] = { VPP_AXIOM };
    Vpp vp;
    build(&vp, cls, role, NULL, 1);
    CHECK(vpp_gsp(&vp));
    CHECK_EQ(vp.n, 2u);
    CHECK_EQ(term_ctr_n(vp.u[0].c->lits[1].atom), 0u);
    CHECK(same(vp.u[0].c->lits[0].atom, f1(P_Q, v(1))));
    CHECK(same(vp.u[1].c->lits[0].atom, f1(P_P, v(0))));
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/updr-removes-pure-predicates");
  {
    // p is pure: its clause goes; q then still occurs both ways.  r(a)
    // goes; the equality stays.
    FolClause *cls[5] = {
      cl2(pos(f1(P_P, k(L_A))), pos(f1(P_Q, k(L_A)))),
      cl2(neg(f1(P_Q, v(0))), pos(f1(P_Q, f1(L_F, v(0))))),
      cl1(neg(f1(P_Q, k(L_B)))),
      cl1(pos(f1(P_R, k(L_A)))),
      cl1(pos(f2(L_EQ, k(L_A), k(L_B)))),
    };
    u8  role[5] = { 0u, 0u, VPP_GOAL, 0u, 0u };
    Vpp vp;
    build(&vp, cls, role, NULL, 5);
    CHECK(vpp_updr(&vp));
    CHECK_EQ(vp.n, 3u);
    CHECK_EQ(vp.n_pure, 2u);
    CHECK_EQ(vp.u[0].num, 2u);
    CHECK_EQ(vp.u[1].num, 3u);
    CHECK_EQ(vp.u[2].num, 5u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/updr-cascades");
  {
    // p pure removes clause 1, which leaves q positive only.
    FolClause *cls[2] = {
      cl2(pos(f1(P_P, k(L_A))), neg(f1(P_Q, k(L_A)))),
      cl1(pos(f1(P_Q, k(L_B)))),
    };
    u8  role[2] = { 0u, 0u };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    CHECK(vpp_updr(&vp));
    CHECK_EQ(vp.n, 0u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/fde-all-unfolds");
  {
    // f(X) = g(X,X) defines f; p(f(a)) becomes p(g(a,a)) under a new
    // number, the definition goes.
    FolClause *cls[2] = {
      cl1(pos(f2(L_EQ, f1(L_F, v(0)), f2(L_G, v(0), v(0))))),
      cl1(neg(f1(P_P, f1(L_F, k(L_A))))),
    };
    u8  role[2] = { VPP_AXIOM, VPP_GOAL };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    CHECK(vpp_fde_all(&vp));
    CHECK_EQ(vp.n, 1u);
    CHECK_EQ(vp.n_fde, 1u);
    CHECK(same(vp.u[0].c->lits[0].atom, f1(P_P, f2(L_G, k(L_A), k(L_A)))));
    CHECK_EQ(vp.u[0].num, 3u);
    CHECK_EQ(vp.u[0].role, (u8)VPP_GOAL);
    // From clause 1 by the definition, clause 0.
    CHECK_EQ(vp.u[0].rule, (u8)VPP_RULE_FDE);
    CHECK_EQ(vp.u[0].src, 1);
    CHECK_EQ(vp.u[0].ref_n, 1u);
    CHECK_EQ(vp.ref[vp.u[0].ref_off], 0);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/fde-all-cites-unfolded-definitions");
  {
    // g(X) = h(X), f(X) = g(g(X)): f's right side unfolds to h(h(X)), so
    // p(f(a)) -> p(h(h(a))) cites both definitions.
    FolClause *cls[3] = {
      cl1(pos(f2(L_EQ, f1(L_G, v(0)), f1(L_H, v(0))))),
      cl1(pos(f2(L_EQ, f1(L_F, v(0)), f1(L_G, f1(L_G, v(0)))))),
      cl1(neg(f1(P_P, f1(L_F, k(L_A))))),
    };
    u8  role[3] = { VPP_AXIOM, VPP_AXIOM, VPP_GOAL };
    Vpp vp;
    build(&vp, cls, role, NULL, 3);
    CHECK(vpp_fde_all(&vp));
    CHECK_EQ(vp.n, 1u);
    CHECK(same(vp.u[0].c->lits[0].atom, f1(P_P, f1(L_H, f1(L_H, k(L_A))))));
    CHECK_EQ(vp.u[0].src, 2);
    u8 cites[2] = { 0u, 0u };
    for (u32 i = 0; i < vp.u[0].ref_n; i++) {
      i32 r = vp.ref[vp.u[0].ref_off + i];
      CHECK(r == 0 || r == 1);
      if (r == 0 || r == 1) {
        cites[r] = 1u;
      }
    }
    CHECK(cites[0] && cites[1]);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/fde-unused-removes-unused");
  {
    // c = d defines c, used nowhere else: it goes.  h(X) = g(X) stays,
    // since p(h(b)) uses h, and returns to the front.  c = f(a) would be
    // no definition (Shell/FunctionDefinition.cpp:846).
    FolClause *cls[4] = {
      cl1(pos(f2(L_EQ, k(L_C), k(L_D)))),
      cl1(pos(f1(P_P, f1(L_H, k(L_B))))),
      cl1(pos(f2(L_EQ, f1(L_H, v(0)), f1(L_G, v(0))))),
      cl1(neg(f1(P_P, k(L_A)))),
    };
    u8  role[4] = { 0u, 0u, 0u, VPP_GOAL };
    Vpp vp;
    build(&vp, cls, role, NULL, 4);
    CHECK(vpp_fde_unused(&vp));
    CHECK_EQ(vp.n, 3u);
    CHECK_EQ(vp.n_fde, 1u);
    CHECK_EQ(vp.u[0].num, 3u);
    CHECK_EQ(vp.u[1].num, 2u);
    CHECK_EQ(vp.u[2].num, 4u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/tgt-ground-defines-goal-subterms");
  {
    // ~p(f(g(a))): g(a) = sF0, f(sF0) = sF1, goal ~p(sF1); the
    // definitions go in front, the latest first.
    FolClause *cls[2] = {
      cl1(pos(f1(P_P, v(0)))),
      cl1(neg(f1(P_P, f1(L_F, f1(L_G, k(L_A)))))),
    };
    u8  role[2] = { VPP_AXIOM, VPP_GOAL };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    CHECK(vpp_tgt(&vp, 1u));
    CHECK_EQ(vp.n, 4u);
    CHECK_EQ(vp.n_tgt, 2u);
    Term d1 = vp.u[0].c->lits[0].atom, d0 = vp.u[1].c->lits[0].atom;
    u32  s0 = term_ext(term_ctr_at(d0, 1)), s1 = term_ext(term_ctr_at(d1, 1));
    CHECK(same(d0, f2(L_EQ, f1(L_G, k(L_A)), k(s0))));
    CHECK(same(d1, f2(L_EQ, f1(L_F, k(s0)), k(s1))));
    CHECK_EQ(vp.u[1].num, 3u);
    CHECK_EQ(vp.u[0].num, 4u);
    CHECK_EQ(vp.u[0].role, (u8)VPP_AXIOM);
    CHECK(same(vp.u[3].c->lits[0].atom, f1(P_P, k(s1))));
    CHECK_EQ(vp.u[3].num, 5u);
    // The fold cites both definitions, the inner first; each definition
    // clause cites its own.
    CHECK_EQ(vp.nintro, 2u);
    CHECK(vp.intro[0].kind == VPP_INTRO_TGT && vp.intro[0].sym == s0 &&
          same(vp.intro[0].t, f1(L_G, k(L_A))));
    CHECK(vp.intro[1].sym == s1 && same(vp.intro[1].t, f1(L_F, k(s0))));
    CHECK_EQ(vp.u[3].rule, (u8)VPP_RULE_TGT);
    CHECK_EQ(vp.u[3].src, 1);
    CHECK_EQ(vp.u[3].ref_n, 2u);
    CHECK_EQ(vp.ref[vp.u[3].ref_off], -1);
    CHECK_EQ(vp.ref[vp.u[3].ref_off + 1u], -2);
    CHECK_EQ(vp.u[0].rule, (u8)VPP_RULE_TGT_DEF);
    CHECK_EQ(vp.u[0].src, -1);
    CHECK_EQ(vp.u[0].ref_n, 1u);
    CHECK_EQ(vp.ref[vp.u[0].ref_off], -2);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/tgt-walks-equation-sides-in-vampire-order");
  {
    // f(g(b), g(a)) != g(a): the parser builds g(a) before the left side,
    // so term sharing puts it first and its definition takes the first
    // symbol: g(a) = sF0, g(b) = sF1, f(sF1, sF0) = sF2.
    FolClause *cls[1] = {
      cl1(neg(f2(L_EQ, f2(L_F, f1(L_G, k(L_B)), f1(L_G, k(L_A))), f1(L_G, k(L_A))))),
    };
    u8  role[1] = { VPP_GOAL };
    Vpp vp;
    build(&vp, cls, role, NULL, 1);
    CHECK(vpp_tgt(&vp, 1u));
    CHECK_EQ(vp.n, 4u);
    CHECK_EQ(vp.nintro, 3u);
    CHECK(same(vp.intro[0].t, f1(L_G, k(L_A))));
    CHECK(same(vp.intro[1].t, f1(L_G, k(L_B))));
    CHECK(same(vp.intro[2].t, f2(L_F, k(vp.intro[1].sym), k(vp.intro[0].sym))));
    CHECK(same(vp.u[3].c->lits[0].atom,
               f2(L_EQ, k(vp.intro[2].sym), k(vp.intro[0].sym))));
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/tgt-reuse-cites-definitions");
  {
    // A second goal clause with f(g(a)) folds to sF1 through both
    // definitions.  Under tgt=full h(X) and f(X) get none (weight 2, not
    // over 1 variable + 1), g(f(X),X) gets sF2(X).
    FolClause *cls[3] = {
      cl1(neg(f1(P_P, f1(L_F, f1(L_G, k(L_A)))))),
      cl2(neg(f1(P_Q, f1(L_F, f1(L_G, k(L_A))))), pos(f1(P_R, f1(L_H, v(0))))),
      cl1(neg(f1(P_P, f2(L_G, f1(L_F, v(0)), v(0))))),
    };
    u8  role[3] = { VPP_GOAL, VPP_GOAL, VPP_GOAL };
    Vpp vp;
    build(&vp, cls, role, NULL, 3);
    CHECK(vpp_tgt(&vp, 0u));
    CHECK_EQ(vp.nintro, 3u);
    const VppUnit *g2 = NULL, *g3 = NULL;
    for (u32 i = 0; i < vp.n; i++) {
      if (vp.u[i].src == 1) {
        g2 = &vp.u[i];
      }
      if (vp.u[i].src == 2) {
        g3 = &vp.u[i];
      }
    }
    CHECK(g2 != NULL && g3 != NULL);
    if (g2 != NULL && g3 != NULL) {
      CHECK_EQ(g2->rule, (u8)VPP_RULE_TGT);
      CHECK_EQ(g2->ref_n, 2u);
      CHECK_EQ(vp.ref[g2->ref_off], -1);
      CHECK_EQ(vp.ref[g2->ref_off + 1u], -2);
      CHECK(same(g2->c->lits[1].atom, f1(P_R, f1(L_H, v(0)))));
      CHECK_EQ(g3->ref_n, 1u);
      CHECK_EQ(vp.ref[g3->ref_off], -3);
      CHECK_EQ(term_ext(vp.intro[2].t), L_G);
      CHECK_EQ(term_ctr_n(vp.intro[2].def), 1u);
    }
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/tgt-reuse-after-index-growth");
  {
    enum { DEFINITIONS = 80, GOALS = DEFINITIONS + 2 };
    FolClause *cls[GOALS];
    u8 role[GOALS];
    for (u32 i = 0; i < DEFINITIONS; i++) {
      cls[i] = cl1(neg(f1(P_P, f1(L_G, k(100u + i)))));
      role[i] = VPP_GOAL;
    }
    Term pair = f2(L_F, f1(L_G, k(100u + DEFINITIONS - 1u)), f1(L_G, k(100u)));
    cls[DEFINITIONS]     = cl1(neg(f1(P_P, pair)));
    cls[DEFINITIONS + 1] = cl1(neg(f1(P_Q, pair)));
    role[DEFINITIONS]     = VPP_GOAL;
    role[DEFINITIONS + 1] = VPP_GOAL;
    g_fresh_next = 1010u;
    Vpp vp;
    build(&vp, cls, role, NULL, GOALS);
    CHECK(vpp_tgt(&vp, 1u));
    CHECK_EQ(vp.nintro, DEFINITIONS + 1u);
    const VppUnit *reused = &vp.u[vp.n - 1u];
    CHECK_EQ(reused->src, DEFINITIONS + 1);
    CHECK_EQ(reused->rule, (u8)VPP_RULE_TGT);
    CHECK_EQ(reused->ref_n, 3u);
    if (reused->ref_n == 3u && vp.nintro == DEFINITIONS + 1u) {
      CHECK(same(reused->c->lits[0].atom, f1(P_Q, k(vp.intro[DEFINITIONS].sym))));
      CHECK_EQ(vp.ref[reused->ref_off], -DEFINITIONS);
      CHECK_EQ(vp.ref[reused->ref_off + 1u], -1);
      CHECK_EQ(vp.ref[reused->ref_off + 2u], -(DEFINITIONS + 1));
    }
    // With no earlier folds in the clause, a citation visits dependencies
    // in creation order even when their symbols occur in reverse order.
    VppTgt citation = {0};
    vpp_tgt_cite(&vp, &citation, DEFINITIONS);
    CHECK_EQ(citation.nuses, 3u);
    if (citation.nuses == 3u) {
      CHECK_EQ(citation.uses[0], -1);
      CHECK_EQ(citation.uses[1], -DEFINITIONS);
      CHECK_EQ(citation.uses[2], -(DEFINITIONS + 1));
    }
    free(citation.uses);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/sine-depth-limit");
  {
    // ~p(a) (goal) triggers p(X) | ~r(X) through p; that clause triggers
    // r(b) through r at depth 2; w(b), w2(b) make b general.
    for (u32 sd = 0u; sd <= 1u; sd++) {
      FolClause *cls[5] = {
        cl1(neg(f1(P_P, k(L_A)))),
        cl2(pos(f1(P_P, v(0))), neg(f1(P_R, v(0)))),
        cl1(pos(f1(P_R, k(L_B)))),
        cl1(pos(f1(P_W, k(L_B)))),
        cl1(pos(f1(P_W2, k(L_B)))),
      };
      u8     role[5] = { VPP_GOAL, 0u, 0u, 0u, 0u };
      u8     cand[5] = { 0u, 1u, 1u, 1u, 1u };
      VppCfg cfg = { .ss = 1u, .sd = sd, .st = 1.0f };
      Vpp    vp;
      build(&vp, cls, role, cand, 5);
      CHECK(vpp_sine(&vp, &cfg));
      CHECK_EQ(vp.n, sd == 1u ? 2u : 3u);
      CHECK_EQ(vp.u[0].num, 1u);
      CHECK_EQ(vp.u[1].num, 2u);
      if (sd == 0u) {
        CHECK_EQ(vp.u[2].num, 3u);
      }
      vpp_free(&vp);
    }
  }

  TEST_BEGIN("vpp/sine-selection-order");
  {
    // p occurs in four clauses and r and w in three. Repeating p in
    // clause 7 adds one occurrence. Empty clause 8 follows the search.
    const struct { float st; u32 sgt, sd, n, nums[8]; } cases[] = {
      {1.0f, 0u, 0u, 3u, {3, 7, 8}},
      {1.3f, 0u, 0u, 3u, {3, 7, 8}},
      {1.5f, 0u, 1u, 5u, {3, 7, 2, 1, 8}},
      {1.5f, 0u, 2u, 8u, {3, 7, 2, 1, 6, 5, 4, 8}},
      {1.0f, 4u, 0u, 8u, {3, 7, 2, 1, 6, 5, 4, 8}},
      {-1.0f, 0u, 0u, 8u, {3, 7, 2, 1, 6, 5, 4, 8}},
    };
    for (u32 j = 0u; j < sizeof cases / sizeof cases[0]; j++) {
      Term p = f1(P_P, v(0)), r = f1(P_R, v(0)), w = f1(P_W, v(0));
      FolClause *cls[] = {
        cl2(pos(p), neg(r)), cl2(pos(p), neg(w)), cl1(neg(f1(P_P, k(L_A)))),
        cl1(pos(r)), cl2(neg(w), pos(r)), cl2(neg(w), pos(w)),
        cl2(pos(p), pos(p)), fol_clause_new(0u), cl1(pos(f1(P_W2, v(0))))
      };
      u8 role[] = {0, 0, VPP_GOAL, 0, 0, 0, 0, 0, 0};
      u8 cand[] = {1, 1, 0, 1, 1, 1, 1, 1, 1};
      VppCfg cfg = {.ss = 1u, .sd = cases[j].sd, .st = cases[j].st, .sgt = cases[j].sgt};
      Vpp vp;
      build(&vp, cls, role, cand, 9);
      CHECK(vpp_sine(&vp, &cfg));
      CHECK_EQ(vp.n, cases[j].n);
      CHECK_EQ(vp.n_sine_out, 9u - cases[j].n);
      for (u32 i = 0u; i < vp.n && i < cases[j].n; i++) {
        CHECK_EQ(vp.u[i].num, cases[j].nums[i]);
        CHECK_EQ(vp.u[i].src, (i32)cases[j].nums[i] - 1);
      }
      vpp_free(&vp);
    }
  }

  TEST_BEGIN("vpp/sine-counts-declared-symbols-first");
  {
    // The goal's symbols are visited by number: p before r as the clauses
    // name them, after it when r is declared first.
    for (u32 declared = 0u; declared < 2u; declared++) {
      if (declared) {
        vpp_declare(P_W, 1u);
        vpp_declare(P_R, 1u);
        vpp_declare(L_A, 0u);
        vpp_declare(P_P, 1u);
      }
      Term a = k(L_A);
      FolClause *cls[] = {cl1(pos(f1(P_P, v(0)))), cl1(pos(f1(P_R, v(0)))),
                          cl2(neg(f1(P_P, a)), neg(f1(P_R, a)))};
      u8 role[] = {0, 0, VPP_GOAL}, cand[] = {1, 1, 0};
      VppCfg cfg = {.ss = 1u, .st = 1.0f};
      Vpp vp;
      build(&vp, cls, role, cand, 3);
      CHECK_EQ(vp.vnum[P_P], declared ? 4u : 2u);
      CHECK_EQ(vp.vnum[P_R], 3u);
      CHECK(vpp_sine(&vp, &cfg));
      CHECK_EQ(vp.n, 3u);
      if (vp.n == 3u) {
        CHECK_EQ(vp.u[0].num, 3u);
        CHECK_EQ(vp.u[1].num, declared ? 2u : 1u);
        CHECK_EQ(vp.u[2].num, declared ? 1u : 2u);
      }
      vpp_free(&vp);
    }
    g_vpp_ndeclared = 0u;
  }

  TEST_BEGIN("vpp/sine-symbol-allocation-failure");
  {
    FolClause *cls[] = {cl1(pos(f1(P_P, v(0)))), cl1(neg(f1(P_P, k(L_A))))};
    u8 role[] = {VPP_AXIOM, VPP_GOAL};
    u8 cand[] = {1u, 0u};
    VppCfg cfg = {.ss = 1u, .st = 1.0f};
    Vpp vp;
    build(&vp, cls, role, cand, 2);
    fail_next_buffer = 1u;
    CHECK(!vpp_sine(&vp, &cfg));
    CHECK_EQ(fail_next_buffer, 0u);
    CHECK_EQ(vp.n, 2u);
    CHECK_EQ(vp.u[0].num, 1u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/sine-repeated-selection");
  {
    FolClause *cls[] = {
      cl1(neg(f1(P_P, k(L_A)))), cl2(pos(f1(P_P, v(0))), neg(f1(P_R, v(0)))),
      cl1(pos(f1(P_R, k(L_B)))), cl1(pos(f1(P_W, k(L_B)))),
      cl1(pos(f1(P_W2, k(L_B)))), cl1(pos(f1(P_Q, k(L_C))))
    };
    u8 role[] = {VPP_GOAL, 0, 0, 0, 0, 0}, cand[] = {0, 1, 1, 1, 1, 1};
    VppSineCache cache = {0};
    VppSyms *syms = NULL;
    for (u32 j = 0u; j < 5u; j++) {
      VppCfg cfg = {.ss = 1u, .sd = j == 0u ? 1u : 0u, .st = j == 1u ? -1.0f : 1.0f};
      cand[5] = j == 3u ? 0u : 1u;
      role[5] = j == 3u ? VPP_ASSUMPTION : VPP_AXIOM;
      Vpp ref, vp;
      CHECK(vpp_build(&ref, cls, role, cand, NULL, 6, &HOOKS));
      CHECK(vpp_sine(&ref, &cfg));
      CHECK(vpp_sine_build(&cache, &vp, cls, role, cand, 6, &HOOKS, &cfg));
      if (j == 0u) {
        syms = cache.index.syms;
      }
      CHECK(cache.index.syms == syms);
      CHECK_EQ(vp.n, ref.n);
      CHECK_EQ(vp.n_sine_out, ref.n_sine_out);
      CHECK_EQ(vp.num_next, 7u);
      CHECK_EQ(vp.vnum[P_Q], ref.vnum[P_Q]);
      CHECK_EQ(vp.ids.n, ref.ids.n);
      CHECK_EQ(vp.vnum[99], 0u);
      for (u32 i = 0u; i < ref.n && i < vp.n; i++) {
        CHECK_EQ(vp.u[i].num, ref.u[i].num);
        CHECK_EQ(vp.u[i].src, ref.u[i].src);
        CHECK_EQ(vp.u[i].role, ref.u[i].role);
        CHECK(vp.u[i].c != cls[vp.u[i].src]);
        CHECK_EQ(vp.u[i].c->lits[0].atom, ref.u[i].c->lits[0].atom);
      }
      vp.u[0].c->lits[0].atom = k(L_C);
      vpp_tid(&vp, k(99));
      vpp_free(&vp);
      vpp_free(&ref);
    }
    VppCfg cfg = {.ss = 1u, .st = 1.0f};
    Vpp vp;
    fail_next_buffer = 1u;
    CHECK(!vpp_sine_build(&cache, &vp, cls, role, cand, 6, &HOOKS, &cfg));
    vpp_free(&vp);
    CHECK(vpp_sine_build(&cache, &vp, cls, role, cand, 6, &HOOKS, &cfg));
    CHECK_EQ(vp.n, 3u);
    vpp_free(&vp);
    vpp_sine_cache_free(&cache);
    CHECK(cache.index.syms == NULL);
    for (u32 i = 0u; i < 6u; i++) {
      fol_clause_free(cls[i]);
    }
  }

  TEST_BEGIN("vpp/sine-levels");
  {
    // ~p(a) (goal); p(X) | ~q(X); q(b); r(c); q(X) | ~w(X); w(d).
    // Generality: q 3, p 2, w 2, the constants 1.  Strict, threshold 0:
    // only p(X) | ~q(X) (least general p) is reached.  Threshold 3 makes
    // every symbol trigger: q reaches q(b) and q(X) | ~w(X) in round 2,
    // w then w(d) in round 3; r(c) stays unreached.  Tolerance 1.5 adds
    // q to the triggers of p(X) | ~q(X) and q(X) | ~w(X) only; an
    // unlimited one gives threshold 3's levels.  A clause keep leaves out
    // takes no part.
    struct { float st; u32 sgt; u8 drop1; u8 want[6]; } cases[] = {
      { 1.0f,  0u, 0u, { 0u, 1u, 255u, 255u, 255u, 255u } },
      { 1.0f,  3u, 0u, { 0u, 1u, 2u, 255u, 2u, 3u } },
      { 1.5f,  0u, 0u, { 0u, 1u, 255u, 255u, 2u, 255u } },
      { -1.0f, 0u, 0u, { 0u, 1u, 2u, 255u, 2u, 3u } },
      { 1.0f,  3u, 1u, { 0u, 255u, 255u, 255u, 255u, 255u } },
    };
    for (u32 t = 0; t < sizeof cases / sizeof cases[0]; t++) {
      FolClause *cls[6] = {
        cl1(neg(f1(P_P, k(L_A)))),
        cl2(pos(f1(P_P, v(0))), neg(f1(P_Q, v(0)))),
        cl1(pos(f1(P_Q, k(L_B)))),
        cl1(pos(f1(P_R, k(L_C)))),
        cl2(pos(f1(P_Q, v(0))), neg(f1(P_W, v(0)))),
        cl1(pos(f1(P_W, k(L_D)))),
      };
      u8  role[6] = { VPP_GOAL, 0u, 0u, 0u, 0u, 0u };
      u8  keep[6] = { 1u, 0u, 1u, 1u, 1u, 1u };
      u8 *lv = vpp_sine_levels(cls, role, cases[t].drop1 ? keep : NULL, 6,
                               cases[t].st, cases[t].sgt);
      CHECK(lv != NULL);
      for (u32 i = 0; lv != NULL && i < 6u; i++) {
        CHECK_EQ(lv[i], cases[t].want[i]);
      }
      free(lv);
      for (u32 i = 0; i < 6u; i++) {
        fol_clause_free(cls[i]);
      }
    }
    // Equality is a symbol: in q(X) | X = b it is the least general one
    // (one clause; q is in two, b in three), and no reached clause has
    // it, so the clause stays unreached although q is reached through
    // p(X) | ~q(X).
    FolClause *ec[5] = {
      cl1(neg(f1(P_P, k(L_A)))),
      cl2(pos(f1(P_P, v(0))), neg(f1(P_Q, v(0)))),
      cl2(pos(f1(P_Q, v(0))), pos(f2(L_EQ, v(0), k(L_B)))),
      cl1(pos(f1(P_R, k(L_B)))),
      cl1(pos(f1(P_W, k(L_B)))),
    };
    u8  erole[5] = { VPP_GOAL, 0u, 0u, 0u, 0u };
    u8 *elv = vpp_sine_levels(ec, erole, NULL, 5, 1.0f, 0u);
    CHECK(elv != NULL && elv[0] == 0u && elv[1] == 1u && elv[2] == 255u);
    free(elv);
    for (u32 i = 0; i < 5u; i++) {
      fol_clause_free(ec[i]);
    }
  }

  TEST_BEGIN("vpp/entry-simplification-order");
  {
    // Every unit repeats a literal.  Under sos the axiom is simplified at
    // once, the others off the _newClauses stack, the last one first;
    // then the axiom comes first, the rest by number.  q(a) | a != a
    // loses its trivial inequality too, in a second step.
    for (u8 sos = 0u; sos <= 1u; sos++) {
      // p(a) | p(a);  q(b) | a = b | b = a;  q(a) | a != a | q(a)
      FolClause *c1 = fol_clause_new(3);
      c1->lits[0] = pos(f1(P_Q, k(L_B)));
      c1->lits[1] = pos(f2(L_EQ, k(L_A), k(L_B)));
      c1->lits[2] = pos(f2(L_EQ, k(L_B), k(L_A)));
      FolClause *c2 = fol_clause_new(3);
      c2->lits[0] = pos(f1(P_Q, k(L_A)));
      c2->lits[1] = neg(f2(L_EQ, k(L_A), k(L_A)));
      c2->lits[2] = pos(f1(P_Q, k(L_A)));
      FolClause *cls[3] = { cl2(pos(f1(P_P, k(L_A))), pos(f1(P_P, k(L_A)))), c1, c2 };
      u8  role[3] = { VPP_AXIOM, VPP_GOAL, VPP_GOAL };
      Vpp vp;
      build(&vp, cls, role, NULL, 3);
      CHECK(vpp_order_for_engine(&vp, sos));
      CHECK_EQ(vp.n, 3u);
      CHECK_EQ(vp.n_entry, 4u);
      if (sos) {
        CHECK(same(vp.u[0].c->lits[0].atom, f1(P_P, k(L_A))));
        CHECK_EQ(vp.u[0].num, 4u);
        CHECK_EQ(vp.u[1].c->n_lits, 1u);
        CHECK_EQ(vp.u[1].num, 6u);
        CHECK_EQ(vp.u[2].c->n_lits, 2u);
        CHECK_EQ(vp.u[2].num, 7u);
      } else {
        CHECK_EQ(vp.u[0].c->n_lits, 1u);
        CHECK(same(vp.u[0].c->lits[0].atom, f1(P_Q, k(L_A))));
        CHECK_EQ(vp.u[0].num, 5u);
        CHECK_EQ(vp.u[1].num, 6u);
        CHECK_EQ(vp.u[2].num, 7u);
        CHECK(same(vp.u[2].c->lits[0].atom, f1(P_P, k(L_A))));
      }
      vpp_free(&vp);
    }
  }

  TEST_BEGIN("vpp/blocked-clauses");
  {
    static const VppCfg BCE = {.bce = 1u};
    u8  role[4] = {0u, 0u, 0u, 0u};
    Vpp vp;
    // p(X) | q(X) against ~p(X) | ~q(X): both go, r(a) after its own check.
    FolClause *both[] = {cl2(pos(f1(P_P, v(0))), pos(f1(P_Q, v(0)))),
                         cl2(neg(f1(P_P, v(0))), neg(f1(P_Q, v(0)))),
                         cl1(pos(f1(P_R, k(L_A))))};
    build(&vp, both, role, NULL, 3);
    CHECK(vpp_run(&vp, &BCE));
    CHECK_EQ(vp.n, 0u);
    CHECK_EQ(vp.n_bce, 3u);
    vpp_free(&vp);
    // A refutable pair stays, whatever else goes, and keeps its numbers.
    FolClause *core[] = {cl2(pos(f1(P_R, v(0))), pos(f1(P_Q, v(0)))), cl1(pos(f1(P_P, k(L_A)))),
                         cl1(neg(f1(P_P, v(0))))};
    build(&vp, core, role, NULL, 3);
    CHECK(vpp_run(&vp, &BCE));
    CHECK_EQ(vp.n, 2u);
    CHECK_EQ(vp.u[0].num, 2u);
    CHECK_EQ(vp.u[1].num, 3u);
    vpp_free(&vp);
    // Each clause waits for the next to go: w is pure, then r, then p.
    FolClause *t3 = fol_clause_new(3);
    t3->lits[0] = pos(f1(P_P, k(L_A)));
    t3->lits[1] = pos(f1(P_Q, v(0)));
    t3->lits[2] = neg(f1(P_Q, v(0)));
    FolClause *chain[] = {t3, cl2(neg(f1(P_P, v(0))), pos(f1(P_R, v(0)))),
                          cl2(neg(f1(P_R, v(0))), pos(f1(P_W, v(0))))};
    build(&vp, chain, role, NULL, 3);
    CHECK(vpp_run(&vp, &BCE));
    CHECK_EQ(vp.n, 0u);
    vpp_free(&vp);
    // Without an equation p(a) and ~p(b) do not meet; with a = b they do.
    FolClause *apart[] = {cl1(pos(f1(P_P, k(L_A)))), cl1(neg(f1(P_P, k(L_B))))};
    build(&vp, apart, role, NULL, 2);
    CHECK(vpp_run(&vp, &BCE));
    CHECK_EQ(vp.n, 0u);
    vpp_free(&vp);
    FolClause *equal[] = {cl1(pos(f1(P_P, k(L_A)))), cl1(neg(f1(P_P, k(L_B)))),
                          cl1(pos(f2(L_EQ, k(L_A), k(L_B))))};
    build(&vp, equal, role, NULL, 3);
    CHECK(vpp_run(&vp, &BCE));
    CHECK_EQ(vp.n, 3u);
    vpp_free(&vp);
    // Under equality the arguments may be any terms.
    FolClause *deep[] = {cl2(pos(f1(P_P, f1(L_F, v(0)))), pos(f1(P_Q, f1(L_F, v(0))))),
                         cl2(neg(f1(P_P, v(3))), neg(f1(P_Q, v(3)))),
                         cl1(pos(f2(L_EQ, k(L_A), k(L_B))))};
    build(&vp, deep, role, NULL, 3);
    CHECK(vpp_run(&vp, &BCE));
    CHECK_EQ(vp.n, 1u);
    CHECK_EQ(vp.u[0].num, 3u);
    vpp_free(&vp);
  }

  TEST_BEGIN("vpp/blocked-clauses-keep-satisfiability");
  {
    // Random clauses over p, q, r, two constants and three variables, with
    // and without equations.  Without functions a set has a model exactly
    // when it has one with at most as many elements as constants.
    u32 seed = 2017u, removed = 0u, open = 0u, closed = 0u;
    for (u32 round = 0u; round < 6000u; round++) {
      u32        n = 3u + cnf_shuffle_pick(&seed, 6u);
      u8         eqs = round & 1u, role[8] = {0u};
      FolClause *cls[8];
      for (u32 i = 0u; i < n; i++) {
        u32 m = 1u + cnf_shuffle_pick(&seed, 3u);
        cls[i] = fol_clause_new(m);
        for (u32 j = 0u; j < m; j++) {
          Term t[2];
          for (u32 q = 0u; q < 2u; q++) {
            u32 pick = cnf_shuffle_pick(&seed, 5u);
            t[q] = pick < 2u ? k(L_A + pick) : v(pick - 2u);
          }
          u32 lab = cnf_shuffle_pick(&seed, eqs ? 4u : 3u);
          cls[i]->lits[j].atom = lab == 3u ? f2(L_EQ, t[0], t[1])
                               : lab == 2u ? f2(P_R, t[0], t[1]) : f1(P_P + lab, t[0]);
          cls[i]->lits[j].sign = (u8)cnf_shuffle_pick(&seed, 2u);
        }
      }
      Vpp vp;
      build(&vp, cls, role, NULL, (int)n);
      u8 before = has_model(&vp);
      CHECK(vpp_run(&vp, &(VppCfg){.bce = 1u}));
      u8 after = has_model(&vp);
      CHECK_EQ(before, after);
      removed += vp.n_bce;
      open += before && vp.n > 0u;
      closed += !before;
      vpp_free(&vp);
    }
    CHECK(removed > 3000u);
    CHECK(open > 300u);
    CHECK(closed > 300u);
  }

  TEST_BEGIN("vpp/eq-sides-follow-term-order");
  {
    // b = f(a): f(a) was built first in an earlier clause, so it is arg0.
    FolClause *cls[2] = {
      cl1(pos(f1(P_P, f1(L_F, k(L_A))))),
      cl1(neg(f2(L_EQ, k(L_B), f1(L_F, k(L_A))))),
    };
    u8  role[2] = { 0u, 0u };
    Vpp vp;
    build(&vp, cls, role, NULL, 2);
    Term a0, a1;
    vpp_eq_sides(&vp, vp.u[1].c->lits[0].atom, &a0, &a1);
    CHECK(same(a0, f1(L_F, k(L_A))));
    CHECK(same(a1, k(L_B)));
    vpp_free(&vp);
  }

  TEST_REPORT();
}
