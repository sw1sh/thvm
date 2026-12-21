// Reject incomplete structural checks and recover on the next proof.
#include "../../src/thvm.h"
#include <stdlib.h>
#include <stdio.h>
static int graph_budget;
static void *graph_alloc(size_t bytes) {
  return --graph_budget == 0 ? NULL : malloc(bytes);
}
static void *graph_calloc(size_t count, size_t size) {
  return --graph_budget == 0 ? NULL : calloc(count, size);
}
#define THVM_ATP_CLI_NO_MAIN 1
#define malloc graph_alloc
#define calloc graph_calloc
#include "../../tools/thvm_atp_cli.c"
#undef malloc
#undef calloc

static int graph_probe(int fail) {
  graph_budget = fail;
  pc_nstep = 0;
  pc_dangling = 0;
  const char *why = NULL;
  int bad = -1;
  int ok = pc_check_structure(&why, &bad) && pc_check_conj_premise(&why, &bad);
  if (bad != -1 || ok != (fail > 8)) {
    fprintf(stderr, "check %d returned ok=%d bad=%d\n", fail, ok, bad);
    return 0;
  }
  return 1;
}

int main(void) {
  for (int i = 1; i <= 8; i++) {
    if (!graph_probe(i) || !graph_probe(9)) {
      return 1;
    }
  }
  free(pc_conj_pos);
  puts("8 bounded graph allocation guards and recovery passed");
  return 0;
}
