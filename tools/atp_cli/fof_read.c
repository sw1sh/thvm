#define PC_NAME 192
#define PC_MAX_SYMS 60000
#define PC_MAX_RVARS 4096

// --- FOL label conventions (mirror src/fol/cnf.c; file-local there) --
#define PC_LAB_EQ    0u
#define PC_LAB_FALSE 90u
#define PC_LAB_TRUE  91u
#define PC_LAB_BASE  100u       // user predicate/function labels start here
#define PC_LAB_NOT   0xFFF0u
#define PC_LAB_AND   0xFFF1u
#define PC_LAB_OR    0xFFF2u
#define PC_LAB_IMP   0xFFF3u
#define PC_LAB_IFF   0xFFF4u
#define PC_LAB_ALL   0xFFF5u
#define PC_LAB_EX    0xFFF6u
#define PC_NOT_FOUND 0xFFFFFFFFu
// User labels live below the connectives; a signature past that range
// (the FOF front-end only: the 27MB BIO knowledge base has ~81k symbols)
// continues at PC_LAB_EXT, above the connectives, once the front-end
// has moved the Tseitin/Skolem families up (pc_sym_extend).
#define PC_LAB_EXT   0x10000u
#define PC_LOW_SYMS  ((int)(PC_LAB_NOT - PC_LAB_BASE))
#define PC_EXT_SYMS  (PC_LOW_SYMS + (int)(0x27000u - PC_LAB_EXT))

// ===================================================================
// symbol interning: predicate/function/constant name -> stable label
// ===================================================================

// Names are heap copies of any length: a fixed-width table truncated
// long names, and two symbols sharing a truncated prefix then shared
// one label.
static char **pc_sym = NULL;
static int    pc_nsyms = 0;
static int    pc_sym_cap = 0;
static int    pc_sym_limit = PC_MAX_SYMS;   // raised by pc_sym_extend

// Label of symbol index ix, and back (-1 for a non-user label).
static u32 pc_lab_of(int ix) {
  return (ix < PC_LOW_SYMS) ? PC_LAB_BASE + (u32)ix
                            : PC_LAB_EXT + (u32)(ix - PC_LOW_SYMS);
}
static int pc_ix_of(u32 lab) {
  if (lab >= PC_LAB_BASE && lab < PC_LAB_NOT) {
    int ix = (int)(lab - PC_LAB_BASE);
    return (ix < pc_nsyms) ? ix : -1;
  }
  if (lab >= PC_LAB_EXT && pc_nsyms > PC_LOW_SYMS &&
      lab - PC_LAB_EXT < (u32)(pc_nsyms - PC_LOW_SYMS))
    return PC_LOW_SYMS + (int)(lab - PC_LAB_EXT);
  return -1;
}
// Admit `n` symbols (the caller has moved every label family above
// pc_lab_of(n - 1)); 0 when n exceeds what the labels can hold.
static int pc_sym_extend(int n) {
  if (n <= pc_sym_limit) return 1;
  if (n > PC_EXT_SYMS) {
    return 0;
  }
  pc_sym_limit = n;
  return 1;
}
// Open-addressing index over pc_sym (slot = symbol index + 1, 0 empty).
#define PC_SYM_HT (1u << 19)   // load <= 0.5 at the extended symbol cap
_Static_assert(PC_MAX_SYMS <= PC_EXT_SYMS && PC_EXT_SYMS <= PC_SYM_HT / 2u,
               "the interning table must accommodate the extended signature");
static int pc_sym_ht[PC_SYM_HT];
static u32 pc_sym_slot[PC_EXT_SYMS];
// A numeric label can belong to a user symbol after the next load.
static u64 pc_vpp_symbols[(EXT_MASK + 1u) / 64u];

static u8 pc_vpp_introduced(u32 lab) {
  return lab <= EXT_MASK && ((pc_vpp_symbols[lab >> 6] >> (lab & 63u)) & 1u);
}
// Wide-functor encoding (pc_curry): on in the checker only, and the
// label of its application symbol once a formula used it.
static int pc_curry_on = 0;
static int pc_saw_object = 0;
static u32 pc_ap2_lab  = PC_NOT_FOUND;

static u32 pc_strhash_n(const char *s, size_t n) {
  u32 h = 2166136261u;
  for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 16777619u; }
  return h;
}
static u32 pc_strhash(const char *s) { return pc_strhash_n(s, strlen(s)); }
static int pc_sym_is(int ix, const char *name, size_t n) {
  return strncmp(pc_sym[ix], name, n) == 0 && pc_sym[ix][n] == '\0';
}
// A lane can only append symbols. An earlier probe can never have
// depended on a slot filled later, so dropping a suffix needs no rehash.
static void pc_sym_truncate(int n) {
  while (pc_nsyms > n) {
    int i = --pc_nsyms;
    u32 lab = pc_lab_of(i);
    if (lab <= EXT_MASK) {
      pc_vpp_symbols[lab >> 6] &= ~(1ull << (lab & 63u));
    }
    pc_sym_ht[pc_sym_slot[i]] = 0;
    free(pc_sym[i]);
  }
  fol_arith_truncate(pc_lab_of(n));
}

static void pc_sym_reset(void) {
  pc_sym_truncate(0);
  pc_saw_object = 0;
  pc_ap2_lab = PC_NOT_FOUND;
  memset(pc_vpp_symbols, 0, sizeof pc_vpp_symbols);
}

