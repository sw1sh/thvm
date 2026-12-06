#ifndef THVM_PR_PROBLEM_H
#define THVM_PR_PROBLEM_H

#define PR_MAX_SYMS 512u
#define PR_MAX_VARS 128u
#define PR_MAX_EQNS 256u
#define PR_NAME_LEN 64u

typedef struct {
  char name[PR_NAME_LEN];
  u32  arity;
} PrSym;

// User symbols get labels PR_LABEL_BASE.. in declaration order; labels 1
// and 2 are ATP_RESERVED_LABEL_MIN_CONST / _MIN_CONST2 (the engine's FVI
// grounding constants, see thvm_atp_init) -- same convention as the WL
// encoder (encodeAtpTermInit pre-seeds cAtp1/cAtp2 and starts users at 3).
#define PR_LABEL_BASE 3u

typedef struct {
  char  path[1024];
  PrSym syms[PR_MAX_SYMS];
  u32   n_syms;
  char  vars[PR_MAX_VARS][PR_NAME_LEN];
  u32   n_vars;
  u32   weights[PR_MAX_SYMS + PR_LABEL_BASE];     // by label, label 0 unused
  u32   precedence[PR_MAX_SYMS + PR_LABEL_BASE];  // by label; higher = greater
  Term  eq_l[PR_MAX_EQNS], eq_r[PR_MAX_EQNS];
  u32   n_eqns;
  // Goal-derived seed per equation (spb=goal derivation tracking):
  // 1 on the tgt definitions naming CONJECTURE subterms and on the
  // conjecture-role units themselves (THVM_ATP_TGT_EQNS indices).  The
  // engine feed marks these via thvm_atp_mark_gd_next; zero-init (the
  // struct is a static) keeps everything else unseeded.
  u8    eq_gd[PR_MAX_EQNS];
  // Fresh definitional symbols introduced by pr_flatten_goal /
  // pr_tgt_transform: syms[fresh_sym_base .. fresh_sym_base +
  // n_fresh_syms).  The proof emitter sources axioms mentioning them
  // as introduced(definition) rather than file(...) -- a label-range
  // test, immune to user symbols that happen to spell sF*/sFlat*.
  u32   fresh_sym_base;
  u32   n_fresh_syms;
  // Definition provenance for the proof emitter: eq_def[e] is the fresh
  // label equation e DEFINES (0 = not a definition), and
  // sym_def_trace[label - PR_LABEL_BASE] the trace id the engine gave
  // that definition at the feed.  A tgt-folded conjecture unit can
  // have the very same shape (sF89(X1,X2) = b) -- only this identity
  // tells the defining record apart.
  u32   eq_def[PR_MAX_EQNS];
  u32   sym_def_trace[PR_MAX_SYMS];
  // needle (THVM_ATP_DRC_NEEDLE): eq_l/eq_r[0 .. n_orig_eqns) is the
  // pre-transform EQUATIONS block -- snapshotted in main() right after
  // pr_load_terms, before pr_tgt_transform / pr_flatten_goal /
  // pr_distrib_transform append any definitional equations.  Threaded
  // into the engine via thvm_atp_set_orig_axioms as the needle's
  // post-unfold instance-match targets.
  u32   n_orig_eqns;
  // Multi-goal CONCLUSION block (Waldmeister's parser keeps a
  // list_of_conclusions; -auto proves every goal in one run).
  // goal_l/goal_r stay the FIRST goal so all single-goal code paths
  // (signature walk, MNF gate, alignment tooling) read exactly what
  // they always read.
  Term  goals_l[64], goals_r[64];
  u32   n_goals;
  Term  goal_l, goal_r;
} PrProblem;

#endif
