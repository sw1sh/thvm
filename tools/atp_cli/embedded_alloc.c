// A solve owns its allocations even when it leaves a parser or heap
// exhaustion handler via longjmp. Persistent runtime scratch uses libc
// directly. The header preserves libc alignment and permits O(1) removal.
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Both front ends compile the portfolio. Only the LibraryLink build
// omits the standalone command-line paths (THVM_TPTP_EMBEDDED).
#ifndef THVM_ATP_CLI_NO_MAIN
#define THVM_TPTP_PORTFOLIO 1
#endif

typedef union EmbeddedAlloc EmbeddedAlloc;
union EmbeddedAlloc {
  max_align_t alignment;
  struct {
    EmbeddedAlloc *prev, *next;
    size_t size;
  } link;
};

// What a solve may allocate beside its term heap.
#define EMBEDDED_LIMIT ((size_t)1024 << 20)

static EmbeddedAlloc *g_embedded_alloc;
static size_t g_embedded_bytes;
static int g_embedded_active;
static int g_embedded_oom;

static void *embedded_block(size_t size, int zero) {
  if (!g_embedded_active) {
    return zero ? calloc(1u, size) : malloc(size);
  }
  size_t room = EMBEDDED_LIMIT - g_embedded_bytes;
  if (size > room || sizeof(EmbeddedAlloc) > room - size) {
    g_embedded_oom = 1;
    return NULL;
  }
  // libc has zeroed pages at hand: a large table costs only what is used of it.
  EmbeddedAlloc *a = zero ? calloc(1u, sizeof(*a) + size) : malloc(sizeof(*a) + size);
  if (a == NULL) {
    return NULL;
  }
  a->link.prev = NULL;
  a->link.next = g_embedded_alloc;
  a->link.size = size;
  if (g_embedded_alloc != NULL) {
    g_embedded_alloc->link.prev = a;
  }
  g_embedded_alloc = a;
  g_embedded_bytes += sizeof(*a) + size;
  return a + 1;
}

static void *embedded_malloc(size_t size) {
  return embedded_block(size, 0);
}

static void embedded_free(void *p) {
  if (p == NULL || !g_embedded_active) {
    free(p);
    return;
  }
  EmbeddedAlloc *a = (EmbeddedAlloc *)p - 1;
  if (a->link.prev != NULL) {
    a->link.prev->link.next = a->link.next;
  } else {
    g_embedded_alloc = a->link.next;
  }
  if (a->link.next != NULL) {
    a->link.next->link.prev = a->link.prev;
  }
  g_embedded_bytes -= sizeof(*a) + a->link.size;
  free(a);
}

static void *embedded_calloc(size_t count, size_t size) {
  if (size != 0 && count > SIZE_MAX / size) {
    return NULL;
  }
  return embedded_block(count * size, 1);
}

static void *embedded_realloc(void *ptr, size_t size) {
  if (!g_embedded_active) {
    return realloc(ptr, size);
  }
  if (ptr == NULL) {
    return embedded_malloc(size);
  }
  EmbeddedAlloc *a = (EmbeddedAlloc *)ptr - 1;
  if (size <= a->link.size) {
    return ptr;
  }
  // Grown in place where libc can: a copy would hold both blocks at once.
  size_t more = size - a->link.size;
  if (more > EMBEDDED_LIMIT - g_embedded_bytes) {
    g_embedded_oom = 1;
    return NULL;
  }
  a = realloc(a, sizeof(*a) + size);
  if (a == NULL) {
    return NULL;
  }
  a->link.size = size;
  if (a->link.prev != NULL) {
    a->link.prev->link.next = a;
  } else {
    g_embedded_alloc = a;
  }
  if (a->link.next != NULL) {
    a->link.next->link.prev = a;
  }
  g_embedded_bytes += more;
  return a + 1;
}

static char *embedded_strndup(const char *s, size_t n) {
  size_t len = strnlen(s, n);
  char *out = embedded_malloc(len + 1);
  if (out != NULL) {
    memcpy(out, s, len);
    out[len] = '\0';
  }
  return out;
}

static char *embedded_strdup(const char *s) {
  return embedded_strndup(s, strlen(s));
}

static void embedded_alloc_reset(void) {
  while (g_embedded_alloc != NULL) {
    embedded_free(g_embedded_alloc + 1);
  }
  g_embedded_active = 0;
  g_embedded_oom = 0;
}

static void embedded_free_stream_buffer(char *buf) {
  free(buf);
}

static char *embedded_copy_proof(char *buf) {
  if (!g_embedded_active) {
    return buf;
  }
  char *proof = embedded_strdup(buf);
  free(buf);
  return proof;
}
