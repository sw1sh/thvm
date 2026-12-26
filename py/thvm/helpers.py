"""A subset of tinygrad's helpers.py."""
from __future__ import annotations

import contextlib
import functools
import gzip
import os
import pathlib
import sys
import time
import urllib.request
from typing import Any

# tinygrad helpers.py:17
OSX, WIN = sys.platform == "darwin", sys.platform == "win32"


def argfix(*x):
    """A single tuple or list argument stands for the arguments themselves
    (tinygrad helpers.py:24-28)."""
    if x and x[0].__class__ in (tuple, list):
        if len(x) != 1:
            raise ValueError(f"bad arg {x}")
        return tuple(x[0])
    return x


def prod(x, start=1):
    for v in x:
        start = start * v
    return start


def ceildiv(num, amt): return -(num // -amt)
def make_tuple(x, cnt: int) -> tuple: return (x,) * cnt if isinstance(x, int) else tuple(x)
def argsort(x): return type(x)(sorted(range(len(x)), key=x.__getitem__))
def polyN(x, p): return functools.reduce(lambda acc, c: acc * x + c, p, 0.0)
def round_up(num: int, amt: int) -> int: return (num + amt - 1) // amt * amt
def all_int(t) -> bool: return all(isinstance(s, int) for s in t)
def flatten(l): return [item for sublist in l for item in sublist]
def dedup(x): return list(dict.fromkeys(x))


def getenv(key: str, default: Any = 0):
    """The env var cast to the default's type (tinygrad helpers.py:162)."""
    return type(default)(os.environ.get(key, default))


class Context(contextlib.ContextDecorator):
    """tinygrad's Context (helpers.py:169-177), which also exports each key to the
    environment, where the C runtime reads its knobs."""

    def __init__(self, **kwargs):
        self.kwargs = kwargs

    def _recreate_cm(self):
        # ContextDecorator otherwise reuses self, so a recursive call would
        # overwrite the saved state.
        return Context(**self.kwargs)

    def __enter__(self):
        self.saved_vars = {k: ContextVar._cache[k].value
                           for k in self.kwargs if k in ContextVar._cache}
        self.saved_env = {k: os.environ.get(k) for k in self.kwargs}
        for k, v in self.kwargs.items():
            if k in ContextVar._cache:
                ContextVar._cache[k].value = v
            os.environ[k] = str(v)
        return self

    def __exit__(self, *exc):
        for k, v in self.saved_vars.items():
            ContextVar._cache[k].value = v
        for k, old in self.saved_env.items():
            if old is None:
                os.environ.pop(k, None)
            else:
                os.environ[k] = old


class ContextVar:
    """tinygrad's ContextVar (helpers.py:179-191): a knob seeded from the environment
    that Context overrides for a block."""

    _cache: dict[str, "ContextVar"] = {}

    def __init__(self, key: str, default_value: Any):
        if key in ContextVar._cache:
            raise RuntimeError(f"attempt to recreate ContextVar {key}")
        ContextVar._cache[key] = self
        self.value, self.key = getenv(key, default_value), key

    def __bool__(self):
        return bool(self.value)

    def __eq__(self, x):
        return self.value == x

    def __ge__(self, x):
        return self.value >= x

    def __gt__(self, x):
        return self.value > x

    def __lt__(self, x):
        return self.value < x


# tinygrad helpers.py:240: BatchNorm uses batch statistics and the optimizers
# step only while it is set.
TRAINING = ContextVar("TRAINING", 0)

# tinygrad helpers.py: 0 keeps a realize out of the TinyJit capture around it.
CAPTURING = ContextVar("CAPTURING", 1)

# tinygrad helpers.py:288, accepted and ignored: nn.Embedding is the same either way.
USE_ATOMICS = ContextVar("USE_ATOMICS", 0)

# tinygrad helpers.py:236 and 238; bench/gpt2 reads DEBUG for its timing print and
# JIT to pick forward_jit.
DEBUG: int = getenv("DEBUG", 0)
JIT: int = getenv("JIT", 1)


class Timing:
    """tinygrad's Timing (helpers.py:313-318)."""

    def __init__(self, prefix: str = "", on_exit=None, enabled: bool = True):
        self.prefix, self.on_exit, self.enabled = prefix, on_exit, enabled

    def __enter__(self):
        self.st = time.perf_counter_ns()
        return self

    def __exit__(self, *exc):
        self.et = time.perf_counter_ns() - self.st
        if self.enabled:
            suffix = self.on_exit(self.et) if self.on_exit else ""
            print(f"{self.prefix}{self.et*1e-6:.2f} ms" + suffix)


def fetch(url: str, name: "pathlib.Path | str | None" = None,
          subdir: str | None = None, gunzip: bool = False, allow_caching: bool = True,
          headers: "dict[str, str]" = {}, sha256: str | None = None) -> pathlib.Path:
    """tinygrad's fetch (helpers.py:478-516 at 3f62a5df): the local path of `url`, downloaded once
    into tinygrad's own cache dir, so what tinygrad already fetched is reused.  A file that is
    shorter than the server says, or has another sha256, is refused."""
    import hashlib
    if url.startswith(("/", ".")):
        return pathlib.Path(url)
    if name is not None and (isinstance(name, pathlib.Path) or "/" in str(name)):
        fp = pathlib.Path(name)
    else:
        cache = pathlib.Path(
            os.environ.get("XDG_CACHE_HOME",
                           pathlib.Path.home() / "Library" / "Caches"
                           if OSX
                           else pathlib.Path.home() / ".cache")) / "tinygrad" / "downloads"
        if subdir:
            cache = cache / subdir
        fname = name if name is not None else hashlib.md5(url.encode()).hexdigest()
        if headers:
            lines = "\n".join(f"{k.strip()}:{v.strip()}" for k, v in sorted(headers.items()))
            fname += "_" + hashlib.md5(lines.encode()).hexdigest()
        fp = cache / (fname + (".gunzip" if gunzip else ""))
    if (not fp.is_file() or not allow_caching
            or (sha256 and hashlib.sha256(fp.read_bytes()).hexdigest() != sha256)):
        fp.parent.mkdir(parents=True, exist_ok=True)
        tmp = fp.parent / (fp.name + ".tmp")
        print(f"fetching {url}")
        req = urllib.request.Request(url, headers={"User-Agent": "thvm", **headers})
        with urllib.request.urlopen(req) as r, open(tmp, "wb") as f:
            src = gzip.GzipFile(fileobj=r) if gunzip else r
            total = 0 if gunzip else int(r.headers.get("content-length", 0))
            done, h = 0, hashlib.sha256()
            while chunk := src.read(16384):
                f.write(chunk)
                h.update(chunk)
                done += len(chunk)
                if total:
                    sys.stderr.write(f"\r  {done/1e6:.1f}/{total/1e6:.1f} MB")
                    sys.stderr.flush()
        sys.stderr.write("\n")
        if done < total:
            raise RuntimeError(f"fetch size incomplete, {done} < {total}")
        if sha256 and h.hexdigest() != sha256:
            raise RuntimeError(f"fetch sha mismatch, expected {sha256} but got {h.hexdigest()}")
        tmp.rename(fp)
    return fp


_COLORS = {"red": 31, "green": 32, "yellow": 33, "blue": 34,
           "magenta": 35, "cyan": 36, "white": 37}


def colored(s, color: str | None = None, background=False):
    if color is None or not sys.stdout.isatty():
        return str(s)
    code = _COLORS.get(color, 37) + (10 if background else 0)
    return f"\033[{code}m{s}\033[0m"


class _Trange:
    """tqdm's iteration and set_description, the latter a status line on stderr."""
    def __init__(self, iterable):
        self._it = iterable
        self._t0 = time.time()

    def __iter__(self):
        for x in self._it:
            yield x

    def set_description(self, desc: str):
        sys.stderr.write("\r" + desc + " " * 4)
        sys.stderr.flush()


def trange(n, **_):
    return _Trange(range(n))


def tqdm(iterable, **_):
    return _Trange(iterable)


class _Counters(type):
    """The C runtime's counts from start, less those at the last reset; mem_used is never reset."""

    def _count(cls, i):
        from .tensor import _TH
        return _TH.global_counters()[i] - (cls._base[i] if i < 3 else 0)

    def _set(cls, i, v):
        from .tensor import _TH
        cls._base[i] = _TH.global_counters()[i] - v

    kernel_count = property(lambda c: c._count(0), lambda c, v: c._set(0, v))
    global_ops = property(lambda c: c._count(1), lambda c, v: c._set(1, v))
    global_mem = property(lambda c: c._count(2), lambda c, v: c._set(2, v))
    mem_used = property(lambda c: c._count(3))


class GlobalCounters(metaclass=_Counters):
    """tinygrad's GlobalCounters (helpers.py:296-304): kernels run since the last reset and their
    estimated ops and bytes (tinygrad's Estimates, counted at each dispatch), and the bytes of every
    live buffer."""
    time_sum_s = 0.0
    _base = [0, 0, 0]

    @classmethod
    def reset(cls):
        # Imported here: tensor imports this module.
        from .tensor import _TH
        cls._base = list(_TH.global_counters()[:3])
        cls.time_sum_s = 0.0
        # A step boundary frees what died since the last reclaim, tightening the peak
        # of a loop that calls it.
        _TH.reclaim_if_due(force=True)


def function(fn):
    """tinygrad's @function (function.py:107-113), here a passthrough that captures
    no call graph."""
    return fn
