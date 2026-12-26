// thvm.c - single-translation-unit hub.
//
// Each .c contributes one function (or a tiny family of helpers).
// Include order is the dependency order: term -> dtype -> heap ->
// view -> backend -> tensor -> uop -> schedule -> interact -> wnf.
// Interactions depend on the schedule pipeline (uop_kernel reaches
// into KERNELS), and wnf drives the interactions.

#include "thvm.h"

// === util/ ===
// Shared concurrency primitives.  Foundation for the parallel WNF /
// CNF redex bag (docs/core/normal_form.md).
// Pulled in early because the data structures are pure (no thvm
// runtime dependency) and downstream code may build per-context
// scheduler state on top.
#include "util/atomics.h"
#include "util/wsq.c"

// === Multi-context storage ===
//
// Slot 0 holds the default singleton runtime so legacy code (which
// doesn't mention TContext at all) keeps using a stable home.  The
// static storage is BSS so its ~few KB inline arrays cost nothing
// until first write (zero-fill on demand).  CURRENT_CTX always
// points at one of the slots; macros from thvm.h (HEAP, BOOK_HEAP,
// DEFS, ...) dereference through it.

static TContext DEFAULT_CTX_STORAGE;
TContext *CONTEXTS[CONTEXTS_CAP] = {&DEFAULT_CTX_STORAGE};
TContext *CURRENT_CTX            = &DEFAULT_CTX_STORAGE;

// One-time scalar init for slot 0.  thvm_init runs the rest (calloc
// of the heap-allocated arrays + backend setup).  Called via
// init_default_ctx_scalars from thvm_init.
static void init_default_ctx_scalars(TContext *ctx) {
    ctx->heap_next        = 0;
    ctx->wnf_state.s_pos  = 0;
    ctx->wnf_last_stack_len = 0;
    ctx->itrs             = 0;
    ctx->tens_next        = 1;   // 0 reserved
    ctx->kernels_next     = 1;   // 0 reserved
    ctx->book_next        = 1;   // 0 reserved
    ctx->alo_states_next  = 1;   // 0 reserved
    ctx->cpu_bufs_next    = 1;   // 0 reserved
    ctx->cpu_freelist_len = 0;
}

// Thread-local pointer that the WNF_STACK / WNF_S_POS macros
// dereference.  Default per thread is NULL; thvm_init binds it to the
// main thread's CURRENT_CTX->wnf_state.  Worker threads spawned by the
// parallel pool re-bind it to their own WnfThreadState before draining.
_Thread_local WnfThreadState *CURRENT_WNF_STATE = NULL;

// Single point of mutation for CURRENT_CTX so the WNF spine routing
// stays in sync.  Every site that reassigns CURRENT_CTX must go
// through this helper; otherwise wnf() called after the switch
// would dereference the old context's stack.
static void thvm_set_current_ctx(TContext *ctx) {
    CURRENT_CTX       = ctx;
    if (ctx != NULL) CURRENT_WNF_STATE = &ctx->wnf_state;
}

// === term/ ===
#include "term/new.c"
#include "term/tag.c"
#include "term/ext.c"
#include "term/val.c"
#include "term/sub/get.c"
#include "term/sub/set.c"
#include "term/new_ref.c"
#include "term/new_alo.c"
#include "term/new_op2.c"
#include "term/new_mat.c"
#include "term/new_eql.c"
#include "term/new_and.c"
#include "term/new_or.c"
#include "term/new_ctr.c"
#include "term/kids_buf.c"
#include "term/stack_grow.c"
#include "term/memo.c"
#include "term/new_when.c"
#include "term/new_fvr.c"
#include "term/new_pri.c"
#include "term/new_dsu.c"
#include "term/new_ddu.c"
#include "term/cells.c"

// === dtype/ ===
// dtype info table + element-size primitives + integer-kernel macros.
// Must come before any TU that calls dtype_itemsize / dtype_storage_bytes
// (tensor/alloc.c, schedule/materialize.c, backend/cpu/uop_walk.c,
// jit/capture.c).  fp_convert + lane primitives ride alongside;
// they're consumed by the scalar UOp interpreter and the UOp DAG
// walker for the f16 / bf16 / fp8 promote-to-f32 ALU path.
#include "dtype/info.c"
#include "dtype/fp_convert.c"
#include "dtype/fp8.c"
#include "dtype/nibble.c"
#include "dtype/lane.c"

// === heap/ ===
#include "heap/alloc.c"
#include "heap/read.c"
#include "heap/set.c"
#include "heap/subst_var.c"
#include "heap/subst_cop.c"
// Atomic-flavoured siblings.  Same body as the plain helpers but
// __atomic_*-based so workers in the parallel WNF / NF pool see
// release-ordered writes.  Single-thread cost is identical on x86 /
// arm64 TSO (relaxed loads compile to plain loads); the existing call
// sites use the plain variants and opt in explicitly where SUB-bit
// synchronisation matters.
#include "heap/read_acq.c"
#include "heap/set_rel.c"
#include "heap/take_atomic.c"

// === instrument/ ===
// Process-global hot-path counters for WL-side debugging.  Single
// file-scope statics; downstream consumers `HOT_*++` directly.
#include "instrument/hot_counters.c"
// Multicomputation reduction trace.  Self-gated by `#ifdef THVM_TRACE`:
// in default builds the entire translation unit is empty and the
// `multi_emit(...)` macro at every call site is `((void)0)`.  See
// docs/multicomputation/multicomputation_trace.md and src/instrument/multi.c.
#include "instrument/multi.c"

// === lam/ ===
// Side tables tied to LAM heap locs (shape annotation, future:
// arity hints).  No reduction logic; pure storage.
// body_uses_var.c follows shape.c so alo_realize and
// clone_to_book_rec (loaded next) can call it from their LAM
// construction sites to set LAM_ERA_MASK on unused-binder lambdas.
#include "lam/shape.c"
#include "lam/body_uses_var.c"
#include "lam/auto_dup.c"

// === book/ ===
// from_dynamic depends on heap/, book/alloc, book/set; included after them.
#include "book/alloc.c"
#include "book/read.c"
#include "book/set.c"

