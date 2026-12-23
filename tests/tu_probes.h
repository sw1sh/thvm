// tu_probes.h - test-only accessors over the runtime's internals.
//
// Every test #includes the single-TU runtime, so these read its file-scope
// tables directly; they live here, not in src/, because only tests ask.
// Include after "../src/thvm.c".

#ifndef THVM_TU_PROBES_H
#define THVM_TU_PROBES_H

// --- hand-built kernels ---------------------------------------------------
// The kernel REDUCE over the ranges `axes` that `src` reads.
static Term kernel_reduce_multi(u32 kind, u32 n, u32 const *axes, Term src) {
  Term ranges[MAX_DIM];
  for (u32 i = 0; i < n; i++) {
    ranges[i] = ru_find_axis_range(src, axes[i]);
    if (ranges[i] == 0) thvm_fatal("kernel_reduce: src does not read the axis");
  }
  return uop_reduce_ranges(kind, n, ranges, src);
}

static Term kernel_reduce(u32 kind, u32 axis, Term src) {
  return kernel_reduce_multi(kind, 1, &axis, src);
}

// --- bufferize_classify: per-node classification -------------------------
static u8 bufferize_is_realized(Term uop_term) {
  if (term_tag(uop_term) != TAG_UOP) return 0;
  if (term_ext(uop_term) == UOP_KERNEL) return 1;   // already realized
  u32 idx = bufferize_info_find(term_val(uop_term));
  if (idx == 0xFFFFFFFFu) return 0;
  return BUFFERIZE_NODES[idx].realized;
}

static u32 bufferize_consumer_count(Term uop_term) {
  if (term_tag(uop_term) != TAG_UOP) return 0;
  u32 idx = bufferize_info_find(term_val(uop_term));
  if (idx == 0xFFFFFFFFu) return 0;
  return BUFFERIZE_NODES[idx].consumer_count;
}

static u32 bufferize_reasons(Term uop_term) {
  if (term_tag(uop_term) != TAG_UOP) {
    return 0;
  }
  u32 idx = bufferize_info_find(term_val(uop_term));
  if (idx == 0xFFFFFFFFu) {
    return 0;
  }
  return BUFFERIZE_NODES[idx].reasons;
}

// --- rangeify_unified: the last unified pass ------------------------------
static u32 rangeify_unified_last_nodes_walked(void) { return RU_LAST_NODES_WALKED; }
static u32 rangeify_unified_range_idx_counter(void) { return RU_RANGE_IDX_COUNTER; }

static int rangeify_unified_has_ranges_at(u32 node_idx) {
  if (node_idx >= BUFFERIZE_NODES_LEN) return 0;
  return RU_RANGE_MAP[node_idx].has_ranges ? 1 : 0;
}

static u32 rangeify_unified_out_ndim_at(u32 node_idx) {
  return node_idx < BUFFERIZE_NODES_LEN ? RU_RANGE_MAP[node_idx].out_ndim : 0;
}

static Term rangeify_unified_out_rng_at(u32 node_idx, u32 axis) {
  return node_idx < BUFFERIZE_NODES_LEN && axis < RU_MAX_AXES ? RU_RANGE_MAP[node_idx].out_rngs[axis] : 0;
}

static int rangeify_unified_realized_full_at(u32 node_idx) {
  return node_idx < BUFFERIZE_NODES_LEN && RU_REALIZE_MAP[node_idx].realized_full;
}

static int rangeify_unified_is_realized(u32 node_idx) {
  return node_idx < BUFFERIZE_NODES_LEN
      && (RU_REALIZE_MAP[node_idx].realized_full || RU_REALIZE_MAP[node_idx].realized_partial);
}

static u32 rangeify_unified_reduce_n_ranges_at(u32 node_idx) {
  if (node_idx >= BUFFERIZE_NODES_LEN) return 0;
  Term rngs[MAX_DIM];
  return ru_reduce_ranges(node_idx, rngs);
}

static Term rangeify_unified_reduce_range_at(u32 node_idx, u32 i) {
  Term rngs[MAX_DIM];
  return i < rangeify_unified_reduce_n_ranges_at(node_idx) && ru_reduce_ranges(node_idx, rngs) ? rngs[i] : 0;
}

static Term rangeify_unified_subst_at(u32 node_idx) {
  if (node_idx >= BUFFERIZE_NODES_LEN) return 0;
  return RU_SUBST[node_idx];
}

// Bit i: axis i is closed in the node's BUFFERIZE.
static u32 rangeify_unified_axes_mask_at(u32 node_idx) {
  if (node_idx >= RU_MAX_NODES) return 0;
  return RU_REALIZE_MAP[node_idx].axes_mask;
}

static u32 rangeify_unified_last_bufferizes_emitted(void) {
  return RU_LAST_BUFFERIZES_EMITTED;
}

// --- materialize: a view op as its alias TenDesc --------------------------
// For a view-only movement op, the alias TenDesc as a TAG_TEN; anything
// else (PAD, elementwise, reduce, kernel) through thvm_materialize.
static Term materialize_uop_in_env(Term t, u32 env_id) {
  (void)env_id;
  if (term_tag(t) == TAG_UOP) {
    u8 op = term_ext(t);
    if (op_is_view_movement(op)) {
      u32 alias_tid = view_resolve(t);
      if (alias_tid != 0) {
        return term_new(0, TAG_TEN, TENS[alias_tid].dtype, alias_tid);
      }
    }
  }
  return thvm_materialize(t);
}

// --- extern_pin: every pinned term ----------------------------------------
static void extern_pinned_for_each(void (*cb)(Term)) {
  if (cb == NULL) return;
  for (u32 i = 0; i < EXTERN_PINNED_TERMS_LEN; i++) {
    if (EXTERN_PINNED_TERMS[i] != 0) cb(EXTERN_PINNED_TERMS[i]);
  }
}

// --- term constructors only tests build -----------------------------------
static Term term_new_any(void) {
  return term_new(0, TAG_ANY, 0, 0);
}

static Term term_new_inc(Term body) {
  u64 loc = heap_alloc(1);
  heap_set(loc, body);
  return term_new(0, TAG_INC, 0, loc);
}

static Term term_new_ann(Term val, Term typ) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, val);
  heap_set(loc + 1, typ);
  return term_new(0, TAG_ANN, 0, loc);
}

#endif
