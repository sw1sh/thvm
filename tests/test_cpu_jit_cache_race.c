// test_cpu_jit_cache_race.c - processes that share the CPU JIT's dylibs on disk.
//
// CR_PROCS processes meet at a barrier and realize the same new kernel, so all
// of them miss the cache at once and build the same files.  Every one must run
// the compiled kernel (KDISPATCH_JIT, not the UOp walker a failed load falls
// back to) with the right values, in each of CR_ROUNDS rounds.  Two phases: the
// batched precompile's combined dylib, and the per-kernel dylib of a dispatch.
//
// Then a dylib that does not load, as an interrupted build leaves behind, is
// rebuilt instead of sending its kernel to the walker for good.
#include "../src/thvm.c"
#include "test.h"
#include <sched.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>

#define CR_N      64
#define CR_PROCS  8
#define CR_ROUNDS 8

static u32 CR_SEED;

// One counter per round, shared by the children.
static _Atomic u32 *CR_ARRIVED;

static void cr_barrier(u32 round) {
  atomic_fetch_add(&CR_ARRIVED[round], 1);
  while (atomic_load(&CR_ARRIVED[round]) < CR_PROCS) {
    sched_yield();
  }
}

static Term cr_leaf(f32 const *data) {
  Shape s   = {0};
  s.ndim    = 1;
  s.dims[0] = CR_N;
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  CPU_BACKEND.buf_write(TENS[tid].buf_id, data, CR_N * sizeof(f32));
  return term_new(0, TAG_TEN, DT_FP32, tid);
}

// Realize a * b + salt; the kid of the kernel that wrote it (0 when none did).
static u32 cr_realize(f32 salt) {
  f32 a[CR_N], b[CR_N];
  for (u32 i = 0; i < CR_N; i++) {
    a[i] = (f32)i;
    b[i] = 3.0f;
  }
  u32 bits;
  memcpy(&bits, &salt, sizeof bits);
  u32 const one[1] = { 1 };
  u32 const n[1]   = { CR_N };
  Term c    = uop_expand(uop_reshape(uop_const(DT_FP32, bits), 1, one), 1, n);
  Term expr = uop_binary(UOP_ADD, uop_binary(UOP_MUL, cr_leaf(a), cr_leaf(b)), c);
  u32  lo   = KERNELS_NEXT;
  Term done = term_resolve(thvm_realize(expr));
  if (term_tag(done) != TAG_TEN) {
    CHECK(!"realize returned no tensor");
    return 0;
  }
  u32 tid = (u32)term_val(done);
  f32 got[CR_N];
  TENS[tid].backend->buf_read(TENS[tid].buf_id, got, sizeof got);
  int exact = 1;
  for (u32 i = 0; i < CR_N; i++) {
    if (got[i] != 3.0f * (f32)i + salt) {
      exact = 0;
    }
  }
  CHECK(exact);
  for (u32 k = lo; k < KERNELS_NEXT; k++) {
    if (KERNELS[k].output_tid == tid) {
      return k;
    }
  }
  return 0;
}

static u64 cr_key(u32 kid) {
  char *src = cpu_jit_render_canon(&KERNELS[kid]);
  u64   key = src != NULL ? cpu_src_hash(src) : 0;
  free(src);
  return key;
}

static f32 cr_salt(u32 phase, u32 round) {
  return (f32)(1u + (CR_SEED + phase * CR_ROUNDS + round) % 8000003u);
}

// Removes the dylib this process loaded the kernel from, and its source:
// /tmp/thvm_jit_<hash>_<opt>.dylib is built from /tmp/thvm_jit_<hash>.c.
static void cr_forget(u32 kid) {
  char path[256];
  if (!cpu_jit_kernel_dylib_path(&KERNELS[kid], path, sizeof path)) {
    return;
  }
  unlink(path);
  char *opt = strstr(path, "_O");
  if (opt != NULL) {
    strcpy(opt, ".c");
    unlink(path);
  }
}

