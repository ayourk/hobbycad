#!/usr/bin/env python3
# =====================================================================
#  scripts/ci/update-feed.py — the release feed the update check reads
#  SPDX-License-Identifier: GPL-3.0-only
#  Part of HobbyCAD (ayourk/hobbycad)
# =====================================================================
#
#  Usage: scripts/ci/update-feed.py RELEASES.json FEED_TAG > releases.json
#
#  RELEASES.json is GitHub's release list (gh api repos/<repo>/releases).
#  The output is the same schema cut down to what the update check reads
#  (src/libhobbycad/update_check.cpp): the newest release, the newest
#  pre-release and the nightly, each with its tag, title, page, target,
#  date and files. Drafts, the feed's own release (FEED_TAG), znightly-*
#  tags and anything that is not a v* version or "nightly" are left out.
#
#  The rules are the check's own, so the two never disagree about which
#  release is newest: v* tags order as Semantic Versioning (digits inside
#  a pre-release identifier as numbers), a v* tag with a suffix is a
#  pre-release, and so is one GitHub flags from 1.0 on; every 0.x release
#  is flagged by release.yml as a preview and still counts as a release.
#  A nightly's notes keep their first paragraph, which names its version
#  and commit; a release's notes are not needed and are dropped.
#
#  Python 3.8 (macOS 11's) is enough.

import json
import re
import sys

VERSION = re.compile(r"^v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)"
                     r"(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$")


def identifier_key(ident):
    """A pre-release identifier as a sortable tuple: digit runs as numbers."""
    return tuple((0, int(p)) if p.isdigit() else (1, p)
                 for p in re.findall(r"[0-9]+|[^0-9]+", ident))


def version_key(tag):
    m = VERSION.match(tag)
    if not m:
        return None
    major, minor, patch, pre = int(m.group(1)), int(m.group(2)), int(m.group(3)), m.group(4)
    # A release after its pre-releases; more identifiers after fewer.
    pre_key = (1,) if not pre else (0, tuple(identifier_key(i) for i in pre.split(".")))
    return (major, minor, patch, pre_key), major, pre


def slim(release, keep_body):
    body = release.get("body") or ""
    if keep_body:
        body = body.split("\n\n", 1)[0].strip()
    return {
        "tag_name": release["tag_name"],
        "name": release.get("name") or "",
        "body": body if keep_body else "",
        "html_url": release.get("html_url") or "",
        "target_commitish": release.get("target_commitish") or "",
        "draft": False,
        "prerelease": bool(release.get("prerelease")),
        "published_at": release.get("published_at") or release.get("created_at") or "",
        "assets": [{"name": a.get("name", ""),
                    "browser_download_url": a.get("browser_download_url", ""),
                    "size": a.get("size", 0)}
                   for a in release.get("assets") or [] if a.get("name")],
    }


def main(argv):
    if len(argv) != 3:
        sys.stderr.write("Usage: update-feed.py RELEASES.json FEED_TAG\n")
        return 2
    with open(argv[1], encoding="utf-8") as f:
        releases = json.load(f)
    feed_tag = argv[2]
    newest = {}   # "release" / "prerelease" -> (key, release)
    nightly = None
    for r in releases:
        tag = r.get("tag_name", "")
        if r.get("draft") or tag == feed_tag:
            continue
        if tag == "nightly":
            if nightly is None or (r.get("published_at") or "") > (nightly.get("published_at") or ""):
                nightly = r
            continue
        parsed = version_key(tag)
        if parsed is None:
            continue
        key, major, pre = parsed
        kind = "prerelease" if pre or (r.get("prerelease") and major >= 1) else "release"
        if kind not in newest or key > newest[kind][0]:
            newest[kind] = (key, r)
    out = [slim(newest[k][1], False) for k in ("release", "prerelease") if k in newest]
    if nightly is not None:
        out.append(slim(nightly, True))
    json.dump(out, sys.stdout, indent=1)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
