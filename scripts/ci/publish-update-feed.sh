#!/usr/bin/env bash
# =====================================================================
#  scripts/ci/publish-update-feed.sh — rewrite the update check's feed
#  SPDX-License-Identifier: GPL-3.0-only
#  Part of HobbyCAD (ayourk/hobbycad)
# =====================================================================
#
#  Usage: scripts/ci/publish-update-feed.sh [--dry-run]
#
#  Run from the repository's top, with GH_TOKEN and GITHUB_REPOSITORY set
#  (a workflow step has both). Reads where the feed lives from
#  cmake/HobbyCADUpdates.cmake, the one place that names it, rebuilds it
#  from the repository's release list (scripts/ci/update-feed.py) and
#  uploads it over the old one. The feed's release is created, as a
#  pre-release so it is never "latest", when it does not exist yet.
#
#  Called by .github/workflows/update-feed.yml when a release is published
#  and by nightly.yml after it replaces the nightly (a release the
#  workflow token creates starts no other workflow). Does nothing, and
#  says so, when the configured feed is not a release asset of this
#  repository: a feed hosted elsewhere is published by whoever hosts it.
#  --dry-run prints the feed instead of uploading it.

set -euo pipefail

repo=${GITHUB_REPOSITORY:?GITHUB_REPOSITORY must be set}
dry=0
[ "${1:-}" = "--dry-run" ] && dry=1

url=$(cmake -DFIELD=feed_url -P cmake/HobbyCADUpdates.cmake)
prefix="https://github.com/$repo/releases/download/"
case $url in
    "$prefix"*/*) ;;
    *)
        echo "::notice::The update feed is $url, not a release asset of $repo: not published here."
        exit 0
        ;;
esac
rest=${url#"$prefix"}
tag=${rest%%/*}
file=${rest#*/}

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
gh api "repos/$repo/releases?per_page=100" > "$work/all.json"
python3 scripts/ci/update-feed.py "$work/all.json" "$tag" > "$work/$file"
python3 -m json.tool "$work/$file" > /dev/null

if [ "$dry" = 1 ]; then
    cat "$work/$file"
    exit 0
fi

if ! gh release view "$tag" -R "$repo" > /dev/null 2>&1; then
    gh release create "$tag" -R "$repo" --prerelease --latest=false \
        --title "Update feed" \
        --notes "The release list HobbyCAD's update check reads ($file). Rewritten by CI after each release and nightly; not a release itself."
fi
gh release upload "$tag" "$work/$file" --clobber -R "$repo"
echo "update feed: $url ($(python3 -c 'import json,sys; print(len(json.load(open(sys.argv[1]))))' "$work/$file") entries)"