// Native sort-indexed equality predicate names emitted by tff_erase.c
// under --tff-guards=2 ("SortEncoding" -> "Native"), pre-interned into a
// contiguous label range at the start of tp_fof_load.
static char **g_te_native_eq = NULL;
static int    g_te_native_neq = 0;
static char **g_te_native_fun_name = NULL;
static int   *g_te_native_fun_eq = NULL;
static int    g_te_native_nfun = 0;

static void tff_native_reset(void) {
  for (int i = 0; i < g_te_native_neq; i++) {
    free(g_te_native_eq[i]);
  }
  free(g_te_native_eq);
  g_te_native_eq = NULL;
  g_te_native_neq = 0;
  for (int i = 0; i < g_te_native_nfun; i++) {
    free(g_te_native_fun_name[i]);
  }
  free(g_te_native_fun_name);
  free(g_te_native_fun_eq);
  g_te_native_fun_name = NULL;
  g_te_native_fun_eq = NULL;
  g_te_native_nfun = 0;
  fol_set_tyeq_range(0u, 0u);
}

static const char *tff_native_fun_eq_name(const char *fun_name) {
  if (fun_name == NULL || g_te_native_nfun <= 0) {
    return NULL;
  }
  for (int i = 0; i < g_te_native_nfun; i++) {
    if (g_te_native_fun_name[i] != NULL &&
        strcmp(g_te_native_fun_name[i], fun_name) == 0) {
      int eq_ix = g_te_native_fun_eq[i];
      if (eq_ix >= 0 && eq_ix < g_te_native_neq) {
        return g_te_native_eq[eq_ix];
      }
      return NULL;
    }
  }
  return NULL;
}
// Label of an already-seen name, or PC_NOT_FOUND (never interned).
static u32 pc_lookup_n(const char *name, size_t n) {
  for (u32 h = pc_strhash_n(name, n) & (PC_SYM_HT - 1u);; h = (h + 1u) & (PC_SYM_HT - 1u)) {
    int s = pc_sym_ht[h];
    if (s == 0) return PC_NOT_FOUND;
    if (pc_sym_is(s - 1, name, n)) return pc_lab_of(s - 1);
  }
}
static u32 pc_lookup(const char *name) { return pc_lookup_n(name, strlen(name)); }
// Intern a symbol.  Table full returns PC_NOT_FOUND and the caller
// fails the record: folding distinct symbols onto one label would let
// unrelated predicates unify.
static u32 pc_intern_n(const char *name, size_t n) {
  u32 h = pc_strhash_n(name, n) & (PC_SYM_HT - 1u);
  for (;; h = (h + 1u) & (PC_SYM_HT - 1u)) {
    int s = pc_sym_ht[h];
    if (s == 0) break;
    if (pc_sym_is(s - 1, name, n)) return pc_lab_of(s - 1);
  }
  if (pc_nsyms >= pc_sym_limit) return PC_NOT_FOUND;
  if (pc_nsyms >= pc_sym_cap) {
    int ncap = (pc_sym_cap == 0) ? 1024 : 2 * pc_sym_cap;
    if (ncap > pc_sym_limit) ncap = pc_sym_limit;
    char **ns = (char **)realloc(pc_sym, (size_t)ncap * sizeof(char *));
    if (ns == NULL) return PC_NOT_FOUND;
    pc_sym = ns;
    pc_sym_cap = ncap;
  }
  char *copy = strndup(name, n);
  if (copy == NULL) return PC_NOT_FOUND;
  pc_sym[pc_nsyms] = copy;
  pc_sym_slot[pc_nsyms] = h;
  pc_sym_ht[h] = pc_nsyms + 1;
  return pc_lab_of(pc_nsyms++);
}
static u32 pc_intern(const char *name) { return pc_intern_n(name, strlen(name)); }
// ===================================================================
// tokenizer (one record at a time)
// ===================================================================

enum {
  K_IDENT, K_VAR, K_LP, K_RP, K_LB, K_RB, K_COMMA, K_COLON,
  K_ALL, K_EX, K_NOT, K_AND, K_OR, K_IMP, K_IFF, K_EQ, K_NEQ,
  K_REVIMP, K_XOR, K_NAND, K_NOR, K_STR, K_OBJECT, K_EOF
};
// A token is a span of the lexed string: no copy, no length cap.  A
// K_STR span is the quoted atom's content (quotes excluded, backslash
// escapes kept as written).
typedef struct { int kind; u32 off; u32 len; } PcTok;

// Why the most recent pc_parse_formula failed (static text, first cause
// wins; NULL on success) -- the FOF front-end names it with the record.
static const char *pc_err = NULL;
static void pc_set_err(const char *why) { if (pc_err == NULL) pc_err = why; }

// The token buffer grows on demand (the Mizar/Coq-exported FOF sets
// carry single formulas of 150k tokens; a fixed cap rejected them).
static PcTok *pc_toks = NULL;
static u32    pc_toks_cap = 0;

