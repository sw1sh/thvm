// Vampire 5.0.1's substitution tree, ported for the order in which it
// returns unification partners (Indexing/SubstitutionTree.hpp,
// SubstitutionTree_impl.hpp, SubstitutionTree_Nodes.hpp).
//
// Vampire numbers a clause when it creates it, and among passive clauses
// of equal weight, age and input type it activates the lower number first.
// A given clause's conclusions are numbered in the order its inference
// rules meet their partners, which is the order these trees return them.
// The clausal engine's Vampire mode (THVM_FOL_VGEN, src/fol/vgen.c) keeps
// the generating indices in this structure so its conclusions come out in
// that order.
//
// The tree stores the substitution {S0 -> t0, ..., Sn -> tn} of a key
// (a literal's arguments, or a term and its sort) with its variables
// renamed in order of first occurrence.  A node binds its childVar to the
// term each child holds; a child's term may contain special variables
// that nodes further down bind.  What fixes the retrieval order:
//
// - Insertion with REORDERING (SubstitutionTree_impl.hpp:84-298): a node
//   with a single child that the key would not descend into is removed
//   and its binding postponed; postponed bindings are put back above the
//   node the key stops at, the ones whose term holds no special variable
//   first, each kind by decreasing variable.  New special variables are
//   numbered in left-to-right preorder of the disagreement positions; a
//   new chain binds the remaining variables highest first.
// - Children (SubstitutionTree_Nodes.hpp, SubstitutionTree.hpp:411-516):
//   an intermediate node keeps up to three children in insertion order
//   (a removal moves the last child into the hole) and turns into a list
//   sorted by top symbol, variables first, when a fourth arrives; a leaf
//   keeps up to six entries newest first and then turns into a list
//   sorted by (clause number, literal, term), Index.hpp:42-110, a term
//   compared by its address, which follows its age.
// - Retrieval (SubstitutionTree.hpp:1272-1400): depth first; where the
//   node's variable is bound to a function term the child with that top
//   comes first, then the variable children, else all children in order.
//   Whether that binding is a variable is the same under every most
//   general unifier, so any complete unifier reproduces the order.

#define VT_NONE 0xFFFFFFFFu

enum { VT_FUN = 0u, VT_VAR = 1u, VT_SVAR = 2u, VT_QVAR = 3u };

typedef struct {
  u32 sym;      // label, or variable number
  u32 args;     // first argument slot
  u16 n;
  u8  kind;
  u8  shared;   // 0: a node's private copy, which holds special variables
} VtCell;

typedef struct {
  u64  num;     // the clause's Vampire number (leaf order)
  u32  id;      // clause id
  u32  made;    // leaf order inside one clause: the literal's number, 0 unknown
  u32  lit : 8; // literal index
  u32  sub : 24;  // which term of the literal (term trees)
  u32  age;     // leaf order inside one clause and literal: the term's age
} VtEnt;

typedef struct {
  u32    child_var;
  u32    n;
  union {
    u32 small[4];  // the fourth child triggers the move to sorted storage
    struct { u32   *kid; u32 cap_kid; };
    struct { VtEnt *ent; u32 cap_ent, dead; };
  };
  u8     leaf;
  u8     sorted;
  u8     tkind;      // the top of the node's term, which its parent's child
  u32    tsym;       // lookup reads: a node's term keeps its top in place
  u32    term;
} VtNode;

typedef struct {
  u32 root;
  u32 next_var;
} VtTree;

typedef struct {
  u32 parent;   // VT_NONE: the tree's root
  u32 pos;
} VtRef;

typedef struct {
  u32 var;
  u32 orig;
  u8  spec;     // orig holds special variables (a private cell)
} VtSplit;

typedef struct FolVtS {
  VtCell *cell;   u32 n_cell, cap_cell;
  u32    *slot;   u32 n_slot, cap_slot;
  u32    *htab;   u32 hcap, hn;        // interned shared cells
  VtNode *node;   u32 n_node, cap_node;
  u32    *freen;  u32 n_free, cap_free;
  u32    *svb;    u32 cap_svb, n_svb;  // insertion: special variable bindings
  u32    *svu;    u32 cap_svu, n_svu;  // indices ever set in svb since vt_sv_init
  VtSplit *spl;   u32 n_spl, cap_spl;  // insertion: postponed splits
  u32    *wst;    u32 n_wst, cap_wst;  // insertion and removal: walk stack
  u32    *cbnd;   u32 cap_cbnd;        // retrieval: each cell's binding (variables are interned: one cell each)
  u32    *varc[4]; u32 cap_varc[4];    // the shared cell of each variable, VT_NONE before its first use
  u32    *trail;  u32 n_trail, cap_trail;
  u32    *occ;    u32 cap_occ, occ_epoch; // occurs check: the cells it has visited
  u32    *ost;    u32 cap_ost;            // occurs check: cells to visit
  u32    *ren;    u32 cap_ren;         // key normalization: var -> number
  u32    *ren_used; u32 n_ren_used, cap_ren_used;
  u8      oom;     // the operation gave up (vt_done)
  u8      placed;  // the insertion reached its leaf
  u8      mutation_failed; // an incomplete update may have left unlinked children
  u8      rigid;   // retrieval: variables of this kind stay (VT_VAR: instances of the query, VT_QVAR: generalizations)
  u8      stop;    // retrieval: set by the callback that wants no more entries
  u32     late_lo, late_hi; // the symbols in [late_lo, late_hi) are younger than all others
} FolVt;

static u32 vt_grow_cap(u32 nc, u32 need, size_t sz) {
  while (nc < need) {
    if (nc > UINT32_MAX / 2u) {
      return 0u;
    }
    nc *= 2u;
  }
  return sz != 0u && nc <= SIZE_MAX / sz ? nc : 0u;
}

static u8 vt_grow(void **p, u32 *cap, u32 need, size_t sz) {
  if (need <= *cap) {
    return 1u;
  }
  u32 nc = vt_grow_cap(*cap == 0u ? 4u : *cap, need, sz);
  if (nc == 0u) {
    return 0u;
  }
  void *q = realloc(*p, (size_t)nc * sz);
  if (q == NULL) {
    return 0u;
  }
  *p = q;
  *cap = nc;
  return 1u;
}

fn u32 *vt_children(VtNode *nd) {
  return nd->sorted ? nd->kid : nd->small;
}

static void vt_node_release(VtNode *nd) {
  if (nd->leaf) {
    free(nd->ent);
  } else if (nd->sorted) {
    free(nd->kid);
  }
}

static void fol_vt_free(FolVt *x) {
  if (x == NULL) {
    return;
  }
  for (u32 i = 0; i < x->n_node; i++) {
    vt_node_release(&x->node[i]);
  }
  free(x->cell); free(x->slot); free(x->htab); free(x->node); free(x->freen);
  free(x->svb); free(x->svu); free(x->spl); free(x->wst); free(x->trail); free(x->ren);
  free(x->ren_used); free(x->cbnd); free(x->occ); free(x->ost);
  for (u32 k = 0; k < 4u; k++) {
    free(x->varc[k]);
  }
  free(x);
}