// === alo/ ===
// realize uses heap_alloc + book_read + state_push/lookup + term_new_alo;
// force calls alo_realize (regular fn, prototype in thvm.h).
#include "alo/state.c"
#include "alo/realize.c"
#include "alo/force.c"

// === term/resolve.c ===
// Lazy outermost-layer walker (VAR-SUB chain + ALO force), after alo/ since it
// calls alo_force; the book snapshot resolves through it.
#include "term/resolve.c"
#include "book/from_dynamic.c"

// === view/ ===
#include "view/shape_numel.c"
#include "view/create.c"
#include "view/strided_index.c"

// === backend/cpu/ ===
// Order: init defines CPU_BUFS + CPU_BUFS_NEXT first, then the buf_*
// helpers reference them, then the scalar / tile interpreters, and
// finally _.c assembles the Backend vtable.  The UOp DAG walker
// (uop_walk.c) is the sole dispatch path; per-op interpreters are
// gone.
#include "backend/cpu/init.c"
#include "backend/cpu/buf_freelist.c"   // needed by buf_alloc.c
#include "backend/cpu/buf_alloc.c"
#include "backend/cpu/buf_free.c"
#include "backend/cpu/buf_incref.c"
#include "backend/cpu/buf_decref.c"
#include "backend/cpu/buf_read.c"
#include "backend/cpu/buf_write.c"
#include "backend/cpu/buf_zero.c"
#include "backend/cpu/buf_place.c"
#include "backend/cpu/buf_copy.c"
#include "backend/cpu/buf_pool.c"
// codegen/ is backend-agnostic.  axis.c + apply_opt.c land first
// so renderer + cg passes see the KpSchedule scheduling structure.
// so they can call cg_profile_record / cg_now_us / cg_kernel_flops
// + reference KDispatchKind enum constants.
// kvar.c lives in src/schedule/ but is included here so the codegen
// + Metal backend (both above the schedule/ include block) can call
// kvar_extent_is_var / kvar_collect_from_dag without forward decls.
#include "schedule/kvar.c"
#include "codegen/axis.c"
#include "codegen/apply_opt.c"
#include "codegen/propose.c"
#include "codegen/tile_anno.c"
#include "codegen/profile.c"
#include "codegen/render_metal.c"
// The C kernels' exp2 and int pow and the walker's (render_uop.c, backend/cpu/uop_walk.c).
#include "codegen/xexp2f.c"
#include "codegen/ipow.c"
#include "codegen/threefry.c"
// The UOp walks, which the renderer uses.
#include "uop/map.c"
#include "uop/walk.c"
#include "codegen/render_uop.c"
// CPU dispatch: interpreter + BLAS pattern dispatch + clang-JIT.
// cpu_dispatch_kernel composes the three (BLAS first, then JIT, then
// interpreter); each records its route via cg_profile_record.
#include "backend/cpu/interpret.c"
#include "backend/cpu/blas.c"
#include "backend/cpu/jit.c"
#include "backend/cpu/custom.c"
#include "backend/cpu/uop_walk.c"
#include "backend/cpu/_.c"

// === backend/metal/ ===
// On non-Apple builds (and Apple builds that DON'T compile the .m
// glue separately), include the C stub so METAL_BACKEND still
// resolves; DEV=metal selects it but every compute call
// returns an error.  Apple builds that link build/backend_metal.o
// (the dual-TU Metal path) define THVM_HAS_METAL to skip this
// include and use the .m-defined symbols instead.
#ifndef THVM_HAS_METAL
#include "backend/metal/_.c"
#endif

// === backend/cuda/ ===
// Unlike the Objective-C Metal backend (a separate .m TU), the CUDA
// backend is plain C99; the CUDA driver API and nvrtc are C headers
// so it is #included straight into this single-TU build, exactly
// like backend/cpu/.  Guarded by THVM_HAS_CUDA: only the Linux+CUDA
// build (see the Makefile CUDA block) defines it and links -lcuda
// -lnvrtc.  Mac / plain-Linux builds skip the whole subtree.  Order
// mirrors backend/cpu/: init defines CUDA_BUFS first, the buf_*
// helpers reference it, jit.c depends on cg_render_uop_kernel_cuda_root
// (already included via codegen/render_uop.c above), and _.c assembles
// the vtable + thvm_cuda_* entry points last.
#ifdef THVM_HAS_CUDA
#include "backend/cuda/init.c"           // cuda.h/nvrtc.h, CudaBuf, state
#include "backend/cuda/buf_freelist.c"
#include "backend/cuda/buf_alloc.c"
#include "backend/cuda/buf_free.c"
#include "backend/cuda/buf_incref.c"
#include "backend/cuda/buf_decref.c"
#include "backend/cuda/buf_read.c"
#include "backend/cuda/buf_write.c"
#include "backend/cuda/buf_copy.c"
#include "backend/cuda/buf_pool.c"
#include "backend/cuda/jit.c"
#include "backend/cuda/_.c"
#endif

#include "backend/dispatch/begin_all.c"
#include "backend/dispatch/flush_all.c"
#include "backend/dispatch/end_all.c"

// === tensor/ ===
#include "tensor/alloc.c"
#include "tensor/mmap.c"
#include "tensor/release.c"
#include "tensor/mark_buf_preserved.c"
#include "tensor/view_of.c"
#include "tensor/is_base.c"
#include "tensor/view_words.c"
#include "tensor/assign.c"

// === uop/ ===
// Constructors for raw UOp graph nodes.  Each helper allocates the
// heap cells for one opcode and returns a TAG_UOP term; nothing reduces.
#include "uop/const.c"
#include "uop/mov_cache.c"
#include "uop/rewrite.c"   // constant fold + algebraic identities;
                            // called by binary / unary constructors.