static int pc_toks_reserve(u32 n) {
  if (n < pc_toks_cap) return 1;
  u32 ncap = (pc_toks_cap == 0u) ? 4096u : pc_toks_cap;
  while (ncap <= n) ncap *= 2u;
  PcTok *nt = (PcTok *)realloc(pc_toks, (size_t)ncap * sizeof(PcTok));
  if (nt == NULL) return 0;
  pc_toks = nt;
  pc_toks_cap = ncap;
  return 1;
}

static int pc_word_char(char c) {
  return c == '$' || c == '_' || isalnum((unsigned char)c);
}

// Distinct objects keep both quotes. The only escaped characters are
// quote and backslash, so each object has a unique token spelling.
static const char *pc_object_end(const char *s) {
  if (*s != '"') {
    return NULL;
  }
  while (*++s != '"') {
    if (*s < 32 || (unsigned char)*s > 126) {
      return NULL;
    }
    if (*s == '\\' && *++s != '\\' && *s != '"') {
      return NULL;
    }
  }
  return s;
}

// Lex `src` into pc_toks.  Returns the token count (a K_EOF token
// follows), or -1 on a bad character or allocation failure.
static int pc_lex(const char *src) {
  u32 n = 0;
  const char *s = src;
  while (*s) {
#ifdef THVM_TPTP_EMBEDDED
    if (((size_t)(s - src) & 0x3ffu) == 0u) {
      cli_fe_check("FOF lexing");
    }
#endif
    if (isspace((unsigned char)*s)) { s++; continue; }
    if (!pc_toks_reserve(n + 1u)) { pc_set_err("out of memory"); return -1; }
    PcTok *t = &pc_toks[n];
    const char *t0 = s;
    char c = *s;
    t->off = (u32)(s - src);
    t->len = 0;
    if (c == '(') { t->kind = K_LP;    s++; }
    else if (c == ')') { t->kind = K_RP;    s++; }
    else if (c == '[') { t->kind = K_LB;    s++; }
    else if (c == ']') { t->kind = K_RB;    s++; }
    else if (c == ',') { t->kind = K_COMMA; s++; }
    else if (c == ':') { t->kind = K_COLON; s++; }
    else if (c == '~' && s[1] == '&') { t->kind = K_NAND; s += 2; }
    else if (c == '~' && s[1] == '|') { t->kind = K_NOR;  s += 2; }
    else if (c == '~') { t->kind = K_NOT;   s++; }
    else if (c == '&') { t->kind = K_AND;   s++; }
    else if (c == '|') { t->kind = K_OR;    s++; }
    else if (c == '?') { t->kind = K_EX;    s++; }
    else if (c == '!') {
      if (s[1] == '=') { t->kind = K_NEQ; s += 2; }
      else             { t->kind = K_ALL; s += 1; }
    }
    else if (c == '=') {
      if (s[1] == '>') { t->kind = K_IMP; s += 2; }
      else             { t->kind = K_EQ;  s += 1; }
    }
    else if (c == '<') {
      if      (s[1] == '=' && s[2] == '>') { t->kind = K_IFF;    s += 3; }
      else if (s[1] == '=')                { t->kind = K_REVIMP; s += 2; }
      else if (s[1] == '~' && s[2] == '>') { t->kind = K_XOR;    s += 3; }
      else { pc_set_err("bad '<' connective"); return -1; }
    }
    else if (c == '"' && pc_curry_on) {
      const char *q = pc_object_end(s);
      if (q == NULL) {
        pc_set_err("invalid distinct object");
        return -1;
      }
      t->kind = K_OBJECT;
      t->len = (u32)(q + 1 - s);
      s = q + 1;
    }
    else if (c == '\'') {                      // 'quoted atom'
      const char *q = s + 1;
      while (*q && *q != '\'') q += (q[0] == '\\' && q[1] != '\0') ? 2 : 1;
      if (*q != '\'') { pc_set_err("unterminated quoted atom"); return -1; }
      t->kind = K_STR;
      t->off = (u32)(s + 1 - src);
      t->len = (u32)(q - (s + 1));
      s = q + 1;
    }
    else if (pc_word_char(c)) {
      while (*s && pc_word_char(*s)) s++;
      t->len = (u32)(s - t0);
      // TSTP: a variable starts with an uppercase letter.
      t->kind = isupper((unsigned char)c) ? K_VAR : K_IDENT;
    }
    else { pc_set_err("unlexable character"); return -1; }
    n++;
  }
  if (!pc_toks_reserve(n + 1u)) { pc_set_err("out of memory"); return -1; }
  pc_toks[n].kind = K_EOF;
  pc_toks[n].off = (u32)(s - src);
  pc_toks[n].len = 0;
  return (int)n;
}

// ===================================================================
// recursive-descent formula parser: tokens -> Term
// ===================================================================

