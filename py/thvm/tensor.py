"""tinygrad's Tensor surface (365f87a8a is the spec) over a thvm term.

A Tensor is a thvm term plus its dtype and shape.  Methods build the UOp graph
through the Thvm bridge; realize() (implicit in numpy(), item() and tolist())
runs thvm's materialize, schedule and dispatch, and backward() its chain rule.
"""
from __future__ import annotations

import ctypes
import functools
import hashlib
import itertools
import math
import time
import weakref

import numpy as np

from .device import Device
from .dtypes import (DType, dtypes, from_thvm_id, least_upper_dtype, sum_acc_dtype, to_dtype,
                     _from_np_dtype, _to_np_dtype)
from ._misc import JitError, capturing
from .helpers import CAPTURING, TRAINING, argfix, argsort, ceildiv, getenv, make_tuple
from .mixin import OpMixin, _align_left
from .thvm import K, Term, Thvm
from .uop_ops import UOp


_TH = Thvm()
_TAG_TEN = K.TAG_TEN
_TAG_UOP = K.TAG_UOP

# Each TAG_TEN tid -> its Tensor, so backward() can fill .grad on the in-scope float leaves
# (tinygrad tensor.py:485-494); weak values, so a dead Tensor drops out.
_LEAF_TENSORS: "weakref.WeakValueDictionary[int, Tensor]" = \
    weakref.WeakValueDictionary()

# Each float full still a lazy constant: backward() makes it a leaf (Tensor.ones as a weight).
# Keyed by id: a WeakSet finds a member by ==, which on Tensors builds an elementwise compare.
_LAZY_FULLS: "weakref.WeakValueDictionary[int, Tensor]" = weakref.WeakValueDictionary()
# Each full made with storage (Tensor.full and its kin): tinygrad's is a store into an ALLOC
# (mixin/creation.py full), so realize() gives it a buffer and a write through a view of it lands in
# it.  thvm keeps it a lazy constant until one of those happens (_lazy_full).
_FULLS: "weakref.WeakValueDictionary[int, Tensor]" = weakref.WeakValueDictionary()
# Tensors whose term is a pending UOP_ASSIGN or AFTER.  Every realize takes them along, so one fired
# inside another tensor's realize never stays a term whose kernel the kernel GC strips.
_PENDING_ASSIGNS: "weakref.WeakValueDictionary[int, Tensor]" = weakref.WeakValueDictionary()


def _realize_now(t: "Tensor", *lst: "Tensor", share: bool = False) -> "Tensor":
    """Realize t and lst into buffers whatever they read: the data reads, contiguous() and the leaves
    backward() needs; `share` for tinygrad's own realize (see _becomes).  A TinyJit capture does not
    record it under CAPTURING=0, as tinygrad's."""
    if not capturing or CAPTURING:
        return t._realize(*lst, share=share)
    _TH.jit_pause()
    try:
        return t._realize(*lst, share=share)
    finally:
        _TH.jit_resume()


def _becomes(ts, old, assigns, share: bool) -> None:
    """tinygrad's _apply_map_to_tensors after a realize (tensor.py:22-36): every other live tensor
    reading an assign the realize ran (`assigns`, taken before it, as a realize rewrites the nodes
    it fires in place) reads what it wrote, so the assign never fires again, and one reading a
    contiguous() it lowered (a STAGE) reads its buffer, so it never computes again.  A realized
    root's other node maps to its buffer only under `share`, tinygrad's realize of the tensor's own
    node: numpy() realizes a contiguous() of it there, which no other tensor reads.  Neither a node
    that reads no buffer (a full, an arange) nor a view of a buffer maps, as tinygrad gives neither
    a buffer of its own, and every equal construction shares the node."""
    roots = [(o, t.term) for t, o in zip(ts, old)
             if int(o) != int(t.term) and _TH.term_tag(o) == _TAG_UOP
             and (_holds_buffer(o)
                  or share and not _TH.term_reads_no_buffer(o) and _TH.view_chain(o) is None)]
    pairs = {int(a): (a, d) for a, d in assigns}
    pairs |= {int(o): (o, n) for o, n in roots}
    if not pairs:
        return
    done = {id(t) for t in ts}
    scope = [x for x in list(Thvm.live_terms) if id(x) not in done]
    frm, to = zip(*pairs.values())
    for x, r in zip(scope, _TH.uop_substitute_many([x.term for x in scope], frm, to)):
        if int(r) != int(x.term):
            x.term = r
            x._pin(lazy=x._pin_id != 0)


def _holds_buffer(t) -> bool:
    """Whether t is a pending write into a buffer: an ASSIGN, or an AFTER (a write through a view)."""
    return _TH.term_tag(t) == _TAG_UOP and _TH.term_ext(t) in (K.ASSIGN, K.AFTER)


def _is_stage(t) -> bool:
    """Whether t is a pending contiguous(), tinygrad's STAGE (a bare BUFFERIZE)."""
    return _TH.term_tag(t) == _TAG_UOP and _TH.term_ext(t) == K.BUFFERIZE


def _lazy_full(t) -> bool:
    """Whether t is a full with no buffer yet, its constant or a lazy setitem merge into it."""
    return _FULLS.get(id(t)) is t and _TH.term_reads_no_buffer(t.term)


def _has_storage(t) -> bool:
    """Whether t is a buffer, a pending write into one, or a view of either."""
    while t._view is not None:
        t = t._view[0]
    return int(_TH.term_tag(t.term)) == _TAG_TEN or _holds_buffer(t.term)


def _refresh_views(base: "Tensor") -> None:
    """After a write into base's storage, every live view of it, at any depth, reads after the write,
    as tinygrad's assign moves each tensor whose storage_base is the written one past the store
    (tensor.py assign).  A computation over the old state is no view and keeps it, and so does a view
    a realize gave a buffer of its own, which tinygrad's would have aliased."""
    root = base
    while root._view is not None:
        root = root._view[0]
    buf = _TH.ten_get_buf_id(_TH.assign_base(root.term))
    kids: "dict[int, list[Tensor]]" = {}
    for x in list(Thvm.live_terms):
        if x._view is not None:
            kids.setdefault(id(x._view[0]), []).append(x)
    todo = [base]
    while todo:
        p = todo.pop()
        for x in kids.get(id(p), ()):
            if _TH.term_tag(x.term) == _TAG_TEN and _TH.ten_get_buf_id(x.term) != buf:
                continue
            x.term = x._view[1](p).term
            todo.append(x)


def _realize_pending() -> None:
    """Realize every pending assign (a TinyJit capture starts with none outside its function)."""
    for t in list(_PENDING_ASSIGNS.values())[:1]:
        t.realize()

# The next pin handle (_pin).  Tensor allocation and realize call reclaim_if_due(), which bounds
# memory without GlobalCounters.reset(); both are safe points, where every term still needed is
# held by a live Tensor, never only as a raw integer in a local.
_PIN_NEXT = 1

# Every Tensor's raw term is a root of the deferred heap collection, which
# rebinds it when its cells move (Thvm._collect).
_LIVE_ADD = Thvm.live_terms.add


def _native_indexing() -> bool:
    """Gather / scatter kernels run on the CPU backend only (emit declines them on a GPU), so the
    native UOP_GATHER / UOP_SCATTER are built only when DEV picked the CPU."""
    return Device.DEFAULT == "CPU"


def _host_data(arr: np.ndarray, dt: DType) -> "np.ndarray | bytes":
    """arr's elements in dt's storage, contiguous; bf16 and fp8 go through the C f32 conversion."""
    if dt.np_dtype is not None:
        return np.ascontiguousarray(arr, dtype=dt.np_dtype)
    src = np.ascontiguousarray(arr, dtype=np.float32)
    out = (ctypes.c_uint8 * (src.size * dt.itemsize))()
    _TH.dtype_from_f32(out, dt.thvm_id, src, src.size)
    return bytes(out)


# An int crosses into C as a double, which holds one exactly to 2**53; a wider one takes a buffer.
_EXACT_INT = 2**53


def _lazy_int(v) -> bool:
    return not isinstance(v, int) or -_EXACT_INT <= v <= _EXACT_INT


def _const_broadcast(value, shape, dtype: DType) -> "Tensor":
    """A lazy constant of `shape`, EXPAND(RESHAPE(CONST)) with no host buffer, like tinygrad's
    const_like (uop/ops.py:603-605)."""
    shape = tuple(int(d) for d in shape)
    if isinstance(value, int) and not isinstance(value, bool) and dtypes.is_int(dtype):
        # An int wraps to the dtype, as tinygrad's const renders in C: 0xFFFFFFFF in int32 is -1.
        bits = 8 * dtype.itemsize
        value &= (1 << bits) - 1
        if not dtypes.is_unsigned(dtype) and value >> (bits - 1):
            value -= 1 << bits
        if not _lazy_int(value):
            return Tensor(np.full(shape, value, dtype=_to_np_dtype(dtype)), dtype=dtype)
    return Tensor._from_nn(_TH.nn("full", [], [dtype.thvm_id, *shape], [float(value)]), "full")


def _promote(a: "Tensor", b: "Tensor") -> "tuple[Tensor, Tensor]":
    """A mixed pair in its least_upper_dtype (tinygrad mixin/elementwise.py:24-34)."""
    if a._dtype != b._dtype:
        dt = least_upper_dtype(a._dtype, b._dtype)
        return a.cast(dt), b.cast(dt)
    return a, b


def _conv_opts(n: int, groups, stride, dilation, padding, output_padding=None) -> list[int]:
    """A conv's py_nn_* options over n spatial axes: groups, stride[n], dilation[n], then
    (begin, end) per axis in axis order from tinygrad's int, per-axis or per-side (last axis
    first) padding (helpers.py:57-62), then output_padding[n]."""
    tup = (lambda v: (int(v),) * n if isinstance(v, int) else tuple(int(x) for x in v))
    if isinstance(padding, int):
        pads = [padding] * (2 * n)
    elif len(padding) == n:
        pads = [int(q) for q in padding for _ in (0, 1)]
    elif len(padding) == 2 * n:
        pads = [int(q) for pair in zip(padding[-2::-2], padding[::-2]) for q in pair]
    else:
        raise ValueError(f"padding {padding} does not fit {n} spatial axes")
    opts = [groups, *tup(stride), *tup(dilation), *pads]
    return opts if output_padding is None else opts + list(tup(output_padding))


def _normalize_pairs(arg, shape, full):
    """A shrink / pad argument as a flat [b0, e0, b1, e1, ...] list, from tinygrad's per-axis pairs
    (a None pair is full(axis size)) or an already-flat int list."""
    seq = list(arg)
    is_pairs = any(x is None or isinstance(x, (tuple, list)) for x in seq)
    if not is_pairs:
        return [int(x) for x in seq]
    out: list[int] = []
    for i, x in enumerate(seq):
        if x is None:
            b, e = full(shape[i])
        else:
            b, e = x
        out += [int(b), int(e)]
    return out


def _wrap_other(self_t: "Tensor", other) -> "Tensor":
    """A Python scalar as a weak rank-0 CONST (tinygrad mixin/elementwise.py:21-34): it takes the
    tensor's dtype, except that a float scalar makes an int operation float32."""
    if isinstance(other, Tensor):
        return other
    dtype = self_t._dtype
    if isinstance(other, float) and not dtypes.is_float(self_t._dtype):
        dtype = dtypes.float32
    elif isinstance(other, int) and not isinstance(other, bool) and dtype == dtypes.bool:
        dtype = dtypes.int32
    if np.ndim(other) > 0:
        return Tensor(np.asarray(other, dtype=_to_np_dtype(dtype)), dtype=dtype)
    return _const_broadcast(other, (), dtype)


def _outside(t: "Tensor", x) -> bool:
    """Whether x is a Python int that t's int dtype cannot hold: _wrap_other wraps it, where tinygrad
    keeps a Python number weak.  A wrapped one is right in a sum, a product or a bit op alone."""
    return (isinstance(x, int) and not isinstance(x, bool) and dtypes.is_int(t._dtype)
            and not t._dtype.min <= x <= t._dtype.max)


class _TensorMeta(type):
    # tinygrad replaced Tensor.training with the TRAINING ContextVar (#16774); without this,
    # `Tensor.training = True` would set a class attribute nothing reads.
    @property
    def training(cls):
        raise AttributeError(_TRAINING_MOVED)

    @training.setter
    def training(cls, mode):
        raise AttributeError(_TRAINING_MOVED)


_TRAINING_MOVED = ("Tensor.training was removed (tinygrad #16774): use "
                   "`with Context(TRAINING=1):` or `@Context(TRAINING=1)`")


