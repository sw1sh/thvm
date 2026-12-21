// test_atp_avatar.c - AVATAR refutations under FindProof --proof, checked by
// CheckProof (tools/proof_check.c).
//
// Each problem of tests/atp/data/avatar/ is refuted by the superposition
// lane's sup-av attempt (AVATAR on, first-negative selection) only through
// the guard theory: the proof prints avatar_definition,
// avatar_component_clause, avatar_split_clause and avatar_contradiction_clause
// records and closes with avatar_sat_refutation over an unsatisfiable core
// of the split and refutation clauses.  CheckProof must verify every step:
// the SAT refutation propositionally (the CDCL solver), a split clause from
// its original and the definitions, and a definition whose body mentions a
// Skolem constant of the negated conjecture (skolem_split.p; CheckProof
// abstained on such definitions before).  many_components.p needs more
// than the 256 guards the bitset layer had; incremental.p a guard theory
// the old node-budgeted DPLL could not close.  The three run again under
// THVM_FOL_VAVATAR=1, Vampire's component names, SAT solver and model
// updates (src/vsat/), which must leave refutations CheckProof verifies;
// vampire_names.p checks the names and the first models themselves, and
// congruence.p the congruence closure conflicts of acc=on.
//
// Each run is a FindProof run in a forked child over the FindProof
// translation unit with its main renamed (FINDPROOF_LIB); the checker runs
// on the printed proof the same way.
#define FINDPROOF_LIB 1
#include "../../tools/thvm_atp_cli.c"

#include <unistd.h>

static int g_checks = 0;
static int g_fails  = 0;

static void check(int ok, const char *name, const char *what) {
  g_checks++;
  if (!ok) {
    g_fails++;
    printf("  FAIL %s: %s\n", name, what);
  }
}

static char g_out[1 << 20];
static int  g_keep_stderr = 0;

// Read fd to EOF into g_out.
static void slurp(int fd) {
  size_t n = 0;
  for (;;) {
    char sink[4096];
    ssize_t r = read(fd, sink, sizeof sink);
    if (r <= 0) {
      break;
    }
    size_t keep = (size_t)r;
    if (keep > sizeof g_out - 1 - n) {
      keep = sizeof g_out - 1 - n;
    }
    memcpy(g_out + n, sink, keep);
    n += keep;
  }
  g_out[n] = '\0';
}

// FindProof ARGV... in a forked child (argv[0] included), stdout into g_out.
static void run_findproof(int argc, char **argv) {
  g_out[0] = '\0';
  int fd[2];
  if (pipe(fd) != 0) {
    return;
  }
  fflush(stdout);
  fflush(stderr);
  pid_t pid = fork();
  if (pid == 0) {
    close(fd[0]);
    dup2(fd[1], 1);
    if (g_keep_stderr) {
      dup2(fd[1], 2);
    } else {
      int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) {
        dup2(dn, 2);
      }
    }
    int rc = findproof_main(argc, argv);
    fflush(stdout);
    _exit(rc);
  }
  close(fd[1]);
  slurp(fd[0]);
  close(fd[0]);
  if (pid > 0) {
    waitpid(pid, NULL, 0);
  }
}

static void data_path(const char *file, char *path, size_t cap) {
  const char *src = __FILE__;
  const char *slash = strrchr(src, '/');
  int dirlen = (slash != NULL) ? (int)(slash - src) : 1;
  snprintf(path, cap, "%.*s/data/%s", dirlen, (slash != NULL) ? src : ".", file);
}

static void verify_proof(const char *file);

