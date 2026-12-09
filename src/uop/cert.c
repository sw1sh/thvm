// The index simplifier's certificate: while uop_cert_begin() has it on, each
// rewrite that uop_int_binary and uop_iwhere make is kept as a step, the node
// asked for (opcode and operands), the node given and the rule that fired.
// tests/atp/uop_rules/UOpCertificate.wl proves each step in TypeTheory
// (docs/research/certificate_replay.md).  The steps stay until the next
// uop_cert_begin(); a collection evacuates their nodes.
//
// The rule is the ID of tests/atp/uop_rules/IndexRules.wl that a return of
// index_simplify.c names through uop_rule(); a rewrite whose return names none
// is kept with a null rule.

typedef struct {
  u32         opcode;  // a UOP_I* opcode, or UOP_IWHERE
  Term        a, b, c; // the operands; c is IWHERE's else value
  Term        result;
  char const *rule;
} UopCertStep;

static char const  *uop_rule_fired;
static UopCertStep *uop_cert_steps;
static u32          uop_cert_len, uop_cert_cap;
static int          uop_cert_on;

// Names the rule of the rewrite a return makes. Its arguments are evaluated
// first, so the rewrites that build t keep their own rules.
fn Term uop_rule(char const *id, Term t) {
  uop_rule_fired = id;
  return t;
}

fn void uop_cert_begin(void) {
  uop_cert_len = 0;
  uop_cert_on  = 1;
}

fn void uop_cert_end(void) {
  uop_cert_on = 0;
}

fn void uop_cert_step(u32 opcode, Term a, Term b, Term c, Term result, char const *rule) {
  if (uop_cert_len == uop_cert_cap) {
    uop_cert_cap   = uop_cert_cap ? 2 * uop_cert_cap : 1024;
    uop_cert_steps = realloc(uop_cert_steps, uop_cert_cap * sizeof *uop_cert_steps);
  }
  uop_cert_steps[uop_cert_len++] = (UopCertStep){opcode, a, b, c, result, rule};
}
