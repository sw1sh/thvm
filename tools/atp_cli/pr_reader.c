// Label of `name[0..n)`, or 0 when unknown.
static u32 pr_sym_find(const PrProblem *pr, const char *s, size_t n) {
  for (u32 i = 0; i < pr->n_syms; i++) {
    if (strlen(pr->syms[i].name) == n &&
        memcmp(pr->syms[i].name, s, n) == 0) {
      return i + PR_LABEL_BASE;
    }
  }
  return 0u;
}

static int pr_var_find(const PrProblem *pr, const char *s, size_t n) {
  for (u32 i = 0; i < pr->n_vars; i++) {
    if (strlen(pr->vars[i]) == n && memcmp(pr->vars[i], s, n) == 0) {
      return (int)i;
    }
  }
  return -1;
}

// `name: ANY ANY -> ANY` -- one symbol declaration; arity = #ANY before ->.
static void pr_sig_line(PrProblem *pr, const char *body) {
  const char *colon = strchr(body, ':');
  if (colon == NULL) return;  // blank continuation
  const char *a = body;
  while (isspace((unsigned char)*a)) a++;
  const char *b = colon;
  while (b > a && isspace((unsigned char)b[-1])) b--;
  if (b == a) pr_die(pr, "empty symbol name", body);
  if (pr->n_syms >= PR_MAX_SYMS) pr_die(pr, "too many symbols", body);
  PrSym *sy = &pr->syms[pr->n_syms++];
  size_t n = (size_t)(b - a);
  if (n >= PR_NAME_LEN) pr_die(pr, "symbol name too long", a);
  memcpy(sy->name, a, n);
  sy->name[n] = '\0';
  const char *arrow = strstr(colon, "->");
  if (arrow == NULL) pr_die(pr, "signature line without ->", body);
  u32 ar = 0;
  for (const char *p = colon + 1; p + 2 < arrow; p++) {
    if (strncmp(p, "ANY", 3) == 0) { ar++; p += 2; }
  }
  sy->arity = ar;
}

// ORDERING content: "KBO", then `a=1, b=1, ...` weight pairs, then the
// `a > b > c` precedence chain (symbols in DESCENDING precedence).
static void pr_ord_line(PrProblem *pr, const char *body) {
  if (strstr(body, "LPO") != NULL) pr_die(pr, "LPO ordering unsupported", body);
  int is_chain = (strchr(body, '>') != NULL);
  int is_weights = !is_chain && (strchr(body, '=') != NULL);
  if (!is_chain && !is_weights) return;  // the "KBO" line
  u32 rank = 0;
  if (is_chain) {
    // count chain symbols first so the head gets the highest rank;
    // ranks sit above the reserved labels' 1/2 so the FVI minimal
    // constant stays precedence-minimal (the WL-encoder layout).
    for (const char *p = body; *p != '\0'; p++) {
      if (*p == '>') rank++;
    }
    rank += PR_LABEL_BASE;  // n separators = n+1 symbols, base offset
  }
  const char *p = body;
  while (*p != '\0') {
    while (*p != '\0' && !(isalnum((unsigned char)*p) || *p == '_')) p++;
    if (*p == '\0') break;
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_') n++;
    u32 lab = pr_sym_find(pr, p, n);
    if (lab == 0u) pr_die(pr, "ORDERING names unknown symbol", p);
    if (is_weights) {
      const char *q = p + n;
      while (*q == ' ') q++;
      if (*q != '=') pr_die(pr, "expected = in weight pair", p);
      pr->weights[lab] = (u32)strtoul(q + 1, (char **)&q, 10);
      p = q;
    } else {
      pr->precedence[lab] = rank--;
      p += n;
    }
  }
}

