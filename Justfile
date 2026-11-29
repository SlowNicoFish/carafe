set shell := ['bash', '-eu', '-o', 'pipefail', '-c']

# Configure
configure type="Debug":
    cmake -S . -B build/{{ type }} -DCMAKE_BUILD_TYPE={{ type }} -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++

# Build
build type="Debug":
    cmake --build build/{{ type }} --parallel

# Test
test type="Debug":
    just format-check
    just build {{ type }}
    ctest --test-dir build/{{ type }} --output-on-failure

# Format C++ files changed in the working tree or staging area
format:
    #!/usr/bin/env bash
    set -euo pipefail

    mapfile -t FILES < <({ git diff --name-only HEAD -- '*.cpp' '*.h' '*.hpp' '*.c'; git ls-files --others --exclude-standard -- '*.cpp' '*.h' '*.hpp' '*.c'; } | sort -u)
    if [ "${#FILES[@]}" -eq 0 ]; then
        echo "No changed C++ files to format."
        exit 0
    fi
    clang-format -i "${FILES[@]}"
    echo "Formatted ${#FILES[@]} C++ file(s)."
    echo "Review and stage the changes with 'git add'."

# Check C++ formatting before committing
format-check:
    #!/usr/bin/env bash
    set -euo pipefail

    mapfile -t FILES < <({ git diff --name-only HEAD -- '*.cpp' '*.h' '*.hpp' '*.c'; git ls-files --others --exclude-standard -- '*.cpp' '*.h' '*.hpp' '*.c'; } | sort -u)
    if [ "${#FILES[@]}" -eq 0 ]; then
        echo "No changed C++ files to format."
        exit 0
    fi
    clang-format --dry-run --Werror "${FILES[@]}"
    echo "C++ formatting check passed."

# Run
run type="Debug":
    #!/usr/bin/env bash
    set -euo pipefail

    if [ ! -x "./build/{{ type }}/bin/carafe" ] || find CMakeLists.txt src res -type f -newer "./build/{{ type }}/bin/carafe" | grep -q .; then
        just build {{ type }}
    fi

    ./build/{{ type }}/bin/carafe

# Install
install type="Debug":
    cmake --install build/{{ type }}

# Uninstall
uninstall type="Debug":
    cmake --build build/{{ type }} --target uninstall

# Clean
clean:
    rm -rf build/Debug build/Release

