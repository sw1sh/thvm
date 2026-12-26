// The allocator of an in-process solve (tools/atp_cli/embedded_alloc.c):
// blocks keep their contents as they grow, every byte is accounted for, the
// limit refuses without losing a block, and a reset frees what is left.
// Zeroed blocks are zero in memory used before too, and a large one takes no
// page that nothing touches.
#define _GNU_SOURCE
#include <sys/resource.h>
#include "../../src/thvm.c"
#include "../test.h"
#include "../../tools/atp_cli/embedded_alloc.c"

enum { SLOTS = 64 };

static unsigned g_seed = 1u;

static unsigned rnd(unsigned n) {
  g_seed = g_seed * 1103515245u + 12345u;
  return (g_seed >> 16) % n;
}

static size_t linked(unsigned *count) {
  size_t               bytes = 0u;
  const EmbeddedAlloc *prev = NULL;
  *count = 0u;
  for (const EmbeddedAlloc *a = g_embedded_alloc; a != NULL; a = a->link.next) {
    if (a->link.prev != prev) {
      return SIZE_MAX;
    }
    bytes += sizeof *a + a->link.size;
    prev = a;
    (*count)++;
  }
  return bytes;
}

int main(void) {
  TEST_BEGIN("embedded-alloc/blocks-grow-in-place");
  unsigned char *p[SLOTS] = {0};
  size_t         size[SLOTS] = {0};
  unsigned       bad = 0u, live = 0u, count;
  g_embedded_active = 1;
  for (unsigned step = 0u; step < 20000u; step++) {
    unsigned i = rnd(SLOTS);
    if (rnd(4u) == 0u) {
      embedded_free(p[i]);
      live -= p[i] != NULL;
      p[i] = NULL;
      size[i] = 0u;
    } else {
      size_t n = 1u + (rnd(8u) == 0u ? rnd(30000u) : rnd(200u));
      live += p[i] == NULL;
      p[i] = embedded_realloc(p[i], n);
      if (p[i] == NULL) {
        bad++;
        break;
      }
      for (size_t k = size[i]; k < n; k++) {
        p[i][k] = (unsigned char)(i * 7u + k);
      }
      size[i] = n > size[i] ? n : size[i];
    }
    for (size_t k = 0u; k < size[i]; k++) {
      bad += p[i][k] != (unsigned char)(i * 7u + k);
    }
    if (step % 64u == 0u) {
      bad += linked(&count) != g_embedded_bytes || count != live;
    }
  }
  CHECK_EQ(bad, 0u);

  TEST_BEGIN("embedded-alloc/zeroed");
  for (size_t n = 16u; n <= 65536u; n *= 4u) {
    unsigned char *used = embedded_malloc(n);
    CHECK(used != NULL);
    memset(used, 0xA5, n);
    embedded_free(used);
    unsigned char *zero = embedded_calloc(n / 16u, 16u);
    CHECK(zero != NULL);
    size_t set = 0u;
    for (size_t k = 0u; k < n; k++) {
      set += zero[k] != 0u;
    }
    CHECK_EQ(set, 0u);
    embedded_free(zero);
  }
  struct rusage from, to;
  getrusage(RUSAGE_SELF, &from);
  unsigned char *table = embedded_calloc((size_t)64u << 20, 1u);
  CHECK(table != NULL);
  table[(size_t)40u << 20] = 1u;
  getrusage(RUSAGE_SELF, &to);
  CHECK(to.ru_minflt - from.ru_minflt < 4096);
  embedded_free(table);
  CHECK(embedded_calloc(SIZE_MAX / 2u, 4u) == NULL);

  TEST_BEGIN("embedded-alloc/limit");
  if (p[0] == NULL) {
    p[0] = embedded_malloc(1u);
  }
  size_t before = g_embedded_bytes;
  CHECK(embedded_malloc(EMBEDDED_LIMIT) == NULL);
  CHECK(embedded_realloc(p[0], EMBEDDED_LIMIT) == NULL);
  CHECK(g_embedded_oom);
  CHECK_EQ(g_embedded_bytes, before);
  CHECK_EQ(linked(&count), before);

  TEST_BEGIN("embedded-alloc/reset");
  embedded_alloc_reset();
  CHECK_EQ(g_embedded_bytes, 0u);
  CHECK(g_embedded_alloc == NULL && !g_embedded_active && !g_embedded_oom);
  TEST_REPORT();
}
