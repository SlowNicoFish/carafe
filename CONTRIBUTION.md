# Contributing

## Development

Install the project dependencies, configure a build, and run the test suite:

```bash
just configure
just test
```

Format C++ changes before committing:

```bash
just format
```

Check formatting without changing files:

```bash
just format-check
```

`just test` runs `just format-check` automatically.

The test recipe builds the configured build type first. For an explicit Release build:

```bash
just configure Release
just test Release
```

Keep changes documented in the `## [Unreleased]` section in `CHANGELOG.md`.
Use one of the Keep a Changelog subsections, such as `### Added`,
`### Changed`, `### Fixed`, or `### Removed`.

## Release flow

Before starting a release:

1. Ensure `gh` is installed and authenticated:

   ```bash
   gh auth status
   ```

2. Make sure `CHANGELOG.md` contains entries under
   `## [Unreleased]`.

### Bump the version

Bump the patch version automatically:

```bash
just bump
```

Or specify an exact semantic version:

```bash
just bump 0.3.0
```

The bump recipe updates:

- `CMakeLists.txt`
- `CHANGELOG.md`
- `res/io.marlonn.carafe.metainfo.xml`

It also promotes `Unreleased` entries to the new version. If `Unreleased`
contains no bullet points, it generates release notes from commits since the
most recent Git tag.

### Create the release

Run:

```bash
just release
```

The release recipe:

1. Reads the version from `CMakeLists.txt`.
2. Checks that the local and remote tags do not already contain that version.
3. Verifies GitHub CLI authentication.
4. Extracts the release notes from `CHANGELOG.md`.
5. Checks for a matching AppStream `<release>` entry.
6. Configures and tests the Release build.
7. Commits the release files if they are modified.
8. Pushes `main`.
9. Creates and pushes an annotated `vX.Y.Z` tag.
10. Creates the GitHub release using the changelog section.
