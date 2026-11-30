# Copyright (c) 2026 leleneme
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at https://mozilla.org/MPL/2.0/.

from glob import glob
from pathlib import Path

# File extension and their single-line comment syntax
EXTENSIONS = [
    ('.cs', '//'),
    ('.cpp', '//'),
    ('.hpp', '//'),
    ('.py', '#')
]

# If any of the paths contain the following substrings it is discarded for the check
IGNORE_PATHS = [
    '/obj/',
    '/Migrations/',
    '/build/',
    '/Usings.cs'
]

FULL_NOTICE = """Copyright (c) 2026 leleneme

This Source Code Form is subject to the terms of the Mozilla Public
License, v. 2.0. If a copy of the MPL was not distributed with this
file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""

NOTICE_START = FULL_NOTICE.split(' ')[0]

def fix_definitions(missing_files: list[tuple[str, str]]):
    for path, comment in missing_files:
        file = Path(path)

        content = file.read_text(encoding='utf-8')
        newline = '\r\n' if '\r\n' in content else '\n'
        notice = newline.join(
            f'{comment} {line}' if line else comment
            for line in FULL_NOTICE.strip().splitlines()
        )

        updated = notice + newline * 2 + content
        file.write_text(updated)
        print(f'FIXED: {path}')

def check_all_files(
    extensions: list[tuple[str, str]],
    ignore_paths: list[str],
    fix: bool = False
):
    """Check for copyright notices on all project files."""
    candidates: list[tuple[str, str]] = []

    for ext, comment in extensions:
        files = glob(f'**/*{ext}', recursive=True)
        candidates.extend((f, comment) for f in files)

    filtered = [
        (path, comment)
        for path, comment in candidates
        if not any(
            ignore in '/' + path.replace('\\', '/')
            for ignore in ignore_paths
        )
    ]

    missing_files: list[tuple[str, str]] = []

    for path, comment in filtered:
        with open(path, 'r', encoding='utf-8-sig') as f:
            line = f.readline()

        if not line.startswith(f'{comment} {NOTICE_START}'):
            missing_files.append((path, comment))
            print(f'MISSING LICENSE NOTICE: {path}')

    if fix:
        fix_definitions(missing_files)

    print(f'\nChecked {len(filtered)} files.')
    print(f'Missing notices: {len(missing_files)}')


if __name__ == '__main__':
    import sys
    args = sys.argv[1:]
    fix = 'fix' in args
    check_all_files(EXTENSIONS, IGNORE_PATHS, fix)