// --- cells ----------------------------------------------------------

static u32 vt_slots(FolVt *x, u32 n) {
  if (!vt_grow((void **)&x->slot, &x->cap_slot, x->n_slot + n + 1u, sizeof(u32))) {
    x->oom = 1u;
    return VT_NONE;
  }
  u32 s = x->n_slot;
  x->n_slot += n;
  return s;
}

static u32 vt_cell_raw(FolVt *x, u8 kind, u32 sym, u16 n, u8 shared) {
  u32 old = x->cap_cbnd;
  if (!vt_grow((void **)&x->cell, &x->cap_cell, x->n_cell + 1u, sizeof(VtCell)) ||
      !vt_grow((void **)&x->cbnd, &x->cap_cbnd, x->n_cell + 1u, sizeof(u32))) {
    x->oom = 1u;
    return VT_NONE;
  }
  for (u32 i = old; i < x->cap_cbnd; i++) {
    x->cbnd[i] = VT_NONE;
  }
  u32 args = (n > 0u) ? vt_slots(x, n) : 0u;
  if (args == VT_NONE) {
    return VT_NONE;
  }
  u32 c = x->n_cell++;
  x->cell[c] = (VtCell){ .sym = sym, .args = args, .n = n, .kind = kind, .shared = shared };
  return c;
}

// Variables and constants differ only in a few low bits: without the
// final mix they fill one run of the linear-probing table.
static u32 vt_hash(u8 kind, u32 sym, u16 n, const u32 *a) {
  u64 h = 0x9E3779B97F4A7C15ull ^ ((u64)kind << 40) ^ ((u64)n << 32) ^ sym;
  for (u16 i = 0; i < n; i++) {
    h = (h ^ a[i]) * 0x100000001B3ull;
    h ^= h >> 29;
  }
  h ^= h >> 33;
  h *= 0xFF51AFD7ED558CCDull;
  h ^= h >> 33;
  h *= 0xC4CEB9FE1A85EC53ull;
  h ^= h >> 33;
  return (u32)h;
}

static u8 vt_rehash(FolVt *x, u32 ncap) {
  u32 *t = (u32 *)malloc((size_t)ncap * sizeof(u32));
  if (t == NULL) {
    return 0u;
  }
  for (u32 i = 0; i < ncap; i++) {
    t[i] = VT_NONE;
  }
  for (u32 i = 0; i < x->hcap; i++) {
    u32 c = x->htab[i];
    if (c == VT_NONE) {
      continue;
    }
    const VtCell *e = &x->cell[c];
    const u32 *args = e->n ? x->slot + e->args : NULL;
    u32 h = vt_hash(e->kind, e->sym, e->n, args) & (ncap - 1u);
    while (t[h] != VT_NONE) {
      h = (h + 1u) & (ncap - 1u);
    }
    t[h] = c;
  }
  free(x->htab);
  x->htab = t;
  x->hcap = ncap;
  return 1u;
}

// The shared cell (kind, sym, a[0..n)), created on first use.
static u32 vt_intern(FolVt *x, u8 kind, u32 sym, u16 n, const u32 *a) {
  if ((x->hn + 1u) * 2u > x->hcap && !vt_rehash(x, x->hcap ? x->hcap * 2u : 1024u)) {
    x->oom = 1u;
    return VT_NONE;
  }
  u32 h = vt_hash(kind, sym, n, a) & (x->hcap - 1u);
  for (;;) {
    u32 c = x->htab[h];
    if (c == VT_NONE) {
      break;
    }
    const VtCell *e = &x->cell[c];
    if (e->kind == kind && e->sym == sym && e->n == n &&
        (n == 0u || memcmp(&x->slot[e->args], a, (size_t)n * sizeof(u32)) == 0)) {
      return c;
    }
    h = (h + 1u) & (x->hcap - 1u);
  }
  u32 c = vt_cell_raw(x, kind, sym, n, 1u);
  if (c == VT_NONE) {
    return VT_NONE;
  }
  for (u16 i = 0; i < n; i++) {
    x->slot[x->cell[c].args + i] = a[i];
  }
  x->htab[h] = c;
  x->hn++;
  return c;
}

static u32 vt_add_var(FolVt *x, u8 kind, u32 v) {
  if (v >= x->cap_varc[kind]) {
    u32 old = x->cap_varc[kind];
    if (!vt_grow((void **)&x->varc[kind], &x->cap_varc[kind], v + 1u, sizeof(u32))) {
      x->oom = 1u;
      return VT_NONE;
    }
    for (u32 i = old; i < x->cap_varc[kind]; i++) {
      x->varc[kind][i] = VT_NONE;
    }
  }
  u32 c = vt_intern(x, kind, v, 0u, NULL);
  x->varc[kind][v] = c;
  return c;
}

fn u32 vt_var(FolVt *x, u8 kind, u32 v) {
  if (v < x->cap_varc[kind] && x->varc[kind][v] != VT_NONE) {
    return x->varc[kind][v];
  }
  return vt_add_var(x, kind, v);
}

static void vt_ren_reset(FolVt *x) {
  for (u32 i = 0; i < x->n_ren_used; i++) {
    x->ren[x->ren_used[i]] = VT_NONE;
  }
  x->n_ren_used = 0u;
}

// A thvm term as a shared cell, its variables numbered in order of first
// occurrence, left to right (Renaming::normalizeVariables over Vampire's
// VariableIterator, Kernel/TermIterators.cpp:29-59).
static u32 vt_from_term(FolVt *x, Term t, u8 vkind, u32 depth) {
  if (term_tag(t) == TAG_FVR) {
    u32 id = term_ext(t);
    u32 old = x->cap_ren;
    if (!vt_grow((void **)&x->ren, &x->cap_ren, id + 1u, sizeof(u32))) {
      x->oom = 1u;
      return VT_NONE;
    }
    for (u32 i = old; i < x->cap_ren; i++) {
      x->ren[i] = VT_NONE;
    }
    if (x->ren[id] == VT_NONE) {
      if (!vt_grow((void **)&x->ren_used, &x->cap_ren_used, x->n_ren_used + 1u, sizeof(u32))) {
        x->oom = 1u;
        return VT_NONE;
      }
      x->ren[id] = x->n_ren_used;
      x->ren_used[x->n_ren_used++] = id;
    }
    return vt_var(x, vkind, x->ren[id]);
  }
  if (term_tag(t) != TAG_CTR || depth > 256u) {
    x->oom = 2u;
    return VT_NONE;
  }
  u32 n = term_ctr_n(t);
  u32 buf[64];
  u32 *a = (n <= 64u) ? buf : (n <= 0xFFFFu) ? (u32 *)malloc((size_t)n * sizeof(u32)) : NULL;
  if (a == NULL) {
    x->oom = (n > 0xFFFFu) ? 2u : 1u;
    return VT_NONE;
  }
  u32 r = VT_NONE;
  u32 i = 0u;
  for (; i < n; i++) {
    a[i] = vt_from_term(x, term_ctr_at(t, i), vkind, depth + 1u);
    if (a[i] == VT_NONE) {
      break;
    }
  }
  if (i == n) {
    r = vt_intern(x, VT_FUN, term_ext(t), (u16)n, a);
  }
  if (a != buf) {
    free(a);
  }
  return r;
}