static void test_problem(const char *file, const char *want) {
  char path[1024];
  data_path(file, path, sizeof path);
  // The sup lane's flags (tools/atp_cli/main.c SCHEDULE[]) in this
  // process: --lane would re-exec argv[0].
  char *fp[] = {(char *)"FindProof", (char *)"--szs", (char *)"--proof",
                (char *)"--wall=20", (char *)"--fof-sup=1",
                (char *)"--fof-sup-only=sup-av", path};
  run_findproof(7, fp);
  char what[512];
  char status[64];
  snprintf(status, sizeof status, "SZS status %s", want);
  snprintf(what, sizeof what, "want %s with a proof, got:\n%.300s", want, g_out);
  check(strstr(g_out, status) != NULL && strstr(g_out, "SZS output end Proof") != NULL,
        file, what);
  check(strstr(g_out, "avatar_sat_refutation") != NULL &&
            strstr(g_out, "avatar_split_clause") != NULL &&
            strstr(g_out, "avatar_component_clause") != NULL,
        file, "the proof is not an AVATAR refutation");
  verify_proof(file);
}

// CheckProof on the proof in g_out.
static void verify_proof(const char *file) {
  char what[512];
  const char *a = strstr(g_out, "% SZS output start");
  const char *b = strstr(g_out, "% SZS output end");
  if (a == NULL || b == NULL) {
    return;
  }
  b = strchr(b, '\n');
  char tmp[] = "/tmp/test_atp_avatar_XXXXXX";
  int fd = mkstemp(tmp);
  if (fd < 0) {
    check(0, file, "mkstemp failed");
    return;
  }
  size_t len = (b != NULL) ? (size_t)(b + 1 - a) : strlen(a);
  check(write(fd, a, len) == (ssize_t)len, file, "short write");
  close(fd);
  // Named CheckProof: the strict ProoVer profile, which verifies the
  // leaves against the problem file.
  char *cp[] = {(char *)"CheckProof", (char *)"--szs", tmp};
  run_findproof(3, cp);
  unlink(tmp);
  snprintf(what, sizeof what, "want VerifiedGood from CheckProof, got:\n%.300s", g_out);
  check(strstr(g_out, "SZS status VerifiedGood") != NULL, file, what);
}

// Vampire's names: the negated conjecture's three ground negative
// components are named last literal first (~1 for ~r(c)), the first model
// selects ~1 alone, and each branch refutation moves to the next literal,
// with the refuted literal's complement (aac=ground) selected.
static void test_vampire_names(void) {
  char path[1024];
  data_path("avatar/vampire_names.p", path, sizeof path);
  char *fp[] = {(char *)"FindProof", (char *)"--szs", (char *)"--wall=20",
                (char *)"--fof-sup=1", (char *)"--fof-sup-only=sup-av", path};
  setenv("THVM_FOL_TRACE_GIVEN", "1", 1);
  g_keep_stderr = 1;
  run_findproof(6, fp);
  g_keep_stderr = 0;
  unsetenv("THVM_FOL_TRACE_GIVEN");
  char what[512];
  snprintf(what, sizeof what, "want Unsatisfiable, got:\n%.300s", g_out);
  check(strstr(g_out, "SZS status Unsatisfiable") != NULL, "vampire_names.p", what);
  const char *split = strstr(g_out, "[TG] split: ");
  const char *first = strstr(g_out, "[TG] recomputeModel: +:");
  check(split != NULL && strncmp(split, "[TG] split: ~3 ~2 ~1\n", 21) == 0,
        "vampire_names.p", "the split clause is not ~1 | ~2 | ~3 named last literal first");
  check(first != NULL && strncmp(first, "[TG] recomputeModel: +: ~1\n", 27) == 0,
        "vampire_names.p", "the first model does not select ~1 alone");
  check(strstr(g_out, "[TG] proved: ~1\n[TG] recomputeModel: +: 1 ~2\n[TG] recomputeModel: -: ~1\n") != NULL,
        "vampire_names.p", "refuting ~1 does not move the model to 1, ~2");
  check(strstr(g_out, "[TG] proved: ~2\n[TG] recomputeModel: +: 2 ~3\n[TG] recomputeModel: -: ~2\n") != NULL,
        "vampire_names.p", "refuting ~2 does not move the model to 2, ~3");
}