// `X1, X2, X3: ANY` -- variable names, in declaration order = fv ids.
static void pr_vars_line(PrProblem *pr, const char *body) {
  const char *colon = strchr(body, ':');
  const char *end = (colon != NULL) ? colon : body + strlen(body);
  const char *p = body;
  while (p < end) {
    while (p < end && !(isalnum((unsigned char)*p) || *p == '_')) p++;
    if (p >= end) break;
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_') n++;
    if (pr->n_vars >= PR_MAX_VARS) pr_die(pr, "too many variables", p);
    if (n >= PR_NAME_LEN) pr_die(pr, "variable name too long", p);
    memcpy(pr->vars[pr->n_vars], p, n);
    pr->vars[pr->n_vars][n] = '\0';
    pr->n_vars++;
    p += n;
  }
}

typedef enum {
  PR_SEC_NONE, PR_SEC_SIG, PR_SEC_ORD, PR_SEC_VARS,
  PR_SEC_EQNS, PR_SEC_CONCL, PR_SEC_OTHER,
} PrSec;

static const char *pr_text_line(const char *text, char *line, size_t cap) {
  size_t n = 0;
  while (n + 1 < cap && text[n] != '\0') {
    if (text[n++] == '\n') {
      break;
    }
  }
  memcpy(line, text, n);
  line[n] = '\0';
  return text + n;
}

static PrSec pr_line(PrProblem *pr, PrSec sec, const char *line,
                     void (*on_line)(PrProblem *, PrSec, const char *)) {
  const char *body = line;
  if (!isspace((unsigned char)line[0]) && line[0] != '\0') {
    if      (strncmp(line, "SIGNATURE", 9)  == 0) { sec = PR_SEC_SIG;   body = line + 9; }
    else if (strncmp(line, "ORDERING", 8)   == 0) { sec = PR_SEC_ORD;   body = line + 8; }
    else if (strncmp(line, "VARIABLES", 9)  == 0) { sec = PR_SEC_VARS;  body = line + 9; }
    else if (strncmp(line, "EQUATIONS", 9)  == 0) { sec = PR_SEC_EQNS;  body = line + 9; }
    else if (strncmp(line, "CONCLUSION", 10) == 0) { sec = PR_SEC_CONCL; body = line + 10; }
    else { return PR_SEC_OTHER; }
  }
  on_line(pr, sec, body);
  return sec;
}

static void pr_walk(PrProblem *pr, const char *text,
                    void (*on_line)(PrProblem *, PrSec, const char *)) {
  char line[8192];
  PrSec sec = PR_SEC_NONE;
  if (text != NULL) {
    while (*text != '\0') {
      text = pr_text_line(text, line, sizeof line);
      sec = pr_line(pr, sec, line, on_line);
    }
    return;
  }
#ifndef THVM_TPTP_EMBEDDED
  FILE *fp = fopen(pr->path, "r");
  if (fp == NULL) {
    pr_die(pr, PR_DIE_OPEN, NULL);
  }
  g_pr_walk_fp = fp;
  while (fgets(line, sizeof line, fp) != NULL) {
    sec = pr_line(pr, sec, line, on_line);
  }
  g_pr_walk_fp = NULL;
  fclose(fp);
#else
  pr_die(pr, "expected in-memory .pr text", NULL);
#endif
}

static void pr_header_line(PrProblem *pr, PrSec sec, const char *body) {
  switch (sec) {
    case PR_SEC_SIG:  pr_sig_line(pr, body);  break;
    case PR_SEC_ORD:  pr_ord_line(pr, body);  break;
    case PR_SEC_VARS: pr_vars_line(pr, body); break;
    default: break;
  }
}