static u8 vt_is_var(const FolVt *x, u32 c) {
  return x->cell[c].kind != VT_FUN;
}

// TermList::sameTop.
static u8 vt_same_top(const FolVt *x, u32 a, u32 b) {
  return x->cell[a].kind == x->cell[b].kind && x->cell[a].sym == x->cell[b].sym;
}

// TermList::Top::compare (Kernel/Term.hpp:233-254): variables before
// function symbols; variables by (number, special); functions by age.
static int vt_top_cmp(const FolVt *x, u8 ka, u32 sa, u8 kb, u32 sb) {
  u8 fa = (ka == VT_FUN), fb = (kb == VT_FUN);
  if (fa != fb) {
    return fa ? 1 : -1;
  }
  if (fa) {
    u8 la = sa >= x->late_lo && sa < x->late_hi, lb = sb >= x->late_lo && sb < x->late_hi;
    if (la != lb) {
      return la ? 1 : -1;
    }
  }
  if (sa != sb) {
    return (sa < sb) ? -1 : 1;
  }
  if (!fa && ka != kb) {
    return (ka == VT_SVAR) ? 1 : -1;
  }
  return 0;
}

// TermList equality: shared cells are interned, and a private copy holds
// a special variable no key does.
static u8 vt_eq(u32 a, u32 b) {
  return a == b;
}

static u8 vt_has_spec(const FolVt *x, u32 c) {
  return x->cell[c].kind == VT_FUN && !x->cell[c].shared;
}

// Term::cloneNonShared: a shallow private copy.
static u32 vt_clone(FolVt *x, u32 c) {
  VtCell src = x->cell[c];
  u32 d = vt_cell_raw(x, src.kind, src.sym, src.n, 0u);
  if (d == VT_NONE) {
    return VT_NONE;
  }
  for (u16 i = 0; i < src.n; i++) {
    x->slot[x->cell[d].args + i] = x->slot[src.args + i];
  }
  return d;
}

// --- nodes ----------------------------------------------------------

// A node's term with its cached top.
static void vt_node_set_term(FolVt *x, u32 node, u32 term) {
  VtNode *nd = &x->node[node];
  nd->term = term;
  // A root, or the leaf of a tree without special variables, has no term.
  nd->tkind = (term == VT_NONE) ? 0xFFu : x->cell[term].kind;
  nd->tsym  = (term == VT_NONE) ? VT_NONE : x->cell[term].sym;
}

static u32 vt_node_new(FolVt *x, u32 term, u8 leaf, u32 child_var) {
  u32 i;
  if (x->n_free > 0u) {
    i = x->freen[--x->n_free];
    VtNode *old = &x->node[i];
    if (!old->leaf || !leaf) {
      vt_node_release(old);
      *old = (VtNode){0};
    }
  } else {
    if (!vt_grow((void **)&x->node, &x->cap_node, x->n_node + 1u, sizeof(VtNode))) {
      x->oom = 1u;
      return VT_NONE;
    }
    i = x->n_node++;
    x->node[i] = (VtNode){0};
  }
  VtNode *nd = &x->node[i];
  vt_node_set_term(x, i, term);
  nd->child_var = child_var;
  nd->n = 0u;
  nd->leaf = leaf;
  nd->sorted = 0u;
  if (leaf) {
    nd->dead = 0u;
  }
  return i;
}

static void vt_node_free(FolVt *x, u32 i) {
  x->node[i].n = 0u;
  if (vt_grow((void **)&x->freen, &x->cap_free, x->n_free + 1u, sizeof(u32))) {
    x->freen[x->n_free++] = i;
  }
}

static u32 vt_term(const FolVt *x, u32 node) {
  return x->node[node].term;
}

static u32 vt_ref_get(const FolVt *x, const VtTree *t, VtRef r) {
  return (r.parent == VT_NONE) ? t->root : vt_children(&x->node[r.parent])[r.pos];
}

static void vt_ref_set(FolVt *x, VtTree *t, VtRef r, u32 v) {
  if (r.parent == VT_NONE) {
    t->root = v;
  } else {
    vt_children(&x->node[r.parent])[r.pos] = v;
  }
}

static int vt_kid_cmp(const FolVt *x, u32 a, u32 b) {
  const VtNode *na = &x->node[a], *nb = &x->node[b];
  return vt_top_cmp(x, na->tkind, na->tsym, nb->tkind, nb->tsym);
}

// IntermediateNode::childByTop: the position of the child with top
// (kind, sym), or VT_NONE; with create, a new empty position (appended to
// an unsorted node, at its place in a sorted one).
static u32 vt_child_by_top(FolVt *x, u32 node, u8 kind, u32 sym, u8 create) {
  VtNode *nd = &x->node[node];
  if (!nd->sorted) {
    for (u32 i = 0; i < nd->n; i++) {
      const VtNode *c = &x->node[nd->small[i]];
      if (c->tkind == kind && c->tsym == sym) {
        return i;
      }
    }
    if (!create) {
      return VT_NONE;
    }
    nd->small[nd->n] = VT_NONE;
    return nd->n++;
  }
  u32 lo = 0u, hi = nd->n;
  while (lo < hi) {
    u32 mid = (lo + hi) / 2u;
    const VtNode *c = &x->node[nd->kid[mid]];
    int r = vt_top_cmp(x, c->tkind, c->tsym, kind, sym);
    if (r == 0) {
      return mid;
    }
    if (r < 0) {
      lo = mid + 1u;
    } else {
      hi = mid;
    }
  }
  if (!create) {
    return VT_NONE;
  }
  if (!vt_grow((void **)&nd->kid, &nd->cap_kid, nd->n + 1u, sizeof(u32))) {
    x->oom = 1u;
    return VT_NONE;
  }
  memmove(&nd->kid[lo + 1u], &nd->kid[lo], (size_t)(nd->n - lo) * sizeof(u32));
  nd->kid[lo] = VT_NONE;
  nd->n++;
  return lo;
}

// IntermediateNode::remove: an unsorted node moves its last child into
// the hole (UArrIntermediateNode::remove).
static void vt_child_remove(FolVt *x, u32 node, u8 kind, u32 sym) {
  VtNode *nd = &x->node[node];
  u32 *kids = vt_children(nd);
  for (u32 i = 0; i < nd->n; i++) {
    const VtNode *c = &x->node[kids[i]];
    if (c->tkind != kind || c->tsym != sym) {
      continue;
    }
    if (nd->sorted) {
      memmove(&kids[i], &kids[i + 1u], (size_t)(nd->n - i - 1u) * sizeof(u32));
      nd->n--;
    } else {
      nd->n--;
      kids[i] = kids[nd->n];
    }
    return;
  }
}

