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
// worker processes take its slices in order, each forked to run one slice alone with the
// slice's limit as its wall, and once the list is exhausted it starts again with every limit
// doubled.  Half the workers first take Vampire's champions, which run with no limit.  With
// --share the slices exchange the unit equations they activate through a log in shared
// memory (tools/atp_cli/lemma_share.c).  The first slice to decide the problem wins and the
// others are killed.  Any other problem is solved in this process, as without --cores.  The LibraryLink table provides the
// functions used by the TPTP entry.

#include "wl/THVMLink/CSource/thvmlink.c"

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
static int print_result(const char *file, MNumericArray out, int proof) {
  if (out == NULL) {
    printf("%% SZS status Error for %s\n", file);
    fflush(stdout);
    return 0;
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
  int decided = tptp_status_decided(status);
  free(out->data);
  free(out);
  return decided;
}

static double mono_now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

typedef struct {
  pid_t       pid;
  FILE       *out;
  const char *name;
} CoreJob;

// The portfolio of one file on `cores` worker processes, as the header describes.
static int solve_file_cores(WolframLibraryData lib, const char *file, char *text, double wall,
                            int proof, int cores, int share) {
  double    t0       = mono_now();
  double    deadline = t0 + wall;
  TptpSlice list[256];
  g_tptp_slices     = list;
  g_tptp_slices_max = 256;
  g_tptp_nslices    = 0;
  MNumericArray out = NULL;
  int failed = call_entry(lib, text, wall, &out);
  g_tptp_slices = NULL;
  if (failed || strncmp(out->data, "Slices", 6) != 0 || (out->data[6] != '\0' && out->data[6] != '\n')) {
    print_result(file, failed ? NULL : out, proof);
    return failed;
  }
  free(out->data);
  free(out);
  // Half the workers run champions (the slices without a limit, first in the list) and the
  // rest are dropped, as PortfolioMode::doSchedule keeps _numWorkers / 2 of them.
  int champs = 0;
  while (champs < g_tptp_nslices && list[champs].sec == 0.0) {
    champs++;
  }
  int keep = champs < cores / 2 ? champs : cores / 2;
  memmove(list + keep, list + champs, sizeof list[0] * (size_t)(g_tptp_nslices - champs));
  int      n    = g_tptp_nslices - (champs - keep);
  if (share) {
    lemma_share_open(64ull << 20);
  }
  u32 serial = 0u;
  CoreJob *jobs = (CoreJob *)calloc((size_t)cores, sizeof *jobs);
  int      running = 0, next = 0, won = 0;
  double   mult = 1.0;
  while (!won && n > 0) {
    double now = mono_now();
    if (now >= deadline) {
      break;
    }
    for (int k = 0; k < cores && running < cores; k++) {
      if (jobs[k].pid != 0) {
        continue;
      }
      if (next == n) {
        next = 0;
        mult *= 2.0;
      }
      const TptpSlice *sl  = &list[next++];
      double           sec = sl->sec == 0.0 ? deadline - now : fmin(sl->sec * mult, deadline - now);
      FILE            *tf  = tmpfile();
      serial++;
      fflush(stdout);
      fflush(stderr);
      pid_t pid = fork();
      if (pid == 0) {
        dup2(fileno(tf), 1);
        g_tptp_ueq_lane  = sl->name;
        g_lemma_producer = serial;
        MNumericArray o = NULL;
        int bad = call_entry(lib, text, sec, &o);
        int dec = print_result(file, bad ? NULL : o, proof);
        fflush(stdout);
        _exit(dec ? 0 : 1);
      }
      if (pid < 0) {
        fclose(tf);
        next--;
        break;
      }
      jobs[k] = (CoreJob){pid, tf, sl->name};
      running++;
      if (g_tptp_trace) {
        fprintf(stderr, "cores slice %-20s %7.3f limit %.3f lane %u\n", sl->name, now - t0, sec,
                serial);
      }
    }
    int   st  = 0;
    pid_t pid = waitpid(-1, &st, WNOHANG);
    if (pid == 0) {
      nanosleep(&(struct timespec){0, 1000000}, NULL);
      continue;
    }
    if (pid < 0) {
      break;
    }
    for (int k = 0; k < cores; k++) {
      if (jobs[k].pid != pid) {
        continue;
      }
      if (g_tptp_trace) {
        fprintf(stderr, "cores slice %-20s %7.3f exit %d\n", jobs[k].name, mono_now() - t0,
                WIFEXITED(st) ? WEXITSTATUS(st) : -1);
      }
      if (WIFEXITED(st) && WEXITSTATUS(st) == 0) {
        won = 1;
        rewind(jobs[k].out);
        char   buf[65536];
        size_t got;
        while ((got = fread(buf, 1, sizeof buf, jobs[k].out)) > 0) {
          fwrite(buf, 1, got, stdout);
        }
        fflush(stdout);
      }
      fclose(jobs[k].out);
      jobs[k].pid = 0;
      running--;
    }
  }
  for (int k = 0; k < cores; k++) {
    if (jobs[k].pid != 0) {
      kill(jobs[k].pid, SIGKILL);
      waitpid(jobs[k].pid, NULL, 0);
      fclose(jobs[k].out);
    }
  }
  free(jobs);
  if (g_tptp_trace && g_lemma_log != NULL) {
    u64  cur = 0u, steps = 0u;
    u32  n   = 0u;
    u32 *by  = (u32 *)calloc((size_t)serial + 1u, sizeof *by);
    for (const LemmaEntry *e; (e = lemma_share_next(&cur)) != NULL; n++) {
      steps += strlen(lemma_entry_steps(e));
      if (by != NULL && e->producer <= serial) {
        by[e->producer]++;
      }
    }
    fprintf(stderr, "cores shared %u lemmas, %llu bytes of steps\n", n, (unsigned long long)steps);
    for (u32 i = 1u; by != NULL && i <= serial; i++) {
      if (by[i] != 0u) {
        fprintf(stderr, "cores shared lane %u: %u\n", i, by[i]);
      }
    }
    free(by);
  }
  lemma_share_close();
  if (!won) {
    printf("%% SZS status Timeout for %s\n", file);
    fflush(stdout);
  }
  return 0;
}

// One file, printed as the header describes.
static int solve_file(WolframLibraryData lib, const char *file, double wall, int proof, int cores,
                      int share) {
  char *text = read_file(file);
  if (text == NULL) {
    fprintf(stderr, "tptp_inproc: cannot read %s\n", file);
    return 2;
  }
  int rc;
  if (cores > 1) {
    rc = solve_file_cores(lib, file, text, wall, proof, cores, share);
  } else {
    MNumericArray out = NULL;
    rc = call_entry(lib, text, wall, &out);
    print_result(file, rc ? NULL : out, proof);
  }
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