static void cr_race(u32 phase) {
  for (u32 r = 0; r < CR_ROUNDS; r++) {
    cr_barrier(r);
    u32 kid = cr_realize(cr_salt(phase, r));
    CHECK(kid != 0);
    CHECK_EQ(cg_kernel_dispatch_kind(kid), KDISPATCH_JIT);
  }
}

// The kernels of a finished race, loaded from disk and then removed.
static void cr_clean(u32 phase) {
  for (u32 r = 0; r < CR_ROUNDS; r++) {
    u32 kid = cr_realize(cr_salt(phase, r));
    CHECK_EQ(cg_kernel_dispatch_kind(kid), KDISPATCH_JIT);
    cr_forget(kid);
  }
}

static void cr_plant(u32 phase) {
  u32  kid = cr_realize(cr_salt(phase, 0));
  char path[256];
  CHECK(cpu_jit_kernel_dylib_path(&KERNELS[kid], path, sizeof path));
  CHECK(strstr(path, "thvm_jit_") != NULL);
  unlink(path);
  FILE *f = fopen(path, "w");
  CHECK(f != NULL);
  if (f != NULL) {
    fputs("not a library", f);
    fclose(f);
  }
}

static void cr_rebuild(u32 phase) {
  u32 kid = cr_realize(cr_salt(phase, 0));
  CHECK_EQ(cg_kernel_dispatch_kind(kid), KDISPATCH_JIT);
  CHECK(cr_key(kid) != 0);
  cr_forget(kid);
}

static pid_t cr_spawn(char const *parallel, u32 phase, void (*body)(u32)) {
  fflush(NULL);
  pid_t pid = fork();
  if (pid == 0) {
    alarm(120);  // a dead sibling never reaches the barrier
    setenv("THVM_CPU_JIT_WARMUP", "0", 1);
    setenv("THVM_CPU_JIT_PARALLEL", parallel, 1);
    test_failures = 0;
    test_total    = 0;
    thvm_init();
    body(phase);
    thvm_free();
    fflush(NULL);
    _exit(test_failures == 0 ? 0 : 1);
  }
  return pid;
}

static void cr_wait(pid_t pid) {
  int status = 0;
  CHECK(pid > 0 && waitpid(pid, &status, 0) == pid);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

static void cr_phase(char const *name, char const *parallel, u32 phase) {
  TEST_BEGIN(name);
  for (u32 r = 0; r < CR_ROUNDS; r++) {
    atomic_store(&CR_ARRIVED[r], 0);
  }
  pid_t pid[CR_PROCS];
  for (u32 i = 0; i < CR_PROCS; i++) {
    pid[i] = cr_spawn(parallel, phase, cr_race);
  }
  for (u32 i = 0; i < CR_PROCS; i++) {
    cr_wait(pid[i]);
  }
  cr_wait(cr_spawn(parallel, phase, cr_clean));
}

int main(void) {
  CR_SEED    = (u32)getpid() * 2654435761u ^ (u32)time(NULL);
  CR_ARRIVED = mmap(NULL, CR_ROUNDS * sizeof *CR_ARRIVED, PROT_READ | PROT_WRITE,
                    MAP_SHARED | MAP_ANON, -1, 0);

  cr_phase("cpu-jit-cache-race/combined",   "1", 0);
  cr_phase("cpu-jit-cache-race/per-kernel", "0", 1);

  TEST_BEGIN("cpu-jit-cache-race/unloadable-combined");
  cr_wait(cr_spawn("1", 2, cr_plant));
  cr_wait(cr_spawn("1", 2, cr_rebuild));
  TEST_BEGIN("cpu-jit-cache-race/unloadable-per-kernel");
  cr_wait(cr_spawn("0", 3, cr_plant));
  cr_wait(cr_spawn("0", 3, cr_rebuild));

  TEST_REPORT();
}