// ensureIntermediateNodeEfficiency: a fourth child sorts the node.
static void vt_inter_eff(FolVt *x, u32 node) {
  VtNode *nd = &x->node[node];
  if (nd->leaf || nd->sorted || nd->n <= 3u) {
    return;
  }
  u32 *kids = (u32 *)malloc(sizeof(nd->small));
  if (kids == NULL) {
    x->oom = 1u;
    return;
  }
  memcpy(kids, nd->small, sizeof(nd->small));
  nd->kid = kids;
  nd->cap_kid = nd->n;
  for (u32 i = 1; i < nd->n; i++) {
    u32 v = nd->kid[i];
    u32 j = i;
    while (j > 0u && vt_kid_cmp(x, nd->kid[j - 1u], v) > 0) {
      nd->kid[j] = nd->kid[j - 1u];
      j--;
    }
    nd->kid[j] = v;
  }
  nd->sorted = 1u;
}

// LiteralClause / TermLiteralClause order: clause number, then literal.
static int vt_ent_cmp(const VtEnt *a, const VtEnt *b) {
  if (a->num != b->num) {
    return (a->num < b->num) ? -1 : 1;
  }
  if (a->made != b->made) {
    return (a->made < b->made) ? -1 : 1;
  }
  if (a->lit != b->lit) {
    return (a->lit < b->lit) ? -1 : 1;
  }
  if (a->age != b->age) {
    return (a->age < b->age) ? -1 : 1;
  }
  return 0;
}

static void vt_leaf_sort(VtNode *nd) {
  for (u32 i = 1; i < nd->n; i++) {
    VtEnt v = nd->ent[i];
    u32 j = i;
    while (j > 0u && vt_ent_cmp(&nd->ent[j - 1u], &v) > 0) {
      nd->ent[j] = nd->ent[j - 1u];
      j--;
    }
    nd->ent[j] = v;
  }
}

// ensureLeafEfficiency: past six entries the leaf sorts.  An unsorted leaf
// is a list entries are pushed onto; it is kept as an array read backwards.
static void vt_leaf_eff(FolVt *x, u32 node) {
  VtNode *nd = &x->node[node];
  if (!nd->sorted && nd->n > 5u) {
    for (u32 i = 0; i < nd->n / 2u; i++) {
      VtEnt tmp = nd->ent[i];
      nd->ent[i] = nd->ent[nd->n - 1u - i];
      nd->ent[nd->n - 1u - i] = tmp;
    }
    vt_leaf_sort(nd);
    nd->sorted = 1u;
  }
}

// A single backward rewrite can retire thousands of clauses with a
// common subterm. Keep their ordering keys for binary search and batch
// the moves. At most half a sorted leaf is ever vacant.
static void vt_leaf_compact(VtNode *nd) {
  u32 end = nd->n + nd->dead;
  u32 dst = 0u;
  for (u32 i = 0u; i < end; i++) {
    if (nd->ent[i].id != VT_NONE) {
      nd->ent[dst++] = nd->ent[i];
    }
  }
  nd->dead = 0u;
}

static void vt_leaf_erase(VtNode *nd, u32 i) {
  if (!nd->sorted) {
    memmove(&nd->ent[i], &nd->ent[i + 1u], (size_t)(nd->n - i - 1u) * sizeof(VtEnt));
    nd->n--;
    return;
  }
  nd->ent[i].id = VT_NONE;
  nd->n--;
  nd->dead++;
  while (nd->dead && nd->ent[nd->n + nd->dead - 1u].id == VT_NONE) {
    nd->dead--;
  }
  if (nd->dead && nd->dead >= nd->n) {
    vt_leaf_compact(nd);
  }
}

static void vt_leaf_insert(FolVt *x, u32 node, VtEnt e) {
  VtNode *nd = &x->node[node];
  if (!nd->leaf) {
    return;
  }
  vt_leaf_eff(x, node);
  u32 used = nd->n + nd->dead;
  if (used == nd->cap_ent) {
    // Avoid compacting the entire leaf on alternating erase and append.
    if (nd->dead && nd->dead >= used / 4u) {
      vt_leaf_compact(nd);
      used = nd->n;
    } else if (!vt_grow((void **)&nd->ent, &nd->cap_ent, used + 1u, sizeof(VtEnt))) {
      if (!nd->dead) {
        x->oom = 1u;
        return;
      }
      vt_leaf_compact(nd);
      used = nd->n;
    }
  }
  x->placed = 1u;
  if (!nd->sorted) {
    nd->ent[nd->n++] = e;
    return;
  }
  u32 j = used;
  nd->n++;
  while (j > 0u && vt_ent_cmp(&nd->ent[j - 1u], &e) > 0) {
    nd->ent[j] = nd->ent[j - 1u];
    j--;
  }
  nd->ent[j] = e;
}

static void vt_leaf_remove(FolVt *x, u32 node, u64 num, u32 id, u32 lit, u32 sub) {
  VtNode *nd = &x->node[node];
  u32 n = nd->n + nd->dead;
  // A sorted leaf finds the clause by its number (a skip list's find).
  if (nd->sorted) {
    u32 lo = 0u, hi = n;
    while (lo < hi) {
      u32 mid = lo + (hi - lo) / 2u;
      if (nd->ent[mid].num < num) {
        lo = mid + 1u;
      } else {
        hi = mid;
      }
    }
    for (u32 i = lo; i < n && nd->ent[i].num == num; i++) {
      VtEnt *e = &nd->ent[i];
      if (e->id == id && e->lit == lit && e->sub == sub) {
        vt_leaf_erase(nd, i);
        return;
      }
    }
  }
  // The list removes the first match from its head, the newest entry.
  for (u32 k = 0; k < n; k++) {
    u32 i = nd->sorted ? k : n - 1u - k;
    VtEnt *e = &nd->ent[i];
    if (e->id == id && e->lit == lit && e->sub == sub) {
      vt_leaf_erase(nd, i);
      return;
    }
  }
}

// --- the binding map of an insertion or removal ----------------------

static u8 vt_sv_init(FolVt *x, u32 need) {
  u32 old = x->cap_svb;
  if (!vt_grow((void **)&x->svb, &x->cap_svb, need, sizeof(u32))) {
    x->oom = 1u;
    return 0u;
  }
  for (u32 i = old; i < x->cap_svb; i++) {
    x->svb[i] = VT_NONE;
  }
  for (u32 i = 0; i < x->n_svu; i++) {
    x->svb[x->svu[i]] = VT_NONE;
  }
  x->n_svu = 0u;
  x->n_svb = 0u;
  return 1u;
}

