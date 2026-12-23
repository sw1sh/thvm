// ===================================================================
// Higher-order superposition on simply typed lambda terms
// ===================================================================
//
// A given-clause search in the style of Vampire 5.1.2's higher-order mode
// (Inferences/HOL, Kernel/HOL) and of lambda-superposition: terms stay
// lambda terms, inferences unify them up to beta-eta conversion to a bounded
// depth, formulas inside terms are clausified when they surface, and
// variables of predicate type are instantiated. The caller builds the
// problem with hol_new, the term constructors and hol_input, runs
// hol_search, and reads the proof from the clause that ended it.
//
// docs/ATP/higher_order_search.md describes the calculus and the steps.

#include "hol.h"
#include "term.c"
#include "order.c"
#include "unify.c"
#include "clause.c"
#include "infer.c"
#include "search.c"
