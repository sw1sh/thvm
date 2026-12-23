// Vampire 5.0.1's term code tree (Indexing/CodeTree.cpp,
// Indexing/TermCodeTree.cpp), ported for the order in which its forward
// demodulation index returns the left sides that generalize a term
// (DemodulationLHSIndex, Indexing/TermIndex.cpp:122-147).  Forward
// demodulation rewrites with the first returned unit that passes the
// ordering checks (Inferences/ForwardDemodulation.cpp:110-215), so this
// order decides which unit rewrites a term that several match.
//
// - Code (CodeTree.cpp:684-773): a left side compiles to its preorder,
//   CHECK_FUN per function symbol, ASSIGN_VAR at a variable's first
//   occurrence and CHECK_VAR at a later one, then SUCCESS with the entry.
// - Insertion (incorporate, CodeTree.cpp:804-927): the code follows the
//   ops of the tree that equal its own; at the first that differs it walks
//   that op's alternative chain and appends the rest of its code as a new
//   block at the chain's end.  A chain that shows more than five CHECK_FUN
//   alternatives is compressed (compressCheckOps, CodeTree.cpp:929-1011):
//   its CHECK_FUN ops move into a search structure keyed by symbol, which
//   follows the chain's first op, and the other alternatives come after it
//   in reverse order.
// - Removal (CodeTree.cpp:1013-1147): the entry's SUCCESS turns into FAIL;
//   the block is cut back to its last op with an alternative, and a block
//   left with nothing is unlinked from the op or search structure that
//   points to it.  Every block knows that op, so no variant walk is needed.
// - Retrieval (Matcher::execute, CodeTree.cpp:1368-1447): depth first, an
//   op before its alternatives, the latest alternative first.
//
// A tree of clauses (src/fol/clause_tree.c) has the code of one literal
// after the other, each closed by LIT_END.

#define CT_NONE      0xFFFFFFFFu
#define CT_MAX_DEPTH 256u

enum { CT_FAIL = 0u, CT_SUCCESS = 1u, CT_FUN = 2u, CT_AVAR = 3u, CT_CVAR = 4u, CT_SS = 5u, CT_END = 6u };

typedef struct {
  u64 arg;   // CT_FUN: symbol key; CT_AVAR, CT_CVAR: variable; CT_SUCCESS: entry; CT_SS: structure; CT_END: literal end
  u32 alt;   // the alternative, CT_NONE when there is none
  u32 blk;   // the first op of the op's block; of that op itself, or of a
             // structure's landing op, the op or landing op that leads here
  u32 len;   // at a block's first op: the block's length, else 0
  u8  ins;
} CtOp;

typedef struct {
  u64 *val;
  u32 *tgt;
  u32  n, cap;
  u32  land;  // the landing op
} CtSs;

typedef struct {
  u64  key;   // symbol key; 0 for a variable
  Term t;
  u32  size;  // entries of the subterm
  u32  var;   // variable id
} CtFlat;

typedef struct {
  u32 tp, op;
} CtBt;

// The end of an indexed literal (CodeTree::ILStruct) with the matches the
// current query found for it.
typedef struct {
  u32 *var;    // the clause's numbers of its variables: by first occurrence, sorted, and the place of each in the sorted
  u32 *match;  // pairs: form of a query literal, first binding
  u32  n_var, cap_var, n, cap;
  u32  stamp;
  u8   visited, finished, opposite_only;
} CtEnd;

typedef struct {
  u32 start, count;
} CtVars;

typedef struct FolCtS {
  CtOp   *op;    u32 n_op, cap_op;
  CtSs   *ss;    u32 n_ss, cap_ss;
  u32     entry;
  u32    *at;    u32 cap_at;            // entry -> its SUCCESS
  CtEnd  *end;   u32 n_end, cap_end;
  u32    *idle;  u32 n_idle, cap_idle;  // ends without a literal
  u32    *hole;                         // free blocks by length, kept by a tree of clauses only
  CtVars *vars;  u32 cap_vars;          // entry -> variable ids in first occurrence order
  CtVars  prior;
  FolSubst subst;
  CtOp   *code;  u32 n_code, cap_code;  // insertion: compiled code
  u32    *vid;   u32 n_vid, cap_vid;
  CtFlat *ft;    u32 n_ft, cap_ft;      // the query or removed term, flattened
  CtBt   *bt;    u32 n_bt, cap_bt;
  u32    *bind;  u32 cap_bind;          // ASSIGN_VAR bindings: flat positions or variable ids
  u32    *todo;  u32 n_todo, cap_todo;  // compression
  u32    *chf;   u32 n_chf, cap_chf;
  u32    *oth;   u32 n_oth, cap_oth;
  u32     r_op, r_tp;                   // retrieval state
  u8      r_fresh;
  u8      oom;
} FolCt;

