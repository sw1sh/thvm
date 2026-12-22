// src/aot/build.c -- compile one def to a dylib and run it.  The emitted
// program (emit.c) follows the embedded runtime source in one TU (translation
// unit) and is built with the CPU JIT's compiler (cpu_cc) into
// /tmp/aot_<name>_<hash>.dylib, cached by content.  Its run entry takes an
// AotHost (worker.c), so the dylib works on the host's heap and definitions.

#ifndef THVM_AOT_BUILD_INCLUDED
#define THVM_AOT_BUILD_INCLUDED

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <dlfcn.h>  // Windows: dlopen family shimmed in util/portable_win.h
#endif

// src/thvm.c with its own includes inlined (build/thvm_runtime_blob.c, made by
// tools/build/inline_includes.py and tools/build/embed_blob.py).  A precompiled object
// would not do: the helpers the emitted code calls are static inline.
extern const char     thvm_runtime_src[];
extern const uint64_t thvm_runtime_src_len;

// FNV-1a, 64-bit: the content hash in the cache path.
static u64 aot_fnv1a64(const char *s) {
  u64 h = 0xcbf29ce484222325ULL;
  for (; *s; s++) {
    h ^= (u8)*s;
    h *= 0x100000001b3ULL;
  }
  return h;
}

// The dylib's source: runtime, emitted program, run entry.  Caller frees.
fn char *aot_wrap_emit_for_dylib(const char *emit_src,
                                 const char *name) {
  size_t cap = (size_t)thvm_runtime_src_len + strlen(emit_src)
             + strlen(name) * 8 + 8192;
  char *out = (char *)malloc(cap);
  if (!out) return NULL;

  int n = snprintf(out, cap,
    "// auto-wrapped by thvm_aot_compile_to_dylib for \"%s\"\n"
    "//\n"
    "// The runtime (src/thvm.c with its includes inlined) comes first, since its\n"
    "// helpers are static inline.  The host calls aot_program_%s_run.\n"
    "\n"
    "// === BEGIN inlined thvm runtime ===\n",
    name, name);

  if (n < 0 || (size_t)n >= cap) { free(out); return NULL; }
  size_t pos = (size_t)n;

  memcpy(out + pos, thvm_runtime_src, (size_t)thvm_runtime_src_len);
  pos += (size_t)thvm_runtime_src_len;
  const char *runtime_end = "\n// === END inlined thvm runtime ===\n\n";
  size_t runtime_end_len = strlen(runtime_end);
  memcpy(out + pos, runtime_end, runtime_end_len);
  pos += runtime_end_len;
  out[pos] = '\0';

  size_t emit_len = strlen(emit_src);
  if (pos + emit_len + 1 >= cap) {
    cap = pos + emit_len + 4096;
    char *nb = (char *)realloc(out, cap);
    if (!nb) { free(out); return NULL; }
    out = nb;
  }
  memcpy(out + pos, emit_src, emit_len);
  pos += emit_len;
  out[pos] = '\0';

  int m = snprintf(out + pos, cap - pos,
    "\n"
    "u64 aot_program_%s_run(const AotHost *host, u32 n_threads,\n"
    "                       u64 in0, u64 in1, u64 in2, u64 in3) {\n"
    "  AotProgram p;\n"
    "  aot_program_%s_register(&p);\n"
    "  AotTask root = aot_make_task(FN_%s, AOT_RET_ROOT, in0, in1, in2, in3);\n"
    "  return aot_run_hosted(&p, host, root, n_threads);\n"
    "}\n",
    name, name, name);

  if (m < 0 || (size_t)m >= cap - pos) { free(out); return NULL; }
  return out;
}

