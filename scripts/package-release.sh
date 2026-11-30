#!/usr/bin/env bash
#
# Add backup assets to an already built release directory:
#   - full source tarball at the released commit
#   - git bundle with all branches and tags
#   - BUILD-INFO.txt with commit, version, date and toolchain
#   - regenerated SHA256SUMS for everything in build/dist
#
# Usage:
#   scripts/package-release.sh [REF]
#
# REF defaults to HEAD. A tag is ideal, because the bundle then records the
# exact released history.
#
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"

ref="${1:-HEAD}"
version="$(cat VERSION)"
dist="build/dist"

if ! git rev-parse -q --verify "$ref^{commit}" >/dev/null; then
    echo "error: '$ref' is not a git ref" >&2
    exit 1
fi
commit="$(git rev-parse "$ref^{commit}")"

mkdir -p "$dist"

echo "==> source tarball"
git archive --format=tar.gz \
    --prefix="tinkeros-$version/" \
    -o "$dist/tinkeros-$version-source.tar.gz" "$commit"

echo "==> git bundle"
rm -f "$dist/tinkeros-$version.bundle"
git bundle create "$dist/tinkeros-$version.bundle" --branches --tags HEAD
git bundle verify "$dist/tinkeros-$version.bundle" >/dev/null

echo "==> build info"
{
    echo "TinkerOS $version"
    echo "commit: $commit"
    echo "ref: $ref"
    echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "gcc: $(gcc --version 2>/dev/null | head -1)"
    echo "ld: $(ld --version 2>/dev/null | head -1)"
} > "$dist/BUILD-INFO.txt"

echo "==> checksums"
(
    cd "$dist"
    find . -maxdepth 1 -type f ! -name SHA256SUMS -printf '%f\n' \
        | LC_ALL=C sort \
        | xargs -r sha256sum > SHA256SUMS
)

echo "==> release assets"
ls -lh "$dist"
