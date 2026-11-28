#!/usr/bin/env python3

import html
import re
import subprocess
import sys
from pathlib import Path


def git_log(revision: str) -> list[str]:
    try:
        return subprocess.run(
            ["git", "log", "--format=%s", revision],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.splitlines()
    except subprocess.CalledProcessError:
        return []


def main() -> int:
    version, today, last_tag = sys.argv[1:]
    changelog_path = Path("CHANGELOG.md")
    metainfo_path = Path("res/io.marlonn.carafe.metainfo.xml")
    text = changelog_path.read_text()

    match = re.search(r"^## \[Unreleased\]\s*$", text, re.MULTILINE)
    if not match:
        print("Error: CHANGELOG.md must contain an ## [Unreleased] section", file=sys.stderr)
        return 1

    body_start = match.end()
    next_heading = re.search(r"^## ", text[body_start:], re.MULTILINE)
    body_end = body_start + next_heading.start() if next_heading else len(text)
    unreleased = text[body_start:body_end].strip()
    meaningful_lines = [
        line
        for line in unreleased.splitlines()
        if line.startswith("- ")
        and line[2:].strip()
        and not re.match(r"(?i)^none\.?$", line[2:].strip())
    ]

    if meaningful_lines:
        release_body = unreleased
    else:
        revision = f"{last_tag}..HEAD" if last_tag else "HEAD"
        grouped = {
            "Added": [],
            "Changed": [],
            "Fixed": [],
            "Documentation": [],
            "Removed": [],
        }
        for subject in git_log(revision):
            stripped = re.sub(r"^[^:]+:\s*", "", subject).strip()
            if not stripped:
                continue
            prefix = subject.lower().split(":", 1)[0]
            if prefix.startswith("feat"):
                category = "Added"
            elif prefix.startswith("fix"):
                category = "Fixed"
            elif prefix.startswith("doc"):
                category = "Documentation"
            elif prefix.startswith(("remove", "revert")):
                category = "Removed"
            else:
                category = "Changed"
            grouped[category].append(f"- {stripped}")

        sections = []
        for category in ("Added", "Changed", "Fixed", "Documentation", "Removed"):
            if grouped[category]:
                sections.append(
                    f"### {category}\n\n" + "\n".join(grouped[category])
                )
        if not sections:
            sections.append(
                "### Changed\n\n- Internal maintenance and reliability improvements."
            )
        release_body = "\n\n".join(sections)

    text = text[:body_start] + "\n" + text[body_end:]
    release_heading = f"## [{version}] - {today}"
    insert_at = re.search(r"^## ", text[body_start:], re.MULTILINE)
    pos = body_start + insert_at.start() if insert_at else len(text)
    text = (
        text[:pos].rstrip()
        + f"\n\n{release_heading}\n\n{release_body}\n\n"
        + text[pos:].lstrip()
    )
    changelog_path.write_text(text)

    notes = []
    for line in release_body.splitlines():
        if line.startswith("- ") and line[2:].strip():
            note = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", line[2:].strip())
            note = re.sub(r"`([^`]+)`", r"\1", note)
            notes.append(html.escape(note))
    if not notes:
        print("Error: generated release notes are empty", file=sys.stderr)
        return 1

    xml = metainfo_path.read_text()
    desc = "    <description>\n" + "".join(
        f"      <p>{note}</p>\n" for note in notes
    ) + "    </description>"
    pattern = rf'(<release version="{re.escape(version)}"[^>]*>)\s*<description>.*?</description>'
    if re.search(pattern, xml, flags=re.DOTALL):
        print(f"Error: metainfo already contains version {version}", file=sys.stderr)
        return 1
    entry = (
        f'  <release version="{version}" date="{today}">\n'
        f"{desc}\n"
        "  </release>\n"
    )
    if "<releases>" not in xml:
        print("Error: metainfo.xml has no <releases> element", file=sys.stderr)
        return 1
    xml = xml.replace("<releases>", "<releases>\n" + entry, 1)
    metainfo_path.write_text(xml)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
