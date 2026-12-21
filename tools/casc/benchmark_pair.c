// Linux timing worker for CASC15s. Run in an empty directory on one pinned CPU.
// Status parsing and the two independent checker invocations follow the timers.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
  char   status[64];
  double seconds, cpu;
  long   rss;
  int    code, begin, end;
} Run;

static volatile sig_atomic_t active;
static volatile sig_atomic_t expired;

static void timeout_group(int sig) {
  (void)sig;
  expired = 1;
  if (active > 0) {
    kill(-active, SIGKILL);
  }
}

static void die(const char *what) {
  perror(what);
  exit(2);
}

static double now(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t)) {
    die("clock_gettime");
  }
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static double usage(struct timeval t) {
  return (double)t.tv_sec + (double)t.tv_usec * 1e-6;
}

static void limit(int resource, rlim_t maximum) {
  struct rlimit bound;
  if (getrlimit(resource, &bound)) {
    die("getrlimit");
  }
  if (bound.rlim_cur > maximum) {
    bound.rlim_cur = maximum;
    if (setrlimit(resource, &bound)) {
      die("setrlimit");
    }
  }
}

static Run measure(char *const cmd[], const char *out, const char *err, unsigned guard) {
  Run r = {.status = "NoStatus"};
  int fd = open(out, O_CREAT | O_WRONLY | O_EXCL, 0600);
  int ed = open(err, O_CREAT | O_WRONLY | O_EXCL, 0600);
  if (fd < 0 || ed < 0) {
    die("output");
  }
  expired = 0;
  double start = now();
  pid_t parent = getpid();
  pid_t pid = fork();
  if (pid < 0) {
    die("fork");
  }
  if (pid == 0) {
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent || setpgid(0, 0) ||
        dup2(fd, STDOUT_FILENO) < 0 || dup2(ed, STDERR_FILENO) < 0) {
      _exit(126);
    }
    close(fd);
    close(ed);
    execv(cmd[0], cmd);
    _exit(127);
  }
  close(fd);
  close(ed);
  if (setpgid(pid, pid) != 0 && errno != EACCES && errno != ESRCH) {
    kill(pid, SIGKILL);
    die("setpgid");
  }
  active = pid;
  alarm(guard);
  struct rusage ru;
  int code;
  while (wait4(pid, &code, 0, &ru) < 0) {
    if (errno != EINTR) {
      die("wait4");
    }
  }
  alarm(0);
  active = 0;
  r.seconds = now() - start;
  r.cpu = usage(ru.ru_utime) + usage(ru.ru_stime);
  r.rss = ru.ru_maxrss;
  r.code = WIFEXITED(code) ? WEXITSTATUS(code) : 128 + WTERMSIG(code);
  if (r.code == 126 || r.code == 127) {
    fprintf(stderr, "Cannot start %s\n", cmd[0]);
    exit(2);
  }
  FILE *fp = fopen(out, "r");
  if (!fp) {
    die(out);
  }
  char line[8192];
  while (fgets(line, sizeof line, fp)) {
    const char *mark = strstr(line, "% SZS status ");
    // A portfolio can report a child result and later finish with Timeout.
    if (mark) {
      char status[64];
      if (sscanf(mark, "%% SZS status %63[A-Za-z]", status) == 1) {
        strcpy(r.status, status);
      }
    }
    r.begin += strstr(line, "% SZS output start ") != NULL;
    r.end += strstr(line, "% SZS output end ") != NULL;
  }
  if (ferror(fp) || fclose(fp)) {
    die("log");
  }
  if (expired) {
    strcpy(r.status, "HardTimeout");
  } else if (WIFSIGNALED(code)) {
    snprintf(r.status, sizeof r.status, "Signal%d", WTERMSIG(code));
  }
  return r;
}

static void print_run(const Run *r) {
  printf("\t%s\t%.6f\t%.6f\t%ld\t%d\t%d\t%d",
         r->status, r->seconds, r->cpu, r->rss, r->code, r->begin, r->end);
}

int main(int argc, char **argv) {
  if (argc != 8 || !getenv("TPTP")) {
    fprintf(stderr, "usage: benchmark_pair DRIVER VAMPIRE CHECKER FILE DIVISION FIRST NAME\n");
    return 2;
  }
  if (access(argv[4], R_OK) || symlink(argv[4], "input")) {
    die("input");
  }
  limit(RLIMIT_CORE, 0);
  limit(RLIMIT_AS, 4096ull << 20);
  limit(RLIMIT_FSIZE, 128ull << 20);
  struct sigaction action = {.sa_handler = timeout_group};
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGALRM, &action, NULL)) {
    die("sigaction");
  }
  setenv("THVM_ATP_SCHED_MAX_PAR", "1", 1);
  setenv("THVM_ATP_RSS_ABORT_MB", "2048", 1);
  setenv("OPENBLAS_NUM_THREADS", "1", 1);
  setenv("OMP_NUM_THREADS", "1", 1);
  char *div = argv[5];
  int sat = !strcmp(div, "SAT") || !strcmp(div, "FNT") || !strcmp(div, "TFN") ||
            !strcmp(div, "THN") || !strcmp(div, "TNT");
  char *vel[] = {argv[2], "--mode", "casc", "--cores", "1", "-t", "15",
                 "--memory_limit", "2048", "--proof", "tptp", argv[4], NULL};
  char *vsa[] = {argv[2], "--mode", "portfolio", "--schedule", "casc_sat", "--cores", "1",
                 "-t", "15", "--memory_limit", "2048", "--proof", "tptp", argv[4], NULL};
  char *thv[] = {argv[1], "--wall=15", "--proof", argv[4], NULL};
  Run t, v;
  int thvm_first = !strcmp(argv[6], "T");
  for (int i = 0; i < 2; i++) {
    if ((i == 0) == thvm_first) {
      t = measure(thv, "thvm.out", "thvm.err", 25);
    } else {
      v = measure(sat ? vsa : vel, "vampire.out", "vampire.err", 25);
    }
  }
  Run legacy = {.status = "-"}, strict = {.status = "-"};
  if (!strcmp(t.status, "Theorem") || !strcmp(t.status, "Unsatisfiable") ||
      !strcmp(t.status, "ContradictoryAxioms")) {
    if (t.begin && t.end) {
      char *check[] = {argv[3], "--check", "--szs", "thvm.out", NULL};
      setenv("THVM_PROOFCHECK_ATP", "0", 1);
      setenv("THVM_PROOFCHECK_WALL", "20", 1);
      setenv("THVM_PROOFCHECK_STRICT", "0", 1);
      legacy = measure(check, "legacy.out", "legacy.err", 40);
      setenv("THVM_PROOFCHECK_STRICT", "1", 1);
      strict = measure(check, "strict.out", "strict.err", 40);
    } else {
      strcpy(legacy.status, "NoProof");
      strcpy(strict.status, "NoProof");
    }
  }
  printf("%s\t%s\t%s", argv[7], argv[5], argv[6]);
  print_run(&t);
  print_run(&v);
  print_run(&legacy);
  print_run(&strict);
  putchar('\n');
  return ferror(stdout) || fflush(stdout) ? 2 : 0;
}
