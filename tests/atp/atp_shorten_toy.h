// A small problem for the tests of the proof shortener. Include it after
// tools/atp_shorten.c. The axiom is not one of the Sheffer axioms.
// Commutativity takes five rewrites, and every other lemma is cited twice.
typedef struct {
  const char *name;
  int         n, rule[6];
  const char *term[6];
} ToyRow;

enum { TOY_ROWS = 8, TOY_SCORE = 17 };

static const ToyRow toy[TOY_ROWS] = {
  {"A",  1, {0}, {"(ab)", "((bb)(aa))"}},
  {"L2", 5, {0, 1, 1, -1, -1, -1},
   {"(ab)", "((bb)(aa))", "(((aa)(aa))((bb)(bb)))", "((aa)((bb)(bb)))", "((aa)(bb))", "(ba)"}},
  {"L3", 2, {0, 2, 2}, {"((ab)c)", "((ba)c)", "(c(ba))"}},
  {"L4", 2, {0, 2, 2}, {"((ab)(cd))", "((ba)(cd))", "((ba)(dc))"}},
  {"L5", 2, {0, 4, 2}, {"((ab)(cd))", "((ba)(dc))", "((dc)(ba))"}},
  {"T1", 2, {0, 4, 2}, {"(((ab)(cd))e)", "(((ba)(dc))e)", "(e((ba)(dc)))"}},
  {"T2", 2, {0, 3, 5}, {"(((ab)c)((de)(fg)))", "((c(ba))((de)(fg)))", "((c(ba))((gf)(ed)))"}},
  {"T3", 2, {0, 5, 3}, {"(((ab)(cd))((ef)g))", "(((dc)(ba))((ef)g))", "(((dc)(ba))(g(fe)))"}},
};

// Load the proof. Each detour adds two useless rewrites to the first target.
static void toy_load(int detours) {
  memset(proof, 0, sizeof(proof));
  for (count = 1; count <= TOY_ROWS; count++) {
    const ToyRow *r = toy + count - 1;
    Chain        *c = proof + count;
    strcpy(c->name, r->name);
    c->n = r->n;
    for (int j = 0; j <= r->n; j++) {
      parse(r->term[j], c->t + j);
      c->rule[j] = r->rule[j];
    }
  }
  axiom[0] = toy->term[0];
  axiom[1] = toy->term[1];
  for (int i = 0; i < 3; i++) {
    const ToyRow *r = toy + TOY_ROWS - 3 + i;
    sheffer[i].lhs = r->term[0];
    sheffer[i].rhs = r->term[r->n];
  }
  Chain *c = proof + lookup("T1");
  for (int k = 0; k < detours; k++) {
    memmove(c->t + 2, c->t, (c->n + 1) * sizeof(Term));
    memmove(c->rule + 2, c->rule, (c->n + 1) * sizeof(int));
    c->t[1].n = 0;
    parse("(((ba)(cd))e)", c->t + 1);
    c->rule[1] = c->rule[2] = 2;
    c->n += 2;
  }
  // The search over pass orders leaves out the slow escapes for this axiom.
  wolfram = 1;
  check_chains();
  check_problem();
}

static int toy_score(void) {
  int n = 0;
  for (int h = 2; h < count; h++) {
    n += proof[h].n;
  }
  return n;
}

// The loaded proof in the format of the program.
static char *toy_text(int detours, size_t *size) {
  toy_load(detours);
  FILE *out = tmpfile();
  fflush(stdout);
  int old = dup(STDOUT_FILENO);
  require(out && old >= 0 && dup2(fileno(out), STDOUT_FILENO) >= 0);
  emit();
  fflush(stdout);
  require(dup2(old, STDOUT_FILENO) >= 0 && !close(old));
  rewind(out);
  char *text = order_slurp(out, size);
  fclose(out);
  return text;
}

static OrderState toy_result;

// Run the program in a child process, load its result and return the number
// of rewrites, or -1 if the program fails. ARGV ends with NULL.
static int toy_run(char **argv, const char *text, size_t size) {
  int   argc = 0, status;
  FILE *out = tmpfile();
  require(out != NULL);
  while (argv[argc]) {
    argc++;
  }
  fflush(stdout);
  fflush(stderr);
  pid_t id = fork();
  require(id >= 0);
  if (!id) {
    OrderState in = {.text = (char *)text, .size = size};
    require(dup2(fileno(out), STDOUT_FILENO) >= 0);
    order_input(&in);
    exit(search_main(argc, argv));
  }
  require(waitpid(id, &status, 0) == id && WIFEXITED(status));
  free(toy_result.text);
  rewind(out);
  toy_result.text = order_slurp(out, &toy_result.size);
  fclose(out);
  if (WEXITSTATUS(status)) {
    return -1;
  }
  order_input(&toy_result);
  read_proof();
  check_problem();
  return toy_score();
}
