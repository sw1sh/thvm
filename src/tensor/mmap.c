// tensor/mmap.c - lazy, mmap-backed disk tensor (tinygrad's DISK device).
//
// Ported from tinygrad/runtime/ops_disk.py: a disk tensor is a view into
// an mmap of a file.  We map the file region [byte_offset, byte_offset +
// nbytes) read-only + copy-on-write (PROT_READ | MAP_PRIVATE), point a
// CPU TenDesc's buffer straight at the mapped bytes (zero copy; the OS
// pages them in lazily), and defer any device upload to the existing
// UOP_COPY path.  A CPU op over the tensor consumes the mapped bytes
// directly; a COPY to Metal/CUDA uploads.  So no new backend is needed --
// the mmap-backed CPU TenDesc + the existing lazy COPY *is* the disk
// tensor.
//
// mmap requires a page-aligned offset.  tinygrad does exactly this in
// DiskAllocator._copyout_sharded:
//   fd_offset = src.offset - (minor_offset := src.offset % mmap.PAGESIZE)
// so we map from the page-aligned base `byte_offset - minor_offset` for
// `nbytes + minor_offset` bytes and point the buffer at base + minor_offset.
//
// Ownership: the CpuBuf is external (owns_data == 0); its on_release
// munmaps the ORIGINAL mapping (base + maplen, NOT the user-visible
// buffer pointer) and frees the bookkeeping cell.  We never free() an
// mmap; a stray free() on mmap'd memory is undefined behaviour.

#include <pthread.h>   // thvm_file_prefetch_async: background page-cache warm

// Per-mapping bookkeeping carried as the CpuBuf `handle`, so the release
// callback can munmap the exact region it mapped (the page-aligned base
// and full length), independent of the buffer pointer handed to the
// TenDesc (which is offset into the mapping by minor_offset).
// One open descriptor per mapped file, shared by its tensors and closed with
// the last of them: a device upload reads the file through it
// (thvm_disk_buf_file_info), so it reads the file the mappings show even after
// the path has been replaced.
typedef struct {
  int fd;
  u32 refs;       // tensors mapped from the file; 0 marks a free slot
  u64 dev, ino;
} DiskFile;
#define DISK_FILES_CAP 256
static DiskFile DISK_FILES[DISK_FILES_CAP];

// The slot of the file `fd` is open on, taking a reference; NULL when the
// table is full or the descriptor cannot be duplicated.
static DiskFile *disk_file_acquire(int fd, struct stat const *st) {
  DiskFile *spare = NULL;
  for (u32 i = 0; i < DISK_FILES_CAP; i++) {
    DiskFile *f = &DISK_FILES[i];
    if (f->refs == 0) {
      if (spare == NULL) spare = f;
    } else if (f->dev == (u64)st->st_dev && f->ino == (u64)st->st_ino) {
      f->refs++;
      return f;
    }
  }
  if (spare == NULL) return NULL;
  int keep = dup(fd);
  if (keep < 0) return NULL;
  spare->fd   = keep;
  spare->refs = 1;
  spare->dev  = (u64)st->st_dev;
  spare->ino  = (u64)st->st_ino;
  return spare;
}

static void disk_file_release(DiskFile *f) {
  if (f == NULL || f->refs == 0) return;
  if (--f->refs == 0) close(f->fd);
}

typedef struct {
  void *base;     // page-aligned mmap base (the munmap address)
  u64   maplen;   // mmap length in bytes (the munmap length)
  DiskFile *file; // the file's shared descriptor, or NULL
  u64   file_off; // file offset of `base`
} DiskMap;

static void disk_map_release(void *handle) {
  DiskMap *m = (DiskMap *)handle;
  if (m == NULL) return;
  if (m->base != NULL && m->base != MAP_FAILED && m->maplen != 0) {
    munmap(m->base, m->maplen);
  }
  disk_file_release(m->file);
  free(m);
}