static void test_wide_replay(void) {
  PcParse scope;
  Term split = 0, matrix = 0, clauses[129] = {0};
  for (int i = 0; i < 128; i++) {
    char text[96];
    snprintf(text, sizeof text, "g%d <=> ! [X] : (p%d(X))", i, i);
    clauses[i + 1] = pc_parse_formula(text, &scope);
    snprintf(text, sizeof text, "g%d", i);
    Term name = pc_parse_formula(text, &scope);
    Term lit = pc_strip_forall(term_ctr_at(clauses[i + 1], 1u));
    lit = thvm_rename_vars(lit, (u32)i);
    matrix = i ? fol_mk_or(lit, matrix) : lit;
    split = i ? fol_mk_or(split, name) : name;
    if (i == 31 || i == 32 || i == 63 || i == 64 || i == 127) {
      clauses[0] = matrix;
      check(pc_avatar_split_matches(clauses, i + 2, split), "wide split",
            "each reordered component has its own variable");
      check(!pc_avatar_split_matches(clauses, i + 1, split), "wide split",
            "each split name needs its definition");
      clauses[0] = fol_mk_or(lit, matrix);
      check(!pc_avatar_split_matches(clauses, i + 2, split), "wide split",
            "one extra repeated literal must block the match");
    }
  }
  Term guard = pc_parse_formula("g", &scope);
  Term body = pc_close(matrix);
  Term both[2] = {guard, body};
  Term definition = term_new_ctr(PC_LAB_IFF, both, 2u);
  check(pc_avatar_component_matches(definition, fol_mk_or(fol_mk_not(guard), matrix)),
        "wide component", "a long guarded disjunction can be reordered");
  check(!pc_avatar_component_matches(definition, fol_mk_or(guard, matrix)),
        "wide component", "the guard cannot be positive");
}

static void test_wide_resolution(void) {
  PcParse scope;
  Term a = pc_parse_formula("p(X,h(Y))", &scope);
  Term b = pc_parse_formula("~p(g(X),h(Y))", &scope);
  Term x = pc_parse_formula("tail(X,Y)", &scope);
  Term y = pc_parse_formula("tail(X,Y)", &scope);
  Term out = pc_parse_formula("tail(X,Y)", &scope);
  Term bad = out;
  Term weak = out;
  Term flip = pc_parse_formula("tail(X,Y) | r50(g(Y),X)", &scope);
  b = fol_mk_or(b, y);
  for (int i = 0; i < 80; i++) {
    char text[64];
    snprintf(text, sizeof text, "r%d(X,Y)", i);
    Term lit = pc_parse_formula(text, &scope);
    a = fol_mk_or(a, lit);
    snprintf(text, sizeof text, "r%d(g(X),Y)", i);
    Term val = pc_parse_formula(text, &scope);
    out = fol_mk_or(val, out);
    bad = fol_mk_or(i == 41 ? pc_parse_formula("r41(g(X),X)", &scope) : val, bad);
    weak = fol_mk_or(i == 50 ? term_ctr_at(flip, 1u) : val, weak);
  }
  check(pc_wide_resolve(a, b, out) && pc_wide_resolve(b, a, out), "wide resolvent",
        "the two X variables live in different banks");
  check(!pc_wide_resolve(a, b, bad), "wide resolvent",
        "the child variables stay rigid across all the matches");
  check(!pc_wide_resolve(a, b, weak), "wide resolvent",
        "a permuted pair in one literal needs the same substitution");
  Term dup = fol_mk_or(b, pc_parse_formula("r41(g(X),Y)", &scope));
  check(pc_wide_resolve(a, dup, out) && !pc_wide_resolve(a, dup, weak), "wide resolvent",
        "the same instance may cover repeated literals in both parents");
  Term more = fol_mk_or(b, pc_parse_formula("r41(g(Y),Y)", &scope));
  check(!pc_wide_resolve(a, more, out), "wide resolvent",
        "an incompatible occurrence cannot be identified with the first");
  Term eq = pc_parse_formula("s(X) = t(X)", &scope);
  Term neg = pc_parse_formula("t(a) != s(a)", &scope);
  Term no = pc_parse_formula("t(b) != s(a)", &scope);
  Term empty = pc_parse_formula("$false", &scope);
  check(pc_wide_resolve(eq, neg, empty) && !pc_wide_resolve(eq, no, empty),
        "resolution", "swapping the sides of an equation keeps the same term bindings");
  Term wrong = fol_mk_or(pc_parse_formula("p(g(X),h(Y))", &scope), x);
  check(!pc_wide_resolve(a, wrong, out), "wide resolvent", "same sign at the pivot");
  check(!pc_wide_resolve(a, b, term_ctr_at(out, 1u)), "wide resolvent",
        "every remaining occurrence must be matched");
  Term c = pc_parse_formula("~p(g(X),h(Y)) | tail(Y,X)", &scope);
  check(!pc_wide_resolve(a, c, out), "wide resolvent",
        "variables of the second premise persist into the child");
  Term cyc = pc_parse_formula("~p(g(X),h(X)) | tail(X,Y)", &scope);
  check(!pc_wide_resolve(a, cyc, out), "wide resolvent",
        "the second premise cannot identify rigid variables");
}

