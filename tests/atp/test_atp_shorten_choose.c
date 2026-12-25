#define ATP_SHORTEN_DISCOVER
#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

static void row(const char *name, int n, const char *const *terms) {
  Chain *r = proof + count++;
  memset(r, 0, sizeof(*r));
  strcpy(r->name, name);
  r->n = n;
  for (int j = 0; j <= n; j++) {
    parse(terms[j], r->t + j);
    r->rule[j] = j ? 1 : 0;
  }
}

static int total(void) {
  int n = 0;
  for (int h = 2; h < count; h++) {
    n += proof[h].n;
  }
  return n;
}

static void start(void) {
  memset(proof, 0, sizeof(proof));
  count = 1;
  row("L1", 1, (const char *[]){"(ab)", "(ba)"});
}

// Names of variables and the direction do not matter.
static void check_same(void) {
  start();
  row("L2", 1, (const char *[]){"(a(bb))", "((ab)c)"});
  row("L3", 1, (const char *[]){"((ca)b)", "(c(aa))"});
  row("L4", 1, (const char *[]){"((ca)a)", "(c(aa))"});
  require(choose_same(proof + 2, proof + 3));
  require(!choose_same(proof + 2, proof + 4) && !choose_same(proof + 4, proof + 2));
}

// A stretch keeps just the part of its terms that changes.
static void check_strip(void) {
  start();
  row("L2", 2, (const char *[]){"(e((ab)c))", "(e((ba)c))", "(e(c(ba)))"});
  Chain *v = proof + 2;
  Term   a = {0}, b = {0};
  require(choose_strip(v) && !choose_strip(v));
  parse("((ab)c)", &a);
  parse("(c(ba))", &b);
  require(same(v->t, &a) && same(v->t + 2, &b));
  row("L3", 1, (const char *[]){"((ab)e)", "((ba)e)"});
  require(choose_strip(proof + 3) && !choose_strip(proof + 3) && proof[3].t[0].n == 3);
  // L4 rewrites the whole term, although the left child stays the same.
  row("L4", 1, (const char *[]){"(a(bb))", "(a(cc))"});
  row("L5", 1, (const char *[]){"(d(ee))", "(d(ff))"});
  proof[5].rule[1] = 4;
  require(!choose_strip(proof + 5) && proof[5].t[0].n == 5);
}

// Three rewrites occur below opposite children of the two targets. One
// new lemma serves both, although neither target saves anything alone.
static void check_shared(void) {
  start();
  row("T1", 3, (const char *[]){"(((ab)(cd))e)", "(((ba)(cd))e)", "(((ba)(dc))e)", "(((dc)(ba))e)"});
  row("T2", 3, (const char *[]){"(e((ab)(cd)))", "(e((ab)(dc)))", "(e((ba)(dc)))", "(e((dc)(ba)))"});
  Term a = proof[2].t[0], b = proof[3].t[3];
  check_chains();
  require(choose_search(6) == 5 && total() == 5 && count == 5);
  check_chains();
  int x = lookup("T1"), y = lookup("T2");
  require(x && y > x && proof[x].n == 1 && proof[y].n == 1);
  require(same(proof[x].t, &a) && same(proof[y].t + 1, &b));
}

// Nothing is shorter, so the rows stay as they are.
static void check_closed(void) {
  start();
  row("T1", 2, (const char *[]){"((ab)(cd))", "((ba)(cd))", "((ba)(dc))"});
  Chain before = proof[2];
  require(choose_search(2) == 2 && count == 3);
  require(!memcmp(&before, proof + 2, sizeof(before)));
}

// Citing T2 in the proof of T1 and T1 in the proof of T2 saves the most
// but proves neither.
static void check_circle(void) {
  start();
  row("T1", 2, (const char *[]){"((ab)(cd))", "((ba)(cd))", "((ba)(dc))"});
  row("T2", 2, (const char *[]){"((ba)(dc))", "((ab)(dc))", "((ab)(cd))"});
  require(choose_search(4) == 3);
  check_chains();
  require(total() == 3 && lookup("T1") == 2 && proof[2].n == 2 && proof[3].n == 1);
}

// Both targets are shortest with the lemma, so it has to stay in front.
static void check_front(void) {
  start();
  row("L2", 3, (const char *[]){"((ab)(cd))", "((ba)(cd))", "((ba)(dc))", "((dc)(ba))"});
  row("T1", 2, (const char *[]){"(((ab)(cd))e)", "(((dc)(ba))e)", "(e((dc)(ba)))"});
  row("T2", 3, (const char *[]){"((e(fg))((ab)(cd)))", "((e(fg))((ba)(cd)))", "((e(fg))((ba)(dc)))",
                                "((e(fg))((dc)(ba)))"});
  proof[3].rule[1] = 2;
  check_chains();
  require(choose_search(8) == 6);
  check_chains();
  require(total() == 6 && count == 5 && *proof[2].name == 'L');
}

// Two rewrites below different children can run in either order.
static void check_turn(void) {
  start();
  row("T1", 2, (const char *[]){"((ab)(cd))", "((ba)(cd))", "((ba)(dc))"});
  Chain v = proof[2];
  Term  u = {0};
  parse("((ab)(dc))", &u);
  require(choose_turn(&v, 1) && same(v.t + 1, &u));
  require(same(v.t, proof[2].t) && same(v.t + 2, proof[2].t + 2));
}