// After a disk-mapped weight has been uploaded to a device, its host
// pages are pure duplication of the device copy -- and they were paged
// fully resident by the MADV_WILLNEED prefetch at map time.  Drop them
// with MADV_DONTNEED so they no longer count against RSS; the mapping
// stays valid (file-backed, PROT_READ), so a later CPU read just
// re-faults the bytes from the SSD.  `cpu_buf_id` must be a CPU buf
// whose on_release is disk_map_release (a disk tensor); for any other
// buf this is a no-op.  Without this, a multi-GB safetensors weight set
// is held TWICE during a forward -- the host mmap (~8GB for Qwen3-4B)
// PLUS the device upload (~8GB) -- and the host half is the difference
// between a ~9GB and a ~14GB resident set.
fn void thvm_disk_buf_dontneed(u32 cpu_buf_id) {
  if (CPU_BUFS == NULL || cpu_buf_id == 0 || cpu_buf_id >= CPU_BUFS_NEXT)
    return;
  CpuBuf *b = &CPU_BUFS[cpu_buf_id];
  if (b->on_release != disk_map_release) return;   // not a disk mapping
  DiskMap *m = (DiskMap *)b->handle;
  if (m == NULL || m->base == NULL || m->base == MAP_FAILED || m->maplen == 0)
    return;
  madvise(m->base, (size_t)m->maplen, MADV_DONTNEED);
}

// Background sequential prefetch of a whole safetensors file into the OS
// page cache.  The FLUX cold start faults each weight resident at its first
// matmul (the zero-copy wrap's touch loop, src/backend/metal/_.m); even with
// per-region MADV_WILLNEED that fault-in is serial INSIDE the first forward,
// so the ~6 s of SSD read does not overlap the JIT capture.  Kicking off a
// detached pthread that read()s the file front-to-back at session-build start
// warms the SAME unified page cache the mmaps fault from, so by the time the
// capture's matmuls run the pages are already resident (warm fault = memory
// speed).  read() (not mmap) keeps this independent of the per-tensor maps and
// adds NO extra RSS beyond the page cache the faults would populate anyway.
// Best-effort: any failure (open/read) just leaves the cold fault-in path.
// One reader thread covers a [start, end) byte segment of a file: pread()s it
// front-to-back through a throwaway buffer so the pages land in the unified
// page cache.  Splitting a big file across several segment-readers raises the
// SSD queue depth -- a single sequential reader saturates one I/O stream
// (~1-2 GB/s on this NVMe), but N parallel pread streams hit ~the device's full
// bandwidth, so a 7.7 GB transformer warms in ~1.5 s instead of ~4 s.  This is
// what lets the prefetch fully LEAD the zero-copy fault-in (fault_ms -> ~0).
typedef struct { char path[4096]; u64 start, end; } SegArg;

static void *disk_prefetch_seg(void *vp) {
  SegArg *s = (SegArg *)vp;
  int fd = open(s->path, O_RDONLY);
  if (fd >= 0) {
#ifdef F_RDAHEAD
    fcntl(fd, F_RDAHEAD, 1);
#endif
    enum { CHUNK = 8u << 20 };           // 8 MB pread window
    void *buf = malloc(CHUNK);
    if (buf != NULL) {
      u64 off = s->start;
      while (off < s->end) {
        size_t want = (s->end - off < CHUNK) ? (size_t)(s->end - off) : CHUNK;
        ssize_t n = pread(fd, buf, want, (off_t)off);
        if (n <= 0) break;
        off += (u64)n;
      }
      free(buf);
    }
    close(fd);
  }
  free(s);
  return NULL;
}

// Background page-cache warm of a whole file, split across N parallel
// segment-readers (THVM_PREFETCH_THREADS, default 4).  Detached: the caller
// returns immediately; the readers race ahead of the loaders/fault-in.
typedef struct { char path[4096]; } DiskPrefetchArg;

