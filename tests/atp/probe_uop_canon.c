// probe_uop_canon.c - thvm's index normal forms for tests/atp/uop_rules/canon.py.
//
//   bin/probe_uop_canon TERMS NX NY > th.tsv
//
// Reads one s-expression per line over x, y, integers and (add|sub|mul|div|
// mod|lt a b), builds it through the simplifying constructors (x and y are
// RANGEs of extent NX and NY) and prints the term, a tab, and its normal form
// in the same syntax.  A normal form whose value differs from the term's at
// some (x, y), under C truncation, is reported on stderr and makes the exit
// status 1.

#include "../../src/thvm.c"

static Term canon_x, canon_y;

static char const *canon_skip(char const *s) {
  while (*s == ' ') {
    s++;
  }
  return s;
}

// The term at *s, built, and its unsimplified value at (x, y) in *v.
static Term canon_parse(char const **s, i64 x, i64 y, i64 *v, int build) {
  char const *p = canon_skip(*s);
  if (*p == '(') {
    p++;
    char op[8] = {0};
    int n = 0;
    while (*p != ' ' && n < 7) {
      op[n++] = *p++;
    }
    i64 va, vb;
    Term a = canon_parse(&p, x, y, &va, build);
    Term b = canon_parse(&p, x, y, &vb, build);
    p = canon_skip(p) + 1;
    *s = p;
    u32 code = 0;
    if (!strcmp(op, "add")) { code = UOP_IADD; *v = va + vb; }
    else if (!strcmp(op, "sub")) { code = UOP_ISUB; *v = va - vb; }
    else if (!strcmp(op, "mul")) { code = UOP_IMUL; *v = va * vb; }
    else if (!strcmp(op, "div")) { code = UOP_IDIV; *v = vb != 0 ? va / vb : 0; }
    else if (!strcmp(op, "mod")) { code = UOP_IMOD; *v = vb != 0 ? va % vb : 0; }
    else if (!strcmp(op, "lt"))  { code = UOP_ILT;  *v = va < vb; }
    else { fprintf(stderr, "bad op %s\n", op); exit(2); }
    return build ? uop_int_binary(code, a, b) : 0;
  }
  if (*p == 'x' || *p == 'y') {
    *s = p + 1;
    *v = *p == 'x' ? x : y;
    return *p == 'x' ? canon_x : canon_y;
  }
  char *end;
  long long c = strtoll(p, &end, 10);
  *s = end;
  *v = c;
  return build ? uop_iconst(c) : 0;
}

static int canon_bad;

static i64 canon_eval(Term t, i64 x, i64 y) {
  if (term_tag(t) != TAG_UOP) {
    canon_bad = 1;
    return 0;
  }
  u64 loc = term_val(t);
  switch (term_ext(t)) {
    case UOP_CONST: return (i64)(i32)term_val(heap_read(loc));
    case UOP_RANGE: return uop_range_axis_id(t) == 0 ? x : y;
    case UOP_IWHERE:
      return canon_eval(heap_read(loc), x, y) != 0 ? canon_eval(heap_read(loc + 1), x, y)
                                                   : canon_eval(heap_read(loc + 2), x, y);
    default: break;
  }
  i64 a = canon_eval(heap_read(loc), x, y), b = canon_eval(heap_read(loc + 1), x, y);
  switch (term_ext(t)) {
    case UOP_IADD: return a + b;
    case UOP_ISUB: return a - b;
    case UOP_IMUL: return a * b;
    case UOP_IDIV: if (b == 0) { canon_bad = 1; return 0; } return a / b;
    case UOP_IMOD: if (b == 0) { canon_bad = 1; return 0; } return a % b;
    case UOP_ILT:  return a < b;
    case UOP_IAND: return a & b;
    case UOP_IOR:  return a | b;
    case UOP_IXOR: return a ^ b;
    case UOP_ISHR: return a >> b;
    default: canon_bad = 1; return 0;
  }
}

static void canon_print(Term t) {
  if (term_tag(t) != TAG_UOP) {
    printf("?");
    return;
  }
  u64 loc = term_val(t);
  char const *name = NULL;
  switch (term_ext(t)) {
    case UOP_CONST: printf("%d", (i32)term_val(heap_read(loc))); return;
    case UOP_RANGE: printf("%s", uop_range_axis_id(t) == 0 ? "x" : "y"); return;
    case UOP_IWHERE:
      printf("(where ");
      canon_print(heap_read(loc));
      printf(" ");
      canon_print(heap_read(loc + 1));
      printf(" ");
      canon_print(heap_read(loc + 2));
      printf(")");
      return;
    case UOP_IADD: name = "add"; break;
    case UOP_ISUB: name = "sub"; break;
    case UOP_IMUL: name = "mul"; break;
    case UOP_IDIV: name = "div"; break;
    case UOP_IMOD: name = "mod"; break;
    case UOP_ILT:  name = "lt";  break;
    case UOP_IAND: name = "and"; break;
    case UOP_IOR:  name = "or";  break;
    case UOP_IXOR: name = "xor"; break;
    case UOP_ISHR: name = "shr"; break;
    default: printf("(op%u)", term_ext(t)); return;
  }
  printf("(%s ", name);
  canon_print(heap_read(loc));
  printf(" ");
  canon_print(heap_read(loc + 1));
  printf(")");
}

int main(int argc, char **argv) {
  if (argc < 4) {
    fprintf(stderr, "usage: probe_uop_canon TERMS NX NY\n");
    return 2;
  }
  thvm_init();
  i64 nx = atoll(argv[2]), ny = atoll(argv[3]);
  canon_x = uop_range(0, KAX_LOOP, (u32)nx);
  canon_y = uop_range(1, KAX_LOOP, (u32)ny);
  FILE *f = fopen(argv[1], "r");
  if (f == NULL) {
    perror(argv[1]);
    return 2;
  }
  static char line[1 << 16];
  int wrong = 0;
  while (fgets(line, sizeof line, f) != NULL) {
    line[strcspn(line, "\n")] = 0;
    if (line[0] == 0) {
      continue;
    }
    char const *p = line;
    i64 v;
    Term t = canon_parse(&p, 0, 0, &v, 1);
    printf("%s\t", line);
    canon_print(t);
    printf("\n");
    for (i64 x = 0; x < nx; x++) {
      for (i64 y = 0; y < ny; y++) {
        p = line;
        canon_parse(&p, x, y, &v, 0);
        canon_bad = 0;
        i64 w = canon_eval(t, x, y);
        if (canon_bad || w != v) {
          fprintf(stderr, "WRONG %s at x=%lld y=%lld: %lld, normal form %lld\n", line, (long long)x,
                  (long long)y, (long long)v, (long long)w);
          wrong = 1;
          x = nx;
          break;
        }
      }
    }
  }
  fclose(f);
  return wrong;
}
