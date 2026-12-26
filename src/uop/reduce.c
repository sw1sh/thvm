// Heap layout: [src, NUM(kind), NUM(n_axes), NUM(axis_0), ...].  One REDUCE
// takes every axis, as tinygrad's Ops.REDUCE takes all its ranges as srcs:
// chained single-axis REDUCEs would each become a kernel of their own.
// Rangeify turns this tensor form into the kernel form (uop_reduce_ranges),
// whose cells from 3 on hold the ranges and not the axis numbers.
//
// A REDUCE of a same-kind REDUCE stays two nodes, as in tinygrad: the inner one
// may have other readers, and its gradient sums theirs at its own shape.  The
// outer holds spare axis cells for uop_reduce_fuse; bits 8 and up of its n_axes
// cell then count the axis cells it holds.

static Term uop_reduce_n_cell(u32 n_axes, u32 held) {
  return term_new(0, TAG_NUM, DT_INT32, held > n_axes ? n_axes | held << 8 : n_axes);
}

static u32 uop_reduce_n_held(Term red) {
  u32 n    = (u32)term_val(heap_read(term_val(red) + 2));
  u32 held = n >> 8;
  return held != 0 ? held : n;
}

fn Term uop_reduce_multi(u32 kind, u32 n_axes, u32 const *axes, Term src) {
  if (n_axes > MAX_DIM) n_axes = MAX_DIM;
  u32 args[2 + MAX_DIM];
  args[0] = kind;
  args[1] = n_axes;
  for (u32 i = 0; i < n_axes; i++) args[2 + i] = axes[i];
  u64 key = uop_mov_hash(UOP_REDUCE, src, args, 2 + n_axes);
  Term hit = uop_mov_lookup(key);
  if (hit != 0) return hit;
  u32  held  = n_axes;
  Term inner = term_resolve(src);
  if (uop_reduce_is_tensor_of(inner, kind)) {
    held += uop_reduce_n_held(inner);
    if (held > MAX_DIM) held = n_axes;
  }
  u64 loc = heap_alloc(3 + held);
  heap_set(loc + 0, src);
  heap_set(loc + 1, term_new(0, TAG_NUM, DT_INT32, kind));
  heap_set(loc + 2, uop_reduce_n_cell(n_axes, held));
  for (u32 i = 0; i < held; i++) {
    heap_set(loc + 3 + i, term_new(0, TAG_NUM, DT_INT32, i < n_axes ? axes[i] : 0));
  }
  Term t = term_new(0, TAG_UOP, UOP_REDUCE, loc);
  uop_mov_insert(key, t);
  return t;
}

// Makes red, a REDUCE of a same-kind REDUCE, one REDUCE of the inner one's
// source, in place.  The outer axes number the inner output, so each moves past
// the inner axes at or below it ((x@w).sum(): K=1 of [M,K,N], then (0,1) of [M,N]
// = body (0,2)).
fn void uop_reduce_fuse(Term red) {
  u64  loc     = term_val(red);
  Term src     = term_resolve(uop_reduce_src(red));
  u32  n       = uop_reduce_n_axes(red);
  u32  inner_n = uop_reduce_n_axes(src);
  u32  held    = uop_reduce_n_held(red);
  if (inner_n + n > held) {
    thvm_fatal("uop_reduce_fuse: the REDUCE holds no cells for the inner axes");
  }
  u32 inner[MAX_DIM];
  for (u32 i = 0; i < inner_n; i++) {
    u32 v = uop_reduce_axis(src, i);
    u32 j = i;
    while (j > 0 && inner[j - 1] > v) {
      inner[j] = inner[j - 1];
      j--;
    }
    inner[j] = v;
  }
  u32 outer[MAX_DIM];
  for (u32 i = 0; i < n; i++) {
    outer[i] = uop_reduce_axis(red, i);
    for (u32 j = 0; j < inner_n && inner[j] <= outer[i]; j++) {
      outer[i]++;
    }
  }
  heap_set(loc + 0, uop_reduce_src(src));
  heap_set(loc + 2, uop_reduce_n_cell(inner_n + n, held));
  for (u32 i = 0; i < inner_n + n; i++) {
    u32 axis = i < inner_n ? inner[i] : outer[i - inner_n];
    heap_set(loc + 3 + i, term_new(0, TAG_NUM, DT_INT32, axis));
  }
}