static void *disk_prefetch_main(void *vp) {
  DiskPrefetchArg *a = (DiskPrefetchArg *)vp;
  static int nthreads = -1;
  if (nthreads < 0) {
    const char *e = getenv("THVM_PREFETCH_THREADS");
    int v = (e != NULL) ? atoi(e) : 4;
    nthreads = (v < 1) ? 1 : (v > 16 ? 16 : v);
  }
  struct stat st;
  u64 sz = 0;
  if (stat(a->path, &st) == 0 && st.st_size > 0) sz = (u64)st.st_size;
  if (sz == 0) { free(a); return NULL; }

  int nseg = nthreads;
  if ((u64)nseg > sz) nseg = 1;
  u64 t0 = cg_now_us();
  pthread_t th[16];
  int spawned = 0;
  u64 seg = (sz + (u64)nseg - 1) / (u64)nseg;
  for (int i = 0; i < nseg; i++) {
    SegArg *s = (SegArg *)malloc(sizeof(*s));
    if (s == NULL) break;
    memcpy(s->path, a->path, strlen(a->path) + 1);
    s->start = (u64)i * seg;
    s->end   = (s->start + seg < sz) ? s->start + seg : sz;
    if (s->start >= s->end) { free(s); continue; }
    if (pthread_create(&th[spawned], NULL, disk_prefetch_seg, s) == 0) spawned++;
    else { disk_prefetch_seg(s); }   // fall back to inline on spawn failure
  }
  for (int i = 0; i < spawned; i++) pthread_join(th[i], NULL);

  if (getenv("THVM_PREFETCH_STATS") != NULL) {
    const char *base = strrchr(a->path, '/');
    fprintf(stderr, "thvm: prefetch done %s -- %llu MB in %llu ms (%d threads)\n",
            base ? base + 1 : a->path, (unsigned long long)(sz >> 20),
            (unsigned long long)((cg_now_us() - t0) / 1000), spawned);
  }
  free(a);
  return NULL;
}

fn void thvm_file_prefetch_async(const char *path) {
  if (path == NULL || path[0] == '\0') return;
  DiskPrefetchArg *a = (DiskPrefetchArg *)malloc(sizeof(*a));
  if (a == NULL) return;
  size_t len = strlen(path);
  if (len >= sizeof(a->path)) { free(a); return; }   // path too long: skip
  memcpy(a->path, path, len + 1);
  pthread_t th;
  if (pthread_create(&th, NULL, disk_prefetch_main, a) != 0) { free(a); return; }
  pthread_detach(th);
}


// True iff `cpu_buf_id` is a disk-mmap CpuBuf (its on_release is
// disk_map_release).  Used by materialize_copy to decide whether a
// CPU->Metal COPY can be served by a zero-copy newBufferWithBytesNoCopy
// wrap of the underlying mmap instead of a staged upload.
fn int thvm_disk_buf_is_mapped(u32 cpu_buf_id) {
  if (CPU_BUFS == NULL || cpu_buf_id == 0 || cpu_buf_id >= CPU_BUFS_NEXT)
    return 0;
  return CPU_BUFS[cpu_buf_id].on_release == disk_map_release;
}

// For a disk-mmap CpuBuf, return its page-aligned mmap base + length and the
// within-map byte offset (minor) at which the buffer's bytes start (data -
// base).  Returns 0 (not a disk mapping / bad handle) without touching the
// out params, 1 on success.  materialize_copy wraps [base, base+maplen) as a
// borrowed MTLBuffer and threads `minor` into the dst view.offset so the GPU
// reads land on the weight's first byte.
fn int thvm_disk_buf_map_info(u32 cpu_buf_id, void **base_out, u64 *maplen_out,
                              u64 *minor_out) {
  if (!thvm_disk_buf_is_mapped(cpu_buf_id)) return 0;
  CpuBuf  *b = &CPU_BUFS[cpu_buf_id];
  DiskMap *m = (DiskMap *)b->handle;
  if (m == NULL || m->base == NULL || m->base == MAP_FAILED || m->maplen == 0)
    return 0;
  u64 minor = (u64)((char *)b->data - (char *)m->base);
  if (minor >= m->maplen) return 0;                // malformed: data outside map
  if (base_out)   *base_out   = m->base;
  if (maplen_out) *maplen_out = m->maplen;
  if (minor_out)  *minor_out  = minor;
  return 1;
}

