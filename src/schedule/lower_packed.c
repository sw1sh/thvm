// schedule/lower_packed.c - a graph over packed int4 / uint4 as one over bytes.
//
// No backend loads, stores or holds a 4-bit value.  Before the scheduler reads
// the graph, each packed value becomes an int8 / uint8 one, as tinygrad rewrites
// a dtype its renderer lacks (codegen/decomp/dtype.py:136-206):
//   - a tensor's element i is byte i / 2 of its storage >> 4 * (i % 2), the
//     order of dtype/nibble.c;
//   - an op whose result can leave 4 bits is cut back to them (packed_wrap), so
//     the sum of an i4 7 and 1 is -8 to whatever reads it;
//   - a packed root is computed as its storage, two values to a byte
//     (packed_store).

static u32 packed_lane(u32 dt) {
  return dt == DT_INT4 ? DT_INT8 : DT_UINT8;
}

// v's low 4 bits as a value of the packed dtype dt.
static i32 packed_const(u32 dt, u32 v) {
  i32 low = (i32)(v & 15u);
  return dt == DT_INT4 ? (low ^ 8) - 8 : low;
}

// The same of x, a value in dt's lane.
static Term packed_wrap(Term x, u32 dt) {
  u32 lane = packed_lane(dt);
  x = uop_int_binary(UOP_IAND, x, uop_const(lane, 15));
  if (dt == DT_INT4) {
    x = uop_int_binary(UOP_IXOR, x, uop_const(lane, 8));
    x = uop_binary(UOP_ADD, x, uop_const(lane, (u32)-8));
  }
  return x;
}

// {0, 4}, the shifts of the two values in a byte.
static Tensor packed_shifts(void) {
  return nn_arange(0, 8, 4, DT_UINT8);
}

static Term packed_load(Term t) {
  u32            tid = (u32)term_val(t);
  TenDesc const *td  = &TENS[tid];
  if (!td->view.contiguous || td->view.offset != 0 || td->nviews != 0) {
    thvm_fatal("lower_packed: a packed tensor has no view but its own shape");
  }
  u32   dt    = td->dtype;
  Shape shape = td->view.shape;
  u32   n     = (u32)td->view.numel;
  u32   b     = (u32)dtype_storage_bytes(dt, n);
  Shape flat  = {1, {b}};
  u32   bytes = tensor_view_of(tid, view_create(flat));
  TENS[bytes].dtype = DT_UINT8;

  Tensor x = {term_new(0, TAG_TEN, DT_UINT8, bytes), DT_UINT8, flat};
  u32 one[2] = {b, 1}, two[2] = {b, 2}, both = 2 * b;
  x   = nn_binop(UOP_ISHR, nn_expand(nn_reshape(x, 2, one), 2, two), packed_shifts());
  x   = nn_cast(x, packed_lane(dt));
  x.t = packed_wrap(x.t, dt);
  x   = nn_shrink_to(nn_reshape(x, 1, &both), &n);
  return nn_reshape(x, shape.ndim, shape.dims).t;
}

// The storage of the packed value whose lane graph is v: a u8 vector.
static Term packed_store(Term v, Shape shape, u32 lane) {
  Tensor x = {v, lane, shape};
  u32    n = 1;
  for (u32 i = 0; i < shape.ndim; i++) {
    n *= shape.dims[i];
  }
  u32 two[2] = {n / 2 + n % 2, 2}, pad[2] = {0, n % 2}, axis = 1;
  x = nn_reshape(nn_cast(x, DT_UINT8), 1, &n);
  if (n % 2 != 0) {
    x = nn_move(UOP_PAD, x, 1, pad);
  }
  x = nn_binop(UOP_IAND, nn_reshape(x, 2, two), nn_scalar(x, 15, 0));
  x = nn_binop(UOP_ISHL, x, packed_shifts());
  return nn_reduce(REDUCE_SUM, x, 1, &axis, 0).t;
}

typedef struct {
  UOpMap memo;
  int    pending;   // a packed write, copy or stage the graph still waits for
} PackedCtx;

static int packed_dtype(Term t, u32 *dt) {
  return term_dtype_in(t, 0, dt) && dtype_is_packed(*dt);
}

static Term lower_packed_rec(PackedCtx *c, Term t) {
  t = term_resolve(t);
  u32 dt = 0;
  if (term_tag(t) != TAG_TEN && (term_tag(t) != TAG_UOP || term_ext(t) == UOP_KERNEL)) {
    return t;
  }
  int  packed = packed_dtype(t, &dt);
  Term out    = t;
  if (uop_map_get(&c->memo, t, &out)) {
    return out;
  }
  if (term_tag(t) == TAG_TEN) {
    out = packed ? packed_load(t) : t;
    uop_map_put(&c->memo, t, out);
    return out;
  }

  u32 op = term_ext(t);
  u8  ar = uop_arity((u8)op);
  switch (op) {
    case UOP_CONST: {
      out = packed ? uop_const(packed_lane(dt), (u32)packed_const(dt, (u32)uop_const_payload(t))) : t;
      break;
    }
    case UOP_ASSIGN: case UOP_AFTER: case UOP_COPY: case UOP_BUFFERIZE: {
      c->pending |= packed;
      break;
    }
    default: {
      Term srcs[MAX_UOP_SRC] = {0};
      int  changed = 0;
      for (u8 i = 0; i < ar; i++) {
        Term src = heap_read(term_val(t) + i);
        srcs[i]  = lower_packed_rec(c, src);
        changed |= srcs[i] != term_resolve(src);
      }
      u32 from = 0;
      if (op == UOP_BITCAST && packed_dtype(heap_read(term_val(t)), &from) != packed) {
        thvm_fatal("lower_packed: a BITCAST between a packed dtype and one of whole bytes");
      }
      if (packed && (op == UOP_CAST || op == UOP_BITCAST)) {
        // C leaves a float outside the lane's range undefined, so one goes
        // through int32, whose low bits the lane keeps.
        Term src = srcs[0];
        if (term_dtype_in(src, 0, &from) && dtype_is_float(from)) {
          src = uop_cast(src, DT_INT32);
        }
        out = packed_wrap(uop_cast(src, packed_lane(dt)), dt);
        break;
      }
      out = changed ? uop_graph_rebuild_with_srcs(t, srcs) : t;
      if (packed && (op == UOP_ADD || op == UOP_MUL || op == UOP_NEG || op == UOP_POW
                     || op == UOP_IDIV || op == UOP_ISHL
                     || (op == UOP_REDUCE && uop_reduce_kind(t) != REDUCE_MAX))) {
        out = packed_wrap(out, dt);
      }
    }
  }
  uop_map_put(&c->memo, t, out);
  return out;
}

// `root` with every packed value lowered, a packed root to its storage; root
// itself when the graph holds none, 0 while it waits for a packed write.
static Term lower_packed(Term root) {
  PackedCtx c     = {0};
  u32       dt    = 0;
  Shape     shape = {0};
  int  packed = packed_dtype(root, &dt);
  Term out    = lower_packed_rec(&c, root);
  uop_map_free(&c.memo);
  if (c.pending || (packed && !term_shape_in(root, 0, &shape))) {
    return 0;
  }
  return packed ? packed_store(out, shape, packed_lane(dt)) : out;
}
