// ASSIGN into a view of a buffer writes exactly the view's elements, as
// tinygrad's STORE through a view does (tensor.py assign at 365f87a8a):
// a column, a block, a transpose and a flip are not one contiguous run of
// the buffer, so each element lands where the view's strides put it and
// every other element keeps its value.  A row, one run at an offset, and a
// dst of another dtype (the values stored at dst's dtype) write the same way.
#include "../src/thvm.c"
#include "test.h"

static Term mk_assign(Term dst, Term src) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, dst);
  heap_set(loc + 1, src);
  return term_new(0, TAG_UOP, UOP_ASSIGN, loc);
}

static u32 mk_tensor(u32 rows, u32 cols, u32 dtype, void const *data) {
  Shape s = {0};
  s.ndim    = 2;
  s.dims[0] = rows;
  s.dims[1] = cols;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, dtype);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, dtype_storage_bytes(dtype, rows * cols));
  return tid;
}

static Term ten(u32 tid) {
  return term_new(0, TAG_TEN, TENS[tid].dtype, tid);
}

// m = 0, 1, ..., 11 as a 3 x 4 matrix.
static u32 mk_iota(void) {
  float v[12];
  for (u32 k = 0; k < 12; k++) {
    v[k] = (float)k;
  }
  return mk_tensor(3, 4, DT_FP32, v);
}

static void read_f32(u32 tid, float *out, u32 n) {
  CPU_BACKEND.buf_read(TENS[tid].buf_id, out, (u64)n * 4);
}

// want[k] == got[k] for all 12 elements, printed on a mismatch.
static int same12(float const *want, float const *got) {
  int ok = 1;
  for (u32 k = 0; k < 12; k++) {
    if (want[k] != got[k]) {
      ok = 0;
    }
  }
  if (!ok) {
    for (u32 k = 0; k < 12; k++) {
      fprintf(stderr, "    [%u] want %g got %g\n", k, want[k], got[k]);
    }
  }
  return ok;
}

int main(void) {
  thvm_init();
  float got[12], want[12];

  TEST_BEGIN("assign-view/column");
  {
    u32   m        = mk_iota();
    float col[3]   = {-1, -2, -3};
    u32   src      = mk_tensor(3, 1, DT_FP32, col);
    u32   be[4]    = {0, 3, 1, 2};
    thvm_realize(mk_assign(uop_shrink(ten(m), 2, be), ten(src)));
    read_f32(m, got, 12);
    for (u32 k = 0; k < 12; k++) {
      want[k] = (float)k;
    }
    want[1] = -1; want[5] = -2; want[9] = -3;
    CHECK(same12(want, got));
  }

  TEST_BEGIN("assign-view/block");
  {
    u32   m        = mk_iota();
    float blk[4]   = {-1, -2, -3, -4};
    u32   src      = mk_tensor(2, 2, DT_FP32, blk);
    u32   be[4]    = {1, 3, 1, 3};
    thvm_realize(mk_assign(uop_shrink(ten(m), 2, be), ten(src)));
    read_f32(m, got, 12);
    for (u32 k = 0; k < 12; k++) {
      want[k] = (float)k;
    }
    want[5] = -1; want[6] = -2; want[9] = -3; want[10] = -4;
    CHECK(same12(want, got));
  }

  TEST_BEGIN("assign-view/transpose");
  {
    u32   m        = mk_iota();
    float t[12];
    for (u32 k = 0; k < 12; k++) {
      t[k] = 100.0f + (float)k;
    }
    u32   src      = mk_tensor(4, 3, DT_FP32, t);
    u32   perm[2]  = {1, 0};
    thvm_realize(mk_assign(uop_permute(ten(m), 2, perm), ten(src)));
    read_f32(m, got, 12);
    // dst[i][j] = m[j][i] takes src[i][j].
    for (u32 i = 0; i < 4; i++) {
      for (u32 j = 0; j < 3; j++) {
        want[j * 4 + i] = 100.0f + (float)(i * 3 + j);
      }
    }
    CHECK(same12(want, got));
  }

  TEST_BEGIN("assign-view/flipped-row");
  {
    u32   m        = mk_iota();
    float row[4]   = {10, 20, 30, 40};
    u32   src      = mk_tensor(1, 4, DT_FP32, row);
    u32   be[4]    = {1, 2, 0, 4};
    thvm_realize(mk_assign(uop_flip(uop_shrink(ten(m), 2, be), 2u), ten(src)));
    read_f32(m, got, 12);
    for (u32 k = 0; k < 12; k++) {
      want[k] = (float)k;
    }
    want[4] = 40; want[5] = 30; want[6] = 20; want[7] = 10;
    CHECK(same12(want, got));
  }

  TEST_BEGIN("assign-view/row-at-an-offset");
  {
    u32   m        = mk_iota();
    float row[4]   = {-5, -6, -7, -8};
    u32   src      = mk_tensor(1, 4, DT_FP32, row);
    u32   be[4]    = {2, 3, 0, 4};
    thvm_realize(mk_assign(uop_shrink(ten(m), 2, be), ten(src)));
    read_f32(m, got, 12);
    for (u32 k = 0; k < 12; k++) {
      want[k] = (float)k;
    }
    want[8] = -5; want[9] = -6; want[10] = -7; want[11] = -8;
    CHECK(same12(want, got));
  }

  TEST_BEGIN("assign-view/column-of-another-dtype");
  {
    i32   zero[12] = {0};
    u32   m        = mk_tensor(3, 4, DT_INT32, zero);
    float col[3]   = {1.5f, 2.5f, -3.5f};
    u32   src      = mk_tensor(3, 1, DT_FP32, col);
    u32   be[4]    = {0, 3, 2, 3};
    thvm_realize(mk_assign(uop_shrink(ten(m), 2, be), ten(src)));
    i32 o[12];
    CPU_BACKEND.buf_read(TENS[m].buf_id, o, sizeof o);
    for (u32 k = 0; k < 12; k++) {
      i32 w = (k == 2) ? 1 : (k == 6) ? 2 : (k == 10) ? -3 : 0;
      CHECK(o[k] == w);
    }
  }

  TEST_REPORT();
}