// A function symbol's key: never 0, which marks a variable.
fn u64 ct_key(Term t) {
  if (term_tag(t) != TAG_CTR) {
    return (1ull << 62) | ((u64)t & ((1ull << 62) - 1ull));
  }
  return (1ull << 63) | ((u64)term_ext(t) << 16) | (u64)term_ctr_n(t);
}

fn u8 ct_push_u32(u32 **p, u32 *n, u32 *cap, u32 v) {
  if (!vt_grow((void **)p, cap, *n + 1u, sizeof(u32))) {
    return 0u;
  }
  (*p)[(*n)++] = v;
  return 1u;
}

static u8 ct_term_eq(Term a, Term b) {
  if (a == b) {
    return 1u;
  }
  if (term_tag(a) != term_tag(b)) {
    return 0u;
  }
  if (term_tag(a) == TAG_FVR) {
    return term_ext(a) == term_ext(b);
  }
  if (term_tag(a) != TAG_CTR || term_ext(a) != term_ext(b) || term_ctr_n(a) != term_ctr_n(b)) {
    return 0u;
  }
  u32 n = term_ctr_n(a);
  for (u32 i = 0; i < n; i++) {
    if (!ct_term_eq(term_ctr_at(a, i), term_ctr_at(b, i))) {
      return 0u;
    }
  }
  return 1u;
}

// FlatTerm::create: the preorder of t, one entry per subterm.
static u32 ct_flatten(FolCt *x, Term t, u32 depth) {
  if (depth >= CT_MAX_DEPTH || !vt_grow((void **)&x->ft, &x->cap_ft, x->n_ft + 1u, sizeof(CtFlat))) {
    x->oom = 1u;
    return 0u;
  }
  u32 at = x->n_ft++;
  x->ft[at] = (CtFlat){ 0u, t, 1u, 0u };
  if (term_tag(t) == TAG_FVR) {
    x->ft[at].var = term_ext(t);
    return 1u;
  }
  x->ft[at].key = ct_key(t);
  if (term_tag(t) != TAG_CTR) {
    return 1u;
  }
  u32 size = 1u, n = term_ctr_n(t);
  for (u32 i = 0; i < n && !x->oom; i++) {
    size += ct_flatten(x, term_ctr_at(t, i), depth + 1u);
  }
  x->ft[at].size = size;
  return size;
}

fn u8 ct_code_push(FolCt *x, u8 ins, u64 arg) {
  if (!vt_grow((void **)&x->code, &x->cap_code, x->n_code + 1u, sizeof(CtOp))) {
    x->oom = 1u;
    return 0u;
  }
  x->code[x->n_code++] = (CtOp){ arg, CT_NONE, CT_NONE, 0u, ins };
  return 1u;
}

// Compiler::handleTerm and handleSubterms over SubtermIterator's preorder.
static void ct_compile(FolCt *x, Term t, u32 depth, CtVars *vars) {
  if (x->oom || depth >= CT_MAX_DEPTH) {
    x->oom = 1u;
    return;
  }
  if (term_tag(t) == TAG_FVR) {
    u32 v = term_ext(t);
    if (v >= FOL_MAX_VAR) {
      vars->count = CT_NONE;
    }
    for (u32 i = vars->start; i < x->n_vid; i++) {
      if (x->vid[i] == v) {
        ct_code_push(x, CT_CVAR, i - vars->start);
        return;
      }
    }
    if (!ct_push_u32(&x->vid, &x->n_vid, &x->cap_vid, v)) {
      x->oom = 1u;
      return;
    }
    ct_code_push(x, CT_AVAR, x->n_vid - vars->start - 1u);
    return;
  }
  ct_code_push(x, CT_FUN, ct_key(t));
  if (term_tag(t) != TAG_CTR) {
    vars->count = CT_NONE;
    return;
  }
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++) {
    ct_compile(x, term_ctr_at(t, i), depth + 1u, vars);
  }
}