class Tensor(OpMixin, metaclass=_TensorMeta):
    """A thvm term (a lazy UOp graph or a realized TAG_TEN) plus its dtype and shape."""

    __slots__ = ("term", "_dtype", "_shape", "is_param", "grad",
                 "_pin_id", "_view", "_weak", "__weakref__")

    # Identity hashing: __eq__ is overridden to build an elementwise mask
    # (tinygrad semantics), which would otherwise make Tensor unhashable.
    def __hash__(self):
        return id(self)

    # tinygrad tensor.py:168, 561.  Without these __len__ would answer: `if x == y:` and
    # `x in tensors` would hold for any nonempty x.
    def __bool__(self): raise TypeError("__bool__ on Tensor is not defined")
    def __delitem__(self, indices): raise TypeError("Tensor does not support deleting items")

    # ---- construction --------------------------------------------------

    def __init__(self, data=None, dtype: DType | None = None,
                 device: str | None = None):
        Device.canonicalize(device)
        if isinstance(data, Tensor):
            data = data if dtype is None else data.cast(to_dtype(dtype))
            self.term = data.term
            self._dtype = data._dtype
            self._shape = data._shape
        elif isinstance(data, UOp) and not isinstance(data, int):
            self.term = data._term
            self._dtype = data.dtype
            self._shape = data.shape
        elif data is None:
            self.term = Term(0)
            self._dtype = to_dtype(dtype) if dtype is not None else dtypes.default_float
            self._shape = ()
        elif isinstance(data, (bool, int, float)) and _lazy_int(data):
            # A Python scalar is a lazy CONST, as tinygrad's (tensor.py:72-86).
            self._dtype = to_dtype(dtype) if dtype is not None else dtypes.from_py(data)
            self._shape = ()
            self.term = _const_broadcast(data, (), self._dtype).term
            if dtypes.is_float(self._dtype):
                _LAZY_FULLS[id(self)] = self
        else:
            # tinygrad's inference (tensor.py:72-86): a numpy array keeps its dtype, bytes are u8,
            # a Python value takes from_py's.
            if isinstance(data, (np.ndarray, np.generic)):
                dt = to_dtype(dtype) if dtype is not None else _from_np_dtype(data.dtype)
            elif isinstance(data, bytes):
                data, dt = np.frombuffer(data, np.uint8), to_dtype(dtype or dtypes.uint8)
            else:
                dt = to_dtype(dtype) if dtype is not None else dtypes.from_py(data)
            arr = np.asarray(data).astype(_to_np_dtype(dt), copy=False)
            if arr.ndim >= 1 and not arr.flags["C_CONTIGUOUS"]:   # 0-D would become (1,)
                arr = np.ascontiguousarray(arr)
            self._dtype = dt
            self._shape = tuple(int(d) for d in arr.shape)
            _TH.reclaim_if_due()
            self.term = _TH.ten_create(dt.thvm_id, list(self._shape))
            if arr.size > 0:
                _TH.ten_write(self.term, _host_data(arr, dt))
        # is_param only splits an optimizer's list into params and buffers (BatchNorm running
        # stats opt out); backward() fills .grad on every in-scope float leaf regardless.
        self.is_param: bool = True
        self.grad: Tensor | None = None
        self._pin_id = 0
        self._view = None
        # Tensor(5) and Tensor(1.5) have a weak dtype in tinygrad; here the default one, and assign
        # asks this flag.
        self._weak = dtype is None and isinstance(data, (int, float)) and not isinstance(data, bool)
        _LIVE_ADD(self)
        self._pin()

    @classmethod
    def _from_term(cls, term: Term, dtype: DType,
                   shape: tuple[int, ...]) -> "Tensor":
        t = cls.__new__(cls)
        t.term = term
        t._dtype = dtype
        t._shape = tuple(int(d) for d in shape)
        n = 1
        for d in t._shape:
            n *= d
        if n >= K.KVAR_BASE or max(t._shape, default=0) >= K.KVAR_BASE:
            # C dims are u32 and the top 2^28 values mark symbolic dims (src/thvm.h KVAR_BASE).
            raise ValueError(f"shape {t._shape}: thvm shapes hold fewer than 2**32 - 2**28 elements")
        t.is_param = True
        t.grad = None
        t._pin_id = 0
        t._view = None
        t._weak = False
        _LIVE_ADD(t)
        t._pin()
        return t

    # ---- live-tensor pinning (cross-step buffer reclaim) --------------

    def _pin(self, lazy: bool = False) -> None:
        """Pin the term if it is a TAG_TEN (any term with `lazy`), a root for reclaim() and a
        realize's pool rollback, and map a TAG_TEN's tid to self for backward()."""
        global _PIN_NEXT
        is_ten = int(_TH.term_tag(self.term)) == _TAG_TEN
        if not is_ten and not lazy:
            return
        if self._pin_id == 0:
            self._pin_id = _PIN_NEXT
            _PIN_NEXT += 1
        else:
            _TH.pin_drop(self._pin_id)
        _TH.pin_set(self._pin_id, self.term)
        tid = int(_TH.term_val(self.term)) if is_ten else 0
        # An alias of a live leaf (a no-op reshape or broadcast of it) leaves the
        # tid with that leaf, or the alias's death would drop the leaf's grad.
        if tid > 0 and _LEAF_TENSORS.get(tid) is None:
            _LEAF_TENSORS[tid] = self

    def __del__(self):
        pid = getattr(self, "_pin_id", 0)
        if pid:
            try:
                _TH.pin_drop(pid)
            except Exception:
                pass

    # ---- properties ----------------------------------------------------

    @property
    def shape(self) -> tuple[int, ...]: return self._shape
    @property
    def dtype(self) -> DType: return self._dtype
    @property
    def device(self) -> str: return Device.DEFAULT
    @property
    def ndim(self) -> int: return len(self._shape)

    @property
    def uop(self) -> UOp:
        """The term as tinygrad's UOp (thvm.uop.ops): its base, op, realized buffer, store and after."""
        return UOp._of(self)

    @uop.setter
    def uop(self, u: UOp) -> None:
        """Take u's term, as tinygrad's `t.uop = t.uop.after(t.uop.store(v))` makes t the write."""
        self.term = u._term
        self._dtype, self._shape = u.dtype, u.shape
        if _holds_buffer(self.term):
            _PENDING_ASSIGNS[id(self)] = self
            _refresh_views(self)

    def numel(self) -> int:
        n = 1
        for d in self._shape: n *= d
        return n

    @property
    def max_shape(self) -> tuple[int, ...]:
        # tinygrad takes each symbolic dim's maximum (mixin/movement.py:49-53); thvm shapes are
        # concrete (a bound Variable is its value), so that is the shape itself.
        return tuple(int(d) for d in self._shape)

    def max_numel(self) -> int:
        return self.numel()

    # ---- realize + host readback --------------------------------------

    def realize(self, *lst: "Tensor", do_update_stats: bool = True) -> "Tensor":
        """Run thvm's pipeline and swap each term for its TAG_TEN; several tensors realize in one
        realize_many pass (tinygrad tensor.py:219-225), so shared kernels emit once.  Every pending
        assign realizes with it, ordered against the reads as below.  A tensor whose graph reads no
        buffer (an arange, a constant) stays lazy, as tinygrad realizes only what needs storage
        (tensor.py:219-225, uop/ops.py:785), but a full has storage; contiguous() gives anything a
        buffer, when realized.  thvm's full is a constant inside a graph, so a computation over one
        folds as one.  A view of storage (see _as_view) realizes the storage and stays a view of it,
        as tinygrad's SINK references only the base (schedule/prepare.py:209-210).  The runtime
        counts every kernel, whatever do_update_stats."""
        del do_update_stats
        roots: "list[Tensor]" = []
        for t in (self, *lst):
            while t._view is not None:
                t = t._view[0]
            if all(t is not r for r in roots):
                roots.append(t)
        ts = [t for t in roots if not _TH.term_reads_no_buffer(t.term) or _lazy_full(t)]
        if ts:
            _realize_now(*ts, share=True)
            for t in ts:
                _refresh_views(t)
        return self

    def _realize(self, *lst: "Tensor", share: bool = False) -> "Tensor":
        # The pending assigns the roots read realize with them, so no tensor keeps a fired ASSIGN as its
        # term; one they do not read stays pending, as tinygrad realizes only what the graph needs
        # (a read before two writes, and one between them, see each write in turn).
        pend = [t for t in list(_PENDING_ASSIGNS.values()) if t is not self and all(t is not x for x in lst)]
        if pend:
            hit = _TH.uop_reaches([self.term, *(x.term for x in lst)], [t.term for t in pend])
            lst = (*lst, *(t for t, h in zip(pend, hit) if h))
        ts = (self, *lst)
        for t in ts:
            _PENDING_ASSIGNS.pop(id(t), None)
        old = [t.term for t in ts]
        full = [_lazy_full(t) for t in ts]
        lazy = [o for o in old if _TH.term_tag(o) == _TAG_UOP]
        assigns = _TH.assign_dsts(lazy) if lazy else []
        # Assigns follow the data: a tensor reading a buffer's prior state realizes before another
        # tensor's assign overwrites it (tinygrad's WAR edges, schedule/__init__.py:57-65); within
        # one tensor the graph order holds, and a cycle raises RuntimeError.
        out = _TH.realize_many(old) if lst else [_TH.realize(old[0])]
        stages = _TH.stage_lowered()
        for t, r in zip(ts, out):
            t.term = r
            t._pin()
        # A full owns its buffer, tinygrad's store into an ALLOC (mixin/creation.py:83-86), but equal
        # fulls are one constant node, which one realize computes once: a root repeating a full's
        # node realizes on its own, one kernel each, as tinygrad's.
        first: dict[int, int] = {}
        for i, (t, o) in enumerate(zip(ts, old)):
            j = first.setdefault(int(o), i)
            if j != i and (full[i] or full[j]):
                t.term = _TH.realize(o)
                t._pin()
        _becomes(ts, old, [*assigns, *stages], share)
        _TH.reclaim_if_due()
        return self

    def contiguous(self) -> "Tensor":
        """tinygrad mixin/elementwise.py:59-66: self when it reads its whole buffer in order
        (tinygrad's buffer identity, a BUFFER or a RESHAPE of one) or already is a contiguous(),
        else tinygrad's STAGE node: a realize gives self a buffer of its own there, one kernel, and
        backward() passes through it.  A full's is a buffer of its own now, one kernel: tinygrad's
        full has one from the start (mixin/creation.py:83-86), which its STAGE stands for
        (schedule/prepare.py:226-228), where py's full is a constant node every equal full and
        constant shares, so no lazy node would tell it from them (backward() would take their
        gradients for it).  A full reads nothing, so realizing it early changes no value."""
        if _lazy_full(self):
            t = Tensor._from_term(self.term, self._dtype, self._shape)
            _FULLS[id(t)] = t
            return _realize_now(t)
        t = self.term
        if _TH.ten_is_base(t) or _is_stage(t):
            return self
        return Tensor._from_term(_TH.stage(t), self._dtype, self._shape)

    def contiguous_backward(self) -> "Tensor":
        """tinygrad mixin/elementwise.py:50-54: UOP_CONTIGUOUS_BACKWARD, the identity forward, and
        the gradient through it made contiguous (mixin/gradient.py:68)."""
        t = Tensor._from_term(_TH.contiguous_backward(self.term), self._dtype, self._shape)
        t._pin(lazy=True)
        return self._as_view(t, lambda b: b.contiguous_backward(), lambda x: (x, None))

    def clone(self, device=None) -> "Tensor":
        """Fresh storage holding self's value, a lazy assign into a new buffer, so backward() reaches
        self through it (tinygrad tensor.py:318-325, mixin/gradient.py:98-99); `device` is ignored,
        DEV picks thvm's one device."""
        del device
        _TH.reclaim_if_due()
        dst = Tensor._from_term(
            _TH.ten_create(self._dtype.thvm_id, list(self._shape)),
            self._dtype, self._shape)
        ret = dst.assign(self)
        if self.grad is not None:
            ret.grad = self.grad.clone()
        return ret.is_param_(self.is_param)

    def _data(self) -> Term:
        """The value in a buffer, for a read from the host.  Only a pending write or contiguous()
        realizes in place: any other self stays the expression it is, so backward() still reaches
        what it was computed from, as tinygrad realizes a contiguous() of it (tensor.py:276-285),
        and a later read computes it again.  A TinyJit capture refuses the read, as tinygrad's: every
        replay would use the value of the captured call."""
        if capturing and not getenv("UNSAFE_ALLOW_JIT_BUFFER"):
            raise JitError("cannot access tensor data during JIT capture, the value will be baked in")
        t = self
        if not (_TH.ten_is_base(t.term) or _holds_buffer(t.term) or _is_stage(t.term)):
            t = Tensor._from_term(t.term, t._dtype, t._shape)
        return _realize_now(t).term

    def numpy(self) -> np.ndarray:
        """The value on the host; bf16 and fp8 read back as f32, as tinygrad's do."""
        term, n = self._data(), self.numel()
        if n == 0:
            return np.zeros(self._shape, dtype=_to_np_dtype(self._dtype))
        raw = _TH.ten_read(term, n * self._dtype.itemsize)
        if self._dtype.np_dtype is None:
            out = np.empty(n, np.float32)
            _TH.dtype_to_f32(out, raw, self._dtype.thvm_id, n)
            return out.reshape(self._shape)
        return np.frombuffer(raw, dtype=self._dtype.np_dtype).reshape(self._shape).copy()

    def data(self) -> memoryview:
        """The value's bytes as a memoryview of self's shape (tinygrad tensor.py:346-363); bf16
        and fp8 have no format for one."""
        assert self._dtype.fmt is not None, f"no fmt dtype for {self._dtype}"
        if 0 in self._shape:
            return memoryview(bytearray(0)).cast(self._dtype.fmt)
        return memoryview(_TH.ten_read(self._data(), self.nbytes())).cast(self._dtype.fmt, self._shape)

    def tolist(self): return self.numpy().tolist()
    def item(self):   return self.numpy().item()

    def __repr__(self) -> str:
        return f"<Tensor dtype={self._dtype.name} shape={self._shape}>"

    # ---- graph helpers --------

    def detach(self) -> "Tensor":
        """Stop-gradient (tinygrad mixin/elementwise.py:43-47): UOP_DETACH, the identity forward
        and no gradient backward."""
        t = Tensor._from_term(_TH.detach(self.term), self._dtype, self._shape)
        # The result reads self's storage, as tinygrad's DETACH does, so it pins its term to keep
        # that storage after self is gone.
        t._pin(lazy=True)
        return self._as_view(t, lambda b: b.detach(), lambda x: (x, None))

    def _take_storage(self, src) -> None:
        """self becomes a pending write of src into a new buffer of its own."""
        self.term = _TH.binary(K.ASSIGN, _TH.ten_create(self._dtype.thvm_id, list(self._shape)), src)
        _PENDING_ASSIGNS[id(self)] = self
        _LAZY_FULLS.pop(id(self), None)
        _refresh_views(self)

    def assign(self, x: "Tensor") -> "Tensor":
        """Lazy in-place update (tinygrad tensor.py:236-274): UOP_ASSIGN(self, x) writes x into
        self's buffer when realized, keeping the buffer, so a JIT capture can replay it."""
        x = x if isinstance(x, Tensor) else Tensor(x, dtype=self._dtype)
        if int(x.term) == int(self.term):
            return self
        # A weak dtype takes self's, unless a float meets an integer or a number a bool
        # (tensor.py:298-299 at 3f62a5df).
        if x._weak and (dtypes.is_float(self._dtype) or dtypes.is_int(self._dtype) and dtypes.is_int(x._dtype)):
            x = x.cast(self._dtype)
        if x._dtype != self._dtype:
            raise RuntimeError(f"assign dtype mismatch {self._dtype} != {x._dtype}")
        x = x._broadcast_to(self._shape)
        # A view of a buffer (the kv-cache write `cache[:, :, p:p+n].assign(...)`) stores x through
        # the view, as tinygrad's (tensor.py:250-267): the buffer becomes AFTER(buffer, ASSIGN(view,
        # x)), a pending assign that writes only the view's elements, and every view of it reads past
        # the write.  A view that is not one alias of the buffer (through a bitcast or a detach, a
        # packed dtype) has its base take x where the view reads it, writing the whole buffer.
        if self._view is not None:
            root = self
            while root._view is not None:
                root = root._view[0]
            if _lazy_full(root):
                # A write through a view of a full lands in the full's own buffer, as tinygrad's in
                # its ALLOC (tensor.py:259-270).
                root._take_storage(root.term)
            elif _is_stage(root.term):
                # A pending contiguous() gets explicit storage holding its src, tinygrad's clone for
                # a partial write (tensor.py:261-262).
                root._take_storage(_TH.stage_src(root.term))
            after = _TH.view_store(self.term, root.term, x.term)
            if after is not None:
                root.term = after
                _PENDING_ASSIGNS[id(root)] = root
                _refresh_views(root)
                return self
            base, fwd, inv = self._view
            xb, inside = inv(x)
            base.assign(xb if inside is None else inside.where(xb, base))
            self.term = fwd(base).term
            _refresh_views(base)
            return self
        tag = int(_TH.term_tag(self.term))
        if tag != _TAG_TEN and not _holds_buffer(self.term):
            if _TH.view_repeats(self.term):
                # One element of the buffer would take several values (tensor.py:317-320 at 3f62a5df).
                raise RuntimeError("cannot assign through an expanded view; assign to the tensor before expand")
            # A pending value has no buffer to write, so it takes x's value, as tinygrad initializes
            # one that views no live tensor (tensor.py:253-257): a copy of x's storage, if x has
            # any or is a pending contiguous() (whose src it stores), so a later write into self
            # leaves x alone.
            stage = _is_stage(x.term)
            if int(_TH.term_tag(x.term)) == _TAG_TEN or _holds_buffer(x.term) or x._view is not None \
                    or stage or _TH.view_chain(x.term) is not None:
                self.term = _TH.binary(K.ASSIGN, _TH.ten_create(self._dtype.thvm_id, list(self._shape)),
                                       _TH.stage_src(x.term) if stage else x.term)
                _PENDING_ASSIGNS[id(self)] = self
            else:
                self.term = x.term
            _LAZY_FULLS.pop(id(self), None)
            return self
        # A second assign to a pending one writes the state the first leaves, as tinygrad's store
        # into the first's AFTER (tensor.py:259-270), so the first fires before it.
        self.term = _TH.binary(K.ASSIGN, self.term, x.term)
        _PENDING_ASSIGNS[id(self)] = self
        _LAZY_FULLS.pop(id(self), None)
        return self

    def replace(self, x: "Tensor") -> "Tensor":
        """Take x's data, dtype and shape (tinygrad tensor.py:227-234): self is no view of what it
        viewed, and no full."""
        x = x if isinstance(x, Tensor) else Tensor(x, dtype=self._dtype)
        self.term = x.term
        self._dtype = x._dtype
        self._shape = x._shape
        self._view = None
        _LAZY_FULLS.pop(id(self), None)
        _FULLS.pop(id(self), None)
        self._pin()
        return self

    def is_param_(self, is_param: bool = True) -> "Tensor":
        """Mark whether this is an optimizer parameter (tinygrad tensor.py:124-126); only the
        optimizer's param / buffer split reads it, never backward()."""
        self.is_param = is_param
        return self

    def backward(self, gradient: "Tensor | None" = None) -> "Tensor":
        """Fill .grad on every live in-scope float tensor, with no requires_grad flag (tinygrad
        tensor.py:527-547); the grads stay lazy until realized."""
        if gradient is None:
            if self.numel() != 1:
                raise RuntimeError(
                    "backward(): implicit gradient only for scalar outputs")
            gradient = self.const_like(1.0)
        # A float full the loss reads, still lazy, is a constant node with no inputs: its buffer
        # takes its place, cutting no other path, so it is a leaf as tinygrad's backward sees it (an
        # expanded CONST is no bare CONST, tensor.py:539-540).  One the loss never reads stays lazy:
        # tinygrad's backward takes only tensors of the loss graph and realizes nothing.
        root = self.term
        lazy = [t for t in list(_LAZY_FULLS.values()) if int(_TH.term_tag(t.term)) != _TAG_TEN]
        if lazy:
            lazy = [t for t, h in zip(lazy, _TH.uop_reaches([root], [t.term for t in lazy])) if h]
        # The other float tensors in scope but a bare CONST get .grad too, interior ones as the
        # cotangent their node gathers (tensor.py:537-540).
        ids = {id(t) for t in lazy}
        scope = [t for t in list(Thvm.live_terms) if id(t) not in ids and dtypes.is_float(t._dtype)
                 and _TH.term_tag(t.term) == _TAG_UOP and _TH.term_ext(t.term) != K.CONST]
        scope = [t for t, h in zip(scope, _TH.uop_reaches([root], [t.term for t in scope])) if h]
        nodes = [t.term for t in scope]
        if lazy:
            old = [t.term for t in lazy]
            _realize_now(*lazy)
            root, *nodes = _TH.uop_substitute_many([root, *nodes], old, [t.term for t in lazy])
        # tinygrad keeps the float leaves with a device (tensor.py:486-488); a TEN leaf is a
        # buffer, so the float test is all that is left.  A buffer whose tensor has moved on to an
        # assign is an older state of it, which no tensor holds: the tensor's grad is its node's.
        tids = [tid for tid in _TH.uop_leaf_tids(root)
                if (leaf := _LEAF_TENSORS.get(tid)) is not None and dtypes.is_float(leaf._dtype)
                and _TH.term_tag(leaf.term) == _TAG_TEN and _TH.term_val(leaf.term) == tid]
        grads, node_grads, err = _TH.backward(root, gradient.term, tids, nodes)
        if err is not None:
            # tinygrad's compute_gradient raises for a node without a rule
            # (mixin/gradient.py:127); no .grad changes.
            raise RuntimeError(f"backward(): {err}")
        for leaf, g in [*zip((_LEAF_TENSORS[tid] for tid in tids), grads), *zip(scope, node_grads)]:
            if g == 0:
                continue
            g = Tensor._from_term(Term(g), leaf._dtype, leaf._shape)
            # tinygrad tensor.py:465-466: .grad accumulates until it is set to None.
            if leaf.grad is None:
                leaf.grad = g
            else:
                leaf.grad.assign(leaf.grad + g)
        return self

    def gradient(self, *targets: "Tensor", gradient: "Tensor | None" = None) -> "list[Tensor]":
        """d self / d target for each realized target, leaving every .grad alone (tinygrad
        mixin/op.py:473-488); a target self does not depend on gets zeros."""
        if gradient is None:
            if self._shape != ():
                raise AssertionError("when no gradient is provided, backward must be called on a scalar tensor")
            gradient = self.const_like(1.0)
        if not (dtypes.is_float(self._dtype) and all(dtypes.is_float(t._dtype) for t in targets)):
            raise RuntimeError("only float Tensors have gradient")
        # An unrealized target is a node of self's graph: d self / d target holds it independent of
        # what it reads, so its buffer takes the node's place in a graph of its own, while a buffer
        # target keeps the whole graph, its gradient flowing through every node (tinygrad's
        # compute_gradient).
        # Realizing a target rewrites self.term to read it, so each graph substitutes into the graph
        # from before any target realized.
        old, root = [t.term for t in targets], self.term
        for t in targets:
            _realize_now(t)
        roots = [_TH.uop_substitute(root, [o], [t.term]) if int(o) != int(t.term) else root
                 for o, t in zip(old, targets)]
        grads = [0] * len(targets)
        for root in dict.fromkeys(roots):
            idx = [i for i, r in enumerate(roots) if r == root]
            ts = [targets[i] for i in idx]
            gs, _, err = _TH.backward(root, gradient.term, [int(_TH.term_val(t.term)) for t in ts])
            if err is not None:
                raise RuntimeError(f"gradient(): {err}")
            for i, g in zip(idx, gs):
                grads[i] = g
        return [Tensor._from_term(Term(g), t._dtype, t._shape) if g != 0 else t.zeros_like()
                for g, t in zip(grads, targets)]

    def dot(self, w: "Tensor", dtype: DType | None = None) -> "Tensor":
        """self @ w as RESHAPE, EXPAND, MUL and REDUCE, which thvm fuses, summed in `dtype`
        where one is given; N-D operands take tinygrad's dot (src/nn/dot.c)."""
        r = _TH.nn("dot", [self._nn(), w._nn()], [] if dtype is None else [1 + to_dtype(dtype).thvm_id])
        if r is None:
            raise RuntimeError(f"cannot dot {self._shape} and {w._shape}")
        return Tensor._from_nn(r, "dot")

    def matmul(self, x: "Tensor", reverse: bool = False, dtype: DType | None = None) -> "Tensor":
        return x.dot(self, dtype) if reverse else self.dot(x, dtype)

    def sequential(self, ll) -> "Tensor":
        """Apply a list of callables to self in sequence."""
        return functools.reduce(lambda x, f: f(x), ll, self)

    # ---- factories ----------------------------------------------------

    @classmethod
    def _from_numpy(cls, arr: np.ndarray, dtype: DType) -> "Tensor":
        return cls(arr, dtype=dtype)

    @classmethod
    def full(cls, shape, fill_value, dtype: DType | None = None, device=None, buffer: bool = True) -> "Tensor":
        """fill_value everywhere, in dtype or the one fill_value implies (tinygrad mixin/creation.py
        full): a lazy constant, which with `buffer` has storage as tinygrad's store into an ALLOC
        (see _FULLS)."""
        Device.canonicalize(device)
        dt = to_dtype(dtype) if dtype is not None else dtypes.from_py(fill_value)
        t = _const_broadcast(fill_value, argfix(shape), dt)
        if dtypes.is_float(dt):
            _LAZY_FULLS[id(t)] = t
        if buffer:
            _FULLS[id(t)] = t
        return t

    @classmethod
    def ones(cls, *shape, dtype: DType | None = None, **kw) -> "Tensor":
        return cls.full(argfix(*shape), 1.0, dtype=dtype, **kw)

    @classmethod
    def zeros(cls, *shape, dtype: DType | None = None, **kw) -> "Tensor":
        return cls.full(argfix(*shape), 0.0, dtype=dtype, **kw)

    @classmethod
    def eye(cls, n: int, m: int | None = None, dtype: DType | None = None) -> "Tensor":
        """Ones on the diagonal: an arange compare, as tinygrad's (mixin/op.py:238-253)."""
        m_ = n if m is None else m
        if n < 0 or m_ < 0:
            raise ValueError(f"cannot have negative {n=}, {m_=}")
        out_dtype = to_dtype(dtype) if dtype is not None else dtypes.default_float
        return cls.arange(n).unsqueeze(-1).eq(cls.arange(m_)).cast(out_dtype)

    @classmethod
    def invalids(cls, *shape, device=None, dtype: DType | None = None) -> "Tensor":
        """tinygrad's full of Invalid (mixin/creation.py:23-31), an anonymous buffer: thvm's empty."""
        return cls.empty(*shape, device=device, dtype=dtype)

    @classmethod
    def empty(cls, *shape, device=None, dtype: DType | None = None) -> "Tensor":
        """An unfilled buffer (tinygrad empty): allocated, never written."""
        Device.canonicalize(device)
        dt = to_dtype(dtype) if dtype is not None else dtypes.default_float
        shape = tuple(int(d) for d in argfix(*shape))
        _TH.reclaim_if_due()
        return cls._from_term(_TH.ten_create(dt.thvm_id, list(shape)), dt, shape)

    # tinygrad's RNG (mixin/rand.py:10-238, tensor.py:470-504): threefry2x32 keyed by a per-device
    # seed over a per-device counter, in the graph, so a TinyJit replay draws afresh as it advances
    # the counter.  A factory's value is realized, as thvm's backward() gives .grad to buffers.
    _seed: int = int(time.time())
    _device_seeds: dict = {}
    _device_rng_counters: dict = {}

    @staticmethod
    def manual_seed(seed: int = 0) -> None:
        Tensor._seed, Tensor._device_seeds, Tensor._device_rng_counters = seed, {}, {}

    @staticmethod
    def _next_counter(device: str, num: int):
        """The device's key and its counter, which then advances by `num` words.  tinygrad leaves the
        advance pending, so of two draws the one realized last reads the other's counter.  Here the
        draw has a copy of its own, whatever is realized first."""
        if device not in Tensor._device_seeds:
            h = int.from_bytes(hashlib.sha256(len(Tensor._device_seeds).to_bytes(4, "big")).digest(), "big")
            Tensor._device_seeds[device] = Tensor([h & 0xffffffff, Tensor._seed & 0xffffffff], dtype=dtypes.uint32)
            Tensor._device_rng_counters[device] = Tensor([0, 0], dtype=dtypes.uint32)
        counter = Tensor._device_rng_counters[device]
        before = counter.clone().realize()
        low = before[0:1] + (num & 0xffffffff)
        high = before[1:2] + (num >> 32) + (low < before[0:1]).cast(dtypes.uint32)
        counter.assign(low.cat(high)).realize()
        return Tensor._device_seeds[device], before

    def threefry(self, seed: "Tensor") -> "Tensor":
        return Tensor._from_term(_TH.binary(K.THREEFRY, self.term, seed.term), self._dtype, self._shape)

    @staticmethod
    def _threefry_random_bits(key, counts0, counts1):
        x = (counts1.cast(dtypes.uint64) << 32) | counts0.cast(dtypes.uint64)
        x = x.threefry((key[1]._broadcast_to(x.shape).cast(dtypes.uint64) << 32) | key[0]._broadcast_to(x.shape).cast(dtypes.uint64))
        return (x & 0xffffffff).cast(dtypes.uint32).cat(((x >> 32) & 0xffffffff).cast(dtypes.uint32))

    @classmethod
    def random_bits(cls, key, counter, num: int):
        low, high = counter[0:1], counter[1:2]
        bits = []
        for i in range(0, num, dtypes.uint32.max):
            chunk_num = min(num - i, dtypes.uint32.max)
            c_low = low + (i & 0xffffffff)
            c_high = high + (i >> 32) + (c_low < low).cast(dtypes.uint32)
            new_key = cls._threefry_random_bits(key, c_low, c_high)
            counts0 = cls.arange(ceildiv(chunk_num, 2), dtype=dtypes.uint32)
            counts1 = counts0 + ceildiv(chunk_num, 2)
            bits.append(cls._threefry_random_bits(new_key, counts0, counts1)[:chunk_num])
        return bits[0].cat(*bits[1:]) if bits else counter[0:0]

    @staticmethod
    def _bits_to_rand(bits, shape, dtype):
        """k / 2**nmant from each element's top nmant bits, the value tinygrad builds as the float 1.k
        less 1, with no bitcast to a narrow float.  A narrower or wider dtype reads the uint32 words
        little-endian, as tinygrad's size-changing bitcast."""
        n, nmant = dtype.itemsize, dtypes.finfo(dtype)[1]
        if n == 8:
            w = bits.reshape(-1, 2).cast(dtypes.uint64)
            bits = (w[:, 1] << 32) | w[:, 0]
        elif n < 4:
            sh = Tensor([8 * n * k for k in range(4 // n)], dtype=dtypes.uint32)
            bits = ((bits.unsqueeze(-1) >> sh) & ((1 << (8 * n)) - 1)).cast({1: dtypes.uint8, 2: dtypes.uint16}[n]).flatten()
        k = bits.rshift(dtype.bitsize - nmant).cast(dtypes.float64 if n == 8 else dtypes.float32)
        return (k * 2.0 ** -nmant).cast(dtype)[:math.prod(shape)].reshape(shape)

    @classmethod
    def rand(cls, *shape, device=None, dtype: DType | None = None, contiguous: bool = True) -> "Tensor":
        """[0, 1) on the dtype's mantissa grid (tinygrad mixin/rand.py:40-68)."""
        dt = to_dtype(dtype) if dtype is not None else dtypes.default_float
        if not dtypes.is_float(dt):
            raise ValueError(f"rand only supports float dtypes, got {dt}")
        shape = argfix(*shape)
        if not all(isinstance(s, int) and s >= 0 for s in shape):
            raise ValueError(f"invalid input {shape=}")
        key, counter = cls._next_counter(Device.canonicalize(device), ceildiv(math.prod(shape) * dt.itemsize, 4))
        out = cls._bits_to_rand(cls.random_bits(key, counter, ceildiv(math.prod(shape) * dt.itemsize, 4)), shape, dt)
        return out.contiguous() if contiguous else out

    @classmethod
    def randn(cls, *shape, dtype: DType | None = None, contiguous: bool = True, **kw) -> "Tensor":
        """Box-Muller over two float32 draws (tinygrad mixin/rand.py:94-117)."""
        src = cls.rand(2, *argfix(*shape), dtype=dtypes.float32, contiguous=False, **kw)
        out = src[0].mul(2 * math.pi).cos().mul((1 - src[1]).log().mul(-2).sqrt())
        out = out.cast(to_dtype(dtype) if dtype is not None else dtypes.default_float)
        return out.contiguous() if contiguous else out

    @classmethod
    def normal(cls, *shape, mean: float = 0.0, std: float = 1.0, **kw) -> "Tensor":
        if std < 0:
            raise ValueError(f"Tensor.normal requires std >= 0, got {std=}")
        return (std * cls.randn(*shape, contiguous=False, **kw) + mean).contiguous()

    @classmethod
    def uniform(cls, *shape, low: float = 0.0, high: float = 1.0, dtype: DType | None = None,
                **kw) -> "Tensor":
        if low >= high:
            raise ValueError(f"Tensor.uniform requires low < high, got {low=}, {high=}")
        u = (high - low) * cls.rand(*shape, contiguous=False, **kw)
        return (u.cast(to_dtype(dtype) if dtype is not None else dtypes.default_float) + low).contiguous()

    @classmethod
    def randint(cls, *shape, low: int = 0, high: int = 10, dtype: DType | None = None,
                **kw) -> "Tensor":
        if not all(isinstance(v, int) for v in (low, high)):
            raise TypeError(f"{low=} and {high=} must be integers")
        dt = to_dtype(dtype) if dtype is not None else dtypes.int32
        if not dtypes.is_int(dt):
            raise TypeError(f"{dt=} must be int")
        if low >= high:
            raise ValueError(f"Tensor.randint requires low < high, got {low=}, {high=}")
        return cls.uniform(*shape, low=low, high=high, dtype=dt, **kw)

    @classmethod
    def scaled_uniform(cls, *shape, **kw) -> "Tensor":
        return cls.uniform(*shape, low=-1.0, high=1.0, **kw).mul(math.prod(argfix(*shape)) ** -0.5)

    @classmethod
    def glorot_uniform(cls, *shape, **kw) -> "Tensor":
        s = argfix(*shape)
        bound = (6 / (s[0] + math.prod(s[1:]))) ** 0.5
        return cls.uniform(*shape, low=-bound, high=bound, **kw)

    @classmethod
    def kaiming_uniform(cls, *shape, a: float = 0.01, **kw) -> "Tensor":
        bound = (6 / (1 + a ** 2) / math.prod(argfix(*shape)[1:])) ** 0.5
        return cls.uniform(*shape, low=-bound, high=bound, **kw)

    @classmethod
    def kaiming_normal(cls, *shape, a: float = 0.01, **kw) -> "Tensor":
        std = (2 / (1 + a ** 2) / math.prod(argfix(*shape)[1:])) ** 0.5
        return cls.normal(*shape, mean=0.0, std=std, **kw)

    @classmethod
    def randperm(cls, n: int, device=None, dtype: DType | None = None, **kw) -> "Tensor":
        return cls.rand(n, device=device, **kw).argsort().cast(to_dtype(dtype) if dtype is not None else dtypes.int32)

    def rand_like(self, **kw) -> "Tensor":
        return Tensor.rand(*self._shape, dtype=kw.pop("dtype", self._dtype), **kw)

    def empty_like(self, **kw) -> "Tensor":
        return Tensor.empty(*self._shape, dtype=kw.pop("dtype", self._dtype), **kw)

    def randn_like(self, dtype: DType | None = None, **kw) -> "Tensor":
        return Tensor.randn(*self._shape, dtype=dtype or self._dtype, **kw)

    def full_like(self, fill_value, dtype: DType | None = None, device=None, buffer: bool = True) -> "Tensor":
        return Tensor.full(self._shape, fill_value, dtype or self._dtype, device, buffer)

    def ones_like(self, **kw) -> "Tensor": return self.full_like(1, **kw)
    def zeros_like(self, **kw) -> "Tensor": return self.full_like(0, **kw)

    # ---- broadcasting (tinygrad rule: align trailing, expand 1s) ------

    def _broadcast(self, other) -> tuple["Tensor", "Tensor"]:
        b = _wrap_other(self, other)
        if self._shape == b._shape:
            return self, b
        r = _TH.broadcast2(self.term, self._shape, b.term, b._shape)
        if r is None:
            raise ValueError(f"cannot broadcast {self._shape} vs {b._shape}")
        ta, tb, out = r
        return Tensor._from_term(ta, self._dtype, out), Tensor._from_term(tb, b._dtype, out)

    # ---- elementwise binary -------------------------------------------

    def _broadcasted(self, y, reverse: bool = False) -> tuple["Tensor", "Tensor"]:
        """self and y broadcast and promoted, y first when reverse (tinygrad
        mixin/elementwise.py:24-34)."""
        a, b = _promote(*self._broadcast(y))
        return (b, a) if reverse else (a, b)

    def _ufix(self, x) -> "Tensor":
        return x if isinstance(x, Tensor) else _wrap_other(self, x)

    def _fit(self, x) -> "Tensor":
        """self, in int64 where its narrower int dtype cannot hold the Python int x."""
        return self.cast(dtypes.int64) if _outside(self, x) and self._dtype.itemsize < 8 else self

    def _binop(self, other, opcode: int) -> "Tensor":
        a, b = self._broadcasted(other)
        if opcode == K.ADD and a._dtype == dtypes.bool:
            # A bool sum saturates, as tinygrad's rendered bool does.
            return a | b
        return Tensor._from_term(_TH.binary(opcode, a.term, b.term), a._dtype, a._shape)

    def __add__(self, o):  return self._binop(o, K.ADD)
    def __radd__(self, o): return self.__add__(o)
    def sub(self, x, reverse: bool = False) -> "Tensor":
        """a + (-b) after the broadcast and promotion (tinygrad mixin/elementwise.py:102-122), so
        a bool b is negated as a number, not by logical_not."""
        if isinstance(x, (int, float)) and not isinstance(x, bool) and not reverse:
            return self.__add__(-x)
        a, b = self._broadcasted(x, reverse)
        return a.__add__(-b)

    def __sub__(self, o):  return self.sub(o)
    def __rsub__(self, o): return self.sub(o, True)
    def __mul__(self, o):  return self._binop(o, K.MUL)
    def __rmul__(self, o): return self.__mul__(o)

    def div(self, x, reverse: bool = False, rounding_mode=None) -> "Tensor":
        """a * (1 / b), an int or bool pair in float32 (tinygrad mixin/elementwise.py:229-259); an
        int pair with a rounding_mode divides as ints, a zero divisor giving 0 (and `%` by one the
        dividend: codegen/__init__.py:242-245 at 3f62a5df)."""
        if rounding_mode not in (None, "trunc", "floor"):
            raise RuntimeError(f"{rounding_mode=} is not supported")
        if isinstance(x, (int, float)) and rounding_mode is None:
            self = self._lift_float()
            if not reverse:
                # tinygrad folds 1 / b for a constant b.
                return self * (1.0 / x if x else math.copysign(math.inf, x))
        if (wide := self._fit(x)) is not self:
            return wide.div(x, reverse, rounding_mode).cast(self._dtype)
        a, b = self._broadcasted(x, reverse)
        if dtypes.is_int(a._dtype) and rounding_mode is not None:
            # tinygrad's CDIV, and FLOORDIV as its floordiv_to_idiv (codegen/decomp/op.py:54-56).
            q = a._int_op(b, K.IDIV)
            if rounding_mode == "trunc":
                return q
            fix = a._int_op(b, K.IMOD).ne(0) & (a < 0).ne(b < 0)
            if reverse or not isinstance(x, int) or x == 0:
                fix = fix & b.ne(0)
            return q - fix.cast(a._dtype)
        if not dtypes.is_float(a._dtype):
            a, b = a.float(), b.float()
        d = a * b.reciprocal()
        if rounding_mode is None:
            return d
        if rounding_mode == "trunc":
            return d.trunc()
        return d.floor()

    def __truediv__(self, o):  return self.div(o)
    def __rtruediv__(self, o): return self.div(o, True)

    def __neg__(self) -> "Tensor":
        if self._dtype == dtypes.bool:
            return self.logical_not()
        return Tensor._from_term(_TH.neg(self.term), self._dtype,
                                 self._shape)

    # Both commute, so `reverse` leaves the value as it is.
    def add(self, x, reverse: bool = False): return self.__add__(x)
    def mul(self, x, reverse: bool = False): return self.__mul__(x)

    def trunc(self) -> "Tensor":
        """Toward zero through an int cast, thvm having no TRUNC (tinygrad
        mixin/elementwise.py:469-477): a float past 2**mantissa (or inf, nan) is its own."""
        if not dtypes.is_float(self._dtype):
            return self
        mant = dtypes.finfo(self._dtype)[1]
        cut = self.cast(dtypes.int64 if mant > 30 else dtypes.int32).cast(self._dtype)
        return (self.abs() < 2.0 ** mant).where(cut, self)

    # ---- compare and logic (tinygrad mixin/elementwise.py:144-375) ----

    def _cmp(self, x, opcode: int, reverse: bool = False) -> "Tensor":
        if _outside(self, x):
            return self.const_like(opcode == K.CMPLT and (x < 0) == reverse, dtypes.bool)
        # thvm's compare yields 0 / 1 in the operands' dtype, so the mask casts to bool.
        a, b = self._broadcasted(x, reverse)
        return Tensor._from_term(_TH.binary(opcode, a.term, b.term), a._dtype, a._shape).cast(dtypes.bool)

    def __lt__(self, x): return self._cmp(x, K.CMPLT)
    def __gt__(self, x): return self._cmp(x, K.CMPLT, True)
    def __ge__(self, x): return (self < x).logical_not()
    def __le__(self, x): return (self > x).logical_not()
    def eq(self, x):     return self._cmp(x, K.CMPEQ)
    def ne(self, x):     return self.eq(x).logical_not()
    def __eq__(self, x): return self.eq(x)
    def __ne__(self, x): return self.ne(x)
    def logical_not(self) -> "Tensor": return self.cast(dtypes.bool).eq(False)

    def _int_op(self, b: "Tensor", opcode: int) -> "Tensor":
        # An int binop on operands _broadcasted already promoted.
        return Tensor._from_term(_TH.binary(opcode, self.term, b.term), self._dtype, self._shape)

    def _bit_op(self, x, reverse: bool, opcode: int) -> "Tensor":
        # tinygrad's Ops.AND / OR / XOR / SHL / SHR binops (mixin/elementwise.py:159-200, 344-364),
        # in the operands' promoted int dtype; a bool and / or / xor is a select.
        a, b = self._broadcasted(x, reverse)
        if a._dtype == dtypes.bool and opcode in (K.IAND, K.IOR, K.IXOR):
            if opcode == K.IAND:
                return a.where(b, False)
            return a.where(True, b) if opcode == K.IOR else a.where(b.logical_not(), b)
        if not dtypes.is_int(a._dtype):
            raise RuntimeError(f"{a._dtype} is not supported")
        return a._int_op(b, opcode)

    def bitwise_and(self, x, reverse: bool = False): return self._bit_op(x, reverse, K.IAND)
    def bitwise_or(self, x, reverse: bool = False):  return self._bit_op(x, reverse, K.IOR)
    def bitwise_xor(self, x, reverse: bool = False): return self._bit_op(x, reverse, K.IXOR)
    def __and__(self, x):  return self.bitwise_and(x)
    def __or__(self, x):   return self.bitwise_or(x)
    def __xor__(self, x):  return self.bitwise_xor(x)
    def __rand__(self, x): return self.bitwise_and(x, True)
    def __ror__(self, x):  return self.bitwise_or(x, True)
    def __rxor__(self, x): return self.bitwise_xor(x, True)

    def bitwise_not(self) -> "Tensor":
        # ~x as -x - 1, or max - x unsigned, which agree with tinygrad's x ^ -1 / x ^ max.
        if self._dtype == dtypes.bool:
            return self.logical_not()
        if not dtypes.is_int(self._dtype):
            raise RuntimeError(f"{self._dtype} has no bitwise_not")
        return self._dtype.max - self if dtypes.is_unsigned(self._dtype) else -self - 1

    def __invert__(self): return self.bitwise_not()

    def lshift(self, x, reverse: bool = False) -> "Tensor": return self._bit_op(x, reverse, K.ISHL)
    def rshift(self, x, reverse: bool = False) -> "Tensor": return self._bit_op(x, reverse, K.ISHR)
    def __lshift__(self, x):  return self.lshift(x)
    def __rshift__(self, x):  return self.rshift(x)
    def __rlshift__(self, x): return self.lshift(x, True)
    def __rrshift__(self, x): return self.rshift(x, True)

    def pow(self, x, reverse: bool = False) -> "Tensor":
        """self ** x, or x ** self when reverse (tinygrad mixin/elementwise.py:547-570)."""
        if not reverse and isinstance(x, int) and x < 0 and not dtypes.is_float(self._dtype):
            raise RuntimeError("integers to negative integer powers are not allowed")
        if not reverse and (wide := self._fit(x)) is not self:
            return wide.pow(x).cast(self._dtype)
        o = _wrap_other(self, x)
        b, e = (o, self) if reverse else (self, o)
        return Tensor._from_nn(_TH.nn("pow", [b._nn(), e._nn()]), "pow")

    def __pow__(self, x): return self.pow(x)
    def __rpow__(self, x): return self.pow(x, True)

    def __matmul__(self, x: "Tensor") -> "Tensor": return self.matmul(x)
    def __rmatmul__(self, x: "Tensor") -> "Tensor": return self.matmul(x, True)

    # ---- elementwise unary --------------------------------------------

    def _lift_float(self) -> "Tensor":
        """self, an int or bool in the default float (tinygrad's least_upper_float, dtype.py:202-203)."""
        return self if dtypes.is_float(self._dtype) else self.cast(dtypes.default_float)

    def _unary(self, opcode: int) -> "Tensor":
        x = self._lift_float()
        return Tensor._from_term(_TH.unary(opcode, x.term), x._dtype, x._shape)

    def neg(self) -> "Tensor":   return self.__neg__()
    def recip(self) -> "Tensor": return self._unary(K.RECIP)
    def reciprocal(self) -> "Tensor": return self._unary(K.RECIP)
    def exp2(self) -> "Tensor":  return self._unary(K.EXP2)
    def log2(self) -> "Tensor":  return self._unary(K.LOG2)
    def sqrt(self) -> "Tensor":  return self._unary(K.SQRT)

    def sin(self) -> "Tensor":   return self._unary(K.SIN)

    def _elementwise(self, op: str) -> "Tensor":
        """A composite elementwise op of src/nn/elementwise.c, by name."""
        return Tensor._from_nn(_TH.nn(op, [self._nn()]), op)

    def rsqrt(self) -> "Tensor":   return self._lift_float()._elementwise("rsqrt")
    def exp(self) -> "Tensor":     return self._lift_float()._elementwise("exp")
    def log(self) -> "Tensor":     return self._lift_float()._elementwise("log")
    def sign(self) -> "Tensor":    return self._elementwise("sign")
    def abs(self) -> "Tensor":     return self._elementwise("abs")
    def sigmoid(self) -> "Tensor": return self._elementwise("sigmoid")
    def tanh(self) -> "Tensor":    return self._elementwise("tanh")

    def _softmax(self, axis: int, log: int, dtype) -> "Tensor":
        """softmax or its log over `axis`, x - max cast to a float `dtype` (src/nn/softmax.c)."""
        if self.ndim == 0:
            return self.reshape(1)._softmax(self._resolve_dim(axis), log, dtype).reshape(())
        if dtype is not None and not dtypes.is_float(dtype := to_dtype(dtype)):
            raise ValueError(f"softmax takes a float dtype, got {dtype}")
        opts = [axis, log] if dtype is None else [axis, log, dtype.thvm_id]
        return Tensor._from_nn(_TH.nn("softmax", [self._nn()], opts), "softmax")

    def softmax(self, axis: int = -1, dtype: DType | None = None) -> "Tensor":
        return self._softmax(axis, 0, dtype)
    def log_softmax(self, axis: int = -1, dtype: DType | None = None) -> "Tensor":
        return self._softmax(axis, 1, dtype)
    def softmin(self, axis: int = -1, dtype: DType | None = None) -> "Tensor":
        return (-self).softmax(axis, dtype)

    def sparse_categorical_crossentropy(self, Y: "Tensor", ignore_index: int = -1,
                                        label_smoothing: float = 0.0, reduction: str = "mean",
                                        axis: int = -1) -> "Tensor":
        """Mean NLL of log_softmax(self) at the int labels Y that are not ignore_index (src/nn/
        sparse_categorical_crossentropy.c), the one-hot an in-graph compare, so a TinyJit replay
        reads each step's labels; other arguments take tinygrad's composition."""
        if ignore_index != -1 or label_smoothing != 0.0 or reduction != "mean":
            return self._sparse_categorical_crossentropy(Y, ignore_index, label_smoothing, reduction)
        r = _TH.nn("sparse_categorical_crossentropy", [self._nn(), Y._nn()], [axis])
        return Tensor._from_nn(r, f"sparse_categorical_crossentropy {self._shape} {Y._shape}")

    def argmax(self, axis=None, keepdim: bool = False) -> "Tensor":
        """Index of the max along `axis` (the flattened tensor for None):
        tinygrad mixin/op.py:863-888, ties to the first index."""
        if axis is None:
            return self.flatten().argmax(0)
        ax = axis if axis >= 0 else axis + self.ndim
        n = self._shape[ax]
        m = self == self.max(axis=ax, keepdim=True)
        ramp = Tensor.arange(n, 0, -1, dtype=dtypes.int32)
        idx = m * ramp.reshape(n, *[1] * (self.ndim - ax - 1))
        return (n - idx.max(axis=ax, keepdim=keepdim)).cast(dtypes.int32)

    def relu(self) -> "Tensor":
        return self._elementwise("relu")

    def elu(self, alpha: float = 1.0) -> "Tensor":
        # tinygrad mixin/elementwise.py:962-972: its gradient at 0 is alpha.
        return (self > 0).where(self, alpha * ((self - self.relu()).exp() - 1))

    def _extremum(self, other, is_min: int) -> "Tensor":
        if _outside(self, other):
            # The nearest value of the dtype, so a bound past its end changes nothing.
            other = self._dtype.min if other < 0 else self._dtype.max
        r = _TH.nn("maximum", [self._nn(), _wrap_other(self, other)._nn()], [is_min])
        return Tensor._from_nn(r, f"{'minimum' if is_min else 'maximum'} {self._shape}")

    def maximum(self, x) -> "Tensor": return self._extremum(x, 0)
    def minimum(self, x) -> "Tensor": return self._extremum(x, 1)

    def square(self) -> "Tensor":
        return self._elementwise("square")

    def where(self, x, y) -> "Tensor":
        """x where self is nonzero, else y (src/nn/where.c): a true select, so a non-finite
        unselected value never leaks in; two Python values take their own dtypes."""
        if not isinstance(x, Tensor) and not isinstance(y, Tensor):
            dt = least_upper_dtype(dtypes.from_py(x), dtypes.from_py(y))
            x, y = _const_broadcast(x, (), dt), _const_broadcast(y, (), dt)
        ref = x if isinstance(x, Tensor) else y
        args = [self._nn(), _wrap_other(ref, x)._nn(), _wrap_other(ref, y)._nn()]
        return Tensor._from_nn(_TH.nn("where", args), "where")

    def newton_schulz(self, steps: int, params, eps: float = 1.0e-7) -> "Tensor":
        """Newton-Schulz for an odd polynomial: each step G <- sum_i params[i] * (G G^T)^i G, from
        the Frobenius-normalized G (tinygrad mixin/op.py:1875-1890)."""
        assert self.ndim > 1, "NS only works for two or more dims"
        if self._shape[-2] > self._shape[-1]:
            return self.transpose(-2, -1).newton_schulz(
                steps, params, eps).transpose(-2, -1)
        G = self / (self.square().sum(axis=(-2, -1), keepdim=True).sqrt() + eps)
        # tinygrad's reduce over [G]*i forms every (y @ y.T) factor from this step's G, so
        # G G^T is built once per step.
        for _ in range(steps):
            ggt = G @ G.transpose(-2, -1)
            acc = None
            for i, p in enumerate(params):
                x = G
                for _j in range(i):
                    x = ggt @ x
                term = x * p
                acc = term if acc is None else acc + term
            G = acc
        return G

    # ---- reductions ---------------------------------------------------

    def _reduce_axes(self, axis) -> list[int]:
        # tinygrad mixin/reduce.py:13-18: each axis resolved, none for a 0-D tensor.
        axes = range(self.ndim) if axis is None else [self._resolve_dim(a) for a in make_tuple(axis, 1)]
        return [] if self.ndim == 0 else sorted(set(axes))

    def _reduce_count(self, axis) -> int:
        return math.prod(self._shape[a] for a in self._reduce_axes(axis))

    def _reduce(self, kind: int, axis, keepdim: bool) -> "Tensor":
        axes = self._reduce_axes(axis)
        t = _TH.reduce(kind, axes, self.term)
        # UOP_REDUCE drops the reduced axes; keepdim reshapes them back as 1s.
        if keepdim:
            shape = tuple(1 if i in axes else s for i, s in enumerate(self._shape))
            return Tensor._from_term(_TH.reshape(t, list(shape)), self._dtype, shape)
        shape = tuple(s for i, s in enumerate(self._shape) if i not in axes)
        return Tensor._from_term(t, self._dtype, shape)

    def sum(self, axis=None, keepdim: bool = False, dtype=None) -> "Tensor":
        """In sum_acc_dtype, or dtype, a half sum cast back (tinygrad mixin/reduce.py:20-45)."""
        acc = sum_acc_dtype(self._dtype) if dtype is None else to_dtype(dtype)
        ret = self.cast(acc)._reduce(K.REDUCE_SUM, axis, keepdim)
        halves = (dtypes.f16, dtypes.bf16, *dtypes.fp8s)
        return ret.cast(self._dtype) if dtype is None and self._dtype in halves else ret

    def max(self, axis=None, keepdim: bool = False) -> "Tensor":
        return self._reduce(K.REDUCE_MAX, axis, keepdim)

    def prod(self, axis=None, keepdim: bool = False, dtype=None) -> "Tensor":
        """In dtype, else self's (tinygrad mixin/reduce.py:47-71)."""
        return (self if dtype is None else self.cast(to_dtype(dtype)))._reduce(K.REDUCE_PROD, axis, keepdim)

    def mean(self, axis=None, keepdim: bool = False) -> "Tensor":
        """tinygrad mixin/op.py:519-540, 0 / 0 over an empty axis."""
        out = self._dtype if dtypes.is_float(self._dtype) else dtypes.float32
        div = self._reduce_count(axis)
        numerator = self.cast(sum_acc_dtype(self._dtype)).sum(axis=axis, keepdim=keepdim)
        return (numerator * (1.0 / div if div else math.nan)).cast(out)

    def var(self, axis=None, keepdim: bool = False,
            correction=1) -> "Tensor":
        """Variance with Bessel's `correction` (tinygrad mixin/op.py:523-549); as with tinygrad's
        smax(n - correction, 0) divisor, n <= correction divides by zero instead of raising."""
        output_dtype = (self._dtype if dtypes.is_float(self._dtype)
                        else dtypes.float32)
        squares = (self - self.mean(axis=axis, keepdim=True)).square()
        # tinygrad sums in sum_acc_dtype(squares.dtype) (mixin/op.py:548); the
        # squares are already float32, since mean promotes int input.
        numerator = squares.sum(axis=axis, keepdim=keepdim)
        n = self._reduce_count(axis)
        return (numerator / Tensor(float(max(n - correction, 0)))).cast(output_dtype)

    def var_mean(self, axis=None, keepdim: bool = False,
                 correction=1) -> "tuple[Tensor, Tensor]":
        return self.var(axis, keepdim, correction), self.mean(axis, keepdim)

    def std(self, axis=None, keepdim: bool = False,
            correction=1) -> "Tensor":
        """Standard deviation (tinygrad mixin/op.py:568-590)."""
        return self.var(axis, keepdim, correction).sqrt()

    def std_mean(self, axis=None, keepdim: bool = False,
                 correction=1) -> "tuple[Tensor, Tensor]":
        return self.std(axis, keepdim, correction), self.mean(axis, keepdim)

    # ---- movement -----------------------------------------------------

    def reshape(self, *shape) -> "Tensor":
        if len(shape) == 1 and isinstance(shape[0], (tuple, list)):
            shape = tuple(shape[0])
        # tinygrad allows None at a position to mean "keep this dim".
        shape = tuple(self._shape[i] if d is None else d
                      for i, d in enumerate(shape))
        s = list(int(d) for d in shape)
        if -1 in s:
            if s.count(-1) > 1:
                # tinygrad mixin/movement.py:177-178.
                raise RuntimeError(f"only one dimension can be inferred using -1, getting {tuple(s)}")
            known = 1
            for d in s:
                if d != -1:
                    known *= d
            if known == 0:
                raise ValueError(f"cannot infer reshape: {s}")
            s[s.index(-1)] = self.numel() // known
        shape = tuple(s)
        if math.prod(shape) != self.numel():
            raise ValueError(f"size mismatch, can't reshape ({self._shape}) -> ({shape})")
        if shape == self._shape:
            # tinygrad's reshape returns self (mixin/movement.py:184), so a view keeps its base.
            return self
        t = _TH.reshape(self.term, list(shape))
        return self._as_view(Tensor._from_term(t, self._dtype, shape), lambda b: b.reshape(shape),
                             lambda x: (x.reshape(self._shape), None))

    def permute(self, *axes) -> "Tensor":
        """tinygrad mixin/movement.py permute: a negative axis counts from the end."""
        order = [self._resolve_dim(a) for a in argfix(*axes)]
        if sorted(order) != list(range(self.ndim)):
            raise RuntimeError(f"order is not a valid permutation, getting {order}")
        t = _TH.permute(self.term, order)
        return self._as_view(Tensor._from_term(t, self._dtype, tuple(self._shape[a] for a in order)),
                             lambda b: b.permute(order), lambda x: (x.permute(argsort(order)), None))

    def transpose(self, dim0: int = 1, dim1: int = 0) -> "Tensor":
        """tinygrad mixin/movement.py:330-343."""
        order = list(range(self.ndim))
        order[dim0], order[dim1] = order[dim1], order[dim0]
        return self.permute(*order)

    def expand(self, shape, *args) -> "Tensor":
        """tinygrad mixin/movement.py:149-162: -1 or None keeps an axis, a shorter shape aligns
        right."""
        new_shape = tuple(f if t == -1 or t is None else t
                          for f, t in zip(*_align_left(self._shape, argfix(shape, *args))))
        return self._broadcast_to(new_shape)

    def _broadcast_to(self, new_shape) -> "Tensor":
        # The new leading axes as 1s, then one EXPAND; a longer shape drops its leading 1s (tinygrad
        # mixin/movement.py:126-142 at 3f62a5df).
        new_shape = tuple(int(d) for d in new_shape)
        if self._shape == new_shape:
            return self
        if self.ndim > len(new_shape):
            return self._broadcast_to((1,) * (self.ndim - len(new_shape)) + new_shape).reshape(new_shape)
        shape = (1,) * (len(new_shape) - self.ndim) + self._shape
        if not all(s == ns or s == 1 for s, ns in zip(shape, new_shape)):
            raise ValueError(f"cannot broadcast {self._shape} to {new_shape=}")
        x = self if shape == self._shape else self.reshape(shape)
        return Tensor._from_term(_TH.expand(x.term, list(new_shape)), self._dtype, new_shape)

    def shrink_to(self, *shape) -> "Tensor":
        """tinygrad-style: shrink to target dims from offset 0."""
        if len(shape) == 1 and isinstance(shape[0], (tuple, list)):
            shape = tuple(shape[0])
        begin_end: list[int] = []
        for i, s in enumerate(shape):
            if s is None:
                begin_end.extend([0, self._shape[i]])
            else:
                begin_end.extend([0, int(s)])
        return self.shrink(begin_end)

    def _nn(self):
        """This tensor as the src/nn ops take it: (term, dtype id, shape)."""
        return (self.term, self._dtype.thvm_id, self._shape)

    @staticmethod
    def _from_nn(r, what: str) -> "Tensor":
        if r is None:
            raise ValueError(f"{what}: invalid shapes or arguments")
        t, dt, shape = r
        return Tensor._from_term(t, from_thvm_id(dt), shape)

    def _pool(self, k_, stride=1, dilation=1) -> "Tensor":
        """tinygrad's _pool unfold (src/nn/pool.c): shape (..., *o_, *k_), each (o, k) slice the
        window at output position o."""
        k_ = (int(k_),) if isinstance(k_, int) else tuple(int(k) for k in k_)
        s_ = (stride,) * len(k_) if isinstance(stride, int) else tuple(stride)
        d_ = (dilation,) * len(k_) if isinstance(dilation, int) else tuple(dilation)
        assert len(k_) == len(s_) == len(d_)
        if 0 in k_:
            # An empty window: tinygrad's output extents ceildiv(i + d, s), each window empty.
            i_ = self._shape[-len(k_):]
            o_ = [-(-(i - d * (k - 1)) // s) for i, d, k, s in zip(i_, d_, k_, s_)]
            return Tensor.zeros(*self._shape[:-len(k_)], *o_, *k_, dtype=self._dtype)
        return Tensor._from_nn(_TH.nn("pool", [self._nn()], [*k_, *s_, *d_]), "_pool")

    def _pad_zero(self, pX) -> "Tensor":
        """Zeros by non-negative per-axis (before, after) pairs, self for none (tinygrad
        mixin/movement.py:186-190)."""
        if all(b == 0 and e == 0 for b, e in pX):
            return self
        new_shape = tuple(s + int(b) + int(e) for s, (b, e) in zip(self._shape, pX))
        t = _TH.pad(self.term, [int(v) for p in pX for v in p])
        return Tensor._from_term(t, self._dtype, new_shape)

    def shrink(self, begin_end) -> "Tensor":
        """A sub-range per axis, by tinygrad's per-axis (begin, end) pairs (None: the whole axis) or
        a flat [b0, e0, b1, e1, ...]."""
        begin_end = _normalize_pairs(begin_end, self._shape,
                                     full=lambda n: (0, n))
        new_shape = tuple(int(begin_end[2*i+1]) - int(begin_end[2*i])
                          for i in range(self.ndim))
        if new_shape == self._shape:
            # tinygrad's shrink returns self (mixin/movement.py:192-212).
            return self
        be = [int(x) for x in begin_end]
        pX = [(be[2*i], s - be[2*i+1]) for i, s in enumerate(self._shape)]
        return self._as_view(Tensor._from_term(_TH.shrink(self.term, be), self._dtype, new_shape),
                             lambda b: b.shrink(be), lambda x: (x._pad_zero(pX),
                             Tensor.ones(*new_shape, dtype=dtypes.bool)._pad_zero(pX)))

    def _as_view(self, out: "Tensor", fwd, inv) -> "Tensor":
        """out as a view of self when self is a buffer, a pending assign into one, a full, a pending
        contiguous(), or a view of one, so an assign into out writes self (see assign()): fwd remakes
        out from self, inv takes a value of out's shape to self's shape and the mask of the elements
        out reads (None: all)."""
        if self._view is not None or int(_TH.term_tag(self.term)) == _TAG_TEN or _holds_buffer(self.term) \
                or _lazy_full(self) or _is_stage(self.term):
            out._view = (self, fwd, inv)
        return out

    def __len__(self):
        # tinygrad tensor.py:136-138.
        if not self._shape:
            raise TypeError("len() of a 0-d tensor")
        return self._shape[0]

    def size(self, dim: int | None = None):
        """The shape, or one axis of it (tinygrad mixin/movement.py:59-72)."""
        return self._shape if dim is None else self._shape[self._resolve_dim(dim)]

    def flip(self, axis, *args) -> "Tensor":
        """The axes reversed (tinygrad mixin/movement.py:233-255)."""
        axes = [self._resolve_dim(a) for a in argfix(axis, *args)]
        if len(axes) != len(set(axes)):
            raise RuntimeError(f"dim can appear at most once, getting {axes}")
        if not axes:
            return self
        mask = sum(1 << a for a in set(axes))
        return self._as_view(Tensor._from_term(_TH.flip(self.term, mask), self._dtype, self._shape),
                             lambda b: b.flip(axes), lambda x: (x.flip(axes), None))

    def split(self, sizes, dim: int = 0) -> "tuple[Tensor, ...]":
        """Pieces of `sizes` along dim, an int size leaving a shorter last piece (tinygrad
        mixin/movement.py:423-448)."""
        dim = self._resolve_dim(dim)
        n = self._shape[dim]
        if isinstance(sizes, int):
            sizes = [min(sizes, n - i) for i in range(0, max(1, n), max(1, sizes))]
        out, at = [], 0
        for sz in sizes:
            out.append(self.shrink([(at, at + sz) if a == dim else None for a in range(self.ndim)]))
            at += sz
        return tuple(out)

    def chunk(self, chunks: int, dim: int = 0) -> "list[Tensor]":
        """chunks pieces of ceil(size / chunks) along dim (tinygrad mixin/movement.py:449-473)."""
        n = self._shape[self._resolve_dim(dim)]
        return list(self.split(-(-n // chunks) if n else [0] * chunks, dim=dim))

    def unsqueeze(self, dim: int) -> "Tensor":
        """A new axis of size 1 at `dim` (tinygrad mixin/movement.py:308-321)."""
        dim = self._resolve_dim(dim, extra=1)
        return self.reshape(*self._shape[:dim], 1, *self._shape[dim:])

    def cat(self, *args: "Tensor", dim: int = 0) -> "Tensor":
        """Concatenate self and `args` along `dim` (tinygrad mixin/op.py:754-773): equal pieces
        stack and flatten, others are zero-padded to the output extent and the pads summed."""
        dim = self._resolve_dim(dim)
        for arg in args:
            assert arg.ndim == self.ndim and all(
                ti == ai for i, (ti, ai) in enumerate(zip(self._shape, arg._shape)) if i != dim)
        if all(t._shape[dim] == self._shape[dim] for t in args):
            return self.stack(*args, dim=dim).flatten(dim, dim + 1)
        return Tensor._cat_padded([self, *args], dim)

    @staticmethod
    def _cat_padded(tensors: list, dim: int) -> "Tensor":
        # The pads sum, so a -0.0 comes out as +0.0, where tinygrad's STACK keeps it.
        dim_cumsum = list(itertools.accumulate([t._shape[dim] for t in tensors], initial=0))
        padded = [t.pad(tuple((dim_cumsum[i], dim_cumsum[-1] - dim_cumsum[i + 1]) if j == dim else None
                              for j in range(t.ndim)))
                  for i, t in enumerate(tensors)]
        return functools.reduce(Tensor.__add__, padded[1:], padded[0])

    def stack(self, *args: "Tensor", dim: int = 0) -> "Tensor":
        """Stack self and `args` along a new axis `dim` (tinygrad mixin/movement.py:256-272); with
        no STACK op the unsqueezed pieces concatenate padded."""
        tensors = argfix(self, *args)
        dim = tensors[0]._resolve_dim(dim, extra=1)
        assert all(t._shape == tensors[0]._shape for t in tensors), \
            f"all shapes must match for stack, got {[t._shape for t in tensors]}"
        # tinygrad's STACK of one source is the source (uop/ops.py:110).
        if len(tensors) == 1:
            return tensors[0].unsqueeze(dim)
        return Tensor._cat_padded([t.unsqueeze(dim) for t in tensors], dim)

    # ---- indexed ops (native UOP_GATHER on the CPU backend) -----------

    def _resolve_dim(self, dim: int, *, extra: int = 0) -> int:
        # tinygrad mixin/movement.py:81-84.
        total = self.ndim + extra
        if not -max(1, total) <= dim <= max(1, total) - 1:
            raise IndexError(
                f"{dim=} out of range {[-max(1, total), max(1, total) - 1]}")
        return dim + total if dim < 0 else dim

    def gather(self, dim: int, index: "Tensor") -> "Tensor":
        """Values of self along `dim` at `index`, 0 out of range (tinygrad mixin/op.py:1023-1041):
        a UOP_GATHER on the CPU, elsewhere tinygrad's one-hot select; both differentiable."""
        if index.ndim != self.ndim:
            raise RuntimeError(
                f"self.ndim must equal index.ndim, {self.ndim=}, {index.ndim=}")
        dim = self._resolve_dim(dim)
        assert all(s >= i for d, (s, i) in enumerate(zip(self._shape, index._shape))
                   if d != dim), \
            "requires self.shape[d] >= index.shape[d] for all d != dim"
        if not dtypes.is_int(index._dtype):
            raise RuntimeError(
                f"_one_hot_along_dim expects int index tensor, getting {index._dtype}")
        if index.numel() == 0 or self._shape[dim] == 0:
            return Tensor(np.zeros(index._shape, dtype=_to_np_dtype(self._dtype)), dtype=self._dtype)
        if not _native_indexing():
            x = self.shrink_to(tuple(i if d != dim else None for d, i in enumerate(index._shape)))
            x = x.unsqueeze(-1).transpose(-1, dim)
            return index.unsqueeze(-1)._one_hot_along_dim(self._shape[dim]).where(x, 0).sum(-1, dtype=self._dtype)
        t = _TH.gather(self.term, index.term, dim)
        if int(t) == 0:
            raise RuntimeError(
                f"gather: cannot index {self._shape} along {dim} by {index._shape}")
        return Tensor._from_term(t, self._dtype, index._shape)

    def _pre_scatter(self, dim: int, index: "Tensor", src: "Tensor"
                     ) -> "tuple[int, Tensor]":
        """tinygrad's _pre_scatter checks in its order and exception types (mixin/op.py:1077-1093,
        then _one_hot_along_dim's int check, :1006); returns dim and src shrunk to index (:1088)."""
        dim = self._resolve_dim(dim)
        assert index.ndim == self.ndim == src.ndim, (
            f"self.ndim, index.ndim and src.ndim must all equal, "
            f"{self.ndim=} {index.ndim=} {src.ndim=}")
        assert all((d == dim or s >= i) and r >= i for d, (s, i, r) in
                   enumerate(zip(self._shape, index._shape, src._shape))), (
            f"All dimensions of {index.shape=} should be <= to all dimensions of "
            f"{src.shape=} and all dimensions except dimension {dim} of {self.shape=}")
        if self._dtype != src._dtype:
            raise RuntimeError(f"expect {self.dtype=} to be equal to {src.dtype=}")
        if src._shape != index._shape:
            src = src.shrink_to(index._shape)
        if not dtypes.is_int(index._dtype):
            raise RuntimeError(
                f"_one_hot_along_dim expects int index tensor, getting {index._dtype}")
        return dim, src

    def _scatter_native(self, dim: int, index: "Tensor", src: "Tensor", kind: int,
                        include_self: bool) -> "Tensor":
        t = _TH.scatter(self.term, index.term, src.term, dim, kind, include_self)
        if int(t) == 0:
            raise RuntimeError(f"scatter: cannot scatter {src._shape} into "
                               f"{self._shape} along {dim} by {index._shape}")
        return Tensor._from_term(t, self._dtype, self._shape)

    def _scatter_reduced(self, dim: int, index: "Tensor", src: "Tensor",
                         reduce: "str | None", include_self: bool) -> "Tensor":
        """Scatter for reduce "sum", "prod", "mean", "amax", "amin" or None (the last write wins): native
        UOP_SCATTERs on the CPU (two for mean), elsewhere tinygrad's one-hot folds; empty operands run
        no kernel."""
        # A sum accumulates in acc and, of ints, stays there; the mean of ints is float32.
        acc, is_float = sum_acc_dtype(self._dtype), dtypes.is_float(self._dtype)
        out = (self._dtype if is_float or reduce not in ("sum", "mean")
               else acc if reduce == "sum" else dtypes.float32)
        if self.numel() == 0:
            return Tensor(np.zeros(self._shape, dtype=_to_np_dtype(out)), dtype=out)
        if index.numel() == 0:
            # Nothing lands: tinygrad keeps self's values exactly, but its amax / amin turn
            # a NaN self into the identity (mixin/op.py:1129-1130) where this keeps the NaN; its
            # reduce=None merge cannot broadcast the empty one-hot axis and raises (:1170-1177).
            if reduce is None:
                moved = list(index._shape) + [self._shape[dim]]
                moved[dim], moved[-1] = moved[-1], moved[dim]
                raise IndexError("shape mismatch: objects cannot be broadcast to a single shape "
                                 f"({tuple(moved)}, {tuple(moved)}, {tuple(self._shape)})")
            return self.cast(out) * 1
        # The kernel's max / min identity is a 32-bit payload, too short for a 64-bit int's.
        if not _native_indexing() or (reduce in ("amax", "amin") and self._dtype in (dtypes.int64, dtypes.uint64)):
            return self._scatter_one_hot(dim, index, src, reduce, include_self)
        if reduce is None:
            return self._scatter_native(dim, index, src, K.SCATTER_REPLACE, False)
        if reduce in ("amax", "amin", "prod"):
            kind = {"amax": K.SCATTER_MAX, "amin": K.SCATTER_MIN, "prod": K.SCATTER_PROD}[reduce]
            return self._scatter_native(dim, index, src, kind, include_self)
        total = self.cast(acc)._scatter_native(dim, index, src.cast(acc), K.SCATTER_SUM, include_self)
        if reduce == "sum":
            return total.cast(out)
        # tinygrad's count (mixin/op.py:1132): the hits, plus 1 where self
        # takes part.  A SUM scatter of ones onto ones adds exactly that.
        count = _const_broadcast(1, self._shape, dtypes.float32)._scatter_native(
            dim, index, _const_broadcast(1, index._shape, dtypes.float32),
            K.SCATTER_SUM, include_self)
        return (total.cast(least_upper_dtype(acc, dtypes.float32)) / count).cast(out)

    def _scatter_one_hot(self, dim: int, index: "Tensor", src: "Tensor",
                         reduce: "str | None", include_self: bool) -> "Tensor":
        """tinygrad's scatter_reduce and scatter (mixin/op.py:1078-1187): src beside a one-hot mask of
        index over a new last axis, both padded to self, folded along it; no data-dependent store."""
        n = self._shape[dim]
        src = src.unsqueeze(-1).expand(*src._shape, n).transpose(-1, dim).pad_to(*self._shape, None)
        mask = index.unsqueeze(-1)._one_hot_along_dim(n).transpose(-1, dim).pad_to(*self._shape, None)
        def keep(a, b): return a if include_self else mask.any(-1).logical_not().where(a, b)
        if reduce is None:
            return self._masked_merge(src, mask, (-1,))
        if reduce == "sum":
            return mask.where(src, 0).sum(-1).add(keep(self, 0))
        if reduce == "prod":
            return mask.where(src, 1).prod(-1).mul(keep(self, 1))
        if reduce == "amax":
            m = dtypes.min(src._dtype)
            return mask.where(src, m).max(-1).maximum(keep(self, m))
        if reduce == "amin":
            m = dtypes.max(src._dtype)
            return mask.where(src, m).min(-1).minimum(keep(self, m))
        count = mask.where(1, 0).sum(-1).add(keep(1, 0))
        return mask.where(src, 0).sum(-1).add(keep(self, 0)).div(count)

    def scatter_reduce(self, dim: int, index: "Tensor", src: "Tensor", reduce: str,
                       include_self: bool = True) -> "Tensor":
        """src folded into self at `index` along `dim` by "sum", "prod", "mean", "amax" or "amin"
        (tinygrad mixin/op.py:1095-1134); an out-of-range index is dropped."""
        # amax / amin fold from the dtype's min / max (mixin/op.py:1129-1130) by tinygrad's CPU
        # compare-select: the first of equal values stays, and a NaN, src or self, never wins.
        dim, src = self._pre_scatter(dim, index, src)
        if reduce not in ("sum", "prod", "mean", "amax", "amin"):
            raise RuntimeError(f"{reduce=} must be one of 'sum', 'prod', 'mean', 'amax', 'amin'")
        return self._scatter_reduced(dim, index, src, reduce, include_self)

    def scatter(self, dim: int, index: "Tensor", src, reduce: "str | None" = None
                ) -> "Tensor":
        """src written into self at `index` along `dim`, the last write winning (tinygrad
        mixin/op.py:1136-1168)."""
        if reduce not in {None, "add", "multiply"}:
            raise TypeError(f"{reduce=} must be one of None, 'multiply', or 'add'")
        if isinstance(src, (int, float, bool)):
            if index.numel() == 0:
                src = Tensor(np.zeros(index._shape, _to_np_dtype(self._dtype)), dtype=self._dtype)
            else:
                src = _const_broadcast(src, index._shape, self._dtype)
        elif reduce:
            raise TypeError("non-scalar src is not supported with reduce arg. use scatter_reduce")
        if reduce == "add":
            return self.scatter_reduce(dim, index, src, "sum", include_self=True)
        if reduce == "multiply":
            return self.scatter_reduce(dim, index, src, "prod", include_self=True)
        dim, src = self._pre_scatter(dim, index, src)
        return self._scatter_reduced(dim, index, src, None, False)

    def _gather_rows(self, idx: "Tensor", wrap: bool) -> "Tensor":
        """self[idx] along axis 0, a zero row out of range; `wrap` first counts a negative index
        from the end (tinygrad mixin/op.py:95), on the gather's index grid so it fuses in."""
        rest = tuple(self._shape[1:])
        n = idx.numel()
        if n == 0:
            return Tensor(np.zeros((*idx._shape, *rest), dtype=_to_np_dtype(self._dtype)),
                          dtype=self._dtype)
        ix = idx.reshape(n, *([1] * len(rest))).expand(n, *rest)
        if wrap:
            s = ix._shape
            neg = ix < _const_broadcast(0, s, ix._dtype)
            ix = ix + neg * _const_broadcast(self._shape[0], s, ix._dtype)
        return self.gather(0, ix).reshape(*idx._shape, *rest)

    def _index_rows(self, idx) -> "Tensor":
        """Advanced getitem by one int Tensor / list / ndarray index on axis 0 (tinygrad
        mixin/op.py:84-95): a negative index counts from the end, one still out of range reads 0."""
        if isinstance(idx, Tensor):
            if not dtypes.is_int(idx._dtype):
                raise IndexError(f"index dtype {idx._dtype} is not supported")
            return self._gather_rows(idx, wrap=True)
        arr = np.asarray(idx)
        if arr.size and not np.issubdtype(arr.dtype, np.integer):
            raise IndexError(f"{idx=} contains non-int element")
        size = self._shape[0]
        arr = arr.astype(np.int64)
        arr = np.where(arr < 0, arr + size, arr)
        # An index still out of range reads a zero row whatever its value,
        # so -1 stands for every one of them and all indices fit int32.
        arr = np.where((arr >= 0) & (arr < size), arr, -1).astype(np.int32)
        return self._gather_rows(Tensor(arr, dtype=dtypes.int32), wrap=False)

    def __getitem__(self, indices):
        """tinygrad's getitem (mixin/op.py:57-146, OpMixin._getitem); on the CPU an int Tensor,
        list or ndarray index alone takes the native row gather (_index_rows)."""
        if isinstance(indices, list) and all(isinstance(i, int) for i in indices) or \
                not isinstance(indices, (tuple, list)):
            indices = [indices]
        if len(indices) == 1 and isinstance(indices[0], (Tensor, np.ndarray, list)) and _native_indexing():
            return self._index_rows(indices[0])
        return self._getitem([i.tolist() if isinstance(i, np.ndarray) else i for i in indices])

    def __setitem__(self, indices, v) -> None:
        """tinygrad's setitem (tensor.py:502-528): a buffer, a pending write into one or a view of
        one stores v through the view a basic index takes, self[indices].assign(v), and takes an
        advanced index's merged value by an assign; any other tensor takes the merged value."""
        if isinstance(v, Tensor) and v.dtype != self.dtype:
            raise RuntimeError(f"setitem dtype mismatch: {self.dtype=} != {v.dtype=}")
        v = v if isinstance(v, Tensor) else Tensor(v, dtype=self._dtype)
        if isinstance(indices, list) and all(isinstance(i, int) for i in indices) or \
                not isinstance(indices, (tuple, list)):
            indices = [indices]
        basic = not any(isinstance(i, (Tensor, list, tuple, np.ndarray)) for i in indices)
        # A full with no buffer, or a view of one, takes the merged value, as tinygrad's replaces an
        # unrealized tensor (tensor.py:518-520).
        storage = _has_storage(self)
        if storage and basic:
            view = self._getitem(list(indices))
            if view._view is not None:
                # `t[i] += x` stored through the view already, and v reads past it.
                if int(v.term) != int(view.term):
                    view.assign(v)
                return
        merged = self._getitem([i.tolist() if isinstance(i, np.ndarray) else i for i in indices], v)
        if storage:
            self.assign(merged)
            if self._view is None and basic:
                _refresh_views(self)
        else:
            full = _lazy_full(self)
            self.replace(merged)
            if full:
                _FULLS[id(self)] = self

    # An in-place op assigns (tinygrad tensor.py:506-517).
    def __iadd__(self, x):      return self.assign(self.add(x))
    def __isub__(self, x):      return self.assign(self.sub(x))
    def __imul__(self, x):      return self.assign(self.mul(x))
    def __itruediv__(self, x):  return self.assign(self.div(x))
    def __ifloordiv__(self, x): return self.assign(self.__floordiv__(x))
    def __ipow__(self, x):      return self.assign(self.pow(x))
    def __iand__(self, x):      return self.assign(self.bitwise_and(x))
    def __ior__(self, x):       return self.assign(self.bitwise_or(x))
    def __ixor__(self, x):      return self.assign(self.bitwise_xor(x))
    def __ilshift__(self, x):   return self.assign(self.lshift(x))
    def __irshift__(self, x):   return self.assign(self.rshift(x))
    def __imatmul__(self, x):   return self.assign(self.matmul(x))

    # ---- nn-flavoured helpers (compose Tensor ops) --------------------

    def linear(self, weight: "Tensor", bias: "Tensor | None" = None,
               dtype: DType | None = None) -> "Tensor":
        """x * weight for a 1-D weight, else x @ weight, then + bias (src/nn/linear.c), all of
        them cast to `dtype` where one is given."""
        if dtype is not None:
            return self.cast(dtype).linear(weight.cast(dtype), None if bias is None else bias.cast(dtype))
        args = [self._nn(), weight._nn(), None if bias is None else bias._nn()]
        r = _TH.nn("linear", args)
        if r is None:
            raise ValueError(f"cannot linear {self._shape} and {weight._shape}")
        return Tensor._from_nn(r, "linear")

    def batchnorm(self, weight: "Tensor | None", bias: "Tensor | None",
                  mean: "Tensor", invstd: "Tensor", axis=1) -> "Tensor":
        """Batchnorm over `axis` with a precomputed mean and invstd = 1 / sqrt(var + eps)
        (src/nn/batchnorm.c)."""
        args = [self._nn(), None if weight is None else weight._nn(),
                None if bias is None else bias._nn(), mean._nn(), invstd._nn()]
        axes = [axis] if isinstance(axis, int) else list(axis)
        return Tensor._from_nn(_TH.nn("batchnorm", args, axes), "batchnorm")

    def layernorm(self, axis=-1, eps: float = 1e-5) -> "Tensor":
        axes = [axis] if isinstance(axis, int) else list(axis)
        return Tensor._from_nn(_TH.nn("layernorm", [self._nn()], axes, [eps]), "layernorm")

    def _max_pool(self, k_, s_, d_) -> "Tensor":
        """_pool(k_, s_, d_).max over the window axes (src/nn/max_pool2d.c)."""
        s_, d_ = make_tuple(s_, len(k_)), make_tuple(d_, len(k_))
        return Tensor._from_nn(_TH.nn("max_pool2d", [self._nn()], [*k_, *s_, *d_]), "max_pool2d")

    def conv2d(self, weight: "Tensor",
               bias: "Tensor | None" = None,
               groups: int = 1, stride=1, dilation=1, padding=0,
               dtype: DType | None = None) -> "Tensor":
        """tinygrad's conv2d over weight.ndim - 2 spatial axes (src/nn/conv2d.c): a pad, the
        _pool unfold, one broadcast MUL and a sum over (cin, *kernel), in `dtype` where given."""
        opts = _conv_opts(weight.ndim - 2, groups, stride, dilation, padding)
        opts += [] if dtype is None else [to_dtype(dtype).thvm_id]
        args = [self._nn(), weight._nn(), None if bias is None else bias._nn()]
        r = _TH.nn("conv2d", args, opts)
        return Tensor._from_nn(r, f"conv2d {self._shape} * {weight._shape} groups={groups}")

    def conv_transpose2d(self, weight: "Tensor", bias: "Tensor | None" = None, groups: int = 1,
                         stride=1, dilation=1, padding=0, output_padding=0) -> "Tensor":
        """tinygrad's conv_transpose2d (src/nn/conv_transpose2d.c), weight (C_in, C_out / groups,
        *kernel)."""
        opts = _conv_opts(weight.ndim - 2, groups, stride, dilation, padding, output_padding)
        args = [self._nn(), weight._nn(), None if bias is None else bias._nn()]
        r = _TH.nn("conv_transpose2d", args, opts)
        return Tensor._from_nn(r, f"conv_transpose2d {self._shape} * {weight._shape}")

    # ---- transformer / GPT2 ops ---------------------------------------

    @property
    def T(self) -> "Tensor":
        """transpose(): dims 0 and 1 swapped (tinygrad mixin/movement.py:323-328)."""
        return self.transpose()

    @classmethod
    def arange(cls, start, stop=None, step=1,
               dtype: DType | None = None) -> "Tensor":
        """1-D ramp [start, stop) by `step` (tinygrad mixin/op.py:166-195)."""
        if stop is None:
            stop, start = start, 0
        lo, hi = (start, stop - step) if step > 0 else (stop - step, start)
        if dtype is None:
            # An int range takes the first of tinygrad's commit_int ladder that holds it (dtype.py:171-174).
            ladder = (dtypes.default_int, dtypes.int32, dtypes.int64, dtypes.uint64)
            dtype = (dtypes.default_float if any(isinstance(x, float) for x in (start, stop, step))
                     else next((d for d in ladder if d.min <= lo and hi <= d.max), dtypes.int64))
        dtype = to_dtype(dtype)
        if lo < dtype.min or dtype.max < hi:
            raise OverflowError(f"arange [{start}, {stop}) is not representable in dtype {dtype}")
        if not dtypes.is_float(dtype) and not all(_lazy_int(int(v)) for v in (start, stop, step)):
            return Tensor(np.arange(start, stop, step, dtype=_to_np_dtype(dtype)), dtype=dtype)
        return Tensor._from_nn(_TH.nn("arange", [], [dtype.thvm_id], [start, stop, step]), "arange")

    def cast(self, dtype: DType) -> "Tensor":
        """Cast to `dtype` (thvm UOP_CAST)."""
        dtype = to_dtype(dtype)
        if dtype == self._dtype:
            return self
        t = _TH.cast(self.term, dtype.thvm_id)
        return Tensor._from_term(t, dtype, self._shape)

    def bitcast(self, dtype: DType) -> "Tensor":
        """self's bits read as `dtype` (tinygrad mixin/dtype.py:38-53); another itemsize rescales the
        last axis (uop/ops.py:392-397), built from bitcasts of one itemsize, shifts and casts as
        tinygrad's expand_bitcast (schedule/prepare.py:153-162)."""
        dtype = to_dtype(dtype)
        if dtype == self._dtype:
            return self
        src = self._dtype
        ns, os_ = dtype.itemsize, src.itemsize
        if ns == os_:
            out = Tensor._from_term(_TH.bitcast(self.term, dtype.thvm_id), dtype, self._shape)
        else:
            if not self._shape or (self._shape[-1] * os_) % ns:
                raise RuntimeError("unsupported size in bitcast")
            uint = {1: dtypes.uint8, 2: dtypes.uint16, 4: dtypes.uint32, 8: dtypes.uint64}
            tmp = self.bitcast(uint[os_])
            if ns > os_:
                rate = ns // os_
                tmp = tmp.reshape(*self._shape[:-1], self._shape[-1] // rate, rate)
                parts = [tmp[..., i:i + 1].cast(uint[ns]) << (8 * i * os_) for i in range(rate)]
                out = functools.reduce(lambda a, b: a + b, parts).squeeze(-1).bitcast(dtype)
            else:
                parts = [tmp >> (8 * i * ns) for i in range(os_ // ns)]
                out = parts[0].stack(*parts[1:], dim=-1).flatten(-2).cast(uint[ns]).bitcast(dtype)
        return self._as_view(out, lambda b: b.bitcast(dtype), lambda x: (x.bitcast(src), None))

    # tinygrad mixin/dtype.py:55-142.
    def float(self) -> "Tensor":    return self.cast(dtypes.float32)
    def half(self) -> "Tensor":     return self.cast(dtypes.float16)
    def int(self) -> "Tensor":      return self.cast(dtypes.int32)
    def bool(self) -> "Tensor":     return self.cast(dtypes.bool)
    def bfloat16(self) -> "Tensor": return self.cast(dtypes.bfloat16)
    def double(self) -> "Tensor":   return self.cast(dtypes.double)
    def long(self) -> "Tensor":     return self.cast(dtypes.long)
    def short(self) -> "Tensor":    return self.cast(dtypes.short)
    def is_floating_point(self) -> bool: return dtypes.is_float(self._dtype)
    def element_size(self) -> int:  return self._dtype.itemsize
    def nbytes(self) -> int:        return self.numel() * self.element_size()

    def to(self, device, force: bool = False) -> "Tensor":
        """Device move (tinygrad tensor.py:353-367): the identity, as DEV picks thvm's one device at
        process start; `force` has nothing to transfer, thvm's leaves being backend buffers."""
        del force
        Device.canonicalize(device)
        return self

    def to_(self, device) -> "Tensor":
        """In-place device move (tinygrad tensor.py:345-356): the identity, as for to()."""
        Device.canonicalize(device)
        return self

    def const_like(self, value, dtype: DType | None = None) -> "Tensor":
        """A lazy constant of self's shape, in self's dtype or dtype (tinygrad const_like)."""
        return _const_broadcast(value, self._shape, self._dtype if dtype is None else to_dtype(dtype))

    def gelu(self, approximate: str = "tanh") -> "Tensor":
        """tinygrad mixin/elementwise.py:780-795 (src/nn/elementwise.c)."""
        if approximate not in ("tanh", "none"):
            raise RuntimeError(f"{approximate=} is not supported")
        return self._elementwise("gelu" if approximate == "tanh" else "gelu_erf")

    def erf(self) -> "Tensor":
        """Abramowitz and Stegun 7.1.26, as tinygrad (mixin/elementwise.py:1059-1071)."""
        return self._elementwise("erf")

    def triu(self, diagonal: int = 0) -> "Tensor":
        """The upper-triangular part, other elements 0 (src/nn/tri.c)."""
        return Tensor._from_nn(_TH.nn("tri", [self._nn()], [diagonal, 0]), "triu")

    def tril(self, diagonal: int = 0) -> "Tensor":
        """The lower-triangular part, other elements 0 (src/nn/tri.c)."""
        return Tensor._from_nn(_TH.nn("tri", [self._nn()], [diagonal, 1]), "tril")

    def embedding(self, idx: "Tensor") -> "Tensor":
        """Rows of self (vocab, embed) at the int ids `idx`, a zero row outside [0, vocab) (tinygrad
        nn/__init__.py:366-368): on the CPU one native gather, elsewhere tinygrad's one-hot select;
        both differentiable into self."""
        if _native_indexing():
            return self._gather_rows(idx, wrap=False)
        hit = Tensor.arange(self._shape[0]) == idx.unsqueeze(-1)
        return hit.unsqueeze(-1).where(self, 0).sum(-2, dtype=self._dtype)

    def dropout(self, p: float = 0.5) -> "Tensor":
        """Each element zeroed with probability p under TRAINING, the rest scaled by 1 / (1 - p)
        (tinygrad mixin/rand.py, Srivastava et al. 2014); outside TRAINING, self."""
        if not 0 <= p <= 1:
            raise ValueError(f"{p=} is out of range [0, 1]")
        if not TRAINING or p == 0:
            return self
        if p == 1:
            return self * 0
        return (self.rand_like(dtype=dtypes.default_float, contiguous=False) >= p).contiguous().where(self, 0) / (1.0 - p)

    def scaled_dot_product_attention(self, key: "Tensor", value: "Tensor",
                                     attn_mask: "Tensor | None" = None,
                                     dropout_p: float = 0.0,
                                     is_causal: bool = False, enable_gqa: bool = False) -> "Tensor":
        """softmax((q @ k^T) / sqrt(d_k) + mask) @ value, the mask causal or additive (tinygrad
        mixin/rand.py:298-327); enable_gqa repeats each key / value head over its query group."""
        q = self
        if enable_gqa:
            key = key.repeat_interleave(int(self._shape[-3] // key.shape[-3]), dim=-3)
            value = value.repeat_interleave(int(self._shape[-3] // value.shape[-3]), dim=-3)
        if is_causal and attn_mask is not None:
            raise RuntimeError("cannot set attn_mask when is_causal=True")
        if dropout_p and TRAINING:
            # Dropout falls inside the C op, so tinygrad's composition (mixin/rand.py:298-327).
            qk = q.matmul(key.transpose(-2, -1), dtype=least_upper_dtype(q.dtype, key.dtype, dtypes.float32))
            qk = qk / math.sqrt(q.shape[-1])
            if is_causal:
                attn_mask = qk.const_like(1).cast(dtypes.bool).tril()
            if attn_mask is not None:
                qk = qk + (attn_mask.where(0, -float("inf")) if attn_mask.dtype == dtypes.bool else attn_mask)
            return qk.cast(self._dtype).softmax(-1).dropout(dropout_p) @ value
        args = [q._nn(), key._nn(), value._nn(), None if attn_mask is None else attn_mask._nn()]
        r = _TH.nn("scaled_dot_product_attention", args, [1 if is_causal else 0])
        return Tensor._from_nn(r, "scaled_dot_product_attention")

    def multinomial(self, num_samples: int = 1, replacement: bool = False) -> "Tensor":
        """`num_samples` indices per row drawn by the weights in self (tinygrad mixin/rand.py:251-276):
        uniform draws counted against the row's cdf, or Efraimidis-Spirakis keys without replacement."""
        assert 1 <= self.ndim <= 2 and num_samples > 0, f"{self.ndim=} must be 1 or 2 dim, {num_samples=} must be positive"
        weight = self.unsqueeze(0) if self.ndim == 1 else self
        assert replacement or num_samples <= weight.shape[1], "no replacement samples must not exceed population size"
        if replacement or num_samples == 1:
            cdf = (cw := weight.cumsum(1).float()) / cw[:, -1].unsqueeze(1)
            unif_samples = Tensor.rand(num_samples, cdf.shape[0], 1)
            indices = (unif_samples >= cdf).sum(2).permute((1, 0))
        else:
            indices = (weight.rand_like(dtype=dtypes.float32).log2() / weight).topk(num_samples, dim=1)[1]
        return (indices.squeeze(0) if self.ndim == 1 else indices).cast(dtypes.int32)