#include "uop/unary.c"
#include "uop/binary.c"
#include "uop/reduce.c"
#include "uop/reduce_axes.c"
#include "uop/reshape.c"
#include "uop/permute.c"
#include "uop/expand.c"
#include "uop/broadcast2.c"
#include "uop/pad.c"
#include "uop/shrink.c"
#include "uop/flip.c"
#include "uop/grad.c"
#include "uop/leaf_tids.c"
#include "uop/load.c"
#include "uop/copy.c"
#include "uop/detach.c"
#include "uop/contiguous_backward.c"
#include "uop/define_var.c"
#include "uop/indexed_shape_ok.c"
#include "uop/indexed_operand_is_structural.c"
#include "uop/gather.c"
#include "uop/scatter.c"
#include "uop/cast.c"
#include "uop/bitcast.c"
#include "uop/cert.c"
#include "uop/index_simplify.c"
#include "uop/index.c"
#include "uop/where.c"
#include "uop/index_i32.c"
#include "uop/buffer.c"
#include "uop/store.c"
#include "uop/root_map_stores.c"
#include "uop/dag_has_dynamic_index.c"
#include "uop/opt.c"
#include "uop/view.c"
#include "uop/graph_rewrite.c"
#include "uop/substitute.c"
#include "uop/upat.c"
#include "uop/recognise_tc.c"
#include "uop/apply_opt_dag.c"
#include "uop/simplify_ranges.c"
#include "uop/sym.c"
#include "uop/dag_scan.c"
// uop/reduce_collapse.c: closed-form collapse of a single-axis SUM
// REDUCE over a pure RANGE (the arange / cumsum / one-hot triangular-mask
// construction).  Faithful port of tinygrad codegen/simplify.py
// pm_reduce_simplify (reduce_unparented + the bound-collapse rules).
// Wired into the kernel store_root rewrite (schedule/materialize.c) so
// thvm folds the construction to its closed form instead of iterating the
// reduce axis, matching tinygrad's arange/reduce-collapse.
#include "uop/reduce_collapse.c"

// === nn/ ===
// tinygrad's NN-level Tensor ops over the uop constructors, on Tensor values;
// the one copy the py, THVMLink and WolframKernel front ends call.
#include "nn/move.c"
#include "nn/cast.c"
#include "nn/unary.c"
#include "nn/broadcast.c"
#include "nn/promote.c"
#include "nn/binop.c"
#include "nn/full.c"
#include "nn/cmplt.c"
#include "nn/where.c"
#include "nn/reduce.c"
#include "nn/elementwise.c"
#include "nn/maximum.c"
#include "nn/softmax.c"
#include "nn/layernorm.c"
#include "nn/batchnorm.c"
#include "nn/dot.c"
#include "nn/linear.c"
#include "nn/pool.c"
#include "nn/arange.c"
#include "nn/gather.c"
#include "nn/scatter.c"
#include "nn/tri.c"
#include "nn/sparse_categorical_crossentropy.c"
#include "nn/scaled_dot_product_attention.c"
#include "nn/max_pool2d.c"
#include "nn/conv2d.c"
#include "nn/conv_transpose2d.c"
#include "nn/pow.c"
#include "nn/call.c"
// codegen/hand_opts.c: tinygrad's hand_coded_optimizations port.
// Needs kernel_apply_opt (codegen/apply_opt.c) + the DAG axis
// scanners (uop/dag_scan.c) above, so it lands here.
#include "codegen/hand_opts.c"
// Rewrites a kernel's DAG, so after the index layer.
#include "backend/cpu/blas_slices.c"

// === schedule/ ===
// Materialize pipeline: schedule + kernelize + lift.  Produces the
// scheduled DAG of UOP_KERNEL terms that interact_kernel fires
// bottom-up.
#include "schedule/indexing.c"
#include "schedule/kernel_lift.c"
#include "schedule/tile.c"
#include "schedule/kernel_alloc.c"
#include "schedule/uop_meta.c"
#include "schedule/consumer_count.c"
#include "schedule/bufferize_classify.c"
// The unified rangeify pass. Must follow
// bufferize_classify.c (uses BUFFERIZE_NODES + CMAP_LL +
// bufferize_consumers_for_loc) and indexing.c (apply_movement_op_*).
#include "schedule/rangeify_unified.c"
// Uses rangeify_unified.c's ru_apply_movement for tinygrad's is_expanded.
#include "schedule/fuse_reduceop.c"
#include "schedule/split_reduceop.c"
#include "schedule/lower_packed.c"
// Per-realize arena memory planner uses a TLSF suballocator.  tlsf.c
// is standalone (no thvm globals); materialize.c uses tlsf_init /
// tlsf_alloc / tlsf_free at the start of every emit pass.  Port of
// tinygrad/runtime/support/memory.py TLSFAllocator.
#include "schedule/tlsf.c"
// The writes wnf left stuck in a realize step: materialize drops them, the
// reducer and uop_child_is_active read them.
#include "wnf/stuck.c"
#include "schedule/materialize.c"

// === jit/ ===
// Capture+replay of a kernel-dispatch sequence (Phase 7 of the
// tinygrad-parity arc).  Loaded BEFORE interact/uop_kernel.c so
// kernel_fire_by_id can call the capture hook.
#include "jit/capture.c"
#include "jit/plan.c"
#include "jit/export.c"
#include "jit/save.c"

// === interact/ ===
// Interaction rules.  uop_kernel.c needs the schedule pipeline above
// (KERNELS table, CPU dispatch vtable), so it's loaded last.
#include "interact/app_lam.c"
#include "interact/app_era.c"
#include "interact/dup_sup.c"
#include "interact/dup_era.c"
#include "interact/dup_lam.c"
#include "interact/dup_num.c"
#include "interact/dup_any.c"
#include "interact/dup_ten.c"
#include "interact/dup_uop.c"
#include "interact/dup_ctr.c"
#include "interact/dup_nod.c"
#include "interact/op2_sup.c"
#include "interact/op2_num_sup.c"
#include "interact/op2_num_num.c"
#include "interact/app_mat_sup.c"
#include "interact/app_mat.c"
#include "interact/app_bri.c"
#include "interact/app_pri.c"
#include "interact/app_sup.c"
#include "interact/ann_lam.c"
#include "interact/ann_bri.c"
#include "interact/dup_bri.c"
#include "interact/uop_grad.c"
#include "uop/backward.c"         // after the chain rule's static helpers
#include "interact/uop_kernel.c"
#include "interact/uop_assign.c"
// Raw custom-kernel injection (kernel_emit_custom_program +
// kernel_custom_fire).  Down here because the fire path needs
// kernel_fire_by_id / kernel_assign_write_record (uop_kernel.c) and
// jit_capture_record (jit/capture.c).
#include "schedule/kernel_custom.c"
#include "interact/dsu_num.c"
#include "interact/dsu_era.c"
#include "interact/dsu_sup.c"
#include "interact/ddu_num.c"
#include "interact/ddu_era.c"
#include "interact/ddu_sup.c"

