#!/usr/bin/env python3
"""Smoke tests for the release helper scripts.

Run with: python3 scripts/test_release_scripts.py
"""

import subprocess
import sys
import tempfile
import textwrap
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parent.parent


def run(script: str, *args: str, cwd: Path, expected_returncode: int = 0) -> str:
    result = subprocess.run(
        [sys.executable, str(REPO_ROOT / "scripts" / script), *args],
        cwd=cwd,
        capture_output=True,
        text=True,
    )
    assert result.returncode == expected_returncode, (
        f"{script} returned {result.returncode}; stdout={result.stdout!r}, stderr={result.stderr!r}"
    )
    return result.stdout


def fixture(tmp: Path) -> None:
    (tmp / "CHANGELOG.md").write_text(
        textwrap.dedent(
            """\
            # Changelog

            ## [Unreleased]

            ### Added

            - A <new> & shiny feature

            ## [0.2.1] - 2026-01-01

            ### Fixed

            - Older fix
            """
        ),
        encoding="utf-8",
    )
    (tmp / "res").mkdir()
    (tmp / "res" / "io.marlonn.carafe.metainfo.xml").write_text(
        textwrap.dedent(
            """\
            <?xml version="1.0" encoding="UTF-8"?>
            <component type="desktop-application">
              <releases>
              </releases>
            </component>
            """
        ),
        encoding="utf-8",
    )


def test_bump_from_unreleased() -> None:
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        fixture(tmp)
        run("bump.py", "0.3.0", "2026-05-01", "v0.2.1", cwd=tmp)

        changelog = (tmp / "CHANGELOG.md").read_text(encoding="utf-8")
        assert "## [Unreleased]" in changelog
        assert "## [0.3.0] - 2026-05-01" in changelog
        assert "A <new> & shiny feature" in changelog

        metainfo = (tmp / "res" / "io.marlonn.carafe.metainfo.xml").read_text(encoding="utf-8")
        assert 'version="0.3.0"' in metainfo
        assert 'date="2026-05-01"' in metainfo
        # Notes must be XML-escaped for AppStream.
        assert "A &lt;new&gt; &amp; shiny feature" in metainfo
        assert "<p>A <new> & shiny feature</p>" not in metainfo

        notes = run("release_notes.py", "0.3.0", cwd=tmp)
        assert notes.strip() == "- A <new> & shiny feature"


def test_bump_is_atomic_on_missing_unreleased() -> None:
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        fixture(tmp)
        changelog_path = tmp / "CHANGELOG.md"
        metainfo_path = tmp / "res" / "io.marlonn.carafe.metainfo.xml"
        original_changelog = changelog_path.read_bytes()
        original_metainfo = metainfo_path.read_bytes()

        changelog_path.write_text("# Changelog\n\nNo unreleased section\n", encoding="utf-8")
        run("bump.py", "0.3.0", "2026-05-01", "v0.2.1", cwd=tmp, expected_returncode=1)
        assert changelog_path.read_bytes() == b"# Changelog\n\nNo unreleased section\n"
        assert metainfo_path.read_bytes() == original_metainfo

        changelog_path.write_bytes(original_changelog)
        # Even a self-closing duplicate release must be rejected without touching the files.
        metainfo_path.write_text(
            metainfo_path.read_text(encoding="utf-8").replace(
                "<releases>",
                '<releases>\n    <release version="0.3.0" date="2026-01-01"/>',
            ),
            encoding="utf-8",
        )
        after_rejection = metainfo_path.read_bytes()
        run("bump.py", "0.3.0", "2026-05-01", "v0.2.1", cwd=tmp, expected_returncode=1)
        assert changelog_path.read_bytes() == original_changelog
        assert metainfo_path.read_bytes() == after_rejection


def test_argument_validation() -> None:
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        run("bump.py", "0.3.0", cwd=tmp, expected_returncode=1)
        run("release_notes.py", cwd=tmp, expected_returncode=1)


def main() -> int:
    tests = [
        test_bump_from_unreleased,
        test_bump_is_atomic_on_missing_unreleased,
        test_argument_validation,
    ]
    for test in tests:
        print(f"Running {test.__name__}...", flush=True)
        test()
    print(f"{len(tests)} script test(s) passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