static void test_guarded_unit(void) {
  PcParse scope;
  Term unit = pc_parse_formula("p(U,V) | ~ga", &scope);
  Term body = pc_parse_formula("~p(X,Y) | ~gb", &scope);
  Term good = pc_parse_formula("~gb | ~ga", &scope);
  Term bad  = pc_parse_formula("~gb | ~ga", &scope);
  Term miss = pc_parse_formula("~ga", &scope);
  for (int i = 0; i < 80; i++) {
    char text[64];
    snprintf(text, sizeof text, "q%d(X,Y)", i);
    Term lit = pc_parse_formula(text, &scope);
    body = fol_mk_or(lit, body);
    good = fol_mk_or(good, lit);
    miss = fol_mk_or(miss, lit);
    bad = fol_mk_or(bad, i == 63 ? pc_parse_formula("q63(X,X)", &scope) : lit);
  }
  check(pc_guard_entails((Term[]){unit, body}, 2, good) == PC_VALID &&
        pc_guard_entails((Term[]){body, unit}, 2, good) == PC_VALID, "guarded resolution",
        "resolve a guarded unit against a long clause in either order");
  check(pc_guard_entails((Term[]){unit, body}, 2, miss) == PC_UNKNOWN, "guarded resolution",
        "the guard of the non-unit clause cannot disappear");
  PcGuardSplit a = {0}, b = {0}, c = {0}, d = {0};
  check(pc_guard_split(unit, &a) && pc_guard_split(body, &b) && pc_guard_split(good, &c) &&
        pc_guard_split(bad, &d) && pc_guard_resolve_unit(&a, &b, &c), "guarded resolution",
        "one joint renaming covers the entire residue");
  check(!pc_guard_resolve_unit(&a, &b, &d), "guarded resolution",
        "a repeated variable cannot match two distinct variables");
  a.lit[0] = pc_parse_formula("p(U,U)", &scope);
  check(!pc_guard_resolve_unit(&a, &b, &c), "guarded resolution",
        "mere unification could require an absent substitution in the residue");
  a.lit[0] = pc_parse_formula("~p(U,V)", &scope);
  check(!pc_guard_resolve_unit(&a, &b, &c), "guarded resolution",
        "complementary signs are required");
  a.lit[0] = pc_parse_formula("p(U,V)", &scope);
  a.taut = 1u;
  check(!pc_guard_resolve_unit(&a, &b, &c), "guarded resolution",
        "a tautological parent cannot supply a unit");
}

