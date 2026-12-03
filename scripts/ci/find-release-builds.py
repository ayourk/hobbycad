#!/usr/bin/env python3
# scripts/ci/find-release-builds.py
#
# SPDX-License-Identifier: GPL-3.0-only
#
# For a release tag: find the builds CI already made of the tagged
# commit, so release.yml can publish them instead of building everything
# again (a release is then exactly the packages that were tried on main).
#
#   find-release-builds.py COMMIT [--repo OWNER/NAME] [--branch main] [--workflows-from FILE]
#
# The packaging workflows are the ones release.yml calls (its
# "uses: ./.github/workflows/<file>" lines), read from that file so the two
# lists cannot drift. For each, the newest SUCCESSFUL run on main (a push,
# or a manual dispatch) for the commit, with artifacts not expired (kept
# 30 days). Every one must be there, or nothing is promoted.
#
# A commit that changed only paths the packaging workflows ignore on push
# (docs/**, *.md, AUTHORS; their paths-ignore) has no push builds of its
# own; its packages are those of the nearest first-parent ancestor that has
# them, provided everything changed in between is such a path. LICENSE is
# ignored on push too but is NOT allowed here: the Windows installer shows
# it as its license page, so a release after a LICENSE change is rebuilt.
# A commit that has push runs of its own is never stepped past, even if
# some failed: its own builds are the ones that would have to be right.
#
# Output (GITHUB_OUTPUT when set, and a summary on stdout):
#   mode=promote  built=<sha>  runs=<run id> ...   when every build is there
#   mode=build    reason=<why>                      otherwise
# Exit status 0 either way; 2 on a usage or API error, since deciding
# wrongly to build is cheap and deciding wrongly to promote is not.
# Needs gh (GH_TOKEN with actions: read) and git history (fetch-depth 0).

import argparse
import fnmatch
import json
import os
import re
import subprocess
import sys

IGNORABLE = ["docs/*", "*.md", "AUTHORS"]   # paths-ignore minus LICENSE
MAX_STEPS = 50


def gh_api(path):
    r = subprocess.run(["gh", "api", path], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"find-release-builds: gh api {path}: {r.stderr.strip()}")
    return json.loads(r.stdout)


def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True, check=True).stdout


def ignorable(path):
    # fnmatch's * crosses '/', so docs/* covers docs/** and *.md any depth.
    return any(fnmatch.fnmatch(path, pat) for pat in IGNORABLE)


def builds_of(repo, branch, workflows, sha):
    """{workflow: run id} for the complete, unexpired push builds of sha;
    None for a workflow without one. Also whether sha has push runs at all."""
    found, any_runs = {}, False
    for wf in workflows:
        runs = gh_api(f"repos/{repo}/actions/workflows/{wf}/runs"
                      f"?head_sha={sha}&branch={branch}&per_page=50")["workflow_runs"]
        # A push to main, or a manual run on main: with the packaging
        # workflows disabled on push, dispatching them builds a commit too.
        runs = [r for r in runs if r["event"] in ("push", "workflow_dispatch")]
        any_runs = any_runs or bool(runs)
        ok = [r for r in runs if r["conclusion"] == "success"]
        run = max(ok, key=lambda r: r["run_number"]) if ok else None
        if run:
            arts = gh_api(f"repos/{repo}/actions/runs/{run['id']}/artifacts?per_page=100")["artifacts"]
            if not arts or any(a["expired"] for a in arts):
                run = None
        found[wf] = run["id"] if run else None
    return found, any_runs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("commit")
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", ""))
    ap.add_argument("--branch", default="main")
    ap.add_argument("--workflows-from", default=".github/workflows/release.yml")
    a = ap.parse_args()
    if not a.repo:
        sys.exit("find-release-builds: no --repo and no GITHUB_REPOSITORY")
    workflows = re.findall(r"uses:\s*\./\.github/workflows/([\w.-]+\.ya?ml)",
                           open(a.workflows_from).read())
    if not workflows:
        sys.exit(f"find-release-builds: no packaging workflows called in {a.workflows_from}")

    tip = git("rev-parse", a.commit + "^{commit}").strip()
    result = {"mode": "build", "reason": ""}
    for cand in git("rev-list", "--first-parent", f"--max-count={MAX_STEPS}", tip).split():
        if cand != tip:
            changed = [p for p in git("diff", "--name-only", cand, tip).splitlines() if p]
            blocking = [p for p in changed if not ignorable(p)]
            if blocking:
                result["reason"] = (f"{tip[:12]} has no CI builds of its own, and {cand[:12]} is not a "
                                    f"stand-in: {blocking[0]} changed in between")
                break
        found, any_runs = builds_of(a.repo, a.branch, workflows, cand)
        missing = [wf for wf, rid in found.items() if rid is None]
        if not missing:
            result = {"mode": "promote", "built": cand,
                      "runs": " ".join(str(found[wf]) for wf in workflows),
                      "reason": "" if cand == tip else
                      f"{tip[:12]} changed only {', '.join(IGNORABLE)} since {cand[:12]}"}
            break
        if any_runs:
            result["reason"] = (f"{cand[:12]} has no complete, unexpired CI builds of: "
                                + ", ".join(missing))
            break
    else:
        result["reason"] = f"no CI builds within {MAX_STEPS} first-parent commits of {tip[:12]}"

    print(json.dumps(result, indent=1))
    out = os.environ.get("GITHUB_OUTPUT")
    if out:
        with open(out, "a") as f:
            for k, v in result.items():
                f.write(f"{k}={v}\n")


if __name__ == "__main__":
    main()
