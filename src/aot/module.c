// src/aot/module.c -- the runtime part of an ahead-of-time module: term and heap
// accessors and the task runner.  tools/build/inline_includes.py flattens it into the
// library, and build.c compiles it in front of each emitted program.  The heap, the
// definitions and the evaluator stay the host's, reached through AotHost, so a module
// compiles in a fraction of a second and runs on the host's state.

#include "../thvm.h"
#include "task.h"

static AotHost AOT_HOST;

// The accessors below, on the host's heap instead of a TContext, whose layout
// depends on the host's build flags.
#undef  HEAP
#define HEAP                (AOT_HOST.heap)
#undef  HEAP_NEXT
#define HEAP_NEXT           (*AOT_HOST.heap_next)
#define CURRENT_WNF_STATE   (*AOT_HOST.wnf_state())
#undef  WIRE_PROV_BUMP
#define WIRE_PROV_BUMP(loc)                                      \
    do {                                                         \
        if (__builtin_expect(AOT_HOST.trace_write != NULL, 0)) { \
            AOT_HOST.trace_write(loc);                           \
        }                                                        \
    } while (0)

#include "../term/new.c"
#include "../term/tag.c"
#include "../term/ext.c"
#include "../term/val.c"
#include "../heap/read.c"
#include "../heap/set.c"
#include "../term/new_ctr.c"

fn u64 heap_end(void) {
  return AOT_HOST.heap_end;
}

fn Term wnf(Term t) {
  return AOT_HOST.wnf(t);
}

fn Term cnf(Term t) {
  return AOT_HOST.cnf(t);
}

fn void thvm_fatal(const char *msg) {
  AOT_HOST.fatal(msg);
  __builtin_unreachable();
}

#include "halloc.h"
#include "halloc.c"
#include "cont.c"
#include "resolve.c"
#include "worker.c"

fn Term aot_run_hosted(AotProgram *program, const AotHost *host, AotTask root_task,
                       u32 n_threads) {
  AOT_HOST = *host;
  return aot_run_parallel(program, root_task, n_threads);
}
