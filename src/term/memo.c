// Keys are exact constructor handles and either another handle or a
// traversal parameter. Keep each table local to one walk, before any
// collection or heap rollback. A full table only loses cache hits.
enum { TERM_MEMO_WARM = 256u };

typedef struct {
  Term a, b;
  u64  result;
} TermMemoSlot;

typedef struct {
  TermMemoSlot *slots;
  u32 cap, count;
} TermMemo;

fn u32 term_memo_slot(TermMemoSlot *slots, u32 cap, Term a, Term b) {
  u64 h = (a ^ (a >> 25u)) * 0x9e3779b97f4a7c15ull + b * 0xc2b2ae3d27d4eb4full;
  u32 i = (u32)(h ^ (h >> 32u)) & (cap - 1u);
  while (slots[i].a && (slots[i].a != a || slots[i].b != b)) {
    i = (i + 1u) & (cap - 1u);
  }
  return i;
}

static u8 term_memo_grow(TermMemo *m) {
  if (m->cap >= (1u << 17u)) {
    return 0u;
  }
  u32 cap = m->cap ? 2u * m->cap : 128u;
  TermMemoSlot *slots = calloc(cap, sizeof *slots);
  if (!slots) {
    return 0u;
  }
  for (u32 i = 0u; i < m->cap; i++) {
    TermMemoSlot x = m->slots[i];
    if (x.a) {
      slots[term_memo_slot(slots, cap, x.a, x.b)] = x;
    }
  }
  free(m->slots);
  m->slots = slots;
  m->cap = cap;
  return 1u;
}

fn u8 term_memo(TermMemo *m, Term a, Term b, u64 *value, u8 store) {
  if (!m->cap && (!store || !term_memo_grow(m))) {
    return 0u;
  }
  u32 h = term_memo_slot(m->slots, m->cap, a, b);
  if (m->slots[h].a) {
    *value = m->slots[h].result;
    return 1u;
  }
  if (store) {
    if (2u * m->count >= m->cap) {
      if (!term_memo_grow(m)) {
        return 0u;
      }
      h = term_memo_slot(m->slots, m->cap, a, b);
    }
    m->slots[h] = (TermMemoSlot){a, b, *value};
    m->count++;
  }
  return 0u;
}

fn u8 term_memo_seen(TermMemo *m, Term a, Term b) {
  u64 value = 0u;
  return term_memo(m, a, b, &value, 1u);
}

fn void term_memo_free(TermMemo *m) {
  if (m->slots) {
    free(m->slots);
  }
}

// A repeated pair has already been processed in full. Matching and
// unification only extend a substitution during a successful walk.
fn u8 term_memo_repeat(TermMemo *m, u64 *visits, Term a, Term b) {
  if (++*visits <= TERM_MEMO_WARM) {
    return 0u;
  }
  if (*visits == TERM_MEMO_WARM + 1u) {
    *m = (TermMemo){0};
  }
  return term_memo_seen(m, a, b);
}
