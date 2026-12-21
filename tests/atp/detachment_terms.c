// All terms with one or two distinct atoms, disjunction and negation,
// up to seven symbols. Four truth-table bits cover every valuation.
#include <stdio.h>
#include <stdlib.h>

enum { SIZE = 7, TERMS = 600 };

typedef struct {
  char text[48];
  unsigned bits;
} Formula;

static Formula pool[TERMS] = {{"p", 3u}, {"q", 5u}};

int main(void) {
  unsigned start[SIZE + 2] = {0u, 0u, 2u};
  unsigned n = 2u;
  for (unsigned k = 2u; k <= SIZE; k++) {
    for (unsigned i = start[k - 1u]; i < start[k]; i++) {
      if (n == TERMS) {
        return EXIT_FAILURE;
      }
      Formula a = pool[i];
      int len = snprintf(pool[n].text, sizeof pool[n].text, "n(%s)", a.text);
      if (len < 0 || (size_t)len >= sizeof pool[n].text) {
        return EXIT_FAILURE;
      }
      pool[n++].bits = 15u ^ a.bits;
    }
    for (unsigned l = 1u; l + 1u < k; l++) {
      unsigned r = k - 1u - l;
      for (unsigned i = start[l]; i < start[l + 1u]; i++) {
        for (unsigned j = start[r]; j < start[r + 1u]; j++) {
          if (n == TERMS) {
            return EXIT_FAILURE;
          }
          Formula a = pool[i], b = pool[j];
          int len = snprintf(pool[n].text, sizeof pool[n].text, "v(%s,%s)", a.text, b.text);
          if (len < 0 || (size_t)len >= sizeof pool[n].text) {
            return EXIT_FAILURE;
          }
          pool[n++].bits = a.bits | b.bits;
        }
      }
    }
    start[k + 1u] = n;
  }
  for (unsigned i = 0u; i < n; i++) {
    printf("%d %s\n", pool[i].bits == 15u, pool[i].text);
  }
  return EXIT_SUCCESS;
}
