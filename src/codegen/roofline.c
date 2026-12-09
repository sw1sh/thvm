// codegen/roofline.c - a kernel's floor: the least time any run of it can
// take, from what the run must do (cg_kernel_floor_inputs) and what the
// machine can do per cycle, the roofline bound of
// tests/atp/kernel_cost/Roofline.wl.  Each machine figure is an upper bound
// with its source, so the floor is a lower bound whenever they hold:
//
//   ops      lanes / (issue x vector bytes x ops per lane): each op the
//            floor counts takes its lane bytes of some instruction
//   fp ops   fp_lanes / (the same with the floating-point figures): only
//            the floating-point pipes do that arithmetic
//   loads    load_bytes / load bytes per cycle: every byte read passes the
//            load ports
//   stores   store_bytes / store bytes per cycle
//   memory   (load_bytes - what the caches hold) / the memory's bandwidth:
//            what no cache holds comes from memory
//
// per unit the run can occupy, at the highest clock.  A CPU kernel is one
// call on one core (backend/cpu/jit.c); a CUDA kernel occupies at most
// min(blocks, SMs) streaming multiprocessors and issues from at most its
// warps.  The ops terms assume the compiler fuses no more UOp ops into one
// lane of one instruction than the ops-per-lane figure (a fused
// multiply-add, an address computation (LEA) and a three-input logic op
// (LOP3) stay within it; a conversion, which may cost nothing, is not
// counted) and removes none: no algebra below the UOp graph, such as an
// integer loop of a constant folded to a product.  A tensor-core kernel's
// ops term takes each op at the narrowest element of the kernel, as its
// tensor cores' bytes per cycle are the same at every input precision
// (A100: 1024 TF32, 2048 FP16 and 4096 INT8 operations per cycle per SM).
// A route the floor does not model (BLAS, a custom program, Metal) has
// floor 0.

typedef struct {
  char const *name;
  char const *source;
  double ghz;          // the highest clock
  double issue;        // ALU instructions issued per cycle per unit
  double fp_pipes;     // floating-point instructions per cycle per unit
  double vec;          // bytes of lanes one instruction carries
  double per_lane;     // UOp ops one instruction does per lane
  double fp_per_lane;
  double load, store;  // bytes per cycle per unit through the load and store ports
  double tc;           // tensor-core lane bytes per cycle per unit, 0 for none
  double cache;        // bytes the caches hold
  double mem_gbs;      // memory bandwidth, GB/s
  u32    units;
} CgMachine;

// The CPU's model name from /proc/cpuinfo, or "".
static void cg_cpu_model(char *out, size_t cap) {
  out[0] = '\0';
  FILE *fp = fopen("/proc/cpuinfo", "r");
  if (fp == NULL) {
    return;
  }
  char line[256];
  while (fgets(line, sizeof line, fp) != NULL) {
    if (strncmp(line, "model name", 10) == 0) {
      char const *v = strchr(line, ':');
      if (v != NULL) {
        snprintf(out, cap, "%s", v + 2);
        out[strcspn(out, "\n")] = '\0';
      }
      break;
    }
  }
  fclose(fp);
}

// The highest clock in GHz: the kernel's cpufreq maximum where its driver
// reports the boost clock (acpi-cpufreq reports the highest P-state, below
// AMD's boost), else the vendor's maximum boost for a model listed here,
// else a clock no core of the architecture ships above.
static double cg_cpu_ghz(char const *model, char const **source) {
  char driver[64] = "";
  FILE *fp = fopen("/sys/devices/system/cpu/cpu0/cpufreq/scaling_driver", "r");
  if (fp != NULL) {
    if (fgets(driver, sizeof driver, fp) == NULL) {
      driver[0] = '\0';
    }
    fclose(fp);
  }
  fp = strncmp(driver, "acpi-cpufreq", 12) == 0 ? NULL : fopen("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", "r");
  if (fp != NULL) {
    unsigned long khz = 0;
    int ok = fscanf(fp, "%lu", &khz) == 1;
    fclose(fp);
    if (ok && khz > 0) {
      *source = "cpufreq cpuinfo_max_freq";
      return (double)khz / 1e6;
    }
  }
  static struct { char const *model; double ghz; } const known[] = {
    {"AMD EPYC 9255", 4.3},   // AMD product page: maximum boost 4.3 GHz
  };
  for (u32 i = 0; i < sizeof known / sizeof known[0]; i++) {
    if (strstr(model, known[i].model) != NULL) {
      *source = "vendor maximum boost";
      return known[i].ghz;
    }
  }
  *source = "architecture ceiling";
#if defined(__x86_64__)
  return 6.2;   // Core i9-14900KS, the fastest shipped x86-64 boost
#else
  return 5.0;   // above Apple M4's 4.5 GHz and every arm64 server core
#endif
}

