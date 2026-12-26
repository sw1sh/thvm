// test_jit_save.c - a capture as a file and back (src/jit/save.c): a loaded one
// computes the same bits on new inputs and keeps its own state, and a file with one
// changed character, or cut short, is refused and takes no capture slot.
#include "../src/thvm.c"
#include "test.h"

#define N 24u

static Term ten(float v) {
  Shape s = {0};
  s.ndim    = 1;
  s.dims[0] = N;
  u32   tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  float data[N];
  for (u32 i = 0; i < N; i++) data[i] = v + 0.37f * (float)i;
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, sizeof data);
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

static u32 buf_of(Term t) {
  return TENS[(u32)term_val(term_resolve(t))].buf_id;
}

static void read_to(Term t, float *out) {
  CPU_BACKEND.buf_read(buf_of(t), out, N * sizeof(float));
}

static int same(Term a, Term b) {
  float x[N], y[N];
  read_to(a, x);
  read_to(b, y);
  return memcmp(x, y, sizeof x) == 0;
}

static void file_write(char const *path, char const *bytes, size_t n) {
  FILE *fp = fopen(path, "wb");
  if (fp == NULL || fwrite(bytes, 1, n, fp) != n || fclose(fp) != 0) thvm_fatal("test_jit_save: cannot write");
}

static char *file_read(char const *path, size_t *n) {
  FILE *fp = fopen(path, "rb");
  if (fp == NULL) thvm_fatal("test_jit_save: cannot read");
  fseek(fp, 0, SEEK_END);
  *n = (size_t)ftell(fp);
  rewind(fp);
  char *bytes = malloc(*n + 1);
  if (bytes == NULL || fread(bytes, 1, *n, fp) != *n) thvm_fatal("test_jit_save: cannot read");
  bytes[*n] = '\0';
  fclose(fp);
  return bytes;
}

// 1 iff the file at path is refused and leaves no slot taken.
static int refused(char const *path) {
  u32  slot = 7;
  Term z    = 0;
  return jit_load(path, NULL, 0, &slot, &z, 1) != NULL && slot == 0;
}

int main(void) {
  thvm_init();
  char path[] = "/tmp/thvm_test_jit_save_XXXXXX";
  int  fd     = mkstemp(path);
  if (fd < 0) thvm_fatal("test_jit_save: no temporary file");
  close(fd);

  TEST_BEGIN("jit-save/a-loaded-capture-computes-the-same");
  Term x = ten(1.0f), w = ten(2.0f);
  u32  slot = jit_capture_begin();
  Term m    = thvm_realize(uop_binary(UOP_MUL, x, w));
  Term y    = thvm_realize(uop_binary(UOP_ADD, uop_binary(UOP_MUL, m, m), w));
  jit_capture_end_with_result(y);
  u32 in = buf_of(x);
  jit_capture_set_inputs(slot, &in, 1);
  CHECK(jit_save(slot, &y, 1, NULL, 0, "", path) == NULL);
  u32  loaded = 0;
  Term z      = 0;
  CHECK(jit_load(path, NULL, 0, &loaded, &z, 1) == NULL);
  CHECK(loaded != 0 && loaded != slot);
  CHECK(jit_capture_op_count(loaded) == 2);
  for (u32 r = 0; r < 3; r++) {
    u32 id = buf_of(ten(-3.0f + (float)r));
    CHECK(jit_replay_with_inputs(slot, &id, 1) == 2);
    CHECK(jit_replay_with_inputs(loaded, &id, 1) == 2);
    CHECK(same(y, z));
  }
  jit_capture_drop(loaded);

  TEST_BEGIN("jit-save/another-number-of-results-is-refused");
  Term two[2];
  CHECK(jit_load(path, NULL, 0, &loaded, two, 2) != NULL && loaded == 0);

  TEST_BEGIN("jit-save/a-changed-character-is-refused");
  size_t n;
  char  *file = file_read(path, &n);
  // The header from its first character to the text's closing quote.
  char  *text = strstr(file + 8, "\"jit\":\"");
  char  *end  = text != NULL ? strchr(text + 7, '"') : NULL;
  CHECK(end != NULL);
  u32 taken = 0;
  for (char *p = file + 8; end != NULL && p <= end; p++) {
    *p ^= 1;
    file_write(path, file, n);
    taken += !refused(path);
    *p ^= 1;
  }
  CHECK_EQ(taken, 0);

  TEST_BEGIN("jit-save/a-cut-file-is-refused");
  // w is the only weight: its 96 bytes end where the padding of the file begins.
  size_t data = 8 + *(u64 *)(void *)file + N * sizeof(float);
  taken = 0;
  for (size_t len = 0; len < data; len += len + 41 < data ? 41 : 1) {
    file_write(path, file, len);
    taken += !refused(path);
  }
  CHECK_EQ(taken, 0);

  TEST_BEGIN("jit-save/the-whole-file-still-loads");
  file_write(path, file, n);
  CHECK(jit_load(path, NULL, 0, &loaded, &z, 1) == NULL && loaded != 0);
  CHECK(jit_replay_with_inputs(slot, &in, 1) == 2);
  CHECK(jit_replay_with_inputs(loaded, &in, 1) == 2);
  CHECK(same(y, z));
  jit_capture_drop(loaded);
  jit_capture_drop(slot);
  free(file);

  TEST_BEGIN("jit-save/a-loaded-capture-has-its-own-state");
  Term s   = ten(0.0f);
  u64  loc = heap_alloc(2);
  slot = jit_capture_begin();
  heap_set(loc + 0, s);
  heap_set(loc + 1, uop_binary(UOP_ADD, s, x));
  thvm_realize(term_new(0, TAG_UOP, UOP_ASSIGN, loc));
  jit_capture_end_with_result(s);
  jit_capture_set_inputs(slot, &in, 1);
  float at_save[N], now[N], xs[N];
  read_to(s, at_save);
  read_to(x, xs);
  CHECK(jit_save(slot, &s, 1, NULL, 0, "", path) == NULL);
  CHECK(jit_load(path, NULL, 0, &loaded, &z, 1) == NULL);
  for (u32 r = 1; r <= 2; r++) {
    CHECK(jit_replay_with_inputs(loaded, &in, 1) != 0);
    read_to(z, now);
    for (u32 i = 0; i < N; i++) {
      float want = at_save[i];
      for (u32 k = 0; k < r; k++) want += xs[i];
      CHECK(now[i] == want);
    }
  }
  read_to(s, now);
  CHECK(memcmp(now, at_save, sizeof now) == 0);
  jit_capture_drop(loaded);
  jit_capture_drop(slot);

  unlink(path);
  TEST_REPORT();
}