// An open descriptor of the file behind a disk tensor's mapping and the file
// offset of the map base thvm_disk_buf_map_info reports, so a device upload can
// read the bytes from the file instead of faulting the mapping in; 0 when the
// tensor has none.  The descriptor stays open while the tensor lives.
fn int thvm_disk_buf_file_info(u32 cpu_buf_id, int *fd_out, u64 *file_off_out) {
  if (!thvm_disk_buf_is_mapped(cpu_buf_id)) return 0;
  DiskMap *m = (DiskMap *)CPU_BUFS[cpu_buf_id].handle;
  if (m == NULL || m->file == NULL) return 0;
  if (fd_out)       *fd_out       = m->file->fd;
  if (file_off_out) *file_off_out = m->file_off;
  return 1;
}

// Background fault-in of a disk-mmap weight's pages into THIS process.  The
// inverse of thvm_disk_buf_dontneed: it touches one byte per page across the
// weight's whole mapping so the OS faults every page resident, then returns
// without blocking (a detached pthread does the touching).  TDiskPrefetchAsync
// only warms the OS PAGE CACHE (a read() of the file); the per-process minor
// fault that maps those cached pages into THIS address space still happens
// serially at the first matmul (the zero-copy wrap's touch loop, metal/_.m).
// Calling this on the transformer weights during STAGE 1 (Qwen encode), while
// the transformer is idle, moves that minor fault OFF the STAGE-2 critical
// path: by the time the velocity sample first binds a transformer weight its
// pages are already resident, so the wrap's touch loop finds nothing to fault.
// Best-effort: a non-disk / unmapped buf is a no-op; a spawn failure faults
// inline (still correct, just not overlapped).  One reader thread covers a
// [off, end) page-stride segment of the mapping; splitting across N threads
// raises the fault-stream concurrency to ~full SSD bandwidth (same rationale
// as zc_parallel_touch).
typedef struct {
  char const *base;
  u64 off, end, page;
} DiskWarmSeg;

static void *disk_warm_seg(void *vp) {
  DiskWarmSeg *s = (DiskWarmSeg *)vp;
  volatile char sink = 0;
  for (u64 o = s->off; o < s->end; o += s->page) sink ^= s->base[o];
  (void)sink;
  free(s);
  return NULL;
}

typedef struct {
  char const *base;
  u64 maplen, page;
  int nthreads;
} DiskWarmArg;

static void *disk_warm_main(void *vp) {
  DiskWarmArg *a = (DiskWarmArg *)vp;
  u64 npages = (a->maplen + a->page - 1u) / a->page;
  int nseg = a->nthreads;
  if ((u64)nseg > npages) nseg = (int)(npages > 0u ? npages : 1u);
  u64 segpages = (npages + (u64)nseg - 1u) / (u64)nseg;
  u64 seg = segpages * a->page;
  if (seg == 0u) seg = a->page;
  pthread_t th[16];
  int spawned = 0;
  for (int i = 0; i < nseg && i < 16; i++) {
    u64 o = (u64)i * seg;
    if (o >= a->maplen) break;
    DiskWarmSeg *s = (DiskWarmSeg *)malloc(sizeof(*s));
    if (s == NULL) break;
    s->base = a->base;
    s->off  = o;
    s->end  = (o + seg < a->maplen) ? o + seg : a->maplen;
    s->page = a->page;
    if (pthread_create(&th[spawned], NULL, disk_warm_seg, s) == 0) spawned++;
    else disk_warm_seg(s);   // inline fallback on spawn failure
  }
  for (int i = 0; i < spawned; i++) pthread_join(th[i], NULL);
  free(a);
  return NULL;
}

