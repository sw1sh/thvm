// cnf_inert(t): cnf that leaves every application of the effect primitive PRI
// (THVM_PRIM_PRI: force a value, hand it to a WL callback) as it stands.  TNf
// reads back through it, so TMaterialize[TNf[step]] keeps the step's PRI for
// each wnf that runs the step, as it keeps an unfired ASSIGN.  A fatal caught
// inside clears WNF_HOLD_PRI in THVM_WL_RECOVER.
fn Term cnf_inert(Term term) {
  u8 held = WNF_HOLD_PRI;
  WNF_HOLD_PRI = 1;
  Term r = cnf(term);
  WNF_HOLD_PRI = held;
  return r;
}
