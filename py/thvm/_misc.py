"""TinyJit and Variable.  thvm has no symbolic kernels: a bound Variable is its int
value, and a capture bakes in the call's non-Tensor arguments, so a call with others
captures again."""
from __future__ import annotations

import functools
import json
import types

from .helpers import getenv
from .uop_ops import UOp


class BoundVar(int, UOp):
    """A bound Variable: an int, so it serves as a shrink bound and in arithmetic, with
    tinygrad's `.val`; it is also a UOp, which gpt2's forward tests tokens for."""

    @property
    def val(self) -> int:
        return int(self)


class Variable:
    """tinygrad's Variable (tinygrad/__init__.py:9); bind() returns the value as a
    BoundVar, so each value compiles its own kernels."""

    def __init__(self, name: str, lower: int, upper: int):
        self.name, self.lower, self.upper = name, lower, upper

    @property
    def val(self) -> int:
        raise RuntimeError(f"unbound Variable {self.name} has no value")

    def bind(self, value: int) -> "BoundVar":
        if not (self.lower <= value <= self.upper):
            raise ValueError(f"{value} out of [{self.lower},{self.upper}]")
        return BoundVar(value)


class JitError(Exception):
    """tinygrad's JitError (engine/jit.py:39)."""


# The TinyJit capturing now (tinygrad engine/realize.py's `capturing`).
capturing: list = []


def _ret_tensors(ret):
    from .tensor import Tensor
    if isinstance(ret, Tensor):
        return [ret]
    if isinstance(ret, (tuple, list, dict)):
        return [t for x in (ret.values() if isinstance(ret, dict) else ret) for t in _ret_tensors(x)]
    return []


def _ret_map(ret, f):
    from .tensor import Tensor
    if isinstance(ret, Tensor):
        return f(ret)
    if isinstance(ret, (tuple, list)):
        return type(ret)(_ret_map(x, f) for x in ret)
    if isinstance(ret, dict):
        return {k: _ret_map(v, f) for k, v in ret.items()}
    return ret


def _check_no_non_tensor_return(ret):
    """tinygrad engine/jit.py:41-46."""
    from .tensor import Tensor
    if ret is None or isinstance(ret, Tensor):
        return
    if isinstance(ret, (tuple, list, dict)):
        for item in (ret.values() if isinstance(ret, dict) else ret):
            _check_no_non_tensor_return(item)
        return
    raise JitError(f"JIT return contains non-Tensor value of type {type(ret).__name__}")


def _prepare_jit_inputs(args, kwargs):
    """tinygrad's _prepare_jit_inputs (engine/jit.py:84-102): the Tensor arguments, positional then
    by keyword, then those one container deep, realized unless in a buffer or a view of one; their
    buf_ids, their names, and per input the (shape, dtype, views) a replay must match, as a capture
    bakes in each input's view.  Also the tensors themselves."""
    from .tensor import Tensor, _TH, _realize_now
    named = [(n, t) for n, t in list(enumerate(args)) + sorted(kwargs.items()) if t.__class__ is Tensor]
    names, tensors = [n for n, _ in named], [t for _, t in named]
    for x in args + tuple(kwargs.values()):
        it = x if isinstance(x, (tuple, list)) else x.values() if isinstance(x, dict) else []
        tensors += [t for t in it if t.__class__ is Tensor and not any(t is y for y in tensors)]
    views = [_TH.view_chain(t.term) for t in tensors]
    if lazy := [t for t, v in zip(tensors, views) if v is None and _TH.ten_get_buf_id(t.term) == 0]:
        _realize_now(*lazy, share=True)
    bases = [v[0] if v else t.term for t, v in zip(tensors, views)]
    ids = [_TH.ten_get_buf_id(b) for b in bases]
    if 0 in ids:
        raise JitError("JIT inputs must be real buffers; use .clone()")
    if len(set(ids)) != len(ids):
        raise JitError("duplicate inputs to JIT")
    info = [(t._shape, t._dtype, ("view", *v[1]) if v else _TH.ten_view_words(t.term)) for t, v in zip(tensors, views)]
    return ids, names, info, tensors


def _jit_symbolic_sig(args, kwargs):
    """The call's non-Tensor arguments, which a capture bakes into its kernels where
    tinygrad binds them per call as var_vals (engine/jit.py:97)."""
    from .tensor import Tensor
    sig = []
    for v in list(args) + [kwargs[k] for k in sorted(kwargs)]:
        if isinstance(v, Tensor):
            continue
        if isinstance(v, BoundVar):
            sig.append(("v", int(v)))
        elif isinstance(v, (int, float, bool, str)):
            sig.append(("c", v))
        else:
            # Any other object keys by identity, so a changed one never replays.
            sig.append(("o", id(v)))
    return tuple(sig)


class _JitCall:
    """A captured op as test/helpers.py's assert_jit_cache_len reads a CALL: its export row."""

    def __init__(self, row):
        self.arg = row

    @property
    def without_after(self):
        return self


