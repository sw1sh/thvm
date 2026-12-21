#include "../../src/thvm.c"
#include "../test.h"

static Term ur_app(u32 lab, Term x) {
  return term_new_ctr(lab, &x, 1u);
}

static Term ur_pair(u32 lab, Term x, Term y) {
  Term args[] = {x, y};
  return term_new_ctr(lab, args, 2u);
}

// CSR311_1 f185/f186. Keep the two parents' X variables apart.
// f(sk(X,E)) = X | ~r(E,X), a != f(Y) gives ~r(E,a).
static void ur_direction(u8 backward, u8 mode, u32 label, u8 reversed, u8 valid) {
  CnfState *s = cnf_init(16);
  cnf_set_urr(s, mode);
  s->urr_sym = 1u;
  cnf_set_no_br(s, 1u);
  cnf_set_retain_dead(s);
  Term a = term_new_ctr(10u, NULL, 0u);
  Term x = mk_v(0u), e = mk_v(1u);
  Term f = ur_app(11u, ur_pair(12u, x, e));
  Term g = ur_app(11u, valid ? x : a);
  FolClause *side = fol_clause_new(1u);
  FolClause *base = fol_clause_new(2u);
  side->lits[0] = (FolLit){reversed ? ur_pair(label, a, g) : ur_pair(label, g, a), 1u};
  base->lits[0] = (FolLit){ur_pair(label, f, x), 0u};
  base->lits[1] = (FolLit){ur_pair(13u, e, x), 1u};
  CHECK_EQ(cnf_add_active_axiom(s, backward ? base : side), 0);
  CHECK_EQ(cnf_add_clause(s, backward ? side : base), 1);
  cnf_gen_urr(s, 1u);
  u8 expect = mode >= 2u && valid && (!reversed || (mode == 3u && fol_label_is_eq(label)));
  CHECK_EQ(s->status, ATP_RUNNING);
  CHECK_EQ(s->n, 2u + expect);
  if (s->n == 3u) {
    const FolClause *res = cnf_clause_at(s, 2u);
    CHECK(res && res->n_lits == 1u && res->lits[0].sign &&
          kbo_eq(res->lits[0].atom, ur_pair(13u, mk_v(0u), a)));
    CHECK_EQ(s->trace[2].rule, FOL_INF_RESOLVE);
    CHECK_EQ(s->trace[2].parent_a, backward ? 0u : 1u);
    CHECK_EQ(s->trace[2].parent_b, backward ? 1u : 0u);
  }
  cnf_free(s);
}

static void ur_compare_unit(void) {
  TEST_BEGIN("fol/urr-apply-and-renumber");
  CnfState *s = cnf_init(16);
  Term a = term_new_ctr(10u, NULL, 0u);
  Term b = term_new_ctr(11u, NULL, 0u);
  Term x = mk_v(0u), y = mk_v(1u);
  Term xy = ur_pair(13u, x, y);
  Term terms[] = {x, y, a, b, ur_app(12u, x), ur_app(12u, a), xy, ur_pair(13u, y, x)};
  for (u32 code = 0u; code < 4096u; code++) {
    Term left  = ur_pair(14u, terms[code & 7u], terms[(code >> 3u) & 7u]);
    Term right = ur_pair(14u, terms[(code >> 6u) & 7u], terms[code >> 9u]);
    FolLit from[] = {{ur_app(15u, y), 0u}, {left, 1u}, {ur_pair(16u, xy, xy), 1u}};
    FolLit unit[] = {{right, 0u}};
    FolClause base = {from, 3u}, side = {unit, 1u};
    u64 mark = HEAP_NEXT;
    FolClause *out = fol_resolve_unit(s, &base, 1u, &side, FOL_NO_PARENT);
    if (!out) {
      CHECK_EQ(HEAP_NEXT, mark);
    }
    FolClause *want = fol_resolve(&base, 1u, &side, 0u);
    fol_clause_canon_vars(want);
    CHECK_EQ(out != NULL, want != NULL);
    if (out && want) {
      CHECK_EQ(out->n_lits, 2u);
      CHECK(!out->lits[0].sign && out->lits[1].sign);
      CHECK(kbo_eq(out->lits[0].atom, want->lits[0].atom));
      CHECK(kbo_eq(out->lits[1].atom, want->lits[1].atom));
    }
    fol_clause_free(out);
    fol_clause_free(want);
    HEAP_NEXT = mark;
  }
  CHECK_EQ(s->status, ATP_RUNNING);

  TEST_BEGIN("fol/urr-shared-unit-arguments");
  Term shared = x;
  for (u32 i = 0u; i < 16u; i++) {
    shared = ur_pair(12u, shared, shared);
  }
  FolLit from[] = {{ur_app(13u, x), 1u}, {ur_pair(14u, y, x), 0u}, {ur_app(15u, x), 0u}};
  FolLit unit[] = {{ur_app(13u, shared), 0u}};
  FolClause base = {from, 3u}, side = {unit, 1u};
  u64 mark = HEAP_NEXT;
  FolClause *out = fol_resolve_unit(s, &base, 0u, &side, FOL_NO_PARENT);
  CHECK(out != NULL);
  CHECK(HEAP_NEXT - mark < 160u);
  if (out) {
    Term root = term_ctr_at(out->lits[0].atom, 1u);
    CHECK_EQ(root, term_ctr_at(out->lits[1].atom, 0u));
    CHECK_EQ(term_ctr_at(out->lits[0].atom, 0u), x);
    for (u32 i = 0u; i < 16u; i++) {
      CHECK_EQ(term_ctr_at(root, 0u), term_ctr_at(root, 1u));
      root = term_ctr_at(root, 0u);
    }
    CHECK_EQ(root, y);
  }
  fol_clause_free(out);

  TEST_BEGIN("fol/urr-ordinary-shared-unit-arguments");
  CnfUrrUnit pivot;
  u32 tries = 2u;
  CHECK(!s->proxy_only);
  mark = HEAP_NEXT;
  out = cnf_urr_resolve(s, &base, 0u, &side, FOL_NO_PARENT, &pivot, &tries);
  CHECK_EQ(tries, 1u);
  CHECK(HEAP_NEXT - mark < 160u);
  CHECK(out && out->n_lits == 2u);
  if (out && out->n_lits == 2u) {
    Term left = term_ctr_at(out->lits[0].atom, 1u);
    CHECK_EQ(left, term_ctr_at(out->lits[1].atom, 0u));
    CHECK_EQ(term_ctr_at(out->lits[0].atom, 0u), x);
    for (u32 i = 0u; i < 16u; i++) {
      CHECK_EQ(term_ctr_at(left, 0u), term_ctr_at(left, 1u));
      left = term_ctr_at(left, 0u);
    }
    CHECK_EQ(left, y);
  }
  cnf_urr_release(&pivot);
  fol_clause_free(out);

  TEST_BEGIN("fol/urr-deadline-before-unit-pivot");
  g_cnf_wall_deadline_us = 1u;
  g_cnf_late_tick = 255u;
  mark = HEAP_NEXT;
  out = cnf_urr_resolve(s, &base, 0u, &side, FOL_NO_PARENT, &pivot, &tries);
  CHECK(!out && s->status == ATP_ABORTED && g_cnf_late);
  CHECK_EQ(HEAP_NEXT, mark);
  CHECK_EQ(tries, 1u);
  cnf_urr_release(&pivot);
  fol_clause_free(out);
  cnf_set_wall_deadline(0.0);
  cnf_free(s);
  s = cnf_init(16);

  TEST_BEGIN("fol/urr-disjoint-large-variable-banks");
  for (u32 id = FOL_RENAME_OFFSET; id < FOL_MAX_VAR; id++) {
    Term u = mk_v(id), v = mk_v(id - FOL_RENAME_OFFSET);
    FolLit lhs[] = {{ur_app(13u, u), 1u}, {ur_pair(14u, x, u), 0u}};
    FolLit rhs[] = {{ur_app(13u, ur_app(15u, v)), 0u}};
    FolClause large = {lhs, 2u}, positive = {rhs, 1u};
    out = fol_resolve_unit(s, &large, 0u, &positive, FOL_NO_PARENT);
    CHECK(out != NULL);
    if (out) {
      CHECK(kbo_eq(out->lits[0].atom, ur_pair(14u, x, ur_app(15u, y))));
    }
    fol_clause_free(out);
  }
  CHECK_EQ(s->status, ATP_RUNNING);
  cnf_free(s);
}

