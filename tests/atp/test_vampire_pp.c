// test_vampire_pp.c -- Vampire's preprocessing of a clause set
// (tools/atp_cli/vampire_pp.c): each step's result, unit list order and
// clause numbers on small inputs.

#include "../../src/thvm.c"
#include "../../tools/atp_cli/vampire_pp.c"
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

int main(void) {
  thvm_init();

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
    vpp_sort_by_number(&vp);
    CHECK_EQ(vp.u[0].num, 2u);
    CHECK_EQ(vp.u[2].num, 4u);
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
