#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

"""A zip of a folder, the folder itself at the top, that depends only on the files' contents: sorted
entries, one fixed time (SOURCE_DATE_EPOCH) and fixed permissions.

    make_zip.py <folder> <output.zip> [pattern...]   only files matching a pattern, if any
"""

import os
import sys
import time
import zipfile
from fnmatch import fnmatch
from pathlib import Path


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)

    folder = Path(sys.argv[1])
    patterns = sys.argv[3:]
    stamp = time.gmtime(max(int(os.environ.get("SOURCE_DATE_EPOCH", "315532800")), 315532800))[:6]

    files = sorted(
        path for path in folder.rglob("*")
        if path.is_file() and (not patterns or any(fnmatch(path.name, pattern) for pattern in patterns))
    )

    with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in files:
            entry = zipfile.ZipInfo(path.relative_to(folder.parent).as_posix(), stamp)
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.external_attr = 0o644 << 16
            archive.writestr(entry, path.read_bytes(), compresslevel=9)


if __name__ == "__main__":
    main()
