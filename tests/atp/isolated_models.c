// Check the implication Z=h(X) | p(S,T) against every interpretation
// of h, w, p in a two-element domain with a=0, b=1.
#include <stdio.h>

static int bit(int bits, int i) {
  return (bits >> i) & 1;
}

static int countermodel(int s, int t, int u, int v, int pair) {
  for (int h = 0; h < 4; h++) {
    for (int w = 0; w < 16; w++) {
      int required = 0;
      for (int x = 0; x < 2; x++) {
        int z = 1 - bit(h, x);
        int a[] = {0, 1, x, z, bit(w, 2 * x + z), bit(h, x)};
        required |= 1 << (2 * a[s] + a[t]);
      }
      // All negative clauses are easiest to satisfy in the smallest p.
      int ok = 1;
      for (int x = 0; x < 2; x++) {
        for (int y = 0; y < 2; y++) {
          int a[] = {0, 1, x, y};
          ok &= !bit(required, 2 * a[u] + a[v]) || (pair && !bit(required, 2 * y + x));
        }
      }
      if (ok) {
        return 1;
      }
    }
  }
  return 0;
}

int main(void) {
  const char *term[] = {"a", "b", "X", "Z", "w(X,Z)", "h(X)"};
  const char *arg[] = {"a", "b", "X", "Y"};
  for (int s = 0; s < 6; s++) {
    for (int t = 0; t < 6; t++) {
      for (int u = 0; u < 4; u++) {
        for (int v = 0; v < 4; v++) {
          for (int pair = 0; pair < 2; pair++) {
            printf("%d p(%s,%s) ~p(%s,%s)%s\n", countermodel(s, t, u, v, pair),
                   term[s], term[t], arg[u], arg[v], pair ? "|~p(Y,X)" : "");
          }
        }
      }
    }
  }
  return 0;
}