static u8 ct_op_eq(const FolCt *x, const CtOp *a, const CtOp *b) {
  if (a->ins != CT_END || b->ins != CT_END) {
    return a->ins == b->ins && a->ins != CT_SUCCESS && a->arg == b->arg;
  }
  const CtEnd *e = &x->end[a->arg], *o = &x->end[b->arg];
  return e->n_var == o->n_var && (e->n_var == 0u || memcmp(e->var, o->var, e->n_var * sizeof(u32)) == 0);
}

#define CT_HOLES 64u

static u32 ct_alloc(FolCt *x, u32 n) {
  if (x->hole != NULL && n < CT_HOLES && x->hole[n] != CT_NONE) {
    u32 at = x->hole[n];
    x->hole[n] = x->op[at].alt;
    return at;
  }
  if (!vt_grow((void **)&x->op, &x->cap_op, x->n_op + n, sizeof(CtOp))) {
    x->oom = 1u;
    return CT_NONE;
  }
  u32 at = x->n_op;
  x->n_op += n;
  return at;
}

// The ops of a block that nothing leads to any more.
static void ct_drop(FolCt *x, u32 at, u32 n) {
  for (u32 i = 0u; i < n; i++) {
    if (x->op[at + i].ins == CT_END && ct_push_u32(&x->idle, &x->n_idle, &x->cap_idle, (u32)x->op[at + i].arg)) {
      x->op[at + i].ins = CT_FAIL;
    }
  }
  if (x->hole != NULL && n < CT_HOLES) {
    x->op[at].alt = x->hole[n];
    x->hole[n] = at;
  }
}

// buildBlock: the last cnt ops of the code as a new block.
static u32 ct_block(FolCt *x, u32 from) {
  u32 cnt = x->n_code - from;
  u32 at = ct_alloc(x, cnt);
  if (at == CT_NONE) {
    return CT_NONE;
  }
  for (u32 i = 0; i < cnt; i++) {
    x->op[at + i] = x->code[from + i];
    x->op[at + i].alt = CT_NONE;
    x->op[at + i].blk = i == 0u ? CT_NONE : at;
    x->op[at + i].len = i == 0u ? cnt : 0u;
  }
  x->at[(u32)x->op[at + cnt - 1u].arg] = at + cnt - 1u;
  return at;
}

// SearchStructImpl::targetOp: the position of val, inserted empty when
// absent and insert is set; CT_NONE when absent otherwise.
static u32 ct_ss_pos(FolCt *x, u32 si, u64 val, u8 insert) {
  CtSs *ss = &x->ss[si];
  u32 lo = 0u, hi = ss->n;
  while (lo < hi) {
    u32 mid = (lo + hi) / 2u;
    if (ss->val[mid] < val) {
      lo = mid + 1u;
    } else {
      hi = mid;
    }
  }
  if (lo < ss->n && ss->val[lo] == val) {
    return lo;
  }
  if (!insert) {
    return CT_NONE;
  }
  if (ss->n + 1u > ss->cap) {
    u32  nc = ss->cap ? ss->cap * 2u : 8u;
    u64 *nv = (u64 *)realloc(ss->val, (size_t)nc * sizeof(u64));
    if (nv == NULL) {
      x->oom = 1u;
      return CT_NONE;
    }
    ss->val = nv;
    u32 *nt = (u32 *)realloc(ss->tgt, (size_t)nc * sizeof(u32));
    if (nt == NULL) {
      x->oom = 1u;
      return CT_NONE;
    }
    ss->tgt = nt;
    ss->cap = nc;
  }
  memmove(ss->val + lo + 1u, ss->val + lo, (size_t)(ss->n - lo) * sizeof(u64));
  memmove(ss->tgt + lo + 1u, ss->tgt + lo, (size_t)(ss->n - lo) * sizeof(u32));
  ss->val[lo] = val;
  ss->tgt[lo] = CT_NONE;
  ss->n++;
  return lo;
}

static void ct_destroy_ss(FolCt *x, u32 si) {
  CtSs *ss = &x->ss[si];
  free(ss->val);
  free(ss->tgt);
  ss->val = NULL;
  ss->tgt = NULL;
  ss->n = ss->cap = 0u;
}