// codegen/autotune.c needs kernel_fire_by_id (uop_kernel.c) so it
// lives down here, AFTER the interact pass.  Bench-and-pick the
// winning TOpt per program shape.
#include "codegen/roofline.c"
#include "codegen/autotune.c"

// === wnf/ pool ===
// Worker pool data structures + CURRENT_WORKER thread-local.
// Pool only references types from term/ and thvm.h, so it has no
// dependency on wnf/ reducer code; the new (Bend2-style) AOT
// runtime will reuse its pthread management when it lands.
#include "wnf/pool.c"

// === aot/ ===
// Bend2-style fork-emitting AOT runtime.  Phase 1: Task/Result +
// continuation cells + worker pool; CPS emit lands in Phase 2.
// See src/aot/_.c for the bundle layout.
#include "aot/_.c"

// === wnf/ ===
// The reducer dispatches to the interactions and to materialize,
// so every file it calls must be defined above.
#include "wnf/_.c"
// wnf/pool.c is included higher up (before the empty aot/ slot) so
// the future Bend-style AOT runtime can reuse it.  The pool API
// stays available to wnf_/redex_/nf_ callers below transparently.
#include "wnf/redex.c"
#include "wnf/nf.c"

// === cnf/ ===
// CNF (collapsed normal form) readback.  Depends on wnf() and on
// the dup-* interaction rules; loaded right after wnf/ so the
// dispatch helpers (interact_dup_sup / dup_lam / dup_ctr / ...)
// are visible.  Plain DPs are Levy-opaque under wnf; cnf is the
// readback layer where their duplication actually fires.
#include "cnf/_.c"
#include "cnf/inert.c"

// === eval/ ===
// Single-threaded collapse: enumerate every pure leaf reachable
// through SUP branches in a term.  Calls cnf() at each step.
#include "eval/collapse.c"

// === term/eq.c ===
// Structural term equality for pattern-matching consumers.
// Loaded after cnf/ since the reducing wrapper drives both sides
// through cnf first.
#include "term/eq.c"

// === term/prims_core.c ===
// Core THVM_PRIM_* primitives (SEQ + LOG).  Has to live below wnf/
// because the prim functions call wnf() to drive their first arg.
#include "term/prims_core.c"

// === collapse/ ===
// Depends on wnf().  No dependants in the runtime itself; called by
// the WL bridge and tests.
#include "collapse/_.c"
#include "collapse/ordered.c"

// === kbo/ ===
// Knuth-Bendix ordering as a C function.  No reduction or heap
// allocation; reads CTR/FVR terms and a caller-supplied KboConfig.
#include "kbo/_.c"
#include "lpo/_.c"
#include "lpo/quiet.c"
#include "fol/bound_pair.c"
#include "lpo/vampire.c"
#include "rpo/_.c"
#include "wpo/_.c"

// === rewrite/ ===
// Equational rewriter (one-shot rule application + iterative
// normalize).  Reuses kbo_eq from src/kbo/_.c, so must be included
// after it.
#include "rewrite/_.c"

// === unify/ ===
// Most-general-unifier (stage 4).  Reuses kbo_eq + RewriteSubst.
#include "unify/_.c"

// === cp/ ===
// Critical-pair enumeration.  Depends on thvm_unify and
// thvm_rename_vars; included last in the IC-as-ATP block.
#include "cp/_.c"

// === atp/ ===
// Algebraic-structure detection + precedence generation, ported
// from Waldmeister's PhilMarlow + Praezedenzgenerator.  Included
// BEFORE the saturator so atp/ac.c (transitively included by
// atp/_.c) can call atp_analyze_axioms from thvm_atp_auto_ac.
#include "atp/precedence.c"

// Saturation-loop state: AtpState struct + init / free /
// add_equation / set_goal.  Step + run drivers land in 5.2.
#include "atp/_.c"

// === cc/ ===
// Phase 0 shared substrate: a standalone ground congruence-closure
// decision procedure for QF_UF (the C port of WL TSatEUF).  Uses its
// own integer egraph node ids; independent of AtpState.
#include "cc/_.c"

// === ffmep/ ===
// Finite-model "ExpressionPrune" hot enumeration: the C half of the
// hybrid "ExpressionPruneC" method of WL TFindFiniteModels.  WL
// clausifies the grounded relation into an integer clause DB; this engine
// runs pruneSelectTuples + extend + FromDigits over it.
#include "ffmep/_.c"

// === cdcl/ ===
// A CDCL SAT solver (two watched literals, first-UIP learning, VSIDS,
// restarts, assumptions): the finite model builder's back end
// (tools/atp_cli/fmb.c).
static inline void *fol_scratch_realloc(void *ptr, size_t size) {
  return realloc(ptr, size);
}

#ifdef THVM_TPTP_PORTFOLIO
#include "../tools/atp_cli/embedded_alloc_on.h"
#endif
#include "cdcl/_.c"
#include "cdcl/solve.c"
#include "cdcl/core.c"
#include "cdcl/simp.c"
// Vampire 5.0.1's AVATAR SAT stack (its MiniSat under its model
// minimizer): the clausal engine's Vampire trace mode.
#include "vsat/_.c"
#include "vsat/solve.c"
#include "vsat/value.c"

// === fol/ ===
// First-order clausal reasoning (Vampire/E-class).  Generalises the
// unit-equational saturator with multi-literal clauses + binary
// resolution + factoring.  Builds on thvm_unify / thvm_rename_vars
// from src/unify and on kbo_eq for structural literal comparison;
// must come after both.
#include "fol/_.c"
// Inst-Gen and grounding to SAT for effectively propositional clause sets.
#include "fol/instgen.c"
#ifdef THVM_TPTP_PORTFOLIO
#include "../tools/atp_cli/embedded_alloc_off.h"
#endif

// === hol/ ===
// Superposition on simply typed lambda terms with higher-order unification
// (THF problems).
#include "hol/_.c"