// The kernel form: [src, NUM(kind), NUM(n), range_0, ...], tinygrad's REDUCE
// with its ranges in src[1:] (schedule/indexing.py:107-113).  A slot is a RANGE,
// or what an opt put in its place: a split's outer*k + inner, an OPT(RANGE).
fn Term uop_reduce_ranges(u32 kind, u32 n, Term const *ranges, Term src) {
  if (n == 0 || n > MAX_DIM) {
    thvm_fatal("uop_reduce_ranges: a kernel REDUCE has 1 to MAX_DIM ranges");
  }
  u32 args[4 + 2 * MAX_DIM];
  args[0] = (u32)src;
  args[1] = (u32)(src >> 32);
  args[2] = kind;
  args[3] = n;
  for (u32 i = 0; i < n; i++) {
    args[4 + 2 * i + 0] = (u32)ranges[i];
    args[4 + 2 * i + 1] = (u32)(ranges[i] >> 32);
  }
  u64  key = uop_mov_hash(UOP_REDUCE, 0, args, 4 + 2 * n);
  Term hit = uop_mov_lookup(key);
  if (hit != 0) return hit;
  u64 loc = heap_alloc(3 + n);
  heap_set(loc + 0, src);
  heap_set(loc + 1, term_new(0, TAG_NUM, DT_INT32, kind));
  heap_set(loc + 2, term_new(0, TAG_NUM, DT_INT32, n));
  for (u32 i = 0; i < n; i++) {
    heap_set(loc + 3 + i, ranges[i]);
  }
  Term t = term_new(0, TAG_UOP, UOP_REDUCE, loc);
  uop_mov_insert(key, t);
  return t;
}

fn Term uop_reduce(u32 kind, u32 axis, Term src) {
  return uop_reduce_multi(kind, 1, &axis, src);
}

// x ** n (n >= 1) by squaring, as MULs: a PROD over n copies of x, which
// tinygrad's reduce_unparented writes ret ** extent (codegen/simplify.py:89-90).
fn Term uop_reduce_pow(Term x, u64 n) {
  Term acc = 0;
  for (Term p = x;; p = uop_binary(UOP_MUL, p, p)) {
    if (n & 1) {
      acc = acc ? uop_binary(UOP_MUL, acc, p) : p;
    }
    n >>= 1;
    if (n == 0) {
      return acc;
    }
  }
}

fn u32 uop_reduce_kind(Term red) {
  return (u32)term_val(heap_read(term_val(red) + 1));
}
fn u32 uop_reduce_n_axes(Term red) {
  return (u32)term_val(heap_read(term_val(red) + 2)) & 0xFFu;
}
fn Term uop_reduce_slot(Term red, u32 i) {
  return heap_read(term_val(red) + 3 + i);
}
fn int uop_reduce_is_ranged(Term red) {
  return term_tag(uop_reduce_slot(red, 0)) == TAG_UOP;
}
// 1 iff t is a REDUCE of `kind` in the tensor form.
fn int uop_reduce_is_tensor_of(Term t, u32 kind) {
  return term_tag(t) == TAG_UOP && term_ext(t) == UOP_REDUCE
      && !uop_reduce_is_ranged(t) && uop_reduce_kind(t) == kind;
}
// The RANGE slot i loops: of a split's outer*k + inner, the outer one.
fn Term uop_reduce_range(Term red, u32 i) {
  Term t = uop_reduce_slot(red, i);
  while (term_tag(t) == TAG_UOP && uop_arity((u8)term_ext(t)) > 0) {
    t = heap_read(term_val(t));
  }
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_RANGE) {
    thvm_fatal("uop_reduce_range: a kernel REDUCE without its RANGE");
  }
  return t;
}
// The shape position of the tensor form, the RANGE's axis id of the kernel form.
fn u32 uop_reduce_axis(Term red, u32 i) {
  Term slot = uop_reduce_slot(red, i);
  return term_tag(slot) == TAG_NUM ? (u32)term_val(slot) : uop_range_axis_id(uop_reduce_range(red, i));
}
fn Term uop_reduce_src(Term red) {
  return heap_read(term_val(red) + 0);
}
