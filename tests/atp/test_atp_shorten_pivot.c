#define ATP_SHORTEN_DISCOVER
#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

static Term tree(const char *s) {
  Term t = {0};
  require(!*parse(s, &t));
  return t;
}

// Only L3 supports commutativity here. L2 must move behind it and the
// citations of both rows have to follow.
static void check_ahead(void) {
  count = 6;
  proof[1] = (Chain){.name = "A", .n = 1, .t = {tree("((ab)c)"), tree("((ba)c)")}};
  proof[2] = (Chain){.name = "L2", .n = 1, .rule = {0, 1}, .t = {tree("((aa)b)"), tree("((aa)b)")}};
  proof[2].t[0] = tree("(((ab)c)d)");
  proof[2].t[1] = tree("(((ba)c)d)");
  proof[3] = (Chain){.name = "L3", .n = 1, .rule = {0, -1}, .t = {tree("((ab)c)"), tree("((ba)c)")}};
  proof[4] = (Chain){.name = "TC", .n = 1, .rule = {0, 3}, .t = {tree("((ab)c)"), tree("((ba)c)")}};
  proof[5] = (Chain){.name = "T", .n = 2, .rule = {0, 2, -4},
                     .t = {tree("(((ab)c)d)"), tree("(((ba)c)d)"), tree("(((ab)c)d)")}};
  require(pivot_ahead(4) == 3);
  require(!strcmp(proof[2].name, "L3") && !strcmp(proof[3].name, "TC") && !strcmp(proof[4].name, "L2"));
  require(proof[3].rule[1] == 2 && proof[4].rule[1] == 1);
  require(proof[5].rule[1] == 4 && proof[5].rule[2] == -3);
  require(pivot_ahead(3) == 3 && !strcmp(proof[4].name, "L2"));
}

// One exchange at each node of either side, except those that restore
// a side or leave it unchanged. Every row must replay.
static void check_flips(void) {
  count = 4;
  proof[1] = (Chain){.name = "A", .n = 1, .t = {tree("(ab)"), tree("(ba)")}};
  proof[2] = (Chain){.name = "L2", .n = 1, .rule = {0, 1}, .t = {tree("((ab)(cc))"), tree("((cc)(ab))")}};
  proof[3] = (Chain){.name = "TC", .n = 1, .rule = {0, 1}, .t = {tree("(ab)"), tree("(ba)")}};
  Chain flips[2 * CAP];
  int n = pivot_flips(flips, 2, 3);
  // The root exchange restores the other side and (cc) is symmetric.
  require(n == 2);
  for (int i = 0; i < n; i++) {
    const Chain *c = flips + i;
    require(c->n == 2 && abs(c->rule[1]) == 2 && c->rule[2] == 3);
    require(valid(c->t, c->t + 1, c->rule[1]) && valid(c->t + 1, c->t + 2, 3));
    require(!same(c->t, c->t + 2) && !same(c->t + 1, c->t + 2));
  }
}

int main(void) {
  check_ahead();
  check_flips();
  puts("verified pivot order and single exchanges");
  return 0;
}