static void vt_sv_set(FolVt *x, u32 v, u32 c) {
  if (v >= x->cap_svb) {
    u32 old = x->cap_svb;
    if (!vt_grow((void **)&x->svb, &x->cap_svb, v + 1u, sizeof(u32))) {
      x->oom = 1u;
      return;
    }
    for (u32 i = old; i < x->cap_svb; i++) {
      x->svb[i] = VT_NONE;
    }
  }
  if (x->svb[v] == VT_NONE) {
    if (!vt_grow((void **)&x->svu, &x->cap_svu, x->n_svu + 1u, sizeof(u32))) {
      x->oom = 1u;
      return;
    }
    x->svu[x->n_svu++] = v;
    x->n_svb++;
  }
  x->svb[v] = c;
}

static u32 vt_sv_get(const FolVt *x, u32 v) {
  return (v < x->cap_svb) ? x->svb[v] : VT_NONE;
}

static void vt_sv_del(FolVt *x, u32 v) {
  if (v < x->cap_svb && x->svb[v] != VT_NONE) {
    x->svb[v] = VT_NONE;
    x->n_svb--;
  }
}

static void vt_wpush(FolVt *x, u32 a, u32 b) {
  if (!vt_grow((void **)&x->wst, &x->cap_wst, x->n_wst + 2u, sizeof(u32))) {
    x->oom = 1u;
    return;
  }
  x->wst[x->n_wst++] = a;
  x->wst[x->n_wst++] = b;
}

// BindingComparator over UnresolvedSplitRecord (SubstitutionTree_impl.hpp:
// 56-71): the first popped holds no special variable, then the higher var.
// Vampire pops a binary heap; a drain adds nothing, so a sort pops alike.
static int vt_split_cmp(const void *pa, const void *pb) {
  const VtSplit *a = (const VtSplit *)pa, *b = (const VtSplit *)pb;
  if (a->spec != b->spec) {
    return (a->spec < b->spec) ? -1 : 1;
  }
  return (a->var > b->var) ? -1 : (a->var < b->var);
}

// BindingComparator over Binding under REORDERING: the higher var first.
static int vt_binding_cmp(const void *pa, const void *pb) {
  u32 a = ((const u32 *)pa)[0], b = ((const u32 *)pb)[0];
  return (a > b) ? -1 : (a < b);
}

// --- insertion ------------------------------------------------------

// SubstitutionTree::insert with REORDERING (SubstitutionTree_impl.hpp:84-298).
// The binding map svb holds the key's bindings.
static void vt_insert(FolVt *x, VtTree *t, VtEnt e) {
  VtRef pn = { VT_NONE, 0u };
  if (t->root == VT_NONE) {
    if (x->n_svb == 0u) {
      u32 lf = vt_node_new(x, VT_NONE, 1u, 0u);
      if (lf == VT_NONE) {
        return;
      }
      vt_leaf_insert(x, lf, e);
      t->root = lf;
      return;
    }
    u32 k0 = 0u;
    while (vt_sv_get(x, k0) == VT_NONE) {
      k0++;
    }
    t->root = vt_node_new(x, VT_NONE, 0u, k0);
    if (t->root == VT_NONE) {
      return;
    }
  }
  if (x->n_svb == 0u) {
    vt_leaf_insert(x, t->root, e);
    return;
  }
  x->n_spl = 0u;
  for (u32 guard = 0; guard < 1000000u && !x->oom; guard++) {
    // start:
    for (;;) {
      u32 cur = vt_ref_get(x, t, pn);
      VtNode *nd = &x->node[cur];
      u8 can_postpone = 0u;
      if (!nd->leaf && !nd->sorted) {
        can_postpone = (nd->n == 1u);
        if (can_postpone) {
          u32 child = nd->small[0];
          u32 ct = vt_term(x, child);
          u32 bt = vt_sv_get(x, nd->child_var);
          u8 drop = 0u;
          if (bt != VT_NONE) {
            drop = !vt_same_top(x, bt, ct);
          } else if (vt_is_var(x, ct) || x->cell[ct].shared) {
            drop = 1u;
          } else {
            can_postpone = 0u;
          }
          if (drop) {
            if (!vt_grow((void **)&x->spl, &x->cap_spl, x->n_spl + 1u, sizeof(VtSplit))) {
              x->oom = 1u;
              return;
            }
            x->spl[x->n_spl++] = (VtSplit){ nd->child_var, ct, vt_has_spec(x, ct) };
            vt_node_set_term(x, child, vt_term(x, cur));
            vt_ref_set(x, t, pn, child);
            vt_node_free(x, cur);
            continue;
          }
        }
      }
      if (x->n_spl == 0u) {
        can_postpone = 1u;
      }
      if (!can_postpone) {
        qsort(x->spl, x->n_spl, sizeof(VtSplit), vt_split_cmp);
        u32 nspl = x->n_spl;
        x->n_spl = 0u;
        for (u32 si = 0; si < nspl; si++) {
          VtSplit r = x->spl[si];
          u32 node = vt_ref_get(x, t, pn);
          u32 nn = vt_node_new(x, vt_term(x, node), 0u, r.var);
          if (nn == VT_NONE) {
            return;
          }
          vt_node_set_term(x, node, r.orig);
          vt_ref_set(x, t, pn, nn);
          const VtCell *c = &x->cell[r.orig];
          u32 p = vt_child_by_top(x, nn, c->kind, c->sym, 1u);
          if (p == VT_NONE) {
            return;
          }
          vt_children(&x->node[nn])[p] = node;
        }
      }
      break;
    }
    u32 inode = vt_ref_get(x, t, pn);
    if (x->node[inode].leaf) {
      return;
    }
    u32 bv = x->node[inode].child_var;
    u32 term = vt_sv_get(x, bv);
    vt_sv_del(x, bv);
    VtRef pparent = pn;
    const VtCell *tc = &x->cell[term];
    u32 pos = vt_child_by_top(x, inode, tc->kind, tc->sym, 1u);
    if (pos == VT_NONE) {
      return;
    }
    pn = (VtRef){ inode, pos };
    if (vt_children(&x->node[inode])[pos] == VT_NONE) {
      // The remaining bindings, highest variable first (a variable set,
      // deleted and set again is listed twice in svu).
      if (!vt_grow((void **)&x->wst, &x->cap_wst, 2u * x->n_svu + 2u, sizeof(u32))) {
        x->oom = 1u;
        return;
      }
      u32 nb = 0u;
      for (u32 i = 0; i < x->n_svu; i++) {
        u32 v = x->svu[i];
        if (x->svb[v] != VT_NONE) {
          x->wst[2u * nb] = v;
          x->wst[2u * nb + 1u] = x->svb[v];
          nb++;
        }
      }
      qsort(x->wst, nb, 2u * sizeof(u32), vt_binding_cmp);
      for (u32 k = 0; k < nb; k++) {
        u32 b = x->wst[2u * k], bt = x->wst[2u * k + 1u];
        if (k > 0u && b == x->wst[2u * k - 2u]) {
          continue;
        }
        vt_sv_del(x, b);
        u32 in2 = vt_node_new(x, term, 0u, b);
        if (in2 == VT_NONE) {
          return;
        }
        vt_ref_set(x, t, pn, in2);
        term = bt;
        const VtCell *c2 = &x->cell[term];
        u32 p2 = vt_child_by_top(x, in2, c2->kind, c2->sym, 1u);
        if (p2 == VT_NONE) {
          return;
        }
        pn = (VtRef){ in2, p2 };
      }
      u32 lf = vt_node_new(x, term, 1u, 0u);
      if (lf == VT_NONE) {
        return;
      }
      vt_ref_set(x, t, pn, lf);
      vt_leaf_insert(x, lf, e);
      if (!x->oom) {
        vt_inter_eff(x, vt_ref_get(x, t, pparent));
      }
      return;
    }
    // Only the stored key can change. Keep the incoming cell directly.
    // VT_NONE identifies the root of the stored key, otherwise ss is
    // an argument index, stable even when cloning grows the slot array.
    u32 kidn = vt_children(&x->node[inode])[pos];
    u32 ss = VT_NONE, tcell = term;
    x->n_wst = 0u;
    for (;;) {
      u32 sc = ss == VT_NONE ? x->node[kidn].term : x->slot[ss];
      if (!vt_eq(sc, tcell) && vt_same_top(x, sc, tcell)) {
        if (x->cell[sc].shared) {
          u32 cl = vt_clone(x, sc);
          if (cl == VT_NONE) {
            return;
          }
          if (ss == VT_NONE) {
            x->node[kidn].term = cl;
          } else {
            x->slot[ss] = cl;
          }
          sc = cl;
        }
        u32 n = x->cell[sc].n;
        for (u32 i = n; i-- > 1u;) {
          vt_wpush(x, x->cell[sc].args + i, x->slot[x->cell[tcell].args + i]);
          if (x->oom) {
            return;
          }
        }
        ss = x->cell[sc].args;
        tcell = x->slot[x->cell[tcell].args];
        continue;
      }
      if (!vt_same_top(x, sc, tcell)) {
        u32 v;
        if (x->cell[sc].kind != VT_SVAR) {
          v = t->next_var++;
          if (!vt_grow((void **)&x->spl, &x->cap_spl, x->n_spl + 1u, sizeof(VtSplit))) {
            x->oom = 1u;
            return;
          }
          x->spl[x->n_spl++] = (VtSplit){ v, sc, vt_has_spec(x, sc) };
          u32 sv = vt_var(x, VT_SVAR, v);
          if (sv == VT_NONE) {
            return;
          }
          // The root was selected by its top. A mismatch is below it.
          x->slot[ss] = sv;
        } else {
          v = x->cell[sc].sym;
        }
        vt_sv_set(x, v, tcell);
        if (x->oom) {
          return;
        }
      }
      if (x->n_wst == 0u) {
        break;
      }
      tcell = x->wst[--x->n_wst];
      ss = x->wst[--x->n_wst];
    }
    if (x->n_svb == 0u) {
      u32 lf = vt_ref_get(x, t, pn);
      vt_leaf_insert(x, lf, e);
      return;
    }
  }
}

