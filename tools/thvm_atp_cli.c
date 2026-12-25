// FindProof: thvm's ATP completion engine as a standalone CLI --
// the CASC UEQ entry.  (Former name: thvm-atp; bin/thvm-atp remains an
// alias.)
//
// Exposes the same knob surface as TFindProof's Method option, mapped
// onto the engine's env-var toggles, and runs the exact code path of
// tests/atp/test_atp_wolfram_bench.c (this file includes that translation
// unit with its main() renamed, so a CLI run is byte-identical to a
// bench run given the same knobs).
//
//   thvm-atp [--preset=waldmeister|waldmeister-lazy|none]
//            [--<knob>[=<value>] ...]
//            [--max-steps=N] [--wall=SEC] [--szs] [--proof]
//            problem.pr | problem.p
//
// CASC compatibility: a TPTP CNF UEQ problem (unit equalities, one or
// more negative units) is converted in-process to Waldmeister .pr form
// -- include('Axioms/X.ax') directives resolve against the problem's
// directory, $TPTP, and the CWD, and include('X', [n1, ...]) keeps only
// the listed formulas -- and the SZS result line uses the
// CNF ontology (Unsatisfiable / Satisfiable / GaveUp / ResourceOut /
// Timeout).  --proof prints an SZS CNFRefutation block: the input
// clauses, the derivation of every rule the closing rewrite chain
// cites (walked from the completion trace), and the goal chain itself.
//
// A multi-goal CONCLUSION block (or several negative TPTP units) is
// proved as a conjunction: every goal must join.  For several negative
// units that is sound for Unsatisfiable but stricter than refutation
// requires (any single one suffices), so a saturation then answers
// GaveUp, never Satisfiable; CASC UEQ problems carry exactly one.
//
// Encoded-Horn preprocessing: problems that encode Horn logic through
// a dispatcher axiom ifeqN(X,X,Y,Z) = Y (TPTP's -10 UEQ class) are
// decoded and a budgeted forward-chaining release loop adds the
// modus-ponens consequences as extra unit equations before the engine
// runs -- see tp_horn_release.  --horn=0 disables.
//
// FOF front-end: fof() records (and cnf() records that are not unit
// equations) are clausified (src/fol NNF + Skolemization +
// distribution; Tseitin on distribution blow-up) and equationalized:
// the Horn fragment with exactly that ifeq scheme, non-Horn clauses
// through a sound-but-incomplete or/eq reification -- see tp_fof_load.
// Success on a conjecture reports SZS Theorem.  A saturation reports
// Satisfiable / CounterSatisfiable where it certifies a model: the
// clausal pre-pass's under a complete configuration, the equational
// engine's on the ifeq encoding of a Horn set (docs/ATP/saturation.md);
// anything else is GaveUp.  --fof=0 disables; --fof-or=0 restores the
// Horn-only give-up on non-Horn input.
//
// Typed input: tff() records within TF0 are erased to fof() text before
// the FOF front-end reads the problem, sound and complete through
// monotonicity (Claessen, Lilliestrom, Smallbone 2011); see
// atp_cli/tff_erase.c.  Arithmetic (TFA) is evaluated where ground and
// axiomatized after Vampire (atp_cli/tff_arith.c), sound but incomplete:
// no arithmetic problem is reported satisfiable.  FOOL (TX0) is translated
// to TF0 (atp_cli/tff_fool.c); polymorphism (TF1) to one sort, types as
// terms and a binary tag on the variables that need it (atp_cli/tff_tf1.c),
// sound, and never reported satisfiable.  TX1 and polymorphic arithmetic
// give up.  The higher-order encoding in TF0 (atp_cli/thf_encode.c)
// supports refutations. Only a direct interpretation of the original
// monomorphic formulas (atp_cli/thf_model.c) can certify a THF model.

#include "../src/thvm.h"
#include "atp_cli/embedded_alloc.c"
#define main atp_bench_main
#include "../tests/atp/test_atp_wolfram_bench.c"
#undef main

// Concurrent-portfolio process management (run_schedule).
#include <sys/wait.h>
#include <sys/time.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/stat.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif

// TPTP include() expansion: the checker's problem loading and the TPTP
// front-end below read problems through the same code.
// The standalone entry has an external wall alarm and no kernel abort hook.
static int embedded_abort_requested(void) {
  return 0;
}

#ifdef THVM_TPTP_PORTFOLIO
#include "atp_cli/embedded_alloc_on.h"
#endif
#include "atp_cli/tptp_include.c"
#include "atp_cli/tff_arity.c"

#ifndef THVM_ATP_CLI_NO_MAIN
#include "atp_cli/ifeq10.c"
#endif

// --check mode: validate a first-order TSTP proof (the ProoVer task).
// Reuses the src/fol saturation engine already linked into this binary.
#include "proof_check.c"

#include "atp_cli/knobs.c"
#include "atp_cli/tptp_ueq.c"
#include "atp_cli/equals_encode.c"
#include "atp_cli/def_unfold.c"
#include "atp_cli/curry.c"
#include "atp_cli/canon_input.c"
#include "atp_cli/horn_release.c"
#include "atp_cli/horn_back.c"
#include "atp_cli/fof_prepass.c"
#include "atp_cli/provenance.c"
#include "atp_cli/vampire_pp.c"
#include "atp_cli/lemma_share.c"
#include "atp_cli/fof_split.c"
#include "atp_cli/pc_native_rules.c"
#include "atp_cli/tptp_pr.c"
#include "atp_cli/fmb.c"
#include "atp_cli/linear_model.c"
#include "atp_cli/epr.c"
#include "atp_cli/herbrand.c"
#include "atp_cli/szs.c"
// tests/atp/test_atp_cli_deep.c includes this unit without the entry point and
// without the units that read main.c's SCHEDULE[].
#ifndef THVM_ATP_CLI_NO_MAIN
#include "atp_cli/tff_arith.c"
#include "atp_cli/tff_erase.c"
#include "atp_cli/tff_fool.c"
#include "atp_cli/tff_ranges.c"
#include "atp_cli/tff_tf1.c"
#include "atp_cli/tff_poly.c"
#include "atp_cli/tff_valid.c"
#include "atp_cli/pc_tff_check.c"
#include "atp_cli/tff_cert.c"
#include "atp_cli/thf_read.c"
#include "atp_cli/thf_encode.c"
#include "atp_cli/pc_thf_read.c"
#include "atp_cli/pc_hol.c"
#include "atp_cli/pc_tff_fof_prepare.c"
#include "atp_cli/pc_tf0_ground.c"
#include "atp_cli/pc_tf0_theory.c"
#include "atp_cli/pc_tf0_step.c"
#include "atp_cli/pc_tff_fof_replay.c"
#include "atp_cli/pc_tff_lift_replay.c"
#include "atp_cli/embedded_completion.c"
#include "atp_cli/embedded_alloc_off.h"
#include "atp_cli/tptp_portfolio.c"
#include "atp_cli/tptp_pool.c"
// FINDPROOF_LIB: the CLI without its main, for a test that calls the
// front end directly (tests/atp/test_atp_problem_features.c).
#ifdef FINDPROOF_LIB
#define main findproof_main
#endif
#include "atp_cli/main.c"
#ifdef FINDPROOF_LIB
#undef main
#endif
// Problem features phi(p) and the static gate replica: after main.c, whose
// SCHEDULE[] they read (main.c declares the CLI entry).
#include "atp_cli/problem_features.c"
#include "atp_cli/lane_gates.c"
#endif
