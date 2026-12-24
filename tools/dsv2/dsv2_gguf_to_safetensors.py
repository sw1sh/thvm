#!/usr/bin/env python3
"""Convert an ollama DeepSeek-V2-Lite q8_0 GGUF into a HuggingFace-layout bf16
safetensors file that thvm's dsvHfInit (wl/.../DeepSeekV2/Decode.wl) can load.

Reverse the GGUF dimensions to obtain the output shape. Convert Q8_0
blocks to f32, then round to bf16 where required. Keep experts stacked
so dsvHfWeights can flatten them with a single reshape.

Usage:
  python3 tools/dsv2/dsv2_gguf_to_safetensors.py \
      --gguf ~/.ollama/models/blobs/sha256-458d... \
      --out  ~/.cache/thvm/dsv2_q8_hf.safetensors [--layers N]
"""
import argparse, json, os, struct
import numpy as np

QK8 = 32  # Q8_0 block: 1 f16 scale + 32 int8

GLOBAL = {
    "token_embd.weight": ("model.embed_tokens.weight", "bf16"),
    "output.weight": ("lm_head.weight", "bf16"),
    "output_norm.weight": ("model.norm.weight", "f32"),
}
PER = {
    "attn_norm.weight": ("input_layernorm.weight", "f32"),
    "attn_q.weight": ("self_attn.q_proj.weight", "bf16"),
    "attn_kv_a_mqa.weight": ("self_attn.kv_a_proj_with_mqa.weight", "bf16"),
    "attn_kv_a_norm.weight": ("self_attn.kv_a_layernorm.weight", "f32"),
    "attn_kv_b.weight": ("self_attn.kv_b_proj.weight", "bf16"),
    "attn_output.weight": ("self_attn.o_proj.weight", "bf16"),
    "ffn_norm.weight": ("post_attention_layernorm.weight", "f32"),
    "ffn_gate.weight": ("mlp.gate_proj.weight", "bf16"),
    "ffn_up.weight": ("mlp.up_proj.weight", "bf16"),
    "ffn_down.weight": ("mlp.down_proj.weight", "bf16"),
    "ffn_gate_inp.weight": ("mlp.gate.weight", "f32"),
    "ffn_gate_shexp.weight": ("mlp.shared_experts.gate_proj.weight", "bf16"),
    "ffn_up_shexp.weight": ("mlp.shared_experts.up_proj.weight", "bf16"),
    "ffn_down_shexp.weight": ("mlp.shared_experts.down_proj.weight", "bf16"),
}
EXP = {"ffn_gate_exps.weight": "gate_proj", "ffn_up_exps.weight": "up_proj",
       "ffn_down_exps.weight": "down_proj"}


def output_spec(gname):
    """Return the safetensors key and dtype for one GGUF tensor."""
    if gname in GLOBAL:
        return GLOBAL[gname]
    _, layer, role = gname.split(".", 2)
    prefix = f"model.layers.{layer}."
    if role in PER:
        name, dtype = PER[role]
        return prefix + name, dtype
    if role in EXP:
        return prefix + f"mlp.experts.{EXP[role]}.weight", "bf16"
    raise ValueError(f"unmapped {gname}")


def bf16_bytes(f32):
    """f32 -> bf16 raw bytes (top 16 bits round-to-nearest-even), matching
    thvm src/dtype/fp_convert.c."""
    u = np.ascontiguousarray(f32, dtype="<f4").view(np.uint32)
    nan = ((u & 0x7F800000) == 0x7F800000) & ((u & 0x007FFFFF) != 0)
    rnd = ((u + 0x7FFF + ((u >> 16) & 1)) >> 16).astype(np.uint16)
    nanbf = (((u & 0x80000000) | 0x7FC00000) >> 16).astype(np.uint16)
    return np.where(nan, nanbf, rnd).astype("<u2").tobytes()