// The host's -D flags, which the module's own runtime copy must share:
// THVM_TRACE changes the shared TContext, and ATP (theorem prover) globals
// exist only under their defines.  Lists every ATP define the Makefile sets.
fn char const *aot_host_defines(void) {
  return ""
#ifdef THVM_TRACE
    "-DTHVM_TRACE "
#endif
#ifdef ATP_AUTO_PREC
    "-DATP_AUTO_PREC "
#endif
#ifdef ATP_CP_DIAG
    "-DATP_CP_DIAG "
#endif
#ifdef ATP_CP_GROUND_JOIN
    "-DATP_CP_GROUND_JOIN "
#endif
#ifdef ATP_FLATTERM_DIFF
    "-DATP_FLATTERM_DIFF "
#endif
#ifdef ATP_FLATTERM_SELFCHECK
    "-DATP_FLATTERM_SELFCHECK "
#endif
#ifdef ATP_FV_INDEX
    "-DATP_FV_INDEX "
#endif
#ifdef ATP_GOAL_HEURISTIC
    "-DATP_GOAL_HEURISTIC "
#endif
#ifdef ATP_MNF
    "-DATP_MNF "
#endif
#ifdef ATP_MNF_DIAG
    "-DATP_MNF_DIAG "
#endif
#ifdef ATP_ORDERED_REWRITE
    "-DATP_ORDERED_REWRITE "
#endif
#ifdef ATP_ORPHAN_KILL
    "-DATP_ORPHAN_KILL "
#endif
#ifdef ATP_RULE_INDEX
    "-DATP_RULE_INDEX "
#endif
#ifdef ATP_VAR_NORM
    "-DATP_VAR_NORM "
#endif
#ifdef THVM_ATPFT_ALLOC
    "-DTHVM_ATPFT_ALLOC "
#endif
#ifdef THVM_ATPFT_CONVERT
    "-DTHVM_ATPFT_CONVERT "
#endif
#ifdef THVM_ATPFT_CPQ
    "-DTHVM_ATPFT_CPQ "
#endif
#ifdef THVM_ATPFT_LPO
    "-DTHVM_ATPFT_LPO "
#endif
#ifdef THVM_ATPFT_MATCH
    "-DTHVM_ATPFT_MATCH "
#endif
#ifdef THVM_ATPFT_NORM
    "-DTHVM_ATPFT_NORM "
#endif
#ifdef THVM_ATPFT_RI
    "-DTHVM_ATPFT_RI "
#endif
#ifdef THVM_ATPFT_RULES
    "-DTHVM_ATPFT_RULES "
#endif
#ifdef THVM_ATPFT_UNIFY
    "-DTHVM_ATPFT_UNIFY "
#endif
#ifdef THVM_ATP_AC
    "-DTHVM_ATP_AC "
#endif
#ifdef THVM_ATP_GUIDE_CHECK
    "-DTHVM_ATP_GUIDE_CHECK "
#endif
#ifdef THVM_ATP_LPO_ORIENT_CACHE
    "-DTHVM_ATP_LPO_ORIENT_CACHE "
#endif
#ifdef THVM_ATP_TEST_CLOCK
    "-DTHVM_ATP_TEST_CLOCK "
#endif
    "";
}

// Link flags for a standalone executable that includes the runtime source.
fn char const *aot_exe_link_flags(void) {
#ifdef __APPLE__
  return "-framework Accelerate";
#else
  return "-lm";
#endif
}

