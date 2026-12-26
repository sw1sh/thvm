"""scaled_dot_product_attention's masks and dtypes, as tinygrad's (mixin/rand.py:315-329 at 3f62a5df).

A bool attn_mask was added to the scores, so it hid nothing, and the scores of fp16 and bf16 queries
were summed in that dtype.

    make py && DEV=cpu PYTHONPATH=py python -m pytest py/tests/test_attention.py -q
"""
import unittest

import numpy as np

import helpers  # noqa: F401
from thvm import Tensor, dtypes


def attend(q, k, v, mask=None):
    """The reference, in float64."""
    s = q.astype(np.float64) @ np.swapaxes(k, -1, -2) / np.sqrt(q.shape[-1])
    if mask is not None:
        s = np.where(mask, s, -np.inf)
    e = np.exp(s - s.max(-1, keepdims=True))
    return e / e.sum(-1, keepdims=True) @ v


class TestAttention(unittest.TestCase):
    def setUp(self):
        rng = np.random.default_rng(0)
        self.q, self.k, self.v = (rng.normal(size=s).astype(np.float32) for s in ((2, 5, 8), (2, 6, 8), (2, 6, 3)))
        self.mask = rng.random((5, 6)) < 0.5
        self.mask[:, 0] = True   # no query without a key

    def test_a_bool_mask_hides_keys(self):
        q, k, v = (Tensor(a).realize() for a in (self.q, self.k, self.v))
        want = attend(self.q, self.k, self.v, self.mask)
        for m in (self.mask, np.broadcast_to(self.mask, (2, 5, 6)).copy()):
            np.testing.assert_allclose(q.scaled_dot_product_attention(k, v, attn_mask=Tensor(m)).numpy(), want, rtol=1e-4, atol=1e-5)
        added = Tensor(np.where(self.mask, 0, -np.inf).astype(np.float32))
        np.testing.assert_allclose(q.scaled_dot_product_attention(k, v, attn_mask=added).numpy(), want, rtol=1e-4, atol=1e-5)

    def test_a_hidden_value_gets_no_gradient(self):
        q, k, v = (Tensor(a).realize() for a in (self.q, self.k, self.v))
        self.mask[:, 3] = False
        g, = q.scaled_dot_product_attention(k, v, attn_mask=Tensor(self.mask)).sum().gradient(v)
        g = g.numpy()
        np.testing.assert_array_equal(g[:, 3], 0)
        self.assertTrue(np.isfinite(g).all() and (g[:, 0] > 0).all())

    def test_half_scores_are_summed_in_float32(self):
        """150 * 150 * 4 is past fp16's largest value; divided by sqrt(4) it is not."""
        big = np.full((3, 4), 150, np.float32)
        val = np.arange(6, dtype=np.float32).reshape(3, 2)
        for dt in (dtypes.float16, dtypes.bfloat16):
            q, v = Tensor(big).cast(dt).contiguous().realize(), Tensor(val).cast(dt).contiguous().realize()
            for causal in (False, True):
                out = q.scaled_dot_product_attention(q, v, is_causal=causal)
                self.assertEqual(out.dtype, dt)
                np.testing.assert_allclose(out.float().numpy(), attend(big, big, val, np.tri(3, dtype=bool) if causal else None), rtol=1e-2)

    def test_half_is_near_float32(self):
        """Also at multiples of 16, which a GPU's tensor cores take, with a batch and without."""
        rng = np.random.default_rng(1)
        big = [rng.normal(size=s).astype(np.float32) for s in ((2, 16, 32), (2, 48, 32), (2, 48, 16))]
        for q, k, v, mask in ((self.q, self.k, self.v, self.mask), (*big, None), (*(a[0] for a in big), None)):
            for dt, tol in ((dtypes.float16, 4e-3), (dtypes.bfloat16, 3e-2)):
                with self.subTest(q=q.shape, dtype=dt):
                    hq, hk, hv = (Tensor(a).cast(dt).contiguous().realize() for a in (q, k, v))
                    out = hq.scaled_dot_product_attention(hk, hv, attn_mask=None if mask is None else Tensor(mask))
                    np.testing.assert_allclose(out.float().numpy(), attend(q, k, v, mask), atol=tol)


if __name__ == "__main__":
    unittest.main()