// === wald/ ===
// Waldmeister .pr spec parser (stage 6.3).  Data model only at
// 6.3a; lexer / section drivers / term parser / equations land
// in 6.3b..g.
#include "wald/_.c"

// Heap-rooted preserve walk.
#include "schedule/heap_rooted_preserve.c"

// External-caller pin table.  Tracks every Term that a foreign
// caller is holding so the GC marks keep them live.
#include "schedule/extern_pin.c"


// Recursive mark-from-root over the collected roots.
#include "schedule/gc_mark.c"

// Mark/sweep GC for the KernelEntry arena.  Invoked at end of
// each thvm_realize so kernel/buffer counts stay bounded across
// long training loops.  Reuses freed slots via a freelist.
#include "schedule/kernel_gc.c"

// Cheney-style copying GC for the dyn heap.  Two semi-spaces; live
// cells get evacuated on gc_collect.  Triggered from thvm_realize
// once the per-step heap watermark crosses the threshold.
#include "heap/collect.c"

// Root ordering for a realize_many bundle (tinygrad's RAW/WAR edges at
// root granularity), and the copy of a prior-state read out of its
// overwrite's root (realize_waves_hoist); used by thvm_realize(_many).
#include "schedule/realize_waves.c"

// thvm_realize: materialize + wnf + per-step buffer pool boundary
// (sub-item b of the per-step buffer pool arc).  Lives here
// because it depends on wnf + thvm_materialize + cpu pool helpers.
#include "schedule/realize.c"

// === runtime lifecycle ===
//
// thvm_init / thvm_free / thvm_context_* all operate on whichever
// context CURRENT_CTX points at.  Macros from thvm.h dereference
// transparently so the per-field assignments below look identical
// to the pre-context version.

// The dyn heap and the book heap are the two large arenas (default
// 2 GiB each).  mmap(MAP_ANON) gives page-aligned, zero-filled, lazily-
// faulted pages, which buys three things over calloc / aligned_alloc:
//   1. Reserving a big virtual range costs no RSS until cells are
//      actually touched (avoiding faulting in the full 2 GiB at TInit).
//   2. munmap returns the pages to the OS immediately on teardown,
//      whereas free() lets libmalloc retain them in its large cache.
//   3. Page alignment (16 KB on Apple Silicon) satisfies Metal's
//      newBufferWithBytesNoCopy requirement for wrapping the book heap
//      as a shared MTLBuffer on the AOT path.
static void *arena_map(u64 bytes) {
    void *p = mmap(NULL, (size_t)bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
        fprintf(stderr, "thvm: arena mmap of %llu bytes failed\n",
                (unsigned long long)bytes);
        exit(1);
    }
    return p;
}

static void arena_unmap(void *p, u64 bytes) {
    if (p != NULL) munmap(p, (size_t)bytes);
}

// init_ctx_arrays + init_ctx_backends are the per-slot worker for
// thvm_init AND thvm_context_create.  Picks default_device by name
// ("cpu" / "metal" / NULL).
static void init_ctx_arrays(TContext *ctx) {
    // All the big tables go through arena_map (mmap MAP_ANON): zero-filled
    // and lazily faulted, so reserving the full caps costs ~0 RSS until
    // cells/slots are actually written, and arena_unmap returns the pages
    // to the OS on teardown (avoiding macOS libmalloc dirtying ~576 MB up
    // front and retaining large blocks past free()).  The small WNF stacks
    // stay on calloc (1 MB total).
    ctx->heap             = (Term *)       arena_map(thvm_heap_map_cells() * sizeof(Term));
    ctx->wnf_state.stack  = (Term *)calloc(WNF_CAP,      sizeof(Term));
    ctx->wnf_last_stack   = (Term *)calloc(WNF_CAP,      sizeof(Term));
    if (ctx->wnf_state.stack == NULL || ctx->wnf_last_stack == NULL) {
      thvm_fatal("init_ctx_arrays: out of memory for WNF stacks");
    }
    ctx->tens             = (TenDesc *)    arena_map(TENS_CAP    * sizeof(TenDesc));
    ctx->kernels          = (KernelEntry *)arena_map(KERNELS_CAP * sizeof(KernelEntry));
    // Page-aligned (mmap) so the book heap can be wrapped as a shared
    // MTLBuffer via newBufferWithBytesNoCopy on the AOT-on-Metal path.
    ctx->book_heap        = (Term *)       arena_map(thvm_book_cells() * sizeof(Term));
    ctx->alo_states       = (AloState *)   arena_map(ALO_STATE_CAP * sizeof(AloState));
    ctx->cpu_bufs         = (CpuBuf *)     arena_map(CPU_BUFS_CAP  * sizeof(CpuBuf));
    ctx->kid_jit_fn       = (void **)      arena_map(KERNELS_CAP   * sizeof(void *));
    init_default_ctx_scalars(ctx);
    memset(ctx->defs,             0, sizeof(ctx->defs));
    memset(ctx->book_ref_visited, 0, sizeof(ctx->book_ref_visited));
}

// Case-insensitive match of a DEV string against a backend name
// ("cpu"/"metal"/"cuda").  A trailing ":renderer" suffix (tinygrad's
// DEV=CUDA:rdna form) is ignored.  Returns 0 for a NULL `want`.
int thvm_dev_name_is(char const *want, char const *name) {
  if (want == NULL) return 0;
  for (; *want != '\0' && *want != ':' && *name != '\0'; want++, name++) {
    char c = (*want >= 'A' && *want <= 'Z') ? (char)(*want + 32) : *want;
    if (c != *name) return 0;
  }
  return (*want == '\0' || *want == ':') && *name == '\0';
}

