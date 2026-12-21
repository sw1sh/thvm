// Discrimination tree over the subterms of stored clauses, for backward
// demodulation: which clauses hold an instance of a rule's left side.
// Vampire answers this with its DemodulationSubtermIndex
// (Indexing/TermIndex.cpp:171-213, a TermSubstitutionTree queried for
// instances).  This tree stores each subterm as its symbols in preorder,
// every variable as one wildcard symbol, cut after FOL_DT_DEPTH symbols.
//
// An instance query walks a pattern over the tree: a function symbol
// follows the child with that symbol and arity, a pattern variable skips
// one whole stored term.  A generalization query (forward subsumption,
// Vampire's code trees, Indexing/CodeTreeInterfaces.cpp) goes the other
// way: a stored wildcard takes one whole subterm of the query.  In a
// numbered tree (forward subsumption's) the variables of a stored term are
// numbered by first occurrence, a perfect discrimination tree: a variable
// takes a query subterm where it first occurs and must meet the same
// subterm at each later place.  Otherwise repeated variables are not
// compared; and a cut term is accepted, so an answer is a superset and the
// caller still matches each clause.  Entries are never removed: a retired
// clause stays listed and the caller skips it.  Instance queries run on
// trees that are not numbered.

#define FOL_DT_DEPTH 24u
#define FOL_DT_NONE  0xFFFFFFFFu
#define FOL_DT_VAR   0xFFFFFFFFu
// Variable k of a numbered tree is FOL_DT_VAR - k.
#define FOL_DT_NVAR  (FOL_DT_VAR - FOL_DT_DEPTH + 1u)

typedef struct {
  u32 sym;     // constructor label, or FOL_DT_VAR
  u32 arity;
  u32 parent;
  u32 child;   // first child under a constructor
  u32 next;    // next sibling of the same kind
  u32 ents;    // newest entry of the terms that end or are cut here
  u32 wild;    // the first child under a variable
  u32 nkid;    // constructor children
} FolDtNode;

typedef struct {
  u32 id;
  u32 next;
} FolDtEnt;

// Called on each clause a generalization query finds, in the order the
// walk meets them; 1 ends the walk.
typedef u8 (*FolDtVisit)(void *ctx, u32 id);

typedef struct FolDt {
  FolDtNode *nodes;
  u32        n_nodes, cap_nodes;
  u32       *hash;     // (parent, sym, arity) -> node, open addressing
  u32        n_hash, cap_hash;
  FolDtEnt  *ents;
  u32        n_ents, cap_ents;
  u32       *stamp;    // per clause: the query that marked it
  u8        *dirs;     // per clause: the directions that query found
  u32       *hits;     // the clauses a generalization query found, each once
  u32        n_hits;
  u32        cap_marks;
  u32        gen;
  u8         busy;     // a query's marks are in use
  FolDtVisit visit;
  void      *vctx;
  u8         stop;     // the visitor ended the walk
  u8         numbered; // variables are numbered (set before the first insertion)
  Term       bnd[FOL_DT_DEPTH];
} FolDt;

typedef struct {
  u32 sym;
  u32 arity;
} FolDtSym;

fn void fol_dt_free(FolDt *d) {
  free(d->nodes);
  free(d->hash);
  free(d->ents);
  free(d->stamp);
  free(d->dirs);
  free(d->hits);
  memset(d, 0, sizeof *d);
}

