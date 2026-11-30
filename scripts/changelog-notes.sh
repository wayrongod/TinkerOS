#!/usr/bin/env bash
#
# Print the changelog section for one version, without the heading itself.
# Used as release notes by scripts/release.sh and by GitHub Actions.
#
#   scripts/changelog-notes.sh 0.3.0
#
set -euo pipefail

version="${1:?usage: $0 VERSION (for example 0.3.0)}"
root="$(cd "$(dirname "$0")/.." && pwd)"

awk -v want="$version" '
    BEGIN { inside = 0 }
    /^## \[/ {
        if (inside) exit
        if (index($0, "## [" want "]") == 1) { inside = 1; next }
    }
    inside { print }
' "$root/CHANGELOG.md" \
    | sed -e '/./,$!d' \
    | tac \
    | sed -e '/./,$!d' \
    | tac