static void install_ctx_backends(TContext *ctx, const char *want) {
    for (u32 i = 0; i < THVM_MAX_BACKENDS; i++) ctx->backends[i] = NULL;
    ctx->backends[THVM_DEV_CPU] = &CPU_BACKEND;
    ctx->n_backends             = 1;
    ctx->default_device         = THVM_DEV_CPU;
    if (thvm_dev_name_is(want, "metal")) {
        ctx->backends[THVM_DEV_METAL] = &METAL_BACKEND;
        ctx->n_backends               = 2;
        ctx->default_device           = THVM_DEV_METAL;
    }
#ifdef THVM_HAS_CUDA
    // DEV=cuda registers the CUDA backend in the vtable
    // slot and makes it the default device.  cuda_dispatch_kernel
    // (Stage 3) routes a scheduled KernelEntry through the
    // structural-lift CUDA path, so a kernel built + scheduled with
    // DEV=cuda runs end to end on the GPU.
    if (thvm_dev_name_is(want, "cuda")) {
        ctx->backends[THVM_DEV_CUDA] = &CUDA_BACKEND;
        ctx->n_backends              = THVM_DEV_CUDA + 1;
        ctx->default_device          = THVM_DEV_CUDA;
    }
#endif
}

// A backend whose init failed computes nothing, as tinygrad raises when a device fails to open:
// ctx_ensure_backend refuses it and a realize that needs it fails with the reason, which a failing
// init writes to BACKEND_INIT_REASON.  thvm_init clears the record, so a later TInit retries.
char        BACKEND_INIT_REASON[192];
static char BACKEND_FAILED[THVM_MAX_BACKENDS][256];
static char const *const THVM_DEV_NAMES[THVM_MAX_BACKENDS] = {"cpu", "metal", "cuda", "device 3"};

char const *thvm_dev_label(i32 dev) {
    return (dev >= 0 && dev < THVM_MAX_BACKENDS) ? THVM_DEV_NAMES[dev] : "no device";
}

static int backend_start(i32 dev, Backend *b) {
    BACKEND_INIT_REASON[0] = '\0';
    if (b->init() == 0) {
        return 1;
    }
    snprintf(BACKEND_FAILED[dev], sizeof BACKEND_FAILED[dev], "%s",
             BACKEND_INIT_REASON[0] ? BACKEND_INIT_REASON : "its backend failed to start");
    return 0;
}

// The default device's backend, started; one that fails leaves the CPU the default, so a tensor
// is never allocated on a device that cannot compute.
static void backend_start_default(TContext *ctx) {
    i32 dev = (i32)ctx->default_device;
    if (backend_start(dev, ctx->backends[dev])) {
        return;
    }
    fprintf(stderr, "thvm: device %s cannot compute (%s); the default device is cpu\n",
            thvm_dev_label(dev), BACKEND_FAILED[dev]);
    ctx->backends[dev]  = NULL;
    ctx->default_device = THVM_DEV_CPU;
    (void)backend_start(THVM_DEV_CPU, &CPU_BACKEND);
}

// Ensure the backend for device `dev` (THVM_DEV_CPU/METAL/CUDA) is installed in the current
// context, starting it on first use, and return it; NULL when `dev` is out of range, has no
// backend in this build, or failed to start.  Lets an explicit-device UOP_COPY upload to a device
// the session did not start on; the context's default_device is UNTOUCHED (the device lives in
// the graph, not the context, per tinygrad's model).
Backend *ctx_ensure_backend(i32 dev) {
    TContext *ctx = CURRENT_CTX;
    if (dev < 0 || dev >= THVM_MAX_BACKENDS) return NULL;
    if (BACKEND_FAILED[dev][0] != '\0') return NULL;
    if (ctx->backends[dev] != NULL) return ctx->backends[dev];
    Backend *b = NULL;
    switch (dev) {
        case THVM_DEV_CPU:   b = &CPU_BACKEND;   break;
        case THVM_DEV_METAL: b = &METAL_BACKEND; break;
#ifdef THVM_HAS_CUDA
        case THVM_DEV_CUDA:  b = &CUDA_BACKEND;  break;
#endif
        default:
            snprintf(BACKEND_FAILED[dev], sizeof BACKEND_FAILED[dev], "this build has no %s backend",
                     thvm_dev_label(dev));
            return NULL;
    }
    if (!backend_start(dev, b)) return NULL;
    ctx->backends[dev] = b;
    if ((u32)dev + 1 > ctx->n_backends) ctx->n_backends = (u32)dev + 1;
    return b;
}

// Why device `dev` cannot compute, starting its backend if need be; "" when it can.
char const *backend_unavailable_reason(i32 dev) {
    if (dev < 0 || dev >= THVM_MAX_BACKENDS) return "no such device";
    return ctx_ensure_backend(dev) != NULL ? "" : BACKEND_FAILED[dev];
}

void thvm_free(void);

void thvm_init(void) {
  // A second init over a live session tears it down first, as the
  // libraries' init entries do: FindProof's front end and its engine each
  // call thvm_init, and the first session's arenas (3.7 GB under ulimit -v
  // 6000000, 11 GB unlimited) stayed mapped, so the engine's own arena map
  // failed under an address-space limit.
  if (HEAP != NULL) {
    thvm_free();
  }
  init_ctx_arrays(CURRENT_CTX);
  // Bind the main thread's WNF spine routing to the just-allocated
  // ctx state.  Worker threads spawned by the parallel pool re-bind
  // CURRENT_WNF_STATE to their own per-worker WnfThreadState.
  CURRENT_WNF_STATE = &CURRENT_CTX->wnf_state;
  uop_const_cache_reset();   // CONST cache keyed by raw bits + dtype;
                             // stale entries point into a freed heap.
  uop_mov_cache_reset();     // movement-op cache, same lifecycle.
  copy_upload_cache_reset(); // UOP_COPY device-upload cache, same lifecycle.
  weight_move_cache_reset(); // TC_TRANSPOSE resident weight-movement cache.
  kernel_input_upload_reset(); // cross-backend kernel-input upload cache.
  lam_shape_reset();         // LAM-bound-var shape table; stale
                             // entries reference invalid lam_loc.
  extern_pin_clear();   // drop any leftover pins from a prior session
  // Also wipe the sparse pin-handle table; entries from a prior
  // session point at the old heap, which is now freed.  WL's
  // ManagedLibraryExpression manager will eventually call
  // extern_pin_handle_drop on each old id; that becomes a harmless
  // no-op once the entry is zero, while gc_evacuate_side_tables is
  // saved from following stale Term values into bogus from-space
  // locs (the ttermRaw fast-path falls back to the cached id, which
  // never reaches the GC).
  extern_pin_handle_clear();
  jit_capture_reset_all();   // drop stale TJit capture slots from a
                             // prior session (their kid pointers
                             // would refer to the now-cleared
                             // KERNELS table).
  cpu_jit_cache_reset();     // close dlopen'd JIT variants from the
                             // previous session before new keys reuse
                             // the process-global cache table.
  cpu_custom_cache_reset();  // same for injected custom-kernel dylibs.
  cg_profile_reset();        // per-kid FLOPS / dispatch counters; reset
                             // so each session starts at zero.
  kvar_reset();              // symbolic-axis (kvar) registry + runtime
                             // bindings; a prior session's KVARS_NEXT /
                             // KVAR_RUNTIME entries reference a freed heap
                             // and (since the registry only ever bumps)
                             // would leak slots toward KVAR_CAP across
                             // many TInit cycles in one kernel.
  // Cheney semi-spaces: split HEAP_CAP in half.  heap_alloc bumps
  // within the active from-space; gc_collect evacuates live cells
  // into to-space and swaps when triggered from thvm_realize.
  gc_init(thvm_heap_cells() / 2);
  // Backend selection: DEV=metal picks Metal as the default
  // device for newly allocated tensors.  Per-tensor backends are still
  // stored on TenDesc.backend, so tensors created in a future session
  // could in principle live on a different backend than the default.
  memset(BACKEND_FAILED, 0, sizeof BACKEND_FAILED);
  install_ctx_backends(CURRENT_CTX, getenv("DEV"));
  backend_start_default(CURRENT_CTX);
  // Register core PRI primitives (SEQ + LOG); idempotent overwrite,
  // safe across re-init.  ATP registers its own block separately on
  // first thvm_atp_init.
  thvm_register_core_prims();
}