// Variables: every quantifier binding gets a FRESH id, and an occurrence
// resolves to the innermost enclosing binder of its name (else to the
// record's free variable of that name).  Distinct binders therefore
// never share an id, so no downstream consumer -- the clausifier's
// binder-dropping Skolemizer, the matcher, the Skolem-shape check --
// can confuse a shadowed variable with its shadower (PRV001's
// ![X]..?[X] nest drew a false countermodel from exactly that).
// pc_vname keeps id -> source name for the most recent parse.
typedef struct {
  const char *src;
  PcTok *t;
  int    pos;
  int    ok;
  int    nv;        // ids allocated in this record
  int    nscope;    // binder stack depth
  int    nfree;     // free variables seen
  int    closed;    // no new variables: an unknown name fails the parse
#ifdef THVM_TPTP_EMBEDDED
  int    nest;
#endif
} PcParse;
static char **pc_vname = NULL;   // id -> name, pc_vname_cap slots
static int    pc_vname_cap = 0;
static int   *pc_scope_id = NULL;
static int    pc_scope_cap = 0;
static int   *pc_free_id = NULL;
static int    pc_free_cap = 0;
// 1 in the checker (binder-fresh ids); 0 keeps the name-keyed ids the
// FindProof FOF front-end was validated with (one id per NAME per
// record) -- the prover's behavior must not move with checker work.
// The checker's per-id tables stop at PC_MAX_RVARS; the name-keyed
// front-end has no variable cap (a Coq-exported record binds 1300).
static int  pc_fresh_binders = 0;

static int pc_grow_ints(int **a, int *cap, int need) {
  if (need < *cap) return 1;
  int ncap = (*cap == 0) ? 256 : *cap;
  while (ncap <= need) ncap *= 2;
  int *na = (int *)realloc(*a, (size_t)ncap * sizeof(int));
  if (na == NULL) return 0;
  *a = na;
  *cap = ncap;
  return 1;
}

static int pc_peek(PcParse *p) { return p->t[p->pos].kind; }
static PcTok *pc_cur(PcParse *p) { return &p->t[p->pos]; }
static const char *pc_tok_s(PcParse *p, const PcTok *t) { return p->src + t->off; }
static void pc_adv(PcParse *p) { p->pos++; }
static void pc_expect(PcParse *p, int kind) {
  if (pc_peek(p) == kind) pc_adv(p); else { pc_set_err("syntax"); p->ok = 0; }
}
static int pc_vname_is(int id, const char *name, u32 len) {
  return strncmp(pc_vname[id], name, len) == 0 && pc_vname[id][len] == '\0';
}
static int pc_newvar(PcParse *p, const char *name, u32 len) {
  if (p->closed || (pc_fresh_binders && p->nv >= PC_MAX_RVARS)) {
    pc_set_err("variable cap"); p->ok = 0; return 0;
  }
  if (p->nv >= pc_vname_cap) {
    int ncap = (pc_vname_cap == 0) ? 256 : 2 * pc_vname_cap;
    char **nn = (char **)realloc(pc_vname, (size_t)ncap * sizeof(char *));
    if (nn == NULL) { pc_set_err("out of memory"); p->ok = 0; return 0; }
    for (int i = pc_vname_cap; i < ncap; i++) nn[i] = NULL;
    pc_vname = nn;
    pc_vname_cap = ncap;
  }
  char *copy = (char *)realloc(pc_vname[p->nv], (size_t)len + 1u);
  if (copy == NULL) { pc_set_err("out of memory"); p->ok = 0; return 0; }
  memcpy(copy, name, len);
  copy[len] = '\0';
  pc_vname[p->nv] = copy;
  return p->nv++;
}
// Name-keyed id (the FindProof front-end's convention): one id per
// distinct name in the record, binders and occurrences alike.
static int pc_nameid(PcParse *p, const char *name, u32 len) {
  for (int i = 0; i < p->nv; i++)
    if (pc_vname_is(i, name, len)) return i;
  return pc_newvar(p, name, len);
}
static u32 pc_varid(PcParse *p, const char *name, u32 len) {
  if (!pc_fresh_binders) return (u32)pc_nameid(p, name, len);
  for (int i = p->nscope - 1; i >= 0; i--)
    if (pc_vname_is(pc_scope_id[i], name, len)) return (u32)pc_scope_id[i];
  for (int i = 0; i < p->nfree; i++)
    if (pc_vname_is(pc_free_id[i], name, len)) return (u32)pc_free_id[i];
  int id = pc_newvar(p, name, len);
  if (p->ok) {
    if (!pc_grow_ints(&pc_free_id, &pc_free_cap, p->nfree)) {
      pc_set_err("out of memory"); p->ok = 0; return 0;
    }
    pc_free_id[p->nfree++] = id;
  }
  return (u32)id;
}

static Term pc_formula(PcParse *p);   // fwd
static Term pc_unary(PcParse *p);     // fwd

