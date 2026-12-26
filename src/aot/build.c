// src/aot/build.c -- compile one def to a dylib and run it.  The emitted
// program (emit.c) follows the module runtime (module.c) in one TU (translation
// unit) and is built with the CPU JIT's compiler (cpu_cc) into
// /tmp/aot_<name>_<hash>.dylib, cached by content.  Its run entry takes an
// AotHost (task.h): the host's heap and evaluator.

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

// src/aot/module.c with its includes inlined (build/aot_module_blob.c, made by
// tools/build/inline_includes.py and tools/build/embed_blob.py).
extern const char thvm_aot_module_src[];

// FNV-1a, 64-bit: the content hash in the cache path.
static u64 aot_fnv1a64(const char *s) {
  u64 h = 0xcbf29ce484222325ULL;
  for (; *s; s++) {
    h ^= (u8)*s;
    h *= 0x100000001b3ULL;
  }
  return h;
}

static const char AOT_RUN_ENTRY[] =
  "\n__attribute__((visibility(\"default\")))\n"
  "u64 aot_program_%s_run(const AotHost *host, u32 n_threads,\n"
  "                       u64 in0, u64 in1, u64 in2, u64 in3) {\n"
  "  AotProgram p;\n"
  "  aot_program_%s_register(&p);\n"
  "  AotTask root = aot_make_task(FN_%s, AOT_RET_ROOT, in0, in1, in2, in3);\n"
  "  return aot_run_hosted(&p, host, root, n_threads);\n"
  "}\n";

// The dylib's source: module runtime, emitted program, run entry.  Caller frees.
fn char *aot_module_source(const char *emit_src, const char *name) {
  size_t cap = strlen(thvm_aot_module_src) + strlen(emit_src)
             + 3 * strlen(name) + sizeof AOT_RUN_ENTRY + 2;
  char *out = (char *)malloc(cap);
  if (out == NULL) return NULL;
  int n = snprintf(out, cap, "%s\n%s", thvm_aot_module_src, emit_src);
  snprintf(out + n, cap - (size_t)n, AOT_RUN_ENTRY, name, name, name);
  return out;
}

// The dylib's path (caller frees), or NULL with the compiler's errors on stderr.  A
// file already at the content-hashed path is reused.
fn char *thvm_aot_compile_to_dylib(u32 def_id, const char *name) {
  if (def_id >= DEFS_CAP || name == NULL) return NULL;
  if (DEFS[def_id] == 0) return NULL;

  char *src = thvm_aot_emit_program(def_id, name);
  if (!src) return NULL;

  char *module = aot_module_source(src, name);
  free(src);
  if (!module) return NULL;
  u64 hash = aot_fnv1a64(module);

  char src_path[512], dyl_path[512];
  snprintf(src_path, sizeof src_path,
           "/tmp/aot_%s_%016llx.c", name, (unsigned long long)hash);
  snprintf(dyl_path, sizeof dyl_path,
           "/tmp/aot_%s_%016llx.dylib", name, (unsigned long long)hash);

  struct stat st;
  if (stat(dyl_path, &st) == 0) {
    free(module);
    return strdup(dyl_path);
  }

  int written = cpu_jit_write_file(src_path, module);
  free(module);
  if (!written) {
    return NULL;
  }

  char tmp_path[640];
  cpu_jit_tmp_path(tmp_path, sizeof tmp_path, dyl_path);
  char cmd[2048];
  // Hidden symbols: an exported one could bind to the host's of the same name.
  snprintf(cmd, sizeof cmd,
    "%s -O2 -shared -fPIC -fvisibility=hidden -std=c11 -w -pthread -o '%s' '%s' 2>&1",
    cpu_cc(), tmp_path, src_path);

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

static WnfThreadState **aot_wnf_state(void) {
  return &CURRENT_WNF_STATE;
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

  AotHost host = {
    .heap      = HEAP,
    .heap_next = &HEAP_NEXT,
    .heap_end  = heap_end(),
    .wnf       = wnf,
    .cnf       = cnf,
    .fatal     = thvm_fatal,
    .wnf_state = aot_wnf_state,
  };
#ifdef THVM_TRACE
  host.trace_write = MULTI_TRACE_ON ? multi_wire_prov_bump_body : NULL;
#endif
  // A worker thread cannot jump to this frame, so a fatal error returns to the
  // caller from a serial run alone.
  jmp_buf *exhaust_jmp = thvm_heap_exhaust_jmp;
  if (n_threads > 1) {
    thvm_heap_exhaust_jmp = NULL;
  }
  u64 result = run(&host, n_threads, in0, in1, in2, in3);
  thvm_heap_exhaust_jmp = exhaust_jmp;
  return result;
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
