"""Windows CPU-only GGML MoE replay. Requires gguf, requests and numpy."""
import argparse
import ctypes as C
import os
from pathlib import Path
import re
import struct
import time

import gguf
import numpy as np
import requests

parser = argparse.ArgumentParser()
parser.add_argument("server", type=Path, help="Folder with ggml-base.dll and ggml-cpu.dll")
parser.add_argument("iq3", type=Path, help="Xylolabs IQ3_XXS shard directory")
parser.add_argument("--threads", type=int, default=16)
args = parser.parse_args()
parts = ["gate", "up", "down"]
names = [f"blk.5.ffn_{p}_exps.weight" for p in parts]
url = ("https://huggingface.co/merve/DeepSeek-V4.1-Flash-1214-GGUF/resolve/"
       "611f670c5b215d9c34e002cbcc31c5b9807c3db1/Q3_K_M/"
       "DeepSeek-V4.1-Flash-1214-Q3_K_M-00002-of-00012.gguf")


def fetch(offset, size):
    end = offset + size - 1
    with requests.get(url, headers={"Range": f"bytes={offset}-{end}"}, stream=True, timeout=90) as r:
        r.raise_for_status()
        if r.status_code != 206 or not r.headers["Content-Range"].startswith(f"bytes {offset}-{end}/"):
            raise ValueError("Server did not return requested tensor range")
        if len(r.content) != size:
            raise ValueError("Short tensor range")
        return r.content


def weights():
    for path in sorted(args.iq3.glob("*.gguf")):
        for t in gguf.GGUFReader(path).tensors:
            if t.name in names:
                yield ("IQ3", t.name, int(t.tensor_type), *map(int, t.shape[:2]), t.data[:6].tobytes())
    # This specific Q3 shard has 13 rank-3 tensors and 32-byte alignment.
    header = fetch(0, 65536)
    matches = list(re.finditer(rb"blk\.\d+\.ffn_\w+_exps\.weight", header))
    assert len(matches) == struct.unpack_from("<Q", header, 8)[0] == 13
    start = (matches[-1].end() + struct.calcsize("<I3QIQ") + 31) & ~31
    for m in matches:
        name = m.group().decode()
        if name in names:
            rank, cols, rows, count, typ, off = struct.unpack_from("<I3QIQ", header, m.end())
            assert rank == 3 and count == 384 and typ in (11, 12)
            block, size = gguf.GGML_QUANT_SIZES[gguf.GGMLQuantizationType(typ)]
            yield ("Q3", name, typ, cols, rows, fetch(start + off, 6 * rows * cols // block * size))


class Init(C.Structure):
    _fields_ = [("size", C.c_size_t), ("buffer", C.c_void_p), ("no_alloc", C.c_bool)]


def bind(lib, name, result, *params):
    f = getattr(lib, "ggml_" + name)
    f.restype, f.argtypes = result, params
    return f


folder = args.server.resolve()
search_path = os.add_dll_directory(str(folder))
base = C.CDLL(str(folder / "ggml-base.dll"))
cpu = C.CDLL(str(folder / "ggml-cpu.dll"))
P, I, L = C.c_void_p, C.c_int, C.c_int64
bind(cpu, "cpu_init", None)()
ctx = bind(base, "init", P, Init)(Init(384 << 20, None, False))
tensor = bind(base, "new_tensor_3d", P, P, I, L, L, L)
data = bind(base, "get_data", P, P)
mul = bind(base, "mul_mat_id", P, P, P, P, P)
new_graph = bind(base, "new_graph_custom", P, P, C.c_size_t, C.c_bool)
expand = bind(base, "build_forward_expand", None, P, P)
backend = bind(cpu, "backend_cpu_init", P)()
bind(cpu, "backend_cpu_set_n_threads", None, P, I)(backend, args.threads)
compute = bind(base, "backend_graph_compute", I, P, P)
graphs = {key: new_graph(ctx, 32, False) for key in ("IQ3", "Q3")}
ids = tensor(ctx, int(gguf.GGMLQuantizationType.I32), 6, 1, 1)
C.memmove(data(ids), np.arange(6, dtype=np.int32).tobytes(), 24)
outputs = {}
for key, name, typ, cols, rows, raw in weights():
    w = tensor(ctx, typ, cols, rows, 6)
    assert len(raw) == bind(base, "nbytes", C.c_size_t, P)(w)
    C.memmove(data(w), raw, len(raw))
    n = 6 if "down" in name else 1
    x = tensor(ctx, 0, cols, n, 1)
    inputs = np.random.default_rng(names.index(name)).standard_normal(cols * n, dtype=np.float32)
    C.memmove(data(x), inputs.ctypes.data, inputs.nbytes)
    out = mul(ctx, w, x, ids)
    expand(graphs[key], out)
    outputs[key, name] = np.ctypeslib.as_array((C.c_float * (rows * 6)).from_address(data(out)))

assert len(outputs) == 6
times = {k: [] for k in graphs}
for i in range(12):
    for key in (list(graphs) if i % 2 == 0 else list(reversed(graphs))):
        started = time.perf_counter()
        for _ in range(25):
            if compute(backend, graphs[key]):
                raise RuntimeError("graph compute failed")
        ms = (time.perf_counter() - started) * 1000 / 25
        if i >= 2:
            times[key].append(ms)
for name in names:
    a, b = (outputs[key, name] for key in graphs)
    corr = np.corrcoef(a, b)[0, 1]
    print(name, "output correlation", round(corr, 4))
    assert corr > 0.8
for key, samples in times.items():
    print(key, "ms per layer, median", round(np.median(samples), 3), "samples", np.round(samples, 3))
bind(base, "backend_free", None, P)(backend)
bind(base, "free", None, P)(ctx)
