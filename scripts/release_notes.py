#!/usr/bin/env python3

import re
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 2:
        print("Usage: release_notes.py VERSION", file=sys.stderr)
        return 1

    version = sys.argv[1]
    text = Path("CHANGELOG.md").read_text(encoding="utf-8")
    match = re.search(
        rf"^## \[{re.escape(version)}\][^\n]*\n",
        text,
        re.MULTILINE,
    )
    if not match:
        print(f"Error: CHANGELOG.md has no [{version}] section", file=sys.stderr)
        return 1

    start = match.end()
    next_heading = re.search(r"^## ", text[start:], re.MULTILINE)
    body = text[start:start + next_heading.start()] if next_heading else text[start:]
    lines = [
        line.strip()
        for line in body.splitlines()
        if line.strip().startswith("- ") and line.strip()[2:].strip()
    ]
    if not lines:
        print(f"Error: [{version}] has no release notes", file=sys.stderr)
        return 1
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