// Preorder symbols of `t`, at most FOL_DT_DEPTH of them, its variables
// numbered by first occurrence when `numbered`. Returns the count.
fn u32 fol_dt_flatten_n(Term t, FolDtSym *out, u8 numbered) {
  // Each symbol pushes fewer arguments than symbols remain before the cut.
  Term stack[FOL_DT_DEPTH * FOL_DT_DEPTH];
  Term vars[FOL_DT_DEPTH];
  u32  nv  = 0u;
  u32  top = 0u;
  u32  n   = 0u;
  stack[top++] = t;
  while (top > 0u && n < FOL_DT_DEPTH) {
    Term x = stack[--top];
    if (term_tag(x) != TAG_CTR) {
      u32 k = 0u;
      if (numbered) {
        while (k < nv && !ct_term_eq(vars[k], x)) {
          k++;
        }
        if (k == nv) {
          vars[nv++] = x;
        }
      }
      out[n].sym   = FOL_DT_VAR - k;
      out[n].arity = 0u;
      n++;
      continue;
    }
    u32 ar = term_ctr_n(x);
    out[n].sym   = term_ext(x);
    out[n].arity = ar;
    n++;
    // Arguments past the cut are never read.
    u32 room = FOL_DT_DEPTH - n;
    u32 keep = ar < room ? ar : room;
    for (u32 i = keep; i > 0u; i--) {
      stack[top++] = term_ctr_at(x, i - 1u);
    }
  }
  return n;
}

fn u32 fol_dt_flatten(Term t, FolDtSym *out) {
  return fol_dt_flatten_n(t, out, 0u);
}

fn u32 fol_dt_slot(const FolDt *d, u32 parent, u32 sym, u32 arity) {
  u64 h = ((u64)parent * 0x9E3779B97F4A7C15ull) ^ ((u64)sym * 0xC2B2AE3D27D4EB4Full) ^ (u64)arity;
  u32 mask = d->cap_hash - 1u;
  u32 i    = (u32)(h >> 29) & mask;
  for (;;) {
    u32 c = d->hash[i];
    if (c == FOL_DT_NONE) {
      return i;
    }
    const FolDtNode *nd = &d->nodes[c];
    if (nd->parent == parent && nd->sym == sym && nd->arity == arity) {
      return i;
    }
    i = (i + 1u) & mask;
  }
}

#define FOL_DT_SCAN 8u

// Only high-degree constructor lists need a hash table. Reserve the
// whole list before linking the first child that takes it over the cut.
fn u8 fol_dt_hash_reserve(FolDt *d, u32 parent) {
  u32 n = d->nodes[parent].nkid;
  if (n < FOL_DT_SCAN) {
    return 1u;
  }
  u32 count = d->n_hash + (n == FOL_DT_SCAN ? n + 1u : 1u);
  if (count > d->cap_hash / 2u) {
    u32 cap = d->cap_hash ? d->cap_hash * 2u : 64u;
    u32 *h  = (u32 *)malloc((size_t)cap * sizeof(u32));
    if (h == NULL) {
      return 0u;
    }
    u32 *old = d->hash;
    u32 size = d->cap_hash;
    d->hash = h;
    d->cap_hash = cap;
    memset(h, 0xFF, (size_t)cap * sizeof(u32));
    for (u32 i = 0u; i < size; i++) {
      u32 c = old[i];
      if (c != FOL_DT_NONE) {
        const FolDtNode *nd = &d->nodes[c];
        h[fol_dt_slot(d, nd->parent, nd->sym, nd->arity)] = c;
      }
    }
    free(old);
  }
  if (n == FOL_DT_SCAN) {
    for (u32 c = d->nodes[parent].child; c != FOL_DT_NONE; c = d->nodes[c].next) {
      const FolDtNode *nd = &d->nodes[c];
      d->hash[fol_dt_slot(d, parent, nd->sym, nd->arity)] = c;
    }
  }
  d->n_hash = count;
  return 1u;
}

fn u32 fol_dt_child(const FolDt *d, u32 node, u32 sym, u32 arity) {
  const FolDtNode *nd = &d->nodes[node];
  if (sym >= FOL_DT_NVAR) {
    u32 c = nd->wild;
    while (c != FOL_DT_NONE && d->nodes[c].sym != sym) {
      c = d->nodes[c].next;
    }
    return c;
  }
  if (nd->nkid <= FOL_DT_SCAN) {
    for (u32 c = nd->child; c != FOL_DT_NONE; c = d->nodes[c].next) {
      if (d->nodes[c].sym == sym && d->nodes[c].arity == arity) {
        return c;
      }
    }
    return FOL_DT_NONE;
  }
  return d->hash[fol_dt_slot(d, node, sym, arity)];
}

