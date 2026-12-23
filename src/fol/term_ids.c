// The order in which Vampire's term sharing first builds each term
// (Indexing/TermSharing.cpp): a distinct non-variable term takes the next
// number once its arguments have theirs. Literal::create puts the sides of
// an equation in that order (Kernel/Term.cpp:1535), so the numbers decide
// which side superposition and the indexes read first. A term is known by
// its structural hash, two independent 64-bit words.

typedef struct {
  u64 h1, h2;
} CnfTermKey;

#define CNF_TERM_PAGE 2048u
#define CNF_TERM_HOT 1024u

typedef struct {
  u64 h1, h2;
  u32 id;
} CnfTermHot;

typedef struct {
  CnfTermHot   recent[CNF_TERM_HOT];
  CnfTermKey **key;      // full keys in the order of the numbers
  u32         *index;
  u32          cap, n;
} CnfTermIds;

// What a walk reads for a variable: its number under another naming (id 0,
// the hash of that variable), or the term a substitution gives it.
typedef struct {
  u64 h1, h2;
  u32 id;
  u8  set;
} CnfTermVal;

// fresh is told the head of every term that gets a number.
typedef struct {
  const CnfTermVal *var;
  u32               n_var;
  void            (*fresh)(void *ctx, u32 label);
  void             *ctx;
} CnfTermWalk;

static inline u64 cnf_term_mix(u64 h, u64 x) {
  h ^= x + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
  return h * 0xBF58476D1CE4E5B9ull;
}

static void cnf_term_ids_free(CnfTermIds *ids) {
  for (u32 i = 0u; i < ids->n; i += CNF_TERM_PAGE) {
    free(ids->key[i / CNF_TERM_PAGE]);
  }
  free(ids->key);
  free(ids->index);
  memset(ids, 0, sizeof *ids);
}

// The index stores a one-based number in the low bits and a key fragment
// in the remaining bits. Compare both complete hashes before a hit.
fn u32 cnf_term_ids_tag(u64 h2, u32 mask) {
  return (u32)(h2 >> 32) & ~mask;
}

fn CnfTermKey *cnf_term_ids_key(const CnfTermIds *ids, u32 i) {
  return &ids->key[i / CNF_TERM_PAGE][i % CNF_TERM_PAGE];
}

static u8 cnf_term_ids_grow(CnfTermIds *ids) {
  u32 nc = ids->cap ? 2u * ids->cap : 2u * CNF_TERM_PAGE;
  if (nc <= ids->cap) {
    return 0u;
  }
  u32 *index = (u32 *)calloc(nc, sizeof(u32));
  if (index == NULL) {
    return 0u;
  }
  size_t pages = nc / (2u * CNF_TERM_PAGE);
  CnfTermKey **keys = (CnfTermKey **)realloc(ids->key, pages * sizeof(CnfTermKey *));
  if (keys == NULL) {
    free(index);
    return 0u;
  }
  ids->key = keys;
  u32 mask = nc - 1u;
  for (u32 i = 0u; i < ids->n; i++) {
    CnfTermKey *k = cnf_term_ids_key(ids, i);
    u32 h = (u32)k->h1 & mask;
    while (index[h]) {
      h = (h + 1u) & mask;
    }
    index[h] = cnf_term_ids_tag(k->h2, mask) | (i + 1u);
  }
  free(ids->index);
  ids->index = index;
  ids->cap = nc;
  return 1u;
}

static u32 cnf_term_ids_find(CnfTermIds *ids, u64 h1, u64 h2) {
  if (!ids->cap && !cnf_term_ids_grow(ids)) {
    return ~0u;
  }
  u32 mask = ids->cap - 1u;
  u32 tag  = cnf_term_ids_tag(h2, mask);
  u32 h    = (u32)h1 & mask;
  while (ids->index[h]) {
    u32 slot = ids->index[h];
    if ((slot & ~mask) == tag) {
      u32         id = slot & mask;
      CnfTermKey *k  = cnf_term_ids_key(ids, id - 1u);
      if (k->h1 == h1 && k->h2 == h2) {
        return id;
      }
    }
    h = (h + 1u) & mask;
  }
  if (ids->n == ids->cap / 2u) {
    if (!cnf_term_ids_grow(ids)) {
      return ~0u;
    }
    return cnf_term_ids_find(ids, h1, h2);
  }
  u32 i = ids->n;
  if (i % CNF_TERM_PAGE == 0u) {
    CnfTermKey *page = (CnfTermKey *)malloc(CNF_TERM_PAGE * sizeof(CnfTermKey));
    if (page == NULL) {
      return ~0u;
    }
    ids->key[i / CNF_TERM_PAGE] = page;
  }
  *cnf_term_ids_key(ids, i) = (CnfTermKey){ h1, h2 };
  ids->index[h] = tag | ++ids->n;
  return ids->n;
}