int main(void) {
  thvm_init();
  ur_compare_unit();
  fol_set_tyeq_range(20u, 22u);
  TEST_BEGIN("fol/urr-opposite-equation");
  for (u8 backward = 0u; backward <= 1u; backward++) {
    for (u8 mode = 0u; mode <= 3u; mode++) {
      ur_direction(backward, mode, FOL_LAB_EQ, 1u, 1u);
    }
    ur_direction(backward, 3u, FOL_LAB_EQ, 0u, 1u);
    ur_direction(backward, 3u, FOL_LAB_EQ, 1u, 0u);
    ur_direction(backward, 3u, 20u, 1u, 1u);
    ur_direction(backward, 3u, 22u, 1u, 1u);
  }

  TEST_BEGIN("fol/urr-opposite-budget");
  CnfState *s = cnf_init(16);
  cnf_set_urr(s, 3u);
  Term a = term_new_ctr(10u, NULL, 0u);
  Term b = term_new_ctr(11u, NULL, 0u);
  Term x = mk_v(0u);
  // Same outer symbol on both sides. Only a full unification discovers
  // that the first orientation fails. A partial substitution must not leak.
  FolLit from[] = {{ur_pair(20u, ur_pair(12u, x, a), ur_pair(12u, b, b)), 0u},
                   {ur_app(13u, x), 0u}};
  FolLit unit[] = {{ur_pair(20u, ur_pair(12u, b, b), ur_pair(12u, a, a)), 1u}};
  FolClause base = {from, 2u}, side = {unit, 1u};
  CnfUrrUnit ordinary;
  u32 remaining = 2u;
  CHECK(!cnf_urr_resolve(s, &base, 0u, &side, 0u, &ordinary, &remaining));
  CHECK_EQ(remaining, 1u);
  cnf_urr_release(&ordinary);
  s->urr_sym = 1u;
  for (u32 budget = 1u; budget <= 2u; budget++) {
    u32 tries = budget;
    CnfUrrUnit u;
    FolClause *out = cnf_urr_resolve(s, &base, 0u, &side, 0u, &u, &tries);
    CHECK_EQ(tries, 0u);
    CHECK_EQ(out != NULL, budget == 2u);
    if (out) {
      CHECK(out->n_lits == 1u && !out->lits[0].sign && kbo_eq(out->lits[0].atom, ur_app(13u, a)));
    }
    fol_clause_free(out);
    cnf_urr_release(&u);
  }
  unit[0].atom = ur_pair(21u, ur_pair(12u, b, b), ur_pair(12u, a, a));
  CnfUrrUnit u;
  u32 tries = 2u;
  FolClause *out = cnf_urr_resolve(s, &base, 0u, &side, 0u, &u, &tries);
  CHECK(!out);
  fol_clause_free(out);
  cnf_urr_release(&u);
  cnf_free(s);
  fol_set_tyeq_range(0u, 0u);
  thvm_free();
  TEST_REPORT();
}