// The child of `parent` under (sym, arity), made when absent. FOL_DT_NONE when out of memory.
fn u32 fol_dt_node(FolDt *d, u32 parent, u32 sym, u32 arity) {
  if (parent != FOL_DT_NONE) {
    u32 c = fol_dt_child(d, parent, sym, arity);
    if (c != FOL_DT_NONE) {
      return c;
    }
  }
  if (d->n_nodes == d->cap_nodes) {
    u32   nc = d->cap_nodes ? d->cap_nodes * 2u : 1024u;
    void *p  = realloc(d->nodes, (size_t)nc * sizeof(FolDtNode));
    if (p == NULL) {
      return FOL_DT_NONE;
    }
    d->nodes     = (FolDtNode *)p;
    d->cap_nodes = nc;
  }
  if (parent != FOL_DT_NONE && sym < FOL_DT_NVAR && !fol_dt_hash_reserve(d, parent)) {
    return FOL_DT_NONE;
  }
  u32        c  = d->n_nodes++;
  FolDtNode *nd = &d->nodes[c];
  nd->sym    = sym;
  nd->arity  = arity;
  nd->parent = parent;
  nd->child  = FOL_DT_NONE;
  nd->next   = FOL_DT_NONE;
  nd->ents   = FOL_DT_NONE;
  nd->wild   = FOL_DT_NONE;
  nd->nkid   = 0u;
  if (parent != FOL_DT_NONE) {
    if (sym >= FOL_DT_NVAR) {
      nd->next              = d->nodes[parent].wild;
      d->nodes[parent].wild = c;
    } else {
      nd->next               = d->nodes[parent].child;
      d->nodes[parent].child = c;
      if (++d->nodes[parent].nkid > FOL_DT_SCAN) {
        d->hash[fol_dt_slot(d, parent, sym, arity)] = c;
      }
    }
  }
  return c;
}

// List clause `id` under the non-variable term `t`. Returns 0 when out of memory.
fn u8 fol_dt_insert(FolDt *d, Term t, u32 id) {
  FolDtSym key[FOL_DT_DEPTH];
  u32      n = fol_dt_flatten_n(t, key, d->numbered);
  if (d->n_nodes == 0u && fol_dt_node(d, FOL_DT_NONE, FOL_DT_VAR, 0u) == FOL_DT_NONE) {
    return 0u;
  }
  u32 node = 0u;
  for (u32 i = 0u; i < n; i++) {
    node = fol_dt_node(d, node, key[i].sym, key[i].arity);
    if (node == FOL_DT_NONE) {
      return 0u;
    }
  }
  u32 head = d->nodes[node].ents;
  if (head != FOL_DT_NONE && d->ents[head].id == id) {
    return 1u;
  }
  if (d->n_ents == d->cap_ents) {
    u32   nc = d->cap_ents ? d->cap_ents * 2u : 4096u;
    void *p  = realloc(d->ents, (size_t)nc * sizeof(FolDtEnt));
    if (p == NULL) {
      return 0u;
    }
    d->ents     = (FolDtEnt *)p;
    d->cap_ents = nc;
  }
  d->ents[d->n_ents].id   = id;
  d->ents[d->n_ents].next = head;
  d->nodes[node].ents     = d->n_ents++;
  return 1u;
}

fn void fol_dt_mark(FolDt *d, u32 node, u8 dir) {
  for (u32 e = d->nodes[node].ents; e != FOL_DT_NONE; e = d->ents[e].next) {
    u32 id = d->ents[e].id;
    if (id >= d->cap_marks) {
      continue;
    }
    if (d->stamp[id] != d->gen) {
      d->stamp[id] = d->gen;
      d->dirs[id]  = 0u;
    }
    d->dirs[id] |= dir;
  }
}

