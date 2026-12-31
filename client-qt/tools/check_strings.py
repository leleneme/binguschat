#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 leleneme

"""Checks ui/strings: every ID the code uses exists, every text is used, and every language has the
same IDs and placeholders as English."""

import json
import re
import sys
from pathlib import Path

UI = Path(__file__).resolve().parent.parent / "ui"
USE = re.compile(r'\b(?:qsTrId|qtTrId|QT_TRID_NOOP)\(\s*"([^"]*)"')
OLD = re.compile(r'\b(?:qsTr|tr|QT_TR_NOOP|QT_TRANSLATE_NOOP)\(\s*"')
PLACEHOLDER = re.compile(r"%(?:\d+|n)")


def load(path):
    return {f"{group}.{key}": text for group, texts in json.loads(path.read_text()).items() for key, text in texts.items()}


def placeholders(text):
    return set(PLACEHOLDER.findall(text["other"] if isinstance(text, dict) else text))


def main():
    problems = []
    english = load(UI / "strings/en.json")
    used = set()

    for path in sorted([*UI.glob("qml/*.qml"), *UI.glob("design/*.qml"), *UI.glob("src/*.[ch]pp")]):
        for number, line in enumerate(path.read_text().splitlines(), 1):
            where = f"{path.relative_to(UI)}:{number}"

            for text_id in USE.findall(line):
                used.add(text_id)

                if text_id not in english:
                    problems.append(f"{where}: no text for {text_id}")

            if OLD.search(line):
                problems.append(f"{where}: text in the code; move it to strings/en.json")

    problems += [f"en.json: {text_id} is not used" for text_id in english if text_id not in used]

    for path in sorted((UI / "strings").glob("*.json")):
        texts = load(path)
        problems += [f"{path.name}: {text_id} is missing" for text_id in english if text_id not in texts]
        problems += [f"{path.name}: {text_id} is not in en.json" for text_id in texts if text_id not in english]
        problems += [f"{path.name}: {text_id} has other placeholders than en.json" for text_id in texts
                     if text_id in english and placeholders(texts[text_id]) != placeholders(english[text_id])]

    print("\n".join(problems) if problems else f"{len(english)} texts, all in order")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
