#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Convert the Simionato/Fasciani LA-2A hardware pickles to plain .npy files.

The pickles are untrusted. Run inspect_pickle.py first. They are loaded with a restricted Unpickler that resolves only the
NumPy array constructors, inside a process with a memory limit where the system supports one; anything else raises.
Nothing about the meaning of the columns is assumed here: survey.py works that out from the audio.

Output, per split, in data/converted/<split>/: x.npy, y.npy, z.npy (float32, C order) and index.json (shapes, hashes).

Usage (from the project root):  <python with NumPy> -I tools/dataset/convert.py data/raw data/converted
"""

import hashlib
import json
import pathlib
import pickle
import resource
import sys

import numpy as np
from numpy._core import multiarray as _multiarray

ALLOWED = {
    ("numpy.core.multiarray", "_reconstruct"): _multiarray._reconstruct,
    ("numpy._core.multiarray", "_reconstruct"): _multiarray._reconstruct,
    ("numpy", "ndarray"): np.ndarray,
    ("numpy", "dtype"): np.dtype,
}
SAMPLE_RATE = 48000  # stated in arXiv 2408.12549, section 4.1
MEMORY_LIMIT = 12 << 30


class RestrictedUnpickler(pickle.Unpickler):
    def find_class(self, module, name):
        try:
            return ALLOWED[(module, name)]
        except KeyError:
            raise pickle.UnpicklingError(f"blocked global {module}.{name}") from None


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while chunk := f.read(1 << 24):
            h.update(chunk)
    return h.hexdigest()


def convert(src, dst):
    with open(src, "rb") as f:
        data = RestrictedUnpickler(f).load()
    if not isinstance(data, dict) or set(data) != {"x", "y", "z"}:
        raise ValueError(f"{src}: unexpected structure {type(data)} {list(data) if isinstance(data, dict) else ''}")
    for key, arr in data.items():
        if not isinstance(arr, np.ndarray) or arr.dtype.hasobject or arr.dtype.kind != "f":
            raise ValueError(f"{src}: {key} is not a plain float array ({getattr(arr, 'dtype', None)})")
        print(f"  {key}: shape {arr.shape}, dtype {arr.dtype}, {'F' if arr.flags.f_contiguous else 'C'} order")
    x, y, z = data["x"], data["y"], data["z"]
    if x.ndim != 2 or x.shape != y.shape or z.shape[0] != x.shape[0]:
        raise ValueError(f"{src}: shapes x{x.shape} y{y.shape} z{z.shape}")

    dst.mkdir(parents=True, exist_ok=True)
    for key, arr in (("x", x), ("y", y), ("z", z)):
        np.save(dst / f"{key}.npy", np.ascontiguousarray(arr.astype(np.float32)))
    index = {
        "source": src.name,
        "source_bytes": src.stat().st_size,
        "source_sha256": sha256(src),
        "sample_rate": SAMPLE_RATE,
        "rows": int(x.shape[0]),
        "samples_per_row": int(x.shape[1]),
        "seconds_per_row": x.shape[1] / SAMPLE_RATE,
        "z": z.tolist(),
        "finite": bool(np.isfinite(x).all() and np.isfinite(y).all()),
    }
    (dst / "index.json").write_text(json.dumps(index, indent=1))
    print(f"{src.name}: rows {index['rows']}, {index['seconds_per_row']:.1f} s/row, finite={index['finite']}")
    print("  z:", z.tolist())


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    try:
        resource.setrlimit(resource.RLIMIT_AS, (MEMORY_LIMIT, MEMORY_LIMIT))
    except (ValueError, OSError):
        pass  # macOS may refuse this limit; the restricted loader is the protection that counts
    raw, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    for split in ("test", "train"):
        if not (raw / f"LA2A_analog_{split}.pickle").exists():
            print(f"no {split} file in {raw}")
            continue
        convert(raw / f"LA2A_analog_{split}.pickle", out / split)


if __name__ == "__main__":
    main()