// --- removal --------------------------------------------------------

// SubstitutionTree::remove (SubstitutionTree_impl.hpp:309-389): find the
// leaf, drop the entry, and unlink the chain of nodes left empty.
static void vt_remove(FolVt *x, VtTree *t, u64 num, u32 id, u32 lit, u32 sub) {
  if (t->root == VT_NONE) {
    return;
  }
  VtRef hist[512];
  u32 nh = 0u;
  VtRef pn = { VT_NONE, 0u };
  while (!x->node[vt_ref_get(x, t, pn)].leaf) {
    if (nh >= 512u) {
      x->oom = 2u;
      return;
    }
    hist[nh++] = pn;
    u32 inode = vt_ref_get(x, t, pn);
    u32 tv = vt_sv_get(x, x->node[inode].child_var);
    if (tv == VT_NONE) {
      return;
    }
    u32 p = vt_child_by_top(x, inode, x->cell[tv].kind, x->cell[tv].sym, 0u);
    if (p == VT_NONE) {
      return;
    }
    pn = (VtRef){ inode, p };
    u32 s = vt_term(x, vt_children(&x->node[inode])[p]);
    if (s == tv) {
      continue;
    }
    x->n_wst = 0u;
    vt_wpush(x, s, tv);
    while (x->n_wst > 0u && !x->oom) {
      u32 b = x->wst[--x->n_wst];
      u32 a = x->wst[--x->n_wst];
      if (a == b) {
        continue;
      }
      if (x->cell[a].kind == VT_SVAR) {
        vt_sv_set(x, x->cell[a].sym, b);
        continue;
      }
      if (x->cell[a].kind != VT_FUN || x->cell[b].kind != VT_FUN) {
        continue;
      }
      for (u32 i = x->cell[a].n; i-- > 0u;) {
        vt_wpush(x, x->slot[x->cell[a].args + i], x->slot[x->cell[b].args + i]);
      }
    }
    if (x->oom) {
      return;
    }
  }
  u32 lf = vt_ref_get(x, t, pn);
  vt_leaf_remove(x, lf, num, id, lit, sub);
  vt_leaf_eff(x, lf);
  for (;;) {
    u32 cur = vt_ref_get(x, t, pn);
    if (x->node[cur].n != 0u) {
      return;
    }
    u32 term = vt_term(x, cur);
    if (nh == 0u) {
      vt_node_free(x, cur);
      t->root = VT_NONE;
      return;
    }
    u32 parent = vt_ref_get(x, t, hist[nh - 1u]);
    vt_child_remove(x, parent, x->cell[term].kind, x->cell[term].sym);
    vt_node_free(x, cur);
    pn = hist[--nh];
    vt_inter_eff(x, vt_ref_get(x, t, pn));
  }
}

// --- keys -----------------------------------------------------------

// A literal's key: S_i bound to argument i, variables renamed.
static u8 vt_bind_args(FolVt *x, VtTree *t, Term atom) {
  u32 n = (term_tag(atom) == TAG_CTR) ? term_ctr_n(atom) : 0u;
  if (!vt_sv_init(x, n + 8u)) {
    return 0u;
  }
  vt_ren_reset(x);
  for (u32 i = 0; i < n; i++) {
    u32 c = vt_from_term(x, term_ctr_at(atom, i), VT_VAR, 0u);
    if (c == VT_NONE) {
      return 0u;
    }
    vt_sv_set(x, i, c);
    if (x->oom) {
      return 0u;
    }
  }
  if (t->next_var < n) {
    t->next_var = n;
  }
  return 1u;
}

