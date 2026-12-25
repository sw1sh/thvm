#define ATP_SHORTEN_DISCOVER
#define main search_main
#include "../../tools/atp_shorten.c"
#undef main
#include "atp_shorten_toy.h"

static void state(int i, int round, int score, int size, int done) {
  order_state[i] = (OrderState){.round = round, .score = score, .area = size, .done = done};
}

// The last round comes first, then fewer rewrites, then the smaller size.
// Older proofs fill the remaining places.
static void check_pick(void) {
  int pick[8];
  state(0, 0, 9, 90, 1);
  state(1, 1, 5, 60, 0);
  state(2, 2, 8, 80, 0);
  state(3, 2, 7, 75, 0);
  state(4, 2, 7, 70, 0);
  state(5, 1, 6, 60, 0);
  state(6, 2, 4, 40, 1);
  require(order_pick(7, 2, pick) == 2 && pick[0] == 4 && pick[1] == 3);
  require(order_pick(7, 4, pick) == 4 && pick[2] == 2 && pick[3] == 1);
  require(order_pick(7, 8, pick) == 5 && pick[4] == 5);
}

// Proofs with the same count and size are often variants of each other.
static void check_twins(void) {
  int pick[4];
  state(0, 1, 5, 50, 0);
  state(1, 1, 5, 50, 0);
  state(2, 1, 6, 50, 0);
  require(order_pick(3, 2, pick) == 2 && pick[0] == 0 && pick[1] == 2);
  require(order_pick(3, 4, pick) == 2);
  order_state[0].done = 1;
  require(order_pick(3, 1, pick) == 1 && pick[0] == 1);
}

// A proof that took too long is neither expanded nor returned.
static void check_limit(void) {
  int pick[4];
  state(0, 0, 9, 90, 1);
  state(1, 1, 5, 50, 0);
  state(2, 1, 4, 40, 0);
  order_state[1].cost = 3;
  order_state[2].cost = 4;
  require(order_pick(3, 4, pick) == 2 && pick[0] == 2 && order_best(3) == 2);
  order_limit = 3;
  require(order_pick(3, 4, pick) == 1 && pick[0] == 1 && order_best(3) == 1);
  order_limit = INFINITY;
}

// A proof above a peak limit gets every other place and is never returned.
static void check_peak(void) {
  int pick[4];
  order_bound("16nand");
  require(order_cost == ORDER_NAND && order_limit == 16);
  state(0, 0, 9, 90, 0);
  state(1, 1, 5, 50, 0);
  state(2, 1, 4, 40, 0);
  state(3, 1, 7, 70, 0);
  order_state[0].cost = 12;
  order_state[1].cost = 20;
  order_state[2].cost = 45;
  order_state[3].cost = 16;
  require(order_pick(4, 4, pick) == 4);
  require(pick[0] == 3 && pick[1] == 2 && pick[2] == 0 && pick[3] == 1);
  require(order_best(4) == 3);
  order_cost = ORDER_SECONDS;
  order_limit = INFINITY;
}

// Proof 4 joins 2 and 3, which both come from 1. That time counts once.
static void check_spent(void) {
  static const int from[] = {-1, 0, 1, 1, 2}, with[] = {-1, -1, -1, -1, 3};
  for (int i = 0; i < 5; i++) {
    order_state[i] = (OrderState){.from = from[i], .with = with[i], .seconds = i ? 1 << i : 0};
  }
  require(order_spent(-1, -1) == 0 && order_spent(0, -1) == 0);
  require(order_spent(2, -1) == 6 && order_spent(2, 3) == 14 && order_spent(2, 2) == 6);
  require(order_spent(4, -1) == 30 && order_spent(4, 3) == 30);
  require(order_trail(0) == 0 && order_trail(4) == 4 && order_trail(3) == 3);
}

// The passes run in child processes and find the short form. The number of
// jobs changes only the time.
static void check_search(void) {
  size_t size;
  char  *text = toy_text(2, &size);
  char  *one[] = {"search", "--passes", "1", "1", NULL};
  char  *many[] = {"search", "--passes", "1", "4", NULL};
  int    score = toy_run(one, text, size);
  require(score > 0 && score <= TOY_SCORE);
  OrderState first = toy_result;
  toy_result.text = NULL;
  require(toy_run(many, text, size) == score);
  require(first.size == toy_result.size && !memcmp(first.text, toy_result.text, first.size));
  free(first.text);
  free(text);
}

// Two rounds also join proofs. A term of the second target has six NANDs,
// so no proof can stay below that.
static void check_bound(void) {
  size_t size;
  char  *text = toy_text(2, &size);
  char  *seven[] = {"search", "--passes", "2", "4", "2", "7nand", NULL};
  char  *five[] = {"search", "--passes", "1", "4", "1", "5nand", NULL};
  int    score = toy_run(seven, text, size);
  require(score > 0 && score <= TOY_SCORE && peak_rank() / (MAX * TERMS) / 2 <= 7);
  require(toy_run(five, text, size) < 0);
  free(text);
}

int main(void) {
  check_search();
  check_bound();
  check_pick();
  check_twins();
  check_limit();
  check_peak();
  check_spent();
  puts("verified the choice of proofs to expand and small searches");
  return 0;
}
