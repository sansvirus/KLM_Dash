#!/usr/bin/env python3
"""Publish files as a GitLab release of a (public) project: shared by KLM_Studio, KLM_Dash and
KLM_ESP_CAN_Gateway. Python standard library only.

    gitlab_release.py --project kl-motorsport/KLM_Studio-releases --tag v0.6.0 --package klmstudio \
        --title "KLM Studio v0.6.0" --notes "..." FILE...
    gitlab_release.py --project kl-motorsport/KLM_Dash-releases --package presets --version latest \
        --files-only presets/*          # files only, no release (the dash presets)

What it does, with the GitLab REST API v4 (GitLab CE):
  1. uploads every file to the project's generic package registry
       PUT /projects/:id/packages/generic/<package>/<version>/<file>
     (a public project serves them without sign-in: KLM Studio downloads from there);
  2. gives an empty project its first commit (README.md): a release tag needs a commit;
  3. creates the release (tag created on the default branch), or updates the one that exists:
     one release link per file, link_type "package", direct_asset_path "/<file>", so the file is also
     reachable at <project>/-/releases/<tag>/downloads/<file>. An existing link of the same name is
     replaced, so re-running a pipeline is harmless.

Environment: RELEASES_TOKEN (group or project access token, scope api, role Maintainer on the
target project), CI_API_V4_URL (set by GitLab CI; or --api).
"""
import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request


class Api:
    def __init__(self, base, token):
        self.base = base.rstrip("/")
        self.token = token

    def call(self, method, path, body=None, raw=None, ok404=False):
        data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
        req = urllib.request.Request(self.base + path, data=data, method=method)
        req.add_header("PRIVATE-TOKEN", self.token)
        if body is not None:
            req.add_header("Content-Type", "application/json")
        if raw is not None:
            req.add_header("Content-Type", "application/octet-stream")
        try:
            with urllib.request.urlopen(req, timeout=600) as r:
                text = r.read().decode() or "null"
                return json.loads(text) if text.strip() else None
        except urllib.error.HTTPError as e:
            if ok404 and e.code == 404:
                return None
            detail = e.read().decode(errors="replace")[:500]
            sys.exit(f"GitLab {method} {path}: HTTP {e.code} {detail}")


def q(s):
    return urllib.parse.quote(s, safe="")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--project", required=True, help="group/project of the PUBLIC release project")
    ap.add_argument("--package", required=True, help="generic package name (klmstudio, klm-dash, ...)")
    ap.add_argument("--tag", help="release tag vX.Y.Z (required unless --files-only)")
    ap.add_argument("--version", help="package version (default: the tag without its v)")
    ap.add_argument("--title")
    ap.add_argument("--notes", default="")
    ap.add_argument("--files-only", action="store_true", help="upload to the package registry, no release")
    ap.add_argument("--api", default=os.environ.get("CI_API_V4_URL", ""))
    ap.add_argument("files", nargs="+")
    a = ap.parse_args()

    token = os.environ.get("RELEASES_TOKEN", "")
    if not token:
        sys.exit("RELEASES_TOKEN absent: create a group access token (api, Maintainer) and add it as a "
                 "masked CI/CD variable of the kl-motorsport group")
    if not a.api:
        sys.exit("no API URL: --api https://gitlab.example.org/api/v4 (CI_API_V4_URL in GitLab CI)")
    if not a.files_only and not a.tag:
        sys.exit("--tag is required for a release")
    version = a.version or (a.tag[1:] if a.tag and a.tag[:1] in "vV" else a.tag)
    if not re.fullmatch(r"[0-9A-Za-z._-]+", version or ""):
        sys.exit(f"invalid package version {version!r}")
    for f in a.files:
        if not os.path.isfile(f):
            sys.exit(f"missing file {f}")

    api = Api(a.api, token)
    pid = q(a.project)
    project = api.call("GET", f"/projects/{pid}")
    if project.get("visibility") != "public":
        print(f"WARNING: {a.project} is {project.get('visibility')}: KLM Studio cannot download from it "
              "without signing in. Make it public (Settings > General > Visibility).", file=sys.stderr)

    # 1. files -> generic package registry
    links = []
    for f in a.files:
        name = os.path.basename(f)
        path = f"/projects/{pid}/packages/generic/{q(a.package)}/{q(version)}/{q(name)}"
        with open(f, "rb") as fh:
            api.call("PUT", path, raw=fh.read())
        links.append({"name": name, "url": api.base + path, "direct_asset_path": "/" + name, "link_type": "package"})
        print(f"uploaded {name} -> {api.base}{path}")
    if a.files_only:
        return

    # 2. a tag needs a commit
    branch = project.get("default_branch") or "main"
    if not api.call("GET", f"/projects/{pid}/repository/branches?per_page=1"):
        api.call("POST", f"/projects/{pid}/repository/files/README.md", {
            "branch": branch, "commit_message": "Initial commit",
            "content": f"# {project.get('name', a.project)}\n\nFichiers publiés automatiquement par la CI "
                       "(KL Motorsport), lus par KLM Studio.\n"})
        print(f"initial commit on {branch}")

    # 3. release
    tag = q(a.tag)
    if api.call("GET", f"/projects/{pid}/releases/{tag}", ok404=True) is None:
        api.call("POST", f"/projects/{pid}/releases", {
            "tag_name": a.tag, "ref": branch, "name": a.title or a.tag, "description": a.notes,
            "assets": {"links": links}})
        print(f"release {a.tag} created in {a.project}")
    else:
        existing = api.call("GET", f"/projects/{pid}/releases/{tag}/assets/links?per_page=100") or []
        for link in links:
            for old in existing:
                if old.get("name") == link["name"]:
                    api.call("DELETE", f"/projects/{pid}/releases/{tag}/assets/links/{old['id']}")
            api.call("POST", f"/projects/{pid}/releases/{tag}/assets/links", link)
        print(f"release {a.tag} updated in {a.project}")


if __name__ == "__main__":
    main()