// compressCheckOps<FN_STRUCT>.
static void ct_compress(FolCt *x, u32 chain) {
  x->n_todo = x->n_chf = x->n_oth = 0u;
  if (!ct_push_u32(&x->todo, &x->n_todo, &x->cap_todo, x->op[chain].alt)) {
    x->oom = 1u;
    return;
  }
  while (x->n_todo > 0u && !x->oom) {
    u32 o = x->todo[--x->n_todo];
    if (x->op[o].alt != CT_NONE && !ct_push_u32(&x->todo, &x->n_todo, &x->cap_todo, x->op[o].alt)) {
      x->oom = 1u;
    }
    if (x->op[o].ins == CT_FUN) {
      if (!ct_push_u32(&x->chf, &x->n_chf, &x->cap_chf, o)) {
        x->oom = 1u;
      }
    } else if (x->op[o].ins == CT_SS) {
      u32 si = (u32)x->op[o].arg;
      for (u32 i = 0; i < x->ss[si].n; i++) {
        if (x->ss[si].tgt[i] != CT_NONE &&
            !ct_push_u32(&x->todo, &x->n_todo, &x->cap_todo, x->ss[si].tgt[i])) {
          x->oom = 1u;
        }
      }
      ct_destroy_ss(x, si);
      ct_drop(x, o, 1u);
    } else if (!ct_push_u32(&x->oth, &x->n_oth, &x->cap_oth, o)) {
      x->oom = 1u;
    }
  }
  if (x->oom || !vt_grow((void **)&x->ss, &x->cap_ss, x->n_ss + 1u, sizeof(CtSs))) {
    x->oom = 1u;
    return;
  }
  u32 land = ct_alloc(x, 1u);
  if (land == CT_NONE) {
    return;
  }
  u32 si = x->n_ss++;
  x->ss[si] = (CtSs){ NULL, NULL, 0u, 0u, land };
  x->op[land] = (CtOp){ si, CT_NONE, chain, 0u, CT_SS };
  for (u32 i = 0; i < x->n_chf; i++) {
    u32 o = x->chf[i];
    u32 p = ct_ss_pos(x, si, x->op[o].arg, 1u);
    if (p == CT_NONE) {
      return;
    }
    x->ss[si].tgt[p] = o;
    x->op[o].alt = CT_NONE;
    x->op[o].blk = land;
  }
  x->op[chain].alt = land;
  u32 prev = land;
  while (x->n_oth > 0u) {
    u32 o = x->oth[--x->n_oth];
    x->op[prev].alt = o;
    x->op[o].blk = prev;
    prev = o;
  }
  x->op[prev].alt = CT_NONE;
}

static void ct_incorporate(FolCt *x) {
  u32 clen = x->n_code;
  if (x->entry == CT_NONE) {
    x->entry = ct_block(x, 0u);
    return;
  }
  u32 tail_op = CT_NONE, tail_ss = CT_NONE, tail_pos = 0u, matched = 0u;
  u32 tree = x->entry;
  for (u32 i = 0; i < clen; i++) {
    u32 chain = tree, funs = 0u;
    for (;;) {
      if (x->op[tree].ins == CT_SS) {
        if (x->code[i].ins == CT_FUN) {
          u32 si = (u32)x->op[tree].arg;
          u32 p = ct_ss_pos(x, si, x->code[i].arg, 1u);
          if (p == CT_NONE) {
            return;
          }
          if (x->ss[si].tgt[p] == CT_NONE) {
            tail_ss = si;
            tail_pos = p;
            matched = i;
            goto matching_done;
          }
          tree = x->ss[si].tgt[p];
          continue;
        }
      } else if (ct_op_eq(x, &x->code[i], &x->op[tree])) {
        break;
      }
      if (x->op[tree].alt == CT_NONE) {
        tail_op = tree;
        matched = i;
        goto matching_done;
      }
      tree = x->op[tree].alt;
      if (x->op[tree].ins == CT_FUN && ++funs > 5u) {
        ct_compress(x, chain);
        if (x->oom) {
          return;
        }
        tree = chain;
        funs = 0u;
      }
    }
    tree++;
  }
  matched = clen - 1u;
  while (x->op[tree].alt != CT_NONE) {
    tree = x->op[tree].alt;
  }
  tail_op = tree;
matching_done:;
  u32 b = ct_block(x, matched);
  if (b == CT_NONE) {
    return;
  }
  if (tail_ss != CT_NONE) {
    x->ss[tail_ss].tgt[tail_pos] = b;
    x->op[b].blk = x->ss[tail_ss].land;
  } else {
    x->op[tail_op].alt = b;
    x->op[b].blk = tail_op;
  }
  for (u32 i = 0u; i < matched; i++) {
    if (x->code[i].ins == CT_END) {
      ct_push_u32(&x->idle, &x->n_idle, &x->cap_idle, (u32)x->code[i].arg);
    }
  }
}