def read_header(f):
    rd = lambda fmt: struct.unpack("<" + fmt, f.read(struct.calcsize(fmt)))[0]
    rstr = lambda: f.read(rd("Q")).decode("utf-8", "replace")

    def rval(t):
        if t == 8: return rstr()
        if t == 6: return rd("f")
        if t == 7: return bool(rd("b"))
        if t in (0, 1): return rd("b" if t == 1 else "B")
        if t in (2, 3): return rd("h" if t == 3 else "H")
        if t in (4, 5): return rd("i" if t == 5 else "I")
        if t in (10, 11): return rd("q" if t == 11 else "Q")
        if t == 12: return rd("d")
        if t == 9:
            at = rd("I"); [rval(at) for _ in range(rd("Q"))]; return None
        raise ValueError(t)

    assert f.read(4) == b"GGUF"
    rd("I"); n_tensors = rd("Q"); n_kv = rd("Q")
    align = 32
    for _ in range(n_kv):
        k = rstr(); v = rval(rd("I"))
        if k == "general.alignment": align = v
    tens = {}
    for _ in range(n_tensors):
        name = rstr(); nd = rd("I"); dims = [rd("Q") for _ in range(nd)]
        tens[name] = (dims, rd("I"), rd("Q"))
    ds = f.tell()
    if ds % align: ds += align - (ds % align)
    return tens, ds


def load_f32(mm, ds, dims, qt, off):
    n = int(np.prod(dims))
    base = ds + off
    if qt == 0:
        arr = np.frombuffer(mm, dtype="<f4", count=n, offset=base).astype(np.float32)
    elif qt == 8:
        nb = n // QK8
        raw = np.frombuffer(mm, dtype=np.uint8, count=nb * (2 + QK8), offset=base).reshape(nb, 2 + QK8)
        d = raw[:, 0:2].copy().view(np.float16).reshape(nb, 1).astype(np.float32)
        q = raw[:, 2:].view(np.int8).astype(np.float32)
        arr = (d * q).reshape(-1)
    else:
        raise ValueError(f"quant {qt}")
    return arr.reshape(list(reversed(dims)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gguf", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--layers", type=int, default=27)
    args = ap.parse_args()
    gguf, out = os.path.expanduser(args.gguf), os.path.expanduser(args.out)

    with open(gguf, "rb") as f:
        tens, ds = read_header(f)
    mm = np.memmap(gguf, dtype=np.uint8, mode="r")

    order = [g for g in ("token_embd.weight", "output.weight", "output_norm.weight") if g in tens]
    for n in range(args.layers):
        order += sorted(t for t in tens if t.startswith(f"blk.{n}."))

    DT = {"bf16": ("BF16", 2), "f32": ("F32", 4)}
    header, cursor, plan = {}, 0, []
    for g in order:
        dims, _, _ = tens[g]
        hf, dt = output_spec(g)
        st, width = DT[dt]
        end = cursor + int(np.prod(dims)) * width
        header[hf] = {"dtype": st, "shape": dims[::-1], "data_offsets": [cursor, end]}
        plan.append((g, dt))
        cursor = end
    hj = json.dumps(header, separators=(",", ":")).encode()
    hj += b" " * ((8 - len(hj) % 8) % 8)
    print(f"tensors={len(header)} data={cursor/1e9:.2f}GB header={len(hj)}B out={out}")

    with open(out, "wb") as w:
        w.write(struct.pack("<Q", len(hj))); w.write(hj)
        for done, (g, dt) in enumerate(plan, 1):
            arr = load_f32(mm, ds, *tens[g])
            w.write(arr.astype("<f4", copy=False).tobytes() if dt == "f32" else bf16_bytes(arr))
            if done % 30 == 0:
                print(f"  {done}/{len(order)} gguf tensors")
    print("done:", out, f"{os.path.getsize(out)/1e9:.2f}GB")


if __name__ == "__main__":
    main()
