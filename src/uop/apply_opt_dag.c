// uop/apply_opt_dag.c - apply one KOpt to a kernel's UOp DAG (kernel_apply_opt
// calls uop_dag_apply_kopt).  Each helper returns the rewritten root; 0, or the
// root itself, means the opt does not apply.

// KOP_TC: wrap the store's REDUCE in OPT(_, TC, factor), or re-factor its
// OPT_TC; 0 when there is none.
fn Term uop_dag_apply_tc(Term root, u32 factor) {
  if (term_tag(root) != TAG_UOP || term_ext(root) != UOP_STORE) return 0;
  u64 sloc = term_val(root);
  Term buf   = heap_read(sloc + 0);
  Term addr  = heap_read(sloc + 1);
  Term value = heap_read(sloc + 2);

  Term new_value = 0;
  if (term_tag(value) == TAG_UOP && term_ext(value) == UOP_REDUCE) {
    new_value = uop_opt(value, UOP_OPT_TC, factor);
  } else if (term_tag(value) == TAG_UOP && term_ext(value) == UOP_OPT
             && uop_opt_kind(value) == UOP_OPT_TC) {
    Term inner = uop_opt_target(value);
    if (term_tag(inner) != TAG_UOP || term_ext(inner) != UOP_REDUCE) return 0;
    new_value = uop_opt(inner, UOP_OPT_TC, factor);
  } else if (ru_fuse_epilogue_on()) {
    // THVM_FUSE_MATMUL_EPILOGUE: wrap the matmul REDUCE under an elementwise
    // chain in place; rmu_detect_matmul_tc accepts the chain around an OPT_TC.
    Term red = rec_tc_find_epilogue_reduce(value);
    if (red == 0) return 0;
    Term tc = uop_opt(red, UOP_OPT_TC, factor);
    new_value = uop_substitute(value, &red, &tc, 1);
  } else {
    return 0;
  }

  if (new_value == value) return root;
  return uop_store(buf, addr, new_value);
}

// The RANGE leaves an opt rewrites and their replacements, for uop_substitute:
// one pass, so a two-way map (SWAP sends A to B and B to A) does not cycle, and
// a REDUCE's ranges change with the leaves of its body (tinygrad's shift_to,
// codegen/opt/postrange.py:79-87).
#define APPLY_OPT_DAG_SPLIT_MAP_CAP 64