// The compiled code joins the tree, as the entry data.
static u8 ct_put(FolCt *x, u32 data) {
  u32 cap = x->cap_at;
  ct_code_push(x, CT_SUCCESS, data);
  if (x->oom || !vt_grow((void **)&x->at, &x->cap_at, data + 1u, sizeof(u32))) {
    x->oom = 1u;
    return 0u;
  }
  for (u32 i = cap; i < x->cap_at; i++) {
    x->at[i] = CT_NONE;
  }
  ct_incorporate(x);
  return !x->oom;
}

// TermCodeTree::insert: data is the entry's number.
static u8 fol_ct_insert(FolCt *x, Term lhs, u32 data) {
  if (x->oom || !vt_grow((void **)&x->vars, &x->cap_vars, data + 1u, sizeof(CtVars))) {
    x->oom = 1u;
    return 0u;
  }
  x->n_code = 0u;
  CtVars *vars = &x->vars[data];
  *vars = (CtVars){ x->n_vid, 0u };
  ct_compile(x, lhs, 0u, vars);
  if (vars->count != CT_NONE) {
    vars->count = x->n_vid - vars->start;
  }
  return ct_put(x, data);
}

fn u8 ct_bt_push(FolCt *x, u32 tp, u32 op) {
  if (!vt_grow((void **)&x->bt, &x->cap_bt, x->n_bt + 1u, sizeof(CtBt))) {
    x->oom = 1u;
    return 0u;
  }
  x->bt[x->n_bt++] = (CtBt){ tp, op };
  return 1u;
}

static u32 ct_first(const FolCt *x, u32 op) {
  return x->op[op].len != 0u || x->op[op].ins == CT_SS ? op : x->op[op].blk;
}

static void ct_fail(FolCt *x, u32 op) {
  if (x->op[op].ins == CT_END) {
    ct_push_u32(&x->idle, &x->n_idle, &x->cap_idle, (u32)x->op[op].arg);
  }
  x->op[op].ins = CT_FAIL;
}

static void ct_link(FolCt *x, u32 by, u32 alt) {
  x->op[by].alt = alt;
  if (alt != CT_NONE) {
    x->op[alt].blk = by;
  }
}

// optimizeMemoryAfterRemoval, from the op that turned into FAIL.
static void ct_after_removal(FolCt *x, u32 op) {
  for (;;) {
    u32 first = ct_first(x, op);
    while (op > first && x->op[op].alt == CT_NONE) {
      op--;
    }
    if (op != first) {
      ct_fail(x, op);
      return;
    }
    u32 alt = x->op[first].alt, by = x->op[first].blk;
    if (by == CT_NONE && alt != CT_NONE && x->op[alt].ins == CT_SS) {
      ct_fail(x, first);
      return;
    }
    u64 key = x->op[first].arg;
    ct_drop(x, first, x->op[first].len);
    if (by == CT_NONE) {
      x->entry = alt;
      if (alt != CT_NONE) {
        x->op[alt].blk = CT_NONE;
      }
      return;
    }
    if (x->op[by].ins == CT_SS && x->op[by].alt != first) {
      u32 land = by, si = (u32)x->op[by].arg, left = 0u;
      x->ss[si].tgt[ct_ss_pos(x, si, key, 0u)] = CT_NONE;
      for (u32 i = 0u; i < x->ss[si].n; i++) {
        left += x->ss[si].tgt[i] != CT_NONE;
      }
      if (left != 0u) {
        return;
      }
      alt = x->op[land].alt;
      by  = x->op[land].blk;
      ct_destroy_ss(x, si);
      ct_drop(x, land, 1u);
    }
    ct_link(x, by, alt);
    if (x->op[by].ins == CT_SUCCESS || x->op[by].ins == CT_SS) {
      return;
    }
    u32 head = ct_first(x, by);
    for (u32 q = by + 1u; q != head + x->op[head].len; q++) {
      if (x->op[q].alt != CT_NONE || x->op[q].ins == CT_SUCCESS) {
        return;
      }
    }
    op = by;
  }
}

// The entry data leaves the tree.
static void fol_ct_remove(FolCt *x, u32 data) {
  if (x->oom || data >= x->cap_at || x->at[data] == CT_NONE) {
    return;
  }
  u32 op = x->at[data];
  x->at[data] = CT_NONE;
  ct_fail(x, op);
  x->op[op].arg = 0u;
  ct_after_removal(x, op);
}