class CapturedJit:
    """tinygrad's CapturedJit (engine/jit.py:49-80) over a capture slot: `_linear.src` holds an
    entry per op a replay runs, and a call replays them on that call's input buffers.  Where fxn
    returned one of its inputs, a replay returns that call's tensor, whose buffer it wrote."""

    def __init__(self, ret, slot: int, expected_names, expected_input_info, inputs=()):
        self.ret, self.slot = ret, slot
        self.expected_names, self.expected_input_info = expected_names, expected_input_info
        self._ret_inputs = {id(t): k for t in _ret_tensors(ret) for k, x in enumerate(inputs) if t is x}

    @property
    def _linear(self):
        from .tensor import _TH
        return types.SimpleNamespace(src=[_JitCall(r) for r in _TH.jit_ops(self.slot) if not r[14]])

    def __call__(self, input_ids, inputs=()):
        from .tensor import _TH
        _TH.jit_replay_with_inputs(self.slot, input_ids)
        if not self._ret_inputs:
            return self.ret
        return _ret_map(self.ret, lambda t: inputs[self._ret_inputs[id(t)]] if id(t) in self._ret_inputs else t)

    def free_intermediates(self):
        """tinygrad's free_intermediates (engine/jit.py:80): the capture's buffers are released,
        and the next call captures again."""
        from .tensor import _TH
        _TH.jit_drop(self.slot)
        self.slot = 0
        _TH.reclaim()

    def __del__(self):
        try:
            from .tensor import _TH
            _TH.jit_drop(self.slot)
        except Exception:
            pass


class _TinyJit:
    """tinygrad's TinyJit (engine/jit.py:102-176): the first call runs fxn, the second captures
    its dispatches, later ones replay them on their Tensor arguments.  A capture bakes in the
    call's non-Tensor arguments, so a call with others captures again."""

    def __init__(self, fxn, captured=None, prune=False):
        assert fxn or captured, "need either a function or a CapturedJit"
        self.fxn, self.captured, self.prune = fxn, captured, prune
        self.cnt = 2 if fxn is None else 0
        self._sig = None

    def reset(self):
        assert self.fxn is not None, "can't reset without function"
        self.cnt, self.captured = 0, None

    def __get__(self, obj, objtype):
        return functools.partial(self.__call__, obj)

    def __call__(self, *args, **kwargs):
        from .tensor import _TH, _realize_now, _realize_pending
        ids, names, info, inputs = _prepare_jit_inputs(args, kwargs)
        sig = _jit_symbolic_sig(args, kwargs)
        if not getenv("JIT", 1) or self.cnt == 0:
            ret = self.fxn(*args, **kwargs)
            if ts := _ret_tensors(ret):
                _realize_now(*ts, share=True)
        elif self.cnt == 1 or (self.fxn is not None and (sig != self._sig or self.captured.slot == 0)):
            if capturing:
                raise RuntimeError(f"having TinyJit inside another TinyJit is not supported {len(capturing)=} {capturing=}")
            # An assign from outside fn realizes now, so the capture never records it.
            _realize_pending()
            self.captured = None
            slot = _TH.jit_begin()
            if slot == 0:
                # No capture slot is free: run fxn uncaptured, and capture on a later call.
                ret = self.fxn(*args, **kwargs)
                if ts := _ret_tensors(ret):
                    _realize_now(*ts, share=True)
                return ret
            ret = None
            capturing.append(self)
            try:
                try:
                    ret = self.fxn(*args, **kwargs)
                    # A lazy result records nothing until realized (tinygrad engine/jit.py:140).
                    if ts := _ret_tensors(ret):
                        _realize_now(*ts, share=True)
                finally:
                    capturing.clear()
                    # Every result is a root, whose buffer the replay's packing never reuses.
                    _TH.jit_end([t.term for t in _ret_tensors(ret)])
            except BaseException:
                # No CapturedJit owns the slot yet, and there are 63 of them.
                _TH.jit_drop(slot)
                raise
            captured = CapturedJit(ret, slot, names, info, inputs)
            _TH.jit_check()
            if _TH.jit_op_count(slot) == 0:
                raise JitError("didn't JIT anything!")
            _check_no_non_tensor_return(ret)
            _TH.jit_set_inputs(slot, ids)
            if self.prune:
                _TH.jit_prune(slot)
            _TH.jit_plan(slot)
            self.captured, self._sig = captured, sig
        else:
            if self.captured.expected_names != names:
                raise JitError(f"args mismatch in JIT: {self.captured.expected_names=} != {names}")
            if self.captured.expected_input_info != info:
                raise JitError(f"args mismatch in JIT: {self.captured.expected_input_info=} != {info=}")
            if self.fxn is None and self._sig is not None and _saved_sig(sig) != self._sig:
                raise JitError(f"args mismatch in JIT: a saved capture bakes in its arguments {self._sig}")
            ret = self.captured(ids, inputs)
        self.cnt += 1
        return ret