void thvm_free(void) {
  // Tear down the parallel-NF process-global pool first so its
  // worker pthreads exit before we free the heap they've been
  // sharing; otherwise a worker that wakes mid-shutdown would
  // dereference freed memory.  no-op if no nf call has happened yet.
  nf_pool_global_release();
  // Per-kernel wall-time profile. THVM_KERNEL_PROFILE=N -> top N rows
  // (N=0 / unset disables; setting "" or "1" defaults to 20).
  {
    char const *e = getenv("THVM_KERNEL_PROFILE");
    if (e != NULL && e[0] != '\0' && !(e[0] == '0' && e[1] == '\0')) {
      u32 n = (u32)atoi(e);
      if (n == 0) n = 20;
      cg_profile_dump(stderr, n);
    }
  }
  if (DEFAULT_BACKEND) DEFAULT_BACKEND->shutdown();
  // Wipe every file-static cache / side table that thvm_init seeds.
  // These hold Terms / heap pointers; once the heap below is freed,
  // a stale entry would dangle until the next thvm_init reseeds it.
  // Same order as thvm_init for obvious symmetry.
  uop_const_cache_reset();
  uop_mov_cache_reset();
  copy_upload_cache_reset();
  weight_move_cache_reset();
  kernel_input_upload_reset();
  lam_shape_reset();
  extern_pin_clear();
  extern_pin_handle_clear();
  jit_capture_reset_all();
  cpu_jit_cache_reset();
  cpu_custom_cache_reset();
  cg_profile_reset();
  arena_unmap(HEAP, thvm_heap_map_cells() * sizeof(Term));            HEAP = NULL;
  free(WNF_STACK);       WNF_STACK       = NULL;
  free(WNF_LAST_STACK);  WNF_LAST_STACK  = NULL;
  // Free per-kernel heap arrays before unmapping the KERNELS table
  // itself (each KernelEntry owns input_*[] on the heap; zeroed
  // entries have NULL pointers, free is NULL-safe).
  if (KERNELS) {
    for (u32 i = 0; i < KERNELS_NEXT; i++) kernel_free_arrays(&KERNELS[i]);
  }
  arena_unmap(TENS,    TENS_CAP    * sizeof(TenDesc));            TENS = NULL;
  arena_unmap(KERNELS, KERNELS_CAP * sizeof(KernelEntry));        KERNELS = NULL;
  arena_unmap(KID_JIT_FN, KERNELS_CAP * sizeof(void *));          KID_JIT_FN = NULL;
  arena_unmap(BOOK_HEAP, thvm_book_cells() * sizeof(Term));       BOOK_HEAP = NULL;
  arena_unmap(ALO_STATES, ALO_STATE_CAP * sizeof(AloState));      ALO_STATES = NULL;
  arena_unmap(CPU_BUFS,   CPU_BUFS_CAP  * sizeof(CpuBuf));        CPU_BUFS = NULL;
  gc_reset();
  HEAP_NEXT       = 0;
  WNF_S_POS       = 0;
  WNF_LAST_STACK_LEN = 0;
  ITRS            = 0;
  TENS_NEXT       = 1;
  KERNELS_NEXT    = 1;
  BOOK_NEXT       = 1;
  ALO_STATES_NEXT = 1;
  alo_dup_share_reset();
  CPU_BUFS_NEXT   = 1;
  CPU_FREELIST_LEN = 0;
  memset(DEFS,             0, sizeof(((TContext *)0)->defs));
  memset(BOOK_REF_VISITED, 0, sizeof(((TContext *)0)->book_ref_visited));
  for (u32 i = 0; i < THVM_MAX_BACKENDS; i++) CURRENT_CTX->backends[i] = NULL;
  CURRENT_CTX->n_backends     = 0;
  CURRENT_CTX->default_device = 0;
}