// The widest vector, in bytes, thvm's own code was compiled for: what the
// walker (backend/cpu/interpret.c) can use.
#if defined(__AVX512F__)
#define CG_HOST_VEC 64
#elif defined(__AVX__)
#define CG_HOST_VEC 32
#elif defined(__ARM_FEATURE_SVE)
#define CG_HOST_VEC 256   // SVE's longest vector, 2048 bits
#else
#define CG_HOST_VEC 16
#endif

#if defined(__x86_64__)
#include <cpuid.h>
// AVX2 in the CPU (CPUID leaf 7) and its YMM state saved by the OS (XCR0),
// read directly: __builtin_cpu_supports needs the runtime library's
// __cpu_model, which zig's static musl and macOS builds of FindProof lack.
static int cg_cpu_avx2(void) {
  unsigned a, b, c, d, lo, hi;
  if (!__get_cpuid(1, &a, &b, &c, &d) || !(c & bit_OSXSAVE)) {
    return 0;
  }
  __asm__ volatile("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
  (void)hi;
  if ((lo & 6u) != 6u || !__get_cpuid_count(7, 0, &a, &b, &c, &d)) {
    return 0;
  }
  return (b & bit_AVX2) != 0;
}
#endif

// A CPU core.  vec is the wider of what either route that runs a kernel can
// use: the JIT's code, AVX2 for a native x86-64 build (backend/cpu/jit.c:
// -march=native -mno-avx512f) and SSE or NEON otherwise, and the walker's,
// thvm's own code (CG_HOST_VEC); the JIT can decline a kernel the walker
// then runs.  The ports bound shipping cores: at most 12 ALU instructions issue per cycle
// (Zen 5: 6 integer and 4 vector pipes; Golden Cove: 5 and 3; Apple M4: 8
// and 4), at most 4 floating-point pipes (Zen 4 and 5, Lion Cove, Apple M,
// Neoverse V2), 4 loads and 2 stores of a vector per cycle.  The caches and
// memory are ceilings over CPU sockets (AMD's 1152 MB V-Cache EPYC; MI300A's
// 5.3 TB/s of HBM).
static CgMachine cg_machine_cpu(void) {
  static CgMachine m;
  static int ready = 0;
  static char model[128];
  if (!ready) {
    cg_cpu_model(model, sizeof model);
    m.name = model;
    m.ghz = cg_cpu_ghz(model, &m.source);
    m.issue = 12;
    m.fp_pipes = 4;
    m.per_lane = 3;
    m.fp_per_lane = 2;
    m.tc = 0;
    m.cache = 2e9;
    m.mem_gbs = 6000;
    m.units = 1;
    ready = 1;
  }
  CgMachine c = m;
#if defined(__x86_64__)
  c.vec = (cpu_jit_native() && cg_cpu_avx2()) ? 32 : 16;
#else
  c.vec = 16;
#endif
  c.vec = c.vec > CG_HOST_VEC ? c.vec : CG_HOST_VEC;
  c.load = 4 * c.vec;
  c.store = 2 * c.vec;
  return c;
}

#ifdef THVM_HAS_CUDA
// Dense tensor-core FP16 operations per cycle per SM, by compute
// capability, from NVIDIA's peak rates over SM count and boost clock (V100
// and T4 1024, A100 2048, GA10x and AD10x 1024, H100 4096, B200 8192, GB20x
// 1024), and twice the last generation's for one not listed.
static double cg_cuda_tc_ops(int sm) {
  if (sm < 70) return 0;
  if (sm < 80) return 1024;
  if (sm == 80) return 2048;
  if (sm < 90) return 1024;
  if (sm < 100) return 4096;
  if (sm < 120) return 8192;
  if (sm < 130) return 1024;
  return 16384;
}

// The device's highest SM clock in MHz from NVML (nvmlDeviceGetMaxClockInfo),
// 0 where NVML is missing.
static u32 cg_nvml_max_sm_mhz(void) {
  typedef int (*InitFn)(void);
  typedef int (*ByBusFn)(char const *, void **);
  typedef int (*ClockFn)(void *, int, unsigned *);
  void *h = dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (h == NULL) {
    return 0;
  }
  InitFn  init  = (InitFn)dlsym(h, "nvmlInit_v2");
  InitFn  done  = (InitFn)dlsym(h, "nvmlShutdown");
  ByBusFn bybus = (ByBusFn)dlsym(h, "nvmlDeviceGetHandleByPciBusId_v2");
  ClockFn clock = (ClockFn)dlsym(h, "nvmlDeviceGetMaxClockInfo");
  char     bus[32];
  void    *dev = NULL;
  unsigned mhz = 0;
  if (init != NULL && done != NULL && bybus != NULL && clock != NULL
      && cuDeviceGetPCIBusId(bus, sizeof bus, CUDA_DEVICE) == CUDA_SUCCESS && init() == 0) {
    if (bybus(bus, &dev) != 0 || clock(dev, 1 /* NVML_CLOCK_SM */, &mhz) != 0) {
      mhz = 0;
    }
    done();
  }
  dlclose(h);
  return mhz;
}

// A CUDA device from the driver's attributes: SMs, L2, and memory bandwidth
// as twice the memory clock times the bus width.  The clock is NVML's
// highest SM clock, above the rated boost CU_DEVICE_ATTRIBUTE_CLOCK_RATE
// gives (RTX A6000: 2100 against 1800 MHz), else 3.5 GHz, above every
// shipped NVIDIA part.  Every SM since Maxwell issues from 4 warp
// schedulers, one 32-lane instruction each per cycle; an L1 serves at most
// 128 bytes per cycle; an L1 holds at most 256 KB.
static CgMachine cg_machine_cuda(void) {
  static CgMachine m;
  static int ready = 0;
  if (!ready && CUDA_READY) {
    int memclk = 0, bus = 0, l2 = 0;
    cuDeviceGetAttribute(&memclk, CU_DEVICE_ATTRIBUTE_MEMORY_CLOCK_RATE, CUDA_DEVICE);
    cuDeviceGetAttribute(&bus, CU_DEVICE_ATTRIBUTE_GLOBAL_MEMORY_BUS_WIDTH, CUDA_DEVICE);
    cuDeviceGetAttribute(&l2, CU_DEVICE_ATTRIBUTE_L2_CACHE_SIZE, CUDA_DEVICE);
    u32 mhz = cg_nvml_max_sm_mhz();
    m.name = "CUDA device";
    m.source = mhz != 0 ? "NVML maximum SM clock" : "architecture ceiling";
    m.units = (u32)cuda_device_sm_count();
    m.ghz = mhz != 0 ? (double)mhz / 1e3 : 3.5;
    m.issue = 4;
    m.fp_pipes = 4;
    m.vec = 128;
    m.per_lane = 4;
    m.fp_per_lane = 2;
    m.load = m.store = 128;
    m.tc = 2 * cg_cuda_tc_ops(cuda_device_sm());
    m.cache = (double)l2 + (double)m.units * 256.0 * 1024.0;
    m.mem_gbs = 2.0 * (double)memclk * 1e3 * (double)bus / 8.0 / 1e9;
    ready = m.units != 0 && m.ghz > 0 && m.mem_gbs > 0;
  }
  return m;
}
#endif

fn double cg_kernel_floor_us(KernelEntry *ke, double *terms) {
  if (terms != NULL) {
    for (u32 i = 0; i < CG_FLOOR_TERMS; i++) {
      terms[i] = 0;
    }
  }
  CgFloorInputs in;
  if (ke == NULL || kernel_is_custom(ke) || !cg_kernel_floor_inputs(ke, &in) || in.empty) {
    return 0;
  }
  Backend *b = (ke->output_tid > 0 && ke->output_tid < TENS_NEXT) ? TENS[ke->output_tid].backend : NULL;
  if (b == NULL) {
    b = DEFAULT_BACKEND;
  }
  CgMachine m;
  double sms, issue;
  if (b == &CPU_BACKEND) {
    if (cpu_blas_takes(ke)) {
      return 0;
    }
    m = cg_machine_cpu();
    sms = 1;
    issue = 1;
#ifdef THVM_HAS_CUDA
  } else if (b == &CUDA_BACKEND) {
    m = cg_machine_cuda();
    if (m.units == 0) {
      return 0;
    }
    u32 grid = 0, block = 0;
    cuda_launch_shape(ke, &grid, &block);
    if (grid == 0 || block == 0) {
      return 0;
    }
    sms = grid < m.units ? (double)grid : (double)m.units;
    double warps = (double)grid * (double)((block + 31) / 32);
    issue = 4 * sms < warps ? 4 * sms : warps;
    sms = sms > 0 ? sms : 1;
#endif
  } else {
    return 0;
  }
  double hz = m.ghz * 1e9;
  double t[CG_FLOOR_TERMS] = {0};
  if (in.tc && m.tc > 0) {
    t[0] = in.tc_lanes / (sms * m.tc * hz);
  } else if (b == &CPU_BACKEND) {
    t[0] = in.lanes / (m.issue * m.vec * m.per_lane * hz);
    t[1] = in.fp_lanes / (m.fp_pipes * m.vec * m.fp_per_lane * hz);
  } else {
    t[0] = in.lanes / (issue * m.vec * m.per_lane * hz);
    t[1] = in.fp_lanes / (issue * m.vec * m.fp_per_lane * hz);
  }
  t[2] = in.load_bytes / (sms * m.load * hz);
  t[3] = in.store_bytes / (sms * m.store * hz);
  t[4] = in.load_bytes > m.cache ? (in.load_bytes - m.cache) / (m.mem_gbs * 1e9) : 0;
  double floor = 0;
  for (u32 i = 0; i < CG_FLOOR_TERMS; i++) {
    t[i] *= 1e6;
    floor = t[i] > floor ? t[i] : floor;
    if (terms != NULL) {
      terms[i] = t[i];
    }
  }
  return floor;
}