static void test_component_replay(void) {
  thvm_init();
  PcParse scope;
  Term def = pc_parse_formula("g <=> ! [X,Y] : (f(X,Y) = X)", &scope);
  Term component = pc_parse_formula("~g | f(A,B) = A", &scope);
  Term swapped = pc_parse_formula("~g | f(A,B) = B", &scope);
  Term source = pc_parse_formula("f(B,A) = B | ~h | ~k", &scope);
  Term split = pc_parse_formula("~k | g | ~h", &scope);
  Term missing_guard = pc_parse_formula("g | ~k", &scope);
  Term open_def = pc_parse_formula("g <=> f(X,Y) = X", &scope);
  Term open_source = pc_parse_formula("f(A,B) = A", &scope);
  Term unit_name = pc_parse_formula("g", &scope);

  check(pc_avatar_component_matches(def, component), "component replay",
        "the definition entails its guarded component");
  check(!pc_avatar_component_matches(def, swapped), "component replay",
        "a variable occurrence must agree with the definition");
  check(pc_avatar_split_matches((Term[]){source, def}, 2, split), "split replay",
        "the single component and its definition entail the named split");
  check(!pc_avatar_split_matches((Term[]){source, def}, 2, missing_guard), "split replay",
        "the split cannot drop an assumption");
  check(!pc_avatar_split_matches((Term[]){open_source, open_def}, 2, unit_name), "split replay",
        "a definition with an open body skips direct replay");

  Term first = pc_parse_formula("g <=> ! [X] : p(X)", &scope);
  Term second = pc_parse_formula("h <=> ! [X] : q(X)", &scope);
  Term disjoint = pc_parse_formula("p(A) | q(B) | ~k", &scope);
  Term shared = pc_parse_formula("p(A) | q(A) | ~k", &scope);
  Term named = pc_parse_formula("~k | h | g", &scope);
  Term exists = pc_parse_formula("h <=> ? [X] : q(X)", &scope);
  check(pc_avatar_split_matches((Term[]){second, disjoint, first}, 3, named), "split replay",
        "distinct components can bind variables with the same spelling");
  check(!pc_avatar_split_matches((Term[]){shared, first, second}, 3, named), "split replay",
        "components cannot share a source variable");
  check(!pc_avatar_split_matches((Term[]){disjoint, first, exists}, 3, named), "split replay",
        "the component bodies must be universal clauses");

  Term again = pc_parse_formula("p(A) | p(B) | q(C) | ~k", &scope);
  Term bound = pc_parse_formula("p(A) | p(B) | q(B) | ~k", &scope);
  Term reused = pc_parse_formula("p(A) | p(A) | q(C) | ~k", &scope);
  Term other = pc_parse_formula("p(A) | ~p(B) | q(C) | ~k", &scope);
  Term guardless = pc_parse_formula("g | h", &scope);
  check(pc_avatar_split_matches((Term[]){again, first, second}, 3, named), "split replay",
        "two independent variants can share one split name");
  check(!pc_avatar_split_matches((Term[]){bound, first, second}, 3, named), "split replay",
        "a repeated predicate must form its own component");
  check(!pc_avatar_split_matches((Term[]){reused, first, second}, 3, named), "split replay",
        "two occurrences in the same component stay separate");
  check(!pc_avatar_split_matches((Term[]){other, first, second}, 3, named), "split replay",
        "the repeated component keeps its polarity");
  check(!pc_avatar_split_matches((Term[]){again, first, second}, 3, guardless), "split replay",
        "coalescing components cannot drop a ground guard");

  Term left  = pc_parse_formula("g <=> (a = b)", &scope);
  Term right = pc_parse_formula("h <=> (a != c)", &scope);
  Term mixed = pc_parse_formula("b = a | a != c | ~k", &scope);
  Term both  = pc_parse_formula("b = a | c != a | ~k", &scope);
  Term sign  = pc_parse_formula("b = a | c = a | ~k", &scope);
  Term dup   = pc_parse_formula("b = a | b = a | ~k", &scope);
  check(pc_avatar_split_matches((Term[]){left, right, mixed}, 3, named), "split replay",
        "ground equations orient independently");
  check(pc_avatar_split_matches((Term[]){left, right, both}, 3, named), "split replay",
        "both ground pivots can be reversed");
  check(!pc_avatar_split_matches((Term[]){left, right, sign}, 3, named), "split replay",
        "reversing a disequality must preserve its sign");
  check(!pc_avatar_split_matches((Term[]){left, right, dup}, 3, named), "split replay",
        "the same signed literal cannot discharge two different components");

  Term pair = pc_parse_formula("g <=> ! [X,Y] : (X = Y | p(X) | f(X,Y) != a)", &scope);
  Term reverse = pc_parse_formula("~g | B = A | p(A) | a != f(A,B)", &scope);
  Term conflict = pc_parse_formula("~g | B = A | p(B) | a != f(A,B)", &scope);
  Term sign_flip = pc_parse_formula("~g | B = A | p(A) | a = f(A,B)", &scope);
  Term directed = pc_parse_formula("~g | X = Y | p(X) | f(X,Y) != a", &scope);
  check(!pc_clause_variant(directed, reverse), "component replay",
        "orientation remains significant in ordinary clausification");
  check(pc_avatar_component_matches(pair, reverse), "component replay",
        "a reversed pivot can undo a prior variable alignment");
  check(!pc_avatar_component_matches(pair, conflict), "component replay",
        "the same variable renaming must work for all literals");
  check(!pc_avatar_component_matches(pair, sign_flip), "component replay",
        "symmetric equality preserves the sign of a pivot");

  Term side = pc_parse_formula("h <=> ! [X] : (b != f(X,X))", &scope);
  Term several = pc_parse_formula("f(C,C) != b | B = A | a != f(A,B) | p(A) | ~k", &scope);
  Term overlap = pc_parse_formula("f(B,B) != b | B = A | a != f(A,B) | p(A) | ~k", &scope);
  Term altered = pc_parse_formula("f(C,D) != b | B = A | a != f(A,B) | p(A) | ~k", &scope);
  check(pc_avatar_split_matches((Term[]){pair, side, several}, 3, named), "split replay",
        "independent variable components can reverse several pivots");
  check(!pc_avatar_split_matches((Term[]){pair, side, overlap}, 3, named), "split replay",
        "reversing a pivot cannot join disjoint variable scopes");
  check(!pc_avatar_split_matches((Term[]){pair, side, altered}, 3, named), "split replay",
        "a repeated variable cannot match two different arguments");

  Term matrix = pc_strip_forall(term_ctr_at(def, 1));
  Term big = term_ctr_at(matrix, 0);
  for (int i = 0; i < 7; i++) {
    Term args[2] = {big, big};
    big = term_new_ctr(term_ext(big), args, 2u);
  }
  Term sides[2] = {big, term_ctr_at(matrix, 1)};
  Term equation = term_new_ctr(PC_LAB_EQ, sides, 2u);
  check(pc_clause_variant(equation, equation), "split replay",
        "the variable limit counts distinct variables of the component");
}