// In the checker, f(t1, ..., tn) wider than a term node holds becomes
// the chain ap2:(...ap2:(wide:f/n, t1)..., tn), in records and problem
// alike (the checker's saturation leaves a wide node out, pc_term_wide).
// The encoding is injective on terms -- the arity is in the head's name,
// and ':' / '/' spell no identifier, the quoted spellings being refused
// (pc_curry_reserved) -- so every syntactic check reads it exactly.
// Entailment differs.  A model of the curried formulas is a model of the
// originals (read f off the chains), so a countermodel found through the
// encoding is real.  The converse must host the partial applications as
// domain elements, injectively, and a finite model can lack the room:
// X = a | X = b with four distinct binary residuals of a ternary f is
// satisfiable, its curried form is not.  A satisfiable Horn clause set
// has a one-element model or, by direct products, an infinite one, which
// hosts them all: a refutation through the encoding confirms a Horn set
// only (pc_curry_horn_ok). Predicate heads stay native for direct
// resolution and are excluded from wide-clause saturation. FindProof's
// FOF front end (pc_curry_on 0) keeps the application as one node: its
// term walkers rebuild any arity, its clausal pre-pass leaves wide
// clauses out, and its own currying (curry.c, arity > 8) runs on the
// Horn table of the unit encoding.
static int pc_curry_reserved_n(const char *name, size_t n) {
  return (n && name[0] == '\001') ||
         (n == 4 && memcmp(name, "ap2:", 4) == 0) ||
         (n >= 5 && memcmp(name, "wide:", 5) == 0);
}
static int pc_curry_reserved(const char *name) {
  return pc_curry_reserved_n(name, strlen(name));
}
static Term pc_curry(PcParse *p, const char *name, size_t nlen,
                     const Term *args, u32 n) {
  size_t hl = nlen + 32u;
  char *hn = (char *)malloc(hl);
  if (hn == NULL) { pc_set_err("out of memory"); p->ok = 0; return 0; }
  snprintf(hn, hl, "wide:%.*s/%u", (int)nlen, name, (unsigned)n);
  u32 head = pc_intern(hn), ap = pc_intern("ap2:");
  free(hn);
  if (head == PC_NOT_FOUND || ap == PC_NOT_FOUND) {
    pc_set_err("symbol cap");
    p->ok = 0;
    return 0;
  }
  pc_ap2_lab = ap;
  Term r = term_new_ctr(head, NULL, 0);
  for (u32 i = 0; i < n; i++) {
    Term kid[2] = { r, args[i] };
    r = term_new_ctr(ap, kid, 2u);
  }
  return r;
}
// A declared symbol name the encoding touches: reserved, or read wide
// somewhere (its checks abstain: the name no longer labels its uses).
static int pc_curry_name(const char *name) {
  if (pc_curry_reserved(name)) return 1;
  if (pc_ap2_lab == PC_NOT_FOUND) return 0;
  size_t nl = strlen(name);
  for (int i = 0; i < pc_nsyms; i++) {
    const char *s = pc_sym[i];
    if (strncmp(s, "wide:", 5) == 0 && strncmp(s + 5, name, nl) == 0 && s[5 + nl] == '/')
      return 1;
  }
  return 0;
}

#ifdef THVM_TPTP_EMBEDDED
static void pc_enter(PcParse *p) {
  if (++p->nest > 16384) {
    tp_giveup("FOF formula nesting exceeds the parser bound");
  }
  if ((p->pos & 0x3ffu) == 0u) {
    cli_fe_check("FOF parsing");
  }
}
#endif

// term := VAR | ident [ '(' term (',' term)* ')' ]
// Any arity: the argument list grows on the heap past its stack array;
// past REWRITE_MAX_ARITY the checker curries functions only (pc_curry).
#ifdef THVM_TPTP_EMBEDDED
static Term pc_term_body(PcParse *p, int atom_root);

static Term pc_term(PcParse *p, int atom_root) {
  pc_enter(p);
  Term t = pc_term_body(p, atom_root);
  p->nest--;
  return t;
}