// A term's key: S0 the term, S1 its sort, so that a variable meets the terms
// of its own sort alone.
static u8 vt_bind_term(FolVt *x, VtTree *t, Term term, u32 sort) {
  if (!vt_sv_init(x, 16u)) {
    return 0u;
  }
  vt_ren_reset(x);
  u32 c = vt_from_term(x, term, VT_VAR, 0u);
  if (c == VT_NONE) {
    return 0u;
  }
  u32 srt = vt_intern(x, VT_FUN, sort, 0u, NULL);
  if (srt == VT_NONE) {
    return 0u;
  }
  vt_sv_set(x, 0u, c);
  if (x->oom) {
    return 0u;
  }
  vt_sv_set(x, 1u, srt);
  if (x->oom) {
    return 0u;
  }
  if (t->next_var < 2u) {
    t->next_var = 2u;
  }
  return 1u;
}

// The end of an operation: one that gave up (a key past the walkers'
// bounds, a failed allocation) left an entry out of the tree, an entry
// in it, or partners out of a retrieval, so a saturation certifies
// nothing (g_fol_loss).  x->oom is 1 on allocation failure, 2 on a tree limit.
static void vt_done(FolVt *x) {
  if (x->oom) {
    fol_lost(x->oom == 2u ? FOL_LOST_VTREE : FOL_LOST_ALLOC);
    x->oom = 0u;
  }
}

static void vt_insert_done(FolVt *x) {
  if (!x->placed && !x->oom) {
    x->oom = 2u;
  }
  if (x->oom == 1u) {
    x->mutation_failed = 1u;
  }
  vt_done(x);
}

static void fol_vt_insert_lit(FolVt *x, VtTree *t, Term atom, VtEnt e) {
  if (x->mutation_failed) {
    return;
  }
  x->placed = 0u;
  if (vt_bind_args(x, t, atom)) {
    vt_insert(x, t, e);
  }
  vt_insert_done(x);
}

static void fol_vt_remove_lit(FolVt *x, VtTree *t, Term atom, u64 num, u32 id, u32 lit, u32 sub) {
  if (x->mutation_failed) {
    return;
  }
  if (vt_bind_args(x, t, atom)) {
    vt_remove(x, t, num, id, lit, sub);
  }
  vt_done(x);
}

static void fol_vt_insert_sorted(FolVt *x, VtTree *t, Term term, u32 sort, VtEnt e) {
  if (x->mutation_failed) {
    return;
  }
  x->placed = 0u;
  if (vt_bind_term(x, t, term, sort)) {
    vt_insert(x, t, e);
  }
  vt_insert_done(x);
}

// The keys of one sort.
static void fol_vt_insert_term(FolVt *x, VtTree *t, Term term, VtEnt e) {
  fol_vt_insert_sorted(x, t, term, 0u, e);
}

static void fol_vt_remove_sorted(FolVt *x, VtTree *t, Term term, u32 sort, u64 num, u32 id,
                                 u32 lit, u32 sub) {
  if (x->mutation_failed) {
    return;
  }
  if (vt_bind_term(x, t, term, sort)) {
    vt_remove(x, t, num, id, lit, sub);
  }
  vt_done(x);
}

static void fol_vt_remove_term(FolVt *x, VtTree *t, Term term, u64 num, u32 id, u32 lit, u32 sub) {
  fol_vt_remove_sorted(x, t, term, 0u, num, id, lit, sub);
}

// --- retrieval ------------------------------------------------------

// A function cell is never bound, so the walk needs no cell.
static u32 vt_deref(FolVt *x, u32 c) {
  for (;;) {
    u32 b = x->cbnd[c];
    if (b == VT_NONE) {
      return c;
    }
    c = b;
  }
}

static u8 vt_bind(FolVt *x, u32 var, u32 val) {
  if (!vt_grow((void **)&x->trail, &x->cap_trail, x->n_trail + 1u, sizeof(u32))) {
    x->oom = 1u;
    return 0u;
  }
  x->cbnd[var] = val;
  x->trail[x->n_trail++] = var;
  return 1u;
}

static void vt_undo(FolVt *x, u32 mark) {
  while (x->n_trail > mark) {
    x->cbnd[x->trail[--x->n_trail]] = VT_NONE;
  }
}

// Whether variable cell `var` occurs in cell `c` under the bindings.  Cells
// are shared and bindings share them further, so the walk visits each cell
// once, as RobSubstitution::occurs does (Kernel/RobSubstitution.cpp:234-259);
// a walk that may revisit them is exponential in the depth of the sharing.
// Out of memory, it answers that `var` occurs, which only fails the unifier.
static u8 vt_occurs(FolVt *x, u32 var, u32 c) {
  u32 old = x->cap_occ;
  if (!vt_grow((void **)&x->occ, &x->cap_occ, x->n_cell, sizeof(u32))) {
    x->oom = 1u;
    return 1u;
  }
  if (x->cap_occ != old) {
    memset(x->occ + old, 0, (size_t)(x->cap_occ - old) * sizeof(u32));
  }
  if (++x->occ_epoch == 0u) {
    memset(x->occ, 0, (size_t)x->cap_occ * sizeof(u32));
    x->occ_epoch = 1u;
  }
  u32 ep = x->occ_epoch, n = 0u;
  if (!vt_grow((void **)&x->ost, &x->cap_ost, 1u, sizeof(u32))) {
    x->oom = 1u;
    return 1u;
  }
  x->ost[n++] = c;
  while (n > 0u) {
    u32 d = vt_deref(x, x->ost[--n]);
    if (d == var) {
      return 1u;
    }
    if (x->occ[d] == ep || x->cell[d].kind != VT_FUN) {
      continue;
    }
    x->occ[d] = ep;
    u16 k = x->cell[d].n;
    if (!vt_grow((void **)&x->ost, &x->cap_ost, n + k, sizeof(u32))) {
      x->oom = 1u;
      return 1u;
    }
    for (u16 i = 0; i < k; i++) {
      x->ost[n++] = x->slot[x->cell[d].args + i];
    }
  }
  return 0u;
}

