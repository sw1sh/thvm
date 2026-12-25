#define ATP_SHORTEN_DISCOVER
#define main search_main
#include "../../tools/atp_shorten.c"
#undef main
#include "atp_shorten_toy.h"

static Chain whole[MAX];
static int   rows;

static void load(void) {
  toy_load(0);
  copy_walk(whole, proof, count);
  rows = count;
  require(toy_score() == TOY_SCORE);
}

// A part that no pass has changed gives the whole proof back.
static void check_cuts(void) {
  for (part_behind = 0; part_behind < 2; part_behind++) {
    for (part_cut = 2; part_cut < rows - 1; part_cut++) {
      load();
      part_split();
      check_chains();
      check_problem();
      int kept = 0;
      for (int h = 2; h < rows; h++) {
        kept += (h > part_cut) == part_behind ? whole[h].n : 0;
      }
      require(toy_score() == kept + givens);
      part_restore();
      require(count == rows && !givens && !part_on);
      for (int h = 2; h < rows; h++) {
        require(proof[h].n == whole[h].n);
        for (int j = 0; j <= proof[h].n; j++) {
          require(same(proof[h].t + j, whole[h].t + j) && (!j || proof[h].rule[j] == whole[h].rule[j]));
        }
      }
    }
  }
}

// Only the exact statement counts as given. Its instances need the row.
static void check_quote(void) {
  load();
  part_behind = 1;
  part_cut = 5;
  part_split();
  for (int h = 2; h <= part_cut; h++) {
    const Chain *c = proof + h;
    Term         a = c->t[0], b = c->t[1];
    require(c->n == 1 && *c->name == 'G' && valid(&a, &b, 1) && valid(&b, &a, 1));
    Byte x = 0;
    for (int i = 0; i < a.n; i++) {
      x = a.s[i] ? a.s[i] : x;
    }
    for (int i = 0; i < a.n; i++) {
      a.s[i] = a.s[i] == x ? 1 : a.s[i];
    }
    for (int i = 0; i < b.n; i++) {
      b.s[i] = b.s[i] == x ? 1 : b.s[i];
    }
    require(!valid(&a, &b, 1) && !valid(&a, &b, -1));
    require(valid(&a, &b, h) || valid(&a, &b, -h));
  }
  part_restore();
  require(toy_score() == TOY_SCORE);
}

// The part in front keeps the laws that the other part cites.
static void check_targets(void) {
  part_behind = 0;
  for (part_cut = 2; part_cut < rows - 1; part_cut++) {
    load();
    part_split();
    int cited = 0;
    for (int h = 2; h < count; h++) {
      if (*proof[h].name == 'U') {
        int old = atoi(proof[h].name + 1), uses = 0;
        for (int k = part_cut + 1; k < rows; k++) {
          for (int j = 1; j <= whole[k].n; j++) {
            uses += abs(whole[k].rule[j]) == old;
          }
        }
        require(uses);
        cited++;
      }
    }
    require(cited);
    compact(0);
    part_restore();
    require(toy_score() == TOY_SCORE);
  }
}

// Every order keeps the laws in front of their citations.
static void check_orders(void) {
  int moved = 0;
  load();
  int set = explore_set();
  for (part_seed = 1; part_seed <= 30; part_seed++) {
    load();
    part_shuffle();
    require(count == rows && toy_score() == TOY_SCORE && explore_set() == set);
    require(lookup("T1") < lookup("T2") && lookup("T2") < lookup("T3"));
    for (int h = 2; h < rows; h++) {
      moved += !same(proof[h].t, whole[h].t);
    }
  }
  part_seed = 0;
  require(moved > 0);
}

// Other laws at a cost of up to two rewrites.
static void check_vary(void) {
  int other = 0;
  load();
  int set = explore_set();
  for (int k = 1; k < 9; k++) {
    load();
    seed = k;
    choose_vary = 3;
    int score = choose_search(TOY_SCORE);
    choose_vary = choose_wide = 0;
    check_chains();
    check_problem();
    require(score == toy_score() && score <= TOY_SCORE + 2);
    other += explore_set() != set;
  }
  require(other > 0);
}

// Known proofs, proofs beyond the limit and much longer ones are dropped.
static void check_add(void) {
  static const int detours[] = {2, 1, 1, 0, 4}, kept[] = {1, 2, 2, 2, 2};
  size_t size;
  order_limit = 5;
  for (int k = 0; k < 5; k++) {
    char *text = toy_text(detours[k], &size);
    explore_add(text, size, (ExploreStep){.from = k ? 0 : -1, .with = -1, .seconds = k == 3 ? 6 : 3 * !!k});
    require(explore_n == kept[k] && explore_state[explore_best].score == TOY_SCORE + (k ? 2 : 4));
  }
  require(explore_state[explore_best].cost == 3);
  order_limit = INFINITY;
}

// Passes on every part give a whole proof that is no longer than the input.
static void check_passes(void) {
  size_t size;
  char   part[40];
  char  *text = toy_text(2, &size);
  for (int k = 0; k < 2 * (TOY_ROWS - 2); k++) {
    char *swaps[] = {"search", part, "--swaps", NULL};
    snprintf(part, sizeof(part), "--part=%d,%d,0", 2 + k / 2, k % 2);
    int score = toy_run(swaps, text, size);
    require(score > 0 && score <= TOY_SCORE + 4);
  }
  char *choose[] = {"search", "--part=4,1,7", "--choose", NULL};
  int   score = toy_run(choose, text, size);
  require(score > 0 && score <= TOY_SCORE + 4);
  free(text);
  text = toy_text(0, &size);
  char *vary[] = {"search", "--part=0,0,5", "--vary", NULL};
  score = toy_run(vary, text, size);
  require(score > 0 && score <= TOY_SCORE + 2);
  char *late[] = {"search", "--part=8,1,0", "--swaps", NULL};
  require(toy_run(late, text, size) < 0);
  free(text);
}

// The input holds two proofs, and the result is as short as the shorter one.
static void check_explore(void) {
  size_t n, m;
  char  *text = toy_text(2, &n), *more = toy_text(0, &m);
  text = realloc(text, n + m);
  require(text != NULL);
  memcpy(text + n, more, m);
  char *explore[] = {"search", "--explore", "1", "2", "60s", NULL};
  int   score = toy_run(explore, text, n + m);
  require(score > 0 && score <= TOY_SCORE);
  free(text);
  free(more);
}

int main(void) {
  check_passes();
  check_explore();
  load();
  check_cuts();
  check_quote();
  check_targets();
  check_orders();
  check_vary();
  check_add();
  puts("verified parts, orders, other laws and the growing set");
  return 0;
}