static void fol_dt_walk(FolDt *d, u32 node, u32 depth, const FolDtSym *pat, u32 n, u32 at, u8 dir);

// Each sibling list runs newest first. Merge by node number only when
// skipping a variable or a wide application requires both lists.
fn u32 fol_dt_take_child(const FolDt *d, u32 *fun, u32 *wild) {
  u32 *p = *wild == FOL_DT_NONE || (*fun != FOL_DT_NONE && *fun > *wild) ? fun : wild;
  u32  c = *p;
  *p = d->nodes[c].next;
  return c;
}

// Skip `need` whole stored terms below `node`, then go on with the pattern.
static void fol_dt_skip(FolDt *d, u32 node, u32 depth, u32 need, const FolDtSym *pat, u32 n,
                        u32 at, u8 dir) {
  if (need == 0u) {
    fol_dt_walk(d, node, depth, pat, n, at, dir);
    return;
  }
  if (depth == FOL_DT_DEPTH) {
    fol_dt_mark(d, node, dir);
    return;
  }
  u32 fun = d->nodes[node].child, wild = d->nodes[node].wild;
  while (fun != FOL_DT_NONE || wild != FOL_DT_NONE) {
    u32 c = fol_dt_take_child(d, &fun, &wild);
    fol_dt_skip(d, c, depth + 1u, need - 1u + d->nodes[c].arity, pat, n, at, dir);
  }
}

static void fol_dt_walk(FolDt *d, u32 node, u32 depth, const FolDtSym *pat, u32 n, u32 at, u8 dir) {
  for (;;) {
    if (depth == FOL_DT_DEPTH) {
      fol_dt_mark(d, node, dir);
      return;
    }
    // Each pattern symbol consumes a stored one, so a cut pattern ends at the cut above.
    if (at == n) {
      fol_dt_mark(d, node, dir);
      return;
    }
    if (pat[at].sym == FOL_DT_VAR) {
      fol_dt_skip(d, node, depth, 1u, pat, n, at + 1u, dir);
      return;
    }
    u32 c = fol_dt_child(d, node, pat[at].sym, pat[at].arity);
    if (c == FOL_DT_NONE) {
      return;
    }
    node = c;
    depth++;
    at++;
  }
}

// Start a query over clauses below `n_clauses`. Returns 0 when the marks
// are in use by an enclosing query or cannot be allocated.
fn u8 fol_dt_begin(FolDt *d, u32 n_clauses) {
  if (d->busy || d->n_nodes == 0u) {
    return 0u;
  }
  if (n_clauses > d->cap_marks) {
    u32 nc = d->cap_marks ? d->cap_marks : 4096u;
    while (nc < n_clauses) {
      nc *= 2u;
    }
    u32 *st = (u32 *)realloc(d->stamp, (size_t)nc * sizeof(u32));
    if (st == NULL) {
      return 0u;
    }
    d->stamp = st;
    u8 *dr = (u8 *)realloc(d->dirs, (size_t)nc);
    if (dr == NULL) {
      return 0u;
    }
    d->dirs = dr;
    u32 *ht = (u32 *)realloc(d->hits, (size_t)nc * sizeof(u32));
    if (ht == NULL) {
      return 0u;
    }
    d->hits = ht;
    memset(d->stamp + d->cap_marks, 0, (size_t)(nc - d->cap_marks) * sizeof(u32));
    d->cap_marks = nc;
  }
  if (++d->gen == 0u) {
    memset(d->stamp, 0, (size_t)d->cap_marks * sizeof(u32));
    d->gen = 1u;
  }
  d->busy   = 1u;
  d->n_hits = 0u;
  d->stop   = 0u;
  d->visit  = NULL;
  return 1u;
}

// Mark with `dir` every clause that may hold an instance of `pattern`.
fn void fol_dt_instances(FolDt *d, Term pattern, u8 dir) {
  FolDtSym pat[FOL_DT_DEPTH];
  u32      n = fol_dt_flatten(pattern, pat);
  fol_dt_walk(d, 0u, 0u, pat, n, 0u, dir);
}

