#define main search_main
#include "../../tools/atp_shorten.c"
#undef main

// Reference implementation updates signed citations after every adjacent swap.
typedef struct {
  int id, n, rule[TERMS];
} RowOrder;

static void check_shuffle(void) {
  RowOrder ref[MAX];
  uint32_t first = seed;
  memcpy(best, proof, sizeof(best));
  for (int i = 1; i < count; i++) {
    ref[i].id = i;
    ref[i].n = proof[i].n;
    memcpy(ref[i].rule, proof[i].rule, sizeof(ref[i].rule));
  }
  for (int k = 0; count > 3 && k < count * 4; k++) {
    int i = 2 + draw() % (count - 3);
    int blocked = 0;
    for (int j = 1; j <= ref[i + 1].n; j++) {
      blocked |= abs(ref[i + 1].rule[j]) == i;
    }
    if (blocked) {
      continue;
    }
    RowOrder tmp = ref[i];
    ref[i] = ref[i + 1];
    ref[i + 1] = tmp;
    for (int h = i + 2; h < count; h++) {
      for (int j = 1; j <= ref[h].n; j++) {
        int *r = ref[h].rule + j;
        if (abs(*r) == i || abs(*r) == i + 1) {
          *r = (*r > 0 ? 1 : -1) * (2 * i + 1 - abs(*r));
        }
      }
    }
  }
  uint32_t last = seed;
  seed = first;
  shuffle();
  require(last == seed);
  for (int i = 1; i < count; i++) {
    const Chain *old = best + ref[i].id;
    const Chain *row = proof + i;
    require(!strcmp(row->name, old->name) && row->n == old->n);
    for (int j = 0; j <= row->n; j++) {
      require(same(row->t + j, old->t + j));
      require(row->rule[j] == ref[i].rule[j]);
    }
  }
}

// Only citations decide which rows may pass each other, so the rows
// need not be valid rewrites.
static void check_rows(void) {
  for (count = 3; count < MAX; count++) {
    for (int i = 1; i < count; i++) {
      Chain *r = proof + i;
      *r = (Chain){.n = 1 + draw() % 4};
      snprintf(r->name, sizeof(r->name), "L%d", i);
      for (int j = 0; j <= r->n; j++) {
        r->t[j] = (Term){.n = 1, .s = {1 + draw() % 26}};
      }
      for (int j = 1; i > 1 && j <= r->n; j++) {
        int k = 1 + draw() % (i - 1);
        r->rule[j] = draw() % 2 ? k : -k;
      }
    }
    for (int k = 0; k < 16; k++) {
      check_shuffle();
    }
  }
}

static void check_middle(void) {
  count = 6;
  memset(proof, 0, sizeof(proof));
  Term a = {0}, b = {0}, skip = {0};
  parse("((aa)(aa))", &a);
  parse("(aa)", &skip);
  parse("a", &b);
  for (int i = 1; i < 5; i++) {
    proof[i].n = 1;
    proof[i].t[0] = skip;
    proof[i].t[1] = b;
  }
  begin_walk();
  WalkHit pick = {0};
  require(!middle(&a, &b, 2, &skip, 0, 0, &pick));
  WalkJoin *entry = walk_join(&a, &b);
  require(entry->rules && entry->n == 1);
  require(middle(&a, &b, 2, NULL, 0, 0, &pick) == 1);
  require(pick.x == 1 && pick.y == 1 && same(&pick.mid, &skip));
  require(middle(&a, &b, 4, NULL, 0, 0, &pick) == 9);
  require(middle(&a, &b, 2, NULL, 0, 0, &pick) == 1);
  require(entry->n == 9);
  require(middle(&a, &b, 5, NULL, 0, 0, &pick) == 16);
  require(!entry->rules);
  require(middle(&a, &b, 5, NULL, 0, 0, &pick) == 16);
  walk_cache = NULL;
}

int main(void) {
  seed = 941831;
  check_rows();
  check_middle();
  puts("verified shuffle order, orientation, random stream and cached joins");
  return 0;
}