// The first and third law lead through another term than the second and first.
static void check_others(void) {
  start();
  row("L2", 1, (const char *[]){"(a(bb))", "(b(aa))"});
  row("L3", 1, (const char *[]){"((aa)b)", "((bb)a)"});
  row("T1", 2, (const char *[]){"((ab)(cc))", "(c((ab)(ab)))", "(((ab)(ab))c)"});
  proof[4].rule[1] = 2;
  ChoosePlan *g = calloc(1, sizeof(*g));
  Term        u = {0};
  require(g != NULL);
  parse("((cc)(ab))", &u);
  choose_path(g, proof + 4, 4, 0);
  choose_orders(g);
  int narrow = g->orders, seen = 0;
  g->orders  = 0;
  choose_wide = 1;
  choose_orders(g);
  choose_wide = 0;
  require(narrow == 1 && g->orders > 1);
  for (int k = 0; k < g->orders; k++) {
    const Chain *v = g->order + k;
    require(v->n == 2 && same(v->t, proof[4].t) && same(v->t + 2, proof[4].t + 2));
    require(valid(v->t, v->t + 1, v->rule[1]) && valid(v->t + 1, v->t + 2, v->rule[2]));
    seen += same(v->t + 1, &u) && abs(v->rule[1]) == 1 && abs(v->rule[2]) == 3;
  }
  require(seen == 1);
  free(g);
}

// All targets contain the same three rewrites of ((ab)(cd)), each time
// with an unrelated one in between. The lemma saves a rewrite in each.
static void check_hidden(void) {
  start();
  row("T1", 4, (const char *[]){"(((ab)(cd))(ef))", "(((ba)(cd))(ef))", "(((ba)(cd))(fe))",
                                "(((ba)(dc))(fe))", "(((dc)(ba))(fe))"});
  row("T2", 4, (const char *[]){"((e(fg))((ab)(cd)))", "((e(fg))((ba)(cd)))", "((e(fg))((ba)(dc)))",
                                "((e(gf))((ba)(dc)))", "((e(gf))((dc)(ba)))"});
  row("T3", 4, (const char *[]){"((((ab)(cd))e)(fg))", "((((ba)(cd))e)(fg))", "((((ba)(cd))e)(gf))",
                                "((((ba)(dc))e)(gf))", "((((dc)(ba))e)(gf))"});
  require(choose_search(12) == 9);
  check_chains();
  require(total() == 9 && count == 6);
}

static void join_mate(void) {
  copy_walk(mate, proof, count);
  mate_rows = count;
}

// Two proofs can use one name for different laws, and other names or the
// other direction for the same law.
static void check_names(void) {
  start();
  row("L2", 1, (const char *[]){"(a(bc))", "(a(cb))"});
  row("L3", 1, (const char *[]){"((ba)c)", "((ab)c)"});
  row("T1", 2, (const char *[]){"((ab)(ca))", "((ab)(ac))", "((ba)(ac))"});
  proof[4].rule[1] = 2;
  proof[4].rule[2] = -3;
  check_chains();
  join_mate();
  start();
  row("L2", 1, (const char *[]){"((dc)e)", "((cd)e)"});
  row("T1", 2, (const char *[]){"((ab)(ca))", "((ba)(ca))", "((ba)(ac))"});
  proof[3].rule[1] = 2;
  check_chains();
  ChoosePlan *g = calloc(1, sizeof(*g));
  require(g != NULL);
  choose_join(g);
  require(count == 5 && *proof[4].name == 'L' && lookup(proof[4].name) == 4);
  const Chain *r = g->path + g->paths - 1;
  require(g->law[g->paths - 1] == 3 && r->n == 2 && abs(r->rule[1]) == 4 && abs(r->rule[2]) == 2);
  for (int j = 1; j <= r->n; j++) {
    require(valid(r->t + j - 1, r->t + j, r->rule[j]));
  }
  free(g);
  mate_rows = 0;
}

static const char *const join_long[] = {
  "((((ab)(cd))(ef))(gh))", "((((ba)(cd))(ef))(gh))", "((((ba)(dc))(ef))(gh))",
  "((((ba)(dc))(fe))(gh))", "((((ba)(dc))(fe))(hg))", "((((ab)(dc))(fe))(hg))"};
static const char *const join_short[] = {
  "((((ab)(cd))(ef))(gh))", "((((ab)(dc))(ef))(gh))", "((((ab)(dc))(fe))(gh))",
  "((((ab)(dc))(fe))(hg))"};
static const char *const other_long[] = {
  "((ab)((cd)(e(fg))))", "((ba)((cd)(e(fg))))", "((ba)((cd)((fg)e)))",
  "((ba)((dc)((fg)e)))", "((ba)(((fg)e)(dc)))", "((ab)(((fg)e)(dc)))"};
static const char *const other_short[] = {
  "((ab)((cd)(e(fg))))", "((ab)((cd)((fg)e)))", "((ab)((dc)((fg)e)))",
  "((ab)(((fg)e)(dc)))"};

// Each proof undoes its first rewrite of one row at the end, too far away
// to see without the other proof.
static void check_join(void) {
  for (int both = 0; both < 2; both++) {
    start();
    row("T1", 5, join_long);
    row("T2", 3, other_short);
    if (both) {
      join_mate();
    }
    start();
    row("T1", 3, join_short);
    row("T2", 5, other_long);
    require(choose_search(8) == (both ? 6 : 8));
    check_chains();
    require(total() == (both ? 6 : 8) && lookup("T1") && lookup("T2"));
  }
  mate_rows = 0;
}

int main(void) {
  check_same();
  check_strip();
  check_turn();
  check_shared();
  check_others();
  check_hidden();
  check_names();
  check_join();
  check_closed();
  check_circle();
  check_front();
  puts("verified the joint choice of lemmas, paths and order");
  return 0;
}
