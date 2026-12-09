// tptp_inproc.c - run THVMLink's in-process TPTP portfolio on problem files, without a
// Wolfram kernel: the thvm_wl_tptp_solve entry that TFindProof["TPTP" -> text] calls with
// default options (wl/THVMLink/Kernel/ATP/Clausal.wl), so the path the paclet ships can be run
// and timed on a machine that has only the LibraryLink C headers.
//
//   make bin/tptp_inproc WL_INCLUDE=<dir holding WolframLibrary.h>
//   TPTP=<TPTP root> bin/tptp_inproc [--wall=SECONDS] [--proof] [--ueq-lane=NAME] FILE...
//
// Prints "% SZS status <status> for FILE" and, with --proof, the returned proof between SZS
// output lines.  Several files are solved in turn in one process, as a kernel calls the entry
// again and again, so state one call leaves behind shows up in the next.  --ueq-lane=NAME
// runs one step of the pure UEQ portfolio alone with the whole wall (a TPTP_UEQ_* lane name,
// fmb, or a TPTP_UEQ_CLAUSAL config name).  The LibraryLink table provides the functions used
// by the TPTP entry.

#include "wl/THVMLink/CSource/thvmlink.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct st_MNumericArray {
  mint  n;
  char *data;
};

static errcode_t fake_na_new(const numericarray_data_t type, const mint rank, const mint *dims, MNumericArray *out) {
  (void)type;
  mint n = 1;
  for (mint i = 0; i < rank; i++) {
    n *= dims[i];
  }
  struct st_MNumericArray *a = (struct st_MNumericArray *)calloc(1, sizeof *a);
  a->n    = n;
  a->data = (char *)calloc((size_t)n + 1u, 1);
  *out    = a;
  return 0;
}
static void *fake_na_data(const MNumericArray a) {
  return a->data;
}
static void fake_disown(char *s) {
  (void)s;
}
static mint fake_abort(void) {
  return 0;
}

static char *read_file(const char *path) {
  FILE *f = fopen(path, "rb");
  if (f == NULL) {
    return NULL;
  }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *buf = (char *)malloc((size_t)n + 1u);
  size_t got = fread(buf, 1, (size_t)n, f);
  buf[got] = '\0';
  fclose(f);
  return buf;
}

// One call of the entry on one file, printed as the header describes.
static int solve_file(WolframLibraryData lib, const char *file, double wall, int proof) {
  char *text = read_file(file);
  if (text == NULL) {
    fprintf(stderr, "tptp_inproc: cannot read %s\n", file);
    return 2;
  }
  MArgument     args[2];
  MArgument     res;
  MNumericArray out = NULL;
  args[0].utf8string = &text;
  args[1].real       = &wall;
  res.numeric        = &out;
  int rc = thvm_wl_tptp_solve(lib, 2, args, res);
  free(text);
  if (rc != 0 || out == NULL) {
    printf("%% SZS status Error for %s\n", file);
    fflush(stdout);
    return 1;
  }
  char *status = out->data;
  char *body   = strchr(status, '\n');
  if (body != NULL) {
    *body++ = '\0';
  }
  printf("%% SZS status %s for %s\n", status, file);
  if (proof && body != NULL && *body != '\0') {
    size_t n = strlen(body);
    printf("%% SZS output start Proof for %s\n%s%s", file, body, body[n - 1u] == '\n' ? "" : "\n");
    printf("%% SZS output end Proof for %s\n", file);
  }
  fflush(stdout);
  free(out->data);
  free(out);
  return 0;
}

int main(int argc, char **argv) {
  double wall   = 15.0;
  int    proof  = 0;
  int    nfiles = 0;
  for (int i = 1; i < argc; i++) {
    if (strncmp(argv[i], "--wall=", 7) == 0) {
      wall = atof(argv[i] + 7);
    } else if (strcmp(argv[i], "--proof") == 0) {
      proof = 1;
    } else if (strncmp(argv[i], "--ueq-lane=", 11) == 0) {
      g_tptp_ueq_lane = argv[i] + 11;
    } else {
      nfiles++;
    }
  }
  if (nfiles == 0) {
    fprintf(stderr, "usage: tptp_inproc [--wall=SECONDS] [--proof] [--ueq-lane=NAME] FILE...\n");
    return 2;
  }

  static struct st_WolframNumericArrayLibrary_Functions naf;
  static struct st_WolframLibraryData                   lib;
  naf.MNumericArray_new            = fake_na_new;
  naf.MNumericArray_getData        = fake_na_data;
  lib.UTF8String_disown            = fake_disown;
  lib.AbortQ                       = fake_abort;
  lib.numericarrayLibraryFunctions = &naf;

  int rc = 0;
  for (int i = 1; i < argc; i++) {
    if (strncmp(argv[i], "--", 2) == 0) {
      continue;
    }
    int r = solve_file(&lib, argv[i], wall, proof);
    if (r > rc) {
      rc = r;
    }
  }
  return rc;
}
