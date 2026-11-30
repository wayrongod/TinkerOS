#!/usr/bin/env bash
#
# Build and publish one TinkerOS release.
#
#   scripts/release.sh 0.4.0
#
# The script:
#   1. validates the version and the matching CHANGELOG section;
#   2. writes VERSION, rebuilds everything from scratch and runs `make dist`;
#   3. commits the working tree, tags vX.Y.Z and pushes to origin;
#   4. creates a GitHub release with the image, kernel, loader and checksums.
#
# Run it from a clean checkout of the default branch. `gh` must be logged in.
#
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

version="${1:-$(cat VERSION)}"
tag="v$version"

if ! [[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "error: version must look like 0.4.0, got '$version'" >&2
    exit 1
fi

if [[ ! -f CHANGELOG.md ]] || ! grep -q "^## \[$version\]" CHANGELOG.md; then
    echo "error: CHANGELOG.md has no '## [$version]' section" >&2
    echo "       add release notes before publishing" >&2
    exit 1
fi

if git rev-parse -q --verify "refs/tags/$tag" >/dev/null; then
    echo "error: tag $tag already exists" >&2
    exit 1
fi

if ! command -v gh >/dev/null 2>&1; then
    echo "error: GitHub CLI (gh) is required" >&2
    exit 1
fi

branch="$(git rev-parse --abbrev-ref HEAD)"
if [[ "$branch" == "HEAD" ]]; then
    echo "error: detached HEAD, checkout a branch first" >&2
    exit 1
fi

echo "==> TinkerOS $version ($tag) on branch $branch"

echo "$version" > VERSION

echo "==> clean build"
make clean
make -j"$(nproc)"

echo "==> release artifacts"
make dist

echo "==> commit and tag"
git add -A
if git diff --cached --quiet; then
    echo "    nothing to commit, tagging the current tree"
else
    git commit -m "TinkerOS $version"
fi
git tag -a "$tag" -m "TinkerOS $version"

echo "==> backup assets"
scripts/package-release.sh "$tag"

echo "==> push"
git push origin "$branch"
git push origin "$tag"

echo "==> GitHub release"
notes="$(mktemp)"
scripts/changelog-notes.sh "$version" > "$notes"
if gh release view "$tag" >/dev/null 2>&1; then
    # The tag push may already have triggered CI; keep the release in sync.
    gh release upload "$tag" build/dist/* --clobber
else
    gh release create "$tag" build/dist/* \
        --title "TinkerOS $version" \
        --notes-file "$notes"
fi
rm -f "$notes"

echo
echo "done: $(gh release view "$tag" --json url --jq .url)"
