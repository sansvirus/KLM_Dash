#!/usr/bin/env python3
"""Runs gitlab_release.py against a small in-process imitation of the GitLab REST API v4 endpoints it
uses, and checks what ends up in the "server". python3 ci/test_gitlab_release.py"""
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
TOKEN = "glpat-test"


class State:
    def __init__(self):
        self.project = {"id": 7, "name": "KLM_Studio-releases", "visibility": "public", "default_branch": "main"}
        self.branches = []
        self.packages = {}  # path -> bytes
        self.releases = {}  # tag -> {"tag_name", "ref", "name", "description", "links": [...]}
        self.next_link = 1
        self.calls = []


S = State()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def reply(self, code, obj=None):
        body = json.dumps(obj).encode() if obj is not None else b""
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def handle_any(self, method):
        S.calls.append((method, self.path))
        if self.headers.get("PRIVATE-TOKEN") != TOKEN:
            return self.reply(401, {"message": "401 Unauthorized"})
        n = int(self.headers.get("Content-Length") or 0)
        raw = self.rfile.read(n) if n else b""
        path = urllib.parse.unquote(urllib.parse.urlsplit(self.path).path)
        if not path.startswith("/api/v4/projects/kl-motorsport/KLM_Studio-releases"):
            return self.reply(404, {"message": "404 Project Not Found"})
        rest = path[len("/api/v4/projects/kl-motorsport/KLM_Studio-releases"):]
        if method == "GET" and rest == "":
            return self.reply(200, S.project)
        m = re.fullmatch(r"/packages/generic/([^/]+)/([^/]+)/([^/]+)", rest)
        if method == "PUT" and m:
            S.packages[rest] = raw
            return self.reply(201, {"message": "201 Created"})
        if method == "GET" and rest == "/repository/branches":
            return self.reply(200, S.branches)
        if method == "POST" and rest == "/repository/files/README.md":
            body = json.loads(raw)
            S.branches.append({"name": body["branch"]})
            return self.reply(201, {"file_path": "README.md", "branch": body["branch"]})
        if method == "POST" and rest == "/releases":
            body = json.loads(raw)
            if not S.branches:
                return self.reply(422, {"message": "Ref is not specified or not found"})
            links = []
            for l in body.get("assets", {}).get("links", []):
                links.append(dict(l, id=S.next_link))
                S.next_link += 1
            S.releases[body["tag_name"]] = dict(body, links=links)
            return self.reply(201, S.releases[body["tag_name"]])
        m = re.fullmatch(r"/releases/([^/]+)", rest)
        if method == "GET" and m:
            r = S.releases.get(m.group(1))
            return self.reply(200, r) if r else self.reply(404, {"message": "404 Not Found"})
        m = re.fullmatch(r"/releases/([^/]+)/assets/links(?:/(\d+))?", rest)
        if m and m.group(1) in S.releases:
            rel = S.releases[m.group(1)]
            if method == "GET":
                return self.reply(200, rel["links"])
            if method == "POST":
                l = dict(json.loads(raw), id=S.next_link)
                S.next_link += 1
                if any(x["name"] == l["name"] for x in rel["links"]):
                    return self.reply(400, {"message": "name has already been taken"})
                rel["links"].append(l)
                return self.reply(201, l)
            if method == "DELETE":
                rel["links"] = [x for x in rel["links"] if x["id"] != int(m.group(2))]
                return self.reply(200, {})
        return self.reply(404, {"message": f"unhandled {method} {rest}"})

    def do_GET(self):
        self.handle_any("GET")

    def do_PUT(self):
        self.handle_any("PUT")

    def do_POST(self):
        self.handle_any("POST")

    def do_DELETE(self):
        self.handle_any("DELETE")


def run(api, *args, token=TOKEN):
    env = dict(os.environ, RELEASES_TOKEN=token)
    return subprocess.run([sys.executable, os.path.join(HERE, "gitlab_release.py"), "--api", api, *args],
                          env=env, capture_output=True, text=True)


def main():
    srv = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    api = f"http://127.0.0.1:{srv.server_port}/api/v4"
    with tempfile.TemporaryDirectory() as d:
        exe, sums = os.path.join(d, "KLMStudio-Setup-0.6.0.exe"), os.path.join(d, "SHA256SUMS.txt")
        open(exe, "wb").write(b"MZ" + bytes(1000))
        open(sums, "w").write("ab" * 32 + "  KLMStudio-Setup-0.6.0.exe\n")
        args = ["--project", "kl-motorsport/KLM_Studio-releases", "--tag", "v0.6.0", "--package", "klmstudio",
                "--title", "KLM Studio v0.6.0", exe, sums]

        # 1st run on an empty project: initial commit, packages, release with both links
        r = run(api, *args)
        assert r.returncode == 0, r.stdout + r.stderr
        assert S.branches == [{"name": "main"}], S.branches
        assert S.packages["/packages/generic/klmstudio/0.6.0/KLMStudio-Setup-0.6.0.exe"] == b"MZ" + bytes(1000)
        rel = S.releases["v0.6.0"]
        assert rel["ref"] == "main" and rel["name"] == "KLM Studio v0.6.0"
        assert [l["name"] for l in rel["links"]] == ["KLMStudio-Setup-0.6.0.exe", "SHA256SUMS.txt"]
        assert rel["links"][0]["url"].endswith("/projects/kl-motorsport%2FKLM_Studio-releases/packages/generic/"
                                               "klmstudio/0.6.0/KLMStudio-Setup-0.6.0.exe"), rel["links"][0]["url"]
        assert rel["links"][0]["direct_asset_path"] == "/KLMStudio-Setup-0.6.0.exe"

        # 2nd run (pipeline retried, or the RPM job adds its files): links replaced, never duplicated
        rpm = os.path.join(d, "klmstudio-0.6.0-1.x86_64.rpm")
        open(rpm, "wb").write(b"\xed\xab\xee\xdb")
        r = run(api, *args, rpm)
        assert r.returncode == 0, r.stdout + r.stderr
        names = [l["name"] for l in S.releases["v0.6.0"]["links"]]
        assert sorted(names) == sorted(["KLMStudio-Setup-0.6.0.exe", "SHA256SUMS.txt", "klmstudio-0.6.0-1.x86_64.rpm"]), names
        assert len(S.branches) == 1  # no second initial commit

        # files only (dash presets), no release
        before = dict(S.releases)
        r = run(api, "--project", "kl-motorsport/KLM_Studio-releases", "--package", "presets",
                "--version", "latest", "--files-only", sums)
        assert r.returncode == 0, r.stdout + r.stderr
        assert "/packages/generic/presets/latest/SHA256SUMS.txt" in S.packages and S.releases == before

        # refusals: no token, wrong token, bad tag
        assert run(api, *args, token="").returncode != 0
        r = run(api, *args, token="nope")
        assert r.returncode != 0 and "401" in r.stdout + r.stderr
        assert run(api, "--project", "x/y", "--package", "p", "--tag", "v1/../..", exe).returncode != 0
    srv.shutdown()
    print(f"gitlab_release.py: OK ({len(S.calls)} API calls checked)")


if __name__ == "__main__":
    main()
