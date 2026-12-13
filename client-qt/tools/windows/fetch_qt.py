#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

"""Qt's prebuilt archives from download.qt.io, pinned by SHA-256 in qt.lock.

    fetch_qt.py install <qt.lock> <prefix>   download, check and extract every archive
    fetch_qt.py lock <qt.lock>               write qt.lock again from Qt's package lists

The lock lists one archive per line: its SHA-256 and its path under the repository. Archives go
to <prefix>/6.12.1/msvc2022_64 or <prefix>/6.12.1/gcc_64, as Qt's installer lays them out.
Extracting needs bsdtar, which keeps Qt's chains of library symlinks.
"""

import hashlib
import subprocess
import sys
import tempfile
import urllib.request
import xml.etree.ElementTree as ElementTree
from pathlib import Path

REPOSITORY = "https://download.qt.io/online/qtsdkrepository"
VERSION = "6121"
RELEASE = "6.12.1"

# The folder each platform's archives are extracted to.
DESTINATIONS = {"windows_x86": "msvc2022_64", "linux_x64": "gcc_64"}

# Folder of the build's Updates.xml, its packages, and the archives taken from them.
WANTED = [
    (
        f"windows_x86/desktop/qt6_{VERSION}/qt6_{VERSION}_msvc2022_64",
        {
            f"qt.qt6.{VERSION}.win64_msvc2022_64": ["qtbase-", "qtsvg-", "qtdeclarative-"],
            f"qt.qt6.{VERSION}.addons.qtimageformats.win64_msvc2022_64": ["qtimageformats-"],
            f"qt.qt6.{VERSION}.addons.qtmultimedia.win64_msvc2022_64": ["qtmultimedia-"],
            f"qt.qt6.{VERSION}.addons.qtshadertools.win64_msvc2022_64": ["qtshadertools-"],
        },
    ),
    (
        f"linux_x64/desktop/qt6_{VERSION}/qt6_{VERSION}",
        {
            f"qt.qt6.{VERSION}.linux_gcc_64": ["qtbase-", "qtdeclarative-", "icu-"],
            f"qt.qt6.{VERSION}.addons.qtshadertools.linux_gcc_64": ["qtshadertools-"],
        },
    ),
]


def download(path, sink):
    digest = hashlib.sha256()

    with urllib.request.urlopen(f"{REPOSITORY}/{path}") as response:
        while chunk := response.read(1 << 20):
            digest.update(chunk)
            sink(chunk)

    return digest.hexdigest()


def lock(lock_file):
    lines = []

    for folder, packages in WANTED:
        with urllib.request.urlopen(f"{REPOSITORY}/{folder}/Updates.xml") as response:
            root = ElementTree.fromstring(response.read())

        for update in root.findall("PackageUpdate"):
            name = update.findtext("Name")

            if name not in packages:
                continue

            archives = [archive.strip() for archive in (update.findtext("DownloadableArchives") or "").split(",")]

            for archive in archives:
                if not any(archive.startswith(prefix) and "debug-symbols" not in archive for prefix in packages[name]):
                    continue

                path = f"{folder}/{name}/{update.findtext('Version')}{archive}"
                lines.append(f"{download(path, lambda chunk: None)}  {path}")
                print(lines[-1], file=sys.stderr)

    Path(lock_file).write_text("\n".join(sorted(lines, key=lambda line: line.split()[1])) + "\n")


def install(lock_file, prefix):
    for line in Path(lock_file).read_text().splitlines():
        if not line.strip():
            continue

        expected, path = line.split()

        with tempfile.NamedTemporaryFile(suffix=".7z") as archive:
            actual = download(path, archive.write)
            archive.flush()

            if actual != expected:
                sys.exit(f"{path}: SHA-256 {actual}, expected {expected}")

            destination = Path(prefix) / RELEASE / DESTINATIONS[path.split("/")[0]]

            # ICU's archive holds the bare libraries.
            if "icu-" in Path(path).name:
                destination /= "lib"

            destination.mkdir(parents=True, exist_ok=True)
            subprocess.run(["bsdtar", "-xf", archive.name, "-C", str(destination)], check=True)


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "lock":
        lock(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == "install":
        install(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