fn void thvm_disk_buf_warm_async(u32 cpu_buf_id) {
  void *base = NULL;
  u64 maplen = 0u, minor = 0u;
  if (!thvm_disk_buf_map_info(cpu_buf_id, &base, &maplen, &minor)) return;
  if (base == NULL || maplen == 0u) return;
  static int nthreads = -1;
  if (nthreads < 0) {
    const char *e = getenv("THVM_FAULT_THREADS");
    if (e == NULL) e = getenv("THVM_PREFETCH_THREADS");
    int v = (e != NULL) ? atoi(e) : 8;
    nthreads = (v < 1) ? 1 : (v > 16 ? 16 : v);
  }
  DiskWarmArg *a = (DiskWarmArg *)malloc(sizeof(*a));
  if (a == NULL) return;
  a->base     = (char const *)base;
  a->maplen   = maplen;
  a->page     = (u64)sysconf(_SC_PAGESIZE);
  if (a->page == 0u) a->page = 4096u;
  a->nthreads = nthreads;
  pthread_t th;
  if (pthread_create(&th, NULL, disk_warm_main, a) != 0) {
    disk_warm_main(a);   // run inline (blocking) if the spawn fails
    return;
  }
  pthread_detach(th);
}

// Map [byte_offset, byte_offset + nbytes) of `path` read-only and wrap it
// as a CPU TAG_TEN of the given dtype + shape.  Returns 0 (an invalid
// Term, all-zero) on any failure; callers must check.  The mapping is
// released (munmap) when the tensor's buffer refcount drops to zero, via
// the cpu_buf_free on_release hook.
fn Term thvm_tensor_mmap(const char *path, u64 byte_offset, u64 nbytes,
                         u32 dtype, u32 ndim, const u32 *dims) {
  if (path == NULL || nbytes == 0u || ndim > MAX_DIM || (ndim > 0u && dims == NULL)) {
    return 0;
  }

  // Sanity: the logical element count must match the requested byte span
  // for the given dtype, so a malformed header can't hand us a view that
  // reads past the bytes it claims.
  u64 numel = 1u;
  for (u32 i = 0u; i < ndim; i++) {
    u64 d = (u64)dims[i];
    if (d != 0u && numel > UINT64_MAX / d) {
      fprintf(stderr, "tensor_mmap: shape product overflows u64\n");
      return 0;
    }
    numel *= d;
  }
  if (dtype_storage_bytes(dtype, numel) != nbytes) {
    fprintf(stderr,
      "tensor_mmap: byte span %llu != dtype %s * numel %llu = %llu\n",
      (unsigned long long)nbytes, dtype_name(dtype),
      (unsigned long long)numel,
      (unsigned long long)dtype_storage_bytes(dtype, numel));
    return 0;
  }

  int fd = open(path, O_RDONLY);
  if (fd < 0) {
    fprintf(stderr, "tensor_mmap: open(%s) failed\n", path);
    return 0;
  }

  // The file must actually contain [byte_offset, byte_offset + nbytes).
  struct stat st;
  if (fstat(fd, &st) != 0) {
    fprintf(stderr, "tensor_mmap: fstat(%s) failed\n", path);
    close(fd);
    return 0;
  }
  if (st.st_size < 0 || byte_offset > (u64)st.st_size
      || nbytes > (u64)st.st_size - byte_offset) {
    fprintf(stderr,
      "tensor_mmap: file %s is %lld bytes; need offset %llu + %llu\n",
      path, (long long)st.st_size,
      (unsigned long long)byte_offset, (unsigned long long)nbytes);
    close(fd);
    return 0;
  }

  // Page-align the offset: mmap demands a page-multiple offset, so map
  // from the page-aligned base and point the buffer at base + minor.
  long pgl = sysconf(_SC_PAGESIZE);
  u64  page = (pgl > 0) ? (u64)pgl : 4096u;
  u64  minor = byte_offset % page;
  u64  map_off = byte_offset - minor;
  u64  map_len = nbytes + minor;

  // Read-only + private: PROT_READ keeps the file immutable through the
  // view; MAP_PRIVATE means any (disallowed) write would copy-on-write
  // rather than scribble the file.  Lazy paging is automatic.
  void *base = mmap(NULL, (size_t)map_len, PROT_READ, MAP_PRIVATE,
                    fd, (off_t)map_off);
  DiskFile *file = (base == MAP_FAILED) ? NULL : disk_file_acquire(fd, &st);
  // The fd may be closed immediately: the mapping keeps its own reference
  // to the underlying file object (POSIX mmap semantics).
  close(fd);
  if (base == MAP_FAILED) {
    fprintf(stderr, "tensor_mmap: mmap(%s) failed\n", path);
    return 0;
  }
  // Prefetch: a disk tensor is mapped only to be read once (upload to a
  // device, or a CPU op).  Without a hint the first read faults pages in
  // one-by-one off the SSD in access order -- for a multi-GB weight file
  // mapped as ~hundreds of scattered tensors that is ~0.8 GB/s of random
  // faults.  MADV_WILLNEED kicks off async sequential readahead per region
  // so the bytes are resident (near SSD sequential bandwidth) by the time
  // the upload reads them.  Best-effort: ignore the return (an unsupported
  // hint just leaves the lazy-fault behaviour unchanged).
  //
  // THVM_MMAP_NO_WILLNEED disables it: TSafeTensorLoad maps EVERY tensor in
  // a file up front, so WILLNEED faults the WHOLE multi-GB file resident at
  // load time (the Qwen3-4B encoder pages ~8GB before a single weight is
  // uploaded).  Paired with the upload-time MADV_DONTNEED (materialize_copy),
  // leaving WILLNEED off keeps the host working set to roughly one weight at
  // a time -- each weight faults in only when the upload reads it, then its
  // pages are dropped -- trading a little cold-start readahead for a much
  // smaller peak RSS on a memory-bound, upload-everything-once forward.
  static int no_willneed = -1;
  if (no_willneed < 0) {
    const char *e = getenv("THVM_MMAP_NO_WILLNEED");
    no_willneed = (e != NULL && e[0] != '0') ? 1 : 0;
  }
  if (!no_willneed) madvise(base, (size_t)map_len, MADV_WILLNEED);

  void *buf = (void *)((char *)base + minor);

  DiskMap *m = (DiskMap *)malloc(sizeof(DiskMap));
  if (m == NULL) {
    munmap(base, (size_t)map_len);
    disk_file_release(file);
    return 0;
  }
  m->base     = base;
  m->maplen   = map_len;
  m->file     = file;
  m->file_off = map_off;

  if (TENS_NEXT >= TENS_CAP) {
    fprintf(stderr, "tensor_mmap: out of descriptor slots\n");
    disk_map_release(m);
    return 0;
  }
  u32 id = TENS_NEXT++;
  TenDesc *d = &TENS[id];
  Shape shape;
  shape.ndim = ndim;
  for (u32 i = 0u; i < ndim && i < MAX_DIM; i++) shape.dims[i] = dims[i];
  for (u32 i = ndim; i < MAX_DIM; i++)           shape.dims[i] = 0u;
  d->dtype         = dtype;
  d->refcount      = 1;
  d->view          = view_create(shape);
  d->prior_views   = NULL;
  d->nviews        = 0;
  d->requires_grad = 0;
  d->grad          = 0;
  d->assign_kvar_id = 0;
  // The disk tensor is always CPU-resident: a CPU op reads the mapped
  // bytes directly; a non-CPU realize routes through UOP_COPY, which
  // uploads.  Mirror tensor_from_na_host's force-CPU residency.
  d->backend       = &CPU_BACKEND;
  d->producer_kid  = 0;
  // External buffer: munmap (not free) on release, via disk_map_release.
  d->buf_id        = cpu_buf_alloc_external(buf, nbytes, disk_map_release, m);

  return term_new(0, TAG_TEN, dtype, id);
}