// Restart at a subterm of the same flat query, dropping the previous
// matcher's unexplored alternatives.
fn void fol_ct_begin_at(FolCt *x, u32 pos) {
  x->n_bt = 0u;
  x->r_op = x->entry;
  x->r_tp = pos;
  x->r_fresh = 1u;
}

// TermMatcher::init: the generalizations of t, one per fol_ct_next.
static u8 fol_ct_begin(FolCt *x, Term t) {
  if (x->oom || x->entry == CT_NONE) {
    return 0u;
  }
  x->n_ft = 0u;
  ct_flatten(x, t, 0u);
  if (x->oom || !vt_grow((void **)&x->bind, &x->cap_bind, x->n_ft + 1u, sizeof(u32))) {
    x->oom = 1u;
    return 0u;
  }
  fol_ct_begin_at(x, 0u);
  return 1u;
}

// Matcher::execute: the next entry, CT_NONE when there is none.
static u32 fol_ct_next(FolCt *x) {
  u32 cur = x->r_op, tp = x->r_tp;
  if (x->r_fresh) {
    x->r_fresh = 0u;
  } else {
    goto backtrack;
  }
  for (;;) {
    const CtOp *o = &x->op[cur];
    u32 next = cur + 1u, pos = tp;
    switch (o->ins) {
      case CT_FAIL: {
        goto fail;
      }
      case CT_SUCCESS: {
        if (o->alt != CT_NONE && !ct_bt_push(x, tp, o->alt)) {
          return CT_NONE;
        }
        x->r_op = cur;
        x->r_tp = tp;
        return (u32)o->arg;
      }
      case CT_FUN: {
        if (x->ft[tp].key != o->arg) {
          goto fail;
        }
        pos++;
        break;
      }
      case CT_AVAR: {
        x->bind[(u32)o->arg] = tp;
        pos += x->ft[tp].size;
        break;
      }
      case CT_CVAR: {
        const CtFlat *prior = &x->ft[x->bind[(u32)o->arg]];
        if (prior->size != x->ft[tp].size || !ct_term_eq(prior->t, x->ft[tp].t)) {
          goto fail;
        }
        pos += x->ft[tp].size;
        break;
      }
      case CT_END: {
        goto fail;
      }
      case CT_SS: {
        u32 p = x->ft[tp].key == 0u ? CT_NONE : ct_ss_pos(x, (u32)o->arg, x->ft[tp].key, 0u);
        if (p == CT_NONE || (next = x->ss[(u32)o->arg].tgt[p]) == CT_NONE) {
          goto fail;
        }
        break;
      }
    }
    if (o->alt != CT_NONE && !ct_bt_push(x, tp, o->alt)) {
      return CT_NONE;
    }
    cur = next;
    tp  = pos;
    continue;
  fail:
    // A failed instruction consumed no input. Try its alternative at
    // this position without first pushing and popping a choice point.
    if (o->alt != CT_NONE) {
      cur = o->alt;
      continue;
    }
  backtrack:
    if (x->n_bt == 0u) {
      return CT_NONE;
    }
    CtBt b = x->bt[--x->n_bt];
    tp = b.tp;
    cur = b.op;
  }
}

// Variants share instructions but each SUCCESS has its own variable names.
static u8 fol_ct_bind(FolCt *x) {
  CtVars vars = x->vars[(u32)x->op[x->r_op].arg];
  if (vars.count == CT_NONE) {
    return 0u;
  }
  for (u32 i = 0u; i < x->prior.count; i++) {
    x->subst.bindings[x->vid[x->prior.start + i]] = 0u;
  }
  x->prior = vars;
  for (u32 i = 0u; i < vars.count; i++) {
    u32 v = x->vid[vars.start + i];
    x->subst.bindings[v] = x->ft[x->bind[i]].t;
  }
  return 1u;
}

static void fol_ct_release(FolCt *x) {
  for (u32 i = 0; i < x->n_ss; i++) {
    ct_destroy_ss(x, i);
  }
  free(x->op); free(x->ss); free(x->vars); free(x->code); free(x->vid); free(x->ft);
  for (u32 i = 0u; i < x->n_end; i++) {
    free(x->end[i].var);
    free(x->end[i].match);
  }
  free(x->bt); free(x->bind); free(x->at); free(x->end); free(x->idle); free(x->hole);
  free(x->todo); free(x->chf); free(x->oth);
}

static void fol_ct_free(FolCt *x) {
  if (x != NULL) {
    fol_ct_release(x);
    free(x);
  }
}
