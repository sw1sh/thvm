// tptp_inproc.c - run THVMLink's in-process TPTP portfolio on problem files, without a
// Wolfram kernel: the thvm_wl_tptp_solve entry that TFindProof["TPTP" -> text] calls with
// default options (wl/THVMLink/Kernel/ATP/Clausal.wl), so the path the paclet ships can be run
// and timed on a machine that has only the LibraryLink C headers.
//
//   make bin/tptp_inproc WL_INCLUDE=<dir holding WolframLibrary.h>
//   TPTP=<TPTP root> bin/tptp_inproc [--wall=SECONDS] [--proof] [--ueq-lane=NAME] [--cores=N] [--share] FILE...
//
// Prints "% SZS status <status> for FILE" and, with --proof, the returned proof between SZS
// output lines.  Several files are solved in turn in one process, as a kernel calls the entry
// again and again, so state one call leaves behind shows up in the next.  --ueq-lane=NAME
// runs one step of the pure UEQ portfolio alone with the whole wall (a TPTP_UEQ_* lane name,
// fmb, or a TPTP_UEQ_CLAUSAL config name).  --cores=N runs a pure UEQ problem's portfolio the
// way Vampire's portfolio mode runs its schedule (CASC/PortfolioMode.cpp, runSchedule): N
// worker processes take its slices in order. A worker takes another slice after each
// solve. The list repeats with doubled limits.
// Half the workers first take Vampire's champions, which run with no limit. With
// --share the slices exchange the unit equations they activate through a log in shared
// memory (tools/atp_cli/lemma_share.c).  The first slice to decide the problem wins and the
// others are killed.  Any other problem is solved in this process, as without --cores.  The LibraryLink table provides the
// functions used by the TPTP entry.

#include "wl/THVMLink/CSource/thvmlink.c"
#include "tools/atp_cli/tptp_pool.c"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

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

// One call of the entry on the problem text; *out holds the status line and the proof.
static int call_entry(WolframLibraryData lib, char *text, double wall, MNumericArray *out) {
  MArgument args[2];
  MArgument res;
  *out               = NULL;
  args[0].utf8string = &text;
  args[1].real       = &wall;
  res.numeric        = out;
  return thvm_wl_tptp_solve(lib, 2, args, res) != 0 || *out == NULL;
}

// Prints the entry's answer as the header describes and frees it; 1 if it decides the problem.
static int print_result(const char *file, char *out, int proof) {
  if (out == NULL) {
    printf("%% SZS status Error for %s\n", file);
    fflush(stdout);
    return 0;
  }
  char *status = out;
  char *body   = strchr(status, '\n');
  if (body != NULL) {
    *body++ = '\0';
  }
  printf("%% SZS status %s for %s\n", status, file);
  if (proof && body != NULL && *body != '\0') {
    size_t n = strlen(body);
    if (!strncmp(body, "% SZS output start ", 19u)) {
      fputs(body, stdout);
      if (body[n - 1u] != '\n') {
        fputc('\n', stdout);
      }
    } else {
      printf("%% SZS output start Proof for %s\n%s%s", file, body, body[n - 1u] == '\n' ? "" : "\n");
      printf("%% SZS output end Proof for %s\n", file);
    }
  }
  fflush(stdout);
  int decided = tptp_status_decided(status);
  free(out);
  return decided;
}

typedef struct {
  WolframLibraryData lib;
  char              *text;
} InprocCall;

static char *inproc_entry(void *arg, double seconds, size_t *len) {
  InprocCall *call = arg;
  MNumericArray out = NULL;
  if (call_entry(call->lib, call->text, seconds, &out)) {
    *len = 0u;
    return NULL;
  }
  *len = (size_t)out->n;
  char *data = out->data;
  free(out);
  return data;
}

// One file, printed as the header describes.
static int solve_file(WolframLibraryData lib, const char *file, double wall, int proof, int cores,
                      int share) {
  char *text = read_file(file);
  if (text == NULL) {
    fprintf(stderr, "tptp_inproc: cannot read %s\n", file);
    return 2;
  }
  InprocCall call = {lib, text};
  size_t len = 0;
  char *out = tptp_pool(inproc_entry, &call, wall, cores, share, NULL, &len);
  int rc = out == NULL;
  print_result(file, out, proof);
  free(text);
  return rc;
}

int main(int argc, char **argv) {
  double wall   = 15.0;
  int    proof  = 0;
  int    nfiles = 0;
  int    cores  = 1;
  int    share  = 0;
  for (int i = 1; i < argc; i++) {
    if (strncmp(argv[i], "--wall=", 7) == 0) {
      wall = atof(argv[i] + 7);
    } else if (strcmp(argv[i], "--proof") == 0) {
      proof = 1;
    } else if (strcmp(argv[i], "--share") == 0) {
      share = 1;
    } else if (strncmp(argv[i], "--cores=", 8) == 0) {
      cores = atoi(argv[i] + 8) > 1 ? atoi(argv[i] + 8) : 1;
    } else if (strncmp(argv[i], "--ueq-lane=", 11) == 0) {
      g_tptp_ueq_lane = argv[i] + 11;
    } else {
      nfiles++;
    }
  }
  if (nfiles == 0) {
    fprintf(stderr, "usage: tptp_inproc [--wall=SECONDS] [--proof] [--ueq-lane=NAME] [--cores=N] [--share] FILE...\n");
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
    int r = solve_file(&lib, argv[i], wall, proof, cores, share);
    if (r > rc) {
      rc = r;
    }
  }
  return rc;
}