# Bump version: updates CMakeLists.txt, CHANGELOG.md, and metainfo
# Usage: just bump 0.3.13, or just bump to increment the patch version
bump version="":
    #!/usr/bin/env bash
    set -euo pipefail

    REQUESTED="{{ version }}"
    TODAY=$(date +%Y-%m-%d)
    METAINFO="res/io.marlonn.carafe.metainfo.xml"
    OLD=$(grep -m1 'project(carafe VERSION' CMakeLists.txt | sed 's/.*VERSION \([0-9.]*\).*/\1/')

    if [ -z "${REQUESTED}" ]; then
        IFS=. read -r MAJOR MINOR PATCH <<< "${OLD}"
        NEW="${MAJOR}.${MINOR}.$((PATCH + 1))"
    else
        NEW="${REQUESTED}"
    fi

    if ! [[ "${NEW}" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
        echo "Error: version must be in X.Y.Z format (got '${NEW}')" >&2
        exit 1
    fi

    if [ "${OLD}" = "${NEW}" ]; then
        echo "Error: new version (${NEW}) is the same as current version" >&2
        exit 1
    fi
    if [ -z "$(git tag --sort=-v:refname | head -n1)" ]; then
        LAST_TAG=""
    else
        LAST_TAG=$(git describe --tags --abbrev=0 2>/dev/null || true)
    fi
    if [ -e "${METAINFO}" ] && grep -q "version=\"${NEW}\"" "${METAINFO}"; then
        echo "Error: metainfo already contains version ${NEW}" >&2
        exit 1
    fi

    echo "Bumping ${OLD} -> ${NEW}"

    CMAKE_BACKUP=$(mktemp)
    CHANGELOG_BACKUP=$(mktemp)
    METAINFO_BACKUP=$(mktemp)
    cp CMakeLists.txt "${CMAKE_BACKUP}"
    cp CHANGELOG.md "${CHANGELOG_BACKUP}"
    cp "${METAINFO}" "${METAINFO_BACKUP}"
    trap 'cp "${CMAKE_BACKUP}" CMakeLists.txt; cp "${CHANGELOG_BACKUP}" CHANGELOG.md; cp "${METAINFO_BACKUP}" "${METAINFO}"; rm -f "${CMAKE_BACKUP}" "${CHANGELOG_BACKUP}" "${METAINFO_BACKUP}"' EXIT

    sed -i "s/project(carafe VERSION ${OLD}/project(carafe VERSION ${NEW}/" CMakeLists.txt
    echo "  ✓ CMakeLists.txt"

    python3 scripts/bump.py "${NEW}" "${TODAY}" "${LAST_TAG}"
    trap - EXIT
    rm -f "${CMAKE_BACKUP}" "${CHANGELOG_BACKUP}" "${METAINFO_BACKUP}"
    echo "  ✓ CHANGELOG.md"
    echo "  ✓ metainfo.xml"

    echo ""
    echo "Review the generated files, then run:"
    echo "  just test"
    echo "  just release"

# Create a GitHub release from the current version and changelog
release:
    #!/usr/bin/env bash
    set -euo pipefail

    METAINFO="res/io.marlonn.carafe.metainfo.xml"

    VERSION=$(grep -m1 'project(carafe VERSION' CMakeLists.txt | sed 's/.*VERSION \([0-9.]*\).*/\1/')
    TAG="v${VERSION}"

    echo "Releasing ${TAG}..."

    if git tag --list | grep -qx "${TAG}"; then
        echo "Error: tag ${TAG} already exists" >&2
        exit 1
    fi
    if git ls-remote --exit-code --tags origin "${TAG}" >/dev/null 2>&1; then
        echo "Error: remote tag ${TAG} already exists" >&2
        exit 1
    fi
    if ! command -v gh >/dev/null 2>&1; then
        echo "Error: gh is required to create the GitHub release" >&2
        exit 1
    fi
    if ! gh auth status >/dev/null 2>&1; then
        echo "Error: gh is not authenticated" >&2
        exit 1
    fi

    NOTES=$(python3 scripts/release_notes.py "${VERSION}")
    if [ -z "${NOTES}" ]; then
        echo "Error: no changelog entry found for ${VERSION}" >&2
        exit 1
    fi

    if ! grep -q "version=\"${VERSION}\"" "${METAINFO}"; then
        echo "Error: metainfo.xml has no release entry for ${VERSION}; run 'just bump ${VERSION}'" >&2
        exit 1
    fi
    if grep -q "TODO: fill" "${METAINFO}"; then
        echo "Error: metainfo.xml still contains TODO release notes" >&2
        exit 1
    fi

    echo "Running tests..."
    just configure Release
    just test Release

    if ! git diff --quiet -- CHANGELOG.md CMakeLists.txt "${METAINFO}" ||
       ! git diff --cached --quiet -- CHANGELOG.md CMakeLists.txt "${METAINFO}"; then
        git add CHANGELOG.md CMakeLists.txt "${METAINFO}"
        git diff --cached --quiet && {
            echo "Error: release files staged no changes" >&2
            exit 1
        }
        git commit --only \
            -m "chore: release ${TAG}" \
            -m "Co-authored-by: Copilot <223556219+Copilot@users.noreply.github.com>" \
            -- CHANGELOG.md CMakeLists.txt "${METAINFO}"
    fi

    git push
    git tag -a "${TAG}" -m "Release ${TAG}"
    git push origin "${TAG}"

    gh release create "${TAG}" \
        --title "${TAG}" \
        --notes "${NOTES}"

    REMOTE_URL=$(git remote get-url origin)
    REMOTE_URL=${REMOTE_URL%.git}
    if [[ "${REMOTE_URL}" == git@github.com:* ]]; then
        REPO_SLUG=${REMOTE_URL#git@github.com:}
    else
        REPO_SLUG=$(sed -E 's#^https?://[^/]+/([^/]+/[^/]+)/?$#\1#' <<< "${REMOTE_URL}")
    fi
    echo "Done! https://github.com/${REPO_SLUG}/releases/tag/${TAG}"