// Cheap per-frame reclaim: rewind the dynamic working state to a just-
// initialized state WITHOUT freeing the big arenas, tearing down the
// backend device, or clearing the static book heap / DEFS / ALO
// templates.  This is the per-step / per-episode reset path
// (TReset[] -> thvm_wl_reset -> here).  Unlike thvm_free + thvm_init it
// keeps the mmap'd arenas mapped (so the next frame reuses the same
// resident pages -> flat RSS) and the Metal device + metallib loaded
// (no per-reset metallib reload).
//
// Invariant: rewinding HEAP_NEXT invalidates every cache that shadows a
// dynamic-heap loc (uop_const, uop_mov, lam_shape, materialized_loc),
// because the next frame overwrites those cells.  This clears the same
// caches as thvm_init/thvm_free and rewinds the per-frame descriptor
// cursors so a long reset loop neither leaks nor exhausts the caps.
void thvm_reset(void) {
  // Release per-frame backend buffer payloads orphaned by the heap
  // rewind below (the owning TenDescs disappear), without releasing the
  // backend device.  cpu_buf_free_all rewinds CPU_BUFS_NEXT + the
  // freelist.  (Metal/CUDA device-buffer reclaim on reset is a
  // follow-up; today metal users reclaim via TInit-per-episode.)
  cpu_buf_free_all();
  // Free per-kernel heap-array payloads, then rewind the kernel table.
  // Kernels reference dynamic-heap locs (source_uop / input_terms[])
  // and the JIT fn cache is keyed by kid, so the table, the dlopen'd
  // JIT variants, and the capture slots must all drop together with the
  // heap or a re-issued kid resolves to a stale compiled function.
  if (KERNELS) {
    for (u32 i = 0; i < KERNELS_NEXT; i++) kernel_free_arrays(&KERNELS[i]);
  }
  // Caches whose stored Terms / locs point into the dynamic heap.
  uop_const_cache_reset();
  uop_mov_cache_reset();
  copy_upload_cache_reset();
  weight_move_cache_reset();
  kernel_input_upload_reset();
  lam_shape_reset();
  materialized_loc_clear();
  extern_pin_clear();          // every dynamic term dies on reset, so
  extern_pin_handle_clear();   // outstanding pins / handles are invalid.
  jit_capture_reset_all();
  cpu_jit_cache_reset();
  cpu_custom_cache_reset();
  cg_profile_reset();
  // Symbolic-axis (kvar) registry + per-realize runtime bindings.  Every
  // dynamic term; and thus every tensor whose packed extent encodes a kvar
  // id; dies on the heap rewind below, so a surviving KVARS / KVAR_RUNTIME
  // entry is a dangling cross-frame side table exactly like the uop/lam
  // caches above.  thvm_init/thvm_free already clear it; the per-frame reset
  // (TReset[]) must too, or a later frame's symbolic dim reuses a stale id
  // whose KVAR_RUNTIME_SET / hi were stamped by the previous frame.
  kvar_reset();
  // Rewind the semi-spaces without zeroing: the runtime writes every cell
  // before reading it, as after any collection's space swap.
  gc_init(thvm_heap_cells() / 2);
  // Dynamic cursors / counters.  DEFS, BOOK_HEAP, BOOK_NEXT, and
  // BOOK_REF_VISITED are intentionally preserved (static def templates
  // survive a reset; that is the whole point of reset vs free).
  WNF_S_POS          = 0;
  WNF_LAST_STACK_LEN = 0;
  ITRS               = 0;
  TENS_NEXT          = 1;
  KERNELS_NEXT       = 1;
  ALO_STATES_NEXT    = 1;
  alo_dup_share_reset();
}

// === Multi-context API ===

u32 thvm_context_create(const char *default_device) {
    for (u32 slot = 1; slot < CONTEXTS_CAP; slot++) {
        if (CONTEXTS[slot] != NULL) continue;
        TContext *ctx = (TContext *)calloc(1, sizeof(TContext));
        if (!ctx) return 0;
        CONTEXTS[slot] = ctx;
        TContext *prev = CURRENT_CTX;
        thvm_set_current_ctx(ctx);
        init_ctx_arrays(ctx);
        install_ctx_backends(ctx, default_device);
        backend_start_default(ctx);
        thvm_set_current_ctx(prev);
        return slot;
    }
    return 0;
}

u32 thvm_context_select(u32 slot) {
    u32 prev = thvm_context_current();
    if (slot < CONTEXTS_CAP && CONTEXTS[slot] != NULL) {
        thvm_set_current_ctx(CONTEXTS[slot]);
    }
    return prev;
}

u32 thvm_context_current(void) {
    for (u32 slot = 0; slot < CONTEXTS_CAP; slot++) {
        if (CONTEXTS[slot] == CURRENT_CTX) return slot;
    }
    return 0;
}

// Free everything in the given slot.  Slot 0 (default) is a no-op
// (same as thvm_free) since it cannot be re-created without leaking
// the static DEFAULT_CTX_STORAGE.
void thvm_context_destroy(u32 slot) {
    if (slot == 0)              return;       // default slot owns DEFAULT_CTX_STORAGE
    if (slot >= CONTEXTS_CAP)   return;
    if (CONTEXTS[slot] == NULL) return;
    TContext *ctx = CONTEXTS[slot];
    TContext *prev = CURRENT_CTX;
    thvm_set_current_ctx(ctx);
    if (DEFAULT_BACKEND) DEFAULT_BACKEND->shutdown();
    // No cache / side-table resets here: uop_const_cache, uop_mov_cache,
    // LAM_SHAPE_TABLE, EXTERN_PIN*, JIT_CAPTURES, K_PROFILE
    // are all file-static globals shared across every context, not
    // per-ctx state.  Wiping them here would clobber live entries from
    // other contexts.  thvm_free() is the only correct site.
    if (ctx->kernels) {
      for (u32 i = 0; i < ctx->kernels_next; i++)
        kernel_free_arrays(&ctx->kernels[i]);  // owns input_*[] on the heap
    }
    arena_unmap(ctx->heap,       thvm_heap_map_cells() * sizeof(Term));
    free(ctx->wnf_state.stack);
    free(ctx->wnf_last_stack);
    arena_unmap(ctx->tens,       TENS_CAP    * sizeof(TenDesc));
    arena_unmap(ctx->kernels,    KERNELS_CAP * sizeof(KernelEntry));
    arena_unmap(ctx->kid_jit_fn, KERNELS_CAP * sizeof(void *));
    arena_unmap(ctx->book_heap,  thvm_book_cells() * sizeof(Term));
    arena_unmap(ctx->alo_states, ALO_STATE_CAP * sizeof(AloState));
    arena_unmap(ctx->cpu_bufs,   CPU_BUFS_CAP  * sizeof(CpuBuf));
    thvm_set_current_ctx(prev);
    if (CURRENT_CTX == ctx) thvm_set_current_ctx(CONTEXTS[0]);
    free(ctx);
    CONTEXTS[slot] = NULL;
}
