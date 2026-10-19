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
    ('.py', '#')
]

# If any of the paths contain the following substrings it is discarded for the check
IGNORE_PATHS = [
    '/obj/',
    '/Usings.cs'
]

FULL_NOTICE = """Copyright (c) 2026 leleneme

This Source Code Form is subject to the terms of the Mozilla Public
License, v. 2.0. If a copy of the MPL was not distributed with this
file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""

NOTICE_START = 'Copyright'

def fix_definitions(paths: list[str]):
    for p_str in paths:
        path = Path(p_str).absolute()
        content = path.read_text(encoding='utf-8') if path.exists() else ''
        if content == '': return

        
    pass

def check_all_files(extensions: list[tuple[str, str]], ignore_paths: list[str], notice_start: str, fix: bool = False):
    """Check for Copyright notices on all project files"""

    candidates: list[tuple[str, str]] = []
    for ext, comment in extensions:
        files = glob(f'**/*{ext}', recursive=True)
        # Add (file path, single-line comment) to list of candidates
        candidates.extend(map(lambda f: (f, comment), files))

    filtered = [(candidate, comment) for candidate, comment in candidates
                # if any of the candidates contain any ignore substring, discard it
                if not any([ignore in candidate for ignore in ignore_paths])]

    missing_files = []
    for path, comment in filtered:
        with open(path, 'r') as f:
            line = f.readline()
            if not line.startswith(f'{comment} {notice_start}'):
                # print(f'MISSING LICENSE NOTICE FOR: {path}')
                missing_files.append(path)

    if fix:
        fix_definitions(missing_files)


if __name__ == '__main__':
    import sys
    args = sys.argv[1:]
    fix = 'fix' in args
    check_all_files(EXTENSIONS, IGNORE_PATHS, NOTICE_START, fix)
