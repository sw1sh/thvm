"""`thvm.uop.ops`: tinygrad's Ops and UOp (uop/ops.py) over thvm's terms.  A Tensor's `.uop` reads its
term: `base` under the movement ops, the base's `op` in tinygrad's names, the `realized` Buffer, and
`store` / `after` build a write as tinygrad's assign does.  A bound Variable is a UOp too, as gpt2's
forward tests tokens for one."""
from __future__ import annotations

import enum
import weakref

from .thvm import K, Thvm

_TH = Thvm()

Ops = enum.Enum("Ops", [
    "BUFFER", "CONST", "COPY", "STAGE", "CONTIGUOUS_BACKWARD", "DETACH", "AFTER", "STORE",
    "DEFINE_VAR", "BIND", "RESHAPE", "PERMUTE", "EXPAND", "PAD", "SHRINK", "FLIP", "CAST", "BITCAST",
    "ADD", "MUL", "NEG", "RECIP", "EXP2", "LOG2", "SQRT", "SIN", "POW", "CMPLT", "CMPNE", "CMPEQ",
    "WHERE", "MAX", "REDUCE", "THREEFRY",
])


class Buffer:
    """A realized buffer: one object per live thvm buffer, so tinygrad's `x.uop.base.realized is buf`
    holds across in-place assigns."""

    __slots__ = ("buf_id", "__weakref__")

    def __init__(self, buf_id: int):
        self.buf_id = buf_id

    def __repr__(self) -> str:
        return f"<Buffer {self.buf_id}>"


_BUFFERS: "weakref.WeakValueDictionary[int, Buffer]" = weakref.WeakValueDictionary()


class UOp:
    """A Tensor's term seen as tinygrad's UOp.  It holds the Tensor, whose term a heap collection
    moves, and reads the term when asked; `_base` reads the term under its movement ops, and `_store`
    is the (target, value) pair of a store."""

    @classmethod
    def _of(cls, t, base: bool = False, store=None) -> "UOp":
        u = cls.__new__(cls)
        u._t, u._base, u._store = t, base, store
        return u

    @property
    def _term(self):
        return _TH.uop_base(self._t.term) if self._base else self._t.term

    @property
    def dtype(self):
        return self._t.dtype

    @property
    def shape(self) -> "tuple[int, ...]":
        term = self._term
        return _TH.ten_shape(term) if _TH.term_tag(term) == K.TAG_TEN else self._t.shape

    @property
    def op(self) -> "Ops | None":
        name = _TH.uop_op_name(self._term)
        return Ops[name] if name is not None else None

    @property
    def base(self) -> "UOp":
        return UOp._of(self._t, base=True)

    @property
    def buf_uop(self) -> "UOp":
        if self.base.op is not Ops.BUFFER:
            raise RuntimeError(f"{self.base.op} has no buffer")
        return self.base

    @property
    def realized(self) -> "Buffer | None":
        term = self._term
        if _TH.term_tag(term) != K.TAG_TEN:
            return None
        buf_id = _TH.ten_get_buf_id(term)
        if buf_id == 0:
            return None
        buf = _BUFFERS.get(buf_id)
        if buf is None:
            buf = _BUFFERS[buf_id] = Buffer(buf_id)
        return buf

    @property
    def is_realized(self) -> bool:
        return self.realized is not None

    def store(self, src: "UOp") -> "UOp":
        """A write of src into self, tinygrad's STORE: an ASSIGN, which after() places."""
        from .tensor import Tensor
        t = Tensor._from_term(_TH.binary(K.ASSIGN, self._t.term, src._t.term), self.dtype, self._t.shape)
        return UOp._of(t, store=(self._t, src._t))

    def after(self, *srcs: "UOp") -> "UOp":
        """self once every store in srcs ran, tinygrad's AFTER.  A store into self is self's write
        (or, when self is a view, the store itself, which the enclosing after() places); a store
        through a view of self's buffer, or into another buffer, runs first."""
        from .tensor import Tensor
        if not srcs or any(s._store is None for s in srcs):
            raise NotImplementedError("thvm's after() takes stores")
        if self._t._view is not None:
            if len(srcs) != 1:
                raise NotImplementedError("thvm's after() of a view takes one store")
            return srcs[0]
        me = self._t.term
        term = me
        for s in srcs:
            dst, x = s._store
            if int(dst.term) == int(me):
                term = s._term if int(term) == int(me) else _TH.after(term, s._term)
                continue
            if int(_TH.uop_base(dst.term)) == int(_TH.uop_base(me)) \
                    and _TH.view_store(dst.term, me, x.term) is None:
                raise NotImplementedError("the store's target is no view of this buffer")
            term = _TH.after(term, s._term)
        return UOp._of(Tensor._from_term(term, self.dtype, self._t.shape))

    @staticmethod
    def const(b, dtype=None) -> "UOp":
        from .tensor import Tensor
        return Tensor(b, dtype=dtype).uop

    def cast(self, dtype) -> "UOp":
        from .tensor import Tensor
        return Tensor(self).cast(dtype).uop

    def __repr__(self) -> str:
        return f"<UOp {self.op} {self.shape}>"


__all__ = ["Buffer", "Ops", "UOp"]