// Phase 1 (before thvm_atp_init): signature + ordering + variables.
static void pr_load_header(const char *path, const char *text, PrProblem *pr) {
  memset(pr, 0, sizeof *pr);
  for (u32 i = 0; i < PR_MAX_SYMS; i++) {
    pr->sym_def_trace[i] = ATP_TRACE_NONE;
  }
  snprintf(pr->path, sizeof pr->path, "%s", path);
  pr_walk(pr, text, pr_header_line);
  if (pr->n_syms == 0u) pr_die(pr, "no SIGNATURE symbols", NULL);
  for (u32 i = 0; i < pr->n_syms; i++) {
    if (pr->weights[i + PR_LABEL_BASE] == 0u) {
      pr->weights[i + PR_LABEL_BASE] = 1u;  // WM default
    }
  }
  // Reserved FVI constants: KBO weight 1, precedence below every user
  // symbol (1 < 2 < PR_LABEL_BASE <= user chain ranks).
  pr->weights[1] = 1u;
  pr->weights[2] = 1u;
  pr->precedence[1] = 1u;
  pr->precedence[2] = 2u;
}

// Recursive-descent prefix-term parser: `name(arg,arg)` / `name` / var.
static const char *pr_term(PrProblem *pr, const char *s, Term *out) {
  while (*s == ' ') s++;
  size_t n = 0;
  while (isalnum((unsigned char)s[n]) || s[n] == '_') n++;
  if (n == 0) pr_die(pr, "expected identifier", s);
  int v = pr_var_find(pr, s, n);
  if (v >= 0) {
    *out = term_new_fvr((u32)v);
    return s + n;
  }
  u32 lab = pr_sym_find(pr, s, n);
  if (lab == 0u) pr_die(pr, "unknown symbol in term", s);
  const PrSym *sy = &pr->syms[lab - PR_LABEL_BASE];
  const char *p = s + n;
  Term kids[8];
  u32 k = 0;
  if (*p == '(') {
    p++;
    for (;;) {
      if (k >= 8u) pr_die(pr, "arity > 8", s);
      p = pr_term(pr, p, &kids[k]);
      k++;
      if (*p == ',') { p++; continue; }
      if (*p == ')') { p++; break; }
      pr_die(pr, "expected , or ) in term", p);
    }
  }
  if (k != sy->arity) pr_die(pr, "arity mismatch", s);
  *out = term_new_ctr(lab, (k > 0u) ? kids : NULL, k);
  return p;
}

// `lhs = rhs` -- both sides full terms, nothing but whitespace around them.
static void pr_eq_line(PrProblem *pr, const char *body, Term *l, Term *r) {
  const char *eq = strchr(body, '=');
  if (eq == NULL) pr_die(pr, "equation line without =", body);
  const char *p = pr_term(pr, body, l);
  while (*p == ' ') p++;
  if (p != eq) pr_die(pr, "junk before = in equation", p);
  p = pr_term(pr, eq + 1, r);
  while (*p == ' ' || *p == '\n' || *p == '\r') p++;
  if (*p != '\0') pr_die(pr, "junk after equation", p);
}

static void pr_terms_line(PrProblem *pr, PrSec sec, const char *body) {
  const char *p = body;
  while (isspace((unsigned char)*p)) p++;
  if (*p == '\0') return;
  if (sec == PR_SEC_EQNS) {
    if (pr->n_eqns >= PR_MAX_EQNS) pr_die(pr, "too many equations", body);
    pr_eq_line(pr, body, &pr->eq_l[pr->n_eqns], &pr->eq_r[pr->n_eqns]);
    pr->n_eqns++;
  } else if (sec == PR_SEC_CONCL) {
    if (pr->n_goals >= 64u) pr_die(pr, "too many CONCLUSION lines", body);
    pr_eq_line(pr, body, &pr->goals_l[pr->n_goals], &pr->goals_r[pr->n_goals]);
    if (pr->n_goals == 0u) {
      pr->goal_l = pr->goals_l[0];
      pr->goal_r = pr->goals_r[0];
    }
    pr->n_goals++;
  }
}

// Phase 2 (after thvm_atp_init, at the goal-dispatch site): the terms.
static void pr_load_terms(PrProblem *pr, const char *text) {
  pr_walk(pr, text, pr_terms_line);
  if (pr->n_eqns == 0u) pr_die(pr, "no EQUATIONS", NULL);
  if (pr->goal_l == 0)  pr_die(pr, "no CONCLUSION", NULL);
}