// Vampire's acc=on: congruence closure on the ground units of the first
// model refutes the two branches of a = b | c = d before any inference,
// and the proof's theory_tautology_sat_conflict steps, the split clauses
// they give and the SAT refutation must check.  Without acc the engine
// refutes the branches by superposition.
static void test_congruence_closure(void) {
  char path[1024];
  data_path("avatar/congruence.p", path, sizeof path);
  char *fp[] = {(char *)"FindProof", (char *)"--szs", (char *)"--proof",
                (char *)"--wall=20", (char *)"--fof-sup=1",
                (char *)"--fof-sup-only=sup-av", path};
  for (u32 acc = 0; acc < 2u; acc++) {
    setenv("THVM_FOL_VAVATAR", acc ? "1:acc=on" : "1", 1);
    run_findproof(7, fp);
    char what[512];
    snprintf(what, sizeof what, "acc=%u: want Unsatisfiable, got:\n%.300s", acc, g_out);
    check(strstr(g_out, "SZS status Unsatisfiable") != NULL &&
              strstr(g_out, "SZS output end Proof") != NULL,
          "congruence.p", what);
    check((strstr(g_out, "theory_tautology_sat_conflict") != NULL) == (acc == 1u), "congruence.p",
          "the congruence closure conflicts appear exactly under acc=on");
    verify_proof("congruence.p");
  }
  unsetenv("THVM_FOL_VAVATAR");
}