static Term pc_term_body(PcParse *p, int atom_root) {
#else
static Term pc_term(PcParse *p, int atom_root) {
#endif
  if (pc_peek(p) == K_VAR) {
    PcTok *t = pc_cur(p);
    u32 id = pc_varid(p, pc_tok_s(p, t), t->len);
    pc_adv(p);
    return term_new_fvr(id);
  }
  if (pc_peek(p) == K_OBJECT) {
    PcTok name = *pc_cur(p);
    pc_adv(p);
    if (pc_peek(p) == K_LP ||
        (atom_root && pc_peek(p) != K_EQ && pc_peek(p) != K_NEQ)) {
      pc_set_err("distinct objects are constants");
      p->ok = 0;
      return 0;
    }
    // A nonprinting prefix is excluded from quoted-atom and definition
    // names. In particular '"a"' and "a" must have different labels.
    size_t len = (size_t)name.len + 1u;
    char *key = (char *)malloc(len);
    if (!key) {
      pc_set_err("out of memory");
      p->ok = 0;
      return 0;
    }
    key[0] = '\001';
    memcpy(key + 1, pc_tok_s(p, &name), name.len);
    u32 lab = pc_intern_n(key, len);
    free(key);
    if (lab == PC_NOT_FOUND) {
      pc_set_err("symbol cap");
      p->ok = 0;
      return 0;
    }
    pc_saw_object = 1;
    return term_new_ctr(lab, NULL, 0);
  }
  if (pc_peek(p) == K_IDENT || pc_peek(p) == K_STR) {
    PcTok name = *pc_cur(p);
    if (pc_curry_on && pc_peek(p) == K_STR &&
        pc_curry_reserved_n(pc_tok_s(p, &name), name.len)) {
      pc_set_err("quoted atom uses a reserved checker name");
      p->ok = 0;
      return 0;
    }
    pc_adv(p);
    if (pc_peek(p) == K_LP) {
      pc_adv(p);
      Term stk[REWRITE_MAX_ARITY];
      Term *kids = stk;
      u32 n = 0, cap = REWRITE_MAX_ARITY;
      for (;;) {
        if (n == cap) {
          Term *nk = (Term *)malloc((size_t)cap * 2u * sizeof(Term));
          if (nk == NULL) { pc_set_err("out of memory"); p->ok = 0; break; }
          memcpy(nk, kids, (size_t)n * sizeof(Term));
          if (kids != stk) free(kids);
          kids = nk;
          cap *= 2u;
        }
        kids[n++] = pc_term(p, 0);
        if (pc_peek(p) == K_COMMA) { pc_adv(p); continue; }
        break;
      }
      pc_expect(p, K_RP);
      // Interned even after a failed argument: label order is the
      // checker's KBO precedence, and it must not move with this rewrite.
      Term r = 0;
      if (n > REWRITE_MAX_ARITY && pc_curry_on &&
          (!atom_root || pc_peek(p) == K_EQ || pc_peek(p) == K_NEQ)) {
        if (p->ok) r = pc_curry(p, pc_tok_s(p, &name), name.len, kids, n);
      } else {
        u32 lab = pc_intern_n(pc_tok_s(p, &name), name.len);
        if (lab == PC_NOT_FOUND) { pc_set_err("symbol cap"); p->ok = 0; }
        else r = term_new_ctr(lab, kids, n);
      }
      if (kids != stk) free(kids);
      return r;
    }
    u32 lab = pc_intern_n(pc_tok_s(p, &name), name.len);
    if (lab == PC_NOT_FOUND) { pc_set_err("symbol cap"); p->ok = 0; return 0; }
    return term_new_ctr(lab, NULL, 0);   // constant
  }
  pc_set_err("syntax (term expected)");
  p->ok = 0;
  return 0;
}

// atom := '$false' | '$true' | term [ ('='|'!=') term ]
static Term pc_atom(PcParse *p) {
  if (pc_peek(p) == K_IDENT) {
    PcTok *t = pc_cur(p);
    const char *nm = pc_tok_s(p, t);
    if (t->len == 6 && strncmp(nm, "$false", 6) == 0) {
      pc_adv(p);
      return term_new_ctr(PC_LAB_FALSE, NULL, 0);
    }
    if (t->len == 5 && strncmp(nm, "$true", 5) == 0) {
      pc_adv(p);
      return term_new_ctr(PC_LAB_TRUE, NULL, 0);
    }
  }
  Term a = pc_term(p, 1);
  if (pc_peek(p) == K_EQ) {
    pc_adv(p);
    Term b = pc_term(p, 0);
    Term k[2] = {a, b};
    return term_new_ctr(PC_LAB_EQ, k, 2);
  }
  if (pc_peek(p) == K_NEQ) {
    pc_adv(p);
    Term b = pc_term(p, 0);
    Term k[2] = {a, b};
    return fol_mk_not(term_new_ctr(PC_LAB_EQ, k, 2));
  }
  if (p->ok && pc_ap2_lab != PC_NOT_FOUND && term_tag(a) == TAG_CTR &&
      term_ext(a) == pc_ap2_lab) {
    p->ok = 0;   // the internal application symbol cannot be a predicate
    return 0;
  }
  return a;   // predicate atom
}

// quant := ('!'|'?') '[' VAR (',' VAR)* ']' ':' unary
static Term pc_quant(PcParse *p) {
  int q = pc_peek(p);   // K_ALL / K_EX
  pc_adv(p);
  pc_expect(p, K_LB);
  int first = p->nscope;
  for (;;) {
    if (pc_peek(p) != K_VAR) { pc_set_err("syntax (binder)"); p->ok = 0; break; }
    PcTok *t = pc_cur(p);
    int id = pc_fresh_binders ? pc_newvar(p, pc_tok_s(p, t), t->len)
                              : pc_nameid(p, pc_tok_s(p, t), t->len);
    if (!p->ok) break;
    if (!pc_grow_ints(&pc_scope_id, &pc_scope_cap, p->nscope)) {
      pc_set_err("out of memory"); p->ok = 0; break;
    }
    pc_scope_id[p->nscope++] = id;
    pc_adv(p);
    if (pc_peek(p) == K_COMMA) { pc_adv(p); continue; }
    break;
  }
  pc_expect(p, K_RB);
  pc_expect(p, K_COLON);
  // TPTP: the quantified body is a UNITARY formula ('~f', a nested
  // quantification, '(...)', or an atom).  Parsing a full formula here
  // swallowed any '&'/'|' continuation into the body -- for
  //   ! [X] : (p(X)) & ! [X] : (q(X))
  // the second quantifier nested INSIDE the first, and the shadowed X
  // then skolemized into a captured binder (KRS135+1's conjecture).
  Term body = p->ok ? pc_unary(p) : 0;
  for (int i = p->nscope - 1; i >= first; i--)
    body = (q == K_ALL) ? fol_mk_all(term_new_fvr((u32)pc_scope_id[i]), body)
                        : fol_mk_ex (term_new_fvr((u32)pc_scope_id[i]), body);
  p->nscope = first;
  return body;
}

// unary := '~' unary | quant | '(' formula ')' | atom
#ifdef THVM_TPTP_EMBEDDED
static Term pc_unary_body(PcParse *p);

static Term pc_unary(PcParse *p) {
  pc_enter(p);
  Term t = pc_unary_body(p);
  p->nest--;
  return t;
}

static Term pc_unary_body(PcParse *p) {
#else
static Term pc_unary(PcParse *p) {
#endif
  int k = pc_peek(p);
  if (k == K_NOT) { pc_adv(p); return fol_mk_not(pc_unary(p)); }
  if (k == K_ALL || k == K_EX) return pc_quant(p);
  if (k == K_LP) { pc_adv(p); Term f = pc_formula(p); pc_expect(p, K_RP); return f; }
  return pc_atom(p);
}

// and := unary ('&' unary)*
static Term pc_and(PcParse *p) {
  Term a = pc_unary(p);
  while (pc_peek(p) == K_AND) { pc_adv(p); a = fol_mk_and(a, pc_unary(p)); }
  return a;
}
// or := and ('|' and)*
static Term pc_or(PcParse *p) {
  Term a = pc_and(p);
  while (pc_peek(p) == K_OR) { pc_adv(p); a = fol_mk_or(a, pc_and(p)); }
  return a;
}
// formula := or [ ('=>'|'<=>'|'<='|'<~>'|'~&'|'~|') formula ]
// (right-associative; TPTP forbids unparenthesised mixing, so one
// binary tail suffices)
#ifdef THVM_TPTP_EMBEDDED
static Term pc_formula_body(PcParse *p);

static Term pc_formula(PcParse *p) {
  pc_enter(p);
  Term t = pc_formula_body(p);
  p->nest--;
  return t;
}

static Term pc_formula_body(PcParse *p) {
#else
static Term pc_formula(PcParse *p) {
#endif
  Term a = pc_or(p);
  if (pc_peek(p) == K_IMP) { pc_adv(p); return fol_mk_imp(a, pc_formula(p)); }
  if (pc_peek(p) == K_IFF) { pc_adv(p); return fol_mk_iff(a, pc_formula(p)); }
  if (pc_peek(p) == K_REVIMP) { pc_adv(p); return fol_mk_imp(pc_formula(p), a); }
  if (pc_peek(p) == K_XOR) { pc_adv(p); return fol_mk_not(fol_mk_iff(a, pc_formula(p))); }
  if (pc_peek(p) == K_NAND) { pc_adv(p); return fol_mk_not(fol_mk_and(a, pc_formula(p))); }
  if (pc_peek(p) == K_NOR)  { pc_adv(p); return fol_mk_not(fol_mk_or(a, pc_formula(p))); }
  return a;
}

// Parse a whole formula string; 0 on failure.  The token buffer is
// shared (single-threaded) and grows on demand.  On success
// pc_vname[0..scope->nv) names every variable id of the result.
static Term pc_parse_formula(const char *fstr, PcParse *scope) {
  pc_err = NULL;
  int nt = pc_lex(fstr);
  if (nt < 0) return 0;
  *scope = (PcParse){ .src = fstr, .t = pc_toks, .ok = 1 };
  Term f = pc_formula(scope);
  if (scope->ok && pc_peek(scope) != K_EOF) pc_set_err("syntax (trailing tokens)");
  if (!scope->ok || pc_peek(scope) != K_EOF) return 0;
  return f;
}
// A record the checker reads: its step checks walk formulas recursively,
// so a formula nested past PC_MAX_DEPTH is not read -- the record counts
// as unparsed and the checks citing it abstain, where one C frame per
// level overflowed the stack (HWV061+1: 117k levels).  FindProof's
// clausification walkers take any depth.
#define PC_MAX_DEPTH 10000u
static Term pc_parse_read(const char *fstr, PcParse *scope) {
  Term f = pc_parse_formula(fstr, scope);
  if (f != 0 && fol_depth(f, PC_MAX_DEPTH + 1u) > PC_MAX_DEPTH) {
    pc_set_err("formula nested past the checker's depth bound");
    return 0;
  }
  return f;
}
// Parse a TERM in an existing variable context: `scope_ids` are the
// binder ids in scope (outermost first; the innermost binder of a name
// wins), `free_ids` the formula's free variables; pc_vname must name
// them all.  A variable resolving to neither fails the parse.  Used for
// the skolemize(Var, sK(...)) annotation, whose argument variables
// name binders of the parent formula.
static Term pc_parse_term_ctx(const char *tstr, const int *scope_ids,
                              int nscope, const int *free_ids, int nfree) {
  pc_err = NULL;
  int nt = pc_lex(tstr);
  if (nt < 0) return 0;
  if (!pc_grow_ints(&pc_scope_id, &pc_scope_cap, nscope) ||
      !pc_grow_ints(&pc_free_id, &pc_free_cap, nfree)) return 0;
  PcParse sc = { .src = tstr, .t = pc_toks, .ok = 1, .closed = 1 };
  for (int i = 0; i < nscope; i++) pc_scope_id[sc.nscope++] = scope_ids[i];
  for (int i = 0; i < nfree; i++) pc_free_id[sc.nfree++] = free_ids[i];
  Term t = pc_term(&sc, 0);
  if (!sc.ok || pc_peek(&sc) != K_EOF) return 0;
  return t;
}

// ===================================================================
// term utilities
// ===================================================================

static int pc_is_false(Term t) {
  return term_tag(t) == TAG_CTR && term_ext(t) == PC_LAB_FALSE;
}
static int pc_has_label(Term t, u32 L) {
  if (term_tag(t) != TAG_CTR) return 0;
  if (term_ext(t) == L) return 1;
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++)
    if (pc_has_label(term_ctr_at(t, i), L)) return 1;
  return 0;
}

// Free-variable universal closure: any FVR not bound by an enclosing
// quantifier is closed with a leading forall (TSTP treats a formula's
// free variables as universally quantified).
// `bound`/`freev` are indexed by variable id and cover every id of the
// formula (pc_close sizes them): an id past a fixed table stayed FREE,
// and a free variable of a conjecture then escaped the negation --
// ~p(X) read as !X ~p(X), not ~!X p(X).
// An explicit stack (any formula depth): a binder marks its variable,
// queues the restore of the old mark beneath its body, and the body is
// walked before anything queued earlier.
typedef struct { Term t; u32 vid; u8 restore, saved; } PcFreeItem;
static PcFreeItem *pc_fv_stk = NULL;
static u32         pc_fv_cap = 0;

static void pc_free_push(u32 *n, PcFreeItem it) {
  if (*n >= pc_fv_cap) {
    u32 ncap = pc_fv_cap ? 2u * pc_fv_cap : 256u;
    PcFreeItem *ns = (PcFreeItem *)realloc(pc_fv_stk, (size_t)ncap * sizeof *ns);
    if (ns == NULL) {
      thvm_fatal("out of memory closing a formula");
    }
    pc_fv_stk = ns;
    pc_fv_cap = ncap;
  }
  pc_fv_stk[(*n)++] = it;
}

static void pc_free_rec(Term t, unsigned char *bound, unsigned char *freev) {
  u32 n = 0;
  pc_free_push(&n, (PcFreeItem){ t, 0u, 0u, 0u });
  while (n > 0u) {
    PcFreeItem it = pc_fv_stk[--n];
    if (it.restore) {
      bound[it.vid] = it.saved;
      continue;
    }
    Term x = it.t;
    if (term_tag(x) == TAG_FVR) {
      u32 id = term_ext(x);
      if (!bound[id]) {
        freev[id] = 1;
      }
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 lab = term_ext(x);
    if (lab == PC_LAB_ALL || lab == PC_LAB_EX) {
      u32 vid = term_ext(term_ctr_at(x, 0));
      pc_free_push(&n, (PcFreeItem){ 0, vid, 1u, bound[vid] });
      bound[vid] = 1;
      pc_free_push(&n, (PcFreeItem){ term_ctr_at(x, 1), 0u, 0u, 0u });
      continue;
    }
    u32 nk = term_ctr_n(x);
    for (u32 i = 0; i < nk; i++) {
      pc_free_push(&n, (PcFreeItem){ term_ctr_at(x, i), 0u, 0u, 0u });
    }
  }
}
static u32 pc_max_var(Term t);
static Term pc_close(Term f) {
  u32 span = pc_max_var(f);
  if (span < PC_MAX_RVARS) span = PC_MAX_RVARS;
  unsigned char *bound = (unsigned char *)calloc(span, 1u);
  unsigned char *freev = (unsigned char *)calloc(span, 1u);
  if (bound == NULL || freev == NULL) {
    thvm_fatal("out of memory closing a formula");
  }
  pc_free_rec(f, bound, freev);
  Term r = f;
  for (int id = (int)span - 1; id >= 0; id--)
    if (freev[id]) r = fol_mk_all(term_new_fvr((u32)id), r);
  free(bound);
  free(freev);
  return r;
}

// One past the largest variable id in `t`, over an explicit stack.
static Term *pc_mv_stk = NULL;
static u32   pc_mv_cap = 0;

static u32 pc_max_var(Term t) {
  u32 n = 0, m = 0;
  if (pc_mv_cap == 0u) {
    pc_mv_stk = (Term *)malloc(256u * sizeof(Term));
    if (pc_mv_stk == NULL) {
      thvm_fatal("out of memory scanning a formula");
    }
    pc_mv_cap = 256u;
  }
  pc_mv_stk[n++] = t;
  while (n > 0u) {
    Term x = pc_mv_stk[--n];
    if (term_tag(x) == TAG_FVR) {
      if (term_ext(x) + 1u > m) {
        m = term_ext(x) + 1u;
      }
      continue;
    }
    if (term_tag(x) != TAG_CTR) {
      continue;
    }
    u32 nk = term_ctr_n(x);
    if (n + nk > pc_mv_cap) {
      u32 ncap = pc_mv_cap;
      while (n + nk > ncap) {
        ncap *= 2u;
      }
      Term *ns = (Term *)realloc(pc_mv_stk, (size_t)ncap * sizeof(Term));
      if (ns == NULL) {
        thvm_fatal("out of memory scanning a formula");
      }
      pc_mv_stk = ns;
      pc_mv_cap = ncap;
    }
    for (u32 i = 0; i < nk; i++) {
      pc_mv_stk[n++] = term_ctr_at(x, i);
    }
  }
  return m;
}

static int pc_term_wide(Term t) {
  if (term_tag(t) != TAG_CTR) return 0;
  u32 n = term_ctr_n(t);
  if (n > REWRITE_MAX_ARITY) return 1;
  for (u32 i = 0; i < n; i++) {
    if (pc_term_wide(term_ctr_at(t, i))) return 1;
  }
  return 0;
}
static int pc_clause_wide(const FolClause *c) {
  for (u32 j = 0; j < c->n_lits; j++) {
    if (pc_term_wide(c->lits[j].atom)) return 1;
  }
  return 0;
}