fn void fol_dt_hit(FolDt *d, u32 node) {
  for (u32 e = d->nodes[node].ents; e != FOL_DT_NONE; e = d->ents[e].next) {
    u32 id = d->ents[e].id;
    if (id < d->cap_marks && d->stamp[id] != d->gen) {
      d->stamp[id]          = d->gen;
      d->dirs[id]           = 0u;
      d->hits[d->n_hits++]  = id;
      if (d->visit != NULL && d->visit(d->vctx, id)) {
        d->stop = 1u;
        return;
      }
    }
  }
}

static void fol_dt_hit_all(FolDt *d, u32 node) {
  fol_dt_hit(d, node);
  u32 fun = d->nodes[node].child, wild = d->nodes[node].wild;
  while (!d->stop && (fun != FOL_DT_NONE || wild != FOL_DT_NONE)) {
    u32 c = fol_dt_take_child(d, &fun, &wild);
    fol_dt_hit_all(d, c);
  }
}

#define FOL_DT_ARGS 16u

// The query subterms still to be met, first to last.
typedef struct FolDtPend {
  Term                    t;
  const struct FolDtPend *next;
} FolDtPend;

// Variables are numbered by first occurrence, so each path binds a
// prefix of bnd. A wildcard alternative can only extend that prefix.
// Constructor edges are the final alternative and need no return frame.
static void fol_dt_general(FolDt *d, u32 node, u32 depth, const FolDtPend *todo,
                           FolDtPend *cells, u32 bound) {
  while (depth < FOL_DT_DEPTH && todo != NULL) {
    Term t = todo->t;
    todo = todo->next;
    depth++;
    for (u32 w = d->nodes[node].wild; w != FOL_DT_NONE; w = d->nodes[w].next) {
      u32 n = bound;
      if (d->numbered) {
        u32 k = FOL_DT_VAR - d->nodes[w].sym;
        if (k == n) {
          d->bnd[n++] = t;
        } else if (!ct_term_eq(d->bnd[k], t)) {
          continue;
        }
      }
      fol_dt_general(d, w, depth, todo, cells, n);
      if (d->stop) {
        return;
      }
    }
    if (term_tag(t) != TAG_CTR) {
      return;
    }
    u32 ar = term_ctr_n(t);
    node = fol_dt_child(d, node, term_ext(t), ar);
    if (node == FOL_DT_NONE) {
      return;
    }
    if (ar > FOL_DT_ARGS) {
      fol_dt_hit_all(d, node);
      return;
    }
    for (u32 i = ar; i > 0u; i--) {
      cells->t    = heap_read(term_val(t) + i);
      cells->next = todo;
      todo        = cells++;
    }
  }
  fol_dt_hit(d, node);
}

// Add to the hits every clause listed under a term that may generalize the
// non-variable `t`, or the binary `t` with its two arguments exchanged.
fn void fol_dt_generals(FolDt *d, Term t, u8 swapped) {
  FolDtPend cells[FOL_DT_DEPTH * FOL_DT_ARGS];
  if (!swapped) {
    FolDtPend whole = {t, NULL};
    fol_dt_general(d, 0u, 0u, &whole, cells, 0u);
    return;
  }
  u32 c = fol_dt_child(d, 0u, term_ext(t), 2u);
  if (c != FOL_DT_NONE) {
    FolDtPend second = {term_ctr_at(t, 0u), NULL};
    FolDtPend first  = {term_ctr_at(t, 1u), &second};
    fol_dt_general(d, c, 1u, &first, cells, 0u);
  }
}

fn u8 fol_dt_marked(const FolDt *d, u32 id) {
  return (id < d->cap_marks && d->stamp[id] == d->gen) ? d->dirs[id] : 0u;
}

fn void fol_dt_end(FolDt *d) {
  d->busy = 0u;
}
