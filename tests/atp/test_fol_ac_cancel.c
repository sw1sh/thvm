#include "../../src/thvm.c"
#include "../test.h"

enum { AC_OP = 16384, AC_REL = 54 };

static Term node(u32 label, Term a, Term b) {
  Term args[] = {a, b};
  return term_new_ctr(label, args, 2u);
}

static Term mul(Term a, Term b) {
  return node(AC_OP, a, b);
}

static Term rel(Term a, Term b) {
  return node(AC_REL, a, b);
}

static Term atom(u32 label) {
  return term_new_ctr(label, NULL, 0u);
}

static void add(CnfState *s, Term t, u8 neg) {
  FolClause *c = fol_clause_new(1u);
  c->lits[0] = (FolLit){.atom = t, .sign = neg};
  u32 id = s->n;
  CHECK_EQ(cnf_add_clause(s, c), id);
}

static CnfState *problem(Term pos, Term neg, u8 reverse) {
  CnfState *s = cnf_init(50u);
  CHECK_EQ(s->ac_cancel, 0u);
  cnf_set_sup(s, 1u);
  cnf_set_retain_dead(s);
  Term x = mk_v(0), y = mk_v(1), z = mk_v(2);
  Term a = mul(mul(x, y), z), b = mul(x, mul(y, z));
  add(s, node(0u, reverse ? b : a, reverse ? a : b), 0u);
  add(s, node(0u, mul(x, y), mul(y, x)), 0u);
  add(s, pos, 0u);
  add(s, neg, 1u);
  return s;
}

static void check_case(Term pos, Term neg, int prove) {
  for (u32 given = 2u; given <= 3u; given++) {
    for (u8 reverse = 0u; reverse < 2u; reverse++) {
      CnfState *s = problem(pos, neg, reverse);
      cnf_ac_cancel(s, given);
      CHECK_EQ(s->status, prove ? ATP_PROVED : ATP_RUNNING);
      if (!prove) {
        CHECK_EQ(s->n, 4u);
      } else if (s->n > 4u) {
        u32 prev = 2u;
        for (u32 i = 4u; i + 1u < s->n; i++) {
          CHECK_EQ(s->trace[i].rule, FOL_INF_PARAMOD);
          CHECK(s->trace[i].parent_a <= 1u);
          CHECK_EQ(s->trace[i].parent_b, prev);
          CHECK(s->clauses[i] == NULL);
          CHECK(s->corpse[i] && s->corpse[i]->n_lits == 1u);
          CHECK_EQ(s->cassume[i], 0u);
          prev = i;
        }
        CHECK(prev != 2u);
        CHECK_EQ(s->trace[s->n - 1u].rule, FOL_INF_RESOLVE);
        CHECK_EQ(s->trace[s->n - 1u].parent_a, prev);
        CHECK_EQ(s->trace[s->n - 1u].parent_b, 3u);
        CHECK_EQ(s->clauses[s->n - 1u]->n_lits, 0u);
      }
      cnf_free(s);
    }
  }
}

int main(void) {
  thvm_init();
  Term a = atom(1), b = atom(2), c = atom(3);
  Term x = mk_v(0), y = mk_v(1);
  Term u = atom(4), v = atom(5), t = node(9u, a, b);
  Term p = atom(6), q = atom(7), k = atom(8);
  Term pos = rel(mul(b, a), mul(b, c));
  Term neg = rel(mul(a, x), mul(c, x));
  TEST_BEGIN("fol/ac-cancel/order-and-bracketing");
  check_case(pos, neg, 1);
  check_case(rel(mul(mul(u, a), v), mul(v, mul(u, c))), neg, 1);
  Term four = rel(mul(mul(p, a), mul(b, q)), mul(p, mul(c, q)));
  check_case(four, rel(mul(mul(a, b), x), mul(c, x)), 1);
  check_case(four, rel(mul(a, mul(b, x)), mul(c, x)), 1);
  check_case(rel(mul(mul(mul(a, b), u), v), mul(c, mul(u, v))),
             rel(mul(mul(a, b), x), mul(c, x)), 1);

  TEST_BEGIN("fol/ac-cancel/multiplicity-and-bounds");
  Term five = mul(mul(mul(a, t), b), mul(t, u));
  Term pattern = rel(mul(a, mul(b, x)), mul(c, x));
  check_case(rel(five, mul(mul(mul(u, c), t), t)), pattern, 1);
  check_case(rel(five, mul(mul(mul(u, c), t), u)), pattern, 0);
  check_case(rel(five, mul(mul(u, c), t)), pattern, 0);
  Term left = mul(mul(mul(mul(mul(mul(mul(t, q), p), v), u), k), b), a);
  Term right = mul(c, mul(b, mul(k, mul(u, mul(v, mul(p, mul(q, t)))))));
  check_case(rel(left, right), neg, 1);
  check_case(rel(mul(left, b), mul(right, b)), neg, 0);
  check_case(rel(mul(b, a), mul(b, c)), rel(mul(b, mul(a, x)), mul(b, mul(c, x))), 0);
  check_case(pos, rel(mul(a, x), mul(c, y)), 0);
  check_case(pos, rel(mul(x, a), mul(x, c)), 0);
  check_case(pos, rel(mul(node(9u, a, x), x), mul(c, x)), 0);
  check_case(pos, rel(mul(a, x), node(AC_OP + 1u, c, x)), 0);
  check_case(rel(mul(x, a), mul(x, c)), neg, 0);

  TEST_BEGIN("fol/ac-cancel/premises");
  for (u32 mode = 0u; mode < 14u; mode++) {
    CnfState *s = problem(pos, neg, 0u);
    switch (mode) {
      case 0: case 1: case 2: case 3: s->cassume[mode] = 1u; break;
      case 4: case 5: case 6: case 7: s->cstale[mode - 4u] = 1u; break;
      case 8: s->clauses[1]->lits[0].sign = 1u; break;
      case 9: s->clauses[0]->lits[0].atom = node(0u, mul(x, y), mul(y, x)); break;
      case 10: s->clauses[1]->lits[0].atom = node(0u, mul(x, y), mul(y, y)); break;
      case 11: s->sos_on = 1u; break;
      case 12: s->step = 256u; break;
      case 13: cnf_set_sup(s, 0u); break;
    }
    cnf_ac_cancel(s, 2u);
    CHECK_EQ(s->status, ATP_RUNNING);
    CHECK_EQ(s->n, 4u);
    cnf_free(s);
  }
  thvm_free();
  TEST_REPORT();
}
