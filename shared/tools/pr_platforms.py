"""Select PR builds using each platform's push paths and the complete merge diff."""

from functools import cache
import os
from pathlib import Path, PurePosixPath
import subprocess

import yaml


WORKFLOWS = Path(__file__).resolve().parents[2] / ".github/workflows"
BUILDS = {
    "android": "android-debug.yml",
    "windows": "windows-build.yml",
    "linux": "linux-build.yml",
    "macos": "macos-build.yml",
}
# A version-only release push must not start developer builds. A PR touching
# the version, release coordination or routing itself must check every platform.
ALL_PLATFORMS = {
    "version.txt",
    ".github/workflows/release.yml",
    ".github/workflows/pr-checks.yml",
    "shared/tools/pr_platforms.py",
    "shared/tools/test_pr_platforms.py",
    "shared/tools/prepare-unified-release.py",
    "shared/tools/test_unified_release.py",
}


def changed_files():
    # HEAD is GitHub's merge result. Its first parent is the target branch.
    # Include both sides of a rename, even when a file crosses platforms.
    data = subprocess.check_output([
        "git", "diff", "--name-only", "-z", "--no-renames", "HEAD^1", "HEAD", "--",
    ])
    return [os.fsdecode(name) for name in data.split(b"\0") if name]


def matches(path, patterns):
    # In the build workflows the last matching path decides, including exclusions.
    for pattern in reversed(patterns):
        if path.full_match(pattern.removeprefix("!")):
            return not pattern.startswith("!")
    return False


@cache
def build_paths(filename):
    workflow = yaml.load((WORKFLOWS / filename).read_text(), Loader=yaml.BaseLoader)
    return workflow["on"]["push"]["paths"]


def platforms(files):
    if ALL_PLATFORMS.intersection(files):
        return set(BUILDS)
    selected = set()
    paths = [PurePosixPath(name) for name in files]
    for platform, filename in BUILDS.items():
        patterns = build_paths(filename)
        if any(matches(path, patterns) for path in paths):
            selected.add(platform)
    if ".github/workflows/android-release.yml" in files:
        selected.add("android")
    return selected


if __name__ == "__main__":
    selected = platforms(changed_files())
    with open(os.environ["GITHUB_OUTPUT"], "a") as out:
        for name in BUILDS:
            print(f"{name}={str(name in selected).lower()}", file=out)
    with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as summary:
        labels = {"android": "Android", "windows": "Windows", "linux": "Linux", "macos": "macOS"}
        targets = [labels[name] for name in BUILDS if name in selected]
        print("本次检查 " + "、".join(targets) if targets else "本次改动不涉及平台构建。", file=summary)