// The dylib's path (caller frees), or NULL with the compiler's errors on stderr.  A
// file already at the content-hashed path is reused.
fn char *thvm_aot_compile_to_dylib(u32 def_id, const char *name) {
  if (def_id >= DEFS_CAP || name == NULL) return NULL;
  if (DEFS[def_id] == 0) return NULL;

  char *src = thvm_aot_emit_program(def_id, name);
  if (!src) return NULL;

  char *wrapped = aot_wrap_emit_for_dylib(src, name);
  free(src);
  if (!wrapped) return NULL;

  // The host defines change TContext and the ATP globals but not the source
  // text, so they salt the hash: a module built for another layout would
  // corrupt the heap.
  u64 hash = aot_fnv1a64(wrapped) ^ aot_fnv1a64(aot_host_defines());
#ifdef THVM_TRACE
  // "M1" (wire provenance) versions the trace layout; bump it when the
  // THVM_TRACE part of TContext changes.
  hash ^= 0x5452414345ULL ^ 0x4D31ULL;  /* "TRACE" ^ "M1" */
#endif

  char src_path[512], dyl_path[512];
  snprintf(src_path, sizeof src_path,
           "/tmp/aot_%s_%016llx.c", name, (unsigned long long)hash);
  snprintf(dyl_path, sizeof dyl_path,
           "/tmp/aot_%s_%016llx.dylib", name, (unsigned long long)hash);

  struct stat st;
  if (stat(dyl_path, &st) == 0) {
    free(wrapped);
    return strdup(dyl_path);
  }

  int written = cpu_jit_write_file(src_path, wrapped);
  free(wrapped);
  if (!written) {
    return NULL;
  }

  // -DTHVM_HAS_WL_BRIDGE drops prims_core.c's weak no-op
  // thvm_pri_wl_invoke_returning, so the symbol binds at dlopen to the host's
  // (THVMLink.dylib, or a test binary) and a PRI reaches its Wolfram callbacks.
#ifdef __APPLE__
  const char *dylib_flags = "-dynamiclib -framework Accelerate "
                             "-undefined dynamic_lookup";
#else
  const char *dylib_flags = "-shared "
                             "-Wl,--unresolved-symbols=ignore-in-object-files";
#endif

  char tmp_path[640];
  cpu_jit_tmp_path(tmp_path, sizeof tmp_path, dyl_path);
  char cmd[2048];
  snprintf(cmd, sizeof cmd,
    "%s -O2 -fPIC -std=c11 -w "
    "-DACCELERATE_NEW_LAPACK -DTHVM_HAS_WL_BRIDGE %s%s "
    "-o '%s' '%s' 2>&1",
    cpu_cc(), aot_host_defines(), dylib_flags, tmp_path, src_path);

  FILE *p = popen(cmd, "r");
  if (!p) return NULL;
  char line[1024];
  int saw_error = 0;
  while (fgets(line, sizeof line, p) != NULL) {
    if (strstr(line, "error:") != NULL) {
      fprintf(stderr, "thvm_aot_compile_to_dylib: %s: %s", cpu_cc(), line);
      saw_error = 1;
    }
  }
  int rc = pclose(p);
  if (rc != 0 || saw_error) {
    fprintf(stderr,
      "thvm_aot_compile_to_dylib: %s failed (rc=%d) for %s\n",
      cpu_cc(), rc, src_path);
    remove(tmp_path);
    return NULL;
  }
  return cpu_jit_publish(tmp_path, dyl_path) ? strdup(dyl_path) : NULL;
}

// Runs the dylib's program on n_threads workers (serially when n_threads <= 1),
// unused inputs 0; the result Term, or 0 when the dylib does not load.  The
// handle is never closed: dlopen of the same path returns the same one.
fn u64 thvm_aot_load_and_run4_pooled(const char *dylib_path, const char *name,
                                     u32 n_threads,
                                     u64 in0, u64 in1, u64 in2, u64 in3) {
  if (!dylib_path || !name) return 0;

  void *h = dlopen(dylib_path, RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    fprintf(stderr, "thvm_aot_load_and_run: dlopen %s failed: %s\n",
            dylib_path, dlerror());
    return 0;
  }

  char sym[256];
  snprintf(sym, sizeof sym, "aot_program_%s_run", name);
  typedef u64 (*RunFn)(const AotHost *, u32, u64, u64, u64, u64);
  RunFn run = (RunFn)dlsym(h, sym);
  if (!run) {
    fprintf(stderr, "thvm_aot_load_and_run: dlsym %s failed: %s\n",
            sym, dlerror());
    dlclose(h);
    return 0;
  }

  AotHost host = {CURRENT_CTX, heap_end(), thvm_heap_exhaust_jmp};
  return run(&host, n_threads, in0, in1, in2, in3);
}

fn u64 thvm_aot_load_and_run4(const char *dylib_path, const char *name,
                              u64 in0, u64 in1, u64 in2, u64 in3) {
  return thvm_aot_load_and_run4_pooled(dylib_path, name, 1, in0, in1, in2, in3);
}

fn u64 thvm_aot_load_and_run(const char *dylib_path, const char *name,
                             u64 input) {
  return thvm_aot_load_and_run4(dylib_path, name, input, 0, 0, 0);
}

#endif  // THVM_AOT_BUILD_INCLUDED
