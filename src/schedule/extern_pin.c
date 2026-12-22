// schedule/extern_pin.c - external-caller pin table.
//
// Tracks every Term that a foreign caller (today: the WL
// LibraryLink bridge) is currently holding outside the heap,
// so the GC marks (gc_mark.c) can treat them as live roots.
// Without this, the trace can't see those references and
// would reclaim their backing buffers between realizes.
//
// Capacity is generous and saturated push silently drops:
// over-preserving until the next thvm_init / thvm_free is
// safe; dropping a real pin is not.  Linear-scan unpin keeps
// the implementation trivial; a hash table would be premature.
//
// Raised 2048 -> 65536: a cold JIT capture of the Krea DiT holds a WL TTerm
// wrapper per cached weight (~500) PLUS per realized velocity-net intermediate
// (~800), well past 2048.  Beyond the old cap extern_pin_term SILENTLY DROPPED
// the excess, so mark_gc_preserve never reached those buffers -- the
// capture-recycle mark-park sweep then parked a still-live weight/intermediate
// and the replay read a recycled buffer (wrong image).  The capture-sweep's
// mark_heap_rooted_preserve overlay now backstops correctness regardless of
// this cap, but an uncapped pin table keeps every other preserve path (Cheney
// re-root, fwd_reclaim) exact too.  65536 Terms = 512 KB static, negligible.
#define EXTERN_PINNED_TERMS_CAP 65536

static Term EXTERN_PINNED_TERMS    [EXTERN_PINNED_TERMS_CAP];
static u32  EXTERN_PINNED_TERMS_LEN = 0;

fn void extern_pin_term(Term t) {
  if (t == 0) return;
  if (EXTERN_PINNED_TERMS_LEN >= EXTERN_PINNED_TERMS_CAP) return;
  EXTERN_PINNED_TERMS[EXTERN_PINNED_TERMS_LEN++] = t;
}

fn void extern_unpin_term(Term t) {
  if (t == 0) return;
  for (u32 i = 0; i < EXTERN_PINNED_TERMS_LEN; i++) {
    if (EXTERN_PINNED_TERMS[i] == t) {
      EXTERN_PINNED_TERMS[i] = EXTERN_PINNED_TERMS[EXTERN_PINNED_TERMS_LEN - 1];
      EXTERN_PINNED_TERMS_LEN--;
      return;
    }
  }
}

fn void extern_pin_clear(void) {
  EXTERN_PINNED_TERMS_LEN = 0;
}

// Handle table: maps a host-assigned handle id (e.g. a Wolfram
// ManagedLibraryExpression id) to the Term it pins.  The host
// creates a handle, calls extern_pin_handle_set(handle_id, term)
// to associate, and the host's GC eventually calls
// extern_pin_handle_drop(handle_id) which releases the pin.
//
// WL's ManagedLibraryExpression ids are monotonically increasing
// across the entire kernel session -- once a long-running test
// suite or notebook drives the counter past the array cap, every
// subsequent associate would silently drop, breaking the pin /
// GC contract.  We grow the backing array on demand instead.

static Term *EXTERN_PIN_HANDLES = NULL;
static u64   EXTERN_PIN_HANDLE_CAP = 0;

static void extern_pin_handle_reserve(u64 id) {
  if (id < EXTERN_PIN_HANDLE_CAP) {
    return;
  }
  u64 new_cap = EXTERN_PIN_HANDLE_CAP > 0 ? EXTERN_PIN_HANDLE_CAP : 8192u;
  while (id >= new_cap) {
    if (new_cap > (u64)SIZE_MAX / sizeof(Term) / 2u) {
      thvm_fatal("extern_pin_handle_reserve: handle table size overflow");
    }
    new_cap *= 2u;
  }
  Term *grown = (Term *)realloc(EXTERN_PIN_HANDLES, (size_t)new_cap * sizeof(Term));
  if (grown == NULL) {
    thvm_fatal("extern_pin_handle_reserve: out of memory");
  }
  EXTERN_PIN_HANDLES = grown;
  for (u64 i = EXTERN_PIN_HANDLE_CAP; i < new_cap; i++) {
    EXTERN_PIN_HANDLES[i] = 0;
  }
  EXTERN_PIN_HANDLE_CAP = new_cap;
}

fn void extern_pin_handle_set(u64 id, Term t) {
  extern_pin_handle_reserve(id);
  EXTERN_PIN_HANDLES[id] = t;
  extern_pin_term(t);
}

// Look up the current Term for a handle id; returns 0 if the
// handle is unknown.  Used by the WL bridge to refresh stale raw
// Term values after a copying GC moves the handle's referenced
// loc; the C-side EXTERN_PIN_HANDLES table is the source of truth.
fn Term extern_pin_handle_get(u64 id) {
  if (id >= EXTERN_PIN_HANDLE_CAP) return 0;
  return EXTERN_PIN_HANDLES[id];
}

fn void extern_pin_handle_drop(u64 id) {
  if (id >= EXTERN_PIN_HANDLE_CAP) return;
  Term t = EXTERN_PIN_HANDLES[id];
  if (t == 0) return;
  extern_unpin_term(t);
  EXTERN_PIN_HANDLES[id] = 0;
}

fn void extern_pin_handle_clear(void) {
  if (EXTERN_PIN_HANDLES == NULL) return;
  memset(EXTERN_PIN_HANDLES, 0, EXTERN_PIN_HANDLE_CAP * sizeof(Term));
}
