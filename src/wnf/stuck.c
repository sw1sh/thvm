// wnf_stuck - the ASSIGN and AFTER cells wnf left stuck in one realize step.
// A write whose src is no kernel yet (an AFTER whose dep has not fired) stays
// stuck until the next materialize, yet wnf walks its src again on every path
// that reaches it: exponential in a chain of pending writes each read through
// several views, as py's lazy contiguous() in a sort network.  realize opens a
// step around each wnf pass; materialize, which may compile a src at any depth,
// and a collection, which moves cells, drop every entry.  An entry also keeps
// the cell's two slots as wnf read them, so a rewritten cell is live again.

typedef struct { u64 loc; Term s0, s1; u32 gen; } WnfStuck;
static WnfStuck *WNF_STUCK      = NULL;
static u32       WNF_STUCK_CAP  = 0;   // power of two, kept at most half full
static u32       WNF_STUCK_LEN  = 0;   // entries of the open step
static u32       WNF_STUCK_GEN  = 0;   // the open step, 0 for none
static u32       WNF_STUCK_LAST = 0;   // the last generation handed out

static u32 wnf_stuck_fresh(void) {
  WNF_STUCK_LEN = 0;
  if (++WNF_STUCK_LAST == 0) {
    WNF_STUCK_LAST = 1;
    if (WNF_STUCK != NULL) {
      memset(WNF_STUCK, 0, (size_t)WNF_STUCK_CAP * sizeof(WnfStuck));
    }
  }
  return WNF_STUCK_LAST;
}

// loc's entry in the open step, or the free slot it would take.
static WnfStuck *wnf_stuck_slot(u64 loc) {
  u32 mask = WNF_STUCK_CAP - 1;
  for (u32 i = (u32)((loc * 0x9e3779b97f4a7c15ULL) >> 32) & mask;; i = (i + 1) & mask) {
    WnfStuck *e = &WNF_STUCK[i];
    if (e->gen != WNF_STUCK_GEN || e->loc == loc) {
      return e;
    }
  }
}

// Whether wnf left the cell at loc stuck in the open step, its slots unchanged.
fn int wnf_stuck(u64 loc) {
  if (WNF_STUCK_GEN == 0 || WNF_STUCK_LEN == 0) {
    return 0;
  }
  WnfStuck const *e = wnf_stuck_slot(loc);
  return e->gen == WNF_STUCK_GEN && e->s0 == heap_read(loc + 0) && e->s1 == heap_read(loc + 1);
}

// Record the cell at loc stuck, with the slots wnf read before it walked them.
fn void wnf_stuck_add(u64 loc, Term s0, Term s1) {
  if (WNF_STUCK_GEN == 0) {
    return;
  }
  if (2 * (WNF_STUCK_LEN + 1) > WNF_STUCK_CAP) {
    WnfStuck *old  = WNF_STUCK;
    u32       ocap = WNF_STUCK_CAP;
    WNF_STUCK_CAP  = ocap != 0 ? 2 * ocap : 1024;
    WNF_STUCK      = (WnfStuck *)calloc(WNF_STUCK_CAP, sizeof(WnfStuck));
    if (WNF_STUCK == NULL) {
      thvm_fatal("wnf_stuck_add: out of memory");
    }
    for (u32 i = 0; i < ocap; i++) {
      if (old[i].gen == WNF_STUCK_GEN) {
        *wnf_stuck_slot(old[i].loc) = old[i];
      }
    }
    free(old);
  }
  WnfStuck *e = wnf_stuck_slot(loc);
  if (e->gen != WNF_STUCK_GEN) {
    WNF_STUCK_LEN++;
  }
  *e = (WnfStuck){ .loc = loc, .s0 = s0, .s1 = s1, .gen = WNF_STUCK_GEN };
}

// Open a step; returns the enclosing one for wnf_stuck_close.
fn u32 wnf_stuck_open(void) {
  u32 prev = WNF_STUCK_GEN;
  WNF_STUCK_GEN = wnf_stuck_fresh();
  return prev;
}

// Close a step.  An enclosing step reopens empty: what ran inside may have
// compiled a src it recorded stuck.
fn void wnf_stuck_close(u32 prev) {
  WNF_STUCK_LEN = 0;
  WNF_STUCK_GEN = prev != 0 ? wnf_stuck_fresh() : 0;
}

// Forget every entry of the open step.
fn void wnf_stuck_drop(void) {
  if (WNF_STUCK_GEN != 0) {
    WNF_STUCK_GEN = wnf_stuck_fresh();
  }
}
