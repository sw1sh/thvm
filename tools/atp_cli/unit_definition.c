// The clausal preprocessor recognizes a definition and substitutes
// its arguments. The proof-producing lanes expand one occurrence per
// call so every emitted step is a single ordinary rewrite.
typedef struct {
  Term lhs, rhs;
  int row;
} UnitDefinition;

// A changed child finishes this step. In particular two occurrences of
// the same application still get two separate justifications.
static Term unit_definition(const UnitDefinition *defs, u32 count, Term t, int *row) {
  enum { MAX_ARGS = 16 };
  if (term_tag(t) != TAG_CTR) {
    return t;
  }
  u32 n = term_ctr_n(t);
  if (!n || n > MAX_ARGS) {
    return t;
  }
  Term args[MAX_ARGS];
  for (u32 i = 0u; i < n; i++) {
    args[i] = term_ctr_at(t, i);
  }
  for (u32 i = 0u; i < n; i++) {
    args[i] = unit_definition(defs, count, args[i], row);
    if (*row) {
      return args[i] ? term_new_ctr(term_ext(t), args, n) : 0;
    }
  }
  for (u32 k = 0u; k < count; k++) {
    UnitDefinition r = defs[k];
    if (term_ext(r.lhs) == term_ext(t) && term_ctr_n(r.lhs) == n) {
      u32 vars[MAX_ARGS];
      for (u32 i = 0u; i < n; i++) {
        vars[i] = term_ext(term_ctr_at(r.lhs, i));
      }
      *row = r.row;
      return vpp_subst(r.rhs, vars, args, n);
    }
  }
  return t;
}