// Sparse guard ids. Only g7, (~g7 | g5) and ~g5 are needed.
// A discarded record also mentions the live guard g5.
static void test_core_deletion(void) {
  CnfState s = {0};
  s.n_guards   = 32u;
  s.asets.data = (u32[]){7u, 5u, 0u, 31u};
  s.asets.off  = (u32[]){0u, 0u, 1u, 2u, 3u};
  s.asets.len  = (u32[]){0u, 1u, 1u, 1u, 1u};
  s.n_split    = 4u;
  s.split_pos  = (u32[]){3u, 1u, 4u, 2u};
  s.split_neg  = (u32[]){0u, 0u, 2u, 1u};
  s.n_refut    = 1u;
  s.refut_mask = (u32[]){2u};
  u8 *on = pp_avatar_core(&s);
  check(on != NULL && !on[0] && on[1] && !on[2] && on[3] && on[4],
        "core deletion", "keep exactly the three necessary records");
  Cdcl *sat = cdcl_new();
  u32 n = s.n_split + s.n_refut;
  CdclLit lits[3];
  int ok = sat != NULL && on != NULL;
  for (u32 v = 0u; ok && v < s.n_guards + n; v++) {
    ok = cdcl_new_var(sat) == v;
  }
  for (u32 c = 0u; ok && c < n; c++) {
    u32 k = pp_core_clause(&s, c, lits);
    lits[k++] = cdcl_lit(s.n_guards + c, 1u);
    ok = cdcl_add_clause(sat, lits, k);
  }
  check(ok, "core deletion", "selector setup");
  if (ok) {
    double end = g_pp_core_end;
    g_pp_core_end = 0.0;
    check(!pp_core_pin_unused(&s, sat, on, lits) && !sat->trail_n,
          "core deletion", "respect the expired minimization budget");
    g_pp_core_end = cli_wall_now() + PP_CORE_WALL;
    check(pp_core_pin_unused(&s, sat, on, lits), "core deletion", "pin unused variables");
    g_pp_core_end = end;
    check(sat->nlevels == 0u && sat->trail_n == 32u &&
          sat->assign[0] == 0 && sat->assign[31] == 0 &&
          sat->assign[5] < 0 && sat->assign[7] < 0,
          "core deletion", "fix only guards outside the retained records");
    check(sat->assign[32] == 0 && sat->assign[34] == 0 &&
          sat->assign[33] < 0 && sat->assign[35] < 0 && sat->assign[36] < 0,
          "core deletion", "keep retained selectors available for deletion");
  }
  cdcl_free(sat);
  free(on);
  s.n_refut = 0u;
  on = pp_avatar_core(&s);
  check(on == NULL, "core deletion", "removing the refutation leaves a model");
  free(on);
}