def TinyJit(fxn=None, **kwargs):
    """tinygrad's TinyJit (engine/jit.py:178-183), as @TinyJit and as @TinyJit(prune=True)."""
    return (lambda f: _TinyJit(f, **kwargs)) if fxn is None else _TinyJit(fxn, **kwargs)


# ---- a captured function as a file (src/jit/save.c) ----

def _saved_sig(sig):
    """The arguments a capture bakes in, but for objects: those are no more after a load."""
    return [list(x) for x in sig if x[0] != "o"]


def _ret_encode(ret, returned_inputs, outs):
    """`ret` as JSON, each Tensor as ["in", k], an input, or ["out", k], the k-th of `outs`."""
    from .tensor import Tensor
    if isinstance(ret, Tensor):
        if id(ret) in returned_inputs:
            return ["in", returned_inputs[id(ret)]]
        if not any(ret is t for t in outs):
            outs.append(ret)
        return ["out", next(k for k, t in enumerate(outs) if t is ret)]
    if isinstance(ret, dict):
        return ["dict", [[k, _ret_encode(v, returned_inputs, outs)] for k, v in ret.items()]]
    if isinstance(ret, (tuple, list)):
        return ["tuple" if isinstance(ret, tuple) else "list", [_ret_encode(x, returned_inputs, outs) for x in ret]]
    return ["none", 0]


def _ret_decode(spec, outs, returned_inputs):
    from .tensor import Tensor
    kind, x = spec
    if kind == "in":
        t = Tensor(0.0)
        returned_inputs.append((t, x))
        return t
    if kind == "out":
        return outs[x]
    if kind == "dict":
        return {k: _ret_decode(v, outs, returned_inputs) for k, v in x}
    if kind == "none":
        return None
    return (tuple if kind == "tuple" else list)(_ret_decode(v, outs, returned_inputs) for v in x)


def _ref_terms(state, names):
    from .tensor import Tensor
    ts = [state[n] for n in names]
    if ts:
        Tensor.realize(*ts)
    return [t.term for t in ts]


def jit_save(jit, fn, metadata=None, refs=None):
    """tinygrad's jit_save (engine/jit.py:183-194 at 3f62a5df): the captured kernels and the buffers they
    read, as the .safetensors file `fn`.  The Tensors of `refs`, a model or a state dict, stay out of it.
    One TinyJit to a file, where tinygrad takes a dict of them too."""
    from .nn_state import get_state_dict
    from .tensor import _TH
    if isinstance(jit, dict):
        raise NotImplementedError("jit_save writes one TinyJit to a file")
    cap = jit.captured
    if cap is None or cap.slot == 0:
        raise JitError("nothing is captured: call the TinyJit twice before saving it")
    state = get_state_dict(refs) if refs is not None else {}
    names, outs = sorted(state), []
    ret = _ret_encode(cap.ret, cap._ret_inputs, outs)
    host = {"ret": ret, "outs": [[list(t.shape), t.dtype.name] for t in outs], "refs": names,
            "names": cap.expected_names, "sig": _saved_sig(jit._sig) if jit.fxn is not None else jit._sig,
            "info": [[[int(d) for d in s], d.name, list(v)] for s, d, v in cap.expected_input_info]}
    more = "".join(f",{json.dumps(str(k))}:{json.dumps(str(v))}"
                   for k, v in [("host", json.dumps(host)), *(metadata or {}).items()])
    if why := _TH.jit_save(cap.slot, [t.term for t in outs], _ref_terms(state, names), more, str(fn)):
        raise JitError(f"cannot save the JIT: {why}")


def jit_load(fn, refs=None):
    """tinygrad's jit_load (engine/jit.py:196-218 at 3f62a5df): the TinyJit that jit_save wrote, on the
    device it was captured on; `refs` holds the Tensors left out, by name."""
    from .dtypes import dtypes
    from .nn_state import get_state_dict, safe_load_metadata
    from .tensor import Tensor, _TH
    header = safe_load_metadata(fn)[2].get("__metadata__", {})
    if "host" not in header:
        raise JitError(f"{fn} holds no saved JIT")
    host = json.loads(header["host"])
    state = get_state_dict(refs) if refs is not None else {}
    slot, terms, why = _TH.jit_load(str(fn), _ref_terms(state, host["refs"]), len(host["outs"]))
    if why:
        raise JitError(f"cannot load {fn}: {why}")
    outs = [Tensor._from_term(t, getattr(dtypes, d), tuple(s)) for t, (s, d) in zip(terms, host["outs"])]
    returned = []
    ret = _ret_decode(host["ret"], outs, returned)
    info = [(tuple(s), getattr(dtypes, d), tuple(v)) for s, d, v in host["info"]]
    captured = CapturedJit(ret, slot, host["names"], info)
    captured._ret_inputs = {id(t): k for t, k in returned}
    captured._ret_held = (outs, returned)
    _TH.jit_plan(slot)
    jit = _TinyJit(None, captured)
    jit._sig = host["sig"]
    return jit