typedef struct {
  Term from[APPLY_OPT_DAG_SPLIT_MAP_CAP];
  Term to  [APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32  n;
} ApplyOptDagMap;

static void apply_opt_dag_map(ApplyOptDagMap *m, Term from, Term to) {
  m->from[m->n] = from;
  m->to  [m->n] = to;
  m->n++;
}

// Push t's children: an OPT's target, a kernel REDUCE's ranges, and an AFTER's
// two stores when `into_after`.
static void aod_walk_children(UOpWalk *w, Term t, int into_after) {
  u32 op = term_ext(t);
  if (op == UOP_BUFFER || op == UOP_CONST || op == UOP_INVALID || op == UOP_RANGE) {
    return;
  }
  if (op == UOP_OPT) {
    uop_walk_push(w, uop_opt_target(t));
    return;
  }
  if (op == UOP_REDUCE && uop_reduce_is_ranged(t)) {
    for (u32 i = 0; i < uop_reduce_n_axes(t); i++) {
      uop_walk_push(w, uop_reduce_slot(t, i));
    }
  }
  u8  ar  = (op == UOP_AFTER && into_after) ? 2 : uop_arity(op);
  u64 loc = term_val(t);
  for (u8 i = 0; i < ar && i < MAX_UOP_SRC; i++) {
    uop_walk_push(w, heap_read(loc + i));
  }
}

// The one RANGE leaf of `target_axis`; 0 when there is none or several.
static Term apply_opt_dag_find_range(Term root, u32 target_axis) {
  if (root == 0) return 0;
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  Term found = 0, t;
  int  several = 0;
  while (!several && (t = uop_walk_pop(&w)) != 0) {
    if (term_ext(t) == UOP_RANGE) {
      if (uop_range_axis_id(t) == target_axis) {
        several = found != 0;
        found   = t;
      }
      continue;
    }
    aod_walk_children(&w, t, 0);
  }
  uop_walk_free(&w);
  return several ? 0 : found;
}

static u8 apply_opt_dag_inner_kax(u8 op) {
  if (op == KOP_UPCAST)   return (u8)KAX_UPCAST;
  if (op == KOP_UNROLL)   return (u8)KAX_UNROLL;
  if (op == KOP_LOCAL)    return (u8)KAX_LOCAL;
  return (u8)KAX_LOOP;
}

static u32 apply_opt_dag_inner_opt_kind(u8 op) {
  if (op == KOP_UPCAST)                              return UOP_OPT_UPCAST;
  if (op == KOP_UNROLL)                              return UOP_OPT_UNROLL;
  return 0xFFu;  // KOP_LOCAL: no UOP_OPT wrap
}

// The distinct RANGE leaves under `root`, every store of an AFTER root
// included, into out[0..cap); returns the count, or cap + 1 when there are
// more, and then the caller bails.
static u32 apply_opt_dag_collect_ranges(Term root, Term *out, u32 cap) {
  if (root == 0) return 0;
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  u32  n = 0;
  Term t;
  while ((t = uop_walk_pop(&w)) != 0) {
    if (term_ext(t) == UOP_RANGE) {
      if (n == cap) {
        n = cap + 1;
        break;
      }
      out[n++] = t;
      continue;
    }
    aod_walk_children(&w, t, 1);
  }
  uop_walk_free(&w);
  return n;
}

// tinygrad split_targets (codegen/opt/postrange.py:14-15), checked in shift_to
// (:80).  thvm's KAX_LOOP is tinygrad's WEAK, and a REDUCE axis splits into a
// local by KOP_GROUP (KAX_GROUP_REDUCE, tinygrad's GROUP_REDUCE before #18388).
fn int kop_split_source_ok(u8 op, u32 axis_type) {
  switch (op) {
    case KOP_UPCAST:
      return axis_type == KAX_LOOP || axis_type == KAX_GLOBAL
          || axis_type == KAX_LOCAL;
    case KOP_UNROLL:
      return axis_type == KAX_REDUCE || axis_type == KAX_GROUP_REDUCE;
    case KOP_LOCAL:
      return axis_type == KAX_LOOP || axis_type == KAX_GLOBAL;
    case KOP_GROUP:
    case KOP_GROUPTOP:
      return axis_type == KAX_REDUCE;
    default:
      return 0;
  }
}

// KOP_GLOBAL: stamp the KAX_LOOP RANGE leaves of `axis_id` KAX_GLOBAL; other
// axis types carry meaning and stay.  rmu_emit_matmul_tc binds a GLOBAL M or N
// to threadgroups.  Returns `root` unchanged when no RANGE matched.
fn Term uop_dag_apply_global(Term root, u32 axis_id) {
  Term ranges[APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32  n = apply_opt_dag_collect_ranges(root, ranges, APPLY_OPT_DAG_SPLIT_MAP_CAP);
  if (n > APPLY_OPT_DAG_SPLIT_MAP_CAP) return root;
  ApplyOptDagMap m = {0};
  for (u32 i = 0; i < n; i++) {
    if (uop_range_axis_id(ranges[i]) == axis_id && uop_range_axis_type(ranges[i]) == KAX_LOOP) {
      apply_opt_dag_map(&m, ranges[i], uop_range(axis_id, KAX_GLOBAL, uop_range_extent(ranges[i])));
    }
  }
  return uop_substitute(root, m.from, m.to, m.n);
}

static int apply_opt_dag_reduce_names(Term red, u32 axis_id) {
  u32 n = uop_reduce_n_axes(red);
  for (u32 i = 0; i < n; i++) {
    if (uop_reduce_axis(red, i) == axis_id) {
      return 1;
    }
  }
  return 0;
}

static void apply_opt_dag_push_srcs(UOpWalk *w, Term t) {
  u8  ar  = uop_arity((u8)term_ext(t));
  u64 loc = term_val(t);
  for (u8 i = 0; i < ar && i < MAX_UOP_SRC; i++) {
    uop_walk_push(w, heap_read(loc + i));
  }
}

// First UOP_REDUCE reachable from `root` that reduces `axis_id`, or 0.
static Term apply_opt_dag_reduce_of(Term root, u32 axis_id) {
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  Term found = 0;
  for (Term t = uop_walk_pop(&w); t != 0; t = uop_walk_pop(&w)) {
    if (term_ext(t) == UOP_REDUCE && apply_opt_dag_reduce_names(t, axis_id)) {
      found = t;
      break;
    }
    apply_opt_dag_push_srcs(&w, t);
  }
  uop_walk_free(&w);
  return found;
}

// 1 iff a UOP_REDUCE reachable from `root` reduces `axis_id`, tinygrad's
// Scheduler.reduce_axes (codegen/opt/postrange.py:92-95).
fn int uop_dag_reduces_axis(Term root, u32 axis_id) {
  return apply_opt_dag_reduce_of(root, axis_id) != 0;
}

// KOP_UPCAST/UNROLL/LOCAL: split RANGE `target_axis` (extent E) into an outer
// E/k and an inner k at id target_axis+1, move later ids up one, and read the
// old leaf as outer*k + inner.  0 unless k divides E and kop_split_source_ok.
fn Term uop_dag_apply_split(Term root, u8 op, u32 target_axis, u32 k) {
  if (k == 0) return 0;
  Term old_leaf = apply_opt_dag_find_range(root, target_axis);
  if (old_leaf == 0) {
    return 0;
  }
  u32 extent = uop_range_extent(old_leaf);
  // A symbolic (kvar) extent packs a var id that `/ k` would turn into a bogus
  // bound; tinygrad's upcastable_dims and unrollable_dims skip symbolic dims.
  if (kvar_extent_is_var(extent)) {
    return 0;
  }
  if (extent % k != 0) {
    return 0;
  }
  u32 axis_type_outer = uop_range_axis_type(old_leaf);
  if (!kop_split_source_ok(op, axis_type_outer)) {
    return 0;
  }
  // tinygrad codegen/opt/postrange.py:128-130: UNROLL only a reduced axis.
  if (op == KOP_UNROLL && !uop_dag_reduces_axis(root, target_axis)) {
    return 0;
  }
  u8  inner_kax       = apply_opt_dag_inner_kax(op);
  u32 opt_kind        = apply_opt_dag_inner_opt_kind(op);

  Term outer = uop_range(target_axis,     axis_type_outer, extent / k);
  Term inner = uop_range(target_axis + 1, inner_kax,       k);
  Term inner_wrapped = (opt_kind != 0xFFu)
                       ? uop_opt(inner, opt_kind, k)
                       : inner;
  Term scaled = uop_int_binary(UOP_IMUL, outer, uop_const(DT_INT32, k));
  Term linear = uop_int_binary(UOP_IADD, scaled, inner_wrapped);

  ApplyOptDagMap m = {0};
  apply_opt_dag_map(&m, old_leaf, linear);

  Term ranges[APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32 n_ranges = apply_opt_dag_collect_ranges(root, ranges,
                                              APPLY_OPT_DAG_SPLIT_MAP_CAP);
  if (n_ranges > APPLY_OPT_DAG_SPLIT_MAP_CAP) return 0;
  for (u32 i = 0; i < n_ranges; i++) {
    Term r = ranges[i];
    if (uop_range_axis_id(r) > target_axis) {
      apply_opt_dag_map(&m, r, uop_range(uop_range_axis_id(r) + 1, uop_range_axis_type(r), uop_range_extent(r)));
    }
  }
  return uop_substitute(root, m.from, m.to, m.n);
}

// 1 iff `red` loops the inner half of a split: a split leaves outer*k + inner in
// the REDUCE's own slot, so of nested reduces only the owner holds it there.
fn int uop_reduce_owns_split_axis(Term red, u32 inner_aid) {
  if (term_tag(red) != TAG_UOP || term_ext(red) != UOP_REDUCE || !uop_reduce_is_ranged(red)) {
    return 0;
  }
  for (u32 i = 0; i < uop_reduce_n_axes(red); i++) {
    if (uop_reduce_axis(red, i) != inner_aid
        && apply_opt_dag_find_range(uop_reduce_slot(red, i), inner_aid) != 0) {
      return 1;
    }
  }
  return 0;
}

// No group inside another reduce (tinygrad codegen/opt/postrange.py:131-134):
// no reduce range may be open at the REDUCE, in its body yet closed neither by
// it nor by a reduce there (uop/ops.py:469-497).

// A REDUCE closes the axes it names and the inner halves of their splits.
static int apply_opt_dag_reduce_closes(Term red, u32 aid, u32 kax) {
  if (apply_opt_dag_reduce_names(red, aid)) {
    return 1;
  }
  return kax == KAX_UNROLL && uop_reduce_owns_split_axis(red, aid);
}

// 1 iff `red` or a REDUCE in its body closes the range (aid, kax).
static int apply_opt_dag_closed_in(Term red, u32 aid, u32 kax) {
  if (apply_opt_dag_reduce_closes(red, aid, kax)) {
    return 1;
  }
  UOpWalk w = {0};
  uop_walk_push(&w, uop_reduce_src(red));
  int closed = 0;
  for (Term t = uop_walk_pop(&w); t != 0; t = uop_walk_pop(&w)) {
    if (term_ext(t) == UOP_REDUCE && apply_opt_dag_reduce_closes(t, aid, kax)) {
      closed = 1;
      break;
    }
    apply_opt_dag_push_srcs(&w, t);
  }
  uop_walk_free(&w);
  return closed;
}

// A REDUCE, UNROLL or GROUP_REDUCE range still open at `red`, or 0: the check's
// (REDUCE, UNROLL) plus the GROUP_REDUCE it listed before tinygrad #18388.
static Term apply_opt_dag_open_reduce_range(Term red) {
  UOpWalk w = {0};
  uop_walk_push(&w, uop_reduce_src(red));
  Term open = 0;
  for (Term t = uop_walk_pop(&w); t != 0; t = uop_walk_pop(&w)) {
    if (term_ext(t) != UOP_RANGE) {
      apply_opt_dag_push_srcs(&w, t);
      continue;
    }
    u32 kax = uop_range_axis_type(t);
    if ((kax == KAX_REDUCE || kax == KAX_UNROLL || kax == KAX_GROUP_REDUCE)
        && !apply_opt_dag_closed_in(red, uop_range_axis_id(t), kax)) {
      open = t;
      break;
    }
  }
  uop_walk_free(&w);
  return open;
}

// KOP_GROUP/GROUPTOP: stamp the REDUCE axis KAX_GROUP_REDUCE and wrap its
// leaves in OPT(_, GROUP_REDUCE, k), rendered as a threadgroup-shared reduce
// (rmu_emit_group_reduce).  No id split: the k threads stride the full extent.
fn Term uop_dag_apply_group_reduce(Term root, u32 target_axis, u32 k) {
  if (k == 0) return 0;
  Term ranges[APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32 n_ranges = apply_opt_dag_collect_ranges(root, ranges,
                                              APPLY_OPT_DAG_SPLIT_MAP_CAP);
  if (n_ranges > APPLY_OPT_DAG_SPLIT_MAP_CAP) return 0;
  ApplyOptDagMap m = {0};
  u32 extent = 0;
  // Every leaf of the axis, not one: an im2col conv indexes x and w through
  // separate RANGE Terms that share the axis id.
  for (u32 i = 0; i < n_ranges; i++) {
    Term r = ranges[i];
    if (uop_range_axis_id(r) != target_axis) continue;
    if (!kop_split_source_ok(KOP_GROUP, uop_range_axis_type(r))) {
      return 0;
    }
    u32 e = uop_range_extent(r);
    if (e == 0 || e % k != 0) {
      return 0;
    }
    if (extent == 0) extent = e;
    else if (e != extent) {
      return 0;
    }
    apply_opt_dag_map(&m, r, uop_opt(uop_range(target_axis, KAX_GROUP_REDUCE, e), UOP_OPT_GROUP_REDUCE, k));
  }
  if (m.n == 0) {
    return 0;
  }
  // A REDUCE must reduce the axis and not sit inside another reduce (tinygrad
  // codegen/opt/postrange.py:128-134).
  Term red = apply_opt_dag_reduce_of(root, target_axis);
  if (red == 0) {
    return 0;
  }
  Term open = apply_opt_dag_open_reduce_range(red);
  if (open != 0) {
    return 0;
  }
  return uop_substitute(root, m.from, m.to, m.n);
}

// KOP_SWAP: exchange the ids of axes a and b.  Returns `root` unchanged when
// neither axis has a leaf.
fn Term uop_dag_apply_swap(Term root, u32 axis_a, u32 axis_b) {
  if (axis_a == axis_b) return root;
  Term ranges[APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32 n_ranges = apply_opt_dag_collect_ranges(root, ranges,
                                              APPLY_OPT_DAG_SPLIT_MAP_CAP);
  if (n_ranges > APPLY_OPT_DAG_SPLIT_MAP_CAP) return 0;
  ApplyOptDagMap m = {0};
  for (u32 i = 0; i < n_ranges; i++) {
    Term r  = ranges[i];
    u32  id = uop_range_axis_id(r);
    if (id == axis_a || id == axis_b) {
      apply_opt_dag_map(&m, r, uop_range(id == axis_a ? axis_b : axis_a, uop_range_axis_type(r), uop_range_extent(r)));
    }
  }
  return uop_substitute(root, m.from, m.to, m.n);
}

// The distinct ranged REDUCEs under `root` into *out (malloc'd), and the
// highest RANGE id in *top; returns the count.
static u32 apply_opt_dag_collect_reduces(Term root, Term **out, u32 *top) {
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  u32 n = 0, cap = 0;
  *out = NULL;
  *top = 0;
  for (Term t = uop_walk_pop(&w); t != 0; t = uop_walk_pop(&w)) {
    if (term_ext(t) == UOP_RANGE) {
      u32 a = uop_range_axis_id(t);
      *top = a > *top ? a : *top;
      continue;
    }
    if (term_ext(t) == UOP_REDUCE && uop_reduce_is_ranged(t)) {
      if (n == cap) {
        cap  = cap ? 2 * cap : 16;
        *out = (Term *)realloc(*out, cap * sizeof(Term));
        if (*out == NULL) {
          thvm_fatal("uop_dag_own_reduce_axes: out of memory");
        }
      }
      (*out)[n++] = t;
    }
    aod_walk_children(&w, t, 0);
  }
  uop_walk_free(&w);
  return n;
}

static int apply_opt_dag_reduces_share_axis(Term a, Term b) {
  for (u32 i = 0; i < uop_reduce_n_axes(a); i++) {
    if (apply_opt_dag_reduce_names(b, uop_reduce_axis(a, i))) {
      return 1;
    }
  }
  return 0;
}

// `red` over fresh ranges, their ids from `id` up.
static Term apply_opt_dag_fresh_reduce(Term red, u32 id) {
  ApplyOptDagMap m = {0};
  for (u32 i = 0; i < uop_reduce_n_axes(red); i++) {
    Term r = uop_reduce_range(red, i);
    apply_opt_dag_map(&m, r, uop_range(id + i, uop_range_axis_type(r), uop_range_extent(r)));
  }
  return uop_substitute(red, m.from, m.to, m.n);
}

static Term apply_opt_dag_own_axes_store(Term store, void *ctx) {
  (void)ctx;
  for (;;) {
    Term *reds;
    u32   top;
    u32   n      = apply_opt_dag_collect_reduces(store, &reds, &top);
    Term  shared = 0;
    for (u32 i = 1; i < n && shared == 0; i++) {
      for (u32 j = 0; j < i && shared == 0; j++) {
        shared = apply_opt_dag_reduces_share_axis(reds[i], reds[j]) ? reds[i] : 0;
      }
    }
    free(reds);
    if (shared == 0) {
      return store;
    }
    Term fresh = apply_opt_dag_fresh_reduce(shared, top + 1);
    store = uop_substitute(store, &shared, &fresh, 1);
  }
}

// Every REDUCE of a store loops ranges of its own.  A value inlined at two
// readers' indices leaves two copies of its REDUCE over one range.  tinygrad
// loops the two together (merge_reduce_ends, codegen/__init__.py:177); here an
// accumulator is named after its axis and a split axis has one owner.  Neither
// copy holds the other, so each round leaves one pair less.
fn Term uop_dag_own_reduce_axes(Term root) {
  return uop_root_map_stores(root, apply_opt_dag_own_axes_store, NULL);
}

static int apply_opt_dag_has_id(u32 const *ids, u32 n, u32 id) {
  for (u32 i = 0; i < n; i++) {
    if (ids[i] == id) return 1;
  }
  return 0;
}

// Renumber a kernel's RANGE ids to 0..n-1, as each tinygrad kernel's axes start
// fresh, so identical kernels render byte-identical source.  The axes no REDUCE
// loops come first, in their order; then each REDUCE's, after those of the
// REDUCEs in its body, as renumber_range visits them (schedule/rangeify.py:299:
// graph_rewrite queues a node's sources together and descends into the first).
// Returns `root` when the ids are already so, or when there are too many ranges
// to renumber them all.
fn Term uop_dag_renumber_axes(Term root) {
  if (root == 0 || term_tag(root) != TAG_UOP) return root;
  // ids[]: the old ids in their new order, the first n_out of them not reduced;
  // reduced[]: the axes of the REDUCEs met so far, each queued before its body.
  Term ranges [APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32  ids    [APPLY_OPT_DAG_SPLIT_MAP_CAP];
  u32  reduced[APPLY_OPT_DAG_SPLIT_MAP_CAP + MAX_DIM];
  u32  n_ranges = 0, n_ids = 0, n_out = 0, n_reduced = 0;
  UOpWalk w = {0};
  uop_walk_push(&w, root);
  for (Term t = uop_walk_pop(&w); t != 0; t = uop_walk_pop(&w)) {
    if (term_ext(t) == UOP_RANGE) {
      if (n_ranges == APPLY_OPT_DAG_SPLIT_MAP_CAP) {
        uop_walk_free(&w);
        return root;
      }
      ranges[n_ranges++] = t;
      u32 id = uop_range_axis_id(t);
      if (apply_opt_dag_has_id(ids, n_ids, id)) continue;
      u32 at = n_ids++;
      if (!apply_opt_dag_has_id(reduced, n_reduced, id)) {
        at = n_out++;
        while (at > 0 && ids[at - 1] > id) at--;
      }
      memmove(ids + at + 1, ids + at, (n_ids - 1 - at) * sizeof(u32));
      ids[at] = id;
      continue;
    }
    if (term_ext(t) == UOP_REDUCE && uop_reduce_is_ranged(t)
        && n_reduced <= APPLY_OPT_DAG_SPLIT_MAP_CAP) {
      for (u32 i = 0; i < uop_reduce_n_axes(t); i++) reduced[n_reduced++] = uop_reduce_axis(t, i);
    }
    for (u32 i = uop_src_count(t); i-- > 0;) uop_walk_push(&w, uop_src_at(t, i));
  }
  uop_walk_free(&w);
  ApplyOptDagMap m = {0};
  for (u32 i = 0; i < n_ranges; i++) {
    Term r     = ranges[i];
    u32  dense = 0;
    while (ids[dense] != uop_range_axis_id(r)) {
      dense++;
    }
    if (dense != ids[dense]) {
      apply_opt_dag_map(&m, r, uop_range(dense, uop_range_axis_type(r), uop_range_extent(r)));
    }
  }
  return uop_substitute(root, m.from, m.to, m.n);
}

fn Term uop_dag_apply_kopt(Term root, KOpt opt) {
  switch (opt.op) {
    case KOP_TC:
      return uop_dag_apply_tc(root, opt.arg);
    case KOP_GLOBAL:
      return uop_dag_apply_global(root, opt.axis);
    case KOP_SWAP:
      return uop_dag_apply_swap(root, opt.axis, opt.arg);
    case KOP_UPCAST:
    case KOP_UNROLL:
    case KOP_LOCAL:
      return uop_dag_apply_split(root, opt.op, opt.axis, opt.arg);
    case KOP_GROUP:
    case KOP_GROUPTOP:
      return uop_dag_apply_group_reduce(root, opt.axis, opt.arg);
    default:
      return 0;  // PADTO and NOLOCALS are not supported
  }
}