static void test_core_propagation(void) {
  // A, A => B, A => C, ~(B & C). Both branches use the first guard.
  CnfState s = {0};
  s.n_guards   = 3u;
  s.asets.data = (u32[]){0u, 1u, 2u, 0u, 1u, 0u, 2u, 1u, 2u};
  s.asets.off  = (u32[]){0u, 0u, 1u, 2u, 3u, 5u, 7u};
  s.asets.len  = (u32[]){0u, 1u, 1u, 1u, 2u, 2u, 2u};
  s.n_split    = 3u;
  s.split_pos  = (u32[]){1u, 2u, 3u};
  s.split_neg  = (u32[]){0u, 1u, 1u};
  s.n_refut    = 1u;
  s.refut_mask = (u32[]){6u};
  CdclLit failed[6], lits[3], queue[6];
  for (u32 i = 0u; i < 6u; i++) {
    failed[i] = cdcl_lit(3u + i, 0);
  }
  g_pp_core_end = cli_wall_now() + PP_CORE_WALL;
  check(pp_core_matching(&s, failed, 4u, lits, queue),
        "core matching", "both paths reach the unmatched record");
  g_pp_core_end = 0.0;
  check(!pp_core_matching(&s, failed, 4u, lits, queue),
        "core matching", "respect the expired minimization budget");
  u8 *on = pp_avatar_core(&s);
  check(on && on[0] && on[1] && on[2] && on[3], "core propagation", "keep both branches");
  free(on);
  for (u32 omit = 0u; omit < 4u; omit++) {
    Cdcl *sat = cdcl_new();
    int ok = sat != NULL;
    for (u32 g = 0u; ok && g < s.n_guards; g++) {
      ok = cdcl_new_var(sat) == g;
    }
    for (u32 c = 0u; ok && c < 4u; c++) {
      if (c != omit) {
        CdclLit lits[2];
        u32 n = pp_core_clause(&s, c, lits);
        ok = cdcl_add_clause(sat, lits, n);
      }
    }
    check(ok && cdcl_solve(sat, NULL, 0u, 0u) == 1, "core propagation",
          "every single deletion has a model");
    cdcl_free(sat);
  }

  // A, ~A, B, B => C. The extra chain has no path into the conflict.
  s.split_pos  = (u32[]){1u, 2u, 3u};
  s.split_neg  = (u32[]){0u, 0u, 2u};
  s.refut_mask = (u32[]){1u};
  g_pp_core_end = cli_wall_now() + PP_CORE_WALL;
  check(!pp_core_matching(&s, failed, 4u, lits, queue),
        "core matching", "a private guard leaves a redundant record");
  // A, ~A, B, ~B. Each connected part has its own unmatched record.
  s.n_split    = 2u;
  s.n_refut    = 2u;
  s.refut_mask = (u32[]){1u, 2u};
  check(!pp_core_matching(&s, failed, 4u, lits, queue),
        "core matching", "two unmatched records require deletion tests");

  // A | B and ~A | B force B. B => C and ~(B & C) contradict it.
  // The initial learned conflict also cites A | ~B, which can be deleted.
  s.n_refut    = 1u;
  s.refut_mask = (u32[]){6u};
  s.n_split    = 5u;
  s.split_pos  = (u32[]){4u, 2u, 1u, 5u, 3u};
  s.split_neg  = (u32[]){0u, 1u, 2u, 0u, 2u};
  check(!pp_core_matching(&s, failed, 6u, lits, queue),
        "core matching", "cannot match five clauses with three guards");
  on = pp_avatar_core(&s);
  check(on && on[0] && on[1] && !on[2] && !on[3] && on[4] && on[5],
        "core propagation", "shrink a learned conflict to four necessary records");
  free(on);
}

int main(void) {
  test_core_propagation();
  test_core_deletion();
  test_problem("avatar/many_components.p", "Unsatisfiable");
  test_problem("avatar/incremental.p", "Unsatisfiable");
  test_problem("avatar/skolem_split.p", "Theorem");
  setenv("THVM_FOL_VAVATAR", "1", 1);
  test_problem("avatar/many_components.p", "Unsatisfiable");
  test_problem("avatar/incremental.p", "Unsatisfiable");
  test_problem("avatar/skolem_split.p", "Theorem");
  test_vampire_names();
  unsetenv("THVM_FOL_VAVATAR");
  test_congruence_closure();
  test_component_replay();
  test_wide_replay();
  test_wide_resolution();
  test_guarded_unit();
  printf("test_atp_avatar: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails != 0;
}
