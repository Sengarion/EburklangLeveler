#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Unpack the downloaded archives: each must hold exactly one plain file with the expected name and size.

Usage:  python3 -I tools/dataset/unpack.py data/raw
"""

import pathlib
import shutil
import sys
import zipfile

EXPECTED = {"LA2A_analog_test.pickle": 513_709_587, "LA2A_analog_train.pickle": 1_135_833_859}


def main():
    raw = pathlib.Path(sys.argv[1])
    for name, size in EXPECTED.items():
        dst = raw / name
        if dst.exists() and dst.stat().st_size == size:
            print(name, "already there")
            continue
        with zipfile.ZipFile(raw / (dst.stem + ".zip")) as z:
            infos = z.infolist()
            if [i.filename for i in infos] != [name] or infos[0].file_size != size:
                raise SystemExit(f"unexpected archive content: {[(i.filename, i.file_size) for i in infos]}")
            with z.open(infos[0]) as src, open(dst, "wb") as out:  # never extract by the archive's own path
                shutil.copyfileobj(src, out, 1 << 24)
        if dst.stat().st_size != size:
            raise SystemExit(f"{name}: wrong size after unpacking")
        print(name, size, "bytes, CRC checked")


if __name__ == "__main__":
    main()