// The number of the term with this hash, the next one if it has none.
fn u32 cnf_term_ids_put(CnfTermIds *ids, u64 h1, u64 h2) {
  CnfTermHot *a = &ids->recent[(u32)h1 & (CNF_TERM_HOT - 1u)];
  if (a->id && a->h1 == h1 && a->h2 == h2) {
    return a->id;
  }
  u32 id = cnf_term_ids_find(ids, h1, h2);
  if (id != ~0u) {
    *a = (CnfTermHot){ h1, h2, id };
  }
  return id;
}

static u8 cnf_term_ids_copy(CnfTermIds *to, const CnfTermIds *from) {
  memset(to, 0, sizeof *to);
  for (u32 i = 0u; i < from->n; i++) {
    const CnfTermKey *k = cnf_term_ids_key(from, i);
    if (cnf_term_ids_find(to, k->h1, k->h2) == ~0u) {
      cnf_term_ids_free(to);
      return 0u;
    }
  }
  return 1u;
}

// The structural hash of t; every non-variable subterm not seen before
// gets the next number, innermost first, left to right (Term::create order).
static u32 cnf_term_see(CnfTermIds *ids, const CnfTermWalk *w, Term t, u64 *h1, u64 *h2, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    u32 v = term_ext(t);
    if (w != NULL && v < w->n_var && w->var[v].set) {
      *h1 = w->var[v].h1;
      *h2 = w->var[v].h2;
      return w->var[v].id;
    }
    *h1 = cnf_term_mix(0x1234567ull, v);
    *h2 = cnf_term_mix(0x7654321ull, (u64)v * 31u);
    return 0u;
  }
  u32 n = term_ctr_n(t);
  u64 a = cnf_term_mix(0xABCDEFull, ((u64)term_ext(t) << 8) ^ n);
  u64 b = cnf_term_mix(0xFEDCBAull, ((u64)term_ext(t) << 16) ^ (n * 7u));
  for (u32 i = 0; i < n && depth < 512u; i++) {
    u64 c1, c2;
    cnf_term_see(ids, w, term_ctr_at(t, i), &c1, &c2, depth + 1u);
    a = cnf_term_mix(a, c1);
    b = cnf_term_mix(b ^ (u64)i, c2);
  }
  *h1 = a;
  *h2 = b;
  u32 known = ids->n;
  u32 id = cnf_term_ids_put(ids, a, b);
  if (w != NULL && w->fresh != NULL && ids->n != known) {
    w->fresh(w->ctx, term_ext(t));
  }
  return id;
}

// The number of a literal, which the sharing numbers apart from the terms:
// p and ~p are two literals, a = b and b = a are one.
static u32 cnf_lit_see(CnfTermIds *terms, CnfTermIds *lits, const CnfTermWalk *w, Term atom, u8 sign,
                       u64 *h1, u64 *h2) {
  u32 n = term_ctr_n(atom);
  u64 a = cnf_term_mix(0xABCDEFull + sign, ((u64)term_ext(atom) << 8) ^ n);
  u64 b = cnf_term_mix(0xFEDCBAull + sign, ((u64)term_ext(atom) << 16) ^ (n * 7u));
  u64 c[2][2];
  u8  eq = n == 2u && fol_atom_is_eq(atom);
  for (u32 i = 0u; i < n; i++) {
    u64 *x = c[eq ? i : 0u];
    cnf_term_see(terms, w, term_ctr_at(atom, i), &x[0], &x[1], 1u);
    if (!eq) {
      a = cnf_term_mix(a, x[0]);
      b = cnf_term_mix(b ^ (u64)i, x[1]);
    }
  }
  if (eq) {
    u32 less = c[1][0] < c[0][0];
    a = cnf_term_mix(cnf_term_mix(a, c[less][0]), c[1u - less][0]);
    b = cnf_term_mix(cnf_term_mix(b, c[less][1]) ^ 1ull, c[1u - less][1]);
  }
  *h1 = a;
  *h2 = b;
  return cnf_term_ids_put(lits, a, b);
}
