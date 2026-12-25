#define ATP_SHORTEN_DISCOVER
#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

static Term tree(const char *s) {
  Term t = {0};
  require(!*parse(s, &t));
  return t;
}

static void check_context(void) {
  Term  t = tree("((ab)(cd))");
  require(lift_position(&t, 0) == 1 && lift_position(&t, 1) == 2);
  require(lift_position(&t, 3) == 5 && lift_position(&t, 5) == 6);

  LiftLink f, g;
  proof[1] = (Chain){.n = 1, .t = {tree("(ab)"), tree("a")}};
  int n = lift_rule(&f, -1, 5, FRESH);
  require(n == FRESH + 4);
  require(lift_rule(&g, 1, 5, n) == n + 4);
  require(!lift_rule(&g, 1, 5, NVAR - 3));
  require(!lift_rule(&g, 1, 0, FRESH));
  term_limit = 6;
  require(!lift_rule(&g, 1, 5, FRESH));
  term_limit = CAP;

  const Byte *env[NVAR] = {0};
  Term enlarged = tree("((a(bc))(cd))"), wrong = tree("((a(bc))(ce))");
  require(unify(f.side[0].s, t.s, env));
  require(!unify(f.side[1].s, wrong.s, env));
  memset(env, 0, sizeof(env));
  require(unify(f.side[0].s, t.s, env) && unify(f.side[1].s, enlarged.s, env));
  require(lift_rule(&g, 1, 5, n) == n + 4 && unify(g.side[0].s, enlarged.s, env));
  Term recovered = {0};
  require(instance(g.side[1].s, env, &recovered) && same(&recovered, &t));
}

static void check_generalization(void) {
  count = 4;
  proof[2] = (Chain){.name = "L2", .n = 1, .rule = {0, 1}, .t = {tree("((aa)b)"), tree("(ab)")}};
  proof[3] = (Chain){.name = "T", .n = 1, .rule = {0, 2}, .t = {tree("((cc)d)"), tree("(cd)")}};
  check_chains();
  lift_generalize();
  check_chains();
  check_goal("L2", "((ab)c)", "(ac)");
  check_goal("T", "((cc)d)", "(cd)");
  require(proof[3].rule[1] == 2);
}

static void check_omission(void) {
  count = 3;
  proof[2] = (Chain){.name = "T", .n = 3, .rule = {0, -1, 1, 1},
                     .t = {tree("(a(bc))"), tree("((a(bc))d)"), tree("(ad)"), tree("a")}};
  check_chains();
  require(lift_search(3) == 1);
  check_chains();
  check_goal("T", "(a(bc))", "a");
  require(proof[2].n == 1 && proof[2].rule[1] == 1);
  require(lift_search(1) == 1);
}

static void check_fragment(void) {
  Chain r = {.name = "L2", .n = 3, .rule = {0, 1, 1, 1},
             .t = {tree("((((aa)b)c)d)"), tree("(((aa)b)c)"), tree("((aa)b)"), tree("(aa)")}};
  Chain c = {0};
  require(!lift_fragment(&c, &r, 1, 1));
  require(lift_fragment(&c, &r, 1, 3));
  Term a = tree("((ab)c)"), b = tree("a");
  require(c.n == 2 && same(c.t, &a) && same(c.t + c.n, &b));
  Chain general;
  require(!lift_fragment(&general, &c, 0, 2));
}

static void check_change(void) {
  Term a = tree("((ab)((cd)e))"), b = tree("((ab)((cf)e))");
  Term x = tree("d"), y = tree("f");
  Chain c = {0};
  require(lift_change(&c, &a, &b));
  require(same(c.t, &x) && same(c.t + c.n, &y));
  require(!lift_change(&c, &a, &a));
  a = tree("((ab)(cd))");
  b = tree("(((ab)e)(cd))");
  x = tree("(ab)");
  y = tree("((ab)e)");
  require(lift_change(&c, &a, &b));
  require(same(c.t, &x) && same(c.t + c.n, &y));
}

static void check_reuse(void) {
  Chain r = {.name = "T", .n = 5, .rule = {0, 1, 1, -1, 1, 1},
             .t = {tree("(((ab)c)d)"), tree("((ab)c)"), tree("(ab)"),
                   tree("((ab)f)"), tree("(ab)"), tree("a")}};
  Chain result;
  require(lift_reuse(&result, &r, 1));
  require(result.n == 3 && same(r.t, result.t) && same(r.t + 5, result.t + 3));
  for (int j = 1; j <= result.n; j++) {
    require(result.rule[j] == 1 && valid(result.t + j - 1, result.t + j, 1));
  }
  require(!lift_reuse(&r, &result, 1));
}

int main(void) {
  check_context();
  check_generalization();
  check_omission();
  check_fragment();
  check_change();
  check_reuse();
  puts("verified lifted contexts, variable scopes, generalization and omissions");
  return 0;
}