static u8 vt_unify(FolVt *x, u32 a, u32 b, u32 depth) {
  a = vt_deref(x, a);
  b = vt_deref(x, b);
  if (a == b) {
    return 1u;
  }
  if (depth > 512u) {
    x->oom = 2u;
    return 0u;
  }
  // Retrieval with rigid variables only matches: a variable of one side takes
  // a piece of the other, and a special variable a node's term, whose own
  // special variables are fresh, so no binding can reach back to its variable.
  u8 ka = x->cell[a].kind, kb = x->cell[b].kind;
  if (ka != VT_FUN && ka != x->rigid) {
    return (x->rigid || !vt_occurs(x, a, b)) && vt_bind(x, a, b);
  }
  if (kb != VT_FUN && kb != x->rigid) {
    return (x->rigid || !vt_occurs(x, b, a)) && vt_bind(x, b, a);
  }
  if (ka != VT_FUN || kb != VT_FUN || x->cell[a].sym != x->cell[b].sym || x->cell[a].n != x->cell[b].n) {
    return 0u;
  }
  for (u16 i = 0; i < x->cell[a].n; i++) {
    if (!vt_unify(x, x->slot[x->cell[a].args + i], x->slot[x->cell[b].args + i], depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

typedef void (*VtHit)(void *ctx, const VtEnt *e);

static void vt_visit(FolVt *x, u32 node, VtHit hit, void *ctx, u32 depth);

static void vt_try_child(FolVt *x, u32 sv, u32 child, VtHit hit, void *ctx, u32 depth) {
  u32 mark = x->n_trail;
  if (vt_unify(x, sv, vt_term(x, child), 0u)) {
    vt_visit(x, child, hit, ctx, depth + 1u);
  }
  vt_undo(x, mark);
}

// Iterator::findNextLeaf with selectPotentiallyUnifiableChildren
// (SubstitutionTree.hpp:1272-1350, 1407-1424).
static void vt_visit(FolVt *x, u32 node, VtHit hit, void *ctx, u32 depth) {
  while (!x->node[node].leaf) {
    if (depth > 1024u) {
      x->oom = 2u;
      return;
    }
    VtNode *nd = &x->node[node];
    u32 sv = vt_var(x, VT_SVAR, nd->child_var);
    if (sv == VT_NONE) {
      return;
    }
    if (nd->n == 1u) {
      // No alternative needs this trail until the enclosing branch exits.
      node = vt_children(nd)[0];
      u32 val = vt_term(x, node);
      if (x->rigid && x->cbnd[sv] == VT_NONE) {
        if (!vt_bind(x, sv, val)) {
          return;
        }
      } else if (!vt_unify(x, sv, val, 0u)) {
        return;
      }
      depth++;
      continue;
    }
    u32 top = vt_deref(x, sv);
    u8 fun = x->cell[top].kind == VT_FUN;
    if (fun) {
      u32 first = vt_child_by_top(x, node, VT_FUN, x->cell[top].sym, 0u);
      if (first != VT_NONE) {
        vt_try_child(x, sv, vt_children(nd)[first], hit, ctx, depth);
      }
      if (x->rigid == VT_VAR || x->stop) {
        return;
      }
    }
    for (u32 k = 0; k < nd->n && !x->stop; k++) {
      u32 child = vt_children(nd)[k];
      if (fun && x->node[child].tkind == VT_FUN) {
        if (nd->sorted) {
          break;
        }
        continue;
      }
      vt_try_child(x, sv, child, hit, ctx, depth);
    }
    return;
  }
  const VtNode *lf = &x->node[node];
  if (lf->dead) {
    for (u32 k = 0; k < lf->n + lf->dead && !x->stop; k++) {
      if (lf->ent[k].id != VT_NONE) {
        hit(ctx, &lf->ent[k]);
      }
    }
    return;
  }
  for (u32 k = 0; k < lf->n && !x->stop; k++) {
    hit(ctx, &lf->ent[lf->sorted ? k : lf->n - 1u - k]);
  }
}

// Every entry whose key unifies with the query, in Vampire's order.  The
// query's variables live apart from the tree's; args[0..n) are the
// query's bindings of S0..S(n-1).
static void vt_query(FolVt *x, VtTree *t, const u32 *args, u32 n, VtHit hit, void *ctx) {
  if (t->root == VT_NONE) {
    return;
  }
  u32 mark = x->n_trail;
  for (u32 i = 0; i < n; i++) {
    u32 sv = vt_var(x, VT_SVAR, i);
    if (sv == VT_NONE || !vt_bind(x, sv, args[i])) {
      vt_undo(x, mark);
      return;
    }
  }
  x->stop = 0u;
  vt_visit(x, t->root, hit, ctx, 0u);
  x->stop = 0u;
  vt_undo(x, mark);
}

static void fol_vt_query_lit(FolVt *x, VtTree *t, Term atom, u8 swap, VtHit hit, void *ctx) {
  if (x->mutation_failed) {
    return;
  }
  u32 n = (term_tag(atom) == TAG_CTR) ? term_ctr_n(atom) : 0u;
  u32 buf[64];
  u32 *a = (n <= 64u) ? buf : (u32 *)malloc((size_t)n * sizeof(u32));
  if (a == NULL) {
    x->oom = 1u;
    vt_done(x);
    return;
  }
  vt_ren_reset(x);
  u32 i = 0u;
  for (; i < n; i++) {
    a[i] = vt_from_term(x, term_ctr_at(atom, swap ? n - 1u - i : i), VT_QVAR, 0u);
    if (a[i] == VT_NONE) {
      break;
    }
  }
  if (i == n) {
    vt_query(x, t, a, n, hit, ctx);
  }
  if (a != buf) {
    free(a);
  }
  vt_done(x);
}

static void fol_vt_unify_lit(FolVt *x, VtTree *t, Term atom, VtHit hit, void *ctx) {
  fol_vt_query_lit(x, t, atom, 0u, hit, ctx);
}

// FastGeneralizationsIterator (SubstitutionTree_FastGen.hpp): the entries
// the query is an instance of, an equation's also turned round
// (LiteralSubstitutionTree.hpp:89-104).
static void fol_vt_generals_lit(FolVt *x, VtTree *t, Term atom, VtHit hit, void *ctx) {
  x->rigid = VT_QVAR;
  fol_vt_query_lit(x, t, atom, 0u, hit, ctx);
  if (fol_atom_is_eq(atom)) {
    fol_vt_query_lit(x, t, atom, 1u, hit, ctx);
  }
  x->rigid = VT_FUN;
}

// The entries that are instances of the query.
static void fol_vt_instances_lit(FolVt *x, VtTree *t, Term atom, VtHit hit, void *ctx) {
  x->rigid = VT_VAR;
  fol_vt_query_lit(x, t, atom, 0u, hit, ctx);
  if (fol_atom_is_eq(atom)) {
    fol_vt_query_lit(x, t, atom, 1u, hit, ctx);
  }
  x->rigid = VT_FUN;
}

static void fol_vt_unify_sorted(FolVt *x, VtTree *t, Term term, u32 sort, VtHit hit, void *ctx) {
  if (x->mutation_failed) {
    return;
  }
  u32 a[2];
  vt_ren_reset(x);
  a[0] = vt_from_term(x, term, VT_QVAR, 0u);
  a[1] = vt_intern(x, VT_FUN, sort, 0u, NULL);
  if (a[0] != VT_NONE && a[1] != VT_NONE) {
    vt_query(x, t, a, 2u, hit, ctx);
  }
  vt_done(x);
}

static void fol_vt_unify_term(FolVt *x, VtTree *t, Term term, VtHit hit, void *ctx) {
  fol_vt_unify_sorted(x, t, term, 0u, hit, ctx);
}

// FastInstancesIterator (SubstitutionTree_FastInst.hpp:369-560): the
// entries whose term is an instance of the query, in the order unification
// meets them; where the query binds a function term only the child with
// its top is entered.
static void fol_vt_instances_term(FolVt *x, VtTree *t, Term term, VtHit hit, void *ctx) {
  x->rigid = VT_VAR;
  fol_vt_unify_term(x, t, term, hit, ctx);
  x->rigid = VT_FUN;
}
