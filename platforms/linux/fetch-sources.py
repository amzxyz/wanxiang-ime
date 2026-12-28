#!/usr/bin/env python3
"""Fetch the four Wanxiang repositories once for the whole Linux matrix."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

PROJECT = Path(__file__).resolve().parents[2]
REPOS = {"core": "amzxyz/librime-evo", "lua": "amzxyz/librime-evo-lua",
         "octagram": "amzxyz/librime-evo-octagram", "scheme": "amzxyz/rime-wanxiang"}
SHA = re.compile("[0-9a-f]{40}")


def revisions(snapshot):
    if snapshot is None:
        scheme = subprocess.check_output(
            [sys.executable, PROJECT / "shared/tools/bundle-wanxiang-scheme.py", "--resolve"],
            text=True).strip()
        if not SHA.fullmatch(scheme):
            raise ValueError("Invalid scheme commit")
        return {key: scheme if key == "scheme" else "refs/heads/main" for key in REPOS}
    lock = json.loads(snapshot.read_text(encoding="utf-8"))
    refs = {}
    for key, repo in REPOS.items():
        entry = lock["scheme"] if key == "scheme" else lock
        prefix = key + "_" if key in {"lua", "octagram"} else ""
        commit = entry[prefix + "commit"]
        if entry[prefix + "repository"] != repo or not SHA.fullmatch(commit):
            raise ValueError(f"Invalid release source for {repo}")
        refs[key] = commit
    if lock["scheme"]["ref"] != "rime-wanxiang-for-librime-evo":
        raise ValueError("Unexpected scheme branch")
    return refs


def checkout(directory, repo, ref):
    subprocess.run(["git", "init", "-q", directory], check=True)
    git = ["git", "-C", directory]
    subprocess.run([*git, "fetch", "-q", "--no-tags", "--depth=1",
                    f"https://github.com/{repo}.git", ref], check=True)
    commit = subprocess.check_output([*git, "rev-parse", "FETCH_HEAD^{commit}"], text=True).strip()
    if not SHA.fullmatch(commit) or (ref != "refs/heads/main" and commit != ref):
        raise ValueError(f"Unexpected commit for {repo}")
    subprocess.run([*git, "checkout", "-q", "--detach", commit], check=True)
    shutil.rmtree(directory / ".git")
    return commit


def fetch(output, snapshot=None):
    refs = revisions(snapshot)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        tree = Path(tmp) / "sources"
        tree.mkdir()
        commits = {key: checkout(tree / key, repo, refs[key]) for key, repo in REPOS.items()}
        (tree / "sources.json").write_text(json.dumps(commits, indent=2) + "\n", encoding="utf-8")
        tree.rename(output)
    print(json.dumps(commits))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--snapshot", type=Path)
    args = parser.parse_args()
    fetch(args.output, args.snapshot)
